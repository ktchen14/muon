#include "common.h"

#include "../detector.h"
#include "../engine.h"
#include "../inductor.h"

#include <assert.h>
#include <stdlib.h>

MuonInductor *muon_induce_initialize(
    MuonInductor *inductor,
    MuonEngine *engine,
    const Detector *detector,
    const MuonModule *module) {
  assert(detector->result->engine == engine);

  HashVector(Rule) rule;
  if ((rule = hash_allocate(Rule, 1024)) == NULL)
    return NULL;

  HashVector(Dart) dart;
  if ((dart = hash_allocate(Dart, 1024)) == NULL)
    return NULL;

  HashVector(Adjustment) adjustment;
  if ((adjustment = hash_allocate(Adjustment, 16)) == NULL)
    return NULL;

  *inductor = (MuonInductor) {
    .engine = engine,
    .detect = detector->result,
    .module = module,
    .rule = rule,
    .dart = dart,
    .adjustment = adjustment,

    // Leave room in each area for its header and the allocator's own header
    .zone = zone_create(4096 - 32, _Alignof(struct Restraint)),
  };

  Engine *internal = as_engine(engine);

  size_t offset = 0;
  for (size_t i = 0; i < MUON_NODE_NUMBER; i++) {
    inductor->node_offset[i] = offset;
    offset += internal->node_number[i];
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

  for (size_t i = 0; i < vector_volume(inductor->rule); i++) {
    Rule rule = inductor->rule[i];
    if (rule.hash == 0)
      continue;

    MuonType *source_type = rule.source;
    MuonType *target_type = rule.target;

    if (args.hide & 1 << rule.tag)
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

    if (rule.tag == ADJUST_RULE)
      debug("color=blue,");
    if (rule.center != NULL)
      debug("color=gray,");

    debug("];\n");
  }

  debug("}\n");
}
