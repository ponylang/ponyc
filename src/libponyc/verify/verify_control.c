#include "verify_control.h"
#include "../expr/control.h"
#include "../expr/match.h"
#include "ponyassert.h"

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
bool verify_try(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_TRY) || (ast_id(ast) == TK_TRY_NO_CHECK));
  AST_GET_CHILDREN(ast, body, else_clause, then_clause);

  // Doesn't inherit error from the body.
  if(ast_canerror(else_clause) || ast_canerror(then_clause))
    ast_seterror(ast);

  if(ast_cansend(body) || ast_cansend(else_clause) || ast_cansend(then_clause))
    ast_setsend(ast);

  if(ast_mightsend(body) || ast_mightsend(else_clause) ||
    ast_mightsend(then_clause))
    ast_setmightsend(ast);

  // It has to be possible for the left side to result in an error.
  if((ast_id(ast) != TK_TRY_NO_CHECK) && !ast_canerror(body))
  {
    ast_error(opt->check.errors, body,
      "try expression never results in an error");
    return false;
  }

  return true;
}

void verify_repeat(ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_REPEAT);
  AST_GET_CHILDREN(ast, body, cond, else_clause);
  ast_inheritflags_from(ast, body);

  // Checks of errors and sends go from a node to the children with the flags, so
  // a condition that nothing runs must not have them.
  if(repeat_cond_reached(ast))
    ast_inheritflags_from(ast, cond);
  else
    ast_clearflag(cond,
      AST_FLAG_CAN_ERROR | AST_FLAG_CAN_SEND | AST_FLAG_MIGHT_SEND);

  if(repeat_has_else(ast))
    ast_inheritflags_from(ast, else_clause);
}

bool verify_disposing_block(ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_DISPOSING_BLOCK);
  AST_GET_CHILDREN(ast, body, dispose_clause);

  if(ast_canerror(body))
    ast_seterror(ast);

  if(ast_cansend(body) || ast_cansend(dispose_clause))
    ast_setsend(ast);

  if(ast_mightsend(body) || ast_mightsend(dispose_clause))
    ast_setmightsend(ast);

  return true;
}

static bool matches_type_alone(ast_t* pattern, void* arg)
{
  return case_expr_matches_type_alone((pass_opt_t*)arg, pattern);
}

void verify_case(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CASE);
  ast_inheritflags(ast);

  // The eq method of a value that matches on its type alone doesn't send.
  if(!visit_value_patterns(ast_child(ast), matches_type_alone, opt))
    ast_setmightsend(ast);
}
