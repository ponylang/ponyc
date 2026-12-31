#ifndef EXPR_REFERENCE_H
#define EXPR_REFERENCE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/frame.h"
#include "../pass/pass.h"
#include "../type/guard.h"

PONY_EXTERN_C_BEGIN

bool expr_provides(pass_opt_t* opt, ast_t* ast);
bool expr_param(pass_opt_t* opt, ast_t* ast);
bool expr_field(pass_opt_t* opt, ast_t* ast);
bool expr_fieldref(pass_opt_t* opt, ast_t* ast, ast_t* find, token_id tid);
bool expr_typeref(pass_opt_t* opt, ast_t** astp);
bool expr_dontcare(pass_opt_t* opt, ast_t* ast);

// Set the type of `local`, a TK_LET, TK_VAR or TK_MATCH_CAPTURE, to `type`.
// Doesn't free `type`.
void set_local_type(ast_t* local, ast_t* type);

bool expr_local(pass_opt_t* opt, ast_t* ast);
bool expr_localref(pass_opt_t* opt, ast_t* ast);
bool expr_paramref(pass_opt_t* opt, ast_t* ast);
bool expr_addressof(pass_opt_t* opt, ast_t* ast);
bool expr_digestof(pass_opt_t* opt, ast_t* ast);
bool expr_this(pass_opt_t* opt, ast_t* ast);
bool expr_tuple(pass_opt_t* opt, ast_t* ast);
bool expr_nominal(pass_opt_t* opt, ast_t** astp);
bool expr_fun(pass_opt_t* opt, ast_t* ast);
bool expr_compile_intrinsic(pass_opt_t* opt, ast_t* ast);

// Whether `ast` has a `this` in the current constructor that is a tag as far
// as the types so far show, but may get its full type once earlier code has
// types. False outside a constructor.
bool has_this_that_may_become_complete(pass_opt_t* opt, ast_t* ast);

// Whether `ast` has a `this` in the current constructor whose completeness
// depends on untyped code outside `ast`. False outside a constructor.
bool has_this_completeness_may_change(pass_opt_t* opt, ast_t* ast);

// The first target of a direct assignment to a field of `this` that runs where
// `ast` is written, or NULL when `ast` has none.
ast_t* find_this_field_assignment(ast_t* ast);

// Whether `ast` contains an unvisited discarded assignment that runs where
// `ast` is written and whose flow_has_previous_value result can change when
// untyped code outside `ast` finishes the expr pass.
bool has_assign_previous_value_may_change(pass_opt_t* opt, ast_t* ast);

// Whether `ast` contains an unvisited expression (`and`, `or`, or `match`
// without an `else` clause) that runs where `ast` is written and whose
// skipping behavior is not yet fixed by the expr pass.
bool has_untyped_skippable(pass_opt_t* opt, ast_t* ast);

// Whether an untyped skippable expression in `earlier` can affect an unvisited
// `this` completeness check or discarded assignment in `target`.
bool untyped_skippable_blocks_expr(pass_opt_t* opt, ast_t* earlier,
  ast_t* target);

// Whether `ast`, the receiver of a call or the left side of an assignment, has
// a `this` that is a tag as far as the types so far show, but that may get its
// full type once `earlier` has types. `earlier` runs before `ast`: it's a list
// of the call's arguments, or the right side of the assignment. For the expr
// pass, before `ast` has types.
bool this_may_become_complete(pass_opt_t* opt, ast_t* ast, ast_t* earlier);

// In a constructor, the expr pass can type a `this` as a tag only because code
// that runs earlier has no types yet (flow_this_incomplete). If `value` is such
// a `this`, itself or as the value of a sequence, gives it the type that it has
// once every field has a value, and returns true. That frees the old type of
// `value`. The flow pass then reports an error if some field may have none. So
// call it only where the program has an error if `value` is a tag.
bool assume_complete_this(pass_opt_t* opt, ast_t* value);

// Whether assume_complete_this would return true. Doesn't change anything.
bool can_assume_complete_this(pass_opt_t* opt, ast_t* value);

// Whether `def`, a local or parameter of type `type`, is defined outside the
// recover that encloses the current expression, and `type` isn't sendable.
bool reads_outer_non_sendable(pass_opt_t* opt, ast_t* def, ast_t* type);

// Returns `type` as a tag with no ephemeral, recording the change at `pos` and
// canonicalizing any single-capability type parameter leaves. Frees `type`
// unless it is attached. Reports an error and returns NULL if the resulting
// type leaves a non-'val' capability on an open type parameter whose
// constraint allows bare types.
ast_t* recover_outer_tag(pass_opt_t* opt, ast_t* type, ast_t* pos);

// Whether `ast` is `this`, a local or parameter defined outside the recover
// expression that encloses it, or a field, tuple element or chain result of one.
// Any other expression inside a recover expression has a sendable value or one
// from inside. False outside a recover expression.
bool is_outer_reference(pass_opt_t* opt, ast_t* ast);

// The type of `ast`, a tuple element or chain result: `type` as tag when
// `ast` is a non-sendable outer reference (is_outer_reference) that isn't the
// receiver of a `.` or `.>`, else `type`. Frees `type` unless it is attached
// or returned. Returns a TK_ERRORTYPE node if converting `type` to `tag` fails
// a bare-type check.
ast_t* recover_outer_value(pass_opt_t* opt, ast_t* ast, ast_t* type);

// Whether `type` loses capability when aliased, because it is or can be iso or
// trn, or because it has a viewpoint that can't be read through. In the method
// being checked, that also depends on what `this` can be. A value of
// `(C iso | C tag)` is a `C tag`, so it keeps its capability. If this can't be
// decided, the caller has to report an error.
guard_rel_t loses_cap_when_aliased(pass_opt_t* opt, ast_t* type);

// Whether no types can satisfy the method's specialization guard together
// with the conditions of the iftypes whose then branches hold `ast`. Also true
// for all code in a literal that is itself at such a place.
bool in_unsatisfiable_specialization(pass_opt_t* opt, ast_t* ast);

// Whether the method being checked is a `_final` on a class or trait, where
// `this` is `tag` except as the receiver of a direct field read.
bool final_restricts_this(pass_opt_t* opt);

// In a class's `_final`, the type a read of the field `name` produces, given
// the field's unadapted type `f_type` and its viewpoint-adapted type
// `adapted`: `adapted` for a field with one `primitive` (one_primitive),
// `Pointer[A] tag` for a `Pointer[A]` field. Reports an error at `pos` and
// returns NULL for any other field. Frees `adapted` unless it returns it.
ast_t* final_field_read_type(pass_opt_t* opt, ast_t* pos, const char* name,
  ast_t* f_type, ast_t* adapted);

// Adds a note to `frame` when `expr` is `this`, or a read of a `Pointer` field
// of `this`, made a `tag` by a class's or trait's `_final`.
void final_tag_note(pass_opt_t* opt, errorframe_t* frame, ast_t* expr);

// `info` holds the notes of a failed type check of `expr`. A value could need
// a consume when its type, or a member of it, isn't ephemeral yet and has the
// capability iso, trn, #send or #any. When `info` holds EPHEMERAL_CAP_HINT and
// `expr` holds a local, a parameter, a match capture or `this` that may
// already have been consumed (flow_maybe_consumed) and that could need a
// consume, adds to `frame` a note at each such reference. The note says that
// the reference may be consumed, and that if it isn't, it may need a consume.
// It looks for these references as the expression itself, as the value of a
// sequence or a recover, and as an element of a tuple. It also removes the
// EPHEMERAL_CAP_HINT notes from `info`, unless another value in `expr` could
// need a consume. When `info` lacks EPHEMERAL_CAP_HINT or `expr` holds no such
// reference, it changes nothing.
void add_maybe_consumed_notes(pass_opt_t* opt, errorframe_t* frame,
  errorframe_t* info, ast_t* expr);

PONY_EXTERN_C_END

#endif
