#ifndef MU_INDUCTOR_SCHEME_I
#define MU_INDUCTOR_SCHEME_I

#include "common.h"

#include <stddef.h>

typedef struct SchemeEntrance SchemeEntrance;

/// A scheme opened with a skolem type for each of its binders, in a stack of
/// them
struct SchemeEntrance {
  /// The opening below this one in its stack, or NULL if it's the bottom
  SchemeEntrance *anterior;

  /// The matter of the scheme, opened with these skolem types
  MuonType *matter;

  /// The skolem type opened for each binder of the scheme
  MuonSkolemType *argv[];
};

/**
 * @brief Enter the @a scheme at the @a rank
 *
 * Each of its binders is opened with a fresh skolem type, and a rule is drawn
 * from its opened matter to it.
 *
 * @return the entrance on success; otherwise @c NULL
 */
[[gnu::nonnull]] SchemeEntrance *scheme_entrance(
    Inductor *inductor, MuonSchemeType *scheme, size_t rank);

/**
 * @brief Instantiate the @a scheme at the @a rank
 *
 * Each of its binders is opened with a fresh implicit type, which is coerced to
 * lie within the binder's bounds. A rule that holds these types is drawn from
 * the scheme to its opened matter.
 *
 * @return the instance's matter on success; otherwise @c NULL
 */
[[gnu::nonnull]] MuonType *scheme_instance(
    Inductor *inductor, MuonSchemeType *scheme, size_t rank);

#endif /* MU_INDUCTOR_SCHEME_I */
