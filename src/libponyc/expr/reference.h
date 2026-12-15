#ifndef EXPR_REFERENCE_H
#define EXPR_REFERENCE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/frame.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool expr_provides(pass_opt_t* opt, ast_t* ast);
bool expr_param(pass_opt_t* opt, ast_t* ast);
bool expr_field(pass_opt_t* opt, ast_t* ast);
bool expr_fieldref(pass_opt_t* opt, ast_t* ast, ast_t* find, token_id tid);
bool expr_typeref(pass_opt_t* opt, ast_t** astp);
bool expr_dontcare(pass_opt_t* opt, ast_t* ast);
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

// Whether `def`, a local or parameter of type `type`, is defined outside the
// recover that encloses the current expression, and `type` isn't sendable.
bool reads_outer_non_sendable(pass_opt_t* opt, ast_t* def, ast_t* type);

// Returns `type` as a tag with no ephemeral, recording the change at `pos`.
// Frees `type` unless it is attached.
ast_t* recover_outer_tag(ast_t* type, ast_t* pos);

// Whether `ast` is `this`, a local or parameter defined outside the recover
// expression that encloses it, or a tuple element or chain result of one.
// False outside a recover expression.
bool is_outer_reference(pass_opt_t* opt, ast_t* ast);

// The type of `ast`, a tuple element or chain result: `type` as tag when
// `ast` is a non-sendable outer reference (is_outer_reference) and not a
// receiver that keeps its type, else `type`. A receiver keeps its type
// directly under a `.` or `.>`, and in parentheses under a field read or
// tuple element read. Frees `type` unless it is attached or returned.
ast_t* recover_outer_value(pass_opt_t* opt, ast_t* ast, ast_t* type);

// Whether the method being checked is a `_final` on a class or trait, where
// `this` is `tag` except as the receiver of a direct field read.
bool final_restricts_this(pass_opt_t* opt);

// In a class's `_final`, the type a read of the field `name` produces, given
// the field's unadapted type `f_type` and its viewpoint-adapted type
// `adapted`: `adapted` for a `primitive` field, `Pointer[A] tag` for a
// `Pointer[A]` field. Reports an error at `pos` and returns NULL for any other
// field. Frees `adapted` unless it returns it.
ast_t* final_field_read_type(pass_opt_t* opt, ast_t* pos, const char* name,
  ast_t* f_type, ast_t* adapted);

// Adds a note to `frame` when `expr` is `this`, or a read of a `Pointer` field
// of `this`, made a `tag` by a class's or trait's `_final`.
void final_tag_note(pass_opt_t* opt, errorframe_t* frame, ast_t* expr);

PONY_EXTERN_C_END

#endif
