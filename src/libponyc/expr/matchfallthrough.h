#ifndef EXPR_MATCHFALLTHROUGH_H
#define EXPR_MATCHFALLTHROUGH_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/overlap.h"

PONY_EXTERN_C_BEGIN

/**
 * Checks that no case of `match` binds an ephemeral operand, or passes it to
 * eq(), with a capability that can't alias what an earlier case exposed before
 * falling through. Reports and returns false on a conflict. When no conflict
 * is definite, but the check of whether one value can reach both cases of a
 * conflict stopped before it decided, reports that conflict as one that may
 * happen and returns false.
 */
bool check_match_fallthrough(pass_opt_t* opt, ast_t* match);

/**
 * Whether `operand` and `pattern` can share a runtime type, ignoring
 * top-level capabilities. OVERLAP_NO is a proof that they can't.
 * OVERLAP_INDETERMINATE means that a check stopped before it decided, and
 * OVERLAP_MAYBE that no proof was found. Gives OVERLAP_MAYBE for any two
 * same-arity tuples and for an empty-interface operand against a tuple
 * pattern, because earlier elements bind before later ones are checked.
 */
overlap_t match_types_overlap(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
