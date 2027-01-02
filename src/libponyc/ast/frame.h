#ifndef FRAME_H
#define FRAME_H

#include "ast.h"

PONY_EXTERN_C_BEGIN

typedef struct errors_t errors_t;

typedef struct typecheck_frame_t
{
  ast_t* module;
  ast_t* file;
  ast_t* type;
  ast_t* constraint;
  ast_t* provides;
  ast_t* method;
  ast_t* def_arg;
  ast_t* method_body;
  ast_t* method_params;
  ast_t* method_type;
  ast_t* method_guard;
  ast_t* ffi_type;
  ast_t* local_type;
  ast_t* as_type;
  ast_t* the_case;
  ast_t* pattern;
  ast_t* loop;
  ast_t* loop_cond;
  ast_t* loop_body;
  ast_t* loop_else;
  ast_t* try_expr;
  ast_t* recover;
  ast_t* ifdef_cond;
  ast_t* ifdef_clause;
  // In the type of an object literal, the condition of the `ifdef` that the
  // literal is written in, a child of program_literal_ifdef's node.
  // `ifdef_cond` has only the ones in the literal.
  ast_t* literal_ifdef_cond;
  ast_t* iftype_constraint;
  // Code under a narrowing condition: an iftype's then branch, or a guarded
  // method's body or default argument. While a type is written for the code
  // outside an iftype, that iftype, so its own condition doesn't count.
  ast_t* iftype_body;

  struct typecheck_frame_t* prev;
} typecheck_frame_t;

typedef struct typecheck_stats_t
{
  size_t names_count;
  size_t default_caps_count;
} typecheck_stats_t;

typedef struct typecheck_t
{
  typecheck_frame_t* frame;
  typecheck_stats_t stats;
  errors_t* errors;
  // Set when the expr pass returns AST_FATAL, even if the code that ran a
  // nested check then turned that result into AST_ERROR or false. The expr
  // pass stops on every later node of the same program.
  bool expr_fatal;
  /// True once the compiler couldn't decide whether a type parameter's
  /// constraint allows only one capability (see capset_status_t).
  bool undecided_caps;

  /// Set while a copy of a type is checked only to compare it. An undecided
  /// viewpoint isn't an error then, because the type itself gets that error.
  bool ignore_undecided_views;

  // The traits and interfaces whose expr pass is running (innermost first);
  // the anonymous classes made while a default argument was checked, waiting
  // for that check to finish, in the order they were made; and whether those
  // classes are being finished now.
  astlist_t* trait_checks;
  astlist_t* deferred;
  bool draining;

  // Parameters whose default argument is being checked, innermost first.
  astlist_t* default_checks;
} typecheck_t;

bool frame_push(typecheck_t* t, ast_t* ast);

void frame_pop(typecheck_t* t);

/** Reset per-program expr-pass walk state and free any leftover lists. */
void typecheck_reset(typecheck_t* t);

/** The traits and interfaces whose check (the expr pass on the entity) is
 * running. An anonymous class made from a literal in a trait's text doesn't
 * start the check of a trait it provides that is running already.
 */
void typecheck_trait_check_begin(typecheck_t* t, ast_t* entity);
void typecheck_trait_check_end(typecheck_t* t, ast_t* entity);

/** Whether the check of this trait or interface has begun and not ended. */
bool typecheck_trait_check_in_progress(typecheck_t* t, ast_t* entity);

/** Default argument checks, innermost first. */
void typecheck_default_check_begin(typecheck_t* t, ast_t* param);
bool typecheck_default_check_end(typecheck_t* t, ast_t* param);
bool typecheck_default_check_in_progress(typecheck_t* t, ast_t* param);
bool typecheck_any_default_check(typecheck_t* t);
astlist_t* typecheck_default_checks(typecheck_t* t);

/** The queue of anonymous classes made while a default argument was checked,
 * waiting for that check to finish. typecheck_next_deferred removes and
 * returns the first class waiting, or NULL when none is. The draining flag is
 * set while the waiting classes are being checked.
 */
void typecheck_defer_class(typecheck_t* t, ast_t* entity);
ast_t* typecheck_next_deferred(typecheck_t* t);
bool typecheck_draining(typecheck_t* t);
void typecheck_set_draining(typecheck_t* t, bool draining);

// The condition of a `while` or `repeat`.
ast_t* frame_loop_cond(ast_t* loop);

// The condition or body of the innermost `while` or `repeat` around the current
// node, or NULL if there is none. A `break` or `continue` there targets that
// loop. A loop's `else` clause is part of the enclosing loop's condition or
// body.
ast_t* frame_loop_part(typecheck_t* t);

PONY_EXTERN_C_END

#endif
