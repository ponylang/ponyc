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
 * Unfold a TK_TYPEALIASREF until its head is no longer an alias.
 * Applies a capability, and a `^` or `!` written with it, to the alias
 * definition, reifies it with the stored type arguments, applies a `^` or `!`
 * written without a capability to the result as alias() or consume_type() does,
 * and follows chained aliases (e.g., `type A is B; type B is (U64, U64)`) so
 * the returned head is always
 * a concrete type node (TK_NOMINAL, TK_UNIONTYPE, TK_TUPLETYPE, etc.)
 * — never another TK_TYPEALIASREF.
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
 * accepted the aliases of the program. Until then, an alias-only cycle in the
 * program can cause that internal error (#8780), and the result is never flat,
 * because two members with the same name can still be different types.
 *
 * Returns a newly allocated AST node, or NULL if reification fails.
 * Caller must free a non-NULL result with ast_free_unattached.
 */
ast_t* typealias_unfold(ast_t* typealiasref);

/**
 * Returns a new reference that is `typealiasref` with `modifier`, TK_ALIASED or
 * TK_EPHEMERAL, written after it. A later pass can then unfold it.
 *
 * Returns NULL if the names in the aliases of the program are resolved, because
 * the reference can be unfolded now, or if it already has a capability or a
 * modifier.
 */
ast_t* typealias_defer_modifier(ast_t* typealiasref, token_id modifier);

/**
 * Like typealias_unfold, but a union or intersection keeps the aliases in it
 * however often they repeat, with one exception. If a capability without a `^`
 * or `!` is applied to an alias, each alias in its body that has a `^` or `!`
 * and no capability is replaced by its type, and that type can be flat.
 *
 * Use this for a walk that records its answer for each alias. It goes through
 * each alias once, and a flat type would give it the members of the aliases
 * below again at each level. Without that record, a walk can take time that is
 * exponential in the number of levels.
 */
ast_t* typealias_unfold_nested(ast_t* typealiasref);

/**
 * A copy of `type`, a member of an alias's body or a part of one, with `cap`
 * applied as `A cap` applies it to the body of the alias `A`. The viewpoints in
 * the copy aren't reduced. Caller must free the result with
 * ast_free_unattached.
 */
ast_t* typealias_member_with_cap(ast_t* type, token_id cap);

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
 * reify, for a type, a parameter list or a type parameter list in the interface
 * for a lambda type that an alias's body has. Keeps intersections as
 * typealias_unfold_keep_isects does. The caller frees the result. May not be
 * called during an unfold.
 */
ast_t* typealias_reify_keep_isects(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs, pass_opt_t* opt);

/**
 * Whether typealias_unfold_keep_isects or typealias_reify_keep_isects is
 * running on this thread.
 */
bool typealias_keeping_isects();

/**
 * Like typealias_unfold, but leaves TK_ARROW nodes at the top level and
 * inside unions, tuples, intersections, alias type arguments, and arrow
 * right-hand sides unreduced (when no bare `!`/`^` modifier applies) so an
 * enclosing viewpoint can adapt them top-down. A recursive alias that is the
 * type argument of an alias in a union or intersection can be unfolded too.
 * With `type Id[X] is X` and a recursive alias `Tree`, that happens for
 * `Id[Tree]`. May only be called after PASS_TYPEALIAS_RECURSION has run.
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
 * a different value.
 *
 * Use a scope in code that builds a new type from the expansion of an alias.
 * Begin it before the unfold, and end it after going through the result.
 * Without a scope, each use of an alias with a `^` or `!` applies that modifier
 * to the expansion again. Scopes can nest. Definitions of type aliases must not
 * change while one is open.
 */
void unfold_scope_begin();
void unfold_scope_end();

/**
 * Like typealias_unfold, but stops at a reference to a recursive alias. With
 * `type Tree is (None | Array[Tree])` and `type Doc is Tree`, this gives `Tree`
 * for `Doc`. `typealiasref` itself can't name a recursive alias. Returns NULL
 * if the recursive alias's reference already has a capability, `^` or `!`, and
 * the chain has another `^` or `!` to apply to it. If an alias applies a
 * capability, `^` or `!` to its type parameter, and the type argument is a
 * recursive alias, this unfolds the recursive alias too. With
 * `type Id[X] is X`, that happens for `Id[Tree] val`.
 */
ast_t* typealias_unfold_keep_recursive(ast_t* typealiasref);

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
 * Whether `type` names a type parameter of a type alias. That is so only in the
 * alias itself: where a program uses the alias, its type arguments take the
 * place of its type parameters.
 */
bool typealias_param_in(ast_t* type);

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
 * SIZE_MAX if `def` is not a renaming or isn't recorded.
 */
size_t typealias_renamed_param(ast_t* def);

/**
 * The position of the type argument an unmodified reference to a renaming
 * alias stands for, or SIZE_MAX if the alias isn't a recorded renaming or the
 * reference has a capability or `^`/`!`.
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
 * private nominal type in an alias. Unlike type_written_same, an ephemeral val,
 * box or tag differs from the plain one. Where the trees are in the program
 * doesn't matter, except for names that the names pass hasn't resolved yet:
 * those are the same only in the same file.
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
 * again would need the result that is being computed.
 */
bool typealias_unfolding(ast_t* typealiasref);

/**
 * Find the name of a type parameter in `type` that an outer capability on
 * `type` would reach, or return NULL if none. The scan descends through
 * unions, intersections, tuples, arrow right-hand sides, and type alias
 * arguments that reach those positions; it does not descend into nominal type
 * arguments or arrow left-hand sides. When `allow_alias_tp` is true, type
 * parameters belonging to an enclosing type alias (at `alias_site`, when
 * non-NULL) are skipped so scanning continues for other open type parameters.
 * The returned name is interned and stays valid after `type` is freed. Call
 * only after PASS_TYPEALIAS_RECURSION has run.
 */
const char* typealias_cap_typeparam_name(ast_t* type, bool allow_alias_tp,
  ast_t* alias_site);

/**
 * Return true if `def` is an entity (typically a lifted lambda interface) that
 * carries at least one AST_FLAG_ALIAS_TYPEPARAM type parameter.
 */
bool typealias_has_alias_typeparam(ast_t* def);

/**
 * Return true if `ref` is a TK_TYPEALIASREF that must be unfolded when
 * checking for non-`val` explicit capabilities on bare-allowing open type
 * parameters (its target alias has body/constraint capabilities or arrows, or
 * `ref` itself carries an explicit capability over type arguments containing a
 * type parameter).
 */
bool typealias_ref_needs_deferred_bare_unfold(ast_t* ref);

/**
 * Return true if a capability appears on a type parameter or type alias
 * reference anywhere in `def`'s body, its type parameter constraints or
 * defaults, or any reachable type alias or alias-parameterized lambda
 * interface (including inside nominal type arguments).
 */
bool typealias_has_body_cap(ast_t* def);

/**
 * Return true if a TK_ARROW appears in `def`'s body or in any reachable type
 * alias or alias-parameterized lambda interface (including inside nominal
 * type arguments).
 */
bool typealias_body_has_arrow(ast_t* def);

/**
 * Return true if a TK_ARROW appears in `def`'s body or in any reachable type
 * alias outside nominal type arguments and lifted lambda interfaces.
 */
bool typealias_body_has_cap_reachable_arrow(ast_t* def);

typedef bool (*alias_descendant_fn)(ast_t* node, bool in_lambda_constraint,
  ast_t* outer_alias_ref, pass_opt_t* opt, void* ctx);

typedef bool (*alias_unreified_lambda_fn)(ast_t* method, ast_t* def_tps,
  ast_t* typeargs, ast_t* outer_alias_ref, pass_opt_t* opt, void* ctx);

/**
 * Walk every type descendant of `type`, calling `fn` on each visited type node
 * and `pre_reify_fn` (when non-NULL) on each alias-parameterized lambda method
 * before reifying its signature. Stop early and return false if either
 * callback returns false, or if expansion exceeds the work limit (reporting a
 * complexity error at `outer_alias_ref` when `opt` and `outer_alias_ref` are
 * non-NULL); otherwise return true.
 */
bool walk_alias_descendants(ast_t* type, bool in_lambda_constraint,
  ast_t* outer_alias_ref, pass_opt_t* opt, alias_descendant_fn fn,
  alias_unreified_lambda_fn pre_reify_fn, void* ctx);

PONY_EXTERN_C_END

#endif
