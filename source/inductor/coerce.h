#ifndef MU_INDUCTOR_COERCE_I
#define MU_INDUCTOR_COERCE_I

#include "common.h"

/**
 * @brief Restrain @a source <: @a target for the @a reason, and return 0 (or -1
 * on error)
 *
 * A type that moves into an implicit type or an instantiation site of a lower
 * rank is extruded to that rank first.
 */
[[gnu::nonnull(1, 2, 3)]] int coerce_type(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason);

/// Defer ⟨@a source ⇒ @a target⟩ to be coerced for the @a reason, and return 0
/// (or -1 on error)
[[gnu::nonnull(1, 2, 3)]] int coerce(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason);

#endif /* MU_INDUCTOR_COERCE_I */
