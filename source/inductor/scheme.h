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
 * @brief Open the @a scheme with @a argv[i] for each bound type in it that
 * points at its <em>i</em>th variable
 *
 * Each type in the @a scheme that points at it is opened, and its result is
 * given by open_result() until scheme_close(). A type shared among them is
 * opened only once.
 *
 * Each of @a argv must be closed, so no index is ever shifted. Only the paths
 * to the bound types replaced are rebuilt; anything else is shared.
 *
 * Return the opened matter, or NULL on failure, with nothing to close.
 */
[[gnu::nonnull]] MuonType *scheme_open(
    MuonEngine *engine, MuonSchemeType *scheme, MuonType *const argv[]);

/**
 * @brief Enter the @a scheme at the @a rank, with a skolem type for each of its
 * binders, and draw a rule from its opened matter to it
 *
 * Return the entrance, or NULL on failure.
 */
SchemeEntrance *scheme_entrance(
    Inductor *inductor, MuonSchemeType *scheme, size_t rank)
  MUON_HINT_SUFFIX(nonnull);

/**
 * @brief Instantiate the @a scheme at the @a rank, with a fresh implicit type
 * for each of its binders, for the @a reason
 *
 * Each implicit type is coerced to lie within its binder's bounds.
 *
 * Return the instantiated matter, or NULL on failure.
 */
MuonType *scheme_instance(
    Inductor *inductor, MuonSchemeType *scheme, size_t rank, MuonNode *reason)
  MUON_HINT_SUFFIX(nonnull(1, 2));

/// The result of opening @a type in scheme_open(), where a type that points at
/// the scheme being opened has rise @a rise
[[gnu::nonnull]] MuonType *open_result(MuonType *type, size_t rise);

/// Clear the series of each type opened in scheme_open() of the @a scheme
[[gnu::nonnull]] void scheme_close(MuonSchemeType *scheme);

#endif /* MU_INDUCTOR_SCHEME_I */
