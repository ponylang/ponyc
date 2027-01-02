#include "postfix.h"
#include "reference.h"
#include "literal.h"
#include "call.h"
#include "infer.h"
#include "lambda.h"
#include "../ast/id.h"
#include "../pkg/package.h"
#include "../pass/expr.h"
#include "../pass/names.h"
#include "../pass/sugar.h"
#include "../type/alias.h"
#include "../type/reify.h"
#include "../type/assemble.h"
#include "../type/intersect.h"
#include "../type/lookup.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
#include "../type/subtype.h"
#include "ponyassert.h"
#include <string.h>
#include <stdlib.h>

static bool is_method_called(pass_opt_t* opt, ast_t* ast)
{
  ast_t* parent = ast_parent(ast);

  switch(ast_id(parent))
  {
    case TK_QUALIFY:
      return is_method_called(opt, parent);

    case TK_CALL:
    case TK_ADDRESS:
      return true;

    default: {}
  }

  ast_error(opt->check.errors, ast,
    "can't reference a method without calling it");
  return false;
}

ast_t* typeparam_constructor_result(pass_opt_t* opt, ast_t* type, token_id cap,
  ast_t* ast, bool* bare_error)
{
  if(bare_error != NULL)
    *bare_error = false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* result = ast_dup(type);

      type_convert(result, CAPENTRY_CONSTRUCTOR, cap, cap, TK_NONE,
        type_eph(result), ast);

      token_id eph = cap_tracks_eph(type_cap(result)) ? TK_EPHEMERAL : TK_NONE;
      type_set_eph(result, eph);
      typeparam_canonicalize_explicit_cap(result, ast);

      if(type_report_refused_cap(opt, ast, result))
      {
        ast_free_unattached(result);

        if(bare_error != NULL)
          *bare_error = true;

        return NULL;
      }

      return result;
    }

    case TK_ARROW:
      return typeparam_constructor_result(opt, ast_childidx(type, 1), cap, ast,
        bare_error);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = typeparam_constructor_result(opt, unfolded, cap, ast,
        bare_error);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return NULL;
  }
}

static bool constructor_type(pass_opt_t* opt, ast_t* ast, token_id cap,
  ast_t* type, ast_t** resultp)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      switch(ast_id(def))
      {
        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
          ast_setid(ast, TK_NEWREF);
          break;

        case TK_ACTOR:
          ast_setid(ast, TK_NEWBEREF);
          break;

        case TK_TYPE:
          ast_error(opt->check.errors, ast,
            "can't call a constructor on a type alias: %s",
            ast_print_type(type, opt->strtab));
          return false;

        case TK_INTERFACE:
          ast_error(opt->check.errors, ast,
            "can't call a constructor on an interface: %s",
            ast_print_type(type, opt->strtab));
          return false;

        case TK_TRAIT:
          ast_error(opt->check.errors, ast,
            "can't call a constructor on a trait: %s",
            ast_print_type(type, opt->strtab));
          return false;

        default:
          pony_assert(0);
          return false;
      }
      return true;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(!is_constructable(def))
      {
        ast_error(opt->check.errors, ast,
          "can't call a constructor on type parameter %s, because its "
          "constraint isn't constructable", ast_name(ast_child(def)));
        explain_not_constructable(def, opt);
        return false;
      }

      // Alter the return type of the method.
      bool bare_error = false;
      ast_t* made = typeparam_constructor_result(opt, type, cap, ast,
        &bare_error);

      if(bare_error)
        return false;

      if(made != NULL)
        ast_replace(resultp, made);

      // This could this be an actor.
      ast_setid(ast, TK_NEWBEREF);
      return true;
    }

    case TK_TYPEALIASREF:
    {
      // Unfold the alias and re-dispatch.
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = constructor_type(opt, ast, cap, unfolded, resultp);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      return constructor_type(opt, ast, cap, right, resultp);
    }

    case TK_UNIONTYPE:
    {
      ast_error(opt->check.errors, ast,
        "can't call a constructor on a type union: %s",
        ast_print_type(type, opt->strtab));
      return false;
    }

    case TK_ISECTTYPE:
    {
      ast_error(opt->check.errors, ast,
        "can't call a constructor on a type intersection: %s",
        ast_print_type(type, opt->strtab));
      return false;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

// `method` is `source` with the type arguments of the receiver of `ast`, and
// with the type of the receiver for `this`.
static bool method_access(pass_opt_t* opt, ast_t* ast, ast_t* method,
  ast_t* source)
{
  AST_GET_CHILDREN(method, cap, id, typeparams, params, result);

  switch(ast_id(method))
  {
    case TK_NEW:
    {
      AST_GET_CHILDREN(ast, left, right);
      ast_t* type = ast_type(left);

      if(is_typecheck_error(type))
        return false;

      if(!constructor_type(opt, ast, ast_id(cap), type, &result))
        return false;

      break;
    }

    case TK_BE:
      ast_setid(ast, TK_BEREF);
      break;

    case TK_FUN:
      ast_setid(ast, TK_FUNREF);
      break;

    default:
      pony_assert(0);
      return false;
  }

  if(!is_method_called(opt, ast))
  {
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return false;
  }

  ast_settype(ast, type_for_fun(method, source));
  return true;
}

// The type in the definition of `method` for its parameter at `index`, or NULL
// if it doesn't have one there.
static ast_t* own_param_type(deferred_reification_t* method, size_t index)
{
  ast_t* param = ast_childidx(ast_childidx(method->ast, 3), index);
  return (param != NULL) ? ast_childidx(param, 1) : NULL;
}

// Adds what each method of `method` returns, or takes for the parameter at
// `*index` if that isn't NULL.
static void add_joined_info(pass_opt_t* opt, errorframe_t* frame,
  deferred_reification_t* method, size_t* index)
{
  ast_t* type = (index != NULL) ? own_param_type(method, *index) :
    ast_childidx(method->ast, 4);

  if(type != NULL)
  {
    ast_t* r_type = deferred_reify_for_check(method, type, opt);
    ast_error_frame(frame, type, "this %s %s",
      (index != NULL) ? "takes" : "returns",
      ast_print_type(r_type, opt->strtab));
    ast_free_unattached(r_type);
  }

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
    add_joined_info(opt, frame, o->method, index);
}

void add_joined_param_info(pass_opt_t* opt, errorframe_t* frame,
  deferred_reification_t* method, size_t index)
{
  add_joined_info(opt, frame, method, &index);
}

// Whether `arg`, which has no types yet, has a lambda that gets a type from the
// parameter that `arg` is for.
static bool takes_lambda_types(ast_t* arg)
{
  if(!infer_needs_antecedent_type(arg))
    return false;

  token_id id = ast_id(arg);

  if((id == TK_LAMBDA) || (id == TK_BARELAMBDA))
    return true;

  for(ast_t* child = ast_child(arg); child != NULL; child = ast_sibling(child))
  {
    if(takes_lambda_types(child))
      return true;
  }

  return false;
}

const char* why_not_combined(join_conflict_t conflict)
{
  switch(conflict)
  {
    case JOIN_UNDECIDED:
      return ", but ponyc can't tell whether those types can be combined into "
        "one type";

    case JOIN_TOO_MANY:
      return " that have too many combinations to check";

    default:
      return " that can't be combined into one type";
  }
}

void report_no_context_type(pass_opt_t* opt, ast_t* id, ast_t* arg,
  ast_t* type, deferred_reification_t* method, size_t index,
  join_conflict_t conflict)
{
  const char* name = ast_name(id);
  const char* advice;

  switch(ast_id(arg))
  {
    case TK_ARRAY:
      advice = "write the type of the elements, as in [as T: ...], or give the "
        "receiver one of the types first";
      break;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
      advice = ast_has_annotation(arg, PARTIAL_APP_ANNOTATION, opt->strtab) ?
        "assign the partial application to a variable with a type first, or "
        "give the receiver one of the types first" :
        "write all types and capabilities of the lambda, or give the receiver "
        "one of the types first";
      break;

    default:
      advice = "give the argument a type of its own, or give the receiver one "
        "of the types first";
  }

  errorframe_t frame = NULL;
  ast_error_frame(&frame, arg, "can't get a type for this argument from the "
    "'%s' methods of %s: they take types for parameter " __zu "%s", name,
    ast_print_type(type, opt->strtab), index + 1, why_not_combined(conflict));
  add_joined_info(opt, &frame, method, &index);
  ast_error_frame(&frame, arg, "%s", advice);
  errorframe_report(&frame, opt->check.errors);
}

// Whether `eq` returns a Bool, whichever method a value has. A value of a union
// can have the method of any member. One of an intersection has a single
// method, which follows every member's. If the answer is yes, `*result` is the
// type that it returns. The caller frees it in each case.
static guard_rel_t eq_bool_result(deferred_reification_t* eq, ast_t* pattern,
  ast_t** result, pass_opt_t* opt)
{
  *result = deferred_reify(eq, ast_childidx(eq->ast, 4), opt);
  guard_rel_t rel = is_bool_value(*result, pattern, opt);

  for(deferred_other_t* o = eq->others; o != NULL; o = o->next)
  {
    ast_t* other;
    guard_rel_t other_rel = eq_bool_result(o->method, pattern, &other, opt);

    if(o->members_of == TK_UNIONTYPE)
    {
      rel = guard_rel_and(rel, other_rel);
    } else {
      if(rel != GUARD_REL_YES)
      {
        ast_t* swap = *result;
        *result = other;
        other = swap;
      }

      rel = guard_rel_or(rel, other_rel);
    }

    ast_free_unattached(other);
  }

  return rel;
}

bool check_joined_eq(pass_opt_t* opt, ast_t* pattern, ast_t* type,
  deferred_reification_t* method, ast_t* r_method)
{
  if(method->others == NULL)
    return true;

  join_conflict_t conflict = deferred_reify_result_conflict(method, opt);
  bool result = conflict != JOIN_OK;
  bool undecided = false;
  size_t index = 0;

  if(result && (conflict < JOIN_UNDECIDED))
  {
    // The pattern only needs a Bool, so the other results don't matter.
    ast_t* bool_result;
    guard_rel_t rel = eq_bool_result(method, pattern, &bool_result, opt);
    undecided = rel == GUARD_REL_INDETERMINATE;

    if(rel == GUARD_REL_YES)
    {
      ast_t* r_result = ast_childidx(r_method, 4);
      ast_replace(&r_result, bool_result);
      result = false;
    } else {
      ast_free_unattached(bool_result);
    }
  }

  if(!result)
  {
    ast_t* param = ast_child(ast_childidx(r_method, 3));

    if(param == NULL)
      return true;

    if(deferred_reify_param_conflict(method, index, opt) == JOIN_OK)
      return true;

    ast_t* needed = deferred_reify_needed_param(method, index,
      ISECT_OF_EQ_PARAMS, &conflict, opt);

    if(needed != NULL)
    {
      ast_t* p_type = ast_childidx(param, 1);
      ast_replace(&p_type, needed);
      return true;
    }
  }

  errorframe_t frame = NULL;
  ast_error_frame(&frame, pattern, "can't match on this pattern: the 'eq' "
    "methods of %s %s types%s", ast_print_type(type, opt->strtab),
    result ? "return" : "take", why_not_combined(conflict));

  if(undecided)
    ast_error_frame(&frame, pattern,
      "ponyc can't tell whether the 'eq' of every value of %s returns a Bool",
      ast_print_type(type, opt->strtab));

  add_joined_info(opt, &frame, method, result ? NULL : &index);
  errorframe_report(&frame, opt->check.errors);
  return false;
}

// The argument that `call` has for the parameter `param` at `index`, or NULL.
static ast_t* arg_for_param(ast_t* call, ast_t* param, size_t index)
{
  AST_GET_CHILDREN(call, lhs, positional, named);
  ast_t* arg = ast_childidx(positional, index);

  if((arg != NULL) && (ast_id(arg) != TK_NONE))
    return arg;

  for(ast_t* n = ast_child(named); n != NULL; n = ast_sibling(n))
  {
    if(ast_name(ast_child(n)) == ast_name(ast_child(param)))
      return ast_childidx(n, 1);
  }

  return NULL;
}

// Sets `*needed` to the type that a new function takes for the parameter at
// `index` of `method`, or to NULL if that's the one in the joined signature.
// The caller frees it. Returns why there is no type, or JOIN_OK.
static join_conflict_t new_param_type(pass_opt_t* opt,
  deferred_reification_t* method, size_t index, ast_t** needed)
{
  *needed = NULL;
  join_conflict_t joined = deferred_reify_param_conflict(method, index, opt);

  if(joined == JOIN_OK)
    return JOIN_OK;

  join_conflict_t conflict;
  *needed = deferred_reify_needed_param(method, index, ISECT_OF_PARAMS,
    &conflict, opt);

  if(*needed != NULL)
    return JOIN_OK;

  return (conflict != JOIN_OK) ? conflict : joined;
}

ast_t* give_needed_types(pass_opt_t* opt, deferred_reification_t* method,
  ast_t* params, ast_t* args, join_conflict_t* conflict)
{
  ast_t* arg = (args != NULL) ? ast_child(args) : NULL;
  size_t index = 0;
  *conflict = JOIN_OK;

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    size_t i = index++;
    bool bound = (arg != NULL) && (ast_id(arg) != TK_NONE);

    if(arg != NULL)
      arg = ast_sibling(arg);

    if(bound)
      continue;

    ast_t* needed;
    *conflict = new_param_type(opt, method, i, &needed);

    if(*conflict != JOIN_OK)
      return param;

    if(needed != NULL)
    {
      ast_t* p_type = ast_childidx(param, 1);
      ast_replace(&p_type, needed);
    }
  }

  return NULL;
}

bool check_joined_types(pass_opt_t* opt, ast_t* ast, ast_t* type,
  deferred_reification_t* method, bool settled)
{
  if(method->others == NULL)
    return true;

  ast_t* user = ast_parent(ast);

  // A reference with type arguments has the one without them as its child.
  if((user != NULL) && ((ast_id(user) == TK_QUALIFY) ||
    (ast_id(user) == ast_id(ast))))
    user = ast_parent(user);

  // settle_members (call.c) checks a call again when its members are known, and
  // settle_address an addressof when its type arguments are.
  bool open = ast_id(ast_childidx(method->ast, 2)) != TK_NONE;
  settled = settled || (user == NULL) ||
    ((ast_id(user) == TK_CALL) ?
      (!open && !args_can_drop_members(opt, type)) :
      (!open || (ast_id(user) != TK_ADDRESS)));

  ast_t* id = ast_childidx(ast, 1);
  const char* name = ast_name(id);
  const char* type_name = ast_print_type(type, opt->strtab);
  errorframe_t frame = NULL;

  join_conflict_t result = settled ?
    deferred_reify_result_conflict(method, opt) : JOIN_OK;

  if(result != JOIN_OK)
  {
    ast_error_frame(&frame, id, "can't use '%s' of %s: the '%s' methods return "
      "types%s", name, type_name, name, why_not_combined(result));
    add_joined_info(opt, &frame, method, NULL);

    // A receiver can also be a type parameter with an intersection as its
    // constraint.
    if(deferred_reify_joins_isect(method) && (ast_id(type) != TK_UNIONTYPE))
      ast_error_frame(&frame, id, "give the receiver one of the types first");
    else
      ast_error_frame(&frame, id, "match on the receiver first");

    errorframe_report(&frame, opt->check.errors);
    return false;
  }

  if(user == NULL)
    return true;

  bool is_call = ast_id(user) == TK_CALL;
  bool is_partial = (ast_id(ast) == TK_TILDE) || (ast_id(ast) == TK_NEWAPP) ||
    (ast_id(ast) == TK_BEAPP) || (ast_id(ast) == TK_FUNAPP);
  bool is_address = ast_id(user) == TK_ADDRESS;

  if(!is_call && !is_address)
    return true;

  size_t index = 0;

  for(ast_t* param = ast_child(ast_childidx(method->ast, 3)); param != NULL;
    param = ast_sibling(param))
  {
    size_t i = index++;
    join_conflict_t conflict = deferred_reify_param_conflict(method, i, opt);

    if(conflict == JOIN_OK)
      continue;

    ast_t* arg = is_call ? arg_for_param(user, param, i) : NULL;
    const char* advice = NULL;
    join_conflict_t why = conflict;

    // A lambda takes its types from the parameter before the members settle.
    if(!settled && ((arg == NULL) || !takes_lambda_types(arg)))
      continue;

    if(arg == NULL)
    {
      // A call without an argument uses the default one.
      if(is_call && !is_partial)
        continue;

      // The new function takes this type (give_needed_types).
      ast_t* needed;
      why = new_param_type(opt, method, i, &needed);
      ast_free_unattached(needed);

      if(why == JOIN_OK)
        continue;

      if(is_partial && (conflict == JOIN_CONFLICT_SOME) &&
        (ast_id(ast_child(method->ast)) != TK_AT))
        advice = "pass an argument for this parameter, or give the receiver "
          "one of the types first";
    } else if(conflict == JOIN_CONFLICT_SOME) {
      // An argument with a type of its own is checked against what the members
      // take (check_arg_types_inner). One without gets a type from
      // call_context_param, unless it can rule out members.
      if(settled || !deferred_reify_joins_isect(method))
        continue;

      advice = "write the types of the lambda's parameters, or give the "
        "receiver one of the types first";
    }

    ast_error_frame(&frame, id, "can't %s '%s' of %s%s: the '%s' methods take "
      "types for parameter " __zu "%s",
      is_address ? "take the address of" :
      (is_partial ? "partially apply" : "call"), name, type_name,
      (arg != NULL) ? " with this argument" : "", name, i + 1,
      why_not_combined(why));
    add_joined_info(opt, &frame, method, &i);

    // In an intersection, no argument helps.
    if((advice == NULL) && (conflict == JOIN_CONFLICT_EACH))
      advice = "give the receiver one of the types first";

    if(advice != NULL)
      ast_error_frame(&frame, (arg != NULL) ? arg : id, "%s", advice);

    errorframe_report(&frame, opt->check.errors);
    return false;
  }

  return true;
}

// Look up the right side of `ast`, a `.`, `.>` or `~`, on `type`.
static deferred_reification_t* lookup_member(pass_opt_t* opt, ast_t* ast,
  ast_t* type)
{
  ast_t* parent = ast_parent(ast);
  ast_t* typeargs = NULL;

  if((parent != NULL) && (ast_id(parent) == TK_QUALIFY) &&
    (ast_child(parent) == ast))
    typeargs = ast_childidx(parent, 1);

  return lookup_call(opt, ast, type, ast_name(ast_childidx(ast, 1)), typeargs,
    true, false);
}

static bool type_access(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;

  // Left is a typeref, right is an id.
  ast_t* left = ast_child(ast);
  ast_t* right = ast_sibling(left);
  ast_t* type = ast_type(left);

  if(is_typecheck_error(type))
    return false;

  pony_assert(ast_id(left) == TK_TYPEREF);
  pony_assert(ast_id(right) == TK_ID);

  deferred_reification_t* find = lookup_member(opt, ast, type);

  if(find == NULL)
    return false;

  ast_t* r_find = find->ast;

  switch(ast_id(r_find))
  {
    case TK_FUN:
      if(ast_id(ast_child(r_find)) != TK_AT)
        break;
      //fallthrough

    case TK_NEW:
      r_find = deferred_reify_method_def(find, r_find, opt);
      break;

    default:
      break;
  }

  bool ret = true;

  switch(ast_id(r_find))
  {
    case TK_TYPEPARAM:
      ast_error(opt->check.errors, right,
        "can't look up a typeparam on a type");
      ret = false;
      break;

    case TK_NEW:
      ret = method_access(opt, ast, r_find, find->ast);
      break;

    case TK_FUN:
      if(ast_id(ast_child(r_find)) == TK_AT)
      {
        ret = method_access(opt, ast, r_find, find->ast);
        break;
      }
      //fallthrough

    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
    case TK_BE:
    {
      // Make this a lookup on a default constructed object.
      if(!strcmp(ast_name(right), "create"))
      {
        ast_error(opt->check.errors, right,
          "create is not a constructor on this type");
        ret = false;
        break;
      }

      ast_t* dot = ast_from(ast, TK_DOT);
      ast_add(dot, ast_from_string(ast, "create", opt->strtab));
      ast_swap(left, dot);
      ast_add(dot, left);

      ast_t* call = ast_from(ast, TK_CALL);
      ast_swap(dot, call);
      ast_add(call, ast_from(ast, TK_NONE)); // question
      ast_add(call, ast_from(ast, TK_NONE)); // named
      ast_add(call, ast_from(ast, TK_NONE)); // positional
      ast_add(call, dot);

      ret = expr_implicit_create(opt, &dot) && expr_call(opt, &call) &&
        expr_dot(opt, astp);
      break;
    }

    default:
      pony_assert(0);
      ret = false;
      break;
  }

  if(r_find != find->ast)
    ast_free_unattached(r_find);

  deferred_reify_free(find);
  return ret;
}

// Whether `name` is an element of a tuple, such as `_1`.
static bool is_tuple_element_name(const char* name)
{
  if(!is_name_private(name))
    return false;

  for(size_t i = 1; name[i] != '\0'; i++)
  {
    if((name[i] < '0') || (name[i] > '9'))
      return false;
  }

  return true;
}

static bool make_tuple_index(ast_t** astp)
{
  ast_t* ast = *astp;
  const char* name = ast_name(ast);

  if(!is_tuple_element_name(name))
    return false;

  size_t index = strtol(&name[1], NULL, 10) - 1;
  ast_t* node = ast_from_int(ast, index);
  ast_replace(astp, node);

  return true;
}

// Turns `ast`, a dot, into the access to an element of `tuple`, the tuple that
// the value of the left side is. The type of the left side can be another one,
// such as a type parameter or a union. The value then has the layout of that
// type, so the index gets `tuple` as its type, and code generation converts the
// value to it.
static bool make_tuple_access(pass_opt_t* opt, ast_t* ast, ast_t* tuple)
{
  // Left is a postfix expression, right is a lookup name.
  ast_t* left = ast_child(ast);
  ast_t* right = ast_sibling(left);
  ast_t* type = tuple;

  // Change the lookup name to an integer index.
  if(!make_tuple_index(&right))
  {
    ast_error(opt->check.errors, right,
      "lookup on a tuple must take the form _X, where X is an integer");
    return false;
  }

  // Make sure our index is in bounds.  make_tuple_index automatically shifts
  // from one indexed to zero, so we have to use -1 and >= for our comparisons.
  size_t right_idx = (size_t)ast_int(right)->low;
  size_t tuple_size = ast_childcount(type);

  if (right_idx == (size_t)-1)
  {
    ast_error(opt->check.errors, right,
      "tuples are one indexed not zero indexed. Did you mean _1?");
    return false;
  }
  else if (right_idx >= tuple_size)
  {
    ast_error(opt->check.errors, right, "tuple index " __zu " is out of "
      "valid range. Valid range is [1, " __zu "]", right_idx, tuple_size);
    return false;
  }

  type = ast_childidx(type, right_idx);
  pony_assert(type != NULL);

  if(!has_element_type(opt, right, type))
    return false;

  ast_setid(ast, TK_TUPLEELEMREF);
  ast_t* r_val = recover_outer_value(opt, ast, type);
  ast_settype(ast, r_val);
  bool ok = ast_id(r_val) != TK_ERRORTYPE;

  if(tuple != ast_type(left))
    ast_settype(right, tuple);

  return ok;
}

// As make_tuple_access, and takes `tuple`, unless it has a parent.
static bool tuple_access(pass_opt_t* opt, ast_t* ast, ast_t* tuple)
{
  bool ok = make_tuple_access(opt, ast, tuple);

  // On success, the index can have it.
  ast_free_unattached(tuple);
  return ok;
}

// Whether `member` can be accessed on a tag with `.`, `.>` or `~`.
static bool tag_can_access(ast_t* member)
{
  switch(ast_id(member))
  {
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      return false;

    case TK_FUN:
    {
      token_id cap = ast_id(ast_child(member));
      return (cap == TK_TAG) || (cap == TK_AT);
    }

    default:
      return true;
  }
}

// Whether `type` is a union, or an alias for one.
static bool stands_for_union(ast_t* type)
{
  if(ast_id(type) != TK_TYPEALIASREF)
    return ast_id(type) == TK_UNIONTYPE;

  ast_t* unfolded = typealias_unfold(type);
  bool is_union = (unfolded != NULL) && (ast_id(unfolded) == TK_UNIONTYPE);
  ast_free_unattached(unfolded);
  return is_union;
}

// `looked_up` is the type that the member is looked up in if that isn't the
// type of the receiver, and otherwise NULL. This frees it.
static bool member_access(pass_opt_t* opt, ast_t* ast, ast_t* looked_up)
{
  // Left is a postfix expression, right is an id.
  AST_GET_CHILDREN(ast, left, right);
  pony_assert(ast_id(right) == TK_ID);
  ast_t* type = ast_type(left);

  if(looked_up == NULL)
    looked_up = type;

  if(is_typecheck_error(type))
  {
    if(looked_up != type)
      ast_free_unattached(looked_up);

    return false;
  }

  deferred_reification_t* find = lookup_member(opt, ast, looked_up);

  if(find == NULL)
  {
    if(looked_up != type)
      ast_free_unattached(looked_up);

    return false;
  }

  if(!tag_can_access(find->ast) && assume_complete_this(opt, left))
  {
    // The type of `this` isn't a union, so it is the type of a value already.
    pony_assert(looked_up == type);
    type = ast_type(left);
    looked_up = type;
    deferred_reify_free(find);
    find = lookup_member(opt, ast, type);

    if(find == NULL)
      return false;
  }

  // Alias an infix receiver before method reification so `this->` viewpoint
  // adaptation and `iftype` method guards use the aliased type (e.g. `trn!`
  // -> `box`).
  ast_t* parent = ast_parent(ast);

  if((ast_id(find->ast) == TK_FUN) && (parent != NULL) &&
    (ast_id(parent) == TK_CALL) && (ast_child(parent) == ast) &&
    ast_has_annotation(parent, INFIX_BINOP_ANNOTATION, opt->strtab))
  {
    ast_t* aliased_type = alias_keep_ephemeral(type, opt);

    if(aliased_type == NULL)
    {
      deferred_reify_free(find);
      return false;
    }

    if(aliased_type != type)
    {
      ast_t* positional = ast_childidx(parent, 1);

      if(!receiver_stays_unaliased(opt, left, positional))
      {
        ast_add_internal_annotation(ast, INFIX_ALIASED_RECEIVER_ANNOTATION,
          opt->strtab);
        deferred_reify_free(find);
        looked_up = called_receiver_type(opt, ast, type);
        find = lookup_member(opt, ast, looked_up);
      }

      ast_free_unattached(aliased_type);

      if(find == NULL)
      {
        if(looked_up != type)
          ast_free_unattached(looked_up);

        return false;
      }
    }
  }

  // A partial application calls the method on an alias of the receiver. In a
  // union, that can make another member redundant.
  if((ast_id(ast) == TK_TILDE) && stands_for_union(type))
  {
    looked_up = partial_receiver_type(opt, find->ast, type);
    deferred_reify_free(find);
    find = (looked_up != NULL) ? lookup_member(opt, ast, looked_up) : NULL;

    if(find == NULL)
    {
      if(looked_up != type)
        ast_free_unattached(looked_up);

      return false;
    }
  }

  ast_t* r_find = find->ast;

  switch(ast_id(r_find))
  {
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      r_find = deferred_reify_for_check(find, r_find, opt);
      break;

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      r_find = deferred_reify_method_def(find, r_find, opt);
      break;

    default:
      break;
  }

  bool ret = true;

  switch(ast_id(r_find))
  {
    case TK_TYPEPARAM:
      ast_error(opt->check.errors, right,
        "can't look up a typeparam on an expression");
      ret = false;
      break;

    case TK_FVAR:
      ret = expr_fieldref(opt, ast, r_find, TK_FVARREF);
      break;

    case TK_FLET:
      ret = expr_fieldref(opt, ast, r_find, TK_FLETREF);
      break;

    case TK_EMBED:
      ret = expr_fieldref(opt, ast, r_find, TK_EMBEDREF);
      break;

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      ret = check_joined_types(opt, ast, looked_up, find, false) &&
        method_access(opt, ast, r_find, find->ast);
      break;

    default:
      pony_assert(0);
      ret = false;
      break;
  }

  if(r_find != find->ast)
    ast_free_unattached(r_find);

  deferred_reify_free(find);

  if(looked_up != type)
    ast_free_unattached(looked_up);

  return ret;
}

bool expr_qualify(pass_opt_t* opt, ast_t** astp)
{
  // Left is a postfix expression, right is a typeargs.
  // Qualified type references have already been handled in the refer pass,
  // so we know that this node should be treated like a qualified method call.
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_QUALIFY);
  AST_GET_CHILDREN(ast, left, right);
  pony_assert(ast_id(right) == TK_TYPEARGS);

  if(jumps_away_no_value(opt, left, "a receiver"))
    return false;

  ast_t* type = ast_type(left);

  if(is_typecheck_error(type))
    return false;

  switch(ast_id(left))
  {
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_BEREF:
    case TK_FUNREF:
    case TK_NEWAPP:
    case TK_BEAPP:
    case TK_FUNAPP:
    case TK_BECHAIN:
    case TK_FUNCHAIN:
    {
      // Qualify the function.
      pony_assert(ast_id(type) == TK_FUNTYPE);
      ast_t* typeargs;

      if(!find_members_typeargs(opt, ast, left, right, NULL, NULL, false,
        &typeargs))
        return false;

      if(typeargs != NULL)
        ast_replace(&right, typeargs);

      // find_members_typeargs can replace the type.
      type = ast_type(left);
      ast_t* typeparams = ast_childidx(type, 1);

      if(!add_default_typeargs(opt, typeparams, right))
        return false;

      if(!check_method_typeargs(opt, left, right))
        return false;

      type = reify(type, typeparams, right, opt, true);
      typeparams = ast_childidx(type, 1);
      ast_replace(&typeparams, ast_from(typeparams, TK_NONE));

      ast_settype(ast, type);
      ast_setid(ast, ast_id(left));
      return true;
    }

    default: {}
  }

  // Otherwise, sugar as qualified call to .apply()
  ast_t* dot = ast_from(left, TK_DOT);
  ast_add(dot, ast_from_string(left, "apply", opt->strtab));
  ast_swap(left, dot);
  ast_add(dot, left);

  if(!expr_dot(opt, &dot))
    return false;

  return expr_qualify(opt, astp);
}

// The tuple that `type` stands for if it's an alias, a type parameter or a
// viewpoint that can only be one tuple, or NULL. Also NULL if an element of it
// needs a match (type_any_elem_needs_match). The caller frees it.
static ast_t* only_tuple(pass_opt_t* opt, ast_t* type)
{
  if((ast_id(type) != TK_TYPEALIASREF) && (ast_id(type) != TK_TYPEPARAMREF) &&
    (ast_id(type) != TK_ARROW))
    return NULL;

  ast_t* tuple = type_any_elem_needs_match(opt, type) ? NULL :
    type_tuple_bound(opt, type);

  if((tuple != NULL) && (ast_id(tuple) == TK_TUPLETYPE))
    return tuple;

  ast_free_unattached(tuple);
  return NULL;
}

// As member_access, for a value of the type `type`. If it has no such member,
// the error says why a condition doesn't give it elements.
static bool value_member_access(pass_opt_t* opt, ast_t* ast, ast_t* type,
  ast_t* folded)
{
  if(member_access(opt, ast, folded))
    return true;

  explain_no_tuple(opt, ast, type);
  return false;
}

static bool entity_access(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;

  // Left is a postfix expression, right is an id.
  ast_t* left = ast_child(ast);

  switch(ast_id(left))
  {
    case TK_TYPEREF:
      return type_access(opt, astp);

    default: {}
  }

  if(jumps_away_no_value(opt, left, "a receiver"))
    return false;

  ast_t* type = ast_type(left);

  if(type == NULL)
    return false;

  if(!literal_member_access(ast, opt))
    return false;

  // Type already set by literal handler
  if(ast_type(ast) != NULL)
    return true;

  // Literal handling can replace the receiver or change its type.
  left = ast_child(ast);
  type = ast_type(left);
  pony_assert(type != NULL);

  if(ast_id(type) == TK_TUPLETYPE)
    return tuple_access(opt, ast, type);

  ast_t* tuple = only_tuple(opt, type);

  if(tuple != NULL)
    return tuple_access(opt, ast, tuple);

  // The method or field is looked up in the type of a value. That can turn a
  // union of equivalent tuples into one tuple.
  bool undecided = false;
  ast_t* folded = fold_as_value(type, &undecided, opt);

  // Only a tuple has a member named `_1`.
  if(undecided && can_have_tuple(folded) && is_tuple_element_name(ast_name(
    ast_childidx(ast, 1))))
  {
    report_undecided_tuples_once(opt, left, folded);

    if(folded != type)
      ast_free_unattached(folded);

    return false;
  }

  if(folded == type)
    return value_member_access(opt, ast, type, NULL);

  // The member that is left can be an alias for a tuple.
  tuple = only_tuple(opt, folded);

  if(tuple != NULL)
  {
    ast_free_unattached(folded);
    folded = tuple;
  }

  if(ast_id(folded) == TK_TUPLETYPE)
    return tuple_access(opt, ast, folded);

  if(ast_id(ast) != TK_CHAIN)
  {
    ast_settype(left, folded);
    return member_access(opt, ast, NULL);
  }

  // The receiver of a chain is also its result, so it keeps the members of the
  // type that is stated for it. The method is one of the value's.
  ast_t* held = fold_as_held_step(type, opt);

  if(held != type)
    ast_settype(left, held);

  return member_access(opt, ast, folded);
}

bool expr_dot(pass_opt_t* opt, ast_t** astp)
{
  return entity_access(opt, astp);
}

bool expr_implicit_create(pass_opt_t* opt, ast_t** dot)
{
  ast_t* name = ast_childidx(*dot, 1);

  if(!expr_dot(opt, dot))
    return false;

  // expr_dot accepts a bare create, because the source can write T.create().
  if((ast_id(*dot) != TK_NEWREF) && (ast_id(*dot) != TK_NEWBEREF))
  {
    ast_error(opt->check.errors, name,
      "create is not a constructor on this type");

    // Undo what expr_dot set. The error type stops the check of the enclosing
    // call. With TK_DOT, an argument of `T(...)` can still get its type from
    // create, as it can after any other failed lookup.
    ast_setid(*dot, TK_DOT);
    ast_settype(*dot, ast_from(*dot, TK_ERRORTYPE));
    return false;
  }

  return true;
}

bool expr_tilde(pass_opt_t* opt, ast_t** astp)
{
  if(!entity_access(opt, astp))
    return false;

  ast_t* ast = *astp;

  if(ast_id(ast) == TK_TILDE && ast_type(ast) != NULL &&
    ast_id(ast_type(ast)) == TK_OPERATORLITERAL)
  {
    ast_error(opt->check.errors, ast,
      "can't do partial application on a literal number");
    return false;
  }

  switch(ast_id(ast))
  {
    case TK_NEWREF:
    case TK_NEWBEREF:
      ast_setid(ast, TK_NEWAPP);
      return true;

    case TK_BEREF:
      ast_setid(ast, TK_BEAPP);
      return true;

    case TK_FUNREF:
      ast_setid(ast, TK_FUNAPP);
      return true;

    case TK_TYPEREF:
      ast_error(opt->check.errors, ast,
        "can't do partial application on a module");
      return false;

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      ast_error(opt->check.errors, ast,
        "can't do partial application of a field");
      return false;

    case TK_TUPLEELEMREF:
      ast_error(opt->check.errors, ast,
        "can't do partial application of a tuple element");
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

bool expr_chain(pass_opt_t* opt, ast_t** astp)
{
  if(!entity_access(opt, astp))
    return false;

  ast_t* ast = *astp;

  if(ast_id(ast) == TK_CHAIN && ast_type(ast) != NULL &&
    ast_id(ast_type(ast)) == TK_OPERATORLITERAL)
  {
    ast_error(opt->check.errors, ast,
      "can't do method chaining on a literal number");
    return false;
  }

  switch(ast_id(ast))
  {
    case TK_BEREF:
      ast_setid(ast, TK_BECHAIN);
      return true;

    case TK_FUNREF:
      ast_setid(ast, TK_FUNCHAIN);
      return true;

    case TK_NEWREF:
    case TK_NEWBEREF:
      ast_error(opt->check.errors, ast,
        "can't do method chaining on a constructor");
      return false;

    case TK_TYPEREF:
      ast_error(opt->check.errors, ast,
        "can't do method chaining on a module");
      return false;

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      ast_error(opt->check.errors, ast,
        "can't do method chaining on a field");
      return false;

    case TK_TUPLEELEMREF:
      ast_error(opt->check.errors, ast,
        "can't do method chaining on a tuple element");
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}
