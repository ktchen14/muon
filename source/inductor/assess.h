#ifndef MU_INDUCTOR_ASSESS_I
#define MU_INDUCTOR_ASSESS_I

#include "common.h"

/**
 * @brief Assess whether @a source <: @a target
 *
 * Neither @a source nor @a target may have an implicit type or an instantiation
 * site in it. Two different scheme types are never compared, so this can return
 * 0 even if one is a subtype of the other.
 *
 * @return whether @a source <: @a target
 */
[[gnu::nonnull, gnu::pure]] _Bool assess(MuonType *source, MuonType *target);

#endif /* MU_INDUCTOR_ASSESS_I */
