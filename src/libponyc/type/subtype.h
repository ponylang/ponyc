#ifndef SUBTYPE_H
#define SUBTYPE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/error.h"
#include "../pass/pass.h"
#include "type_assume.h"

PONY_EXTERN_C_BEGIN

// Recursion-divergence bound shared between subtype.c and guard.c: stop after
// this many active assumptions with the same definitions and differing
// arguments/structure.
#define SUBTYPE_SAME_DEF_LIMIT 4

bool is_literal(ast_t* type, const char* name);

bool is_sub_cap_and_ephemeral(ast_t* sub, ast_t* super);

bool is_subtype(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

bool is_subtype_exact_dontcare(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * Whether sub is a subtype of super. Sets *guard_stopped to true when the
 * result is false because the recursion-divergence guard (ponylang/ponyc#1216),
 * a non-monotone check boundary, or an indeterminate iftype specialization
 * guard stopped part of the check, and to false otherwise. Restores the
 * caller's stop state on return.
 */
bool is_subtype_noting_guard(ast_t* sub, ast_t* super, bool* guard_stopped,
  pass_opt_t* opt);

/**
 * Like is_subtype_noting_guard, except `*expansive_only` is set to true only
 * when the result is false solely because the recursion-divergence guard
 * stopped an expansive recursive cycle (never a non-monotone boundary or
 * indeterminate iftype guard).
 */
bool is_subtype_noting_expansive_guard(ast_t* sub, ast_t* super,
  bool* expansive_only, pass_opt_t* opt);

/**
 * Appends to list each type that the nominal type lists after `is`, directly
 * or through another listed type, reified with the nominal type's type
 * arguments. Each appended type keeps the capability written in its provides
 * list. A type the same as an entry already in list isn't appended. Does
 * nothing when type isn't nominal.
 */
void subtype_append_provided(ast_t* type, ast_t* list, pass_opt_t* opt);

bool is_subtype_constraint(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

/**
 * Like is_subtype_noting_guard, under constraint matching.
 */
bool is_subtype_constraint_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt);

/**
 * Like is_subtype_constraint_noting_guard, requiring exact ephemerality on
 * capabilities that include iso or trn. Sets the two flags apart when the
 * answer is false because a check stopped: at the limit for expansive
 * recursion, or at a non-monotone check boundary.
 */
bool is_subtype_constraint_exact_eph_noting_stops(ast_t* sub, ast_t* super,
  bool* expansive_stopped, bool* non_monotone_stopped, pass_opt_t* opt);

typedef struct subtype_non_monotone_state_t
{
  size_t floor;
  bool dontcare_exact;
} subtype_non_monotone_state_t;

/**
 * Establish a non-monotone check boundary at the current assumption stack
 * depth, saving and clearing exact don't-care matching for checks inside the
 * boundary.
 */
subtype_non_monotone_state_t subtype_non_monotone_begin(void);

/**
 * Restore the non-monotone boundary state returned by
 * subtype_non_monotone_begin.
 */
void subtype_non_monotone_end(subtype_non_monotone_state_t saved);

typedef struct subtype_isolated_state_t
{
  type_assume_saved_t assume;
  size_t non_monotone_floor;
  size_t expansive_guard_stops;
  size_t non_monotone_guard_stops;
  size_t subtype_pushes;
  size_t method_comparisons;
  size_t temp_typeparam_depth;
  int min_match_idx;
  bool subtree_poisoned;
  bool dontcare_exact;
  bool in_provides_retry;
  bool comparing_methods;
} subtype_isolated_state_t;

/**
 * Isolate a top-level definition-time subtype computation (such as on-demand
 * inherited guard simplification) from any caller's active assumptions and
 * thread-local subtype state.
 */
subtype_isolated_state_t subtype_isolate_begin(pass_opt_t* opt);

/**
 * Restore the caller's subtype state saved by subtype_isolate_begin.
 */
void subtype_isolate_end(subtype_isolated_state_t saved, pass_opt_t* opt);

/**
 * Enter/leave a scope in which temporary unattached TK_TYPEPARAM copies may
 * appear in subtype queries, preventing them from entering intra-call
 * memoization tables.
 */
void subtype_temp_typeparam_enter(void);
void subtype_temp_typeparam_leave(void);

bool is_subtype_ignore_cap(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

/**
 * Like is_subtype_noting_guard, ignoring capabilities.
 */
bool is_subtype_ignore_cap_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt);

bool is_subtype_fun(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

/**
 * A count of the work the subtype checks have done on this thread: one for
 * each check, one for each check in progress or pair already proven that the
 * check compares itself with, and one for each node of each type or method
 * that subtype.c builds by reification or by unfolding an alias. The work
 * that guard.c does to evaluate `iftype` guards isn't counted, but the
 * subtype checks it makes are. The count only grows, so the difference
 * between two reads is the work done between them. For callers that budget
 * their work.
 */
size_t subtype_work_count(void);

/**
 * Whether method `sub` passes these checks for a subtype of method `super`:
 * the same name, a constructor only against a constructor, the same number
 * of type parameters, the same number of parameters when `same_param_count`
 * is true, and the same bareness. Other checks that don't look at types, such
 * as partiality and `\noalloc\`, aren't among them. Adds a frame to `errorf`
 * for the first check that fails.
 */
bool method_shape_compatible(ast_t* sub, ast_t* super, bool same_param_count,
  errorframe_t* errorf);

bool is_eqtype(ast_t* a, ast_t* b, errorframe_t* errorf, pass_opt_t* opt);

bool is_sub_provides(ast_t* type, ast_t* provides, errorframe_t* errorf,
  pass_opt_t* opt);

bool is_pointer(ast_t* type);

bool is_nullable_pointer(ast_t* type);

bool is_none(ast_t* type);

bool is_env(ast_t* type);

bool is_runtime_options(ast_t* type);

bool is_bool(ast_t* type);

bool is_float(ast_t* type);

bool is_integer(ast_t* type);

bool is_machine_word(ast_t* type);

bool is_signed(ast_t* type);

bool is_constructable(ast_t* type);

bool is_concrete(ast_t* type);

bool is_known(ast_t* type);

bool is_bare(ast_t* type, pass_opt_t* opt);

/**
 * What a type is as a member of a union or intersection type: allowed, a
 * struct, or a bare type. A struct and a bare type are not allowed, because
 * their values have no object header that identifies their type at runtime.
 */
typedef enum union_member_t
{
  UNION_MEMBER_OK,
  UNION_MEMBER_STRUCT,
  UNION_MEMBER_BARE
} union_member_t;

/**
 * What `type` is as a member of a union or intersection type. A struct or a
 * bare type is found directly, through a type alias, or on the right side of
 * `->`. Returns UNION_MEMBER_OK for a union, an intersection, or an alias to
 * one: that type is checked where it is written.
 */
union_member_t type_union_member(ast_t* type, pass_opt_t* opt);

/**
 * Returns a struct member of the union or intersection `type`, searching
 * nested unions and intersections; if there is none, a bare member; if there
 * is none, NULL. Sets `kind` to what the returned member is, and `other`, if
 * not NULL, to whether some member is neither a struct nor a bare type.
 */
ast_t* typeexpr_forbidden_member(ast_t* type, pass_opt_t* opt,
  union_member_t* kind, bool* other);

/**
 * "a struct" or "a bare type", for an error about a member of that kind.
 */
const char* union_member_desc(union_member_t kind);

/**
 * "a union type" or "an intersection type", for an error about the union or
 * intersection `type`.
 */
const char* typeexpr_desc(ast_t* type);

typedef enum
{
  TOP_TYPE_YES,
  TOP_TYPE_MAYBE,
  TOP_TYPE_NO,
  TOP_TYPE_INDET
} top_type_status_t;

bool is_top_type(ast_t* type, bool ignore_cap, pass_opt_t* opt);

/**
 * Whether `member`, a method or a method group of a trait or an interface, is
 * a method group or a method with no guard. is_top_type gives false for an
 * interface that has such a member.
 */
bool is_group_or_unguarded_method(ast_t* member);

/**
 * Four-valued top-type check for `type`: TOP_TYPE_YES when guaranteed empty,
 * TOP_TYPE_MAYBE when only undecided standalone guarded methods remain,
 * TOP_TYPE_NO when guaranteed non-empty or not an interface, and
 * TOP_TYPE_INDET when simplification of standalone guarded methods was
 * indeterminate with no guaranteed-present member.
 */
top_type_status_t is_top_type_emptiness(ast_t* type, bool ignore_cap,
  pass_opt_t* opt);

/**
 * Like is_top_type, setting `*guard_stopped` to true when the result is false
 * because an interface's standalone guarded methods were indeterminate.
 */
bool is_top_type_noting_guard(ast_t* type, bool ignore_cap,
  bool* guard_stopped, pass_opt_t* opt);

bool is_entity(ast_t* type, token_id entity);

bool contains_dontcare(ast_t* ast);

PONY_EXTERN_C_END

#endif
