#ifndef MUON_ENGINE_INSTANCE_H
#define MUON_ENGINE_INSTANCE_H

#include "common.h"
#include "type.h"

#include <stddef.h>

typedef const struct MuonInstance {
  const MuonEngine *engine;
  MuonSchemeType *scheme;

  /// The scheme's matter, with each of its variables replaced from argv
  MuonType *result;

  MuonType *argv[];
} MuonInstance;

MuonInstance *muon_instance(
    MuonEngine *engine,
    MuonSchemeType *scheme,
    MuonType *result,
    MuonType *const argv[])
  MUON_HINT_SUFFIX(nonnull(1, 2, 3));

#endif /* MUON_ENGINE_INSTANCE_H */
