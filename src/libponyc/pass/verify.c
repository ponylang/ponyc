#include "verify.h"
#include "refer.h"
#include "traits.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/compattype.h"
#include "../type/lookup.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../verify/verify_call.h"
#include "../verify/verify_control.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../expr/lambda.h"
#include "../verify/fun.h"
#include "../verify/type.h"
#include "expr.h"
#include "../ast/ast.h"
#include "ponyassert.h"
#include <string.h>


static bool verify_assign_lvalue(pass_opt_t* opt, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_FLETREF:
    {
      AST_GET_CHILDREN(ast, left, right);

      if(ast_id(left) != TK_THIS)
      {
        ast_error(opt->check.errors, ast, "can't reassign to a let field");
        return false;
      }

      if(frame_loop_part(&opt->check) != NULL)
      {
        ast_error(opt->check.errors, ast,
          "can't assign to a let field in a loop");
        return false;
      }

      break;
    }

    case TK_EMBEDREF:
    {
      AST_GET_CHILDREN(ast, left, right);

      if(ast_id(left) != TK_THIS)
      {
        ast_error(opt->check.errors, ast, "can't assign to an embed field");
        return false;
      }

      if(frame_loop_part(&opt->check) != NULL)
      {
        ast_error(opt->check.errors, ast,
          "can't assign to an embed field in a loop");
        return false;
      }

      break;
    }

    case TK_TUPLEELEMREF:
    {
      ast_error(opt->check.errors, ast,
        "can't assign to an element of a tuple");
      return false;
    }

    case TK_TUPLE:
    {
      // Verify every lvalue in the tuple.
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        if(!verify_assign_lvalue(opt, child))
          return false;

        child = ast_sibling(child);
      }

      break;
    }

    case TK_SEQ:
    {
      // This is used because the elements of a tuple are sequences,
      // each sequence containing a single child.
      ast_t* child = ast_child(ast);
      pony_assert(ast_sibling(child) == NULL);

      return verify_assign_lvalue(opt, child);
    }

    default: {}
  }

  return true;
}

static size_t funref_hash(ast_t* key)
{
  return ponyint_hash_ptr(key);
}

static bool funref_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

DECLARE_HASHMAP(consume_funs, consume_funs_t, ast_t);

DEFINE_HASHMAP(consume_funs, consume_funs_t, ast_t, funref_hash,
  funref_cmp, NULL);

static ast_t* nominal_type_def(ast_t* type)
{
  while(type != NULL)
  {
    switch(ast_id(type))
    {
      case TK_NOMINAL:
        return (ast_t*)ast_data(type);

      case TK_ARROW:
        type = ast_childidx(type, 1);
        break;

      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(type);
        if(unfolded == NULL)
          return NULL;

        ast_t* def = nominal_type_def(unfolded);
        ast_free_unattached(unfolded);
        return def;
      }

      case TK_TYPEPARAMREF:
        type = typeparam_constraint(type);
        break;

      default:
        return NULL;
    }
  }

  return NULL;
}

typedef struct consume_field_ctx_t
{
  ast_t* consume_ast;
  ast_t* consumed_field_ast;
  ast_t* consumed_type_def;
  const char* consumed_field_name;
  ast_t* first_parent_fvar;
  ast_t* consumed_root;
} consume_field_ctx_t;

static void consumed_field_ancestors(ast_t* consumed_field_ast,
  ast_t** first_parent_fvar, ast_t** consumed_root)
{
  *first_parent_fvar = NULL;
  *consumed_root = NULL;

  ast_t* ancestor = ast_child(consumed_field_ast);
  while(ancestor != NULL)
  {
    switch(ast_id(ancestor))
    {
      case TK_FVARREF:
        if(*first_parent_fvar == NULL)
          *first_parent_fvar = ancestor;
        ancestor = ast_child(ancestor);
        break;

      case TK_FLETREF:
      case TK_EMBEDREF:
      case TK_TUPLEELEMREF:
        ancestor = ast_child(ancestor);
        break;

      case TK_VARREF:
      case TK_LETREF:
      case TK_PARAMREF:
      case TK_THIS:
        *consumed_root = ancestor;
        return;

      default:
        return;
    }
  }
}

static bool is_consumed_field_parent_fvar(const consume_field_ctx_t* ctx,
  ast_t* target_fvar)
{
  pony_assert(ast_id(target_fvar) == TK_FVARREF);

  if(ctx->first_parent_fvar == NULL)
    return false;

  const char* target_name = ast_name(ast_sibling(ast_child(target_fvar)));
  ast_t* target_type_def = NULL;
  bool resolved_target = false;

  ast_t* ancestor = ctx->first_parent_fvar;
  while(ancestor != NULL)
  {
    switch(ast_id(ancestor))
    {
      case TK_FVARREF:
      {
        const char* ancestor_name = ast_name(ast_sibling(ast_child(ancestor)));

        if(ancestor_name == target_name)
        {
          if(!resolved_target)
          {
            target_type_def = nominal_type_def(
              ast_type(ast_child(target_fvar)));
            if(target_type_def == NULL)
              return true;
            resolved_target = true;
          }

          ast_t* ancestor_type_def =
            nominal_type_def(ast_type(ast_child(ancestor)));

          if((ancestor_type_def == NULL) ||
            (ancestor_type_def == target_type_def))
            return true;
        }

        ancestor = ast_child(ancestor);
        break;
      }

      case TK_FLETREF:
      case TK_EMBEDREF:
      case TK_TUPLEELEMREF:
        ancestor = ast_child(ancestor);
        break;

      default:
        return false;
    }
  }

  return false;
}

static bool same_local_field_path(ast_t* a, ast_t* b)
{
  if((a == NULL) || (b == NULL) || (ast_id(a) != ast_id(b)))
    return false;

  switch(ast_id(a))
  {
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      const char* a_name = ast_name(ast_sibling(ast_child(a)));
      const char* b_name = ast_name(ast_sibling(ast_child(b)));

      if(a_name != b_name)
        return false;

      return same_local_field_path(ast_child(a), ast_child(b));
    }

    case TK_TUPLEELEMREF:
    {
      if(lexint_cmp(ast_int(ast_sibling(ast_child(a))),
        ast_int(ast_sibling(ast_child(b)))) != 0)
        return false;

      return same_local_field_path(ast_child(a), ast_child(b));
    }

    // Both nodes belong to the enclosing function, so `TK_THIS` refers to
    // the same receiver.
    case TK_THIS:
      return true;

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      return (ast_data(a) != NULL) && (ast_data(a) == ast_data(b));

    default:
      return false;
  }
}

static bool is_consumed_field_root(const consume_field_ctx_t* ctx,
  ast_t* node, bool in_callee)
{
  pony_assert(ctx->consumed_root != NULL);

  if(in_callee || (ast_id(node) != ast_id(ctx->consumed_root)))
    return false;

  if(ast_id(node) == TK_THIS)
    return true;

  return (ast_data(node) != NULL) &&
    (ast_data(node) == ast_data(ctx->consumed_root));
}

static bool verify_assign_targets_not_parent(pass_opt_t* opt, ast_t* lhs,
  const consume_field_ctx_t* ctx, bool in_callee)
{
  while((lhs != NULL) && (ast_id(lhs) == TK_SEQ))
    lhs = ast_child(lhs);

  if(lhs == NULL)
    return true;

  if(ast_id(lhs) == TK_TUPLE)
  {
    for(ast_t* child = ast_child(lhs); child != NULL;
      child = ast_sibling(child))
    {
      if(!verify_assign_targets_not_parent(opt, child, ctx, in_callee))
        return false;
    }

    return true;
  }

  bool is_parent = false;

  if(ast_id(lhs) == TK_FVARREF)
    is_parent = is_consumed_field_parent_fvar(ctx, lhs);
  else if(ast_id(lhs) == TK_VARREF)
    is_parent = is_consumed_field_root(ctx, lhs, in_callee);

  if(is_parent)
  {
    ast_error(opt->check.errors, lhs,
      "Cannot reassign parent object of a consumed field before the field"
      " is reassigned.");
    return false;
  }

  return true;
}

static bool verify_fun_field_not_referenced(pass_opt_t* opt, ast_t* ast,
  const consume_field_ctx_t* ctx, bool in_callee,
  consume_funs_t* consume_funs_map);

static void consume_funs_copy_into(consume_funs_t* dst, consume_funs_t* src)
{
  size_t i = HASHMAP_BEGIN;
  ast_t* fn;

  while((fn = consume_funs_next(src, &i)) != NULL)
    consume_funs_put(dst, fn);
}

static void report_unresolved_method(pass_opt_t* opt, ast_t* call_ast,
  const char* method_name)
{
  ast_error(opt->check.errors, call_ast,
    "internal error: the method '%s' referred to here does not resolve on "
    "its receiver", method_name);
}

static bool is_method_member_in_type(pass_opt_t* opt, ast_t* receiver,
  ast_t* member, const char* method_name)
{
  deferred_reification_t* probe = lookup_try(opt, receiver, member,
    method_name, true);

  if(probe == NULL)
    return false;

  token_id id = ast_id(probe->ast);
  deferred_reify_free(probe);

  return (id != TK_FVAR) && (id != TK_FLET) && (id != TK_EMBED);
}

static bool verify_method_field_not_referenced(pass_opt_t* opt,
  ast_t* call_ast, ast_t* fun_def, const consume_field_ctx_t* ctx,
  consume_funs_t* consume_funs_map)
{
  pony_assert(ast_id(fun_def) == TK_FUN || ast_id(fun_def) == TK_BE ||
    ast_id(fun_def) == TK_NEW);

  ast_t* entity = method_entity(fun_def);
  pony_assert(entity != NULL);
  token_id entity_type = ast_id(entity);

  if((entity_type == TK_TRAIT) || (entity_type == TK_INTERFACE))
  {
    ast_error(opt->check.errors, call_ast,
      "Cannot call functions on traits or interfaces after"
      " field consume or in any function called.");
    return false;
  }

  // Behavior and constructor calls on concrete actors run asynchronously and
  // cannot read the consumed field before reassignment. A trait or interface
  // `be` or constructor can be implemented synchronously by a class, so
  // traits/interfaces are rejected above.
  if((ast_id(fun_def) == TK_BE) ||
    ((ast_id(fun_def) == TK_NEW) && (entity_type == TK_ACTOR)))
    return true;

  size_t index = HASHMAP_UNKNOWN;
  ast_t* fref = consume_funs_get(consume_funs_map, fun_def, &index);

  if(fref == NULL)
  {
    consume_funs_putindex(consume_funs_map, fun_def, index);

    // TODO: open question, print full function call tree?
    if(!verify_fun_field_not_referenced(opt, fun_def, ctx, true,
      consume_funs_map))
      return false;
  }

  return true;
}

static bool verify_receiver_type_field_not_referenced(pass_opt_t* opt,
  ast_t* call_ast, ast_t* receiver, ast_t* receiver_type,
  const char* method_name, const consume_field_ctx_t* ctx,
  consume_funs_t* consume_funs_map)
{
  switch(ast_id(receiver_type))
  {
    case TK_UNIONTYPE:
    {
      for(ast_t* member = ast_child(receiver_type); member != NULL;
        member = ast_sibling(member))
      {
        if(!verify_receiver_type_field_not_referenced(opt, call_ast, receiver,
          member, method_name, ctx, consume_funs_map))
          return false;
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      ast_t* first_match = NULL;
      size_t match_count = 0;

      for(ast_t* member = ast_child(receiver_type); member != NULL;
        member = ast_sibling(member))
      {
        if(is_method_member_in_type(opt, receiver, member, method_name))
        {
          if(first_match == NULL)
            first_match = member;
          match_count++;
        }
      }

      if(match_count == 0)
      {
        report_unresolved_method(opt, call_ast, method_name);
        return false;
      }

      if(match_count == 1)
      {
        return verify_receiver_type_field_not_referenced(opt, call_ast,
          receiver, first_match, method_name, ctx, consume_funs_map);
      }

      // Any runtime receiver of an intersection satisfies every member, so one
      // safe member suffices. Isolate errors and visited functions per trial
      // because a failed check leaves functions in the visited set.
      for(ast_t* member = ast_child(receiver_type); member != NULL;
        member = ast_sibling(member))
      {
        if(!is_method_member_in_type(opt, receiver, member, method_name))
          continue;

        consume_funs_t trial_map;
        memset(&trial_map, 0, sizeof(consume_funs_t));
        consume_funs_copy_into(&trial_map, consume_funs_map);

        errors_t* saved_errors = opt->check.errors;
        errors_t* trial_errors = errors_alloc();
        opt->check.errors = trial_errors;

        bool ok = verify_receiver_type_field_not_referenced(opt, call_ast,
          receiver, member, method_name, ctx, &trial_map);

        opt->check.errors = saved_errors;
        errors_free(trial_errors);

        if(ok)
        {
          consume_funs_copy_into(consume_funs_map, &trial_map);
          consume_funs_destroy(&trial_map);
          return true;
        }

        consume_funs_destroy(&trial_map);
      }

      // Every matching member failed; re-run the first to report its errors.
      return verify_receiver_type_field_not_referenced(opt, call_ast,
        receiver, first_match, method_name, ctx, consume_funs_map);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(receiver_type);

      if(unfolded == NULL)
      {
        report_unresolved_method(opt, call_ast, method_name);
        return false;
      }

      bool ok = verify_receiver_type_field_not_referenced(opt, call_ast,
        receiver, unfolded, method_name, ctx, consume_funs_map);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return verify_receiver_type_field_not_referenced(opt, call_ast, receiver,
        ast_childidx(receiver_type, 1), method_name, ctx, consume_funs_map);

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(receiver_type);

      if(constraint == NULL)
      {
        report_unresolved_method(opt, call_ast, method_name);
        return false;
      }

      return verify_receiver_type_field_not_referenced(opt, call_ast, receiver,
        constraint, method_name, ctx, consume_funs_map);
    }

    default:
    {
      deferred_reification_t* method_def = lookup_try(opt, receiver,
        receiver_type, method_name, true);

      if(method_def == NULL)
      {
        report_unresolved_method(opt, call_ast, method_name);
        return false;
      }

      ast_t* typeargs = (ast_id(ast_child(call_ast)) == ast_id(call_ast)) ?
        ast_childidx(call_ast, 1) : NULL;
      astlist_t* methods = lookup_reachable_methods(opt, method_def,
        typeargs);
      deferred_reify_free(method_def);
      bool ok = true;

      for(astlist_t* p = methods; ok && (p != NULL); p = astlist_next(p))
        ok = verify_method_field_not_referenced(opt, call_ast,
          astlist_data(p), ctx, consume_funs_map);

      astlist_free(methods);
      return ok;
    }
  }
}

// Verify skips a constructor receiver that is the consumed field (`f` or
// `this.f` in the function that consumes it). After the consume, the call is
// constructor shorthand, which uses only the field's type. Before the
// consume, it is an ordinary constructor call on a field that is still
// assigned. Codegen must not read a `this.f` constructor receiver
// (receiver_has_no_effects in codegen/gencall.c), or it reads the consumed
// field. In a called function, `f` is not the consumed binding, so
// `f.create()` there is an ordinary constructor call on the field's value.
// same_local_field_path treats any two `this` nodes as one receiver, so the
// `in_callee` check also keeps both nodes in one function.
static bool is_consumed_field_ctor_receiver(ast_t* receiver,
  const consume_field_ctx_t* ctx, bool in_callee)
{
  return !in_callee && (ast_id(receiver) == TK_FVARREF) &&
    (ast_id(ast_child(receiver)) == TK_THIS) &&
    same_local_field_path(receiver, ctx->consumed_field_ast);
}

static bool verify_fun_field_not_referenced(pass_opt_t* opt, ast_t* ast,
  const consume_field_ctx_t* ctx, bool in_callee,
  consume_funs_t* consume_funs_map)
{
  token_id ast_token = ast_id(ast);
  ast_t* parent = ast_parent(ast);

  // The reference inside a qualified one is checked with the qualified one,
  // which holds the type arguments.
  bool qualified_inner = (parent != NULL) && (ast_id(parent) == ast_token) &&
    (ast_child(parent) == ast);

  if(!qualified_inner &&
    ((ast_token == TK_FUNREF) || (ast_token == TK_NEWREF) ||
    (ast_token == TK_NEWBEREF) || (ast_token == TK_FUNCHAIN) ||
    (ast_token == TK_BEREF) || (ast_token == TK_BECHAIN)))
  {
    AST_GET_CHILDREN(ast, receiver, method);

    // Receiver might be wrapped in another reference/chain node
    // if the method had type parameters for qualification.
    if(ast_id(receiver) == ast_token)
      AST_GET_CHILDREN_NO_DECL(receiver, receiver, method);

    ast_t* recv_type = ast_type(receiver);
    ast_t* effective_recv_type = method_ref_effective_receiver_type(ast,
      recv_type, opt);
    bool ok = verify_receiver_type_field_not_referenced(opt, ast, receiver,
      effective_recv_type, ast_name(method), ctx, consume_funs_map);

    if(effective_recv_type != recv_type)
      ast_free_unattached(effective_recv_type);

    if(!ok)
      return false;

    // The method name and type arguments hold no expressions, so returning
    // here skips only the receiver.
    if(((ast_token == TK_NEWREF) || (ast_token == TK_NEWBEREF)) &&
      is_consumed_field_ctor_receiver(receiver, ctx, in_callee))
      return true;
  }
  else if(ast_token == TK_FVARREF)
  {
    const char* fname = ast_name(ast_sibling(ast_child(ast)));

    if(fname == ctx->consumed_field_name)
    {
      ast_t* ref_type_def = (ctx->consumed_type_def != NULL) ?
        nominal_type_def(ast_type(ast_child(ast))) : NULL;

      if((ctx->consumed_type_def == NULL) || (ref_type_def == NULL) ||
        (ctx->consumed_type_def == ref_type_def))
      {
        ast_error(opt->check.errors, ast,
          "Cannot reference consumed field or a field of the same type after"
          " consume or in any function called.");
        return false;
      }
    }
  }
  else if(ast_token == TK_CONSUME)
  {
    if(ast == ctx->consume_ast)
      return true;

    ast_t* cfield = ast_sibling(ast_child(ast));

    if(((ast_id(cfield) == TK_FVARREF) &&
        is_consumed_field_parent_fvar(ctx, cfield)) ||
      is_consumed_field_root(ctx, cfield, in_callee))
    {
      ast_error(opt->check.errors, ast, in_callee ?
        "Cannot consume parent object of a consumed field in function call"
        " tree." :
        "Cannot consume parent object of a consumed field before the field"
        " is reassigned.");
      return false;
    }
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if(!verify_fun_field_not_referenced(opt, child, ctx, in_callee,
      consume_funs_map))
      return false;

    child = ast_sibling(child);
  }

  // Check assignment targets after children so `parent = consume parent`
  // fails with the parent-consume error instead of the reassignment error.
  if((ast_token == TK_ASSIGN) &&
    !verify_assign_targets_not_parent(opt, ast_child(ast), ctx, in_callee))
    return false;

  return true;
}

static bool verify_assign_left_before_target(pass_opt_t* opt, ast_t* lhs,
  const consume_field_ctx_t* ctx, consume_funs_t* consume_funs_map,
  bool* found_target)
{
  if(*found_target)
    return true;

  while((lhs != NULL) && (ast_id(lhs) == TK_SEQ))
    lhs = ast_child(lhs);

  if(lhs == NULL)
    return true;

  if(ast_id(lhs) == TK_TUPLE)
  {
    for(ast_t* child = ast_child(lhs); child != NULL;
      child = ast_sibling(child))
    {
      if(!verify_assign_left_before_target(opt, child, ctx, consume_funs_map,
        found_target))
        return false;

      if(*found_target)
        return true;
    }

    return true;
  }

  if(same_local_field_path(lhs, ctx->consumed_field_ast))
  {
    *found_target = true;
    return true;
  }

  if(!verify_assign_targets_not_parent(opt, lhs, ctx, false))
    return false;

  switch(ast_id(lhs))
  {
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      return verify_fun_field_not_referenced(opt, lhs, ctx, false,
        consume_funs_map);

    default:
      return true;
  }
}

static bool verify_consume_field_not_referenced(pass_opt_t* opt,
  ast_t* assign_ast, ast_t* ast)
{
  token_id tk = ast_id(ast);

  // pass/refer.c (check_assigned_same_expression) pairs each field consume
  // only with its nearest enclosing TK_ASSIGN that isn't a moved-subexpression
  // assignment; if that changes, stopping at a nested TK_ASSIGN skips
  // verifying the consume. Synthetic assignments inside a
  // LITERAL_FIELDS_ANNOTATION sequence wrap field initialisers and lambda
  // captures after refer, so keep walking through them to avoid missing
  // references to a consumed outer field in later initialisers. Keep walking
  // through moved-subexpression assignments too, because a field consume
  // inside one pairs with assign_ast.
  if((ast != assign_ast) && (tk == TK_ASSIGN))
  {
    ast_t* parent = ast_parent(ast);

    if(((parent == NULL) ||
      !ast_has_annotation(parent, LITERAL_FIELDS_ANNOTATION, opt->strtab)) &&
      !refer_is_moved_subexpr_assign(opt, ast))
      return true;
  }

  if(tk == TK_CONSUME)
  {
    ast_t* cfield = ast_sibling(ast_child(ast));
    bool is_literal_field_var = (ast_id(cfield) == TK_VARREF) &&
      (literal_field_for_decl(opt, (ast_t*)ast_data(cfield)) != NULL);

    // Skip synthetic constructor arguments (`$0.create(consume f)`) emitted by
    // expr_object; they are not user consumes of an earlier literal field.
    if(is_literal_field_var && (ast_parent(ast) != NULL) &&
      ast_has_annotation(ast_parent(ast), LITERAL_FIELD_BINDING_ANNOTATION,
        opt->strtab))
      return true;

    if((ast_id(cfield) != TK_FVARREF) && !is_literal_field_var)
      return true;

    ast_t* assign_branch = ast;
    ast_t* parent = ast_parent(assign_branch);

    while(parent != assign_ast)
    {
      assign_branch = parent;
      parent = ast_parent(assign_branch);
    }

    ast_t* assign_left = ast_child(assign_ast);

    if(assign_branch != ast_sibling(assign_left))
    {
      ast_error(opt->check.errors, ast,
        "Cannot consume a field on the left-hand side of an assignment.");
      return false;
    }

    // Lowered literal var fields have no receiver object yet and cannot be
    // aliased via method calls; PASS_REFER already rejects post-consume reads.
    if(is_literal_field_var)
      return true;

    consume_field_ctx_t ctx;
    ctx.consume_ast = ast;
    ctx.consumed_field_ast = cfield;
    ctx.consumed_type_def = nominal_type_def(ast_type(ast_child(cfield)));
    ctx.consumed_field_name = ast_name(ast_sibling(ast_child(cfield)));
    consumed_field_ancestors(cfield, &ctx.first_parent_fvar,
      &ctx.consumed_root);

    if(ctx.consumed_root == NULL)
    {
      ast_error(opt->check.errors, ast,
        "Cannot consume a field not reached from a local, parameter,"
        " or 'this'.");
      return false;
    }

    consume_funs_t consume_funs_map;
    memset(&consume_funs_map, 0, sizeof(consume_funs_t));

    bool ok = verify_fun_field_not_referenced(opt, assign_branch, &ctx, false,
      &consume_funs_map);

    // Tuple assignments evaluate left-hand side targets left-to-right after
    // the right-hand side, so targets preceding the consumed field run while
    // that field is still consumed.
    if(ok)
    {
      bool found_target = false;
      ok = verify_assign_left_before_target(opt, assign_left, &ctx,
        &consume_funs_map, &found_target);

      if(ok && !found_target)
      {
        ast_error(opt->check.errors, assign_left,
          "Consumed field must be reassigned on the left-hand side of the"
          " assignment.");
        ok = false;
      }
    }

    consume_funs_destroy(&consume_funs_map);

    if(!ok)
    {
      ast_error_continue(opt->check.errors, ctx.consume_ast,
        "field consumed here");
      return false;
    }

    return true;
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if(!verify_consume_field_not_referenced(opt, assign_ast, child))
      return false;

    child = ast_sibling(child);
  }

  return true;
}

// pass/refer.c (no_field_consumed_at_return) relies on this rejecting each
// error exit that leaves a field consumed: relaxing it lets a later return
// leave the field consumed.
static bool verify_reassign_consumed(pass_opt_t* opt, ast_t* ast)
{
  uint32_t ast_flags = ast_checkflag(ast,
    AST_FLAG_CAN_ERROR | AST_FLAG_CNSM_REASGN | AST_FLAG_FCNSM_REASGN);

  if(!(ast_flags & (AST_FLAG_CNSM_REASGN | AST_FLAG_FCNSM_REASGN)))
    return true;

  if((ast_flags & (AST_FLAG_CAN_ERROR | AST_FLAG_FCNSM_REASGN)) ==
    (AST_FLAG_CAN_ERROR | AST_FLAG_FCNSM_REASGN))
  {
    ast_error(opt->check.errors, ast,
      "can't reassign to a consumed field in an expression if there is a partial"
      " call involved");
    return false;
  }
  else if(ast_flags & AST_FLAG_FCNSM_REASGN)
  {
    // No field consume pairs with a moved-subexpression assignment, because
    // its target is a hidden local. The walk from the enclosing paired
    // assignment covers its subtree.
    if(!refer_is_moved_subexpr_assign(opt, ast) &&
      !verify_consume_field_not_referenced(opt, ast, ast))
      return false;
  }
  else if(((ast_flags & (AST_FLAG_CAN_ERROR | AST_FLAG_CNSM_REASGN)) ==
    (AST_FLAG_CAN_ERROR | AST_FLAG_CNSM_REASGN))
    && refer_try_reassign_restricted(&opt->check))
  {
    ast_error(opt->check.errors, ast,
      "can't reassign to a consumed identifier in a try expression if there is a"
      " partial call involved");
    return false;
  }

  return true;
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
static bool verify_assign(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_ASSIGN);
  AST_GET_CHILDREN(ast, left, right);
  ast_inheritflags(ast);

  if(!verify_assign_lvalue(opt, left))
    return false;

  if(!verify_reassign_consumed(opt, ast))
    return false;

  return true;
}

static ast_t* concrete_nominal_def(ast_t* type, ast_t** to_free);

// Whether the call constructs a new object or actor. A primitive's
// constructor returns the one instance, so it is not creating anything.
// A Pointer or NullablePointer constructor returns an address and creates no
// object, and identity on those types compares addresses, so the comparison
// can be true.
// The entity comes from the call's type through concrete_nominal_def,
// not from the callee's receiver, which may be a value, a wrapper
// carrying type arguments, or a type reference to an alias or a type
// parameter.
static bool is_creating_object(ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CALL);

  // Only constructor calls are relevant. Any other call's type is the
  // method's return type, which could also be a class.
  ast_t* callee = ast_child(ast);
  if((ast_id(callee) != TK_NEWREF) && (ast_id(callee) != TK_NEWBEREF))
    return false;

  ast_t* to_free;
  ast_t* def = concrete_nominal_def(ast_type(ast), &to_free);

  // When the type does not resolve to a single entity (e.g. a type
  // parameter), treat it as creating an object: the constraint does not
  // determine whether the argument is a primitive.
  bool creating = true;

  if(def != NULL)
  {
    // A type outside builtin can't have either of these names, so the name
    // alone identifies the two types.
    const char* name = ast_name(ast_child(def));
    creating = (ast_id(def) != TK_PRIMITIVE) &&
      (strcmp(name, "Pointer") != 0) &&
      (strcmp(name, "NullablePointer") != 0);
  }

  if(to_free != NULL)
    ast_free_unattached(to_free);

  return creating;
}

static bool verify_is_comparand(pass_opt_t* opt, ast_t* ast)
{
  ast_t* type;
  switch(ast_id(ast))
  {
    case TK_SEQ:
      type = ast_child(ast);
      while(type != NULL)
      {
        if(ast_sibling(type) == NULL)
          return verify_is_comparand(opt, type);
        type = ast_sibling(type);
      }
      return true;
    case TK_TUPLE:
      type = ast_child(ast);
      while(type != NULL)
      {
        if (!verify_is_comparand(opt, type))
          return false;
        type = ast_sibling(type);
      }
      return true;
    case TK_CALL:
      if(is_creating_object(ast))
      {
        ast_error(opt->check.errors, ast, "identity comparison with a new object"
        " will always be false");
        return false;
      }
      return true;
    default:
      return true;
  }
}

// If `type` resolves to a singular concrete nominal entity (TK_CLASS, TK_ACTOR,
// TK_PRIMITIVE, or TK_STRUCT), returns the entity definition pointer. Returns
// NULL for anything else (unions, intersections, tuples, type parameters,
// this-types, trait/interface nominals, or unresolvable aliases).
//
// Unwraps TK_TYPEALIASREF and TK_ARROW transitively. If an unfolded alias is
// allocated, it is written to *to_free so the caller can release it with
// ast_free_unattached after using the returned pointer.
static ast_t* concrete_nominal_def(ast_t* type, ast_t** to_free)
{
  *to_free = NULL;

  while(type != NULL)
  {
    switch(ast_id(type))
    {
      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(type);
        if(unfolded == NULL)
          return NULL;
        if(*to_free != NULL)
          ast_free_unattached(*to_free);
        *to_free = unfolded;
        type = unfolded;
        continue;
      }

      case TK_ARROW:
        type = ast_childidx(type, 1);
        continue;

      case TK_NOMINAL:
      {
        ast_t* def = (ast_t*)ast_data(type);
        if(def == NULL)
          return NULL;

        switch(ast_id(def))
        {
          case TK_CLASS:
          case TK_ACTOR:
          case TK_PRIMITIVE:
          case TK_STRUCT:
            return def;

          default:
            return NULL;
        }
      }

      default:
        return NULL;
    }
  }

  return NULL;
}

// Identity comparison between two distinct concrete entity types can never be
// true: a value of class C is never the same object as a value of class D, and
// likewise for any pair drawn from {class, actor, primitive, struct}. Reject
// such comparisons at compile time.
//
// Scope is deliberately narrow:
//  - Only fires when both operand types reduce to a single TK_NOMINAL bound
//    to a concrete entity definition.
//  - Distinct reifications of the same generic class (Array[U64] vs
//    Array[U32]) share a root entity definition pointer and are NOT flagged.
//  - Unions, intersections, tuples, type parameters, and trait/interface
//    operands are skipped to avoid "action at a distance" — a future code
//    change to a structural type set could legitimately make today's
//    comparison meaningful.
static bool verify_not_disjoint_concrete(pass_opt_t* opt, ast_t* ast,
  ast_t* left, ast_t* right)
{
  ast_t* l_type = ast_type(left);
  ast_t* r_type = ast_type(right);

  pony_assert(l_type != NULL);
  pony_assert(r_type != NULL);

  // Defensive early-return in release builds where pony_assert elides.
  if((l_type == NULL) || (r_type == NULL))
    return true;

  ast_t* l_free = NULL;
  ast_t* r_free = NULL;
  ast_t* l_def = concrete_nominal_def(l_type, &l_free);
  ast_t* r_def = concrete_nominal_def(r_type, &r_free);

  bool ok = true;

  if((l_def != NULL) && (r_def != NULL) && (l_def != r_def))
  {
    ast_error(opt->check.errors, ast,
      "identity comparison between disjoint concrete types %s and %s will"
      " always be false",
      ast_print_type(l_type, opt->strtab), ast_print_type(r_type, opt->strtab));
    ok = false;
  }

  if(l_free != NULL)
    ast_free_unattached(l_free);
  if(r_free != NULL)
    ast_free_unattached(r_free);

  return ok;
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
static bool verify_is(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_IS) || (ast_id(ast) == TK_ISNT));
  AST_GET_CHILDREN(ast, left, right);
  ast_inheritflags(ast);

  // verify_is_comparand uses && short-circuit: if `right` triggers the
  // "identity comparison with a new object" error, `left` is not checked,
  // and verify_not_disjoint_concrete below is not reached. This avoids
  // double-reporting on a single expression. Do not split or reorder these
  // calls without preserving that property.
  if(!(verify_is_comparand(opt, right) && verify_is_comparand(opt, left)))
    return false;

  return verify_not_disjoint_concrete(opt, ast, left, right);
}

// Visit `astp` to record on each expression whether it can raise an error or
// send a message, reporting nothing: its errors belong to the code it was
// checked as, where it is written.
static void verify_recording_flags(ast_t** astp, pass_opt_t* options)
{
  errors_t* errors = options->check.errors;
  bool flags_only = options->verify_flags_only;
  options->check.errors = errors_alloc();
  options->verify_flags_only = true;
  ast_visit(astp, pass_pre_verify, pass_verify, options, PASS_VERIFY);
  options->verify_flags_only = flags_only;
  errors_free(options->check.errors);
  options->check.errors = errors;
}

ast_result_t pass_pre_verify(ast_t** astp, pass_opt_t* options)
{
  if(ast_id(*astp) == TK_ARGORDER)
    return AST_IGNORE;

  // A provided method was checked in the trait it is written in. Only
  // the checks that depend on the type providing it report here, and their
  // errors note the method's provider. They don't fail this visit: ast_passes
  // stops after verify when the error count has grown.
  if(is_provided_method(*astp, options))
  {
    size_t before = errors_get_count(options->check.errors);
    verify_special_methods(options, *astp);
    verify_specialization_has_default(options, *astp);
    note_provided_errors(options->check.frame->type, *astp, before, options);

    // Verify also records on each expression of the body whether it can
    // raise an error or send a message, which the finaliser pass and code
    // generation read. Record that for this copy, and report nothing: its
    // errors are the trait's, reported where the body is written.
    ast_t* body = ast_childidx(*astp, 7);
    verify_recording_flags(&body, options);
    return AST_IGNORE;
  }

  // A default argument copied into a call was verified where it is written.
  // Errors found with the call's types are not errors of the default.
  if(!options->verify_flags_only && (ast_id(*astp) == TK_SEQ) &&
    ast_has_annotation(*astp, COPIED_DEFAULT_ANNOTATION, options->strtab))
  {
    verify_recording_flags(astp, options);
    return AST_IGNORE;
  }

  // In a provided body or a copied default, an iftype whose condition names
  // no type parameter runs one branch for these types; the flags record only
  // what that branch can do.
  if(options->verify_flags_only && (ast_id(*astp) == TK_IFTYPE_SET))
  {
    ast_t* taken = iftype_decided_branch(options, *astp);

    if(taken != NULL)
    {
      ast_t* left_control = ast_child(*astp);
      ast_t* visited = (taken == ast_childidx(left_control, 2)) ?
        left_control : taken;
      ast_visit(&visited, pass_pre_verify, pass_verify, options, PASS_VERIFY);
      ast_inheritflags(*astp);
      return AST_IGNORE;
    }
  }

  return AST_OK;
}

ast_result_t pass_verify(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;
  bool r = true;

#ifndef PONY_NDEBUG
  // A copy that verify only records flags for, such as a default argument
  // copied into a call, is checked where it is written.
  if(!options->verify_flags_only)
    typeparam_check_narrowings_in_scope(ast, options);
#endif

  // Each case records whether the node can raise an error or send a message
  // before any check that can fail: verify_assign, verify_is, verify_try and
  // the verify_*_call functions say so where they set the flags. When verify
  // only records flags (verify_flags_only), a failed check's error is
  // discarded and the walk goes on, and the flags must still be there.

  switch(ast_id(ast))
  {
    case TK_STRUCT:       r = verify_struct(options, ast); break;
    case TK_ASSIGN:       r = verify_assign(options, ast); break;
    case TK_INTERFACE:    r = verify_interface(options, ast); break;
    case TK_FUN:
    case TK_NEW:
    case TK_BE:           r = verify_fun(options, ast); break;
    case TK_METHODGROUP:  r = verify_methodgroup(options, ast); break;
    case TK_FUNREF:
    case TK_FUNCHAIN:
    case TK_NEWREF:       r = verify_function_call(options, ast); break;
    case TK_BEREF:
    case TK_BECHAIN:
    case TK_NEWBEREF:     r = verify_behaviour_call(options, ast); break;
    case TK_FFICALL:      r = verify_ffi_call(options, ast); break;
    case TK_PARAM:        r = verify_param(options, ast); break;
    case TK_TRY:
    case TK_TRY_NO_CHECK: r = verify_try(options, ast); break;
    case TK_DISPOSING_BLOCK:
                          r = verify_disposing_block(ast); break;
    case TK_ERROR:        ast_seterror(ast); break;
    case TK_IS:
    case TK_ISNT:         r = verify_is(options, ast); break;

    default:              ast_inheritflags(ast); break;
  }

  if(!r)
  {
    pony_assert(errors_get_count(options->check.errors) > 0);
    return AST_ERROR;
  }

  return AST_OK;
}
