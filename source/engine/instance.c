#include "instance.h"

#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>

MuonInstance *muon_instance(
    MuonEngine *engine,
    MuonSchemeType *scheme,
    MuonType *result,
    MuonType *const argv[]) {
  struct MuonInstance *instance;
  if ((instance = instance_allocate(engine, scheme)) == NULL)
    return NULL;
  instance->result = result;
  for (size_t i = 0; i < scheme->argc; i++)
    instance->argv[i] = argv[i];
  return instance_activate(engine, instance);
}

struct MuonInstance *instance_allocate(
    MuonEngine *engine, MuonSchemeType *scheme) {
  assert(scheme->as_type.engine == engine);

  size_t size = scheme->argc;
  if (struct_size_overflow(MuonInstance, argv, &size))
    return errno = ENOMEM, NULL;

  struct MuonInstance *result;
  if ((result = engine_allocate(engine, size)) == NULL)
    return NULL;
  *result = (MuonInstance) {.scheme = scheme};
  return result;
}

MuonInstance *instance_activate(
    MuonEngine *engine, struct MuonInstance *instance) {
  instance->engine = engine;
  return instance;
}
