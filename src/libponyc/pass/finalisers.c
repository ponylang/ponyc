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
#include "../reach/reach.h"
#include "traits.h"
#include "../../libponyrt/mem/pool.h"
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

// A method that a _final runs or that C can call from it, on a receiver of the
// type `type`. `typeargs` has the method's type arguments if the check uses
// them, and is NULL otherwise. `result` has the FINAL_* flags for it, and is
// FINAL_RECURSE until its body is checked.
typedef struct visited_t
{
  ast_t* fun;
  ast_t* type;
  ast_t* typeargs;
  const char* type_name;
  const char* typeargs_name;
  int result;
  struct visited_t* next;
} visited_t;

// The check of one _final. `stopped` is true once a type is over reach's limit,
// until the end of the call, addressof or FFI call in the _final that this
// comes from. Then the type arguments of some method keep growing, and looking
// at the other methods that it uses could take forever.
//
// Each of those is checked as it's written first, without the type arguments of
// the methods. If something can send then, `use_typeargs` is true for a second
// check, with them. The first check stays, because it can accept what the
// second one can't: with the type arguments in place, a branch that never runs
// for them can call a method that their types don't have, or the type arguments
// can grow. `written` and `reified` have the methods of each check.
typedef struct final_check_t
{
  visited_t* written;
  visited_t* reified;
  bool use_typeargs;
  bool stopped;
} final_check_t;

static int check_body_send(pass_opt_t* opt, ast_t* ast, final_check_t* check,
  bool in_final);

// Whether `ast` is a call, or an addressof on a method, which C can call.
static bool runs_method(ast_t* ast)
{
  if(ast_id(ast) == TK_CALL)
    return true;

  if(ast_id(ast) != TK_ADDRESS)
    return false;

  switch(ast_id(ast_child(ast)))
  {
    case TK_FUNREF:
    case TK_BEREF:
      return true;

    default:
      return false;
  }
}

// Whether the check decides if `ast` itself sends, and marks it.
static bool is_checked(ast_t* ast)
{
  return runs_method(ast) || (ast_id(ast) == TK_FFICALL);
}

// A node that is_checked and doesn't send has no mark, and its receiver or an
// argument can still send.
static bool look_in(ast_t* ast)
{
  return ast_cansend(ast) || ast_mightsend(ast) || is_checked(ast);
}

static void show_send(pass_opt_t* opt, ast_t* ast)
{
  // In an iftype whose branch is decided here, only that branch can send.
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
    if(look_in(child))
      show_send(opt, child);

    child = ast_sibling(child);
  }

  if(is_checked(ast))
  {
    if(ast_cansend(ast))
      ast_error_continue(opt->check.errors, ast, "a message can be sent here");
    else if(ast_mightsend(ast))
      ast_error_continue(opt->check.errors, ast,
        "a message might be sent here");
  }
}

// Whether two types are written the same, without the history of their
// capabilities.
static bool same_written_type(ast_t* a, ast_t* b)
{
  if(ast_id(a) != ast_id(b))
    return false;

  switch(ast_id(a))
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      if(ast_data(a) != ast_data(b))
        return false;
      break;

    // The names are the definitions' names. A capability can have the changes
    // that led to it as its children.
    case TK_ID:
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_CAP_READ:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      return true;

    default: {}
  }

  ast_t* a_child = ast_child(a);
  ast_t* b_child = ast_child(b);

  while((a_child != NULL) && (b_child != NULL))
  {
    if(!same_written_type(a_child, b_child))
      return false;

    a_child = ast_sibling(a_child);
    b_child = ast_sibling(b_child);
  }

  return (a_child == NULL) && (b_child == NULL);
}

static visited_t* find_visited(visited_t* visited, const visited_t* key)
{
  for(visited_t* v = visited; v != NULL; v = v->next)
  {
    // Types in two packages can have one name, so the names only find the
    // methods to compare. If a type is written in several ways, the method is
    // checked for each.
    if((v->fun == key->fun) && (v->type_name == key->type_name) &&
      (v->typeargs_name == key->typeargs_name) &&
      same_written_type(v->type, key->type) && ((key->typeargs == NULL) ||
        same_written_type(v->typeargs, key->typeargs)))
      return v;
  }

  return NULL;
}

// Frees the methods that were visited after `end`.
static void visited_free(visited_t* visited, visited_t* end)
{
  while(visited != end)
  {
    visited_t* next = visited->next;
    ast_free_unattached(visited->type);
    ast_free_unattached(visited->typeargs);
    POOL_FREE(visited_t, visited);
    visited = next;
  }
}

// The FINAL_* flags for running `fun` with the type arguments `typeargs` on a
// receiver of type `type`, which is_known() accepts. The flags of the methods
// that `check` has visited are part of the result already, so none is checked
// again.
static int check_method_send(pass_opt_t* opt, ast_t* fun, ast_t* type,
  ast_t* typeargs, final_check_t* check)
{
  // A call checked against a trait's `fun tag` sends a message when the type
  // it runs on implements that method with a behaviour.
  if(ast_id(fun) == TK_BE)
    return FINAL_CAN_SEND;

  ast_t* def = (ast_t*)ast_data(type);

  // This creates an actor, whatever is in the body.
  if((ast_id(fun) == TK_NEW) && (ast_id(def) == TK_ACTOR))
    return FINAL_CAN_SEND;

  if(!check->use_typeargs)
    typeargs = NULL;

  // The type arguments decide what the body calls, so it's checked for each.
  visited_t** visited = check->use_typeargs ? &check->reified : &check->written;
  visited_t key = {fun, type, typeargs, ast_print_type(type, opt->strtab),
    (typeargs != NULL) ? ast_print_type(typeargs, opt->strtab) : NULL,
    FINAL_RECURSE, *visited};
  visited_t* v = find_visited(*visited, &key);

  if(v != NULL)
    return v->result;

  if(check->stopped || reach_type_over_limit(type) ||
    ((typeargs != NULL) && reach_typeargs_over_limit(typeargs)))
  {
    check->stopped = true;
    return FINAL_MAY_SEND;
  }

  v = POOL_ALLOC(visited_t);
  *v = key;
  v->type = ast_dup(type);
  v->typeargs = (typeargs != NULL) ? ast_dup(typeargs) : NULL;
  *visited = v;

  // Reify the body with the type arguments of the receiver type and of the
  // method. Without this, expressions like `_min.lt(_max)` inside
  // `Range[USize]` have receiver type `A` (the type parameter), which fails
  // is_known() and produces a false positive FINAL_MAY_SEND. An iftype on a
  // type parameter would be undecided, and each of its branches would count.
  ast_t* body = ast_childidx(fun, 7);
  ast_t* reified_body = NULL;

  if(ast_id(type) == TK_NOMINAL)
  {
    ast_t* entity_typeargs = ast_childidx(type, 2);
    ast_t* entity_typeparams = ast_childidx(def, 1);

    if((ast_id(entity_typeargs) == TK_TYPEARGS) &&
      (ast_id(entity_typeparams) == TK_TYPEPARAMS))
      reified_body = reify(body, entity_typeparams, entity_typeargs, NULL,
        true);
  }

  ast_t* typeparams = ast_childidx(fun, 2);

  if((typeargs != NULL) && (ast_id(typeparams) == TK_TYPEPARAMS))
    reified_body = reify((reified_body != NULL) ? reified_body : body,
      typeparams, typeargs, NULL, reified_body == NULL);

  v->result = check_body_send(opt,
    (reified_body != NULL) ? reified_body : body, check, false);

  ast_free_unattached(reified_body);
  return v->result;
}

// Sets the send mark of `ast` from `r`, the FINAL_* flags for what it runs.
static void mark_send(ast_t* ast, int r, const final_check_t* check,
  bool in_final)
{
  // Nothing can call a _final again, so in its own body, FINAL_RECURSE means
  // that nothing sends.
  if((r == FINAL_NO_SEND) || (in_final && (r == FINAL_RECURSE)))
    ast_clearmightsend(ast);
  else if(!in_final && !check->use_typeargs)
    // The check with the type arguments can still find that it doesn't send.
    return;
  else if((r & FINAL_CAN_SEND) != 0)
    ast_setsend(ast);
  else if((r & FINAL_MAY_SEND) != 0)
    ast_setmightsend(ast);
}

// The FINAL_* flags for running the method `name` with the type arguments
// `typeargs` on a receiver of type `type`, which is_known() accepts.
static int check_named_method_send(pass_opt_t* opt, ast_t* type,
  const char* name, ast_t* typeargs, final_check_t* check)
{
  // Use lookup_try to resolve the method, which handles inherited methods
  // from the provides chain. ast_get only searches the entity's own scope.
  ast_t* run_type = concrete_type(type);
  // In a branch that never runs for these type arguments, the type can have no
  // such method, or a field with that name.
  deferred_reification_t* method_ref = lookup_has_method(run_type, name) ?
    lookup_try(opt, NULL, run_type, name, true) : NULL;

  if(method_ref == NULL)
  {
    ast_free_unattached(run_type);
    return FINAL_MAY_SEND;
  }

  astlist_t* methods = lookup_reachable_methods(opt, method_ref, typeargs);
  int r = FINAL_NO_SEND;

  for(astlist_t* p = methods; p != NULL; p = astlist_next(p))
    r |= check_method_send(opt, astlist_data(p), run_type, typeargs, check);

  astlist_free(methods);
  deferred_reify_free(method_ref);
  ast_free_unattached(run_type);
  return r;
}

// The name of the method of the bare lambda with the type `type`, or NULL if
// the type doesn't say which lambda it is. The method can have another name
// than `apply`, such as in `@{foo() => None}`.
static const char* bare_lambda_method(pass_opt_t* opt, ast_t* type)
{
  if(!is_known(type) || !is_bare(type, opt))
    return NULL;

  ast_t* run_type = concrete_type(type);
  ast_t* members = ast_childidx((ast_t*)ast_data(run_type), 4);
  ast_free_unattached(run_type);

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
  {
    if((ast_id(member) == TK_FUN) && (ast_id(ast_child(member)) == TK_AT))
      return ast_name(ast_childidx(member, 1));
  }

  pony_assert(0);
  return NULL;
}

// C can call a bare lambda that is an argument of `ast`, an FFI call. An
// argument whose type is only a bare lambda type is allowed: an actor's _final
// can pass a stored callback to a C function that unregisters it.
static int check_ffi_call_send(pass_opt_t* opt, ast_t* ast,
  final_check_t* check)
{
  AST_GET_CHILDREN(ast, id, typeargs, positional);
  int r = FINAL_NO_SEND;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    ast_t* type = ast_type(arg);
    const char* name = bare_lambda_method(opt, type);

    if(name != NULL)
      r |= check_named_method_send(opt, type, name, NULL, check);
  }

  return r;
}

// `ast` is a call or an addressof on a method.
static int check_call_send(pass_opt_t* opt, ast_t* ast, final_check_t* check)
{
  ast_t* lhs = ast_child(ast);
  AST_GET_CHILDREN(lhs, receiver, method);
  ast_t* typeargs = NULL;

  switch(ast_id(receiver))
  {
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_BEREF:
    case TK_BECHAIN:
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

  ast_t* effective_type = method_ref_effective_receiver_type(lhs, type, opt);
  int r = check_named_method_send(opt, effective_type, ast_name(method),
    typeargs, check);

  if(effective_type != type)
    ast_free_unattached(effective_type);

  return r;
}

// The FINAL_* flags for what `ast`, which is_checked, runs. Sets its send mark.
static int check_run_send(pass_opt_t* opt, ast_t* ast, final_check_t* check,
  bool in_final)
{
  int (*check_send)(pass_opt_t*, ast_t*, final_check_t*) =
    (ast_id(ast) == TK_FFICALL) ? check_ffi_call_send : check_call_send;
  visited_t* written = check->written;

  if(in_final)
  {
    check->use_typeargs = false;
    check->stopped = false;
  }

  int r = check_send(opt, ast, check);

  if(in_final && ((r & (FINAL_CAN_SEND | FINAL_MAY_SEND)) != 0))
  {
    // These flags aren't part of the result.
    visited_free(check->written, written);
    check->written = written;
    check->use_typeargs = true;
    check->stopped = false;
    r = check_send(opt, ast, check);
  }

  mark_send(ast, r, check, in_final);
  return r;
}

static int check_expr_send(pass_opt_t* opt, ast_t* ast,
  final_check_t* check, bool in_final)
{
  int send = FINAL_NO_SEND;

  if(is_checked(ast))
    send |= check_run_send(opt, ast, check, in_final);

  // An iftype whose branch is decided here runs only that branch.
  if(ast_id(ast) == TK_IFTYPE_SET)
  {
    ast_t* taken = iftype_decided_branch(opt, ast);

    if(taken != NULL)
    {
      if(ast_mightsend(taken))
        send |= check_expr_send(opt, taken, check, in_final);

      return send;
    }
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if(look_in(child))
      send |= check_expr_send(opt, child, check, in_final);

    child = ast_sibling(child);
  }

  return send;
}

static int check_body_send(pass_opt_t* opt, ast_t* ast,
  final_check_t* check, bool in_final)
{
  if(ast_cansend(ast))
    return FINAL_CAN_SEND;

  if(!ast_mightsend(ast))
    return FINAL_NO_SEND;

  int r = check_expr_send(opt, ast, check, in_final);

  if(r == FINAL_NO_SEND)
  {
    // Mark the body as no send.
    ast_clearmightsend(ast);
  } else if(((r & FINAL_CAN_SEND) != 0) && check->use_typeargs) {
    // Mark the body as can send.
    ast_setsend(ast);
  }

  return r;
}

static bool check_finaliser(pass_opt_t* opt, ast_t* entity, ast_t* fun)
{
  // The body of an inherited _final is checked in the trait that it's written
  // in. A call on `this` there might send, so a body that passes can't send in
  // any provider.
  if((ast_id(fun) != TK_FUN) || method_written_in_trait(entity, fun))
    return true;

  ast_t* body = ast_childidx(fun, 7);
  final_check_t check = {NULL, NULL, false, false};
  int r = check_body_send(opt, body, &check, true);
  visited_free(check.written, NULL);
  visited_free(check.reified, NULL);

  if((r & (FINAL_CAN_SEND | FINAL_MAY_SEND)) == 0)
    return true;

  ast_error(opt->check.errors, fun,
    "_final cannot create actors or send messages");
  show_send(opt, body);
  return false;
}

static bool entity_finaliser(pass_opt_t* opt, ast_t* entity, const char* final)
{
  ast_t* ast = ast_get(entity, final);

  if(ast == NULL)
    return true;

  if(ast_id(ast) != TK_METHODGROUP)
    return check_finaliser(opt, entity, ast);

  bool ok = true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!check_finaliser(opt, entity, child))
      ok = false;
  }

  return ok;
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
      case TK_TRAIT:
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
