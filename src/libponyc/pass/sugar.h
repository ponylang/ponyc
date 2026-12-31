#ifndef PASS_SUGAR_H
#define PASS_SUGAR_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Report whether the given member list contains a member with the given name.
bool has_member(ast_t* members, const char* name, pass_opt_t* opt);

// Apply the default receiver capability and return type, if needed, for the
// given function.
void fun_defaults(ast_t* ast, pass_opt_t* opt);

/**
 * Append a None to the body of the function `ast` if its result type is None
 * and a None val is a subtype of it, unless the body ends with an error or a
 * return, or is a compile_intrinsic. Then, if the function has no docstring and
 * its body starts with a string that something follows, make that string the
 * docstring.
 *
 * A second call changes nothing, unless the result type wasn't known to be None
 * at the first call. An alias is known to be None after name resolution, and a
 * viewpoint such as `this->None` or a deferred `T->None` once the flatten pass
 * or post-PASS_TRAITS reduction reduces it.
 */
void sugar_fun_body(ast_t* ast, pass_opt_t* opt);

/**
 * Like sugar_fun_body, but inspects `result` instead of `ast`'s result child
 * so callers can check a reduced copy without mutating `ast`'s return type.
 */
void sugar_fun_body_with_result(ast_t* ast, ast_t* result, pass_opt_t* opt);

// The internal annotation on the object literal expand_location makes, and on
// the type made from it.
// Matched by `Literals.is_location` in `tools/pony-lsp/literals.pony`.
#define LOCATION_ANNOTATION "ponyint_location"

// The internal annotation on the sequence for a clause or a return value that
// isn't written. It has only a `None`, and the position of the token before it.
// Matched by `SourceText.is_added_none` in `tools/pony-lsp/source_text.pony`. If
// the string differs, the code before an `else` that is left out ends before its
// last token in pony-lsp.
#define ADDED_NONE_ANNOTATION "ponyint_added_none"

// The internal annotation on the TK_LET that sugar_for makes for each iterator
// of a for loop. The source can't name that local, so it has the type of the
// iterator expression, also when that's `this` in a method that a type inherits.
#define FOR_ITERATOR_ANNOTATION "ponyint_for_iterator"

// The internal annotation on the sequence with only the has_next call that
// sugar_for makes for an iterator. It is the condition of an `if` or a `while`.
// Matched by `SelectionRanges.is_part_of_loop` in
// `tools/pony-lsp/workspace/selection_ranges.pony`. If the string differs,
// pony-lsp shows code that the source doesn't have.
#define HAS_NEXT_ANNOTATION "ponyint_has_next"

// The internal annotation on a TK_CALL desugared from an infix binary operator.
#define INFIX_BINOP_ANNOTATION "ponyint_infix_binop"

// The internal annotation on a TK_FUNREF whose infix binary operator aliases
// its receiver before evaluating the right operand.
#define INFIX_ALIASED_RECEIVER_ANNOTATION "ponyint_infix_aliased_receiver"

// The internal annotation on an infix Bool and/or TK_CALL that short-circuits
// based on unreified static types.
#define SHORT_CIRCUIT_ANNOTATION "ponyint_short_circuit"

// Create expanded location information about the given node.
// The resulting tree must be caught up with passes and freed by the caller.
ast_t* expand_location(ast_t* location, pass_opt_t* opt);

ast_result_t pass_sugar(ast_t** astp, pass_opt_t* options);

ast_result_t pass_sugar_post(ast_t** astp, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
