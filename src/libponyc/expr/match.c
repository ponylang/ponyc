#include "match.h"
#include "call.h"
#include "matchfallthrough.h"
#include "literal.h"
#include "../type/subtype.h"
#include "../type/assemble.h"
#include "../type/matchtype.h"
#include "../type/overlap.h"
#include "../type/alias.h"
#include "../type/guard.h"
#include "../type/lookup.h"
#include "../type/cap.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../ast/astbuild.h"
#include "../ast/stringtab.h"
#include "../ast/id.h"
#include "../codegen/genname.h"
#include "../expr/control.h"
#include "../expr/operator.h"
#include "../expr/postfix.h"
#include "../expr/reference.h"
#include "../pass/expr.h"
#include "../pass/traits.h"
#include "../pass/pass.h"
#include "../pass/sugar.h"
#include "ponyassert.h"
#include "../../libponyrt/mem/pool.h"
#include <stdlib.h>
#include <string.h>


ast_t* pattern_unwrap_seq(ast_t* pattern)
{
  while((ast_id(pattern) == TK_SEQ) && (ast_childcount(pattern) == 1))
    pattern = ast_child(pattern);

  return pattern;
}

// The expression whose value the match compares with the subject. A sequence
// of any length evaluates to its last element.
ast_t* pattern_value(ast_t* pattern)
{
  while(ast_id(pattern) == TK_SEQ)
    pattern = ast_childlast(pattern);

  return pattern;
}

bool visit_value_patterns(ast_t* pattern, value_pattern_fn_t visit, void* arg)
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
      for(ast_t* child = ast_child(pattern); child != NULL;
        child = ast_sibling(child))
      {
        if(!visit_value_patterns(child, visit, arg))
          return false;
      }

      return true;
    }

    default:
      return visit(pattern, arg);
  }
}

// Whether `method`, a definition of eq, compares its argument with `this`, as
// the eq that the compiler adds to a primitive does.
static bool eq_compares_identity(ast_t* method, pass_opt_t* opt)
{
  if(ast_id(method) != TK_FUN)
    return false;

  // A provided eq has its body where it is written until the expr pass ends.
  ast_t* source = method;

  if(ast_id(ast_childidx(method, 7)) == TK_NONE)
    source = provided_source(method, opt);

  if(source == NULL)
    return false;

  ast_t* params = ast_childidx(source, 3);
  ast_t* body = ast_childidx(source, 7);

  if((ast_childcount(params) != 1) || (ast_childcount(body) != 1))
    return false;

  // Expect to see a body containing the following AST:
  //   (is (this) (paramref (id that)))
  // where `that` is the name of the parameter.
  ast_t* is = ast_child(body);

  return (ast_id(is) == TK_IS) && (ast_id(ast_child(is)) == TK_THIS) &&
    (ast_id(ast_childidx(is, 1)) == TK_PARAMREF) &&
    (ast_name(ast_child(ast_childidx(is, 1))) ==
      ast_name(ast_child(ast_child(params))));
}

// Whether `method`, a definition of eq in the group of `eq`, takes the
// primitive `type` with any capability. If `type` has type parameters, eq must
// take it for every type argument.
static bool eq_takes(deferred_reification_t* eq, ast_t* method, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* param = ast_child(ast_childidx(method, 3));
  ast_t* param_type = deferred_reify(eq, ast_childidx(param, 1), opt);

  // The match checks the capability separately, and an iso^ fits each one.
  // This doesn't use is_subtype_ignore_cap, which accepts a type parameter if
  // its constraint takes the primitive. A type argument doesn't have to.
  ast_t* value = replace_cap_and_ephemeral(type, TK_ISO, TK_EPHEMERAL);
  bool r = is_subtype(value, param_type, NULL, opt);
  ast_free_unattached(value);
  ast_free_unattached(param_type);
  return r;
}

// Whether `type` is a primitive whose eq compares identity, or a union of
// equivalent ones. Then a value pattern of the type takes no value of another
// type. If `takes_all` is set, it must also take each value of the type.
static bool is_identity_primitive(pass_opt_t* opt, ast_t* type, bool takes_all)
{
  // A value pattern matches on structural equality. A primitive that isn't a
  // machine word has one value. So if its eq compares identity, as the one that
  // the compiler adds does, eq is true for that value and no other.
  //
  // The match calls eq only for a value that eq takes, so the pattern takes
  // each value of the type only if eq takes the primitive. The match can also
  // call a specialization of eq in place of the definition without a guard. So
  // this checks each definition that the type arguments can select.
  //
  // In a generic method, a pattern can have the type of a type parameter. Then
  // the match calls eq only for a value that the eq of the constraint takes. So
  // for reified types, use takes_identity_primitive instead of takes_all.
  if(is_typecheck_error(type))
    return false;

  if(ast_id(type) == TK_UNIONTYPE)
  {
    ast_t* first = ast_child(type);

    for(ast_t* child = first; child != NULL; child = ast_sibling(child))
    {
      if((ast_id(child) != TK_NOMINAL) || !is_eqtype(child, first, NULL, opt) ||
        !is_identity_primitive(opt, child, takes_all))
        return false;
    }

    return true;
  }

  if(ast_id(type) != TK_NOMINAL)
    return false;

  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || (ast_id(def) != TK_PRIMITIVE) || is_machine_word(type))
    return false;

  // Not every primitive has an eq function.
  deferred_reification_t* eq = lookup_try(opt, NULL, type,
    stringtab(opt->strtab, "eq"), false);

  if(eq == NULL)
    return false;

  astlist_t* methods = lookup_reachable_methods(opt, eq, NULL);
  bool r = true;

  for(astlist_t* m = methods; r && (m != NULL); m = astlist_next(m))
    r = (eq_compares_identity(astlist_data(m), opt) &&
      (!takes_all || eq_takes(eq, astlist_data(m), type, opt))) ||
      guard_never_holds(astlist_data(m), opt);

  astlist_free(methods);
  deferred_reify_free(eq);
  return r;
}

// Whether a value pattern takes each value of its type and no other. The types
// are reified: `expr_type` is the type of the pattern, and `pattern_type` the
// type of the values for which the match calls its eq.
static bool takes_identity_primitive(ast_t* expr_type, ast_t* pattern_type,
  pass_opt_t* opt)
{
  return is_identity_primitive(opt, expr_type, false) &&
    is_subtype_ignore_cap(expr_type, pattern_type, NULL, opt);
}

// Whether each part of a case expression matches on its type, or is a primitive
// that takes each value of its type.
//
// With `expr_type` and `pattern_type`, the reified types of the case expression
// and of its case, this uses takes_identity_primitive for a primitive, and
// `takes_all` has no effect. If both are NULL, it uses
// is_identity_primitive(opt, type, takes_all) with the types as written, so the
// answer is for every type argument.
static bool only_identity_parts(pass_opt_t* opt, ast_t* case_expr,
  ast_t* expr_type, ast_t* pattern_type, bool takes_all)
{
  pony_assert((expr_type == NULL) == (pattern_type == NULL));
  case_expr = pattern_value(case_expr);

  switch(ast_id(case_expr))
  {
    // These pattern forms match on type alone.
    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      return true;

    // This pattern form matches any type (ignoring the value entirely).
    case TK_DONTCAREREF:
      return true;

    // Bool literals match on type alone when their type is narrowed to a
    // singleton (TK_BOOL_TRUE / TK_BOOL_FALSE) by substitute_bool_singleton_type.
    case TK_TRUE:
    case TK_FALSE:
      return true;

    // Tuple patterns may contain a mixture of matching on types and values,
    // so we only return true if *all* elements return true.
    case TK_TUPLE:
    {
      pony_assert((expr_type == NULL) ||
        ((ast_id(expr_type) == TK_TUPLETYPE) &&
        (ast_id(pattern_type) == TK_TUPLETYPE)));
      ast_t* t = (expr_type != NULL) ? ast_child(expr_type) : NULL;
      ast_t* p = (expr_type != NULL) ? ast_child(pattern_type) : NULL;

      for(ast_t* e = ast_child(case_expr); e != NULL; e = ast_sibling(e))
      {
        if(!only_identity_parts(opt, e, t, p, takes_all))
          return false;

        if(expr_type != NULL)
        {
          t = ast_sibling(t);
          p = ast_sibling(p);
        }
      }

      return true;
    }

    default: {}
  }

  // Of the other forms, only a primitive can match on type alone.
  if(expr_type != NULL)
    return takes_identity_primitive(expr_type, pattern_type, opt);

  return is_identity_primitive(opt, ast_type(case_expr), takes_all);
}

bool case_expr_matches_type_alone(pass_opt_t* opt, ast_t* case_expr)
{
  return only_identity_parts(opt, case_expr, NULL, NULL, true);
}

bool case_expr_takes_only_type(pass_opt_t* opt, ast_t* case_expr)
{
  return only_identity_parts(opt, case_expr, NULL, NULL, false);
}

static ast_t* make_bool_singleton_type(ast_t* bool_type, token_id id)
{
  if(!is_bool(bool_type))
    return ast_from(bool_type, id);

  ast_t* node = ast_dup(bool_type);
  ast_setid(node, id);
  return node;
}

// Recursively walk a type AST and replace every Bool nominal with a
// (TK_BOOL_TRUE | TK_BOOL_FALSE) union. Returns a new AST (caller owns it).
static ast_t* expand_bool_in_type(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(is_bool(type))
      {
        ast_t* union_type = ast_from(type, TK_UNIONTYPE);
        ast_add(union_type, make_bool_singleton_type(type, TK_BOOL_FALSE));
        ast_add(union_type, make_bool_singleton_type(type, TK_BOOL_TRUE));
        return union_type;
      }
      return ast_dup(type);
    }

    case TK_TUPLETYPE:
    {
      ast_t* result = ast_from(type, TK_TUPLETYPE);
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* expanded = expand_bool_in_type(child);
        ast_append(result, expanded);
      }
      return result;
    }

    case TK_UNIONTYPE:
    {
      ast_t* result = ast_from(type, TK_UNIONTYPE);
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* expanded = expand_bool_in_type(child);
        // Flatten inner unions to avoid nesting.
        // ast_append auto-dups parented children, so just iterate and
        // append each inner child, then free the expanded wrapper.
        if(ast_id(expanded) == TK_UNIONTYPE)
        {
          for(ast_t* inner = ast_child(expanded); inner != NULL;
            inner = ast_sibling(inner))
          {
            ast_append(result, inner);
          }
          ast_free_unattached(expanded);
        }
        else
        {
          ast_append(result, expanded);
        }
      }
      return result;
    }

    case TK_ISECTTYPE:
    {
      ast_t* result = ast_from(type, TK_ISECTTYPE);
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* expanded = expand_bool_in_type(child);
        ast_append(result, expanded);
      }
      return result;
    }

    case TK_TYPEALIASREF:
    {
      unfold_scope_begin();
      ast_t* unfolded = typealias_unfold(type);
      ast_t* result = (unfolded != NULL) ?
        expand_bool_in_type(unfolded) : ast_dup(type);
      ast_free_unattached(unfolded);
      unfold_scope_end();
      return result;
    }

    default:
      return ast_dup(type);
  }
}

// Puts back the Bool nominals that expand_bool_in_type replaced in `type`.
static void restore_bool_in_type(ast_t* type)
{
  if((ast_id(type) == TK_BOOL_TRUE) || (ast_id(type) == TK_BOOL_FALSE))
    ast_setid(type, TK_NOMINAL);

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    restore_bool_in_type(child);
}

// Walk a case expression and its corresponding type in parallel. Wherever
// the expression is a Bool literal (TK_TRUE/TK_FALSE), replace the type with
// the corresponding singleton (TK_BOOL_TRUE/TK_BOOL_FALSE). Returns a new
// AST (caller owns it).
static ast_t* substitute_bool_singleton_type(ast_t* case_expr,
  ast_t* case_type)
{
  case_expr = pattern_value(case_expr);

  switch(ast_id(case_expr))
  {
    case TK_TRUE:
      return make_bool_singleton_type(case_type, TK_BOOL_TRUE);

    case TK_FALSE:
      return make_bool_singleton_type(case_type, TK_BOOL_FALSE);

    case TK_TUPLE:
    {
      if(ast_id(case_type) != TK_TUPLETYPE)
        return ast_dup(case_type);

      ast_t* result = ast_from(case_type, TK_TUPLETYPE);
      ast_t* expr_child = ast_child(case_expr);
      ast_t* type_child = ast_child(case_type);

      while((expr_child != NULL) && (type_child != NULL))
      {
        ast_t* sub = substitute_bool_singleton_type(expr_child, type_child);
        ast_append(result, sub);
        expr_child = ast_sibling(expr_child);
        type_child = ast_sibling(type_child);
      }

      return result;
    }

    default:
      return ast_dup(case_type);
  }
}

// The upper bound of the type parameter that `type` is, or that the viewpoint
// `type` has at its right end. NULL if there's no type parameter or it has no
// bound.
static ast_t* bound_of_param(ast_t* type, pass_opt_t* opt)
{
  type = viewpoint_right_end(type);

  if(ast_id(type) != TK_TYPEPARAMREF)
    return NULL;

  return typeparam_upper(type, opt);
}

// bound_of_param, with both values in place of each Bool.
static ast_t* bound_with_bool_values(ast_t* type, pass_opt_t* opt)
{
  ast_t* upper = bound_of_param(type, opt);

  if(upper == NULL)
    return NULL;

  ast_t* result = expand_bool_in_type(upper);
  ast_free_unattached(upper);
  return result;
}

// The type of the values of `type` that `alt` allows, as an intersection.
// `type` is a type parameter or a viewpoint of one, and `alt` is an alternative
// of its bound. With keep_type, `type` is in the intersection too, for the
// cases that name it.
static ast_t* narrow_to_alternative(ast_t* type, ast_t* alt, bool keep_type,
  pass_opt_t* opt)
{
  ast_t* result = ast_from(type, TK_ISECTTYPE);

  if(keep_type)
    ast_append(result, ast_dup(type));

  ast_t* member = (ast_id(alt) == TK_ISECTTYPE) ? ast_child(alt) : alt;

  while(member != NULL)
  {
    // A comparison with an interface needs Bool, not only one of its values.
    bool is_value = (ast_id(member) == TK_BOOL_TRUE) ||
      (ast_id(member) == TK_BOOL_FALSE);

    if(is_value)
      ast_append(result, ast_dup(member));

    ast_t* whole = ast_dup(member);
    restore_bool_in_type(whole);
    ast_append(result, viewpoint_view_as(type, whole, opt));
    ast_free_unattached(whole);

    member = (member == alt) ? NULL : ast_sibling(member);
  }

  return result;
}

// The intersection `isect` without each member that another member is a subtype
// of. In (None val & Any #send), the Any #send allows an iso, but None val
// already rules it out. Returns the member itself if only one is left.
static ast_t* without_implied_members(ast_t* isect, pass_opt_t* opt)
{
  ast_t* result = ast_from(isect, TK_ISECTTYPE);

  for(ast_t* member = ast_child(isect); member != NULL;
    member = ast_sibling(member))
  {
    bool implied = false;

    for(ast_t* kept = ast_child(result); !implied && (kept != NULL);
      kept = ast_sibling(kept))
      implied = is_subtype_constraint(kept, member, NULL, opt);

    for(ast_t* later = ast_sibling(member); !implied && (later != NULL);
      later = ast_sibling(later))
      implied = is_subtype_constraint(later, member, NULL, opt);

    if(!implied)
      ast_append(result, ast_dup(member));
  }

  if(ast_childcount(result) > 1)
    return result;

  ast_t* only = ast_dup(ast_child(result));
  ast_free_unattached(result);
  return only;
}

// `alt`, an alternative of the bound of the type parameter that `type` is or
// has at its right end, seen through the viewpoint of `type`.
static ast_t* view_bound_member(ast_t* type, ast_t* alt, pass_opt_t* opt)
{
  if(ast_id(alt) != TK_ISECTTYPE)
    return viewpoint_view_as(type, alt, opt);

  ast_t* member = without_implied_members(alt, opt);
  ast_t* result = (ast_id(member) == TK_ISECTTYPE) ?
    narrow_to_alternative(type, member, false, opt) :
    viewpoint_view_as(type, member, opt);
  ast_free_unattached(member);
  return result;
}

static ast_t* single_alternative(ast_t* type)
{
  ast_t* result = ast_from(type, TK_UNIONTYPE);
  ast_append(result, ast_dup(type));
  return result;
}

static __pony_thread_local size_t combined_count;

size_t match_combined_count(void)
{
  return combined_count;
}

// What expand_alternatives does with a type parameter, or with a viewpoint of
// one. One without an upper bound always stays whole.
typedef enum
{
  // Leaves it whole.
  PARAMS_WHOLE,
  // Replaces it by the alternatives of its upper bound. For a viewpoint, each
  // alternative is seen through that viewpoint. A tuple stays whole.
  // `max_alternatives` limits only the combinations that an intersection gives,
  // and BOUND_MAX_MEMBERS limits the members of a union. A combination with two
  // different concrete types is left out, because no value has it.
  PARAMS_BOUND,
  // Replaces it as PARAMS_BOUND does, but the two values of Bool are separate
  // alternatives, and each alternative is an intersection.
  PARAMS_SPLIT,
  // The same as PARAMS_SPLIT, and each alternative has the type itself in it
  // too.
  PARAMS_NARROW
} params_t;

// The limit on the combinations that one intersection in a bound gives.
#define BOUND_MAX_COMBINATIONS 64

// The limit on the members that a bound gives. Bounds that name each other can
// double the number at each step.
#define BOUND_MAX_MEMBERS 1024

// Whether `a` and `b` are different concrete types, or intersections with a
// different concrete type in each. No value has both types then.
static bool have_distinct_concrete(ast_t* a, ast_t* b)
{
  if(ast_id(a) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
    {
      if(have_distinct_concrete(child, b))
        return true;
    }

    return false;
  }

  if(ast_id(b) == TK_ISECTTYPE)
    return have_distinct_concrete(b, a);

  return is_distinct_concrete_nominal(a, b);
}

// expand_type_alternatives, but `params` says what a type parameter gives. An
// intersection in the bound of a type parameter gives combinations too. Sets
// `*left_out` if it leaves out a combination. `left_out` can be NULL.
static ast_t* expand_alternatives(ast_t* type, size_t max_alternatives,
  params_t params, bool* left_out, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      ast_t* result = ast_from(type, TK_UNIONTYPE);

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* child_alts = expand_alternatives(child, max_alternatives,
          params, left_out, opt);

        if(child_alts == NULL)
        {
          ast_free_unattached(result);
          return NULL;
        }

        for(ast_t* alt = ast_child(child_alts);
          alt != NULL;
          alt = ast_sibling(alt))
        {
          ast_append(result, ast_dup(alt));
        }

        ast_free_unattached(child_alts);

        if(ast_childcount(result) >
          ((params == PARAMS_BOUND) ? BOUND_MAX_MEMBERS : max_alternatives))
        {
          ast_free_unattached(result);
          return NULL;
        }
      }

      return result;
    }

    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      // Only the bound of a type parameter can have a union in an intersection.
      if(params == ((ast_id(type) == TK_ISECTTYPE) ? PARAMS_WHOLE :
        PARAMS_BOUND))
        return single_alternative(type);

      // Start with a single empty tuple or intersection.
      ast_t* result = ast_from(type, TK_UNIONTYPE);
      ast_append(result, ast_from(type, ast_id(type)));
      bool skipped = false;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* child_alts = expand_alternatives(child, max_alternatives,
          params, left_out, opt);

        if(child_alts == NULL)
        {
          ast_free_unattached(result);
          return NULL;
        }

        // The first member has nothing to combine with yet. A later one can
        // still rule out most of its alternatives.
        size_t limit = (child == ast_child(type)) ?
          ast_childcount(child_alts) : max_alternatives;
        ast_t* new_result = ast_from(type, TK_UNIONTYPE);
        size_t count = 0;

        for(ast_t* partial = ast_child(result);
          (partial != NULL) && (count <= limit);
          partial = ast_sibling(partial))
        {
          for(ast_t* alt = ast_child(child_alts);
            alt != NULL;
            alt = ast_sibling(alt))
          {
            if((ast_id(type) == TK_ISECTTYPE) &&
              have_distinct_concrete(partial, alt))
            {
              skipped = true;
              continue;
            }

            if(++count > limit)
              break;

            ast_t* combined = ast_dup(partial);

            // Keep intersections flat.
            if((ast_id(type) == TK_ISECTTYPE) && (ast_id(alt) == TK_ISECTTYPE))
            {
              for(ast_t* member = ast_child(alt); member != NULL;
                member = ast_sibling(member))
                ast_append(combined, ast_dup(member));
            } else {
              ast_append(combined, ast_dup(alt));
            }

            ast_append(new_result, combined);
            combined_count++;
          }
        }

        ast_free_unattached(result);
        ast_free_unattached(child_alts);
        result = new_result;

        if(count > limit)
        {
          ast_free_unattached(result);
          return NULL;
        }

        // No value has a type like (C & D). Keep it whole: if there were no
        // alternatives, any cases would cover it.
        if(count == 0)
        {
          ast_free_unattached(result);
          return single_alternative(type);
        }
      }

      if(skipped && (left_out != NULL))
        *left_out = true;

      return result;
    }

    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      ast_t* bound = NULL;

      if(params == PARAMS_BOUND)
        bound = bound_of_param(type, opt);
      else if(params != PARAMS_WHOLE)
        bound = bound_with_bool_values(type, opt);

      if(bound == NULL)
        return single_alternative(type);

      ast_t* alts = expand_alternatives(bound, max_alternatives,
        params, left_out, opt);
      ast_free_unattached(bound);

      if(alts == NULL)
        return NULL;

      ast_t* result = ast_from(type, TK_UNIONTYPE);

      for(ast_t* alt = ast_child(alts); alt != NULL; alt = ast_sibling(alt))
        ast_append(result, (params == PARAMS_BOUND) ?
          view_bound_member(type, alt, opt) :
          narrow_to_alternative(type, alt, params == PARAMS_NARROW, opt));

      ast_free_unattached(alts);
      return result;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return single_alternative(type);

      ast_t* result = expand_alternatives(unfolded, max_alternatives,
        params, left_out, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return single_alternative(type);
  }
}

ast_t* expand_type_alternatives(ast_t* type, size_t max_alternatives,
  pass_opt_t* opt)
{
  return expand_alternatives(type, max_alternatives, PARAMS_WHOLE, NULL,
    opt);
}

bool split_type_members(ast_t* type, ast_t** members, pass_opt_t* opt)
{
  *members = NULL;
  bool left_out = false;
  ast_t* alts = expand_alternatives(type, BOUND_MAX_COMBINATIONS,
    PARAMS_BOUND, &left_out, opt);

  if(alts == NULL)
    return false;

  // With (C | D) & (C | E), only C is left. A check of C can pass where one of
  // the whole type fails.
  if((ast_childcount(alts) > 1) || left_out)
    *members = alts;
  else
    ast_free_unattached(alts);

  return true;
}

static bool cases_cover(ast_t* type, ast_t* cases_type, pass_opt_t* opt);

// How to split the type parameters in a value's type for these cases. Only a
// case that names a type parameter needs the type itself in the alternatives.
// It's left out otherwise, because each comparison with it looks at its whole
// bound again.
static params_t params_for_cases(ast_t* cases_type)
{
  return type_has_typeparamref(cases_type) ? PARAMS_NARROW : PARAMS_SPLIT;
}

// Whether the cases cover each member of `bound`, the bound of the type
// parameter that `type` is or has at its right end. No case covers the whole of
// `type`.
static bool cases_cover_bound(ast_t* type, ast_t* bound, ast_t* cases_type,
  pass_opt_t* opt)
{
  switch(ast_id(bound))
  {
    case TK_UNIONTYPE:
    {
      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
      {
        if(!cases_cover_bound(type, child, cases_type, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* view = viewpoint_view_as(type, bound, opt);
      bool r = cases_cover(view, cases_type, opt);
      ast_free_unattached(view);
      return r;
    }

    default: {}
  }

  ast_t* alts = expand_alternatives(bound, 256,
    params_for_cases(cases_type), NULL, opt);

  if(alts == NULL)
    return false;

  bool covered = true;

  for(ast_t* alt = ast_child(alts); covered && (alt != NULL);
    alt = ast_sibling(alt))
  {
    ast_t* narrowed = narrow_to_alternative(type, alt, false, opt);
    covered = is_subtype(narrowed, cases_type, NULL, opt);
    ast_free_unattached(narrowed);
  }

  ast_free_unattached(alts);
  return covered;
}

// Whether the cases cover each alternative of `type`, a tuple.
static bool cases_cover_alternatives(ast_t* type, ast_t* cases_type,
  params_t params, pass_opt_t* opt)
{
  ast_t* alternatives = expand_alternatives(type, 256, params, NULL,
    opt);

  if(alternatives == NULL)
    return false;

  bool covered = true;

  for(ast_t* alt = ast_child(alternatives); covered && (alt != NULL);
    alt = ast_sibling(alt))
  {
    covered = is_subtype(alt, cases_type, NULL, opt);

    // Split the type parameters only where the cases don't cover them whole.
    // Then the limit is for each alternative, so it doesn't stop a match that
    // doesn't need the split.
    if(!covered && (params == PARAMS_WHOLE) && type_has_typeparamref(alt))
      covered = cases_cover_alternatives(alt, cases_type,
        params_for_cases(cases_type), opt);
  }

  ast_free_unattached(alternatives);
  return covered;
}

// Whether the cases cover type. Subtyping doesn't distribute a tuple over the
// unions in its elements, but a match covers a tuple of unions when its cases
// cover each combination of the element types' members. A type parameter counts
// as the union in its constraint.
static bool cases_cover(ast_t* type, ast_t* cases_type, pass_opt_t* opt)
{
  if(is_subtype(type, cases_type, NULL, opt))
    return true;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      // Each member is covered on its own, so the limit on the number of
      // combinations is for each tuple.
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!cases_cover(child, cases_type, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = cases_cover(unfolded, cases_type, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_TUPLETYPE:
      return cases_cover_alternatives(type, cases_type, PARAMS_WHOLE, opt);

    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      ast_t* bound = bound_with_bool_values(type, opt);

      if(bound == NULL)
        return false;

      bool r = cases_cover_bound(type, bound, cases_type, opt);
      ast_free_unattached(bound);
      return r;
    }

    default:
      return false;
  }
}

// `expr_type`, the type of `case_expr`, with the value of each Bool literal in
// `case_expr` in place of Bool, and the union of both values in place of any
// other Bool, as is_match_exhaustive has them in the match type.
static ast_t* case_value_type(ast_t* case_expr, ast_t* expr_type)
{
  ast_t* substituted = substitute_bool_singleton_type(case_expr, expr_type);
  ast_t* result = expand_bool_in_type(substituted);
  ast_free_unattached(substituted);
  return result;
}

// The type whose values a case takes, so that no later case gets them, or NULL
// when the case can leave some of them to a later case. `expr_type` is the
// reified type of the case expression, and `pattern_type` that of the case.
static ast_t* case_covered_type(pass_opt_t* opt, ast_t* the_case,
  ast_t* expr_type, ast_t* pattern_type)
{
  pony_assert(ast_id(the_case) == TK_CASE);
  AST_GET_CHILDREN(the_case, case_expr, guard);

  // Only cases with no guard clause can count toward exhaustive match,
  // because the truth of a guard clause can't be statically evaluated.
  // So, for the purposes of exhaustive match, we ignore those cases.
  if(ast_id(guard) != TK_NONE)
    return NULL;

  // Only cases that match on type alone can count toward exhaustive match,
  // because matches on structural equality can't be statically evaluated.
  // So, for the purposes of exhaustive match, we ignore those cases.
  if(!only_identity_parts(opt, case_expr, expr_type, pattern_type, true))
    return NULL;

  return case_value_type(case_expr, expr_type);
}

// The work that one match can spend on finding what its cases leave, all of its
// cases together. A copy of a type costs its AST nodes. A subtype check of two
// types costs the product of the numbers of types in them, at every depth and
// with the type arguments, and more with an interface: see METHOD_WORK. A check whether they are the same tree costs the
// number of types in one. When the work is spent, the match type and the
// patterns count as whole for the rest of the match, unless the cases together
// take all of one. So code generation can report a case as an error although no
// value reaches it.
//
// For example, take a match on a tuple whose elements have two types each,
// without type arguments. Some cases each test two elements that no other case
// tests, one tests only the first element, and the last is unsafe and tests all
// elements. With six pairs, so 13 elements, this is enough. With seven pairs,
// so 15 elements, it isn't.
//
// The match-exhaustive-after-too-many-combinations and
// denied-capture-after-too-many-combinations cases in
// fpt-match-patterns-and-exhaustive must need more work than this, or they
// don't test what happens when the work is spent.
#define MAX_MATCH_WORK 2000000

// The work of comparing a type with one method of an interface. Such a check
// takes about as long as checking 40 pairs of types without methods.
#define METHOD_WORK 40

static void spend(size_t* work, size_t cost)
{
  *work -= (cost < *work) ? cost : *work;
}

// Appends a copy of `type` to `to`, and returns the copy.
static ast_t* add_copy(size_t* work, ast_t* to, ast_t* type)
{
  spend(work, ast_nodecount(type));
  return ast_append(to, ast_dup(type));
}

typedef struct member_t
{
  const char* name;
  ast_t* type;
} member_t;

static int compare_members(const void* a, const void* b)
{
  const member_t* ma = (const member_t*)a;
  const member_t* mb = (const member_t*)b;
  int r = strcmp(ma->name, mb->name);

  // Of two different types, only the two values of Bool have the same name.
  return (r != 0) ? r : ((int)ast_id(ma->type) - (int)ast_id(mb->type));
}

// Puts the members of each union and intersection in `type` in an order that
// doesn't depend on the order in which they are written. The work depends on
// the order, and the written order must not decide whether a program compiles.
static void order_members(ast_t* type, pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    order_members(child, opt);

  size_t count = ast_childcount(type);

  if(((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE)) ||
    (count < 2))
    return;

  size_t size = count * sizeof(member_t);
  member_t* members = (member_t*)ponyint_pool_alloc_size(size);

  for(size_t i = 0; i < count; i++)
  {
    members[i].type = ast_pop(type);
    ast_t* named = ast_dup(members[i].type);
    restore_bool_in_type(named);
    members[i].name = genname_written_type(named, opt->strtab);
    ast_free_unattached(named);
  }

  qsort(members, count, sizeof(member_t), compare_members);

  for(size_t i = count; i > 0; i--)
    ast_add(type, members[i - 1].type);

  ponyint_pool_free_size(size, members);
}

// A copy of `type` that split_type can take.
static ast_t* splittable_type(ast_t* type, pass_opt_t* opt)
{
  ast_t* result = expand_bool_in_type(type);
  order_members(result, opt);
  return result;
}

static void split_type(size_t* work, ast_t* type, ast_t* taken, ast_t* in,
  ast_t* out, pass_opt_t* opt);

// The number of methods that the interfaces in `type` have, not counting the
// ones in type arguments.
static size_t interface_methods(ast_t* type)
{
  size_t count = 0;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(ast_id(def) == TK_INTERFACE)
        count = ast_childcount(ast_childidx(def, 4));

      break;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        count += interface_methods(child);

      break;

    default: {}
  }

  return count;
}

// The work of comparing `a` with `b`. A type can be compared with an interface
// method by method.
static size_t comparison_work(ast_t* a, ast_t* b)
{
  size_t a_size = type_size(a);
  size_t b_size = type_size(b);
  return (a_size * b_size) + (METHOD_WORK *
    ((a_size * interface_methods(b)) + (b_size * interface_methods(a))));
}

// Moves the members of the union `from` to the union `to`, and frees `from`.
static void move_members(ast_t* to, ast_t* from)
{
  while(ast_child(from) != NULL)
    ast_append(to, ast_pop(from));

  ast_free_unattached(from);
}

// `type` is a union without a parent. If it has one member, returns that member
// and frees the union. Otherwise returns `type`.
static ast_t* without_union(ast_t* type)
{
  if(ast_childcount(type) != 1)
    return type;

  ast_t* member = ast_pop(type);
  ast_free_unattached(type);
  return member;
}

// Replaces the members of the union `*type` with what `taken` leaves of them.
// Appends types for the values that it takes to `in`, if that isn't NULL.
static void split_members(size_t* work, ast_t** type, ast_t* taken, ast_t* in,
  pass_opt_t* opt)
{
  ast_t* out = ast_from(*type, TK_UNIONTYPE);
  ast_t* member;

  while((member = ast_pop(*type)) != NULL)
  {
    split_type(work, member, taken, in, out, opt);
    ast_free_unattached(member);
  }

  ast_free_unattached(*type);
  *type = out;
}

// split_type for two tuples of the same size. A value is left when `taken`
// doesn't take at least one of its elements. There is one part for each
// element, with the values whose first element that isn't taken is this one:
// the earlier elements are taken, this one isn't, and the later ones can be
// anything.
static void split_tuple(size_t* work, ast_t* type, ast_t* taken, ast_t* in,
  ast_t* out, pass_opt_t* opt)
{
  ast_t* head = ast_from(type, TK_TUPLETYPE);
  ast_t* parts = ast_from(type, TK_UNIONTYPE);
  ast_t* taken_elem = ast_child(taken);

  for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
  {
    ast_t* elem_in = ast_from(type, TK_UNIONTYPE);
    ast_t* elem_out = ast_from(type, TK_UNIONTYPE);
    split_type(work, elem, taken_elem, elem_in, elem_out, opt);

    if(ast_child(elem_in) == NULL)
    {
      // No value of this element is known to be taken, so none of the tuple is.
      add_copy(work, out, type);
      ast_free_unattached(elem_in);
      ast_free_unattached(elem_out);
      ast_free_unattached(parts);
      ast_free_unattached(head);
      return;
    }

    if(ast_child(elem_out) != NULL)
    {
      ast_t* part = add_copy(work, parts, head);
      ast_append(part, without_union(elem_out));

      for(ast_t* e = ast_sibling(elem); e != NULL; e = ast_sibling(e))
        add_copy(work, part, e);

      ast_append(head, without_union(elem_in));
    } else {
      // All of the element is taken, so it doesn't need to be in pieces.
      add_copy(work, head, elem);
      ast_free_unattached(elem_in);
      ast_free_unattached(elem_out);
    }

    taken_elem = ast_sibling(taken_elem);
  }

  move_members(out, parts);

  if(in != NULL)
    ast_append(in, head);
  else
    ast_free_unattached(head);
}

// Splits `type` into the values that `taken` takes and the others, and appends
// types for them to the unions `in` and `out`. `in` can be NULL. A value that
// isn't known to be taken goes to `out`. In both types, expand_bool_in_type has
// replaced each Bool, and order_members has sorted the members. When no work is
// left, `in` and `out` are incomplete.
static void split_type(size_t* work, ast_t* type, ast_t* taken, ast_t* in,
  ast_t* out, pass_opt_t* opt)
{
  if(*work == 0)
    return;

  // The cost of type_same_tree.
  spend(work, type_size(type));

  // A capture often has the whole type of its element. For a union, this is
  // much faster than a check of each member.
  if(type_same_tree(type, taken))
  {
    if(in != NULL)
      add_copy(work, in, type);
  }
  else if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      split_type(work, child, taken, in, out, opt);
  }
  else if((ast_id(type) == TK_TUPLETYPE) && (ast_id(taken) == TK_UNIONTYPE))
  {
    ast_t* rest = ast_from(type, TK_UNIONTYPE);
    add_copy(work, rest, type);

    for(ast_t* child = ast_child(taken); child != NULL;
      child = ast_sibling(child))
      split_members(work, &rest, child, in, opt);

    move_members(out, rest);
  }
  else if((ast_id(type) == TK_TUPLETYPE) && (ast_id(taken) == TK_TUPLETYPE) &&
    (ast_childcount(type) == ast_childcount(taken)))
  {
    split_tuple(work, type, taken, in, out, opt);
  } else {
    spend(work, comparison_work(type, taken));

    if(!is_subtype_ignore_cap(type, taken, NULL, opt))
      add_copy(work, out, type);
    else if(in != NULL)
      add_copy(work, in, type);
  }
}

void match_left_init(match_left_t* left, ast_t* match_type)
{
  left->match_type = match_type;
  left->whole = NULL;
  left->taken = ast_from(match_type, TK_UNIONTYPE);
  left->parts = NULL;
  left->last = NULL;
  left->work = MAX_MATCH_WORK;
}

void match_left_free(match_left_t* left)
{
  ast_free_unattached(left->whole);
  ast_free_unattached(left->taken);
  ast_free_unattached(left->parts);
}

void match_left_take(match_left_t* left, ast_t* the_case, ast_t* expr_type,
  ast_t* pattern_type, pass_opt_t* opt)
{
  ast_t* type = case_covered_type(opt, the_case, expr_type, pattern_type);

  // The newest type comes first. When a late case takes more values than the
  // earlier ones, subtracting it first leaves less to split.
  if(type != NULL)
    ast_add(left->taken, type);
}

// A union that has a copy of `type`, or has no members when the cases take all
// of it. `type` is as split_type needs it.
static ast_t* whole_unless_taken(match_left_t* left, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* result = ast_from(type, TK_UNIONTYPE);

  if(!is_subtype_ignore_cap(type, left->taken, NULL, opt))
    ast_append(result, ast_dup(type));

  return result;
}

// Sets left->parts when no work is left.
static void set_whole_parts(match_left_t* left, pass_opt_t* opt)
{
  ast_free_unattached(left->parts);
  left->parts = whole_unless_taken(left, left->whole, opt);
}

// Brings left->parts up to date with the types that the cases take.
static void update_parts(match_left_t* left, pass_opt_t* opt)
{
  if(left->parts == NULL)
  {
    left->whole = splittable_type(left->match_type, opt);
    left->parts = ast_from(left->whole, TK_UNIONTYPE);
    ast_append(left->parts, ast_dup(left->whole));
  }

  if(left->last == ast_child(left->taken))
    return;

  if(left->work > 0)
  {
    for(ast_t* type = ast_child(left->taken); type != left->last;
      type = ast_sibling(type))
    {
      order_members(type, opt);
      split_members(&left->work, &left->parts, type, NULL, opt);
    }
  }

  left->last = ast_child(left->taken);

  if(left->work == 0)
    set_whole_parts(left, opt);
}

// Removes from the unions in `type`, at every depth, the members whose Bool
// isn't the literal that `value` has at the same place. Returns false when no
// value of `type` is left. `value` is from case_value_type.
static bool keep_literal_bool(ast_t* type, ast_t* value)
{
  if(ast_id(type) == TK_UNIONTYPE)
  {
    ast_t* next;

    for(ast_t* child = ast_child(type); child != NULL; child = next)
    {
      next = ast_sibling(child);

      if(!keep_literal_bool(child, value))
        ast_remove(child);
    }

    return ast_child(type) != NULL;
  }

  if((ast_id(type) == TK_TUPLETYPE) && (ast_id(value) == TK_TUPLETYPE) &&
    (ast_childcount(type) == ast_childcount(value)))
  {
    ast_t* v = ast_child(value);

    for(ast_t* t = ast_child(type); t != NULL; t = ast_sibling(t))
    {
      if(!keep_literal_bool(t, v))
        return false;

      v = ast_sibling(v);
    }

    return true;
  }

  return ((ast_id(type) != TK_BOOL_TRUE) || (ast_id(value) != TK_BOOL_FALSE))
    && ((ast_id(type) != TK_BOOL_FALSE) || (ast_id(value) != TK_BOOL_TRUE));
}

ast_t* match_left_type(match_left_t* left, pass_opt_t* opt)
{
  update_parts(left, opt);
  ast_t* type = ast_dup(left->parts);
  restore_bool_in_type(type);
  return type;
}

// The primitive `type` with the capability with which its eq takes it, or a
// union of these when several members of `param_type`, the type of eq's
// parameter, take it.
static ast_t* type_as_taken(ast_t* type, ast_t* param_type, pass_opt_t* opt)
{
  ast_t* param = expand_bool_in_type(param_type);
  ast_t* result = ast_from(type, TK_UNIONTYPE);
  bool several = ast_id(param) == TK_UNIONTYPE;

  for(ast_t* member = several ? ast_child(param) : param; member != NULL;
    member = ast_sibling(member))
  {
    if(!is_subtype_ignore_cap(type, member, NULL, opt))
      continue;

    // The members of an intersection all have the same capability.
    ast_t* part = member;

    while(ast_id(part) == TK_ISECTTYPE)
      part = ast_child(part);

    ast_append(result, replace_cap_and_ephemeral(type, type_cap(part),
      type_eph(part)));
  }

  // Without a member, no value would be left for the pattern.
  pony_assert(ast_child(result) != NULL);
  ast_free_unattached(param);
  return without_union(result);
}

// `pattern_type`, the type of a case, with the type of the primitive itself for
// each primitive in `case_expr` that matches on type alone. In `pattern_type`,
// such a primitive has the type that its eq takes, which can have other values.
// `expr_type` is the type of `case_expr`.
static ast_t* pattern_own_type(ast_t* case_expr, ast_t* expr_type,
  ast_t* pattern_type, pass_opt_t* opt)
{
  case_expr = pattern_value(case_expr);

  if((ast_id(case_expr) != TK_TUPLE) || (ast_id(expr_type) != TK_TUPLETYPE) ||
    (ast_id(pattern_type) != TK_TUPLETYPE))
  {
    // A capture whose type is a primitive has the same type either way.
    return takes_identity_primitive(expr_type, pattern_type, opt) ?
      type_as_taken(expr_type, pattern_type, opt) : ast_dup(pattern_type);
  }

  ast_t* result = ast_from(pattern_type, TK_TUPLETYPE);
  ast_t* e = ast_child(expr_type);
  ast_t* p = ast_child(pattern_type);

  for(ast_t* c = ast_child(case_expr); c != NULL; c = ast_sibling(c))
  {
    ast_append(result, pattern_own_type(c, e, p, opt));
    e = ast_sibling(e);
    p = ast_sibling(p);
  }

  return result;
}

// Whether a part of `case_expr` is a primitive whose eq compares identity, but
// never takes the primitive, so that the case takes no value. The types are as
// in pattern_own_type.
static bool takes_no_value(ast_t* case_expr, ast_t* expr_type,
  ast_t* pattern_type, pass_opt_t* opt)
{
  case_expr = pattern_value(case_expr);

  // For a capture, the two types are the same, so they overlap.
  if((ast_id(case_expr) != TK_TUPLE) || (ast_id(expr_type) != TK_TUPLETYPE) ||
    (ast_id(pattern_type) != TK_TUPLETYPE))
    return is_identity_primitive(opt, expr_type, false) &&
      (could_overlap(expr_type, pattern_type, opt) == OVERLAP_NO);

  ast_t* e = ast_child(expr_type);
  ast_t* p = ast_child(pattern_type);

  for(ast_t* c = ast_child(case_expr); c != NULL; c = ast_sibling(c))
  {
    if(takes_no_value(c, e, p, opt))
      return true;

    e = ast_sibling(e);
    p = ast_sibling(p);
  }

  return false;
}

ast_t* match_left_pattern_type(match_left_t* left, ast_t* case_expr,
  ast_t* expr_type, ast_t* pattern_type, ast_t** match_type, pass_opt_t* opt)
{
  if(takes_no_value(case_expr, expr_type, pattern_type, opt))
  {
    *match_type = match_left_type(left, opt);
    return ast_from(pattern_type, TK_UNIONTYPE);
  }

  ast_t* own_type = pattern_own_type(case_expr, expr_type, pattern_type, opt);
  ast_t* type = case_value_type(case_expr, own_type);
  ast_free_unattached(own_type);
  order_members(type, opt);

  update_parts(left, opt);
  ast_t* out = ast_from(type, TK_UNIONTYPE);

  if(left->work > 0)
  {
    split_type(&left->work, type, left->taken, NULL, out, opt);

    // The caller compares the two types.
    spend(&left->work, ast_nodecount(left->parts));
    spend(&left->work, comparison_work(left->parts, out));

    if(left->work == 0)
      set_whole_parts(left, opt);
  }

  if(left->work == 0)
  {
    ast_free_unattached(out);
    out = whole_unless_taken(left, type, opt);
  }

  *match_type = ast_dup(left->parts);
  keep_literal_bool(*match_type, type);
  restore_bool_in_type(*match_type);
  ast_free_unattached(type);
  restore_bool_in_type(out);
  return out;
}

/**
 * return a pointer to the case expr at which the match can be considered
 * exhaustive or NULL if it is not exhaustive.
 **/
static ast_t* is_match_exhaustive(pass_opt_t* opt, ast_t* expr_type,
  ast_t* cases)
{
  pony_assert(expr_type != NULL);
  pony_assert(ast_id(cases) == TK_CASES);

  // Expand Bool in the discriminee type to (TK_BOOL_TRUE | TK_BOOL_FALSE).
  // This lets Bool literals in tuple patterns participate in exhaustiveness
  // checking through cases_cover.
  ast_t* expanded_expr_type = expand_bool_in_type(expr_type);

  // Construct a union of all pattern types that count toward exhaustive match.
  ast_t* cases_union_type = ast_from(cases, TK_UNIONTYPE);
  ast_t* result = NULL;

  for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
  {
    AST_GET_CHILDREN(c, case_expr, guard, case_body);
    ast_t* case_type = ast_type(case_expr);

    // if any case is a `_` we have an exhaustive match
    // and we can shortcut here
    if(ast_id(case_expr) == TK_DONTCAREREF)
    {
      result = c;
      break;
    }

    if(ast_id(guard) != TK_NONE)
      continue;

    if(!case_expr_matches_type_alone(opt, case_expr))
      continue;

    ast_add(cases_union_type,
      substitute_bool_singleton_type(case_expr, case_type));

    if(cases_cover(expanded_expr_type, cases_union_type, opt))
    {
      result = c;
      break;
    }
  }

  ast_free_unattached(expanded_expr_type);
  ast_free_unattached(cases_union_type);
  return result;
}


static bool has_case_with_error(ast_t* cases)
{
  for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
  {
    ast_t* body = ast_childidx(c, 2);

    if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY) &&
      is_typecheck_error(ast_type(body)))
      return true;
  }

  return false;
}

bool expr_match(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_MATCH);
  AST_GET_CHILDREN(ast, expr, cases, else_clause);

  if(jumps_away_no_value(opt, expr, "a match operand"))
    return false;

  ast_t* expr_type = ast_type(expr);

  if(is_typecheck_error(expr_type))
    return false;

  if(is_type_literal(expr_type))
  {
    literal_report_no_type(expr,
      "cannot infer type for literal match expression", opt);
    return false;
  }

  if(is_directly_bare(expr_type, opt))
  {
    ast_error(opt->check.errors, expr,
      "a match operand cannot have a bare type");
    ast_error_continue(opt->check.errors, expr_type,
      "type is %s", ast_print_type(expr_type, opt->strtab));
    return false;
  }

  ast_t* type = NULL;

  if(!ast_checkflag(cases, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(cases)))
      return false;

    type = control_type_add_branch(opt, type, cases);
  }

  // A pattern that failed to type check has reported why, and says nothing about
  // what the match covers.
  for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
  {
    if(is_typecheck_error(ast_type(ast_child(c))))
    {
      ast_free_unattached(type);
      return false;
    }
  }

  // analyze exhaustiveness
  ast_t* exhaustive_at = is_match_exhaustive(opt, expr_type, cases);

  if(exhaustive_at == NULL)
  {
    // match might not be exhaustive
    if ((ast_id(else_clause) == TK_NONE))
    {
      if(ast_has_annotation(ast, "exhaustive", opt->strtab))
      {
        ast_error(opt->check.errors, ast,
          "match marked \\exhaustive\\ is not exhaustive");
        ast_free_unattached(type);
        return false;
      }

      // If we have no else clause, and the match is not found to be exhaustive,
      // we must generate an implicit else clause that returns None as the value.
      ast_scope(else_clause);
      ast_setid(else_clause, TK_SEQ);

      BUILD(ref, else_clause,
        NODE(TK_TYPEREF,
          NONE
          ID("None")
          NONE));
      ast_add(else_clause, ref);
      ast_add_internal_annotation(else_clause, ADDED_NONE_ANNOTATION,
        opt->strtab);

      if(!expr_typeref(opt, &ref) || !expr_seq(opt, else_clause))
      {
        ast_free_unattached(type);
        return false;
      }
    }
  }
  else
  {
    // match is exhaustive
    if(ast_sibling(exhaustive_at) != NULL)
    {
      // we have unreachable cases
      ast_error(opt->check.errors, ast, "match contains unreachable cases");
      ast_error_continue(opt->check.errors, ast_sibling(exhaustive_at),
        "first unreachable case expression");
      ast_free_unattached(type);
      return false;
    }
    else if((ast_id(else_clause) != TK_NONE))
    {
      ast_error(opt->check.errors, ast,
        "match is exhaustive, the else clause is unreachable");
      ast_error_continue(opt->check.errors, else_clause,
        "unreachable code");
      ast_free_unattached(type);
      return false;
    }
  }

  if((ast_id(else_clause) != TK_NONE))
  {
    if (!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
    {
      if(is_typecheck_error(ast_type(else_clause)))
      {
        ast_free_unattached(type);
        return false;
      }

      type = control_type_add_branch(opt, type, else_clause);
    }
  }

  if(type == NULL)
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  if((type == NULL) && !check_code_after_jump(opt, ast))
    return false;

  if(!check_match_fallthrough(opt, ast))
  {
    ast_free_unattached(type);
    return false;
  }

  ast_settype(ast, type);

  if(!literal_unify_control(ast, opt))
    return false;

  // After an error in a case, the match has the type of its other values. If
  // that leaves a literal with no type, the match gets the error type, so an
  // enclosing expression reports no second error for the literal.
  if(is_type_literal(ast_type(ast)) && has_case_with_error(cases))
  {
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return false;
  }

  return true;
}

bool expr_cases(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CASES);
  ast_t* the_case = ast_child(ast);
  pony_assert(the_case != NULL);

  ast_t* type = NULL;

  while(the_case != NULL)
  {
    AST_GET_CHILDREN(the_case, pattern, guard, body);
    ast_t* body_type = ast_type(body);

    if(!is_typecheck_error(body_type) &&
      !ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
    {
      type = control_type_add_branch(opt, type, body);
    }

    the_case = ast_sibling(the_case);
  }

  ast_settype(ast, type);
  return true;
}

// The `eq` of `pattern` for structural equality, or NULL after an error if the
// lookup reports one. A match supplies the first argument of `eq`, so it
// doesn't use a default for that one. check_eq_later_params looks at the other
// ones, and a bad default of theirs is reported first.
static deferred_reification_t* lookup_eq(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type)
{
  const char* name = stringtab(opt->strtab, "eq");
  deferred_reification_t* fun = lookup_call_skip_defaults(opt, pattern,
    pattern_type, name, NULL, true, false);

  if((fun == NULL) || (ast_id(fun->ast) != TK_FUN) ||
    (ast_childcount(ast_childidx(fun->ast, 3)) < 2))
    return fun;

  deferred_reify_free(fun);
  return lookup_call(opt, pattern, pattern_type, name, NULL, true, false);
}

// Checks that each eq that can run for the pattern can do that with only the
// value that's matched, because its other parameters have default arguments.
static bool check_eq_later_params(pass_opt_t* opt, ast_t* pattern, ast_t* type)
{
  const char* eq = stringtab(opt->strtab, "eq");
  omitted_default_t kind = OMITTED_CALLEE;
  ast_t* missing = NULL;

  for(size_t i = 1; kind == OMITTED_CALLEE; i++)
    kind = lookup_omitted_default(opt, pattern, type, eq, NULL, i, &missing);

  if(kind == OMITTED_ABSENT)
    return true;

  ast_error(opt->check.errors, pattern,
    "eq must take a single argument when pattern matching");

  if(missing != NULL)
    ast_error_continue(opt->check.errors, missing,
      "this parameter needs another argument");

  return false;
}

// Whether `pattern` can call `found`, one of the `eq` methods of its type. A
// match doesn't recover the receiver.
static bool pattern_may_call(pass_opt_t* opt, ast_t* pattern,
  found_method_t* found)
{
  if(!method_checks_receiver(found->method))
    return true;

  token_id cap = ast_id(ast_child(found->method));
  bool ok = false;

  for(called_on_t* on = found->called_on; !ok && (on != NULL); on = on->next)
  {
    ast_t* type = called_on_type(on, opt);
    ok = receiver_type_may_call(opt, pattern, pattern, type, cap, false);

    if(type != on->type)
      ast_free_unattached(type);
  }

  return ok;
}

// Checks each eq that `pattern` can call, also those that the lookup left out
// of the signature it gave. None can have type parameters, and bare ones need
// the same number of parameters, because a default argument can't make up for a
// missing parameter there.
static bool check_eq_counts(pass_opt_t* opt, ast_t* pattern, ast_t* type)
{
  const char* eq = stringtab(opt->strtab, "eq");

  // Finding the methods can take long, so only do that when it matters.
  if(!lookup_counts_differ(type, eq))
    return true;

  found_method_t* found = lookup_methods(opt, pattern, type, eq, NULL, 0);
  ast_t* bare = NULL;
  bool ok = true;

  for(found_method_t* m = found; ok && (m != NULL); m = m->next)
  {
    if(!pattern_may_call(opt, pattern, m))
      continue;

    AST_GET_CHILDREN(m->method, cap, id, typeparams, params);

    if(ast_id(typeparams) != TK_NONE)
    {
      ast_error(opt->check.errors, pattern,
        "polymorphic eq not supported in pattern matching");
      ast_error_continue(opt->check.errors, m->method,
        "this eq has type parameters");
      ok = false;
    }
    else if(ast_id(cap) == TK_AT)
    {
      if(bare == NULL)
      {
        bare = m->method;
      }
      else if(ast_childcount(params) !=
        ast_childcount(ast_childidx(bare, 3)))
      {
        ast_error(opt->check.errors, pattern,
          "can't match on this pattern: the 'eq' methods of %s don't have the "
          "same number of parameters", ast_print_type(type, opt->strtab));
        ast_error_continue(opt->check.errors, bare, "one method is here");
        ast_error_continue(opt->check.errors, m->method,
          "another method is here");
        ok = false;
      }
    }
  }

  found_method_free(found);
  return ok;
}

// `element` is true if the pattern is an element of a tuple. Only there can a
// capture have a bare type: the descriptor of the tuple has the bare type.
static ast_t* make_pattern_type(pass_opt_t* opt, ast_t* pattern, bool element)
{
  if(ast_id(pattern) == TK_NONE)
  {
    ast_t* type = ast_from(pattern, TK_DONTCARETYPE);
    ast_settype(pattern, type);
    return type;
  }

  if(ast_checkflag(pattern, AST_FLAG_JUMPS_AWAY))
  {
    ast_error(opt->check.errors, pattern,
      "not a matchable pattern - the expression jumps away with no value");
    return NULL;
  }

  ast_t* pattern_type = ast_type(pattern);

  if(is_typecheck_error(pattern_type))
    return NULL;

  ast_t* unwrapped = pattern_unwrap_seq(pattern);
  bool capture = (ast_id(unwrapped) == TK_MATCH_CAPTURE) ||
    (ast_id(unwrapped) == TK_MATCH_DONTCARE);

  if(is_directly_bare(pattern_type, opt) && !(element && capture))
  {
    ast_error(opt->check.errors, pattern, element ?
      "a match pattern cannot compare an element with a value of a bare type" :
      "a match pattern cannot have a bare type");
    ast_error_continue(opt->check.errors, pattern_type,
      "type is %s", ast_print_type(pattern_type, opt->strtab));
    return NULL;
  }

  switch(ast_id(pattern))
  {
    case TK_DONTCAREREF:
    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      return pattern_type;

    case TK_TUPLE:
    {
      ast_t* pattern_child = ast_child(pattern);

      // Treat a one element tuple as a normal expression.
      if(ast_sibling(pattern_child) == NULL)
        return make_pattern_type(opt, pattern_child, element);

      // Check every element pairwise.
      ast_t* tuple_type = ast_from(pattern, TK_TUPLETYPE);
      bool ok = true;

      while(pattern_child != NULL)
      {
        ast_t* child_type = make_pattern_type(opt, pattern_child, true);

        if(child_type != NULL)
          ast_append(tuple_type, child_type);
        else
          ok = false;

        pattern_child = ast_sibling(pattern_child);
      }

      if(!ok)
      {
        ast_free_unattached(tuple_type);
        tuple_type = NULL;
      }

      return tuple_type;
    }

    case TK_SEQ:
    {
      // A sequence with one element may be a capture.
      if(unwrapped != pattern)
        return make_pattern_type(opt, unwrapped, element);

      // Treat this like other nodes.
      break;
    }

    default:
      break;
  }

  // Structural equality, pattern.eq(match).
  deferred_reification_t* fun = lookup_eq(opt, pattern, pattern_type);

  if(fun == NULL)
  {
    // A pattern type that has eq but gave NULL has reported why.
    if(!lookup_has_method(pattern_type, stringtab(opt->strtab, "eq")) &&
      !lookup_has_member(pattern_type, stringtab(opt->strtab, "eq")))
      ast_error(opt->check.errors, pattern,
        "this pattern element doesn't support structural equality");

    return NULL;
  }

  if(ast_id(fun->ast) != TK_FUN)
  {
    ast_error(opt->check.errors, pattern,
      "eq is not a function on this pattern element");
    ast_error_continue(opt->check.errors, fun->ast,
      "definition of eq is here");
    deferred_reify_free(fun);
    return NULL;
  }

  if(!check_eq_counts(opt, pattern, pattern_type))
  {
    deferred_reify_free(fun);
    return NULL;
  }

  ast_t* r_fun = deferred_reify_method_def(fun, fun->ast, opt);

  if(!check_joined_eq(opt, pattern, pattern_type, fun, r_fun))
  {
    ast_free_unattached(r_fun);
    deferred_reify_free(fun);
    return NULL;
  }

  AST_GET_CHILDREN(r_fun, cap, id, typeparams, params, result);
  bool ok = true;

  if(ast_id(typeparams) != TK_NONE)
  {
    ast_error(opt->check.errors, pattern,
      "polymorphic eq not supported in pattern matching");
    ok = false;
  }

  if(!is_bool_value(result))
  {
    ast_error(opt->check.errors, pattern,
      "eq must return Bool when pattern matching");
    ok = false;
  }

  if(ast_id(deferred_reify_can_error(fun)) == TK_QUESTION)
  {
    ast_error(opt->check.errors, pattern,
      "eq cannot be partial when pattern matching");
    ok = false;
  }

  // A bare eq has no receiver.
  if(ast_id(cap) != TK_AT)
  {
    ast_t* r_type = convert_cap_and_ephemeral(pattern_type, ast_id(cap),
      TK_EPHEMERAL, CAPENTRY_NEED, pattern);
    errorframe_t info = NULL;

    if(!is_subtype(pattern_type, r_type, &info, opt))
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, pattern, "eq cannot be called on this pattern");
      ast_t* consumed = consumed_value_type(opt, pattern, NULL);

      if((consumed != NULL) && is_subtype(consumed, r_type, NULL, opt))
        ast_error_frame(&info, pattern, EPHEMERAL_CAP_HINT);

      ast_free_unattached(consumed);
      errorframe_append(&frame, &info);
      errorframe_report(&frame, opt->check.errors);
      ok = false;
    }

    ast_free_unattached(r_type);
  }

  ast_t* param = ast_child(params);

  if(param == NULL)
  {
    ast_error(opt->check.errors, pattern,
      "eq must take a single argument when pattern matching");

    ok = false;
  }
  else if(!check_eq_later_params(opt, pattern, pattern_type))
  {
    ok = false;
  }

  if(ok)
  {
    AST_GET_CHILDREN(param, param_id, param_type);
    pattern_type = ast_dup(param_type);
  } else {
    pattern_type = NULL;
  }

  ast_free_unattached(r_fun);
  deferred_reify_free(fun);

  return pattern_type;
}

// What `this` is in the eq of each value in `pattern`, in a type with the same
// shape as the one from make_pattern_type. A part that calls no eq has a don't
// care type. Sets `*has_value` if there is a value.
static ast_t* pattern_this_type(pass_opt_t* opt, ast_t* pattern,
  bool* has_value)
{
  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      return ast_from(pattern, TK_DONTCARETYPE);

    case TK_TUPLE:
    {
      ast_t* child = ast_child(pattern);

      if(ast_sibling(child) == NULL)
        return pattern_this_type(opt, child, has_value);

      ast_t* tuple_type = ast_from(pattern, TK_TUPLETYPE);

      for(; child != NULL; child = ast_sibling(child))
        ast_append(tuple_type, pattern_this_type(opt, child, has_value));

      return tuple_type;
    }

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return pattern_this_type(opt, element, has_value);

      break;
    }

    default: {}
  }

  *has_value = true;
  return lookup_receiver_this(ast_type(pattern), pattern, opt);
}

// Stores the types from pattern_this_type in `the_case`, for code generation.
// set_this_type in expr/call.c does the same for a call.
static void set_pattern_this_type(pass_opt_t* opt, ast_t* the_case,
  ast_t* pattern)
{
  bool has_value = false;
  ast_t* this_type = pattern_this_type(opt, pattern, &has_value);

  if(!has_value)
  {
    ast_free_unattached(this_type);
    return;
  }

  ast_t* eq = ast_childidx(the_case, 3);

  if(eq == NULL)
  {
    eq = ast_from_string(pattern, "eq", opt->strtab);
    ast_append(the_case, eq);
  }

  ast_settype(eq, this_type);
}

static bool add_cap_pair(token_id cap, token_id eph, token_id* caps,
  token_id* ephs, int* count)
{
  for(int i = 0; i < *count; i++)
  {
    if((caps[i] == cap) && (ephs[i] == eph))
      return true;
  }

  if(*count == CAP_SPLIT_MAX)
    return false;

  caps[*count] = cap;
  ephs[*count] = eph;
  (*count)++;
  return true;
}

// Like viewpoint_possible_caps, but skips unreadable (left, right) viewpoint
// instantiations (such as tag->R) instead of failing the arrow, and collects
// all readable instantiations of L->R.
static bool readable_possible_caps(ast_t* type, token_id* caps,
  token_id* ephs, int* count, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!readable_possible_caps(child, caps, ephs, count, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = readable_possible_caps(unfolded, caps, ephs, count, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      token_id l_caps[CAP_SPLIT_MAX];
      token_id l_ephs[CAP_SPLIT_MAX];
      token_id r_caps[CAP_SPLIT_MAX];
      token_id r_ephs[CAP_SPLIT_MAX];
      int l_count = 0;
      int r_count = 0;

      if(!readable_possible_caps(left, l_caps, l_ephs, &l_count, opt) ||
        !readable_possible_caps(right, r_caps, r_ephs, &r_count, opt) ||
        !viewpoint_arrow_left_caps(type, l_caps, l_ephs, &l_count, opt))
        return false;

      for(int i = 0; i < l_count; i++)
      {
        token_id lc = l_caps[i];
        token_id le = l_ephs[i];

        for(int j = 0; j < r_count; j++)
        {
          token_id cap = r_caps[j];
          token_id eph = r_ephs[j];

          if(!cap_view_upper(lc, le, &cap, &eph))
            continue;

          // A whole-type `!` or `^` applies to each adapted capability.
          if(!arrow_mods_empty(type))
            arrow_mods_apply_pair(type, &cap, &eph);

          if(!add_cap_pair(cap, eph, caps, ephs, count))
            return false;
        }
      }

      return true;
    }

    default:
    {
      token_id sub_caps[CAP_SPLIT_MAX];
      token_id sub_ephs[CAP_SPLIT_MAX];
      int sub_count = 0;

      if(!viewpoint_possible_caps(type, sub_caps, sub_ephs, &sub_count, opt) ||
        (sub_count == 0))
        return false;

      for(int i = 0; i < sub_count; i++)
      {
        if(!add_cap_pair(sub_caps[i], sub_ephs[i], caps, ephs, count))
          return false;
      }

      return true;
    }
  }
}

static bool cap_is_ephemeral_tracking(token_id cap, token_id eph)
{
  cap_aliasing(&cap, &eph);
  return (eph == TK_EPHEMERAL) && cap_tracks_eph(cap);
}

// Whether a value of `type`, a viewpoint or a type parameter, can have a
// capability that tracks ephemerality. For `as`, only an iso^ or a trn^ counts.
// True if the capabilities can't be listed.
static bool can_track_eph(ast_t* type, bool is_as, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!readable_possible_caps(type, caps, ephs, &count, opt) || (count == 0))
    return true;

  for(int i = 0; i < count; i++)
  {
    if(is_as)
    {
      if(cap_is_ephemeral_tracking(caps[i], ephs[i]))
        return true;
    } else {
      token_id cap = caps[i];
      token_id eph = ephs[i];
      cap_aliasing(&cap, &eph);

      if(cap_tracks_eph(cap))
        return true;
    }
  }

  return false;
}

// Whether a capture or `as` target type requires an ephemeral operand. For
// `match` captures (`!is_as`), any unaliased capability that tracks
// ephemerality requires an ephemeral operand; for `as` casts (`is_as`), only a
// type that can be `iso^` or `trn^` does.
static bool capture_needs_ephemeral(ast_t* type, bool is_as, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      // The constraint or an enclosing iftype can rule out an iso and a trn.
      if((ast_id(type) == TK_TYPEPARAMREF) &&
        !can_track_eph(type, is_as, opt))
        return false;

      if(is_as)
      {
        if(cap_series_owns_eph(type))
        {
          token_id caps[CAP_SPLIT_MAX];
          token_id ephs[CAP_SPLIT_MAX];
          int count = 0;

          if(!cap_series_possible_caps(type, caps, ephs, &count, true) ||
            (count == 0))
            return true;

          for(int i = 0; i < count; i++)
          {
            if(cap_is_ephemeral_tracking(caps[i], ephs[i]))
              return true;
          }

          return false;
        }

        return cap_is_ephemeral_tracking(type_cap(type), type_eph(type));
      }

      if(cap_series_ends_in_view(type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!cap_series_possible_caps(type, caps, ephs, &count, true) ||
          (count == 0))
          return true;

        for(int i = 0; i < count; i++)
        {
          if((ephs[i] != TK_ALIASED) && cap_tracks_eph(caps[i]))
            return true;
        }

        return false;
      }

      // Already aliased — aliasing won't change this type.
      if(type_eph(type) == TK_ALIASED)
        return false;

      return cap_tracks_eph(type_cap(type));
    }

    case TK_ARROW:
      return can_track_eph(type, is_as, opt);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(capture_needs_ephemeral(child, is_as, opt))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool result = capture_needs_ephemeral(unfolded, is_as, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

static bool caps_are_ephemeral(const token_id* caps, const token_id* ephs,
  int count)
{
  bool any_ephemeral = false;

  // Only iso and trn require ephemerality; ignore non-ephemeral
  // val/tag/ref/box instantiations (such as in this->A^).
  for(int i = 0; i < count; i++)
  {
    token_id cap = caps[i];
    token_id eph = ephs[i];
    cap_aliasing(&cap, &eph);

    if(eph == TK_EPHEMERAL)
      any_ephemeral = true;
    else if(cap_tracks_eph(cap))
      return false;
  }

  return any_ephemeral;
}

static bool caps_have_non_ephemeral_tracking(const token_id* caps,
  const token_id* ephs, int count)
{
  for(int i = 0; i < count; i++)
  {
    token_id cap = caps[i];
    token_id eph = ephs[i];
    cap_aliasing(&cap, &eph);

    if(cap_tracks_eph(cap) && (eph != TK_EPHEMERAL))
      return true;
  }

  return false;
}

static bool type_has_non_ephemeral_tracking_cap(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(cap_series_ends_in_view(type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!cap_series_possible_caps(type, caps, ephs, &count, false) ||
          (count == 0))
          return true;

        return caps_have_non_ephemeral_tracking(caps, ephs, count);
      }

      token_id cap = type_cap(type);
      token_id eph = type_eph(type);
      cap_aliasing(&cap, &eph);
      return cap_tracks_eph(cap) && (eph != TK_EPHEMERAL);
    }

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!readable_possible_caps(type, caps, ephs, &count, opt) || (count == 0))
        return true;

      return caps_have_non_ephemeral_tracking(caps, ephs, count);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_non_ephemeral_tracking_cap(child, opt))
          return true;
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool result = type_has_non_ephemeral_tracking_cap(unfolded, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

static bool type_is_ephemeral(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(cap_series_ends_in_view(type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!cap_series_possible_caps(type, caps, ephs, &count, false) ||
          (count == 0))
          return false;

        return caps_are_ephemeral(caps, ephs, count);
      }

      token_id cap = type_cap(type);
      token_id eph = type_eph(type);
      cap_aliasing(&cap, &eph);
      return eph == TK_EPHEMERAL;
    }

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      if(child == NULL)
        return false;

      while(child != NULL)
      {
        if(!type_is_ephemeral(child, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      bool any_ephemeral = false;

      // Non-iso/trn members (e.g. I2 tag in (I1 iso^ & I2 tag)) aren't
      // ephemeral, so require at least one ephemeral member, not all.
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_non_ephemeral_tracking_cap(child, opt))
          return false;

        if(type_is_ephemeral(child, opt))
          any_ephemeral = true;
      }

      return any_ephemeral;
    }

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!readable_possible_caps(type, caps, ephs, &count, opt) || (count == 0))
        return false;

      return caps_are_ephemeral(caps, ephs, count);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool result = type_is_ephemeral(unfolded, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

#define CAPTURE_TUPLE_PROJ_MAX 32

static ast_t* project_isect_tuple_elem(pass_opt_t* opt, ast_t* isect,
  size_t arity, size_t elem_idx, size_t depth, bool* disjoint,
  bool* has_non_eph_tracking, bool* failed);

static bool arrow_rhs_is_non_top_nominal(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* rhs = ast_childidx(arrow, 1);

  while(ast_id(rhs) == TK_ARROW)
    rhs = ast_childidx(rhs, 1);

  return (ast_id(rhs) == TK_NOMINAL) && !is_top_type(rhs, true, opt);
}

static bool append_union_tuple_elem(pass_opt_t* opt, ast_t* out_union,
  ast_t* arm, size_t arity, size_t elem_idx, size_t depth, bool* has_opaque,
  bool* has_non_eph_tracking)
{
  if(depth >= CAPTURE_TUPLE_PROJ_MAX)
    return false;

  switch(ast_id(arm))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(arm);

      if(unfolded == NULL)
        return false;

      bool ok = append_union_tuple_elem(opt, out_union, unfolded, arity,
        elem_idx, depth + 1, has_opaque, has_non_eph_tracking);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    {
      for(ast_t* child = ast_child(arm); child != NULL;
        child = ast_sibling(child))
      {
        if(!append_union_tuple_elem(opt, out_union, child, arity, elem_idx,
          depth + 1, has_opaque, has_non_eph_tracking))
          return false;
      }

      return true;
    }

    case TK_TUPLETYPE:
    {
      if(ast_childcount(arm) == arity)
        ast_append(out_union, ast_dup(ast_childidx(arm, elem_idx)));

      return true;
    }

    case TK_NOMINAL:
    {
      if(is_top_type(arm, true, opt))
        ast_append(out_union, ast_dup(arm));

      return true;
    }

    case TK_ISECTTYPE:
    {
      bool arm_disjoint = false;
      bool arm_non_eph = false;
      bool arm_failed = false;
      ast_t* arm_proj = project_isect_tuple_elem(opt, arm, arity, elem_idx,
        depth + 1, &arm_disjoint, &arm_non_eph, &arm_failed);

      if(arm_disjoint)
      {
        ast_free_unattached(arm_proj);
        return true;
      }

      if(arm_non_eph)
        *has_non_eph_tracking = true;

      if(arm_failed)
      {
        ast_free_unattached(arm_proj);
        return false;
      }

      if(arm_proj == NULL)
      {
        *has_opaque = true;
        return true;
      }

      ast_append(out_union, arm_proj);
      return true;
    }

    case TK_ARROW:
    {
      if(arrow_rhs_is_non_top_nominal(arm, opt))
        return true;

      *has_opaque = true;

      if(type_has_non_ephemeral_tracking_cap(arm, opt))
        *has_non_eph_tracking = true;

      return true;
    }

    default:
    {
      *has_opaque = true;

      if(type_has_non_ephemeral_tracking_cap(arm, opt))
        *has_non_eph_tracking = true;

      return true;
    }
  }
}

static bool append_isect_tuple_elem(pass_opt_t* opt, ast_t* out, ast_t* member,
  size_t arity, size_t elem_idx, size_t depth, bool* disjoint,
  bool* has_non_eph_tracking)
{
  if(depth >= CAPTURE_TUPLE_PROJ_MAX)
    return false;

  switch(ast_id(member))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(member);

      if(unfolded == NULL)
        return false;

      bool ok = append_isect_tuple_elem(opt, out, unfolded, arity, elem_idx,
        depth + 1, disjoint, has_non_eph_tracking);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(member); child != NULL;
        child = ast_sibling(child))
      {
        if(!append_isect_tuple_elem(opt, out, child, arity, elem_idx,
          depth + 1, disjoint, has_non_eph_tracking))
          return false;

        if(*disjoint)
          return true;
      }

      return true;
    }

    case TK_TUPLETYPE:
    {
      if(ast_childcount(member) != arity)
      {
        *disjoint = true;
        return true;
      }

      ast_append(out, ast_dup(ast_childidx(member, elem_idx)));
      return true;
    }

    case TK_NOMINAL:
    {
      if(!is_top_type(member, true, opt))
      {
        *disjoint = true;
        return true;
      }

      ast_append(out, ast_dup(member));
      return true;
    }

    case TK_UNIONTYPE:
    {
      ast_t* projected = ast_from(member, TK_UNIONTYPE);
      bool has_opaque = false;

      for(ast_t* arm = ast_child(member); arm != NULL; arm = ast_sibling(arm))
      {
        if(!append_union_tuple_elem(opt, projected, arm, arity, elem_idx,
          depth + 1, &has_opaque, has_non_eph_tracking))
        {
          ast_free_unattached(projected);
          return false;
        }
      }

      if(ast_child(projected) == NULL)
      {
        ast_free_unattached(projected);

        if(!has_opaque)
          *disjoint = true;

        return true;
      }

      if(has_opaque)
      {
        if(type_has_non_ephemeral_tracking_cap(projected, opt))
          *has_non_eph_tracking = true;

        ast_free_unattached(projected);
        return true;
      }

      ast_append(out, projected);
      return true;
    }

    case TK_ARROW:
    {
      if(arrow_rhs_is_non_top_nominal(member, opt))
      {
        *disjoint = true;
        return true;
      }

      if(type_has_non_ephemeral_tracking_cap(member, opt))
        *has_non_eph_tracking = true;

      return true;
    }

    default:
    {
      if(type_has_non_ephemeral_tracking_cap(member, opt))
        *has_non_eph_tracking = true;

      return true;
    }
  }
}

// Project an intersection operand to element `elem_idx` of an `arity`-tuple.
// Sets `*disjoint` and returns NULL when the intersection cannot inhabit an
// `arity`-tuple. Sets `*has_non_eph_tracking` when an unprojected member or
// element carries a non-ephemeral iso/trn capability. Sets `*failed` and
// returns NULL when projection hits its depth limit or fails to unfold a type
// alias (callers must fail closed). Returns NULL with `*disjoint == false` and
// `*failed == false` when every member is opaque (no tuple or top-type member).
static ast_t* project_isect_tuple_elem(pass_opt_t* opt, ast_t* isect,
  size_t arity, size_t elem_idx, size_t depth, bool* disjoint,
  bool* has_non_eph_tracking, bool* failed)
{
  *disjoint = false;
  *has_non_eph_tracking = false;
  *failed = false;

  if(depth >= CAPTURE_TUPLE_PROJ_MAX)
  {
    *failed = true;
    return NULL;
  }

  ast_t* proj = ast_from(isect, TK_ISECTTYPE);

  for(ast_t* child = ast_child(isect); child != NULL;
    child = ast_sibling(child))
  {
    if(!append_isect_tuple_elem(opt, proj, child, arity, elem_idx, depth,
      disjoint, has_non_eph_tracking))
    {
      ast_free_unattached(proj);
      *failed = true;
      return NULL;
    }

    if(*disjoint)
    {
      ast_free_unattached(proj);
      return NULL;
    }
  }

  if(ast_child(proj) == NULL)
  {
    ast_free_unattached(proj);
    return NULL;
  }

  return proj;
}

static bool is_safe_sentinel_primitive(ast_t* type, pass_opt_t* opt)
{
  if((ast_id(type) != TK_NOMINAL) || cap_series_ends_in_view(type) ||
    (type_cap(type) != TK_VAL))
    return false;

  if(is_none(type))
    return true;

  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || (ast_id(def) != TK_PRIMITIVE))
    return false;

  AST_GET_CHILDREN(def, id, typeparams, cap, provides, members);

  if(ast_id(provides) != TK_NONE)
    return false;

  const char* eq_name = stringtab(opt->strtab, "eq");
  const char* ne_name = stringtab(opt->strtab, "ne");

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    switch(ast_id(m))
    {
      case TK_FUN:
      {
        const char* name = ast_name(ast_childidx(m, 1));

        if(!ast_checkflag(m, AST_FLAG_SYNTHESIZED) ||
          ((name != eq_name) && (name != ne_name)) ||
          type_contains_thistype(m))
          return false;

        break;
      }

      case TK_BE:
      case TK_METHODGROUP:
        return false;

      default: {}
    }
  }

  return true;
}

static bool operand_has_ephemeral_same_typeparam(ast_t* operand,
  ast_t* capture_tp, pass_opt_t* opt)
{
  if(ast_id(operand) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(operand);

    if(unfolded == NULL)
      return false;

    bool result = operand_has_ephemeral_same_typeparam(unfolded,
      capture_tp, opt);
    ast_free_unattached(unfolded);
    return result;
  }

  if(ast_id(operand) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(operand); child != NULL;
      child = ast_sibling(child))
    {
      if(operand_has_ephemeral_same_typeparam(child, capture_tp, opt))
        return true;
    }

    return false;
  }

  if(ast_id(operand) == TK_ISECTTYPE)
  {
    if(!type_is_ephemeral(operand, opt))
      return false;

    for(ast_t* child = ast_child(operand); child != NULL;
      child = ast_sibling(child))
    {
      if(operand_has_ephemeral_same_typeparam(child, capture_tp, opt))
        return true;
    }

    return false;
  }

  if(ast_id(operand) == TK_TYPEPARAMREF)
  {
    return (typeparam_root((ast_t*)ast_data(operand)) ==
      typeparam_root((ast_t*)ast_data(capture_tp))) &&
      type_is_ephemeral(operand, opt);
  }

  return false;
}

// Whether `operand` and `capture` are the same type parameter, with #send* or
// #any*, and the operand is ephemeral for each type argument that gives the
// capture an unaliased `iso`/`trn` (for `match`) or `iso^`/`trn^` (for `as`).
// The two have the same type argument, so this compares them for one
// capability at a time.
static bool star_operand_allows_capture(ast_t* operand, ast_t* capture,
  bool is_as)
{
  if((ast_id(operand) != TK_TYPEPARAMREF) ||
    (ast_id(capture) != TK_TYPEPARAMREF) ||
    !is_cap_star(type_start_cap(operand)) ||
    (typeparam_root((ast_t*)ast_data(operand)) !=
      typeparam_root((ast_t*)ast_data(capture))))
    return false;

  cap_member_t members[CAP_MEMBERS_MAX];
  int count = cap_members(type_start_cap(operand), TK_NONE, members);

  for(int i = 0; i < count; i++)
  {
    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int results = 0;

    if(!cap_series_replay_split(capture, members[i], caps, ephs, &results))
      return false;

    bool needs_ephemeral = false;

    for(int j = 0; j < results; j++)
    {
      if(is_as)
      {
        if(cap_is_ephemeral_tracking(caps[j], ephs[j]))
          needs_ephemeral = true;
      } else if((ephs[j] != TK_ALIASED) && cap_tracks_eph(caps[j])) {
        needs_ephemeral = true;
      }
    }

    if(!needs_ephemeral)
      continue;

    results = 0;

    if(!cap_series_replay_split(operand, members[i], caps, ephs, &results) ||
      !caps_are_ephemeral(caps, ephs, results))
      return false;
  }

  return true;
}

// The result of a capture check. CAPCHECK_INDET means that the check failed
// only where a check of whether two types can share a value stopped before it
// decided, so the failure isn't definite.
typedef enum
{
  CAPCHECK_PASS,
  CAPCHECK_FAIL,
  CAPCHECK_INDET
} capcheck_t;

// Combines the results of checks that must all pass: one failure fails the
// whole, and otherwise one that isn't definite leaves the whole undecided.
static capcheck_t capcheck_all(capcheck_t acc, capcheck_t r)
{
  if((acc == CAPCHECK_FAIL) || (r == CAPCHECK_FAIL))
    return CAPCHECK_FAIL;

  if((acc == CAPCHECK_INDET) || (r == CAPCHECK_INDET))
    return CAPCHECK_INDET;

  return CAPCHECK_PASS;
}

// A failure that a proof of non-overlap would have exempted isn't definite
// when the overlap check stopped before it decided (`undecided`).
static capcheck_t capcheck_under(capcheck_t r, bool undecided)
{
  if(undecided && (r == CAPCHECK_FAIL))
    return CAPCHECK_INDET;

  return r;
}

// Whether this position of a tuple exempts the later ones: `overlap` proves
// that it can't overlap. For a position that is a tuple too, one element that
// can't overlap is a proof, because the match checks all of them before a later
// position. If there's no proof, and its own check (`r`) or the overlap
// check stopped before it decided, sets `earlier`: this position might have
// exempted the later ones, so their failures aren't definite.
static bool exempts_later(capcheck_t r, overlap_t overlap, bool* earlier)
{
  if(overlap == OVERLAP_NO)
    return true;

  if((r == CAPCHECK_INDET) || (overlap == OVERLAP_INDETERMINATE))
    *earlier = true;

  return false;
}

static capcheck_t operand_ephemeral_cap(pass_opt_t* opt, ast_t* match_type,
  ast_t* capture_type, ast_t* root_match_type, bool is_as);

static capcheck_t capture_ephemeral_cap(pass_opt_t* opt,
  ast_t* match_type, ast_t* capture_type, ast_t* root_match_type,
  bool is_as);

// The capability part of operand_ephemeral_cap, for an operand and capture
// that may share a value.
static capcheck_t operand_ephemeral_cap_overlapping(pass_opt_t* opt,
  ast_t* match_type, ast_t* capture_type, ast_t* root_match_type, bool is_as)
{
  if(ast_id(capture_type) == TK_ISECTTYPE)
  {
    capcheck_t acc = CAPCHECK_PASS;

    for(ast_t* child = ast_child(capture_type);
      (child != NULL) && (acc != CAPCHECK_FAIL); child = ast_sibling(child))
    {
      acc = capcheck_all(acc, capture_ephemeral_cap(opt, match_type,
        child, match_type, is_as));
    }

    return acc;
  }

  if(ast_id(capture_type) == TK_TUPLETYPE)
  {
    if(ast_id(match_type) == TK_TUPLETYPE)
    {
      if(ast_childcount(match_type) != ast_childcount(capture_type))
        return CAPCHECK_PASS;

      ast_t* mc = ast_child(match_type);
      ast_t* cc = ast_child(capture_type);
      capcheck_t acc = CAPCHECK_PASS;
      bool earlier = false;

      while((mc != NULL) && (cc != NULL))
      {
        capcheck_t r = capcheck_under(capture_ephemeral_cap(opt, mc,
          cc, mc, is_as), earlier);
        acc = capcheck_all(acc, r);

        if(acc == CAPCHECK_FAIL)
          return acc;

        // The overlap test runs only when this position's own check
        // passed: it checks the same pair, so it can't give a proof after that
        // check failed.
        overlap_t overlap = (r == CAPCHECK_PASS) ?
          match_earlier_element_overlap(mc, cc, opt) : OVERLAP_MAYBE;

        if(exempts_later(r, overlap, &earlier))
          return acc;

        mc = ast_sibling(mc);
        cc = ast_sibling(cc);
      }

      return acc;
    }

    if(ast_id(match_type) == TK_ISECTTYPE)
    {
      size_t arity = ast_childcount(capture_type);
      ast_t* cc = ast_child(capture_type);
      size_t idx = 0;
      capcheck_t acc = CAPCHECK_PASS;
      bool earlier = false;

      while(cc != NULL)
      {
        bool disjoint = false;
        bool has_non_eph = false;
        bool failed = false;
        ast_t* proj = project_isect_tuple_elem(opt, match_type, arity, idx, 0,
          &disjoint, &has_non_eph, &failed);
        capcheck_t r = CAPCHECK_PASS;

        if(disjoint)
        {
          ast_free_unattached(proj);
          return acc;
        }

        if(failed)
        {
          ast_free_unattached(proj);

          if(capture_needs_ephemeral(cc, is_as, opt))
            r = CAPCHECK_FAIL;
        } else if(proj == NULL) {
          if(type_is_ephemeral(match_type, opt))
            return acc;

          if(capture_needs_ephemeral(cc, is_as, opt))
            r = CAPCHECK_FAIL;
        } else if(has_non_eph) {
          // This test comes before this position's own check, so a proof
          // exempts this position too, and a stop leaves its failure undecided
          // too.
          overlap_t overlap = match_types_overlap(proj, cc, opt);
          ast_free_unattached(proj);

          if(exempts_later(CAPCHECK_PASS, overlap, &earlier))
            return acc;

          if(capture_needs_ephemeral(cc, is_as, opt))
            r = CAPCHECK_FAIL;
        } else {
          r = capcheck_under(capture_ephemeral_cap(opt, proj, cc, proj,
            is_as), earlier);

          // As above, the test runs only when this position's own check
          // passed.
          overlap_t overlap = (r == CAPCHECK_PASS) ?
            match_types_overlap(proj, cc, opt) : OVERLAP_MAYBE;
          ast_free_unattached(proj);
          acc = capcheck_all(acc, r);

          if(acc == CAPCHECK_FAIL)
            return acc;

          if(exempts_later(r, overlap, &earlier))
            return acc;

          cc = ast_sibling(cc);
          idx++;
          continue;
        }

        acc = capcheck_all(acc, capcheck_under(r, earlier));

        if(acc == CAPCHECK_FAIL)
          return acc;

        cc = ast_sibling(cc);
        idx++;
      }

      return acc;
    }
  }

  if(type_is_ephemeral(match_type, opt))
    return CAPCHECK_PASS;

  // Only a tuple held as an empty interface gets here. Each of its elements is
  // a value of that interface too, with the same capability.
  if((ast_id(capture_type) == TK_TUPLETYPE) &&
    (ast_id(match_type) == TK_NOMINAL))
  {
    capcheck_t acc = CAPCHECK_PASS;

    for(ast_t* child = ast_child(capture_type);
      (child != NULL) && (acc != CAPCHECK_FAIL); child = ast_sibling(child))
    {
      acc = capcheck_all(acc, capture_ephemeral_cap(opt, match_type, child,
        match_type, is_as));
    }

    return acc;
  }

  if(star_operand_allows_capture(match_type, capture_type, is_as))
    return CAPCHECK_PASS;

  if(type_has_non_ephemeral_tracking_cap(match_type, opt))
    return CAPCHECK_FAIL;

  // Temporary compatibility carve-out for unconstrained type-parameter matches
  // with stateless sentinel primitives (None, or a val primitive with no
  // provides and only synthesized eq/ne), such as (A^ | None) captured as A.
  // Preserves existing stdlib patterns (#7394, #3952) while still requiring an
  // ephemeral arm for A itself.
  if((ast_id(capture_type) == TK_TYPEPARAMREF) &&
    !cap_series_ends_in_view(capture_type) &&
    is_safe_sentinel_primitive(match_type, opt) &&
    typeparam_bound_allows_any_type(typeparam_constraint(capture_type)) &&
    operand_has_ephemeral_same_typeparam(root_match_type, capture_type, opt))
    return CAPCHECK_PASS;

  // Any remaining non-ephemeral operand that is not disjoint from the capture
  // cannot satisfy a capture requiring an ephemeral operand.
  return CAPCHECK_FAIL;
}

// Checks the bound of an operand that is a type parameter, or a viewpoint on
// one. `whole` is the result for the operand itself, which didn't pass. Each
// value of the operand is a value of its bound, so the operand passes if the
// bound does. The check of the operand itself doesn't look at the types that it
// can be.
//
// box->A with A: (C iso | None) is a C tag or a None. In (A | C tag), the C tag
// takes the C tag, and A takes the None.
static capcheck_t bound_ephemeral_cap(pass_opt_t* opt, ast_t* match_type,
  ast_t* capture_type, ast_t* root_match_type, capcheck_t whole, bool is_as)
{
  bool limited = false;
  ast_t* bound = matchtype_bound(match_type, &limited, opt);

  if(bound == NULL)
    return capcheck_under(whole, limited);

  capcheck_t result = capture_ephemeral_cap(opt, bound, capture_type,
    root_match_type, is_as);
  ast_free_unattached(bound);
  return (result == CAPCHECK_FAIL) ? whole : result;
}

// Whether `type` is a nominal type or an intersection of nominal types.
static bool only_nominals(ast_t* type)
{
  if(ast_id(type) != TK_ISECTTYPE)
    return ast_id(type) == TK_NOMINAL;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(!only_nominals(child))
      return false;
  }

  return true;
}

// Checks an operand against each member of the bound of a type parameter that
// is captured. `whole` is the result for the whole types, which didn't pass. A
// value captured as a type parameter is a value of at least one member of its
// bound, so the pair passes if the operand passes with each member. The whole
// types can fail when no member does: one member can share a value with the
// operand while only another one needs an ephemeral operand.
//
// This doesn't compare the capabilities of a member that needs no ephemeral
// operand. The match check that runs before the ephemeral check does. It denies
// an A captured as B with [A: (Y val | Y ref), B: (A | X iso)], because a Y val
// could be captured as a Y ref. But it leaves a bound that allows any type to
// the type arguments: with [B: (#read | X iso)] and a Y val captured as B, B
// can be Y ref. Such a bound keeps `whole`.
static capcheck_t split_ephemeral_cap(pass_opt_t* opt, ast_t* match_type,
  ast_t* capture_type, capcheck_t whole, bool is_as)
{
  ast_t* param = viewpoint_right_end(capture_type);

  // The members of a type parameter can't be split again, so this ends.
  if(!only_nominals(match_type) || (ast_id(param) != TK_TYPEPARAMREF) ||
    typeparam_bound_allows_any_type(param))
    return whole;

  ast_t* captures;

  if(!split_type_members(capture_type, &captures, opt))
    return CAPCHECK_INDET;

  if(captures == NULL)
    return whole;

  capcheck_t acc = CAPCHECK_PASS;

  for(ast_t* capture = ast_child(captures);
    (capture != NULL) && (acc != CAPCHECK_FAIL);
    capture = ast_sibling(capture))
  {
    acc = capcheck_all(acc, capture_ephemeral_cap(opt, match_type, capture,
      match_type, is_as));
  }

  ast_free_unattached(captures);
  return acc;
}

// `root_match_type` is the operand, or the part of it that a nested check
// started from, such as a tuple element. `match_type` is that type, a union
// member of it after unfolding aliases, a type from the bound of a type
// parameter in it or, for a tuple, one combination of the types in its
// elements.
static capcheck_t operand_ephemeral_cap(pass_opt_t* opt, ast_t* match_type,
  ast_t* capture_type, ast_t* root_match_type, bool is_as)
{
  if(ast_id(match_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(match_type);

    if(unfolded == NULL)
      return CAPCHECK_FAIL;

    capcheck_t result = operand_ephemeral_cap(opt, unfolded, capture_type,
      root_match_type, is_as);
    ast_free_unattached(unfolded);
    return result;
  }

  if(ast_id(match_type) == TK_UNIONTYPE)
  {
    capcheck_t acc = CAPCHECK_PASS;

    for(ast_t* child = ast_child(match_type);
      (child != NULL) && (acc != CAPCHECK_FAIL); child = ast_sibling(child))
    {
      acc = capcheck_all(acc, operand_ephemeral_cap(opt, child, capture_type,
        root_match_type, is_as));
    }

    return acc;
  }

  // A proof that the operand and the capture can't overlap passes. Without
  // one, the capabilities decide, and a failure is definite only when the
  // check of whether they can overlap didn't stop before it decided.
  overlap_t overlap = match_types_overlap(match_type, capture_type, opt);

  if(overlap == OVERLAP_NO)
    return CAPCHECK_PASS;

  capcheck_t result = capcheck_under(operand_ephemeral_cap_overlapping(opt,
    match_type, capture_type, root_match_type, is_as),
    overlap == OVERLAP_INDETERMINATE);

  if(result == CAPCHECK_PASS)
    return result;

  result = bound_ephemeral_cap(opt, match_type, capture_type, root_match_type,
    result, is_as);

  if(result == CAPCHECK_PASS)
    return result;

  return split_ephemeral_cap(opt, match_type, capture_type, result, is_as);
}

typedef struct ephemeral_check_t
{
  ast_t* root_match_type;
  bool is_as;
} ephemeral_check_t;

static member_check_t check_ephemeral_member(ast_t* operand, ast_t* member,
  void* arg, pass_opt_t* opt)
{
  ephemeral_check_t* e = (ephemeral_check_t*)arg;

  switch(capture_ephemeral_cap(opt, operand, member, e->root_match_type,
    e->is_as))
  {
    case CAPCHECK_PASS: return MEMBER_PASS;
    case CAPCHECK_FAIL: return MEMBER_FAIL;
    case CAPCHECK_INDET: return MEMBER_INDET;
  }

  pony_assert(0);
  return MEMBER_FAIL;
}

// The limit on the combinations of element types that the capture check tries
// for one tuple.
#define MAX_CAPTURED_TUPLE_COMBINATIONS 256

// Checks each member of the operand, with its aliases of unions written out,
// against the union `captures`. A member of `captures` that fails for a type of
// the operand doesn't count if another member of `captures` that passes covers
// it (see matchtype_check_members): the value is then bound with what the
// covering member allows.
//
// A tuple is checked as a whole first. If it doesn't pass, each combination of
// the types in its elements is checked by itself, because different members of
// `captures` can cover the failing member for different combinations. A type
// parameter, or a viewpoint on one, that doesn't pass as a whole is checked by
// its bound (see bound_ephemeral_cap).
//
// The caller writes out the aliases of unions in `captures`. `root_match_type`
// is as operand_ephemeral_cap takes it. If `failed` isn't NULL, a failure sets
// it to a member of `captures` that doesn't pass and isn't covered.
static capcheck_t union_ephemeral_cap(pass_opt_t* opt, ast_t* match_type,
  ast_t* captures, ast_t* root_match_type, bool is_as, ast_t** failed)
{
  if(ast_id(match_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(match_type);

    if(unfolded == NULL)
      return CAPCHECK_FAIL;

    capcheck_t result = union_ephemeral_cap(opt, unfolded, captures,
      root_match_type, is_as, failed);
    ast_free_unattached(unfolded);
    return result;
  }

  if(ast_id(match_type) == TK_UNIONTYPE)
  {
    capcheck_t acc = CAPCHECK_PASS;

    for(ast_t* child = ast_child(match_type);
      (child != NULL) && (acc != CAPCHECK_FAIL); child = ast_sibling(child))
    {
      acc = capcheck_all(acc, union_ephemeral_cap(opt, child, captures,
        root_match_type, is_as, failed));
    }

    return acc;
  }

  ephemeral_check_t e = {root_match_type, is_as};
  member_check_t whole = matchtype_check_members(match_type, captures,
    check_ephemeral_member, &e, failed, opt);

  if(whole == MEMBER_PASS)
    return CAPCHECK_PASS;

  capcheck_t result = (whole == MEMBER_INDET) ? CAPCHECK_INDET : CAPCHECK_FAIL;

  if(ast_id(match_type) != TK_TUPLETYPE)
    return bound_ephemeral_cap(opt, match_type, captures, root_match_type,
      result, is_as);

  ast_t* tuples = expand_type_alternatives(match_type,
    MAX_CAPTURED_TUPLE_COMBINATIONS, opt);

  if(tuples == NULL)
    return CAPCHECK_INDET;

  // One combination has no unions left to split, so this ends.
  if(ast_childcount(tuples) > 1)
  {
    result = union_ephemeral_cap(opt, tuples, captures, root_match_type, is_as,
      failed);
  }

  ast_free_unattached(tuples);
  return result;
}

static capcheck_t capture_ephemeral_cap(pass_opt_t* opt,
  ast_t* match_type, ast_t* capture_type, ast_t* root_match_type,
  bool is_as)
{
  if(!capture_needs_ephemeral(capture_type, is_as, opt))
    return CAPCHECK_PASS;

  if(ast_id(capture_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(capture_type);

    if(unfolded == NULL)
      return CAPCHECK_FAIL;

    capcheck_t result = capture_ephemeral_cap(opt, match_type, unfolded,
      root_match_type, is_as);
    ast_free_unattached(unfolded);
    return result;
  }

  if(ast_id(capture_type) == TK_UNIONTYPE)
  {
    ast_t* flat = typealias_flatten(capture_type);
    capcheck_t result = union_ephemeral_cap(opt, match_type,
      (flat != NULL) ? flat : capture_type, root_match_type, is_as, NULL);
    ast_free_unattached(flat);
    return result;
  }

  return operand_ephemeral_cap(opt, match_type, capture_type, root_match_type,
    is_as);
}

// What makes an operand that capture_soundness_cap failed pass.
typedef enum
{
  // A consume of the operand, or of the values that it's made from.
  CAPFIX_CONSUME,
  // No consume does.
  CAPFIX_NONE,
  // Not known. The check stopped before it decided, or it depends on where an
  // iso! or a trn! comes from: an iso variable in a tuple has that type until
  // it is consumed, and a variable of that type keeps it when it is consumed.
  CAPFIX_UNKNOWN
} capfix_t;

static capcheck_t capture_soundness_cap(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type, ast_t* match_type, ast_t* match_expr, bool is_as,
  bool report, bool undecided);

// The result of capture_soundness_cap for the consumed operand.
static capcheck_t consumed_soundness_cap(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type, ast_t* match_type, bool is_as)
{
  ast_t* consumed = consume_type(match_type, TK_NONE, true, NULL, opt);

  if(consumed == NULL)
    return CAPCHECK_FAIL;

  capcheck_t result = capture_soundness_cap(opt, pattern, pattern_type,
    consumed, NULL, is_as, false, false);

  if(consumed != match_type)
    ast_free_unattached(consumed);

  return result;
}

static capfix_t capture_fix(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type, ast_t* match_type, bool is_as)
{
  capcheck_t result = consumed_soundness_cap(opt, pattern, pattern_type,
    match_type, is_as);

  if(result == CAPCHECK_PASS)
    return CAPFIX_CONSUME;

  if(result == CAPCHECK_INDET)
    return CAPFIX_UNKNOWN;

  ast_t* unaliased = consume_type(match_type, TK_ALIASED, true, NULL, opt);

  if(unaliased == NULL)
    return CAPFIX_NONE;

  result = consumed_soundness_cap(opt, pattern, pattern_type, unaliased,
    is_as);

  if(unaliased != match_type)
    ast_free_unattached(unaliased);

  return (result == CAPCHECK_FAIL) ? CAPFIX_NONE : CAPFIX_UNKNOWN;
}

static const char violates_caps[] =
  "this capture violates capabilities, because the match would need to "
  "differentiate by capability at runtime instead of matching on type alone";

// If `capture_type` is a union, names a member of it that needs an ephemeral
// operand and that no other member covers.
static void note_uncovered_member(errorframe_t* frame, ast_t* pattern,
  ast_t* capture_type, ast_t* match_type, bool is_as, pass_opt_t* opt)
{
  if(ast_id(capture_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(capture_type);

    if(unfolded != NULL)
      note_uncovered_member(frame, pattern, unfolded, match_type, is_as, opt);

    ast_free_unattached(unfolded);
    return;
  }

  if(ast_id(capture_type) != TK_UNIONTYPE)
    return;

  ast_t* flat = typealias_flatten(capture_type);
  ast_t* failed = NULL;

  if((union_ephemeral_cap(opt, match_type,
    (flat != NULL) ? flat : capture_type, match_type, is_as, &failed) ==
    CAPCHECK_FAIL) && (failed != NULL))
  {
    ast_error_frame(frame, pattern,
      "%s needs an ephemeral operand, and no other type in the union covers it",
      ast_print_type(failed, opt->strtab));
  }

  ast_free_unattached(flat);
}

// Reports a capture or `as` target that capture_ephemeral_cap failed. With
// CAPCHECK_INDET, the error says the capture may be unsound.
static void report_capture_unsound(pass_opt_t* opt, ast_t* pattern,
  ast_t* capture_type, ast_t* match_type, ast_t* match_expr, bool is_as,
  capfix_t fix, capcheck_t result)
{
  pony_assert(result != CAPCHECK_PASS);
  errorframe_t frame = NULL;

  if(result == CAPCHECK_INDET)
  {
    ast_error_frame(&frame, pattern,
      "this capture may be unsound: the check of whether the operand can "
      "match it stopped before it decided");
  } else if(fix == CAPFIX_NONE) {
    ast_error_frame(&frame, pattern, "%s", violates_caps);
  } else {
    ast_error_frame(&frame, pattern,
      "this capture is unsound: the capture type can grant capabilities "
      "that require an ephemeral match operand");
  }

  ast_error_frame(&frame, pattern, "capture type: %s",
    ast_print_type(capture_type, opt->strtab));
  ast_error_frame(&frame, match_expr, "match type: %s",
    ast_print_type(match_type, opt->strtab));

  if(result == CAPCHECK_INDET)
  {
    matchtype_note_stopped(&frame, pattern, STOPPED_MATCH, match_type,
      capture_type, opt);
  } else {
    note_uncovered_member(&frame, pattern, capture_type, match_type, is_as,
      opt);

    if(fix == CAPFIX_CONSUME)
    {
      ast_error_frame(&frame, pattern,
        "if you need to capture with this capability, consume the match "
        "expression or the values that can match this capture");
    }
  }

  errorframe_report(&frame, opt->check.errors);
}

// Fails each capture or `as` target in `pattern` that needs an ephemeral
// operand, and each value pattern whose eq() parameter does. `undecided` makes
// each failure CAPCHECK_INDET. Reports the failures when `report` is true.
static capcheck_t report_unsound_captures_cap(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type, ast_t* match_type, ast_t* match_expr, bool is_as,
  capfix_t fix, bool report, bool undecided)
{
  capcheck_t fail = capcheck_under(CAPCHECK_FAIL, undecided);

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      return CAPCHECK_PASS;

    case TK_MATCH_DONTCARE:
    case TK_MATCH_CAPTURE:
    {
      ast_t* capture_type = ast_type(pattern);

      if(!capture_needs_ephemeral(capture_type, is_as, opt))
        return CAPCHECK_PASS;

      if(report)
        report_capture_unsound(opt, pattern, capture_type, match_type,
          match_expr, is_as, fix, fail);

      return fail;
    }

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return report_unsound_captures_cap(opt, element, pattern_type,
          match_type, match_expr, is_as, fix, report, undecided);

      break;
    }

    case TK_TUPLE:
    {
      ast_t* first = ast_child(pattern);

      if(first == NULL)
        return CAPCHECK_PASS;

      if(ast_sibling(first) == NULL)
        return report_unsound_captures_cap(opt, first, pattern_type,
          match_type, match_expr, is_as, fix, report, undecided);

      ast_t* pt_child = ((pattern_type != NULL) &&
        (ast_id(pattern_type) == TK_TUPLETYPE)) ?
        ast_child(pattern_type) : NULL;
      capcheck_t acc = CAPCHECK_PASS;

      for(ast_t* child = first; child != NULL; child = ast_sibling(child))
      {
        acc = capcheck_all(acc, report_unsound_captures_cap(opt, child,
          pt_child, match_type, match_expr, is_as, fix, report, undecided));

        pt_child = (pt_child != NULL) ? ast_sibling(pt_child) : NULL;
      }

      return acc;
    }

    default:
      break;
  }

  // Value pattern (matched via eq()): check its parameter type.
  if((pattern_type != NULL) &&
    capture_needs_ephemeral(pattern_type, is_as, opt))
  {
    if(report)
      report_capture_unsound(opt, pattern, pattern_type, match_type,
        match_expr, is_as, fix, fail);

    return fail;
  }

  return CAPCHECK_PASS;
}

// Reject match captures, typed don't-care captures, `as` targets, and value
// patterns whose eq() parameter requires an ephemeral operand when the operand
// (or a matching member) is not ephemeral. Covers viewpoint-adapted, generic,
// and explicit ephemeral patterns that pass is_matchtype_with_consumed_pattern
// (for `match`) or is_matchtype (for `as`).
//
// Reports each failure when `report` is true. `undecided` is set when a check
// of whether two types can share a value stopped before it decided at a place
// where a proof would have exempted this call. A failure is then
// CAPCHECK_INDET and is reported as one that may be unsound.
static capcheck_t capture_soundness_cap(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type, ast_t* match_type, ast_t* match_expr, bool is_as,
  bool report, bool undecided)
{
  // Unfold a top-level type alias in `match_type` so tuple patterns inspect
  // the underlying union, tuple, or intersection type and diagnostics print
  // the unfolded form.
  if(ast_id(match_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(match_type);

    if(unfolded != NULL)
    {
      capcheck_t result = capture_soundness_cap(opt, pattern, pattern_type,
        unfolded, match_expr, is_as, report, undecided);
      ast_free_unattached(unfolded);
      return result;
    }
  }

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      return CAPCHECK_PASS;

    case TK_MATCH_DONTCARE:
    case TK_MATCH_CAPTURE:
    {
      ast_t* capture_type = ast_type(pattern);
      capcheck_t r = capcheck_under(capture_ephemeral_cap(opt, match_type,
        capture_type, match_type, is_as), undecided);

      if((r != CAPCHECK_PASS) && report)
        report_capture_unsound(opt, pattern, capture_type, match_type,
          match_expr, is_as, (r == CAPCHECK_FAIL) ? capture_fix(opt, pattern,
          pattern_type, match_type, is_as) : CAPFIX_UNKNOWN, r);

      return r;
    }

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return capture_soundness_cap(opt, element, pattern_type, match_type,
          match_expr, is_as, report, undecided);

      break;
    }

    case TK_TUPLE:
    {
      ast_t* first = ast_child(pattern);

      if(first == NULL)
        return CAPCHECK_PASS;

      if(ast_sibling(first) == NULL)
        return capture_soundness_cap(opt, first, pattern_type, match_type,
          match_expr, is_as, report, undecided);

      // A proof that the whole pattern can't overlap the operand exempts the
      // whole call.
      if(pattern_type != NULL)
      {
        overlap_t overlap = match_types_overlap(match_type, pattern_type,
          opt);

        if(overlap == OVERLAP_NO)
          return CAPCHECK_PASS;

        if(overlap == OVERLAP_INDETERMINATE)
          undecided = true;
      }

      if(ast_id(match_type) == TK_UNIONTYPE)
      {
        // The arms are checked without reports first, up to the first
        // definite failure, so that an arm whose failure isn't definite can't
        // hide a definite failure of a later arm.
        capcheck_t acc = CAPCHECK_PASS;
        ast_t* first_fail = NULL;
        ast_t* first_indet = NULL;

        for(ast_t* arm = ast_child(match_type);
          (arm != NULL) && (first_fail == NULL); arm = ast_sibling(arm))
        {
          capcheck_t r = capture_soundness_cap(opt, pattern, pattern_type,
            arm, match_expr, is_as, false, undecided);
          acc = capcheck_all(acc, r);

          if(r == CAPCHECK_FAIL)
            first_fail = arm;
          else if((r == CAPCHECK_INDET) && (first_indet == NULL))
            first_indet = arm;
        }

        if(report)
        {
          ast_t* blamed = (first_fail != NULL) ? first_fail : first_indet;

          // The error for an arm that passes once it's consumed says to
          // consume the operand. That's wrong if it doesn't help another arm.
          for(ast_t* arm = first_fail; arm != NULL; arm = ast_sibling(arm))
          {
            if((capture_soundness_cap(opt, pattern, pattern_type, arm,
              match_expr, is_as, false, undecided) == CAPCHECK_FAIL) &&
              (capture_fix(opt, pattern, pattern_type, arm, is_as) !=
              CAPFIX_CONSUME))
            {
              blamed = arm;
              break;
            }
          }

          if(blamed != NULL)
            capture_soundness_cap(opt, pattern, pattern_type, blamed,
              match_expr, is_as, true, undecided);
        }

        return acc;
      }

      ast_t* pt_child = ((pattern_type != NULL) &&
        (ast_id(pattern_type) == TK_TUPLETYPE)) ?
        ast_child(pattern_type) : NULL;

      if(ast_id(match_type) == TK_TUPLETYPE)
      {
        if(ast_childcount(match_type) != ast_childcount(pattern))
          return CAPCHECK_PASS;

        ast_t* pattern_child = first;
        ast_t* type_child = ast_child(match_type);
        capcheck_t acc = CAPCHECK_PASS;
        bool earlier = undecided;

        while((pattern_child != NULL) && (type_child != NULL))
        {
          capcheck_t r = capture_soundness_cap(opt, pattern_child, pt_child,
            type_child, match_expr, is_as, report, earlier);
          acc = capcheck_all(acc, r);

          overlap_t overlap = (pt_child != NULL) ?
            match_earlier_element_overlap(type_child, pt_child, opt) :
            OVERLAP_MAYBE;

          if(exempts_later(r, overlap, &earlier))
            break;

          pattern_child = ast_sibling(pattern_child);
          pt_child = (pt_child != NULL) ? ast_sibling(pt_child) : NULL;
          type_child = ast_sibling(type_child);
        }

        return acc;
      }

      if(ast_id(match_type) == TK_ISECTTYPE)
      {
        size_t arity = ast_childcount(pattern);
        ast_t* pattern_child = first;
        size_t idx = 0;
        capcheck_t acc = CAPCHECK_PASS;
        bool earlier = undecided;

        while(pattern_child != NULL)
        {
          bool disjoint = false;
          bool has_non_eph = false;
          bool failed = false;
          ast_t* proj = project_isect_tuple_elem(opt, match_type, arity, idx, 0,
            &disjoint, &has_non_eph, &failed);

          if(disjoint)
          {
            ast_free_unattached(proj);
            return acc;
          }

          bool stop_after = false;

          if(failed)
          {
            acc = capcheck_all(acc, report_unsound_captures_cap(opt,
              pattern_child, pt_child, match_type, match_expr, is_as,
              report ? capture_fix(opt, pattern, pattern_type, match_type,
              is_as) : CAPFIX_UNKNOWN, report, earlier));
          } else if(proj == NULL) {
            if(type_is_ephemeral(match_type, opt))
              return acc;

            acc = capcheck_all(acc, report_unsound_captures_cap(opt,
              pattern_child, pt_child, match_type, match_expr, is_as,
              report ? capture_fix(opt, pattern, pattern_type, match_type,
              is_as) : CAPFIX_UNKNOWN, report, earlier));
          } else if(has_non_eph) {
            // This test comes before this position's own check, so a proof
            // exempts this position too, and a stop leaves its failure
            // undecided too.
            overlap_t overlap = (pt_child != NULL) ?
              match_types_overlap(proj, pt_child, opt) : OVERLAP_MAYBE;
            stop_after = exempts_later(CAPCHECK_PASS, overlap, &earlier);

            if(!stop_after)
            {
              acc = capcheck_all(acc, report_unsound_captures_cap(opt,
                pattern_child, pt_child, match_type, match_expr, is_as,
                report ? capture_fix(opt, pattern, pattern_type, match_type,
                is_as) : CAPFIX_UNKNOWN, report, earlier));
            }
          } else {
            capcheck_t r = capture_soundness_cap(opt, pattern_child, pt_child,
              proj, match_expr, is_as, report, earlier);
            acc = capcheck_all(acc, r);

            overlap_t overlap = (pt_child != NULL) ?
              match_types_overlap(proj, pt_child, opt) : OVERLAP_MAYBE;
            stop_after = exempts_later(r, overlap, &earlier);
          }

          ast_free_unattached(proj);

          if(stop_after)
            break;

          pattern_child = ast_sibling(pattern_child);
          pt_child = (pt_child != NULL) ? ast_sibling(pt_child) : NULL;
          idx++;
        }

        return acc;
      }

      ast_t* pattern_child = first;
      capcheck_t acc = CAPCHECK_PASS;

      while(pattern_child != NULL)
      {
        acc = capcheck_all(acc, capture_soundness_cap(opt, pattern_child,
          pt_child, match_type, match_expr, is_as, report, undecided));

        pattern_child = ast_sibling(pattern_child);
        pt_child = (pt_child != NULL) ? ast_sibling(pt_child) : NULL;
      }

      return acc;
    }

    default:
      break;
  }

  // Value pattern (matched via eq()): check its parameter type.
  if(pattern_type == NULL)
    return CAPCHECK_PASS;

  capcheck_t r = capcheck_under(capture_ephemeral_cap(opt, match_type,
    pattern_type, match_type, is_as), undecided);

  if((r != CAPCHECK_PASS) && report)
    report_capture_unsound(opt, pattern, pattern_type, match_type, match_expr,
      is_as, (r == CAPCHECK_FAIL) ? capture_fix(opt, pattern, pattern_type,
      match_type, is_as) : CAPFIX_UNKNOWN, r);

  return r;
}

// Whether every element of the tuple type is a concrete type: a class, an
// actor, a primitive, a struct, or a tuple of such types.
static bool tuple_is_concrete(ast_t* tuple)
{
  for(ast_t* child = ast_child(tuple); child != NULL;
    child = ast_sibling(child))
  {
    switch(ast_id(child))
    {
      case TK_TUPLETYPE:
        if(!tuple_is_concrete(child))
          return false;

        break;

      case TK_TYPEALIASREF:
      case TK_ARROW:
      {
        // An alias means its body, and a viewpoint doesn't change what kind
        // of type its right side is. Look at them as a one-element tuple.
        ast_t* inner = (ast_id(child) == TK_ARROW) ?
          ast_dup(ast_childidx(child, 1)) : typealias_unfold(child);

        if(inner == NULL)
          return false;

        ast_t* wrapper = ast_from(child, TK_TUPLETYPE);
        ast_append(wrapper, inner);
        bool concrete = tuple_is_concrete(wrapper);
        ast_free_unattached(wrapper);

        if(!concrete)
          return false;

        break;
      }

      case TK_NOMINAL:
        switch(ast_id((ast_t*)ast_data(child)))
        {
          case TK_CLASS:
          case TK_ACTOR:
          case TK_PRIMITIVE:
          case TK_STRUCT:
            break;

          default:
            return false;
        }

        break;

      default:
        return false;
    }
  }

  return true;
}

// Whether a type parameter is an element of a tuple in `type`, or `type`
// itself. A type argument of a nominal type doesn't count: it doesn't change
// the layout of a value of that type.
static bool has_typeparam_element(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_typeparam_element(child))
          return true;
      }

      return false;

    case TK_ARROW:
      return has_typeparam_element(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = has_typeparam_element(unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    default:
      return false;
  }
}

// Whether `type` holds a type parameter or `this`, in a type argument too.
static bool depends_on_context(ast_t* type)
{
  return type_has_typeparamref(type) || type_contains_thistype(type);
}

// Whether a pattern can bind the tuple type `tuple` of the match type as
// `bind_type`, the type of the capture or of the eq parameter at `pattern`.
// When it can't, reports an error if `report` is true.
static bool check_tuple_binding(pass_opt_t* opt, ast_t* pattern,
  ast_t* bind_type, ast_t* tuple, ast_t* match_expr, bool report)
{
  // When either type depends on a type parameter or `this`, the type arguments
  // or the receiver decide whether the layouts agree. Code generation then
  // converts the tuple where they don't (see static_capture in
  // codegen/genmatch.c). An alias holds a type parameter or `this` only through
  // its type arguments, so its body, which can be recursive, isn't searched.
  if((bind_type == NULL) || is_typecheck_error(bind_type) ||
    (tuple_is_concrete(tuple) &&
      (depends_on_context(tuple) || depends_on_context(bind_type))) ||
    (is_matchtype(tuple, bind_type, NULL, opt) == MATCHTYPE_REJECT))
    return true;

  // The subtype test accepts a type parameter in `bind_type` through its
  // constraint, but a type argument can make the layouts differ.
  if(!has_typeparam_element(bind_type) &&
    is_subtype_ignore_cap(tuple, bind_type, NULL, opt))
    return true;

  if(!report)
    return false;

  errorframe_t frame = NULL;
  ast_error_frame(&frame, pattern,
    "the compiler can't yet match a whole tuple against a type that it isn't "
    "a subtype of%s; match the tuple's elements",
    (depends_on_context(tuple) || depends_on_context(bind_type)) ?
      " for every type argument or receiver" : "");
  ast_error_frame(&frame, pattern, "type to match: %s",
    ast_print_type(bind_type, opt->strtab));
  ast_error_frame(&frame, match_expr, "tuple type in the match type: %s",
    ast_print_type(tuple, opt->strtab));
  errorframe_report(&frame, opt->check.errors);
  return false;
}

// A tuple can match a pattern's type through its elements without being a
// subtype of it: for example, a tuple of unions against a union of tuples, or
// against a narrower tuple. Reject a capture, a typed don't-care or a value
// pattern that would bind such a tuple (ponylang/ponyc#7775). If only a type
// argument supplies the tuple's type, there's no error here, and code
// generation converts the tuple. `type` is the match type, or the part of it
// that `pattern` is matched against. Reports only if `report` is true.
static bool check_capture_tuple_layout(pass_opt_t* opt, ast_t* pattern,
  ast_t* type, ast_t* match_expr, bool report)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool r = check_capture_tuple_layout(opt, pattern, unfolded, match_expr,
        report);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        // One report for a pattern is enough.
        if(!check_capture_tuple_layout(opt, pattern, child, match_expr,
          report))
          return false;
      }

      return true;
    }

    case TK_ARROW:
      return check_capture_tuple_layout(opt, pattern, ast_childidx(type, 1),
        match_expr, report);

    case TK_TUPLETYPE:
      break;

    default:
      return true;
  }

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      return true;

    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      return check_tuple_binding(opt, pattern, ast_type(pattern), type,
        match_expr, report);

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return check_capture_tuple_layout(opt, element, type, match_expr,
          report);

      break;
    }

    case TK_TUPLE:
    {
      if(ast_childcount(pattern) != ast_childcount(type))
        return true;

      ast_t* pattern_child = ast_child(pattern);
      ast_t* type_child = ast_child(type);
      bool ok = true;

      while(pattern_child != NULL)
      {
        if(!check_capture_tuple_layout(opt, pattern_child, type_child,
          match_expr, report))
          ok = false;

        pattern_child = ast_sibling(pattern_child);
        type_child = ast_sibling(type_child);
      }

      return ok;
    }

    default: {}
  }

  // A value pattern binds the value as the parameter of its eq.
  ast_t* param_type = make_pattern_type(opt, pattern, false);

  if(param_type == NULL)
    return true;

  bool r = check_tuple_binding(opt, pattern, param_type, type, match_expr,
    report);
  ast_free_unattached(param_type);
  return r;
}

static bool check_noalloc_value_pattern(ast_t* pattern, void* arg)
{
  return check_noalloc_eq((pass_opt_t*)arg, pattern);
}

// Checks the type of a match operand against the type of a pattern, or for an
// `as`, against the type it converts to.
static matchtype_t check_operand(pass_opt_t* opt, ast_t* match_type,
  ast_t* pattern_type, bool is_as, errorframe_t* errorf)
{
  return is_as ? is_matchtype(match_type, pattern_type, errorf, opt) :
    is_matchtype_with_consumed_pattern(match_type, pattern_type, errorf, opt);
}

// Whether `pattern` accepts the operand `match_expr` if it's consumed.
static bool accepts_consumed_operand(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type, ast_t* match_expr, bool is_as)
{
  ast_t* consumed = consumed_value_type(opt, match_expr, NULL);

  if(consumed == NULL)
    return false;

  bool ok = (check_operand(opt, consumed, pattern_type, is_as, NULL) ==
    MATCHTYPE_ACCEPT) && (capture_soundness_cap(opt, pattern, pattern_type,
    consumed, NULL, is_as, false, false) == CAPCHECK_PASS) &&
    check_capture_tuple_layout(opt, pattern, consumed, match_expr, false);
  ast_free_unattached(consumed);
  return ok;
}

bool expr_case(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(opt != NULL);
  pony_assert(ast_id(ast) == TK_CASE);
  AST_GET_CHILDREN(ast, pattern, guard, body);

  if((ast_id(pattern) == TK_NONE) && (ast_id(guard) == TK_NONE))
  {
    ast_error(opt->check.errors, ast,
      "can't have a case with no conditions, use an else clause");
    return false;
  }

  if((ast_id(pattern) == TK_DONTCAREREF))
  {
    ast_error(opt->check.errors, pattern,
      "can't have a case with `_` only, use an else clause");
    return false;
  }

  ast_t* cases = ast_parent(ast);
  ast_t* match = ast_parent(cases);
  ast_t* match_expr = ast_child(match);
  ast_t* match_type = ast_type(match_expr);

  // If the match operand jumps away (no value), the match is invalid and
  // expr_match reports it once. Skip this case rather than reporting here too,
  // which would duplicate the error once per case.
  if(ast_checkflag(match_expr, AST_FLAG_JUMPS_AWAY))
    return true;

  if(is_typecheck_error(match_type))
    return false;

  // expr_match reports a literal operand once.
  if(is_type_literal(match_type))
    return true;

  if(!coerce_literals(&pattern, match_type, opt))
    return false;

  ast_t* pattern_type = make_pattern_type(opt, pattern, false);

  if(pattern_type == NULL)
    return false;

  ast_settype(ast, pattern_type);
  set_pattern_this_type(opt, ast, pattern);

  bool ok = true;
  bool is_as = ast_has_annotation(match, SYNTHETIC_AS_MATCH_ANNOTATION,
    opt->strtab);

  errorframe_t info = NULL;
  matchtype_t match_res = check_operand(opt, match_type, pattern_type, is_as,
    &info);

  switch(match_res)
  {
    case MATCHTYPE_ACCEPT:
      if(capture_soundness_cap(opt, pattern, pattern_type, match_type,
        match_expr, is_as, true, false) != CAPCHECK_PASS)
        ok = false;

      if(!check_capture_tuple_layout(opt, pattern, match_type, match_expr,
        true))
        ok = false;

      break;

    case MATCHTYPE_REJECT:
    case MATCHTYPE_DENY_EPH:
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, pattern, "this pattern can never match");
      ast_error_frame(&frame, match_type, "match type: %s",
        ast_print_type(match_type, opt->strtab));
      ast_error_frame(&frame, pattern, "pattern type: %s",
        ast_print_type(pattern_type, opt->strtab));

      if(match_res == MATCHTYPE_DENY_EPH)
        note_star_typeparam(&frame, pattern, pattern_type);

      viewpoint_binding_note(&frame, pattern, pattern_type, opt);
      errorframe_append(&frame, &info);
      errorframe_report(&frame, opt->check.errors);

      ok = false;
      break;
    }

    case MATCHTYPE_DENY_CAP:
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, pattern, "%s", violates_caps);
      ast_error_frame(&frame, match_type, "the match type allows for more "
        "than one possibility with the same type as pattern type, but "
        "different capabilities. match type: %s",
        ast_print_type(match_type, opt->strtab));
      ast_error_frame(&frame, pattern, "pattern type: %s",
        ast_print_type(pattern_type, opt->strtab));

      if(accepts_consumed_operand(opt, pattern, pattern_type, match_expr,
        is_as))
        ast_error_frame(&info, match_expr, EPHEMERAL_CAP_HINT);

      add_maybe_consumed_notes(opt, &frame, &info, match_expr);
      errorframe_append(&frame, &info);
      ast_error_frame(&frame, match_expr,
        "the match expression with the inadequate capability is here");
      errorframe_report(&frame, opt->check.errors);

      ok = false;
      break;
    }
  }

  if(ok && !visit_value_patterns(pattern, check_noalloc_value_pattern, opt))
    ok = false;

  if(ast_id(guard) != TK_NONE)
  {
    if(jumps_away_no_value(opt, guard, "a match guard"))
    {
      ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
      return false;
    }

    ast_t* guard_type = ast_type(guard);

    if(is_typecheck_error(guard_type))
    {
      ok = false;
    } else if(!is_bool_value(guard_type)) {
      ast_error(opt->check.errors, guard,
        "guard must be a boolean expression");
      ok = false;
    }
  }

  // A case that failed these checks gets an error type, so checks of the
  // whole match don't report on top of its error. A case that failed earlier
  // has no type.
  if(!ok)
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));

  return ok;
}

bool expr_match_capture(ast_t* ast)
{
  pony_assert(ast != NULL);

  AST_GET_CHILDREN(ast, id, type);

  if(is_name_dontcare(ast_name(id)))
    ast_setid(ast, TK_MATCH_DONTCARE);

  pony_assert(type != NULL);

  // Capture type is as specified.
  set_local_type(ast, type);
  return true;
}

bool match_has_else_path(ast_t* match)
{
  pony_assert(ast_id(match) == TK_MATCH);
  pony_assert((pass_id)ast_checkflag(match, AST_FLAG_PASS_MASK) >= PASS_EXPR);
  return ast_id(ast_childidx(match, 2)) != TK_NONE;
}

static bool match_query_type_ok(ast_t* type, bool allow_dontcare)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      return true;

    case TK_DONTCARETYPE:
      return allow_dontcare;

    case TK_ARROW:
      return match_query_type_ok(ast_childidx(type, 1), allow_dontcare);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      if(child == NULL)
        return false;

      for(; child != NULL; child = ast_sibling(child))
      {
        if(!match_query_type_ok(child, allow_dontcare))
          return false;
      }

      return true;
    }

    default:
      return false;
  }
}

bool match_is_exhaustive_query(pass_opt_t* opt, ast_t* match)
{
  if(ast_id(match) != TK_MATCH)
    return false;

  AST_GET_CHILDREN(match, expr, cases, else_clause);

  if((ast_id(else_clause) != TK_NONE) || (ast_id(cases) != TK_CASES))
    return false;

  if(((pass_id)ast_checkflag(expr, AST_FLAG_PASS_MASK) < PASS_EXPR) ||
    ast_checkflag(expr, AST_FLAG_JUMPS_AWAY))
    return false;

  ast_t* expr_type = ast_type(expr);

  if(!match_query_type_ok(expr_type, false) ||
    is_directly_bare(expr_type, opt))
    return false;

  for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
  {
    AST_GET_CHILDREN(c, case_expr, guard, case_body);
    (void)case_body;

    if((ast_id(case_expr) == TK_NONE) && (ast_id(guard) == TK_NONE))
      return false;

    if(ast_id(case_expr) == TK_DONTCAREREF)
      return false;

    if(ast_id(guard) != TK_NONE)
      continue;

    pony_assert(ast_id(case_expr) != TK_NONE);

    if(((pass_id)ast_checkflag(case_expr, AST_FLAG_PASS_MASK) < PASS_EXPR) ||
      ast_checkflag(case_expr, AST_FLAG_JUMPS_AWAY))
      return false;

    if(!case_expr_matches_type_alone(opt, case_expr))
      continue;

    ast_t* case_type = ast_type(case_expr);

    if(!match_query_type_ok(case_type, true) ||
      is_directly_bare(case_type, opt))
      return false;
  }

  return is_match_exhaustive(opt, expr_type, cases) != NULL;
}
