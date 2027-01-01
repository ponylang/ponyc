#include "matchtype.h"
#include "assemble.h"
#include "cap.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "ponyassert.h"
#include <string.h>
#include "alias.h"
#include "overlap.h"
#include "../../libponyrt/mem/pool.h"
#include "../../libponyrt/ds/hash.h"

static matchtype_t is_x_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt);

static void note_denied(errorframe_t* errorf, ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  ast_error_frame(errorf, pattern,
    "matching %s with %s could violate capabilities",
    ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
}

static matchtype_t match_quiet(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  return is_x_match_x(operand, pattern, NULL, false, opt);
}

// The kinds of match that this file makes. A match reads the flags of
// match_mode, and a kept result (see union_memo_entry_t) is reused only under
// the same flags.
enum
{
  // Set while a function that gives its caller the pair runs, such as
  // is_extractable, and for a match in type_check with a type from a bound,
  // which doesn't pass if it stops. Only then does match_indet_note record a
  // pair, so a recorded pair always has a caller that reads it and frees it.
  MODE_RECORD = 1 << 0,

  // Set while is_extractable_subtype_only runs. The match of two nominal types
  // then uses only subtype checks, and never could_overlap.
  // TODO(#8086): remove with that function.
  MODE_SUBTYPE_ONLY = 1 << 1,

  // Set while is_extractable or is_extractable_subtype_only runs. See
  // is_extractable for what it changes.
  MODE_EXTRACTABLE = 1 << 2,

  // The operand or the pattern of an enclosing match is a viewpoint.
  MODE_VIEWPOINT = 1 << 3,

  // The pattern is in the constraint of a type parameter. Not set if the
  // operand is a type parameter seen through a viewpoint, and each capability
  // that it can have fits each one that the pattern's type parameter can have.
  // See can_be_other_part.
  MODE_PARAM_PART = 1 << 4,

  // Set while match_part_whole runs. Splits inside it share one limit (see
  // try_steps), so a result there can differ from the one outside it.
  MODE_PART_WHOLE = 1 << 5,

  // The pattern is in the constraint of a type parameter, or in a bound of a
  // viewpoint on one. The match with that type parameter or viewpoint checks
  // the tuples that it can be bound to (see typeparam_tuples_match). That
  // covers non-tuple constraints; is_x_match_tuple clears this flag so type
  // parameters nested inside a tuple still run their own tuple check.
  MODE_TUPLES_CHECKED = 1 << 6,

  // Set while walk_bound_choices runs. Calls of it inside share one limit (see
  // bound_choices), so a result there can differ from the one outside it.
  MODE_BOUND_CHOICES = 1 << 7,

  // The operand is, or can be, the bound of a type parameter or a part of it.
  // A type argument can be any subtype of it. See always_covers.
  MODE_BOUND_OPERAND = 1 << 8
};

static __pony_thread_local int match_mode = 0;

static bool in_mode(int flag)
{
  return (match_mode & flag) != 0;
}

// Adds `flag` to match_mode. Returns the value to restore.
static int mode_enter(int flag)
{
  int saved = match_mode;
  match_mode |= flag;
  return saved;
}

// The first pair of types whose check stopped before it decided and that the
// result of the match in progress rests on. A match of two nominal types whose
// check stopped rests on that pair, whatever its result. A compound type's
// result rests on its members' results by these rules, which don't depend on
// the order of the members:
//
// - Union (match_union, match_union_members): it rests on every member's pair.
//   The runtime test of any member can go wrong, even when another member
//   accepts. A pair whose stop left a denied member uncovered counts too (see
//   type_covered). For an alias or a type parameter that passes only because
//   each type that it can be does, it rests on the pairs of those types and not
//   on the pair of the whole (see denied_member_passes).
// - Intersection (isect_acc_add): a member that rejects and rests on no pair
//   settles it. No other result stops the loop, because a stopped member might
//   have proved a rejection. For an intersection operand in MODE_EXTRACTABLE,
//   when no member rejects, an unstopped accepting member also clears stopped
//   pairs at isect_acc_finish: a runtime value of the intersection has that
//   member's type, and if the intersection cannot hold the probed class then
//   the value came from another union arm whose DENY_CAP or ACCEPT dominates.
// - Tuple against a tuple: it rests on the pairs of the elements up to the
//   first one that doesn't accept, the last that code generation tests.
// - Empty interface against a tuple (is_nominal_match_tuple): it rests on every
//   element's pair, even after an element that decides the result. This can
//   only add an error.
// - Tuple against an empty interface (is_tuple_match_top_type): it rests on the
//   pairs of the elements up to the first one that rejects.
//
// An intersection that isn't settled rests on every member's pair. An
// intersection pattern is also settled when each choice from the operand's
// unions is ruled out (see match_isect_choices). While a record is kept, a
// match visits members after the one that gives the result, but they don't
// change the result.
static __pony_thread_local match_indet_t match_indet = {false, NULL, NULL};

void match_indet_clear(match_indet_t* indet)
{
  if(indet->operand != NULL)
    ast_free_unattached(indet->operand);

  if(indet->pattern != NULL)
    ast_free_unattached(indet->pattern);

  indet->set = false;
  indet->operand = NULL;
  indet->pattern = NULL;
}

// Records a pair whose check stopped before it decided, unless a pair is
// already recorded.
static void match_indet_note(ast_t* operand, ast_t* pattern)
{
  if(!in_mode(MODE_RECORD) || match_indet.set)
    return;

  match_indet.set = true;
  match_indet.operand = ast_dup(operand);
  match_indet.pattern = ast_dup(pattern);
}

// Moves the pair in `from`, if any, to `to`, or frees it when `to` has one.
static void match_indet_move(match_indet_t* to, match_indet_t* from)
{
  if(to->set)
  {
    match_indet_clear(from);
    return;
  }

  *to = *from;
  from->set = false;
  from->operand = NULL;
  from->pattern = NULL;
}

typedef struct indet_scope_t
{
  int mode;
  match_indet_t saved;
} indet_scope_t;

// Starts an empty record, which is kept only when `recording`.
static indet_scope_t indet_scope_begin(bool recording)
{
  indet_scope_t scope;
  scope.mode = match_mode;
  scope.saved = match_indet;
  match_mode = recording ? (match_mode | MODE_RECORD) :
    (match_mode & ~MODE_RECORD);
  match_indet.set = false;
  match_indet.operand = NULL;
  match_indet.pattern = NULL;
  return scope;
}

// Ends the record that indet_scope_begin started and moves its pair to `out`,
// or frees it when `out` is NULL.
static void indet_scope_end(indet_scope_t scope, match_indet_t* out)
{
  if(out != NULL)
    *out = match_indet;
  else
    match_indet_clear(&match_indet);

  match_indet = scope.saved;
  match_mode = scope.mode;
}

// Matches `operand` against `pattern`. While a record is kept, `indet` gets the
// pair that the result rests on, for the caller to move or free.
static matchtype_t match_with_indet(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t r = match_quiet(operand, pattern, opt);
  indet_scope_end(scope, indet);
  return r;
}

// The order in which one member's result wins over another's, highest first.
// The result then doesn't depend on the order of the members.
static int union_rank(matchtype_t r)
{
  switch(r)
  {
    case MATCHTYPE_DENY_CAP: return 2;
    case MATCHTYPE_ACCEPT: return 1;
    case MATCHTYPE_REJECT: return 0;
    case MATCHTYPE_DENY_EPH: break;
  }

  pony_assert(0);
  return 0;
}

// Adds a member's result to the result of a union.
static void union_add(matchtype_t* ok, matchtype_t r)
{
  if(union_rank(r) > union_rank(*ok))
    *ok = r;
}

// Whether no other member of a union can change the result `ok`, or the pair
// that it rests on.
static bool union_done(matchtype_t ok)
{
  return !in_mode(MODE_RECORD) && (union_rank(ok) == 2);
}

// Matches each member of `operand`, a union, against `pattern`.
static matchtype_t match_union(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  matchtype_t ok = MATCHTYPE_REJECT;

  for(ast_t* child = ast_child(operand); (child != NULL) && !union_done(ok);
    child = ast_sibling(child))
    union_add(&ok, match_quiet(child, pattern, opt));

  return ok;
}

#define ISECT_RANK_REJECT 2

// Which member's result is the result of an intersection: the one with the
// highest rank. A rejection always wins because a value of an intersection
// has every member's type, so one disjoint member proves no value can match.
// `split_operand` is as match_isect takes it.
static int isect_rank(matchtype_t r, bool split_operand)
{
  bool any_accept = in_mode(MODE_EXTRACTABLE) && split_operand;

  switch(r)
  {
    case MATCHTYPE_REJECT: return ISECT_RANK_REJECT;
    case MATCHTYPE_DENY_CAP: return any_accept ? 0 : 1;
    case MATCHTYPE_ACCEPT: return any_accept ? 1 : 0;
    case MATCHTYPE_DENY_EPH: break;
  }

  pony_assert(0);
  return 0;
}

typedef struct isect_acc_t
{
  matchtype_t ok;
  int ok_rank;
  match_indet_t pair;
  bool settled;
  bool extract_accepted;
} isect_acc_t;

static isect_acc_t isect_acc_init(void)
{
  isect_acc_t acc = {MATCHTYPE_ACCEPT, -1, {false, NULL, NULL}, false, false};
  return acc;
}

static void isect_acc_add(isect_acc_t* acc, matchtype_t r,
  match_indet_t* indet, bool split_operand)
{
  int rank = isect_rank(r, split_operand);

  if(rank > acc->ok_rank)
  {
    acc->ok = r;
    acc->ok_rank = rank;
  }

  if(!indet->set)
  {
    if(rank == ISECT_RANK_REJECT)
      acc->settled = true;
    else if(split_operand && in_mode(MODE_EXTRACTABLE) &&
      (r == MATCHTYPE_ACCEPT))
      acc->extract_accepted = true;
  }

  match_indet_move(&acc->pair, indet);
}

static matchtype_t isect_acc_finish(isect_acc_t* acc)
{
  if(acc->settled || ((acc->ok == MATCHTYPE_ACCEPT) && acc->extract_accepted))
    match_indet_clear(&acc->pair);
  else
    match_indet_move(&match_indet, &acc->pair);

  return acc->ok;
}

// Whether a sibling before `member` is the same type.
static bool is_repeated_member(ast_t* member)
{
  for(ast_t* prev = ast_previous(member); prev != NULL;
    prev = ast_previous(prev))
  {
    if(type_same_tree(prev, member))
      return true;
  }

  return false;
}

// Matches each member of an intersection, which is `operand` if
// `split_operand` and `pattern` otherwise, against the other type. A member
// that rejects makes the result a rejection. Otherwise every member must
// accept, except for an intersection operand in MODE_EXTRACTABLE where any
// accepting member suffices.
//
// A repeated member can't change the result, so this looks at it only once. If
// each bound in a chain of type parameters names the next one twice, the work
// would double with each link.
static matchtype_t match_isect(ast_t* operand, ast_t* pattern,
  bool split_operand, pass_opt_t* opt)
{
  isect_acc_t acc = isect_acc_init();

  for(ast_t* child = ast_child(split_operand ? operand : pattern);
    (child != NULL) && !acc.settled; child = ast_sibling(child))
  {
    if(is_repeated_member(child))
      continue;

    match_indet_t indet;
    matchtype_t r = match_with_indet(split_operand ? child : operand,
      split_operand ? pattern : child, &indet, opt);
    isect_acc_add(&acc, r, &indet, split_operand);
  }

  return isect_acc_finish(&acc);
}

static matchtype_t is_union_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = match_union(operand, pattern, opt);

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if(ok == MATCHTYPE_DENY_CAP)
      report_reject = false;

    for(ast_t* child = ast_child(operand);
      child != NULL;
      child = ast_sibling(child))
    {
      is_x_match_x(child, pattern, errorf, report_reject, opt);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      note_denied(errorf, operand, pattern, opt);
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "no element of %s can match %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return ok;
}

// The operand of the match_isect_pattern call in progress. That call looks at
// the unions of the operand against all members of its pattern, also those of
// nested intersections, so a call for a nested one doesn't look at them again.
// NULL inside a union pattern: the result for a union is recorded and used
// again (see union_memo_entry_t), so it can't depend on the pattern around it.
static __pony_thread_local ast_t* isect_pattern_operand = NULL;

// What isect_pattern_operand says about an operand. The match of a type
// parameter or a viewpoint inside an intersection pattern depends on it.
typedef enum
{
  ISECT_PATTERN_NONE,
  ISECT_PATTERN_SAME,  // It is this operand.
  ISECT_PATTERN_OTHER
} isect_pattern_t;

static isect_pattern_t isect_pattern_state(ast_t* operand)
{
  if(isect_pattern_operand == NULL)
    return ISECT_PATTERN_NONE;

  return (isect_pattern_operand == operand) ? ISECT_PATTERN_SAME :
    ISECT_PATTERN_OTHER;
}

static matchtype_t match_isect_choices(ast_t* operand, ast_t* pattern,
  matchtype_t ok, pass_opt_t* opt);

static matchtype_t is_isect_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  match_indet_t indet;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = match_isect(operand, pattern, true, opt);
  indet_scope_end(scope, &indet);
  matchtype_t each = ok;

  // Inside an intersection pattern, match_isect_pattern looks at the choices
  // for all members of the pattern together.
  if((ok == MATCHTYPE_DENY_CAP) && (isect_pattern_operand == NULL))
    ok = match_isect_choices(operand, pattern, ok, opt);

  if(ok != each)
    match_indet_clear(&indet);
  else
    match_indet_move(&match_indet, &indet);

  if(ok == MATCHTYPE_ACCEPT)
    return ok;

  if((errorf != NULL) && ((ok == MATCHTYPE_DENY_CAP) || report_reject))
  {
    if(ok == MATCHTYPE_DENY_CAP)
      report_reject = false;

    for(ast_t* child = ast_child(operand);
      child != NULL;
      child = ast_sibling(child))
    {
      if(!is_repeated_member(child) &&
        (match_quiet(child, pattern, opt) == ok))
        is_x_match_x(child, pattern, errorf, report_reject, opt);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      note_denied(errorf, operand, pattern, opt);
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "not every element of %s can match %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return ok;
}

static bool has_typeparam_part(ast_t* type, bool in_tuple);

static bool operand_holds_union(ast_t* type, pass_opt_t* opt);

typedef enum
{
  TRAIT_NONE,
  TRAIT_IN_TYPEARG,
  TRAIT_ITSELF
} trait_use_t;

// Whether `type`, or a member or element of it, is a trait or an interface, and
// if not, whether a type argument is one. A type alias or a type parameter in a
// type argument can be recursive, so it counts as neither.
static trait_use_t trait_use(ast_t* type, bool in_typearg, pass_opt_t* opt)
{
  ast_t* parts = type;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((ast_id(def) == TK_TRAIT) || (ast_id(def) == TK_INTERFACE))
        return in_typearg ? TRAIT_IN_TYPEARG : TRAIT_ITSELF;

      parts = ast_childidx(type, 2);
      in_typearg = true;
      break;
    }

    case TK_ARROW:
      return trait_use(ast_childidx(type, 1), in_typearg, opt);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    {
      if(in_typearg)
        return TRAIT_NONE;

      ast_t* resolved = (ast_id(type) == TK_TYPEALIASREF) ?
        typealias_unfold(type) : typeparam_upper(type, opt);

      if(resolved == NULL)
        return TRAIT_NONE;

      trait_use_t use = trait_use(resolved, in_typearg, opt);
      ast_free_unattached(resolved);
      return use;
    }

    default:
      return TRAIT_NONE;
  }

  trait_use_t use = TRAIT_NONE;

  for(ast_t* child = ast_child(parts); child != NULL;
    child = ast_sibling(child))
  {
    trait_use_t r = trait_use(child, in_typearg, opt);

    if(r > use)
      use = r;
  }

  return use;
}

void matchtype_note_stopped(errorframe_t* frame, ast_t* at,
  stopped_check_t check, ast_t* a, ast_t* b, pass_opt_t* opt)
{
  trait_use_t use = (a != NULL) ? trait_use(a, false, opt) : TRAIT_NONE;
  trait_use_t use_b = (b != NULL) ? trait_use(b, false, opt) : TRAIT_NONE;

  if(use_b > use)
    use = use_b;

  // Where the code is an error if the types can match, `is` makes it one.
  bool any_answer = (check == STOPPED_CASE) || (check == STOPPED_COMPARE);
  const char* provide = (any_answer && (use == TRAIT_ITSELF)) ?
    ", declare that one type provides the other with `is`" : "";
  const char* apart = "";

  // With a method that keeps the types apart, a pattern can never match, which
  // is an error too.
  if((check == STOPPED_MATCH) || (check == STOPPED_CASE))
    apart = ", or, if they should never match, remove this pattern";
  else if(use == TRAIT_ITSELF)
    apart = ", or, if they should never match, add a method to the trait or "
      "interface that the other type doesn't have";
  else if(use == TRAIT_IN_TYPEARG)
    apart = ", or, if they should never match, add a method to a type "
      "argument of one that the other's type argument doesn't have";

  ast_error_frame(frame, at,
    "this can happen with very large types, with long chains of constraints or "
    "type aliases, and with a generic type whose methods use it with ever "
    "larger type arguments, such as G[W[A]] in G[A]. To compile this, simplify "
    "the types%s%s",
    provide, apart);
}

void matchtype_note_indet(errorframe_t* frame, ast_t* at,
  match_indet_t* indet, pass_opt_t* opt)
{
  pony_assert(indet->set);
  ast_error_frame(frame, at, "the check that stopped compared this type: %s",
    ast_print_type(indet->operand, opt->strtab));
  ast_error_frame(frame, at, "with this type: %s",
    ast_print_type(indet->pattern, opt->strtab));
}

static bool is_struct_type(ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);
  return (def != NULL) && (ast_id(def) == TK_STRUCT);
}

// Whether a value can have both of two nominal types, ignoring their own
// capabilities. `sub` and `super` are the two types: `super` is the trait or
// the interface when only one of them is. Sets `*related` to whether `sub` is a
// subtype of `super`. A value of a subtype has both types. Under
// MODE_SUBTYPE_ONLY, OVERLAP_NO isn't a proof: it means that `sub` isn't a
// subtype of `super`, or that the check stopped before it decided.
static overlap_t nominal_overlap(ast_t* sub, ast_t* super, bool* related,
  pass_opt_t* opt)
{
  *related = is_subtype_ignore_cap(sub, super, NULL, opt);

  if(*related)
    return OVERLAP_MAYBE;

  if(in_mode(MODE_SUBTYPE_ONLY))
    return OVERLAP_NO;

  // An object has one concrete type, and a struct is never a subtype of a trait
  // or an interface. So these need no could_overlap call.
  if((ast_data(sub) != ast_data(super)) &&
    (is_struct_type(sub) || is_struct_type(super) ||
    is_distinct_concrete_nominal(sub, super)))
    return OVERLAP_NO;

  return could_overlap(sub, super, opt);
}

// Adds to `errorf`, when it isn't NULL, that `sub` isn't a subtype of `super`.
// These are the types of `operand` and `pattern`, in either order.
static void note_not_subtype(errorframe_t* errorf, ast_t* operand,
  ast_t* pattern, ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  ast_error_frame(errorf, pattern,
    "%s cannot match %s: %s isn't a subtype of %s",
    ast_print_type(operand, opt->strtab),
    ast_print_type(pattern, opt->strtab),
    ast_print_type_no_cap(sub, opt->strtab),
    ast_print_type_no_cap(super, opt->strtab));
}

// Adds to `errorf`, when it isn't NULL, that nothing proves that two nominal
// types can't match, although neither is a subtype of the other. `overlap` says
// whether the check stopped, and isn't OVERLAP_NO.
static void note_no_proof(errorframe_t* errorf, ast_t* operand, ast_t* pattern,
  overlap_t overlap, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  if(overlap == OVERLAP_INDETERMINATE)
  {
    ast_error_frame(errorf, pattern,
      "the check of whether these types can match stopped before it "
      "decided");
    matchtype_note_stopped(errorf, pattern, STOPPED_MATCH, operand, pattern,
      opt);
  } else {
    ast_error_frame(errorf, pattern,
      "the compiler can't rule out that these types match, so their "
      "capabilities must fit");
  }
}

// The limit for each check below that counts its steps. A tuple of many element
// unions has as many alternatives as the product of their sizes, nested type
// aliases can unfold to a tuple of exponential size, and type parameters whose
// bounds name each other can give exponentially many bounds to check.
#define MAX_CHECK_STEPS 256

// How many times walk_bound_choices can choose a member of a union for a type
// parameter, with the choices for the type parameters in its constraint, when
// it checks a match. bound_choices_union allows fewer.
#define MAX_BOUND_CHOICES 4096

// Returns the bound of the type parameter `param` as a new type. A type
// parameter without a constraint has the bound `#any`: [A] is [A: #any].
// Returns NULL if it has a constraint without a bound.
static ast_t* known_bound(ast_t* param, pass_opt_t* opt)
{
  ast_t* upper = typeparam_upper(param, opt);

  if((upper != NULL) || (typeparam_constraint(param) != NULL))
    return upper;

  token_id cap = type_start_cap(param);
  ast_t* arg = type_bare_cap_set(typeparam_root((ast_t*)ast_data(param)),
    (cap == TK_NONE) ? TK_CAP_ANY : cap, opt);

  pony_assert(arg != NULL);
  ast_t* bound = reify_typeparamref_typearg(param, arg, opt);

  if(bound != arg)
    ast_free_unattached(arg);

  return bound;
}

static ast_t* bound_choices_union(ast_t* bound, ast_t* view, bool* limited,
  pass_opt_t* opt);

ast_t* matchtype_bound(ast_t* type, bool* limited, pass_opt_t* opt)
{
  ast_t* param = viewpoint_right_end(type);

  if(ast_id(param) != TK_TYPEPARAMREF)
    return NULL;

  ast_t* bound = known_bound(param, opt);

  if(bound == NULL)
    return NULL;

  if((ast_id(bound) == TK_ISECTTYPE) && operand_holds_union(bound, opt))
  {
    // If the capability of `param` already has a viewpoint, the members of the
    // bound have only the upper bounds of their capabilities. A type argument
    // can fit members whose upper bounds have no capability in common, and the
    // walk would leave that choice out.
    ast_t* types = cap_series_has_view(param) ? NULL :
      bound_choices_union(bound, type, limited, opt);
    ast_free_unattached(bound);
    return types;
  }

  if(param == type)
    return bound;

  ast_free_unattached(bound);
  return viewpoint_full_upper(type, opt);
}

// Returns a new type with the members that `type`, a type alias or a type
// parameter, can be: the unfolded alias, or the bound of the type parameter
// (see matchtype_bound). Returns NULL if the members aren't known.
static ast_t* open_member(ast_t* type, bool* limited, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
    return typealias_unfold(type);

  pony_assert(ast_id(type) == TK_TYPEPARAMREF);
  return matchtype_bound(type, limited, opt);
}

// Whether `type` is an empty interface, a union or tuple that may hold one
// among its members or elements, an intersection whose members all may be
// one, or an arrow whose right side may be one. A type alias or a type
// parameter may be one.
static bool may_hold_top_type(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(may_hold_top_type(child, opt))
          return true;
      }

      return false;

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!may_hold_top_type(child, opt))
          return false;
      }

      return true;

    case TK_ARROW:
      return may_hold_top_type(ast_childidx(type, 1), opt);

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      return true;

    default: {}
  }

  return is_top_type(type, true, opt);
}

// Whether a type in `bound`, the bound of a type parameter, may be an empty
// interface (see may_hold_top_type), or isn't known (see matchtype_bound for
// `limited`). typeparam_upper has unfolded the aliases of unions in the bound.
static bool holds_top_type(ast_t* bound, bool* limited, pass_opt_t* opt)
{
  if(ast_id(bound) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(bound); child != NULL;
      child = ast_sibling(child))
    {
      if(holds_top_type(child, limited, opt))
        return true;
    }

    return false;
  }

  if(ast_id(bound) == TK_TYPEPARAMREF)
  {
    ast_t* opened = open_member(bound, limited, opt);

    if(opened == NULL)
      return true;

    bool r = holds_top_type(opened, limited, opt);
    ast_free_unattached(opened);
    return r;
  }

  return may_hold_top_type(bound, opt);
}

// The first pair of types on which a subtype check in covers stopped at its
// guard, as copies, or NULLs.
typedef struct cover_stop_t
{
  ast_t* sub;
  ast_t* super;
} cover_stop_t;

// A subtype check for covers that records the pair in `stop` when the guard
// stops it. A stopped check gives false.
static bool cover_subtype(ast_t* sub, ast_t* super, bool ignore_cap,
  cover_stop_t* stop, pass_opt_t* opt)
{
  bool stopped = false;
  bool r = ignore_cap ?
    is_subtype_ignore_cap_noting_guard(sub, super, &stopped, opt) :
    is_subtype_noting_guard(sub, super, &stopped, opt);

  if(stopped && (stop->sub == NULL))
  {
    stop->sub = ast_dup(sub);
    stop->super = ast_dup(super);
  }

  return r;
}

// What operand_cover finds about a coverer: see covers.
typedef enum
{
  COVER_UNKNOWN, // Not checked yet.
  COVER_ALL,     // It covers each member.
  COVER_SUBTYPE, // It has a type parameter or `this` in it, so a whole type
                 // needs a subtype check with capabilities.
  COVER_CHECK    // The member's own type decides.
} cover_t;

// The part of covers that doesn't depend on the member. Never returns
// COVER_UNKNOWN.
static cover_t operand_cover(ast_t* operand, ast_t* coverer,
  cover_stop_t* stop, pass_opt_t* opt)
{
  if(cover_subtype(operand, coverer, false, stop, opt))
    return COVER_ALL;

  if(has_typeparam_part(coverer, false) ||
    type_contains_thistype(coverer))
    return COVER_SUBTYPE;

  return cover_subtype(operand, coverer, true, stop, opt) ? COVER_ALL :
    COVER_CHECK;
}

// The state of the calls of `covers` while type_covered looks for a coverer of
// one type.
typedef struct cover_check_t
{
  // How many more steps it can take for this coverer, and whether a limit
  // stopped it for any coverer. `covers` counts the aliases and type parameters
  // that it opens, and `always_covers` each type that it takes apart.
  size_t budget;
  bool limited;

  // The first pair of types whose subtype check stopped at its guard (see
  // cover_subtype).
  cover_stop_t stop;
} cover_check_t;

static void cover_stop_clear(cover_stop_t* stop)
{
  if(stop->sub == NULL)
    return;

  ast_free_unattached(stop->sub);
  ast_free_unattached(stop->super);
}

// Whether `a` and `b` are the same type parameter, each on its own or seen
// through a viewpoint. For each type argument, they then have the same runtime
// types and can only differ in capability.
static bool is_same_typeparam_view(ast_t* a, ast_t* b)
{
  a = viewpoint_right_end(a);
  b = viewpoint_right_end(b);

  return (ast_id(a) == TK_TYPEPARAMREF) && (ast_id(b) == TK_TYPEPARAMREF) &&
    (typeparam_root((ast_t*)ast_data(a)) ==
      typeparam_root((ast_t*)ast_data(b)));
}

static bool covers(cover_t cover, ast_t* operand, ast_t* type, ast_t* coverer,
  bool element, bool open, cover_check_t* c, pass_opt_t* opt);

// Counts one step of `budget`. Returns false at the limit.
static bool cover_budget_step(cover_check_t* c)
{
  if(c->budget == 0)
  {
    c->limited = true;
    return false;
  }

  c->budget--;
  return true;
}

// As covers, for a coverer that is a part of a member.
static bool covers_part(ast_t* operand, ast_t* type, ast_t* coverer,
  bool element, bool open, cover_check_t* c, pass_opt_t* opt)
{
  if(ast_id(coverer) == TK_DONTCARETYPE)
    return true;

  if(ast_id(coverer) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = cover_budget_step(c) ? typealias_unfold(coverer) : NULL;

    if(unfolded == NULL)
      return false;

    bool r = covers_part(operand, type, unfolded, element, open, c, opt);
    ast_free_unattached(unfolded);
    return r;
  }

  return covers(operand_cover(operand, coverer, &c->stop, opt), operand, type,
    coverer, element, open, c, opt);
}

// Checks what `type`, an alias or a type parameter that can have a viewpoint,
// stands for. A viewpoint changes only the capability, so it is dropped.
static bool covers_opened(cover_t cover, ast_t* operand, ast_t* type,
  ast_t* coverer, bool element, cover_check_t* c, pass_opt_t* opt)
{
  if(ast_id(type) != TK_TYPEALIASREF)
  {
    type = viewpoint_right_end(type);

    if((ast_id(type) != TK_TYPEPARAMREF) || (cover == COVER_SUBTYPE))
      return false;
  }

  ast_t* opened = cover_budget_step(c) ?
    open_member(type, &c->limited, opt) : NULL;

  if(opened == NULL)
    return false;

  bool r = covers(cover, operand, opened, coverer, element, true, c, opt);
  ast_free_unattached(opened);
  return r;
}

// Returns true only when every value of `operand` that matches `type` also
// matches `coverer`, ignoring capabilities as a runtime type check does.
// `cover` is the result of operand_cover for `operand` and `coverer`. `element`
// is whether `type` and `coverer` are elements of two tuples. `open` is whether
// to open `type` if it is an alias or a type parameter. It is false for a check
// of one member of a coverer, because `type` is opened after that and checked
// against the whole coverer again.
//
// That holds when every runtime type that matches `operand` matches `coverer`,
// or when every runtime type that matches `type` does. It also holds when it
// holds for each member of the union `type`, for one member of the union
// `coverer`, for each member of the intersection `coverer`, or for each element
// of two tuples. An empty interface that holds a tuple holds each element, so
// it is the operand for each element too.
//
// A runtime match on a tuple taken out of an empty interface checks it element
// by element, so a value can match the leading elements of a tuple whose later
// element can't match the interface, and the design reads that element as `_`.
// Only a coverer of the whole operand covers `_`. So when `operand` can hold an
// empty interface (see may_hold_top_type), `type` counts only if it is within
// the operand. That must hold for each type argument of a type parameter in it,
// and it does if it holds for the bound. A type that isn't in a tuple and can't
// be one needs no such check: if it can't match, no value reaches it.
//
// With capabilities ignored, a type parameter as a supertype is compared with
// its constraint, and a type within the constraint need not be within every
// type the parameter can be bound to. A `this` viewpoint varies with the
// receiver capability in the same way. So no check here that ignores
// capabilities has a coverer with such a part (see has_typeparam_part) as its
// supertype. Such a coverer covers the same type parameter seen another way
// (see is_same_typeparam_view); in a tuple, that parameter must also be within
// the operand, as described above. Unless `operand` is a subtype of the
// coverer with capabilities, it covers any other type only in two cases. One is
// that the type is a subtype of it with capabilities, which holds for each type
// argument and receiver. The other is that its members or elements cover the
// type, as described above. Type arguments are compared exactly, so a type
// parameter in the type arguments of a class or a trait doesn't matter. A
// viewpoint on an empty-interface `operand` changes only its capability, so a
// check against `operand` stays exact. A type parameter in `operand` counts as
// its bound there, so the result is the one for a value of the bound.
static bool covers(cover_t cover, ast_t* operand, ast_t* type, ast_t* coverer,
  bool element, bool open, cover_check_t* c, pass_opt_t* opt)
{
  if(cover == COVER_ALL)
    return true;

  if(ast_id(type) == TK_DONTCARETYPE)
    return false;

  bool shaped = (ast_id(type) == TK_TUPLETYPE) ||
    (ast_id(type) == TK_UNIONTYPE) || (ast_id(type) == TK_TYPEALIASREF);
  bool same = is_same_typeparam_view(type, coverer);

  if(same && !element)
    return true;

  if((!element && !shaped && !has_typeparam_part(type, false)) ||
    !may_hold_top_type(operand, opt) ||
    cover_subtype(type, operand, true, &c->stop, opt))
  {
    if(same || cover_subtype(type, coverer, cover != COVER_SUBTYPE, &c->stop,
      opt))
      return true;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(!covers(cover, operand, child, coverer, element, open, c, opt))
        return false;
    }

    return true;
  }

  switch(ast_id(coverer))
  {
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(coverer);

      while((child != NULL) &&
        covers_part(operand, type, child, element, false, c, opt))
        child = ast_sibling(child);

      if(child == NULL)
        return true;

      break;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(coverer); child != NULL;
        child = ast_sibling(child))
      {
        if(covers_part(operand, type, child, element, false, c, opt))
          return true;
      }

      break;

    case TK_TUPLETYPE:
    {
      bool top = is_top_type(operand, true, opt);

      if((ast_id(type) != TK_TUPLETYPE) ||
        (ast_childcount(type) != ast_childcount(coverer)) ||
        (!top && ((ast_id(operand) != TK_TUPLETYPE) ||
        (ast_childcount(operand) != ast_childcount(type)))))
        break;

      ast_t* from = top ? operand : ast_child(operand);
      ast_t* to = ast_child(coverer);

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!covers_part(from, child, to, true, true, c, opt))
          return false;

        to = ast_sibling(to);

        if(!top)
          from = ast_sibling(from);
      }

      return true;
    }

    default: {}
  }

  return open && covers_opened(cover, operand, type, coverer, element, c, opt);
}

// What a check of one operand has found about a member of a union pattern. Each
// part is computed when it is first needed, and once.
typedef struct member_t
{
  // The result of matching the operand against the member, or -1, and the pair
  // that it rests on.
  int match;
  match_indet_t indet;

  // The result of the caller's check (see union_check_t), or -1.
  int check;

  // What operand_cover gives for the member as a coverer, and the first pair
  // on which it stopped.
  cover_t cover;
  cover_stop_t stop;
} member_t;

// The members of a union pattern for one operand. `check`, if it isn't NULL, is
// what each member must pass in place of the match, and what a member must pass
// besides the match to cover another one.
typedef struct union_check_t
{
  ast_t* operand;
  ast_t* pattern;
  member_t* members;
  size_t count;
  member_check_fn check;
  void* arg;
  pass_opt_t* opt;

  // A copy of the type that the last call of type_check failed on, or NULL. The
  // error report names it instead of the member that it is a part of.
  ast_t* failed;
} union_check_t;

static void union_check_init(union_check_t* u, ast_t* operand, ast_t* pattern,
  member_check_fn check, void* arg, pass_opt_t* opt)
{
  pony_assert(ast_id(pattern) == TK_UNIONTYPE);

  u->operand = operand;
  u->pattern = pattern;
  u->count = ast_childcount(pattern);
  u->members = (member_t*)ponyint_pool_alloc_size(
    u->count * sizeof(member_t));
  u->check = check;
  u->arg = arg;
  u->opt = opt;
  u->failed = NULL;
  memset(u->members, 0, u->count * sizeof(member_t));

  for(size_t i = 0; i < u->count; i++)
  {
    u->members[i].match = -1;
    u->members[i].check = -1;
    u->members[i].cover = COVER_UNKNOWN;
  }
}

static void union_check_clear(union_check_t* u)
{
  for(size_t i = 0; i < u->count; i++)
  {
    match_indet_clear(&u->members[i].indet);
    cover_stop_clear(&u->members[i].stop);
  }

  ast_free_unattached(u->failed);
  ponyint_pool_free_size(u->count * sizeof(member_t), u->members);
}

static matchtype_t member_match(union_check_t* u, member_t* m, ast_t* member)
{
  if(m->match < 0)
    m->match = (int)match_with_indet(u->operand, member, &m->indet, u->opt);

  return (matchtype_t)m->match;
}

static member_check_t member_check(union_check_t* u, member_t* m,
  ast_t* member)
{
  if(m->check < 0)
    m->check = (int)u->check(u->operand, member, u->arg, u->opt);

  return (member_check_t)m->check;
}

static bool pattern_may_hold_tuple(ast_t* type, pass_opt_t* opt);

// Whether `type` is another type for another type argument or receiver. Unlike
// has_typeparam_part, this counts type arguments: a G[A] can match a G[U8] for
// one A and not for another.
static bool can_vary(ast_t* type)
{
  return type_has_typeparamref(type) || type_contains_thistype(type);
}

// Whether `operand` matches `coverer` for each type argument and receiver.
static bool always_matches(ast_t* operand, ast_t* coverer, cover_check_t* c,
  pass_opt_t* opt)
{
  if(is_same_typeparam_view(operand, coverer) ||
    (operand_cover(operand, coverer, &c->stop, opt) == COVER_ALL))
    return true;

  if(in_mode(MODE_BOUND_OPERAND) || can_vary(operand))
    return false;

  // An empty interface can hold each type that is within it.
  if(can_vary(coverer))
    return is_top_type(operand, true, opt) &&
      cover_subtype(coverer, operand, true, &c->stop, opt);

  return match_quiet(operand, coverer, opt) == MATCHTYPE_ACCEPT;
}

// Whether `type` is within Any, with capabilities ignored.
static bool is_within_any(ast_t* type, cover_check_t* c, pass_opt_t* opt)
{
  ast_t* any = type_builtin(opt, type, "Any");
  bool r = cover_subtype(type, any, true, &c->stop, opt);
  ast_free_unattached(any);
  return r;
}

// Whether `coverer`, which covers `type` for `operand`, also does that for each
// type argument for which `type` is denied.
//
// With [A: Any box], (C box, C box) matches an A and covers (C ref, C box). But
// it doesn't match when A is (C box, D box), and (C ref, C box) is then denied
// for its first element. This needs a tuple: two types that aren't tuples have
// one runtime type to compare, so a type argument that is denied for `type`
// matches each type that covers `type`.
//
// `element` is whether the types are elements of a tuple.
static bool always_covers(ast_t* operand, ast_t* type, ast_t* coverer,
  bool element, cover_check_t* c, pass_opt_t* opt)
{
  if(!in_mode(MODE_BOUND_OPERAND) && !can_vary(operand) && !can_vary(type) &&
    !can_vary(coverer))
    return true;

  // An empty interface as `type` is denied only for a tuple that is within it.
  // A coverer is then wide enough for that tuple.
  bool open_type = (ast_id(type) == TK_TYPEALIASREF) ||
    (ast_id(viewpoint_right_end(type)) == TK_TYPEPARAMREF);

  if((!pattern_may_hold_tuple(type, opt) &&
    !(open_type && may_hold_top_type(type, opt))) ||
    (!pattern_may_hold_tuple(operand, opt) &&
    !may_hold_top_type(operand, opt)) ||
    always_matches(operand, coverer, c, opt))
    return true;

  if(!cover_budget_step(c))
    return false;

  // Take apart the operand, then the types that are compared with it.
  if((ast_id(operand) == TK_TYPEALIASREF) ||
    (ast_id(viewpoint_right_end(operand)) == TK_TYPEPARAMREF))
  {
    bool is_alias = ast_id(operand) == TK_TYPEALIASREF;
    ast_t* opened = is_alias ? typealias_unfold(operand) :
      matchtype_bound(operand, NULL, opt);

    if(opened == NULL)
      return false;

    int saved = match_mode;

    if(!is_alias)
      mode_enter(MODE_BOUND_OPERAND);

    bool ok = always_covers(opened, type, coverer, element, c, opt);
    match_mode = saved;
    ast_free_unattached(opened);
    return ok;
  }

  if(ast_id(operand) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(operand); child != NULL;
      child = ast_sibling(child))
    {
      if((match_quiet(child, type, opt) == MATCHTYPE_DENY_CAP) &&
        !always_covers(child, type, coverer, element, c, opt))
        return false;
    }

    return true;
  }

  if((ast_id(type) == TK_TYPEALIASREF) || (ast_id(coverer) == TK_TYPEALIASREF))
  {
    bool is_type = ast_id(type) == TK_TYPEALIASREF;
    ast_t* unfolded = typealias_unfold(is_type ? type : coverer);

    if(unfolded == NULL)
      return false;

    bool ok = always_covers(operand, is_type ? unfolded : type,
      is_type ? coverer : unfolded, element, c, opt);
    ast_free_unattached(unfolded);
    return ok;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if((match_quiet(operand, child, opt) == MATCHTYPE_DENY_CAP) &&
        !always_covers(operand, child, coverer, element, c, opt))
        return false;
    }

    return true;
  }

  if(ast_id(coverer) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(coverer); child != NULL;
      child = ast_sibling(child))
    {
      // The union covers `type`, but this member alone might not.
      if(covers_part(operand, type, child, element, true, c, opt) &&
        always_covers(operand, type, child, element, c, opt))
        return true;
    }

    return false;
  }

  // An empty interface that holds a tuple holds each element.
  bool top = is_top_type(operand, true, opt);
  bool top_to = is_top_type(coverer, true, opt);

  if((ast_id(type) != TK_TUPLETYPE) ||
    (!top && (ast_id(operand) != TK_TUPLETYPE)) ||
    (!top_to && (ast_id(coverer) != TK_TUPLETYPE)))
    return false;

  // With [A: #read], a type that isn't an Any is within the bound. But an A can
  // be an Any box, which can't hold it, and then no coverer matches.
  if(top && typeparam_bound_allows_any_type(operand) &&
    !is_within_any(type, c, opt))
    return false;

  // The elements are compared in order. Up to the first one that is denied for
  // a type argument, `type` accepts the elements, and so does `coverer`. Each
  // one after it has to match `coverer` whatever the type argument is.
  ast_t* from = top ? operand : ast_child(operand);
  ast_t* to = top_to ? coverer : ast_child(coverer);
  bool denied = false;

  for(ast_t* child = ast_child(type);
    (child != NULL) && (from != NULL) && (to != NULL);
    child = ast_sibling(child))
  {
    if(denied)
    {
      if(!always_matches(from, to, c, opt))
        return false;
    } else if(match_quiet(from, child, opt) == MATCHTYPE_DENY_CAP) {
      if(!always_covers(from, child, to, true, c, opt))
        return false;

      denied = true;
    }

    if(!top_to)
      to = ast_sibling(to);

    if(!top)
      from = ast_sibling(from);
  }

  return true;
}

// Whether a member of `u` covers `type`, which didn't pass itself: that member
// passes and matches the operand, and covers `type` for it (see covers). A
// value bound through the union then holds what the covering member allows, and
// a later match on it checks every member of the union, the covering one
// included. Two members that both fail don't cover each other.
//
// For a denied member, that must be so for each type argument (see
// always_covers), or code generation would deny it later. It doesn't repeat a
// caller's check. A member that fails that check is safe where the covering
// member doesn't match, because no value reaches it.
//
// Sets `*stopped` when the result is false because a check stopped before it
// decided. If that was a subtype check at its guard, also moves the first such
// pair to `pair`.
static bool type_covered(union_check_t* u, ast_t* type, bool* stopped,
  match_indet_t* pair)
{
  cover_check_t c;
  memset(&c, 0, sizeof(cover_check_t));
  cover_stop_t* first = NULL;
  bool covered = false;
  member_t* m = u->members;

  for(ast_t* coverer = ast_child(u->pattern); !covered && (coverer != NULL);
    coverer = ast_sibling(coverer), m++)
  {
    if((u->check != NULL) && (member_check(u, m, coverer) != MEMBER_PASS))
      continue;

    if(member_match(u, m, coverer) != MATCHTYPE_ACCEPT)
      continue;

    if(m->cover == COVER_UNKNOWN)
      m->cover = operand_cover(u->operand, coverer, &m->stop, u->opt);

    c.budget = MAX_CHECK_STEPS;
    covered = covers(m->cover, u->operand, type, coverer, false, true, &c,
      u->opt);

    if(covered && (u->check == NULL))
    {
      c.budget = MAX_CHECK_STEPS;
      covered = always_covers(u->operand, type, coverer, false, &c,
        u->opt);
    }

    if((first == NULL) && (m->stop.sub != NULL))
      first = &m->stop;
    else if((first == NULL) && (c.stop.sub != NULL))
      first = &c.stop;
  }

  if(!covered && (first != NULL))
  {
    match_indet_t stop = {true, ast_dup(first->sub), ast_dup(first->super)};
    match_indet_move(pair, &stop);
  }

  // No pair is recorded when the limit ends the check. gen_match then reports
  // the case as denied, and not as one that the compiler can't decide.
  if(!covered && (c.limited || (first != NULL)))
    *stopped = true;

  cover_stop_clear(&c.stop);
  return covered;
}

static bool typeparam_tuples_match(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt);

static member_check_t type_check(union_check_t* u, ast_t* type, bool in_bound,
  size_t* budget, match_indet_t* pair);

// How many choices are left for the walk_bound_choices call in progress. The
// calls inside it use the same count. With a limit for each call, the time
// would be exponential in how deep the constraints nest. NULL outside
// walk_bound_choices.
static __pony_thread_local size_t* bound_choices = NULL;

// Whether try_steps or bound_choices reached 0 for the match in progress, or
// for a kept result that it used.
static __pony_thread_local bool try_steps_ended = false;

static bool a_member_rejects(ast_t* operand, ast_t* types, ast_t* except,
  pass_opt_t* opt);

static ast_t* first_union(ast_t* members)
{
  ast_t* child = ast_child(members);

  while((child != NULL) && (ast_id(child) != TK_UNIONTYPE))
    child = ast_sibling(child);

  return child;
}

// Whether a check of `bound` as a whole, a part of the bound of a type
// parameter, can differ from a check of each type that walk_bound_choices gives
// for it: it's a type parameter, or an intersection that holds one or a union.
static bool has_choices(ast_t* bound)
{
  if(ast_id(bound) == TK_TYPEPARAMREF)
    return true;

  if(ast_id(bound) != TK_ISECTTYPE)
    return false;

  for(ast_t* child = ast_child(bound); child != NULL;
    child = ast_sibling(child))
  {
    if((ast_id(child) == TK_UNIONTYPE) || has_choices(child))
      return true;
  }

  return false;
}

static void append_new_type(ast_t* members, ast_t* type)
{
  for(ast_t* child = ast_child(members); child != NULL;
    child = ast_sibling(child))
  {
    if(type_same_tree(child, type))
      return;
  }

  ast_append(members, ast_dup(type));
}

// Appends the members of the intersection `type` to `members`, each type once.
// Unlike collect_isect_members, keeps type parameters and viewpoints: the
// operand can be the same one.
static void collect_bound_members(ast_t* type, ast_t* members)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      collect_bound_members(child, members);

    return;
  }

  append_new_type(members, type);
}

// Whether `type` has a capability that members_with_cap can replace. For a type
// parameter with a view or a `!`, that would be the one before the change.
static bool has_own_cap(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) || ((ast_id(type) == TK_TYPEPARAMREF) &&
    cap_series_only_modifiers(type) && !cap_series_can_be_aliased(type));
}

// Whether `type` can have the capability `cap`. Sets `*eph` to the ephemerality
// that it has with it.
static bool type_can_have_cap(ast_t* type, token_id cap, token_id* eph)
{
  cap_member_t caps[CAP_MEMBERS_MAX];
  int count = cap_members(type_cap(type), TK_NONE, caps);

  // With [B: (C #any & (I trn | I box))], B has the written capability #any,
  // but it can only be a trn or a box.
  if(ast_id(type) == TK_TYPEPARAMREF)
    count = typeparam_keep_permitted_caps(type, caps, count,
      is_cap_star(type_cap(type)));

  bool found = false;
  *eph = TK_NONE;

  for(int i = 0; i < count; i++)
  {
    if(caps[i].cap == cap)
    {
      found = true;

      if(caps[i].eph != TK_NONE)
        *eph = caps[i].eph;
    }
  }

  return found;
}

static bool members_can_have_cap(ast_t* members, token_id cap)
{
  token_id eph;

  for(ast_t* child = ast_child(members); child != NULL;
    child = ast_sibling(child))
  {
    if(has_own_cap(child) && !type_can_have_cap(child, cap, &eph))
      return false;
  }

  return true;
}

// The type of a value that has each type in `members` and the capability `cap`.
// If `params` is false, the type parameters keep theirs. `*narrowed` is set if
// `params` is true and a type parameter had another one.
static ast_t* members_with_cap(ast_t* members, token_id cap, bool params,
  bool* narrowed)
{
  ast_t* copy = ast_dup(members);

  for(ast_t* child = ast_child(copy); child != NULL;
    child = ast_sibling(child))
  {
    bool param = ast_id(child) == TK_TYPEPARAMREF;

    if(!has_own_cap(child) || (param && !params) || (type_cap(child) == cap))
      continue;

    if(param)
    {
      type_narrow_start_cap(child, cap);
      *narrowed = true;
      continue;
    }

    token_id eph;
    type_can_have_cap(child, cap, &eph);
    type_clear_changes(child);
    ast_setid(ast_childidx(child, 3), cap);

    if(eph != TK_NONE)
      type_set_eph(child, eph);
  }

  if(ast_childcount(copy) > 1)
    return copy;

  ast_t* only = ast_pop(copy);
  ast_free(copy);
  return only;
}

// Gets one type that a bound allows. If `narrowed` isn't NULL, it's the same
// type, but each type parameter in it has only the capability of the choice. A
// match is safe if it's safe with one of the two: an operand `B` fits `B`, but
// not `B val`, and a `C val` can fit `B val`, but not `B`. match_choice can
// find it safe in one more way (see take_param_caps).
//
// Returns false to reject the type, for example if the match isn't safe. If
// `last` is true, that ends the walk. If it's false, the function must drop
// that result: walk_choices then calls it for the types that remain with the
// bounds of the type parameters.
typedef bool (*bound_type_fn)(ast_t* type, ast_t* narrowed, bool last,
  void* arg, pass_opt_t* opt);

typedef enum
{
  CHOICES_DONE,
  CHOICES_ENDED, // The function returned false.
  CHOICES_LIMIT  // There are too many choices (see bound_choices).
} choices_end_t;

static const token_id each_cap[] = {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX,
  TK_TAG};

#define EACH_CAP_COUNT (sizeof(each_cap) / sizeof(each_cap[0]))

// Whether the type argument for the type parameter `param` can only be one
// concrete type, so that all its values have the same capability.
static bool is_one_type(ast_t* param)
{
  return is_constructable(typeparam_root((ast_t*)ast_data(param)));
}

// Whether a choice of one member from each union in `bound` can have only type
// parameters in it, each of which can be a union.
static bool has_params_choice(ast_t* bound)
{
  switch(ast_id(bound))
  {
    case TK_TYPEPARAMREF:
      return !is_one_type(bound);

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
      {
        if(has_params_choice(child))
          return true;
      }

      return false;

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
      {
        if(!has_params_choice(child))
          return false;
      }

      return true;

    default:
      return false;
  }
}

// Returns a new list of members with the bound of each type parameter in
// `members` instead of the type parameter, or NULL if there is none to replace.
// A type parameter that can only be one type stays in the list too: an operand
// with the same type parameter has the same capability. `opened` has the type
// parameters whose bounds are already in the list, and gets the new ones.
static ast_t* open_member_params(ast_t* members, ast_t* opened, pass_opt_t* opt)
{
  ast_t* result = ast_from(members, TK_ISECTTYPE);
  bool any = false;

  for(ast_t* child = ast_child(members); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* bound = (ast_id(child) == TK_TYPEPARAMREF) ?
      known_bound(child, opt) : NULL;

    bool keep = (bound == NULL) || is_one_type(child);

    if(keep)
      append_new_type(result, child);

    if(bound == NULL)
      continue;

    size_t count = ast_childcount(opened);
    append_new_type(opened, child);

    if(ast_childcount(opened) > count)
    {
      collect_bound_members(bound, result);
      any = true;
    } else if(!keep) {
      any = true;
    }

    ast_free_unattached(bound);
  }

  if(any && (ast_child(result) != NULL))
    return result;

  ast_free_unattached(result);
  return NULL;
}

// `opened` has the type parameters whose bounds are in `members`.
static choices_end_t walk_choices(ast_t* members, ast_t* opened, ast_t* view,
  bound_type_fn fn, void* arg, pass_opt_t* opt)
{
  ast_t* choices = first_union(members);

  if(choices == NULL)
  {
    // The bounds of the type parameters can add many choices, so the first ones
    // are used only if `fn` returns false without them, or if each member is a
    // type parameter that can be a union. An X matches such an X, although
    // the two can be different parts of its type argument.
    ast_t* split_opened = ast_dup(opened);
    ast_t* split = open_member_params(members, split_opened, opt);
    bool last = split == NULL;

    if(!last && ((ast_child(opened) != NULL) || has_params_choice(members)))
    {
      choices_end_t end = walk_choices(split, split_opened, view, fn, arg, opt);
      ast_free_unattached(split);
      ast_free_unattached(split_opened);
      return end;
    }

    choices_end_t end = CHOICES_DONE;

    for(size_t i = 0; (i < EACH_CAP_COUNT) && (end == CHOICES_DONE); i++)
    {
      if(!members_can_have_cap(members, each_cap[i]))
        continue;

      bool differs = false;
      ast_t* type = members_with_cap(members, each_cap[i], false, NULL);
      ast_t* narrowed = members_with_cap(members, each_cap[i], true, &differs);
      ast_t* type_view = viewpoint_view_as(view, type, opt);
      ast_t* narrowed_view = differs ?
        viewpoint_view_as(view, narrowed, opt) : NULL;
      bool go_on = (type_view != NULL) &&
        fn(type_view, narrowed_view, last, arg, opt);

      ast_free_unattached(type);
      ast_free_unattached(narrowed);
      ast_free_unattached(type_view);
      ast_free_unattached(narrowed_view);

      if(!go_on)
        end = CHOICES_ENDED;
    }

    if((end == CHOICES_ENDED) && !last)
      end = walk_choices(split, split_opened, view, fn, arg, opt);

    ast_free_unattached(split);
    ast_free_unattached(split_opened);
    return end;
  }

  for(ast_t* choice = ast_child(choices); choice != NULL;
    choice = ast_sibling(choice))
  {
    if(*bound_choices == 0)
    {
      try_steps_ended = true;
      return CHOICES_LIMIT;
    }

    (*bound_choices)--;
    ast_t* chosen = ast_from(members, TK_ISECTTYPE);

    for(ast_t* child = ast_child(members); child != NULL;
      child = ast_sibling(child))
    {
      if(child != choices)
        collect_bound_members(child, chosen);
    }

    collect_bound_members(choice, chosen);
    bool possible = false;

    for(size_t i = 0; (i < EACH_CAP_COUNT) && !possible; i++)
      possible = members_can_have_cap(chosen, each_cap[i]);

    for(ast_t* type = ast_child(chosen); possible && (type != NULL);
      type = ast_sibling(type))
    {
      if(ast_id(type) == TK_NOMINAL)
        possible = !a_member_rejects(type, chosen, type, opt);
    }

    choices_end_t end = CHOICES_DONE;

    if(possible)
      end = walk_choices(chosen, opened, view, fn, arg, opt);

    ast_free_unattached(chosen);

    if(end != CHOICES_DONE)
      return end;
  }

  return CHOICES_DONE;
}

// Calls `fn` for each type that `bound` allows. `bound` is a member of the
// bound of the type parameter at the right end of `view`, and each type is seen
// through the viewpoints in `view`. Goes through each choice of one member from
// each union, and through each capability that the chosen types have in common.
// Also goes through the bounds of the type parameters in a choice, if `fn`
// returns false without them or if the choice has only type parameters that can
// be unions. A choice of types that no value has together doesn't count. Makes
// at most `limit` choices, or as many as the walk around it has left.
static choices_end_t walk_bound_choices(ast_t* bound, ast_t* view, size_t limit,
  bound_type_fn fn, void* arg, pass_opt_t* opt)
{
  size_t choices = limit;
  size_t* outer = bound_choices;

  if(outer == NULL)
    bound_choices = &choices;

  int saved = mode_enter(MODE_BOUND_CHOICES);
  ast_t* members = ast_from(bound, TK_ISECTTYPE);
  collect_bound_members(bound, members);
  ast_t* opened = ast_from(bound, TK_ISECTTYPE);
  choices_end_t end = walk_choices(members, opened, view, fn, arg, opt);
  ast_free_unattached(opened);
  ast_free_unattached(members);
  match_mode = saved;
  bound_choices = outer;
  return end;
}

static bool add_choice(ast_t* type, ast_t* narrowed, bool last, void* arg,
  pass_opt_t* opt)
{
  (void)narrowed;
  (void)opt;

  // Without `last`, the walk comes back with the bounds of the type parameters
  // in `type`.
  if(last)
    ast_append((ast_t*)arg, ast_dup(type));

  return last;
}

// Returns a new union of the types that walk_bound_choices gives, or NULL if
// there are none or if it makes more than MAX_CHECK_STEPS choices. Also returns
// NULL inside another walk, because it would use up the choices of that one.
static ast_t* bound_choices_union(ast_t* bound, ast_t* view, bool* limited,
  pass_opt_t* opt)
{
  if(bound_choices != NULL)
    return NULL;

  ast_t* types = ast_from(bound, TK_UNIONTYPE);
  choices_end_t end = walk_bound_choices(bound, view, MAX_CHECK_STEPS,
    add_choice, types, opt);

  if((end == CHOICES_LIMIT) && (limited != NULL))
    *limited = true;

  if((end != CHOICES_DONE) || (ast_child(types) == NULL))
  {
    ast_free_unattached(types);
    return NULL;
  }

  return types;
}

typedef struct choice_check_t
{
  union_check_t* u;
  size_t* budget;
  match_indet_t* pair;
  member_check_t result;
} choice_check_t;

static bool check_choice(ast_t* type, ast_t* narrowed, bool last, void* arg,
  pass_opt_t* opt)
{
  (void)opt;
  choice_check_t* c = (choice_check_t*)arg;
  bool failed = c->u->failed != NULL;
  match_indet_t pair = {false, NULL, NULL};
  member_check_t r = type_check(c->u, type, true, c->budget, &pair);

  if((r != MEMBER_PASS) && (narrowed != NULL))
  {
    if(!failed)
    {
      ast_free_unattached(c->u->failed);
      c->u->failed = NULL;
    }

    match_indet_clear(&pair);
    r = type_check(c->u, narrowed, true, c->budget, &pair);
  }

  if((r == MEMBER_FAIL) && !last)
  {
    if(!failed)
    {
      ast_free_unattached(c->u->failed);
      c->u->failed = NULL;
    }

    match_indet_clear(&pair);
    return false;
  }

  match_indet_move(c->pair, &pair);

  if(r != MEMBER_PASS)
    c->result = r;

  return r != MEMBER_FAIL;
}

// Checks each type in `bound`, the bound of the type parameter at the right end
// of `type`, as seen through the viewpoints in `type`. The types don't cover
// each other, because a type argument can be one of them alone. See
// denied_type_check for `budget`.
static member_check_t bound_check(union_check_t* u, ast_t* type, ast_t* bound,
  size_t* budget, match_indet_t* pair)
{
  if(ast_id(bound) == TK_UNIONTYPE)
  {
    member_check_t acc = MEMBER_PASS;

    for(ast_t* child = ast_child(bound);
      (child != NULL) && (acc != MEMBER_FAIL); child = ast_sibling(child))
    {
      member_check_t r = bound_check(u, type, child, budget, pair);

      if(r != MEMBER_PASS)
        acc = r;
    }

    return acc;
  }

  if(has_choices(bound) || (ast_id(type) == TK_ARROW))
  {
    choice_check_t c = {u, budget, pair, MEMBER_PASS};
    choices_end_t end = walk_bound_choices(bound, type, MAX_BOUND_CHOICES,
      check_choice, &c, u->opt);

    if(end == CHOICES_LIMIT)
      return MEMBER_INDET;

    // The walk also ends if a type can't be seen through the viewpoints.
    if((end == CHOICES_ENDED) && (c.result == MEMBER_PASS))
      return MEMBER_FAIL;

    return c.result;
  }

  ast_t* view = viewpoint_view_as(type, bound, u->opt);

  if(view == NULL)
    return MEMBER_FAIL;

  member_check_t r = type_check(u, view, true, budget, pair);
  ast_free_unattached(view);
  return r;
}

// The result for `type`, which didn't pass its own check: `r` is that result.
// `type` passes if a member of `u` covers it. A type parameter or a viewpoint
// on one also passes if each type in its bound does (see bound_check) and
// typeparam_tuples_match is true for it.
// `indet` has the pair that `r` rests on, and gets the one that the new result
// rests on. `budget` counts down the bounds.
static member_check_t denied_type_check(union_check_t* u, ast_t* type,
  member_check_t r, size_t* budget, match_indet_t* indet)
{
  bool stopped = false;

  if(type_covered(u, type, &stopped, indet))
    return MEMBER_PASS;

  ast_t* param = viewpoint_right_end(type);
  ast_t* bound = NULL;

  if((ast_id(param) == TK_TYPEPARAMREF) &&
    typeparam_tuples_match(u->operand, type, NULL, u->opt))
    bound = known_bound(param, u->opt);

  if(bound != NULL)
  {
    if(*budget == 0)
    {
      ast_free_unattached(bound);
      return MEMBER_INDET;
    }

    (*budget)--;
    match_indet_clear(indet);
    r = bound_check(u, type, bound, budget, indet);
    ast_free_unattached(bound);
    return r;
  }

  return stopped ? MEMBER_INDET : r;
}

// Checks each type that `type`, a member of the pattern that `u` is for, can
// be: the members of a union and what an alias stands for. Such a type passes
// if it passes the check itself or by denied_type_check, which can also check
// the bound of a type parameter.
//
// `in_bound` is whether `type` comes from the bound of a type parameter. A
// match with it that stopped before it decided doesn't pass, because the match
// with a type argument can decide otherwise. `pair` gets the first pair that
// the result rests on. See denied_type_check for `budget`.
static member_check_t type_check(union_check_t* u, ast_t* type, bool in_bound,
  size_t* budget, match_indet_t* pair)
{
  if(ast_id(type) == TK_UNIONTYPE)
  {
    member_check_t acc = MEMBER_PASS;

    for(ast_t* child = ast_child(type);
      (child != NULL) && (acc != MEMBER_FAIL); child = ast_sibling(child))
    {
      member_check_t r = type_check(u, child, in_bound, budget, pair);

      if(r != MEMBER_PASS)
        acc = r;
    }

    return acc;
  }

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
    {
      if(u->failed == NULL)
        u->failed = ast_dup(type);

      return MEMBER_FAIL;
    }

    // Flattening removes repeated aliases, so each one is checked once.
    ast_t* flat = typealias_flatten(unfolded);
    member_check_t r = type_check(u, (flat != NULL) ? flat : unfolded,
      in_bound, budget, pair);
    ast_free_unattached(flat);
    ast_free_unattached(unfolded);
    return r;
  }

  match_indet_t indet = {false, NULL, NULL};
  member_check_t r;

  if(u->check != NULL)
  {
    r = u->check(u->operand, type, u->arg, u->opt);
  } else {
    indet_scope_t scope = indet_scope_begin(in_bound || in_mode(MODE_RECORD));
    matchtype_t match = match_quiet(u->operand, type, u->opt);
    indet_scope_end(scope, &indet);

    if(match == MATCHTYPE_DENY_CAP)
      r = MEMBER_FAIL;
    else
      r = (in_bound && indet.set) ? MEMBER_INDET : MEMBER_PASS;
  }

  if(r != MEMBER_PASS)
    r = denied_type_check(u, type, r, budget, &indet);

  // For a type parameter, `failed` can already hold a type from its bound.
  if((r == MEMBER_FAIL) && (u->failed == NULL))
    u->failed = ast_dup(type);

  match_indet_move(pair, &indet);
  return r;
}

static bool is_bool_value(ast_t* type)
{
  return (ast_id(type) == TK_BOOL_TRUE) || (ast_id(type) == TK_BOOL_FALSE);
}

void matchtype_restore_bool(ast_t* type)
{
  if(is_bool_value(type))
    ast_setid(type, TK_NOMINAL);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    matchtype_restore_bool(child);
}

static bool has_bool_value(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_bool_value(child))
          return true;
      }

      return false;

    default:
      return is_bool_value(type);
  }
}

// TK_BOOL_TRUE or TK_BOOL_FALSE if only that value of Bool can have the type
// `type`, or TK_NONE. An alternative of a type parameter is an intersection
// with that value in it.
static token_id only_bool_value(ast_t* type)
{
  if(is_bool_value(type))
    return ast_id(type);

  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(is_bool_value(child))
        return ast_id(child);
    }
  }

  return TK_NONE;
}

// Whether every value of `element` fits `member`, for an element of a tuple and
// the same element of a tuple pattern.
static bool holds_element(ast_t* element, ast_t* member, pass_opt_t* opt)
{
  // is_subtype gives the same results for these, but it's much slower.
  if(ast_id(member) == TK_DONTCARETYPE)
    return true;

  if(is_bool_value(element) && is_bool_value(member))
    return ast_id(element) == ast_id(member);

  return is_subtype(element, member, NULL, opt);
}

// Whether could_overlap finds that `a` and `b` can share a value. Either type
// can have the two values of Bool as separate types.
static bool overlaps(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  // could_overlap doesn't know the values of Bool.
  token_id bool_a = only_bool_value(a);
  token_id bool_b = only_bool_value(b);

  if((bool_a != TK_NONE) && (bool_b != TK_NONE) && (bool_a != bool_b))
    return false;

  ast_t* whole_a = has_bool_value(a) ? ast_dup(a) : NULL;
  ast_t* whole_b = has_bool_value(b) ? ast_dup(b) : NULL;

  if(whole_a != NULL)
    matchtype_restore_bool(whole_a);

  if(whole_b != NULL)
    matchtype_restore_bool(whole_b);

  overlap_t overlap = could_overlap((whole_a != NULL) ? whole_a : a,
    (whole_b != NULL) ? whole_b : b, opt);
  ast_free_unattached(whole_a);
  ast_free_unattached(whole_b);
  return overlap != OVERLAP_NO;
}

bool matchtype_may_have_values(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_BOOL_TRUE:
    case TK_BOOL_FALSE:
      return true;

    default:
      return overlaps(type, type, opt);
  }
}

// Whether `type` has no values, or a member of it (for a union) or an element
// of it (for a tuple) has none.
static bool has_part_without_values(ast_t* type, pass_opt_t* opt)
{
  if((ast_id(type) == TK_UNIONTYPE) || (ast_id(type) == TK_TUPLETYPE))
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(has_part_without_values(child, opt))
        return true;
    }
  }

  return !matchtype_may_have_values(type, opt);
}

// Whether `a`, a type in a tuple, and `b`, the type in the same place of a
// pattern, can share a value. A type without values shares none with any type,
// but the cases still have to cover it, and this pattern can be the one that
// does. So this is also true if a part of `a` has no values.
static bool may_share_value(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return overlaps(a, b, opt) || has_part_without_values(a, opt);
}

takes_t matchtype_takes(ast_t* tuple, ast_t* member, pass_opt_t* opt)
{
  pony_assert(ast_id(tuple) == TK_TUPLETYPE);

  if(ast_id(member) != TK_TUPLETYPE)
    return is_subtype(tuple, member, NULL, opt) ? TAKES_ALL :
      may_share_value(tuple, member, opt) ? TAKES_SOME : TAKES_NONE;

  if(ast_childcount(member) != ast_childcount(tuple))
    return TAKES_NONE;

  takes_t result = TAKES_ALL;
  ast_t* m = ast_child(member);

  for(ast_t* e = ast_child(tuple); e != NULL;
    e = ast_sibling(e), m = ast_sibling(m))
  {
    takes_t takes;

    // An element that the member holds whole can't rule the member out, so only
    // the others need the slower overlap check.
    if((ast_id(e) == TK_TUPLETYPE) && (ast_id(m) == TK_TUPLETYPE))
      takes = matchtype_takes(e, m, opt);
    else
      takes = holds_element(e, m, opt) ? TAKES_ALL :
        may_share_value(e, m, opt) ? TAKES_SOME : TAKES_NONE;

    if(takes == TAKES_NONE)
      return TAKES_NONE;

    if(takes == TAKES_SOME)
      result = TAKES_SOME;
  }

  return result;
}

static ast_t* find_leaf(ast_t* tuple, ast_t* candidates,
  can_split_fn can_split, void* arg, pass_opt_t* opt);

ast_t* matchtype_leaf_to_split(ast_t* tuple, ast_t* pattern,
  can_split_fn can_split, void* arg, pass_opt_t* opt)
{
  pony_assert(ast_id(tuple) == TK_TUPLETYPE);
  pony_assert(ast_id(pattern) == TK_UNIONTYPE);
  ast_t* members = type_union_members(pattern);
  ast_t* candidates = ast_from(pattern, TK_UNIONTYPE);
  ast_t* member;

  while((member = ast_pop(members)) != NULL)
  {
    if(matchtype_takes(tuple, member, opt) != TAKES_NONE)
      ast_append(candidates, member);
    else
      ast_free_unattached(member);
  }

  ast_free_unattached(members);
  ast_t* leaf = find_leaf(tuple, candidates, can_split, arg, opt);
  ast_free_unattached(candidates);
  return leaf;
}

// The search of matchtype_leaf_to_split. `candidates` has the members of the
// pattern that can match the tuple, with no aliases or unions among them.
static ast_t* find_leaf(ast_t* tuple, ast_t* candidates,
  can_split_fn can_split, void* arg, pass_opt_t* opt)
{
  size_t index = 0;

  for(ast_t* child = ast_child(tuple); child != NULL;
    child = ast_sibling(child), index++)
  {
    if(ast_id(child) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(child);

      if(unfolded != NULL)
        ast_replace(&child, unfolded);
    }

    // What the members have for this element, without those that hold all of
    // it. Only a nested tuple needs more than one of them.
    ast_t* rest = NULL;
    bool nested = ast_id(child) == TK_TUPLETYPE;

    for(ast_t* member = ast_child(candidates);
      (member != NULL) && (nested || (rest == NULL));
      member = ast_sibling(member))
    {
      ast_t* part = (ast_id(member) == TK_TUPLETYPE) ?
        ast_childidx(member, index) : member;

      if((part != member) && holds_element(child, part, opt))
        continue;

      if(rest == NULL)
        rest = ast_from(candidates, TK_UNIONTYPE);

      ast_append(rest, ast_dup(part));
    }

    if(rest == NULL)
      continue;

    ast_t* leaf = NULL;

    if(nested)
      leaf = matchtype_leaf_to_split(child, rest, can_split, arg, opt);
    else if((can_split != NULL) ? can_split(child, arg, opt) :
      (ast_id(child) == TK_UNIONTYPE))
      leaf = child;

    ast_free_unattached(rest);

    if(leaf != NULL)
      return leaf;
  }

  return NULL;
}

member_check_t matchtype_check_members(ast_t* operand, ast_t* pattern,
  member_check_fn check, void* arg, ast_t** failed, pass_opt_t* opt)
{
  size_t budget = MAX_CHECK_STEPS;
  member_check_t acc = MEMBER_PASS;

  union_check_t u;
  union_check_init(&u, operand, pattern, check, arg, opt);
  member_t* m = u.members;

  for(ast_t* member = ast_child(pattern);
    (member != NULL) && (acc != MEMBER_FAIL);
    member = ast_sibling(member), m++)
  {
    member_check_t r = member_check(&u, m, member);

    if(r != MEMBER_PASS)
    {
      match_indet_t ignored = {false, NULL, NULL};
      r = denied_type_check(&u, member, r, &budget, &ignored);
      match_indet_clear(&ignored);
    }

    if((r == MEMBER_FAIL) && (failed != NULL))
      *failed = member;

    if(r != MEMBER_PASS)
      acc = r;
  }

  union_check_clear(&u);
  return acc;
}

// Whether the pairwise alias check on the references taken out of the empty
// interface `operand` skips `member` of the union `type`. It skips a tuple
// member when `operand` is a subtype of a member that isn't a tuple: every
// value then binds through that member, and code that later takes a tuple out
// of the binding is checked again.
static bool is_omitted_tuple_member(ast_t* operand, ast_t* type,
  ast_t* member, pass_opt_t* opt)
{
  if((ast_id(type) != TK_UNIONTYPE) || (ast_id(member) != TK_TUPLETYPE))
    return false;

  for(ast_t* coverer = ast_child(type); coverer != NULL;
    coverer = ast_sibling(coverer))
  {
    if((ast_id(coverer) != TK_TUPLETYPE) &&
      is_subtype(operand, coverer, NULL, opt))
      return true;
  }

  return false;
}

// Returns a new type with the members that a value of `type` can have, if
// `type` is a type alias, a type parameter with a known bound (see open_member)
// that has no empty interface, or a viewpoint on such a type parameter.
// Otherwise returns NULL (see matchtype_bound for `limited`). With an empty
// interface, a type argument can be a tuple, and a pattern that fits the
// interface doesn't always fit a tuple.
//
// A viewpoint isn't opened while its left side can be `this` or a type
// parameter with several capabilities. Other code takes those one by one:
// match_reify_arrow for a whole operand, and reify_open_arrow_in_pair for a
// tuple element. The upper bound joins what they give, so it can fail a pattern
// that each of them fits.
static ast_t* open_operand(ast_t* type, bool* limited, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
    return typealias_unfold(type);

  ast_t* param = viewpoint_right_end(type);

  if(ast_id(param) != TK_TYPEPARAMREF)
    return NULL;

  ast_t* bound = open_member(param, limited, opt);

  if((bound != NULL) && holds_top_type(bound, limited, opt))
  {
    ast_free_unattached(bound);
    return NULL;
  }

  if((bound == NULL) || (param == type))
    return bound;

  ast_free_unattached(bound);
  ast_t* r_type = NULL;

  if(viewpoint_reifyarrow_left_pair(type, type, NULL, &r_type, NULL, opt))
  {
    viewpoint_reify_free(r_type, NULL);
    return NULL;
  }

  return matchtype_bound(type, limited, opt);
}

typedef enum
{
  ELEMENT_NONE,
  ELEMENT_UNION,
  ELEMENT_OPEN,  // A type that open_operand gives a result for.
  ELEMENT_FAILED // A type alias that doesn't unfold.
} element_t;

// Finds the first element of the tuple `type`, searching nested tuples, to take
// apart: the first type that open_operand opens or, if there is none, the first
// union. `*opened` gets what open_operand gives.
static element_t element_to_split(ast_t* type, ast_t** elem, ast_t** opened,
  pass_opt_t* opt)
{
  element_t found = ELEMENT_NONE;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    switch(ast_id(child))
    {
      case TK_UNIONTYPE:
        if(found == ELEMENT_NONE)
        {
          found = ELEMENT_UNION;
          *elem = child;
        }
        break;

      case TK_TYPEALIASREF:
      case TK_TYPEPARAMREF:
      case TK_ARROW:
        *opened = open_operand(child, NULL, opt);

        if(*opened != NULL)
        {
          *elem = child;
          return ELEMENT_OPEN;
        }

        if(ast_id(child) == TK_TYPEALIASREF)
          return ELEMENT_FAILED;
        break;

      case TK_TUPLETYPE:
      {
        ast_t* nested = NULL;
        element_t r = element_to_split(child, &nested, opened, opt);

        if((r == ELEMENT_OPEN) || (r == ELEMENT_FAILED))
        {
          *elem = nested;
          return r;
        }

        if((r == ELEMENT_UNION) && (found == ELEMENT_NONE))
        {
          found = r;
          *elem = nested;
        }
        break;
      }

      default: {}
    }
  }

  return found;
}

// Finds the union in the tuple `type` to take apart first when it's matched
// against the union `pattern`: the first one that can change the result, or
// else the first one. The order doesn't change the result of a walk that visits
// every alternative, but the number of alternatives is limited. The caller owns
// `type`, and no element in it is an alias.
static ast_t* union_to_split(ast_t* type, ast_t* pattern, ast_t* first,
  pass_opt_t* opt)
{
  ast_t* found = matchtype_leaf_to_split(type, pattern, NULL, NULL, opt);
  return (found != NULL) ? found : first;
}

// Whether walk_alternatives can take `operand` apart, or reports that it
// reached a limit.
static bool has_alternatives(ast_t* operand, pass_opt_t* opt)
{
  ast_t* opened = NULL;
  bool limited = false;

  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
    case TK_TYPEALIASREF:
      return true;

    case TK_TYPEPARAMREF:
    case TK_ARROW:
      opened = open_operand(operand, &limited, opt);
      ast_free_unattached(opened);
      return limited || (opened != NULL);

    case TK_TUPLETYPE:
    {
      ast_t* elem = NULL;
      element_t r = element_to_split(operand, &elem, &opened, opt);
      ast_free_unattached(opened);
      return r != ELEMENT_NONE;
    }

    default: {}
  }

  return false;
}

// A union pattern in a match with one operand. The members are tried as they
// are written first: an alias can match as a whole when checking its members
// one by one would reach the limit. When a member is denied, each type that it
// can be is tried against the pattern with its aliases written out, so an alias
// gives what the union it stands for gives.
typedef struct union_match_t
{
  union_check_t written;
  union_check_t flat;
  ast_t* flat_pattern; // NULL if there is no alias to write out.
  bool flat_ready;
  size_t budget;       // For denied_type_check.
} union_match_t;

static void union_match_init(union_match_t* u, ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  union_check_init(&u->written, operand, pattern, NULL, NULL, opt);
  u->flat_pattern = NULL;
  u->flat_ready = false;
  u->budget = MAX_CHECK_STEPS;
}

static void union_match_clear(union_match_t* u)
{
  union_check_clear(&u->written);

  if(u->flat_pattern != NULL)
  {
    union_check_clear(&u->flat);
    ast_free_unattached(u->flat_pattern);
  }
}

// Whether the capability denial on `member`, which `m` is the entry for,
// doesn't count: another member covers it, or the types that it can be pass
// (see type_check). `pair` gets the first pair that the result rests on. Sets
// `*stopped` when the denial counts because a check stopped before it decided.
// If `failed` isn't NULL and the denial counts because of one type that the
// member can be, it gets that type, which `u` holds until the next call.
static bool denied_member_passes(union_match_t* u, member_t* m, ast_t* member,
  bool* stopped, match_indet_t* pair, ast_t** failed)
{
  union_check_t* w = &u->written;

  if(type_covered(w, member, stopped, pair))
  {
    match_indet_move(pair, &m->indet);
    return true;
  }

  if(!u->flat_ready)
  {
    u->flat_ready = true;
    u->flat_pattern = typealias_flatten(w->pattern);

    if(u->flat_pattern != NULL)
      union_check_init(&u->flat, w->operand, u->flat_pattern, NULL, NULL,
        w->opt);
  }

  // Without an alias or a type parameter to take apart, the result is the same.
  if((u->flat_pattern == NULL) &&
    (ast_id(member) != TK_TYPEALIASREF) &&
    (ast_id(viewpoint_right_end(member)) != TK_TYPEPARAMREF))
    return false;

  match_indet_t parts = {false, NULL, NULL};
  union_check_t* c = (u->flat_pattern != NULL) ? &u->flat : w;
  ast_free_unattached(c->failed);
  c->failed = NULL;
  member_check_t r = type_check(c, member, false, &u->budget, &parts);

  if(r == MEMBER_PASS)
  {
    // The result rests on the parts, and not on the member as a whole.
    match_indet_clear(pair);
    match_indet_move(pair, &parts);
    return true;
  }

  match_indet_clear(&parts);

  if(r == MEMBER_INDET)
    *stopped = true;
  else if(failed != NULL)
    *failed = c->failed;

  return false;
}

// Matches `operand` against each member of the union `pattern`. A capability
// denial on a member doesn't count if denied_member_passes returns true for it.
static matchtype_t match_union_members(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  union_match_t u;
  union_match_init(&u, operand, pattern, opt);
  matchtype_t ok = MATCHTYPE_REJECT;
  member_t* m = u.written.members;

  for(ast_t* child = ast_child(pattern); (child != NULL) && !union_done(ok);
    child = ast_sibling(child), m++)
  {
    matchtype_t r = member_match(&u.written, m, child);
    match_indet_t pair = {false, NULL, NULL};
    bool stopped = false;

    if((r == MATCHTYPE_DENY_CAP) &&
      denied_member_passes(&u, m, child, &stopped, &pair, NULL))
    {
      // A type that covers another accepts. It can be a part of a member that
      // is denied as a whole, and then no other step of this loop adds that
      // result.
      // For (CU | DU), where CU is (C val | T1 ref) and DU is (D val | T2 ref),
      // each alias can hold the type that covers a type of the other.
      union_add(&ok, MATCHTYPE_ACCEPT);
    } else {
      union_add(&ok, r);
      match_indet_move(&pair, &m->indet);
    }

    if(pair.set)
      match_indet_note(pair.operand, pair.pattern);

    match_indet_clear(&pair);
  }

  union_match_clear(&u);
  return ok;
}

typedef enum
{
  WALK_DONE,
  WALK_ENDED, // No later alternative can change the result.
  WALK_LIMIT, // The budget ran out.
  WALK_FAILED // A type alias didn't unfold.
} walk_t;

typedef struct split_match_t
{
  // The operand that is split. It was denied as a whole.
  ast_t* whole;
  ast_t* pattern;
  ast_t** denied;
  matchtype_t result;
  pass_opt_t* opt;

  // The steps that are left. Used only if no outer split has a count (see
  // try_steps).
  size_t try_steps;
} split_match_t;

// match_part_whole can match an element of a tuple against a nested union,
// which splits that element, and that split calls match_part_whole again. With
// a limit for each split, the time would be exponential in how deep the tuples
// nest. So all the splits inside the match_part_whole calls of one split count
// their steps here together. At 0, those calls fail, and the types are only
// taken apart. NULL outside match_part_whole.
static __pony_thread_local size_t* try_steps = NULL;

static bool match_reify_arrow(ast_t* operand, ast_t* pattern,
  bool arrow_is_operand, matchtype_t* result, errorframe_t* errorf,
  bool report_reject, pass_opt_t* opt);

static bool accepts_each_instance(ast_t* operand, ast_t* pattern,
  bool arrow_is_operand, pass_opt_t* opt);

static matchtype_t eval_reified_pair(ast_t* r_operand, ast_t* r_pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt);

// Matches `part` of the operand against the members of the pattern.
static matchtype_t match_split_part(ast_t* part, split_match_t* m)
{
  int saved = match_mode;

  // The split can have opened a type parameter, and `part`, or an element of
  // it, can be from the bound.
  if(has_typeparam_part(m->whole, false))
    mode_enter(MODE_BOUND_OPERAND);

  matchtype_t r = match_union_members(part, m->pattern, m->opt);
  match_mode = saved;
  return r;
}

// Matches `part`, which stands for several alternatives, as one type. Returns
// false when it is denied, because only some of the alternatives may be, and
// when the limit is reached (see try_steps). Otherwise adds the result, which
// is right for each of them.
static bool match_part_whole(ast_t* part, split_match_t* m)
{
  size_t* outer = try_steps;

  if(outer == NULL)
    try_steps = &m->try_steps;

  if(*try_steps == 0)
  {
    try_steps = outer;
    try_steps_ended = true;
    return false;
  }

  int saved = mode_enter(MODE_PART_WHOLE);

  // A denied try must not leave its pair in the record. The result then rests
  // on the pairs of the alternatives.
  match_indet_t indet;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t r = match_split_part(part, m);
  indet_scope_end(scope, &indet);
  match_mode = saved;
  try_steps = outer;

  if(r == MATCHTYPE_DENY_CAP)
  {
    match_indet_clear(&indet);
    return false;
  }

  match_indet_move(&match_indet, &indet);
  union_add(&m->result, r);
  return true;
}

// Adds the result for one alternative to `m`. Returns false when no later
// alternative can change it.
static bool match_alternative(ast_t* alternative, split_match_t* m)
{
  matchtype_t r;

  if((ast_id(alternative) != TK_ARROW) ||
    !match_reify_arrow(alternative, m->pattern, true, &r, NULL, false, m->opt))
    r = match_split_part(alternative, m);
  matchtype_t before = m->result;
  union_add(&m->result, r);

  if((r == MATCHTYPE_DENY_CAP) && (m->result != before) &&
    (m->denied != NULL))
  {
    ast_free_unattached(*m->denied);
    *m->denied = ast_dup(alternative);
  }

  return !union_done(m->result);
}

// Matches each type that a value of `operand` can have: splits unions, opens
// the types that open_operand opens, and distributes tuples over the unions in
// their elements, so ((A | B), C) gives (A, C) and (B, C). An operand that
// stands for several types is matched as a whole first. It is taken apart if
// that is denied or if no step is left for it (see try_steps). The aliases of
// unions in a union are written out without that first match.
//
// `budget` counts down the types to open and, when `in_tuple` is set, the types
// to match. `operand` then comes from the split of a tuple, which can give as
// many types as the product of the sizes of the unions in it. The other types
// aren't counted, because their sizes only add up. So if the check for a type
// parameter stays within the limit, the check for its type argument can reach
// it only when the type argument is in a tuple, holds one, or has many aliases.
static walk_t walk_alternatives(ast_t* operand, bool in_tuple, size_t* budget,
  split_match_t* m)
{
  if(in_tuple && (*budget == 0))
    return WALK_LIMIT;

  if(try_steps != NULL)
  {
    if(*try_steps == 0)
    {
      try_steps_ended = true;
      return WALK_LIMIT;
    }

    (*try_steps)--;
  }

  if((operand != m->whole) && (ast_id(operand) != TK_UNIONTYPE) &&
    has_alternatives(operand, m->opt) && match_part_whole(operand, m))
  {
    if(in_tuple)
      (*budget)--;

    return union_done(m->result) ? WALK_ENDED : WALK_DONE;
  }

  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
    {
      // With each alias of a union matched as a whole first, a type at the end
      // of a chain of aliases would be matched again for each of them.
      ast_t* flat = typealias_flatten(operand);
      ast_t* members = (flat != NULL) ? flat : operand;
      walk_t w = WALK_DONE;

      for(ast_t* child = ast_child(members);
        (w == WALK_DONE) && (child != NULL); child = ast_sibling(child))
        w = walk_alternatives(child, in_tuple, budget, m);

      ast_free_unattached(flat);
      return w;
    }

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      bool limited = false;
      ast_t* opened = open_operand(operand, &limited, m->opt);

      if(limited)
        return WALK_LIMIT;

      if(opened == NULL)
      {
        if(ast_id(operand) == TK_TYPEALIASREF)
          return WALK_FAILED;

        break;
      }

      walk_t w = WALK_LIMIT;

      if(*budget > 0)
      {
        (*budget)--;
        w = walk_alternatives(opened, in_tuple, budget, m);
      }

      ast_free_unattached(opened);
      return w;
    }

    case TK_TUPLETYPE:
    {
      // Open every element before splitting any union, so that each element is
      // opened once and not once per alternative.
      ast_t* copy = ast_dup(operand);
      ast_t* slot = NULL;
      ast_t* opened = NULL;
      bool changed = false;
      element_t e;

      while((e = element_to_split(copy, &slot, &opened, m->opt)) ==
        ELEMENT_OPEN)
      {
        if(*budget == 0)
        {
          ast_free_unattached(opened);
          ast_free_unattached(copy);
          return WALK_LIMIT;
        }

        (*budget)--;
        ast_replace(&slot, opened);
        changed = true;
      }

      walk_t w = WALK_DONE;

      if(e == ELEMENT_FAILED)
      {
        w = WALK_FAILED;
      } else if(changed) {
        w = walk_alternatives(copy, true, budget, m);
      } else if(e == ELEMENT_UNION) {
        slot = union_to_split(copy, m->pattern, slot, m->opt);
        ast_t* elem = ast_dup(slot);

        for(ast_t* child = ast_child(elem);
          (w == WALK_DONE) && (child != NULL); child = ast_sibling(child))
        {
          ast_replace(&slot, child);
          w = walk_alternatives(copy, true, budget, m);
        }

        ast_free_unattached(elem);
      } else {
        ast_free_unattached(copy);
        break;
      }

      ast_free_unattached(copy);
      return w;
    }

    default: {}
  }

  if(in_tuple)
    (*budget)--;

  return match_alternative(operand, m) ? WALK_DONE : WALK_ENDED;
}

// Matches each type that a value of `operand` can have (see
// walk_alternatives) against the union `pattern`. The results combine as the
// members of a union do. Denies when the walk doesn't visit every type. `*w`
// says how it ended. If `denied` is not NULL, it points to NULL, and it gets a
// copy of the first alternative that gives the result, when that is a denial.
static matchtype_t match_union_alternatives(ast_t* operand, ast_t* pattern,
  ast_t** denied, walk_t* w, pass_opt_t* opt)
{
  size_t budget = MAX_CHECK_STEPS;
  split_match_t m = {operand, pattern, denied, MATCHTYPE_REJECT, opt,
    MAX_CHECK_STEPS};
  *w = walk_alternatives(operand, false, &budget, &m);

  return ((*w == WALK_LIMIT) || (*w == WALK_FAILED)) ?
    MATCHTYPE_DENY_CAP : m.result;
}

// A result of match_kept. The operand is a copy, compared with
// type_same_tree. A pattern in the tree of the outermost match's pattern is
// compared as that node, because that tree can be large and each alternative
// of a split operand is matched against it. Any other pattern is a copy,
// compared with type_same_tree. A key for a lookup holds the call's own nodes
// in place of the copies.
typedef struct union_memo_entry_t
{
  ast_t* operand;
  ast_t* pattern_node;
  ast_t* pattern_copy;
  size_t hash;
  int mode;
  isect_pattern_t in_isect;
  matchtype_t result;
  bool steps_ended; // See try_steps_ended.
  match_indet_t indet;
} union_memo_entry_t;

static size_t union_memo_hash(union_memo_entry_t* e)
{
  return e->hash;
}

static bool union_memo_cmp(union_memo_entry_t* a, union_memo_entry_t* b)
{
  if((a->hash != b->hash) || (a->mode != b->mode) ||
    (a->in_isect != b->in_isect) || (a->pattern_node != b->pattern_node))
    return false;

  if((a->pattern_node == NULL) &&
    !type_same_tree(a->pattern_copy, b->pattern_copy))
    return false;

  return type_same_tree(a->operand, b->operand);
}

static void union_memo_free(union_memo_entry_t* e)
{
  ast_free(e->operand);

  if(e->pattern_copy != NULL)
    ast_free(e->pattern_copy);

  match_indet_clear(&e->indet);
  POOL_FREE(union_memo_entry_t, e);
}

DECLARE_HASHMAP(union_memo, union_memo_t, union_memo_entry_t);
DEFINE_HASHMAP(union_memo, union_memo_t, union_memo_entry_t,
  union_memo_hash, union_memo_cmp, union_memo_free);

// The outermost union-pattern match in progress on this thread, or match with a
// bound (see match_bound_member). Its results are kept until it ends: the
// alternatives of a split operand share most of their elements, and the matcher
// matches those elements against each nested union pattern, at each level of
// the pattern. matchtype_keep_results starts a longer scope, for several
// matches. union_memo_root is the match's pattern, the node that
// matchtype_keep_results made, or NULL when no scope is in progress. union_memo
// holds the recorded results, or NULL before the first is recorded.
static __pony_thread_local ast_t* union_memo_root = NULL;
static __pony_thread_local union_memo_t* union_memo = NULL;

static __pony_thread_local size_t union_match_count = 0;

#ifndef PONY_NDEBUG
static __pony_thread_local bool union_memo_checking = false;
#endif

// Starts a scope for kept results unless one is in progress. Returns
// whether this call started it.
static bool union_memo_begin(ast_t* pattern)
{
  if(union_memo_root != NULL)
    return false;

  union_memo_root = pattern;
  return true;
}

static void union_memo_end(bool owner)
{
  if(!owner)
    return;

  if(union_memo != NULL)
  {
    union_memo_destroy(union_memo);
    POOL_FREE(union_memo_t, union_memo);
    union_memo = NULL;
  }

  union_memo_root = NULL;
}

// Whether `pattern` is in the tree of the scope's root pattern. The code that
// started the scope holds the root until the scope ends, and the matcher
// doesn't change a pattern, so a node of that tree is the same type for the
// whole scope. A node outside it, such as an unfolded alias, can be freed
// during the scope and its memory used for another node.
static bool in_union_memo_root(ast_t* pattern)
{
  for(ast_t* p = pattern; p != NULL; p = ast_parent(p))
  {
    if(p == union_memo_root)
      return true;
  }

  return false;
}

ast_t* matchtype_keep_results(ast_t* at)
{
  // The root is in no pattern, so every pattern is compared by structure.
  ast_t* root = ast_from(at, TK_NONE);

  if(union_memo_begin(root))
    return root;

  ast_free(root);
  return NULL;
}

void matchtype_drop_results(ast_t* root)
{
  if(root == NULL)
    return;

  pony_assert(union_memo_root == root);
  union_memo_end(true);
  ast_free(root);
}

// What match_union_pattern found, for the error report.
typedef struct union_denial_t
{
  // A copy of the first alternative of the operand that gives the result, when
  // the operand was split and that result is a denial. NULL otherwise.
  ast_t* alternative;
  // Whether the split stopped at its limit.
  bool limited;
} union_denial_t;

static matchtype_t match_union_pattern_impl(ast_t* operand, ast_t* pattern,
  union_denial_t* denial, pass_opt_t* opt);

static matchtype_t match_union_quiet(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  return match_union_pattern_impl(operand, pattern, NULL, opt);
}

typedef matchtype_t (*match_fn)(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt);

// The result of `fn` for `operand` and `pattern`, kept until the scope in
// progress ends.
static matchtype_t match_kept(ast_t* operand, ast_t* pattern, match_fn fn,
  pass_opt_t* opt)
{
  pony_assert(union_memo_root != NULL);

  // A temporary witness type parameter is freed when its split ends, and a
  // later one can reuse its address. A key that names one can then match a
  // different type, so don't record it.
  if(type_mentions_temp_typeparam(operand) ||
    type_mentions_temp_typeparam(pattern))
    return fn(operand, pattern, opt);

  bool in_root = in_union_memo_root(pattern);

  // A recorded result must be what `fn` would compute again. The key holds each
  // input that can differ between two calls in one scope: the operand, the
  // pattern, match_mode and isect_pattern_operand. Other state that the
  // computation reads, such as opt->check.frame and the work limit that a test
  // sets for could_overlap, is the same for the whole scope. A new input that
  // can change within a scope belongs in match_mode or in the key. The one
  // exception is how much try_steps and bound_choices have left: steps_ended
  // marks a result that this limited.
  union_memo_entry_t key;
  key.operand = operand;
  key.pattern_node = in_root ? pattern : NULL;
  key.pattern_copy = in_root ? NULL : pattern;
  key.mode = match_mode;
  key.in_isect = isect_pattern_state(operand);
  key.hash = (type_tree_hash(operand) * 31) +
    (in_root ? ponyint_hash_ptr(pattern) : type_tree_hash(pattern)) +
    (size_t)key.mode;

  union_memo_entry_t* e = NULL;

  if(union_memo != NULL)
  {
    size_t index = HASHMAP_UNKNOWN;
    e = union_memo_get(union_memo, &key, &index);
  }

  if(e != NULL)
  {
    matchtype_t recorded = e->result;

#ifndef PONY_NDEBUG
    // Compute the result again to find an input missing from the key. A result
    // that a limit changed can differ, because each reused result saves
    // steps. It isn't checked. Results for nested patterns are reused
    // inside this computation without a check, so each check costs about one
    // computation. It finds a missing input only where the input changes this
    // call's result outside its nested patterns. Its matches don't add to
    // union_match_count.
    if(!union_memo_checking && !e->steps_ended)
    {
      size_t count = union_match_count;
      size_t steps = MAX_CHECK_STEPS;
      size_t* outer_steps = try_steps;
      size_t choices = MAX_BOUND_CHOICES;
      size_t* outer_choices = bound_choices;
      bool outer_ended = try_steps_ended;
      try_steps = (outer_steps != NULL) ? &steps : NULL;
      bound_choices = (outer_choices != NULL) ? &choices : NULL;
      union_memo_checking = true;
      indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
      matchtype_t fresh = fn(operand, pattern, opt);
      match_indet_t indet;
      indet_scope_end(scope, &indet);
      union_memo_checking = false;
      try_steps = outer_steps;
      bound_choices = outer_choices;
      try_steps_ended = outer_ended;
      union_match_count = count;
      pony_assert(fresh == recorded);
      pony_assert(indet.set == e->indet.set);
      match_indet_clear(&indet);
    }
#endif

    // The result rests on the same pair each time.
    if(e->indet.set)
      match_indet_note(e->indet.operand, e->indet.pattern);

    try_steps_ended = try_steps_ended || e->steps_ended;
    return recorded;
  }

  bool outer_ended = try_steps_ended;
  try_steps_ended = false;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = fn(operand, pattern, opt);
  match_indet_t indet;
  indet_scope_end(scope, &indet);
  bool ended = try_steps_ended;
  try_steps_ended = outer_ended || ended;

  if(indet.set)
    match_indet_note(indet.operand, indet.pattern);

  if(union_memo == NULL)
  {
    union_memo = POOL_ALLOC(union_memo_t);
    union_memo_init(union_memo, 8);
  }

  e = POOL_ALLOC(union_memo_entry_t);
  e->operand = ast_dup(operand);
  e->pattern_node = key.pattern_node;
  e->pattern_copy = in_root ? NULL : ast_dup(pattern);
  e->hash = key.hash;
  e->mode = key.mode;
  e->in_isect = key.in_isect;
  e->result = ok;
  e->steps_ended = ended;
  e->indet = indet;
  union_memo_put(union_memo, e);
  return ok;
}

// Matches `operand` against the union `pattern`. A member can cover another
// for some types the operand can have and not for others, so when a member is
// denied for the whole operand, each of those types is matched on its own.
// `denial` can be NULL.
static matchtype_t match_union_pattern(ast_t* operand, ast_t* pattern,
  union_denial_t* denial, pass_opt_t* opt)
{
  bool owner = union_memo_begin(pattern);

  // Within a scope, only the match that starts it uses the root pattern, so a
  // result for that pattern would never be reused. The error report needs the
  // denial, which isn't recorded.
  if((pattern == union_memo_root) || (denial != NULL))
  {
    matchtype_t ok = match_union_pattern_impl(operand, pattern, denial, opt);
    union_memo_end(owner);
    return ok;
  }

  // A scope starts with its root pattern, so this call doesn't end it.
  pony_assert(!owner);
  return match_kept(operand, pattern, match_union_quiet, opt);
}

size_t matchtype_union_match_count(void)
{
  return union_match_count;
}

static matchtype_t match_union_pattern_impl(ast_t* operand, ast_t* pattern,
  union_denial_t* denial, pass_opt_t* opt)
{
  union_match_count++;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = match_union_members(operand, pattern, opt);
  match_indet_t whole;
  indet_scope_end(scope, &whole);

  walk_t w = WALK_FAILED;

  if((ok == MATCHTYPE_DENY_CAP) && has_alternatives(operand, opt))
  {
    ok = match_union_alternatives(operand, pattern,
      (denial != NULL) ? &denial->alternative : NULL, &w, opt);

    if(denial != NULL)
      denial->limited = w == WALK_LIMIT;
  }

  // A split that visits every alternative replaces the result for the whole
  // operand, and so the pair that it rests on.
  if((w == WALK_LIMIT) || (w == WALK_FAILED))
    match_indet_move(&match_indet, &whole);
  else
    match_indet_clear(&whole);

  return ok;
}

static ast_t* unfold_or_open_arrow(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* next = viewpoint_unfold_spine_aliases(arrow, opt);

  if((next == NULL) && viewpoint_can_open(arrow))
  {
    next = viewpoint_open(arrow, opt);

    if((next != NULL) && type_same_tree(next, arrow))
    {
      ast_free_unattached(next);
      next = NULL;
    }
  }

  return next;
}

static bool find_open_arrow_walk(ast_t* type, ast_t* a, ast_t* b,
  ast_t** r_a, ast_t** r_b, alias_memo_t** visited, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
    {
      if(viewpoint_reifyarrow_left_pair(type, a, b, r_a, r_b, opt))
        return true;

      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      alias_memo_add(visited, type, NULL);
      ast_t* next = unfold_or_open_arrow(type, opt);

      if(next != NULL)
      {
        bool r = find_open_arrow_walk(next, a, b, r_a, r_b, visited, opt);
        ast_free_unattached(next);
        return r;
      }

      return false;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(find_open_arrow_walk(child, a, b, r_a, r_b, visited, opt))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      alias_memo_add(visited, type, NULL);
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = find_open_arrow_walk(unfolded, a, b, r_a, r_b, visited, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    default:
      return false;
  }
}

static bool reify_open_arrow_in_pair(ast_t* operand, ast_t* pattern,
  ast_t** r_operand, ast_t** r_pattern, pass_opt_t* opt)
{
  alias_memo_t* visited = NULL;
  bool found = find_open_arrow_walk(operand, operand, pattern, r_operand,
    r_pattern, &visited, opt);

  if(!found)
    found = find_open_arrow_walk(pattern, operand, pattern, r_operand,
      r_pattern, &visited, opt);

  alias_memo_free(visited);
  return found;
}

// Whether `operand` is a type parameter whose values all have the type
// `pattern`. With [A, B: A], each B is an A. The match of the bounds can't show
// that: it compares each capability of a B with each one of an A.
//
// It isn't so when `pattern` is only in the constraint of the type parameter
// that is matched. With [A, B: A, C: A], each B is an A, but it can be another
// type than C.
static bool typeparam_always_fits(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  return (ast_id(operand) == TK_TYPEPARAMREF) && !in_mode(MODE_PARAM_PART) &&
    is_subtype(operand, pattern, NULL, opt);
}

static matchtype_t is_x_match_union(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(typeparam_always_fits(operand, pattern, opt))
    return MATCHTYPE_ACCEPT;

  // Split top-level arrow operands before `match_union_pattern` so each
  // instantiation is checked against the whole union; nested and pattern-side
  // arrows wait until a denial below so `union_memo` stays scoped to one pair.
  if(ast_id(operand) == TK_ARROW)
  {
    matchtype_t ok;

    if(match_reify_arrow(operand, pattern, true, &ok, errorf, report_reject,
      opt))
      return ok;
  } else if(ast_id(operand) == TK_TYPEALIASREF) {
    ast_t* unfolded = typealias_unfold(operand);

    if((unfolded != NULL) && (ast_id(unfolded) == TK_ARROW))
    {
      matchtype_t ok;
      bool handled = match_reify_arrow(unfolded, pattern, true, &ok, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);

      if(handled)
        return ok;
    } else {
      ast_free_unattached(unfolded);
    }
  }

  // The error report below matches the members again, in the same scope, so
  // it reuses the results of this match.
  bool owner = union_memo_begin(pattern);
  ast_t* outer_operand = isect_pattern_operand;
  isect_pattern_operand = NULL;
  union_denial_t denial = {NULL, false};
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = match_union_pattern(operand, pattern,
    (errorf != NULL) ? &denial : NULL, opt);
  match_indet_t unsplit;
  indet_scope_end(scope, &unsplit);

  if(ok == MATCHTYPE_DENY_CAP)
  {
    ast_t* r_operand = NULL;
    ast_t* r_pattern = NULL;

    if(reify_open_arrow_in_pair(operand, pattern, &r_operand, &r_pattern, opt))
    {
      match_indet_clear(&unsplit);

      ast_free_unattached(denial.alternative);

      isect_pattern_operand = outer_operand;
      union_memo_end(owner);
      ok = eval_reified_pair(r_operand, r_pattern, errorf, report_reject, opt);
      viewpoint_reify_free(r_operand, r_pattern);
      return ok;
    }
  }

  match_indet_move(&match_indet, &unsplit);

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if(ok == MATCHTYPE_DENY_CAP)
      report_reject = false;

    // When the split found a denied alternative, report the members that fail
    // for that alternative, not for the whole operand.
    ast_t* blamed = (denial.alternative != NULL) ? denial.alternative :
      operand;
    matchtype_t ignored;

    if((ast_id(blamed) != TK_ARROW) ||
      !match_reify_arrow(blamed, pattern, true, &ignored, errorf,
        report_reject, opt))
    {
      union_match_t u;
      union_match_init(&u, blamed, pattern, opt);
      member_t* m = u.written.members;

      for(ast_t* child = ast_child(pattern);
        child != NULL;
        child = ast_sibling(child), m++)
      {
        bool stopped = false;
        ast_t* failed = child;
        match_indet_t ignored_pair = {false, NULL, NULL};
        bool passes = (member_match(&u.written, m, child) ==
          MATCHTYPE_DENY_CAP) &&
          denied_member_passes(&u, m, child, &stopped, &ignored_pair, &failed);
        match_indet_clear(&ignored_pair);

        if(!passes)
        {
          is_x_match_x(blamed, failed, errorf, report_reject, opt);

          if(stopped)
          {
            ast_error_frame(errorf, child,
              "the check of whether another member of the pattern covers this "
              "one stopped before it decided");
            matchtype_note_stopped(errorf, child, STOPPED_MATCH, NULL, NULL,
              opt);
          }
        }
      }

      union_match_clear(&u);
    }

    if(denial.limited)
    {
      ast_error_frame(errorf, pattern,
        "the check of each combination of types that %s stands for stopped at "
        "its limit, which counts combinations, type aliases and type "
        "parameters. To compile this, use fewer of them, or match the elements "
        "of a tuple one by one",
        ast_print_type(operand, opt->strtab));
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      note_denied(errorf, operand, pattern, opt);
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "%s cannot match any element of %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab));
    }
  }

  ast_free_unattached(denial.alternative);
  isect_pattern_operand = outer_operand;
  union_memo_end(owner);
  return ok;
}

static ast_t* expand_upper_step(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF: return typeparam_upper(type, opt);
    case TK_TYPEALIASREF: return typealias_unfold(type);
    case TK_ARROW: return viewpoint_upper(type, opt);
    default: pony_assert(0); return NULL;
  }
}

static bool operand_reaches_union_walk(ast_t* type, bool in_isect,
  alias_memo_t** visited, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return true;

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); in_isect && (child != NULL);
        child = ast_sibling(child))
      {
        if(operand_reaches_union_walk(child, true, visited, opt))
          return true;
      }

      return false;

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    case TK_ARROW:
    {
      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      alias_memo_add(visited, type, NULL);
      ast_t* next = expand_upper_step(type, opt);

      if(next == NULL)
        return false;

      bool r = operand_reaches_union_walk(next, in_isect, visited, opt);
      ast_free_unattached(next);
      return r;
    }

    default:
      return false;
  }
}

static bool operand_reaches_union(ast_t* type, pass_opt_t* opt)
{
  alias_memo_t* visited = NULL;
  bool r = operand_reaches_union_walk(type, false, &visited, opt);
  alias_memo_free(visited);
  return r;
}

// As operand_reaches_union, but also looks at the members of intersections.
static bool operand_holds_union(ast_t* type, pass_opt_t* opt)
{
  alias_memo_t* visited = NULL;
  bool r = operand_reaches_union_walk(type, true, &visited, opt);
  alias_memo_free(visited);
  return r;
}

// Whether `type` reaches the type parameter with root `root` through top-level
// type parameters, type aliases, viewpoints, unions, or intersections (not
// inside nominal type arguments or tuples).
static bool type_reaches_typeparam_root_walk(ast_t* type, ast_t* root,
  alias_memo_t** visited, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return type_reaches_typeparam_root_walk(ast_childidx(type, 1), root,
        visited, opt);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      if((ast_id(type) == TK_TYPEPARAMREF) &&
        (typeparam_root((ast_t*)ast_data(type)) == root))
        return true;

      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      alias_memo_add(visited, type, NULL);
      ast_t* next = expand_upper_step(type, opt);

      if(next == NULL)
        return false;

      bool r = type_reaches_typeparam_root_walk(next, root, visited, opt);
      ast_free_unattached(next);
      return r;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_reaches_typeparam_root_walk(child, root, visited, opt))
          return true;
      }
      return false;

    default:
      return false;
  }
}

static bool type_reaches_typeparam_root(ast_t* type, ast_t* root,
  pass_opt_t* opt)
{
  alias_memo_t* visited = NULL;
  bool r = type_reaches_typeparam_root_walk(type, root, &visited, opt);
  alias_memo_free(visited);
  return r;
}

// Excludes TK_UNIONTYPE so a TK_TYPEPARAMREF with a union upper bound stays
// intact and goes through is_x_match_typeparam (without union-member covering),
// unlike a TK_TYPEALIASREF which unfolds directly to TK_UNIONTYPE.
static bool is_unpackable_upper(ast_t* upper)
{
  switch(ast_id(upper))
  {
    case TK_ISECTTYPE:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
      return true;

    default:
      return false;
  }
}

static void collect_isect_for_typeparam(ast_t* root, ast_t* node,
  ast_t* self_members, ast_t* other_members, alias_memo_t** visited,
  pass_opt_t* opt)
{
  switch(ast_id(node))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
      {
        collect_isect_for_typeparam(root, child, self_members, other_members,
          visited, opt);
      }
      return;

    case TK_ARROW:
    {
      const void* known;

      if(alias_memo_get(*visited, node, &known))
        return;

      if(!type_reaches_typeparam_root(node, root, opt))
      {
        ast_append(other_members, ast_dup(node));
        return;
      }

      alias_memo_add(visited, node, NULL);
      ast_t* next = unfold_or_open_arrow(node, opt);

      if(next != NULL)
      {
        collect_isect_for_typeparam(root, next, self_members, other_members,
          visited, opt);
        ast_free_unattached(next);
      } else {
        ast_append(self_members, ast_dup(node));
      }
      return;
    }

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      if((ast_id(node) == TK_TYPEPARAMREF) &&
        (typeparam_root((ast_t*)ast_data(node)) == root))
      {
        ast_append(self_members, ast_dup(node));
        return;
      }

      const void* known;

      if(alias_memo_get(*visited, node, &known))
        return;

      if(!type_reaches_typeparam_root(node, root, opt))
      {
        ast_append(other_members, ast_dup(node));
        return;
      }

      alias_memo_add(visited, node, NULL);
      ast_t* next = expand_upper_step(node, opt);

      if(next == NULL)
      {
        ast_append(other_members, ast_dup(node));
        return;
      }

      if((ast_id(node) == TK_TYPEALIASREF) || is_unpackable_upper(next))
      {
        collect_isect_for_typeparam(root, next, self_members, other_members,
          visited, opt);
      } else {
        ast_append(self_members, ast_dup(node));
      }

      ast_free_unattached(next);
      return;
    }

    case TK_UNIONTYPE:
      if(type_reaches_typeparam_root(node, root, opt))
        ast_append(self_members, ast_dup(node));
      else
        ast_append(other_members, ast_dup(node));
      return;

    default:
      ast_append(other_members, ast_dup(node));
      return;
  }
}

static void report_isect_pattern_children(ast_t* operand, ast_t* members,
  matchtype_t ok, errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  for(ast_t* child = ast_child(members);
    child != NULL;
    child = ast_sibling(child))
  {
    if(!is_repeated_member(child) && (match_quiet(operand, child, opt) == ok))
      is_x_match_x(operand, child, errorf, report_reject, opt);
  }
}

static void note_isect_pattern_error(ast_t* operand, ast_t* pattern,
  matchtype_t ok, errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ok == MATCHTYPE_DENY_CAP)
  {
    note_denied(errorf, operand, pattern, opt);
  } else if(report_reject) {
    ast_error_frame(errorf, pattern, "%s cannot match every element of %s",
      ast_print_type(operand, opt->strtab),
      ast_print_type(pattern, opt->strtab));
  }
}

// Appends the members of the intersection `type` to `members`, each type once.
// Expands type parameters, type aliases and views, each of them once: a chain
// of constraints that each name the one before twice has few members, but many
// paths to them. A union is a member.
static void collect_isect_members(ast_t* type, ast_t* members,
  alias_memo_t** visited, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        collect_isect_members(child, members, visited, opt);
      return;

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    case TK_ARROW:
    {
      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return;

      alias_memo_add(visited, type, NULL);
      ast_t* next = expand_upper_step(type, opt);

      if(next == NULL)
        break;

      collect_isect_members(next, members, visited, opt);
      ast_free_unattached(next);
      return;
    }

    default: {}
  }

  append_new_type(members, type);
}

static ast_t* isect_members(ast_t* type, pass_opt_t* opt)
{
  ast_t* members = ast_from(type, TK_ISECTTYPE);
  alias_memo_t* visited = NULL;
  collect_isect_members(type, members, &visited, opt);
  alias_memo_free(visited);
  return members;
}

// Whether a member of `types` other than `except` rejects `operand`. A
// rejection that rests on a check that stopped before it decided doesn't count.
static bool a_member_rejects(ast_t* operand, ast_t* types, ast_t* except,
  pass_opt_t* opt)
{
  for(ast_t* child = ast_child(types); child != NULL;
    child = ast_sibling(child))
  {
    if(child == except)
      continue;

    match_indet_t indet;
    matchtype_t r = match_with_indet(operand, child, &indet, opt);
    bool decided = !indet.set;
    match_indet_clear(&indet);

    if((r == MATCHTYPE_REJECT) && decided)
      return true;
  }

  return false;
}

typedef struct choices_t
{
  ast_t* pattern;
  ast_t* pattern_members;
  bool denied;    // Whether the operand as a whole is denied.
  bool accepts;   // Whether `pattern` accepts a choice.
  size_t budget;  // The choices left to try.
  pass_opt_t* opt;
} choices_t;

// If a member of `members` has one capability, gives it to each member with a
// capability set that contains it. All members describe one value, so in
// (AB ref & T #any) the T is a ref.
static void share_one_cap(ast_t* members)
{
  capset_t one = 0;
  token_id one_cap = TK_NONE;

  for(ast_t* child = ast_child(members); child != NULL;
    child = ast_sibling(child))
  {
    if(ast_id(child) != TK_NOMINAL)
      continue;

    token_id cap = ast_id(ast_childidx(child, 3));
    capset_t set = capset_of(cap, TK_NONE);

    if((set & (set - 1)) == 0)
    {
      one = set;
      one_cap = cap;
      break;
    }
  }

  if(one == 0)
    return;

  for(ast_t* child = ast_child(members); child != NULL;
    child = ast_sibling(child))
  {
    if(ast_id(child) != TK_NOMINAL)
      continue;

    ast_t* cap = ast_childidx(child, 3);

    if((capset_of(ast_id(cap), TK_NONE) & one) != 0)
      ast_setid(cap, one_cap);
  }
}

// Goes through the choices from the unions in `members`: chooses a member of
// the first union, and goes on with the other unions unless the choice is ruled
// out. A type of the choice rules it out if it rejects a type in the pattern,
// or another type that the value must have. Returns whether each choice is
// ruled out or, when the operand is denied, accepted. Both lists of members are
// from isect_members.
static bool every_choice_settled(ast_t* members, choices_t* c)
{
  ast_t* choices = first_union(members);

  if(choices == NULL)
  {
    if(!c->denied)
      return false;

    share_one_cap(members);
    match_indet_t indet;
    matchtype_t r = match_with_indet(members, c->pattern, &indet, c->opt);
    bool decided = !indet.set;
    match_indet_clear(&indet);

    if((r != MATCHTYPE_ACCEPT) || !decided)
      return false;

    c->accepts = true;
    return true;
  }

  for(ast_t* choice = ast_child(choices); choice != NULL;
    choice = ast_sibling(choice))
  {
    if(c->budget == 0)
      return false;

    c->budget--;
    ast_t* chosen = isect_members(choice, c->opt);
    bool settled = false;

    for(ast_t* type = ast_child(chosen); (type != NULL) && !settled;
      type = ast_sibling(type))
    {
      settled = a_member_rejects(type, c->pattern_members, NULL, c->opt) ||
        a_member_rejects(type, members, choices, c->opt) ||
        a_member_rejects(type, chosen, type, c->opt);
    }

    if(!settled)
    {
      for(ast_t* child = ast_child(members); child != NULL;
        child = ast_sibling(child))
      {
        if(child != choices)
          ast_append(chosen, child);
      }

      settled = every_choice_settled(chosen, c);
    }

    ast_free_unattached(chosen);

    if(!settled)
      return false;
  }

  return true;
}

// The result of a match of `operand`, an intersection that can hold unions,
// against `pattern`. `ok` is the result from each member on its own, which
// isn't a rejection. With X: (A ref | B val), a value of (X & T #any) is an A
// or a B.
// - If one member of an intersection pattern rejects only A and another only B,
//   no value matches both.
// - A T val can match a pattern that needs a ref, so the T is denied. That
//   doesn't matter if B can't match, because an A is always a ref.
static matchtype_t match_isect_choices(ast_t* operand, ast_t* pattern,
  matchtype_t ok, pass_opt_t* opt)
{
  if(!operand_holds_union(operand, opt))
    return ok;

  ast_t* members = isect_members(operand, opt);
  choices_t c = {pattern, isect_members(pattern, opt),
    ok == MATCHTYPE_DENY_CAP, false, MAX_CHECK_STEPS, opt};

  if(every_choice_settled(members, &c))
    ok = c.accepts ? MATCHTYPE_ACCEPT : MATCHTYPE_REJECT;

  ast_free_unattached(members);
  ast_free_unattached(c.pattern_members);
  return ok;
}

static matchtype_t match_isect_pattern(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  ast_t* outer_operand = isect_pattern_operand;
  isect_pattern_operand = operand;
  match_indet_t indet;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = match_isect(operand, pattern, false, opt);
  indet_scope_end(scope, &indet);
  isect_pattern_operand = outer_operand;

  matchtype_t each = ok;

  if((ok != MATCHTYPE_REJECT) && (operand != outer_operand))
    ok = match_isect_choices(operand, pattern, ok, opt);

  if(ok != each)
    match_indet_clear(&indet);
  else
    match_indet_move(&match_indet, &indet);

  if((ok == MATCHTYPE_REJECT) && (each != MATCHTYPE_REJECT))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "no type that %s can have matches every element of %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  if(ok == MATCHTYPE_ACCEPT)
    return ok;

  if((errorf != NULL) && ((ok == MATCHTYPE_DENY_CAP) || report_reject))
  {
    if(ok == MATCHTYPE_DENY_CAP)
      report_reject = false;

    report_isect_pattern_children(operand, pattern, ok, errorf, report_reject,
      opt);
    note_isect_pattern_error(operand, pattern, ok, errorf, report_reject, opt);
  }

  return ok;
}

// Matches pattern members that reach `tp_operand`'s type parameter against
// `orig_operand`, preserving its type-parameter or arrow identity. Matches the
// remaining members together against `operand_upper` so a union constraint
// splits before the intersection.
static matchtype_t is_typeparam_match_isect(ast_t* orig_operand,
  ast_t* tp_operand, ast_t* operand_upper, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  ast_t* root = typeparam_root((ast_t*)ast_data(tp_operand));
  ast_t* self_members = ast_from(pattern, TK_ISECTTYPE);
  ast_t* other_members = ast_from(pattern, TK_ISECTTYPE);
  alias_memo_t* visited = NULL;

  collect_isect_for_typeparam(root, pattern, self_members, other_members,
    &visited, opt);
  alias_memo_free(visited);

  if(ast_child(self_members) == NULL)
  {
    ast_free_unattached(self_members);
    ast_free_unattached(other_members);
    return is_x_match_x(operand_upper, pattern, errorf, report_reject, opt);
  }

  if(ast_childcount(other_members) <= 1)
  {
    ast_free_unattached(self_members);
    ast_free_unattached(other_members);
    return match_isect_pattern(orig_operand, pattern, errorf, report_reject,
      opt);
  }

  isect_acc_t acc = isect_acc_init();

  match_indet_t self_indet;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t self_ok = match_isect(orig_operand, self_members, false, opt);
  indet_scope_end(scope, &self_indet);
  isect_acc_add(&acc, self_ok, &self_indet, false);

  bool other_checked = !acc.settled;
  matchtype_t other_ok = MATCHTYPE_ACCEPT;

  if(other_checked)
  {
    match_indet_t other_indet;
    scope = indet_scope_begin(in_mode(MODE_RECORD));
    other_ok = is_x_match_x(operand_upper, other_members, NULL, false, opt);
    indet_scope_end(scope, &other_indet);
    isect_acc_add(&acc, other_ok, &other_indet, false);
  }

  matchtype_t ok = isect_acc_finish(&acc);

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL) &&
    ((ok == MATCHTYPE_DENY_CAP) || report_reject))
  {
    if(ok == MATCHTYPE_DENY_CAP)
      report_reject = false;

    if(self_ok == ok)
    {
      report_isect_pattern_children(orig_operand, self_members, ok, errorf,
        report_reject, opt);
    }

    if(other_checked && (other_ok == ok))
    {
      is_x_match_x(operand_upper, other_members, errorf, report_reject, opt);
    }

    note_isect_pattern_error(orig_operand, pattern, ok, errorf, report_reject,
      opt);
  }

  ast_free_unattached(self_members);
  ast_free_unattached(other_members);
  return ok;
}

// Matches the arrow `operand` against the intersection `pattern`, but not for
// each type argument. `upper` is the upper bound of `operand`, or NULL if it
// has none.
static matchtype_t is_arrow_whole_match_isect(ast_t* operand, ast_t* upper,
  ast_t* pattern, errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if((upper == NULL) || !operand_reaches_union(upper, opt))
    return match_isect_pattern(operand, pattern, errorf, report_reject, opt);

  if(ast_id(upper) != TK_TYPEPARAMREF)
    return is_x_match_x(upper, pattern, errorf, report_reject, opt);

  ast_t* param_upper = typeparam_upper(upper, opt);
  pony_assert(param_upper != NULL);
  matchtype_t ok = is_typeparam_match_isect(operand, upper, param_upper,
    pattern, errorf, report_reject, opt);
  ast_free_unattached(param_upper);
  return ok;
}

static matchtype_t is_x_match_isect(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
      return is_union_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEPARAMREF:
    {
      ast_t* upper = typeparam_upper(operand, opt);

      if((upper == NULL) || !operand_reaches_union(upper, opt))
      {
        if(upper != NULL)
          ast_free_unattached(upper);

        break;
      }

      matchtype_t ok = is_typeparam_match_isect(operand, operand, upper,
        pattern, errorf, report_reject, opt);
      ast_free_unattached(upper);
      return ok;
    }

    case TK_ARROW:
    {
      matchtype_t ok;

      if(match_reify_arrow(operand, pattern, true, &ok, errorf, report_reject,
        opt))
        return ok;

      ast_t* upper = viewpoint_full_upper(operand, opt);
      ok = is_arrow_whole_match_isect(operand, upper, pattern, NULL, false,
        opt);

      if(ok == MATCHTYPE_DENY_CAP)
      {
        int saved = mode_enter(MODE_VIEWPOINT);

        if(accepts_each_instance(operand, pattern, true, opt))
          ok = MATCHTYPE_ACCEPT;

        match_mode = saved;
      }

      if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
        is_arrow_whole_match_isect(operand, upper, pattern, errorf,
          report_reject, opt);

      ast_free_unattached(upper);
      return ok;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);

      if(unfolded == NULL)
        return MATCHTYPE_REJECT;

      matchtype_t ok = is_x_match_isect(unfolded, pattern, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
      return MATCHTYPE_REJECT;

    // Keep an intersection operand whole so pattern members split first: in
    // MODE_EXTRACTABLE different operand members can match different pattern
    // members.
    case TK_ISECTTYPE:
    case TK_NOMINAL:
    case TK_TUPLETYPE:
      break;

    default:
      pony_assert(0);
      return MATCHTYPE_DENY_CAP;
  }

  return match_isect_pattern(operand, pattern, errorf, report_reject, opt);
}

static matchtype_t is_tuple_match_tuple(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // Must be a pairwise match.
  if(ast_childcount(operand) != ast_childcount(pattern))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: they have a different number of elements",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  ast_t* operand_child = ast_child(operand);
  ast_t* pattern_child = ast_child(pattern);
  matchtype_t ok = MATCHTYPE_ACCEPT;

  while(operand_child != NULL)
  {
    switch(is_x_match_x(operand_child, pattern_child, NULL, false, opt))
    {
      case MATCHTYPE_ACCEPT:
        break;

      case MATCHTYPE_REJECT:
        ok = MATCHTYPE_REJECT;
        break;

      case MATCHTYPE_DENY_CAP:
        ok = MATCHTYPE_DENY_CAP;
        break;

      case MATCHTYPE_DENY_EPH:
        pony_assert(0);
        break;
    }

    if(ok != MATCHTYPE_ACCEPT)
      break;

    operand_child = ast_sibling(operand_child);
    pattern_child = ast_sibling(pattern_child);
  }

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if(ok == MATCHTYPE_DENY_CAP)
      report_reject = false;

    operand_child = ast_child(operand);
    pattern_child = ast_child(pattern);

    while(operand_child != NULL)
    {
      is_x_match_x(operand_child, pattern_child, errorf, report_reject, opt);

      operand_child = ast_sibling(operand_child);
      pattern_child = ast_sibling(pattern_child);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      note_denied(errorf, operand, pattern, opt);
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "%s cannot pairwise match %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return ok;
}

// Capabilities that a leaf type can have, after resolving `!` and stripping
// `^`. Returns false if they can't be listed.
static bool leaf_caps(ast_t* type, token_id* caps, int* count, pass_opt_t* opt)
{
  token_id ephs[CAP_SPLIT_MAX];
  *count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, count, opt))
    return false;

  for(int i = 0; i < *count; i++)
    cap_aliasing(&caps[i], &ephs[i]);

  return true;
}

// The type parameters that has_one_type_bound is in the constraints of.
typedef struct bound_walk_t
{
  ast_t* def;
  struct bound_walk_t* prev;
} bound_walk_t;

// Whether a type parameter in the constraint `bound` makes it allow only one
// concrete type. In a branch with `T <: U`, T has the capability of U, because
// a type argument needs the same capability as its constraint. So T is only one
// type if U is. A class says less: (C ref | C val) meets `T <: C #read`.
static bool has_one_type_bound(ast_t* bound, bound_walk_t* prev)
{
  switch(ast_id(bound))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
      {
        if(has_one_type_bound(child, prev))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(bound);

      if(unfolded == NULL)
        return false;

      bool ok = has_one_type_bound(unfolded, prev);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TYPEPARAMREF:
    {
      if(is_one_type(bound))
        return true;

      ast_t* def = (ast_t*)ast_data(bound);

      for(bound_walk_t* w = prev; w != NULL; w = w->prev)
      {
        if(w->def == def)
          return false;
      }

      bound_walk_t walk = {def, prev};
      return has_one_type_bound(ast_childidx(def, 1), &walk);
    }

    default:
      return false;
  }
}

// The first type parameter in `type` that can have more than one capability,
// but can only be one concrete type, or NULL.
static ast_t* find_cap_set_typeparam(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      switch(type_start_cap(type))
      {
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
        case TK_CAP_SEND_STAR:
        case TK_CAP_ANY_STAR:
          return has_one_type_bound(type, NULL) ? type : NULL;

        default:
          return NULL;
      }
    }

    case TK_NOMINAL:
      // Type arguments don't change the nominal's own capability.
      return NULL;

    default:
      break;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = find_cap_set_typeparam(child);

    if(found != NULL)
      return found;
  }

  return NULL;
}

static ast_t* find_dispatch_this(ast_t* type)
{
  if(type == NULL)
    return NULL;

  if(ast_is_dispatch_this(type))
    return type;

  if(ast_id(type) == TK_NOMINAL)
    return NULL;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = find_dispatch_this(child);

    if(found != NULL)
      return found;
  }

  return NULL;
}

// `pair` is the two-element tuple type (a, b). A type parameter that can be a
// union can have a different capability in each: with a (C ref | C val) for T,
// one value of T can be a C ref and another one a C val.
static bool pair_alias_compat(ast_t* pair, pass_opt_t* opt)
{
  ast_t* typeparam = find_cap_set_typeparam(pair);
  ast_t* split = NULL;

  if(typeparam != NULL)
    viewpoint_reifytypeparam_pair(pair, NULL, typeparam, NULL, &split, NULL,
      opt);
  else if(type_contains_thistype(pair))
    split = viewpoint_reifythis(pair, opt);
  else
  {
    ast_t* dispatch_this = find_dispatch_this(pair);

    if(dispatch_this != NULL)
      split = viewpoint_reifydispatch(pair, dispatch_this, opt);
  }

  if(split != NULL)
  {
    bool ok = true;

    for(ast_t* inst = ast_child(split); ok && (inst != NULL);
      inst = ast_sibling(inst))
      ok = pair_alias_compat(inst, opt);

    viewpoint_reify_free(split, NULL);
    return ok;
  }

  token_id a_caps[CAP_SPLIT_MAX];
  token_id b_caps[CAP_SPLIT_MAX];
  int a_count;
  int b_count;

  // A capability that can't be listed is treated as incompatible.
  if(!leaf_caps(ast_child(pair), a_caps, &a_count, opt) ||
    !leaf_caps(ast_childidx(pair, 1), b_caps, &b_count, opt))
    return false;

  for(int i = 0; i < a_count; i++)
  {
    for(int j = 0; j < b_count; j++)
    {
      if(!is_cap_alias_compat_cap(a_caps[i], b_caps[j]))
        return false;
    }
  }

  return true;
}

bool is_alias_compat_type(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  // Copies, so that a type with no parent isn't adopted and freed here.
  ast_t* pair = ast_from(a, TK_TUPLETYPE);
  ast_append(pair, ast_dup(a));
  ast_append(pair, ast_dup(b));
  bool ok = pair_alias_compat(pair, opt);
  ast_free_unattached(pair);
  return ok;
}

// Whether the capability of `type`, after resolving `!`, can be iso or trn.
static bool cap_can_be_unique(ast_t* type)
{
  token_id cap = type_cap(type);
  token_id eph = type_eph(type);
  cap_aliasing(&cap, &eph);

  return cap_has_iso_or_trn(cap);
}

// Whether every reference that `a` holds can alias every reference that `b`
// holds, when both are taken out of the empty interface `operand`. A tuple
// holds each of its elements, and a union one of its members, so each is
// compared part by part; a union's tuple members are left out when
// is_omitted_tuple_member returns true. An untyped `_` holds nothing. On
// failure, sets `bad_a` and `bad_b` to the first two parts that can't alias.
static bool parts_alias_compat(ast_t* operand, ast_t* a, ast_t* b,
  ast_t** bad_a, ast_t** bad_b, pass_opt_t* opt)
{
  switch(ast_id(a))
  {
    case TK_DONTCARETYPE:
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(a);

      if(unfolded == NULL)
        break;

      bool ok = parts_alias_compat(operand, unfolded, b, bad_a, bad_b, opt);

      // A failing part inside the unfolded copy is freed below, so report
      // the alias instead.
      if(!ok)
        *bad_a = a;

      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    {
      for(ast_t* c = ast_child(a); c != NULL; c = ast_sibling(c))
      {
        if(!is_omitted_tuple_member(operand, a, c, opt) &&
          !parts_alias_compat(operand, c, b, bad_a, bad_b, opt))
          return false;
      }

      return true;
    }

    default:
      break;
  }

  switch(ast_id(b))
  {
    case TK_DONTCARETYPE:
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(b);

      if(unfolded == NULL)
        break;

      bool ok = parts_alias_compat(operand, a, unfolded, bad_a, bad_b, opt);

      if(!ok)
        *bad_b = b;

      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    {
      for(ast_t* c = ast_child(b); c != NULL; c = ast_sibling(c))
      {
        if(!is_omitted_tuple_member(operand, b, c, opt) &&
          !parts_alias_compat(operand, a, c, bad_a, bad_b, opt))
          return false;
      }

      return true;
    }

    default:
      break;
  }

  if(is_alias_compat_type(a, b, opt))
    return true;

  *bad_a = a;
  *bad_b = b;
  return false;
}

// Whether the references that one value of `type` holds at once can alias one
// another: the elements of a tuple, at every nesting depth. A union holds one
// member at a time, so its members aren't compared with each other.
static bool parts_self_compat(ast_t* operand, ast_t* type, ast_t** bad_a,
  ast_t** bad_b, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      for(ast_t* a = ast_child(type); a != NULL; a = ast_sibling(a))
      {
        if(!parts_self_compat(operand, a, bad_a, bad_b, opt))
          return false;

        for(ast_t* b = ast_sibling(a); b != NULL; b = ast_sibling(b))
        {
          if(!parts_alias_compat(operand, a, b, bad_a, bad_b, opt))
            return false;
        }
      }

      return true;

    case TK_UNIONTYPE:
    {
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!is_omitted_tuple_member(operand, type, m, opt) &&
          !parts_self_compat(operand, m, bad_a, bad_b, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool ok = parts_self_compat(operand, unfolded, bad_a, bad_b, opt);

      if(!ok)
      {
        *bad_a = type;
        *bad_b = type;
      }

      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return true;
  }
}

// Two elements of a tuple held as iso or trn can be the same object, so every
// two references that a pattern takes out of the tuple must be able to refer
// to one object.
static bool tuple_leaves_alias_compat(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* bad_a = NULL;
  ast_t* bad_b = NULL;

  if(parts_self_compat(operand, pattern, &bad_a, &bad_b, opt))
    return true;

  if(errorf != NULL)
  {
    ast_error_frame(errorf, pattern,
      "%s can't be matched against %s: two elements of a tuple held as %s can "
      "be the same object, so every %s must be able to refer to the same "
      "object as every %s",
      ast_print_type(operand, opt->strtab),
      ast_print_type(pattern, opt->strtab),
      ast_print_type(operand, opt->strtab),
      ast_print_type(bad_a, opt->strtab), ast_print_type(bad_b, opt->strtab));
  }

  return false;
}

static matchtype_t is_nominal_match_tuple(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(!is_top_type(operand, true, opt))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_t* operand_def = (ast_t*)ast_data(operand);

      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the pattern type is a tuple",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
      ast_error_frame(errorf, operand_def, "this might be possible if the "
        "match type were an empty interface, such as the Any type");
    }

    return MATCHTYPE_REJECT;
  }

  // A capability denial must beat a rejecting element (such as a
  // \nosupertype\ class): in a union operand like (Any box | (Foo ref, NoSup)),
  // returning MATCHTYPE_REJECT would let the tuple member accept the whole
  // match, and codegen evaluates elements left to right — running earlier
  // elements against the top-type member before the rejecting element fails at
  // runtime.
  ast_t* deny_child = NULL;
  ast_t* reject_child = NULL;

  for(ast_t* child = ast_child(pattern); child != NULL;
    child = ast_sibling(child))
  {
    if(is_bare_element_in_cap_set(child, operand, opt))
      continue;

    matchtype_t r = is_x_match_x(operand, child, NULL, false, opt);

    if(r == MATCHTYPE_DENY_CAP)
    {
      if(deny_child == NULL)
        deny_child = child;
    } else if((r == MATCHTYPE_REJECT) && (reject_child == NULL)) {
      reject_child = child;
    }
  }

  if(deny_child != NULL)
  {
    if(errorf != NULL)
    {
      is_x_match_x(operand, deny_child, errorf, false, opt);
      note_denied(errorf, operand, pattern, opt);
    }

    return MATCHTYPE_DENY_CAP;
  }

  // Check pairwise alias compatibility even when an element rejects: earlier
  // elements can still run against a top type that can be iso or trn before the
  // rejecting element fails at runtime. is_extractable skips this check
  // (matchtype.h).
  if(!in_mode(MODE_EXTRACTABLE) && cap_can_be_unique(operand) &&
    !tuple_leaves_alias_compat(operand, pattern, errorf, opt))
    return MATCHTYPE_DENY_CAP;

  if(reject_child != NULL)
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the element %s is not a subtype of %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab),
        ast_print_type(reject_child, opt->strtab),
        ast_print_type(operand, opt->strtab));
      is_x_match_x(operand, reject_child, errorf, true, opt);
    }

    return MATCHTYPE_REJECT;
  }

  return MATCHTYPE_ACCEPT;
}

// Whether each capability that `operand` can have fits each one that `pattern`
// can have.
static bool every_cap_fits(ast_t* operand, ast_t* pattern, pass_opt_t* opt)
{
  token_id o_caps[CAP_SPLIT_MAX];
  token_id o_ephs[CAP_SPLIT_MAX];
  token_id p_caps[CAP_SPLIT_MAX];
  token_id p_ephs[CAP_SPLIT_MAX];
  int o_count = 0;
  int p_count = 0;

  if(!viewpoint_possible_caps(operand, o_caps, o_ephs, &o_count, opt) ||
    !viewpoint_possible_caps(pattern, p_caps, p_ephs, &p_count, opt))
    return false;

  for(int i = 0; i < o_count; i++)
  {
    for(int j = 0; j < p_count; j++)
    {
      if(!is_cap_sub_cap_bound(o_caps[i], o_ephs[i], p_caps[j], p_ephs[j]))
        return false;
    }
  }

  return true;
}

// Whether `operand` is a type parameter that is seen as another capability than
// its type argument has, as in an iso->X.
static bool view_changes_cap(ast_t* operand)
{
  // The upper bound of a viewpoint can start from fewer capabilities than X can
  // have.
  cap_member_t starts[CAP_MEMBERS_MAX];
  int start_count = cap_members(type_start_cap(operand), TK_NONE, starts);
  cap_member_t caps[CAP_MEMBERS_MAX];
  int count = cap_members(TK_CAP_ANY, TK_NONE, caps);
  count = typeparam_keep_permitted_caps(operand, caps, count, false);

  for(int i = 0; i < count; i++)
  {
    bool same = false;

    for(int j = 0; !same && (j < start_count); j++)
    {
      token_id cap;
      same = (starts[j].cap == caps[i].cap) && cap_series_replay(operand,
        starts[j].cap, starts[j].eph, &cap, NULL) && (cap == caps[i].cap);
    }

    if(!same)
      return true;
  }

  return false;
}

// Whether `operand`, a type parameter, or the pattern is seen through a
// viewpoint.
static bool match_has_viewpoint(ast_t* operand)
{
  return in_mode(MODE_VIEWPOINT) || view_changes_cap(operand);
}

// Whether two references to the type parameter `def`, one in the operand and
// one in the pattern, can stand for different parts of the type argument. That
// is so in the constraint of another type parameter: with Y: (X | None), Y's
// type argument can be the C val of an X that is a (C iso | C val). An X that
// is always one concrete type has no such parts.
static bool can_be_other_part(ast_t* def)
{
  return in_mode(MODE_PARAM_PART) && !is_constructable(def);
}

static matchtype_t is_typeparam_match_typeparam(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  ast_t* operand_def = (ast_t*)ast_data(operand);
  ast_t* pattern_def = (ast_t*)ast_data(pattern);

  // Dig through defs if there are multiple layers of directly-bound
  // type params (created through the collect_type_params function).
  operand_def = typeparam_root(operand_def);
  pattern_def = typeparam_root(pattern_def);

  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  matchtype_t r = MATCHTYPE_REJECT;

  if(operand_def == pattern_def)
  {
    // The two can be different parts of one type argument. Without a viewpoint,
    // match_bound_member checks that.
    if(match_has_viewpoint(operand) && can_be_other_part(pattern_def))
    {
      // The caller compares with each type in X's constraint instead.
      return MATCHTYPE_REJECT;
    }

    if(cap_series_empty(operand) && cap_series_empty(pattern) &&
      !is_cap_star(o_cap) && !is_cap_star(p_cap))
    {
      // With two different capabilities, the operand can have one that the
      // pattern doesn't, so only two that are the same are compared for each
      // capability that the type argument can have.
      cap_series_failure_t ignore;
      bool ok = is_cap_sub_cap_bound(o_cap, o_eph, p_cap, p_eph) ||
        ((o_cap == p_cap) && cap_series_compare_permitted(operand, pattern,
          is_cap_sub_cap_bound, &ignore));
      r = ok ? MATCHTYPE_ACCEPT : MATCHTYPE_DENY_CAP;
    } else {
      // Both stand for the same type argument. For each capability it can
      // have, replay both sides' recorded changes and compare the results.
      cap_series_failure_t fail;

      if(cap_series_compare(operand, pattern, is_cap_sub_cap_bound, &fail) ||
        cap_series_compare_permitted(operand, pattern, is_cap_sub_cap_bound,
          &fail))
      {
        r = MATCHTYPE_ACCEPT;
      } else {
        r = MATCHTYPE_DENY_CAP;

        if(errorf != NULL)
        {
          if(fail.k.cap == TK_NONE)
          {
            ast_error_frame(errorf, pattern,
              "matching %s with %s could violate capabilities: no type "
              "argument has both capabilities",
              ast_print_type(operand, opt->strtab),
              ast_print_type(pattern, opt->strtab));
          } else {
            ast_error_frame(errorf, pattern,
              "matching %s with %s could violate capabilities: when the "
              "type argument is %s%s, %s%s isn't a bound subcap of %s%s",
              ast_print_type(operand, opt->strtab),
              ast_print_type(pattern, opt->strtab), cap_print(fail.k.cap),
              cap_print(fail.k.eph), cap_print(fail.sub_cap),
              cap_print(fail.sub_eph),
              cap_print(fail.super_cap), cap_print(fail.super_eph));
          }

          return r;
        }
      }
    }
  }

  if((r != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if(r == MATCHTYPE_DENY_CAP)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities: "
        "%s%s isn't a bound subcap of %s%s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab),
        cap_print(o_cap), cap_print(o_eph), cap_print(p_cap),
        cap_print(p_eph));
    } else if(report_reject) {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: they are different type parameters",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return r;
}

static matchtype_t is_typeparam_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(pattern) == TK_TYPEPARAMREF)
  {
    matchtype_t ok = is_typeparam_match_typeparam(operand, pattern, errorf,
      false, opt);

    if(ok != MATCHTYPE_REJECT)
      return ok;
  }

  ast_t* operand_upper = known_bound(operand, opt);

  if(operand_upper == NULL)
    return MATCHTYPE_REJECT;

  // Check if the constraint can match the pattern.
  int saved = mode_enter(MODE_BOUND_OPERAND);
  matchtype_t ok = is_x_match_x(operand_upper, pattern, errorf, report_reject,
    opt);
  match_mode = saved;
  ast_free_unattached(operand_upper);
  return ok;
}

static matchtype_t eval_reified_pair(ast_t* r_operand, ast_t* r_pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = MATCHTYPE_REJECT;
  ast_t* op_child = ast_child(r_operand);
  ast_t* pat_child = ast_child(r_pattern);

  while((op_child != NULL) && (pat_child != NULL) && !union_done(ok))
  {
    union_add(&ok, match_quiet(op_child, pat_child, opt));
    op_child = ast_sibling(op_child);
    pat_child = ast_sibling(pat_child);
  }

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if(ok == MATCHTYPE_DENY_CAP)
    {
      ast_t* first_op = NULL;
      ast_t* first_pat = NULL;
      ast_t* report_op = NULL;
      ast_t* report_pat = NULL;

      op_child = ast_child(r_operand);
      pat_child = ast_child(r_pattern);

      while((op_child != NULL) && (pat_child != NULL))
      {
        if(match_quiet(op_child, pat_child, opt) == MATCHTYPE_DENY_CAP)
        {
          if(first_op == NULL)
          {
            first_op = op_child;
            first_pat = pat_child;
          }

          // Prefer to report a split that consuming doesn't fix. If there is
          // one, a consume can't fix the match.
          ast_t* consumed = consume_type(op_child, TK_NONE, true, NULL, opt);
          bool consumed_fails = (consumed == NULL) ||
            (match_quiet(consumed, pat_child, opt) != MATCHTYPE_ACCEPT);

          if((consumed != NULL) && (consumed != op_child))
            ast_free_unattached(consumed);

          if(consumed_fails)
          {
            report_op = op_child;
            report_pat = pat_child;
            break;
          }
        }

        op_child = ast_sibling(op_child);
        pat_child = ast_sibling(pat_child);
      }

      if(report_op == NULL)
      {
        report_op = first_op;
        report_pat = first_pat;
      }

      if((report_op != NULL) && (report_pat != NULL))
        is_x_match_x(report_op, report_pat, errorf, false, opt);
    } else if(report_reject) {
      op_child = ast_child(r_operand);
      pat_child = ast_child(r_pattern);

      if((op_child != NULL) && (pat_child != NULL))
        is_x_match_x(op_child, pat_child, errorf, true, opt);
    }
  }

  return ok;
}

static bool match_reify_arrow(ast_t* operand, ast_t* pattern,
  bool arrow_is_operand, matchtype_t* result, errorframe_t* errorf,
  bool report_reject, pass_opt_t* opt)
{
  ast_t* arrow = arrow_is_operand ? operand : pattern;
  ast_t* other = arrow_is_operand ? pattern : operand;
  ast_t* r_arrow = NULL;
  ast_t* r_other = NULL;

  if(viewpoint_reifyarrow_left_pair(arrow, arrow, other, &r_arrow,
    &r_other, opt))
  {
    ast_t* r_operand = arrow_is_operand ? r_arrow : r_other;
    ast_t* r_pattern = arrow_is_operand ? r_other : r_arrow;
    *result = eval_reified_pair(r_operand, r_pattern, errorf, report_reject,
      opt);
    viewpoint_reify_free(r_operand, r_pattern);
    return true;
  }

  ast_t* next = unfold_or_open_arrow(arrow, opt);

  if(next != NULL)
  {
    int saved = match_mode;

    if(arrow_is_operand && has_typeparam_part(arrow, false))
      mode_enter(MODE_BOUND_OPERAND);

    *result = arrow_is_operand ?
      is_x_match_x(next, pattern, errorf, report_reject, opt) :
      is_x_match_x(operand, next, errorf, report_reject, opt);
    match_mode = saved;
    ast_free_unattached(next);
    return true;
  }

  return false;
}

// Unlike `may_hold_top_type`, unfolds type aliases and type-parameter bounds
// so a non-top constraint such as `X: C1 box` still rejects against a tuple.
static bool arrow_base_may_hold_top_type_walk(ast_t* type,
  alias_memo_t** visited, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(arrow_base_may_hold_top_type_walk(child, visited, opt))
          return true;
      }

      return false;

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!arrow_base_may_hold_top_type_walk(child, visited, opt))
          return false;
      }

      return true;

    case TK_ARROW:
      return arrow_base_may_hold_top_type_walk(ast_childidx(type, 1), visited,
        opt);

    case TK_TYPEALIASREF:
    {
      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      alias_memo_add(visited, type, NULL);
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = arrow_base_may_hold_top_type_walk(unfolded, visited, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_TYPEPARAMREF:
    {
      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      alias_memo_add(visited, type, NULL);
      ast_t* upper = typeparam_upper(type, opt);

      if(upper == NULL)
        return typeparam_constraint(type) == NULL;

      bool r = arrow_base_may_hold_top_type_walk(upper, visited, opt);
      ast_free_unattached(upper);
      return r;
    }

    default:
      return is_top_type(type, true, opt);
  }
}

static bool arrow_base_may_hold_top_type(ast_t* type, pass_opt_t* opt)
{
  alias_memo_t* visited = NULL;
  bool r = arrow_base_may_hold_top_type_walk(type, &visited, opt);
  alias_memo_free(visited);
  return r;
}

static bool pattern_may_hold_tuple_walk(ast_t* type, alias_memo_t** visited,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(pattern_may_hold_tuple_walk(child, visited, opt))
          return true;
      }

      return false;

    case TK_ARROW:
      return pattern_may_hold_tuple_walk(ast_childidx(type, 1), visited, opt);

    case TK_TYPEALIASREF:
    {
      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      alias_memo_add(visited, type, NULL);
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = pattern_may_hold_tuple_walk(unfolded, visited, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_TYPEPARAMREF:
    {
      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      alias_memo_add(visited, type, NULL);
      ast_t* upper = typeparam_upper(type, opt);

      if(upper == NULL)
        return typeparam_constraint(type) == NULL;

      bool r = pattern_may_hold_tuple_walk(upper, visited, opt);
      ast_free_unattached(upper);
      return r;
    }

    default:
      return false;
  }
}

static bool pattern_may_hold_tuple(ast_t* type, pass_opt_t* opt)
{
  alias_memo_t* visited = NULL;
  bool r = pattern_may_hold_tuple_walk(type, &visited, opt);
  alias_memo_free(visited);
  return r;
}

static matchtype_t arrow_null_bound_result(ast_t* operand, ast_t* pattern,
  bool arrow_is_operand, errorframe_t* errorf, bool report_reject,
  pass_opt_t* opt)
{
  ast_t* base = arrow_is_operand ? operand : pattern;

  while(ast_id(base) == TK_ARROW)
    base = ast_childidx(base, 1);

  // A REJECT from `base` proves that the runtime types are disjoint. But for a
  // tuple taken out of an empty interface, a capability denial must beat a
  // rejecting element, and `base` can't show that denial: its capability can
  // allow an element that the viewpoint doesn't. is_extractable doesn't need
  // this (matchtype.h).
  if(!(arrow_is_operand && !in_mode(MODE_EXTRACTABLE) &&
    arrow_base_may_hold_top_type(base, opt) &&
    pattern_may_hold_tuple(pattern, opt)))
  {
    ast_t* op = arrow_is_operand ? base : operand;
    ast_t* pat = arrow_is_operand ? pattern : base;

    if(match_quiet(op, pat, opt) == MATCHTYPE_REJECT)
    {
      if((errorf != NULL) && report_reject)
        is_x_match_x(op, pat, errorf, true, opt);

      return MATCHTYPE_REJECT;
    }
  }

  if(errorf != NULL)
  {
    ast_error_frame(errorf, pattern,
      "matching %s with %s could violate capabilities: "
      "the %s type has no %s bounds",
      ast_print_type(operand, opt->strtab),
      ast_print_type(pattern, opt->strtab),
      arrow_is_operand ? "match" : "pattern",
      arrow_is_operand ? "upper" : "lower");
  }

  return MATCHTYPE_DENY_CAP;
}

// Whether `operand` always matches `pattern`, one of which is an arrow whose
// left side has no open viewpoint variable. This is for an arrow whose bound
// isn't accepted. The bound is one type for all the capabilities that a type
// argument can have: with A: (C trn | C ref), iso->A is always a C iso, but its
// upper bound is a C tag. So compare the two as types, and then match them for
// each capability of the type parameter at the right end.
//
// Try the bound first. Y: (X & T box) says how Y relates to X, and the split of
// X loses that.
//
// The split takes both types as the same whole type argument. In a tuple, a
// type parameter is only a part of it, and the parts of one type argument can
// have different capabilities. The same goes for a type parameter that a
// condition or a type argument makes a tuple. With A: #share, box->A can be a
// (C val, C tag). If A is ((C val, C tag) | C val), a pattern (_, A) would take
// the C tag as an A, and an A can be a C val.
static bool accepts_each_instance(ast_t* operand, ast_t* pattern,
  bool arrow_is_operand, pass_opt_t* opt)
{
  if(is_subtype(operand, pattern, NULL, opt))
    return true;

  if(has_typeparam_part(arrow_is_operand ? pattern : operand, true))
    return false;

  ast_t* end = viewpoint_right_end(arrow_is_operand ? operand : pattern);

  if((ast_id(end) == TK_TYPEPARAMREF) && typeparam_names_tuple(end))
    return false;

  ast_t* r_operand = NULL;
  ast_t* r_pattern = NULL;
  bool split = arrow_is_operand ?
    viewpoint_reifyarrow_with(operand, pattern, NULL, &r_operand, &r_pattern,
      opt) :
    viewpoint_reifyarrow_with(pattern, operand, NULL, &r_pattern, &r_operand,
      opt);

  if(!split)
    return false;

  bool ok = eval_reified_pair(r_operand, r_pattern, NULL, false, opt) ==
    MATCHTYPE_ACCEPT;
  viewpoint_reify_free(r_operand, r_pattern);
  return ok;
}

static matchtype_t is_arrow_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // forall K' in S . (T1->T2){S |-> K'} match T3{S |-> K'}
  // ---
  // (T1->T2) match T3
  //
  // upperbound(T1->T2) match T3   (when no open viewpoint variable remains)
  // ---
  // (T1->T2) match T3
  //
  // (T1->T2) <: T3
  // ---
  // (T1->T2) match T3
  //
  // forall K' in S . (T1->T2){X |-> K'} match T3{X |-> K'}   (X in T2)
  // ---
  // (T1->T2) match T3
  matchtype_t ok;

  if(match_reify_arrow(operand, pattern, true, &ok, errorf, report_reject, opt))
    return ok;

  int saved = mode_enter(MODE_VIEWPOINT);
  ast_t* operand_upper = viewpoint_upper(operand, opt);

  ok = (operand_upper == NULL) ? MATCHTYPE_DENY_CAP :
    is_x_match_x(operand_upper, pattern, NULL, false, opt);

  if((ok == MATCHTYPE_DENY_CAP) &&
    accepts_each_instance(operand, pattern, true, opt))
    ok = MATCHTYPE_ACCEPT;
  else if(operand_upper == NULL)
    ok = arrow_null_bound_result(operand, pattern, true, errorf,
      report_reject, opt);
  else if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
    is_x_match_x(operand_upper, pattern, errorf, report_reject, opt);

  ast_free_unattached(operand_upper);
  match_mode = saved;
  return ok;
}

static matchtype_t is_x_match_tuple_impl(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
      return is_union_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ISECTTYPE:
      return is_isect_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TUPLETYPE:
      return is_tuple_match_tuple(operand, pattern, errorf, report_reject, opt);

    case TK_NOMINAL:
      return is_nominal_match_tuple(operand, pattern, errorf, report_reject,
        opt);

    case TK_TYPEPARAMREF:
      return is_typeparam_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ARROW:
      return is_arrow_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);
      if(unfolded == NULL)
        return MATCHTYPE_REJECT;
      matchtype_t ok = is_x_match_tuple_impl(unfolded, pattern, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static matchtype_t is_x_match_tuple(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // Clear MODE_TUPLES_CHECKED so type parameters nested inside a tuple bound
  // (such as a tuple reified into an enclosing type parameter's constraint)
  // run their own tuple check.
  int saved = match_mode;
  match_mode &= ~MODE_TUPLES_CHECKED;
  matchtype_t ok = is_x_match_tuple_impl(operand, pattern, errorf,
    report_reject, opt);
  match_mode = saved;
  return ok;
}

static bool has_typeparam_part_walk(ast_t* type, bool in_tuple,
  alias_memo_t** visited)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return !in_tuple;

    case TK_TUPLETYPE:
      if(in_tuple)
        return has_typeparam_part(type, false);

      break;

    case TK_NOMINAL:
      return false;

    case TK_TYPEALIASREF:
    {
      // An alias body names only the alias's own type parameters, so without
      // one in the type arguments, the unfolded alias has none.
      if(!type_has_typeparamref(ast_childidx(type, 1)))
        return false;

      if(*visited == NULL)
        *visited = alias_memo_create();

      const void* known;

      if(alias_memo_get(*visited, type, &known))
        return false;

      // The walk returns whether any reachable expansion has such a part, so
      // each distinct reference needs one visit. Recording it before the walk
      // also ends the walk where a reference recurs into itself.
      alias_memo_put(*visited, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool r = has_typeparam_part_walk(unfolded, in_tuple, visited);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(has_typeparam_part_walk(child, in_tuple, visited))
      return true;
  }

  return false;
}

// Whether a type parameter is `type` or a part of it: a member of a union or an
// intersection, an element of a tuple, or a side of a viewpoint. A type
// parameter in the type arguments of a nominal type isn't a part. Type aliases
// are unfolded. With `in_tuple`, only a part of a tuple's elements counts.
static bool has_typeparam_part(ast_t* type, bool in_tuple)
{
  alias_memo_t* visited = NULL;
  bool r = has_typeparam_part_walk(type, in_tuple, &visited);

  if(visited != NULL)
    alias_memo_free(visited);

  return r;
}

// ACCEPT when the capabilities of two nominal types fit, and DENY_CAP when they
// don't.
static matchtype_t check_nominal_cap(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt)
{
  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  if(is_cap_sub_cap(o_cap, o_eph, p_cap, p_eph))
    return MATCHTYPE_ACCEPT;

  if(errorf != NULL)
  {
    ast_error_frame(errorf, pattern,
      "matching %s with %s could violate capabilities: "
      "%s%s isn't a subcap of %s%s",
      ast_print_type(operand, opt->strtab),
      ast_print_type(pattern, opt->strtab),
      cap_print(o_cap), cap_print(o_eph),
      cap_print(p_cap), cap_print(p_eph));
  }

  return MATCHTYPE_DENY_CAP;
}

// The result of a match of two nominal types that aren't proved apart. `r` is
// the result of the capability check. `overlap` is whether a value can have
// both types, and isn't OVERLAP_NO. For `related`, see nominal_overlap.
static matchtype_t nominal_result(matchtype_t r, overlap_t overlap,
  bool related, ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt)
{
  pony_assert(overlap != OVERLAP_NO);

  if(overlap == OVERLAP_INDETERMINATE)
    match_indet_note(operand, pattern);

  if((r != MATCHTYPE_ACCEPT) && !related)
    note_no_proof(errorf, operand, pattern, overlap, opt);

  return r;
}

static matchtype_t is_nominal_match_entity(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  bool related;
  overlap_t overlap = nominal_overlap(pattern, operand, &related, opt);

  if(overlap == OVERLAP_NO)
  {
    if(report_reject)
      note_not_subtype(errorf, operand, pattern, pattern, operand, opt);

    return MATCHTYPE_REJECT;
  }

  matchtype_t r = check_nominal_cap(operand, pattern, errorf, opt);
  return nominal_result(r, overlap, related, operand, pattern, errorf, opt);
}

static matchtype_t is_entity_match_trait(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  bool related;
  overlap_t overlap = nominal_overlap(operand, pattern, &related, opt);

  if(overlap == OVERLAP_NO)
  {
    if(report_reject)
      note_not_subtype(errorf, operand, pattern, operand, pattern, opt);

    return MATCHTYPE_REJECT;
  }

  matchtype_t r = check_nominal_cap(operand, pattern, errorf, opt);
  return nominal_result(r, overlap, related, operand, pattern, errorf, opt);
}

static matchtype_t is_trait_match_trait(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(!is_bare(operand, opt) && !is_bare(pattern, opt))
    return check_nominal_cap(operand, pattern, errorf, opt);

  // A bare type overlaps another type only if that one is bare too and one of
  // the two is a subtype of the other.
  return is_entity_match_trait(operand, pattern, errorf, report_reject, opt);
}

static matchtype_t is_nominal_match_trait(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  ast_t* operand_def = (ast_t*)ast_data(operand);

  switch(ast_id(operand_def))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return is_entity_match_trait(operand, pattern, errorf, report_reject,
        opt);

    case TK_TRAIT:
    case TK_INTERFACE:
      return is_trait_match_trait(operand, pattern, errorf, report_reject,
        opt);

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static matchtype_t is_nominal_match_nominal(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  ast_t* pattern_def = (ast_t*)ast_data(pattern);

  switch(ast_id(pattern_def))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return is_nominal_match_entity(operand, pattern, errorf, report_reject,
        opt);

    case TK_TRAIT:
    case TK_INTERFACE:
      return is_nominal_match_trait(operand, pattern, errorf, report_reject,
        opt);

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static matchtype_t is_tuple_match_top_type(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // A tuple matches an empty interface only when every element does. So if an
  // element rejects, such as a \nosupertype\ class, a struct or a bare type, no
  // value of the tuple matches. That beats a capability denial on another
  // element.
  ast_t* deny_child = NULL;

  for(ast_t* child = ast_child(operand); child != NULL;
    child = ast_sibling(child))
  {
    matchtype_t r = is_x_match_x(child, pattern, NULL, false, opt);

    if(r == MATCHTYPE_REJECT)
    {
      if((errorf != NULL) && report_reject)
      {
        ast_error_frame(errorf, pattern,
          "%s cannot match %s: the element %s cannot match %s",
          ast_print_type(operand, opt->strtab),
          ast_print_type(pattern, opt->strtab),
          ast_print_type(child, opt->strtab),
          ast_print_type(pattern, opt->strtab));
        is_x_match_x(child, pattern, errorf, true, opt);
      }

      return MATCHTYPE_REJECT;
    }

    if((r == MATCHTYPE_DENY_CAP) && (deny_child == NULL))
      deny_child = child;
  }

  if(deny_child != NULL)
  {
    if(errorf != NULL)
    {
      is_x_match_x(deny_child, pattern, errorf, false, opt);
      note_denied(errorf, operand, pattern, opt);
    }

    return MATCHTYPE_DENY_CAP;
  }

  return MATCHTYPE_ACCEPT;
}

static matchtype_t is_tuple_match_nominal(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // Prevent a tuple union member from overriding an accepting nominal member
  // with MATCHTYPE_DENY_CAP during extraction.
  if(in_mode(MODE_EXTRACTABLE))
    return MATCHTYPE_REJECT;

  if(!is_top_type(pattern, true, opt))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_t* pattern_def = (ast_t*)ast_data(pattern);

      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the match type is a tuple",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab));
      ast_error_frame(errorf, pattern_def, "this might be possible if the "
        "pattern type were an empty interface, such as the Any type");
    }

    return MATCHTYPE_REJECT;
  }

  return is_tuple_match_top_type(operand, pattern, errorf, report_reject, opt);
}

static matchtype_t is_x_match_nominal(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
      return is_union_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ISECTTYPE:
      return is_isect_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TUPLETYPE:
      return is_tuple_match_nominal(operand, pattern, errorf, report_reject,
        opt);

    case TK_NOMINAL:
      return is_nominal_match_nominal(operand, pattern, errorf, report_reject,
        opt);

    case TK_TYPEPARAMREF:
      return is_typeparam_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ARROW:
      return is_arrow_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);
      if(unfolded == NULL)
        return MATCHTYPE_REJECT;
      matchtype_t ok = is_x_match_nominal(unfolded, pattern, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
      return MATCHTYPE_REJECT;

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static matchtype_t is_x_match_base_typeparam(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
      return is_union_match_x(operand, pattern, errorf, report_reject, opt);

    // A type parameter can't be a member of an intersection. The caller matches
    // the whole intersection with the constraint, as members can provide an
    // interface together.
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_NOMINAL:
      return MATCHTYPE_REJECT;

    case TK_TYPEPARAMREF:
      return is_typeparam_match_typeparam(operand, pattern, errorf, false, opt);

    case TK_ARROW:
      return is_arrow_match_x(operand, pattern, errorf, false, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);
      if(unfolded == NULL)
        return MATCHTYPE_REJECT;
      matchtype_t ok = is_x_match_base_typeparam(unfolded, pattern, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
      return MATCHTYPE_REJECT;

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static bool is_arrow_view(ast_t* view)
{
  return (view != NULL) && (ast_id(view) == TK_ARROW);
}

// Matches `operand` against `type`, from the bound of the type parameter at the
// right end of `view`, as seen through the viewpoints in `view`. If `view` is
// NULL, there are none.
static matchtype_t is_x_match_viewed(ast_t* operand, ast_t* type, ast_t* view,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(!is_arrow_view(view))
    return is_x_match_x(operand, type, errorf, report_reject, opt);

  ast_t* viewed = viewpoint_view_as(view, type, opt);

  if(viewed == NULL)
    return MATCHTYPE_DENY_CAP;

  matchtype_t ok = is_x_match_x(operand, viewed, errorf, report_reject, opt);
  ast_free_unattached(viewed);
  return ok;
}

// Whether a match of `operand` is denied for `type`, a part of a bound that
// isn't a union or an intersection. A viewpoint on a type with a capability set
// has the same set on both sides of a match, which says nothing about one
// capability, so each one is matched on its own. See is_x_match_viewed for
// `view`. Records no undecided pair.
static bool bound_leaf_denied(ast_t* operand, ast_t* type, ast_t* view,
  pass_opt_t* opt)
{
  indet_scope_t scope = indet_scope_begin(false);
  bool denied = false;

  if(is_arrow_view(view) && (ast_id(type) == TK_NOMINAL))
  {
    ast_t* members = ast_from(type, TK_ISECTTYPE);
    ast_append(members, ast_dup(type));

    for(size_t i = 0; (i < EACH_CAP_COUNT) && !denied; i++)
    {
      if(!members_can_have_cap(members, each_cap[i]))
        continue;

      ast_t* one = members_with_cap(members, each_cap[i], false, NULL);
      denied = is_x_match_viewed(operand, one, view, NULL, false, opt) ==
        MATCHTYPE_DENY_CAP;
      ast_free_unattached(one);
    }

    ast_free_unattached(members);
  } else {
    denied = is_x_match_viewed(operand, type, view, NULL, false, opt) ==
      MATCHTYPE_DENY_CAP;
  }

  indet_scope_end(scope, NULL);
  return denied;
}

// Whether a match of `operand` is denied for a part of `type` on its own. If
// not, it isn't denied for any type that walk_bound_choices gives for it,
// unless has_params_choice is true for `type`. See bound_leaf_denied.
static bool a_bound_part_denied(ast_t* operand, ast_t* type, ast_t* view,
  pass_opt_t* opt)
{
  if((ast_id(type) != TK_ISECTTYPE) && (ast_id(type) != TK_UNIONTYPE))
    return bound_leaf_denied(operand, type, view, opt);

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(a_bound_part_denied(operand, child, view, opt))
      return true;
  }

  return false;
}

// If the whole constraint of the type parameter `def` is another one, returns
// that one, or else NULL.
static ast_t* constraint_typeparam(ast_t* def)
{
  ast_t* constraint = ast_childidx(def, 1);

  if((ast_id(constraint) != TK_TYPEPARAMREF) ||
    (ast_id(ast_childidx(constraint, 2)) != TK_NONE) ||
    !cap_series_empty(constraint) ||
    type_starts_with_pending_capset(constraint))
    return NULL;

  return typeparam_root((ast_t*)ast_data(constraint));
}

// Whether the type parameter `tp` is `def`, or has `def` as its whole
// constraint, also through other type parameters. The two then have the same
// capability. `behind` takes every second step, so the walk ends if type
// parameters name each other in a cycle.
static bool is_or_extends(ast_t* tp, ast_t* def)
{
  ast_t* behind = tp;
  bool step = false;

  while((tp != NULL) && (tp != def))
  {
    tp = constraint_typeparam(tp);

    if(tp == behind)
      return false;

    if(step)
      behind = constraint_typeparam(behind);

    step = !step;
  }

  return tp != NULL;
}

// Returns a reference in `type` to the type parameter `def` (see
// typeparam_root), or to one that extends it or that it extends (see
// is_or_extends), or NULL. Doesn't look in type arguments.
static ast_t* find_typeparam(ast_t* type, ast_t* def)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      if(type_starts_with_pending_capset(type))
        return NULL;

      ast_t* tp = typeparam_root((ast_t*)ast_data(type));
      return (is_or_extends(tp, def) || is_or_extends(def, tp)) ? type : NULL;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* found = find_typeparam(child, def);

        if(found != NULL)
          return found;
      }

      return NULL;

    default:
      return NULL;
  }
}

// Sets each type parameter in `type` that is also in `choice` to its capability
// in `choice`. With [X: D #any, A: (X & (Any ref | Any val))], A is an X, so
// if A is a D ref, X is one too. That isn't so for an X that can be a union: A
// can be one member of it. Returns whether a capability changed.
static bool take_param_caps(ast_t* type, ast_t* choice)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    if(type_starts_with_pending_capset(type))
      return false;

    ast_t* def = typeparam_root((ast_t*)ast_data(type));
    ast_t* same = is_constructable(def) ? find_typeparam(choice, def) : NULL;

    if((same == NULL) || (type_start_cap(type) == type_start_cap(same)))
      return false;

    type_set_start_cap(type, type_start_cap(same));
    return true;
  }

  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE) &&
    (ast_id(type) != TK_TUPLETYPE) && (ast_id(type) != TK_ARROW))
    return false;

  bool changed = false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    changed |= take_param_caps(child, choice);

  return changed;
}

// Returns a new type like `operand`, but with the bound of each type parameter
// that can be a union instead of the type parameter, so that take_param_caps
// can change the ones in the bound. With [X: D #any, Y: (X | C val), A: Y], a
// `Y` is an `X` or a `C val`, and if A is a D ref, X is one too. `opened` gets
// the type parameters that were replaced.
static ast_t* operand_of_params(ast_t* operand, ast_t* opened, pass_opt_t* opt)
{
  if(ast_id(operand) == TK_UNIONTYPE)
  {
    ast_t* result = ast_from(operand, TK_UNIONTYPE);

    for(ast_t* child = ast_child(operand); child != NULL;
      child = ast_sibling(child))
      ast_append(result, operand_of_params(child, opened, opt));

    return result;
  }

  ast_t* param = viewpoint_right_end(operand);

  if((ast_id(param) != TK_TYPEPARAMREF) || is_one_type(param))
    return ast_dup(operand);

  size_t count = ast_childcount(opened);
  append_new_type(opened, param);

  if(ast_childcount(opened) == count)
    return ast_dup(operand);

  ast_t* bound = known_bound(param, opt);
  ast_t* viewed = (bound != NULL) ? viewpoint_view_as(operand, bound, opt) :
    NULL;
  ast_t* result = (viewed != NULL) ? operand_of_params(viewed, opened, opt) :
    ast_dup(operand);
  ast_free_unattached(viewed);
  ast_free_unattached(bound);
  return result;
}

typedef struct choice_match_t
{
  ast_t* operand;
  errorframe_t* errorf;
  matchtype_t result;
  bool any; // Whether there was a type to match.
} choice_match_t;

static bool match_choice(ast_t* type, ast_t* narrowed, bool last, void* arg,
  pass_opt_t* opt)
{
  choice_match_t* m = (choice_match_t*)arg;
  match_indet_t pair;
  matchtype_t r = match_with_indet(m->operand, type, &pair, opt);

  if((r == MATCHTYPE_DENY_CAP) && (narrowed != NULL))
  {
    match_indet_clear(&pair);
    type = narrowed;
    r = match_with_indet(m->operand, type, &pair, opt);
  }

  if(r == MATCHTYPE_DENY_CAP)
  {
    ast_t* opened = ast_from(type, TK_ISECTTYPE);
    ast_t* operand = operand_of_params(m->operand, opened, opt);
    ast_free(opened);

    if(take_param_caps(operand, type))
    {
      match_indet_clear(&pair);
      r = match_with_indet(operand, type, &pair, opt);
    }

    ast_free_unattached(operand);
  }

  if((r == MATCHTYPE_DENY_CAP) && !last)
  {
    match_indet_clear(&pair);
    return false;
  }

  match_indet_move(&match_indet, &pair);
  union_add(&m->result, r);
  m->any = true;

  if(r != MATCHTYPE_DENY_CAP)
    return true;

  if(m->errorf != NULL)
    is_x_match_x(m->operand, type, m->errorf, false, opt);

  return false;
}

// Matches `operand` against each type that `bound` allows. See
// is_x_match_viewed for `view`.
static matchtype_t match_bound_choices(ast_t* operand, ast_t* bound,
  ast_t* view, errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  choice_match_t m = {operand, errorf, MATCHTYPE_REJECT, false};
  choices_end_t end = walk_bound_choices(bound, view, MAX_BOUND_CHOICES,
    match_choice, &m, opt);

  if((end == CHOICES_LIMIT) && (errorf != NULL))
    ast_error_frame(errorf, bound,
      "this constraint has too many combinations of types to check. To "
      "compile this, simplify the constraint");

  if(end != CHOICES_DONE)
    return MATCHTYPE_DENY_CAP;

  // No type argument fits the constraint.
  if(!m.any)
    return MATCHTYPE_ACCEPT;

  if((m.result == MATCHTYPE_REJECT) && (errorf != NULL) && report_reject)
    ast_error_frame(errorf, bound, "%s cannot match any type that fits %s",
      ast_print_type(operand, opt->strtab), ast_print_type(bound, opt->strtab));

  return m.result;
}

// Matches `operand` against `bound`, a member of the bound that
// is_x_match_bound gets. The match with `bound` as a whole, or with each member
// of an intersection on its own, can be wrong if it isn't a rejection:
//
// - ((C #any | Any #share) & (C #any | Any box)) accepts an Any trn, because
//   both unions have a member that does. But the type can be a C iso.
// - (C #any & (C trn | Any #share)) denies an I trn, because C #any alone can
//   be a C iso. But the type can't.
// - With [X: I #read, A: (X | None)], the member X accepts an X. But X can be a
//   (C ref | C val), and A only the C ref.
// - With [X: D #any, Y: (X | C val), A: Y], the member X denies a Y. But if A
//   is a D ref, X is one too (see operand_of_params).
//
// With a viewpoint in `view`, the same goes for the capabilities of one member
// (see bound_leaf_denied).
static matchtype_t match_bound_member(ast_t* operand, ast_t* bound, ast_t* view,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if((view == NULL) || !(has_choices(bound) || is_arrow_view(view)))
    return is_x_match_viewed(operand, bound, view, errorf, report_reject, opt);

  // The matches below get to a type parameter in `bound` more than once.
  // Without the kept results, the time would be exponential in how deep the
  // constraints nest.
  bool owner = union_memo_begin(bound);
  match_indet_t pair;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = is_x_match_viewed(operand, bound, view, NULL, false, opt);
  indet_scope_end(scope, &pair);

  if((ok == MATCHTYPE_REJECT) || ((ok == MATCHTYPE_ACCEPT) &&
    !has_params_choice(bound) &&
    !a_bound_part_denied(operand, bound, view, opt)))
  {
    match_indet_move(&match_indet, &pair);

    if((ok == MATCHTYPE_REJECT) && (errorf != NULL))
      is_x_match_viewed(operand, bound, view, errorf, report_reject, opt);
  } else {
    // The result rests on the pairs of the choices.
    match_indet_clear(&pair);
    ok = match_bound_choices(operand, bound, view, errorf, report_reject, opt);
  }

  union_memo_end(owner);
  return ok;
}

// Matches `operand` against `bound`, the constraint of the type parameter at
// the right end of `view`, as seen through the viewpoints in `view`. If `view`
// is NULL, `bound` is the lower bound of a viewpoint. A union there holds the
// types the pattern can be bound to, not the members of one pattern, so one
// member doesn't cover another: any denial denies. typeparam_upper leaves a
// union that an alias gave inside the outer one, so `bound` is flattened first.
static matchtype_t is_x_match_bound(ast_t* operand, ast_t* bound, ast_t* view,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(bound) != TK_UNIONTYPE)
    return match_bound_member(operand, bound, view, errorf, report_reject, opt);

  ast_t* flat = typealias_flatten(bound);

  if(flat != NULL)
    bound = flat;

  matchtype_t ok = MATCHTYPE_REJECT;
  ast_t* denied = NULL;

  for(ast_t* child = ast_child(bound); (child != NULL) && !union_done(ok);
    child = ast_sibling(child))
  {
    matchtype_t r = match_bound_member(operand, child, view, NULL, false, opt);

    if((r == MATCHTYPE_DENY_CAP) && (denied == NULL))
      denied = child;

    union_add(&ok, r);
  }

  // Report the member that gave the denial.
  if((ok == MATCHTYPE_DENY_CAP) && (errorf != NULL))
    match_bound_member(operand, denied, view, errorf, report_reject, opt);

  if((ok == MATCHTYPE_REJECT) && (errorf != NULL) && report_reject)
    is_x_match_viewed(operand, bound, view, errorf, report_reject, opt);

  ast_free_unattached(flat);
  return ok;
}

// Whether each tuple that `tuple` stands for (see unsafe_tuple_in_bound) can be
// taken out of each part of `operand` that can hold it: the members of a union,
// the types in the bound of a type parameter and the elements of a tuple. For
// an intersection, one member that gives the tuple is enough.
//
// `pattern` has the type parameter that the tuple is for. It is NULL when
// `operand` is an element of a tuple, which can line up with any part of a type
// argument.
static bool parts_give_tuple(ast_t* operand, ast_t* pattern, ast_t* tuple,
  errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* param = viewpoint_right_end(operand);
  bool opens = (ast_id(param) == TK_TYPEPARAMREF);

  switch(ast_id(operand))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);

      if(unfolded == NULL)
        return true;

      bool ok = parts_give_tuple(unfolded, pattern, tuple, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLETYPE:
      pattern = NULL;
      // fallthrough

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(operand); child != NULL;
        child = ast_sibling(child))
      {
        if(!parts_give_tuple(child, pattern, tuple, errorf, opt))
          return false;
      }

      return true;

    default: {}
  }

  if(match_quiet(operand, tuple, opt) != MATCHTYPE_DENY_CAP)
    return true;

  // When each value of `operand` has the type of the pattern, nothing is taken
  // out of an empty interface.
  if((pattern != NULL) && is_subtype(operand, pattern, NULL, opt))
    return true;

  // Each value of an intersection has the type of every member, so one member
  // that gives the tuple is enough.
  if(ast_id(operand) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(operand); child != NULL;
      child = ast_sibling(child))
    {
      if(parts_give_tuple(child, pattern, tuple, NULL, opt))
        return true;
    }
  }

  // With [T: Any iso, A: (T | C iso)], an A is a T or a C iso, and T can take
  // both.
  ast_t* upper = opens ? known_bound(param, opt) : NULL;
  ast_t* bound = (upper != NULL) ? viewpoint_view_as(operand, upper, opt) :
    NULL;
  ast_free_unattached(upper);

  if(bound != NULL)
  {
    bool ok = parts_give_tuple(bound, pattern, tuple, errorf, opt);

    if(!ok && (errorf != NULL))
      ast_error_frame(errorf, operand, "%s can be %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(bound, opt->strtab));

    ast_free_unattached(bound);
    return ok;
  }

  if(errorf != NULL)
    is_x_match_x(operand, tuple, errorf, false, opt);

  return false;
}

// Appends the empty interface `top` with the capabilities in `caps` to `tops`,
// if `caps` isn't empty and no type in `tops` has the same ones. Every member
// of `tops` has `TK_ALIASED` cleared (preserving `TK_EPHEMERAL` when `top`'s
// capability is unchanged).
static void append_top(ast_t* tops, ast_t* top, capset_t caps)
{
  token_id cap;
  token_id eph;

  if(caps == 0)
    return;

  // What several capability sets have in common is empty or has a name.
  bool named = capset_name(caps, &cap, &eph);
  pony_assert(named);
  (void)named;

  for(ast_t* child = ast_child(tops); child != NULL;
    child = ast_sibling(child))
  {
    if(type_cap(child) == cap)
      return;
  }

  if((type_cap(top) == cap) && (type_eph(top) != TK_ALIASED))
  {
    ast_append(tops, ast_dup(top));
    return;
  }

  ast_t* copy = ast_dup(top);
  type_clear_changes(copy);
  ast_setid(ast_childidx(copy, 3), cap);
  type_set_eph(copy, TK_NONE);
  ast_append(tops, copy);
}

static capset_t top_caps(ast_t* top)
{
  // Pass TK_ALIASED so `#send!` / `#any!` narrow to `#share` / `#alias`, but
  // never pass TK_EPHEMERAL because `capset_of(TK_ISO, TK_EPHEMERAL)` has no
  // bits in CAPSET_ANY.
  token_id eph = (type_eph(top) == TK_ALIASED) ? TK_ALIASED : TK_NONE;
  return (capset_t)(capset_of(type_cap(top), eph) & CAPSET_ANY);
}

// Returns a union containing `Any #any` as a conservative top-type fallback.
static ast_t* conservative_any_top(ast_t* from, pass_opt_t* opt)
{
  ast_t* tops = ast_from(from, TK_UNIONTYPE);
  ast_t* any = type_builtin(opt, from, "Any");
  append_top(tops, any, CAPSET_ANY);
  ast_free_unattached(any);
  return tops;
}

// Returns a new `Any` type for `ref`, a reference to a type parameter in its
// own bound, with the capability changes that `ref` records. Never returns
// NULL.
static ast_t* synth_top_for_typeparam(ast_t* ref, pass_opt_t* opt)
{
  token_id cap = type_start_cap(ref);

  if(cap == TK_NONE)
    cap = TK_CAP_ANY;

  ast_t* any = type_builtin(opt, ref, "Any");
  ast_t* arg = set_start_cap_and_ephemeral(any, cap, TK_NONE);
  ast_free_unattached(any);

  ast_t* result = reify_typeparamref_typearg(ref, arg, opt);

  if(result != arg)
    ast_free_unattached(arg);

  return (result != NULL) ? result : conservative_any_top(ref, opt);
}

// Returns the smallest named capability set in CAPSET_ANY that contains every
// capability bit in `mask`.
static capset_t enclosing_named_capset(capset_t mask)
{
  if(mask == 0)
    return 0;

  token_id cap;
  token_id eph;

  if(capset_name(mask, &cap, &eph))
    return mask;

  if((mask & ~CAPSET_SEND) == 0)
    return CAPSET_SEND;

  if((mask & ~CAPSET_READ) == 0)
    return CAPSET_READ;

  if((mask & ~CAPSET_ALIAS) == 0)
    return CAPSET_ALIAS;

  return CAPSET_ANY;
}

// Returns the empty interfaces that say which tuples fit `bound`, as the
// members of a new union: a tuple fits if each of its elements fits the same
// one of them. There are none if no tuple fits.
//
// A tuple fits an empty interface if each element does. It fits an intersection
// if it fits each member, so its elements have only the capabilities that all
// the members allow: ((Any #read | C iso) & (Any #send | C ref)) allows only
// tuples of val elements.
static ast_t* tops_in_bound(ast_t* bound, astlist_t* seen, size_t* steps,
  pass_opt_t* opt)
{
  if((*steps)++ >= MAX_CHECK_STEPS)
    return conservative_any_top(bound, opt);

  switch(ast_id(bound))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(bound);

      if(unfolded == NULL)
        return ast_from(bound, TK_UNIONTYPE);

      ast_t* tops = tops_in_bound(unfolded, seen, steps, opt);
      ast_free_unattached(unfolded);
      return tops;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* root = typeparam_root((ast_t*)ast_data(bound));

      if(astlist_find(seen, root) != NULL)
      {
        ast_t* synth = synth_top_for_typeparam(bound, opt);
        ast_t* tops = tops_in_bound(synth, seen, steps, opt);
        ast_free_unattached(synth);
        return tops;
      }

      seen = astlist_push(seen, root);
      ast_t* opened = known_bound(bound, opt);
      ast_t* tops = NULL;

      if(opened != NULL)
      {
        tops = tops_in_bound(opened, seen, steps, opt);
        ast_free_unattached(opened);
      } else {
        tops = ast_from(bound, TK_UNIONTYPE);
      }

      ast_t* popped;
      astlist_pop(seen, &popped);
      return tops;
    }

    case TK_ARROW:
    {
      ast_t* inner = tops_in_bound(viewpoint_right_end(bound), seen, steps,
        opt);
      ast_t* tops = ast_from(bound, TK_UNIONTYPE);

      for(ast_t* top = ast_child(inner); top != NULL; top = ast_sibling(top))
      {
        ast_t* viewed = viewpoint_view_as(bound, top, opt);

        if(viewed == NULL)
        {
          append_top(tops, top, CAPSET_ANY);
          continue;
        }

        if(ast_id(viewed) == TK_ARROW)
        {
          token_id caps[CAP_SPLIT_MAX];
          token_id ephs[CAP_SPLIT_MAX];
          int count = 0;
          capset_t mask = 0;

          if(viewpoint_possible_caps(viewed, caps, ephs, &count, opt) &&
            (count > 0))
          {
            for(int i = 0; i < count; i++)
            {
              token_id eph = (ephs[i] == TK_ALIASED) ? TK_ALIASED : TK_NONE;
              mask = (capset_t)(mask | (capset_of(caps[i], eph) & CAPSET_ANY));
            }
          }

          ast_free_unattached(viewed);
          append_top(tops, top,
            (mask != 0) ? enclosing_named_capset(mask) : CAPSET_ANY);
          continue;
        }

        ast_t* found = tops_in_bound(viewed, seen, steps, opt);
        ast_free_unattached(viewed);

        for(ast_t* f = ast_child(found); f != NULL; f = ast_sibling(f))
          append_top(tops, f, top_caps(f));

        ast_free_unattached(found);

        if((*steps >= MAX_CHECK_STEPS) && (ast_sibling(top) != NULL))
        {
          ast_free_unattached(tops);
          ast_free_unattached(inner);
          return conservative_any_top(bound, opt);
        }
      }

      ast_free_unattached(inner);
      return tops;
    }

    case TK_UNIONTYPE:
    {
      ast_t* tops = ast_from(bound, TK_UNIONTYPE);

      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* found = tops_in_bound(child, seen, steps, opt);

        for(ast_t* top = ast_child(found); top != NULL; top = ast_sibling(top))
          append_top(tops, top, top_caps(top));

        ast_free_unattached(found);

        if((*steps >= MAX_CHECK_STEPS) && (ast_sibling(child) != NULL))
        {
          ast_free_unattached(tops);
          return conservative_any_top(bound, opt);
        }
      }

      return tops;
    }

    case TK_ISECTTYPE:
    {
      ast_t* tops = NULL;

      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* found = tops_in_bound(child, seen, steps, opt);

        if(tops == NULL)
        {
          tops = found;
        } else {
          ast_t* both = ast_from(bound, TK_UNIONTYPE);

          for(ast_t* a = ast_child(tops); a != NULL; a = ast_sibling(a))
          {
            for(ast_t* b = ast_child(found); b != NULL; b = ast_sibling(b))
              append_top(both, a, (capset_t)(top_caps(a) & top_caps(b)));
          }

          ast_free_unattached(tops);
          ast_free_unattached(found);
          tops = both;
        }

        if((ast_child(tops) == NULL) || (*steps >= MAX_CHECK_STEPS))
          break;
      }

      return (tops != NULL) ? tops : ast_from(bound, TK_UNIONTYPE);
    }

    case TK_NOMINAL:
    {
      ast_t* tops = ast_from(bound, TK_UNIONTYPE);

      if(is_top_type(bound, true, opt))
        append_top(tops, bound, top_caps(bound));

      return tops;
    }

    default:
      return ast_from(bound, TK_UNIONTYPE);
  }
}

// Finds a tuple that fits `param`, the type parameter in `pattern`, and that
// can't safely be taken out of `operand`. Returns NULL if there is none.
//
// Each element of a tuple that fits an empty interface can have any capability
// that the interface allows, whatever the others have. Two elements typed as
// the interface stand for all such tuples.
static ast_t* unsafe_tuple_in_bound(ast_t* operand, ast_t* param,
  ast_t* pattern, pass_opt_t* opt)
{
  size_t steps = 0;
  ast_t* tops = tops_in_bound(param, NULL, &steps, opt);
  ast_t* unsafe = NULL;

  for(ast_t* top = ast_child(tops); (top != NULL) && (unsafe == NULL);
    top = ast_sibling(top))
  {
    // Without a type for the elements, no tuple is known to be safe.
    ast_t* element = viewpoint_view_as(pattern, top, opt);
    bool known = element != NULL;

    if(!known)
      element = ast_dup(top);

    ast_t* tuple = ast_from(top, TK_TUPLETYPE);
    ast_append(tuple, element);
    ast_append(tuple, ast_dup(element));

    if(!known ||
      !parts_give_tuple(operand, pattern, tuple, NULL, opt))
      unsafe = tuple;
    else
      ast_free_unattached(tuple);
  }

  ast_free_unattached(tops);
  return unsafe;
}

// Whether `operand` can be matched safely against each tuple that the type
// parameter in `pattern` can be bound to. `pattern` can be a viewpoint on the
// type parameter. Also true for any other pattern, and in MODE_TUPLES_CHECKED.
static bool typeparam_tuples_match(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* param = viewpoint_right_end(pattern);

  if(in_mode(MODE_TUPLES_CHECKED) || (ast_id(param) != TK_TYPEPARAMREF))
    return true;

  if((pattern == param) && !may_hold_top_type(operand, opt))
    return true;

  ast_t* tuple = unsafe_tuple_in_bound(operand, param, pattern, opt);

  if((tuple != NULL) && (errorf != NULL))
  {
    ast_error_frame(errorf, pattern,
      "%s can be a tuple of two elements that each fit %s",
      ast_print_type(pattern, opt->strtab),
      ast_print_type(ast_child(tuple), opt->strtab));
    parts_give_tuple(operand, pattern, tuple, errorf, opt);
  }

  bool ok = tuple == NULL;
  ast_free_unattached(tuple);
  return ok;
}

static matchtype_t match_typeparam_pattern(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(typeparam_always_fits(operand, pattern, opt))
    return MATCHTYPE_ACCEPT;

  matchtype_t ok = is_x_match_base_typeparam(operand, pattern, errorf,
    report_reject, opt);

  if(ok != MATCHTYPE_REJECT)
    return ok;

  ast_t* pattern_upper = known_bound(pattern, opt);

  if(pattern_upper == NULL)
    return MATCHTYPE_REJECT;

  int saved = mode_enter(MODE_PARAM_PART | MODE_TUPLES_CHECKED);

  if((ast_id(operand) == TK_TYPEPARAMREF) && match_has_viewpoint(operand) &&
    every_cap_fits(operand, pattern, opt))
    match_mode &= ~MODE_PARAM_PART;

  // If a viewpoint changed the capabilities of `pattern`, is_x_match_arrow
  // checks each type in the bound.
  ok = is_x_match_bound(operand, pattern_upper,
    cap_series_has_view(pattern) ? NULL : pattern, errorf, report_reject,
    opt);
  match_mode = saved;
  ast_free_unattached(pattern_upper);

  if((ok == MATCHTYPE_ACCEPT) &&
    !typeparam_tuples_match(operand, pattern, errorf, opt))
    return MATCHTYPE_DENY_CAP;

  return ok;
}

static matchtype_t match_typeparam_quiet(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  return match_typeparam_pattern(operand, pattern, NULL, false, opt);
}

static matchtype_t is_x_match_typeparam(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if((errorf == NULL) && (union_memo_root != NULL))
    return match_kept(operand, pattern, match_typeparam_quiet, opt);

  return match_typeparam_pattern(operand, pattern, errorf, report_reject, opt);
}

// Returns the bound of the type parameter at the right end of `arrow` as a new
// type, with nested unions flattened, if it's known and has_choices is true for
// it or for a member of it. Otherwise returns NULL.
static ast_t* bound_with_choices(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* param = viewpoint_right_end(arrow);

  if(ast_id(param) != TK_TYPEPARAMREF)
    return NULL;

  ast_t* bound = known_bound(param, opt);

  if(bound == NULL)
    return NULL;

  if(has_choices(bound))
    return bound;

  ast_t* flat = typealias_flatten(bound);

  if(flat != NULL)
  {
    ast_free_unattached(bound);
    bound = flat;
  }

  if(ast_id(bound) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(bound); child != NULL;
      child = ast_sibling(child))
    {
      if(has_choices(child))
        return bound;
    }
  }

  ast_free_unattached(bound);
  return NULL;
}

// Matches `operand` against `pattern`, a viewpoint on a type parameter with the
// bound `bound` (see bound_with_choices).
static matchtype_t match_arrow_choices(ast_t* operand, ast_t* pattern,
  ast_t* bound, errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    // A member can be a subtype of the pattern when the union isn't.
    case TK_UNIONTYPE:
      return is_union_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);

      if(unfolded == NULL)
        return MATCHTYPE_REJECT;

      matchtype_t ok = match_arrow_choices(unfolded, pattern, bound, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  // The bound doesn't say that both sides can have the same type parameter, so
  // compare them as types first.
  if(is_subtype(operand, pattern, NULL, opt))
    return MATCHTYPE_ACCEPT;

  return is_x_match_bound(operand, bound, pattern, errorf, report_reject, opt);
}

static matchtype_t match_arrow_pattern(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // forall K' in S . T1{S |-> K'} match (T2->T3){S |-> K'}
  // ---
  // T1 match T2->T3
  //
  // T1 match lowerbound(T2->T3)   (when no open viewpoint variable remains)
  // ---
  // T1 match T2->T3
  //
  // T1 <: (T2->T3)
  // ---
  // T1 match T2->T3
  //
  // forall K' in S . T1{X |-> K'} match (T2->T3){X |-> K'}   (X in T3)
  // ---
  // T1 match T2->T3
  matchtype_t ok;

  if(match_reify_arrow(operand, pattern, false, &ok, errorf, report_reject,
    opt))
    return ok;

  int saved = mode_enter(MODE_VIEWPOINT | MODE_TUPLES_CHECKED);
  ast_t* pattern_lower = viewpoint_lower(pattern, opt);
  match_indet_t pair;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));

  ok = (pattern_lower == NULL) ? MATCHTYPE_DENY_CAP :
    is_x_match_bound(operand, pattern_lower, NULL, NULL, false, opt);

  indet_scope_end(scope, &pair);

  // The members of the lower bound have the capabilities that a viewpoint gives
  // each of them, so they don't say which types an intersection allows. Those
  // are seen through the viewpoint one by one instead.
  ast_t* choices = (ok != MATCHTYPE_REJECT) ?
    bound_with_choices(pattern, opt) : NULL;

  if(choices != NULL)
    match_indet_clear(&pair);
  else
    match_indet_move(&match_indet, &pair);

  if(choices != NULL)
    ok = match_arrow_choices(operand, pattern, choices, errorf, report_reject,
      opt);
  else if((ok == MATCHTYPE_DENY_CAP) &&
    accepts_each_instance(operand, pattern, false, opt))
    ok = MATCHTYPE_ACCEPT;
  else if(pattern_lower == NULL)
    ok = arrow_null_bound_result(operand, pattern, false, errorf,
      report_reject, opt);
  else if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
    is_x_match_bound(operand, pattern_lower, NULL, errorf, report_reject, opt);

  ast_free_unattached(choices);
  ast_free_unattached(pattern_lower);
  match_mode = saved;

  if((ok == MATCHTYPE_ACCEPT) &&
    !typeparam_tuples_match(operand, pattern, errorf, opt))
    return MATCHTYPE_DENY_CAP;

  return ok;
}

static matchtype_t match_arrow_quiet(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  return match_arrow_pattern(operand, pattern, NULL, false, opt);
}

static matchtype_t is_x_match_arrow(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if((errorf == NULL) && (union_memo_root != NULL))
    return match_kept(operand, pattern, match_arrow_quiet, opt);

  return match_arrow_pattern(operand, pattern, errorf, report_reject, opt);
}

static matchtype_t is_x_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(pattern) == TK_DONTCARETYPE)
    return MATCHTYPE_ACCEPT;

  switch(ast_id(pattern))
  {
    case TK_UNIONTYPE:
      return is_x_match_union(operand, pattern, errorf, report_reject, opt);

    case TK_ISECTTYPE:
      return is_x_match_isect(operand, pattern, errorf, report_reject, opt);

    case TK_TUPLETYPE:
      return is_x_match_tuple(operand, pattern, errorf, report_reject, opt);

    case TK_NOMINAL:
      return is_x_match_nominal(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEPARAMREF:
      return is_x_match_typeparam(operand, pattern, errorf, report_reject,
        opt);

    case TK_ARROW:
      return is_x_match_arrow(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(pattern);
      if(unfolded == NULL)
        return MATCHTYPE_REJECT;

      matchtype_t ok = is_x_match_x(operand, unfolded, errorf, report_reject,
        opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
      return MATCHTYPE_DENY_CAP;

    default:
      pony_assert(0);
      return MATCHTYPE_DENY_CAP;
  }
}

matchtype_t is_matchtype(ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt)
{
  return is_x_match_x(operand, pattern, errorf, true, opt);
}

matchtype_t is_extractable(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  indet_scope_t scope = indet_scope_begin(true);
  match_mode |= MODE_EXTRACTABLE;
  matchtype_t r = match_quiet(operand, pattern, opt);
  indet_scope_end(scope, indet);
  return r;
}

matchtype_t is_extractable_subtype_only(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  int saved = mode_enter(MODE_SUBTYPE_ONLY | MODE_EXTRACTABLE);
  matchtype_t r = match_quiet(operand, pattern, opt);
  match_mode = saved;
  return r;
}

matchtype_t is_matchtype_with_consumed_pattern(ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt)
{
  ast_t* consumed_pattern = consume_binding_type(pattern, opt);
  if (consumed_pattern == NULL)
  {
    if((errorf != NULL) && is_binding_type_maybe_unique_only(pattern, opt))
    {
      ast_error_frame(errorf, pattern,
        "the pattern type, or an element of it, is iso^ or trn^ for some "
        "type arguments or receiver, and a pattern can't have such a type");
    }

    return MATCHTYPE_DENY_EPH;
  }

  matchtype_t rslt = is_x_match_x(operand, consumed_pattern, errorf, true, opt);

  // TODO discuss with joe
  if (consumed_pattern != pattern)
    ast_free_unattached(consumed_pattern);

  return rslt;
}

static matchtype_t matchtype_codegen(ast_t* operand, ast_t* pattern,
  bool consume_pattern, match_indet_t* indet, pass_opt_t* opt)
{
  indet_scope_t scope = indet_scope_begin(true);
  matchtype_t r = consume_pattern ?
    is_matchtype_with_consumed_pattern(operand, pattern, NULL, opt) :
    is_matchtype(operand, pattern, NULL, opt);
  indet_scope_end(scope, indet);

  // The expression pass rejects a pattern whose type can be iso^ or trn^ for
  // some type argument that its constraint allows.
  pony_assert(r != MATCHTYPE_DENY_EPH);
  return r;
}

matchtype_t is_matchtype_codegen(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  return matchtype_codegen(operand, pattern, true, indet, opt);
}

matchtype_t is_matchtype_codegen_direct(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  return matchtype_codegen(operand, pattern, false, indet, opt);
}
