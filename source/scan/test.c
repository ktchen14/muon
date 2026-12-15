#include <muon.h>

#include "../common.h"
#include "../status.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char *argv[]) {
  char buffer[4096];
  size_t read = fread(buffer, 1, sizeof(buffer) - 1, stdin);
  buffer[read] = '\0';

  MuonEngine engine = {0};
  if (muon_engine_initialize(&engine) == NULL)
    return EXIT_FAILURE;
  mu_status_t status = {0};

  debug_scan = 1;

  MuonScript *script;
  if ((script = muon_scan(&engine, &status, buffer)) == NULL) {
    fprintf(stderr, "Parse error\n");
    return EXIT_FAILURE;
  }

  muon_debug_stream = stdout;
  muon_node_debug(&script->as_node);

  return EXIT_SUCCESS;
}
