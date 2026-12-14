#include "scheme.h"

#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>

MuonType *open_result(MuonType *type, size_t rise) {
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

  // The entrance's argv holds each skolem type in turn as its allocation, as a
  // type to open the scheme with, and once it's activated. Each is a view of
  // the same argv in this union, so no pointer is cast. In terms of ISO/IEC
  // 9899:2018 (C17):
  //
  // - A structure with a flexible array member may be a member of a union
  //   (6.7.2.1p3).
  // - Reading a member of a union other than the one last stored reinterprets
  //   the stored value's object representation as the member's type (6.5.2.3p3
  //   and its footnote).
  // - Each pointer to a structure type has the same representation, which is
  //   meant to make them interchangeable as members of a union (6.2.5p28 and
  //   its footnote). A pointer to a skolem type also points to its initial
  //   member, its type (6.7.2.1p15).
  typedef union {
    SchemeEntrance entrance;

    struct {
      char _1[offsetof(SchemeEntrance, argv)];
      struct MuonSkolemType *skolem_argv[];
    };

    struct {
      char _2[offsetof(SchemeEntrance, argv)];
      MuonType *argv[];
    };
  } View;

  size_t size;
  if (rare((size = struct_size(View, entrance.argv, scheme->argc)) == 0))
    return errno = ENOMEM, NULL;

  View *view;
  if ((view = engine_allocate(engine, size)) == NULL)
    return NULL;

  for (size_t i = 0; i < scheme->argc; i++) {
    MuonName *name = scheme->argv[i].name;

    struct MuonSkolemType *argument;
    if ((argument = skolem_type_allocate(engine, name, rank)) == NULL)
      return NULL;
    view->skolem_argv[i] = argument;
  }

  if ((*matter = scheme_open(inductor, scheme, view->argv)) == NULL)
    return NULL;

  for (size_t i = 0; i < scheme->argc; i++) {
    struct MuonSkolemType *allocation = view->skolem_argv[i];

    MuonBinder binder = scheme->argv[i];
    allocation->join = open_result(binder.join, 1);
    allocation->meet = open_result(binder.meet, 1);
    if ((view->entrance.argv[i] = skolem_type_activate(allocation)) == NULL)
      return scheme_close(scheme), NULL;
  }

  scheme_close(scheme);
  return &view->entrance;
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
