#include "scheme.h"

#include "common.h"
#include "induce.h"

#include <assert.h>
#include <stddef.h>

// NOLINTNEXTLINE(misc-no-recursion)
MuonType *scheme_open(
    Inductor *inductor, MuonType *type, size_t n, MuonType *const argv[]) {
  MuonEngine *engine = inductor->engine;

  // The scheme being opened is closed, so nothing in it points past it
  assert(type->loose <= n + 1);

  // Nothing in the type points at the scheme being opened
  if (type->loose <= n)
    return type;

  switch ON_ABSTRACT_TYPE(type) {
    case IS_CONCRETE_TYPE(MuonBoundType *bound_type)
      assert(bound_type->as_type.loose == n + 1);
      assert(argv[bound_type->index]->loose == 0);
      return argv[bound_type->index];

    case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
      size_t argc = core_argc(core_type->core);
      MuonType *result_argv[argc + 1];
      for (size_t i = 0; i < argc; i++) {
        MuonType *argument = core_type->argv[i];
        if ((result_argv[i] = scheme_open(inductor, argument, n, argv)) == NULL)
          return NULL;
      }

      MuonCoreType *result;
      if ((result = muon_core_type(engine, core_type->core, result_argv))
          == NULL)
        return NULL;
      return &result->as_type;
    }

    case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
      MuonType *result_argv[join_type->argc + 1];
      for (size_t i = 0; i < join_type->argc; i++) {
        MuonType *argument = join_type->argv[i];
        if ((result_argv[i] = scheme_open(inductor, argument, n, argv)) == NULL)
          return NULL;
      }

      MuonJoinType *result;
      if ((result = muon_join_type(engine, join_type->argc, result_argv))
          == NULL)
        return NULL;
      return &result->as_type;
    }

    case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
      MuonType *result_argv[meet_type->argc + 1];
      for (size_t i = 0; i < meet_type->argc; i++) {
        MuonType *argument = meet_type->argv[i];
        if ((result_argv[i] = scheme_open(inductor, argument, n, argv)) == NULL)
          return NULL;
      }

      MuonMeetType *result;
      if ((result = muon_meet_type(engine, meet_type->argc, result_argv))
          == NULL)
        return NULL;
      return &result->as_type;
    }

    case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
      // A nested scheme is one more binder out from what's inside it
      MuonBinder result_argv[scheme_type->argc + 1];
      for (size_t i = 0; i < scheme_type->argc; i++) {
        MuonBinder binder = scheme_type->argv[i];
        if ((binder.join = scheme_open(inductor, binder.join, n + 1, argv))
            == NULL)
          return NULL;
        if ((binder.meet = scheme_open(inductor, binder.meet, n + 1, argv))
            == NULL)
          return NULL;
        result_argv[i] = binder;
      }

      MuonType *matter = scheme_type->matter;
      if ((matter = scheme_open(inductor, matter, n + 1, argv)) == NULL)
        return NULL;

      MuonSchemeType *result;
      if ((result = muon_scheme_type(
               engine, matter, scheme_type->argc, result_argv))
          == NULL)
        return NULL;
      return &result->as_type;
    }

    // Each of these is closed, so it was returned above
    case MUON_IMPLICIT_TYPE:
    case MUON_INSTANCE_TYPE:
    case MUON_SKOLEM_TYPE:
      __builtin_unreachable();
  }
}

MuonType *scheme_instance(
    Inductor *inductor, MuonSchemeType *scheme, size_t site) {
  MuonEngine *engine = inductor->engine;

  assert(scheme->as_type.loose == 0);

  // Each variable becomes a fresh implicit type α at the site
  MuonType *argv[scheme->argc + 1];
  for (size_t i = 0; i < scheme->argc; i++) {
    MuonImplicitType *argument;
    if ((argument = muon_implicit_type(engine, site)) == NULL)
      return NULL;
    argv[i] = &argument->as_type;
  }

  // ∀(L <: a <: U), restrain L <: α <: U where α is the instance of a
  for (size_t i = 0; i < scheme->argc; i++) {
    MuonBinder binder = scheme->argv[i];

    if (!is_bottom_type(binder.join)) {
      MuonType *join;
      if ((join = scheme_open(inductor, binder.join, 0, argv)) == NULL)
        return NULL;
      if (coerce(inductor, join, argv[i]) == -1)
        return NULL;
    }

    if (!is_object_type(binder.meet)) {
      MuonType *meet;
      if ((meet = scheme_open(inductor, binder.meet, 0, argv)) == NULL)
        return NULL;
      if (coerce(inductor, argv[i], meet) == -1)
        return NULL;
    }
  }

  return scheme_open(inductor, scheme->matter, 0, argv);
}
