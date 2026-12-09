#include "induce.h"

#include "common.h"
#include "scheme.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

/// Return the minimum of @a a and @a b
[[gnu::const]] static inline size_t rank_min(size_t a, size_t b) {
  return a < b ? a : b;
}

/// Return the rank of the scope of the implicit @a type
[[gnu::nonnull, gnu::pure]] static inline size_t implicit_rank(MuonType *type) {
  MuonImplicitType *implicit_type = muon_type_cast(type, implicit_type);
  assert(implicit_type != NULL);
  return scheme_rank(implicit_type->open_scheme);
}

// NOLINTNEXTLINE(misc-no-recursion)
static int rule_derive(Inductor *inductor, Rule *rule);

Rule *type_restrain(
    Inductor *inductor,
    MuonType *source,
    MuonType *target,
    size_t rank,
    MuonNode *reason) {
  assert(source != target);

  Rule *rule;
  if ((rule = rule_search(inductor, source, target)) != NULL) {
    // An edge's rank is the minimum over its paths, so only a lower rank adds
    // anything to it
    if (rule->rank <= rank)
      return rule;
    rule->rank = rank;
  } else {
    // Make ⟨source ⇒ target⟩ before deriving from it in case of recursion
    if ((rule = rule_insert(inductor, source, target, rank)) == NULL)
      return NULL;
    rule->reason = reason;
  }

  if (rule_derive(inductor, rule) == -1)
    return NULL;
  return rule;
}

/// Derive everything the @a rule implies, along a path of its rank, and return
/// 0 (or -1 on error)
// NOLINTNEXTLINE(misc-no-recursion)
static int rule_derive(Inductor *inductor, Rule *rule) {
  MuonType *source = rule->source;
  MuonType *target = rule->target;
  size_t rank = rule->rank;
  MuonNode *reason = rule->reason;

  // A scheme type shouldn't appear as a target unless we're dealing with a
  // higher ranked type, which we don't support at the moment
  assert(target->tag != MUON_SCHEME_TYPE);

  // An instantiation site is a use: it's never a source
  assert(source->tag != MUON_INSTANCE_TYPE);

  if (is_implicit_type(source) && !is_implicit_type(target)) {
    // A path through the source is seen only where the source's scope is too
    size_t middle = rank_min(rank, implicit_rank(source));

    // ∀(τ) | ∃⟨τ ⇒ source⟩ and τ isn't a implicit type, restrain τ ⇒ target
    RuleIterator it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (is_implicit_type(rule->source))
        continue;

      if (rule->source == target)
        continue;

      size_t next = rank_min(middle, rule->rank);
      if (type_restrain(inductor, rule->source, target, next, reason) == NULL)
        return -1;
    }

    // ∀(τ) | ∃⟨τ ⇒ source⟩ and τ is a implicit type, create ⟨τ ⇒ target⟩ to
    // maintain the target-side transitive closure of τ
    it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (!is_implicit_type(rule->source))
        continue;

      size_t next_rank = rank_min(middle, rule->rank);

      Rule *next;
      if ((next = rule_search(inductor, rule->source, target)) != NULL) {
        if (next->rank <= next_rank)
          continue;
        next->rank = next_rank;
      } else {
        if ((next = rule_insert(inductor, rule->source, target, next_rank))
            == NULL)
          return -1;
        next->tag = INDIRECT_RULE;
        next->reason = reason;
      }
    }

    return 0;
  }

  if (!is_implicit_type(source) && is_implicit_type(target)) {
    // A path through the target is seen only where the target's scope is too
    size_t middle = rank_min(rank, implicit_rank(target));

    // ∀(τ) | ∃⟨target ⇒ τ⟩ and τ isn't a implicit type, restrain source ⇒ τ
    RuleIterator it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (is_implicit_type(rule->target))
        continue;

      if (rule->target == source)
        continue;

      size_t next = rank_min(middle, rule->rank);
      if (type_restrain(inductor, source, rule->target, next, reason) == NULL)
        return -1;
    }

    // ∀(τ) | ∃⟨target ⇒ τ⟩ and τ is a implicit type, create ⟨source ⇒ τ⟩ to
    // maintain the source-side transitive closure of τ
    it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (!is_implicit_type(rule->target))
        continue;

      size_t next_rank = rank_min(middle, rule->rank);

      Rule *next;
      if ((next = rule_search(inductor, source, rule->target)) != NULL) {
        if (next->rank <= next_rank)
          continue;
        next->rank = next_rank;
      } else {
        if ((next = rule_insert(inductor, source, rule->target, next_rank))
            == NULL)
          return -1;
        next->tag = INDIRECT_RULE;
        next->reason = reason;
      }
    }

    return 0;
  }

  if (is_implicit_type(source) && is_implicit_type(target)) {
    RuleIterator it, jt;

    // A path through the source (or the target, or both) is seen only where
    // that type's scope is too
    size_t source_middle = rank_min(rank, implicit_rank(source));
    size_t target_middle = rank_min(rank, implicit_rank(target));
    size_t middle = rank_min(source_middle, target_middle);

    // ∀(α, β) | ∃⟨α ⇒ source⟩ ∧ ∃⟨target ⇒ β⟩ and α and β aren't variable
    // types, restrain α ⇒ β
    it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *a_rule; (a_rule = rule_next(&it)) != NULL;) {
      if (is_implicit_type(a_rule->source))
        continue;

      RuleIterator jt = rule_iterator(inductor, (Attitude) {target, 1});
      for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
        if (is_implicit_type(b_rule->target))
          continue;

        if (a_rule->source == b_rule->target)
          continue;

        size_t next = rank_min(middle, rank_min(a_rule->rank, b_rule->rank));
        if (type_restrain(
                inductor, a_rule->source, b_rule->target, next, reason)
            == NULL)
          return -1;
      }
    }

    // ∀(α) | ∃⟨α ⇒ source⟩, create ⟨α ⇒ target⟩ to maintain the target-side
    // transitive closure of α
    it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *a_rule; (a_rule = rule_next(&it)) != NULL;) {
      size_t next_rank = rank_min(source_middle, a_rule->rank);

      Rule *next;
      if ((next = rule_search(inductor, a_rule->source, target)) != NULL) {
        // A lowered edge was composed at its old rank: compose through it
        // again below
        if (next->rank <= next_rank)
          continue;
        next->rank = next_rank;
      } else {
        if ((next = rule_insert(inductor, a_rule->source, target, next_rank))
            == NULL)
          return -1;
        next->tag = INDIRECT_RULE;
        next->reason = reason;
      }

      RuleIterator jt = rule_iterator(inductor, (Attitude) {target, 1});
      for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
        if (!is_implicit_type(b_rule->target))
          continue;

        size_t next_rank = rank_min(
            middle, rank_min(a_rule->rank, b_rule->rank));

        Rule *next;
        if ((next = rule_search(inductor, a_rule->source, b_rule->target))
            != NULL) {
          if (next->rank <= next_rank)
            continue;
          next->rank = next_rank;
        } else {
          if ((next = rule_insert(
                   inductor, a_rule->source, b_rule->target, next_rank))
              == NULL)
            return -1;
          next->tag = INDIRECT_RULE;
          next->reason = reason;
        }
      }
    }

    // ∀(β) | ∃⟨target ⇒ β⟩, create ⟨source ⇒ β⟩ to maintain the source-side
    // transitive closure of β
    jt = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
      size_t next_rank = rank_min(target_middle, b_rule->rank);

      Rule *next;
      if ((next = rule_search(inductor, source, b_rule->target)) != NULL) {
        // A lowered edge was composed at its old rank: compose through it
        // again below
        if (next->rank <= next_rank)
          continue;
        next->rank = next_rank;
      } else {
        if ((next = rule_insert(inductor, source, b_rule->target, next_rank))
            == NULL)
          return -1;
        next->tag = INDIRECT_RULE;
        next->reason = reason;
      }

      RuleIterator jt = rule_iterator(inductor, (Attitude) {source, 0});
      for (const Rule *a_rule; (a_rule = rule_next(&jt)) != NULL;) {
        if (!is_implicit_type(a_rule->source))
          continue;

        size_t next_rank = rank_min(
            middle, rank_min(a_rule->rank, b_rule->rank));

        Rule *next;
        if ((next = rule_search(inductor, a_rule->source, b_rule->target))
            != NULL) {
          if (next->rank <= next_rank)
            continue;
          next->rank = next_rank;
        } else {
          if ((next = rule_insert(
                   inductor, a_rule->source, b_rule->target, next_rank))
              == NULL)
            return -1;
          next->tag = INDIRECT_RULE;
          next->reason = reason;
        }
      }
    }

    return 0;
  }

  // TODO: compare a variable type against a nonimplicit type by its bounds
  if (source->tag == MUON_VARIABLE_TYPE || target->tag == MUON_VARIABLE_TYPE) {
    fprintf(stderr, "Unsupported: variable type in a nonimplicit comparison\n");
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
      if (type_restrain(inductor, argument, target, rank, reason) == NULL)
        return -1;
    }
    return 0;
  }

  MuonMeetType *meet_type;
  if ((meet_type = muon_type_cast(target, meet_type)) != NULL) {
    for (size_t i = 0; i < meet_type->argc; i++) {
      MuonType *argument = meet_type->argv[i];
      if (type_restrain(inductor, source, argument, rank, reason) == NULL)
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
      if ((next = scheme_instance(inductor, scheme_type, scope, rank)) == NULL)
        return -1;
    }

    if (next == instance_type->matter)
      return 0;
    if (type_restrain(inductor, next, instance_type->matter, rank, reason)
        == NULL)
      return -1;
    return 0;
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

    if (next_source == next_target)
      continue;

    if (type_restrain(inductor, next_source, next_target, rank, reason) == NULL)
      return -1;
  }

  return 0;
}
