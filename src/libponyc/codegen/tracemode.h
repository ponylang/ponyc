#ifndef CODEGEN_TRACEMODE_H
#define CODEGEN_TRACEMODE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/** The capability that one member of a holder type contributes to the trace
 * mode of an object the member can hold. A holder type is the static type
 * that code holds a value through, such as a parameter, field, `Array` element
 * or stack root type.
 *
 * `member` must be a member of a normalized holder type: a nominal type, an
 * intersection whose parts are nominal types or such intersections, or a
 * type alias reference that unfolds to one of these. A union inside an
 * intersection, such as `((A | B) & C)`, has no single capability, because
 * which arm holds the object depends on the object, so normalization has to
 * distribute the intersection over the union first.
 *
 * A `!` capability resolves to its alias capability (`iso!` gives `tag`,
 * `trn!` gives `box`), and `^` is dropped. An intersection gives
 * `trace_isect_cap` of its parts.
 *
 * Returns TK_NONE, after a failed assertion in debug builds, for any other
 * kind of member or for a type alias reference that doesn't unfold.
 */
token_id trace_member_cap(ast_t* member);

/** The capabilities of the members of a holder type that can hold an
 * object. Start with every field `false`.
 */
typedef struct trace_caps_t
{
  bool tag;
  bool ref;
  bool box;
  bool val;
  bool unique;  // iso or trn
} trace_caps_t;

/** Whether every field is `false`.
 */
bool trace_caps_none(const trace_caps_t* caps);

/** The capability of an intersection. `parts` holds the capabilities of the
 * intersection's non-`tag` parts, added with `trace_caps_add`; `parts->tag` is
 * ignored. Returns `tag` if no such part was added, `val` if every part added
 * is `val`, `box` if every part added is `val` or `box` and at least one is
 * `box`, `iso` if every part added is `iso` or `trn`, and `ref` otherwise.
 */
token_id trace_isect_cap(const trace_caps_t* parts);

/** The capability with which to trace the target of a non-null
 * `NullablePointer[A]` whose own capability is `outer` and whose target `A` has
 * the capability `target`, both after `cap_single`: `tag` for a `tag` `outer`;
 * `box` for a `box` `outer` over an `iso` `target`; `ref` for a `ref` `outer`
 * over an `iso` or `trn` `target`; otherwise the ephemeral viewpoint
 * `outer^->target` without its `^`. For a nested `NullablePointer`, call this
 * function again with the result as `outer`.
 */
token_id trace_nullable_target_cap(token_id outer, token_id target);

/** Splits a holder type into the members that can hold a boxed or inline
 * tuple, as two new TK_UNIONTYPE nodes that the caller frees:
 * - `*tuples` gets one tuple type for each way the holder can hold a tuple.
 *   An intersection of tuples of one arity becomes the tuple of the
 *   intersections of their elements, and a tuple intersected with an empty
 *   interface `I` becomes the tuple of each element intersected with `I`.
 * - `*ifaces` gets each empty interface, or intersection of empty
 *   interfaces, that can hold a tuple whole.
 *
 * Aliases are unfolded and unions flattened, and intersections are
 * distributed over unions. A member that can hold no tuple is left out, such
 * as a class, a trait, a non-empty interface, or a tuple intersected with one
 * of those or with a tuple of another arity. Elements are left as
 * written: split an element's type again to trace a nested tuple.
 */
void trace_holder_split(ast_t* holder, ast_t** tuples, ast_t** ifaces,
  pass_opt_t* opt);

/** Adds the capability of one member that can hold the object. `cap` must be
 * a capability that `trace_member_cap` returns, never TK_NONE. Any other
 * value fails an assertion in debug builds and counts as `tag` in release
 * builds, so the mode errs toward opaque.
 */
void trace_caps_add(trace_caps_t* caps, token_id cap);

/** The trace mode for an object held through members with these
 * capabilities:
 * 1. PONY_TRACE_OPAQUE if any member is `tag`.
 * 2. Otherwise PONY_TRACE_MUTABLE if any member is `ref` or `box`.
 * 3. Otherwise PONY_TRACE_IMMUTABLE if any member is `val`.
 * 4. Otherwise PONY_TRACE_MUTABLE: every member is `iso` or `trn`.
 *
 * The result doesn't depend on the order of the `trace_caps_add` calls. At
 * least one capability must have been added.
 */
int trace_caps_mode(const trace_caps_t* caps);

/** Whether a value held through the tuple type `tuple` may have an object that
 * is traced as PONY_TRACE_MUTABLE because of that type. `tuple` must be a
 * tuple type from `trace_holder_split`.
 *
 * If a live `iso` or `trn` empty interface, such as `Any iso`, holds the same
 * tuple, the tuple can come from a `recover`, so one object in it can be
 * reachable from another one. If code can take one of the objects out with a
 * mutable capability, it can write what that object reaches. So each object in
 * the tuple that would be PONY_TRACE_IMMUTABLE is traced as PONY_TRACE_MUTABLE
 * instead, which also reaches every field an immutable trace reaches. If no
 * tuple type gives an object a mutable capability, code can't write to any of
 * them, and they stay PONY_TRACE_IMMUTABLE.
 *
 * box_level_body in gentrace.c emits this rule as run-time values.
 * line_up_tuple there and matching_mode in tracemode.c apply it at compile
 * time. If the two differ, check_undecided_bare misses an error or reports one
 * for a valid program. This function looks only at the
 * capabilities in the type, so it can be true although no object in the value
 * is mutable: another tuple type can give the object `val` or `tag`, and a
 * union element can hold a value through another member, or hold a number.
 *
 * If a nested tuple type may be mutable, so may each tuple type around it.
 */
bool trace_tuple_may_be_mutable(ast_t* tuple, pass_opt_t* opt);

/** The capabilities that one tuple or empty interface of a holder type gives to
 * one object in a value.
 */
typedef struct trace_leaf_t
{
  // No capability is set for a value whose trace doesn't depend on the mode,
  // such as a number.
  trace_caps_t caps;

  // The tuples that the object is in have the levels 1, 2 and so on, from the
  // outermost. This is the level of the tuple that an `iso` or `trn` empty
  // interface holds, or 0 without one.
  uint32_t unique_level;

  // The level of a tuple held through a tuple type for which
  // trace_tuple_may_be_mutable is true, or 0 without one. Of the levels where
  // an `iso` or `trn` empty interface may start to hold the tuple, it's the
  // innermost. The types of the tuples around it may be mutable too.
  uint32_t mutable_level;
} trace_leaf_t;

/** A tuple or an empty interface of a holder type that can match a value.
 * `checks` has the undecided subtype checks, each as a number that identifies
 * it. It matches the value if all of them succeed.
 */
typedef struct trace_row_t
{
  size_t* checks;
  size_t check_count;
  trace_leaf_t leaf;

  // Set if no value comes from this row. The row can still match a value that
  // comes from a row without this.
  bool only_with_other;
} trace_row_t;

/** Gets a conflict from trace_row_conflicts: the object's trace mode changes if
 * the checks of rows[other] hold in addition to those of rows[index] and
 * rows[second]. `index` and `second` can be the same.
 */
typedef void (*trace_conflict_fn)(void* arg, size_t index, size_t second,
  size_t other);

/** Calls `fn` for conflicts between the rows. The leaf of each row needs a
 * capability.
 *
 * Without a conflict, the object has the same mode with every combination of
 * answers for which a row without `only_with_other` matches. So a caller
 * doesn't have to try each combination.
 */
void trace_row_conflicts(const trace_row_t* rows, size_t count,
  trace_conflict_fn fn, void* arg);

PONY_EXTERN_C_END

#endif
