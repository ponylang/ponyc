#ifndef PROGRAM_H
#define PROGRAM_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/cap.h"

PONY_EXTERN_C_BEGIN

typedef struct program_t program_t;

/// Create a program_t to add to a TK_PROGRAM AST node.
program_t* program_create();

/// Free the given program_t.
void program_free(program_t* program);

/// Assign the next module ID from the program at the root of the given AST.
/// The actual AST node passed in may be anywhere in the tree.
uint32_t program_assign_module_id(ast_t* ast);

/// Process a "lib:" scheme use command.
bool use_library(ast_t* use, const char* locator, ast_t* name,
  pass_opt_t* options);

/// Process a "path:" scheme use command.
bool use_path(ast_t* use, const char* locator, ast_t* name,
  pass_opt_t* options);

/** Build the required linker arguments based on the libraries we're using.
 * Once this has been called no more calls to use_library() are permitted.
 */
void program_lib_build_args(ast_t* program, pass_opt_t* opt,
  const char* path_preamble, const char* rpath_preamble,
  const char* global_preamble, const char* global_postamble,
  const char* lib_premable, const char* lib_postamble);

/** Report the command line options for the user specified libraries, if any.
 * May only be called after program_lib_build_args().
 * The returned string is valid for the lifetime of the associated AST and
 * should not be freed by the caller.
 */
const char* program_lib_args(ast_t* program);

/** Build library arguments for embedded LLD linking.
 * Collects all library paths (source-defined and CLI/PONYPATH) and library
 * names into structured arrays without shell-specific formatting. Leaves out
 * the paths module_init added for the host OS (os_search_paths) unless
 * links_build_machine_libs is true.
 * Mutually exclusive with program_lib_build_args() — call one or the other.
 */
void program_lib_build_args_embedded(ast_t* program, pass_opt_t* opt);

/** Has gencshim already compiled this program's shims? Makes gencshim idempotent
 * when ast_passes_program is run again on the same program (e.g. a
 * resumable compile session). */
bool program_gencshim_done(ast_t* program);

/** Mark the program's shims as compiled. */
void program_set_gencshim_done(ast_t* program);

/** Record a C shim object emitted by gencshim. Paths accumulate in gencshim's
 * module-walk order, which the platform linkers preserve. */
void program_add_c_object(ast_t* program, const char* path);

/** Return the number of C shim objects recorded by gencshim. */
size_t program_c_object_count(ast_t* program);

/** Return a C shim object path by index. */
const char* program_c_object_at(ast_t* program, size_t index);

/** Return the number of library search paths.
 * Only valid after program_lib_build_args_embedded(). */
size_t program_lib_path_count(ast_t* program);

/** Return a library search path by index (unquoted, no -L prefix). */
const char* program_lib_path_at(ast_t* program, size_t index);

/** Return the number of user-specified libraries.
 * Only valid after program_lib_build_args_embedded(). */
size_t program_lib_count(ast_t* program);

/** Return a library name by index (unquoted, no -l prefix or .lib suffix). */
const char* program_lib_at(ast_t* program, size_t index);

void program_dump(ast_t* program);

/** The traits and interfaces whose check (the expr pass on the entity) is
 * running. An anonymous class made from a literal in a trait's text doesn't
 * start the check of a trait it provides that is running already.
 */
void program_trait_check_begin(ast_t* entity);
void program_trait_check_end(ast_t* entity);

/** Whether the check of this trait or interface has begun and not ended. */
bool program_trait_check_in_progress(ast_t* entity);

/** Default argument checks, innermost first. `anchor` is any node of the
 * program.
 */
void program_default_check_begin(ast_t* anchor, ast_t* param);
bool program_default_check_end(ast_t* anchor, ast_t* param);
bool program_default_check_in_progress(ast_t* anchor, ast_t* param);
bool program_any_default_check(ast_t* anchor);
astlist_t* program_default_checks(ast_t* anchor);

/** The queue of anonymous classes made while a default argument was checked,
 * waiting for that check to finish. program_next_deferred removes and returns
 * the first class waiting, or NULL when none is. The draining flag is set
 * while the waiting classes are being checked.
 */
void program_defer_class(ast_t* entity);
ast_t* program_next_deferred(ast_t* ast);
bool program_draining(ast_t* ast);
void program_set_draining(ast_t* ast, bool draining);

/** A viewpoint as it was before the flatten pass reduced it. `def` is the alias
 * with the viewpoint in its definition, or the interface of a lambda type or
 * its method. The program owns `arrow`. For an alias, `in_params` is whether
 * it's in the alias's type parameters. If it's in the default of one,
 * `default_of` is the index of that type parameter, otherwise it's SIZE_MAX.
 */
typedef struct alias_viewpoint_t
{
  ast_t* def;
  ast_t* arrow;
  bool in_params;
  size_t default_of;
  struct alias_viewpoint_t* next;
} alias_viewpoint_t;

/** Record a viewpoint in `def`. Takes `arrow`. */
void program_add_alias_viewpoint(ast_t* def, ast_t* arrow, bool in_params,
  size_t default_of);

/** All the recorded viewpoints of the program that has `anchor`. */
alias_viewpoint_t* program_alias_viewpoints(ast_t* anchor);

/** A member that the compiler took out of a union in the constraint of a type
 * parameter of `method`, because another member covers it. `method` is the
 * method of a lambda type's interface.
 */
typedef struct covered_member_t
{
  ast_t* method;
  ast_t* type;
  struct covered_member_t* next;
} covered_member_t;

/** Record such a member. Takes `type`. */
void program_add_covered_member(ast_t* method, ast_t* type);

/** The recorded members of the program that has `anchor`. */
covered_member_t* program_covered_members(ast_t* anchor);

/** Keep a copy of `def` as the program wrote it. `def` is a type alias, or the
 * interface of a lambda type that has an alias's type parameters. Does nothing
 * if there is a copy already.
 */
void program_keep_written_def(ast_t* def);

/** The copy that program_keep_written_def made of `def`, or NULL. No pass
 * changes it. Its type parameter references have the type parameters of `def`
 * as their definitions, so compare them by typeparam_root.
 */
ast_t* program_written_def(ast_t* def);

/** The results of written_type.c's checks in the program that has `anchor`. */
struct written_types_t* program_written_types(ast_t* anchor);

/** Whether attach_provided_bodies has run on the program, and whether it
 * succeeded.
 */
typedef enum
{
  ATTACH_NOT_RUN,
  ATTACH_SUCCEEDED,
  ATTACH_FAILED
} attach_state_t;

attach_state_t program_attach_state(ast_t* ast);
void program_set_attach_state(ast_t* ast, attach_state_t state);

/** The last pass up to PASS_FINALISER that succeeded on the whole program, or
 * PASS_PARSE if there's none after it.
 */
pass_id program_last_pass_done(ast_t* ast);
void program_set_last_pass_done(ast_t* ast, pass_id pass);

/** Whether a pass of ast_passes_program failed on the program. The program
 * can't go past program_last_pass_done then: some nodes count as done although
 * they have an error, and others miss what the failed pass should have given
 * them.
 */
bool program_passes_failed(ast_t* ast);
void program_set_passes_failed(ast_t* ast);

/** Templates of trait and interface methods: bodyless closed copies (child 7
 * is `TK_NONE`, with `AST_FLAG_PROVIDED_BODY` recording body presence) taken
 * when a trait's methods are complete, before any check, with the names in
 * their default arguments bound where they are written.
 * The methods the traits pass copies into each providing type are made from
 * these templates.
 */
void program_set_template(ast_t* anchor, ast_t* method, ast_t* copy);
ast_t* program_template(ast_t* anchor, ast_t* method);
void program_remove_template(ast_t* anchor, ast_t* method);

/** Where a type takes an inherited method from: an entry in its provides list,
 * and the member of the entry's trait that the method is a copy of. `body` is
 * whether the method has a body on its donor.
 */
typedef struct method_source_t
{
  ast_t* entry;
  ast_t* member;
  bool body;
  struct method_source_t* next;
} method_source_t;

/** Map from an attached inherited method to its sources, in the order in which
 * the type took them. Setting a source replaces the ones that the method has.
 * Adding one needs a method that has a source. Keys must be removed before
 * freeing an attached method.
 */
void program_set_method_source(ast_t* anchor, ast_t* method, ast_t* entry,
  ast_t* member, bool body);
void program_add_method_source(ast_t* anchor, ast_t* method, ast_t* entry,
  ast_t* member, bool body);
method_source_t* program_method_sources(ast_t* anchor, ast_t* method);
void program_remove_method_sources(ast_t* anchor, ast_t* method);

/** Mark or query whether `method` (which must already have a source entry)
 * has a deferred inherited signature clash pending post-pass_traits checks.
 */
void program_set_method_deferred_clash(ast_t* anchor, ast_t* method);
bool program_method_has_deferred_clash(ast_t* anchor, ast_t* method);

/** Mark or query whether concrete-body checking on `entity` was deferred
 * pending post-PASS_TRAITS declared-constraint canonicalization.
 */
void program_set_entity_bodies_deferred(ast_t* entity);
bool program_entity_bodies_deferred(ast_t* entity);

/** Set of methods declared locally on an entity.
 */
void program_set_local_method(ast_t* anchor, ast_t* method);
bool program_is_local_method(ast_t* anchor, ast_t* method);
void program_remove_local_method(ast_t* anchor, ast_t* method);

/** Per-entity and per-member inherited iftype guard simplification state.
 * `entity` must be attached to a TK_PROGRAM; `anchor` is any node of the
 * program. `name` must be an interned string from stringtab.
 */
bool program_entity_simplified(ast_t* entity);
void program_set_entity_simplified(ast_t* entity);

/** Look up the cached simplification outcome for `(entity, name)`. Returns
 * false when no outcome is cached; otherwise writes whether simplification
 * succeeded to `*ok` (when non-NULL) and returns true.
 */
bool program_member_simplify_status(ast_t* entity, const char* name, bool* ok);
void program_set_member_simplify_status(ast_t* entity, const char* name,
  bool ok);

/** Push and pop active `(entity, name)` simplification frames in strict LIFO
 * order so nested queries can detect cycles. `program_member_simplify_end`
 * returns whether the popped frame recorded a hit on an in-progress member
 * via `program_member_simplify_mark_hit`.
 */
void program_member_simplify_begin(ast_t* entity, const char* name);
bool program_member_simplify_end(ast_t* entity, const char* name);
void program_member_simplify_mark_hit(ast_t* anchor);
bool program_member_simplifying(ast_t* entity, const char* name);
size_t program_member_simplify_depth(ast_t* anchor);

bool program_simplify_failed(ast_t* anchor);
void program_set_simplify_failed(ast_t* anchor, bool failed);

/** For each type parameter of a type alias definition that has type
 * parameters, the paths on which it occurs in the alias's body with every
 * alias in the body expanded, as typealias.c records them (alias_paths_t).
 * NULL until they are recorded. The program takes ownership of the array,
 * which has one entry for each type parameter.
 */
void program_set_alias_param_paths(ast_t* def, uint16_t* paths, size_t count);
const uint16_t* program_alias_param_paths(ast_t* def);

/**
 * Whether a type parameter of an alias would get a larger type argument each
 * time a recursive alias is unfolded, and what to replace that by.
 */
typedef struct alias_param_growth_t
{
  // 0, or a number if unfolding the aliases would give the type parameter back
  // to itself in a larger type argument. Type parameters on the same cycles
  // have the same number.
  size_t cycle;

  // A type for a type argument that no alias uses, or NULL if an alias uses it.
  // `none_fits` is whether it's None because the constraint accepts any type.
  ast_t* unused_type;
  bool none_fits;
} alias_param_growth_t;

typedef struct alias_growth_t
{
  ast_t* def;
  alias_param_growth_t* params;
  size_t count;

  // Whether one of the type parameters is on such a cycle.
  bool grows;
} alias_growth_t;

/** Takes `params` and the types in it. */
void program_set_alias_growth(ast_t* def, alias_param_growth_t* params,
  size_t count, bool grows);

/**
 * NULL until PASS_TYPEALIAS_RECURSION accepts the program's aliases. Also NULL
 * if `def` has no type parameters, or if no type argument would get larger and
 * `def` has no unused type parameters.
 */
const alias_growth_t* program_alias_growth(ast_t* def);

/** Whether a type alias definition is a renaming, as typealias_record_renames
 * defines it, and which type parameter it renames: `index` is that type
 * parameter's position, or SIZE_MAX when the alias is not a renaming. Returns
 * false until typealias.c records it.
 */
void program_set_alias_renames(ast_t* def, size_t index);
bool program_alias_renames(ast_t* def, size_t* index);

/** Whether the names in the bodies of all type aliases of the program that
 * `ast` is in are resolved. PASS_TYPEALIAS_RECURSION sets this when it starts.
 */
void program_set_aliases_resolved(ast_t* ast);
bool program_aliases_resolved(ast_t* ast);

/** Whether PASS_TYPEALIAS_RECURSION has accepted the type aliases of the
 * program that `ast` is in. From then on, the names in every alias body are
 * resolved, and an alias expands to itself only through the type arguments of
 * a nominal type, such as a class or a trait.
 */
void program_set_aliases_checked(ast_t* ast);
void program_clear_aliases_checked(ast_t* ast);
bool program_aliases_checked(ast_t* ast);

/** Whether any type reference in the program that `ast` belongs to has had
 * AST_FLAG_DEFAULT_DEFERRED set since the flag was last cleared. Returns true
 * if `ast` is not attached to a TK_PROGRAM.
 */
void program_set_has_deferred_defaults(ast_t* ast);
void program_clear_has_deferred_defaults(ast_t* ast);
bool program_has_deferred_defaults(ast_t* ast);

/** Monotonic flag tracking whether any TK_ERRORTYPE has been injected into a
 * type AST in the program that `ast` belongs to. Returns true if `ast` is not
 * attached to a TK_PROGRAM.
 */
void program_set_has_type_errortype(ast_t* ast);
bool program_has_type_errortype(ast_t* ast);

/** What can be recorded about a type alias definition. */
typedef enum alias_question_t
{
  // Whether the alias is recursive, as typealias_is_recursive defines it.
  ALIAS_IS_RECURSIVE,
  // Whether aliases repeat so often in the alias's type that an unfold makes it
  // flat.
  ALIAS_REPEATS_OFTEN,
  // Whether the alias definition (its body or type parameters), or any type
  // alias or interface of a lambda type reachable from it, contains a
  // capability on a type parameter or type alias reference.
  ALIAS_HAS_BODY_CAP,
  // Whether the alias definition's body, or any type alias or lambda interface
  // reachable from it (including inside nominal type arguments), contains a
  // TK_ARROW.
  ALIAS_HAS_ARROW,
  // Whether the alias definition's body, or any type alias reachable from it
  // outside nominal type arguments and lifted lambda interfaces, contains a
  // TK_ARROW.
  ALIAS_HAS_CAP_REACHABLE_ARROW,
  // Whether the alias definition's body, or any type alias or interface of a
  // lambda type reachable from it, contains a
  // value-type TK_ISECTTYPE (excluding constraint `&`).
  ALIAS_HAS_ISECT,
  // Whether the alias definition's body, or any type alias reachable from it
  // (including inside nominal type arguments), contains a lambda interface
  // type.
  ALIAS_HAS_LAMBDA,
  // As typealias_has_open_lambda defines it.
  ALIAS_HAS_OPEN_LAMBDA,
  // Whether the alias definition's body, or any type alias reachable from it
  // (including inside nominal type arguments), contains a TK_TUPLETYPE.
  ALIAS_HAS_TUPLE,
  // Whether the alias definition, or that of any type alias reachable from it
  // (including inside nominal type arguments), has a body that union folding
  // changed (program_alias_written_body).
  ALIAS_HAS_FOLDED_BODY,
  ALIAS_QUESTION_COUNT
} alias_question_t;

/** Sets whether program_set_alias_answer records answers. A new program doesn't
 * record them. Turn this on only while a pass runs: at other times, actors can
 * share the program through pony_compiler, and nothing may change it.
 */
void program_record_alias_answers(ast_t* program, bool record);

/** The answer to `question` for a type alias definition. program_alias_answer
 * returns false if no answer is recorded.
 */
void program_set_alias_answer(ast_t* def, alias_question_t question,
  bool answer);
bool program_alias_answer(ast_t* def, alias_question_t question, bool* answer);

/** Removes recorded alias answers, early recursion checks, and parameter paths
 * for the whole program. Call this after changing a type alias body.
 */
void program_alias_body_changed(ast_t* def);

/** Records or queries whether `def` passed early alias-recursion checking
 * while deferred defaults remain. Cleared on program_alias_body_changed.
 */
void program_set_alias_early_checked(ast_t* def);
bool program_alias_early_checked(ast_t* def);

/** Stores a copy of the pre-fold body of the type alias definition `def`, so
 * intersection checking can inspect members that union folding removed.
 */
void program_set_alias_written_body(ast_t* def, ast_t* body);

/** Returns the pre-fold body recorded for `def`, or NULL if union folding did
 * not change `def`'s body.
 */
ast_t* program_alias_written_body(ast_t* def);

/** Pre-resolution recorded-step or default-typearg subtree saved on a type
 * alias or alias-owned lambda interface, so intersection checking can still
 * inspect any dropped arrow left side or intersection. `paths` is the
 * alias_paths_t bitmask of paths from the enclosing body root to the subtree.
 * `owned_temps` holds any temporary type parameters referenced by `type`, or
 * NULL. `method` holds the enclosing method when recorded on an alias-owned
 * lambda interface, or NULL.
 */
typedef struct alias_step_precheck_t
{
  ast_t* type;
  ast_t* owned_temps;
  ast_t* method;
  uint16_t paths;
  bool in_constraint;
  struct alias_step_precheck_t* next;
} alias_step_precheck_t;

/** Duplicates `type` and records it as a step precheck for the type alias
 * definition `def`. The program owns the copy and frees it on program_free.
 */
void program_add_alias_step_precheck(ast_t* def, ast_t* type, uint16_t paths);

/** Takes ownership of unattached `type` and optional `owned_temps` and records
 * them as a step precheck for `def` (a TK_TYPE or alias-owned lambda
 * TK_INTERFACE). Resets cached alias_paths when `clear_paths` is true and
 * `def` is a TK_TYPE. Returns the new or existing deduplicated entry, and
 * writes to `*changed_out` (if non-NULL) whether an entry was added or its
 * `paths` mask grew.
 */
alias_step_precheck_t* program_add_alias_step_precheck_owned(ast_t* def,
  ast_t* type, ast_t* owned_temps, ast_t* method, uint16_t paths,
  bool in_constraint, bool clear_paths, bool* changed_out);

/** Merges (bitwise OR) `paths` into the `paths` mask of an existing step
 * precheck on `def`, resetting cached alias_paths when `clear_paths` is true
 * and `def` is a TK_TYPE.
 */
void program_update_alias_step_precheck_paths(ast_t* def,
  alias_step_precheck_t* sp, uint16_t paths, bool clear_paths);

/** Clears all cached alias parameter paths for the program containing `anchor`.
 */
void program_clear_alias_paths(ast_t* anchor);

const alias_step_precheck_t* program_alias_step_prechecks(ast_t* def);

/** Pre-reduction default type argument saved on a type alias's TK_TYPEPARAM
 * when a nested default simplified inside that parameter's default expression.
 * Propagated and substituted whenever an instantiation uses this parameter's
 * default. `arg` is cleared once `frozen_paths` is frozen at the end of
 * PASS_TYPEALIAS_RECURSION.
 */
typedef struct typeparam_default_precheck_t
{
  ast_t* owner_tp;
  ast_t* arg;
  ast_t* type;
  ast_t* owned_temps;
  uint16_t frozen_paths;
  bool paths_frozen;
  const struct typeparam_default_precheck_t* parent;
  struct typeparam_default_precheck_t* next;
} typeparam_default_precheck_t;

/** Takes ownership of unattached `type` and optional `owned_temps` and records
 * them on `tp` (a TK_TYPEPARAM of a TK_TYPE). `parent` is an optional
 * program-owned entry from an inner alias default.
 */
void program_add_typeparam_default_precheck_owned(ast_t* tp, ast_t* arg,
  ast_t* type, ast_t* owned_temps, const typeparam_default_precheck_t* parent,
  uint16_t frozen_paths, bool paths_frozen);

/** Returns the program-owned list of default prechecks recorded on `tp`, or
 * NULL when none exist.
 */
const typeparam_default_precheck_t* program_typeparam_default_prechecks(
  ast_t* tp);

/** Visits every recorded typeparam_default_precheck_t in the program
 * containing `anchor`.
 */
typedef void (*typeparam_default_precheck_fn)(
  typeparam_default_precheck_t* entry, void* ctx);
void program_for_each_typeparam_default_precheck(ast_t* anchor,
  typeparam_default_precheck_fn fn, void* ctx);

/** Pending pre-reduction default type argument resolved inside a type alias
 * body or alias-owned lambda interface before PASS_TYPEALIAS_RECURSION
 * finalizes alias parameter paths.
 */
typedef struct pending_default_precheck_t
{
  ast_t* owner;
  ast_t* arg;
  ast_t* type;
  ast_t* owned_temps;
  const typeparam_default_precheck_t* src_precheck;
  struct pending_default_precheck_t* next;
} pending_default_precheck_t;

/** Takes ownership of unattached `type` and optional `owned_temps` and appends
 * a pending default precheck for `owner`. Must be called before
 * PASS_TYPEALIAS_RECURSION finishes.
 */
void program_add_pending_default_precheck(ast_t* anchor, ast_t* owner,
  ast_t* arg, ast_t* type, ast_t* owned_temps,
  const typeparam_default_precheck_t* src_precheck);

/** Whether the program containing `anchor` has any pending default prechecks.
 */
bool program_has_pending_default_prechecks(ast_t* anchor);

/** Transfers ownership of the pending default precheck list (and every `type`
 * and `owned_temps` AST in it) to the caller, clearing the program's queue.
 */
pending_default_precheck_t* program_take_pending_default_prechecks(
  ast_t* anchor);

/** Removes all alias recursion caches (answers, early recursion checks,
 * parameter paths, growth, and renamings) for the whole program.
 */
void program_reset_alias_recursion_caches(ast_t* def);

/** One set of copies of the type parameters of a method or a type (reify.c).
 * `typeargs` refers to each copy in turn. If `reusable` is false, don't use the
 * set for another check: its capabilities can be wrong.
 */
typedef struct typeparam_copies_t
{
  ast_t* typeargs;
  bool reusable;
  struct typeparam_copies_t* next;
} typeparam_copies_t;

/** What a copy of a type parameter is for. */
typedef enum
{
  // To compare two methods or two types. A recursive check can make another one
  // at each step.
  TYPEPARAM_COPY_STEP,

  // To compare two guards, in place of a type parameter that is no copy.
  TYPEPARAM_COPY_GUARD,

  // To compare two guards, in place of a TYPEPARAM_COPY_STEP.
  TYPEPARAM_COPY_GUARD_STEP
} typeparam_copy_t;

/** Make a copy of a type parameter: a type parameter of its own, not in any
 * tree, that the program owns.
 */
ast_t* program_copy_typeparam(ast_t* typeparam, typeparam_copy_t kind);

/** The type parameter that `alpha` is a copy of, or NULL when `alpha` is no
 * such copy.
 */
ast_t* program_alpha_origin(ast_t* alpha);

/** What `alpha`, which must be a copy, is for. */
typeparam_copy_t program_alpha_kind(ast_t* alpha);

/** The position of the copy `alpha` in the order in which the copies were
 * made.
 */
size_t program_alpha_index(ast_t* alpha);

/** The sets of copies made so far for the method or type whose first type
 * parameter is `typeparam`, with constraints that have the hash `hash`, oldest
 * first.
 */
const typeparam_copies_t* program_typeparam_copies(ast_t* typeparam,
  size_t hash);

/** Add a set to those that program_typeparam_copies returns, also if `reusable`
 * is false (see typeparam_copies_t). The program takes `typeargs`.
 */
void program_add_typeparam_copies(ast_t* typeparam, size_t hash,
  ast_t* typeargs, bool reusable);

/** Where in its enclosing definition the compiler made an anonymous
 * definition: a lambda type's interface or an object literal's class.
 */
typedef enum
{
  ANON_SLOT_METHOD,
  ANON_SLOT_PARAM_DEFAULT,
  ANON_SLOT_FIELD,
  ANON_SLOT_PROVIDES,
  ANON_SLOT_CONSTRAINT,
  ANON_SLOT_DEFAULT,
  ANON_SLOT_ALIAS,
  ANON_SLOT_FFI_RESULT,
  ANON_SLOT_FFI_PARAM,
  ANON_SLOT_OTHER
} anon_slot_t;

/** The origin of an anonymous definition. `enclosing` is the type, alias or
 * anonymous definition the anonymous definition was made in, or the package
 * for a lambda type in an FFI declaration. The other fields say where in it,
 * as the slot needs:
 *
 * - ANON_SLOT_METHOD: `method` is the method, and `name` its name (see
 *   program_method_positions).
 * - ANON_SLOT_PARAM_DEFAULT: the default argument of a method's parameter.
 *   `method` and `name` are as for ANON_SLOT_METHOD, and `index` is the
 *   parameter's position.
 * - ANON_SLOT_FIELD: `name` is the field's name.
 * - ANON_SLOT_CONSTRAINT and ANON_SLOT_DEFAULT: `index` is the type
 *   parameter's position.
 * - ANON_SLOT_FFI_RESULT: `name` is the FFI name.
 * - ANON_SLOT_FFI_PARAM: `name` is the FFI name, and `index` the
 *   parameter's position.
 * - ANON_SLOT_OTHER: `index` is the position of the child of the enclosing
 *   definition, or of the FFI declaration, that holds it.
 *
 * A field that the slot doesn't use is 0 or NULL.
 *
 * `ordinal` counts the anonymous definitions made earlier with the same
 * enclosing definition, slot, method, name and index.
 */
typedef struct anon_key_t
{
  ast_t* enclosing;
  anon_slot_t slot;
  ast_t* method;
  const char* name;
  size_t index;
  size_t ordinal;
} anon_key_t;

/** Whether an anonymous definition's origin with the slot `slot` names a
 * method: ANON_SLOT_METHOD and ANON_SLOT_PARAM_DEFAULT.
 */
bool anon_slot_has_method(anon_slot_t slot);

/** Records the origin of the anonymous definition `def`, which the compiler
 * made for the lambda type or object literal at `point` and has added to the
 * program.
 */
void program_record_anon(ast_t* def, ast_t* point);

/** The origin of an anonymous definition, or NULL for any other definition.
 */
const anon_key_t* program_anon_key(ast_t* def);

/** Records the condition of the `ifdef`s that an object literal is written in,
 * for `def`, the type that the compiler made for the literal. `value_cond` is
 * the condition for a value of the literal to exist (ifdef_literal_value_cond),
 * or NULL. The program takes ownership of both, which have no parent.
 */
void program_set_literal_ifdef(ast_t* def, ast_t* cond, ast_t* value_cond);

/** A node whose children are the two conditions recorded for `def`, with
 * TK_NONE for a second one that is NULL. Returns NULL if nothing is recorded.
 * The node has its own symbol table, like code in an `ifdef`.
 */
ast_t* program_literal_ifdef(ast_t* def);

/** Whether `ast` is a method: a `fun`, a `be` or a `new`.
 */
bool program_is_method(ast_t* ast);

/** The name of a member that is a method or a method group.
 */
const char* program_member_name(ast_t* member);

typedef void (*method_position_fn)(void* env, ast_t* method,
  size_t position);

/** Calls `fn` for each method of the type `def` with the method's position
 * among the methods of `def` that have its name. Each `iftype`
 * specialization of a method has its own position. Returns the number of
 * members and method group entries the walk visited.
 */
size_t program_method_positions(ast_t* def, method_position_fn fn,
  void* env);

/** Look up the cached satisfiable capset_t bitmask for a declared or
 * alpha-copied TK_TYPEPARAM `tp`. Returns true if cached (storing the bitmask
 * in `*out_capset` when non-NULL; 0 means unsatisfiable).
 */
bool program_get_typeparam_canon(ast_t* tp, uint8_t* out_capset);

/** Return what the compiler could decide about the cached bitmask for `tp`.
 * capset_status_decided if `tp` isn't cached.
 */
capset_status_t program_typeparam_canon_status(ast_t* tp);

/** Cache the satisfiable capset_t bitmask for `tp` on its enclosing program
 * (0 = unsatisfiable, 1 bit = single capability, >1 bits = multiple). `status`
 * is what the compiler could decide about it.
 */
void program_set_typeparam_canon(ast_t* tp, uint8_t capset,
  capset_status_t status);

/** The answer that guard.c recorded for `constraint`. program_constraint_answer
 * returns false if there is none, or if `constraint` isn't in a program. Like
 * program_set_alias_answer, program_set_constraint_answer only records while a
 * pass runs.
 */
bool program_constraint_answer(ast_t* constraint, unsigned* answer);
void program_set_constraint_answer(ast_t* constraint, unsigned answer);

/** What typealias.c recorded about the parts of the recursive alias that `ref`
 * refers to. program_alias_parts returns false if there is nothing. Like
 * program_set_alias_answer, program_set_alias_parts only records while a pass
 * runs.
 */
bool program_alias_parts(ast_t* ref, unsigned* parts);
void program_set_alias_parts(ast_t* ref, unsigned parts);

/** Whether program_set_tuples_decided recorded that ponyc can tell which
 * tuples in what `ref` stands for are equivalent. `ref` is a reference to an
 * alias that names no type parameter and no `this`, so the answer is the same
 * everywhere. Like program_set_alias_answer, program_set_tuples_decided only
 * records while a pass runs.
 */
bool program_tuples_decided(ast_t* ref);
void program_set_tuples_decided(ast_t* ref);

/** Remove any cached capset_t entry for `tp` on its enclosing program. */
void program_clear_typeparam_canon(ast_t* tp);

/** Monotonic generation incremented on every declared-constraint
 * canonicalization cache update for the enclosing program of `anchor`.
 */
uint64_t program_cap_canon_gen(ast_t* anchor);

/** Push, pop, or query declared-constraint canonicalization suppression on the
 * enclosing program of `anchor`. Works when the caller has no `pass_opt_t`
 * (`opt == NULL`).
 */
void program_push_suppress_cap_canon(ast_t* anchor);
void program_pop_suppress_cap_canon(ast_t* anchor);
bool program_is_cap_canon_suppressed(ast_t* anchor);

/** Look up or store the cached single effective declaration for a method
 * (non-owning pointer to `method` itself or its unique ancestor declaration).
 */
ast_t* program_effective_decl(ast_t* anchor, ast_t* method);
void program_set_effective_decl(ast_t* anchor, ast_t* method, ast_t* decl);

PONY_EXTERN_C_END

#endif
