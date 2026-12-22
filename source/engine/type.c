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
  tag |= (Hash) {TYPE_PREFIX} << 5;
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

MuonBoundType *muon_bound_type(MuonEngine *engine, size_t rise, size_t index) {
  // A bound type always points past itself
  assert(rise > 0);

  Hash hash = hash_object(rise);
  hash = hash_continue(hash, index);
  hash = type_hash(MUON_BOUND_TYPE, hash);

  MuonBoundType *next;
  size_t i;
  for (i = 0; (next = stator_search(engine, hash, &i)) != NULL; i++) {
    if (next->as_type.rise == rise && next->index == index)
      return next;
  }

  struct MuonBoundType *result;
  if ((result = type_allocate(engine, sizeof(MuonBoundType))) == NULL)
    return NULL;
  *result = (MuonBoundType) {
    .as_type =
        {
          .tag = MUON_BOUND_TYPE,
          .explicit = 1,
          .engine = engine,
          .rise = rise,
        },
    .index = index,
  };

  assign_type(engine, &result->as_type);
  return stator_insert(engine, result, hash, i);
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
  // An implicit type has its implicit type header in front of its type header
  size_t size = struct_size(TypeHeader, type, sizeof(MuonImplicitType));
  size = struct_size(ImplicitTypeHeader, type_header, size);

  ImplicitTypeHeader *implicit_header;
  if ((implicit_header = engine_allocate(engine, size)) == NULL)
    return NULL;
  *implicit_header = (ImplicitTypeHeader) {};

  TypeHeader *header = (void *) implicit_header->type_header;
  *header = (TypeHeader) {};

  struct MuonImplicitType *result = (void *) header->type;
  *result = (MuonImplicitType) {
    .as_type = {.tag = MUON_IMPLICIT_TYPE, .engine = engine, .rank = rank},
  };
  return assign_type(engine, &result->as_type), result;
}

MuonInstanceType *muon_instance_type(
    MuonEngine *engine, size_t rank, size_t site, MuonType *matter) {
  assert(matter->engine == engine);
  assert(matter->rise == 0);

  // Adjustment only ever lowers its rank from its site
  assert(rank <= site);

  // Each instantiation site is distinct, so this isn't interned
  struct MuonInstanceType *result;
  if ((result = type_allocate(engine, sizeof(MuonInstanceType))) == NULL)
    return NULL;
  *result = (MuonInstanceType) {
    .as_type = {.tag = MUON_INSTANCE_TYPE, .engine = engine, .rank = rank},
    .site = site,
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

MuonSchemeType *muon_scheme_type(
    MuonEngine *engine,
    MuonType *matter,
    size_t argc,
    const MuonBinder argv[/* argc */]) {
  struct MuonSchemeType *result;
  if ((result = scheme_type_allocate(engine, argc)) == NULL)
    return NULL;
  result->matter = matter;
  for (size_t i = 0; i < argc; i++)
    result->argv[i] = argv[i];
  return scheme_type_activate(result);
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
    hash = hash_continue(hash, type->argv[member.i]);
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
  size_t rank = 0, rise = 0;
  for (size_t i = 0; i < core_argc(type->core); i++) {
    MuonType *argument = type->argv[core_at(type->core, i).i];
    explicit &= argument->explicit;
    rank = maximum(rank, argument->rank);
    rise = maximum(rise, argument->rise);
  }

  type->as_type.explicit = explicit;
  type->as_type.rank = rank;
  type->as_type.rise = rise;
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
    hash = hash_continue(hash, type->argv[i]);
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
  size_t rank = 0, rise = 0;
  for (size_t i = 0; i < type->argc; i++) {
    explicit &= type->argv[i]->explicit;
    rank = maximum(rank, type->argv[i]->rank);
    rise = maximum(rise, type->argv[i]->rise);
  }

  type->as_type.explicit = explicit;
  type->as_type.rank = rank;
  type->as_type.rise = rise;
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
    hash = hash_continue(hash, type->argv[i]);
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
  size_t rank = 0, rise = 0;
  for (size_t i = 0; i < type->argc; i++) {
    explicit &= type->argv[i]->explicit;
    rank = maximum(rank, type->argv[i]->rank);
    rise = maximum(rise, type->argv[i]->rise);
  }

  type->as_type.explicit = explicit;
  type->as_type.rank = rank;
  type->as_type.rise = rise;
  type->as_type.id = as_engine(engine)->type_number++;
  return stator_insert(engine, type, hash, i);
}

struct MuonSkolemType *skolem_type_allocate(
    MuonEngine *engine, MuonName *name, size_t rank) {
  assert(name->engine == engine);

  // Each opening makes fresh skolem types, so this isn't interned. A skolem
  // type is an atom that's its own solution whatever its bounds, and its bounds
  // may mention a sibling that isn't activated yet, so it's explicit and has an
  // id from the start.
  struct MuonSkolemType *result;
  if ((result = type_allocate(engine, sizeof(MuonSkolemType))) == NULL)
    return NULL;
  *result = (MuonSkolemType) {
    .as_type =
        {
          .tag = MUON_SKOLEM_TYPE,
          .explicit = 1,
          .engine = engine,
          .rank = rank,
        },
    .name = name,
  };
  return assign_type(engine, &result->as_type), result;
}

MuonSkolemType *skolem_type_activate(struct MuonSkolemType *type) {
  MuonEngine *engine = unlock_engine(&type->as_type);

  // Everything free in its bounds is at or below its opening
  assert(type->join != NULL && type->join->engine == engine);
  assert(type->join->rise == 0 && type->join->rank <= type->as_type.rank);
  assert(type->meet != NULL && type->meet->engine == engine);
  assert(type->meet->rise == 0 && type->meet->rank <= type->as_type.rank);

  return type;
}

struct MuonSchemeType *scheme_type_allocate(MuonEngine *engine, size_t argc) {
  size_t size = argc;
  if (struct_size_overflow(MuonSchemeType, argv, &size))
    return errno = ENOMEM, NULL;

  struct MuonSchemeType *result;
  if ((result = type_allocate(engine, size)) == NULL)
    return NULL;
  *result = (MuonSchemeType) {
    .as_type = {.tag = MUON_SCHEME_TYPE, .engine = engine}, .argc = argc
  };
  for (size_t i = 0; i < argc; i++)
    result->argv[i] = (MuonBinder) {};
  return result;
}

MuonSchemeType *scheme_type_activate(struct MuonSchemeType *type) {
  MuonEngine *engine = unlock_engine(&type->as_type);

  assert(type->matter != NULL && type->matter->engine == engine);
  for (size_t i = 0; i < type->argc; i++) {
    MuonBinder argument = type->argv[i];
    assert(argument.name != NULL && argument.name->engine == engine);
    assert(argument.join != NULL && argument.join->engine == engine);
    assert(argument.meet != NULL && argument.meet->engine == engine);
  }

  // Matching is by name, so the names are part of the key
  Hash hash = hash_object(type->matter);
  for (size_t i = 0; i < type->argc; i++) {
    hash = hash_continue(hash, type->argv[i].name);
    hash = hash_continue(hash, type->argv[i].join);
    hash = hash_continue(hash, type->argv[i].meet);
  }
  hash = type_hash(MUON_SCHEME_TYPE, hash);

  MuonSchemeType *next;
  size_t i;
  for (i = 0; (next = stator_search(engine, hash, &i)) != NULL; i++) {
    if (next->argc != type->argc || next->matter != type->matter)
      continue;

    for (size_t j = 0; j < type->argc; j++) {
      if (next->argv[j].name != type->argv[j].name)
        goto next;
      if (next->argv[j].join != type->argv[j].join)
        goto next;
      if (next->argv[j].meet != type->argv[j].meet)
        goto next;
    }

    return free(type_header(&type->as_type)), next;
  next:
  }

  // A bound type contributes nothing to the rank, so the scheme's own variables
  // needn't be excluded; one binder closes the depth 0 bound types
  _Bool explicit = type->matter->explicit;
  size_t rank = type->matter->rank, rise = type->matter->rise;
  for (size_t i = 0; i < type->argc; i++) {
    MuonBinder argument = type->argv[i];
    explicit &= argument.join->explicit & argument.meet->explicit;
    rank = maximum(rank, argument.join->rank);
    rank = maximum(rank, argument.meet->rank);
    rise = maximum(rise, argument.join->rise);
    rise = maximum(rise, argument.meet->rise);
  }

  type->as_type.explicit = explicit;
  type->as_type.rank = rank;
  type->as_type.rise = rise > 0 ? rise - 1 : 0;
  type->as_type.id = as_engine(engine)->type_number++;
  return stator_insert(engine, type, hash, i);
}

// NOLINTNEXTLINE(misc-no-recursion)
void (muon_type_debug)(MuonType *type, struct MuonTypeDebugArgs args) { //-
  struct MuonTypeDebugArgs next_args = args;

  switch ON_ABSTRACT_TYPE(type) {
    case IS_CONCRETE_TYPE(MuonBoundType *bound_type) {
      // Find the scheme that binds it, if it encloses this type
      const struct MuonTypeDebugScheme *scheme = args.scheme;
      size_t rise = bound_type->as_type.rise;
      for (size_t i = 1; scheme != NULL && i < rise; i++)
        scheme = scheme->outer;

      if (scheme == NULL || bound_type->index >= scheme->scheme->argc) {
        debug("^%zu.%zu", rise - 1, bound_type->index);
        break;
      }

      MuonBinder binder = scheme->scheme->argv[bound_type->index];
      debug(PRIsNAME, DEBUG_NAME(binder.name));
      break;
    }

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

      if (implicit_type->as_type.rank > 0)
        debug(":%zu", implicit_type->as_type.rank);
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

    case IS_CONCRETE_TYPE(MuonSkolemType *skolem_type)
      debug(PRIsNAME, DEBUG_NAME(skolem_type->name));
      break;

    case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
      debug("∀(");

      // Each bound type of the scheme names one of its binders
      struct MuonTypeDebugScheme scheme = {scheme_type, args.scheme};
      next_args.scheme = &scheme;

      next_args.strength = 0;
      for (size_t i = 0; i < scheme_type->argc; i++) {
        MuonBinder argument = scheme_type->argv[i];

        if (i > 0)
          debug(", ");

        if (!is_bottom_type(argument.join)) {
          (muon_type_debug)(argument.join, next_args);
          debug(" <: ");
        }

        debug(PRIsNAME, DEBUG_NAME(argument.name));

        if (!is_object_type(argument.meet)) {
          debug(" <: ");
          (muon_type_debug)(argument.meet, next_args);
        }
      }

      if (scheme_type->argc > 0)
        debug(" | ");

      (muon_type_debug)(scheme_type->matter, next_args);
      debug(")");
      break;
    }
  }
}
