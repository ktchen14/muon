#include "adjust.h"

#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stdlib.h>

/// An adjustment of types to a rank in progress
typedef struct {
  Inductor *inductor;

  /// Rank to adjust each type to
  size_t rank;

  /// Series of each complete (adjusted) type in the adjustment
  Attitude complete;

  /// Series of each unadjusted implicit type in the adjustment
  Attitude implicit;

  /// Each type whose adjustment was found in the inductor, so it isn't
  /// recorded again, linked the same way
  Attitude found;
} Adjuster;

/// Return the hash code of an adjustment with the @a attitude and @a rank
[[gnu::const]] static Hash adjustment_hash(Attitude attitude, size_t rank) {
  return hash_continue(attitude_hash(attitude), rank) | ~((Hash) -1 >> 1);
}

/// Return whether the @a adjustment is of the @a attitude to the @a rank
[[gnu::const]] static _Bool adjustment_eq(
    Adjustment adjustment, Attitude attitude, size_t rank) {
  return attitude_eq(adjustment.root, attitude) && adjustment.rank == rank;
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
  size_t offset;
  if (rule_search(inductor, source, target, &offset) != NULL)
    return result;
  // TODO: Should this insert bounds? Yes: if an end is an implicit type, then
  // the adjustment has to be in the closure like the type it's copied from. If
  // both are explicit types, there's no bound to insert.
  if (rule_insert(inductor, source, target, offset) == NULL)
    return NULL;
  return result;
}

/// Return the result of the @a attitude in the @a adjuster
[[gnu::pure]] static MuonType *adjust_result(Attitude attitude, size_t rank) {
  if (attitude.type->rank <= rank)
    return attitude.type;
  return type_series(attitude)->result;
}

/**
 * @brief Return the @a root adjusted, adjusting each type in it that isn't
 * adjusted yet (or NULL on error)
 *
 * The @a root itself must not be adjusted yet. An implicit type in it is
 * copied, but its bounds aren't adjusted.
 */
static MuonType *adjust_step(Adjuster *adjuster, Attitude root) {
  const Inductor *inductor = adjuster->inductor;
  MuonEngine *engine = inductor->engine;

  Hash hash = adjustment_hash(root, adjuster->rank);

  const Adjustment *item;
  for (size_t i = 0; (item = hash_at(inductor->adjustment, hash, i)) != NULL; i++) {
    if (item->hash != hash)
      continue;

    if (!adjustment_eq(*item, root, adjuster->rank))
      continue;

    type_attach(&adjuster->found, root, item->result);
    return item->result;
  }

  Attitude attitude = type_continue((Attitude) {}, root);
  do {
    // An instance type's matter isn't adjusted
    if (attitude.type->tag != MUON_INSTANCE_TYPE) {
      Attitude next = type_at(attitude, type_cursor(attitude)->i++);

      if (!attitude_none(next)) {
        if (adjust_result(next, adjuster->rank) != NULL)
          continue;

        hash = adjustment_hash(next, adjuster->rank);
        for (size_t i = 0; (item = hash_at(inductor->adjustment, hash, i)) != NULL; i++) {
          if (item->hash != hash)
            continue;

          if (!adjustment_eq(*item, next, adjuster->rank))
            continue;

          type_attach(&adjuster->found, next, item->result);
          goto found;
        }

        attitude = type_continue(attitude, next);

      found:
        continue;
      }
    }

    // Reconstruct the adjusted type on return
    Attitude *series = &adjuster->complete;
    MuonType *result;
    switch ON_ABSTRACT_TYPE(attitude.type) {
      case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
        MuonCore *core = core_type->core;

        struct MuonCoreType *object;
        if ((object = core_type_allocate(engine, core)) == NULL)
          goto except;

        for (size_t i = 0; i < core_argc(core); i++) {
          MuonCoreMember member = core_at(core, i);

          MuonType *argument = core_type->argv[member.i];
          _Bool charge = attitude.charge ^ member.variance;
          argument = adjust_result((Attitude) {argument, charge}, adjuster->rank);

          object->argv[member.i] = argument;
        }

        if ((core_type = core_type_activate(object)) == NULL)
          goto except;
        result = &core_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonImplicitType *implicit_type) {
        series = &adjuster->implicit;

        size_t rank = adjuster->rank;
        if ((implicit_type = muon_implicit_type(engine, rank)) == NULL)
          goto except;
        result = &implicit_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonInstanceType *instance_type) {
        if ((instance_type = muon_instance_type(
                 engine, adjuster->rank, instance_type->matter))
            == NULL)
          goto except;
        result = &instance_type->as_type;
        goto next;
      }

      case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
        struct MuonJoinType *object;
        if ((object = join_type_allocate(engine, join_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < join_type->argc; i++) {
          MuonType *argument = join_type->argv[i];
          object->argv[i] = adjust_result(
              (Attitude) {argument, attitude.charge}, adjuster->rank);
        }

        if ((join_type = join_type_activate(object)) == NULL)
          goto except;
        result = &join_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
        struct MuonMeetType *object;
        if ((object = meet_type_allocate(engine, meet_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < meet_type->argc; i++) {
          MuonType *argument = meet_type->argv[i];
          object->argv[i] = adjust_result(
              (Attitude) {argument, attitude.charge}, adjuster->rank);
        }

        if ((meet_type = meet_type_activate(object)) == NULL)
          goto except;
        result = &meet_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
        struct MuonSchemeType *object;
        if ((object = scheme_type_allocate(engine, scheme_type->argc)) == NULL)
          goto except;

        // A lower bound is positive like the scheme itself, and an upper
        // bound is negative
        for (size_t i = 0; i < scheme_type->argc; i++) {
          MuonBinder argument = scheme_type->argv[i];
          argument.join = adjust_result(
              (Attitude) {argument.join, attitude.charge}, adjuster->rank);
          argument.meet = adjust_result(
              (Attitude) {argument.meet, !attitude.charge}, adjuster->rank);
          object->argv[i] = argument;
        }

        MuonType *matter = scheme_type->matter;
        object->matter = adjust_result(
            (Attitude) {matter, attitude.charge}, adjuster->rank);

        if ((scheme_type = scheme_type_activate(object)) == NULL)
          goto except;
        result = &scheme_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonSkolemType *skolem_type) {
        MuonType *argument = (MuonType *[]) {
          skolem_type->meet, skolem_type->join
        }[attitude.charge];
        result = adjust_result((Attitude) {argument, attitude.charge}, adjuster->rank);
        goto next;
      }

      // Its rank is 0, so it's never walked
      case MUON_BOUND_TYPE:
        unreachable();
    }

    if (adjustment_edge(adjuster, attitude, result) == NULL)
      goto except;

  next:
    Attitude next;
    attitude = type_return(next = attitude);
    type_attach(series, next, result);
  } while (!attitude_none(attitude));

  return adjust_result(root, adjuster->rank);

except:
  while (!attitude_none(attitude = type_return(attitude)))
    ;
  return NULL;
}

MuonType *adjust(
    Inductor *inductor, MuonType *type, size_t rank, _Bool charge) {
  assert(type->rank > rank);

  Adjuster adjuster = {.inductor = inductor, .rank = rank};

  MuonType *result;
  if ((result = adjust_step(&adjuster, (Attitude) {type, charge})) == NULL)
    goto except;

  while (!attitude_none(adjuster.implicit)) {
    MuonType *result;
    Attitude attitude = series_pop(&adjuster.implicit, &result);
    assert(is_implicit_type(result));

    auto type = muon_type_cast(attitude.type, MuonImplicitType *);
    assert(type != NULL);

    type_attach(&adjuster.complete, attitude, result);

    for (size_t i = 0; i < vertex_length(type, attitude.charge); i++) {
      MuonType *vertex = dart_vertex_at(inductor, type, attitude.charge, i);

      Attitude next = {vertex, attitude.charge};

      // The vertex can be a bound of the result as it is
      if (is_implicit_type(vertex) || vertex->rank <= rank) {
        if (adjustment_edge(&adjuster, next, result) == NULL)
          goto except;
        continue;
      }

      // The vertex may already be adjusted as part of another type
      MuonType *argument = type_series(next)->result;
      if (argument == NULL
          && (argument = adjust_step(&adjuster, next)) == NULL)
        goto except;
      next.type = argument;

      // An explicit type must adjust to an explicit type
      assert(!is_implicit_type(next.type));

      if (adjustment_edge(&adjuster, next, result) == NULL)
        goto except;

      // The rule between the vertex and the result is the path through the
      // vertex's adjustment. It isn't a bound.
      MuonType *source = attitude.charge ? result : vertex;
      MuonType *target = attitude.charge ? vertex : result;

      size_t offset;
      if (rule_search(inductor, source, target, &offset) != NULL)
        continue;

      Rule *rule;
      // TODO: Should this insert bounds? No: the vertex's rank is too high for
      // it to be a bound of the result. Its adjustment is the bound instead.
      if ((rule = rule_just_insert(inductor, source, target, offset)) == NULL)
        goto except;
      rule->center = next.type;
    }
  }

  // Record each complete adjustment in the inductor
  while (!attitude_none(adjuster.complete)) {
    MuonType *result;
    Attitude attitude = series_pop(&adjuster.complete, &result);

    Hash hash = adjustment_hash(attitude, rank);
    Adjustment adjustment = {
      .hash = hash, .root = attitude, .rank = rank, .result = result
    };

    size_t i = 0;
    while (hash_at(inductor->adjustment, hash, i) != NULL)
      i++;

    auto vector = inductor->adjustment;
    if ((vector = hash_insert(vector, &adjustment, i)) == NULL)
      goto except;
    inductor->adjustment = vector;
  }

  while (!attitude_none(adjuster.found))
    series_pop(&adjuster.found, NULL);

  return result;

except:
  while (!attitude_none(series_pop(&adjuster.complete, NULL)))
    ;
  while (!attitude_none(series_pop(&adjuster.implicit, NULL)))
    ;
  while (!attitude_none(series_pop(&adjuster.found, NULL)))
    ;
  return NULL;
}
