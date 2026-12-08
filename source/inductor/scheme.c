#include "scheme.h"

#include "common.h"
#include "induce.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>

// TODO: this is indexed by type id, so its size is the number of types in the
// engine. Since all polymorphism is written, the types an instantiation copies
// are fixed when the scheme is built: each variable, and each type in the
// matter (or a bound) that contains a variable, including each nested scheme
// and its variables. Precompute this list in each scheme, in post-order, with
// each entry referring to its copied children by position in the list. An
// instantiation then allocates exactly that many entries (possibly packed into
// a MuonInstance) and fills them in order. Don't store the position in the
// type itself: a type such as a → b in ∀a. …
// (∀b. a → b) … belongs to the list of both schemes, since the inner scheme can
// be instantiated directly in the outer scheme's body, where a is rigid.

/// The substitution made by one instantiation, indexed by type id
typedef struct {
  MuonSchemeType *source; ///< The scheme being instantiated
  MuonSchemeType *target; ///< The scope of the instantiation site
  size_t length;
  MuonType *image[] MUON_HINT(counted_by(length));
} Substitution;

// NOLINTNEXTLINE(misc-no-recursion)
static MuonType *substitute(
    Inductor *inductor, Substitution *substitution, MuonType *type);

/// Substitute into each of the @a argc types in @a argv, storing each result
/// in @a result, and return whether any of them changed (or -1 on error)
// NOLINTNEXTLINE(misc-no-recursion)
static int substitute_argv(
    Inductor *inductor,
    Substitution *substitution,
    size_t argc,
    MuonType *const argv[/* argc */],
    MuonType *result[/* argc */]) {
  int change = 0;
  for (size_t i = 0; i < argc; i++) {
    if ((result[i] = substitute(inductor, substitution, argv[i])) == NULL)
      return -1;
    change |= result[i] != argv[i];
  }
  return change;
}

/// Return the image of the @a scheme in the @a substitution, or NULL if the
/// @a scheme isn't under the scheme being instantiated
static MuonSchemeType *scheme_image(
    Substitution *substitution, MuonSchemeType *scheme) {
  if (scheme == NULL || scheme->as_type.id >= substitution->length)
    return NULL;

  MuonType *image;
  if ((image = substitution->image[scheme->as_type.id]) == NULL)
    return NULL;

  // The image of a nested scheme is its allocation, recorded before its matter
  // is substituted, so that a scheme nested in it can find its new parent
  MuonSchemeType *scheme_type = muon_type_cast(image, scheme_type);
  assert(scheme_type != NULL);
  return scheme_type;
}

/// Return the @a type with the @a substitution applied. A type that contains a
/// substituted variable is rebuilt, and so is each scheme nested under the
/// scheme being instantiated; anything else, including each implicit type, is
/// shared.
// NOLINTNEXTLINE(misc-no-recursion)
static MuonType *substitute(
    Inductor *inductor, Substitution *substitution, MuonType *type) {
  MuonEngine *engine = inductor->engine;

  // A type created during this substitution contains no substituted variable
  if (type->id >= substitution->length)
    return type;

  MuonType *result;
  if ((result = substitution->image[type->id]) != NULL)
    return result;

  switch ON_ABSTRACT_TYPE(type) {
    case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
      size_t argc = core_argc(core_type->core);
      MuonType *argv[argc + 1];
      int change;
      if ((change = substitute_argv(
               inductor, substitution, argc, core_type->argv, argv))
          < 0)
        return NULL;
      if (!change) {
        result = type;
        break;
      }

      MuonCoreType *core_result;
      if ((core_result = muon_core_type(engine, core_type->core, argv)) == NULL)
        return NULL;
      result = &core_result->as_type;
      break;
    }

    case MUON_IMPLICIT_TYPE:
    case MUON_VARIABLE_TYPE:
      // A variable being instantiated is already in the substitution
      result = type;
      break;

    case MUON_INSTANCE_TYPE:
      // An instantiation site is never a child of another type
      __builtin_unreachable();

    case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
      MuonType *argv[join_type->argc + 1];
      int change;
      if ((change = substitute_argv(
               inductor, substitution, join_type->argc, join_type->argv, argv))
          < 0)
        return NULL;
      if (!change) {
        result = type;
        break;
      }

      MuonJoinType *join_result;
      if ((join_result = muon_join_type(engine, join_type->argc, argv)) == NULL)
        return NULL;
      result = &join_result->as_type;
      break;
    }

    case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
      MuonType *argv[meet_type->argc + 1];
      int change;
      if ((change = substitute_argv(
               inductor, substitution, meet_type->argc, meet_type->argv, argv))
          < 0)
        return NULL;
      if (!change) {
        result = type;
        break;
      }

      MuonMeetType *meet_result;
      if ((meet_result = muon_meet_type(engine, meet_type->argc, argv)) == NULL)
        return NULL;
      result = &meet_result->as_type;
      break;
    }

    case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
      // A scheme nested under the scheme being instantiated moves under the
      // instantiation site: its parent becomes the image of its parent, and it
      // gets fresh variables, since each type containing one of its variables
      // has the old parent on its scope chain. This is so even if the nested
      // scheme mentions no substituted variable.
      MuonSchemeType *parent = scheme_type->as_type.scheme;
      if (parent == substitution->source)
        parent = substitution->target;
      else if ((parent = scheme_image(substitution, parent)) == NULL) {
        result = type;
        break;
      }

      struct MuonSchemeType *allocation;
      if ((allocation = scheme_type_allocate(engine, parent, scheme_type->argc))
          == NULL)
        return NULL;
      substitution->image[type->id] = &allocation->as_type;

      for (size_t i = 0; i < scheme_type->argc; i++) {
        MuonVariableType *variable = scheme_type->argv[i];

        // TODO: a bound is substituted before the variable it bounds exists,
        // so a bound can't yet mention a variable of its own scheme
        MuonType *join, *meet;
        if ((join = substitute(inductor, substitution, variable->join)) == NULL)
          return NULL;
        if ((meet = substitute(inductor, substitution, variable->meet)) == NULL)
          return NULL;

        MuonVariableType *argument;
        if ((argument = muon_variable_type(
                 engine, allocation, variable->name, join, meet))
            == NULL)
          return NULL;
        allocation->argv[i] = argument;
        substitution->image[variable->as_type.id] = &argument->as_type;
      }

      if ((allocation->matter =
               substitute(inductor, substitution, scheme_type->matter))
          == NULL)
        return NULL;

      MuonSchemeType *scheme_result;
      if ((scheme_result = scheme_type_activate(allocation)) == NULL)
        return NULL;
      result = &scheme_result->as_type;
      break;
    }
  }

  return substitution->image[type->id] = result;
}

MuonType *scheme_instance(
    Inductor *inductor, MuonSchemeType *scheme, MuonSchemeType *scope) {
  MuonEngine *engine = inductor->engine;

  size_t length = as_engine(engine)->type_number;
  size_t size = length;
  if (struct_size_overflow(Substitution, image, &size))
    return errno = ENOMEM, NULL;

  Substitution *substitution;
  if ((substitution = malloc(size)) == NULL)
    return NULL;
  substitution->source = scheme;
  substitution->target = scope;
  substitution->length = length;
  for (size_t i = 0; i < length; i++)
    substitution->image[i] = NULL;

  for (size_t i = 0; i < scheme->argc; i++) {
    MuonImplicitType *argument;
    if ((argument = muon_implicit_type(engine, scope)) == NULL)
      goto except;
    substitution->image[scheme->argv[i]->as_type.id] = &argument->as_type;
  }

  // ∀(L <: a <: U), restrain L <: α <: U where α is the instance of a
  for (size_t i = 0; i < scheme->argc; i++) {
    MuonVariableType *variable = scheme->argv[i];
    MuonType *argument = substitution->image[variable->as_type.id];

    if (!is_bottom_type(variable->join)) {
      MuonType *join;
      if ((join = substitute(inductor, substitution, variable->join)) == NULL)
        goto except;
      if (type_restrain(inductor, join, argument, NULL) == NULL)
        goto except;
    }

    if (!is_object_type(variable->meet)) {
      MuonType *meet;
      if ((meet = substitute(inductor, substitution, variable->meet)) == NULL)
        goto except;
      if (type_restrain(inductor, argument, meet, NULL) == NULL)
        goto except;
    }
  }

  MuonType *result;
  if ((result = substitute(inductor, substitution, scheme->matter)) == NULL)
    goto except;
  return free(substitution), result;

except:
  free(substitution);
  return NULL;
}
