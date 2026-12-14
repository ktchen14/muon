#ifndef MU_INDUCTOR_EXTRUDE_I
#define MU_INDUCTOR_EXTRUDE_I

#include "common.h"

/**
 * @brief Return the @a type extruded to the @a rank, in a position of the
 * @a charge (or NULL on error)
 *
 * A skolem type in it decays to its bound, and an implicit type is copied. A
 * bound type's rank is 0, so it's never extruded: a scheme is rebuilt around
 * it exactly as a core type is around its members.
 */
MuonType *extrude(Inductor *inductor, MuonType *type, size_t rank, _Bool charge)
  MUON_HINT_SUFFIX(nonnull);

#endif /* MU_INDUCTOR_EXTRUDE_I */
