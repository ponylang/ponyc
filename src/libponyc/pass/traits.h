#ifndef PASS_TRAITS_H
#define PASS_TRAITS_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../pkg/program.h"

PONY_EXTERN_C_BEGIN

/** Process traits provided by each actor, class and data class, adding the
 * required methods.
 */
ast_result_t pass_traits(ast_t** astp, pass_opt_t* options);

typedef enum
{
  SIMPLIFY_OK,
  SIMPLIFY_IN_PROGRESS,
  SIMPLIFY_ERROR
} simplify_status_t;

/** Simplify inherited iftype method specializations on `ast` (either a
 * TK_PROGRAM or a single entity) after PASS_TRAITS builds entity member tables.
 */
bool simplify_inherited_methodgroups(ast_t* ast, pass_opt_t* opt);

/** Canonicalize explicit capabilities against declared constraints, reject
 * non-`val` explicit capabilities on type parameters whose constraints allow
 * bare types, and verify inherited multi-source signatures on `ast`
 * (TK_PROGRAM, TK_MODULE, TK_FILE, or a single entity) after PASS_TRAITS.
 */
bool canonicalize_declared_caps(ast_t* ast, pass_opt_t* opt);

/** Simplify member `(entity, name)` on demand before a subtype or guard check
 * reads it, keeping results independent of declaration order. `name` must be
 * an interned string from stringtab.
 */
simplify_status_t traits_simplify_member_if_needed(ast_t* entity,
  const char* name, pass_opt_t* opt);

/** The internal annotation on a class made from a literal written in a
 * trait's or interface's own text. A class made from a literal in ordinary
 * code doesn't have it.
 */
#define ANON_TRAIT_ANNOTATION "ponyint_anon_trait"

/** The internal annotation on an anonymous type that gets no eq and ne when
 * it is a primitive. Code that looks up eq on a primitive has to allow for
 * one that has none.
 */
#define NO_COMPARABLE_ANNOTATION "ponyint_no_comparable"

/** The internal annotation on a provided method: a method of a type that is
 * written in a trait or interface the type provides. That is a method whose
 * body is written there or, if it has no body or an ambiguous one, whose
 * signature is. The method is checked once, where it is written. The
 * checked method is attached to the type after the expr pass
 * (attach_provided_bodies).
 */
#define PROVIDED_ANNOTATION "ponyint_provided"

/** The internal annotation on a default argument copied into a call.
 * Matched by `AST._is_omitted_argument` in
 * `tools/lib/ponylang/pony_compiler/pony_compiler/ast.pony` and by
 * `SignatureHelp._is_default` in
 * `tools/pony-lsp/workspace/signature_help.pony`.
 */
#define COPIED_DEFAULT_ANNOTATION "ponyint_copied_default"

/** Whether a call evaluates a default argument for its argument `arg`: a copy
 * of one, or a TK_OMITTEDARG when more than one method can run, the method is
 * in a TK_METHODGROUP, or it is the method of a partial application's lambda,
 * which passes the omitted argument on. An expanded `__loc` isn't one.
 */
bool arg_is_omitted(ast_t* arg, strtable_t* strtab);

/** Whether a method is marked as provided (PROVIDED_ANNOTATION): it is
 * checked where it is written, and any body is attached later. A type whose
 * traits pass failed has no marked methods, unless it is a class made from a
 * literal written in a trait's methods; use method_written_in_trait to ask
 * whether a method is written in a trait regardless.
 */
bool is_provided_method(ast_t* method, pass_opt_t* opt);

/** Whether `method` of `entity` is written in a trait or interface other
 * than `entity`: its body or, if it has no body or an ambiguous one, its
 * signature. This holds whether or not the method is marked as provided and
 * whether or not a body has been attached to `entity` yet.
 */
bool method_written_in_trait(ast_t* entity, ast_t* method);

/** The type that holds a method, whether or not the method is in a method
 * group, or NULL.
 */
ast_t* method_entity(ast_t* method);

/** Hold back the errors of a check of a method that depends on the type
 * providing it, as errors_hold does. Holds don't nest. Call
 * release_provided_errors on every path.
 */
void hold_provided_errors(pass_opt_t* opt);

/** Give each error reported since hold_provided_errors, in a check of `method`
 * that depends on `entity` providing it, the note "in method 'M' inherited by
 * C from T", at the provides entry the method arrived through. The errors of a
 * method that is `entity`'s own get no note. Then end the hold, as
 * errors_release does.
 */
void release_provided_errors(ast_t* entity, ast_t* method, pass_opt_t* opt);

/** Attach to each type of the program the methods it is provided, as checked
 * where they are written, in place of the unchecked copies the traits pass
 * made: the checked signature and body of each method with a body, and, in a
 * trait or interface, the checked signature of each abstract method, of each
 * method with an ambiguous body, and of each method that it takes under two
 * sets of type arguments. Call it after the expr pass. Later calls on the same
 * program return the first call's result.
 */
bool attach_provided_bodies(ast_t* program, pass_opt_t* opt);

/** The method that provided_signature_source returns, if it has a body, or else
 * NULL. NULL also for a method with an ambiguous body, unless it has
 * AST_FLAG_CANT_RUN. Then it's the first method with a body. The type can have no body for the method even if the
 * result has one: when it takes the method under two sets of type arguments, or
 * when the method has AST_FLAG_OVERRIDDEN_DEFAULT or AST_FLAG_CANT_RUN.
 */
ast_t* provided_source(ast_t* method, pass_opt_t* opt);

/** For a provided method, the method of the trait it is written in, which
 * holds its signature and default arguments. It can be abstract. For a method
 * with an ambiguous body, it's the one that the type took first, as written.
 * NULL for the type's own methods.
 */
ast_t* provided_signature_source(ast_t* method, pass_opt_t* opt);

/** For a provided method, all methods that its signature comes from, as
 * written. They can have different default arguments. Free the list with
 * astlist_free. NULL for the type's own methods.
 */
astlist_t* provided_signature_sources(ast_t* method, pass_opt_t* opt);

/** Replace the default argument of a parameter of a provided method with the
 * default of the same parameter in the method that provided_signature_source
 * returns, checked there, reified with the type arguments the provider gives
 * its trait.
 */
bool take_provided_default(ast_t* method, ast_t* param, pass_opt_t* opt);

/** Whether `def` is a definition bound where a name is written: a type, a
 * type alias, a package, or a type parameter (rather than a local, a
 * parameter, a field, or a method).
 */
bool is_written_binding(ast_t* def);

/** Whether `ast` starts a nested scope whose locals belong to another entity
 * or a copied default argument and must not be checked against the enclosing
 * entity's members.
 */
bool is_shadow_walk_boundary(ast_t* ast, pass_opt_t* opt);

/** Return the bodyless closed template stored on `trait` (a `TK_TRAIT` or
 * `TK_INTERFACE`) for `method`, or NULL if `trait` has no template for it.
 */
ast_t* trait_template(ast_t* trait, ast_t* method);

/** Free a trait or interface node's template map (`data`), if non-NULL. */
void trait_templates_free(void* data);

/** Check local declarations in `ast` (past `PASS_SCOPE`) against `entity`'s
 * fields and methods (past `PASS_TRAITS`), stopping at
 * `is_shadow_walk_boundary`. Reports errors and returns false on any clash.
 */
bool check_entity_shadowing(ast_t* ast, ast_t* entity, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
