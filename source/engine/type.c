#include "type.h"

#include "common.h"
#include "core.h"
#include "name.h"
#include "stator.h"

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/// @internal Return the mutable engine of the @a type
static inline MuonEngine *unlock_engine(struct MuonType *type) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-qual"
  return (MuonEngine *) type->engine;
#pragma GCC diagnostic pop
}

/// @internal Return the hash of a type with the @a tag and @a hash
static inline Hash type_hash(MuonTypeTag tag, Hash hash) {
  tag |= TYPE_PREFIX << 5;
  return hash >> 8 | (Hash) tag << sizeof(Hash) * CHAR_BIT - 8;
}

/// @internal Allocate a type of size @a size in the @a engine
MUON_HINT(malloc, nonnull)
static inline void *type_allocate(MuonEngine *engine, size_t size) {
  if (rare((size = struct_size(TypeHeader, type, size)) == 0))
    return errno = ENOMEM, NULL;

  TypeHeader *header;
  if ((header = engine_allocate(engine, size)) == NULL)
    return NULL;
  *header = (TypeHeader) {};

  return header->type;
}

/// @internal Assign the abstract @a type to the @a engine
MUON_HINT(nonnull, returns_nonnull)
static inline MuonType *assign_type(MuonEngine *engine, struct MuonType *type) {
  type->id = as_engine(engine)->type_number++;
  return type;
}

MuonCoreType *muon_core_type(
    MuonEngine *engine, MuonCore *core, MuonType *const argv[]) {
  struct MuonCoreType *result;
  if ((result = core_type_allocate(engine, core)) == NULL)
    return NULL;
  for (size_t i = 0; i < core_argc(core); i++)
    result->argv[i] = argv[i];
  return core_type_activate(result);
}

MuonCoreType *muon_boolean_type(MuonEngine *engine) {
  return muon_core_type(engine, as_engine(engine)->boolean_core, NULL);
}

MuonCoreType *muon_integer_type(MuonEngine *engine) {
  return muon_core_type(engine, as_engine(engine)->integer_core, NULL);
}

MuonCoreType *muon_lambda_type(
    MuonEngine *engine, MuonType *argument, MuonType *output) {
  MuonType *argv[] = {argument, output};
  return muon_core_type(engine, as_engine(engine)->lambda_core, argv);
}

MuonCoreType *muon_vector_type(MuonEngine *engine, MuonType *matter) {
  MuonType *argv[] = {matter};
  return muon_core_type(engine, as_engine(engine)->vector_core, argv);
}

MuonImplicitType *muon_implicit_type(MuonEngine *engine, size_t rank) {
  struct MuonImplicitType *result;
  if ((result = type_allocate(engine, sizeof(MuonImplicitType))) == NULL)
    return NULL;
  *result = (MuonImplicitType) {
    .as_type = {.tag = MUON_IMPLICIT_TYPE, .engine = engine, .newrank = rank},
  };
  return assign_type(engine, &result->as_type), result;
}

MuonInstanceType *muon_instance_type(
    MuonEngine *engine, MuonSchemeType *open_scheme, MuonType *matter) {
  assert(open_scheme == NULL || open_scheme->as_type.engine == engine);
  assert(matter->engine == engine);

  // Each instantiation site is distinct, so this isn't interned
  struct MuonInstanceType *result;
  if ((result = type_allocate(engine, sizeof(MuonInstanceType))) == NULL)
    return NULL;
  *result = (MuonInstanceType) {
    .as_type = {
      .tag = MUON_INSTANCE_TYPE,
      .engine = engine,
      .newrank = scheme_rank(open_scheme),
    },
    .open_scheme = open_scheme,
    .matter = matter,
  };

  result->as_type.explicit = matter->explicit;
  return assign_type(engine, &result->as_type), result;
}

MuonJoinType *muon_join_type(
    MuonEngine *engine, size_t argc, MuonType *const argv[/* argc */]) {
  struct MuonJoinType *result;
  if ((result = join_type_allocate(engine, argc)) == NULL)
    return NULL;
  for (size_t i = 0; i < argc; i++)
    result->argv[i] = argv[i];
  return join_type_activate(result);
}

MuonMeetType *muon_meet_type(
    MuonEngine *engine, size_t argc, MuonType *const argv[/* argc */]) {
  struct MuonMeetType *result;
  if ((result = meet_type_allocate(engine, argc)) == NULL)
    return NULL;
  for (size_t i = 0; i < argc; i++)
    result->argv[i] = argv[i];
  return meet_type_activate(result);
}

MuonVariableType *muon_variable_type(
    MuonEngine *engine,
    MuonSchemeType *scheme,
    MuonName *name,
    MuonType *join,
    MuonType *meet) {
  assert(scheme == NULL || scheme->as_type.engine == engine);
  assert(name->engine == engine);
  assert(join->engine == engine);
  assert(meet->engine == engine);

  struct MuonVariableType *result;
  if ((result = type_allocate(engine, sizeof(MuonVariableType))) == NULL)
    return NULL;
  *result = (MuonVariableType) {
    .as_type = {
      .tag = MUON_VARIABLE_TYPE,
      .engine = engine,
      .newrank = scheme_rank(scheme),
    },
    .scheme = scheme,
    .name = name,
    .join = join,
    .meet = meet,
  };

  result->as_type.explicit = join->explicit & meet->explicit;
  return assign_type(engine, &result->as_type), result;
}

struct MuonCoreType *core_type_allocate(MuonEngine *engine, MuonCore *core) {
  assert(core->engine == engine);

  size_t size = core_argc(core);
  if (struct_size_overflow(MuonCoreType, argv, &size))
    return errno = ENOMEM, NULL;

  struct MuonCoreType *result;
  if ((result = type_allocate(engine, size)) == NULL)
    return NULL;
  *result = (MuonCoreType) {
    .as_type = {.tag = MUON_CORE_TYPE, .engine = engine}, .core = core
  };
  return result;
}

MuonCoreType *core_type_activate(struct MuonCoreType *type) {
  MuonEngine *engine = unlock_engine(&type->as_type);

  for (size_t i = 0; i < core_argc(type->core); i++) {
    MuonCoreMember member = core_at(type->core, i);
    MuonType *argument = type->argv[member.i];
    assert(argument != NULL && argument->engine == engine);
  }

  Hash hash = hash_object(type->core);
  for (size_t i = 0; i < core_argc(type->core); i++) {
    MuonCoreMember member = core_at(type->core, i);
    hash = hash_extend(hash, type->argv[member.i]);
  }
  hash = type_hash(MUON_CORE_TYPE, hash);

  MuonCoreType *next;
  size_t i;
  for (i = 0; (next = stator_search(engine, hash, &i)) != NULL; i++) {
    if (next->core != type->core)
      continue;

    for (size_t i = 0; i < core_argc(type->core); i++) {
      MuonCoreMember member = core_at(type->core, i);
      if (next->argv[member.i] != type->argv[member.i])
        goto next;
    }

    return free(type_header(&type->as_type)), next;
  next:
  }

  _Bool explicit = 1;
  size_t newrank = 0;
  for (size_t i = 0; i < core_argc(type->core); i++) {
    MuonCoreMember member = core_at(type->core, i);
    explicit &= type->argv[member.i]->explicit;
    if (newrank < type->argv[member.i]->newrank)
      newrank = type->argv[member.i]->newrank;
  }

  type->as_type.explicit = explicit;
  type->as_type.newrank = newrank;
  type->as_type.id = as_engine(engine)->type_number++;
  return stator_insert(engine, type, hash, i);
}

struct MuonJoinType *join_type_allocate(MuonEngine *engine, size_t argc) {
  size_t size = argc;
  if (struct_size_overflow(MuonJoinType, argv, &size))
    return errno = ENOMEM, NULL;

  struct MuonJoinType *result;
  if ((result = type_allocate(engine, size)) == NULL)
    return NULL;
  *result = (MuonJoinType) {
    .as_type = {.tag = MUON_JOIN_TYPE, .engine = engine}, .argc = argc
  };
  return result;
}

MuonJoinType *join_type_activate(struct MuonJoinType *type) {
  MuonEngine *engine = unlock_engine(&type->as_type);

  for (size_t i = 0; i < type->argc; i++)
    assert(type->argv[i] != NULL && type->argv[i]->engine == engine);

  Hash hash = HASH_ZERO;
  for (size_t i = 0; i < type->argc; i++)
    hash = hash_extend(hash, type->argv[i]);
  hash = type_hash(MUON_JOIN_TYPE, hash);

  MuonJoinType *next;
  size_t i;
  for (i = 0; (next = stator_search(engine, hash, &i)) != NULL; i++) {
    if (next->argc != type->argc)
      continue;

    for (size_t j = 0; j < type->argc; j++) {
      if (next->argv[j] != type->argv[j])
        goto next;
    }

    return free(type_header(&type->as_type)), next;
  next:
  }

  _Bool explicit = 1;
  size_t newrank = 0;
  for (size_t i = 0; i < type->argc; i++) {
    explicit &= type->argv[i]->explicit;
    if (newrank < type->argv[i]->newrank)
      newrank = type->argv[i]->newrank;
  }

  type->as_type.explicit = explicit;
  type->as_type.newrank = newrank;
  type->as_type.id = as_engine(engine)->type_number++;
  return stator_insert(engine, type, hash, i);
}

struct MuonMeetType *meet_type_allocate(MuonEngine *engine, size_t argc) {
  size_t size = argc;
  if (struct_size_overflow(MuonMeetType, argv, &size))
    return errno = ENOMEM, NULL;

  struct MuonMeetType *result;
  if ((result = type_allocate(engine, size)) == NULL)
    return NULL;
  *result = (MuonMeetType) {
    .as_type = {.tag = MUON_MEET_TYPE, .engine = engine}, .argc = argc
  };
  return result;
}

MuonMeetType *meet_type_activate(struct MuonMeetType *type) {
  MuonEngine *engine = unlock_engine(&type->as_type);

  for (size_t i = 0; i < type->argc; i++)
    assert(type->argv[i] != NULL && type->argv[i]->engine == engine);

  Hash hash = HASH_ZERO;
  for (size_t i = 0; i < type->argc; i++)
    hash = hash_extend(hash, type->argv[i]);
  hash = type_hash(MUON_MEET_TYPE, hash);

  MuonMeetType *next;
  size_t i;
  for (i = 0; (next = stator_search(engine, hash, &i)) != NULL; i++) {
    if (next->argc != type->argc)
      continue;

    for (size_t j = 0; j < type->argc; j++) {
      if (next->argv[j] != type->argv[j])
        goto next;
    }

    return free(type_header(&type->as_type)), next;
  next:
  }

  _Bool explicit = 1;
  size_t newrank = 0;
  for (size_t i = 0; i < type->argc; i++) {
    explicit &= type->argv[i]->explicit;
    if (newrank < type->argv[i]->newrank)
      newrank = type->argv[i]->newrank;
  }

  type->as_type.explicit = explicit;
  type->as_type.newrank = newrank;
  type->as_type.id = as_engine(engine)->type_number++;
  return stator_insert(engine, type, hash, i);
}

struct MuonSchemeType *scheme_type_allocate(
    MuonEngine *engine, MuonSchemeType *scheme, size_t argc) {
  size_t size = argc;
  if (struct_size_overflow(MuonSchemeType, argv, &size))
    return errno = ENOMEM, NULL;

  struct MuonSchemeType *result;
  if ((result = type_allocate(engine, size)) == NULL)
    return NULL;
  *result = (MuonSchemeType) {
    .as_type = {.tag = MUON_SCHEME_TYPE, .engine = engine},
    .scheme = scheme,
    .rank = SIZE_MAX,
    .argc = argc,
  };
  return result;
}

/// @internal Return the deepest rank of what's free in the @a scheme, where a
/// variable bound by the @a scheme, or by a scheme nested in it, isn't free
///
/// This walks the @a scheme with the charge 0 cursor. A variable is never
/// entered, so entering a scheme marks each of its variables by setting the
/// anterior of its cursor to the scheme, and leaving the scheme clears it.
static size_t scheme_free_rank(MuonSchemeType *scheme) {
  size_t result = 0;

  for (size_t i = 0; i < scheme->argc; i++)
    type_cursor((Attitude) {&scheme->argv[i]->as_type, 0})->anterior =
        attitude_encode((Attitude) {&scheme->as_type, 0});

  Attitude attitude = {&scheme->as_type, 0};
  while (!attitude_isnull(attitude)) {
    size_t i = type_cursor(attitude)->i++;

    MuonType *next = NULL;
    switch ON_ABSTRACT_TYPE(attitude.type) {
      case IS_CONCRETE_TYPE(MuonCoreType *core_type)
        if (i < core_argc(core_type->core))
          next = core_type->argv[i];
        break;

      case IS_CONCRETE_TYPE(MuonJoinType *join_type)
        if (i < join_type->argc)
          next = join_type->argv[i];
        break;

      case IS_CONCRETE_TYPE(MuonMeetType *meet_type)
        if (i < meet_type->argc)
          next = meet_type->argv[i];
        break;

      case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type)
        if (i < 2 * scheme_type->argc) {
          MuonVariableType *variable = scheme_type->argv[i / 2];
          next = i % 2 == 0 ? variable->join : variable->meet;
        } else if (i == 2 * scheme_type->argc) {
          next = scheme_type->matter;
        } else {
          for (size_t j = 0; j < scheme_type->argc; j++) {
            Attitude variable = {&scheme_type->argv[j]->as_type, 0};
            *type_cursor(variable) = (struct TypeCursor) {};
          }
        }
        break;

      // An implicit type, instantiation site, or variable is never entered
      case MUON_IMPLICIT_TYPE:
      case MUON_INSTANCE_TYPE:
      case MUON_VARIABLE_TYPE:
        __builtin_unreachable();
    }

    if (next == NULL) {
      attitude = type_return(attitude);
      continue;
    }

    // What the next type contributes is at most its rank
    if (next->newrank <= result)
      continue;

    // A variable bound by the scheme, or nested in it, has at least its rank
    if (next->newrank < scheme->rank || is_implicit_type(next)) {
      result = next->newrank;
      continue;
    }

    // A variable is free unless a scheme on the walk marked it
    if (next->tag == MUON_VARIABLE_TYPE) {
      Attitude variable = {next, 0};
      if (attitude_isnull(attitude_decode(type_cursor(variable)->anterior)))
        result = next->newrank;
      continue;
    }

    MuonSchemeType *scheme_type;
    if ((scheme_type = muon_type_cast(next, scheme_type)) != NULL) {
      for (size_t j = 0; j < scheme_type->argc; j++)
        type_cursor((Attitude) {&scheme_type->argv[j]->as_type, 0})->anterior =
            attitude_encode((Attitude) {next, 0});
    }

    attitude = type_continue(attitude, (Attitude) {next, 0});
  }

  return result;
}

MuonSchemeType *scheme_type_activate(struct MuonSchemeType *type) {
  MuonEngine *engine = unlock_engine(&type->as_type);

  for (size_t i = 0; i < type->argc; i++)
    assert(type->argv[i] != NULL && type->argv[i]->as_type.engine == engine);
  assert(type->matter != NULL && type->matter->engine == engine);

  _Bool explicit = type->matter->explicit;
  for (size_t i = 0; i < type->argc; i++)
    explicit &= type->argv[i]->as_type.explicit;

  type->as_type.explicit = explicit;
  type->as_type.newrank = scheme_free_rank(type);
  type->as_type.id = as_engine(engine)->type_number++;
  return type;
}

// NOLINTNEXTLINE(misc-no-recursion)
void (muon_type_debug)(MuonType *type, struct MuonTypeDebugArgs args) { //-
  struct MuonTypeDebugArgs next_args = args;

  switch ON_ABSTRACT_TYPE(type) {
    case IS_CONCRETE_TYPE(MuonCoreType *core_type)
      switch ON_ABSTRACT_CORE(core_type->core) {
        case MUON_BOOLEAN_CORE:
          debug("Boolean");
          break;

        case MUON_CUSTOM_CORE:
          debug("Custom");
          break;

        case MUON_INTEGER_CORE:
          debug("Integer");
          break;

        case MUON_LAMBDA_CORE:
          if (args.strength > 1)
            debug("(");

          next_args.strength = 2;
          (muon_type_debug)(core_type->argv[0], next_args);

          debug(" → ");

          next_args.strength = 1;
          (muon_type_debug)(core_type->argv[1], next_args);

          if (args.strength > 1)
            debug(")");
          break;

        case IS_CONCRETE_CORE(MuonRecordCore *record_core)
          next_args.strength = 0;

          debug("(");
          for (size_t i = 0; i < record_core->argc; i++) {
            if (i > 0)
              debug(", ");
            muon_name_debug(record_core->argv[i]);
            debug(": ");
            (muon_type_debug)(core_type->argv[i], next_args);
          }
          debug(")");
          break;

        case MUON_VECTOR_CORE:
          next_args.strength = 0;

          debug("[");
          (muon_type_debug)(core_type->argv[0], next_args);
          debug("]");
          break;
      }
      break;

    case IS_CONCRETE_TYPE(MuonImplicitType *implicit_type) {
      debug("#%zu", implicit_type->as_type.id);

      if (implicit_type->as_type.newrank > 0)
        debug(":%zu", implicit_type->as_type.newrank);
      break;
    }

    case IS_CONCRETE_TYPE(MuonInstanceType *instance_type)
      next_args.strength = 0;

      debug("instance(");
      (muon_type_debug)(instance_type->matter, next_args);
      debug(")");
      break;

    case IS_CONCRETE_TYPE(MuonJoinType *join_type)
      if (join_type->argc == 0) {
        debug("⊥");
        break;
      }

      if (args.strength > 3)
        debug("(");

      next_args.strength = 3;
      for (size_t i = 0; i < join_type->argc; i++) {
        if (i > 0)
          debug(" ⊔ ");
        (muon_type_debug)(join_type->argv[i], next_args);
      }

      if (args.strength > 3)
        debug(")");
      break;

    case IS_CONCRETE_TYPE(MuonMeetType *meet_type)
      if (meet_type->argc == 0) {
        debug("⊤");
        break;
      }

      if (args.strength > 4)
        debug("(");

      next_args.strength = 4;
      for (size_t i = 0; i < meet_type->argc; i++) {
        if (i > 0)
          debug(" ⊓ ");
        (muon_type_debug)(meet_type->argv[i], next_args);
      }

      if (args.strength > 4)
        debug(")");
      break;

    case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type)
      debug("∀(");

      next_args.strength = 0;
      for (size_t i = 0; i < scheme_type->argc; i++) {
        MuonVariableType *argument = scheme_type->argv[i];

        if (i > 0)
          debug(", ");

        if (!is_bottom_type(argument->join)) {
          (muon_type_debug)(argument->join, next_args);
          debug(" <: ");
        }

        debug(PRIsNAME, DEBUG_NAME(argument->name));

        if (!is_object_type(argument->meet)) {
          debug(" <: ");
          (muon_type_debug)(argument->meet, next_args);
        }
      }

      if (scheme_type->argc > 0)
        debug(" | ");

      (muon_type_debug)(scheme_type->matter, next_args);
      debug(")");
      break;

    case IS_CONCRETE_TYPE(MuonVariableType *variable_type)
      debug(PRIsNAME, DEBUG_NAME(variable_type->name));
      break;
  }
}
