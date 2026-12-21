#include "detect.h"

#include "../common.h"
#include "../engine.h"
#include "../status.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>

typedef const struct Announcement Announcement;

/// A name in scope, or the start of a scope
struct Announcement {
  /// What the name refers to. If this is the start of a scope, then its node is
  /// the node that the scope belongs to.
  struct Referent referent;

  /// What the name referred to before this, or @c NULL if it wasn't in scope
  Referent *shadow;

  /// The name, or @c NULL if this is the start of a scope
  MuonName *name;

  /// The start of the scope that this is in, or @c NULL if it isn't in one
  Announcement *scope;
};

Detector *detector_initialize(
    Detector *detector,
    const MuonEngine *engine,
    mu_status_t *status,
    const MuonModule *module) {
  const Engine *internal = as_engine(engine);

  size_t offset = 0;
  for (size_t i = 0; i < MUON_NODE_NUMBER; i++) {
    size_t j = i - MUON_MINORANT_NODE;
    offset += internal->node_number[j];
  }

  size_t size;
  if (rare((size = struct_size(detect_result_t, data, offset)) == 0))
    return errno = ENOMEM, NULL;

  detect_result_t *result;
  if ((result = malloc(size)) == NULL)
    return NULL;

  offset = 0;
  for (size_t i = 0; i < MUON_NODE_NUMBER; i++) {
    size_t j = i - MUON_MINORANT_NODE;
    result->node_offset[j] = offset;
    result->node_number[j] = internal->node_number[j];
    offset += internal->node_number[j];
  }

  result->engine = engine;
  for (size_t i = 0; i < offset; result->data[i++] = NULL)
    ;

  *detector = (Detector) {
    .status = status,
    .result = result,
    .module = module,

    // Leave room in each area for its header and the allocator's own header
    .zone = zone_create(4096 - 32, _Alignof(Announcement)),
  };
  return detector;
}

static void assign_node(Detector *detector, MuonNode *node, MuonNode *referent) {
  size_t offset = detect_node_offset(detector->result, node);
  detector->result->data[offset] = referent;
}

/// Return the node that the @a name refers to, or @c NULL if it isn't in scope
[[gnu::nonnull]] static MuonNode *name_resolve(MuonName *name) {
  auto referent = *name_referent(name);
  return referent != NULL ? referent->node : NULL;
}

/// Assign the @a name to the @a referent in the innermost scope
[[gnu::nonnull]] static Announcement *announce(
    Detector *detector, MuonName *name, Referent referent) {
  struct Announcement *result;
  if ((result = zone_allocate(&detector->zone, struct Announcement)) == NULL)
    return NULL;
  *result = (Announcement) {
    .referent = referent,
    .shadow = *name_referent(name),
    .name = name,
    .scope = detector->scope,
  };
  *name_referent(name) = &result->referent;
  return detector->announcement = result;
}

/// Enter a scope that belongs to the @a node
[[gnu::nonnull]] static int detector_enter(Detector *detector, MuonNode *node) {
  struct Announcement *announcement;
  if ((announcement = zone_allocate(&detector->zone, struct Announcement)) == NULL)
    return -1;
  *announcement = (Announcement) {
    .referent.node = node, .scope = detector->scope
  };
  return detector->announcement = detector->scope = announcement, 0;
}

/// Leave the innermost scope
[[gnu::nonnull]] static void detector_leave(Detector *detector) {
  const Announcement *announcement;
  while ((announcement = detector->announcement) != detector->scope) {
    *name_referent(announcement->name) = announcement->shadow;
    detector->announcement = zone_deallocate(
        &detector->zone, announcement, sizeof(*announcement));
  }

  detector->scope = announcement->scope;
  detector->announcement = zone_deallocate(
      &detector->zone, announcement, sizeof(*announcement));
}

static const MuonExport *module_search(
    const MuonModule *module, MuonName *name) {
  if (module == NULL)
    return NULL;

  for (size_t i = 0; i < module->argc; i++) {
    if (module->argv[i]->name == name)
      return module->argv[i];
  }
  return NULL;
}

/// Announce each name that the @a stmt defines
[[gnu::nonnull]] static int stmt_announce(Detector *detector, MuonStmt *stmt) {
  switch ON_ABSTRACT_NODE(stmt) {
    case IS_CONCRETE_NODE(MuonDatatypeStmt *datatype_stmt) {
      Referent referent = {.node = &stmt->as_node};
      if (announce(detector, datatype_stmt->name, referent) == NULL)
        return -1;

      for (size_t i = 0; i < datatype_stmt->argc; i++) {
        MuonDatatypeOption *option = datatype_stmt->argv[i];
        Referent option_referent = {.node = &option->as_node};
        if (announce(detector, option->name, option_referent) == NULL)
          return -1;
      }
      return 0;
    }

    case IS_CONCRETE_NODE(MuonDefineStmt *define_stmt) {
      Referent referent = {.node = &stmt->as_node};
      if (announce(detector, define_stmt->name, referent) == NULL)
        return -1;
      return 0;
    }

    default:
      return 0;
  }
}

/// If the @a node has a scope, then enter it and announce each stmt in it
[[gnu::nonnull]] static int node_enter(Detector *detector, MuonNode *node) {
  switch ON_ABSTRACT_NODE(node) {
    case MUON_LAMBDA_EXPR:
    case MUON_SCHEME_EXPR:
      return detector_enter(detector, node);

    case MUON_SCHEME_SIGN: {
      // The sign of a scheme expr announces its members in the expr's scope, as
      // they're also in scope in the expr's matter
      MuonNode *parent = node_cursor(node)->node;
      if (parent->tag == MUON_SCHEME_EXPR_NODE)
        return 0;
      return detector_enter(detector, node);
    }

    case IS_CONCRETE_NODE(MuonSequenceExpr *sequence_expr)
      if (detector_enter(detector, node) == -1)
        return -1;
      for (size_t i = 0; i < sequence_expr->argc; i++) {
        if (stmt_announce(detector, sequence_expr->argv[i]) == -1)
          return -1;
      }
      return 0;

    case IS_CONCRETE_NODE(MuonScript *script)
      if (detector_enter(detector, node) == -1)
        return -1;
      for (size_t i = 0; i < script->argc; i++) {
        if (stmt_announce(detector, script->argv[i]) == -1)
          return -1;
      }
      return 0;

    default:
      return 0;
  }
}

Detector *detect_node(Detector *detector, MuonNode *root) {
  MuonScript *script = muon_node_cast(root, script);
  assert(script != NULL);

  MuonNode *node = root, *next;
  do {
    while ((next = node_at(node, node_cursor(node)->i++)) != NULL) {
      // Enter the node's scope once, before its first child
      if (node_cursor(node)->i == 1 && node_enter(detector, node) == -1)
        goto except;
      node = node_continue(node, next);
    }

    if (detector->scope != NULL && node == detector->scope->referent.node)
      detector_leave(detector);

    switch ON_ABSTRACT_NODE(node) {
      case IS_CONCRETE_NODE(MuonNameExpr *name_expr) {
        MuonNode *referent;
        if ((referent = name_resolve(name_expr->name)) == NULL) {
          if (module_search(detector->module, name_expr->name) == NULL)
            abort();
          break;
        }
        assign_node(detector, node, referent);
        break;
      }

      case IS_CONCRETE_NODE(MuonSwitchCase *switch_case) {
        MuonNode *referent;
        if ((referent = name_resolve(switch_case->name)) == NULL)
          abort();
        assign_node(detector, node, referent);
        break;
      }

      case IS_CONCRETE_NODE(MuonNameSign *name_sign) {
        MuonNode *referent;
        if ((referent = name_resolve(name_sign->name)) == NULL)
          abort();
        assign_node(detector, node, referent);
        break;
      }

      case IS_CONCRETE_NODE(MuonSchemeMember *scheme_member) {
        Referent referent = {.node = node};
        if (announce(detector, scheme_member->name, referent) == NULL)
          goto except;
        break;
      }

      case IS_CONCRETE_NODE(MuonVariableView *variable_view) {
        Referent referent = {.node = node};
        if (announce(detector, variable_view->name, referent) == NULL)
          goto except;
        break;
      }

      default:
        break;
    }
  } while ((node = node_return(node)) != NULL);

  assert(detector->announcement == NULL);
  return detector;

except:
  // Leave each scope so that no name keeps its referent
  while (detector->scope != NULL)
    detector_leave(detector);
  while ((node = node_return(node)) != NULL)
    ;
  return NULL;
}
