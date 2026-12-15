#include "adjust.h"

#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stdlib.h>

/// An adjustment of types to a rank in progress
typedef struct {
  Inductor *inductor;

  /// The rank each type is adjusted to
  size_t rank;

  /// Each attitude adjusted so far, linked through its series, with its result,
  /// other than an implicit type whose bounds aren't adjusted yet
  Attitude complete;

  /// Each implicit type adjusted so far whose bounds aren't adjusted yet,
  /// linked the same way
  Attitude implicit;
} Adjuster;

/// Record in the inductor that adjusting the @a root gives the @a result, and
/// return the @a result (or NULL on error)
static MuonType *adjustment_record(
    Adjuster *adjuster, Attitude root, MuonType *result) {
  Inductor *inductor = adjuster->inductor;
  if (inductor->adjustment_length >= inductor->adjustment_volume) {
    size_t volume = inductor->adjustment_volume;
    if (rare(__builtin_mul_overflow(volume, 2, &volume)))
      return errno = ENOMEM, NULL;

    size_t size;
    if (rare(__builtin_mul_overflow(volume, sizeof(struct Adjustment), &size)))
      return errno = ENOMEM, NULL;

    struct Adjustment *data;
    if ((data = realloc(inductor->adjustment, size)) == NULL)
      return NULL;
    inductor->adjustment = data;

    inductor->adjustment_volume = volume;
  }

  inductor->adjustment[inductor->adjustment_length++] = (struct Adjustment) {
    .root = root.type,
    .rank = adjuster->rank,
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
static MuonType *adjustment_edge(
    Adjuster *adjuster, Attitude attitude, MuonType *result) {
  Inductor *inductor = adjuster->inductor;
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

/// Return the <em>i</em>th type in the @a origin that's adjusted with it
static inline Attitude adjustment_at(Attitude origin, size_t i) {
  // An instance type's matter isn't adjusted
  if (origin.type->tag == MUON_INSTANCE_TYPE)
    return (Attitude) {};
  return type_at(origin, i);
}

/**
 * @brief Return the adjustment of the @a attitude, or NULL if it hasn't been
 * made
 *
 * A type no deeper than the rank is its own adjustment. The @a attitude mustn't
 * be on a walk in progress, as its series is in use as a cursor then.
 */
static MuonType *adjustment_result(
    const Adjuster *adjuster, Attitude attitude) {
  const Inductor *inductor = adjuster->inductor;
  size_t rank = adjuster->rank;

  if (attitude.type->rank <= rank)
    return attitude.type;

  MuonType *result;
  if ((result = type_series(attitude)->result) != NULL)
    return result;

  for (size_t i = 0; i < inductor->adjustment_length; i++) {
    struct Adjustment adjustment = inductor->adjustment[i];
    if (adjustment.root == attitude.type && adjustment.rank == rank
        && adjustment.charge == attitude.charge)
      return adjustment.result;
  }
  return NULL;
}

/**
 * @brief Return the @a root adjusted, adjusting each type in it that isn't
 * adjusted yet (or NULL on error)
 *
 * An implicit type in it is copied, but its bounds aren't adjusted.
 */
static MuonType *adjustment_walk(Adjuster *adjuster, Attitude root) {
  MuonEngine *engine = adjuster->inductor->engine;

  Attitude attitude = type_continue((Attitude) {}, root);
  do {
    Attitude next = adjustment_at(attitude, type_cursor(attitude)->i++);
    if (!attitude_isnull(next)) {
      if (adjustment_result(adjuster, next) == NULL)
        attitude = type_continue(attitude, next);
      continue;
    }

    // Each type in this one is adjusted, so rebuild it with each result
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
          argument = adjustment_result(adjuster, next);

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
        if ((copy = muon_implicit_type(engine, adjuster->rank)) == NULL)
          goto except;
        result = &copy->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonInstanceType *instance_type) {
        // It still instantiates at its site, and only its rank changes
        MuonInstanceType *instance_result;
        if ((instance_result = muon_instance_type(
                 engine, adjuster->rank, instance_type->site, instance_type->matter))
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
          object->argv[i] = adjustment_result(adjuster, argument);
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
          object->argv[i] = adjustment_result(adjuster, argument);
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
          binder.join = adjustment_result(adjuster, join);
          Attitude meet = {binder.meet, !attitude.charge};
          binder.meet = adjustment_result(adjuster, meet);
          object->argv[i] = binder;
        }

        Attitude matter = {scheme_type->matter, attitude.charge};
        object->matter = adjustment_result(adjuster, matter);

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
        result = adjustment_result(adjuster, next);
        break;
      }

      // Its rank is 0, so it's never walked
      case MUON_BOUND_TYPE:
        unreachable();
    }

    if (attitude.type->tag != MUON_INSTANCE_TYPE)
      if (adjustment_edge(adjuster, attitude, result) == NULL)
        goto except;

    attitude = type_return(next = attitude);
    Attitude *series = (Attitude *[]) {
      &adjuster->complete, &adjuster->implicit
    }[is_implicit_type(next.type)];
    series_push(series, next, result);
  } while (!attitude_isnull(attitude));

  return adjustment_result(adjuster, root);

except:
  while (!attitude_isnull(attitude = type_return(attitude)))
    ;
  return NULL;
}

MuonType *adjust(
    Inductor *inductor, MuonType *type, size_t rank, _Bool charge) {
  Adjuster adjuster = {.inductor = inductor, .rank = rank};
  Attitude root = {type, charge};

  MuonType *result;
  if ((result = adjustment_result(&adjuster, root)) != NULL)
    return result;

  if ((result = adjustment_walk(&adjuster, root)) == NULL)
    goto except;

  Attitude item;
  MuonType *copy;
  while (!attitude_isnull(item = series_pop(&adjuster.implicit, &copy))) {
    assert(is_implicit_type(item.type));
    series_push(&adjuster.complete, item, copy);

    // Each concrete bound the implicit type has on the side of its charge
    // moves into its copy, adjusted. The copy has no other edge yet, so
    // nothing follows from these edges, and they're inserted directly.
    RuleIterator it = rule_iterator(inductor, item);
    const Rule *rule;
    while ((rule = rule_next(&it)) != NULL) {
      MuonType *next = rule->vertex[item.charge];

      if (is_implicit_type(next))
        continue;

      Attitude vertex = {next, item.charge};
      if ((next = adjustment_result(&adjuster, vertex)) == NULL) {
        if ((next = adjustment_walk(&adjuster, vertex)) == NULL)
          goto except;
      }

      // An explicit type must adjust to an explicit type
      assert(!is_implicit_type(next));

      vertex = (Attitude) {next, item.charge};
      if (adjustment_edge(&adjuster, vertex, copy) == NULL)
        goto except;
    }
  }

  // Enter each adjustment into the inductor
  while (!attitude_isnull(item = series_pop(&adjuster.complete, &copy)))
    if (adjustment_record(&adjuster, item, copy) == NULL)
      goto except;
  return result;

except:
  while (!attitude_isnull(series_pop(&adjuster.complete, NULL)))
    ;
  while (!attitude_isnull(series_pop(&adjuster.implicit, NULL)))
    ;
  return NULL;
}
