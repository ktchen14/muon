#include "scheme.h"

#include "coerce.h"
#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>

/**
 * @brief Open the @a scheme type with the argument vector @a argv
 *
 * Each bound type in the @a scheme that references its <em>i</em>th variable is
 * replaced with @a argv[i]. Each type in the @a scheme that points at it is
 * opened, and its result is given by open_result() until scheme_close().
 *
 * Each of @a argv must be closed, so no index is ever shifted. Only the paths
 * to the bound types replaced are rebuilt; anything else is shared.
 *
 * On failure, there's nothing to close.
 *
 * @return the opened matter on success; otherwise @c NULL
 */
[[gnu::nonnull]] static MuonType *scheme_open(
    MuonEngine *engine, MuonSchemeType *scheme, MuonType *const argv[]);

/// Clear the series of each type opened in scheme_open() of the @a scheme
[[gnu::nonnull]] static void scheme_close(MuonSchemeType *scheme);

/// The result of opening @a type in scheme_open(), where a type that points at
/// the scheme being opened has rise @a rise
[[gnu::nonnull]] static MuonType *open_result(MuonType *type, size_t rise);

SchemeEntrance *scheme_entrance(
    Inductor *inductor, MuonSchemeType *scheme, size_t rank) {
  MuonEngine *engine = inductor->engine;

  size_t size;
  if (rare((size = struct_size(SchemeEntrance, argv, scheme->argc)) == 0))
    return errno = ENOMEM, NULL;

  union {
    SchemeEntrance entrance;

    struct {
      char _[offsetof(SchemeEntrance, argv)];
      MuonType *argv[];
    };
  } *view;
  if ((view = engine_allocate(engine, size)) == NULL)
    return NULL;

  for (size_t i = 0; i < scheme->argc; i++) {
    MuonName *name = scheme->argv[i].name;

    struct MuonSkolemType *argument;
    if ((argument = skolem_type_allocate(engine, name, rank)) == NULL)
      return NULL;
    view->argv[i] = &argument->as_type;
  }

  MuonType *matter;
  if ((matter = scheme_open(engine, scheme, view->argv)) == NULL)
    return NULL;
  view->entrance.matter = matter;

  for (size_t i = 0; i < scheme->argc; i++) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-qual"
    auto object = (struct MuonSkolemType *) view->argv[i];
#pragma GCC diagnostic pop

    MuonBinder argument = scheme->argv[i];
    object->join = open_result(argument.join, 1);
    object->meet = open_result(argument.meet, 1);

    MuonSkolemType *skolem_type;
    if ((skolem_type = skolem_type_activate(object)) == NULL)
      return scheme_close(scheme), NULL;
    view->entrance.argv[i] = skolem_type;
  }

  scheme_close(scheme);

  // TODO: This should be a generalization rule that holds the entrance, which
  // isn't iterated as a constraint
  size_t offset;
  rule_search(inductor, matter, &scheme->as_type, &offset);
  // TODO: Should this insert bounds? Probably not: this generalizes the matter,
  // and isn't a constraint, so it shouldn't be propagated. It only matters if
  // the matter is an implicit type.
  if (rule_insert(inductor, matter, &scheme->as_type, offset) == NULL)
    return NULL;

  return &view->entrance;
}

MuonType *scheme_instance(
    Inductor *inductor, MuonSchemeType *scheme, size_t rank) {
  MuonEngine *engine = inductor->engine;

  size_t size;
  if (rare(__builtin_mul_overflow(scheme->argc, sizeof(MuonType *), &size)))
    return errno = ENOMEM, NULL;

  // Each variable becomes a fresh implicit type α at the rank
  MuonType **argv;
  if ((argv = engine_allocate(engine, size)) == NULL)
    return NULL;
  for (size_t i = 0; i < scheme->argc; i++) {
    MuonImplicitType *argument;
    if ((argument = muon_implicit_type(engine, rank)) == NULL)
      return NULL;
    argv[i] = &argument->as_type;
  }

  MuonType *matter;
  if ((matter = scheme_open(engine, scheme, argv)) == NULL)
    return NULL;

  // ∀(L <: a <: U), coerce L <: α <: U where α is the instance of a
  for (size_t i = 0; i < scheme->argc; i++) {
    MuonType *join = open_result(scheme->argv[i].join, 1);
    if (coerce(inductor, join, argv[i]) == -1)
      return scheme_close(scheme), NULL;

    MuonType *meet = open_result(scheme->argv[i].meet, 1);
    if (coerce(inductor, argv[i], meet) == -1)
      return scheme_close(scheme), NULL;
  }

  scheme_close(scheme);

  // The scheme isn't a bound of its instance, even if that's an implicit type.
  // If no variable is in the matter, then each instance has the same matter, so
  // the rule may be there already. The variables of any of them will do.
  size_t offset;
  Rule *rule;
  rule = rule_search(inductor, &scheme->as_type, matter, &offset);
  if (rule == NULL) {
    rule = rule_just_insert(inductor, &scheme->as_type, matter, offset);
    if (rule == NULL)
      return NULL;
  }
  rule->argv = argv;

  return matter;
}

static MuonType *open_result(MuonType *type, size_t rise) {
  if (type->rise == rise)
    return type_series((Attitude) {type, 0})->result;
  return type;
}

static MuonType *scheme_open(
    MuonEngine *engine, MuonSchemeType *scheme, MuonType *const argv[]) {
  assert(scheme->as_type.rise == 0);

  Attitude attitude = {};
  attitude = type_continue(attitude, (Attitude) {&scheme->as_type, 0});

  // Each type opened so far, linked through its series, with its result. As
  // opening a type doesn't depend on its charge, each is walked at charge 0.
  Attitude series = {};

  // The rise of a type in this one that points at the scheme being opened: the
  // number of scheme types entered so far
  size_t rise = 1;
  do {
    Attitude next = type_at(attitude, type_cursor(attitude)->i++);
    next.charge = 0;

    if (!attitude_none(next)) {
      assert(next.type->rise <= rise);
      if (open_result(next.type, rise) != NULL)
        continue;

      attitude = type_continue(attitude, next);
      rise += next.type->tag == MUON_SCHEME_TYPE;
      continue;
    }

    // Each type in this one is opened, so rebuild it with each result
    MuonType *result;
    switch ON_ABSTRACT_TYPE(attitude.type) {
      case IS_CONCRETE_TYPE(MuonBoundType *bound_type)
        assert(argv[bound_type->index]->rise == 0);
        result = argv[bound_type->index];
        break;

      case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
        MuonCore *core = core_type->core;

        struct MuonCoreType *object;
        if ((object = core_type_allocate(engine, core)) == NULL)
          goto except;

        for (size_t i = 0; i < core_argc(core); i++) {
          size_t j = core_at(core, i).i;
          object->argv[j] = open_result(core_type->argv[j], rise);
        }

        if ((core_type = core_type_activate(object)) == NULL)
          goto except;
        result = &core_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
        struct MuonJoinType *object;
        if ((object = join_type_allocate(engine, join_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < join_type->argc; i++)
          object->argv[i] = open_result(join_type->argv[i], rise);

        if ((join_type = join_type_activate(object)) == NULL)
          goto except;
        result = &join_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
        struct MuonMeetType *object;
        if ((object = meet_type_allocate(engine, meet_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < meet_type->argc; i++)
          object->argv[i] = open_result(meet_type->argv[i], rise);

        if ((meet_type = meet_type_activate(object)) == NULL)
          goto except;
        result = &meet_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
        MuonType *result_matter = open_result(scheme_type->matter, rise);

        // The scheme being opened isn't rebuilt: its result is its matter. It's
        // put in the series last, so the series starts at it.
        if (scheme_type == scheme) {
          result = result_matter;
          break;
        }

        struct MuonSchemeType *object;
        if ((object = scheme_type_allocate(engine, scheme_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < scheme_type->argc; i++) {
          MuonBinder binder = scheme_type->argv[i];
          binder.meet = open_result(binder.meet, rise);
          binder.join = open_result(binder.join, rise);
          object->argv[i] = binder;
        }
        object->matter = result_matter;

        rise--;

        if ((scheme_type = scheme_type_activate(object)) == NULL)
          goto except;
        result = &scheme_type->as_type;
        break;
      }

      // Each of these is closed, so it's never opened
      case MUON_IMPLICIT_TYPE:
      case MUON_INSTANCE_TYPE:
      case MUON_SKOLEM_TYPE:
        unreachable();
    }

    attitude = type_return(next = attitude);
    type_attach(&series, next, result);
  } while (!attitude_none(attitude));

  return open_result(&scheme->as_type, 0);

except:
  while (!attitude_none(attitude = type_return(attitude)))
    ;

  while (!attitude_none(series_pop(&series, NULL)))
    ;
  return NULL;
}

static void scheme_close(MuonSchemeType *scheme) {
  // The series starts at the scheme, as it's put in last
  Attitude series = {&scheme->as_type, 0};
  assert(type_series(series)->result != NULL);

  while (!attitude_none(series_pop(&series, NULL)))
    ;
}
