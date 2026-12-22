#ifndef MUON_ENGINE_STATOR_I
#define MUON_ENGINE_STATOR_I

#include "common.h"

#include <stddef.h>

/// Return the next stator in the @a engine with the @a hash code
[[gnu::nonnull]] static inline const void *stator_search(
    const MuonEngine *engine, Hash hash, size_t *offset) {
  HashVector(StatorItem) vector = as_engine(engine)->stator;

  const StatorItem *next;
  for (; (next = hash_at(vector, hash, *offset)); (*offset)++) {
    if (next->hash == hash)
      return next->object;
  }
  return NULL;
}

/// Insert the @a stator into the @a engine at the @a offset
[[gnu::nonnull]] static inline const void *stator_insert(
    MuonEngine *opaque, const void *stator, Hash hash, size_t offset) {
  Engine *engine = as_engine(opaque);
  HashVector(StatorItem) vector = engine->stator;

  StatorItem item = {hash, stator};
  if ((vector = hash_insert(vector, &item, offset)) == NULL)
    return NULL;
  return engine->stator = vector, stator;
}

#endif /* MUON_ENGINE_STATOR_I */
