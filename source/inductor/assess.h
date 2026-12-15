#ifndef MU_INDUCTOR_ASSESS_I
#define MU_INDUCTOR_ASSESS_I

#include "common.h"

/**
 * @brief Assess whether @a source <: @a target
 *
 * Neither @a source nor @a target may have an implicit type, an instantiation
 * site, or a scheme type in it.
 *
 * @return whether @a source <: @a target
 */
[[gnu::nonnull, gnu::pure]] _Bool assess(MuonType *source, MuonType *target);

#endif /* MU_INDUCTOR_ASSESS_I */
