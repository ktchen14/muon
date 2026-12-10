#ifndef MU_INDUCTOR_INDUCE_I
#define MU_INDUCTOR_INDUCE_I

#include "common.h"

#include <assert.h>
#include <stddef.h>

/**
 * @brief Restrain @a source <: @a target, and return 0 (or -1 on error)
 *
 * A type that moves into an implicit type or an instantiation site of a lower
 * rank is extruded to that rank first.
 */
int type_restrain(
    Inductor *inductor, MuonType *source, MuonType *target, MuonNode *reason)
  MUON_HINT_SUFFIX(nonnull(1, 2, 3));

#endif /* MU_INDUCTOR_INDUCE_I */
