#include "expr.h"
#include "flatten.h"
#include "traits.h"
#include "../pkg/ifdef.h"
#include "../pkg/program.h"
#include "../expr/literal.h"
#include "../expr/reference.h"
#include "../expr/operator.h"
#include "../expr/postfix.h"
#include "../expr/call.h"
#include "../expr/infer.h"
#include "../expr/control.h"
#include "../expr/match.h"
#include "../expr/array.h"
#include "../expr/ffi.h"
#include "../expr/lambda.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/lookup.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
#include "../type/isect.h"
#include "../type/reify.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

static bool is_numeric_primitive(const char* name, pass_opt_t* opt)
{
  if(name == stringtab(opt->strtab, "U8") ||
     name == stringtab(opt->strtab, "I8") ||
     name == stringtab(opt->strtab, "U16") ||
     name == stringtab(opt->strtab, "I16") ||
     name == stringtab(opt->strtab, "U32") ||
     name == stringtab(opt->strtab, "I32") ||
     name == stringtab(opt->strtab, "U64") ||
     name == stringtab(opt->strtab, "I64") ||
     name == stringtab(opt->strtab, "U128") ||
     name == stringtab(opt->strtab, "I128") ||
     name == stringtab(opt->strtab, "ULong") ||
     name == stringtab(opt->strtab, "ILong") ||
     name == stringtab(opt->strtab, "USize") ||
     name == stringtab(opt->strtab, "ISize") ||
     name == stringtab(opt->strtab, "F32") ||
     name == stringtab(opt->strtab, "F64"))
    return true;
  return false;
}

ast_t* break_target_loop(ast_t* brk)
{
  pony_assert(ast_id(brk) == TK_BREAK);

  ast_t* child = brk;
  ast_t* parent = ast_parent(child);

  while(parent != NULL)
  {
    switch(ast_id(parent))
    {
      case TK_WHILE:
      case TK_REPEAT:
        // A break in a loop's else clause targets an enclosing loop.
        if(child != ast_childidx(parent, 2))
          return parent;
        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        return NULL;

      case TK_LAMBDA:
      case TK_BARELAMBDA:
        // Capture initialisers run in the enclosing scope; parameters and the
        // body belong to the lambda's method.
        if(child != ast_childidx(parent, 4))
          return NULL;
        break;

      case TK_OBJECT:
        // Actor literal field initialisers run in the new actor's constructor;
        // non-actor literal field initialisers run in the enclosing scope.
        if(object_literal_is_actor(parent))
          return NULL;
        break;

      default: {}
    }

    child = parent;
    parent = ast_parent(parent);
  }

  return NULL;
}

ast_t* break_value_loop(ast_t* brk)
{
  ast_t* loop = break_target_loop(brk);

  if(loop == NULL)
    return NULL;

  ast_t* part = brk;

  while(ast_parent(part) != loop)
    part = ast_parent(part);

  return repeat_in_unreached_cond(loop, part) ? NULL : loop;
}

bool is_result_needed(ast_t* ast, pass_opt_t* opt)
{
  ast_t* parent = ast_parent(ast);

  switch(ast_id(parent))
  {
    case TK_SEQ:
      // Every element of an array literal is needed, not just the last.
      if((ast_parent(parent) != NULL) && (ast_id(ast_parent(parent)) == TK_ARRAY))
        return true;

      // If we're not the last element, we don't need the result.
      if(ast_sibling(ast) != NULL)
        return false;

      return is_result_needed(parent, opt);

    case TK_IF:
    case TK_IFDEF:
    case TK_WHILE:
    case TK_MATCH:
      // Condition needed, body/else needed only if parent needed.
      if(ast_child(parent) == ast)
        return true;

      return is_result_needed(parent, opt);

    case TK_IFTYPE:
      // Sub/supertype not needed, body needed only if parent needed.
      if((ast_child(parent) == ast) || (ast_childidx(parent, 1) == ast))
        return false;

      return is_result_needed(parent, opt);

    case TK_REPEAT:
      // Cond needed, body/else needed only if parent needed.
      if(ast_childidx(parent, 1) == ast)
        return true;

      return is_result_needed(parent, opt);

    case TK_CASE:
      // Pattern, guard needed, body needed only if parent needed
      if(ast_childidx(parent, 2) != ast)
        return true;

      return is_result_needed(parent, opt);

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      // The then block is not needed; body/else needed only if parent needed.
      if(ast_childidx(parent, 2) == ast)
        return false;

      return is_result_needed(parent, opt);

    case TK_DISPOSING_BLOCK:
      // The dispose block is not needed; body needed only if parent needed.
      if(ast_childidx(parent, 1) == ast)
        return false;

      return is_result_needed(parent, opt);

    case TK_CASES:
    case TK_IFTYPE_SET:
      // Only if parent needed.
      return is_result_needed(parent, opt);

    case TK_BREAK:
    {
      ast_t* loop = break_target_loop(parent);

      if(loop != NULL)
        return is_result_needed(loop, opt);

      return true;
    }

    case TK_NEW:
    {
      // Only if it is a numeric primitive constructor.
      ast_t* type = ast_childidx(parent, 4);
      pony_assert(ast_id(type) == TK_NOMINAL);
      const char* pkg_name = ast_name(ast_child(type));
      const char* type_name = ast_name(ast_childidx(type, 1));
      if(pkg_name == stringtab(opt->strtab, "$0")) // Builtin module.
        return is_numeric_primitive(type_name, opt);
      return false;
    }

    case TK_BE:
      // Result of a behaviour isn't needed.
      return false;

    case TK_BECHAIN:
    case TK_FUNCHAIN:
      // In a valid program, a chain node is the callee of a call, and a callee
      // is always needed, so a chain's receiver is always needed.
      if(ast_childidx(parent, 0) == ast)
        return is_result_needed(parent, opt);

      // The method name and type arguments aren't values.
      return false;

    default: {}
  }

  // All others needed.
  return true;
}

bool is_method_result(ast_t* method_body, ast_t* ast)
{
  if(ast == method_body)
    return true;

  ast_t* parent = ast_parent(ast);

  switch(ast_id(parent))
  {
    case TK_SEQ:
      // More expressions in a sequence means we're not the result.
      if(ast_sibling(ast) != NULL)
        return false;
      break;

    case TK_IF:
    case TK_WHILE:
    case TK_MATCH:
    case TK_IFDEF:
      // The condition is not the result.
      if(ast_child(parent) == ast)
        return false;
      break;

    case TK_IFTYPE:
      // The subtype and the supertype are not the result.
    case TK_FOR:
      // The index variable and collection are not the result.
    case TK_CASE:
      // The pattern and the guard are not the result.
      if((ast_child(parent) == ast) || (ast_childidx(parent, 1) == ast))
        return false;
      break;

    case TK_REPEAT:
      // The condition is not the result.
      if(ast_childidx(parent, 1) == ast)
        return false;
      break;


    case TK_CASES:
    case TK_IFTYPE_SET:
    case TK_RECOVER:
    case TK_TUPLE:
      // These can be results.
      break;

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      // The then block is not the result.
      if(ast_childidx(parent, 2) == ast)
        return false;
      break;

    case TK_DISPOSING_BLOCK:
      // The dispose block is not the result.
      if(ast_childidx(parent, 1) == ast)
        return false;
      break;

    case TK_RETURN:
      // The value of a return is a result.
      return true;

    default:
      // Other expressions are not results.
      return false;
  }

  return is_method_result(method_body, parent);
}

bool is_typecheck_error(ast_t* type)
{
  if(type == NULL)
    return true;

  if(ast_id(type) == TK_INFERTYPE || ast_id(type) == TK_ERRORTYPE)
    return true;

  return false;
}

bool jumps_away_no_value(pass_opt_t* opt, ast_t* ast, const char* what)
{
  if(!ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    return false;

  ast_error(opt->check.errors, ast,
    "%s can't be an expression that jumps away with no value", what);
  return true;
}

static ast_t* fold_antecedent(ast_t* type, pass_opt_t* opt);

// The data of a TK_UNIONTYPE that has the types from several tuples. See
// is_one_of_types.
static char one_of_types;

bool is_one_of_types(ast_t* type)
{
  return (ast_id(type) == TK_UNIONTYPE) && (ast_data(type) == &one_of_types);
}

// Adds a copy of `elem` to the union `elems`, unless it has the same type.
static void add_expected_elem(ast_t* elem, ast_t* elems, pass_opt_t* opt)
{
  for(ast_t* e = ast_child(elems); e != NULL; e = ast_sibling(e))
  {
    if(type_same_tree(e, elem) || guard_types_merge(e, elem, opt))
      return;
  }

  ast_append(elems, ast_dup(elem));
}

// Adds the element at `index` of each tuple with `count` elements in `type` to
// `elems`, a union. Each element is folded on its own (see fold_as_expected),
// because a type from one tuple doesn't make one from another tuple redundant.
// An element of a type parameter isn't folded at all.
// One that is the same type as an element in `elems` isn't added. There is no
// case for an intersection, because check_isect_types rejects one with a tuple
// in it.
static void add_tuple_elems(ast_t* type, size_t count, size_t index,
  ast_t* elems, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    {
      if(ast_childcount(type) != count)
        return;

      ast_t* elem = ast_childidx(type, index);
      ast_t* folded = fold_as_expected(elem, NULL, opt);
      add_expected_elem(folded, elems, opt);

      if(folded != elem)
        ast_free_unattached(folded);

      return;
    }

    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        add_tuple_elems(c, count, index, elems, opt);

      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
        add_tuple_elems(unfolded, count, index, elems, opt);

      ast_free_unattached(unfolded);
      return;
    }

    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      // A condition can say that each type argument is a tuple with `count`
      // elements. These aren't folded: with `((C val, U8) | (C box, U8))`, the
      // type argument can be either one.
      ast_t* tuples = type_tuple_alts(opt, type, count);

      if(tuples == NULL)
        return;

      for(ast_t* t = ast_child(tuples); t != NULL; t = ast_sibling(t))
        add_expected_elem(ast_childidx(t, index), elems, opt);

      ast_free_unattached(tuples);
      return;
    }

    default: {}
  }
}

// Return the function type for a call's receiver. A function reference already
// carries one; any other receiver gets it from its apply method. Returns NULL
// when the type has no apply or cannot have members.
static ast_t* call_funtype(pass_opt_t* opt, ast_t* receiver, ast_t* recv_type)
{
  if(ast_id(recv_type) == TK_FUNTYPE)
    return recv_type;

  // A missing apply is reported by the call's own lookup, not duplicated here.
  deferred_reification_t* fun = lookup_call(opt, receiver, recv_type,
    stringtab(opt->strtab, "apply"), NULL, false, false);

  if(fun == NULL)
    return NULL;

  if((ast_id(fun->ast) != TK_BE) && (ast_id(fun->ast) != TK_FUN))
  {
    deferred_reify_free(fun);
    return NULL;
  }

  ast_t* r_fun = deferred_reify_method_def(fun, fun->ast, opt);
  ast_t* funtype = type_for_fun(r_fun, fun->ast);
  ast_free_unattached(r_fun);
  deferred_reify_free(fun);
  return funtype;
}

bool is_bare_call(pass_opt_t* opt, ast_t* call)
{
  pony_assert(ast_id(call) == TK_CALL);
  ast_t* receiver = ast_child(call);
  ast_t* recv_type = ast_type(receiver);

  if(is_typecheck_error(recv_type))
    return false;

  ast_t* funtype = call_funtype(opt, receiver, recv_type);

  if(funtype == NULL)
    return false;

  bool bare = ast_id(ast_child(funtype)) == TK_AT;

  if(funtype != recv_type)
    ast_free_unattached(funtype);

  return bare;
}

static bool raw_type_contains_thistype(ast_t* type)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_THISTYPE)
    return true;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* constraint = typeparam_constraint(type);
    return (constraint != NULL) && type_contains_thistype(constraint);
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(raw_type_contains_thistype(child))
      return true;
  }

  return false;
}

static bool call_antecedent_signature(pass_opt_t* opt, ast_t* receiver,
  ast_t** out_params, ast_t** out_tparams1, ast_t** out_tparams2,
  bool* out_tparams1_uninferred, bool* out_tparams2_uninferred,
  bool* out_raw_member, ast_t** out_funtype_owner)
{
  *out_funtype_owner = NULL;
  bool qualify = (ast_id(receiver) == TK_QUALIFY);
  ast_t* funtype = ast_type(receiver);

  if(is_typecheck_error(funtype) && qualify)
    funtype = ast_type(ast_child(receiver));

  if(!is_typecheck_error(funtype))
  {
    ast_t* recv_type = funtype;
    funtype = call_funtype(opt, receiver, recv_type);

    if(funtype == NULL)
      return false;

    if(funtype != recv_type)
      *out_funtype_owner = funtype;

    *out_params = ast_childidx(funtype, 2);
    *out_tparams1 = ast_childidx(funtype, 1);
    *out_tparams2 = NULL;
    *out_tparams1_uninferred = !qualify;
    *out_tparams2_uninferred = false;
    *out_raw_member = false;
    return true;
  }

  ast_t* def = NULL;
  ast_t* member = constructor_path_member(opt, receiver, &def);

  if(member == NULL)
    return false;

  *out_params = ast_childidx(member, 3);
  *out_tparams1 = ast_childidx(def, 1);
  *out_tparams2 = ast_childidx(member, 2);
  *out_tparams1_uninferred = true;
  *out_tparams2_uninferred = !qualify;
  *out_raw_member = true;
  return true;
}

// The kind of target that a parameter with the type `ptype` is while its call
// has no type arguments for `typeparams` yet.
static antecedent_call_target_t param_call_target(ast_t* ptype,
  ast_t* typeparams)
{
  if((typeparams == NULL) || (ast_id(typeparams) == TK_NONE))
    return ANTECEDENT_TARGET_DECLARED;

  if(infer_bindable_position(ptype, typeparams))
    return ANTECEDENT_TARGET_INFERS;

  return type_mentions_typeparams(ptype, typeparams) ?
    ANTECEDENT_TARGET_UNINFERRED : ANTECEDENT_TARGET_DECLARED;
}

// The type of the argument for `param`. If `context_of` isn't NULL, it is the
// expression that needs the type, a part of the argument, and `receiver` is
// what the call is on.
static ast_t* call_antecedent_param_type(pass_opt_t* opt, ast_t* param,
  ast_t* t_params1, ast_t* t_params2, bool tparams1_uninferred,
  bool tparams2_uninferred, bool raw_member, ast_t* funtype_owner,
  ast_t** out_owner, ast_t* context_of, ast_t* receiver,
  antecedent_call_target_t* call_target)
{
  if((context_of != NULL) && !raw_member)
  {
    ast_t* context_type;

    if(!call_context_param(opt, ast_parent(receiver), param, context_of,
      &context_type))
    {
      ast_free_unattached(funtype_owner);
      return NULL;
    }

    if(context_type != NULL)
    {
      ast_free_unattached(funtype_owner);

      if(out_owner != NULL)
        *out_owner = context_type;

      return context_type;
    }
  }

  ast_t* ptype = ast_childidx(param, 1);

  if(call_target != NULL)
  {
    antecedent_call_target_t target1 = tparams1_uninferred ?
      param_call_target(ptype, t_params1) : ANTECEDENT_TARGET_DECLARED;
    antecedent_call_target_t target2 = tparams2_uninferred ?
      param_call_target(ptype, t_params2) : ANTECEDENT_TARGET_DECLARED;
    *call_target = (target1 > target2) ? target1 : target2;
  }

  if(raw_member && raw_type_contains_thistype(ptype))
    ptype = NULL;

  if((ptype != NULL) && (t_params1 != NULL) && (ast_id(t_params1) != TK_NONE))
    ptype = antecedent_prune(ptype, t_params1);

  if((ptype != NULL) && (t_params2 != NULL) && (ast_id(t_params2) != TK_NONE))
    ptype = antecedent_prune(ptype, t_params2);

  if(ptype == NULL)
  {
    if(funtype_owner != NULL)
      ast_free_unattached(funtype_owner);
    return NULL;
  }

  if(out_owner != NULL)
  {
    *out_owner = funtype_owner;
  }
  else if(funtype_owner != NULL)
  {
    ptype = ast_dup(ptype);
    ast_set_scope(ptype, NULL);
    ast_free_unattached(funtype_owner);
  }

  return ptype;
}

bool gets_expected_type(ast_t* parent, ast_t* ast)
{
  switch(ast_id(parent))
  {
    case TK_IF:
    case TK_WHILE:
    case TK_MATCH:
      return ast_child(parent) != ast;

    case TK_REPEAT:
      return ast_childidx(parent, 1) != ast;

    case TK_CASE:
      return ast_childidx(parent, 2) == ast;

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      return ast_childidx(parent, 2) != ast;

    case TK_DISPOSING_BLOCK:
      return ast_child(parent) == ast;

    case TK_CALL:
      return ast_id(ast) == TK_DOT;

    default:
      return true;
  }
}

// The declared type of the parameter that takes `arg`, one of the arguments
// `args` of the FFI call `call`. NULL if the call has no declaration, or the
// declaration has no parameter for the argument, as for a variadic argument.
static ast_t* ffi_param_type(pass_opt_t* opt, ast_t* call, ast_t* args,
  ast_t* arg)
{
  ast_t* decl;

  if(!ffi_get_decl(&opt->check, call, &decl, opt) || (decl == NULL))
    return NULL;

  ast_t* param = ast_child(ast_childidx(decl, 2));

  for(ast_t* a = ast_child(args); (a != NULL) && (param != NULL);
    a = ast_sibling(a), param = ast_sibling(param))
  {
    if(ast_id(param) == TK_ELLIPSIS)
      return NULL;

    if(a == arg)
      return ast_childidx(param, 1);
  }

  return NULL;
}

// The type that the context of `ast` expects for the value of `ast`. An
// argument of an FFI call only has one if `ffi_args` is true. If the type of an
// expression depends on this, has_own_type (expr/call.c) must be false for it,
// or a named argument can go to the wrong parameter without an error. The
// exception is a control-flow expression: args_type_safe checks the type that
// its branches form without the expected type (value_type_safe without a
// target).
// visit_before_type (expr/infer.c) must stop at any expression whose type
// depends on this, or a valid argument in a constructor can be an error.
static ast_t* antecedent_type(pass_opt_t* opt, ast_t* ast, bool* is_recovered,
  ast_t** out_owner, bool ffi_args, ast_t* context_of,
  antecedent_call_target_t* call_target)
{
  ast_t* parent = ast_parent(ast);

  switch(ast_id(parent))
  {
    // For the right side of an assignment, find the type of the left side.
    case TK_ASSIGN:
    {
      AST_GET_CHILDREN(parent, lhs, rhs);
      if(rhs != ast)
        return NULL;

      return ast_type(lhs);
    }

    // For a parameter default value expression, use the type of the parameter.
    case TK_PARAM:
    case TK_LAMBDACAPTURE:
    {
      AST_GET_CHILDREN(parent, id, type, deflt);
      pony_assert(ast == deflt);

      if(ast_id(type) == TK_NONE)
        return NULL;

      return type;
    }

    // For an array literal expression, use the element type if specified.
    case TK_ARRAY:
    {
      AST_GET_CHILDREN(parent, type, seq);
      pony_assert(ast == seq);

      if(ast_id(type) == TK_NONE)
        return NULL;

      return type;
    }
      break;

    // For an argument, find the type of the corresponding parameter.
    case TK_POSITIONALARGS:
    {
      if(ffi_args && (ast_id(ast_parent(parent)) == TK_FFICALL))
      {
        ast_t* ptype = ffi_param_type(opt, ast_parent(parent), parent, ast);

        if((ptype != NULL) && (call_target != NULL))
          *call_target = ANTECEDENT_TARGET_DECLARED;

        return ptype;
      }

      ast_t* receiver = ast_child(ast_parent(parent));
      ast_t* orig_funtype = ast_type(receiver);
      ast_t* params = NULL;
      ast_t* t_params1 = NULL;
      ast_t* t_params2 = NULL;
      bool tparams1_uninferred = false;
      bool tparams2_uninferred = false;
      bool raw_member = false;
      ast_t* funtype_owner = NULL;

      if(!call_antecedent_signature(opt, receiver, &params, &t_params1,
        &t_params2, &tparams1_uninferred, &tparams2_uninferred, &raw_member,
        &funtype_owner))
        return is_typecheck_error(orig_funtype) ? orig_funtype : NULL;

      // Find the parameter type corresponding to this specific argument.
      ast_t* arg = ast_child(parent);
      ast_t* param = ast_child(params);
      while((arg != NULL) && (param != NULL))
      {
        if(arg == ast)
          return call_antecedent_param_type(opt, param, t_params1, t_params2,
            tparams1_uninferred, tparams2_uninferred, raw_member,
            funtype_owner, out_owner, context_of, receiver, call_target);

        arg = ast_sibling(arg);
        param = ast_sibling(param);
      }

      if(funtype_owner != NULL)
        ast_free_unattached(funtype_owner);

      // We didn't find a match.
      return NULL;
    }

    // For an argument, find the type of the corresponding parameter.
    case TK_NAMEDARG:
    case TK_UPDATEARG:
    {
      ast_t* receiver = ast_child(ast_parent(ast_parent(parent)));
      ast_t* orig_funtype = ast_type(receiver);
      ast_t* params = NULL;
      ast_t* t_params1 = NULL;
      ast_t* t_params2 = NULL;
      bool tparams1_uninferred = false;
      bool tparams2_uninferred = false;
      bool raw_member = false;
      ast_t* funtype_owner = NULL;

      if(!call_antecedent_signature(opt, receiver, &params, &t_params1,
        &t_params2, &tparams1_uninferred, &tparams2_uninferred, &raw_member,
        &funtype_owner))
        return is_typecheck_error(orig_funtype) ? orig_funtype : NULL;

      // Find the parameter type corresponding to this named argument.
      const char* name = ast_name(ast_child(parent));
      ast_t* param = ast_child(params);
      while(param != NULL)
      {
        if(ast_name(ast_child(param)) == name)
          return call_antecedent_param_type(opt, param, t_params1, t_params2,
            tparams1_uninferred, tparams2_uninferred, raw_member,
            funtype_owner, out_owner, context_of, receiver, call_target);

        param = ast_sibling(param);
      }

      if(funtype_owner != NULL)
        ast_free_unattached(funtype_owner);

      // We didn't find a match.
      return NULL;
    }

    // For a function body, use the declared return type of the function.
    case TK_FUN:
    {
      ast_t* body = ast_childidx(parent, 7);
      (void)body;
      pony_assert(ast == body);

      ast_t* ret_type = ast_childidx(parent, 4);
      if(ast_id(ret_type) == TK_NONE)
        return NULL;

      return ret_type;
    }

    // For the last expression in a sequence, recurse to the parent.
    // If the given expression is not the last one, it is uninferable.
    case TK_SEQ:
    {
      if(ast_childlast(parent) == ast)
        return antecedent_type(opt, parent, is_recovered, out_owner,
          ffi_args, context_of, call_target);

      // If this sequence is an array literal, every child uses the LHS type.
      if(ast_id(ast_parent(parent)) == TK_ARRAY)
        return antecedent_type(opt, parent, is_recovered, out_owner,
          ffi_args, context_of, call_target);

      return NULL;
    }

    // For a tuple expression, take the nth element of each tuple in the upper
    // LHS type that has as many elements. If they differ, the caller chooses
    // one of them (see is_one_of_types), so the order of the tuples doesn't
    // matter.
    case TK_TUPLE:
    {
      ast_t* antecedent_owner = NULL;
      antecedent_call_target_t inner_target = ANTECEDENT_TARGET_NONE;
      ast_t* antecedent =
        antecedent_type(opt, parent, is_recovered, &antecedent_owner,
          ffi_args, context_of, &inner_target);
      if(antecedent == NULL)
        return NULL;

      // An iftype around this expression can make a type parameter in the type
      // a tuple. The type can come from outside that iftype.
      ast_t* narrowed = typeparam_current(opt, antecedent, parent);

      // Tuples that only differ in capabilities can be one tuple.
      ast_t* folded = fold_antecedent(narrowed, opt);
      ast_t* elems = ast_from(antecedent, TK_UNIONTYPE);
      add_tuple_elems(folded, ast_childcount(parent), ast_index(ast), elems,
        opt);

      if(folded != narrowed)
        ast_free_unattached(folded);

      if(narrowed != antecedent)
        ast_free_unattached(narrowed);

      if(antecedent_owner != NULL)
        ast_free_unattached(antecedent_owner);

      size_t count = ast_childcount(elems);

      if(count < 2)
      {
        ast_t* only = (count == 1) ? ast_pop(elems) : NULL;
        ast_free_unattached(elems);
        elems = only;
      } else {
        ast_setdata(elems, &one_of_types);
      }

      if(elems == NULL)
        return NULL;

      // The caller can look up a name from the type, such as Array.
      ast_set_scope(elems, parent);

      if(call_target != NULL)
        *call_target = inner_target;

      if(out_owner != NULL)
        *out_owner = elems;

      return elems;
    }

    // For a return statement, recurse to the method body that contains it.
    case TK_RETURN:
    {
      ast_t* body = opt->check.frame->method_body;
      if(body == NULL)
        return NULL;

      return antecedent_type(opt, body, is_recovered, out_owner, ffi_args,
        context_of, call_target);
    }

    case TK_BREAK:
    {
      ast_t* loop = break_value_loop(parent);
      if(loop == NULL)
        return NULL;

      return antecedent_type(opt, loop, is_recovered, out_owner, ffi_args,
        context_of, call_target);
    }

    // For a recover block, note the recovery and move on to the parent.
    case TK_RECOVER:
    {
      if(is_recovered != NULL)
        *is_recovered = true;

      return antecedent_type(opt, parent, is_recovered, out_owner, ffi_args,
        context_of, call_target);
    }

    case TK_IF:
    case TK_IFDEF:
    case TK_IFTYPE:
    case TK_IFTYPE_SET:
    case TK_THEN:
    case TK_ELSE:
    case TK_WHILE:
    case TK_REPEAT:
    case TK_MATCH:
    case TK_CASES:
    case TK_CASE:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    case TK_DISPOSING_BLOCK:
    case TK_CALL:
      if(!gets_expected_type(parent, ast))
        return NULL;

      return antecedent_type(opt, parent, is_recovered, out_owner, ffi_args,
        context_of, call_target);

    default:
      break;
  }

  return NULL;
}

// The definition of `type` if it is a class or another type with a definition,
// or an alias of one, and otherwise NULL.
static ast_t* nominal_def(ast_t* type)
{
  ast_t* unfolded = NULL;

  while(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* next = typealias_unfold_nested(type);
    ast_free_unattached(unfolded);
    unfolded = next;

    if(unfolded == NULL)
      return NULL;

    type = unfolded;
  }

  ast_t* def = (ast_id(type) == TK_NOMINAL) ? (ast_t*)ast_data(type) : NULL;
  ast_free_unattached(unfolded);
  return def;
}

// Whether a constraint with the union that has `other` doesn't need `member`.
// `other` has to admit every type that `member` does: `C box` doesn't admit
// `C ref`.
static bool is_redundant(ast_t* member, ast_t* other, pass_opt_t* opt)
{
  // The subtype check can't compare such an arrow.
  if(has_viewpoint_of_members(member) || has_viewpoint_of_members(other))
    return false;

  return typeexpr_drops_member(TK_UNIONTYPE, member, other, opt) &&
    is_subtype_constraint(member, other, NULL, opt);
}

// Removes the members of the union `ast`, which is in a constraint, that the
// constraint doesn't need.
static void fold_constraint(pass_opt_t* opt, ast_t* ast, bool preserve_isects)
{
  // The members that are left, and the definition of each one.
  size_t count = ast_childcount(ast);
  size_t size = count * sizeof(ast_t*);
  ast_t** members = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t** defs = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t* child = ast_child(ast);

  for(size_t i = 0; i < count; i++)
  {
    members[i] = child;
    defs[i] = nominal_def(child);
    child = ast_sibling(child);
  }

  for(size_t i = 0; i < count; i++)
  {
    for(size_t j = i + 1; (j < count) && (members[i] != NULL); j++)
    {
      size_t redundant;

      if(members[j] == NULL)
        continue;

      if(!defs_are_unrelated(defs[j], defs[i]) &&
        is_redundant(members[j], members[i], opt) &&
        !(preserve_isects &&
          isect_member_must_keep(members[j], members[i], opt)))
        redundant = j;
      else if(!defs_are_unrelated(defs[i], defs[j]) &&
        is_redundant(members[i], members[j], opt) &&
        !(preserve_isects &&
          isect_member_must_keep(members[i], members[j], opt)))
        redundant = i;
      else
        continue;

      // The types in this interface are checked at the lambda type that the
      // program wrote. Keep the member, so that an error in it is still
      // reported there.
      if(is_generic_lambda_type_def(opt->check.frame->type) &&
        (opt->check.frame->method != NULL))
        program_add_covered_member(opt->check.frame->method,
          ast_dup(members[redundant]));

      ast_remove(members[redundant]);
      members[redundant] = NULL;
    }
  }

  ponyint_pool_free_size(size, members);
  ponyint_pool_free_size(size, defs);
}

// Joins equivalent tuples in the union `*astp`. A union in a constraint also
// loses the members that it doesn't need. Any other union that the source
// states keeps its members: `Box[(C ref | C box)]` and `Box[C box]` are
// different types.
//
// Returns false if ponyc can't tell whether tuples in it are equivalent.
static bool fold_union(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;
  bool preserve_isects = isect_checks_deferred_at(opt, ast);

  if(type_in_constraint_position(ast))
    fold_constraint(opt, ast, preserve_isects);

  // Skip joining when preserving deferred intersections so tuple joining can't
  // drop an unchecked member.
  bool can_join = true;

  for(ast_t* c = ast_child(ast); can_join && (c != NULL); c = ast_sibling(c))
    can_join = !(preserve_isects && isect_member_must_keep(c, NULL, opt));

  // Joining is also right for the body of an alias. A capability, a `!`, a `^`
  // or a viewpoint on a reference to the alias does the same to the union of
  // two elements as to each of them.
  ast_t* joined = NULL;
  bool decided = !can_join || (type_join_equivalent_tuples(opt, JOIN_EXACT,
    type_join_keeps_aliases(ast), ast, &joined) != GUARD_REL_INDETERMINATE);

  if(joined != NULL)
  {
    ast_replace(astp, joined);
    ast_t* next;

    for(ast_t* c = ast_child(*astp); c != NULL; c = next)
    {
      next = ast_sibling(c);

      if(ast_id(c) == TK_TUPLETYPE)
        decided = fold_unions(&c, opt) && decided;
    }

    // A member of a union or an alias in `ast` is now a member of `joined`. In
    // a constraint, it can make another one redundant.
    return fold_union(opt, astp) && decided;
  }

  ast_t* child = ast_child(ast);

  if(ast_sibling(child) == NULL)
  {
    ast_setflag(child, AST_FLAG_WRITTEN_AS_UNION);
    ast_replace(astp, child);

    if(keeps_not_constructable(*astp))
      ast_setflag(*astp, AST_FLAG_NOT_CONSTRUCTABLE);
  }

  return decided;
}

bool fold_unions(ast_t** astp, pass_opt_t* opt)
{
  bool decided = true;
  ast_t* next;

  for(ast_t* child = ast_child(*astp); child != NULL; child = next)
  {
    next = ast_sibling(child);
    decided = fold_unions(&child, opt) && decided;
  }

  if(ast_id(*astp) == TK_UNIONTYPE)
    decided = fold_union(opt, astp) && decided;

  return decided;
}

static void report_undecided_tuples(pass_opt_t* opt, ast_t* pos, ast_t* type)
{
  ast_error(opt->check.errors, pos, "can't tell whether the tuples in %s are "
    "equivalent", ast_print_type(type, opt->strtab));
  ast_error_continue(opt->check.errors, pos, "ponyc makes one tuple of "
    "equivalent tuples in a union if it can, so it can't tell which type this "
    "is");
}

bool report_undecided_tuples_once(pass_opt_t* opt, ast_t* pos, ast_t* type)
{
  if(errors_get_count(opt->check.errors) > 0)
    return false;

  report_undecided_tuples(opt, pos, type);
  return true;
}

// fold_unions for the type of an expression. The type arguments in it are
// folded where they're made.
static bool fold_expr_type(ast_t** astp, pass_opt_t* opt)
{
  // More types can follow (type_union_gather). If a union of the types of
  // several values is undecided, that's only an error where it's needed
  // (report_undecided_union).
  if(type_union_is_undecided(*astp) || ((ast_id(*astp) == TK_UNIONTYPE) &&
    ast_checkflag(*astp, AST_FLAG_GATHERED_UNION)))
    return true;

  bool decided = true;
  ast_t* next;

  switch(ast_id(*astp))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(*astp); child != NULL; child = next)
      {
        next = ast_sibling(child);
        decided = fold_expr_type(&child, opt) && decided;
      }

      if(ast_id(*astp) == TK_UNIONTYPE)
        decided = fold_union(opt, astp) && decided;

      return decided;
    }

    case TK_ARROW:
    {
      ast_t* right = ast_childidx(*astp, 1);
      return fold_expr_type(&right, opt);
    }

    default:
      return true;
  }
}

guard_rel_t is_bool_value(ast_t* type, ast_t* pos, pass_opt_t* opt)
{
  ast_t* bool_type = type_builtin(opt, pos, "Bool");

  if(bool_type == NULL)
    return GUARD_REL_NO;

  guard_rel_t result = satisfies_ignore_cap(type, bool_type, pos, opt);
  ast_free_unattached(bool_type);
  return result;
}

bool check_bool_value(pass_opt_t* opt, ast_t* ast, ast_t* type,
  const char* message)
{
  guard_rel_t result = is_bool_value(type, ast, opt);

  if(result == GUARD_REL_YES)
    return true;

  errorframe_t frame = NULL;
  ast_error_frame(&frame, ast, "%s", message);

  if(result == GUARD_REL_INDETERMINATE)
    add_undecided_value_note(opt, &frame, ast, type, "Bool");

  errorframe_report(&frame, opt->check.errors);
  return false;
}

// `type`, an expected type, as fold_as_expected gives it. If it's a union of
// types to choose from (see is_one_of_types), each of them is folded already.
static ast_t* fold_antecedent(ast_t* type, pass_opt_t* opt)
{
  return is_one_of_types(type) ? type : fold_as_expected(type, NULL, opt);
}

// `type`, from antecedent_type, without the members that an expression doesn't
// need to get its type from it. It can come from a type argument, which keeps
// those.
static ast_t* folded_antecedent(ast_t* type, ast_t** out_owner,
  pass_opt_t* opt)
{
  if(type == NULL)
    return NULL;

  ast_t* folded = fold_antecedent(type, opt);

  if(folded == type)
    return type;

  if(*out_owner != NULL)
    ast_free_unattached(*out_owner);

  *out_owner = folded;
  return folded;
}

ast_t* find_antecedent_type(pass_opt_t* opt, ast_t* ast, bool* is_recovered,
  ast_t* context_of, ast_t** out_owner)
{
  ast_t* type = antecedent_type(opt, ast, is_recovered, out_owner, false,
    context_of, NULL);
  return folded_antecedent(type, out_owner, opt);
}

ast_t* find_antecedent_type_with_ffi(pass_opt_t* opt, ast_t* ast,
  ast_t** out_owner, antecedent_call_target_t* call_target)
{
  if(call_target != NULL)
    *call_target = ANTECEDENT_TARGET_NONE;

  ast_t* type = antecedent_type(opt, ast, NULL, out_owner, true, NULL,
    call_target);
  return folded_antecedent(type, out_owner, opt);
}

// pass_pre_expr infers the type arguments of a call before the visit of the
// call's arguments, and can wrap an array literal in a `recover`. A node like
// that must not be listed here: its children would be checked by other rules,
// and an unsound program could compile. The step for a TK_SEQ is only for the
// default argument of a parameter.
bool visits_children_first(ast_t* node)
{
  switch(ast_id(node))
  {
    case TK_SEQ:
    case TK_TUPLE:
    case TK_RECOVER:
    case TK_BREAK:
    case TK_IF:
    case TK_IFDEF:
    case TK_IFTYPE:
    case TK_IFTYPE_SET:
    case TK_WHILE:
    case TK_REPEAT:
    case TK_MATCH:
    case TK_CASES:
    case TK_CASE:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    case TK_DISPOSING_BLOCK:
      return true;

    default:
      return false;
  }
}

bool expr_visit_done(ast_t* node)
{
  return ast_checkflag(node, AST_FLAG_PRESERVE) ||
    ((pass_id)ast_checkflag(node, AST_FLAG_PASS_MASK) >= PASS_EXPR);
}

ast_result_t pass_pre_expr(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;

  if(options->check.expr_fatal)
    return AST_FATAL;

  // A provided method is checked where it is written.
  if(is_provided_method(ast, options))
    return AST_IGNORE;

  // Record that this parameter's default argument is being checked: a call
  // can't use the default until its check finishes.
  if((ast_id(ast) == TK_PARAM) && (ast_id(ast_childidx(ast, 2)) != TK_NONE) &&
    (options->check.frame->module != NULL))
    program_default_check_begin(options->check.frame->module, ast);

  // A trait's check is recorded so that a class made from a literal in its
  // text, which provides the trait, doesn't start the trait's check again
  // (catch_up_provided).
  if((ast_id(ast) == TK_TRAIT) || (ast_id(ast) == TK_INTERFACE))
    program_trait_check_begin(ast);

  switch(ast_id(ast))
  {
    case TK_ARRAY: return expr_pre_array(options, astp);
    case TK_CALL: return expr_pre_call(options, astp);
    case TK_ASSIGN: return expr_pre_assign(options, ast);
    case TK_ARGORDER: return AST_IGNORE;
    case TK_LAMBDACAPTURES:
      if(!ast_has_annotation(ast_parent(ast), PARTIAL_APP_ANNOTATION,
        options->strtab))
        ast_scope(ast);
      break;
    case TK_SEQ:
      // Default expressions can be copied into calls in a different scope.
      if(options->mutate && (options->check.frame->def_arg == ast))
        ast_exclude_mutations(ast, ast_mutation_exclusions(ast));
      break;
    case TK_IFDEFNOT:
    case TK_IFDEFAND:
    case TK_IFDEFOR:
    case TK_IFDEFFLAG:
      // Don't look in guards for use commands to avoid false type errors
      if((ast_parent(ast) != NULL) && (ast_id(ast_parent(ast)) == TK_USE))
        return AST_IGNORE;
      break;
    default: {}
  }

  return AST_OK;
}

static bool check_control_value(pass_opt_t* opt, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_IF:
    case TK_IFDEF:
    case TK_IFTYPE_SET:
    case TK_WHILE:
    case TK_REPEAT:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    case TK_MATCH:
      break;

    default:
      return true;
  }

  // The branches of an elseif are branches of the whole chain.
  if((ast_type(ast) != NULL) && !control_is_elseif(ast))
  {
    ast_t* type = ast_type(ast);
    ast_t* complete = type_union_complete(opt, type);

    if(complete != type)
      ast_settype(ast, complete);
  }

  if(control_combine_bare_branches(opt, ast) &&
    control_value_type_ok(opt, ast))
    return true;

  // The error type stops an enclosing expression from reporting a second error
  // for this value.
  ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
  return false;
}

// Whether `ast` is a whole type that's written in the source and that the pass
// checks for undecided viewpoints when it gets to it.
static bool is_checked_written_type(ast_t* ast)
{
  if(!typealias_is_type_node(ast))
    return false;

  ast_t* parent = ast_parent(ast);

  if((parent != NULL) && (ast_id(parent) == TK_TYPEARGS))
    parent = ast_parent(parent);

  if(parent == NULL)
    return true;

  switch(ast_id(parent))
  {
    // Checked together with the expression.
    case TK_AS:
      return false;

    // The compiler makes the constraint of a type parameter that an iftype
    // narrows. The written types in it are in the condition.
    case TK_TYPEPARAM:
      return typeparam_origin(parent) == NULL;

    default:
      return !typealias_is_type_node(parent);
  }
}

// An alias_descendant_fn. Checks a whole type in the lambda type `ctx` for
// undecided viewpoints.
static bool check_lambda_part_views(ast_t* node, alias_part_t part,
  pass_opt_t* opt, void* ctx)
{
  ast_t* at = (ast_t*)ctx;
  return (part != ALIAS_PART_TYPE) || (node == at) ||
    !is_checked_written_type(node) ||
    !viewpoint_report_undecided(opt, at, node);
}

bool check_written_views(pass_opt_t* opt, ast_t* ast)
{
  if(is_generic_lambda_type_def(opt->check.frame->type))
    return true;

  if(is_checked_written_type(ast) && viewpoint_report_undecided(opt, ast, ast))
    return false;

  return (ast_id(ast) != TK_NOMINAL) || !lambda_type_checked_here(ast, opt) ||
    walk_alias_descendants(ast, ast, opt, check_lambda_part_views, ast);
}

// Checks the parameter types of the eq methods that a case calls on the values
// in `pattern`. `type` is the type of the case, which has those types. Reports
// an error and returns false if the compiler can't decide whether a viewpoint
// in one of them simplifies. The type of a capture is checked where it's
// written.
static bool check_eq_views(pass_opt_t* opt, ast_t* pattern, ast_t* type)
{
  pattern = pattern_unwrap_seq(pattern);

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      return true;

    case TK_TUPLE:
    {
      ast_t* element = ast_child(pattern);

      if(ast_sibling(element) == NULL)
        return check_eq_views(opt, element, type);

      bool ok = true;

      for(ast_t* e_type = ast_child(type); element != NULL;
        element = ast_sibling(element), e_type = ast_sibling(e_type))
        ok = check_eq_views(opt, element, e_type) && ok;

      return ok;
    }

    default:
      return !viewpoint_report_undecided(opt, pattern, type);
  }
}

// Whether the type of `ast` comes from another node, which is checked for
// undecided viewpoints and tuples itself: the written type or the value of a
// declaration, the written type of a capture, or the parts of a sequence or a
// tuple.
static bool has_type_of_other_node(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_VAR:
    case TK_LET:
    case TK_PARAM:
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
    case TK_ID:
    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
    case TK_SEQ:
    case TK_TUPLE:
      return true;

    default:
      return false;
  }
}

// Whether ponyc can tell if the tuples in `type`, a union, and in the aliases
// in it are equivalent.
static bool all_tuples_decided(pass_opt_t* opt, ast_t* type)
{
  ast_t* joined;
  bool decided = type_join_equivalent_tuples(opt, JOIN_EXACT, false, type,
    &joined) != GUARD_REL_INDETERMINATE;
  ast_free_unattached(joined);
  return decided;
}

// Whether there is a tuple anywhere in `type`, or in what an alias in it leads
// to. This unfolds no alias.
static bool leads_to_tuple(ast_t* type)
{
  if((ast_id(type) == TK_TUPLETYPE) || ((ast_id(type) == TK_TYPEALIASREF) &&
    typealias_body_has_tuple((ast_t*)ast_data(type))))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(leads_to_tuple(c))
      return true;
  }

  return false;
}

// A union in `type` in which ponyc can't tell whether tuples are equivalent, or
// NULL. This looks at what each alias with type arguments stands for. An alias
// without them is checked where it's defined. `seen` has the references that
// were looked at, and `owned` what they stand for, which the result can be in.
static ast_t* undecided_union_in(pass_opt_t* opt, ast_t* type,
  alias_memo_t* seen, astlist_t** owned)
{
  ast_t* ref = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    const void* found;

    // Aliases can lead to very many others, so don't unfold them for nothing.
    if((ast_id(ast_childidx(type, 1)) == TK_NONE) ||
      alias_memo_get(seen, type, &found) || !leads_to_tuple(type))
      return NULL;

    if(!type_has_typeparamref(type) && !type_contains_thistype(type))
    {
      if(program_tuples_decided(type))
        return NULL;

      ref = type;
    }

    // A reference to itself in a recursive alias is the same one, or it has
    // other type arguments, which can't grow.
    alias_memo_put(seen, type, type);
    ast_t* unfolded = typealias_unfold_nested(type);

    if(unfolded == NULL)
      return NULL;

    *owned = astlist_push(*owned, unfolded);
    type = unfolded;
  }

  if((ast_id(type) == TK_UNIONTYPE) && !all_tuples_decided(opt, type))
    return type;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    ast_t* undecided = undecided_union_in(opt, c, seen, owned);

    if(undecided != NULL)
      return undecided;
  }

  if(ref != NULL)
    program_set_tuples_decided(ref);

  return NULL;
}

// Whether ponyc can tell which type `ref`, a reference to an alias, is if the
// type arguments in it put tuples in one union. If not, reports an error.
static bool check_alias_ref_tuples(pass_opt_t* opt, ast_t* ref)
{
  // In the body of an alias, a reference that names the type parameters of that
  // alias stands for a type only with the type arguments of a use. Each use is
  // checked.
  if(type_names_alias_typeparam(ref))
    return true;

  alias_memo_t* seen = alias_memo_create();
  astlist_t* owned = NULL;
  ast_t* undecided = undecided_union_in(opt, ref, seen, &owned);

  if(undecided != NULL)
    report_undecided_tuples_once(opt, ref, undecided);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  alias_memo_free(seen);
  return undecided == NULL;
}

// Whether there is an error for the tuples of an alias in the union `type`: at
// the alias (check_alias_ref_tuples), or in its body if it has no type
// arguments.
static bool has_undecided_alias(pass_opt_t* opt, ast_t* type)
{
  alias_memo_t* seen = alias_memo_create();
  astlist_t* owned = NULL;
  bool undecided = false;

  for(ast_t* c = ast_child(type); !undecided && (c != NULL);
    c = ast_sibling(c))
  {
    if((ast_id(c) != TK_TYPEALIASREF) || type_names_alias_typeparam(c))
      continue;

    ast_t* named = (ast_id(ast_childidx(c, 1)) == TK_NONE) ?
      typealias_body((ast_t*)ast_data(c)) : c;
    undecided = undecided_union_in(opt, named, seen, &owned) != NULL;

    // The body can be a union with such an alias, or only name one.
    if(!undecided)
      ast_free_unattached(type_join_own_tuples(opt, JOIN_EXACT, c, &undecided));
  }

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  alias_memo_free(seen);
  return undecided;
}

static ast_result_t expr_node(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;
  bool r = true;

  control_flag_jumps_away(ast);

  switch(ast_id(ast))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:      r = expr_provides(options, ast); break;

    case TK_TRAIT:
    case TK_INTERFACE:
      r = expr_provides(options, ast);
      program_trait_check_end(ast);
      break;

    case TK_PARAM:
      if((options->check.frame->module != NULL) &&
        program_default_check_end(options->check.frame->module, ast))
      {
        // Classes made while default arguments were checked wait for those
        // checks to finish.
        if(!drain_deferred_classes(options, options->check.frame->module))
          return AST_FATAL;
      }
      r = expr_param(options, ast);
      break;

    case TK_NOMINAL:
      r = expr_nominal(options, astp);

      if(r && (ast_id(*astp) == TK_NOMINAL))
        r = check_lambda_type_isects(options, *astp);

      if(r && (ast_id(ast_parent(*astp)) == TK_PROVIDES))
        r = check_provided_lambda_isects(options, *astp);
      break;
    case TK_TYPEALIASREF:
      r = check_alias_ref_constraints(options, ast) &&
        check_isect_types(options, ast) && check_alias_ref_tuples(options, ast);
      break;
    case TK_ISECTTYPE:
      r = check_isect_types(options, ast);
      break;
    case TK_ARROW:
      flatten_re_reduce_arrow(options, astp);
      break;
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:      r = expr_field(options, ast); break;
    case TK_NEW:
    case TK_BE:
    case TK_FUN:        r = expr_fun(options, ast); break;
    case TK_SEQ:        r = expr_seq(options, ast); break;
    case TK_VAR:
    case TK_LET:        r = expr_local(options, ast); break;
    case TK_BREAK:      r = expr_break(options, ast); break;
    case TK_RETURN:     r = expr_return(options, ast); break;
    case TK_IS:
    case TK_ISNT:       r = expr_identity(options, ast); break;
    case TK_ASSIGN:     r = expr_assign(options, ast); break;
    case TK_CONSUME:    r = expr_consume(options, ast); break;
    case TK_RECOVER:    r = expr_recover(options, ast); break;
    case TK_DOT:        r = expr_dot(options, astp); break;
    case TK_TILDE:      r = expr_tilde(options, astp); break;
    case TK_CHAIN:      r = expr_chain(options, astp); break;
    case TK_QUALIFY:    r = expr_qualify(options, astp); break;
    case TK_CALL:       r = expr_call(options, astp); break;
    case TK_IFDEF:
    case TK_IF:         r = expr_if(options, ast); break;
    case TK_IFTYPE_SET: r = expr_iftype(options, ast); break;
    case TK_WHILE:      r = expr_while(options, ast); break;
    case TK_REPEAT:     r = expr_repeat(options, ast); break;
    case TK_TRY_NO_CHECK:
    case TK_TRY:        r = expr_try(options, ast); break;
    case TK_DISPOSING_BLOCK:
                        r = expr_disposing_block(options, ast); break;
    case TK_MATCH:      r = expr_match(options, ast); break;
    case TK_CASES:      r = expr_cases(options, ast); break;
    case TK_CASE:       r = expr_case(options, ast); break;
    case TK_MATCH_CAPTURE:
                        r = expr_match_capture(ast); break;
    case TK_TUPLE:      r = expr_tuple(options, ast); break;
    case TK_ARRAY:      r = expr_array(options, astp); break;

    case TK_DONTCARE:
    case TK_DONTCAREREF:
                        r = expr_dontcare(options, ast); break;
    case TK_TYPEREF:
      r = expr_typeref(options, astp);

      // A constructor call, for example, can name an alias of a class. `ast` is
      // still the reference if that made a call of it.
      if(r && (ast_type(ast) != NULL) &&
        (ast_id(ast_type(ast)) == TK_TYPEALIASREF))
        r = check_alias_ref_tuples(options, ast_type(ast));

      break;
    case TK_VARREF:
    case TK_LETREF:     r = expr_localref(options, ast); break;
    case TK_PARAMREF:   r = expr_paramref(options, ast); break;

    case TK_THIS:       r = expr_this(options, ast); break;
    case TK_TRUE:
    case TK_FALSE:      r = expr_literal(options, ast, "Bool"); break;
    case TK_COMPILE_INTRINSIC:
                        r = expr_compile_intrinsic(options, ast); break;
    case TK_LOCATION:   r = expr_location(options, ast); break;
    case TK_ADDRESS:    r = expr_addressof(options, ast); break;
    case TK_DIGESTOF:   r = expr_digestof(options, ast); break;

    case TK_AS:
      // This comes first, because expr_as copies the type.
      if(viewpoint_report_undecided(options, ast_childidx(ast, 1),
        ast_childidx(ast, 1)))
      {
        ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
        return AST_ERROR;
      }

      if(!expr_as(options, astp))
        return AST_FATAL;
      break;

    case TK_OBJECT:
      if(!expr_object(options, astp))
        return AST_FATAL;
      break;

    case TK_LAMBDACAPTURES:
      ast_unscope(ast);
      break;

    case TK_LAMBDACAPTURE:
      r = expr_lambdacapture(options, ast);
      break;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
      if(!expr_lambda(options, astp))
        return AST_FATAL;
      break;

    case TK_UNIONTYPE:
      // In a part of a type, fold_union doesn't open an alias.
      if(!fold_union(options, astp) || ((ast_id(*astp) == TK_UNIONTYPE) &&
        type_join_keeps_aliases(*astp) && !all_tuples_decided(options, *astp)))
      {
        // An alias in it can have an error for the same tuples. If there is no
        // error yet, it comes when the definition of the alias is checked.
        if(!has_undecided_alias(options, *astp))
          report_undecided_tuples(options, *astp, *astp);

        r = errors_get_count(options->check.errors) == 0;
      }
      break;

    case TK_INT:
      // Integer literals can be integers or floats
      make_literal_type(ast);
      break;

    case TK_FLOAT:
      make_literal_type(ast);
      break;

    case TK_STRING:
      if(ast_id(ast_parent(ast)) == TK_MODULE)
        return AST_OK;

      r = expr_literal(options, ast, "String");
      break;

    case TK_FFICALL:
      r = expr_ffi(options, ast);

    default: {}
  }

  if(!r)
  {
    pony_assert(errors_get_count(options->check.errors) > 0);
    return AST_ERROR;
  }

  if(!check_written_views(options, *astp))
    return AST_ERROR;

  if(!check_control_value(options, *astp))
    return AST_ERROR;

  ast_t* type = ast_type(*astp);

  // A type argument can put a type parameter in the place of one that has an
  // explicit capability in the type of a field or a method.
  if(type_report_undecided_cap(options, *astp, type))
  {
    ast_settype(*astp, ast_from(*astp, TK_ERRORTYPE));
    return AST_ERROR;
  }

  bool decided = true;

  if((ast_id(*astp) == TK_CASE) && (type != NULL) && !is_typecheck_error(type))
    decided = check_eq_views(options, ast_child(*astp), type);
  else if(!has_type_of_other_node(*astp))
    decided = !viewpoint_report_undecided(options, *astp, type);

  if(!decided)
  {
    ast_settype(*astp, ast_from(*astp, TK_ERRORTYPE));
    return AST_ERROR;
  }

  // check_control_value has completed it, unless more types can follow.
  pony_assert((type == NULL) || (ast_id(type) != TK_UNIONTYPE) ||
    !ast_checkflag(type, AST_FLAG_GATHERED_UNION) ||
    control_is_elseif(*astp) || (ast_id(*astp) == TK_CASES));

  // This keeps the members that only a type argument needs, because the type of
  // an expression can become one. It keeps the aliases as they're written,
  // except in a union in which it joins equivalent tuples.
  if((type != NULL) && !fold_expr_type(&type, options) &&
    !has_type_of_other_node(*astp))
  {
    // The type can come from a place that has an error for it, and many
    // expressions can have that type.
    report_undecided_tuples_once(options, *astp, ast_type(*astp));
    ast_settype(*astp, ast_from(*astp, TK_ERRORTYPE));
    return AST_ERROR;
  }

  return AST_OK;
}

ast_result_t pass_expr(ast_t** astp, pass_opt_t* options)
{
  if(options->check.expr_fatal)
    return AST_FATAL;

  ast_result_t r = expr_node(astp, options);

  if(r == AST_FATAL)
  {
    pony_assert(errors_get_count(options->check.errors) > 0);
    options->check.expr_fatal = true;
  }

  return r;
}
