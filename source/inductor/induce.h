#ifndef MU_INDUCTOR_INDUCE_I
#define MU_INDUCTOR_INDUCE_I

#include "common.h"

#include <assert.h>
#include <stddef.h>

/**
 * @brief Restrain @a source <: @a target along a path of the @a rank, and
 * return 0 (or -1 on error)
 *
 * The @a rank is the rank of the innermost scope that sees the whole path. An
 * edge at the same or a lower rank already holds this. An edge at a higher
 * rank is lowered to the @a rank, and everything it implies is derived again.
 *
 * Neither type is stored as an edge to itself. An implicit type is a subtype
 * of itself, but the path lowers it to the @a rank. Any other type is
 * compared with itself like any other pair.
 */
int type_restrain(
    Inductor *inductor,
    MuonType *source,
    MuonType *target,
    size_t rank,
    MuonNode *reason) MUON_HINT_SUFFIX(nonnull(1, 2, 3));

#endif /* MU_INDUCTOR_INDUCE_I */
