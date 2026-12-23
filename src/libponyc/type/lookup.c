#include "lookup.h"
#include "guard.h"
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
#include "../expr/call.h"
#include "../expr/literal.h"
#include "ponyassert.h"
#include <string.h>

// Set while looking up a union's members with their default methods.
static __pony_thread_local bool lookup_member_defaults = false;

// Set when a lookup meets an undecided guard, so a union knows that a member
// took its default method only because its guard wasn't decided yet.
static __pony_thread_local bool lookup_saw_undecided_guard = false;

// A list of types on the stack, the innermost one first.
typedef struct type_stack_t
{
  ast_t* type;
  struct type_stack_t* outer;
} type_stack_t;

// The methods that a lookup finds, the last one found first. `check_typeargs`
// is true when an intersection's member only counts if its method accepts the
// first `written` of `typeargs`, with its own defaults for the rest. `in_isect`
// is true while the lookup is on a member of an intersection. `called_on` has
// the types for found_method_t's `called_on`. It's NULL when the lookup is for a
// `.>` chain, which has its own rules for the methods that count. `views` has
// the type parameters and arrows that the lookup is inside. During a lookup on a
// type parameter's constraint, `receiver` is that type parameter, or an arrow or
// an alias to it. When one type parameter constrains another, it's the outermost
// one. Otherwise it's NULL. With `each_member`, a union's members each count by
// themselves, for a union whose members' methods don't agree on a signature.
typedef struct found_methods_t
{
  ast_t* typeargs;
  size_t written;
  bool check_typeargs;
  bool in_isect;
  type_stack_t* called_on;
  type_stack_t* views;
  ast_t* receiver;
  found_method_t* first;
  bool each_member;
} found_methods_t;

// When `found` isn't NULL, the lookup adds to it and doesn't check default
// arguments. A lookup that returns NULL adds nothing, except from a union that
// counts_union_members holds for.
// `orig` is the type of the method's `this`. `call_type` is the type that the
// call is on. When it's NULL, the method of an intersection is chosen without
// checking that the receiver can call it.
static deferred_reification_t* lookup_base(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found);

static bool arrow_right_can_be_box_or_tag(ast_t* right, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(right, caps, ephs, &count, opt) || (count == 0))
    return true;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if((c == TK_BOX) || (c == TK_TAG))
      return true;
  }

  return false;
}

static bool arrow_can_yield_non_eph_iso_or_trn(ast_t* type, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) || (count == 0))
    return true;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if((e != TK_EPHEMERAL) && ((c == TK_ISO) || (c == TK_TRN)))
      return true;
  }

  return false;
}

// Downcast isolated capabilities on the left side of a TK_ARROW receiver so
// `this->` in a `fun box` method never adapts through `iso` or `trn` (#1887).
// When `eph_val` is set, the receiver's ephemeral `iso^`/`trn^` count as
// `val` and stay unchanged.
static ast_t* downcast_arrow_left(ast_t* left, ast_t* right, bool eph_val,
  ast_t* from, pass_opt_t* opt)
{
  bool is_chain = (from != NULL) && ((ast_id(from) == TK_CHAIN) ||
    (ast_id(from) == TK_FUNCHAIN) || (ast_id(from) == TK_BECHAIN));

  switch(ast_id(left))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(left);

      if(unfolded == NULL)
        return left;

      ast_t* res = downcast_arrow_left(unfolded, right, eph_val, from, opt);

      if(res != unfolded)
        ast_free_unattached(unfolded);

      return res;
    }

    case TK_TRN:
      return ast_from(left, TK_BOX);

    case TK_ISO:
      if(!arrow_right_can_be_box_or_tag(right, opt))
        return ast_from(left, TK_REF);

      return left;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id cap = type_cap(left);
      token_id eph = type_eph(left);
      cap_aliasing(&cap, &eph);

      if(cap == TK_ISO)
      {
        if(eph == TK_EPHEMERAL)
        {
          if(eph_val)
            return left;

          return convert_cap_and_ephemeral(left, TK_REF, TK_NONE,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);
        }

        if(!arrow_right_can_be_box_or_tag(right, opt))
          return convert_cap_and_ephemeral(left, TK_REF, TK_NONE,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);

        return left;
      }

      if(cap == TK_TRN)
      {
        if(eph == TK_EPHEMERAL)
        {
          if(eph_val)
            return left;

          token_id target = is_chain ? TK_BOX : TK_REF;
          return convert_cap_and_ephemeral(left, target, TK_NONE,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);
        }

        return convert_cap_and_ephemeral(left, TK_BOX, TK_NONE,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);
      }

      return left;
    }

    case TK_ARROW:
    {
      // A left side with whole-type steps is judged as its least upper bound.
      if(!arrow_mods_empty(left))
      {
        ast_t* bound = viewpoint_arrow_lub_target(left,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left, opt);

        if(bound == NULL)
          return left;

        ast_t* res = downcast_arrow_left(bound, right, eph_val, from, opt);

        if(res != bound)
          ast_free_unattached(bound);

        return res;
      }

      // When `eph_val` is set, ephemeral iso^/trn^ from `left` count as val.
      if(eph_val && !arrow_can_yield_non_eph_iso_or_trn(left, opt))
        return left;

      AST_GET_CHILDREN(left, inner_left, inner_right);
      viewpoint_downgrade_t inner_d = viewpoint_arrow_downgrade(left, opt);
      VIEWPOINT_DOWNGRADE_SHADOW(left, inner_d);
      bool inner_eph_val = inner_d != VIEWPOINT_DOWNGRADE_NEVER;
      ast_t* new_right = downcast_arrow_left(inner_right, right, eph_val, from,
        opt);
      // Pass pre-downcast `inner_right` so downcasting an inner `trn` to `box`
      // does not keep an enclosing `iso` as `iso` and collapse `iso->box` to
      // `tag`.
      ast_t* new_left = downcast_arrow_left(inner_left, inner_right,
        inner_eph_val, from, opt);

      if((new_left == inner_left) && (new_right == inner_right))
        return left;

      ast_t* res = viewpoint_rebuild_arrow(left, new_left, new_right,
        VIEWPOINT_REBUILD_KEEP, opt);

      if(new_left != inner_left)
        ast_free_unattached(new_left);

      if(new_right != inner_right)
        ast_free_unattached(new_right);

      return (res != NULL) ? res : left;
    }

    default:
      return left;
  }
}

// When a box method is called on an iso or trn receiver, `this->` must not
// adapt through iso or trn (#1887). Replaces isolated capabilities in
// `receiver` where needed, returning a new copy if modified or `receiver`
// otherwise. `from` supplies the source position for recorded capability
// entries.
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
      // A receiver with whole-type steps is judged as its least upper bound.
      if(!arrow_mods_empty(receiver))
      {
        ast_t* bound = viewpoint_arrow_lub_target(receiver,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : receiver, opt);

        if(bound == NULL)
          return receiver;

        ast_t* res = downcast_iso_trn_receiver_to_ref(bound, from, opt);

        if(res != bound)
          ast_free_unattached(bound);

        return res;
      }

      AST_GET_CHILDREN(receiver, left, right);
      viewpoint_downgrade_t d = viewpoint_arrow_downgrade(receiver, opt);
      VIEWPOINT_DOWNGRADE_SHADOW(receiver, d);
      bool eph_val = d != VIEWPOINT_DOWNGRADE_NEVER;

      ast_t* downcasted_right = downcast_iso_trn_receiver_to_ref(right, from,
        opt);
      // Pass pre-downcast `right` so downcasting an inner `trn` to `box` does
      // not keep an outer `iso` as `iso` and collapse `iso->box` to `tag`.
      ast_t* downcasted_left = downcast_arrow_left(left, right, eph_val, from,
        opt);

      if((downcasted_left == left) && (downcasted_right == right))
        return receiver;

      ast_t* cur = viewpoint_rebuild_arrow(receiver, downcasted_left,
        downcasted_right, VIEWPOINT_REBUILD_KEEP, opt);

      if(downcasted_left != left)
        ast_free_unattached(downcasted_left);

      if(downcasted_right != right)
        ast_free_unattached(downcasted_right);

      if((cur != NULL) && (ast_id(cur) != TK_ARROW))
      {
        ast_t* final = downcast_iso_trn_receiver_to_ref(cur, from, opt);

        if(final != cur)
        {
          ast_free_unattached(cur);
          cur = final;
        }
      }

      return (cur != NULL) ? cur : receiver;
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

      ast_t* r_sub = deferred_reify_keep_isects(fun, subtype, opt);
      ast_t* r_super = deferred_reify_keep_isects(fun, supertype, opt);
      guard_result_t result;

      if(guard_type_open(r_super) ||
        (guard_type_open(r_sub) && !cap_decides_guard(r_sub, r_super, opt)))
        result = GUARD_UNDECIDED;
      else if(is_subtype_condition(r_sub, r_super, opt))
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
  ast_t* orig, ast_t* type, const char* name, bool errors, bool allow_private,
  bool check_defaults)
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
          ast_t* spec = lookup_select_specialization(find, typeparams,
            ast_childidx(type, 2), orig, opt);

          if(spec != NULL)
            find = spec;
        }

        // Typecheck default args immediately.
        if((opt != NULL) && check_defaults)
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
              // where the method is written, and taken from there. If that
              // trait's method isn't found, the default is checked here.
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

// The type parameter that `def`'s constraint names, or NULL.
static ast_t* constraint_typeparam_def(ast_t* def)
{
  ast_t* constraint = ast_childidx(def, 1);

  if(ast_id(constraint) != TK_TYPEPARAMREF)
    return NULL;

  return (ast_t*)ast_data(constraint);
}

// Whether `def` is on a loop of bare type parameter constraints, as in
// `[A: B, B: A]`. An unconstrained `[A]` has the constraint `A`, a loop of
// one. Such a loop constrains nothing. A type parameter whose chain only
// leads into a loop, such as `C` in `[C: B, B: A, A: B]`, isn't on it.
static bool on_constraint_loop(ast_t* def)
{
  ast_t* slow = def;
  ast_t* fast = def;

  while(true)
  {
    for(int i = 0; i < 2; i++)
    {
      fast = constraint_typeparam_def(fast);

      if(fast == NULL)
        return false;

      if(fast == def)
        return true;
    }

    slow = constraint_typeparam_def(slow);

    // A loop that doesn't pass through `def`.
    if(slow == fast)
      return false;
  }
}

// Make `orig` what `this` stands for in `method`, with the same iso/trn-to-ref
// downcast that lookup_nominal applies.
static void set_thistype(deferred_reification_t* method, ast_t* orig,
  ast_t* from, pass_opt_t* opt)
{
  ast_t* thistype = ast_dup(orig);

  if((ast_id(method->ast) == TK_FUN) &&
    (ast_id(ast_child(method->ast)) == TK_BOX))
  {
    ast_t* downcast = downcast_iso_trn_receiver_to_ref(thistype, from, opt);

    if(downcast != thistype)
      ast_free(thistype);

    thistype = downcast;
  }

  ast_free(method->thistype);
  method->thistype = thistype;
}

static void add_method(found_methods_t* found, deferred_reification_t* method,
  ast_t* from, pass_opt_t* opt)
{
  switch(ast_id(method->ast))
  {
    case TK_NEW:
    case TK_FUN:
    case TK_BE:
      break;

    default:
      return;
  }

  found_method_t* m = POOL_ALLOC(found_method_t);
  m->method = method->ast;
  m->reify = deferred_reify_dup(method);
  m->called_on = NULL;

  // A call on a type parameter has it as `this`, not a member of its
  // constraint.
  if((found->receiver != NULL) && (m->reify->thistype != NULL))
    set_thistype(m->reify, found->receiver, from, opt);

  for(type_stack_t* t = found->called_on; t != NULL; t = t->outer)
    m->called_on = astlist_push(m->called_on, ast_dup(t->type));

  m->next = found->first;
  found->first = m;
}

// Whether each member of a union counts by itself, whatever the union's other
// members have. Inside an intersection they do: `((A | B) & C)` is
// `((A & C) | (B & C))`.
static bool counts_union_members(found_methods_t* found)
{
  return (found != NULL) && (found->each_member ||
    (found->in_isect && (found->called_on != NULL)));
}

// Drop the methods found after `first`, or all of them when `first` is NULL.
static void drop_methods(found_methods_t* found, found_method_t* first)
{
  while(found->first != first)
  {
    found_method_t* m = found->first;
    found->first = m->next;

    while(m->called_on != NULL)
    {
      ast_t* type;
      m->called_on = astlist_pop(m->called_on, &type);
      ast_free_unattached(type);
    }

    deferred_reify_free(m->reify);
    POOL_FREE(found_method_t, m);
  }
}

// `member`, a union's member, as the type parameters and arrows that the lookup
// is inside make it. Unattached, unless it's `member` itself.
static ast_t* view_member(found_methods_t* found, ast_t* member,
  pass_opt_t* opt)
{
  ast_t* type = member;

  for(type_stack_t* v = found->views; v != NULL; v = v->outer)
  {
    ast_t* viewed = (ast_id(v->type) == TK_ARROW) ?
      viewpoint_rebuild_arrow(v->type, ast_child(v->type), type,
        VIEWPOINT_REBUILD_KEEP, opt) :
      reify_typeparamref_typearg(v->type, type, opt);

    if((viewed == NULL) || (viewed == type))
      continue;

    if(type != member)
      ast_free_unattached(type);

    type = viewed;
  }

  return type;
}

// Whether the receiver can be a `member`, a member of a union that the lookup
// is on. False only when the constraint of a type parameter around the union
// rules it out.
static bool receiver_can_be(found_methods_t* found, ast_t* member,
  pass_opt_t* opt)
{
  for(type_stack_t* v = found->views; v != NULL; v = v->outer)
  {
    // Outside an arrow, or a change to the type parameter's capability, the
    // member has another capability than the one it's written with. The
    // constraints there can't be compared with `member`.
    if(ast_id(v->type) != TK_TYPEPARAMREF)
      return true;

    if(!typeparam_can_be((ast_t*)ast_data(v->type), member, opt))
      return false;

    if(!cap_series_empty(v->type) || (type_eph(v->type) != TK_NONE))
      return true;
  }

  return true;
}

// Whether the receiver can be a member of `type`, a union that the lookup is
// on.
static bool receiver_can_be_any(found_methods_t* found, ast_t* type,
  pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(receiver_can_be(found, child, opt))
      return true;
  }

  return false;
}

// The method type arguments of a call that uses `method`: the first `written`
// of `typeargs`, with the method's own defaults for the rest. With `all`,
// `written` is all of them, so the method's defaults don't count. NULL if the
// method doesn't accept them. Without `concrete`, it accepts a type argument
// that has to be concrete and isn't. When `receiver` isn't NULL, it's what
// `this` stands for. The caller frees the result.
static ast_t* typeargs_for_method(deferred_reification_t* method,
  ast_t* receiver, ast_t* typeargs, size_t written, bool all, bool concrete,
  ast_t* from, pass_opt_t* opt)
{
  // A constraint can mention `this`, which is the receiver of the call. A union
  // around the intersection compares its members' methods with `this` as each
  // member, so put that back afterwards.
  ast_t* member_thistype = method->thistype;

  if((receiver != NULL) && (member_thistype != NULL))
  {
    method->thistype = NULL;
    set_thistype(method, receiver, from, opt);
  }

  ast_t* r_method = deferred_reify_method_def(method, method->ast, opt);

  if(method->thistype != member_thistype)
  {
    ast_free(method->thistype);
    method->thistype = member_thistype;
  }

  ast_t* typeparams = ast_dup(ast_childidx(r_method, 2));
  ast_free_unattached(r_method);
  ast_t* result = NULL;

  if(ast_id(typeparams) != TK_NONE)
  {
    result = ast_from(typeargs, TK_TYPEARGS);
    ast_t* typearg = ast_child(typeargs);

    for(size_t i = 0; i < written; i++)
    {
      ast_append(result, typearg);
      typearg = ast_sibling(typearg);
    }

    bool ok = (all ?
        (ast_childcount(typeparams) == written) :
        reify_defaults(typeparams, result, false, opt)) &&
      (concrete ? check_constraints(NULL, typeparams, result, false, opt) :
        typeargs_meet_constraints(typeparams, result, opt));

    if(!ok)
    {
      ast_free_unattached(result);
      result = NULL;
    }
  }

  ast_free_unattached(typeparams);
  return result;
}

// Whether `method` accepts a call's method type arguments. `typeargs` is NULL
// when the call has none, and then only a method without type parameters
// accepts them. The other arguments are those of typeargs_for_method.
static bool accepts_typeargs(deferred_reification_t* method, ast_t* receiver,
  ast_t* typeargs, size_t written, bool all, bool concrete, ast_t* from,
  pass_opt_t* opt)
{
  if(typeargs == NULL)
    return ast_id(ast_childidx(method->ast, 2)) == TK_NONE;

  ast_t* own = typeargs_for_method(method, receiver, typeargs, written, all,
    concrete, from, opt);
  bool ok = own != NULL;
  ast_free_unattached(own);
  return ok;
}

// Whether `method`, found on one member of an intersection, isn't a field and
// accepts the call's method type arguments. Accepts any type arguments when
// `found->check_typeargs` is false, or when `method` is bare and the call is a
// chain. A constructor can't be chained. Doesn't check the receiver's
// capability.
static bool call_can_use(found_methods_t* found, deferred_reification_t* method,
  ast_t* from, pass_opt_t* opt)
{
  bool for_chain = found->called_on == NULL;

  if((ast_id(method->ast) != TK_FUN) && (ast_id(method->ast) != TK_BE) &&
    (for_chain || (ast_id(method->ast) != TK_NEW)))
    return false;

  // A chain can't use a type with a bare member method, whatever its type
  // arguments are.
  if(!found->check_typeargs ||
    (for_chain && (ast_id(ast_child(method->ast)) == TK_AT)))
    return true;

  // A chain has all of the call's type arguments, defaults included.
  return accepts_typeargs(method, found->receiver, found->typeargs,
    found->written, for_chain, true, from, opt);
}

static deferred_reification_t* lookup_typeparam(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found)
{
  ast_t* def = (ast_t*)ast_data(type);
  ast_t* constraint = ast_childidx(def, 1);

  if(on_constraint_loop(def))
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

  bool outermost = (found != NULL) && (found->receiver == NULL);

  if(outermost)
    found->receiver = orig;

  type_stack_t view = {type, (found != NULL) ? found->views : NULL};

  if(found != NULL)
    found->views = &view;

  // Lookup on the constraint instead.
  deferred_reification_t* result = lookup_base(opt, from, orig, call_type,
    constraint, name, errors, allow_private, found);

  if(found != NULL)
    found->views = view.outer;

  if(outermost)
    found->receiver = NULL;

  // The constraint lookup may have set thistype to one member of an
  // intersection or union constraint. The actual receiver is the type parameter
  // itself.
  if((result != NULL) && (result->thistype != NULL))
    set_thistype(result, orig, from, opt);

  return result;
}

static deferred_reification_t* lookup_isect(pass_opt_t* opt, ast_t* from,
  ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found);

static deferred_reification_t* lookup_union_members(pass_opt_t* opt,
  ast_t* from, ast_t* orig, ast_t* call_type, ast_t* type, const char* name,
  bool errors, bool allow_private, found_methods_t* found)
{
  // A type parameter or an arrow around the union can give its members another
  // capability than the one they're written with. call_type is NULL when
  // a type parameter or an arrow is around a type that contains this union.
  bool written_cap = (call_type == orig) &&
    (ast_id(orig) != TK_TYPEPARAMREF) && (ast_id(orig) != TK_ARROW);
  ast_t* child = ast_child(type);
  deferred_reification_t* result = NULL;
  ast_t* reified_result = NULL;
  bool ok = true;
  bool need_called_on = (found != NULL) && (found->called_on != NULL);

  // If the constraints rule every member out, the receiver is never one of
  // them. Every member counts then, so that the call still has a method.
  bool can_be_any = need_called_on && receiver_can_be_any(found, type, opt);

  while(child != NULL)
  {
    type_stack_t called_on = {NULL, NULL};
    found_method_t* found_first = (found != NULL) ? found->first : NULL;

    if(need_called_on)
    {
      called_on.type = view_member(found, child, opt);
      called_on.outer = found->called_on;
      found->called_on = &called_on;
    }

    deferred_reification_t* r = lookup_base(opt, from, child,
      written_cap ? child : NULL, child, name, errors, allow_private, found);

    if(need_called_on)
    {
      found->called_on = called_on.outer;

      if(called_on.type != child)
        ast_free_unattached(called_on.type);

      if(can_be_any && !receiver_can_be(found, child, opt))
        drop_methods(found, found_first);
    }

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
              reified_result = deferred_reify_method_def_apart(result,
                result->ast, type, opt);

            ast_t* reified_r = deferred_reify_method_def_apart(r, r->ast, type,
              opt);

            // The members can disagree on whether they need a concrete type
            // argument. lookup_check_concrete checks the call against each.
            if(!is_subtype_fun_ignore_concrete(reified_r, reified_result,
              pframe, opt))
            {
              if(is_subtype_fun_ignore_concrete(reified_result, reified_r,
                pframe, opt))
              {
                // Use the supertype function. Require the most specific
                // arguments and return the least specific result.
                if(errors)
                  errorframe_discard(pframe);

                ast_free_unattached(reified_result);
                deferred_reify_free(result);
                reified_result = reified_r;
                result = r;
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
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found)
{
  found_method_t* found_first = (found != NULL) ? found->first : NULL;
  found_method_t* selected = found_first;

  if(!lookup_member_defaults)
  {
    bool outer_undecided = lookup_saw_undecided_guard;
    lookup_saw_undecided_guard = false;
    deferred_reification_t* r = lookup_union_members(opt, from, orig, call_type,
      type, name, false, allow_private, found);
    bool undecided = lookup_saw_undecided_guard;
    lookup_saw_undecided_guard = outer_undecided || undecided;

    if((r != NULL) && !undecided)
      return r;

    if(r != NULL)
      deferred_reify_free(r);

    if(counts_union_members(found))
    {
      // Set these aside, in case the default methods don't agree either.
      selected = found->first;
      found->first = found_first;
    } else if(found != NULL) {
      drop_methods(found, found_first);
    }
  }

  bool outer = lookup_member_defaults;
  lookup_member_defaults = true;
  deferred_reification_t* r = lookup_union_members(opt, from, orig, call_type,
    type, name, errors, allow_private, found);
  lookup_member_defaults = outer;

  if(selected != found_first)
  {
    // Without one signature for the whole union, each member uses the method
    // that it selects.
    found_method_t* unused = (r != NULL) ? selected : found->first;
    found_method_t* used = (r != NULL) ? found->first : selected;
    found->first = unused;
    drop_methods(found, found_first);
    found->first = used;
  }

  if((r == NULL) && (found != NULL) && !counts_union_members(found))
  {
    drop_methods(found, found_first);

    if(found->check_typeargs)
    {
      // The call checks its type arguments against only one member's method.
      // Another member can be an intersection whose methods don't accept them,
      // and any of its methods can be the one that runs.
      found->check_typeargs = false;
      r = lookup_union(opt, from, orig, call_type, type, name, errors,
        allow_private, found);
      found->check_typeargs = true;
    }
  }

  return r;
}

bool cap_can_recover(token_id cap)
{
  switch(cap)
  {
    case TK_ISO:
    case TK_TRN:
    case TK_VAL:
    case TK_TAG:
      return false;

    case TK_REF:
    case TK_BOX:
      return true;

    default:
      pony_assert(0);
      return false;
  }
}

void receiver_check_types(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* r_type, token_id cap, bool can_recover, ast_t** a_type,
  ast_t** t_type)
{
  *t_type = convert_cap_and_ephemeral(r_type, cap, TK_EPHEMERAL, CAPENTRY_NEED,
    lhs);

  if(can_recover && cap_can_recover(cap))
    *a_type = unisolated(r_type, call, opt);
  else
    *a_type = r_type;
}

bool receiver_type_may_call(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* r_type, token_id cap, bool can_recover)
{
  ast_t* a_type;
  ast_t* t_type;
  receiver_check_types(opt, call, lhs, r_type, cap, can_recover, &a_type,
    &t_type);
  bool ok = is_subtype(a_type, t_type, NULL, opt);

  if(a_type != r_type)
    ast_free_unattached(a_type);

  ast_free_unattached(t_type);
  return ok;
}

bool method_checks_receiver(ast_t* method)
{
  return (ast_id(method) == TK_FUN) && (ast_id(ast_child(method)) != TK_AT);
}

// Whether a call on `receiver` can run `method`. A call whose arguments rule
// out recovering the receiver can still fail.
static bool receiver_may_run(ast_t* receiver, deferred_reification_t* method,
  ast_t* from, pass_opt_t* opt)
{
  if(!method_checks_receiver(method->ast))
    return true;

  switch(ast_id(receiver))
  {
    case TK_UNIONTYPE:
      // Each member only has to match itself with the method's capability.
      // Comparing the whole union would compare each member with all of them.
      for(ast_t* child = ast_child(receiver); child != NULL;
        child = ast_sibling(child))
      {
        if(!receiver_may_run(child, method, from, opt))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(receiver);

      if(unfolded == NULL)
        return false;

      bool ok = receiver_may_run(unfolded, method, from, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return receiver_type_may_call(opt, from, from, receiver,
        ast_id(ast_child(method->ast)), true);
  }
}

// Replace `*best` with `method` if `*best` is NULL, or if the signature of
// `method` is a subtype of that of `*best` and not equal to it: it takes the
// least specific arguments and returns the most specific result. Takes
// ownership of `method`. `*signature` is the signature of `*best`, or NULL when
// nothing needed it yet. The caller frees both. `whole` is as in method_call_t.
static void keep_best_method(pass_opt_t* opt, ast_t* whole,
  deferred_reification_t** best, ast_t** signature,
  deferred_reification_t* method)
{
  if(*best == NULL)
  {
    *best = method;
    return;
  }

  if(*signature == NULL)
    *signature = deferred_reify_method_def_apart(*best, (*best)->ast, whole,
      opt);

  ast_t* r_method = deferred_reify_method_def_apart(method, method->ast, whole,
    opt);

  // Only the signatures choose the method. If they are equal, the first one
  // stays, whichever needs a concrete type argument.
  // TODO(#6992): combine the members' default arguments, also when neither
  // function is a subtype of the other.
  if(!is_subtype_fun_ignore_concrete(*signature, r_method, NULL, opt) &&
    is_subtype_fun_ignore_concrete(r_method, *signature, NULL, opt))
  {
    ast_free_unattached(*signature);
    deferred_reify_free(*best);
    *signature = r_method;
    *best = method;
  } else {
    ast_free_unattached(r_method);
    deferred_reify_free(method);
  }
}

// The method of one member of an intersection: the first member's, or a later
// one's when that is a subtype of it. When `receiver` isn't NULL, only methods
// that it can call count.
static deferred_reification_t* isect_pick(pass_opt_t* opt, ast_t* from,
  ast_t* type, ast_t* receiver, const char* name, bool allow_private,
  found_methods_t* found)
{
  deferred_reification_t* result = NULL;
  ast_t* reified_result = NULL;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    found_method_t* found_first = (found != NULL) ? found->first : NULL;
    deferred_reification_t* r = lookup_base(opt, from, child, receiver, child,
      name, false, allow_private, found);

    if(r == NULL)
      continue;

    if((found != NULL) && !call_can_use(found, r, from, opt))
    {
      if(!counts_union_members(found))
        drop_methods(found, found_first);

      deferred_reify_free(r);
      continue;
    }

    token_id id = ast_id(r->ast);

    // Ignore fields, and methods that the receiver can't call.
    if((id == TK_FVAR) || (id == TK_FLET) || (id == TK_EMBED) ||
      ((receiver != NULL) && !receiver_may_run(receiver, r, from, opt)))
    {
      deferred_reify_free(r);
      continue;
    }

    keep_best_method(opt, type, &result, &reified_result, r);
  }

  ast_free_unattached(reified_result);
  return result;
}

static deferred_reification_t* lookup_isect(pass_opt_t* opt, ast_t* from,
  ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found)
{
  size_t error_count = errors_get_count(opt->check.errors);
  bool outer_isect = (found != NULL) && found->in_isect;

  if(found != NULL)
    found->in_isect = true;

  deferred_reification_t* result = isect_pick(opt, from, type, NULL, name,
    allow_private, found);

  if(found != NULL)
  {
    found->in_isect = outer_isect;

    // With `found`, isect_pick skips methods that reject the call's type
    // arguments, so it can return another method than it does without `found`.
    // A union compares the returned method with those of its other members, so
    // return the one that a lookup without `found` gives.
    if(result != NULL)
    {
      deferred_reify_free(result);
      result = isect_pick(opt, from, type, NULL, name, allow_private, NULL);
    }
  }

  // If the receiver can't call that method, use one that it can. Without `from`
  // the lookup isn't for a call in the source, so there's no receiver to check.
  if((result != NULL) && (call_type != NULL) && (from != NULL) &&
    !receiver_may_run(call_type, result, from, opt))
  {
    deferred_reification_t* callable = isect_pick(opt, from, type, call_type,
      name, allow_private, NULL);

    if(callable != NULL)
    {
      deferred_reify_free(result);
      result = callable;
    }
  }

  // Each type was looked up without errors, so only a found method whose
  // default argument doesn't type-check reported anything, and then that is
  // the error.
  if(errors && (result == NULL) &&
    (errors_get_count(opt->check.errors) == error_count))
    ast_error(opt->check.errors, from, "couldn't find '%s'", name);

  return result;
}

static deferred_reification_t* lookup_base(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return lookup_union(opt, from, orig, call_type, type, name, errors,
        allow_private, found);

    case TK_ISECTTYPE:
      return lookup_isect(opt, from, call_type, type, name, errors,
        allow_private, found);

    case TK_TUPLETYPE:
      if(errors)
        ast_error(opt->check.errors, from, "can't lookup by name on a tuple");

      return NULL;

    case TK_DONTCARETYPE:
      if(errors)
        ast_error(opt->check.errors, from, "can't lookup by name on '_'");

      return NULL;

    case TK_NOMINAL:
    {
      deferred_reification_t* result = lookup_nominal(opt, from, orig, type,
        name, errors, allow_private, found == NULL);

      if((result != NULL) && (found != NULL) &&
        (!counts_union_members(found) ||
          call_can_use(found, result, from, opt)))
        add_method(found, result, from, opt);

      return result;
    }

    case TK_ARROW:
    {
      type_stack_t view = {type, (found != NULL) ? found->views : NULL};

      if(found != NULL)
        found->views = &view;

      deferred_reification_t* result = lookup_base(opt, from, orig, call_type,
        ast_childidx(type, 1), name, errors, allow_private, found);

      if(found != NULL)
        found->views = view.outer;

      return result;
    }

    case TK_TYPEPARAMREF:
      return lookup_typeparam(opt, from, orig, call_type, type, name, errors,
        allow_private, found);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      deferred_reification_t* result = lookup_base(opt, from, orig, call_type,
        unfolded, name, errors, allow_private, found);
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
    deferred_reification_t* spec_fun = deferred_reify_dup_for(fun,
      ast_childidx(spec, 2), typeargs, opt);
    guard_result_t r = lookup_evaluate_guard(spec_fun, ast_childidx(spec, 5),
      opt);
    deferred_reify_free(spec_fun);

    if(r == GUARD_FALSE)
      continue;

    list = astlist_push(list, spec);

    if(r == GUARD_TRUE)
      return astlist_reverse(list);
  }

  if(!ast_checkflag(default_method, AST_FLAG_OVERRIDDEN_DEFAULT))
    list = astlist_push(list, default_method);
  return astlist_reverse(list);
}

static found_method_t* find_methods(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, size_t written, bool check_typeargs,
  bool need_called_on, bool each_member)
{
  type_stack_t whole = {type, NULL};
  found_methods_t found = {typeargs, written, check_typeargs, false,
    need_called_on ? &whole : NULL, NULL, NULL, NULL, each_member};
  deferred_reify_free(lookup_base(opt, from, type, type, type, name, false,
    false, &found));

  found_method_t* list = NULL;

  while(found.first != NULL)
  {
    found_method_t* m = found.first;
    found.first = m->next;
    m->next = list;
    list = m;
  }

  return list;
}

found_method_t* lookup_methods(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, size_t written)
{
  found_method_t* list = find_methods(opt, from, type, name, typeargs, written,
    written != 0, true, false);

  // lookup_call can find a method for a union where lookup_base finds none.
  if(list == NULL)
    list = find_methods(opt, from, type, name, typeargs, written, written != 0,
      true, true);

  return list;
}

static ast_t* total_constructor(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, found_methods_t* call, type_stack_t* followed)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      ast_t* first = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* total = total_constructor(opt, from, child, name, call,
          followed);

        if(total == NULL)
          return NULL;

        if(first == NULL)
          first = total;
      }

      return first;
    }

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* total = total_constructor(opt, from, child, name, call,
          followed);

        if(total != NULL)
          return total;
      }

      return NULL;

    case TK_NOMINAL:
    {
      deferred_reification_t* fun = lookup_nominal(opt, from, type, type, name,
        false, true, false);

      if(fun == NULL)
        return NULL;

      ast_t* method = fun->ast;
      bool total = (ast_id(method) == TK_NEW) &&
        (ast_id(ast_childidx(method, 6)) != TK_QUESTION) &&
        call_can_use(call, fun, from, opt);
      deferred_reify_free(fun);
      return total ? method : NULL;
    }

    case TK_ARROW:
      return total_constructor(opt, from, ast_childidx(type, 1), name, call,
        followed);

    case TK_TYPEPARAMREF:
    {
      ast_t* def = typeparam_resolve(type, from, opt->strtab);

      // Constraints and narrowings can lead back to the same type parameter:
      // `B: A` where `A <: B` holds.
      for(type_stack_t* f = followed; f != NULL; f = f->outer)
      {
        if(f->type == def)
          return NULL;
      }

      type_stack_t follow = {def, followed};
      return total_constructor(opt, from, ast_childidx(def, 1), name, call,
        &follow);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* total = total_constructor(opt, from, unfolded, name, call,
        followed);
      ast_free_unattached(unfolded);
      return total;
    }

    default:
      return NULL;
  }
}

ast_t* lookup_total_constructor(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs)
{
  type_stack_t whole = {type, NULL};
  size_t written = (typeargs != NULL) ? ast_childcount(typeargs) : 0;
  found_methods_t call = {typeargs, written, true, false, &whole, NULL, NULL,
    NULL, false};
  return total_constructor(opt, from, type, name, &call, NULL);
}

void found_method_free(found_method_t* list)
{
  found_methods_t found = {NULL, 0, false, false, NULL, NULL, NULL, list,
    false};
  drop_methods(&found, NULL);
}

static int method_caps(found_method_t* list, token_id* caps)
{
  int count = 0;

  for(found_method_t* m = list; m != NULL; m = m->next)
  {
    token_id cap;

    switch(ast_id(m->method))
    {
      case TK_FUN:
        cap = ast_id(ast_child(m->method));
        break;

      case TK_BE:
        // A behaviour leaves its receiver as it is, the same as a tag method.
        cap = TK_TAG;
        break;

      default:
        continue;
    }

    int i = 0;

    while((i < count) && (caps[i] != cap))
      i++;

    if(i == count)
    {
      pony_assert(count < FUN_CAP_MAX);
      caps[count++] = cap;
    }
  }

  return count;
}

int lookup_method_caps(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, token_id* caps)
{
  size_t written = (typeargs != NULL) ? ast_childcount(typeargs) : 0;
  found_method_t* list = find_methods(opt, from, type, name, typeargs, written,
    true, false, false);
  int count = method_caps(list, caps);
  found_method_free(list);

  if(count == 0)
  {
    // `type` can be one member of the union that the call is on, so this is the
    // same case as in lookup_union.
    list = find_methods(opt, from, type, name, typeargs, written, false,
      false, false);
    count = method_caps(list, caps);
    found_method_free(list);
  }

  if(count == 0)
  {
    // lookup_call can find a method for a union where lookup_base finds none.
    list = find_methods(opt, from, type, name, typeargs, written, false,
      false, true);
    count = method_caps(list, caps);
    found_method_free(list);
  }

  return count;
}

// A call that call_candidates finds methods for. `written` and `all` are as for
// typeargs_for_method, and `receiver` is as in found_methods_t. Only bare
// methods count when `bare` is true, and only others when it's false. With
// `check_defaults`, a default argument that doesn't type-check reports an
// error. `whole` is the type that the call is on, or its constraint if that
// type is a type parameter: the signatures of its members' methods are compared
// with each other, so they're filled in apart from it (reify_method_def_apart).
typedef struct method_call_t
{
  ast_t* from;
  const char* name;
  bool allow_private;
  bool check_defaults;
  ast_t* typeargs;
  size_t written;
  bool all;
  bool bare;
  ast_t* receiver;
  ast_t* whole;
} method_call_t;

typedef struct candidate_t
{
  deferred_reification_t* method;
  ast_t* signature;

  // Whether an earlier candidate can stand in for this one.
  bool repeated;

  // Whether the call can't use this method, only because this one, or every
  // method of some union member, needs a concrete type argument. The object's
  // own method is still a subtype of it. So it counts when each member of
  // a union has to have a subtype of another method.
  bool needs_concrete;

  struct candidate_t* next;
} candidate_t;

static void candidate_free(candidate_t* c)
{
  ast_free_unattached(c->signature);
  deferred_reify_free(c->method);
  POOL_FREE(candidate_t, c);
}

static void candidates_free(candidate_t* list)
{
  while(list != NULL)
  {
    candidate_t* next = list->next;
    candidate_free(list);
    list = next;
  }
}

static candidate_t* call_candidates(pass_opt_t* opt, method_call_t* call,
  ast_t* orig, ast_t* type);

static candidate_t* nominal_candidate(pass_opt_t* opt, method_call_t* call,
  ast_t* orig, ast_t* type)
{
  deferred_reification_t* method = lookup_nominal(opt, call->from, orig, type,
    call->name, false, call->allow_private, call->check_defaults);

  if(method == NULL)
    return NULL;

  token_id id = ast_id(method->ast);

  bool ok = ((id == TK_FUN) || (id == TK_BE) || (id == TK_NEW)) &&
    ((ast_id(ast_child(method->ast)) == TK_AT) == call->bare);
  bool needs_concrete = false;

  if(ok && !accepts_typeargs(method, call->receiver, call->typeargs,
    call->written, call->all, true, call->from, opt))
  {
    needs_concrete = true;
    ok = (call->typeargs != NULL) && accepts_typeargs(method, call->receiver,
      call->typeargs, call->written, call->all, false, call->from, opt);
  }

  if(!ok)
  {
    deferred_reify_free(method);
    return NULL;
  }

  candidate_t* c = POOL_ALLOC(candidate_t);
  c->method = method;
  c->signature = deferred_reify_method_def_apart(method, method->ast,
    call->whole, opt);
  c->repeated = false;
  c->needs_concrete = needs_concrete;
  c->next = NULL;
  return c;
}

static bool any_method_is_usable(candidate_t* list)
{
  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    if(!c->needs_concrete)
      return true;
  }

  return false;
}

static bool any_method_is_subtype(pass_opt_t* opt, candidate_t* list,
  ast_t* signature)
{
  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    if(is_subtype_fun_ignore_concrete(c->signature, signature, NULL, opt))
      return true;
  }

  return false;
}

// Whether one of the candidates before `c`, which is in `members[i]`, has an
// equal signature. `c` then adds nothing. Most members of a big union have the
// same signature, and this compares each one with only the different ones.
static bool is_repeated(method_call_t* call, candidate_t** members, size_t i,
  candidate_t* c, pass_opt_t* opt)
{
  // Methods with equal signatures can have different default type arguments.
  if((call->typeargs != NULL) &&
    (ast_childcount(ast_childidx(c->method->ast, 2)) > call->written))
    return false;

  for(size_t j = 0; j <= i; j++)
  {
    for(candidate_t* d = members[j]; (d != NULL) && (d != c); d = d->next)
    {
      if(!d->repeated && (c->needs_concrete || !d->needs_concrete) &&
        (ast_id(d->method->ast) == ast_id(c->method->ast)) &&
        is_subtype_fun_ignore_concrete(c->signature, d->signature, NULL, opt) &&
        is_subtype_fun_ignore_concrete(d->signature, c->signature, NULL, opt))
        return true;
    }
  }

  return false;
}

// A member's method can be used for a call on the union when every member has
// one that is a subtype of it. callable_methods in reach.c applies the same
// rule to choose what the generated code can call. If this accepts a method
// that callable_methods leaves out, a valid call can fail there.
static candidate_t* union_candidates(pass_opt_t* opt, method_call_t* call,
  ast_t* type)
{
  size_t count = ast_childcount(type);
  size_t size = count * sizeof(candidate_t*);
  candidate_t** members = (candidate_t**)ponyint_pool_alloc_size(size);
  ast_t* child = ast_child(type);

  // Whichever specialization runs, it's a subtype of its default method.
  bool outer = lookup_member_defaults;
  lookup_member_defaults = true;

  for(size_t i = 0; i < count; i++)
  {
    members[i] = call_candidates(opt, call, child, child);
    child = ast_sibling(child);
  }

  lookup_member_defaults = outer;
  candidate_t* list = NULL;
  candidate_t** end = &list;

  // An object of any member can be the receiver, so each member needs a method
  // that takes the type arguments.
  bool usable = true;

  for(size_t i = 0; usable && (i < count); i++)
    usable = any_method_is_usable(members[i]);

  for(size_t i = 0; i < count; i++)
  {
    for(candidate_t* c = members[i]; c != NULL; c = c->next)
    {
      c->repeated = is_repeated(call, members, i, c, opt);
      bool ok = !c->repeated;

      for(size_t j = 0; ok && (j < count); j++)
        ok = (i == j) || any_method_is_subtype(opt, members[j], c->signature);

      if(ok)
      {
        *end = POOL_ALLOC(candidate_t);
        (*end)->method = deferred_reify_dup(c->method);
        (*end)->signature = ast_dup(c->signature);
        (*end)->repeated = false;
        (*end)->needs_concrete = !usable || c->needs_concrete;
        (*end)->next = NULL;
        end = &(*end)->next;
      }
    }
  }

  for(size_t i = 0; i < count; i++)
    candidates_free(members[i]);

  ponyint_pool_free_size(size, members);
  return list;
}

// The methods of `type`'s members that a call can use, and those that it can't
// use only because they need a concrete type argument. `orig` is as for
// lookup_base. Doesn't check the receiver's capability.
static candidate_t* call_candidates(pass_opt_t* opt, method_call_t* call,
  ast_t* orig, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return nominal_candidate(opt, call, orig, type);

    case TK_UNIONTYPE:
      return union_candidates(opt, call, type);

    case TK_ISECTTYPE:
    {
      candidate_t* list = NULL;
      candidate_t** end = &list;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        *end = call_candidates(opt, call, child, child);

        while(*end != NULL)
          end = &(*end)->next;
      }

      return list;
    }

    case TK_ARROW:
      return call_candidates(opt, call, orig, ast_childidx(type, 1));

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(on_constraint_loop(def))
        return NULL;

      ast_t* outer = call->receiver;

      if(outer == NULL)
        call->receiver = orig;

      // The members that the call looks at are those of the constraint.
      if(call->whole == type)
        call->whole = ast_childidx(def, 1);

      candidate_t* list = call_candidates(opt, call, orig,
        ast_childidx(def, 1));
      call->receiver = outer;

      // `this` stands for the type parameter, not for a member of its
      // constraint.
      for(candidate_t* c = list; c != NULL; c = c->next)
      {
        if(c->method->thistype != NULL)
        {
          set_thistype(c->method, orig, call->from, opt);
          ast_free_unattached(c->signature);
          c->signature = deferred_reify_method_def_apart(c->method,
            c->method->ast, call->whole, opt);
        }
      }

      return list;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      candidate_t* list = call_candidates(opt, call, orig, unfolded);
      ast_free_unattached(unfolded);
      return list;
    }

    default:
      return NULL;
  }
}

// Whether `method` accepts the call's type arguments, with its own defaults for
// those that the program doesn't write, and lookup_check_concrete holds for the
// result on `type`. True when the call has no type arguments.
static bool call_can_take_typeargs(pass_opt_t* opt, method_call_t* call,
  ast_t* type, deferred_reification_t* method)
{
  if(call->typeargs == NULL)
    return true;

  ast_t* typeargs = typeargs_for_method(method, NULL, call->typeargs,
    call->written, false, true, call->from, opt);
  bool ok = (typeargs != NULL) &&
    lookup_check_concrete(opt, call->from, type, call->name, typeargs, false);
  ast_free_unattached(typeargs);
  return ok;
}

// Whether `type` is an intersection or has one that a lookup on it reaches.
// Unlike has_isect, this includes the right side of an arrow and constraints.
static bool looks_at_isect(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(looks_at_isect(child))
          return true;
      }

      return false;

    case TK_ARROW:
      return looks_at_isect(ast_childidx(type, 1));

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return !on_constraint_loop(def) && looks_at_isect(ast_childidx(def, 1));
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool result = looks_at_isect(unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

deferred_reification_t* lookup_call(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors, bool allow_private)
{
  // Without an intersection, a call uses the method that lookup_base gives.
  if(!looks_at_isect(type))
    return lookup_base(opt, from, type, type, type, name, errors, allow_private,
      NULL);

  // Type arguments that the program doesn't write are all inferred or all
  // defaults, so the list is complete. Count them all as written.
  size_t written = written_typeargs(typeargs);

  if((written == 0) && (typeargs != NULL))
    written = ast_childcount(typeargs);

  size_t error_count = errors_get_count(opt->check.errors);
  deferred_reification_t* method = lookup_base(opt, from, type, type, type,
    name, false, allow_private, NULL);
  bool bare = (method != NULL) ? (ast_id(ast_child(method->ast)) == TK_AT) :
    lookup_is_bare(type, name);
  method_call_t call = {from, name, allow_private, true, typeargs, written,
    false, bare, NULL, type};

  if(method != NULL)
  {
    token_id id = ast_id(method->ast);

    if((id == TK_FVAR) || (id == TK_FLET) || (id == TK_EMBED) ||
      (receiver_may_run(type, method, from, opt) &&
        call_can_take_typeargs(opt, &call, type, method)))
      return method;
  } else if(errors_get_count(opt->check.errors) != error_count) {
    // A default argument doesn't type-check.
    return NULL;
  }

  candidate_t* list = call_candidates(opt, &call, type, type);

  if(errors_get_count(opt->check.errors) != error_count)
  {
    // The same, for a method that lookup_base doesn't look at because the
    // object uses a specialization of it.
    candidates_free(list);
    deferred_reify_free(method);
    return NULL;
  }

  deferred_reification_t* best = NULL;
  ast_t* signature = NULL;

  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    if(!c->needs_concrete && receiver_may_run(type, c->method, from, opt) &&
      call_can_take_typeargs(opt, &call, type, c->method))
    {
      keep_best_method(opt, call.whole, &best, &signature, c->method);
      c->method = NULL;
    }
  }

  ast_free_unattached(signature);
  candidates_free(list);

  if(best != NULL)
  {
    deferred_reify_free(method);
    return best;
  }

  if((method == NULL) && errors)
    return lookup_base(opt, from, type, type, type, name, true, allow_private,
      NULL);

  return method;
}

// Whether `type`'s method `name` can take `typeargs`, for a nominal `type`.
static bool nominal_takes_concrete(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors)
{
  deferred_reification_t* method = lookup_nominal(opt, from, type, type, name,
    false, true, false);

  if(method == NULL)
    return true;

  bool ok = true;

  if((ast_id(method->ast) == TK_FUN) || (ast_id(method->ast) == TK_BE))
  {
    ast_t* r_method = deferred_reify_method_def(method, method->ast, opt);
    ast_t* typeparam = ast_child(ast_childidx(r_method, 2));
    ast_t* typearg = ast_child(typeargs);

    while(ok && (typeparam != NULL) && (typearg != NULL))
    {
      ok = typearg_concrete_if_required(typeparam, typearg, opt);

      if(!ok && errors)
        report_typearg_not_concrete(from, typeparam, typearg, opt);

      typeparam = ast_sibling(typeparam);
      typearg = ast_sibling(typearg);
    }

    ast_free_unattached(r_method);
  }

  deferred_reify_free(method);
  return ok;
}

// Whether `typeargs` meet the constraints of `method`. True if `method` has
// another number of type parameters.
static bool typeargs_fit(pass_opt_t* opt, deferred_reification_t* method,
  ast_t* typeargs)
{
  if((ast_id(method->ast) != TK_FUN) && (ast_id(method->ast) != TK_BE))
    return true;

  ast_t* r_method = deferred_reify_method_def(method, method->ast, opt);
  ast_t* typeparams = ast_childidx(r_method, 2);
  bool ok = (ast_id(typeparams) == TK_NONE) ||
    (ast_childcount(typeparams) != ast_childcount(typeargs)) ||
    check_constraints(NULL, typeparams, typeargs, false, opt);
  ast_free_unattached(r_method);
  return ok;
}

static bool all_concrete(ast_t* typeargs)
{
  for(ast_t* typearg = ast_child(typeargs); typearg != NULL;
    typearg = ast_sibling(typearg))
  {
    if(!is_concrete(typearg))
      return false;
  }

  return true;
}

bool lookup_check_concrete(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors)
{
  // No method can reject these. Looking at each one is slow for a big union.
  if(all_concrete(typeargs))
    return true;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return nominal_takes_concrete(opt, from, type, name, typeargs, errors);

    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!lookup_check_concrete(opt, from, m, name, typeargs, errors))
          return false;
      }

      return true;

    case TK_ISECTTYPE:
    {
      method_call_t call = {from, name, true, false, typeargs,
        ast_childcount(typeargs), true, lookup_is_bare(type, name), NULL,
        type};
      candidate_t* list = call_candidates(opt, &call, type, type);
      bool usable = any_method_is_usable(list);
      candidates_free(list);

      if(usable)
        return true;

      // call_candidates leaves out unions whose methods don't agree, and the
      // bare methods of an intersection that has ordinary ones too. Those can
      // still take `typeargs`. `first` is the first member that needs a
      // concrete type argument and gets another.
      ast_t* first = NULL;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        deferred_reification_t* method = lookup_base(opt, from, m, NULL, m,
          name, false, true, NULL);

        if(method == NULL)
          continue;

        bool fits = typeargs_fit(opt, method, typeargs);
        deferred_reify_free(method);

        if(!lookup_check_concrete(opt, from, m, name, typeargs, false))
        {
          if(first == NULL)
            first = m;
        } else if(fits) {
          return true;
        }
      }

      // Without errors, a second check of `first` could only repeat the first.
      return (first == NULL) || (errors &&
        lookup_check_concrete(opt, from, first, name, typeargs, true));
    }

    case TK_ARROW:
      return lookup_check_concrete(opt, from, ast_childidx(type, 1), name,
        typeargs, errors);

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      return on_constraint_loop(def) || lookup_check_concrete(opt, from,
        ast_childidx(def, 1), name, typeargs, errors);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool ok = lookup_check_concrete(opt, from, unfolded, name, typeargs,
        errors);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  return true;
}

bool lookup_typeargs_fit(pass_opt_t* opt, ast_t* from, ast_t* receiver,
  deferred_reification_t* method, ast_t* typeargs)
{
  return (typeargs == NULL) || accepts_typeargs(method, receiver, typeargs,
    ast_childcount(typeargs), true, false, from, opt);
}

typedef struct method_kinds_t
{
  // Whether an object of the type can have an ordinary method or a bare one.
  bool ordinary;
  bool bare;
} method_kinds_t;

// Sets *kinds for the method named `name` of `type`. Returns false if `type`
// doesn't have the method.
static bool find_kinds(ast_t* type, const char* name, method_kinds_t* kinds)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      ast_t* member = (def != NULL) ? lookup_member_def(def, name) : NULL;

      if((member == NULL) || (ast_id(member) == TK_FVAR) ||
        (ast_id(member) == TK_FLET) || (ast_id(member) == TK_EMBED))
        return false;

      kinds->bare = (ast_id(member) == TK_FUN) &&
        (ast_id(ast_child(member)) == TK_AT);
      kinds->ordinary = !kinds->bare;
      return true;
    }

    case TK_UNIONTYPE:
    {
      // An object of any member is one of the union.
      ast_t* m = ast_child(type);

      if(!find_kinds(m, name, kinds))
        return false;

      while((m = ast_sibling(m)) != NULL)
      {
        method_kinds_t other;

        if(!find_kinds(m, name, &other))
          return false;

        kinds->ordinary = kinds->ordinary || other.ordinary;
        kinds->bare = kinds->bare || other.bare;
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      // An object of the intersection is one of every member.
      bool found = false;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        method_kinds_t other;

        if(!find_kinds(m, name, &other))
          continue;

        if(!found)
        {
          *kinds = other;
          found = true;
          continue;
        }

        kinds->ordinary = kinds->ordinary && other.ordinary;
        kinds->bare = kinds->bare && other.bare;
      }

      return found;
    }

    case TK_ARROW:
      return find_kinds(ast_childidx(type, 1), name, kinds);

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return !on_constraint_loop(def) &&
        find_kinds(ast_childidx(def, 1), name, kinds);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = find_kinds(unfolded, name, kinds);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return false;
  }
}

bool lookup_has_method(ast_t* type, const char* name)
{
  method_kinds_t kinds;
  return find_kinds(type, name, &kinds);
}

bool lookup_is_bare(ast_t* type, const char* name)
{
  method_kinds_t kinds;
  return find_kinds(type, name, &kinds) && kinds.bare && !kinds.ordinary;
}

bool lookup_mixes_kinds(ast_t* type, const char* name)
{
  method_kinds_t kinds;
  return find_kinds(type, name, &kinds) && !kinds.ordinary && !kinds.bare;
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
  return lookup_base(opt, from, type, type, type, name, true, false, NULL);
}

deferred_reification_t* lookup_try(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, bool allow_private)
{
  return lookup_base(opt, from, type, type, type, name, false, allow_private,
    NULL);
}

deferred_reification_t* lookup_try_default(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool allow_private)
{
  bool outer = lookup_member_defaults;
  lookup_member_defaults = true;
  deferred_reification_t* r = lookup_try(opt, from, type, name, allow_private);
  lookup_member_defaults = outer;
  return r;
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
