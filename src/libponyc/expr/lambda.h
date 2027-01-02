#ifndef EXPR_LAMBDA_H
#define EXPR_LAMBDA_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/typeparam.h"

PONY_EXTERN_C_BEGIN

/** Marks an object literal that expr_lambda made from a lambda, and the class
 * made from it.
 * Matched by `Literals.is_lambda` in `tools/pony-lsp/literals.pony`; if this
 * string drifts, the call hierarchy shows a lambda as a caller of its own, a
 * range can include a type that isn't written, and a capture list has no inlay
 * hints.
 */
#define LAMBDA_OBJECT_ANNOTATION "ponyint_lambda_object"

/** Marks a lambda or object literal synthesized by partial application, and the
 * class made from it.
 * Matched by `Literals.is_partial_application` in
 * `tools/pony-lsp/literals.pony`. `SignatureHelp._applied_method` in
 * `tools/pony-lsp/workspace/signature_help.pony` also reads the fields, the
 * constructor and `apply` of the class.
 */
#define PARTIAL_APP_ANNOTATION "ponyint_partial_app"

/** Whether `type`, which can be NULL, is the type made for a partial application
 * or for `__loc`. The names in it come from the target method or from the
 * compiler, not from the file it is in, so they don't clash with each other or
 * with the names in the file.
 */
bool has_generated_names(ast_t* type, pass_opt_t* opt);

/** Marks nested field-binding sequences emitted when lowering a literal with
 * declared fields or discarded capture values.
 * Matched by `AST._is_literal_fields_seq` in
 * `tools/lib/ponylang/pony_compiler/pony_compiler/ast.pony` and
 * `Literals.is_part` in `tools/pony-lsp/literals.pony`; if this string drifts,
 * both always return false.
 */
#define LITERAL_FIELDS_ANNOTATION "ponyint_literal_fields"

/** Marks synthetic nodes generated inside a LITERAL_FIELDS_ANNOTATION sequence
 * (`let $tmp: T`, `let/var f = consume $tmp`, the `TK_LET`/`TK_VAR` binding
 * `f`, and the `consume f` constructor argument).
 * Matched by `AST._is_synthetic_literal_field_node` and
 * `AST.literal_field_def` in
 * `tools/lib/ponylang/pony_compiler/pony_compiler/ast.pony`, and by
 * `FieldInitializer._literal_field` in
 * `tools/pony-lsp/field_initializer.pony`; if this string drifts, they always
 * return false / None. `Literals.passes_value` in
 * `tools/pony-lsp/literals.pony` matches it too, and then the selection can grow
 * from an initializer to the whole literal.
 */
#define LITERAL_FIELD_BINDING_ANNOTATION "ponyint_literal_field_binding"

/** Marks a sequence that holds only a reference to a variable that a literal
 * captures by name. That is a lambda capture without a value, or an outer
 * variable used in the literal's methods or in an actor literal's field
 * initialisers. If the variable is a field without a value, the error at the
 * reference says that the literal can't capture the field.
 * Matched by `Literals.passes_value` in `tools/pony-lsp/literals.pony`; if
 * this string drifts, the selection in pony-lsp grows from the first use of the
 * variable to the whole literal. _BindingGroups in
 * tools/pony-lsp/workspace/_resolve_ast_target.pony also matches it.
 * A mismatch leaves uses in the literal unchanged on rename.
 */
#define NAMED_CAPTURE_ANNOTATION "ponyint_named_capture"

/** Marks the member that the refer pass adds to an actor object literal for an
 * outer variable, or a field path from one such as `h.b`, that one of the
 * literal's field initialisers consumes. A path from a variable that they also
 * consume gets no member. The member's initialiser is the consume, which runs
 * where the literal is written. The expr pass replaces the member with a
 * parameter of the actor's `create` and marks that parameter too.
 */
#define CONSUMING_CAPTURE_ANNOTATION "ponyint_consuming_capture"

/** Marks the field that holds a lambda's capture whose type the compiler
 * inferred.
 */
#define INFERRED_CAPTURE_ANNOTATION "ponyint_inferred_capture"

bool expr_lambdacapture(pass_opt_t* opt, ast_t* ast);

/** Make the type parameter that stands for the `this` of the method that is
 * being checked, in the type of a literal in that method. It has no parent.
 * `from` is where it is, and `nice_name` is what it prints as.
 */
ast_t* make_enclosing_this_param(pass_opt_t* opt, ast_t* from,
  const char* name, const char* nice_name);

/** Replace each `this` below `ast` that is an enclosing method's
 * (mark_enclosing_this) with a reference to `param`.
 */
void name_enclosing_this(pass_opt_t* opt, ast_t* ast, ast_t* param);

/** Undo name_enclosing_this. */
void unname_enclosing_this(ast_t* ast, ast_t* param);

/** Whether `fn` is a box function that could be a ref function instead. A
 * _final method must be box, and so must a function with `this->` in its text.
 */
bool can_be_ref_method(ast_t* fn);

/** The receiver capabilities that would have to be ref to make something valid:
 * of the method that an expression is in, and of the method around the literal
 * that captured the value. NULL if it doesn't have to change. Use only the
 * positions.
 */
typedef struct ref_change_t
{
  ast_t* own;
  ast_t* captured;
} ref_change_t;

typedef bool (*ref_change_test_fn)(pass_opt_t* opt, ast_t* type, void* data);

/** Find the smallest change from box to ref that makes `expr`, of type `type`,
 * valid. `works` returns whether it is valid with the type that it gets.
 * Returns false if no such change helps. A value that a literal captured from a
 * box method of another literal doesn't show where it came from
 * (captured_through_this), so this returns false for it.
 */
bool find_ref_change(pass_opt_t* opt, ast_t* expr, ast_t* type,
  ref_change_test_fn works, void* data, ref_change_t* change);

/** Add notes that name the change from find_ref_change that makes the value of
 * `expr`, which has type `type`, a subtype of `target`.
 */
void value_ref_change_note(pass_opt_t* opt, errorframe_t* frame, ast_t* expr,
  ast_t* type, ast_t* target);

/** The type of the field that a literal at `scope` gets for a captured value of
 * type `type`, when the capture has no written type. NULL if the literal's
 * class, which is outside the iftypes around `scope`, can't name the type, or
 * if it isn't known. `*fault` is then as for typeparam_write_outside, and
 * `fault` can be NULL. The result can also be an error type. The caller
 * marks any enclosing `this` (mark_enclosing_this) when moving the type into
 * the literal's class. The caller owns the type.
 */
ast_t* captured_value_type(pass_opt_t* opt, ast_t* type, ast_t* scope,
  leaving_fault_t* fault);

bool expr_lambda(pass_opt_t* opt, ast_t** astp);

bool expr_object(pass_opt_t* opt, ast_t** astp);

/** Returns whether the object literal `literal` declares or inherits a
 * behaviour, which makes it an actor. An actor literal's field initialisers
 * run in its constructors, not where the literal is written. Call at or after
 * PASS_REFER, once named traits, interfaces and type aliases have finished
 * PASS_TRAITS.
 */
bool object_literal_is_actor(ast_t* literal);

/** Returns the dotted name of `term`, the operand of a consume, when it is a
 * variable `x` or a field path `x.f.g`: "x" or "x.f.g". The variable's part is
 * its nice name. Sets `root` to the TK_ID of the variable. Returns NULL for any
 * other operand.
 */
const char* literal_consume_path(pass_opt_t* opt, ast_t* term, ast_t** root);

/** Returns whether the binding `def` is a variable a literal can capture: a
 * local, a parameter, a match capture, a lambda capture or a field.
 */
bool is_capturable_def(ast_t* def);

/** Returns whether `def` is a pre-lowering lambda capture or a field declared
 * directly on an object literal.
 */
bool is_literal_field_def(ast_t* def);

/** Returns the canonical `TK_LAMBDACAPTURE`/`TK_FVAR`/`TK_FLET`/`TK_EMBED`
 * declaration backing `decl` across both pre- and post-lowering ASTs, or NULL
 * if `decl` is not a literal field or lambda capture binding.
 */
ast_t* literal_field_for_decl(pass_opt_t* opt, ast_t* decl);

/** For a synthetic literal-field binding (`let/var f = consume $t`) whose
 * left-hand side carries `LITERAL_FIELD_BINDING_ANNOTATION` with
 * `TK_INFERTYPE`, copy the consumed temporary's exact type onto `assign_ast`'s
 * left-hand side so `infer_locals` does not simplify intersection types.
 */
void expr_assign_literal_field_type(pass_opt_t* opt, ast_t* assign_ast);

/** Finish the anonymous classes made while a default argument was checked,
 * once no default argument check is running (program_defer_class).
 */
bool drain_deferred_classes(pass_opt_t* opt, ast_t* ast);

/** Add to `names` the name of each method an object literal inherits from the
 * traits and interfaces its `provides` list names. It works before the
 * literal's types are resolved, and skips a name it can't resolve.
 */
void literal_add_provided_method_names(symtab_t* names, ast_t* provides);

PONY_EXTERN_C_END

#endif
