#include "matchtype.h"
#include "cap.h"
#include "assemble.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "typeforms.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "ponyassert.h"
#include "alias.h"
#include "overlap.h"
#include "../ast/astbuild.h"
#include "../ast/frame.h"
#include "../../libponyrt/mem/pool.h"
#include "../../libponyrt/ds/hash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Substitution tracked across a single match_typeargs_pairwise walk. When
// the same type parameter appears in more than one position of the two
// typeargs lists being compared, every occurrence must reify to the same
// type; without tracking, Pair[A, A] vs Pair[String, U8] would accept each
// position independently even though no reification of A is both String
// and U8.
//
// The typeparam_root(def) canonicalization keys each binding. The bound
// type is a raw pointer into the AST tree being walked. When a recursive
// call unfolds a type alias — typealias_unfold returns a freshly allocated
// tree — subtrees of that unfolded tree may be bound; the tree therefore
// has to outlive the walk, so subst_keep parks it on the substitution and
// subst_free releases it at the end.
typedef struct
{
  ast_t* def;
  ast_t* type;
} subst_entry_t;

typedef struct
{
  subst_entry_t* entries;
  size_t len;
  size_t cap;
  ast_t** keep;
  size_t keep_len;
  size_t keep_cap;
} subst_t;

static void subst_init(subst_t* s)
{
  s->entries = NULL;
  s->len = 0;
  s->cap = 0;
  s->keep = NULL;
  s->keep_len = 0;
  s->keep_cap = 0;
}

static void subst_free(subst_t* s)
{
  if(s->entries != NULL)
  {
    ponyint_pool_free_size(s->cap * sizeof(subst_entry_t), s->entries);
    s->entries = NULL;
    s->len = 0;
    s->cap = 0;
  }

  if(s->keep != NULL)
  {
    for(size_t i = 0; i < s->keep_len; i++)
      ast_free_unattached(s->keep[i]);

    ponyint_pool_free_size(s->keep_cap * sizeof(ast_t*), s->keep);
    s->keep = NULL;
    s->keep_len = 0;
    s->keep_cap = 0;
  }
}

static ast_t* subst_lookup(subst_t* s, ast_t* def)
{
  if(s == NULL)
    return NULL;

  for(size_t i = 0; i < s->len; i++)
  {
    if(s->entries[i].def == def)
      return s->entries[i].type;
  }

  return NULL;
}

static void subst_bind(subst_t* s, ast_t* def, ast_t* type)
{
  if(s == NULL)
    return;

  // Invariant: callers look up first and only bind on a miss.
  pony_assert(subst_lookup(s, def) == NULL);

  if(s->len == s->cap)
  {
    size_t new_cap = (s->cap == 0) ? 4 : (s->cap * 2);
    size_t old_size = s->cap * sizeof(subst_entry_t);
    size_t new_size = new_cap * sizeof(subst_entry_t);
    s->entries = (subst_entry_t*)ponyint_pool_realloc_size(old_size, new_size,
      s->entries);
    s->cap = new_cap;
  }

  s->entries[s->len].def = def;
  s->entries[s->len].type = type;
  s->len++;
}

static void subst_keep(subst_t* s, ast_t* ast)
{
  if(s == NULL)
  {
    ast_free_unattached(ast);
    return;
  }

  if(s->keep_len == s->keep_cap)
  {
    size_t new_cap = (s->keep_cap == 0) ? 4 : (s->keep_cap * 2);
    size_t old_size = s->keep_cap * sizeof(ast_t*);
    size_t new_size = new_cap * sizeof(ast_t*);
    s->keep = (ast_t**)ponyint_pool_realloc_size(old_size, new_size, s->keep);
    s->keep_cap = new_cap;
  }

  s->keep[s->keep_len++] = ast;
}

// Save/restore checkpoint. Used by compound arm-covering to make each arm
// attempt's bindings transient: one arm's bind must not leak to sibling
// arms (which would spuriously reject `(P | A)` vs `(Q | A)`, where A can
// reify to (P | Q)), and no arm's transient bind persists past the compound
// branch. Restore truncates entries AND frees the extra keep trees; the
// entries added since the checkpoint are the only references to those trees.
typedef struct
{
  size_t entries_len;
  size_t keep_len;
} subst_checkpoint_t;

static subst_checkpoint_t subst_save(subst_t* s)
{
  subst_checkpoint_t cp;

  if(s == NULL)
  {
    cp.entries_len = 0;
    cp.keep_len = 0;
  } else {
    cp.entries_len = s->len;
    cp.keep_len = s->keep_len;
  }

  return cp;
}

static void subst_restore(subst_t* s, subst_checkpoint_t cp)
{
  if(s == NULL)
    return;

  for(size_t i = cp.keep_len; i < s->keep_len; i++)
    ast_free_unattached(s->keep[i]);

  s->keep_len = cp.keep_len;
  s->len = cp.entries_len;
}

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
  // Set while is_extractable or is_matchtype_codegen runs. Only then does
  // match_indet_note record a pair, so a recorded pair always has a caller
  // that reads it and frees it.
  MODE_RECORD = 1 << 0,

  // TODO(#8616): remove with the subtype checks that exist only for a match.
  // Set while is_matchtype_subtype_only or is_extractable_subtype_only runs.
  // The nominal leaves then keep the REJECT of the subtype checks and don't
  // call could_overlap.
  MODE_SUBTYPE_ONLY = 1 << 1,

  // Set while is_matchtype_some_value runs. A denial then says that the
  // pattern can't safely take the values of one part of a type, and not that
  // the whole match is denied:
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

  // Set while the elements of a tuple are matched against an empty interface.
  // Trait and interface capability checks then use the operand's
  // ephemerality. Other matches use TK_EPHEMERAL (ponylang/ponyc#7012).
  MODE_OPERAND_EPH = 1 << 4,

  // Set while a match accepts two types that only a `^` in a type argument
  // keeps apart. See deny_eph_apart. TODO(#8005): remove with that function.
  MODE_EPH_NOT_APART = 1 << 5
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
// - Intersection whose members must all accept (match_every_member): a member
//   that gives the whole's rejection or denial and rests on no pair settles
//   it.
// - Intersection of which any member may accept (match_any_member): a member
//   that accepts and rests on no pair settles it.
// - Tuple against a tuple: it rests on the pairs of the elements up to the
//   first one that doesn't accept, the last that code generation tests.
// - Empty interface against a tuple (is_nominal_match_tuple): it rests on every
//   element's pair, even after an element that decides the result. This can
//   only add an error.
// - Tuple against an empty interface (is_tuple_match_top_type): it rests on the
//   pairs of the elements up to the first one that rejects.
//
// When the members of an intersection give an accept, the result can also rest
// on a pair with the whole intersection (see deny_isect_operand and
// deny_isect_pattern). A pair of a member still counts then, even if the check
// of the whole denies. This can only add an error.
//
// An intersection that isn't settled rests on every member's pair. So while a
// record is kept, a match visits members after the one that gives the result,
// but they don't change the result.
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

// Which member's result is the result of an intersection whose members must
// all accept: the one with the highest rank. `split_operand` is as
// match_every_member takes it.
static int every_member_rank(matchtype_t r, bool split_operand)
{
  bool some = in_mode(MODE_SOME_VALUE) && split_operand;

  switch(r)
  {
    case MATCHTYPE_DENY_CAP: return some ? 0 : 2;
    case MATCHTYPE_REJECT: return some ? 2 : 1;
    case MATCHTYPE_ACCEPT: return some ? 1 : 0;
    case MATCHTYPE_DENY_EPH: break;
  }

  pony_assert(0);
  return 0;
}

// Matches each member of an intersection, which is `operand` if
// `split_operand` and `pattern` otherwise, against the other type. Every
// member must accept: a denial is the result, and without one a member that
// rejects makes the result a rejection. See MODE_SOME_VALUE for the
// exception.
static matchtype_t match_every_member(ast_t* operand, ast_t* pattern,
  bool split_operand, pass_opt_t* opt)
{
  matchtype_t ok = MATCHTYPE_ACCEPT;
  int ok_rank = -1;
  match_indet_t pair = {false, NULL, NULL};
  bool settled = false;

  for(ast_t* child = ast_child(split_operand ? operand : pattern);
    (child != NULL) && !(settled && (ok_rank == 2));
    child = ast_sibling(child))
  {
    match_indet_t indet;
    matchtype_t r = match_with_indet(split_operand ? child : operand,
      split_operand ? pattern : child, &indet, opt);
    int rank = every_member_rank(r, split_operand);

    if(rank > ok_rank)
    {
      ok = r;
      ok_rank = rank;
      settled = false;
    }

    if(!indet.set && (rank == ok_rank) && (r != MATCHTYPE_ACCEPT))
      settled = true;

    match_indet_move(&pair, &indet);
  }

  if(settled)
    match_indet_clear(&pair);
  else
    match_indet_move(&match_indet, &pair);

  return ok;
}

// Matches each member of the intersection `operand` against `pattern`. Any
// member may accept; without one, a denial is the result.
static matchtype_t match_any_member(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  matchtype_t ok = MATCHTYPE_REJECT;
  match_indet_t pair = {false, NULL, NULL};
  bool settled = false;

  for(ast_t* child = ast_child(operand); (child != NULL) && !settled;
    child = ast_sibling(child))
  {
    match_indet_t indet;
    matchtype_t r = match_with_indet(child, pattern, &indet, opt);

    if((r == MATCHTYPE_ACCEPT) || ((ok != MATCHTYPE_ACCEPT) &&
      (union_rank(r) > union_rank(ok))))
      ok = r;

    settled = (r == MATCHTYPE_ACCEPT) && !indet.set;
    match_indet_move(&pair, &indet);
  }

  if(settled)
    match_indet_clear(&pair);
  else
    match_indet_move(&match_indet, &pair);

  return ok;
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

static matchtype_t deny_isect_operand(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt);
static matchtype_t deny_isect_pattern(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt);

static matchtype_t is_isect_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = in_mode(MODE_EXTRACTABLE) ?
    match_any_member(operand, pattern, opt) :
    match_every_member(operand, pattern, true, opt);

  if(ok == MATCHTYPE_ACCEPT)
    return deny_isect_operand(operand, pattern, errorf, opt);

  if(errorf != NULL)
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
    "type aliases, with more than %d iso or trn types in the type arguments of "
    "the two types together, with a recursive type alias that holds an iso or "
    "trn type, and with a generic type whose methods use it with ever larger "
    "type arguments, such as G[W[A]] in G[A]. To compile this, simplify the "
    "types%s%s",
    TYPE_FORMS_MAX, provide, apart);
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

#ifndef PONY_NDEBUG
// TODO(#8616): remove the log with the subtype checks that it compares.
bool matchtype_log_enabled(void)
{
  static __pony_thread_local int enabled = -1;

  if(enabled < 0)
    enabled = (getenv("PONY_OVERLAP_LOG") != NULL) ? 1 : 0;

  return enabled == 1;
}

void matchtype_log_overlap(const char* site, const char* kind,
  const char* outcome, ast_t* operand, ast_t* pattern, pass_opt_t* opt)
{
  if(!matchtype_log_enabled())
    return;

  bool narrowed = (opt->check.frame != NULL) &&
    (opt->check.frame->iftype_body != NULL);
  source_t* source = ast_source(pattern);
  const char* file = ((source != NULL) && (source->file != NULL)) ?
    source->file : "?";

  fprintf(stderr, "overlap-log: site=%s pass=%s kind=%s outcome=%s%s "
    "at=%s:%zu:%zu operand=%s pattern=%s\n", site,
    in_mode(MODE_RECORD) ? "codegen" : "expr", kind, outcome,
    narrowed ? " iftype" : "", file, ast_line(pattern), ast_pos(pattern),
    ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
}

static const char* matchtype_name(matchtype_t r)
{
  switch(r)
  {
    case MATCHTYPE_ACCEPT: return "ACCEPT";
    case MATCHTYPE_REJECT: return "REJECT";
    case MATCHTYPE_DENY_CAP: return "DENY_CAP";
    case MATCHTYPE_DENY_EPH: return "DENY_EPH";
  }

  return "?";
}
#endif

static bool is_struct_type(ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);
  return (def != NULL) && (ast_id(def) == TK_STRUCT);
}

// The result of could_overlap for two nominal types that the subtype checks
// don't relate. The REJECT stands only on OVERLAP_NO.
//
// The match checks need both because neither is enough. The subtype checks can
// fail to relate two types that share a value, and an exemption from the
// capability check needs a proof. But they also relate pairs for which
// could_overlap gives OVERLAP_NO, and accepting those keeps programs that
// already compile. So could_overlap runs only after the subtype checks reject.
// TODO(#8616): let could_overlap decide alone, and remove the subtype checks
// that exist only for a match.
//
// Two types with different definitions give OVERLAP_NO without the call when
// either is a struct or both are concrete: no value has both types.
static overlap_t reject_overlap(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  if(in_mode(MODE_SUBTYPE_ONLY))
    return OVERLAP_NO;

  if((ast_data(operand) != ast_data(pattern)) &&
    (is_struct_type(operand) || is_struct_type(pattern) ||
    is_distinct_concrete_nominal(operand, pattern)))
    return OVERLAP_NO;

  return could_overlap(operand, pattern, opt);
}

// Adds to `errorf`, when it isn't NULL, why a nominal leaf whose types the
// subtype checks don't relate isn't a REJECT: could_overlap gave `overlap`,
// not OVERLAP_NO.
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

// Whether one of two types is a subtype of the other, ignoring capabilities.
// Sets `*stopped` when neither is and a check stopped before it decided.
static bool either_subtype(ast_t* a, ast_t* b, bool* stopped, pass_opt_t* opt)
{
  bool stopped_ab;
  bool stopped_ba;

  if(is_subtype_ignore_cap_noting_guard(a, b, &stopped_ab, opt) ||
    is_subtype_ignore_cap_noting_guard(b, a, &stopped_ba, opt))
    return true;

  *stopped = stopped_ab || stopped_ba;
  return false;
}

// Whether every object that the nominal type `pattern` takes has that type as
// it is written: a class or trait without type arguments. A K[C iso] pattern
// can take a K[C iso^], and an interface can take an object whose methods fit
// in another form. This is also false for a K[U8], which has no other form.
static bool takes_as_written(ast_t* pattern)
{
  return (ast_child(ast_childidx(pattern, 2)) == NULL) &&
    (ast_id((ast_t*)ast_data(pattern)) != TK_INTERFACE);
}

// The check of deny_eph_apart, without its result for a match that the
// capabilities already deny. `forward` is whether to compare the forms of
// `operand` as a subtype of `pattern`, and `reverse` the other way round.
static matchtype_t deny_forms_apart(ast_t* operand, ast_t* pattern,
  bool forward, bool reverse, errorframe_t* errorf, pass_opt_t* opt)
{
  if(in_mode(MODE_EPH_NOT_APART | MODE_SUBTYPE_ONLY) ||
    (!has_type_forms(operand) && !has_type_forms(pattern)))
    return MATCHTYPE_ACCEPT;

  bool stopped = false;
  bool apart = false;

  if(!either_subtype(operand, pattern, &stopped, opt))
  {
    if(is_open_type(operand) || is_open_type(pattern))
    {
      // Code generation checks this pair again, so here only a proof counts.
      // When the check of the types as they are stopped, a check of each form
      // can take as long.
      bool ignored;
      apart = !stopped && ((forward &&
        is_subtype_ignore_cap_any_form(operand, pattern, &ignored, opt)) ||
        (reverse &&
        is_subtype_ignore_cap_any_form(pattern, operand, &ignored, opt)));
      stopped = false;
    } else {
      overlap_t op = !forward ? OVERLAP_NO :
        overlap_any_form_sub(operand, pattern, opt);
      overlap_t po = ((op == OVERLAP_MAYBE) || !reverse) ? OVERLAP_NO :
        overlap_any_form_sub(pattern, operand, opt);
      apart = (op == OVERLAP_MAYBE) || (po == OVERLAP_MAYBE);
      stopped = !apart &&
        ((op == OVERLAP_INDETERMINATE) || (po == OVERLAP_INDETERMINATE));
    }
  }

  if(stopped)
  {
    match_indet_note(operand, pattern);
    note_no_proof(errorf, operand, pattern, OVERLAP_INDETERMINATE, opt);
  } else if(apart && (errorf != NULL)) {
    ast_error_frame(errorf, pattern,
      "only a ^ in a type argument keeps %s and %s from matching, and a ^ "
      "doesn't exist at run time. Write that type argument the same way "
      "everywhere, with or without the ^, also in definitions such as "
      "`class K is T[C iso^]`",
      ast_print_type(operand, opt->strtab),
      ast_print_type(pattern, opt->strtab));
  }

  return (stopped || apart) ? MATCHTYPE_DENY_CAP : MATCHTYPE_ACCEPT;
}

// Returns `r`, the result for two nominal types whose capabilities a match
// checks, or a denial when `r` accepts and only the `^` of an iso^ or a trn^
// keeps the types apart, in their type arguments or in the definitions that
// they use. T[C iso] and T[C iso^] have one runtime descriptor (see
// typeforms.h), so the match would take an object of a class that provides
// T[C iso^] as a T[C iso], and code could then get a second reference to an
// iso. One such pair is accepted: when `pattern` provides `operand` and every
// object that it takes has that type as it is written, the capability check is
// enough. When a check stops before it decides that, the denial rests on this
// pair (see match_indet).
//
// This accepts a pair where one type provides the other as it is written. So it
// doesn't stop every match that a missing `^` in a descriptor makes unsound.
//
// is_extractable doesn't use this: code can hold the object by the type it was
// made with, so the garbage collector must trace it.
//
// TODO(#8005): remove this check when types that differ only in such a `^`
// have different descriptors.
static matchtype_t deny_eph_apart(matchtype_t r, ast_t* operand,
  ast_t* pattern, errorframe_t* errorf, pass_opt_t* opt)
{
  if(r != MATCHTYPE_ACCEPT)
    return r;

  return deny_forms_apart(operand, pattern, true, !takes_as_written(pattern),
    errorf, opt);
}

// deny_eph_apart for two types that a match accepts without a check of their
// type arguments. When one holds a type parameter, its type argument decides,
// so code generation makes the check.
static matchtype_t deny_concrete_eph_apart(matchtype_t r, ast_t* operand,
  ast_t* pattern, errorframe_t* errorf, pass_opt_t* opt)
{
  if(contains_typeparam(operand) || contains_typeparam(pattern))
    return r;

  return deny_eph_apart(r, operand, pattern, errorf, opt);
}

static bool is_interface(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) &&
    (ast_id((ast_t*)ast_data(type)) == TK_INTERFACE);
}

// The check of deny_eph_apart for an intersection operand that `pattern`
// accepts. The members can have the methods of an interface together and not
// alone, so the results for each member don't show that only a `^` keeps the
// types apart. An intersection provides any other type through one member.
static matchtype_t deny_isect_operand(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(!is_interface(pattern))
    return MATCHTYPE_ACCEPT;

  matchtype_t r = deny_forms_apart(operand, pattern, true, false, errorf, opt);

  if((r == MATCHTYPE_DENY_CAP) && (errorf != NULL))
    note_denied(errorf, operand, pattern, opt);

  return r;
}

// Appends a copy of each member of `type` that takes_as_written is true for to
// `members`. Returns whether it is true for all members. `type` is a member of
// an intersection, or an intersection.
static bool members_as_written(ast_t* type, ast_t* members)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      if(!takes_as_written(type))
        return false;

      ast_append(members, ast_dup(type));
      return true;

    case TK_ISECTTYPE:
    {
      bool all = true;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!members_as_written(child, members))
          all = false;
      }

      return all;
    }

    case TK_ARROW:
      return members_as_written(ast_childidx(type, 1), members);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool all = members_as_written(unfolded, members);
      ast_free_unattached(unfolded);
      return all;
    }

    default: {}
  }

  return false;
}

// Whether the intersection `pattern` stays accepted for the interface
// `operand`, as a class or trait without type arguments does (see
// deny_eph_apart). The members that every object has as they are written must
// be all of its members, or provide `operand` in some form, alone or together.
// The other members aren't checked.
static bool isect_takes_as_written(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  ast_t* members = ast_from(pattern, TK_ISECTTYPE);
  bool r = members_as_written(pattern, members);

  if(!r && (ast_child(members) != NULL))
  {
    bool ignored;
    r = is_subtype_ignore_cap_any_form(members, operand, &ignored, opt);
  }

  ast_free_unattached(members);
  return r;
}

// As deny_isect_operand, for an intersection pattern that accepts `operand`.
static matchtype_t deny_isect_pattern(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt)
{
  matchtype_t r = MATCHTYPE_ACCEPT;

  switch(ast_id(operand))
  {
    case TK_NOMINAL:
      if(!is_interface(operand) ||
        in_mode(MODE_EPH_NOT_APART | MODE_SUBTYPE_ONLY) ||
        (!has_type_forms(operand) && !has_type_forms(pattern)) ||
        isect_takes_as_written(operand, pattern, opt))
        return r;

      r = deny_forms_apart(operand, pattern, false, true, errorf, opt);

      if((r == MATCHTYPE_DENY_CAP) && (errorf != NULL))
        note_denied(errorf, operand, pattern, opt);

      return r;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(operand);
        (child != NULL) && ((r == MATCHTYPE_ACCEPT) || in_mode(MODE_RECORD));
        child = ast_sibling(child))
      {
        if(deny_isect_pattern(child, pattern, errorf, opt) != MATCHTYPE_ACCEPT)
          r = MATCHTYPE_DENY_CAP;
      }
      return r;

    // The check ignores the types' own capabilities, so a view gives the same
    // result as the type that is viewed.
    case TK_ARROW:
      return deny_isect_pattern(ast_childidx(operand, 1), pattern, errorf, opt);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      ast_t* type = (ast_id(operand) == TK_TYPEALIASREF) ?
        typealias_unfold(operand) : typeparam_upper(operand, opt);

      if(type == NULL)
        return r;

      r = deny_isect_pattern(type, pattern, errorf, opt);
      ast_free_unattached(type);
      return r;
    }

    // An intersection doesn't provide a tuple.
    default: {}
  }

  return r;
}

// The result of a nominal leaf whose types the subtype checks don't relate
// and for which could_overlap gave `overlap`, not OVERLAP_NO. `r` is the result
// of the capability check. A difference only in `^` can still deny it.
static matchtype_t relaxed_result(matchtype_t r, overlap_t overlap,
  ast_t* operand, ast_t* pattern, errorframe_t* errorf, const char* site,
  pass_opt_t* opt)
{
  pony_assert(overlap != OVERLAP_NO);

  if(overlap == OVERLAP_INDETERMINATE)
    match_indet_note(operand, pattern);

  if(r == MATCHTYPE_DENY_CAP)
    note_no_proof(errorf, operand, pattern, overlap, opt);
  else
    r = deny_eph_apart(r, operand, pattern, errorf, opt);

#ifndef PONY_NDEBUG
  matchtype_log_overlap(site, (overlap == OVERLAP_MAYBE) ?
    "reject/maybe" : "reject/indeterminate", matchtype_name(r), operand,
    pattern, opt);
#else
  (void)site;
#endif

  return r;
}

#ifndef PONY_NDEBUG
// Logs a pair that the subtype checks relate and that could_overlap says no
// value can have. This calls could_overlap only while the log is on.
static void log_accepted_pair(matchtype_t r, ast_t* operand, ast_t* pattern,
  const char* site, pass_opt_t* opt)
{
  if(!matchtype_log_enabled() || in_mode(MODE_SUBTYPE_ONLY) ||
    (could_overlap(operand, pattern, opt) != OVERLAP_NO))
    return;

  matchtype_log_overlap(site, "accept/no", matchtype_name(r), operand,
    pattern, opt);
}
#endif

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
// type the parameter can be bound to. A `this` viewpoint is matched by its
// upper bound in the same way. So no check here that ignores capabilities has
// a coverer with a type parameter or a `this` viewpoint as its supertype. A
// viewpoint on an empty-interface `operand` changes only its capability, so a
// check against `operand` stays exact. A `member` with a type parameter can be
// bound to a union or a tuple, so it is checked as one would be, except that
// with an empty-interface `operand` it doesn't count as covered.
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
// aliases together.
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

// Adds the result for one alternative to `m`. Returns false when no later
// alternative can change it.
static bool match_alternative(ast_t* alternative, split_match_t* m)
{
  matchtype_t r = match_union_members(alternative, m->pattern, m->opt);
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

static matchtype_t is_x_match_union(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // The error report below matches the members again, in the same scope, so
  // it reuses the results of this match.
  bool owner = union_memo_begin(pattern);
  ast_t* denied = NULL;
  matchtype_t ok = match_union_pattern(operand, pattern,
    (errorf != NULL) ? &denied : NULL, opt);

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if(ok == MATCHTYPE_DENY_CAP)
      report_reject = false;

    // When the split found a denied alternative, report the members that fail
    // for that alternative, not for the whole operand.
    ast_t* blamed = (denied != NULL) ? denied : operand;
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

    if(ok == MATCHTYPE_DENY_CAP)
    {
      note_denied(errorf, operand, pattern, opt);
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "%s cannot match any element of %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  if(denied != NULL)
    ast_free_unattached(denied);

  union_memo_end(owner);
  return ok;
}

static matchtype_t is_x_match_isect(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = match_every_member(operand, pattern, false, opt);

  if(ok == MATCHTYPE_ACCEPT)
    return deny_isect_pattern(operand, pattern, errorf, opt);

  if(errorf != NULL)
  {
    if(ok == MATCHTYPE_DENY_CAP)
      report_reject = false;

    for(ast_t* child = ast_child(pattern);
      child != NULL;
      child = ast_sibling(child))
    {
      is_x_match_x(operand, child, errorf, report_reject, opt);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      note_denied(errorf, operand, pattern, opt);
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "%s cannot match every element of %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return ok;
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
    split = viewpoint_reifytypeparam(pair, typeparam, opt);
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

// #send and #any contain iso or trn, but they also contain tag, so
// cap_can_be_tag rejects them before the caller reaches this check. Check the
// raw capability without resolving `!`: is_trait_match_trait treats trn! as
// ephemeral, so trn! still needs pairwise alias checking here.
static bool cap_is_unique(ast_t* type)
{
  switch(type_cap(type))
  {
    case TK_ISO:
    case TK_TRN:
      return true;

    default:
      return false;
  }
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
  // element fails at runtime. is_extractable skips this check. It finds how to
  // trace one element, and a case that fails this check isn't generated. In a
  // trace, the skip can only turn a denial into an accept, which gives a trace
  // that goes into the object and not one that treats it as opaque.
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

static matchtype_t is_typeparam_match_typeparam(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  (void)opt;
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
    if(cap_series_empty(operand) && cap_series_empty(pattern) &&
      !is_cap_star(o_cap) && !is_cap_star(p_cap))
    {
      token_id check_eph = cap_match_operand_eph(o_eph);
      r = is_cap_sub_cap_bound(o_cap, check_eph, p_cap, p_eph) ?
        MATCHTYPE_ACCEPT : MATCHTYPE_DENY_CAP;
    } else {
      // Both stand for the same type argument. For each capability it can
      // have, replay both sides' recorded changes and compare the results.
      cap_series_failure_t fail;

      if(cap_series_compare(operand, pattern, is_cap_sub_cap_bound, true,
        &fail))
      {
        r = MATCHTYPE_ACCEPT;
      } else {
        r = MATCHTYPE_DENY_CAP;

        if(errorf != NULL)
        {
          if(fail.k.cap == TK_NONE)
            ast_error_frame(errorf, pattern,
              "matching %s with %s could violate capabilities: no type "
              "argument has both capabilities",
              ast_print_type(operand, opt->strtab),
              ast_print_type(pattern, opt->strtab));
          else
            ast_error_frame(errorf, pattern,
              "matching %s with %s could violate capabilities: when the "
              "type argument is %s%s, %s%s isn't a bound subcap of %s%s",
              ast_print_type(operand, opt->strtab),
              ast_print_type(pattern, opt->strtab), cap_print(fail.k.cap),
              cap_print(fail.k.eph), cap_print(fail.sub_cap),
              cap_print(fail.sub_eph),
              cap_print(fail.super_cap), cap_print(fail.super_eph));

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

  ast_t* operand_upper = typeparam_upper(operand, opt);

  // An unconstrained typeparam could match anything.
  if(operand_upper == NULL)
    return MATCHTYPE_ACCEPT;

  // Check if the constraint can match the pattern.
  matchtype_t ok = is_x_match_x(operand_upper, pattern, errorf, report_reject,
    opt);
  ast_free_unattached(operand_upper);
  return ok;
}

static bool arrow_leftmost_is_thistype(ast_t* arrow)
{
  ast_t* left = ast_child(arrow);

  while((left != NULL) && (ast_id(left) == TK_ARROW))
    left = ast_child(left);

  return (left != NULL) && (ast_id(left) == TK_THISTYPE);
}

static matchtype_t is_arrow_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // upperbound(this->T1) match T2
  // upperbound((T1->T2)->T3) match T4
  // ---
  // (this->T1) match T2
  // ((T1->T2)->T3) match T4

  // lowerbound(T1->T2) match T3   (T1 not `this` and not an arrow)
  // ---
  // (T1->T2) match T3

  ast_t* operand_view;

  AST_GET_CHILDREN(operand, left, right);

  // An arrow with whole-type steps uses its upper bound too. Its lower bound
  // can be more than any one instantiation gives: the greatest lower bound of
  // iso and val is iso^.
  bool use_upper = arrow_leftmost_is_thistype(operand) ||
    (ast_id(left) == TK_ARROW) || !arrow_mods_empty(operand);

  if(use_upper)
    operand_view = viewpoint_upper(operand, opt);
  else
    operand_view = viewpoint_lower(operand, opt);

  if(operand_view == NULL)
  {
    if(errorf != NULL)
    {
      // Direct `this->X` always has an upper bound.
      pony_assert(ast_id(left) != TK_THISTYPE);

      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities: "
        "the match type has no %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab),
        use_upper ? "upper bounds" : "lower bounds");
    }

    return MATCHTYPE_DENY_CAP;
  }

  matchtype_t ok = is_x_match_x(operand_view, pattern, errorf, report_reject,
    opt);
  ast_free_unattached(operand_view);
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
    ast_t* unfolded = typealias_unfold(ast);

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

// The bindings the walk has already looked through, one byte per subst
// entry: bit 1 for a walk with under_wrapper false, bit 2 for true. subst can
// share a binding between several type parameters, and walking it again finds
// nothing new, because the walk returns as soon as it finds tp_def. A walk
// with under_wrapper true finds everything one with false would, so it covers
// both.
typedef struct
{
  uint8_t* seen;
  size_t len;
} occurs_visited_t;

static bool occurs_seen(occurs_visited_t* v, size_t index, bool under_wrapper)
{
  uint8_t bit = under_wrapper ? 2 : 1;

  if((v->seen[index] & (bit | 2)) != 0)
    return true;

  v->seen[index] |= bit;
  return false;
}

static bool typeparam_occurs_in_walk(subst_t* subst, occurs_visited_t* v,
  ast_t* tp_def, ast_t* other, bool under_wrapper)
{
  if(ast_id(other) == TK_TYPEPARAMREF)
  {
    ast_t* other_def = typeparam_root((ast_t*)ast_data(other));

    if(other_def == tp_def)
      return under_wrapper;

    if(subst == NULL)
      return false;

    for(size_t i = 0; i < subst->len; i++)
    {
      if(subst->entries[i].def != other_def)
        continue;

      if(occurs_seen(v, i, under_wrapper))
        return false;

      return typeparam_occurs_in_walk(subst, v, tp_def,
        subst->entries[i].type, under_wrapper);
    }

    return false;
  }

  if(ast_id(other) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(other);
    if(unfolded == NULL)
      return false;

    bool r = typeparam_occurs_in_walk(subst, v, tp_def, unfolded,
      under_wrapper);
    if(unfolded != other)
      ast_free_unattached(unfolded);
    return r;
  }

  token_id id = ast_id(other);
  bool descend_wrapped = under_wrapper
    || (id == TK_NOMINAL) || (id == TK_TUPLETYPE) || (id == TK_ARROW);

  ast_t* child = ast_child(other);
  while(child != NULL)
  {
    if(typeparam_occurs_in_walk(subst, v, tp_def, child, descend_wrapped))
      return true;

    child = ast_sibling(child);
  }

  return false;
}

// Does the type parameter identified by tp_def appear anywhere inside
// other's structure, under a generative type constructor (a nominal,
// a tuple, or an arrow)?
//
// A pair like A vs Wrap[A] cannot unify: no substitution for A satisfies
// A = Wrap[A] without an infinite type. Direct occurrences in a union or
// intersection arm do NOT count — A vs (A | U8) is satisfied by any
// reification with U8 ⊆ A (e.g. A = (U8 | I32) makes (A | U8) = A).
// under_wrapper becomes true when the walk descends into a generative
// constructor. Canonicalizes each typeparamref def through typeparam_root
// — a raw def pointer may be one layer in a chain built by
// collect_type_params. A type parameter that subst already binds is looked
// through to its binding, so A vs Bar[B] with B bound to Bar[A] also counts.
// The lookup through bindings ends because subst never holds a cycle:
// typeargs_could_unify doesn't bind a type parameter that this walk, started
// with under_wrapper set, finds anywhere in the other side.
static bool typeparam_occurs_in(subst_t* subst, ast_t* tp_def, ast_t* other,
  bool under_wrapper)
{
  occurs_visited_t visited;
  visited.len = (subst != NULL) ? subst->len : 0;
  visited.seen = NULL;

  if(visited.len > 0)
  {
    visited.seen = (uint8_t*)ponyint_pool_alloc_size(visited.len);
    memset(visited.seen, 0, visited.len);
  }

  bool r = typeparam_occurs_in_walk(subst, &visited, tp_def, other,
    under_wrapper);

  if(visited.seen != NULL)
    ponyint_pool_free_size(visited.len, visited.seen);

  return r;
}

static bool typeargs_could_unify(subst_t* subst, ast_t* a, ast_t* b,
  pass_opt_t* opt);

// A concrete entity — class, primitive, actor, or struct — has no user-
// visible subtype other than itself: Pony has no class-extends-class
// inheritance. Two distinct concrete entities therefore share no common
// inhabitant, which lets constraints_could_overlap reject that pair
// precisely instead of over-approximating.
static bool nominal_is_concrete_entity(ast_t* nominal)
{
  if(ast_id(nominal) != TK_NOMINAL)
    return false;

  ast_t* def = (ast_t*)ast_data(nominal);
  switch(ast_id(def))
  {
    case TK_CLASS:
    case TK_PRIMITIVE:
    case TK_ACTOR:
    case TK_STRUCT:
      return true;

    default:
      return false;
  }
}

// Do two typeparam constraints share any common inhabitant? Used by the
// two-typeparam branch of typeargs_could_unify to decide whether some
// concrete reification could satisfy both constraints simultaneously.
//
//   - The subtype fast path in either direction accepts.
//   - A union on either side distributes: (X | Y) shares an inhabitant
//     with Z iff X shares one with Z or Y does.
//   - After distribution reaches two nominals, only two distinct concrete
//     entities can be proved disjoint. Any other pair — trait or
//     interface on either side, intersection constraint, type alias
//     reference, arrow, tuple, typeparamref — is over-approximated to
//     accept.
//
// Over-approximation trade-off: two disjoint traits with no common
// implementer in the program accept unconditionally. Precise trait
// inhabitation would require walking every class in the program, which is
// not cheap and not available at this pass.
static bool constraints_could_overlap(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(is_subtype_ignore_cap(a, b, NULL, opt))
    return true;

  if(is_subtype_ignore_cap(b, a, NULL, opt))
    return true;

  if(ast_id(a) == TK_UNIONTYPE)
  {
    ast_t* arm = ast_child(a);
    while(arm != NULL)
    {
      if(constraints_could_overlap(arm, b, opt))
        return true;

      arm = ast_sibling(arm);
    }

    return false;
  }

  if(ast_id(b) == TK_UNIONTYPE)
  {
    ast_t* arm = ast_child(b);
    while(arm != NULL)
    {
      if(constraints_could_overlap(a, arm, opt))
        return true;

      arm = ast_sibling(arm);
    }

    return false;
  }

  if(nominal_is_concrete_entity(a) && nominal_is_concrete_entity(b))
    return false;

  return true;
}

static bool could_be_subtype_ignore_cap(ast_t* sub, ast_t* super,
  pass_opt_t* opt);

// Could some reification of the type parameters in the nominal type sub make
// it a subtype of super, ignoring capabilities?
//   - An interface: true. Whether sub provides it can depend on how its type
//     parameters reify.
//   - The same entity with type arguments: true if each pair of type
//     arguments could unify.
//   - A trait with type arguments: true if a trait that sub's entity
//     provides, reified with sub's type arguments, could be a subtype of it.
//   - Another entity with type arguments: false.
//   - A union needs one member that could, and an intersection needs every
//     member.
//   - A type alias is unfolded first, and a type parameter is replaced by its
//     constraint. An unconstrained type parameter: true.
// The same-entity case unifies in a fresh subst, so bindings made at other
// type-argument positions don't constrain it.
// Any other super, such as a class or trait with no type arguments, gets the
// plain subtype check.
static bool nominal_with_typeparams_could_be_subtype_impl(ast_t* sub,
  ast_t* super, pass_opt_t* opt);

// A self-referential constraint, such as X: Node[Node[X]], can make the
// same-entity case recurse through typeargs_could_unify without end, and an
// intersection of such constraints multiplies the work at each level. Past a
// fixed depth, or a fixed number of calls for one outermost query, the answer
// is true, which leaves the decision to the runtime check.
#define COULD_BE_SUBTYPE_DEPTH_LIMIT 32
#define COULD_BE_SUBTYPE_CALL_LIMIT 1024
static __pony_thread_local size_t could_be_subtype_depth = 0;
static __pony_thread_local size_t could_be_subtype_calls = 0;

static bool nominal_with_typeparams_could_be_subtype(ast_t* sub,
  ast_t* super, pass_opt_t* opt)
{
  if(could_be_subtype_depth == 0)
    could_be_subtype_calls = 0;

  if((could_be_subtype_depth >= COULD_BE_SUBTYPE_DEPTH_LIMIT) ||
    (could_be_subtype_calls >= COULD_BE_SUBTYPE_CALL_LIMIT))
    return true;

  could_be_subtype_depth++;
  could_be_subtype_calls++;
  bool r = nominal_with_typeparams_could_be_subtype_impl(sub, super, opt);
  could_be_subtype_depth--;
  return r;
}

static bool nominal_with_typeparams_could_be_subtype_impl(ast_t* sub,
  ast_t* super, pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_NOMINAL:
    {
      ast_t* sub_def = (ast_t*)ast_data(sub);
      ast_t* def = (ast_t*)ast_data(super);
      ast_t* typeargs = ast_childidx(super, 2);

      if((def == NULL) || (sub_def == NULL))
        break;

      if(ast_id(def) == TK_INTERFACE)
        return true;

      if(ast_id(typeargs) == TK_NONE)
        break;

      if(sub_def != def)
      {
        if(ast_id(def) != TK_TRAIT)
          return false;

        // Reify each trait sub's entity provides with sub's type arguments,
        // and check that trait against super.
        AST_GET_CHILDREN(sub_def, sub_id, sub_typeparams, sub_cap,
          sub_provides);
        ast_t* sub_typeargs = ast_childidx(sub, 2);

        for(ast_t* p = ast_child(sub_provides); p != NULL;
          p = ast_sibling(p))
        {
          if(ast_id(p) != TK_NOMINAL)
            continue;

          ast_t* r = reify(p, sub_typeparams, sub_typeargs, opt, true);
          if(r == NULL)
            continue;

          bool ok = nominal_with_typeparams_could_be_subtype(r, super, opt);
          if(r != p)
            ast_free_unattached(r);

          if(ok)
            return true;
        }

        return false;
      }

      subst_t subst;
      subst_init(&subst);
      bool ok = true;
      ast_t* a = ast_child(ast_childidx(sub, 2));
      ast_t* b = ast_child(typeargs);

      while(ok && (a != NULL) && (b != NULL))
      {
        ok = typeargs_could_unify(&subst, a, b, opt);
        a = ast_sibling(a);
        b = ast_sibling(b);
      }

      subst_free(&subst);
      return ok;
    }

    case TK_UNIONTYPE:
      for(ast_t* member = ast_child(super);
        member != NULL;
        member = ast_sibling(member))
      {
        if(nominal_with_typeparams_could_be_subtype(sub, member, opt))
          return true;
      }

      return false;

    case TK_ISECTTYPE:
      for(ast_t* member = ast_child(super);
        member != NULL;
        member = ast_sibling(member))
      {
        if(!nominal_with_typeparams_could_be_subtype(sub, member, opt))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(super);
      if(unfolded == NULL)
        return false;

      bool r = nominal_with_typeparams_could_be_subtype(sub, unfolded, opt);
      if(unfolded != super)
        ast_free_unattached(unfolded);
      return r;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* upper = typeparam_upper(super, opt);
      if(upper == NULL)
        return true;

      bool r = nominal_with_typeparams_could_be_subtype(sub, upper, opt);
      ast_free_unattached(upper);
      return r;
    }

    default: {}
  }

  return is_subtype_ignore_cap(sub, super, NULL, opt);
}

// Could some reification of the type parameters in sub make sub a subtype of
// super, ignoring capabilities? A wrong true answer only leaves the decision
// to the runtime check, so the cases below over-approximate.
//
//   - A type parameter could if its constraint can share an inhabitant with
//     super (see constraints_could_overlap). An unconstrained type parameter
//     always could.
//   - A union could only if each of its members could.
//   - A nominal type that contains a type parameter: see
//     nominal_with_typeparams_could_be_subtype.
//   - An intersection or arrow that contains a type parameter anywhere
//     could. The function returns true without checking its other members.
//   - A tuple could be a subtype of a union if it could be a subtype of one of
//     its members, and of a top type only if each of its elements could.
//   - A type alias is unfolded first.
//
// A tuple against any other super gets a plain subtype check, even when its
// elements contain type parameters. That check can return false for a type
// that some reification would make a subtype.
static bool could_be_subtype_ignore_cap(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  switch(ast_id(sub))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* upper = typeparam_upper(sub, opt);
      if(upper == NULL)
        return true;

      bool r = constraints_could_overlap(upper, super, opt);
      ast_free_unattached(upper);
      return r;
    }

    case TK_UNIONTYPE:
    {
      for(ast_t* child = ast_child(sub);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!could_be_subtype_ignore_cap(child, super, opt))
          return false;
      }

      return true;
    }

    case TK_NOMINAL:
      if(contains_typeparam(sub))
        return nominal_with_typeparams_could_be_subtype(sub, super, opt);
      break;

    case TK_ISECTTYPE:
    case TK_ARROW:
      if(contains_typeparam(sub))
        return true;
      break;

    case TK_TUPLETYPE:
    {
      if(ast_id(super) == TK_UNIONTYPE)
      {
        for(ast_t* member = ast_child(super);
          member != NULL;
          member = ast_sibling(member))
        {
          if(could_be_subtype_ignore_cap(sub, member, opt))
            return true;
        }

        break;
      }

      if(!is_top_type(super, true, opt))
        break;

      for(ast_t* child = ast_child(sub);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!could_be_subtype_ignore_cap(child, super, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(sub);
      if(unfolded == NULL)
        return false;

      bool r = could_be_subtype_ignore_cap(unfolded, super, opt);
      if(unfolded != sub)
        ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  return is_subtype_ignore_cap(sub, super, NULL, opt);
}

// True if any arm of `compound` could unify with `other`. Each arm attempt
// snapshots subst on entry and restores on exit — bindings added by a
// failed attempt must not leak to the next attempt, and bindings from a
// successful attempt must not leak past the compound to the outer walk
// (a bind of A→P from one arm attempt would then block a sibling arm from
// binding A→Q that would otherwise succeed). Lookups still see outer
// bindings, so a typeparam already bound by an earlier position is honored
// inside the arm attempts.
static bool any_arm_could_unify(subst_t* subst, ast_t* compound, ast_t* other,
  pass_opt_t* opt)
{
  ast_t* arm = ast_child(compound);
  while(arm != NULL)
  {
    subst_checkpoint_t cp = subst_save(subst);
    bool r = typeargs_could_unify(subst, arm, other, opt);
    subst_restore(subst, cp);

    if(r)
      return true;

    arm = ast_sibling(arm);
  }

  return false;
}

// True if every arm of `compound` could unify with `other`. Same
// snapshot/restore discipline as any_arm_could_unify — bindings from one
// arm are transient. This is safe because compound-arm consistency is not
// enforced across arms here; outer bindings are still visible via lookup.
static bool every_arm_could_unify(subst_t* subst, ast_t* compound, ast_t* other,
  pass_opt_t* opt)
{
  ast_t* arm = ast_child(compound);
  while(arm != NULL)
  {
    subst_checkpoint_t cp = subst_save(subst);
    bool r = typeargs_could_unify(subst, arm, other, opt);
    subst_restore(subst, cp);

    if(!r)
      return false;

    arm = ast_sibling(arm);
  }

  return true;
}

// Could `other` satisfy the constraint of the type parameter tp? An
// unconstrained tp admits every type.
static bool could_satisfy_constraint(ast_t* other, ast_t* tp, pass_opt_t* opt)
{
  ast_t* upper = typeparam_upper(tp, opt);
  if(upper == NULL)
    return true;

  bool ok = could_be_subtype_ignore_cap(other, upper, opt);
  ast_free_unattached(upper);
  return ok;
}

// True if `other` could inhabit every arm of the intersection `compound`, so
// the intersection could reify to `other`.
static bool other_could_inhabit_every_arm(ast_t* compound, ast_t* other,
  pass_opt_t* opt)
{
  ast_t* arm = ast_child(compound);
  while(arm != NULL)
  {
    if(ast_id(arm) == TK_TYPEPARAMREF)
    {
      if(!could_satisfy_constraint(other, arm, opt))
        return false;
    } else if(!could_be_subtype_ignore_cap(other, arm, opt)) {
      return false;
    }

    arm = ast_sibling(arm);
  }

  return true;
}

// Could two type-argument positions reify to equal types when at least one
// side is a union or intersection literal? Callers must have already ruled
// out the type-parameter branches — a bare type parameter on either side
// is handled by typeargs_could_unify's earlier branches, whose occurs
// check would otherwise be bypassed.
//
// `subst` is looked up but effectively read-only through this branch:
// any_arm_could_unify and every_arm_could_unify snapshot on each arm
// attempt and restore on exit. Outer bindings from an earlier position
// are honored inside arm attempts (so `Pair[A, (A | U8)]` vs
// `Pair[String val, (I32 | U8)]` rejects — position 1 sees A bound to
// String and no arm of the pattern matches). Bindings added inside an
// arm attempt don't leak — required for `(P | A)` vs `(Q | A)` to accept,
// which needs each arm to be tried with a fresh A.
//
// Rules:
//   - Same kind (both union or both intersection): each arm on either side
//     must have some arm on the other side that could unify.
//   - Mixed kinds (union vs intersection): any arm-vs-arm pair that could
//     unify accepts. A common subtype of both sides supplies a valid
//     reification.
//   - Union vs non-compound: every arm on the union side must could-unify
//     with the non-compound side. `(X | Y | ...) = W` requires every arm
//     to reify equal to W (union collapse).
//   - Intersection vs non-compound: `(X & Y & ...) = W` requires W to be
//     a subtype of every arm (so W inhabits the intersection). A
//     typeparam arm accepts W if W could satisfy the arm's constraint
//     (see other_could_inhabit_every_arm).
//
// Residual gap: a typeparam bound inside a compound arm doesn't constrain
// positions outside the compound. Fully closing that requires backtracking
// across arm pairings, which is combinatorial.
static bool compound_types_could_unify(subst_t* subst, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  bool a_union = ast_id(a) == TK_UNIONTYPE;
  bool a_isect = ast_id(a) == TK_ISECTTYPE;
  bool b_union = ast_id(b) == TK_UNIONTYPE;
  bool b_isect = ast_id(b) == TK_ISECTTYPE;
  bool a_compound = a_union || a_isect;
  bool b_compound = b_union || b_isect;

  pony_assert(a_compound || b_compound);

  if((a_union && b_union) || (a_isect && b_isect))
  {
    ast_t* arm = ast_child(a);
    while(arm != NULL)
    {
      if(!any_arm_could_unify(subst, b, arm, opt))
        return false;

      arm = ast_sibling(arm);
    }

    arm = ast_child(b);
    while(arm != NULL)
    {
      if(!any_arm_could_unify(subst, a, arm, opt))
        return false;

      arm = ast_sibling(arm);
    }

    return true;
  }

  if(a_compound && b_compound)
  {
    ast_t* a_arm = ast_child(a);
    while(a_arm != NULL)
    {
      if(any_arm_could_unify(subst, b, a_arm, opt))
        return true;

      a_arm = ast_sibling(a_arm);
    }

    return false;
  }

  ast_t* compound = a_compound ? a : b;
  ast_t* other = a_compound ? b : a;

  if(ast_id(compound) == TK_UNIONTYPE)
    return every_arm_could_unify(subst, compound, other, opt);

  return other_could_inhabit_every_arm(compound, other, opt);
}

// Two single-method interfaces with different def pointers can still be
// structurally equivalent — lambda types desugared at different source
// positions, or a user-defined interface vs a lambda. When
// typeargs_could_unify encounters two such nominals, it compares the
// interfaces structurally rather than by identity.
static bool single_method_interfaces_could_unify(subst_t* subst,
  ast_t* a, ast_t* a_def, ast_t* b, ast_t* b_def, pass_opt_t* opt)
{
  if(ast_id(a_def) != TK_INTERFACE || ast_id(b_def) != TK_INTERFACE)
    return false;

  // Both must have exactly one member.
  ast_t* a_members = ast_childidx(a_def, 4);
  ast_t* b_members = ast_childidx(b_def, 4);
  ast_t* a_method = ast_child(a_members);
  ast_t* b_method = ast_child(b_members);

  if(a_method == NULL || b_method == NULL)
    return false;

  if(ast_sibling(a_method) != NULL || ast_sibling(b_method) != NULL)
    return false;

  // Reify both methods with their class-level type arguments.
  ast_t* a_typeparams = ast_childidx(a_def, 1);
  ast_t* a_typeargs = ast_childidx(a, 2);
  ast_t* b_typeparams = ast_childidx(b_def, 1);
  ast_t* b_typeargs = ast_childidx(b, 2);

  ast_t* r_a = reify_method_def(a_method, a_typeparams, a_typeargs, opt);
  if(r_a == NULL) return false;

  ast_t* r_b = reify_method_def(b_method, b_typeparams, b_typeargs, opt);
  if(r_b == NULL)
  {
    if(r_a != a_method) ast_free_unattached(r_a);
    return false;
  }

  bool result = false;
  ast_t* rr_a = r_a;

  // Structural shape checks.
  token_id t_a = ast_id(r_a);
  token_id t_b = ast_id(r_b);

  if(((t_a == TK_NEW) || (t_b == TK_NEW)) && (t_a != t_b))
    goto cleanup;

  AST_GET_CHILDREN(r_a, a_cap, a_id, a_tps, a_params, a_result, a_guard,
    a_throws);
  AST_GET_CHILDREN(r_b, b_cap, b_id, b_tps, b_params, b_result, b_guard,
    b_throws);

  (void)a_guard;
  (void)b_guard;

  if(ast_name(a_id) != ast_name(b_id))
    goto cleanup;

  if((ast_id(a_cap) == TK_AT) != (ast_id(b_cap) == TK_AT))
    goto cleanup;

  if(ast_childcount(a_tps) != ast_childcount(b_tps))
    goto cleanup;

  if(ast_childcount(a_params) != ast_childcount(b_params))
    goto cleanup;

  // If method-level type params exist, reify a's method with b's type params
  // so both are in the same variable space (mirrors structural_could_match_pattern).
  if(ast_id(b_tps) != TK_NONE)
  {
    ast_t* typeargs = typeargs_naming_typeparams(b_tps);

    rr_a = reify_method_def(r_a, a_tps, typeargs, opt);
    ast_free_unattached(typeargs);

    a_result = ast_childidx(rr_a, 4);
    a_throws = ast_childidx(rr_a, 6);
    a_params = ast_childidx(rr_a, 3);
  }

  // Throws must match for unification.
  if((ast_id(a_throws) == TK_QUESTION) != (ast_id(b_throws) == TK_QUESTION))
    goto cleanup_rr;

  // Result types must be unifiable.
  if(!typeargs_could_unify(subst, a_result, b_result, opt))
    goto cleanup_rr;

  // Parameters.
  {
    ast_t* ap = ast_child(a_params);
    ast_t* bp = ast_child(b_params);
    while(ap != NULL && bp != NULL)
    {
      ast_t* a_type = ast_childidx(ap, 1);
      ast_t* b_type = ast_childidx(bp, 1);

      if(!typeargs_could_unify(subst, a_type, b_type, opt))
        goto cleanup_rr;

      ap = ast_sibling(ap);
      bp = ast_sibling(bp);
    }
  }

  result = true;

cleanup_rr:
  if(rr_a != r_a)
    subst_keep(subst, rr_a);

cleanup:
  if(r_a != a_method) subst_keep(subst, r_a);
  if(r_b != b_method) subst_keep(subst, r_b);
  return result;
}

static bool eqtype_type(ast_t* a, ast_t* b, void* env)
{
  return is_eqtype(a, b, NULL, (pass_opt_t*)env);
}

// Could two type-argument positions reify to equal types for some
// substitution of the type parameters they contain?
//
// The is_eqtype fast path is cap-aware. The type-parameter fallback
// deliberately ignores capabilities: the outer entity descriptor identity
// check at runtime discriminates on the fully reified type arguments'
// caps, so a compile-time cap check on the pair itself would spuriously
// reject matches the runtime would accept.
//
// `subst` threads a substitution through the recursion so repeated
// occurrences of the same type parameter across positions must reify to
// the same type. Compound branches thread subst too, but each arm attempt
// snapshots and restores it (see any_arm_could_unify) so within-compound
// bindings are transient.
//
//   - eqtype pairs unify.
//   - a bare type parameter unifies with a type that, under some
//     reification, could satisfy the parameter's constraint, ignoring caps
//     (see could_be_subtype_ignore_cap); an unconstrained parameter unifies
//     with anything. The parameter's def must not appear inside a generative
//     constructor on the other side, looking through bindings already in
//     subst (occurs check): no reification satisfies A = f(A) without an
//     infinite type. Occurrences in a union or intersection arm are not
//     generative — A vs (A | U8) can unify. If the parameter is already bound
//     in subst, the recorded binding must in turn unify with the other side.
//     On a miss we record the binding, unless the parameter appears anywhere
//     in the other side through subst; then we accept without binding, so
//     subst never holds a cycle.
//   - two type parameters unify when either side is bound in subst and its
//     binding unifies with the other side, or when neither side is bound
//     and their constraints share any common inhabitant (see
//     constraints_could_overlap for the check and its over-approximation
//     trade-offs). The two-typeparam case doesn't add its own binding —
//     that would require unifying two unification variables — but honors
//     bindings recorded by earlier positions.
//   - a union or intersection literal on either side (with neither side a
//     bare type parameter) distributes over the arms (see
//     compound_types_could_unify).
//   - an arrow type (viewpoint adaptation) on either side: when both
//     sides are arrows with the same left-hand side and the same marks
//     (viewpoint_arrow_same_marks), the viewpoint is deterministic so the
//     arrows unify iff the right-hand sides do.
//     Otherwise, each arrow is reduced to its viewpoint bound
//     (viewpoint_upper when the leftmost viewpoint is `this`, viewpoint_lower
//     otherwise), falling back to the arrow's right-hand side if that bound
//     is NULL, and the results are compared recursively.
//   - two same-definition nominals unify when every pair of type arguments
//     recursively unifies.
//   - two tuples unify when they have the same arity and every element
//     pair recursively unifies.
//   - a type alias reference is unfolded and re-tried.
//   - anything else does not unify.
static bool typeargs_could_unify(subst_t* subst, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  if(is_eqtype(a, b, NULL, opt))
    return true;

  if(ast_id(a) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(a);
    if(unfolded == NULL)
      return false;

    bool r = typeargs_could_unify(subst, unfolded, b, opt);
    if(unfolded != a)
      subst_keep(subst, unfolded);
    return r;
  }

  if(ast_id(b) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(b);
    if(unfolded == NULL)
      return false;

    bool r = typeargs_could_unify(subst, a, unfolded, opt);
    if(unfolded != b)
      subst_keep(subst, unfolded);
    return r;
  }

  bool a_tp = ast_id(a) == TK_TYPEPARAMREF;
  bool b_tp = ast_id(b) == TK_TYPEPARAMREF;

  if(a_tp && b_tp)
  {
    ast_t* a_def = typeparam_root((ast_t*)ast_data(a));
    ast_t* b_def = typeparam_root((ast_t*)ast_data(b));

    // If either side is bound in subst, recurse through the binding — a
    // later position that pairs an already-bound typeparam with another
    // typeparam must check the bound value, not just constraint overlap.
    ast_t* a_bound = subst_lookup(subst, a_def);
    ast_t* b_bound = subst_lookup(subst, b_def);
    if(a_bound != NULL && b_bound != NULL)
      return typeargs_could_unify(subst, a_bound, b_bound, opt);
    if(a_bound != NULL)
      return typeargs_could_unify(subst, a_bound, b, opt);
    if(b_bound != NULL)
      return typeargs_could_unify(subst, a, b_bound, opt);

    ast_t* a_up = typeparam_upper(a, opt);
    ast_t* b_up = typeparam_upper(b, opt);
    bool r;

    if((a_up == NULL) || (b_up == NULL))
      r = true;
    else
      r = constraints_could_overlap(a_up, b_up, opt);

    if(a_up != NULL) ast_free_unattached(a_up);
    if(b_up != NULL) ast_free_unattached(b_up);
    return r;
  }

  if(a_tp || b_tp)
  {
    ast_t* tp = a_tp ? a : b;
    ast_t* other = a_tp ? b : a;

    ast_t* tp_def = typeparam_root((ast_t*)ast_data(tp));
    if(typeparam_occurs_in(subst, tp_def, other, false))
      return false;

    ast_t* bound = subst_lookup(subst, tp_def);
    if(bound != NULL)
      return typeargs_could_unify(subst, bound, other, opt);

    if(!could_satisfy_constraint(other, tp, opt))
      return false;

    // Binding tp to a type that reaches tp through a union or intersection
    // would put a cycle in subst, so leave it unbound and accept.
    if(typeparam_occurs_in(subst, tp_def, other, true))
      return true;

    subst_bind(subst, tp_def, other);
    return true;
  }

  if((ast_id(a) == TK_UNIONTYPE) || (ast_id(a) == TK_ISECTTYPE)
    || (ast_id(b) == TK_UNIONTYPE) || (ast_id(b) == TK_ISECTTYPE))
  {
    return compound_types_could_unify(subst, a, b, opt);
  }

  if(ast_id(a) == TK_ARROW || ast_id(b) == TK_ARROW)
  {
    if((ast_id(a) == TK_ARROW) && (ast_id(b) == TK_ARROW) &&
      viewpoint_arrow_same_marks(a, b, eqtype_type, opt))
    {
      ast_t* a_left = ast_child(a);
      ast_t* b_left = ast_child(b);

      bool same_lhs = false;

      if(ast_id(a_left) == ast_id(b_left))
      {
        switch(ast_id(a_left))
        {
          case TK_THISTYPE:
            same_lhs = true;
            break;

          case TK_TYPEPARAMREF:
            same_lhs = typeparam_root((ast_t*)ast_data(a_left)) ==
                        typeparam_root((ast_t*)ast_data(b_left));
            break;

          // A refcap is not a type, so is_eqtype can't compare it. Equal
          // refcaps are the same viewpoint.
          case TK_ISO:
          case TK_TRN:
          case TK_REF:
          case TK_VAL:
          case TK_BOX:
          case TK_TAG:
            same_lhs = true;
            break;

          default:
            same_lhs = is_eqtype(a_left, b_left, NULL, opt);
            break;
        }
      }

      if(same_lhs)
      {
        ast_t* a_right = ast_sibling(a_left);
        ast_t* b_right = ast_sibling(b_left);
        return typeargs_could_unify(subst, a_right, b_right, opt);
      }
    }

    ast_t* r_a = a;
    ast_t* r_b = b;
    bool a_owned = false;
    bool b_owned = false;

    if(ast_id(a) == TK_ARROW)
    {
      AST_GET_CHILDREN(a, a_left, a_right);
      if(arrow_leftmost_is_thistype(a))
        r_a = viewpoint_upper(a, opt);
      else
        r_a = viewpoint_lower(a, opt);

      if(r_a != NULL)
        a_owned = true;
      else
        r_a = a_right;
    }

    if(ast_id(b) == TK_ARROW)
    {
      AST_GET_CHILDREN(b, b_left, b_right);
      if(arrow_leftmost_is_thistype(b))
        r_b = viewpoint_upper(b, opt);
      else
        r_b = viewpoint_lower(b, opt);

      if(r_b != NULL)
        b_owned = true;
      else
        r_b = b_right;
    }

    bool result = typeargs_could_unify(subst, r_a, r_b, opt);

    if(a_owned) subst_keep(subst, r_a);
    if(b_owned) subst_keep(subst, r_b);

    return result;
  }

  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL))
  {
    ast_t* a_def = (ast_t*)ast_data(a);
    ast_t* b_def = (ast_t*)ast_data(b);

    if(a_def != b_def)
      return single_method_interfaces_could_unify(subst, a, a_def, b, b_def,
        opt);

    ast_t* a_typeargs = ast_childidx(a, 2);
    ast_t* b_typeargs = ast_childidx(b, 2);

    ast_t* a_arg = ast_child(a_typeargs);
    ast_t* b_arg = ast_child(b_typeargs);

    while((a_arg != NULL) && (b_arg != NULL))
    {
      if(!typeargs_could_unify(subst, a_arg, b_arg, opt))
        return false;

      a_arg = ast_sibling(a_arg);
      b_arg = ast_sibling(b_arg);
    }

    return (a_arg == NULL) && (b_arg == NULL);
  }

  if((ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE))
  {
    ast_t* a_elem = ast_child(a);
    ast_t* b_elem = ast_child(b);

    while((a_elem != NULL) && (b_elem != NULL))
    {
      if(!typeargs_could_unify(subst, a_elem, b_elem, opt))
        return false;

      a_elem = ast_sibling(a_elem);
      b_elem = ast_sibling(b_elem);
    }

    return (a_elem == NULL) && (b_elem == NULL);
  }

  return false;
}

// Pairwise match of two type-argument lists for same-definition nominals.
//
// For each pair:
//   - is_eqtype: the pair matches.
//   - both sides fully concrete but not eqtype: reject.
//   - a type parameter appears in either side: check whether the pair could
//     unify under some reification of the type parameters.
//
// A single failing pair rejects the whole list.
static matchtype_t match_typeargs_pairwise(ast_t* o_typeargs, ast_t* p_typeargs,
  pass_opt_t* opt)
{
  ast_t* o_arg = ast_child(o_typeargs);
  ast_t* p_arg = ast_child(p_typeargs);

  matchtype_t ok = MATCHTYPE_ACCEPT;
  subst_t subst;
  subst_init(&subst);

  while((o_arg != NULL) && (p_arg != NULL))
  {
    matchtype_t pair;

    if(is_eqtype(o_arg, p_arg, NULL, opt))
      pair = MATCHTYPE_ACCEPT;
    else if(!contains_typeparam(o_arg) && !contains_typeparam(p_arg))
      pair = MATCHTYPE_REJECT;
    else if(typeargs_could_unify(&subst, o_arg, p_arg, opt))
      pair = MATCHTYPE_ACCEPT;
    else
      pair = MATCHTYPE_REJECT;

    if((pair == MATCHTYPE_REJECT) && (ok == MATCHTYPE_ACCEPT))
      ok = MATCHTYPE_REJECT;

    o_arg = ast_sibling(o_arg);
    p_arg = ast_sibling(p_arg);
  }

  subst_free(&subst);
  return ok;
}

static matchtype_t is_nominal_match_entity(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  AST_GET_CHILDREN(operand, o_pkg, o_id, o_typeargs);
  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  AST_GET_CHILDREN(pattern, p_pkg, p_id, p_typeargs);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  // We say the pattern provides the operand if it is a subtype without taking
  // capabilities into account.
  bool provides = is_subtype_ignore_cap(pattern, operand, NULL, opt);

  // The checks below, up to the REJECT, decide which pairs reach
  // could_overlap: a pair they accept skips it. They can't prove that the
  // types share no value. If the strict subtype check rejects but the operand
  // and pattern share the same entity definition, the rejection may be caused
  // solely by type arguments that cannot be proved equivalent when a type
  // parameter is involved. Re-check the type arguments pairwise; a type
  // parameter can reify to make the pair equal at runtime, and a
  // same-definition entity pattern is discriminated at runtime by descriptor
  // identity of the fully reified type. See #723.
  if(!provides)
  {
    ast_t* operand_def = (ast_t*)ast_data(operand);
    ast_t* pattern_def = (ast_t*)ast_data(pattern);

    if(operand_def == pattern_def
      && match_typeargs_pairwise(o_typeargs, p_typeargs, opt)
        == MATCHTYPE_ACCEPT)
    {
      provides = true;
    }
  }

  overlap_t overlap = OVERLAP_NO;

  if(!provides)
  {
    overlap = reject_overlap(operand, pattern, opt);

    if(overlap == OVERLAP_NO)
    {
      if((errorf != NULL) && report_reject)
      {
        ast_error_frame(errorf, pattern,
          "%s cannot match %s: %s isn't a subtype of %s",
          ast_print_type(operand, opt->strtab),
          ast_print_type(pattern, opt->strtab),
          ast_print_type_no_cap(pattern, opt->strtab),
          ast_print_type_no_cap(operand, opt->strtab));
      }

      return MATCHTYPE_REJECT;
    }
  }

  // If the operand refcap can't match the pattern refcap, deny the match.
  matchtype_t r = MATCHTYPE_ACCEPT;

  if(!is_cap_sub_cap(o_cap, o_eph,
    p_cap, p_eph))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities: "
        "%s%s isn't a subcap of %s%s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab),
        cap_print(o_cap), cap_print(o_eph),
        cap_print(p_cap), cap_print(p_eph));

        if(is_cap_sub_cap(o_cap, TK_EPHEMERAL, p_cap,
          p_eph))
          ast_error_frame(errorf, type_cap_pos(operand), EPHEMERAL_CAP_HINT);
  }

    r = MATCHTYPE_DENY_CAP;
  }

  if(!provides)
    return relaxed_result(r, overlap, operand, pattern, errorf, "entity", opt);

#ifndef PONY_NDEBUG
  log_accepted_pair(r, operand, pattern, "entity", opt);
#endif

  return r;
}

// Same-def match in an open-ended provides walk: the operand's declared
// provides list is followed transitively; at any reified provided nominal
// whose def matches the pattern's, the type-argument pair is checked with
// match_typeargs_pairwise, which accepts when a type parameter could reify
// to make the pair equal. See #5859.
//
// Handles nominal provides only. Structural interface satisfaction is
// handled separately in structural_could_match_pattern below.
//
// The walk terminates because Pony rejects cyclic trait/interface provides
// declarations at compile time ("traits and interfaces can't be recursive"),
// so the provides DAG the walk follows is finite.
static bool provides_could_match_pattern(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  if(ast_id(operand) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(operand);
    if(unfolded == NULL)
      return false;
    bool r = provides_could_match_pattern(unfolded, pattern, opt);
    if(unfolded != operand)
      ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(operand) != TK_NOMINAL)
    return false;

  ast_t* operand_def = (ast_t*)ast_data(operand);
  ast_t* pattern_def = (ast_t*)ast_data(pattern);
  ast_t* o_typeargs = ast_childidx(operand, 2);
  ast_t* p_typeargs = ast_childidx(pattern, 2);

  if(operand_def == pattern_def)
  {
    return match_typeargs_pairwise(o_typeargs, p_typeargs, opt)
      == MATCHTYPE_ACCEPT;
  }

  AST_GET_CHILDREN(operand_def, o_id, o_typeparams, o_defcap, o_provides);
  ast_t* child = ast_child(o_provides);
  while(child != NULL)
  {
    ast_t* r_child = reify(child, o_typeparams, o_typeargs, opt, true);
    pony_assert(r_child != NULL);

    bool matched = provides_could_match_pattern(r_child, pattern, opt);

    if(r_child != child)
      ast_free_unattached(r_child);

    if(matched)
      return true;

    child = ast_sibling(child);
  }

  return false;
}

// Loose structural match: could the operand entity structurally satisfy the
// pattern interface for some reification of type parameters in their type
// arguments?
//
// Mirrors is_nominal_sub_structural in subtype.c but replaces strict subtype
// checks on method result types and parameter types with
// typeargs_could_unify. This avoids duplicating the four subtype recursion
// sites in is_reified_fun_sub_fun — we only need to know whether a
// reification COULD make the method signatures compatible, not whether they
// ARE compatible right now.
//
// Structural checks that remain strict: method existence, name match,
// fun/be/new kind compatibility, type-parameter count, parameter count,
// bareness, and throws. Receiver capability and type-parameter constraints
// are not checked here; any mismatch is caught by the full structural
// subtype check at runtime, so this is a safe over-approximation.
static bool structural_could_match_pattern(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  ast_t* sub_def = (ast_t*)ast_data(operand);
  ast_t* super_def = (ast_t*)ast_data(pattern);

  if(ast_has_annotation(sub_def, "nosupertype", opt->strtab))
    return false;

  if(is_bare(operand, opt) != is_bare(pattern, opt))
    return false;

  ast_t* sub_typeargs = ast_childidx(operand, 2);
  ast_t* sub_typeparams = ast_childidx(sub_def, 1);

  ast_t* super_typeargs = ast_childidx(pattern, 2);
  ast_t* super_typeparams = ast_childidx(super_def, 1);

  ast_t* super_members = ast_childidx(super_def, 4);
  ast_t* super_member = ast_child(super_members);

  subst_t subst;
  subst_init(&subst);

  while(super_member != NULL)
  {
    ast_t* s_member = super_member;

    if(ast_id(s_member) == TK_METHODGROUP)
      s_member = ast_child(s_member);

    ast_t* super_member_id = ast_childidx(s_member, 1);
    ast_t* sub_member = ast_get(sub_def, ast_name(super_member_id));

    if((sub_member != NULL) && (ast_id(sub_member) == TK_METHODGROUP))
      sub_member = ast_child(sub_member);

    if((sub_member == NULL) || (ast_id(sub_member) != TK_FUN &&
      ast_id(sub_member) != TK_BE && ast_id(sub_member) != TK_NEW))
    {
      subst_free(&subst);
      return false;
    }

    // Reify both methods with their class-level type arguments.
    ast_t* r_sub = reify_method_def(sub_member, sub_typeparams,
      sub_typeargs, opt);
    pony_assert(r_sub != NULL);

    ast_t* r_super = reify_method_def(s_member, super_typeparams,
      super_typeargs, opt);
    pony_assert(r_super != NULL);

    // Structural shape checks (these don't depend on type-arg reification).
    token_id tsub = ast_id(r_sub);
    token_id tsuper = ast_id(r_super);

    // A constructor can only match a constructor.
    if(((tsub == TK_NEW) || (tsuper == TK_NEW)) && (tsub != tsuper))
    {
      if(r_sub != sub_member) ast_free_unattached(r_sub);
      if(r_super != super_member) ast_free_unattached(r_super);
      subst_free(&subst);
      return false;
    }

    AST_GET_CHILDREN(r_sub, sub_cap, sub_id, sub_tps, sub_params,
      sub_result, sub_guard, sub_throws);
    AST_GET_CHILDREN(r_super, super_cap, super_id, super_tps, super_params,
      super_result, super_guard, super_throws);

    (void)sub_guard;
    (void)super_guard;

    // Must have same number of type parameters and parameters.
    if(ast_childcount(sub_tps) != ast_childcount(super_tps)
      || ast_childcount(sub_params) != ast_childcount(super_params))
    {
      if(r_sub != sub_member) ast_free_unattached(r_sub);
      if(r_super != super_member) ast_free_unattached(r_super);
      subst_free(&subst);
      return false;
    }

    // Bareness must match.
    bool sub_bare = ast_id(sub_cap) == TK_AT;
    bool super_bare = ast_id(super_cap) == TK_AT;
    if(sub_bare != super_bare)
    {
      if(r_sub != sub_member) ast_free_unattached(r_sub);
      if(r_super != super_member) ast_free_unattached(r_super);
      subst_free(&subst);
      return false;
    }

    // If the super method has method-level type params, reify the sub method
    // with the super's type params so both are in the same variable space
    // (mirrors is_fun_sub_fun).
    ast_t* rr_sub = r_sub;
    if(ast_id(super_tps) != TK_NONE)
    {
      ast_t* typeargs = typeargs_naming_typeparams(super_tps);

      rr_sub = reify_method_def(r_sub, sub_tps, typeargs, opt);
      ast_free_unattached(typeargs);

      // Re-extract children from the re-reified sub method.
      sub_result = ast_childidx(rr_sub, 4);
      sub_throws = ast_childidx(rr_sub, 6);
      sub_params = ast_childidx(rr_sub, 3);
    }

    // Park reified trees on the substitution so typeargs_could_unify's
    // subst bindings (which point into these trees) stay valid across
    // method iterations. subst_free releases them at the end.
    if(rr_sub != r_sub) subst_keep(&subst, rr_sub);
    if(r_sub != sub_member) subst_keep(&subst, r_sub);
    if(r_super != super_member) subst_keep(&subst, r_super);

    // Covariant result: could the types unify?
    if(!typeargs_could_unify(&subst, sub_result, super_result, opt))
    {
      subst_free(&subst);
      return false;
    }

    // Contravariant parameters: could each pair unify?
    ast_t* sub_param = ast_child(sub_params);
    ast_t* super_param = ast_child(super_params);
    bool params_ok = true;
    while((sub_param != NULL) && (super_param != NULL))
    {
      ast_t* sub_type = ast_childidx(sub_param, 1);
      ast_t* super_type = ast_childidx(super_param, 1);

      if(!typeargs_could_unify(&subst, sub_type, super_type, opt))
      {
        params_ok = false;
        break;
      }

      sub_param = ast_sibling(sub_param);
      super_param = ast_sibling(super_param);
    }

    if(!params_ok)
    {
      subst_free(&subst);
      return false;
    }

    // Covariant throws.
    if((ast_id(sub_throws) == TK_QUESTION) &&
      (ast_id(super_throws) != TK_QUESTION))
    {
      subst_free(&subst);
      return false;
    }

    super_member = ast_sibling(super_member);
  }

  subst_free(&subst);
  return true;
}

static matchtype_t check_nominal_match_trait_cap(ast_t* operand,
  ast_t* pattern, token_id o_cap, token_id o_eph, token_id p_cap,
  token_id p_eph, errorframe_t* errorf, pass_opt_t* opt)
{
  token_id check_eph = in_mode(MODE_OPERAND_EPH) ? o_eph : TK_EPHEMERAL;

  if(!is_cap_sub_cap(o_cap, check_eph, p_cap, p_eph))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities: "
        "%s%s isn't a subcap of %s%s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab),
        cap_print(o_cap), cap_print(o_eph),
        cap_print(p_cap), cap_print(p_eph));

      if(in_mode(MODE_OPERAND_EPH) &&
        is_cap_sub_cap(o_cap, TK_EPHEMERAL, p_cap, p_eph))
      {
        ast_error_frame(errorf, type_cap_pos(operand), EPHEMERAL_CAP_HINT);
      }
    }

    return MATCHTYPE_DENY_CAP;
  }

  return MATCHTYPE_ACCEPT;
}

static matchtype_t is_entity_match_trait(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  AST_GET_CHILDREN(operand, o_pkg, o_id, o_typeargs);
  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  AST_GET_CHILDREN(pattern, p_pkg, p_id, p_typeargs);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  bool subtype = is_subtype_ignore_cap(operand, pattern, NULL, opt);
  bool provides = subtype;

  // The checks below, up to the REJECT, decide which pairs reach
  // could_overlap: a pair they accept skips it. They can't prove that the
  // types share no value. If the strict subtype check rejects, the rejection
  // may be caused solely by type arguments that cannot be proved equivalent
  // when a type parameter is involved. Walk the operand's `provides`
  // transitively: at any reified provided type that shares its def with the
  // pattern, a type parameter could reify to make the pair equal at runtime,
  // and the reachable-trait bitmap discriminates on the fully reified type.
  // See #5859.
  //
  // Struct operands are excluded: a struct is never a subtype of a trait or an
  // interface, and it has no object header to dispatch a call with. A struct
  // also keeps the REJECT below (see reject_overlap).
  if(!provides
    && ast_id((ast_t*)ast_data(operand)) != TK_STRUCT
    && provides_could_match_pattern(operand, pattern, opt))
    provides = true;

  // If the nominal provides walk didn't find a match and the pattern is an
  // interface, the class may still satisfy it structurally (no `is I`
  // declaration). Check whether the entity's methods could match the
  // interface's methods for some reification of the type parameters. See
  // #5863.
  if(!provides
    && ast_id((ast_t*)ast_data(operand)) != TK_STRUCT
    && ast_id((ast_t*)ast_data(pattern)) == TK_INTERFACE
    && structural_could_match_pattern(operand, pattern, opt))
    provides = true;

  overlap_t overlap = OVERLAP_NO;

  if(!provides)
  {
    overlap = reject_overlap(operand, pattern, opt);

    if(overlap == OVERLAP_NO)
    {
      if((errorf != NULL) && report_reject)
      {
        ast_error_frame(errorf, pattern,
          "%s cannot match %s: %s isn't a subtype of %s",
          ast_print_type(operand, opt->strtab),
          ast_print_type(pattern, opt->strtab),
          ast_print_type_no_cap(operand, opt->strtab),
          ast_print_type_no_cap(pattern, opt->strtab));
      }

      return MATCHTYPE_REJECT;
    }
  }

  // If the operand refcap can't match the pattern refcap, deny the match.
  matchtype_t r = check_nominal_match_trait_cap(operand, pattern, o_cap,
    o_eph, p_cap, p_eph, errorf, opt);

  if(!provides)
    return relaxed_result(r, overlap, operand, pattern, errorf, "trait", opt);

  if(!subtype)
    r = deny_concrete_eph_apart(r, operand, pattern, errorf, opt);

#ifndef PONY_NDEBUG
  log_accepted_pair(r, operand, pattern, "trait", opt);
#endif

  return r;
}

static matchtype_t is_trait_match_trait(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(is_bare(operand, opt) != is_bare(pattern, opt))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: %s isn't a subtype of %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab),
        ast_print_type_no_cap(operand, opt->strtab),
        ast_print_type_no_cap(pattern, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  AST_GET_CHILDREN(operand, o_pkg, o_id, o_typeargs);
  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  AST_GET_CHILDREN(pattern, p_pkg, p_id, p_typeargs);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  // If the operand refcap can't match the pattern refcap, deny the match.
  matchtype_t r = check_nominal_match_trait_cap(operand, pattern, o_cap, o_eph,
    p_cap, p_eph, errorf, opt);
  return deny_concrete_eph_apart(r, operand, pattern, errorf, opt);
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

  int saved = mode_enter(MODE_OPERAND_EPH);
  matchtype_t r = is_tuple_match_top_type(operand, pattern, errorf,
    report_reject, opt);
  match_mode = saved;
  return r;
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
      return is_arrow_match_x(operand, pattern, errorf, report_reject, opt);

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
// upper bound of a viewpoint. A union there holds the types the pattern can be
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

  // An unconstrained typeparam can match anything.
  if(pattern_upper == NULL)
    return MATCHTYPE_ACCEPT;

  // Otherwise, match the constraint.
  ok = is_x_match_bound(operand, pattern_upper, errorf, report_reject, opt);
  ast_free_unattached(pattern_upper);
  return ok;
}

static matchtype_t is_x_match_arrow(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // T1 match upperbound(T2->T3)
  // ---
  // T1 match T2->T3
  ast_t* pattern_upper = viewpoint_upper(pattern, opt);

  if(pattern_upper == NULL)
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the pattern type has no upper bounds",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  matchtype_t ok = is_x_match_bound(operand, pattern_upper, errorf,
    report_reject, opt);
  ast_free_unattached(pattern_upper);
  return ok;
}

static matchtype_t is_x_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(pattern) == TK_DONTCARETYPE)
    return MATCHTYPE_ACCEPT;

  if(in_mode(MODE_SOME_VALUE))
  {
    // Match each type that a value can have on its own, so that every member
    // of an intersection pattern accepts the same one.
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

bool matchtype_denied_by_eph(ast_t* operand, ast_t* pattern, pass_opt_t* opt)
{
  int saved = mode_enter(MODE_EPH_NOT_APART);
  bool r = is_matchtype_with_consumed_pattern(operand, pattern, NULL, opt) ==
    MATCHTYPE_ACCEPT;
  match_mode = saved;
  return r;
}

matchtype_t is_extractable(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  indet_scope_t scope = indet_scope_begin(true);
  match_mode |= MODE_EXTRACTABLE | MODE_EPH_NOT_APART;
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

matchtype_t is_matchtype_codegen(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  indet_scope_t scope = indet_scope_begin(true);
  matchtype_t r = is_matchtype_with_consumed_pattern(operand, pattern, NULL,
    opt);
  indet_scope_end(scope, indet);

  if(r != MATCHTYPE_DENY_EPH)
    return r;

  // The pattern type can't be consumed, and is matched as it is only for the
  // proof that no value has both types.
  match_indet_t stopped;
  scope = indet_scope_begin(true);
  bool proof = match_quiet(operand, pattern, opt) == MATCHTYPE_REJECT;
  indet_scope_end(scope, &stopped);
  proof = proof && !stopped.set;
  match_indet_clear(&stopped);
  return proof ? MATCHTYPE_REJECT : MATCHTYPE_DENY_EPH;
}

matchtype_t is_matchtype_subtype_only(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  int saved = mode_enter(MODE_SUBTYPE_ONLY);
  matchtype_t r = match_quiet(operand, pattern, opt);
  match_mode = saved;
  return r;
}

matchtype_t is_matchtype_some_value(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt)
{
  int saved = mode_enter(MODE_SOME_VALUE);
  matchtype_t r = is_matchtype_codegen(operand, pattern, indet, opt);
  match_mode = saved;
  return r;
}
