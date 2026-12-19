#ifndef MUON_ENGINE_TYPE_I
#define MUON_ENGINE_TYPE_I

#include <muon/engine/type.h>

#include "common.h"
#include "core.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

/// A type and charge
typedef struct {
  MuonType *type; _Bool charge; //-
} Attitude;

typedef uintptr_t AttitudeCode;

[[gnu::const]] static inline AttitudeCode attitude_encode(Attitude attitude) {
  assert(((AttitudeCode) attitude.type & 1) == 0);
  return (AttitudeCode) attitude.type | attitude.charge;
}

[[gnu::const]] static inline Attitude attitude_decode(AttitudeCode attitude) {
  return (Attitude) {(MuonType *) (attitude & ~(uintptr_t) 1), attitude & 1};
}

/// Return whether attitude @a a is equivalent to attitude @a b
[[gnu::const]] static inline _Bool attitude_eq(Attitude a, Attitude b) {
  return a.type == b.type && a.charge == b.charge;
}

/// Return the hash code of the @a attitude
[[gnu::const]] static inline Hash attitude_hash(Attitude attitude) {
  return hash_continue(hash_object(attitude.type), attitude.charge);
}

/// Return whether the @a attitude is null
[[gnu::const]] static inline _Bool attitude_isnull(Attitude attitude) {
  return attitude_eq(attitude, (Attitude) {});
}

typedef struct {
  union {
    /// @internal Used to traverse a type tree
    struct TypeCursor {
      AttitudeCode anterior;
      size_t i;
    } cursor[2];

    /// @internal Used to assemble a type list
    struct TypeSeries {
      AttitudeCode next;
      union {
        MuonType *result;
      };
    } series[2];
  };

  _Alignas(union {
#define MUON_EMIT(Title, lower, U) Muon##Title lower;
    MUON_EACH_TYPE(MUON_EMIT)
#undef MUON_EMIT
  }) char type[];
} TypeHeader;

typedef struct {
  union {
    struct {
      /// Number of types that are a source to the implicit type
      size_t source_length;

      /// Number of types that are a target of the implicit type
      size_t target_length;
    };
    size_t vertex_length[2];
  };

  _Alignas(TypeHeader) char type_header[];
} ImplicitTypeHeader;

static_assert(offsetof(ImplicitTypeHeader, source_length) == offsetof(ImplicitTypeHeader, vertex_length[0]));
static_assert(offsetof(ImplicitTypeHeader, target_length) == offsetof(ImplicitTypeHeader, vertex_length[1]));

[[gnu::const, gnu::nonnull, gnu::returns_nonnull]]
static inline TypeHeader *type_header(MuonType *type) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-align"
#pragma GCC diagnostic ignored "-Wcast-qual"
  return (TypeHeader *) ((char *) type - offsetof(TypeHeader, type));
#pragma GCC diagnostic pop
}

[[gnu::const, gnu::nonnull, gnu::returns_nonnull]]
static inline ImplicitTypeHeader *implicit_type_header(MuonImplicitType *type) {
  char *header = (char *) type_header(&type->as_type);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-align"
  return (ImplicitTypeHeader *) (header -
      offsetof(ImplicitTypeHeader, type_header));
#pragma GCC diagnostic pop
}

static inline size_t vertex_length(MuonImplicitType *type, _Bool charge) {
  return implicit_type_header(type)->vertex_length[charge];
}

/// Return the cursor of the @a attitude
[[gnu::const, gnu::returns_nonnull]]
static inline struct TypeCursor *type_cursor(Attitude attitude) {
  return &type_header(attitude.type)->cursor[attitude.charge];
}

/// Return the series of the @a attitude
[[gnu::const, gnu::returns_nonnull]]
static inline struct TypeSeries *type_series(Attitude attitude) {
  return &type_header(attitude.type)->series[attitude.charge];
}

/// Push the @a attitude, with its @a result, onto the front of the @a series
static inline void series_push(
    Attitude *series, Attitude attitude, MuonType *result) {
  *type_series(attitude) = (struct TypeSeries) {
    .next = attitude_encode(*series), .result = result
  };
  *series = attitude;
}

/**
 * @brief Pop the attitude at the front of the @a series
 *
 * Its result is stored in @a result unless that's NULL, and its series is
 * cleared.
 *
 * @return the attitude; otherwise a null attitude if the @a series is empty
 */
static inline Attitude series_pop(Attitude *series, MuonType **result) {
  Attitude attitude = *series;
  if (attitude_isnull(attitude))
    return attitude;

  struct TypeSeries *next = type_series(attitude);
  *series = attitude_decode(next->next);
  if (result != NULL)
    *result = next->result;
  *next = (struct TypeSeries) {};
  return attitude;
}

/// Continue into the @a attitude
static inline Attitude type_continue(Attitude origin, Attitude next) {
  struct TypeCursor *cursor = type_cursor(next);
  Attitude attitude = attitude_decode(cursor->anterior);
  assert(attitude_isnull(attitude) && cursor->i == 0);
  return cursor->anterior = attitude_encode(origin), next;
}

/// Return from the @a attitude
static inline Attitude type_return(Attitude origin) {
  struct TypeCursor *cursor = type_cursor(origin);
  origin = attitude_decode(cursor->anterior);
  return *cursor = (struct TypeCursor) {}, origin;
}

/// Return whether the @a type is an implicit type
[[gnu::nonnull, gnu::pure]]
static inline _Bool is_implicit_type(MuonType *type) {
  return type->tag == MUON_IMPLICIT_TYPE;
}

/// Return whether the @a type is ⊥
[[gnu::nonnull, gnu::pure]]
static inline _Bool is_bottom_type(MuonType *type) {
  MuonJoinType *join_type;
  if ((join_type = muon_type_cast(type, join_type)) == NULL)
    return 0;
  return join_type->argc == 0;
}

/// Return whether the @a type is ⊤
[[gnu::nonnull, gnu::pure]]
static inline _Bool is_object_type(MuonType *type) {
  MuonMeetType *meet_type;
  if ((meet_type = muon_type_cast(type, meet_type)) == NULL)
    return 0;
  return meet_type->argc == 0;
}

/// @internal Used in ON_ABSTRACT_TYPE()
static _Thread_local const void *abstract_type;

/// Used with IS_CONCRETE_TYPE() to switch on the tag of the abstract @a type
#define ON_ABSTRACT_TYPE(type) ((typeof(type)) {abstract_type = (type)}->tag)

/// Emit a case within a switch ON_ABSTRACT_TYPE()
#define IS_CONCRETE_TYPE(...) \
  MUON_TYPE_TAG(typeof((struct { __VA_ARGS__, *_; }) {}._)): \
    __VA_ARGS__ = abstract_type;

/// Return the <em>i</em>th type in the abstract type @a origin
static inline Attitude type_at(Attitude origin, size_t i) {
  switch ON_ABSTRACT_TYPE(origin.type) {
    case MUON_BOUND_TYPE:
      return (Attitude) {};

    case IS_CONCRETE_TYPE(MuonCoreType *core_type)
      if (i < core_argc(core_type->core)) {
        MuonCoreMember member = core_at(core_type->core, i);
        _Bool charge = origin.charge ^ member.variance;
        return (Attitude) {core_type->argv[member.i], charge};
      }
      return (Attitude) {};

    case MUON_IMPLICIT_TYPE:
      return (Attitude) {};

    case IS_CONCRETE_TYPE(MuonInstanceType *instance_type)
      return (Attitude[]) {{instance_type->matter, origin.charge}, {}}[i];

    case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
      if (i < join_type->argc)
        return (Attitude) {join_type->argv[i], origin.charge};
      return (Attitude) {};
    }

    case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
      if (i < meet_type->argc)
        return (Attitude) {meet_type->argv[i], origin.charge};
      return (Attitude) {};
    }

    case IS_CONCRETE_TYPE(MuonSkolemType *skolem_type) {
      if (i == 0) {
        MuonType *next = (MuonType *[]) {
          skolem_type->meet, skolem_type->join
        }[origin.charge];
        return (Attitude) {next, origin.charge};
      }
      return (Attitude) {};
    }

    // Each binder's join is at the scheme's charge and its meet at the other
    case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type)
      if (i < 2 * scheme_type->argc) {
        // TODO: overflow
        MuonBinder binder = scheme_type->argv[i / 2];
        if (i % 2 == 0)
          return (Attitude) {binder.join, origin.charge};
        return (Attitude) {binder.meet, !origin.charge};
      }
      if (i > 2 * scheme_type->argc)
        return (Attitude) {};
      return (Attitude) {scheme_type->matter, origin.charge};
  }
}

struct MuonCoreType *core_type_allocate(MuonEngine *engine, MuonCore *core)
  MUON_HINT_SUFFIX(nonnull);

MuonCoreType *core_type_activate(struct MuonCoreType *type)
  MUON_HINT_SUFFIX(nonnull);

struct MuonJoinType *join_type_allocate(MuonEngine *engine, size_t argc)
  MUON_HINT_SUFFIX(nonnull);

MuonJoinType *join_type_activate(struct MuonJoinType *type)
  MUON_HINT_SUFFIX(nonnull);

struct MuonMeetType *meet_type_allocate(MuonEngine *engine, size_t argc)
  MUON_HINT_SUFFIX(nonnull);

MuonMeetType *meet_type_activate(struct MuonMeetType *type)
  MUON_HINT_SUFFIX(nonnull);

/// Allocate a skolem type named @a name at the @a rank, whose join and meet
/// must be set before it's activated
struct MuonSkolemType *skolem_type_allocate(
    MuonEngine *engine, MuonName *name, size_t rank)
  MUON_HINT_SUFFIX(nonnull);

MuonSkolemType *skolem_type_activate(struct MuonSkolemType *type)
  MUON_HINT_SUFFIX(nonnull);

struct MuonSchemeType *scheme_type_allocate(MuonEngine *engine, size_t argc)
  MUON_HINT_SUFFIX(nonnull);

MuonSchemeType *scheme_type_activate(struct MuonSchemeType *type)
  MUON_HINT_SUFFIX(nonnull);

#endif /* MUON_ENGINE_TYPE_I */
