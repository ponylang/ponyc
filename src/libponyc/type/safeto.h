#ifndef TYPE_SAFETO_H
#define TYPE_SAFETO_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "cap.h"
#include "guard.h"

PONY_EXTERN_C_BEGIN

// Checks whether `type` is safe to move into or out of `ast`, the left side of
// an assignment. `declared` is the declared type of `ast` (without adaptation),
// with the narrowings of the iftype branch that `type` comes from, if any.
// For a tuple, it's the tuple of the declared types of its elements. For WRITE,
// aliases `type` before checking; for EXTRACT, checks `type` directly. Only
// `declared` counts if `type` is NULL, or if `ast` is a tuple and `type` can't
// be destructured.
bool safe_to_move(ast_t* ast, ast_t* declared, ast_t* type,
  direction direction, pass_opt_t* opt);

// Whether `type` is safe to move into or out of a field of type `field_type`
// (without adaptation) through a receiver of type `receiver_type`. For WRITE,
// aliases `type` before checking; for EXTRACT, checks `type` directly. Only
// `field_type` counts if `type` is NULL.
bool safe_to_move_field(ast_t* receiver_type, ast_t* field_type, ast_t* type,
  direction direction, pass_opt_t* opt);
bool safe_to_mutate(ast_t* ast);

// Whether a field can be written through a receiver of type `type`.
bool receiver_type_mutable(ast_t* type);

// Checks whether `type` is safe to move into or out of `receiver` for
// automatic recovery. Pass `alias_type = true` for call-site arguments and
// `false` for results or declared method parameter types. Returns
// GUARD_REL_INDETERMINATE if ponyc can't tell.
guard_rel_t safe_to_autorecover_3val(ast_t* receiver, ast_t* type,
  direction direction, bool alias_type, pass_opt_t* opt);

// Like safe_to_autorecover_3val, but returns false if ponyc can't tell.
bool safe_to_autorecover(ast_t* receiver, ast_t* type, direction direction,
  bool alias_type, pass_opt_t* opt);

// Whether an alias of a `type` can be written into a receiver with capability
// `cap`, an iso or a trn. Returns GUARD_REL_INDETERMINATE if ponyc can't tell.
guard_rel_t safe_to_write_cap(token_id cap, ast_t* type, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
