#include "induce.h"

#include "common.h"
#include "scheme.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

Rule *type_restrain(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason) {
  assert(source != target);

  Rule *result;
  if ((result = rule_search(inductor, source, target)) != NULL)
    return result;

  // A scheme type shouldn't appear as a target unless we're dealing with a
  // higher ranked type, which we don't support at the moment
  assert(target->tag != MUON_SCHEME_TYPE);

  // An instantiation site is a use: it's never a source
  assert(source->tag != MUON_INSTANCE_TYPE);

  // Make ⟨source ⇒ target⟩ here in case of recursion
  if ((result = rule_insert(inductor, source, target)) == NULL)
    return NULL;
  result->reason = reason;

  if (is_implicit_type(source) && !is_implicit_type(target)) {
    // ∀(τ) | ∃⟨τ ⇒ source⟩ and τ isn't a implicit type, restrain τ ⇒ target
    RuleIterator it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (is_implicit_type(rule->source))
        continue;

      if (rule->source == target)
        continue;

      if (type_restrain(inductor, rule->source, target, reason) == NULL)
        return NULL;
    }

    // ∀(τ) | ∃⟨τ ⇒ source⟩ and τ is a implicit type, create ⟨τ ⇒ target⟩ to
    // maintain the target-side transitive closure of τ
    it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (!is_implicit_type(rule->source))
        continue;

      Rule *next;
      if ((next = rule_search(inductor, rule->source, target)) != NULL)
        continue;

      if ((next = rule_insert(inductor, rule->source, target)) == NULL)
        return NULL;
      next->tag = INDIRECT_RULE;
      next->reason = reason;
    }

    return result;
  }

  if (!is_implicit_type(source) && is_implicit_type(target)) {
    // ∀(τ) | ∃⟨target ⇒ τ⟩ and τ isn't a implicit type, restrain source ⇒ τ
    RuleIterator it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (is_implicit_type(rule->target))
        continue;

      if (rule->target == source)
        continue;

      if (type_restrain(inductor, source, rule->target, reason) == NULL)
        return NULL;
    }

    // ∀(τ) | ∃⟨target ⇒ τ⟩ and τ is a implicit type, create ⟨source ⇒ τ⟩ to
    // maintain the source-side transitive closure of τ
    it = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *rule; (rule = rule_next(&it)) != NULL;) {
      if (!is_implicit_type(rule->target))
        continue;

      Rule *next;
      if ((next = rule_search(inductor, source, rule->target)) != NULL)
        continue;

      if ((next = rule_insert(inductor, source, rule->target)) == NULL)
        return NULL;
      next->tag = INDIRECT_RULE;
      next->reason = reason;
    }

    return result;
  }

  if (is_implicit_type(source) && is_implicit_type(target)) {
    RuleIterator it, jt;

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

        if (type_restrain(inductor, a_rule->source, b_rule->target, reason)
            == NULL)
          return NULL;
      }
    }

    // ∀(α) | ∃⟨α ⇒ source⟩, create ⟨α ⇒ target⟩ to maintain the target-side
    // transitive closure of α
    it = rule_iterator(inductor, (Attitude) {source, 0});
    for (const Rule *a_rule; (a_rule = rule_next(&it)) != NULL;) {
      Rule *next;
      if ((next = rule_search(inductor, a_rule->source, target)) != NULL)
        continue;

      if ((next = rule_insert(inductor, a_rule->source, target)) == NULL)
        return NULL;
      next->tag = INDIRECT_RULE;
      next->reason = reason;

      RuleIterator jt = rule_iterator(inductor, (Attitude) {target, 1});
      for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
        if (!is_implicit_type(b_rule->target))
          continue;

        Rule *next;
        if ((next = rule_search(inductor, a_rule->source, b_rule->target))
            != NULL)
          continue;

        if ((next = rule_insert(inductor, a_rule->source, b_rule->target))
            == NULL)
          return NULL;
        next->tag = INDIRECT_RULE;
        next->reason = reason;
      }
    }

    // ∀(β) | ∃⟨target ⇒ β⟩, create ⟨source ⇒ β⟩ to maintain the source-side
    // transitive closure of β
    jt = rule_iterator(inductor, (Attitude) {target, 1});
    for (const Rule *b_rule; (b_rule = rule_next(&jt)) != NULL;) {
      Rule *next;
      if ((next = rule_search(inductor, source, b_rule->target)) != NULL)
        continue;

      if ((next = rule_insert(inductor, source, b_rule->target)) == NULL)
        return NULL;
      next->tag = INDIRECT_RULE;
      next->reason = reason;

      RuleIterator jt = rule_iterator(inductor, (Attitude) {source, 0});
      for (const Rule *a_rule; (a_rule = rule_next(&jt)) != NULL;) {
        if (!is_implicit_type(a_rule->source))
          continue;

        Rule *next;
        if ((next = rule_search(inductor, a_rule->source, b_rule->target))
            != NULL)
          continue;

        if ((next = rule_insert(inductor, a_rule->source, b_rule->target))
            == NULL)
          return NULL;
        next->tag = INDIRECT_RULE;
        next->reason = reason;
      }
    }

    return result;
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
      if (type_restrain(inductor, argument, target, reason) == NULL)
        return NULL;
    }
    return result;
  }

  MuonMeetType *meet_type;
  if ((meet_type = muon_type_cast(target, meet_type)) != NULL) {
    for (size_t i = 0; i < meet_type->argc; i++) {
      MuonType *argument = meet_type->argv[i];
      if (type_restrain(inductor, source, argument, reason) == NULL)
        return NULL;
    }
    return result;
  }

  // S <: Instance(T): if S is a scheme type then instantiate it to S′ and
  // restrain S′ <: T where T is the matter. Otherwise S <: T, as M <: ∀a. M.
  MuonInstanceType *instance_type;
  if ((instance_type = muon_type_cast(target, instance_type)) != NULL) {
    MuonType *next = source;

    MuonSchemeType *scheme_type;
    if ((scheme_type = muon_type_cast(source, scheme_type)) != NULL) {
      MuonSchemeType *scope = instance_type->as_type.scheme;
      if ((next = scheme_instance(inductor, scheme_type, scope)) == NULL)
        return NULL;
    }

    if (next == instance_type->matter)
      return result;
    if (type_restrain(inductor, next, instance_type->matter, reason) == NULL)
      return NULL;
    return result;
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

    if (type_restrain(inductor, next_source, next_target, reason) == NULL)
      return NULL;
  }

  return result;
}
