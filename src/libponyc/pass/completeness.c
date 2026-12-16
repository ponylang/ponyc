#include "completeness.h"
#include "refer.h"
#include "scope.h"
#include "../expr/lambda.h"
#include "ponyassert.h"

static bool completeness_match(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  pony_assert(ast_id(ast) == TK_MATCH);
  AST_GET_CHILDREN(ast, expr, cases, else_clause);

  size_t branch_count = 0;

  if(!ast_checkflag(cases, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    ast_inheritbranch(ast, cases);
  }

  // An else_clause of TK_NONE doesn't cont as a branch because, we are after
  // exhaustive match checking is done so, an else clause of TK_NONE means that
  // we don't need the else and have an exhaustive match.
  if(ast_id(else_clause) != TK_NONE &&
    !ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    ast_inheritbranch(ast, else_clause);
  }

  // If all branches jump away with no value, then we do too.
  if(branch_count == 0)
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  ast_consolidate_branches(ast, branch_count);

  // Push our symbol status to our parent scope.
  ast_inheritstatus(ast_parent(ast), ast);

  return true;
}

// A field initialiser, or a lambda's capture value, can be its own scope
// (scope_field_init in scope.c), and a lowered field-bearing literal wraps its
// initialisers in LITERAL_FIELDS_ANNOTATION scopes. A sub-expression that
// declares a local is a scope too, and so is such a field initialiser of a
// named type or an actor literal (scope_is_subexpr_scope). The refer pass
// counts a match with no else as a branch that sets nothing. If the match is
// exhaustive, a name from outside that every case sets, such as a field,
// stays undefined in the enclosing scope. Clear its undefinedness there while
// preserving any consume level, and change no other status: the enclosing
// scope already holds the statuses of the code after the scope.
static void completeness_ended_scope(pass_opt_t* opt, ast_t* ast)
{
  if(!scope_is_subexpr_scope(opt, ast) &&
    !ast_has_annotation(ast, LITERAL_FIELDS_ANNOTATION, opt->strtab))
    return;

  refer_propagate_defined_from_scope(opt, ast);
}

ast_result_t pass_completeness(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;

  switch(ast_id(ast))
  {
    case TK_MATCH:
      completeness_match(options, ast); break;
    case TK_SEQ:
      completeness_ended_scope(options, ast); break;
    default:
      {}
  }

  return AST_OK;
}
