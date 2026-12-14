#include "node.h"

#include "coerce.h"
#include "common.h"
#include "scheme.h"

#include "../detector/detect.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/// Return the source type of the @a node in the @a inductor
[[gnu::nonnull, gnu::pure, gnu::returns_nonnull]]
static inline MuonType *node_result(const Inductor *inductor, MuonNode *node) {
  MuonType *result = node_source_type(inductor, node);
  return assert(result != NULL), result;
}

/// Return the source type of the @a expr in the @a inductor
[[gnu::nonnull, gnu::pure, gnu::returns_nonnull]]
static inline MuonType *expr_result(const Inductor *inductor, MuonExpr *expr) {
  return node_result(inductor, &expr->as_node);
}

/// Return the source type of the @a sign in the @a inductor
[[gnu::nonnull, gnu::pure, gnu::returns_nonnull]]
static inline MuonType *sign_result(const Inductor *inductor, MuonSign *sign) {
  return node_result(inductor, &sign->as_node);
}

/// Return the source type of the @a view in the @a inductor
[[gnu::nonnull, gnu::pure, gnu::returns_nonnull]]
static inline MuonType *view_result(const Inductor *inductor, MuonView *view) {
  return node_result(inductor, &view->as_node);
}

/**
 * @brief Restrain the @a node to evaluate to a subtype of @a type
 *
 * The behavior is undefined if:
 * - @a node and @a inductor don't have the same @a engine
 * - @a type and @a inductor don't have the same @a engine
 * - @a node was created after @a inductor
 * - @a node has no induced type
 */
MuonType *coerce_node(Inductor *inductor, MuonNode *node, MuonType *type) {
  assert(node->engine == inductor->engine);
  assert(type->engine == inductor->engine);

  MuonType *source = node_result(inductor, node);
  if (coerce_type(inductor, source, type, node) == -1)
    return NULL;

  const size_t *offset = &inductor->node_offset[node->tag];
  assert(*offset + node->id < offset[1]);
  return inductor->node[*offset + node->id].target = type;
}

[[gnu::nonnull]] static inline MuonType *coerce_expr(
    Inductor *inductor, MuonExpr *expr, MuonType *type) {
  return coerce_node(inductor, &expr->as_node, type);
}

/// @internal Called to continue into the @a node
static MuonNode *on_continue(Inductor *inductor, MuonNode *node, MuonNode *next)
  MUON_HINT_SUFFIX(nonnull);

/// @internal Called, on return from a node, to inductor the type of the @a node
static MuonType *on_return(Inductor *inductor, MuonNode *node)
  MUON_HINT_SUFFIX(nonnull);

void *induce_script(MuonInductor *inductor, MuonScript *script) {
  MuonNode *node = &script->as_node;
  do {
    MuonNode *next;
    while ((next = node_at(node, node_cursor(node)->i++)) != NULL) {
      if ((next = on_continue(inductor, node, next)) == NULL)
        goto except;
      node = next;
    }

    // Induce the type of the node
    MuonType *type;
    if ((type = on_return(inductor, node)) == NULL)
      goto except;

    const size_t *offset = &inductor->node_offset[node->tag];
    assert(*offset + node->id < offset[1]);
    inductor->node[*offset + node->id].source = type;
  } while ((node = node_return(node)) != NULL);

  return inductor;

except:
  while ((node = node_return(node)) != NULL) {}
  return NULL;
}

MUON_HINT(nonnull) static MuonType *access_expr_return(
    Inductor *inductor, MuonAccessExpr *expr) {
  MuonEngine *engine = inductor->engine;

  MuonRecordCore *core;
  if ((core = muon_record_core(engine, 1, &expr->name)) == NULL)
    return NULL;

  MuonImplicitType *implicit_type;
  if ((implicit_type = muon_implicit_type(engine, inductor->rank)) == NULL)
    return NULL;

  MuonType *type_argv[] = {&implicit_type->as_type};
  MuonCoreType *record_type;
  if ((record_type = muon_core_type(engine, &core->as_core, type_argv)) == NULL)
    return NULL;

  MuonType *argv[] = {&record_type->as_type, &implicit_type->as_type};
  MuonCoreType *result;
  if ((result = muon_lambda_type(engine, argv[0], argv[1])) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *boolean_expr_return(
    Inductor *inductor, MuonBooleanExpr *expr) {
  MuonCoreType *result;
  if ((result = muon_boolean_type(inductor->engine)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *cast_expr_return(
    Inductor *inductor, MuonCastExpr *expr) {
  MuonType *sign_type = sign_result(inductor, expr->sign);
  if (coerce_expr(inductor, expr->matter, sign_type) == NULL)
    return NULL;
  return sign_type;
}

MUON_HINT(nonnull) static MuonType *instance_expr_return(
    Inductor *inductor, MuonInstanceExpr *expr) {
  MuonEngine *engine = inductor->engine;

  MuonImplicitType *result;
  if ((result = muon_implicit_type(engine, inductor->rank)) == NULL)
    return NULL;

  // Restrain the matter to Instance(T) where T is the type of this expression
  MuonInstanceType *instance_type;
  if ((instance_type = muon_instance_type(
           engine, inductor->rank, inductor->rank, &result->as_type))
      == NULL)
    return NULL;

  MuonType *target = &instance_type->as_type;
  if (coerce_expr(inductor, expr->matter, target) == NULL)
    return NULL;

  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *integer_expr_return(
    Inductor *inductor, MuonIntegerExpr *expr) {
  MuonCoreType *result;
  if ((result = muon_integer_type(inductor->engine)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *invoke_expr_return(
    Inductor *inductor, MuonInvokeExpr *expr) {
  MuonEngine *engine = inductor->engine;

  MuonType *argument_type = expr_result(inductor, expr->argument);

  MuonImplicitType *result;
  if ((result = muon_implicit_type(engine, inductor->rank)) == NULL)
    return NULL;

  MuonType *argv[] = {argument_type, &result->as_type};
  MuonCoreType *lambda_type;
  if ((lambda_type = muon_lambda_type(engine, argv[0], argv[1])) == NULL)
    return NULL;

  // The operator is instantiated, so restrain it to Instance(X → Z)
  MuonInstanceType *instance_type;
  if ((instance_type = muon_instance_type(
           engine, inductor->rank, inductor->rank, &lambda_type->as_type))
      == NULL)
    return NULL;

  MuonType *target = &instance_type->as_type;
  if (coerce_expr(inductor, expr->operator, target) == NULL)
    return NULL;

  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *lambda_expr_return(
    Inductor *inductor, MuonLambdaExpr *expr) {
  MuonType *argument = view_result(inductor, expr->argument);
  MuonType *matter = expr_result(inductor, expr->matter);

  MuonCoreType *result;
  if ((result = muon_lambda_type(inductor->engine, argument, matter)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *name_expr_return(
    Inductor *inductor, MuonNameExpr *expr) {
  MuonNode *target = detect_evince_loose(inductor->detect, &expr->as_node);
  if (target != NULL)
    return node_result(inductor, target);

  if (inductor->module != NULL) {
    for (size_t i = 0; i < inductor->module->argc; i++) {
      if (inductor->module->argv[i]->name == expr->name) {
        return inductor->module->argv[i]->type;
      }
    }
  }

  assert(target != NULL);
  return NULL;
}

MUON_HINT(nonnull) static MuonType *record_expr_return(
    Inductor *inductor, MuonRecordExpr *expr) {
  MuonEngine *engine = inductor->engine;

  struct MuonRecordCore *core_allocation;
  if ((core_allocation = record_core_allocate(engine, expr->argc)) == NULL)
    return NULL;

  for (size_t i = 0; i < expr->argc; i++)
    core_allocation->argv[i] = expr->argv[i]->name;
  // TODO: check for duplicates

  MuonRecordCore *core;
  if ((core = record_core_activate(core_allocation)) == NULL)
    return NULL;

  struct MuonCoreType *type_allocation;
  if ((type_allocation = core_type_allocate(engine, &core->as_core)) == NULL)
    return NULL;

  for (size_t i = 0; i < expr->argc; i++)
    type_allocation->argv[i] = node_result(inductor, &expr->argv[i]->as_node);

  MuonCoreType *result;
  if (rare((result = core_type_activate(type_allocation)) == NULL))
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static const void *scheme_expr_next(
    Inductor *inductor, MuonSchemeExpr *node, MuonNode *next) {
  // Only open the body once the sign is built
  if (next->tag == MUON_SCHEME_SIGN_NODE)
    return node;

  MuonType *sign_type = sign_result(inductor, &node->sign->as_sign);
  MuonSchemeType *scheme_type = muon_type_cast(sign_type, scheme_type);
  assert(scheme_type != NULL);
  assert(scheme_type->argc == node->sign->argc);

  // Enter the scope of the body
  size_t rank = ++inductor->rank;

  SchemeEntrance *entrance;
  if ((entrance = scheme_entrance(inductor, scheme_type, rank)) == NULL)
    return NULL;
  entrance->anterior = inductor->entrance;
  inductor->entrance = entrance;

  // The body names each variable as its ρ
  const size_t *offset = &inductor->node_offset[MUON_SCHEME_MEMBER_NODE];
  for (size_t i = 0; i < scheme_type->argc; i++) {
    MuonSchemeMember *member = node->sign->argv[i];
    assert(*offset + member->as_node.id < offset[1]);
    inductor->node[*offset + member->as_node.id].source =
        &entrance->argv[i]->as_type;
  }

  return node;
}

MUON_HINT(nonnull) static MuonType *scheme_expr_return(
    Inductor *inductor, MuonSchemeExpr *node) {
  MuonType *sign_type = sign_result(inductor, &node->sign->as_sign);

  // The body check is at the rank of the body, so leave it only afterward
  MuonType *matter = inductor->entrance->matter;
  if (coerce_expr(inductor, node->matter, matter) == NULL)
    return NULL;

  inductor->entrance = inductor->entrance->anterior;
  inductor->rank--;
  return sign_type;
}

MUON_HINT(nonnull) static MuonType *switch_case_return(
    Inductor *inductor, MuonSwitchCase *node) {
  MuonNode *target;
  if ((target = detect_evince(inductor->detect, &node->as_node)) == NULL)
    abort();
  MuonType *case_type = node_result(inductor, target);
  assert(case_type->tag != MUON_SCHEME_TYPE);

  MuonType *expr_type = expr_result(inductor, node->expr);

  MuonCoreType *result;
  if ((result = muon_lambda_type(inductor->engine, case_type, expr_type))
      == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *switch_expr_return(
    Inductor *inductor, MuonSwitchExpr *expr) {
  MuonImplicitType *result;
  if ((result = muon_implicit_type(inductor->engine, inductor->rank)) == NULL)
    return NULL;

  for (size_t i = 0; i < expr->argc; i++) {
    MuonSwitchCase *argument = expr->argv[i];
    if (coerce_node(inductor, &argument->as_node, &result->as_type) == NULL)
      return NULL;
  }

  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *sequence_expr_return(
    Inductor *inductor, MuonSequenceExpr *expr) {
  MuonImplicitType *result;
  if ((result = muon_implicit_type(inductor->engine, inductor->rank)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *vector_expr_return(
    Inductor *inductor, MuonVectorExpr *expr) {
  MuonEngine *engine = inductor->engine;

  MuonImplicitType *matter_type;
  if ((matter_type = muon_implicit_type(engine, inductor->rank)) == NULL)
    return NULL;

  MuonType *target = &matter_type->as_type;
  for (size_t i = 0; i < expr->argc; i++) {
    if (coerce_expr(inductor, expr->argv[i], target) == NULL)
      return NULL;
  }

  MuonCoreType *result;
  if ((result = muon_vector_type(engine, &matter_type->as_type)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *expr_import_return(
    Inductor *inductor, MuonExprImport *import) {
  MuonImplicitType *result;
  if ((result = muon_implicit_type(inductor->engine, inductor->rank)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *boolean_sign_return(
    Inductor *inductor, MuonBooleanSign *sign) {
  MuonCoreType *result;
  if ((result = muon_boolean_type(inductor->engine)) == NULL)
    return NULL;
  return &result->as_type;
}

// A hole is created at the rank of the open scope, not inside the sign it's
// written in: it's shared by every instantiation of that sign.
MUON_HINT(nonnull) static MuonType *implicit_sign_return(
    Inductor *inductor, MuonImplicitSign *sign) {
  MuonImplicitType *result;
  if ((result = muon_implicit_type(inductor->engine, inductor->rank)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *integer_sign_return(
    Inductor *inductor, MuonIntegerSign *sign) {
  MuonCoreType *result;
  if ((result = muon_integer_type(inductor->engine)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *lambda_sign_return(
    Inductor *inductor, MuonLambdaSign *sign) {
  MuonType *argument_type = sign_result(inductor, sign->argument);
  MuonType *output_type = sign_result(inductor, sign->output);

  MuonCoreType *result;
  if ((result = muon_lambda_type(inductor->engine, argument_type, output_type))
      == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *name_sign_return(
    Inductor *inductor, MuonNameSign *sign) {
  MuonNode *target = detect_evince(inductor->detect, &sign->as_node);
  assert(target != NULL);

  if (target->tag != MUON_SCHEME_MEMBER_NODE)
    return node_result(inductor, target);

  // A variable of a sign this one is in is a bound type, whose rise is one
  // more than the number of signs between them. Each ancestor's cursor still
  // points at its parent.
  size_t rise = 1;
  MuonNode *node = &sign->as_node;
  while ((node = node_cursor(node)->node) != NULL) {
    MuonSchemeSign *scheme_sign;
    if ((scheme_sign = muon_node_cast(node, scheme_sign)) == NULL)
      continue;

    for (size_t i = 0; i < scheme_sign->argc; i++) {
      if (&scheme_sign->argv[i]->as_node != target)
        continue;

      MuonBoundType *result;
      if ((result = muon_bound_type(inductor->engine, rise, i)) == NULL)
        return NULL;
      return &result->as_type;
    }
    rise++;
  }

  // Otherwise it's a variable of a ∀ expression this is in the body of
  return node_result(inductor, target);
}

MUON_HINT(nonnull) static MuonType *record_sign_return(
    Inductor *inductor, MuonRecordSign *sign) {
  MuonEngine *engine = inductor->engine;

  struct MuonRecordCore *core_allocation;
  if ((core_allocation = record_core_allocate(engine, sign->argc)) == NULL)
    return NULL;

  for (size_t i = 0; i < sign->argc; i++)
    core_allocation->argv[i] = sign->argv[i]->name;

  MuonRecordCore *core;
  if ((core = record_core_activate(core_allocation)) == NULL)
    return NULL;

  struct MuonCoreType *type_allocation;
  if ((type_allocation = core_type_allocate(engine, &core->as_core)) == NULL)
    return NULL;

  for (size_t i = 0; i < sign->argc; i++)
    type_allocation->argv[i] = node_result(inductor, &sign->argv[i]->as_node);

  MuonCoreType *result;
  if (rare((result = core_type_activate(type_allocation)) == NULL))
    return NULL;
  return &result->as_type;
}

// A variable is the bound type it is directly inside its sign, until its ∀
// expression, if it has one, opens it. A name in a sign never reads this, since
// name_sign_return finds the sign that binds it.
MUON_HINT(nonnull) static MuonType *scheme_member_return(
    Inductor *inductor, MuonSchemeMember *node) {
  MuonNode *parent = node_cursor(&node->as_node)->node;
  MuonSchemeSign *scheme_sign = muon_node_cast(parent, scheme_sign);
  assert(scheme_sign != NULL);

  for (size_t i = 0; i < scheme_sign->argc; i++) {
    if (scheme_sign->argv[i] != node)
      continue;

    MuonBoundType *result;
    if ((result = muon_bound_type(inductor->engine, 1, i)) == NULL)
      return NULL;
    return &result->as_type;
  }
  __builtin_unreachable();
}

MUON_HINT(nonnull) static MuonType *scheme_sign_return(
    Inductor *inductor, MuonSchemeSign *sign) {
  MuonEngine *engine = inductor->engine;
  MuonType *join = &as_engine(engine)->bottom_type->as_type;
  MuonType *meet = &as_engine(engine)->object_type->as_type;
  MuonType *matter = sign_result(inductor, sign->matter);

  struct MuonSchemeType *allocation;
  if ((allocation = scheme_type_allocate(engine, sign->argc)) == NULL)
    return NULL;

  allocation->matter = matter;
  for (size_t i = 0; i < sign->argc; i++) {
    MuonBinder argument = {sign->argv[i]->name, join, meet};
    allocation->argv[i] = argument;
  }

  MuonSchemeType *result;
  if ((result = scheme_type_activate(allocation)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *vector_sign_return(
    Inductor *inductor, MuonVectorSign *sign) {
  MuonType *matter = sign_result(inductor, sign->matter);

  MuonCoreType *result;
  if ((result = muon_vector_type(inductor->engine, matter)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *coercion_stmt_return(
    Inductor *inductor, MuonCoercionStmt *stmt) {
  MuonType *source = sign_result(inductor, stmt->source);
  MuonType *target = sign_result(inductor, stmt->target);

  MuonCoreType *lambda_type;
  if ((lambda_type = muon_lambda_type(inductor->engine, source, target))
      == NULL)
    return NULL;

  // TODO: ensure that this isn't tautological
  if (coerce_expr(inductor, stmt->expr, &lambda_type->as_type) == NULL)
    return NULL;

  MuonCoreType *source_core_type = muon_type_cast(source, source_core_type);
  assert(source_core_type != NULL);
  MuonCoreType *target_core_type = muon_type_cast(target, target_core_type);
  assert(target_core_type != NULL);

  return &lambda_type->as_type;
}

MUON_HINT(nonnull) static MuonType *datatype_option_return(
    Inductor *inductor, MuonDatatypeOption *option) {
  MuonCore *core = inductor->datatype_core;
  assert(core != NULL);

  MuonCoreType *result;
  if ((result = muon_core_type(inductor->engine, core, NULL)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonNode *datatype_stmt_continue(
    Inductor *inductor, MuonNode *node, MuonDatatypeStmt *next) {
  MuonCustomCore *core;
  if ((core = mu_simple_core(inductor->engine, next->name)) == NULL)
    return NULL;
  inductor->datatype_core = &core->as_core;

  return node_continue(node, &next->as_node);
}

MUON_HINT(nonnull) static MuonType *datatype_stmt_return(
    Inductor *inductor, MuonDatatypeStmt *stmt) {
  // TODO: No arguments supported for now
  MuonCore *core = inductor->datatype_core;
  MuonCoreType *result;
  if ((result = muon_core_type(inductor->engine, core, NULL)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *define_stmt_return(
    Inductor *inductor, MuonDefineStmt *stmt) {
  // A name can be referenced in a sibling of the scope its expression's type
  // came from, so its type is in the open scheme, where it's defined
  MuonImplicitType *result;
  if ((result = muon_implicit_type(inductor->engine, inductor->rank)) == NULL)
    return NULL;
  if (coerce_expr(inductor, stmt->expr, &result->as_type) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *record_view_return(
    Inductor *inductor, MuonRecordView *view) {
  MuonEngine *engine = inductor->engine;

  struct MuonRecordCore *core_allocation;
  if ((core_allocation = record_core_allocate(engine, view->argc)) == NULL)
    return NULL;

  for (size_t i = 0; i < view->argc; i++)
    core_allocation->argv[i] = view->argv[i]->name;
  // TODO: check for duplicates

  MuonRecordCore *core;
  if (rare((core = record_core_activate(core_allocation)) == NULL))
    return NULL;

  struct MuonCoreType *type_allocation;
  if ((type_allocation = core_type_allocate(inductor->engine, &core->as_core))
      == NULL)
    return NULL;

  for (size_t i = 0; i < view->argc; i++)
    type_allocation->argv[i] = node_result(inductor, &view->argv[i]->as_node);

  MuonCoreType *result;
  if (rare((result = core_type_activate(type_allocation)) == NULL))
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *variable_view_return(
    Inductor *inductor, MuonVariableView *view) {
  MuonImplicitType *result;
  if ((result = muon_implicit_type(inductor->engine, inductor->rank)) == NULL)
    return NULL;
  return &result->as_type;
}

MUON_HINT(nonnull) static MuonType *expr_member_return(
    Inductor *inductor, MuonExprMember *member) {
  return expr_result(inductor, member->expr);
}

MUON_HINT(nonnull) static MuonType *sign_member_return(
    Inductor *inductor, MuonSignMember *member) {
  return sign_result(inductor, member->sign);
}

MUON_HINT(nonnull) static MuonType *view_member_return(
    Inductor *inductor, MuonViewMember *member) {
  return view_result(inductor, member->view);
}

MUON_HINT(nonnull) static MuonType *script_return(
    Inductor *inductor, MuonScript *script) {
  // TODO: this is nonsense
  MuonCoreType *result;
  if ((result = muon_integer_type(inductor->engine)) == NULL)
    return NULL;
  return &result->as_type;
}

static MuonNode *on_continue(
    Inductor *inductor, MuonNode *node, MuonNode *next) {
  switch ON_ABSTRACT_NODE(node) {
    case IS_CONCRETE_NODE(MuonSchemeExpr *scheme_expr)
      if (scheme_expr_next(inductor, scheme_expr, next) == NULL)
        return NULL;
      break;

    default:
      break;
  }

  switch ON_ABSTRACT_NODE(next) {
    case IS_CONCRETE_NODE(MuonDatatypeStmt *datatype_stmt)
      return datatype_stmt_continue(inductor, node, datatype_stmt);

    default:
      break;
  }

  return node_continue(node, next);
}

static MuonType *on_return(Inductor *inductor, MuonNode *node) {
  switch ON_ABSTRACT_TYPE(node) {
#define MUON_EMIT(Title, lower, UPPER) \
    case MUON_##UPPER##_NODE: \
      return lower##_return(inductor, (Muon##Title *) node);
    MUON_EACH_NODE_STEM(MUON_EMIT)
#undef MUON_EMIT
  }
  __builtin_unreachable();
}
