#include "matchtype.h"
#include "cap.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "ponyassert.h"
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
  // Set while is_extractable, is_matchtype_codegen, or
  // is_matchtype_codegen_direct runs. Only then does match_indet_note record a
  // pair, so a recorded pair always has a caller that reads it and frees it.
  MODE_RECORD = 1 << 0,

  // Set while is_extractable_subtype_only runs. The match of two nominal types
  // then uses only subtype checks, and never could_overlap.
  // TODO(#8086): remove with that function.
  MODE_SUBTYPE_ONLY = 1 << 1,

  // Set while is_matchtype_some_value or is_matchtype_some_value_direct runs.
  // A denial then says that the pattern can't safely take the values of one
  // part of a type, and not that the whole match is denied:
  //
  // - Union: a member that accepts wins over one that denies.
  // - Intersection operand: a value has every member's type, so the pattern
  //   can take it through one member that accepts, unless another member
  //   rejects, which proves that no value can match.
  // - Alias check of a tuple's elements: a union passes with one member that
  //   can alias the other element. Each pair of elements is checked on its
  //   own, so this can accept a pattern that can take no value.
  // - Tuple, and intersection pattern: every part must accept, as always.
  MODE_SOME_VALUE = 1 << 2,

  // Set while is_extractable or is_extractable_subtype_only runs. See
  // is_extractable for what it changes.
  MODE_EXTRACTABLE = 1 << 3,

  // The operand or the pattern of an enclosing match is a viewpoint.
  MODE_VIEWPOINT = 1 << 4,

  // The pattern is in the constraint of a type parameter. Not set if the
  // operand is a type parameter seen through a viewpoint, and each capability
  // that it can have fits each one that the pattern's type parameter can have.
  // See can_be_other_part.
  MODE_PARAM_PART = 1 << 5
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
//   union_member_covered).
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
  bool some = in_mode(MODE_SOME_VALUE);

  switch(r)
  {
    case MATCHTYPE_DENY_CAP: return some ? 1 : 2;
    case MATCHTYPE_ACCEPT: return some ? 2 : 1;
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

// Matches each member of a union, which is `operand` if `split_operand` and
// `pattern` otherwise, against the other type. A union pattern goes through
// match_union_pattern instead, unless it is a bound (see is_x_match_bound).
static matchtype_t match_union(ast_t* operand, ast_t* pattern,
  bool split_operand, pass_opt_t* opt)
{
  matchtype_t ok = MATCHTYPE_REJECT;

  for(ast_t* child = ast_child(split_operand ? operand : pattern);
    (child != NULL) && !union_done(ok); child = ast_sibling(child))
  {
    union_add(&ok, match_quiet(split_operand ? child : operand,
      split_operand ? pattern : child, opt));
  }

  return ok;
}

#define ISECT_RANK_REJECT 2

// Which member's result is the result of an intersection: the one with the
// highest rank. A rejection always wins because a value of an intersection
// has every member's type, so one disjoint member proves no value can match.
// `split_operand` is as match_isect takes it.
static int isect_rank(matchtype_t r, bool split_operand)
{
  bool any_accept = (in_mode(MODE_SOME_VALUE) || in_mode(MODE_EXTRACTABLE)) &&
    split_operand;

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

// Matches each member of an intersection, which is `operand` if
// `split_operand` and `pattern` otherwise, against the other type. A member
// that rejects makes the result a rejection. Otherwise every member must
// accept, except for an intersection operand in MODE_SOME_VALUE or
// MODE_EXTRACTABLE where any accepting member suffices.
static matchtype_t match_isect(ast_t* operand, ast_t* pattern,
  bool split_operand, pass_opt_t* opt)
{
  isect_acc_t acc = isect_acc_init();

  for(ast_t* child = ast_child(split_operand ? operand : pattern);
    (child != NULL) && !acc.settled; child = ast_sibling(child))
  {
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
  matchtype_t ok = match_union(operand, pattern, true, opt);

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
      if(match_quiet(child, pattern, opt) == ok)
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

static bool contains_typeparam(ast_t* ast);

// Whether `type` depends on a type argument or on the capability of the
// receiver. Code generation knows both, and checks such a match again.
static bool is_open_type(ast_t* type)
{
  return contains_typeparam(type) || type_contains_thistype(type);
}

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

// Replaces each leaf of `type` that can't match the empty interface `top`,
// such as a \nosupertype\ class, a struct or a bare type, with a copy of
// `top`. A leaf is an element that isn't a tuple or a union, reached through
// tuples and unions. This is the design's `_` substitution for an empty
// interface (Union-member coverage): every element of a tuple that `top`
// holds matches `top`, so a leaf replaced by `top` instead of `_` gives the
// same overlap with `top`.
static void replace_unmatchable_leaves(ast_t* type, ast_t* top, pass_opt_t* opt)
{
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    switch(ast_id(child))
    {
      case TK_TUPLETYPE:
      case TK_UNIONTYPE:
        replace_unmatchable_leaves(child, top, opt);
        break;

      case TK_DONTCARETYPE:
        break;

      default:
      {
        // Whether the leaf can match depends on the types alone, so the
        // exceptions of is_extractable don't apply.
        int saved = match_mode;
        match_mode &= ~MODE_EXTRACTABLE;

        if(match_quiet(child, top, opt) == MATCHTYPE_REJECT)
          ast_replace(&child, ast_dup(top));

        match_mode = saved;
        break;
      }
    }

    child = next;
  }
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
  COVER_NONE,    // It covers no member.
  COVER_CHECK    // The member's own type decides.
} cover_t;

// The part of covers that doesn't depend on the member. Never returns
// COVER_UNKNOWN.
static cover_t operand_cover(ast_t* operand, ast_t* coverer,
  cover_stop_t* stop, pass_opt_t* opt)
{
  if(cover_subtype(operand, coverer, false, stop, opt))
    return COVER_ALL;

  if(is_open_type(coverer))
    return COVER_NONE;

  return cover_subtype(operand, coverer, true, stop, opt) ? COVER_ALL :
    COVER_CHECK;
}

// Returns true only when every value of `operand` that matches `member` also
// matches `coverer`, ignoring capabilities as a runtime type check does.
// `cover` is the result of operand_cover for `operand` and `coverer`.
//
// That holds when every runtime type that matches `operand` matches `coverer`,
// or when every runtime type that matches `member` matches `coverer`. A
// runtime match on a tuple taken out of an empty interface checks it element
// by element, so a value can match the leading elements of a tuple `member`
// whose later leaf can't match the interface, and the design reads that leaf
// as `_`. For a tuple or union `member`, the second check is therefore made
// only when `operand` can't hold an empty interface (see may_hold_top_type).
// When `operand` is an empty interface, each leaf of `member` that can't
// match it is replaced by `operand` first (see replace_unmatchable_leaves),
// and the result must be within both `operand` and `coverer`. Otherwise the
// check fails. Splitting a union operand (see match_union_pattern) then checks
// an empty interface member on its own, but one inside a tuple isn't split
// out.
//
// With capabilities ignored, a type parameter as a supertype is compared with
// its constraint, and a type within the constraint need not be within every
// type the parameter can be bound to. A `this` viewpoint varies with the
// receiver capability in the same way. So no check here that ignores
// capabilities has a coverer with a type parameter or a `this` viewpoint as
// its supertype. A viewpoint on an empty-interface `operand` changes only its
// capability, so a check against `operand` stays exact. A `member` with a type
// parameter can be bound to a union or a tuple, so it is checked as one would
// be, except that with an empty-interface `operand` it doesn't count as
// covered.
//
// `stop` gets the first pair of types whose subtype check stopped at its
// guard (see cover_subtype).
static bool covers(cover_t cover, ast_t* operand, ast_t* member,
  ast_t* coverer, cover_stop_t* stop, pass_opt_t* opt)
{
  if(cover != COVER_CHECK)
    return cover == COVER_ALL;

  ast_t* shape = member;

  if(ast_id(member) == TK_TYPEALIASREF)
  {
    shape = typealias_unfold(member);

    if(shape == NULL)
      return false;
  }

  bool ok;
  bool shaped = (ast_id(shape) == TK_TUPLETYPE) ||
    (ast_id(shape) == TK_UNIONTYPE);
  bool generic = contains_typeparam(shape);

  if((!shaped && !generic) || !may_hold_top_type(operand, opt))
  {
    ok = cover_subtype(shape, coverer, true, stop, opt);
  } else if(!generic && is_top_type(operand, true, opt)) {
    ast_t* overlap = ast_dup(shape);
    replace_unmatchable_leaves(overlap, operand, opt);
    ok = cover_subtype(overlap, operand, true, stop, opt) &&
      cover_subtype(overlap, coverer, true, stop, opt);
    ast_free_unattached(overlap);
  } else {
    ok = false;
  }

  if(shape != member)
    ast_free_unattached(shape);

  return ok;
}

// What a match of one operand has found about a member of a union pattern. Each
// part is computed when it is first needed, and once.
typedef struct member_t
{
  // The result of matching the operand against the member, or -1.
  int result;

  // What operand_cover gives for the member as a coverer, and the first pair
  // on which it stopped.
  cover_t cover;
  cover_stop_t stop;
} member_t;

static member_t* members_new(ast_t* pattern, size_t* count)
{
  *count = ast_childcount(pattern);
  member_t* members = (member_t*)ponyint_pool_alloc_size(
    *count * sizeof(member_t));

  for(size_t i = 0; i < *count; i++)
  {
    members[i].result = -1;
    members[i].cover = COVER_UNKNOWN;
    members[i].stop.sub = NULL;
    members[i].stop.super = NULL;
  }

  return members;
}

static void cover_stop_clear(cover_stop_t* stop)
{
  if(stop->sub == NULL)
    return;

  ast_free_unattached(stop->sub);
  ast_free_unattached(stop->super);
}

static void members_free(member_t* members, size_t count)
{
  for(size_t i = 0; i < count; i++)
    cover_stop_clear(&members[i].stop);

  ponyint_pool_free_size(count * sizeof(member_t), members);
}

static matchtype_t member_result(member_t* m, ast_t* operand, ast_t* member,
  pass_opt_t* opt)
{
  if(m->result < 0)
    m->result = (int)match_quiet(operand, member, opt);

  return (matchtype_t)m->result;
}

// Whether another member of the union `pattern` covers `member` for `operand`:
// `operand` matches that member, and that member covers `member` (see covers).
// A value bound through the union then holds what the covering member allows,
// and a later match on it checks every member of the union, the covering one
// included. `members` has an entry for each member of `pattern`.
//
// When no member covers `member` and a subtype check for one of them stopped
// at its guard, sets `*stopped` and records the pair with match_indet_note.
static bool union_member_covered(ast_t* operand, ast_t* pattern,
  ast_t* member, member_t* members, bool* stopped, pass_opt_t* opt)
{
  cover_stop_t own = {NULL, NULL};
  const cover_stop_t* first = NULL;
  bool covered = false;
  member_t* m = members;

  for(ast_t* coverer = ast_child(pattern); !covered && (coverer != NULL);
    coverer = ast_sibling(coverer), m++)
  {
    if(member_result(m, operand, coverer, opt) != MATCHTYPE_ACCEPT)
      continue;

    if(m->cover == COVER_UNKNOWN)
      m->cover = operand_cover(operand, coverer, &m->stop, opt);

    covered = covers(m->cover, operand, member, coverer, &own, opt);

    if((first == NULL) && (m->stop.sub != NULL))
      first = &m->stop;
    else if((first == NULL) && (own.sub != NULL))
      first = &own;
  }

  if(!covered && (first != NULL))
  {
    *stopped = true;
    match_indet_note(first->sub, first->super);
  }

  cover_stop_clear(&own);
  return covered;
}

// Whether a capability denial on `member` of the union `pattern` doesn't
// count, because another member covers it. `members` and `stopped` are as
// union_member_covered takes them.
static bool deny_is_covered(matchtype_t r, ast_t* operand, ast_t* pattern,
  ast_t* member, member_t* members, bool* stopped, pass_opt_t* opt)
{
  return (r == MATCHTYPE_DENY_CAP) && union_member_covered(operand, pattern,
    member, members, stopped, opt);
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

// The first element of the tuple `type`, searching nested tuples, that is a
// type alias or, unless `alias_only`, a union; NULL if there is none.
static ast_t* first_element_to_split(ast_t* type, bool alias_only)
{
  for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
  {
    switch(ast_id(elem))
    {
      case TK_UNIONTYPE:
        if(!alias_only)
          return elem;
        break;

      case TK_TYPEALIASREF:
        return elem;

      case TK_TUPLETYPE:
      {
        ast_t* found = first_element_to_split(elem, alias_only);

        if(found != NULL)
          return found;
        break;
      }

      default: {}
    }
  }

  return NULL;
}

// Whether match_union_alternatives can split or unfold `operand`: a union, a
// type alias, or a tuple with such an element.
static bool has_alternatives(ast_t* operand)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
    case TK_TYPEALIASREF:
      return true;

    case TK_TUPLETYPE:
      return first_element_to_split(operand, false) != NULL;

    default: {}
  }

  return false;
}

// Matches `operand` against each member of the union `pattern`. A capability
// denial on a member that another member covers doesn't count.
static matchtype_t match_union_members(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  size_t count;
  member_t* members = members_new(pattern, &count);
  matchtype_t ok = MATCHTYPE_REJECT;
  member_t* m = members;

  for(ast_t* child = ast_child(pattern); (child != NULL) && !union_done(ok);
    child = ast_sibling(child), m++)
  {
    matchtype_t r = member_result(m, operand, child, opt);
    bool stopped = false;

    // With MODE_SOME_VALUE, a covered denial can't change the result: the
    // member that covers it accepts.
    if(in_mode(MODE_SOME_VALUE) || !deny_is_covered(r, operand, pattern,
      child, members, &stopped, opt))
      union_add(&ok, r);
  }

  members_free(members, count);
  return ok;
}

// A tuple of many element unions has as many alternatives as the product of
// their sizes, and nested type aliases can unfold to a tuple of exponential
// size. walk_alternatives stops past this many alternatives and unfolded
// aliases together. every_choice_settled stops past this many choices.
#define MAX_OPERAND_SPLIT_STEPS 256

typedef enum
{
  WALK_DONE,
  WALK_ENDED, // No later alternative can change the result.
  WALK_LIMIT  // The budget ran out, or an alias didn't unfold.
} walk_t;

typedef struct split_match_t
{
  ast_t* pattern;
  ast_t** denied;
  matchtype_t result;
  pass_opt_t* opt;
} split_match_t;

static bool match_reify_arrow(ast_t* operand, ast_t* pattern,
  bool arrow_is_operand, matchtype_t* result, errorframe_t* errorf,
  bool report_reject, pass_opt_t* opt);

static matchtype_t eval_reified_pair(ast_t* r_operand, ast_t* r_pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt);

// Adds the result for one alternative to `m`. Returns false when no later
// alternative can change it.
static bool match_alternative(ast_t* alternative, split_match_t* m)
{
  matchtype_t r;

  if((ast_id(alternative) != TK_ARROW) ||
    !match_reify_arrow(alternative, m->pattern, true, &r, NULL, false, m->opt))
    r = match_union_members(alternative, m->pattern, m->opt);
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

// Calls match_alternative for each type that a value of `operand` can have:
// splits unions, unfolds type aliases and distributes tuples over the unions in
// their elements, so ((A | B), C) gives (A, C) and (B, C). `budget` counts down
// the alternatives left to visit and the aliases left to unfold.
static walk_t walk_alternatives(ast_t* operand, size_t* budget,
  split_match_t* m)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
    {
      walk_t w = WALK_DONE;

      for(ast_t* child = ast_child(operand);
        (w == WALK_DONE) && (child != NULL); child = ast_sibling(child))
        w = walk_alternatives(child, budget, m);

      return w;
    }

    case TK_TYPEALIASREF:
    {
      if(*budget == 0)
        return WALK_LIMIT;

      (*budget)--;
      ast_t* unfolded = typealias_unfold(operand);

      if(unfolded == NULL)
        return WALK_LIMIT;

      walk_t w = walk_alternatives(unfolded, budget, m);
      ast_free_unattached(unfolded);
      return w;
    }

    case TK_TUPLETYPE:
    {
      ast_t* elem = first_element_to_split(operand, false);

      if(elem == NULL)
        break;

      ast_t* copy = ast_dup(operand);
      walk_t w = WALK_DONE;

      if(first_element_to_split(operand, true) != NULL)
      {
        // Unfold every alias element before splitting any union, so that each
        // alias element is unfolded once and not once per alternative.
        ast_t* slot;

        while((slot = first_element_to_split(copy, true)) != NULL)
        {
          ast_t* unfolded = NULL;

          if(*budget > 0)
          {
            (*budget)--;
            unfolded = typealias_unfold(slot);
          }

          if(unfolded == NULL)
          {
            ast_free_unattached(copy);
            return WALK_LIMIT;
          }

          ast_replace(&slot, unfolded);
        }

        w = walk_alternatives(copy, budget, m);
      } else {
        // The copy has the same shape, so its first element to split is the
        // one to replace.
        ast_t* slot = first_element_to_split(copy, false);

        for(ast_t* child = ast_child(elem);
          (w == WALK_DONE) && (child != NULL); child = ast_sibling(child))
        {
          ast_replace(&slot, child);
          w = walk_alternatives(copy, budget, m);
        }
      }

      ast_free_unattached(copy);
      return w;
    }

    default: {}
  }

  if(*budget == 0)
    return WALK_LIMIT;

  (*budget)--;
  return match_alternative(operand, m) ? WALK_DONE : WALK_ENDED;
}

// Matches each type that a value of `operand` can have (see
// walk_alternatives) against the union `pattern`. The results combine as the
// members of a union do. Sets `*limited` and denies when the walk stops at its
// limit. If `denied` is not NULL, it points to NULL, and it gets a copy of the
// first alternative that gives the result, when that is a denial.
static matchtype_t match_union_alternatives(ast_t* operand, ast_t* pattern,
  ast_t** denied, bool* limited, pass_opt_t* opt)
{
  size_t budget = MAX_OPERAND_SPLIT_STEPS;
  split_match_t m = {pattern, denied, MATCHTYPE_REJECT, opt};
  *limited = walk_alternatives(operand, &budget, &m) == WALK_LIMIT;

  return *limited ? MATCHTYPE_DENY_CAP : m.result;
}

// A result of match_union_pattern. The operand is a copy, compared with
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
  matchtype_t result;
  match_indet_t indet;
} union_memo_entry_t;

static size_t union_memo_hash(union_memo_entry_t* e)
{
  return e->hash;
}

static bool union_memo_cmp(union_memo_entry_t* a, union_memo_entry_t* b)
{
  if((a->hash != b->hash) || (a->mode != b->mode) ||
    (a->pattern_node != b->pattern_node))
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

// The outermost union-pattern match in progress on this thread. Its results
// are kept until it ends: the alternatives of a split operand share most of
// their elements, and the matcher matches those elements against each nested
// union pattern, at each level of the pattern. matchtype_keep_results starts a
// longer scope, for several matches. union_memo_root is the match's pattern,
// the node that matchtype_keep_results made, or NULL when no scope is in
// progress. union_memo holds the recorded results, or NULL before the first is
// recorded.
static __pony_thread_local ast_t* union_memo_root = NULL;
static __pony_thread_local union_memo_t* union_memo = NULL;

static __pony_thread_local size_t union_match_count = 0;

#ifndef PONY_NDEBUG
static __pony_thread_local bool union_memo_checking = false;
#endif

// Starts a scope for union-pattern results unless one is in progress. Returns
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

static matchtype_t match_union_pattern_impl(ast_t* operand, ast_t* pattern,
  ast_t** denied, pass_opt_t* opt);

// Matches `operand` against the union `pattern`. A member can cover another
// for some types the operand can have and not for others, so when a member is
// denied for the whole operand, each of those types is matched on its own.
// `denied` is as match_union_alternatives takes it.
static matchtype_t match_union_pattern(ast_t* operand, ast_t* pattern,
  ast_t** denied, pass_opt_t* opt)
{
  bool owner = union_memo_begin(pattern);

  // Within a scope, only the match that starts it uses the root pattern, so a
  // result for that pattern would never be reused. The error report needs the
  // denied alternative, which isn't recorded.
  if((pattern == union_memo_root) || (denied != NULL))
  {
    matchtype_t ok = match_union_pattern_impl(operand, pattern, denied, opt);
    union_memo_end(owner);
    return ok;
  }

  // A scope starts with its root pattern, so this call doesn't end it.
  pony_assert(!owner);

  bool in_root = in_union_memo_root(pattern);

  // A recorded result must be what match_union_pattern_impl would compute
  // again. The key holds each input that can differ between two calls in one
  // scope: the operand, the pattern and match_mode. Other state that the
  // computation reads, such as opt->check.frame and the work limit that a test
  // sets for could_overlap, is the same for the whole scope. A new input that
  // can change within a scope belongs in match_mode or in the key.
  union_memo_entry_t key;
  key.operand = operand;
  key.pattern_node = in_root ? pattern : NULL;
  key.pattern_copy = in_root ? NULL : pattern;
  key.mode = match_mode;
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
    // Compute the result again to find an input missing from the key. Results
    // for nested union patterns are reused inside this computation without a
    // check, so each check costs about one computation. It finds a missing
    // input only where the input changes this call's result outside its
    // nested union patterns. Its matches don't add to union_match_count.
    if(!union_memo_checking)
    {
      size_t count = union_match_count;
      union_memo_checking = true;
      indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
      matchtype_t fresh = match_union_pattern_impl(operand, pattern, NULL,
        opt);
      match_indet_t indet;
      indet_scope_end(scope, &indet);
      union_memo_checking = false;
      union_match_count = count;
      pony_assert(fresh == recorded);
      pony_assert(indet.set == e->indet.set);
      match_indet_clear(&indet);
    }
#endif

    // The result rests on the same pair each time.
    if(e->indet.set)
      match_indet_note(e->indet.operand, e->indet.pattern);

    return recorded;
  }

  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = match_union_pattern_impl(operand, pattern, NULL, opt);
  match_indet_t indet;
  indet_scope_end(scope, &indet);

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
  e->result = ok;
  e->indet = indet;
  union_memo_put(union_memo, e);
  return ok;
}

size_t matchtype_union_match_count(void)
{
  return union_match_count;
}

static matchtype_t match_union_pattern_impl(ast_t* operand, ast_t* pattern,
  ast_t** denied, pass_opt_t* opt)
{
  union_match_count++;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = match_union_members(operand, pattern, opt);
  match_indet_t whole;
  indet_scope_end(scope, &whole);

  // A type parameter can be bound to a union, which code generation splits
  // into alternatives that the generic operand doesn't contain, and past
  // MAX_OPERAND_SPLIT_STEPS that split is denied. gen_match in genmatch.c
  // runs this check again on the reified types, and a worse result there drops
  // the case or is a compile error. So an operand with a type parameter isn't
  // split. With MODE_SOME_VALUE, a split would give the same result:
  // is_x_match_x has taken the operand's unions apart, or does so for each
  // tuple element.
  bool limited = true;

  if(!in_mode(MODE_SOME_VALUE) && (ok == MATCHTYPE_DENY_CAP) &&
    has_alternatives(operand) && !contains_typeparam(operand))
    ok = match_union_alternatives(operand, pattern, denied, &limited, opt);

  // A split that visits every alternative replaces the result for the whole
  // operand, and so the pair that it rests on.
  if(limited)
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

static matchtype_t is_x_match_union(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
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
  ast_t* denied = NULL;
  indet_scope_t scope = indet_scope_begin(in_mode(MODE_RECORD));
  matchtype_t ok = match_union_pattern(operand, pattern,
    (errorf != NULL) ? &denied : NULL, opt);
  match_indet_t unsplit;
  indet_scope_end(scope, &unsplit);

  if((ok == MATCHTYPE_DENY_CAP) && !in_mode(MODE_SOME_VALUE))
  {
    ast_t* r_operand = NULL;
    ast_t* r_pattern = NULL;

    if(reify_open_arrow_in_pair(operand, pattern, &r_operand, &r_pattern, opt))
    {
      match_indet_clear(&unsplit);

      if(denied != NULL)
        ast_free_unattached(denied);

      isect_pattern_operand = outer_operand;
      union_memo_end(owner);
      ok = eval_reified_pair(r_operand, r_pattern, errorf, report_reject, opt);
      ast_free_unattached(r_operand);
      ast_free_unattached(r_pattern);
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
    ast_t* blamed = (denied != NULL) ? denied : operand;
    matchtype_t ignored;

    if((ast_id(blamed) != TK_ARROW) ||
      !match_reify_arrow(blamed, pattern, true, &ignored, errorf,
        report_reject, opt))
    {
      size_t count;
      member_t* members = members_new(pattern, &count);
      member_t* m = members;

      for(ast_t* child = ast_child(pattern);
        child != NULL;
        child = ast_sibling(child), m++)
      {
        matchtype_t r = member_result(m, blamed, child, opt);
        bool stopped = false;

        if(!deny_is_covered(r, blamed, pattern, child, members, &stopped, opt))
        {
          is_x_match_x(blamed, child, errorf, report_reject, opt);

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

      members_free(members, count);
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

  if(denied != NULL)
    ast_free_unattached(denied);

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
    if(match_quiet(operand, child, opt) == ok)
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

  for(ast_t* child = ast_child(members); child != NULL;
    child = ast_sibling(child))
  {
    if(type_same_tree(child, type))
      return;
  }

  ast_append(members, ast_dup(type));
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
  ast_t* choices = ast_child(members);

  while((choices != NULL) && (ast_id(choices) != TK_UNIONTYPE))
    choices = ast_sibling(choices);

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
    ok == MATCHTYPE_DENY_CAP, false, MAX_OPERAND_SPLIT_STEPS, opt};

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

      ast_t* operand_view = viewpoint_full_upper(operand, opt);

      if((operand_view == NULL) || !operand_reaches_union(operand_view, opt))
      {
        if(operand_view != NULL)
          ast_free_unattached(operand_view);

        break;
      }

      if(ast_id(operand_view) == TK_TYPEPARAMREF)
      {
        ast_t* upper = typeparam_upper(operand_view, opt);
        pony_assert(upper != NULL);
        ok = is_typeparam_match_isect(operand, operand_view, upper, pattern,
          errorf, report_reject, opt);
        ast_free_unattached(upper);
      } else {
        ok = is_x_match_x(operand_view, pattern, errorf, report_reject, opt);
      }

      ast_free_unattached(operand_view);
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
    // MODE_SOME_VALUE and MODE_EXTRACTABLE different operand members can match
    // different pattern members.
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

// Whether the capability of `type`, after resolving `!`, can be tag.
static bool cap_can_be_tag(ast_t* type)
{
  token_id cap = type_cap(type);
  token_id eph = type_eph(type);
  cap_aliasing(&cap, &eph);

  cap_member_t members[CAP_MEMBERS_MAX];
  int count = cap_members(cap, eph, members);

  for(int i = 0; i < count; i++)
  {
    if(members[i].cap == TK_TAG)
      return true;
  }

  return false;
}

// Capabilities of a fully instantiated leaf type, after resolving `!` and
// stripping `^`. Returns false if they can't be listed.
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
          return type;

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

// `pair` is the two-element tuple type (a, b).
static bool pair_alias_compat(ast_t* pair, pass_opt_t* opt)
{
  ast_t* typeparam = find_cap_set_typeparam(pair);
  ast_t* split = NULL;

  if(typeparam != NULL)
    viewpoint_reifytypeparam_pair(pair, NULL, typeparam, NULL, &split, NULL,
      opt);
  else if(type_contains_thistype(pair))
    split = viewpoint_reifythis(pair, opt);

  if(split != NULL)
  {
    bool ok = true;

    for(ast_t* inst = ast_child(split); ok && (inst != NULL);
      inst = ast_sibling(inst))
      ok = pair_alias_compat(inst, opt);

    ast_free_unattached(split);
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

// #send, #any, and iso! (tag) can be tag, so cap_can_be_tag rejects them
// before the caller reaches this check. Resolve `!` so trn! (box) is not
// treated as unique (and iso! returns false if called directly).
static bool cap_is_unique(ast_t* type)
{
  token_id cap = type_cap(type);
  token_id eph = type_eph(type);
  cap_aliasing(&cap, &eph);

  return (cap == TK_ISO) || (cap == TK_TRN);
}

// Whether every reference that `a` holds can alias every reference that `b`
// holds, when both are taken out of the empty interface `operand`. A tuple
// holds each of its elements, and a union one of its members, so each is
// compared part by part; a union's tuple members are left out when
// is_omitted_tuple_member returns true. An untyped `_` holds nothing. On
// failure, sets `bad_a` and `bad_b` to the first two parts that can't alias,
// or, with MODE_SOME_VALUE, to the last two.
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
      // With MODE_SOME_VALUE, one member of a union is enough.
      bool any = in_mode(MODE_SOME_VALUE) && (ast_id(a) == TK_UNIONTYPE);

      for(ast_t* c = ast_child(a); c != NULL; c = ast_sibling(c))
      {
        if(!is_omitted_tuple_member(operand, a, c, opt) &&
          (parts_alias_compat(operand, c, b, bad_a, bad_b, opt) == any))
          return any;
      }

      return !any;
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
      // With MODE_SOME_VALUE, one member of a union is enough.
      bool any = in_mode(MODE_SOME_VALUE) && (ast_id(b) == TK_UNIONTYPE);

      for(ast_t* c = ast_child(b); c != NULL; c = ast_sibling(c))
      {
        if(!is_omitted_tuple_member(operand, b, c, opt) &&
          (parts_alias_compat(operand, a, c, bad_a, bad_b, opt) == any))
          return any;
      }

      return !any;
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
      bool any = in_mode(MODE_SOME_VALUE);

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!is_omitted_tuple_member(operand, type, m, opt) &&
          (parts_self_compat(operand, m, bad_a, bad_b, opt) == any))
          return any;
      }

      return !any;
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
      "be the same object, and %s and %s can't refer to the same object",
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
    matchtype_t r = is_x_match_x(operand, child, NULL, false, opt);

    if(r == MATCHTYPE_DENY_CAP)
    {
      if(deny_child == NULL)
        deny_child = child;
    } else if((r == MATCHTYPE_REJECT) && (reject_child == NULL)) {
      reject_child = child;
    }
  }

  // A tuple that an element rejects can't be read out of the operand, so
  // is_extractable gets REJECT for it. When it matches
  // ((U32, Any tag) | (String, (U32, NoSup iso))) against
  // (String, (U32, NoSup iso)), it compares Any tag against (U32, NoSup iso).
  // The DENY_CAP below would override the ACCEPT of the other union member.
  if(in_mode(MODE_EXTRACTABLE) && (deny_child == NULL) &&
    (reject_child != NULL))
    return MATCHTYPE_REJECT;

  // A tag is opaque. The garbage collector keeps a tuple's elements alive
  // through a tag but traces them as opaque, so their fields aren't safe to
  // read and the elements can't be read out of the tag. This holds even when an
  // element rejects, because codegen still reads tuple elements to check them.
  if(cap_can_be_tag(operand))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, pattern,
        "%s can't be matched against a tuple: its capability can be tag, and "
        "a tuple's elements can't be read through a tag",
        ast_print_type(operand, opt->strtab));
    }

    return MATCHTYPE_DENY_CAP;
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
  // elements can still run against the iso/trn top type before the rejecting
  // element fails at runtime. is_extractable skips this check (matchtype.h).
  if(!in_mode(MODE_EXTRACTABLE) && cap_is_unique(operand) &&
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
  count = typeparam_keep_permitted_caps(operand, caps, count);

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
    // Without a viewpoint, the match compares the two as one type argument even
    // if they can be different parts of it, and code generation rejects type
    // arguments that make it unsafe (ponylang/ponyc#3956).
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

            ast_t* consumed = consume_type(operand, TK_NONE, true, NULL, opt);

            if(consumed != NULL)
            {
              cap_series_failure_t ignore;

              if(cap_series_compare(consumed, pattern, is_cap_sub_cap_bound,
                &ignore) || cap_series_compare_permitted(consumed, pattern,
                is_cap_sub_cap_bound, &ignore))
                ast_error_frame(errorf, type_cap_pos(operand),
                  EPHEMERAL_CAP_HINT);

              if(consumed != operand)
                ast_free_unattached(consumed);
            }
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

      if((o_eph != TK_ALIASED) &&
        is_cap_sub_cap_bound(o_cap, TK_EPHEMERAL, p_cap, p_eph))
        ast_error_frame(errorf, type_cap_pos(operand), EPHEMERAL_CAP_HINT);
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

  ast_t* operand_upper = typeparam_upper(operand, opt);

  if(operand_upper == NULL)
    return (typeparam_constraint(operand) == NULL) ? MATCHTYPE_ACCEPT :
      MATCHTYPE_REJECT;

  // A typeparam whose bound allows any type could match anything.
  if(typeparam_bound_allows_any_type(operand_upper))
  {
    ast_free_unattached(operand_upper);
    return MATCHTYPE_ACCEPT;
  }

  // Check if the constraint can match the pattern.
  matchtype_t ok = is_x_match_x(operand_upper, pattern, errorf, report_reject,
    opt);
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

          // Prefer reporting a split that consuming doesn't fix so we don't
          // suggest `consume` when another instantiation still fails.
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
    ast_free_unattached(r_operand);
    ast_free_unattached(r_pattern);
    return true;
  }

  ast_t* next = unfold_or_open_arrow(arrow, opt);

  if(next != NULL)
  {
    *result = arrow_is_operand ?
      is_x_match_x(next, pattern, errorf, report_reject, opt) :
      is_x_match_x(operand, next, errorf, report_reject, opt);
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

  // Return DENY_CAP when an empty-interface operand matches a tuple (tuple
  // elements cannot be read through an opaque tag); otherwise reject provably
  // disjoint runtime types.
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
static bool accepts_each_instance(ast_t* operand, ast_t* pattern,
  bool arrow_is_operand, pass_opt_t* opt)
{
  if(is_subtype(operand, pattern, NULL, opt))
    return true;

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
  ast_free_unattached(r_operand);
  ast_free_unattached(r_pattern);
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

static matchtype_t is_x_match_tuple(ast_t* operand, ast_t* pattern,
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
      matchtype_t ok = is_x_match_tuple(unfolded, pattern, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static bool contains_typeparam_walk(ast_t* ast, alias_memo_t** visited)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
    return true;

  if(ast_id(ast) == TK_TYPEALIASREF)
  {
    // An alias body names only the alias's own type parameters, so without
    // one in the type arguments, the expanded alias has none.
    if(!type_has_typeparamref(ast_childidx(ast, 1)))
      return false;

    if(*visited == NULL)
      *visited = alias_memo_create();

    const void* known;

    if(alias_memo_get(*visited, ast, &known))
      return false;

    // The walk returns whether any reachable expansion holds a type parameter,
    // so each distinct reference needs one visit. Recording it before the
    // walk also ends the walk where a reference recurs into itself.
    alias_memo_put(*visited, ast, NULL);
    ast_t* unfolded = typealias_unfold_nested(ast);

    if(unfolded == NULL)
      return false;

    bool r = contains_typeparam_walk(unfolded, visited);
    ast_free_unattached(unfolded);
    return r;
  }

  for(ast_t* child = ast_child(ast); child != NULL;
    child = ast_sibling(child))
  {
    if(contains_typeparam_walk(child, visited))
      return true;
  }

  return false;
}

static bool contains_typeparam(ast_t* ast)
{
  alias_memo_t* visited = NULL;
  bool r = contains_typeparam_walk(ast, &visited);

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

    if((o_eph != TK_ALIASED) &&
      is_cap_sub_cap(o_cap, TK_EPHEMERAL, p_cap, p_eph))
      ast_error_frame(errorf, type_cap_pos(operand), EPHEMERAL_CAP_HINT);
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
  if(is_bare(operand, opt) != is_bare(pattern, opt))
  {
    if(report_reject)
      note_not_subtype(errorf, operand, pattern, operand, pattern, opt);

    return MATCHTYPE_REJECT;
  }

  return check_nominal_cap(operand, pattern, errorf, opt);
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
  // A tuple matches an empty interface only when every element does. Unlike
  // matching a tuple pattern, runtime matching tests one whole-tuple
  // descriptor against the empty interface, so a rejecting element (such as a
  // \nosupertype\ class, struct, or bare type) prevents any runtime match and
  // beats a capability denial on another element.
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

// Matches `operand` against `bound`, the constraint of a type parameter or the
// lower bound of a viewpoint. A union there holds the types the pattern can be
// bound to, not the members of one pattern, so one member doesn't cover
// another: any denial denies.
static matchtype_t is_x_match_bound(ast_t* operand, ast_t* bound,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(bound) != TK_UNIONTYPE)
    return is_x_match_x(operand, bound, errorf, report_reject, opt);

  matchtype_t ok = match_union(operand, bound, false, opt);

  if((ok == MATCHTYPE_DENY_CAP) && (errorf != NULL))
  {
    // Report the member that gave the denial.
    ast_t* child = ast_child(bound);

    while(match_quiet(operand, child, opt) != ok)
      child = ast_sibling(child);

    is_x_match_x(operand, child, errorf, report_reject, opt);
  }

  if((ok == MATCHTYPE_REJECT) && (errorf != NULL) && report_reject)
    is_x_match_x(operand, bound, errorf, report_reject, opt);

  return ok;
}

static matchtype_t is_x_match_typeparam(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = is_x_match_base_typeparam(operand, pattern, errorf,
    report_reject, opt);

  if(ok != MATCHTYPE_REJECT)
    return ok;

  ast_t* pattern_upper = typeparam_upper(pattern, opt);

  if(pattern_upper == NULL)
    return (typeparam_constraint(pattern) == NULL) ? MATCHTYPE_ACCEPT :
      MATCHTYPE_REJECT;

  // A typeparam whose bound allows any type can match anything.
  if(typeparam_bound_allows_any_type(pattern_upper))
  {
    ast_free_unattached(pattern_upper);
    return MATCHTYPE_ACCEPT;
  }

  // Otherwise, match the constraint.
  int saved = mode_enter(MODE_PARAM_PART);

  if((ast_id(operand) == TK_TYPEPARAMREF) && match_has_viewpoint(operand) &&
    every_cap_fits(operand, pattern, opt))
    match_mode &= ~MODE_PARAM_PART;

  ok = is_x_match_bound(operand, pattern_upper, errorf, report_reject, opt);
  match_mode = saved;
  ast_free_unattached(pattern_upper);
  return ok;
}

static matchtype_t is_x_match_arrow(ast_t* operand, ast_t* pattern,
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

  int saved = mode_enter(MODE_VIEWPOINT);
  ast_t* pattern_lower = viewpoint_lower(pattern, opt);

  ok = (pattern_lower == NULL) ? MATCHTYPE_DENY_CAP :
    is_x_match_bound(operand, pattern_lower, NULL, false, opt);

  if((ok == MATCHTYPE_DENY_CAP) &&
    accepts_each_instance(operand, pattern, false, opt))
    ok = MATCHTYPE_ACCEPT;
  else if(pattern_lower == NULL)
    ok = arrow_null_bound_result(operand, pattern, false, errorf,
      report_reject, opt);
  else if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
    is_x_match_bound(operand, pattern_lower, errorf, report_reject, opt);

  ast_free_unattached(pattern_lower);
  match_mode = saved;
  return ok;
}

static matchtype_t is_x_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(pattern) == TK_DONTCARETYPE)
    return MATCHTYPE_ACCEPT;

  if(in_mode(MODE_SOME_VALUE))
  {
    // Match each type that a value can have on its own before splitting a
    // union pattern.
    switch(ast_id(operand))
    {
      case TK_UNIONTYPE:
        return match_union(operand, pattern, true, opt);

      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(operand);

        if(unfolded == NULL)
          return MATCHTYPE_REJECT;

        matchtype_t ok = match_quiet(unfolded, pattern, opt);
        ast_free_unattached(unfolded);
        return ok;
      }

      default: {}
    }
  }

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

static matchtype_t matchtype_some_value(ast_t* operand, ast_t* pattern,
  bool consume_pattern, match_indet_t* indet, pass_opt_t* opt)
{
  int saved = mode_enter(MODE_SOME_VALUE);
  matchtype_t r = matchtype_codegen(operand, pattern, consume_pattern, indet,
    opt);
  match_mode = saved;
  return r;
}

matchtype_t is_matchtype_some_value(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  return matchtype_some_value(operand, pattern, true, indet, opt);
}

matchtype_t is_matchtype_some_value_direct(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  return matchtype_some_value(operand, pattern, false, indet, opt);
}
