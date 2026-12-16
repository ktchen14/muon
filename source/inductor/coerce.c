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

  // if (!is_implicit_type(source) || !is_implicit_type(target)) {
  //   if ((source = adjust(inductor, source, intake_rank(target), 0)) == NULL)
  //     return -1;
  //
  //   if ((target = adjust(inductor, target, intake_rank(source), 1)) == NULL)
  //     return -1;
  // }

  if (source == target)
    return 0;

  if (rule_search(inductor, source, target) != NULL)
    return 0;

  // The rank invariant: each type adjacent to an implicit type T is either an
  // implicit type itself or a type with rank ≤ T.

  if (is_implicit_type(source) && !is_implicit_type(target)) {
    if ((target = adjust(inductor, target, source->rank, 1)) == NULL)
      return -1;

    if (source == target)
      return 0;

    if (rule_search(inductor, source, target) != NULL)
      return 0;

    if (rule_insert(inductor, source, target) == NULL)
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
        if (redirect(inductor, next, target, source) == -1)
          return -1;
      } else if (coerce(inductor, next, target) == -1)
        return -1;
    }

    return 0;
  }

  if (!is_implicit_type(source) && is_implicit_type(target)) {
    if ((source = adjust(inductor, source, target->rank, 0)) == NULL)
      return -1;

    if (source == target)
      return 0;

    if (rule_search(inductor, source, target) != NULL)
      return 0;

    if (rule_insert(inductor, source, target) == NULL)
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
        if (redirect(inductor, source, next, target) == -1)
          return -1;
      } else if (coerce(inductor, source, next) == -1)
        return -1;
    }

    return 0;
  }

  if (is_implicit_type(source) && is_implicit_type(target)) {
    if (rule_insert(inductor, source, target) == NULL)
      return -1;

    // ∀(a) | ∃(a ⇒ source), assure that a ⇒ target
    auto it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *a_rule; (a_rule = rule_next(&it)) != NULL;) {
      MuonType *a = a_rule->source;

      // We know that target is an implicit type. So, if a is also an implicit
      // type, then just create the edge a ⇒ target.
      if (is_implicit_type(a)) {
        if (redirect(inductor, a, target, source) == -1)
          return -1;

        // Then, ∀(b) | ∃(target ⇒ b), assure that a ⇒ b
        auto jt = rule_iterator(inductor, (Attitude) {target, 1});
        for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
          MuonType *b = b_rule->target;

          // We know that a is an implicit type. So, if b is an implicit type,
          if (is_implicit_type(b)) {
            if (redirect(inductor, a, b, target) == -1)
              return -1;
          }

          // I think we'll handle this case in the subsequent outer loop
        }
        continue;
      }

      // Otherwise, adjust a to target's rank
      if ((a = adjust(inductor, a, target->rank, 0)) == NULL)
        return -1;

      if (redirect(inductor, a, target, source) == -1)
        return -1;

      // Then, ∀(b) | ∃(target ⇒ b), assure that a ⇒ b
      auto jt = rule_iterator(inductor, (Attitude) {target, 1});
      for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
        MuonType *b = b_rule->target;

        // We know that a isn't an implicit type. So, if b is an implicit type,
        // then the edge a ⇒ b satisfies the rank invariant only if a's rank ≤
        // b. In this case, just create the edge. Otherwise, we have to call
        // coerce().
        if (is_implicit_type(b) && a->rank <= b->rank) {
          if (redirect(inductor, a, b, target) == -1)
            return -1;
        } else if (coerce(inductor, a, b) == -1)
          return -1;
      }
    }

    // ∀(b) | ∃(target ⇒ b), assure that source ⇒ b
    auto jt = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
      MuonType *b = b_rule->target;

      // We know that source is an implicit type. So, if b is also an implicit
      // type, then just create the edge source ⇒ b.
      if (is_implicit_type(b)) {
        if (redirect(inductor, source, b, target) == -1)
          return -1;

        // Then, ∀(a) | ∃(a ⇒ source), assure that a ⇒ b
        auto it = rule_iterator(inductor, (Attitude) {source, 0});
        for (const Rule *a_rule; (a_rule = rule_next(&it)) != NULL;) {
          MuonType *a = a_rule->source;

          // We know that b is an implicit type. So, if a is an implicit type,
          if (is_implicit_type(a)) {
            if (redirect(inductor, a, b, source) == -1)
              return -1;
          }

          // I think we handled this case in the preceding outer loop
        }
        continue;
      }

      // Otherwise, adjust b to source's rank
      if ((b = adjust(inductor, b, source->rank, 1)) == NULL)
        return -1;

      if (redirect(inductor, source, b, target) == -1)
        return -1;

      // Then, ∀(a) | ∃(a ⇒ source), assure that a ⇒ b
      auto it = rule_iterator(inductor, (Attitude) {source, 0});
      for (const Rule *a_rule; (a_rule = rule_next(&it)) != NULL;) {
        MuonType *a = a_rule->source;

        // We know that b isn't an implicit type. So, if a is an implicit type,
        // then the edge a ⇒ b satisfies the rank invariant only if b's rank ≤
        // a. In this case, just create the edge. Otherwise, we have to call
        // coerce().
        if (is_implicit_type(a) && b->rank <= a->rank) {
          if (redirect(inductor, a, b, source) == -1)
            return -1;
        } else if (coerce(inductor, a, b) == -1)
          return -1;
      }
    }

    return 0;
  }

  // ρ ⇒ target when ρ ⇒ meet(ρ) ⇒ target
  MuonSkolemType *skolem_type;
  if ((skolem_type = muon_type_cast(source, skolem_type)) != NULL)
    return coerce(inductor, skolem_type->meet, target);

  // source ⇒ ρ when source ⇒ join(ρ) ⇒ ρ
  if ((skolem_type = muon_type_cast(target, skolem_type)) != NULL)
    return coerce(inductor, source, skolem_type->join);

  // source <: ⊤ and ⊥ <: target always hold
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
    if ((rule_insert(inductor, source, target)) == NULL)
      return -1;

    for (size_t i = 0; i < join_type->argc; i++) {
      MuonType *argument = join_type->argv[i];
      if (coerce(inductor, argument, target) == -1)
        return -1;
    }
    return 0;
  }

  MuonMeetType *meet_type;
  if ((meet_type = muon_type_cast(target, meet_type)) != NULL) {
    if ((rule_insert(inductor, source, target)) == NULL)
      return -1;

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
    // TODO: is this right?
    if ((rule_insert(inductor, source, target)) == NULL)
      return -1;

    MuonSchemeType *scheme_type;

    if ((scheme_type = muon_type_cast(source, scheme_type)) == NULL)
      return coerce(inductor, source, instance_type->matter);

    size_t rank = instance_type->site;
    if ((source = scheme_instance(inductor, scheme_type, rank)) == NULL)
      return -1;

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

  if ((rule_insert(inductor, source, target)) == NULL)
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

  if (rule_search(inductor, source, target) != NULL)
    return 0;

  Rule *rule;
  if ((rule = rule_insert(inductor, source, target)) == NULL)
    return -1;
  rule->tag = INDIRECT_RULE;
  rule->center = center;
  return 0;
}
