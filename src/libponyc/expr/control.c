#include "call.h"
#include "control.h"
#include "literal.h"
#include "../ast/astbuild.h"
#include "../ast/frame.h"
#include "../ast/token.h"
#include "../pass/pass.h"
#include "../pass/expr.h"
#include "../pkg/ifdef.h"
#include "../type/assemble.h"
#include "../type/subtype.h"
#include "../type/alias.h"
#include "../type/typeparam.h"
#include "ponyassert.h"
#include <string.h>

// The sugar pass appends a TK_REFERENCE("None") to the body of every
// None-returning function (fun_defaults in sugar.c). By the time the expr
// pass runs, the refer pass has resolved it to a TK_TYPEREF whose second
// child is TK_ID("None"). The user never wrote it.
bool is_trailing_none_ref(ast_t* ast)
{
  if(ast_sibling(ast) != NULL)
    return false;

  if(ast_id(ast) == TK_TYPEREF)
  {
    ast_t* id = ast_childidx(ast, 1);
    return (id != NULL) && (ast_id(id) == TK_ID)
      && !strcmp(ast_name(id), "None");
  }

  return false;
}

// True if `ast` is the None that the sugar pass appends to the body of the
// current method. A None that the user wrote at the end of a sequence has the
// same shape, but the sugar pass appends only to a function that returns
// None, and there its None is the last one.
static bool is_appended_none(pass_opt_t* opt, ast_t* ast)
{
  ast_t* method = opt->check.frame->method;

  return is_trailing_none_ref(ast) &&
    (ast_parent(ast) == opt->check.frame->method_body) &&
    (ast_id(method) == TK_FUN) && is_none(ast_childidx(method, 4));
}

bool expr_seq(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_SEQ);
  ast_t* parent = ast_parent(ast);

  // This sequence will be handled when the array literal is handled.
  if(ast_id(parent) == TK_ARRAY)
    return true;

  bool ok = true;

  // Any expression other than the last that is still literal is an error
  for(ast_t* p = ast_child(ast); ast_sibling(p) != NULL; p = ast_sibling(p))
  {
    ast_t* p_type = ast_type(p);

    if(is_typecheck_error(p_type))
    {
      // An expression that jumps away with no value legitimately has a NULL
      // type — that's not a typecheck error. Skip it without flagging,
      // otherwise we set ok=false and return false without registering an
      // error, tripping the "errors must be > 0" assertion in expr_node.
      if(ast_checkflag(p, AST_FLAG_JUMPS_AWAY))
        continue;
      ok = false;
    } else if(is_type_literal(p_type)) {
      ast_error(opt->check.errors, p, "Cannot infer type of unused literal");
      ok = false;
    }
  }

  if(!ok)
    return false;

  // The sugar pass puts each with block and each for loop in a sequence of
  // its own, so the code after one is the next sibling of that sequence.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) && (ast_id(parent) == TK_SEQ) &&
    (ast_sibling(ast) != NULL) && !is_appended_none(opt, ast_sibling(ast)))
  {
    ast_error(opt->check.errors, ast_sibling(ast), "unreachable code");
    return false;
  }

  // We might already have a type due to a return expression.
  ast_t* type = ast_type(ast);
  ast_t* last = ast_childlast(ast);

  if((type != NULL) && !coerce_literals(&last, type, opt))
    return false;

  // Type is unioned with the type of the last child.
  type = control_type_add_branch(opt, type, last);
  ast_settype(ast, type);

  return true;
}

// Determine which branch of the given ifdef to use and convert the ifdef into
// an if.
static bool resolve_ifdef(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast != NULL);

  // We turn the ifdef node into an if so that codegen doesn't need to know
  // about ifdefs at all.
  // We need to determine which branch to take. Note that since normalisation
  // adds the conditions of outer ifdefs (if any) it may be that BOTH our then
  // and else conditions fail. In this case we can pick either one, since an
  // outer ifdef will throw away the whole branch this ifdef is in anyway.
  AST_GET_CHILDREN(ast, cond, then_clause, else_clause, else_cond);
  bool then_value = ifdef_cond_eval(cond, opt);

  ast_setid(ast, TK_IF);
  REPLACE(&cond, NODE(TK_SEQ, NODE(then_value ? TK_TRUE : TK_FALSE)));
  // Don't need to set condition type since we've finished type checking it.

  // Don't need else condition any more.
  ast_remove(else_cond);
  return true;
}

bool control_type_members_ok(pass_opt_t* opt, ast_t* control, ast_t* type,
  bool report_errors)
{
  if(((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE)) ||
    !is_result_needed(control, opt))
    return true;

  union_member_t kind;
  bool other;

  if((typeexpr_forbidden_member(type, opt, &kind, &other) == NULL) ||
    ((kind == UNION_MEMBER_BARE) && !other))
    return true;

  if(report_errors)
  {
    ast_error(opt->check.errors, control,
      "this expression's value would have the type %s, and %s can't be a "
      "member of %s", ast_print_type(type, opt->strtab),
      union_member_desc(kind), typeexpr_desc(type));
  }

  return false;
}

bool expr_if(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_IF) || (ast_id(ast) == TK_IFDEF));
  AST_GET_CHILDREN(ast, cond, left, right);

  if(ast_id(ast) == TK_IF)
  {
    if(jumps_away_no_value(opt, cond, "a condition"))
      return false;

    ast_t* cond_type = ast_type(cond);

    if(is_typecheck_error(cond_type))
      return false;

    if(!is_bool(cond_type))
    {
      ast_error(opt->check.errors, cond, "condition must be a Bool");
      return false;
    }
  }

  ast_t* type = NULL;

  if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(left)))
      return false;

    type = control_type_add_branch(opt, type, left);
  }

  if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(right)))
    {
      ast_free_unattached(type);
      return false;
    }

    type = control_type_add_branch(opt, type, right);
  }

  if(type == NULL)
  {
    if((ast_id(ast_parent(ast)) == TK_SEQ) && ast_sibling(ast) != NULL)
    {
      if(!is_trailing_none_ref(ast_sibling(ast)))
      {
        ast_error(opt->check.errors, ast_sibling(ast), "unreachable code");
        return false;
      }
    }
  }

  ast_settype(ast, type);
  literal_unify_control(ast, opt);

  if(ast_id(ast) == TK_IFDEF)
    return resolve_ifdef(opt, ast);

  return true;
}

static bool branches_retype_to_fit(pass_opt_t* opt, ast_t* iftype_set,
  ast_t* target, errorframe_t* errorf);

// The iftype that is `value` itself, through any sequences that end in it,
// such as parentheses. NULL if `value` isn't an iftype.
static ast_t* iftype_of_value(ast_t* value)
{
  while(ast_id(value) == TK_SEQ)
    value = ast_childlast(value);

  return (ast_id(value) == TK_IFTYPE_SET) ? value : NULL;
}

// Sets the type of `value`, the iftype `iftype_set` in it, and each sequence
// between them to `target`, so the taken branch's value is converted to it.
static void retype_path(ast_t* value, ast_t* iftype_set, ast_t* target)
{
  for(ast_t* v = value; v != iftype_set; v = ast_childlast(v))
    ast_settype(v, ast_dup(target));

  ast_settype(iftype_set, ast_dup(target));
}

// Whether a branch, the then or else body of an iftype, fits `target`. If
// not, adds to `errorf` why, at the value that doesn't fit. A nested iftype
// at the end of the branch that fits is given `target` as its type.
static bool branch_retype_to_fit(pass_opt_t* opt, ast_t* branch, ast_t* target,
  errorframe_t* errorf)
{
  if(ast_checkflag(branch, AST_FLAG_JUMPS_AWAY))
    return true;

  ast_t* branch_type = ast_type(branch);

  if(is_typecheck_error(branch_type))
    return false;

  errorframe_t info = NULL;

  if(is_subtype(branch_type, target, &info, opt))
    return true;

  ast_t* inner = iftype_of_value(branch);

  if(inner == NULL)
  {
    ast_t* value = branch;

    while(ast_id(value) == TK_SEQ)
      value = ast_childlast(value);

    ast_error_frame(errorf, value,
      "this branch's value has type %s, which isn't a subtype of %s",
      ast_print_type(branch_type, opt->strtab),
      ast_print_type(target, opt->strtab));
    errorframe_append(errorf, &info);
    return false;
  }

  errorframe_discard(&info);

  if(!branches_retype_to_fit(opt, inner, target, errorf))
    return false;

  retype_path(branch, inner, target);
  return true;
}

// Whether each branch of `iftype_set` that doesn't jump away fits `target`,
// a declared type. Inside the then branch, the condition holds, so the
// branch is checked against `target` with the condition's narrowings in it.
static bool branches_retype_to_fit(pass_opt_t* opt, ast_t* iftype_set,
  ast_t* target, errorframe_t* errorf)
{
  pony_assert(ast_id(iftype_set) == TK_IFTYPE_SET);
  AST_GET_CHILDREN(iftype_set, left_control, right);
  AST_GET_CHILDREN(left_control, sub, super, left);

  ast_t* store = typeparam_narrowing_store(left_control);
  ast_t* narrowed = ast_dup(target);

  if(ast_id(store) != TK_NONE)
    typeparam_narrow(narrowed, store);

  bool ok = branch_retype_to_fit(opt, left, narrowed, errorf);
  ast_free_unattached(narrowed);

  return ok && branch_retype_to_fit(opt, right, target, errorf);
}

bool iftype_retype_to_fit(pass_opt_t* opt, ast_t* value, ast_t* target,
  errorframe_t* errorf)
{
  ast_t* iftype_set = iftype_of_value(value);

  if(iftype_set == NULL)
    return false;

  errorframe_t branches = NULL;

  if(!branches_retype_to_fit(opt, iftype_set, target, &branches))
  {
    if(errorf != NULL)
    {
      errorframe_discard(errorf);
      *errorf = branches;
    } else {
      errorframe_discard(&branches);
    }

    return false;
  }

  if(errorf != NULL)
    errorframe_discard(errorf);

  retype_path(value, iftype_set, target);
  return true;
}

ast_t* iftype_write_branch_type(pass_opt_t* opt, ast_t* type,
  ast_t* owner, ast_t* value, ast_t* result, bool report)
{
  ast_t* written = typeparam_write_outside(type, owner, opt);

  if(written != NULL)
    return written;

  written = typeparam_write_parents(type, owner);

  if(!is_result_needed(result, opt))
    return written;

  ast_free_unattached(written);

  if(!report)
    return NULL;

  written = typeparam_write_parents(type, owner);

  errorframe_t frame = NULL;
  ast_error_frame(&frame, value,
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
  ast_error_frame(&frame, value,
    "outside the branch, its type is %s, which has a type argument outside "
    "its constraint", ast_print_type(written, opt->strtab));
  ast_error_frame(&frame, owner, "the type is valid in the branch because "
    "of this condition");
  errorframe_report(&frame, opt->check.errors);
  ast_free_unattached(written);
  return NULL;
}

ast_t* iftype_write_leaving(pass_opt_t* opt, ast_t* type, ast_t* from,
  ast_t* stop, ast_t* value, ast_t* result, bool report)
{
  ast_t* written = ast_dup(type);

  for(ast_t* p = typeparam_then_iftype(from, stop); p != NULL;
    p = typeparam_then_iftype(p, stop))
  {
    ast_t* outer = iftype_write_branch_type(opt, written, p, value, result,
      report);
    ast_free_unattached(written);

    if(outer == NULL)
      return NULL;

    written = outer;
  }

  return written;
}

bool expr_iftype(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_IFTYPE_SET);
  AST_GET_CHILDREN(ast, left_control, right);
  AST_GET_CHILDREN(left_control, sub, super, left);

  ast_t* type = NULL;

  if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(left)))
      return false;

    // The then branch's type can name the condition's narrowings, which hold
    // only inside the branch. The iftype's own type is written without them.
    // The then branch is the first branch added, so when its type isn't a
    // literal, the written type is the whole type so far.
    if(is_type_literal(ast_type(left)))
    {
      type = control_type_add_branch(opt, type, left);

      // A literal type's non-literal part is the type of the branch's other
      // values, which can name the narrowings too.
      ast_t* non_literal = ast_type(type);

      if(non_literal != NULL)
      {
        ast_t* written = iftype_write_branch_type(opt, non_literal,
          left_control, ast_childlast(left), ast, true);

        if(written == NULL)
        {
          ast_free_unattached(type);
          return false;
        }

        ast_settype(type, written);
      }
    } else {
      type = iftype_write_branch_type(opt, ast_type(left), left_control,
        ast_childlast(left), ast, true);

      if(type == NULL)
        return false;
    }
  }

  if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(right)))
    {
      ast_free_unattached(type);
      return false;
    }

    ast_t* left_type = type;
    type = control_type_add_branch(opt, type, right);

    // The then branch's written type is a new tree. Free it unless the
    // result is that tree or holds it.
    if(left_type != type)
      ast_free_unattached(left_type);
  }

  if(type == NULL)
  {
    if((ast_id(ast_parent(ast)) == TK_SEQ) && ast_sibling(ast) != NULL)
    {
      if(!is_trailing_none_ref(ast_sibling(ast)))
      {
        ast_error(opt->check.errors, ast_sibling(ast), "unreachable code");
        return false;
      }
    }
  }

  ast_settype(ast, type);
  literal_unify_control(ast, opt);

  return true;
}

bool expr_while(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_WHILE);
  AST_GET_CHILDREN(ast, cond, body, else_clause);

  if(jumps_away_no_value(opt, cond, "a condition"))
    return false;

  ast_t* cond_type = ast_type(cond);

  if(is_typecheck_error(cond_type))
    return false;

  if(!is_bool(cond_type))
  {
    ast_error(opt->check.errors, cond, "condition must be a Bool");
    return false;
  }

  // Union with any existing type due to a break expression.
  ast_t* type = ast_type(ast);

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)))
      return false;

    ast_t* prev_type = type;
    type = control_type_add_branch(opt, type, body);

    // type may have been a freshly-built tree from a prior break
    // expression's accumulation. Free it if control_type_add_branch
    // did not return it as-is.
    if(type != prev_type)
      ast_free_unattached(prev_type);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(else_clause)))
    {
      ast_free_unattached(type);
      return false;
    }

    ast_t* prev_type = type;
    type = control_type_add_branch(opt, type, else_clause);

    if(type != prev_type)
      ast_free_unattached(prev_type);
  }

  // A loop with no value-producing exit yields nothing and control never
  // resumes past it (the refer pass flags it AST_FLAG_JUMPS_AWAY). Any sibling
  // in the enclosing sequence is therefore unreachable -- unless it is just
  // the trailing None the sugar pass appends to None-returning function bodies
  // (fun_defaults in sugar.c), in which case the error would be misleading
  // since the user never wrote it. gen_seq stops emitting code after a
  // GEN_NOVALUE child, so the dead node is harmless in codegen.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    if((ast_id(ast_parent(ast)) == TK_SEQ) && ast_sibling(ast) != NULL)
    {
      if(!is_trailing_none_ref(ast_sibling(ast)))
      {
        ast_error(opt->check.errors, ast_sibling(ast), "unreachable code");
        return false;
      }
    }
  }

  ast_settype(ast, type);
  literal_unify_control(ast, opt);

  return true;
}

bool expr_repeat(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_REPEAT);
  AST_GET_CHILDREN(ast, body, cond, else_clause);

  if(jumps_away_no_value(opt, cond, "a condition"))
    return false;

  ast_t* cond_type = ast_type(cond);

  if(is_typecheck_error(cond_type))
    return false;

  if(!is_bool(cond_type))
  {
    ast_error(opt->check.errors, cond, "condition must be a Bool");
    return false;
  }

  // The refer pass flags the loop AST_FLAG_JUMPS_AWAY (refer_repeat in
  // refer.c) when it determines the loop produces no value. The else clause
  // may still be reached and evaluated -- a continue in the body routes to it
  // (see gen_repeat) -- but its value is then discarded, since the loop yields
  // nothing. A concrete-typed else is harmless: the branch logic below records
  // its type and codegen ignores it (gen_repeat returns GEN_NOVALUE for a
  // jumps-away loop). But a bare literal there has nothing to unify against and
  // so can never be given a type; left in place it reaches and crashes the
  // reach pass. Report the same uninferable-literal error a bare literal with
  // no valid type gets elsewhere -- including the equivalent `while` form --
  // rather than letting it reach that pass.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY)
    && is_type_literal(ast_type(else_clause)))
  {
    ast_error(opt->check.errors, else_clause,
      "could not infer literal type, no valid types found");
    return false;
  }

  // Union with any existing type due to a break expression.
  ast_t* type = ast_type(ast);

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)))
      return false;

    ast_t* prev_type = type;
    type = control_type_add_branch(opt, type, body);

    if(type != prev_type)
      ast_free_unattached(prev_type);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(else_clause)))
    {
      ast_free_unattached(type);
      return false;
    }

    ast_t* prev_type = type;
    type = control_type_add_branch(opt, type, else_clause);

    if(type != prev_type)
      ast_free_unattached(prev_type);
  }

  // See the matching comment in expr_while.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    if((ast_id(ast_parent(ast)) == TK_SEQ) && ast_sibling(ast) != NULL)
    {
      if(!is_trailing_none_ref(ast_sibling(ast)))
      {
        ast_error(opt->check.errors, ast_sibling(ast), "unreachable code");
        return false;
      }
    }
  }

  ast_settype(ast, type);
  literal_unify_control(ast, opt);

  return true;
}

bool expr_try(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_TRY) || (ast_id(ast) == TK_TRY_NO_CHECK));
  AST_GET_CHILDREN(ast, body, else_clause, then_clause);

  ast_t* type = NULL;

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)))
      return false;

    type = control_type_add_branch(opt, type, body);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(else_clause)))
    {
      ast_free_unattached(type);
      return false;
    }

    type = control_type_add_branch(opt, type, else_clause);
  }

  if((type == NULL) && (ast_sibling(ast) != NULL))
  {
    if(!is_trailing_none_ref(ast_sibling(ast)))
    {
      ast_error(opt->check.errors, ast_sibling(ast), "unreachable code");
      return false;
    }
  }

  ast_t* then_type = ast_type(then_clause);

  if(is_typecheck_error(then_type))
  {
    ast_free_unattached(type);
    return false;
  }

  if(is_type_literal(then_type))
  {
    ast_error(opt->check.errors, then_clause,
      "Cannot infer type of unused literal");
    ast_free_unattached(type);
    return false;
  }

  ast_settype(ast, type);

  literal_unify_control(ast, opt);

  return true;
}

bool expr_disposing_block(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_DISPOSING_BLOCK);
  AST_GET_CHILDREN(ast, body, dispose_clause);

  ast_t* type = NULL;

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)))
      return false;

    type = control_type_add_branch(opt, type, body);
  }

  ast_t* dispose_type = ast_type(dispose_clause);

  if(is_typecheck_error(dispose_type))
  {
    ast_free_unattached(type);
    return false;
  }

  if(is_type_literal(dispose_type))
  {
    ast_error(opt->check.errors, dispose_clause,
      "Cannot infer type of unused literal");
    ast_free_unattached(type);
    return false;
  }

  ast_settype(ast, type);

  literal_unify_control(ast, opt);

  return true;
}

bool expr_recover(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_RECOVER);
  AST_GET_CHILDREN(ast, cap, expr);

  if(jumps_away_no_value(opt, expr, "a recover operand"))
    return false;

  ast_t* type = ast_type(expr);

  if(is_typecheck_error(type))
    return false;

  if(is_type_literal(type))
  {
    make_literal_type(ast);
    return true;
  }

  ast_t* r_type = recover_type(type, ast_id(cap), ast, opt);

  if(r_type == NULL)
  {
    ast_error(opt->check.errors, ast, "can't recover to this capability");
    ast_error_continue(opt->check.errors, expr, "expression type is %s",
      ast_print_type(type, opt->strtab));
    return false;
  }

  ast_settype(ast, r_type);

  return true;
}

bool expr_break(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_BREAK);

  // Add type to loop.
  ast_t* body = ast_child(ast);

  if(ast_id(body) != TK_NONE)
  {
    if(ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
    {
      ast_error(opt->check.errors, body,
        "break value cannot be an expression that jumps away with no value");
      return false;
    }

    ast_t* loop = opt->check.frame->loop;
    ast_t* loop_type = ast_type(loop);

    // If there is no body the break will jump to the else branch, whose type
    // has already been added to the loop type.
    if(is_type_literal(ast_type(body)))
    {
      loop_type = control_type_add_branch(opt, loop_type, body);

      // The loop's type now has the non-literal part of the body's type,
      // which can name the narrowings of the iftypes the value leaves. The
      // literal part is written when the literal is coerced.
      ast_t* non_literal = ast_type(loop_type);

      if(non_literal != NULL)
      {
        ast_t* written = iftype_write_leaving(opt, non_literal, ast, loop,
          body, loop, true);

        if(written == NULL)
          return false;

        ast_settype(loop_type, written);
      }
    } else {
      // The value leaves every iftype branch between the break and the loop,
      // so its type is written without their narrowings, innermost first.
      ast_t* written = iftype_write_leaving(opt, ast_type(body), ast, loop,
        body, loop, true);

      if(written == NULL)
        return false;

      loop_type = control_type_add_type(opt, loop_type, written);

      if(written != loop_type)
        ast_free_unattached(written);
    }

    ast_settype(loop, loop_type);
  }

  return true;
}

bool is_local_or_param(ast_t* ast)
{
  while(ast_id(ast) == TK_SEQ)
  {
    ast = ast_child(ast);
    if (ast_sibling(ast) != NULL)
      return false;
  }
  switch (ast_id(ast))
  {
    case TK_PARAMREF:
    case TK_LETREF:
    case TK_VARREF:
      return true;

    case TK_REFERENCE:
      pony_assert(0);

    default: {}
  }
  return false;
}

bool expr_return(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_RETURN);

  ast_t* parent = ast_parent(ast);
  ast_t* current = ast;
  bool ends_with_block = false;

  // Find what the return ends. A return that ends a with block's body ends
  // what the with block ends, because the with block does nothing after its
  // body but dispose.
  while(true)
  {
    if(ast_id(parent) == TK_SEQ)
    {
      // Only a with block can have code after it here, because the syntax
      // pass rejects code after a return. The None that the sugar pass
      // appends is not code that follows.
      if((ast_childlast(parent) != current) &&
        !is_appended_none(opt, ast_sibling(current)))
      {
        pony_assert(ends_with_block);
        break;
      }
    } else if(ast_id(parent) == TK_DISPOSING_BLOCK) {
      pony_assert(ast_child(parent) == current);
      ends_with_block = true;
    } else {
      break;
    }

    current = parent;
    parent = ast_parent(parent);
  }

  if(current == opt->check.frame->method_body)
  {
    if(ends_with_block)
    {
      ast_error(opt->check.errors, ast,
        "use return only to exit early from a with block, not at the end");
    } else {
      ast_error(opt->check.errors, ast,
        "use return only to exit early from a method, not at the end");
    }

    return false;
  }

  ast_t* type = ast_childidx(opt->check.frame->method, 4);
  ast_t* body = ast_child(ast);

  if(ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    ast_error(opt->check.errors, body,
      "return value cannot be a control statement");
    return false;
  }

  if(!coerce_literals(&body, type, opt))
    return false;

  ast_t* body_type = ast_type(body);

  if(is_typecheck_error(body_type))
    return false;

  bool ok = true;

  switch(ast_id(opt->check.frame->method))
  {
    case TK_NEW:
      pony_assert(ast_id(ast_child(ast)) == TK_THIS);
      break;

    case TK_BE:
      pony_assert(is_none(body_type));
      break;

    default:
    {
      errorframe_t info = NULL;

      // If the experession is a local or parameter, auto-consume
      ast_t* r_type = NULL;
      if (is_local_or_param(body))
      {
          r_type = consume_type(body_type, TK_NONE, false, NULL, opt);
          if (r_type != NULL)
          {
            // n.b. r_type should almost never be NULL
            // But it might be due to current unsoundness of generics.
            // Until we get a #stable cap constriant or otherwise,
            // we might reify a generic so that we have e.g. iso^ variables.
            body_type = r_type;
          }
      }
      if(!is_subtype(body_type, type, &info, opt))
      {
        bool narrowed_ok = false;
        ast_t* method_body = opt->check.frame->method_body;

        // Apply narrowings outer-to-inner so the innermost (most specific) wins.
        ast_t* iftype_nodes[32];
        size_t iftype_count = 0;
        ast_t* walk = ast_parent(ast);

        while(walk != NULL && walk != method_body)
        {
          if(ast_id(walk) == TK_IFTYPE)
          {
            pony_assert(iftype_count < 32);
            iftype_nodes[iftype_count++] = walk;
          }
          walk = ast_parent(walk);
        }

        ast_t* narrowed = ast_dup(type);

        if(iftype_count > 0)
        {
          for(size_t i = iftype_count; i > 0; i--)
          {
            ast_t* tps = typeparam_narrowing_store(iftype_nodes[i - 1]);
            if(ast_id(tps) != TK_NONE)
              typeparam_narrow(narrowed, tps);
          }

          if(is_subtype(body_type, narrowed, NULL, opt))
          {
            narrowed_ok = true;
            errorframe_discard(&info);
          }
        }

        // An iftype that is the returned value can fit where its own type
        // doesn't, when each branch fits.
        if(!narrowed_ok)
          narrowed_ok = iftype_retype_to_fit(opt, body, narrowed, &info);

        ast_free_unattached(narrowed);

        if(!narrowed_ok)
        {
          errorframe_t frame = NULL;
          ast_t* last = ast_childlast(body);
          ast_error_frame(&frame, last,
            "returned value isn't the return type");
          ast_error_frame(&frame, type, "function return type: %s",
            ast_print_type(type, opt->strtab));
          ast_error_frame(&frame, body_type, "returned value type: %s",
            ast_print_type(body_type, opt->strtab));
          errorframe_append(&frame, &info);
          errorframe_report(&frame, opt->check.errors);
          ok = false;
        }
      }

      if (r_type != NULL) {
        ast_free_unattached(r_type);
      }
    }
  }

  return ok;
}

bool expr_location(pass_opt_t* opt, ast_t* ast)
{
  ast_settype(ast, type_builtin(opt, ast, "SourceLoc"));
  return true;
}

bool iftype_condition_holds(pass_opt_t* opt, ast_t* sub, ast_t* super)
{
  return is_subtype_constraint(sub, super, NULL, opt);
}

ast_t* iftype_decided_branch(pass_opt_t* opt, ast_t* iftype_set)
{
  pony_assert(ast_id(iftype_set) == TK_IFTYPE_SET);
  AST_GET_CHILDREN(iftype_set, left_control, right);
  AST_GET_CHILDREN(left_control, sub, super, left);

  if(type_mentions_typeparam(sub) || type_mentions_typeparam(super))
    return NULL;

  return iftype_condition_holds(opt, sub, super) ? left : right;
}
