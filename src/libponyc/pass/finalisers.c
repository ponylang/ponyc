#include "finalisers.h"
#include "pass.h"
#include "timing.h"
#include "../pkg/package.h"
#include "../type/lookup.h"
#include "../type/subtype.h"
#include "../type/type_assume.h"
#include "../type/typealias.h"
#include "../type/reify.h"
#include "../type/typeparam.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../expr/match.h"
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

// The type arguments that a check of a method puts in place of the type
// parameters in its body.
typedef enum
{
  // None. If a method sends nothing in this check, it sends nothing for all
  // type arguments, even if the type arguments of its calls keep growing.
  TYPEARGS_NONE,
  // Those of the receiver's type.
  TYPEARGS_OF_TYPE,
  // Those of the receiver's type and of the method.
  TYPEARGS_ALL
} typeargs_used_t;

// The body of a method that a _final runs or that C can call from it, or a
// default argument of one, on a receiver of the type `type`. `typeargs`, the
// method's type arguments, is NULL if the check doesn't use them. `result` has
// the FINAL_* flags for it, and is FINAL_RECURSE until it is checked.
typedef struct visited_t
{
  ast_t* code;
  ast_t* type;
  ast_t* typeargs;
  const char* type_name;
  const char* typeargs_name;
  int result;
  struct visited_t* next;
} visited_t;

// A method's body or default argument in the check without type arguments.
// `result` is as in visited_t. `index` is the order in which they were found,
// or SIZE_MAX if `result` is final, see check_without_typeargs.
typedef struct open_visited_t
{
  ast_t* code;
  int result;
  size_t index;
  struct open_visited_t* next;
} open_visited_t;

// The version of the method `fun` of a partial application's lambda that omits
// the argument for its parameter at `index`.
typedef struct omitting_t
{
  ast_t* fun;
  size_t index;
  ast_t* version;
  struct omitting_t* next;
} omitting_t;

// The check of one _final. `stopped` is true once a type is over reach's limit,
// until the end of the call, addressof, FFI call or case in the _final that
// this comes from. Then the type arguments of some method keep growing, and
// looking at the other methods that it uses could take forever.
//
// Each call, addressof, FFI call and case in the _final is checked with
// TYPEARGS_OF_TYPE first. If something can send then, there's a second check
// with TYPEARGS_ALL. The first check is needed because it can accept what the
// second one can't: with the type arguments in place, a branch that never runs
// for them can call a method that their types don't have, or the type arguments
// can grow. For the same reasons, both checks start with TYPEARGS_NONE at each
// method that they get to. `open`, `of_type` and `all` have the methods that
// were checked with TYPEARGS_NONE, TYPEARGS_OF_TYPE and TYPEARGS_ALL.
typedef struct final_check_t
{
  open_visited_t* open;
  visited_t* of_type;
  visited_t* all;
  typeargs_used_t used;
  bool stopped;
  // For check_without_typeargs.
  size_t next_index;
  size_t lowest_index;
  // The lists above have nodes of these, so free this after them.
  omitting_t* omitting;
} final_check_t;

static int check_body_send(pass_opt_t* opt, ast_t* ast, final_check_t* check,
  bool in_final);

// What visit_value_patterns gets for a case. `result` has the FINAL_* flags for
// the parts of the pattern so far.
typedef struct case_send_ctx_t
{
  pass_opt_t* opt;
  final_check_t* check;
  int result;
} case_send_ctx_t;

static bool show_pattern_send(ast_t* pattern, void* arg);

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
  return runs_method(ast) || (ast_id(ast) == TK_FFICALL) ||
    (ast_id(ast) == TK_CASE);
}

// A node that is_checked and doesn't send has no mark, and its receiver or an
// argument can still send.
static bool look_in(ast_t* ast)
{
  return ast_cansend(ast) || ast_mightsend(ast) || is_checked(ast);
}

static bool omits_argument(ast_t* ast)
{
  if(ast_id(ast) != TK_CALL)
    return false;

  for(ast_t* arg = ast_child(ast_childidx(ast, 1)); arg != NULL;
    arg = ast_sibling(arg))
  {
    if(ast_id(arg) == TK_OMITTEDARG)
      return true;
  }

  return false;
}

// Reports the parts of the pattern of `ast`, a case, whose eq method can send.
static void show_case_send(pass_opt_t* opt, ast_t* ast, final_check_t* check)
{
  case_send_ctx_t ctx = {opt, check, FINAL_NO_SEND};
  visit_value_patterns(ast_child(ast), show_pattern_send, &ctx);
}

static void show_send(pass_opt_t* opt, ast_t* ast, final_check_t* check)
{
  // In an iftype whose branch is decided here, only that branch can send.
  if(ast_id(ast) == TK_IFTYPE_SET)
  {
    ast_t* taken = iftype_decided_branch(opt, ast);

    if(taken != NULL)
    {
      show_send(opt, taken, check);
      return;
    }
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if(look_in(child))
      show_send(opt, child, check);

    child = ast_sibling(child);
  }

  if(ast_id(ast) == TK_CASE)
  {
    if(ast_cansend(ast) || ast_mightsend(ast))
      show_case_send(opt, ast, check);
  } else if(is_checked(ast)) {
    // The default arguments of the method that runs aren't in the call.
    const char* where = omits_argument(ast) ?
      ", or in a default argument that this call runs" : "";

    if(ast_cansend(ast))
      ast_error_continue(opt->check.errors, ast, "a message can be sent here%s",
        where);
    else if(ast_mightsend(ast))
      ast_error_continue(opt->check.errors, ast,
        "a message might be sent here%s", where);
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
    if((v->code == key->code) && (v->type_name == key->type_name) &&
      (v->typeargs_name == key->typeargs_name) &&
      same_written_type(v->type, key->type) &&
      ((key->typeargs == NULL) ||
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

// The FINAL_* flags for running `code`, a method's body or default argument,
// when its type arguments aren't known. If nothing can send, that's true for
// all type arguments. FINAL_RECURSE is one of the flags only if the result
// depends on a method whose check isn't done.
//
// If something can send here, the check with type arguments still goes on, and
// it can use the results of this one. If methods call each other, one of them
// can seem not to send only because the check of another isn't done. So the
// result of a method is final only when the check of each method that it can
// get to is done. This is Tarjan's algorithm for strongly connected components:
// `lowest_index` is the lowest index of a method without a final result that
// the current method can get to.
static int check_without_typeargs(pass_opt_t* opt, ast_t* code,
  final_check_t* check)
{
  for(open_visited_t* v = check->open; v != NULL; v = v->next)
  {
    if(v->code == code)
    {
      if(v->index < check->lowest_index)
        check->lowest_index = v->index;

      return v->result;
    }
  }

  open_visited_t* v = POOL_ALLOC(open_visited_t);
  v->code = code;
  v->result = FINAL_RECURSE;
  v->index = check->next_index++;
  v->next = check->open;
  check->open = v;

  size_t lowest_index = check->lowest_index;
  check->lowest_index = v->index;
  v->result = check_body_send(opt, code, check, false);

  if(check->lowest_index == v->index)
  {
    // This method and each one found after it that has no final result can all
    // get to each other through calls, so they have one result.
    int r = v->result & ~FINAL_RECURSE;

    for(open_visited_t* w = check->open; w != v->next; w = w->next)
    {
      if(w->index != SIZE_MAX)
      {
        w->result = r;
        w->index = SIZE_MAX;
      }
    }

    check->lowest_index = lowest_index;
  }
  else if(lowest_index < check->lowest_index)
  {
    check->lowest_index = lowest_index;
  }

  return v->result;
}

// The FINAL_* flags for running `code`, the body or a default argument of
// `fun`, with the type arguments `typeargs` on a receiver of type `type`, which
// is_known() accepts. If the code can send without type arguments in place,
// that result is dropped, and the code is checked with them. The flags of the
// methods in `of_type` or `all` are part of the result of that check already,
// so no method is checked twice in it.
static int check_code_send(pass_opt_t* opt, ast_t* fun, ast_t* code,
  ast_t* type, ast_t* typeargs, final_check_t* check)
{
  ast_t* def = (ast_t*)ast_data(type);

  if(check->used == TYPEARGS_NONE)
    return check_without_typeargs(opt, code, check);

  typeargs_used_t used = check->used;
  check->used = TYPEARGS_NONE;
  int r = check_without_typeargs(opt, code, check);
  check->used = used;

  if((r & (FINAL_CAN_SEND | FINAL_MAY_SEND)) == 0)
    return FINAL_NO_SEND;

  if(used != TYPEARGS_ALL)
    typeargs = NULL;

  // The type arguments decide what the code calls, so it's checked for each.
  visited_t** visited = (used == TYPEARGS_ALL) ? &check->all : &check->of_type;
  visited_t key = {code, type, typeargs, ast_print_type(type, opt->strtab),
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

  key.type = ast_dup(type);
  key.typeargs = (typeargs != NULL) ? ast_dup(typeargs) : NULL;
  v = POOL_ALLOC(visited_t);
  *v = key;
  *visited = v;

  // Reify the body with the type arguments of the receiver type and of the
  // method. Without this, expressions like `_min.lt(_max)` inside
  // `Range[USize]` have receiver type `A` (the type parameter), which does not
  // resolve to a single concrete type in collect_concrete_targets() and
  // produces a false positive FINAL_MAY_SEND. An iftype on a type parameter
  // would be undecided, and each of its branches would count.
  ast_t* reified_code = NULL;

  if(ast_id(type) == TK_NOMINAL)
  {
    ast_t* entity_typeargs = ast_childidx(type, 2);
    ast_t* entity_typeparams = ast_childidx(def, 1);

    if((ast_id(entity_typeargs) == TK_TYPEARGS) &&
      (ast_id(entity_typeparams) == TK_TYPEPARAMS))
      reified_code = reify(code, entity_typeparams, entity_typeargs, NULL,
        true);
  }

  ast_t* typeparams = ast_childidx(fun, 2);

  if((typeargs != NULL) && (ast_id(typeparams) == TK_TYPEPARAMS))
    reified_code = reify((reified_code != NULL) ? reified_code : code,
      typeparams, typeargs, NULL, reified_code == NULL);

  v->result = check_body_send(opt,
    (reified_code != NULL) ? reified_code : code, check, false);

  ast_free_unattached(reified_code);
  return v->result;
}

// The FINAL_* flags for running the body of `fun`. The rest is as for
// check_code_send.
static int check_method_send(pass_opt_t* opt, ast_t* fun, ast_t* type,
  ast_t* typeargs, final_check_t* check)
{
  // A call checked against a trait's `fun tag` sends a message when the type
  // it runs on implements that method with a behaviour.
  if(ast_id(fun) == TK_BE)
    return FINAL_CAN_SEND;

  // This creates an actor, whatever is in the body.
  if((ast_id(fun) == TK_NEW) &&
    (ast_id((ast_t*)ast_data(type)) == TK_ACTOR))
    return FINAL_CAN_SEND;

  return check_code_send(opt, fun, ast_childidx(fun, 7), type, typeargs, check);
}

// The body of the version of `fun`, the method of a partial application's
// lambda, that omits only the argument at `index`. A call that omits more has
// the flags of a version for each of them. The checks compare the body by
// address, so each version is made once.
static ast_t* omitting_body(ast_t* fun, size_t index, final_check_t* check)
{
  for(omitting_t* o = check->omitting; o != NULL; o = o->next)
  {
    if((o->fun == fun) && (o->index == index))
      return ast_childidx(o->version, 7);
  }

  size_t param_count = ast_childcount(ast_childidx(fun, 3));
  size_t size = param_count * sizeof(size_t);
  size_t* present = (size_t*)ponyint_pool_alloc_size(size);
  size_t count = 0;

  for(size_t i = 0; i < param_count; i++)
  {
    if(i != index)
      present[count++] = i;
  }

  omitting_t* o = POOL_ALLOC(omitting_t);
  o->fun = fun;
  o->index = index;
  o->version = omitting_method_ast(fun, count, present);
  o->next = check->omitting;
  check->omitting = o;
  ponyint_pool_free_size(size, present);
  return ast_childidx(o->version, 7);
}

// The FINAL_* flags for running the default arguments of `fun` that a call
// needs. `args` is the arguments of the call, a TK_NONE if it has none. A call
// can have fewer arguments than `fun` has parameters. For a match that calls
// eq, `args` is the pattern, and the only argument is the value that's matched.
// For the address of a method, `args` is the TK_ADDRESS. `args` is NULL if
// nothing is omitted. The rest is as for check_code_send.
static int check_omitted_send(pass_opt_t* opt, ast_t* fun, ast_t* args,
  ast_t* type, ast_t* typeargs, final_check_t* check)
{
  if(args == NULL)
    return FINAL_NO_SEND;

  int r = FINAL_NO_SEND;
  bool of_call = (ast_id(args) == TK_POSITIONALARGS) ||
    (ast_id(args) == TK_NONE);
  ast_t* arg = of_call ? ast_child(args) : NULL;
  ast_t* param = ast_child(ast_childidx(fun, 3));

  if(!of_call)
  {
    size_t given = (ast_id(args) == TK_ADDRESS) ?
      addressof_param_count(args) : 1;

    for(; (given > 0) && (param != NULL); given--)
      param = ast_sibling(param);
  }

  for(; param != NULL; param = ast_sibling(param))
  {
    ast_t* def_arg = ast_childidx(param, 2);
    bool omitted = (arg == NULL) || (ast_id(arg) == TK_OMITTEDARG);

    if(arg != NULL)
      arg = ast_sibling(arg);

    // In a branch that never runs for these type arguments, the method can have
    // no default argument.
    if(!omitted || (ast_id(def_arg) == TK_NONE))
      continue;

    // The lambda of a partial application passes the omitted argument on to the
    // call in its body.
    ast_t* code = is_passed_on_default(def_arg) ?
      omitting_body(fun, ast_index(param), check) : def_arg;
    r |= check_code_send(opt, fun, code, type, typeargs, check);
  }

  return r;
}

// Sets the send mark of `ast` from `r`, the FINAL_* flags for what it runs.
static void mark_send(ast_t* ast, int r, const final_check_t* check,
  bool in_final)
{
  // Nothing can call a _final again, so in its own body, FINAL_RECURSE means
  // that nothing sends.
  if((r == FINAL_NO_SEND) || (in_final && (r == FINAL_RECURSE)))
    ast_clearmightsend(ast);
  else if(!in_final && (check->used != TYPEARGS_ALL))
    // The TYPEARGS_ALL check can still find that it doesn't send.
    return;
  else if((r & FINAL_CAN_SEND) != 0)
    ast_setsend(ast);
  else if((r & FINAL_MAY_SEND) != 0)
    ast_setmightsend(ast);
}

// The FINAL_* flags for running the method `name` with the type arguments
// `typeargs` on a receiver of type `type`, which is_known() accepts.
// `args` is as for check_omitted_send.
static int check_named_method_send(pass_opt_t* opt, ast_t* type,
  const char* name, ast_t* typeargs, ast_t* args, final_check_t* check)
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
  {
    ast_t* fun = astlist_data(p);
    r |= check_method_send(opt, fun, run_type, typeargs, check);
    r |= check_omitted_send(opt, fun, args, run_type, typeargs, check);
  }

  astlist_free(methods);
  deferred_reify_free(method_ref);
  ast_free_unattached(run_type);
  return r;
}

// Whether `type`, written in the builtin package, is a bare lambda for some
// type arguments. Only types of that package can have a bare lambda as a type
// argument, see check_nominal_constraints.
static bool can_become_bare(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return true;

    case TK_ARROW:
      return can_become_bare(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool r = (unfolded == NULL) || can_become_bare(unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    default:
      return false;
  }
}

typedef struct ffi_send_ctx_t
{
  pass_opt_t* opt;
  final_check_t* check;
  int result;
} ffi_send_ctx_t;

static void pick_final_iftype_branches(ast_t* iftype_set, ast_t** first,
  ast_t** second, void* ctx)
{
  ffi_send_ctx_t* c = (ffi_send_ctx_t*)ctx;
  ast_t* taken = iftype_decided_branch(c->opt, iftype_set);

  if(taken != NULL)
  {
    *first = taken;
    *second = NULL;
    return;
  }

  AST_GET_CHILDREN(iftype_set, left, right);
  *first = ast_childidx(left, 2);
  *second = right;
}

static bool check_final_ffi_lambda(ast_t* expr, ast_t* type,
  const char* method, void* ctx)
{
  (void)expr;
  ffi_send_ctx_t* c = (ffi_send_ctx_t*)ctx;
  c->result |= check_named_method_send(c->opt, type, method, NULL, NULL,
    c->check);
  return true;
}

// C can call a bare lambda that is an argument of `ast`, an FFI call, or that
// is in a branch of one. A value whose type is only a bare lambda type is
// allowed: an actor's _final can pass a stored callback to a C function that
// unregisters it.
static int check_ffi_call_send(pass_opt_t* opt, ast_t* ast,
  final_check_t* check)
{
  AST_GET_CHILDREN(ast, id, typeargs, positional);
  ffi_send_ctx_t ctx = {opt, check, FINAL_NO_SEND};
  bool check_builtin_param = (check->used == TYPEARGS_NONE) &&
    ast_in_builtin(ast);

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    control_visit_ffi_arg_bare_lambdas(opt, arg, pick_final_iftype_branches,
      check_final_ffi_lambda, &ctx);

    if(check_builtin_param && can_become_bare(ast_type(arg)))
      ctx.result |= FINAL_MAY_SEND;
  }

  return ctx.result;
}

typedef enum
{
  // Resolved to one or more mutually equivalent concrete nominal targets.
  TARGETS_OK,
  // Does not narrow to a single concrete type (abstract type, wider union,
  // unconstrained or cyclic type parameter, or non-nominal type).
  TARGETS_NONE,
  // An intersection contained incompatible concrete members; propagates
  // through enclosing aliases, type parameters, viewpoints, and intersections.
  TARGETS_CONFLICT
} target_status_t;

typedef struct active_type_t
{
  ast_t* type;
  size_t depth;
  const struct active_type_t* prev;
} active_type_t;

typedef struct cached_targets_t
{
  target_status_t status;
  astlist_t* targets;
  struct cached_targets_t* next;
} cached_targets_t;

typedef struct target_collect_ctx_t
{
  pass_opt_t* opt;
  alias_memo_t* memo;
  cached_targets_t* cached;
} target_collect_ctx_t;

static void free_concrete_targets(astlist_t* targets)
{
  for(astlist_t* p = targets; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(targets);
}

static void target_collect_ctx_free(target_collect_ctx_t* ctx)
{
  alias_memo_free(ctx->memo);

  while(ctx->cached != NULL)
  {
    cached_targets_t* next = ctx->cached->next;
    free_concrete_targets(ctx->cached->targets);
    POOL_FREE(cached_targets_t, ctx->cached);
    ctx->cached = next;
  }
}

static astlist_t* dup_concrete_targets(astlist_t* src)
{
  astlist_t* dst = NULL;

  for(astlist_t* p = src; p != NULL; p = astlist_next(p))
    dst = astlist_push(dst, ast_dup(astlist_data(p)));

  return astlist_reverse(dst);
}

// Whether two concrete nominal types have the same definition and mutually
// equivalent invariant type arguments, ignoring outer receiver capability.
static bool same_concrete_nominal(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  pony_assert((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL));

  if(ast_data(a) != ast_data(b))
    return false;

  if(type_assume_same(ast_childidx(a, 2), ast_childidx(b, 2), true))
    return true;

  bool stopped = false;

  if(!is_subtype_ignore_cap_noting_guard(a, b, &stopped, opt) || stopped)
    return false;

  if(!is_subtype_ignore_cap_noting_guard(b, a, &stopped, opt) || stopped)
    return false;

  return true;
}

static bool add_concrete_target(pass_opt_t* opt, ast_t* nominal,
  astlist_t** targets)
{
  bool duplicate = false;

  for(astlist_t* p = *targets; p != NULL; p = astlist_next(p))
  {
    ast_t* existing = astlist_data(p);

    if(!same_concrete_nominal(existing, nominal, opt))
      return false;

    if(type_assume_same(ast_childidx(existing, 2), ast_childidx(nominal, 2),
      true))
      duplicate = true;
  }

  if(!duplicate)
    *targets = astlist_push(*targets, ast_dup(nominal));

  return true;
}

static bool merge_concrete_targets(pass_opt_t* opt, astlist_t** dst,
  astlist_t* src)
{
  for(astlist_t* p = src; p != NULL; p = astlist_next(p))
  {
    if(!add_concrete_target(opt, astlist_data(p), dst))
      return false;
  }

  return true;
}

// Collects the concrete nominal target(s) of `type` when every union branch
// and concrete intersection member identifies the same single concrete type
// (ignoring outer receiver capability). On entry, `*targets` must be NULL.
// On return, `*targets` is non-NULL if and only if the result is TARGETS_OK.
static target_status_t collect_concrete_targets(target_collect_ctx_t* ctx,
  ast_t* type, astlist_t** targets, const active_type_t* active,
  size_t* min_cycle_depth)
{
  pony_assert(*targets == NULL);

  if(type == NULL)
    return TARGETS_NONE;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return TARGETS_NONE;

      switch(ast_id(def))
      {
        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
        case TK_ACTOR:
          *targets = astlist_push(NULL, ast_dup(type));
          return TARGETS_OK;

        default:
          return TARGETS_NONE;
      }
    }

    case TK_UNIONTYPE:
    {
      if(ast_child(type) == NULL)
        return TARGETS_NONE;

      astlist_t* local = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        astlist_t* child_targets = NULL;
        target_status_t s = collect_concrete_targets(ctx, child, &child_targets,
          active, min_cycle_depth);

        // A conflicting intersection inside one union arm does not make an
        // enclosing intersection contradictory: (U | bottom) = U, not bottom.
        if(s != TARGETS_OK)
        {
          free_concrete_targets(local);
          return TARGETS_NONE;
        }

        bool merged = merge_concrete_targets(ctx->opt, &local, child_targets);
        free_concrete_targets(child_targets);

        if(!merged)
        {
          free_concrete_targets(local);
          return TARGETS_NONE;
        }
      }

      *targets = astlist_reverse(local);
      return TARGETS_OK;
    }

    case TK_ISECTTYPE:
    {
      astlist_t* local = NULL;
      bool found = false;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        astlist_t* child_targets = NULL;
        target_status_t s = collect_concrete_targets(ctx, child, &child_targets,
          active, min_cycle_depth);

        if(s == TARGETS_CONFLICT)
        {
          free_concrete_targets(local);
          return TARGETS_CONFLICT;
        }

        if(s == TARGETS_NONE)
          continue;

        bool merged = merge_concrete_targets(ctx->opt, &local, child_targets);
        free_concrete_targets(child_targets);

        if(!merged)
        {
          free_concrete_targets(local);
          return TARGETS_CONFLICT;
        }

        found = true;
      }

      if(!found)
        return TARGETS_NONE;

      *targets = astlist_reverse(local);
      return TARGETS_OK;
    }

    case TK_ARROW:
      return collect_concrete_targets(ctx, ast_childidx(type, 1), targets,
        active, min_cycle_depth);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      const void* cached_ptr = NULL;

      if(alias_memo_get(ctx->memo, type, &cached_ptr))
      {
        const cached_targets_t* entry = (const cached_targets_t*)cached_ptr;

        if(entry->status == TARGETS_OK)
          *targets = dup_concrete_targets(entry->targets);

        return entry->status;
      }

      bool is_tp = (ast_id(type) == TK_TYPEPARAMREF);

      for(const active_type_t* cur = active; cur != NULL; cur = cur->prev)
      {
        bool match = is_tp ?
          ((ast_id(cur->type) == TK_TYPEPARAMREF) &&
            (ast_data(cur->type) == ast_data(type))) :
          ((ast_id(cur->type) == TK_TYPEALIASREF) &&
            type_same_tree(cur->type, type));

        if(match)
        {
          if(cur->depth < *min_cycle_depth)
            *min_cycle_depth = cur->depth;

          return TARGETS_NONE;
        }
      }

      ast_t* inner = NULL;

      if(is_tp)
      {
        if(ast_data(type) == NULL)
          return TARGETS_NONE;

        inner = typeparam_constraint(type);
      } else {
        inner = typealias_unfold_nested(type);
      }

      if(inner == NULL)
        return TARGETS_NONE;

      active_type_t node = {type, (active != NULL) ? (active->depth + 1) : 0,
        active};
      astlist_t* own_targets = NULL;
      size_t child_min_cycle = SIZE_MAX;
      target_status_t s = collect_concrete_targets(ctx, inner, &own_targets,
        &node, &child_min_cycle);

      if(!is_tp)
        ast_free_unattached(inner);

      if(child_min_cycle >= node.depth)
      {
        // Result did not depend on any ancestor strictly above `node`, so it
        // is valid across every path and can be memoized.
        cached_targets_t* entry = POOL_ALLOC(cached_targets_t);
        entry->status = s;
        entry->targets = own_targets;
        entry->next = ctx->cached;
        ctx->cached = entry;
        alias_memo_add(&ctx->memo, type, entry);

        if(s == TARGETS_OK)
          *targets = dup_concrete_targets(own_targets);
      } else {
        if(child_min_cycle < *min_cycle_depth)
          *min_cycle_depth = child_min_cycle;

        if(s == TARGETS_OK)
          *targets = own_targets;
      }

      return s;
    }

    default:
      return TARGETS_NONE;
  }
}

// The FINAL_* flags for running the method `name` with the type arguments
// `typeargs` on a receiver of type `type`. `args` is as for
// check_omitted_send.
static int check_receiver_send(pass_opt_t* opt, ast_t* type, const char* name,
  ast_t* typeargs, ast_t* args, final_check_t* check)
{
  target_collect_ctx_t ctx = {opt, NULL, NULL};
  astlist_t* targets = NULL;
  size_t min_cycle_depth = SIZE_MAX;
  target_status_t status = collect_concrete_targets(&ctx, type, &targets, NULL,
    &min_cycle_depth);
  target_collect_ctx_free(&ctx);

  // If the receiver does not identify a single concrete type, we can't be
  // certain of what all implementations of the method do. Leave as might send.
  if(status != TARGETS_OK)
    return FINAL_MAY_SEND;

  bool was_stopped = check->stopped;
  bool any_stopped = was_stopped;
  int r = FINAL_NO_SEND;

  for(astlist_t* p = targets; p != NULL; p = astlist_next(p))
  {
    check->stopped = was_stopped;
    r |= check_named_method_send(opt, astlist_data(p), name, typeargs, args,
      check);
    any_stopped |= check->stopped;
  }

  check->stopped = any_stopped;
  free_concrete_targets(targets);
  return r;
}

static bool check_pattern_send(ast_t* pattern, void* arg)
{
  case_send_ctx_t* c = (case_send_ctx_t*)arg;
  c->result |= check_receiver_send(c->opt, ast_type(pattern),
    stringtab(c->opt->strtab, "eq"), NULL, pattern, c->check);
  return true;
}

static bool show_pattern_send(ast_t* pattern, void* arg)
{
  // The marks of the case come from a check with TYPEARGS_ALL.
  case_send_ctx_t* c = (case_send_ctx_t*)arg;
  c->check->used = TYPEARGS_ALL;
  c->check->stopped = false;
  c->result = FINAL_NO_SEND;
  check_pattern_send(pattern, c);

  if((c->result & FINAL_CAN_SEND) != 0)
    ast_error_continue(c->opt->check.errors, pattern,
      "a message can be sent here, in the eq method of this pattern");
  else if((c->result & FINAL_MAY_SEND) != 0)
    ast_error_continue(c->opt->check.errors, pattern,
      "a message might be sent here, in the eq method of this pattern");

  return true;
}

// The match runs the eq method of each value in the pattern of `ast`, a case.
static int check_case_send(pass_opt_t* opt, ast_t* ast, final_check_t* check)
{
  case_send_ctx_t ctx = {opt, check, FINAL_NO_SEND};
  visit_value_patterns(ast_child(ast), check_pattern_send, &ctx);
  return ctx.result;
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
  ast_t* effective_type = method_ref_effective_receiver_type(lhs, type, opt);
  ast_t* args = (ast_id(ast) == TK_CALL) ? ast_childidx(ast, 1) : ast;
  int r = check_receiver_send(opt, effective_type, ast_name(method), typeargs,
    args, check);

  if(effective_type != type)
    ast_free_unattached(effective_type);

  return r;
}

// The FINAL_* flags for what `ast`, which is_checked, runs. Sets its send mark.
static int check_run_send(pass_opt_t* opt, ast_t* ast, final_check_t* check,
  bool in_final)
{
  int (*check_send)(pass_opt_t*, ast_t*, final_check_t*) =
    (ast_id(ast) == TK_FFICALL) ? check_ffi_call_send :
    (ast_id(ast) == TK_CASE) ? check_case_send : check_call_send;
  visited_t* of_type = check->of_type;

  if(in_final)
  {
    check->used = TYPEARGS_OF_TYPE;
    check->stopped = false;
  }

  int r = check_send(opt, ast, check);

  if(in_final && ((r & (FINAL_CAN_SEND | FINAL_MAY_SEND)) != 0))
  {
    // These flags aren't part of the result.
    visited_free(check->of_type, of_type);
    check->of_type = of_type;
    check->used = TYPEARGS_ALL;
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
  } else if(((r & FINAL_CAN_SEND) != 0) && (check->used == TYPEARGS_ALL)) {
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
  final_check_t check = {NULL, NULL, NULL, TYPEARGS_OF_TYPE, false, 0,
    SIZE_MAX, NULL};
  int r = check_body_send(opt, body, &check, true);
  bool ok = (r & (FINAL_CAN_SEND | FINAL_MAY_SEND)) == 0;

  if(!ok)
  {
    ast_error(opt->check.errors, fun,
      "_final cannot create actors or send messages");
    show_send(opt, body, &check);
  }

  while(check.open != NULL)
  {
    open_visited_t* next = check.open->next;
    POOL_FREE(open_visited_t, check.open);
    check.open = next;
  }

  visited_free(check.of_type, NULL);
  visited_free(check.all, NULL);

  while(check.omitting != NULL)
  {
    omitting_t* next = check.omitting->next;
    ast_free(check.omitting->version);
    POOL_FREE(omitting_t, check.omitting);
    check.omitting = next;
  }

  return ok;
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
