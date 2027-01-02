#include "fun.h"
#include "verify_call.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../expr/match.h"
#include "../pass/expr.h"
#include "../pass/traits.h"
#include "../pkg/program.h"
#include "../reach/reach.h"
#include "../type/alias.h"
#include "../type/typealias.h"
#include "../type/cap.h"
#include "../type/compattype.h"
#include "../type/guard.h"
#include "../type/lookup.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// Maximum substituted instances checked in one runtime_override_defaults walk.
// Non-generic instances and instances with only program-declared type
// parameters do not count toward this limit.
#define MAX_RUNTIME_OVERRIDE_INSTANCES 500

typedef struct runtime_override_instance_t
{
  ast_t* method;
  deferred_reification_t* reify;
  struct runtime_override_instance_t* next;
} runtime_override_instance_t;

typedef struct runtime_override_ctx_t
{
  astlist_t* open_safe;
  astlist_t* open_failed;
  astlist_t* open_visited;
  runtime_override_instance_t* instances;
  size_t instance_count;
  guard_this_pool_t this_pool;
  bool in_open_check;
  bool report_errors;
} runtime_override_ctx_t;

static bool verify_calls_runtime_override(pass_opt_t* opt, ast_t* ast,
  deferred_reification_t* reify, runtime_override_ctx_t* ctx);

static bool find_runtime_override_instance(
  const runtime_override_ctx_t* ctx, ast_t* method,
  const deferred_reification_t* reify)
{
  for(runtime_override_instance_t* i = ctx->instances; i != NULL; i = i->next)
  {
    if((i->method == method) &&
      guard_typeargs_same(i->reify->type_typeargs, reify->type_typeargs) &&
      guard_typeargs_same(i->reify->method_typeargs, reify->method_typeargs))
      return true;
  }

  return false;
}

static bool check_open_runtime_override(pass_opt_t* opt, ast_t* method,
  runtime_override_ctx_t* ctx)
{
  astlist_t* saved_visited = ctx->open_visited;
  bool saved_open = ctx->in_open_check;
  bool saved_report = ctx->report_errors;
  ctx->open_visited = astlist_push(NULL, method);
  ctx->in_open_check = true;
  ctx->report_errors = false;

  bool ok = verify_calls_runtime_override(opt, method, NULL, ctx);

  astlist_free(ctx->open_visited);
  ctx->open_visited = saved_visited;
  ctx->in_open_check = saved_open;
  ctx->report_errors = saved_report;
  return ok;
}

static void rollback_runtime_override_instances(runtime_override_ctx_t* ctx,
  runtime_override_instance_t* saved_instances, size_t saved_count)
{
  while(ctx->instances != saved_instances)
  {
    runtime_override_instance_t* next = ctx->instances->next;
    deferred_reify_free(ctx->instances->reify);
    POOL_FREE(runtime_override_instance_t, ctx->instances);
    ctx->instances = next;
  }

  ctx->instance_count = saved_count;
}

static void rollback_open_visited(runtime_override_ctx_t* ctx,
  astlist_t* saved_visited)
{
  while(ctx->open_visited != saved_visited)
  {
    ast_t* unused;
    ctx->open_visited = astlist_pop(ctx->open_visited, &unused);
  }
}

static void runtime_override_ctx_destroy(runtime_override_ctx_t* ctx)
{
  astlist_free(ctx->open_safe);
  astlist_free(ctx->open_failed);
  astlist_free(ctx->open_visited);

  runtime_override_instance_t* i = ctx->instances;

  while(i != NULL)
  {
    runtime_override_instance_t* next = i->next;
    deferred_reify_free(i->reify);
    POOL_FREE(runtime_override_instance_t, i);
    i = next;
  }

  guard_this_pool_destroy(&ctx->this_pool);
}

// Checks every method a call on a receiver of `type` can run: each member of a
// union, at least one safe member of an intersection, and each iftype
// specialization the call can select along with the default when the call can
// reach it.
static bool verify_runtime_override_receiver(pass_opt_t* opt, ast_t* ast,
  ast_t* type, const char* name, ast_t* typeargs,
  deferred_reification_t* reify, runtime_override_ctx_t* ctx)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!verify_runtime_override_receiver(opt, ast, member, name, typeargs,
          reify, ctx))
          return false;
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      // Any runtime receiver of an intersection satisfies every member, so one
      // safe member suffices. Roll back speculative state on failure so later
      // members are not affected.
      ast_t* first_member = NULL;
      bool saved_report = ctx->report_errors;

      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!lookup_has_method(member, name))
          continue;

        if(first_member == NULL)
          first_member = member;

        runtime_override_instance_t* saved_instances = ctx->instances;
        size_t saved_count = ctx->instance_count;
        astlist_t* saved_visited = ctx->open_visited;
        ctx->report_errors = false;

        bool ok = verify_runtime_override_receiver(opt, ast, member, name,
          typeargs, reify, ctx);
        ctx->report_errors = saved_report;

        if(ok)
          return true;

        rollback_runtime_override_instances(ctx, saved_instances, saved_count);

        if(ctx->in_open_check)
          rollback_open_visited(ctx, saved_visited);
      }

      if(first_member != NULL)
      {
        if(ctx->report_errors)
          return verify_runtime_override_receiver(opt, ast, first_member, name,
            typeargs, reify, ctx);

        return false;
      }

      if(ctx->report_errors)
        ast_error(opt->check.errors, ast,
          "internal error: the method '%s' referred to here does not resolve "
          "on its receiver", name);

      return false;
    }

    case TK_ARROW:
      return verify_runtime_override_receiver(opt, ast, ast_childidx(type, 1),
        name, typeargs, reify, ctx);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        bool ok = verify_runtime_override_receiver(opt, ast, unfolded, name,
          typeargs, reify, ctx);
        ast_free_unattached(unfolded);
        return ok;
      }

      break;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);

      if(constraint != NULL)
        return verify_runtime_override_receiver(opt, ast, constraint, name,
          typeargs, reify, ctx);

      break;
    }

    default: {}
  }

  ast_t* r_type = ((reify != NULL) && (ast_id(type) == TK_NOMINAL) &&
    (ast_id(ast_childidx(type, 2)) == TK_TYPEARGS)) ?
    deferred_reify_keep_isects(reify, type, opt) : ast_dup(type);
  ast_t* r_typeargs = (typeargs != NULL) ?
    ((reify != NULL) ? deferred_reify_keep_isects(reify, typeargs, opt) :
      ast_dup(typeargs)) :
    NULL;
  bool isolated = guard_this_pool_isolate(&ctx->this_pool, &r_type,
    &r_typeargs, opt);

  if(!isolated)
    r_type = ast_dup(type);

  // Allow private access. The privacy check compares against Main's
  // package, but this walk follows calls into other packages' bodies, and
  // each body already passed the privacy check in its own package during
  // type checking.
  deferred_reification_t* method_def = lookup_try_default(opt, ast, r_type,
    name, true);

  if(method_def == NULL)
  {
    ast_free_unattached(r_type);
    ast_free_unattached(r_typeargs);

    if(ctx->report_errors)
      ast_error(opt->check.errors, ast,
        "internal error: the method '%s' referred to here does not resolve "
        "on its receiver", name);

    return false;
  }

  bool indeterminate = false;
  astlist_t* methods = isolated ?
    lookup_reachable_methods_ex(opt, method_def, r_typeargs, false,
      &indeterminate) :
    lookup_all_group_methods(method_def->ast);

  // Keep `this->` open inside fun box callees so distinct receiver
  // capabilities cannot alias one cached instance.
  ast_free_unattached(method_def->thistype);
  method_def->thistype = NULL;
  bool ok = true;

  for(astlist_t* p = methods; ok && (p != NULL); p = astlist_next(p))
  {
    ast_t* method_ast = astlist_data(p);
    ast_t* method_parent = ast_parent(method_ast);
    ast_t* method_entity = ast_parent(method_parent);

    if(ast_id(method_parent) == TK_METHODGROUP)
      method_entity = ast_parent(method_entity);

    if(ast_id(method_entity) != TK_PRIMITIVE)
    {
      if(ctx->report_errors)
        ast_error(opt->check.errors, ast,
          "the runtime_override_defaults method of the Main actor can only "
          "call functions on primitives");

      ok = false;
    }
    else if(ctx->in_open_check)
    {
      if(astlist_find(ctx->open_safe, method_ast) != NULL)
        continue;

      if(astlist_find(ctx->open_failed, method_ast) != NULL)
      {
        ok = false;
      }
      else if(astlist_find(ctx->open_visited, method_ast) == NULL)
      {
        // Calls can form a cycle: the body of the builtin `eq` is `this == y`,
        // which calls `eq`. Walk each method body only once, or the recursion
        // overflows the stack.
        ctx->open_visited = astlist_push(ctx->open_visited, method_ast);
        ok = verify_calls_runtime_override(opt, method_ast, NULL, ctx);
      }
    }
    else
    {
      if(astlist_find(ctx->open_safe, method_ast) != NULL)
        continue;

      if(astlist_find(ctx->open_failed, method_ast) == NULL)
      {
        if(check_open_runtime_override(opt, method_ast, ctx))
        {
          ctx->open_safe = astlist_push(ctx->open_safe, method_ast);
          continue;
        }

        ctx->open_failed = astlist_push(ctx->open_failed, method_ast);
      }

      if(!isolated)
      {
        if(ctx->report_errors)
          ast_error(opt->check.errors, ast,
            "could not verify call to '%s' in runtime_override_defaults", name);

        ok = false;
        break;
      }

      deferred_reification_t* child_reify = deferred_reify_dup_for(method_def,
        ast_childidx(method_ast, 2), r_typeargs, opt);

      if(find_runtime_override_instance(ctx, method_ast, child_reify))
      {
        deferred_reify_free(child_reify);
        continue;
      }

      bool limited =
        guard_this_pool_typeargs_limited(&ctx->this_pool,
          child_reify->type_typeargs) ||
        guard_this_pool_typeargs_limited(&ctx->this_pool,
          child_reify->method_typeargs);

      if(limited &&
        (((child_reify->type_typeargs != NULL) &&
          reach_typeargs_over_limit(child_reify->type_typeargs)) ||
        ((child_reify->method_typeargs != NULL) &&
          reach_typeargs_over_limit(child_reify->method_typeargs)) ||
        (ctx->instance_count >= MAX_RUNTIME_OVERRIDE_INSTANCES)))
      {
        deferred_reify_free(child_reify);

        if(ctx->report_errors)
          ast_error(opt->check.errors, ast,
            "could not verify call to '%s' in runtime_override_defaults", name);

        ok = false;
        break;
      }

      if(limited)
        ctx->instance_count++;

      runtime_override_instance_t* inst =
        POOL_ALLOC(runtime_override_instance_t);
      inst->method = method_ast;
      inst->reify = child_reify;
      inst->next = ctx->instances;
      ctx->instances = inst;
      ok = verify_calls_runtime_override(opt, method_ast, child_reify, ctx);
    }
  }

  if(ok && indeterminate)
  {
    if(ctx->report_errors)
      ast_error(opt->check.errors, ast,
        "could not determine which specialization of '%s' runs in "
        "runtime_override_defaults", name);

    ok = false;
  }

  astlist_free(methods);
  deferred_reify_free(method_def);
  ast_free_unattached(r_type);
  ast_free_unattached(r_typeargs);
  return ok;
}

typedef struct override_eq_ctx_t
{
  pass_opt_t* opt;
  deferred_reification_t* reify;
  runtime_override_ctx_t* ctx;
} override_eq_ctx_t;

static bool verify_runtime_override_eq(ast_t* pattern, void* arg)
{
  override_eq_ctx_t* c = (override_eq_ctx_t*)arg;
  return verify_runtime_override_receiver(c->opt, pattern, ast_type(pattern),
    stringtab(c->opt->strtab, "eq"), NULL, c->reify, c->ctx);
}

static bool verify_calls_runtime_override(pass_opt_t* opt, ast_t* ast,
  deferred_reification_t* reify, runtime_override_ctx_t* ctx)
{
  // Copied default arguments are checked on the callee's own TK_PARAMS,
  // unsubstituted first and substituted with the call's type arguments.
  if(ast_has_annotation(ast, COPIED_DEFAULT_ANNOTATION, opt->strtab))
    return true;

  token_id tk = ast_id(ast);

  if(tk == TK_IFTYPE_SET)
  {
    AST_GET_CHILDREN(ast, left_control, right);
    ast_t* left = ast_childidx(left_control, 2);
    iftype_eval_t eval = guard_eval_iftype_reified(left_control, reify, opt);

    if(eval == IFTYPE_TRUE)
      return verify_calls_runtime_override(opt, left, reify, ctx);

    if(eval == IFTYPE_FALSE)
      return verify_calls_runtime_override(opt, right, reify, ctx);

    bool ok = verify_calls_runtime_override(opt, left, reify, ctx) &&
      verify_calls_runtime_override(opt, right, reify, ctx);

    if(ok && (eval == IFTYPE_INDETERMINATE))
    {
      if(ctx->report_errors)
        ast_error(opt->check.errors, left_control,
          "could not determine which branch of this iftype runs in "
          "runtime_override_defaults");

      return false;
    }

    return ok;
  }

  if(tk == TK_CASE)
  {
    override_eq_ctx_t eq_ctx = {opt, reify, ctx};

    if(!visit_value_patterns(ast_child(ast), verify_runtime_override_eq,
      &eq_ctx))
      return false;
  }

  ast_t* parent = ast_parent(ast);

  // The reference inside a qualified one is checked with the qualified one,
  // which holds the type arguments.
  bool qualified_inner = (parent != NULL) && (ast_id(parent) == tk) &&
    (ast_child(parent) == ast);

  if(!qualified_inner &&
    ((tk == TK_NEWREF) || (tk == TK_NEWBEREF) ||
     (tk == TK_FUNREF) || (tk == TK_BEREF) ||
     (tk == TK_FUNCHAIN) || (tk == TK_BECHAIN)))
  {
    ast_t* receiver = ast_child(ast);
    ast_t* method = ast_sibling(receiver);
    ast_t* typeargs = NULL;

    if(ast_id(receiver) == ast_id(ast))
    {
      typeargs = method;
      AST_GET_CHILDREN_NO_DECL(receiver, receiver, method);
    }

    ast_t* recv_type = ast_type(receiver);
    ast_t* effective_recv_type = called_receiver_type(opt, ast, recv_type);
    bool ok = verify_runtime_override_receiver(opt, ast, effective_recv_type,
      ast_name(method), typeargs, reify, ctx);

    // A bare lambda is a pointer to a C function. As with addressof, check the
    // method here, wherever the pointer goes.
    const char* lambda_method = (ok && (tk == TK_NEWREF)) ?
      bare_lambda_method(effective_recv_type, opt) : NULL;

    if(lambda_method != NULL)
      ok = verify_runtime_override_receiver(opt, ast, effective_recv_type,
        lambda_method, NULL, reify, ctx);

    if(effective_recv_type != recv_type)
      ast_free_unattached(effective_recv_type);

    if(!ok)
      return false;
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if(!repeat_in_unreached_cond(ast, child) &&
      !verify_calls_runtime_override(opt, child, reify, ctx))
      return false;

    child = ast_sibling(child);
  }
  return true;
}

static bool verify_main_runtime_override_defaults(pass_opt_t* opt, ast_t* ast)
{
  if(ast_id(opt->check.frame->type) != TK_ACTOR)
    return true;

  ast_t* type_id = ast_child(opt->check.frame->type);

  if(strcmp(ast_name(type_id), "Main"))
    return true;

  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result, guard, can_error,
    body);
  ast_t* parent = ast_parent(ast);
  ast_t* type = ast_parent(parent);

  if(ast_id(parent) == TK_METHODGROUP)
    type = ast_parent(type);

  if(strcmp(ast_name(id), "runtime_override_defaults"))
    return true;

  bool ok = true;

  if(ast_id(ast) != TK_FUN)
  {
    ast_error(opt->check.errors, ast,
      "the runtime_override_defaults method of the Main actor must be a function");
    ok = false;
  }

  if(ast_id(typeparams) != TK_NONE)
  {
    ast_error(opt->check.errors, typeparams,
      "the runtime_override_defaults method of the Main actor must not take type parameters");
    ok = false;
  }

  if(ast_childcount(params) != 1)
  {
    if(ast_pos(params) == ast_pos(type))
      ast_error(opt->check.errors, params,
        "The Main actor must have a runtime_override_defaults method which takes only a "
        "single RuntimeOptions parameter");
    else
      ast_error(opt->check.errors, params,
        "the runtime_override_defaults method of the Main actor must take only a single "
        "RuntimeOptions parameter");
    ok = false;
  }

  ast_t* param = ast_child(params);

  if(param != NULL)
  {
    ast_t* p_type = ast_childidx(param, 1);

    if(!is_runtime_options(p_type))
    {
      ast_error(opt->check.errors, p_type, "must be of type RuntimeOptions");
      ok = false;
    }
  }

  if(!each_member_is(result, is_none))
  {
    ast_error(opt->check.errors, result,
      "the runtime_override_defaults method of the Main actor must return None");
    ok = false;
  }

  bool bare = ast_id(cap) == TK_AT;

  if(!bare)
  {
    ast_error(opt->check.errors, ast,
      "the runtime_override_defaults method of the Main actor must be a bare function");
    ok = false;
  }

  runtime_override_ctx_t ctx = { .report_errors = true };
  guard_this_pool_init(&ctx.this_pool, ast);

  // check to make sure no function calls on non-primitives
  if(!verify_calls_runtime_override(opt, body, NULL, &ctx))
  {
    ok = false;
  }

  runtime_override_ctx_destroy(&ctx);

  return ok;
}

static bool verify_main_create(pass_opt_t* opt, ast_t* ast)
{
  if(ast_id(opt->check.frame->type) != TK_ACTOR)
    return true;

  ast_t* type_id = ast_child(opt->check.frame->type);

  if(strcmp(ast_name(type_id), "Main"))
    return true;

  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result, guard, can_error);
  ast_t* mparent = ast_parent(ast);
  ast_t* type = ast_parent(mparent);

  if(ast_id(mparent) == TK_METHODGROUP)
    type = ast_parent(type);

  if(strcmp(ast_name(id), "create"))
    return true;

  bool ok = true;

  if(ast_id(ast) != TK_NEW)
  {
    ast_error(opt->check.errors, ast,
      "the create method of the Main actor must be a constructor");
    ok = false;
  }

  if(ast_id(typeparams) != TK_NONE)
  {
    ast_error(opt->check.errors, typeparams,
      "the create constructor of the Main actor must not take type parameters");
    ok = false;
  }

  if(ast_childcount(params) != 1)
  {
    if(ast_pos(params) == ast_pos(type))
      ast_error(opt->check.errors, params,
        "The Main actor must have a create constructor which takes only a "
        "single Env parameter");
    else
      ast_error(opt->check.errors, params,
        "the create constructor of the Main actor must take only a single Env "
        "parameter");
    ok = false;
  }

  ast_t* param = ast_child(params);

  if(param != NULL)
  {
    ast_t* p_type = ast_childidx(param, 1);

    if(!each_member_is(p_type, is_env))
    {
      ast_error(opt->check.errors, p_type, "must be of type Env");
      ok = false;
    }
  }

  return ok;
}

static bool verify_primitive_init(pass_opt_t* opt, ast_t* ast)
{
  if(ast_id(opt->check.frame->type) != TK_PRIMITIVE)
    return true;

  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result, guard, can_error);

  if(strcmp(ast_name(id), "_init"))
    return true;

  bool ok = true;

  if(ast_id(ast_childidx(opt->check.frame->type, 1)) != TK_NONE)
  {
    ast_error(opt->check.errors, ast,
      "a primitive with type parameters cannot have an _init method");
    ok = false;
  }

  if(ast_id(ast) != TK_FUN)
  {
    ast_error(opt->check.errors, ast,
      "a primitive _init method must be a function");
    ok = false;
  }

  if(ast_id(cap) != TK_BOX)
  {
    ast_error(opt->check.errors, cap,
      "a primitive _init method must use box as the receiver capability");
    ok = false;
  }

  if(ast_id(typeparams) != TK_NONE)
  {
    ast_error(opt->check.errors, typeparams,
      "a primitive _init method must not take type parameters");
    ok = false;
  }

  if(ast_childcount(params) != 0)
  {
    ast_error(opt->check.errors, params,
      "a primitive _init method must take no parameters");
    ok = false;
  }

  if(!each_member_is(result, is_none))
  {
    ast_error(opt->check.errors, result,
      "a primitive _init method must return None");
    ok = false;
  }

  if(ast_id(can_error) != TK_NONE)
  {
    ast_error(opt->check.errors, can_error,
      "a primitive _init method cannot be a partial function");
    ok = false;
  }

  return ok;
}

static bool verify_any_final(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result, guard, can_error,
    body);

  if(strcmp(ast_name(id), "_final"))
    return true;

  bool ok = true;

  if(ast_id(opt->check.frame->type) == TK_STRUCT)
  {
    ast_error(opt->check.errors, ast, "a struct cannot have a _final method");
    ok = false;
  } else if((ast_id(opt->check.frame->type) == TK_PRIMITIVE) &&
    (ast_id(ast_childidx(opt->check.frame->type, 1)) != TK_NONE)) {
    ast_error(opt->check.errors, ast,
      "a primitive with type parameters cannot have a _final method");
    ok = false;
  }

  // A provided _final has the signature written in its trait, and that
  // signature is checked in the trait.
  if(method_written_in_trait(opt->check.frame->type, ast))
    return ok;

  if(ast_id(ast) != TK_FUN)
  {
    ast_error(opt->check.errors, ast, "a _final method must be a function");
    ok = false;
  }

  if(ast_id(cap) != TK_BOX)
  {
    ast_error(opt->check.errors, cap,
      "a _final method must use box as the receiver capability");
    ok = false;
  }

  if(ast_id(typeparams) != TK_NONE)
  {
    ast_error(opt->check.errors, typeparams,
      "a _final method must not take type parameters");
    ok = false;
  }

  if(ast_childcount(params) != 0)
  {
    ast_error(opt->check.errors, params,
      "a _final method must take no parameters");
    ok = false;
  }

  if(!each_member_is(result, is_none))
  {
    ast_error(opt->check.errors, result, "a _final method must return None");
    ok = false;
  }

  if(ast_id(can_error) != TK_NONE)
  {
    ast_error(opt->check.errors, can_error,
      "a _final method cannot be a partial function");
    ok = false;
  }

  return ok;
}

// Whether type is exactly the builtin type name with capability cap. Type
// aliases are unfolded first. An ephemeral or alias marker does not match.
// When typearg is not NULL, type must have one type argument: the builtin
// type typearg with capability typearg_cap. A union matches if each of its
// members does. An intersection, tuple, arrow or type parameter never matches,
// even when it is equivalent to that type.
static bool is_exact_builtin(ast_t* type, const char* name, token_id cap,
  const char* typearg, token_id typearg_cap)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return false;

    bool r = is_exact_builtin(unfolded, name, cap, typearg, typearg_cap);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
    {
      if(!is_exact_builtin(m, name, cap, typearg, typearg_cap))
        return false;
    }

    return true;
  }

  if(ast_id(type) != TK_NOMINAL)
    return false;

  AST_GET_CHILDREN(type, package, id, typeargs, tcap, eph);

  // No other type can have the name of a builtin type, so the name is
  // enough to identify one.
  if(strcmp(ast_name(id), name) || (ast_id(tcap) != cap) ||
    (ast_id(eph) != TK_NONE))
    return false;

  if(typearg == NULL)
    return ast_id(typeargs) == TK_NONE;

  return (ast_childcount(typeargs) == 1) &&
    is_exact_builtin(ast_child(typeargs), typearg, typearg_cap, NULL,
      TK_NONE);
}

// The runtime sends an actor its asio events as a message it builds itself:
// an event, then two U32 values (asio_msg_t in libponyrt/asio/event.h). The
// message goes to the actor's _event_notify, so on an actor that method has
// one signature, as _final and a primitive's _init have. A method the actor
// gets from a trait is checked too, because the runtime sends the message to
// it.
static bool verify_actor_event_notify(pass_opt_t* opt, ast_t* ast)
{
  if(ast_id(opt->check.frame->type) != TK_ACTOR)
    return true;

  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result, guard, can_error);

  if(strcmp(ast_name(id), "_event_notify"))
    return true;

  bool ok = true;

  if(ast_id(ast) != TK_BE)
  {
    ast_error(opt->check.errors, ast,
      "an actor _event_notify method must be a behaviour");
    ok = false;
  }

  if(ast_id(typeparams) != TK_NONE)
  {
    ast_error(opt->check.errors, typeparams,
      "an actor _event_notify method must not take type parameters");
    ok = false;
  }

  if(ast_id(guard) != TK_NONE)
  {
    ast_error(opt->check.errors, guard,
      "an actor _event_notify method must not have an iftype guard");
    ok = false;
  }

  if(ast_id(can_error) != TK_NONE)
  {
    ast_error(opt->check.errors, can_error,
      "an actor _event_notify method cannot be a partial function");
    ok = false;
  }

  if(ast_childcount(params) != 3)
  {
    ast_error(opt->check.errors, params,
      "an actor _event_notify method must take the parameters "
      "(AsioEventID, U32, U32)");
    return false;
  }

  AST_GET_CHILDREN(params, event, flags, arg);

  if(!is_exact_builtin(ast_childidx(event, 1), "Pointer", TK_TAG, "AsioEvent",
    TK_VAL))
  {
    ast_error(opt->check.errors, ast_childidx(event, 1),
      "the first parameter of an actor _event_notify method must be "
      "AsioEventID");
    ok = false;
  }

  if(!is_exact_builtin(ast_childidx(flags, 1), "U32", TK_VAL, NULL, TK_NONE))
  {
    ast_error(opt->check.errors, ast_childidx(flags, 1),
      "the second parameter of an actor _event_notify method must be U32");
    ok = false;
  }

  if(!is_exact_builtin(ast_childidx(arg, 1), "U32", TK_VAL, NULL, TK_NONE))
  {
    ast_error(opt->check.errors, ast_childidx(arg, 1),
      "the third parameter of an actor _event_notify method must be U32");
    ok = false;
  }

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    if(ast_id(ast_childidx(param, 2)) != TK_NONE)
    {
      ast_error(opt->check.errors, ast_childidx(param, 2),
        "a parameter of an actor _event_notify method cannot have a default "
        "value");
      ok = false;
    }
  }

  return ok;
}

static bool is_receiver_enclosing_type(pass_opt_t* opt, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return (ast_t*)ast_data(type) == opt->check.frame->type;

    case TK_ARROW:
      return is_receiver_enclosing_type(opt, ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool result = is_receiver_enclosing_type(opt, unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

// Whether `typeargs` passes each type parameter in `typeparams` to the type
// parameter in the same position. Either can be NULL or TK_NONE, for none.
static bool passes_own_typeparams(ast_t* typeparams, ast_t* typeargs)
{
  ast_t* typeparam = (typeparams != NULL) ? ast_child(typeparams) : NULL;
  ast_t* typearg = (typeargs != NULL) ? ast_child(typeargs) : NULL;
  int index = 0;

  while((typeparam != NULL) && (typearg != NULL))
  {
    // A guard or an iftype narrows a type parameter, so compare roots.
    if((ast_id(typearg) != TK_TYPEPARAMREF) ||
      (typeparam_root_index(typeparams,
        typeparam_root((ast_t*)ast_data(typearg))) != index) ||
      !is_plain_typeparamref(typearg))
      return false;

    typeparam = ast_sibling(typeparam);
    typearg = ast_sibling(typearg);
    index++;
  }

  return (typeparam == NULL) && (typearg == NULL);
}

// Whether the receiver type `type` passes each type parameter of the enclosing
// type to the type parameter in the same position.
static bool receiver_passes_own_typeparams(pass_opt_t* opt, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return passes_own_typeparams(ast_childidx(opt->check.frame->type, 1),
        ast_childidx(type, 2));

    case TK_ARROW:
      return receiver_passes_own_typeparams(opt, ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool result = receiver_passes_own_typeparams(opt, unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

// Whether the call `ast` can run only `method`. A call to a method group can
// run a specialization or the default method, so it is a call to `method` only
// when `method` is the one method it can run.
static bool is_call_to_method(pass_opt_t* opt, ast_t* ast, ast_t* method)
{
  pony_assert((ast_id(ast) == TK_FUNREF) || (ast_id(ast) == TK_FUNCHAIN) ||
    (ast_id(ast) == TK_NEWREF) || (ast_id(ast) == TK_NEWBEREF));

  AST_GET_CHILDREN(ast, receiver, method_name);
  ast_t* typeargs = NULL;

  if(ast_id(receiver) == ast_id(ast))
  {
    typeargs = method_name;
    AST_GET_CHILDREN_NO_DECL(receiver, receiver, method_name);
  }

  ast_t* receiver_type = ast_type(receiver);

  if(!is_receiver_enclosing_type(opt, receiver_type))
    return false;

  ast_t* effective_recv_type = called_receiver_type(opt, ast,
    receiver_type);
  deferred_reification_t* method_def = lookup_try(opt, ast,
    effective_recv_type, ast_name(method_name), true);

  if(effective_recv_type != receiver_type)
    ast_free_unattached(effective_recv_type);

  if(method_def == NULL)
    return false;

  bool indeterminate = false;
  astlist_t* methods = lookup_reachable_methods_ex(opt, method_def, typeargs,
    true, &indeterminate);
  deferred_reify_free(method_def);
  bool only_method;

  if(indeterminate)
  {
    only_method = false;
  }
  else if(receiver_passes_own_typeparams(opt, receiver_type) &&
    passes_own_typeparams(ast_childidx(method, 2), typeargs))
  {
    // The guards take the receiver's type arguments and the method's type
    // arguments. Both are those of the running method, so the guards give
    // the same results and the call runs the method that is running.
    only_method = astlist_find(methods, method) != NULL;
  }
  else
  {
    only_method = true;

    for(astlist_t* p = methods; only_method && (p != NULL);
      p = astlist_next(p))
      only_method = astlist_data(p) == method;
  }

  astlist_free(methods);
  return only_method;
}

static bool has_independent_error(pass_opt_t* opt, ast_t* ast, ast_t* method)
{
  ast_t* child = ast_child(ast);

  if((ast_id(ast) == TK_TRY) || (ast_id(ast) == TK_TRY_NO_CHECK))
  {
    pony_assert(child != NULL);
    child = ast_sibling(child);
  }

  bool found_child_error = false;

  while(child != NULL)
  {
    if(ast_canerror(child))
    {
      found_child_error = true;

      if(has_independent_error(opt, child, method))
        return true;
    }

    child = ast_sibling(child);
  }

  if(ast_canerror(ast))
  {
    if(ast_id(ast) == TK_ERROR)
      return true;

    if((ast_id(ast) == TK_FUNREF) || (ast_id(ast) == TK_FUNCHAIN) ||
      (ast_id(ast) == TK_NEWREF) || (ast_id(ast) == TK_NEWBEREF))
    {
      ast_t* receiver;
      ast_t* name;
      ast_t* call = method_ref_call(ast, &receiver, &name);

      // Without a `?`, only the receiver can raise an error. If there is an
      // error already, it can be that the `?` is missing.
      if((call != NULL) && ((ast_id(ast_childidx(call, 3)) == TK_QUESTION) ||
        (errors_get_count(opt->check.errors) > 0)))
        return !is_call_to_method(opt, ast, method);
    }

    if(!found_child_error)
      return true;
  }

  return false;
}

static bool show_partiality(pass_opt_t* opt, ast_t* ast)
{
  ast_t* child = ast_child(ast);
  bool found = false;

  if((ast_id(ast) == TK_TRY) || (ast_id(ast) == TK_TRY_NO_CHECK))
  {
      pony_assert(child != NULL);
      // Skip error in body.
      child = ast_sibling(child);
  }

  while(child != NULL)
  {
    if(ast_canerror(child))
      found |= show_partiality(opt, child);

    child = ast_sibling(child);
  }

  if(found)
    return true;

  if(ast_canerror(ast))
  {
    ast_error_continue(opt->check.errors, ast, "an error can be raised here");
    return true;
  }

  return false;
}

bool verify_special_methods(pass_opt_t* opt, ast_t* ast)
{
  return verify_main_create(opt, ast) &&
    verify_main_runtime_override_defaults(opt, ast) &&
    verify_primitive_init(opt, ast) &&
    verify_any_final(opt, ast) &&
    verify_actor_event_notify(opt, ast);
}

bool verify_param(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_PARAM);
  ast_inheritflags(ast);

  ast_t* def_arg = ast_childidx(ast, 2);

  // A call that leaves the argument out has no mark for an error the default
  // raises.
  if(ast_canerror(def_arg))
  {
    ast_error(opt->check.errors, def_arg,
      "a default argument can't raise an error");
    show_partiality(opt, def_arg);
    return false;
  }

  return true;
}

typedef enum
{
  BINDING_PARAM,
  BINDING_FIELD,
  BINDING_LOCAL
} binding_kind_t;

// Check that a parameter, field, or local can have `type`. Errors are at `at`.
static bool check_binding_type(pass_opt_t* opt, ast_t* type, ast_t* at,
  binding_kind_t kind)
{
  ast_t* consumed = consume_binding_type(type, opt);

  if(consumed != NULL)
  {
    if(consumed != type)
      ast_free_unattached(consumed);

    return true;
  }

  // The type of an `addressof` can have an ephemeral parameter type, from a
  // method's type argument.
  if((kind == BINDING_PARAM) && is_addressof_type(opt->check.frame->type, opt))
    return true;

  const char* name = (kind == BINDING_PARAM) ? "parameter" :
    (kind == BINDING_FIELD) ? "field" : "local";

  errorframe_t frame = NULL;
  ast_error_frame(&frame, at, "illegal type for %s", name);

  if(is_binding_type_maybe_unique_only(type, opt))
  {
    if(kind == BINDING_PARAM)
      ast_error_frame(&frame, at,
        "the type, or an element of it, is iso^ or trn^ for some type "
        "arguments or receiver, and a parameter can't have such a type. If "
        "it has a ^, remove that. A consume of the parameter still gives an "
        "ephemeral value");
    else
      ast_error_frame(&frame, at,
        "the type, or an element of it, is iso^ or trn^ for some type "
        "arguments or receiver, and a %s can't have such a type. If it has a "
        "^, remove that", name);
  }

  ast_t* note_pos = (kind == BINDING_PARAM) ? type : at;
  note_star_typeparam(&frame, note_pos, type);
  viewpoint_binding_note(&frame, note_pos, type, opt);
  errorframe_report(&frame, opt->check.errors);
  return false;
}

static bool check_param_type(pass_opt_t* opt, ast_t* p_type, ast_t* at)
{
  return check_binding_type(opt, p_type, at, BINDING_PARAM);
}

static bool verify_binding(pass_opt_t* opt, ast_t* ast, binding_kind_t kind)
{
  ast_inheritflags(ast);

  if(opt->verify_flags_only)
    return true;

  ast_t* type = ast_type(ast);

  if(is_typecheck_error(type) || (ast_id(type) == TK_NONE) ||
    (ast_id(type) == TK_DONTCARETYPE))
    return true;

  ast_t* written = ast_childidx(ast, 1);
  ast_t* at = (ast_id(written) != TK_NONE) ? written : ast;
  return check_binding_type(opt, type, at, kind);
}

bool verify_field(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_FVAR) || (ast_id(ast) == TK_FLET) ||
    (ast_id(ast) == TK_EMBED));
  return verify_binding(opt, ast, BINDING_FIELD);
}

bool verify_local(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_VAR) || (ast_id(ast) == TK_LET));
  return verify_binding(opt, ast, BINDING_LOCAL);
}

// Whether a parameter in an alias can't have the type `type` at any use of the
// alias, because of a part that doesn't depend on the alias's type parameters.
static bool never_param_type(ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TUPLETYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(never_param_type(child, opt))
        return true;
    }

    return false;
  }

  // In a union, one member can cover another one that isn't valid alone.
  if(typealias_param_decides(type, ast_id(type) != TK_UNIONTYPE))
    return false;

  ast_t* consumed = consume_binding_type(type, opt);
  bool ok = consumed != NULL;
  ast_free_unattached(consumed);
  return !ok;
}

// An alias_descendant_fn. Checks a parameter of a lambda type in the type
// `ctx`.
static bool check_lambda_param(ast_t* node, alias_part_t part,
  pass_opt_t* opt, void* ctx)
{
  if(part != ALIAS_PART_PARAM)
    return true;

  ast_t* type = ast_childidx(node, 1);

  // Each use of the alias checks what depends on its type parameters.
  if(typealias_param_decides(type, false) && !never_param_type(type, opt))
    return true;

  // The pass can come to a copy of the type too.
  ast_t* at = (ast_t*)ctx;
  ast_mark_copied(at, COPY_SAME);
  return check_param_type(opt, type, at);
}

bool verify_lambda_type_params(pass_opt_t* opt, ast_t* type)
{
  return !lambda_types_checked_here(type, opt) ||
    walk_alias_descendants(type, type, opt, check_lambda_param, type);
}

bool verify_fun(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_BE) || (ast_id(ast) == TK_FUN) ||
    (ast_id(ast) == TK_NEW));
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, type, guard, can_error,
    body);

  // Run checks tailored to specific kinds of methods, if any apply.
  if(!verify_special_methods(opt, ast))
    return false;

  // Check parameter types. Those of a lambda type are checked at each lambda
  // type that the program wrote.
  if(!is_generic_lambda_type_def(opt->check.frame->type))
  {
    for(ast_t* param = ast_child(params); param != NULL;
      param = ast_sibling(param))
    {
      ast_t* p_type = ast_type(param);

      if(!check_param_type(opt, p_type, p_type))
        return false;
    }
  }

  // Check partial functions.
  if(ast_id(can_error) == TK_QUESTION)
  {
    // If the function is marked as partial, it must have the potential
    // to raise an error somewhere in the body. This check is skipped for
    // traits and interfaces - they are allowed to give a default implementation
    // of the method that does or does not have the potential to raise an error
    // - and for a method with no body in a methodgroup
    // (AST_FLAG_OVERRIDDEN_DEFAULT, AST_FLAG_CANT_RUN). The body of a
    // compile_intrinsic doesn't show whether it can raise an error. A body that
    // always jumps away has no type.
    ast_t* body_type = ast_type(body);
    bool skip_partial_body =
      (ast_id(opt->check.frame->type) == TK_TRAIT) ||
      (ast_id(opt->check.frame->type) == TK_INTERFACE) ||
      (ast_id(body) == TK_NONE) ||
      ((body_type != NULL) && (ast_id(body_type) == TK_COMPILE_INTRINSIC));

    if(!skip_partial_body && !ast_canerror(body))
    {
      ast_error(opt->check.errors, can_error, "function signature is marked as "
        "partial but the function body cannot raise an error");
      return false;
    }

    if(!skip_partial_body && !has_independent_error(opt, body, ast))
    {
      ast_error(opt->check.errors, can_error, "function signature is marked as "
        "partial but the function body cannot raise an error");
      ast_error_continue(opt->check.errors, can_error, "only source of "
        "partiality is a recursive call to this method");
      return false;
    }
  } else {
    // If the function is not marked as partial, it must never raise an error.
    if(ast_canerror(body))
    {
      if(ast_id(ast) == TK_BE)
      {
        ast_error(opt->check.errors, can_error, "a behaviour must handle any "
          "potential error");
      } else if((ast_id(ast) == TK_NEW) &&
        (ast_id(opt->check.frame->type) == TK_ACTOR)) {
        ast_error(opt->check.errors, can_error, "an actor constructor must "
          "handle any potential error");
      } else if(ast_id(ast_child(ast)) == TK_AT) {
        ast_error(opt->check.errors, can_error, "a bare method must handle "
          "any potential error");
      } else {
        ast_error(opt->check.errors, can_error, "function signature is not "
          "marked as partial but the function body can raise an error");
      }
      show_partiality(opt, body);
      return false;
    }
  }

  return true;
}

bool verify_methodgroup(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_METHODGROUP);

  ast_t* default_method = ast_child(ast);
  pony_assert(default_method != NULL);

  for(ast_t* spec = ast_sibling(default_method); spec != NULL;
    spec = ast_sibling(spec))
  {
    if(guard_spec_compat_with_default(spec, default_method, true, opt) !=
      SPEC_COMPAT_YES)
      return false;
  }

  // A later specialization is unreachable when the earlier guards together
  // hold for every type that its guard holds for. An inherited specialization
  // is checked only if an earlier specialization is local; inherited-only
  // shadowing is handled during trait simplification, and multi-trait
  // specialization conflicts are rejected there.
  ast_t* entity = opt->check.frame->type;
  size_t spec_count = ast_childcount(ast) - 1;

  if(spec_count == 0)
    return true;

  size_t size = spec_count * sizeof(ast_t*);
  ast_t** e_guards = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t** e_owners = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t** e_tps = (ast_t**)ponyint_pool_alloc_size(size);
  bool ok = true;

  for(ast_t* later = ast_sibling(default_method); ok && (later != NULL);
    later = ast_sibling(later))
  {
    if(ast_checkflag(later, AST_FLAG_CANT_RUN))
      continue;

    // A trailing inherited IFTYPE_TRUE specialization stands in for the
    // overridden unguarded default, so earlier guards covering it are allowed.
    if(ast_checkflag(default_method, AST_FLAG_OVERRIDDEN_DEFAULT) &&
      (ast_sibling(later) == NULL) && !program_is_local_method(entity, later) &&
      (guard_eval(ast_childidx(later, 5), later, opt) == IFTYPE_TRUE))
      continue;

    bool some_local = program_is_local_method(entity, later);
    size_t count = 0;

    for(ast_t* earlier = ast_sibling(default_method); earlier != later;
      earlier = ast_sibling(earlier))
    {
      // AST_FLAG_COVERED_SHARED appears only on a trailing inherited
      // IFTYPE_TRUE fallback (the last child of TK_METHODGROUP).
      pony_assert(!ast_checkflag(earlier, AST_FLAG_COVERED_SHARED));

      if(program_is_local_method(entity, earlier))
        some_local = true;

      e_guards[count] = ast_childidx(earlier, 5);
      e_owners[count] = earlier;
      e_tps[count] = ast_childidx(earlier, 2);
      count++;
    }

    if((count == 0) || !some_local)
      continue;

    ast_t* l_guard = ast_childidx(later, 5);
    size_t which = 0;
    bool together = false;

    guard_rel_t rel = guard_set_shadows_3val(e_guards, e_owners, e_tps, count,
      l_guard, later, ast_childidx(later, 2), &which, &together, opt);

    if((rel == GUARD_REL_YES) && together)
    {
      ast_error(opt->check.errors, l_guard,
        "specialization is unreachable because previous guards together "
        "match all the same types");
      ast_error_continue(opt->check.errors, e_guards[which],
        "this is one of the guards that shadow the unreachable "
        "specialization");
      ok = false;
    }
    else if(rel == GUARD_REL_YES)
    {
      ast_error(opt->check.errors, l_guard,
        "specialization is unreachable because a previous guard "
        "matches all the same types");
      ast_error_continue(opt->check.errors, e_guards[which],
        "this guard shadows the unreachable specialization");
      ok = false;
    }
    else if(rel == GUARD_REL_INDETERMINATE)
    {
      ast_error(opt->check.errors, l_guard,
        "cannot decide whether a previous guard shadows this "
        "specialization");
      ast_error_continue(opt->check.errors, e_guards[which],
        "this earlier guard could not be compared");
      ok = false;
    }
  }

  ponyint_pool_free_size(size, e_guards);
  ponyint_pool_free_size(size, e_owners);
  ponyint_pool_free_size(size, e_tps);

  return ok;
}
