#include "detect.h"

#include "../common.h"
#include "../engine.h"
#include "../status.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>

/// A name bound to a node, or the start of a scope
typedef struct Binding {
  /// The binding announced before this one, or @c NULL if this is the first
  struct Binding *next;

  /// The binding of the same name that this shadows, or @c NULL if there's none.
  /// If this is the start of a scope, then the start of the enclosing scope.
  struct Binding *shadow;

  /// The name, or @c NULL if this is the start of a scope
  MuonName *name;

  /// The node that the name is bound to, or that the scope belongs to
  MuonNode *node;
} Binding;

typedef struct {
  Hash hash;

  MuonName *name;

  /// The innermost binding of the name, or @c NULL if it isn't bound
  Binding *binding;
} RosterItem;

/// The names in scope
typedef struct {
  /// Holds each binding in scope
  Zone zone;

  /// The most recent binding
  Binding *binding;

  /// The start of the innermost scope
  Binding *scope;

  HashVector(RosterItem) item;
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

/// Return the hash code of the @a name
[[gnu::const]] static inline Hash name_hash(MuonName *name) {
  return hash_object(name) | ~((Hash) -1 >> 1);
}

/// Return the item of the @a name in the @a roster
///
/// If there's none, then set @a offset to the offset to insert it at.
[[gnu::nonnull]] static RosterItem *roster_item(
    const Roster *roster, MuonName *name, size_t *offset) {
  Hash hash = name_hash(name);

  RosterItem *item;
  for (*offset = 0; (item = hash_at(roster->item, hash, *offset)) != NULL;
       (*offset)++) {
    if (item->name == name)
      return item;
  }
  return NULL;
}

/// Return the node that the @a name is bound to in the @a roster
[[gnu::nonnull]] static MuonNode *roster_search(
    const Roster *roster, MuonName *name) {
  const RosterItem *item = roster_item(roster, name, &(size_t) {0});
  if (item == NULL || item->binding == NULL)
    return NULL;
  return item->binding->node;
}

/// Bind the @a name to the @a node in the innermost scope of the @a roster
[[gnu::nonnull]] static int roster_announce(
    Roster *roster, MuonName *name, MuonNode *node) {
  size_t offset;
  RosterItem *item = roster_item(roster, name, &offset);

  Binding *binding;
  if ((binding = zone_allocate(&roster->zone, Binding)) == NULL)
    return -1;
  *binding = (Binding) {
    .next = roster->binding,
    .shadow = item != NULL ? item->binding : NULL,
    .name = name,
    .node = node,
  };
  roster->binding = binding;

  if (item != NULL)
    return item->binding = binding, 0;

  RosterItem next = {name_hash(name), name, binding};
  HashVector(RosterItem) vector;
  if ((vector = hash_insert(roster->item, &next, offset)) == NULL)
    return -1;
  return roster->item = vector, 0;
}

/// Enter a scope that belongs to the @a node
[[gnu::nonnull]] static int roster_enter(Roster *roster, MuonNode *node) {
  Binding *scope;
  if ((scope = zone_allocate(&roster->zone, Binding)) == NULL)
    return -1;
  *scope = (Binding) {
    .next = roster->binding, .shadow = roster->scope, .node = node
  };
  return roster->binding = roster->scope = scope, 0;
}

/// Leave the innermost scope of the @a roster
[[gnu::nonnull]] static void roster_leave(Roster *roster) {
  Binding *binding;
  while ((binding = roster->binding) != roster->scope) {
    roster_item(roster, binding->name, &(size_t) {0})->binding =
      binding->shadow;
    roster->binding = binding->next;
    zone_deallocate(&roster->zone, binding, sizeof(*binding));
  }

  roster->scope = binding->shadow;
  roster->binding = binding->next;
  zone_deallocate(&roster->zone, binding, sizeof(*binding));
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

/// Announce each name in the view @a root
[[gnu::nonnull]] static int view_announce(Roster *roster, MuonView *root) {
  MuonNode *node = &root->as_node, *next;
  do {
    while ((next = node_at(node, node_cursor(node)->i++)) != NULL)
      node = node_continue(node, next);

    switch ON_ABSTRACT_NODE(node) {
      case IS_CONCRETE_NODE(MuonVariableView *variable_view)
        if (roster_announce(roster, variable_view->name, node) == -1)
          return -1;
        break;

      default:
        break;
    }
  } while ((node = node_return(node)) != NULL);
  return 0;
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
  Roster roster = {.zone = zone_create(4096 - 32, _Alignof(Binding))};
  if ((roster.item = hash_allocate(RosterItem, 64)) == NULL)
    return NULL;

  MuonNode *node = root, *next;
  do {
    while ((next = node_at(node, node_cursor(node)->i++)) != NULL) {
      // Enter the node's scope once, before its first child
      if (node_cursor(node)->i == 1 && node_enter(&roster, node) == -1)
        goto except;
      node = node_continue(node, next);
    }

    if (roster.scope != NULL && node == roster.scope->node)
      roster_leave(&roster);

    switch ON_ABSTRACT_NODE(node) {
      case IS_CONCRETE_NODE(MuonNameExpr *name_expr) {
        MuonNode *target = roster_search(&roster, name_expr->name);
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
        MuonNode *target = roster_search(&roster, switch_case->name);
        assert(target != NULL);
        size_t offset = detect_node_offset(
            detect->result, &switch_case->as_node);
        detect->result->data[offset] = target;
        break;
      }

      case IS_CONCRETE_NODE(MuonNameSign *name_sign) {
        MuonNode *target = roster_search(&roster, name_sign->name);
        assert(target != NULL);
        size_t offset = detect_node_offset(detect->result, &name_sign->as_node);
        detect->result->data[offset] = target;
        break;
      }

      default:
        break;
    }
  } while ((node = node_return(node)) != NULL);

  assert(roster.binding == NULL);
  vector_delete(roster.item);
  return detect;

except:
  zone_delete(&roster.zone);
  vector_delete(roster.item);
  return NULL;
}
