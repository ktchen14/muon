#ifndef MU_INDUCTOR_ADJUST_I
#define MU_INDUCTOR_ADJUST_I

#include "common.h"

#include <stddef.h>

/**
 * @brief Return the @a type adjusted to the @a rank, in a position of the
 * @a charge (or NULL on error)
 *
 * The @a type's rank must be greater than the @a rank.
 *
 * A skolem type in it decays to its bound, and an implicit type is copied. A
 * bound type's rank is 0, so it's never adjusted: a scheme is rebuilt around
 * it exactly as a core type is around its members.
 */
MuonType *adjust(Inductor *inductor, MuonType *type, size_t rank, _Bool charge)
  MUON_HINT_SUFFIX(nonnull);

#endif /* MU_INDUCTOR_ADJUST_I */
