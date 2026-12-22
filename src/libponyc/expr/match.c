#include "match.h"
#include "matchfallthrough.h"
#include "literal.h"
#include "../type/subtype.h"
#include "../type/assemble.h"
#include "../type/matchtype.h"
#include "../type/alias.h"
#include "../type/lookup.h"
#include "../type/cap.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../ast/astbuild.h"
#include "../ast/stringtab.h"
#include "../ast/id.h"
#include "../expr/control.h"
#include "../expr/reference.h"
#include "../pass/expr.h"
#include "../pass/traits.h"
#include "../pass/pass.h"
#include "ponyassert.h"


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

bool case_expr_matches_type_alone(pass_opt_t* opt, ast_t* case_expr)
{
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
      for(ast_t* e = ast_child(case_expr); e != NULL; e = ast_sibling(e))
        if(!case_expr_matches_type_alone(opt, e))
          return false;
      return true;

    default: {}
  }

  // For all other case expression forms, we're matching on structural equality,
  // which can only be supported for primitives that use the default eq method,
  // and are not "special" builtin primitives that can have more than one
  // distinct value (machine words).
  // A value expression pattern that meets these conditions may be treated as
  // matching on type alone, because the value is a singleton for that type
  // and the result of the eq method will always be true if the type matches.

  ast_t* type = ast_type(case_expr);

  if(is_typecheck_error(type))
    return false;

  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || (ast_id(def) != TK_PRIMITIVE) || is_machine_word(type))
    return false;

  ast_t* eq_def = ast_get(def, stringtab(opt->strtab, "eq"), NULL);

  // Not every primitive has an eq function, and the lookup also searches the
  // scopes around the primitive.
  if(eq_def == NULL)
    return false;

  if(ast_id(eq_def) == TK_METHODGROUP)
    eq_def = ast_child(eq_def);

  if(ast_id(eq_def) != TK_FUN)
    return false;

  // A provided eq has its body where it is written until the expr pass ends.
  if(ast_id(ast_childidx(eq_def, 7)) == TK_NONE)
  {
    ast_t* source = provided_source(eq_def, opt);

    if(source == NULL)
      return false;

    eq_def = source;
  }

  ast_t* eq_params = ast_childidx(eq_def, 3);
  pony_assert(ast_id(eq_params) == TK_PARAMS);
  pony_assert(ast_childcount(eq_params) == 1);

  ast_t* eq_body = ast_childidx(eq_def, 7);
  pony_assert(ast_id(eq_body) == TK_SEQ);

  // Expect to see a body containing the following AST:
  //   (is (this) (paramref (id that)))
  // where `that` is the name of the first parameter.
  if((ast_childcount(eq_body) != 1) ||
    (ast_id(ast_child(eq_body)) != TK_IS) ||
    (ast_id(ast_child(ast_child(eq_body))) != TK_THIS) ||
    (ast_id(ast_childidx(ast_child(eq_body), 1)) != TK_PARAMREF))
    return false;

  const char* that_param_name =
    ast_name(ast_child(ast_childidx(ast_child(eq_body), 1)));

  if(ast_name(ast_child(ast_child(eq_params))) != that_param_name)
    return false;

  return true;
}

static ast_t* make_bool_singleton_type(ast_t* bool_type, token_id id)
{
  ast_t* node = ast_from(bool_type, id);
  if(is_bool(bool_type))
    ast_setdata(node, ast_data(bool_type));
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
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return ast_dup(type);
      ast_t* result = expand_bool_in_type(unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return ast_dup(type);
  }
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

// Expand a type by distributing tuples over unions into a union of tuples.
// Returns a TK_UNIONTYPE containing all expanded alternatives, or NULL if
// the expansion would exceed max_alternatives.
//
// For TK_UNIONTYPE: collects alternatives from all members.
// For TK_TUPLETYPE: computes the cross-product of each element's alternatives.
// For TK_TYPEALIASREF: unfolds the alias and recurses.
// For anything else: returns a 1-element union containing a copy of the type.
static ast_t* expand_type_alternatives(ast_t* type, size_t max_alternatives)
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
        ast_t* child_alts = expand_type_alternatives(child, max_alternatives);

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

        if(ast_childcount(result) > max_alternatives)
        {
          ast_free_unattached(result);
          return NULL;
        }
      }

      return result;
    }

    case TK_TUPLETYPE:
    {
      // Start with a single empty tuple.
      ast_t* result = ast_from(type, TK_UNIONTYPE);
      ast_append(result, ast_from(type, TK_TUPLETYPE));

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* child_alts = expand_type_alternatives(child, max_alternatives);

        if(child_alts == NULL)
        {
          ast_free_unattached(result);
          return NULL;
        }

        ast_t* new_result = ast_from(type, TK_UNIONTYPE);

        for(ast_t* partial = ast_child(result);
          partial != NULL;
          partial = ast_sibling(partial))
        {
          for(ast_t* alt = ast_child(child_alts);
            alt != NULL;
            alt = ast_sibling(alt))
          {
            ast_t* new_tuple = ast_dup(partial);
            ast_append(new_tuple, ast_dup(alt));
            ast_append(new_result, new_tuple);
          }
        }

        ast_free_unattached(result);
        ast_free_unattached(child_alts);
        result = new_result;

        if(ast_childcount(result) > max_alternatives)
        {
          ast_free_unattached(result);
          return NULL;
        }
      }

      return result;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
      {
        ast_t* result = ast_from(type, TK_UNIONTYPE);
        ast_append(result, ast_dup(type));
        return result;
      }

      ast_t* result = expand_type_alternatives(unfolded, max_alternatives);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
    {
      ast_t* result = ast_from(type, TK_UNIONTYPE);
      ast_append(result, ast_dup(type));
      return result;
    }
  }
}

// Whether the cases cover type. Subtyping doesn't distribute a tuple over the
// unions in its elements, but a match covers a tuple of unions when its cases
// cover each combination of the element types' members.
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
      break;

    default:
      return false;
  }

  ast_t* alternatives = expand_type_alternatives(type, 256);

  if(alternatives == NULL)
    return false;

  bool covered = ast_childcount(alternatives) > 1;

  for(ast_t* alt = ast_child(alternatives); covered && (alt != NULL);
    alt = ast_sibling(alt))
  {
    covered = is_subtype(alt, cases_type, NULL, opt);
  }

  ast_free_unattached(alternatives);
  return covered;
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
  bool seen_true = false;
  bool seen_false = false;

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
    // Only cases with no guard clause can count toward exhaustive match,
    // because the truth of a guard clause can't be statically evaluated.
    // So, for the purposes of exhaustive match, we ignore those cases.
    if(ast_id(guard) != TK_NONE)
      continue;

    // Track Bool literal patterns separately. expand_bool_in_type expands
    // Bool nominals to (True | False), but viewpoint-adapted Bool (e.g.
    // this->T where T: Bool val) reaches us as TK_ARROW or TK_TYPEPARAMREF
    // and isn't expanded. The seen_true/seen_false fallback below covers
    // those cases by adding Bool nominal to the cases union and rechecking.
    {
      switch(ast_id(pattern_value(case_expr)))
      {
        case TK_TRUE: seen_true = true; break;
        case TK_FALSE: seen_false = true; break;
        default: {}
      }
    }

    // Only cases that match on type alone can count toward exhaustive match,
    // because matches on structural equality can't be statically evaluated.
    // So, for the purposes of exhaustive match, we ignore those cases.
    if(!case_expr_matches_type_alone(opt, case_expr))
      continue;

    // Substitute Bool singletons for any Bool literals in the case type,
    // then expand any remaining Bool nominals to match the expanded
    // discriminee, and add the result to our running union.
    ast_t* substituted_type =
      substitute_bool_singleton_type(case_expr, case_type);
    ast_t* effective_type = expand_bool_in_type(substituted_type);
    ast_free_unattached(substituted_type);
    ast_add(cases_union_type, effective_type);

    if(cases_cover(expanded_expr_type, cases_union_type, opt))
    {
      result = c;
      break;
    }
  }

  // Fallback: if the cases include both `true` and `false` literals (without
  // guards) and the cover check on the expanded type did not declare the match
  // exhaustive, add Bool nominal to the cases union and recheck against the
  // original expr_type. This catches discriminees where the Bool nominal is
  // hidden behind a viewpoint adapter or a typeparamref constraint, which
  // expand_bool_in_type cannot rewrite directly.
  if(result == NULL && seen_true && seen_false)
  {
    ast_t* bool_type = type_builtin(opt, cases, "Bool");
    ast_add(cases_union_type, bool_type);

    if(cases_cover(expr_type, cases_union_type, opt))
      result = ast_childlast(cases);
  }

  ast_free_unattached(expanded_expr_type);
  ast_free_unattached(cases_union_type);
  return result;
}


bool expr_match(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_MATCH);
  AST_GET_CHILDREN(ast, expr, cases, else_clause);

  if(jumps_away_no_value(opt, expr, "a match operand"))
    return false;

  // A literal match expression should have been caught by the cases, but check
  // again to avoid an assert if we've missed a case
  ast_t* expr_type = ast_type(expr);

  if(is_typecheck_error(expr_type))
    return false;

  if(is_type_literal(expr_type))
  {
    ast_error(opt->check.errors, expr,
      "cannot infer type for literal match expression");
    return false;
  }

  if(is_bare(expr_type, opt))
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

  if((type == NULL) && (ast_id(ast_parent(ast)) == TK_SEQ) &&
    (ast_sibling(ast) != NULL))
  {
    if(!is_trailing_none_ref(ast_sibling(ast)))
    {
      ast_error(opt->check.errors, ast_sibling(ast), "unreachable code");
      return false;
    }
  }

  if(!check_match_fallthrough(opt, ast))
  {
    ast_free_unattached(type);
    return false;
  }

  ast_settype(ast, type);
  literal_unify_control(ast, opt);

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
      ast_t* prev_type = type;
      type = control_type_add_branch(opt, type, body);

      // control_type_add_branch may return prev_type, a parented alias,
      // or a freshly-built tree. Free any previous accumulator it did
      // not return as-is: ast_free_unattached is a no-op on parented
      // aliases and on NULL.
      if(type != prev_type)
        ast_free_unattached(prev_type);
    }

    the_case = ast_sibling(the_case);
  }

  ast_settype(ast, type);
  return true;
}

static ast_t* make_pattern_type(pass_opt_t* opt, ast_t* pattern)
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

  if(is_bare(pattern_type, opt))
  {
    ast_error(opt->check.errors, pattern,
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
        return make_pattern_type(opt, pattern_child);

      // Check every element pairwise.
      ast_t* tuple_type = ast_from(pattern, TK_TUPLETYPE);
      bool ok = true;

      while(pattern_child != NULL)
      {
        ast_t* child_type = make_pattern_type(opt, pattern_child);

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
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return make_pattern_type(opt, element);

      // Treat this like other nodes.
      break;
    }

    default:
      break;
  }

  // Structural equality, pattern.eq(match).
  deferred_reification_t* fun = lookup_call(opt, pattern, pattern_type,
    stringtab(opt->strtab, "eq"), NULL, true, false);

  if(fun == NULL)
  {
    // A pattern type that has eq but gave NULL has reported why.
    if(!lookup_has_member(pattern_type, stringtab(opt->strtab, "eq")))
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

  ast_t* r_fun = deferred_reify_method_def(fun, fun->ast, opt);

  AST_GET_CHILDREN(r_fun, cap, id, typeparams, params, result, guard, partial);
  bool ok = true;

  if(ast_id(typeparams) != TK_NONE)
  {
    ast_error(opt->check.errors, pattern,
      "polymorphic eq not supported in pattern matching");
    ok = false;
  }

  if(!is_bool(result))
  {
    ast_error(opt->check.errors, pattern,
      "eq must return Bool when pattern matching");
    ok = false;
  }

  if(ast_id(partial) != TK_NONE)
  {
    ast_error(opt->check.errors, pattern,
      "eq cannot be partial when pattern matching");
    ok = false;
  }

  ast_t* r_type = convert_cap_and_ephemeral(pattern_type, ast_id(cap),
    TK_EPHEMERAL, CAPENTRY_NEED, pattern);
  errorframe_t info = NULL;

  if(!is_subtype(pattern_type, r_type, &info, opt))
  {
    errorframe_t frame = NULL;
    ast_error_frame(&frame, pattern, "eq cannot be called on this pattern");
    errorframe_append(&frame, &info);
    errorframe_report(&frame, opt->check.errors);
    ok = false;
  }

  ast_t* param = ast_child(params);

  if(param == NULL || ast_sibling(param) != NULL)
  {
    ast_error(opt->check.errors, pattern,
      "eq must take a single argument when pattern matching");

    ok = false;
  }

  if(ok)
  {
    AST_GET_CHILDREN(param, param_id, param_type);
    pattern_type = ast_dup(param_type);
  } else {
    pattern_type = NULL;
  }

  ast_free_unattached(r_type);
  ast_free_unattached(r_fun);
  deferred_reify_free(fun);

  return pattern_type;
}

// Infer the types of any literals in the pattern of the given case
static bool infer_pattern_type(ast_t** astp, ast_t* match_expr_type,
  pass_opt_t* opt)
{
  pony_assert(astp != NULL);
  pony_assert(*astp != NULL);
  pony_assert(match_expr_type != NULL);

  if(is_type_literal(match_expr_type))
  {
    ast_error(opt->check.errors, match_expr_type,
      "cannot infer type for literal match expression");
    return false;
  }

  return coerce_literals(astp, match_expr_type, opt);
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

// Check if a capture type has an unaliased capability that tracks ephemerality
// (including explicit `^`), requiring an ephemeral match operand.
static bool capture_needs_ephemeral(ast_t* type, pass_opt_t* opt)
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
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!readable_possible_caps(type, caps, ephs, &count, opt) || (count == 0))
        return true;

      for(int i = 0; i < count; i++)
      {
        token_id cap = caps[i];
        token_id eph = ephs[i];
        cap_aliasing(&cap, &eph);

        if(cap_tracks_eph(cap))
          return true;
      }

      return false;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(capture_needs_ephemeral(child, opt))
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

      bool result = capture_needs_ephemeral(unfolded, opt);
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

#define CAPTURE_ISECT_DIST_BUDGET 256
#define CAPTURE_TUPLE_PROJ_MAX 32

static bool check_capture_ephemeral_budget(pass_opt_t* opt, ast_t* match_type,
  ast_t* capture_type, size_t* budget, bool* suggest_consume);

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

static bool check_operand_ephemeral(pass_opt_t* opt, ast_t* match_type,
  ast_t* capture_type, ast_t* root_match_type, size_t* budget,
  bool* suggest_consume)
{
  if(ast_id(match_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(match_type);

    if(unfolded == NULL)
      return false;

    bool result = check_operand_ephemeral(opt, unfolded, capture_type,
      root_match_type, budget, suggest_consume);
    ast_free_unattached(unfolded);
    return result;
  }

  if(ast_id(match_type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(match_type); child != NULL;
      child = ast_sibling(child))
    {
      if(!check_operand_ephemeral(opt, child, capture_type, root_match_type,
        budget, suggest_consume))
        return false;
    }

    return true;
  }

  if(match_types_non_overlapping(match_type, capture_type, opt))
    return true;

  if(ast_id(capture_type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(capture_type); child != NULL;
      child = ast_sibling(child))
    {
      if(!check_capture_ephemeral_budget(opt, match_type, child, budget,
        suggest_consume))
        return false;
    }

    return true;
  }

  if(ast_id(capture_type) == TK_TUPLETYPE)
  {
    if(ast_id(match_type) == TK_TUPLETYPE)
    {
      if(ast_childcount(match_type) != ast_childcount(capture_type))
        return true;

      ast_t* mc = ast_child(match_type);
      ast_t* cc = ast_child(capture_type);

      while((mc != NULL) && (cc != NULL))
      {
        if(!check_capture_ephemeral_budget(opt, mc, cc, budget,
          suggest_consume))
          return false;

        if(match_types_non_overlapping(mc, cc, opt))
          return true;

        mc = ast_sibling(mc);
        cc = ast_sibling(cc);
      }

      return true;
    }

    if(ast_id(match_type) == TK_ISECTTYPE)
    {
      size_t arity = ast_childcount(capture_type);
      ast_t* cc = ast_child(capture_type);
      size_t idx = 0;

      while(cc != NULL)
      {
        bool disjoint = false;
        bool has_non_eph = false;
        bool failed = false;
        ast_t* proj = project_isect_tuple_elem(opt, match_type, arity, idx, 0,
          &disjoint, &has_non_eph, &failed);

        if(disjoint)
        {
          ast_free_unattached(proj);
          return true;
        }

        if(failed)
        {
          ast_free_unattached(proj);

          if(capture_needs_ephemeral(cc, opt))
          {
            if(has_non_eph)
              *suggest_consume = true;

            return false;
          }
        } else if(proj == NULL) {
          if(type_is_ephemeral(match_type, opt))
            return true;

          if(capture_needs_ephemeral(cc, opt))
          {
            if(has_non_eph)
              *suggest_consume = true;

            return false;
          }
        } else if(has_non_eph) {
          bool elem_disjoint = match_types_non_overlapping(proj, cc, opt);
          ast_free_unattached(proj);

          if(elem_disjoint)
            return true;

          if(capture_needs_ephemeral(cc, opt))
          {
            *suggest_consume = true;
            return false;
          }
        } else {
          bool ok = check_capture_ephemeral_budget(opt, proj, cc, budget,
            suggest_consume);
          bool elem_disjoint = ok && match_types_non_overlapping(proj, cc, opt);
          ast_free_unattached(proj);

          if(!ok)
            return false;

          if(elem_disjoint)
            return true;
        }

        cc = ast_sibling(cc);
        idx++;
      }

      return true;
    }
  }

  if(type_is_ephemeral(match_type, opt))
    return true;

  if(type_has_non_ephemeral_tracking_cap(match_type, opt))
  {
    *suggest_consume = true;
    return false;
  }

  // Temporary compatibility carve-out for unconstrained type-parameter matches
  // with stateless sentinel primitives (None, or a val primitive with no
  // provides and only synthesized eq/ne), such as (A^ | None) captured as A.
  // Preserves existing stdlib patterns (#7394, #3952) while still requiring an
  // ephemeral arm for A itself.
  if((ast_id(capture_type) == TK_TYPEPARAMREF) &&
    !cap_series_ends_in_view(capture_type) &&
    is_safe_sentinel_primitive(match_type, opt) &&
    (typeparam_constraint(capture_type) == NULL) &&
    operand_has_ephemeral_same_typeparam(root_match_type, capture_type, opt))
    return true;

  // Any remaining non-ephemeral operand that is not disjoint from the capture
  // cannot satisfy a capture requiring an ephemeral operand.
  return false;
}

static bool check_capture_ephemeral_budget(pass_opt_t* opt, ast_t* match_type,
  ast_t* capture_type, size_t* budget, bool* suggest_consume)
{
  if(!capture_needs_ephemeral(capture_type, opt))
    return true;

  if(ast_id(capture_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(capture_type);

    if(unfolded == NULL)
      return false;

    bool result = check_capture_ephemeral_budget(opt, match_type, unfolded,
      budget, suggest_consume);
    ast_free_unattached(unfolded);
    return result;
  }

  if(ast_id(capture_type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(capture_type); child != NULL;
      child = ast_sibling(child))
    {
      if(!check_capture_ephemeral_budget(opt, match_type, child, budget,
        suggest_consume))
        return false;
    }

    return true;
  }

  if(ast_id(capture_type) == TK_ISECTTYPE)
  {
    if(type_is_ephemeral(match_type, opt) ||
      match_types_non_overlapping(match_type, capture_type, opt))
      return true;

    for(ast_t* child = ast_child(capture_type); child != NULL;
      child = ast_sibling(child))
    {
      ast_t* u_node = child;
      ast_t* owned = NULL;

      if(ast_id(u_node) == TK_TYPEALIASREF)
      {
        owned = typealias_unfold(u_node);

        if(owned == NULL)
          return false;

        u_node = owned;
      }

      if(ast_id(u_node) == TK_ISECTTYPE)
      {
        if(*budget == 0)
        {
          ast_free_unattached(owned);
          return false;
        }

        (*budget)--;
        ast_t* flat = ast_from(capture_type, TK_ISECTTYPE);

        for(ast_t* sib = ast_child(capture_type); sib != NULL;
          sib = ast_sibling(sib))
        {
          if(sib == child)
          {
            for(ast_t* inner = ast_child(u_node); inner != NULL;
              inner = ast_sibling(inner))
            {
              ast_append(flat, ast_dup(inner));
            }
          } else {
            ast_append(flat, ast_dup(sib));
          }
        }

        bool ok = check_capture_ephemeral_budget(opt, match_type, flat, budget,
          suggest_consume);
        ast_free_unattached(flat);
        ast_free_unattached(owned);
        return ok;
      }

      if(ast_id(u_node) != TK_UNIONTYPE)
      {
        ast_free_unattached(owned);
        continue;
      }

      bool ok = true;

      for(ast_t* arm = ast_child(u_node); ok && (arm != NULL);
        arm = ast_sibling(arm))
      {
        if(*budget == 0)
        {
          ok = false;
          break;
        }

        (*budget)--;
        ast_t* dist = ast_from(capture_type, TK_ISECTTYPE);

        for(ast_t* sib = ast_child(capture_type); sib != NULL;
          sib = ast_sibling(sib))
        {
          ast_append(dist, ast_dup((sib == child) ? arm : sib));
        }

        ok = check_capture_ephemeral_budget(opt, match_type, dist, budget,
          suggest_consume);
        ast_free_unattached(dist);
      }

      ast_free_unattached(owned);
      return ok;
    }
  }

  return check_operand_ephemeral(opt, match_type, capture_type, match_type,
    budget, suggest_consume);
}

static bool check_capture_ephemeral(pass_opt_t* opt, ast_t* match_type,
  ast_t* capture_type, bool* suggest_consume)
{
  size_t budget = CAPTURE_ISECT_DIST_BUDGET;
  *suggest_consume = false;
  return check_capture_ephemeral_budget(opt, match_type, capture_type, &budget,
    suggest_consume);
}

static void report_capture_unsound(pass_opt_t* opt, ast_t* pattern,
  ast_t* capture_type, ast_t* match_type, ast_t* match_expr,
  bool suggest_consume)
{
  errorframe_t frame = NULL;
  ast_error_frame(&frame, pattern,
    "this capture is unsound: the capture type can grant capabilities "
    "that require an ephemeral match operand");
  ast_error_frame(&frame, pattern, "capture type: %s",
    ast_print_type(capture_type, opt->strtab));
  ast_error_frame(&frame, match_expr, "match type: %s",
    ast_print_type(match_type, opt->strtab));

  if(suggest_consume)
  {
    ast_error_frame(&frame, pattern,
      "if you need to capture with this capability, "
      "consume the match expression or the values that can match this capture");
  }

  errorframe_report(&frame, opt->check.errors);
}

static bool report_unsound_captures(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type, ast_t* match_type, ast_t* match_expr,
  bool suggest_consume)
{
  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      return true;

    case TK_MATCH_DONTCARE:
    case TK_MATCH_CAPTURE:
    {
      ast_t* capture_type = ast_type(pattern);

      if(!capture_needs_ephemeral(capture_type, opt))
        return true;

      report_capture_unsound(opt, pattern, capture_type, match_type,
        match_expr, suggest_consume);
      return false;
    }

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return report_unsound_captures(opt, element, pattern_type, match_type,
          match_expr, suggest_consume);

      break;
    }

    case TK_TUPLE:
    {
      ast_t* first = ast_child(pattern);

      if(first == NULL)
        return true;

      if(ast_sibling(first) == NULL)
        return report_unsound_captures(opt, first, pattern_type, match_type,
          match_expr, suggest_consume);

      ast_t* pt_child = ((pattern_type != NULL) &&
        (ast_id(pattern_type) == TK_TUPLETYPE)) ?
        ast_child(pattern_type) : NULL;
      bool ok = true;

      for(ast_t* child = first; child != NULL; child = ast_sibling(child))
      {
        if(!report_unsound_captures(opt, child, pt_child, match_type,
          match_expr, suggest_consume))
          ok = false;

        pt_child = (pt_child != NULL) ? ast_sibling(pt_child) : NULL;
      }

      return ok;
    }

    default:
      break;
  }

  // Value pattern (matched via eq()): check its parameter type.
  if((pattern_type != NULL) && capture_needs_ephemeral(pattern_type, opt))
  {
    report_capture_unsound(opt, pattern, pattern_type, match_type, match_expr,
      suggest_consume);
    return false;
  }

  return true;
}

// Reject match captures, typed don't-care captures, and value patterns whose
// eq() parameter requires an ephemeral match operand when the operand (or a
// matching member) is not ephemeral. Covers viewpoint-adapted, generic, and
// explicit ephemeral captures that pass is_matchtype_with_consumed_pattern.
static bool check_capture_soundness(pass_opt_t* opt, ast_t* pattern,
  ast_t* pattern_type, ast_t* match_type, ast_t* match_expr)
{
  // Unfold a top-level type alias in `match_type` so tuple patterns inspect
  // the underlying union, tuple, or intersection type and diagnostics print
  // the unfolded form.
  if(ast_id(match_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(match_type);

    if(unfolded != NULL)
    {
      bool result = check_capture_soundness(opt, pattern, pattern_type,
        unfolded, match_expr);
      ast_free_unattached(unfolded);
      return result;
    }
  }

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      return true;

    case TK_MATCH_DONTCARE:
    case TK_MATCH_CAPTURE:
    {
      ast_t* capture_type = ast_type(pattern);
      bool suggest_consume = false;

      if(!check_capture_ephemeral(opt, match_type, capture_type,
        &suggest_consume))
      {
        report_capture_unsound(opt, pattern, capture_type, match_type,
          match_expr, suggest_consume);
        return false;
      }

      return true;
    }

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return check_capture_soundness(opt, element, pattern_type, match_type,
          match_expr);

      break;
    }

    case TK_TUPLE:
    {
      ast_t* first = ast_child(pattern);

      if(first == NULL)
        return true;

      if(ast_sibling(first) == NULL)
        return check_capture_soundness(opt, first, pattern_type, match_type,
          match_expr);

      if((pattern_type != NULL) &&
        match_types_non_overlapping(match_type, pattern_type, opt))
        return true;

      if(ast_id(match_type) == TK_UNIONTYPE)
      {
        for(ast_t* arm = ast_child(match_type); arm != NULL;
          arm = ast_sibling(arm))
        {
          if(!check_capture_soundness(opt, pattern, pattern_type, arm,
            match_expr))
            return false;
        }

        return true;
      }

      ast_t* pt_child = ((pattern_type != NULL) &&
        (ast_id(pattern_type) == TK_TUPLETYPE)) ?
        ast_child(pattern_type) : NULL;

      if(ast_id(match_type) == TK_TUPLETYPE)
      {
        if(ast_childcount(match_type) != ast_childcount(pattern))
          return true;

        ast_t* pattern_child = first;
        ast_t* type_child = ast_child(match_type);
        bool ok = true;

        while((pattern_child != NULL) && (type_child != NULL))
        {
          if(!check_capture_soundness(opt, pattern_child, pt_child,
            type_child, match_expr))
            ok = false;

          if((pt_child != NULL) &&
            match_types_non_overlapping(type_child, pt_child, opt))
            break;

          pattern_child = ast_sibling(pattern_child);
          pt_child = (pt_child != NULL) ? ast_sibling(pt_child) : NULL;
          type_child = ast_sibling(type_child);
        }

        return ok;
      }

      if(ast_id(match_type) == TK_ISECTTYPE)
      {
        size_t arity = ast_childcount(pattern);
        ast_t* pattern_child = first;
        size_t idx = 0;
        bool ok = true;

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
            return ok;
          }

          bool stop_after = false;

          if(failed)
          {
            if(!report_unsound_captures(opt, pattern_child, pt_child,
              match_type, match_expr, has_non_eph))
              ok = false;
          } else if(proj == NULL) {
            if(type_is_ephemeral(match_type, opt))
              return ok;

            if(!report_unsound_captures(opt, pattern_child, pt_child,
              match_type, match_expr, has_non_eph))
              ok = false;
          } else if(has_non_eph) {
            if((pt_child != NULL) &&
              match_types_non_overlapping(proj, pt_child, opt))
            {
              stop_after = true;
            } else if(!report_unsound_captures(opt, pattern_child, pt_child,
              match_type, match_expr, true)) {
              ok = false;
            }
          } else {
            if(!check_capture_soundness(opt, pattern_child, pt_child, proj,
              match_expr))
              ok = false;

            if((pt_child != NULL) &&
              match_types_non_overlapping(proj, pt_child, opt))
              stop_after = true;
          }

          ast_free_unattached(proj);

          if(stop_after)
            break;

          pattern_child = ast_sibling(pattern_child);
          pt_child = (pt_child != NULL) ? ast_sibling(pt_child) : NULL;
          idx++;
        }

        return ok;
      }

      ast_t* pattern_child = first;
      bool ok = true;

      while(pattern_child != NULL)
      {
        if(!check_capture_soundness(opt, pattern_child, pt_child, match_type,
          match_expr))
          ok = false;

        pattern_child = ast_sibling(pattern_child);
        pt_child = (pt_child != NULL) ? ast_sibling(pt_child) : NULL;
      }

      return ok;
    }

    default:
      break;
  }

  // Value pattern (matched via eq()): check its parameter type.
  if(pattern_type == NULL)
    return true;

  bool suggest_consume = false;

  if(!check_capture_ephemeral(opt, match_type, pattern_type, &suggest_consume))
  {
    report_capture_unsound(opt, pattern, pattern_type, match_type, match_expr,
      suggest_consume);
    return false;
  }

  return true;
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

// Whether a pattern can bind the tuple type `tuple` of the match type as
// `bind_type`, the type of the capture or of the eq parameter at `pattern`.
// Reports an error when it can't.
static bool check_tuple_binding(pass_opt_t* opt, ast_t* pattern,
  ast_t* bind_type, ast_t* tuple, ast_t* match_expr)
{
  // A tuple of concrete types is a subtype of every type it can match,
  // except through a type parameter, whose type argument isn't known here.
  if((bind_type == NULL) || is_typecheck_error(bind_type) ||
    tuple_is_concrete(tuple) ||
    (is_matchtype(tuple, bind_type, NULL, opt) == MATCHTYPE_REJECT))
    return true;

  // The subtype test accepts a type parameter in `bind_type` through its
  // constraint, but a type argument can make the layouts differ.
  if(!has_typeparam_element(bind_type) &&
    is_subtype_ignore_cap(tuple, bind_type, NULL, opt))
    return true;

  errorframe_t frame = NULL;
  ast_error_frame(&frame, pattern,
    "the compiler can't yet match a whole tuple against a type that the "
    "tuple isn't a subtype of for every type argument; match the tuple's "
    "elements");
  ast_error_frame(&frame, pattern, "type to match: %s",
    ast_print_type(bind_type, opt->strtab));
  ast_error_frame(&frame, match_expr, "tuple type in the match type: %s",
    ast_print_type(tuple, opt->strtab));
  errorframe_report(&frame, opt->check.errors);
  return false;
}

// Code generation converts the value a pattern binds the same way it
// converts an assigned value: from a subtype to a supertype. A tuple that
// matches the pattern's type through its elements, but isn't a subtype of
// it, needs a conversion to another layout that code generation doesn't have
// (ponylang/ponyc#7775): for example, a tuple of unions against a union of
// tuples, or against a narrower tuple. Reject a capture, a typed don't-care
// or a value pattern that would bind such a tuple. For an unboxed tuple that
// only a type argument supplies, static_capture and static_value in
// codegen/genmatch.c make the case not match. `type` is the match type, or
// the part of it that `pattern` is matched against.
static bool check_capture_tuple_layout(pass_opt_t* opt, ast_t* pattern,
  ast_t* type, ast_t* match_expr)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool r = check_capture_tuple_layout(opt, pattern, unfolded, match_expr);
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
        if(!check_capture_tuple_layout(opt, pattern, child, match_expr))
          return false;
      }

      return true;
    }

    case TK_ARROW:
      return check_capture_tuple_layout(opt, pattern, ast_childidx(type, 1),
        match_expr);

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
        match_expr);

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return check_capture_tuple_layout(opt, element, type, match_expr);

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
          match_expr))
          ok = false;

        pattern_child = ast_sibling(pattern_child);
        type_child = ast_sibling(type_child);
      }

      return ok;
    }

    default: {}
  }

  // A value pattern binds the value as the parameter of its eq.
  ast_t* param_type = make_pattern_type(opt, pattern);

  if(param_type == NULL)
    return true;

  bool r = check_tuple_binding(opt, pattern, param_type, type, match_expr);
  ast_free_unattached(param_type);
  return r;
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

  if(!infer_pattern_type(&pattern, match_type, opt))
    return false;

  ast_t* pattern_type = make_pattern_type(opt, pattern);

  if(pattern_type == NULL)
    return false;

  ast_settype(ast, pattern_type);

  bool ok = true;

  errorframe_t info = NULL;

  switch(is_matchtype_with_consumed_pattern(match_type, pattern_type, &info, opt))
  {
    case MATCHTYPE_ACCEPT:
      if(!check_capture_soundness(opt, pattern, pattern_type, match_type,
        match_expr))
        ok = false;

      if(!check_capture_tuple_layout(opt, pattern, match_type, match_expr))
        ok = false;

      break;

    case MATCHTYPE_REJECT:
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, pattern, "this pattern can never match");
      ast_error_frame(&frame, match_type, "match type: %s",
        ast_print_type(match_type, opt->strtab));
      // TODO report unaliased type when body is consume !
      ast_error_frame(&frame, pattern, "pattern type: %s",
        ast_print_type(pattern_type, opt->strtab));
      errorframe_append(&frame, &info);
      errorframe_report(&frame, opt->check.errors);

      ok = false;
      break;
    }

    case MATCHTYPE_DENY_CAP:
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, pattern,
        "this capture violates capabilities, because the match would "
        "need to differentiate by capability at runtime instead of matching "
        "on type alone");
      ast_error_frame(&frame, match_type, "the match type allows for more than "
        "one possibility with the same type as pattern type, but different "
        "capabilities. match type: %s",
        ast_print_type(match_type, opt->strtab));
      ast_error_frame(&frame, pattern, "pattern type: %s",
        ast_print_type(pattern_type, opt->strtab));
      add_maybe_consumed_notes(&frame, &info, match_expr);
      errorframe_append(&frame, &info);
      ast_error_frame(&frame, match_expr,
        "the match expression with the inadequate capability is here");
      errorframe_report(&frame, opt->check.errors);

      ok = false;
      break;
    }

    case MATCHTYPE_DENY_NODESC:
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, pattern,
        "this capture cannot match, since the type %s "
        "is a struct and lacks a type descriptor",
        ast_print_type(pattern_type, opt->strtab));
      ast_error_frame(&frame, match_type,
        "a struct cannot be part of a union type. match type: %s",
        ast_print_type(match_type, opt->strtab));
      ast_error_frame(&frame, pattern, "pattern type: %s",
        ast_print_type(pattern_type, opt->strtab));
      errorframe_append(&frame, &info);
      errorframe_report(&frame, opt->check.errors);
      ok = false;
      break;
    }
  }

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
    } else if(!is_bool(guard_type)) {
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

bool expr_match_capture(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  pony_assert(ast != NULL);

  AST_GET_CHILDREN(ast, id, type);

  if(is_name_dontcare(ast_name(id)))
    ast_setid(ast, TK_MATCH_DONTCARE);

  pony_assert(type != NULL);

  // Capture type is as specified.
  ast_settype(ast, type);
  ast_settype(ast_child(ast), type);
  return true;
}

bool match_has_else_path(ast_t* match)
{
  pony_assert(ast_id(match) == TK_MATCH);
  pony_assert((pass_id)ast_checkflag(match, AST_FLAG_PASS_MASK) >= PASS_EXPR);
  return ast_id(ast_childidx(match, 2)) != TK_NONE;
}
