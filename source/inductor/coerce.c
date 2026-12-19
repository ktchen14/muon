#include "coerce.h"

#include "adjust.h"
#include "common.h"
#include "scheme.h"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static int redirect(
    Inductor *inductor, MuonType *source, MuonType *target, MuonType *center);

/// Coerce @a source to @a target, deferring each coercion that follows from it
static int coerce_step(Inductor *inductor, MuonType *source, MuonType *target) {
  assert(source->rise == 0 && target->rise == 0);
  assert(source->tag != MUON_INSTANCE_TYPE);

  // A scheme type shouldn't appear as a target unless we're dealing with a
  // higher ranked type, which we don't support at the moment
  assert(target->tag != MUON_SCHEME_TYPE);

  // The rank invariant: each type adjacent to an implicit type T is either an
  // implicit type itself or a type with rank ≤ T.

  if (is_implicit_type(source) && !is_implicit_type(target)) {
    if ((target = adjust(inductor, target, source->rank, 1)) == NULL)
      return -1;

    size_t k;
    if ((k = rule_search(inductor, source, target)) == -1)
      return 0;

    if (rule_insert(inductor, source, target, k) == NULL)
      return -1;

    // ∀(τ) | ∃(τ ⇒ source), assure that τ ⇒ target
    auto it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      MuonType *next = rule->source;

      // We know that target isn't an implicit type. So, if τ is an implicit
      // type, then the edge τ ⇒ target satisfies the rank invariant only if
      // target's rank ≤ τ. In this case, just create the edge. Otherwise, we
      // have to call coerce().
      if (is_implicit_type(next) && target->rank <= next->rank) {
        size_t k;
        if ((k = rule_search(inductor, next, target)) == -1)
          continue;

        Rule *rule;
        if ((rule = rule_insert(inductor, next, target, k)) == NULL)
          return -1;

        // The edge τ ⇒ target is indirect, through source, if τ's reduction
        // traverses the edge τ ⇒ source, i.e. when source's rank ≤ τ.
        if (source->rank <= next->rank)
          rule->tag = INDIRECT_RULE, rule->center = source;
      } else if (coerce(inductor, next, target) == -1)
        return -1;
    }

    return 0;
  }

  if (!is_implicit_type(source) && is_implicit_type(target)) {
    if ((source = adjust(inductor, source, target->rank, 0)) == NULL)
      return -1;

    size_t k;
    if ((k = rule_search(inductor, source, target)) == -1)
      return 0;

    if (rule_insert(inductor, source, target, k) == NULL)
      return -1;

    // ∀(τ) | ∃(target ⇒ τ), assure that source ⇒ τ
    auto it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      MuonType *next = rule->target;

      // We know that source isn't an implicit type. So, if τ is an implicit
      // type, then the edge source ⇒ τ satisfies the rank invariant only if
      // source's rank ≤ τ. In this case, just create the edge. Otherwise, we
      // have to call coerce().
      if (is_implicit_type(next) && source->rank <= next->rank) {
        size_t k;
        if ((k = rule_search(inductor, source, next)) == -1)
          continue;

        Rule *rule;
        if ((rule = rule_insert(inductor, source, next, k)) == NULL)
          return -1;

        // The edge source ⇒ τ is indirect, through target, if τ's reduction
        // traverses the edge target ⇒ τ, i.e. when target's rank ≤ τ.
        if (target->rank <= next->rank)
          rule->tag = INDIRECT_RULE, rule->center = target;
      } else if (coerce(inductor, source, next) == -1)
        return -1;
    }

    return 0;
  }

  if (is_implicit_type(source) && is_implicit_type(target)) {
    if (source == target)
      return 0;

    size_t k;
    if ((k = rule_search(inductor, source, target)) == -1)
      return 0;

    if (rule_insert(inductor, source, target, k) == NULL)
      return -1;

    // ∀(a) | ∃(a ⇒ source), assure that a ⇒ target
    auto it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *a_rule; (a_rule = rule_next(&it)) != NULL;) {
      MuonType *a = a_rule->source;

      // If a isn't an implicit type, then the edge a ⇒ target satisfies the
      // rank invariant only if a's rank ≤ target. Otherwise, we have to call
      // coerce().
      if (!is_implicit_type(a) && a->rank > target->rank) {
        if (coerce(inductor, a, target) == -1)
          return -1;
        continue;
      }

      if (a == target)
        continue;

      size_t k;
      if ((k = rule_search(inductor, a, target)) == -1)
        continue;

      Rule *rule;
      if ((rule = rule_insert(inductor, a, target, k)) == NULL)
        return -1;

      // Whether the edge a ⇒ target is redundant, and so indirect through
      // source, depends on which reduction includes it:
      //
      // - If a's rank ≤ target's, then a reduction of target will include a.
      //   The edge is redundant only if target will already include a
      //   through source. This occurs when source's rank lies between a's
      //   and target's.
      // - If target's rank ≤ a's, then a reduction of a will include target.
      //   The edge is redundant only if a will already include target
      //   through source. This occurs when source's rank lies between
      //   target's and a's.
      //
      // Either way, the edge is indirect when source's rank lies between a's
      // and target's. If a isn't an implicit type, then only the first case
      // applies.
      if (a->rank <= source->rank && source->rank <= target->rank ||
          target->rank <= source->rank && source->rank <= a->rank)
        rule->tag = INDIRECT_RULE, rule->center = source;

      // Then, ∀(b) | ∃(target ⇒ b), if b is an implicit type, we also have to
      // create the edge a ⇒ b to maintain closure. If b isn't an implicit
      // type, then source ⇒ b is coerced below, which reaches a.
      auto jt = rule_iterator(inductor, (Attitude) {target, 1});
      for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
        MuonType *b = b_rule->target;

        if (!is_implicit_type(b))
          continue;

        // As with a ⇒ target, if a isn't an implicit type, then the edge
        // a ⇒ b satisfies the rank invariant only if a's rank ≤ b
        if (!is_implicit_type(a) && a->rank > b->rank) {
          if (coerce(inductor, a, b) == -1)
            return -1;
          continue;
        }

        if (a == b)
          continue;

        size_t k;
        if ((k = rule_search(inductor, a, b)) == -1)
          continue;

        Rule *rule;
        if ((rule = rule_insert(inductor, a, b, k)) == NULL)
          return -1;

        // As with a ⇒ target, the edge a ⇒ b is indirect, through target,
        // when target's rank lies between a's and b's
        if (a->rank <= target->rank && target->rank <= b->rank ||
            b->rank <= target->rank && target->rank <= a->rank)
          rule->tag = INDIRECT_RULE, rule->center = target;
      }
    }

    // ∀(b) | ∃(target ⇒ b), assure that source ⇒ b
    auto jt = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
      MuonType *b = b_rule->target;

      // If b isn't an implicit type, then just coerce source ⇒ b
      if (!is_implicit_type(b)) {
        if (coerce(inductor, source, b) == -1)
          return -1;
        continue;
      }

      // We know that both source and b are implicit types, so just create the
      // edge source ⇒ b. We don't have to propagate the closure backward to
      // each a | ∃(a ⇒ source), as each such a should have been seen earlier.
      if (source == b)
        continue;

      size_t k;
      if ((k = rule_search(inductor, source, b)) == -1)
        continue;

      Rule *rule;
      if ((rule = rule_insert(inductor, source, b, k)) == NULL)
        return -1;

      // As with a ⇒ target, the edge source ⇒ b is indirect, through target,
      // when target's rank lies between source's and b's
      if (source->rank <= target->rank && target->rank <= b->rank ||
          b->rank <= target->rank && target->rank <= source->rank)
        rule->tag = INDIRECT_RULE, rule->center = target;
    }

    return 0;
  }

  // This is the only case left that we need to adjust a type
  if (target->tag == MUON_INSTANCE_TYPE) {
    if ((source = adjust(inductor, source, target->rank, 0)) == NULL)
      return -1;
  }

  if (source == target)
    return 0;

  size_t k;
  if ((k = rule_search(inductor, source, target)) == -1)
    return 0;

  // Lossless: α ⊔ β <: target when α <: target and β <: target
  MuonJoinType *join_type;
  if ((join_type = muon_type_cast(source, join_type)) != NULL) {
    if (join_type->argc == 0)
      return 0;

    if ((rule_insert(inductor, source, target, k)) == NULL)
      return -1;

    for (size_t i = 0; i < join_type->argc; i++) {
      MuonType *argument = join_type->argv[i];
      if (coerce(inductor, argument, target) == -1)
        return -1;
    }
    return 0;
  }

  // Lossless: source <: α ⊓ β when source <: α and source <: β
  MuonMeetType *meet_type;
  if ((meet_type = muon_type_cast(target, meet_type)) != NULL) {
    if (meet_type->argc == 0)
      return 0;

    if ((rule_insert(inductor, source, target, k)) == NULL)
      return -1;

    for (size_t i = 0; i < meet_type->argc; i++) {
      MuonType *argument = meet_type->argv[i];
      if (coerce(inductor, source, argument) == -1)
        return -1;
    }
    return 0;
  }

  if ((join_type = muon_type_cast(target, join_type)) != NULL) {
    // Lossless: source <: Join(τ) when source <: τ
    if (join_type->argc == 1) {
      if ((rule_insert(inductor, source, target, k)) == NULL)
        return -1;

      return coerce(inductor, source, join_type->argv[0]);
    }

    if (join_type->argc != 0) {
      // TODO: defer this check
      fprintf(stderr, "Unsupported: join on the right\n");
      abort();
    }
  }

  if ((meet_type = muon_type_cast(source, meet_type)) != NULL) {
    // Lossless: Meet(τ) <: target when τ <: target
    if (meet_type->argc == 1) {
      if ((rule_insert(inductor, source, target, k)) == NULL)
        return -1;

      return coerce(inductor, meet_type->argv[0], target);
    }

    if (meet_type->argc != 0) {
      // TODO: defer this check
      fprintf(stderr, "Unsupported: meet on the left\n");
      abort();
    }
  }

  // ρ <: target when meet(ρ) <: target
  MuonSkolemType *skolem_type;
  if ((skolem_type = muon_type_cast(source, skolem_type)) != NULL)
    return coerce(inductor, skolem_type->meet, target);

  // source <: ρ when source <: join(ρ)
  if ((skolem_type = muon_type_cast(target, skolem_type)) != NULL)
    return coerce(inductor, source, skolem_type->join);

  MuonInstanceType *instance_type;
  if ((instance_type = muon_type_cast(target, instance_type)) != NULL) {
    // TODO: is this right?
    if ((rule_insert(inductor, source, target, k)) == NULL)
      return -1;

    MuonSchemeType *scheme_type;

    if ((scheme_type = muon_type_cast(source, scheme_type)) == NULL)
      return coerce(inductor, source, instance_type->matter);

    size_t rank = instance_type->site;
    if ((source = scheme_instance(inductor, scheme_type, rank)) == NULL)
      return -1;

    return coerce(inductor, source, instance_type->matter);
  }

  if (join_type != NULL && join_type->argc == 0) {
    fprintf(stderr, "Can't coerce ");
    muon_type_debug(source);
    fprintf(stderr, " to ⊥\n");
    abort();
  }

  if (meet_type != NULL && meet_type->argc == 0) {
    fprintf(stderr, "Can't coerce ⊤ to ");
    muon_type_debug(target);
    fprintf(stderr, "\n");
    abort();
  }

  // P <: M never holds for a scheme type P with variables. TODO: not true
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

  if ((rule_insert(inductor, source, target, k)) == NULL)
    return -1;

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

static int redirect(
    Inductor *inductor, MuonType *source, MuonType *target, MuonType *center) {
  if (source == target)
    return 0;

  size_t k;
  if ((k = rule_search(inductor, source, target)) == -1)
    return 0;

  Rule *rule;
  if ((rule = rule_insert(inductor, source, target, k)) == NULL)
    return -1;
  rule->tag = INDIRECT_RULE;
  rule->center = center;
  return 0;
}
