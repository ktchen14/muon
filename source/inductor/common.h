#ifndef MUON_INDUCTOR_COMMON_I
#define MUON_INDUCTOR_COMMON_I

#include <muon/inductor.h> // IWYU pragma: export

#include "../common.h" // IWYU pragma: export
#include "../detector/detect.h"
#include "../engine.h" // IWYU pragma: export

#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>

typedef struct Inductor MuonInductor;
typedef struct Inductor Inductor;

typedef enum {
  NORMAL_RULE,
  INDIRECT_RULE,
} RuleTag;

/// An edge ⟨source ⇒ target⟩ in the type graph, i.e. source <: target
typedef struct {
  union {
    MUON_HINT(packed) struct {
      MuonType *source;
      MuonType *target;
    };

    MuonType *vertex[2];
  };

  RuleTag tag;

  MuonNode *reason; // optional

  MuonType *center; // INDIRECT_RULE
} Rule;

struct Inductor {
  MuonEngine *engine;
  const detect_result_t *detect;
  const MuonModule *module;

  size_t node_offset[MUON_NODE_NUMBER + 1];
  struct NodeType {
    MuonType *source;
    MuonType *target;
  } *node;

  size_t rule_length;
  size_t rule_volume;
  Rule *edge;

  /// Each adjustment made so far, by the type it was adjusted from (its root),
  /// the rank it was adjusted to, and the charge of the position it's in. It's
  /// searched linearly.
  size_t adjustment_length;
  size_t adjustment_volume;
  struct Adjustment {
    MuonType *root;
    size_t rank;
    _Bool charge;
    MuonType *result;
  } *adjustment;

  /// Each source ⇒ target still to be coerced, with the node that's its reason,
  /// in a stack
  // TODO: Replace this with a vector
  size_t restraint_length;
  struct Restraint {
    MuonType *source;
    MuonType *target;
    MuonNode *reason;
  } restraint[1024];

  MuonCore *datatype_core;

  /// Node to record as the reason on each inserted rule
  MuonNode *reason;

  /**
   * @brief The rank of the open scope: the number of ∀ expressions whose bodies
   * are open, so 0 for the static scope
   *
   * The scopes opened by ∀ expressions form a tree, and comparing their ranks
   * is safe because:
   *
   * 1. Scopes form a tree, entered and left in stack order. Nothing else
   *    creates one; in particular, comparing types never does.
   * 2. Types propagate up and down the tree, along edges.
   * 3. The inductor relates two types only where it holds a reference to both,
   *    in the open scope. It reaches a type by name (the open scope or an
   *    ancestor, since a name's type is created where it's defined) or because
   *    a scope it contains returned it (a descendant). Either way the type is
   * on a chain with the open scope, and a returned type is seen from above,
   *    where its insides aren't visible.
   *
   * So no comparison happens at a rank that can see inside something it
   * shouldn't, and the scope of each rank a type is adjusted to is on a chain
   * with the type's own scope. Types from sibling scopes can meet, but only at
   * a common ancestor.
   */
  size_t rank;

  /// The entrance of the innermost scheme whose body is open, or NULL if none
  /// is
  struct SchemeEntrance *entrance;

  /// The length of solution, and half that of semisolution: the number of
  /// types that can be solved
  size_t type_length;

  /// Each type's solution by its id, or NULL if it isn't solved yet
  MuonType **solution;

  /// Each implicit type's solution at each charge, by its id * 2 + charge, or
  /// NULL if it isn't solved at that charge yet
  MuonType **semisolution;

  /// Scratch space to collect the bounds of an implicit type
  Vector(MuonType *) vector;
};

typedef struct {
  const Inductor *inductor;
  Attitude attitude;
  size_t i;
} RuleIterator;

[[gnu::nonnull]] static inline const Rule *rule_search(
    const Inductor *inductor, MuonType *source, MuonType *target) {
  for (size_t i = 0; i < inductor->rule_length; i++) {
    Rule *edge = &inductor->edge[i];
    if (edge->source == source && edge->target == target)
      return edge;
  }
  return NULL;
}

[[gnu::nonnull]] static inline RuleIterator rule_iterator(
    const Inductor *inductor, Attitude attitude) {
  return (RuleIterator) {.inductor = inductor, .attitude = attitude};
}

[[gnu::nonnull]] static inline const Rule *rule_next(RuleIterator *it) {
  _Bool charge = it->attitude.charge;
  for (size_t i; (i = it->i++) < it->inductor->rule_length;) {
    Rule *edge = &it->inductor->edge[i];
    if (edge->vertex[!charge] != it->attitude.type)
      continue;
    return edge;
  }

  return NULL;
}

static inline Rule *rule_insert(
    Inductor *inductor, MuonType *source, MuonType *target) {
  if (inductor->rule_length >= inductor->rule_volume) {
    size_t volume = inductor->rule_volume;
    if (rare(__builtin_mul_overflow(volume, 2, &volume)))
      return errno = ENOMEM, NULL;

    size_t size;
    if (rare(__builtin_mul_overflow(volume, sizeof(Rule), &size)))
      return errno = ENOMEM, NULL;

    Rule *data;
    if ((data = realloc(inductor->edge, size)) == NULL)
      return NULL;
    inductor->edge = data;

    inductor->rule_volume = volume;
  }

  Rule *result = &inductor->edge[inductor->rule_length++];
  *result = (Rule) {
    .source = source,
    .target = target,
    .reason = inductor->reason,
  };
  return result;
}

static inline const Rule *indirect_rule(
    Inductor *inductor, MuonType *source, MuonType *target, MuonType *center) {
  Rule *rule;
  if ((rule = rule_insert(inductor, source, target)) == NULL)
    return NULL;
  rule->tag = INDIRECT_RULE;
  rule->center = center;
  return rule;
}

#endif /* MUON_INDUCTOR_COMMON_I */
