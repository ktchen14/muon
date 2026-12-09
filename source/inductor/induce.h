#ifndef MU_INDUCTOR_INDUCE_I
#define MU_INDUCTOR_INDUCE_I

#include "common.h"

#include <assert.h>
#include <stddef.h>

/**
 * @brief Restrain @a source <: @a target along a path of the @a rank
 *
 * The @a rank is the rank of the innermost scope that sees the whole path.
 */
Rule *type_restrain(
    Inductor *inductor,
    MuonType *source,
    MuonType *target,
    size_t rank,
    MuonNode *reason) MUON_HINT_SUFFIX(nonnull(1, 2, 3));

#endif /* MU_INDUCTOR_INDUCE_I */
