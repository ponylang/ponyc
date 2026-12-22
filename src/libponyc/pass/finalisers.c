#include "finalisers.h"
#include "pass.h"
#include "timing.h"
#include "../pkg/package.h"
#include "../type/lookup.h"
#include "../type/subtype.h"
#include "../type/reify.h"
#include "../type/typeparam.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "traits.h"
#include "ponyassert.h"
#include <string.h>
#include <stdio.h>

enum
{
  FINAL_NO_SEND = 0,
  FINAL_MAY_SEND = (1 << 0),
  FINAL_CAN_SEND = (1 << 1),
  FINAL_RECURSE = (1 << 2)
};

static int check_body_send(pass_opt_t* opt, ast_t* ast, bool in_final);

static void show_send(pass_opt_t* opt, ast_t* ast)
{
  // In an iftype whose condition names no type parameter, only the branch
  // that runs can send.
  if(ast_id(ast) == TK_IFTYPE_SET)
  {
    ast_t* taken = iftype_decided_branch(opt, ast);

    if(taken != NULL)
    {
      show_send(opt, taken);
      return;
    }
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if(ast_cansend(child) || ast_mightsend(child))
      show_send(opt, child);

    child = ast_sibling(child);
  }

  if(ast_id(ast) == TK_CALL)
  {
    if(ast_cansend(ast))
      ast_error_continue(opt->check.errors, ast, "a message can be sent here");
    else if(ast_mightsend(ast))
      ast_error_continue(opt->check.errors, ast,
        "a message might be sent here");
  }
}

// The FINAL_* flags for running `fun` on a receiver of type `type`, which
// is_known() accepts.
static int check_method_send(pass_opt_t* opt, ast_t* fun, ast_t* type)
{
  // A call checked against a trait's `fun tag` sends a message when the type
  // it runs on implements that method with a behaviour.
  if(ast_id(fun) == TK_BE)
    return FINAL_CAN_SEND;

  AST_GET_CHILDREN(fun, cap, id, typeparams, params, result, guard, can_error,
    body);

  ast_t* def = (ast_t*)ast_data(type);

  // If the receiver type has type arguments and the entity has type parameters,
  // reify the method body so generic type parameters are replaced with their
  // concrete types. Without this, expressions like `_min.lt(_max)` inside
  // `Range[USize]` have receiver type `A` (the type parameter), which fails
  // is_known() and produces a false positive FINAL_MAY_SEND.
  ast_t* reified_body = NULL;
  int r;

  if(ast_id(type) == TK_NOMINAL)
  {
    ast_t* typeargs = ast_childidx(type, 2);
    ast_t* entity_typeparams = ast_childidx(def, 1);

    if((ast_id(typeargs) == TK_TYPEARGS) &&
      (ast_id(entity_typeparams) == TK_TYPEPARAMS))
    {
      reified_body = reify(body, entity_typeparams, typeargs, NULL, true);
    }
  }

  if(reified_body != NULL)
  {
    // Set the recursion guard on the original body so that recursive calls
    // (which look up the original, not the reified copy) see FINAL_RECURSE.
    bool already_recursing = ast_checkflag(body, AST_FLAG_RECURSE_1);
    if(!already_recursing)
      ast_setflag(body, AST_FLAG_RECURSE_1);

    r = check_body_send(opt, reified_body, false);

    if(!already_recursing)
      ast_clearflag(body, AST_FLAG_RECURSE_1);

    ast_free_unattached(reified_body);
  } else {
    r = check_body_send(opt, body, false);
  }

  return r;
}

static int check_call_send(pass_opt_t* opt, ast_t* ast, bool in_final)
{
  AST_GET_CHILDREN(ast, lhs, positional, named, question);
  AST_GET_CHILDREN(lhs, receiver, method);
  ast_t* typeargs = NULL;

  switch(ast_id(receiver))
  {
    case TK_NEWREF:
    case TK_FUNREF:
    case TK_FUNCHAIN:
      // Qualified. Get the real receiver and the method's type arguments.
      typeargs = method;
      receiver = ast_child(receiver);
      method = ast_sibling(receiver);
      break;

    default: {}
  }

  ast_t* type = ast_type(receiver);

  // If we don't know the final type, we can't be certain of what all
  // implementations of the method do. Leave it as might send.
  if(!is_known(type))
    return FINAL_MAY_SEND;

  const char* method_name = ast_name(method);

  // Use lookup_try to resolve the method, which handles inherited methods
  // from the provides chain. ast_get only searches the entity's own scope.
  ast_t* effective_type = method_ref_effective_receiver_type(lhs, type, opt);
  ast_t* run_type = concrete_type(effective_type);

  if(effective_type != type)
    ast_free_unattached(effective_type);

  deferred_reification_t* method_ref = lookup_try(opt, NULL, run_type,
    method_name, true);

  if(method_ref == NULL)
  {
    ast_free_unattached(run_type);
    return FINAL_MAY_SEND;
  }

  astlist_t* methods = lookup_reachable_methods(opt, method_ref, typeargs);
  int r = FINAL_NO_SEND;

  for(astlist_t* p = methods; p != NULL; p = astlist_next(p))
    r |= check_method_send(opt, astlist_data(p), run_type);

  astlist_free(methods);
  deferred_reify_free(method_ref);
  ast_free_unattached(run_type);

  if(r == FINAL_NO_SEND)
  {
    // Mark the call as no send.
    ast_clearmightsend(ast);
  } else if(in_final && (r == FINAL_RECURSE)) {
    // If we're in the finaliser, which can't recurse, we treat a recurse as
    // a no send.
    ast_clearmightsend(ast);
  } else if((r & FINAL_CAN_SEND) != 0) {
    // Mark the call as can send.
    ast_setsend(ast);
  } else if((r & FINAL_MAY_SEND) != 0) {
    // Mark the call as might send.
    ast_setmightsend(ast);
  }

  return r;
}

static int check_expr_send(pass_opt_t* opt, ast_t* ast, bool in_final)
{
  int send = FINAL_NO_SEND;

  if(ast_id(ast) == TK_CALL)
    send |= check_call_send(opt, ast, in_final);

  // An iftype whose condition names no type parameter runs one branch; the
  // other doesn't run.
  if(ast_id(ast) == TK_IFTYPE_SET)
  {
    ast_t* taken = iftype_decided_branch(opt, ast);

    if(taken != NULL)
    {
      if(ast_mightsend(taken))
        send |= check_expr_send(opt, taken, in_final);

      return send;
    }
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if(ast_mightsend(child))
      send |= check_expr_send(opt, child, in_final);

    child = ast_sibling(child);
  }

  return send;
}

static int check_body_send(pass_opt_t* opt, ast_t* ast, bool in_final)
{
  if(ast_checkflag(ast, AST_FLAG_RECURSE_1))
    return FINAL_RECURSE;

  if(ast_cansend(ast))
    return FINAL_CAN_SEND;

  if(!ast_mightsend(ast))
    return FINAL_NO_SEND;

  ast_setflag(ast, AST_FLAG_RECURSE_1);

  int r = check_expr_send(opt, ast, in_final);

  if(r == FINAL_NO_SEND)
  {
    // Mark the body as no send.
    ast_clearmightsend(ast);
  } else if((r & FINAL_CAN_SEND) != 0) {
    // Mark the body as can send.
    ast_setsend(ast);
  }

  ast_clearflag(ast, AST_FLAG_RECURSE_1);
  return r;
}

static bool entity_finaliser(pass_opt_t* opt, ast_t* entity, const char* final)
{
  ast_t* ast = ast_get(entity, final, NULL);

  if(ast == NULL)
    return true;

  if(ast_id(ast) == TK_METHODGROUP)
  {
    bool ok = true;
    ast_t* child = ast_child(ast);
    while(child != NULL)
    {
      if((ast_id(child) == TK_FUN) &&
        !ast_checkflag(child, AST_FLAG_OVERRIDDEN_DEFAULT))
      {
        AST_GET_CHILDREN(child, c_cap, c_id, c_typeparams, c_params, c_result,
          c_guard, c_can_error, c_body);
        int r = check_body_send(opt, c_body, true);

        if((r & FINAL_CAN_SEND) != 0 || (r & FINAL_MAY_SEND) != 0)
        {
          size_t before = errors_get_count(opt->check.errors);
          ast_error(opt->check.errors, child,
            "_final cannot create actors or send messages");
          show_send(opt, c_body);
          note_provided_errors(entity, child, before, opt);
          ok = false;
        }
      }
      child = ast_sibling(child);
    }
    return ok;
  }

  if(ast_id(ast) != TK_FUN)
    return true;

  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result, guard, can_error,
    body);
  int r = check_body_send(opt, body, true);

  if((r & FINAL_CAN_SEND) != 0 || (r & FINAL_MAY_SEND) != 0)
  {
    size_t before = errors_get_count(opt->check.errors);
    ast_error(opt->check.errors, ast,
      "_final cannot create actors or send messages");
    show_send(opt, body);
    note_provided_errors(entity, ast, before, opt);
    return false;
  }

  return true;
}

static bool file_finalisers(pass_opt_t* opt, ast_t* file,
  const char* final)
{
  ast_t* entity = ast_child(file);
  bool ok = true;

  while(entity != NULL)
  {
    switch(ast_id(entity))
    {
      case TK_ACTOR:
      case TK_CLASS:
      case TK_STRUCT:
      case TK_PRIMITIVE:
        if(!entity_finaliser(opt, entity, final))
          ok = false;
        break;

      default: {}
    }

    entity = ast_sibling(entity);
  }

  return ok;
}

static bool module_finalisers(pass_opt_t* opt, ast_t* module,
  const char* final)
{
  ast_t* file = ast_child(module);
  bool ok = true;

  while(file != NULL)
  {
    if(!file_finalisers(opt, file, final))
      ok = false;

    file = ast_sibling(file);
  }

  return ok;
}

bool pass_finalisers(ast_t* program, pass_opt_t* options)
{
  ast_t* module = ast_child(program);
  const char* final = stringtab(options->strtab, "_final");
  bool ok = true;

  while(module != NULL)
  {
    // Timed here rather than by the TK_MODULE hook in ast_visit, because this
    // pass walks the program itself instead of going through ast_visit.
    const char* mod = module_qualified_name(module);

    pass_timers_start(options->timers, mod, pass_name(PASS_FINALISER));

    if(!module_finalisers(options, module, final))
      ok = false;

    pass_timers_stop(options->timers, mod, pass_name(PASS_FINALISER));

    module = ast_sibling(module);
  }

  return ok;
}
