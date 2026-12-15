#ifndef MU_INDUCTOR_ADJUST_I
#define MU_INDUCTOR_ADJUST_I

#include "common.h"

#include <stddef.h>

/**
 * @brief Return the @a type adjusted to the @a rank, in a position of the
 * @a charge (or NULL on error)
 *
 * A skolem type in it decays to its bound, and an implicit type is copied. A
 * bound type's rank is 0, so it's never adjusted: a scheme is rebuilt around
 * it exactly as a core type is around its members.
 */
MuonType *adjust(Inductor *inductor, MuonType *type, size_t rank, _Bool charge)
  MUON_HINT_SUFFIX(nonnull);

/// The deepest rank of a type that can flow into the @a type
[[gnu::nonnull, gnu::pure]] static inline size_t intake_rank(MuonType *type) {
  switch (type->tag) {
    case MUON_IMPLICIT_TYPE:
    case MUON_INSTANCE_TYPE:
      return type->rank;

    default:
      return -1;
  }
}

#endif /* MU_INDUCTOR_ADJUST_I */
