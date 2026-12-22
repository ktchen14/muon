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

  // Each type that's reachable from an implicit type is already a bound of it. So
  // if a ⇒ m ⇒ b, then relating each bound of m to b relates each bound of a to
  // b. Then for a ⇒ b, just the edge is enough: the bounds of a and b don't have
  // to be visited again.
  //
  // This holds only if m's rank is at least a's and b's. Otherwise, m has the
  // adjustment of some bound of a or b in place of the bound itself, and we have
  // to call coerce(). We also have to if a and b are both explicit types, or if
  // either has to be adjusted to be a bound of the other.

  if (implicit_source != NULL && implicit_target == NULL) {
    size_t k;
    if (rule_search(inductor, source, target, &k) != NULL)
      return 0;

    MuonType *result;
    if ((result = adjust(inductor, target, source->rank, 1)) == NULL)
      return -1;

    // An explicit type must adjust to an explicit type
    assert(!is_implicit_type(result));

    if (result != target) {
      Hash hash = rule_hash(source, target);
      for (k = 0; hash_at(inductor->rule, hash, k) != NULL; k++)
        ; // recalculate k

      Rule *rule;
      if ((rule = rule_just_insert(inductor, source, target, k)) == NULL)
        return -1;
      rule->center = result;

      target = result;
      if (rule_search(inductor, source, target = result, &k) != NULL)
        return 0;
    }

    if (rule_insert(inductor, source, target, k) == NULL)
      return -1;

    // ∀(t) | ∃(t ⇒ source), assure that t ⇒ target
    for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
      MuonType *t = dart_vertex_at(inductor, implicit_source, 0, i);

      if (t == target || rule_search(inductor, t, target, &k) != NULL)
        continue;

      if (!is_implicit_type(t))
        goto coerce_t_target;

      if (target->rank > t->rank || t->rank > source->rank)
        goto coerce_t_target;

      if (rule_insert(inductor, t, target, k) == NULL)
        return -1;

      continue;

    coerce_t_target:
      if (coerce(inductor, t, target) == -1)
        return -1;
    }

    return 0;
  }

  if (implicit_source == NULL && implicit_target != NULL) {
    size_t k;
    if (rule_search(inductor, source, target, &k) != NULL)
      return 0;

    MuonType *result;
    if ((result = adjust(inductor, source, target->rank, 0)) == NULL)
      return -1;

    // An explicit type must adjust to an explicit type
    assert(!is_implicit_type(result));

    if (result != source) {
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

    if (rule_insert(inductor, source, target, k) == NULL)
      return -1;

    // ∀(t) | ∃(target ⇒ t), assure that source ⇒ t
    for (size_t i = 0; i < vertex_length(implicit_target, 1); i++) {
      MuonType *t = dart_vertex_at(inductor, implicit_target, 1, i);

      if (t == source || rule_search(inductor, source, t, &k) != NULL)
        continue;

      if (!is_implicit_type(t))
        goto coerce_source_t;

      if (source->rank > t->rank || t->rank > target->rank)
        goto coerce_source_t;

      if (rule_insert(inductor, source, t, k) == NULL)
        return -1;

      continue;

    coerce_source_t:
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

    // Relate source, and each a | ∃(a ⇒ source), to target, and to each
    // b | ∃(target ⇒ b). As this visits each pair, usually just the edge is
    // enough. Otherwise, we have to call coerce().

    // ∀(a) | ∃(a ⇒ source), assure that a ⇒ target
    for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
      MuonType *a = dart_vertex_at(inductor, implicit_source, 0, i);

      if (a == target || rule_search(inductor, a, target, &k) != NULL)
        continue;

      // Likewise, if a is an implicit type, then each lower bound of a is one of
      // source too, but may be adjusted there if a's rank > source. If a is an
      // explicit type, then it can be a bound of target only if its rank ≤ target.
      size_t rank = is_implicit_type(a) ? source->rank : target->rank;
      if (a->rank <= rank) {
        if (rule_insert(inductor, a, target, k) == NULL)
          return -1;
        continue;
      }

      if (coerce(inductor, a, target) == -1)
        return -1;
    }

    // ∀(b) | ∃(target ⇒ b), assure that source ⇒ b
    for (size_t j = 0; j < vertex_length(implicit_target, 1); j++) {
      MuonType *b = dart_vertex_at(inductor, implicit_target, 1, j);

      if (b == source || rule_search(inductor, source, b, &k) != NULL)
        continue;

      // If b is an implicit type, then each upper bound of b is one of target
      // too, so it's visited here. But if b's rank > target, then target may
      // have the adjustment of that bound instead. If b is an explicit type,
      // then it can be a bound of source only if its rank ≤ source.
      size_t rank = is_implicit_type(b) ? target->rank : source->rank;
      if (b->rank <= rank) {
        if (rule_insert(inductor, source, b, k) == NULL)
          return -1;
        continue;
      }

      if (coerce(inductor, source, b) == -1)
        return -1;
    }

    // ∀(a, b) | ∃(a ⇒ source) and ∃(target ⇒ b), assure that a ⇒ b
    for (size_t i = 0; i < vertex_length(implicit_source, 0); i++) {
      MuonType *a = dart_vertex_at(inductor, implicit_source, 0, i);

      // We called coerce() on a ⇒ target above, which relates a to each b
      if (is_implicit_type(a) && a->rank > source->rank)
        continue;

      for (size_t j = 0; j < vertex_length(implicit_target, 1); j++) {
        MuonType *b = dart_vertex_at(inductor, implicit_target, 1, j);

        // We called coerce() on source ⇒ b above, which relates each a to b
        if (is_implicit_type(b) && b->rank > target->rank)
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

        // Just draw the edge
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

    // TODO: Should this insert bounds? It doesn't matter: both ends are
    // explicit types, so there's no bound to insert. rule_just_insert() would
    // make that clear.
    if (rule_insert(inductor, source, target, k) == NULL)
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

    // TODO: Should this insert bounds? It doesn't matter: both ends are
    // explicit types, so there's no bound to insert. rule_just_insert() would
    // make that clear.
    if (rule_insert(inductor, source, target, k) == NULL)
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
      // TODO: Should this insert bounds? It doesn't matter: both ends are
      // explicit types, so there's no bound to insert. rule_just_insert() would
      // make that clear.
      if (rule_insert(inductor, source, target, k) == NULL)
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
      // TODO: Should this insert bounds? It doesn't matter: both ends are
      // explicit types, so there's no bound to insert. rule_just_insert() would
      // make that clear.
      if (rule_insert(inductor, source, target, k) == NULL)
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
    // TODO: Should this insert bounds? It doesn't matter: both ends are
    // explicit types, so there's no bound to insert. rule_just_insert() would
    // make that clear.
    if (rule_insert(inductor, source, target, k) == NULL)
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

  // TODO: Should this insert bounds? It doesn't matter: both ends are explicit
  // types, so there's no bound to insert. rule_just_insert() would make that
  // clear.
  if (rule_insert(inductor, source, target, k) == NULL)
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
