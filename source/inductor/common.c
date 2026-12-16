#include "common.h"

#include "../detector/detect.h"
#include "../engine.h"
#include "../inductor.h"

#include <assert.h>
#include <stdlib.h>

MuonInductor *muon_induce_initialize(
    MuonInductor *inductor,
    MuonEngine *opaque,
    const detect_t *detect,
    const MuonModule *module) {
  assert(detect_result(detect)->engine == opaque);

  size_t universe_volume = 1000;
  Rule *universe_data;
  if ((universe_data = malloc(sizeof(Rule[universe_volume]))) == NULL)
    return NULL;

  size_t adjustment_volume = 64;
  struct Adjustment *adjustment_data;
  if ((adjustment_data = malloc(sizeof(struct Adjustment[adjustment_volume])))
      == NULL)
    return NULL;

  *inductor = (MuonInductor) {
    .engine = opaque,
    .detect = detect_result(detect),
    .module = module,
    .rule_volume = universe_volume,
    .edge = universe_data,
    .adjustment_volume = adjustment_volume,
    .adjustment = adjustment_data,
  };

  Engine *engine = as_engine(opaque);

  size_t offset = 0;
  for (size_t i = 0; i < MUON_NODE_NUMBER; i++) {
    inductor->node_offset[i] = offset;
    offset += engine->node_number[i];
  }
  inductor->node_offset[MUON_NODE_NUMBER] = offset;

  struct NodeType *node;
  if ((node = malloc(sizeof(struct NodeType[offset]))) == NULL)
    return NULL;
  for (size_t i = 0; i < offset; i++)
    node[i] = (struct NodeType) {};
  inductor->node = node;

  return inductor;
}

void (inductor_debug)( //-
    const MuonInductor *inductor, struct InductorDebugArgs args) {
  debug("digraph muon {\n");
  debug("  rankdir=\"BT\";\n");
  debug("  dpi=192;\n");

  MuonType *roster[as_engine(inductor->engine)->type_number] = {};

  for (size_t i = 0; i < inductor->rule_length; i++) {
    Rule edge = inductor->edge[i];

    MuonType *source_type = edge.source;
    MuonType *target_type = edge.target;

    if (args.hide & 1 << edge.tag)
      continue;

    for (size_t j = 0; j < 2; j++) {
      MuonType *type = j == 0 ? source_type : target_type;
      if (roster[type->id] != NULL)
        continue;
      roster[type->id] = type;

      debug("  Type%zu [label=\"", type->id);

      (muon_type_debug)(type, args.type);

      debug("\"];\n");

      // Dotted lines from an instance to its matter and through a skolem from
      // its join to its meet; redeclaring a node is harmless to Graphviz.
      MuonType *line[2][2] = {};
      MuonInstanceType *instance;
      MuonSkolemType *skolem;
      if ((instance = muon_type_cast(type, instance)) != NULL) {
        line[0][0] = type;
        line[0][1] = instance->matter;
      } else if ((skolem = muon_type_cast(type, skolem)) != NULL) {
        line[0][0] = skolem->join;
        line[0][1] = type;
        line[1][0] = type;
        line[1][1] = skolem->meet;
      }

      for (size_t k = 0; k < 2; k++) {
        if (line[k][0] == NULL)
          continue;

        for (size_t l = 0; l < 2; l++) {
          debug("  Type%zu [label=\"", line[k][l]->id);

          (muon_type_debug)(line[k][l], args.type);

          debug("\"];\n");
        }

        debug("  Type%zu -> Type%zu [style=dotted];\n", line[k][0]->id,
            line[k][1]->id);
      }
    }

    debug("  Type%zu -> Type%zu [", source_type->id, target_type->id);

    if (edge.tag == INDIRECT_RULE)
      debug("color=gray,");

    debug("];\n");
  }

  debug("}\n");
}
