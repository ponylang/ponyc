#include "completeness.h"
#include "traits.h"
#include "../expr/call.h"
#include "../verify/shortcircuit.h"

ast_result_t pass_pre_completeness(ast_t** astp, pass_opt_t* options)
{
  // Check each method once, where it is written. A provided method's copy in
  // a type that takes it from a trait or interface is the same code.
  if(is_provided_method(*astp, options))
    return AST_IGNORE;

  return AST_OK;
}

ast_result_t pass_completeness(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;
  size_t errors_before = errors_get_count(options->check.errors);
  bool ok = true;

  switch(ast_id(ast))
  {
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      ok = verify_short_circuit_fun(options, ast);
      break;

    case TK_PARAM:
    {
      // The original default argument is checked where it is written.
      ast_t* def_arg = ast_childidx(ast, 2);

      if(!is_partial_application_default(def_arg))
        ok = verify_short_circuit_param(options, def_arg);
      break;
    }

    default: {}
  }

  // The error count check in ast_passes_run fails the build, so a failed
  // check must have recorded an error.
  if(!ok && (errors_get_count(options->check.errors) == errors_before))
    ast_error(options->check.errors, ast,
      "internal error: the variable-state check failed without reporting why");

  // Return AST_OK so that verify still runs and reports its own errors for the
  // same code.
  return AST_OK;
}
