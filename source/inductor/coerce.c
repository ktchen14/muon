#include "coerce.h"

#include "adjust.h"
#include "common.h"
#include "scheme.h"

#include <assert.h>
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
  //
  // The closure invariant: each type that's reachable from an implicit type is
  // already a bound of it, or its adjustment is.

  auto implicit_source = muon_type_cast(source, MuonImplicitType *);
  auto implicit_target = muon_type_cast(target, MuonImplicitType *);

  if (implicit_source != NULL && implicit_target == NULL) {
    size_t k;
    if (rule_search(inductor, source, target, &k) != NULL)
      return 0;

    // If target must be adjusted, then insert just the rule source ⇒ target
    // (via result). The rank invariant forbids the dart on source.
    if (target->rank > source->rank) {
      MuonType *result;
      if ((result = adjust(inductor, target, source->rank, 1)) == NULL)
        return -1;

      // An explicit type must adjust to an explicit type
      assert(!is_implicit_type(result));

      Hash hash = rule_hash(source, target);
      for (k = 0; hash_at(inductor->rule, hash, k) != NULL; k++)
        ; // recalculate k

      Rule *rule;
      if ((rule = rule_just_insert(inductor, source, target, k)) == NULL)
        return -1;
      rule->center = result;

      target = result;
      if (rule_search(inductor, source, target, &k) != NULL)
        return 0;
    }

    // This is the rule source ⇒ result if we adjusted target, or the rule
    // source ⇒ target if we didn't.
    if (rule_insert(inductor, source, target, k) == NULL)
      return -1;

    // ∀(t) | ∃(t ⇒ source), ensure that we have the rule t ⇒ target
    for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
      MuonType *t = dart_vertex_at(inductor, implicit_source, 0, i);

      if (t == target || rule_search(inductor, t, target, &k) != NULL)
        continue;

      // If this t is an implicit type, then we must ensure that ∀(c | c ⇒ t),
      // c is coercible to target. But from the closure invariant, each c (or
      // its adjustment c') is also a t in this loop. So we can just add the
      // rule t ⇒ target, as long as target doesn't need to be adjusted to t's
      // rank.
      if (is_implicit_type(t) && t->rank >= target->rank) {
        if (rule_insert(inductor, t, target, k) == NULL)
          return -1;
        continue;
      }

      if (coerce(inductor, t, target) == -1)
        return -1;
    }

    return 0;
  }

  if (implicit_source == NULL && implicit_target != NULL) {
    size_t k;
    if (rule_search(inductor, source, target, &k) != NULL)
      return 0;

    // If source must be adjusted, then insert just the rule source ⇒ target
    // (via result). The rank invariant forbids the dart on target.
    if (source->rank > target->rank) {
      MuonType *result;
      if ((result = adjust(inductor, source, target->rank, 0)) == NULL)
        return -1;

      // An explicit type must adjust to an explicit type
      assert(!is_implicit_type(result));

      Hash hash = rule_hash(source, target);
      for (k = 0; hash_at(inductor->rule, hash, k) != NULL; k++)
        ; // recalculate k

      Rule *rule;
      if ((rule = rule_just_insert(inductor, source, target, k)) == NULL)
        return -1;
      rule->center = result;

      source = result;
      if (rule_search(inductor, source, target, &k) != NULL)
        return 0;
    }

    // This is the rule result ⇒ target if we adjusted source, or the rule
    // source ⇒ target if we didn't.
    if (rule_insert(inductor, source, target, k) == NULL)
      return -1;

    // ∀(t) | ∃(target ⇒ t), ensure that we have the rule source ⇒ t
    for (size_t i = 0; i < vertex_length(implicit_target, 1); i++) {
      MuonType *t = dart_vertex_at(inductor, implicit_target, 1, i);

      if (t == source || rule_search(inductor, source, t, &k) != NULL)
        continue;

      // If this t is an implicit type, then we must ensure that ∀(c | t ⇒ c),
      // source is coercible to c. But from the closure invariant, each c (or
      // its adjustment c') is also a t in this loop. So we can just add the
      // rule source ⇒ t, as long as source doesn't need to be adjusted to t's
      // rank.
      if (is_implicit_type(t) && t->rank >= source->rank) {
        if (rule_insert(inductor, source, t, k) == NULL)
          return -1;
        continue;
      }

      if (coerce(inductor, source, t) == -1)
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

    // ∀(a) | ∃(a ⇒ source), ensure that we have the rule a ⇒ target
    for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
      MuonType *a = dart_vertex_at(inductor, implicit_source, 0, i);

      if (a == target || rule_search(inductor, a, target, &k) != NULL)
        continue;

      // If this a is an implicit type, then we must ensure that ∀(c | c ⇒ a), c
      // is coercible to target. But from the closure invariant, each c (or its
      // adjustment c') is also an a in this loop. So we can just add the rule a
      // ⇒ target, regardless of source's rank. Each type t | t ⇒ a will also
      // encounter target through source, and each type t | target ⇒ t will also
      // encounter a through source, so source's rank is irrelevant here.
      //
      // If a is an explicit type, then we can just add the rule a ⇒ target as
      // long as a doesn't need to be adjusted to target's rank. The coercion of
      // a to each b | target ⇒ b is done by a separate loop.
      if (is_implicit_type(a) || target->rank >= a->rank) {
        if (rule_insert(inductor, a, target, k) == NULL)
          return -1;
        continue;
      }

      if (coerce(inductor, a, target) == -1)
        return -1;
    }

    // ∀(b) | ∃(target ⇒ b), ensure that we have the rule source ⇒ b. This is the
    // mirror image of the loop above.
    for (size_t j = 0; j < vertex_length(implicit_target, 1); j++) {
      MuonType *b = dart_vertex_at(inductor, implicit_target, 1, j);

      if (b == source || rule_search(inductor, source, b, &k) != NULL)
        continue;

      if (is_implicit_type(b) || source->rank >= b->rank) {
        if (rule_insert(inductor, source, b, k) == NULL)
          return -1;
        continue;
      }

      if (coerce(inductor, source, b) == -1)
        return -1;
    }

    // ∀(a, b) | ∃(a ⇒ source) and ∃(target ⇒ b), ensure that a is coercible to b
    for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
      MuonType *a = dart_vertex_at(inductor, implicit_source, 0, i);

      // If a needs to be adjusted to target's rank, then coercing a ⇒ target
      // relates its adjustment to each b
      if (!is_implicit_type(a) && a->rank > target->rank)
        continue;

      for (size_t j = 0; j < vertex_length(implicit_target, 1); j++) {
        MuonType *b = dart_vertex_at(inductor, implicit_target, 1, j);

        // If b needs to be adjusted to source's rank, then coercing source ⇒ b
        // relates each a to its adjustment
        if (!is_implicit_type(b) && b->rank > source->rank)
          continue;

        if (a == b || rule_search(inductor, a, b, &k) != NULL)
          continue;

        // If both are explicit types, then neither is a bound
        if (!is_implicit_type(a) && !is_implicit_type(b))
          goto coerce_a_b;

        // An explicit type has to be adjusted if its rank > the implicit type
        if (!is_implicit_type(a) && a->rank > b->rank)
          goto coerce_a_b;

        if (!is_implicit_type(b) && b->rank > a->rank)
          goto coerce_a_b;

        // As above, we can just add the rule a ⇒ b
        if (rule_insert(inductor, a, b, k) == NULL)
          return -1;
        continue;

      coerce_a_b:
        if (coerce(inductor, a, b) == -1)
          return -1;
      }
    }

    return 0;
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

    if (rule_just_insert(inductor, source, target, k) == NULL)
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

    if (rule_just_insert(inductor, source, target, k) == NULL)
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
      if (rule_just_insert(inductor, source, target, k) == NULL)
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
      if (rule_just_insert(inductor, source, target, k) == NULL)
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
    MuonType *matter = instance_type->matter;

    if (source->rank > target->rank) {
      MuonType *result;
      if ((result = adjust(inductor, source, target->rank, 0)) == NULL)
        return -1;

      // An explicit type must adjust to an explicit type
      assert(!is_implicit_type(result));

      Hash hash = rule_hash(source, target);
      for (k = 0; hash_at(inductor->rule, hash, k) != NULL; k++)
        ; // recalculate k

      Rule *rule;
      if ((rule = rule_just_insert(inductor, source, target, k)) == NULL)
        return -1;
      rule->center = result;

      source = result;
      if (rule_search(inductor, source, target, &k) != NULL)
        return 0;
    }

    MuonSchemeType *scheme_type;
    if ((scheme_type = muon_type_cast(source, scheme_type)) == NULL) {
      if (rule_just_insert(inductor, source, target, k) == NULL)
        return -1;
      return coerce(inductor, source, matter);
    }

    size_t rank = matter->rank;
    MuonInstance *instance;
    if ((instance = scheme_instance(inductor, scheme_type, rank)) == NULL)
      return -1;

    Rule *rule;
    if ((rule = rule_just_insert(inductor, source, target, k)) == NULL)
      return -1;
    rule->tag = INSTANCE_RULE;
    rule->instance = instance;

    return coerce(inductor, instance->result, matter);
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

  if (rule_just_insert(inductor, source, target, k) == NULL)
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
  struct Restraint *restraint;
  if ((restraint = zone_allocate(&inductor->zone, struct Restraint)) == NULL)
    return -1;
  *restraint = (struct Restraint) {
    .source = source, .target = target, .reason = inductor->reason
  };
  return inductor->restraint = restraint, 0;
}

int coerce_type(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason) {
  inductor->reason = reason;
  if (coerce_step(inductor, source, target) == -1)
    return -1;

  while (inductor->restraint != NULL) {
    struct Restraint next = *inductor->restraint;
    inductor->restraint = zone_deallocate(&inductor->zone, inductor->restraint);

    inductor->reason = next.reason;
    if (coerce_step(inductor, next.source, next.target) == -1)
      return -1;
  }
  return 0;
}
