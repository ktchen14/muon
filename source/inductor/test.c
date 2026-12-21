#include <muon.h>

#include "../common.h"
#include "../detector.h"
#include "../engine.h"
#include "../inductor.h"
#include "../standard.h"
#include "../status.h"

#include <stdio.h>
#include <stdlib.h>

static MuonType *node_type(MuonNode *node, const void *data) {
  const MuonInductor *inductor = data;

  MuonType *type = node_source_type(inductor, node);
  MuonType *solution = type_solution(inductor, type);
  return solution != NULL ? solution : type;
}

int main() {
  char buffer[4096];
  size_t read = fread(buffer, 1, sizeof(buffer) - 1, stdin);
  buffer[read] = '\0';

  MuonEngine engine = {0};
  if (muon_engine_initialize(&engine) == NULL)
    return EXIT_FAILURE;
  mu_status_t status = {0};

  MuonModule *module;
  if ((module = muon_standard_module(&engine)) == NULL)
    return EXIT_FAILURE;

  MuonScript *script;
  if ((script = muon_scan(&engine, &status, buffer)) == NULL) {
    fprintf(stderr, "Parse error\n");
    return EXIT_FAILURE;
  }

  Detector detector;
  if (detector_initialize(&detector, &engine, &status, module) == NULL)
    return EXIT_FAILURE;
  if (detect_node(&detector, &script->as_node) == NULL) {
    fprintf(stderr, "Detect error\n");
    return EXIT_FAILURE;
  }

  MuonInductor inductor;
  if (muon_induce_initialize(&inductor, &engine, &detector, module) == NULL)
    return EXIT_FAILURE;
  if (induce_script(&inductor, script) == NULL) {
    fprintf(stderr, "Induce error\n");
    return EXIT_FAILURE;
  }
  if (reduce_node(&inductor, &script->as_node) == NULL) {
    fprintf(stderr, "Reduce error\n");
    return EXIT_FAILURE;
  }

  muon_debug_stream = stdout;
  muon_node_debug(&script->as_node, .type = node_type, .type_data = &inductor);

  return EXIT_SUCCESS;
}
