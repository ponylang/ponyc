#include "lookup.h"
#include "typeparam.h"
#include "assemble.h"
#include "cap.h"
#include "reify.h"
#include "typealias.h"
#include "viewpoint.h"
#include "subtype.h"
#include "../ast/token.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../../libponyrt/mem/pool.h"
#include "../pass/pass.h"
#include "../pass/expr.h"
#include "../pass/traits.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../ast/frame.h"
#include "../expr/literal.h"
#include "ponyassert.h"
#include <string.h>

// Set while looking up a union's members with their default methods.
static __pony_thread_local bool lookup_member_defaults = false;

// Set when a lookup meets an undecided guard, so a union knows that a member
// took its default method only because its guard wasn't decided yet.
static __pony_thread_local bool lookup_saw_undecided_guard = false;

static deferred_reification_t* lookup_base(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* type, const char* name, bool errors, bool allow_private);

// If a box method is being called with an iso/trn receiver, we mustn't replace
// this-> by iso/trn as this would be unsound, but by ref. See #1887
//
// This method (recursively) replaces occurences of iso and trn in `receiver` by
// ref. If a modification was required then a copy is returned, otherwise the
// original pointer is.
// `from` is the expression that looks the method up. The recorded change keeps
// its position, or the receiver's when there is no such expression.
static ast_t* downcast_iso_trn_receiver_to_ref(ast_t* receiver, ast_t* from,
  pass_opt_t* opt) {
  switch (ast_id(receiver))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      switch (cap_single(receiver))
      {
        case TK_TRN:
        case TK_ISO:
          return convert_cap_and_ephemeral(receiver, TK_REF, TK_NONE,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : receiver);

        default:
          return receiver;
      }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(receiver);

      if(unfolded == NULL)
        return receiver;

      ast_t* result = downcast_iso_trn_receiver_to_ref(unfolded, from, opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(receiver, left, right);

      ast_t* downcasted_right = downcast_iso_trn_receiver_to_ref(right, from,
        opt);
      if(right != downcasted_right)
        return viewpoint_type(left, downcasted_right, opt);
      else
        return receiver;
    }

    default:
      pony_assert(0);
      return NULL;
  }
}

typedef enum
{
  GUARD_FALSE,
  GUARD_TRUE,
  GUARD_UNDECIDED
} guard_result_t;

// Whether a reified guard type has a part that is known only at full
// instantiation: a type parameter, including one of the method's own or one
// in a type alias's type arguments, or `this` from a type argument.
static bool guard_type_open(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    case TK_THISTYPE:
      return true;

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(guard_type_open(child))
      return true;
  }

  return false;
}

// Whether a test against a type with no members, such as `Any val`, is
// decided by the subject's own capability alone. That capability is fixed
// when the subject is a nominal type with a single capability, whatever type
// parameters its type arguments name.
static bool cap_decides_guard(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  if(ast_id(sub) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(sub);

    if(unfolded == NULL)
      return false;

    bool decides = cap_decides_guard(unfolded, super, opt);

    if(unfolded != sub)
      ast_free_unattached(unfolded);

    return decides;
  }

  if(ast_id(sub) != TK_NOMINAL)
    return false;

  switch(ast_id(ast_childidx(sub, 3)))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      break;

    default:
      return false;
  }

  return is_top_type(super, true, opt);
}

// Whether a guard type as written mentions `this`.
static bool guard_type_open_this(ast_t* type)
{
  if(ast_id(type) == TK_THISTYPE)
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(guard_type_open_this(child))
      return true;
  }

  return false;
}

// Evaluate a guard before full instantiation: a test whose types are still
// open is undecided, and `and` and `or` combine results with three-valued
// logic.
static guard_result_t lookup_evaluate_guard(deferred_reification_t* fun,
  ast_t* guard, pass_opt_t* opt)
{
  switch(ast_id(guard))
  {
    case TK_IFTYPEGUARD:
    {
      AST_GET_CHILDREN(guard, subtype, supertype);

      // Reification replaces `this` with the receiver's static type, so look
      // for it before. A guard's subject can't mention `this`.
      if(guard_type_open_this(supertype))
        return GUARD_UNDECIDED;

      ast_t* r_sub = deferred_reify(fun, subtype, opt);
      ast_t* r_super = deferred_reify(fun, supertype, opt);
      guard_result_t result;

      if(guard_type_open(r_super) ||
        (guard_type_open(r_sub) && !cap_decides_guard(r_sub, r_super, opt)))
        result = GUARD_UNDECIDED;
      else if(is_subtype_constraint(r_sub, r_super, NULL, opt))
        result = GUARD_TRUE;
      else
        result = GUARD_FALSE;

      ast_free_unattached(r_sub);
      ast_free_unattached(r_super);
      return result;
    }

    case TK_IFTYPEGUARD_AND:
    {
      guard_result_t result = GUARD_TRUE;

      for(ast_t* child = ast_child(guard); child != NULL;
        child = ast_sibling(child))
      {
        guard_result_t r = lookup_evaluate_guard(fun, child, opt);

        if(r == GUARD_FALSE)
          return GUARD_FALSE;

        if(r == GUARD_UNDECIDED)
          result = GUARD_UNDECIDED;
      }

      return result;
    }

    case TK_IFTYPEGUARD_OR:
    {
      guard_result_t result = GUARD_FALSE;

      for(ast_t* child = ast_child(guard); child != NULL;
        child = ast_sibling(child))
      {
        guard_result_t r = lookup_evaluate_guard(fun, child, opt);

        if(r == GUARD_TRUE)
          return GUARD_TRUE;

        if(r == GUARD_UNDECIDED)
          result = GUARD_UNDECIDED;
      }

      return result;
    }

    default:
      pony_assert(0);
      return GUARD_FALSE;
  }
}

// The specialization a call selects, if every guard before it is false and
// its own guard is true before full instantiation. NULL when the default
// method is selected or a guard is undecided: an undecided specialization can
// run, so the call takes the default method's signature, which every
// specialization's signature satisfies.
static ast_t* lookup_select_specialization(ast_t* default_method,
  ast_t* typeparams, ast_t* typeargs, ast_t* thistype, pass_opt_t* opt)
{
  ast_t* parent = ast_parent(default_method);

  if((parent == NULL) || (ast_id(parent) != TK_METHODGROUP))
    return NULL;

  deferred_reification_t* temp = deferred_reify_new(default_method,
    typeparams, typeargs, thistype);
  ast_t* result = NULL;

  for(ast_t* spec = ast_sibling(default_method); spec != NULL;
    spec = ast_sibling(spec))
  {
    ast_t* guard = ast_childidx(spec, 5);
    guard_result_t r = lookup_evaluate_guard(temp, guard, opt);

    if(r == GUARD_UNDECIDED)
    {
      lookup_saw_undecided_guard = true;
      break;
    }

    if(r == GUARD_TRUE)
    {
      result = spec;
      break;
    }
  }

  deferred_reify_free(temp);
  return result;
}

// Whether the call that `from` belongs to supplies the parameter at `index`
// named `name`, so its default is not needed there.
static bool call_supplies_param(ast_t* from, size_t index, const char* name)
{
  if(from == NULL)
    return false;

  ast_t* call = ast_parent(from);

  // A call with type arguments, recv.f[A](...), puts them between the call
  // and the method's name.
  if((call != NULL) && (ast_id(call) == TK_QUALIFY))
    call = ast_parent(call);

  if((call == NULL) || (ast_id(call) != TK_CALL))
    return false;

  AST_GET_CHILDREN(call, postfix, positional, named);
  ast_t* arg = ast_childidx(positional, index);

  if((arg != NULL) && (ast_id(arg) != TK_NONE))
    return true;

  if(ast_id(named) == TK_NAMEDARGS)
  {
    for(ast_t* n = ast_child(named); n != NULL; n = ast_sibling(n))
    {
      if(ast_name(ast_child(n)) == name)
        return true;
    }
  }

  return false;
}

// Append to `buf` the name of the method or lambda that declares `param`,
// with the name of its type for a method: "T.m".
static void print_param_owner(printbuf_t* buf, ast_t* param)
{
  ast_t* owner = ast_parent(ast_parent(param));

  switch(ast_id(owner))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    {
      ast_t* entity = method_entity(owner);

      if((entity != NULL) && (ast_id(ast_child(entity)) == TK_ID))
        printbuf(buf, "%s.", ast_name(ast_child(entity)));

      printbuf(buf, "%s", ast_name(ast_childidx(owner, 1)));
      break;
    }

    default:
      printbuf(buf, "a lambda");
  }
}

// Check the default argument of `param`, a parameter of `method`, that a call
// at `from` needs before the method's own check has reached it. It is checked
// in the frames of the method that declares it. A default that needs itself
// through other defaults is an error.
static bool check_default_param(pass_opt_t* opt, ast_t* from, ast_t* method,
  ast_t* param)
{
  typecheck_t* t = &opt->check;
  ast_t* anchor = t->frame->module;

  if((anchor != NULL) && program_default_check_in_progress(anchor, param))
  {
    printbuf_t* owner = printbuf_new();
    print_param_owner(owner, param);
    ast_error(opt->check.errors, from,
      "default argument of parameter '%s' of '%s' uses itself through "
      "default arguments", ast_name(ast_child(param)), owner->m);
    printbuf_free(owner);

    // The parameters on the cycle, from the one re-entered to the latest.
    astlist_t* cycle = NULL;
    for(astlist_t* p = program_default_checks(anchor); p != NULL;
      p = astlist_next(p))
    {
      cycle = astlist_push(cycle, astlist_data(p));
      if(astlist_data(p) == param)
        break;
    }

    for(astlist_t* p = cycle; p != NULL; p = astlist_next(p))
    {
      ast_t* on_cycle = astlist_data(p);
      printbuf_t* its_owner = printbuf_new();
      print_param_owner(its_owner, on_cycle);
      ast_error_continue(opt->check.errors, ast_child(on_cycle),
        "default argument of parameter '%s' of '%s' is here",
        ast_name(ast_child(on_cycle)), its_owner->m);
      printbuf_free(its_owner);
    }

    astlist_free(cycle);
    return false;
  }

  ast_t* entity = method_entity(method);

  ast_t* file = ast_nearest(method, TK_FILE);
  ast_t* module = (file != NULL) ? ast_parent(file) : NULL;

  if((file == NULL) || (module == NULL) || (entity == NULL))
    return ast_visit_scope(&param, pass_pre_expr, pass_expr, opt, PASS_EXPR)
      == AST_OK;

  frame_push(t, NULL);
  frame_push(t, module);
  frame_push(t, file);
  frame_push(t, entity);
  frame_push(t, method);

  ast_result_t r = ast_visit(&param, pass_pre_expr, pass_expr, opt,
    PASS_EXPR);

  // A check that stopped early didn't end its mark.
  program_default_check_end(anchor, param);

  frame_pop(t);
  frame_pop(t);
  frame_pop(t);
  frame_pop(t);
  frame_pop(t);

  return r == AST_OK;
}

// Whether `type` names `def` as itself or as a member of a union,
// intersection or tuple, following aliases. A type argument doesn't name it.
static bool alias_names(ast_t* type, ast_t* def, size_t depth)
{
  if((type == NULL) || (depth > 32))
    return false;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return ast_data(type) == def;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(alias_names(c, def, depth + 1))
          return true;
      }
      return false;

    case TK_ARROW:
      return alias_names(ast_childidx(type, 1), def, depth + 1);

    case TK_TYPEALIASREF:
    {
      ast_t* alias = (ast_t*)ast_data(type);
      return (alias != NULL) &&
        alias_names(ast_child(ast_childidx(alias, 3)), def, depth + 1);
    }

    default:
      return false;
  }
}

// Whether a public type alias in `def`'s package names `def`. Such a
// type is accessible outside its package.
static bool is_published(ast_t* def)
{
  ast_t* package = ast_nearest(def, TK_MODULE);

  if(package == NULL)
    return false;

  for(ast_t* file = ast_child(package); file != NULL; file = ast_sibling(file))
  {
    for(ast_t* e = ast_child(file); e != NULL; e = ast_sibling(e))
    {
      if((ast_id(e) == TK_TYPE) && !is_name_private(ast_name(ast_child(e))) &&
        alias_names(ast_child(ast_childidx(e, 3)), def, 0))
        return true;
    }
  }

  return false;
}

static deferred_reification_t* lookup_nominal(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* type, const char* name, bool errors, bool allow_private)
{
  pony_assert(ast_id(type) == TK_NOMINAL);

  ast_t* def = (ast_t*)ast_data(type);
  AST_GET_CHILDREN(def, type_id, typeparams);
  const char* type_name = ast_name(type_id);

  if(is_name_private(type_name) && (from != NULL) && (opt != NULL)
    && !allow_private)
  {
    typecheck_t* t = &opt->check;

    if((ast_nearest(def, TK_MODULE) != t->frame->module) &&
      !is_published(def))
    {
      if(errors)
      {
        ast_error(opt->check.errors, from, "can't lookup fields or methods "
          "on private types from other modules");
      }

      return NULL;
    }
  }

  ast_t* find = lookup_member_def(def, name);

  if(find != NULL)
  {
    switch(ast_id(find))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
      {
        if((opt != NULL) && !lookup_member_defaults)
        {
          ast_t* typeargs = ast_childidx(type, 2);
          ast_t* spec = lookup_select_specialization(find,
            typeparams, typeargs, orig, opt);

          if(spec != NULL)
            find = spec;
        }

        // Typecheck default args immediately.
        if(opt != NULL)
        {
          AST_GET_CHILDREN(find, cap, id, typeparams, params);
          ast_t* param = ast_child(params);

          while(param != NULL)
          {
            AST_GET_CHILDREN(param, name, type, def_arg);

            // A default is checked when a call needs it, and only then: a
            // default the call doesn't use can be one whose check is what
            // led here.
            if((ast_id(def_arg) != TK_NONE) && (ast_type(def_arg) == NULL) &&
              !call_supplies_param(from, ast_index(param),
                ast_name(ast_child(param))))
            {
              // A provided method's default is checked once, in the trait
              // where the method is written, and taken from there.
              ast_t* member = provided_signature_source(find, opt);
              ast_t* checked_in = (member != NULL) ? member : find;
              ast_t* checked = (member != NULL) ?
                ast_childidx(ast_childidx(member, 3), ast_index(param)) :
                param;
              ast_t* checked_arg = ast_childidx(checked, 2);

              if(ast_type(checked_arg) == NULL)
              {
                ast_t* child = ast_child(checked_arg);

                if(ast_id(child) == TK_CALL)
                  ast_settype(child, ast_from(child, TK_INFERTYPE));

                // A default argument is its own expression: the union
                // lookup flags don't apply to the calls in it.
                bool outer_defaults = lookup_member_defaults;
                bool outer_undecided = lookup_saw_undecided_guard;
                lookup_member_defaults = false;
                bool ok = check_default_param(opt, from, checked_in, checked);
                lookup_member_defaults = outer_defaults;
                lookup_saw_undecided_guard = outer_undecided;

                if(!ok)
                  return NULL;
              }

              if((member != NULL) &&
                !take_provided_default(find, param, opt))
                return NULL;

              def_arg = ast_childidx(param, 2);

              if(!coerce_literals(&def_arg, type, opt))
                return NULL;
            }

            param = ast_sibling(param);
          }
        }
        break;
      }

      default:
        pony_assert(0);
        find = NULL;
    }
  }

  if(find == NULL)
  {
    if(errors)
    {
      if(type_name[0] == '$')
      {
        ast_error(opt->check.errors, from,
          "couldn't find '%s' in anonymous type", name);

        ast_t* members = ast_childidx(def, 4);
        ast_t* member = ast_child(members);

        while(member != NULL)
        {
          if((ast_id(member) == TK_FUN) || (ast_id(member) == TK_BE) ||
            (ast_id(member) == TK_METHODGROUP))
          {
            ast_t* m = (ast_id(member) == TK_METHODGROUP)
              ? ast_child(member) : member;
            ast_t* member_id = ast_childidx(m, 1);
            const char* member_name = ast_name(member_id);

            if(member_name[0] != '$' && member_name[0] != '_')
              ast_error_continue(opt->check.errors, member,
                "it has a method named '%s'", member_name);
          }

          member = ast_sibling(member);
        }
      } else {
        ast_error(opt->check.errors, from,
          "couldn't find '%s' in '%s'", name, type_name);
      }
    }

    return NULL;
  }

  if(is_name_private(name) && (from != NULL) && (opt != NULL) && !allow_private)
  {
    typecheck_t* t = &opt->check;

    switch(ast_id(find))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        if(t->frame->type != def)
        {
          if(errors)
          {
            ast_error(opt->check.errors, from,
              "can't lookup private fields from outside the type");
          }

          return NULL;
        }
        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
      {
        if(!lookup_check_private_method(opt, from, def, name, errors))
          return NULL;
        break;
      }

      default:
        pony_assert(0);
        return NULL;
    }

    if(name == stringtab(opt->strtab, "_final"))
    {
      switch(ast_id(find))
      {
        case TK_NEW:
        case TK_BE:
        case TK_FUN:
          if(errors)
            ast_error(opt->check.errors, from,
              "can't lookup a _final function");

          return NULL;

        default: {}
      }
    } else if((name == stringtab(opt->strtab, "_init")) && (ast_id(def) == TK_PRIMITIVE)) {
      switch(ast_id(find))
      {
        case TK_NEW:
        case TK_BE:
        case TK_FUN:
          break;

        default:
          pony_assert(0);
      }

      if(errors)
        ast_error(opt->check.errors, from,
          "can't lookup an _init function on a primitive");

      return NULL;
    } else if((name == stringtab(opt->strtab, "_init")) &&
      (ast_id(def) == TK_TRAIT) && (ast_id(find) == TK_FUN) &&
      ((ast_id(ast_child(find)) == TK_BOX) ||
        (ast_id(ast_child(find)) == TK_VAL)) &&
      (ast_id(ast_childidx(find, 2)) == TK_NONE) &&
      (ast_childcount(ast_childidx(find, 3)) == 0)) {
      // A primitive can provide this _init as its own, and only the runtime
      // calls that. verify_primitive_init requires a primitive's _init to be
      // a box function with no type parameters or parameters, and a box
      // function also provides a val one.
      if(errors)
        ast_error(opt->check.errors, from,
          "can't lookup an _init function that a primitive can provide");

      return NULL;
    }
  }

  ast_t* typeargs = ast_childidx(type, 2);

  ast_t* orig_initial = orig;
  if(ast_id(find) == TK_FUN && ast_id(ast_child(find)) == TK_BOX)
    orig = downcast_iso_trn_receiver_to_ref(orig, from, opt);

  deferred_reification_t* reified = deferred_reify_new(find, typeparams,
    typeargs, orig);

  // free if we made a copy of orig
  if(orig != orig_initial)
    ast_free(orig);

  return reified;
}

static deferred_reification_t* lookup_typeparam(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* type, const char* name, bool errors, bool allow_private)
{
  ast_t* def = (ast_t*)ast_data(type);
  ast_t* constraint = ast_childidx(def, 1);
  ast_t* constraint_def = (ast_t*)ast_data(constraint);

  if(def == constraint_def)
  {
    if(errors)
    {
      ast_t* type_id = ast_child(def);
      const char* type_name = ast_name(type_id);
      ast_error(opt->check.errors, from, "couldn't find '%s' in '%s'",
        name, type_name);
    }

    return NULL;
  }

  // Lookup on the constraint instead.
  deferred_reification_t* result =
    lookup_base(opt, from, orig, constraint, name, errors, allow_private);

  if(result != NULL && result->thistype != NULL)
  {
    // The constraint lookup may have set thistype to one member of an
    // intersection or union constraint. The actual receiver is the type
    // parameter itself, so replace thistype with orig (applying the same
    // iso/trn-to-ref downcast that lookup_nominal would).
    ast_t* thistype = ast_dup(orig);

    if(ast_id(result->ast) == TK_FUN &&
      ast_id(ast_child(result->ast)) == TK_BOX)
    {
      ast_t* downcast = downcast_iso_trn_receiver_to_ref(thistype, from,
        opt);
      if(downcast != thistype)
        ast_free(thistype);
      thistype = downcast;
    }

    ast_free(result->thistype);
    result->thistype = thistype;
  }

  return result;
}

static bool param_names_match(ast_t* from, ast_t* prev_fun, ast_t* cur_fun,
  const char* name, errorframe_t* pframe, pass_opt_t* opt)
{
  ast_t* parent = from != NULL ? ast_parent(from) : NULL;
  if(parent != NULL && ast_id(parent) == TK_CALL)
  {
    AST_GET_CHILDREN(parent, receiver, positional, namedargs);
    if(namedargs != NULL && ast_id(namedargs) == TK_NAMEDARGS)
    {
      AST_GET_CHILDREN(prev_fun, prev_cap, prev_name, prev_tparams,
        prev_params);
      AST_GET_CHILDREN(cur_fun, cur_cap, cur_name, cur_tparams, cur_params);

      ast_t* prev_param = ast_child(prev_params);
      ast_t* cur_param = ast_child(cur_params);

      while(prev_param != NULL && cur_param != NULL)
      {
        AST_GET_CHILDREN(prev_param, prev_id);
        AST_GET_CHILDREN(cur_param, cur_id);

        if(ast_name(prev_id) != ast_name(cur_id))
        {
          if(pframe != NULL)
          {
            errorframe_t frame = NULL;
            ast_error_frame(&frame, from, "the '%s' methods of this union"
              " type have different parameter names; this prevents their"
              " use as named arguments", name);
            errorframe_append(&frame, pframe);
            errorframe_report(&frame, opt->check.errors);
          }
          return false;
        }

        prev_param = ast_sibling(prev_param);
        cur_param = ast_sibling(cur_param);
      }
    }
  }

  return true;
}

static deferred_reification_t* lookup_union_members(pass_opt_t* opt,
  ast_t* from, ast_t* type, const char* name, bool errors,
  bool allow_private)
{
  ast_t* child = ast_child(type);
  deferred_reification_t* result = NULL;
  ast_t* reified_result = NULL;
  bool ok = true;

  while(child != NULL)
  {
    deferred_reification_t* r = lookup_base(opt, from, child, child, name,
      errors, allow_private);

    if(r == NULL)
    {
      // All possible types in the union must have this. One that has it but
      // gave NULL has reported why.
      if(errors && !lookup_has_member(child, name))
      {
        ast_error(opt->check.errors, from, "couldn't find %s in %s",
          name, ast_print_type(child, opt->strtab));
      }

      ok = false;
    } else {
      switch(ast_id(r->ast))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
          if(errors)
          {
            ast_error(opt->check.errors, from,
              "can't lookup field %s in %s in a union type",
              name, ast_print_type(child, opt->strtab));
          }

          deferred_reify_free(r);
          ok = false;
          break;

        default:
        {
          errorframe_t frame = NULL;
          errorframe_t* pframe = errors ? &frame : NULL;

          if(result == NULL)
          {
            // If we don't have a result yet, use this one.
            result = r;
          } else {
            if(reified_result == NULL)
              reified_result = deferred_reify_method_def(result, result->ast,
                opt);

            ast_t* reified_r = deferred_reify_method_def(r, r->ast, opt);

            if(!is_subtype_fun(reified_r, reified_result, pframe, opt))
            {
              if(is_subtype_fun(reified_result, reified_r, pframe, opt))
              {
                // Use the supertype function. Require the most specific
                // arguments and return the least specific result.
                if(!param_names_match(from, reified_result, reified_r, name,
                  pframe, opt))
                {
                  ast_free_unattached(reified_r);
                  deferred_reify_free(r);
                  ok = false;
                } else {
                  if(errors)
                    errorframe_discard(pframe);

                  ast_free_unattached(reified_result);
                  deferred_reify_free(result);
                  reified_result = reified_r;
                  result = r;
                }
              } else {
                if(errors)
                {
                  errorframe_t frame = NULL;
                  ast_error_frame(&frame, from,
                    "a member of the union type has an incompatible method "
                    "signature");
                  errorframe_append(&frame, pframe);
                  errorframe_report(&frame, opt->check.errors);
                }

                ast_free_unattached(reified_r);
                deferred_reify_free(r);
                ok = false;
              }
            } else {
              if(!param_names_match(from, reified_result, reified_r, name,
                pframe, opt))
                ok = false;

              ast_free_unattached(reified_r);
              deferred_reify_free(r);
            }
          }
          break;
        }
      }
    }

    child = ast_sibling(child);
  }

  if(reified_result != NULL)
    ast_free_unattached(reified_result);

  if(!ok)
  {
    deferred_reify_free(result);
    result = NULL;
  }

  return result;
}

// A call on a union takes the members' selected specializations when one
// signature satisfies them all and every member's guard was decided.
// Otherwise it takes the members' default methods. Each member's
// specializations satisfy its own default, so whichever one a member selects
// at full instantiation can run behind the default's signature.
static deferred_reification_t* lookup_union(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool errors, bool allow_private)
{
  if(!lookup_member_defaults)
  {
    bool outer_undecided = lookup_saw_undecided_guard;
    lookup_saw_undecided_guard = false;
    deferred_reification_t* r = lookup_union_members(opt, from, type, name,
      false, allow_private);
    bool undecided = lookup_saw_undecided_guard;
    lookup_saw_undecided_guard = outer_undecided || undecided;

    if((r != NULL) && !undecided)
      return r;

    if(r != NULL)
      deferred_reify_free(r);
  }

  bool outer = lookup_member_defaults;
  lookup_member_defaults = true;
  deferred_reification_t* r = lookup_union_members(opt, from, type, name,
    errors, allow_private);
  lookup_member_defaults = outer;
  return r;
}

static deferred_reification_t* lookup_isect(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool errors, bool allow_private)
{
  size_t error_count = errors_get_count(opt->check.errors);
  ast_t* child = ast_child(type);
  deferred_reification_t* result = NULL;
  ast_t* reified_result = NULL;
  bool ok = true;

  while(child != NULL)
  {
    deferred_reification_t* r = lookup_base(opt, from, child, child, name,
      false, allow_private);

    if(r != NULL)
    {
      switch(ast_id(r->ast))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
          // Ignore fields.
          deferred_reify_free(r);
          break;

        default:
          if(result == NULL)
          {
            // If we don't have a result yet, use this one.
            result = r;
          } else {
            if(reified_result == NULL)
              reified_result = deferred_reify_method_def(result, result->ast,
                opt);

            ast_t* reified_r = deferred_reify_method_def(r, r->ast, opt);
            bool changed = false;

            if(!is_subtype_fun(reified_result, reified_r, NULL, opt))
            {
              if(is_subtype_fun(reified_r, reified_result, NULL, opt))
              {
                // Use the subtype function. Require the least specific
                // arguments and return the most specific result.
                ast_free_unattached(reified_result);
                deferred_reify_free(result);
                reified_result = reified_r;
                result = r;
                changed = true;
              }

              // TODO: isect the signatures, to handle arg names and
              // default arguments. This is done even when the functions have
              // no subtype relationship.
            }

            if(!changed)
            {
              ast_free_unattached(reified_r);
              deferred_reify_free(r);
            }
          }
          break;
      }
    }

    child = ast_sibling(child);
  }

  // Each type was looked up without errors, so only a found method whose
  // default argument doesn't type-check reported anything, and then that is
  // the error.
  if(errors && (result == NULL) &&
    (errors_get_count(opt->check.errors) == error_count))
    ast_error(opt->check.errors, from, "couldn't find '%s'", name);

  if(reified_result != NULL)
    ast_free_unattached(reified_result);

  if(!ok)
  {
    deferred_reify_free(result);
    result = NULL;
  }

  return result;
}

static deferred_reification_t* lookup_base(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* type, const char* name, bool errors, bool allow_private)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return lookup_union(opt, from, type, name, errors, allow_private);

    case TK_ISECTTYPE:
      return lookup_isect(opt, from, type, name, errors, allow_private);

    case TK_TUPLETYPE:
      if(errors)
        ast_error(opt->check.errors, from, "can't lookup by name on a tuple");

      return NULL;

    case TK_DONTCARETYPE:
      if(errors)
        ast_error(opt->check.errors, from, "can't lookup by name on '_'");

      return NULL;

    case TK_NOMINAL:
      return lookup_nominal(opt, from, orig, type, name, errors, allow_private);

    case TK_ARROW:
      return lookup_base(opt, from, orig, ast_childidx(type, 1), name, errors,
        allow_private);

    case TK_TYPEPARAMREF:
      return lookup_typeparam(opt, from, orig, type, name, errors,
        allow_private);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      deferred_reification_t* result = lookup_base(opt, from, orig, unfolded,
        name, errors, allow_private);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_FUNTYPE:
      if(errors)
        ast_error(opt->check.errors, from,
          "can't lookup by name on a function type");

      return NULL;

    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      // Can only happen due to a local inference fail earlier
      return NULL;

    default: {}
  }

  // No other kind of type has members.
  pony_assert(!errors);
  return NULL;
}

astlist_t* lookup_reachable_methods(pass_opt_t* opt,
  deferred_reification_t* fun, ast_t* typeargs)
{
  ast_t* group = ast_parent(fun->ast);

  if((group == NULL) || (ast_id(group) != TK_METHODGROUP))
    return astlist_push(NULL, fun->ast);

  ast_t* default_method = ast_child(group);
  astlist_t* list = NULL;

  for(ast_t* spec = ast_sibling(default_method); spec != NULL;
    spec = ast_sibling(spec))
  {
    // A specialization can name its type parameters differently from the
    // default, so bind the call's type arguments to its own.
    deferred_reification_t* spec_fun = deferred_reify_dup(fun);
    ast_free_unattached(spec_fun->method_typeparams);
    spec_fun->method_typeparams = NULL;
    ast_free_unattached(spec_fun->method_typeargs);
    spec_fun->method_typeargs = NULL;

    ast_t* spec_typeparams = ast_childidx(spec, 2);

    if((typeargs != NULL) && (ast_id(spec_typeparams) != TK_NONE))
      deferred_reify_add_method_typeparams(spec_fun, spec_typeparams, typeargs,
        opt);

    guard_result_t r = lookup_evaluate_guard(spec_fun, ast_childidx(spec, 5),
      opt);
    deferred_reify_free(spec_fun);

    if(r == GUARD_FALSE)
      continue;

    list = astlist_push(list, spec);

    if(r == GUARD_TRUE)
      return astlist_reverse(list);
  }

  list = astlist_push(list, default_method);
  return astlist_reverse(list);
}

bool lookup_has_member(ast_t* type, const char* name)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return (def != NULL) && (lookup_member_def(def, name) != NULL);
    }

    case TK_ARROW:
      return lookup_has_member(ast_childidx(type, 1), name);

    default: {}
  }

  return false;
}

deferred_reification_t* lookup(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name)
{
  return lookup_base(opt, from, type, type, name, true, false);
}

deferred_reification_t* lookup_try(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, bool allow_private)
{
  return lookup_base(opt, from, type, type, name, false, allow_private);
}

bool lookup_check_private_type(pass_opt_t* opt, ast_t* from, ast_t* def,
  const char* name, bool errors)
{
  if(is_name_private(name) && (def != NULL) && (opt != NULL) &&
    (ast_nearest(def, TK_MODULE) != opt->check.frame->module))
  {
    if(errors && (from != NULL))
    {
      ast_error(opt->check.errors, from,
        "can't access a private type from another module");
    }

    return false;
  }

  return true;
}

bool lookup_check_private_method(pass_opt_t* opt, ast_t* from, ast_t* def,
  const char* name, bool errors)
{
  if(is_name_private(name) && (def != NULL) && (opt != NULL) &&
    (ast_nearest(def, TK_MODULE) != opt->check.frame->module))
  {
    if(errors && (from != NULL))
    {
      ast_error(opt->check.errors, from,
        "can't lookup private methods from outside the module");
    }

    return false;
  }

  return true;
}

ast_t* lookup_member_def(ast_t* def, const char* name)
{
  if((def == NULL) || (name == NULL))
    return NULL;

  ast_t* find = ast_get(def, name, NULL);

  if(find == NULL)
    return NULL;

  switch(ast_id(find))
  {
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      return find;

    case TK_METHODGROUP:
      return ast_child(find);

    default:
      return NULL;
  }
}
