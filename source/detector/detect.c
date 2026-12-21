#include "detect.h"

#include "../common.h"
#include "../engine.h"
#include "../status.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>

/// A name in scope, or the start of a scope
typedef struct RosterItem {
  /// What the name refers to. If this is the start of a scope, then its node is
  /// the node that the scope belongs to.
  struct Referent referent;

  /// What the name referred to before this, or @c NULL if it wasn't in scope
  Referent *shadow;

  /// The name, or @c NULL if this is the start of a scope
  MuonName *name;

  /// The start of the scope that this is in, or @c NULL if it isn't in one
  const struct RosterItem *scope;
} RosterItem;

/// The names in scope, each of which has its innermost referent as its referent
typedef struct {
  /// Holds each item in the roster, and nothing else
  Zone zone;

  /// The most recent item
  const RosterItem *item;

  /// The start of the innermost scope
  const RosterItem *scope;
} Roster;

detect_t *detect_initialize(
    detect_t *detect,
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

  *detect = (detect_t) {.status = status, .result = result, .module = module};
  return detect;
}

/// Return the node that the @a name refers to, or @c NULL if it isn't in scope
[[gnu::nonnull]] static MuonNode *roster_search(MuonName *name) {
  auto referent = *name_referent(name);
  return referent != NULL ? referent->node : NULL;
}

/// Make the @a name refer to the @a node in the innermost scope of the @a roster
[[gnu::nonnull]] static int roster_announce(
    Roster *roster, MuonName *name, MuonNode *node) {
  RosterItem *item;
  if ((item = zone_allocate(&roster->zone, RosterItem)) == NULL)
    return -1;
  *item = (RosterItem) {
    .referent.node = node,
    .shadow = *name_referent(name),
    .name = name,
    .scope = roster->scope,
  };
  *name_referent(name) = &item->referent;
  return roster->item = item, 0;
}

/// Enter a scope that belongs to the @a node
[[gnu::nonnull]] static int roster_enter(Roster *roster, MuonNode *node) {
  RosterItem *item;
  if ((item = zone_allocate(&roster->zone, RosterItem)) == NULL)
    return -1;
  *item = (RosterItem) {.referent.node = node, .scope = roster->scope};
  return roster->item = roster->scope = item, 0;
}

/// Leave the innermost scope of the @a roster
[[gnu::nonnull]] static void roster_leave(Roster *roster) {
  const RosterItem *item;
  while ((item = roster->item) != roster->scope) {
    *name_referent(item->name) = item->shadow;
    roster->item = zone_deallocate(&roster->zone, item, sizeof(*item));
  }

  roster->scope = item->scope;
  roster->item = zone_deallocate(&roster->zone, item, sizeof(*item));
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

/// Announce each name in the @a view
[[gnu::nonnull]] static int view_announce(Roster *roster, MuonView *view) {
  MuonNode *node = &view->as_node, *next;
  do {
    while ((next = node_at(node, node_cursor(node)->i++)) != NULL)
      node = node_continue(node, next);

    MuonVariableView *variable_view;
    if ((variable_view = muon_node_cast(node, variable_view)) == NULL)
      continue;

    if (roster_announce(roster, variable_view->name, node) == -1)
      goto except;
  } while ((node = node_return(node)) != NULL);

  return 0;

except:
  while ((node = node_return(node)) != NULL);
  return -1;
}

/// Announce each name that the @a stmt defines
[[gnu::nonnull]] static int stmt_announce(Roster *roster, MuonStmt *stmt) {
  switch ON_ABSTRACT_NODE(stmt) {
    case IS_CONCRETE_NODE(MuonDatatypeStmt *datatype_stmt)
      if (roster_announce(roster, datatype_stmt->name, &stmt->as_node) == -1)
        return -1;
      for (size_t i = 0; i < datatype_stmt->argc; i++) {
        MuonDatatypeOption *option = datatype_stmt->argv[i];
        if (roster_announce(roster, option->name, &option->as_node) == -1)
          return -1;
      }
      return 0;

    case IS_CONCRETE_NODE(MuonDefineStmt *define_stmt)
      return roster_announce(roster, define_stmt->name, &stmt->as_node);

    default:
      return 0;
  }
}

/// If the @a node has a scope, then enter it and announce each name in it
[[gnu::nonnull]] static int node_enter(Roster *roster, MuonNode *node) {
  switch ON_ABSTRACT_NODE(node) {
    case IS_CONCRETE_NODE(MuonLambdaExpr *lambda_expr)
      if (roster_enter(roster, node) == -1)
        return -1;
      return view_announce(roster, lambda_expr->argument);

    case IS_CONCRETE_NODE(MuonSchemeExpr *scheme_expr) {
      if (roster_enter(roster, node) == -1)
        return -1;
      MuonSchemeMember *member = scheme_expr->sign->argv[0];
      return roster_announce(roster, member->name, &member->as_node);
    }

    case IS_CONCRETE_NODE(MuonSchemeSign *scheme_sign) {
      if (roster_enter(roster, node) == -1)
        return -1;
      MuonSchemeMember *member = scheme_sign->argv[0];
      return roster_announce(roster, member->name, &member->as_node);
    }

    case IS_CONCRETE_NODE(MuonSequenceExpr *sequence_expr)
      if (roster_enter(roster, node) == -1)
        return -1;
      for (size_t i = 0; i < sequence_expr->argc; i++) {
        if (stmt_announce(roster, sequence_expr->argv[i]) == -1)
          return -1;
      }
      return 0;

    case IS_CONCRETE_NODE(MuonScript *script)
      if (roster_enter(roster, node) == -1)
        return -1;
      for (size_t i = 0; i < script->argc; i++) {
        if (stmt_announce(roster, script->argv[i]) == -1)
          return -1;
      }
      return 0;

    default:
      return 0;
  }
}

detect_t *detect_node(detect_t *detect, MuonNode *root) {
  MuonScript *script = muon_node_cast(root, script);
  assert(script != NULL);

  // Leave room in each area for its header and the allocator's own header
  Roster roster = {.zone = zone_create(4096 - 32, _Alignof(RosterItem))};

  MuonNode *node = root, *next;
  do {
    while ((next = node_at(node, node_cursor(node)->i++)) != NULL) {
      // Enter the node's scope once, before its first child
      if (node_cursor(node)->i == 1 && node_enter(&roster, node) == -1)
        goto except;
      node = node_continue(node, next);
    }

    if (roster.scope != NULL && node == roster.scope->referent.node)
      roster_leave(&roster);

    switch ON_ABSTRACT_NODE(node) {
      case IS_CONCRETE_NODE(MuonNameExpr *name_expr) {
        MuonNode *target = roster_search(name_expr->name);
        if (target != NULL) {
          size_t offset = detect_node_offset(
              detect->result, &name_expr->as_node);
          detect->result->data[offset] = target;
          break;
        }

        if (module_search(detect->module, name_expr->name) == NULL)
          assert(target != NULL);
        break;
      }

      case IS_CONCRETE_NODE(MuonSwitchCase *switch_case) {
        MuonNode *target = roster_search(switch_case->name);
        assert(target != NULL);
        size_t offset = detect_node_offset(
            detect->result, &switch_case->as_node);
        detect->result->data[offset] = target;
        break;
      }

      case IS_CONCRETE_NODE(MuonNameSign *name_sign) {
        MuonNode *target = roster_search(name_sign->name);
        assert(target != NULL);
        size_t offset = detect_node_offset(detect->result, &name_sign->as_node);
        detect->result->data[offset] = target;
        break;
      }

      default:
        break;
    }
  } while ((node = node_return(node)) != NULL);

  assert(roster.item == NULL);
  return detect;

except:
  // Leave each scope so that no name keeps its referent
  while (roster.scope != NULL)
    roster_leave(&roster);
  return NULL;
}
