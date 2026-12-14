#ifndef MU_INDUCTOR_COERCE_I
#define MU_INDUCTOR_COERCE_I

#include "common.h"

/**
 * @brief Coerce @a source to @a target for the @a reason
 *
 * Each coercion that follows from it is made as well. A type that moves into
 * an implicit type or an instantiation site of a lower rank is extruded to that
 * rank first.
 *
 * @return 0 on success; otherwise -1
 */
[[gnu::nonnull(1, 2, 3)]] int coerce_type(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason);

/// Defer coercing @a source to @a target for the @a reason
[[gnu::nonnull(1, 2, 3)]] int coerce(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason);

#endif /* MU_INDUCTOR_COERCE_I */
