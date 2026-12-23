#include "assess.h"

#include "common.h"

#include <assert.h>
#include <stddef.h>

// NOLINTNEXTLINE(misc-no-recursion)
_Bool assess(MuonType *source, MuonType *target) {
  assert(source->rise == 0 && target->rise == 0);

  if (source == target)
    return 1;

  // S₁ ∨ … ∨ Sₙ <: T iff each Sᵢ <: T, so ⊥ <: T
  MuonJoinType *source_join;
  if ((source_join = muon_type_cast(source, source_join)) != NULL) {
    for (size_t i = 0; i < source_join->argc; i++) {
      if (!assess(source_join->argv[i], target))
        return 0;
    }
    return 1;
  }

  // S <: T₁ ∧ … ∧ Tₙ iff S <: each Tᵢ, so S <: ⊤
  MuonMeetType *target_meet;
  if ((target_meet = muon_type_cast(target, target_meet)) != NULL) {
    for (size_t i = 0; i < target_meet->argc; i++) {
      if (!assess(source, target_meet->argv[i]))
        return 0;
    }
    return 1;
  }

  // Otherwise S <: T if any alternative does: S₁ ∧ … ∧ Sₙ <: T if some Sᵢ <: T,
  // and ρ <: T if ub(ρ) <: T. Likewise on the right with a join and lb(ρ).
  _Bool alternative = 0;

  MuonMeetType *source_meet;
  if ((source_meet = muon_type_cast(source, source_meet)) != NULL) {
    alternative = 1;
    for (size_t i = 0; i < source_meet->argc; i++) {
      if (assess(source_meet->argv[i], target))
        return 1;
    }
  }

  MuonSkolemType *source_skolem;
  if ((source_skolem = muon_type_cast(source, source_skolem)) != NULL) {
    alternative = 1;
    if (assess(source_skolem->meet, target))
      return 1;
  }

  MuonJoinType *target_join;
  if ((target_join = muon_type_cast(target, target_join)) != NULL) {
    alternative = 1;
    for (size_t i = 0; i < target_join->argc; i++) {
      if (assess(source, target_join->argv[i]))
        return 1;
    }
  }

  MuonSkolemType *target_skolem;
  if ((target_skolem = muon_type_cast(target, target_skolem)) != NULL) {
    alternative = 1;
    if (assess(source, target_skolem->join))
      return 1;
  }

  if (alternative)
    return 0;

  // TODO: A scheme type can also be instantiated to the target. Once reduce
  // records each instantiation between solutions, look for one here.
  if (source->tag == MUON_SCHEME_TYPE || target->tag == MUON_SCHEME_TYPE)
    return 0;

  MuonCoreType *core_source = muon_type_cast(source, core_source);
  assert(core_source != NULL);

  MuonCoreType *core_target = muon_type_cast(target, core_target);
  assert(core_target != NULL);

  if (core_source->core != core_target->core)
    return 0;

  MuonCore *core = core_source->core;
  for (size_t i = 0; i < core_argc(core); i++) {
    MuonCoreMember member = core_at(core, i);
    MuonType *next_source = core_source->argv[member.i];
    MuonType *next_target = core_target->argv[member.i];
    if (member.variance) {
      MuonType *t = next_source;
      next_source = next_target;
      next_target = t;
    }

    if (!assess(next_source, next_target))
      return 0;
  }

  return 1;
}
