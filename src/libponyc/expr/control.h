#ifndef EXPR_CONTROL_H
#define EXPR_CONTROL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/** Call this for an expression that jumps away on every path. Returns false
 * after an error if code that the user wrote follows it in its sequence.
 */
bool check_code_after_jump(pass_opt_t* opt, ast_t* ast);

bool expr_seq(pass_opt_t* opt, ast_t* ast);
bool expr_if(pass_opt_t* opt, ast_t* ast);
bool expr_iftype(pass_opt_t* opt, ast_t* ast);

/**
 * Gives the control-flow expression `control` one type in place of a union of
 * bare types alone, when the program uses the expression's value:
 * - If the branches have one bare signature, the type is the bare lambda type
 *   of that signature. A signature whose method name is private has no bare
 *   lambda type, and the next rule applies to it.
 * - Otherwise, if every branch fits the type that the expression's context
 *   expects, such as the declared type of the local that takes the value, the
 *   type is that type.
 * - Otherwise the branches can't combine. Returns false with an error
 *   reported.
 * Also returns false, with an error reported, if the new type fails a pass.
 * When it returns false, the type of `control` isn't valid, and the caller
 * must replace it. Returns true, with the type unchanged, when the program
 * doesn't use the value and for any other type, including one with a literal
 * branch: a literal's type isn't bare, so those branches can't combine.
 */
bool control_combine_bare_branches(pass_opt_t* opt, ast_t* control);

/**
 * Stores in `*nodes` the TK_IFTYPE nodes whose then branches hold `ast`, from
 * the innermost out to `method_body`, and returns how many there are. Free
 * the array with control_free_iftypes.
 */
size_t control_enclosing_iftypes(ast_t* ast, ast_t* method_body,
  ast_t*** nodes);

void control_free_iftypes(ast_t** nodes, size_t count);

/**
 * Set AST_FLAG_JUMPS_AWAY on `ast` when every path through it jumps away,
 * judged from its children's flags. The refer pass sets the flag before types
 * exist, so it never flags an exhaustive match that has no else clause:
 * expr_match flags an exhaustive match whose cases all jump away, and this
 * flags the expressions around it. It only adds the flag. Call it on a node
 * after the expr pass checks the node's children and before it checks the
 * node, so that check sees the flag. The rules are the refer pass's (refer_seq,
 * refer_if, refer_iftype, refer_cases, refer_try_statuses,
 * refer_disposing_block, refer_while_statuses and refer_repeat_statuses in
 * pass/refer.c), except that a try also jumps away when its body does and
 * nothing reaches its implicit else (try_has_else). A rule that flags less
 * leaves an expression without a type;
 * one that flags more reports code that can run as unreachable.
 */
void control_flag_jumps_away(ast_t* ast);

/**
 * Whether `type`, the type that the control-flow expression `control` forms
 * from its branches, is a valid type for its value. A union or intersection
 * with a struct or bare member is not. Returns true when the program doesn't
 * use the value. Reports an error at `control` if `report_errors` is set.
 */
bool control_type_members_ok(pass_opt_t* opt, ast_t* control, ast_t* type,
  bool report_errors);

/**
 * Whether the control-flow expression `control` has a valid type for its value.
 * Returns true if its own type is valid (control_type_members_ok). An iftype
 * whose own type isn't valid, such as one with branches of different struct
 * types, can still go directly to a declared type, such as the type of a local.
 * If each branch fits that type, and the value isn't an FFI argument, sets the
 * type of the iftype to it and returns true. In every other case, reports an
 * error and returns false, and the caller must replace the type of `control`.
 */
bool control_value_type_ok(pass_opt_t* opt, ast_t* control);

/**
 * Whether `value` is an iftype, possibly in parentheses, whose branches each
 * fit `target`, a declared type, when the then branch is checked with the
 * condition's narrowings in `target` and the else branch without them. The
 * iftype's own type is written without its narrowings, so it can fail to fit
 * where each branch fits: `iftype A <: U8 then a else b end`
 * fits `A`, but its type `(U8 | A)` doesn't. On success, sets the type of the
 * iftype and of each sequence around it to `target`, so the taken branch's
 * value is converted to `target`, and discards `errorf`. If `value` is an
 * iftype that doesn't fit, replaces `errorf` with why its first failing
 * branch doesn't, and a nested iftype in a branch checked before that one
 * keeps `target` as its type. `errorf` can be NULL. A branch that is a
 * constructor call can fit once it is recovered (recovered_newref_type).
 * `bare_arg` is as for value_type_fits.
 */
bool iftype_retype_to_fit(pass_opt_t* opt, ast_t* value, ast_t* target,
  bool bare_arg, errorframe_t* errorf);

/**
 * A check of `type`, the type of a value, against `context`, such as whether
 * the value is safe to write into a receiver of type `context`.
 */
typedef bool (*value_type_check_t)(ast_t* context, ast_t* type,
  pass_opt_t* opt);

/**
 * Whether `value`, of type `type`, passes `check`. An iftype also passes when
 * the type of each branch does. A branch's type can be more precise than the
 * declared type that the iftype was given.
 *
 * `newref_recovered` is whether constructor calls in the branches count as
 * recovered to the capability of the declared type. Pass false for an argument
 * written in a call: by the language's rules, the receiver is recovered first,
 * so the argument still has the capability that its constructor gives. With
 * false, `type` isn't enough for an iftype with a branch that fits the declared
 * type only because its constructor call is recovered.
 */
bool value_type_safe(pass_opt_t* opt, ast_t* value, ast_t* type,
  bool newref_recovered, value_type_check_t check, ast_t* context);

/**
 * `type`, the type of `value` in the then branch of the iftype `owner`,
 * written for use outside the branch (typeparam_write_outside). `result` is
 * the expression outside the branch that takes the value, such as the iftype,
 * a loop, or another control structure. When no type outside the branch
 * describes the value and the result is used, returns NULL, and reports an
 * error if `report` is set. An unused result can't carry the value anywhere,
 * so then the type is written with each narrowing as its parent.
 */
ast_t* iftype_write_branch_type(pass_opt_t* opt, ast_t* type,
  ast_t* owner, ast_t* value, ast_t* result, bool report);

/**
 * `type`, the type of `value` at `from`, written for use outside each iftype
 * whose then branch holds `from`, below `stop`, innermost first, as
 * iftype_write_branch_type writes it. NULL if one of them returns NULL.
 */
ast_t* iftype_write_leaving(pass_opt_t* opt, ast_t* type, ast_t* from,
  ast_t* stop, ast_t* value, ast_t* result, bool report);
bool expr_while(pass_opt_t* opt, ast_t* ast);
bool expr_repeat(pass_opt_t* opt, ast_t* ast);

/**
 * Whether the condition of the repeat loop `ast` is statically reachable. The
 * body runs first, so the condition can run only when the body falls through
 * or contains a continue targeting the loop. Final after the expr pass visits
 * the body: the expr pass can flag a body as jumping away when the refer pass
 * did not.
 */
bool repeat_cond_reached(ast_t* ast);

/**
 * Whether `loop_part` is the statically unreachable condition of a repeat
 * `loop`. Final after the expr pass visits the loop body.
 */
bool repeat_in_unreached_cond(ast_t* loop, ast_t* loop_part);

/**
 * Whether `ast` is in the statically unreachable condition of a repeat loop, in
 * the method or field initialiser that `ast` is in. Final after the expr pass
 * visits the loop bodies.
 */
bool in_unreached_repeat_cond(ast_t* ast);

/**
 * Whether something can run the else clause of the repeat loop `ast`: a
 * statically reachable continue or valueless break that targets the loop. If
 * not, a written else clause is an error, and the implicit else None isn't part
 * of the program. Final after the expr pass visits the condition.
 */
bool repeat_has_else(ast_t* ast);

/**
 * Whether `ast` can raise an error where it is written, by itself and not in a
 * child. Every error point is marked: an FFI call can't be partial, and a
 * default argument can't raise an error.
 */
bool is_error_point(ast_t* ast);

/**
 * As repeat_has_else, for a try: the implicit else None of a `try ... then`
 * counts as present only when the body has a statically reachable error point.
 * Final after the expr pass visits the body: it can flag the body of a repeat
 * in it as jumping away, and then that loop's condition can't raise an error.
 */
bool try_has_else(ast_t* ast);
bool expr_try(pass_opt_t* opt, ast_t* ast);
bool expr_disposing_block(pass_opt_t* opt, ast_t* ast);
bool expr_recover(pass_opt_t* opt, ast_t* ast);
bool expr_break(pass_opt_t* opt, ast_t* ast);
bool expr_return(pass_opt_t* opt, ast_t* ast);
bool expr_error(pass_opt_t* opt, ast_t* ast);
bool expr_compile_error(pass_opt_t* opt, ast_t* ast);
bool expr_location(pass_opt_t* opt, ast_t* ast);

/** Whether an iftype condition with no type parameters and no `this` viewpoint
 * left in it holds, so that its then branch runs.
 */
bool iftype_condition_holds(pass_opt_t* opt, ast_t* sub, ast_t* super);

/** For an iftype set whose condition names no type parameter and has no `this`
 * viewpoint, the branch that runs, by iftype_condition_holds. NULL for any
 * other condition.
 */
ast_t* iftype_decided_branch(pass_opt_t* opt, ast_t* iftype_set);

PONY_EXTERN_C_END

#endif
