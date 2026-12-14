#include "extrude.h"

#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stdlib.h>

/// Record that extruding the @a root to the @a rank, at the @a charge, gives
/// the @a result, and return the @a result (or NULL on error)
static MuonType *extrusion_record(
    Inductor *inductor,
    MuonType *root,
    size_t rank,
    _Bool charge,
    MuonType *result) {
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
    .root = root, .rank = rank, .charge = charge, .result = result
  };
  return result;
}

/**
 * @brief Draw the edge between the @a type and its extrusion @a result, in a
 * position of the @a charge, and return the @a result (or NULL on error)
 *
 * The edge is @a type ⇒ @a result if positive, otherwise @a result ⇒ @a type.
 * Extrusion is bottom up, so the edges of the parts are drawn before the edge
 * of the whole, and together they're the decomposition of this edge. Nothing
 * else follows from them, so they're inserted directly.
 */
static MuonType *extrusion_edge(
    Inductor *inductor, MuonType *type, MuonType *result, _Bool charge) {
  if (type == result)
    return result;

  MuonType *source = charge ? result : type;
  MuonType *target = charge ? type : result;
  if (rule_search(inductor, source, target) != NULL)
    return result;
  if (rule_insert(inductor, source, target) == NULL)
    return NULL;
  return result;
}

// NOLINTNEXTLINE(misc-no-recursion)
MuonType *extrude(
    Inductor *inductor, MuonType *type, size_t rank, _Bool charge) {
  MuonEngine *engine = inductor->engine;

  if (type->rank <= rank)
    return type;

  // Each type is extruded once for each rank and charge
  for (size_t i = 0; i < inductor->extrusion_length; i++) {
    struct Extrusion extrusion = inductor->extrusion[i];
    if (extrusion.root == type && extrusion.rank == rank
        && extrusion.charge == charge)
      return extrusion.result;
  }

  MuonType *result;
  switch ON_ABSTRACT_TYPE(type) {
    case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
      MuonCore *core = core_type->core;

      struct MuonCoreType *allocation;
      if ((allocation = core_type_allocate(engine, core)) == NULL)
        return NULL;

      for (size_t i = 0; i < core_argc(core); i++) {
        MuonCoreMember member = core_at(core, i);
        MuonType *argument = core_type->argv[member.i];
        _Bool next_charge = charge ^ member.variance;
        if ((argument = extrude(inductor, argument, rank, next_charge)) == NULL)
          return NULL;
        allocation->argv[member.i] = argument;
      }

      MuonCoreType *core_result;
      if ((core_result = core_type_activate(allocation)) == NULL)
        return NULL;
      result = &core_result->as_type;
      break;
    }

    case MUON_IMPLICIT_TYPE: {
      MuonImplicitType *copy;
      if ((copy = muon_implicit_type(engine, rank)) == NULL)
        return NULL;
      result = &copy->as_type;

      // Record the copy before linking it, in case the type is reached again
      if (extrusion_record(inductor, type, rank, charge, result) == NULL)
        return NULL;

      // Link the copy to the type: type ⇒ copy if positive, otherwise copy ⇒
      // type. A bound that reaches the type from now on moves into the copy
      // along the link.
      if (extrusion_edge(inductor, type, result, charge) == NULL)
        return NULL;

      // Each concrete bound the type already has on that side moves into the
      // copy, extruded. The copy has no other edge yet, so nothing follows from
      // these edges, and they're inserted directly.
      RuleIterator it = rule_iterator(inductor, (Attitude) {type, charge});
      for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
        MuonType *bound = rule->vertex[charge];
        if (is_implicit_type(bound))
          continue;

        // A skolem type decays to a join or meet type, never an implicit type
        if ((bound = extrude(inductor, bound, rank, charge)) == NULL)
          return NULL;
        assert(!is_implicit_type(bound));

        MuonType *source = charge ? result : bound;
        MuonType *target = charge ? bound : result;
        if (rule_search(inductor, source, target) != NULL)
          continue;
        if (rule_insert(inductor, source, target) == NULL)
          return NULL;
      }
      return result;
    }

    case IS_CONCRETE_TYPE(MuonInstanceType *instance_type) {
      // It still instantiates at its site, and only its rank changes
      MuonInstanceType *instance_result;
      if ((instance_result = muon_instance_type(
               engine, rank, instance_type->site, instance_type->matter))
          == NULL)
        return NULL;

      // No edge is drawn: both are the same instantiation operator, not two
      // types of a value with a coercion between them
      result = &instance_result->as_type;
      return extrusion_record(inductor, type, rank, charge, result);
    }

    case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
      struct MuonJoinType *allocation;
      if ((allocation = join_type_allocate(engine, join_type->argc)) == NULL)
        return NULL;

      for (size_t i = 0; i < join_type->argc; i++) {
        MuonType *argument = join_type->argv[i];
        if ((argument = extrude(inductor, argument, rank, charge)) == NULL)
          return NULL;
        allocation->argv[i] = argument;
      }

      MuonJoinType *join_result;
      if ((join_result = join_type_activate(allocation)) == NULL)
        return NULL;
      result = &join_result->as_type;
      break;
    }

    case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
      struct MuonMeetType *allocation;
      if ((allocation = meet_type_allocate(engine, meet_type->argc)) == NULL)
        return NULL;

      for (size_t i = 0; i < meet_type->argc; i++) {
        MuonType *argument = meet_type->argv[i];
        if ((argument = extrude(inductor, argument, rank, charge)) == NULL)
          return NULL;
        allocation->argv[i] = argument;
      }

      MuonMeetType *meet_result;
      if ((meet_result = meet_type_activate(allocation)) == NULL)
        return NULL;
      result = &meet_result->as_type;
      break;
    }

    case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
      struct MuonSchemeType *allocation;
      if ((allocation = scheme_type_allocate(engine, scheme_type->argc))
          == NULL)
        return NULL;

      // A lower bound is positive like the scheme itself, and an upper bound is
      // negative
      for (size_t i = 0; i < scheme_type->argc; i++) {
        MuonBinder binder = scheme_type->argv[i];
        if ((binder.join = extrude(inductor, binder.join, rank, charge))
            == NULL)
          return NULL;
        if ((binder.meet = extrude(inductor, binder.meet, rank, !charge))
            == NULL)
          return NULL;
        allocation->argv[i] = binder;
      }

      MuonType *matter = scheme_type->matter;
      if ((matter = extrude(inductor, matter, rank, charge)) == NULL)
        return NULL;
      allocation->matter = matter;

      MuonSchemeType *scheme_result;
      if ((scheme_result = scheme_type_activate(allocation)) == NULL)
        return NULL;
      result = &scheme_result->as_type;
      break;
    }

    case IS_CONCRETE_TYPE(MuonSkolemType *skolem_type) {
      // It decays: ub(ρ) if positive, lb(ρ) if negative
      MuonType *next = ((
          MuonType *[]) {skolem_type->meet, skolem_type->join})[charge];
      if ((result = extrude(inductor, next, rank, charge)) == NULL)
        return NULL;
      break;
    }

    // Its rank is 0, so it was returned above
    case MUON_BOUND_TYPE:
      __builtin_unreachable();
  }

  if (extrusion_edge(inductor, type, result, charge) == NULL)
    return NULL;
  return extrusion_record(inductor, type, rank, charge, result);
}
