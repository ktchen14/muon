#include "induce.h"

#include "common.h"
#include "scheme.h"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/// A scheme being rebuilt by extrusion: the @a source and its @a image
typedef struct Frame {
  const struct Frame *next;
  MuonSchemeType *source;
  struct MuonSchemeType *image;
} Frame;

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
    .root = root,
    .rank = rank,
    .charge = charge,
    .result = result,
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
 * Each @a frame is a scheme being rebuilt around the @a type: a variable it
 * binds becomes the image's variable instead of decaying.
 */
// NOLINTNEXTLINE(misc-no-recursion)
static MuonType *extrude(
    Inductor *inductor,
    MuonType *type,
    size_t rank,
    _Bool charge,
    const Frame *frame) {
  MuonEngine *engine = inductor->engine;

  if (type->newrank <= rank)
    return type;

  // An implicit type, an instantiation site, or an outermost scheme type is
  // extruded from its root, once for each rank and charge
  MuonType *root = type;
  if (type->tag == MUON_IMPLICIT_TYPE || type->tag == MUON_INSTANCE_TYPE
      || (type->tag == MUON_SCHEME_TYPE && frame == NULL)) {
    for (size_t i = 0; i < inductor->extrusion_length; i++) {
      if (inductor->extrusion[i].result == type) {
        root = inductor->extrusion[i].root;
        break;
      }
    }

    for (size_t i = 0; i < inductor->extrusion_length; i++) {
      struct Extrusion extrusion = inductor->extrusion[i];
      if (extrusion.root == root && extrusion.rank == rank
          && extrusion.charge == charge)
        return extrusion.result;
    }
  }

  switch ON_ABSTRACT_TYPE(root) {
    case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
      MuonCore *core = core_type->core;
      MuonType *argv[core_argc(core) + 1];
      for (size_t i = 0; i < core_argc(core); i++) {
        MuonCoreMember member = core_at(core, i);
        MuonType *argument = core_type->argv[member.i];
        _Bool next_charge = charge ^ member.variance;
        if ((argv[member.i] = extrude(
                 inductor, argument, rank, next_charge, frame))
            == NULL)
          return NULL;
      }

      MuonCoreType *result;
      if ((result = muon_core_type(engine, core, argv)) == NULL)
        return NULL;
      return extrusion_edge(inductor, type, &result->as_type, charge);
    }

    case IS_CONCRETE_TYPE(MuonImplicitType *implicit_type) {
      // The copy is in the scope of the rank that the root's scope is in
      MuonSchemeType *scope = implicit_type->open_scheme;
      while (scheme_rank(scope) > rank)
        scope = scope->outer;
      assert(scheme_rank(scope) == rank);

      MuonImplicitType *copy;
      if ((copy = muon_implicit_type(engine, scope)) == NULL)
        return NULL;
      MuonType *result = &copy->as_type;

      // Record the copy before linking it, in case the root is reached again
      if (extrusion_record(inductor, root, rank, charge, result) == NULL)
        return NULL;

      // Link the copy to its root: root ⇒ copy if positive, otherwise copy ⇒
      // root. A bound that reaches the root from now on moves into the copy
      // along the link.
      if (extrusion_edge(inductor, root, result, charge) == NULL)
        return NULL;

      // Each concrete bound the root already has on that side moves into the
      // copy, extruded. The copy has no other edge yet, so nothing follows from
      // these edges, and they're inserted directly.
      RuleIterator it = rule_iterator(inductor, (Attitude) {root, charge});
      for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
        MuonType *bound = rule->vertex[charge];
        if (is_implicit_type(bound))
          continue;

        // A variable decays to a join or meet type, never an implicit type
        if ((bound = extrude(inductor, bound, rank, charge, NULL)) == NULL)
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
      MuonInstanceType *instance_result;
      if ((instance_result = muon_instance_type(
               engine, instance_type->open_scheme, instance_type->matter))
          == NULL)
        return NULL;

      // Only its rank changes, and it's found from its root after that. No
      // edge is drawn: both are the same instantiation operator, not two types
      // of a value with a coercion between them.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-qual"
      ((struct MuonType *) &instance_result->as_type)->newrank = rank;
#pragma GCC diagnostic pop

      MuonType *result = &instance_result->as_type;
      return extrusion_record(inductor, root, rank, charge, result);
    }

    case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
      MuonType *argv[join_type->argc + 1];
      for (size_t i = 0; i < join_type->argc; i++) {
        MuonType *argument = join_type->argv[i];
        if ((argv[i] = extrude(inductor, argument, rank, charge, frame))
            == NULL)
          return NULL;
      }

      MuonJoinType *result;
      if ((result = muon_join_type(engine, join_type->argc, argv)) == NULL)
        return NULL;
      return extrusion_edge(inductor, type, &result->as_type, charge);
    }

    case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
      MuonType *argv[meet_type->argc + 1];
      for (size_t i = 0; i < meet_type->argc; i++) {
        MuonType *argument = meet_type->argv[i];
        if ((argv[i] = extrude(inductor, argument, rank, charge, frame))
            == NULL)
          return NULL;
      }

      MuonMeetType *result;
      if ((result = muon_meet_type(engine, meet_type->argc, argv)) == NULL)
        return NULL;
      return extrusion_edge(inductor, type, &result->as_type, charge);
    }

    case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
      // Rebuild it with fresh variables. Its parent is the image of the scheme
      // it's nested in, or NULL if it's outermost.
      MuonSchemeType *parent = frame == NULL ? NULL : frame->image;
      struct MuonSchemeType *allocation;
      if ((allocation = scheme_type_allocate(engine, parent, scheme_type->argc))
          == NULL)
        return NULL;
      Frame next_frame = {frame, scheme_type, allocation};

      for (size_t i = 0; i < scheme_type->argc; i++) {
        MuonVariableType *variable = scheme_type->argv[i];

        // A bound can't yet mention a variable of its own scheme (as in
        // substitute), and a lower bound is positive like the scheme itself
        MuonType *join, *meet;
        if ((join = extrude(inductor, variable->join, rank, charge, frame))
            == NULL)
          return NULL;
        if ((meet = extrude(inductor, variable->meet, rank, !charge, frame))
            == NULL)
          return NULL;

        MuonVariableType *argument;
        if ((argument = muon_variable_type(
                 engine, allocation, variable->name, join, meet))
            == NULL)
          return NULL;
        allocation->argv[i] = argument;
      }

      if ((allocation->matter = extrude(
               inductor, scheme_type->matter, rank, charge, &next_frame))
          == NULL)
        return NULL;

      MuonSchemeType *scheme_result;
      if ((scheme_result = scheme_type_activate(allocation)) == NULL)
        return NULL;
      MuonType *result = &scheme_result->as_type;

      // TODO: the matter's edge relates each variable to its image, but no edge
      // records that; decide whether to draw V ⇒ V′ for each bound variable or
      // to read the scheme's edge as a renaming
      if (extrusion_edge(inductor, type, result, charge) == NULL)
        return NULL;

      if (frame != NULL)
        return result;
      return extrusion_record(inductor, root, rank, charge, result);
    }

    case IS_CONCRETE_TYPE(MuonVariableType *variable_type) {
      // A variable of a scheme being rebuilt becomes the image's variable
      for (const Frame *next = frame; next != NULL; next = next->next) {
        if (variable_type->scheme != next->source)
          continue;
        // TODO: no edge V ⇒ V′ is drawn here (see the scheme above)
        for (size_t i = 0; i < next->source->argc; i++) {
          if (next->source->argv[i] == variable_type)
            return &next->image->argv[i]->as_type;
        }
        __builtin_unreachable();
      }

      // Otherwise it decays: ub(V) if positive, lb(V) if negative
      MuonType *next = charge ? variable_type->join : variable_type->meet;
      MuonType *result;
      if ((result = extrude(inductor, next, rank, charge, frame)) == NULL)
        return NULL;
      return extrusion_edge(inductor, type, result, charge);
    }
  }
}

// NOLINTNEXTLINE(misc-no-recursion)
int type_restrain(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason) {
  // A scheme type shouldn't appear as a target unless we're dealing with a
  // higher ranked type, which we don't support at the moment
  assert(target->tag != MUON_SCHEME_TYPE);

  // An instantiation site is a use: it's never a source
  assert(source->tag != MUON_INSTANCE_TYPE);

  // Whatever moves into an implicit type or an instantiation site is extruded
  // to its rank
  if ((target->tag == MUON_IMPLICIT_TYPE || target->tag == MUON_INSTANCE_TYPE)
      && source->newrank > target->newrank) {
    if ((source = extrude(inductor, source, target->newrank, 0, NULL)) == NULL)
      return -1;
  } else if (is_implicit_type(source) && target->newrank > source->newrank) {
    if ((target = extrude(inductor, target, source->newrank, 1, NULL)) == NULL)
      return -1;
  }

  if (source == target)
    return 0;

  if (rule_search(inductor, source, target) != NULL)
    return 0;

  // Make ⟨source ⇒ target⟩ here in case of recursion
  Rule *result;
  if ((result = rule_insert(inductor, source, target)) == NULL)
    return -1;
  result->reason = reason;

  if (is_implicit_type(source) && !is_implicit_type(target)) {
    // ∀(τ) | ∃⟨τ ⇒ source⟩, restrain τ ⇒ target
    RuleIterator it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (type_restrain(inductor, rule->source, target, reason) == -1)
        return -1;
    }
    return 0;
  }

  if (!is_implicit_type(source) && is_implicit_type(target)) {
    // ∀(τ) | ∃⟨target ⇒ τ⟩, restrain source ⇒ τ
    RuleIterator it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (type_restrain(inductor, source, rule->target, reason) == -1)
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
      if (type_restrain(inductor, rule->source, target, reason) == -1)
        return -1;
    }

    // ∀(τ) | ∃⟨target ⇒ τ⟩ and τ isn't an implicit type, restrain source ⇒ τ
    it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (is_implicit_type(rule->target))
        continue;
      if (type_restrain(inductor, source, rule->target, reason) == -1)
        return -1;
    }
    return 0;
  }

  // A variable is read as its bounds, ub(V) on the left and lb(V) on the right,
  // except against itself
  MuonVariableType *source_variable = muon_type_cast(source, source_variable);
  MuonVariableType *target_variable = muon_type_cast(target, target_variable);
  if (source_variable != NULL || target_variable != NULL) {
    MuonType *next_source = source;
    if (source_variable != NULL)
      next_source = source_variable->meet;

    MuonType *next_target = target;
    if (target_variable != NULL)
      next_target = target_variable->join;

    return type_restrain(inductor, next_source, next_target, reason);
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
      if (type_restrain(inductor, argument, target, reason) == -1)
        return -1;
    }
    return 0;
  }

  MuonMeetType *meet_type;
  if ((meet_type = muon_type_cast(target, meet_type)) != NULL) {
    for (size_t i = 0; i < meet_type->argc; i++) {
      MuonType *argument = meet_type->argv[i];
      if (type_restrain(inductor, source, argument, reason) == -1)
        return -1;
    }
    return 0;
  }

  // S <: Instance(T): if S is a scheme type then instantiate it to S′ and
  // restrain S′ <: T where T is the matter. Otherwise S <: T, as M <: ∀a. M.
  MuonInstanceType *instance_type;
  if ((instance_type = muon_type_cast(target, instance_type)) != NULL) {
    MuonType *next = source;

    MuonSchemeType *scheme_type;
    if ((scheme_type = muon_type_cast(source, scheme_type)) != NULL) {
      MuonSchemeType *scope = instance_type->open_scheme;
      if ((next = scheme_instance(inductor, scheme_type, scope)) == NULL)
        return -1;
    }

    return type_restrain(inductor, next, instance_type->matter, reason);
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

    if (type_restrain(inductor, next_source, next_target, reason) == -1)
      return -1;
  }

  return 0;
}
