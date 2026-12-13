#ifndef MU_INDUCTOR_SCHEME_I
#define MU_INDUCTOR_SCHEME_I

#include "common.h"

/**
 * @brief Return the @a type with @a argv[i] for each bound type in it that
 * points at the <em>i</em>th variable of the scheme @a n binders out
 *
 * To open a scheme, call this on its matter and on each of its bounds with
 * @a n 0. Each of @a argv must be closed, so no index is ever shifted. Only the
 * paths to the bound types replaced are rebuilt; anything else is shared.
 */
MuonType *scheme_open(
    Inductor *inductor, MuonType *type, size_t n, MuonType *const argv[])
  MUON_HINT_SUFFIX(nonnull);

#endif /* MU_INDUCTOR_SCHEME_I */
