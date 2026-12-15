#include "extrude.h"

#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stdlib.h>

/// Record that extruding the @a root to the @a rank gives the @a result, and
/// return the @a result (or NULL on error)
static MuonType *extrusion_record(
    Inductor *inductor, Attitude root, size_t rank, MuonType *result) {
  if (inductor->extrusion_length >= inductor->extrusion_volume) {
    size_t volume = inductor->extrusion_volume;
    if (rare(__builtin_mul_overflow(volume, 2, &volume)))
      return errno = ENOMEM, NULL;

    size_t size;
    if (rare(__builtin_mul_overflow(volume, sizeof(struct Extrusion), &size)))
      return errno = ENOMEM, NULL;

    struct Extrusion *data;
    if ((data = realloc(inductor->extrusion, size)) == NULL)
      return NULL;
    inductor->extrusion = data;

    inductor->extrusion_volume = volume;
  }

  inductor->extrusion[inductor->extrusion_length++] = (struct Extrusion) {
    .root = root.type,
    .rank = rank,
    .charge = root.charge,
    .result = result,
  };
  return result;
}

/**
 * @brief Draw the edge that moves the @a attitude into the @a result, and
 * return the @a result (or NULL on error)
 *
 * The edge is type ⇒ @a result if the @a attitude is positive, otherwise
 * @a result ⇒ type. It's inserted directly, so nothing else that follows from
 * it is made.
 */
static MuonType *extrusion_edge(
    Inductor *inductor, Attitude attitude, MuonType *result) {
  if (attitude.type == result)
    return result;

  MuonType *source = attitude.charge ? result : attitude.type;
  MuonType *target = attitude.charge ? attitude.type : result;
  if (rule_search(inductor, source, target) != NULL)
    return result;
  if (rule_insert(inductor, source, target) == NULL)
    return NULL;
  return result;
}

/// Return the <em>i</em>th type in the @a origin that's extruded with it
static inline Attitude extrusion_at(Attitude origin, size_t i) {
  // An instance type's matter isn't extruded
  if (origin.type->tag == MUON_INSTANCE_TYPE)
    return (Attitude) {};
  return type_at(origin, i);
}

/**
 * @brief Return the extrusion of the @a attitude to the @a rank, or NULL if it
 * hasn't been made
 *
 * A type no deeper than the @a rank is its own extrusion. The @a attitude
 * mustn't be on a walk in progress, as its series is in use as a cursor then.
 */
static MuonType *extrusion_result(
    const Inductor *inductor, Attitude attitude, size_t rank) {
  if (attitude.type->rank <= rank)
    return attitude.type;

  MuonType *result;
  if ((result = type_series(attitude)->result) != NULL)
    return result;

  for (size_t i = 0; i < inductor->extrusion_length; i++) {
    struct Extrusion extrusion = inductor->extrusion[i];
    if (extrusion.root == attitude.type && extrusion.rank == rank
        && extrusion.charge == attitude.charge)
      return extrusion.result;
  }
  return NULL;
}

/**
 * @brief Return the @a root extruded to the @a rank, extruding each type in it
 * that isn't extruded yet (or NULL on error)
 *
 * An implicit type in it is copied and added to the @a pending series, as its
 * bounds aren't extruded. Each other type is added to the @a series.
 */
static MuonType *extrusion_walk(
    Inductor *inductor,
    Attitude root,
    size_t rank,
    Attitude *series,
    Attitude *pending) {
  MuonEngine *engine = inductor->engine;

  Attitude attitude = type_continue((Attitude) {}, root);
  do {
    Attitude next = extrusion_at(attitude, type_cursor(attitude)->i++);
    if (!attitude_isnull(next)) {
      if (extrusion_result(inductor, next, rank) == NULL)
        attitude = type_continue(attitude, next);
      continue;
    }

    // Each type in this one is extruded, so rebuild it with each result
    MuonType *result;
    switch ON_ABSTRACT_TYPE(attitude.type) {
      case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
        MuonCore *core = core_type->core;

        struct MuonCoreType *allocation;
        if ((allocation = core_type_allocate(engine, core)) == NULL)
          goto except;

        for (size_t i = 0; i < core_argc(core); i++) {
          MuonCoreMember member = core_at(core, i);

          MuonType *argument = core_type->argv[member.i];
          _Bool charge = attitude.charge ^ member.variance;
          Attitude next = {argument, charge};
          argument = extrusion_result(inductor, next, rank);

          allocation->argv[member.i] = argument;
        }

        MuonCoreType *core_result;
        if ((core_result = core_type_activate(allocation)) == NULL)
          goto except;
        result = &core_result->as_type;
        break;
      }

      case MUON_IMPLICIT_TYPE: {
        MuonImplicitType *copy;
        if ((copy = muon_implicit_type(engine, rank)) == NULL)
          goto except;
        result = &copy->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonInstanceType *instance_type) {
        // It still instantiates at its site, and only its rank changes
        MuonInstanceType *instance_result;
        if ((instance_result = muon_instance_type(
                 engine, rank, instance_type->site, instance_type->matter))
            == NULL)
          goto except;
        result = &instance_result->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
        struct MuonJoinType *object;
        if ((object = join_type_allocate(engine, join_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < join_type->argc; i++) {
          Attitude argument = {join_type->argv[i], attitude.charge};
          object->argv[i] = extrusion_result(inductor, argument, rank);
        }

        MuonJoinType *join_result;
        if ((join_result = join_type_activate(object)) == NULL)
          goto except;
        result = &join_result->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
        struct MuonMeetType *object;
        if ((object = meet_type_allocate(engine, meet_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < meet_type->argc; i++) {
          Attitude argument = {meet_type->argv[i], attitude.charge};
          object->argv[i] = extrusion_result(inductor, argument, rank);
        }

        MuonMeetType *meet_result;
        if ((meet_result = meet_type_activate(object)) == NULL)
          goto except;
        result = &meet_result->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
        struct MuonSchemeType *object;
        if ((object = scheme_type_allocate(engine, scheme_type->argc)) == NULL)
          goto except;

        // A lower bound is positive like the scheme itself, and an upper
        // bound is negative
        for (size_t i = 0; i < scheme_type->argc; i++) {
          MuonBinder binder = scheme_type->argv[i];
          Attitude join = {binder.join, attitude.charge};
          binder.join = extrusion_result(inductor, join, rank);
          Attitude meet = {binder.meet, !attitude.charge};
          binder.meet = extrusion_result(inductor, meet, rank);
          object->argv[i] = binder;
        }

        Attitude matter = {scheme_type->matter, attitude.charge};
        object->matter = extrusion_result(inductor, matter, rank);

        MuonSchemeType *scheme_result;
        if ((scheme_result = scheme_type_activate(object)) == NULL)
          goto except;
        result = &scheme_result->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonSkolemType *skolem_type) {
        // It decays: ub(ρ) if positive, lb(ρ) if negative
        MuonType *argument = (MuonType *[]) {
          skolem_type->meet, skolem_type->join
        }[attitude.charge];
        Attitude next = {argument, attitude.charge};
        result = extrusion_result(inductor, next, rank);
        break;
      }

      // Its rank is 0, so it's never walked
      case MUON_BOUND_TYPE:
        unreachable();
    }

    if (attitude.type->tag != MUON_INSTANCE_TYPE)
      if (extrusion_edge(inductor, attitude, result) == NULL)
        goto except;

    attitude = type_return(next = attitude);
    series_push(is_implicit_type(next.type) ? pending : series, next, result);
  } while (!attitude_isnull(attitude));

  return extrusion_result(inductor, root, rank);

except:
  while (!attitude_isnull(attitude = type_return(attitude)))
    ;
  return NULL;
}

MuonType *extrude(
    Inductor *inductor, MuonType *type, size_t rank, _Bool charge) {
  Attitude root = {type, charge};

  MuonType *result;
  if ((result = extrusion_result(inductor, root, rank)) != NULL)
    return result;

  // Each attitude extruded so far, linked through its series, with its result,
  // and each implicit type among them whose bounds aren't extruded yet
  Attitude complete = {};
  Attitude implicit = {};

  if ((result = extrusion_walk(inductor, root, rank, &complete, &implicit))
      == NULL)
    goto except;

  Attitude item;
  MuonType *copy;
  while (!attitude_isnull(item = series_pop(&implicit, &copy))) {
    assert(is_implicit_type(item.type));
    series_push(&complete, item, copy);

    // Each concrete bound the implicit type has on the side of its charge
    // moves into its copy, extruded. The copy has no other edge yet, so
    // nothing follows from these edges, and they're inserted directly.
    RuleIterator it = rule_iterator(inductor, item);
    const Rule *rule;
    while ((rule = rule_next(&it)) != NULL) {
      MuonType *next = rule->vertex[item.charge];

      if (is_implicit_type(next))
        continue;

      Attitude vertex = {next, item.charge};
      if ((next = extrusion_result(inductor, vertex, rank)) == NULL) {
        if ((next = extrusion_walk(inductor, vertex, rank, &complete, &implicit))
            == NULL)
          goto except;
      }

      // An explicit type must extrude to an explicit type
      assert(!is_implicit_type(next));

      vertex = (Attitude) {next, item.charge};
      if (extrusion_edge(inductor, vertex, copy) == NULL)
        goto except;
    }
  }

  // Enter each extrusion into the inductor
  while (!attitude_isnull(item = series_pop(&complete, &copy)))
    if (extrusion_record(inductor, item, rank, copy) == NULL)
      goto except;
  return result;

except:
  while (!attitude_isnull(series_pop(&complete, NULL)))
    ;
  while (!attitude_isnull(series_pop(&implicit, NULL)))
    ;
  return NULL;
}
