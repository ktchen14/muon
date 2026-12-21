#include "coerce.h"

#include "adjust.h"
#include "common.h"
#include "scheme.h"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/// Coerce @a source to @a target, deferring each coercion that follows from it
static int coerce_step(Inductor *inductor, MuonType *source, MuonType *target) {
  assert(source->rise == 0 && target->rise == 0);
  assert(source->tag != MUON_INSTANCE_TYPE);

  // A scheme type shouldn't appear as a target unless we're dealing with a
  // higher ranked type, which we don't support at the moment
  assert(target->tag != MUON_SCHEME_TYPE);

  // The rank invariant: each type adjacent to an implicit type T is either an
  // implicit type itself or a type with rank ≤ T.

  MuonImplicitType *implicit_source = muon_type_cast(source, implicit_source);
  MuonImplicitType *implicit_target = muon_type_cast(target, implicit_target);

  if (implicit_source != NULL && implicit_target == NULL) {
    if (rule_search(inductor, source, target, NULL) != NULL)
      return 0;

    MuonType *origin = target;
    if ((target = adjust(inductor, origin, source->rank, 1)) == NULL)
      return -1;
    _Bool adjusted = target != origin;

    // If origin has to be adjusted, then source ⇒ origin is the path
    // source ⇒ target ⇒ origin
    if (adjusted) {
      if (rule_assure(inductor, source, origin, PROJECTED_RULE, target) == -1)
        return -1;
    }

    if (rule_assure(inductor, source, target, NORMAL_RULE, NULL) == -1)
      return -1;

    // ∀(a) | ∃(a ⇒ source), assure that a ⇒ target and a ⇒ origin
    for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
      MuonType *a = bound_at(inductor, implicit_source, 0, i);

      if (adjusted) {
        // Record a ⇒ origin as a ⇒ target ⇒ origin
        if (a != origin) {
          if (rule_assure(inductor, a, origin, PROJECTED_RULE, target) == -1)
            return -1;
        }
      }

      if (a == target || rule_search(inductor, a, target, NULL) != NULL)
        continue;

      // If a ⇒ source is a projected rule, then so is a ⇒ target
      Rule *rule = rule_search(inductor, a, source, NULL);
      assert(rule != NULL);
      if (rule->tag == PROJECTED_RULE) {
        if (rule_assure(inductor, a, target, PROJECTED_RULE, source) == -1)
          return -1;
        continue;
      }

      // Just create the edge; it's indirect, through source, if a's reduction
      // traverses the edge a ⇒ source, i.e. when source's rank ≤ a
      if (is_implicit_type(a) && target->rank <= a->rank) {
        RuleTag tag = NORMAL_RULE;
        MuonType *center = NULL;
        if (source->rank <= a->rank)
          tag = INDIRECT_RULE, center = source;

        if (rule_assure(inductor, a, target, tag, center) == -1)
          return -1;
        continue;
      }

      // We know that target isn't an implicit type. So, if a is an implicit
      // type, then the edge a ⇒ target satisfies the rank invariant only if
      // target's rank ≤ a. Otherwise, we have to call coerce().
      if (coerce(inductor, a, target) == -1)
        return -1;
    }

    return 0;
  }

  if (implicit_source == NULL && implicit_target != NULL) {
    if (rule_search(inductor, source, target, NULL) != NULL)
      return 0;

    MuonType *origin = source;
    if ((source = adjust(inductor, origin, target->rank, 0)) == NULL)
      return -1;
    _Bool adjusted = source != origin;

    // If origin has to be adjusted, then origin ⇒ target is the path
    // origin ⇒ source ⇒ target
    if (adjusted) {
      if (rule_assure(inductor, origin, target, PROJECTED_RULE, source) == -1)
        return -1;
    }

    if (rule_assure(inductor, source, target, NORMAL_RULE, NULL) == -1)
      return -1;

    // ∀(b) | ∃(target ⇒ b), assure that source ⇒ b and origin ⇒ b
    for (size_t j = 0; j < vertex_length(implicit_target, 1); j++) {
      MuonType *b = bound_at(inductor, implicit_target, 1, j);

      if (adjusted) {
        // Record origin ⇒ b as origin ⇒ source ⇒ b
        if (b != origin) {
          if (rule_assure(inductor, origin, b, PROJECTED_RULE, source) == -1)
            return -1;
        }
      }

      if (b == source || rule_search(inductor, source, b, NULL) != NULL)
        continue;

      // If target ⇒ b is a projected rule, then so is source ⇒ b
      Rule *rule = rule_search(inductor, target, b, NULL);
      assert(rule != NULL);
      if (rule->tag == PROJECTED_RULE) {
        if (rule_assure(inductor, source, b, PROJECTED_RULE, target) == -1)
          return -1;
        continue;
      }

      // Just create the edge; it's indirect, through target, if b's reduction
      // traverses the edge target ⇒ b, i.e. when target's rank ≤ b
      if (is_implicit_type(b) && source->rank <= b->rank) {
        RuleTag tag = NORMAL_RULE;
        MuonType *center = NULL;
        if (target->rank <= b->rank)
          tag = INDIRECT_RULE, center = target;

        if (rule_assure(inductor, source, b, tag, center) == -1)
          return -1;
        continue;
      }

      // We know that source isn't an implicit type. So, if b is an implicit
      // type, then the edge source ⇒ b satisfies the rank invariant only if
      // source's rank ≤ b. Otherwise, we have to call coerce().
      if (coerce(inductor, source, b) == -1)
        return -1;
    }

    return 0;
  }

  if (implicit_source != NULL && implicit_target != NULL) {
    if (source == target)
      return 0;

    size_t k;
    if (rule_search(inductor, source, target, &k) != NULL)
      return 0;

    if (rule_insert(inductor, source, target, k) == NULL)
      return -1;

    // ∀(a) | ∃(a ⇒ source), assure that a ⇒ target. Each such a is paired
    // with each b | ∃(target ⇒ b) through source ⇒ b below.
    for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
      MuonType *a = bound_at(inductor, implicit_source, 0, i);
      if (a == target || rule_search(inductor, a, target, NULL) != NULL)
        continue;

      // If a ⇒ source is a projected rule, then a ⇒ target is only recorded
      if (rule_search(inductor, a, source, NULL)->tag == PROJECTED_RULE) {
        if (rule_assure(inductor, a, target, PROJECTED_RULE, source) == -1)
          return -1;
        continue;
      }

      // If a isn't an implicit type, then the edge a ⇒ target satisfies the
      // rank invariant only if a's rank ≤ target. Otherwise, we have to call
      // coerce().
      if (!is_implicit_type(a) && a->rank > target->rank) {
        if (coerce(inductor, a, target) == -1)
          return -1;
        continue;
      }

      // Just create the edge. Whether it's redundant, and so indirect through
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
      // and target's.
      if (a->rank <= source->rank && source->rank <= target->rank ||
          target->rank <= source->rank && source->rank <= a->rank) {
        if (rule_assure(inductor, a, target, INDIRECT_RULE, source) == -1)
          return -1;
      } else if (rule_assure(inductor, a, target, NORMAL_RULE, NULL) == -1)
        return -1;
    }

    // ∀(b) | ∃(target ⇒ b), assure that source ⇒ b
    for (size_t j = 0; j < vertex_length(implicit_target, 1); j++) {
      MuonType *b = bound_at(inductor, implicit_target, 1, j);
      if (b == source || rule_search(inductor, source, b, NULL) != NULL)
        continue;

      // Coercing source to b pairs each a | ∃(a ⇒ source) with b
      if (rule_search(inductor, target, b, NULL)->tag != PROJECTED_RULE) {
        if (coerce(inductor, source, b) == -1)
          return -1;
        continue;
      }

      // If target ⇒ b is a projected rule, then source ⇒ b is only recorded, as
      // is a ⇒ b for each a | ∃(a ⇒ source)
      if (rule_assure(inductor, source, b, PROJECTED_RULE, target) == -1)
        return -1;

      for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
        MuonType *a = bound_at(inductor, implicit_source, 0, i);
        if (a == b)
          continue;

        if (rule_assure(inductor, a, b, PROJECTED_RULE, source) == -1)
          return -1;
      }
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
  if (rule_search(inductor, source, target, &k) != NULL)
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
