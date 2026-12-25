#ifndef TYPE_TYPEFORMS_H
#define TYPE_TYPEFORMS_H

#include <platform.h>
#include "../ast/ast.h"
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
 * each iso or trn type inside its type arguments. All forms of a type have one
 * runtime descriptor (ponylang/ponyc#8005), so a match can't tell them apart.
 *
 * An `iso!` or a `trn!` stays as it is, because its descriptor is another one.
 * A type parameter in a type argument varies only if it is written with a `^`.
 *
 * TODO(#8005): when types that differ only in such a `^` have different
 * descriptors, remove typeforms.c and typeforms.h, and what needs them:
 * - overlap.c: other_form_sub, clear_own_eph, closed_shared and the keys that
 *   closed_sub makes for it, blind_query, BLIND_BUDGET, settle_closed_parts,
 *   overlap_any_form, overlap_any_form_sub, never_subtype_as_written,
 *   unify_as_written, the `as_written` field, and the `is_closed` and `results`
 *   parameters of run_query.
 * - matchtype.c: deny_eph_apart, deny_concrete_eph_apart, deny_isect_operand,
 *   deny_isect_pattern, matchtype_denied_by_eph, MODE_EPH_NOT_APART, the step
 *   of is_entity_match_trait for MODE_SUBTYPE_ONLY, and the functions that only
 *   these use.
 * - cap.c: cap_descriptor_ignores_eph.
 * - gentrace.c: deciding_form, which lists forms of its own.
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
 * Whether some form of `sub` is a subtype of some form of `super`, ignoring
 * their own capabilities. If the result is false because a check stopped before
 * it decided, or because the forms can't all be listed, *stopped is set to
 * true, and otherwise to false. The types can hold type parameters. For types
 * without them, overlap_any_form_sub can decide more pairs.
 */
bool is_subtype_ignore_cap_any_form(ast_t* sub, ast_t* super, bool* stopped,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
