#ifndef MUON_ENGINE_INSTANCE_I
#define MUON_ENGINE_INSTANCE_I

#include <muon/engine/instance.h>

#include "common.h"

#include <stddef.h>

[[gnu::nonnull]] struct MuonInstance *instance_allocate(
    MuonEngine *engine, MuonSchemeType *scheme);

[[gnu::nonnull]] MuonInstance *instance_activate(
    MuonEngine *engine, struct MuonInstance *instance);

#endif /* MUON_ENGINE_INSTANCE_I */
