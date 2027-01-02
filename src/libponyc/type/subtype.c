#include "subtype.h"
#include "../pkg/package.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "guard.h"
#include "matchtype.h"
#include "overlap.h"
#include "pair_table.h"
#include "reify.h"
#include "subtype_cache.h"
#include "type_assume.h"
#include "type_growth.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "../ast/astbuild.h"
#include "../ast/lexer.h"
#include "../expr/literal.h"
#include "../pass/traits.h"
#include "../pkg/ifdef.h"
#include "../pkg/program.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <limits.h>
#include <string.h>


typedef enum
{
  CHECK_CAP_SUB,
  CHECK_CAP_EQ,
  CHECK_CAP_BOUND,
  CHECK_CAP_IGNORE
} check_cap_t;

// Counts of stops that cut short a subtype check: expansive_guard_stops tracks
// pure recursion-divergence stops (#1216); non_monotone_guard_stops tracks
// non-monotone check boundaries, cross-floor growth stops, indeterminate iftype
// specialization guards, intersections whose unions give too many choices (see
// DISTRIBUTE_MAX), constraints that are too large for
// typeparam_combine_constraint_caps, and pairs of guarded methods that ponyc
// can't show to be, or never to be, chosen for the same types.
static __pony_thread_local size_t expansive_guard_stops = 0;
static __pony_thread_local size_t non_monotone_guard_stops = 0;
// Counts non_monotone_guard_stops excluding sound_refutation-only imprecision
// stops so positive search fallbacks behave identically regardless of
// sound_refutation.
static __pony_thread_local size_t search_guard_stops = 0;

// Whether this check ignores each ^. That's only for
// is_subtype_ignore_cap_and_eph_noting_guard. A check that another part of the
// compiler starts during that one compares each ^, for example a check that
// decides an iftype guard.
static __pony_thread_local bool ignore_eph = false;

// Returns the earlier value.
static bool set_ignore_eph(bool ignore)
{
  bool before = ignore_eph;
  ignore_eph = ignore;
  return before;
}

static bool cap_fits(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  return ignore_eph ?
    is_cap_sub_cap_ignore_eph(sub, subalias, super, supalias) :
    is_cap_sub_cap(sub, subalias, super, supalias);
}

static bool cap_fits_bound(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  return ignore_eph ?
    is_cap_sub_cap_bound_ignore_eph(sub, subalias, super, supalias) :
    is_cap_sub_cap_bound(sub, subalias, super, supalias);
}

// See subtype_set_unshown_is_no.
static __pony_thread_local bool unshown_is_no = false;

// True inside a closed subtype check that distinguishes definite false from
// undecided. Imprecise bailouts record an indeterminate stop instead of
// returning a definite false so 3-valued transitivity holds. Callers in this
// file temporarily clear this flag around open-type calls into guard.c so an
// open-type mismatch does not become an indeterminate stop; closed sub-queries
// re-enable it at their own entry boundary.
static __pony_thread_local bool sound_refutation = false;

// Whether any REFUTED_TAG_REFUTATION_STOPPED entry was added to the active
// top-level check's refuted table, avoiding a second scan in is_part_sub_part
// on the common path.
static __pony_thread_local bool refuted_has_ref_stop = false;

static __pony_thread_local bool dontcare_exact = false;

// See subtype_unshown_count.
static __pony_thread_local size_t unshown_count = 0;

// The number of comparisons of two types' methods in progress for which
// subtype_can_recheck can be true, or SIZE_MAX if it's never true. And how many
// times the result of a second check was used (see subtype_can_recheck).
static __pony_thread_local size_t recheck_depth = 0;
static __pony_thread_local size_t rechecks = 0;

// How many times a check has stopped because of the checks in progress around
// it or before it. The same check can have an answer elsewhere. A check without
// an answer that didn't change this count, and that rests on no check in
// progress, has none anywhere. Unlike expansive_guard_stops
// and non_monotone_guard_stops, nothing restores it.
static __pony_thread_local size_t context_stops = 0;

// How many comparisons of one type's methods with another's are in progress;
// see is_nominal_sub_structural_members and is_isect_sub_interface_members.
static __pony_thread_local size_t method_comparisons = 0;

// How many methods plain_failure_first has looked at in this top-level check,
// and its limit.
static __pony_thread_local size_t methods_looked_at = 0;
#define MAX_LOOKS 2000

// See SUBTYPE_SECOND_COMPARISONS.
static __pony_thread_local size_t second_comparisons = 0;

// The names aren't on the C stack, because a check can compare the members of
// thousands of types inside one another.
static const char** snapshot_member_names(ast_t* members, size_t* out_count,
  size_t* out_alloc_size)
{
  *out_alloc_size = (ast_childcount(members) + 1) * sizeof(const char*);
  const char** names = (const char**)ponyint_pool_alloc_size(*out_alloc_size);
  size_t count = 0;

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    ast_t* first = (ast_id(m) == TK_METHODGROUP) ? ast_child(m) : m;

    if(first != NULL)
      names[count++] = ast_name(ast_childidx(first, 1));
  }

  *out_count = count;
  return names;
}

static void free_member_names(const char** names, size_t alloc_size)
{
  ponyint_pool_free_size(alloc_size, names);
}

static void subtype_record_guard_stop(void);
static void subtype_record_join_stop(void);
static void subtype_record_expansive_stop(void);
static void subtype_record_no_answer(bool expansive);
static void subtype_record_refutation_stop(void);
static bool is_eq_typeargs(ast_t* a, ast_t* b, errorframe_t* errorf,
  pass_opt_t* opt);
static bool is_x_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt);
static bool is_x_sub_arrow(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt);
static bool is_isect_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool is_nominal_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool is_typeparam_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool is_x_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool check_x_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  bool replaces_this, errorframe_t* errorf, pass_opt_t* opt);
static bool is_x_eq_x(ast_t* a, ast_t* b, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool is_x_sub_x_noting_stops(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* exp_stopped, bool* search_stopped,
  bool* ref_stopped, pass_opt_t* opt);
static bool is_x_sub_x_noting_guard(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* guard_stopped, pass_opt_t* opt);
static bool is_fun_sub_fun_noting_guard(ast_t* sub, ast_t* super,
  bool defaults, bool exact, bool* exp_stopped, bool* search_stopped,
  bool* ref_stopped, pass_opt_t* opt);
static ast_t* viewed_type(ast_t* type);
static bool is_view_without_cap(ast_t* type);

typedef enum
{
  // There can be a type argument that fits (proved even for sound_refutation).
  FITS_SOME,

  // Treated as FITS_SOME for positive subtyping, while under sound_refutation
  // callers record an indeterminate stop on failure because inhabitability was
  // not proved.
  FITS_SOME_UNCERTAIN,

  // No type argument fits.
  FITS_NONE,

  // ponyc can't tell.
  FITS_UNKNOWN
} fits_t;

static fits_t fits_combine(fits_t cur, fits_t next)
{
  if((cur == FITS_NONE) || (next == FITS_NONE))
    return FITS_NONE;

  if((cur == FITS_UNKNOWN) || (next == FITS_UNKNOWN))
    return FITS_UNKNOWN;

  if((cur == FITS_SOME_UNCERTAIN) || (next == FITS_SOME_UNCERTAIN))
    return FITS_SOME_UNCERTAIN;

  return FITS_SOME;
}

// What constraint_fits has replaced by its constraint so far.
typedef struct
{
  // The type parameters around the part that it looks at now.
  astlist_t* typeparams;

  // How often it has replaced one.
  size_t steps;
} fits_walk_t;

typedef enum
{
  BOUNDS_UNTRIED,
  BOUNDS_EXPANDED,
  BOUNDS_OVERFLOWED
} bounds_state_t;

// Whether a type argument fits the constraint, an intersection.
static fits_t constraint_fits(ast_t* constraint, bounds_state_t bounds_state,
  bool caps_combined, fits_walk_t* walk, pass_opt_t* opt);
static bool constraint_guarantees_concrete(ast_t* type, ast_t* siblings,
  bool* stopped, pass_opt_t* opt);
static bool typeparam_needs_concrete(ast_t* tp, ast_t* siblings,
  pass_opt_t* opt);

typedef struct simplified_methodgroup_t
{
  ast_t* raw_default;
  ast_t* owned_canonical_tps;
  ast_t* effective_default;
  ast_t* effective_default_src;
  bool effective_default_from_spec;
  bool effective_default_unresolved;
  ast_t** specs;
  ast_t** spec_srcs;
  ast_t** spec_guards;
  ast_t** spec_tps;
  ast_t** owned_spec_tps;
  size_t spec_count;
  size_t spec_cap;
  size_t first_unresolved_spec_idx;
  bool indeterminate;

  // Whether a guard is undecided because ponyc finds no proof. If that guard
  // always holds, the unguarded method is never chosen.
  bool unshown_guard;
} simplified_methodgroup_t;

static void simplify_reified_methodgroup(ast_t* raw, ast_t* typeparams,
  ast_t* typeargs, ast_t* super_canonical_tps, ast_t* other,
  simplified_methodgroup_t* out, pass_opt_t* opt);
static void simplified_methodgroup_free(simplified_methodgroup_t* g);

// The number of a method in a group, and the number of one alternative of its
// guard. The unguarded method is number `spec_count`, and has one alternative.
typedef struct group_part_t
{
  size_t method;
  size_t alt;
} group_part_t;

// How the comparison of a method, or of several, fails. `definite` is for sure.
// The other three are without an answer: `expansive` for a stop that
// expansive_guard_stops counts, `refutation_undecided` for a stop recorded only
// under sound_refutation, and `undecided` for any other reason.
typedef struct group_fails_t
{
  bool definite;
  bool expansive;
  bool undecided;
  bool refutation_undecided;
} group_fails_t;

// A comparison of two types' methods of one name.
typedef struct group_check_t
{
  ast_t* sub;
  ast_t* super;
  ast_t* super_member_id;
  simplified_methodgroup_t* sub_g;
  simplified_methodgroup_t* super_g;

  // The part of the supertype's group to compare, or NULL for all of it.
  const group_part_t* part;

  group_fails_t fails;
} group_check_t;

static bool signature_names_interface(simplified_methodgroup_t* group,
  size_t method);

static void check_simplified_methodgroup_sub(group_check_t* c,
  errorframe_t* errorf, pass_opt_t* opt);

static void struct_cant_be_x(ast_t* sub, ast_t* super, errorframe_t* errorf,
  const char* entity, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  ast_error_frame(errorf, sub,
    "%s is not a subtype of %s: a struct can't be a subtype of %s",
    ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab), entity);
}

static void cap_not_in_constraint_frame(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  ast_error_frame(errorf, sub,
    "%s is not in constraint %s: %s%s is not in constraint %s%s",
    ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
    cap_print(type_cap(sub)), cap_print(type_eph(sub)),
    cap_print(type_cap(super)), cap_print(type_eph(super)));
}

// When `super` is an intersection as a constraint, adds the capabilities that
// the type parameter `sub` can have and a capability set in `super` doesn't
// allow. Returns whether there are any.
static bool bare_cap_set_frames(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if((errorf == NULL) || (check_cap != CHECK_CAP_EQ) ||
    (ast_id(super) != TK_ISECTTYPE))
    return false;

  capset_t have = capset_of(type_cap(sub), type_eph(sub));
  bool found = false;

  for(ast_t* child = ast_child(super); child != NULL;
    child = ast_sibling(child))
  {
    if(!is_bare_cap_set(child))
      continue;

    capset_t extra = have & ~capset_of(type_cap(child), type_eph(child));

    if(extra == 0)
      continue;

    char names[64];
    size_t len = 0;
    names[0] = '\0';

    cap_member_t members[CAP_MEMBERS_MAX];
    int count = capset_members(extra, members);

    for(int i = 0; i < count; i++)
      len += (size_t)snprintf(names + len, sizeof(names) - len, "%s%s%s",
        (len > 0) ? " or " : "", cap_print(members[i].cap),
        cap_print(members[i].eph));

    ast_error_frame(errorf, sub, "%s can be %s, and %s%s doesn't allow that",
      ast_print_type(sub, opt->strtab), names, cap_print(type_cap(child)),
      cap_print(type_eph(child)));
    found = true;
  }

  return found;
}

static bool is_sub_cap_and_eph(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  (void)opt;

  token_id sub_cap = type_cap(sub);
  token_id sub_eph = type_eph(sub);
  token_id super_cap = type_cap(super);
  token_id super_eph = type_eph(super);

  switch(check_cap)
  {
    case CHECK_CAP_IGNORE:
      return true;

    case CHECK_CAP_SUB:
    {
      if(cap_fits(sub_cap, sub_eph, super_cap, super_eph))
        return true;

      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: %s%s is not a subcap of %s%s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          cap_print(sub_cap), cap_print(sub_eph),
          cap_print(super_cap), cap_print(super_eph));

        const char* generic = NULL;
        switch(super_cap)
        {
          case TK_CAP_READ:  generic = "ref, val, box"; break;
          case TK_CAP_SEND:  generic = "iso, val, tag"; break;
          case TK_CAP_SHARE: generic = "val, tag"; break;
          case TK_CAP_ANY:   generic = "iso, trn, ref, val, box, tag"; break;
          case TK_CAP_SEND_STAR: generic = "iso^, iso, val, tag"; break;
          case TK_CAP_ANY_STAR:
            generic = "iso^, trn^, iso, trn, ref, val, box, tag";
            break;
          default: break;
        }

        if(generic != NULL)
          ast_error_frame(errorf, type_cap_pos(sub),
            "%s is a generic capability standing for {%s}; a capability is a "
            "subcap of it only if it is a subcap of every one of those",
            cap_print(super_cap), generic);
      }

      return false;
    }

    case CHECK_CAP_EQ:
    {
      if(is_cap_sub_cap_constraint(sub_cap, sub_eph, super_cap, super_eph))
        return true;

      cap_not_in_constraint_frame(sub, super, errorf, opt);
      return false;
    }

    case CHECK_CAP_BOUND:
    {
      if(cap_fits_bound(sub_cap, sub_eph, super_cap, super_eph))
        return true;

      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: %s%s is not a subcap of %s%s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          cap_print(sub_cap), cap_print(sub_eph),
          cap_print(super_cap), cap_print(super_eph));
      }

      return false;
    }
  }

  pony_assert(0);
  return false;
}

// Which run of a check is in progress (see run_whole_check).
static __pony_thread_local check_run_t current_run = CHECK_RUN_FIRST;

// Whether a check has only the short run (see is_eqtype_short).
static __pony_thread_local bool short_checks = false;

// How deep the check in progress is: 1 for each call of is_part_sub_part, and
// METHODS_DEPTH more for each two types whose methods it compares, because that
// takes more of the C stack. Another value would change where the guard stops,
// and with it which programs compile. In a debug build, a depth of 500 has to
// fit in 1 MB, the default size of a thread's stack on Windows, because a Pony
// program that uses libponyc can check types on such a thread (see
// SUBTYPE_DEPTH_LIMIT). An isolated check goes on counting, because it's on the
// same stack. The guard adds how deep the types nest, because copying a type
// takes a call for each level.
#define METHODS_DEPTH 2
static __pony_thread_local size_t check_depth = 0;

// A check with more parts than this uses the cache at any depth, for the pairs
// that aren't put on the assumption stack (see is_part_sub_part). Type
// parameters that name each other can lead to exponentially many of those
// parts. Most checks are far shorter, and the cache would only slow them down.
#define CACHE_AFTER_PARTS 256

// How many parts the current run has checked.
static __pony_thread_local size_t run_parts = 0;

// For the errors of a finite check (see finite_check_explain).
typedef struct finite_explain_t
{
  // How many pairs failed before the pair whose reasons are being added.
  // SIZE_MAX for the types that the check started with.
  size_t no_before;
  // Whether the next pair that failed gets its reasons too, and not only one
  // line.
  bool next;
  // Whether the search for the reasons is over, because of a limit.
  bool stopped;
} finite_explain_t;

static size_t copied_param_hash(ast_t* param)
{
  return ponyint_hash_ptr(param);
}

static bool copied_param_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

DECLARE_HASHMAP(copied_params, copied_params_t, ast_t);
DEFINE_HASHMAP(copied_params, copied_params_t, ast_t, copied_param_hash,
  copied_param_cmp, NULL);

// The state of a finite check (see run_finite_check).
typedef struct finite_check_t
{
  pair_table_t* pairs;
  // The pair that is being checked.
  size_t pair;
  // The check gives up if it gets to a type with more nodes than this.
  size_t type_limit;
  // The copies of type parameters in the generic methods that it compared, and
  // how many nodes they have. The program keeps the copies. A copy also counts
  // if the program had it before the check, so the limit doesn't depend on
  // which checks came before.
  copied_params_t copied_params;
  size_t copied_nodes;
  // The work count at which the check has to end.
  size_t work_end;
  // Whether a check from outside_check_begin stopped since the check of the
  // pair started.
  bool outside_stopped;
  // Whether the whole check has no answer.
  bool gave_up;
  // Set while the check adds its errors. finite_check_more sets it to NULL for
  // the checks that it makes.
  finite_explain_t* explain;
} finite_check_t;

// The number of the pair that a finite check started with.
#define FINITE_ROOT 0

typedef enum
{
  FINITE_NO_ANSWER,
  FINITE_NO,
  FINITE_YES
} finite_answer_t;

// NULL if the check in progress isn't a part of a finite check.
static __pony_thread_local finite_check_t* finite_check = NULL;

// Whether the checks on this thread can be finite checks. See
// subtype_limit_work and subtype_lasting_begin.
static __pony_thread_local bool finite_allowed = true;

// See subtype_finite_answers.
static __pony_thread_local size_t finite_answers = 0;

// The guard stops counted so far.
typedef struct
{
  size_t expansive;
  size_t non_monotone;
  size_t search;
  bool poisoned;
} stops_t;

static stops_t stops_now(void)
{
  stops_t stops = {expansive_guard_stops, non_monotone_guard_stops,
    search_guard_stops, subtype_cache_subtree_poisoned_get()};
  return stops;
}

static bool stopped_since(stops_t before)
{
  return (expansive_guard_stops != before.expansive) ||
    (non_monotone_guard_stops != before.non_monotone);
}

static bool search_stopped_since(stops_t before)
{
  return (expansive_guard_stops != before.expansive) ||
    (search_guard_stops != before.search);
}

static void stops_restore(stops_t stops)
{
  expansive_guard_stops = stops.expansive;
  non_monotone_guard_stops = stops.non_monotone;
  search_guard_stops = stops.search;
  subtype_cache_subtree_poisoned_set(stops.poisoned);
}

// Merge stops from a disjunction of two failed branches where `after` is the
// first branch's stops and the current counters are the second branch's stops
// (both measured relative to `before`). Preserves SEARCH > EXP > REF > NO.
static void stops_merge_disjunction(stops_t before, stops_t after)
{
  if(search_guard_stops != before.search)
    return;

  if(after.search != before.search)
  {
    stops_restore(after);
    return;
  }

  if(expansive_guard_stops != before.expansive)
    return;

  if(after.expansive != before.expansive)
  {
    stops_restore(after);
    return;
  }

  if(!stopped_since(before))
    stops_restore(after);
}

// A check whose parts all have to hold. A part without an answer doesn't end
// the check, because a later part can definitely fail, and then the check
// definitely fails. The short run of a check (see run_whole_check) ends at the
// first part that fails.
typedef struct
{
  stops_t start;
  stops_t last;
  bool ok;
  bool ref_only;
} parts_check_t;

static parts_check_t parts_check_start(void)
{
  stops_t stops = stops_now();
  parts_check_t check = {stops, stops, true, false};
  return check;
}

// Adds the result of the part that was checked since the last call, or since
// the start. Returns false if the check ends here: the part definitely failed,
// or it failed without an answer in the short run. After that, a caller can
// still check parts that never stop, for their errors.
static bool parts_check_add(parts_check_t* check, bool ok)
{
  bool stopped = stopped_since(check->last);
  bool search = search_stopped_since(check->last);

  if(!ok)
  {
    check->ok = false;

    if(!stopped)
    {
      stops_restore(check->start);
      check->last = check->start;
      check->ref_only = false;
      return false;
    }

    if(!search || check->ref_only)
    {
      check->ref_only = true;
      stops_restore(check->start);
      subtype_record_refutation_stop();
    }

    if(current_run == CHECK_RUN_SHORT)
    {
      check->last = stops_now();
      return false;
    }
  }
  else if(check->ref_only && search)
  {
    stops_restore(check->start);
    subtype_record_refutation_stop();
  }

  check->last = stops_now();
  return true;
}

// Say why `a` and `b`, two types that aren't statically equivalent, aren't the
// same.
static void explain_different_types(ast_t* a, ast_t* b,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(is_x_eq_x(a, b, CHECK_CAP_SUB, errorf, opt))
  {
    ast_error_frame(errorf, a,
      "the capabilities in %s and %s aren't the same, though each is a subtype "
      "of the other",
      ast_print_type(a, opt->strtab), ast_print_type(b, opt->strtab));
    return;
  }

  viewpoint_alias_target_note(errorf, a, b, opt);
  viewpoint_alias_target_note(errorf, b, a, opt);
}

// Whether the type arguments of two uses of one definition are equal. This
// always compares each ^. If a method of an argument has a ^ that the method of
// the other one doesn't have, different iftype guards can hold, and then the
// two uses have different methods.
static bool is_eq_typeargs(ast_t* a, ast_t* b, errorframe_t* errorf,
  pass_opt_t* opt)
{
  pony_assert(ast_id(a) == TK_NOMINAL);
  pony_assert(ast_id(b) == TK_NOMINAL);

  // Check typeargs are the same.
  ast_t* a_arg = ast_child(ast_childidx(a, 2));
  ast_t* b_arg = ast_child(ast_childidx(b, 2));
  bool ret = true;
  bool any_definite_fail = false;
  bool any_ref_only_fail = false;
  stops_t saved = stops_now();
  bool saved_ignore = set_ignore_eph(false);

  while((a_arg != NULL) && (b_arg != NULL))
  {
    stops_t elem = stops_now();

    if(!is_x_eq_x(a_arg, b_arg, CHECK_CAP_EQ, NULL, opt))
    {
      ret = false;

      if(errorf != NULL)
        explain_different_types(a_arg, b_arg, errorf, opt);

      if(!stopped_since(elem))
        any_definite_fail = true;
      else if(!search_stopped_since(elem))
        any_ref_only_fail = true;
    }

    a_arg = ast_sibling(a_arg);
    b_arg = ast_sibling(b_arg);
  }

  set_ignore_eph(saved_ignore);

  // Make sure we had the same number of typeargs.
  bool count_mismatch = (a_arg != NULL) || (b_arg != NULL);

  if(count_mismatch)
  {
    ret = false;
    any_definite_fail = true;
  }

  if(any_definite_fail)
  {
    stops_restore(saved);
  }
  else if(any_ref_only_fail)
  {
    stops_restore(saved);
    subtype_record_refutation_stop();
  }

  if(!ret && !count_mismatch && (errorf != NULL))
  {
    ast_error_frame(errorf, a,
      "%s has different type arguments than %s (the type arguments must be equivalent, not covariant nor contravariant)",
      ast_print_type(a, opt->strtab), ast_print_type(b, opt->strtab));
    ast_error_frame(errorf, a,
      "this might be possible if either %s or %s were an interface rather than a concrete type",
      ast_print_type(a, opt->strtab), ast_print_type(b, opt->strtab));
  }

  if(count_mismatch && (errorf != NULL))
  {
    ast_error_frame(errorf, a,
      "%s has a different number of type arguments than %s",
      ast_print_type(a, opt->strtab), ast_print_type(b, opt->strtab));
  }

  return ret;
}

// The work the checks have done on this thread while counting was on; see
// subtype_work_count and subtype_count_work.
static __pony_thread_local size_t work_count = 0;
static __pony_thread_local bool counting_work = false;

// The work count at which the checks stop. subtype_limit_work and
// finite_check_pair set it.
static __pony_thread_local size_t work_end = SIZE_MAX;

// Reifying a type or a method, unfolding an alias, or applying a capability to
// a type parameter's constraint builds a tree in time proportional to its size,
// and the tree can be far larger than the types the check started from: a chain
// of traits that each provide the next with a type argument that doubles builds
// trees that double at each step. So the work count adds the nodes of each tree
// that the code in this file builds this way, and the code in this file calls
// reify, reify_method_def, typealias_unfold and typealias_unfold_nested only
// through count_built, count_unfolded and the counted versions below.
static ast_t* count_built(ast_t* tree)
{
  if(counting_work && (tree != NULL))
    work_count += ast_nodecount(tree);

  return tree;
}

// Under a limit, typealias.c counts each alias that it unfolds.
static ast_t* count_unfolded(ast_t* unfolded)
{
  return (work_end == SIZE_MAX) ? count_built(unfolded) : unfolded;
}

static ast_t* counted_reify(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  return count_built(reify(ast, typeparams, typeargs, opt, true));
}

// Count the type parameters of a reified method, if the check didn't have the
// same copies before. reify.c makes the copies for a method together, so the
// first one is enough to tell.
static PONY_NOINLINE void count_copies(finite_check_t* check, ast_t* typeparams)
{
  if(ast_id(typeparams) != TK_TYPEPARAMS)
    return;

  ast_t* copy = (ast_t*)ast_data(ast_child(typeparams));
  size_t index = HASHMAP_UNKNOWN;

  if((copy == NULL) ||
    (copied_params_get(&check->copied_params, copy, &index) != NULL))
    return;

  copied_params_putindex(&check->copied_params, copy, index);
  check->copied_nodes += ast_nodecount(typeparams);
}

static ast_t* counted_reify_method_def(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs, ast_t* other, pass_opt_t* opt)
{
  ast_t* method = count_built(reify_method_def_apart(ast, typeparams, typeargs,
    other, opt));

  if(finite_check != NULL)
    count_copies(finite_check, ast_childidx(method, 2));

  return method;
}

// The unfolds that the check in progress has made of alias references without
// type parameters. A chain of aliases of redundant unions has as many members
// as the chain is long, and comparing two of those unfolds each alias again for
// every pair of members. A reference with a type parameter isn't kept, because
// its unfold can depend on the constraint, and a check can free the type
// parameter and make another one at the same address.
// The unfolds are nested, because the check records its answers for pairs of
// aliases. A flat type would give it many more pairs of members to compare. A
// walk without a record needs the flat type: see typealias_unfold_nested.
typedef struct unfolds_t
{
  alias_memo_t* memo;
  astlist_t* types;
} unfolds_t;

static __pony_thread_local unfolds_t check_unfolds = {NULL, NULL};

// How many checks are in progress: one, and any that run inside it as checks of
// their own.
static __pony_thread_local size_t check_unfold_users = 0;

static ast_t* counted_unfold(ast_t* type)
{
  if((check_unfold_users == 0) || type_has_typeparamref(type))
    return count_unfolded(typealias_unfold_nested(type));

  const void* known = NULL;

  if(!alias_memo_get(check_unfolds.memo, type, &known))
  {
    ast_t* unfolded = count_unfolded(typealias_unfold_nested(type));

    if(unfolded == NULL)
      return NULL;

    check_unfolds.types = astlist_push(check_unfolds.types, unfolded);
    alias_memo_add(&check_unfolds.memo, type, unfolded);
    known = unfolded;
  }

  return ast_dup((ast_t*)known);
}

// Free the unfolds, and go on with the ones in `next`.
static void check_unfolds_replace(unfolds_t next)
{
  for(astlist_t* m = check_unfolds.types; m != NULL; m = astlist_next(m))
    ast_free_unattached(astlist_data(m));

  astlist_free(check_unfolds.types);
  alias_memo_free(check_unfolds.memo);
  check_unfolds = next;
}

// The end of a check. The last one frees the unfolds.
static void check_unfolds_done()
{
  if(--check_unfold_users == 0)
    check_unfolds_replace((unfolds_t){NULL, NULL});
}

// Reported at the declaration of a type parameter that isn't constructable.
static const char why_not_constructable[] =
  "this type parameter's constraint isn't constructable: it must be one "
  "concrete type, an interface or trait with a constructor, a type parameter "
  "with such a constraint, or an intersection with one of these; a union "
  "doesn't count, and neither does narrowing";

// Whether the method `sub` can take every type argument that the super method
// takes for `super_typeparam`, one of `super_typeparams`: a caller that sees
// only the super method can use any of them. It can't if `sub_typeparam` needs
// a concrete type argument and `super_typeparam` doesn't.
static bool is_typeparam_constructable_sub(ast_t* sub, ast_t* sub_typeparam,
  ast_t* super_typeparam, ast_t* super_typeparams, errorframe_t* errorf,
  pass_opt_t* opt)
{
  if(typeparam_constructable_agrees(sub_typeparam, super_typeparam,
    ast_childidx(super_typeparam, 1), super_typeparams, opt))
    return true;

  if(errorf != NULL)
  {
    const char* name = ast_name(ast_child(sub_typeparam));
    const char* needs = ast_print_type(
      typeparam_written_constraint(sub_typeparam), opt->strtab);

    if(is_constructable(sub_typeparam))
    {
      ast_error_frame(errorf, sub,
        "type parameter %s needs a concrete type argument, because its "
        "constraint, %s, is constructable, but the supertype's method doesn't "
        "need one for this type parameter", name, needs);
      ast_error_frame(errorf, typeparam_root(super_typeparam), "%s",
        why_not_constructable);
    } else {
      ast_t* actual = ast_childidx(sub_typeparam, 1);
      const char* actual_str =
        ((actual != NULL) && (ast_id(actual) != TK_NONE)) ?
        ast_print_type(actual, opt->strtab) : needs;
      ast_error_frame(errorf, sub,
        "type parameter %s needs a concrete type argument, because its "
        "constraint, %s, admits only a concrete type argument, but the "
        "supertype's method doesn't need one for this type parameter",
        name, actual_str);
      ast_error_frame(errorf, typeparam_root(super_typeparam),
        "this type parameter's constraint doesn't guarantee a concrete type "
        "argument");
    }
  }

  return false;
}

// The body of is_subtype. A call of is_subtype itself takes another stack frame
// for each type in a chain.
static PONY_FORCEINLINE bool is_subtype_inline(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  bool ok = is_x_sub_x(sub, super, CHECK_CAP_SUB, errorf, opt);

  if(!ok)
    viewpoint_alias_target_note(errorf, sub, super, opt);

  return ok;
}

// A parameter type or a result type for an exact comparison of two signatures.
// Usually that's the type itself. With ignore_eph, a `^` makes no difference
// outside of type arguments, but CHECK_CAP_EQ still compares it. So then this
// gives the types of both signatures a `^`. NULL if the type can't have one.
// The caller has to call ast_free_unattached.
static ast_t* exact_signature_type(ast_t* type, pass_opt_t* opt)
{
  return ignore_eph ? consume_type(type, TK_NONE, true, NULL, opt) :
    type;
}

// One direction of an exact comparison of two types from exact_signature_type.
// The error frames of CHECK_CAP_EQ name a constraint, and a signature has none.
static bool is_exact_sub(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  stops_t before = stops_now();
  bool ok = is_x_sub_x(sub, super, CHECK_CAP_EQ, NULL, opt);

  if(!ok && (errorf != NULL))
  {
    bool definite = !stopped_since(before);
    stops_t after = stops_now();
    explain_different_types(sub, super, errorf, opt);

    // Only the comparison without capabilities has no answer, so the frames so
    // far don't have the reason.
    if(definite && stopped_since(after))
    {
      ast_error_frame(errorf, sub,
        "the capabilities in %s and %s aren't the same",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    stops_restore(after);
  }

  return ok;
}

// A type is a subtype of itself. But two signatures or type arguments that have
// the union whose tuples are being joined now aren't known yet.
static bool type_fits_itself(ast_t* type)
{
  if(!type_has_running_join(type))
    return true;

  subtype_record_join_stop();
  return false;
}

// Whether `sub`, the type of a result, is a subtype of `super`. With `exact`,
// this is one direction of whether they are statically equivalent. A type is a
// subtype of itself, and a check of that can compare the methods of recursive
// interfaces.
static bool is_result_subtype(ast_t* sub, ast_t* super, bool exact,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(type_same_tree(sub, super))
    return type_fits_itself(sub);

  if(!exact)
    return is_subtype_inline(sub, super, errorf, opt);

  ast_t* a = exact_signature_type(sub, opt);
  ast_t* b = exact_signature_type(super, opt);
  bool ok = (a != NULL) && (b != NULL) && is_exact_sub(a, b, errorf, opt);
  ast_free_unattached(a);
  ast_free_unattached(b);
  return ok;
}

static bool receiver_fits(ast_t* sub, ast_t* super)
{
  token_id sub_cap = ast_id(ast_child(sub));
  token_id super_cap = ast_id(ast_child(super));

  // Covariant receiver.
  if(ast_id(sub) == TK_NEW)
    return cap_fits(sub_cap, TK_NONE, super_cap, TK_NONE);

  pony_assert((sub_cap == TK_AT) == (super_cap == TK_AT));

  // Contravariant receiver. A bare method has none.
  return (sub_cap == TK_AT) ||
    cap_fits(super_cap, TK_NONE, sub_cap, TK_NONE);
}

bool method_receiver_compatible(ast_t* sub, ast_t* super)
{
  bool saved = set_ignore_eph(false);
  bool ok = receiver_fits(sub, super);
  set_ignore_eph(saved);
  return ok;
}

// check_fun_result, check_fun_constraints and check_fun_params compare one part
// of two signatures each. They return false if the comparison has failed and
// ends there, whatever `check` says. Otherwise, the result so far is in
// `check`. A check that goes deeper from one of them doesn't need the stack
// that the other two take.
//
// This one also compares the receivers. method_pair_fails_for_typeargs checks
// results with the same rule (including bare exactness).
static PONY_NOINLINE bool check_fun_result(ast_t* sub, ast_t* super,
  bool exact, parts_check_t* check, errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* sub_result = ast_childidx(sub, 4);
  ast_t* super_result = ast_childidx(super, 4);

  switch(ast_id(sub))
  {
    case TK_NEW:
    {
      if(!receiver_fits(sub, super))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s constructor is not a subtype of %s constructor",
            ast_print_type(ast_child(sub), opt->strtab),
            ast_print_type(ast_child(super), opt->strtab));
        }

        return false;
      }

      // Covariant result. See the coupling note on the TK_FUN/TK_BE
      // covariant-result branch below about divergence on recursive
      // generic interfaces and the divergence guard.
      if(!is_result_subtype(sub_result, super_result, exact, errorf, opt))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "constructor result %s is not a subtype of %s",
            ast_print_type(sub_result, opt->strtab),
            ast_print_type(super_result, opt->strtab));
        }

        if(!parts_check_add(check, false))
          return false;
      }
      break;
    }

    case TK_FUN:
    case TK_BE:
    {
      if(!receiver_fits(sub, super))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s method is not a subtype of %s method",
            ast_print_type(ast_child(sub), opt->strtab),
            ast_print_type(ast_child(super), opt->strtab));
        }

        return false;
      }

      // Covariant result.
      // NOTE: is_reified_fun_sub_fun leads to subtype checks at
      // four sites — the TK_NEW covariant result above, this
      // TK_FUN/TK_BE covariant result, the contravariant type parameter
      // constraints in check_fun_constraints, and the contravariant parameter
      // types in check_fun_params.
      // Any of these can produce chains of growing types on
      // structurally-recursive generic interfaces (e.g. an interface
      // method whose return type, parameter type, or type-parameter
      // constraint references the same interface with strictly larger
      // type arguments). Termination relies on the recursion-divergence
      // guard. If you change how any of these four
      // recursions work, revisit guard_stops_pair. See ponylang/ponyc#1216.
      if(!is_result_subtype(sub_result, super_result, exact, errorf, opt))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub, exact ?
            "the result types %s and %s aren't the same" :
            "method result %s is not a subtype of %s",
            ast_print_type(sub_result, opt->strtab),
            ast_print_type(super_result, opt->strtab));
        }

        if(!parts_check_add(check, false))
          return false;
      }
      break;
    }

    default: {}
  }

  return true;
}

// `check_concrete` is whether to check which type parameters need a concrete
// type argument.
static PONY_NOINLINE bool check_fun_constraints(ast_t* sub, ast_t* orig_sub,
  ast_t* super, bool check_concrete, parts_check_t* check,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // Contravariant type parameter constraints.
  ast_t* sub_typeparam = ast_child(ast_childidx(sub, 2));
  ast_t* orig_sub_typeparam = ast_child(ast_childidx(orig_sub, 2));
  ast_t* super_typeparams = ast_childidx(super, 2);
  ast_t* super_typeparam = ast_child(super_typeparams);

  while((sub_typeparam != NULL) && (super_typeparam != NULL))
  {
    ast_t* sub_constraint = ast_childidx(sub_typeparam, 1);
    ast_t* super_constraint = ast_childidx(super_typeparam, 1);

    // A constraint that is the type parameter itself stands for no constraint,
    // or for #any. That's any type argument except an iso^ or a trn^.
    bool any = is_own_constraint(sub_constraint, sub_typeparam) ||
      is_own_constraint(sub_constraint, super_typeparam);

    // Contravariant recursion. See the coupling note on the TK_FUN/TK_BE
    // covariant-result branch of check_fun_result about divergence on recursive
    // generic interfaces and the divergence guard.
    if(any ? ((typeparam_capset(super_typeparam) & ~CAPSET_ANY) != 0) :
      !(type_same_tree(super_constraint, sub_constraint) ?
      type_fits_itself(sub_constraint) :
      is_x_sub_x(super_constraint, sub_constraint, CHECK_CAP_EQ, errorf, opt)))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "type parameter constraint %s is not a supertype of %s",
          any ? "#any" : ast_print_type(sub_constraint, opt->strtab),
          ast_print_type(super_constraint, opt->strtab));
      }

      if(!parts_check_add(check, false))
        return false;
    }

    if(check_concrete && !parts_check_add(check,
      is_typeparam_constructable_sub(sub,
        (orig_sub_typeparam != NULL) ? orig_sub_typeparam : sub_typeparam,
        super_typeparam, super_typeparams, errorf, opt)))
      return false;

    sub_typeparam = ast_sibling(sub_typeparam);
    if(orig_sub_typeparam != NULL)
      orig_sub_typeparam = ast_sibling(orig_sub_typeparam);
    super_typeparam = ast_sibling(super_typeparam);
  }

  return true;
}

static PONY_NOINLINE bool check_fun_params(ast_t* sub, ast_t* super,
  bool exact, parts_check_t* check, errorframe_t* errorf, pass_opt_t* opt)
{
  // Contravariant parameters, unless `exact`. takes_written_types in
  // expr/lambda.c uses the same rule for the types that a lambda can have. A
  // change here needs the same change there, or the inference of a lambda can
  // wrongly rule out a type.
  ast_t* sub_param = ast_child(ast_childidx(sub, 3));
  ast_t* super_param = ast_child(ast_childidx(super, 3));

  while((sub_param != NULL) && (super_param != NULL))
  {
    ast_t* sub_type = ast_childidx(sub_param, 1);
    ast_t* super_type = ast_childidx(super_param, 1);

    if(exact)
    {
      sub_type = exact_signature_type(sub_type, opt);
      super_type = exact_signature_type(super_type, opt);
    } else {
      // observational: must pass K^ to argument of type K
      sub_type = consume_type(sub_type, TK_NONE, false, NULL, opt);
      super_type = consume_type(super_type, TK_NONE, false, NULL, opt);
    }

    if (sub_type == NULL || super_type == NULL)
    {
      // invalid function types
      ast_free_unattached(sub_type);
      ast_free_unattached(super_type);
      parts_check_add(check, false);
      return false;
    }

    // Contravariant: the super type must be a subtype of the sub type.
    // See the coupling note on the TK_FUN/TK_BE covariant-result branch of
    // check_fun_result about divergence on recursive generic interfaces and the
    // divergence guard.
    // consume_type opens a recursive alias with an `iso`, so type_fits_itself
    // needs the types as they're written.
    if(!(type_same_tree(super_type, sub_type) ?
      (type_fits_itself(ast_childidx(sub_param, 1)) &&
      type_fits_itself(ast_childidx(super_param, 1))) :
      exact ? is_exact_sub(super_type, sub_type, errorf, opt) :
        is_x_sub_x(super_type, sub_type, CHECK_CAP_SUB, errorf, opt)))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub, exact ?
          "the parameter types %s and %s aren't the same" :
          "parameter %s is not a supertype of %s",
          ast_print_type(sub_type, opt->strtab),
          ast_print_type(super_type, opt->strtab));
      }

      if(!parts_check_add(check, false))
      {
        ast_free_unattached(sub_type);
        ast_free_unattached(super_type);
        return false;
      }
    }

    ast_free_unattached(sub_type);
    ast_free_unattached(super_type);

    sub_param = ast_sibling(sub_param);
    super_param = ast_sibling(super_param);
  }

  return true;
}

// `check_concrete` is false when it doesn't matter that `sub` needs a concrete
// type argument where `super` doesn't. group_pair_fails_for_typeargs checks
// `?`, `noalloc`, and structural requirements with the same rules.
// signature_fails_without_methods compares the same parts in the same order.
// If it doesn't, an error can end at a method and give no reason.
static bool is_reified_fun_sub_fun(ast_t* sub, ast_t* orig_sub, ast_t* super,
  bool check_concrete, bool exact, errorframe_t* errorf, pass_opt_t* opt)
{
  parts_check_t check = parts_check_start();

  if(!check_fun_result(sub, super, exact, &check, errorf, opt) ||
    !check_fun_constraints(sub, orig_sub, super, check_concrete, &check,
      errorf, opt) ||
    !check_fun_params(sub, super, exact, &check, errorf, opt))
    return false;

  // Covariant throws. type/overlap.c's method_shape_ok gives NO by this rule,
  // class_method_matches_iface_header checks the same rule (plus receiver
  // capability), and is_as_partial in expr/lambda.c uses it for the types that
  // a lambda can have. A change here needs the same change there, or
  // could_overlap, classify_class_antecedent_caps and the inference of a lambda
  // can wrongly rule out a valid subtype.
  if((ast_id(ast_childidx(sub, 6)) == TK_QUESTION) &&
    (ast_id(ast_childidx(super, 6)) != TK_QUESTION))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "a partial function is not a subtype of a total function");
    }

    parts_check_add(&check, false);
    return false;
  }

  // Covariant noalloc.
  if(ast_has_annotation(super, "noalloc", opt->strtab) &&
    !ast_has_annotation(sub, "noalloc", opt->strtab))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "a method that implements a 'noalloc' method must also be 'noalloc'");
    }

    parts_check_add(&check, false);
    return false;
  }

  if(check.ok && typeparam_note_method_match(orig_sub, super, opt))
  {
    subtype_record_guard_stop();
    return false;
  }

  return check.ok;
}

bool method_always_fits(ast_t* method)
{
  for(ast_t* tp = ast_child(ast_childidx(method, 2)); tp != NULL;
    tp = ast_sibling(tp))
  {
    ast_t* constraint = ast_childidx(tp, 1);

    if((ast_id(constraint) == TK_NONE) || is_own_constraint(constraint, tp))
      continue;

    if(ast_id(constraint) != TK_NOMINAL)
      return false;

    ast_t* def = (ast_t*)ast_data(constraint);

    if(((def == NULL) ? !is_bare_cap_set(constraint) :
      (ast_id(def) == TK_STRUCT)) ||
      is_bare_nominal(constraint) || (type_cap(constraint) == TK_NONE))
      return false;
  }

  return true;
}

// Whether some type arguments fit the type parameters of `method`. Without any,
// nothing can call it.
static fits_t method_fits(ast_t* method, pass_opt_t* opt)
{
  if(method_always_fits(method))
    return FITS_SOME;

  fits_t result = FITS_SOME;
  unfold_scope_begin();

  for(ast_t* tp = ast_child(ast_childidx(method, 2));
    (tp != NULL) && (result != FITS_NONE); tp = ast_sibling(tp))
  {
    ast_t* constraint = ast_childidx(tp, 1);

    if((ast_id(constraint) == TK_NONE) || is_own_constraint(constraint, tp))
      continue;

    ast_t* isect = ast_from(constraint, TK_ISECTTYPE);
    ast_append(isect, ast_dup(constraint));
    fits_walk_t walk = {NULL, 0};
    fits_t fits = constraint_fits(isect, BOUNDS_UNTRIED, false, &walk, opt);
    ast_free_unattached(isect);

    result = fits_combine(result, fits);
  }

  unfold_scope_end();
  return result;
}

// Reify a method with the type parameters of another method that has the same
// number of type parameters, so that the two can be compared. Returns the
// method itself when the other method has no type parameters. If `guarded` is
// not NULL, it's the method whose guard narrows the type parameters of `super`,
// and the result names those without that guard's narrowings. Narrowings can't
// be stripped from the result instead: an `A!` has no `!` left once a `tag`
// takes the place of A.
static ast_t* reify_with_super_typeparams(ast_t* sub, ast_t* super,
  ast_t* guarded, pass_opt_t* opt)
{
  ast_t* sub_typeparams = ast_childidx(sub, 2);
  ast_t* super_typeparams = ast_childidx(super, 2);

  if(ast_id(super_typeparams) == TK_NONE)
    return sub;

  pony_assert(ast_childcount(sub_typeparams) ==
    ast_childcount(super_typeparams));

  ast_t* typeargs = typeargs_naming_typeparams(super_typeparams);
  guard_strip_method_narrowings(typeargs, guarded);
  ast_t* r_sub = counted_reify_method_def(sub, sub_typeparams, typeargs, NULL,
    opt);
  ast_free_unattached(typeargs);
  return r_sub;
}

default_kind_t param_default_kind(ast_t* param)
{
  ast_t* def_arg = ast_childidx(param, 2);

  if(ast_id(def_arg) == TK_NONE)
    return DEFAULT_NONE;

  return (ast_id(ast_child(def_arg)) == TK_LOCATION) ? DEFAULT_LOC :
    DEFAULT_CALLEE;
}

bool method_arity_compatible(ast_t* sub, ast_t* super, errorframe_t* errorf)
{
  ast_t* sub_params = ast_childidx(sub, 3);
  ast_t* super_params = ast_childidx(super, 3);
  size_t sub_count = ast_childcount(sub_params);
  size_t super_count = ast_childcount(super_params);

  if(sub_count == super_count)
    return true;

  if((sub_count < super_count) || (ast_id(ast_child(sub)) == TK_AT) ||
    (ast_id(ast_child(super)) == TK_AT))
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub,
        "methods have a different number of parameters");

    return false;
  }

  for(ast_t* p = ast_childidx(sub_params, super_count); p != NULL;
    p = ast_sibling(p))
  {
    default_kind_t kind = param_default_kind(p);

    if(kind == DEFAULT_CALLEE)
      continue;

    if(errorf != NULL)
    {
      ast_error_frame(errorf, p, "parameter %s needs a default argument%s",
        ast_nice_name(ast_child(p)),
        (kind == DEFAULT_LOC) ? " other than __loc" : "");
      ast_error_frame(errorf, super, "this method doesn't have the parameter");
    }

    return false;
  }

  return true;
}

bool method_shape_compatible(ast_t* sub, ast_t* super, bool check_arity,
  errorframe_t* errorf)
{
  token_id tsub = ast_id(sub);
  token_id tsuper = ast_id(super);

  switch(tsub)
  {
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      break;

    default:
      pony_assert(0);
      return false;
  }

  switch(tsuper)
  {
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      break;

    default:
      pony_assert(0);
      return false;
  }

  AST_GET_CHILDREN(sub, sub_cap, sub_id, sub_typeparams, sub_params);
  AST_GET_CHILDREN(super, super_cap, super_id, super_typeparams, super_params);

  // Must have the same name.
  if(ast_name(sub_id) != ast_name(super_id))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "method %s is not a subtype of method %s: they have different names",
        ast_name(sub_id), ast_name(super_id));
    }

    return false;
  }

  // A constructor can only be a subtype of a constructor.
  if(((tsub == TK_NEW) || (tsuper == TK_NEW)) && (tsub != tsuper))
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub,
        "only a constructor can be a subtype of a constructor");

    return false;
  }

  // Must have the same number of type parameters.
  if(ast_childcount(sub_typeparams) != ast_childcount(super_typeparams))
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub,
        "methods have a different number of type parameters");

    return false;
  }

  if(check_arity && !method_arity_compatible(sub, super, errorf))
    return false;

  bool sub_bare = ast_id(sub_cap) == TK_AT;
  bool super_bare = ast_id(super_cap) == TK_AT;

  if(sub_bare != super_bare)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "method %s is not a subtype of method %s: their bareness differ",
        ast_name(sub_id), ast_name(super_id));
    }

    return false;
  }

  return true;
}

bool method_defaults_compatible(ast_t* sub, ast_t* super, errorframe_t* errorf)
{
  ast_t* sub_param = ast_child(ast_childidx(sub, 3));
  ast_t* super_param = ast_child(ast_childidx(super, 3));

  for(; (sub_param != NULL) && (super_param != NULL);
    sub_param = ast_sibling(sub_param), super_param = ast_sibling(super_param))
  {
    default_kind_t kind = param_default_kind(super_param);

    if((kind == DEFAULT_NONE) || (kind == param_default_kind(sub_param)))
      continue;

    if(errorf != NULL)
    {
      const char* name = ast_nice_name(ast_child(sub_param));
      const char* needed = (kind == DEFAULT_LOC) ? " __loc" :
        ((param_default_kind(sub_param) == DEFAULT_LOC) ?
        " other than __loc" : "");
      ast_error_frame(errorf, sub_param,
        "parameter %s needs a default argument%s", name, needed);
      ast_error_frame(errorf, super_param, "to match this parameter");
    }

    return false;
  }

  return true;
}

// Without `concrete`, `sub` can need a concrete type argument where `super`
// doesn't. Without `defaults`, default arguments don't matter. With `exact`,
// this is one direction of whether the parameter types and the result types are
// statically equivalent. They are if both directions succeed.
static bool is_fun_sub_fun(ast_t* sub, ast_t* super, bool concrete,
  bool defaults, bool exact, errorframe_t* errorf, pass_opt_t* opt)
{
  if(!method_shape_compatible(sub, super, true, errorf) ||
    (defaults && !method_defaults_compatible(sub, super, errorf)))
    return false;

  ast_t* r_sub = reify_with_super_typeparams(sub, super, NULL, opt);

  // The signature of `super` can have capabilities from before a type argument
  // changed a constraint. Reify gives both the ones that the constraints have.
  ast_t* r_super = reify_with_super_typeparams(super, super, NULL, opt);
  bool ok = is_reified_fun_sub_fun(r_sub, sub, r_super, concrete, exact,
    errorf, opt);

  if(r_sub != sub)
    ast_free_unattached(r_sub);

  if(r_super != super)
    ast_free_unattached(r_super);

  return ok;
}

static bool is_isect_sub_interface_members(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* missing_method, errorframe_t* errorf,
  pass_opt_t* opt);

static bool is_nominal_sub_structural_members(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt);

static bool is_isect_sub_interface(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* missing_method, errorframe_t* errorf,
  pass_opt_t* opt);

static bool is_nominal_sub_structural(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt);

// Whether settle_caps changes this node. A nominal type with one capability at
// the start and one at the end is the same type without the changes in between.
// A capability set isn't: each of its capabilities has its own result. A type
// parameter isn't either, because its capability isn't known.
static bool can_settle_cap(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) && !cap_series_empty(type) &&
    !is_cap_set(type_start_cap(type)) && !is_cap_set(type_cap(type));
}

static bool has_unsettled_caps(ast_t* type)
{
  if(can_settle_cap(type) || viewpoint_can_shorten_arrow(type))
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(has_unsettled_caps(child))
      return true;
  }

  return false;
}

// Replaces the capability changes that viewpoints recorded on the nominal types
// in `type` with the capability that they lead to, and a view of a view with
// one view. Without that, a type argument with a viewpoint in a recursive
// interface gets another change or view at each step, and no step is the same
// as an earlier one.
static void settle_caps(ast_t* type)
{
  if(can_settle_cap(type))
    type_replace_cap(type, type_cap(type));

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    settle_caps(child);

  while(viewpoint_can_shorten_arrow(type))
    viewpoint_shorten_arrow(type);
}

// `seen` has the type parameters whose constraints were looked at already.
static bool depends_on_this_binding_seen(ast_t* type, bool match_binding,
  bool is_enclosing, astlist_t** seen)
{
  if(ast_id(type) == TK_THISTYPE)
    return !match_binding ||
      ((ast_checkflag(type, AST_FLAG_ENCLOSING_THIS) != 0) == is_enclosing);

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    // Constraints can refer to each other.
    if((def == NULL) || (astlist_find(*seen, def) != NULL))
      return false;

    *seen = astlist_push(*seen, def);
    return depends_on_this_binding_seen(ast_childidx(def, 1), match_binding,
      is_enclosing, seen);
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(depends_on_this_binding_seen(child, match_binding, is_enclosing, seen))
      return true;
  }

  return false;
}

static bool depends_on_this_binding(ast_t* type, bool is_enclosing)
{
  astlist_t* seen = NULL;
  bool depends = depends_on_this_binding_seen(type, true, is_enclosing, &seen);
  astlist_free(seen);
  return depends;
}

// Whether `type` depends on the `this` of the method that it's written in: it
// has one, or a type parameter in it has one in its constraint.
static bool depends_on_this(ast_t* type)
{
  astlist_t* seen = NULL;
  bool depends = depends_on_this_binding_seen(type, false, false, &seen);
  astlist_free(seen);
  return depends;
}

// Makes each type parameter in `type` whose constraint depends on the selected
// `this` binding refer to a copy with `with` in its place, added to `store`.
// The copy is a narrowing of the original, so it's still the same parameter.
static void replace_this_in_constraints(ast_t* type, ast_t* store, ast_t* with,
  bool is_enclosing, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(!depends_on_this_binding(type, is_enclosing))
      return;

    ast_t* copy = ast_child(store);

    while((copy != NULL) && (ast_data(copy) != def))
      copy = ast_sibling(copy);

    if(copy == NULL)
    {
      ast_t* constraint = viewpoint_replacethis_binding(ast_childidx(def, 1),
        with, is_enclosing, true, opt);
      settle_caps(constraint);

      BUILD(param, def,
        NODE(TK_TYPEPARAM,
          TREE(ast_child(def))
          TREE(constraint)
          NONE));
      ast_setdata(param, def);
      copy = ast_append(store, param);
      replace_this_in_constraints(ast_childidx(copy, 1), store, with,
        is_enclosing, opt);
    }

    ast_setdata(type, copy);
    typeparam_set_cap(type);
    return;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    replace_this_in_constraints(child, store, with, is_enclosing, opt);
}

// `type` with `cap` in place of the selected `this` binding, also in the
// constraints of its type parameters. The changed type parameters are in
// `store`. They are temporary (see subtype_temp_typeparam_enter). The caller
// frees the result, and `store` after it.
static ast_t* with_this_cap(ast_t* type, token_id cap, bool is_enclosing,
  ast_t* store, pass_opt_t* opt)
{
  ast_t* with = ast_from(type, cap);
  ast_t* r_type = viewpoint_replacethis_binding(type, with, is_enclosing, true,
    opt);
  replace_this_in_constraints(r_type, store, with, is_enclosing, opt);
  ast_free_unattached(with);
  settle_caps(r_type);
  return r_type;
}

// A `this` in a type argument, an intersection member or the constraint of a
// type parameter binds to the receiver of the method where it's written, not to
// the receiver of the compared methods, so the two vary independently. Split
// one `this` binding at a time over ref, val and box.
//
// `missing_method` is NULL if `sub` is a nominal type, and otherwise it's for
// is_isect_sub_interface.
static bool is_sub_for_each_this_cap(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* missing_method, errorframe_t* errorf,
  pass_opt_t* opt)
{
  bool is_enclosing = depends_on_this_binding(sub, true) ||
    depends_on_this_binding(super, true);
  static const token_id caps[] = {TK_REF, TK_VAL, TK_BOX};
  parts_check_t check = parts_check_start();

  // As a check of its own, each capability's answer is kept, so that a
  // recursive interface doesn't need the same one again and again. A check of a
  // struct against an interface fails, and one against a trait compares no
  // methods.
  bool own_check = (missing_method == NULL) &&
    (ast_id((ast_t*)ast_data(super)) == TK_INTERFACE) &&
    (ast_id((ast_t*)ast_data(sub)) != TK_STRUCT);

  for(size_t i = 0; i < (sizeof(caps) / sizeof(token_id)); i++)
  {
    subtype_temp_typeparam_enter();
    ast_t* store = ast_from(sub, TK_TYPEPARAMS);
    ast_t* r_sub = with_this_cap(sub, caps[i], is_enclosing, store, opt);
    ast_t* r_super = with_this_cap(super, caps[i], is_enclosing, store, opt);
    bool ok;

    if(own_check)
      ok = check_x_sub_x(r_sub, r_super, CHECK_CAP_IGNORE, true, errorf, opt);
    else if(missing_method == NULL)
      ok = is_nominal_sub_structural(r_sub, r_super, errorf, opt);
    else
      ok = is_isect_sub_interface(r_sub, r_super, check_cap, missing_method,
        errorf, opt);

    subtype_temp_typeparam_leave();
    ast_free_unattached(r_sub);
    ast_free_unattached(r_super);
    ast_free_unattached(store);

    if(!ok)
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s when 'this' is %s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          lexer_print(caps[i]));
      }
    }

    if(!parts_check_add(&check, ok))
      return false;
  }

  return check.ok;
}

// Sets *missing_method when no member provides one of the interface's
// methods, and every member could be looked at; then no member on its own is
// a subtype either.
static bool is_isect_sub_interface(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* missing_method, errorframe_t* errorf,
  pass_opt_t* opt)
{
  if(depends_on_this(sub) || depends_on_this(super))
    return is_sub_for_each_this_cap(sub, super, check_cap, missing_method,
      errorf, opt);

  if(has_unsettled_caps(sub) || has_unsettled_caps(super))
  {
    ast_t* s_sub = ast_dup(sub);
    ast_t* s_super = ast_dup(super);
    settle_caps(s_sub);
    settle_caps(s_super);
    bool r = is_isect_sub_interface(s_sub, s_super, check_cap, missing_method,
      errorf, opt);
    ast_free_unattached(s_sub);
    ast_free_unattached(s_super);
    return r;
  }

  check_depth += METHODS_DEPTH;
  bool ok = is_isect_sub_interface_members(sub, super, check_cap,
    missing_method, errorf, opt);
  check_depth -= METHODS_DEPTH;
  return ok;
}

// is_nominal_sub_structural for two types of which settle_caps changes at least
// one.
static PONY_NOINLINE bool is_settled_sub_structural(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* s_sub = ast_dup(sub);
  ast_t* s_super = ast_dup(super);
  settle_caps(s_sub);
  settle_caps(s_super);
  bool r = is_nominal_sub_structural(s_sub, s_super, errorf, opt);
  ast_free_unattached(s_sub);
  ast_free_unattached(s_super);
  return r;
}

static bool is_nominal_sub_structural(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(depends_on_this(sub) || depends_on_this(super))
    return is_sub_for_each_this_cap(sub, super, CHECK_CAP_SUB, NULL, errorf,
      opt);

  if(has_unsettled_caps(sub) || has_unsettled_caps(super))
    return is_settled_sub_structural(sub, super, errorf, opt);

  check_depth += METHODS_DEPTH;
  bool ok = is_nominal_sub_structural_members(sub, super, errorf, opt);
  check_depth -= METHODS_DEPTH;
  return ok;
}

static bool is_x_sub_constraint_ignore_cap_rec(ast_t* sub, ast_t* constraint,
  astlist_t* visiting, alias_memo_t** seen, errorframe_t* errorf,
  pass_opt_t* opt);

static bool is_x_sub_isect_members(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool constraint_ignore_cap, astlist_t* visiting,
  alias_memo_t** seen, errorframe_t* errorf, pass_opt_t* opt)
{
  // T1 <: T2
  // T1 <: T3
  // ---
  // T1 <: (T2 & T3)
  bool ret = true;
  bool any_definite_fail = false;
  bool any_ref_only_fail = false;
  stops_t saved = stops_now();

  for(ast_t* child = ast_child(super);
    child != NULL;
    child = ast_sibling(child))
  {
    stops_t elem = stops_now();
    bool ok = constraint_ignore_cap ?
      is_x_sub_constraint_ignore_cap_rec(sub, child, visiting, seen,
        ret ? errorf : NULL, opt) :
      is_x_sub_x(sub, child, check_cap, ret ? errorf : NULL, opt);

    if(!ok)
    {
      ret = false;

      if(!stopped_since(elem))
      {
        any_definite_fail = true;
        break;
      }
      else if(!search_stopped_since(elem))
      {
        any_ref_only_fail = true;
      }
    }
  }

  if(any_definite_fail)
  {
    stops_restore(saved);
  }
  else if(any_ref_only_fail)
  {
    stops_restore(saved);
    subtype_record_refutation_stop();
  }

  if(!ret && (errorf != NULL))
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of every element of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return ret;
}

static bool is_x_sub_isect(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  return is_x_sub_isect_members(sub, super, check_cap, false, NULL, NULL,
    errorf, opt);
}

static bool is_x_sub_union(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // T1 <: T2 or T1 <: T3
  // ---
  // T1 <: (T2 | T3)
  for(ast_t* child = ast_child(super);
    child != NULL;
    child = ast_sibling(child))
  {
    if(is_x_sub_x(sub, child, check_cap, NULL, opt))
      return true;
  }

  if(errorf != NULL)
  {
    for(ast_t* child = ast_child(super);
      child != NULL;
      child = ast_sibling(child))
    {
      is_x_sub_x(sub, child, check_cap, errorf, opt);
    }

    ast_error_frame(errorf, sub, "%s is not a subtype of any element of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return false;
}

static bool has_only_entities(ast_t* type);

// Whether `type` is a class, primitive, struct or actor without type arguments.
static bool is_plain_entity(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) && has_only_entities(type) &&
    (ast_id(ast_childidx(type, 2)) == TK_NONE);
}

static bool is_union_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // T1 <: T3
  // T2 <: T3
  // ---
  // (T1 | T2) <: T3
  bool ret = true;
  bool any_definite_fail = false;
  bool any_ref_only_fail = false;
  ast_t* first_fail = NULL;
  stops_t saved = stops_now();

  // One element that isn't a subtype decides the result. Most checks of a plain
  // entity are short, and those of a recursive type can take long. So plain
  // entities go first, unless an error has to name the first element that
  // fails.
  int passes = (errorf == NULL) ? 2 : 1;

  for(int pass = 0; (pass < passes) && !any_definite_fail; pass++)
  {
    for(ast_t* child = ast_child(sub); child != NULL;
      child = ast_sibling(child))
    {
      if((passes == 2) && (is_plain_entity(child) != (pass == 0)))
        continue;

      stops_t elem = stops_now();

      if(!is_x_sub_x(child, super, check_cap, ret ? errorf : NULL, opt))
      {
        if(first_fail == NULL)
          first_fail = child;

        ret = false;

        if(!stopped_since(elem))
        {
          any_definite_fail = true;
          break;
        }
        else if(!search_stopped_since(elem))
        {
          any_ref_only_fail = true;
        }
      }
    }
  }

  if(any_definite_fail)
  {
    stops_restore(saved);
  }
  else if(any_ref_only_fail)
  {
    stops_restore(saved);
    subtype_record_refutation_stop();
  }

  if(!ret && (errorf != NULL))
  {
    ast_error_frame(errorf, first_fail,
      "not every element of %s is a subtype of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return ret;
}

// The type parameters whose upper bounds an aggregate check is following, as a
// list kept on the stack, so a cycle of constraints ends.
typedef struct isect_path_t
{
  ast_t* def;
  const struct isect_path_t* parent;
} isect_path_t;

static bool isect_path_has(const isect_path_t* path, ast_t* def)
{
  for(; path != NULL; path = path->parent)
  {
    if(path->def == def)
      return true;
  }

  return false;
}

// Whether `child` is written the same as an earlier member of its
// intersection or union. Repeating a member changes neither which methods the
// type provides nor its capability, and skipping repeats keeps a type built
// from aliases that repeat each other from being walked once per repeat.
static bool isect_repeats_sibling(ast_t* child)
{
  for(ast_t* earlier = ast_child(ast_parent(child));
    earlier != child;
    earlier = ast_sibling(earlier))
  {
    if(type_written_same(earlier, child))
      return true;
  }

  return false;
}

// Whether `type` is written the same as a member already in `members`.
static bool isect_has_member(ast_t* members, ast_t* type)
{
  for(ast_t* member = ast_child(members);
    member != NULL;
    member = ast_sibling(member))
  {
    if(type_written_same(member, type))
      return true;
  }

  return false;
}

// The type that a type parameter or an arrow is compared as, for a check of
// kind `check_cap`: its upper bound, or with CHECK_CAP_IGNORE its constraint
// or the arrow's right side. Sets *owned when the caller must free the result.
// Sets *imprecise (if non-NULL) when typeparam_upper_nested_ex lost precision
// or could not narrow a type parameter's bound. Returns NULL when there is
// none.
static ast_t* upper_bound_for_check(ast_t* type, check_cap_t check_cap,
  bool* owned, bool* imprecise, pass_opt_t* opt)
{
  *owned = false;

  if(imprecise != NULL)
    *imprecise = false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    if(check_cap == CHECK_CAP_IGNORE)
      return typeparam_constraint(type);

    *owned = true;
    return count_built(typeparam_upper_nested_ex(type, imprecise, opt));
  }

  pony_assert(ast_id(type) == TK_ARROW);

  if(check_cap == CHECK_CAP_IGNORE)
    return ast_childidx(type, 1);

  *owned = true;
  return viewpoint_upper(type, opt);
}

// The type that an aggregate check looks through `type` to: an alias's body,
// or a type parameter's or an arrow's upper bound. Under a constraint check an
// arrow's upper bound doesn't prove the arrow's capability, so an arrow gives
// nothing. Sets *def to a type parameter's definition, which the caller adds
// to the path, and sets *owned when the caller must free the result. Sets *cut
// when the type parameter is already on the path. Sets *skipped when a cutoff
// or skipped construct lost precision, not for an unconstrained type
// parameter. Returns NULL when there is nothing to look through to.
static ast_t* isect_look_through(ast_t* type, check_cap_t check_cap,
  const isect_path_t* path, bool* owned, ast_t** def, bool* cut,
  bool* skipped, pass_opt_t* opt)
{
  *owned = false;
  *def = NULL;
  *cut = false;
  *skipped = false;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    *owned = true;
    ast_t* unfolded = counted_unfold(type);

    if(unfolded == NULL)
      *skipped = true;

    return unfolded;
  }

  if((ast_id(type) == TK_ARROW) && (check_cap == CHECK_CAP_EQ))
  {
    *skipped = true;
    return NULL;
  }

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    *def = (ast_t*)ast_data(type);

    if(isect_path_has(path, *def))
    {
      *cut = true;
      *skipped = true;
      return NULL;
    }
  }

  bool imprecise = false;
  ast_t* upper = upper_bound_for_check(type, check_cap, owned, &imprecise, opt);

  if(imprecise)
    *skipped = true;

  return upper;
}

typedef enum
{
  ISECT_PROVIDES_NO,
  ISECT_PROVIDES_YES,
  ISECT_PROVIDES_EXP,
  ISECT_PROVIDES_REF_INDET,
  ISECT_PROVIDES_INDET
} isect_provides_t;

// What a walk of an aggregate check found for a type that it looks through:
// whether the type provides the method being looked for, or its capability.
typedef struct isect_memo_entry_t
{
  ast_t* key;
  isect_provides_t provides;
  bool found;
  bool uniform;
  bool skipped;
  token_id cap;
  token_id eph;
} isect_memo_entry_t;

// The types that one walk has looked through, and what it found. A type that
// two members reach, such as a type parameter in the constraints of two
// others, is walked once, not once for each way to reach it.
typedef struct isect_memo_t
{
  isect_memo_entry_t* entries;
  size_t count;
  size_t size;
} isect_memo_t;

static void isect_memo_init(isect_memo_t* memo)
{
  memo->entries = NULL;
  memo->count = 0;
  memo->size = 0;
}

static void isect_memo_clear(isect_memo_t* memo)
{
  for(size_t i = 0; i < memo->count; i++)
    ast_free_unattached(memo->entries[i].key);

  if(memo->entries != NULL)
    ponyint_pool_free_size(memo->size * sizeof(isect_memo_entry_t),
      memo->entries);

  isect_memo_init(memo);
}

static isect_memo_entry_t* isect_memo_find(isect_memo_t* memo, ast_t* type)
{
  for(size_t i = 0; i < memo->count; i++)
  {
    if(type_written_same(memo->entries[i].key, type))
      return &memo->entries[i];
  }

  return NULL;
}

static isect_memo_entry_t* isect_memo_add(isect_memo_t* memo, ast_t* type)
{
  if(memo->count == memo->size)
  {
    size_t size = (memo->size == 0) ? 8 : (memo->size * 2);
    memo->entries = (isect_memo_entry_t*)ponyint_pool_realloc_size(
      memo->size * sizeof(isect_memo_entry_t),
      size * sizeof(isect_memo_entry_t), memo->entries);
    memo->size = size;
  }

  isect_memo_entry_t* entry = &memo->entries[memo->count++];
  entry->key = ast_dup(type);
  entry->provides = ISECT_PROVIDES_NO;
  entry->found = false;
  entry->uniform = true;
  entry->skipped = false;
  entry->cap = TK_NONE;
  entry->eph = TK_NONE;
  return entry;
}

// Append the members of the intersection `type` to `members`, looking through
// aliases, type parameters and arrows to the intersections they stand for, so
// that the members are the same however they are grouped or named.
static void isect_flatten_members(ast_t* type, ast_t* members,
  check_cap_t check_cap, const isect_path_t* path, isect_memo_t* memo,
  bool* undecided, bool* skipped, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!isect_repeats_sibling(child))
          isect_flatten_members(child, members, check_cap, path, memo,
            undecided, skipped, opt);
      }
      return;

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      // A type already looked through has added its members.
      isect_memo_entry_t* entry = isect_memo_find(memo, type);

      if(entry != NULL)
      {
        *skipped |= entry->skipped;
        return;
      }

      bool owned;
      ast_t* def;
      bool cut;
      bool look_skipped;
      ast_t* through = isect_look_through(type, check_cap, path, &owned,
        &def, &cut, &look_skipped, opt);
      isect_path_t next = {def, path};
      bool child_skipped = false;

      if(through != NULL)
      {
        if(ast_id(through) == TK_ISECTTYPE)
          isect_flatten_members(through, members, check_cap, &next, memo,
            undecided, &child_skipped, opt);
        else if(!isect_has_member(members, type))
          ast_append(members, ast_dup(type));
      } else {
        // The member is left out, but it might still be a subtype of the
        // interface on its own.
        *undecided = true;
      }

      bool any_skipped = look_skipped || child_skipped;
      *skipped |= any_skipped;

      if(owned)
        ast_free_unattached(through);

      // A visit cut short by the path is no record of the type.
      if(!cut)
        isect_memo_add(memo, type)->skipped = any_skipped;
      return;
    }

    default:
      if(!isect_has_member(members, type))
        ast_append(members, ast_dup(type));
      return;
  }
}

// Whether a member of an intersection contributes methods and a capability to
// the aggregate structural check against an interface. A struct, a
// nosupertype type, a capability set without a type, or a type whose bareness
// differs from the interface's can't be a subtype of the interface, so it
// contributes neither. Returns false for a member that isn't a nominal type
// with a definition.
static bool is_isect_member_eligible(ast_t* member, bool super_bare,
  pass_opt_t* opt)
{
  if(ast_id(member) != TK_NOMINAL)
    return false;

  ast_t* def = (ast_t*)ast_data(member);
  if(def == NULL)
    return false;

  pass_id def_pass = (pass_id)ast_checkflag(def, AST_FLAG_PASS_MASK);
  pony_assert(def_pass >= PASS_TRAITS);
  (void)def_pass;

  if(ast_id(def) == TK_STRUCT)
    return false;

  if(ast_has_annotation(def, "nosupertype", opt->strtab))
    return false;

  if(is_bare_cap_set(member))
    return false;

  return is_bare(member, opt) == super_bare;
}

// The capability of a type, for the aggregate check. `found` is set when every
// value of the type has an eligible nominal type. `uniform` is set when every
// value of the type has `cap` and `eph`.
typedef struct isect_cap_t
{
  bool found;
  bool uniform;
  token_id cap;
  token_id eph;
} isect_cap_t;

// Whether two capabilities are the same: written the same, or each a subcap
// of the other, as ref and ref^ are.
static bool isect_same_cap(token_id cap, token_id eph, token_id other_cap,
  token_id other_eph)
{
  // A generic capability isn't a subcap of itself.
  return ((cap == other_cap) && (eph == other_eph)) ||
    (cap_fits(cap, eph, other_cap, other_eph) &&
      cap_fits(other_cap, other_eph, cap, eph));
}

// The capability of the member whose capability is the same as, or a subcap
// of, every other capability in `caps` and `ephs`. Returns false if there is
// none, or if two members qualify with different capabilities.
static bool isect_lowest_cap(token_id* caps, token_id* ephs, size_t count,
  token_id* cap, token_id* eph)
{
  bool any = false;

  for(size_t i = 0; i < count; i++)
  {
    bool lowest = true;

    for(size_t j = 0; lowest && (j < count); j++)
    {
      if(j != i)
        lowest = isect_same_cap(caps[i], ephs[i], caps[j], ephs[j]) ||
          cap_fits(caps[i], ephs[i], caps[j], ephs[j]);
    }

    if(!lowest)
      continue;

    if(any && !isect_same_cap(caps[i], ephs[i], *cap, *eph))
      return false;

    any = true;
    *cap = caps[i];
    *eph = ephs[i];
  }

  return any;
}

static isect_cap_t isect_member_cap(ast_t* type, check_cap_t check_cap,
  bool super_bare, const isect_path_t* path, isect_memo_t* memo,
  bool* skipped, pass_opt_t* opt)
{
  isect_cap_t result = {false, false, TK_NONE, TK_NONE};

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      if(is_isect_member_eligible(type, super_bare, opt))
      {
        result.found = true;
        result.uniform = true;
        result.cap = type_cap(type);
        result.eph = type_eph(type);
      }
      return result;

    case TK_ISECTTYPE:
    {
      // A value has every member's type, so its capability is the lowest of
      // the members' that are uniform. A member that isn't uniform leaves the
      // others to decide.
      size_t count = ast_childcount(type);
      token_id* caps = (token_id*)ponyint_pool_alloc_size(
        count * sizeof(token_id));
      token_id* ephs = (token_id*)ponyint_pool_alloc_size(
        count * sizeof(token_id));
      size_t cap_count = 0;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(isect_repeats_sibling(child))
          continue;

        isect_cap_t c = isect_member_cap(child, check_cap, super_bare, path,
          memo, skipped, opt);
        result.found |= c.found;

        if(c.found && c.uniform)
        {
          caps[cap_count] = c.cap;
          ephs[cap_count] = c.eph;
          cap_count++;
        }
      }

      result.uniform = isect_lowest_cap(caps, ephs, cap_count, &result.cap,
        &result.eph);
      ponyint_pool_free_size(count * sizeof(token_id), caps);
      ponyint_pool_free_size(count * sizeof(token_id), ephs);
      return result;
    }

    case TK_UNIONTYPE:
    {
      // A value can have any member's type, so every member must be eligible
      // and have the same capability.
      result.uniform = true;
      bool first = true;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(isect_repeats_sibling(child))
          continue;

        isect_cap_t c = isect_member_cap(child, check_cap, super_bare, path,
          memo, skipped, opt);
        result.found = c.found && (first || result.found);

        if(!c.found || !c.uniform)
        {
          result.uniform = false;
        } else if(first) {
          result.cap = c.cap;
          result.eph = c.eph;
        } else if(result.uniform &&
          !isect_same_cap(c.cap, c.eph, result.cap, result.eph)) {
          result.uniform = false;
        }

        first = false;
      }

      return result;
    }

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      isect_memo_entry_t* entry = isect_memo_find(memo, type);

      if(entry == NULL)
      {
        bool owned;
        ast_t* def;
        bool cut;
        bool look_skipped;
        ast_t* through = isect_look_through(type, check_cap, path, &owned,
          &def, &cut, &look_skipped, opt);
        isect_path_t next = {def, path};
        bool child_skipped = false;

        if(through != NULL)
          result = isect_member_cap(through, check_cap, super_bare, &next,
            memo, &child_skipped, opt);

        bool any_skipped = look_skipped || child_skipped;

        if(skipped != NULL)
          *skipped |= any_skipped;

        if(owned)
          ast_free_unattached(through);

        // A visit cut short by the path is no record of the type.
        if(!cut)
        {
          entry = isect_memo_add(memo, type);
          entry->found = result.found;
          entry->uniform = result.uniform;
          entry->skipped = any_skipped;
          entry->cap = result.cap;
          entry->eph = result.eph;
        }

        return result;
      }

      if(skipped != NULL)
        *skipped |= entry->skipped;

      result.found = entry->found;
      result.uniform = entry->uniform;
      result.cap = entry->cap;
      result.eph = entry->eph;
      return result;
    }

    default:
      return result;
  }
}

// Whether a capability passes a check of kind `check_cap` against the
// interface's capability.
static bool isect_cap_passes(token_id cap, token_id eph, token_id super_cap,
  token_id super_eph, check_cap_t check_cap)
{
  switch(check_cap)
  {
    case CHECK_CAP_SUB:
      return cap_fits(cap, eph, super_cap, super_eph);

    case CHECK_CAP_EQ:
      return is_cap_sub_cap_constraint(cap, eph, super_cap, super_eph);

    case CHECK_CAP_BOUND:
      return cap_fits_bound(cap, eph, super_cap, super_eph);

    case CHECK_CAP_IGNORE:
      return true;
  }

  return false;
}

// The intersection's capability is that of the member whose capability is
// the same as, or a subcap of, every other member's in `caps` and `ephs`. If
// there is none, the members' capabilities differ, which an intersection type
// doesn't allow. The result doesn't depend on the order of the members.
static bool isect_caps_pass(token_id* caps, token_id* ephs, size_t count,
  token_id super_cap, token_id super_eph, check_cap_t check_cap)
{
  token_id cap;
  token_id eph;
  return isect_lowest_cap(caps, ephs, count, &cap, &eph) &&
    isect_cap_passes(cap, eph, super_cap, super_eph, check_cap);
}

// The method group of a nominal type that a member leads to. Every part of the
// interface's method uses the same copy. Each copy has its own type parameters,
// so what the cache has for one can't be used for another.
typedef struct isect_group_t
{
  ast_t* type;
  simplified_methodgroup_t group;
  struct isect_group_t* next;
} isect_group_t;

// The part of an interface method that the aggregate check looks for, and the
// members' method groups of that name.
typedef struct isect_method_t
{
  ast_t* super;
  ast_t* super_member_id;
  const char* name;
  simplified_methodgroup_t* super_g;
  group_part_t part;
  isect_group_t* groups;
  group_check_t check;
  bool super_bare;
  check_cap_t check_cap;

  // Set when the check can't look through a type, such as an arrow in a
  // constraint check or an indeterminate specialization guard, so a failure
  // doesn't show that no member on its own provides the method.
  bool undecided;

  // Set when a member can't be a subtype of the interface whatever methods it
  // has, so the check doesn't look for the method in it.
  bool ineligible;
} isect_method_t;

// The simplified group of the methods `raw` of the nominal `type`.
static simplified_methodgroup_t* isect_group(ast_t* type, ast_t* raw,
  isect_method_t* method, pass_opt_t* opt)
{
  for(isect_group_t* g = method->groups; g != NULL; g = g->next)
  {
    if(type_written_same(g->type, type))
      return &g->group;
  }

  ast_t* def = (ast_t*)ast_data(type);
  isect_group_t* g = POOL_ALLOC(isect_group_t);
  g->type = ast_dup(type);
  simplify_reified_methodgroup(raw, ast_childidx(def, 1),
    ast_childidx(type, 2), method->super_g->owned_canonical_tps, NULL,
    &g->group, opt);
  g->next = method->groups;
  method->groups = g;
  return &g->group;
}

static void isect_groups_free(isect_method_t* method)
{
  while(method->groups != NULL)
  {
    isect_group_t* g = method->groups;
    method->groups = g->next;
    simplified_methodgroup_free(&g->group);
    ast_free_unattached(g->type);
    POOL_FREE(isect_group_t, g);
  }
}

// Doesn't record a stop. The callers combine results symmetrically and record
// one only if the overall check is indeterminate.
static isect_provides_t isect_type_provides(ast_t* type,
  isect_method_t* method, const isect_path_t* path, isect_memo_t* memo,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(!is_isect_member_eligible(type, method->super_bare, opt))
      {
        method->ineligible = true;
        return ISECT_PROVIDES_NO;
      }

      ast_t* def = (ast_t*)ast_data(type);
      simplify_status_t st = traits_simplify_member_if_needed(def,
        method->name, opt);

      if(st != SIMPLIFY_OK)
      {
        method->undecided = true;
        return ISECT_PROVIDES_INDET;
      }

      ast_t* sub_raw = ast_get(def, method->name);

      if(sub_raw == NULL)
        return ISECT_PROVIDES_NO;

      ast_t* sub_first = (ast_id(sub_raw) == TK_METHODGROUP) ?
        ast_child(sub_raw) : sub_raw;

      if((sub_first == NULL) || ((ast_id(sub_first) != TK_FUN) &&
        (ast_id(sub_first) != TK_BE) && (ast_id(sub_first) != TK_NEW)))
        return ISECT_PROVIDES_NO;

      group_check_t* c = &method->check;
      memset(c, 0, sizeof(group_check_t));
      c->sub = type;
      c->super = method->super;
      c->super_member_id = method->super_member_id;
      c->sub_g = isect_group(type, sub_raw, method, opt);
      c->super_g = method->super_g;
      c->part = &method->part;
      check_simplified_methodgroup_sub(c, NULL, opt);

      if(c->fails.definite)
        return ISECT_PROVIDES_NO;

      if(c->fails.refutation_undecided)
      {
        method->undecided = true;
        return ISECT_PROVIDES_REF_INDET;
      }

      if(c->fails.undecided)
      {
        method->undecided = true;
        return ISECT_PROVIDES_INDET;
      }

      if(c->fails.expansive)
      {
        method->undecided = true;
        return ISECT_PROVIDES_EXP;
      }

      return ISECT_PROVIDES_YES;
    }

    case TK_ISECTTYPE:
    {
      // At-least-one-must-hold: YES > INDET > EXP > REF_INDET > NO.
      bool any_indet = false;
      bool any_ref_indet = false;
      bool any_exp = false;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(isect_repeats_sibling(child))
          continue;

        isect_provides_t r = isect_type_provides(child, method, path, memo,
          opt);

        if(r == ISECT_PROVIDES_YES)
          return ISECT_PROVIDES_YES;

        if(r == ISECT_PROVIDES_INDET)
          any_indet = true;
        else if(r == ISECT_PROVIDES_REF_INDET)
          any_ref_indet = true;
        else if(r == ISECT_PROVIDES_EXP)
          any_exp = true;
      }

      if(any_indet)
        return ISECT_PROVIDES_INDET;

      if(any_exp)
        return ISECT_PROVIDES_EXP;

      return any_ref_indet ? ISECT_PROVIDES_REF_INDET : ISECT_PROVIDES_NO;
    }

    case TK_UNIONTYPE:
    {
      // Every-sub-check-must-hold: NO > REF_INDET > INDET > EXP > YES (never
      // short-circuit on REF_INDET, INDET, or EXP so a later definite NO wins).
      bool any_indet = false;
      bool any_ref_indet = false;
      bool any_exp = false;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(isect_repeats_sibling(child))
          continue;

        isect_provides_t r = isect_type_provides(child, method, path, memo,
          opt);

        if(r == ISECT_PROVIDES_NO)
          return ISECT_PROVIDES_NO;

        if(r == ISECT_PROVIDES_INDET)
          any_indet = true;
        else if(r == ISECT_PROVIDES_REF_INDET)
          any_ref_indet = true;
        else if(r == ISECT_PROVIDES_EXP)
          any_exp = true;
      }

      if(any_ref_indet)
        return ISECT_PROVIDES_REF_INDET;

      if(any_indet)
        return ISECT_PROVIDES_INDET;

      return any_exp ? ISECT_PROVIDES_EXP : ISECT_PROVIDES_YES;
    }

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      isect_memo_entry_t* entry = isect_memo_find(memo, type);

      if(entry != NULL)
        return entry->provides;

      bool owned;
      ast_t* def;
      bool cut;
      bool look_skipped;
      ast_t* through = isect_look_through(type, method->check_cap, path,
        &owned, &def, &cut, &look_skipped, opt);
      isect_path_t next = {def, path};
      isect_provides_t res;

      if(through == NULL)
      {
        method->undecided = true;
        res = (look_skipped && sound_refutation) ? ISECT_PROVIDES_REF_INDET :
          ISECT_PROVIDES_NO;
      } else {
        res = isect_type_provides(through, method, &next, memo, opt);

        if((res == ISECT_PROVIDES_NO) && look_skipped)
        {
          method->undecided = true;

          if(sound_refutation)
            res = ISECT_PROVIDES_REF_INDET;
        }
      }

      if(owned)
        ast_free_unattached(through);

      // A visit cut short by the path is no record of the type.
      if(!cut)
        isect_memo_add(memo, type)->provides = res;

      return res;
    }

    default:
      return ISECT_PROVIDES_NO;
  }
}

// Whether each part of the group in `method` has a member of the intersection
// `providers` that provides it. Every value of the intersection is a value of
// each member, so different parts can have different members. An `or` guard
// means the same as a specialization for each of its alternatives.
static isect_provides_t isect_provides_group(ast_t* providers,
  isect_method_t* method, isect_memo_t* memo, pass_opt_t* opt)
{
  simplified_methodgroup_t* group = method->super_g;
  group_part_t* part = &method->part;

  // Every part has to have a provider: NO > REF_INDET > INDET > EXP > YES.
  bool any_indet = false;
  bool any_ref_indet = false;
  bool any_exp = false;

  // A part whose signature names no interface goes first, because its check
  // leads to few others. If it has no provider, the rest of the checks aren't
  // necessary. In each half, the unguarded method goes first, as in
  // check_simplified_methodgroup_sub. With its result in the cache, the
  // comparisons under guards take less time.
  size_t count = group->spec_count + 1;

  for(size_t i = 0; i < (2 * count); i++)
  {
    part->method = ((i % count) == 0) ? group->spec_count : ((i % count) - 1);

    if(signature_names_interface(group, part->method) != (i >= count))
      continue;

    size_t alt_count = (part->method < group->spec_count) ?
      guard_alt_count(group->spec_guards[part->method]) : 1;

    for(part->alt = 0; part->alt < alt_count; part->alt++)
    {
      method->undecided = false;
      isect_provides_t r = isect_type_provides(providers, method, NULL, memo,
        opt);
      isect_memo_clear(memo);

      if(r == ISECT_PROVIDES_NO)
        return ISECT_PROVIDES_NO;

      if(r == ISECT_PROVIDES_INDET)
        any_indet = true;
      else if(r == ISECT_PROVIDES_REF_INDET)
        any_ref_indet = true;
      else if(r == ISECT_PROVIDES_EXP)
        any_exp = true;
    }
  }

  if(any_ref_indet)
    return ISECT_PROVIDES_REF_INDET;

  if(any_indet)
    return ISECT_PROVIDES_INDET;

  return any_exp ? ISECT_PROVIDES_EXP : ISECT_PROVIDES_YES;
}

// Says that `cap` and `eph`, the capability of the intersection `sub`, don't
// pass a check of kind `check_cap` against the interface `super`.
static void isect_cap_error(ast_t* sub, ast_t* super, token_id cap,
  token_id eph, check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  token_id super_cap = type_cap(super);
  token_id super_eph = type_eph(super);
  const char* sub_str = ast_print_type(sub, opt->strtab);

  if(check_cap == CHECK_CAP_EQ)
  {
    ast_error_frame(errorf, sub, "%s can be %s%s, and %s%s doesn't allow that",
      sub_str, cap_print(cap), cap_print(eph), cap_print(super_cap),
      cap_print(super_eph));
    return;
  }

  ast_error_frame(errorf, sub,
    "%s is not a subtype of %s: %s%s is not a subcap of %s%s", sub_str,
    ast_print_type(super, opt->strtab), cap_print(cap), cap_print(eph),
    cap_print(super_cap), cap_print(super_eph));
}

// Says what no member of the intersection `sub` provides for `method`, after
// isect_provides_group returns ISECT_PROVIDES_NO.
static void isect_method_error(ast_t* sub, isect_method_t* method,
  errorframe_t* errorf, pass_opt_t* opt)
{
  const char* sub_str = ast_print_type(sub, opt->strtab);
  const char* super_str = ast_print_type(method->super, opt->strtab);

  if((method->groups == NULL) && !method->ineligible)
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: no element has a method '%s'",
      sub_str, super_str, method->name);
  } else if(method->part.method < method->super_g->spec_count) {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: no element is compatible with an iftype "
      "specialization of the supertype's method '%s'",
      sub_str, super_str, method->name);
  } else {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: no element has a compatible method '%s'",
      sub_str, super_str, method->name);
  }
}

// A comparison of one type's methods with those of a trait or an interface.
// This isn't on the C stack, because thousands of these comparisons can be in
// progress inside one another.
typedef struct members_check_t
{
  stops_t before;
  const char** names;
  size_t names_size;
  size_t name_count;

  // How the methods compared so far fail, and the first one without an answer.
  group_fails_t fails;
  const char* undecided_name;

  // The supertype's method that is compared now.
  simplified_methodgroup_t super_g;

  // Only for a nominal subtype; isect_check_t has the rest for an intersection
  // type. The subtype's method that is compared now, the comparison, and its
  // errors.
  simplified_methodgroup_t sub_g;
  group_check_t method;
  errorframe_t method_err;

  // Only for a nominal subtype: whether each method has an iftype guard in one
  // of the types. NULL until member_at needs it.
  bool* guarded;
} members_check_t;

// `before` is the guard stops from before the comparison. members_check_end
// restores them after a definite failure, and it frees the result of this.
static PONY_NOINLINE members_check_t* members_check_start(ast_t* super_def,
  stops_t before)
{
  members_check_t* m = POOL_ALLOC(members_check_t);
  memset(m, 0, sizeof(members_check_t));
  m->before = before;

  // Snapshot super_def's interned member names before iterating so on-demand
  // simplification cannot free or invalidate a member node mid-loop.
  m->names = snapshot_member_names(ast_childidx(super_def, 4), &m->name_count,
    &m->names_size);
  return m;
}

static void member_undecided(members_check_t* m, const char* name)
{
  m->fails.undecided = true;

  if(m->undecided_name == NULL)
    m->undecided_name = name;
}

// Whether the work ran out, so the check of `name` and of the methods after it
// is of no use. If so, this records that there's no answer.
static bool members_out_of_work(members_check_t* m, const char* name)
{
  if(!subtype_work_spent())
    return false;

  subtype_record_expansive_stop();
  member_undecided(m, name);
  return true;
}

static void member_refutation_undecided(members_check_t* m, const char* name)
{
  m->fails.refutation_undecided = true;

  if(m->undecided_name == NULL)
    m->undecided_name = name;
}

// Free the comparison and return its result. `reported` is whether a method
// without an answer has an error frame already.
static PONY_NOINLINE bool members_check_end(members_check_t* m, ast_t* sub,
  ast_t* super, bool reported, errorframe_t* errorf, pass_opt_t* opt)
{
  stops_t before = m->before;
  group_fails_t fails = m->fails;
  const char* undecided_name = m->undecided_name;

  if(m->guarded != NULL)
    ponyint_pool_free_size(m->name_count * sizeof(bool), m->guarded);

  free_member_names(m->names, m->names_size);
  POOL_FREE(members_check_t, m);

  // One method that fails for sure decides the check, whatever the methods
  // without an answer are.
  if(fails.definite)
  {
    stops_restore(before);
    return false;
  }

  if(fails.refutation_undecided)
  {
    stops_restore(before);

    if((errorf != NULL) && !reported)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: cannot decide iftype specialization "
        "guard for method '%s', or whether the subtype's method and the "
        "supertype's are ever chosen for the same types",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
        undecided_name);
    }

    subtype_record_refutation_stop();
    return false;
  }

  if(fails.undecided)
  {
    if((errorf != NULL) && !reported)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: cannot decide iftype specialization guard "
        "for method '%s', or whether the subtype's method and the supertype's "
        "are ever chosen for the same types",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
        undecided_name);
    }

    subtype_record_no_answer(false);
    return false;
  }

  if(fails.expansive)
  {
    subtype_record_no_answer(true);
    return false;
  }

  return true;
}

// The members of an intersection type that can provide an interface's methods.
typedef struct isect_providers_t
{
  // All members, with the intersection types inside them flattened.
  ast_t* members;

  // The nominal members and the other ones, if the capability is that of the
  // nominal members alone.
  ast_t* nominals;
  ast_t* others;

  bool flatten_undecided;
  bool flatten_skipped;
} isect_providers_t;

// A comparison of an intersection type's methods with an interface's. It isn't
// on the C stack, for the same reason as members_check_t.
typedef struct isect_check_t
{
  isect_providers_t from;
  isect_memo_t memo;
  isect_method_t method;
} isect_check_t;

// The caller has to clear the memo and end the current method before this.
static void isect_check_free(isect_check_t* c)
{
  ast_free_unattached(c->from.others);
  ast_free_unattached(c->from.nominals);
  ast_free_unattached(c->from.members);
  POOL_FREE(isect_check_t, c);
}

// Find the members that can provide the interface's methods. Returns NULL if no
// member has a type that can, or if the capability of the intersection type
// isn't one that the interface allows. isect_check_free frees the result.
static PONY_NOINLINE isect_check_t* isect_check_start(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* super_def = (ast_t*)ast_data(super);
  pony_assert(ast_id(super_def) == TK_INTERFACE);

  pass_id super_pass = (pass_id)ast_checkflag(super_def, AST_FLAG_PASS_MASK);
  pony_assert(super_pass >= PASS_TRAITS);
  (void)super_pass;

  bool super_bare = is_bare(super, opt);

  isect_check_t* c = POOL_ALLOC(isect_check_t);
  memset(c, 0, sizeof(isect_check_t));
  isect_memo_init(&c->memo);
  ast_t* members = ast_from(sub, TK_ISECTTYPE);
  isect_flatten_members(sub, members, check_cap, NULL, &c->memo,
    &c->from.flatten_undecided, &c->from.flatten_skipped, opt);
  isect_memo_clear(&c->memo);
  size_t count = ast_childcount(members);

  // `caps` and `ephs` hold the capability of each member whose eligible
  // nominal types all have the same one. The fallback below reuses them for
  // the written nominal members.
  size_t written = ast_childcount(sub);
  size_t caps_size = ((count > written) ? count : written) * sizeof(token_id);
  token_id* caps = (token_id*)ponyint_pool_alloc_size(caps_size);
  token_id* ephs = (token_id*)ponyint_pool_alloc_size(caps_size);
  size_t cap_count = 0;
  bool any_eligible = false;
  bool all_nominal = true;

  for(ast_t* member = ast_child(members);
    member != NULL;
    member = ast_sibling(member))
  {
    isect_cap_t cap = isect_member_cap(member, check_cap, super_bare, NULL,
      &c->memo, &c->from.flatten_skipped, opt);
    any_eligible |= cap.found;

    if(cap.found && cap.uniform)
    {
      caps[cap_count] = cap.cap;
      ephs[cap_count] = cap.eph;
      cap_count++;
    }

    if(ast_id(member) != TK_NOMINAL)
      all_nominal = false;
  }

  isect_memo_clear(&c->memo);

  // With no eligible type in any member, an interface with no methods would
  // match, and there would be no capability to compare.
  bool ret = any_eligible;
  ast_t* nominals = NULL;
  ast_t* others = NULL;
  bool has_lowest = false;
  token_id lowest_cap = TK_NONE;
  token_id lowest_eph = TK_NONE;

  if(ret && (check_cap != CHECK_CAP_IGNORE))
  {
    token_id super_tcap = type_cap(super);
    token_id super_teph = type_eph(super);
    has_lowest = isect_lowest_cap(caps, ephs, cap_count, &lowest_cap,
      &lowest_eph);
    ret = has_lowest && isect_cap_passes(lowest_cap, lowest_eph, super_tcap,
      super_teph, check_cap);

    // A member that looks through to a type with another capability stops
    // the members' capabilities from agreeing. The written nominal members
    // alone are a supertype, so they can still provide the methods and the
    // capability.
    if(!ret)
    {
      nominals = ast_from(sub, TK_ISECTTYPE);
      size_t nominal_count = 0;

      for(ast_t* child = ast_child(sub);
        child != NULL;
        child = ast_sibling(child))
      {
        if(is_isect_member_eligible(child, super_bare, opt))
        {
          ast_append(nominals, ast_dup(child));
          caps[nominal_count] = type_cap(child);
          ephs[nominal_count] = type_eph(child);
          nominal_count++;
        }
      }

      ret = isect_caps_pass(caps, ephs, nominal_count, super_tcap,
        super_teph, check_cap);

      // The members the nominal members leave out.
      others = ast_from(sub, TK_ISECTTYPE);

      for(ast_t* member = ast_child(members);
        member != NULL;
        member = ast_sibling(member))
      {
        if(!isect_has_member(nominals, member))
          ast_append(others, ast_dup(member));
      }
    }
  }

  c->from.members = members;
  c->from.nominals = nominals;
  c->from.others = others;
  ponyint_pool_free_size(caps_size, caps);
  ponyint_pool_free_size(caps_size, ephs);

  if(!ret)
  {
    if(sound_refutation &&
      (c->from.flatten_skipped ||
        (any_eligible && (check_cap != CHECK_CAP_IGNORE) && !has_lowest)))
      subtype_record_refutation_stop();

    // A member that isn't a nominal type can have values with different
    // capabilities, so there is no one capability to name.
    if((errorf != NULL) && has_lowest && all_nominal &&
      !c->from.flatten_undecided)
      isect_cap_error(sub, super, lowest_cap, lowest_eph, check_cap, errorf,
        opt);

    isect_check_free(c);
    return NULL;
  }

  c->method.super = super;
  c->method.super_bare = super_bare;
  c->method.check_cap = check_cap;
  return c;
}

// Get the interface's method `name` for a comparison. If this returns true, the
// caller has to call end_isect_member. It returns false if there is nothing to
// compare: the interface has no such method, or its specializations can't be
// simplified. The second case counts as undecided in `m->fails`.
static PONY_NOINLINE bool start_isect_member(members_check_t* m,
  isect_check_t* c, ast_t* sub, const char* name, pass_opt_t* opt)
{
  ast_t* super = c->method.super;
  ast_t* super_def = (ast_t*)ast_data(super);

  if(traits_simplify_member_if_needed(super_def, name, opt) != SIMPLIFY_OK)
  {
    member_undecided(m, name);
    return false;
  }

  ast_t* super_member = ast_get(super_def, name);

  if(super_member == NULL)
    return false;

  ast_t* super_first = (ast_id(super_member) == TK_METHODGROUP) ?
    ast_child(super_member) : super_member;

  subtype_temp_typeparam_enter();

  // type/overlap.c's run_method depends on this rule too; see the comment in
  // start_member.
  simplify_reified_methodgroup(super_member, ast_childidx(super_def, 1),
    ast_childidx(super, 2), NULL, sub, &m->super_g, opt);

  c->method.super_member_id = ast_childidx(super_first, 1);
  c->method.name = name;
  c->method.super_g = &m->super_g;
  c->method.groups = NULL;
  c->method.ineligible = false;
  return true;
}

static void end_isect_member(members_check_t* m, isect_check_t* c)
{
  isect_groups_free(&c->method);
  simplified_methodgroup_free(&m->super_g);
  subtype_temp_typeparam_leave();
}

// Record that no nominal member provides the interface's method, or no member
// at all if `c->from.nominals` is NULL. Returns true, and reports the error, if
// the other members definitely don't provide it either.
static PONY_NOINLINE bool isect_member_missing(members_check_t* m,
  isect_check_t* c, ast_t* sub, errorframe_t* errorf, pass_opt_t* opt)
{
  // When the providers are the nominal members alone, the other members can
  // still provide the method.
  bool missing = (c->from.nominals == NULL) ||
    (ast_child(c->from.others) == NULL);

  if(!missing)
  {
    isect_provides_t ores = isect_type_provides(c->from.others, &c->method,
      NULL, &c->memo, opt);
    isect_memo_clear(&c->memo);

    if(ores == ISECT_PROVIDES_EXP)
    {
      m->fails.expansive = true;
      return false;
    }

    missing = (ores == ISECT_PROVIDES_NO);
  }

  if((!missing || c->from.flatten_skipped) && sound_refutation)
  {
    member_refutation_undecided(m, c->method.name);
    return false;
  }

  m->fails.definite = true;

  if(!missing || c->from.flatten_undecided || c->from.flatten_skipped ||
    c->method.undecided)
    return false;

  if(errorf != NULL)
    isect_method_error(sub, &c->method, errorf, opt);

  return true;
}

// Whether the intersection `sub` is a subtype of the interface `super`
// because its members provide the interface's methods between them, looking
// through aliases, type parameters, arrows and unions.
static bool is_isect_sub_interface_members(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* missing_method, errorframe_t* errorf,
  pass_opt_t* opt)
{
  stops_t before = stops_now();
  *missing_method = false;
  isect_check_t* c = isect_check_start(sub, super, check_cap, errorf, opt);

  if(c == NULL)
    return false;

  members_check_t* m = members_check_start((ast_t*)ast_data(super), before);

  ast_t* providers = (c->from.nominals != NULL) ? c->from.nominals :
    c->from.members;

  // As in is_nominal_sub_structural_members.
  bool report_all = (errorf != NULL) && (method_comparisons == 0);
  method_comparisons++;

  for(size_t ni = 0;
    (!m->fails.definite || report_all) && (ni < m->name_count); ni++)
  {
    if(members_out_of_work(m, m->names[ni]))
      break;

    // As in is_nominal_sub_structural_members.
    if(method_comparisons == 1)
      guard_typeargs_limit_reset();

    if(!start_isect_member(m, c, sub, m->names[ni], opt))
      continue;

    switch(isect_provides_group(providers, &c->method, &c->memo, opt))
    {
      case ISECT_PROVIDES_YES:
        break;

      case ISECT_PROVIDES_INDET:
        member_undecided(m, m->names[ni]);
        break;

      case ISECT_PROVIDES_REF_INDET:
        member_refutation_undecided(m, m->names[ni]);
        break;

      case ISECT_PROVIDES_EXP:
        m->fails.expansive = true;
        break;

      case ISECT_PROVIDES_NO:
        if(isect_member_missing(m, c, sub, errorf, opt))
          *missing_method = true;
        break;
    }

    end_isect_member(m, c);
  }

  method_comparisons--;
  isect_check_free(c);
  return members_check_end(m, sub, super, false, errorf, opt);
}

static bool is_isect_sub_isect(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // (T1 & T2) <: T3
  // (T1 & T2) <: T4
  // ---
  // (T1 & T2) <: (T3 & T4)
  // Each check goes through is_x_sub_x, so a check against an interface is
  // assumed while it runs, and a recursive check of it closes.
  bool ret = true;
  bool any_definite_fail = false;
  bool any_ref_only_fail = false;
  stops_t saved = stops_now();
  ast_t* super_child = ast_child(super);

  while(super_child != NULL)
  {
    stops_t elem = stops_now();

    if(!is_x_sub_x(sub, super_child, check_cap, ret ? errorf : NULL, opt))
    {
      ret = false;

      if(!stopped_since(elem))
      {
        any_definite_fail = true;
        break;
      }
      else if(!search_stopped_since(elem))
      {
        any_ref_only_fail = true;
      }
    }

    super_child = ast_sibling(super_child);
  }

  if(any_definite_fail)
  {
    stops_restore(saved);
  }
  else if(any_ref_only_fail)
  {
    stops_restore(saved);
    subtype_record_refutation_stop();
  }

  return ret;
}

static void isect_no_element_error(ast_t* sub, ast_t* super,
  errorframe_t* reasons, errorframe_t* errorf, pass_opt_t* opt)
{
  if(errorf != NULL)
  {
    errorframe_append(errorf, reasons);
    ast_error_frame(errorf, sub, "no element of %s is a subtype of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }
}

static bool isect_members_sub_x(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // Why the members together aren't a subtype of an interface. One of them can
  // still be a subtype on its own.
  errorframe_t reasons = NULL;

  switch(ast_id(super))
  {
    case TK_ISECTTYPE:
      // (T1 & T2) <: (T3 & T4)
      return is_isect_sub_isect(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
    {
      ast_t* super_def = (ast_t*)ast_data(super);

      if(super_def == NULL)
        return false;

      // (T1 & T2) <: I k
      // Try the aggregate structural check first; fall through on failure
      // to the per-member check, unless the members together lack one of
      // I's methods, when none of them alone has them all.
      if(ast_id(super_def) == TK_INTERFACE)
      {
        bool missing_method;

        if(is_isect_sub_interface(sub, super, check_cap, &missing_method,
          (errorf != NULL) ? &reasons : NULL, opt))
          return errorframe_discard_if(true, &reasons);

        if(missing_method && !type_has_typeparamref(sub))
        {
          isect_no_element_error(sub, super, &reasons, errorf, opt);
          return false;
        }
      }
      break;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(super);
      if(unfolded == NULL)
      {
        if(sound_refutation)
          subtype_record_refutation_stop();

        return false;
      }
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
      // (T1 & T2) <: T3
      // ---
      // (T1 & T2) <: (T3 | T4)
      // No element of the intersection needs to be a subtype of the union.
      // The per-element rule below still applies: an element that is itself
      // a union can be a subtype of the whole union without being a subtype
      // of any one of its members.
      if(is_x_sub_union(sub, super, check_cap, NULL, opt))
        return true;
      break;

    default: {}
  }

  // T1 <: T3 or T2 <: T3
  // ---
  // (T1 & T2) <: T3
  for(ast_t* child = ast_child(sub);
    child != NULL;
    child = ast_sibling(child))
  {
    if(is_x_sub_x(child, super, check_cap, NULL, opt))
      return errorframe_discard_if(true, &reasons);
  }

  isect_no_element_error(sub, super, &reasons, errorf, opt);
  return false;
}

// Limits for distributed_isect_sub_x. They don't depend on the order of the
// types.

// The most choices to check for one intersection.
#define DISTRIBUTE_MAX 1024

// If there are more choices than that, some can be impossible. This is the most
// types that an intersection can have for a search for those, which compares
// each type with all the others. It's also the most types that one can have if
// expand_isect_bounds adds to it.
#define DISTRIBUTE_TYPES_MAX 256

// The most types in the constraints of the type parameters in one intersection
// for expand_isect_bounds. The check can start again for each type parameter in
// a long chain of them, so this has to be small.
#define BOUNDS_MAX 64

// The most choices to check for an intersection with the bounds that
// expand_isect_bounds adds. Each choice has the type parameters and the members
// of their bounds.
#define BOUNDS_CHOICES_MAX 128

// Whether `type` is a union, or an intersection or an alias with one in it.
// This doesn't look into tuples, type arguments or the constraints of type
// parameters.
static bool has_union(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return true;

    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(has_union(c))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = count_unfolded(typealias_unfold(type));
      bool r = (unfolded != NULL) && has_union(unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  return false;
}

bool isect_has_union_part(ast_t* type)
{
  pony_assert(ast_id(type) == TK_ISECTTYPE);
  return has_union(type);
}

// Whether no value can have both the type `a` and the type `b`, because `a` is
// a class, a primitive, an actor or a struct, and `b` is another one or a trait
// that `a` doesn't provide. A type parameter `b` stands for its constraint.
// This doesn't compare methods.
static bool name_rules_out(ast_t* a, ast_t* b)
{
  if(ast_id(b) == TK_TYPEPARAMREF)
    b = typeparam_constraint(b);

  if((b == NULL) || (ast_id(a) != TK_NOMINAL) || !is_known(a))
    return false;

  return is_distinct_concrete_nominal(a, b) ||
    ((ast_id(b) == TK_NOMINAL) && !is_bare_cap_set(b) &&
      (ast_data(b) != NULL) && is_entity(a, TK_STRUCT) &&
      (ast_data(a) != ast_data(b))) ||
    ((ast_id(b) == TK_NOMINAL) && is_entity(b, TK_TRAIT) &&
      !entity_provides_def((ast_t*)ast_data(a), (ast_t*)ast_data(b)));
}

#define CONCRETE_MEMO_MAX 256

typedef struct concrete_memo_entry_t
{
  size_t hash_a;
  size_t hash_b;
  ast_t* a;
  ast_t* b;
  bool rules_out;
  bool stopped;
  bool sound_stopped;
} concrete_memo_entry_t;

typedef struct concrete_memo_t
{
  concrete_memo_entry_t* entries;
  size_t count;
  size_t size;
} concrete_memo_t;

static void concrete_memo_init(concrete_memo_t* memo)
{
  memo->entries = NULL;
  memo->count = 0;
  memo->size = 0;
}

static void concrete_memo_destroy(concrete_memo_t* memo)
{
  for(size_t i = 0; i < memo->count; i++)
  {
    ast_free_unattached(memo->entries[i].a);
    ast_free_unattached(memo->entries[i].b);
  }

  if(memo->entries != NULL)
    ponyint_pool_free_size(memo->size * sizeof(concrete_memo_entry_t),
      memo->entries);

  concrete_memo_init(memo);
}

static concrete_memo_entry_t* concrete_memo_find(concrete_memo_t* memo,
  ast_t* a, ast_t* b, size_t hash_a, size_t hash_b)
{
  for(size_t i = 0; i < memo->count; i++)
  {
    if((memo->entries[i].hash_a == hash_a) &&
      (memo->entries[i].hash_b == hash_b) &&
      type_same_tree(memo->entries[i].a, a) &&
      type_same_tree(memo->entries[i].b, b))
      return &memo->entries[i];
  }

  return NULL;
}

static void concrete_memo_add(concrete_memo_t* memo, ast_t* a, ast_t* b,
  size_t hash_a, size_t hash_b, bool rules_out, bool stopped,
  bool sound_stopped)
{
  if((memo == NULL) || (memo->count >= CONCRETE_MEMO_MAX))
    return;

  if(memo->count == memo->size)
  {
    size_t size = (memo->size == 0) ? 16 : (memo->size * 2);
    memo->entries = (concrete_memo_entry_t*)ponyint_pool_realloc_size(
      memo->size * sizeof(concrete_memo_entry_t),
      size * sizeof(concrete_memo_entry_t), memo->entries);
    memo->size = size;
  }

  concrete_memo_entry_t* entry = &memo->entries[memo->count++];
  entry->hash_a = hash_a;
  entry->hash_b = hash_b;
  entry->a = ast_dup(a);
  entry->b = ast_dup(b);
  entry->rules_out = rules_out;
  entry->stopped = stopped;
  entry->sound_stopped = sound_stopped;
}

// Whether no value can have both the type `a` and the type `b`, because `a` is
// a class, a primitive, an actor or a struct, and `b` is a type that it isn't a
// subtype of. A type parameter `a` or `b` stands for its constraint, and an
// arrow stands for its right side. False if it can't tell; sets `*stopped` if
// a closed check stopped, and sets `*sound_stopped` (if non-NULL) under
// sound_refutation when an open pair could not be proved to hold for every
// instantiation (`a <: b`). This ignores the capabilities of `a` and `b`, but
// not those in their type arguments.
static bool concrete_rules_out(ast_t* a, ast_t* b, bool* stopped,
  bool* sound_stopped, concrete_memo_t* memo, pass_opt_t* opt)
{
  if(ast_id(a) == TK_ARROW)
    a = viewed_type(a);

  if(ast_id(a) == TK_TYPEPARAMREF)
    a = typeparam_constraint(a);

  if((a != NULL) && (ast_id(a) == TK_ARROW))
    a = viewed_type(a);

  if(ast_id(b) == TK_ARROW)
    b = viewed_type(b);

  if(ast_id(b) == TK_TYPEPARAMREF)
    b = typeparam_constraint(b);

  if((b != NULL) && (ast_id(b) == TK_ARROW))
    b = viewed_type(b);

  if((a == NULL) || (b == NULL) || (ast_id(a) != TK_NOMINAL) || !is_known(a))
    return false;

  if(name_rules_out(a, b))
    return true;

  // Some type arguments can make `a` a subtype of `b`. Skip hashing and memo
  // lookup when open pairs cannot be cached or checked.
  bool open_pair = false;

  if(!sound_refutation || (sound_stopped == NULL))
  {
    if(!is_type_closed(a, opt) || !is_type_closed(b, opt))
      return false;
  }

  size_t hash_a = 0;
  size_t hash_b = 0;

  if(memo != NULL)
  {
    hash_a = type_tree_hash(a);
    hash_b = type_tree_hash(b);

    if(memo->count > 0)
    {
      concrete_memo_entry_t* hit = concrete_memo_find(memo, a, b, hash_a,
        hash_b);

      if(hit != NULL)
      {
        if(stopped != NULL)
          *stopped = *stopped || hit->stopped;

        if(sound_stopped != NULL)
          *sound_stopped = *sound_stopped || hit->sound_stopped;

        return hit->rules_out;
      }
    }
  }

  if(sound_refutation && (sound_stopped != NULL))
    open_pair = !is_type_closed(a, opt) || !is_type_closed(b, opt);

  if(open_pair)
  {
    stops_t before = stops_now();
    subtype_non_monotone_state_t saved = subtype_non_monotone_begin();
    bool always_sub = is_x_sub_x(a, b, CHECK_CAP_IGNORE, NULL, opt);
    subtype_non_monotone_end(saved);
    stops_restore(before);
    bool open_stopped = !always_sub;

    if(open_stopped)
      *sound_stopped = true;

    concrete_memo_add(memo, a, b, hash_a, hash_b, false, false, open_stopped);
    return false;
  }

  bool check_stopped = false;
  subtype_non_monotone_state_t saved = subtype_non_monotone_begin();
  bool never = subtype_never_related(a, b, is_subtype_ignore_cap_noting_guard,
    &check_stopped, opt);
  subtype_non_monotone_end(saved);

  if(stopped != NULL)
    *stopped = *stopped || check_stopped;

  concrete_memo_add(memo, a, b, hash_a, hash_b, never, check_stopped, false);
  return never;
}

static bool isect_has_subject_flag(ast_t* type)
{
  return ast_checkflag(type, AST_FLAG_MODIFIED_SUBJECT) ||
    ast_checkflag(type, AST_FLAG_ALIASED_SUBJECT);
}

// Adds the operands of the `&`, or of the `|`, in `type` to `list`, and those
// of the same operator nested in it (without flattening subject-flagged
// intersections). Without `repeats`, leaves out one that is written the same as
// an earlier one.
static astlist_t* written_operands(ast_t* type, bool repeats, astlist_t* list)
{
  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if((ast_id(c) == ast_id(type)) &&
      ((ast_id(c) != TK_ISECTTYPE) || !isect_has_subject_flag(c)))
    {
      list = written_operands(c, repeats, list);
      continue;
    }

    bool repeated = false;

    for(astlist_t* l = repeats ? NULL : list; !repeated && (l != NULL);
      l = astlist_next(l))
      repeated = type_written_same(astlist_data(l), c);

    if(!repeated)
      list = astlist_push(list, c);
  }

  return list;
}

// The size of a type once each alias in it is unfolded. A type that is there
// again through an alias counts again.
typedef struct
{
  // How many ways there are to choose one member from every union, or
  // DISTRIBUTE_MAX + 1 if there are more than DISTRIBUTE_MAX.
  uint32_t choices;

  // How many types that aren't a union or an intersection there are, or
  // DISTRIBUTE_TYPES_MAX + 1 if there are more than DISTRIBUTE_TYPES_MAX.
  uint32_t types;
} operand_size_t;

static uint32_t at_most(uint64_t value, uint32_t max)
{
  return (value > max) ? (max + 1) : (uint32_t)value;
}

// `sizes` has the result for each alias. With `repeats`, an operand that is
// written twice in one place counts twice, which is faster for a wide union.
static operand_size_t operand_size(ast_t* type, bool repeats,
  alias_memo_t** sizes)
{
  // One memo entry holds both numbers.
  const uint32_t bits = 16;
  pony_assert(DISTRIBUTE_MAX < ((1 << bits) - 1));
  pony_assert(DISTRIBUTE_TYPES_MAX < ((1 << (31 - bits)) - 1));

  token_id id = ast_id(type);

  if(id == TK_TYPEALIASREF)
  {
    const void* known;

    if(alias_memo_get(*sizes, type, &known))
    {
      uint32_t packed = (uint32_t)(uintptr_t)known;
      return (operand_size_t){packed & (uint32_t)((1 << bits) - 1),
        packed >> bits};
    }

    // If no type argument has a union or an intersection in it, the alias's
    // body is at least as large as the unfolded type, and there's no copy to
    // make. A constraint has no viewpoint, so no union is hidden in one. The
    // body of a recursive alias can have `type` in it again, so measuring a
    // type argument that names one might never end. Unfolding ends, because the
    // alias can only name itself inside another type.
    AST_GET_CHILDREN(type, id_node, typeargs);
    bool one_each = !typealias_names_recursive(typeargs);

    for(ast_t* arg = ast_child(typeargs); one_each && (arg != NULL);
      arg = ast_sibling(arg))
      one_each = operand_size(arg, repeats, sizes).types == 1;

    ast_t* unfolded = one_each ? NULL : counted_unfold(type);
    ast_t* body = one_each ? typealias_body((ast_t*)ast_data(type)) : unfolded;
    operand_size_t size = (body != NULL) ?
      operand_size(body, repeats, sizes) : (operand_size_t){1, 1};
    ast_free_unattached(unfolded);
    alias_memo_add(sizes, type,
      (const void*)(uintptr_t)((size.types << bits) | size.choices));
    return size;
  }

  if((id != TK_UNIONTYPE) && (id != TK_ISECTTYPE))
    return (operand_size_t){1, 1};

  operand_size_t size = {(id == TK_UNIONTYPE) ? 0u : 1u, 0};
  astlist_t* operands = written_operands(type, repeats, NULL);

  for(astlist_t* l = operands; l != NULL; l = astlist_next(l))
  {
    operand_size_t part = operand_size(astlist_data(l), repeats, sizes);
    uint64_t choices = (id == TK_UNIONTYPE) ?
      ((uint64_t)size.choices + part.choices) :
      ((uint64_t)size.choices * part.choices);
    size.choices = at_most(choices, DISTRIBUTE_MAX);
    size.types = at_most((uint64_t)size.types + part.types,
      DISTRIBUTE_TYPES_MAX);
  }

  astlist_free(operands);
  return size;
}

// Whether each operand of `a` is one of `b`. A type that isn't a union or an
// intersection is its only operand.
static bool operands_in(ast_t* a, ast_t* b)
{
  bool a_list = (ast_id(a) == TK_UNIONTYPE) || (ast_id(a) == TK_ISECTTYPE);
  bool b_list = (ast_id(b) == TK_UNIONTYPE) || (ast_id(b) == TK_ISECTTYPE);

  for(ast_t* c = a_list ? ast_child(a) : a; c != NULL;
    c = a_list ? ast_sibling(c) : NULL)
  {
    bool found = false;

    for(ast_t* d = b_list ? ast_child(b) : b; !found && (d != NULL);
      d = b_list ? ast_sibling(d) : NULL)
      found = type_same_tree(c, d);

    if(!found)
      return false;
  }

  return true;
}

// Whether `list` means the same without its operand `operand`. In
// `A & (A | B)`, and in `A | (A & B)`, only `A` matters. `A` can be a list of
// the same kind, and then its operands are in `list`.
static bool is_redundant_operand(ast_t* list, ast_t* operand)
{
  for(ast_t* c = ast_child(list); c != NULL; c = ast_sibling(c))
  {
    if((c != operand) && operands_in(c, operand))
      return true;
  }

  if((ast_id(operand) != TK_UNIONTYPE) && (ast_id(operand) != TK_ISECTTYPE))
    return false;

  for(ast_t* part = ast_child(operand); part != NULL; part = ast_sibling(part))
  {
    if((ast_id(part) == ast_id(list)) && operands_in(part, list))
      return true;
  }

  return false;
}

// Appends `operand` to `list`, and removes redundant operands. Takes over
// `operand`.
static void add_operand(ast_t* list, ast_t* operand)
{
  ast_append(list, operand);

  if(is_redundant_operand(list, operand))
  {
    ast_remove(operand);
    return;
  }

  ast_t* next;

  for(ast_t* c = ast_child(list); c != operand; c = next)
  {
    next = ast_sibling(c);

    // One that isn't a list can only be the same as `operand`, and then
    // `operand` was redundant.
    if(((ast_id(c) == TK_UNIONTYPE) || (ast_id(c) == TK_ISECTTYPE)) &&
      is_redundant_operand(list, c))
      ast_remove(c);
  }
}

// The simplified form of each alias that simplify has unfolded.
typedef struct
{
  alias_memo_t* memo;
  astlist_t* trees;
} alias_forms_t;

// `type` with its aliases outside nominal types unfolded. Its unions and
// intersections have no redundant operands. Each has at least two operands, and
// none of its own kind. The caller frees the result.
static ast_t* simplify(ast_t* type, alias_forms_t* forms)
{
  token_id id = ast_id(type);

  if(id == TK_TYPEALIASREF)
  {
    const void* known;

    if(alias_memo_get(forms->memo, type, &known))
      return ast_dup((ast_t*)known);

    ast_t* unfolded = counted_unfold(type);

    if(unfolded == NULL)
      return ast_dup(type);

    ast_t* form = simplify(unfolded, forms);
    ast_free_unattached(unfolded);
    alias_memo_add(&forms->memo, type, form);
    forms->trees = astlist_push(forms->trees, form);
    return ast_dup(form);
  }

  if(((id != TK_UNIONTYPE) && (id != TK_ISECTTYPE)) ||
    ((id == TK_ISECTTYPE) && isect_has_subject_flag(type)))
    return ast_dup(type);

  ast_t* list = ast_from(type, id);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    ast_t* operand = simplify(c, forms);

    if((ast_id(operand) != id) ||
      ((id == TK_ISECTTYPE) && isect_has_subject_flag(operand)))
    {
      add_operand(list, operand);
      continue;
    }

    for(ast_t* o = ast_pop(operand); o != NULL; o = ast_pop(operand))
      add_operand(list, o);

    ast_free_unattached(operand);
  }

  if(ast_childcount(list) != 1)
    return list;

  ast_t* only = ast_pop(list);
  ast_free_unattached(list);
  return only;
}

// simplify for a whole type.
static ast_t* simplified(ast_t* type)
{
  alias_forms_t forms = {alias_memo_create(), NULL};
  ast_t* types = simplify(type, &forms);
  alias_memo_free(forms.memo);

  while(forms.trees != NULL)
  {
    ast_t* form;
    forms.trees = astlist_pop(forms.trees, &form);
    ast_free_unattached(form);
  }

  return types;
}

// Whether no value can have both the types `a` and `b`, which simplify made.
// False if it can't tell.
static bool operands_rule_out(ast_t* a, ast_t* b, concrete_memo_t* memo,
  pass_opt_t* opt)
{
  if(ast_id(a) == TK_ISECTTYPE)
  {
    for(ast_t* c = ast_child(a); c != NULL; c = ast_sibling(c))
    {
      if(operands_rule_out(c, b, memo, opt))
        return true;
    }

    return false;
  }

  if(ast_id(a) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(a); c != NULL; c = ast_sibling(c))
    {
      if(!operands_rule_out(c, b, memo, opt))
        return false;
    }

    return true;
  }

  if((ast_id(b) == TK_ISECTTYPE) || (ast_id(b) == TK_UNIONTYPE))
    return operands_rule_out(b, a, memo, opt);

  return concrete_rules_out(a, b, NULL, NULL, memo, opt) ||
    concrete_rules_out(b, a, NULL, NULL, memo, opt);
}

// Removes each member of a union in `isect`, which simplify made, that another
// operand of `isect` rules out.
static void drop_impossible_members(ast_t* isect, pass_opt_t* opt)
{
  // The members that others are compared with are the same ones for every
  // order, because nothing is removed before the end.
  astlist_t* impossible = NULL;
  concrete_memo_t memo;
  concrete_memo_init(&memo);

  for(ast_t* u = ast_child(isect); u != NULL; u = ast_sibling(u))
  {
    if(ast_id(u) != TK_UNIONTYPE)
      continue;

    for(ast_t* m = ast_child(u); m != NULL; m = ast_sibling(m))
    {
      bool possible = true;

      for(ast_t* other = ast_child(isect); possible && (other != NULL);
        other = ast_sibling(other))
        possible = (other == u) || !operands_rule_out(m, other, &memo, opt);

      if(!possible)
        impossible = astlist_push(impossible, m);
    }
  }

  concrete_memo_destroy(&memo);

  for(astlist_t* l = impossible; l != NULL; l = astlist_next(l))
    ast_remove(astlist_data(l));

  astlist_free(impossible);
}

// The intersection that is being compared as a constraint, with the
// capabilities of its members combined. It can also be a choice from the unions
// of one. is_isect_sub_x gets it again as `sub` for each member of a union in
// `super`, and doesn't have to combine them again.
//
// The answer has to be the same as if it did, because it can be kept for
// another check. That is also true for an intersection that is a member of this
// one, maybe through an alias, if `combined_constraint_can_reuse_child` is
// true: a type argument can fit this one, so it can fit the member, and the
// member has no other capabilities than those that all members allow. It isn't
// true for a member of a union, because no type argument has to fit that.
typedef struct
{
  ast_t* type;

  // Whether ponyc can't tell if a type argument fits or cap combination hit a
  // size limit. Then the result can be true, but not definite false.
  bool base_uncertain;

  // Whether inhabitability was not proved (for example, FITS_SOME_UNCERTAIN or
  // BOUNDS_OVERFLOWED); affects stop recording under sound_refutation on
  // failure only.
  bool sound_uncertain;

  // Whether pre-distribution cap combination dropped precision that choice
  // distribution can still recover (stored independent of `super`).
  bool imp_other;
  bool imp_tp_cap;

  bounds_state_t bounds_state;
} combined_constraint_t;

static __pony_thread_local combined_constraint_t combined_constraint =
  {NULL, false, false, false, false, BOUNDS_UNTRIED};

typedef struct
{
  ast_t* sub;
  bool computed;
  bool inhabited;
} sub_fits_cache_t;

static __pony_thread_local sub_fits_cache_t sub_fits_cache =
  {NULL, false, true};

typedef struct
{
  ast_t* sub;
  check_cap_t check_cap;
} no_union_bounds_t;

static __pony_thread_local no_union_bounds_t no_union_bounds =
  {NULL, CHECK_CAP_SUB};

static bool combined_constraint_can_reuse_child(
  const combined_constraint_t* c)
{
  return !c->base_uncertain && !c->imp_other && !c->imp_tp_cap &&
    (c->bounds_state == BOUNDS_EXPANDED);
}

static bool super_needs_tp_cap(ast_t* super)
{
  return (super != NULL) && (type_has_typeparamref(super) ||
    type_contains_thistype(super) || (ast_id(super) == TK_ARROW));
}

static bool caps_imprecise_for_super(bool imp_other, bool imp_tp_cap,
  bounds_state_t bounds_state, ast_t* super)
{
  return imp_other ||
    (imp_tp_cap &&
      ((bounds_state != BOUNDS_EXPANDED) || super_needs_tp_cap(super)));
}

typedef struct
{
  // NULL with `find_possible`.
  ast_t* super;
  check_cap_t check_cap;
  pass_opt_t* opt;

  // The result for the choices that count.
  parts_check_t check;

  // Whether to combine the capabilities of the types in each choice.
  bool combine_caps;

  // Whether to end at the first possible choice, without a comparison.
  bool find_possible;

  // Whether any of the choices counts.
  bool possible;

  // With `find_possible`, whether a choice counted only as FITS_SOME_UNCERTAIN.
  bool possible_uncertain;

  // With `find_possible`, whether it can't tell if one of the choices counts.
  bool unknown;

  // With `find_possible`, the walk that this is a part of. NULL starts one.
  fits_walk_t* walk;

  // Whether a closed check of two types in the intersection so far stopped
  // without an answer. A value that has both might not exist then.
  bool stopped;

  // Whether an open concrete_rules_out pair stopped under sound_refutation.
  bool stopped_sound;

  // Bound-expansion state of the intersection being distributed.
  bounds_state_t bounds_state;

  // Per-call cache of concrete_rules_out results.
  concrete_memo_t* memo;
} distribute_t;

// Whether a member of the intersection `sub` is a subtype of `super` by itself.
static bool any_member_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  pass_opt_t* opt)
{
  stops_t stops = stops_now();

  for(ast_t* child = ast_child(sub); child != NULL; child = ast_sibling(child))
  {
    if(is_x_sub_x(child, super, check_cap, NULL, opt))
    {
      stops_restore(stops);
      return true;
    }
  }

  return false;
}

typedef enum
{
  ISECT_SIZE_UNKNOWN,
  ISECT_SIZE_SMALL,
  ISECT_SIZE_LARGE
} isect_size_hint_t;

// constraint_fits for a choice of one member from each union. This only checks
// what a tuple in it needs, and check_choices checks the rest.
static fits_t choice_fits(ast_t* isect, fits_walk_t* walk, pass_opt_t* opt);

static ast_t* expand_isect_bounds(ast_t* sub, check_cap_t check_cap,
  bool* overflow, bool* imprecise_out, isect_size_hint_t known_small,
  uint32_t* choices_out, astlist_t* skip_tps, pass_opt_t* opt);

// Whether an un-combined intersection (`CHECK_CAP_SUB` / `CHECK_CAP_IGNORE`) is
// definitely inhabited and has exact combined capabilities under
// sound_refutation. When `super != NULL`, `imprecise_tp_cap` is filtered via
// `caps_imprecise_for_super`; when `super == NULL`, any imprecision rejects.
static bool isect_is_inhabited_exact(ast_t* isect,
  bounds_state_t bounds_state, ast_t* super, bool is_single_choice,
  fits_walk_t* walk, pass_opt_t* opt)
{
  if((bounds_state == BOUNDS_OVERFLOWED) || isect_has_subject_flag(isect))
    return false;

  ast_t* bounded = NULL;
  bounds_state_t eff_state = bounds_state;
  bool expanded_bounds = false;

  if((bounds_state == BOUNDS_UNTRIED) && type_has_typeparamref(isect))
  {
    bool overflow = false;
    bool imprecise = false;
    bounded = expand_isect_bounds(isect, CHECK_CAP_EQ, &overflow, &imprecise,
      ISECT_SIZE_UNKNOWN, NULL, (walk != NULL) ? walk->typeparams : NULL, opt);

    if(overflow || imprecise)
    {
      ast_free_unattached(bounded);
      return false;
    }

    eff_state = BOUNDS_EXPANDED;
    expanded_bounds = (bounded != NULL);
  }

  ast_t* work = (bounded != NULL) ? bounded : isect;
  ast_t* combined = NULL;
  bool imp_other = false;
  bool imp_tp_cap = false;
  combine_caps_t caps = typeparam_combine_constraint_caps_ex(work, &combined,
    &imp_other, &imp_tp_cap);
  bool cap_uncertain = (super != NULL) ?
    caps_imprecise_for_super(imp_other, imp_tp_cap, eff_state, super) :
    (imp_other || imp_tp_cap);
  bool ok = !cap_uncertain && (caps == COMBINE_CAPS_SAME);

  if(ok)
  {
    fits_walk_t start = {NULL, 0};
    fits_walk_t* active_walk = (walk != NULL) ? walk : &start;

    if(!is_single_choice || expanded_bounds)
      ok = (constraint_fits(work, BOUNDS_EXPANDED, true, active_walk, opt) ==
        FITS_SOME);
    else
      ok = (choice_fits(work, active_walk, opt) == FITS_SOME);
  }

  ast_free_unattached(combined);
  ast_free_unattached(bounded);
  return ok;
}

// Checks, for each choice of one operand from every union in `types`, that
// `isect` with the chosen types added is a subtype of `d->super`. A choice that
// no value can have doesn't count. With `d->combine_caps`, a choice without a
// common capability doesn't count either. With `d->find_possible`, this only
// looks for a choice that counts. Returns false if the check ends here.
static bool check_choices(distribute_t* d, ast_t* isect, astlist_t* types)
{
  if(types == NULL)
  {
    ast_t* combined = NULL;
    bool imp_other = false;
    bool imp_tp_cap = false;
    combine_caps_t caps = d->combine_caps ?
      typeparam_combine_constraint_caps_ex(isect, &combined, &imp_other,
        &imp_tp_cap) : COMBINE_CAPS_SAME;

    if(caps == COMBINE_CAPS_IMPOSSIBLE)
      return true;

    fits_walk_t start = {NULL, 0};
    fits_t fits = d->combine_caps ?
      choice_fits((combined != NULL) ? combined : isect,
        (d->walk != NULL) ? d->walk : &start, d->opt) : FITS_SOME;

    if(fits == FITS_NONE)
    {
      ast_free_unattached(combined);
      return true;
    }

    bool cap_uncertain = d->combine_caps && sound_refutation &&
      caps_imprecise_for_super(imp_other, imp_tp_cap, d->bounds_state,
        d->super);
    bool base_uncertain = d->stopped || (fits == FITS_UNKNOWN) ||
      (caps == COMBINE_CAPS_TOO_LARGE);
    bool sound_uncertain = sound_refutation && (d->stopped_sound ||
      (fits == FITS_SOME_UNCERTAIN) || cap_uncertain);

    if(d->find_possible)
    {
      ast_free_unattached(combined);

      if(base_uncertain)
        d->unknown = true;
      else if(sound_uncertain)
        d->possible_uncertain = true;
      else
        d->possible = true;

      return base_uncertain || sound_uncertain;
    }

    if(combined != NULL)
      isect = combined;

    combined_constraint_t outer = combined_constraint;

    if(d->combine_caps)
    {
      combined_constraint.type = isect;
      combined_constraint.base_uncertain = base_uncertain;
      combined_constraint.sound_uncertain = sound_uncertain;
      combined_constraint.imp_other = false;
      combined_constraint.imp_tp_cap = false;
      combined_constraint.bounds_state = d->bounds_state;
    }

    d->possible = true;
    stops_t before = stops_now();

    // For a union, isect_members_sub_x first compares the whole intersection
    // with each of its members, which can be many.
    bool ok = ((ast_id(d->super) == TK_UNIONTYPE) &&
      any_member_sub_x(isect, d->super, d->check_cap, d->opt)) ||
      isect_members_sub_x(isect, d->super, d->check_cap, NULL, d->opt);

    if(ok)
    {
      stops_restore(before);
    } else if(base_uncertain) {
      subtype_record_no_answer(false);
    } else if(sound_uncertain && !stopped_since(before)) {
      subtype_record_refutation_stop();
    } else if(!d->combine_caps && sound_refutation && !stopped_since(before)) {
      stops_t fit_before = stops_now();
      bool inhabited = isect_is_inhabited_exact(isect, d->bounds_state,
        d->super, true, d->walk, d->opt);
      stops_restore(fit_before);

      if(!inhabited)
        subtype_record_refutation_stop();
    }

    combined_constraint = outer;
    ast_free_unattached(combined);
    return parts_check_add(&d->check, ok);
  }

  ast_t* type = astlist_data(types);
  astlist_t* rest = astlist_next(types);
  bool go_on = true;

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(type); go_on && (c != NULL); c = ast_sibling(c))
    {
      ast_t* ignored;
      astlist_t* with = astlist_push(rest, c);
      go_on = check_choices(d, isect, with);
      astlist_pop(with, &ignored);
    }

    return go_on;
  }

  if((ast_id(type) == TK_ISECTTYPE) && !isect_has_subject_flag(type))
  {
    astlist_t* with = rest;

    // Push union children first and non-union children second so non-unions
    // pop first and prune impossible branches before union branching.
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    {
      if(ast_id(c) == TK_UNIONTYPE)
        with = astlist_push(with, c);
    }

    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    {
      if(ast_id(c) != TK_UNIONTYPE)
        with = astlist_push(with, c);
    }

    go_on = check_choices(d, isect, with);

    while(with != rest)
    {
      ast_t* ignored;
      with = astlist_pop(with, &ignored);
    }

    return go_on;
  }

  bool stopped = d->stopped;
  bool stopped_sound = d->stopped_sound;
  bool possible = true;

  for(ast_t* m = ast_child(isect); possible && (m != NULL);
    m = ast_sibling(m))
  {
    possible = !concrete_rules_out(m, type, &d->stopped, &d->stopped_sound,
      d->memo, d->opt) &&
      !concrete_rules_out(type, m, &d->stopped, &d->stopped_sound, d->memo,
        d->opt);
  }

  if(possible)
  {
    ast_t* added = ast_append(isect, ast_dup(type));
    go_on = check_choices(d, isect, rest);
    ast_remove(added);
  }

  d->stopped = stopped;
  d->stopped_sound = stopped_sound;
  return go_on;
}

// Adds types in `type` to `isect`. Without `unions`, those that are outside its
// unions. With `unions`, those of the first member of each union that a value
// with the types in `isect` can have. False if one of the types can't be
// added, or if it can't tell.
static bool add_possible_choice(ast_t* type, ast_t* isect, bool unions,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      if(!unions)
        return true;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        size_t count = ast_childcount(isect);

        if(add_possible_choice(c, isect, false, opt) &&
          add_possible_choice(c, isect, true, opt))
          return true;

        while(ast_childcount(isect) > count)
          ast_remove(ast_childidx(isect, count));
      }

      return false;

    case TK_ISECTTYPE:
      if(isect_has_subject_flag(type))
        break;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!add_possible_choice(c, isect, unions, opt))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(type);
      bool ok = (unfolded != NULL) &&
        add_possible_choice(unfolded, isect, unions, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  if(unions)
    return true;

  for(ast_t* m = ast_child(isect); m != NULL; m = ast_sibling(m))
  {
    bool stopped = false;
    bool sound_stopped = false;

    if(concrete_rules_out(m, type, &stopped, &sound_stopped, NULL, opt) ||
      concrete_rules_out(type, m, &stopped, &sound_stopped, NULL, opt) ||
      stopped || sound_stopped)
      return false;
  }

  ast_append(isect, ast_dup(type));
  return true;
}

// Whether `sub` isn't a subtype of `super` because of one choice, the first one
// that add_possible_choice finds. False if that doesn't show it.
static bool one_choice_fails(ast_t* sub, ast_t* super, check_cap_t check_cap,
  bool combine_caps, bounds_state_t bounds_state, pass_opt_t* opt)
{
  stops_t stops = stops_now();
  ast_t* isect = ast_from(sub, TK_ISECTTYPE);
  bool fails = add_possible_choice(sub, isect, false, opt) &&
    add_possible_choice(sub, isect, true, opt);

  if(fails && combine_caps)
  {
    ast_t* combined;
    bool imp_other = false;
    bool imp_tp_cap = false;
    combine_caps_t caps = typeparam_combine_constraint_caps_ex(isect,
      &combined, &imp_other, &imp_tp_cap);
    bool cap_uncertain = sound_refutation &&
      caps_imprecise_for_super(imp_other, imp_tp_cap, bounds_state, super);
    fails = !cap_uncertain &&
      ((caps == COMBINE_CAPS_SAME) || (caps == COMBINE_CAPS_CHANGED));

    if(combined != NULL)
    {
      ast_free_unattached(isect);
      isect = combined;
    }

    fits_walk_t walk = {NULL, 0};
    fails = fails && (choice_fits(isect, &walk, opt) == FITS_SOME);
  } else if(fails && sound_refutation) {
    fails = isect_is_inhabited_exact(isect, bounds_state, super, true, NULL,
      opt);
  }

  if(fails)
  {
    combined_constraint_t outer = combined_constraint;

    if(combine_caps)
    {
      combined_constraint.type = isect;
      combined_constraint.base_uncertain = false;
      combined_constraint.sound_uncertain = false;
      combined_constraint.imp_other = false;
      combined_constraint.imp_tp_cap = false;
      combined_constraint.bounds_state = bounds_state;
    }

    bool ok = ((ast_id(super) == TK_UNIONTYPE) &&
      any_member_sub_x(isect, super, check_cap, opt)) ||
      isect_members_sub_x(isect, super, check_cap, NULL, opt);
    fails = !ok && !stopped_since(stops);
    combined_constraint = outer;
  }

  stops_restore(stops);
  ast_free_unattached(isect);
  return fails;
}

static bool isect_has_bound_rec(ast_t* isect, ast_t* bound,
  alias_memo_t** seen, size_t* steps)
{
  if(++(*steps) > DISTRIBUTE_TYPES_MAX)
    return false;

  switch(ast_id(bound))
  {
    case TK_TYPEALIASREF:
    {
      if(isect_has_member(isect, bound))
        return true;

      const void* known;

      if(alias_memo_get(*seen, bound, &known))
        return known != NULL;

      ast_t* unfolded = counted_unfold(bound);
      bool r = (unfolded != NULL) &&
        isect_has_bound_rec(isect, unfolded, seen, steps);
      ast_free_unattached(unfolded);
      alias_memo_add(seen, bound, r ? (const void*)1 : NULL);
      return r;
    }

    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(bound); c != NULL; c = ast_sibling(c))
      {
        if(isect_has_bound_rec(isect, c, seen, steps))
          return true;
      }

      return false;

    case TK_ISECTTYPE:
      if(isect_has_subject_flag(bound))
        return isect_has_member(isect, bound);

      for(ast_t* c = ast_child(bound); c != NULL; c = ast_sibling(c))
      {
        if(!isect_has_bound_rec(isect, c, seen, steps))
          return false;
      }

      return true;

    default: {}
  }

  return isect_has_member(isect, bound);
}

// Whether `isect` has one member of each union in `bound` and all members of
// each intersection in it, written the same. Then each value of `isect` fits
// `bound`.
static bool isect_has_bound(ast_t* isect, ast_t* bound)
{
  alias_memo_t* seen = NULL;
  size_t steps = 0;
  bool r = isect_has_bound_rec(isect, bound, &seen, &steps);
  alias_memo_free(seen);
  return r;
}

static void isect_append_flat(ast_t* dst, ast_t* bound)
{
  if((ast_id(bound) == TK_ISECTTYPE) && !isect_has_subject_flag(bound))
  {
    for(ast_t* c = ast_child(bound); c != NULL; c = ast_sibling(c))
      isect_append_flat(dst, c);

    return;
  }

  if(!isect_has_member(dst, bound))
    ast_append(dst, ast_dup(bound));
}

static void isect_append_prefix_member(ast_t* dst, ast_t* member)
{
  if((ast_id(member) == TK_ISECTTYPE) && !isect_has_subject_flag(member))
  {
    for(ast_t* c = ast_child(member); c != NULL; c = ast_sibling(c))
      isect_append_prefix_member(dst, c);

    return;
  }

  ast_append(dst, ast_dup(member));
}

// Copy the prefix of `src` up to `stop` into a fresh TK_ISECTTYPE without
// quadratic deduplication scans over already-unique prefix members.
static ast_t* isect_copy_prefix(ast_t* src, ast_t* stop)
{
  ast_t* dst = ast_from(src, TK_ISECTTYPE);

  for(ast_t* prev = ast_child(src); prev != stop; prev = ast_sibling(prev))
    isect_append_prefix_member(dst, prev);

  return dst;
}

static ast_t* isect_with_bounds(ast_t* type, ast_t* isect,
  check_cap_t check_cap, const isect_path_t* path, astlist_t* skip_tps,
  size_t* budget, bool* overflow, bool* imprecise_out, pass_opt_t* opt);

// Expand the upper bound of `tp` (a TK_TYPEPARAMREF) if not already met by
// `host1` or `host2`. Returns an owned AST to append (or NULL if nothing was
// added, `tp`'s root is in `skip_tps`, or `*overflow` was set). Records
// imprecision in `*imprecise_out` when an upper bound loses precision or a
// `skip_tps` entry is skipped, without discarding a valid non-NULL upper bound.
static ast_t* expand_isect_typeparam(ast_t* tp, ast_t* host1, ast_t* host2,
  check_cap_t check_cap, const isect_path_t* path, astlist_t* skip_tps,
  size_t* budget, bool* overflow, bool* imprecise_out, pass_opt_t* opt)
{
  if(path != NULL)
  {
    if(*budget == 0)
    {
      *overflow = true;
      return NULL;
    }

    (*budget)--;
  }

  ast_t* def = typeparam_root((ast_t*)ast_data(tp));

  if(isect_path_has(path, def))
    return NULL;

  if((skip_tps != NULL) && (astlist_find(skip_tps, def) != NULL))
  {
    *imprecise_out = true;
    return NULL;
  }

  bool owned = false;
  bool imprecise = false;
  ast_t* upper = upper_bound_for_check(tp, check_cap, &owned, &imprecise, opt);

  if(imprecise)
    *imprecise_out = true;

  if(upper == NULL)
    return NULL;

  bool met = type_written_same(tp, upper) ||
    ((host1 != NULL) && isect_has_bound(host1, upper)) ||
    ((host2 != NULL) && isect_has_bound(host2, upper));
  ast_t* out = NULL;

  if(!met)
  {
    isect_path_t here = {def, path};
    ast_t* expanded = isect_with_bounds(upper, NULL, check_cap, &here, skip_tps,
      budget, overflow, imprecise_out, opt);

    if(*overflow)
    {
      ast_free_unattached(expanded);

      if(owned)
        ast_free_unattached(upper);

      return NULL;
    }

    out = (expanded != NULL) ? expanded : (owned ? upper : ast_dup(upper));

    if(out == upper)
      owned = false;
  }

  if(owned)
    ast_free_unattached(upper);

  return out;
}

// Expand type-parameter upper bounds inline across an intersection so choices
// from their unions can be distributed together. Sets `*overflow` and returns
// NULL if the leaf budget, alias unfolding, or subject-flagged intersection
// cuts off; sets `*imprecise_out` if any upper bound lost precision or a
// `skip_tps` entry was skipped. Returns NULL with `*overflow == false` when no
// bound needed to be added.
static ast_t* isect_with_bounds(ast_t* type, ast_t* isect,
  check_cap_t check_cap, const isect_path_t* path, astlist_t* skip_tps,
  size_t* budget, bool* overflow, bool* imprecise_out, pass_opt_t* opt)
{
  if(*overflow)
    return NULL;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
    {
      if(isect_has_subject_flag(type))
      {
        if(type_has_typeparamref(type))
          *overflow = true;

        return NULL;
      }

      ast_t* result = NULL;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(ast_id(c) == TK_TYPEPARAMREF)
        {
          ast_t* bound = expand_isect_typeparam(c, type, result, check_cap,
            path, skip_tps, budget, overflow, imprecise_out, opt);

          if(*overflow)
          {
            ast_free_unattached(bound);
            ast_free_unattached(result);
            return NULL;
          }

          if(bound != NULL)
          {
            if(result == NULL)
              result = isect_copy_prefix(type, c);

            isect_append_flat(result, c);
            isect_append_flat(result, bound);
            ast_free_unattached(bound);
          }
          else if(result != NULL)
          {
            isect_append_flat(result, c);
          }

          continue;
        }

        ast_t* with = isect_with_bounds(c, (result != NULL) ? result : type,
          check_cap, path, skip_tps, budget, overflow, imprecise_out, opt);

        if(*overflow)
        {
          ast_free_unattached(with);
          ast_free_unattached(result);
          return NULL;
        }

        if(with != NULL)
        {
          if(result == NULL)
            result = isect_copy_prefix(type, c);

          isect_append_flat(result, with);
          ast_free_unattached(with);
        }
        else if(result != NULL)
        {
          isect_append_flat(result, c);
        }
      }

      return result;
    }

    case TK_UNIONTYPE:
    {
      ast_t* result = NULL;
      ast_t* dst = NULL;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        ast_t* with = isect_with_bounds(c, NULL, check_cap, path, skip_tps,
          budget, overflow, imprecise_out, opt);

        if(*overflow)
        {
          ast_free_unattached(with);
          ast_free_unattached(result);
          return NULL;
        }

        if(with != NULL)
        {
          if(result == NULL)
          {
            result = ast_dup(type);
            dst = ast_child(result);

            for(ast_t* p = ast_child(type); p != c; p = ast_sibling(p))
              dst = ast_sibling(dst);
          }

          ast_t* next_dst = ast_sibling(dst);
          ast_replace(&dst, with);
          dst = next_dst;
        }
        else if(dst != NULL)
        {
          dst = ast_sibling(dst);
        }
      }

      return result;
    }

    case TK_TYPEALIASREF:
    {
      if(!type_has_typeparamref(type))
      {
        if(path != NULL)
        {
          alias_memo_t* sizes = NULL;
          size_t types = operand_size(type, true, &sizes).types;
          alias_memo_free(sizes);

          if(types > *budget)
          {
            *overflow = true;
            return NULL;
          }

          *budget -= types;
        }

        return NULL;
      }

      ast_t* unfolded = counted_unfold(type);

      if(unfolded == NULL)
      {
        *overflow = true;
        return NULL;
      }

      ast_t* result = isect_with_bounds(unfolded, isect, check_cap, path,
        skip_tps, budget, overflow, imprecise_out, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* bound = expand_isect_typeparam(type, isect, NULL, check_cap, path,
        skip_tps, budget, overflow, imprecise_out, opt);

      if(bound == NULL)
        return NULL;

      ast_t* result = ast_from(type, TK_ISECTTYPE);
      isect_append_flat(result, type);
      isect_append_flat(result, bound);
      ast_free_unattached(bound);
      return result;
    }

    default:
      if(path != NULL)
      {
        if(*budget == 0)
          *overflow = true;
        else
          (*budget)--;
      }

      return NULL;
  }
}

// Expand type-parameter bounds in `sub`, bounded by DISTRIBUTE_TYPES_MAX,
// BOUNDS_MAX, and BOUNDS_CHOICES_MAX. Sets `*overflow = true` and returns NULL
// if any limit is hit; sets `*imprecise_out = true` if any upper bound lost
// precision or a type parameter in `skip_tps` was skipped. `known_small`
// indicates whether `sub` is already known to fit within DISTRIBUTE_TYPES_MAX
// types.
static ast_t* expand_isect_bounds(ast_t* sub, check_cap_t check_cap,
  bool* overflow, bool* imprecise_out, isect_size_hint_t known_small,
  uint32_t* choices_out, astlist_t* skip_tps, pass_opt_t* opt)
{
  *overflow = false;

  if(imprecise_out != NULL)
    *imprecise_out = false;

  if(choices_out != NULL)
    *choices_out = 0;

  bool small;

  if(known_small != ISECT_SIZE_UNKNOWN)
  {
    small = (known_small == ISECT_SIZE_SMALL);
  } else {
    alias_memo_t* sizes = NULL;
    small = operand_size(sub, true, &sizes).types <= DISTRIBUTE_TYPES_MAX;
    alias_memo_free(sizes);
  }

  if(!small)
  {
    *overflow = true;
    return NULL;
  }

  size_t budget = BOUNDS_MAX;
  bool local_imprecise = false;
  ast_t* bounded = isect_with_bounds(sub, NULL, check_cap, NULL, skip_tps,
    &budget, overflow, &local_imprecise, opt);

  if(imprecise_out != NULL)
    *imprecise_out = local_imprecise;

  if(*overflow)
  {
    ast_free_unattached(bounded);
    return NULL;
  }

  if(bounded != NULL)
  {
    alias_memo_t* b_sizes = NULL;
    uint32_t choices = operand_size(bounded, true, &b_sizes).choices;
    alias_memo_free(b_sizes);

    if(choices > BOUNDS_CHOICES_MAX)
    {
      ast_free_unattached(bounded);
      *overflow = true;
      return NULL;
    }

    if(choices_out != NULL)
      *choices_out = choices;
  }

  return bounded;
}

// distributed_isect_sub_x without adding the bounds of the type parameters in
// `sub`.
static bool choices_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  bool combine_caps, bounds_state_t bounds_state, bool* checked,
  isect_size_hint_t* small_out, pass_opt_t* opt)
{
  alias_memo_t* sizes = NULL;
  operand_size_t size = operand_size(sub, true, &sizes);
  alias_memo_free(sizes);

  if(small_out != NULL)
    *small_out = (size.types <= DISTRIBUTE_TYPES_MAX) ?
      ISECT_SIZE_SMALL : ISECT_SIZE_LARGE;

  // Without a union, the check of the members is enough.
  if(size.choices < 2)
    return false;

  // A type parameter is compared with each member of a union, so most checks of
  // a wide union fail, and most of them for any choice. If there can be too many
  // choices, the answer must not depend on which one is first.
  if((size.choices <= DISTRIBUTE_MAX) &&
    one_choice_fails(sub, super, check_cap, combine_caps, bounds_state, opt))
  {
    *checked = true;
    return false;
  }

  sizes = NULL;
  size = operand_size(sub, false, &sizes);
  alias_memo_free(sizes);

  // Whether to look for impossible members first.
  bool drop = size.choices > DISTRIBUTE_MAX;

  if(drop && (size.types > DISTRIBUTE_TYPES_MAX))
  {
    subtype_record_no_answer(false);
    return false;
  }

  ast_t* types = simplified(sub);

  if(drop)
  {
    if(ast_id(types) == TK_ISECTTYPE)
      drop_impossible_members(types, opt);

    alias_memo_t* no_aliases = NULL;
    size = operand_size(types, true, &no_aliases);
    alias_memo_free(no_aliases);

    if(size.choices > DISTRIBUTE_MAX)
    {
      ast_free_unattached(types);
      subtype_record_no_answer(false);
      return false;
    }
  }

  *checked = true;
  concrete_memo_t memo;
  concrete_memo_init(&memo);
  distribute_t d = {super, check_cap, opt, parts_check_start(), combine_caps,
    false, false, false, false, NULL, false, false, bounds_state, &memo};
  ast_t* isect = ast_from(sub, TK_ISECTTYPE);
  astlist_t* list = astlist_push(NULL, types);
  check_choices(&d, isect, list);
  astlist_free(list);
  ast_free_unattached(isect);
  ast_free_unattached(types);
  concrete_memo_destroy(&memo);

  // No type argument fits a constraint without a possible choice.
  if(d.check.ok && !d.possible && !combine_caps && sound_refutation)
    subtype_record_refutation_stop();

  return d.check.ok && (d.possible || combine_caps);
}

// Whether `sub`, an intersection with unions in it, is a subtype of `super` for
// each choice of one member from every union. False without an answer if there
// are more than DISTRIBUTE_MAX choices, unless `sub` has at most
// DISTRIBUTE_TYPES_MAX types and enough of the choices are impossible. Over a
// limit for the bounds of the type parameters in `sub`, the answer is the one
// without them (recording an indeterminate stop under sound_refutation if that
// fails). Sets `*checked` to whether it went through the choices.
//
// With `combine_caps`, `sub` is a constraint. Then
// typeparam_combine_constraint_caps limits the types of each choice, and a
// choice without a common capability doesn't count. If no type argument fits
// `sub`, the result is true. Without `combine_caps`, it is false if no value
// can have the type `sub`.
//
// Without `combine_caps`, values_both in type/typeparam.c should leave out each
// choice that this does, for the type of a value that goes out of an iftype.
// Otherwise the value fits a type inside the iftype and not outside (see the
// TODO at values_both). A value is never compared with `combine_caps`.
static bool distributed_isect_sub_x(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool combine_caps, bounds_state_t bounds_state,
  bool* checked, bool* no_union_bounds_out, pass_opt_t* opt)
{
  pony_assert(BOUNDS_CHOICES_MAX <= DISTRIBUTE_MAX);
  *checked = false;

  if(no_union_bounds_out != NULL)
    *no_union_bounds_out = false;

  if(isect_has_subject_flag(sub))
    return false;

  // Check `sub` without type-parameter bounds first so an uninhabited bounded
  // intersection never rejects a subtype that already holds on `sub` alone.
  stops_t before = stops_now();
  bool sub_checked = false;
  isect_size_hint_t sub_small = ISECT_SIZE_UNKNOWN;

  if(choices_sub_x(sub, super, check_cap, combine_caps, bounds_state,
    &sub_checked, &sub_small, opt))
  {
    *checked = sub_checked;
    return true;
  }

  if((bounds_state != BOUNDS_UNTRIED) || !type_has_typeparamref(sub) ||
    ((current_run != CHECK_RUN_LONG) && search_stopped_since(before)))
  {
    *checked = sub_checked;
    return false;
  }

  if((no_union_bounds.sub == sub) && (no_union_bounds.check_cap == check_cap))
  {
    *checked = sub_checked;
    return false;
  }

  bool overflow = false;
  bool bounds_imprecise = false;
  uint32_t bounded_choices = 0;
  ast_t* bounded = expand_isect_bounds(sub, check_cap, &overflow,
    &bounds_imprecise, sub_small, &bounded_choices, NULL, opt);

  if((bounded == NULL) || (bounded_choices < 2))
  {
    ast_free_unattached(bounded);

    if(overflow || bounds_imprecise)
    {
      if(sound_refutation && !stopped_since(before))
        subtype_record_refutation_stop();
    } else if(no_union_bounds_out != NULL) {
      *no_union_bounds_out = true;
    }

    *checked = sub_checked;
    return false;
  }

  stops_t after_sub = stops_now();
  stops_restore(before);
  bool bounded_checked = false;
  bool ok = choices_sub_x(bounded, super, check_cap, combine_caps,
    BOUNDS_EXPANDED, &bounded_checked, NULL, opt);
  ast_free_unattached(bounded);

  if(!ok && bounds_imprecise && sound_refutation && !stopped_since(before))
    subtype_record_refutation_stop();

  if(!ok)
    stops_merge_disjunction(before, after_sub);

  *checked = sub_checked || bounded_checked;
  return ok;
}

// The constraint of `type`, a type parameter that can be a tuple, or NULL if it
// doesn't say more than that any type fits. The caller frees it.
static ast_t* typeparam_tuple_bound(ast_t* type, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);
  ast_t* constraint = ast_childidx(def, 1);

  // A single type isn't a tuple.
  if((ast_id(constraint) == TK_NONE) || (ast_id(constraint) == TK_NOMINAL) ||
    is_own_constraint(constraint, def) || !type_can_be_tuple(type, opt))
    return NULL;

  // The members of the intersection next to `type` have its capability too.
  return cap_series_empty(type) ? ast_dup(constraint) :
    typeparam_upper(type, opt);
}

static fits_t choice_fits(ast_t* isect, fits_walk_t* walk, pass_opt_t* opt)
{
  bool has_skipped_member = false;

  // A condition, or a type argument, can put a tuple in the constraint of a
  // type parameter.
  for(ast_t* m = ast_child(isect); m != NULL; m = ast_sibling(m))
  {
    ast_t* bound = (ast_id(m) == TK_TYPEPARAMREF) ?
      typeparam_tuple_bound(m, opt) : NULL;

    if(bound == NULL)
      continue;

    ast_t* root = typeparam_root((ast_t*)ast_data(m));

    // Type parameters that name each other don't say what fits them.
    if(astlist_find(walk->typeparams, root) != NULL)
    {
      has_skipped_member = true;
      ast_free_unattached(bound);
      continue;
    }

    fits_t result = FITS_UNKNOWN;

    if(walk->steps < DISTRIBUTE_MAX)
    {
      ast_t* with_bound = ast_from(isect, TK_ISECTTYPE);

      for(ast_t* c = ast_child(isect); c != NULL; c = ast_sibling(c))
        ast_append(with_bound, ast_dup((c == m) ? bound : c));

      ast_t* ignored;
      walk->steps++;
      walk->typeparams = astlist_push(walk->typeparams, root);
      result = constraint_fits(with_bound, BOUNDS_UNTRIED, false, walk, opt);
      walk->typeparams = astlist_pop(walk->typeparams, &ignored);
      ast_free_unattached(with_bound);
    }

    ast_free_unattached(bound);
    return result;
  }

  // A type argument for a tuple is a tuple too. It only fits another type than
  // a tuple if that has no methods and each of its elements fits.
  ast_t* tuple = ast_child(isect);

  while((tuple != NULL) && (ast_id(tuple) != TK_TUPLETYPE))
    tuple = ast_sibling(tuple);

  if(tuple == NULL)
  {
    // Only some type parameters can be a struct or a bare type
    // (typeparam_takes in reify.c), and multi-member arrows depend on viewpoint
    // capabilities that constraint_capset cannot decide. So the answer is
    // uncertain for those.
    if(sound_refutation)
    {
      if(has_skipped_member)
        return FITS_SOME_UNCERTAIN;

      size_t members = ast_childcount(isect);

      for(ast_t* m = ast_child(isect); m != NULL; m = ast_sibling(m))
      {
        bool is_arrow = (ast_id(m) == TK_ARROW);

        if(is_arrow && (members > 1))
          return FITS_SOME_UNCERTAIN;

        ast_t* inner = is_arrow ? viewed_type(m) : m;
        ast_t* unfolded = NULL;

        if(ast_id(inner) == TK_TYPEALIASREF)
        {
          unfolded = counted_unfold(inner);

          if(unfolded == NULL)
            return FITS_SOME_UNCERTAIN;

          inner = unfolded;
        }

        bool allowed = false;

        if(ast_id(inner) == TK_NOMINAL)
        {
          ast_t* def = (ast_t*)ast_data(inner);
          allowed = ((def == NULL) ||
            ((ast_id(def) != TK_STRUCT) && !is_bare_nominal(inner)));
        } else if(ast_id(inner) == TK_TYPEPARAMREF) {
          allowed = true;
        }

        ast_free_unattached(unfolded);

        if(!allowed)
          return FITS_SOME_UNCERTAIN;
      }
    }

    return FITS_SOME;
  }

  size_t count = ast_childcount(tuple);

  for(ast_t* m = ast_child(isect); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_TUPLETYPE)
    {
      if(ast_childcount(m) != count)
        return FITS_NONE;
    } else if(ast_id(m) == TK_NOMINAL) {
      if(!is_top_type(m, true, opt))
        return FITS_NONE;
    } else if(ast_id(m) == TK_ARROW) {
      ast_t* inner = viewed_type(m);

      if((ast_id(inner) == TK_NOMINAL) && !is_top_type(inner, true, opt))
        return FITS_NONE;

      has_skipped_member = true;
    } else if(ast_id(m) != TK_TYPEPARAMREF) {
      has_skipped_member = true;
    }
  }

  fits_t result = FITS_SOME;

  for(size_t i = 0; (i < count) && (result != FITS_NONE); i++)
  {
    // The same elements as before have the same answer.
    bool repeats = i > 0;

    for(ast_t* m = ast_child(isect); repeats && (m != NULL);
      m = ast_sibling(m))
    {
      repeats = (ast_id(m) != TK_TUPLETYPE) ||
        type_same_tree(ast_childidx(m, i - 1), ast_childidx(m, i));
    }

    if(repeats)
      continue;

    ast_t* element = ast_from(isect, TK_ISECTTYPE);

    for(ast_t* m = ast_child(isect); m != NULL; m = ast_sibling(m))
    {
      if(ast_id(m) == TK_TUPLETYPE)
        ast_append(element, ast_dup(ast_childidx(m, i)));
      else if(ast_id(m) == TK_NOMINAL)
        ast_append(element, ast_dup(m));
    }

    fits_t fits = FITS_UNKNOWN;

    if(walk->steps < DISTRIBUTE_MAX)
    {
      walk->steps++;
      fits = constraint_fits(element, BOUNDS_UNTRIED, false, walk, opt);
    }

    ast_free_unattached(element);

    result = fits_combine(result, fits);
  }

  if((result == FITS_SOME) && has_skipped_member && sound_refutation)
    result = FITS_SOME_UNCERTAIN;

  return result;
}

static fits_t constraint_fits(ast_t* constraint, bounds_state_t bounds_state,
  bool caps_combined, fits_walk_t* walk, pass_opt_t* opt)
{
  if(isect_has_subject_flag(constraint))
    return sound_refutation ? FITS_SOME_UNCERTAIN : FITS_SOME;

  bool overflow = (bounds_state == BOUNDS_OVERFLOWED);
  bool bounds_imprecise = false;
  ast_t* bounded = ((bounds_state == BOUNDS_UNTRIED) &&
    type_has_typeparamref(constraint)) ?
    expand_isect_bounds(constraint, CHECK_CAP_EQ, &overflow, &bounds_imprecise,
      ISECT_SIZE_UNKNOWN, NULL, (walk != NULL) ? walk->typeparams : NULL, opt) :
    NULL;
  ast_t* work = (bounded != NULL) ? bounded : constraint;
  bounds_state_t next_state = (bounds_state != BOUNDS_UNTRIED) ? bounds_state :
    (overflow ? BOUNDS_OVERFLOWED : BOUNDS_EXPANDED);

  ast_t* combined = NULL;
  combine_caps_t caps = caps_combined ? COMBINE_CAPS_SAME :
    typeparam_combine_constraint_caps(work, &combined);

  if(caps == COMBINE_CAPS_IMPOSSIBLE)
  {
    ast_free_unattached(combined);
    ast_free_unattached(bounded);
    return FITS_NONE;
  }

  ast_t* active = (combined != NULL) ? combined : work;

  alias_memo_t* sizes = NULL;
  operand_size_t size = operand_size(active, true, &sizes);
  alias_memo_free(sizes);
  fits_t result = FITS_UNKNOWN;

  if((caps != COMBINE_CAPS_TOO_LARGE) && (size.choices <= DISTRIBUTE_MAX))
  {
    ast_t* types = simplified(active);
    concrete_memo_t memo;
    concrete_memo_init(&memo);
    distribute_t d = {NULL, CHECK_CAP_EQ, opt, parts_check_start(), true, true,
      false, false, false, walk, false, false, next_state, &memo};
    ast_t* isect = ast_from(active, TK_ISECTTYPE);
    astlist_t* list = astlist_push(NULL, types);
    check_choices(&d, isect, list);
    astlist_free(list);
    ast_free_unattached(isect);
    ast_free_unattached(types);
    concrete_memo_destroy(&memo);
    result = d.possible ? FITS_SOME :
      (d.possible_uncertain ? FITS_SOME_UNCERTAIN :
        (d.unknown ? FITS_UNKNOWN : FITS_NONE));
  }

  if((result == FITS_SOME) && (overflow || bounds_imprecise) &&
    sound_refutation)
    result = FITS_SOME_UNCERTAIN;

  ast_free_unattached(combined);
  ast_free_unattached(bounded);
  return result;
}

// Whether each choice from the unions in `sub` (and from the bounds of its type
// parameters) is a subtype of `super`, for when a check of the members of `sub`
// returned false. `stops` is from before that check.
//
// (T1 & T3) <: T4
// (T2 & T3) <: T4
// ---
// ((T1 | T2) & T3) <: T4
static PONY_NOINLINE bool isect_choices_sub_x(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool combine_caps, bounds_state_t bounds_state,
  const stops_t* stops, bool* checked, bool* no_union_bounds_out,
  pass_opt_t* opt)
{
  // If the members gave no answer, one of them can be a type that takes as much
  // work again for each choice. Then this gives no answer either.
  if(search_stopped_since(*stops))
    return false;

  stops_t after_members = stops_now();
  stops_restore(*stops);

  if(distributed_isect_sub_x(sub, super, check_cap, combine_caps, bounds_state,
    checked, no_union_bounds_out, opt))
  {
    stops_restore(*stops);
    return true;
  }

  stops_merge_disjunction(*stops, after_members);
  return false;
}

// isect_parts_sub_x for a union as `super` and a `sub` that can have choices.
// This checks each choice against the whole union before it uses
// isect_members_sub_x, which would go through all choices for each member of
// the union. Each choice against the whole union gives the same answer. The
// caller has set `*checked_out` to false.
static PONY_NOINLINE bool isect_parts_sub_union(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool combine_caps, bounds_state_t bounds_state,
  bool* checked_out, errorframe_t* errorf, pass_opt_t* opt)
{
  stops_t stops = stops_now();
  bool checked = false;
  bool cache_no_union = false;

  if(any_member_sub_x(sub, super, check_cap, opt))
    return true;

  if(isect_choices_sub_x(sub, super, check_cap, combine_caps, bounds_state,
    &stops, &checked, &cache_no_union, opt))
    return true;

  if(checked && !search_stopped_since(stops))
  {
    if(checked_out != NULL)
      *checked_out = true;

    errorframe_t no_reasons = NULL;
    isect_no_element_error(sub, super, &no_reasons, errorf, opt);
    return false;
  }

  stops_t after_choices = stops_now();
  stops_restore(stops);

  no_union_bounds_t saved_no_union = no_union_bounds;

  if(cache_no_union)
    no_union_bounds = (no_union_bounds_t){sub, check_cap};

  errorframe_t why = NULL;
  bool members_ok = (errorf == NULL) ?
    is_x_sub_union(sub, super, check_cap, NULL, opt) :
    isect_members_sub_x(sub, super, check_cap, &why, opt);

  if(cache_no_union)
    no_union_bounds = saved_no_union;

  if(members_ok)
    return errorframe_discard_if(true, &why);

  // A no for the members doesn't make it a no for the choices.
  stops_merge_disjunction(stops, after_choices);

  if(checked_out != NULL)
    *checked_out = checked;

  if(errorf != NULL)
    errorframe_append(errorf, &why);

  return false;
}

// Whether a member of `sub`, some of them together, or each choice from its
// unions (and from the bounds of its type parameters) is a subtype of `super`.
// With `combine_caps`, a choice only has the capabilities that all of its types
// allow. Sets `*checked_out` (if non-NULL) to whether distributed_isect_sub_x
// checked the choices.
//
// A check of a long chain of intersection types calls this for each one. The
// union case and the check of the choices are functions that aren't inlined, so
// their local variables don't take stack each time.
static bool isect_parts_sub_x(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool combine_caps, bounds_state_t bounds_state,
  bool* checked_out, errorframe_t* errorf, pass_opt_t* opt)
{
  if(checked_out != NULL)
    *checked_out = false;

  // These check the parts of `super`, or what it stands for, one by one.
  if((ast_id(super) == TK_ISECTTYPE) || (ast_id(super) == TK_TYPEALIASREF))
    return isect_members_sub_x(sub, super, check_cap, errorf, opt);

  if((ast_id(super) == TK_UNIONTYPE) &&
    (isect_has_union_part(sub) || type_has_typeparamref(sub)))
    return isect_parts_sub_union(sub, super, check_cap, combine_caps,
      bounds_state, checked_out, errorf, opt);

  stops_t stops = stops_now();
  errorframe_t why = NULL;

  if(isect_members_sub_x(sub, super, check_cap, (errorf != NULL) ? &why : NULL,
    opt))
    return errorframe_discard_if(true, &why);

  bool checked = false;

  if(isect_choices_sub_x(sub, super, check_cap, combine_caps, bounds_state,
    &stops, &checked, NULL, opt))
    return errorframe_discard_if(true, &why);

  if(checked_out != NULL)
    *checked_out = checked;

  if(errorf != NULL)
    errorframe_append(errorf, &why);

  return false;
}

static PONY_NOINLINE void sub_fits_cache_compute(ast_t* sub, pass_opt_t* opt)
{
  stops_t before = stops_now();
  sub_fits_cache.inhabited = isect_is_inhabited_exact(sub, BOUNDS_UNTRIED, NULL,
    false, NULL, opt);
  stops_restore(before);
  sub_fits_cache.computed = true;
}

static PONY_NOINLINE bool isect_sub_x_uncombined(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  bool cache_fits = (check_cap != CHECK_CAP_EQ) && sound_refutation;
  bool track_fits = cache_fits && (ast_id(super) != TK_ISECTTYPE) &&
    (ast_id(super) != TK_TYPEALIASREF);
  sub_fits_cache_t saved_fits = sub_fits_cache;
  bool pushed_fits = cache_fits && (sub_fits_cache.sub != sub);

  if(pushed_fits)
    sub_fits_cache = (sub_fits_cache_t){sub, false, true};

  stops_t before = stops_now();
  bool checked = false;
  bool ok = isect_parts_sub_x(sub, super, check_cap, false, BOUNDS_UNTRIED,
    &checked, errorf, opt);

  // Under CHECK_CAP_EQ, an uninhabited intersection constraint succeeds
  // vacuously. Under CHECK_CAP_SUB or CHECK_CAP_IGNORE it fails, so under
  // sound_refutation record no answer when `sub` may be uninhabited or when
  // combining its member capabilities narrows or loses precision.
  if(!ok && track_fits && !checked && !stopped_since(before))
  {
    if(!sub_fits_cache.computed)
      sub_fits_cache_compute(sub, opt);

    if(!sub_fits_cache.inhabited)
      subtype_record_refutation_stop();
  }

  if(pushed_fits)
    sub_fits_cache = saved_fits;

  return ok;
}

// `sub` is the combined constraint, or a member of it.
static PONY_NOINLINE bool isect_sub_x_in_constraint(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  combined_constraint_t outer = combined_constraint;
  stops_t before = stops_now();
  bool checked = false;
  combined_constraint.type = sub;
  bool ok = isect_parts_sub_x(sub, super, check_cap, true, outer.bounds_state,
    &checked, errorf, opt);
  combined_constraint = outer;

  if(!ok)
  {
    if(outer.base_uncertain)
      subtype_record_no_answer(false);
    else if(sound_refutation && !stopped_since(before) &&
      (outer.sound_uncertain ||
        (outer.bounds_state == BOUNDS_OVERFLOWED) ||
        (!checked && caps_imprecise_for_super(outer.imp_other,
          outer.imp_tp_cap, outer.bounds_state, super))))
      subtype_record_refutation_stop();
  }

  return ok;
}

static PONY_NOINLINE bool isect_sub_x_as_constraint(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  combined_constraint_t outer = combined_constraint;
  bool overflow = false;
  bool bounds_imprecise = false;
  ast_t* bounded = type_has_typeparamref(sub) ?
    expand_isect_bounds(sub, check_cap, &overflow, &bounds_imprecise,
      ISECT_SIZE_UNKNOWN, NULL, NULL, opt) : NULL;
  ast_t* work = (bounded != NULL) ? bounded : sub;
  bounds_state_t bounds_state = overflow ? BOUNDS_OVERFLOWED : BOUNDS_EXPANDED;

  ast_t* combined = NULL;
  bool imp_other = false;
  bool imp_tp_cap = false;
  combine_caps_t caps = typeparam_combine_constraint_caps_ex(work, &combined,
    &imp_other, &imp_tp_cap);

  if(caps == COMBINE_CAPS_IMPOSSIBLE)
  {
    ast_free_unattached(combined);
    ast_free_unattached(bounded);
    return true;
  }

  ast_t* active = (combined != NULL) ? combined : work;

  // No type argument fits `sub`. If this were false, a generic class could be a
  // subtype of an interface when some of its instantiations are not.
  fits_t fits = FITS_UNKNOWN;

  if(caps != COMBINE_CAPS_TOO_LARGE)
  {
    fits_walk_t walk = {NULL, 0};
    fits = constraint_fits(active, bounds_state, true, &walk, opt);
  }

  if(fits == FITS_NONE)
  {
    ast_free_unattached(combined);
    ast_free_unattached(bounded);
    return true;
  }

  bool base_uncertain = (fits == FITS_UNKNOWN) ||
    (caps == COMBINE_CAPS_TOO_LARGE);
  bool sound_uncertain = (fits == FITS_SOME_UNCERTAIN) || overflow ||
    bounds_imprecise;

  // A type argument for the constraint `(T #any & Any #share)` is a T, and it's
  // a val or a tag. So it fits `T #share`, although neither member does alone.
  combined_constraint.type = active;
  combined_constraint.base_uncertain = base_uncertain;
  combined_constraint.sound_uncertain = sound_uncertain;
  combined_constraint.imp_other = imp_other;
  combined_constraint.imp_tp_cap = imp_tp_cap;
  combined_constraint.bounds_state = bounds_state;
  stops_t before = stops_now();
  bool checked = false;
  bool ok = isect_parts_sub_x(active, super, check_cap, true, bounds_state,
    &checked, NULL, opt);
  combined_constraint = outer;

  if(!ok)
  {
    if(base_uncertain)
      subtype_record_no_answer(false);
    else if(sound_refutation && !stopped_since(before) &&
      (sound_uncertain || (!checked && caps_imprecise_for_super(imp_other,
        imp_tp_cap, bounds_state, super))))
      subtype_record_refutation_stop();
  }

  ast_free_unattached(combined);
  ast_free_unattached(bounded);

  // The error shows the constraint as the program has it.
  if(!ok && (errorf != NULL))
  {
    stops_t stops = stops_now();
    isect_parts_sub_x(sub, super, check_cap, false, BOUNDS_UNTRIED, NULL,
      errorf, opt);
    stops_restore(stops);
  }

  return ok;
}

// Each case is a function that isn't inlined. A check of a long chain of
// intersection types calls this for each one, and otherwise each call would
// take stack for the local variables of all cases.
static bool is_isect_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // Only a constraint says which type arguments are allowed, so only then can
  // the capabilities of the members be combined. An intersection or an alias as
  // `super` comes back here with what is in it.
  if((check_cap != CHECK_CAP_EQ) || (ast_id(super) == TK_ISECTTYPE) ||
    (ast_id(super) == TK_TYPEALIASREF))
    return isect_sub_x_uncombined(sub, super, check_cap, errorf, opt);

  if((combined_constraint.type != NULL) && ((sub == combined_constraint.type) ||
    (combined_constraint_can_reuse_child(&combined_constraint) &&
      (ast_parent(sub) == combined_constraint.type))))
    return isect_sub_x_in_constraint(sub, super, check_cap, errorf, opt);

  return isect_sub_x_as_constraint(sub, super, check_cap, errorf, opt);
}

// type/overlap.c's tuple_elementwise gives NO for tuples with different
// numbers of elements by this rule, so a change to it needs the same change
// there, or could_overlap can say that two types never overlap when they do.
static bool is_tuple_sub_tuple(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // T1 <: T3
  // T2 <: T4
  // ---
  // (T1, T2) <: (T3, T4)
  if(ast_childcount(sub) != ast_childcount(super))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: they have a different number of elements",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  ast_t* sub_child = ast_child(sub);
  ast_t* super_child = ast_child(super);
  bool ret = true;
  bool any_definite_fail = false;
  bool any_ref_only_fail = false;
  stops_t saved = stops_now();

  while(sub_child != NULL)
  {
    stops_t elem = stops_now();

    if(!is_x_sub_x(sub_child, super_child, check_cap, errorf, opt))
    {
      ret = false;

      if(!stopped_since(elem))
        any_definite_fail = true;
      else if(!search_stopped_since(elem))
        any_ref_only_fail = true;
    }

    sub_child = ast_sibling(sub_child);
    super_child = ast_sibling(super_child);
  }

  if(any_definite_fail)
  {
    stops_restore(saved);
  }
  else if(any_ref_only_fail)
  {
    stops_restore(saved);
    subtype_record_refutation_stop();
  }

  if(!ret && errorf != NULL)
  {
    ast_error_frame(errorf, sub, "%s is not a pairwise subtype of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return ret;
}

// type/overlap.c's sub_step gives NO for a nominal type under a tuple by
// this rule, and defs_rule_out_subtype in this file has it too. A change to it
// needs the same change in both, or could_overlap can say that two types never
// overlap when they do, and reach.c can miss a subtype.
static bool is_single_sub_tuple(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  (void)check_cap;
  (void)opt;

  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: the supertype is a tuple",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return false;
}

// type/overlap.c's tuple_under_nominal gives NO by these rules for a tuple
// under a nominal type, so a change to them needs the same change there, or
// could_overlap can say that two types never overlap when they do.
static bool is_tuple_sub_nominal(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if(contains_dontcare(sub))
    return false;

  if(is_top_type(super, true, opt))
  {
    // A tuple has no capability of its own. It is a subtype of an empty
    // interface, or satisfies an empty-interface constraint, only when every
    // element does, with the interface's capability and ephemerality.
    bool ret = true;
    bool any_definite_fail = false;
    bool any_ref_only_fail = false;
    ast_t* first_fail = NULL;
    stops_t saved = stops_now();

    for(ast_t* child = ast_child(sub); child != NULL;
      child = ast_sibling(child))
    {
      stops_t elem = stops_now();

      if(!is_x_sub_x(child, super, check_cap, NULL, opt))
      {
        if(first_fail == NULL)
          first_fail = child;

        ret = false;

        if(!stopped_since(elem))
        {
          any_definite_fail = true;
          break;
        }
        else if(!search_stopped_since(elem))
        {
          any_ref_only_fail = true;
        }
      }
    }

    if(any_definite_fail)
    {
      stops_restore(saved);
    }
    else if(any_ref_only_fail)
    {
      stops_restore(saved);
      subtype_record_refutation_stop();
    }

    if(!ret && (errorf != NULL))
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the element %s is not a subtype of %s",
        ast_print_type(sub, opt->strtab),
        ast_print_type(super, opt->strtab),
        ast_print_type(first_fail, opt->strtab),
        ast_print_type(super, opt->strtab));
      is_x_sub_x(first_fail, super, check_cap, errorf, opt);
    }

    return ret;
  }

  if(errorf != NULL)
  {
    ast_t* super_def = (ast_t*)ast_data(super);

    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: the subtype is a tuple",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    ast_error_frame(errorf, super_def, "this might be possible if the supertype"
      " were an empty interface, such as the Any type.");
  }

  return false;
}

static bool is_tuple_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
      return is_x_sub_union(sub, super, check_cap, errorf, opt);

    case TK_ISECTTYPE:
      return is_x_sub_isect(sub, super, check_cap, errorf, opt);

    case TK_TUPLETYPE:
      return is_tuple_sub_tuple(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
      return is_tuple_sub_nominal(sub, super, check_cap, errorf, opt);

    case TK_TYPEPARAMREF:
      return is_x_sub_typeparam(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_x_sub_arrow(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(super);
      if(unfolded == NULL)
      {
        if(sound_refutation)
          subtype_record_refutation_stop();

        return false;
      }
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

// No type is a subtype of a concrete type with another definition. These rely
// on that: defs_rule_out_subtype, is_distinct_concrete_nominal and
// is_part_sub_part in this file, nominal_sub_no in type/overlap.c,
// refute_unfolded_pair and atom_pair_unsatisfiable in type/guard.c,
// defs_are_unrelated in type/union_fold.c, and object_can_have_nominal in
// expr/reference.c. A change to the rule needs the same change in each, or
// they can say that two types are unrelated when one is a subtype of the
// other.
static bool is_nominal_sub_entity(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // N = C
  // k <: k'
  // ---
  // N k <: C k'
  ast_t* sub_def = (ast_t*)ast_data(sub);
  ast_t* super_def = (ast_t*)ast_data(super);

  if(sub_def != super_def)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub, "%s is not a subtype of %s",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));

      if(is_pointer(super) && is_bare(sub, opt))
      {
        ast_error_frame(errorf, sub,
          "a C function pointer needs a bare lambda type, @{(...): R}, and not "
          "a Pointer");
      }
    }

    return false;
  }

  parts_check_t check = parts_check_start();
  parts_check_add(&check, is_eq_typeargs(sub, super, errorf, opt));
  parts_check_add(&check, is_sub_cap_and_eph(sub, super, check_cap, errorf,
    opt));
  return check.ok;
}

static void simplified_methodgroup_free(simplified_methodgroup_t* g)
{
  if(g == NULL)
    return;

  if((g->effective_default != NULL) &&
    (g->effective_default != g->raw_default))
    ast_free_unattached(g->effective_default);

  if(g->raw_default != NULL)
    ast_free_unattached(g->raw_default);

  if(g->owned_canonical_tps != NULL)
    ast_free_unattached(g->owned_canonical_tps);

  for(size_t i = 0; i < g->spec_count; i++)
  {
    if(g->specs[i] != NULL)
      ast_free_unattached(g->specs[i]);

    if(g->spec_guards[i] != NULL)
      ast_free_unattached(g->spec_guards[i]);

    if(g->owned_spec_tps[i] != NULL)
      ast_free_unattached(g->owned_spec_tps[i]);
  }

  if(g->spec_cap > 0)
  {
    ponyint_pool_free_size(g->spec_cap * sizeof(ast_t*), g->specs);
    ponyint_pool_free_size(g->spec_cap * sizeof(ast_t*), g->spec_srcs);
    ponyint_pool_free_size(g->spec_cap * sizeof(ast_t*), g->spec_guards);
    ponyint_pool_free_size(g->spec_cap * sizeof(ast_t*), g->spec_tps);
    ponyint_pool_free_size(g->spec_cap * sizeof(ast_t*), g->owned_spec_tps);
  }

  memset(g, 0, sizeof(simplified_methodgroup_t));
}

static bool is_identity_reification(ast_t* typeparams, ast_t* typeargs)
{
  if((typeparams == NULL) || (ast_id(typeparams) == TK_NONE))
    return true;

  if((typeargs == NULL) ||
    (ast_childcount(typeparams) != ast_childcount(typeargs)))
    return false;

  ast_t* tp = ast_child(typeparams);
  ast_t* arg = ast_child(typeargs);

  while((tp != NULL) && (arg != NULL))
  {
    if((ast_id(arg) != TK_TYPEPARAMREF) ||
      ((ast_t*)ast_data(arg) != tp) ||
      (type_eph(arg) != TK_NONE) ||
      !cap_series_empty(arg))
      return false;

    ast_t* tmp = ast_dup(arg);
    typeparam_set_cap(tmp);
    token_id expected_cap = type_start_cap(tmp);
    ast_free_unattached(tmp);

    if(type_start_cap(arg) != expected_cap)
      return false;

    tp = ast_sibling(tp);
    arg = ast_sibling(arg);
  }

  return true;
}

static bool super_tps_narrower(ast_t* sub_tps, ast_t* super_tps,
  pass_opt_t* opt)
{
  if((super_tps == NULL) || (sub_tps == NULL) ||
    (ast_id(super_tps) != TK_TYPEPARAMS) ||
    (ast_id(sub_tps) != TK_TYPEPARAMS) ||
    (ast_childcount(sub_tps) != ast_childcount(super_tps)))
    return false;

  ast_t* sub_tp = ast_child(sub_tps);
  ast_t* super_tp = ast_child(super_tps);

  while((sub_tp != NULL) && (super_tp != NULL))
  {
    ast_t* sub_c = ast_dup(ast_childidx(sub_tp, 1));
    guard_rebind_method_typeparams(sub_c, sub_tps, super_tps);
    ast_t* super_c = ast_childidx(super_tp, 1);

    bool stopped = false;
    bool ok = is_x_sub_x_noting_guard(sub_c, super_c, CHECK_CAP_EQ, &stopped,
      opt);
    ast_free_unattached(sub_c);

    if(!ok)
      return true;

    sub_tp = ast_sibling(sub_tp);
    super_tp = ast_sibling(super_tp);
  }

  return false;
}

static void simplify_reified_methodgroup(ast_t* raw, ast_t* typeparams,
  ast_t* typeargs, ast_t* super_canonical_tps, ast_t* other,
  simplified_methodgroup_t* out, pass_opt_t* opt)
{
  memset(out, 0, sizeof(simplified_methodgroup_t));
  out->first_unresolved_spec_idx = SIZE_MAX;

  if(raw == NULL)
    return;

  // A method on its own is the unguarded method, or a specialization that
  // replaced it because its guard always holds. Such a specialization can
  // still have its guard, and this code ignores the guard.
  if(ast_id(raw) != TK_METHODGROUP)
  {
    ast_t* r_def = counted_reify_method_def(raw, typeparams, typeargs, other,
      opt);
    pony_assert(r_def != NULL);

    out->raw_default = r_def;
    out->owned_canonical_tps =
      guard_dup_rebound_typeparams(ast_childidx(r_def, 2));
    out->effective_default = r_def;
    out->effective_default_src = raw;
    return;
  }

  ast_t* orig_def = ast_child(raw);
  ast_t* r_def = counted_reify_method_def(orig_def, typeparams, typeargs,
    other, opt);
  pony_assert(r_def != NULL);

  out->raw_default = r_def;
  out->owned_canonical_tps =
    guard_dup_rebound_typeparams(ast_childidx(r_def, 2));
  out->effective_default = r_def;
  out->effective_default_src = orig_def;
  ast_t* first_spec = ast_sibling(orig_def);
  size_t raw_spec_count = ast_childcount(raw) - 1;

  if(raw_spec_count > 0)
  {
    out->spec_cap = raw_spec_count;
    out->specs = (ast_t**)ponyint_pool_alloc_size(
      raw_spec_count * sizeof(ast_t*));
    out->spec_srcs = (ast_t**)ponyint_pool_alloc_size(
      raw_spec_count * sizeof(ast_t*));
    out->spec_guards = (ast_t**)ponyint_pool_alloc_size(
      raw_spec_count * sizeof(ast_t*));
    out->spec_tps = (ast_t**)ponyint_pool_alloc_size(
      raw_spec_count * sizeof(ast_t*));
    out->owned_spec_tps = (ast_t**)ponyint_pool_alloc_size(
      raw_spec_count * sizeof(ast_t*));
    memset(out->specs, 0, raw_spec_count * sizeof(ast_t*));
    memset(out->spec_srcs, 0, raw_spec_count * sizeof(ast_t*));
    memset(out->spec_guards, 0, raw_spec_count * sizeof(ast_t*));
    memset(out->spec_tps, 0, raw_spec_count * sizeof(ast_t*));
    memset(out->owned_spec_tps, 0, raw_spec_count * sizeof(ast_t*));
  }

  bool identity_sub = (super_canonical_tps != NULL) &&
    is_identity_reification(typeparams, typeargs);
  size_t saved_depth = recheck_depth;
  size_t saved_rechecks = rechecks;
  recheck_depth = method_comparisons;

  for(ast_t* m = first_spec; m != NULL; m = ast_sibling(m))
  {
    ast_t* r_spec = counted_reify_method_def(m, typeparams, typeargs, other,
      opt);
    pony_assert(r_spec != NULL);

    // The next specialization's type parameters can get the addresses of these,
    // so each specialization has its own regions.
    subtype_temp_typeparam_enter();
    ast_t* r_spec_tps = guard_dup_rebound_typeparams(ast_childidx(r_spec, 2));
    iftype_eval_t e = IFTYPE_INDETERMINATE;
    rechecks = 0;
    // Open-type guard simplification uses guard.c's 3-valued logic; closed
    // sub-queries re-enable sound_refutation at their own boundary.
    bool saved_sr = sound_refutation;
    sound_refutation = false;
    ast_t* simp_guard = guard_simplify_copy(ast_childidx(r_spec, 5), m,
      r_spec_tps, super_canonical_tps, &e, opt);
    sound_refutation = saved_sr;
    subtype_temp_typeparam_leave();

    if((e == IFTYPE_UNDECIDED) && (rechecks > 0))
      out->unshown_guard = true;

    ast_t* effective_tps =
      ((super_canonical_tps != NULL) &&
        (ast_childcount(r_spec_tps) == ast_childcount(super_canonical_tps))) ?
      super_canonical_tps : r_spec_tps;

    if(e == IFTYPE_INDETERMINATE)
    {
      out->indeterminate = true;
      out->effective_default_unresolved = true;

      if(out->first_unresolved_spec_idx == SIZE_MAX)
        out->first_unresolved_spec_idx = out->spec_count;

      ast_free_unattached(r_spec_tps);

      ast_free_unattached(r_spec);

      break;
    }

    if(e == IFTYPE_FALSE)
    {
      ast_free_unattached(r_spec_tps);

      ast_free_unattached(r_spec);

      continue;
    }

    // Check within-type shadowing against earlier unambiguously reachable
    // specializations (see "Pony compares `iftype` method specialization
    // guards for override matching and shadowing" in
    // design/language/iftype-and-specializations.md). Skip on an
    // identity-reified subtype without super constraint narrowing, except for
    // an inherited AST_FLAG_COVERED_SHARED fallback, so declaration-level
    // shadowing is reported in PASS_VERIFY rather than masked by a provides
    // mismatch in PASS_EXPR.
    bool shadowed = false;
    bool shadow_indet = false;

    if(out->spec_count > 0)
    {
      subtype_temp_typeparam_enter();

      if(!identity_sub || ast_checkflag(m, AST_FLAG_COVERED_SHARED) ||
        super_tps_narrower(r_spec_tps, super_canonical_tps, opt))
      {
        // The earlier specializations together can shadow this one. Their
        // guards are simplified copies, with no narrowings to strip.
        // simplify_per_trait_member (pass/traits.c) must drop inherited
        // specializations by the same guard_set_shadows_3val comparison; if it
        // drops more, provides checking reports them as missing.
        size_t size = out->spec_count * sizeof(ast_t*);
        ast_t** owners = (ast_t**)ponyint_pool_alloc_size(size);
        memset(owners, 0, size);

        rechecks = 0;
        // Open-type guard shadowing uses guard.c's 3-valued logic.
        bool saved_sr_shadow = sound_refutation;
        sound_refutation = false;
        guard_rel_t rel = guard_set_shadows_3val(out->spec_guards, owners,
          out->spec_tps, out->spec_count, simp_guard, NULL, effective_tps,
          NULL, NULL, opt);
        sound_refutation = saved_sr_shadow;
        ponyint_pool_free_size(size, owners);

        shadowed = (rel == GUARD_REL_YES);
        shadow_indet = (rel == GUARD_REL_INDETERMINATE);

        if((e == IFTYPE_TRUE) && !shadowed && !shadow_indet && (rechecks > 0))
          out->unshown_guard = true;
      }

      subtype_temp_typeparam_leave();
    }

    if(shadowed)
    {
      ast_free_unattached(simp_guard);
      ast_free_unattached(r_spec_tps);

      ast_free_unattached(r_spec);

      if(e == IFTYPE_TRUE)
        break;

      continue;
    }

    // A specialization is left out if the check of its reachability stopped. It
    // isn't one of the earlier guards that can shadow a later one. The group
    // is indeterminate, so no subtype check that uses it succeeds.
    if(shadow_indet)
    {
      out->indeterminate = true;

      if(out->first_unresolved_spec_idx == SIZE_MAX)
        out->first_unresolved_spec_idx = out->spec_count;

      ast_free_unattached(simp_guard);
      ast_free_unattached(r_spec_tps);

      ast_free_unattached(r_spec);

      if((e == IFTYPE_TRUE) || subtype_work_spent())
      {
        if((e == IFTYPE_TRUE) || (ast_sibling(m) != NULL))
          out->effective_default_unresolved = true;

        break;
      }

      continue;
    }

    if(e == IFTYPE_TRUE)
    {
      out->effective_default = r_spec;
      out->effective_default_src = m;
      out->effective_default_from_spec = true;
      ast_free_unattached(simp_guard);
      ast_free_unattached(r_spec_tps);
      break;
    }

    size_t idx = out->spec_count++;
    out->specs[idx] = r_spec;
    out->spec_srcs[idx] = m;
    out->spec_guards[idx] = simp_guard;
    out->spec_tps[idx] = effective_tps;
    out->owned_spec_tps[idx] = r_spec_tps;
  }

  recheck_depth = saved_depth;
  rechecks = saved_rechecks;
}

// Enforce method-level structural requirements when either side's effective
// unguarded signature is unresolved (see "Pony compares `iftype` method
// specialization guards for override matching and shadowing" in
// design/PONY_LANGUAGE_DESIGN.md) so definite structural mismatches beat
// indeterminate guard outcomes. `constraints` is false when the caller
// compares the type parameter constraints itself, with guards as bounds.
// `super_src` is the method that `super_m` was reified from. The comparison of
// the constraints leaves out the narrowings of its guard. `super_src` can be
// NULL if that method has no guard, or if `constraints` is false.
static void check_method_structural_requirements(ast_t* sub_m, ast_t* super_m,
  ast_t* super_src, bool constraints, bool* definite_fail, bool* indet_fail,
  bool* ref_fail, errorframe_t* errorf, pass_opt_t* opt)
{
  if((sub_m == NULL) || (super_m == NULL))
    return;

  token_id tsub = ast_id(sub_m);
  token_id tsuper = ast_id(super_m);
  AST_GET_CHILDREN(sub_m, sub_cap, sub_id, sub_tps, sub_params);
  AST_GET_CHILDREN(super_m, super_cap, super_id, super_tps, super_params);

  if(((tsub == TK_NEW) || (tsuper == TK_NEW)) && (tsub != tsuper))
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub_m,
        "only a constructor can be a subtype of a constructor");

    *definite_fail = true;
  }

  bool tp_count_match =
    (ast_childcount(sub_tps) == ast_childcount(super_tps));

  if(!tp_count_match)
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub_m,
        "methods have a different number of type parameters");

    *definite_fail = true;
  }

  if(!method_arity_compatible(sub_m, super_m, errorf) ||
    !method_defaults_compatible(sub_m, super_m, errorf))
    *definite_fail = true;

  bool sub_bare = (ast_id(sub_cap) == TK_AT);
  bool super_bare = (ast_id(super_cap) == TK_AT);

  if(sub_bare != super_bare)
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub_m,
        "method %s is not a subtype of method %s: their bareness differ",
        ast_name(sub_id), ast_name(super_id));

    *definite_fail = true;
  }
  else if(!sub_bare)
  {
    if(tsub == TK_NEW)
    {
      if(!cap_fits(ast_id(sub_cap), TK_NONE, ast_id(super_cap), TK_NONE))
      {
        if(errorf != NULL)
          ast_error_frame(errorf, sub_m,
            "%s constructor is not a subtype of %s constructor",
            ast_print_type(sub_cap, opt->strtab),
            ast_print_type(super_cap, opt->strtab));

        *definite_fail = true;
      }
    }
    else if((tsub == TK_FUN) || (tsub == TK_BE))
    {
      if(!cap_fits(ast_id(super_cap), TK_NONE, ast_id(sub_cap), TK_NONE))
      {
        if(errorf != NULL)
          ast_error_frame(errorf, sub_m,
            "%s method is not a subtype of %s method",
            ast_print_type(sub_cap, opt->strtab),
            ast_print_type(super_cap, opt->strtab));

        *definite_fail = true;
      }
    }
  }

  if(constraints && tp_count_match && (ast_childcount(sub_tps) > 0))
  {
    ast_t* r_sub = reify_with_super_typeparams(sub_m, super_m, super_src, opt);
    ast_t* sub_tp = ast_child(ast_childidx(r_sub, 2));
    ast_t* orig_sub_tp = ast_child(sub_tps);
    ast_t* super_tp = ast_child(super_tps);

    while((sub_tp != NULL) && (super_tp != NULL))
    {
      ast_t* sub_c = ast_childidx(sub_tp, 1);
      ast_t* super_c = ast_childidx(super_tp, 1);
      bool c_exp = false;
      bool c_search = false;
      bool c_ref = false;
      bool ok = is_x_sub_x_noting_stops(super_c, sub_c, CHECK_CAP_EQ, &c_exp,
        &c_search, &c_ref, opt);
      bool stopped = c_exp || c_search || c_ref;

      if(!ok)
      {
        if(c_exp || c_search)
        {
          *indet_fail = true;
        } else if(c_ref) {
          if(ref_fail != NULL)
            *ref_fail = true;
          else
            *indet_fail = true;
        } else {
          if(errorf != NULL)
            ast_error_frame(errorf, sub_m,
              "type parameter constraint %s is not a supertype of %s",
              ast_print_type(sub_c, opt->strtab),
              ast_print_type(super_c, opt->strtab));

          *definite_fail = true;
        }
      }

      if(ok || stopped)
      {
        stops_t saved = stops_now();

        if(!is_typeparam_constructable_sub(sub_m,
          (orig_sub_tp != NULL) ? orig_sub_tp : sub_tp, super_tp, super_tps,
          errorf, opt))
        {
          if(search_stopped_since(saved))
            *indet_fail = true;
          else if(stopped_since(saved))
            *(ref_fail != NULL ? ref_fail : indet_fail) = true;
          else
            *definite_fail = true;
        }

        stops_restore(saved);
      }

      sub_tp = ast_sibling(sub_tp);
      if(orig_sub_tp != NULL)
        orig_sub_tp = ast_sibling(orig_sub_tp);
      super_tp = ast_sibling(super_tp);
    }

    if(r_sub != sub_m)
      ast_free_unattached(r_sub);
  }
}

// One method of a method group that can be reached: a specialization with its
// simplified guard, or the unguarded method, which has no guard.
typedef struct group_method_t
{
  ast_t* method;
  ast_t* src;
  ast_t* guard;
  ast_t* tps;
} group_method_t;

static group_method_t group_method(simplified_methodgroup_t* g, size_t index)
{
  group_method_t m = {NULL, NULL, NULL, NULL};

  if(index < g->spec_count)
  {
    m.method = g->specs[index];
    m.src = g->spec_srcs[index];
    m.guard = g->spec_guards[index];
    m.tps = g->spec_tps[index];
  } else {
    m.method = g->effective_default;
    m.src = g->effective_default_src;
  }

  return m;
}

// The number of methods of a group to compare: its specializations, and its
// unguarded method if that is known.
static size_t group_method_count(simplified_methodgroup_t* g)
{
  return g->spec_count + (g->effective_default_unresolved ? 0 : 1);
}

// Give each reference in `type` to one of `typeparams` the capability that the
// one in the same position of `narrowed` has.
static void set_typeparam_caps(ast_t* type, ast_t* typeparams,
  ast_t* narrowed)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    int index = (def != NULL) ?
      typeparam_root_index(typeparams, typeparam_root(def)) : -1;

    if(index >= 0)
    {
      ast_t* ref = ast_dup(type);
      ast_setdata(ref, ast_childidx(narrowed, (size_t)index));
      typeparam_set_cap(ref);
      type_set_start_cap(type, type_start_cap(ref));
      ast_free_unattached(ref);
    }
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    set_typeparam_caps(child, typeparams, narrowed);
}

// Copies of the two methods' signatures that both name the type parameters of
// `super`, without the narrowings of their own guards. The caller frees them.
static void signatures_without_guards(group_method_t* sub,
  group_method_t* super, ast_t** n_sub, ast_t** n_super, pass_opt_t* opt)
{
  ast_t* r_sub = reify_with_super_typeparams(sub->method, super->method,
    super->src, opt);
  *n_sub = (r_sub == sub->method) ? ast_dup(r_sub) : r_sub;
  *n_super = ast_dup(super->method);
  guard_strip_method_narrowings(*n_sub, sub->src);
  guard_strip_method_narrowings(*n_super, super->src);
}

// Whether the method `sub` overrides the method `super` for the types that
// satisfy `bounds`: the clauses of both methods' guards.
static guard_rel_t fun_overrides_under_bounds(group_method_t* sub,
  group_method_t* super, guard_bounds_t* bounds, bool* search_out,
  bool* exp_out, bool* ref_out, errorframe_t* errorf, pass_opt_t* opt)
{
  bool definite = false;
  bool indet = false;
  check_method_structural_requirements(sub->method, super->method, NULL,
    false, &definite, &indet, NULL, errorf, opt);

  if(definite)
    return GUARD_REL_NO;

  // The bounds have the narrowings of both guards.
  ast_t* n_sub;
  ast_t* n_super;
  signatures_without_guards(sub, super, &n_sub, &n_super, opt);
  ast_t* super_typeparams = ast_childidx(super->method, 2);

  if(ast_id(super_typeparams) != TK_NONE)
  {
    // The bounds can narrow the constraint of a type parameter of the method,
    // which can change its capability. Only the capability is taken from the
    // narrowed copy. A type that refers to the copy would be a new type each
    // time, and a check of a recursive type wouldn't find that it's checking
    // the same pair again.
    ast_t* narrowed = guard_dup_rebound_typeparams(super_typeparams);
    guard_bounds_apply(bounds, narrowed);
    guard_refresh_method_typeparam_caps(narrowed, narrowed);
    set_typeparam_caps(n_sub, super_typeparams, narrowed);
    set_typeparam_caps(n_super, super_typeparams, narrowed);
    ast_free_unattached(narrowed);
  }

  guard_bounds_apply(bounds, n_sub);
  guard_bounds_apply(bounds, n_super);
  guard_bounds_apply_dependent(bounds, n_sub, false);
  guard_bounds_apply_dependent(bounds, n_super, false);

  size_t saved_exp = expansive_guard_stops;
  size_t saved_nm = non_monotone_guard_stops;
  size_t saved_search = search_guard_stops;
  bool saved_poisoned = subtype_cache_subtree_poisoned_get();

  // First compare without the bounds of dependent type parameters in type
  // arguments. A method that returns its own interface for such a type
  // parameter would get narrower type arguments each time, and a check of that
  // never ends at a pair it has seen. run_whole_check ignores the result of a
  // check with `errorf`, so that one only makes the messages of the full
  // comparison.
  bool ok = (errorf == NULL) &&
    is_reified_fun_sub_fun(n_sub, sub->method, n_super, true, false, NULL, opt);

  bool stopped = !ok && ((expansive_guard_stops != saved_exp) ||
    (search_guard_stops != saved_search));

  if(!ok && (!stopped || (second_comparisons < SUBTYPE_SECOND_COMPARISONS)))
  {
    bool more = guard_bounds_apply_dependent(bounds, n_sub, true);
    more = guard_bounds_apply_dependent(bounds, n_super, true) || more;

    if(more || (errorf != NULL))
    {
      if(stopped)
        second_comparisons++;

      expansive_guard_stops = saved_exp;
      non_monotone_guard_stops = saved_nm;
      search_guard_stops = saved_search;
      subtype_cache_subtree_poisoned_set(saved_poisoned);
      ok = is_reified_fun_sub_fun(n_sub, sub->method, n_super, true, false,
        errorf, opt);
    }
  }

  bool exp_stopped = !ok && (expansive_guard_stops != saved_exp);
  bool search_stopped = !ok && (search_guard_stops != saved_search);
  bool ref_stopped = !ok && !exp_stopped && !search_stopped &&
    (non_monotone_guard_stops != saved_nm);
  expansive_guard_stops = saved_exp;
  non_monotone_guard_stops = saved_nm;
  search_guard_stops = saved_search;
  subtype_cache_subtree_poisoned_set(saved_poisoned);

  ast_free_unattached(n_sub);
  ast_free_unattached(n_super);

  if(ok)
    return GUARD_REL_YES;

  // The bounds can leave out a clause, so a failed check doesn't show that the
  // signature is wrong.
  bool omits = guard_bounds_omits_clause(bounds);

  if(exp_stopped || search_stopped || ref_stopped || omits)
  {
    *search_out = search_stopped || omits;
    *exp_out = exp_stopped;
    *ref_out = ref_stopped;
    return GUARD_REL_INDETERMINATE;
  }

  return GUARD_REL_NO;
}

// Whether one of the first `count` methods of the group is chosen for every
// type that satisfies the conjunction, or the next method is because of one of
// the first `alts` alternatives of its guard.
static PONY_NOINLINE guard_rel_t group_earlier_covers(
  simplified_methodgroup_t* group, size_t count, size_t alts,
  guard_conj_t* conj, ast_t* dst_tps, pass_opt_t* opt)
{
  guard_rel_t res = GUARD_REL_NO;

  for(size_t p = 0; (p < count) && (res != GUARD_REL_YES); p++)
  {
    group_method_t e = group_method(group, p);
    res = guard_rel_or(res, guard_conj_covered_by(conj, e.guard, e.tps,
      dst_tps, opt));
  }

  for(size_t a = 0; (a < alts) && (res != GUARD_REL_YES); a++)
  {
    group_method_t e = group_method(group, count);
    res = guard_rel_or(res, guard_conj_covered_by(conj, guard_alt(e.guard, a),
      e.tps, dst_tps, opt));
  }

  return res;
}

// Which interfaces names_interface looks for: the ones that have methods, the
// ones with a type parameter in their type arguments, or those of the second
// kind that have a method whose signature or guard names one of that kind too.
typedef enum
{
  INTERFACE_WITH_METHODS,
  INTERFACE_OF_TYPEPARAM,
  INTERFACE_THAT_LEADS_ON
} interface_kind_t;

static bool names_interface(ast_t* ast, interface_kind_t kind, int aliases);

// Whether the signature or the guard of a method in `members` names an
// interface of a type parameter. `members` has methods and groups of them.
static bool methods_lead_on(ast_t* members, int aliases)
{
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    switch(ast_id(m))
    {
      case TK_FUN:
      case TK_BE:
      case TK_NEW:
        // The type parameters, the parameters, the result and the guard.
        for(size_t i = 2; i <= 5; i++)
        {
          if(names_interface(ast_childidx(m, i), INTERFACE_OF_TYPEPARAM,
            aliases))
            return true;
        }
        break;

      default:
        if(methods_lead_on(m, aliases))
          return true;
    }
  }

  return false;
}

static bool is_interface_of_kind(ast_t* type, interface_kind_t kind,
  int aliases)
{
  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || (ast_id(def) != TK_INTERFACE))
    return false;

  ast_t* members = ast_childidx(def, 4);

  if(kind == INTERFACE_WITH_METHODS)
    return ast_childcount(members) > 0;

  if(!type_has_typeparamref(ast_childidx(type, 2)))
    return false;

  return (kind == INTERFACE_OF_TYPEPARAM) || methods_lead_on(members, aliases);
}

// Whether `ast` names an interface of the given kind. Also true if that isn't
// known after `aliases` aliases, since an alias can be recursive.
static bool names_interface(ast_t* ast, interface_kind_t kind, int aliases)
{
  if((ast_id(ast) == TK_NOMINAL) && is_interface_of_kind(ast, kind, aliases))
    return true;

  if(ast_id(ast) == TK_TYPEALIASREF)
  {
    if(aliases == 0)
      return true;

    ast_t* unfolded = count_unfolded(typealias_unfold(ast));
    bool found = (unfolded == NULL) ||
      names_interface(unfolded, kind, aliases - 1);
    ast_free_unattached(unfolded);
    return found;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(names_interface(child, kind, aliases))
      return true;
  }

  return false;
}

static const int MAX_ALIASES = 4;

static bool pre_boundary_local_refutes(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool isect_iface, errorframe_t* errorf,
  pass_opt_t* opt);

static bool assumption_implies(ast_t* query_sub, ast_t* query_super,
  ast_t* stored_sub, ast_t* stored_super, int tag);

// Whether a check of `sub` against `super`, the same type of two signatures,
// looks at an interface of the given kind. If this check is already in
// progress, it ends at once.
static bool compares_interface(ast_t* sub, ast_t* super, interface_kind_t kind)
{
  return !type_same_tree(sub, super) &&
    (names_interface(sub, kind, MAX_ALIASES) ||
      names_interface(super, kind, MAX_ALIASES)) &&
    !type_assume_hits_below_floor(TYPE_ASSUME_SUBTYPE, sub, super,
      type_assume_depth(TYPE_ASSUME_SUBTYPE), assumption_implies);
}

// Whether a check of one signature against the other looks at an interface of
// the given kind.
static bool signatures_compare_interface(ast_t* sub, ast_t* super,
  interface_kind_t kind)
{
  if(compares_interface(ast_childidx(sub, 4), ast_childidx(super, 4), kind))
    return true;

  // The type parameters and the parameters have their types in the same place.
  for(size_t list = 2; list <= 3; list++)
  {
    ast_t* a = ast_child(ast_childidx(sub, list));
    ast_t* b = ast_child(ast_childidx(super, list));

    for(; (a != NULL) && (b != NULL); a = ast_sibling(a), b = ast_sibling(b))
    {
      // The subtype's method has to accept what the supertype's does.
      if(compares_interface(ast_childidx(b, 1), ast_childidx(a, 1), kind))
        return true;
    }
  }

  return false;
}

// Whether the type parameters, the parameters or the result of the method with
// number `method` name an interface that has methods.
static bool signature_names_interface(simplified_methodgroup_t* group,
  size_t method)
{
  ast_t* fun = group_method(group, method).method;

  for(size_t i = 2; i <= 4; i++)
  {
    if(names_interface(ast_childidx(fun, i), INTERFACE_WITH_METHODS,
      MAX_ALIASES))
      return true;
  }

  return false;
}

// Whether a guard of the group's methods up to number `last` names an interface
// of the given kind.
static bool guards_name_interface(simplified_methodgroup_t* group, size_t last,
  interface_kind_t kind)
{
  for(size_t p = 0; p <= last; p++)
  {
    ast_t* guard = group_method(group, p).guard;

    if((guard != NULL) && names_interface(guard, kind, MAX_ALIASES))
      return true;
  }

  return false;
}

// Whether to check the signatures of method `j` of the subtype and method `i`
// of the supertype before the guards of earlier methods. Either check can lead
// to many others, if it compares the methods of interfaces. So the signatures
// go first if they don't do that. They also do if a guard names a recursive
// interface of a type parameter, which is compared again for each new type
// parameter, and the signatures don't compare one.
static PONY_NOINLINE bool check_signature_first(
  simplified_methodgroup_t* sub_g, size_t j, simplified_methodgroup_t* super_g,
  size_t i, pass_opt_t* opt)
{
  group_method_t sub = group_method(sub_g, j);
  group_method_t super = group_method(super_g, i);

  // The signature check ends at once.
  if(!method_shape_compatible(sub.method, super.method, false, NULL))
    return true;

  ast_t* n_sub;
  ast_t* n_super;
  signatures_without_guards(&sub, &super, &n_sub, &n_super, opt);
  bool first = !signatures_compare_interface(n_sub, n_super,
    INTERFACE_WITH_METHODS) ||
    (!signatures_compare_interface(n_sub, n_super, INTERFACE_THAT_LEADS_ON) &&
    (guards_name_interface(sub_g, j, INTERFACE_THAT_LEADS_ON) ||
    guards_name_interface(super_g, i, INTERFACE_THAT_LEADS_ON)));
  ast_free_unattached(n_sub);
  ast_free_unattached(n_super);
  return first;
}

// Make a conjunction of each alternative that group_earlier_covers looks at,
// and return their number. With NULL for `conjs`, only return the number.
static size_t group_earlier_conjs(simplified_methodgroup_t* group, size_t count,
  size_t alts, ast_t* dst_tps, guard_conj_t** conjs, pass_opt_t* opt)
{
  size_t found = 0;
  size_t end = (alts > 0) ? (count + 1) : count;

  for(size_t p = 0; p < end; p++)
  {
    group_method_t e = group_method(group, p);
    size_t alt_end = (p < count) ? guard_alt_count(e.guard) : alts;

    for(size_t a = 0; a < alt_end; a++)
    {
      if(conjs != NULL)
        conjs[found] = guard_conj_make(guard_alt(e.guard, a), e.tps, NULL, NULL,
          dst_tps, opt);

      found++;
    }
  }

  return found;
}

typedef struct
{
  ast_t* sub_tps;
  ast_t* super_tps;
  ast_t* sub_params;
  ast_t* super_params;
  ast_t* sub_result;
  ast_t* super_result;
  bool* tp_needs_concrete;
  size_t tp_count;
  bool bare;
  bool is_fun;
  token_id super_cap;
  bool check_default;
} method_pair_t;

// Whether closed `sub` definitely fails to satisfy closed `super` (under bare
// exactness, consumed parameter subtyping, or plain result subtyping) with no
// guard stops. Callers must ensure neither type contains a type parameter or
// `this`.
static bool closed_type_pair_fails(ast_t* sub, ast_t* super, bool bare,
  bool consume_non_bare, pass_opt_t* opt)
{
  bool fails = false;

  if(bare)
  {
    ast_t* e_sub = exact_signature_type(sub, opt);
    ast_t* e_super = exact_signature_type(super, opt);

    if((e_sub != NULL) && (e_super != NULL))
    {
      bool stopped = false;

      if((!is_x_sub_x_noting_guard(e_sub, e_super, CHECK_CAP_EQ, &stopped,
          opt) && !stopped) ||
        (!is_x_sub_x_noting_guard(e_super, e_sub, CHECK_CAP_EQ, &stopped,
          opt) && !stopped))
        fails = true;
    }

    if(e_sub != sub)
      ast_free_unattached(e_sub);

    if(e_super != super)
      ast_free_unattached(e_super);
  }
  else if(consume_non_bare)
  {
    ast_t* c_sub = consume_type(sub, TK_NONE, false, NULL, opt);
    ast_t* c_super = consume_type(super, TK_NONE, false, NULL, opt);

    if((c_sub != NULL) && (c_super != NULL))
    {
      bool stopped = false;

      if(!is_x_sub_x_noting_guard(c_sub, c_super, CHECK_CAP_SUB, &stopped,
        opt) && !stopped)
        fails = true;
    }

    if(c_sub != sub)
      ast_free_unattached(c_sub);

    if(c_super != super)
      ast_free_unattached(c_super);
  }
  else
  {
    bool stopped = false;

    if(!is_x_sub_x_noting_guard(sub, super, CHECK_CAP_SUB, &stopped, opt) &&
      !stopped)
      fails = true;
  }

  return fails;
}

// Like closed_type_pair_fails, also instantiating `this` with each valid
// receiver capability for `fun` methods when `this` appears in the signature.
static bool sig_type_pair_fails(ast_t* sub, ast_t* super,
  const method_pair_t* pair, bool consume_non_bare, pass_opt_t* opt)
{
  if(type_has_typeparamref(sub) || type_has_typeparamref(super))
    return false;

  if(!type_contains_thistype(sub) && !type_contains_thistype(super))
    return closed_type_pair_fails(sub, super, pair->bare, consume_non_bare,
      opt);

  if(!pair->is_fun || (pair->super_cap == TK_AT))
    return false;

  static const token_id caps[] = {TK_REF, TK_VAL, TK_BOX};

  for(size_t i = 0; i < 3; i++)
  {
    if(!cap_fits(caps[i], TK_NONE, pair->super_cap, TK_NONE))
      continue;

    ast_t* this_cap = ast_from(super, caps[i]);
    ast_t* s_rep = viewpoint_replacethis(ast_dup(sub), this_cap, false, opt);
    ast_t* t_rep = viewpoint_replacethis(ast_dup(super), this_cap, false, opt);
    bool fails = !type_contains_thistype(s_rep) &&
      !type_contains_thistype(t_rep) &&
      closed_type_pair_fails(s_rep, t_rep, pair->bare, consume_non_bare, opt);
    ast_free_unattached(s_rep);
    ast_free_unattached(t_rep);
    ast_free_unattached(this_cap);

    if(fails)
      return true;
  }

  return false;
}

static bool type_has_cap_set(ast_t* type)
{
  if(type == NULL)
    return false;

  if(is_cap_set(ast_id(type)))
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(type_has_cap_set(child))
      return true;
  }

  return false;
}

static bool type_has_external_typeparam(ast_t* type, ast_t* allowed_tps)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* root = (def != NULL) ? typeparam_root(def) : NULL;
    return (root == NULL) || (typeparam_root_index(allowed_tps, root) < 0);
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(type_has_external_typeparam(child, allowed_tps))
      return true;
  }

  return false;
}

// Whether the subtype's method doesn't override the supertype's for the type
// arguments `args` of `tps`. Structural checks (`?`, `noalloc`, and
// check_method_structural_requirements) have already run.
//
// Results always follow check_fun_result. When `pair->check_default` is true,
// constraints, constructability, and parameters also follow
// check_fun_constraints, typeparam_constructable_agrees, and check_fun_params.
static bool method_pair_fails_for_typeargs(void* context, ast_t* tps,
  ast_t* args, pass_opt_t* opt)
{
  // A capability set (e.g. from reducing an arrow like `V->C #read` in
  // guard_conj_find_typeargs) is never a legal concrete type argument.
  for(ast_t* arg = (args != NULL) ? ast_child(args) : NULL; arg != NULL;
    arg = ast_sibling(arg))
  {
    if(type_has_cap_set(arg))
      return false;
  }

  method_pair_t* pair = (method_pair_t*)context;
  ast_t* r_sub = counted_reify(pair->sub_result, tps, args, opt);
  ast_t* r_super = counted_reify(pair->super_result, tps, args, opt);
  bool fails = sig_type_pair_fails(r_sub, r_super, pair, false, opt);
  ast_free_unattached(r_sub);
  ast_free_unattached(r_super);

  if(fails || !pair->check_default)
    return fails;

  ast_t* sub_tp = (pair->sub_tps != NULL) ? ast_child(pair->sub_tps) : NULL;
  ast_t* super_tp = (pair->super_tps != NULL) ?
    ast_child(pair->super_tps) : NULL;
  size_t tp_idx = 0;

  while((sub_tp != NULL) && (super_tp != NULL))
  {
    int idx = (tps != NULL) ?
      typeparam_root_index(tps, typeparam_root(super_tp)) : -1;
    ast_t* arg = (idx >= 0) ? ast_childidx(args, (size_t)idx) : NULL;

    if((arg != NULL) && !type_has_typeparamref(arg) &&
      !type_contains_thistype(arg))
    {
      ast_t* sub_c = ast_childidx(sub_tp, 1);

      if((ast_id(sub_c) != TK_NONE) && !is_own_constraint(sub_c, sub_tp) &&
        !is_own_constraint(sub_c, super_tp))
      {
        ast_t* r_sub_c = counted_reify(sub_c, tps, args, opt);

        if(!type_has_typeparamref(r_sub_c) && !type_contains_thistype(r_sub_c))
        {
          bool stopped = false;

          if(!is_subtype_constraint_noting_guard(arg, r_sub_c, &stopped, opt) &&
            !stopped)
          {
            ast_free_unattached(r_sub_c);
            return true;
          }
        }

        ast_free_unattached(r_sub_c);
      }

      if((tp_idx < pair->tp_count) && pair->tp_needs_concrete[tp_idx] &&
        !is_constructable(super_tp))
      {
        bool arg_stopped = false;
        bool saved_sr = sound_refutation;

        if(!sound_refutation && is_type_closed(arg, opt))
          sound_refutation = true;

        bool arg_concrete = constraint_guarantees_concrete(arg, NULL,
          &arg_stopped, opt);
        sound_refutation = saved_sr;

        if(!arg_concrete && !arg_stopped)
          return true;
      }
    }

    tp_idx++;
    sub_tp = ast_sibling(sub_tp);
    super_tp = ast_sibling(super_tp);
  }

  ast_t* sub_param = (pair->sub_params != NULL) ?
    ast_child(pair->sub_params) : NULL;
  ast_t* super_param = (pair->super_params != NULL) ?
    ast_child(pair->super_params) : NULL;

  while((sub_param != NULL) && (super_param != NULL))
  {
    ast_t* r_sub_p = counted_reify(ast_childidx(sub_param, 1), tps, args, opt);
    ast_t* r_super_p = counted_reify(ast_childidx(super_param, 1), tps, args,
      opt);
    bool param_fails = sig_type_pair_fails(r_super_p, r_sub_p, pair, true, opt);
    ast_free_unattached(r_sub_p);
    ast_free_unattached(r_super_p);

    if(param_fails)
      return true;

    sub_param = ast_sibling(sub_param);
    super_param = ast_sibling(super_param);
  }

  return false;
}

// Whether one joint choice of type arguments satisfies `conj`, fails every
// earlier specialization guard in `sub_g` and `super_g`, and shows that method
// j of `sub_g` does not override method i of `super_g`. False if no such joint
// witness was found.
static PONY_NOINLINE bool group_pair_fails_for_typeargs(
  simplified_methodgroup_t* sub_g, size_t j, simplified_methodgroup_t* super_g,
  size_t i, size_t super_alts, guard_conj_t* conj, ast_t* dst_tps,
  bool structural_checked, bool exact, pass_opt_t* opt)
{
  group_method_t sub_m = group_method(sub_g, j);
  group_method_t super_m = group_method(super_g, i);
  ast_t* sub = sub_m.method;
  ast_t* super = super_m.method;

  bool struct_fails =
    ((ast_id(ast_childidx(sub, 6)) == TK_QUESTION) &&
      (ast_id(ast_childidx(super, 6)) != TK_QUESTION)) ||
    (ast_has_annotation(super, "noalloc", opt->strtab) &&
      !ast_has_annotation(sub, "noalloc", opt->strtab));

  if(!struct_fails && !structural_checked)
  {
    bool definite = false;
    bool indet = false;
    check_method_structural_requirements(sub, super, NULL, false, &definite,
      &indet, NULL, NULL, opt);
    struct_fails = definite;
  }

  size_t sub_count = group_earlier_conjs(sub_g, j, 0, dst_tps, NULL, opt);
  size_t count = sub_count +
    group_earlier_conjs(super_g, i, super_alts, dst_tps, NULL, opt);
  size_t size = count * sizeof(guard_conj_t*);
  guard_conj_t** earlier = (count > 0) ?
    (guard_conj_t**)ponyint_pool_alloc_size(size) : NULL;

  if(count > 0)
  {
    group_earlier_conjs(sub_g, j, 0, dst_tps, earlier, opt);
    group_earlier_conjs(super_g, i, super_alts, dst_tps, earlier + sub_count,
      opt);
  }

  stops_t before = stops_now();
  bool found = false;

  if(struct_fails)
  {
    bool saved_sr = sound_refutation;
    sound_refutation = false;
    found = guard_conj_find_typeargs(conj, earlier, count, dst_tps, NULL, NULL,
      opt);
    sound_refutation = saved_sr;
  } else {
    bool check_default = (j == sub_g->spec_count) && (i == super_g->spec_count);
    ast_t* with_super_tps = reify_with_super_typeparams(sub, super,
      super_m.src, opt);

    ast_t* orig_sub_tps = ast_childidx(sub, 2);

    method_pair_t pair;
    memset(&pair, 0, sizeof(method_pair_t));
    pair.super_tps = ast_childidx(super, 2);
    pair.sub_result = ast_dup(ast_childidx(with_super_tps, 4));
    pair.super_result = ast_dup(ast_childidx(super, 4));
    pair.bare = exact;
    pair.is_fun = (ast_id(sub) == TK_FUN) && (ast_id(super) == TK_FUN);
    pair.super_cap = ast_id(ast_child(super));
    pair.check_default = check_default;
    guard_strip_method_narrowings(pair.sub_result, sub_m.src);
    guard_strip_method_narrowings(pair.super_result, super_m.src);

    size_t tp_needs_size = 0;

    if(check_default)
    {
      pair.sub_tps = ast_dup(ast_childidx(with_super_tps, 2));
      pair.sub_params = ast_dup(ast_childidx(with_super_tps, 3));
      pair.super_params = ast_dup(ast_childidx(super, 3));
      guard_strip_method_narrowings(pair.sub_tps, sub_m.src);
      guard_strip_method_narrowings(pair.sub_params, sub_m.src);
      guard_strip_method_narrowings(pair.super_params, super_m.src);

      size_t n_tps = (pair.sub_tps != NULL) ? ast_childcount(pair.sub_tps) : 0;

      if(n_tps > 0)
      {
        tp_needs_size = n_tps * sizeof(bool);
        pair.tp_needs_concrete = (bool*)ponyint_pool_alloc_size(tp_needs_size);
        pair.tp_count = n_tps;

        ast_t* orig_tp = (orig_sub_tps != NULL) ?
          ast_child(orig_sub_tps) : NULL;
        ast_t* sub_tp = ast_child(pair.sub_tps);

        for(size_t k = 0; k < n_tps; k++)
        {
          ast_t* check_tp = (orig_tp != NULL) ? orig_tp : sub_tp;
          ast_t* orig_tps = (orig_tp != NULL) ? orig_sub_tps : NULL;
          pair.tp_needs_concrete[k] = typeparam_needs_concrete(check_tp,
            orig_tps, opt);

          if(orig_tp != NULL)
            orig_tp = ast_sibling(orig_tp);

          if(sub_tp != NULL)
            sub_tp = ast_sibling(sub_tp);
        }
      }
    }

    if(with_super_tps != sub)
      ast_free_unattached(with_super_tps);

    bool saved_sr = sound_refutation;
    sound_refutation = false;
    found = guard_conj_find_typeargs(conj, earlier, count, dst_tps,
      method_pair_fails_for_typeargs, &pair, opt);
    sound_refutation = saved_sr;

    if(pair.tp_needs_concrete != NULL)
      ponyint_pool_free_size(tp_needs_size, pair.tp_needs_concrete);

    ast_free_unattached(pair.sub_result);
    ast_free_unattached(pair.super_result);
    ast_free_unattached(pair.sub_tps);
    ast_free_unattached(pair.sub_params);
    ast_free_unattached(pair.super_params);
  }

  stops_restore(before);

  for(size_t c = 0; c < count; c++)
    guard_conj_free(earlier[c]);

  if(earlier != NULL)
    ponyint_pool_free_size(size, earlier);

  return found;
}

// Whether the subtype's method `s` (number `j`) and the supertype's method `t`
// (number `i`) agree for every type that both can be chosen for. For each
// alternative of the one guard with each alternative of the other, one of
// these holds: no type satisfies both, an earlier method of the subtype or of
// the supertype is chosen for every type that satisfies both, or `s`
// overrides `t` for the types that satisfy both. If `super_alt` isn't NULL,
// it is the number of the only alternative of `t`'s guard to check.
static guard_rel_t group_methods_compatible(simplified_methodgroup_t* sub_g,
  size_t j, simplified_methodgroup_t* super_g, size_t i,
  const size_t* super_alt, bool pair_is_closed, bool* search_undecided_out,
  bool* expansive_out, bool* refutation_out, errorframe_t* errorf,
  pass_opt_t* opt)
{
  group_method_t s = group_method(sub_g, j);
  group_method_t t = group_method(super_g, i);
  ast_t* dst_tps = ast_childidx(t.method, 2);

  if(ast_id(dst_tps) != TK_TYPEPARAMS)
    dst_tps = NULL;

  size_t dst_count = (dst_tps != NULL) ? ast_childcount(dst_tps) : 0;
  *search_undecided_out = false;
  *expansive_out = false;
  *refutation_out = false;

  // The alternatives before `super_alt` are parts of their own, as if they were
  // the guards of earlier methods.
  size_t super_alts = (super_alt != NULL) ? *super_alt : 0;

  // The guards can't be written with one list of type parameters.
  if(((s.guard != NULL) && (s.tps != NULL) &&
      (ast_childcount(s.tps) != dst_count)) ||
    ((t.guard != NULL) && (t.tps != NULL) &&
      (ast_childcount(t.tps) != dst_count)))
  {
    if(errorf != NULL)
      ast_error_frame(errorf, s.method,
        "methods have a different number of type parameters");

    return GUARD_REL_NO;
  }

  guard_rel_t res = GUARD_REL_YES;

  bool signature_first = check_signature_first(sub_g, j, super_g, i,
    opt);

  bool some_expansive = false;
  bool some_search_undecided = false;
  bool some_ref_only = false;

  for(size_t h = 0; (h < guard_alt_count(s.guard)) && (res != GUARD_REL_NO);
    h++)
  {
    for(size_t g = 0; (g < guard_alt_count(t.guard)) && (res != GUARD_REL_NO);
      g++)
    {
      if((super_alt != NULL) && (g != *super_alt))
        continue;

      subtype_temp_typeparam_enter();
      guard_conj_t* conj = guard_conj_make(guard_alt(s.guard, h), s.tps,
        guard_alt(t.guard, g), t.tps, dst_tps, opt);
      bool saved_sr = sound_refutation;
      sound_refutation = false;
      guard_rel_t ok = guard_conj_unsatisfiable(conj, opt);
      sound_refutation = saved_sr;
      bool search_undecided = (ok == GUARD_REL_INDETERMINATE);
      bool expansive = false;
      bool refutation = false;
      guard_bounds_t* bounds = NULL;

      for(int step = 0; (step < 2) && (ok != GUARD_REL_YES); step++)
      {
        if((step == 0) == signature_first)
        {
          // A check that stops while this makes the bounds says nothing about
          // the two methods.
          stops_t before = stops_now();
          sound_refutation = false;
          bounds = guard_conj_bounds(conj, opt);
          sound_refutation = saved_sr;
          stops_restore(before);
          bool sig_search = false;
          bool sig_exp = false;
          bool sig_ref = false;
          guard_rel_t sig = fun_overrides_under_bounds(&s, &t, bounds,
            &sig_search, &sig_exp, &sig_ref, NULL, opt);

          if(sig == GUARD_REL_INDETERMINATE)
          {
            search_undecided = search_undecided || sig_search;
            expansive = expansive || sig_exp;
            refutation = refutation || sig_ref;
          }

          ok = guard_rel_or(ok, sig);
        } else {
          // Open-type guard covering uses guard.c's 3-valued logic.
          sound_refutation = false;
          guard_rel_t cov = guard_rel_or(
            group_earlier_covers(sub_g, j, 0, conj, dst_tps, opt),
            group_earlier_covers(super_g, i, super_alts, conj, dst_tps, opt));
          sound_refutation = saved_sr;

          if(cov == GUARD_REL_INDETERMINATE)
            search_undecided = true;

          ok = guard_rel_or(ok, cov);
        }
      }

      if(ok != GUARD_REL_YES)
      {
        sound_refutation = false;
        bool never = guard_conj_never_holds(conj, opt);
        sound_refutation = saved_sr;

        if(never)
          ok = GUARD_REL_YES;
      }

      bool differ = (ok == GUARD_REL_NO);

      // A definite no needs type arguments that show it, unless unshown_is_no
      // is set. The checks above can miss that there are none.
      if((ok == GUARD_REL_NO) && !unshown_is_no &&
        !group_pair_fails_for_typeargs(sub_g, j, super_g, i, super_alts, conj,
          dst_tps, false, false, opt))
      {
        ok = GUARD_REL_INDETERMINATE;
        search_undecided = true;
        unshown_count++;
      }

      // When both compared types are closed and the open-type signature check
      // stopped only on sound_refutation imprecision (e.g. an F-bounded
      // intersection method type parameter), concrete witness type arguments
      // can still prove a definite failure.
      if((ok == GUARD_REL_INDETERMINATE) && refutation && !search_undecided &&
        !expansive && pair_is_closed &&
        group_pair_fails_for_typeargs(sub_g, j, super_g, i, super_alts, conj,
          dst_tps, false, false, opt))
      {
        ok = GUARD_REL_NO;
        refutation = false;
        differ = true;
      }

      if(ok == GUARD_REL_INDETERMINATE)
      {
        if(search_undecided)
          some_search_undecided = true;
        else if(expansive)
          some_expansive = true;
        else if(refutation)
          some_ref_only = true;
      }

      // Say why the subtype's method doesn't override the supertype's for the
      // types that satisfy both guards, even if ponyc finds no such types.
      if(differ && (errorf != NULL) && (bounds != NULL))
      {
        bool ig_s = false;
        bool ig_e = false;
        bool ig_r = false;
        fun_overrides_under_bounds(&s, &t, bounds, &ig_s, &ig_e, &ig_r, errorf,
          opt);
      }

      subtype_temp_typeparam_leave();

      if(bounds != NULL)
        guard_bounds_free(bounds);

      guard_conj_free(conj);
      res = guard_rel_and(res, ok);
    }
  }

  if(res == GUARD_REL_INDETERMINATE)
  {
    if(some_ref_only)
    {
      *search_undecided_out = false;
      *expansive_out = false;
      *refutation_out = true;
    }
    else
    {
      *search_undecided_out = some_search_undecided;
      *expansive_out = some_expansive;
      *refutation_out = false;
    }
  }

  return res;
}

// Report that the unguarded methods of two types don't match.
static PONY_NOINLINE void group_defaults_error(group_check_t* c, bool bare,
  bool unshown, errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* at = c->sub_g->effective_default_src;

  if(bare)
  {
    ast_error_frame(errorf, at,
      "%s is not a subtype of %s: two bare lambda types must have the "
      "same parameter types and result type",
      ast_print_type(c->sub, opt->strtab),
      ast_print_type(c->super, opt->strtab));
  }
  else if(unshown)
  {
    ast_error_frame(errorf, at,
      "%s is not a subtype of %s: this method '%s' doesn't match the "
      "supertype's, and ponyc can't tell whether the two are ever "
      "chosen for the same types",
      ast_print_type(c->sub, opt->strtab),
      ast_print_type(c->super, opt->strtab),
      ast_name(c->super_member_id));
  }
  else
  {
    ast_error_frame(errorf, at,
      "%s is not a subtype of %s: "
      "method '%s' has an incompatible signature",
      ast_print_type(c->sub, opt->strtab),
      ast_print_type(c->super, opt->strtab),
      ast_name(c->super_member_id));
  }
}

// Compare the unguarded methods of a bare type and its supertype in the other
// direction: the supertype's has to be a subtype of the subtype's too.
// `sig_ok`, `sig_exp` and `sig_nm` are the result of the first direction. This
// returns false if its own result replaces that one: if it definitely fails, or
// if it has no answer and `sig_ok` is true. `sig_exp` and `sig_nm` are its
// stops then.
//
// A value of a bare type is a C function pointer. Nothing can convert the
// arguments or the result of a call to it, so the parameter types and the
// result types have to be statically equivalent. The supertype can leave out
// default arguments: a call through it has all the arguments then.
//
// These have the same rule, and need the same change if it changes:
// - takes_written_types and join_type in expr/lambda.c. Otherwise the inference
//   of a bare lambda can wrongly rule out a type, or choose one of two
//   different types.
// - same_bare_signature in expr/control.c. combine_as_expected_type relies on
//   branches that fit one bare type having the same signature. Otherwise valid
//   branches can be an error.
// - same_type and can_be_same_type in expr/reference.c. Otherwise `addressof`
//   can accept a bare lambda with another signature, or reject a valid one.
//
// overlap_step in type/overlap.c relies on this rule too. If a type could be a
// subtype of two bare types that aren't subtypes of each other, could_overlap
// would wrongly say that two types never overlap.
static PONY_NOINLINE bool bare_methods_match(simplified_methodgroup_t* sub_g,
  simplified_methodgroup_t* super_g, bool sig_ok, bool* sig_exp,
  bool* sig_search, bool* sig_ref, pass_opt_t* opt)
{
  bool back_exp = false;
  bool back_search = false;
  bool back_ref = false;
  bool back_ok = is_fun_sub_fun_noting_guard(super_g->effective_default,
    sub_g->effective_default, false, true, &back_exp, &back_search, &back_ref,
    opt);

  if(back_ok)
    return true;

  bool back_definite = !back_exp && !back_search && !back_ref;
  bool back_ref_only = !back_exp && !back_search && back_ref;

  if(!sig_ok && !back_definite &&
    !(back_ref_only && (*sig_exp || *sig_search)))
    return true;

  *sig_exp = back_exp;
  *sig_search = back_search;
  *sig_ref = back_ref;
  return false;
}

// Whether the unguarded method of the subtype agrees with that of the
// supertype.
static void check_group_defaults(group_check_t* c, errorframe_t* errorf,
  pass_opt_t* opt)
{
  simplified_methodgroup_t* sub_g = c->sub_g;
  simplified_methodgroup_t* super_g = c->super_g;
  group_fails_t* fails = &c->fails;

  if(super_g->effective_default_unresolved ||
    sub_g->effective_default_unresolved)
  {
    check_method_structural_requirements(sub_g->raw_default,
      super_g->raw_default, NULL, true, &fails->definite, &fails->undecided,
      &fails->refutation_undecided, errorf, opt);
    fails->undecided = true;
  }
  else
  {
    bool sig_exp = false;
    bool sig_search = false;
    bool sig_ref = false;
    bool bare = is_bare(c->super, opt);
    bool sig_ok = is_fun_sub_fun_noting_guard(sub_g->effective_default,
      super_g->effective_default, true, bare, &sig_exp, &sig_search, &sig_ref,
      opt);

    bool bare_differs = (sig_ok || sig_exp || sig_search || sig_ref) && bare &&
      !bare_methods_match(sub_g, super_g, sig_ok, &sig_exp, &sig_search,
        &sig_ref, opt);

    bool sig_stopped = sig_exp || sig_search || sig_ref;
    bool unshown = !sig_stopped &&
      (sub_g->unshown_guard || super_g->unshown_guard);

    if(!sig_ok || bare_differs)
    {
      if(errorf != NULL)
      {
        if(bare_differs)
          is_fun_sub_fun(super_g->effective_default,
            sub_g->effective_default, true, false, true, errorf, opt);
        else
          is_fun_sub_fun(sub_g->effective_default,
            super_g->effective_default, true, true, bare, errorf, opt);

        if(!sig_stopped)
          group_defaults_error(c, bare, unshown, errorf, opt);
      }

      if(sig_ref)
      {
        bool incomplete = sub_g->indeterminate || super_g->indeterminate ||
          sub_g->unshown_guard || super_g->unshown_guard;
        bool struct_def = false;
        bool struct_indet = false;
        bool struct_ref = false;
        check_method_structural_requirements(sub_g->effective_default,
          super_g->effective_default, super_g->effective_default_src, false,
          &struct_def, &struct_indet, &struct_ref, NULL, opt);

        if(struct_def)
        {
          fails->definite = true;
        } else if(incomplete) {
          fails->undecided = true;
        } else if(is_type_closed(c->sub, opt) && is_type_closed(c->super, opt))
        {
          ast_t* dst_tps = ast_childidx(super_g->effective_default, 2);

          if(ast_id(dst_tps) != TK_TYPEPARAMS)
            dst_tps = NULL;

          bool shown = false;

          if(dst_tps != NULL)
          {
            subtype_temp_typeparam_enter();
            guard_conj_t* conj = guard_conj_make(NULL, NULL, NULL, NULL,
              dst_tps, opt);
            shown = group_pair_fails_for_typeargs(sub_g, sub_g->spec_count,
              super_g, super_g->spec_count, 0, conj, dst_tps, true, bare, opt);
            guard_conj_free(conj);
            subtype_temp_typeparam_leave();
          }

          if(shown)
            fails->definite = true;
          else
            fails->refutation_undecided = true;
        } else {
          fails->refutation_undecided = true;
        }

        if(fails->definite && (errorf != NULL))
          group_defaults_error(c, bare, false, errorf, opt);
      }
      else if(sig_search)
        fails->undecided = true;
      else if(sig_exp)
        fails->expansive = true;
      else if(unshown)
      {
        // This is a definite no only if it doesn't depend on the guards, such
        // as for a different number of type parameters.
        check_method_structural_requirements(sub_g->effective_default,
          super_g->effective_default, super_g->effective_default_src, true,
          &fails->definite, &fails->undecided, &fails->refutation_undecided,
          NULL, opt);
        fails->undecided = true;
        unshown_count++;
      }
      else if(((sub_g->spec_count > 0) || (super_g->spec_count > 0)) &&
        !unshown_is_no && sound_refutation)
      {
        bool struct_def = false;
        bool struct_indet = false;
        bool struct_ref = false;
        check_method_structural_requirements(sub_g->effective_default,
          super_g->effective_default, super_g->effective_default_src, false,
          &struct_def, &struct_indet, &struct_ref, NULL, opt);

        if(struct_def)
        {
          fails->definite = true;
        } else if(sub_g->indeterminate || super_g->indeterminate) {
          fails->undecided = true;
        } else if(!is_type_closed(c->sub, opt) ||
          !is_type_closed(c->super, opt)) {
          fails->refutation_undecided = true;
        } else {
          ast_t* dst_tps = ast_childidx(super_g->effective_default, 2);

          if(ast_id(dst_tps) != TK_TYPEPARAMS)
            dst_tps = NULL;

          subtype_temp_typeparam_enter();
          guard_conj_t* conj = guard_conj_make(NULL, NULL, NULL, NULL, dst_tps,
            opt);
          bool shown = group_pair_fails_for_typeargs(sub_g, sub_g->spec_count,
            super_g, super_g->spec_count, 0, conj, dst_tps, true, bare, opt);
          guard_conj_free(conj);
          subtype_temp_typeparam_leave();

          if(shown)
          {
            fails->definite = true;
          } else {
            fails->refutation_undecided = true;
            unshown_count++;
          }
        }
      }
      else
      {
        fails->definite = true;
      }
    }
  }
}

// Whether every method of the subtype that can be chosen agrees with method `i`
// of the supertype for the types that both can be chosen for (see "Pony
// compares `iftype` method specialization guards for override matching and
// shadowing" in design/PONY_LANGUAGE_DESIGN.md). check_group_defaults compares
// the two unguarded methods.
static void check_group_method(group_check_t* c, size_t i,
  errorframe_t* errorf, pass_opt_t* opt)
{
  simplified_methodgroup_t* sub_g = c->sub_g;
  simplified_methodgroup_t* super_g = c->super_g;
  group_fails_t* fails = &c->fails;
  const size_t* super_alt = (c->part != NULL) ? &c->part->alt : NULL;
  size_t sub_count = group_method_count(sub_g);

  // A specialization that was left out because its reachability isn't decided
  // could be the earlier method that covers a pair, so a pair that fails isn't
  // a definite failure.
  bool incomplete = super_g->indeterminate || sub_g->indeterminate;
  bool pair_is_closed = is_type_closed(c->sub, opt) &&
    is_type_closed(c->super, opt);

  for(size_t j = 0; j < sub_count; j++)
  {
    if((i == super_g->spec_count) && (j == sub_g->spec_count))
      continue;

    // A specialization against the supertype's own unguarded method, when
    // the subtype's unguarded method is its own too: PASS_VERIFY checks the
    // specialization against the subtype's unguarded method, which
    // check_group_defaults compares. Checking it here would only hide
    // PASS_VERIFY's error behind a provides list error.
    if((i == super_g->spec_count) && !super_g->effective_default_from_spec &&
      !sub_g->effective_default_from_spec &&
      !sub_g->effective_default_unresolved)
      continue;

    // A specialization was left out, so a failure here isn't definite and
    // gets no error frame.
    bool search_undecided = false;
    bool expansive = false;
    bool refutation = false;
    guard_rel_t rel = group_methods_compatible(sub_g, j, super_g, i,
      super_alt, pair_is_closed, &search_undecided, &expansive, &refutation,
      incomplete ? NULL : errorf, opt);

    if(rel == GUARD_REL_YES)
      continue;

    if((rel == GUARD_REL_INDETERMINATE) || incomplete)
    {
      if((rel == GUARD_REL_INDETERMINATE) && !incomplete && !search_undecided)
      {
        if(expansive)
          fails->expansive = true;

        if(refutation)
          fails->refutation_undecided = true;

        continue;
      }

      fails->undecided = true;

      if((errorf != NULL) && !incomplete)
      {
        group_method_t s = group_method(sub_g, j);
        group_method_t t = group_method(super_g, i);
        ast_error_frame(errorf, s.src,
          "%s is not a subtype of %s: ponyc can't tell whether this method "
          "'%s' and the supertype's method below are ever chosen for the "
          "same types",
          ast_print_type(c->sub, opt->strtab),
          ast_print_type(c->super, opt->strtab), ast_name(c->super_member_id));
        ast_error_frame(errorf, t.src, "the supertype's method");
      }

      continue;
    }

    fails->definite = true;

    // The result is a definite failure. The other pairs matter only for the
    // error frame.
    if(errorf == NULL)
      return;

    group_method_t s = group_method(sub_g, j);
    group_method_t t = group_method(super_g, i);
    ast_error_frame(errorf, s.src,
      "%s is not a subtype of %s: this method '%s' isn't a subtype of the "
      "supertype's method below, and ponyc can't show that the two are "
      "never chosen for the same types",
      ast_print_type(c->sub, opt->strtab),
      ast_print_type(c->super, opt->strtab),
      ast_name(c->super_member_id));
    ast_error_frame(errorf, t.src, "the supertype's method");
  }
}

// check_group_method for each method of the supertype's group that is compared.
static PONY_NOINLINE void check_group_methods(group_check_t* c,
  errorframe_t* errorf, pass_opt_t* opt)
{
  const group_part_t* part = c->part;
  size_t count = group_method_count(c->super_g);
  size_t first = (part != NULL) ? part->method : 0;
  size_t end = (part != NULL) ? (part->method + 1) :
    (c->super_g->spec_count + 1);

  // An unguarded method that isn't known has no pairs to check.
  for(size_t i = first; (i < end) && (i < count); i++)
  {
    // The result is a definite failure. The other methods matter only for the
    // error frame.
    if(c->fails.definite && (errorf == NULL))
      return;

    check_group_method(c, i, errorf, opt);
  }
}

// check_simplified_methodgroup_sub without the rule for a method that nothing
// can call.
static void check_group_parts(group_check_t* c, errorframe_t* errorf,
  pass_opt_t* opt)
{
  memset(&c->fails, 0, sizeof(group_fails_t));

  if((c->part == NULL) || (c->part->method >= c->super_g->spec_count))
  {
    check_group_defaults(c, errorf, opt);
  }
  else if(c->super_g->effective_default_unresolved ||
    c->sub_g->effective_default_unresolved)
  {
    check_method_structural_requirements(c->sub_g->raw_default,
      c->super_g->raw_default, NULL, false, &c->fails.definite,
      &c->fails.undecided, &c->fails.refutation_undecided, errorf, opt);
  }

  check_group_methods(c, errorf, opt);

  if(c->super_g->indeterminate || c->sub_g->indeterminate)
    c->fails.undecided = true;
}

// Changes `c->fails` if nothing can call the supertype's method, or if that
// isn't known.
//
// If nothing can call it, only the requirements that don't depend on its types
// count: check_method_structural_requirements without the constraints. A
// generic class can be a subtype of an interface, and with some of its type
// arguments, nothing can call one of the interface's methods. Then this has to
// be a yes too. type/overlap.c's method_shape_ok and method_check, and
// class_method_matches_iface_header, don't give NO for the other rules if this
// can apply.
static bool all_typeargs_closed(void* context, ast_t* tps, ast_t* args,
  pass_opt_t* opt)
{
  (void)context;
  (void)tps;
  (void)opt;

  for(ast_t* arg = (args != NULL) ? ast_child(args) : NULL; arg != NULL;
    arg = ast_sibling(arg))
  {
    if(type_has_typeparamref(arg) || type_contains_thistype(arg) ||
      type_has_cap_set(arg))
      return false;
  }

  return true;
}

// Whether closed concrete type arguments exist that satisfy every type
// parameter constraint of `method` (without existentially instantiating any
// free enclosing type parameter). Used when method_fits returns
// FITS_SOME_UNCERTAIN (e.g. an F-bounded constraint like
// `A: (Real[A] val & Number)`) to prove callability soundly before demoting a
// definite failure in group_fails_if_callable.
static bool method_has_concrete_typeargs(ast_t* method, pass_opt_t* opt)
{
  ast_t* tps = ast_childidx(method, 2);

  if((tps == NULL) || (ast_id(tps) != TK_TYPEPARAMS) ||
    (ast_childcount(tps) == 0) || type_contains_thistype(tps) ||
    type_has_external_typeparam(tps, tps))
    return false;

  subtype_temp_typeparam_enter();
  guard_conj_t* conj = guard_conj_make(NULL, NULL, NULL, NULL, tps, opt);
  stops_t before = stops_now();
  bool saved_sr = sound_refutation;
  sound_refutation = false;
  bool found = guard_conj_find_typeargs(conj, NULL, 0, tps,
    all_typeargs_closed, NULL, opt);
  sound_refutation = saved_sr;
  stops_restore(before);
  guard_conj_free(conj);
  subtype_temp_typeparam_leave();
  return found;
}

static PONY_NOINLINE void group_fails_if_callable(group_check_t* c,
  pass_opt_t* opt)
{
  bool structural = false;
  bool ignored = false;
  check_method_structural_requirements(c->sub_g->raw_default,
    c->super_g->raw_default, NULL, false, &structural, &ignored, NULL, NULL,
    opt);

  if(structural)
    return;

  stops_t before = stops_now();
  fits_t fits = method_fits(c->super_g->raw_default, opt);
  stops_restore(before);

  if(fits == FITS_NONE)
  {
    memset(&c->fails, 0, sizeof(group_fails_t));
  }
  else if((fits == FITS_UNKNOWN) &&
    (c->fails.definite || c->fails.refutation_undecided))
  {
    c->fails.definite = false;
    c->fails.refutation_undecided = false;
    c->fails.undecided = true;
  }
  else if(sound_refutation && (fits == FITS_SOME_UNCERTAIN) &&
    c->fails.definite && (!is_type_closed(c->super, opt) ||
      !method_has_concrete_typeargs(c->super_g->raw_default, opt)))
  {
    c->fails.definite = false;
    c->fails.refutation_undecided = true;
  }
}

static bool group_check_fails(const group_check_t* c)
{
  return c->fails.definite || c->fails.expansive || c->fails.undecided ||
    c->fails.refutation_undecided;
}

// Whether `guard` holds with `this_cap` for `this`. IFTYPE_UNDECIDED if that
// depends on a type parameter.
static iftype_eval_t eval_guard_with_this(ast_t* guard, ast_t* this_cap,
  pass_opt_t* opt)
{
  ast_t* clause = (ast_id(guard) == TK_IFTYPEGUARD) ? guard : ast_child(guard);

  for(; clause != NULL;
    clause = (clause == guard) ? NULL : ast_sibling(clause))
  {
    if(type_has_typeparamref(ast_child(clause)) ||
      type_has_typeparamref(ast_childidx(clause, 1)))
      return IFTYPE_UNDECIDED;
  }

  ast_t* with_this = viewpoint_replacethis(guard, this_cap, true, opt);
  iftype_eval_t eval = guard_eval(with_this, NULL, opt);
  ast_free_unattached(with_this);
  return eval;
}

// Sets `*index` to the number of the method that a receiver with the capability
// `this_cap` gets from `group`. Returns false if that isn't known.
static bool method_for_receiver(simplified_methodgroup_t* group,
  ast_t* this_cap, size_t* index, pass_opt_t* opt)
{
  if(group->indeterminate)
    return false;

  for(size_t i = 0; i < group->spec_count; i++)
  {
    iftype_eval_t eval = eval_guard_with_this(group_method(group, i).guard,
      this_cap, opt);

    if(eval == IFTYPE_TRUE)
    {
      *index = i;
      return true;
    }

    if(eval != IFTYPE_FALSE)
      return false;
  }

  *index = group->spec_count;
  return true;
}

// Whether a receiver with the capability `this_cap` shows that the subtype's
// methods don't agree with the supertype's: the method that it gets from the
// subtype isn't a subtype of the one that it gets from the supertype.
static bool group_fails_for_receiver(group_check_t* c, ast_t* this_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  size_t j;
  size_t i;

  if(!method_for_receiver(c->super_g, this_cap, &i, opt) ||
    !method_for_receiver(c->sub_g, this_cap, &j, opt))
    return false;

  group_method_t s = group_method(c->sub_g, j);
  group_method_t t = group_method(c->super_g, i);

  // The rest of the supertype's group isn't compared.
  if((c->part != NULL) &&
    ((c->part->method != i) || (guard_alt_count(t.guard) != 1)))
    return false;

  ast_t* n_sub;
  ast_t* n_super;
  signatures_without_guards(&s, &t, &n_sub, &n_super, opt);

  // Only a box method can have a `this->` in it.
  n_sub = viewpoint_replacethis(n_sub, this_cap, false, opt);
  n_super = viewpoint_replacethis(n_super, this_cap, false, opt);

  stops_t before = stops_now();
  bool fails = !is_reified_fun_sub_fun(n_sub, s.method, n_super, true, false,
    NULL, opt) && !stopped_since(before);

  if(fails && (errorf != NULL))
  {
    is_reified_fun_sub_fun(n_sub, s.method, n_super, true, false, errorf, opt);
    ast_error_frame(errorf, s.src,
      "%s is not a subtype of %s: if the receiver is a %s, this method '%s' "
      "is called, and it isn't a subtype of the supertype's method below",
      ast_print_type(c->sub, opt->strtab),
      ast_print_type(c->super, opt->strtab), ast_get_print(this_cap),
      ast_name(c->super_member_id));
    ast_error_frame(errorf, t.src, "the supertype's method");
  }

  ast_free_unattached(n_sub);
  ast_free_unattached(n_super);
  return fails;
}

// Whether a guard in `group` has a `this->` in it.
static bool group_guards_have_this(simplified_methodgroup_t* group)
{
  for(size_t i = 0; i < group->spec_count; i++)
  {
    if(type_contains_thistype(group_method(group, i).guard))
      return true;
  }

  return false;
}

static bool method_sig_has_this(ast_t* method)
{
  return type_contains_thistype(ast_childidx(method, 3)) ||
    type_contains_thistype(ast_childidx(method, 4));
}

// Whether some receiver shows that the subtype's methods don't agree with the
// supertype's. A guard or signature with `this` in it can hold for one receiver
// and not for another, so comparing the groups can leave a pair without an
// answer that a specific receiver has. False if no such receiver was found, and
// always for methods with type parameters. Signature-only `this` checks run
// only at method_comparisons == 1 to prevent exponential nested receiver
// splitting.
static PONY_NOINLINE bool group_fails_for_some_receiver(group_check_t* c,
  errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* sub = c->sub_g->raw_default;
  ast_t* super = c->super_g->raw_default;

  if((ast_id(sub) != TK_FUN) || (ast_id(super) != TK_FUN))
    return false;

  token_id sub_cap = ast_id(ast_child(sub));
  token_id super_cap = ast_id(ast_child(super));

  if((super_cap == TK_AT) || ((sub_cap != TK_BOX) && (super_cap != TK_BOX)) ||
    (ast_id(ast_childidx(sub, 2)) != TK_NONE) ||
    (ast_id(ast_childidx(super, 2)) != TK_NONE))
    return false;

  bool has_this = group_guards_have_this(c->sub_g) ||
    group_guards_have_this(c->super_g) ||
    ((method_comparisons == 1) &&
      (method_sig_has_this(sub) || method_sig_has_this(super)));

  if(!has_this)
    return false;

  static const token_id caps[] = {TK_REF, TK_VAL, TK_BOX};
  bool saved_poisoned = subtype_cache_subtree_poisoned_get();
  stops_t before = stops_now();
  bool fails = false;

  for(size_t i = 0; !fails && (i < 3); i++)
  {
    if(!cap_fits(caps[i], TK_NONE, super_cap, TK_NONE))
      continue;

    ast_t* this_cap = ast_from(super, caps[i]);
    fails = group_fails_for_receiver(c, this_cap, errorf, opt);
    ast_free_unattached(this_cap);
  }

  stops_restore(before);
  subtype_cache_subtree_poisoned_set(saved_poisoned);
  return fails;
}

// Whether the subtype's methods agree with the part of the supertype's group
// that is compared. The result is in `c->fails`.
static void check_simplified_methodgroup_sub(group_check_t* c,
  errorframe_t* errorf, pass_opt_t* opt)
{
  errorframe_t why = NULL;
  check_group_parts(c, (errorf != NULL) ? &why : NULL, opt);

  if((c->fails.undecided || c->fails.refutation_undecided) &&
    !c->fails.definite)
  {
    errorframe_t shown = NULL;

    if(group_fails_for_some_receiver(c, (errorf != NULL) ? &shown : NULL, opt))
    {
      c->fails.definite = true;
      errorframe_discard_if(true, &why);
      why = shown;
    }
  }

  if(group_check_fails(c))
    group_fails_if_callable(c, opt);

  if(!group_check_fails(c))
    errorframe_discard_if(true, &why);
  else if(errorf != NULL)
    errorframe_append(errorf, &why);
}

// Whether the type has several methods of this name, with iftype guards.
static bool has_method_group(ast_t* def, const char* name)
{
  ast_t* member = ast_get(def, name);
  return (member != NULL) && (ast_id(member) == TK_METHODGROUP);
}

// The name of the method to compare in a step, or NULL if the step has none.
// The methods that have an iftype guard come last, in a second round, because
// comparing them can take much longer, and one method that fails decides the
// check. The steps have to go up from 0, because the first round finds out
// which methods those are.
static PONY_NOINLINE const char* member_at(members_check_t* m, ast_t* sub,
  ast_t* super, size_t step)
{
  bool second_round = step >= m->name_count;
  size_t i = step % m->name_count;

  if(step == 0)
    m->guarded = (bool*)ponyint_pool_alloc_size(m->name_count * sizeof(bool));

  if(!second_round)
    m->guarded[i] = has_method_group((ast_t*)ast_data(super), m->names[i]) ||
      has_method_group((ast_t*)ast_data(sub), m->names[i]);

  return (m->guarded[i] == second_round) ? m->names[i] : NULL;
}

// Get the two types' methods `name` for a comparison. If this returns true, the
// caller has to call end_member. It returns false if there is nothing to
// compare. `m->fails` then has a definite failure if only the subtype has no
// such method, and an undecided one if the specializations of either type can't
// be simplified.
static PONY_NOINLINE bool start_member(members_check_t* m, ast_t* sub,
  ast_t* super, const char* name, errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* sub_def = (ast_t*)ast_data(sub);
  ast_t* super_def = (ast_t*)ast_data(super);

  simplify_status_t super_st = traits_simplify_member_if_needed(super_def,
    name, opt);

  if(super_st != SIMPLIFY_OK)
  {
    member_undecided(m, name);
    return false;
  }

  ast_t* super_member = ast_get(super_def, name);

  if(super_member == NULL)
    return false;

  ast_t* super_first = (ast_id(super_member) == TK_METHODGROUP) ?
    ast_child(super_member) : super_member;
  ast_t* super_member_id = ast_childidx(super_first, 1);

  subtype_temp_typeparam_enter();

  // type/overlap.c gives NO when no method of the sub type satisfies any
  // method of an interface member that has a method with no guard (see its
  // compared_member): its run_method after comparing the methods' types,
  // and its all_available, which nominal_sub_no and structural call, when
  // no method of the sub type has a matching shape. defs_rule_out_subtype in
  // this file gives the same answer when no method has the member's name. A
  // change that lets a subtype leave such a member unsatisfied needs the same
  // change in both, or could_overlap can say that two types never overlap
  // when they do, and reach.c can miss a subtype.
  simplify_reified_methodgroup(super_member, ast_childidx(super_def, 1),
    ast_childidx(super, 2), NULL, sub, &m->super_g, opt);

  simplify_status_t sub_st = traits_simplify_member_if_needed(sub_def,
    name, opt);

  if(sub_st != SIMPLIFY_OK)
  {
    simplified_methodgroup_free(&m->super_g);
    subtype_temp_typeparam_leave();
    member_undecided(m, name);
    return false;
  }

  ast_t* sub_raw = ast_get(sub_def, name);
  ast_t* sub_first = (sub_raw != NULL && ast_id(sub_raw) == TK_METHODGROUP) ?
    ast_child(sub_raw) : sub_raw;
  bool sub_has_method = (sub_first != NULL) &&
    ((ast_id(sub_first) == TK_FUN) || (ast_id(sub_first) == TK_BE) ||
      (ast_id(sub_first) == TK_NEW));

  // If we don't provide a method, we aren't a subtype.
  if(!sub_has_method)
  {
    simplified_methodgroup_free(&m->super_g);
    subtype_temp_typeparam_leave();

    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: it has no method '%s'",
        ast_print_type(sub, opt->strtab),
        ast_print_type(super, opt->strtab), name);
    }

    m->fails.definite = true;
    return false;
  }

  simplify_reified_methodgroup(sub_raw, ast_childidx(sub_def, 1),
    ast_childidx(sub, 2), m->super_g.owned_canonical_tps, NULL, &m->sub_g, opt);

  memset(&m->method, 0, sizeof(group_check_t));
  m->method.sub = sub;
  m->method.super = super;
  m->method.super_member_id = super_member_id;
  m->method.sub_g = &m->sub_g;
  m->method.super_g = &m->super_g;
  m->method_err = NULL;
  return true;
}

// Free the two methods, and add the result of their comparison to `m->fails`.
static PONY_NOINLINE void end_member(members_check_t* m, const char* name)
{
  simplified_methodgroup_free(&m->sub_g);
  simplified_methodgroup_free(&m->super_g);
  subtype_temp_typeparam_leave();

  if(m->method.fails.definite)
    m->fails.definite = true;
  else if(m->method.fails.refutation_undecided)
    member_refutation_undecided(m, name);
  else if(m->method.fails.undecided)
    member_undecided(m, name);
  else if(m->method.fails.expansive)
    m->fails.expansive = true;
}

// Whether the methods of `sub` can make it a subtype of the trait or interface
// `super`. They can't if `sub` is marked `nosupertype`, or if only one of the
// two is bare.
static PONY_NOINLINE bool can_provide_methods(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // type/overlap.c's nominal_sub_no gives NO for a nosupertype type under
  // another definition, except a capability set without a type, for a type
  // under an interface of different bareness, and for a type that has no
  // method of a matching shape for a method of the interface (see
  // start_member). Its overlap_step gives NO for two traits or interfaces of
  // different bareness, because no type is a subtype of both. A change to
  // these rules needs the same change there, or could_overlap can say that two
  // types never overlap when they do.
  if(ast_has_annotation((ast_t*)ast_data(sub), "nosupertype", opt->strtab))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: it is marked 'nosupertype'",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  if(is_bare(sub, opt) != is_bare(super, opt))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: their bareness differ",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));

      if(is_pointer(sub))
        ast_error_frame(errorf, sub, POINTER_NOT_BARE_NOTE);
    }

    return false;
  }

  return true;
}

typedef enum
{
  PART_OK,
  PART_FAILS,
  PART_UNKNOWN
} part_answer_t;

static part_answer_t part_without_methods(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool typearg, pass_opt_t* opt);

// Calls part_without_methods for each pair of types in two lists. An error is
// about all the pairs that fail.
static part_answer_t parts_without_methods(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool typearg, pass_opt_t* opt)
{
  part_answer_t answer = PART_OK;

  while((sub != NULL) && (super != NULL))
  {
    part_answer_t part = part_without_methods(sub, super, check_cap, typearg,
      opt);

    if(part == PART_UNKNOWN)
      return PART_UNKNOWN;

    if(part == PART_FAILS)
      answer = PART_FAILS;

    sub = ast_sibling(sub);
    super = ast_sibling(super);
  }

  return answer;
}

// Compares the same part of two signatures without comparing the methods of
// any interface. With `typearg`, they are type arguments, so they have to be
// the same type.
//
// PART_OK means that `sub` is a subtype of `super`. PART_FAILS means that it
// isn't, and that an error can say why. For both, an error doesn't compare the
// methods of an interface or look through the traits that a type provides. That
// can take exponential time, and an error may not find a reason that way,
// because the two types can still be in a comparison. PART_UNKNOWN is for all
// others.
static part_answer_t part_without_methods(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool typearg, pass_opt_t* opt)
{
  token_id sub_id = ast_id(sub);
  token_id super_id = ast_id(super);

  // Even for two equal unions, an error can be about their members.
  if((typearg || (sub_id == TK_NOMINAL) || (sub_id == TK_TYPEPARAMREF)) &&
    type_same_tree(sub, super))
    return PART_OK;

  if((sub_id == TK_TUPLETYPE) && (super_id == TK_TUPLETYPE))
    return (ast_childcount(sub) != ast_childcount(super)) ? PART_FAILS :
      parts_without_methods(ast_child(sub), ast_child(super), check_cap,
        typearg, opt);

  if(!typearg && ((sub_id == TK_UNIONTYPE) || (super_id == TK_ISECTTYPE)))
  {
    // An error is only about the first member that fails.
    bool split_sub = sub_id == TK_UNIONTYPE;
    part_answer_t part = PART_OK;

    for(ast_t* child = ast_child(split_sub ? sub : super);
      (child != NULL) && (part == PART_OK); child = ast_sibling(child))
      part = part_without_methods(split_sub ? child : sub,
        split_sub ? super : child, check_cap, false, opt);

    return part;
  }

  if(!typearg && (super_id == TK_UNIONTYPE) &&
    ((sub_id == TK_NOMINAL) || (sub_id == TK_TUPLETYPE)))
  {
    // An error is about the members up to the first one that matches.
    part_answer_t part = PART_FAILS;

    for(ast_t* child = ast_child(super);
      (child != NULL) && (part == PART_FAILS); child = ast_sibling(child))
      part = part_without_methods(sub, child, check_cap, false, opt);

    return part;
  }

  if((sub_id == TK_NOMINAL) && (super_id == TK_TUPLETYPE))
    return PART_FAILS;

  if((super_id != TK_NOMINAL) || (ast_data(super) == NULL) ||
    is_interface_of_kind(super, INTERFACE_WITH_METHODS, 0))
    return PART_UNKNOWN;

  token_id super_kind = ast_id((ast_t*)ast_data(super));

  if((sub_id == TK_TUPLETYPE) && (super_kind != TK_INTERFACE))
    return PART_FAILS;

  if((sub_id != TK_NOMINAL) || (ast_data(sub) == NULL))
    return PART_UNKNOWN;

  // As in is_part_sub_part and is_nominal_sub_nominal.
  if(is_bare_cap_set(super))
    return is_sub_cap_and_eph(sub, super, check_cap, NULL, opt) ? PART_OK :
      PART_FAILS;

  if(is_bare_cap_set(sub))
    return PART_FAILS;

  if(ast_data(sub) == ast_data(super))
  {
    // An error is about the type arguments and the capability.
    part_answer_t part = parts_without_methods(
      ast_child(ast_childidx(sub, 2)), ast_child(ast_childidx(super, 2)),
      CHECK_CAP_EQ, true, opt);

    // Those of an interface don't have to be the same types.
    if((part == PART_UNKNOWN) ||
      ((part == PART_FAILS) && (super_kind == TK_INTERFACE)))
      return PART_UNKNOWN;

    if(part == PART_FAILS)
      return PART_FAILS;
  } else if(super_kind == TK_TRAIT) {
    return PART_UNKNOWN;
  } else if(super_kind != TK_INTERFACE) {
    return PART_FAILS;
  } else if(typearg) {
    // They also have to match the other way.
    return (ast_id((ast_t*)ast_data(sub)) == TK_INTERFACE) ? PART_UNKNOWN :
      PART_FAILS;
  }

  return pre_boundary_local_refutes(sub, super, check_cap, false, NULL, opt) ?
    PART_FAILS : PART_OK;
}

// As part_without_methods, for a whole part of a signature. An error leaves out
// the ones that are equal.
static part_answer_t signature_part(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  return type_same_tree(sub, super) ? PART_OK :
    part_without_methods(sub, super, check_cap, false, opt);
}

// The part of signature_fails_without_methods for two methods whose types name
// the same type parameters. An error is only about the first part that fails.
// So this takes the parts in the order of is_reified_fun_sub_fun and ends at
// the first one that isn't PART_OK. In another order, an error can end at a
// method and give no reason.
static bool parts_fail_without_methods(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  part_answer_t part = signature_part(ast_childidx(sub, 4),
    ast_childidx(super, 4), CHECK_CAP_SUB, opt);

  ast_t* sub_typeparam = ast_child(ast_childidx(sub, 2));
  ast_t* super_typeparam = ast_child(ast_childidx(super, 2));

  while((part == PART_OK) && (sub_typeparam != NULL) &&
    (super_typeparam != NULL))
  {
    part = signature_part(ast_childidx(super_typeparam, 1),
      ast_childidx(sub_typeparam, 1), CHECK_CAP_EQ, opt);
    sub_typeparam = ast_sibling(sub_typeparam);
    super_typeparam = ast_sibling(super_typeparam);
  }

  ast_t* sub_param = ast_child(ast_childidx(sub, 3));
  ast_t* super_param = ast_child(ast_childidx(super, 3));

  while((part == PART_OK) && (sub_param != NULL) && (super_param != NULL))
  {
    // As in check_fun_params. That gives no reason if a type can't be consumed.
    ast_t* sub_type = consume_type(ast_childidx(sub_param, 1), TK_NONE,
      false, NULL, opt);
    ast_t* super_type = consume_type(ast_childidx(super_param, 1), TK_NONE,
      false, NULL, opt);
    part = ((sub_type == NULL) || (super_type == NULL)) ? PART_UNKNOWN :
      signature_part(super_type, sub_type, CHECK_CAP_SUB, opt);
    ast_free_unattached(sub_type);
    ast_free_unattached(super_type);

    sub_param = ast_sibling(sub_param);
    super_param = ast_sibling(super_param);
  }

  if(part != PART_OK)
    return part == PART_FAILS;

  return (ast_id(ast_childidx(sub, 6)) == TK_QUESTION) &&
    (ast_id(ast_childidx(super, 6)) != TK_QUESTION);
}

// Whether a method's signature isn't a subtype of another's, whatever the
// methods of any interface are, and an error can say why.
static bool signature_fails_without_methods(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  if(!method_shape_compatible(sub, super, true, NULL) ||
    !receiver_fits(sub, super) ||
    !method_defaults_compatible(sub, super, NULL))
    return true;

  // As in is_fun_sub_fun.
  ast_t* r_sub = reify_with_super_typeparams(sub, super, NULL, opt);
  ast_t* r_super = reify_with_super_typeparams(super, super, NULL, opt);
  bool fails = parts_fail_without_methods(r_sub, r_super, opt);

  if(r_sub != sub)
    ast_free_unattached(r_sub);

  if(r_super != super)
    ast_free_unattached(r_super);

  return fails;
}

// A copy of a type's method `name` for the type arguments that `type` has, or
// NULL if the type has no such method or it has specializations.
static ast_t* reified_method(ast_t* type, const char* name, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);
  ast_t* method = ast_get(def, name);

  if((method == NULL) || ((ast_id(method) != TK_FUN) &&
    (ast_id(method) != TK_BE) && (ast_id(method) != TK_NEW)))
    return NULL;

  return counted_reify_method_def(method, ast_childidx(def, 1),
    ast_childidx(type, 2), NULL, opt);
}

// Move the first method that fails without a comparison of the methods of
// other types to the front, if there is one.
//
// This is for a check that reports only the first method that fails. To report
// a method, the check compares its types again, and takes a pair of types that
// is still being compared as a match. So if a method fails only because other
// types don't match, the error can end without a reason. The order of the
// methods doesn't change whether the check fails.
//
// A method with specializations stays in its place, because comparing the
// guards can take exponential time. So does one with a constraint that maybe no
// type argument fits. Such a method can match whatever its signature is.
//
// An error can be about the same types thousands of times, so there is a limit
// on the methods this looks at. After that, the methods stay in their order.
static PONY_NOINLINE void plain_failure_first(members_check_t* m, ast_t* sub,
  ast_t* super, pass_opt_t* opt)
{
  for(size_t i = 0; (i < m->name_count) && (methods_looked_at < MAX_LOOKS); i++)
  {
    const char* name = m->names[i];
    methods_looked_at++;

    ast_t* super_method = has_method_group((ast_t*)ast_data(sub), name) ?
      NULL : reified_method(super, name, opt);

    if(super_method == NULL)
      continue;

    ast_t* sub_method = reified_method(sub, name, opt);
    bool fails = (sub_method == NULL) || (method_always_fits(super_method) &&
      signature_fails_without_methods(sub_method, super_method, opt));
    ast_free_unattached(sub_method);
    ast_free_unattached(super_method);

    if(fails)
    {
      memmove(&m->names[1], &m->names[0], i * sizeof(const char*));
      m->names[0] = name;
      return;
    }
  }
}

static bool is_nominal_sub_structural_members(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // implements(N, I)
  // k <: k'
  // ---
  // N k <: I k
  ast_t* sub_def = (ast_t*)ast_data(sub);
  ast_t* super_def = (ast_t*)ast_data(super);

  // We could be reporting false negatives if the traits pass hasn't processed
  // our defs yet.
  pass_id sub_pass = (pass_id)ast_checkflag(sub_def, AST_FLAG_PASS_MASK);
  pass_id super_pass = (pass_id)ast_checkflag(super_def, AST_FLAG_PASS_MASK);
  pony_assert((sub_pass >= PASS_TRAITS) && (super_pass >= PASS_TRAITS));
  (void)sub_pass; (void)super_pass;

  if(!can_provide_methods(sub, super, errorf, opt))
    return false;

  members_check_t* m = members_check_start(super_def, stops_now());

  // After a method fails, only a check that reports errors and isn't inside
  // another type's comparison of methods goes on to the other methods, to
  // report them all. Going on inside a chain of checks would check every
  // method at every level of the chain.
  bool report_all = (errorf != NULL) && (method_comparisons == 0);
  method_comparisons++;

  bool undecided_reported = false;

  if((errorf != NULL) && !report_all)
    plain_failure_first(m, sub, super, opt);

  // A check that reports errors takes the methods in the order of the
  // declarations, after the one that plain_failure_first moves to the front.
  // Any other goes over them twice (see member_at).
  size_t steps = (errorf == NULL) ? (m->name_count * 2) : m->name_count;

  for(size_t step = 0; (step < steps) && (!m->fails.definite || report_all);
    step++)
  {
    const char* name = (errorf == NULL) ? member_at(m, sub, super, step) :
      m->names[step];

    if(name == NULL)
      continue;

    if(members_out_of_work(m, name))
      break;

    // Each method of the outermost type has its own limit, so that the order of
    // the methods makes no difference.
    if(method_comparisons == 1)
      guard_typeargs_limit_reset();

    if(!start_member(m, sub, super, name, errorf, opt))
      continue;

    check_simplified_methodgroup_sub(&m->method,
      (errorf != NULL) ? &m->method_err : NULL, opt);

    if(m->method_err != NULL)
    {
      if(m->method.fails.undecided || m->method.fails.refutation_undecided)
        undecided_reported = true;

      errorframe_append(errorf, &m->method_err);
    }

    end_member(m, name);
  }

  method_comparisons--;
  return members_check_end(m, sub, super, undecided_reported, errorf, opt);
}

// Whether the type arguments of two uses of the same interface are equal. Like
// is_eq_typeargs, this always compares each ^. `exp_stopped`,
// `search_stopped`, and `ref_stopped` are as in is_x_sub_x_noting_stops.
static PONY_NOINLINE bool interface_typeargs_equal(ast_t* sub, ast_t* super,
  bool* exp_stopped, bool* search_stopped, bool* ref_stopped, pass_opt_t* opt)
{
  ast_t* sub_args = ast_childidx(sub, 2);
  ast_t* super_args = ast_childidx(super, 2);

  if(ast_childcount(sub_args) != ast_childcount(super_args))
    return false;

  bool same = true;
  bool any_ref_only = false;
  bool saved_ignore = set_ignore_eph(false);
  ast_t* a = ast_child(sub_args);
  ast_t* b = ast_child(super_args);

  while((a != NULL) && (b != NULL))
  {
    bool e1 = false;
    bool s1 = false;
    bool r1 = false;
    bool e2 = false;
    bool s2 = false;
    bool r2 = false;
    bool ab = is_x_sub_x_noting_stops(a, b, CHECK_CAP_EQ, &e1, &s1, &r1, opt);
    bool ba = is_x_sub_x_noting_stops(b, a, CHECK_CAP_EQ, &e2, &s2, &r2, opt);

    if((!ab && !e1 && !s1 && !r1) || (!ba && !e2 && !s2 && !r2))
    {
      same = false;
      any_ref_only = false;
      *exp_stopped = false;
      *search_stopped = false;
      *ref_stopped = false;
      break;
    }

    if(!ab || !ba)
    {
      same = false;

      if((!ab && r1) || (!ba && r2))
        any_ref_only = true;

      if(e1 || e2)
        *exp_stopped = true;

      if(s1 || s2)
        *search_stopped = true;

      if(r1 || r2)
        *ref_stopped = true;
    }

    a = ast_sibling(a);
    b = ast_sibling(b);
  }

  if(!same && any_ref_only)
  {
    *exp_stopped = false;
    *search_stopped = false;
    *ref_stopped = true;
  }

  set_ignore_eph(saved_ignore);
  return same;
}

// Interface reflexivity skips method signature checks when type arguments are
// equal. For a lambda type written in a type alias, constructability flags on
// an alias type argument (AST_FLAG_NOT_CONSTRUCTABLE,
// AST_FLAG_WRITTEN_AS_UNION, or AST_FLAG_DEFAULT_TYPEARG) can change whether a
// direct or nested method type parameter is constructable, so fall through to
// structural subtyping when any alias type argument differs.
static bool alias_lambda_constructable_sub(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(sub);

  if((opt == NULL) || !is_alias_lambda_type(def, opt))
    return true;

  ast_t* tp = ast_child(ast_childidx(def, 1));
  ast_t* sub_arg = ast_child(ast_childidx(sub, 2));
  ast_t* super_arg = ast_child(ast_childidx(super, 2));

  while((tp != NULL) && (sub_arg != NULL) && (super_arg != NULL))
  {
    if(ast_checkflag(tp, AST_FLAG_ALIAS_TYPEPARAM) &&
      !type_same_tree(sub_arg, super_arg))
      return false;

    tp = ast_sibling(tp);
    sub_arg = ast_sibling(sub_arg);
    super_arg = ast_sibling(super_arg);
  }

  return true;
}

static bool is_nominal_sub_interface(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  bool ret = true;

  // A struct has no object header, so it can't be a subtype of an interface.
  // type/overlap.c's nominal_sub_no gives NO for a struct under any other
  // definition, except a capability set without a type, so a change to this
  // rule, or to is_struct_sub_trait, needs the same change there, or
  // could_overlap can say that two types never overlap when they do.
  // codegen/gencall.c's look_at_target leaves out structs by this rule too.
  ast_t* sub_def = (ast_t*)ast_data(sub);
  ast_t* super_def = (ast_t*)ast_data(super);

  if(ast_id(sub_def) == TK_STRUCT)
  {
    struct_cant_be_x(sub, super, errorf, "an interface", opt);
    ret = false;
  }

  bool cap_ok = is_sub_cap_and_eph(sub, super, check_cap, errorf, opt);

  if(!cap_ok)
    ret = false;

  // Interface reflexivity (design/PONY_LANGUAGE_DESIGN.md): when both sides
  // name the same interface and capabilities pass, statically equivalent type
  // arguments establish subtyping without checking method signatures.
  bool eq_exp = false;
  bool eq_search = false;
  bool eq_ref = false;

  if(ret && (sub_def == super_def) &&
    interface_typeargs_equal(sub, super, &eq_exp, &eq_search, &eq_ref, opt) &&
    alias_lambda_constructable_sub(sub, super, opt))
    return true;

  if(!ret)
  {
    if(errorf == NULL)
      return false;

    // Collect structural diagnostics without allowing an indeterminate guard
    // inside the structural check to poison this definite local failure.
    size_t saved_exp = expansive_guard_stops;
    size_t saved_nm = non_monotone_guard_stops;
    size_t saved_search = search_guard_stops;
    bool saved_poison = subtype_cache_subtree_poisoned_get();
    is_nominal_sub_structural(sub, super, errorf, opt);
    expansive_guard_stops = saved_exp;
    non_monotone_guard_stops = saved_nm;
    search_guard_stops = saved_search;
    subtype_cache_subtree_poisoned_set(saved_poison);
    return false;
  }

  stops_t before = stops_now();

  if(!is_nominal_sub_structural(sub, super, errorf, opt))
  {
    ret = false;

    if(eq_search)
    {
      if(search_guard_stops == before.search)
      {
        stops_restore(before);
        subtype_record_no_answer(false);
      }
    } else if(eq_exp) {
      if(!search_stopped_since(before))
      {
        stops_restore(before);
        subtype_record_no_answer(true);
      }
    } else if(eq_ref && !stopped_since(before)) {
      subtype_record_refutation_stop();
    }
  }

  return ret;
}

static bool nominal_provides_trait(ast_t* type, ast_t* trait,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  pony_assert(!is_bare(trait, opt));

  // type/overlap.c's overlap_step gives NO for a bare interface and a trait
  // by this rule, so a change to it needs the same change there, or
  // could_overlap can say that two types never overlap when they do.
  if(is_bare(type, opt))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, type,
        "%s is not a subtype of %s: their bareness differ",
        ast_print_type(type, opt->strtab), ast_print_type(trait, opt->strtab));
    }

    return false;
  }

  // Get our typeparams and typeargs.
  ast_t* def = (ast_t*)ast_data(type);
  AST_GET_CHILDREN(def, id, typeparams, defcap, traits);
  ast_t* typeargs = ast_childidx(type, 2);

  // Get cap and eph of the trait.
  token_id tcap = type_cap(trait);
  token_id teph = type_eph(trait);

  // The two types below then have the same capability. A set isn't a subcap of
  // itself, because not every member is one of every other. The caller compares
  // the capability of `type` with the trait's.
  if(is_cap_set(tcap))
    check_cap = CHECK_CAP_IGNORE;

  // Check traits, depth first. type/overlap.c's provided_traits follows the
  // provides lists as this loop does, and its nominal_sub_no gives NO for a
  // type under a trait that the walk doesn't find. codegen/gencall.c's
  // can_have_type and class_provides_trait in this file have the same rule. A
  // change to which entries of a provides list make a type a subtype of a trait
  // needs the same change there.
  ast_t* child = ast_child(traits);

  while(child != NULL)
  {
    // Reify the child with our typeargs.
    ast_t* r_child = counted_reify(child, typeparams, typeargs, opt);
    pony_assert(r_child != NULL);

    // Use the cap and ephemerality of the trait.
    ast_t* rr_child = set_start_cap_and_ephemeral(r_child, tcap, teph);
    bool is_sub = is_x_sub_x(rr_child, trait, check_cap, NULL, opt);
    ast_free_unattached(rr_child);

    if(r_child != child)
      ast_free_unattached(r_child);

    if(is_sub)
      return true;

    child = ast_sibling(child);
  }

  if(errorf != NULL)
  {
    ast_error_frame(errorf, type, "%s does not implement trait %s",
      ast_print_type(type, opt->strtab), ast_print_type(trait, opt->strtab));
  }

  return false;
}

static bool is_entity_sub_trait(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // implements(C, R)
  // k <: k'
  // ---
  // C k <: R k'
  parts_check_t check = parts_check_start();

  if(!parts_check_add(&check, nominal_provides_trait(sub, super, check_cap,
    errorf, opt)))
    return false;

  parts_check_add(&check, is_sub_cap_and_eph(sub, super, check_cap, errorf,
    opt));
  return check.ok;
}

// type/overlap.c's nominal_sub_no gives NO for a struct under a trait by this
// rule, so a change to it needs the same change there, or could_overlap can
// say that two types never overlap when they do.
static bool is_struct_sub_trait(ast_t* sub, ast_t* super, errorframe_t* errorf, pass_opt_t* opt)
{
  struct_cant_be_x(sub, super, errorf, "a trait", opt);
  return false;
}

static bool is_trait_sub_trait(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // R = R' or implements(R, R')
  // k <: k'
  // ---
  // R k <: R' k'
  ast_t* sub_def = (ast_t*)ast_data(sub);
  ast_t* super_def = (ast_t*)ast_data(super);
  parts_check_t check = parts_check_start();

  if(sub_def == super_def)
    parts_check_add(&check, is_eq_typeargs(sub, super, errorf, opt));
  else
    parts_check_add(&check, nominal_provides_trait(sub, super, check_cap,
      errorf, opt));

  parts_check_add(&check, is_sub_cap_and_eph(sub, super, check_cap, errorf,
    opt));
  return check.ok;
}

// type/overlap.c's nominal_sub_no gives NO by this rule, so a change to it
// needs the same change there, or could_overlap can say that two types never
// overlap when they do.
static bool is_interface_sub_trait(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  (void)check_cap;

  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: an interface can't be a subtype of a trait",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return false;
}

static bool is_nominal_sub_trait(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // N k <: I k'
  ast_t* sub_def = (ast_t*)ast_data(sub);

  // A struct has no object header, so it can't be a subtype of a trait.
  switch(ast_id(sub_def))
  {
    case TK_PRIMITIVE:
    case TK_CLASS:
    case TK_ACTOR:
      return is_entity_sub_trait(sub, super, check_cap, errorf, opt);

    case TK_STRUCT:
      return is_struct_sub_trait(sub, super, errorf, opt);

    case TK_TRAIT:
      return is_trait_sub_trait(sub, super, check_cap, errorf, opt);

    case TK_INTERFACE:
      return is_interface_sub_trait(sub, super, check_cap, errorf, opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

// Report that `sub`, a capability set without a type, isn't a subtype of
// `super`.
static void not_bounded_by_cap_set(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  ast_error_frame(errorf, sub,
    "%s is not a subtype of %s: a capability set doesn't limit the type",
    ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
}

static bool is_nominal_sub_nominal(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // N k <: N' k'. Cycle protection lives at is_part_sub_part's entry — the
  // outer wrapper catches every pair, including this one, before the
  // dispatch reaches here.
  ast_t* super_def = (ast_t*)ast_data(super);

  if(is_bare_cap_set(sub))
  {
    not_bounded_by_cap_set(sub, super, errorf, opt);
    return false;
  }

  switch(ast_id(super_def))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return is_nominal_sub_entity(sub, super, check_cap, errorf, opt);

    case TK_INTERFACE:
      return is_nominal_sub_interface(sub, super, check_cap, errorf, opt);

    case TK_TRAIT:
      return is_nominal_sub_trait(sub, super, check_cap, errorf, opt);

    default:
      pony_assert(0);
      return false;
  }
}

typedef enum
{
  INSTANCE_ERROR_BY_CAP,
  INSTANCE_ERROR_VIEWPOINT,
  INSTANCE_ERROR_PAIR
} instance_error_t;

// Returns whether sub fits super for each instance in r_super, a tuple of
// super's instances, one for each capability a type parameter or `this` can
// have. Comparing sub with a single bound that holds a capability set would
// count the set as met by any one of its members. r_sub holds sub's instances,
// split the same way, or is NULL to compare sub itself with each instance.
// `check_cap` selects how capabilities are compared. `error_kind` chooses how
// a failing instance is reported: BY_CAP names the failing capability,
// VIEWPOINT names the failing viewpoint instance, and PAIR names both the
// failing subtype and supertype instances. The caller frees r_super and r_sub.
static bool is_x_sub_each_instance(ast_t* sub, ast_t* super, ast_t* r_sub,
  ast_t* r_super, check_cap_t check_cap, instance_error_t error_kind,
  errorframe_t* errorf, pass_opt_t* opt)
{
  pony_assert(ast_id(r_super) == TK_TUPLETYPE);
  pony_assert((r_sub == NULL) || ((ast_id(r_sub) == TK_TUPLETYPE) &&
    (ast_childcount(r_sub) == ast_childcount(r_super))));
  pony_assert((error_kind == INSTANCE_ERROR_PAIR) ||
    (check_cap == CHECK_CAP_EQ) || (errorf == NULL));

  parts_check_t check = parts_check_start();
  ast_t* one_sub = (r_sub != NULL) ? ast_child(r_sub) : sub;

  for(ast_t* one = ast_child(r_super); one != NULL; one = ast_sibling(one))
  {
    bool ok = is_x_sub_x(one_sub, one, check_cap, NULL, opt);

    if(!ok && (errorf != NULL))
    {
      stops_t saved = stops_now();
      is_x_sub_x(one_sub, one, check_cap, errorf, opt);
      stops_restore(saved);

      switch(error_kind)
      {
        case INSTANCE_ERROR_BY_CAP:
          ast_error_frame(errorf, sub,
            "%s is not in constraint %s: when the type argument is %s",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab),
            cap_print(type_start_cap(one)));
          break;

        case INSTANCE_ERROR_VIEWPOINT:
          ast_error_frame(errorf, sub,
            "%s is not in constraint %s: the viewpoint can be %s",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab),
            ast_print_type(one, opt->strtab));
          break;

        case INSTANCE_ERROR_PAIR:
          if(check_cap == CHECK_CAP_EQ)
          {
            ast_error_frame(errorf, sub,
              "%s is not in constraint %s: %s is not in constraint %s",
              ast_print_type(sub, opt->strtab),
              ast_print_type(super, opt->strtab),
              ast_print_type(one_sub, opt->strtab),
              ast_print_type(one, opt->strtab));
          } else {
            ast_error_frame(errorf, sub,
              "%s is not a subtype of %s: %s is not a subtype of %s",
              ast_print_type(sub, opt->strtab),
              ast_print_type(super, opt->strtab),
              ast_print_type(one_sub, opt->strtab),
              ast_print_type(one, opt->strtab));
          }
          break;
      }
    }

    if(!parts_check_add(&check, ok))
      return false;

    if(r_sub != NULL)
      one_sub = ast_sibling(one_sub);
  }

  return check.ok;
}

// A type in a type parameter's lower bounds that a subtype doesn't fit.
// `element` is the union element it comes from, or NULL if it isn't in a
// union.
typedef struct lower_misfit_t
{
  const char* type;
  const char* element;
  const char* union_type;
} lower_misfit_t;

// The first type that a subtype doesn't fit, and the first one that is in a
// union. Without one, its `type` is NULL.
typedef struct lower_failure_t
{
  lower_misfit_t first;
  lower_misfit_t in_union;
} lower_failure_t;

// Whether a lower bound is a union or an intersection, also through aliases.
static bool lower_has_members(ast_t* lower)
{
  if(ast_id(lower) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = counted_unfold(lower);
    bool found = (unfolded != NULL) && lower_has_members(unfolded);
    ast_free_unattached(unfolded);
    return found;
  }

  return (ast_id(lower) == TK_UNIONTYPE) || (ast_id(lower) == TK_ISECTTYPE);
}

// The answer of is_x_sub_lower for an alias. `failure` doesn't have the element
// that the alias itself is in. `one_type` is false for an alias to a union or
// an intersection.
typedef struct lower_answer_t
{
  bool fits;
  bool one_type;
  lower_failure_t failure;
  struct lower_answer_t* next;
} lower_answer_t;

typedef struct lower_answers_t
{
  alias_memo_t* known;
  alias_memo_t* has_lower; // for typeparam_lower_inside
  lower_answer_t* first;
} lower_answers_t;

static void lower_answers_free(lower_answers_t* answers)
{
  alias_memo_free(answers->known);
  alias_memo_free(answers->has_lower);

  while(answers->first != NULL)
  {
    lower_answer_t* a = answers->first;
    answers->first = a->next;
    POOL_FREE(lower_answer_t, a);
  }
}

// A union that a check has filtered down to one element isn't shown.
static bool shows_element(ast_t* element, ast_t* union_type)
{
  return (element != NULL) && (ast_childcount(union_type) > 1);
}

static void add_misfit(lower_failure_t* failure, const lower_misfit_t* misfit)
{
  if(failure->first.type == NULL)
    failure->first = *misfit;

  if((failure->in_union.type == NULL) && (misfit->element != NULL))
    failure->in_union = *misfit;
}

// Adds the failure in `answer`, for the alias `lower`, to `failure`.
static void add_alias_failure(lower_failure_t* failure,
  const lower_answer_t* answer, ast_t* lower, ast_t* element,
  ast_t* union_type, pass_opt_t* opt)
{
  if(answer->fits || (answer->failure.first.type == NULL) ||
    (failure->in_union.type != NULL))
    return;

  lower_misfit_t first = answer->failure.first;

  if((first.element == NULL) && shows_element(element, union_type))
  {
    // An alias to one type is shown as that type.
    first.element = ((element == lower) && answer->one_type) ? first.type :
      ast_print_type(element, opt->strtab);
    first.union_type = ast_print_type(union_type, opt->strtab);
  }

  add_misfit(failure, &first);
  add_misfit(failure, &answer->failure.in_union);
}

// Whether `member`, a member of an intersection in a type parameter's lower
// bounds, rules `sub` out. Only a member that is one named type does, also
// through an alias. Nested `iftype`s that no type argument fits together give
// an intersection inside another. A value that fits one of their conditions is
// still valid there.
static bool lower_member_rules_out(ast_t* sub, ast_t* member, pass_opt_t* opt)
{
  if(ast_id(member) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = counted_unfold(member);
    bool out = (unfolded != NULL) && lower_member_rules_out(sub, unfolded, opt);
    ast_free_unattached(unfolded);
    return out;
  }

  return (ast_id(member) == TK_NOMINAL) &&
    concrete_rules_out(sub, member, NULL, NULL, NULL, opt);
}

// Whether a check of kind `check_cap` compares a type with the type parameter
// `super` for each capability in its set. Z's one type argument can have any
// capability in the set, so in a constraint check, a type must be in constraint
// Z for each: an A ref isn't in constraint Z with Z: A #any, because Z's type
// argument can be A iso. A conversion in Z's recorded changes gives every
// instance the same capability, so the lower bound as a whole is enough.
static bool check_each_cap(ast_t* super, check_cap_t check_cap)
{
  return (check_cap == CHECK_CAP_EQ) && is_cap_set(type_start_cap(super)) &&
    !cap_series_has_conversion(super);
}

static bool is_x_sub_lower(ast_t* sub, ast_t* lower, check_cap_t check_cap,
  ast_t* element, ast_t* union_type, lower_failure_t* failure,
  lower_answers_t* answers, pass_opt_t* opt);

// is_x_sub_lower for each capability of the type parameter `lower`.
static bool is_x_sub_lower_each_cap(ast_t* sub, ast_t* lower,
  check_cap_t check_cap, lower_answers_t* answers, pass_opt_t* opt)
{
  ast_t* instances = viewpoint_reifytypeparam(lower, lower, opt);
  pony_assert(ast_id(instances) == TK_TUPLETYPE);
  parts_check_t check = parts_check_start();
  bool failed = false;

  for(ast_t* one = ast_child(instances); (one != NULL) && !failed;
    one = ast_sibling(one))
  {
    failed = !parts_check_add(&check, is_x_sub_lower(sub, one, check_cap, NULL,
      NULL, NULL, answers, opt));
  }

  viewpoint_reify_free(instances, NULL);
  return !failed && check.ok;
}

// Check `sub` against a type parameter's lower bounds. The type argument can be
// any element of a union, so `sub` has to be a subtype of each one. The type
// argument is in every member of an intersection. So `sub` fits the
// intersection if it fits one member that is a class, primitive, struct or
// actor, or a union of those, unless another member rules `sub` out (see
// lower_member_rules_out).
// Sets nothing in `failure` when no bound is one of those. `failure` can be
// NULL. `element` is the element of `union_type` that `lower` comes from.
// `answers` has the answer for each alias and type parameter that was checked
// without a guard stop.
static bool is_x_sub_lower(ast_t* sub, ast_t* lower, check_cap_t check_cap,
  ast_t* element, ast_t* union_type, lower_failure_t* failure,
  lower_answers_t* answers, pass_opt_t* opt)
{
  if(counting_work)
    work_count++;

  switch(ast_id(lower))
  {
    case TK_UNIONTYPE:
    {
      parts_check_t check = parts_check_start();

      for(ast_t* child = ast_child(lower); child != NULL;
        child = ast_sibling(child))
      {
        if(!parts_check_add(&check, is_x_sub_lower(sub, child, check_cap,
          child, lower, failure, answers, opt)))
          return false;
      }

      return check.ok;
    }

    case TK_ISECTTYPE:
    {
      stops_t stops_before = stops_now();
      lower_failure_t before;
      memset(&before, 0, sizeof(lower_failure_t));

      if(failure != NULL)
        before = *failure;

      bool fits = false;
      bool ruled_out = false;

      // Check every member. A later one can rule `sub` out, and `failure` can
      // name an element of a union.
      for(ast_t* child = ast_child(lower); child != NULL;
        child = ast_sibling(child))
      {
        if(is_x_sub_lower(sub, child, check_cap, element, union_type, failure,
          answers, opt))
          fits = true;
        else if(!ruled_out)
          ruled_out = lower_member_rules_out(sub, child, opt);
      }

      fits = fits && !ruled_out;

      if(fits || ruled_out)
        stops_restore(stops_before);

      if(fits && (failure != NULL))
        *failure = before;

      return fits;
    }

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      const void* found;

      if(alias_memo_get(answers->known, lower, &found))
      {
        lower_answer_t* known = (lower_answer_t*)found;

        if(failure != NULL)
          add_alias_failure(failure, known, lower, element, union_type, opt);

        return known->fits;
      }

      // Type parameters can share their constraints, and there can be
      // exponentially many paths through those. `answers` has each only once.
      bool inner_imprecise = false;
      ast_t* unfolded = NULL;

      if(ast_id(lower) == TK_TYPEALIASREF)
      {
        unfolded = counted_unfold(lower);

        if((unfolded == NULL) && sound_refutation)
          subtype_record_refutation_stop();
      } else {
        ast_t* built = typeparam_lower_inside(lower, &answers->has_lower,
          sound_refutation ? &inner_imprecise : NULL, opt);
        bool had_built = (built != NULL);
        unfolded = count_built(built);

        if((unfolded == NULL) && sound_refutation &&
          (had_built || inner_imprecise))
          subtype_record_refutation_stop();
      }

      if(unfolded == NULL)
        return false;

      lower_answer_t answer;
      memset(&answer, 0, sizeof(lower_answer_t));
      answer.one_type = (ast_id(unfolded) != TK_UNIONTYPE) &&
        (ast_id(unfolded) != TK_ISECTTYPE);

      stops_t before = stops_now();

      answer.fits = is_x_sub_lower(sub, unfolded, check_cap, NULL, NULL,
        (failure != NULL) ? &answer.failure : NULL, answers, opt);
      ast_free_unattached(unfolded);

      if(answer.fits && (ast_id(lower) == TK_TYPEPARAMREF) &&
        check_each_cap(lower, check_cap))
      {
        // With W: C #send, a C val fits the lower bound of W!, but W! can be a
        // C tag.
        answer.fits = is_x_sub_lower_each_cap(sub, lower, check_cap, answers,
          opt);

        if(!answer.fits && (failure != NULL))
        {
          answer.one_type = false;
          answer.failure.first.type = ast_print_type(lower, opt->strtab);
        }
      }

      if(!answer.fits && inner_imprecise && sound_refutation &&
        !stopped_since(before))
        subtype_record_refutation_stop();

      if(failure != NULL)
        add_alias_failure(failure, &answer, lower, element, union_type, opt);

      if(!stopped_since(before))
      {
        lower_answer_t* a = POOL_ALLOC(lower_answer_t);
        *a = answer;
        a->next = answers->first;
        answers->first = a;
        alias_memo_add(&answers->known, lower, a);
      }

      return answer.fits;
    }

    default: {}
  }

  // A trait or interface has subtypes that aren't named here, and the type
  // argument can be one that `sub` doesn't fit.
  if(!is_known(lower))
    return false;

  bool ok = is_x_sub_x(sub, lower, check_cap, NULL, opt);

  if(!ok && (failure != NULL) && ((failure->first.type == NULL) ||
    ((failure->in_union.type == NULL) && shows_element(element, union_type))))
  {
    lower_misfit_t misfit = {ast_print_type(lower, opt->strtab), NULL, NULL};

    if(shows_element(element, union_type))
    {
      misfit.element = ast_print_type(element, opt->strtab);
      misfit.union_type = ast_print_type(union_type, opt->strtab);
    }

    add_misfit(failure, &misfit);
  }

  return ok;
}

static void lower_failure_error(ast_t* sub, ast_t* super,
  const lower_failure_t* failure, check_cap_t check_cap, errorframe_t* errorf,
  pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  const lower_misfit_t* misfit = (failure->in_union.type != NULL) ?
    &failure->in_union : &failure->first;

  const char* sub_name = ast_print_type(sub, opt->strtab);
  const char* super_name = ast_print_type(super, opt->strtab);

  // A C ref is a subtype of C box, but it isn't in constraint C box.
  const char* fits = (check_cap == CHECK_CAP_EQ) ? "in constraint" :
    "a subtype of";

  if(misfit->element == NULL)
  {
    ast_error_frame(errorf, sub, "%s is not %s %s: it isn't %s %s",
      sub_name, fits, super_name, fits, misfit->type);
  } else if(!strcmp(misfit->type, misfit->element)) {
    ast_error_frame(errorf, sub,
      "%s is not %s %s: it isn't %s %s, an element of %s",
      sub_name, fits, super_name, fits, misfit->type, misfit->union_type);
  } else {
    ast_error_frame(errorf, sub,
      "%s is not %s %s: it isn't %s %s, a member of %s, an element of %s",
      sub_name, fits, super_name, fits, misfit->type, misfit->element,
      misfit->union_type);
  }
}

// A type parameter's `&` or `|` constraint uses TK_ISECTTYPE/TK_UNIONTYPE
// rather than a value-type compound; check it memberwise so TK_STRUCT subtypes
// such as Pointer[None] are not rejected as value-type intersections or unions.
static const int constraint_ignore_cap_true = 1;
static const int constraint_ignore_cap_false = 2;

static bool is_struct_nominal(ast_t* type)
{
  if((type == NULL) || (ast_id(type) != TK_NOMINAL))
    return false;

  ast_t* def = (ast_t*)ast_data(type);
  return (def != NULL) && (ast_id(def) == TK_STRUCT);
}

static bool constraint_visiting_contains(astlist_t* visiting, ast_t* alias)
{
  for(astlist_t* p = visiting; p != NULL; p = astlist_next(p))
  {
    if(type_same_tree((ast_t*)astlist_data(p), alias))
      return true;
  }

  return false;
}

static bool is_x_sub_constraint_ignore_cap_rec(ast_t* sub, ast_t* constraint,
  astlist_t* visiting, alias_memo_t** seen, errorframe_t* errorf,
  pass_opt_t* opt)
{
  if(ast_id(constraint) == TK_ARROW)
    return is_x_sub_constraint_ignore_cap_rec(sub, ast_childidx(constraint, 1),
      visiting, seen, errorf, opt);

  if(ast_id(constraint) == TK_TYPEALIASREF)
  {
    const void* cached = NULL;

    if((seen != NULL) && alias_memo_get(*seen, constraint, &cached))
    {
      if(cached == &constraint_ignore_cap_true)
        return true;

      if((cached == &constraint_ignore_cap_false) && (errorf == NULL))
        return false;
    }

    if(constraint_visiting_contains(visiting, constraint))
      return false;

    if(subtype_work_spent())
      return false;

    ast_t* unfolded = counted_unfold(constraint);

    if(unfolded == NULL)
    {
      if(sound_refutation)
        subtype_record_refutation_stop();

      return false;
    }

    size_t saved_exp = expansive_guard_stops;
    size_t saved_nm = non_monotone_guard_stops;
    visiting = astlist_push(visiting, constraint);
    bool ok = is_x_sub_constraint_ignore_cap_rec(sub, unfolded, visiting, seen,
      errorf, opt);
    ast_t* popped;
    visiting = astlist_pop(visiting, &popped);
    (void)popped;
    ast_free_unattached(unfolded);

    if((seen != NULL) && (errorf == NULL) &&
      (expansive_guard_stops == saved_exp) &&
      (non_monotone_guard_stops == saved_nm))
    {
      alias_memo_add(seen, constraint,
        ok ? &constraint_ignore_cap_true : &constraint_ignore_cap_false);
    }

    return ok;
  }

  if(ast_id(constraint) == TK_ISECTTYPE)
    return is_x_sub_isect_members(sub, constraint, CHECK_CAP_IGNORE, true,
      visiting, seen, errorf, opt);

  if(ast_id(constraint) == TK_UNIONTYPE)
  {
    size_t saved_exp = expansive_guard_stops;
    size_t saved_nm = non_monotone_guard_stops;
    size_t saved_search = search_guard_stops;
    bool saved_poisoned = subtype_cache_subtree_poisoned_get();

    for(ast_t* child = ast_child(constraint); child != NULL;
      child = ast_sibling(child))
    {
      if(is_x_sub_constraint_ignore_cap_rec(sub, child, visiting, seen, NULL,
        opt))
      {
        expansive_guard_stops = saved_exp;
        non_monotone_guard_stops = saved_nm;
        search_guard_stops = saved_search;
        subtype_cache_subtree_poisoned_set(saved_poisoned);
        return true;
      }
    }

    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of any element of %s",
        ast_print_type(sub, opt->strtab),
        ast_print_type(constraint, opt->strtab));
    }

    return false;
  }

  return is_x_sub_x(sub, constraint, CHECK_CAP_IGNORE, errorf, opt);
}

static bool is_x_sub_constraint_ignore_cap(ast_t* sub, ast_t* constraint,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(!is_struct_nominal(sub))
    return is_x_sub_x(sub, constraint, CHECK_CAP_IGNORE, errorf, opt);

  alias_memo_t* seen = NULL;
  bool ok = is_x_sub_constraint_ignore_cap_rec(sub, constraint, NULL, &seen,
    errorf, opt);
  alias_memo_free(seen);
  return ok;
}

// Whether `sub` is a subtype of `lower`, the lower bound of the type parameter
// `super`.
static bool is_x_sub_lower_bound(ast_t* sub, ast_t* super, ast_t* lower,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if(!lower_has_members(lower))
    return is_x_sub_x(sub, lower, check_cap, errorf, opt);

  lower_failure_t failure;
  memset(&failure, 0, sizeof(lower_failure_t));
  lower_answers_t answers = {NULL, NULL, NULL};
  bool ok = is_x_sub_lower(sub, lower, check_cap, NULL, NULL,
    (errorf != NULL) ? &failure : NULL, &answers, opt);
  lower_answers_free(&answers);

  // Another member can rule `sub` out, and `failure` doesn't have that one.
  // This reports it.
  if(!ok && is_known(lower))
    ok = is_x_sub_x(sub, lower, check_cap,
      (failure.first.type == NULL) ? errorf : NULL, opt);

  if(!ok && (failure.first.type != NULL))
    lower_failure_error(sub, super, &failure, check_cap, errorf, opt);

  return ok;
}

// Whether the tuple `sub` is a subtype of the type parameter `super`, if a
// condition or a type argument makes `super` a tuple. Otherwise, sets
// `*is_elements` to false. Each element of a type argument has its own type and
// its own capability. So each element of `sub` is compared with a type
// parameter for that element.
static bool is_tuple_sub_elements(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* is_elements, errorframe_t* errorf,
  pass_opt_t* opt)
{
  // T1 <: A1
  // T2 <: A2
  // ---
  // (T1, T2) <: A      (each type argument for A is an (A1, A2))
  subtype_temp_typeparam_enter();
  bool imprecise;
  ast_t* elements = typeparam_elements(super, ast_childcount(sub), &imprecise,
    opt);
  *is_elements = elements != NULL;
  bool ok = elements != NULL;

  for(ast_t* tuple = ok ? ast_child(elements) : NULL; ok && (tuple != NULL);
    tuple = ast_sibling(tuple))
    ok = is_tuple_sub_tuple(sub, tuple, check_cap, errorf, opt);

  if(!ok && (elements != NULL) && (errorf != NULL))
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: each element has to fit that element of "
      "every type argument. %s._1 is the first element",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
      ast_name(ast_child(super)));

  if(!ok && imprecise && sound_refutation)
    subtype_record_refutation_stop();

  subtype_temp_typeparam_leave();
  typeparam_elements_free(elements);
  return ok;
}

static bool is_x_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can use the constraint of the type param.
  if(check_cap == CHECK_CAP_IGNORE)
  {
    ast_t* constraint = typeparam_constraint(super);

    if(constraint == NULL)
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: the type parameter has no constraint",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
      }

      return false;
    }

    return is_x_sub_constraint_ignore_cap(sub, constraint, errorf, opt);
  }

  stops_t before = stops_now();

  if(ast_id(sub) == TK_TUPLETYPE)
  {
    bool is_elements;
    bool fits = is_tuple_sub_elements(sub, super, check_cap, &is_elements,
      errorf, opt);

    if(is_elements)
      return fits;
  }

  // N k <: lowerbound(A k')
  // ---
  // N k <: A k'
  //
  // If the lower bound is a union, N k has to be a subtype of each of its
  // elements. If it's an intersection, one class in it is enough, unless
  // another member rules N k out (see is_x_sub_lower).
  //
  // Under a constraint check, when k' is a set:
  // forall k'' in k' . N k <: lowerbound(A k'')
  // ---
  // N k <: A k'
  bool lower_imprecise = false;
  ast_t* super_lower = count_built(typeparam_lower_nested_ex(super,
    sound_refutation ? &lower_imprecise : NULL, opt));
  bool ok = false;

  if(super_lower == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the type parameter has no lower bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }
  } else if(check_each_cap(super, check_cap) &&
    is_x_sub_lower_bound(sub, super, super_lower, check_cap, NULL, opt)) {
    // A sub that fails the lower bound as a whole is rejected with that
    // failure, without naming a capability.
    //
    // This rejects some valid programs: Z in constraint Y with Y: Z, where Y's
    // type argument can only be Z's (see is_typeparam_sub_typeparam).
    ast_t* r_super = viewpoint_reifytypeparam(super, super, opt);
    ok = is_x_sub_each_instance(sub, super, NULL, r_super, check_cap,
      INSTANCE_ERROR_BY_CAP, errorf, opt);
    viewpoint_reify_free(r_super, NULL);
  } else {
    ok = is_x_sub_lower_bound(sub, super, super_lower, check_cap, errorf, opt);
  }

  ast_free_unattached(super_lower);

  if(!ok && sound_refutation && !stopped_since(before) && lower_imprecise)
    subtype_record_refutation_stop();

  return ok;
}

// An arrow is one type for each capability its type parameters or `this` can
// have: with L #read, L->String ref is String ref, String val or String box.
// Under a constraint check, the subtype must be in the constraint for each of
// those. The split replaces the same type parameter in the subtype too, so a
// subtype that mentions it keeps its relation to the arrow. Sets `split` to
// false, and checks nothing, when the arrow has nothing to split.
static bool is_x_sub_each_arrow_instance(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt, bool* split)
{
  ast_t* r_super = NULL;
  ast_t* r_sub = NULL;
  *split = viewpoint_reifyarrow_with(super, sub, sub, &r_super, &r_sub,
    opt);

  if(!*split)
    return false;

  bool ok = is_x_sub_each_instance(sub, super, r_sub, r_super, check_cap,
    INSTANCE_ERROR_VIEWPOINT, errorf, opt);
  viewpoint_reify_free(r_super, r_sub);
  return ok;
}

// Whether `sub` is a subtype of the arrow `super` for each capability that a
// type parameter or `this` in `super` can have. A lower bound of `super` for
// all of them can be missing or too low: this->A trn is a trn, a val or a box,
// and an A iso^ is a subtype of each. False if there is nothing to split, and
// in a constraint check, which makes the same split itself to report its
// errors.
static bool fits_each_arrow_instance(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  if(check_cap == CHECK_CAP_EQ)
    return false;

  bool split;
  return is_x_sub_each_arrow_instance(sub, super, check_cap, NULL, opt,
    &split);
}

typedef bool (*arrow_bounds_fn)(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt);

// Whether `by_bounds` or fits_each_arrow_instance holds for `sub` and `super`.
// The bounds come first, because they take fewer checks. The other way takes
// one for each capability. That is exponential in the number of type parameters if
// the compared types have methods with viewpoints of the same kind.
static bool bounds_or_instances_fit(ast_t* sub, ast_t* super,
  check_cap_t check_cap, arrow_bounds_fn by_bounds, errorframe_t* errorf,
  pass_opt_t* opt)
{
  stops_t before = stops_now();

  if(by_bounds(sub, super, check_cap, NULL, opt))
    return true;

  stops_t after = stops_now();
  stops_restore(before);

  if(fits_each_arrow_instance(sub, super, check_cap, opt))
    return true;

  stops_merge_disjunction(before, after);

  if(errorf != NULL)
    by_bounds(sub, super, check_cap, errorf, opt);

  return false;
}

static void arrow_eph_val_error_note(errorframe_t* errorf, ast_t* pos,
  const char* label, viewpoint_downgrade_t downgrade)
{
  if(errorf != NULL)
  {
    ast_error_frame(errorf, pos,
      "%s %s ephemeral iso^/trn^ viewpoints as val-> because the type "
      "came from a tuple, intersection, or type parameter that can hold "
      "multiple potentially non-sendable elements", label,
      (downgrade == VIEWPOINT_DOWNGRADE_ALWAYS) ? "adapts" : "can adapt");
  }
}

// Add arrow_eph_val_error_note at `pos` when `arrow` adapts an `iso^` or
// `trn^` left side as `val` at some instantiation.
static void arrow_downgrade_note(errorframe_t* errorf, ast_t* pos,
  ast_t* arrow, const char* label, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  viewpoint_downgrade_t downgrade = viewpoint_arrow_downgrade(arrow, opt);

  if(downgrade != VIEWPOINT_DOWNGRADE_NEVER)
    arrow_eph_val_error_note(errorf, pos, label, downgrade);

  viewpoint_siblings_note(errorf, pos, arrow, opt);
}

// Heuristic ordering for diagnostic notes: EXCEPT_ISO downgrades every
// non-`iso` capability unconditionally, while VARIES downgrades only at some
// instantiations.
static int downgrade_rank(viewpoint_downgrade_t downgrade)
{
  switch(downgrade)
  {
    case VIEWPOINT_DOWNGRADE_NEVER: return 0;
    case VIEWPOINT_DOWNGRADE_VARIES: return 1;
    case VIEWPOINT_DOWNGRADE_EXCEPT_ISO: return 2;
    case VIEWPOINT_DOWNGRADE_ALWAYS: return 3;
  }

  pony_assert(0);
  return 0;
}

static void arrow_pair_eph_val_error_note(errorframe_t* errorf, ast_t* sub,
  ast_t* super, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  viewpoint_downgrade_t sub_d = viewpoint_arrow_downgrade(sub, opt);
  viewpoint_downgrade_t super_d = viewpoint_arrow_downgrade(super, opt);

  // Name the side that adapts as val, or that does so for more type arguments.
  if(sub_d != super_d)
  {
    bool name_sub = downgrade_rank(sub_d) > downgrade_rank(super_d);
    arrow_eph_val_error_note(errorf, sub,
      name_sub ? "the subtype" : "the supertype", name_sub ? sub_d : super_d);
  }

  viewpoint_siblings_note(errorf, sub, sub, opt);
  viewpoint_siblings_note(errorf, sub, super, opt);
}

// Whether `type` is a type parameter whose bound can depend on capabilities,
// apart from its own. A value can't have a member of the constraint that is an
// intersection without a common capability, or a tuple with such an element.
static bool caps_decide_bound(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  if(ast_id(type) != TK_TYPEPARAMREF)
    return false;

  ast_t* constraint = typeparam_constraint(type);
  return (constraint != NULL) && (ast_id(constraint) != TK_NOMINAL);
}

// Whether `sub` definitely isn't a subtype of `super`, whatever their
// capabilities are. Checking that first can avoid expensive ast_dup operations
// in the viewpoint functions. If this check has no answer, the capabilities can
// still make the full check fail, so the caller goes on with that. In the
// short run, no answer counts as a failure.
static bool fails_without_caps(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  if(caps_decide_bound(sub) || caps_decide_bound(super))
    return false;

  stops_t before = stops_now();

  if(is_x_sub_x(sub, super, CHECK_CAP_IGNORE, errorf, opt))
    return false;

  if((current_run == CHECK_RUN_SHORT) || !search_stopped_since(before))
    return true;

  stops_restore(before);
  return false;
}

// Whether `arrow` is in the body of a type alias and reads through a tag. The
// flatten pass rejects a use of the alias that gives this viewpoint, so what
// the viewpoint is doesn't matter.
static bool alias_never_gives(ast_t* arrow, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  return typealias_param_in(arrow) &&
    viewpoint_readable_caps(arrow, caps, ephs, &count, opt) && (count == 0);
}

// Adds the error for a constraint check that passes only by the bound of an
// arrow that varies. That arrow is `super` if `super_varies`, and otherwise
// `sub`. A constraint is about the exact capability, and the bound is only one
// of those the arrow can have. T^->A can be an iso^, which a type parameter
// with the constraint val->A can't be. With the constraint T^->A, no one
// capability is right for each T and A.
static void varying_constraint_error(errorframe_t* errorf, ast_t* sub,
  ast_t* super, bool super_varies, pass_opt_t* opt)
{
  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: for some type arguments %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
      super_varies ? "the constraint has another capability" :
      "the viewpoint gives a capability the constraint doesn't allow");
  }
}

// Whether `sub` is a subtype of `super`, when at least one of them is a bound
// of a viewpoint. The check of two type parameters takes the capability on each
// one as what the type argument has. That isn't so for a bound: T^->D!! has the
// upper bound D tag for D an iso^. So when `super` bounds `sub`, this compares
// the capabilities on their own.
static bool is_x_sub_bound(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if((check_cap != CHECK_CAP_SUB) || (ast_id(sub) != TK_TYPEPARAMREF) ||
    (ast_id(super) != TK_TYPEPARAMREF) ||
    !viewpoint_typeparam_bounds(super, sub))
    return is_x_sub_x(sub, super, check_cap, errorf, opt);

  if(cap_fits(type_cap(sub), type_eph(sub), type_cap(super),
    type_eph(super)))
    return true;

  // The other check can name the type argument that makes this fail.
  if((errorf != NULL) && is_x_sub_x(sub, super, check_cap, errorf, opt))
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: %s%s is not a subcap of %s%s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
      cap_print(type_cap(sub)), cap_print(type_eph(sub)),
      cap_print(type_cap(super)), cap_print(type_eph(super)));
  }

  return false;
}

// Whether `sub`, which isn't an arrow, is a subtype of the lower bound of the
// arrow `super`. In a constraint check, an arrow that varies has no such `sub`:
// the arrow is a val for some type arguments and not for others.
static bool is_x_sub_arrow_lower(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* super_lower = viewpoint_lower(super, opt);

  if(super_lower == NULL)
  {
    if(alias_never_gives(super, opt))
      return true;

    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the supertype has no lower bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  bool ok = is_x_sub_bound(sub, super_lower, check_cap, errorf, opt);
  ast_free_unattached(super_lower);

  if(ok && (check_cap == CHECK_CAP_EQ) && viewpoint_varies(super, opt))
  {
    varying_constraint_error(errorf, sub, super, true, opt);
    ok = false;
  }

  if(!ok)
    arrow_downgrade_note(errorf, sub, super, "the supertype", opt);

  return ok;
}

static bool is_x_sub_arrow(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can ignore the left side of the arrow.
  if(check_cap == CHECK_CAP_IGNORE)
    return is_x_sub_x(sub, ast_childidx(super, 1), CHECK_CAP_IGNORE,
      errorf, opt);

  if(fails_without_caps(sub, ast_childidx(super, 1), errorf, opt))
    return false;

  if(check_cap == CHECK_CAP_EQ)
  {
    bool split;
    bool ok = is_x_sub_each_arrow_instance(sub, super, check_cap, errorf, opt,
      &split);

    if(split)
    {
      if(!ok)
        arrow_downgrade_note(errorf, sub, super, "the supertype", opt);

      return ok;
    }
  }

  // N k <: lowerbound(T1->T2)
  // ---
  // N k <: T1->T2
  //
  // forall k' in A . N k <: (T1->T2){A |-> A k'}   (A or `this` in T1->T2)
  // ---
  // N k <: T1->T2
  return bounds_or_instances_fit(sub, super, check_cap, is_x_sub_arrow_lower,
    errorf, opt);
}

static bool isect_has_bare_cap_set(ast_t* isect)
{
  for(ast_t* child = ast_child(isect); child != NULL;
    child = ast_sibling(child))
  {
    if((ast_id(child) == TK_NOMINAL) && is_bare_cap_set(child))
      return true;
  }

  return false;
}

static bool is_nominal_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // N k <: T
  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
    {
      ast_t* def = (ast_t*)ast_data(sub);

      if(ast_id(def) == TK_STRUCT)
      {
        struct_cant_be_x(sub, super, errorf, "a union type", opt);
        return false;
      }

      if(is_bare(sub, opt))
      {
        if(errorf != NULL)
          ast_error_frame(errorf, sub, "a bare type cannot be in a union type");

        return false;
      }

      return is_x_sub_union(sub, super, check_cap, errorf, opt);
    }

    case TK_ISECTTYPE:
    {
      ast_t* def = (ast_t*)ast_data(sub);

      // A capability set without a type doesn't limit the type, so the other
      // members decide.
      if(isect_has_bare_cap_set(super))
        return is_x_sub_isect(sub, super, check_cap, errorf, opt);

      if(ast_id(def) == TK_STRUCT)
      {
        struct_cant_be_x(sub, super, errorf, "an intersection type", opt);
        return false;
      }

      if(is_bare(sub, opt))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub, "a bare type cannot be in an "
            "intersection type");
        }

        return false;
      }

      return is_x_sub_isect(sub, super, check_cap, errorf, opt);
    }

    case TK_TUPLETYPE:
      return is_single_sub_tuple(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
      return is_nominal_sub_nominal(sub, super, check_cap, errorf, opt);

    case TK_TYPEPARAMREF:
      return is_x_sub_typeparam(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_x_sub_arrow(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(super);
      if(unfolded == NULL)
      {
        if(sound_refutation)
          subtype_record_refutation_stop();

        return false;
      }
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

// Sub and super have the same capability before each side's `!` or `^`: they
// refer to one type parameter, or each constraint from sub's to super's is the
// next one as written. An iftype narrows a type parameter's capability set,
// and a case split gives one capability of it. When every
// capability the sub can have is one the super can have, and `cmp` holds
// between the two with each side's ephemerality, the sub fits the super. An
// ephemeral member of #send* or #any* is a capability of its own, which only
// those two have.
// Otherwise sets *fail_k, if it isn't NULL, to the first capability that
// doesn't fit, or to TK_NONE when the sub has no capability to compare, and
// sets *fail_missing, if it isn't NULL, to whether that capability is missing
// from the super's capabilities.
static bool same_typeparam_caps_fit(ast_t* sub, ast_t* super,
  cap_compare_t* cmp, token_id* fail_k, bool* fail_missing)
{
  cap_member_t sub_caps[CAP_MEMBERS_MAX];
  cap_member_t super_caps[CAP_MEMBERS_MAX];
  int sub_count = cap_members(type_cap(sub), TK_NONE, sub_caps);
  int super_count = cap_members(type_cap(super), TK_NONE, super_caps);

  if(fail_k != NULL)
    *fail_k = TK_NONE;

  if(fail_missing != NULL)
    *fail_missing = false;

  if(sub_count == 0)
    return false;

  for(int i = 0; i < sub_count; i++)
  {
    token_id cap = sub_caps[i].cap;
    bool found = false;

    for(int j = 0; !found && (j < super_count); j++)
    {
      found = (cap == super_caps[j].cap) &&
        (sub_caps[i].eph == super_caps[j].eph);
    }

    if(!found || !cmp(cap, type_eph(sub), cap, type_eph(super)))
    {
      if(fail_k != NULL)
        *fail_k = cap;

      if(fail_missing != NULL)
        *fail_missing = !found;

      return false;
    }
  }

  return true;
}

// Sub and super are as for same_typeparam_caps_fit. When either side starts
// with a pending alias capability set, their capabilities are independent, so
// expand each side's possible capabilities and compare them directly.
// Otherwise, with recorded changes on either side, for each capability the
// type argument can have, replay both sides' changes from it and compare the
// results.
static bool is_same_typeparam_sub_cap(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if(type_starts_with_pending_capset(sub) ||
    type_starts_with_pending_capset(super))
  {
    if(check_cap == CHECK_CAP_IGNORE)
      return true;

    cap_member_t sub_caps[CAP_MEMBERS_MAX];
    cap_member_t super_caps[CAP_MEMBERS_MAX];
    int sub_count = 0;
    int super_count = 0;

    if(!cap_typeparam_possible_caps(sub, sub_caps, &sub_count) ||
      !cap_typeparam_possible_caps(super, super_caps, &super_count))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          (check_cap == CHECK_CAP_EQ) ?
            "%s is not in constraint %s: capabilities cannot be compared" :
            "%s is not a subtype of %s: capabilities cannot be compared",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
      }

      return false;
    }

    if(check_cap == CHECK_CAP_EQ)
    {
      if(cap_typeparam_is_capset_constraint(super))
      {
        for(int i = 0; i < sub_count; i++)
        {
          bool matched = false;

          for(int j = 0; !matched && (j < super_count); j++)
          {
            matched = is_cap_sub_cap_constraint(sub_caps[i].cap,
              sub_caps[i].eph, super_caps[j].cap, super_caps[j].eph);
          }

          if(!matched)
          {
            if(errorf != NULL)
            {
              if(type_cap(super) != TK_NONE)
              {
                ast_error_frame(errorf, sub,
                  "%s is not in constraint %s: %s%s is not in constraint %s%s",
                  ast_print_type(sub, opt->strtab),
                  ast_print_type(super, opt->strtab),
                  cap_print(sub_caps[i].cap), cap_print(sub_caps[i].eph),
                  cap_print(type_cap(super)), cap_print(type_eph(super)));
              } else {
                ast_error_frame(errorf, sub,
                  "%s is not in constraint %s: %s%s is not in constraint %s",
                  ast_print_type(sub, opt->strtab),
                  ast_print_type(super, opt->strtab),
                  cap_print(sub_caps[i].cap), cap_print(sub_caps[i].eph),
                  ast_print_type(super, opt->strtab));
              }
            }

            return false;
          }
        }

        return true;
      }

      for(int i = 0; i < sub_count; i++)
      {
        for(int j = 0; j < super_count; j++)
        {
          if(!is_cap_sub_cap_constraint(sub_caps[i].cap, sub_caps[i].eph,
            super_caps[j].cap, super_caps[j].eph))
          {
            if(errorf != NULL)
            {
              ast_error_frame(errorf, sub,
                "%s is not in constraint %s: %s%s is not in constraint %s%s",
                ast_print_type(sub, opt->strtab),
                ast_print_type(super, opt->strtab),
                cap_print(sub_caps[i].cap), cap_print(sub_caps[i].eph),
                cap_print(super_caps[j].cap), cap_print(super_caps[j].eph));
            }

            return false;
          }
        }
      }

      return true;
    }

    for(int i = 0; i < sub_count; i++)
    {
      for(int j = 0; j < super_count; j++)
      {
        if(!cap_fits(sub_caps[i].cap, sub_caps[i].eph,
          super_caps[j].cap, super_caps[j].eph))
        {
          if(errorf != NULL)
          {
            ast_error_frame(errorf, sub,
              "%s is not a subtype of %s: %s%s is not a subcap of %s%s",
              ast_print_type(sub, opt->strtab),
              ast_print_type(super, opt->strtab),
              cap_print(sub_caps[i].cap), cap_print(sub_caps[i].eph),
              cap_print(super_caps[j].cap), cap_print(super_caps[j].eph));
          }

          return false;
        }
      }
    }

    return true;
  }

  bool star = is_cap_star(type_start_cap(sub)) ||
    is_cap_star(type_start_cap(super));

  // Both have the same type argument, so an iso^ in #send* never has to be a
  // subtype of the iso in it. is_sub_cap_and_eph compares each with each.
  if(cap_series_empty(sub) && cap_series_empty(super) &&
    (!star || (check_cap == CHECK_CAP_EQ)))
  {
    if((check_cap == CHECK_CAP_BOUND) &&
      same_typeparam_caps_fit(sub, super, cap_fits_bound, NULL, NULL))
      return true;

    token_id k;
    bool missing;

    // Comparing the two capability sets on their own would put X! in
    // constraint X, as #alias is in #any, but iso! isn't in constraint iso.
    if(check_cap == CHECK_CAP_EQ)
    {
      if(same_typeparam_caps_fit(sub, super, is_cap_sub_cap_constraint,
        &k, &missing))
        return true;

      if(k != TK_NONE)
      {
        if(errorf == NULL)
          return false;

        if(missing)
          cap_not_in_constraint_frame(sub, super, errorf, opt);
        else
          ast_error_frame(errorf, sub,
            "%s is not in constraint %s: when the type argument is %s, %s%s "
            "is not in constraint %s%s",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab), cap_print(k), cap_print(k),
            cap_print(type_eph(sub)), cap_print(k),
            cap_print(type_eph(super)));

        return false;
      }
    }

    return is_sub_cap_and_eph(sub, super, check_cap, errorf, opt);
  }

  if(check_cap == CHECK_CAP_IGNORE)
    return true;

  cap_compare_t* cmp;

  switch(check_cap)
  {
    case CHECK_CAP_EQ:
      cmp = is_cap_sub_cap_constraint;
      break;
    case CHECK_CAP_BOUND: cmp = cap_fits_bound; break;
    default: cmp = cap_fits; break;
  }

  cap_series_failure_t fail;

  if(cap_series_compare(sub, super, cmp, &fail) ||
    cap_series_compare_permitted(sub, super, cmp, &fail))
    return true;

  if(errorf != NULL)
  {
    // With no capability in both starts, no type argument reaches here.
    if(fail.k.cap == TK_NONE)
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: no type argument has both capabilities",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    else
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: when the type argument is %s%s, %s%s is "
        "not a subcap of %s%s",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
        cap_print(fail.k.cap), cap_print(fail.k.eph), cap_print(fail.sub_cap),
        cap_print(fail.sub_eph),
        cap_print(fail.super_cap), cap_print(fail.super_eph));
  }

  return false;
}

// Whether sub's type parameter is super's, or is bounded by it through a chain
// of constraints. A constraint in the chain can change the capability: with
// Y: X!, Y's type argument has X's capability aliased, which differs when X can
// be iso or trn. When the result is true and `first_step` isn't NULL, sets
// *first_step to NULL if no constraint in the chain has a `!`, a `^`, a
// recorded change, or a pending alias capability set. sub's type argument then
// has super's capability. Otherwise sets it to the definition whose constraint
// is the first step of the chain: the definition that sub names, or an earlier
// one that it narrows.
static bool typeparam_bounded_by(ast_t* sub, ast_t* super, ast_t** first_step)
{
  // Dig through defs if there are multiple layers of directly-bound
  // type params (created through the collect_type_params function).
  ast_t* sub_def = typeparam_root((ast_t*)ast_data(sub));
  ast_t* super_def = typeparam_root((ast_t*)ast_data(super));

  if(first_step != NULL)
    *first_step = NULL;

  if(sub_def == super_def)
    return true;

  // Walk sub's constraint chain starting from sub's own TK_TYPEPARAM (not its
  // unreified root) so reified method type-parameter copies read their reified
  // constraints rather than the original unreified definition.
  ast_t* walk = (ast_t*)ast_data(sub);
  astlist_t* visited = astlist_push(NULL, walk);
  ast_t* first = NULL;
  bool found = false;

  while(true)
  {
    ast_t* constraint = ast_childidx(walk, 1);

    if(ast_id(constraint) != TK_TYPEPARAMREF)
    {
      if(typeparam_origin(walk) != NULL)
      {
        ast_t* parent = typeparam_parent(walk);

        if((parent != NULL) && !astlist_find(visited, parent))
        {
          visited = astlist_push(visited, parent);
          walk = parent;
          continue;
        }
      }

      break;
    }

    if(first == NULL)
      first = walk;

    if((first_step != NULL) && ((type_eph(constraint) != TK_NONE) ||
      !cap_series_empty(constraint) ||
      type_starts_with_pending_capset(constraint)))
      *first_step = first;

    ast_t* next_def = (ast_t*)ast_data(constraint);

    if(typeparam_root(next_def) == super_def)
    {
      found = true;
      break;
    }

    if(astlist_find(visited, next_def))
      break;

    visited = astlist_push(visited, next_def);
    walk = next_def;
  }

  astlist_free(visited);
  return found;
}

// Returns def's constraint, a reference to the next type parameter in sub's
// chain, with sub's recorded changes and `!` or `^` applied. The result is an
// upper bound of sub that still names that type parameter. The caller frees
// the result.
static ast_t* typeparam_ref_as_constraint(ast_t* sub, ast_t* def,
  pass_opt_t* opt)
{
  ast_t* constraint = ast_childidx(def, 1);
  pony_assert(ast_id(constraint) == TK_TYPEPARAMREF);

  ast_t* r_type = reify_typeparamref_typearg(sub, constraint, opt);
  return (r_type == constraint) ? ast_dup(constraint) : r_type;
}

static bool is_typeparam_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* first_step;

  if(typeparam_bounded_by(sub, super, &first_step))
  {
    if((first_step != NULL) && (check_cap != CHECK_CAP_IGNORE))
    {
      // A constraint in the chain changes the capability, such as the ! in
      // Y: X!, so compare one step along the chain. sub's chain to super is
      // then one constraint shorter, so the recursion ends.
      ast_t* r_sub = typeparam_ref_as_constraint(sub, first_step, opt);
      bool ok = is_x_sub_x(r_sub, super, check_cap, errorf, opt);

      if(!ok && (errorf != NULL))
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: %s's constraint is %s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          ast_name(ast_child(first_step)),
          ast_print_type(ast_childidx(first_step, 1), opt->strtab));
      }

      ast_free_unattached(r_sub);
      return ok;
    }

    // k <: k'
    // ---
    // A k <: A k'

    // When neither side starts with a pending alias capability set, both have
    // the same capability before their `!` or `^`, so the bound check replaces
    // the subcap check.
    if((check_cap == CHECK_CAP_SUB) &&
      !type_starts_with_pending_capset(sub) &&
      !type_starts_with_pending_capset(super))
      check_cap = CHECK_CAP_BOUND;

    return is_same_typeparam_sub_cap(sub, super, check_cap, errorf, opt);
  }

  // When Z's capability is a set, this says no for Y: Z, even if Y's type
  // argument can only be Z's. fits_by_constraints and
  // typearg_fits_by_constraints in alias.h find out that a value or a type
  // argument still fits. Saying yes for every Z isn't safe: if Z's type
  // argument can be a union, such as (C ref | C val), Y's can be a part of it.
  // A comparison of iftype guards can treat the two as one
  // (guard_set_shadows_3val in guard.h).
  //
  // Under sound_refutation, stop when `super` has a lower bound (for example
  // `Z: C #read, Y: Z`), since a concrete lower bound can force `Y == Z`.
  if(sound_refutation && typeparam_bounded_by(super, sub, NULL) &&
    is_cap_set(type_start_cap(super)))
  {
    bool lower_imp = false;
    ast_t* super_lower = typeparam_lower_nested_ex(super, &lower_imp, opt);

    if((super_lower != NULL) || lower_imp)
      subtype_record_refutation_stop();

    ast_free_unattached(super_lower);
  }

  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: they are different type parameters",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return false;
}

static bool is_typeparam_sub_arrow(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can ignore the left side of the arrow.
  if(check_cap == CHECK_CAP_IGNORE)
    return is_typeparam_sub_x(sub, ast_childidx(super, 1), CHECK_CAP_IGNORE,
      errorf, opt);

  if(fails_without_caps(sub, ast_childidx(super, 1), errorf, opt))
    return false;

  // forall k' in k . A k' <: lowerbound(T1->T2 {A k |-> A k'})
  // ---
  // A k <: T1->T2
  ast_t* r_sub;
  ast_t* r_super;

  if(viewpoint_reifytypeparam_pair(sub, super, sub, sub, &r_sub, &r_super,
    opt))
  {
    bool ok = is_x_sub_each_instance(sub, super, r_sub, r_super, check_cap,
      INSTANCE_ERROR_PAIR, errorf, opt);
    viewpoint_reify_free(r_sub, r_super);

    if(!ok)
      arrow_downgrade_note(errorf, sub, super, "the supertype", opt);

    return ok;
  }

  if(check_cap == CHECK_CAP_EQ)
  {
    bool split;
    bool ok = is_x_sub_each_arrow_instance(sub, super, check_cap, errorf, opt,
      &split);

    if(split)
    {
      if(!ok)
        arrow_downgrade_note(errorf, sub, super, "the supertype", opt);

      return ok;
    }
  }

  // If there is only a single instantiation, calculate the lower bounds.
  //
  // A k <: lowerbound(T1->T2)
  // ---
  // A k <: T1->T2
  return bounds_or_instances_fit(sub, super, check_cap, is_x_sub_arrow_lower,
    errorf, opt);
}

#define DIRECT_ALIAS_OK ((uintptr_t)1u)
#define DIRECT_ALIAS_NO ((uintptr_t)2u)
#define DIRECT_ALIAS_STOPPED ((uintptr_t)3u)
#define DIRECT_ALIAS_EXPANSIVE ((uintptr_t)4u)
#define DIRECT_ALIAS_REFUTATION_STOPPED ((uintptr_t)5u)

// Direct check of a type parameter `sub` against `super` without first
// replacing `sub` with its upper bound. Unions stay on `sub` so a union
// constraint (e.g. `A: (C | D) <: (I1 | I2)`) falls through to the upper bound
// instead of failing arm-by-arm, while intersections decompose memberwise via
// is_x_sub_isect so `X <: (X & I1)` (and `X <: ((X & I1) | T2)`) can satisfy
// `X <: X` directly and `X <: I1` via `X`'s upper bound.
static bool is_typeparam_direct_sub_x_rec(ast_t* sub, ast_t* super,
  check_cap_t check_cap, alias_memo_t** seen_plain, alias_memo_t** seen_ignore,
  pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
    {
      stops_t before = stops_now();

      for(ast_t* child = ast_child(super); child != NULL;
        child = ast_sibling(child))
      {
        if(is_typeparam_direct_sub_x_rec(sub, child, check_cap, seen_plain,
          seen_ignore, opt))
        {
          stops_restore(before);
          return true;
        }
      }

      return false;
    }

    case TK_ISECTTYPE:
      return is_x_sub_isect(sub, super, check_cap, NULL, opt);

    case TK_TUPLETYPE:
      return false;

    case TK_NOMINAL:
      return is_bare_cap_set(super) &&
        is_sub_cap_and_eph(sub, super, check_cap, NULL, opt);

    case TK_TYPEPARAMREF:
      return is_typeparam_sub_typeparam(sub, super, check_cap, NULL, opt);

    case TK_ARROW:
    {
      if(is_view_without_cap(super))
        return is_typeparam_direct_sub_x_rec(sub, viewed_type(super),
          CHECK_CAP_IGNORE, seen_plain, seen_ignore, opt);

      ast_t* opened = count_built(viewpoint_open(super, opt));

      if(opened != NULL)
      {
        bool ok = is_typeparam_direct_sub_x_rec(sub, opened, check_cap,
          seen_plain, seen_ignore, opt);
        ast_free_unattached(opened);
        return ok;
      }

      return is_typeparam_sub_arrow(sub, super, check_cap, NULL, opt);
    }

    case TK_TYPEALIASREF:
    {
      alias_memo_t** seen_aliases = (check_cap == CHECK_CAP_IGNORE) ?
        seen_ignore : seen_plain;
      const void* known;

      if(alias_memo_get(*seen_aliases, super, &known))
      {
        uintptr_t v = (uintptr_t)known;

        if(v == DIRECT_ALIAS_STOPPED)
          subtype_record_no_answer(false);
        else if(v == DIRECT_ALIAS_EXPANSIVE)
          subtype_record_no_answer(true);
        else if(v == DIRECT_ALIAS_REFUTATION_STOPPED)
          subtype_record_refutation_stop();

        return v == DIRECT_ALIAS_OK;
      }

      alias_memo_add(seen_aliases, super, (const void*)DIRECT_ALIAS_NO);
      ast_t* unfolded = counted_unfold(super);

      if(unfolded == NULL)
      {
        if(sound_refutation)
        {
          subtype_record_refutation_stop();
          alias_memo_put(*seen_aliases, super,
            (const void*)DIRECT_ALIAS_REFUTATION_STOPPED);
        }

        return false;
      }

      stops_t before = stops_now();
      bool ok = is_typeparam_direct_sub_x_rec(sub, unfolded, check_cap,
        seen_plain, seen_ignore, opt);
      bool search_stopped = !ok && (search_guard_stops != before.search);
      bool exp_stopped = !ok && !search_stopped &&
        (expansive_guard_stops != before.expansive);
      bool refutation_stopped = !ok && !search_stopped && !exp_stopped &&
        stopped_since(before);
      ast_free_unattached(unfolded);
      uintptr_t tag = ok ? DIRECT_ALIAS_OK :
        (search_stopped ? DIRECT_ALIAS_STOPPED :
          (exp_stopped ? DIRECT_ALIAS_EXPANSIVE :
            (refutation_stopped ? DIRECT_ALIAS_REFUTATION_STOPPED :
              DIRECT_ALIAS_NO)));
      alias_memo_put(*seen_aliases, super, (const void*)tag);
      return ok;
    }

    case TK_DONTCARETYPE:
      return !dontcare_exact;

    case TK_BOOL_TRUE:
    case TK_BOOL_FALSE:
    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_typeparam_direct_sub_x(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  alias_memo_t* seen_plain = NULL;
  alias_memo_t* seen_ignore = NULL;
  bool ok = is_typeparam_direct_sub_x_rec(sub, super, check_cap, &seen_plain,
    &seen_ignore, opt);
  alias_memo_free(seen_plain);
  alias_memo_free(seen_ignore);
  return ok;
}

static bool is_typeparam_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  stops_t before = stops_now();

  if(is_typeparam_direct_sub_x(sub, super, check_cap, opt))
  {
    stops_restore(before);
    return true;
  }

  // When super is sub's type parameter or bounds it, report the error from
  // comparing the two type parameters. The upper bound's error names the
  // constraint, not the type parameter the code uses, and a chain that ends in
  // an unconstrained type parameter has no upper bound.
  bool direct = (check_cap != CHECK_CAP_IGNORE) &&
    (ast_id(super) == TK_TYPEPARAMREF) &&
    typeparam_bounded_by(sub, super, NULL);

  // upperbound(A k) <: T
  // ---
  // A k <: T
  bool owned;
  bool imprecise = false;
  ast_t* sub_upper = upper_bound_for_check(sub, check_cap, &owned, &imprecise,
    opt);
  bool ok = false;

  if(sub_upper != NULL)
  {
    ok = is_x_sub_x(sub_upper, super, check_cap, direct ? NULL : errorf, opt);

    if(owned)
      ast_free_unattached(sub_upper);

    if(ok)
      stops_restore(before);
    else
      bare_cap_set_frames(sub, super, check_cap, errorf, opt);
  } else if((errorf != NULL) && is_bare_cap_set(super)) {
    // Emit the capability mismatch error (is_typeparam_direct_sub_x already
    // proved it does not hold).
    is_sub_cap_and_eph(sub, super, check_cap, errorf, opt);
  } else if(!direct && (errorf != NULL) &&
    !bare_cap_set_frames(sub, super, check_cap, errorf, opt)) {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: the subtype has no constraint",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  if(!ok && imprecise && sound_refutation && !stopped_since(before))
    subtype_record_refutation_stop();

  if(!ok && direct && (errorf != NULL))
    is_typeparam_sub_typeparam(sub, super, check_cap, errorf, opt);

  return ok;
}

// Whether every capability an arrow can have is in a constraint's
// capability. The arrow's upper bound can pass when one of those doesn't,
// and the left side varies even when the right side's capability is
// concrete: K->String trn with K #read is String trn, String val or
// String box.
static bool arrow_caps_meet_constraint(ast_t* arrow, token_id super_cap,
  token_id super_eph, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  bool ok = typealias_param_in(arrow) ?
    viewpoint_readable_caps(arrow, caps, ephs, &count, opt) :
    viewpoint_possible_caps(arrow, caps, ephs, &count, opt);

  if(!ok)
    return false;

  for(int i = 0; i < count; i++)
  {
    if(!is_cap_sub_cap_constraint(caps[i], ephs[i], super_cap, super_eph))
      return false;
  }

  return true;
}

typedef struct bounds_env_t
{
  check_cap_t check_cap;
  pass_opt_t* opt;

  // What a single arrow is checked against. NULL for a pair of arrows.
  ast_t* super;
} bounds_env_t;

static bool upper_holds(ast_t* sub, ast_t* none,
  const viewpoint_case_t* vcase, void* env)
{
  (void)none;
  bounds_env_t* e = (bounds_env_t*)env;
  ast_t* upper = viewpoint_upper_in(sub, vcase, e->opt);
  bool ok = (upper != NULL) &&
    is_x_sub_bound(upper, e->super, e->check_cap, NULL, e->opt);
  ast_free_unattached(upper);
  return ok;
}

// Whether the arrow `sub` is a subtype of `super` for each capability that a
// type parameter or `this` in `sub` can have. False if there is nothing to
// split.
static bool each_arrow_instance_fits(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  ast_t* r_sub = viewpoint_reifyarrow(sub, opt);

  if(r_sub == NULL)
    return false;

  parts_check_t check = parts_check_start();

  for(ast_t* one = ast_child(r_sub); one != NULL; one = ast_sibling(one))
  {
    if(!parts_check_add(&check, is_x_sub_x(one, super, check_cap, NULL, opt)))
      break;
  }

  viewpoint_reify_free(r_sub, NULL);
  return check.ok;
}

static bool is_arrow_sub_nominal(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if((check_cap != CHECK_CAP_IGNORE) &&
    fails_without_caps(ast_childidx(sub, 1), super, errorf, opt))
    return false;

  // forall cases of T1->T2 . upperbound(T1->T2) <: N k
  // ---
  // T1->T2 <: N k
  //
  // One bound for all the cases loses the constraint of a type parameter in
  // T2, such as (String iso | String ref).
  if((check_cap != CHECK_CAP_IGNORE) && (check_cap != CHECK_CAP_EQ))
  {
    bounds_env_t env = {check_cap, opt, super};

    if(viewpoint_split_cases_hold(sub, NULL, upper_holds, &env, opt))
      return true;
  }

  // upperbound(T1->T2) <: N k
  // ---
  // T1->T2 <: N k
  bool owned;
  ast_t* sub_upper = upper_bound_for_check(sub, check_cap, &owned, NULL, opt);

  if(sub_upper == NULL)
  {
    // The check without capabilities passed. In the body of an alias, the left
    // side can be a tag. The flatten pass rejects each use of the alias that
    // makes it one, so only the other capabilities have to fit.
    if((check_cap == CHECK_CAP_EQ) && typealias_param_in(sub) &&
      arrow_caps_meet_constraint(sub, type_cap(super), type_eph(super), opt))
      return true;

    if(each_arrow_instance_fits(sub, super, check_cap, opt))
      return true;

    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the subtype has no upper bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  parts_check_t check = parts_check_start();
  bool go_on = parts_check_add(&check, is_x_sub_bound(sub_upper, super,
    check_cap, errorf, opt));

  if(owned)
    ast_free_unattached(sub_upper);

  if(go_on && (check_cap == CHECK_CAP_EQ) &&
    !arrow_caps_meet_constraint(sub, type_cap(super), type_eph(super),
      opt))
  {
    parts_check_add(&check, false);

    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: for some type arguments the viewpoint "
        "gives a capability the constraint doesn't allow",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }
  }

  if(!check.ok)
    arrow_downgrade_note(errorf, sub, sub, "the subtype", opt);

  return check.ok;
}

static bool is_arrow_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can ignore the left side of the arrow.
  if(check_cap == CHECK_CAP_IGNORE)
    return is_x_sub_x(ast_childidx(sub, 1), super, CHECK_CAP_IGNORE, errorf,
      opt);

  if(fails_without_caps(ast_childidx(sub, 1), super, errorf, opt))
    return false;

  // forall k' in k . T1->T2 {A k |-> A k'} <: A k'
  // ---
  // T1->T2 <: A k
  ast_t* r_sub;
  ast_t* r_super;

  if(viewpoint_reifytypeparam_pair(sub, super, super, sub, &r_sub, &r_super,
    opt))
  {
    bool ok = is_x_sub_each_instance(sub, super, r_sub, r_super, check_cap,
      INSTANCE_ERROR_PAIR, errorf, opt);
    viewpoint_reify_free(r_sub, r_super);

    if(!ok)
      arrow_downgrade_note(errorf, sub, sub, "the subtype", opt);

    return ok;
  }

  // If there is only a single instantiation, treat as a nominal type.
  return is_arrow_sub_nominal(sub, super, check_cap, errorf, opt);
}

static bool bounds_hold(ast_t* sub, ast_t* super,
  const viewpoint_case_t* vcase, void* env)
{
  bounds_env_t* e = (bounds_env_t*)env;

  // A bound proves an exact capability only if the arrow has one capability in
  // this case.
  if(e->check_cap == CHECK_CAP_EQ)
  {
    token_id cap;
    token_id eph;

    if(!viewpoint_one_cap_in(sub, vcase, &cap, &eph, e->opt) ||
      !viewpoint_one_cap_in(super, vcase, &cap, &eph, e->opt))
      return false;
  }

  ast_t* upper = viewpoint_upper_in(sub, vcase, e->opt);
  ast_t* lower = viewpoint_lower_in(super, vcase, e->opt);
  bool ok = (upper != NULL) && (lower != NULL) &&
    is_x_sub_bound(upper, lower, e->check_cap, NULL, e->opt);
  ast_free_unattached(upper);
  ast_free_unattached(lower);
  return ok;
}

// Whether `sub` and `super` are the same arrow, apart from whole-type `!` and
// `^` steps, and `sub` is a subtype of `super` for each capability that a value
// of it can have. An arrow that can't be read, such as `tag->A`, isn't a
// subtype of itself.
static bool is_same_arrow_sub_arrow(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  bool same_steps = arrow_mods_equal(sub, super);

  if(!same_steps && (check_cap != CHECK_CAP_SUB))
    return false;

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_caps_without_steps(sub, super, caps, ephs, &count, opt))
    return false;

  if(same_steps)
    return true;

  for(int i = 0; i < count; i++)
  {
    token_id sub_cap = caps[i];
    token_id sub_eph = ephs[i];
    token_id super_cap = caps[i];
    token_id super_eph = ephs[i];
    arrow_mods_apply_pair(sub, &sub_cap, &sub_eph);
    arrow_mods_apply_pair(super, &super_cap, &super_eph);

    if(!cap_fits(sub_cap, sub_eph, super_cap, super_eph))
      return false;
  }

  return true;
}

// Whether the upper bound of the arrow `sub` is a subtype of the lower bound of
// the arrow `super`, in each case or for all cases together.
static bool arrow_bounds_fit(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // Compare the bounds in each case: Cell[A] iso^->A is a T^->A for
  // T: String iso, because both are val at the same instantiations and iso^ at
  // the others. The bounds over all cases, below, are val for the first and
  // iso^ for the second.
  bounds_env_t env = {check_cap, opt, NULL};

  if(viewpoint_split_cases_hold(sub, super, bounds_hold, &env, opt))
    return true;

  // No elements need reification.
  //
  // upperbound(T1->T2) <: lowerbound(T3->T4)
  // ---
  // T1->T2 <: T3->T4
  ast_t* sub_upper = viewpoint_upper(sub, opt);
  ast_t* super_lower = viewpoint_lower(super, opt);
  bool ok = true;

  if(((sub_upper == NULL) && alias_never_gives(sub, opt)) ||
    ((super_lower == NULL) && alias_never_gives(super, opt)))
  {
    ast_free_unattached(sub_upper);
    ast_free_unattached(super_lower);
    return true;
  }

  if(sub_upper == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the subtype has no upper bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    ok = false;
  }

  if(super_lower == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the supertype has no lower bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    ok = false;
  }

  if(ok)
    ok = is_x_sub_bound(sub_upper, super_lower, check_cap, errorf, opt);

  if(ok && (check_cap == CHECK_CAP_EQ))
  {
    bool sub_varies = viewpoint_varies(sub, opt);

    if(sub_varies || viewpoint_varies(super, opt))
    {
      varying_constraint_error(errorf, sub, super, !sub_varies, opt);
      ok = false;
    }
  }

  if(!ok)
    arrow_pair_eph_val_error_note(errorf, sub, super, opt);

  ast_free_unattached(sub_upper);
  ast_free_unattached(super_lower);
  return ok;
}

static bool is_arrow_sub_arrow(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can ignore the left side of both arrows.
  if(check_cap == CHECK_CAP_IGNORE)
    return is_x_sub_x(ast_childidx(sub, 1), ast_childidx(super, 1),
      CHECK_CAP_IGNORE, errorf, opt);

  // The rules below can miss this. viewpoint_split_cases_hold leaves out
  // EXCEPT_ISO arrows and arrows past the limit, and a bound of such an arrow
  // covers all of its answers. The rules are also slow for a nested viewpoint:
  // they split it for each capability at each level.
  if(is_same_arrow_sub_arrow(sub, super, check_cap, opt))
    return true;

  if(fails_without_caps(ast_childidx(sub, 1), ast_childidx(super, 1), errorf,
    opt))
    return false;

  // S = this | A {#read, #send, #share, #any}
  // K = N k | A {iso, trn, ref, val, box, tag} | K->K | (empty)
  // L = S | K
  // T = N k | A k | L->T
  //
  // forall K' in S . K->S->T1 {S |-> K'} <: T2 {S |-> K'}
  // ---
  // K->S->T1 <: T2
  ast_t* r_sub;
  ast_t* r_super;

  if(viewpoint_reifypair(sub, super, sub, &r_sub, &r_super, opt))
  {
    bool ok = is_x_sub_each_instance(sub, super, r_sub, r_super, check_cap,
      INSTANCE_ERROR_PAIR, errorf, opt);
    viewpoint_reify_free(r_sub, r_super);

    if(!ok)
      arrow_pair_eph_val_error_note(errorf, sub, super, opt);

    return ok;
  }

  if(check_cap == CHECK_CAP_EQ)
  {
    bool split;
    bool ok = is_x_sub_each_arrow_instance(sub, super, check_cap, errorf, opt,
      &split);

    if(split)
    {
      if(!ok)
        arrow_pair_eph_val_error_note(errorf, sub, super, opt);

      return ok;
    }
  }

  // forall k in A . (T1->T2 <: T3->T4){A |-> A k}   (A or `this` in either)
  // ---
  // T1->T2 <: T3->T4
  return bounds_or_instances_fit(sub, super, check_cap, arrow_bounds_fit,
    errorf, opt);
}

// The viewpoint `arrow` with the upper bound of the type parameter at its right
// end in place of the type parameter: (this->A | None) for this->T with T: (A
// ref | None). NULL if no type parameter is there or it has no bound. Each
// element of a tuple is seen on its own (type_view_tuples).
static ast_t* arrow_of_upper(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* end = viewpoint_right_end(arrow);

  if((ast_id(end) == TK_TYPEPARAMREF) && type_may_have_tuple(end))
  {
    ast_t* bound = count_built(typeparam_upper(end, opt));
    ast_t* view = (bound != NULL) ? type_view_tuples(opt, arrow, bound) : NULL;
    ast_free_unattached(bound);
    return view;
  }

  ast_t* right = ast_childidx(arrow, 1);
  ast_t* upper = NULL;

  if(ast_id(right) == TK_ARROW)
    upper = arrow_of_upper(right, opt);
  else if(ast_id(right) == TK_TYPEPARAMREF)
    upper = count_built(typeparam_upper(right, opt));

  if(upper == NULL)
    return NULL;

  ast_t* view = viewpoint_rebuild_with_bound(arrow, upper, opt);
  ast_free_unattached(upper);
  return view;
}

static ast_t* arrow_right_end(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  return type;
}

// Whether each type in the constraint `type` has one capability, and not a
// capability set. The type arguments then have the same ones.
static bool each_cap_is_known(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!each_cap_is_known(c))
          return false;
      }
      return true;

    case TK_NOMINAL:
      switch(type_cap(type))
      {
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
          return true;

        default:
          return false;
      }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(type);
      bool known = (unfolded != NULL) && each_cap_is_known(unfolded);
      ast_free_unattached(unfolded);
      return known;
    }

    default:
      return false;
  }
}

// Whether a check of kind `check_cap` can compare the viewpoint `arrow` as
// arrow_of_upper. A constraint check needs the exact capabilities, and an upper
// bound has them only if each_cap_is_known holds for the constraint.
static bool can_use_arrow_of_upper(ast_t* arrow, check_cap_t check_cap)
{
  if(check_cap != CHECK_CAP_EQ)
    return true;

  ast_t* right = arrow_right_end(arrow);

  if(ast_id(right) != TK_TYPEPARAMREF)
    return false;

  ast_t* constraint = typeparam_constraint(right);
  return (constraint != NULL) && each_cap_is_known(constraint);
}

// Whether the viewpoint `sub` fits a member of the union `super` that views the
// same type parameter.
static bool is_arrow_sub_same_param(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  ast_t* param = arrow_right_end(sub);

  if(ast_id(param) != TK_TYPEPARAMREF)
    return false;

  ast_t* root = typeparam_root((ast_t*)ast_data(param));

  for(ast_t* member = ast_child(super); member != NULL;
    member = ast_sibling(member))
  {
    ast_t* end = arrow_right_end(member);

    if((ast_id(end) == TK_TYPEPARAMREF) &&
      (typeparam_root((ast_t*)ast_data(end)) == root) &&
      is_x_sub_x(sub, member, check_cap, NULL, opt))
      return true;
  }

  return false;
}

static bool is_arrow_sub_x_impl(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
    {
      bool use_upper = (check_cap != CHECK_CAP_IGNORE) &&
        (ast_id(ast_childidx(sub, 1)) != TK_NOMINAL) &&
        can_use_arrow_of_upper(sub, check_cap);

      // this->T with T: (A ref | None) is a this->A or a None. Which one
      // depends on T, so it can fit the union but no single member. A view that
      // is a single type is left to the check of each member.
      //
      // This goes before that check, which fails here, because the pairs proved
      // inside a failed check are discarded. With such types in the methods of
      // the types, that work would multiply at each level. A this->T in the
      // union fits without comparing T's bound, so that goes first.
      if(use_upper)
      {
        if(is_arrow_sub_same_param(sub, super, check_cap, opt))
          return true;

        ast_t* view = arrow_of_upper(sub, opt);
        bool ok = (view != NULL) && (ast_id(view) != TK_ARROW) &&
          (ast_id(view) != TK_NOMINAL) && (ast_id(view) != TK_TYPEPARAMREF) &&
          is_x_sub_x(view, super, check_cap, NULL, opt);
        ast_free_unattached(view);

        if(ok)
          return true;
      }

      if(is_x_sub_union(sub, super, check_cap, NULL, opt))
        return true;

      // Replacing a type parameter by its upper bound proves no exact
      // capability, so a constraint check doesn't do it.
      if(use_upper && (check_cap != CHECK_CAP_EQ))
      {
        // box->T with T: (A box | None) is a T box, which fits (T | B)
        // although the comparisons above fail.
        ast_t* sub_upper = viewpoint_upper(sub, opt);

        if(sub_upper != NULL)
        {
          bool ok = is_x_sub_x(sub_upper, super, check_cap, NULL, opt);
          ast_free_unattached(sub_upper);

          if(ok)
            return true;
        }
      }

      if(errorf == NULL)
        return false;

      return is_x_sub_union(sub, super, check_cap, errorf, opt);
    }

    case TK_ISECTTYPE:
      return is_x_sub_isect(sub, super, check_cap, errorf, opt);

    case TK_TUPLETYPE:
    {
      // A type argument or a condition can give a type parameter a tuple as
      // its bound. A viewpoint changes only capabilities, and nothing at all
      // for a type parameter that is always val or tag.
      ast_t* right = ast_childidx(sub, 1);

      if((check_cap == CHECK_CAP_IGNORE) ||
        ((ast_id(right) == TK_TYPEPARAMREF) && ((type_cap(right) == TK_VAL) ||
        (type_cap(right) == TK_TAG) || (type_cap(right) == TK_CAP_SHARE))))
        return is_x_sub_x(right, super, check_cap, errorf, opt);

      // box->T with T: (A ref, B) is a (box->A, box->B).
      ast_t* view = can_use_arrow_of_upper(sub, check_cap) ?
        arrow_of_upper(sub, opt) : NULL;

      if((view != NULL) && (ast_id(view) != TK_ARROW) &&
        (ast_id(view) != TK_NOMINAL) && (ast_id(view) != TK_TYPEPARAMREF))
      {
        bool ok = is_x_sub_x(view, super, check_cap, errorf, opt);
        ast_free_unattached(view);
        return ok;
      }

      ast_free_unattached(view);
      return is_single_sub_tuple(sub, super, check_cap, errorf, opt);
    }

    case TK_NOMINAL:
      return is_arrow_sub_nominal(sub, super, check_cap, errorf, opt);

    case TK_TYPEPARAMREF:
      return is_arrow_sub_typeparam(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_arrow_sub_arrow(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(super);
      if(unfolded == NULL)
      {
        if(sound_refutation)
          subtype_record_refutation_stop();

        return false;
      }
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

// Whether the viewpoint `sub` fits `super` for each capability that a type
// parameter or `this` in `sub` can have. If `super` is a union, different
// capabilities can fit different members: K->A ref with K: (B ref | B val) is
// an A ref or an A val.
static bool arrow_instances_fit(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  ast_t* r_sub = NULL;
  ast_t* r_super = NULL;

  if(!viewpoint_reifyarrow_with(sub, super, sub, &r_sub, &r_super, opt))
    return false;

  bool ok = is_x_sub_each_instance(sub, super, r_sub, r_super, check_cap,
    INSTANCE_ERROR_PAIR, NULL, opt);
  viewpoint_reify_free(r_sub, r_super);
  return ok;
}

// Whether the viewpoint `sub` fits `super` with the upper bound of the type
// parameter at its right end in place of the type parameter: V->T with
// T: G[V] ref fits V->G[V].
static bool arrow_bound_fits(ast_t* sub, ast_t* super, check_cap_t check_cap,
  pass_opt_t* opt)
{
  // The bound proves no exact capability.
  if(check_cap == CHECK_CAP_EQ)
    return false;

  ast_t* view = arrow_of_upper(sub, opt);
  bool ok = (view != NULL) && is_x_sub_x(view, super, check_cap, NULL, opt);
  ast_free_unattached(view);
  return ok;
}

// Whether a type at the right end of `type`, a viewpoint, is a type parameter
// with a written capability, such as `V->B val`.
static bool has_written_cap(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return has_written_cap(ast_childidx(type, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_written_cap(child))
          return true;
      }

      return false;

    case TK_TYPEPARAMREF:
      return cap_series_has_conversion(type);

    default:
      return false;
  }
}

// Whether the viewpoint `sub` fits `super` by its bound or for each capability.
// For use after the direct comparison fails.
static bool arrow_parts_fit(ast_t* sub, ast_t* super, check_cap_t check_cap,
  pass_opt_t* opt)
{
  if(check_cap == CHECK_CAP_IGNORE)
    return false;

  // A written capability replaces the one that the type parameter has, so
  // after it a type doesn't show whether it comes from an iso^ or an iso. With
  // `B: (A | None)`, a V->B val is an A val or a None. An A val is an A! if A
  // is an iso, but not if A is an iso^.
  if(has_written_cap(sub))
    return false;

  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
      return arrow_instances_fit(sub, super, check_cap, opt);

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      stops_t before = stops_now();

      if(arrow_bound_fits(sub, super, check_cap, opt))
        return true;

      stops_t after = stops_now();
      stops_restore(before);

      // If the types don't fit with the capabilities ignored, they don't fit
      // for any capability.
      if(!is_x_sub_x(sub, super, CHECK_CAP_IGNORE, NULL, opt) &&
        !search_stopped_since(before))
      {
        if(stopped_since(before))
          stops_merge_disjunction(before, after);

        return false;
      }

      stops_restore(before);

      if(arrow_instances_fit(sub, super, check_cap, opt))
        return true;

      stops_merge_disjunction(before, after);
      return false;
    }

    // The members of an intersection and the type of an alias are compared on
    // their own. The direct comparison goes into the elements of a tuple.
    default:
      return false;
  }
}

static bool is_arrow_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  stops_t before = stops_now();

  if(is_arrow_sub_x_impl(sub, super, check_cap, NULL, opt))
    return true;

  // If the check stopped without an answer, its parts can stop too, after the
  // same work for each of them.
  if(!search_stopped_since(before))
  {
    stops_t after = stops_now();
    stops_restore(before);

    if(arrow_parts_fit(sub, super, check_cap, opt))
      return true;

    stops_merge_disjunction(before, after);
  }

  if(errorf != NULL)
  {
    is_arrow_sub_x_impl(sub, super, check_cap, errorf, opt);
    viewpoint_alias_note(errorf, sub, super, opt);
  }

  return false;
}

static bool is_x_sub_x_impl(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);

static __pony_thread_local bool in_provides_retry = false;

// Whether a check that the caller asked for is in progress. The checks that it
// makes on the way are parts of it.
static __pony_thread_local bool top_level_active = false;

// See SUBTYPE_EXTRA_CHECKS. needs_too_much is set once the check has gone over
// a limit.
static __pony_thread_local bool needs_too_much = false;
static __pony_thread_local size_t extra_checks = 0;

// Whether the first run stopped at a limit that the long run raises or doesn't
// have (see run_whole_check).
static __pony_thread_local bool long_run_can_help = false;

// Whether the recursion-divergence guard has stopped a part of the check in
// progress, even if the check didn't need that part in the end. A stop on a
// chain that goes into a non-monotone check boundary doesn't count.
static __pony_thread_local bool stopped_a_part = false;

// How many checks is_part_sub_part has pushed onto the subtype assumption
// stack.
static __pony_thread_local size_t subtype_pushes = 0;

// Active non-monotone check boundary depth on TYPE_ASSUME_SUBTYPE. Assumptions
// at indices < non_monotone_floor may not be used to prove subtype queries
// inside the boundary (design/PONY_LANGUAGE_DESIGN.md). finite_floor_begin
// also sets this in a finite check.
static __pony_thread_local size_t non_monotone_floor = 0;

// Active depth of scopes where temporary unattached TK_TYPEPARAM copies may
// appear in subtype queries.
static __pony_thread_local size_t temp_typeparam_depth = 0;

// The value of temp_typeparam_depth when the check in progress started. A
// temporary type parameter that existed then also exists when the check ends,
// so the check can record answers for types that name it.
static __pony_thread_local size_t check_temp_depth = 0;

bool type_mentions_temp_typeparam(ast_t* type)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if((def != NULL) && typeparam_is_temporary(def))
      return true;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(type_mentions_temp_typeparam(child))
      return true;
  }

  return false;
}

// Record that a check has no answer because one of its parts has none.
static void subtype_record_no_answer(bool expansive)
{
  if(expansive)
  {
    expansive_guard_stops++;
    stopped_a_part = true;
  } else {
    non_monotone_guard_stops++;
    search_guard_stops++;
  }

  subtype_cache_subtree_poisoned_set(true);
}

// Record a sound_refutation-only imprecision stop. Increments
// non_monotone_guard_stops without incrementing search_guard_stops so positive
// search fallbacks behave identically regardless of sound_refutation.
static void subtype_record_refutation_stop(void)
{
  non_monotone_guard_stops++;
  subtype_cache_subtree_poisoned_set(true);
}

// These two also count in context_stops, because the checks in progress can be
// the reason for the stop.
static void subtype_record_guard_stop(void)
{
  context_stops++;
  subtype_record_no_answer(false);
}

// The work that a comparison of two tuples can still do after it got to a pair
// that depends on the join of the tuples. Programs with a few hundred
// interfaces, where a method after that pair shows that the tuples differ, need
// less than a tenth of this.
#define JOIN_STOP_WORK_LIMIT 1000000

// For a check that depends on a join of tuples (type_join_decides).
static void subtype_record_join_stop(void)
{
  subtype_limit_work(JOIN_STOP_WORK_LIMIT);
  subtype_record_guard_stop();
}

static void subtype_record_expansive_stop(void)
{
  context_stops++;
  subtype_record_no_answer(true);
}

void subtype_note_context_stop(void)
{
  context_stops++;
}

bool subtype_never_related(ast_t* sub, ast_t* super, subtype_check_t* check,
  bool* stopped, pass_opt_t* opt)
{
  return !check(sub, super, stopped, opt) && !*stopped;
}

subtype_non_monotone_state_t subtype_non_monotone_begin(void)
{
  subtype_non_monotone_state_t saved = { non_monotone_floor, dontcare_exact };
  non_monotone_floor = type_assume_depth(TYPE_ASSUME_SUBTYPE);
  dontcare_exact = false;
  return saved;
}

void subtype_non_monotone_end(subtype_non_monotone_state_t saved)
{
  non_monotone_floor = saved.floor;
  dontcare_exact = saved.dontcare_exact;
}

bool subtype_set_unshown_is_no(bool set)
{
  bool saved = unshown_is_no;
  unshown_is_no = set;
  return saved;
}

bool subtype_unshown_is_no(void)
{
  return unshown_is_no;
}

size_t subtype_unshown_count(void)
{
  return unshown_count;
}

bool subtype_can_recheck(size_t unshown)
{
  return !unshown_is_no && (method_comparisons == recheck_depth) &&
    (unshown_count != unshown);
}

bool subtype_allow_recheck(bool allow)
{
  bool saved = (recheck_depth != SIZE_MAX);
  recheck_depth = allow ? method_comparisons : SIZE_MAX;
  return saved;
}

size_t subtype_rechecks(void)
{
  return rechecks;
}

size_t subtype_finite_answers(void)
{
  return finite_answers;
}

void subtype_set_rechecks(size_t count)
{
  rechecks = count;
}

subtype_isolated_state_t subtype_isolate_begin(void)
{
  subtype_isolated_state_t saved;
  saved.assume = type_assume_swap_state(TYPE_ASSUME_SUBTYPE);
  saved.non_monotone_floor = non_monotone_floor;
  saved.expansive_guard_stops = expansive_guard_stops;
  saved.non_monotone_guard_stops = non_monotone_guard_stops;
  saved.search_guard_stops = search_guard_stops;
  saved.subtype_pushes = subtype_pushes;
  saved.method_comparisons = method_comparisons;
  saved.temp_typeparam_depth = temp_typeparam_depth;
  saved.check_temp_depth = check_temp_depth;
  saved.run_parts = run_parts;
  saved.dontcare_exact = dontcare_exact;
  saved.ignore_eph = set_ignore_eph(false);
  saved.unshown_is_no = subtype_set_unshown_is_no(false);
  saved.unshown_count = unshown_count;
  saved.recheck_depth = recheck_depth;
  saved.rechecks = rechecks;
  saved.in_provides_retry = in_provides_retry;
  saved.top_level_active = top_level_active;
  saved.current_run = current_run;
  saved.short_checks = short_checks;
  saved.needs_too_much = needs_too_much;
  saved.extra_checks = extra_checks;
  saved.long_run_can_help = long_run_can_help;
  saved.second_comparisons = second_comparisons;
  saved.stopped_a_part = stopped_a_part;
  saved.sound_refutation = sound_refutation;
  saved.refuted_has_ref_stop = refuted_has_ref_stop;
  saved.combined_type = combined_constraint.type;
  saved.combined_base_uncertain = combined_constraint.base_uncertain;
  saved.combined_sound_uncertain = combined_constraint.sound_uncertain;
  saved.combined_imp_other = combined_constraint.imp_other;
  saved.combined_imp_tp_cap = combined_constraint.imp_tp_cap;
  saved.combined_bounds_state = (int)combined_constraint.bounds_state;
  saved.sub_fits_sub = sub_fits_cache.sub;
  saved.sub_fits_computed = sub_fits_cache.computed;
  saved.sub_fits_inhabited = sub_fits_cache.inhabited;
  saved.no_union_bounds_sub = no_union_bounds.sub;
  saved.no_union_bounds_cap = (int)no_union_bounds.check_cap;
  guard_typeargs_limit_t no_checks = {0, 0};
  saved.typeargs_limit = guard_typeargs_limit_swap(no_checks);
  saved.work_count = work_count;
  saved.counting_work = counting_work;
  saved.work_end = work_end;
  saved.finite_check = finite_check;
  saved.finite_allowed = finite_allowed;

  saved.cache = subtype_cache_swap();
  non_monotone_floor = 0;
  expansive_guard_stops = 0;
  non_monotone_guard_stops = 0;
  search_guard_stops = 0;
  subtype_pushes = 0;
  method_comparisons = 0;
  recheck_depth = 0;
  temp_typeparam_depth = 0;
  dontcare_exact = false;
  in_provides_retry = false;
  top_level_active = false;
  current_run = CHECK_RUN_FIRST;
  short_checks = false;
  sound_refutation = false;
  refuted_has_ref_stop = false;
  combined_constraint = (combined_constraint_t){
    NULL, false, false, false, false, BOUNDS_UNTRIED};
  sub_fits_cache = (sub_fits_cache_t){NULL, false, true};
  no_union_bounds = (no_union_bounds_t){NULL, CHECK_CAP_SUB};
  counting_work = false;

  work_end = SIZE_MAX;
  finite_check = NULL;
  check_temp_depth = 0;
  unshown_count = 0;
  rechecks = 0;
  run_parts = 0;
  needs_too_much = false;
  extra_checks = 0;
  long_run_can_help = false;
  second_comparisons = 0;
  stopped_a_part = false;
  return saved;
}

void subtype_isolate_end(subtype_isolated_state_t saved)
{
  subtype_cache_restore(saved.cache);
  type_assume_restore_state(TYPE_ASSUME_SUBTYPE, saved.assume);

  non_monotone_floor = saved.non_monotone_floor;
  expansive_guard_stops = saved.expansive_guard_stops;
  non_monotone_guard_stops = saved.non_monotone_guard_stops;
  search_guard_stops = saved.search_guard_stops;
  subtype_pushes = saved.subtype_pushes;
  method_comparisons = saved.method_comparisons;
  temp_typeparam_depth = saved.temp_typeparam_depth;
  check_temp_depth = saved.check_temp_depth;
  run_parts = saved.run_parts;
  dontcare_exact = saved.dontcare_exact;
  set_ignore_eph(saved.ignore_eph);
  subtype_set_unshown_is_no(saved.unshown_is_no);
  unshown_count = saved.unshown_count;
  recheck_depth = saved.recheck_depth;
  rechecks = saved.rechecks;
  in_provides_retry = saved.in_provides_retry;
  top_level_active = saved.top_level_active;
  current_run = saved.current_run;
  short_checks = saved.short_checks;
  needs_too_much = saved.needs_too_much;
  extra_checks = saved.extra_checks;
  long_run_can_help = saved.long_run_can_help;
  second_comparisons = saved.second_comparisons;
  stopped_a_part = saved.stopped_a_part;
  sound_refutation = saved.sound_refutation;
  refuted_has_ref_stop = saved.refuted_has_ref_stop;
  combined_constraint.type = saved.combined_type;
  combined_constraint.base_uncertain = saved.combined_base_uncertain;
  combined_constraint.sound_uncertain = saved.combined_sound_uncertain;
  combined_constraint.imp_other = saved.combined_imp_other;
  combined_constraint.imp_tp_cap = saved.combined_imp_tp_cap;
  combined_constraint.bounds_state =
    (bounds_state_t)saved.combined_bounds_state;
  sub_fits_cache.sub = saved.sub_fits_sub;
  sub_fits_cache.computed = saved.sub_fits_computed;
  sub_fits_cache.inhabited = saved.sub_fits_inhabited;
  no_union_bounds.sub = saved.no_union_bounds_sub;
  no_union_bounds.check_cap = (check_cap_t)saved.no_union_bounds_cap;
  guard_typeargs_limit_swap(saved.typeargs_limit);
  work_count = saved.work_count;
  counting_work = saved.counting_work;
  work_end = saved.work_end;
  finite_check = saved.finite_check;
  finite_allowed = saved.finite_allowed;
}

subtype_isolated_state_t subtype_lasting_begin(void)
{
  subtype_isolated_state_t saved = subtype_isolate_begin();
  finite_allowed = false;
  return saved;
}

void subtype_temp_typeparam_enter(void)
{
  temp_typeparam_depth++;
  unfold_temp_typeparam_enter();
}

void subtype_temp_typeparam_leave(void)
{
  pony_assert(temp_typeparam_depth > 0);
  temp_typeparam_depth--;
  unfold_temp_typeparam_leave();
}

static bool pre_boundary_local_refutes(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool isect_iface, errorframe_t* errorf,
  pass_opt_t* opt)
{
  if((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL))
  {
    if(!is_sub_cap_and_eph(sub, super, check_cap, errorf, opt))
      return true;

    if(is_bare(sub, opt) != is_bare(super, opt))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: their bareness differ",
          ast_print_type(sub, opt->strtab),
          ast_print_type(super, opt->strtab));
      }

      return true;
    }

    ast_t* sub_def = (ast_t*)ast_data(sub);
    ast_t* super_def = (ast_t*)ast_data(super);

    if(sub_def != super_def)
    {
      if(ast_id(sub_def) == TK_STRUCT)
      {
        struct_cant_be_x(sub, super, errorf,
          (ast_id(super_def) == TK_INTERFACE) ? "an interface" :
            ((ast_id(super_def) == TK_TRAIT) ? "a trait" : "another type"),
          opt);
        return true;
      }

      if(ast_has_annotation(sub_def, "nosupertype", opt->strtab))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s is not a subtype of %s: %s has the \\nosupertype\\ "
            "annotation",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab),
            ast_print_type(sub, opt->strtab));
        }

        return true;
      }
    }
  }
  else if(isect_iface && (check_cap != CHECK_CAP_IGNORE) &&
    (check_cap != CHECK_CAP_EQ))
  {
    bool super_bare = is_bare(super, opt);
    token_id super_cap = type_cap(super);
    token_id super_eph = type_eph(super);
    isect_memo_t memo;
    isect_memo_init(&memo);
    bool all_fail = (ast_child(sub) != NULL);

    for(ast_t* child = ast_child(sub); all_fail && (child != NULL);
      child = ast_sibling(child))
    {
      bool skipped = false;
      isect_cap_t c = isect_member_cap(child, check_cap, super_bare, NULL,
        &memo, &skipped, opt);

      if(!c.found || !c.uniform || skipped ||
        isect_cap_passes(c.cap, c.eph, super_cap, super_eph, check_cap))
        all_fail = false;
    }

    isect_memo_clear(&memo);

    if(all_fail)
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: no element's capability is a subcap of "
          "the interface's capability",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
      }

      if(sound_refutation)
        subtype_record_refutation_stop();

      return true;
    }
  }

  return false;
}

// The bits of is_part_sub_part's cache mode. The cache mode is also the tag of
// each subtype assumption, apart from the structure assumptions below.
#define CACHE_MODE_CHECK_CAP 0x03
// Whether closed-query sound refutation is active. Kept in refuted-pair tags
// so non-sound refutations do not poison sound-refutation queries; stripped
// from subtype_cache, subtype_kept, and active assumption tags.
#define CACHE_MODE_SOUND_REFUTATION 0x08
#define CACHE_MODE_IGNORE_EPH 0x10
#define CACHE_MODE_UNSHOWN_IS_NO 0x20
#define CACHE_MODE_DONTCARE_EXACT 0x80

// The tag of an assumption about a nominal type's structure alone, with no
// capabilities; see is_capless_assumption.
#define ASSUME_TAG_CAPLESS 0x100

// Added to the cache mode to tag a pair that has no answer, whatever checks are
// in progress (see context_stops), so that later queries reuse that. Without
// it, a chain of interfaces with iftype guards takes exponential time.
#define REFUTED_TAG_STOPPED 0x200
#define REFUTED_TAG_REFUTATION_STOPPED 0x8000

// Added to the cache mode to tag a pair whose errors have been reported. The
// tags of a pair that has no answer have a bit for the reason too:
// REFUTED_TAG_EXPANSIVE if only the recursion-divergence guard stopped it, and
// REFUTED_TAG_STOPPED otherwise.
#define REFUTED_TAG_EXPLAINED 0x400
#define REFUTED_TAG_EXPANSIVE 0x800

// Added to the cache mode to tag a kept answer of a check that had only the
// short run (see short_checks).
#define KEPT_TAG_SHORT 0x1000

// Added to the tag of a kept answer that can depend on the finite check or the
// long run. A check with a limit on its work has neither, and some checks have
// only the long run (see run_whole_check and finite_allowed).
#define KEPT_TAG_LIMITED 0x2000
#define KEPT_TAG_UNLIMITED 0x4000
#define KEPT_TAG_NOT_FINITE 0x6000

static uint8_t get_cache_mode(check_cap_t check_cap)
{
  pony_assert((uint8_t)check_cap <= CACHE_MODE_CHECK_CAP);

  // The cast on the whole expression keeps gcc 10's -Wconversion from reporting
  // the int that | produces.
  return (uint8_t)((uint8_t)check_cap |
    (ignore_eph ? CACHE_MODE_IGNORE_EPH : 0) |
    (dontcare_exact ? CACHE_MODE_DONTCARE_EXACT : 0) |
    (unshown_is_no ? CACHE_MODE_UNSHOWN_IS_NO : 0) |
    (sound_refutation ? CACHE_MODE_SOUND_REFUTATION : 0));
}

// Set the state that get_cache_mode made `mode` from. This leaves out the check
// kind, which is a parameter of each check.
static void set_cache_mode(uint8_t mode)
{
  set_ignore_eph((mode & CACHE_MODE_IGNORE_EPH) != 0);
  dontcare_exact = (mode & CACHE_MODE_DONTCARE_EXACT) != 0;
  unshown_is_no = (mode & CACHE_MODE_UNSHOWN_IS_NO) != 0;
  sound_refutation = (mode & CACHE_MODE_SOUND_REFUTATION) != 0;
}

// Whether the subtype check of two nominal types is a capability comparison
// together with a check of the structure that ignores both capabilities and
// the check kind: against an interface (is_nominal_sub_interface) or an
// entity (is_nominal_sub_entity). A trait is checked by what the subtype
// provides at the trait's capability, so it isn't.
static bool is_capless_assumption(ast_t* sub, ast_t* super)
{
  if((ast_id(sub) != TK_NOMINAL) || (ast_id(super) != TK_NOMINAL))
    return false;

  switch(ast_id((ast_t*)ast_data(super)))
  {
    case TK_INTERFACE:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return true;

    default:
      return false;
  }
}

// How many bounds one search for a renaming can try. A search that needs more
// finds none. That is sound, but it can reject a valid program. A method that
// rotates its type parameters needs about as many as there are type parameters
// times steps.
#define RENAMING_TRIES 2048

// Which type parameter takes the place of which in the types of an assumption.
typedef struct renamed_t
{
  ast_t* from;
  ast_t* to;
} renamed_t;

typedef struct renaming_t
{
  renamed_t* pairs;
  size_t count;
  size_t alloc;
  size_t tries;
  astlist_t* named; // See subtype_find_named.
} renaming_t;

// Record that `to` takes the place of `from`. False if the renaming is then not
// one-to-one.
static bool rename_typeparam(renaming_t* r, ast_t* from, ast_t* to)
{
  for(size_t i = 0; i < r->count; i++)
  {
    if((r->pairs[i].from == from) || (r->pairs[i].to == to))
      return (r->pairs[i].from == from) && (r->pairs[i].to == to);
  }

  if(r->count == r->alloc)
  {
    size_t alloc = (r->alloc == 0) ? 8 : (r->alloc * 2);
    r->pairs = (renamed_t*)ponyint_pool_realloc_size(
      r->alloc * sizeof(renamed_t), alloc * sizeof(renamed_t), r->pairs);
    r->alloc = alloc;
  }

  r->pairs[r->count].from = from;
  r->pairs[r->count].to = to;
  r->count++;
  return true;
}

// Record which type parameter of `query` takes the place of which one of
// `stored`. Only one that the program declares alike can. The design guide
// allows others too, so this can reject a valid program.
static bool find_renaming(ast_t* query, ast_t* stored, renaming_t* r)
{
  if((ast_id(stored) == TK_TYPEPARAMREF) && (ast_id(query) == TK_TYPEPARAMREF))
  {
    ast_t* q = (ast_t*)ast_data(query);
    ast_t* s = (ast_t*)ast_data(stored);

    if((q == NULL) || (s == NULL))
      return q == s;

    ast_t* q_root = typeparam_root(q);
    ast_t* s_root = typeparam_root(s);

    if(!typeparam_declared_alike(q, s))
      return false;

    if(!rename_typeparam(r, s, q))
      return false;

    // A narrowed type parameter can take the place of a plain one, and then
    // their roots don't correspond. is_renaming checks its bounds. If the
    // stored one is narrowed, the roots have to correspond: the stored check
    // can depend on a narrowed type parameter and its root being the same type.
    return ((s_root == s) && (q_root != q)) ||
      rename_typeparam(r, s_root, q_root);
  }

  ast_t* s = ast_child(stored);

  for(ast_t* q = ast_child(query); q != NULL; q = ast_sibling(q))
  {
    if((s == NULL) || !find_renaming(q, s, r))
      return false;

    s = ast_sibling(s);
  }

  return s == NULL;
}

// Whether the renaming gives the type parameters that it names, or copies of
// them, in another order. The design guide allows that. But reach makes the
// same check with types, and those can't be renamed. Quad[B, C, D, A] is
// Quad[A, B, C, D] after a renaming, and with four types those two and all the
// orders between them are different. The type checker would accept a conversion
// that reach then has too many orders to compare for. So this can reject a
// valid program.
static bool reorders(renaming_t* r)
{
  for(size_t i = 0; i < r->count; i++)
  {
    if(r->pairs[i].from == r->pairs[i].to)
      continue;

    for(size_t j = 0; j < r->count; j++)
    {
      if((r->pairs[j].from == r->pairs[i].to) ||
        (!typeparam_same_place(r->pairs[i].from, r->pairs[i].to) &&
          typeparam_same_place(r->pairs[j].from, r->pairs[i].to)))
        return true;
    }
  }

  return false;
}

static void rename_typeparams(ast_t* type, renaming_t* r)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    for(size_t i = 0; i < r->count; i++)
    {
      if(r->pairs[i].from == (ast_t*)ast_data(type))
      {
        ast_setdata(type, r->pairs[i].to);
        break;
      }
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    rename_typeparams(c, r);
}

// Whether `stored` is `query` once renamed. Adds to the renaming what that
// takes. A type parameter that is in scope can't have another in its place.
static bool is_renamed(ast_t* query, ast_t* stored, renaming_t* r)
{
  size_t mark = r->count;

  if(find_renaming(query, stored, r))
  {
    ast_t* renamed = ast_dup(stored);
    rename_typeparams(renamed, r);
    bool same = type_assume_same(query, renamed, true);
    ast_free_unattached(renamed);

    // Finding out what is in scope takes longest, so do it last.
    for(size_t i = mark; same && (i < r->count); i++)
    {
      same = (r->pairs[i].from == r->pairs[i].to) ||
        (!type_assume_in_scope(r->pairs[i].from) &&
        !type_assume_in_scope(r->pairs[i].to));
    }

    if(same)
      return true;
  }

  r->count = mark;
  return false;
}

static bool keep_typeparams(ast_t* type, renaming_t* r)
{
  if((ast_id(type) == TK_TYPEPARAMREF) && (ast_data(type) != NULL) &&
    !rename_typeparam(r, (ast_t*)ast_data(type), (ast_t*)ast_data(type)))
    return false;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(!keep_typeparams(c, r))
      return false;
  }

  return true;
}

// A type parameter takes the place of another one. `constraint` is what the
// other one has to satisfy, and `bound` is what is known about the one that
// takes its place. With `siblings`, the siblings of `constraint` come next.
typedef struct bound_goal_t
{
  ast_t* constraint;
  bool siblings;
  ast_t* bound;
  const struct bound_goal_t* next;
} bound_goal_t;

// The goal after `goal`, or NULL. Uses `rest` for one that a sibling gives.
static const bound_goal_t* next_goal(const bound_goal_t* goal,
  bound_goal_t* rest)
{
  if(!goal->siblings || (ast_sibling(goal->constraint) == NULL))
    return goal->next;

  *rest = *goal;
  rest->constraint = ast_sibling(goal->constraint);
  return rest;
}

// Whether the type parameter that takes the place of `constraint` is a
// narrowing of `bound`. A narrowing is the same type as the type parameter that
// it narrows.
static bool is_renamed_root(ast_t* bound, ast_t* constraint, renaming_t* r)
{
  if((ast_id(bound) != TK_TYPEPARAMREF) ||
    (ast_id(constraint) != TK_TYPEPARAMREF) ||
    (type_cap(bound) != type_cap(constraint)) ||
    (type_eph(bound) != type_eph(constraint)))
    return false;

  for(size_t i = 0; i < r->count; i++)
  {
    if(r->pairs[i].from == (ast_t*)ast_data(constraint))
      return typeparam_root(r->pairs[i].to) == (ast_t*)ast_data(bound);
  }

  return false;
}

// Find the type parameters that matter to a check of `type` for more than their
// bounds, and add their roots to `named`. Those are the ones that `type` names,
// and the ones inside a bound that those lead to, such as `Y` in
// `[X: Get[Y]]`. A type parameter that is a bound itself, such as `Y` in
// `[X: Y]` or `[X: (Y & S)]`, isn't one. `bound` is whether `type` is a bound.
// `seen` has the type parameters whose bounds this has looked at.
void subtype_find_named(ast_t* type, bool bound, astlist_t** named,
  astlist_t** seen)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(def == NULL)
      return;

    ast_t* root = typeparam_root(def);

    if((!bound || !is_plain_typeparamref(type)) && !astlist_find(*named, root))
      *named = astlist_push(*named, root);

    if(!astlist_find(*seen, def))
    {
      *seen = astlist_push(*seen, def);
      subtype_find_named(ast_childidx(def, 1), true, named, seen);
    }

    return;
  }

  bound = bound && (ast_id(type) == TK_ISECTTYPE);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    subtype_find_named(c, bound, named, seen);
}

// Whether `bound` is `type`, or implies it as a bound. `seen` has the type
// parameters whose bounds this has looked at.
static bool implies_bound(ast_t* bound, ast_t* type, astlist_t** seen)
{
  if(type_assume_same(bound, type, true))
    return true;

  if(is_plain_typeparamref(bound))
  {
    ast_t* def = (ast_t*)ast_data(bound);

    if(astlist_find(*seen, def))
      return false;

    *seen = astlist_push(*seen, def);
    return implies_bound(ast_childidx(def, 1), type, seen);
  }

  if(ast_id(bound) != TK_ISECTTYPE)
    return false;

  for(ast_t* c = ast_child(bound); c != NULL; c = ast_sibling(c))
  {
    if(implies_bound(c, type, seen))
      return true;
  }

  return false;
}

// Add the members of `constraint` to `goals`, with the bounds of a type
// parameter in place of one that isn't in `named`. Nothing in the check names
// that one, so only what it's bounded by matters. Otherwise, a recursive check
// would only close when the query has as many type parameters between the ones
// that it names and their bounds. `seen` has the ones that were replaced. A
// member that names no type parameter is no goal, because a renaming doesn't
// change it. False if `bound` doesn't imply such a member.
// `case_constraint_members_expand` (guard.c) mirrors which plain-bound
// parameters `add_goals` expands: diverging allows guard shadowing to
// correlate alpha-renamed parameters unsoundly.
static bool add_goals(ast_t* goals, ast_t* constraint, ast_t* bound,
  astlist_t* named, astlist_t** seen)
{
  if(ast_id(constraint) == TK_ISECTTYPE)
  {
    for(ast_t* c = ast_child(constraint); c != NULL; c = ast_sibling(c))
    {
      if(!add_goals(goals, c, bound, named, seen))
        return false;
    }

    return true;
  }

  if(is_plain_typeparamref(constraint))
  {
    ast_t* def = (ast_t*)ast_data(constraint);

    if(!astlist_find(named, typeparam_root(def)))
    {
      if(astlist_find(*seen, def))
        return true;

      *seen = astlist_push(*seen, def);
      return add_goals(goals, ast_childidx(def, 1), bound, named, seen);
    }
  }

  if(!type_has_typeparamref(constraint))
  {
    astlist_t* looked_at = NULL;
    bool implied = implies_bound(bound, constraint, &looked_at);
    astlist_free(looked_at);
    return implied;
  }

  ast_append(goals, ast_dup(constraint));
  return true;
}

static bool is_renaming(renaming_t* r, size_t i);

static bool meets_goals(renaming_t* r, const bound_goal_t* goal, size_t i);

// Whether `bound`, or a bound that it implies, is the renamed constraint of
// `goal`, and the rest of the renaming fits that. More than one can be the
// constraint. In `[X: Q, Y: X, Z: Y]`, `Z` is bounded by `Y`, `X` and `Q`, and
// each can match `Q`. Only a later goal or pair shows which one fits. `path`
// has the type parameters whose bounds the search is inside.
static bool find_bound(renaming_t* r, const bound_goal_t* goal, ast_t* bound,
  astlist_t* path, size_t i)
{
  if(r->tries == 0)
    return false;

  r->tries--;
  size_t mark = r->count;
  bound_goal_t rest;
  const bound_goal_t* next = next_goal(goal, &rest);

  if((is_renamed(bound, goal->constraint, r) ||
      is_renamed_root(bound, goal->constraint, r)) &&
    meets_goals(r, next, i))
    return true;

  r->count = mark;

  if(ast_id(bound) == TK_ISECTTYPE)
  {
    for(ast_t* c = ast_child(bound); c != NULL; c = ast_sibling(c))
    {
      if(find_bound(r, goal, c, path, i))
        return true;
    }

    return false;
  }

  // A type parameter can be bounded by itself through others.
  if(!is_plain_typeparamref(bound) ||
    astlist_find(path, (ast_t*)ast_data(bound)))
    return false;

  ast_t* def = (ast_t*)ast_data(bound);
  path = astlist_push(path, def);
  bool found = find_bound(r, goal, ast_childidx(def, 1), path, i);
  astlist_pop(path, &def);
  return found;
}

// Whether the goals and the pairs from `i` on can all be met.
static bool meets_goals(renaming_t* r, const bound_goal_t* goal, size_t i)
{
  if(goal == NULL)
    return is_renaming(r, i);

  if(find_bound(r, goal, goal->bound, NULL, i))
    return true;

  if(ast_id(goal->constraint) != TK_ISECTTYPE)
    return false;

  // Different bounds can satisfy the members of an intersection.
  bound_goal_t rest;
  const bound_goal_t* next = next_goal(goal, &rest);

  bound_goal_t members = {ast_child(goal->constraint), true, goal->bound, next};
  return meets_goals(r, &members, i);
}

// Whether the renaming keeps what a check can know about the type parameters
// from the one at `i` on. The rule is **Alpha-equivalence renaming** and
// **Environment conditions** in design/PONY_LANGUAGE_DESIGN.md. One that stays
// the same keeps the ones its constraint mentions. One that takes the place of
// another has bounds that are the renamed constraint of the other, or the
// members of that. A type parameter in that constraint that the stored pair
// doesn't name stands for its own bounds (see add_goals). The guide accepts any
// constraint that satisfies the other's.
static bool is_renaming(renaming_t* r, size_t i)
{
  if(i == r->count)
    return true;

  ast_t* from = r->pairs[i].from;
  ast_t* to = r->pairs[i].to;
  ast_t* constraint = ast_childidx(from, 1);

  if(from == to)
  {
    ast_t* root = typeparam_root(from);
    return keep_typeparams(constraint, r) && rename_typeparam(r, root, root) &&
      is_renaming(r, i + 1);
  }

  ast_t* goals = ast_from(constraint, TK_ISECTTYPE);
  ast_t* bound = ast_childidx(to, 1);
  astlist_t* seen = NULL;
  bool ok = add_goals(goals, constraint, bound, r->named, &seen);
  astlist_free(seen);

  bound_goal_t goal = {ast_child(goals), true, bound, NULL};
  ok = ok && meets_goals(r, (goal.constraint != NULL) ? &goal : NULL, i + 1);
  ast_free_unattached(goals);
  return ok;
}

// Whether the types of the query can only be the same as the stored ones once
// type parameters are renamed. This is quick, and most types name none.
static bool names_other_typeparams(ast_t* query, ast_t* stored)
{
  if((ast_id(stored) == TK_TYPEPARAMREF) && (ast_id(query) == TK_TYPEPARAMREF))
    return ast_data(query) != ast_data(stored);

  ast_t* s = ast_child(stored);

  for(ast_t* q = ast_child(query); (q != NULL) && (s != NULL);
    q = ast_sibling(q))
  {
    if(names_other_typeparams(q, s))
      return true;

    s = ast_sibling(s);
  }

  return false;
}

// A check of a pair holds for every type parameter that meets the constraints
// of the ones the pair names. So it also answers a query that names others that
// are declared alike, if they meet the constraints too.
static bool is_assumption_instance(ast_t* query_sub, ast_t* query_super,
  ast_t* stored_sub, ast_t* stored_super)
{
  renaming_t r = {NULL, 0, 0, RENAMING_TRIES, NULL};
  bool ok = (names_other_typeparams(query_sub, stored_sub) ||
    names_other_typeparams(query_super, stored_super)) &&
    is_renamed(query_sub, stored_sub, &r) &&
    is_renamed(query_super, stored_super, &r) && !reorders(&r);

  if(ok)
  {
    astlist_t* seen = NULL;
    subtype_find_named(stored_sub, false, &r.named, &seen);
    subtype_find_named(stored_super, false, &r.named, &seen);
    astlist_free(seen);
    ok = is_renaming(&r, 0);
    astlist_free(r.named);
  }

  if(r.pairs != NULL)
    ponyint_pool_free_size(r.alloc * sizeof(renamed_t), r.pairs);

  return ok;
}

// Whether the assumption stored_sub <: stored_super answers the query
// query_sub <: query_super, which has the same tag. The two are the same once
// is_assumption_instance has renamed type parameters. A structure assumption
// ignores the top-level capabilities (see is_capless_assumption).
static bool assumption_implies(ast_t* query_sub, ast_t* query_super,
  ast_t* stored_sub, ast_t* stored_super, int tag)
{
  if((tag & ASSUME_TAG_CAPLESS) == 0)
    return is_assumption_instance(query_sub, query_super, stored_sub,
      stored_super);

  return (ast_id(query_sub) == TK_NOMINAL) &&
    (ast_id(stored_sub) == TK_NOMINAL) &&
    (ast_id(query_super) == TK_NOMINAL) &&
    (ast_id(stored_super) == TK_NOMINAL) &&
    (ast_data(query_sub) == ast_data(stored_sub)) &&
    (ast_data(query_super) == ast_data(stored_super)) &&
    ((type_assume_same(ast_childidx(query_sub, 2),
      ast_childidx(stored_sub, 2), true) &&
    type_assume_same(ast_childidx(query_super, 2),
      ast_childidx(stored_super, 2), true)) ||
    is_assumption_instance(ast_childidx(query_sub, 2),
      ast_childidx(query_super, 2), ast_childidx(stored_sub, 2),
      ast_childidx(stored_super, 2)));
}

void subtype_append_provided(ast_t* type, ast_t* list, pass_opt_t* opt)
{
  if(ast_id(type) != TK_NOMINAL)
    return;

  ast_t* def = (ast_t*)ast_data(type);
  AST_GET_CHILDREN(def, id, typeparams, defcap, provides);
  ast_t* typeargs = ast_childidx(type, 2);

  for(ast_t* child = ast_child(provides); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* provided = counted_reify(child, typeparams, typeargs, opt);

    // The flatten pass expands each provides list into nominal types.
    pony_assert(ast_id(provided) == TK_NOMINAL);
    bool seen = false;

    for(ast_t* p = ast_child(list); (p != NULL) && !seen; p = ast_sibling(p))
      seen = type_assume_same(provided, p, true);

    if(seen)
    {
      ast_free_unattached(provided);
    } else {
      ast_append(list, provided);
      subtype_append_provided(provided, list, opt);
    }
  }
}

// Whether a check of sub against super that the recursion-divergence guard
// stopped can still hold through the types sub lists after `is`. A struct
// isn't a subtype of the types it lists, so sub can't be a struct. An
// interface isn't a subtype of a trait it lists, so super must be an
// interface.
static bool provides_retry_applies(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  if(in_provides_retry || (ast_id(super) != TK_NOMINAL) ||
    (ast_id((ast_t*)ast_data(super)) != TK_INTERFACE))
    return false;

  if(ast_id(sub) == TK_ISECTTYPE)
    return true;

  if((ast_id(sub) != TK_NOMINAL) || is_bare(sub, opt))
    return false;

  ast_t* def = (ast_t*)ast_data(sub);

  switch(ast_id(def))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_TRAIT:
    case TK_INTERFACE:
      return ast_childcount(ast_childidx(def, 3)) > 0;

    default: {}
  }

  return false;
}

// Appends to `all` the types that `type` lists after `is`, directly or through
// another listed type, with the capability of `type`. A struct isn't a subtype
// of the types it lists.
static void append_provided_as(ast_t* type, ast_t* all, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    // This keeps no record of the aliases it has been through, so it can't use
    // counted_unfold: the unfold has to be flat if the aliases repeat often.
    ast_t* unfolded = count_unfolded(typealias_unfold(type));

    if(unfolded != NULL)
      append_provided_as(unfolded, all, opt);

    ast_free_unattached(unfolded);
    return;
  }

  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      append_provided_as(m, all, opt);

    return;
  }

  if((ast_id(type) != TK_NOMINAL) ||
    (ast_id((ast_t*)ast_data(type)) == TK_STRUCT))
    return;

  ast_t* provided = ast_from(type, TK_ISECTTYPE);
  subtype_append_provided(type, provided, opt);

  for(ast_t* p = ast_child(provided); p != NULL; p = ast_sibling(p))
    ast_append(all, set_start_cap_and_ephemeral(p, type_cap(type),
      type_eph(type)));

  ast_free_unattached(provided);
}

// Whether sub is a subtype of super through the types that sub, or a member of
// the intersection sub, lists after `is`, directly or through another listed
// type, alone or together. expr_provides (expr/reference.c) checks that a
// definition is a subtype of each type it lists, for any type arguments that
// meet its constraints, so a proof here holds for every instantiation.
static bool is_sub_through_provides(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  stops_t before = stops_now();
  ast_t* all = ast_from(sub, TK_ISECTTYPE);
  size_t checked = 1;
  bool ok = false;
  in_provides_retry = true;

  if(ast_id(sub) == TK_ISECTTYPE)
  {
    checked = ast_childcount(sub);

    // Every value of an intersection is also a value of each type that a member
    // lists, so those count as members too.
    for(ast_t* m = ast_child(sub); m != NULL; m = ast_sibling(m))
    {
      ast_append(all, m);
      append_provided_as(m, all, opt);
    }
  } else {
    append_provided_as(sub, all, opt);

    for(ast_t* p = ast_child(all); (p != NULL) && !ok; p = ast_sibling(p))
      ok = is_x_sub_x(p, super, check_cap, NULL, opt);
  }

  // The guard counts every intersection as the same definition, so it would
  // stop this check before it starts.
  if(!ok && (ast_childcount(all) > checked))
    ok = is_x_sub_x_impl(all, super, check_cap, NULL, opt);

  if(ok)
    stops_restore(before);

  in_provides_retry = false;
  ast_free_unattached(all);
  return ok;
}

// Whether a type is a class, struct, primitive or actor, and so is each type in
// its type arguments.
static bool has_only_entities(ast_t* type)
{
  if(ast_id(type) != TK_NOMINAL)
    return false;

  switch(ast_id((ast_t*)ast_data(type)))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      break;

    default:
      return false;
  }

  for(ast_t* arg = ast_child(ast_childidx(type, 2)); arg != NULL;
    arg = ast_sibling(arg))
  {
    if(!has_only_entities(arg))
      return false;
  }

  return true;
}

// How many times the types of a pair can grow before the recursion-divergence
// guard stops. The long run has no such limit. In a finite chain, a type
// argument can move from each type parameter to the next one and grow on the
// way, so types with more parameters can grow more often. The bounds of type
// parameters count too, and in some chains that end, those grow
// SUBTYPE_GROWTH_LIMIT times. So the types can grow one time more than that
// until a part stops. After that, the check mostly fails, and each step can
// take many times longer than the one before it.
static size_t growth_limit(ast_t* sub, ast_t* super)
{
  size_t limit = SUBTYPE_GROWTH_LIMIT + (stopped_a_part ? 0 : 1);
  size_t params = ast_childcount(ast_childidx(super, 2));

  if(params > limit)
    limit = params;

  if(ast_id(sub) == TK_NOMINAL)
  {
    params = ast_childcount(ast_childidx(sub, 2));
    return (params > limit) ? params : limit;
  }

  for(ast_t* child = ast_child(sub); child != NULL; child = ast_sibling(child))
  {
    if(ast_id(child) == TK_NOMINAL)
    {
      params = ast_childcount(ast_childidx(child, 2));

      if(params > limit)
        limit = params;
    }
  }

  return limit;
}

// Whether the recursion-divergence guard stops the check of (sub, super), the
// newest pair on the assumption stack.
static bool guard_stops_pair(ast_t* sub, ast_t* super)
{
  // The could_overlap call that this check is a part of has no answer any more.
  // To go on can take exponentially long, because no pair that needs another
  // call of could_overlap can be remembered.
  if(overlap_out_of_budget())
    return true;

  bool long_run = current_run == CHECK_RUN_LONG;
  size_t extra_limit = long_run ? SUBTYPE_LONG_RUN_CHECKS :
    SUBTYPE_EXTRA_CHECKS;

  // After a part without an answer, the check mostly goes on to find a part
  // that definitely fails, and that can take exponentially long.
  bool counted = stopped_a_part && (current_run != CHECK_RUN_SHORT);

  if(counted)
  {
    extra_checks++;

    if(extra_checks > extra_limit)
      needs_too_much = true;
  }

  size_t different = 0;
  size_t size = 0;
  size_t nesting = 0;
  size_t growth = type_assume_growth(TYPE_ASSUME_SUBTYPE, &different, &size,
    &nesting);

  // Even a check that has gone over a limit compares a pair that isn't inside a
  // check of the same definitions, because that can show that two unrelated
  // types definitely fail. There can be exponentially many of those too, so the
  // same count has a second limit for them.
  if(needs_too_much && (extra_checks > SUBTYPE_OTHER_CHECKS))
    return true;

  if(different < (needs_too_much ? 1 : SUBTYPE_GROWTH_LIMIT))
    return false;

  if((current_run == CHECK_RUN_SHORT) || needs_too_much)
    return true;

  if(!long_run && (growth >= growth_limit(sub, super)))
  {
    long_run_can_help = true;
    return true;
  }

  if(!counted)
    extra_checks++;

  if(extra_checks > extra_limit)
    long_run_can_help = true;

  needs_too_much = (extra_checks > extra_limit) ||
    (different > SUBTYPE_CHAIN_LIMIT) || (size > SUBTYPE_SIZE_LIMIT) ||
    ((check_depth + nesting) > SUBTYPE_DEPTH_LIMIT) ||
    (type_assume_extra_narrowed(sub, super) > SUBTYPE_NARROWED_LIMIT);
  return needs_too_much;
}

static bool is_part_sub_part(ast_t* sub, ast_t* super, check_cap_t check_cap,
  bool replaces_this, errorframe_t* errorf, pass_opt_t* opt);

// Whether `type` names a copy of a type parameter. A check of generic methods
// makes new ones at each step, so the pairs that name them would never end.
static bool names_copied_typeparam(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    return (def == NULL) || typeparam_is_temporary(def) ||
      (program_alpha_origin(def) != NULL);
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(names_copied_typeparam(child))
      return true;
  }

  return false;
}

// A finite check can start inside another one, because a pair can need an
// isolated check (see subtype_isolate_begin). From this depth on (see
// check_depth), only the other runs are left, and their limits end the check.
// The errors of a finite check don't go deeper than this either.
#define FINITE_DEPTH_LIMIT (SUBTYPE_DEPTH_LIMIT / 2)

// How much work (see subtype_work_count) a finite check can do, if it needs an
// answer. This limits the time. The number of types can be the factorial of the
// number of type parameters, and the number of pairs can be the square of that.
// Each pair has parts for each method, and each method can have large types.
#define FINITE_WORK_LIMIT 10000000

// How many nodes the types in the table of a finite check can have together.
// Each one takes about a kilobyte, so this limits the memory. The copies of the
// type parameters of generic methods count too (see finite_nodes).
#define FINITE_NODES_LIMIT 1000000

// How many nodes of a copied type parameter take as much memory as one node of
// the table.
#define COPIED_NODES_PER_NODE 4

// A finite check gives up if it gets to a type that has over this many nodes
// more than the two types that it started with have together. Types that grow
// at each step, but not forever, can get this large if a step makes copies of a
// type argument. This limit also makes a check end if types_growth is wrong
// about its types.
#define FINITE_GROWTH_LIMIT 5000

// The same as FINITE_WORK_LIMIT for a check that is only for the errors, and
// for the pairs that a check looks at after it has an answer, to find the
// reasons. The check that writes the errors has no limit on its work.
#define FINITE_ERROR_WORK_LIMIT 1000000

static __pony_thread_local finite_limits_t finite_limits =
  {FINITE_WORK_LIMIT, FINITE_NODES_LIMIT};

finite_limits_t subtype_set_finite_limits(finite_limits_t limits)
{
  finite_limits_t old = finite_limits;
  finite_limits = limits;
  return old;
}

static bool finite_part_fits(ast_t* sub, ast_t* super, uint32_t context,
  errorframe_t* errorf, pass_opt_t* opt);

// In a finite check, the checks after this can't use an assumption, until the
// caller restores non_monotone_floor to the result. This is for a check after
// which a pair can fail because the answer is yes. If that yes came from a
// wrong assumption, the finite check would have a wrong answer, because a pair
// that failed doesn't get another check. A check that needs an assumption
// stops.
static size_t finite_floor_begin(void)
{
  size_t saved = non_monotone_floor;

  if(finite_check != NULL)
    non_monotone_floor = type_assume_depth(TYPE_ASSUME_SUBTYPE);

  return saved;
}

// Ends the finite check in progress, if there is one, without an answer. While
// it adds its errors, this does nothing.
static void finite_give_up(void)
{
  if((finite_check != NULL) && (finite_check->explain == NULL))
    finite_check->gave_up = true;
}

// Use the table of the finite check for a part of the pair that it is checking.
// Returns false if the table has no result for the part, and then the caller
// has to check it. Otherwise sets `*ok` to whether the part holds, which can be
// an assumption. After the finite check gave up, `*ok` means nothing.
static PONY_NOINLINE bool finite_check_part(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* ok, errorframe_t* errorf, pass_opt_t* opt)
{
  // The table's results are assumptions from outside the non-monotone check, or
  // from outside a check that can't use them (see finite_floor_begin).
  if(non_monotone_floor > 0)
    return false;

  if(finite_check->gave_up)
  {
    *ok = false;
    return true;
  }

  if(names_copied_typeparam(sub) || names_copied_typeparam(super))
    return false;

  if((type_assume_size(sub) > finite_check->type_limit) ||
    (type_assume_size(super) > finite_check->type_limit))
  {
    // To check it here would go on with types that are larger still. A part
    // without a result counts as if it held for the errors.
    *ok = finite_check->explain != NULL;
    finite_check->gave_up = finite_check->explain == NULL;
    return true;
  }

  // A result in the table doesn't say which capabilities don't fit. So compare
  // the capabilities first, as for an assumption about the structure.
  if(is_capless_assumption(sub, super) &&
    !is_sub_cap_and_eph(sub, super, check_cap, errorf, opt))
  {
    *ok = false;
    return true;
  }

  pair_table_t* pairs = finite_check->pairs;
  uint32_t context = get_cache_mode(check_cap);

  if(finite_check->explain != NULL)
  {
    *ok = finite_part_fits(sub, super, context, errorf, opt);
  } else {
    size_t pair = pair_table_add(pairs, sub, super, context);
    *ok = pair_table_holds(pairs, pair);

    if(*ok)
      pair_table_rely(pairs, finite_check->pair, pair);
  }

  if(*ok)
    subtype_cache_min_match_idx_set(0);

  return true;
}

// One run of a check that the caller asked for, or of one pair of a finite
// check.
static bool run_check(ast_t* sub, ast_t* super, check_cap_t check_cap,
  check_run_t run, errorframe_t* errorf, pass_opt_t* opt)
{
  current_run = run;
  needs_too_much = false;
  extra_checks = 0;
  second_comparisons = 0;
  stopped_a_part = false;
  run_parts = 0;
  subtype_cache_clear();
  bool ok = is_part_sub_part(sub, super, check_cap, false, errorf, opt);
  current_run = CHECK_RUN_FIRST;
  return ok;
}

// The long run of a check (see run_whole_check), if it can help. `before` is
// from before the check. Returns whether there's an answer, and sets `*ok` to
// it. Otherwise, the stops and unshown_count are as they were.
static PONY_NOINLINE bool run_long_check(ast_t* sub, ast_t* super,
  check_cap_t check_cap, type_growth_t growth, stops_t before, bool* ok,
  pass_opt_t* opt)
{
  if(!long_run_can_help || (work_end != SIZE_MAX) ||
    (growth == TYPE_GROWTH_FOREVER))
    return false;

  stops_t after = stops_now();
  size_t unshown = unshown_count;
  guard_typeargs_limit_t none = {0, 0};
  guard_typeargs_limit_t typeargs = guard_typeargs_limit_swap(none);
  stops_restore(before);
  bool fits = run_check(sub, super, check_cap, CHECK_RUN_LONG, NULL, opt);
  guard_typeargs_limit_swap(typeargs);

  if(!fits && search_stopped_since(before))
  {
    stops_restore(after);
    unshown_count = unshown;
    return false;
  }

  *ok = fits;
  return true;
}

// Check one pair of the table of a finite check, check->pair. `sub` and `super`
// are its types. If the pair fails without a definite no, or after a check in
// it that set check->outside_stopped, the finite check gives up, unless
// check->explain is set.
static PONY_NOINLINE bool finite_check_pair(finite_check_t* check,
  ast_t* sub, ast_t* super, uint32_t context, errorframe_t* errorf,
  pass_opt_t* opt)
{
  subtype_isolated_state_t saved = subtype_isolate_begin();

  // There can be thousands of pairs with types of their own, so the unfolds of
  // one pair don't stay for the next.
  unfolds_t outer_unfolds = check_unfolds;
  check_unfolds = (unfolds_t){NULL, NULL};

  finite_check = check;
  counting_work = true;

  // After the work runs out, the result of a check means nothing, so it can't
  // be a reason in an error. So a check that adds errors has no limit here. The
  // pairs that finite_check_more checks for it do.
  if(check->explain == NULL)
    work_end = check->work_end;

  check->outside_stopped = false;
  top_level_active = true;
  set_cache_mode((uint8_t)context);
  check_cap_t check_cap = (check_cap_t)(context & CACHE_MODE_CHECK_CAP);
  pony_assert(get_cache_mode(check_cap) == context);

  stops_t before = stops_now();
  bool ok = run_check(sub, super, check_cap, CHECK_RUN_LONG, errorf, opt);

  if(!ok && (check->explain == NULL) &&
    (stopped_since(before) || check->outside_stopped))
    check->gave_up = true;

  check_unfolds_replace(outer_unfolds);

  // The work of a pair counts for the finite check.
  size_t work = work_count;
  subtype_isolate_end(saved);
  work_count = work;
  return ok;
}

// Check a pair with the types that the table has for it, without errors.
static bool finite_check_stored(finite_check_t* check, size_t pair,
  pass_opt_t* opt)
{
  ast_t* sub;
  ast_t* super;
  uint32_t context;
  pair_table_get(check->pairs, pair, &sub, &super, &context);
  check->pair = pair;
  return finite_check_pair(check, sub, super, context, NULL, opt);
}

// The work count after `work` more.
static size_t work_end_after(size_t work)
{
  return (work < (SIZE_MAX - work_count)) ? (work_count + work) : SIZE_MAX;
}

// The nodes that count for FINITE_NODES_LIMIT.
static size_t finite_nodes(const finite_check_t* check)
{
  return pair_table_node_count(check->pairs) +
    (check->copied_nodes / COPIED_NODES_PER_NODE);
}

// Whether a finite check has to end, whatever it has found out.
static bool finite_has_to_stop(const finite_check_t* check)
{
  return check->gave_up || (work_count >= check->work_end) ||
    (finite_nodes(check) > finite_limits.nodes);
}

// Go on with a finite check that has an answer, to find the reasons for the
// errors. If `only` is SIZE_MAX, this checks the pairs that need a check, until
// it gets to a limit. Otherwise it checks only the pair `only`. The pair that
// the check started with doesn't get another check. It counts as if it held, so
// a pair that fails has a reason of its own.
static PONY_NOINLINE void finite_check_more(finite_check_t* check, size_t only,
  pass_opt_t* opt)
{
  finite_explain_t* explain = check->explain;
  size_t user = check->pair;
  size_t pair = only;
  check->explain = NULL;

  while(!explain->stopped &&
    ((only != SIZE_MAX) || pair_table_next(check->pairs, &pair)))
  {
    if((pair != FINITE_ROOT) && pair_table_holds(check->pairs, pair) &&
      !finite_check_stored(check, pair, opt) && !check->gave_up)
      pair_table_fail(check->pairs, pair);

    explain->stopped = finite_has_to_stop(check);

    if(only != SIZE_MAX)
      break;
  }

  check->gave_up = false;
  check->explain = explain;
  check->pair = user;
}

// Say in `errorf` that a pair of the table failed, with the reasons or in one
// line. `sub` and `super` are its types as the check got to them now, so the
// error shows where they are.
//
// There can be thousands of failed pairs, so most get one line. Each failed
// pair that the caller's own types need gets its reasons. For any other pair,
// only the first failed pair that it needs does. No pair gets its reasons
// twice.
static PONY_NOINLINE void finite_check_explain(size_t pair, ast_t* sub,
  ast_t* super, uint32_t context, errorframe_t* errorf, pass_opt_t* opt)
{
  finite_check_t* check = finite_check;
  finite_explain_t* explain = check->explain;

  if(explain->next && (check_depth < FINITE_DEPTH_LIMIT) &&
    pair_table_mark(check->pairs, pair))
  {
    size_t user = check->pair;
    size_t no_before = explain->no_before;
    explain->no_before = pair_table_fail_order(check->pairs, pair);
    check->pair = pair;
    bool ok = finite_check_pair(check, sub, super, context, errorf, opt);
    check->pair = user;
    explain->no_before = no_before;
    explain->next = user == FINITE_ROOT;

    if(!ok)
      return;
  }

  ast_error_frame(errorf, sub, "%s is not a subtype of %s",
    ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
}

// Whether a part of the pair whose reasons are being added holds. If not, this
// adds the part to `errorf`, unless that's NULL. If the table doesn't have the
// part, this adds it and checks it. A part that still has no result counts as
// if it held, so the errors don't name it.
static PONY_NOINLINE bool finite_part_fits(ast_t* sub, ast_t* super,
  uint32_t context, errorframe_t* errorf, pass_opt_t* opt)
{
  finite_check_t* check = finite_check;
  size_t pair = pair_table_find(check->pairs, sub, super, context);
  bool ok;

  if(check->pair == FINITE_ROOT)
  {
    // The check stopped at the first part that failed.
    if(pair == SIZE_MAX)
      pair = pair_table_add(check->pairs, sub, super, context);

    finite_check_more(check, SIZE_MAX, opt);
    ok = pair_table_holds(check->pairs, pair);
  } else if(pair == SIZE_MAX) {
    // This is after the first part that failed, or the check had a quick answer
    // for it. In the second case, one check of the part shows that it fails.
    pair = pair_table_add(check->pairs, sub, super, context);
    finite_check_more(check, pair, opt);
    ok = pair_table_holds(check->pairs, pair);
  } else {
    // check->pair failed because of pairs that failed before it. If the errors
    // used later ones as reasons, the reasons could go in a circle.
    ok = pair_table_fail_order(check->pairs, pair) >=
      check->explain->no_before;
  }

  if(!ok && (errorf != NULL))
    finite_check_explain(pair, sub, super, context, errorf, opt);

  return ok;
}

// Check two types that can't grow forever. If there's no answer, the stops and
// unshown_count are as they were. `before` is from before the check. If the
// types don't match, this adds the reasons to `errorf`, unless that's NULL.
//
// The other runs go down into a pair before they go on to the next one. How
// deep that gets, and how much work it repeats, depends on the order of the
// methods, so whether they get to a limit does too. This check has a table of
// pairs. It assumes that each pair in it holds, and checks them one at a time,
// so a long chain of pairs doesn't make it go deeper. When a pair fails, only
// the pairs that relied on it have to be checked again.
//
// There's a finite number of pairs. No type grows without end, because of
// types_growth and of FINITE_GROWTH_LIMIT, and no pair names the copies
// of type parameters that checks make at each step. What can't go in the table
// is checked inside the pair that needs it.
//
// The check ends without an answer in these cases:
// - The check of a pair fails without a definite no, or after another part of
//   the compiler started a check in it that stopped (see outside_check_begin).
//   The pairs after it can take as long again.
// - It can't tell whether a type parameter needs a concrete type argument (see
//   constraint_guarantees_concrete).
// - It has done `max_work` work (see subtype_work_count).
// - It gets to a type that is too large (see FINITE_GROWTH_LIMIT).
// - Its types have more than FINITE_NODES_LIMIT nodes (see finite_nodes).
// The order of the methods can decide whether the check gets to one of these.
//
// This doesn't check types that can get to an iftype guard. To compare methods
// with guards, a check looks for type arguments and tries many of them, and it
// needs the other limits for that.
static PONY_NOINLINE finite_answer_t run_finite_check(ast_t* sub, ast_t* super,
  check_cap_t check_cap, type_growth_t growth, size_t max_work,
  stops_t before, errorframe_t* errorf, pass_opt_t* opt)
{
  if(short_checks || !finite_allowed ||
    (check_depth >= FINITE_DEPTH_LIMIT) || (growth != TYPE_GROWTH_FINITE))
    return FINITE_NO_ANSWER;

  finite_check_t check;
  memset(&check, 0, sizeof(finite_check_t));
  check.pairs = pair_table_new();
  check.work_end = work_end_after(max_work);
  copied_params_init(&check.copied_params, 8);
  check.type_limit = FINITE_GROWTH_LIMIT + type_assume_size(sub) +
    type_assume_size(super);
  uint32_t context = get_cache_mode(check_cap);
  size_t pair = pair_table_add(check.pairs, sub, super, context);
  pony_assert(pair == FINITE_ROOT);
  finite_answer_t answer = FINITE_YES;

  while((answer == FINITE_YES) && pair_table_next(check.pairs, &pair))
  {
    bool ok = finite_check_stored(&check, pair, opt);

    if(finite_has_to_stop(&check))
      answer = FINITE_NO_ANSWER;
    else if(!ok && (pair == FINITE_ROOT))
      answer = FINITE_NO;
    else if(!ok)
      pair_table_fail(check.pairs, pair);
  }

  if((answer == FINITE_NO) && (errorf != NULL))
  {
    finite_explain_t explain = {SIZE_MAX, true, false};
    check.explain = &explain;
    check.work_end = work_end_after(FINITE_ERROR_WORK_LIMIT);
    check.pair = FINITE_ROOT;
    methods_looked_at = 0;
    finite_check_pair(&check, sub, super, context, errorf, opt);
  }

  pair_table_free(check.pairs);
  copied_params_destroy(&check.copied_params);

  if(answer != FINITE_NO_ANSWER)
  {
    finite_answers++;
    stops_restore(before);
  }

  return answer;
}

static bool kept_usable(const subtype_kept_t* kept)
{
  return kept->ok || kept->sound || !sound_refutation;
}

// Add to `errorf` the reasons why a check failed. `run` is the run to repeat,
// and `before` is from before the check. `answered` is whether the check has an
// answer, and `tried_finite` whether it tried to get one from a finite check.
// The stops are the same after this.
static PONY_NOINLINE void run_for_errors(ast_t* sub, ast_t* super,
  check_cap_t check_cap, check_run_t run, bool answered, bool tried_finite,
  stops_t before, errorframe_t* errorf, pass_opt_t* opt)
{
  // Each run adds to `errorf` itself, because some notes are added only if the
  // error doesn't have them yet.
  errorframe_t* added = errorframe_end(errorf);
  stops_t after = stops_now();
  stops_restore(before);
  methods_looked_at = 0;
  run_check(sub, super, check_cap, run, errorf, opt);

  // With errors, a run goes on after the part that fails. So it can stop at a
  // limit even if the check has an answer, and then the errors say that a part
  // that holds might not. If a finite check had no answer before, it has none
  // here, because this one has a lower limit.
  if(answered && stopped_a_part && !tried_finite)
  {
    errorframe_t first_run = *added;
    *added = NULL;

    if(run_finite_check(sub, super, check_cap, types_growth(sub, super),
      FINITE_ERROR_WORK_LIMIT, before, errorf, opt) == FINITE_NO)
      errorframe_discard(&first_run);
    else
      errorframe_append(errorf, &first_run);
  }

  stops_restore(after);
}

static PONY_NOINLINE bool run_whole_check(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt);

// Adds a reference for each type parameter in `type` that a literal's type has
// for the `this` of a method around it to `refs`, which has one for each
// already found.
static void add_enclosing_this_refs(ast_t* type, astlist_t** refs)
{
  if(ast_is_enclosing_this(type))
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(type));

    for(astlist_t* r = *refs; r != NULL; r = astlist_next(r))
    {
      if(typeparam_root((ast_t*)ast_data(astlist_data(r))) == root)
        return;
    }

    *refs = astlist_append(*refs, type);
    return;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    add_enclosing_this_refs(child, refs);
}

// Whether a check only fails because one `this` can be a ref: it holds if that
// `this` is a val and if it's a box, and not if it's a ref. `this_ref` is a
// reference to the type parameter for that `this`, or NULL for the `this` that
// `is_enclosing` selects.
static bool fails_only_for_ref(ast_t* sub, ast_t* super, check_cap_t check_cap,
  ast_t* this_ref, bool is_enclosing, pass_opt_t* opt)
{
  static const token_id caps[] = {TK_VAL, TK_BOX, TK_REF};
  stops_t before = stops_now();
  size_t unshown = unshown_count;
  bool only_ref = true;

  for(size_t i = 0; only_ref && (i < (sizeof(caps) / sizeof(token_id))); i++)
  {
    stops_restore(before);
    subtype_temp_typeparam_enter();
    ast_t* store = ast_from(sub, TK_TYPEPARAMS);
    ast_t* r_sub;
    ast_t* r_super;

    if(this_ref != NULL)
    {
      ast_t* with = ast_from(sub, caps[i]);
      r_sub = viewpoint_replace_enclosing_this(sub, this_ref, with, opt);
      r_super = viewpoint_replace_enclosing_this(super, this_ref, with, opt);
      ast_free_unattached(with);
    } else {
      r_sub = with_this_cap(sub, caps[i], is_enclosing, store, opt);
      r_super = with_this_cap(super, caps[i], is_enclosing, store, opt);
    }

    bool ok = run_whole_check(r_sub, r_super, check_cap, NULL, opt);
    only_ref = (caps[i] == TK_REF) ? (!ok && !stopped_since(before)) : ok;
    subtype_temp_typeparam_leave();
    ast_free_unattached(r_sub);
    ast_free_unattached(r_super);
    ast_free_unattached(store);
  }

  stops_restore(before);
  unshown_count = unshown;
  return only_ref;
}

// The work (see subtype_work_count) that can go into finding out whether an
// error gets the note of explain_ref_this. Without an answer, it gets none.
#define REF_NOTE_WORK_LIMIT 10000

// Adds a note if a check only fails because the `this` of a `fun box` method,
// or of one around a literal, can be a ref. For a literal, that `this` has to
// be in the types themselves. One that is only in the constraint of a type
// parameter doesn't count.
static void explain_ref_this(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(super == NULL)
    return;

  astlist_t* refs = NULL;
  add_enclosing_this_refs(super, &refs);
  bool in_super = (refs != NULL) || depends_on_this(super);
  add_enclosing_this_refs(sub, &refs);
  subtype_work_limit_t outer = subtype_limit_work(REF_NOTE_WORK_LIMIT);
  bool explains = false;

  for(int i = 0; !explains && (i < 2); i++)
  {
    bool is_enclosing = (i == 1);
    explains = (depends_on_this_binding(super, is_enclosing) ||
      depends_on_this_binding(sub, is_enclosing)) &&
      fails_only_for_ref(sub, super, check_cap, NULL, is_enclosing, opt);
  }

  for(astlist_t* r = refs; !explains && (r != NULL); r = astlist_next(r))
    explains = fails_only_for_ref(sub, super, check_cap, astlist_data(r),
      false, opt);

  if(!subtype_unlimit_work(outer) && explains)
    viewpoint_ref_receiver_note(errorf, in_super ? super : sub);

  astlist_free(refs);
}

// Check two types, not as a part of another check. The first run can stop
// without an answer. Then the check goes on with the runs below, in this order,
// until one has an answer.
//
// The finite check (see run_finite_check) is for types that can't grow forever
// and can't get to an iftype guard, if a limit stopped the first run. It comes
// before the other two, because those can take exponentially long for types
// with many unions.
//
// In the short run, the guard stops each pair that is inside
// SUBTYPE_GROWTH_LIMIT others, whether the types grow or not. That can still
// give an answer. The first run can go past a pair that is a subtype through
// its provides list, and stop further on. It can also go over a limit, or get
// to an iftype guard that the short run stops before. The short run ends at the
// first part that fails, because going on takes exponentially long for some
// types.
//
// The long run is for types that grow often but not forever, and for checks
// that go through many types. It is the first run again, with a higher limit on
// the checks and none on the growth. A check has it only if one of those two
// limits stopped its first run. The first run keeps its lower limits. With
// higher ones, a part without an answer could use up the checks before the
// check gets to a part that definitely fails.
//
// Types that might grow forever have no long run. It would go up to its limits
// for each of them, and a part that grows forever would use up the limit on the
// checks, so the answer would depend on the order of the methods. That can
// still happen in each run with a part that is too deep.
//
// A check with a limit on its work (see subtype_limit_work) has no finite check
// and no long run, because those can take a lot more work than the others.
//
// The errors come from the finite check if it found a definite no. Otherwise
// they come from a run of their own, which repeats the one that gave the
// answer, or the short run if there's no answer. If the run for the errors
// stops at a limit although the check has an answer, a finite check can make
// the errors (see run_for_errors). The runs that don't report errors can use
// everything that they have already found out.
static PONY_NOINLINE bool run_whole_check(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  bool can_keep = subtype_kept_active() && (errorf == NULL) &&
    (check_depth == 0) && (super != NULL) && !type_join_is_running();
  int tag = (get_cache_mode(check_cap) & ~CACHE_MODE_SOUND_REFUTATION) |
    (short_checks ? KEPT_TAG_SHORT : 0);
  int long_run_tag = tag | ((work_end != SIZE_MAX) ? KEPT_TAG_LIMITED :
    (finite_allowed ? KEPT_TAG_UNLIMITED : KEPT_TAG_NOT_FINITE));

  subtype_kept_t kept = {false, false, false, false, false};

  if(can_keep && subtype_kept_has_defs(sub, super) &&
    !type_mentions_temp_typeparam(sub) &&
    !type_mentions_temp_typeparam(super) &&
    ((subtype_kept_get(sub, super, tag, &kept) && kept_usable(&kept)) ||
      (subtype_kept_get(sub, super, long_run_tag, &kept) &&
        kept_usable(&kept))))
  {
    if(kept.expansive)
      subtype_record_expansive_stop();

    if(kept.other)
    {
      // It isn't kept whether a proof was missing or a check stopped.
      unshown_count++;
      subtype_record_guard_stop();
    }
    else if(sound_refutation && kept.refutation)
    {
      subtype_record_refutation_stop();
    }

    return kept.ok;
  }

  stops_t before = stops_now();
  top_level_active = true;
  check_temp_depth = temp_typeparam_depth;
  check_unfold_users++;
  long_run_can_help = false;
  check_run_t run = short_checks ? CHECK_RUN_SHORT : CHECK_RUN_FIRST;
  bool ok = run_check(sub, super, check_cap, run, NULL, opt);
  size_t parts = run_parts;
  // Whether one of the limits in guard_stops_pair stopped the first run.
  bool at_limit = long_run_can_help || needs_too_much;
  bool answered = ok || short_checks || !search_stopped_since(before);
  // A finite check can take long, with or without an answer. So the answer of
  // this check is worth keeping then, even if the other runs are short.
  bool try_finite = !answered && at_limit;
  finite_answer_t finite = FINITE_NO_ANSWER;
  type_growth_t growth = TYPE_GROWTH_FOREVER;

  if(try_finite)
  {
    growth = types_growth(sub, super);
    finite = run_finite_check(sub, super, check_cap, growth,
      finite_limits.work, before, errorf, opt);
  }

  if(finite != FINITE_NO_ANSWER)
  {
    answered = true;
    ok = finite == FINITE_YES;
  }

  if(!answered)
  {
    stops_restore(before);
    run = CHECK_RUN_SHORT;
    ok = run_check(sub, super, check_cap, run, NULL, opt);
    answered = ok || !search_stopped_since(before);

    if(!answered && run_long_check(sub, super, check_cap, growth, before, &ok,
      opt))
    {
      run = CHECK_RUN_LONG;
      answered = true;
    }

    parts += run_parts;
  }

  if(!ok && (finite == FINITE_NO_ANSWER) && (errorf != NULL))
    run_for_errors(sub, super, check_cap, run, answered, try_finite, before,
      errorf, opt);

  if(can_keep && !subtype_work_spent() &&
    (try_finite || subtype_kept_wants(parts)) &&
    !type_mentions_temp_typeparam(sub) && !type_mentions_temp_typeparam(super))
  {
    kept.ok = ok;
    kept.expansive = !ok && (expansive_guard_stops != before.expansive);
    kept.other = !ok && (search_guard_stops != before.search);
    kept.refutation = !ok && !kept.expansive && !kept.other &&
      (non_monotone_guard_stops != before.non_monotone);
    kept.sound = sound_refutation;
    subtype_kept_add(sub, super, at_limit ? long_run_tag : tag, kept);
  }

  check_unfolds_done();
  top_level_active = false;

  if(!ok && (errorf != NULL) && !stopped_since(before))
    explain_ref_this(sub, super, check_cap, errorf, opt);

  return ok;
}

// Check two types, as a part of the check in progress if there is one.
//
// `replaces_this` is for a part of a check: whether the two types are the
// newest pair on the assumption stack with a capability in place of `this`. The
// guard doesn't count that as another step.
static bool check_x_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  bool replaces_this, errorframe_t* errorf, pass_opt_t* opt)
{
  if(!top_level_active)
    return run_whole_check(sub, super, check_cap, errorf, opt);

  check_depth++;
  run_parts++;
  bool ok = is_part_sub_part(sub, super, check_cap, replaces_this, errorf,
    opt);
  check_depth--;
  return ok;
}

// Find the narrowings that `type` names, itself or in the constraints of the
// type parameters that it names. Returns an `or` guard that makes one of them,
// or NULL. Adds the iftypes that make them to `iftypes`, if that isn't NULL.
// `seen` has the type parameters found so far.
static ast_t* find_narrowings(ast_t* type, astlist_t** seen,
  astlist_t** iftypes)
{
  ast_t* guard = NULL;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(astlist_find(*seen, def) == NULL)
    {
      *seen = astlist_push(*seen, def);

      for(ast_t* origin = typeparam_origin(def); origin != NULL;
        origin = typeparam_origin(def))
      {
        // A temporary clause can have no parent.
        ast_t* parent = ast_parent(origin);

        if(ast_id(origin) != TK_IFTYPEGUARD)
        {
          if((iftypes != NULL) && (astlist_find(*iftypes, origin) == NULL))
            *iftypes = astlist_push(*iftypes, origin);
        } else if((guard == NULL) && (parent != NULL) &&
          (ast_id(parent) == TK_IFTYPEGUARD_OR)) {
          guard = parent;
        }

        def = typeparam_parent(def);
      }

      ast_t* in_constraint = find_narrowings(
        ast_childidx((ast_t*)ast_data(type), 1), seen, iftypes);

      if(guard == NULL)
        guard = in_constraint;
    }

    return guard;
  }

  // In a named type or an alias, only the type arguments can name a type
  // parameter. This runs for many checks, so skip the other children.
  ast_t* types = type;

  if(ast_id(type) == TK_NOMINAL)
    types = ast_childidx(type, 2);
  else if(ast_id(type) == TK_TYPEALIASREF)
    types = ast_childidx(type, 1);

  for(ast_t* child = ast_child(types); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* in_child = find_narrowings(child, seen, iftypes);

    if(guard == NULL)
      guard = in_child;
  }

  return guard;
}

// find_narrowings for two types.
static ast_t* find_or_guard(ast_t* a, ast_t* b, astlist_t** iftypes)
{
  astlist_t* seen = NULL;
  ast_t* guard = find_narrowings(a, &seen, iftypes);
  ast_t* in_b = find_narrowings(b, &seen, iftypes);
  astlist_free(seen);
  return (guard != NULL) ? guard : in_b;
}

// Whether `sub` is a subtype of `super` under each clause of `guard`, an `or`
// guard. The guard's narrowing has a union of the right sides, but a type
// argument meets one of the clauses. With two classes and `A <: C or A <: D`,
// an Array[A] is an Array[C] or an Array[D], and it's never an Array[(C | D)].
// A clause that guard_clause_never_holds rules out doesn't count: with `A: C`,
// or in `iftype A <: C`, the clause `A <: D` can't hold. If that rules out
// every clause, the result is false, as it is for a guard with one clause that
// can't hold. `iftypes` has the iftypes whose narrowings the types name. If the
// result is false, `*failed` is a clause for which the check fails.
static bool is_x_sub_x_for_each_clause(ast_t* guard, astlist_t* iftypes,
  ast_t* sub, ast_t* super, check_cap_t check_cap, ast_t** failed,
  pass_opt_t* opt)
{
  bool any_ok = false;

  for(ast_t* clause = ast_child(guard); clause != NULL;
    clause = ast_sibling(clause))
  {
    subtype_temp_typeparam_enter();
    bool saved_sr = sound_refutation;
    sound_refutation = false;
    guard_bounds_t* bounds = guard_clause_bounds(clause, iftypes, opt);
    sound_refutation = saved_sr;
    ast_t* c_sub = ast_dup(sub);
    ast_t* c_super = ast_dup(super);
    guard_bounds_apply(bounds, c_sub);
    guard_bounds_apply(bounds, c_super);
    guard_bounds_apply_dependent(bounds, c_sub, true);
    guard_bounds_apply_dependent(bounds, c_super, true);

    // If the types still lead to the guard's narrowing, the check would come
    // back here without end.
    bool ok = find_or_guard(c_sub, c_super, NULL) != guard;

    if(ok)
      ok = is_x_sub_x(c_sub, c_super, check_cap, NULL, opt);

    subtype_temp_typeparam_leave();
    ast_free_unattached(c_sub);
    ast_free_unattached(c_super);
    guard_bounds_free(bounds);

    if(ok)
    {
      any_ok = true;
      continue;
    }

    *failed = clause;
    sound_refutation = false;
    bool never = guard_clause_never_holds(clause, iftypes, opt);
    sound_refutation = saved_sr;

    if(!never)
      return false;
  }

  return any_ok;
}

// run_whole_check for two types that can name the narrowing of an `or` guard.
static PONY_NOINLINE bool run_whole_check_with_guards(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  astlist_t* iftypes = NULL;
  ast_t* guard = NULL;

  // Without an `or` guard, one check gives both the answer and the error.
  if(errorf != NULL)
  {
    guard = find_or_guard(sub, super, &iftypes);

    if(guard == NULL)
    {
      astlist_free(iftypes);
      return check_x_sub_x(sub, super, check_cap, false, errorf, opt);
    }
  }

  stops_t before = stops_now();
  bool ok = check_x_sub_x(sub, super, check_cap, false, NULL, opt);

  if(!ok && (guard == NULL))
    guard = find_or_guard(sub, super, &iftypes);

  if(!ok && (guard != NULL))
  {
    stops_t after = stops_now();
    stops_restore(before);
    ast_t* failed = NULL;
    ok = is_x_sub_x_for_each_clause(guard, iftypes, sub, super, check_cap,
      &failed, opt);

    if(!ok && (errorf != NULL))
    {
      check_x_sub_x(sub, super, check_cap, false, errorf, opt);
      AST_GET_CHILDREN(failed, left, right);
      ast_error_frame(errorf, failed, "%s has to be a subtype of %s for each "
        "side of the guard's 'or', and the compiler can't show that where %s "
        "is a subtype of %s",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
        ast_print_type(left, opt->strtab),
        ast_print_type(right, opt->strtab));
    }

    // It doesn't matter that a check stopped if the answer is yes. When
    // is_x_sub_x_for_each_clause itself stopped on !ok, preserve those stops
    // instead of restoring `after` (which may have had no stops).
    if(ok)
      stops_restore(before);
    else
      stops_merge_disjunction(before, after);
  }

  astlist_free(iftypes);
  return ok;
}

// The recursive alias that `type` names, or NULL. An alias that is only another
// name for an alias, such as `type Other is Tree`, counts as that one, also if
// it's recursive because `Tree` names it. The caller frees the result if it
// isn't `type`.
static ast_t* named_recursive_alias(ast_t* type, pass_opt_t* opt)
{
  ast_t* alias = type;

  while(ast_id(alias) == TK_TYPEALIASREF)
  {
    AST_GET_CHILDREN(alias, id, typeargs, cap, eph);
    ast_t* def = (ast_t*)ast_data(alias);
    ast_t* body = ast_child(ast_childidx(def, 3));

    if((ast_id(body) != TK_TYPEALIASREF) || (ast_id(cap) != TK_NONE) ||
      (ast_id(eph) != TK_NONE))
      break;

    ast_t* next = reify(body, ast_childidx(def, 1), typeargs, opt, true);

    if(alias != type)
      ast_free_unattached(alias);

    alias = next;
  }

  if((ast_id(alias) == TK_TYPEALIASREF) &&
    typealias_is_recursive((ast_t*)ast_data(alias)))
    return alias;

  if(alias != type)
    ast_free_unattached(alias);

  return NULL;
}

// A pair of recursive aliases whose type arguments are being compared.
typedef struct alias_args_pair_t
{
  ast_t* sub;
  ast_t* super;
  struct alias_args_pair_t* outer;
} alias_args_pair_t;

static __pony_thread_local alias_args_pair_t* alias_args_pairs = NULL;

// is_same_recursive_alias for two references that aren't written the same.
static bool has_equivalent_typeargs(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  // The type arguments can lead back to the pair, and then this can't show that
  // they are equivalent.
  for(alias_args_pair_t* p = alias_args_pairs; p != NULL; p = p->outer)
  {
    if(type_assume_same(p->sub, sub, false) &&
      type_assume_same(p->super, super, false))
      return false;
  }

  if((ast_id(ast_childidx(sub, 2)) != ast_id(ast_childidx(super, 2))) ||
    (ast_id(ast_childidx(sub, 3)) != ast_id(ast_childidx(super, 3))) ||
    !guard_same_constructable(sub, super))
    return false;

  alias_args_pair_t pair = {sub, super, alias_args_pairs};
  alias_args_pairs = &pair;
  subtype_non_monotone_state_t saved = subtype_non_monotone_begin();

  // A `^` in a type argument can select another specialization.
  bool saved_ignore = set_ignore_eph(false);
  stops_t before = stops_now();
  bool same = true;

  for(ast_t* a = ast_child(ast_childidx(sub, 1)),
    *b = ast_child(ast_childidx(super, 1)); same && (a != NULL) && (b != NULL);
    a = ast_sibling(a), b = ast_sibling(b))
    same = is_x_eq_x(a, b, CHECK_CAP_EQ, NULL, opt);

  stops_restore(before);
  set_ignore_eph(saved_ignore);
  subtype_non_monotone_end(saved);
  alias_args_pairs = pair.outer;
  return same;
}

// Whether `sub` and `super` name the same recursive alias. Then `sub` is a
// subtype of `super`, whatever is in the alias. With `compare_args`, the type
// arguments can also be different types that are equivalent.
static bool is_same_recursive_alias(ast_t* sub, ast_t* super,
  bool compare_args, pass_opt_t* opt)
{
  ast_t* a = named_recursive_alias(sub, opt);
  ast_t* b = (a != NULL) ? named_recursive_alias(super, opt) : NULL;
  bool same = (b != NULL) && (ast_data(a) == ast_data(b)) &&
    (type_assume_same(a, b, true) ||
    (compare_args && has_equivalent_typeargs(a, b, opt)));

  if(a != sub)
    ast_free_unattached(a);

  if(b != super)
    ast_free_unattached(b);

  return same;
}

// is_same_recursive_alias for `super`, or for a member of it if it's a union. A
// union that is only written with other members next to the alias still has all
// that is in the alias.
static bool has_same_recursive_alias(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  if(ast_id(super) != TK_UNIONTYPE)
    return is_same_recursive_alias(sub, super, true, opt);

  for(ast_t* m = ast_child(super); m != NULL; m = ast_sibling(m))
  {
    if(has_same_recursive_alias(sub, m, opt))
      return true;
  }

  return false;
}

// Set while fails_with_any_join compares parts of two types. Such a check that
// gets to another pair without an answer stops there. Otherwise, the number of
// checks would grow exponentially with the number of tuples.
static __pony_thread_local bool finding_definite_no = false;

static bool surely_not_sub(ast_t* sub, ast_t* super, check_cap_t check_cap,
  pass_opt_t* opt)
{
  stops_t before = stops_now();
  bool fails = !is_x_sub_x(sub, super, check_cap, NULL, opt) &&
    !stopped_since(before);
  stops_restore(before);
  return fails;
}

// Whether the tuple `sub` can't be a subtype of the tuple `super`, because one
// element surely doesn't fit.
static bool tuple_surely_not_sub(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  if(ast_childcount(sub) != ast_childcount(super))
    return true;

  // Two classes are quicker to compare than two interfaces.
  for(int interfaces = 0; interfaces <= 1; interfaces++)
  {
    for(ast_t* a = ast_child(sub), *b = ast_child(super); a != NULL;
      a = ast_sibling(a), b = ast_sibling(b))
    {
      bool quick = has_only_entities(a) && has_only_entities(b);

      if((quick != (interfaces == 1)) && surely_not_sub(a, b, check_cap, opt))
        return true;
    }
  }

  return false;
}

// Whether `sub` can't be a subtype of `super`, whatever becomes of the tuples
// in them: a member of `sub` doesn't fit `super`. A tuple doesn't fit if there
// is no member that each of its elements can fit. A join of equivalent tuples
// makes no difference for that.
static bool fails_with_any_join(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  // If it's the same union, each member has one that it can fit.
  if(finding_definite_no || type_join_is_of_both(sub, super))
    return false;

  finding_definite_no = true;
  astlist_t* subs = NULL;
  astlist_t* supers = NULL;
  astlist_t* owned = NULL;
  type_unfold_members(TK_UNIONTYPE, sub, &subs, &owned);
  type_unfold_members(TK_UNIONTYPE, super, &supers, &owned);
  bool fails = false;

  for(astlist_t* s = subs; !fails && (s != NULL); s = astlist_next(s))
  {
    ast_t* a = astlist_data(s);

    if(ast_id(a) != TK_TUPLETYPE)
    {
      fails = surely_not_sub(a, super, check_cap, opt);
      continue;
    }

    fails = true;

    for(astlist_t* t = supers; fails && (t != NULL); t = astlist_next(t))
    {
      ast_t* b = astlist_data(t);
      fails = (ast_id(b) == TK_TUPLETYPE) ?
        tuple_surely_not_sub(a, b, check_cap, opt) :
        surely_not_sub(a, b, check_cap, opt);
    }
  }

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(subs);
  astlist_free(supers);
  astlist_free(owned);
  finding_definite_no = false;
  return fails;
}

static bool is_x_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(top_level_active || (super == NULL))
    return check_x_sub_x(sub, super, check_cap, false, errorf, opt);

  return run_whole_check_with_guards(sub, super, check_cap, errorf, opt);
}

static bool is_part_sub_part(ast_t* sub, ast_t* super, check_cap_t check_cap,
  bool replaces_this, errorframe_t* errorf, pass_opt_t* opt)
{
  pony_assert(sub != NULL);

  if(super == NULL)
    return false;

  if((ast_id(sub) == TK_NOMINAL) && (ast_data(sub) == NULL))
    return false;

  if((ast_id(super) == TK_NOMINAL) && (ast_data(super) == NULL))
    return false;

  size_t my_depth = type_assume_depth(TYPE_ASSUME_SUBTYPE);

  // A check scans the assumption stack and the pairs proven so far.
  if(counting_work)
    work_count += 1 + my_depth + type_assume_proven_mark(TYPE_ASSUME_SUBTYPE);

  if(subtype_work_spent())
  {
    subtype_record_expansive_stop();
    return false;
  }

  // Top-level boundary: drop any cache state from a prior user-level
  // subtype call. Two reasons combine here.
  //
  // 1. Soundness anchor for CACHE_DEPENDS_ON_TOP_LEVEL entries.
  //    Such an entry can only be consulted while the same depth-0
  //    entry that was on the stack at insert time is still on the
  //    stack. Soundness rests on two facts:
  //
  //      a. Conditional entries are only consulted when stack.len
  //         > 0 (gated at the call site below; see also
  //         subtype_cache_lookup's docstring).
  //      b. Every is_part_sub_part entry at my_depth == 0 clears the
  //         cache before any lookup, unless the check is a long one (see
  //         CACHE_AFTER_PARTS). This function adds only
  //         CACHE_UNCONDITIONAL entries, and those rest on no assumption,
  //         so a long check can keep them. After the depth-0 frame that
  //         owns a conditional entry pops (stack returns to
  //         empty), the next user-level subtype call must enter at
  //         my_depth == 0 and clears.
  //
  //    Together these guarantee a conditional entry is only ever
  //    consulted under the same depth-0 entry that was active at
  //    insert time. The cross-sibling case — an unguarded outer
  //    pair where is_union_sub_x dispatches to is_x_sub_x per child
  //    and the outer pair did not push an assumption frame, so
  //    each child re-enters at my_depth == 0 — gets a fresh cache
  //    per sibling: the clear wipes the whole map. In a long check,
  //    only CACHE_UNCONDITIONAL entries carry over.
  //
  // 2. Prevents fingerprint pointer reuse. The fingerprint mixes
  //    ast_data into the structural identity. Across user-level
  //    calls, a freed AST's address can be re-used by a freshly-
  //    allocated AST with a different def. Without the clear, a
  //    stale entry could collide with a same-address-but-different-
  //    def query in a later call. Within a call, only a type parameter
  //    made during the check can be freed, and a pair that names one
  //    isn't cached (see mentions_temp).
  //
  // Cost is O(cache_size) — free entries, destroy and re-create the hashmap
  // (see subtype_cache_clear for the exact mechanics). Cache size is bounded by
  // one top-level call's working set. No explicit "exit" hook is needed: stale
  // entries can linger if a thread does no further is_x_sub_x calls, but they
  // cause no correctness issue, and any heap-spilled fingerprint storage is
  // reclaimed at the next clear.
  if(my_depth == 0)
  {
    if(run_parts <= CACHE_AFTER_PARTS)
      subtype_cache_clear();

    type_assume_check_reset(TYPE_ASSUME_SUBTYPE);
    refuted_has_ref_stop = false;
    guard_typeargs_limit_reset();
  }

  uint8_t cache_mode = get_cache_mode(check_cap);
  uint8_t lookup_mode = (uint8_t)(cache_mode & ~CACHE_MODE_SOUND_REFUTATION);

  // Co-inductive cycle protection at recurrence-prone pairs. Cycles
  // form at:
  //   - TK_NOMINAL pairs (recursive interface back-references and
  //     parameterized types with recursive aliases as type arguments)
  //   - pairs where at least one side is a TK_TYPEALIASREF (recursive
  //     alias unfolds, e.g., None <: A where A is (A | None) recurses
  //     to None <: A through the union dispatch).
  //   - an intersection against an interface, which compares the
  //     interface's methods with its members' (is_isect_sub_interface),
  //     so a method's types can need the same check again.
  // Other compound shapes (union/tuple/arrow, and an intersection against
  // anything else) decompose to per-child is_x_sub_x calls in the impl. An
  // intersection with unions in it, or in the bounds of its type parameters,
  // also does that for each choice of their members (distributed_isect_sub_x),
  // and for pairs of its members. So any cycle they could form must pass
  // through one of the shapes above; gating only on those catches the cycles
  // without paying the wrapper cost on every structural decomposition. Pushing
  // on every pair would incorrectly treat ordinary structural subtype recursion
  // that happens to revisit the same shape as a cycle.
  bool isect_iface = (ast_id(sub) == TK_ISECTTYPE) &&
    (ast_id(super) == TK_NOMINAL) &&
    (ast_id((ast_t*)ast_data(super)) == TK_INTERFACE);

  bool guard = (ast_id(sub) == TK_TYPEALIASREF)
    || (ast_id(super) == TK_TYPEALIASREF)
    || ((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL))
    || isect_iface;

  // Skip the cache when the caller is collecting diagnostics. A cache hit
  // would skip the error frames of the recursion, and the caller needs those.
  //
  // Also skip the cache at shallow recursion depths, unless the check is a
  // long one. In a long check, a pair that isn't guarded (see `guard`), such as
  // one with a type parameter, uses the cache at any depth, because it has no
  // other record of its answer. The cache's fingerprinting walks the AST and
  // hashes it on every lookup and insert; normal subtype checks are shallow
  // (depth < 4) and almost never hit the cache, so the fingerprint cost
  // dominates. Depth 8 is above normal check depth and well below the SCC
  // pathological range.
  bool mentions_temp = (temp_typeparam_depth > check_temp_depth) &&
    (type_mentions_temp_typeparam(sub) || type_mentions_temp_typeparam(super));

  const bool use_cache = (errorf == NULL) && !mentions_temp &&
    ((my_depth >= 8) || (!guard && (run_parts > CACHE_AFTER_PARTS)));
  if(use_cache)
  {
    subtype_cache_value_t hit;

    // Positive results hold regardless of sound_refutation, and a definite
    // false recorded with sound_refutation also holds when sound_refutation is
    // off.
    if(subtype_cache_lookup(sub, super, lookup_mode, &hit) &&
      (hit.result || hit.sound || !sound_refutation) &&
      (hit.kind == CACHE_UNCONDITIONAL ||
        ((my_depth > 0) && (non_monotone_floor == 0))))
    {
      // Propagate the cached entry's dependence so the caller's
      // classification reflects it. CACHE_DEPENDS_ON_TOP_LEVEL means
      // the producing descent fired a cycle hit at stack index 0;
      // surface that as a cycle-hit-at-0 in the accumulator.
      if(hit.kind == CACHE_DEPENDS_ON_TOP_LEVEL)
      {
        if(subtype_cache_min_match_idx_get() > 0)
          subtype_cache_min_match_idx_set(0);
      }

      return hit.result;
    }
  }

  // Two types that are made only of classes, structs, primitives and actors,
  // and that differ in more than capabilities, are never related. A check level
  // by level takes time that grows with the depth of the types, and reach
  // compares many deep ones.
  if((errorf == NULL) && has_only_entities(super) && has_only_entities(sub) &&
    !type_assume_same(sub, super, false))
    return false;

  // Fast syntactic interface reflexivity (design/PONY_LANGUAGE_DESIGN.md):
  // succeeds without recursion even inside a non-monotone check boundary.
  if((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL) &&
    (ast_data(sub) == ast_data(super)) &&
    (ast_id((ast_t*)ast_data(super)) == TK_INTERFACE) &&
    is_sub_cap_and_eph(sub, super, check_cap, NULL, opt) &&
    type_assume_same(ast_childidx(sub, 2), ast_childidx(super, 2), true) &&
    alias_lambda_constructable_sub(sub, super, opt))
    return true;

  // The same for a recursive alias. Opening it can lead back to a join of the
  // tuples in it, which has no answer.
  if(is_same_recursive_alias(sub, super, false, opt))
    return true;

  // While the tuples in a union are being joined, the comparison of two of them
  // can't use what the union becomes.
  if(type_join_decides(sub, super))
  {
    if(has_same_recursive_alias(sub, super, opt))
      return true;

    bool fails = fails_with_any_join(sub, super, check_cap, opt);

    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub, fails ? "%s is not a subtype of %s" :
        "%s is not a subtype of %s: the check depends on whether the tuples in "
        "one of them are equivalent, and that depends on this check",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    if(!fails)
      subtype_record_join_stop();

    return false;
  }

  // A nominal type is in a capability set without a type when its capability is
  // in the set. That includes a nosupertype type, and a struct in a tuple.
  // type/overlap.c's nominal_sub_no never gives NO for such a set, and
  // type/guard.c doesn't refute one by its definition. A change to this rule
  // needs the same change there, or could_overlap can say that two types never
  // overlap when they do. This compares no other types, so it needs no guard.
  if((ast_id(sub) == TK_NOMINAL) && is_bare_cap_set(super))
    return is_sub_cap_and_eph(sub, super, check_cap, errorf, opt);

  bool entered = false;
  bool structural = false;
  int tag = 0;

  if(finite_check != NULL)
  {
    bool ok;

    if(guard && !replaces_this && (my_depth > 0) &&
      finite_check_part(sub, super, check_cap, &ok, errorf, opt))
      return ok;

    // Put the pair of the table on the stack even if it isn't guarded, so that
    // its parts are never at index 0. A result that rests on the table is
    // recorded as resting on index 0, so a non-monotone check can't use it.
    if(!guard && (my_depth == 0))
    {
      type_assume_enter_tagged(TYPE_ASSUME_SUBTYPE, sub, super, lookup_mode,
        NULL, false, 0, 0, NULL);
      type_assume_dont_count(TYPE_ASSUME_SUBTYPE);
      entered = true;
    }
  }

  if(guard)
  {
    // Non-monotone check boundary: a query matching an active assumption below
    // non_monotone_floor (regardless of tag/check_cap) cannot rely on that
    // assumption. Run local non-recursive checks first; if they pass, stop as
    // indeterminate.
    if((non_monotone_floor > 0) &&
      type_assume_hits_below_floor(TYPE_ASSUME_SUBTYPE, sub, super,
        non_monotone_floor, assumption_implies))
    {
      if(pre_boundary_local_refutes(sub, super, check_cap, isect_iface,
        errorf, opt))
        return false;

      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: the check depends on an enclosing "
          "recursive subtype assumption across an iftype guard",
          ast_print_type(sub, opt->strtab),
          ast_print_type(super, opt->strtab));
      }

      subtype_record_guard_stop();
      return false;
    }

    // A nominal type is a subtype of an interface or an entity when its
    // capability is a subcap and, apart from capabilities, its structure
    // matches. The structure part doesn't depend on either capability or on
    // the check kind, so the assumption is the structure part alone, and a
    // cycle on it still compares the query's capabilities. Assuming the
    // structure once, not once for each capability and check kind, keeps a
    // recursive interface's check from trying every order of them.
    structural = is_capless_assumption(sub, super);
    tag = structural ?
      (ASSUME_TAG_CAPLESS | (lookup_mode &
        (CACHE_MODE_DONTCARE_EXACT | CACHE_MODE_IGNORE_EPH |
          CACHE_MODE_UNSHOWN_IS_NO))) :
      lookup_mode;

    // A call that mentions temporary type parameters doesn't use refuted pairs.
    // One that reports errors gives all of the reasons for each pair each time,
    // except deep in the check, where the same pair can come up exponentially
    // often.
    bool use_refuted = (errorf == NULL) && !mentions_temp;

    if((errorf != NULL) && !mentions_temp && (my_depth >= 8))
    {
      const int explained = cache_mode | REFUTED_TAG_EXPLAINED;
      bool expansive = type_assume_refuted(TYPE_ASSUME_SUBTYPE, sub, super,
        explained | REFUTED_TAG_EXPANSIVE);
      bool stopped = type_assume_refuted(TYPE_ASSUME_SUBTYPE, sub, super,
        explained | REFUTED_TAG_STOPPED);

      if(expansive || stopped ||
        type_assume_refuted(TYPE_ASSUME_SUBTYPE, sub, super, explained))
      {
        ast_error_frame(errorf, sub, "%s is not a subtype of %s",
          ast_print_type(sub, opt->strtab),
          ast_print_type(super, opt->strtab));

        if(expansive)
        {
          subtype_record_expansive_stop();
        }
        else if(stopped)
        {
          unshown_count++;
          subtype_record_guard_stop();
        }

        return false;
      }
    }

    if(use_refuted)
    {
      if(type_assume_refuted(TYPE_ASSUME_SUBTYPE, sub, super,
        cache_mode | REFUTED_TAG_STOPPED))
      {
        // The tag doesn't say why the pair has no answer.
        unshown_count++;
        subtype_record_no_answer(false);
        return false;
      }

      if(refuted_has_ref_stop &&
        type_assume_refuted(TYPE_ASSUME_SUBTYPE, sub, super,
          cache_mode | REFUTED_TAG_REFUTATION_STOPPED))
      {
        subtype_record_refutation_stop();
        return false;
      }
    }

    int rests_on = INT_MAX;
    int matched = type_assume_enter_tagged(TYPE_ASSUME_SUBTYPE, sub, super,
      tag, assumption_implies, use_refuted, cache_mode, non_monotone_floor,
      &rests_on);

    if(matched == TYPE_ASSUME_REFUTED)
      return false;

    if((matched >= 0) || (matched == TYPE_ASSUME_PROVEN))
    {
      // Cycle base case, or a pair proven earlier. Record the stack index
      // the answer rests on as a cycle hit so the caller's classification
      // can see how shallow it reaches.
      if(matched >= 0)
        rests_on = matched;

      pony_assert(rests_on >= (int)non_monotone_floor);

      if(rests_on < subtype_cache_min_match_idx_get())
        subtype_cache_min_match_idx_set(rests_on);

      if(structural)
        return is_sub_cap_and_eph(sub, super, check_cap, errorf, opt);

      return true;
    }

    // Recursion-divergence guard (ponylang/ponyc#1216). Recursive generic
    // interfaces such as
    //
    //     interface Iter[A]
    //       fun enum[B](): Iter[(B, A)] => this
    //
    // produce subtype queries where every level has the same definitions and
    // larger type arguments (Iter[A] <: Iter[(B, A)], then Iter[(B', A)] <:
    // Iter[(B', (B, A))], ...). No query matches an earlier one, so cycle
    // detection cannot end the chain.
    //
    // A chain that only moves type arguments around, such as a rotation, is
    // finite, and it has to go on until it closes. So the first run of a check
    // stops when the types have grown growth_limit times, or when the check
    // goes over a limit (SUBTYPE_EXTRA_CHECKS). The short run stops earlier,
    // and the long run later (see run_whole_check).
    //
    // Returning true would be unsound, so the guard's answer is `false`, unless
    // the growing type is a subtype through the types it lists after `is`
    // (is_sub_through_provides). The guard's `false` means that the check has
    // no answer. It is marked as poisoned, so nothing caches it or records it
    // as refuted, and counted in context_stops and in expansive_guard_stops or
    // non_monotone_guard_stops.
    //
    // The four recursions that is_reified_fun_sub_fun leads to (covariant
    // result for TK_NEW and TK_FUN/TK_BE in check_fun_result, contravariant
    // type-parameter constraints in check_fun_constraints, contravariant
    // parameter types in check_fun_params) are the ones that drive this
    // divergence on recursive generic interfaces; if those change, revisit this
    // guard.
    if(((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL)) ||
      isect_iface)
    {
      if(replaces_this)
      {
        type_assume_dont_count(TYPE_ASSUME_SUBTYPE);
      }
      else if(guard_stops_pair(sub, super))
      {
        bool crosses_floor = (non_monotone_floor > 0) &&
          type_assume_drift_crosses_floor(TYPE_ASSUME_SUBTYPE, sub, super,
            non_monotone_floor);
        type_assume_leave(TYPE_ASSUME_SUBTYPE);

        if(pre_boundary_local_refutes(sub, super, check_cap, isect_iface,
          errorf, opt))
          return false;

        if(!crosses_floor && provides_retry_applies(sub, super, opt) &&
          is_sub_through_provides(sub, super, check_cap, opt))
          return true;

        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s is not a subtype of %s: comparing their methods never ends or "
            "takes too many steps, so the recursion-divergence guard stopped "
            "it (ponylang/ponyc#1216).",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab));
        }

        if(crosses_floor)
          subtype_record_guard_stop();
        else
          subtype_record_expansive_stop();

        return false;
      }
    }

    entered = true;
    subtype_pushes++;
  }

  size_t pushes_before = subtype_pushes;

  // Save the caller's accumulator state and run the impl with a fresh
  // baseline. The accumulator state the impl finishes with is this
  // frame's own (my_min, my_poisoned), used below for classification.
  int saved_min = subtype_cache_min_match_idx_get();
  bool saved_poisoned = subtype_cache_subtree_poisoned_get();
  size_t saved_exp = expansive_guard_stops;
  size_t saved_nm = non_monotone_guard_stops;
  size_t saved_search = search_guard_stops;
  size_t saved_context = context_stops;
  subtype_cache_min_match_idx_set(INT_MAX);
  subtype_cache_subtree_poisoned_set(false);

  size_t proven_mark = type_assume_proven_mark(TYPE_ASSUME_SUBTYPE);
  bool result = is_x_sub_x_impl(sub, super, check_cap, errorf, opt);

  if(!result && (non_monotone_guard_stops != saved_nm))
    result = is_same_recursive_alias(sub, super, true, opt);

  if(result)
  {
    expansive_guard_stops = saved_exp;
    non_monotone_guard_stops = saved_nm;
    search_guard_stops = saved_search;
  }

  int my_min = subtype_cache_min_match_idx_get();
  bool my_poisoned = subtype_cache_subtree_poisoned_get();

  // A pair this check proved stays proven for the rest of the top-level
  // check, recording the shallowest assumption its proof rested on. If this
  // check fails, the pairs proven inside it may have rested on an assumption
  // that failed, so they're discarded. A top-level check's pairs are all
  // discarded when it ends, so it doesn't record its own. A check that made
  // no check of its own on the assumption stack is as quick to make again as
  // to look up, so it isn't recorded either, and nothing proven rests on it.
  if(entered)
  {
    if((my_depth == 0) || (subtype_pushes == pushes_before) || mentions_temp)
    {
      type_assume_leave(TYPE_ASSUME_SUBTYPE);
    } else if(result) {
      // The pairs proven inside this check that rested on it, or on checks
      // inside it, now rest on what this check rests on.
      int rests_on = (my_min >= (int)my_depth) ? INT_MAX : my_min;
      type_assume_proven_settle(TYPE_ASSUME_SUBTYPE, proven_mark,
        (int)my_depth, rests_on);
      type_assume_leave_proven(TYPE_ASSUME_SUBTYPE, rests_on);
    } else {
      if(errorf != NULL)
      {
        int reason = 0;

        if(my_poisoned)
          reason = (non_monotone_guard_stops == saved_nm) ?
            REFUTED_TAG_EXPANSIVE : REFUTED_TAG_STOPPED;

        type_assume_note_refuted(TYPE_ASSUME_SUBTYPE,
          cache_mode | REFUTED_TAG_EXPLAINED | reason);
      }

      // A pair without an answer keeps none if the checks in progress have
      // nothing to do with that.
      bool no_answer = my_poisoned && (errorf == NULL) &&
        (expansive_guard_stops == saved_exp) &&
        (non_monotone_guard_stops != saved_nm) &&
        (context_stops == saved_context) && (my_min >= (int)my_depth);

      // The pair failed while assuming that the checks in progress hold, so it
      // fails without them too: it stays refuted for the rest of the top-level
      // check. The answer depends on the pair and the whole cache mode, check
      // kind included even for a structure assumption, whose capability
      // comparison uses it. A poisoned failure is a conservative answer, not a
      // refutation. A check that reports errors can come to a refuted pair
      // again.
      if(no_answer)
      {
        int stop_tag = (search_guard_stops != saved_search) ?
          REFUTED_TAG_STOPPED : REFUTED_TAG_REFUTATION_STOPPED;

        if(stop_tag == REFUTED_TAG_REFUTATION_STOPPED)
          refuted_has_ref_stop = true;

        type_assume_leave_refuted(TYPE_ASSUME_SUBTYPE, cache_mode | stop_tag);
      }
      else if(my_poisoned || ((errorf != NULL) &&
        type_assume_refuted(TYPE_ASSUME_SUBTYPE, sub, super, cache_mode)))
        type_assume_leave(TYPE_ASSUME_SUBTYPE);
      else
        type_assume_leave_refuted(TYPE_ASSUME_SUBTYPE, cache_mode);
    }
  }

  if(!result || mentions_temp)
    type_assume_proven_rollback(TYPE_ASSUME_SUBTYPE, proven_mark);

  // Categorize and cache. Errorf-bearing calls skip insertion (same
  // reason as the lookup bypass above). Poisoned subtrees skip
  // insertion (the divergence-guard bail is conservative, not a real
  // subtype refutation). A pair that didn't use the cache for its lookup
  // isn't inserted either. A result that rests on a check still in
  // progress, at any stack index below this frame's, isn't cached: that
  // check can still fail, and the entry would outlive it. min_match_idx
  // records only the shallowest index, so a result that rests on the
  // top-level check can rest on an intermediate one too. The pairs proven
  // so far (type_assume_leave_proven) give the reuse within one top-level
  // check, and they are rolled back when a check they rest on fails.
  if(use_cache && !my_poisoned &&
    ((my_min == INT_MAX) || (my_min >= (int)my_depth)))
  {
    subtype_cache_insert(sub, super, lookup_mode, result, sound_refutation,
      CACHE_UNCONDITIONAL);
  }

  // A top-level check's proven and refuted pairs aren't needed after it.
  if(my_depth == 0)
  {
    type_assume_check_reset(TYPE_ASSUME_SUBTYPE);
    refuted_has_ref_stop = false;
  }

  // Propagate to caller: take the min of caller's saved and my own,
  // and OR the poison flags so any ancestor that picks up our
  // poisoned subtree also skips caching.
  int new_min = (saved_min < my_min) ? saved_min : my_min;
  subtype_cache_min_match_idx_set(new_min);
  subtype_cache_subtree_poisoned_set(saved_poisoned || my_poisoned);

  return result;
}

static bool is_typeparam_without_cap(ast_t* type)
{
  return (ast_id(type) == TK_TYPEPARAMREF) && (type_cap(type) == TK_NONE);
}

static ast_t* viewed_type(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  return type;
}

// Whether a side of the viewpoint `type` is a type parameter without a
// capability, because its constraint leaves none.
static bool is_view_without_cap(ast_t* type)
{
  if(ast_id(type) != TK_ARROW)
    return false;

  for(; ast_id(type) == TK_ARROW; type = ast_childidx(type, 1))
  {
    if(is_typeparam_without_cap(ast_child(type)))
      return true;
  }

  return is_typeparam_without_cap(type);
}

static bool is_x_sub_x_impl(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // A check on a viewpoint of a type parameter has to hold for each capability
  // that the type argument can have. Here there are none. The type arguments of
  // a trait can lead to that, and then nothing can call the method. So only
  // compare what the viewpoints apply to, without capabilities.
  if(is_view_without_cap(sub) || is_view_without_cap(super))
    return is_x_sub_x(viewed_type(sub), viewed_type(super), CHECK_CAP_IGNORE,
      errorf, opt);

  // A type argument can be a viewpoint of a recursive alias, as written.
  ast_t* opened = count_built(viewpoint_open(sub, opt));

  if(opened != NULL)
  {
    bool ok = is_x_sub_x(opened, super, check_cap, errorf, opt);
    ast_free_unattached(opened);
    return ok;
  }

  opened = count_built(viewpoint_open(super, opt));

  if(opened != NULL)
  {
    bool ok = is_x_sub_x(sub, opened, check_cap, errorf, opt);
    ast_free_unattached(opened);
    return ok;
  }

  if(ast_id(super) == TK_DONTCARETYPE)
  {
    if(!dontcare_exact || (ast_id(sub) == TK_DONTCARETYPE))
      return true;

    if((ast_id(sub) != TK_UNIONTYPE) && (ast_id(sub) != TK_ISECTTYPE))
      return false;
  }

  // Bool singleton types: only the identical singleton matches as super, or an
  // intersection that has it as a member.
  if(((ast_id(super) == TK_BOOL_TRUE) || (ast_id(super) == TK_BOOL_FALSE)) &&
    (ast_id(sub) != TK_ISECTTYPE))
    return ast_id(sub) == ast_id(super);

  switch(ast_id(sub))
  {
    case TK_UNIONTYPE:
      return is_union_sub_x(sub, super, check_cap, errorf, opt);

    case TK_ISECTTYPE:
      return is_isect_sub_x(sub, super, check_cap, errorf, opt);

    case TK_TUPLETYPE:
      return is_tuple_sub_x(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
      return is_nominal_sub_x(sub, super, check_cap, errorf, opt);

    case TK_TYPEPARAMREF:
      return is_typeparam_sub_x(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_arrow_sub_x(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(sub);
      if(unfolded == NULL)
      {
        if(sound_refutation)
          subtype_record_refutation_stop();

        return false;
      }

      // See combined_constraint.
      combined_constraint_t outer = combined_constraint;

      if((check_cap == CHECK_CAP_EQ) && (outer.type != NULL) &&
        combined_constraint_can_reuse_child(&outer) &&
        (ast_parent(sub) == outer.type) &&
        (ast_id(unfolded) == TK_ISECTTYPE))
        combined_constraint.type = unfolded;

      bool ok = is_x_sub_x(unfolded, super, check_cap, errorf, opt);
      combined_constraint = outer;
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    case TK_BOOL_TRUE:
    case TK_BOOL_FALSE:
    {
      if(ast_id(sub) == ast_id(super))
        return true;
      if(is_bool(super))
        return true;
      if(ast_id(super) == TK_UNIONTYPE)
        return is_x_sub_union(sub, super, check_cap, errorf, opt);
      if(ast_id(super) == TK_ISECTTYPE)
        return is_x_sub_isect(sub, super, check_cap, errorf, opt);

      ast_t* bool_def = (ast_t*)ast_data(sub);
      if(bool_def == NULL)
        return false;

      ast_t* bool_type = type_for_class(opt, bool_def, sub, TK_VAL, TK_NONE,
        true);
      bool ok = is_x_sub_x(bool_type, super, check_cap, errorf, opt);
      ast_free_unattached(bool_type);
      return ok;
    }

    case TK_DONTCARETYPE:
    {
      if(ast_id(super) == TK_UNIONTYPE)
        return is_x_sub_union(sub, super, check_cap, errorf, opt);
      if(ast_id(super) == TK_ISECTTYPE)
        return is_x_sub_isect(sub, super, check_cap, errorf, opt);
      return false;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

subtype_work_limit_t subtype_limit_work(size_t work)
{
  subtype_work_limit_t outer = {work_end, counting_work, finite_allowed};

  if((work_end == SIZE_MAX) || ((work_count + work) < work_end))
    work_end = work_count + work;

  counting_work = true;
  finite_allowed = false;
  return outer;
}

subtype_work_limit_t subtype_work_limit(void)
{
  subtype_work_limit_t limit = {work_end, counting_work, finite_allowed};
  return limit;
}

bool subtype_unlimit_work(subtype_work_limit_t outer)
{
  bool spent = subtype_work_spent();
  work_end = outer.end;
  counting_work = outer.counting;
  finite_allowed = outer.finite_allowed;
  return spent;
}

void subtype_count_limited(ast_t* tree)
{
  if(work_end == SIZE_MAX)
    return;

  work_count++;
  count_built(tree);
}

void subtype_count_finite(void)
{
  if(finite_check != NULL)
    work_count++;
}

bool subtype_work_spent(void)
{
  return work_count >= work_end;
}

size_t subtype_work_count(void)
{
  return work_count;
}

void subtype_count_work(bool on)
{
  counting_work = on;
}

// What outside_check_begin changes.
typedef struct outside_check_t
{
  bool ignore_eph;
  size_t non_monotone_floor;
  stops_t before;
} outside_check_t;

// For a check that another part of the compiler starts. It compares each ^,
// whatever checks are in progress. The other part can use the answer to choose
// a type, such as a union without one of its members, and then a pair can fail
// because of that type. So see finite_floor_begin.
static outside_check_t outside_check_begin(void)
{
  outside_check_t saved = {set_ignore_eph(false), finite_floor_begin(),
    stops_now()};
  return saved;
}

// `stopped` is whether the check told its caller that it stopped. Such a check
// restores the counts of the stops.
static void outside_check_end_noting(outside_check_t saved, bool stopped)
{
  set_ignore_eph(saved.ignore_eph);
  non_monotone_floor = saved.non_monotone_floor;

  if((finite_check != NULL) && (stopped || stopped_since(saved.before)))
    finite_check->outside_stopped = true;
}

static void outside_check_end(outside_check_t saved)
{
  outside_check_end_noting(saved, false);
}

bool is_subtype(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  outside_check_t saved = outside_check_begin();
  bool ok = is_subtype_inline(sub, super, errorf, opt);
  outside_check_end(saved);
  return ok;
}

static bool is_x_sub_x_noting_stops(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* exp_stopped, bool* search_stopped,
  bool* ref_stopped, pass_opt_t* opt)
{
  size_t saved_exp = expansive_guard_stops;
  size_t saved_nm = non_monotone_guard_stops;
  size_t saved_search = search_guard_stops;
  bool saved_poisoned = subtype_cache_subtree_poisoned_get();
  bool saved_sr = sound_refutation;

  if(!sound_refutation && (ref_stopped == NULL) && (sub != NULL) &&
    (super != NULL) && is_type_closed(sub, opt) && is_type_closed(super, opt))
    sound_refutation = true;

  bool ok = is_x_sub_x(sub, super, check_cap, NULL, opt);
  sound_refutation = saved_sr;
  *exp_stopped = !ok && (expansive_guard_stops != saved_exp);

  if(ref_stopped != NULL)
  {
    *search_stopped = !ok && (search_guard_stops != saved_search);
    *ref_stopped = !ok && !(*exp_stopped) && !(*search_stopped) &&
      (non_monotone_guard_stops != saved_nm);
  } else {
    *search_stopped = !ok && ((search_guard_stops != saved_search) ||
      (!(*exp_stopped) && (non_monotone_guard_stops != saved_nm)));
  }

  expansive_guard_stops = saved_exp;
  non_monotone_guard_stops = saved_nm;
  search_guard_stops = saved_search;
  subtype_cache_subtree_poisoned_set(saved_poisoned);
  return ok;
}

static bool is_x_sub_x_noting_guard(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* guard_stopped, pass_opt_t* opt)
{
  bool exp_stopped = false;
  bool nm_stopped = false;
  bool ok = is_x_sub_x_noting_stops(sub, super, check_cap, &exp_stopped,
    &nm_stopped, NULL, opt);
  *guard_stopped = exp_stopped || nm_stopped;
  return ok;
}

static bool is_fun_sub_fun_noting_guard(ast_t* sub, ast_t* super,
  bool defaults, bool exact, bool* exp_stopped, bool* search_stopped,
  bool* ref_stopped, pass_opt_t* opt)
{
  size_t saved_exp = expansive_guard_stops;
  size_t saved_nm = non_monotone_guard_stops;
  size_t saved_search = search_guard_stops;
  bool saved_poisoned = subtype_cache_subtree_poisoned_get();
  bool ok = is_fun_sub_fun(sub, super, true, defaults, exact, NULL, opt);
  *exp_stopped = !ok && (expansive_guard_stops != saved_exp);
  *search_stopped = !ok && (search_guard_stops != saved_search);
  *ref_stopped = !ok && !(*exp_stopped) && !(*search_stopped) &&
    (non_monotone_guard_stops != saved_nm);
  expansive_guard_stops = saved_exp;
  non_monotone_guard_stops = saved_nm;
  search_guard_stops = saved_search;
  subtype_cache_subtree_poisoned_set(saved_poisoned);
  return ok;
}

static bool start_x_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  outside_check_t saved = outside_check_begin();
  bool ok = is_x_sub_x(sub, super, check_cap, errorf, opt);
  outside_check_end(saved);
  return ok;
}

static bool start_x_sub_x_noting_stops(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* exp_stopped, bool* nm_stopped, pass_opt_t* opt)
{
  outside_check_t saved = outside_check_begin();
  bool ok = is_x_sub_x_noting_stops(sub, super, check_cap, exp_stopped,
    nm_stopped, NULL, opt);
  outside_check_end_noting(saved, *exp_stopped || *nm_stopped);
  return ok;
}

static bool start_x_sub_x_noting_guard(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* guard_stopped, pass_opt_t* opt)
{
  outside_check_t saved = outside_check_begin();
  bool ok = is_x_sub_x_noting_guard(sub, super, check_cap, guard_stopped, opt);
  outside_check_end_noting(saved, *guard_stopped);
  return ok;
}

bool is_subtype_noting_guard(ast_t* sub, ast_t* super, bool* guard_stopped,
  pass_opt_t* opt)
{
  return start_x_sub_x_noting_guard(sub, super, CHECK_CAP_SUB, guard_stopped,
    opt);
}

bool is_subtype_noting_stops(ast_t* sub, ast_t* super, bool* expansive,
  bool* other, pass_opt_t* opt)
{
  return start_x_sub_x_noting_stops(sub, super, CHECK_CAP_SUB, expansive,
    other, opt);
}

bool is_subtype_constraint_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt)
{
  return start_x_sub_x_noting_guard(sub, super, CHECK_CAP_EQ, guard_stopped,
    opt);
}

bool is_subtype_constraint_noting_stops(ast_t* sub, ast_t* super,
  bool* expansive_stopped, bool* non_monotone_stopped, pass_opt_t* opt)
{
  return start_x_sub_x_noting_stops(sub, super, CHECK_CAP_EQ,
    expansive_stopped, non_monotone_stopped, opt);
}

bool is_subtype_ignore_cap_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt)
{
  return start_x_sub_x_noting_guard(sub, super, CHECK_CAP_IGNORE, guard_stopped,
    opt);
}

bool is_subtype_ignore_cap_and_eph_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt)
{
  pony_assert(!top_level_active);
  bool saved = set_ignore_eph(true);
  bool ok = is_x_sub_x_noting_guard(sub, super, CHECK_CAP_IGNORE,
    guard_stopped, opt);
  set_ignore_eph(saved);
  return ok;
}

bool is_subtype_exact_dontcare(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  bool saved = dontcare_exact;
  dontcare_exact = true;
  bool result = start_x_sub_x(sub, super, CHECK_CAP_SUB, NULL, opt);
  dontcare_exact = saved;
  return result;
}

bool is_subtype_exact_dontcare_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt)
{
  pony_assert(guard_stopped != NULL);
  bool saved = dontcare_exact;
  dontcare_exact = true;
  bool result = start_x_sub_x_noting_guard(sub, super, CHECK_CAP_SUB,
    guard_stopped, opt);
  dontcare_exact = saved;
  return result;
}

bool is_subtype_constraint(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  return start_x_sub_x(sub, super, CHECK_CAP_EQ, errorf, opt);
}

bool is_subtype_ignore_cap(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  return start_x_sub_x(sub, super, CHECK_CAP_IGNORE, errorf, opt);
}

bool is_subtype_fun(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  outside_check_t saved = outside_check_begin();
  bool ok = is_fun_sub_fun(sub, super, true, true, false, errorf, opt);
  outside_check_end(saved);
  return ok;
}

bool is_subtype_fun_for_call(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  outside_check_t saved = outside_check_begin();
  bool ok = is_fun_sub_fun(sub, super, false, false, false, errorf, opt);
  outside_check_end(saved);
  return ok;
}

bool is_eqtype_short(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  bool saved = short_checks;
  short_checks = true;
  bool ok = is_eqtype(a, b, NULL, opt);
  short_checks = saved;
  return ok;
}

// Whether each of two types is a subtype of the other with the capability rule
// `check_cap`.
static bool is_x_eq_x(ast_t* a, ast_t* b, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // A type is the same type as itself. The subtype checks below compare type
  // arguments level by level, and the recursion-divergence guard can stop them
  // before they find that.
  if(type_assume_same(a, b, true))
    return type_fits_itself(a);

  // A viewpoint of a recursive alias is the same type as what it gives.
  ast_t* a_opened = count_built(viewpoint_open(a, opt));
  ast_t* b_opened = count_built(viewpoint_open(b, opt));

  if((a_opened != NULL) || (b_opened != NULL))
  {
    bool ok = is_x_eq_x((a_opened != NULL) ? a_opened : a,
      (b_opened != NULL) ? b_opened : b, check_cap, errorf, opt);
    ast_free_unattached(a_opened);
    ast_free_unattached(b_opened);
    return ok;
  }

  stops_t saved = stops_now();

  bool ab = is_x_sub_x(a, b, check_cap, errorf, opt);

  if(!ab && !stopped_since(saved))
    return false;

  bool ab_ref_only = !ab && !search_stopped_since(saved);

  // When both sides name the same non-interface, non-trait nominal definition
  // and `ab` failed only on a guard stop inside `is_eq_typeargs`, checking
  // `b` against `a` would re-enter the same symmetric type-argument check
  // (2^depth blowup on deeply nested generic types). Only the reverse
  // capability check can produce a new definite failure.
  if(!ab && (ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL) &&
    (ast_data(a) != NULL) && (ast_data(a) == ast_data(b)))
  {
    token_id def_id = ast_id((ast_t*)ast_data(a));

    if((def_id != TK_INTERFACE) && (def_id != TK_TRAIT))
    {
      if(!is_sub_cap_and_eph(b, a, check_cap, NULL, opt))
        stops_restore(saved);

      return false;
    }
  }

  stops_t mid = stops_now();
  bool ba = is_x_sub_x(b, a, check_cap, ab ? errorf : NULL, opt);

  if(!ba && !stopped_since(mid))
  {
    stops_restore(saved);
    return false;
  }

  bool ba_ref_only = !ba && !search_stopped_since(mid);

  if((!ab || !ba) && (ab_ref_only || ba_ref_only))
  {
    stops_restore(saved);
    subtype_record_refutation_stop();
    return false;
  }

  return ab && ba;
}

bool is_eqtype(ast_t* a, ast_t* b, errorframe_t* errorf, pass_opt_t* opt)
{
  outside_check_t saved = outside_check_begin();
  bool ok = is_x_eq_x(a, b, CHECK_CAP_SUB, errorf, opt);
  outside_check_end(saved);
  return ok;
}

bool is_eqtype_exact(ast_t* a, ast_t* b, errorframe_t* errorf, pass_opt_t* opt)
{
  outside_check_t saved = outside_check_begin();
  bool ok = is_x_eq_x(a, b, CHECK_CAP_EQ, errorf, opt);
  outside_check_end(saved);
  return ok;
}

bool is_eqtype_exact_noting_guard(ast_t* a, ast_t* b, bool* guard_stopped,
  pass_opt_t* opt)
{
  stops_t before = stops_now();
  bool saved_sr = sound_refutation;

  if(!sound_refutation && (a != NULL) && (b != NULL) &&
    is_type_closed(a, opt) && is_type_closed(b, opt))
    sound_refutation = true;

  outside_check_t saved = outside_check_begin();
  bool ok = is_x_eq_x(a, b, CHECK_CAP_EQ, NULL, opt);
  sound_refutation = saved_sr;
  *guard_stopped = !ok && stopped_since(before);
  outside_check_end_noting(saved, *guard_stopped);
  stops_restore(before);
  return ok;
}

bool is_sub_provides(ast_t* type, ast_t* provides, errorframe_t* errorf,
  pass_opt_t* opt)
{
  pony_assert(ast_id(type) == TK_NOMINAL);
  outside_check_t saved = outside_check_begin();
  bool ok = is_nominal_sub_structural(type, provides, errorf, opt);
  outside_check_end(saved);
  return ok;
}

bool is_literal(ast_t* type, const char* name)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = counted_unfold(type);

    if(unfolded == NULL)
      return false;

    bool r = is_literal(unfolded, name);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(type) != TK_NOMINAL)
    return false;

  // Don't have to check the module, since literals are all builtins.
  return !strcmp(ast_name(ast_childidx(type, 1)), name);
}

bool is_bare_cap_set(ast_t* type)
{
  if((type == NULL) || (ast_id(type) != TK_NOMINAL))
    return false;

  AST_GET_CHILDREN(type, package, id);

  // A program can have a type with this name, but not in the package $0.
  return (ast_id(package) == TK_ID) && !strcmp(ast_name(package), "$0") &&
    !strcmp(ast_name(id), BARE_CAP_SET_NAME);
}

bool is_pointer(ast_t* type)
{
  return is_literal(type, "Pointer");
}

bool is_nullable_pointer(ast_t* type)
{
  return is_literal(type, "NullablePointer");
}

bool is_none(ast_t* type)
{
  return is_literal(type, "None");
}

bool is_env(ast_t* type)
{
  return is_literal(type, "Env");
}

bool each_member_is(ast_t* type, bool (*is_type)(ast_t* type))
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = counted_unfold(type);
    bool r = (unfolded != NULL) && each_member_is(unfolded, is_type);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(type) != TK_UNIONTYPE)
    return is_type(type);

  for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
  {
    if(!each_member_is(m, is_type))
      return false;
  }

  return true;
}

// Whether `type` is the concrete primitive `*first`, or a union with only that
// primitive, whatever the capabilities. If `*first` is NULL, sets it to a copy
// of the first primitive in `type`.
static bool is_written_as(ast_t* type, ast_t** first, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(type);
      bool r = (unfolded != NULL) && is_written_as(unfolded, first, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_ARROW:
      return is_written_as(ast_childidx(type, 1), first, opt);

    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!is_written_as(m, first, opt))
          return false;
      }

      return true;

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || (ast_id(def) != TK_PRIMITIVE))
        return false;

      if(*first == NULL)
      {
        *first = ast_dup(type);
        return true;
      }

      return (def == (ast_t*)ast_data(*first)) &&
        is_subtype_ignore_cap(type, *first, NULL, opt) &&
        is_subtype_ignore_cap(*first, type, NULL, opt);
    }

    default:
      return false;
  }
}

ast_t* one_primitive(ast_t* type, pass_opt_t* opt)
{
  ast_t* first = NULL;

  if(is_written_as(type, &first, opt))
    return first;

  ast_free_unattached(first);
  return NULL;
}

bool is_runtime_options(ast_t* type)
{
  return is_literal(type, "RuntimeOptions");
}

bool is_bool(ast_t* type)
{
  return is_literal(type, "Bool");
}

bool is_float(ast_t* type)
{
  return is_literal(type, "F32") || is_literal(type, "F64");
}

bool is_integer(ast_t* type)
{
  return
    is_literal(type, "I8") ||
    is_literal(type, "I16") ||
    is_literal(type, "I32") ||
    is_literal(type, "I64") ||
    is_literal(type, "I128") ||
    is_literal(type, "ILong") ||
    is_literal(type, "ISize") ||
    is_literal(type, "U8") ||
    is_literal(type, "U16") ||
    is_literal(type, "U32") ||
    is_literal(type, "U64") ||
    is_literal(type, "U128") ||
    is_literal(type, "ULong") ||
    is_literal(type, "USize");
}

bool is_machine_word(ast_t* type)
{
  return is_bool(type) || is_integer(type) || is_float(type);
}

bool is_signed(ast_t* type)
{
  return
    is_literal(type, "I8") ||
    is_literal(type, "I16") ||
    is_literal(type, "I32") ||
    is_literal(type, "I64") ||
    is_literal(type, "I128") ||
    is_literal(type, "ILong") ||
    is_literal(type, "ISize");
}

uint32_t integer_min_width(ast_t* type, int data_models)
{
  static const struct
  {
    const char* name;
    uint32_t width;
  } fixed[] =
  {
    { "I8", 8 }, { "U8", 8 },
    { "I16", 16 }, { "U16", 16 },
    { "I32", 32 }, { "U32", 32 },
    { "I64", 64 }, { "U64", 64 },
    { "I128", 128 }, { "U128", 128 }
  };

  for(size_t i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++)
  {
    if(is_literal(type, fixed[i].name))
      return fixed[i].width;
  }

  int narrow = DATA_MODEL_ILP32;

  if(is_literal(type, "ILong") || is_literal(type, "ULong"))
    narrow |= DATA_MODEL_LLP64;
  else
    pony_assert(is_literal(type, "ISize") || is_literal(type, "USize"));

  return ((data_models == 0) || ((data_models & narrow) != 0)) ? 32 : 64;
}

// What `constructable` found in a part of a type alias's declaration: the
// alias's body, or the default type argument of one of its type parameters.
typedef struct followed_declaration_t
{
  // The alias for its body, or the type parameter for its default.
  ast_t* from;

  ast_t* alias;

  // The alias's own type parameters that it got to.
  astlist_t* params;

  struct followed_declaration_t* next;
} followed_declaration_t;

// What a search of `constructable` followed. None of it made a type parameter
// constructable, or the search would have ended.
typedef struct constructable_search_t
{
  astlist_t* typeparams;
  followed_declaration_t* declarations;

  // If this isn't NULL, a type parameter for which the answer is `assumption`.
  ast_t* assumed;
  bool assumption;

  // If not NULL, alias type parameters (AST_FLAG_ALIAS_TYPEPARAM) whose type
  // arguments count in place of the alias's type parameters.
  ast_t* alias_typeparams;
  ast_t* alias_typeargs;
} constructable_search_t;

static bool declares_constructable(ast_t* typeparam,
  constructable_search_t* search);

static bool alias_constructable(ast_t* ref, followed_declaration_t* in,
  constructable_search_t* search);

// Whether `type` is written as a union in the source, even one that has been
// reduced to one type or joined into one tuple. Only for a type parameter's
// written constraint, a part of a type alias's body, or a type argument of an
// alias or a lambda type. Elsewhere, a type can be a copy of one that was
// written as a union.
static bool written_as_union(ast_t* type)
{
  return (ast_id(type) == TK_UNIONTYPE) ||
    ast_checkflag(type, AST_FLAG_WRITTEN_AS_UNION);
}

// Whether `type` makes a type parameter constructable. It is written in the
// type parameter's constraint or in the part of an alias's declaration that
// `in` is for, or it is a type argument that the constraint gets. A type
// parameter of that alias gives false here and is added to `in->params`. The
// caller has to check the type argument for it. The walk doesn't expand an
// alias, because that loses which types were written as a union.
static bool constructable(ast_t* type, followed_declaration_t* in,
  constructable_search_t* search)
{
  if((type == NULL) || written_as_union(type) ||
    ast_checkflag(type, AST_FLAG_NOT_CONSTRUCTABLE))
    return false;

  switch(ast_id(type))
  {
    case TK_NONE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      return false;

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(constructable(child, in, search))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return false;

      switch(ast_id(def))
      {
        case TK_INTERFACE:
        case TK_TRAIT:
        {
          ast_t* members = ast_childidx(def, 4);
          ast_t* member = ast_child(members);

          while(member != NULL)
          {
            if(ast_id(member) == TK_NEW)
              return true;

            if(ast_id(member) == TK_METHODGROUP)
            {
              if(ast_id(ast_child(member)) == TK_NEW)
                return true;
            }

            member = ast_sibling(member);
          }

          return false;
        }

        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
        case TK_ACTOR:
          return true;

        default: {}
      }
      break;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(in != NULL)
      {
        ast_t* params = ast_childidx(in->alias, 1);
        int index = typeparam_root_index(params, typeparam_root(def));

        if(index >= 0)
        {
          ast_t* param = ast_childidx(params, index);

          if(astlist_find(in->params, param) == NULL)
            in->params = astlist_push(in->params, param);

          return false;
        }
      }

      if((search->assumed != NULL) && (typeparam_root(def) == search->assumed))
        return search->assumption;

      if((search->alias_typeparams != NULL) && (search->alias_typeargs != NULL))
      {
        int index = typeparam_root_index(search->alias_typeparams,
          typeparam_root(def));

        if((index >= 0) &&
          ast_checkflag(ast_childidx(search->alias_typeparams, index),
            AST_FLAG_ALIAS_TYPEPARAM))
        {
          // The type argument is written outside of the alias.
          ast_t* saved_params = search->alias_typeparams;
          ast_t* saved_args = search->alias_typeargs;
          search->alias_typeparams = NULL;
          search->alias_typeargs = NULL;
          bool ok = constructable(ast_childidx(saved_args, index), NULL,
            search);
          search->alias_typeparams = saved_params;
          search->alias_typeargs = saved_args;
          return ok;
        }
      }

      return declares_constructable(def, search);
    }

    case TK_TYPEALIASREF:
      return alias_constructable(type, in, search);

    default: {}
  }

  pony_assert(0);
  return false;
}

// Whether `type`, which is the body of `alias` or the default type argument of
// one of its type parameters, makes a type parameter constructable. If not,
// sets `params` to the alias's own type parameters that it got to. `from` is
// the alias or the type parameter with the default. Each part is followed only
// once, because a chain of aliases can use the one before it more than once in
// each step.
static bool declaration_constructable(ast_t* from, ast_t* type, ast_t* alias,
  constructable_search_t* search, astlist_t** params)
{
  for(followed_declaration_t* d = search->declarations; d != NULL; d = d->next)
  {
    if(d->from == from)
    {
      *params = d->params;
      return false;
    }
  }

  followed_declaration_t* d = POOL_ALLOC(followed_declaration_t);
  d->from = from;
  d->alias = alias;
  d->params = NULL;
  bool ok = constructable(type, d, search);
  d->next = search->declarations;
  search->declarations = d;
  *params = d->params;
  return ok;
}

// Whether a type argument of `ref`, a reference to an alias, makes a type
// parameter constructable. Only looks at the type arguments for `params`, which
// are type parameters of the alias, and, where `ref` leaves one out, for the
// ones that its default names. Several defaults can name the same type
// parameter, so this skips the ones in `seen` and adds the rest to it. `in` is
// as in `constructable`.
static bool typeargs_constructable(ast_t* ref, astlist_t* params,
  astlist_t** seen, followed_declaration_t* in, constructable_search_t* search)
{
  for(; params != NULL; params = astlist_next(params))
  {
    ast_t* param = astlist_data(params);

    if(astlist_find(*seen, param) != NULL)
      continue;

    *seen = astlist_push(*seen, param);
    ast_t* arg = ast_childidx(ast_childidx(ref, 1), ast_index(param));

    if(!ast_checkflag(arg, AST_FLAG_DEFAULT_TYPEARG))
    {
      if(constructable(arg, in, search))
        return true;

      continue;
    }

    // Follow the default in the alias's declaration, not `arg`, which is a copy
    // of it.
    astlist_t* named;

    if(declaration_constructable(param, ast_childidx(param, 2),
      (ast_t*)ast_data(ref), search, &named) ||
      typeargs_constructable(ref, named, seen, in, search))
      return true;
  }

  return false;
}

// `constructable` for `ref`, a reference to an alias.
static bool alias_constructable(ast_t* ref, followed_declaration_t* in,
  constructable_search_t* search)
{
  ast_t* def = (ast_t*)ast_data(ref);

  if((def == NULL) || (ast_id(def) != TK_TYPE))
    return false;

  astlist_t* params;

  if(declaration_constructable(def, typealias_body(def), def, search, &params))
    return true;

  astlist_t* seen = NULL;
  bool ok = typeargs_constructable(ref, params, &seen, in, search);
  astlist_free(seen);
  return ok;
}

static bool declares_constructable(ast_t* typeparam,
  constructable_search_t* search)
{
  ast_t* root = typeparam_root(typeparam);

  if((root == NULL) || (astlist_find(search->typeparams, root) != NULL))
    return false;

  search->typeparams = astlist_push(search->typeparams, root);
  return constructable(typeparam_written_constraint(root), NULL, search);
}

static void constructable_search_free(constructable_search_t* search)
{
  astlist_free(search->typeparams);

  while(search->declarations != NULL)
  {
    followed_declaration_t* next = search->declarations->next;
    astlist_free(search->declarations->params);
    POOL_FREE(followed_declaration_t, search->declarations);
    search->declarations = next;
  }
}

bool is_constructable(ast_t* typeparam)
{
  constructable_search_t search = {NULL, NULL, NULL, false, NULL, NULL};
  bool ok = declares_constructable(typeparam, &search);
  constructable_search_free(&search);
  return ok;
}

bool is_constructable_with_typeargs(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs)
{
  bool has_args = (typeparams != NULL) && (typeargs != NULL) &&
    (ast_id(typeparams) == TK_TYPEPARAMS) &&
    (ast_id(typeargs) == TK_TYPEARGS);
  constructable_search_t search = {NULL, NULL, NULL, false,
    has_args ? typeparams : NULL, has_args ? typeargs : NULL};
  bool ok = declares_constructable(typeparam, &search);
  constructable_search_free(&search);
  return ok;
}

bool is_constructable_in(ast_t* typeparam, ast_t* lambda_type, pass_opt_t* opt)
{
  if((lambda_type != NULL) && (ast_id(lambda_type) == TK_NOMINAL) &&
    (ast_data(lambda_type) != NULL) &&
    is_alias_lambda_type((ast_t*)ast_data(lambda_type), opt))
  {
    ast_t* def = (ast_t*)ast_data(lambda_type);
    return is_constructable_with_typeargs(typeparam, ast_childidx(def, 1),
      ast_childidx(lambda_type, 2));
  }

  return is_constructable(typeparam);
}

static bool constructable_if(ast_t* type, ast_t* assumed, bool assumption)
{
  constructable_search_t search = {NULL, NULL, assumed, assumption,
    NULL, NULL};
  bool ok = constructable(type, NULL, &search);
  constructable_search_free(&search);
  return ok;
}

// What a type stands for if it is an alias, or a type parameter of an alias: a
// type written as a union, a type parameter of the alias that it is written in,
// or anything else (both are NULL).
typedef struct stands_for_t
{
  ast_t* written_union;
  ast_t* param;
} stands_for_t;

// What the body of the alias `from` stands for, or what the default type
// argument of the type parameter `from` does.
typedef struct declared_type_t
{
  ast_t* from;
  stands_for_t stands_for;
  struct declared_type_t* next;
} declared_type_t;

static stands_for_t type_stands_for(ast_t* type, ast_t* alias,
  declared_type_t** seen);

// `type` is the type that `from` declares, and `alias` is the alias that it is
// written in. Each one is followed only once, because a chain of aliases can
// use the one before it more than once in each step.
static stands_for_t declared_stands_for(ast_t* from, ast_t* type, ast_t* alias,
  declared_type_t** seen)
{
  for(declared_type_t* d = *seen; d != NULL; d = d->next)
  {
    if(d->from == from)
      return d->stands_for;
  }

  stands_for_t stands_for = type_stands_for(type, alias, seen);
  declared_type_t* d = POOL_ALLOC(declared_type_t);
  d->from = from;
  d->stands_for = stands_for;
  d->next = *seen;
  *seen = d;
  return stands_for;
}

// `type` is written in the declaration of `alias`, or outside of any alias if
// that is NULL. This follows what is written, because an unfold loses which
// types were written as a union.
static stands_for_t type_stands_for(ast_t* type, ast_t* alias,
  declared_type_t** seen)
{
  stands_for_t none = {NULL, NULL};

  while(type != NULL)
  {
    if(written_as_union(type))
    {
      stands_for_t in_union = {type, NULL};
      return in_union;
    }

    switch(ast_id(type))
    {
      case TK_ARROW:
        type = ast_childidx(type, 1);
        break;

      case TK_TYPEPARAMREF:
      {
        if(alias == NULL)
          return none;

        ast_t* params = ast_childidx(alias, 1);
        int index = typeparam_root_index(params,
          typeparam_root((ast_t*)ast_data(type)));

        if(index < 0)
          return none;

        stands_for_t param = {NULL, ast_childidx(params, index)};
        return param;
      }

      case TK_TYPEALIASREF:
      {
        ast_t* def = (ast_t*)ast_data(type);

        if((def == NULL) || (ast_id(def) != TK_TYPE))
          return none;

        stands_for_t body = declared_stands_for(def, typealias_body(def), def,
          seen);
        ast_t* arg = NULL;

        while((arg == NULL) && (body.param != NULL))
        {
          arg = ast_childidx(ast_childidx(type, 1), ast_index(body.param));

          // The type argument is a copy of the default. The default itself can
          // name the type parameters before it.
          if((arg != NULL) && ast_checkflag(arg, AST_FLAG_DEFAULT_TYPEARG))
          {
            arg = NULL;
            body = declared_stands_for(body.param, ast_childidx(body.param, 2),
              def, seen);
          }
        }

        if(arg == NULL)
          return body;

        type = arg;
        break;
      }

      default:
        return none;
    }
  }

  return none;
}

ast_t* receiver_written_union(ast_t* type)
{
  declared_type_t* seen = NULL;
  ast_t* written_union = type_stands_for(type, NULL, &seen).written_union;

  while(seen != NULL)
  {
    declared_type_t* next = seen->next;
    POOL_FREE(declared_type_t, seen);
    seen = next;
  }

  return written_union;
}

bool is_constructable_constraint(ast_t* type)
{
  return constructable_if(type, NULL, false);
}

bool constructable_depends_on(ast_t* type, ast_t* typeparam)
{
  ast_t* root = typeparam_root(typeparam);
  return constructable_if(type, root, true) &&
    !constructable_if(type, root, false);
}

void explain_not_constructable(ast_t* typeparam, pass_opt_t* opt)
{
  ast_error_continue(opt->check.errors, typeparam_root(typeparam), "%s",
    why_not_constructable);
}

#define CONCRETE_REJECTED_DEF ((uintptr_t)1u)
#define CONCRETE_REJECTED_STOPPED ((uintptr_t)2u)

// One search of guarantees_concrete. It runs in rounds. A round follows each
// distinct reference to an alias or a type parameter at most once, because the
// time can double at each one that it follows again. References to one alias
// with different type arguments are distinct. A reference that the round is
// still inside counts as false, so a false answer can be wrong, but a true
// answer never is. The next round starts with the true answers. The search ends
// when the answer for the whole type is true, or when a round finds no new true
// answer.
typedef struct concrete_search_t
{
  // The type parameters that the type can refer to, or NULL.
  ast_t* siblings;

  // The references found to guarantee a concrete type. These stay for the
  // whole search.
  alias_memo_t* concrete;

  // Every reference that this round has followed. Look in `concrete` first: a
  // reference that is there can be here too. CONCRETE_REJECTED_DEF is a
  // definite false. CONCRETE_REJECTED_STOPPED is a reference that the round is
  // still inside, or a false that was inconclusive when the round left it, even
  // if what it stopped at turned out to be a definite false later.
  alias_memo_t* rejected;

  // Whether this round added a reference to `concrete`.
  bool found_concrete;

  // Whether a failure in the current subtree was inconclusive (a cycle,
  // unfold cutoff, or a compound, adapted, or modified type that can still
  // collapse to one concrete type).
  bool stopped;
} concrete_search_t;

static bool reference_guarantees_concrete(ast_t* type,
  concrete_search_t* search, pass_opt_t* opt);

// Whether no type argument can fit union member `m` as a constraint. False if it
// can't tell, and then a finite check gives up.
static bool union_member_fits_none(ast_t* m, pass_opt_t* opt)
{
  if((ast_id(m) != TK_ISECTTYPE) && (ast_id(m) != TK_TUPLETYPE) &&
    (ast_id(m) != TK_TYPEALIASREF))
    return false;

  ast_t* isect = ast_from(m, TK_ISECTTYPE);
  ast_append(isect, ast_dup(m));
  fits_walk_t walk = {NULL, 0};
  stops_t before = stops_now();
  bool saved_sr = sound_refutation;
  sound_refutation = false;
  unfold_scope_begin();
  fits_t fits = constraint_fits(isect, BOUNDS_UNTRIED, false, &walk, opt);
  unfold_scope_end();
  sound_refutation = saved_sr;

  if(fits == FITS_UNKNOWN)
    finite_give_up();

  stops_restore(before);
  ast_free_unattached(isect);
  return fits == FITS_NONE;
}

// Whether is_concrete holds for every type argument that fits the constraint
// `type`, so that a constructable type parameter can take it. A capability set
// or a union of types that differ admits a union of concrete types, which isn't
// concrete. For a reference to a type parameter in `search->siblings`, its
// constraint there is checked too. False when it can't tell.
static bool guarantees_concrete(ast_t* type, concrete_search_t* search,
  pass_opt_t* opt)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      switch(cap_single(type))
      {
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
          return is_concrete(type);

        default:
          return false;
      }

    case TK_ISECTTYPE:
    {
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(guarantees_concrete(m, search, opt))
          return true;
      }

      // A multi-member intersection can narrow members to one concrete type or
      // be uninhabited (for example `(T1 ref & T2 val)`).
      ast_t* first = ast_child(type);

      if((first != NULL) && (ast_sibling(first) != NULL))
      {
        capset_t common_caps = capset_of(TK_CAP_ANY, TK_NONE);

        for(ast_t* m = first; m != NULL; m = ast_sibling(m))
        {
          if((ast_id(m) != TK_NOMINAL) || is_concrete(m) ||
            !cap_series_empty(m) || (type_eph(m) != TK_NONE))
          {
            search->stopped = true;
            return false;
          }

          common_caps &= capset_of(type_cap(m), TK_NONE);

          if(common_caps == CAPSET_NONE)
          {
            search->stopped = true;
            return false;
          }
        }
      }

      return false;
    }

    case TK_UNIONTYPE:
    {
      bool all_concrete = true;
      bool any_stopped = false;
      bool all_plain_nominal = true;
      ast_t* first_live = NULL;
      size_t live_count = 0;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(union_member_fits_none(m, opt))
        {
          all_plain_nominal = false;
          continue;
        }

        if(first_live == NULL)
          first_live = m;

        live_count++;

        if(ast_id(m) != TK_NOMINAL)
          all_plain_nominal = false;

        bool saved_stopped = search->stopped;
        search->stopped = false;
        bool m_ok = guarantees_concrete(m, search, opt);
        bool m_stopped = search->stopped;
        search->stopped = saved_stopped;

        if(!m_ok)
        {
          if(!m_stopped)
            return false;

          all_concrete = false;
          any_stopped = true;
        }
      }

      if(!all_concrete)
      {
        if(any_stopped)
          search->stopped = true;

        return false;
      }

      if(first_live == NULL)
      {
        search->stopped = true;
        return false;
      }

      if(live_count == 1)
        return true;

      parts_check_t check = parts_check_start();

      for(ast_t* m = ast_sibling(first_live); m != NULL; m = ast_sibling(m))
      {
        if(union_member_fits_none(m, opt))
          continue;

        if(!parts_check_add(&check,
          is_x_eq_x(first_live, m, CHECK_CAP_SUB, NULL, opt)))
        {
          if(!all_plain_nominal || stopped_since(check.start))
            search->stopped = true;

          return false;
        }
      }

      if(!check.ok)
        search->stopped = true;

      return check.ok;
    }

    case TK_ARROW:
    {
      // An origin with one capability adapts one concrete type to another.
      AST_GET_CHILDREN(type, left, right);
      bool left_ok = true;

      switch(ast_id(left))
      {
        case TK_THISTYPE:
        case TK_DISPATCHTHIS:
        case TK_DISPATCHTHIS_KEPT:
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
          break;

        default:
          left_ok = guarantees_concrete(left, search, opt);
          break;
      }

      if(left_ok && guarantees_concrete(right, search, opt))
        return true;

      // Viewpoint adaptation can collapse capabilities on `right` (e.g.
      // `val->B` for `B: C #read`) or ignore `left`'s concreteness (e.g.
      // `A->C val`, `V->C ref`).
      if((ast_id(right) != TK_NOMINAL) || is_concrete(right))
        search->stopped = true;

      return false;
    }

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      const void* known;

      if(alias_memo_get(search->concrete, type, &known))
        return true;

      if(alias_memo_get(search->rejected, type, &known))
      {
        if((uintptr_t)known == CONCRETE_REJECTED_STOPPED)
          search->stopped = true;

        return false;
      }

      alias_memo_add(&search->rejected, type,
        (const void*)CONCRETE_REJECTED_STOPPED);

      bool saved_stopped = search->stopped;
      search->stopped = false;
      bool ok = reference_guarantees_concrete(type, search, opt);

      if(ok)
      {
        alias_memo_add(&search->concrete, type, NULL);
        search->found_concrete = true;
        search->stopped = false;
      } else if(!search->stopped) {
        alias_memo_add(&search->rejected, type,
          (const void*)CONCRETE_REJECTED_DEF);
      }

      search->stopped = search->stopped || saved_stopped;
      return ok;
    }

    default: {}
  }

  return false;
}

static bool constraint_gives_concrete(ast_t* def, concrete_search_t* search,
  pass_opt_t* opt)
{
  ast_t* constraint = ast_childidx(def, 1);

  // A type parameter without a constraint has itself as its constraint. Any
  // type fits it, wherever the search is, so this doesn't set `stopped`.
  return !is_own_constraint(constraint, def) &&
    guarantees_concrete(constraint, search, opt);
}

static bool reference_guarantees_concrete(ast_t* type,
  concrete_search_t* search, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = counted_unfold(type);

    if(unfolded == NULL)
    {
      search->stopped = true;
      return false;
    }

    bool ok = guarantees_concrete(unfolded, search, opt);
    ast_free_unattached(unfolded);
    return ok;
  }

  ast_t* def = (ast_t*)ast_data(type);

  if(is_constructable(def))
    return true;

  ast_t* root = typeparam_root(def);

  if(root == NULL)
    return false;

  ast_t* siblings = search->siblings;
  int index = (siblings != NULL) ?
    typeparam_root_index(siblings, root) : -1;

  // A copy counts by the constraint of the type parameter it is a copy of.
  ast_t* origin = (def == root) ? program_alpha_origin(root) : NULL;
  ast_t* declared = (origin != NULL) ? origin : def;

  // The constraint in `siblings` is the declared one with more filled in, so
  // the declared one doesn't have to be checked too.
  if(((index < 0) || (def != root)) &&
    constraint_gives_concrete(declared, search, opt))
    return true;

  bool ok = (index >= 0) &&
    constraint_gives_concrete(ast_childidx(siblings, index), search, opt);

  if(!ok && (!cap_series_empty(type) || (type_eph(type) != TK_NONE) ||
    ((type_start_cap(type) != TK_NONE) &&
      (type_start_cap(type) != typeparam_constraint_cap(type)))))
    search->stopped = true;

  return ok;
}

// Whether guarantees_concrete holds for the constraint `type`. `siblings` is as
// in concrete_search_t. Sets `*stopped` (if non-NULL) to whether a false isn't a
// definite one. If it's false because a check stopped, a finite check gives up.
static bool constraint_guarantees_concrete(ast_t* type, ast_t* siblings,
  bool* stopped, pass_opt_t* opt)
{
  concrete_search_t search = {siblings, NULL, NULL, false, false};
  stops_t before = stops_now();
  bool saved = set_ignore_eph(false);
  bool ok;

  do
  {
    stops_restore(before);
    search.stopped = false;
    search.found_concrete = false;
    ok = guarantees_concrete(type, &search, opt);
    alias_memo_free(search.rejected);
    search.rejected = NULL;
  } while(!ok && search.found_concrete);

  set_ignore_eph(saved);

  bool check_stopped = stopped_since(before);

  if(stopped != NULL)
    *stopped = search.stopped || check_stopped;

  // stops_restore drops the stop, and a caller can take a false for a definite
  // no.
  if(!ok && check_stopped)
    finite_give_up();

  stops_restore(before);
  alias_memo_free(search.concrete);
  return ok;
}

// Whether a type parameter with the constraint `type` needs a concrete type
// argument. `siblings` is as for constraint_guarantees_concrete. A check can
// fail because this is true.
static bool constraint_needs_concrete(ast_t* type, ast_t* siblings,
  pass_opt_t* opt)
{
  size_t saved_floor = finite_floor_begin();
  bool needs = constraint_guarantees_concrete(type, siblings, NULL, opt);
  non_monotone_floor = saved_floor;
  return needs;
}

bool admits_only_concrete(ast_t* type, pass_opt_t* opt)
{
  return constraint_needs_concrete(type, NULL, opt);
}

static bool typeparam_needs_concrete(ast_t* tp, ast_t* siblings,
  pass_opt_t* opt)
{
  if(is_constructable(tp))
    return true;

  ast_t* c = ast_childidx(tp, 1);

  if((c != NULL) && (ast_id(c) != TK_NONE) && !is_own_constraint(c, tp) &&
    constraint_needs_concrete(c, siblings, opt))
    return true;

  ast_t* root = typeparam_root(tp);

  if(root == tp)
    return false;

  ast_t* rc = ast_childidx(root, 1);
  return (rc != NULL) && (ast_id(rc) != TK_NONE) &&
    !is_own_constraint(rc, root) && constraint_needs_concrete(rc, NULL, opt);
}

bool typeparam_constructable_agrees(ast_t* needs, ast_t* gives,
  ast_t* gives_constraint, ast_t* siblings, pass_opt_t* opt)
{
  if(is_constructable(gives))
    return true;

  ast_t* parent = ast_parent(needs);
  ast_t* needs_siblings =
    ((parent != NULL) && (ast_id(parent) == TK_TYPEPARAMS)) ? parent : NULL;

  if(!typeparam_needs_concrete(needs, needs_siblings, opt))
    return true;

  bool gives_stopped = false;
  bool gives_concrete = constraint_guarantees_concrete(gives_constraint,
    siblings, &gives_stopped, opt);

  if(!gives_concrete && gives_stopped && sound_refutation)
    subtype_record_refutation_stop();

  return gives_concrete;
}

static bool is_concrete_rec(ast_t* type, alias_memo_t** seen);

// Whether the viewpoint origin `left` gives one type for each type that is read
// through it. A union or an open type parameter can give several, one for each
// capability it can have.
static bool origin_gives_one(ast_t* left, alias_memo_t** seen)
{
  // Each use of the alias checks what the type argument puts here.
  if(typealias_param_in(left))
    return true;

  switch(ast_id(left))
  {
    case TK_THISTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return true;

    case TK_NOMINAL:
      return !is_cap_set(cap_single(left)) || is_concrete_rec(left, seen);

    default: {}
  }

  return is_concrete_rec(left, seen);
}

// `seen` has the aliases that the search has followed. None of them is
// concrete, or the search would have ended.
static bool is_concrete_rec(ast_t* type, alias_memo_t** seen)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      return false;

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(is_concrete_rec(child, seen))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return false;

      switch(ast_id(def))
      {
        case TK_INTERFACE:
        case TK_TRAIT:
          return false;

        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
        case TK_ACTOR:
          return true;

        default: {}
      }
      break;
    }

    case TK_TYPEPARAMREF:
      return is_constructable((ast_t*)ast_data(type));

    case TK_ARROW:
      return origin_gives_one(ast_child(type), seen) &&
        is_concrete_rec(ast_childidx(type, 1), seen);

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return false;

      ast_t* unfolded = counted_unfold(type);
      if(unfolded == NULL)
        return false;
      alias_memo_add(seen, type, NULL);
      bool ok = is_concrete_rec(unfolded, seen);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool is_concrete(ast_t* type)
{
  alias_memo_t* seen = NULL;
  bool ok = is_concrete_rec(type, &seen);
  alias_memo_free(seen);
  return ok;
}

bool has_isect(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_isect(child))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = count_unfolded(typealias_unfold(type));
      bool r = (unfolded != NULL) && has_isect(unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    default:
      return false;
  }
}

bool is_distinct_concrete_nominal(ast_t* a, ast_t* b)
{
  return (ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL) &&
    is_concrete(a) && is_concrete(b) && (ast_data(a) != ast_data(b));
}

// `seen` has the references to aliases and type parameters that aren't known. A
// type can name one reference many times.
static bool is_known_rec(ast_t* type, alias_memo_t** seen)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      return false;

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(is_known_rec(child, seen))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return false;

      switch(ast_id(def))
      {
        case TK_INTERFACE:
        case TK_TRAIT:
          return false;

        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
        case TK_ACTOR:
          return true;

        default: {}
      }
      break;
    }

    case TK_ARROW:
      return is_known_rec(ast_childidx(type, 1), seen);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return false;

      ast_t* target = (ast_id(type) == TK_TYPEALIASREF) ?
        counted_unfold(type) : typeparam_constraint(type);
      bool ok = is_known_rec(target, seen);
      ast_free_unattached(target);

      if(!ok)
        alias_memo_add(seen, type, NULL);

      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool is_known(ast_t* type)
{
  alias_memo_t* seen = NULL;
  bool ok = is_known_rec(type, &seen);
  alias_memo_free(seen);
  return ok;
}

ast_t* concrete_type(ast_t* type)
{
  pony_assert(is_known(type));

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(!is_known(child))
        child = ast_sibling(child);

      return concrete_type(child);
    }

    case TK_ARROW:
      return concrete_type(ast_childidx(type, 1));

    case TK_TYPEPARAMREF:
      return concrete_type(typeparam_constraint(type));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = count_unfolded(typealias_unfold(type));
      ast_t* r = concrete_type(unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    default:
      return ast_dup(type);
  }
}

bool is_alias_lambda_type(ast_t* def, pass_opt_t* opt)
{
  return (def != NULL) &&
    ast_has_annotation(def, ALIAS_LAMBDA_ANNOTATION, opt->strtab);
}

bool is_addressof_type(ast_t* def, pass_opt_t* opt)
{
  return (def != NULL) &&
    ast_has_annotation(def, ADDRESSOF_TYPE_ANNOTATION, opt->strtab);
}

// `seen` has the aliases that the search has followed. None of them is bare, or
// the search would have ended.
static bool is_bare_rec(ast_t* type, alias_memo_t** seen)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);
      while(child != NULL)
      {
        if(is_bare_rec(child, seen))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return is_bare_def(def);
    }

    case TK_ARROW:
      return is_bare_rec(ast_childidx(type, 1), seen);

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return false;

      ast_t* unfolded = counted_unfold(type);
      if(unfolded == NULL)
        return false;
      alias_memo_add(seen, type, NULL);
      bool ok = is_bare_rec(unfolded, seen);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TYPEPARAMREF:
    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return false;

    default : {}
  }

  pony_assert(0);
  return false;
}

bool is_bare(ast_t* type, pass_opt_t* opt)
{
  (void)opt;

  alias_memo_t* seen = NULL;
  bool ok = is_bare_rec(type, &seen);
  alias_memo_free(seen);
  return ok;
}

bool is_directly_bare(ast_t* type, pass_opt_t* opt)
{
  return type_union_member(type, opt) == UNION_MEMBER_BARE;
}

bool is_bare_element_in_cap_set(ast_t* element, ast_t* type, pass_opt_t* opt)
{
  return is_bare_cap_set(type) && is_directly_bare(element, opt);
}

const char* bare_lambda_method(ast_t* type, pass_opt_t* opt)
{
  if(!is_known(type) || !is_bare(type, opt))
    return NULL;

  ast_t* run_type = concrete_type(type);
  ast_t* members = ast_childidx((ast_t*)ast_data(run_type), 4);
  ast_free_unattached(run_type);

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
  {
    if((ast_id(member) == TK_FUN) && (ast_id(ast_child(member)) == TK_AT))
      return ast_name(ast_childidx(member, 1));
  }

  pony_assert(0);
  return NULL;
}

union_member_t type_union_member(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return UNION_MEMBER_OK;

      if(ast_id(def) == TK_STRUCT)
        return UNION_MEMBER_STRUCT;

      if(is_bare(type, opt))
        return UNION_MEMBER_BARE;

      return UNION_MEMBER_OK;
    }

    case TK_ARROW:
      return type_union_member(ast_childidx(type, 1), opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = counted_unfold(type);

      if(unfolded == NULL)
        return UNION_MEMBER_OK;

      union_member_t kind = type_union_member(unfolded, opt);
      ast_free_unattached(unfolded);
      return kind;
    }

    default: {}
  }

  return UNION_MEMBER_OK;
}

ast_t* typeexpr_forbidden_member(ast_t* type, pass_opt_t* opt,
  union_member_t* kind, bool* other)
{
  pony_assert((ast_id(type) == TK_UNIONTYPE) ||
    (ast_id(type) == TK_ISECTTYPE));
  ast_t* found = NULL;
  *kind = UNION_MEMBER_OK;

  if(other != NULL)
    *other = false;

  for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
  {
    ast_t* m_found;
    union_member_t m_kind;
    bool m_other = false;

    if((ast_id(m) == TK_UNIONTYPE) || (ast_id(m) == TK_ISECTTYPE))
    {
      m_found = typeexpr_forbidden_member(m, opt, &m_kind, &m_other);
    } else {
      m_kind = type_union_member(m, opt);
      m_found = (m_kind != UNION_MEMBER_OK) ? m : NULL;
      m_other = (m_found == NULL);
    }

    if((m_found != NULL) && ((found == NULL) ||
      ((*kind != UNION_MEMBER_STRUCT) && (m_kind == UNION_MEMBER_STRUCT))))
    {
      found = m_found;
      *kind = m_kind;
    }

    if((other != NULL) && m_other)
      *other = true;
  }

  return found;
}

const char* union_member_desc(union_member_t kind)
{
  pony_assert(kind != UNION_MEMBER_OK);
  return (kind == UNION_MEMBER_STRUCT) ? "a struct" : "a bare type";
}

const char* typeexpr_desc(ast_t* type)
{
  pony_assert((ast_id(type) == TK_UNIONTYPE) ||
    (ast_id(type) == TK_ISECTTYPE));
  return (ast_id(type) == TK_UNIONTYPE) ? "a union type" :
    "an intersection type";
}

typedef struct entity_visit_t
{
  ast_t* def;
  const struct entity_visit_t* prev;
} entity_visit_t;

static bool entity_has_members(ast_t* def, const entity_visit_t* visited);

static bool provides_has_members(ast_t* type, const entity_visit_t* visited)
{
  switch(ast_id(type))
  {
    case TK_PROVIDES:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(provides_has_members(child, visited))
          return true;
      }
      return false;

    case TK_NOMINAL:
      return entity_has_members((ast_t*)ast_data(type), visited);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = count_unfolded(typealias_unfold(type));

      if(unfolded == NULL)
        return false;

      bool has = provides_has_members(unfolded, visited);
      ast_free_unattached(unfolded);
      return has;
    }

    default:
      return false;
  }
}

// Before PASS_TRAITS copies inherited members into child 4, walk provides
// (child 3) so is_top_type returns the same result in PASS_FLATTEN and
// PASS_EXPR.
static bool entity_has_members(ast_t* def, const entity_visit_t* visited)
{
  if((def == NULL) ||
    ((ast_id(def) != TK_INTERFACE) && (ast_id(def) != TK_TRAIT)))
    return false;

  for(const entity_visit_t* v = visited; v != NULL; v = v->prev)
  {
    if(v->def == def)
      return false;
  }

  ast_t* members = ast_childidx(def, 4);

  if(ast_childcount(members) != 0)
    return true;

  ast_t* provides = ast_childidx(def, 3);

  if(ast_id(provides) == TK_NONE)
    return false;

  entity_visit_t next = { def, visited };
  return provides_has_members(provides, &next);
}

bool is_group_or_unguarded_method(ast_t* member)
{
  return (ast_id(member) == TK_METHODGROUP) ||
    (ast_id(ast_childidx(member, 5)) == TK_NONE);
}

bool is_top_type(ast_t* type, bool ignore_cap, pass_opt_t* opt)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!is_top_type(child, ignore_cap, opt))
          return false;
      }

      return true;
    }

    case TK_NOMINAL:
    {
      if(!ignore_cap && (type_cap(type) != TK_TAG))
        return false;

      // An empty interface is a top type.
      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || (ast_id(def) != TK_INTERFACE))
        return false;

      return !entity_has_members(def, NULL);
    }

    case TK_ARROW:
    {
      if(ignore_cap)
        return is_top_type(ast_childidx(type, 1), true, opt);

      ast_t* type_lower = viewpoint_lower(type, opt);

      if(type_lower == NULL)
        return false;

      bool r = is_top_type(type_lower, false, opt);
      ast_free_unattached(type_lower);
      return r;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = count_unfolded(typealias_unfold(type));

      if(unfolded == NULL)
        return false;

      bool r = is_top_type(unfolded, ignore_cap, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_TUPLETYPE:
    case TK_TYPEPARAMREF:
    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return false;

    default : {}
  }

  pony_assert(0);
  return false;
}

bool is_entity(ast_t* type, token_id entity)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return false;

    case TK_UNIONTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(!is_entity(child, entity))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(is_entity(child, entity))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      if(def == NULL)
        return false;
      return ast_id(def) == entity;
    }

    case TK_ARROW:
      return is_entity(ast_childidx(type, 1), entity);

    case TK_TYPEPARAMREF:
      return is_entity(typeparam_constraint(type), entity);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = count_unfolded(typealias_unfold(type));
      if(unfolded == NULL)
        return false;
      bool ok = is_entity(unfolded, entity);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool contains_dontcare(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_DONTCARETYPE:
      return true;

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        if(contains_dontcare(child))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    default: {}
  }

  return false;
}

static bool class_overlap_ruled_out(pass_opt_t* opt, ast_t* class_def,
  ast_t* class_any, ast_t* type)
{
  if(class_any == NULL)
    return false;

  // `class_any` instantiates `class_def` with its own type parameters as
  // existential variables. If `type` mentions one of those same parameters
  // (e.g. code inside `class_def` itself), `could_overlap` would equate them,
  // so skip pruning conservatively.
  ast_t* typeparams = ast_childidx(class_def, 1);

  if(ast_id(typeparams) == TK_TYPEPARAMS)
  {
    for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
    {
      if(type_mentions_one_typeparam(type, tp))
        return false;
    }
  }

  return could_overlap(class_any, type, opt) == OVERLAP_NO;
}

static bool class_method_matches_iface_header(ast_t* class_m, ast_t* iface_m)
{
  if(!method_shape_compatible(class_m, iface_m, true, NULL))
    return false;

  if(!method_receiver_compatible(class_m, iface_m))
    return false;

  return (ast_id(ast_childidx(class_m, 6)) != TK_QUESTION) ||
    (ast_id(ast_childidx(iface_m, 6)) == TK_QUESTION) ||
    !method_always_fits(iface_m);
}

static bool class_member_has_matching_method(ast_t* class_member,
  ast_t* iface_m)
{
  if(ast_id(class_member) == TK_METHODGROUP)
  {
    for(ast_t* m = ast_child(class_member); m != NULL; m = ast_sibling(m))
    {
      if(class_method_matches_iface_header(m, iface_m))
        return true;
    }

    return false;
  }

  return class_method_matches_iface_header(class_member, iface_m);
}

static bool class_has_interface_methods_cap(pass_opt_t* opt,
  ast_t* class_def, ast_t* class_any, ast_t* iface_type)
{
  ast_t* iface_def = (ast_t*)ast_data(iface_type);
  ast_t* super_typeargs = ast_childidx(iface_type, 2);
  ast_t* super_typeparams = ast_childidx(iface_def, 1);
  ast_t* super_members = ast_childidx(iface_def, 4);

  size_t name_count = 0;
  size_t names_size = 0;
  const char** names = snapshot_member_names(super_members, &name_count,
    &names_size);

  method_comparisons++;
  bool ok = true;

  for(size_t i = 0; (i < name_count) && ok; i++)
  {
    const char* name = names[i];

    if(method_comparisons == 1)
      guard_typeargs_limit_reset();

    if(traits_simplify_member_if_needed(iface_def, name, opt) != SIMPLIFY_OK)
      continue;

    ast_t* super_member = ast_get_own(iface_def, name);

    if(super_member == NULL)
      continue;

    subtype_temp_typeparam_enter();

    simplified_methodgroup_t super_g;
    simplify_reified_methodgroup(super_member, super_typeparams,
      super_typeargs, NULL, class_any, &super_g, opt);

    if(traits_simplify_member_if_needed(class_def, name, opt) != SIMPLIFY_OK)
    {
      simplified_methodgroup_free(&super_g);
      subtype_temp_typeparam_leave();
      continue;
    }

    ast_t* sub_raw = ast_get_own(class_def, name);
    ast_t* sub_first =
      ((sub_raw != NULL) && (ast_id(sub_raw) == TK_METHODGROUP)) ?
      ast_child(sub_raw) : sub_raw;
    bool sub_has_method = (sub_first != NULL) &&
      ((ast_id(sub_first) == TK_FUN) || (ast_id(sub_first) == TK_BE) ||
        (ast_id(sub_first) == TK_NEW));

    if(!sub_has_method)
    {
      ok = false;
    }
    else if((super_g.effective_default != NULL) &&
      !super_g.effective_default_unresolved)
    {
      if(!class_member_has_matching_method(sub_raw, super_g.effective_default))
        ok = false;
    }

    simplified_methodgroup_free(&super_g);
    subtype_temp_typeparam_leave();
  }

  free_member_names(names, names_size);
  method_comparisons--;
  return ok;
}

// Whether `target_trait` is in the provides list of `def`, or in the one of a
// trait found this way.
static bool class_provides_trait(ast_t* def, ast_t* target_trait)
{
  // The traits found so far. Several lists can name one trait, and following it
  // each time takes exponentially long for some programs.
  ast_t* on_stack[16];
  ast_t** traits = on_stack;
  size_t size = sizeof(on_stack);
  size_t count = 0;
  bool found = false;

  for(size_t i = 0; !found && (i <= count); i++)
  {
    ast_t* provides = ast_childidx((i == 0) ? def : traits[i - 1], 3);

    for(ast_t* child = ast_child(provides); child != NULL;
      child = ast_sibling(child))
    {
      if(ast_id(child) != TK_NOMINAL)
        continue;

      ast_t* provided_def = (ast_t*)ast_data(child);

      if((provided_def == NULL) || (ast_id(provided_def) != TK_TRAIT))
        continue;

      if(provided_def == target_trait)
      {
        found = true;
        break;
      }

      size_t seen = 0;

      while((seen < count) && (traits[seen] != provided_def))
        seen++;

      if(seen < count)
        continue;

      if((count * sizeof(ast_t*)) == size)
      {
        ast_t** bigger = (ast_t**)ponyint_pool_alloc_size(size * 2);
        memcpy(bigger, traits, size);

        if(traits != on_stack)
          ponyint_pool_free_size(size, traits);

        traits = bigger;
        size *= 2;
      }

      traits[count++] = provided_def;
    }
  }

  if(traits != on_stack)
    ponyint_pool_free_size(size, traits);

  return found;
}

// Whether the definition `def` has a method with the name of each method of the
// interface definition `interface`.
static bool has_all_method_names(ast_t* def, ast_t* interface)
{
  for(ast_t* member = ast_child(ast_childidx(interface, 4)); member != NULL;
    member = ast_sibling(member))
  {
    ast_t* m = member;

    if(ast_id(m) == TK_METHODGROUP)
      m = ast_child(m);

    ast_t* found = ast_get_own(def, ast_name(ast_childidx(m, 1)));

    if(found == NULL)
      return false;

    if(ast_id(found) == TK_METHODGROUP)
      found = ast_child(found);

    if((found == NULL) || ((ast_id(found) != TK_FUN) &&
      (ast_id(found) != TK_BE) && (ast_id(found) != TK_NEW)))
      return false;
  }

  return true;
}

bool defs_rule_out_subtype(ast_t* sub, ast_t* super)
{
  if(ast_id(sub) != TK_NOMINAL)
    return false;

  ast_t* sub_def = (ast_t*)ast_data(sub);

  if(sub_def == NULL)
    return false;

  switch(ast_id(sub_def))
  {
    case TK_PRIMITIVE:
    case TK_CLASS:
    case TK_ACTOR:
      break;

    default:
      return false;
  }

  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(super); child != NULL;
        child = ast_sibling(child))
      {
        if(!defs_rule_out_subtype(sub, child))
          return false;
      }

      return true;

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(super); child != NULL;
        child = ast_sibling(child))
      {
        if(defs_rule_out_subtype(sub, child))
          return true;
      }

      return false;

    case TK_TUPLETYPE:
      return true;

    case TK_NOMINAL:
    {
      ast_t* super_def = (ast_t*)ast_data(super);

      if((super_def == NULL) || (super_def == sub_def) ||
        is_bare_cap_set(super))
        return false;

      switch(ast_id(super_def))
      {
        case TK_PRIMITIVE:
        case TK_CLASS:
        case TK_ACTOR:
        case TK_STRUCT:
          return true;

        case TK_TRAIT:
          return !class_provides_trait(sub_def, super_def);

        case TK_INTERFACE:
          return !has_all_method_names(sub_def, super_def);

        default:
          return false;
      }
    }

    default:
      return false;
  }
}

static bool nominal_typeargs_compatible(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* a_arg = ast_child(ast_childidx(a, 2));
  ast_t* b_arg = ast_child(ast_childidx(b, 2));

  while((a_arg != NULL) && (b_arg != NULL))
  {
    bool stopped = false;

    if(!is_eqtype_exact_noting_guard(a_arg, b_arg, &stopped, opt) && !stopped)
      return false;

    a_arg = ast_sibling(a_arg);
    b_arg = ast_sibling(b_arg);
  }

  return (a_arg == NULL) && (b_arg == NULL);
}

static class_antecedent_caps_t class_caps_make(bool can_accept_ref,
  bool can_accept_iso_eph)
{
  class_antecedent_caps_t res = {can_accept_ref, can_accept_iso_eph};
  return res;
}

static class_antecedent_caps_t class_caps_none(void)
{
  return class_caps_make(false, false);
}

static void collect_lower_class_leaves(ast_t* lower, ast_t* class_def,
  astlist_t** leaves)
{
  switch(ast_id(lower))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(lower); c != NULL; c = ast_sibling(c))
        collect_lower_class_leaves(c, class_def, leaves);
      return;

    case TK_NOMINAL:
      if((ast_t*)ast_data(lower) == class_def)
        *leaves = astlist_push(*leaves, lower);
      return;

    default:
      return;
  }
}

static class_antecedent_caps_t classify_class_caps_impl(pass_opt_t* opt,
  ast_t* class_def, ast_t* class_any, ast_t* type);

// Check a fixed instantiation `target_class` of `class_def` against a type
// parameter's lower bound that is a union or an intersection (mirroring
// is_x_sub_lower, but a type parameter in the bound counts as one that
// `target_class` doesn't fit). The type argument can be any member of a union,
// so `target_class` must fit every member. The type argument satisfies every
// member of an intersection, so fitting one known member suffices. Unlike
// is_x_sub_lower, this doesn't check if another member rules `target_class`
// out. If one does, no type satisfies the constraint.
static class_antecedent_caps_t classify_class_lower_members_for(
  pass_opt_t* opt, ast_t* class_def, ast_t* class_any, ast_t* lower,
  ast_t* target_class)
{
  switch(ast_id(lower))
  {
    case TK_UNIONTYPE:
    {
      bool has_child = (ast_child(lower) != NULL);
      class_antecedent_caps_t res = {has_child, has_child};

      for(ast_t* c = ast_child(lower); c != NULL; c = ast_sibling(c))
      {
        class_antecedent_caps_t child =
          classify_class_lower_members_for(opt, class_def, class_any,
            c, target_class);
        res.can_accept_ref = res.can_accept_ref && child.can_accept_ref;
        res.can_accept_iso_eph =
          res.can_accept_iso_eph && child.can_accept_iso_eph;

        if(!res.can_accept_ref && !res.can_accept_iso_eph)
          break;
      }

      return res;
    }

    case TK_ISECTTYPE:
    {
      class_antecedent_caps_t res = {false, false};

      for(ast_t* c = ast_child(lower); c != NULL; c = ast_sibling(c))
      {
        class_antecedent_caps_t child =
          classify_class_lower_members_for(opt, class_def, class_any,
            c, target_class);
        res.can_accept_ref = res.can_accept_ref || child.can_accept_ref;
        res.can_accept_iso_eph =
          res.can_accept_iso_eph || child.can_accept_iso_eph;

        if(res.can_accept_ref && res.can_accept_iso_eph)
          break;
      }

      return res;
    }

    default:
      break;
  }

  if(!is_known(lower) || (ast_id(lower) == TK_TYPEPARAMREF))
    return class_caps_none();

  if((ast_id(lower) == TK_NOMINAL) && ((ast_t*)ast_data(lower) == class_def) &&
    !nominal_typeargs_compatible(target_class, lower, opt))
    return class_caps_none();

  return classify_class_caps_impl(opt, class_def, class_any, lower);
}

static class_antecedent_caps_t classify_class_lower_members(
  pass_opt_t* opt, ast_t* class_def, ast_t* class_any, ast_t* lower)
{
  astlist_t* leaves = NULL;
  collect_lower_class_leaves(lower, class_def, &leaves);
  class_antecedent_caps_t res = {false, false};

  for(astlist_t* c = leaves; c != NULL; c = astlist_next(c))
  {
    class_antecedent_caps_t cand = classify_class_lower_members_for(
      opt, class_def, class_any, lower, astlist_data(c));
    res.can_accept_ref = res.can_accept_ref || cand.can_accept_ref;
    res.can_accept_iso_eph =
      res.can_accept_iso_eph || cand.can_accept_iso_eph;

    if(res.can_accept_ref && res.can_accept_iso_eph)
      break;
  }

  astlist_free(leaves);
  return res;
}

static class_antecedent_caps_t classify_class_caps_impl(pass_opt_t* opt,
  ast_t* class_def, ast_t* class_any, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return class_caps_none();

      bool fits_def = (def == class_def);

      if(!fits_def && (ast_id(def) == TK_TRAIT))
      {
        fits_def = class_provides_trait(class_def, def) &&
          !class_overlap_ruled_out(opt, class_def, class_any, type);
      }
      else if(!fits_def && (ast_id(def) == TK_INTERFACE) && !is_bare(type, opt))
      {
        fits_def = !class_overlap_ruled_out(opt, class_def, class_any, type) &&
          class_has_interface_methods_cap(opt, class_def, class_any, type);
      }

      if(!fits_def)
        return class_caps_none();

      token_id cap = type_cap(type);
      token_id eph = type_eph(type);
      return class_caps_make(
        is_cap_sub_cap(TK_REF, TK_NONE, cap, eph),
        is_cap_sub_cap(TK_ISO, TK_EPHEMERAL, cap, eph));
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* lower = count_built(typeparam_lower(type, opt));

      // `A!` has no lower bound when `A` can be `iso` or `trn`; the class
      // must then fit `A^`.
      if((lower == NULL) && cap_series_empty(type) &&
        (type_eph(type) == TK_ALIASED))
      {
        ast_t* ephemeral = ast_dup(type);
        type_set_eph(ephemeral, TK_EPHEMERAL);
        lower = count_built(typeparam_lower(ephemeral, opt));
        ast_free_unattached(ephemeral);
      }

      if(lower == NULL)
        return class_caps_none();

      class_antecedent_caps_t res;

      if(lower_has_members(lower))
      {
        res = classify_class_lower_members(opt, class_def, class_any,
          lower);

        if(is_known(lower))
        {
          class_antecedent_caps_t whole = classify_class_caps_impl(opt,
            class_def, class_any, lower);
          res.can_accept_ref = res.can_accept_ref || whole.can_accept_ref;
          res.can_accept_iso_eph =
            res.can_accept_iso_eph || whole.can_accept_iso_eph;
        }
      }
      else
      {
        res = classify_class_caps_impl(opt, class_def, class_any, lower);
      }

      ast_free_unattached(lower);
      return res;
    }

    case TK_ARROW:
    {
      ast_t* lower = viewpoint_lower(type, opt);

      if(lower == NULL)
        return class_caps_none();

      class_antecedent_caps_t res = classify_class_caps_impl(opt, class_def,
        class_any, lower);
      ast_free_unattached(lower);
      return res;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = count_unfolded(typealias_unfold(type));

      if(unfolded == NULL)
        return class_caps_none();

      class_antecedent_caps_t res = classify_class_caps_impl(opt, class_def,
        class_any, unfolded);
      ast_free_unattached(unfolded);
      return res;
    }

    case TK_UNIONTYPE:
    {
      class_antecedent_caps_t res = {false, false};

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        class_antecedent_caps_t child = classify_class_caps_impl(opt,
          class_def, class_any, c);
        res.can_accept_ref = res.can_accept_ref || child.can_accept_ref;
        res.can_accept_iso_eph =
          res.can_accept_iso_eph || child.can_accept_iso_eph;

        if(res.can_accept_ref && res.can_accept_iso_eph)
          break;
      }

      return res;
    }

    case TK_ISECTTYPE:
    {
      if(class_overlap_ruled_out(opt, class_def, class_any, type))
        return class_caps_none();

      bool has_child = (ast_child(type) != NULL);
      class_antecedent_caps_t res = {has_child, has_child};

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        class_antecedent_caps_t child = classify_class_caps_impl(opt,
          class_def, class_any, c);
        res.can_accept_ref = res.can_accept_ref && child.can_accept_ref;
        res.can_accept_iso_eph =
          res.can_accept_iso_eph && child.can_accept_iso_eph;

        if(!res.can_accept_ref && !res.can_accept_iso_eph)
          break;
      }

      return res;
    }

    default:
      return class_caps_none();
  }
}

class_antecedent_caps_t classify_class_antecedent_caps(pass_opt_t* opt,
  ast_t* class_def, ast_t* type)
{
  pony_assert(ast_id(class_def) == TK_CLASS);
  ast_t* class_any = type_for_class(opt, class_def, class_def, TK_REF, TK_NONE,
    true);
  class_antecedent_caps_t res = classify_class_caps_impl(opt, class_def,
    class_any, type);
  ast_free_unattached(class_any);
  return res;
}

ast_t* effective_method(ast_t* type, const char* name, bool* unresolved,
  pass_opt_t* opt)
{
  pony_assert(ast_id(type) == TK_NOMINAL);
  *unresolved = false;
  ast_t* def = (ast_t*)ast_data(type);

  if(traits_simplify_member_if_needed(def, name, opt) != SIMPLIFY_OK)
    return NULL;

  ast_t* member = ast_get(def, name);

  if(member == NULL)
    return NULL;

  switch(ast_id(member))
  {
    case TK_METHODGROUP:
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      break;

    default:
      return NULL;
  }

  simplified_methodgroup_t group;
  subtype_temp_typeparam_enter();
  simplify_reified_methodgroup(member, ast_childidx(def, 1),
    ast_childidx(type, 2), NULL, NULL, &group, opt);
  subtype_temp_typeparam_leave();

  *unresolved = group.effective_default_unresolved;
  ast_t* method = group.effective_default;
  group.effective_default = NULL;

  if(group.raw_default == method)
    group.raw_default = NULL;

  simplified_methodgroup_free(&group);
  return method;
}
