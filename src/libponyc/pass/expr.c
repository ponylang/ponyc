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

bool is_method_result(typecheck_t* t, ast_t* ast)
{
  if(ast == t->frame->method_body)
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

  return is_method_result(t, parent);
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

// Adds the element at `index` of each tuple with `count` elements in `type` to
// `elems`, a union, unless it's there already.
static void add_tuple_elems(ast_t* type, size_t count, size_t index,
  ast_t* elems)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    {
      if(ast_childcount(type) != count)
        return;

      ast_t* elem = ast_childidx(type, index);

      for(ast_t* e = ast_child(elems); e != NULL; e = ast_sibling(e))
      {
        if(type_same_tree(e, elem))
          return;
      }

      ast_append(elems, ast_dup(elem));
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        add_tuple_elems(c, count, index, elems);

      return;

    case TK_ARROW:
      add_tuple_elems(ast_childidx(type, 1), count, index, elems);
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
        add_tuple_elems(unfolded, count, index, elems);

      ast_free_unattached(unfolded);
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

      // As the type of a value, a union can have fewer tuples.
      ast_t* folded = fold_antecedent(antecedent, opt);
      ast_t* elems = ast_from(antecedent, TK_UNIONTYPE);
      add_tuple_elems(folded, ast_childcount(parent), ast_index(ast), elems);

      if(folded != antecedent)
        ast_free_unattached(folded);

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

// Whether `type` has an arrow with a tuple, a union or an intersection written
// directly on its right side. The definition of an alias can, and so can a type
// argument that leads to a recursive alias (viewpoint_reduce). Any other type
// has an arrow to each member instead.
static bool has_viewpoint_of_members(ast_t* type)
{
  bool viewed = false;

  while(ast_id(type) == TK_ARROW)
  {
    viewed = true;
    type = ast_childidx(type, 1);
  }

  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE) &&
    (ast_id(type) != TK_TUPLETYPE))
    return false;

  if(viewed)
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(has_viewpoint_of_members(child))
      return true;
  }

  return false;
}

// What a union is folded for.
typedef enum
{
  // The type of a value where no type argument needs the stated type. A value
  // of `(C ref | C box)` is a value of `C box`, so ordinary subtyping decides
  // which members are redundant.
  FOLD_VALUE,
  // The type of a field, a parameter, a local, a capture or an array element,
  // before the alias step. Like FOLD_EXACT, but none of them can hold an
  // ephemeral value, so `(C iso^ | C val)` doesn't need `C iso^`.
  FOLD_HELD,
  // A type that is a constraint or a type argument, or can become one, as the
  // type of an expression can. The member that stays has to admit every type
  // that the redundant one does: `C box` doesn't admit `C ref`.
  FOLD_EXACT
} fold_use_t;

// Whether `type`, or a member or an element of it, has a `^` that matters:
// `C ref^` is the same type as `C ref`.
static bool has_ephemeral_rec(ast_t* type, alias_memo_t** memo)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      token_id cap = type_cap(type);
      token_id eph = type_eph(type);
      cap_aliasing(&cap, &eph);
      return eph == TK_EPHEMERAL;
    }

    case TK_TYPEPARAMREF:
      return ast_id(ast_childidx(type, 2)) == TK_EPHEMERAL;

    case TK_ARROW:
      return has_ephemeral_rec(ast_childidx(type, 1), memo);

    case TK_TYPEALIASREF:
    {
      const void* found;

      if(alias_memo_get(*memo, type, &found))
        return found != NULL;

      ast_t* unfolded = typealias_unfold_nested(type);
      bool result = (unfolded != NULL) && has_ephemeral_rec(unfolded, memo);
      ast_free_unattached(unfolded);
      alias_memo_add(memo, type, result ? type : NULL);
      return result;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(has_ephemeral_rec(c, memo))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static bool has_ephemeral(ast_t* type)
{
  alias_memo_t* memo = NULL;
  bool result = has_ephemeral_rec(type, &memo);
  alias_memo_free(memo);
  return result;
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

// Whether no type with the definition `def` is a subtype of one with the
// definition `other`, if both can be in a union. Only a type with the same
// definition is a subtype of a concrete type, except for a bare type and
// `Pointer[None]`, which can't be in a union. Most pairs in a large union of
// classes are like that, and this is cheaper than the subtype check. A NULL
// definition is unknown.
static bool defs_are_unrelated(ast_t* def, ast_t* other)
{
  return (def != NULL) && (other != NULL) && (def != other) &&
    (ast_id(other) != TK_TRAIT) && (ast_id(other) != TK_INTERFACE);
}

// Whether a union that has `other` doesn't need `member`.
static bool is_redundant(ast_t* member, ast_t* other, fold_use_t use,
  bool* indeterminate, pass_opt_t* opt)
{
  if(indeterminate != NULL)
    *indeterminate = false;

  // The subtype check can't compare such an arrow.
  if(has_viewpoint_of_members(member) || has_viewpoint_of_members(other))
    return false;

  if(!typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE, member, other,
    indeterminate, opt))
    return false;

  return (use == FOLD_VALUE) ||
    is_subtype_constraint(member, other, NULL, opt) ||
    ((use == FOLD_HELD) && has_ephemeral(member));
}

// Whether `type` is in an element of a tuple or in a type argument.
static bool is_in_tuple_or_typearg(ast_t* type)
{
  ast_t* parent = ast_parent(type);

  while((parent != NULL) && ((ast_id(parent) == TK_UNIONTYPE) ||
    (ast_id(parent) == TK_ISECTTYPE) || (ast_id(parent) == TK_ARROW)))
    parent = ast_parent(parent);

  return (parent != NULL) && ((ast_id(parent) == TK_TUPLETYPE) ||
    (ast_id(parent) == TK_TYPEARGS));
}

// Removes the members of the union `*astp` that it doesn't need, and joins
// equivalent tuples. Returns whether that changed the type. When `replaced` is
// non-NULL, sets `*replaced` to true if `*astp` is replaced via ast_replace.
static bool fold_union(pass_opt_t* opt, ast_t** astp, fold_use_t use,
  bool* indeterminate, bool* replaced)
{
  ast_t* ast = *astp;
  bool changed = false;
  bool union_indet = false;
  bool saved_isect = opt->check.in_isect_norm;
  bool preserve_isects = (use == FOLD_EXACT) &&
    isect_checks_deferred_at(opt, ast);

  if(!saved_isect && (use == FOLD_EXACT) &&
    viewpoint_entity_has_restricted_this(opt) && type_in_value_isect(ast))
    opt->check.in_isect_norm = true;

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

      bool indet_ji = false;
      bool indet_ij = false;

      if(!defs_are_unrelated(defs[j], defs[i]) &&
        is_redundant(members[j], members[i], use,
          (indeterminate != NULL) ? &indet_ji : NULL, opt) &&
        !(preserve_isects &&
          isect_member_must_keep(members[j], members[i], opt)))
        redundant = j;
      else if(!defs_are_unrelated(defs[i], defs[j]) &&
        is_redundant(members[i], members[j], use,
          (indeterminate != NULL) ? &indet_ij : NULL, opt) &&
        !(preserve_isects &&
          isect_member_must_keep(members[i], members[j], opt)))
        redundant = i;
      else
      {
        if(indet_ji || indet_ij)
          union_indet = true;

        continue;
      }

      ast_remove(members[redundant]);
      members[redundant] = NULL;
      changed = true;
    }
  }

  // An earlier indeterminate comparison may have involved a member dropped in
  // a later iteration; re-check surviving pairs so dropped members don't
  // leave a stale indeterminate flag.
  if(union_indet && changed && (ast_sibling(ast_child(ast)) != NULL))
  {
    union_indet = false;

    for(size_t i = 0; !union_indet && (i < count); i++)
    {
      if(members[i] == NULL)
        continue;

      for(size_t j = i + 1; !union_indet && (j < count); j++)
      {
        if(members[j] == NULL)
          continue;

        bool indet_ji = false;
        bool indet_ij = false;

        if(!defs_are_unrelated(defs[j], defs[i]))
          is_redundant(members[j], members[i], use, &indet_ji, opt);

        if(!indet_ji && !defs_are_unrelated(defs[i], defs[j]))
          is_redundant(members[i], members[j], use, &indet_ij, opt);

        if(indet_ji || indet_ij)
          union_indet = true;
      }
    }
  }

  ponyint_pool_free_size(size, members);
  ponyint_pool_free_size(size, defs);

  // The subtype check can't compare a viewpoint of a whole tuple, union or
  // intersection (see is_redundant). Also skip joining when preserving
  // deferred intersections so tuple joining can't drop an unchecked member.
  bool can_join = true;

  for(ast_t* c = ast_child(ast); can_join && (c != NULL); c = ast_sibling(c))
    can_join = !has_viewpoint_of_members(c) &&
      !(preserve_isects && isect_member_must_keep(c, NULL, opt));

  // Joining is also right for the body of an alias. A capability, a `!`, a `^`
  // or a viewpoint on a reference to the alias does the same to the union of
  // two elements as to each of them.
  ast_t* joined = can_join ? type_join_equivalent_tuples(opt,
    use != FOLD_VALUE, is_in_tuple_or_typearg(ast), ast) : NULL;

  if(joined != NULL)
  {
    ast_replace(astp, joined);

    if(replaced != NULL)
      *replaced = true;

    ast_t* next;

    for(ast_t* c = ast_child(*astp); (use != FOLD_VALUE) && (c != NULL);
      c = next)
    {
      next = ast_sibling(c);

      if(ast_id(c) == TK_TUPLETYPE)
        fold_unions(&c, opt);
    }

    // A member of a union or an alias in `ast` is now a member of `joined`, and
    // can make another one redundant. A joined tuple can be joined with one
    // that its parts couldn't be joined with.
    fold_union(opt, astp, use, indeterminate, replaced);
    opt->check.in_isect_norm = saved_isect;
    return true;
  }

  child = ast_child(ast);

  if(ast_sibling(child) == NULL)
  {
    ast_setflag(child, AST_FLAG_WRITTEN_AS_UNION);
    ast_replace(astp, child);

    if(replaced != NULL)
      *replaced = true;

    if(keeps_not_constructable(*astp))
      ast_setflag(*astp, AST_FLAG_NOT_CONSTRUCTABLE);

    changed = true;
  } else if((indeterminate != NULL) && union_indet) {
    *indeterminate = true;
  }

  opt->check.in_isect_norm = saved_isect;
  return changed;
}

void fold_unions(ast_t** astp, pass_opt_t* opt)
{
  ast_t* next;

  for(ast_t* child = ast_child(*astp); child != NULL; child = next)
  {
    next = ast_sibling(child);
    fold_unions(&child, opt);
  }

  if(ast_id(*astp) == TK_UNIONTYPE)
    fold_union(opt, astp, FOLD_EXACT, NULL, NULL);
}

// The folded body of `ref`, a reference to an alias, or NULL if folding doesn't
// change it.
typedef struct value_fold_t
{
  ast_t* ref;
  size_t hash;
  bool in_isect_norm;
  bool indeterminate;
  ast_t* folded;
} value_fold_t;

static size_t value_fold_hash(value_fold_t* f)
{
  return f->hash;
}

static bool value_fold_cmp(value_fold_t* a, value_fold_t* b)
{
  return (a->hash == b->hash) && (a->in_isect_norm == b->in_isect_norm) &&
    type_same_tree(a->ref, b->ref);
}

static void value_fold_free(value_fold_t* f)
{
  ast_free(f->ref);
  ast_free_unattached(f->folded);
  POOL_FREE(value_fold_t, f);
}

// The aliases that one fold has been through. If each of a chain of aliases
// names the one below it twice, folding every use would take exponential
// time.
DECLARE_HASHMAP(value_folds, value_folds_t, value_fold_t);
DEFINE_HASHMAP(value_folds, value_folds_t, value_fold_t, value_fold_hash,
  value_fold_cmp, value_fold_free);

typedef struct fold_search_t
{
  value_folds_t done;
  fold_use_t use;
  // Whether the fold in progress replaced an alias that typealias_unfold makes
  // flat.
  bool replaced_flat;
  // When non-NULL, set to true if a subtype check leaves a union fold
  // indeterminate.
  bool* indeterminate;
} fold_search_t;

static bool fold_value_alias(ast_t** astp, fold_search_t* folds,
  pass_opt_t* opt);

// Fold the union in `*astp`, or the unions in the members and elements that
// it's made of, for `folds->use`. If `folds` is NULL, folds them as FOLD_EXACT
// and leaves the aliases as they are, except in a union in which this joins
// equivalent tuples. Returns whether that changed the type.
static bool fold_value_type(ast_t** astp, fold_search_t* folds, pass_opt_t* opt)
{
  fold_use_t use = (folds != NULL) ? folds->use : FOLD_EXACT;
  bool changed = false;
  ast_t* next;

  switch(ast_id(*astp))
  {
    case TK_ISECTTYPE:
    {
      bool saved_isect = opt->check.in_isect_norm;
      opt->check.in_isect_norm = true;

      for(ast_t* child = ast_child(*astp); child != NULL; child = next)
      {
        next = ast_sibling(child);

        if(fold_value_type(&child, folds, opt))
          changed = true;
      }

      opt->check.in_isect_norm = saved_isect;
      return changed;
    }

    case TK_UNIONTYPE:
    {
      bool* outer_indet = (folds != NULL) ? folds->indeterminate : NULL;
      astlist_t* indet_children = NULL;

      for(ast_t* child = ast_child(*astp); child != NULL; child = next)
      {
        next = ast_sibling(child);
        bool c_indet = false;

        if(outer_indet != NULL)
          folds->indeterminate = &c_indet;

        if(fold_value_type(&child, folds, opt))
          changed = true;

        if(c_indet)
          indet_children = astlist_push(indet_children, child);
      }

      if(outer_indet != NULL)
        folds->indeterminate = outer_indet;

      bool replaced = false;

      if(fold_union(opt, astp, use, outer_indet, &replaced))
        changed = true;

      if((outer_indet != NULL) && (indet_children != NULL) && !*outer_indet)
      {
        if(!replaced)
        {
          // fold_union mutated *astp in place, so surviving child pointers are
          // original unfreed nodes.
          for(ast_t* c = ast_child(*astp); c != NULL; c = ast_sibling(c))
          {
            if(astlist_find(indet_children, c) != NULL)
            {
              *outer_indet = true;
              break;
            }
          }
        } else {
          // fold_union replaced *astp (single-survivor collapse or tuple
          // joining); re-check the replacement (alias folds hit folds->done).
          fold_value_type(astp, folds, opt);
        }
      }

      astlist_free(indet_children);
      return changed;
    }

    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(*astp); child != NULL; child = next)
      {
        next = ast_sibling(child);

        if(fold_value_type(&child, folds, opt))
          changed = true;
      }

      return changed;

    case TK_ARROW:
    {
      ast_t* right = ast_childidx(*astp, 1);
      return fold_value_type(&right, folds, opt);
    }

    case TK_TYPEALIASREF:
      return (folds != NULL) && fold_value_alias(astp, folds, opt);

    default:
      return false;
  }
}

// Replace `*astp`, a reference to an alias, by the alias's folded body, if
// folding changes the body. The alias itself keeps the members that a
// constraint or a type argument needs. Without AST_FLAG_FOLDS_AS_VALUE, folding
// doesn't change a reference without a capability to an alias without type
// parameters. For another one it depends on the type arguments: `type Id[A] is
// A` can stand for any union. It also depends on the capability: with
// `class C is T`, a type needs both members of `(C val | T ref)`, but not once
// a capability makes them `C box` and `T box`.
static bool fold_value_alias(ast_t** astp, fold_search_t* folds,
  pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(*astp);

  if(ast_id(ast_childidx(def, 1)) == TK_NONE)
  {
    if((folds->indeterminate == NULL) &&
      (ast_id(ast_childidx(*astp, 2)) == TK_NONE) &&
      !ast_checkflag(def, AST_FLAG_FOLDS_AS_VALUE))
      return false;
  }
  else if(ast_id(typealias_body(def)) == TK_NOMINAL)
  {
    return false;
  }

  size_t hash = type_tree_hash(*astp) * 31 + (size_t)opt->check.in_isect_norm;
  value_fold_t key = {*astp, hash, opt->check.in_isect_norm, false, NULL};
  size_t index = HASHMAP_UNKNOWN;
  value_fold_t* known = value_folds_get(&folds->done, &key, &index);

  if(known == NULL)
  {
    // The method that a partial application uses can depend on how the members
    // of an intersection are grouped. So can the methods that a call uses, if
    // they don't all have the same number of parameters. TODO(#4088, #7243): use
    // typealias_unfold when the groups don't matter.
    ast_t* body = typealias_unfold_nested(*astp);

    if(body == NULL)
      return false;

    bool outer = folds->replaced_flat;
    bool* outer_indet = folds->indeterminate;
    bool alias_indet = false;
    folds->replaced_flat = false;
    folds->indeterminate = (outer_indet != NULL) ? &alias_indet : NULL;
    bool folded = fold_value_type(&body, folds, opt);

    if(folds->replaced_flat)
    {
      // The body now has the whole type of an alias in place of its name, and
      // the size of that could double with each level of aliases.
      ast_free_unattached(body);
      alias_indet = false;
      body = typealias_unfold(*astp);
      folded = (body != NULL) && fold_value_type(&body, folds, opt);
    }

    folds->replaced_flat = outer;
    folds->indeterminate = outer_indet;
    known = POOL_ALLOC(value_fold_t);
    *known = key;
    known->ref = ast_dup(*astp);
    known->indeterminate = alias_indet;

    if(folded)
      known->folded = body;
    else
      ast_free_unattached(body);

    value_folds_put(&folds->done, known);
  }

  if((folds->indeterminate != NULL) && known->indeterminate)
    *folds->indeterminate = true;

  if(known->folded == NULL)
    return false;

  if(typealias_unfolds_flat(*astp))
    folds->replaced_flat = true;

  ast_replace(astp, ast_dup(known->folded));
  return true;
}

static bool fold_for(ast_t** astp, fold_use_t use, bool* indeterminate,
  pass_opt_t* opt)
{
  if(indeterminate != NULL)
    *indeterminate = false;

  if((ast_id(*astp) == TK_NOMINAL) || (ast_id(*astp) == TK_TYPEPARAMREF))
    return false;

  fold_search_t folds;
  value_folds_init(&folds.done, 0);
  folds.use = use;
  folds.replaced_flat = false;
  folds.indeterminate = indeterminate;
  bool changed = fold_value_type(astp, &folds, opt);
  value_folds_destroy(&folds.done);
  return changed;
}

bool fold_value(ast_t** astp, pass_opt_t* opt)
{
  return fold_for(astp, FOLD_VALUE, NULL, opt);
}

// Whether `type` is a union, or has one in a member or an element, and has a
// `^` that matters or an alias. An alias can have both.
static bool can_fold_as_held(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
      return true;

    case TK_ARROW:
      return can_fold_as_held(ast_childidx(type, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(can_fold_as_held(c) ||
          ((ast_id(type) == TK_UNIONTYPE) && has_ephemeral(c)))
          return true;
      }

      return false;

    default:
      return false;
  }
}

ast_t* fold_as_held(ast_t* type, pass_opt_t* opt)
{
  if(!can_fold_as_held(type))
    return type;

  ast_t* folded = ast_dup(type);

  if(fold_for(&folded, FOLD_HELD, NULL, opt))
    return folded;

  ast_free_unattached(folded);
  return type;
}

ast_t* fold_as_value_noting_indeterminate(ast_t* type, bool* indeterminate,
  pass_opt_t* opt)
{
  if(indeterminate != NULL)
    *indeterminate = false;

  if((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEPARAMREF))
    return type;

  ast_t* folded = ast_dup(type);

  if(fold_for(&folded, FOLD_VALUE, indeterminate, opt))
    return folded;

  ast_free_unattached(folded);
  return type;
}

ast_t* fold_as_value(ast_t* type, pass_opt_t* opt)
{
  return fold_as_value_noting_indeterminate(type, NULL, opt);
}

static bool is_bool_value_seen(ast_t* type, astlist_t* seen)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool result = (unfolded != NULL) && is_bool_value_seen(unfolded, seen);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!is_bool_value_seen(c, seen))
          return false;
      }

      return true;

    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(is_bool_value_seen(c, seen))
          return true;
      }

      return false;

    case TK_ARROW:
      return is_bool_value_seen(ast_childidx(type, 1), seen);

    case TK_TYPEPARAMREF:
    {
      ast_t* root = typeparam_root((ast_t*)ast_data(type));

      if(astlist_find(seen, root) != NULL)
        return false;

      ast_t* constraint = typeparam_constraint(type);

      if(constraint == NULL)
        return false;

      seen = astlist_push(seen, root);
      bool result = is_bool_value_seen(constraint, seen);
      ast_t* popped;
      astlist_pop(seen, &popped);
      return result;
    }

    default:
      return is_bool(type);
  }
}

bool is_bool_value(ast_t* type)
{
  return is_bool_value_seen(type, NULL);
}

bool folds_as_value(ast_t* type, pass_opt_t* opt)
{
  ast_t* folded = fold_as_value(type, opt);

  if(folded == type)
    return false;

  ast_free_unattached(folded);
  return true;
}

// `type`, an expected type, as the type of a value, as fold_as_value gives it.
// If it's a union of types to choose from (see is_one_of_types), folds each of
// them on its own, because a type from one tuple doesn't make one from another
// tuple redundant.
static ast_t* fold_antecedent(ast_t* type, pass_opt_t* opt)
{
  if(!is_one_of_types(type))
    return fold_as_value(type, opt);

  ast_t* result = ast_dup(type);
  ast_t* next;
  bool changed = false;

  for(ast_t* c = ast_child(result); c != NULL; c = next)
  {
    next = ast_sibling(c);
    changed = fold_value(&c, opt) || changed;
  }

  if(changed)
    return result;

  ast_free_unattached(result);
  return type;
}

// `type`, from antecedent_type, as the type of a value. It can come from a type
// argument, which keeps members that a value doesn't need.
static ast_t* antecedent_of_value(ast_t* type, ast_t** out_owner,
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
  return antecedent_of_value(type, out_owner, opt);
}

ast_t* find_antecedent_type_with_ffi(pass_opt_t* opt, ast_t* ast,
  ast_t** out_owner, antecedent_call_target_t* call_target)
{
  if(call_target != NULL)
    *call_target = ANTECEDENT_TARGET_NONE;

  ast_t* type = antecedent_type(opt, ast, NULL, out_owner, true, NULL,
    call_target);
  return antecedent_of_value(type, out_owner, opt);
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

  if(control_combine_bare_branches(opt, ast) &&
    control_value_type_ok(opt, ast))
    return true;

  // The error type stops an enclosing expression from reporting a second error
  // for this value.
  ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
  return false;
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

      if(r && (ast_id(ast_parent(*astp)) == TK_PROVIDES))
        r = check_provided_lambda_isects(options, *astp);
      break;
    case TK_TYPEALIASREF:
      r = check_alias_ref_constraints(options, ast) &&
        check_isect_types(options, ast);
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
    case TK_TYPEREF:    r = expr_typeref(options, astp); break;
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
      fold_union(options, astp, FOLD_EXACT, NULL, NULL);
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

  // This keeps the members that only a type argument needs, because the type of
  // an expression can become one. It keeps the aliases as they're written,
  // except in a union in which it joins equivalent tuples.
  if(type != NULL)
    fold_value_type(&type, NULL, options);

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
