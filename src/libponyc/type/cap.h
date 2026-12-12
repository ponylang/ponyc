#ifndef TYPE_CAP_H
#define TYPE_CAP_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/frame.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Normalizes the capability and alias modifier to apply aliasing
 * and remove unnecessary ephemeral modifiers.
 */
void cap_aliasing(token_id* cap, token_id* eph);

/**
 * Every possible instantiation of sub is a subtype of every possible
 * instantiation of super.
 */
bool is_cap_sub_cap(token_id sub, token_id subalias, token_id super,
  token_id supalias);

/**
 * Every possible instantiation of sub is a member of the set of every possible
 * instantiation of super.
 */
bool is_cap_sub_cap_constraint(token_id sub, token_id subalias, token_id super,
  token_id supalias);

/**
 * Check subtyping when matching type params.
 * When comparing rcap constraints, this uses the knowledge that
 * the constraint is altered from the original.
 *
 * If either rcap is a specific/singular capability, use the same rule
 * as in is_cap_sub_cap: every possible instantiation of sub must be a
 * subtype of every possible instantiation of super.
 *
 * If both rcaps are generic/set capabilities, use the following rule:
 * every instantiation of the super rcap must be a supertype of some
 * instantiation of the sub rcap (but not necessarily the same instantiation
 */
bool is_cap_sub_cap_bound(token_id sub, token_id subalias, token_id super,
  token_id supalias);

/**
 * Every possible instantiation of the left side is locally compatible with
 * every possible instantiation of the right side. This relationship is
 * symmetric. When allow_ephemeral is false, returns false if either side has
 * an ephemeral capability after normalization (iso^, trn^, #send^, or #any^),
 * even against tag. When allow_ephemeral is true, ephemeral modifiers do not
 * affect compatibility.
 */
bool is_cap_compat_cap(token_id left_cap, token_id left_eph,
  token_id right_cap, token_id right_eph, bool allow_ephemeral);

/**
 * Whether two distinct references with these concrete capabilities, after
 * resolving `!` and stripping `^`, can safely refer to the same object in one
 * actor. Unlike is_cap_compat_cap, iso with iso and trn with trn are not.
 */
bool is_cap_alias_compat_cap(token_id a, token_id b);

/**
 * How a capability change on a type came about. Each change to the
 * capability of a nominal type or a type parameter reference is recorded as
 * an entry of one of these kinds. A CAPENTRY_START entry records where the
 * type starts, not a change.
 */
typedef enum capentry_kind_t
{
  CAPENTRY_CONSUME,         // consume with a capability
  CAPENTRY_RECOVER,         // recover, with or without a capability
  CAPENTRY_CHAIN,           // the receiver of a .> chain
  CAPENTRY_RECOVER_OUTER,   // a non-sendable outer binding inside recover
  CAPENTRY_CONSTRUCTOR,     // a constructor call on a type parameter
  CAPENTRY_UNISOLATED,      // automatic receiver recovery
  CAPENTRY_ALIAS,           // the capability on a type alias
  CAPENTRY_LOOKUP_RECEIVER, // a receiver for a deferred reification
  CAPENTRY_NEED,            // a capability that a check requires
  CAPENTRY_VIEW_UPPER,      // the upper bound of a viewpoint
  CAPENTRY_VIEW_LOWER,      // the lower bound of a viewpoint
  CAPENTRY_START            // where the type starts, before its changes
} capentry_kind_t;

/**
 * The capability of a nominal type, type parameter reference or type alias
 * reference, after every recorded change. The capability node's id is this
 * capability. When the type has changes, its first entry is a CAPENTRY_START
 * entry with the capability it starts from, and the writers in cap.c keep the
 * id equal to the changes replayed from that start. While the start is
 * unknown (TK_NONE, from sanitise until the passes set it again), this is
 * TK_NONE.
 */
token_id type_cap(ast_t* type);

/**
 * Replace the capability of each nominal type and type parameter reference
 * in `type`, which the caller owns, with its capability after the recorded
 * changes, and discard the changes. Call this only once type checking is
 * complete, or on a temporary copy whose history no one reads.
 */
void type_normalize_caps(ast_t* type);

/**
 * The node a type's capability was written at, for error positions only.
 */
ast_t* type_cap_pos(ast_t* type);

/**
 * Pass each recorded change of a type, by kind, capability and operands,
 * to `append`. Source positions are left out, so two types with the same
 * changes give the same sequence.
 */
void cap_series_fingerprint(ast_t* type, void (*append)(uint32_t));

/**
 * Replay a type's recorded changes from `start`. Gives the capability in
 * `out_cap`. Gives in `out_eph`, if not NULL, the ephemerality a final view
 * gives, or `start_eph` when the last change is a conversion. Returns false
 * if a view has no result from the capability it is replayed on.
 */
bool cap_series_replay(ast_t* type, token_id start, token_id start_eph,
  token_id* out_cap, token_id* out_eph);

typedef bool cap_compare_t(token_id sub, token_id subalias, token_id super,
  token_id supalias);

/**
 * Where cap_series_compare found two references to differ: the capability
 * of the type argument, or TK_NONE when the starts share none, and what each
 * side's recorded changes give from it.
 */
typedef struct cap_series_failure_t
{
  token_id k;
  token_id sub_cap;
  token_id sub_eph;
  token_id super_cap;
  token_id super_eph;
} cap_series_failure_t;

/**
 * Compare two references to the same type parameter. For each capability
 * that both starts allow, replay both sides' recorded changes from it and
 * compare the results with `cmp`. When `sub_eph` is not TK_NONE, it is the
 * sub side's ephemerality in every comparison. Returns true if every
 * comparison passes. Otherwise returns false and sets `fail->k` to the
 * failing capability, or TK_NONE when the starts share none; for a failing
 * capability it also sets what each side gives.
 */
bool cap_series_compare(ast_t* sub, ast_t* super, cap_compare_t* cmp,
  token_id sub_eph, cap_series_failure_t* fail);

// Six capabilities, each with no ephemerality, ^ or !.
#define CAP_SPLIT_MAX 18

/**
 * Replay a type's recorded changes from `start`, splitting a view whose
 * viewing capability is a set into one result per member of the set. Writes
 * each capability the value can have, with its ephemerality, into `caps` and
 * `ephs`, which have room for CAP_SPLIT_MAX, and their number into `count`.
 * Returns false if no member gives a result for some view.
 */
bool cap_series_replay_split(ast_t* type, token_id start, token_id start_eph,
  token_id* caps, token_id* ephs, int* count);

/**
 * Whether a type has no recorded changes.
 */
bool cap_series_empty(ast_t* type);

/**
 * Whether a type has a recorded change that is not a view.
 */
bool cap_series_has_conversion(ast_t* type);

/**
 * Whether a type's last recorded change is a view.
 */
bool cap_series_ends_in_view(ast_t* type);

/**
 * Append copies of the recorded changes of `src` to `dst`, which the caller
 * owns.
 */
void cap_series_append(ast_t* dst, ast_t* src);

/**
 * Whether two types have the same recorded changes, ignoring where in the
 * source they were made.
 */
bool cap_series_equal(ast_t* a, ast_t* b);

/**
 * The kind of change a TK_CAPENTRY node records. The node's source position
 * is the expression that made the change.
 */
capentry_kind_t cap_entry_kind(ast_t* entry);

/**
 * Whether two TK_CAPENTRY nodes record the same change, ignoring where in the
 * source it was made. Compare entries with this, not by token id.
 */
bool cap_entry_same(ast_t* a, ast_t* b);

/**
 * Whether `cap` is a capability set, such as #read, rather than a single
 * capability.
 */
bool is_cap_set(token_id cap);

/**
 * Write the single capabilities that `cap` can stand for into `out`, which
 * has room for six, and return how many there are. A single capability
 * stands for itself.
 */
int cap_set_members(token_id cap, token_id* out);

/**
 * Write a recorded change into `buf` as the AST printer shows it, and return
 * its length, as snprintf does. A conversion prints its kind, its operands,
 * and then the ephemerality before the change and the capability it gives,
 * such as `(capentry consume val ^->val)`. A view prints the viewing
 * capability, the ephemerality before the view, and what it gives, such as
 * `(capentry view-upper box->_=box)`.
 */
int cap_entry_snprint(char* buf, size_t size, ast_t* entry);

/**
 * Print a recorded change, as cap_entry_snprint writes it.
 */
void cap_entry_fprint(FILE* fp, ast_t* entry);

/**
 * The text of a capability or ephemerality token, as error messages print it.
 * TK_NONE prints as an empty string.
 */
const char* cap_print(token_id id);

/**
 * The ephemerality of a nominal type, type parameter reference or type alias
 * reference.
 */
token_id type_eph(ast_t* type);

/**
 * Set the ephemerality of a type that the caller owns.
 */
void type_set_eph(ast_t* type, token_id eph);

/**
 * Change the capability of a type that the caller owns, and record the
 * change. `result` is the capability that the change gives. `op1` and `op2`
 * are the operands of the rule that made the change, or TK_NONE: for
 * CAPENTRY_RECOVER, the written capability and TK_TUPLETYPE for a tuple
 * element; for CAPENTRY_CHAIN, the method's receiver capability and whether
 * the call was auto-recovered; for the other kinds, the capability the rule
 * names. `in_eph` is the type's ephemerality before the change. `pos` is
 * the expression that makes the change. Nothing is recorded when the change
 * gives a concrete type the capability it already has, or when `result` is a
 * capability set equal to the type's capability.
 */
void type_convert(ast_t* type, capentry_kind_t kind, token_id result,
  token_id op1, token_id op2, token_id in_eph, ast_t* pos);

/**
 * Record that a type the caller owns is now seen through a viewpoint, as
 * viewpoint_upper or viewpoint_lower computes it. `kind` is
 * CAPENTRY_VIEW_UPPER or CAPENTRY_VIEW_LOWER. `k` and `k_eph` are the viewing
 * capability and its ephemerality, and `in_eph` is the type's ephemerality
 * before the view. `result` and `result_eph` are what the view gives. Nothing
 * is recorded when the view leaves a concrete type's capability and
 * ephemerality as they are.
 */
void type_view(ast_t* type, capentry_kind_t kind, token_id result,
  token_id result_eph, token_id k, token_id k_eph, token_id in_eph,
  ast_t* pos);

/**
 * The capability a type starts from, before any recorded change: the
 * capability written in source or its default, or a type parameter's
 * constraint capability or a refinement of it.
 */
token_id type_start_cap(ast_t* type);

/**
 * Set the start capability of a type that the caller owns. Its recorded
 * changes stay. Call this only on a type with no recorded changes, or on a
 * type parameter reference, whose changes are replayed on the new start.
 */
void type_set_start_cap(ast_t* type, token_id cap);

/**
 * Discard the recorded changes of a nominal type or type parameter reference
 * that the caller owns, so the type states only where it starts.
 */
void type_clear_changes(ast_t* type);

/**
 * Set the capability of a type that the caller owns to `cap`, and discard its
 * recorded changes. Call this only once type checking is complete.
 */
void type_replace_cap(ast_t* type, token_id cap);

/**
 * The capability of a nominal type or type parameter reference, from
 * type_cap, adjusted for its ephemerality: an aliased iso gives tag.
 */
token_id cap_single(ast_t* type);

/**
 * Get the capability that should be used for dispatch.
 */
token_id cap_dispatch(ast_t* type);

/**
 * Get the derived capability and ephemeral of a tuple type from its element
 * capabilities. Uses viewpoint adaptation: the tuple cap is the cap that sees
 * all element caps as themselves. A tuple is never tag.
 */
void tuple_cap_and_eph(ast_t* type, token_id* out_cap, token_id* out_eph,
  pass_opt_t* opt);

/**
 * The receiver capability is ref for constructors and behaviours. For
 * functions, it is defined by the function signature. A field initialiser is
 * considered part of a constructor.
 */
token_id cap_for_this(typecheck_t* t);

typedef enum {
  WRITE,
  EXTRACT
} direction;

bool cap_safetomove(token_id into, token_id cap, direction direction);

/**
 * Returns the upper bounds of left->right.
 */
bool cap_view_upper(token_id left_cap, token_id left_eph,
  token_id* right_cap, token_id* right_eph);

/**
 * Returns the lower bounds of left->right.
 */
bool cap_view_lower(token_id left_cap, token_id left_eph,
  token_id* right_cap, token_id* right_eph);

bool cap_sendable(token_id cap);

bool cap_mutable(token_id cap);

/**
 * For a temporary capability (iso/trn), returns
 * the capability with no isolation constraints
 */
token_id cap_unisolated(token_id cap);

/**
 * The type with iso and trn changed to ref, as when a method is called on an
 * isolated receiver. `pos` is the call, and the recorded change keeps its
 * position.
 */
ast_t* unisolated(ast_t* type, ast_t* pos);

PONY_EXTERN_C_END


#endif
