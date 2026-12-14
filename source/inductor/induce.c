#include "induce.h"

#include "common.h"
#include "scheme.h"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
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

/**
 * @brief Return the @a type extruded to the @a rank, in a position of the
 * @a charge (or NULL on error)
 *
 * A skolem type in it decays to its bound, and an implicit type is copied. A
 * bound type's rank is 0, so it's never extruded: a scheme is rebuilt around
 * it exactly as a core type is around its members.
 */
// NOLINTNEXTLINE(misc-no-recursion)
static MuonType *extrude(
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

/// Restrain @a source <: @a target for the @a reason, deferring each coercion
/// that follows from it, and return 0 (or -1 on error)
static int coerce_step(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason) {
  assert(source->tag != MUON_INSTANCE_TYPE);

  // Each edge inserted here takes the reason
  inductor->reason = reason;

  // A bound type only ever exists inside the scheme that binds it
  assert(source->rise == 0 && target->rise == 0);

  // A scheme type shouldn't appear as a target unless we're dealing with a
  // higher ranked type, which we don't support at the moment
  assert(target->tag != MUON_SCHEME_TYPE);

  // Whatever moves into an implicit type or an instantiation site is extruded
  // to its rank
  if ((target->tag == MUON_IMPLICIT_TYPE || target->tag == MUON_INSTANCE_TYPE)
      && source->rank > target->rank) {
    if ((source = extrude(inductor, source, target->rank, 0)) == NULL)
      return -1;
  } else if (is_implicit_type(source) && target->rank > source->rank) {
    if ((target = extrude(inductor, target, source->rank, 1)) == NULL)
      return -1;
  }

  if (source == target)
    return 0;

  if (rule_search(inductor, source, target) != NULL)
    return 0;

  // Make ⟨source ⇒ target⟩ first, so a cycle back to it stops here
  if (rule_insert(inductor, source, target) == NULL)
    return -1;

  if (is_implicit_type(source) && !is_implicit_type(target)) {
    // ∀(τ) | ∃⟨τ ⇒ source⟩, restrain τ ⇒ target
    RuleIterator it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (coerce(inductor, rule->source, target, reason) == -1)
        return -1;
    }
    return 0;
  }

  if (!is_implicit_type(source) && is_implicit_type(target)) {
    // ∀(τ) | ∃⟨target ⇒ τ⟩, restrain source ⇒ τ
    RuleIterator it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (coerce(inductor, source, rule->target, reason) == -1)
        return -1;
    }
    return 0;
  }

  if (is_implicit_type(source) && is_implicit_type(target)) {
    // ∀(τ) | ∃⟨τ ⇒ source⟩ and τ isn't an implicit type, restrain τ ⇒ target
    RuleIterator it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (is_implicit_type(rule->source))
        continue;
      if (coerce(inductor, rule->source, target, reason) == -1)
        return -1;
    }

    // ∀(τ) | ∃⟨target ⇒ τ⟩ and τ isn't an implicit type, restrain source ⇒ τ
    it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (is_implicit_type(rule->target))
        continue;
      if (coerce(inductor, source, rule->target, reason) == -1)
        return -1;
    }
    return 0;
  }

  // A skolem type is read as its bounds, ub(ρ) on the left and lb(ρ) on the
  // right, except against itself
  MuonSkolemType *source_skolem = muon_type_cast(source, source_skolem);
  MuonSkolemType *target_skolem = muon_type_cast(target, target_skolem);
  if (source_skolem != NULL || target_skolem != NULL) {
    MuonType *next_source = source;
    if (source_skolem != NULL)
      next_source = source_skolem->meet;

    MuonType *next_target = target;
    if (target_skolem != NULL)
      next_target = target_skolem->join;

    return coerce(inductor, next_source, next_target, reason);
  }

  // S <: ⊤ and ⊥ <: T always hold
  if (is_object_type(target) || is_bottom_type(source))
    return 0;

  // Otherwise ⊤ <: T and S <: ⊥ never do
  if (is_object_type(source) || is_bottom_type(target)) {
    fprintf(stderr, "Type mismatch. Expected ");
    muon_type_debug(target);
    fprintf(stderr, " but got ");
    muon_type_debug(source);
    fprintf(stderr, "\n");
    abort();
  }

  // TODO: defer a meet on the left or a join on the right
  if (source->tag == MUON_MEET_TYPE || target->tag == MUON_JOIN_TYPE) {
    fprintf(stderr, "Unsupported: meet on the left or join on the right\n");
    abort();
  }

  MuonJoinType *join_type;
  if ((join_type = muon_type_cast(source, join_type)) != NULL) {
    for (size_t i = 0; i < join_type->argc; i++) {
      MuonType *argument = join_type->argv[i];
      if (coerce(inductor, argument, target, reason) == -1)
        return -1;
    }
    return 0;
  }

  MuonMeetType *meet_type;
  if ((meet_type = muon_type_cast(target, meet_type)) != NULL) {
    for (size_t i = 0; i < meet_type->argc; i++) {
      MuonType *argument = meet_type->argv[i];
      if (coerce(inductor, source, argument, reason) == -1)
        return -1;
    }
    return 0;
  }

  // S <: Instance(T): if S is a scheme type then instantiate it to S′ and
  // restrain S′ <: T where T is the matter. Otherwise S <: T, as M <: ∀a. M.
  MuonInstanceType *instance_type;
  if ((instance_type = muon_type_cast(target, instance_type)) != NULL) {
    MuonSchemeType *scheme_type;
    if ((scheme_type = muon_type_cast(source, scheme_type)) == NULL)
      return coerce(inductor, source, instance_type->matter, reason);

    MuonEngine *engine = inductor->engine;

    // Each variable becomes a fresh implicit type α at the site
    MuonType *argv[scheme_type->argc + 1];
    for (size_t i = 0; i < scheme_type->argc; i++) {
      MuonImplicitType *argument;
      if ((argument = muon_implicit_type(engine, instance_type->site)) == NULL)
        return -1;
      argv[i] = &argument->as_type;
    }

    MuonType *matter;
    if ((matter = scheme_open(inductor->engine, scheme_type, argv)) == NULL)
      return -1;

    MuonBinder binderv[scheme_type->argc + 1];
    for (size_t i = 0; i < scheme_type->argc; i++) {
      MuonBinder binder = scheme_type->argv[i];
      binder.join = open_result(binder.join, 1);
      binder.meet = open_result(binder.meet, 1);
      binderv[i] = binder;
    }

    scheme_close(scheme_type);

    // ∀(L <: a <: U), restrain L <: α <: U where α is the instance of a
    for (size_t i = 0; i < scheme_type->argc; i++) {
      if (!is_bottom_type(binderv[i].join)) {
        if (coerce(inductor, binderv[i].join, argv[i], reason) == -1)
          return -1;
      }

      if (!is_object_type(binderv[i].meet)) {
        if (coerce(inductor, argv[i], binderv[i].meet, reason) == -1)
          return -1;
      }
    }

    return coerce(inductor, matter, instance_type->matter, reason);
  }

  // P <: M never holds for a scheme type P with variables
  if (source->tag == MUON_SCHEME_TYPE) {
    fprintf(stderr, "Type mismatch. A scheme type isn't a subtype of ");
    muon_type_debug(target);
    fprintf(stderr, "\n");
    abort();
  }

  MuonCoreType *core_source = muon_type_cast(source, core_source);
  assert(core_source != NULL);

  MuonCoreType *core_target = muon_type_cast(target, core_target);
  assert(core_target != NULL);

  if (core_source->core != core_target->core) {
    fprintf(stderr, "Type mismatch. Expected ");
    muon_core_debug(core_target->core);
    fprintf(stderr, " but got ");
    muon_core_debug(core_source->core);
    fprintf(stderr, "\n");
    abort();
  }

  MuonCore *core = core_source->core;
  for (size_t i = 0; i < core_argc(core); i++) {
    MuonType *next_source = core_source->argv[i];
    MuonType *next_target = core_target->argv[i];

    _Bool variance = core_at(core, i).variance;
    if (variance) {
      MuonType *t = next_source;
      next_source = next_target;
      next_target = t;
    }

    if (coerce(inductor, next_source, next_target, reason) == -1)
      return -1;
  }

  return 0;
}

int coerce_type(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason) {
  if (coerce(inductor, source, target, reason) == -1)
    return -1;

  while (inductor->restraint_length > 0) {
    struct Restraint restraint =
        inductor->restraint[--inductor->restraint_length];
    if (coerce_step(
            inductor, restraint.source, restraint.target, restraint.reason)
        == -1) {
      inductor->restraint_length = 0;
      return -1;
    }
  }
  return 0;
}
