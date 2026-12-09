#ifndef MU_INDUCTOR_SCHEME_I
#define MU_INDUCTOR_SCHEME_I

#include "common.h"

/**
 * @brief Instantiate each variable of the @a scheme and return the
 * instantiated matter
 *
 * Each variable becomes a fresh implicit type in the @a scope. The bound of
 * each variable is restrained to its instance along a path of the @a rank.
 */
MuonType *scheme_instance(
    Inductor *inductor,
    MuonSchemeType *scheme,
    MuonSchemeType *scope,
    size_t rank)
  MUON_HINT_SUFFIX(nonnull(1, 2));

#endif /* MU_INDUCTOR_SCHEME_I */
