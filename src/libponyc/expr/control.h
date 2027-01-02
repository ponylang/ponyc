#ifndef EXPR_CONTROL_H
#define EXPR_CONTROL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/guard.h"
#include "../type/reify.h"

PONY_EXTERN_C_BEGIN

typedef struct newref_target_cache_t newref_target_cache_t;

/** Call this for an expression that jumps away on every path. Returns false
 * after an error if code that the user wrote follows it in its sequence.
 */
bool check_code_after_jump(pass_opt_t* opt, ast_t* ast);

bool expr_seq(pass_opt_t* opt, ast_t* ast);
bool expr_if(pass_opt_t* opt, ast_t* ast);
bool expr_iftype(pass_opt_t* opt, ast_t* ast);

/**
 * Gives the control-flow expression `control` one type in place of a union of
 * bare types alone, when the program uses the expression's value.
 * If the branches have the same method name, and statically equivalent
 * parameter and result types, the type is a bare lambda type with that
 * signature. If the branches are written with different types, it's the one
 * that the context expects, if there is exactly one and the value isn't an
 * argument of a call. Otherwise it's the one that the first branch is written
 * with.
 *
 * Returns false, with an error reported, if the method name is private, because
 * no bare lambda type has such a name, or if the new type fails a pass. Then
 * the type of `control` isn't valid, and the caller must replace it. In every
 * other case, returns true. The type of `control` is unchanged if the branches
 * have different signatures, or if ponyc can't decide whether they do or which
 * type the context expects. control_value_type_ok checks that type.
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
 * Narrows `type` in place using each TK_IFTYPE whose then branch holds `from`
 * between `from` and `stop`; when nested `iftype` branches narrow the same
 * type parameter, the innermost narrowing takes effect. Stops at the enclosing
 * method boundary (including when `stop` is NULL). Does nothing when
 * `from == stop`.
 */
void control_narrow_by_enclosing_iftypes(ast_t* type, ast_t* from, ast_t* stop);

/**
 * Set AST_FLAG_JUMPS_AWAY on `ast` when every path through it jumps away,
 * judged from its children's flags. It only adds the flag. Does nothing for a
 * match: refer_match (pass/refer.c) and expr_match flag those.
 *
 * The refer pass calls it before types exist, when it can't tell that a match
 * without an else clause is exhaustive. The expr pass calls it again on each
 * node, after it checks the node's children and before it checks the node, so
 * that the expressions around such a match get the flag too.
 * may_jump_away_in_expr_pass (expr/infer.c) must find each expression that gets
 * the flag only in the expr pass, or valid calls can fail type argument
 * inference.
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
 * Returns false and reports an error if the value of `control` is used and the
 * compiler can't tell which members of its type are redundant
 * (type_union_is_undecided). Returns true for an `elseif`, because the check of
 * the whole `if` covers it, and for a type with an intersection that isn't
 * valid, which has its own error.
 */
bool control_union_decided(pass_opt_t* opt, ast_t* control);

/**
 * Whether the control-flow expression `control` has a valid type for its value.
 * Returns false and reports an error if control_union_decided does, unless the
 * type is a union of only bare types. Otherwise, returns true if its own type
 * is valid (control_type_members_ok). If its type is a union with a struct
 * member, and the value is the result of a `recover` that lifts the members to
 * a valid type, sets the type of `control` to that valid type and returns true.
 * The value can also be an element of a tuple that is the result, but then only
 * a `recover` to val, box or tag does this. An iftype whose own type isn't
 * valid, such as one with branches of different struct types or bare lambda
 * types, can still go directly to a declared type, such as the type of a local
 * or a fixed parameter of a declared FFI call. Another control expression, or
 * an iftype that goes to the declared type through one, can go there too
 * (outside FFI calls and partial applications) if its union has a struct member
 * and no ordinary (non-struct, non-bare) members, automatic constructor
 * recovery on its branches eliminates the forbidden union, and the resulting
 * type fits that declared type. Then the resulting type is the type of
 * `control`. The type of a parameter can name a type parameter that still has
 * to be inferred. If no part of that type can be used before then, if the union
 * doesn't go away for the part that can, or if the call is a partial
 * application, returns true for any union that has a struct member and no
 * ordinary members, and for an iftype with any union of only bare types, and
 * leaves the type of `control` unchanged. control_finish_arg checks it later.
 * If `control` is an iftype whose type is still TK_LITERAL and that goes
 * directly to a declared type or a call parameter, leaves its type unchanged
 * and returns true so literal coercion rechecks `control` once its literal
 * branches have types. Otherwise, if `control` is an iftype that goes directly
 * to a declared type and each branch fits that type, sets the type of `control`
 * to it and returns true. If `control` is an iftype that is an argument of a
 * call on a union, there might not be one declared type, because the types that
 * the union's members take can't always be combined. If each branch then fits
 * each of those types, returns true and leaves the type of `control` as it is,
 * although it isn't valid. In every other case, reports an error and returns
 * false, and the caller must replace the type of `control`.
 */
bool control_value_type_ok(pass_opt_t* opt, ast_t* control);

/**
 * Runs control_value_type_ok again for each control-flow expression that can
 * give `arg`, an argument of a call, its value. Before the type arguments of
 * the call are inferred, control_value_type_ok can accept a union of structs or
 * of bare lambda types that isn't a valid type, because the type of the
 * parameter isn't known yet. Call this once the call has its type arguments,
 * and before the type of `arg` is checked against the type of the parameter.
 * This can replace the type of `arg` and free the old type, so read
 * ast_type(arg) again afterwards. Returns false if an error is reported.
 */
bool control_finish_arg(pass_opt_t* opt, ast_t* arg);

/**
 * How each branch of a control-flow expression is checked against its target
 * type.
 */
typedef enum
{
  CONTROL_FIT_NORMAL,
  CONTROL_FIT_BARE,
  CONTROL_FIT_FFI,

  // As CONTROL_FIT_NORMAL and CONTROL_FIT_BARE, for a target that is the type
  // that one member of a union takes, when the types that the members take
  // can't be combined into one. Constructor calls aren't recovered then.
  CONTROL_FIT_MEMBER,
  CONTROL_FIT_BARE_MEMBER
} control_fit_t;

/**
 * Whether `type` is the type of a control expression with a branch that has no
 * value, or of an assignment that has none.
 */
bool may_have_no_value(ast_t* type);

/**
 * The iftype that is `value` itself, through any sequences that end in it, such
 * as parentheses. NULL if `value` isn't an iftype.
 */
ast_t* iftype_of_value(ast_t* value);

/**
 * Whether `value` is a control-flow expression (iftype, if, ifdef, match, try,
 * with/disposing block, while, or repeat), possibly in sequences, whose
 * non-jumping value-producing branches (and loop break values) each fit
 * `target`, a declared type. For direct iftype chains (not enclosed in a
 * non-iftype control expression), the then branch is checked with the
 * condition's narrowings in `target` and the else branch without them. An
 * enclosed iftype doesn't narrow `target`, and the type of each of its values
 * must fit as it is outside that iftype. The same goes for the value of a
 * `break` and each iftype between the `break` and its loop. On success (a
 * branch with no type is ignored if an error is already reported), sets the
 * type of the control expression, any nested control expressions checked along
 * the way, and each sequence around them to `target`, and discards `errorf`.
 * When `value` fails to fit, replaces `*errorf` with the first failing branch's
 * error only if `value` is a top-level iftype or `*errorf` is NULL; otherwise
 * leaves `*errorf` unchanged. `errorf` can be NULL. For CONTROL_FIT_NORMAL and
 * CONTROL_FIT_BARE, a branch that is a constructor call can fit once it is
 * recovered (recovered_newref_type). CONTROL_FIT_BARE and
 * CONTROL_FIT_BARE_MEMBER also use the bare-call `Pointer[None]` rule
 * (value_type_fits). CONTROL_FIT_FFI applies only to direct `iftype`
 * expressions, uses the FFI `Pointer[None]` rule (ffi_void_star_param), rejects
 * a branch that ffi_type_ok rejects, does not recover constructor calls, and on
 * success sets AST_FLAG_FFI_BRANCHES on matched TK_IFTYPE_SET nodes. It always
 * checks the branches of a nested direct `iftype`, also if its type fits.
 */
bool control_retype_to_fit(pass_opt_t* opt, ast_t* value, ast_t* target,
  control_fit_t fit, errorframe_t* errorf);

typedef enum
{
  CONTROL_VALUE_FIT_OK,
  CONTROL_VALUE_FIT_NO,
  CONTROL_VALUE_FIT_ERROR
} control_value_fit_t;

/**
 * Like control_retype_to_fit, with explicit control over indeterminate target
 * error reporting (`try_only` suppresses reporting). Returns
 * CONTROL_VALUE_FIT_OK when the branches fit, CONTROL_VALUE_FIT_ERROR when an
 * indeterminate constructor-recovery error was reported, or
 * CONTROL_VALUE_FIT_NO otherwise.
 */
control_value_fit_t control_retype_to_fit_ex(pass_opt_t* opt, ast_t* value,
  ast_t* target, control_fit_t fit, bool try_only, errorframe_t* errorf);

/**
 * Whether `value` is a control-flow expression, possibly in sequences, that has
 * a value whose type outside an iftype is too large to work out
 * (typeparam_write_outside). It can be a value of a nested control-flow
 * expression. A number literal can't take its type from the other values then,
 * because the type that they have here isn't the one that they should have.
 * With `report`, reports an error for the first one.
 */
bool control_value_too_large(pass_opt_t* opt, ast_t* value, bool report);

/**
 * Like control_retype_to_fit_ex for a top-level `iftype` expression, without
 * changing the type or flags of `value` or any nested control expression.
 */
control_value_fit_t iftype_fits_ex(pass_opt_t* opt, ast_t* value,
  ast_t* target, control_fit_t fit, bool try_only, errorframe_t* errorf);

/**
 * Checks non-jumping value-producing branches of `control` for direct
 * constructor-call leaves whose target capability check against `target` is
 * indeterminate, reporting a compile error and returning false if one is.
 * `outer` is the outermost non-iftype control-flow expression around `control`
 * (as in branch_check_t), or NULL if none.
 */
bool control_check_newref_indeterminate_in(pass_opt_t* opt, ast_t* control,
  ast_t* target, ast_t* outer);

/**
 * Like control_check_newref_indeterminate_in for `value` at top level
 * (`outer == NULL`). Returns true immediately when `value` is not a
 * control-flow expression.
 */
bool control_check_newref_indeterminate(pass_opt_t* opt, ast_t* value,
  ast_t* target);

/**
 * `type`, the type of a value at `from`, as it is outside each iftype around
 * `from`, up to and including `outer` if that is an iftype. `outer` is an
 * expression around `from`. If it is NULL, the result is `type`. NULL if the
 * value has no type there. The caller frees the result if it isn't `type`.
 */
ast_t* type_at_outer(pass_opt_t* opt, ast_t* type, ast_t* from, ast_t* outer);

/**
 * Checks a branch of a control-flow expression. `then_branch` is the innermost
 * iftype then branch, `branch` itself or one around it, whose condition narrows
 * the type that `branch` must fit, or NULL if there is none. The condition of
 * an iftype inside another kind of control-flow expression doesn't narrow it.
 * `outer` is the outermost control-flow expression around `branch` in the
 * checked value that isn't an iftype, or NULL if there is none. The type that
 * has to fit is the one that `branch` has at `outer` (see type_at_outer).
 */
typedef bool (*branch_check_t)(pass_opt_t* opt, ast_t* branch,
  ast_t* then_branch, ast_t* outer, void* ctx);

/**
 * Whether `value` is a control-flow expression, possibly in sequences, and
 * `check` returns true for each branch (and loop break value). If it returns
 * false for a branch that is a control-flow expression itself, each branch of
 * that expression has to pass instead. control_retype_to_fit checks the same
 * branches for CONTROL_FIT_NORMAL and CONTROL_FIT_BARE. This doesn't call
 * `check` for a branch that jumps away, has an error that is already reported,
 * or is a literal that such an error left without a type.
 */
bool control_check_branches(pass_opt_t* opt, ast_t* value, branch_check_t check,
  void* ctx);

/**
 * The note for a value that doesn't fit, but would if it were consumed.
 */
#define EPHEMERAL_CAP_HINT \
  "this would be possible if the subcap were more ephemeral. " \
  "Perhaps you meant to consume this variable"

/**
 * The type that `value` would have if it consumed each variable that its value
 * comes from: `value` itself, an element of a tuple, the operand of a recover,
 * the receiver of a method chain, or the value of a branch or a `break`. A
 * field counts only if the assignment around it gives it a new value, because
 * nothing else can consume a field. NULL if there is no such variable. If
 * `target` isn't NULL, a branch that is a constructor call has the type that
 * automatic recovery gives it for `target` (recovered_newref_type). The caller
 * frees the result with ast_free_unattached.
 */
ast_t* consumed_value_type(pass_opt_t* opt, ast_t* value, ast_t* target);

/**
 * Whether `value`, which has the type `type`, fits `target` because of what the
 * constraints of the type parameters say together (fits_by_constraints). Call
 * it after every other way for the value to fit. If the value fits, discards
 * `errorf`, which can be NULL. If the compiler can't tell, adds a note to it.
 */
bool value_fits_by_constraints(pass_opt_t* opt, ast_t* value, ast_t* type,
  ast_t* target, errorframe_t* errorf);

/**
 * Whether `type`, a type that `value` could have, fits `target`: is_subtype or
 * value_fits_by_constraints. Only the second one changes `errorf`.
 */
bool value_fits_type(pass_opt_t* opt, ast_t* value, ast_t* type,
  ast_t* target, errorframe_t* errorf);

/**
 * Adds EPHEMERAL_CAP_HINT to `errorf` if `value`, which doesn't fit `target`,
 * would fit with its consumed_value_type (value_fits_type). Adds nothing for an
 * iftype. The caller must already have checked its branches with
 * control_or_newref_fits or control_retype_to_fit, which add the note to the
 * branches that need it.
 */
void suggest_consume(pass_opt_t* opt, ast_t* value, ast_t* target,
  errorframe_t* errorf);

/**
 * Checks whether `value` (whose current type is `*value_type`) fits `target`
 * via direct subtyping (checking `unnarrowed_target` first for diagnostics
 * when non-NULL, then `target`), automatic constructor recovery, optional
 * `assume_complete_this` when `check_complete_this` is true (updating
 * `*value_type` if applied), control-flow branch retyping, or what the
 * constraints say together (value_fits_by_constraints). Also checks
 * already-fitting direct constructor calls and control-flow expressions for
 * indeterminate constructor-recovery targets.
 *
 * Returns CONTROL_VALUE_FIT_OK when `value` fits (discarding `errorf`),
 * CONTROL_VALUE_FIT_ERROR when an indeterminate constructor-recovery error was
 * reported (discarding `errorf`), or CONTROL_VALUE_FIT_NO otherwise (leaving
 * subtyping diagnostics in `errorf`).
 */
control_value_fit_t control_or_newref_fits(pass_opt_t* opt, ast_t* value,
  ast_t** value_type, ast_t* target, ast_t* unnarrowed_target,
  bool check_complete_this, errorframe_t* errorf);

/**
 * Like control_or_newref_fits, reusing `target_cache` across sibling checks
 * sharing `(target, target_pos)` (using `value` when `target_pos` is NULL).
 */
control_value_fit_t control_or_newref_fits_cached(pass_opt_t* opt,
  ast_t* value, ast_t** value_type, ast_t* target, ast_t* unnarrowed_target,
  ast_t* target_pos, bool check_complete_this,
  newref_target_cache_t* target_cache, errorframe_t* errorf);

/**
 * Whether iftype_mark_declared_target marked `value`, an iftype (possibly in
 * sequences), or an iftype in any nested non-jumping branch of it.
 */
bool iftype_used_declared_target(ast_t* value);

/**
 * Whether `value`, an iftype (possibly in sequences), or an iftype in any
 * nested non-jumping branch of it, got a type that isn't valid because its call
 * had no type argument for the parameter yet. iftype_used_declared_target is
 * true for it too.
 */
bool iftype_waits_for_typearg(ast_t* value);

/**
 * Whether `type`, the type that a value goes to, is an intersection that a
 * value can't have: it isn't valid, or it can't be consumed. The parameter of a
 * call on a union has such a type if the types that the union's members take
 * can't be combined. An argument then has to fit each member of the
 * intersection. `consumed` is what consume_type gives for `type`, or NULL.
 */
bool param_types_dont_combine(pass_opt_t* opt, ast_t* type, ast_t* consumed);

/**
 * Record that `ast` (when it is a `TK_IFTYPE_SET`) had no valid type of its
 * own, but its branches fit its declared target, or each of the types that the
 * members of a union take, or it waits for a type argument
 * (iftype_waits_for_typearg).
 */
void iftype_mark_declared_target(ast_t* ast);

/**
 * Set AST_FLAG_IFTYPE_TAKEN_BRANCH on the TK_IFTYPE_SET that `value` ends in
 * (through any sequences) and on any nested non-jumping branch that ends in
 * one, so reach and codegen use the taken branch's type and value instead of
 * the iftype's overall type.
 */
void iftype_mark_taken_branch(ast_t* value);

/**
 * Resolve `value` through any TK_IFTYPE_SET nodes (possibly wrapped in TK_SEQ)
 * marked with AST_FLAG_IFTYPE_TAKEN_BRANCH to the taken branch node under
 * `reify`. Returns `value` unchanged if it does not end in a flagged iftype.
 * When the subtype check for a condition stops before it has an answer: if
 * `undecided` is non-NULL, records the condition's subtype node in `*undecided`
 * (if not already set) and returns NULL; if `undecided` is NULL, an undecided
 * condition fails an assertion (pass NULL only when every condition has an
 * answer).
 */
ast_t* iftype_taken_branch_value(deferred_reification_t* reify, ast_t* value,
  ast_t** undecided, pass_opt_t* opt);

/**
 * A check of `type`, the type of a value, against `context`, such as whether
 * the value is safe to write into a receiver of type `context`. `target` is as
 * for value_type_safe. `type` can be NULL if `target` isn't. The check then
 * passes only if every value that fits `target` is safe. Returns
 * GUARD_REL_INDETERMINATE if ponyc can't tell. A check for an assignment
 * returns GUARD_REL_NO instead.
 */
typedef guard_rel_t (*value_type_check_t)(ast_t* context, ast_t* target,
  ast_t* type, pass_opt_t* opt);

/**
 * Whether `value`, of type `type`, passes `check`. For a control-flow
 * expression other than an iftype, the type that its branches form has to pass,
 * or else every non-jumping value-producing branch (and loop break value). A
 * branch with no type is ignored if an error is already reported.
 *
 * If `value` is an iftype, the type of the whole iftype doesn't count: every
 * branch has to pass on its own.
 *
 * `target` is the declared type of the left side of an assignment. If the left
 * side is a tuple, `target` is a tuple type. The value has to fit `target`. In
 * each branch of an iftype, `check` gets `target` with the narrowings of that
 * branch. The narrowings of an iftype inside another control-flow expression
 * don't count. A constructor call counts with the capability that it recovers
 * to for `target`, but not if it's an element of a tuple.
 *
 * `target` is NULL for an argument written in a call. By the language's rules,
 * the receiver is recovered before the constructor calls in an argument are, so
 * those have the capability that the constructor gives.
 *
 * Returns GUARD_REL_INDETERMINATE if the result depends on a `check` that ponyc
 * can't tell about.
 */
guard_rel_t value_type_safe(pass_opt_t* opt, ast_t* value, ast_t* type,
  ast_t* target, value_type_check_t check, ast_t* context);

/**
 * value_type_safe for an element of a tuple that is an argument. An iftype in a
 * tuple can't fit the parameter branch by branch, so it's enough if the type
 * that its branches form passes `check`.
 */
guard_rel_t tuple_elem_type_safe(pass_opt_t* opt, ast_t* value, ast_t* type,
  value_type_check_t check, ast_t* context);

/**
 * `type`, the type of `value` in the then branch of the iftype `owner`, written
 * for use outside the branch (typeparam_write_outside). `result` is the
 * expression outside the branch that takes the value, such as the iftype, a
 * loop, or another control structure. If `result` is an iftype, a part of the
 * value that no type outside the branch describes, or whose type there isn't
 * known (leaving_type_unknown), gets the declared type that it goes directly
 * to, if it fits that in the branch. For a part whose type isn't known, the
 * parameter of a call isn't a declared type if the call still has to infer its
 * type argument, or if the call is a partial application.
 *
 * If the value is an argument of a call on a union whose members take types
 * that can't be combined, there is no such type. If the value fits each of
 * those types in the branch, the type is then written with each narrowing as
 * its parent, although that isn't a valid type. It's also written that way,
 * without a check that the value fits, for an argument whose parameter names a
 * type parameter that the call has no type argument for yet
 * (iftype_waits_for_typearg), unless the type isn't known. In every other
 * case without such a type, if the result is used, returns NULL, and reports an
 * error if `report` is set. An unused result can't carry the value anywhere, so
 * then the type is also written with each narrowing as its parent.
 */
ast_t* iftype_write_branch_type(pass_opt_t* opt, ast_t* type,
  ast_t* owner, ast_t* value, ast_t* result, bool report);

/**
 * `type`, the type of `value` at `from`, written for use outside each iftype
 * whose then branch holds `from`, below `stop`, innermost first, as
 * iftype_write_branch_type writes it. NULL if one of them returns NULL. When
 * `allow_declared` is false, uses neither the declared target nor the types
 * that the members of a union take (use for subexpression or trial checks).
 * When `used_declared` is non-NULL, sets `*used_declared` to true if any step
 * uses one of these or waits for a type argument (never clears it). When it is
 * NULL, a step that would have to wait gives NULL.
 */
ast_t* iftype_write_leaving(pass_opt_t* opt, ast_t* type, ast_t* from,
  ast_t* stop, ast_t* value, ast_t* result, bool allow_declared, bool report,
  bool* used_declared);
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

/**
 * Whether other code runs after `value` is evaluated and before it is used:
 * the then clause of a try, the dispose calls of a with block, or the
 * condition of a loop. Checks only `ast_parent(value)`, which must be one of
 * those control structures, a `TK_BREAK`, or a `TK_RETURN` (for `TK_BREAK` or
 * `TK_RETURN`, also checks enclosing cleanup blocks crossed by the jump).
 * Returns false for any other parent, even if `value` is the last expression
 * of a branch that has such code after it.
 */
bool code_runs_after(pass_opt_t* opt, ast_t* value);

/**
 * Callback for `for_each_control_branch`. `branch` is a value-position branch
 * or `break` value expression of the control structure; `narrowing_store` is
 * the `typeparam_narrowing_store` for a `TK_IFTYPE_SET` `then` branch, or NULL
 * otherwise. Return true to continue visiting remaining branches, or false to
 * stop early.
 */
typedef bool (*control_branch_fn_t)(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* ctx);

/**
 * The control-flow expression that is `value` itself, through any sequences
 * that end in it. Excludes synthetic `as` matches and `TK_RECOVER`. Returns
 * NULL otherwise.
 */
ast_t* control_of_value(ast_t* value, pass_opt_t* opt);

/**
 * Invokes `on_branch` non-recursively on each value-position branch and
 * valued loop `break` expression of `control` (skipping absent `match` `else`
 * clauses, unreachable `try` and `repeat` `else` clauses, and unreached
 * `repeat` conditions). Still invokes `on_branch` for branches with
 * `AST_FLAG_JUMPS_AWAY` or typecheck errors; callbacks must filter those
 * themselves. Stops early and returns false on the first callback that returns
 * false; returns true if every callback returns true.
 */
bool for_each_control_branch(pass_opt_t* opt, ast_t* control,
  control_branch_fn_t on_branch, void* ctx);

/**
 * `value` is a branch of a control structure, or the value of a break or a
 * return. Aliases its type if other code runs after it is evaluated and before
 * it is used, such as the then clause of a try. That code can move an iso or a
 * trn into a val. An ephemeral type stays ephemeral. False if the type can't be
 * aliased.
 */
bool alias_if_code_follows(pass_opt_t* opt, ast_t* value);
bool expr_disposing_block(pass_opt_t* opt, ast_t* ast);
bool expr_recover(pass_opt_t* opt, ast_t* ast);
bool expr_break(pass_opt_t* opt, ast_t* ast);
bool expr_return(pass_opt_t* opt, ast_t* ast);
bool expr_error(pass_opt_t* opt, ast_t* ast);
bool expr_compile_error(pass_opt_t* opt, ast_t* ast);
bool expr_location(pass_opt_t* opt, ast_t* ast);

/** Whether an iftype condition with no type parameters and no `this` viewpoint
 * left in it holds, so that its then branch runs. If the subtype check stops
 * before it has an answer, sets `stopped` and returns false. The condition can
 * still hold then, so don't take the else branch.
 */
bool iftype_condition_holds(pass_opt_t* opt, ast_t* sub, ast_t* super,
  bool* stopped);

/** For an iftype set whose condition names no type parameter and has no `this`
 * viewpoint, the branch that runs, by iftype_condition_holds. NULL for any
 * other condition, and if the check stops before it has an answer.
 */
ast_t* iftype_decided_branch(pass_opt_t* opt, ast_t* iftype_set);

/**
 * Whether `type`, the type of an assignment's target, is a declared type or a
 * tuple with one in it.
 */
bool has_declared_part(ast_t* type);

/**
 * Whether `type`, the type of an assignment's target, is a tuple with an
 * element, at any depth, that has no declared type, such as a `_`.
 */
bool has_undeclared_element(ast_t* type);

/**
 * Whether `ast` is an `elseif` of an iftype, with what follows it. That's a
 * TK_IFTYPE_SET of its own. An iftype in an `else` is in a TK_SEQ.
 */
bool iftype_is_elseif(ast_t* ast);

/**
 * Whether `control` is an `elseif` of an `if`, an `ifdef` or an `iftype`, with
 * what follows it. That's a node of its own, and the else clause of the node
 * before it. An `if` in an `else` is in a TK_SEQ. An `ifdef` can have become a
 * TK_IF (resolve_ifdef).
 */
bool control_is_elseif(ast_t* control);

/**
 * Whether the value of `ast`, an iftype, is an operand of `is` or `isnt` or a
 * value pattern in a match, also in a tuple, a `recover` or another control
 * expression. The other operand can give its literals a type that not all of
 * its branches have.
 */
bool iftype_has_peer(ast_t* ast);

/**
 * The types that the branches of `control`, a control expression, give to a
 * literal in another branch: a union of the type of each branch outside of
 * `control`, as literal_drop_number_supertypes returns it. If the value of a
 * branch is a control expression too, its branches count, and not its type. A
 * type that isn't valid outside is left out, or is a `_` if it's the type of a
 * tuple element. One that ponyc can't decide is a TK_NONE. A declared type for
 * the value of `control` makes no difference. A value that still has a literal
 * without a type is left out, and so is a nested control expression that may
 * have no value. The members of the union can be equivalent, or not valid
 * together, so it's only good for a check of each member. NULL if there are
 * none. The caller frees the result with ast_free_unattached.
 *
 * `pattern` is the type of the tuple that the value of `control` is assigned
 * to, if has_undeclared_element is true for it, or NULL. Where it has a tuple,
 * a type parameter that stands for a tuple in a branch gives the types of that
 * tuple's elements. Everywhere else it gives its own type outside.
 */
ast_t* control_sibling_types(pass_opt_t* opt, ast_t* control, ast_t* pattern);

/**
 * Whether `type`, the type of a value with a part that ponyc can't decide,
 * counts for the caller of control_report_undecided.
 */
typedef bool (*undecided_part_fn)(pass_opt_t* opt, ast_t* type, void* env);

/**
 * Reports an error for `literal`, which gets its type from the other values of
 * `control`, if ponyc can't decide the type that one of those has outside an
 * iftype. `pattern` is as for control_sibling_types. Only a part for which
 * `needs` returns true counts. `needs` gets the type of the value with a `_`
 * for each other part that ponyc can't decide.
 * Returns false, and reports nothing, if there is none. Returns true without an
 * error if the part is from the value of a `break` that has that error already.
 */
bool control_report_undecided(pass_opt_t* opt, ast_t* control, ast_t* pattern,
  ast_t* literal, undecided_part_fn needs, void* env);

/**
 * Selects which branches of `iftype_set` to inspect (`*first` and `*second`,
 * either or both NULL).
 */
typedef void (*iftype_branches_fn_t)(ast_t* iftype_set, ast_t** first,
  ast_t** second, void* ctx);

/**
 * Callback for a concrete bare lambda that `expr` can give C. `type` is its
 * type, and `method` is the name of its method. `substituted` is whether `type`
 * comes from a type argument in `reify`. If not, it's the type that `expr` has,
 * without `reify` applied. Return false to stop visiting.
 */
typedef bool (*ffi_bare_lambda_fn_t)(ast_t* expr, ast_t* type,
  const char* method, bool substituted, void* ctx);

/**
 * Callback for `expr`, which can give C a bare lambda for some type arguments.
 * `type` is the part of its type that decides it: a type parameter that
 * typeparam_can_be_bare accepts, or an alias that can't be unfolded. Return
 * false to stop visiting.
 */
typedef bool (*ffi_open_value_fn_t)(ast_t* expr, ast_t* type, void* ctx);

/**
 * Callback that returns whether something holds for `ast`, a part of an
 * argument of an FFI call. See `runs` and `completes` in ffi_arg_visitor_t.
 */
typedef bool (*ffi_part_fn_t)(ast_t* ast, void* ctx);

typedef struct ffi_arg_visitor_t
{
  // The type arguments to apply to the types in the argument, or NULL to use
  // those types as they are.
  deferred_reification_t* reify;
  iftype_branches_fn_t pick_branches;
  ffi_bare_lambda_fn_t on_lambda;
  ffi_open_value_fn_t on_open;
  // `runs` returns whether a part can run if the expression around it does.
  // `completes` returns whether an expression can complete. Set both to NULL to
  // use only what the definition says for all type arguments.
  ffi_part_fn_t runs;
  ffi_part_fn_t completes;
  void* ctx;
} ffi_arg_visitor_t;

/**
 * Whether `type`, a TK_TYPEPARAMREF, has to be treated as a possible bare
 * lambda. That's so for each type parameter written in the builtin package,
 * also in a type's copy of a method that it takes from a trait there.
 *
 * typeparam_takes accepts only some of those, and builtin code mustn't pass an
 * accepted one on as a type argument for another one. ponyc doesn't check that,
 * so this doesn't rely on it inside builtin. It does rely on it for a type
 * parameter in another package, such as that of a type's own version of a
 * method in a builtin trait.
 */
bool typeparam_can_be_bare(ast_t* type);

/**
 * Visits the values that `arg`, an argument of an FFI call, can give C, if
 * their types are bare or can be for some type arguments. Goes into sequences,
 * `iftype`, `recover`, `with`, `if`, `ifdef`, `try`, `match`, `while`,
 * `repeat`, and loop `break` values. `pick_branches` selects the branches of an
 * `iftype`. Leaves out a value if `runs` or `completes` returns false for an
 * expression that has to run or complete before C gets it. Calls `on_lambda` or
 * `on_open` for any other expression, once for each part of its type that it
 * applies to. Returns false if one of those two returns false.
 */
bool control_visit_ffi_arg_bare_lambdas(pass_opt_t* opt, ast_t* arg,
  const ffi_arg_visitor_t* visitor);

PONY_EXTERN_C_END

#endif
