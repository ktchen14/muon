#ifndef MUON_INDUCTOR_COMMON_I
#define MUON_INDUCTOR_COMMON_I

#include <muon/inductor.h> // IWYU pragma: export

#include "../common.h" // IWYU pragma: export
#include "../detector.h"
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

  /// Relates a type to its adjustment to a lower rank
  ADJUST_RULE,

  /// Implied by a path through its center, like an INDIRECT_RULE, but with an
  /// end whose rank is too high for the rank invariant to allow the rule. The
  /// coercion it stands for is carried out by rules elsewhere.
  PROJECTED_RULE,
} RuleTag;

typedef struct {
  Hash hash;
  Attitude root;
  size_t rank;
  MuonType *result;
} Adjustment;

/// An edge ⟨source ⇒ target⟩ in the type graph, i.e. source <: target
typedef struct {
  Hash hash;

  union {
    MUON_HINT(packed) struct {
      MuonType *source;
      MuonType *target;
    };

    MuonType *vertex[2];
  };

  RuleTag tag;

  MuonNode *reason; // optional

  MuonType *center; // INDIRECT_RULE or PROJECTED_RULE
} Rule;

/// The i-th bound of an implicit type at a charge: the vertex at the other end
/// of a rule that has the implicit type at one end
typedef struct {
  Hash hash;
  MuonImplicitType *type;
  _Bool charge;
  size_t i;
  MuonType *vertex;
} Bound;

struct Inductor {
  MuonEngine *engine;
  const detect_result_t *detect;
  const MuonModule *module;

  size_t node_offset[MUON_NODE_NUMBER + 1];
  struct NodeType {
    MuonType *source;
    MuonType *target;
  } *node;

  /// Each rule so far, by its source and target
  HashVector(Rule) rule;

  /// Each bound of each implicit type so far, by the implicit type, charge, and
  /// i
  HashVector(Bound) bound;

  /// Each adjustment made so far, by the attitude it was adjusted from (its
  /// root) and the rank it was adjusted to
  HashVector(Adjustment) adjustment;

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

/// Return the hash code of a rule with the @a source and @a target
[[gnu::const]] static inline Hash rule_hash(
    MuonType *source, MuonType *target) {
  return hash_continue(hash_object(source), target) | ~((Hash) -1 >> 1);
}

/// Return the hash code of the @a i th bound of the implicit @a type at the
/// @a charge
[[gnu::const]] static inline Hash bound_hash(
    MuonImplicitType *type, _Bool charge, size_t i) {
  Attitude attitude = {&type->as_type, charge};
  return attitude_hash(attitude) + i | ~((Hash) -1 >> 1);
}

/// Return the vertex of the @a i th bound of the implicit @a type at the
/// @a charge in the @a inductor
[[gnu::nonnull]] static inline MuonType *bound_at(const Inductor *inductor,
    MuonImplicitType *type, _Bool charge, size_t i) {
  assert(i < vertex_length(type, charge));
  Hash hash = bound_hash(type, charge, i);

  const Bound *bound;
  size_t j = 0;
  while ((bound = hash_at(inductor->bound, hash, j++)) != NULL) {
    if (bound->hash != hash)
      continue;
    if (bound->type != type)
      continue;
    if (bound->charge != charge)
      continue;
    if (bound->i != i)
      continue;
    return bound->vertex;
  }
  unreachable();
}

/// Return the rule @a source ⇒ @a target in the @a inductor, or NULL if it
/// isn't there. Either way, unless @a offset is NULL, store into it where the
/// search stopped, as an offset from its hash code; if it isn't there, that's
/// where to insert it.
[[gnu::nonnull(1, 2, 3)]] static inline Rule *rule_search(
    const Inductor *inductor, MuonType *source, MuonType *target,
    size_t *offset) {
  Hash hash = rule_hash(source, target);

  Rule *rule;
  size_t i;
  for (i = 0; (rule = hash_at(inductor->rule, hash, i)) != NULL; i++) {
    if (rule->hash == hash && rule->source == source && rule->target == target)
      break;
  }

  if (offset != NULL)
    *offset = i;
  return rule;
}

/// Insert the rule @a source ⇒ @a target into the @a inductor at the
/// @a offset from its hash code that rule_search() stored when it didn't find
/// it
static inline Rule *rule_insert(Inductor *inductor,
    MuonType *source, MuonType *target, size_t offset) {
  Rule rule = {
    .hash = rule_hash(source, target),
    .source = source,
    .target = target,
    .reason = inductor->reason,
  };

  HashVector(Rule) vector;
  if ((vector = hash_insert(inductor->rule, &rule, offset)) == NULL)
    return NULL;
  inductor->rule = vector;

  MuonImplicitType *implicit_type;

  // If the source is an implicit type, then the target is a bound of it at
  // charge 1
  if ((implicit_type = muon_type_cast(source, implicit_type)) != NULL) {
    ImplicitTypeHeader *header = implicit_type_header(implicit_type);

    Bound bound = {
      .hash = bound_hash(implicit_type, 1, header->target_length),
      .type = implicit_type,
      .charge = 1,
      .i = header->target_length,
      .vertex = target,
    };

    size_t i = 0;
    while (hash_at(inductor->bound, bound.hash, i) != NULL)
      i++;

    HashVector(Bound) vector;
    if ((vector = hash_insert(inductor->bound, &bound, i)) == NULL)
      return NULL;
    inductor->bound = vector;

    header->target_length++;
  }

  // If the target is an implicit type, then the source is a bound of it at
  // charge 0
  if ((implicit_type = muon_type_cast(target, implicit_type)) != NULL) {
    ImplicitTypeHeader *header = implicit_type_header(implicit_type);

    Bound bound = {
      .hash = bound_hash(implicit_type, 0, header->source_length),
      .type = implicit_type,
      .charge = 0,
      .i = header->source_length,
      .vertex = source,
    };

    size_t i = 0;
    while (hash_at(inductor->bound, bound.hash, i) != NULL)
      i++;

    HashVector(Bound) vector;
    if ((vector = hash_insert(inductor->bound, &bound, i)) == NULL)
      return NULL;
    inductor->bound = vector;

    header->source_length++;
  }

  // A rehash can move the rule, so find it again
  return rule_search(inductor, source, target, NULL);
}

/// Insert the rule @a source ⇒ @a target, with the @a tag and @a center, into
/// the @a inductor unless a rule @a source ⇒ @a target is already there. Return
/// 1 if it's inserted, 0 if it was there, or -1 on error.
static inline int rule_assure(Inductor *inductor, MuonType *source,
    MuonType *target, RuleTag tag, MuonType *center) {
  size_t k;
  if (rule_search(inductor, source, target, &k) != NULL)
    return 0;

  Rule *rule;
  if ((rule = rule_insert(inductor, source, target, k)) == NULL)
    return -1;
  rule->tag = tag;
  rule->center = center;
  return 1;
}

#endif /* MUON_INDUCTOR_COMMON_I */
