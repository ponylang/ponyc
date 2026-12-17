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

  // Exhaustive match not yet supported for matches where all cases "jump away".
  // The return/error/break/continue should be moved to outside the match.
  if(ast_checkflag(cases, AST_FLAG_JUMPS_AWAY))
    return NULL;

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

  if((type == NULL) && (ast_sibling(ast) != NULL))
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
  deferred_reification_t* fun = lookup(opt, pattern, pattern_type,
    stringtab(opt->strtab, "eq"));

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
  token_id* ephs, int* count)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!readable_possible_caps(child, caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = readable_possible_caps(unfolded, caps, ephs, count);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      bool eph_val = ast_checkflag(type, AST_FLAG_ARROW_EPH_VAL);
      token_id l_caps[CAP_SPLIT_MAX];
      token_id l_ephs[CAP_SPLIT_MAX];
      token_id r_caps[CAP_SPLIT_MAX];
      token_id r_ephs[CAP_SPLIT_MAX];
      int l_count = 0;
      int r_count = 0;

      if(!readable_possible_caps(left, l_caps, l_ephs, &l_count) ||
        !readable_possible_caps(right, r_caps, r_ephs, &r_count))
        return false;

      for(int i = 0; i < l_count; i++)
      {
        token_id lc = l_caps[i];
        token_id le = l_ephs[i];

        if(eph_val)
        {
          token_id norm_cap = lc;
          token_id norm_eph = le;
          cap_aliasing(&norm_cap, &norm_eph);

          if((norm_eph == TK_EPHEMERAL) &&
            ((norm_cap == TK_ISO) || (norm_cap == TK_TRN)))
          {
            lc = TK_VAL;
            le = TK_NONE;
          }
        }

        for(int j = 0; j < r_count; j++)
        {
          token_id cap = r_caps[j];
          token_id eph = r_ephs[j];

          if(!cap_view_upper(lc, le, &cap, &eph))
            continue;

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

      if(!viewpoint_possible_caps(type, sub_caps, sub_ephs, &sub_count) ||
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

// Check if a type has a capability that would change under aliasing,
// meaning it requires an ephemeral discriminee for a sound capture.
static bool capture_needs_ephemeral(ast_t* type)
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
          if((ephs[i] == TK_NONE) && cap_tracks_eph(caps[i]))
            return true;
        }

        return false;
      }

      // Already aliased or ephemeral — aliasing won't change this type.
      if(type_eph(type) != TK_NONE)
        return false;

      return cap_tracks_eph(type_cap(type));
    }

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!readable_possible_caps(type, caps, ephs, &count))
        return true;

      for(int i = 0; i < count; i++)
      {
        token_id cap = caps[i];
        token_id eph = ephs[i];
        cap_aliasing(&cap, &eph);

        if((cap == TK_ISO) || (cap == TK_TRN))
          return true;
      }

      return false;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(capture_needs_ephemeral(child))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool result = capture_needs_ephemeral(unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

static bool type_is_ephemeral(ast_t* type)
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

        bool any_tracking = false;

        for(int i = 0; i < count; i++)
        {
          if(cap_tracks_eph(caps[i]))
          {
            any_tracking = true;

            if(ephs[i] != TK_EPHEMERAL)
              return false;
          }
        }

        if(any_tracking)
          return true;
      }

      return type_eph(type) == TK_EPHEMERAL;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(type_is_ephemeral(child))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      if(child == NULL)
        return false;

      while(child != NULL)
      {
        if(!type_is_ephemeral(child))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(type, caps, ephs, &count) || (count == 0))
        return false;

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
        else if((cap == TK_ISO) || (cap == TK_TRN))
          return false;
      }

      return any_ephemeral;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool result = type_is_ephemeral(unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

// Check that match captures don't grant capabilities that require consuming
// the match expression. This catches viewpoint-adapted and generic captures
// (e.g. this->B iso, this->T where T could be iso) that bypass the
// is_matchtype_with_consumed_pattern check due to viewpoint adaptation
// erasing the ephemeral distinction.
static bool check_capture_soundness(pass_opt_t* opt, ast_t* pattern,
  ast_t* match_type, ast_t* match_expr)
{
  // Unfold any top-level type alias in the match type so the pattern walk
  // below can see the underlying form. This is required for tuple patterns
  // matched against an aliased tuple type, and avoids reporting the alias
  // name when the underlying form is what determines soundness.
  if(ast_id(match_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(match_type);

    if(unfolded == NULL)
      return true;

    bool result = check_capture_soundness(opt, pattern, unfolded, match_expr);
    ast_free_unattached(unfolded);
    return result;
  }

  switch(ast_id(pattern))
  {
    case TK_MATCH_CAPTURE:
    {
      ast_t* capture_type = ast_type(pattern);

      if(capture_needs_ephemeral(capture_type) &&
        !type_is_ephemeral(match_type))
      {
        errorframe_t frame = NULL;
        ast_error_frame(&frame, pattern,
          "this capture is unsound: the capture type can grant capabilities "
          "that require consuming the match expression");
        ast_error_frame(&frame, pattern, "capture type: %s",
          ast_print_type(capture_type, opt->strtab));
        ast_error_frame(&frame, match_expr, "match type: %s",
          ast_print_type(match_type, opt->strtab));
        ast_error_frame(&frame, pattern,
          "if you need to capture with this capability, "
          "consume the match expression");
        errorframe_report(&frame, opt->check.errors);
        return false;
      }

      return true;
    }

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element != pattern)
        return check_capture_soundness(opt, element, match_type, match_expr);

      return true;
    }

    case TK_TUPLE:
    {
      if(ast_id(match_type) != TK_TUPLETYPE)
        return true;

      ast_t* pattern_child = ast_child(pattern);
      ast_t* type_child = ast_child(match_type);
      bool ok = true;

      while((pattern_child != NULL) && (type_child != NULL))
      {
        if(!check_capture_soundness(opt, pattern_child,
          type_child, match_expr))
        {
          ok = false;
        }

        pattern_child = ast_sibling(pattern_child);
        type_child = ast_sibling(type_child);
      }

      return ok;
    }

    default:
      return true;
  }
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
      if(!check_capture_soundness(opt, pattern, match_type, match_expr))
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
