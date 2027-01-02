#include "call.h"
#include "array.h"
#include "lambda.h"
#include "../pass/traits.h"
#include "infer.h"
#include "postfix.h"
#include "control.h"
#include "literal.h"
#include "operator.h"
#include "reference.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/lexer.h"
#include "../pkg/ifdef.h"
#include "../pkg/package.h"
#include "../pass/expr.h"
#include "../pass/sugar.h"
#include "../type/alias.h"
#include "../type/cap.h"
#include "../type/assemble.h"
#include "../type/intersect.h"
#include "../type/isect.h"
#include "../type/guard.h"
#include "../type/lookup.h"
#include "../type/overlap.h"
#include "../type/reify.h"
#include "../type/safeto.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
#include "../type/sanitise.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

#define BARE_PARTIAL_ABSTRACT \
  "can't partially apply a bare method of an abstract type"

static bool insert_apply(pass_opt_t* opt, ast_t** astp)
{
  // Sugar .apply()
  ast_t* ast = *astp;
  AST_GET_CHILDREN(ast, lhs, positional, namedargs, question);

  ast_t* dot = ast_from(ast, TK_DOT);
  ast_add(dot, ast_from_string(ast, "apply", opt->strtab));
  ast_swap(lhs, dot);
  ast_add(dot, lhs);

  if(!expr_dot(opt, &dot))
    return false;

  return expr_call(opt, astp);
}

// Replace *astp with a node of the same kind that holds *astp and the type
// arguments. Move, not copy: see ast_take.
static void qualify_typeargs(ast_t** astp, ast_t* typeargs)
{
  ast_t* lhs = *astp;
  BUILD(qualified, lhs, NODE(ast_id(lhs), TREE(typeargs)));
  ast_swap(lhs, qualified);
  ast_add(qualified, lhs);
  *astp = qualified;
}

bool add_default_typeargs(pass_opt_t* opt, ast_t* typeparams, ast_t* typeargs)
{
  size_t written = ast_childcount(typeargs);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  for(ast_t* typearg = ast_childidx(typeargs, written); typearg != NULL;
    typearg = ast_sibling(typearg))
    ast_setflag(typearg, AST_FLAG_DEFAULT_TYPEARG);

  return true;
}

size_t written_typeargs(ast_t* typeargs)
{
  // apply_typeargs sets the data on inferred type arguments. So does
  // expr_array for the type arguments of the `Array` that it builds.
  if((typeargs == NULL) || (ast_data(typeargs) != NULL))
    return 0;

  size_t count = 0;

  for(ast_t* typearg = ast_child(typeargs); (typearg != NULL) &&
    !ast_checkflag(typearg, AST_FLAG_DEFAULT_TYPEARG);
    typearg = ast_sibling(typearg))
    count++;

  return count;
}

// The type of what `lhs` holds as its receiver, if the receiver has type
// `type`. A partial application of a function or a behaviour holds an alias.
// This leaves out the alias that an infix operator takes
// (method_ref_effective_receiver_type). Returns `type`, a new type, or NULL if
// the alias has no type. An alias of an alias can be another type, so don't
// pass a result back in.
static ast_t* captured_receiver_type(pass_opt_t* opt, ast_t* lhs, ast_t* type)
{
  if((ast_id(lhs) != TK_FUNAPP) && (ast_id(lhs) != TK_BEAPP))
    return type;

  // A bare method has no receiver to capture.
  ast_t* fun_type = ast_type(lhs);

  if((fun_type != NULL) && (ast_id(fun_type) == TK_FUNTYPE) &&
    (ast_id(ast_child(fun_type)) == TK_AT))
    return type;

  return alias(type, opt);
}

// `used`, which is `type` or what an alias made from it, as the type of a
// value. Frees `used` if it's neither `type` nor the result.
static ast_t* value_of_receiver(pass_opt_t* opt, ast_t* type, ast_t* used)
{
  if(used == NULL)
    return NULL;

  ast_t* value = fold_as_value(used, NULL, opt);

  if((value != used) && (used != type))
    ast_free_unattached(used);

  return value;
}

ast_t* partial_receiver_type(pass_opt_t* opt, ast_t* method, ast_t* type)
{
  bool captures = (ast_id(method) == TK_BE) ||
    ((ast_id(method) == TK_FUN) && (ast_id(ast_child(method)) != TK_AT));
  return value_of_receiver(opt, type, captures ? alias(type, opt) : type);
}

ast_t* called_receiver_type(pass_opt_t* opt, ast_t* lhs, ast_t* type)
{
  ast_t* captured = captured_receiver_type(opt, lhs, type);
  return value_of_receiver(opt, type, (captured != type) ? captured :
    method_ref_effective_receiver_type(lhs, type, opt));
}

bool check_method_typeargs(pass_opt_t* opt, ast_t* method, ast_t* typeargs)
{
  ast_t* type = ast_type(method);
  pony_assert(ast_id(type) == TK_FUNTYPE);

  if(!check_constraints(method, ast_childidx(type, 1), typeargs, true, opt))
    return false;

  // The expr pass checks written type arguments where they're written.
  for(ast_t* typearg = ast_childidx(typeargs, written_typeargs(typeargs));
    typearg != NULL; typearg = ast_sibling(typearg))
  {
    if(viewpoint_report_undecided(opt, method, typearg))
      return false;
  }

  return true;
}

// The function type of `fun`. Its method type parameters are still in it. The
// caller owns the type.
static ast_t* signature_of(pass_opt_t* opt, deferred_reification_t* fun)
{
  ast_t* r_fun = deferred_reify_method_def(fun, fun->ast, opt);
  ast_t* type = type_for_fun(r_fun, fun->ast);
  ast_free_unattached(r_fun);
  return type;
}

// Whether one of `params` has one of `typeparams` in a position that inference
// can use.
static bool has_bindable_param(ast_t* params, ast_t* typeparams)
{
  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    if(infer_bindable_position(ast_childidx(param, 1), typeparams))
      return true;
  }

  return false;
}

// The method that `lhs`, the method of `call`, finds, or NULL if its receiver
// can't have several members. `typeargs` is as in lookup_call. If the arguments
// of `call` stop the receiver from recovering for a member of an intersection,
// that member doesn't count. The caller frees it with deferred_reify_free.
static deferred_reification_t* method_of_members(pass_opt_t* opt, ast_t* call,
  ast_t* lhs, ast_t* typeargs)
{
  switch(ast_id(lhs))
  {
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_NEWAPP:
    case TK_FUNREF:
    case TK_BEREF:
    case TK_FUNAPP:
    case TK_BEAPP:
    case TK_FUNCHAIN:
    case TK_BECHAIN:
      break;

    default:
      return NULL;
  }

  AST_GET_CHILDREN(lhs, receiver, id);

  if(ast_id(id) != TK_ID)
    return NULL;

  ast_t* r_type = ast_type(receiver);

  if((r_type == NULL) || is_typecheck_error(r_type) ||
    (ast_id(r_type) == TK_NOMINAL))
    return NULL;

  ast_t* called = called_receiver_type(opt, lhs, r_type);

  // `x.f[U8]` has no arguments of its own to check.
  deferred_reification_t* method = (called == NULL) ? NULL :
    lookup_called(opt, (ast_id(call) == TK_CALL) ? call : NULL, lhs, called,
      ast_name(id), typeargs, false, true);

  if(called != r_type)
    ast_free_unattached(called);

  return method;
}

// Whether an argument can give a type parameter of `method`, or of a method
// that it has types from, a type argument.
static bool members_have_bindable_param(pass_opt_t* opt,
  deferred_reification_t* method)
{
  ast_t* own = deferred_reify_own_def(method, NULL, opt);
  bool bindable = has_bindable_param(ast_childidx(own, 3),
    ast_childidx(own, 2));
  ast_free_unattached(own);

  for(deferred_other_t* o = method->others; !bindable && (o != NULL);
    o = o->next)
    bindable = members_have_bindable_param(opt, o->method);

  return bindable;
}

// Whether the type arguments of a call on `lhs` come from its arguments. The
// type `(T | U8)` of a parameter joined from two members binds nothing, but the
// T of one member does.
static bool call_infers_typeargs(pass_opt_t* opt, ast_t* lhs)
{
  AST_GET_CHILDREN(ast_type(lhs), cap, typeparams, params);

  if(ast_id(typeparams) != TK_TYPEPARAMS)
    return false;

  if(has_bindable_param(params, typeparams))
    return true;

  deferred_reification_t* method = method_of_members(opt, ast_parent(lhs), lhs,
    NULL);

  if(method == NULL)
    return false;

  bool bindable = (method->others != NULL) &&
    members_have_bindable_param(opt, method);
  deferred_reify_free(method);
  return bindable;
}

// The members without type arguments whose errors to report.
typedef enum report_members_t
{
  REPORT_ALL,

  // The ones that have none because a check has no answer.
  REPORT_UNDECIDED,

  // The ones that have none whatever the missing answers are.
  REPORT_DECIDED
} report_members_t;

// How to work out the type arguments of a call on a receiver with several
// members.
typedef struct member_typeargs_t
{
  ast_t* call;
  // The type arguments that the call writes, or NULL.
  ast_t* written;
  // Whether to infer type arguments from the arguments, and not use defaults.
  ast_t* positional;
  const infer_names_t* names;
  report_members_t report;
  // Whether a member that has no type arguments because a check has no answer
  // doesn't count for now. settle_members checks it again.
  bool postpone;
  // The type arguments that the members left out by `postpone` would have.
  astlist_t* postponed;
  // The type arguments of two members that aren't the same type.
  ast_t* conflict[2];
} member_typeargs_t;

// Moves each argument that `call` still passes by name to the position that it
// has in `params`, if that's free.
static void lend_named_args(ast_t* call, ast_t* params)
{
  AST_GET_CHILDREN(call, lhs, positional, namedargs);

  for(ast_t* named = ast_child(namedargs); named != NULL;
    named = ast_sibling(named))
  {
    ast_t* slot = ast_child(positional);

    for(ast_t* param = ast_child(params); (param != NULL) && (slot != NULL);
      param = ast_sibling(param))
    {
      if((ast_name(ast_child(param)) == ast_name(ast_child(named))) &&
        (ast_id(slot) == TK_NONE))
      {
        ast_t* id = ast_pop(named);
        ast_t* arg = ast_pop(named);
        ast_append(named, id);
        ast_replace(&slot, arg);
        break;
      }

      slot = ast_sibling(slot);
    }
  }
}

// Undoes lend_named_args.
static void return_named_args(ast_t* call, ast_t* params)
{
  AST_GET_CHILDREN(call, lhs, positional, namedargs);

  for(ast_t* named = ast_child(namedargs); named != NULL;
    named = ast_sibling(named))
  {
    if(ast_childcount(named) == 2)
      continue;

    ast_t* slot = ast_child(positional);
    ast_t* param = ast_child(params);

    while(ast_name(ast_child(param)) != ast_name(ast_child(named)))
    {
      param = ast_sibling(param);
      slot = ast_sibling(slot);
    }

    ast_swap(slot, ast_from(slot, TK_NONE));
    ast_append(named, slot);
  }
}

// infer_typeargs from the arguments of `call`, for a method that has `params`.
// The names of the arguments can stand for other parameters in the method of
// another member.
static ast_t* infer_from_args(pass_opt_t* opt, ast_t* typeparams,
  ast_t* params, ast_t* call, const infer_names_t* names, bool visit_args,
  bool* undecided)
{
  bool lent = ast_id(ast_childidx(call, 2)) == TK_NAMEDARGS;

  if(lent)
    lend_named_args(call, params);

  ast_t* typeargs = infer_typeargs(opt, typeparams, NULL, params,
    ast_childidx(call, 1), lent ? NULL : ast_childidx(call, 2), call, names,
    visit_args, undecided);

  if(lent)
    return_named_args(call, params);

  return typeargs;
}

static bool report_disputed_name(pass_opt_t* opt, ast_t* call);

// infer_from_args for the signature that the members of the receiver share.
// They can still have other names. If they do, this doesn't visit an argument
// that has no type yet, as in find_members_typeargs.
static ast_t* infer_from_shared(pass_opt_t* opt, ast_t* typeparams,
  ast_t* params, ast_t* call, const infer_names_t* names, bool visit_args)
{
  if(ast_id(ast_childidx(call, 2)) != TK_NAMEDARGS)
    return infer_from_args(opt, typeparams, params, call, names, visit_args,
      NULL);

  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  ast_t* typeargs = infer_from_args(opt, typeparams, params, call, names,
    false, NULL);
  errors_free(opt->check.errors);
  opt->check.errors = errors;

  if((typeargs != NULL) || report_disputed_name(opt, call))
    return typeargs;

  return infer_from_args(opt, typeparams, params, call, names, visit_args,
    NULL);
}

static bool receiver_may_use(pass_opt_t* opt, ast_t* call, ast_t* fun);

static bool has_members(ast_t* type, bool unions);

#define OTHER_MEMBER_HINT "to use the '%s' method of another member of %s, " \
  "first assign the receiver to a variable that has the type of that member"

// The type arguments for `method`, or NULL. Sets `*undecided` to whether it's
// NULL because a check has no answer. If the receiver can't use the method, the
// answer doesn't matter. With `m->postpone`, it doesn't matter yet.
static ast_t* find_typeargs_of_method(pass_opt_t* opt, member_typeargs_t* m,
  deferred_reification_t* method, bool* undecided)
{
  *undecided = false;
  ast_t* own = deferred_reify_own_def(method, NULL, opt);
  ast_t* typeparams = ast_childidx(own, 2);
  ast_t* params = ast_childidx(own, 3);
  ast_t* typeargs;
  bool ok = true;

  if((m->positional != NULL) && has_bindable_param(params, typeparams))
  {
    typeargs = infer_from_args(opt, typeparams, params, m->call, m->names,
      false, undecided);
    ok = typeargs != NULL;
  } else {
    typeargs = (m->written != NULL) ? ast_dup(m->written) :
      ast_from(m->call, TK_TYPEARGS);
    ok = add_default_typeargs(opt, typeparams, typeargs);
  }

  if(ok && !check_constraints(m->call, typeparams, typeargs, true, opt))
  {
    ok = false;
    *undecided = typeargs_fault(typeparams, typeargs, opt) ==
      TYPEARG_UNDECIDED;
  }

  bool postponed = *undecided && m->postpone;

  if(postponed || (*undecided && !receiver_may_use(opt, m->call, own)))
    *undecided = false;

  ast_free_unattached(own);

  if(postponed)
  {
    m->postponed = astlist_push(m->postponed, typeargs);
    return NULL;
  }

  if(!ok)
  {
    ast_free_unattached(typeargs);
    return NULL;
  }

  return typeargs;
}

// Whether the arguments of a call can still show that a member of the receiver
// doesn't count. `qualify` is the reference to its method with the type
// arguments that it writes.
static bool args_decide_later(pass_opt_t* opt, ast_t* qualify, ast_t* r_type)
{
  if(ast_id(qualify) != TK_QUALIFY)
    return false;

  ast_t* call = ast_parent(qualify);

  if((ast_id(call) != TK_CALL) || (ast_child(call) != qualify))
    return false;

  AST_GET_CHILDREN(call, lhs, positional, namedargs);
  return ((ast_id(positional) != TK_NONE) || (ast_id(namedargs) != TK_NONE)) &&
    args_can_drop_members(opt, r_type);
}

// find_typeargs_of_method, but reports only the errors that `m->report`
// selects.
static ast_t* typeargs_of_method(pass_opt_t* opt, member_typeargs_t* m,
  deferred_reification_t* method, bool* undecided)
{
  if(m->report != REPORT_ALL)
  {
    errors_t* errors = opt->check.errors;
    opt->check.errors = errors_alloc();
    ast_t* typeargs = find_typeargs_of_method(opt, m, method, undecided);
    errors_free(opt->check.errors);
    opt->check.errors = errors;

    if((typeargs != NULL) || (*undecided != (m->report == REPORT_UNDECIDED)))
      return typeargs;
  }

  return find_typeargs_of_method(opt, m, method, undecided);
}

// Whether two lists of type arguments differ. Sets `*a` and `*b` to the first
// two that do.
static bool typeargs_differ(pass_opt_t* opt, ast_t* typeargs, ast_t* other,
  ast_t** a, ast_t** b)
{
  *a = ast_child(typeargs);
  *b = ast_child(other);

  while((*a != NULL) && (*b != NULL) && is_eqtype_exact(*a, *b, NULL, opt))
  {
    *a = ast_sibling(*a);
    *b = ast_sibling(*b);
  }

  return (*a != NULL) && (*b != NULL);
}

// The type arguments that all members of `method` agree on, or NULL. Each
// member of a union has to have some. A member of an intersection that has none
// doesn't count if another one has, unless it has none because a check has no
// answer: then the result is NULL. Sets `*undecided` to whether it's NULL for
// that reason. If a member of a union definitely has none, `*undecided` is
// false, even if a check for another one has no answer. The caller owns the
// result.
static ast_t* typeargs_of_members(pass_opt_t* opt, member_typeargs_t* m,
  deferred_reification_t* method, bool* undecided)
{
  ast_t* typeargs = typeargs_of_method(opt, m, method, undecided);

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
  {
    bool in_union = o->members_of == TK_UNIONTYPE;

    // The union can be a member of an intersection with the others after it.
    if(in_union && (typeargs == NULL) && !*undecided)
      continue;

    bool other_undecided;
    ast_t* other = typeargs_of_members(opt, m, o->method, &other_undecided);

    if(m->conflict[0] != NULL)
    {
      ast_free_unattached(typeargs);
      return NULL;
    }

    bool none = in_union && (other == NULL) && !other_undecided;

    if(none || *undecided || other_undecided)
    {
      ast_free_unattached(typeargs);
      ast_free_unattached(other);
      typeargs = NULL;
      *undecided = !none;
      continue;
    }

    if(other == NULL)
      continue;

    if(typeargs == NULL)
    {
      typeargs = other;
      continue;
    }

    ast_t* a;
    ast_t* b;

    if(typeargs_differ(opt, typeargs, other, &a, &b))
    {
      m->conflict[0] = ast_dup(a);
      m->conflict[1] = ast_dup(b);
      ast_free_unattached(typeargs);
      ast_free_unattached(other);
      return NULL;
    }

    ast_free_unattached(other);
  }

  return typeargs;
}

// Whether each argument that `call` passes by position has a type.
static bool args_have_types(ast_t* call)
{
  for(ast_t* arg = ast_child(ast_childidx(call, 1)); arg != NULL;
    arg = ast_sibling(arg))
  {
    if((ast_id(arg) != TK_NONE) &&
      ((ast_type(arg) == NULL) || is_typecheck_error(ast_type(arg))))
      return false;
  }

  return true;
}

// Whether inferring type arguments for the signature that the members of the
// receiver share fails only because a check has no answer. False if an argument
// has no type yet.
static bool shared_is_undecided(pass_opt_t* opt, ast_t* typeparams,
  ast_t* params, ast_t* call, const infer_names_t* names)
{
  if(!args_have_types(call))
    return false;

  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  bool undecided;
  ast_free_unattached(infer_from_args(opt, typeparams, params, call, names,
    false, &undecided));
  errors_free(opt->check.errors);
  opt->check.errors = errors;
  return undecided;
}

// typeargs_of_members, without errors.
static ast_t* try_typeargs_of_members(pass_opt_t* opt, member_typeargs_t* m,
  deferred_reification_t* method, bool* undecided)
{
  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  ast_t* typeargs = typeargs_of_members(opt, m, method, undecided);
  errors_free(opt->check.errors);
  opt->check.errors = errors;
  return typeargs;
}

// try_typeargs_of_members, but a member that has no type arguments because a
// check has no answer doesn't count for now. NULL if the default type arguments
// of such a member differ from the result: with other type arguments, the
// receiver can be unable to use the member, and then nothing checks it again.
static ast_t* postponed_typeargs_of_members(pass_opt_t* opt,
  member_typeargs_t* m, deferred_reification_t* method)
{
  bool undecided;
  m->postpone = true;
  ast_t* typeargs = try_typeargs_of_members(opt, m, method, &undecided);
  m->postpone = false;

  for(astlist_t* p = m->postponed; p != NULL; p = astlist_next(p))
  {
    ast_t* a;
    ast_t* b;

    if((typeargs != NULL) &&
      typeargs_differ(opt, typeargs, astlist_data(p), &a, &b))
    {
      ast_free_unattached(typeargs);
      typeargs = NULL;
    }

    ast_free_unattached(astlist_data(p));
  }

  astlist_free(m->postponed);
  m->postponed = NULL;

  if(typeargs != NULL)
    ast_setflag(typeargs, AST_FLAG_TYPEARGS_UNDECIDED);

  return typeargs;
}

// Whether a member of the intersection that `method` is from has type arguments
// of its own. Members that are unions or intersections don't count.
static bool any_member_has_typeargs(pass_opt_t* opt, member_typeargs_t* m,
  deferred_reification_t* method)
{
  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  bool undecided;
  ast_t* typeargs = find_typeargs_of_method(opt, m, method, &undecided);

  for(deferred_other_t* o = method->others; (typeargs == NULL) && (o != NULL);
    o = o->next)
  {
    if(o->method->others == NULL)
      typeargs = find_typeargs_of_method(opt, m, o->method, &undecided);
  }

  errors_free(opt->check.errors);
  opt->check.errors = errors;
  bool found = typeargs != NULL;
  ast_free_unattached(typeargs);
  return found;
}

bool find_members_typeargs(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* written, ast_t* positional, const infer_names_t* names,
  bool visit_args, ast_t** typeargs)
{
  *typeargs = NULL;
  deferred_reification_t* method = method_of_members(opt, call, lhs, NULL);

  if(method == NULL)
    return true;

  if(method->others == NULL)
  {
    // `lhs` can still have the signature that this member shares with others
    // that the receiver can't use for this call. If the numbers of type
    // parameters differ, this is only the first member, and
    // methods_agree_on_count has to report that.
    if((ast_id(method->ast) != TK_NEW) && !lookup_counts_differ(
      ast_type(ast_child(lhs)), ast_name(ast_childidx(lhs, 1))))
      ast_settype(lhs, signature_of(opt, method));

    deferred_reify_free(method);
    return true;
  }

  // An argument is still named if the members don't agree on a name. Then
  // the order of the members decides which parameter gives a type to an
  // argument that has none yet.
  bool disputed = (positional != NULL) &&
    (ast_id(ast_childidx(call, 2)) == TK_NAMEDARGS);

  member_typeargs_t m = {call, written, positional, names, REPORT_ALL, false,
    NULL, {NULL, NULL}};
  bool undecided;
  *typeargs = try_typeargs_of_members(opt, &m, method, &undecided);

  if(undecided && (m.conflict[0] == NULL) &&
    args_decide_later(opt, call, ast_type(ast_child(lhs))))
    *typeargs = postponed_typeargs_of_members(opt, &m, method);

  if((*typeargs == NULL) && !undecided && (m.conflict[0] == NULL) &&
    visit_args && !disputed)
  {
    // An argument without a type can be what's missing. Visiting it reports its
    // errors, so do that only once.
    AST_GET_CHILDREN(ast_type(lhs), cap, typeparams, params);

    // At least one member has no type arguments whatever the missing answers
    // are, or needs the type of an argument that has none yet. An error about a
    // missing answer would hide that.
    if(!shared_is_undecided(opt, typeparams, params, call, names))
    {
      ast_t* joined = infer_from_args(opt, typeparams, params, call, names,
        true, NULL);

      if(joined == NULL)
      {
        deferred_reify_free(method);
        return false;
      }

      ast_free_unattached(joined);
      *typeargs = try_typeargs_of_members(opt, &m, method, &undecided);
    }
  }

  if(m.conflict[0] != NULL)
  {
    ast_error(opt->check.errors, call, "the '%s' methods of %s need different "
      "type arguments: %s and %s", ast_name(ast_childidx(lhs, 1)),
      ast_print_type(ast_type(ast_child(lhs)), opt->strtab),
      ast_print_type(m.conflict[0], opt->strtab),
      ast_print_type(m.conflict[1], opt->strtab));
    ast_error_continue(opt->check.errors, call,
      "write the type arguments to choose one");
    ast_free_unattached(m.conflict[0]);
    ast_free_unattached(m.conflict[1]);
  } else if((*typeargs == NULL) &&
    !(disputed && report_disputed_name(opt, call))) {
    // Again, for the errors.
    m.report = undecided ? REPORT_UNDECIDED : REPORT_DECIDED;
    typeargs_of_members(opt, &m, method, &undecided);

    // If the type arguments come from the arguments and one of those has no
    // type, the error can be about that.
    if((m.report == REPORT_UNDECIDED) &&
      ((positional == NULL) || args_have_types(call)) &&
      (ast_id(method->ast) != TK_NEW) &&
      has_members(ast_type(ast_child(lhs)), false) &&
      any_member_has_typeargs(opt, &m, method))
      ast_error_continue(opt->check.errors, call, OTHER_MEMBER_HINT,
        ast_name(ast_childidx(lhs, 1)),
        ast_print_type(ast_type(ast_child(lhs)), opt->strtab));
  }

  deferred_reify_free(method);

  if(*typeargs == NULL)
    return false;

  method = method_of_members(opt, call, lhs, *typeargs);

  if(method != NULL)
  {
    ast_t* type = signature_of(opt, method);

    if(ast_id(method->ast) == TK_NEW)
    {
      // As in method_access, this makes an object of the receiver's type.
      bool bare_error = false;
      ast_t* made = typeparam_constructor_result(opt,
        ast_type(ast_child(lhs)), ast_id(ast_child(type)), lhs, &bare_error);

      if(bare_error)
      {
        ast_free_unattached(type);
        deferred_reify_free(method);
        ast_free_unattached(*typeargs);
        *typeargs = NULL;
        return false;
      }

      if(made != NULL)
      {
        ast_t* result = ast_childidx(type, 3);
        ast_replace(&result, made);
      }
    }

    ast_settype(lhs, type);
    deferred_reify_free(method);
  }

  return true;
}

bool method_check_type_params(pass_opt_t* opt, ast_t** astp)
{
  ast_t* lhs = *astp;
  ast_t* type = ast_type(lhs);

  if(is_typecheck_error(type))
    return false;

  ast_t* typeparams = ast_childidx(type, 1);
  pony_assert(ast_id(type) == TK_FUNTYPE);

  if(ast_id(typeparams) == TK_NONE)
    return true;

  ast_t* typeargs;

  if(!find_members_typeargs(opt, ast_parent(lhs), lhs, NULL, NULL, NULL,
    false, &typeargs))
    return false;

  type = ast_type(lhs);
  typeparams = ast_childidx(type, 1);

  if(typeargs == NULL)
  {
    typeargs = ast_from(ast_parent(lhs), TK_TYPEARGS);

    if(!add_default_typeargs(opt, typeparams, typeargs))
    {
      ast_free_unattached(typeargs);
      return false;
    }
  }

  if(!check_method_typeargs(opt, lhs, typeargs))
  {
    ast_free_unattached(typeargs);
    return false;
  }

  type = reify(type, typeparams, typeargs, opt, true);
  typeparams = ast_childidx(type, 1);
  ast_replace(&typeparams, ast_from(typeparams, TK_NONE));

  qualify_typeargs(astp, typeargs);
  ast_settype(*astp, type);

  return true;
}

bool apply_typeargs(pass_opt_t* opt, ast_t** astp, ast_t* typeargs,
  ast_t* inferred_from)
{
  ast_t* lhs = *astp;
  ast_t* type = ast_type(lhs);

  if(is_typecheck_error(type))
  {
    ast_free_unattached(typeargs);
    return false;
  }

  ast_t* typeparams = ast_childidx(type, 1);
  pony_assert(ast_id(type) == TK_FUNTYPE);

  if(inferred_from != NULL)
    ast_setdata(typeargs, inferred_from);

  if(!check_method_typeargs(opt, lhs, typeargs))
  {
    if(inferred_from != NULL)
    {
      ast_t* tp = ast_child(inferred_from);
      ast_t* ta = ast_child(typeargs);

      while(tp != NULL && ta != NULL)
      {
        if(ast_line(ta) != ast_line(lhs) || ast_pos(ta) != ast_pos(lhs))
        {
          ast_error_continue(opt->check.errors, ta,
            "'%s' was inferred as %s from this argument",
            ast_name(ast_child(tp)),
            ast_print_type(ta, opt->strtab));
        }

        tp = ast_sibling(tp);
        ta = ast_sibling(ta);
      }
    }

    ast_free_unattached(typeargs);
    return false;
  }

  type = reify(type, typeparams, typeargs, opt, true);
  typeparams = ast_childidx(type, 1);
  ast_replace(&typeparams, ast_from(typeparams, TK_NONE));

  qualify_typeargs(astp, typeargs);
  ast_settype(*astp, type);

  return true;
}

static bool place_args_to_infer(pass_opt_t* opt, ast_t* call, ast_t* params);

static ast_t* method_receiver_type(ast_t* method);

// Whether a method of `type` can come from several members of an intersection
// or, with `unions`, of a union.
static bool has_members(ast_t* type, bool unions)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return unions;

    case TK_ISECTTYPE:
      return true;

    case TK_ARROW:
      return has_members(ast_childidx(type, 1), unions);

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);
      return (constraint != NULL) && has_members(constraint, unions);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool result = (unfolded != NULL) && has_members(unfolded, unions);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

// The type arguments that the arguments of `call` give for its method. Returns
// NULL after reporting an error. `visit_args` is as in infer_typeargs. Can give
// the method reference the signature that its members have with the result. The
// caller frees the result.
static ast_t* infer_method_typeargs(pass_opt_t* opt, ast_t* call,
  bool visit_args)
{
  ast_t* method_name = ast_childidx(ast_child(call), 1);
  const char* callee_name =
    (method_name != NULL && ast_id(method_name) == TK_ID) ?
    ast_name(method_name) : "apply";

  // Other type arguments can change which members of an intersection count, and
  // whether the members of a union agree. So keeping one more default could
  // make a call an error that compiles without it.
  bool partial_app = call_is_partial_app(opt, call);
  infer_names_t names = {.method = callee_name, .owner = callee_name,
    .strict = partial_app ||
      has_members(method_receiver_type(ast_child(call)), true),
    .partial_app = partial_app};

  AST_GET_CHILDREN(call, lhs, positional);
  ast_t* typeargs;

  if(!find_members_typeargs(opt, call, lhs, NULL, positional, &names,
    visit_args, &typeargs))
    return NULL;

  if(typeargs != NULL)
    return typeargs;

  AST_GET_CHILDREN(ast_type(lhs), cap, typeparams, params);
  return infer_from_shared(opt, typeparams, params, call, &names, visit_args);
}

static bool method_infer_type_params(pass_opt_t* opt, ast_t** astp)
{
  ast_t* lhs = *astp;
  ast_t* type = ast_type(lhs);

  if(is_typecheck_error(type))
    return false;

  pony_assert(ast_id(type) == TK_FUNTYPE);
  ast_t* typeparams = ast_childidx(type, 1);

  if(ast_id(typeparams) == TK_NONE)
    return true;

  AST_GET_CHILDREN(type, cap, tp_node, params, result);

  ast_t* call = ast_parent(lhs);

  if(!place_args_to_infer(opt, call, params))
    return false;

  ast_t* typeargs = infer_method_typeargs(opt, call, false);

  if(typeargs == NULL)
    return false;

  return apply_typeargs(opt, astp, typeargs, ast_childidx(ast_type(lhs), 1));
}

static bool extend_positional_args(pass_opt_t* opt, ast_t* params,
  ast_t* positional)
{
  // Fill out the positional args to be as long as the param list.
  size_t param_len = ast_childcount(params);
  size_t arg_len = ast_childcount(positional);

  // place_args_to_infer can have filled them out for the longest method of an
  // intersection, whose type parameters then ruled it out.
  while((arg_len > param_len) &&
    (ast_id(ast_childlast(positional)) == TK_NONE))
  {
    ast_remove(ast_childlast(positional));
    arg_len--;
  }

  if(arg_len > param_len)
  {
    ast_error(opt->check.errors, positional, "too many arguments");
    ast_error_continue(opt->check.errors, params, "definition is here");
    return false;
  }

  while(arg_len < param_len)
  {
    ast_setid(positional, TK_POSITIONALARGS);
    ast_append(positional, ast_from(positional, TK_NONE));
    arg_len++;
  }

  return true;
}

static ast_t* method_receiver(ast_t* method)
{
  return ast_child(method_ref_unqualified(method));
}

static ast_t* method_receiver_type(ast_t* method)
{
  return ast_type(method_receiver(method));
}

// Marks an argument that has_own_type is true for.
#define OWN_TYPE_ANNOTATION "ponyint_own_type"

static guard_rel_t recover_allows_method(pass_opt_t* opt, ast_t* call,
  token_id cap, ast_t* result, bool all, undecided_cause_t* cause);

// Whether the receiver of `call` has the capability to run `m`, which comes
// from a lookup in the called_receiver_type of `call`. If the receiver
// has to recover for that, the arguments that have a type of their own, and the
// result, have to allow it. An object of a union can run any member's method,
// so there they don't rule one out.
static bool call_may_run(pass_opt_t* opt, ast_t* call, found_method_t* m)
{
  // A constructor, a behaviour and a bare function need no capability.
  if(!method_checks_receiver(m->method))
    return true;

  ast_t* lhs = ast_child(call);

  // `called_on` has the union's member too.
  bool in_union = m->called_on->next != NULL;
  ast_t* fun = deferred_reify_method_def(m->reify, m->method, opt);
  bool ok = false;

  for(called_on_t* t = m->called_on; !ok && (t != NULL); t = t->next)
  {
    ast_t* type = called_on_type(t, opt);
    ok = in_union ?
      receiver_type_may_call(opt, call, lhs, type, ast_id(ast_child(fun)),
        true) :
      (call_may_use_method(opt, call, type, fun, method_ref_typeargs(lhs),
        false, NULL) == GUARD_REL_YES);

    if(type != t->type)
      ast_free_unattached(type);
  }

  ast_free_unattached(fun);
  return ok;
}

// The methods that `call` can run, NULL if its receiver can't have several
// members. With `fits`, only those that its type arguments fit. The caller
// frees the list with astlist_free.
static astlist_t* runnable_methods(pass_opt_t* opt, ast_t* call, bool fits)
{
  ast_t* lhs = ast_child(call);

  switch(ast_id(lhs))
  {
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_NEWAPP:
    case TK_FUNREF:
    case TK_BEREF:
    case TK_FUNAPP:
    case TK_BEAPP:
    case TK_FUNCHAIN:
    case TK_BECHAIN:
      break;

    default:
      // The method isn't looked up yet. This is a constructor of a concrete
      // type.
      return NULL;
  }

  ast_t* method = method_ref_unqualified(lhs);
  AST_GET_CHILDREN(method, receiver, id);
  ast_t* r_type = ast_type(receiver);

  if((r_type == NULL) || is_typecheck_error(r_type) ||
    (ast_id(r_type) == TK_NOMINAL))
    return NULL;

  ast_t* called = called_receiver_type(opt, lhs, r_type);

  if(called == NULL)
    return NULL;

  ast_t* typeargs = method_ref_typeargs(lhs);
  size_t count = ast_childcount((typeargs != NULL) ? typeargs :
    ast_childidx(ast_type(lhs), 1));
  found_method_t* found = lookup_methods(opt, method, called, ast_name(id),
    typeargs, (fits && (typeargs != NULL)) ? count : 0);
  astlist_t* methods = NULL;

  for(found_method_t* m = found; m != NULL; m = m->next)
  {
    if((!fits || (ast_childcount(ast_childidx(m->method, 2)) == count)) &&
      call_may_run(opt, call, m))
      methods = astlist_append(methods, m->method);
  }

  found_method_free(found);

  if(called != r_type)
    ast_free_unattached(called);

  return methods;
}

// The methods that `call` gets its signature from, as in runnable_methods.
static astlist_t* called_methods(pass_opt_t* opt, ast_t* call)
{
  return runnable_methods(opt, call, true);
}

// Whether all of the methods that `call` can run have the same number of type
// parameters, or of parameters if `typeparams` is false. Reports an error if
// they don't.
static bool methods_agree_on_count(pass_opt_t* opt, ast_t* call,
  bool typeparams)
{
  ast_t* method = method_ref_unqualified(ast_child(call));
  ast_t* r_type = ast_type(ast_child(method));

  // Finding the methods can take long, so only do that when it matters.
  if((r_type == NULL) || is_typecheck_error(r_type) ||
    !lookup_counts_differ(r_type, ast_name(ast_childidx(method, 1))))
    return true;

  astlist_t* methods = runnable_methods(opt, call, !typeparams);

  if(methods == NULL)
    return true;

  size_t index = typeparams ? 2 : 3;
  ast_t* first = astlist_data(methods);

  for(astlist_t* m = astlist_next(methods); m != NULL; m = astlist_next(m))
  {
    ast_t* other = astlist_data(m);

    if(ast_childcount(ast_childidx(first, index)) ==
      ast_childcount(ast_childidx(other, index)))
      continue;

    ast_t* lhs = ast_child(call);
    ast_t* id = ast_childidx(method, 1);
    errorframe_t frame = NULL;
    ast_error_frame(&frame, id, "can't use '%s' of %s: the '%s' methods don't "
      "have the same number of %sparameters", ast_name(id),
      ast_print_type(method_receiver_type(lhs), opt->strtab), ast_name(id),
      typeparams ? "type " : "");
    ast_error_frame(&frame, first, "one method is here");
    ast_error_frame(&frame, other, "another method is here");
    errorframe_report(&frame, opt->check.errors);
    astlist_free(methods);
    return false;
  }

  astlist_free(methods);
  return true;
}

// Whether `arg` has a type that args_type_safe can rely on without depending on
// which parameter `arg` is checked against. An iftype whose branches don't form
// a valid type has only the parameter's.
static bool arg_has_own_type(pass_opt_t* opt, ast_t* arg)
{
  return (ast_type(arg) != NULL) &&
    ast_has_annotation(arg, OWN_TYPE_ANNOTATION, opt->strtab) &&
    !iftype_used_declared_target(arg);
}

// The argument after `arg` of a call, or the first one if `arg` is NULL. The
// ones with a name that don't have a position in `positional` yet are last.
static ast_t* next_arg(ast_t* positional, ast_t* arg)
{
  ast_t* named;

  if((arg == NULL) || (ast_parent(arg) == positional))
  {
    ast_t* next = (arg == NULL) ? ast_child(positional) : ast_sibling(arg);

    if(next != NULL)
      return next;

    ast_t* namedargs = ast_sibling(positional);
    named = (ast_id(namedargs) == TK_NAMEDARGS) ? ast_child(namedargs) : NULL;
  } else {
    named = ast_sibling(ast_parent(arg));
  }

  return (named != NULL) ? ast_childidx(named, 1) : NULL;
}

// Whether each argument of a call has a type of its own.
static bool args_have_own_types(pass_opt_t* opt, ast_t* positional)
{
  for(ast_t* arg = next_arg(positional, NULL); arg != NULL;
    arg = next_arg(positional, arg))
  {
    if((ast_id(arg) != TK_NONE) && !arg_has_own_type(opt, arg))
      return false;
  }

  return true;
}

typedef enum arg_fit_t
{
  ARG_FIT_NONE,
  ARG_FIT_OK,
  ARG_FIT_IFTYPE_UNRETYPED,
  ARG_FIT_ERROR,
} arg_fit_t;

// Whether `arg` fits `p_type`. With `retype_control` true, a control-flow `arg`
// that fits only branch by branch is retyped to `*required`, and this returns
// ARG_FIT_OK. With it false, only an iftype is checked branch by branch. The
// iftype isn't retyped, and this returns ARG_FIT_IFTYPE_UNRETYPED. An iftype
// without a valid type of its own is always checked branch by branch. Returns
// ARG_FIT_ERROR when an indeterminate constructor-recovery error is reported.
//
// If param_types_dont_combine holds for `p_type`, `arg` has to fit each member
// of it, and is never retyped. `*required` is then that of the last member
// checked, and `*recovered` is NULL, because a constructor call isn't
// recovered for a member. `member` is whether `p_type` is such a member.
static arg_fit_t arg_fits_param_impl(pass_opt_t* opt, ast_t* arg,
  ast_t* p_type, bool is_bare, bool retype_control, bool member,
  ast_t** required, ast_t** recovered, errorframe_t* errorf)
{
  *required = consume_type(p_type, TK_NONE, false, NULL, opt);
  *recovered = NULL;

  if(param_types_dont_combine(opt, p_type, *required))
  {
    // The types that a union's members take don't always have a valid
    // intersection: a ref and a val don't, and neither do a trait and a union.
    // A value can still fit each of them, as an iso^ fits a ref and a val.
    // Check an iftype against every member without retyping so receiver-cap,
    // chain, and recover checks still inspect the branch types.
    arg_fit_t result = ARG_FIT_OK;

    for(ast_t* child = ast_child(p_type);
      (result != ARG_FIT_NONE) && (result != ARG_FIT_ERROR) && (child != NULL);
      child = ast_sibling(child))
    {
      ast_free_unattached(*required);
      ast_free_unattached(*recovered);
      arg_fit_t child_fit = arg_fits_param_impl(opt, arg, child, is_bare,
        false, true, required, recovered, errorf);

      if(child_fit != ARG_FIT_OK)
        result = child_fit;
    }

    return result;
  }

  if(*required == NULL)
    return ARG_FIT_NONE;

  // If this is true, `arg` can have a type that isn't valid. It can also have a
  // type that the parameter no longer has, if the call ruled out part of the
  // parameter's type after `arg` got its type. Check only the branches then.
  bool no_own_type = iftype_used_declared_target(arg);

  // Each branch was checked where the method is declared, for any type
  // argument. With the ones of this call, a branch that they rule out doesn't
  // have to fit.
  if(no_own_type && ast_has_annotation(arg, COPIED_DEFAULT_ANNOTATION,
    opt->strtab))
    return ARG_FIT_OK;

  bool indet_err = false;
  ast_t* resolved = NULL;
  *recovered = member ? NULL :
    recovered_newref_type_resolved(*required, arg, &indet_err, &resolved, opt);

  if(indet_err)
  {
    ast_free_unattached(resolved);
    return ARG_FIT_ERROR;
  }

  bool direct_fits = false;

  if(!no_own_type)
  {
    if((*recovered != NULL) &&
      newref_recovered_fits(arg, *recovered, *required, resolved, is_bare,
        NULL, opt))
    {
      direct_fits = true;
    } else {
      ast_free_unattached(*recovered);
      *recovered = NULL;
      direct_fits = value_type_fits(ast_type(arg), *required, is_bare, errorf,
        opt);
    }
  }

  ast_free_unattached(resolved);

  if(direct_fits)
  {
    if(!member && newref_target_may_be_indeterminate(*required))
    {
      ast_t* control = retype_control ?
        control_of_value(arg, opt) : iftype_of_value(arg);

      if((control != NULL) &&
        !control_check_newref_indeterminate_in(opt, control, *required, NULL))
        return ARG_FIT_ERROR;
    }

    return ARG_FIT_OK;
  }

  control_fit_t fit = member ?
    (is_bare ? CONTROL_FIT_BARE_MEMBER : CONTROL_FIT_MEMBER) :
    (is_bare ? CONTROL_FIT_BARE : CONTROL_FIT_NORMAL);

  control_value_fit_t res = retype_control ?
    control_retype_to_fit_ex(opt, arg, *required, fit, false, errorf) :
    iftype_fits_ex(opt, arg, *required, fit, false, errorf);

  if(res == CONTROL_VALUE_FIT_OK)
    return retype_control ? ARG_FIT_OK : ARG_FIT_IFTYPE_UNRETYPED;

  if(res == CONTROL_VALUE_FIT_ERROR)
    return ARG_FIT_ERROR;

  return (!no_own_type && value_fits_by_constraints(opt, arg, ast_type(arg),
    *required, errorf)) ? ARG_FIT_OK : ARG_FIT_NONE;
}

// Whether an alias of a value of type `type` fits in `need`.
static bool alias_fits(pass_opt_t* opt, ast_t* type, ast_t* need)
{
  ast_t* aliased = alias(type, opt);
  bool ok = is_subtype(aliased, need, NULL, opt);

  if(aliased != type)
    ast_free_unattached(aliased);

  return ok;
}

// Whether the field in which a partial application stores `arg` has the type of
// the parameter instead of the argument's own type. `type` is the type of the
// argument, and `own` the type that the field would have for it, or NULL if the
// lambda's class can't have such a field. The parameter's type is `inside`
// where the call is, and `written` in the lambda's class. `narrowed` is whether
// `inside` names a type parameter that an enclosing iftype narrows, and the
// argument's type outside the iftypes is known (leaving_type_unknown).
//
// It does in three cases:
// - `arg` is an iftype whose own type wasn't valid, but that waited for a type
//   argument, or whose branches fit its declared target or each of the types
//   that a union's members take.
// - It is `narrowed`, and either the lambda's class can't name the argument's
//   type or a read of that field wouldn't fit in the parameter outside the
//   iftype.
// - The argument only fits because of what the constraints of its type
//   parameters say together. The lambda's class only has the type parameters
//   that it names, so the argument might not fit there.
static bool field_takes_param_type(pass_opt_t* opt, ast_t* arg, ast_t* type,
  ast_t* own, ast_t* inside, ast_t* written, bool narrowed)
{
  return iftype_used_declared_target(arg) ||
    (narrowed && ((own == NULL) || !alias_fits(opt, own, written))) ||
    ((own != NULL) && !alias_fits(opt, own, inside) &&
      (fits_by_constraints(type, inside, arg, NULL, opt) == GUARD_REL_YES));
}

// Whether `arg`, which arg_fits_param_impl rejects, would pass if it were
// consumed. The first four parameters and `member` are as for
// arg_fits_param_impl. A partial application stores `arg` in a field and passes
// an alias of the field.
static bool consumed_arg_fits(pass_opt_t* opt, ast_t* arg, ast_t* p_type,
  bool is_bare, bool member, bool partial)
{
  ast_t* required = consume_type(p_type, TK_NONE, false, NULL, opt);
  bool ok = required != NULL;

  if(param_types_dont_combine(opt, p_type, required))
  {
    ok = true;

    for(ast_t* child = ast_child(p_type); ok && (child != NULL);
      child = ast_sibling(child))
      ok = consumed_arg_fits(opt, arg, child, is_bare, true, partial);
  } else if(ok) {
    ast_t* consumed = consumed_value_type(opt, arg, member ? NULL : required);
    ok = (consumed != NULL) &&
      (value_type_fits(consumed, required, is_bare, NULL, opt) ||
      value_fits_by_constraints(opt, arg, consumed, required, NULL));

    if(ok && partial)
    {
      leaving_fault_t fault = LEAVING_FAULT_NONE;
      ast_t* field = captured_value_type(opt, consumed, arg, &fault);
      ast_t* own = is_typecheck_error(field) ? NULL : field;
      bool narrowed = typeparam_names_enclosing_narrowing(p_type, arg);
      ast_t* kept = field_takes_param_type(opt, arg, consumed, own, p_type,
        p_type, narrowed && !leaving_type_unknown(&fault)) ? p_type : own;
      ok = (kept != NULL) && alias_fits(opt, kept, required);
      ast_free_unattached(field);
    }

    ast_free_unattached(consumed);
  }

  ast_free_unattached(required);
  return ok;
}

static ast_t* make_explicit_typeparam_cap(ast_t* leaf, token_id cap,
  token_id eph, ast_t* pos);

static ast_t* constructable_tp_leaf(ast_t* type)
{
  if(type == NULL)
    return NULL;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    return ((def != NULL) && is_constructable(def)) ? type : NULL;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    ast_t* first = NULL;

    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      ast_t* leaf = constructable_tp_leaf(child);

      if(leaf == NULL)
        return NULL;

      if(first == NULL)
        first = leaf;
      else if(ast_data(leaf) != ast_data(first))
        return NULL;
    }

    return first;
  }

  return NULL;
}

// Adds to `errorf` that an explicit `recover` helps, if `arg` is a constructor
// call or an array literal that would fit each member of `p_type` as an iso^,
// and the members can't be combined into one type that `arg` is recovered to
// automatically.
static void note_explicit_recover_fits(pass_opt_t* opt, ast_t* arg,
  ast_t* p_type, bool is_bare, errorframe_t* errorf)
{
  if((errorf == NULL) || (ast_id(p_type) != TK_ISECTTYPE))
    return;

  ast_t* arg_type = ast_type(arg);
  ast_t* iso = NULL;

  if(ast_id(arg_type) == TK_NOMINAL)
  {
    iso = ast_dup(arg_type);
    ast_setid(ast_childidx(iso, 3), TK_ISO);
    ast_setid(ast_childidx(iso, 4), TK_EPHEMERAL);
  }
  else
  {
    ast_t* tp_leaf = constructable_tp_leaf(arg_type);

    if(tp_leaf == NULL)
      return;

    iso = make_explicit_typeparam_cap(tp_leaf, TK_ISO, TK_EPHEMERAL, arg);
  }

  ast_t* recovered = NULL;
  ast_t* value = arg;

  while((ast_id(value) == TK_SEQ) &&
    (array_literal_constructor(value) == NULL))
    value = ast_childlast(value);

  if(ast_id(value) != TK_SEQ)
    recovered = recovered_newref_type_try_at(iso, arg, arg, opt);
  else if((ast_id(iso) == TK_NOMINAL) &&
    sendable(ast_child(ast_childidx(iso, 2)), opt))
    recovered = ast_dup(iso);

  ast_free_unattached(iso);

  if(recovered == NULL)
    return;

  bool fits = true;

  for(ast_t* m = ast_child(p_type); fits && (m != NULL); m = ast_sibling(m))
  {
    ast_t* required = consume_type(m, TK_NONE, false, NULL, opt);
    fits = (required != NULL) &&
      value_type_fits(recovered, required, is_bare, NULL, opt);

    if(required != m)
      ast_free_unattached(required);
  }

  if(fits)
  {
    ast_error_frame(errorf, arg,
      "the union's members take types that can't be combined into one type, so "
      "this value isn't recovered automatically. Perhaps you meant to put it "
      "in a 'recover' expression");
  }

  ast_free_unattached(recovered);
}

// Whether `arg` fits a parameter of type `p_type`. Sets `*required` to the
// type that the parameter requires, or to NULL if that isn't legal. Sets
// `*recovered` to the type that `arg` can be recovered to for it, or to NULL.
// Sets `*had_error` (when non-NULL) to whether an indeterminate
// constructor-recovery error was reported. When `partial` is true, leaves an
// iftype's type and flags unchanged (plan_partial_capture gives it the
// parameter's written type where needed); otherwise may retype a control
// expression or set AST_FLAG_IFTYPE_TAKEN_BRANCH on an iftype. The caller
// frees `*required` and `*recovered` with ast_free_unattached.
static bool arg_fits_param(pass_opt_t* opt, ast_t* arg, ast_t* p_type,
  bool is_bare, bool partial, ast_t** required, ast_t** recovered,
  bool* had_error, errorframe_t* errorf)
{
  arg_fit_t fit = arg_fits_param_impl(opt, arg, p_type, is_bare, !partial,
    false, required, recovered, errorf);

  if(had_error != NULL)
    *had_error = (fit == ARG_FIT_ERROR);

  if(!partial && (fit == ARG_FIT_IFTYPE_UNRETYPED))
    iftype_mark_taken_branch(arg);

  if(!partial && (fit == ARG_FIT_NONE))
    note_explicit_recover_fits(opt, arg, p_type, is_bare, errorf);

  return (fit != ARG_FIT_NONE) && (fit != ARG_FIT_ERROR);
}

// The parameter that stops `method` from taking the argument named `name` as
// its parameter at `index`: one there with another name, or one with that name
// somewhere else. NULL when nothing does. A method that has no parameter at
// `index` conflicts only when it has `name` at another position.
static ast_t* conflicting_param(ast_t* method, const char* name, size_t index)
{
  size_t i = 0;

  for(ast_t* param = ast_child(ast_childidx(method, 3)); param != NULL;
    param = ast_sibling(param))
  {
    if((ast_name(ast_child(param)) == name) != (i == index))
      return param;

    i++;
  }

  return NULL;
}

// The position of the parameter named `name` in `method`, or -1.
static int find_param_index(ast_t* method, const char* name)
{
  int index = 0;

  for(ast_t* param = ast_child(ast_childidx(method, 3)); param != NULL;
    param = ast_sibling(param))
  {
    if(ast_name(ast_child(param)) == name)
      return index;

    index++;
  }

  return -1;
}

// The position of the parameter named `name` in the first of `methods` that has
// one, or -1.
static int first_param_index(astlist_t* methods, const char* name)
{
  int index = -1;

  for(astlist_t* m = methods; (index < 0) && (m != NULL); m = astlist_next(m))
    index = find_param_index(astlist_data(m), name);

  return index;
}

// Whether none of `methods` has a parameter that conflicts with `name` at
// `index`.
static bool methods_agree_on_param(astlist_t* methods, const char* name,
  size_t index)
{
  for(astlist_t* m = methods; m != NULL; m = astlist_next(m))
  {
    if(conflicting_param(astlist_data(m), name, index) != NULL)
      return false;
  }

  return true;
}

// Whether `methods` agree on the parameter for each name in `namedargs`. A name
// that none of them has is not a disagreement.
static bool methods_agree_on_names(astlist_t* methods, ast_t* namedargs)
{
  for(ast_t* arg = ast_child(namedargs); arg != NULL; arg = ast_sibling(arg))
  {
    const char* name = ast_name(ast_child(arg));
    int index = first_param_index(methods, name);

    if((index >= 0) && !methods_agree_on_param(methods, name, (size_t)index))
      return false;
  }

  return true;
}

// Whether `shown` has a parameter that the program writes at the same place as
// `param_id`. Members that inherit one definition have copies of it.
static bool param_already_shown(astlist_t* shown, ast_t* param_id)
{
  for(astlist_t* p = shown; p != NULL; p = astlist_next(p))
  {
    ast_t* other = astlist_data(p);

    if((ast_source(other) == ast_source(param_id)) &&
      (ast_line(other) == ast_line(param_id)) &&
      (ast_pos(other) == ast_pos(param_id)))
      return true;
  }

  return false;
}

// Report that `methods` don't agree on the parameter for `namedarg`. `index` is
// its position in the first one that has it.
static void named_arg_error(pass_opt_t* opt, ast_t* call, ast_t* namedarg,
  astlist_t* methods, size_t index)
{
  ast_t* arg_id = ast_child(namedarg);
  const char* name = ast_name(arg_id);
  ast_t* method = method_ref_unqualified(ast_child(call));
  const char* type = ast_print_type(method_receiver_type(ast_child(call)),
    opt->strtab);
  errorframe_t frame = NULL;
  astlist_t* shown = NULL;

  if(ast_id(namedarg) == TK_UPDATEARG)
    ast_error_frame(&frame, arg_id,
      "cannot use sugar, the update() methods of %s don't agree on which "
      "parameter is named \"value\"", type);
  else
    ast_error_frame(&frame, arg_id,
      "can't pass '%s' by name, the '%s' methods of %s don't agree on which "
      "parameter has that name", name,
      ast_name(ast_childidx(method, 1)), type);

  for(astlist_t* m = methods; m != NULL; m = astlist_next(m))
  {
    ast_t* param = conflicting_param(astlist_data(m), name, index);

    if(param == NULL)
      continue;

    ast_t* param_id = ast_child(param);

    if(param_already_shown(shown, param_id))
      continue;

    shown = astlist_push(shown, param_id);

    if(ast_name(param_id) == name)
      ast_error_frame(&frame, param_id,
        "'%s' is parameter " __zu " here, not parameter " __zu, name,
        ast_index(param) + 1, index + 1);
    else if(ast_nice_name(param_id) != ast_name(param_id))
      ast_error_frame(&frame, param_id,
        "parameter " __zu " has no name that a call can use here", index + 1);
    else
      ast_error_frame(&frame, param_id,
        "parameter " __zu " is '%s' here", index + 1, ast_name(param_id));
  }

  astlist_free(shown);
  errorframe_report(&frame, opt->check.errors);
}

// Turn `argorder` into a TK_NONE if it has the arguments in parameter order
// from the first one, without a gap. With a gap, codegen's in-order path would
// evaluate an omitted `__loc` default ahead of a provided argument, which would
// disturb the first-argument GC check in gen_call_maybe_narrow.
static void drop_argorder_in_order(ast_t* argorder)
{
  size_t expected = 0;

  for(ast_t* index = ast_child(argorder); index != NULL;
    index = ast_sibling(index))
  {
    if(ast_int(index)->low != expected)
      return;

    expected++;
  }

  while(ast_child(argorder) != NULL)
    ast_free(ast_pop(argorder));

  ast_setid(argorder, TK_NONE);
}

// Keep the source locations for tools. A name written after 'where' can
// refer to several parameters. An assignment supplies 'value' by name but
// has no written name that a tool can edit.
// _NamedArguments in tools/pony-lsp/workspace/_named_arguments.pony
// matches these names. A mismatch can omit a label or edit a parameter
// of a method that the call cannot run.
#define ARGUMENT_NAME "ponyint_argument_name"
#define UPDATE_VALUE "ponyint_update_value"
#define ARGUMENT_PARAMETER "ponyint_argument_parameter"

static void mark_argument(pass_opt_t* opt, ast_t* arg, const char* mark,
  ast_t* at)
{
  ast_add_internal_annotation(arg, mark, opt->strtab);
  ast_setpos(ast_childlast(ast_annotation(arg)), ast_source(at), ast_line(at),
    ast_pos(at));
}

static ast_t* argument_name(ast_t* arg)
{
  ast_t* annotation = ast_annotation(arg);

  if(annotation != NULL)
  {
    for(ast_t* id = ast_child(annotation); id != NULL; id = ast_sibling(id))
    {
      if((strcmp(ast_name(id), ARGUMENT_NAME) == 0) ||
        (strcmp(ast_name(id), UPDATE_VALUE) == 0))
        return id;
    }
  }

  return NULL;
}

static bool needs_parameters(pass_opt_t* opt, ast_t* positional)
{
  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if((argument_name(arg) != NULL) &&
      !ast_has_annotation(arg, ARGUMENT_PARAMETER, opt->strtab))
      return true;
  }

  return false;
}

// A method with fewer parameters can still be part of an intersection.
// Use the declaration's position, since the compiler copies methods.
static void mark_parameters(pass_opt_t* opt, ast_t* arg, astlist_t* methods,
  size_t index)
{
  for(astlist_t* m = methods; m != NULL; m = astlist_next(m))
  {
    ast_t* param = ast_childidx(ast_childidx(astlist_data(m), 3), index);

    if(param != NULL)
      mark_argument(opt, arg, ARGUMENT_PARAMETER, ast_child(param));
  }
}

// Moves the named arguments to their positions. `methods` are the methods that
// the call gets its signature from (see called_methods). They all have to have
// the same parameter for a name.
static bool apply_named_args(pass_opt_t* opt, ast_t* params, ast_t* positional,
  ast_t* namedargs, astlist_t* methods)
{
  if(ast_id(namedargs) != TK_NAMEDARGS)
  {
    pony_assert((ast_id(namedargs) == TK_NONE) ||
      (ast_id(namedargs) == TK_ARGORDER));
    return true;
  }

  // Record the written order of provided arguments (positional left to right,
  // then `where` arguments as written) so that evaluation follows it.
  size_t pos_count = 0;
  for(ast_t* p = ast_child(positional); (p != NULL) && (ast_id(p) != TK_NONE);
    p = ast_sibling(p))
    pos_count++;

  ast_t* order = ast_from(namedargs, TK_ARGORDER);
  ast_t* order_tail = NULL;

  for(size_t i = 0; i < pos_count; i++)
    ast_list_append(order, &order_tail, ast_from_argindex(namedargs, i));

  ast_t* namedarg = ast_child(namedargs);
  ast_t* call = ast_parent(namedargs);

  while(namedarg != NULL)
  {
    AST_GET_CHILDREN(namedarg, arg_id);

    ast_t* param = NULL;
    size_t param_index = 0;

    if(methods != NULL)
    {
      int first = first_param_index(methods, ast_name(arg_id));

      if(first >= 0)
      {
        param_index = (size_t)first;

        if(!methods_agree_on_param(methods, ast_name(arg_id), param_index))
        {
          named_arg_error(opt, call, namedarg, methods, param_index);
          ast_free_unattached(order);
          return false;
        }

        param = ast_childidx(params, param_index);
      }
    } else {
      for(param = ast_child(params); param != NULL; param = ast_sibling(param))
      {
        if(ast_name(ast_child(param)) == ast_name(arg_id))
          break;

        param_index++;
      }
    }

    if(param == NULL)
    {
      ast_free_unattached(order);

      if(ast_id(namedarg) == TK_UPDATEARG)
      {
        ast_error(opt->check.errors, arg_id,
          "cannot use sugar, update() has no parameter named \"value\"");
        return false;
      }

      // Tools show a parameter's nice name. When it differs from the name, a
      // call can't use it: the compiler adds the parameter, or it's from a
      // partial application and the receiver's methods name it differently.
      for(param = ast_child(params); param != NULL; param = ast_sibling(param))
      {
        ast_t* p_id = ast_child(param);

        if((ast_nice_name(p_id) == ast_name(arg_id)) &&
          (ast_nice_name(p_id) != ast_name(p_id)))
        {
          ast_error(opt->check.errors, arg_id,
            "'%s' can't be passed by name to this method; pass it by position",
            ast_name(arg_id));
          return false;
        }
      }

      ast_error(opt->check.errors, arg_id, "not a parameter name");
      return false;
    }

    ast_t* arg_replace = ast_childidx(positional, param_index);

    if(ast_id(arg_replace) != TK_NONE)
    {
      ast_free_unattached(order);
      ast_error(opt->check.errors, arg_id,
        "named argument is already supplied");
      ast_error_continue(opt->check.errors, arg_replace,
        "supplied argument is here");
      return false;
    }

    ast_list_append(order, &order_tail,
      ast_from_argindex(namedarg, param_index));

    // Extract named argument expression to avoid copying it
    ast_t* popped = ast_pop(namedargs);
    pony_assert(popped == namedarg);
    ast_t* popped_id = ast_pop(popped);
    ast_t* arg = ast_pop(popped);  // Expression
    ast_replace(&arg_replace, arg);

    mark_argument(opt, arg, (ast_id(popped) == TK_UPDATEARG) ?
      UPDATE_VALUE : ARGUMENT_NAME, popped_id);
    ast_free(popped_id);
    ast_free(popped);
    namedarg = ast_child(namedargs);
  }

  // Mutate namedargs in place so callers' pointers to it remain valid.
  ast_setid(namedargs, TK_ARGORDER);
  ast_t* tail = NULL;

  while(ast_child(order) != NULL)
    ast_list_append(namedargs, &tail, ast_pop(order));

  ast_free_unattached(order);

  drop_argorder_in_order(namedargs);
  return true;
}

// normalise_args for the arguments of `call`, before its type arguments are
// known. Which members of the receiver count can depend on those. So if the
// members don't agree on a name, the named arguments stay where they are, and
// each member infers type arguments with its own names (infer_from_args).
static bool place_args_to_infer(pass_opt_t* opt, ast_t* call, ast_t* params)
{
  AST_GET_CHILDREN(call, lhs, positional, namedargs);

  if(!extend_positional_args(opt, params, positional))
    return false;

  if(ast_id(namedargs) != TK_NAMEDARGS)
    return true;

  astlist_t* methods = called_methods(opt, call);
  bool ok = !methods_agree_on_names(methods, namedargs) ||
    apply_named_args(opt, params, positional, namedargs, methods);
  astlist_free(methods);
  return ok;
}

// Reports the first of the named arguments of `call` that its methods don't
// agree on. Returns false if there is none.
static bool report_disputed_name(pass_opt_t* opt, ast_t* call)
{
  ast_t* namedargs = ast_childidx(call, 2);
  astlist_t* methods = called_methods(opt, call);
  ast_t* arg = ast_child(namedargs);

  for(; arg != NULL; arg = ast_sibling(arg))
  {
    const char* name = ast_name(ast_child(arg));
    int index = first_param_index(methods, name);

    if((index >= 0) && !methods_agree_on_param(methods, name, (size_t)index))
    {
      named_arg_error(opt, call, arg, methods, (size_t)index);
      break;
    }
  }

  astlist_free(methods);
  return arg != NULL;
}

bool normalise_args(pass_opt_t* opt, ast_t* params, ast_t* positional,
  ast_t* namedargs)
{
  if(!extend_positional_args(opt, params, positional))
    return false;

  return apply_named_args(opt, params, positional, namedargs, NULL);
}

#ifndef PONY_NDEBUG
// Codegen matches locals by declaration, so copied default-arg refs must point
// inside the copy. No node of the copy may keep AST_FLAG_PRESERVE, which makes
// ast_visit skip it.
static void assert_default_arg_closed(ast_t* root, ast_t* node)
{
  if(node == NULL)
    return;

  pony_assert(!ast_checkflag(node, AST_FLAG_PRESERVE));

  token_id id = ast_id(node);

  if((id == TK_LETREF) || (id == TK_VARREF))
  {
    ast_t* decl = (ast_t*)ast_data(node);
    pony_assert((decl == NULL) || ast_is_within(decl, root));
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
    assert_default_arg_closed(root, child);
}
#endif

// Whether every call on `receiver_type` that finds `method` runs `method`, with
// the type arguments that the lookup found. In a union, another member's method
// can run, or this one with other type arguments.
static bool runs_only(ast_t* receiver_type, ast_t* method)
{
  ast_t* entity = method_entity(method);

  return (ast_id(entity) != TK_TRAIT) && (ast_id(entity) != TK_INTERFACE) &&
    (ast_id(ast_parent(method)) != TK_METHODGROUP) &&
    (typeparam_nominal_def(receiver_type) == entity);
}

typedef struct default_arg_ctx_t
{
  ast_t* receiver_type;
  ast_t* effective;
  dispatch_this_ref_t dispatch_this;
} default_arg_ctx_t;

static bool ensure_default_arg_ctx(pass_opt_t* opt, ast_t* lhs,
  default_arg_ctx_t* ctx)
{
  if(ctx->effective != NULL)
    return true;

  ctx->effective = called_receiver_type(opt, lhs, ctx->receiver_type);

  if(ctx->effective == NULL)
    return false;

  ctx->dispatch_this = dispatch_this_ref_init(ctx->effective, lhs);
  return true;
}

static void free_default_arg_ctx(default_arg_ctx_t* ctx)
{
  dispatch_this_ref_destroy(&ctx->dispatch_this);

  if((ctx->effective != NULL) && (ctx->effective != ctx->receiver_type))
    ast_free_unattached(ctx->effective);

  ctx->effective = NULL;
}

// Fills in `*argp`, the argument that the call through the method reference
// `lhs` omits for `param`.
static bool apply_default_arg(pass_opt_t* opt, ast_t* lhs, ast_t* param,
  ast_t** argp, default_arg_ctx_t* def_ctx)
{
  ast_t* def_arg = ast_childidx(param, 2);
  ast_t* missing = NULL;
  bool known = (param_default_kind(param) == DEFAULT_CALLEE) &&
    runs_only(def_ctx->receiver_type, (ast_t*)ast_data(def_arg));
  omitted_default_t kind = OMITTED_CALLEE;

  if(!known)
  {
    if(!ensure_default_arg_ctx(opt, lhs, def_ctx))
      return false;

    kind = lookup_omitted_default(opt, lhs, def_ctx->effective,
      &def_ctx->dispatch_this,
      ast_name(ast_childidx(method_ref_unqualified(lhs), 1)),
      method_ref_typeargs(lhs), ast_index(param), &missing);
  }

  switch(kind)
  {
    case OMITTED_NONE:
    case OMITTED_ABSENT:
      // In a union, `param` can have a default argument that another member's
      // method doesn't have.
      ast_error(opt->check.errors, *argp, "not enough arguments");
      ast_error_continue(opt->check.errors,
        (missing != NULL) ? missing : param, "definition is here");
      return false;

    case OMITTED_MIXED:
    case OMITTED_MIXED_UNION:
      ast_error(opt->check.errors, *argp,
        "can't omit this argument: its default is __loc in some members of "
        "the receiver's type, and a different default in others");
      ast_error_continue(opt->check.errors, param,
        "the parameter of one of them is here");
      return false;

    case OMITTED_LOC:
    {
      // Expand the call's location. The omitted argument can have been through
      // the expr pass already, and then the pass skips it.
      ast_t* arg = ast_from(*argp, TK_SEQ);
      ast_add(arg, expand_location(*argp, opt));
      ast_exclude_mutations(arg, ast_mutation_exclusions(def_arg));
      ast_replace(argp, arg);
      break;
    }

    case OMITTED_CALLEE:
      if(!known || is_passed_on_default(def_arg))
      {
        // Another method can run, with its own default argument, or the method
        // is that of a partial application's lambda, which omits the argument
        // in its own call.
        ast_replace(argp, ast_from(*argp, TK_OMITTEDARG));
        return true;
      }

      // The method that runs is known, so its default argument is too. Its
      // errors are reported where it is written; verify only records its flags
      // here (pass_pre_verify).
      ast_replace(argp, ast_dup_closed(def_arg));
      ast_setdata(*argp, ast_data(def_arg));
      ast_setflag(*argp, AST_FLAG_ONLY_DEFAULT);
#ifndef PONY_NDEBUG
      assert_default_arg_closed(*argp, *argp);
#endif
      ast_add_internal_annotation(*argp, COPIED_DEFAULT_ANNOTATION,
        opt->strtab);
      break;
  }

  return ast_passes_subtree(argp, opt, PASS_EXPR);
}

// Whether `arg`, which can be missing, passes `check`. Without `all`, it only
// counts if it has a type of its own.
static guard_rel_t arg_type_safe(pass_opt_t* opt, ast_t* arg,
  value_type_check_t check, ast_t* context, bool all)
{
  // A default argument can't use anything of the caller's, so its value has no
  // alias there, whatever its type is.
  if((ast_id(arg) == TK_NONE) || arg_is_omitted(arg, opt->strtab) ||
    (!all && !arg_has_own_type(opt, arg)))
    return GUARD_REL_YES;

  return is_typecheck_error(ast_type(arg)) ? GUARD_REL_NO :
    value_type_safe(opt, arg, ast_type(arg), NULL, check, context);
}

// Whether every argument in `positional`, and each one that the call still
// passes by name, passes `check`. Without `all`, only the ones that have a type
// of their own count. If ponyc can't tell, sets `*undecided` to the first
// argument that it can't tell about, unless it's already set. `undecided` can
// be NULL.
static guard_rel_t args_type_safe(pass_opt_t* opt, ast_t* positional,
  value_type_check_t check, ast_t* context, bool all, ast_t** undecided)
{
  guard_rel_t result = GUARD_REL_YES;
  ast_t* first = NULL;

  for(ast_t* arg = next_arg(positional, NULL);
    (arg != NULL) && (result != GUARD_REL_NO); arg = next_arg(positional, arg))
  {
    guard_rel_t safe = arg_type_safe(opt, arg, check, context, all);
    result = guard_rel_and(result, safe);

    if((first == NULL) && (safe == GUARD_REL_INDETERMINATE))
      first = arg;
  }

  if((result == GUARD_REL_INDETERMINATE) && (undecided != NULL) &&
    (*undecided == NULL))
    *undecided = first;

  return result;
}

static guard_rel_t safe_to_write_receiver(ast_t* receiver_type, ast_t* target,
  ast_t* type, pass_opt_t* opt)
{
  (void)target;
  return safe_to_autorecover_3val(receiver_type, type, WRITE, true, opt);
}

static guard_rel_t safe_to_write_iso(ast_t* context, ast_t* target, ast_t* type,
  pass_opt_t* opt)
{
  (void)context;
  (void)target;
  return safe_to_write_cap(TK_ISO, type, opt);
}

static guard_rel_t safe_to_write_trn(ast_t* context, ast_t* target, ast_t* type,
  pass_opt_t* opt)
{
  (void)context;
  (void)target;
  return safe_to_write_cap(TK_TRN, type, opt);
}

// Whether `arg` is safe to write into an object of type `dest_type`, by
// `check`. `in_tuple` is whether it's an element of a tuple that is the
// argument.
static guard_rel_t arg_safe_to_autorecover(ast_t* dest_type, ast_t* arg,
  bool in_tuple, value_type_check_t check, pass_opt_t* opt)
{
  ast_t* expr = unwrap_tuple_seq(arg);

  if(expr == NULL)
    return GUARD_REL_NO;

  ast_t* arg_type = ast_type(expr);

  if(is_typecheck_error(arg_type))
    return GUARD_REL_NO;

  // Tuple literals may already be widened to a union target after the
  // constructor call; recurse to check each element's actual capability.
  if((ast_id(expr) == TK_TUPLE) && (ast_id(arg_type) == TK_TUPLETYPE) &&
    (ast_childcount(expr) == ast_childcount(arg_type)))
  {
    guard_rel_t result = GUARD_REL_YES;

    for(ast_t* child = ast_child(expr);
      (child != NULL) && (result != GUARD_REL_NO); child = ast_sibling(child))
      result = guard_rel_and(result,
        arg_safe_to_autorecover(dest_type, child, true, check, opt));

    return result;
  }

  if(in_tuple)
    return tuple_elem_type_safe(opt, arg, ast_type(arg), check, dest_type);

  return value_type_safe(opt, arg, ast_type(arg), NULL, check, dest_type);
}

static bool is_concrete_single_cap(token_id cap)
{
  switch(cap)
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return true;

    default:
      return false;
  }
}

// Whether every instantiation of `type` has readable viewpoint origins and
// yields the same single concrete capability and ephemerality after aliasing.
// On true, sets `*out_cap` and `*out_eph`.
static bool uniform_viewpoint_cap(ast_t* type, token_id* out_cap,
  token_id* out_eph, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) || (count <= 0))
    return false;

  token_id c0 = TK_NONE;
  token_id e0 = TK_NONE;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if(!is_concrete_single_cap(c))
      return false;

    if(i == 0)
    {
      c0 = c;
      e0 = e;
    } else if((c != c0) || (e != e0)) {
      return false;
    }
  }

  *out_cap = c0;
  *out_eph = e0;
  return true;
}

// The TK_NOMINAL or TK_TYPEPARAMREF leaf of `arrow` through nested arrows and
// type aliases, or NULL. Sets `*owned` to any unfolded tree (or NULL); the
// caller frees `*owned` with ast_free_unattached.
static ast_t* arrow_target_leaf(ast_t* arrow, ast_t** owned)
{
  *owned = NULL;
  alias_memo_t* seen = NULL;
  ast_t* cur = arrow;
  ast_t* leaf = NULL;

  while(true)
  {
    if(ast_id(cur) == TK_ARROW)
    {
      cur = ast_childidx(cur, 1);
      continue;
    }

    if(ast_id(cur) == TK_TYPEALIASREF)
    {
      const void* ignored;

      if(alias_memo_get(seen, cur, &ignored))
        break;

      alias_memo_add(&seen, cur, NULL);
      ast_t* unfolded = typealias_unfold_nested(cur);
      ast_free_unattached(*owned);
      *owned = unfolded;

      if(unfolded == NULL)
        break;

      cur = unfolded;
      continue;
    }

    if((ast_id(cur) == TK_NOMINAL) || (ast_id(cur) == TK_TYPEPARAMREF))
      leaf = cur;

    break;
  }

  alias_memo_free(seen);
  return leaf;
}

static bool typeparam_has_explicit_concrete_cap(ast_t* type, token_id* out_cap,
  token_id* out_eph)
{
  if((type == NULL) || (ast_id(type) != TK_TYPEPARAMREF) ||
    cap_series_ends_in_view(type))
    return false;

  if(!ast_checkflag(ast_childidx(type, 1), AST_FLAG_WRITTEN_CAP) &&
    !cap_series_has_conversion(type))
    return false;

  token_id cap = type_cap(type);
  token_id eph = type_eph(type);
  cap_aliasing(&cap, &eph);

  if(!is_concrete_single_cap(cap))
    return false;

  if(out_cap != NULL)
    *out_cap = cap;

  if(out_eph != NULL)
    *out_eph = eph;

  return true;
}

static ast_t* make_explicit_typeparam_cap(ast_t* leaf, token_id cap,
  token_id eph, ast_t* pos)
{
  pony_assert((leaf != NULL) && (ast_id(leaf) == TK_TYPEPARAMREF));
  ast_t* copy = ast_dup(leaf);

  if(type_start_cap(copy) == TK_NONE)
    typeparam_set_cap(copy);

  ast_t* use_pos = (pos != NULL) ? pos : copy;
  type_convert(copy, CAPENTRY_ALIAS, cap, cap, TK_NONE, TK_NONE, use_pos);
  type_set_eph(copy, cap_tracks_eph(cap) ? eph : TK_NONE);
  ast_setflag(ast_childidx(copy, 1), AST_FLAG_WRITTEN_CAP);
  return copy;
}

static ast_t* open_newref_arrow(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* unfolded = viewpoint_unfold_spine_aliases(arrow, opt);
  ast_t* work = (unfolded != NULL) ? unfolded : arrow;
  ast_t* opened = NULL;

  if((ast_id(work) == TK_ARROW) && viewpoint_can_open(work))
    opened = viewpoint_open(work, opt);

  ast_t* result = (opened != NULL) ? opened : unfolded;

  if((result != NULL) && type_same_tree(result, arrow))
  {
    ast_free_unattached(opened);
    ast_free_unattached(unfolded);
    return NULL;
  }

  if(result != NULL)
    ast_set_scope(result, ast_scope_parent(arrow));

  if(opened != NULL)
    ast_free_unattached(unfolded);

  return result;
}

static bool seen_alias_contains(astlist_t* seen, ast_t* alias_ref)
{
  for(astlist_t* p = seen; p != NULL; p = astlist_next(p))
  {
    if(type_same_tree(astlist_data(p), alias_ref))
      return true;
  }

  return false;
}

typedef struct newref_memo_t
{
  // By whether the type is in a compound type.
  alias_memo_t* map[2];
  alias_memo_t* indet[2];
  alias_memo_t* tuple_valid[2];
  astlist_t* owned;
} newref_memo_t;

static const int newref_memo_null = 0;
static const int newref_memo_ok = 1;

static void newref_memo_free(newref_memo_t* memo)
{
  for(int i = 0; i < 2; i++)
  {
    alias_memo_free(memo->map[i]);
    alias_memo_free(memo->indet[i]);
    alias_memo_free(memo->tuple_valid[i]);
  }

  for(astlist_t* p = memo->owned; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(memo->owned);
}

typedef struct unsat_tp_entry_t
{
  ast_t* def;
  guard_rel_t unsat_rel;
} unsat_tp_entry_t;

#define UNSAT_TP_CACHE_INLINE 8

typedef struct unsat_tp_filter_t
{
  ast_t* pos;
  pass_opt_t* opt;
  unsat_tp_entry_t inline_entries[UNSAT_TP_CACHE_INLINE];
  unsat_tp_entry_t* entries;
  size_t count;
  size_t capacity;
} unsat_tp_filter_t;

static void unsat_tp_filter_init(unsat_tp_filter_t* f, ast_t* pos,
  pass_opt_t* opt)
{
  f->pos = pos;
  f->opt = opt;
  f->entries = f->inline_entries;
  f->count = 0;
  f->capacity = UNSAT_TP_CACHE_INLINE;
}

static void unsat_tp_filter_free(unsat_tp_filter_t* f)
{
  if(f->entries != f->inline_entries)
    ponyint_pool_free_size(f->capacity * sizeof(unsat_tp_entry_t), f->entries);
}

static const guard_rel_t* unsat_tp_filter_lookup(const unsat_tp_filter_t* f,
  ast_t* def)
{
  if((f == NULL) || (def == NULL))
    return NULL;

  for(size_t i = 0; i < f->count; i++)
  {
    if(f->entries[i].def == def)
      return &f->entries[i].unsat_rel;
  }

  return NULL;
}

static bool unsat_tp_filter(ast_t* ref, void* env)
{
  unsat_tp_filter_t* f = (unsat_tp_filter_t*)env;
  ast_t* def = (ast_t*)ast_data(ref);

  if(def == NULL)
    return false;

  for(size_t i = 0; i < f->count; i++)
  {
    if(f->entries[i].def == def)
      return f->entries[i].unsat_rel != GUARD_REL_NO;
  }

  guard_rel_t unsat_rel = type_has_unsatisfiable_typeparam(ref, f->pos,
    f->opt);

  if(f->count == f->capacity)
  {
    size_t new_cap = f->capacity * 2;
    unsat_tp_entry_t* next = (unsat_tp_entry_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(unsat_tp_entry_t));
    memcpy(next, f->entries, f->count * sizeof(unsat_tp_entry_t));

    if(f->entries != f->inline_entries)
      ponyint_pool_free_size(f->capacity * sizeof(unsat_tp_entry_t),
        f->entries);

    f->entries = next;
    f->capacity = new_cap;
  }

  f->entries[f->count].def = def;
  f->entries[f->count].unsat_rel = unsat_rel;
  f->count++;
  return unsat_rel != GUARD_REL_NO;
}

static bool newref_winner_can_lift(ast_t* winner)
{
  switch(ast_id(winner))
  {
    case TK_TUPLETYPE:
      return false;

    case TK_NOMINAL:
    {
      if(cap_series_ends_in_view(winner))
        return true;

      token_id cap = type_cap(winner);
      return (cap == TK_ISO) || (cap == TK_TRN) || (cap == TK_VAL);
    }

    case TK_TYPEPARAMREF:
    {
      token_id cap = TK_NONE;

      if(typeparam_has_explicit_concrete_cap(winner, &cap, NULL))
        return (cap == TK_ISO) || (cap == TK_TRN) || (cap == TK_VAL);

      return true;
    }

    default:
      return true;
  }
}

// Whether a multi-member union or intersection could possibly collapse to one
// lifting target if indeterminate subtype checks were resolved: true iff some
// lifting-eligible member `winner` is not definitely ruled out from dropping
// any other member.
static bool compound_could_collapse_to_one(token_id t, ast_t* compound,
  pass_opt_t* opt)
{
  for(ast_t* winner = ast_child(compound); winner != NULL;
    winner = ast_sibling(winner))
  {
    if(!newref_winner_can_lift(winner))
      continue;

    bool all_possible = true;

    for(ast_t* other = ast_child(compound); all_possible && (other != NULL);
      other = ast_sibling(other))
    {
      if(other == winner)
        continue;

      bool indet = false;

      if(!typeexpr_drops_member_noting_indeterminate(t, other, winner,
        &indet, opt) && !indet)
        all_possible = false;
    }

    if(all_possible)
      return true;
  }

  return false;
}

static ast_t* collapse_isect_members(ast_t* flat, bool* out_indeterminate,
  pass_opt_t* opt)
{
  if(out_indeterminate != NULL)
    *out_indeterminate = false;

  size_t count = ast_childcount(flat);

  // Use isect_types_valid_outside_typeargs rather than type_intersect_all
  // so type arguments (already validated on dest_type) are not re-checked
  // without an expression position.
  if(!isect_types_valid_outside_typeargs(flat, opt))
    return NULL;

  size_t size = count * sizeof(ast_t*);
  ast_t** members = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t* child = ast_child(flat);

  for(size_t i = 0; i < count; i++)
  {
    members[i] = child;
    child = ast_sibling(child);
  }

  bool isect_indet = false;

  for(size_t i = 0; i < count; i++)
  {
    for(size_t j = i + 1; (j < count) && (members[i] != NULL); j++)
    {
      if(members[j] == NULL)
        continue;

      bool indet_ji = false;
      bool indet_ij = false;

      if(typeexpr_drops_member_noting_indeterminate(TK_ISECTTYPE, members[j],
        members[i], (out_indeterminate != NULL) ? &indet_ji : NULL, opt))
      {
        ast_remove(members[j]);
        members[j] = NULL;
      } else if(typeexpr_drops_member_noting_indeterminate(TK_ISECTTYPE,
        members[i], members[j],
        (out_indeterminate != NULL) ? &indet_ij : NULL, opt)) {
        ast_remove(members[i]);
        members[i] = NULL;
      } else if(indet_ji || indet_ij) {
        isect_indet = true;
      }
    }
  }

  ponyint_pool_free_size(size, members);

  if(ast_childcount(flat) == 1)
    return ast_pop(flat);

  if((out_indeterminate != NULL) && isect_indet)
    *out_indeterminate = true;

  return ast_dup(flat);
}

// Normalizes `type` toward a concrete single-capability TK_NOMINAL or
// TK_TYPEPARAMREF, assuming top-level declared-unsatisfiable and undecided
// viewpoints were already rejected. Returns a newly allocated AST owned by the
// caller, or NULL to abort enclosing compounds when `type` is NULL, contains
// an invalid intersection, or unfolds an alias (inside a compound or unfolding
// to one) that erases a declared-unsatisfiable or undecided viewpoint origin.
// Leaves a valid non-collapsing compound uncollapsed so an enclosing same-kind
// compound can flatten it.
static ast_t* normalize_newref_target(ast_t* type, bool in_compound,
  astlist_t* seen_aliases, newref_memo_t* memo, bool* hit_cycle,
  bool* out_indeterminate, pass_opt_t* opt);

// Validates tuple elements (and nested tuple aliases) via
// normalize_newref_target without expanding tuple-alias DAGs into duplicated
// ASTs.
static bool newref_tuple_valid(ast_t* type, bool in_compound,
  astlist_t* seen_aliases, newref_memo_t* memo, bool* hit_cycle,
  pass_opt_t* opt)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!newref_tuple_valid(child, in_compound, seen_aliases, memo,
          hit_cycle, opt))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      if(seen_alias_contains(seen_aliases, type))
      {
        *hit_cycle = true;
        return true;
      }

      int slot = in_compound ? 1 : 0;
      const void* cached = NULL;

      if(alias_memo_get(memo->tuple_valid[slot], type, &cached))
        return cached == &newref_memo_ok;

      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
      {
        alias_memo_add(&memo->tuple_valid[slot], type, &newref_memo_ok);
        return true;
      }

      ast_set_scope(unfolded, ast_scope_parent(type));
      bool local_cycle = false;
      seen_aliases = astlist_push(seen_aliases, type);
      bool ok = newref_tuple_valid(unfolded, in_compound, seen_aliases, memo,
        &local_cycle, opt);
      ast_t* popped;
      seen_aliases = astlist_pop(seen_aliases, &popped);
      (void)popped;
      ast_free_unattached(unfolded);

      if(local_cycle)
        *hit_cycle = true;
      else
        alias_memo_add(&memo->tuple_valid[slot], type,
          ok ? &newref_memo_ok : &newref_memo_null);

      return ok;
    }

    case TK_ISECTTYPE:
    case TK_UNIONTYPE:
    case TK_ARROW:
    {
      ast_t* norm = normalize_newref_target(type, in_compound, seen_aliases,
        memo, hit_cycle, NULL, opt);

      if(norm == NULL)
        return false;

      ast_free_unattached(norm);
      return true;
    }

    default:
      return true;
  }
}

static ast_t* normalize_newref_target(ast_t* type, bool in_compound,
  astlist_t* seen_aliases, newref_memo_t* memo, bool* hit_cycle,
  bool* out_indeterminate, pass_opt_t* opt)
{
  if(type == NULL)
    return NULL;

  ast_t* scope = ast_scope_parent(type);

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      if(seen_alias_contains(seen_aliases, type))
      {
        *hit_cycle = true;
        return ast_dup(type);
      }

      int slot = in_compound ? 1 : 0;
      const void* cached = NULL;

      if(alias_memo_get(memo->map[slot], type, &cached))
      {
        const void* cached_indet = NULL;

        if((out_indeterminate != NULL) &&
          alias_memo_get(memo->indet[slot], type, &cached_indet) &&
          (cached_indet == &newref_memo_ok))
          *out_indeterminate = true;

        if(cached == &newref_memo_null)
          return NULL;

        ast_t* dup = ast_dup((ast_t*)cached);
        ast_set_scope(dup, scope);
        return dup;
      }

      bool local_cycle = false;
      bool alias_indet = false;
      ast_t* res = NULL;
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
      {
        res = ast_dup(type);
        goto cache_alias;
      }

      ast_set_scope(unfolded, scope);

      if((in_compound || (ast_id(unfolded) == TK_UNIONTYPE) ||
          (ast_id(unfolded) == TK_ISECTTYPE)) &&
        viewpoint_erases_declared_unsat_origin(type, unfolded, opt))
      {
        ast_free_unattached(unfolded);
        goto cache_alias;
      }

      seen_aliases = astlist_push(seen_aliases, type);

      if(ast_id(unfolded) == TK_TUPLETYPE)
      {
        if(newref_tuple_valid(unfolded, in_compound, seen_aliases, memo,
          &local_cycle, opt))
          res = ast_dup(type);
      } else {
        res = normalize_newref_target(unfolded, in_compound, seen_aliases,
          memo, &local_cycle, &alias_indet, opt);
      }

      ast_t* popped;
      seen_aliases = astlist_pop(seen_aliases, &popped);
      (void)popped;

      if(res != NULL)
        ast_set_scope(res, scope);

      ast_free_unattached(unfolded);

    cache_alias:
      if(alias_indet && (out_indeterminate != NULL))
        *out_indeterminate = true;

      if(local_cycle)
      {
        *hit_cycle = true;
      } else {
        alias_memo_add(&memo->indet[slot], type,
          alias_indet ? &newref_memo_ok : &newref_memo_null);

        if(res == NULL)
        {
          alias_memo_add(&memo->map[slot], type, &newref_memo_null);
        } else {
          ast_t* copy = ast_dup(res);
          memo->owned = astlist_push(memo->owned, copy);
          alias_memo_add(&memo->map[slot], type, copy);
        }
      }

      return res;
    }

    case TK_NOMINAL:
    {
      token_id cap = TK_NONE;
      token_id eph = TK_NONE;

      if(cap_series_ends_in_view(type))
      {
        if(!uniform_viewpoint_cap(type, &cap, &eph, opt))
          return ast_dup(type);

        ast_t* res = replace_cap_and_ephemeral(type, cap, eph);
        ast_set_scope(res, scope);
        return res;
      }

      cap = type_cap(type);
      eph = type_eph(type);
      cap_aliasing(&cap, &eph);

      if(!is_concrete_single_cap(cap))
        return ast_dup(type);

      ast_t* res = ((cap == type_cap(type)) && (eph == type_eph(type))) ?
        ast_dup(type) : replace_cap_and_ephemeral(type, cap, eph);
      ast_set_scope(res, scope);
      return res;
    }

    case TK_TYPEPARAMREF:
    {
      token_id cap = TK_NONE;
      token_id eph = TK_NONE;

      if(cap_series_ends_in_view(type))
      {
        if(!uniform_viewpoint_cap(type, &cap, &eph, opt))
        {
          ast_t* dup = ast_dup(type);
          ast_set_scope(dup, scope);
          return dup;
        }

        ast_t* res = make_explicit_typeparam_cap(type, cap, eph, type);
        ast_set_scope(res, scope);
        return res;
      }

      if(typeparam_has_explicit_concrete_cap(type, &cap, &eph) &&
        ((cap != type_cap(type)) || (eph != type_eph(type))))
      {
        ast_t* res = make_explicit_typeparam_cap(type, cap, eph, type);
        ast_set_scope(res, scope);
        return res;
      }

      ast_t* dup = ast_dup(type);
      ast_set_scope(dup, scope);
      return dup;
    }

    case TK_ARROW:
    {
      ast_t* opened = open_newref_arrow(type, opt);

      if(opened != NULL)
      {
        ast_t* res = normalize_newref_target(opened, in_compound, seen_aliases,
          memo, hit_cycle, out_indeterminate, opt);

        if(res != NULL)
          ast_set_scope(res, scope);

        ast_free_unattached(opened);
        return res;
      }

      token_id cap = TK_NONE;
      token_id eph = TK_NONE;

      if(!uniform_viewpoint_cap(type, &cap, &eph, opt))
        return ast_dup(type);

      ast_t* owned_leaf = NULL;
      ast_t* leaf = arrow_target_leaf(type, &owned_leaf);
      ast_t* res = NULL;

      if(leaf != NULL)
      {
        res = (ast_id(leaf) == TK_TYPEPARAMREF) ?
          make_explicit_typeparam_cap(leaf, cap, eph, type) :
          replace_cap_and_ephemeral(leaf, cap, eph);
      }

      if(res != NULL)
        ast_set_scope(res, scope);

      ast_free_unattached(owned_leaf);
      return (res != NULL) ? res : ast_dup(type);
    }

    case TK_TUPLETYPE:
      if(!newref_tuple_valid(type, in_compound, seen_aliases, memo, hit_cycle,
        opt))
        return NULL;

      return ast_dup(type);

    case TK_UNIONTYPE:
    {
      ast_t* u = ast_from(type, TK_UNIONTYPE);
      ast_set_scope(u, scope);
      bool child_in_compound = in_compound || (ast_childcount(type) > 1);
      bool local_indet = false;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* norm = normalize_newref_target(child, child_in_compound,
          seen_aliases, memo, hit_cycle,
          (out_indeterminate != NULL) ? &local_indet : NULL, opt);

        if(norm == NULL)
        {
          ast_free_unattached(u);
          return NULL;
        }

        if(ast_id(norm) == TK_UNIONTYPE)
        {
          while(ast_child(norm) != NULL)
            ast_append(u, ast_pop(norm));

          ast_free_unattached(norm);
        } else {
          ast_append(u, norm);
        }
      }

      if(ast_childcount(u) == 1)
      {
        if((out_indeterminate != NULL) && local_indet)
          *out_indeterminate = true;

        ast_t* only = ast_pop(u);
        ast_set_scope(only, scope);
        ast_free_unattached(u);
        return only;
      }

      bool fold_indet = false;
      ast_t* folded = fold_as_value(u, &fold_indet, opt);

      if(fold_indet)
        local_indet = true;

      if(folded != u)
      {
        ast_set_scope(folded, scope);
        ast_free_unattached(u);
        u = folded;
      }

      if(ast_id(u) != TK_UNIONTYPE)
      {
        ast_t* res = normalize_newref_target(u, in_compound, seen_aliases,
          memo, hit_cycle, out_indeterminate, opt);

        if(res != NULL)
          ast_set_scope(res, scope);

        ast_free_unattached(u);
        return res;
      }

      if((out_indeterminate != NULL) && local_indet &&
        compound_could_collapse_to_one(TK_UNIONTYPE, u, opt))
        *out_indeterminate = true;

      return u;
    }

    case TK_ISECTTYPE:
    {
      ast_t* flat = ast_from(type, TK_ISECTTYPE);
      ast_set_scope(flat, scope);
      bool child_in_compound = in_compound || (ast_childcount(type) > 1);
      bool local_indet = false;

      ast_t* collapsed = NULL;
      bool valid = true;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* norm = normalize_newref_target(child, child_in_compound,
          seen_aliases, memo, hit_cycle,
          (out_indeterminate != NULL) ? &local_indet : NULL, opt);

        if(norm == NULL)
        {
          valid = false;
          break;
        }

        if(ast_id(norm) == TK_ISECTTYPE)
        {
          while(ast_child(norm) != NULL)
            ast_append(flat, ast_pop(norm));

          ast_free_unattached(norm);
        } else {
          ast_append(flat, norm);
        }
      }

      bool still_indet = false;

      if(valid)
      {
        bool isect_indet = false;
        collapsed = (ast_childcount(flat) == 1) ?
          ast_pop(flat) :
          collapse_isect_members(flat,
            (out_indeterminate != NULL) ? &isect_indet : NULL, opt);

        if(isect_indet)
          local_indet = true;

        if((collapsed != NULL) && (ast_id(collapsed) == TK_ISECTTYPE) &&
          (out_indeterminate != NULL) && local_indet)
          still_indet = compound_could_collapse_to_one(TK_ISECTTYPE, collapsed,
            opt);
      }

      ast_free_unattached(flat);

      if(collapsed == NULL)
        return NULL;

      ast_set_scope(collapsed, scope);

      if(ast_id(collapsed) != TK_ISECTTYPE)
      {
        ast_t* res = normalize_newref_target(collapsed, in_compound,
          seen_aliases, memo, hit_cycle, out_indeterminate, opt);

        if(res != NULL)
          ast_set_scope(res, scope);

        ast_free_unattached(collapsed);
        return res;
      }

      if(still_indet)
        *out_indeterminate = true;

      return collapsed;
    }

    default:
      return ast_dup(type);
  }
}

typedef struct newref_cb_env_t
{
  ast_t* pos;
  const unsat_tp_filter_t* filter;
  pass_opt_t* opt;
  bool indeterminate;
} newref_cb_env_t;

static ast_t* newref_resolved_typeparam(ast_t* norm, token_id cap,
  token_id eph)
{
  ast_t* res = replace_cap_and_ephemeral(norm, cap,
    cap_tracks_eph(cap) ? eph : TK_NONE);
  // Keep viewpoint_with_declared_typeparams_ex from overwriting the resolved
  // capability when restoring definitions.
  ast_setflag(ast_childidx(res, 1), AST_FLAG_WRITTEN_CAP);
  ast_set_scope(res, ast_scope_parent(norm));
  return res;
}

// normalize_newref_target. Sets `*indeterminate` if it isn't known whether
// there is a target.
static ast_t* normalized_newref_target(ast_t* type, bool* indeterminate,
  pass_opt_t* opt)
{
  newref_memo_t memo = {{NULL, NULL}, {NULL, NULL}, {NULL, NULL}, NULL};
  bool hit_cycle = false;
  ast_t* norm = normalize_newref_target(type, false, NULL, &memo, &hit_cycle,
    indeterminate, opt);
  newref_memo_free(&memo);
  return norm;
}

static ast_t* newref_target_cb(ast_t* decl_type,
  const viewpoint_decl_map_t* map, void* env)
{
  newref_cb_env_t* cb = (newref_cb_env_t*)env;
  pass_opt_t* opt = cb->opt;
  bool view_indet = false;

  if(viewpoint_type_has_declared_unsat(decl_type, false, &view_indet, opt))
    return NULL;

  bool norm_indet = false;
  ast_t* norm = normalized_newref_target(decl_type, &norm_indet, opt);

  // The constraints of other type parameters can leave one type for a viewpoint
  // through a type parameter.
  if((norm != NULL) && (ast_id(norm) == TK_ARROW))
  {
    ast_t* type = type_in_each_case(norm, cb->pos, opt);

    if(type != NULL)
    {
      ast_free_unattached(norm);
      norm = normalized_newref_target(type, &norm_indet, opt);
      ast_free_unattached(type);
    }
  }

  if((norm == NULL) ||
    ((ast_id(norm) != TK_NOMINAL) && (ast_id(norm) != TK_TYPEPARAMREF)) ||
    cap_series_ends_in_view(norm))
  {
    if(norm_indet)
      cb->indeterminate = true;

    ast_free_unattached(norm);
    return NULL;
  }

  if(ast_id(norm) == TK_NOMINAL)
  {
    token_id cap = type_cap(norm);

    if(view_indet || !is_concrete_single_cap(cap))
    {
      ast_free_unattached(norm);
      return NULL;
    }

    return norm;
  } else {
    token_id cap = TK_NONE;
    token_id eph = TK_NONE;

    if(typeparam_has_explicit_concrete_cap(norm, &cap, &eph))
    {
      if((cap == TK_ISO) || (cap == TK_TRN) || (cap == TK_VAL))
      {
        if(view_indet)
        {
          cb->indeterminate = true;
          ast_free_unattached(norm);
          return NULL;
        }

        ast_t* res = newref_resolved_typeparam(norm, cap, eph);
        ast_free_unattached(norm);
        return res;
      }

      ast_free_unattached(norm);
      return NULL;
    }

    ast_t* orig_def = viewpoint_decl_map_orig(map, (ast_t*)ast_data(norm));
    const guard_rel_t* comp_unsat = unsat_tp_filter_lookup(cb->filter,
      orig_def);
    guard_rel_t rel = typeparam_single_cap_target(norm, orig_def, cb->pos,
      comp_unsat, &cap, &eph, opt);

    if((rel == GUARD_REL_YES) && !view_indet)
    {
      ast_t* res = newref_resolved_typeparam(norm, cap, eph);
      ast_free_unattached(norm);
      return res;
    }

    if((rel == GUARD_REL_INDETERMINATE) ||
      ((rel == GUARD_REL_YES) && view_indet))
      cb->indeterminate = true;

    ast_free_unattached(norm);
    return NULL;
  }
}

ast_t* newref_target_type_ex(ast_t* dest_type, ast_t* pos,
  bool* out_indeterminate, pass_opt_t* opt)
{
  pony_assert(opt != NULL);

  if(out_indeterminate != NULL)
    *out_indeterminate = false;

  if(dest_type == NULL)
    return NULL;

  unsat_tp_filter_t filter;
  unsat_tp_filter_init(&filter, pos, opt);
  newref_cb_env_t cb_env = {pos, &filter, opt, false};
  ast_t* norm = viewpoint_with_declared_typeparams_ex(dest_type,
    unsat_tp_filter, &filter, newref_target_cb, &cb_env);
  unsat_tp_filter_free(&filter);

  if(out_indeterminate != NULL)
    *out_indeterminate = cb_env.indeterminate;

  return norm;
}

ast_t* newref_target_type(ast_t* dest_type, ast_t* pos, pass_opt_t* opt)
{
  return newref_target_type_ex(dest_type, pos, NULL, opt);
}

static ast_t* unwrap_newref_call(ast_t* ast)
{
  while((ast != NULL) && (ast_id(ast) == TK_SEQ))
    ast = ast_childlast(ast);

  if((ast == NULL) || (ast_id(ast) != TK_CALL))
    return NULL;

  ast_t* newref = ast_child(ast);
  token_id id = ast_id(newref);
  return ((id == TK_NEWREF) || (id == TK_NEWBEREF)) ? ast : NULL;
}

bool is_newref_call_value(ast_t* value)
{
  return unwrap_newref_call(value) != NULL;
}

bool cap_lifts_to_target(token_id src_cap, token_id dest_cap)
{
  switch(src_cap)
  {
    case TK_REF:
      return (dest_cap == TK_ISO) || (dest_cap == TK_TRN) ||
        (dest_cap == TK_VAL);

    case TK_TRN:
      return (dest_cap == TK_ISO) || (dest_cap == TK_VAL);

    case TK_BOX:
      return dest_cap == TK_VAL;

    default:
      return false;
  }
}

static bool cap_satisfies_target_eph(token_id cap, token_id eph,
  token_id dest_cap)
{
  switch(dest_cap)
  {
    case TK_ISO:
      return (cap == TK_ISO) && (eph == TK_EPHEMERAL);

    case TK_TRN:
      return ((cap == TK_ISO) || (cap == TK_TRN)) && (eph == TK_EPHEMERAL);

    case TK_VAL:
      return (cap == TK_VAL) ||
        (((cap == TK_ISO) || (cap == TK_TRN)) && (eph == TK_EPHEMERAL));

    default:
      return false;
  }
}

static bool typeparam_ctor_leaf_cap(ast_t* leaf, token_id* out_cap,
  token_id* out_eph)
{
  if((leaf == NULL) || (ast_id(leaf) != TK_TYPEPARAMREF) ||
    cap_series_ends_in_view(leaf))
    return false;

  if(cap_series_has_conversion(leaf) ||
    ast_checkflag(ast_childidx(leaf, 1), AST_FLAG_WRITTEN_CAP))
    return typeparam_has_explicit_concrete_cap(leaf, out_cap, out_eph);

  ast_t* def = (ast_t*)ast_data(leaf);

  if(def == NULL)
    return false;

  capset_t cs = typeparam_canon_or_permitted_capset(def, true);
  cap_member_t members[CAP_MEMBERS_MAX];

  if(capset_members(cs, members) != 1)
  {
    cs = typeparam_canon_or_permitted_capset(def, false);

    if(capset_members(cs, members) != 1)
      return false;
  }

  token_id c = members[0].cap;
  token_id e = members[0].eph;

  if(cap_series_empty(leaf))
  {
    token_id leaf_eph = type_eph(leaf);

    if(leaf_eph != TK_NONE)
      e = cap_apply_eph(c, e, cap_eph_op(leaf_eph));

    cap_aliasing(&c, &e);

    if(!is_concrete_single_cap(c))
      return false;

    *out_cap = c;
    *out_eph = e;
    return true;
  }

  token_id start_eph = type_start_eph(leaf);

  if(start_eph != TK_NONE)
    e = cap_apply_eph(c, e, cap_eph_op(start_eph));

  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int r_count = 0;

  if(!cap_series_replay_split(leaf, (cap_member_t){c, e}, r_caps, r_ephs,
    &r_count) || (r_count != 1))
    return false;

  cap_aliasing(&r_caps[0], &r_ephs[0]);

  if(!is_concrete_single_cap(r_caps[0]))
    return false;

  *out_cap = r_caps[0];
  *out_eph = r_ephs[0];
  return true;
}

static bool typeparam_ctor_can_lift_walk(ast_t* type, token_id dest_cap,
  ast_t** first_def, ast_t** lifting_leaf, bool* saw_lift)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(!typeparam_ctor_can_lift_walk(child, dest_cap, first_def,
        lifting_leaf, saw_lift))
        return false;
    }

    return *first_def != NULL;
  }

  if(ast_id(type) != TK_TYPEPARAMREF)
    return false;

  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || !is_constructable(def))
    return false;

  if(*first_def == NULL)
    *first_def = def;
  else if(*first_def != def)
    return false;

  token_id cap = TK_NONE;
  token_id eph = TK_NONE;

  if(!typeparam_ctor_leaf_cap(type, &cap, &eph))
    return false;

  if(cap_lifts_to_target(cap, dest_cap))
  {
    *saw_lift = true;

    if(*lifting_leaf == NULL)
      *lifting_leaf = type;

    return true;
  }

  return cap_satisfies_target_eph(cap, eph, dest_cap);
}

static bool typeparam_ctor_can_lift(ast_t* type, token_id dest_cap,
  ast_t** out_leaf)
{
  ast_t* first_def = NULL;
  ast_t* lifting_leaf = NULL;
  bool saw_lift = false;

  if(!typeparam_ctor_can_lift_walk(type, dest_cap, &first_def, &lifting_leaf,
    &saw_lift) || !saw_lift)
    return false;

  if(out_leaf != NULL)
    *out_leaf = lifting_leaf;

  return true;
}

static bool typeparam_ctor_can_ever_lift(ast_t* type)
{
  return typeparam_ctor_can_lift(type, TK_ISO, NULL) ||
    typeparam_ctor_can_lift(type, TK_TRN, NULL) ||
    typeparam_ctor_can_lift(type, TK_VAL, NULL);
}

bool newref_target_may_be_indeterminate(ast_t* target)
{
  if(target == NULL)
    return false;

  switch(ast_id(target))
  {
    case TK_TYPEPARAMREF:
      return !typeparam_has_explicit_concrete_cap(target, NULL, NULL);

    case TK_TYPEALIASREF:
      return true;

    case TK_ARROW:
    {
      AST_GET_CHILDREN(target, left, right);
      return (ast_id(left) == TK_TYPEPARAMREF) ||
        newref_target_may_be_indeterminate(left) ||
        newref_target_may_be_indeterminate(right);
    }

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return newref_target_may_be_indeterminate(ast_child(target));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      if(ast_childcount(target) > 1)
        return true;

      for(ast_t* child = ast_child(target); child != NULL;
        child = ast_sibling(child))
      {
        if(newref_target_may_be_indeterminate(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

void newref_target_cache_free(newref_target_cache_t* cache)
{
  if(cache == NULL)
    return;

  ast_free_unattached(cache->resolved);
  cache->resolved = NULL;
  cache->state = NEWREF_TARGET_UNCHECKED;
}

#define NEWREF_INDET_ERROR \
  "can't determine whether this constructor call recovers: " \
  "a check of its types stopped before it decided"

static ast_t* unwrap_lifting_newref_call(ast_t* value, bool* is_nominal,
  token_id* src_cap)
{
  if((value == NULL) || is_typecheck_error(ast_type(value)))
    return NULL;

  ast_t* call = unwrap_newref_call(value);

  if(call == NULL)
    return NULL;

  ast_t* type = ast_type(call);

  if(is_typecheck_error(type))
    return NULL;

  if(ast_id(type) == TK_NOMINAL)
  {
    token_id cap = type_cap(type);

    if((cap != TK_REF) && (cap != TK_TRN) && (cap != TK_BOX))
      return NULL;

    if(is_nominal != NULL)
      *is_nominal = true;

    if(src_cap != NULL)
      *src_cap = cap;

    return call;
  }

  if(!typeparam_ctor_can_ever_lift(type))
    return NULL;

  if(is_nominal != NULL)
    *is_nominal = false;

  if(src_cap != NULL)
    *src_cap = TK_NONE;

  return call;
}

ast_t* recovered_newref_type_cached(ast_t* dest_type, ast_t* target_pos,
  ast_t* value, bool report_indet, bool* had_error, bool* undecided,
  newref_target_cache_t* cache, ast_t** out_resolved, pass_opt_t* opt)
{
  if(had_error != NULL)
    *had_error = false;

  if(undecided != NULL)
    *undecided = false;

  if(out_resolved != NULL)
    *out_resolved = NULL;

  if(dest_type == NULL)
    return NULL;

  bool is_nominal = false;
  token_id src_cap = TK_NONE;
  ast_t* call = unwrap_lifting_newref_call(value, &is_nominal, &src_cap);

  if(call == NULL)
    return NULL;

  ast_t* type = ast_type(call);
  ast_t* resolved = NULL;
  bool free_resolved = false;
  token_id dest_cap = TK_NONE;
  token_id dest_eph = TK_NONE;
  ast_t* tp_leaf = NULL;

  if((ast_id(dest_type) == TK_NOMINAL) && !cap_series_ends_in_view(dest_type))
  {
    token_id dc = type_cap(dest_type);
    token_id de = type_eph(dest_type);
    cap_aliasing(&dc, &de);

    if(!is_concrete_single_cap(dc))
      return NULL;

    dest_cap = dc;

    if((dc == type_cap(dest_type)) && (de == type_eph(dest_type)))
    {
      resolved = dest_type;
    } else {
      resolved = replace_cap_and_ephemeral(dest_type, dc, de);
      free_resolved = true;
    }
  } else if((ast_id(dest_type) == TK_TYPEPARAMREF) &&
    typeparam_has_explicit_concrete_cap(dest_type, &dest_cap, &dest_eph)) {
    if((dest_cap != TK_ISO) && (dest_cap != TK_TRN) && (dest_cap != TK_VAL))
      return NULL;

    resolved = newref_resolved_typeparam(dest_type, dest_cap, dest_eph);
    free_resolved = true;
  } else {
    bool indeterminate = false;

    if((cache != NULL) && (cache->state != NEWREF_TARGET_UNCHECKED))
    {
      indeterminate = (cache->state == NEWREF_TARGET_INDETERMINATE);
      resolved = cache->resolved;
      free_resolved = false;
    } else {
      resolved = newref_target_type_ex(dest_type, target_pos, &indeterminate,
        opt);

      if(cache != NULL)
      {
        cache->state = indeterminate ?
          NEWREF_TARGET_INDETERMINATE : NEWREF_TARGET_DECIDED;
        cache->resolved = resolved;
        free_resolved = false;
      } else {
        free_resolved = true;
      }
    }

    if(indeterminate)
    {
      if(free_resolved)
        ast_free_unattached(resolved);

      if(report_indet)
      {
        ast_error(opt->check.errors, value, NEWREF_INDET_ERROR);

        if(had_error != NULL)
          *had_error = true;
      }

      if(undecided != NULL)
        *undecided = true;

      return NULL;
    }

    if(resolved == NULL)
      return NULL;

    dest_cap = type_cap(resolved);
  }

  bool can_lift = is_nominal ?
    cap_lifts_to_target(src_cap, dest_cap) :
    typeparam_ctor_can_lift(type, dest_cap, &tp_leaf);

  if(!can_lift)
  {
    if(free_resolved)
      ast_free_unattached(resolved);

    return NULL;
  }

  ast_t* positional = ast_childidx(call, 1);
  bool undecided_arg = false;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    guard_rel_t safe = arg_is_omitted(arg, opt->strtab) ? GUARD_REL_YES :
      arg_safe_to_autorecover(resolved, arg, false, safe_to_write_receiver,
        opt);

    if(safe == GUARD_REL_YES)
      continue;

    if((undecided != NULL) && (safe == GUARD_REL_INDETERMINATE))
    {
      undecided_arg = true;
      continue;
    }

    if(free_resolved)
      ast_free_unattached(resolved);

    return NULL;
  }

  ast_t* recovered = is_nominal ?
    recover_type(type, dest_cap, value, opt) :
    recover_typeparam_ctor(tp_leaf, dest_cap, value, opt);

  // recover_type returns some types unchanged.
  if((recovered == NULL) || (recovered == type))
  {
    if(free_resolved)
      ast_free_unattached(resolved);

    return NULL;
  }

  if(undecided_arg)
    *undecided = true;

  if((out_resolved != NULL) && (resolved != NULL))
  {
    if(free_resolved)
    {
      *out_resolved = resolved;
      free_resolved = false;
    } else {
      *out_resolved = ast_dup(resolved);
    }
  }

  if(free_resolved)
    ast_free_unattached(resolved);

  return recovered;
}

ast_t* recovered_newref_type_resolved(ast_t* dest_type, ast_t* value,
  bool* had_error, ast_t** out_resolved, pass_opt_t* opt)
{
  return recovered_newref_type_cached(dest_type, value, value, true, had_error,
    NULL, NULL, out_resolved, opt);
}

ast_t* recovered_newref_type(ast_t* dest_type, ast_t* value, bool* had_error,
  pass_opt_t* opt)
{
  return recovered_newref_type_resolved(dest_type, value, had_error, NULL, opt);
}

ast_t* recovered_newref_type_try_at(ast_t* dest_type, ast_t* target_pos,
  ast_t* value, pass_opt_t* opt)
{
  return recovered_newref_type_cached(dest_type, target_pos, value, false,
    NULL, NULL, NULL, NULL, opt);
}

bool newref_recovered_fits(ast_t* value, ast_t* recovered, ast_t* target,
  ast_t* resolved, bool bare_arg, errorframe_t* errorf, pass_opt_t* opt)
{
  errorframe_t frame = NULL;

  if(value_type_fits(recovered, target, bare_arg,
    (errorf != NULL) ? &frame : NULL, opt))
    return true;

  if(((resolved != NULL) &&
    value_type_fits(recovered, resolved, bare_arg, NULL, opt)) ||
    (fits_by_constraints(recovered, target, value, NULL, opt) ==
      GUARD_REL_YES))
  {
    errorframe_discard(&frame);
    return true;
  }

  if(errorf != NULL)
    errorframe_append(errorf, &frame);

  return false;
}

// Whether `sub` can be a subtype of `super`, if that's a type parameter, or of
// a type parameter that is a member of `super`. The type parameter has the
// capability `cap` then.
static bool may_fit_typeparam_at(ast_t* sub, ast_t* super, token_id cap,
  pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* target = replace_cap_and_ephemeral(super, cap, TK_NONE);
      bool may = (target != NULL) &&
        (guard_is_subtype_3val(sub, target, opt) != GUARD_REL_NO);
      ast_free_unattached(target);
      return may;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(super); child != NULL;
        child = ast_sibling(child))
      {
        if(may_fit_typeparam_at(sub, child, cap, opt))
          return true;
      }

      return false;

    case TK_ARROW:
    case TK_TYPEALIASREF:
    {
      ast_t* opened = viewpoint_or_alias_open(super, opt);
      bool may = (opened != NULL) &&
        may_fit_typeparam_at(sub, opened, cap, opt);
      ast_free_unattached(opened);
      return may;
    }

    default:
      return false;
  }
}

bool newref_may_recover_to_fit(ast_t* value, ast_t* target, ast_t* outer,
  ast_t* target_pos, pass_opt_t* opt)
{
  const token_id caps[] = {TK_ISO, TK_TRN, TK_VAL};
  bool may = false;

  for(size_t i = 0; !may && (i < (sizeof(caps) / sizeof(caps[0]))); i++)
  {
    ast_t* made = replace_cap_and_ephemeral(ast_type(value), caps[i],
      TK_EPHEMERAL);
    bool undecided = false;
    ast_t* recovered = (made != NULL) ?
      recovered_newref_type_cached(made, target_pos, value, false, NULL,
        &undecided, NULL, NULL, opt) : NULL;

    if(recovered != NULL)
    {
      ast_t* outside = type_at_outer(opt, recovered, value, outer);
      may = (outside != NULL) &&
        ((guard_is_subtype_3val(outside, target, opt) != GUARD_REL_NO) ||
        may_fit_typeparam_at(outside, target, caps[i], opt));

      if(outside != recovered)
        ast_free_unattached(outside);
    } else {
      may = undecided;
    }

    ast_free_unattached(recovered);
    ast_free_unattached(made);
  }

  return may;
}

bool newref_value_is_indeterminate(ast_t* dest_type, ast_t* target_pos,
  ast_t* value, newref_target_cache_t* cache, pass_opt_t* opt)
{
  if(!newref_target_may_be_indeterminate(dest_type))
    return false;

  if(unwrap_lifting_newref_call(value, NULL, NULL) == NULL)
    return false;

  bool indeterminate = false;

  if((cache != NULL) && (cache->state != NEWREF_TARGET_UNCHECKED))
  {
    indeterminate = (cache->state == NEWREF_TARGET_INDETERMINATE);
  } else {
    ast_t* resolved = newref_target_type_ex(dest_type, target_pos,
      &indeterminate, opt);

    if(cache != NULL)
    {
      cache->state = indeterminate ?
        NEWREF_TARGET_INDETERMINATE : NEWREF_TARGET_DECIDED;
      cache->resolved = resolved;
    } else {
      ast_free_unattached(resolved);
    }
  }

  if(indeterminate)
  {
    ast_error(opt->check.errors, value, NEWREF_INDET_ERROR);
    return true;
  }

  return false;
}

typedef struct pointer_none_memo_t
{
  alias_memo_t* map;
  astlist_t* owned;
} pointer_none_memo_t;

static const int pointer_none_memo_null = 0;

static void pointer_none_memo_free(pointer_none_memo_t* memo)
{
  alias_memo_free(memo->map);

  for(astlist_t* p = memo->owned; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(memo->owned);
}

// Converts a `Pointer` type (looking through aliases, viewpoints, type
// parameter upper bounds, intersections, and unions) to a `Pointer[None]`
// type, or returns NULL if `type` isn't a `Pointer` type. The caller frees
// the result.
static ast_t* as_pointer_none_rec(ast_t* type, astlist_t* seen_tps,
  astlist_t* seen_aliases, pointer_none_memo_t* memo, bool* hit_cycle,
  pass_opt_t* opt)
{
  if(type == NULL)
    return NULL;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(!is_pointer(type))
        return NULL;

      ast_t* pointer = ast_dup(type);
      ast_t* typearg = ast_child(ast_childidx(pointer, 2));
      ast_replace(&typearg, type_builtin(opt, type, "None"));
      return pointer;
    }

    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(memo->map, type, &cached))
        return (cached == &pointer_none_memo_null) ?
          NULL : ast_dup((ast_t*)cached);

      if(seen_alias_contains(seen_aliases, type))
      {
        *hit_cycle = true;
        return NULL;
      }

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      bool local_cycle = false;
      seen_aliases = astlist_push(seen_aliases, type);
      ast_t* pointer = as_pointer_none_rec(unfolded, seen_tps, seen_aliases,
        memo, &local_cycle, opt);
      ast_t* popped;
      seen_aliases = astlist_pop(seen_aliases, &popped);
      (void)popped;
      ast_free_unattached(unfolded);

      if(local_cycle)
      {
        *hit_cycle = true;
      } else if(pointer == NULL) {
        alias_memo_add(&memo->map, type, &pointer_none_memo_null);
      } else {
        ast_t* copy = ast_dup(pointer);
        memo->owned = astlist_push(memo->owned, copy);
        alias_memo_add(&memo->map, type, copy);
      }

      return pointer;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      ast_t* pointer = as_pointer_none_rec(right, seen_tps, seen_aliases, memo,
        hit_cycle, opt);

      if(pointer == NULL)
        return NULL;

      ast_t* viewed = viewpoint_rebuild_arrow(type, left, pointer, opt);
      ast_free_unattached(pointer);
      return viewed;
    }

    case TK_TYPEPARAMREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(memo->map, type, &cached))
        return (cached == &pointer_none_memo_null) ?
          NULL : ast_dup((ast_t*)cached);

      ast_t* def = (ast_t*)ast_data(type);
      ast_t* root = (def != NULL) ? typeparam_root(def) : NULL;

      if(root == NULL)
        return NULL;

      if(astlist_find(seen_tps, root) != NULL)
      {
        *hit_cycle = true;
        return NULL;
      }

      ast_t* upper = typeparam_upper(type, opt);

      if(upper == NULL)
        return NULL;

      bool local_cycle = false;
      seen_tps = astlist_push(seen_tps, root);
      ast_t* pointer = as_pointer_none_rec(upper, seen_tps, seen_aliases, memo,
        &local_cycle, opt);
      ast_t* popped;
      seen_tps = astlist_pop(seen_tps, &popped);
      (void)popped;
      ast_free_unattached(upper);

      if(local_cycle)
      {
        *hit_cycle = true;
      } else if(pointer == NULL) {
        alias_memo_add(&memo->map, type, &pointer_none_memo_null);
      } else {
        ast_t* copy = ast_dup(pointer);
        memo->owned = astlist_push(memo->owned, copy);
        alias_memo_add(&memo->map, type, copy);
      }

      return pointer;
    }

    case TK_ISECTTYPE:
    {
      if(ast_checkflag(type, AST_FLAG_MODIFIED_SUBJECT))
      {
        ast_t* first = ast_child(type);

        if((first == NULL) || (ast_sibling(first) == NULL))
          return NULL;

        return as_pointer_none_rec(first, seen_tps, seen_aliases, memo,
          hit_cycle, opt);
      }

      ast_t* acc = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* part = as_pointer_none_rec(child, seen_tps, seen_aliases, memo,
          hit_cycle, opt);

        if(acc == NULL)
        {
          if(part == NULL)
            continue;

          // Backfill earlier non-Pointer members lazily to avoid cloning
          // non-Pointer intersections.
          for(ast_t* prev = ast_child(type); prev != child;
            prev = ast_sibling(prev))
          {
            ast_t* dup = ast_dup(prev);

            if(acc == NULL)
            {
              acc = dup;
            } else {
              ast_t* next = type_isect(opt, acc, dup);

              if(next != acc)
                ast_free_unattached(acc);

              if(next != dup)
                ast_free_unattached(dup);

              acc = next;
            }
          }
        } else if(part == NULL) {
          part = ast_dup(child);
        }

        if(acc == NULL)
        {
          acc = part;
        } else {
          ast_t* next = type_isect(opt, acc, part);

          if(next != acc)
            ast_free_unattached(acc);

          if(next != part)
            ast_free_unattached(part);

          acc = next;
        }
      }

      return acc;
    }

    case TK_UNIONTYPE:
    {
      ast_t* acc = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* part = as_pointer_none_rec(child, seen_tps, seen_aliases, memo,
          hit_cycle, opt);

        if(part == NULL)
        {
          ast_free_unattached(acc);
          return NULL;
        }

        acc = type_union_owned(opt, acc, part);
      }

      return acc;
    }

    default:
      return NULL;
  }
}

static ast_t* as_pointer_none(ast_t* type, pass_opt_t* opt)
{
  pointer_none_memo_t memo = {NULL, NULL};
  bool hit_cycle = false;
  ast_t* res = as_pointer_none_rec(type, NULL, NULL, &memo, &hit_cycle, opt);
  pointer_none_memo_free(&memo);
  return res;
}

bool value_type_fits(ast_t* type, ast_t* target, bool bare_arg,
  errorframe_t* errorf, pass_opt_t* opt)
{
  errorframe_t info = NULL;
  bool ok = is_subtype(type, target, (errorf != NULL) ? &info : NULL, opt);
  ast_t* pointer = (!ok && bare_arg) ? as_pointer_none(type, opt) : NULL;

  // `Pointer[None]` takes any type argument. If `pointer` fits except for its
  // capabilities, report that and not the type arguments.
  if((pointer != NULL) && is_subtype_ignore_cap(pointer, target, NULL, opt))
  {
    errorframe_discard(&info);
    ok = is_subtype(pointer, target, (errorf != NULL) ? &info : NULL, opt);

    if(!ok && (errorf != NULL))
    {
      // stringtab makes equal names the same pointer.
      const char* from = ast_print_type(type, opt->strtab);
      const char* to = ast_print_type(pointer, opt->strtab);

      if(from != to)
      {
        ast_error_frame(errorf, type,
          "the parameter takes a Pointer to any type, so %s is checked as %s",
          from, to);
      }
    }
  }

  ast_free_unattached(pointer);

  if(!ok && (errorf != NULL))
    errorframe_append(errorf, &info);

  return ok;
}

// Whether a type can have methods of different types for one call, some with
// more parameters than others.
static bool can_be_union(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return can_be_union(ast_childidx(type, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      return true;

    default:
      return false;
  }
}

// `params` has the parameters that every member of a union has. Checks that
// each member can run without an argument for its other ones.
static bool check_later_params(pass_opt_t* opt, ast_t* lhs, ast_t* params,
  ast_t* positional, default_arg_ctx_t* def_ctx)
{
  if(!can_be_union(def_ctx->receiver_type))
    return true;

  if(!ensure_default_arg_ctx(opt, lhs, def_ctx))
    return false;

  const char* name = ast_name(ast_childidx(method_ref_unqualified(lhs), 1));
  omitted_default_t kind = OMITTED_CALLEE;
  ast_t* missing = NULL;

  for(size_t i = ast_childcount(params); kind == OMITTED_CALLEE; i++)
    kind = lookup_omitted_default(opt, lhs, def_ctx->effective,
      &def_ctx->dispatch_this, name, method_ref_typeargs(lhs), i, &missing);

  if(kind == OMITTED_ABSENT)
    return true;

  ast_t* at = (ast_child(positional) != NULL) ? positional : lhs;

  if(kind == OMITTED_NONE)
  {
    ast_error(opt->check.errors, at, "not enough arguments: a member of the "
      "receiver's type needs one that another member doesn't take");

    if(missing != NULL)
      ast_error_continue(opt->check.errors, missing,
        "this parameter has no default argument");
  } else {
    ast_error(opt->check.errors, at, "can't call this method: a member of the "
      "receiver's type has a parameter with the default __loc that another "
      "member doesn't have");
  }

  return false;
}

static bool methods_take_arg(pass_opt_t* opt, ast_t* call, ast_t* param,
  ast_t* arg, bool is_bare, bool partial, errorframe_t* frame);

static bool check_arg_types_inner(pass_opt_t* opt, ast_t* lhs, ast_t* params,
  ast_t* positional, bool partial, bool is_bare, default_arg_ctx_t* def_ctx)
{
  // Check positional args vs params.
  ast_t* param = ast_child(params);
  ast_t* arg = ast_child(positional);

  while(arg != NULL)
  {
    if(ast_id(arg) == TK_NONE)
    {
      if(partial)
      {
        // Don't check missing arguments for partial application.
        arg = ast_sibling(arg);
        param = ast_sibling(param);
        continue;
      } else {
        // Pick up a default argument if we can.
        if(!apply_default_arg(opt, lhs, param, &arg, def_ctx))
          return false;

        if(ast_id(arg) == TK_OMITTEDARG)
        {
          arg = ast_sibling(arg);
          param = ast_sibling(param);
          continue;
        }
      }
    }

    ast_t* p_type = ast_childidx(param, 1);
    ast_t* context_type = NULL;

    if(is_type_literal(ast_type(arg)) && !call_context_param(opt,
      ast_parent(lhs), param, arg, &context_type))
      return false;

    bool coerced = coerce_literals(&arg,
      (context_type != NULL) ? context_type : p_type, opt);
    ast_free_unattached(context_type);

    if(!coerced)
      return false;

    if(jumps_away_no_value(opt, arg, "an argument"))
      return false;

    if(is_typecheck_error(ast_type(arg)) || !control_finish_arg(opt, arg))
      return false;

    ast_t* arg_type = ast_type(arg);
    errorframe_t info = NULL;
    ast_t* wp_type;
    ast_t* recovered_arg_type;
    bool had_error = false;
    bool fits = arg_fits_param(opt, arg, p_type, is_bare, partial, &wp_type,
      &recovered_arg_type, &had_error, &info);

    if(had_error)
    {
      errorframe_discard(&info);
      ast_free_unattached(wp_type);
      ast_free_unattached(recovered_arg_type);
      return false;
    }

    if(!fits && (wp_type != NULL) && assume_complete_this(opt, arg))
    {
      errorframe_discard(&info);
      ast_free_unattached(wp_type);
      ast_free_unattached(recovered_arg_type);
      arg_type = ast_type(arg);
      fits = arg_fits_param(opt, arg, p_type, is_bare, partial, &wp_type,
        &recovered_arg_type, &had_error, &info);

      if(had_error)
      {
        errorframe_discard(&info);
        ast_free_unattached(wp_type);
        ast_free_unattached(recovered_arg_type);
        return false;
      }
    }

    if(recovered_arg_type != NULL)
      arg_type = recovered_arg_type;

    if(!fits && !is_typecheck_error(arg_type) &&
      methods_take_arg(opt, ast_parent(lhs), param, arg, is_bare, partial,
        &info))
    {
      fits = true;
      errorframe_discard(&info);
    }

    if(!fits && (wp_type == NULL))
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, arg, "argument not assignable to parameter");
      ast_error_frame(&frame, param, "parameter type is illegal: %s",
                      ast_print_type(p_type, opt->strtab));
      errorframe_append(&frame, &info);
      errorframe_report(&frame, opt->check.errors);
      ast_free_unattached(recovered_arg_type);

      return false;
    }
    else if(!fits)
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, arg, "argument not assignable to parameter");
      ast_error_frame(&frame, arg, "argument type is %s",
                      ast_print_type(arg_type, opt->strtab));
      ast_error_frame(&frame, param, "parameter type requires %s",
                      ast_print_type(wp_type, opt->strtab));

      if (ast_childcount(arg) > 1)
        ast_error_frame(&frame, arg,
          "note that arguments must be separated by a comma");

      if(ast_checkflag(ast_type(arg), AST_FLAG_INCOMPLETE))
        ast_error_frame(&frame, arg,
          "this might be possible if all fields were already defined");

      final_tag_note(opt, &frame, arg);

      bool consume_helps = consumed_arg_fits(opt, arg, p_type, is_bare, false,
        partial);

      // The check of an iftype adds the note to its branches. It stops at the
      // first member of `p_type` that a branch doesn't fit, and it doesn't take
      // into account that a partial application passes an alias.
      if(iftype_of_value(arg) == NULL)
      {
        if(consume_helps)
          ast_error_frame(&info, arg, EPHEMERAL_CAP_HINT);
      } else if(!consume_helps &&
        (partial || (ast_id(p_type) == TK_ISECTTYPE))) {
        errorframe_remove(&info, EPHEMERAL_CAP_HINT);
      }

      add_maybe_consumed_notes(opt, &frame, &info, arg);

      // Only explain the 'this->' viewpoint when it is actually the cause:
      // the reified requirement still carries the arrow (so it genuinely
      // depends on the receiver), and the argument would be assignable if
      // capabilities were ignored (so the failure is about the capability,
      // not the entity).
      if(type_contains_any_this(wp_type) &&
        is_subtype_ignore_cap(arg_type, wp_type, NULL, opt))
        ast_error_frame(&frame, param,
          "this parameter's type is adapted through the receiver's "
          "viewpoint (the 'this->' arrow), so the capability it requires "
          "depends on how the receiver is viewed, not just the capability "
          "written in the type");

      errorframe_append(&frame, &info);

      // If the members of a union take types that don't combine, `wp_type` is
      // only the first one that the argument doesn't fit.
      ast_t* required = consume_type(p_type, TK_NONE, false, NULL, opt);

      if(!param_types_dont_combine(opt, p_type, required))
        value_ref_change_note(opt, &frame, arg, arg_type, wp_type);

      ast_free_unattached(required);
      errorframe_report(&frame, opt->check.errors);
      ast_free_unattached(wp_type);
      ast_free_unattached(recovered_arg_type);
      return false;
    }

    ast_free_unattached(wp_type);
    ast_free_unattached(recovered_arg_type);
    arg = ast_sibling(arg);
    param = ast_sibling(param);
  }

  return partial || is_bare ||
    check_later_params(opt, lhs, params, positional, def_ctx);
}

static bool check_arg_types(pass_opt_t* opt, ast_t* lhs, ast_t* params,
  ast_t* positional, bool partial, bool is_bare)
{
  default_arg_ctx_t def_ctx = {
    method_receiver_type(lhs), NULL, dispatch_this_ref_init(NULL, NULL)
  };
  bool ok = check_arg_types_inner(opt, lhs, params, positional, partial,
    is_bare, &def_ctx);
  free_default_arg_ctx(&def_ctx);
  return ok;
}

// Records why ponyc can't tell about a receiver of type `r_type`, unless
// `cause` is NULL or already has a cause.
static void set_cause(undecided_cause_t* cause, undecided_rule_t rule,
  ast_t* pos, ast_t* type, ast_t* r_type)
{
  if((cause == NULL) || (cause->rule != UNDECIDED_NONE))
    return;

  // `pos` can be in a copy of the method that is freed before the error.
  *cause = (undecided_cause_t){rule, ast_from(pos, TK_NONE), ast_dup(type),
    ast_dup(r_type)};
}

// Whether a receiver of type `receiver_type` can recover for the call of `lhs`,
// if that gives a `result`: the result is safe or unused.
static guard_rel_t result_safe_to_recover(pass_opt_t* opt, ast_t* lhs,
  ast_t* receiver_type, ast_t* result)
{
  // The result of a chained method is always unused, even when the chain's
  // value, which is its receiver, is used.
  if((ast_id(lhs) == TK_FUNCHAIN) || (ast_id(lhs) == TK_BECHAIN) ||
    !is_result_needed(ast_parent(lhs), opt))
    return GUARD_REL_YES;

  return safe_to_autorecover_3val(receiver_type, result, EXTRACT, false, opt);
}

// Whether a receiver of type `r_type` can recover (ie not alias its type) for
// the call of `lhs`: all arguments are safe and the result is either safe or
// unused. Without `positional`, this doesn't check the arguments. A NULL result
// counts as safe. `all` is as in args_type_safe, and `cause` is as in
// call_may_use_method.
static guard_rel_t call_can_recover(pass_opt_t* opt, ast_t* lhs, ast_t* r_type,
  ast_t* positional, ast_t* result, bool all, undecided_cause_t* cause)
{
  ast_t* arg = NULL;
  guard_rel_t safe = (result == NULL) ? GUARD_REL_YES :
    result_safe_to_recover(opt, lhs, r_type, result);

  if((positional != NULL) && (safe != GUARD_REL_NO))
    safe = guard_rel_and(safe, args_type_safe(opt, positional,
      safe_to_write_receiver, r_type, all, &arg));

  if(safe == GUARD_REL_INDETERMINATE)
  {
    if(arg != NULL)
      set_cause(cause, UNDECIDED_STORE, arg, ast_type(arg), r_type);
    else
      set_cause(cause, UNDECIDED_RETURN, ast_parent(lhs), result, r_type);
  }

  return safe;
}

static guard_rel_t auto_recover_call(ast_t* ast, ast_t* receiver_type,
  pass_opt_t* opt, ast_t* positional, ast_t* result, undecided_cause_t* cause)
{
  switch(ast_id(ast))
  {
    case TK_FUNREF:
    case TK_FUNAPP:
    case TK_FUNCHAIN:
      break;

    default:
      pony_assert(0);
      break;
  }

  return call_can_recover(opt, ast, receiver_type, positional, result, true,
    cause);
}

// `type`, a type in the signature of a method with these type parameters, or
// NULL if it depends on method type arguments that aren't known yet. `typeargs`
// has the known ones, or is NULL. The caller frees the result.
static ast_t* known_type(pass_opt_t* opt, ast_t* typeparams, ast_t* type,
  ast_t* typeargs)
{
  if((ast_id(typeparams) == TK_NONE) ||
    !type_mentions_typeparams(type, typeparams))
    return ast_dup(type);

  if((typeargs == NULL) ||
    (ast_childcount(typeparams) != ast_childcount(typeargs)))
    return NULL;

  return reify(type, typeparams, typeargs, opt, true);
}

// Whether every value of the type of `param` is safe to write into a receiver
// of type `r_type`. A type that isn't known yet counts as safe. `typeargs` is
// as in known_type, and `cause` is as in call_may_use_method.
static guard_rel_t param_can_recover(pass_opt_t* opt, ast_t* r_type,
  ast_t* typeparams, ast_t* param, ast_t* typeargs, undecided_cause_t* cause)
{
  ast_t* known = known_type(opt, typeparams, ast_childidx(param, 1), typeargs);
  guard_rel_t safe = (known == NULL) ? GUARD_REL_YES :
    safe_to_autorecover_3val(r_type, known, WRITE, false, opt);

  if(safe == GUARD_REL_INDETERMINATE)
    set_cause(cause, UNDECIDED_STORE, param, known, r_type);

  ast_free_unattached(known);
  return safe;
}

// Whether each type in `type` has a capability that a method with the receiver
// capability `cap` accepts without recovering.
static bool has_cap_for_method(ast_t* type, token_id cap)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return is_cap_sub_cap(type_cap(type), type_eph(type), cap, TK_NONE);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!has_cap_for_method(child, cap))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool result = (unfolded != NULL) && has_cap_for_method(unfolded, cap);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

// True if a receiver of type `r_type` can clearly call a method that needs a
// `cap` without recovering. Then it doesn't matter whether it can recover.
// Finding that out can take a lot of work if ponyc can't tell about an
// argument. If this is false, use receiver_may_call_3val.
static bool receiver_needs_no_recovery(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* r_type, token_id cap)
{
  // A check that fails can take a lot of work too, so look at the capabilities
  // first.
  return has_cap_for_method(r_type, cap) &&
    receiver_type_may_call(opt, call, lhs, r_type, cap, false);
}

// Whether a receiver of type `r_type` can call a method that needs a `cap`.
// `recovers` is whether the receiver can recover, and `why` is why ponyc can't
// tell that. Moves `why` to `cause` if that's why ponyc can't tell about the
// call, unless `cause` is NULL or has an earlier one. Otherwise frees it.
static guard_rel_t receiver_may_call_3val(pass_opt_t* opt, ast_t* call,
  ast_t* lhs, ast_t* r_type, token_id cap, guard_rel_t recovers,
  undecided_cause_t* why, undecided_cause_t* cause)
{
  guard_rel_t allowed = GUARD_REL_NO;

  // A receiver that can be used without recovering doesn't need the answer.
  // That check can take a lot of work if it fails, so don't do it first.
  if(receiver_type_may_call(opt, call, lhs, r_type, cap,
    recovers == GUARD_REL_YES))
    allowed = GUARD_REL_YES;
  else if((recovers == GUARD_REL_INDETERMINATE) &&
    receiver_type_may_call(opt, call, lhs, r_type, cap, true))
    allowed = GUARD_REL_INDETERMINATE;

  if((allowed == GUARD_REL_INDETERMINATE) && (cause != NULL) &&
    (cause->rule == UNDECIDED_NONE))
    *cause = *why;
  else
    undecided_cause_free(why);

  return allowed;
}

// call_may_use_method for a method with the receiver capability `cap` and this
// result. `result` is NULL if it isn't known yet, and then it doesn't rule out
// the call.
static guard_rel_t receiver_allows_result(pass_opt_t* opt, ast_t* call,
  ast_t* r_type, token_id cap, ast_t* result, bool all,
  undecided_cause_t* cause)
{
  AST_GET_CHILDREN(call, lhs, positional);

  // A partial application inside an iftype can store an argument as the type of
  // its parameter (plan_partial_capture), and that can be safe when the
  // argument's own type isn't.
  bool check_args = (ast_id(lhs) != TK_FUNAPP) ||
    (typeparam_then_iftype(call, NULL) == NULL);
  guard_rel_t allowed = GUARD_REL_YES;

  if(!receiver_needs_no_recovery(opt, call, lhs, r_type, cap))
  {
    undecided_cause_t why = {UNDECIDED_NONE, NULL, NULL, NULL};
    guard_rel_t recovers = call_can_recover(opt, lhs, r_type,
      check_args ? positional : NULL, result, all, &why);
    allowed = receiver_may_call_3val(opt, call, lhs, r_type, cap, recovers,
      &why, cause);
  }

  return (allowed == GUARD_REL_NO) ? allowed : guard_rel_and(allowed,
    recover_allows_method(opt, call, cap, result, all, cause));
}

guard_rel_t call_may_use_method(pass_opt_t* opt, ast_t* call, ast_t* r_type,
  ast_t* fun, ast_t* typeargs, bool all_args, undecided_cause_t* cause)
{
  ast_t* result = known_type(opt, ast_childidx(fun, 2), ast_childidx(fun, 4),
    typeargs);
  guard_rel_t allowed = receiver_allows_result(opt, call, r_type,
    ast_id(ast_child(fun)), result, all_args, cause);
  ast_free_unattached(result);
  return allowed;
}

// Whether the receiver of `call`, a call or the qualification of its method,
// can use `fun`, the method of one of its members. A type that depends on
// method type arguments that aren't known yet doesn't rule that out. The
// arguments of a call have no type yet when its method is qualified, so they
// don't either.
static bool receiver_may_use(pass_opt_t* opt, ast_t* call, ast_t* fun)
{
  if(!method_checks_receiver(fun))
    return true;

  ast_t* lhs = ast_child(call);
  ast_t* type = ast_type(ast_child(method_ref_unqualified(lhs)));
  ast_t* r_type = captured_receiver_type(opt, lhs, type);

  if(r_type == NULL)
    return true;

  bool ok;

  if(ast_id(call) == TK_CALL)
  {
    ok = call_may_use_method(opt, call, r_type, fun, method_ref_typeargs(lhs),
      false, NULL) == GUARD_REL_YES;
  } else {
    ast_t* user = ast_parent(call);
    bool gives_result = (ast_id(lhs) != TK_FUNCHAIN) &&
      (ast_id(lhs) != TK_BECHAIN) && (ast_id(user) == TK_CALL) &&
      is_result_needed(user, opt);
    ast_t* result = gives_result ? known_type(opt, ast_childidx(fun, 2),
      ast_childidx(fun, 4), NULL) : NULL;
    bool recovers = (result == NULL) ||
      safe_to_autorecover(r_type, result, EXTRACT, false, opt);
    ast_free_unattached(result);
    ok = receiver_type_may_call(opt, user, lhs, r_type,
      ast_id(ast_child(fun)), recovers);
  }

  if(r_type != type)
    ast_free_unattached(r_type);

  return ok;
}

// Whether a ref or box method with this signature may treat a receiver of type
// `r_type` as ref when it is iso or trn, if code can call it with any values of
// its parameter types and gets the result. All of them have to be safe to move
// into or out of the receiver. A type that depends on method type arguments
// that aren't known yet counts as safe. `typeargs` is as in known_type. `pos`
// is where errors about the result point, and `cause` is as in
// call_may_use_method.
static guard_rel_t any_call_can_recover(pass_opt_t* opt, ast_t* pos,
  ast_t* r_type, ast_t* typeparams, ast_t* params, ast_t* result,
  ast_t* typeargs, undecided_cause_t* cause)
{
  ast_t* known = known_type(opt, typeparams, result, typeargs);
  guard_rel_t safe = (known == NULL) ? GUARD_REL_YES :
    safe_to_autorecover_3val(r_type, known, EXTRACT, false, opt);

  if(safe == GUARD_REL_INDETERMINATE)
    set_cause(cause, UNDECIDED_RETURN, pos, known, r_type);

  ast_free_unattached(known);

  for(ast_t* param = ast_child(params);
    (safe != GUARD_REL_NO) && (param != NULL); param = ast_sibling(param))
    safe = guard_rel_and(safe,
      param_can_recover(opt, r_type, typeparams, param, typeargs, cause));

  return safe;
}

guard_rel_t addressof_may_use_method(pass_opt_t* opt, ast_t* from,
  ast_t* r_type, ast_t* fun, ast_t* typeargs, undecided_cause_t* cause)
{
  AST_GET_CHILDREN(fun, cap, id, typeparams, params, result);

  if(receiver_needs_no_recovery(opt, from, from, r_type, ast_id(cap)))
    return GUARD_REL_YES;

  undecided_cause_t why = {UNDECIDED_NONE, NULL, NULL, NULL};
  guard_rel_t recovers = any_call_can_recover(opt, from, r_type, typeparams,
    params, result, typeargs, &why);
  return receiver_may_call_3val(opt, from, from, r_type, ast_id(cap), recovers,
    &why, cause);
}

guard_rel_t receiver_allows_typeargs(pass_opt_t* opt, ast_t* call,
  ast_t* typeargs, ast_t** out_result, bool* must_be_sendable)
{
  if(out_result != NULL)
    *out_result = NULL;

  if(must_be_sendable != NULL)
    *must_be_sendable = false;

  ast_t* lhs = ast_child(call);

  if((ast_id(lhs) != TK_FUNREF) && (ast_id(lhs) != TK_FUNCHAIN))
    return GUARD_REL_YES;

  AST_GET_CHILDREN(ast_type(lhs), cap, typeparams, params, result);
  ast_t* r_type = method_receiver_type(lhs);

  if((ast_id(cap) == TK_AT) || is_typecheck_error(r_type))
    return GUARD_REL_YES;

  ast_t* effective_r = method_ref_effective_receiver_type(lhs, r_type, opt);

  if(effective_r == NULL)
    return GUARD_REL_YES;

  ast_t* r_result = reify(result, typeparams, typeargs, opt, true);
  undecided_cause_t cause = {UNDECIDED_NONE, NULL, NULL, NULL};
  guard_rel_t allowed = receiver_allows_result(opt, call, effective_r,
    ast_id(cap), r_result, false, &cause);

  if((must_be_sendable != NULL) && (allowed == GUARD_REL_INDETERMINATE))
    *must_be_sendable = (cause.rule == UNDECIDED_SENDABLE_ARG) ||
      (cause.rule == UNDECIDED_SENDABLE_RESULT) ||
      (cause.rule == UNDECIDED_SENDABLE_RECEIVER);

  undecided_cause_free(&cause);

  if(effective_r != r_type)
    ast_free_unattached(effective_r);

  if(out_result != NULL)
    *out_result = r_result;
  else
    ast_free_unattached(r_result);

  return allowed;
}

bool is_method_ref(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_FUNREF:
    case TK_BEREF:
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_FUNCHAIN:
    case TK_BECHAIN:
      return true;

    default:
      return false;
  }
}

ast_t* method_ref_unqualified(ast_t* ref)
{
  ast_t* child = ast_child(ref);

  if(ast_id(child) == ast_id(ref))
    return child;

  return ref;
}

ast_t* method_ref_typeargs(ast_t* ref)
{
  return (method_ref_unqualified(ref) != ref) ? ast_childidx(ref, 1) : NULL;
}

size_t addressof_param_count(ast_t* address)
{
  ast_t* type = ast_type(ast_child(address));
  pony_assert(ast_id(type) == TK_FUNTYPE);
  return ast_childcount(ast_childidx(type, 2));
}

ast_t* chain_receiver(ast_t* call)
{
  pony_assert(ast_id(call) == TK_CALL);
  ast_t* lhs = ast_child(call);

  if((ast_id(lhs) != TK_FUNCHAIN) && (ast_id(lhs) != TK_BECHAIN))
    return NULL;

  return ast_child(method_ref_unqualified(lhs));
}

ast_t* method_ref_effective_receiver_type(ast_t* method_ref,
  ast_t* receiver_type, pass_opt_t* opt)
{
  if((method_ref == NULL) || (receiver_type == NULL) ||
    is_typecheck_error(receiver_type))
    return receiver_type;

  ast_t* unqualified = method_ref_unqualified(method_ref);

  if(ast_has_annotation(unqualified, INFIX_ALIASED_RECEIVER_ANNOTATION,
    opt->strtab))
    return alias_keep_ephemeral(receiver_type, opt);

  return receiver_type;
}

ast_t* unwrap_single_seq_expr(ast_t* ast)
{
  while((ast != NULL) && (ast_id(ast) == TK_SEQ) && (ast_childcount(ast) == 1))
    ast = ast_child(ast);

  return ast;
}

static bool expr_matches_infix_target(ast_t* node, bool target_is_this,
  ast_t* target_def)
{
  node = unwrap_single_seq_expr(node);

  if(node == NULL)
    return false;

  if(target_is_this)
    return ast_id(node) == TK_THIS;

  switch(ast_id(node))
  {
    case TK_LETREF:
    case TK_VARREF:
    case TK_PARAMREF:
      return (ast_t*)ast_data(node) == target_def;

    default:
      return false;
  }
}

static bool assign_lhs_writes_target(ast_t* node, ast_t* target_def)
{
  node = unwrap_single_seq_expr(node);

  if(node == NULL)
    return false;

  if(ast_id(node) == TK_TUPLE)
  {
    for(ast_t* child = ast_child(node); child != NULL;
      child = ast_sibling(child))
    {
      if(assign_lhs_writes_target(child, target_def))
        return true;
    }

    return false;
  }

  return (ast_id(node) == TK_VARREF) &&
    ((ast_t*)ast_data(node) == target_def);
}

static bool subtree_modifies_infix_target(pass_opt_t* opt, ast_t* node,
  bool target_is_this, ast_t* target_def)
{
  if(node == NULL)
    return false;

  if(ast_has_annotation(node, COPIED_DEFAULT_ANNOTATION, opt->strtab))
    return false;

  switch(ast_id(node))
  {
    case TK_CONSUME:
    {
      ast_t* term = ast_childidx(node, 1);

      if(expr_matches_infix_target(term, target_is_this, target_def))
        return true;

      return false;
    }

    case TK_ADDRESS:
    {
      ast_t* term = ast_child(node);

      if(expr_matches_infix_target(term, target_is_this, target_def))
        return true;

      return subtree_modifies_infix_target(opt, term, target_is_this,
        target_def);
    }

    case TK_ASSIGN:
    {
      AST_GET_CHILDREN(node, left, right);

      if(!target_is_this && assign_lhs_writes_target(left, target_def))
        return true;

      return subtree_modifies_infix_target(opt, right, target_is_this,
        target_def) ||
        subtree_modifies_infix_target(opt, left, target_is_this, target_def);
    }

    // Before PASS_EXPR lowers object literals and lambdas into constructor
    // calls, their method bodies have their own `this` and run later; only
    // field initializers and explicit capture expressions run in this scope.
    case TK_OBJECT:
    {
      ast_t* members = ast_childidx(node, 2);

      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
      {
        switch(ast_id(m))
        {
          case TK_FVAR:
          case TK_FLET:
          case TK_EMBED:
            if(subtree_modifies_infix_target(opt, ast_childidx(m, 2),
              target_is_this, target_def))
              return true;
            break;

          default:
            break;
        }
      }

      return false;
    }

    case TK_LAMBDA:
    case TK_BARELAMBDA:
    {
      ast_t* captures = ast_childidx(node, 4);
      return subtree_modifies_infix_target(opt, captures, target_is_this,
        target_def);
    }

    default:
      break;
  }

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    if(subtree_modifies_infix_target(opt, child, target_is_this, target_def))
      return true;
  }

  return false;
}

bool receiver_stays_unaliased(pass_opt_t* opt, ast_t* receiver,
  ast_t* positional)
{
  receiver = unwrap_single_seq_expr(receiver);

  if(receiver == NULL)
    return false;

  bool target_is_this = false;
  ast_t* target_def = NULL;

  switch(ast_id(receiver))
  {
    case TK_THIS:
      target_is_this = true;
      break;

    case TK_LETREF:
    case TK_VARREF:
      target_def = (ast_t*)ast_data(receiver);

      if((target_def == NULL) ||
        (literal_field_for_decl(opt, target_def) != NULL))
        return false;
      break;

    case TK_PARAMREF:
      target_def = (ast_t*)ast_data(receiver);

      if(target_def == NULL)
        return false;
      break;

    default:
      return false;
  }

  return !subtree_modifies_infix_target(opt, positional, target_is_this,
    target_def);
}

static guard_rel_t is_sendable(ast_t* context, ast_t* target, ast_t* type,
  pass_opt_t* opt)
{
  (void)context;
  (void)target;
  return sendable_3val(type, opt);
}

// Whether `call` can run a method with the receiver capability `cap` and this
// result under the rule about receivers from outside the enclosing recover
// expression, if there is one. That rule needs sendable arguments and a
// sendable result. A NULL result counts as sendable. `all` is as in
// args_type_safe, and `cause` is as in call_may_use_method.
static guard_rel_t recover_allows_method(pass_opt_t* opt, ast_t* call,
  token_id cap, ast_t* result, bool all, undecided_cause_t* cause)
{
  // If the method is tag, the call is always safe.
  if((opt->check.frame->recover == NULL) || (cap == TK_TAG))
    return GUARD_REL_YES;

  AST_GET_CHILDREN(call, lhs, positional);
  ast_t* receiver = ast_child(method_ref_unqualified(lhs));

  if(!is_outer_reference(opt, receiver))
    return GUARD_REL_YES;

  ast_t* r_type = ast_type(receiver);
  guard_rel_t receiver_ok = sendable_3val(r_type, opt);

  if(receiver_ok == GUARD_REL_YES)
    return receiver_ok;

  ast_t* arg = NULL;
  guard_rel_t values_ok = args_type_safe(opt, positional, is_sendable, NULL,
    all, &arg);

  if((result != NULL) && (values_ok != GUARD_REL_NO))
    values_ok = guard_rel_and(values_ok, sendable_3val(result, opt));

  guard_rel_t allowed = guard_rel_or(receiver_ok, values_ok);

  if(allowed == GUARD_REL_INDETERMINATE)
  {
    if(receiver_ok == GUARD_REL_INDETERMINATE)
      set_cause(cause, UNDECIDED_SENDABLE_RECEIVER, receiver, r_type, r_type);
    else if(arg != NULL)
      set_cause(cause, UNDECIDED_SENDABLE_ARG, arg, ast_type(arg), r_type);
    else
      set_cause(cause, UNDECIDED_SENDABLE_RESULT, call, result, r_type);
  }

  return allowed;
}

// Whether the call in `ast` obeys the rule of recover_allows_method.
static guard_rel_t nonsendable_recover_allows(pass_opt_t* opt, ast_t* ast,
  undecided_cause_t* cause)
{
  AST_GET_CHILDREN(ast_type(ast_child(ast)), cap, typeparams, params, result);
  return recover_allows_method(opt, ast, ast_id(cap), result, true, cause);
}

// Whether a ref or box method may treat a receiver of type `r_type` as ref when
// it is iso or trn. `positional` holds the arguments of the call. It is NULL
// when there is no call, and code can call the function with any values.
// `cause` is as in call_may_use_method.
static guard_rel_t receiver_can_recover(pass_opt_t* opt, ast_t* lhs,
  ast_t* r_type, ast_t* positional, undecided_cause_t* cause)
{
  AST_GET_CHILDREN(ast_type(lhs), cap, typeparams, params, result);

  if(positional != NULL)
    return auto_recover_call(lhs, r_type, opt, positional, result, cause);

  return any_call_can_recover(opt, lhs, r_type, typeparams, params, result,
    NULL, cause);
}

// Whether sendable arguments and a sendable result would let a receiver of type
// `r_type` recover. They don't for every type: nothing can be moved into or out
// of a box, so a written union with a box member never recovers. For a type
// parameter, only an iso or trn that it can be has to recover.
static bool sendable_values_recover(pass_opt_t* opt, ast_t* ast, ast_t* r_type)
{
  ast_t* sendable = type_builtin(opt, ast, "None");
  bool ok = safe_to_autorecover(r_type, sendable, EXTRACT, false, opt) &&
    safe_to_autorecover(r_type, sendable, WRITE, false, opt);
  ast_free_unattached(sendable);
  return ok;
}

static bool receiver_accepted(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* r_type, token_id cap, ast_t* positional);

// Whether the call would be valid with a receiver of type `r_type`. When
// `all_sendable` holds, the arguments and the result count as sendable.
static bool receiver_change_works(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* r_type, token_id cap, ast_t* positional, bool all_sendable)
{
  if(!all_sendable && (positional != NULL) &&
    (nonsendable_recover_allows(opt, ast, NULL) != GUARD_REL_YES))
    return false;

  ast_t* called = captured_receiver_type(opt, lhs, r_type);
  bool ok = false;

  if(called == NULL)
  {
    return false;
  } else if(all_sendable) {
    ok = receiver_type_may_call(opt, ast, lhs, called, cap,
      sendable_values_recover(opt, ast, r_type));
  } else {
    // A partial application's arguments count as any values of the parameter
    // types, including the ones that it takes later.
    ok = receiver_accepted(opt, ast, lhs, called, cap,
      (ast_id(lhs) == TK_FUNAPP) ? NULL : positional);
  }

  if(called != r_type)
    ast_free_unattached(called);

  return ok;
}

// Adds a note that names a change that would make the call valid: sendable
// arguments and a sendable result, a ref enclosing function, or both. Some
// calls that a ref function would fix get no note. In a val function, the
// receiver's type doesn't show whether it depends on `this`. Returns whether it
// added one.
static bool receiver_change_note(pass_opt_t* opt, errorframe_t* frame,
  ast_t* ast, ast_t* lhs, ast_t* r_type, token_id cap, ast_t* positional)
{
  if(receiver_change_works(opt, ast, lhs, r_type, cap, positional, true))
  {
    ast_error_frame(frame, ast,
      "this would be possible if the arguments and return value "
      "were all sendable");
    return true;
  }

  ast_t* fn = ast_nearest(lhs, TK_FUN);

  if((cap != TK_REF) || (fn == NULL) || !can_be_ref_method(fn) ||
    !type_contains_thistype(r_type))
    return false;

  ast_t* this_ref = ast_from(r_type, TK_REF);
  ast_t* ref_r_type = viewpoint_replacethis(r_type, this_ref, true, opt);
  ast_free_unattached(this_ref);

  bool noted = true;

  if(receiver_change_works(opt, ast, lhs, ref_r_type, cap, positional, false))
  {
    ast_error_frame(frame, ast_child(fn),
      "you are trying to change state in a box function; this would be "
      "possible in a ref function");
  } else if(receiver_change_works(opt, ast, lhs, ref_r_type, cap, positional,
    true)) {
    ast_error_frame(frame, ast_child(fn),
      "you are trying to change state in a box function; this would be "
      "possible in a ref function if the arguments and return value were all "
      "sendable");
  } else {
    noted = false;
  }

  ast_free_unattached(ref_r_type);
  return noted;
}

typedef struct captured_call_t
{
  ast_t* ast;
  ast_t* lhs;
  token_id cap;
  ast_t* positional;
} captured_call_t;

static bool captured_call_works(pass_opt_t* opt, ast_t* type, void* data)
{
  captured_call_t* call = (captured_call_t*)data;
  return receiver_change_works(opt, call->ast, call->lhs, type, call->cap,
    call->positional, false);
}

// Adds notes if the call would be valid if the method around the literal that
// captured the receiver was ref, alone or together with the method that the call
// is in.
static void captured_receiver_note(pass_opt_t* opt, errorframe_t* frame,
  ast_t* ast, ast_t* lhs, ast_t* r_type, token_id cap, ast_t* positional)
{
  captured_call_t call = {ast, lhs, cap, positional};
  ref_change_t change;

  if((cap != TK_REF) || !find_ref_change(opt, lhs, r_type, captured_call_works,
    &call, &change) || (change.captured == NULL))
    return;

  if(change.own == NULL)
  {
    ast_error_frame(frame, change.captured,
      "you are trying to change state that was captured in a box function; "
      "this would be possible if that function were ref");
    return;
  }

  ast_error_frame(frame, change.captured,
    "you are trying to change state that was captured in a box function; this "
    "would be possible if that function and the one that changes the state "
    "were both ref");
  ast_error_frame(frame, change.own,
    "this receiver capability would also have to be ref");
}

// Adds the first capability of the type parameter `r_type` that can't be a
// `t_type`, even if an iso or trn becomes a ref. The subtype check can't name
// it, because it compares the least upper bound of all of them. Returns false
// if there is none, or if `r_type` isn't a type parameter.
static bool recovered_receiver_frame(errorframe_t* frame, ast_t* pos,
  ast_t* r_type, ast_t* t_type, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if((ast_id(r_type) != TK_TYPEPARAMREF) ||
    !viewpoint_possible_caps(r_type, caps, ephs, &count, opt))
    return false;

  for(int i = 0; i < count; i++)
  {
    token_id cap = caps[i];
    token_id eph = ephs[i];
    viewpoint_isolated_to_ref(&cap, &eph);

    if(is_cap_sub_cap(cap, eph, type_cap(t_type), type_eph(t_type)))
      continue;

    ast_error_frame(frame, pos,
      "%s is not a subtype of %s: when the type argument is %s, %s%s is not a "
      "subcap of %s%s",
      ast_print_type(r_type, opt->strtab), ast_print_type(t_type, opt->strtab),
      cap_print(caps[i]), cap_print(cap), cap_print(eph),
      cap_print(type_cap(t_type)), cap_print(type_eph(t_type)));
    return true;
  }

  return false;
}

// What the members of a receiver's type say about a call.
typedef enum member_call_t
{
  MEMBER_CALL_NO_METHOD, // the type doesn't have the method
  MEMBER_CALL_ACCEPTED,
  MEMBER_CALL_REJECTED
} member_call_t;

// A member of a receiver's type whose method doesn't accept the receiver.
typedef struct rejected_member_t
{
  ast_t* type; // freed by rejected_member_free, or NULL
  ast_t* method; // the definition of its method
} rejected_member_t;

static member_call_t members_accept_receiver(pass_opt_t* opt, ast_t* ast,
  ast_t* lhs, ast_t* r_type, ast_t* receiver, ast_t* view, ast_t* within,
  ast_t* param, ast_t* positional, rejected_member_t* rejected);

void undecided_result_frame(errorframe_t* frame, ast_t* pos, ast_t* r_type,
  ast_t* result, pass_opt_t* opt)
{
  ast_error_frame(frame, pos,
    "ponyc can't tell whether a receiver of type %s can return %s",
    ast_print_type(r_type, opt->strtab), ast_print_type(result, opt->strtab));
}

void undecided_sendable_result_frame(errorframe_t* frame, ast_t* pos,
  ast_t* result, pass_opt_t* opt)
{
  ast_error_frame(frame, pos, "ponyc can't tell whether %s is sendable. The "
    "receiver isn't sendable and is from outside this recover expression, so "
    "it can only return something sendable",
    ast_print_type(result, opt->strtab));
}

// Adds that ponyc can't tell whether a value of type `type` is safe to store in
// a receiver of type `r_type`.
static void undecided_store_frame(errorframe_t* frame, ast_t* pos, ast_t* type,
  ast_t* r_type, pass_opt_t* opt)
{
  ast_error_frame(frame, pos, "ponyc can't tell whether a value of type %s is "
    "safe to store in a receiver of type %s", ast_print_type(type, opt->strtab),
    ast_print_type(r_type, opt->strtab));
}

static void undecided_cause_frame(errorframe_t* frame, undecided_cause_t* cause,
  pass_opt_t* opt)
{
  switch(cause->rule)
  {
    case UNDECIDED_NONE:
      return;

    case UNDECIDED_STORE:
      undecided_store_frame(frame, cause->pos, cause->type, cause->r_type, opt);
      return;

    case UNDECIDED_RETURN:
      undecided_result_frame(frame, cause->pos, cause->r_type, cause->type,
        opt);
      return;

    case UNDECIDED_SENDABLE_ARG:
      ast_error_frame(frame, cause->pos, "ponyc can't tell whether this "
        "argument, of type %s, is sendable. The receiver isn't sendable and is "
        "from outside this recover expression, so it can only take something "
        "sendable", ast_print_type(cause->type, opt->strtab));
      return;

    case UNDECIDED_SENDABLE_RESULT:
      undecided_sendable_result_frame(frame, cause->pos, cause->type, opt);
      return;

    case UNDECIDED_SENDABLE_RECEIVER:
      ast_error_frame(frame, cause->pos, "ponyc can't tell whether this "
        "receiver, of type %s, is sendable. It's from outside this recover "
        "expression. If it isn't sendable, the arguments and the result all "
        "have to be", ast_print_type(cause->type, opt->strtab));
      return;
  }
}

// Reports that ponyc can't tell whether the receiver of `user`, a call or an
// `addressof` of the method `lhs`, can call the method. `member` has the method
// if it's about one member of the receiver's type, or is NULL. Takes `notes`,
// more frames for the error, or NULL.
static void report_undecided_receiver(pass_opt_t* opt, ast_t* user, ast_t* lhs,
  undecided_cause_t* cause, undecided_member_t* member, errorframe_t* notes)
{
  ast_t* ref = method_ref_unqualified(lhs);
  const char* name = ast_name(ast_childidx(ref, 1));
  ast_t* type = ast_type(ast_child(ref));
  errorframe_t frame = NULL;
  ast_error_frame(&frame, user,
    "ponyc can't tell whether this receiver can call '%s'", name);
  undecided_cause_frame(&frame, cause, opt);

  if(member != NULL)
    ast_error_frame(&frame, ast_childidx(member->fun, 1),
      "the method is here");

  // A receiver that can be another member of a union doesn't fit a variable of
  // that type.
  if((member != NULL) && member->has_other && has_members(type, false))
  {
    // Inside the recover expression, the variable would have to be sendable.
    bool outside = is_outer_reference(opt, ast_child(ref)) &&
      !sendable(type, opt);
    ast_error_frame(&frame, user, outside ?
      OTHER_MEMBER_HINT ". Do that before the recover expression" :
      OTHER_MEMBER_HINT, name, ast_print_type(type, opt->strtab));
  }

  if(notes != NULL)
    errorframe_append(&frame, notes);

  errorframe_report(&frame, opt->check.errors);
}

// The type that the receiver of `lhs` has if it's consumed, or NULL if it can't
// be. `ast` is the call or the `addressof`. The caller frees it.
static ast_t* consumed_receiver_type(pass_opt_t* opt, ast_t* ast, ast_t* lhs);

bool check_members_decided(pass_opt_t* opt, ast_t* user, ast_t* lhs,
  ast_t* typeargs, bool all_args)
{
  ast_t* ref = method_ref_unqualified(lhs);
  AST_GET_CHILDREN(ref, receiver, id);

  if(ast_id(id) != TK_ID)
    return true;

  ast_t* type = ast_type(receiver);

  if((type == NULL) || is_typecheck_error(type) ||
    (ast_id(type) == TK_NOMINAL) || !args_can_drop_members(opt, type))
    return true;

  ast_t* called = called_receiver_type(opt, lhs, type);

  if(called == NULL)
    return true;

  ast_t* call = (ast_id(user) == TK_CALL) ? user : NULL;
  undecided_member_t member;
  bool undecided = lookup_undecided_member(opt, call, ref, called,
    ast_name(id), typeargs, method_ref_typeargs(lhs), all_args, &member);

  if(undecided)
  {
    errorframe_t hint = NULL;
    ast_t* consumed = consumed_receiver_type(opt, user, lhs);
    ast_t* consumed_called = (consumed != NULL) ?
      called_receiver_type(opt, lhs, consumed) : NULL;
    undecided_member_t other;

    // If ponyc can tell about the consumed receiver, that one can call the
    // method.
    if(consumed_called != NULL)
    {
      if(lookup_undecided_member(opt, call, ref, consumed_called, ast_name(id),
        typeargs, method_ref_typeargs(lhs), all_args, &other))
        undecided_member_free(&other);
      else
        ast_error_frame(&hint, receiver, EPHEMERAL_CAP_HINT);
    }

    if(consumed_called != consumed)
      ast_free_unattached(consumed_called);

    ast_free_unattached(consumed);
    report_undecided_receiver(opt, user, lhs, &member.cause, &member, &hint);
    undecided_member_free(&member);
  }

  if(called != type)
    ast_free_unattached(called);

  return !undecided;
}

// Whether a receiver of type `r_type` can call the method that `lhs` refers to.
// For an addressof, check_method_ref_receiver only checks the whole type, so a
// hint for it can't depend on what each member accepts.
// TODO(#9558): check each member for an addressof too.
static bool receiver_accepted(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* r_type, token_id cap, ast_t* positional)
{
  return receiver_type_may_call(opt, ast, lhs, r_type, cap,
    receiver_can_recover(opt, lhs, r_type, positional, NULL) ==
      GUARD_REL_YES) ||
    ((ast_id(ast) != TK_ADDRESS) &&
    members_accept_receiver(opt, ast, lhs, r_type, r_type, NULL, r_type,
      NULL, positional, NULL) == MEMBER_CALL_ACCEPTED);
}

bool pattern_receiver_accepted(pass_opt_t* opt, ast_t* pattern, ast_t* type,
  token_id cap)
{
  return receiver_type_may_call(opt, pattern, pattern, type, cap, false) ||
    (members_accept_receiver(opt, pattern, NULL, type, type, NULL, type, NULL,
      NULL, NULL) == MEMBER_CALL_ACCEPTED);
}

static void rejected_member_free(rejected_member_t* rejected)
{
  ast_free_unattached(rejected->type);
  rejected->type = NULL;
}

// Moves `by` to `rejected`. Frees `by` instead if `rejected` is NULL or already
// has a member.
static void rejected_member_keep(rejected_member_t* rejected,
  rejected_member_t* by)
{
  if((rejected != NULL) && (rejected->type == NULL))
  {
    *rejected = *by;
    by->type = NULL;
  }

  rejected_member_free(by);
}

// The upper bound of `type`, the type of a receiver, if it's an arrow. NULL if
// it isn't an arrow, or if its left side can be tag, because that has no upper
// bound. `recovered` is whether the call recovers the receiver. That can change
// the bound: an iso and a val join to tag, but a ref and a val join to box. The
// caller frees the result.
static ast_t* viewed_receiver(ast_t* type, bool recovered, pass_opt_t* opt)
{
  if(ast_id(type) != TK_ARROW)
    return NULL;

  return recovered ? viewpoint_receiver_upper(type, opt) :
    viewpoint_full_upper(type, opt);
}

// The receiver that a method with the capability `cap` needs, for an error. Any
// receiver can call a tag method.
static const char* needed_receiver(ast_t* cap)
{
  switch(ast_id(cap))
  {
    case TK_ISO: return "an iso^";
    case TK_TRN: return "a trn^";
    case TK_REF: return "a ref";
    case TK_VAL: return "a val";
    case TK_BOX: return "a box";
    default: {}
  }

  pony_assert(0);
  return NULL;
}

// The call or the pattern that a receiver is for. `lhs` is as in
// members_accept_receiver, and the others are as in receiver_accepted.
typedef struct receiver_use_t
{
  ast_t* ast;
  ast_t* lhs;
  token_id cap;
  ast_t* positional;
} receiver_use_t;

static bool fits_receiver_use(ast_t* type, void* ctx, pass_opt_t* opt)
{
  receiver_use_t* use = (receiver_use_t*)ctx;

  return (use->lhs != NULL) ?
    receiver_accepted(opt, use->ast, use->lhs, type, use->cap,
      use->positional) :
    pattern_receiver_accepted(opt, use->ast, type, use->cap);
}

// If `type` has several members, and one of them is the reason that the
// receiver is rejected, adds the frames that explain it and returns true. `lhs`
// is as in members_accept_receiver. `whole_cap` is the capability that the whole
// receiver is checked with.
static bool rejected_member_frames(pass_opt_t* opt, errorframe_t* frame,
  ast_t* ast, ast_t* lhs, ast_t* type, token_id whole_cap,
  ast_t* positional)
{
  if(!has_members(type, true))
    return false;

  rejected_member_t rejected = {NULL, NULL};
  members_accept_receiver(opt, ast, lhs, type, type, NULL, type, NULL,
    positional, &rejected);
  ast_t* member = rejected.type;

  if(member == NULL)
    return false;

  ast_t* cap = ast_child(rejected.method);
  bool can_recover = (lhs != NULL) && (receiver_can_recover(opt, lhs, member,
    positional, NULL) == GUARD_REL_YES);
  ast_t* a_type;
  ast_t* t_type;
  receiver_check_types(opt, ast, (lhs != NULL) ? lhs : ast, member, ast_id(cap),
    can_recover, &a_type, &t_type);

  ast_t* upper = viewed_receiver(member, a_type != member, opt);

  if(upper != NULL)
    ast_error_frame(frame, cap, "this method needs %s receiver, but the "
      "receiver can be %s (which becomes '%s' in this context)",
      needed_receiver(cap), ast_print_type(member, opt->strtab),
      ast_print_type(upper, opt->strtab));
  else
    ast_error_frame(frame, cap, "this method needs %s receiver, but the "
      "receiver can be %s", needed_receiver(cap),
      ast_print_type(member, opt->strtab));

  // The note about `!` can say how to change the receiver. What works for the
  // member alone doesn't have to work for the whole receiver, so that advice is
  // only about the whole one. An error has one such note, so is_subtype doesn't
  // add another.
  errorframe_t info = NULL;
  ast_t* whole = (ast_id(type) == TK_TYPEALIASREF) ? typealias_unfold(type) :
    type;

  if(whole != NULL)
  {
    receiver_use_t use = {ast, lhs, whole_cap, positional};
    viewpoint_alias_note_if(&info, whole, fits_receiver_use, &use, opt);
  }

  if(whole != type)
    ast_free_unattached(whole);

  ast_free_unattached(viewpoint_alias_value_note(&info, member, opt));
  bool ok = is_subtype(a_type, t_type, &info, opt);
  pony_assert(!ok);
  (void)ok;
  errorframe_append(frame, &info);

  if(a_type != member)
    ast_free_unattached(a_type);

  ast_free_unattached(upper);
  ast_free_unattached(t_type);
  rejected_member_free(&rejected);
  return true;
}

void pattern_receiver_frames(pass_opt_t* opt, errorframe_t* frame,
  ast_t* pattern, ast_t* type, token_id cap)
{
  if(rejected_member_frames(opt, frame, pattern, NULL, type, cap, NULL))
    return;

  ast_t* a_type;
  ast_t* t_type;
  receiver_check_types(opt, pattern, pattern, type, cap, false, &a_type,
    &t_type);
  is_subtype(a_type, t_type, frame, opt);
  ast_free_unattached(t_type);
}

// Marks the call in a partial application's lambda if the partial application
// can consume its receiver.
#define CONSUMABLE_RECEIVER_ANNOTATION "ponyint_consumable_receiver"

static ast_t* consumed_receiver_type(pass_opt_t* opt, ast_t* ast, ast_t* lhs)
{
  ast_t* receiver = method_receiver(lhs);

  // The lambda's field would hold the object itself instead of an alias.
  if(ast_has_annotation(ast, CONSUMABLE_RECEIVER_ANNOTATION, opt->strtab))
    return consume_type(ast_type(receiver), TK_ALIASED, false, NULL, opt);

  // The user can't consume the iterator of a `for`.
  if((ast_id(receiver) == TK_LETREF) &&
    is_name_internal_test(ast_name(ast_child(receiver))))
    return NULL;

  // Inside a recover expression, a receiver from outside that isn't sendable is
  // a tag, even if it's consumed.
  if(is_outer_reference(opt, receiver) && !sendable(ast_type(receiver), opt))
    return NULL;

  // The receiver of `addressof` can't be ephemeral.
  return (ast_id(ast) != TK_ADDRESS) ?
    consumed_value_type(opt, receiver, NULL) : NULL;
}

// Adds EPHEMERAL_CAP_HINT to `errorf` if the receiver of `lhs` would be
// accepted if it were consumed.
static void suggest_consume_receiver(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* cap, ast_t* positional, errorframe_t* errorf)
{
  ast_t* receiver = method_receiver(lhs);
  ast_t* consumed = consumed_receiver_type(opt, ast, lhs);

  if(consumed == NULL)
    return;

  ast_t* called = captured_receiver_type(opt, lhs, consumed);
  ast_t* r_type = (called != NULL) ?
    method_ref_effective_receiver_type(lhs, called, opt) : NULL;

  if((r_type != NULL) &&
    receiver_accepted(opt, ast, lhs, r_type, ast_id(cap), positional))
    ast_error_frame(errorf, receiver, EPHEMERAL_CAP_HINT);

  if(r_type != called)
    ast_free_unattached(r_type);

  if(called != consumed)
    ast_free_unattached(called);

  ast_free_unattached(consumed);
}

// Checks that `r_type` (borrowed by this function) can call a method with
// capability `cap` on `lhs`. `ast` is where errors point. `positional` holds
// the arguments, or is NULL when there is no call. When `unaliased_r_type` is
// non-NULL, `r_type` is the aliased receiver type of an infix binary operator.
static bool check_receiver_subtype(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* r_type, ast_t* cap, ast_t* positional, ast_t* unaliased_r_type)
{
  if(is_typecheck_error(r_type))
    return false;

  ast_t* t_type;
  ast_t* a_type;
  undecided_cause_t cause = {UNDECIDED_NONE, NULL, NULL, NULL};
  guard_rel_t recovers = receiver_can_recover(opt, lhs, r_type, positional,
    &cause);
  bool can_recover = recovers == GUARD_REL_YES;

  receiver_check_types(opt, ast, lhs, r_type, ast_id(cap), can_recover,
    &a_type, &t_type);

  errorframe_t info = NULL;
  bool ok = is_subtype(a_type, t_type, &info, opt);

  if(!ok && (recovers == GUARD_REL_INDETERMINATE) &&
    receiver_type_may_call(opt, ast, lhs, r_type, ast_id(cap), true))
  {
    errorframe_t hint = NULL;
    suggest_consume_receiver(opt, ast, lhs, cap, positional, &hint);
    report_undecided_receiver(opt, ast, lhs, &cause, NULL, &hint);
    errorframe_discard(&info);
  } else if(!ok) {
    errorframe_t frame = NULL;

    ast_error_frame(&frame, ast,
      "receiver type is not a subtype of target type");

    // Show the receiver's own type. Auto-recovery can replace this->A iso with
    // A tag, which doesn't say where the tag comes from.
    ast_t* arrow = (ast_id(r_type) == TK_TYPEALIASREF) ?
      typealias_unfold(r_type) : r_type;

    ast_t* upper = (arrow != NULL) ?
      viewed_receiver(arrow, a_type != r_type, opt) : NULL;

    if(upper != NULL)
    {
      ast_error_frame(&frame, ast_child(lhs),
        "receiver type: %s (which becomes '%s' in this context)",
        ast_print_type(r_type, opt->strtab),
        ast_print_type(upper, opt->strtab));
      ast_free_unattached(upper);
    } else {
      ast_error_frame(&frame, ast_child(lhs),
        "receiver type: %s", ast_print_type(r_type, opt->strtab));
    }

    bool has_reason = (ast_id(ast) != TK_ADDRESS) &&
      rejected_member_frames(opt, &frame, ast, lhs, r_type, ast_id(cap),
        positional);

    if(has_reason)
      errorframe_discard(&info);
    else
      ast_error_frame(&frame, cap,
        "target type: %s", ast_print_type(t_type, opt->strtab));

    suggest_consume_receiver(opt, ast, lhs, cap, positional, &info);
    add_maybe_consumed_notes(opt, &frame, &info, method_receiver(lhs));

    if(!has_reason && (a_type != r_type) && (arrow != NULL) &&
      recovered_receiver_frame(&frame, ast_child(lhs), arrow, t_type, opt))
      errorframe_discard(&info);
    else
      errorframe_append(&frame, &info);

    if(arrow != r_type)
      ast_free_unattached(arrow);

    if(ast_checkflag(ast_type(method_receiver(lhs)), AST_FLAG_INCOMPLETE))
      ast_error_frame(&frame, method_receiver(lhs),
        "this might be possible if all fields were already defined");

    final_tag_note(opt, &frame, method_receiver(lhs));

    // Auto-recovery replaced the arrow with its target, so the subtype check
    // above added no note about the arrow.
    if(!has_reason && (a_type != r_type) && (ast_id(a_type) != TK_ARROW))
      viewpoint_alias_note(&frame, r_type, t_type, opt);

    if(unaliased_r_type != NULL)
    {
      if(receiver_accepted(opt, ast, lhs, unaliased_r_type, ast_id(cap),
        positional))
      {
        ast_error_frame(&frame, ast,
          "an infix operator aliases its receiver before evaluating the "
          "right operand");
      }
    }

    if(!receiver_change_note(opt, &frame, ast, lhs, r_type, ast_id(cap),
      positional))
      captured_receiver_note(opt, &frame, ast, lhs, r_type, ast_id(cap),
        positional);

    errorframe_report(&frame, opt->check.errors);
  }

  if(a_type != r_type)
    ast_free_unattached(a_type);

  ast_free_unattached(t_type);
  undecided_cause_free(&cause);
  return ok;
}

// Whether an object of type `type`, a member of the receiver's type, can run
// its method `fun`. If it has to recover, the arguments have to be safe to move
// into it, and its own result or the result of the whole call has to be safe to
// move out of it. The result of the whole call is enough because the caller
// gets nothing else. If only its own result is safe, this doesn't check the
// arguments of a partial application inside an iftype. The call in its lambda
// checks them. `positional` is as in receiver_can_recover, and `lhs` is as in
// members_accept_receiver. A match doesn't recover the receiver.
static bool member_may_call(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* type, ast_t* fun, ast_t* positional)
{
  if(lhs == NULL)
    return receiver_type_may_call(opt, ast, ast, type, ast_id(ast_child(fun)),
      false);

  if(receiver_type_may_call(opt, ast, lhs, type, ast_id(ast_child(fun)),
    receiver_can_recover(opt, lhs, type, positional, NULL) == GUARD_REL_YES))
    return true;

  // Code can call the function with any values, like the one of an addressof.
  if(positional == NULL)
    return addressof_may_use_method(opt, lhs, type, fun,
      method_ref_typeargs(lhs), NULL) == GUARD_REL_YES;

  pony_assert(ast_id(ast) == TK_CALL);
  return call_may_use_method(opt, ast, type, fun, method_ref_typeargs(lhs),
    true, NULL) == GUARD_REL_YES;
}

// A union with `type` at each capability of its capability set. The caller
// frees it with ast_free_unattached.
static ast_t* each_capability(ast_t* type)
{
  cap_member_t caps[CAP_MEMBERS_MAX];
  int count = cap_members(type_cap(type), type_eph(type), caps);
  ast_t* result = ast_from(type, TK_UNIONTYPE);

  for(int i = 0; i < count; i++)
  {
    ast_t* one = ast_dup(type);
    type_replace_cap_eph(one, caps[i].cap, caps[i].eph);
    ast_append(result, one);
  }

  return result;
}

// Whether member_may_call holds for `type` with every one of its capabilities
// that a type argument for `param` can have. False if it can't have any of
// them. If `rejected` isn't NULL, it gets a copy of `type` with the first
// capability for which member_may_call doesn't hold, which the caller frees. It
// stays as it is if there is no such capability.
static bool capabilities_may_call(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* type, ast_t* param, ast_t* fun, ast_t* positional, ast_t** rejected)
{
  ast_t* members = each_capability(type);
  bool any = false;
  bool ok = true;

  for(ast_t* one = ast_child(members); ok && (one != NULL);
    one = ast_sibling(one))
  {
    if(typeparam_can_be(param, one, opt))
    {
      any = true;
      ok = member_may_call(opt, ast, lhs, one, fun, positional);

      if(!ok && (rejected != NULL))
        *rejected = ast_dup(one);
    }
  }

  ast_free_unattached(members);
  return any && ok;
}

// Whether the method of `type` accepts a receiver of that type. `type` is as
// `member` in lookup_call_member. `receiver` is the type of the whole receiver,
// which decides what `this` is in the method. `param`, `lhs` and `rejected` are
// as in members_accept_receiver.
static member_call_t type_accepts_receiver(pass_opt_t* opt, ast_t* ast,
  ast_t* lhs, ast_t* type, ast_t* receiver, ast_t* param, ast_t* positional,
  rejected_member_t* rejected)
{
  deferred_reification_t* def;

  if(lhs != NULL)
  {
    ast_t* method = method_ref_unqualified(lhs);
    def = lookup_call_member(opt, method, receiver, type,
      ast_name(ast_childidx(method, 1)), method_ref_typeargs(lhs));
  } else {
    def = lookup_call_member(opt, ast, receiver, type,
      stringtab(opt->strtab, "eq"), NULL);
  }

  if(def == NULL)
    return MEMBER_CALL_NO_METHOD;

  bool ok = !method_checks_receiver(def->ast);
  ast_t* one = NULL;

  if(!ok)
  {
    ast_t* fun = deferred_reify_method_def(def, def->ast, opt);

    ok = member_may_call(opt, ast, lhs, type, fun, positional) ||
      ((param != NULL) && (ast_id(type) == TK_NOMINAL) &&
      cap_series_empty(type) && is_cap_set(type_cap(type)) &&
      capabilities_may_call(opt, ast, lhs, type, param, fun, positional,
        (rejected != NULL) ? &one : NULL));
    ast_free_unattached(fun);
  }

  if(!ok && (rejected != NULL))
    *rejected = (rejected_member_t){
      (one != NULL) ? one : ast_dup(type), def->ast};

  deferred_reify_free(def);
  return ok ? MEMBER_CALL_ACCEPTED : MEMBER_CALL_REJECTED;
}

// As members_accept_receiver, for a nominal type with a capability set. Each
// capability gets its own view. One that rejects the call doesn't matter if no
// type argument for `param` can have it. If that leaves none, the result is
// MEMBER_CALL_REJECTED.
static member_call_t capabilities_accept_receiver(pass_opt_t* opt, ast_t* ast,
  ast_t* lhs, ast_t* type, ast_t* receiver, ast_t* view, ast_t* param,
  ast_t* positional, rejected_member_t* rejected)
{
  ast_t* members = each_capability(type);
  member_call_t result = MEMBER_CALL_REJECTED;

  for(ast_t* one = ast_child(members); one != NULL; one = ast_sibling(one))
  {
    rejected_member_t by = {NULL, NULL};
    member_call_t r = members_accept_receiver(opt, ast, lhs, one, receiver,
      view, one, param, positional, (rejected != NULL) ? &by : NULL);

    if((r == MEMBER_CALL_REJECTED) && (param != NULL) &&
      !typeparam_can_be(param, one, opt))
    {
      rejected_member_free(&by);
      continue;
    }

    rejected_member_keep(rejected, &by);

    result = r;

    if(r != MEMBER_CALL_ACCEPTED)
      break;
  }

  ast_free_unattached(members);
  return result;
}

// Whether the method of each member of `r_type` accepts a receiver of that
// member's type. A type parameter has the members of its constraint. Its own
// type isn't enough for this check, because the lower bound of an `A iso^` that
// a method needs can be an `iso!`, which a `tag` fits.
// `receiver` is as in type_accepts_receiver.
// `within` is the type that `r_type` is a part of. It can rule out a member of
// a union, like the U8 in ((U8 | C ref) & (C ref | D val)). Every other member
// of a union needs the method. A member of an intersection doesn't, because the
// call only has the types of the members that have it.
// `param` is the definition of the outermost type parameter around `r_type`
// that has no `!` or `^`, or NULL. `r_type` has the capability of the type
// argument for `param`, so a capability that no type argument can have doesn't
// matter.
// `view` is NULL, or an arrow with a type parameter at its right end, which
// `receiver` is or has as a member. `r_type` and `within` are then types
// without the viewpoint. Each member, and each capability of a set like #send
// without `!` or `^`, gets its own view: in a trn^->A with A: (C1 iso | C2
// ref), a C1 iso can stay an iso^ where a C2 ref becomes a val. With the view
// applied, `within` is the view of that member, and `param` is NULL because the
// view can change the capability.
// `lhs` is the method reference of a call. It is NULL if `ast` is the value
// pattern of a match, which calls `eq` on the pattern. `positional` isn't used
// then.
// `rejected` is NULL or empty. If the result is MEMBER_CALL_REJECTED,
// `rejected` gets the first member that explains it, if there is one. The
// caller frees it with rejected_member_free.
static member_call_t members_accept_receiver(pass_opt_t* opt, ast_t* ast,
  ast_t* lhs, ast_t* r_type, ast_t* receiver, ast_t* view, ast_t* within,
  ast_t* param, ast_t* positional, rejected_member_t* rejected)
{
  ast_t* members;

  switch(ast_id(r_type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      bool is_union = ast_id(r_type) == TK_UNIONTYPE;
      member_call_t result = MEMBER_CALL_NO_METHOD;
      rejected_member_t first = {NULL, NULL};
      bool unexplained = false;

      for(ast_t* child = ast_child(r_type); child != NULL;
        child = ast_sibling(child))
      {
        rejected_member_t by = {NULL, NULL};
        member_call_t r = members_accept_receiver(opt, ast, lhs, child,
          receiver, view, within, param, positional,
          (rejected != NULL) ? &by : NULL);

        if(is_union && (r != MEMBER_CALL_ACCEPTED) &&
          (could_overlap(child, within, opt) == OVERLAP_NO))
        {
          rejected_member_free(&by);
          continue;
        }

        // This doesn't leave out a member without the method. The union has no
        // method then, and leaves the call to the rest of an intersection. With
        // the member left out, one of the other members could reject the call.
        if(is_union && (r == MEMBER_CALL_REJECTED) && (param != NULL) &&
          !typeparam_can_be(param, child, opt))
        {
          rejected_member_free(&by);
          continue;
        }

        // A rejected child can record no member, for example if one of its own
        // members accepts the call. Then no other member explains the error.
        unexplained = unexplained || (r == MEMBER_CALL_ACCEPTED) ||
          ((r == MEMBER_CALL_REJECTED) && (by.type == NULL));
        rejected_member_keep(&first, &by);

        if(r == MEMBER_CALL_NO_METHOD)
        {
          // The union doesn't have the method either.
          if(is_union)
          {
            rejected_member_free(&first);
            return r;
          }
        } else if(result != MEMBER_CALL_REJECTED) {
          result = r;
        }
      }

      // If a member of an intersection accepts the call, no single member
      // explains the error.
      if(!is_union && unexplained)
        rejected_member_free(&first);

      rejected_member_keep(rejected, &first);
      return result;
    }

    case TK_TYPEALIASREF:
      members = typealias_unfold(r_type);
      break;

    case TK_TYPEPARAMREF:
      members = typeparam_upper(r_type, opt);

      if((param == NULL) && cap_series_empty(r_type) &&
        (type_eph(r_type) == TK_NONE))
        param = (ast_t*)ast_data(r_type);
      break;

    default:
      if(view != NULL)
      {
        if((ast_id(r_type) == TK_NOMINAL) && cap_series_empty(r_type) &&
          is_cap_set(type_cap(r_type)))
          return capabilities_accept_receiver(opt, ast, lhs, r_type, receiver,
            view, param, positional, rejected);

        members = viewpoint_view_as(view, r_type, opt);
        within = members;
        view = NULL;
        param = NULL;
        break;
      }

      ast_t* end = viewpoint_right_end(r_type);

      // An arrow can be an iso^ or a val, depending on a type argument. Its
      // upper bound joins them, and an alias of that is only a tag.
      if((ast_id(r_type) != TK_ARROW) || (ast_id(end) == TK_NOMINAL))
        return type_accepts_receiver(opt, ast, lhs, r_type, receiver, param,
          positional, rejected);

      if(ast_id(end) == TK_TYPEPARAMREF)
        return members_accept_receiver(opt, ast, lhs, end, receiver, r_type,
          end, NULL, positional, rejected);

      members = viewpoint_full_upper(r_type, opt);
      break;
  }

  member_call_t result = (members == NULL) ? MEMBER_CALL_REJECTED :
    members_accept_receiver(opt, ast, lhs, members, receiver, view, within,
      param, positional, rejected);
  ast_free_unattached(members);
  return result;
}

// Stores what `this` is in the method that `ref` calls on `type`, as the type
// of the method's name. Code generation must run the version of the method for
// this capability. It can't work it out again, because a copy of the call in a
// provided method can have another receiver type than the one checked here. A
// call of a function that isn't bare needs this once its receiver has a type.
static void set_this_type(pass_opt_t* opt, ast_t* ref, ast_t* type)
{
  ast_settype(ast_childidx(method_ref_unqualified(ref), 1),
    lookup_receiver_this(type, ref, opt));
}

static bool check_receiver_cap(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, lhs, positional, namedargs, question);

  ast_t* type = ast_type(lhs);

  if(is_typecheck_error(type))
    return false;

  AST_GET_CHILDREN(type, cap, typeparams, params, result);

  ast_t* r_type = method_receiver_type(lhs);

  if(is_typecheck_error(r_type))
    return false;

  ast_t* effective_r = method_ref_effective_receiver_type(lhs, r_type, opt);

  if(effective_r == NULL)
    return false;

  set_this_type(opt, lhs, effective_r);
  ast_t* unaliased_r = (effective_r != r_type) ? r_type : NULL;
  bool ok = receiver_accepted(opt, ast, lhs, effective_r, ast_id(cap),
    positional) ||
    check_receiver_subtype(opt, ast, lhs, effective_r, cap, positional,
      unaliased_r);

  if(effective_r != r_type)
    ast_free_unattached(effective_r);

  return ok;
}

bool check_method_ref_receiver(pass_opt_t* opt, ast_t* ast, ast_t* ref)
{
  ast_t* type = ast_type(ref);

  if(is_typecheck_error(type))
    return false;

  pony_assert(ast_id(type) == TK_FUNTYPE);
  AST_GET_CHILDREN(type, cap, typeparams, params, result);

  ast_t* r_type = method_receiver_type(ref);

  if(is_typecheck_error(r_type))
    return false;

  set_this_type(opt, ref, r_type);
  return check_receiver_subtype(opt, ast, ref, r_type, cap, NULL, NULL);
}

static bool check_nonsendable_recover(pass_opt_t* opt, ast_t* ast)
{
  undecided_cause_t cause = {UNDECIDED_NONE, NULL, NULL, NULL};
  guard_rel_t allowed = nonsendable_recover_allows(opt, ast, &cause);

  if(allowed == GUARD_REL_YES)
    return true;

  if(allowed == GUARD_REL_INDETERMINATE)
  {
    report_undecided_receiver(opt, ast, ast_child(ast), &cause, NULL, NULL);
    undecided_cause_free(&cause);
    return false;
  }

  ast_error(opt->check.errors, ast, "can't call method on non-sendable "
    "object inside of a recover expression");
  ast_error_continue(opt->check.errors, ast, "this would be possible if "
    "the arguments and return value were all sendable");
  return false;
}

bool check_bare_receiver(pass_opt_t* opt, ast_t* ast, ast_t* receiver,
  ast_t* type, const char* msg)
{
  if(is_concrete(type))
    return true;

  ast_error(opt->check.errors, ast, "%s", msg);

  if(!explain_not_concrete(type, opt))
    ast_error_continue(opt->check.errors, receiver,
      "%s isn't a class, actor, primitive or struct",
      ast_print_type(type, opt->strtab));

  return false;
}

void drop_default_args(ast_t* method_ref)
{
  ast_t* unqualified = method_ref_unqualified(method_ref);

  if(unqualified != method_ref)
    drop_default_args(unqualified);

  ast_t* type = ast_type(method_ref);
  pony_assert(ast_id(type) == TK_FUNTYPE);

  for(ast_t* p = ast_child(ast_childidx(type, 2)); p != NULL;
    p = ast_sibling(p))
  {
    ast_t* def_arg = ast_childidx(p, 2);

    if(ast_id(def_arg) != TK_NONE)
      ast_replace(&def_arg, ast_from(def_arg, TK_NONE));
  }
}

// Whether a receiver of this type can need to recover for a call.
static bool receiver_may_recover(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      switch(type_cap(type))
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
          return false;

        default:
          return true;
      }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(receiver_may_recover(child))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool result = (unfolded != NULL) && receiver_may_recover(unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return true;
  }
}

bool args_can_drop_members(pass_opt_t* opt, ast_t* type)
{
  return (opt->check.frame->recover != NULL) || receiver_may_recover(type);
}

// The method that `lhs`, a reference to a method, is for in `call`, without the
// type arguments of `lhs`. NULL if there is none. The caller frees it.
static deferred_reification_t* open_method_of_ref(pass_opt_t* opt, ast_t* call,
  ast_t* lhs)
{
  ast_t* ref = method_ref_unqualified(lhs);
  AST_GET_CHILDREN(ref, receiver, id);
  ast_t* r_type = ast_type(receiver);
  ast_t* typeargs = method_ref_typeargs(lhs);
  ast_t* effective = called_receiver_type(opt, lhs, r_type);
  deferred_reification_t* method = (effective == NULL) ? NULL :
    lookup_called(opt, call, ref, effective, ast_name(id), typeargs, false,
      true);

  if(effective != r_type)
    ast_free_unattached(effective);

  return method;
}

// Adds `typeargs`, which can be NULL, to `method`. Returns false if `method`
// has type parameters that this gives no type arguments for.
static bool add_method_typeargs(pass_opt_t* opt, deferred_reification_t* method,
  ast_t* typeargs)
{
  ast_t* typeparams = ast_childidx(method->ast, 2);

  if(ast_id(typeparams) == TK_NONE)
    return true;

  if((typeargs == NULL) ||
    (ast_childcount(typeparams) != ast_childcount(typeargs)))
    return false;

  // The types of the members can combine for these type arguments, and not for
  // others.
  deferred_reify_add_method_typeparams(method, typeparams, typeargs, opt);
  return true;
}

// Whether `typeargs` meet the constraints of `method`, which doesn't have them
// yet. Reports an error if they don't. Each member of a union has to accept
// them. The lookup only leaves members of an intersection that do, or if there
// are none, all that the receiver can call.
static bool method_takes_typeargs(pass_opt_t* opt, ast_t* call,
  deferred_reification_t* method, ast_t* typeargs)
{
  ast_t* own = deferred_reify_own_def(method, NULL, opt);
  ast_t* typeparams = ast_childidx(own, 2);
  bool ok = (ast_childcount(typeparams) != ast_childcount(typeargs)) ||
    check_constraints(call, typeparams, typeargs, true, opt);
  ast_free_unattached(own);

  for(deferred_other_t* o = method->others; ok && (o != NULL); o = o->next)
  {
    if(o->members_of == TK_UNIONTYPE)
      ok = method_takes_typeargs(opt, call, o->method, typeargs);
  }

  return ok;
}

// Whether the type arguments that `call` writes for `ref`, its method, are fine
// for each member that counts, now that the arguments have types. `typeargs`
// has them, and then the defaults. Reports an error if they aren't.
static bool check_postponed_typeargs(pass_opt_t* opt, ast_t* call, ast_t* ref,
  ast_t* typeargs)
{
  ast_t* written = ast_from(typeargs, TK_TYPEARGS);
  size_t count = written_typeargs(typeargs);

  for(ast_t* typearg = ast_child(typeargs); count > 0;
    typearg = ast_sibling(typearg), count--)
    ast_append(written, typearg);

  ast_t* found;
  bool ok = find_members_typeargs(opt, call, ref, written, NULL, NULL, false,
    &found);
  ast_free_unattached(found);
  ast_free_unattached(written);
  ast_clearflag(typeargs, AST_FLAG_TYPEARGS_UNDECIDED);
  return ok;
}

// The signature that `method` has for its type arguments. The caller owns it.
static ast_t* signature_for_typeargs(pass_opt_t* opt,
  deferred_reification_t* method)
{
  ast_t* type = signature_of(opt, method);
  ast_t* typeparams = ast_childidx(type, 1);
  ast_replace(&typeparams, ast_from(typeparams, TK_NONE));
  return type;
}

// Give `lhs`, a reference to `method` with type arguments, the signature that
// `method` has for them.
static void set_signature(pass_opt_t* opt, ast_t* lhs,
  deferred_reification_t* method)
{
  ast_settype(lhs, signature_for_typeargs(opt, method));
}

void settle_specialization(pass_opt_t* opt, ast_t* call, ast_t* lhs)
{
  if(method_ref_typeargs(lhs) == NULL)
    return;

  deferred_reification_t* method = open_method_of_ref(opt, call, lhs);

  // A constructor's result is the receiver, not the one that it declares.
  if((method != NULL) &&
    add_method_typeargs(opt, method, method_ref_typeargs(lhs)) &&
    (ast_id(method->ast) != TK_NEW) &&
    (ast_id(ast_childidx(method->ast, 5)) != TK_NONE))
    set_signature(opt, lhs, method);

  deferred_reify_free(method);
}

bool settle_address(pass_opt_t* opt, ast_t* ref, ast_t* r_type,
  deferred_reification_t* method)
{
  if(method->others == NULL)
    return true;

  ast_t* typeargs = method_ref_typeargs(ref);

  if(!add_method_typeargs(opt, method, typeargs) ||
    !check_joined_types(opt, method_ref_unqualified(ref), r_type, method, true))
    return false;

  if(typeargs != NULL)
    set_signature(opt, ref, method);

  join_conflict_t conflict;
  ast_t* unfit = give_needed_types(opt, method, ast_childidx(ast_type(ref), 2),
    NULL, &conflict);
  pony_assert(unfit == NULL);
  (void)unfit;
  return true;
}

// Until the arguments have types, the signature of `lhs`, the method of `call`,
// has the types of members that the arguments can rule out. Until the type
// arguments are known, it has the types of members that don't accept them.
// Leaves out the members that are now known not to count. Reports an error if
// the types of the others don't combine, or if the type arguments don't meet
// the constraints of the others. For a receiver of one type, it gives
// `lhs` the signature of the specialization that the type arguments select.
static bool settle_members(pass_opt_t* opt, ast_t* call, ast_t* lhs)
{
  ast_t* ref = method_ref_unqualified(lhs);
  AST_GET_CHILDREN(ref, receiver, id);

  if(ast_id(id) != TK_ID)
    return true;

  ast_t* r_type = ast_type(receiver);
  ast_t* typeargs = method_ref_typeargs(lhs);

  if((r_type == NULL) || is_typecheck_error(r_type) ||
    ((typeargs == NULL) && ((ast_id(r_type) == TK_NOMINAL) ||
      !args_can_drop_members(opt, r_type))))
    return true;

  if(ast_id(r_type) == TK_NOMINAL)
  {
    settle_specialization(opt, call, lhs);
    return true;
  }

  if((typeargs != NULL) &&
    ast_checkflag(typeargs, AST_FLAG_TYPEARGS_UNDECIDED) &&
    !check_postponed_typeargs(opt, call, ref, typeargs))
    return false;

  deferred_reification_t* method = open_method_of_ref(opt, call, lhs);

  if(method == NULL)
    return true;

  // The type arguments can come from a member that is left out now.
  if((typeargs != NULL) && args_can_drop_members(opt, r_type) &&
    !method_takes_typeargs(opt, call, method, typeargs))
  {
    deferred_reify_free(method);
    return false;
  }

  bool known = add_method_typeargs(opt, method, typeargs);
  bool ok = !known || check_joined_types(opt, ref, r_type, method, true);

  // A constructor's result is the receiver, not the one that it declares.
  if(ok && (ast_id(method->ast) != TK_NEW) && (known || (typeargs == NULL)))
  {
    if(typeargs != NULL)
      set_signature(opt, lhs, method);
    else
      ast_settype(lhs, signature_of(opt, method));
  }

  deferred_reify_free(method);
  return ok;
}

// Whether a type that one of the methods of `method` takes for the parameter at
// `index` depends on that method's own type parameters.
static bool param_mentions_typeparams(deferred_reification_t* method,
  size_t index)
{
  ast_t* param = ast_childidx(ast_childidx(method->ast, 3), index);

  if((param != NULL) && type_mentions_typeparams(ast_childidx(param, 1),
    ast_childidx(method->ast, 2)))
    return true;

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
  {
    if(param_mentions_typeparams(o->method, index))
      return true;
  }

  return false;
}

// The methods that `call` can run, if it's known that they take different types
// for `param`. NULL if not, or if those types depend on type arguments that
// aren't inferred yet. Sets `*id` to the name of the method and `*r_type` to
// the type of the receiver. The caller frees the result.
static deferred_reification_t* methods_that_differ(pass_opt_t* opt, ast_t* call,
  ast_t* param, ast_t** id, ast_t** r_type)
{
  // Finding the methods can take long, so only do that when it matters.
  if(!ast_checkflag(param, AST_FLAG_TYPES_DIFFER))
    return NULL;

  size_t index = ast_index(param);
  ast_t* lhs = ast_child(call);
  deferred_reification_t* method;
  bool known;

  switch(ast_id(lhs))
  {
    case TK_FUNREF:
    case TK_FUNAPP:
    case TK_FUNCHAIN:
    case TK_BEREF:
    case TK_BEAPP:
    case TK_BECHAIN:
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_NEWAPP:
    {
      ast_t* ref = method_ref_unqualified(lhs);
      *id = ast_childidx(ref, 1);
      *r_type = ast_type(ast_child(ref));

      if((*r_type == NULL) || is_typecheck_error(*r_type))
        return NULL;

      method = open_method_of_ref(opt, call, lhs);

      if(method == NULL)
        return NULL;

      known = add_method_typeargs(opt, method, method_ref_typeargs(lhs));
      break;
    }

    // A call on a value runs its apply method.
    default:
      *r_type = ast_type(lhs);

      if((*r_type == NULL) || is_typecheck_error(*r_type) ||
        (ast_id(*r_type) == TK_FUNTYPE))
        return NULL;

      method = lookup_call(opt, lhs, *r_type, stringtab(opt->strtab, "apply"),
        NULL, false, false);

      if(method == NULL)
        return NULL;

      *id = ast_childidx(method->ast, 1);
      known = ast_id(ast_childidx(method->ast, 2)) == TK_NONE;
  }

  // If the type arguments aren't inferred yet, that only matters for types that
  // depend on them.
  if((known || !param_mentions_typeparams(method, index)) &&
    (method->others != NULL) &&
    (index < ast_childcount(ast_childidx(method->ast, 3))))
    return method;

  deferred_reify_free(method);
  return NULL;
}

bool call_context_param(pass_opt_t* opt, ast_t* call, ast_t* param, ast_t* arg,
  ast_t** p_type)
{
  *p_type = NULL;
  ast_t* id;
  ast_t* r_type;
  deferred_reification_t* method = methods_that_differ(opt, call, param, &id,
    &r_type);

  if(method == NULL)
    return true;

  size_t index = ast_index(param);
  join_conflict_t conflict;
  *p_type = deferred_reify_needed_param(method, index, ISECT_OF_PARAMS,
    &conflict, opt);

  // The expression that gets the type can look up names from it.
  if(*p_type != NULL)
    ast_set_scope(*p_type, call);

  // Arguments that aren't checked yet can still rule out members of an
  // intersection. So there, a conflict isn't certain.
  bool ok = (*p_type != NULL) || (deferred_reify_joins_isect(method) &&
    args_can_drop_members(opt, r_type));

  if(!ok)
    report_no_context_type(opt, id, arg, r_type, method, index, conflict);

  deferred_reify_free(method);
  return ok;
}

typedef struct arg_type_t
{
  ast_t* arg;
  ast_t* type;
  bool is_bare;
  pass_opt_t* opt;
} arg_type_t;

static bool arg_type_fits(ast_t* p_type, void* env)
{
  arg_type_t* a = (arg_type_t*)env;
  ast_t* required = consume_type(p_type, TK_NONE, false, NULL, a->opt);
  bool ok = (required != NULL) &&
    (value_type_fits(a->type, required, a->is_bare, NULL, a->opt) ||
    value_fits_by_constraints(a->opt, a->arg, a->type, required, NULL));
  ast_free_unattached(required);
  return ok;
}

// Whether the parameter at `index` of `method` takes `a->type`, the type of an
// argument or a part of it. Each member of a union can be for another method.
// So can the types that a type argument for a type parameter can have.
static bool method_takes_type(deferred_reification_t* method, size_t index,
  arg_type_t* a)
{
  if(deferred_reify_param_fits(method, index, arg_type_fits, a, a->opt))
    return true;

  ast_t* upper = (ast_id(a->type) == TK_TYPEPARAMREF) ?
    typeparam_upper(a->type, a->opt) : NULL;
  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  type_unfold_members(TK_UNIONTYPE, (upper != NULL) ? upper : a->type, &members,
    &owned);
  bool ok = (members != NULL) && (astlist_next(members) != NULL);

  for(astlist_t* m = members; ok && (m != NULL); m = astlist_next(m))
  {
    arg_type_t member = {a->arg, astlist_data(m), a->is_bare, a->opt};
    ok = method_takes_type(method, index, &member);
  }

  astlist_free(members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  ast_free_unattached(upper);
  return ok;
}

// Whether the methods that `call` can run take `arg` for `param`, although it
// doesn't fit the type in their joined signature. A partial application stores
// `arg` in a field, and passes an alias of it. If this is false, adds what each
// method takes to `frame`, if the signature doesn't say that.
static bool methods_take_arg(pass_opt_t* opt, ast_t* call, ast_t* param,
  ast_t* arg, bool is_bare, bool partial, errorframe_t* frame)
{
  ast_t* id;
  ast_t* r_type;
  deferred_reification_t* method = methods_that_differ(opt, call, param, &id,
    &r_type);

  if(method == NULL)
    return false;

  size_t index = ast_index(param);
  ast_t* type = ast_type(arg);
  ast_t* passed = partial ? alias(type, opt) : type;
  arg_type_t a = {arg, passed, is_bare, opt};
  bool ok = method_takes_type(method, index, &a);

  if(!ok && deferred_reify_joins_isect(method))
    add_joined_param_info(opt, frame, method, index);

  if(passed != type)
    ast_free_unattached(passed);

  deferred_reify_free(method);
  return ok;
}

// Checks the arguments of `ast` and puts them in the order of the parameters.
// `methods` is NULL for a call. For a partial application, this sets `*methods`
// to the result of called_methods, which the caller frees. Leaves `*methods` as
// it is if it returns false.
static bool method_application(pass_opt_t* opt, ast_t* ast,
  astlist_t** methods)
{
  bool partial = methods != NULL;
  AST_GET_CHILDREN(ast, lhs, positional, namedargs, question);

  if(is_typecheck_error(ast_type(lhs)))
    return false;

  bool had_typeargs = method_ref_typeargs(lhs) != NULL;

  // The rest leaves out a member if ponyc can't tell whether the receiver can
  // call its method, so that has to be an error first. Some of the types that
  // decide it are only known later, so this checks it again then.
  if(!check_members_decided(opt, ast, lhs, NULL, false) ||
    (had_typeargs &&
      !check_members_decided(opt, ast, lhs, method_ref_typeargs(lhs), false)))
    return false;

  if(!methods_agree_on_count(opt, ast, true) || !settle_members(opt, ast, lhs))
    return false;

  // A reference with type arguments has no type parameters left. So nothing
  // below changes it, and settle_members would give the same result again.
  pony_assert(!had_typeargs ||
    (ast_id(ast_childidx(ast_type(lhs), 1)) == TK_NONE));
  bool needs_inference = call_infers_typeargs(opt, lhs);

  if(needs_inference)
  {
    if(!method_infer_type_params(opt, &lhs))
      return false;
  }
  else
  {
    if(!method_check_type_params(opt, &lhs))
      return false;
  }

  if(!had_typeargs && (method_ref_typeargs(lhs) != NULL) &&
    (!check_members_decided(opt, ast, lhs, method_ref_typeargs(lhs), false) ||
      !settle_members(opt, ast, lhs)))
    return false;

  ast_t* type = ast_type(lhs);

  if(is_typecheck_error(type))
    return false;

  AST_GET_CHILDREN(type, cap, typeparams, params, result);
  bool bare = (ast_id(cap) == TK_AT);

  // A default argument can make up for a missing parameter, but not in a bare
  // function.
  if(bare && !methods_agree_on_count(opt, ast, false))
    return false;

  // Inference can put the arguments in order before the type arguments
  // rule out members. Only now do we know which parameters the names refer to.
  bool named = (ast_id(namedargs) == TK_NAMEDARGS) ||
    ((method_ref_typeargs(lhs) != NULL) && needs_parameters(opt, positional));
  astlist_t* called = (partial || named) ? called_methods(opt, ast) : NULL;

  bool types_late = !args_have_own_types(opt, positional);

  if(!extend_positional_args(opt, params, positional) ||
    !apply_named_args(opt, params, positional, namedargs, called) ||
    !check_arg_types(opt, lhs, params, positional, partial, bare) ||
    (types_late &&
      !check_members_decided(opt, ast, lhs, method_ref_typeargs(lhs), true)))
  {
    astlist_free(called);
    return false;
  }

  if(partial)
  {
    *methods = called;
  } else if(called != NULL) {
    size_t index = 0;

    for(ast_t* arg = ast_child(positional); arg != NULL;
      arg = ast_sibling(arg), index++)
    {
      if(argument_name(arg) != NULL)
        mark_parameters(opt, arg, called, index);
    }

    astlist_free(called);
  }

  switch(ast_id(lhs))
  {
    case TK_FUNREF:
    case TK_FUNAPP:
      if(!bare)
      {
        if(!check_receiver_cap(opt, ast))
          return false;

        if(!check_nonsendable_recover(opt, ast))
          return false;
      } else {
        ast_t* receiver = ast_child(lhs);

        // Dig through function qualification.
        if((ast_id(receiver) == TK_FUNREF) || (ast_id(receiver) == TK_FUNAPP) ||
           (ast_id(receiver) == TK_FUNCHAIN))
          receiver = ast_child(receiver);

        ast_t* recv_type = ast_type(receiver);

        // A call on a value finds the method at run time.
        if(((ast_id(receiver) == TK_TYPEREF) ||
          (partial && !is_bare(recv_type, opt))) &&
          !check_bare_receiver(opt, lhs, receiver, recv_type,
            partial ? BARE_PARTIAL_ABSTRACT :
            "a bare method cannot be called on an abstract type reference"))
          return false;
      }

      break;

    default: {}
  }

  // partial_application gives the lambda's parameters default arguments that
  // depend on these.
  if(!partial)
    drop_default_args(lhs);

  return true;
}

// Whether `part`, a child of `parent`, is a branch or a condition that
// in_noalloc_code leaves out. Looks only at `parent`, not at what is around it.
static bool is_dead_part(pass_opt_t* opt, ast_t* parent, ast_t* part)
{
  switch(ast_id(parent))
  {
    case TK_IFDEF:
    {
      AST_GET_CHILDREN(parent, cond, then_clause, else_clause, else_cond);

      if(part == then_clause)
        return !ifdef_cond_eval(cond, opt);

      return (part == else_clause) && !ifdef_cond_eval(else_cond, opt);
    }

    case TK_IFTYPE:
      return (part == ast_childidx(parent, 2)) &&
        (guard_eval_iftype(parent, opt) == IFTYPE_FALSE);

    case TK_IFTYPE_SET:
      return (part == ast_childidx(parent, 1)) &&
        (guard_eval_iftype(ast_child(parent), opt) == IFTYPE_TRUE);

    case TK_REPEAT:
      return repeat_in_unreached_cond(parent, part);

    default:
      return false;
  }
}

// The method around `ast` if it's 'noalloc', unless `ast` is in one of its
// default arguments. NULL if there is none.
static ast_t* noalloc_method_around(pass_opt_t* opt, ast_t* ast)
{
  for(ast_t* p = ast; p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_PARAM:
        return NULL;

      case TK_FUN:
      case TK_BE:
      case TK_NEW:
        return ast_has_annotation(p, "noalloc", opt->strtab) ? p : NULL;

      default: {}
    }
  }

  return NULL;
}

bool in_noalloc_code(pass_opt_t* opt, ast_t* ast)
{
  ast_t* method = noalloc_method_around(opt, ast);

  if(method == NULL)
    return false;

  for(ast_t* part = ast; part != method; part = ast_parent(part))
  {
    if(is_dead_part(opt, ast_parent(part), part))
      return false;
  }

  return true;
}

// Calling a behaviour sends a message, even when the behaviour is 'noalloc'.
static bool noalloc_behaviour_call_error(pass_opt_t* opt, ast_t* ast)
{
  ast_error(opt->check.errors, ast,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
  return false;
}

static bool check_noalloc_bare_call(pass_opt_t* opt, ast_t* ast,
  ast_t* lhs, ast_t* type)
{
  AST_GET_CHILDREN(type, cap, typeparams, params, result);

  if(ast_id(cap) != TK_AT)
    return true;

  // Only a receiver with a bare type is a bare lambda. A bare method called
  // on any other receiver, such as P.add(1, 2), is checked like any other
  // method call.
  if(!is_bare(method_receiver_type(lhs), opt))
    return true;

  if(in_noalloc_code(opt, ast))
  {
    ast_error(opt->check.errors, ast,
      "a 'noalloc' method cannot call a bare lambda");
    return false;
  }

  return true;
}

typedef enum
{
  NOALLOC_OK,
  NOALLOC_FAIL,
  NOALLOC_INDETERMINATE
} noalloc_check_t;

// Checks whether every method a call on a receiver of `type` can run is a
// 'noalloc' function, returning NOALLOC_OK, NOALLOC_FAIL, or
// NOALLOC_INDETERMINATE. For unions and per-method checks, NOALLOC_FAIL takes
// precedence over NOALLOC_INDETERMINATE; for intersections, precedence is
// NOALLOC_OK, then NOALLOC_INDETERMINATE, then NOALLOC_FAIL. When
// `report_errors` is true, reports an error at `ast` for the selected failing
// or indeterminate member. `self` is what `this` stands for in a method of
// `type`, before `dispatch_this` replaces its capability for `fun box`
// methods. `dispatch_this` caches the dispatched `this` capability for the
// whole receiver. With `keep_self`, `self` stays the same for the members of
// `type`. If `type` comes from the constraint of a type parameter, `self` is
// the receiver's reference to the outermost one, such as `A` or `B->A`, so it
// has to stay.
static noalloc_check_t check_noalloc_receiver(pass_opt_t* opt, ast_t* ast,
  ast_t* lhs, ast_t* type, ast_t* self, bool keep_self,
  dispatch_this_ref_t* dispatch_this, const char* name, ast_t* typeargs,
  bool report_errors)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      ast_t* first_indet = NULL;

      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        noalloc_check_t r = check_noalloc_receiver(opt, ast, lhs, member,
          keep_self ? self : member, keep_self, dispatch_this, name, typeargs,
          false);

        if(r == NOALLOC_FAIL)
          return report_errors ? check_noalloc_receiver(opt, ast, lhs, member,
            keep_self ? self : member, keep_self, dispatch_this, name,
            typeargs, true) : NOALLOC_FAIL;

        if((r == NOALLOC_INDETERMINATE) && (first_indet == NULL))
          first_indet = member;
      }

      if(first_indet != NULL)
        return report_errors ? check_noalloc_receiver(opt, ast, lhs,
          first_indet, keep_self ? self : first_indet, keep_self,
          dispatch_this, name, typeargs, true) : NOALLOC_INDETERMINATE;

      return NOALLOC_OK;
    }

    case TK_ISECTTYPE:
    {
      // A receiver satisfies every member, so one member whose methods are
      // all noalloc is enough. Prefer OK > INDETERMINATE > FAIL.
      ast_t* first_indet = NULL;
      ast_t* first_fail = NULL;

      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!lookup_has_method(member, name))
          continue;

        noalloc_check_t r = check_noalloc_receiver(opt, ast, lhs, member,
          keep_self ? self : member, keep_self, dispatch_this, name, typeargs,
          false);

        if(r == NOALLOC_OK)
          return NOALLOC_OK;

        if(r == NOALLOC_INDETERMINATE)
        {
          if(first_indet == NULL)
            first_indet = member;
        } else if(first_fail == NULL) {
          first_fail = member;
        }
      }

      ast_t* report = (first_indet != NULL) ? first_indet : first_fail;

      if(report != NULL)
        return report_errors ? check_noalloc_receiver(opt, ast, lhs, report,
          keep_self ? self : report, keep_self, dispatch_this, name, typeargs,
          true) : ((first_indet != NULL) ? NOALLOC_INDETERMINATE :
          NOALLOC_FAIL);

      break;
    }

    case TK_ARROW:
      return check_noalloc_receiver(opt, ast, lhs, ast_childidx(type, 1),
        self, keep_self, dispatch_this, name, typeargs, report_errors);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NOALLOC_OK;

      noalloc_check_t r = check_noalloc_receiver(opt, ast, lhs, unfolded, self,
        keep_self, dispatch_this, name, typeargs, report_errors);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);

      if(constraint != NULL)
        return check_noalloc_receiver(opt, ast, lhs, constraint, self, true,
          dispatch_this, name, typeargs, report_errors);

      break;
    }

    default: {}
  }

  // `report_errors` can be false, so this can't be what checks the default
  // arguments.
  deferred_reification_t* callee = lookup_call_skip_defaults(opt, lhs, type,
    name, NULL, false, true);

  if(callee == NULL)
    return NOALLOC_OK;

  // The method of an intersection's member is only noalloc for the type
  // arguments that it accepts. The object can run a method that isn't noalloc
  // for others.
  if(!lookup_typeargs_fit(opt, lhs, self, dispatch_this, callee, typeargs))
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, ast,
        "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
        "method");
      ast_error_continue(opt->check.errors, callee->ast,
        "this method doesn't accept the type arguments of the call");
    }

    deferred_reify_free(callee);
    return NOALLOC_FAIL;
  }

  // Method kind is invariant across a method group. Settle `be` and `new`
  // immediately without evaluating `iftype` specialization guards.
  if(ast_id(callee->ast) == TK_BE)
  {
    if(report_errors)
      noalloc_behaviour_call_error(opt, ast);

    deferred_reify_free(callee);
    return NOALLOC_FAIL;
  }

  if(ast_id(callee->ast) == TK_NEW)
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, ast,
        "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
        "method");
      ast_error_continue(opt->check.errors, callee->ast,
        "this method is a constructor, not a 'noalloc' function");
    }

    deferred_reify_free(callee);
    return NOALLOC_FAIL;
  }

  bool indeterminate = false;
  astlist_t* methods = lookup_reachable_methods_ex(opt, callee, typeargs, true,
    &indeterminate);
  noalloc_check_t res = NOALLOC_OK;

  for(astlist_t* p = methods; p != NULL; p = astlist_next(p))
  {
    ast_t* method = astlist_data(p);

    if(!ast_has_annotation(method, "noalloc", opt->strtab))
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, ast,
          "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
          "method");
        ast_error_continue(opt->check.errors, method,
          "this method is not marked 'noalloc'");
      }

      res = NOALLOC_FAIL;
      break;
    }
  }

  if((res == NOALLOC_OK) && indeterminate)
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, ast,
        "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
        "method");
      ast_error_continue(opt->check.errors, callee->ast,
        "could not determine which specialization of this method runs");
    }

    res = NOALLOC_INDETERMINATE;
  }

  astlist_free(methods);
  deferred_reify_free(callee);
  return res;
}

// A call to check with guard_check_possible_types. The fields are as for
// check_noalloc_receiver.
typedef struct noalloc_call_t
{
  ast_t* ast;
  ast_t* lhs;
  dispatch_this_ref_t dispatch_this;
  const char* name;
  ast_t* typeargs;
} noalloc_call_t;

// Whether a call on a value of `type` runs a 'noalloc' function. A concrete
// type's own method runs. A trait's 'noalloc' function is enough if the
// concrete type isn't known, although an actor can implement it with a
// 'noalloc' behaviour. In a release build, the check of the generated code
// reports a call that sends a message.
static guard_property_t check_noalloc_type(const guard_possible_type_t* type,
  void* arg, pass_opt_t* opt)
{
  noalloc_call_t* call = (noalloc_call_t*)arg;

  if(!lookup_has_method(type->type, call->name))
    return GUARD_PROPERTY_UNKNOWN;

  bool concrete = is_concrete_nominal(type->type);
  noalloc_check_t r = check_noalloc_receiver(opt, call->ast, call->lhs,
    type->type, type->self, true, &call->dispatch_this, call->name,
    call->typeargs, false);

  if(r == NOALLOC_FAIL)
    return concrete ? GUARD_PROPERTY_NEVER : GUARD_PROPERTY_FAILS;

  if(r == NOALLOC_INDETERMINATE)
    return GUARD_PROPERTY_INDETERMINATE;

  return concrete ? GUARD_PROPERTY_HOLDS : GUARD_PROPERTY_PRESUMED;
}

static bool noalloc_type_relevant(ast_t* type, void* arg)
{
  return lookup_has_method(type, ((noalloc_call_t*)arg)->name);
}

static void noalloc_type_failed(const guard_possible_type_t* type, void* arg,
  pass_opt_t* opt)
{
  noalloc_call_t* call = (noalloc_call_t*)arg;
  check_noalloc_receiver(opt, call->ast, call->lhs, type->type, type->self,
    true, &call->dispatch_this, call->name, call->typeargs, true);
}

// Whether the method that `call` finds is a behaviour. The type of the call has
// a function if any member's method is one. For an intersection, the lookup
// takes the most specific method. If a trait's 'noalloc' function is as
// specific as a behaviour, the first of them counts. In a release build, the
// check of the generated code reports a call that sends a message anyway.
static bool finds_behaviour(pass_opt_t* opt, ast_t* call, ast_t* lhs)
{
  if((ast_id(lhs) == TK_BEREF) || (ast_id(lhs) == TK_BECHAIN))
    return true;

  deferred_reification_t* method = method_of_members(opt, call,
    method_ref_unqualified(lhs), method_ref_typeargs(lhs));
  bool behaviour = (method != NULL) && (ast_id(method->ast) == TK_BE);
  deferred_reify_free(method);
  return behaviour;
}

// In a 'noalloc' method, checks that a call on a receiver of `r_type` doesn't
// run a behaviour, or a method that isn't a 'noalloc' function. If the
// receiver can have only one concrete type, only a behaviour is an error here.
// In a release build, a check of the generated code reports an allocation or
// anything else that 'noalloc' forbids. `lhs` is the reference to the method,
// or the pattern that a match calls eq on. `behaviour` is what finds_behaviour
// gives.
static bool check_noalloc_method(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* r_type, const char* name, ast_t* typeargs, bool behaviour)
{
  switch((r_type != NULL) ? ast_id(r_type) : TK_NONE)
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    case TK_ISECTTYPE:
    case TK_NOMINAL:
    case TK_ARROW:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      break;

    default:
      return !behaviour || noalloc_behaviour_call_error(opt, ast);
  }

  astlist_t* targets = NULL;

  if(guard_find_single_concrete_type(r_type, &targets, opt) == GUARD_SINGLE_OK)
  {
    // All entries in `targets` name the same concrete definition, whose method
    // runs (lookup can return another member's method), so checking the first
    // entry gives the method kind.
    ast_t* only = astlist_data(targets);
    deferred_reification_t* method = lookup_call_skip_defaults(opt, lhs, only,
      name, NULL, false, true);

    if(method != NULL)
      behaviour = ast_id(method->ast) == TK_BE;

    deferred_reify_free(method);
    guard_targets_free(targets);
    return !behaviour || noalloc_behaviour_call_error(opt, ast);
  }

  noalloc_call_t call = {ast, lhs, dispatch_this_ref_init(r_type, lhs), name,
    typeargs};

  guard_possible_check_t check = {check_noalloc_type, noalloc_type_failed,
    noalloc_type_relevant, &call};

  guard_property_t prop = guard_check_possible_types(&check, r_type, opt);
  bool ok = false;

  switch(prop)
  {
    case GUARD_PROPERTY_HOLDS:
      ok = true;
      break;

    case GUARD_PROPERTY_FAILS:
      break;

    case GUARD_PROPERTY_INDETERMINATE:
    case GUARD_PROPERTY_UNKNOWN:
      // The compiler can't tell. lookup can give a function although the object
      // can be an actor with a behaviour, so this is always an error.
      if(behaviour)
      {
        ok = noalloc_behaviour_call_error(opt, ast);
        break;
      }

      if(check_noalloc_receiver(opt, ast, lhs, r_type, r_type, false,
        &call.dispatch_this, call.name, call.typeargs, true) == NOALLOC_OK)
      {
        ast_error(opt->check.errors, ast,
          "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
          "method");
        ast_error_continue(opt->check.errors, ast,
          (prop == GUARD_PROPERTY_INDETERMINATE) ?
            "could not determine whether the called method is 'noalloc' for "
            "the receiver's type" :
            "the receiver's type does not guarantee that the called method is "
            "'noalloc'");
      }
      break;

    default:
      pony_assert(0);
      break;
  }

  dispatch_this_ref_destroy(&call.dispatch_this);
  return ok;
}

// As check_noalloc_method, but true for code that the 'noalloc' rules don't
// apply to (in_noalloc_code). That can take long to find out, so this does it
// only for a call that would be an error.
static bool check_noalloc_method_here(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* r_type, const char* name, ast_t* typeargs, bool behaviour)
{
  errors_t* saved_errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  bool ok = check_noalloc_method(opt, ast, lhs, r_type, name, typeargs,
    behaviour);
  errors_free(opt->check.errors);
  opt->check.errors = saved_errors;

  return ok || !in_noalloc_code(opt, ast) || check_noalloc_method(opt, ast,
    lhs, r_type, name, typeargs, behaviour);
}

static bool check_noalloc_method_call(pass_opt_t* opt, ast_t* ast, ast_t* lhs,
  ast_t* r_type)
{
  return (noalloc_method_around(opt, ast) == NULL) ||
    check_noalloc_method_here(opt, ast, lhs, r_type,
      ast_name(ast_childidx(method_ref_unqualified(lhs), 1)),
      method_ref_typeargs(lhs), finds_behaviour(opt, ast, lhs));
}

bool check_noalloc_eq(pass_opt_t* opt, ast_t* pattern)
{
  return (noalloc_method_around(opt, pattern) == NULL) ||
    check_noalloc_method_here(opt, pattern, pattern, ast_type(pattern),
      stringtab(opt->strtab, "eq"), NULL, false);
}

bool can_short_circuit(const char* name)
{
  return (strcmp(name, "op_and") == 0) || (strcmp(name, "op_or") == 0);
}

// Tag infix Bool `and`/`or` calls for short-circuiting. The unreified static
// Bool check must stay aligned with gen_xor in codegen/genoperator.c; if they
// diverge, BOR mutation can emit short-circuiting replacement mutants for a
// generic `xor` whose replacement `and`/`or` does not short-circuit.
static void maybe_tag_short_circuit(pass_opt_t* opt, ast_t* ast)
{
  if(!ast_has_annotation(ast, INFIX_BINOP_ANNOTATION, opt->strtab) ||
    ast_has_annotation(ast, SHORT_CIRCUIT_ANNOTATION, opt->strtab))
    return;

  ast_t* lhs = ast_child(ast);
  ast_t* unqualified = method_ref_unqualified(lhs);

  if(ast_id(unqualified) != TK_FUNREF)
    return;

  AST_GET_CHILDREN(unqualified, receiver, method);
  const char* method_name = ast_name(method);

  if(!can_short_circuit(method_name))
    return;

  ast_t* recv_type = ast_type(receiver);

  if(is_typecheck_error(recv_type))
    return;

  ast_t* effective_recv = called_receiver_type(opt, unqualified, recv_type);

  if(effective_recv == NULL)
    return;

  ast_t* bool_type = type_builtin(opt, ast, "Bool");

  if(bool_type == NULL)
  {
    if(effective_recv != recv_type)
      ast_free_unattached(effective_recv);
    return;
  }

  if(is_subtype_ignore_cap(effective_recv, bool_type, NULL, opt))
  {
    deferred_reification_t* bool_def = lookup_try(opt, ast, bool_type,
      method_name, false);
    deferred_reification_t* resolved_def = lookup_try(opt, unqualified,
      effective_recv, method_name, false);

    if((bool_def != NULL) && (resolved_def != NULL) &&
      (ast_id(bool_def->ast) == TK_FUN) &&
      (ast_id(resolved_def->ast) == TK_FUN))
    {
      ast_t* resolved_fun = deferred_reify_method_def(resolved_def,
        resolved_def->ast, opt);

      if((resolved_fun != NULL) &&
        is_subtype_fun(bool_def->ast, resolved_fun, NULL, opt))
        ast_add_internal_annotation(ast, SHORT_CIRCUIT_ANNOTATION, opt->strtab);

      if(resolved_fun != resolved_def->ast)
        ast_free_unattached(resolved_fun);
    }

    if(bool_def != NULL)
      deferred_reify_free(bool_def);

    if(resolved_def != NULL)
      deferred_reify_free(resolved_def);
  }

  if(effective_recv != recv_type)
    ast_free_unattached(effective_recv);

  ast_free_unattached(bool_type);
}

// Widen tuple-literal arguments against parameter types after subtype,
// receiver-capability, and recover checks pass, so union widening does not
// strip ephemerals or sendability before those checks run.
static void coerce_tuple_args(pass_opt_t* opt, ast_t* params,
  ast_t* positional)
{
  ast_t* param = ast_child(params);
  ast_t* arg = ast_child(positional);

  while((param != NULL) && (arg != NULL))
  {
    if(ast_id(arg) != TK_NONE)
      coerce_tuple_to_target(opt, arg, ast_childidx(param, 1));

    param = ast_sibling(param);
    arg = ast_sibling(arg);
  }
}

static bool method_call(pass_opt_t* opt, ast_t* ast)
{
  if(!method_application(opt, ast, NULL))
    return false;

  maybe_tag_short_circuit(opt, ast);

  AST_GET_CHILDREN(ast, lhs, positional, namedargs, question);
  ast_t* type = ast_type(lhs);

  if(is_typecheck_error(type))
    return false;

  if(!check_noalloc_bare_call(opt, ast, lhs, type))
    return false;

  ast_t* r_type = method_receiver_type(lhs);
  ast_t* effective_r = method_ref_effective_receiver_type(lhs, r_type, opt);
  bool noalloc_ok = check_noalloc_method_call(opt, ast, lhs, effective_r);

  if(effective_r != r_type)
    ast_free_unattached(effective_r);

  if(!noalloc_ok)
    return false;

  AST_GET_CHILDREN(type, cap, typeparams, params, result);
  coerce_tuple_args(opt, params, positional);
  ast_settype(ast, result);

  return true;
}

// Type parameters that stand for the two receivers whose `this` can be in the
// types of a partial application (make_enclosing_this_param). `outer` is the
// enclosing method's, and `apply` is the one of the lambda's apply method, if
// that is box. In the checks below, a `this` that isn't one of these is the
// enclosing method's too. It comes from the constraint of a type parameter.
typedef struct partial_this_t
{
  ast_t* outer;
  ast_t* apply;
} partial_this_t;

// A copy of `type`, written for the class of the lambda of the partial
// application `ast`. The class is outside the iftypes around `ast`. The caller
// owns the type.
static ast_t* write_for_partial(pass_opt_t* opt, ast_t* type, ast_t* ast,
  partial_this_t* receivers)
{
  ast_t* written = typeparam_write_parents_leaving(type, ast);
  mark_enclosing_this(written);
  name_enclosing_this(opt, written, receivers->outer);
  return written;
}

// The parent of the outermost iftype in the method that has `ast` in its then
// branch, or `ast` if there is none.
static ast_t* outside_iftypes(ast_t* ast)
{
  ast_t* outside = ast;

  for(ast_t* p = typeparam_then_iftype(ast, NULL); p != NULL;
    p = typeparam_then_iftype(p, NULL))
    outside = ast_parent(p);

  return outside;
}

// Whether a method with the parameters `params` can be called with only its
// first `count` arguments.
static bool takes_arg_count(ast_t* params, size_t count)
{
  if(ast_childcount(params) < count)
    return false;

  for(ast_t* p = ast_childidx(params, count); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(ast_childidx(p, 2)) == TK_NONE)
      return false;
  }

  return true;
}

// The types to store the arguments in `positional` with, for a partial
// application of `method`. Has a child for each of `positional`: what
// deferred_reify_needed_param gives if the joined signature has no type for
// that parameter. It's a TK_NONE if there is no argument or no such type. The
// caller owns the result.
static ast_t* combined_param_types(pass_opt_t* opt,
  deferred_reification_t* method, ast_t* positional)
{
  ast_t* types = ast_from(positional, TK_NONE);
  size_t index = 0;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    size_t i = index++;
    join_conflict_t conflict;
    ast_t* type = NULL;

    if((ast_id(arg) != TK_NONE) &&
      (deferred_reify_param_conflict(method, i, opt) != JOIN_OK))
      type = deferred_reify_needed_param(method, i, ISECT_OF_PARAMS, &conflict,
        opt);

    ast_append(types, (type != NULL) ? type : ast_from(arg, TK_NONE));
  }

  return types;
}

// The signature of the method `name` for a receiver of type `r_type`.
// `type_args` are the method type arguments, or NULL. Defaults fill in any that
// are missing. Returns NULL if no method is found, or if it can't take those
// type arguments or as many arguments as `positional` has, or if the types for
// a parameter that has a TK_NONE there can't be combined. That last one sets
// `*failed` after reporting an error about the partial application `ast`,
// unless `ast` is NULL. `can_error` is set to the method's `?` or TK_NONE, and
// is unchanged if no method is found. If `stored` isn't NULL and this doesn't
// return NULL, it's set to combined_param_types. The caller owns the types.
static ast_t* partial_signature(pass_opt_t* opt, ast_t* from, ast_t* r_type,
  const char* name, ast_t* type_args, ast_t* positional,
  partial_this_t* receivers, token_id* can_error, ast_t* ast, bool* failed,
  ast_t** stored)
{
  // partial_application already looked up the method from its reference, and
  // that checks the default arguments that it needs.
  deferred_reification_t* def = lookup_call_skip_defaults(opt, from, r_type,
    name, type_args, false, true);

  if(def == NULL)
    return NULL;

  ast_t* sig = signature_of(opt, def);
  *can_error = ast_id(deferred_reify_can_error(def));

  // The lookup replaced the method's own `this`.
  mark_enclosing_this(sig);
  name_enclosing_this(opt, sig, receivers->outer);

  ast_t* typeparams = ast_childidx(sig, 1);
  ast_t* args = (type_args != NULL) ? ast_dup(type_args) :
    ast_from(from, TK_NONE);
  bool ok = takes_arg_count(ast_childidx(sig, 2),
    ast_childcount(positional)) &&
    reify_defaults(typeparams, args, false, opt) &&
    typeargs_fit_at(from, typeparams, args, opt);

  if(ok && (ast_id(typeparams) != TK_NONE) &&
    add_method_typeargs(opt, def, args))
  {
    ast_free_unattached(sig);
    sig = signature_for_typeargs(opt, def);
  }

  join_conflict_t conflict;
  ast_t* unfit = ok ? give_needed_types(opt, def, ast_childidx(sig, 2),
    positional, &conflict) : NULL;

  // The partial application itself has passed this check, so the types are
  // different outside the iftypes around it.
  if((unfit != NULL) && (ast != NULL))
  {
    size_t index = ast_index(unfit);
    errorframe_t frame = NULL;
    ast_error_frame(&frame, ast, "can't partially apply '%s': outside the "
      "iftype, the '%s' methods take types for parameter " __zu "%s", name,
      name, index + 1, why_not_combined(conflict));
    add_joined_param_info(opt, &frame, def, index);
    ast_error_frame(&frame, ast, "give the receiver one of the types first");
    errorframe_report(&frame, opt->check.errors);
    *failed = true;
  }

  ok = ok && (unfit == NULL);

  if(ok && (stored != NULL))
  {
    *stored = combined_param_types(opt, def, positional);
    mark_enclosing_this(*stored);
    name_enclosing_this(opt, *stored, receivers->outer);
  }

  ast_free_unattached(args);
  deferred_reify_free(def);

  if(!ok)
  {
    ast_free_unattached(sig);
    return NULL;
  }

  mark_enclosing_this(sig);
  name_enclosing_this(opt, sig, receivers->outer);
  return sig;
}

// The type that a box apply method gets when it reads a field of type `type`,
// before the read is aliased. Its receiver is the lambda, which can be ref, val
// or box.
static ast_t* box_apply_read_type(pass_opt_t* opt, ast_t* type,
  partial_this_t* receivers)
{
  ast_t* id = ast_child(receivers->apply);
  BUILD(view, type,
    NODE(TK_TYPEPARAMREF,
      NICE_ID(ast_name(id), ast_nice_name(id))
      NONE
      NONE));
  ast_setdata(view, receivers->apply);
  typeparam_set_cap(view);
  ast_t* read = viewpoint_type(view, type, opt);
  ast_free_unattached(view);
  return read;
}

// The type of the field that holds a captured value of type `type`, or NULL if
// the lambda's class can't name it or if it isn't known. `fault` is as for
// captured_value_type. The caller owns the type.
static ast_t* partial_field_type(pass_opt_t* opt, ast_t* type, ast_t* ast,
  partial_this_t* receivers, leaving_fault_t* fault)
{
  ast_t* field = captured_value_type(opt, type, ast, fault);

  if(is_typecheck_error(field))
  {
    ast_free_unattached(field);
    return NULL;
  }

  mark_enclosing_this(field);
  name_enclosing_this(opt, field, receivers->outer);
  return field;
}

// Whether a box apply method can read a field of type `field` and pass the
// value to a parameter of type `need`.
static bool box_apply_read_fits(pass_opt_t* opt, ast_t* field, ast_t* need,
  partial_this_t* receivers)
{
  ast_t* read = box_apply_read_type(opt, field, receivers);
  bool ok = (read != NULL) && alias_fits(opt, read, need);
  ast_free_unattached(read);
  return ok;
}

// The signature of the method that a box apply method calls. NULL if apply
// can't be box: partial_signature finds none, the receiver or the result
// doesn't fit, or the method's `?` differs from `can_error`, which is apply's.
// `sig` is apply's signature. A box apply method reads the captured receiver,
// whose field has the type `r_field`, through its own `this`. A `this->` in the
// method's types then varies together with the reads of the bound arguments.
static ast_t* box_call_signature(pass_opt_t* opt, ast_t* ast, ast_t* r_field,
  const char* name, ast_t* type_args, ast_t* positional, ast_t* sig,
  partial_this_t* receivers, token_id can_error)
{
  ast_t* read = box_apply_read_type(opt, r_field, receivers);

  if(read == NULL)
    return NULL;

  token_id call_can_error = TK_NONE;
  ast_t* call_sig = partial_signature(opt, outside_iftypes(ast), read, name,
    type_args, positional, receivers, &call_can_error, NULL, NULL, NULL);

  if(call_sig != NULL)
  {
    AST_GET_CHILDREN(call_sig, cap, typeparams, params, result);
    ast_t* need = convert_cap_and_ephemeral(read, ast_id(cap), TK_NONE,
      CAPENTRY_NEED, ast);

    ast_t* receiver = alias(read, opt);

    // Match the receiver and return checks run on a box apply body.
    if((call_can_error != can_error) ||
      !is_subtype(receiver, need, NULL, opt) ||
      !is_subtype(result, ast_childidx(sig, 3), NULL, opt))
    {
      ast_free_unattached(call_sig);
      call_sig = NULL;
    }

    if(receiver != read)
      ast_free_unattached(receiver);

    ast_free_unattached(need);
  }

  ast_free_unattached(read);
  return call_sig;
}

// Choose the type of the field that holds the bound argument `arg`, and widen
// the argument if it is a tuple literal. `inside` is the type of its parameter
// at the partial application, and `written` is that type in the lambda's class.
// `stored` is the type that combines those of a union's members, or a TK_NONE
// (see combined_param_types). Returns whether a box apply method can pass the
// argument to a parameter of type `need`, which is NULL if apply can't be box.
//
// If field_takes_param_type, the field has the type `stored`, or else
// `written`, and `field_type` is set to a copy of it. It is set to TK_NONE
// otherwise, and the capture gets its type from the argument, or reports that
// the type isn't known.
//
// Reports an error and sets `failed` if the field needs the type `written`, and
// `written` isn't valid because the types that a union's members take can't be
// combined.
static bool plan_partial_capture(pass_opt_t* opt, ast_t* ast, ast_t* arg,
  ast_t* inside, ast_t* written, ast_t* stored, ast_t* need,
  partial_this_t* receivers, ast_t** field_type, bool* failed)
{
  leaving_fault_t fault = LEAVING_FAULT_NONE;
  ast_t* own = partial_field_type(opt, ast_type(arg), ast, receivers,
    &fault);
  bool narrowed = typeparam_names_enclosing_narrowing(inside, ast);
  bool takes_param_type = field_takes_param_type(opt, arg, ast_type(arg), own,
    inside, written, narrowed && !leaving_type_unknown(&fault));

  if(takes_param_type && (ast_id(stored) != TK_NONE))
    written = stored;

  ast_t* field = takes_param_type ? written : own;
  bool fits_box = (need != NULL) && (field != NULL) &&
    box_apply_read_fits(opt, field, need, receivers);

  // An argument that fits outside the iftype might not after it is widened to a
  // type from inside it.
  if(!narrowed || takes_param_type)
    coerce_tuple_to_target_for_partial(opt, arg, inside, fits_box);

  if(takes_param_type && (ast_id(written) == TK_ISECTTYPE) &&
    !isect_types_valid(written, opt))
  {
    errorframe_t frame = NULL;
    ast_error_frame(&frame, arg,
      "the partial application can't store this argument with its own type, "
      "and the types that the union's members take for this parameter can't be "
      "combined into one type to store it as");

    for(ast_t* t = ast_child(written); t != NULL; t = ast_sibling(t))
      ast_error_frame(&frame, t, "this takes %s",
        ast_print_type(t, opt->strtab));

    errorframe_report(&frame, opt->check.errors);
    *failed = true;
  }

  *field_type = takes_param_type ? ast_dup(written) : ast_from(arg, TK_NONE);
  ast_free_unattached(own);
  return fits_box;
}

// Plan the capture of each bound argument, and find the capability of the
// lambda's apply method. It is box if apply type checks as a box method, and
// ref if not. `inside` are the parameters of the method at the partial
// application, and `sig` is apply's signature. `box_sig` is the signature of
// the method that a box apply calls, or NULL if apply can't be box. `stored` is
// from combined_param_types. `field_types` gets a child for each parameter,
// from plan_partial_capture, or TK_NONE if apply takes the argument. `failed`
// is set if an argument has an error.
static token_id plan_partial_captures(pass_opt_t* opt, ast_t* ast,
  ast_t* inside, ast_t* sig, ast_t* box_sig, ast_t* stored, ast_t* positional,
  partial_this_t* receivers, ast_t* field_types, bool* failed)
{
  ast_t* in_param = ast_child(inside);
  ast_t* param = ast_child(ast_childidx(sig, 2));
  ast_t* box_param = (box_sig != NULL) ?
    ast_child(ast_childidx(box_sig, 2)) : NULL;
  bool box = box_sig != NULL;
  ast_t* combined = ast_child(stored);

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    ast_t* written = ast_childidx(param, 1);
    ast_t* need = (box_param != NULL) ? ast_childidx(box_param, 1) : NULL;
    ast_t* field_type = NULL;
    bool fits_box;

    if(ast_id(arg) == TK_NONE)
    {
      field_type = ast_from(arg, TK_NONE);
      fits_box = (need != NULL) && is_subtype(written, need, NULL, opt);
    } else {
      fits_box = plan_partial_capture(opt, ast, arg, ast_childidx(in_param, 1),
        written, combined, need, receivers, &field_type, failed);
    }

    ast_append(field_types, field_type);
    box = box && fits_box;
    in_param = ast_sibling(in_param);
    param = ast_sibling(param);
    combined = ast_sibling(combined);

    if(box_param != NULL)
      box_param = ast_sibling(box_param);
  }

  return box ? TK_BOX : TK_REF;
}

// Build the call receiver AST for partial application from a receiver type.
// Handles TK_TYPEALIASREF (an alias of a nominal type is named as the alias, so
// the type arguments written on it apply), TK_NOMINAL (with or without type
// arguments), TK_TYPEPARAMREF, and TK_ARROW (by its right side).
// Returns false on error.
static bool build_partial_call_receiver(ast_t** out, ast_t* receiver_type,
  ast_t* ast, ast_t* method, pass_opt_t* opt)
{
  ast_t* unfolded = NULL;
  const char* alias_name = NULL;
  ast_t* alias_def = NULL;
  ast_t* alias_type_args = NULL;

  if(ast_id(receiver_type) == TK_TYPEALIASREF)
  {
    // Save the alias, which the call names instead of what it unfolds to.
    alias_name = ast_name(ast_child(receiver_type));
    alias_def = (ast_t*)ast_data(receiver_type);

    ast_t* alias_targs = ast_childidx(receiver_type, 1);
    if((ast_id(alias_targs) == TK_TYPEARGS)
      && (ast_childcount(alias_targs) > 0))
    {
      alias_type_args = alias_targs;
    }

    unfolded = typealias_unfold(receiver_type);
    if(unfolded == NULL)
      return false;
    receiver_type = unfolded;
  }

  bool ok = true;

  switch(ast_id(receiver_type))
  {
    case TK_NOMINAL:
    {
      AST_GET_CHILDREN(receiver_type, recv_type_module, recv_type_name,
        recv_type_args);

      const char* recv_name_str = ast_name(recv_type_name);
      ast_t* recv_def = (ast_t*)ast_data(receiver_type);
      bool use_alias_name = (alias_name != NULL);

      if(use_alias_name)
      {
        // Name the alias rather than the type it unfolds to, so the type
        // arguments written on the alias apply.
        recv_name_str = alias_name;
        recv_def = alias_def;
      }

      bool has_typeargs;
      if(use_alias_name)
        has_typeargs = (alias_type_args != NULL);
      else
        has_typeargs = (ast_id(recv_type_args) == TK_TYPEARGS)
          && (ast_childcount(recv_type_args) > 0);

      // The reference names the receiver type's definition rather than
      // looking it up by name: the call can be in code copied into a type
      // whose file doesn't import the receiver's package, or that declares
      // another type with the same name.
      ast_t* type_ref = NULL;
      BUILD_NO_DECL(type_ref, ast,
        NODE(TK_REFERENCE, ID(recv_name_str)));
      ast_setdata(type_ref, recv_def);

      if(has_typeargs)
      {
        ast_t* targs = use_alias_name ? alias_type_args : recv_type_args;

        // `Type[Args].f`
        BUILD_NO_DECL(*out, ast,
          NODE(TK_DOT,
            NODE(TK_QUALIFY,
              TREE(type_ref)
              TREE(sanitise_type(targs, opt)))
            TREE(method)));
      } else {
        // `Type.f`
        BUILD_NO_DECL(*out, ast,
          NODE(TK_DOT,
            TREE(type_ref)
            TREE(method)));
      }

      break;
    }

    case TK_TYPEPARAMREF:
    {
      const char* param_name = ast_name(ast_child(receiver_type));

      BUILD_NO_DECL(*out, ast,
        NODE(TK_DOT,
          NODE(TK_REFERENCE, ID(param_name))
          TREE(method)));
      ast_setdata(ast_child(*out), ast_data(receiver_type));

      break;
    }

    case TK_ARROW:
      ok = build_partial_call_receiver(out, ast_childidx(receiver_type, 1), ast,
        method, opt);
      break;

    default:
      // An intersection with a concrete member. It isn't a valid type, but code
      // that uses it is still checked.
      pony_assert(errors_get_count(opt->check.errors) > 0);
      ok = false;
      break;
  }

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return ok;
}

// Add the capture of `given_arg` to `captures`. `field_type` is the type of its
// field, or TK_NONE if the capture gets its type from the argument.
static void append_partial_capture(pass_opt_t* opt, ast_t* captures,
  ast_t* target_param, ast_t* field_type, const char* field_name,
  ast_t* given_arg)
{
  ast_t* target_p_id = ast_child(target_param);
  ast_take(given_arg);

  BUILD(capture, given_arg,
    NODE(TK_LAMBDACAPTURE,
      NICE_ID(field_name, ast_nice_name(target_p_id))
      TREE(sanitise_type(field_type, opt))
      TREE(given_arg)));

  ast_append(captures, capture);
  ast_setid(captures, TK_LAMBDACAPTURES);
}

// Whether `type` is a type parameter, or an alias or viewpoint that leads to
// one.
static bool leads_to_typeparam(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return true;

    case TK_ARROW:
      return leads_to_typeparam(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = leads_to_typeparam(unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    default:
      return false;
  }
}

static void explain_partial_outside(pass_opt_t* opt, ast_t* receiver,
  ast_t* outside)
{
  ast_error_continue(opt->check.errors, receiver,
    "a partial application is defined outside the iftype, where this is %s",
    ast_print_type(outside, opt->strtab));
}

// The lambda of a partial application is defined outside the iftypes around it.
// `receiver` has the bare method `name`, and an enclosing iftype narrows the
// receiver's type or a type argument. Sets `type` to the receiver's type
// outside the iftypes, and `outside_args` to the method type arguments
// `type_args` there. Both of those are NULL when there are none. Sets `fun` to
// the method of `type` that a call with them uses. The caller frees the
// results. Returns false after reporting an error.
static bool bare_partial_outside(pass_opt_t* opt, ast_t* ast, ast_t* receiver,
  const char* name, ast_t* type_args, ast_t** type, ast_t** outside_args,
  deferred_reification_t** fun)
{
  bool is_static = ast_id(receiver) == TK_TYPEREF;
  ast_t* inside = ast_type(receiver);

  // A value whose type is a narrowed type parameter has the type that the
  // iftype checks for. Any other type is the same type outside, and the check
  // of the lambda's body reports it if it isn't valid there.
  leaving_fault_t fault = LEAVING_FAULT_NONE;
  ast_t* outside = (!is_static && leads_to_typeparam(inside)) ?
    typeparam_write_receiver(opt, inside, ast, &fault) :
    typeparam_write_parents_leaving(inside, ast);

  if((outside == NULL) && leaving_type_undecided(&fault))
  {
    errorframe_t frame = NULL;
    leaving_error_undecided(opt, &frame, receiver, &fault);
    ast_error_frame(&frame, ast,
      "can't partially apply '%s', because ponyc can't tell which type its "
      "receiver has outside the iftype", name);
    ast_error_frame(&frame, receiver, UNKNOWN_TYPE_HELP);
    errorframe_report(&frame, opt->check.errors);
    return false;
  }

  if((outside == NULL) && (fault.reason == LEAVING_TOO_LARGE))
  {
    ast_error(opt->check.errors, ast,
      "can't partially apply '%s', because the type of its receiver outside "
      "the iftype is too large to work out: %s", name, fault.limit);
    ast_error_continue(opt->check.errors, receiver, UNKNOWN_TYPE_HELP);
    return false;
  }

  if(outside == NULL)
  {
    ast_error(opt->check.errors, ast,
      "can't partially apply '%s', because its receiver's type isn't valid "
      "outside the iftype", name);
    ast_error_continue(opt->check.errors, receiver,
      "%s has a type argument outside its constraint there",
      ast_print_type(inside, opt->strtab));
    return false;
  }

  deferred_reification_t* def = NULL;
  ast_t* args = NULL;

  // A type parameter is constructable outside if it is inside.
  if(is_static || check_bare_receiver(opt, ast, receiver, outside,
    BARE_PARTIAL_ABSTRACT))
  {
    if(type_args != NULL)
      args = typeparam_write_parents_leaving(type_args, ast);

    def = lookup_call(opt, ast, outside, name, args, true, false);
  }

  if((def != NULL) && ((ast_id(def->ast) != TK_FUN) ||
    (ast_id(ast_child(def->ast)) != TK_AT)))
  {
    ast_error(opt->check.errors, ast,
      "can't partially apply '%s', because it isn't a bare method outside the "
      "iftype", name);
    ast_error_continue(opt->check.errors, def->ast,
      "this is '%s' outside the iftype", name);
    deferred_reify_free(def);
    def = NULL;
  }

  if(def == NULL)
  {
    explain_partial_outside(opt, receiver, outside);
    ast_free_unattached(outside);
    ast_free_unattached(args);
    return false;
  }

  *type = outside;
  *outside_args = args;
  *fun = def;
  return true;
}

// The function type of `fun`, a bare method. `type_args` are its method type
// arguments, or NULL if none were found inside the iftype. Adds the defaults of
// the ones that `fun` still needs. Leaves `positional` with an omitted argument
// for each parameter. The caller owns the type. Returns NULL after reporting an
// error.
static ast_t* bare_partial_signature(pass_opt_t* opt, ast_t* ast,
  deferred_reification_t* fun, ast_t** type_args, ast_t** positional)
{
  ast_t* type = signature_of(opt, fun);
  ast_t* typeparams = ast_childidx(type, 1);

  if((*type_args == NULL) && (ast_id(typeparams) != TK_NONE))
    *type_args = ast_from(ast, TK_NONE);

  if(*type_args != NULL)
  {
    if(!reify_defaults(typeparams, *type_args, true, opt))
    {
      ast_free_unattached(type);
      return NULL;
    }

    ast_t* r_type = reify(type, typeparams, *type_args, opt, true);
    ast_free_unattached(type);
    type = r_type;
  }

  ast_t* args = ast_from(*positional, TK_NONE);

  for(ast_t* param = ast_child(ast_childidx(type, 2)); param != NULL;
    param = ast_sibling(param))
  {
    ast_append(args, ast_from(param, TK_NONE));
    ast_setid(args, TK_POSITIONALARGS);
  }

  ast_replace(positional, args);
  return type;
}

// The default argument of a parameter of a partial application's lambda, for a
// call of the lambda that omits the argument. Then the lambda's own call omits
// it too, and the method that runs evaluates its default argument.
static ast_t* passed_on_default(ast_t* from)
{
  // expr_param gives it a type, once the parameter's type is final.
  ast_t* def_arg = ast_from(from, TK_SEQ);
  ast_scope(def_arg);
  ast_add(def_arg, ast_from(from, TK_OMITTEDARG));
  return def_arg;
}

bool is_passed_on_default(ast_t* def_arg)
{
  ast_t* child = ast_child(def_arg);
  return (child != NULL) && (ast_id(child) == TK_OMITTEDARG);
}

// The default argument of a parameter of type `type` of a partial application's
// lambda. `target_default` is the default argument of the parameter that it's
// for, or TK_NONE, and `kind` says how a call can get the omitted argument.
static ast_t* partial_default(pass_opt_t* opt, ast_t* target_default,
  omitted_default_t kind, ast_t* type)
{
  if(kind == OMITTED_CALLEE)
    return passed_on_default(target_default);

  if(kind == OMITTED_LOC)
  {
    // The parameter's type outside the iftypes, or in another member of an
    // intersection, can be one that a `SourceLoc` doesn't fit.
    ast_t* loc_type = type_builtin(opt, target_default, "SourceLoc");
    ast_t* target = consume_type(type, TK_NONE, false, NULL, opt);
    bool fits = (loc_type != NULL) && (target != NULL) &&
      is_subtype(loc_type, target, NULL, opt);
    ast_free_unattached(target);
    ast_free_unattached(loc_type);

    if(fits)
    {
      ast_t* def_arg = ast_from(target_default, TK_SEQ);
      ast_scope(def_arg);
      ast_add(def_arg, ast_from(target_default, TK_LOCATION));
      ast_exclude_mutations(def_arg, ast_mutation_exclusions(target_default));
      return def_arg;
    }
  }

  return ast_from(target_default, TK_NONE);
}

// How a call of a partial application's lambda can get an argument that it
// omits. `missing` is the parameter without a default argument that rules it
// out. It's NULL if the argument can be omitted, or if the members of a union
// have two kinds of default argument.
typedef struct partial_omitted_t
{
  omitted_default_t kind;
  ast_t* missing;
} partial_omitted_t;

// Sets `omitted[i]` for each parameter i that `positional` has no argument for,
// in the partial application `ast`. `from` is the method reference, which
// determines whether the call retains its receiver. The lambda calls the
// method `name` of `type`, with the method type arguments `typeargs` or NULL.
// `params` are the method's parameters. Returns false after reporting an error.
static bool partial_omitted_args(pass_opt_t* opt, ast_t* ast, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, ast_t* params,
  ast_t* positional, partial_omitted_t* omitted)
{
  ast_t* param = ast_child(params);
  dispatch_this_ref_t dispatch_this = dispatch_this_ref_init(type, from);

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    partial_omitted_t* o = &omitted[ast_index(arg)];
    o->kind = OMITTED_NONE;
    o->missing = NULL;

    if(ast_id(arg) == TK_NONE)
      o->kind = lookup_omitted_default(opt, from, type, &dispatch_this, name,
        typeargs, ast_index(arg), &o->missing);

    if(o->kind == OMITTED_MIXED)
    {
      ast_error(opt->check.errors, ast,
        "can't partially apply '%s' without an argument for '%s': its default "
        "is __loc in some members of the receiver's type, and a different "
        "default in others", name, ast_nice_name(ast_child(param)));
      ast_error_continue(opt->check.errors, param,
        "the parameter of one of them is here");
      dispatch_this_ref_destroy(&dispatch_this);
      return false;
    }

    param = ast_sibling(param);
  }

  // The lambda has the parameters that every member of a union has.
  ast_t* missing = NULL;
  bool ok = true;

  if((ast_id(ast_child(ast_parent(params))) != TK_AT) && can_be_union(type) &&
    (lookup_omitted_default(opt, from, type, &dispatch_this, name, typeargs,
    ast_childcount(params), &missing) != OMITTED_ABSENT))
  {
    ast_error(opt->check.errors, ast, "can't partially apply '%s': it takes "
      "more arguments in some members of the receiver's type than in others",
      name);
    ok = false;
  }

  dispatch_this_ref_destroy(&dispatch_this);
  return ok;
}

// Replaces `*astp`, a partial application that method_application accepted,
// with a lambda. `methods` is from method_application.
static bool build_partial_application(pass_opt_t* opt, ast_t** astp,
  astlist_t* methods)
{
  /* Example that we refer to throughout this function.
   * ```pony
   * class C
   *   fun f[T](a: A, b: B = b_default): R
   *
   * let recv: T = ...
   * recv~f[T2](foo)
   * ```
   *
   * Partial call is converted to:
   * ```pony
   * {(b: B = omitted)($1 = foo, $0 = recv): R => $0.f[T2]($1, consume b) }
   * ```
   *
   * `omitted` is what passed_on_default makes. A call that omits `b` runs a
   * version of the lambda's method that omits it too.
   */

  ast_t* ast = *astp;
  typecheck_t* t = &opt->check;
  AST_GET_CHILDREN(ast, lhs, positional, namedargs, question);

  // LHS must be an application, possibly wrapped in another application
  // if the method had type parameters for qualification.
  pony_assert(ast_id(lhs) == TK_FUNAPP || ast_id(lhs) == TK_BEAPP ||
    ast_id(lhs) == TK_NEWAPP);
  AST_GET_CHILDREN(lhs, receiver, method);
  ast_t* type_args = NULL;

  if(ast_id(receiver) == ast_id(lhs))
  {
    type_args = method;
    AST_GET_CHILDREN_NO_DECL(receiver, receiver, method);
  }

  // Look up the original method definition for this method call.
  ast_t* looked_up = called_receiver_type(opt, lhs, ast_type(receiver));
  pony_assert(looked_up != NULL);
  deferred_reification_t* method_def = lookup_call(opt, lhs, looked_up,
    ast_name(method), type_args, true, false);
  ast_t* method_ast = method_def->ast;

  if(looked_up != ast_type(receiver))
    ast_free_unattached(looked_up);

  pony_assert(ast_id(method_ast) == TK_FUN || ast_id(method_ast) == TK_BE ||
    ast_id(method_ast) == TK_NEW);

  // The TK_FUNTYPE of the LHS.
  ast_t* type = ast_type(lhs);
  pony_assert(ast_id(type) == TK_FUNTYPE);

  if(is_typecheck_error(type))
  {
    deferred_reify_free(method_def);
    return false;
  }

  bool bare = ast_id(ast_child(type)) == TK_AT;
  ast_t* receiver_type = ast_type(receiver);
  ast_t* outside_type = NULL;
  ast_t* outside_args = NULL;

  if(bare)
  {
    for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
    {
      if(ast_id(arg) != TK_NONE)
      {
        ast_error(opt->check.errors, arg, "the partial application of a bare "
          "method cannot take arguments");
        deferred_reify_free(method_def);
        return false;
      }
    }

    if(is_bare(receiver_type, opt))
    {
      // Partial application on a bare object, simply return the object itself.
      deferred_reify_free(method_def);
      ast_take(receiver);
      ast_replace(astp, receiver);
      return true;
    }

    if(typeparam_names_enclosing_narrowing(receiver_type, ast) ||
      ((type_args != NULL) &&
        typeparam_names_enclosing_narrowing(type_args, ast)))
    {
      deferred_reify_free(method_def);

      if(!bare_partial_outside(opt, ast, receiver, ast_name(method),
        type_args, &outside_type, &outside_args, &method_def))
        return false;

      receiver_type = outside_type;
      method_ast = method_def->ast;
      type = bare_partial_signature(opt, ast, method_def, &type_args,
        &positional);

      if(type == NULL)
      {
        explain_partial_outside(opt, receiver, outside_type);
        ast_free_unattached(outside_type);
        ast_free_unattached(outside_args);
        deferred_reify_free(method_def);
        return false;
      }
    }
  }

  AST_GET_CHILDREN(type, cap, type_params, target_params, result);

  // The signature of the lambda's apply method, which is outside the iftypes
  // around the partial application, like the lambda's class.
  ast_t* sig = NULL;
  token_id can_error = ast_id(deferred_reify_can_error(method_def));
  ast_t* written_args = NULL;
  ast_t* field_types = ast_from(ast, TK_NONE);
  token_id apply_cap = TK_AT;

  // These checks see the enclosing method's `this` as the lambda's class does.
  partial_this_t receivers;
  receivers.outer = make_enclosing_this_param(opt, ast,
    stringtab(opt->strtab, "$this"), "this");
  receivers.apply = make_enclosing_this_param(opt, ast,
    stringtab(opt->strtab, "$apply"), "this");
  subtype_temp_typeparam_enter();

  bool failed = false;

  if(bare)
  {
    sig = write_for_partial(opt, type, ast, &receivers);
  } else {
    if(type_args != NULL)
      written_args = write_for_partial(opt, type_args, ast, &receivers);

    bool is_new = ast_id(method_ast) == TK_NEW;
    ast_t* r_field = (ast_id(receiver) == TK_TYPEREF) ?
      write_for_partial(opt, receiver_type, ast, &receivers) :
      partial_field_type(opt, receiver_type, ast, &receivers, NULL);

    ast_t* stored = NULL;

    if(r_field != NULL)
      sig = partial_signature(opt, outside_iftypes(ast), r_field,
        ast_name(method), written_args, positional, &receivers, &can_error,
        ast, &failed, &stored);

    ast_t* box_sig = NULL;

    if(failed)
    {
      // partial_signature has reported an error.
    } else if(sig == NULL) {
      // The method outside the iftypes doesn't exist, doesn't take this many
      // arguments, or needs type arguments inferred, or the lambda's class
      // can't name the receiver's type, or that type isn't known. Apply is
      // ref, and the check of the lambda reports an error if it isn't valid.
      ast_t* inside = ast_dup(type);
      add_method_typeargs(opt, method_def, type_args);
      join_conflict_t conflict;
      give_needed_types(opt, method_def, ast_childidx(inside, 2), positional,
        &conflict);
      sig = write_for_partial(opt, inside, ast, &receivers);
      ast_free_unattached(inside);

      ast_t* combined = combined_param_types(opt, method_def, positional);
      stored = write_for_partial(opt, combined, ast, &receivers);
      ast_free_unattached(combined);
    } else {
      ast_t* made = is_new ? typeparam_constructor_result(opt, r_field,
        ast_id(ast_child(sig)), ast, &failed) : NULL;

      if(made != NULL)
      {
        ast_t* sig_result = ast_childidx(sig, 3);
        ast_replace(&sig_result, made);
      }

      if(!failed)
      {
        // A constructor doesn't use the capability of the receiver.
        box_sig = is_new ? ast_dup(sig) : box_call_signature(opt, ast, r_field,
          ast_name(method), written_args, positional, sig, &receivers,
          can_error);
      }
    }

    if(!failed)
    {
      // A constructor call on an intersection can't raise an error if any
      // member's constructor has no `?`.
      if(is_new && (r_field != NULL))
        can_error = (lookup_total_constructor(opt, outside_iftypes(ast),
          r_field, ast_name(method), written_args) != NULL) ?
          TK_NONE : TK_QUESTION;

      apply_cap = plan_partial_captures(opt, ast, target_params, sig, box_sig,
        stored, positional, &receivers, field_types, &failed);
    }

    ast_free_unattached(stored);
    ast_free_unattached(box_sig);
    ast_free_unattached(r_field);
  }

  subtype_temp_typeparam_leave();

  if(failed)
  {
    ast_free_unattached(receivers.outer);
    ast_free_unattached(receivers.apply);
    deferred_reify_free(method_def);
    ast_free_unattached(outside_args);

    if(outside_type != NULL)
    {
      ast_free_unattached(outside_type);
      ast_free_unattached(type);
    }

    ast_free_unattached(sig);
    ast_free_unattached(written_args);
    ast_free_unattached(field_types);
    return false;
  }

  // The lambda gets a type parameter of its own for it (bind_enclosing_this in
  // expr/lambda.c).
  unname_enclosing_this(sig, receivers.outer);
  unname_enclosing_this(field_types, receivers.outer);

  if(written_args != NULL)
    unname_enclosing_this(written_args, receivers.outer);

  ast_free_unattached(receivers.outer);
  ast_free_unattached(receivers.apply);

  // The deferred reification doesn't own the underlying AST so we can free it
  // safely.
  deferred_reify_free(method_def);

  size_t param_count = ast_childcount(target_params);
  size_t omitted_size = param_count * sizeof(partial_omitted_t);
  partial_omitted_t* omitted = NULL;

  if(param_count > 0)
    omitted = (partial_omitted_t*)ponyint_pool_alloc_size(omitted_size);

  ast_t* called = called_receiver_type(opt, lhs, receiver_type);
  bool ok = partial_omitted_args(opt, ast, lhs,
    (called != NULL) ? called : receiver_type, ast_name(method),
    (outside_args != NULL) ? outside_args : type_args, target_params,
    positional, omitted);

  if(called != receiver_type)
    ast_free_unattached(called);

  ast_free_unattached(outside_args);

  const char* recv_name = module_hygienic_id(t, opt);

  // Build lambda expression.
  ast_t* call_receiver = NULL;

  if(ok && (bare || (ast_id(receiver) == TK_TYPEREF)))
    ok = build_partial_call_receiver(&call_receiver, receiver_type, ast, method,
      opt);

  if(!ok)
  {
    if(outside_type != NULL)
    {
      ast_free_unattached(outside_type);
      ast_free_unattached(type);
    }

    ast_free_unattached(sig);
    ast_free_unattached(written_args);
    ast_free_unattached(field_types);

    if(omitted != NULL)
      ponyint_pool_free_size(omitted_size, omitted);

    return false;
  }

  if(call_receiver == NULL)
  {
    // `$0.f`
    BUILD_NO_DECL(call_receiver, ast,
      NODE(TK_DOT,
        NODE(TK_REFERENCE, ID(recv_name))
        TREE(method)));

    // An error in the lambda about its receiver points to the original one.
    ast_setpos(ast_child(call_receiver), ast_source(receiver),
      ast_line(receiver), ast_pos(receiver));
  }

  ast_t* captures = ast_from(receiver, TK_NONE);

  // Whether a call to the lambda can use each parameter's name. It can't when
  // the receiver's methods don't agree on the name. This reads the arguments,
  // so it comes before they move into the captures.
  size_t agree_size = param_count * sizeof(bool);
  bool* agree = NULL;

  if(param_count > 0)
  {
    agree = (bool*)ponyint_pool_alloc_size(agree_size);
    ast_t* param = ast_child(target_params);

    for(size_t i = 0; i < param_count; i++)
    {
      agree[i] = methods_agree_on_param(methods, ast_name(ast_child(param)), i);
      param = ast_sibling(param);
    }
  }

  // Lambda parameters and call arguments follow parameter order. Captures
  // follow evaluation order: bound arguments in written order (via
  // TK_ARGORDER when reordered), then the receiver.
  size_t slots_size = param_count * sizeof(ast_t*);
  bool has_arg_order = (ast_id(namedargs) == TK_ARGORDER);
  pony_assert(has_arg_order || (ast_id(namedargs) == TK_NONE));
  ast_t** arg_slots = NULL;
  ast_t** param_slots = NULL;
  const char** name_slots = NULL;
  size_t names_size = param_count * sizeof(const char*);
  size_t bound_count = 0;

  if(has_arg_order)
  {
    pony_assert(param_count > 0);
    arg_slots = (ast_t**)ponyint_pool_alloc_size(slots_size);
    param_slots = (ast_t**)ponyint_pool_alloc_size(slots_size);
    name_slots = (const char**)ponyint_pool_alloc_size(names_size);
  }

  ast_t* target_param = ast_child(target_params);
  ast_t* sig_param = ast_child(ast_childidx(sig, 2));
  ast_t* lambda_params = ast_from(target_params, TK_NONE);
  ast_t* lambda_call_args = ast_from(positional, TK_NONE);
  ast_t* given_arg = ast_child(positional);
  size_t slot_idx = 0;

  while(given_arg != NULL)
  {
    pony_assert(target_param != NULL);
    ast_t* next_arg = ast_sibling(given_arg);
    const char* target_p_name = ast_name(ast_child(target_param));

    if(has_arg_order)
    {
      arg_slots[slot_idx] = given_arg;
      param_slots[slot_idx] = target_param;
    }

    if(ast_id(given_arg) == TK_NONE)
    {
      // This argument is not supplied already, must be a lambda parameter.
      // Like `b` in example above.
      // Build a new TK_PARAM node rather than copying the target one,
      // since the target has already been processed to expr pass, and we need
      // a clean one.
      AST_GET_CHILDREN(target_param, target_p_id, target_p_type, p_default);
      ast_t* p_type = ast_childidx(sig_param, 1);
      ast_t* p_id = ast_dup(target_p_id);

      if(!agree[slot_idx])
      {
        ast_set_name(p_id, module_hygienic_id(t, opt), opt->strtab);
        ast_set_nice_name(p_id, ast_nice_name(target_p_id), opt->strtab);
        target_p_name = ast_name(p_id);
      }

      partial_omitted_t* o = &omitted[slot_idx];
      ast_t* lambda_default = partial_default(opt, p_default, o->kind, p_type);

      // An error that says that a call needs the argument points here.
      ast_t* lambda_param_at = (o->missing != NULL) ? o->missing : target_param;

      // Parameter: `b: B = omitted`
      BUILD(lambda_param, lambda_param_at,
        NODE(TK_PARAM,
          TREE(p_id)
          TREE(sanitise_type(p_type, opt))
          TREE(lambda_default)));

      ast_append(lambda_params, lambda_param);
      ast_setid(lambda_params, TK_PARAMS);

      // Argument: `consume b`
      BUILD(target_arg, lambda_param,
        NODE(TK_SEQ,
          NODE(TK_CONSUME,
            NONE
            NODE(TK_REFERENCE, ID(target_p_name)))));

      // A later call can pass the omitted parameter by name.
      mark_parameters(opt, target_arg, methods, slot_idx);
      ast_append(lambda_call_args, target_arg);
      ast_setid(lambda_call_args, TK_POSITIONALARGS);
    }
    else
    {
      // A field with the parameter's name could be read and assigned through
      // the result, as in `f.a`.
      const char* field_name = module_hygienic_id(t, opt);

      // When not reordered, parameter order is written order; capture now.
      bound_count++;
      if(has_arg_order)
        name_slots[slot_idx] = field_name;
      else
        append_partial_capture(opt, captures, target_param,
          ast_childidx(field_types, slot_idx), field_name, given_arg);

      // Argument: `$1`
      BUILD(target_arg, given_arg,
        NODE(TK_SEQ,
          NODE(TK_REFERENCE,
            NICE_ID(field_name, ast_nice_name(ast_child(target_param))))));

      ast_t* label = argument_name(given_arg);

      if(label != NULL)
      {
        mark_argument(opt, target_arg, ast_name(label), label);
        mark_parameters(opt, target_arg, methods, slot_idx);
      }

      ast_append(lambda_call_args, target_arg);
      ast_setid(lambda_call_args, TK_POSITIONALARGS);
    }

    given_arg = next_arg;
    target_param = ast_sibling(target_param);
    sig_param = ast_sibling(sig_param);
    slot_idx++;
  }

  pony_assert(target_param == NULL);

  if(agree != NULL)
    ponyint_pool_free_size(agree_size, agree);

  if(omitted != NULL)
    ponyint_pool_free_size(omitted_size, omitted);

  if(has_arg_order)
  {
    size_t captured_count = 0;

    for(ast_t* ord = ast_child(namedargs); ord != NULL; ord = ast_sibling(ord))
    {
      size_t idx = (size_t)ast_int(ord)->low;
      pony_assert(idx < param_count);
      pony_assert(arg_slots[idx] != NULL);
      pony_assert(ast_id(arg_slots[idx]) != TK_NONE);
      append_partial_capture(opt, captures, param_slots[idx],
        ast_childidx(field_types, idx), name_slots[idx], arg_slots[idx]);
      arg_slots[idx] = NULL;
      captured_count++;
    }

    pony_assert(captured_count == bound_count);
    ponyint_pool_free_size(slots_size, arg_slots);
    ponyint_pool_free_size(slots_size, param_slots);
    ponyint_pool_free_size(names_size, (void*)name_slots);
  }

  bool consumable = false;

  if(!bare && (ast_id(receiver) != TK_TYPEREF))
  {
    ast_t* consumed = consumed_value_type(opt, receiver, NULL);
    consumable = consumed != NULL;
    ast_free_unattached(consumed);

    // Capture `$0 = recv` after bound arguments so bound arguments run before
    // the receiver.
    ast_take(receiver);
    BUILD(recv_capture, receiver,
      NODE(TK_LAMBDACAPTURE,
        ID(recv_name)
        NONE  // Infer type.
        TREE(receiver)));
    ast_append(captures, recv_capture);
    ast_setid(captures, TK_LAMBDACAPTURES);
  }

  if(type_args != NULL)
  {
    // The partial call has type args, add them to the actual call in apply().
    // `$0.f[T2]`
    type_args = sanitise_type((written_args != NULL) ? written_args : type_args,
      opt);

    BUILD(qualified, type_args,
      NODE(TK_QUALIFY,
        TREE(call_receiver)
        TREE(type_args)));
    call_receiver = qualified;
  }

  // A `this` that is written in the partial application isn't the lambda's.
  mark_enclosing_this(call_receiver);

  // `$0.f[T2]($1, consume b)`
  BUILD(call, ast,
    NODE(TK_CALL,
      TREE(call_receiver)
      TREE(lambda_call_args)
      NONE  // Named args.
      NODE(can_error)));

  if(consumable)
    ast_add_internal_annotation(call, CONSUMABLE_RECEIVER_ANNOTATION,
      opt->strtab);

  ast_t* lambda = NULL;
  BUILD_NO_DECL(lambda, ast,
    NODE((bare ? TK_BARELAMBDA : TK_LAMBDA),
      NODE(apply_cap)
      NONE  // Lambda function name.
      NONE  // Lambda type params.
      TREE(lambda_params)
      TREE(captures)
      TREE(sanitise_type(ast_childidx(sig, 3), opt))
      NODE(can_error)
      NODE(TK_SEQ, TREE(call))
      NONE)); // Lambda reference capability.

  ast_free_unattached(sig);
  ast_free_unattached(written_args);
  ast_free_unattached(field_types);

  if(outside_type != NULL)
  {
    ast_free_unattached(outside_type);
    ast_free_unattached(type);
  }

  ast_add_internal_annotation(lambda, PARTIAL_APP_ANNOTATION, opt->strtab);

  // Need to preserve various lambda children.
  ast_setflag(ast_childidx(lambda, 2), AST_FLAG_PRESERVE); // Type params.
  ast_setflag(ast_childidx(lambda, 3), AST_FLAG_PRESERVE); // Parameters.
  ast_setflag(ast_childidx(lambda, 5), AST_FLAG_PRESERVE); // Return type.
  ast_setflag(ast_childidx(lambda, 7), AST_FLAG_PRESERVE); // Body.

  if(bare && (ast_id(receiver) != TK_TYPEREF))
  {
    // A bare lambda cannot capture a receiver. Sequence a non-typeref
    // receiver before the lambda so its side effects and errors still run.
    ast_take(receiver);
    REPLACE(astp,
      NODE(TK_SEQ,
        TREE(receiver)
        TREE(lambda)));
  } else {
    ast_replace(astp, lambda);
  }

  // Catch up to this pass.
  return ast_passes_subtree(astp, opt, PASS_EXPR);
}

// Sugar for partial application, which we convert to a lambda.
static bool partial_application(pass_opt_t* opt, ast_t** astp)
{
  // The syntax pass rejects a `?` on a partial application.
  pony_assert(ast_id(ast_childidx(*astp, 3)) != TK_QUESTION);

  astlist_t* methods = NULL;
  bool ok = method_application(opt, *astp, &methods) &&
    build_partial_application(opt, astp, methods);
  astlist_free(methods);
  return ok;
}

// Whether `receiver` is a local variable, a parameter or `this`, or a chain on
// one. A chained method can't move the object out of those.
static bool chain_receiver_stays_unaliased(pass_opt_t* opt, ast_t* receiver)
{
  receiver = unwrap_single_seq_expr(receiver);

  while((receiver != NULL) && (ast_id(receiver) == TK_CALL) &&
    (chain_receiver(receiver) != NULL))
    receiver = unwrap_single_seq_expr(chain_receiver(receiver));

  // The arguments run before the receiver is read, so they can't change what
  // the chain gives.
  return receiver_stays_unaliased(opt, receiver, NULL);
}

// The checks of a chain's arguments that decide the type of the chain: whether
// they're safe to write into an iso, into a trn, and into the receiver.
enum
{
  CHAIN_ARGS_ISO,
  CHAIN_ARGS_TRN,
  CHAIN_ARGS_RECEIVER,
  CHAIN_ARGS_COUNT
};

// Whether the arguments of a chain pass the check `index`, which is `check`
// with `context`, as in args_type_safe. If ponyc can't tell, they pass if the
// bit for `index` is set in `if_undecided`. `undecided` has an element for each
// check, or is NULL. This sets the one for `index` to the first argument that
// ponyc can't tell about, unless it's already set.
static bool chain_args_safe(pass_opt_t* opt, ast_t* positional, size_t index,
  value_type_check_t check, ast_t* context, unsigned if_undecided,
  ast_t** undecided)
{
  guard_rel_t safe = args_type_safe(opt, positional, check, context, true,
    (undecided != NULL) ? &undecided[index] : NULL);
  return (safe == GUARD_REL_INDETERMINATE) ?
    ((if_undecided & (1u << index)) != 0) : (safe == GUARD_REL_YES);
}

// The type that a receiver of type `type` has after the `.>` call `ast`. Each
// member of a union chains by its own methods, unless the union is nested in an
// intersection, which chains as a whole. Returns NULL when a method is bare or
// the type has a capability that isn't allowed, and reports that if `report` is
// true. Also returns NULL when an alias can't be unfolded. `dispatch_this`
// caches the dispatched `this` capability for the whole receiver. `keep` is
// for the whole receiver too, except `unique`, which this sets for each
// member. `if_undecided` and `undecided` are as in chain_args_safe.
static ast_t* chain_receiver_type(pass_opt_t* opt, ast_t* ast, ast_t* type,
  dispatch_this_ref_t* dispatch_this, chain_keep_t keep, unsigned if_undecided,
  ast_t** undecided, bool report)
{
  AST_GET_CHILDREN(ast, lhs, positional);

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return NULL;

    ast_t* c_type = chain_receiver_type(opt, ast, unfolded, dispatch_this,
      keep, if_undecided, undecided, report);
    ast_free_unattached(unfolded);
    return c_type;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    ast_t* c_type = ast_from(type, TK_UNIONTYPE);

    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      ast_t* c_child = chain_receiver_type(opt, ast, child, dispatch_this,
        keep, if_undecided, undecided, report);

      if(c_child == NULL)
      {
        ast_free_unattached(c_type);
        return NULL;
      }

      ast_append(c_type, c_child);
    }

    return c_type;
  }

  ast_t* method = method_ref_unqualified(lhs);
  ast_t* typeargs = method_ref_typeargs(lhs);
  token_id caps[FUN_CAP_MAX];
  int count = lookup_method_caps(opt, method, type,
    ast_name(ast_childidx(method, 1)), typeargs, dispatch_this, caps);

  // The call's own lookup found a method. Without its capability, chain_type
  // would keep a type that the call can weaken.
  pony_assert(count > 0);

  for(int i = 0; i < count; i++)
  {
    if(caps[i] == TK_AT)
    {
      if(report)
        ast_error(opt->check.errors, ast, "a bare method cannot be chained");

      return NULL;
    }
  }

  keep.unique = chain_args_safe(opt, positional, CHAIN_ARGS_RECEIVER,
    safe_to_write_receiver, type, if_undecided, undecided);
  ast_t* c_type = chain_type(type, caps, count, keep, ast, opt);

  if((c_type != NULL) &&
    type_report_refused_cap(opt, report ? ast : NULL, c_type))
  {
    ast_free_unattached(c_type);
    return NULL;
  }

  return c_type;
}

// The type of the chain `ast` if its receiver has the type `r_type`. NULL is as
// for chain_receiver_type. `if_undecided` and `undecided` are as in
// chain_args_safe.
static ast_t* chain_type_for(pass_opt_t* opt, ast_t* ast, ast_t* r_type,
  unsigned if_undecided, ast_t** undecided, bool report)
{
  AST_GET_CHILDREN(ast, lhs, positional);

  // The method can only reach what the receiver was read from through one of
  // its arguments.
  bool stays = chain_receiver_stays_unaliased(opt, method_receiver(lhs));
  chain_keep_t keep =
  {
    false,
    stays || chain_args_safe(opt, positional, CHAIN_ARGS_ISO,
      safe_to_write_iso, NULL, if_undecided, undecided),
    stays || chain_args_safe(opt, positional, CHAIN_ARGS_TRN,
      safe_to_write_trn, NULL, if_undecided, undecided)
  };

  dispatch_this_ref_t dispatch_this = dispatch_this_ref_init(r_type, lhs);
  ast_t* res = chain_receiver_type(opt, ast, r_type, &dispatch_this, keep,
    if_undecided, undecided, report);
  dispatch_this_ref_destroy(&dispatch_this);
  return res;
}

// Whether the chain `ast` has the type `c_type` if the checks in `if_undecided`
// pass. The arguments are as in chain_type_for. If `type` isn't NULL, sets it
// to the type that the chain has then, and the caller frees it unless it's
// `r_type`.
static bool chain_keeps_type(pass_opt_t* opt, ast_t* ast, ast_t* r_type,
  ast_t* c_type, unsigned if_undecided, ast_t** type)
{
  ast_t* other = chain_type_for(opt, ast, r_type, if_undecided, NULL, false);
  bool same = (other != NULL) && is_eqtype_exact(other, c_type, NULL, opt);

  if(type != NULL)
    *type = other;
  else if(other != r_type)
    ast_free_unattached(other);

  return same;
}

// Checks that the type `c_type` of the chain `ast`, whose receiver has the type
// `r_type`, doesn't depend on a check that ponyc can't tell about. `c_type` is
// the type if all of those fail, and `undecided` is from chain_args_safe.
static bool check_chain_decided(pass_opt_t* opt, ast_t* ast, ast_t* r_type,
  ast_t* c_type, ast_t** undecided)
{
  unsigned all = 0;

  for(size_t i = 0; i < CHAIN_ARGS_COUNT; i++)
  {
    if(undecided[i] != NULL)
      all |= 1u << i;
  }

  ast_t* if_safe = NULL;

  if((all == 0) ||
    chain_keeps_type(opt, ast, r_type, c_type, all, &if_safe))
  {
    if(if_safe != r_type)
      ast_free_unattached(if_safe);

    return true;
  }

  // Let one more check pass each time. The first one that changes the type is
  // the one to report, because the ones before it don't matter.
  ast_t* arg = NULL;
  unsigned passing = 0;

  for(size_t i = 0; i < CHAIN_ARGS_COUNT; i++)
  {
    if(undecided[i] == NULL)
      continue;

    arg = undecided[i];
    passing |= 1u << i;

    if((passing == all) ||
      !chain_keeps_type(opt, ast, r_type, c_type, passing, NULL))
      break;
  }

  errorframe_t frame = NULL;
  ast_error_frame(&frame, ast, "ponyc can't tell which type this chain has");
  undecided_store_frame(&frame, arg, ast_type(arg), r_type, opt);

  if(if_safe != NULL)
    ast_error_frame(&frame, ast, "the type of the chain is %s if each argument "
      "is safe to store in the receiver, and %s otherwise",
      ast_print_type(if_safe, opt->strtab),
      ast_print_type(c_type, opt->strtab));

  ast_free_unattached(viewpoint_alias_value_note(&frame, c_type, opt));
  errorframe_report(&frame, opt->check.errors);

  if(if_safe != r_type)
    ast_free_unattached(if_safe);

  return false;
}

ast_t* consumed_chain_type(pass_opt_t* opt, ast_t* call)
{
  ast_t* receiver = chain_receiver(call);
  ast_t* consumed = (receiver != NULL) ?
    consumed_value_type(opt, receiver, NULL) : NULL;

  if(consumed == NULL)
    return NULL;

  ast_t* type = chain_type_for(opt, call, consumed, 0, NULL, false);

  if(type != consumed)
    ast_free_unattached(consumed);

  return type;
}

static bool method_chain(pass_opt_t* opt, ast_t* ast)
{
  if(!method_application(opt, ast, NULL))
    return false;

  AST_GET_CHILDREN(ast, lhs, positional, namedargs, question);

  ast_t* type = ast_type(lhs);
  if(ast_id(ast_child(type)) == TK_AT)
  {
    ast_error(opt->check.errors, ast, "a bare method cannot be chained");
    return false;
  }

  ast_t* r_type = method_receiver_type(lhs);

  ast_t* noalloc_r_type = NULL;
  if((ast_id(lhs) == TK_FUNCHAIN) || (ast_id(lhs) == TK_BECHAIN))
    noalloc_r_type = r_type;

  if(!check_noalloc_method_call(opt, ast, lhs, noalloc_r_type))
    return false;

  if((ast_id(lhs) == TK_FUNCHAIN) &&
    (!check_receiver_cap(opt, ast) || !check_nonsendable_recover(opt, ast)))
    return false;

  ast_t* undecided[CHAIN_ARGS_COUNT] = {NULL};
  ast_t* c_type = chain_type_for(opt, ast, r_type, 0, undecided, true);

  if(c_type == NULL)
    return false;

  if(!check_chain_decided(opt, ast, r_type, c_type, undecided))
  {
    if(c_type != r_type)
      ast_free_unattached(c_type);

    return false;
  }

  ast_t* r_val = recover_outer_value(opt, ast, c_type);
  ast_settype(ast, r_val);

  if(ast_id(r_val) == TK_ERRORTYPE)
    return false;

  AST_GET_CHILDREN(type, cap, typeparams, params, result);
  coerce_tuple_args(opt, params, positional);

  return true;
}

// Return the TYPEREF that a constructor call is rooted at, or NULL. Set the
// method, separator, method_typeargs, strict and partial_app fields of names.
static ast_t* constructor_path_typeref(ast_t* lhs, infer_names_t* names)
{
  names->method = "create";
  names->separator = NULL;
  names->method_typeargs = false;
  names->strict = false;
  names->partial_app = false;

  if(ast_id(lhs) == TK_TYPEREF)
    return lhs;

  if(ast_id(lhs) == TK_QUALIFY)
  {
    names->method_typeargs = true;
    lhs = ast_child(lhs);
  }

  token_id lid = ast_id(lhs);

  if(lid != TK_DOT && lid != TK_TILDE)
    return NULL;

  ast_t* receiver = ast_child(lhs);

  if(ast_id(receiver) != TK_TYPEREF)
    return NULL;

  ast_t* name_node = ast_sibling(receiver);

  if((name_node == NULL) || (ast_id(name_node) != TK_ID))
    return NULL;

  names->method = ast_name(name_node);
  names->separator = (lid == TK_DOT) ? "." : "~";
  names->strict = lid == TK_TILDE;
  names->partial_app = names->strict;
  return receiver;
}

ast_t* constructor_path_member(pass_opt_t* opt, ast_t* lhs, ast_t** out_def)
{
  infer_names_t names = {0};
  ast_t* typeref = constructor_path_typeref(lhs, &names);

  if(typeref == NULL)
    return NULL;

  ast_t* def = (ast_t*)ast_data(typeref);

  if(def == NULL)
    return NULL;

  switch(ast_id(def))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      break;

    default:
      return NULL;
  }

  AST_GET_CHILDREN(typeref, package, owner);

  if(!lookup_check_private_type(opt, NULL, def, ast_name(owner), false))
    return NULL;

  const char* method_name = stringtab(opt->strtab, names.method);
  ast_t* member = lookup_member_def(def, method_name);

  if(member == NULL)
    return NULL;

  if(ast_id(lhs) == TK_TYPEREF)
  {
    if(ast_id(member) != TK_NEW)
      return NULL;

    if(ast_id(ast_childidx(member, 3)) == TK_NONE)
    {
      const char* apply_name = stringtab(opt->strtab, "apply");
      member = lookup_member_def(def, apply_name);

      if((member == NULL) ||
        ((ast_id(member) != TK_FUN) && (ast_id(member) != TK_BE)))
        return NULL;

      method_name = apply_name;
    }
  }
  else
  {
    switch(ast_id(member))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
        break;

      default:
        return NULL;
    }
  }

  if(!lookup_check_private_method(opt, NULL, def, method_name, false))
    return NULL;

  if(out_def != NULL)
    *out_def = def;

  return member;
}

// Call after an error for a constructor call is reported. Give the call the
// error type, so that expr_call doesn't check its arguments again. When default
// type arguments can't supply every type parameter, also give the TYPEREF the
// error type, so that expr_typeref doesn't report "not enough type arguments".
static ast_result_t constructor_path_failed(pass_opt_t* opt, ast_t* ast,
  ast_t* typeref, ast_t* typeparams)
{
  ast_settype(ast, ast_from(ast, TK_ERRORTYPE));

  if(!defaults_supply_all_typeargs(typeparams, opt))
    ast_settype(typeref, ast_from(typeref, TK_ERRORTYPE));

  return AST_ERROR;
}

void call_arg_order_init(call_arg_order_t* out, ast_t* params,
  ast_t* positional, ast_t* namedargs)
{
  out->count = 0;
  out->order_count = 0;
  out->param_nodes = NULL;
  out->arg_nodes = NULL;
  out->order = NULL;

  pony_assert((namedargs == NULL) || (ast_id(namedargs) == TK_NONE) ||
    (ast_id(namedargs) == TK_ARGORDER));

  size_t arg_count = ast_childcount(positional);
  size_t count = arg_count;

  if(params != NULL)
  {
    size_t param_count = ast_childcount(params);
    if(param_count < count)
      count = param_count;
  }

  if(count == 0)
    return;

  out->count = count;
  out->arg_nodes = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));

  if(params != NULL)
  {
    out->param_nodes =
      (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
    ast_t* param = ast_child(params);

    for(size_t i = 0; i < count; i++, param = ast_sibling(param))
      out->param_nodes[i] = param;
  }

  ast_t* arg = ast_child(positional);

  for(size_t i = 0; i < count; i++, arg = ast_sibling(arg))
    out->arg_nodes[i] = arg;

  bool has_order = (namedargs != NULL) && (ast_id(namedargs) == TK_ARGORDER);
  size_t order_count = has_order ? ast_childcount(namedargs) : count;
  out->order_count = order_count;

  if(order_count == 0)
    return;

  out->order = (size_t*)ponyint_pool_alloc_size(order_count * sizeof(size_t));

  if(has_order)
  {
    size_t k = 0;

    for(ast_t* ord = ast_child(namedargs); ord != NULL;
      ord = ast_sibling(ord), k++)
    {
      size_t idx = (size_t)ast_int(ord)->low;
      pony_assert(idx < count);
      out->order[k] = idx;
    }
  }
  else
  {
    for(size_t k = 0; k < order_count; k++)
      out->order[k] = k;
  }
}

void call_arg_order_free(call_arg_order_t* order)
{
  if(order->order != NULL)
    ponyint_pool_free_size(order->order_count * sizeof(size_t), order->order);

  if(order->arg_nodes != NULL)
    ponyint_pool_free_size(order->count * sizeof(ast_t*), order->arg_nodes);

  if(order->param_nodes != NULL)
    ponyint_pool_free_size(order->count * sizeof(ast_t*), order->param_nodes);
}

static ast_result_t visit_args_for_infer(pass_opt_t* opt, ast_t* params,
  ast_t* positional, ast_t* namedargs, ast_t* typeparams,
  ast_t* other_typeparams, bool check_thistype)
{
  bool named_left = (namedargs != NULL) && (ast_id(namedargs) == TK_NAMEDARGS);
  call_arg_order_t ao;
  call_arg_order_init(&ao, params, positional, named_left ? NULL : namedargs);

  ast_result_t res = AST_OK;
  bool skipped_any = false;

  for(size_t step = 0; step < ao.order_count; step++)
  {
    size_t idx = ao.order[step];

    if(ast_id(ao.arg_nodes[idx]) == TK_NONE)
      continue;

    ast_t* p_type = ast_childidx(ao.param_nodes[idx], 1);
    bool skip = false;

    if(infer_needs_antecedent_type(ao.arg_nodes[idx]))
    {
      if(type_mentions_typeparams(p_type, typeparams) ||
        ((other_typeparams != NULL) &&
          type_mentions_typeparams(p_type, other_typeparams)) ||
        (check_thistype && type_contains_thistype(p_type)))
        skip = true;
    }

    if(skip)
    {
      skipped_any = true;
      continue;
    }

    if(skipped_any && has_this_that_may_become_complete(opt, ao.arg_nodes[idx]))
    {
      if(!infer_visit_earlier_args_before_type(opt, &ao, step))
      {
        res = AST_FATAL;
        break;
      }

      bool used_for_infer = infer_uses_arg(p_type, typeparams) ||
        ((other_typeparams != NULL) &&
          infer_uses_arg(p_type, other_typeparams));

      if(!used_for_infer &&
        has_this_that_may_become_complete(opt, ao.arg_nodes[idx]))
      {
        if(!ast_has_annotation(ao.arg_nodes[idx],
          DEFERRED_INFER_ARG_ANNOTATION, opt->strtab))
          ast_add_internal_annotation(ao.arg_nodes[idx],
            DEFERRED_INFER_ARG_ANNOTATION, opt->strtab);

        continue;
      }
    }

    if(!infer_flush_deferred_args(opt, &ao, step, ao.arg_nodes[idx]))
    {
      res = AST_FATAL;
      break;
    }

    ast_result_t ar = ast_visit(&ao.arg_nodes[idx], pass_pre_expr, pass_expr,
      opt, PASS_EXPR);

    if(ar == AST_FATAL)
    {
      res = AST_FATAL;
      break;
    }
  }

  if((res == AST_OK) && named_left)
  {
    for(ast_t* named = ast_child(namedargs); named != NULL;
      named = ast_sibling(named))
    {
      ast_t* value = ast_childidx(named, 1);

      if(infer_needs_antecedent_type(value))
        continue;

      if(!infer_flush_deferred_args(opt, &ao, ao.order_count, value))
      {
        res = AST_FATAL;
        break;
      }

      if(ast_visit(&value, pass_pre_expr, pass_expr, opt, PASS_EXPR) ==
        AST_FATAL)
      {
        res = AST_FATAL;
        break;
      }
    }
  }

  call_arg_order_free(&ao);
  return res;
}

static ast_result_t constructor_path_infer(pass_opt_t* opt, ast_t* ast,
  ast_t* typeref, infer_names_t* names)
{
  ast_t* typeargs = ast_childidx(typeref, 2);

  if(ast_id(typeargs) != TK_NONE)
    return AST_OK;

  ast_t* def = (ast_t*)ast_data(typeref);

  if(def == NULL)
    return AST_OK;

  switch(ast_id(def))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      break;

    default:
      return AST_OK;
  }

  AST_GET_CHILDREN(typeref, package, owner);

  if(!lookup_check_private_type(opt, NULL, def, ast_name(owner), false))
    return AST_OK;

  ast_t* class_typeparams = ast_childidx(def, 1);

  if(ast_id(class_typeparams) != TK_TYPEPARAMS)
    return AST_OK;

  ast_t* member = lookup_member_def(def, stringtab(opt->strtab, names->method));

  if(member == NULL || ast_id(member) != TK_NEW)
    return AST_OK;

  ast_t* access = ast_parent(typeref);

  if(!lookup_check_private_method(opt, access, def, names->method, true))
  {
    pony_assert((ast_id(access) == TK_DOT) || (ast_id(access) == TK_TILDE));
    ast_settype(typeref, ast_from(typeref, TK_ERRORTYPE));
    ast_settype(access, ast_from(access, TK_ERRORTYPE));
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return AST_ERROR;
  }

  ast_t* method_typeparams = ast_childidx(member, 2);
  ast_t* params = ast_childidx(member, 3);

  if(ast_id(params) == TK_NONE || ast_childcount(params) == 0)
    return AST_OK;

  if(!has_bindable_param(params, class_typeparams))
    return AST_OK;

  ast_t* positional = ast_childidx(ast, 1);
  ast_t* namedargs = ast_childidx(ast, 2);

  if(!normalise_args(opt, params, positional, namedargs))
    return constructor_path_failed(opt, ast, typeref, class_typeparams);

  ast_t* other_tp = (ast_id(method_typeparams) == TK_TYPEPARAMS)
    ? method_typeparams : NULL;

  if(visit_args_for_infer(opt, params, positional, namedargs, class_typeparams,
    other_tp, true) == AST_FATAL)
    return AST_FATAL;

  positional = ast_childidx(ast, 1);
  namedargs = ast_childidx(ast, 2);
  names->method_typeargs = names->method_typeargs && (other_tp != NULL);

  names->package =
    (ast_id(package) != TK_NONE) ? ast_name(ast_child(package)) : NULL;
  names->owner = ast_name(owner);

  ast_t* inferred = infer_typeargs(opt, class_typeparams, other_tp, params,
    positional, namedargs, typeref, names, true, NULL);

  if(inferred == NULL)
    return constructor_path_failed(opt, ast, typeref, class_typeparams);

  // expr_typeref checks the constraints, as for type arguments that a program
  // writes.
  ast_replace(&typeargs, inferred);
  ast_setdata(inferred, (void*)class_typeparams);

  ast_t* ta_child = ast_child(inferred);
  while(ta_child != NULL)
  {
    ast_pass_record(ta_child, PASS_EXPR);
    ta_child = ast_sibling(ta_child);
  }
  ast_pass_record(inferred, PASS_EXPR);

  return AST_OK;
}

static bool has_own_type(pass_opt_t* opt, ast_t* expr);

static bool branch_has_own_type(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* ctx)
{
  (void)narrowing_store;
  (void)ctx;

  return ast_checkflag(branch, AST_FLAG_JUMPS_AWAY) ||
    has_own_type(opt, branch);
}

// has_own_type for the receiver of a call or of an element read. Only the array
// in `[...].values()` gets a type from the parameter there.
static bool receiver_has_own_type(pass_opt_t* opt, ast_t* expr)
{
  switch(ast_id(expr))
  {
    case TK_ARRAY:
      return !is_receiver_of_values(expr);

    case TK_TUPLE:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
      return true;

    case TK_SEQ:
      return receiver_has_own_type(opt, ast_childlast(expr));

    default:
      return has_own_type(opt, expr);
  }
}

// Whether `expr`, an expression without a type yet, gets a type that
// args_type_safe can rely on without depending on the parameter that its
// context expects. False when that isn't certain. An expression that uses
// antecedent_type (pass/expr.c) can't be here, except a control-flow
// expression. Its type can depend on the parameter (control_value_type_ok,
// control_retype_to_fit), but args_type_safe checks the type that its branches
// form without the parameter (value_type_safe without a target). With any other
// expression whose type depends on the parameter, a named argument can go to
// the wrong parameter without an error.
static bool has_own_type(pass_opt_t* opt, ast_t* expr)
{
  switch(ast_id(expr))
  {
    case TK_TYPEREF:
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
    case TK_THIS:
    case TK_STRING:
    case TK_TRUE:
    case TK_FALSE:
    case TK_AS:
    case TK_ASSIGN:
    case TK_FFICALL:
    case TK_OBJECT:
      return true;

    // The arguments of a call don't matter: only the parameters of the method
    // that it runs can change their types.
    case TK_CALL:
    case TK_DOT:
    case TK_CHAIN:
    case TK_QUALIFY:
      return receiver_has_own_type(opt, ast_child(expr));

    case TK_CONSUME:
    case TK_RECOVER:
      return has_own_type(opt, ast_childidx(expr, 1));

    case TK_SEQ:
      return has_own_type(opt, ast_childlast(expr));

    case TK_IF:
    case TK_IFDEF:
    case TK_IFTYPE_SET:
    case TK_MATCH:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    case TK_DISPOSING_BLOCK:
    case TK_WHILE:
    case TK_REPEAT:
      return for_each_control_branch(opt, expr, branch_has_own_type, NULL);

    default:
      return false;
  }
}

static void mark_own_type(pass_opt_t* opt, ast_t* arg)
{
  if(has_own_type(opt, arg) &&
    !ast_has_annotation(arg, OWN_TYPE_ANNOTATION, opt->strtab))
    ast_add_internal_annotation(arg, OWN_TYPE_ANNOTATION, opt->strtab);
}

// Marks the arguments of `call` that has_own_type is true for. An argument must
// have no type yet, or have been through mark_own_type before it got one. Only
// a call that can run more than one method needs the marks: one that uses a
// name, a partial application, or one whose arguments can rule out a member.
static void mark_args_with_own_type(pass_opt_t* opt, ast_t* call)
{
  AST_GET_CHILDREN(call, lhs, positional, namedargs);
  ast_t* r_type = ast_type(lhs);
  bool partial = false;

  switch(ast_id(lhs))
  {
    case TK_NEWAPP:
    case TK_BEAPP:
    case TK_FUNAPP:
      partial = true;
      r_type = method_receiver_type(lhs);
      break;

    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_BEREF:
    case TK_BECHAIN:
    case TK_FUNREF:
    case TK_FUNCHAIN:
      r_type = method_receiver_type(lhs);
      break;

    // A call on a value runs its apply method.
    default: {}
  }

  if((r_type == NULL) || (ast_id(r_type) == TK_NOMINAL))
    return;

  if(!partial && (ast_id(namedargs) == TK_NONE) &&
    !args_can_drop_members(opt, r_type))
    return;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
    mark_own_type(opt, arg);

  if(ast_id(namedargs) == TK_NAMEDARGS)
  {
    for(ast_t* named = ast_child(namedargs); named != NULL;
      named = ast_sibling(named))
      mark_own_type(opt, ast_childidx(named, 1));
  }
}

#define PRE_VISITED_PARTIAL_APP_ANNOTATION "ponyint_pre_visited_partial_app"

static bool visit_call_args_in_order(pass_opt_t* opt, ast_t* call)
{
  AST_GET_CHILDREN(call, lhs, positional, namedargs);
  (void)lhs;

  if(ast_id(namedargs) == TK_ARGORDER)
  {
    call_arg_order_t ao;
    call_arg_order_init(&ao, NULL, positional, namedargs);

    bool ok = true;

    for(size_t step = 0; step < ao.order_count; step++)
    {
      size_t i = ao.order[step];

      if((ast_id(ao.arg_nodes[i]) != TK_NONE) &&
        (ast_visit(&ao.arg_nodes[i], pass_pre_expr, pass_expr, opt,
          PASS_EXPR) == AST_FATAL))
      {
        ok = false;
        break;
      }
    }

    call_arg_order_free(&ao);
    return ok;
  }

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if((ast_id(arg) != TK_NONE) &&
      (ast_visit(&arg, pass_pre_expr, pass_expr, opt, PASS_EXPR) == AST_FATAL))
      return false;
  }

  if(ast_id(namedargs) == TK_NAMEDARGS)
  {
    for(ast_t* named = ast_child(namedargs); named != NULL;
      named = ast_sibling(named))
    {
      ast_t* arg = ast_childidx(named, 1);

      if((arg != NULL) && (ast_id(arg) != TK_NONE) &&
        (ast_visit(&arg, pass_pre_expr, pass_expr, opt, PASS_EXPR) ==
          AST_FATAL))
        return false;
    }
  }

  return true;
}

bool call_is_partial_app(pass_opt_t* opt, ast_t* node)
{
  if(ast_id(node) != TK_CALL)
    return false;

  // A failed pre-visit can rewrite `TK_TILDE` to a non-app callee node.
  if(ast_has_annotation(node, PRE_VISITED_PARTIAL_APP_ANNOTATION, opt->strtab))
    return true;

  ast_t* callee = ast_child(node);

  if(ast_id(callee) == TK_QUALIFY)
    callee = ast_child(callee);

  switch(ast_id(callee))
  {
    case TK_TILDE:
    case TK_FUNAPP:
    case TK_NEWAPP:
    case TK_BEAPP:
      return true;

    default:
      return false;
  }
}

bool call_pre_visit_partial_app(pass_opt_t* opt, ast_t** node)
{
  pony_assert(call_is_partial_app(opt, *node));

  if(ast_has_annotation(*node, PRE_VISITED_PARTIAL_APP_ANNOTATION,
    opt->strtab))
    return true;

  ast_result_t pr = expr_pre_call(opt, node);

  if(pr == AST_FATAL)
    return false;

  if(pr == AST_ERROR)
  {
    ast_settype(*node, ast_from(*node, TK_ERRORTYPE));
    ast_t* lhs = ast_child(*node);

    if(!is_typecheck_error(ast_type(lhs)))
      ast_settype(lhs, ast_from(lhs, TK_ERRORTYPE));
  }

  ast_add_internal_annotation(*node, PRE_VISITED_PARTIAL_APP_ANNOTATION,
    opt->strtab);

  if((pr == AST_OK) && !visit_call_args_in_order(opt, *node))
    return false;

  return true;
}

static bool visit_arg_before_receiver(pass_opt_t* opt, ast_t** argp,
  bool* stopped)
{
  if(*stopped && !infer_should_visit_after_stop(opt, *argp))
    return true;

  mark_own_type(opt, *argp);
  bool arg_stopped = false;

  if(!infer_visit_before_type(opt, argp, &arg_stopped))
    return false;

  if(arg_stopped)
    *stopped = true;

  return true;
}

// Visits the arguments of `call` in evaluation order before typing the
// receiver, leaving parts that may take a type from a parameter for later.
// Returns false if the expr pass must stop.
static bool visit_args_before_receiver(pass_opt_t* opt, ast_t* call)
{
  AST_GET_CHILDREN(call, lhs, positional, namedargs);
  (void)lhs;
  bool stopped = false;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if(!visit_arg_before_receiver(opt, &arg, &stopped))
      return false;
  }

  if(ast_id(namedargs) == TK_NAMEDARGS)
  {
    for(ast_t* named = ast_child(namedargs); named != NULL;
      named = ast_sibling(named))
    {
      ast_t* arg = ast_childidx(named, 1);

      if(!visit_arg_before_receiver(opt, &arg, &stopped))
        return false;
    }
  }

  return true;
}

// Infers the type arguments of `ast`, a call whose method has a type, if the
// arguments can give them.
static ast_result_t infer_call_typeargs(pass_opt_t* opt, ast_t* ast,
  ast_t* lhs)
{
  ast_t* type = ast_type(lhs);

  if(type == NULL || ast_id(type) != TK_FUNTYPE)
    return AST_OK;

  ast_t* typeparams = ast_childidx(type, 1);

  if(ast_id(typeparams) != TK_TYPEPARAMS)
    return AST_OK;

  // Check that at least one parameter mentions a type parameter.
  ast_t* params = ast_childidx(type, 2);

  if(!call_infers_typeargs(opt, lhs))
    return AST_OK;

  // Normalise arguments.
  ast_t* positional = ast_childidx(ast, 1);
  ast_t* namedargs = ast_childidx(ast, 2);

  if(!place_args_to_infer(opt, ast, params))
  {
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return AST_ERROR;
  }

  if(visit_args_for_infer(opt, params, positional, namedargs, typeparams,
    NULL, false) == AST_FATAL)
    return AST_FATAL;

  // Re-read after the visits may have replaced it.
  lhs = ast_child(ast);
  ast_t* typeargs = infer_method_typeargs(opt, ast, true);

  if(typeargs == NULL)
  {
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return AST_ERROR;
  }

  // &lhs has a parent, so REPLACE updates the tree.
  if(!apply_typeargs(opt, &lhs, typeargs, ast_childidx(ast_type(lhs), 1)))
  {
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return AST_ERROR;
  }

  return AST_OK;
}

ast_result_t expr_pre_call(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;
  ast_t* lhs = ast_child(ast);

  if(ast_has_annotation(ast, PRE_VISITED_PARTIAL_APP_ANNOTATION, opt->strtab))
    return (((ast_type(ast) != NULL) && is_typecheck_error(ast_type(ast))) ||
      is_typecheck_error(ast_type(lhs))) ? AST_ERROR : AST_OK;

  // Constructor-path shapes: the LHS is rooted at an unqualified TYPEREF.
  infer_names_t ctor_names = {0};
  ast_t* typeref = constructor_path_typeref(lhs, &ctor_names);

  if(typeref != NULL)
  {
    ast_result_t cr = constructor_path_infer(opt, ast, typeref, &ctor_names);

    if(cr != AST_OK)
      return cr;
  }

  // The arguments run before the receiver, except those of an infix operator.
  if(!ast_has_annotation(ast, INFIX_BINOP_ANNOTATION, opt->strtab) &&
    (this_may_become_complete(opt, lhs, ast_childidx(ast, 1)) ||
    this_may_become_complete(opt, lhs, ast_childidx(ast, 2))) &&
    !visit_args_before_receiver(opt, ast))
    return AST_FATAL;

  // Type the LHS.
  ast_result_t r = ast_visit(&lhs, pass_pre_expr, pass_expr, opt, PASS_EXPR);

  // Re-read in case expr_dot/expr_tilde replaced the child.
  lhs = ast_child(ast);

  if(r == AST_FATAL)
    return AST_FATAL;

  if(r == AST_ERROR || is_typecheck_error(ast_type(lhs)))
    return AST_ERROR;

  mark_args_with_own_type(opt, ast);

  ast_result_t ir = infer_call_typeargs(opt, ast, lhs);

  if(ir != AST_OK)
    return ir;

  // If arguments were reordered into parameter order during normalisation,
  // visit any remaining arguments in written evaluation order before ast_visit
  // traverses `positional` in parameter order.
  if((ast_id(ast_childidx(ast, 2)) == TK_ARGORDER) &&
    !visit_call_args_in_order(opt, ast))
    return AST_FATAL;

  return AST_OK;
}

// If the call is an infix `+` whose right operand is only a string literal,
// return the literal. Otherwise return NULL.
static ast_t* infix_add_string_literal(pass_opt_t* opt, ast_t* call)
{
  if((ast_id(call) != TK_CALL) ||
    !ast_has_annotation(call, INFIX_BINOP_ANNOTATION, opt->strtab))
    return NULL;

  AST_GET_CHILDREN(call, method, positional);

  if(ast_id(method) != TK_FUNREF)
    return NULL;

  // A generic method has its type arguments here instead of its name.
  ast_t* name = ast_childidx(method, 1);

  if((ast_id(name) != TK_ID) ||
    (ast_name(name) != stringtab(opt->strtab, "add")) ||
    (ast_childcount(positional) != 1))
    return NULL;

  ast_t* arg = ast_child(positional);

  if((ast_id(arg) != TK_SEQ) || (ast_childcount(arg) != 1) ||
    (ast_id(ast_child(arg)) != TK_STRING))
    return NULL;

  return ast_child(arg);
}

// Whether this method reference to `add` always runs String.add and has its
// signature. On an intersection, `add` can have the signature from another type
// in the intersection.
static bool resolves_to_string_add(pass_opt_t* opt, ast_t* method,
  ast_t* string_type)
{
  ast_t* receiver_type = ast_type(ast_child(method));
  ast_t* type = called_receiver_type(opt, method, receiver_type);

  if(type == NULL)
    return false;

  bool same = false;

  if(is_subtype_ignore_cap(type, string_type, NULL, opt))
  {
    // Look up from the method reference. The lookup then skips the check of a
    // default argument that the call's own arguments replace.
    const char* name = stringtab(opt->strtab, "add");
    deferred_reification_t* string_add = lookup_try(opt, method, string_type,
      name, false);
    deferred_reification_t* resolved = lookup_try(opt, method, type, name,
      false);

    same = (string_add != NULL) && (resolved != NULL) &&
      (string_add->ast == resolved->ast);

    deferred_reify_free(string_add);
    deferred_reify_free(resolved);
  }

  if(type != receiver_type)
    ast_free_unattached(type);

  return same;
}

// Fold `x + "a" + "b"` to `x + "ab"` when `x + "a"` resolves to String.add.
static void fold_string_concat_chain(pass_opt_t* opt, ast_t** astp)
{
  ast_t* outer = *astp;
  ast_t* outer_literal = infix_add_string_literal(opt, outer);

  if(outer_literal == NULL)
    return;

  ast_t* inner = ast_child(ast_child(outer));
  ast_t* inner_literal = infix_add_string_literal(opt, inner);

  if(inner_literal == NULL)
    return;

  // The result of String.add is a String, so this covers the outer call too.
  if(!resolves_to_string_add(opt, ast_child(inner), ast_type(inner_literal)))
    return;

  ast_set_name_concat(inner_literal, inner_literal, outer_literal,
    opt->strtab);

  // ast_replace copies a node that has a parent. References to definitions in
  // the original would then point at freed memory.
  ast_take(inner);
  ast_replace(astp, inner);
}

bool expr_call(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;

  if(!literal_call(ast, opt))
    return false;

  // Type already set by literal handler. Check for infertype, which is a
  // marker for typechecking default arguments.
  ast_t* type = ast_type(ast);

  if((type != NULL) && (ast_id(type) != TK_INFERTYPE))
    return true;

  AST_GET_CHILDREN(ast, lhs, positional, namedargs, question);

  switch(ast_id(lhs))
  {
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_BEREF:
      return method_call(opt, ast);

    case TK_FUNREF:
      if(!method_call(opt, ast))
        return false;

      fold_string_concat_chain(opt, astp);
      return true;

    case TK_NEWAPP:
    case TK_BEAPP:
    case TK_FUNAPP:
      return partial_application(opt, astp);

    case TK_BECHAIN:
    case TK_FUNCHAIN:
      return method_chain(opt, ast);

    default: {}
  }

  return insert_apply(opt, astp);
}

static ast_t* find_param_ref(ast_t* ast, ast_t* param)
{
  if((ast_id(ast) == TK_PARAMREF) && (ast_data(ast) == param))
    return ast;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* ref = find_param_ref(child, param);

    if(ref != NULL)
      return ref;
  }

  return NULL;
}

ast_t* passed_on_arg(ast_t* method, ast_t* param)
{
  ast_t* arg = find_param_ref(ast_childidx(method, 7), param);
  pony_assert(arg != NULL);

  while(ast_id(ast_parent(arg)) != TK_POSITIONALARGS)
    arg = ast_parent(arg);

  return arg;
}

ast_t* omitting_method_ast(ast_t* method, size_t count, const size_t* present)
{
  // The references to the parameters have to point into the copy. Codegen finds
  // the index of a parameter from them.
  ast_t* copy = ast_dup_closed(method);
  ast_t* param = ast_child(ast_childidx(copy, 3));
  size_t next = 0;

  for(size_t i = 0; param != NULL; i++)
  {
    ast_t* following = ast_sibling(param);

    if((next < count) && (present[next] == i))
    {
      next++;
    } else {
      pony_assert(is_passed_on_default(ast_childidx(param, 2)));
      ast_t* arg = passed_on_arg(copy, param);
      ast_replace(&arg, ast_from(arg, TK_OMITTEDARG));
      ast_remove(param);
    }

    param = following;
  }

  pony_assert(next == count);

  // The check of `method` can have found that its body doesn't send a message.
  // A default argument that the copy leaves to its call can.
  ast_setmightsend(ast_childidx(copy, 7));
  ast_set_scope(copy, ast_childidx(method_entity(method), 4));
  return copy;
}
