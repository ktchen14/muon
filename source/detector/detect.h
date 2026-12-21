#ifndef MU_DETECTOR_DETECT_I
#define MU_DETECTOR_DETECT_I

#include "../common.h"
#include "../engine.h"
#include "../status.h"

#include <assert.h>
#include <stddef.h>

typedef const struct Announcement Announcement;

typedef struct {
  const MuonEngine *engine;
  size_t node_number[MUON_NODE_NUMBER];
  size_t node_offset[MUON_NODE_NUMBER];
  MuonNode *data[/* total */];
} detect_result_t;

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

[[gnu::nonnull, gnu::pure]] static inline size_t detect_node_offset(
    const detect_result_t *detect, MuonNode *node) {
  assert(node->id < detect->node_number[node->tag]);
  return detect->node_offset[node->tag] + node->id;
}

[[gnu::nonnull, gnu::pure]] static inline MuonNode *referent_node(
    const detect_result_t *detect, MuonNode *node) {
  return detect->data[detect_node_offset(detect, node)];
}

[[gnu::nonnull]] Detector *detector_initialize(
    Detector *detector,
    const MuonEngine *engine,
    mu_status_t *status,
    const MuonModule *module);

Detector *detect_node(Detector *detector, MuonNode *root);

#endif /* MU_DETECTOR_DETECT_I */
