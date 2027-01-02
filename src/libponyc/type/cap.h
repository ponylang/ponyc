#ifndef TYPE_CAP_H
#define TYPE_CAP_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/frame.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * A single capability and its ephemerality: TK_NONE, TK_EPHEMERAL or
 * TK_ALIASED.
 */
typedef struct cap_member_t
{
  token_id cap;
  token_id eph;
} cap_member_t;

// The most members that a capability set can have.
#define CAP_MEMBERS_MAX 8

/**
 * A set of the capabilities that a type argument can have, each with its
 * ephemerality.
 */
typedef uint8_t capset_t;

enum
{
  CAPSET_NONE = 0,
  CAPSET_ISO = 1 << 0,
  CAPSET_TRN = 1 << 1,
  CAPSET_REF = 1 << 2,
  CAPSET_VAL = 1 << 3,
  CAPSET_BOX = 1 << 4,
  CAPSET_TAG = 1 << 5,
  CAPSET_ISO_EPH = 1 << 6,
  CAPSET_TRN_EPH = 1 << 7,

  CAPSET_READ = CAPSET_REF | CAPSET_VAL | CAPSET_BOX,
  CAPSET_SEND = CAPSET_ISO | CAPSET_VAL | CAPSET_TAG,
  CAPSET_SHARE = CAPSET_VAL | CAPSET_TAG,
  CAPSET_ALIAS = CAPSET_READ | CAPSET_TAG,
  CAPSET_ANY = CAPSET_ISO | CAPSET_TRN | CAPSET_ALIAS,
  CAPSET_SEND_STAR = CAPSET_SEND | CAPSET_ISO_EPH,
  CAPSET_ANY_STAR = CAPSET_ANY | CAPSET_ISO_EPH | CAPSET_TRN_EPH
};

/**
 * What the compiler couldn't decide about the capabilities that a type
 * parameter's declared constraint allows, because a check stopped before it had
 * an answer.
 */
typedef struct capset_status_t
{
  // Whether any type argument is possible.
  bool sat_undecided;

  // The capabilities that could be the only one that a type argument can have.
  // CAPSET_NONE if the compiler knows whether there is only one.
  capset_t maybe_only;

  // The capabilities for which the compiler can't decide if a type argument can
  // have them. CAPSET_ANY_STAR if it stopped before it looked at each one.
  capset_t open;
} capset_status_t;

/** The status if the compiler decided everything. */
capset_status_t capset_status_decided();

/** The status if the compiler decided nothing. */
capset_status_t capset_status_undecided();

/** Whether the compiler decided everything. */
bool capset_status_is_decided(capset_status_t status);

/**
 * The capabilities that lead to `cap`. If a type parameter only allows one of
 * them, writing `cap` or `cap^` on it gives the same type as using it as it is,
 * with a `^`, with a `!` or with a `!` twice. On any other type parameter, it
 * gives a new type.
 */
capset_t capset_reaching(token_id cap);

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
 * Whether `cap` is #send* or #any*. These include iso^ next to iso, and #any*
 * also trn^ next to trn, so they have no ephemerality of their own: `!` and `^`
 * give another capability, and a type with one of these has TK_NONE.
 */
bool is_cap_star(token_id cap);

/**
 * The set with the members of `cap`, #send* or #any*, that aren't ephemeral.
 */
token_id cap_star_plain(token_id cap);

/**
 * Whether `cap` is iso, trn, or a capability set that includes either.
 */
bool cap_has_iso_or_trn(token_id cap);

/**
 * Every possible instantiation of sub is a member of the set of every possible
 * instantiation of super. An iso^ is a member of #send* and #any*, but not of
 * iso, #send or #any. The same goes for a trn^.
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
 *
 * If either rcap is #send* or #any*, use the first rule, even when the other
 * one is a set.
 */
bool is_cap_sub_cap_bound(token_id sub, token_id subalias, token_id super,
  token_id supalias);

/**
 * Like is_cap_sub_cap and is_cap_sub_cap_bound, but each iso or trn, and each
 * capability set that has one of them, counts as ephemeral, so a ^ makes no
 * difference.
 */
bool is_cap_sub_cap_ignore_eph(token_id sub, token_id subalias, token_id super,
  token_id supalias);

bool is_cap_sub_cap_bound_ignore_eph(token_id sub, token_id subalias,
  token_id super, token_id supalias);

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
 * type starts, not a change. CAPENTRY_RECOVER_VIEW, CAPENTRY_ALIAS and
 * CAPENTRY_NEED replace the changes and the ephemerality before them.
 */
typedef enum capentry_kind_t
{
  CAPENTRY_CONSUME,         // consume with a capability
  // recover of any other type, with or without a capability
  CAPENTRY_RECOVER,
  // recover of a viewpoint, or of an intersection with one, recorded on each
  // target or member with the whole result
  CAPENTRY_RECOVER_VIEW,
  CAPENTRY_CHAIN,           // the receiver of a .> chain
  CAPENTRY_RECOVER_OUTER,   // a non-sendable outer binding inside recover
  CAPENTRY_CONSTRUCTOR,     // a constructor call on a type parameter
  CAPENTRY_UNISOLATED,      // automatic receiver recovery
  // a capability written on a type alias or type parameter, or one that the
  // compiler gives a type as if it was written there
  CAPENTRY_ALIAS,
  CAPENTRY_LOOKUP_RECEIVER, // a receiver for a deferred reification
  // a capability that a check requires, or the computed bound of a whole
  // viewpoint, recorded on its target
  CAPENTRY_NEED,
  CAPENTRY_VIEW_UPPER,      // a view through a left side, as its upper bound
  CAPENTRY_VIEW_LOWER,      // a view through a left side, as its lower bound
  CAPENTRY_EPH,             // a change of the ephemerality only
  CAPENTRY_START            // where the type starts, before its changes
} capentry_kind_t;

/**
 * Ephemerality operations recorded in a CAPENTRY_EPH entry.
 */
typedef enum cap_eph_op_t
{
  CAP_EPH_ALIAS,          // alias once: ^ -> _, _ -> ! (if cap tracks eph)
  CAP_EPH_ALIAS_KEEP_EPH, // alias keeping ^: ^ -> ^, _ -> ! (if cap tracks eph)
  CAP_EPH_CONSUME,        // consume once: _ -> ^ (if cap tracks eph)
  CAP_EPH_UNALIAS,        // unalias: ! -> _, _ -> ^ (if cap tracks eph)
  CAP_EPH_STRIP           // strip ephemeral: ^ -> _
} cap_eph_op_t;

// The most CAPENTRY_EPH entries that a type has in a row. Longer runs are
// recorded as an equivalent one.
#define CAP_EPH_OPS_MAX 2

/**
 * Whether `^` and `!` affect `cap` (`iso`, `trn`, `#send`, `#any`, `#send*`,
 * `#any*`, or unresolved `TK_NONE`).
 */
bool cap_tracks_eph(token_id cap);

/**
 * Apply ephemerality operation `op` to `(cap, eph)` and return the resulting
 * ephemerality. `cap` can't be #send* or #any*, because the operation changes
 * those to another capability.
 */
token_id cap_apply_eph(token_id cap, token_id eph, cap_eph_op_t op);

/**
 * Greatest lower bound of two `(cap, eph)` pairs in the capability lattice.
 * Updates `(*glb_cap, *glb_eph)` in place; returns false if no lower bound
 * exists.
 */
bool cap_glb(token_id* glb_cap, token_id* glb_eph, token_id cap, token_id eph);

/**
 * Least upper bound of two `(cap, eph)` pairs in the capability lattice.
 * Updates `(*lub_cap, *lub_eph)` in place.
 */
void cap_lub(token_id* lub_cap, token_id* lub_eph, token_id cap, token_id eph);

/**
 * Whether applying `op` to the trailing CAPENTRY_EPH run of `type` leaves its
 * effect on all ephemerality states unchanged, or `cap_series_owns_eph(type)`
 * is false.
 */
bool cap_series_eph_is_noop(ast_t* type, cap_eph_op_t op);

/**
 * Whether `cap_series_owns_eph(type)` is true, and the start capability is
 * unknown (`TK_NONE`), the possible capabilities cannot be computed, or they
 * include `iso` or `trn`.
 */
bool cap_series_can_track_eph(ast_t* type);

/**
 * Whether applying `op` to `type` can change its capability or ephemerality
 * state (now or under reification). Always false when
 * `cap_series_can_track_eph(type)` is false.
 */
bool cap_series_needs_eph_op(ast_t* type, cap_eph_op_t op);

/**
 * The capability of a nominal type, type parameter reference or type alias
 * reference, after every recorded change. The capability node's id is this
 * capability. When the type has changes, its first entry is a CAPENTRY_START
 * entry with the capability and ephemerality it starts from, and the writers
 * in cap.c keep the id (and ephemerality for trailing views when replay
 * succeeds) equal to the changes replayed from that start. While the start is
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
 * Pass each recorded change of a type, together with its starting ephemerality
 * when it has changes, by kind, capability and operands to `append`. Source
 * positions are left out, so two types with the same changes and starting
 * ephemerality give the same sequence.
 */
void cap_series_fingerprint(ast_t* type, void (*append)(uint32_t));

/**
 * Replay a type's recorded changes from `(start, start_eph)`, applying views,
 * conversions and CAPENTRY_EPH steps in order. Gives the capability in
 * `out_cap`. Gives in `out_eph`, if not NULL, the ephemerality after the
 * final view and any following CAPENTRY_EPH steps, or `type_eph(type)` when
 * the last change is a conversion (or `start_eph` when the series is empty).
 * Returns false if a view has no result from the capability (or from a member
 * of a capability set) it is replayed on, or if a lower view over a capability
 * set has no greatest lower bound.
 */
bool cap_series_replay(ast_t* type, token_id start, token_id start_eph,
  token_id* out_cap, token_id* out_eph);

typedef bool cap_compare_t(token_id sub, token_id subalias, token_id super,
  token_id supalias);

/**
 * Where cap_series_compare found two references to differ: the capability
 * of the type argument, or TK_NONE when the starts share none, and what each
 * side's recorded changes give from it. `k` has an ephemerality only when it's
 * the iso^ or trn^ of #send* or #any*.
 */
typedef struct cap_series_failure_t
{
  cap_member_t k;
  token_id sub_cap;
  token_id sub_eph;
  token_id super_cap;
  token_id super_eph;
} cap_series_failure_t;

/**
 * Compare two references to the same type parameter. For each capability
 * that both starts allow, replay both sides' recorded changes from it and
 * compare the results with `cmp`.
 * Returns true if every comparison passes. Otherwise returns false and sets
 * `fail->k` to the failing capability, or TK_NONE when the starts share none;
 * for a failing capability it also sets what each side gives.
 */
bool cap_series_compare(ast_t* sub, ast_t* super, cap_compare_t* cmp,
  cap_series_failure_t* fail);

/**
 * Compare two references to the same type parameter as cap_series_compare does,
 * but only for the capabilities that its constraint permits. The starts can
 * hold more: the smallest capability set with both trn and box is #any. Returns
 * false if the constraint permits none of the capabilities. Both have to be
 * typeparamrefs.
 */
bool cap_series_compare_permitted(ast_t* sub, ast_t* super, cap_compare_t* cmp,
  cap_series_failure_t* fail);

// Six capabilities, each with no ephemerality, ^ or !.
#define CAP_SPLIT_MAX 18

/**
 * Replay a type's recorded changes from `start`, a single capability with its
 * ephemerality, splitting a view whose viewing capability is a set into one
 * result per member of the set and applying CAPENTRY_EPH steps across all
 * active states. Writes each capability the value can have, with its
 * ephemerality, into `caps` and `ephs`, which have room for CAP_SPLIT_MAX, and
 * their number into `count`.
 * Returns false if no member gives a result for some view.
 */
bool cap_series_replay_split(ast_t* type, cap_member_t start,
  token_id* caps, token_id* ephs, int* count);

/**
 * Append each concrete `(cap, eph)` pair that a trailing-view `type` can
 * produce across all members of its start capability into `caps` and `ephs`
 * (capacity CAP_SPLIT_MAX), deduplicating against existing entries and
 * updating `count`. Returns false if `type`'s start capability is TK_NONE, if
 * the output buffer overflows, or if `!allow_partial` and some start member
 * fails split replay.
 */
bool cap_series_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, bool allow_partial);

/**
 * Whether `type` is aliased (`TK_ALIASED`), or `cap_series_owns_eph(type)` is
 * true and a replay can produce `TK_ALIASED` for some start capability. Returns
 * true in the second case when the start capability is unknown (`TK_NONE`).
 */
bool cap_series_can_be_aliased(ast_t* type);

/**
 * Whether a type has no recorded changes.
 */
bool cap_series_empty(ast_t* type);

/**
 * Whether a type has a recorded conversion (a change that is neither a view
 * nor a CAPENTRY_EPH step).
 */
bool cap_series_has_conversion(ast_t* type);

/**
 * Whether a type has a recorded conversion to a capability that keeps the `^`
 * or the `!` before it, such as iso. False if the first change is of a kind
 * that replaces what is before it, see capentry_kind_t.
 */
bool cap_series_conversion_keeps_eph(ast_t* type);

/**
 * Whether a type's recorded changes contain a view after its last conversion
 * (including when CAPENTRY_EPH entries follow that view).
 */
bool cap_series_ends_in_view(ast_t* type);

/**
 * Whether the last conversion or view in the recorded changes of `type` is a
 * CAPENTRY_CHAIN (weakened `.>` chain) entry.
 */
bool cap_series_ends_in_chain(ast_t* type);

/**
 * Whether the recorded changes of `type` say what its ephemerality is, so that
 * a `^` or a `!` is another recorded change. That's so when there is a view or
 * a CAPENTRY_EPH entry after the last conversion, and for #send* and #any*,
 * which have members that are ephemeral and members that aren't. Otherwise the
 * ephemerality is only in type_eph.
 */
bool cap_series_owns_eph(ast_t* type);

/**
 * Whether `type` has recorded changes, and all of them are CAPENTRY_EPH
 * entries.
 */
bool cap_series_eph_only(ast_t* type);

/**
 * Whether a type has no recorded changes other than `!` and `^`. Also true if
 * it has no recorded changes.
 */
bool cap_series_only_modifiers(ast_t* type);

/**
 * Whether `type`, which isn't an arrow, has a `!` or a `^`, in type_eph or as a
 * recorded change that no conversion or view comes with.
 */
bool type_has_eph_modifier(ast_t* type);

/**
 * Whether `type` is a type parameter with #send* or #any*, or its `^`, so that
 * it can be an iso^ or a trn^. False for its `!`.
 */
bool is_ephemeral_star(ast_t* type);

/**
 * Whether `type` is a bare nominal type, or a TK_TYPEPARAMREF with recorded
 * capability changes that do not own ephemerality and whose resolved
 * capability does not track ephemerality (`ref`, `val`, `box`, or `tag`), so
 * it cannot carry an ephemeral (`^`) modifier.
 */
bool type_is_non_tracking_eph_leaf(ast_t* type);

/**
 * Write the operations of a type for which cap_series_eph_only is true into
 * `out`, in order, and return how many there are.
 */
int cap_series_eph_ops(ast_t* type, cap_eph_op_t out[CAP_EPH_OPS_MAX]);

// The most `!` and `^` that cap_series_modifiers gives.
#define CAP_MODIFIERS_MAX (CAP_EPH_OPS_MAX * 2)

/**
 * Like cap_series_eph_ops, but writes TK_ALIASED and TK_EPHEMERAL for the `!`
 * and the `^` that the operations consist of. Returns -1 if one of them is
 * something else.
 */
int cap_series_modifiers(ast_t* type, token_id out[CAP_MODIFIERS_MAX]);

/**
 * Write the resolved concrete capability and ephemerality of `type`'s last
 * recorded conversion into `*out_cap` and `*out_eph` (when non-NULL) and
 * return true. When a view follows the last conversion, resolve the
 * ephemerality from before that view. Return false if `type` has no concrete
 * conversion.
 */
bool cap_series_last_conversion_resolved(ast_t* type, token_id* out_cap,
  token_id* out_eph);

/**
 * Whether a type has any recorded view entry in its capability series.
 */
bool cap_series_has_view(ast_t* type);

/**
 * Append copies of the recorded changes of `src` to `dst`, which the caller
 * owns, carrying over `src`'s starting ephemerality before any leading views
 * or ephemerality steps. The changes of `src` replace those of `dst` if the
 * first is of a kind that replaces, see capentry_kind_t. Returns true when
 * `src` has no changes or replaying `dst` after appending succeeds, and false
 * otherwise.
 */
bool cap_series_append(ast_t* dst, ast_t* src);

/**
 * Whether two types have the same recorded changes (and, when non-empty, the
 * same starting ephemerality) and the same pending alias capset origin (and
 * starting capset when pending), ignoring where in the source they were made.
 */
bool cap_series_equal(ast_t* a, ast_t* b);

/**
 * Fold `type`'s starting ephemerality and any leading CAPENTRY_EPH steps into
 * the results for ephemeral, plain, and aliased inputs. When the first
 * recorded change is a conversion, leaves `*f_eph`, `*f_none`, and `*f_aliased`
 * as the identity mapping and does not apply `type_start_eph`. If `out_next`
 * is not NULL, stores the first non-CAPENTRY_EPH entry (or NULL if none).
 */
void cap_series_eph_triple(ast_t* type, ast_t** out_next, token_id* f_eph,
  token_id* f_none, token_id* f_aliased);

/**
 * Whether two types record the same capability and ephemerality changes,
 * independent of their starting or cached result capabilities except when
 * either starts with a pending alias capset (in which case both must start
 * with the same pending capset). Treats equivalent recorded and unrecorded
 * `!` or `^` modifiers as equal.
 */
bool cap_changes_equal(ast_t* a, ast_t* b);

/**
 * Replay the capability and ephemerality changes of a TK_TYPEPARAMREF on a
 * single concrete starting capability and ephemerality `start`, matching
 * reification (`reify_typeparamref_typearg` and `cap_series_append`). When
 * `type_starts_with_pending_capset(type)` is true, `start` is ignored and the
 * pending capset's own possible capabilities are returned instead. Writes the
 * distinct `(cap, eph)` results into `caps` and `ephs` (each with room for
 * CAP_SPLIT_MAX) and stores their number in `*count`. Returns false if
 * `start.cap` is TK_NONE (for non-pending types), a conversion gives TK_NONE,
 * a view has no result, or any step exceeds CAP_SPLIT_MAX.
 */
bool cap_param_replay_split(ast_t* type, cap_member_t start, token_id* caps,
  token_id* ephs, int* count);

/**
 * Whether two TK_TYPEPARAMREF nodes for a matched type parameter produce the
 * same capability and ephemerality across every capability either constraint
 * permits, or all CAPSET_ANY_STAR capabilities if either constraint is
 * unsatisfiable. Also tests `iso!` when `tag` is permitted and `trn!` when
 * `box` is permitted, normalizing aliased results with `cap_aliasing` so
 * `iso!` equals `tag` and `trn!` equals `box`. Treats equivalent recorded and
 * unrecorded `!` or `^` changes as equal.
 */
bool cap_param_equal(ast_t* a, ast_t* b);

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
 * The TK_VIEWMODS child of an arrow, or NULL. The child records the `!` and
 * `^` steps applied to the arrow as a whole, `(L->R)!` and not `L->(R!)`, as
 * CAPENTRY_EPH entries in the same canonical form as a capability series.
 */
ast_t* arrow_mods(ast_t* arrow);

/**
 * Whether an arrow has no whole-type `!` or `^` steps.
 */
bool arrow_mods_empty(ast_t* arrow);

/**
 * Record `op` on an arrow the caller owns, after the steps it already has,
 * and fold the steps into canonical form. This records the step whatever the
 * arrow's capabilities are: viewpoint_arrow_apply_eph computes whether the
 * arrow needs it. Returns false if `op` changes nothing.
 */
bool arrow_mods_append(ast_t* arrow, cap_eph_op_t op, ast_t* pos);

/**
 * Returns the ephemerality after an arrow's recorded steps apply to
 * `(cap, eph)`, a capability the arrow gives without them.
 */
token_id arrow_mods_apply(ast_t* arrow, token_id cap, token_id eph);

/**
 * A copy of `type` with capability `cap` and ephemerality `eph`, recorded as
 * an unisolated change at `pos`.
 */
ast_t* type_unisolated(ast_t* type, token_id cap, token_id eph, ast_t* pos);

/**
 * Whether an arrow's recorded steps can leave a value ephemeral.
 */
bool arrow_mods_may_leave_ephemeral(ast_t* arrow);

/**
 * Whether an arrow's recorded steps can leave a value aliased (`!`).
 */
bool arrow_mods_may_end_aliased(ast_t* arrow);

/**
 * Apply an arrow's recorded steps to `(cap, eph)`, a capability the arrow
 * gives without them, and normalise the result with cap_aliasing.
 */
void arrow_mods_apply_pair(ast_t* arrow, token_id* cap, token_id* eph);

/**
 * Write an arrow's recorded steps, in order, into `out` and return how many
 * there are (at most two).
 */
size_t arrow_mods_ops(ast_t* arrow, cap_eph_op_t out[2]);

/**
 * The text of the modifier at `index`, in the order that they apply: `!`, `^`,
 * or `unaliased` for an unalias, which has no symbol. NULL if `index` is past
 * the last one. For an arrow, these are the modifiers of the arrow as a whole.
 * For a type parameter whose only recorded changes are modifiers, they are
 * those modifiers. type_eph can have the `^` too, so print one or the other.
 * Any other type has none here. One recorded change can give two modifiers,
 * such as `!` and then `^`.
 */
const char* type_modifier_text(ast_t* type, size_t index);

/**
 * Whether two arrows have the same recorded steps.
 */
bool arrow_mods_equal(ast_t* a, ast_t* b);

/**
 * Pass an arrow's recorded steps to `append`, so that two arrows with the same
 * steps give the same sequence.
 */
void arrow_mods_fingerprint(ast_t* arrow, void (*append)(uint32_t));

/**
 * Whether `cap` is a capability set, such as #read, rather than a single
 * capability.
 */
bool is_cap_set(token_id cap);

/**
 * Whether `def` is a bare type definition (annotated with `ponyint_bare`).
 */
bool is_bare_def(ast_t* def);

/**
 * Whether `type` is a TK_NOMINAL whose definition is a bare type.
 */
bool is_bare_nominal(ast_t* type);

/**
 * Whether `cap` is compatible with a resolved concrete bare type (val, box,
 * tag, or a capability set).
 */
bool cap_compatible_with_bare(token_id cap);

/**
 * Whether `type` is a TK_TYPEPARAMREF that starts with a pending alias
 * capability set, either directly or before its recorded capability changes.
 */
bool type_starts_with_pending_capset(ast_t* type);

/**
 * Decode the pre-series capability set and ephemerality (after `cap_aliasing`)
 * for a TK_TYPEPARAMREF with `type_starts_with_pending_capset(type)`. Returns
 * false if the starting capability is TK_NONE.
 */
bool cap_typeparam_pending_start(ast_t* type, token_id* out_cap,
  token_id* out_eph);

/**
 * Whether `type` is a pending-capset TK_TYPEPARAMREF that reifies to a
 * capability set constraint (rather than a single concrete capability or a
 * viewpoint whose viewing side is itself a capability set).
 */
bool cap_typeparam_is_capset_constraint(ast_t* type);

/**
 * Return the bitmask of all possible `(cap, eph)` members of a TK_TYPEPARAMREF
 * `type`, handling both empty and non-empty cap series and post-conversion
 * ephemerality when `!cap_series_owns_eph(type)`. Returns CAPSET_NONE if `type`
 * has no capability or replay fails.
 */
capset_t cap_typeparam_possible_capset(ast_t* type);

/**
 * Expand all possible `(cap, eph)` members of a TK_TYPEPARAMREF `type` into
 * `out` (which must have room for CAP_MEMBERS_MAX entries) and store the count
 * in `*count`. Returns false if `type` has no capability or replay fails.
 */
bool cap_typeparam_possible_caps(ast_t* type, cap_member_t* out, int* count);

/**
 * Narrow the starting capability of `type` to `cap`. For a pending alias
 * capset narrowed to a concrete capability, records a CAPENTRY_ALIAS
 * conversion so `type_starts_with_pending_capset` stays true; otherwise calls
 * `type_set_start_cap`.
 */
void type_narrow_start_cap(ast_t* type, token_id cap);

/**
 * Give `type`, a TK_TYPEPARAMREF that the caller owns, the capability set `cap`
 * and the `!` or `^` in `eph` in place of everything that was on it, so that
 * `type_starts_with_pending_capset` is true for it.
 */
void type_set_pending_capset(ast_t* type, token_id cap, token_id eph);

/**
 * Resolve trailing `!` or `^` against a concrete capability (`iso!` -> tag,
 * `trn!` -> box, `ref`/`val`/`box`/`tag` + `!`/`^` -> unchanged cap with
 * TK_NONE, `iso^`/`trn^` -> keep TK_EPHEMERAL).
 */
void cap_resolve_concrete_modifier(token_id* cap, token_id* eph);

/**
 * If `type`'s recorded changes start with a CAPENTRY_ALIAS and do not end in a
 * view, write the last conversion's capability and `type_eph(type)` into
 * `out_cap`/`out_eph` and return true. Works even when `type_start_cap` is
 * TK_NONE.
 */
bool cap_series_written_result(ast_t* type, token_id* out_cap,
  token_id* out_eph);

/**
 * The result capability of the last conversion entry in `type`'s recorded
 * changes (across all conversion kinds), or TK_NONE if `type` has none.
 * Works even when `type_start_cap` is TK_NONE.
 */
token_id cap_series_last_conversion_result(ast_t* type);

/**
 * Return the first conversion entry result in `type`'s recorded changes that
 * is not compatible with bare types (i.e. !cap_compatible_with_bare), or
 * TK_NONE if every conversion entry is compatible with bare types.
 */
token_id cap_series_incompatible_bare_cap(ast_t* type);

/**
 * The ephemerality child node of a TK_NOMINAL, TK_TYPEPARAMREF, or
 * TK_TYPEALIASREF type node.
 */
ast_t* type_eph_node(ast_t* type);

/**
 * If `type` is a bare nominal and `cap` is compatible with bare types
 * (`val`, `box`, `tag`, or a capability set), replace `type`'s capability
 * with `val`, clear recorded changes, and set ephemerality to `TK_NONE` —
 * unless `type` already carries an incompatible capability (which is preserved
 * for validation). Return true if `type` is a bare nominal and `cap` is
 * compatible with bare types.
 */
bool type_normalize_bare_cap(ast_t* type, token_id cap);

/**
 * Replace `type`'s recorded changes with a plain, ephemeral (`consume_eph`),
 * or aliased (`alias_count > 0`) form. When `c0_is_eph` is true, record
 * `alias_count` alias steps on a `#send*`/`#any*` start capability; otherwise
 * set TK_ALIASED directly (`alias_count == 1`).
 */
void type_set_canonical_eph(ast_t* type, int alias_count, bool consume_eph,
  bool c0_is_eph, ast_t* pos);

/**
 * Write the single capabilities that `cap` can stand for into `out`, which has
 * room for CAP_MEMBERS_MAX, and return how many there are. A single capability
 * stands for itself, and TK_NONE for nothing. Each member gets the ephemerality
 * `eph` as it is, so `iso!` stays an aliased iso. Use capset_of for the set
 * after `!` and `^` are applied. For #send* and #any*, `eph` has to be TK_NONE,
 * and each member has its own ephemerality.
 */
int cap_members(token_id cap, token_id eph, cap_member_t* out);

/**
 * The set that `cap` stands for once `eph` is applied: `iso!` gives `{tag}`,
 * and `#send^` gives `{iso^, val, tag}`.
 */
capset_t capset_of(token_id cap, token_id eph);

/**
 * Write the members of `set` into `out`, which has room for CAP_MEMBERS_MAX,
 * and return how many there are. The ephemeral ones come last.
 */
int capset_members(capset_t set, cap_member_t* out);

// CAP_MEMBERS_MAX plus `iso!` (when tag is in the set) and `trn!` (when box is
// in the set), which satisfy `tag` and `box` constraints as type arguments.
#define CAP_PERMITTED_MEMBERS_MAX (CAP_MEMBERS_MAX + 2)

/**
 * Write the members of `set` into `out`, which has room for
 * CAP_PERMITTED_MEMBERS_MAX. Includes `iso!` when CAPSET_TAG is in `set`, and
 * `trn!` when CAPSET_BOX is in `set`. Returns the number written.
 */
int capset_permitted_members(capset_t set, cap_member_t* out);

/**
 * Set `cap` and `eph` to the capability, with its ephemerality, that is exactly
 * `set`. Returns false if there is none, as for the empty set and for
 * `{iso^, tag}`.
 */
bool capset_name(capset_t set, token_id* cap, token_id* eph);

/**
 * Write a recorded change into `buf` as the AST printer shows it, and return
 * its length, as snprintf does. A conversion prints its kind, its operands,
 * and then the ephemerality before the change and the capability it gives,
 * such as `(capentry consume val ^->val)`. A start entry prints its starting
 * capability and ephemerality, such as `(capentry start ->#send!)`. A view
 * prints the viewing capability, the ephemerality before the view, and what it
 * gives, such as `(capentry view-upper box->_=box)`. An ephemerality step
 * prints its operation, such as `(capentry eph alias)`.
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
 * Set the ephemerality of a type that the caller owns. #send* and #any* have no
 * `!` or `^` of their own. For a type with one of those, this does what a
 * written `!` or `^` does: it makes it another set, such as #send for
 * `#send*!`, and for a type parameter without recorded changes, it records a
 * change. To apply another `!` or `^` after that, use type_change_eph.
 */
void type_set_eph(ast_t* type, token_id eph);

/**
 * Change the capability of a type that the caller owns, and record the
 * change. `result` is the capability that the change gives. `op1` and `op2`
 * are the operands of the rule that made the change, or TK_NONE: for
 * CAPENTRY_RECOVER and CAPENTRY_RECOVER_VIEW, the written capability and
 * TK_TUPLETYPE for a tuple element; for CAPENTRY_CHAIN, TK_NONE for both,
 * because the result can come from several methods; for the other kinds, the
 * capability the rule names. `in_eph` is the type's ephemerality before the
 * change. `pos` is the expression that makes the change. A kind that replaces,
 * see capentry_kind_t, first removes the earlier changes and the ephemerality,
 * and doesn't record `in_eph`. Nothing is recorded when the type then has the
 * capability `result`, has no trailing view and isn't a type parameter of an
 * alias, if the type is concrete or `result` is a capability set.
 */
void type_convert(ast_t* type, capentry_kind_t kind, token_id result,
  token_id op1, token_id op2, token_id in_eph, ast_t* pos);

/**
 * Record `op` as a change at `pos` and compute the capability and the
 * ephemerality again. Does nothing and returns false unless
 * cap_series_owns_eph(type) is true. Also returns false when the recorded
 * changes can't be replayed. The ephemerality is then what `op` makes of it, or
 * if the start is TK_NONE, still what it was.
 */
bool type_apply_eph(ast_t* type, cap_eph_op_t op, ast_t* pos);

/**
 * Give `type`, a type parameter, the capability `cap` with the ephemerality
 * `eph`. Its type argument must be able to have that capability. This removes
 * the recorded changes of `type`. If `eph` is TK_EPHEMERAL, type_is_instance is
 * true for `type` afterwards.
 */
void type_set_instance(ast_t* type, token_id cap, token_id eph);

/**
 * Whether type_set_instance or type_mark_instances marked `type` as an iso^ or
 * a trn^. The mark stays when a change is recorded on `type`, except for a
 * CAPENTRY_ALIAS conversion. type_clear_changes removes it.
 */
bool type_is_instance(ast_t* type);

/**
 * Mark each type parameter in `type` that has a `^` and no recorded changes, so
 * that type_is_instance is true for it. Looks into unions and intersections,
 * but not into tuples, viewpoints or type aliases. `type` is the bound of a
 * marked type parameter: if B is an iso^ and its constraint is A, A is an iso^
 * too.
 */
void type_mark_instances(ast_t* type);

/**
 * If type_is_instance(type) is true and `type` has a `^` and no recorded
 * changes, record a `!` on it and return true. Otherwise do nothing and return
 * false. Without the record, the `!` is lost: the upper bound of an `A iso` is
 * a C iso^ if the constraint of A is a C iso^.
 */
bool type_alias_instance(ast_t* type);

/**
 * Do what `op` does to the ephemerality of `type`: with type_record_eph if
 * type_must_record_eph(type) is true, with type_apply_eph if
 * cap_series_owns_eph(type) is true, and with type_set_eph otherwise.
 */
void type_change_eph(ast_t* type, cap_eph_op_t op, ast_t* pos);

/**
 * Whether `type` is a type parameter whose capability isn't known yet, with
 * nothing on it but `!` and `^`, if anything. type_eph has room for only one of
 * them. Use type_record_eph to add another.
 */
bool type_must_record_eph(ast_t* type);

/**
 * Do `op` to `type`, a type parameter whose capability isn't known yet, after
 * the `!` and `^` that it has. If the result is a single `!` or `^`, `type` is
 * the same as if that was written on it. Otherwise, the changes are recorded,
 * with the position `pos`.
 */
void type_record_eph(ast_t* type, cap_eph_op_t op, ast_t* pos);

/**
 * The operation of a written `eph`, TK_ALIASED or TK_EPHEMERAL.
 */
cap_eph_op_t cap_eph_op(token_id eph);

/**
 * Record that a type the caller owns is now seen through a viewpoint, as
 * viewpoint_upper or viewpoint_lower computes it. `kind` is
 * CAPENTRY_VIEW_UPPER or CAPENTRY_VIEW_LOWER. `k` and `k_eph` are the viewing
 * capability and its ephemerality, and `in_eph` is the type's ephemerality
 * before the view. `result` and `result_eph` are what the view gives. Nothing
 * is recorded when a single-capability view leaves a concrete type without a
 * trailing view or capability set at the same capability and ephemerality.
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
 * The ephemerality a type starts from, before any recorded change.
 */
token_id type_start_eph(ast_t* type);

/**
 * Set the start capability of a type that the caller owns. Its recorded
 * changes and start ephemerality stay, except in the case below. Call this
 * only on a type with no recorded changes, on one whose start is TK_NONE, or
 * on a type parameter reference. The changes are replayed on the new start
 * (updating ephemerality too for trailing views).
 * The exception is a type whose start is TK_NONE and whose recorded changes are
 * only `!` and `^`, when neither `cap` nor what typeparam_declared_cap gives is
 * TK_NONE, #send* or #any*. A single `!` or `^`, or nothing, replaces the
 * changes then, whichever has the same effect.
 * If `cap` is #send* or #any* and the type has a `!` or a `^` that isn't
 * recorded, this does to it what type_set_eph does. If the recorded start has
 * one, the start becomes the set without iso^, and the `^` stays.
 */
void type_set_start_cap(ast_t* type, token_id cap);

/**
 * Set the capability of a type that the caller owns, and that has no recorded
 * changes, to `cap`. Then set its ephemerality to `eph` as type_set_eph does.
 * TK_NONE is no `!` or `^`. A `!` or a `^` that the type had is dropped first,
 * so unlike with type_set_start_cap, it doesn't change what `cap` means.
 */
void type_replace_cap_eph(ast_t* type, token_id cap, token_id eph);

/**
 * Discard the recorded changes of a nominal type or type parameter reference
 * that the caller owns, so the type keeps only its start capability; its
 * ephemerality is unchanged. type_is_instance is false for it afterwards.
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
 * The capability of `this` in a `fun box` method that is called on a receiver
 * with capability `cap` and ephemerality `eph`. TK_NONE if `cap` isn't a single
 * capability.
 *
 * A non-ephemeral `trn` gives `box`, because the caller still holds the `trn`
 * and can later turn it into a `val`. `kept` says whether the call retains its
 * receiver, as `.>` and `~` do; a kept `trn^` gives `box` for the same reason,
 * while an unkept `trn^` gives `ref`.
 */
token_id cap_box_this(token_id cap, token_id eph, bool kept);

/**
 * Bitmask of possible `this` capabilities (`ref`, `val`, `box`) for a `fun box`
 * call.
 */
enum
{
  CAP_DISPATCH_MASK_NONE = 0,
  CAP_DISPATCH_MASK_REF = 1 << 0,
  CAP_DISPATCH_MASK_VAL = 1 << 1,
  CAP_DISPATCH_MASK_BOX = 1 << 2
};

/**
 * If `mask` has exactly one bit set, return its capability token (`TK_REF`,
 * `TK_VAL`, or `TK_BOX`); otherwise return `TK_NONE`.
 */
static inline token_id cap_dispatch_mask_single(uint8_t mask)
{
  switch(mask)
  {
    case CAP_DISPATCH_MASK_REF: return TK_REF;
    case CAP_DISPATCH_MASK_VAL: return TK_VAL;
    case CAP_DISPATCH_MASK_BOX: return TK_BOX;
    default: return TK_NONE;
  }
}

/**
 * Result of evaluating the dispatched `this` capability of a `fun box`
 * receiver.
 */
typedef enum dispatch_this_t
{
  DISPATCH_THIS_REF,
  DISPATCH_THIS_VAL,
  DISPATCH_THIS_BOX,
  DISPATCH_THIS_OPEN,
  DISPATCH_THIS_UNDEFINED
} dispatch_this_t;

/**
 * Single-bit CAP_DISPATCH_MASK_* for cap_box_this(cap, eph, kept), or
 * CAP_DISPATCH_MASK_NONE when `cap` is not a concrete single capability.
 */
uint8_t cap_box_this_mask(token_id cap, token_id eph, bool kept);

/**
 * Evaluate the dispatched `this` capability for calling a `fun box` method on
 * `type` (`kept` is true for `.>` and `~`). The evaluation doesn't use type
 * arguments or the capability of `this`. `tag` gives DISPATCH_THIS_BOX, as in
 * cap_box_this.
 *
 * Returns DISPATCH_THIS_UNDEFINED if the receiver or a member of it is a tuple,
 * or if no member has a capability: an intersection with no capability that
 * satisfies all its members, or an alias that only unfolds to itself. A tuple,
 * or an intersection member with no capability, gives this result even if
 * another member is open.
 *
 * Otherwise, returns DISPATCH_THIS_OPEN for NULL, for a type that depends on a
 * type argument or on `this`, for an arrow with a view context and for a view
 * through `tag`.
 */
dispatch_this_t cap_dispatch_this(ast_t* type, bool kept);

/**
 * Whether `type` is a concrete receiver whose capabilities are all `tag`
 * (including `TK_TAG`, `C tag`, all-`tag` unions/intersections, arrows between
 * concrete types that give `tag`, and aliases unfolding to them).
 */
bool cap_dispatch_is_all_tag(ast_t* type);

/**
 * Callback returning whether `tp_ref` (a `TK_TYPEPARAMREF`) can be
 * instantiated with a union type.
 */
typedef bool (*cap_tp_union_fn)(ast_t* tp_ref, void* ctx);

/**
 * Optional step-budget callback returning false when a work limit is reached.
 */
typedef bool (*cap_step_fn)(void* ctx);

/**
 * The result of evaluating the dispatched `this` capability of a receiver. If
 * the parts of a type have different statuses, the greatest one is the result,
 * with these exceptions. A union with an OK member ignores members that are
 * CYCLE or EMPTY. An intersection with an OK member ignores members that are
 * CYCLE, and one with an EMPTY member is EMPTY unless another member is
 * UNDEFINED.
 */
typedef enum cap_dispatch_status_t
{
  CAP_DISPATCH_OK,

  // Every path leads back to an alias that is being unfolded.
  CAP_DISPATCH_CYCLE,

  // An intersection has no capability that satisfies all its members.
  CAP_DISPATCH_EMPTY,

  // The capabilities can't be listed: the type is open for this caller, it can
  // be a tuple, a work limit was reached, or some of the listed capabilities
  // can't be seen through. The receiver can still have a capability.
  CAP_DISPATCH_UNKNOWN,

  // The receiver, or a member of it, is seen through `tag` whatever its type
  // arguments are.
  CAP_DISPATCH_UNREADABLE,

  // A member of the receiver is a tuple.
  CAP_DISPATCH_UNDEFINED
} cap_dispatch_status_t;

/**
 * The combinations of capabilities that a receiver can have. A union has one
 * capability for each member, so what it has at one instantiation is a set of
 * capabilities. Each bit stands for one such set.
 *
 * With CAP_DISPATCH_OK, no bits set means that the receiver has no
 * instantiation. With any other status, the bits have no meaning.
 *
 * An intersection in a value type has a capability at every instantiation, so
 * the bits don't show one at which it has none. The members of
 * `T->A trn & T->B trn` are evaluated separately, so `T` can be a ref in one
 * and a val in the other. They have no capability in common then, but that
 * isn't an instantiation, and it is left out.
 */
typedef struct cap_combos_t
{
  uint64_t bits[4];
} cap_combos_t;

/**
 * Add the combinations in `other` to `set`.
 */
void cap_combos_merge(cap_combos_t* set, const cap_combos_t* other);

/**
 * Where a type is in a receiver. This helps to decide whether an arrow is
 * evaluated from its two sides or as a whole. A union member has the position
 * of its union.
 */
typedef enum cap_dispatch_pos_t
{
  // The receiver itself, or the receiver of a dispatched `this` inside it.
  CAP_DISPATCH_POS_TOP,

  // The right side of an arrow that is evaluated from its two sides, unless the
  // arrow is at CAP_DISPATCH_POS_PART.
  CAP_DISPATCH_POS_RIGHT,

  // An intersection member, the left side of an arrow that is evaluated from
  // its two sides, or the right side of such an arrow that is itself at this
  // position.
  CAP_DISPATCH_POS_PART,

  CAP_DISPATCH_POS_COUNT
} cap_dispatch_pos_t;

typedef struct alias_memo_t alias_memo_t;
typedef struct cap_dispatch_result_t cap_dispatch_result_t;

/**
 * The results for aliases at one cap_dispatch_pos_t. Zero-initialize it, and
 * free it with cap_dispatch_memo_free.
 */
typedef struct cap_dispatch_memo_t
{
  alias_memo_t* aliases;
  cap_dispatch_result_t* results;
} cap_dispatch_memo_t;

void cap_dispatch_memo_free(cap_dispatch_memo_t* memo);

/**
 * Lists the `(cap, eph)` pairs that `node` can have, for a node that isn't a
 * union, an intersection or an alias. Must not return CAP_DISPATCH_CYCLE or
 * CAP_DISPATCH_EMPTY.
 */
typedef cap_dispatch_status_t (*cap_leaf_caps_fn)(ast_t* node, token_id* caps,
  token_id* ephs, int* count, void* ctx);

typedef struct cap_dispatch_frame_t cap_dispatch_frame_t;

/**
 * Evaluates a union once for each capability of a type parameter or `this` in
 * it, so that all its members use the same one. It can call cap_dispatch_combos
 * on each alternative, with the same `pos` and `active`. Returns true if it
 * wrote the result to `status` and `out`. Returns false if there is nothing to
 * split or a work limit was reached. The members are then evaluated separately.
 * Not called for a union at CAP_DISPATCH_POS_PART.
 */
typedef bool (*cap_union_split_fn)(ast_t* union_node, cap_dispatch_pos_t pos,
  cap_dispatch_frame_t* active, cap_dispatch_status_t* status,
  cap_combos_t* out, void* ctx);

/**
 * Returns the memo for aliases at `pos`, or NULL to not use one.
 */
typedef cap_dispatch_memo_t* (*cap_memo_slot_fn)(cap_dispatch_pos_t pos,
  void* ctx);

/**
 * Returns whether `recv` can be instantiated with a tuple type. If so, a result
 * of CAP_DISPATCH_OK becomes CAP_DISPATCH_UNKNOWN.
 */
typedef bool (*cap_can_be_tuple_fn)(ast_t* recv, void* ctx);

/**
 * Sentinel returned by `cap_cycle_epoch_fn` to suppress alias memoization for
 * the current call (for example when a caller's work budget is exhausted).
 */
#define CAP_CYCLE_EPOCH_NO_MEMO SIZE_MAX

/**
 * Returns a count that increases each time the caller finds a cycle. A result
 * isn't memoized if the count changes while it is computed, because it can
 * depend on where the evaluation started.
 */
typedef size_t (*cap_cycle_epoch_fn)(void* ctx);

/**
 * Every callback can be NULL. With no `leaf_caps`, a type parameter, `this` and
 * an arrow with a view context are CAP_DISPATCH_UNKNOWN. With no
 * `tp_can_be_union`, every type parameter can be a union.
 */
typedef struct cap_dispatch_ops_t
{
  cap_leaf_caps_fn leaf_caps;
  cap_tp_union_fn tp_can_be_union;
  cap_can_be_tuple_fn can_be_tuple;
  cap_union_split_fn try_union_split;
  cap_memo_slot_fn memo_slot;
  cap_step_fn step_ok;
  cap_cycle_epoch_fn cycle_epoch;

  // Leave out capabilities seen through `tag`. The status is
  // CAP_DISPATCH_UNREADABLE only if that leaves none for a member.
  bool skip_unreadable;

  // Whether `leaf_caps` lists every pair that a node can have. If not, an
  // intersection with a union in it counts as having any of its pairs together,
  // and so does the left side of an arrow.
  bool leaf_lists_all;
  void* ctx;
} cap_dispatch_ops_t;

/**
 * Evaluate the capability combinations of `type` at `pos`, inside an evaluation
 * that is unfolding the aliases in `active`.
 */
cap_dispatch_status_t cap_dispatch_combos(ast_t* type, cap_dispatch_pos_t pos,
  const cap_dispatch_ops_t* ops, cap_dispatch_frame_t* active,
  cap_combos_t* out);

/**
 * Evaluate the CAP_DISPATCH_MASK_* bitmask of possible `this` capabilities for
 * calling a `fun box` method on `recv` (`kept` is true for `.>` and `~`). The
 * mask is CAP_DISPATCH_MASK_NONE if the status isn't CAP_DISPATCH_OK or if
 * `recv` has no instantiation.
 */
cap_dispatch_status_t cap_dispatch_mask_eval(ast_t* recv, bool kept,
  const cap_dispatch_ops_t* ops, uint8_t* out_mask);

/**
 * The receiver capability that chooses which version of a method a call on
 * `type` runs. An object has no capability at runtime, so a union has one for
 * all its members: ref, val or box, the capability of `this` in a `fun box`
 * method. For another type it is the type's own capability; pass the
 * dispatched `this` type (from `lookup_receiver_this`, which may be a bare
 * capability or `TK_DISPATCHTHIS*`) for `fun box` calls.
 *
 * TK_NONE for a tuple, and for a type whose capability isn't known before
 * reification: an arrow, an open `TK_DISPATCHTHIS*`, or a union with a member
 * that is an arrow or has a capability set. But such a union gives box if its
 * other members are enough to make it box: one of them gives box, or two of
 * them give different capabilities. A type parameter with a capability set
 * gives that set.
 */
token_id cap_dispatch(ast_t* type);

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
 * If a view through `outer` of a view through `inner` is the same as a view
 * through one capability, for every type, returns that capability. Returns
 * TK_NONE otherwise. Both are ref, val or box.
 */
token_id cap_view_twice(token_id outer, token_id inner);

/**
 * Returns the lower bounds of left->right.
 */
bool cap_view_lower(token_id left_cap, token_id left_eph,
  token_id* right_cap, token_id* right_eph);

bool cap_sendable(token_id cap);

bool cap_mutable(token_id cap);

/**
 * The type with iso and trn changed to ref, as when a method is called on an
 * isolated receiver. An arrow that can be iso or trn becomes its target. That
 * target, or a type parameter with a capability set that can be iso or trn,
 * gets the least upper bound of every capability it can have after the change.
 * So this->A iso becomes A tag, and A #any becomes A ref for
 * `A: (X trn | X ref)`. `pos` is the call, and the recorded change keeps its
 * position.
 */
ast_t* unisolated(ast_t* type, ast_t* pos, pass_opt_t* opt);

PONY_EXTERN_C_END


#endif
