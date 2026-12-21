#ifndef MU_DETECTOR_DETECT_I
#define MU_DETECTOR_DETECT_I

#include "../common.h"
#include "../engine.h"
#include "../status.h"

#include <assert.h>
#include <stddef.h>

typedef struct {
  const MuonEngine *engine;
  size_t node_number[MUON_NODE_NUMBER];
  size_t node_offset[MUON_NODE_NUMBER];
  MuonNode *data[/* total */];
} detect_result_t;

typedef const struct Announcement Announcement;

typedef struct {
  mu_status_t *status;
  detect_result_t *result;
  const MuonModule *module;

  /// Zone to allocate each announcment in
  Zone zone;

  /// The most recent announcement
  Announcement *announcement;

  /// The start of the innermost scope
  Announcement *scope;
} Detector;

MUON_HINT(nonnull, pure)
static inline size_t detect_node_offset(
    const detect_result_t *detect, MuonNode *node) {
  assert(node->id < detect->node_number[node->tag]);
  return detect->node_offset[node->tag] + node->id;
}

MUON_HINT(nonnull, pure)
static inline MuonNode *detect_evince(
    const detect_result_t *detect, MuonNode *node) {
  size_t offset = detect_node_offset(detect, node);
  MuonNode *result = detect->data[offset];
  assert(result != NULL);
  return result;
}

MUON_HINT(nonnull, pure)
static inline MuonNode *detect_evince_loose(
    const detect_result_t *detect, MuonNode *node) {
  size_t offset = detect_node_offset(detect, node);
  return detect->data[offset];
}

Detector *detect_initialize(
    Detector *detector,
    const MuonEngine *engine,
    mu_status_t *status,
    const MuonModule *module)
  MUON_HINT_SUFFIX(nonnull);

Detector *detect_node(Detector *detector, MuonNode *root);

#endif /* MU_DETECTOR_DETECT_I */
