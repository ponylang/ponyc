#ifndef TYPE_ISECT_H
#define TYPE_ISECT_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "typealias.h"

PONY_EXTERN_C_BEGIN

typedef enum
{
  // An `&` here is an intersection type.
  ISECT_AMP_TYPE,

  // An `&` here combines constraints, or lists what a type provides.
  ISECT_AMP_CONSTRAINT,

  // An `&` here is part of an enclosing intersection type, which is checked as
  // a whole.
  ISECT_AMP_MEMBER,

  ISECT_AMP_MEANINGS
} isect_amp_t;

/**
 * Gives every member of `isect`, the intersection type of a value, the
 * capability that they have together: `(T1 ref & T2 box)` becomes
 * `(T1 ref & T2 ref)`. Leaves `isect` as it is if a member isn't written as a
 * trait or an interface with one capability, or if no value has all of the
 * capabilities.
 *
 * This needs no subtyping, so the flatten pass can do it before anything reads
 * the type.
 */
void isect_merge_caps(ast_t* isect);

/**
 * Checks the intersection types that `ast`, a TK_ISECTTYPE or a
 * TK_TYPEALIASREF in the tree, puts in the program: every member must be a
 * trait or an interface, and all of them must have the same capability and
 * ephemerality. The flatten pass has called isect_merge_caps for one that the
 * program writes outside of an alias's definition. Reports an error and returns
 * false for one that breaks a rule. An `&` in a provides list or a constraint
 * is not an intersection type, so it passes. An `&` in a type alias's
 * definition passes too, also one in the signature of a lambda type there,
 * because the check covers each use of the alias (viewed aliases in
 * parameterless alias-lambda signatures are checked by
 * check_viewed_alias_isects during deferred flatten checks).
 */
bool check_isect_types(pass_opt_t* opt, ast_t* ast);

/**
 * Checks the intersection types in the lambda type `type`, if its types are
 * checked there (see lambda_type_checked_here). Reports an error at `type`.
 */
bool check_lambda_type_isects(pass_opt_t* opt, ast_t* type);

/**
 * Whether `type` contains any TK_TYPEALIASREF, TK_ISECTTYPE, or TK_ARROW
 * anywhere in its subtree.
 */
bool isect_has_alias_isect_or_arrow(ast_t* type);

/**
 * Whether `arg` in `typeargs` is guaranteed to have its intersection types
 * checked unmodified at ISECT_AMP_TYPE (always true for nominal type
 * arguments; for alias type arguments, requires an unmodified path not
 * shadowed by an enclosing modifier, viewpoint, or constraint position).
 */
bool isect_typearg_checked_unmodified(ast_t* typeargs, ast_t* arg);

/**
 * What an `&` at `ast`'s position means for an intersection precheck.
 */
typealias_precheck_amp_t isect_precheck_amp_kind(ast_t* ast);

/**
 * For a TK_ARROW `arrow`, returns true and writes what an `&` at `arrow`'s
 * position means to `*amp` if `arrow` has an alias outside nominal types on
 * its right side and its position is not checked elsewhere (such as an unused
 * alias type argument or a copied iftype/guard constraint). Sets `*amp` to
 * ISECT_AMP_TYPE when returning false.
 */
bool isect_viewed_arrow_amp(ast_t* arrow, isect_amp_t* amp);

/**
 * Stamps nodes in `reduced` with AST_FLAG_ISECT_CHECKED when a deferred
 * intersection check on `arrow` covers the reduced result, including nominal
 * type arguments written on `arrow`'s right side.
 */
void isect_mark_viewed_arrow_result(ast_t* arrow, ast_t* reduced,
  bool in_alias_constraint, isect_amp_t amp);

/**
 * Whether `ast` is in a position outside a type alias body (such as an alias
 * default type argument, alias lambda interface, alias type argument, or
 * reducible arrow with an alias) where check_isect_types defers checking to a
 * use site or an enclosing node. Type alias bodies fold normally because
 * fold_aliases records their pre-fold body via program_set_alias_written_body.
 */
bool isect_checks_deferred_at(pass_opt_t* opt, ast_t* ast);

/**
 * Whether `member` of a union at a deferred position must not be dropped or
 * joined because it may contain an invalid or uncheckable intersection that
 * `other` (NULL when checking tuple joining) would not preserve.
 */
bool isect_member_must_keep(ast_t* member, ast_t* other, pass_opt_t* opt);

/**
 * Checks the intersection types in `arrow`, an unreduced copy of a TK_ARROW
 * with an alias outside nominal types on its right side. A viewpoint can turn
 * `(C & C)` into `C` or fold a union into one type, so the check runs on the
 * unreduced arrow with `amp` describing what `&` means at `arrow`'s position.
 *
 * When `!in_alias_constraint`, post-viewpoint checking of any arrow that
 * mentions an alias type parameter (including lifted alias-lambda parameters)
 * is left to each use of the alias.
 */
bool check_viewed_alias_isects(pass_opt_t* opt, ast_t* arrow,
  bool in_alias_constraint, isect_amp_t amp);

/**
 * Whether `node` mentions a type alias parameter (or lifted alias-lambda
 * parameter) that is not in `owned_temps` (a TK_TYPEPARAMS list of temporary
 * default parameters, or NULL).
 */
bool isect_precheck_mentions_enclosing_alias_param(ast_t* node,
  ast_t* owned_temps);

/**
 * Computes whether a pre-reduction default type argument at `arg` (a resolved
 * child of a TK_TYPEARGS) needs an intersection check at this site.
 *
 * Writes what `&` means at `arg`'s position to `*amp`, and whether `arg` lies
 * inside a type alias's type parameter constraint to `*in_alias_constraint`.
 * Sets `*before_view` to true when an enclosing capability modifier or
 * viewpoint adapts `arg`'s capabilities, so this precheck checks only kind
 * rules and leaves `arg` unstamped for the enclosing check.
 *
 * Returns false when `arg` is checked elsewhere (an alias body, alias default,
 * unused alias type argument, copied iftype/guard narrowing constraint,
 * addressof type, or alias-owned lambda referencing an enclosing alias
 * parameter).
 */
bool isect_default_precheck_context(pass_opt_t* opt, ast_t* arg,
  ast_t* pre_reduce, ast_t* owned_temps, isect_amp_t* amp,
  bool* in_alias_constraint, bool* before_view);

/**
 * Checks intersection types in `pre_reduce`, the pre-viewpoint-reduction AST
 * of a default type argument, with `owned_temps` holding any temporary type
 * parameters referenced by `pre_reduce` (or NULL). Reports errors at `at` (or
 * suppresses errors when `at == NULL`), using `amp` for what `&` means at the
 * root of `pre_reduce`. When `before_view` is true, checks only kind rules;
 * capability compatibility is checked on the enclosing capability modifier or
 * viewpoint.
 */
bool isect_check_default_precheck(pass_opt_t* opt, ast_t* pre_reduce,
  ast_t* owned_temps, ast_t* at, bool in_alias_constraint, bool before_view,
  isect_amp_t amp);

/**
 * Stamps nodes in `reified` with AST_FLAG_ISECT_CHECKED at `amp` after a
 * pre-reduction default check has covered `reified`.
 */
void isect_mark_default_precheck_result(ast_t* reified, isect_amp_t amp);

/**
 * Stamps TK_ISECTTYPE and TK_TYPEALIASREF nodes inside TK_NOMINAL type
 * arguments of `type` with AST_FLAG_ISECT_CHECKED. Used on copies of earlier
 * sibling arguments already checked unmodified so a default precheck does not
 * duplicate their diagnostics.
 */
void isect_stamp_nominal_isects_checked(ast_t* type);

/**
 * Checks the intersection types in the signature of `type`, a nominal type in a
 * provides list, if it is a lambda type from an alias. The flatten pass puts
 * the expansion of an alias in the list, so there is no alias reference to
 * check. Reports an error at the type that provides it.
 */
bool check_provided_lambda_isects(pass_opt_t* opt, ast_t* type);

/**
 * Whether every intersection type in `type`, the type of a value, follows the
 * rules that check_isect_types checks. Also true if an alias for a lambda type
 * makes `type` too complex to check. Reports nothing.
 */
bool isect_types_valid(ast_t* type, pass_opt_t* opt);

/**
 * The same as isect_types_valid, but the type arguments of nominal types, and
 * the signatures of lambda types, can have any intersection.
 */
bool isect_types_valid_outside_typeargs(ast_t* type, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
