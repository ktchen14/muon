#ifndef MUON_ENGINE_TYPE_H
#define MUON_ENGINE_TYPE_H

#include "common.h"
#include "core.h"
#include "name.h"

#include <limits.h>
#include <stddef.h>

/// Expands to emit(Title, lower, UPPER, ...) for each concrete subtype of
/// MuonType
#define MUON_EACH_TYPE(emit, ...) \
  emit(BoundType, bound_type, BOUND_TYPE __VA_OPT__(,) __VA_ARGS__) \
  emit(CoreType, core_type, CORE_TYPE __VA_OPT__(,) __VA_ARGS__) \
  emit(ImplicitType, implicit_type, IMPLICIT_TYPE __VA_OPT__(,) __VA_ARGS__) \
  emit(InstanceType, instance_type, INSTANCE_TYPE __VA_OPT__(,) __VA_ARGS__) \
  emit(JoinType, join_type, JOIN_TYPE __VA_OPT__(,) __VA_ARGS__) \
  emit(MeetType, meet_type, MEET_TYPE __VA_OPT__(,) __VA_ARGS__) \
  emit(SchemeType, scheme_type, SCHEME_TYPE __VA_OPT__(,) __VA_ARGS__) \
  emit(SkolemType, skolem_type, SKOLEM_TYPE __VA_OPT__(,) __VA_ARGS__)

/// An enumeration over each concrete subtype of MuonType
typedef enum {
#define MUON_EMIT(T, l, UPPER) MUON_##UPPER,
  MUON_EACH_TYPE(MUON_EMIT)
#undef MUON_EMIT
} MuonTypeTag;

enum {
#define MUON_EMIT(...) + 1
  /// Number of distinct concrete subtypes of MuonType
  MUON_TYPE_NUMBER = MUON_EACH_TYPE(MUON_EMIT),
#undef MUON_EMIT
};

/**
 * @brief An abstract type
 *
 * Note that a MuonType is a constant object; the mutable equivalent is a
 * <tt>struct MuonType</tt>.
 */
typedef const struct MuonType {
  MuonTypeTag tag : sizeof(MuonTypeTag) * CHAR_BIT - 1;
  _Bool explicit : 1;
  const MuonEngine *engine;
  size_t id;

  /// The deepest rank of what's free in this type: for an implicit type, a
  /// skolem type or an instantiation site, its own rank
  size_t rank;

  /// The furthest binder out from this type that a bound type in it points
  /// at, counting the innermost binder around it as 1, or 0 if it's closed
  size_t loose;
} MuonType;

/// The header that each MuonType subtype must have
#define MUON_TYPE_HEADER struct MuonType as_type

/**
 * @brief A bound variable: the index-th variable of the loose-th binder out,
 * counting the innermost binder around it as 1
 *
 * Which binder it points at is its loose, so it isn't stored apart from that.
 */
typedef const struct MuonBoundType {
  MUON_TYPE_HEADER;
  size_t index;
} MuonBoundType;

typedef const struct MuonCoreType {
  MUON_TYPE_HEADER;
  MuonCore *core;
  MuonType *argv[/* core->argc */];
} MuonCoreType;

typedef const struct MuonImplicitType {
  MUON_TYPE_HEADER;
} MuonImplicitType;

/**
 * @brief An instantiation site, Instance(matter)
 *
 * A use-only type: it only ever appears as the target of a constraint, never as
 * a source, a child of another type, or the type of an expression. When an atom
 * S reaches it, S is instantiated if it's a scheme type, and the result
 * restrained to the matter.
 */
typedef const struct MuonInstanceType {
  MUON_TYPE_HEADER;
  size_t site; ///< The rank to instantiate into
  MuonType *matter;
} MuonInstanceType;

/// A join type, e.g. α ⊔ β, or ⊥
typedef const struct MuonJoinType {
  MUON_TYPE_HEADER;
  size_t argc;
  MuonType *argv[] MUON_HINT(counted_by(argc));
} MuonJoinType;

/// A meet type, e.g. α ⊓ β, or ⊤
typedef const struct MuonMeetType {
  MUON_TYPE_HEADER;
  size_t argc;
  MuonType *argv[] MUON_HINT(counted_by(argc));
} MuonMeetType;

/// A skolem: a fresh rigid variable, made by opening a scheme
typedef const struct MuonSkolemType {
  MUON_TYPE_HEADER;
  MuonName *name;
  MuonType *join;
  MuonType *meet;
} MuonSkolemType;

/// A binder in a scheme type
typedef struct MuonBinder {
  MuonName *name;
  MuonType *join;
  MuonType *meet;
} MuonBinder;

/// A scheme type, ∀(a, b, … in matter)
typedef const struct MuonSchemeType {
  MUON_TYPE_HEADER;
  MuonType *matter;
  size_t argc;
  MuonBinder argv[] MUON_HINT(counted_by(argc));
} MuonSchemeType;

/// @internal Used to emit each branch in MUON_TYPE_TAG()
#define MUON_TYPE_TAG_EMIT(Title, l, UPPER) , Muon##Title *: MUON_##UPPER

/// Return the enumerator indicative of the concrete @a type subtype
#define MUON_TYPE_TAG(type) _Generic( \
  (type) {} MUON_EACH_TYPE(MUON_TYPE_TAG_EMIT))

/// @internal Used to decide the cast result in muon_type_cast()
MUON_HINT(nonnull, pure)
static inline MuonType *muon_type_cast(MuonType *type, MuonTypeTag tag) {
  return type->tag == tag ? type : NULL;
}

/**
 * @brief Downcast the @a abstract type to the <tt>typeof(concrete)</tt>
 */
#define muon_type_cast(type, concrete) ( \
  (typeof(concrete)) muon_type_cast((type), MUON_TYPE_TAG(typeof(concrete))) \
)

/// Create a bound type, the @a index th variable of the @a loose th binder out,
/// in the @a engine
MuonBoundType *muon_bound_type(MuonEngine *engine, size_t loose, size_t index)
  MUON_HINT_SUFFIX(nonnull);

MuonCoreType *muon_core_type(
    MuonEngine *engine, MuonCore *core, MuonType *const argv[])
  MUON_HINT_SUFFIX(nonnull(1, 2));

/// Create a boolean type in the @a engine
MuonCoreType *muon_boolean_type(MuonEngine *engine)
  MUON_HINT_SUFFIX(nonnull);

/// Create an integer type in the @a engine
MuonCoreType *muon_integer_type(MuonEngine *engine)
  MUON_HINT_SUFFIX(nonnull);

/// Create a lambda type in the @a engine
MuonCoreType *muon_lambda_type(
    MuonEngine *engine, MuonType *argument, MuonType *output)
  MUON_HINT_SUFFIX(nonnull);

/// Create a vector type in the @a engine
MuonCoreType *muon_vector_type(MuonEngine *engine, MuonType *matter)
  MUON_HINT_SUFFIX(nonnull);

/// Create an implicit type, of the @a rank, in the @a engine
MuonImplicitType *muon_implicit_type(MuonEngine *engine, size_t rank)
  MUON_HINT_SUFFIX(nonnull);

/// Create an instantiation site of the @a rank, that creates implicit types at
/// the @a site rank, and restrains to @a matter
MuonInstanceType *muon_instance_type(
    MuonEngine *engine, size_t rank, size_t site, MuonType *matter)
  MUON_HINT_SUFFIX(nonnull);

/// Create a join type in the @a engine
MuonJoinType *muon_join_type(
    MuonEngine *engine, size_t argc, MuonType *const argv[/* argc */])
  MUON_HINT_SUFFIX(nonnull(1));

/// Create a meet type in the @a engine
MuonMeetType *muon_meet_type(
    MuonEngine *engine, size_t argc, MuonType *const argv[/* argc */])
  MUON_HINT_SUFFIX(nonnull(1));

/// Create a scheme type over the @a matter, of the @a argc binders in @a argv,
/// in the @a engine
MuonSchemeType *muon_scheme_type(
    MuonEngine *engine,
    MuonType *matter,
    size_t argc,
    const MuonBinder argv[/* argc */])
  MUON_HINT_SUFFIX(nonnull(1, 2));

/// A scheme that encloses a type that muon_type_debug() emits
struct MuonTypeDebugScheme {
  MuonSchemeType *scheme;

  /// The scheme that encloses this one, or NULL if none does
  const struct MuonTypeDebugScheme *outer;
};

/// Optional arguments to muon_type_debug()
struct MuonTypeDebugArgs {
  _Bool id; ///< Whether to emit the id of each type

  /// The innermost scheme that encloses the type, used to name its bound types,
  /// or NULL if none does
  const struct MuonTypeDebugScheme *scheme;

  /// How strongly this position binds to the parent operator; print parentheses
  /// if this expression is weaker than strength.
  unsigned int strength;
};

/// Emit debugging information on the abstract @a type to the debug stream
void muon_type_debug(MuonType *type, struct MuonTypeDebugArgs args)
  MUON_HINT_SUFFIX(nonnull);

/// Emit debugging information on the abstract @a type to the debug stream
#define muon_type_debug(type, ...) \
  muon_type_debug((type), (struct MuonTypeDebugArgs) {__VA_ARGS__})

#endif /* MUON_ENGINE_TYPE_H */
