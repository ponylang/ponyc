#ifndef COMPATTYPE_H
#define COMPATTYPE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "typealias.h"

PONY_EXTERN_C_BEGIN

/**
 * Returns true if these types are locally compatible, false otherwise. This
 * does not examine subtyping at all: it checks rcap local compatibility and,
 * when allow_ephemeral is false, rejects ephemeral resulting capabilities.
 *
 * This is used to check for valid intersection types, since intersection types
 * represent two separate ways to view an object. Even though those views are
 * encapsulated in a single reference, the views must still be locally
 * compatible. When allow_ephemeral is false, returns false if either type
 * yields an ephemeral capability after viewpoint adaptation and normalization
 * (iso^, trn^, #send^, or #any^), even against tag. When allow_ephemeral is
 * true, ephemeral resulting capabilities are allowed, while ephemeral arrow
 * origins still apply during viewpoint adaptation.
 */
bool is_compat_type(ast_t* a, ast_t* b, bool allow_ephemeral, pass_opt_t* opt);

/**
 * As is_compat_type. Skips the pairs of an alias and another type in `*pairs`,
 * and adds the ones that it comes to. If the result is false, `*pairs` can have
 * a pair that isn't compatible, so don't use it again. `*pairs` starts as NULL.
 * The caller frees it with alias_memo_free. Use it for one value of
 * `allow_ephemeral` only.
 */
bool is_compat_type_with(ast_t* a, ast_t* b, bool allow_ephemeral,
  alias_memo_t** pairs, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
