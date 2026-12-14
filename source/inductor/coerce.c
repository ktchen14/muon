#include "coerce.h"

#include "common.h"
#include "extrude.h"
#include "scheme.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

/// Coerce @a source to @a target, deferring each coercion that follows from it
static int coerce_step(Inductor *inductor, MuonType *source, MuonType *target) {
  assert(source->rise == 0 && target->rise == 0);
  assert(source->tag != MUON_INSTANCE_TYPE);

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
    RuleIterator it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      MuonType *next = rule->source;

      // ∀(τ) | ∃⟨τ ⇒ source⟩, if τ is an implicit type with the same rank,
      // create ⟨τ ⇒ target⟩ to maintain the target-side same-rank transitive
      // closure of τ.
      if (is_implicit_type(next) && next->rank == source->rank) {
        if (rule_search(inductor, next, target) != NULL)
          continue;

        Rule *next_rule;
        if ((next_rule = rule_insert(inductor, next, target)) == NULL)
          return -1;
        next_rule->tag = INDIRECT_RULE;
        continue;
      }

      if (coerce(inductor, next, target) == -1)
        return -1;
    }
    return 0;
  }

  if (!is_implicit_type(source) && is_implicit_type(target)) {
    // ∀(τ) | ∃⟨target ⇒ τ⟩, coerce source ⇒ τ
    RuleIterator it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (coerce(inductor, source, rule->target) == -1)
        return -1;
    }
    return 0;
  }

  if (is_implicit_type(source) && is_implicit_type(target)) {
    // Both are extruded to the same rank, whose closure is kept
    assert(source->rank == target->rank);

    // ∀(τ) | ∃⟨τ ⇒ source⟩ and τ isn't an implicit type of another rank,
    // coerce τ ⇒ target
    RuleIterator it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      MuonType *t = rule->source;
      if (is_implicit_type(t) && t->rank != source->rank)
        continue;
      if (coerce(inductor, t, target) == -1)
        return -1;
    }

    // ∀(τ) | ∃⟨target ⇒ τ⟩ and τ isn't an implicit type of another rank,
    // coerce source ⇒ τ
    it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      MuonType *t = rule->target;
      if (is_implicit_type(t) && t->rank != target->rank)
        continue;
      if (coerce(inductor, source, t) == -1)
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

    return coerce(inductor, next_source, next_target);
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
      if (coerce(inductor, argument, target) == -1)
        return -1;
    }
    return 0;
  }

  MuonMeetType *meet_type;
  if ((meet_type = muon_type_cast(target, meet_type)) != NULL) {
    for (size_t i = 0; i < meet_type->argc; i++) {
      MuonType *argument = meet_type->argv[i];
      if (coerce(inductor, source, argument) == -1)
        return -1;
    }
    return 0;
  }

  // S <: Instance(T): if S is a scheme type then instantiate it to S′ and
  // restrain S′ <: T where T is the matter. Otherwise S <: T, as M <: ∀a. M.
  MuonInstanceType *instance_type;
  if ((instance_type = muon_type_cast(target, instance_type)) != NULL) {
    MuonSchemeType *scheme_type;
    if ((scheme_type = muon_type_cast(source, scheme_type)) != NULL) {
      size_t rank = instance_type->site;
      if ((source = scheme_instance(inductor, scheme_type, rank)) == NULL)
        return -1;
    }

    return coerce(inductor, source, instance_type->matter);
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

    if (coerce(inductor, next_source, next_target) == -1)
      return -1;
  }

  return 0;
}

int coerce(Inductor *inductor, MuonType *source, MuonType *target) {
  size_t volume = sizeof(inductor->restraint) / sizeof(inductor->restraint[0]);
  if (inductor->restraint_length >= volume)
    return errno = ENOMEM, -1;

  inductor->restraint[inductor->restraint_length++] = (struct Restraint) {
    .source = source, .target = target, .reason = inductor->reason
  };
  return 0;
}

int coerce_type(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason) {
  inductor->reason = reason;

  if (coerce(inductor, source, target) == -1)
    return -1;

  while (inductor->restraint_length > 0) {
    struct Restraint next = inductor->restraint[--inductor->restraint_length];
    inductor->reason = next.reason;
    if (coerce_step(inductor, next.source, next.target) == -1)
      return -1;
  }
  return 0;
}
