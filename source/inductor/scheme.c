#include "scheme.h"

#include "common.h"

#include <assert.h>
#include <stddef.h>

MuonType *scheme_open(
    Inductor *inductor, MuonSchemeType *scheme, MuonType *const argv[]) {
  MuonEngine *engine = inductor->engine;

  assert(scheme->as_type.rise == 0);

  // Each attitude opened so far, linked through its series, with its result
  Attitude series = {};

  // A type is opened only if it points at the scheme being opened, which is
  // just when its rise is one more than the binders around it, so whether to
  // open it, and its result, doesn't depend on where it's found
  Attitude cursor = {&scheme->as_type, 0};
  cursor = type_continue((Attitude) {}, cursor);
  do {
    struct TypeCursor *position = type_cursor(cursor);

    // The rise of a type in this one that points at the scheme being opened. A
    // scheme type is one more binder out from what's inside it.
    MuonSchemeType *scheme_type = muon_type_cast(cursor.type, scheme_type);
    size_t rise = cursor.type->rise + (scheme_type != NULL);

    // Continue into the next type in this one that's still to be opened. A
    // binder of a scheme type has a bound at each charge, so both are opened.
    Attitude next = type_at(cursor, position->i);
    if (!attitude_isnull(next)) {
      Attitude other = {};
      if (scheme_type != NULL && position->i < scheme_type->argc)
        other = type_at(attitude_invert(cursor), position->i);

      assert(next.type->rise <= rise);
      if (next.type->rise == rise && type_series(next)->result == NULL)
        cursor = type_continue(cursor, next);
      else if (!attitude_isnull(other) && other.type->rise == rise
               && type_series(other)->result == NULL)
        cursor = type_continue(cursor, other);
      else
        position->i++;
      continue;
    }

    // Each type in this one is opened, so rebuild it with each result
    MuonType *result = NULL;
    switch ON_ABSTRACT_TYPE(cursor.type) {
      case IS_CONCRETE_TYPE(MuonBoundType *bound_type)
        assert(argv[bound_type->index]->rise == 0);
        result = argv[bound_type->index];
        break;

      case IS_CONCRETE_TYPE(MuonCoreType *core_type) {
        MuonCore *core = core_type->core;
        MuonType *result_argv[core_argc(core) + 1];
        for (size_t i = 0; i < core_argc(core); i++) {
          MuonCoreMember member = core_at(core, i);
          Attitude argument = {
            core_type->argv[member.i], cursor.charge ^ member.variance
          };
          if (argument.type->rise == rise)
            argument.type = type_series(argument)->result;
          result_argv[member.i] = argument.type;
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
          Attitude argument = {join_type->argv[i], cursor.charge};
          if (argument.type->rise == rise)
            argument.type = type_series(argument)->result;
          result_argv[i] = argument.type;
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
          Attitude argument = {meet_type->argv[i], cursor.charge};
          if (argument.type->rise == rise)
            argument.type = type_series(argument)->result;
          result_argv[i] = argument.type;
        }

        MuonMeetType *meet_result;
        if ((meet_result = muon_meet_type(engine, meet_type->argc, result_argv))
            == NULL)
          goto except;
        result = &meet_result->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonSchemeType *scheme_type) {
        Attitude result_matter = {scheme_type->matter, cursor.charge};
        if (result_matter.type->rise == rise)
          result_matter.type = type_series(result_matter)->result;

        // The scheme being opened isn't rebuilt: its result is its matter. It's
        // put in the series last, so the series starts at it.
        if (scheme_type == scheme) {
          result = result_matter.type;
          break;
        }

        MuonBinder result_argv[scheme_type->argc + 1];
        for (size_t i = 0; i < scheme_type->argc; i++) {
          MuonBinder binder = scheme_type->argv[i];

          // As with a skolem type, the meet is at charge 0 and the join at 1
          Attitude meet = {binder.meet, 0};
          if (meet.type->rise == rise)
            meet.type = type_series(meet)->result;
          binder.meet = meet.type;

          Attitude join = {binder.join, 1};
          if (join.type->rise == rise)
            join.type = type_series(join)->result;
          binder.join = join.type;

          result_argv[i] = binder;
        }

        MuonSchemeType *scheme_result;
        if ((scheme_result = muon_scheme_type(
                 engine, result_matter.type, scheme_type->argc, result_argv))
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
    Attitude attitude = cursor;
    cursor = type_return(cursor);
    struct TypeSeries *entry = type_series(attitude);
    entry->next = attitude_encode(series);
    entry->result = result;
    series = attitude;
  } while (!attitude_isnull(cursor));

  return type_series((Attitude) {&scheme->as_type, 0})->result;

except:
  while (!attitude_isnull(cursor = type_return(cursor)));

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
