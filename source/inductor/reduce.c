#include "reduce.h"

#include "assess.h"
#include "common.h"
#include "node.h"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/// Return @a attitude with the same type and opposite charge
[[gnu::const]] static inline Attitude attitude_invert(Attitude attitude) {
  return (Attitude) {attitude.type, !attitude.charge};
}

[[gnu::nonnull]] static inline MuonType *assign_solution(
    Inductor *inductor, MuonType *type, MuonType *solution) {
  assert(type->id < inductor->type_length);
  assert(solution->explicit);
  return inductor->solution[type->id] = solution;
}

[[gnu::nonnull]] static MuonType *assign_semisolution(
    Inductor *inductor, Attitude attitude, MuonType *semisolution) {
  assert(attitude.type != NULL && is_implicit_type(attitude.type));
  assert(attitude.type->id < inductor->type_length);
  assert(semisolution->explicit);
  size_t i = attitude.type->id * 2 + attitude.charge;
  return inductor->semisolution[i] = semisolution;
}

static MuonType *type_semisolution(
    const Inductor *inductor, Attitude attitude) {
  assert(attitude.type != NULL && is_implicit_type(attitude.type));
  assert(attitude.type->id < inductor->type_length);
  size_t i = attitude.type->id * 2 + attitude.charge;
  return inductor->semisolution[i];
}

/// Compute the overall solution for an implicit type from its two
/// attitude-specific solutions.  Kept as a separate function so that the
/// resolution strategy can be enhanced later.
static MuonType *implicit_solution(
    Inductor *inductor, MuonType *semisolution[static 2]) {
  assert(semisolution[0] != NULL && semisolution[1] != NULL);

  if (is_bottom_type(semisolution[0]))
    return semisolution[0];

  // if (is_object_type(semisolution[1]))
  //   return semisolution[1];

  if (semisolution[0]->tag != MUON_JOIN_TYPE)
    return semisolution[0];

  // if (semisolution[1]->tag != MUON_MEET_TYPE)
  //   return semisolution[1];

  return semisolution[0];
}

/// Return whether the @a vertex, a bound of the implicit type of the
/// @a attitude at its charge, is a type that its semisolution there is made
/// from
[[gnu::nonnull, gnu::pure]] static _Bool is_bound_rule(
    const Inductor *inductor, Attitude attitude, MuonType *vertex) {
  assert(is_implicit_type(attitude.type));

  // An implicit type of a higher rank can mention a type that's out of scope
  // here, so it's never descended into. Each bound that reaches this type
  // through it is adjusted and drawn here directly instead.
  if (is_implicit_type(vertex) && vertex->rank > attitude.type->rank)
    return 0;

  // An edge to a scheme type generalizes its matter
  if (attitude.charge && vertex->tag == MUON_SCHEME_TYPE)
    return 0;

  // At charge 0 the vertex is the rule's source; at charge 1 it's the target
  MuonType *source = attitude.charge ? attitude.type : vertex;
  MuonType *target = attitude.charge ? vertex : attitude.type;

  size_t k;
  const Rule *rule = rule_search(inductor, source, target, &k);
  assert(rule != NULL);

  // It's implied by a path through its center, so the bound comes from there
  if (rule->tag == INDIRECT_RULE)
    return 0;

  return 1;
}

/// Return the next type that the solution of the @a origin, at its charge, is
/// made from, or a null attitude if there's none
static Attitude solution_next(const Inductor *inductor, Attitude origin) {
  MuonImplicitType *implicit_type;
  if ((implicit_type = muon_type_cast(origin.type, implicit_type)) == NULL)
    return type_at(origin, type_cursor(origin)->i++);

  size_t length = vertex_length(implicit_type, origin.charge);
  for (size_t i; (i = type_cursor(origin)->i++) < length;) {
    MuonType *vertex = bound_at(inductor, implicit_type, origin.charge, i);
    if (is_bound_rule(inductor, origin, vertex))
      return (Attitude) {vertex, origin.charge};
  }

  return (Attitude) {};
}

static int type_cmp(const void *a, const void *b) {
  MuonType *ra = *(MuonType *const *) a;
  MuonType *rb = *(MuonType *const *) b;

  if ((uintptr_t) ra < (uintptr_t) rb)
    return -1;
  if ((uintptr_t) ra > (uintptr_t) rb)
    return +1;
  return 0;
}

/// Return whether @a type adds nothing to a bound, at the @a charge, that has
/// @a other in it
[[gnu::nonnull, gnu::pure]] static _Bool is_redundant(
    MuonType *type, MuonType *other, _Bool charge) {
  // assess() can't compare a scheme type
  if (type->tag == MUON_SCHEME_TYPE || other->tag == MUON_SCHEME_TYPE)
    return type == other;
  return charge ? assess(other, type) : assess(type, other);
}

static Vector(MuonType *) simplify(Vector(MuonType *) vector, _Bool charge) {
  if (vector_length(vector) < 2)
    return vector;

  // Deduplicate each origin type
  qsort(vector, vector_length(vector), sizeof(MuonType *), type_cmp);
  size_t j = 0;
  for (size_t i = 1; i < vector_length(vector); i++) {
    if (vector[i] != vector[j])
      vector[++j] = vector[i];
  }
  vector_length(vector) = ++j;

  // Next, expand each join type (if charge = 0) or meet type (if charge = 1)
  // and remove each expanded type that's redundant with a type expanded from a
  // separate origin type. We assume that ∀(α, β) ∈ Join(α, β, ...), as well as
  // ∀(α, β) ∈ Meet(α, β, ...), α isn't coercible to β and vice versa.
  //
  // To do this, we'll maintain three separate partitions of the vector:
  //
  // 1. [0,    origin) - origin types (types that were seeded into the vector)
  // 2. [origin, over) - types expanded from an earlier origin type
  // 3. [next, length) - types expanded from the current origin type
  //
  // Normally, over = next. However, if a type in (2) is redundant with a type
  // in (3), then (2) will shrink, so over and next will diverge.
  //
  // For consistency, i, j, and k will refer to indices into (1), (2), and (3)
  // respectively.

  size_t origin = vector_length(vector);
  for (size_t i = 0; i < origin; i++) {
    size_t next = vector_length(vector);

    // Append the next origin type to the vector. If it's a join or meet type,
    // expand it (recursively).
    MuonType *origin_type = vector[i];
    if ((vector = vector_append(vector, &origin_type)) == NULL)
      return NULL;

    for (size_t k = next; k < vector_length(vector);) {
      size_t argc;
      MuonType *const *argv;

      MuonJoinType *join_type;
      MuonMeetType *meet_type;
      if (!charge && (join_type = muon_type_cast(vector[k], join_type))) {
        argc = join_type->argc;
        argv = join_type->argv;
      } else if (charge && (meet_type = muon_type_cast(vector[k], meet_type))) {
        argc = meet_type->argc;
        argv = meet_type->argv;
      } else {
        k++;
        continue;
      }

      if (argc == 0) {
        vector[k] = vector[--vector_length(vector)];
        continue;
      }

      vector[k] = argv[0];
      if ((vector = vector_extend(vector, &argv[1], argc - 1)) == NULL)
        return NULL;
    }

    size_t over = next;

    // Remove each type in (3) that's redundant with a type in (2)
    for (size_t j = origin; j < over; j++) {
      for (size_t k = next; k < vector_length(vector);) {
        if (!is_redundant(vector[k], vector[j], charge)) {
          k++;
          continue;
        }
        vector[k] = vector[--vector_length(vector)];
      }
    }

    // Remove each type in (2) that's redundant with a type in (3)
    for (size_t k = next; k < vector_length(vector); k++) {
      for (size_t j = origin; j < over;) {
        if (!is_redundant(vector[j], vector[k], charge)) {
          j++;
          continue;
        }
        vector[j] = vector[--over];
      }
    }

    // Eliminate the interval [over, next)
    size_t interval = next - over;
    interval = minimum(interval, vector_length(vector) - next);
    memcpy(
        &vector[over],
        &vector[vector_length(vector) - interval],
        sizeof(MuonType *) * interval);
    vector_length(vector) -= interval;
  }

  // Remove (1)
  size_t length = vector_length(vector) - origin;
  memmove(vector, vector + origin, sizeof(MuonType *) * length);
  vector_length(vector) = length;
  return vector;
}

/// Reduce the implicit type of the @a attitude to its semisolution at the
/// attitude's charge
static MuonType *reduce_implicit_type(Inductor *inductor, Attitude attitude) {
  MuonImplicitType *implicit_type = muon_type_cast(attitude.type, implicit_type);
  assert(implicit_type != NULL);
  MuonEngine *engine = inductor->engine;

  MuonType *result;
  if ((result = type_semisolution(inductor, attitude)) != NULL)
    return result;

  vector_length(inductor->vector) = 0;

  for (size_t i = 0; i < vertex_length(implicit_type, attitude.charge); i++) {
    MuonType *vertex = bound_at(inductor, implicit_type, attitude.charge, i);
    if (!is_bound_rule(inductor, attitude, vertex))
      continue;

    Attitude next = {vertex, attitude.charge};

    // An implicit bound brings its semisolution at the same charge
    MuonType *type = is_implicit_type(next.type)
        ? type_semisolution(inductor, next)
        : type_solution(inductor, next.type);
    assert(type != NULL);

    Vector(MuonType *) vector;
    if ((vector = vector_append(inductor->vector, &type)) == NULL)
      return NULL;
    inductor->vector = vector;
  }

  Vector(MuonType *) vector;
  if ((vector = simplify(inductor->vector, attitude.charge)) == NULL)
    return NULL;
  inductor->vector = vector;

  // A join of each lower bound, or a meet of each upper bound
  size_t length = vector_length(inductor->vector);
  MuonType *const *argv = inductor->vector;
  if (length == 0 && !attitude.charge) {
    result = &as_engine(engine)->bottom_type->as_type;
  } else if (length == 0 && attitude.charge) {
    result = &as_engine(engine)->object_type->as_type;
  } else if (length == 1) {
    result = argv[0];
  } else if (!attitude.charge) {
    MuonJoinType *join_type;
    if ((join_type = muon_join_type(engine, length, argv)) == NULL)
      return NULL;
    result = &join_type->as_type;
  } else {
    MuonMeetType *meet_type;
    if ((meet_type = muon_meet_type(engine, length, argv)) == NULL)
      return NULL;
    result = &meet_type->as_type;
  }

  return assign_semisolution(inductor, attitude, result);
}

/// Reduce a type to its solution.
///
/// Performs an iterative depth-first traversal of the type tree using
/// solution_next / type_continue / type_return.  On return from each type:
///
///   - Implicit types: compute the semisolution for the current charge via
///     reduce_implicit_type.
///
///   - Nonimplicit types: reconstruct the type from the solution of each type
///     in it.
///
/// When returning from an implicit child to a nonimplicit parent, if the
/// implicit child does not yet have a semisolution at the inverted charge,
/// re-enter the child at the inverted charge.  When it does, resolve the
/// child's overall solution immediately.
MuonType *reduce_type(Inductor *inductor, MuonType *type) {
  MuonEngine *engine = inductor->engine;

  MuonType *solution;
  if ((solution = type_solution(inductor, type)) != NULL)
    return solution;

  Attitude cursor = {type, 0};
  do {
    Attitude next;
    if (!attitude_isnull(next = solution_next(inductor, cursor))) {
      if (type_solution(inductor, next.type) != NULL)
        continue;

      // An implicit type that's solved at this charge is needed again only for
      // its overall solution, which a nonimplicit type is made from
      if (is_implicit_type(next.type)
          && type_semisolution(inductor, next) != NULL) {
        if (is_implicit_type(cursor.type))
          continue;
        next = attitude_invert(next);
      }

      struct TypeCursor *next_cursor = type_cursor(next);
      if (!attitude_isnull(attitude_decode(next_cursor->anterior)))
        continue;
      if (next_cursor->i != 0)
        continue;

      cursor = type_continue(cursor, next);
      continue;
    }

    // On return, create the solution of the returned type. If the type is an
    // implicit type, then this is a single charge solution. Otherwise, this is
    // a universal solution.
    MuonType *result;
    switch ON_ABSTRACT_TYPE(cursor.type) {
      case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
        MuonCore *core = core_type->core;

        struct MuonCoreType *object;
        if ((object = core_type_allocate(engine, core)) == NULL)
          return NULL;

        for (size_t i = 0; i < core_argc(core); i++) {
          size_t j = core_at(core, i).i;
          MuonType *argument = type_solution(inductor, core_type->argv[j]);
          assert(argument != NULL);
          object->argv[j] = argument;
        }

        if ((core_type = core_type_activate(object)) == NULL)
          return NULL;
        result = &core_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
        struct MuonJoinType *object;
        if ((object = join_type_allocate(engine, join_type->argc)) == NULL)
          return NULL;

        for (size_t i = 0; i < join_type->argc; i++) {
          MuonType *argument = join_type->argv[i];
          argument = type_solution(inductor, argument);
          assert(argument != NULL);
          object->argv[i] = argument;
        }

        if ((join_type = join_type_activate(object)) == NULL)
          return NULL;
        result = &join_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
        struct MuonMeetType *object;
        if ((object = meet_type_allocate(engine, meet_type->argc)) == NULL)
          return NULL;

        for (size_t i = 0; i < meet_type->argc; i++) {
          MuonType *argument = meet_type->argv[i];
          argument = type_solution(inductor, argument);
          assert(argument != NULL);
          object->argv[i] = argument;
        }

        if ((meet_type = meet_type_activate(object)) == NULL)
          return NULL;
        result = &meet_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
        struct MuonSchemeType *object;
        if ((object = scheme_type_allocate(engine, scheme_type->argc)) == NULL)
          return NULL;

        for (size_t i = 0; i < scheme_type->argc; i++) {
          MuonBinder argument = scheme_type->argv[i];
          argument.join = type_solution(inductor, argument.join);
          argument.meet = type_solution(inductor, argument.meet);
          assert(argument.join != NULL && argument.meet != NULL);
          object->argv[i] = argument;
        }
        object->matter = type_solution(inductor, scheme_type->matter);
        assert(object->matter != NULL);

        if ((scheme_type = scheme_type_activate(object)) == NULL)
          return NULL;
        result = &scheme_type->as_type;
        break;
      }

      // TODO: This forgets that a scheme can be instantiated into the matter
      case IS_CONCRETE_TYPE(MuonInstanceType *instance_type) {
        MuonType *matter = type_solution(inductor, instance_type->matter);
        assert(matter != NULL);
        result = matter;
        break;
      }

      case MUON_IMPLICIT_TYPE: {
        MuonType *semi[2] = {};

        if ((semi[cursor.charge] = reduce_implicit_type(inductor, cursor))
            == NULL)
          return NULL;

        Attitude invert = attitude_invert(cursor);
        if ((semi[invert.charge] = type_semisolution(inductor, invert)) == NULL)
          goto next;

        result = implicit_solution(inductor, semi);
        break;
      }

      // Each is explicit, so it's its own solution and is never walked
      case MUON_BOUND_TYPE:
      case MUON_SKOLEM_TYPE:
        unreachable();
    }

    if (assign_solution(inductor, cursor.type, result) == NULL)
      return NULL;

  next:
    cursor = type_return(next = cursor);

    // If we've returned from an implicit type to a nonimplicit type, then check
    // whether the implicit needs its inverted attitude solution. If so,
    // re-enter at the inverted charge. If both attitude solutions already
    // exist, resolve the implicit now.
    if (cursor.type != NULL && is_implicit_type(cursor.type))
      continue;

    if (!is_implicit_type(next.type))
      continue;

    next = attitude_invert(next);
    if (type_semisolution(inductor, next) != NULL)
      continue;

    cursor = type_continue(cursor, next);
  } while (!attitude_isnull(cursor));

  return type_solution(inductor, type);
}

MuonType *reduce_node(Inductor *inductor, MuonNode *root) {
  // Make room to solve each type there is
  size_t length = as_engine(inductor->engine)->type_number;
  if (inductor->type_length < length) {
    size_t size;
    if (rare(__builtin_mul_overflow(length, sizeof(MuonType *[2]), &size)))
      return errno = ENOMEM, NULL;

    MuonType **solution;
    if ((solution = realloc(inductor->solution, size / 2)) == NULL)
      return NULL;
    inductor->solution = solution;

    MuonType **semisolution;
    if ((semisolution = realloc(inductor->semisolution, size)) == NULL)
      return NULL;
    inductor->semisolution = semisolution;

    for (size_t i = inductor->type_length; i < length; i++)
      solution[i] = NULL;
    for (size_t i = inductor->type_length * 2; i < length * 2; i++)
      semisolution[i] = NULL;
    inductor->type_length = length;
  }

  if (inductor->vector == NULL) {
    if ((inductor->vector = vector_allocate(MuonType *, 16)) == NULL)
      return NULL;
  }

  MuonNode *node = root;
  do {
    MuonNode *next;
    while ((next = node_at(node, node_cursor(node)->i++)) != NULL)
      node = node_continue(node, next);

    MuonType *source_type = node_source_type(inductor, node);
    if (reduce_type(inductor, source_type) == NULL)
      goto except;

    MuonType *target_type = node_target_type(inductor, node);
    if (target_type == NULL)
      continue;
    if (reduce_type(inductor, target_type) == NULL)
      goto except;
  } while ((node = node_return(node)) != NULL);

  return type_solution(inductor, node_source_type(inductor, root));

except:
  while ((node = node_return(node)) != NULL) {}
  return NULL;
}
