#ifndef TYPE_TYPEFORMS_H
#define TYPE_TYPEFORMS_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/stringtab.h"
#include "../pass/pass.h"
#include "typealias.h"

PONY_EXTERN_C_BEGIN

/**
 * The most types that can have a `^` or not in the forms of a pair of types
 * (see type_forms_t). Each one doubles the number of forms.
 */
#define TYPE_FORMS_MAX 8

/**
 * The forms of a pair of types. A form of a type has or doesn't have a `^` on
 * each iso or trn type inside its type arguments. Each form has its own runtime
 * descriptor, but the compiler doesn't tell them apart in a match yet
 * (ponylang/ponyc#8005).
 *
 * An `iso!` or a `trn!` stays as it is, because the compiler does tell it from
 * the others in a match.
 * A type parameter in a type argument varies only if it is written with a `^`.
 *
 * TODO(#8005): let a match tell the forms apart. Then remove typeforms.c and
 * typeforms.h, and what needs them:
 * - type_form_key, but gentrace.c needs it as long as it has shared_types.
 * - overlap.c: other_form_sub, clear_own_eph, closed_shared and the keys that
 *   closed_sub makes for it, blind_query, BLIND_BUDGET, settle_closed_parts,
 *   overlap_any_form, overlap_any_form_sub, overlap_any_cap_sub,
 *   never_subtype_as_written, the `as_written` field and what unify_caps does
 *   for it, can_share_descriptor, caps_share_descriptor, written_caps, and the
 *   `is_closed` and `results` parameters of run_query. unify_caps then compares
 *   closed types with is_eqtype_exact_noting_guard.
 * - is_same_typearg_any_form, and the check function of any_form_holds.
 * - matchtype.c: either_form_sub and its use in nominal_overlap, deny_eph_apart,
 *   deny_concrete_eph_apart, deny_isect_operand, deny_isect_pattern,
 *   matchtype_denied_by_eph, MODE_EPH_NOT_APART, and the functions that only
 *   these use.
 * - cap.c: cap_descriptor_ignores_eph. Also check if union_stored_as_tuple in
 *   reify.c still needs cap_set_ignore_eph.
 * - reach.c: is_subtype_in_any_form and what needs it, and EDGE_CALLS. Then
 *   the reach_matches check in bare_lambda_forms_match in genfun.c.
 * - The errors for two types that have one name and differ in a ^, which
 *   nothing gets now: add_union_storage, check_union_storage,
 *   report_shared_default, check_shared_defaults, check_missing_defaults and
 *   reach_missing_default_t in reach.c, the comparison in reach_export in
 *   genexe.cc, and report_conflicting_trace in gentrace.c.
 *   MATCHTYPE_DENY_EPH in genmatch.c, if a pattern's type is always checked
 *   before.
 * - gentrace.c: takes_fallback and what its TODO names, if nothing else sets
 *   any_typeargs_differ in reach_t. Also the loop in iface_match, and
 *   reach_has_subtype in object_leaf_live, which becomes reach_matches.
 */
typedef struct type_forms_t
{
  // A tuple that holds copies of the two types.
  ast_t* pair;

  // The types that vary.
  ast_t* varies[TYPE_FORMS_MAX];
  size_t count;

  // Whether the forms can't all be listed, for example because more than
  // TYPE_FORMS_MAX types vary, a recursive alias holds one, or aliases nest too
  // deeply.
  bool incomplete;

  // The aliases in which nothing varies, outside and inside type arguments.
  alias_memo_t* fixed[2];
} type_forms_t;

/**
 * Whether `type` may have more than one form, for a type that isn't itself a
 * type argument. False is certain. True isn't: an alias can fix the `^`, as
 * `A!` does.
 */
bool has_type_forms(ast_t* type);

/**
 * Finds the types that vary in `a` and `b`, and copies both types. The caller
 * must check `incomplete` before it calls type_forms_count or type_forms_get,
 * and must call type_forms_done.
 */
void type_forms_init(type_forms_t* forms, ast_t* a, ast_t* b);

void type_forms_done(type_forms_t* forms);

/**
 * The number of forms of the pair, 1 if nothing varies. `incomplete` must not
 * be set.
 */
size_t type_forms_count(type_forms_t* forms);

/**
 * Sets the pair to its form number `index`. The two types belong to `forms`
 * and change with the next call. `incomplete` must not be set.
 */
void type_forms_get(type_forms_t* forms, size_t index, ast_t** a, ast_t** b);

/**
 * What the key of a type leaves out about each iso or trn type in its type
 * arguments: whether it has a `^`, or whether it has a `^` or a `!`.
 */
typedef enum
{
  KEY_IGNORES_EPH,
  KEY_IGNORES_EPH_AND_ALIASED
} type_key_t;

/**
 * A string for `type` without its own capability, in `strtab`. Two types with
 * one key are the same type, apart from what the key leaves out: the order and
 * the repeats of the members of a union or an intersection don't matter, and
 * neither do aliases. The converse isn't so: types with two keys can still be
 * equivalent, as (Any val | None) and Any val are.
 *
 * Returns NULL for a type that can't have a key: one with a type parameter or
 * an arrow, and one that is too large.
 */
const char* type_form_key(ast_t* type, type_key_t ignores, strtable_t* strtab);

/**
 * Whether some form of `sub` is a subtype of some form of `super`, ignoring
 * their own capabilities. When the forms of the pair can't all be listed, this
 * compares the members of unions, intersections and tuples one by one. Two
 * members of a union can then need different forms of the other type, so true
 * means that each value of the type `sub` fits some form of `super`.
 *
 * If the result is false because a check stopped before it decided, or because
 * the members don't decide either, *stopped is set to true, and otherwise to
 * false. The types can hold type parameters. For types without them,
 * overlap_any_form_sub can decide more pairs.
 */
bool is_subtype_ignore_cap_any_form(ast_t* sub, ast_t* super, bool* stopped,
  pass_opt_t* opt);

/**
 * Whether some form of the type argument `a` is the same type as some form of
 * the type argument `b`, capabilities included. A `^` on the type arguments
 * themselves varies too.
 *
 * If the result is false because a check stopped before it decided, or because
 * the forms can't all be listed, *stopped is set to true, and otherwise to
 * false.
 */
bool is_same_typearg_any_form(ast_t* a, ast_t* b, bool* stopped,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
