#ifndef TYPE_TYPEPARAM_H
#define TYPE_TYPEPARAM_H

#include <platform.h>
#include "ponyassert.h"
#include "cap.h"
#include "typealias.h"
#include "../ast/ast.h"
#include "../ast/frame.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// The raw constraint, following a chain of bare type-parameter constraints.
// Returns null if unconstrained, which includes a chain that loops back to a
// type parameter it has passed.
ast_t* typeparam_constraint(ast_t* typeparamref);

// The type parameter that has the constraint which typeparam_constraint()
// returns. With [A, B: A], this is A for a B.
ast_t* typeparam_chain_end(ast_t* typeparamref);

/**
 * Whether `bound`, the constraint or a bound of a type parameter, allows each
 * type. It does if it's NULL or only limits the capability, as `#send` does.
 */
bool typeparam_bound_allows_any_type(ast_t* bound);

// The definition of the nominal type that `type` stands for, or NULL if it is a
// union or another type that isn't one nominal type. For an intersection, it's
// the class among its members, or NULL if there is none. Looks through aliases
// and viewpoints, and at the constraint of a type parameter. A type parameter
// constrained by a trait or an interface can stand for any type that is a
// subtype of it, so the result is NULL for that too.
ast_t* typeparam_nominal_def(ast_t* type);

// Whether a type argument for the type parameter `def` could be a `member`,
// a member of a union in its constraint, or such a member with one capability of
// the set that it has. False only when no type argument can,
// because an iftype or a guard narrowed `def`, or because of the rest of the
// constraint.
bool typeparam_can_be(ast_t* def, ast_t* member, pass_opt_t* opt);

/**
 * Whether `constraint`, which can be the right side of an iftype condition,
 * allows a capability. `(C iso & C val)` doesn't. Also true if it names a type
 * parameter that no type argument meets: either nothing takes the branch around
 * it, or the constraint of that type parameter is the one with the error.
 */
bool typeparam_constraint_has_cap(ast_t* constraint);

// Resolve a type-parameter definition (TK_TYPEPARAM) to the canonical root of
// its ast_data chain. Every TK_TYPEPARAM's data points one step toward the
// original definition set during the scope pass; copies — made via ast_dup or
// collect_type_params — retain that link, so a parameter bound through several
// layers (e.g. an iftype condition in a lambda inside a generic method) forms
// a chain that a single dereference would not fully resolve. Comparing two
// roots tests whether the parameters denote the same type variable. A null
// input or a null link stops the walk, so the result is null only when 'def'
// is.
ast_t* typeparam_root(ast_t* def);

// Whether `constraint` is a reference to the type parameter `tp` itself. A type
// parameter that was written without a constraint, or with only #any, has that
// as its constraint.
bool is_own_constraint(ast_t* constraint, ast_t* tp);

// Whether `type` is the constraint of a type parameter, or in one at any depth.
bool in_typeparam_constraint(ast_t* type);

// The constraint that a type parameter was declared with, which says whether
// the type parameter is constructable. Substituting an enclosing type's
// arguments and narrowing don't change it. For a method that two traits
// provide with different constraints, it is the intersection of both. If the
// root TK_TYPEPARAM has a type, that is the declared constraint; otherwise it
// is the root's constraint. A type parameter reference in the root's type names
// a root, which can be outside the scope of the type parameter. NULL if `def`
// isn't a type parameter.
ast_t* typeparam_written_constraint(ast_t* def);

// Store a copy of `constraint` as the constraint that `def` was declared with,
// in place of any earlier one. Does nothing if `constraint` is NULL or TK_NONE.
// Only a root's record is read, so `def` has to be a root or become one
// (own_collected_typeparams).
void typeparam_record_written(ast_t* def, ast_t* constraint);

// A narrowing is a type parameter that an iftype condition or a method guard
// makes for the type parameter it tests, with a tighter constraint. The
// iftype or guard keeps it in a typeparam store. This returns that store, or
// NULL if `ast` is neither an iftype nor a guard.
ast_t* typeparam_narrowing_store(ast_t* ast);

// The names pass can replace the type alias on the right side of an iftype
// condition, or of a clause of a guard, by the tuple that it stands for. This
// returns the right side as it is written, or NULL if `ast` is neither an
// iftype nor a clause, or if its right side wasn't replaced.
ast_t* iftype_written_right(ast_t* ast);

// Whether `def` is a narrowing that `owner` makes, an iftype or a method guard.
// `owner` can be the TK_IFTYPEGUARD_AND or TK_IFTYPEGUARD_OR around the clause
// that keeps the narrowing.
bool typeparam_narrowed_by(ast_t* def, ast_t* owner);

// Whether `narrowing` has no condition of its own: neither the iftype condition
// nor the guard names the type parameter, but its constraint names one that is
// narrowed, directly or through others. With a condition on A, the narrowing of
// a `B: Foo[A]` has the constraint `Foo[A]`, where A is the narrowed one.
bool typeparam_is_dependent_narrowing(ast_t* narrowing);

// A copy of `right`, the right side of an iftype condition or of a clause of a
// guard that has the subject `subject`, for typeparam_narrowed_constraint. The
// `!` and `^` on the subject are first reduced to the fewest with the same
// effect. For each that is left, the copy is in a TK_ISECTTYPE that records
// which, and `modified` is set to true. If the subject's capability is
// converted, as in the type argument `Id[A] iso` for a trait, the result stands
// for any type, and `modified` is set to true too. This never sets `modified`
// to false.
ast_t* typeparam_subject_right(ast_t* right, ast_t* subject, bool* modified);

// The constraint of a narrowing: `current`, the constraint without the
// condition, together with `right`, which is from typeparam_subject_right, or
// for an `or` guard the union of those for all clauses. Takes ownership of
// both. If `modified` is true, the constraint isn't right before
// typeparam_finish_narrowing changes it.
ast_t* typeparam_narrowed_constraint(ast_t* current, ast_t* right,
  bool modified);

// The right side that typeparam_subject_right made `right` from. For an `or`
// guard, this returns the union of the copies for its clauses unchanged. A
// TK_DONTCARETYPE is returned unchanged too.
ast_t* typeparam_written_right(ast_t* right);

// `narrowed` is a narrowing of the type parameter that `arg` names. Change its
// constraint from what `arg` has to meet to what that type parameter has to
// meet. They differ if `arg` has a `!` or a `^`. If `A!` has to be a C tag, A
// can be a C iso. `narrowed` has to be in the store of a condition or a clause.
void typeparam_narrow_argument(ast_t* narrowed, ast_t* arg, pass_opt_t* opt);

// The innermost TK_ISECTTYPE in the constraint of `def`, a type parameter, that
// typeparam_finish_narrowing has to change, or NULL. In `iftype A! <: R`, R
// says what A! is and not what A is. The flatten pass changes it before the
// branch or the method is checked, and so does code that later builds such a
// constraint again. Until then, typeparam_capset ignores R.
ast_t* typeparam_modified_narrowing(ast_t* def);

// Replace R in `narrowing`, from typeparam_modified_narrowing, with what a type
// argument T for `def` meets when T, after each `!` and `^` of the subject,
// meets R. For `A! <: C tag`, T can be a C tag or a C iso, and for
// `A! <: C box`, a C box or a C trn. For `A! <: C iso`, T can only be a C iso^.
// This adds such a capability only if the constraint without the condition
// allows it. The result can allow more than such a T, and never less: it leaves
// out arrows and parts of a very large R. If no T meets R, the result only has
// capabilities from R, and the constraint without the condition may allow none
// of them (ponylang/ponyc#8002). If `use_right` is false, it also leaves out R.
// Call this only when every name that the constraint of `def` leads to is
// resolved.
void typeparam_finish_narrowing(ast_t* def, ast_t* narrowing, bool use_right,
  pass_opt_t* opt);

// The iftype or guard clause whose store holds `def`, or NULL if `def` is not
// a narrowing. An `or` guard keeps its one narrowing on its first clause.
ast_t* typeparam_origin(ast_t* def);

// The definition that a narrowing narrows, or NULL if `def` is not a
// narrowing:
// - for a guard clause, the narrowing of the same type parameter that the
//   nearest earlier clause makes;
// - otherwise the narrowing of the same type parameter that the nearest
//   iftype makes whose then branch holds `def`'s iftype;
// - otherwise, inside a guarded method's body or default arguments, the
//   guard's narrowing;
// - otherwise typeparam_root(def).
// A narrowing result is in the same tree as `def`. When several narrowings of
// the same root are in scope, as in a trait copy that passes one type for two
// parameters, the result is one of them.
ast_t* typeparam_parent(ast_t* def);

/**
 * Why a type parameter can't take a capability.
 */
typedef enum
{
  /// Its constraint allows bare types, and the capability isn't `val`.
  REFUSED_ALLOWS_BARE,
  /// The compiler can't decide if its constraint allows bare types.
  REFUSED_UNDECIDED_BARE,
  /// The compiler can't decide which capabilities its constraint allows.
  REFUSED_UNDECIDED_CAPS
} refused_reason_t;

/**
 * A concrete capability that a type parameter can't take, or that the compiler
 * can't decide about. `name` is the type parameter, or NULL if there is none.
 */
typedef struct refused_cap_t
{
  const char* name;
  token_id cap;
  token_id eph;
  refused_reason_t reason;
  /// The constraint that the compiler can't decide about, or NULL.
  ast_t* constraint;
  /// The type that the compiler made for a lambda or an object literal, if the
  /// type parameter is one of that type, or NULL.
  ast_t* literal;
  /// True if no type parameter refused the capability, but the compiler can't
  /// tell which members of a union are redundant. `name` is NULL then.
  bool undecided_union;
} refused_cap_t;

#define REFUSED_CAP_NONE \
  { NULL, TK_NONE, TK_NONE, REFUSED_ALLOWS_BARE, NULL, NULL, false }

/**
 * Why ponyc gives a value no type outside an iftype.
 */
typedef enum
{
  LEAVING_NONE,
  /// The type isn't valid there.
  LEAVING_INVALID,
  /// A type parameter can't take a capability that the type needs there, or the
  /// compiler can't decide that (`refused`).
  LEAVING_CAP,
  /// The type is over a limit (`limit`).
  LEAVING_TOO_LARGE,
  /// The compiler can't decide if the type arguments of `type` are inside their
  /// constraints.
  LEAVING_TYPEARG,
  /// The compiler can't decide if a value can be both a `type` and an `other`.
  LEAVING_OVERLAP,
  /// The compiler can't decide if `type` is a subtype of `other`.
  LEAVING_SUBTYPE,
  /// The compiler can't decide if a type argument can meet `constraint`. The
  /// type parameter `type` depends on that constraint.
  LEAVING_CONSTRAINT,
  /// The compiler can't decide which capabilities `constraint` allows, which is
  /// the constraint of the type parameter `type`.
  LEAVING_CAPS,
  /// The compiler can't decide if a type argument can meet the constraints of
  /// the type parameters in the viewpoint `type`.
  LEAVING_VIEW
} leaving_reason_t;

typedef struct leaving_fault_t
{
  leaving_reason_t reason;
  /// A text that says which limit.
  const char* limit;
  const char* type;
  const char* other;
  ast_t* constraint;
  refused_cap_t refused;
} leaving_fault_t;

#define LEAVING_FAULT_NONE \
  { LEAVING_NONE, NULL, NULL, NULL, NULL, REFUSED_CAP_NONE }

/**
 * Whether the compiler doesn't know the type outside. If so, only a type that
 * the program declares can take its place.
 */
bool leaving_type_unknown(const leaving_fault_t* fault);

/**
 * Whether the type outside depends on something that the compiler can't decide.
 */
bool leaving_type_undecided(const leaving_fault_t* fault);

/**
 * Adds to `frame` what the compiler can't decide. Call this only if
 * leaving_type_undecided. The caller adds what depends on it.
 */
void leaving_error_undecided(pass_opt_t* opt, errorframe_t* frame, ast_t* pos,
  const leaving_fault_t* fault);

// A copy of `type`, a type from inside the then branch of the iftype `owner`,
// written in types that hold outside it. At the top level of the type (the
// type itself, a union or intersection member, a tuple element, or an arrow's
// right side), one of the iftype's narrowings becomes its condition's
// supertype: an iftype on `A <: Bar` gives `Bar` for `A`. For a `B: A` it gives
// `Bar` too: a type parameter whose constraint is a narrowed one, or has one as
// a member of a union or an intersection, also through an alias, becomes that
// constraint with the supertype in place of the narrowed one. With a `!` or a
// `^` on the left of the condition, a type parameter on the right is replaced
// by its constraint first. `B` stays if the condition then has no type that
// limits the value, or if the result is a `B` or a union with one. A nominal
// type in the supertype gets the least capability that covers each one that a
// value of that type can have in the branch, going by the condition and the
// constraints. If no type argument meets the condition, it gets the one that
// covers all of `A`. In a tuple, each element gets its own capability. A type
// parameter in it keeps its own start capability and gets the narrowing's
// recorded capability changes and `!` or `^`, as reification writes it. An
// iftype on `A^ <: B` limits an `A` that isn't consumed only to a `B!`, so `B`
// gets a `!` before those changes, except where a `val` views it. A type alias
// in that supertype is written as what it stands for. If that supertype breaks
// a constraint, can't have the capability that it needs, or doesn't limit the
// values, as in an iftype on `A <: #share` or `A <: (#share, U8)`, the
// narrowing becomes typeparam_parent of it. So does each narrowing in a union
// that would get a struct or a bare type in it. Inside a type argument, a
// narrowing becomes typeparam_parent of it, because the type argument is part
// of the runtime type. On the left of an arrow it does too, unless nothing can
// be read through that type outside the branch. Then an `Any` with the
// capability that the narrowing has in the branch takes its place. When the
// right side of an arrow becomes a union or an intersection, the arrow's
// viewpoint applies to each member. A type alias at the top level is written as
// what it stands for. A nominal type whose rewritten type arguments break its
// definition's constraints becomes what its class provides. For example, with
// `class Inc[X: (U8 | None)] is Show`, an `Inc[A]` becomes `Show`. An arrow
// that names one of the narrowings gets the ephemeral downgrade that holds in
// the branch (viewpoint_settle). It can still vary if its right end is a type
// parameter that isn't written as a supertype. If the result doesn't cover
// every value of the arrow, the arrow becomes `box->T` for the type T at its
// right end, or else its upper bound in the branch. If that isn't valid, or if
// there is no value because nothing meets the constraints, each narrowing in
// the arrow becomes typeparam_parent of it. NULL if that leaves nothing valid,
// or if a type inside a type argument breaks its constraint, because then no
// type outside the branch describes the value. NULL also if the type is over a
// limit, or if it depends on something that ponyc can't decide. If the result
// is NULL, `*fault` says why. `fault` can be NULL.
ast_t* typeparam_write_outside(ast_t* type, ast_t* owner,
  leaving_fault_t* fault, pass_opt_t* opt);

// What to do if ponyc doesn't know the type that a value has outside an iftype
// (leaving_type_unknown), and the value isn't the value of an iftype. A
// variable declared as a `T` in the branch doesn't help, because `T` is the
// narrowed type there.
#define UNKNOWN_TYPE_HELP \
  "assign the value to a variable that is declared outside the iftype, and " \
  "use that variable after the iftype. Or assign it to a variable whose " \
  "declared type names no type parameter that the iftype narrows"

// The innermost iftype whose then branch holds `ast`, inside the method that
// holds `ast` and below `stop`, or NULL. `stop` can be NULL.
ast_t* typeparam_then_iftype(ast_t* ast, ast_t* stop);

// A copy of `type` with each narrowing that the iftype `owner` makes replaced
// by typeparam_parent of it, everywhere. The result names no narrowing of
// `owner`, but a type argument in it can break a constraint.
ast_t* typeparam_write_parents(ast_t* type, ast_t* owner);

// The position in `typeparams` of the type parameter whose root is `root`, or
// -1 if there is none.
int typeparam_root_index(ast_t* typeparams, ast_t* root);

// The type parameter in the source that `def` is a copy of, or narrows.
ast_t* typeparam_source(ast_t* def);

// The method whose list of type parameters has `def`, or NULL if there is none.
// The method can be a copy that isn't part of the program.
ast_t* typeparam_method(ast_t* def);

// Where a type parameter is declared. Each specialization of a method declares
// the method's type parameters again. The ones at the same position of two
// specializations have the same place.
typedef struct typeparam_place_t
{
  // The members of the type that has the method. For a type parameter that no
  // method declares, the type parameter itself.
  ast_t* owner;

  // The name of the method, or NULL.
  const char* method;
  size_t index;
} typeparam_place_t;

// The place of typeparam_source of `def`.
typeparam_place_t typeparam_place(ast_t* def);

bool typeparam_same_place(ast_t* a, ast_t* b);

// Whether the program declares the type parameters `a` and `b` alike: they are
// the same one, or they are type parameters of one method, or of two
// specializations of it, that have the same written constraint, and both or
// neither of them need a concrete type argument.
bool typeparam_declared_alike(ast_t* a, ast_t* b);

// A new reference to the type parameter `def`, with the capability that
// typeparam_set_cap gives it for the constraints as they are now. That can be
// one that the constraint of `def` doesn't allow. Use typeparam_constraint_cap
// to find out whether the constraint allows one.
ast_t* typeparam_plain_ref(ast_t* def, pass_opt_t* opt);

// Whether `def` is a copy that a comparison made for itself and frees at its
// end. The program keeps the copies that reify.c makes.
bool typeparam_is_temporary(ast_t* def);

// Whether a type is a reference to a type parameter with no `^` or `!` and no
// recorded capability change. Only then does it have the constraint of the
// type parameter.
bool is_plain_typeparamref(ast_t* type);

typedef enum
{
  // Neither reference is to a method's own type parameter.
  TYPEPARAM_MATCH_NEITHER_METHOD,
  // Both are to a method's own type parameter, in the same position.
  TYPEPARAM_MATCH_SAME,
  // Both are to a method's own type parameter, in different positions, or
  // only one of them is to a method's own type parameter.
  TYPEPARAM_MATCH_DIFFERENT
} typeparam_match_t;

// Compares two type parameter references, each in one of two methods being
// compared. The methods' own type parameters correspond by position, whatever
// they are named. typeparam_method_index in typeparam.c says which references
// count as a method's own.
typeparam_match_t typeparam_method_refs_compare(ast_t* a, ast_t* b);

// The scope key for an inherited receiver narrowing whose name is already
// bound to a different declaration.
const char* typeparam_receiver_key(strtable_t* strtab, const char* name);

// Find the nearest binding of the reference's declaration, falling back to its
// stored definition. Resolve unbound references by name.
ast_t* typeparam_resolve(ast_t* ref, ast_t* scope, strtable_t* strtab);

/**
 * Whether `type` refers to a type parameter anywhere in it.
 */
bool type_has_typeparamref(ast_t* type);

/**
 * Whether `type` could have a tuple in it, outside of the type arguments of
 * classes, also through aliases and the constraints of type parameters. This
 * looks at each definition only once, whatever the type arguments are. So it
 * takes little time for aliases whose type arguments grow.
 */
bool type_may_have_tuple(ast_t* type);

/**
 * Whether the constraint of `typeparamref` has a tuple in it, outside of type
 * arguments, from a condition or a type argument. In an `&`, the tuple can be
 * in the constraint of another type parameter.
 */
bool typeparam_names_tuple(ast_t* typeparamref);

/**
 * If the upper bounds of a typeparamref is a subtype of a type T, then every
 * possible binding of the typeparamref is a subtype of T.
 */
ast_t* typeparam_upper(ast_t* typeparamref, pass_opt_t* opt);

typedef enum
{
  // No member was limited. The members can still have fewer capabilities
  // together than one of them has alone.
  COMBINE_CAPS_SAME,

  // At least one member was limited or taken out.
  COMBINE_CAPS_CHANGED,

  // The members have no capability in common, so no type argument fits.
  COMBINE_CAPS_IMPOSSIBLE,

  // The constraint is too large to tell.
  COMBINE_CAPS_TOO_LARGE
} combine_caps_t;

/**
 * Combine the capabilities of the members of the intersection `constraint`.
 * With COMBINE_CAPS_CHANGED, `combined` is the constraint with each member
 * limited to the capabilities that all of them allow, and the caller frees it.
 * For `(T #any & Any #share)`, it is `(T #share & Any #share)`. A member can
 * keep more than that, but the result allows the same type arguments, and is a
 * subtype of each constraint that `constraint` is a subtype of. Otherwise,
 * `combined` is NULL.
 */
combine_caps_t typeparam_combine_constraint_caps(ast_t* constraint,
  ast_t** combined);

/**
 * Like typeparam_combine_constraint_caps, and reports when narrowing could not
 * represent the exact capability set of a member: `*imprecise_tp_cap` when a
 * type parameter outside a tuple with recorded changes or ephemerality could
 * not be narrowed in place, and `*imprecise_other` for any other
 * unrepresentable narrowing (including type parameters inside a tuple). Either
 * out-parameter may be NULL.
 */
combine_caps_t typeparam_combine_constraint_caps_ex(ast_t* constraint,
  ast_t** combined, bool* imprecise_other, bool* imprecise_tp_cap);

/**
 * Like typeparam_upper, but a union, intersection or tuple can keep the type
 * aliases that are in the constraint. The bound itself is never an alias. For a
 * large alias (over the narrowing size limit), the bound can allow capabilities
 * that the one from typeparam_upper doesn't.
 *
 * Use this for a walk that records its answer for each alias. The aliases stand
 * for a type that can be exponentially larger than they are, and
 * typeparam_upper writes that type out.
 */
ast_t* typeparam_upper_nested(ast_t* typeparamref, pass_opt_t* opt);

/**
 * Like typeparam_upper_nested, and sets `*imprecise` (if non-NULL) when the
 * returned bound may be wider than the constraint's exact upper bound or could
 * not be computed.
 */
ast_t* typeparam_upper_nested_ex(ast_t* typeparamref, bool* imprecise,
  pass_opt_t* opt);

/**
 * Return a copy of `type` with the recorded capability changes of `from`
 * appended to each of its nominal types and type parameter references. Type
 * aliases are unfolded, except one that can't be opened yet
 * (viewpoint_waits_for_aliases), and a recursive one that can have a capability
 * (typealias_keeps_cap). If `from` ends in a written capability, that reference
 * gets it. If not, a recursive alias is unfolded too. An arrow gives its right
 * side when `from` has a conversion, and otherwise stays an arrow whose right
 * side gets the changes.
 */
ast_t* typeparam_apply_series(ast_t* type, ast_t* from, pass_opt_t* opt);

/**
 * Like typeparam_apply_series, and increments `*steps` per recursive step when
 * `steps != NULL`, returning NULL if `*steps` exceeds `limit`.
 */
ast_t* typeparam_apply_series_bounded(ast_t* type, ast_t* from, pass_opt_t* opt,
  size_t* steps, size_t limit);

/**
 * The capabilities that a type argument for `typeparam`, a TK_TYPEPARAM, can
 * have. For a narrowing, these include each one for which its condition holds.
 * If there are none, this is the set that typeparam_set_cap gives.
 */
capset_t typeparam_capset(ast_t* typeparam);

/**
 * Returns the capabilities that a type argument for `typeparam` (a
 * TK_TYPEPARAM) can have from its declared constraints, ignoring `iftype` and
 * guard narrowings. Callers that also account for `iso!` on `tag` and `trn!`
 * on `box` expand the result with `capset_permitted_members`. Returns
 * CAPSET_NONE for an unsatisfiable intersection constraint.
 */
capset_t typeparam_permitted_capset(ast_t* typeparam);

/**
 * Unwrap an `iftype` or guard narrowing (including a narrowed alpha-copy) back
 * to its declared or reified TK_TYPEPARAM.
 */
ast_t* unwrap_narrowed_typeparam(ast_t* def);

/**
 * Return the declared constraint of `def`, unwrapping narrowings and recovering
 * the original written constraint (or NULL if unconstrained) when a
 * synthesized constraint is present.
 */
ast_t* typeparam_declared_constraint(ast_t* def);

/**
 * Whether `def` is a type parameter of an alias, or the copy of one in the
 * interface of a lambda type in the alias (AST_FLAG_ALIAS_TYPEPARAM). `def` can
 * be NULL.
 */
bool is_alias_typeparam(ast_t* def);

/**
 * Whether `type` names a type parameter for which is_alias_typeparam is true.
 * It only stands for a type when the alias has its type arguments.
 */
bool type_names_alias_typeparam(ast_t* type);

/**
 * Return true if `def` has AST_FLAG_ALIAS_TYPEPARAM set, or if `def` is a type
 * parameter of a TK_TYPE alias whose body (outside its TK_TYPEPARAMS) encloses
 * `ast`.
 */
bool is_alias_body_typeparam(ast_t* ast, ast_t* def);

/**
 * Compute and cache the satisfiable capset_t for declared or alpha-copied `tp`
 * in its enclosing program.
 */
void typeparam_cache_canon(ast_t* tp, pass_opt_t* opt);

/**
 * The type parameters that a check has found so far, and for each one, whether
 * its type argument can have a bare type in it.
 */
typedef struct bare_search_t bare_search_t;

/**
 * Whether `type` can have a bare type in it, with the results so far in
 * `search`. Adds the type parameters in `type` that `search` doesn't have yet. A
 * type argument inside a named type doesn't count.
 */
bool type_allows_bare_leaves(ast_t* type, bare_search_t* search);

/**
 * Look up `def`'s capset_t from its program's canonicalization cache, falling
 * back to `typeparam_permitted_capset`. When `declared_only` is true, unwrap
 * any `iftype` narrowing to the declared root; otherwise intersect with the
 * narrowed active permitted capset.
 */
capset_t typeparam_canon_or_permitted_capset(ast_t* def, bool declared_only);

/**
 * Canonicalize an explicit capability on `typeparamref` against its declared
 * capset. Does nothing when canonicalization is suppressed (via
 * `program_is_cap_canon_suppressed`) or before the capset is cached. Return
 * true if `typeparamref` was rewritten.
 */
bool typeparam_canonicalize_explicit_cap(ast_t* typeparamref, ast_t* pos);

/**
 * Whether `typeparamref` would be rewritten by
 * `typeparam_canonicalize_explicit_cap`, without mutating it.
 */
bool typeparam_can_canonicalize_explicit_cap(ast_t* typeparamref);

/**
 * Compute how an explicit capability on `typeparamref` canonicalizes under a
 * single-capability declared capset `cs`, without mutating `typeparamref`.
 * Returns true if canonicalization applies, writing the alias count, whether
 * `^` applies, and whether `cs` is ephemeral to any non-NULL out-parameters.
 */
bool typeparam_explicit_cap_canon_plan(ast_t* typeparamref, capset_t cs,
  int* out_aliases, bool* out_eph, bool* out_base_eph);

/**
 * Return the declared root TK_TYPEPARAM eligible for explicit-capability
 * canonicalization on `typeparamref`, or NULL if `typeparamref` is not a
 * TK_TYPEPARAMREF or is narrowed by an `iftype` expression. Does not check
 * cap-series shape or `program_is_cap_canon_suppressed`.
 */
ast_t* typeparam_explicit_cap_canon_root(ast_t* typeparamref);

/**
 * Canonicalize explicit capabilities on every TK_TYPEPARAMREF leaf of `type`,
 * walking unions, intersections, tuples, and arrow right-hand sides.
 */
void typeparam_canonicalize_leaves(ast_t* type, ast_t* pos);

/**
 * Return true if `type` contains a TK_TYPEPARAMREF (directly, through a type
 * alias, or inside a lambda type that has type parameters) for which
 * typeparam_cap_refused is true, and report that at `pos` when `opt != NULL`
 * and `pos != NULL`. Fails closed (returns true without reporting an error) if
 * alias expansion exceeds the walk work limit.
 */
bool type_report_refused_cap(pass_opt_t* opt, ast_t* pos,
  ast_t* type);

/**
 * Like type_report_refused_cap, but only for REFUSED_UNDECIDED_CAPS. `type` can
 * also be the TK_FUNTYPE of a method, for its parameters and its result.
 */
bool type_report_undecided_cap(pass_opt_t* opt, ast_t* pos, ast_t* type);

/**
 * Check the concrete capability that the last conversion of the TK_TYPEPARAMREF
 * `ref` gives. Returns true and fills in `refused` if the type parameter can't
 * take it, or if the compiler can't decide that. Otherwise `refused->name` is
 * NULL. The check uses the iftypes, the guard and the type parameters around
 * `pos`. `ref` can be `pos`, or in an unattached copy of a type that is at
 * `pos`.
 */
bool typeparam_cap_refused(ast_t* ref, ast_t* pos, refused_cap_t* refused,
  pass_opt_t* opt);

/**
 * Add to `frame` what the user can do about a type parameter that can be a bare
 * type, or for which the compiler can't decide that, and the constraint that it
 * can't decide about. `refused` comes from typeparam_cap_refused.
 */
void typeparam_explain_refused_bare(errorframe_t* frame, ast_t* pos,
  const refused_cap_t* refused);

/**
 * Records that the signatures of the methods `sub` and `super` match, and
 * returns whether that counts as undecided. Call this for every two methods
 * that match.
 *
 * To find out if a type parameter A can be a bare type, the compiler can have
 * to compare methods. If one of them has a type such as `A box` in its
 * signature, that type is only valid if A can't be a bare type. So the match
 * depends on the result of the check that it's for. That check can only find
 * out if this records each such match.
 *
 * `sub` has to be the method before the type parameters of `super` replace its
 * own. If this returns true, the caller has no answer for the two methods. It
 * must not keep that for later checks, where the same two can have an answer
 * (see subtype_note_context_stop).
 */
bool typeparam_note_method_match(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * Report a capability that a type parameter can't take, or that the compiler
 * can't decide about. `op` names the
 * operation (for example, `"apply capability"`, `"consume to capability"`,
 * `"recover to capability"`), and `prep` is `"to"` or `"on"`. When
 * `expr_type != NULL`, the continuation includes
 * `"expression type is <expr_type>"`. Reports into `frame` when non-NULL, or
 * directly to `opt->check.errors` otherwise.
 */
void typeparam_error_refused_cap(pass_opt_t* opt, errorframe_t* frame,
  ast_t* pos, ast_t* note_pos, const char* op, const char* prep,
  const refused_cap_t* refused, ast_t* expr_type);

/**
 * Keep only the capabilities in `caps` that a type argument for this
 * typeparamref can have, going by the types its constraint is made of. Keeps
 * one when that isn't certain. When `match_eph` is true, match both capability
 * and ephemerality; otherwise a non-ephemeral entry in `caps` also matches an
 * ephemeral `iso^` or `trn^` in the constraint. Returns the new count.
 */
int typeparam_keep_permitted_caps(ast_t* typeparamref, cap_member_t* caps,
  int count, bool match_eph);

/**
 * Write each capability that a value of type `typeparamref` can have, with its
 * ephemerality, into `caps` and `ephs`, which have room for CAP_SPLIT_MAX, and
 * their number into `count`, which must be 0. Leaves out the ones that no type
 * argument gives, going by the constraint and by each enclosing iftype. Returns
 * false if the capabilities can't be listed or if there are none.
 */
bool typeparamref_possible_caps(ast_t* typeparamref, token_id* caps,
  token_id* ephs, int* count);

/**
 * For a type parameter that a condition or a type argument makes a tuple with
 * `count` elements: a TK_UNIONTYPE that has a TK_TUPLETYPE for each such tuple
 * that the type argument can be. A tuple fits each type argument if it fits
 * each of these.
 *
 * Each element is a reference to a temporary type parameter that has the
 * element of the condition as its constraint. The reference also has the
 * recorded capability changes and the `!` or `^` of `typeparamref`.
 *
 * NULL if the type argument can be something else, or if this can't be worked
 * out. Sets `*imprecise` to true if it can't be worked out, or if a tuple that
 * doesn't fit the result can still fit each type argument. Otherwise, sets it
 * to false.
 *
 * Call this between subtype_temp_typeparam_enter and
 * subtype_temp_typeparam_leave. Free the result with typeparam_elements_free
 * after that.
 */
ast_t* typeparam_elements(ast_t* typeparamref, size_t count, bool* imprecise,
  pass_opt_t* opt);

/**
 * Frees the result of typeparam_elements, which can be NULL.
 */
void typeparam_elements_free(ast_t* elements);

/**
 * If a type T is a subtype of the lower bounds of a typeparamref, it is a
 * subtype of the typeparamref, except in these two cases:
 *
 * - The lower bounds contain a union. The type argument can be any one of its
 *   elements, so T has to be a subtype of each of them, where a subtype of a
 *   union needs only one.
 * - In a constraint check, the type parameter's capability is a set and its
 *   recorded changes have no conversion. The lower bounds keep the set, and a
 *   constraint check counts a set as met by any one of its members, so a caller
 *   has to compare T with the lower bounds for each capability in the set. The
 *   same is true of each type parameter inside the lower bounds, such as W! in
 *   (Any tag & W!).
 *
 * Returns null if there are no lower bounds. A type parameter that stands for a
 * tuple has none. See typeparam_elements for that.
 */
ast_t* typeparam_lower(ast_t* typeparamref, pass_opt_t* opt);

/**
 * Like typeparam_lower, but it can keep type aliases, as typeparam_upper_nested
 * does.
 */
ast_t* typeparam_lower_nested(ast_t* typeparamref, pass_opt_t* opt);

/**
 * Like typeparam_lower_nested, and sets `*imprecise` (if non-NULL) when the
 * constraint contains a construct whose exact lower bound could not be
 * determined.
 */
ast_t* typeparam_lower_nested_ex(ast_t* typeparamref, bool* imprecise,
  pass_opt_t* opt);

/**
 * Like typeparam_lower_nested, for a type parameter inside a union in the lower
 * bounds of another one. `memo` starts as null and keeps which type parameters
 * have lower bounds, so that a check that follows a chain of them looks at each
 * only once. The caller frees it with alias_memo_free. If `imprecise` is not
 * NULL, sets `*imprecise` when lower-bound presence or narrowing could not be
 * determined exactly.
 */
ast_t* typeparam_lower_inside(ast_t* typeparamref, alias_memo_t** memo,
  bool* imprecise, pass_opt_t* opt);

/**
 * The set of all refcaps that the constraint of a typeparamref allows, or
 * TK_NONE if it allows none. An intersection allows the refcaps that all of its
 * members allow: `C #send & T #read` gives val, and `C trn & T box` gives
 * TK_NONE.
 *
 * A type parameter that the constraint names counts with the refcaps that
 * typeparam_set_cap gives it.
 */
token_id typeparam_constraint_cap(ast_t* typeparamref);

/**
 * What typeparam_constraint_cap gives using only declared constraints for
 * `typeparamref` and any type parameter its constraint references, outside any
 * `iftype` or guard narrowing, synthesized constraint, or unmet-constraint
 * fallback.
 */
token_id typeparam_declared_cap(ast_t* typeparamref);

/**
 * Whether the declared constraint of `def` (a TK_TYPEPARAM), outside any
 * `iftype` or guard narrowing or synthesized constraint, allows an `iso^` or
 * `trn^` type argument.
 */
bool typeparam_declared_can_be_ephemeral(ast_t* def);

/**
 * The capability of a typeparamref that was changed to one that its constraint
 * doesn't give, such as val for `A val` with `A: Any #any`. TK_NONE if the
 * reference is the same type as an `A` with or without modifiers. That's so for
 * an `A val` with `A: Any val`, and for an `A tag` with `A: Any iso`, which is
 * an `A!`.
 */
token_id typeparam_explicit_cap(ast_t* typeparamref);

/**
 * Keep the refcaps that references to type aliases without type arguments, such
 * as Number or Number val, allow as a constraint. This saves expanding an alias
 * again for each constraint that names it.
 *
 * An answer depends on the definition of the alias. So the definitions have to
 * be complete, and stay in place and as they are, until typeparam_kept_stop.
 *
 * There is one set of answers for each thread. typeparam_kept_start does
 * nothing if it's already started, and typeparam_kept_stop does nothing if it
 * isn't.
 */
void typeparam_kept_start();

void typeparam_kept_stop();

/**
 * Set the refcap of a typeparamref to be the set of all refcaps that could
 * be bound. If the constraint of a narrowing or of a copy of one allows none,
 * no type argument takes the branch, but it still has to compile. The set is
 * then the first of these that isn't empty:
 *
 * - what the constraint gives if a capability in it also fits each one that it
 *   is a subcap of, such as an iso that fits a tag
 * - the set for the type parameter that the narrowing narrows
 * - the set for the constraint that the type parameter was declared with
 *
 * When a fallback from the last two items applies to an unmet constraint whose
 * members forbid ephemerality, `iso^` and `trn^` in the fallback set become
 * `iso` and `trn`.
 *
 * If the constraint of a type parameter is itself one of those type parameters,
 * the set comes from there. If the constraint only contains one, such as
 * `(A & T box)`, the set is the first in the list that isn't empty, or else
 * TK_CAP_ANY. In any other case where the constraint allows none, the refcap is
 * TK_NONE.
 */
void typeparam_set_cap(ast_t* typeparamref);

/**
 * Substitute TK_TYPEPARAMREF nodes in a type AST with references to narrowed
 * type parameters from an iftype's typeparam_store. Modifies `type` in place.
 * Returns true when at least one substitution was made.
 */
bool typeparam_narrow(ast_t* type, ast_t* typeparam_store);

/**
 * Returns a new copy of `type` in which each type parameter has the constraint
 * that holds at `scope`. In an iftype, that can differ from the declared
 * constraint. The caller must free the copy with ast_free_unattached.
 */
ast_t* typeparam_at(ast_t* type, ast_t* scope, strtable_t* strtab);

/**
 * Returns what typeparam_at returns if the current pass is in the body of an
 * iftype. Otherwise returns `typeparamref` itself, so only free the result if
 * it isn't `typeparamref`.
 */
ast_t* typeparam_current(pass_opt_t* opt, ast_t* typeparamref, ast_t* scope);

// A copy of `type`, the type of a value that the literal at `scope`
// captures, written for the literal's class, which is defined outside every
// iftype. Each type parameter is first taken as the narrowing of it in scope
// at `scope`. Then the narrowings that the iftypes enclosing `scope` in its
// method make are written as typeparam_write_outside writes them, innermost
// first. A method guard's narrowings stay, because the guard holds for the
// whole method. NULL if a narrowing can't be written that way, with
// `*fault` as for typeparam_write_outside.
ast_t* typeparam_write_for_literal(pass_opt_t* opt, ast_t* type,
  ast_t* scope, leaving_fault_t* fault);

// Whether `type` names a narrowing that an iftype makes whose then branch
// holds `at`, inside the method that holds `at`.
bool typeparam_names_enclosing_narrowing(ast_t* type, ast_t* at);

// A copy of `type` with each narrowing that an iftype makes whose then branch
// holds `at` replaced by typeparam_parent of it, innermost iftype first.
ast_t* typeparam_write_parents_leaving(ast_t* type, ast_t* at);

// A copy of `type`, the type of the receiver of the partial application at
// `scope`, as typeparam_write_for_literal writes it, except that a nominal type
// that breaks its constraint is never replaced by what it provides. Each
// reference in `type` must already name the narrowing it means. NULL if the
// written type isn't valid or isn't known, with `*fault` as for
// typeparam_write_outside.
ast_t* typeparam_write_receiver(pass_opt_t* opt, ast_t* type, ast_t* scope,
  leaving_fault_t* fault);

/**
 * Whether a type refers to a type parameter anywhere in it. NULL refers to
 * none.
 */
bool type_mentions_typeparam(ast_t* type);

/**
 * Whether a type refers to one type parameter, or to a narrowing of it,
 * anywhere in it. NULL refers to none.
 */
bool type_mentions_one_typeparam(ast_t* type, ast_t* typeparam);

#ifndef PONY_NDEBUG
// Asserts that the type of `ast` names a narrowing only where it holds: an
// iftype's narrowing in the iftype's then branch, and a method guard's
// narrowing in the guarded method.
void typeparam_check_narrowings_in_scope(ast_t* ast, pass_opt_t* opt);
#endif

PONY_EXTERN_C_END

#endif
