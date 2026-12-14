#include "scheme.h"

#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>

/// The result of opening @a type in scheme_open(), where a type that points at
/// the scheme being opened has rise @a rise
[[gnu::nonnull]] static MuonType *open_result(MuonType *type, size_t rise) {
  if (type->rise == rise)
    return type_series((Attitude) {type, 0})->result;
  return type;
}

MuonType *scheme_open(
    Inductor *inductor, MuonSchemeType *scheme, MuonType *const argv[]) {
  MuonEngine *engine = inductor->engine;

  assert(scheme->as_type.rise == 0);

  Attitude attitude = {};
  attitude = type_continue(attitude, (Attitude) {&scheme->as_type, 0});

  // Each type opened so far, linked through its series, with its result. As
  // opening a type doesn't depend on its charge, each is walked at charge 0.
  Attitude series = {};

  // The rise of a type in this one that points at the scheme being opened: the
  // number of scheme types entered so far
  size_t rise = 1;
  do {
    Attitude next = type_at(attitude, type_cursor(attitude)->i++);
    next.charge = 0;

    if (!attitude_isnull(next)) {
      assert(next.type->rise <= rise);
      if (open_result(next.type, rise) != NULL)
        continue;

      attitude = type_continue(attitude, next);
      rise += next.type->tag == MUON_SCHEME_TYPE;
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

        struct MuonCoreType *object;
        if ((object = core_type_allocate(engine, core)) == NULL)
          goto except;

        for (size_t i = 0; i < core_argc(core); i++) {
          size_t j = core_at(core, i).i;
          object->argv[j] = open_result(core_type->argv[j], rise);
        }

        if ((core_type = core_type_activate(object)) == NULL)
          goto except;
        result = &core_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonJoinType *join_type) {
        struct MuonJoinType *object;
        if ((object = join_type_allocate(engine, join_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < join_type->argc; i++)
          object->argv[i] = open_result(join_type->argv[i], rise);

        if ((join_type = join_type_activate(object)) == NULL)
          goto except;
        result = &join_type->as_type;
        break;
      }

      case IS_CONCRETE_TYPE(MuonMeetType *meet_type) {
        struct MuonMeetType *object;
        if ((object = meet_type_allocate(engine, meet_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < meet_type->argc; i++)
          object->argv[i] = open_result(meet_type->argv[i], rise);

        if ((meet_type = meet_type_activate(object)) == NULL)
          goto except;
        result = &meet_type->as_type;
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

        struct MuonSchemeType *object;
        if ((object = scheme_type_allocate(engine, scheme_type->argc)) == NULL)
          goto except;

        for (size_t i = 0; i < scheme_type->argc; i++) {
          MuonBinder binder = scheme_type->argv[i];
          binder.meet = open_result(binder.meet, rise);
          binder.join = open_result(binder.join, rise);
          object->argv[i] = binder;
        }
        object->matter = result_matter;

        rise--;

        if ((scheme_type = scheme_type_activate(object)) == NULL)
          goto except;
        result = &scheme_type->as_type;
        break;
      }

      // Each of these is closed, so it's never opened
      case MUON_IMPLICIT_TYPE:
      case MUON_INSTANCE_TYPE:
      case MUON_SKOLEM_TYPE:
        unreachable();
    }

    attitude = type_return(next = attitude);
    *type_series(next) = (struct TypeSeries) {
      .next = attitude_encode(series), .result = result
    };
    series = next;
  } while (!attitude_isnull(attitude));

  return type_series((Attitude) {&scheme->as_type, 0})->result;

except:
  while (!attitude_isnull(attitude = type_return(attitude)))
    ;

  // Clear the series of each attitude opened
  while (!attitude_isnull(series)) {
    struct TypeSeries *next = type_series(series);
    series = attitude_decode(next->next);
    *next = (struct TypeSeries) {};
  }
  return NULL;
}

SchemeEntrance *scheme_enter(
    Inductor *inductor,
    MuonSchemeType *scheme,
    size_t rank,
    MuonType **matter) {
  MuonEngine *engine = inductor->engine;

  size_t size;
  if (rare(size = struct_size(SchemeEntrance, argv, scheme->argc)) == 0)
    return errno = ENOMEM, NULL;

  SchemeEntrance *entrance;
  if ((entrance = engine_allocate(engine, size)) == NULL)
    return NULL;

  // The entrance's argv holds each skolem type twice over. First it's written
  // as a MuonType * to open the scheme with, then again as a MuonSkolemType *
  // once it's activated. In terms of ISO/IEC 9899:2018 (C17):
  //
  // - The entrance is allocated, so it has no declared type, and each store to
  //   an element gives it the effective type of the lvalue stored through, for
  //   each access up to the next store (6.5p6). So each element is read only
  //   as the type it was last stored as (6.5p7).
  // - Each pointer to a structure type has the same representation and
  //   alignment (6.2.5p28), so the argv can be converted to a MuonType **
  //   (6.3.2.3p7).
  // - A pointer to a skolem type, converted, points to its initial member, and
  //   vice versa (6.7.2.1p15), so each element read as a MuonType * converts
  //   back to its skolem type. Its const can be cast away, as the skolem type
  //   isn't defined const (6.7.3p6).
  MuonType **argv = (MuonType **) entrance->argv;

  // Allocate a skolem type ρ for each variable first, so a bound can mention
  // any of them
  for (size_t i = 0; i < scheme->argc; i++) {
    MuonName *name = scheme->argv[i].name;

    struct MuonSkolemType *allocation;
    if ((allocation = skolem_type_allocate(engine, name, rank)) == NULL)
      return NULL;
    argv[i] = &allocation->as_type;
  }

  if ((*matter = scheme_open(inductor, scheme, argv)) == NULL)
    return NULL;

  for (size_t i = 0; i < scheme->argc; i++) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-qual"
    struct MuonSkolemType *allocation = (struct MuonSkolemType *) argv[i];
#pragma GCC diagnostic pop

    MuonBinder binder = scheme->argv[i];
    allocation->join = open_result(binder.join, 1);
    allocation->meet = open_result(binder.meet, 1);
    if ((entrance->argv[i] = skolem_type_activate(allocation)) == NULL)
      return scheme_close(scheme), NULL;
  }

  scheme_close(scheme);
  return entrance;
}

void scheme_close(MuonSchemeType *scheme) {
  // The series starts at the scheme, as it's put in last
  Attitude series = {&scheme->as_type, 0};
  assert(type_series(series)->result != NULL);

  while (!attitude_isnull(series)) {
    struct TypeSeries *next = type_series(series);
    series = attitude_decode(next->next);
    *next = (struct TypeSeries) {};
  }
}
