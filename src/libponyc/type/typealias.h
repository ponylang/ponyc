#ifndef TYPE_TYPEALIAS_H
#define TYPE_TYPEALIAS_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Where a type parameter of a type alias occurs in the alias's body, with
 * every alias in the body expanded. A path from the body to an occurrence
 * crosses some set of these constructors. Unions and intersections cross none.
 */
enum
{
  // a type argument of a class, actor, primitive, struct, trait or interface
  ALIAS_PATH_NOMINAL = 1 << 0,
  // an element of a tuple
  ALIAS_PATH_TUPLE = 1 << 1,
  // the left side of `->`
  ALIAS_PATH_ARROW_LEFT = 1 << 2,
  // a capability, ephemerality modifier, or the right side of `->`
  ALIAS_PATH_MODIFIED = 1 << 3
};

// The number of sets of those constructors.
#define ALIAS_PATH_KINDS (1 << 4)

/**
 * The sets of constructors on the paths to a type parameter's occurrences:
 * bit `1 << k` is set when some occurrence's path crosses exactly the
 * constructors in `k`. 0 means the type parameter doesn't occur, so the
 * expanded body doesn't contain its argument.
 */
typedef uint16_t alias_paths_t;

/**
 * The paths of `def`'s type parameter at `index`. `def` is a TK_TYPE. May only
 * be called after name resolution.
 */
alias_paths_t typealias_param_paths(ast_t* def, size_t index);

/**
 * The paths through which an occurrence inside a type argument is reached:
 * each path in `outer` followed by each path in `inner`.
 */
alias_paths_t alias_paths_compose(alias_paths_t outer, alias_paths_t inner);

/**
 * `paths` with `constructor` crossed after each of them.
 */
alias_paths_t alias_paths_cross(alias_paths_t paths, int constructor);

/**
 * The paths in `paths` that cross none of the constructors in `avoid`.
 */
alias_paths_t alias_paths_without(alias_paths_t paths, int avoid);

/**
 * The paths in `paths` that cross all of the constructors in `need`.
 */
alias_paths_t alias_paths_with(alias_paths_t paths, int need);

/**
 * Whether any path in `paths` enters a value-type position (crosses a nominal
 * type argument or an arrow left-hand side).
 */
bool alias_paths_enter_type(alias_paths_t paths);

/**
 * Whether `ast` is a type expression node.
 */
bool typealias_is_type_node(ast_t* ast);

/**
 * Whether `node` lies inside an AST_FLAG_SYNTHESIZED type expression.
 */
bool typealias_in_synthesized_type(ast_t* node);

/**
 * Returns the nearest enclosing entity definition (actor, class, struct,
 * primitive, trait, or interface) for `node`, or NULL if none.
 */
ast_t* typealias_enclosing_entity(ast_t* node);

/**
 * Whether `type` is inside the constraint of a type alias's type parameter.
 */
bool typealias_in_alias_constraint(ast_t* type);

/**
 * Checks whether `arg` in `typeargs` belongs to a parameterized type alias
 * within its type parameter count. When true, writes that parameter's paths to
 * `*paths_out` and, if `ref_modified` is non-NULL, sets `*ref_modified` to
 * whether the parent TK_TYPEALIASREF has a capability or `^`/`!` modifier
 * (false for TK_TYPEREF and TK_QUALIFY). Otherwise sets `*ref_modified` (if
 * non-NULL) to false and returns false.
 */
bool typealias_typearg_paths(ast_t* typeargs, ast_t* arg,
  alias_paths_t* paths_out, bool* ref_modified);

/**
 * How a type alias's type argument affects arrow deferral for arrows inside it:
 * - TYPEALIAS_ARROW_PASS_THROUGH: keep any enclosing deferral state unchanged.
 * - TYPEALIAS_ARROW_DEFER: defer arrows until the alias modifies this argument.
 * - TYPEALIAS_ARROW_RESET: no path is modified in the alias body and all
 *   non-left paths enter nominal types (or none exist), blocking outer alias
 *   modification.
 */
typedef enum
{
  TYPEALIAS_ARROW_PASS_THROUGH,
  TYPEALIAS_ARROW_DEFER,
  TYPEALIAS_ARROW_RESET
} typealias_arrow_defer_t;

/**
 * Classifies how an alias type argument with `paths` and `ref_modified` affects
 * arrow deferral for arrows inside that argument.
 */
typealias_arrow_defer_t typealias_typearg_arrow_defer(alias_paths_t paths,
  bool ref_modified);

/**
 * Whether `ast` or any descendant is a TK_ERRORTYPE node.
 */
bool type_has_errortype(ast_t* ast);

/**
 * Unfold a TK_TYPEALIASREF until its head is no longer an alias.
 * Applies a capability, and a `^` or `!` written with it, to the alias
 * definition, reifies it with the stored type arguments, applies a `^` or `!`
 * written without a capability to the result as alias() or consume_type() does,
 * and follows chained aliases (e.g., `type A is B; type B is (U64, U64)`) so
 * the returned head is always
 * a concrete type node (TK_NOMINAL, TK_UNIONTYPE, TK_TUPLETYPE, etc.)
 * — never another TK_TYPEALIASREF.
 *
 * A type argument that no alias uses, and that would get larger with each
 * unfold, is replaced by another type.
 *
 * A union or intersection keeps the aliases in it, unless a walk through them
 * comes to the same references again very often (MAX_VISITS_EACH and
 * MAX_REPEATS in typealias.c), and there are at most MAX_REFERENCES different
 * ones. Then it is flat: each alias to the same kind of type is replaced by
 * the members of that type, and one that repeats adds nothing. add_member_copy
 * (alias.h) limits how often a member that comes from such an alias repeats.
 * With `type A0 is (T1 | T2)`, `type A1 is (A0 | A0)` and so on, this gives
 * `(A1 | A1)` for `A2` and `(T1 | T2)` for `A20`. In a flat type, an alias to
 * anything else stays a member as it is, and so does an alias that can't be
 * unfolded, or that is recursive or stands for a recursive alias.
 *
 * Termination: PASS_TYPEALIAS_RECURSION rejects bare alias-only cycles,
 * and constructive recursion threads through a TK_NOMINAL typearg
 * position whose head isn't an alias, so the loop reaches a non-alias
 * head in finite steps for any input that passed legality. As a
 * defense against a legality-pass bug that lets an alias-only cycle
 * through, the implementation tracks the alias references it has reached
 * (definition and type arguments) and aborts
 * with a source-positioned compiler-internal-error if a cycle is
 * detected. This can also be called before PASS_TYPEALIAS_RECURSION has
 * accepted the aliases of the program. Until then, typealias_unfold returns
 * NULL on an alias-only cycle instead of causing that internal error, and the
 * result is never flat, because two members with the same name can still be
 * different types.
 *
 * Returns a newly allocated AST node, or NULL if reification fails, if
 * unfolding hits an alias with AST_FLAG_DEFAULT_DEFERRED, or if an alias-only
 * cycle is observed before PASS_TYPEALIAS_RECURSION completes.
 * Caller must free a non-NULL result with ast_free_unattached.
 */
ast_t* typealias_unfold(ast_t* typealiasref);

/**
 * `typealiasref`, a reference to a recursive alias, with `modifier`, TK_ALIASED
 * or TK_EPHEMERAL, without opening the alias. The result can be `typealiasref`
 * itself, if the modifier makes no difference. If it's another node, the caller
 * frees it. NULL if no reference stands for the result, such as for `!!` if the
 * alias has an `iso^`, or if that can't be decided.
 */
ast_t* typealias_modified(ast_t* typealiasref, token_id modifier,
  pass_opt_t* opt);

/**
 * Whether `a` and `b`, two references to the same alias with the same type
 * arguments, are the same type with the capability and the `!` or `^` that each
 * one has. `Tree iso!` is `Tree tag`. With `type Tree is (None | Array[Tree])`,
 * `Tree!` is `Tree`, because nothing in it can be an `iso` or a `trn`. False if
 * that can't be decided.
 */
bool typealias_caps_agree(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Whether `typealiasref` is a reference to a recursive alias that can have a
 * capability without being opened. A tuple has no capability of its own, and
 * neither does a union of tuples that become one. An intersection has to be
 * normalized before its members get one, and a bare type always gets a `val`.
 */
bool typealias_keeps_cap(ast_t* typealiasref, pass_opt_t* opt);

/**
 * Whether `typealiasref`, a reference to a recursive alias, has a capability
 * that it can't have without being opened. This is the opposite of
 * typealias_keeps_cap, except for an alias that is only tuples in a union.
 * Those can become one tuple or not, so that alias counts for neither.
 */
bool typealias_needs_open(ast_t* typealiasref, pass_opt_t* opt);

/**
 * Returns a new reference that is `typealiasref` with `modifier`, TK_ALIASED or
 * TK_EPHEMERAL, written after it. A later pass can then unfold it.
 *
 * If the names in the aliases of the program are resolved, the reference can be
 * unfolded now, unless its own unfold is in progress. Returns NULL if it can be
 * unfolded now or can't be written with `modifier` because of the capability or
 * the modifier that it has.
 */
ast_t* typealias_defer_modifier(ast_t* typealiasref, token_id modifier);

/**
 * Like typealias_unfold, but a union or intersection keeps the aliases in it
 * however often they repeat.
 *
 * Use this for a walk that records its answer for each alias. It goes through
 * each alias once, and a flat type would give it the members of the aliases
 * below again at each level. Without that record, a walk can take time that is
 * exponential in the number of levels.
 */
ast_t* typealias_unfold_nested(ast_t* typealiasref);

/**
 * How many alias references this thread has unfolded, with those that an unfold
 * comes to while it makes a flat type. For tests that check that the work for a
 * program doesn't grow too fast.
 */
size_t typealias_unfold_count(void);

/**
 * Whether typealias_unfold gives a flat type if `typealiasref` stands for a
 * union or intersection.
 */
bool typealias_unfolds_flat(ast_t* typealiasref);

/**
 * A copy of the union or intersection `type`, made flat as typealias_unfold
 * does it, however few aliases repeat. Until PASS_TYPEALIAS_RECURSION has
 * accepted the aliases of the program, the aliases stay in the copy. NULL if no
 * member is an alias or the same kind of type as `type`, or if `type` isn't a
 * union or intersection. Caller must free a non-NULL result with
 * ast_free_unattached.
 */
ast_t* typealias_flatten(ast_t* type);

/**
 * Like typealias_unfold_nested, but an intersection whose members all become
 * the same type stays an intersection, with that type as its only member. With
 * `type Both[X, Y] is (X & Y)`, the other unfolds give `C` for `Both[C, C]`,
 * and this gives a TK_ISECTTYPE with the child `C`. For checking the
 * intersections that an alias's body has. May not be called during another
 * unfold.
 */
ast_t* typealias_unfold_keep_isects(ast_t* typealiasref);

/**
 * What an `&` means inside a recorded intersection precheck subtree.
 */
typedef enum
{
  // Inherit the enclosing intersection check's `&` meaning.
  TYPEALIAS_PRECHECK_INHERIT,
  // An `&` is an intersection type (e.g., inside a nominal or arrow left).
  TYPEALIAS_PRECHECK_TYPE,
  // An `&` combines constraints (e.g., a type parameter constraint).
  TYPEALIAS_PRECHECK_CONSTRAINT
} typealias_precheck_amp_t;

/**
 * Singly linked list node holding a subtree recorded before an unfold or
 * reification drops or reduces arrows or duplicate members.
 */
typedef struct typealias_precheck_t
{
  ast_t* type;
  ast_t* owned_temps;
  typealias_precheck_amp_t amp;
  bool only_in_nominal;
  struct typealias_precheck_t* next;
} typealias_precheck_t;

/**
 * Whether `typeparam` shares a constraint dependency with another type
 * parameter in its enclosing TK_TYPEPARAMS list.
 */
bool typealias_param_is_linked(ast_t* typeparam);

/**
 * Like typealias_unfold_keep_isects, but leaves TK_ARROW nodes unreduced so
 * callers can inspect them before and after viewing. Records a copy of each
 * affected subtree into `*prechecks_out` (or sets it to NULL if none) whenever
 * a capability override removes an arrow, a capability, modifier, or
 * recorded-step arrow forces reduction, or deduplication drops a member. Pop
 * entries with typealias_precheck_pop or free the list with
 * typealias_precheck_free. `prechecks_out` must be non-NULL. The caller frees
 * the result with ast_free_unattached. May not be called during an unfold.
 */
ast_t* typealias_unfold_keep_isects_defer_arrows(ast_t* typealiasref,
  typealias_precheck_t** prechecks_out);

/**
 * reify, for a type, a parameter list or a type parameter list in the interface
 * for a lambda type that an alias's body has. Keeps intersections and
 * AST_FLAG_ISECT_CHECKED stamps, and defers TK_ARROW reductions as
 * reify_defer_isect_arrows does, recording affected subtrees before reduction
 * or duplicate dropping into `*prechecks_out` (or NULL if none). Pop entries
 * with typealias_precheck_pop or free the list with typealias_precheck_free.
 * `prechecks_out` must be non-NULL. The caller frees the result with
 * ast_free_unattached. May not be called during an unfold.
 */
ast_t* typealias_reify_keep_isects(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs, pass_opt_t* opt, typealias_precheck_t** prechecks_out);

/**
 * viewpoint_reduce for `arrow`, outside a type argument. Keeps intersections as
 * typealias_unfold_keep_isects does. The caller frees the result. May not be
 * called during an unfold.
 */
ast_t* typealias_view_keep_isects(ast_t* arrow, pass_opt_t* opt);

/**
 * Like reify_reduce_all_arrows, while keeping single-member intersections as
 * typealias_unfold_keep_isects does. `in_typeargs` is whether `*astp` is, or
 * will be, inside a list of type arguments. May not be called during an unfold.
 */
void typealias_reduce_all_arrows_keep_isects(ast_t** astp, bool in_typeargs,
  pass_opt_t* opt);

/**
 * Whether one of the functions that keep intersections is running on this
 * thread.
 */
bool typealias_keeping_isects();

/**
 * Pushes a copy of `type` with `amp_kind` onto the precheck list `*prechecks`.
 * `prechecks` must be non-NULL.
 */
void typealias_record_isect_precheck(typealias_precheck_t** prechecks,
  ast_t* type, typealias_precheck_amp_t amp_kind);

/**
 * Pops the next recorded precheck subtree from `*prechecks`, writing its `&`
 * meaning to `*amp_out` (if non-NULL), its nominal-only flag to
 * `*only_in_nominal_out` (if non-NULL), and its owned temporary type parameters
 * to `*owned_temps_out` (if non-NULL; otherwise freed). Returns an unattached
 * AST node owned by the caller, or NULL when `*prechecks` is NULL.
 */
ast_t* typealias_precheck_pop(typealias_precheck_t** prechecks,
  typealias_precheck_amp_t* amp_out, bool* only_in_nominal_out,
  ast_t** owned_temps_out);

/**
 * Frees all remaining nodes and owned subtrees in `prechecks` (may be NULL).
 */
void typealias_precheck_free(typealias_precheck_t* prechecks);

/**
 * Whether `node` sits in a constraint `&` position (directly or through
 * TK_ISECTTYPE, TK_UNIONTYPE, TK_TUPLETYPE, or TK_ARROW under a TK_TYPEPARAM
 * constraint, a non-alias TK_PROVIDES, or a TK_IFTYPE / TK_IFTYPEGUARD
 * right-hand side).
 */
bool type_in_constraint_position(ast_t* node);

/**
 * Whether `ref`, a TK_TYPEALIASREF, expands to a body containing a value-type
 * TK_ISECTTYPE (directly, through nested aliases or their type arguments, or
 * inside an alias-owned lambda interface). Does not inspect `ref`'s own
 * type arguments.
 */
bool typealias_contains_isect(ast_t* ref);

/**
 * Like typealias_unfold, but leaves TK_ARROW nodes at the top level and
 * inside unions, tuples, intersections, alias type arguments, and arrow
 * right-hand sides unreduced (when no bare `!`/`^` modifier applies).
 * typealias_unfold evaluates those. A recursive alias that is the type argument
 * of an alias in a union or intersection can be unfolded too. With
 * `type Id[X] is X` and a recursive alias `Tree`, that happens for `Id[Tree]`.
 * May only be called after PASS_TYPEALIAS_RECURSION has run.
 * Returns a newly allocated AST node that the caller must free with
 * ast_free_unattached, or NULL if reification fails.
 */
ast_t* typealias_unfold_defer_arrows(ast_t* typealiasref);

/**
 * Whether a walk through the aliases in a type comes to the same references
 * very often. `visits` is how many references it comes to, and `count` is how
 * many of them are different. Each caller decides which references count. The
 * limit is MAX_VISITS_EACH for each different one, plus MAX_REPEATS
 * (typealias.c).
 */
bool alias_repeats_often(size_t visits, size_t count);

/**
 * Between unfold_scope_begin and unfold_scope_end, this thread keeps the result
 * of each unfold. If the same typealias_unfold function gets the same reference
 * again, it returns a copy of that result, unless alias_keeping_elements() has
 * a different value. A result for a reference that names a temporary type
 * parameter is only kept in a region between subtype_temp_typeparam_enter and
 * subtype_temp_typeparam_leave (subtype.h), until the region ends.
 *
 * Use a scope in code that builds a new type from the expansion of an alias.
 * Begin it before the unfold, and end it after going through the result.
 * Without a scope, each use of an alias with a `^` or `!` applies that modifier
 * to the expansion again. Scopes can nest. Definitions of type aliases must not
 * change while one is open.
 */
void unfold_scope_begin();
void unfold_scope_end();

/** How many scopes are open on this thread. */
size_t unfold_scope_count();

/**
 * The part of subtype_temp_typeparam_enter and subtype_temp_typeparam_leave
 * (subtype.h) for the results that a scope keeps. Call those instead.
 */
void unfold_temp_typeparam_enter();
void unfold_temp_typeparam_leave();

/**
 * Like typealias_unfold, but stops at a reference to a recursive alias. With
 * `type Tree is (None | Array[Tree])` and `type Doc is Tree`, this gives `Tree`
 * for `Doc`. `typealiasref` itself can't name a recursive alias. Returns NULL
 * if no reference stands for the recursive alias with each `^` and `!` that the
 * chain has for it (typealias_modified). If an alias applies a
 * capability, `^` or `!` to its type parameter, and the type argument is a
 * recursive alias, this unfolds the recursive alias too if no reference stands
 * for the result (typealias_keeps_cap, typealias_modified).
 */
ast_t* typealias_unfold_keep_recursive(ast_t* typealiasref);

/**
 * Sets whether the functions that unfold an alias use its body as the program
 * wrote it (program_alias_written_body), without equivalent tuples joined in
 * it. Returns what that was before, to restore it.
 */
bool typealias_use_written_bodies(bool use);

/**
 * Like typealias_unfold_keep_recursive, but keeps the aliases in a union or
 * intersection, as typealias_unfold_nested does.
 */
ast_t* typealias_unfold_nested_keep_recursive(ast_t* typealiasref);

/**
 * Whether a type alias definition's body refers to the alias again, directly or
 * through type arguments, other aliases or the signatures of lambda types. May
 * only be called after the names in the whole program are resolved.
 */
bool typealias_is_recursive(ast_t* def);

/**
 * Whether `type` has a reference to a recursive alias in it. This doesn't look
 * at what other aliases name. The restriction of typealias_is_recursive holds
 * here too.
 */
bool typealias_names_recursive(ast_t* type);

/**
 * Whether `def` is the interface that the sugar pass makes for a lambda type.
 */
bool is_lambda_type_def(ast_t* def);

/**
 * The definition of the class, struct or other nominal type that a type
 * stands for, after expanding type aliases. Returns NULL if the type, once
 * expanded, isn't a nominal type. May only be called after
 * PASS_TYPEALIAS_RECURSION has run.
 */
ast_t* typealias_nominal_def(ast_t* type);

/**
 * The body of a type alias definition: the type after `is`.
 */
ast_t* typealias_body(ast_t* def);

/**
 * Whether `type` names a type parameter of a TK_TYPE alias definition
 * (excluding parameters lifted onto an alias-owned lambda interface). That is
 * so only in the alias itself: where a program uses the alias, its type
 * arguments take the place of its type parameters.
 */
bool typealias_param_in(ast_t* type);

/**
 * Whether `type` contains a reference to an alias type parameter (either on a
 * TK_TYPE definition or lifted onto an alias-owned lambda interface with
 * AST_FLAG_ALIAS_TYPEPARAM).
 */
bool typealias_param_or_lifted_in(ast_t* type);

/**
 * The body of a type alias definition, or, while the body is a viewpoint, the
 * type on the right of its `->`.
 */
ast_t* typealias_body_under_viewpoint(ast_t* def);

/**
 * The position of the type parameter a TK_TYPEPARAMREF refers to among
 * `typeparams`, or SIZE_MAX if it refers to none of them.
 */
size_t typealias_typeparam_index(ast_t* typeparams, ast_t* typeparamref);

/**
 * Record whether a type alias definition is a renaming: an alias whose body,
 * once each unmodified reference to a renaming alias in it is replaced by the
 * type argument it renames, is one of its own type parameters written without
 * a capability or `^`/`!`. `type Id[X] is X`, `type Id1[X] is Id[X]` and
 * `type Id2[X] is Id[Id[X]]` are renamings; `type V[X] is X val` and
 * `type W[X] is Id[X] val` are not. A reference is unmodified when it has no
 * capability or `^`/`!`, which would change the type it stands for. A
 * renaming adds nothing to the type it renames.
 * May only be called after name resolution. PASS_TYPEALIAS_RECURSION records
 * every alias.
 */
void typealias_record_renames(ast_t* def);

/**
 * The position of the type parameter a recorded renaming alias renames, or
 * SIZE_MAX if `def` is not a renaming, isn't recorded, or has step prechecks.
 */
size_t typealias_renamed_param(ast_t* def);

/**
 * The position of the type argument an unmodified reference to a renaming
 * alias stands for, or SIZE_MAX if the alias isn't a recorded renaming, the
 * reference has a capability or `^`/`!`, or the renamed argument is still a
 * deferred default.
 */
size_t typealias_ref_renames(ast_t* typealiasref);

/**
 * `type` with each unmodified reference to a renaming alias at its head
 * replaced by the type argument it renames, recording aliases as needed: the
 * returned node is part of `type`. May only be called after name resolution.
 */
ast_t* typealias_follow_renamings(ast_t* type);

/**
 * A copy of the type argument an unmodified renaming reference stands for,
 * which the caller frees, or NULL for any other reference.
 */
ast_t* typealias_unrename(ast_t* typealiasref);

/**
 * Whether two types are the same tree: the same tokens, names, definitions,
 * recorded capabilities and ephemeral flag on each arrow, and every child,
 * including a nominal type's package name and the extra children that mark a
 * private nominal type in an alias. AST_FLAG_NOT_CONSTRUCTABLE,
 * AST_FLAG_WRITTEN_AS_UNION (on type nodes), AST_FLAG_DEFAULT_TYPEARG (on
 * TK_TYPEALIASREF type arguments), and AST_FLAG_ENCLOSING_THIS have to be on
 * the same types (the first three distinguish lambda types; the last
 * distinguishes enclosing from own `this`). Unlike type_written_same, an ephemeral val, box or tag differs from
 * the plain one. Where the trees are in the program doesn't matter, except for
 * names that the names pass hasn't resolved yet: those are the same only in
 * the same file.
 */
bool type_same_tree(ast_t* a, ast_t* b);

/**
 * Whether two references to types are written in different files and the names
 * pass hasn't resolved them yet. Each file has its own `use` commands, so the
 * same name can mean another type in another file.
 */
bool type_unresolved_apart(ast_t* a, ast_t* b);

/**
 * Returns a hash of a type. Two types for which type_same_tree returns true
 * have the same hash.
 */
size_t type_tree_hash(ast_t* ast);

/**
 * A different rule for type parameter references in type_same_tree_hooked
 * and type_tree_hash_hooked. Each function returns false to keep the default
 * rule, which compares or hashes the definition and then the children.
 * Otherwise it sets *result for the whole reference, children included.
 * `same` gets the reference from type_same_tree_hooked's first tree as `a`
 * and the one from its second tree as `b`, so it can treat the two trees
 * differently. Two references for which `same` gives true must get the same
 * hash.
 */
typedef struct type_tree_hook_t
{
  bool (*same)(ast_t* a, ast_t* b, bool* result, void* env);
  bool (*hash)(ast_t* ref, size_t* result, void* env);
  void* env;
} type_tree_hook_t;

/**
 * type_same_tree with `hook`'s rule for type parameter references. A NULL
 * hook gives type_same_tree.
 */
bool type_same_tree_hooked(ast_t* a, ast_t* b, const type_tree_hook_t* hook);

/**
 * type_tree_hash with `hook`'s rule for type parameter references. A NULL
 * hook gives type_tree_hash.
 */
size_t type_tree_hash_hooked(ast_t* ast, const type_tree_hook_t* hook);

/**
 * Results of a search through types, one for each distinct type. Two types are
 * the same when type_same_tree is true for them. Two references to aliases or
 * type parameters are then the same when they have the same definition, type
 * arguments, capability and `^`/`!`, so they stand for the same type. A search
 * whose result for a type depends only on the type can record it here and look
 * at each distinct type once.
 */
typedef struct alias_memo_t alias_memo_t;

alias_memo_t* alias_memo_create();

/**
 * If `memo` holds a result for the same type as `type`, write it to `*result`
 * and return true. Otherwise return false. A NULL `memo` holds nothing.
 */
bool alias_memo_get(alias_memo_t* memo, ast_t* type, const void** result);

/**
 * Record `result` for `type`, in place of an earlier one. The memo keeps a copy
 * of the type.
 */
void alias_memo_put(alias_memo_t* memo, ast_t* type, const void* result);

/**
 * The same as alias_memo_put, for a memo that is NULL until it has a result.
 * Creates the memo when `*memo` is NULL.
 */
void alias_memo_add(alias_memo_t** memo, ast_t* type, const void* result);

/**
 * Free `memo`, or do nothing when it's NULL.
 */
void alias_memo_free(alias_memo_t* memo);

/**
 * Whether an unfold on this thread is producing the unfold of this alias
 * reference: the same definition with the same type arguments. Unfolding it
 * again would need the result that is being computed. When this returns true,
 * it records that the innermost active unfold depends on the matched unfold
 * so intermediate unfold results are not memoized as standalone.
 */
bool typealias_unfolding(ast_t* typealiasref);

/**
 * Whether any type alias unfold is currently in progress on this thread.
 */
bool typealias_unfolding_any(void);

/**
 * Whether any unfold of the type alias definition `def` (with any type
 * arguments) is currently in progress on this thread. When this returns true,
 * it records that the innermost active unfold depends on the matched unfold
 * so intermediate unfold results are not memoized as standalone.
 */
bool typealias_def_unfolding(ast_t* def);

/**
 * Return true if `def` is an entity (typically a lifted lambda interface) that
 * carries at least one AST_FLAG_ALIAS_TYPEPARAM type parameter.
 */
bool typealias_has_alias_typeparam(ast_t* def);

/**
 * Whether `type` is in a type that the compiler built, or is one. The program
 * didn't write it there (see AST_FLAG_BUILT_TYPE).
 */
bool typeexpr_in_built_type(ast_t* type);

/**
 * Whether `def` is the interface that the compiler made for a lambda type, and
 * has type parameters. Those are copies of the type parameters around the
 * lambda type. The types in the interface aren't checked there, because the
 * copies don't have what a guard, an iftype or another type parameter says
 * about the originals. They're checked with the type arguments of each lambda
 * type that the program wrote (see walk_alias_descendants).
 */
bool is_generic_lambda_type_def(ast_t* def);

/**
 * Whether `type` names a type parameter of an alias, or one with a constraint
 * that does. What such a type is depends on the use of the alias. `cap_only` is
 * for a caller that only needs the capability: an explicit one on a type
 * parameter is the same at every use, and so is the one of a nominal type.
 */
bool typealias_param_decides(ast_t* type, bool cap_only);

/**
 * Return true if `ref` is a TK_TYPEALIASREF that must be unfolded when
 * checking for explicit capabilities that an open type parameter can't take
 * (its target alias has body/constraint capabilities or arrows, or `ref` itself
 * carries an explicit capability over type arguments containing a type
 * parameter).
 */
bool typealias_ref_needs_cap_unfold(ast_t* ref);

/**
 * Return true if a capability appears on a type parameter or type alias
 * reference anywhere in `def`'s body, its type parameter constraints or
 * defaults, or any reachable type alias or interface of a lambda type
 * (including inside nominal type arguments).
 */
bool typealias_has_body_cap(ast_t* def);

/**
 * Return true if a TK_ARROW appears in `def`'s body or in any reachable type
 * alias or lambda interface (including inside nominal type arguments).
 */
bool typealias_body_has_arrow(ast_t* def);

/**
 * Whether `type` is a type argument in a reference to a type alias, in a type
 * or in an expression such as a constructor call.
 */
bool typealias_has_typearg(ast_t* type);

/**
 * Whether the body of the type alias `def`, or of an alias reachable from it,
 * has a tuple, also inside the type arguments of a class.
 */
bool typealias_body_has_tuple(ast_t* def);

/**
 * Whether `type` leads to an alias with a body that union folding changed, also
 * inside type arguments. If not, typealias_use_written_bodies makes no
 * difference for it.
 */
bool typealias_has_folded_body(ast_t* type);

/**
 * Return true if a TK_ARROW appears in `def`'s body or in any reachable type
 * alias outside nominal type arguments and lifted lambda interfaces.
 */
bool typealias_body_has_cap_reachable_arrow(ast_t* def);

/**
 * Return true if a lambda interface type appears in `def`'s body or in any
 * reachable type alias (including inside nominal type arguments).
 */
bool typealias_body_has_lambda(ast_t* def);

/**
 * Whether some type arguments for the alias `def` can make a lambda type in it
 * invalid, even if they fit the constraints of its type parameters. The lambda
 * type can be in the body, in the type parameters or in another alias. If this
 * is false, the check of the definition covers each use.
 */
bool typealias_has_open_lambda(ast_t* def, pass_opt_t* opt);

/** What walk_alias_descendants found. */
typedef enum
{
  ALIAS_PART_TYPE,

  // A viewpoint that the program wrote, with the type arguments in place. The
  // walk also visits it as a type, but that one can be reduced.
  ALIAS_PART_VIEWPOINT,

  // A parameter of a lambda type, a TK_PARAM.
  ALIAS_PART_PARAM,

  // The constraint of a type parameter that a lambda type declares. The walk
  // also visits it as a type.
  ALIAS_PART_CONSTRAINT
} alias_part_t;

typedef bool (*alias_descendant_fn)(ast_t* node, alias_part_t part,
  pass_opt_t* opt, void* ctx);

/**
 * Walk the types in `type`, calling `fn` on each. This includes the types in
 * the interface of each lambda type, with the type arguments of the lambda
 * type, and what the compiler removed from a union in a constraint there. It
 * also includes what each alias stands for, unless the alias has no capability
 * and no viewpoint in it, and typealias_has_open_lambda is false. The type
 * arguments that an alias drops are included.
 *
 * Stop early and return false if `fn` returns false, or if expansion exceeds
 * the work limit (reporting a complexity error at `pos` when `opt` and `pos`
 * are non-NULL); otherwise return true.
 */
bool walk_alias_descendants(ast_t* type, ast_t* pos, pass_opt_t* opt,
  alias_descendant_fn fn, void* ctx);

PONY_EXTERN_C_END

#endif
