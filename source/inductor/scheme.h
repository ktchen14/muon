#ifndef MU_INDUCTOR_SCHEME_I
#define MU_INDUCTOR_SCHEME_I

#include "common.h"

/**
 * @brief Open the @a scheme with @a argv[i] for each bound type in it that
 * points at its <em>i</em>th variable
 *
 * Each type in the @a scheme that points at it is opened, and its result put in
 * the series of its attitude, until scheme_close(). Its matter is at charge 0,
 * and the meet and join of each binder at charge 0 and 1. A type that doesn't
 * point at the @a scheme has no result, as it's its own. A type shared among
 * them is opened only once.
 *
 * Each of @a argv must be closed, so no index is ever shifted. Only the paths
 * to the bound types replaced are rebuilt; anything else is shared.
 *
 * Return the opened matter, or NULL on failure, with nothing to close.
 */
MuonType *scheme_open(
    Inductor *inductor, MuonSchemeType *scheme, MuonType *const argv[])
  MUON_HINT_SUFFIX(nonnull);

/// Clear the series of each type opened in scheme_open() of the @a scheme
void scheme_close(MuonSchemeType *scheme) MUON_HINT_SUFFIX(nonnull);

#endif /* MU_INDUCTOR_SCHEME_I */
