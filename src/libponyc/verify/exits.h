#ifndef VERIFY_EXITS_H
#define VERIFY_EXITS_H

#include <platform.h>
#include "../ast/ast.h"
#include "../expr/control.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// How an expression can end, and which parts of it can run, when type arguments
// decide which branches of an iftype run. The AST_FLAG_JUMPS_AWAY flag and the
// ones like it are for all type arguments.

typedef enum exit_t
{
  EXIT_COMPLETES = 1 << 0,
  EXIT_ERROR = 1 << 1,
  EXIT_RETURN = 1 << 2,
  // These three are for the innermost loop that has the expression in its body
  // or its condition.
  EXIT_BREAK = 1 << 3,
  EXIT_BREAK_VALUE = 1 << 4,
  EXIT_CONTINUE = 1 << 5
} exit_t;

// The results so far, for one set of type arguments. Start with a NULL pointer.
// The functions below allocate it.
typedef struct exits_memo_t exits_memo_t;

typedef struct exits_ctx_t
{
  pass_opt_t* opt;
  // Where the results are kept. Free it with exits_memo_free.
  exits_memo_t** memo;
  // Selects the branches of an iftype that can run. That's at least one. With
  // the same `memo`, it must always select the same ones.
  iftype_branches_fn_t pick_branches;
  // Passed to `pick_branches`.
  void* arg;
} exits_ctx_t;

/**
 * The ways that `ast`, an expression, can end if it runs, as a set of exit_t.
 * It can have too many of them, but never too few. Doesn't look at the code of
 * the methods that `ast` calls.
 */
uint32_t exits_of(exits_ctx_t* ctx, ast_t* ast);

/**
 * Whether `part`, a child of an expression, can run if the closest expression
 * around it does. That's the call for an argument, and the match for a case.
 * For the pattern, the guard and the body of a case, it's whether they can run
 * if the case does. False means that `part` never runs. True can be wrong: it's
 * also the result for a branch of an iftype that `pick_branches` doesn't
 * select, so the caller has to select the branches itself.
 */
bool exits_part_runs(exits_ctx_t* ctx, ast_t* part);

void exits_memo_free(exits_memo_t** memo);

PONY_EXTERN_C_END

#endif
