#include "scheme.h"

#include "common.h"

#include <assert.h>
#include <stddef.h>

/// The result of opening @a type, where a type that points at the scheme being
/// opened has rise @a rise
static MuonType *open_result(MuonType *type, size_t rise) {
  if (type->rise == rise)
    return type_series((Attitude) {type, 0})->result;
  return type;
}

MuonType *scheme_open(
    Inductor *inductor, MuonSchemeType *scheme, MuonType *const argv[]) {
  MuonEngine *engine = inductor->engine;

  assert(scheme->as_type.rise == 0);

  // Each type opened so far, linked through its series, with its result. As
  // opening a type doesn't depend on its charge, each is walked at charge 0.
  Attitude series = {};

  // A type is opened only if it points at the scheme being opened, which is
  // just when its rise is one more than the binders around it, so whether to
  // open it, and its result, doesn't depend on where it's found
  Attitude attitude = {&scheme->as_type, 0};
  attitude = type_continue((Attitude) {}, attitude);
  do {
    // The rise of a type in this one that points at the scheme being opened. A
    // scheme type is one more binder out from what's inside it.
    MuonSchemeType *scheme_type = muon_type_cast(attitude.type, scheme_type);
    size_t rise = attitude.type->rise + (scheme_type != NULL);

    // Continue into the next type in this one that's still to be opened. A
    // binder of a scheme type has a meet and a join, so both are opened.
    size_t i = type_cursor(attitude)->i;
    Attitude next = {type_at(attitude, i).type, 0};
    if (!attitude_isnull(next)) {
      Attitude other = {};
      if (scheme_type != NULL && i < scheme_type->argc)
        other = (Attitude) {scheme_type->argv[i].join, 0};

      assert(next.type->rise <= rise);

      if (next.type->rise == rise && type_series(next)->result == NULL)
        attitude = type_continue(attitude, next);
      else if (
          !attitude_isnull(other) && other.type->rise == rise
          && type_series(other)->result == NULL)
        attitude = type_continue(attitude, other);
      else
        type_cursor(attitude)->i++;
      continue;
    }

    // Each type in this one is opened, so rebuild it with each result
    MuonType *result = NULL;
    switch ON_ABSTRACT_TYPE(attitude.type) {
      case IS_CONCRETE_TYPE(MuonBoundType *bound_type)
        assert(argv[bound_type->index]->rise == 0);
        result = argv[bound_type->index];
        break;

      case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
        MuonCore *core = core_type->core;
        MuonType *result_argv[core_argc(core) + 1];
        for (size_t i = 0; i < core_argc(core); i++) {
          MuonCoreMember member = core_at(core, i);
          result_argv[member.i] = open_result(core_type->argv[member.i], rise);
        }

        MuonCoreType *core_result;
        if ((core_result = muon_core_type(engine, core, result_argv)) == NULL)
          goto except;
        result = &core_result->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
        MuonType *result_argv[join_type->argc + 1];
        for (size_t i = 0; i < join_type->argc; i++) {
          result_argv[i] = open_result(join_type->argv[i], rise);
        }

        MuonJoinType *join_result;
        if ((join_result = muon_join_type(engine, join_type->argc, result_argv))
            == NULL)
          goto except;
        result = &join_result->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
        MuonType *result_argv[meet_type->argc + 1];
        for (size_t i = 0; i < meet_type->argc; i++) {
          result_argv[i] = open_result(meet_type->argv[i], rise);
        }

        MuonMeetType *meet_result;
        if ((meet_result = muon_meet_type(engine, meet_type->argc, result_argv))
            == NULL)
          goto except;
        result = &meet_result->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
        MuonType *result_matter = open_result(scheme_type->matter, rise);

        // The scheme being opened isn't rebuilt: its result is its matter. It's
        // put in the series last, so the series starts at it.
        if (scheme_type == scheme) {
          result = result_matter;
          break;
        }

        MuonBinder result_argv[scheme_type->argc + 1];
        for (size_t i = 0; i < scheme_type->argc; i++) {
          MuonBinder binder = scheme_type->argv[i];

          binder.meet = open_result(binder.meet, rise);
          binder.join = open_result(binder.join, rise);

          result_argv[i] = binder;
        }

        MuonSchemeType *scheme_result;
        if ((scheme_result = muon_scheme_type(
                 engine, result_matter, scheme_type->argc, result_argv))
            == NULL)
          goto except;
        result = &scheme_result->as_type;
        break;
      }

      // Each of these is closed, so it's never opened
      case MUON_IMPLICIT_TYPE:
      case MUON_INSTANCE_TYPE:
      case MUON_SKOLEM_TYPE:
        __builtin_unreachable();
    }

    // Its cursor is done with, so put the attitude in the series
    Attitude returned_from = attitude;
    attitude = type_return(attitude);

    *type_series(returned_from) = (struct TypeSeries) {
      .next = attitude_encode(series), .result = result
    };
    series = returned_from;
  } while (!attitude_isnull(attitude));

  return type_series((Attitude) {&scheme->as_type, 0})->result;

except:
  while (!attitude_isnull(attitude = type_return(attitude)))
    ;

  // Clear the series of each attitude opened
  while (!attitude_isnull(series)) {
    struct TypeSeries *entry = type_series(series);
    series = attitude_decode(entry->next);
    *entry = (struct TypeSeries) {};
  }
  return NULL;
}

void scheme_close(MuonSchemeType *scheme) {
  // The series starts at the scheme, as it's put in last
  Attitude series = {&scheme->as_type, 0};
  assert(type_series(series)->result != NULL);

  while (!attitude_isnull(series)) {
    struct TypeSeries *entry = type_series(series);
    series = attitude_decode(entry->next);
    *entry = (struct TypeSeries) {};
  }
}
