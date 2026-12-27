#include "isect.h"
#include "../pass/expr.h"
#include "cap.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "ponyassert.h"

typedef enum
{
  // An `&` here is an intersection type.
  AMP_TYPE,

  // An `&` here combines constraints, or lists what a type provides.
  AMP_CONSTRAINT,

  // An `&` here is part of an enclosing intersection type, which is checked as
  // a whole.
  AMP_MEMBER,

  AMP_MEANINGS
} amp_t;

typedef struct isect_check_t
{
  pass_opt_t* opt;

  // Where to report an error, or NULL to report none.
  ast_t* at;

  // The alias references already walked, for each meaning of `&`.
  alias_memo_t* walked[AMP_MEANINGS];

  // Outside nominal types, check only what kind of type each member is.
  bool kinds_only;

  // Don't check the type arguments of nominal types.
  bool skip_typeargs;
} isect_check_t;

// Finds what an `&` at the position of `ast` means. Returns false if types at
// that position are checked elsewhere: a type alias's definition, and its type
// arguments and their defaults, are checked where the alias is used, as parts
// of its expansion, and a constraint copied from an iftype condition or a
// method guard is checked where it is written.
static bool amp_at(ast_t* ast, amp_t* amp)
{
  *amp = AMP_TYPE;
  bool top = true;
  ast_t* child = ast;

  for(ast_t* parent = ast_parent(ast); parent != NULL;
    child = parent, parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_ISECTTYPE:
        if(top && (*amp == AMP_TYPE))
          *amp = AMP_MEMBER;
        break;

      case TK_UNIONTYPE:
      case TK_TUPLETYPE:
      case TK_ARROW:
        break;

      case TK_TYPEALIASREF:
        return false;

      case TK_TYPEREF:
      {
        // An alias used as an expression. Its own type is checked too.
        ast_t* def = (ast_t*)ast_data(parent);
        return (ast_id(child) != TK_TYPEARGS) || (def == NULL) ||
          (ast_id(def) != TK_TYPE);
      }

      case TK_TYPEARGS:
      case TK_NOMINAL:
        top = false;
        break;

      case TK_PROVIDES:
      {
        ast_t* def = ast_parent(parent);

        if((def != NULL) && (ast_id(def) == TK_TYPE))
          return false;

        if(top)
          *amp = AMP_CONSTRAINT;

        return true;
      }

      case TK_TYPEPARAM:
        if(typeparam_origin(parent) != NULL)
          return false;

        if((ast_childidx(parent, 2) == child) &&
          (ast_id(ast_parent(ast_parent(parent))) == TK_TYPE))
          return false;

        if(top && (ast_childidx(parent, 1) == child))
          *amp = AMP_CONSTRAINT;

        return true;

      case TK_IFTYPE:
      case TK_IFTYPEGUARD:
      {
        ast_t* right = ast_childidx(parent, 1);
        ast_t* written = iftype_written_right(parent);

        // The check of the written alias covers the tuple in its place.
        if((written != NULL) && (child == right))
          return false;

        if(top && ((child == right) || (child == written)))
          *amp = AMP_CONSTRAINT;

        return true;
      }

      default:
        return true;
    }
  }

  return true;
}

static bool same_cap_eph_in(ast_t* a, ast_t* b, const viewpoint_case_t* vcase,
  void* env)
{
  pass_opt_t* opt = (pass_opt_t*)env;
  token_id a_cap, a_eph, b_cap, b_eph;

  return viewpoint_one_cap_in(a, vcase, &a_cap, &a_eph, opt) &&
    viewpoint_one_cap_in(b, vcase, &b_cap, &b_eph, opt) &&
    (a_cap == b_cap) && (a_eph == b_eph);
}

// Whether `a` and `b` have the same capability and ephemerality, for every
// capability that their viewpoints can have.
static bool same_cap_eph(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* r_a = NULL;
  ast_t* r_b = NULL;
  bool split = false;

  if(ast_id(a) == TK_ARROW)
    split = viewpoint_reifyarrow_with(a, b, &r_a, &r_b, opt);
  else if(ast_id(b) == TK_ARROW)
    split = viewpoint_reifyarrow_with(b, a, &r_b, &r_a, opt);

  if(split)
  {
    bool ok = true;
    ast_t* c_b = ast_child(r_b);

    for(ast_t* c_a = ast_child(r_a); ok && (c_a != NULL);
      c_a = ast_sibling(c_a), c_b = ast_sibling(c_b))
      ok = same_cap_eph(c_a, c_b, opt);

    ast_free_unattached(r_a);
    ast_free_unattached(r_b);
    return ok;
  }

  // Members read through one iso^ or trn^ are downgraded to val together.
  if((ast_id(a) == TK_ARROW) || (ast_id(b) == TK_ARROW))
    return viewpoint_every_case(a, b, same_cap_eph_in, opt, opt);

  token_id a_cap = type_cap(a);
  token_id a_eph = type_eph(a);
  token_id b_cap = type_cap(b);
  token_id b_eph = type_eph(b);
  cap_aliasing(&a_cap, &a_eph);
  cap_aliasing(&b_cap, &b_eph);
  return (a_cap == b_cap) && (a_eph == b_eph);
}

// What `member` is, if it can't be a member of an intersection type. NULL if
// it is a trait or an interface.
static const char* forbidden_kind(ast_t* member)
{
  while(ast_id(member) == TK_ARROW)
    member = ast_childidx(member, 1);

  switch(ast_id(member))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(member);
      pony_assert(def != NULL);

      switch(ast_id(def))
      {
        case TK_CLASS: return "a class";
        case TK_ACTOR: return "an actor";
        case TK_PRIMITIVE: return "a primitive";
        case TK_STRUCT: return "a struct";
        default: return NULL;
      }
    }

    case TK_TYPEPARAMREF: return "a type parameter";
    case TK_UNIONTYPE: return "a union type";
    case TK_TUPLETYPE: return "a tuple type";
    default: return NULL;
  }
}

// Appends the members of `isect` to `members`, with the members of nested
// intersections and of aliases to intersections in place of them.
static void collect_members(ast_t* isect, ast_t* members, alias_memo_t* seen,
  pass_opt_t* opt)
{
  for(ast_t* child = ast_child(isect); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = child;

    if(ast_id(child) == TK_TYPEALIASREF)
    {
      const void* ignored;

      if(alias_memo_get(seen, child, &ignored))
        continue;

      alias_memo_put(seen, child, NULL);
      member = typealias_unfold_keep_isects(child);

      if(member == NULL)
        continue;
    }

    // A member is a value, so `(C ref | C box)` is `C box` here.
    if(ast_id(member) == TK_UNIONTYPE)
    {
      ast_t* folded = fold_as_value(member, opt);

      if(folded != member)
      {
        if(member != child)
          ast_free_unattached(member);

        member = folded;
      }
    }

    if(ast_id(member) == TK_ISECTTYPE)
      collect_members(member, members, seen, opt);
    else
      ast_append(members, member);

    if(member != child)
      ast_free_unattached(member);
  }
}

// `advice` can be NULL.
static bool isect_error(isect_check_t* check, ast_t* isect, const char* fmt,
  ast_t* a, const char* text, const char* advice)
{
  if(check->at == NULL)
    return false;

  errorframe_t frame = NULL;
  ast_error_frame(&frame, check->at, fmt,
    ast_print_type(a, check->opt->strtab), text);

  if(ast_id(check->at) == TK_TYPEALIASREF)
    ast_error_frame(&frame, isect, "the intersection type is here");

  if(advice != NULL)
    ast_error_frame(&frame, check->at, "%s", advice);

  errorframe_report(&frame, check->opt->check.errors);
  return false;
}

static bool check_isect(isect_check_t* check, ast_t* isect)
{
  pass_opt_t* opt = check->opt;
  ast_t* members = ast_from(isect, TK_ISECTTYPE);
  alias_memo_t* seen = alias_memo_create();
  collect_members(isect, members, seen, opt);
  alias_memo_free(seen);

  bool ok = true;
  ast_t* first = ast_child(members);

  for(ast_t* m = first; ok && (m != NULL); m = ast_sibling(m))
  {
    const char* kind = forbidden_kind(m);

    if(kind != NULL)
    {
      ok = isect_error(check, isect, "%s is %s, so it can't be a member of an "
        "intersection type: only traits and interfaces can", m, kind,
        (ast_id(m) == TK_TYPEPARAMREF) ? "combine the types in the "
          "constraint of a type parameter instead" : NULL);
      break;
    }

    if(check->kinds_only)
      continue;

    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;

    if((ast_id(m) == TK_ARROW) &&
      !viewpoint_possible_caps(m, caps, ephs, &count, opt))
    {
      ok = isect_error(check, isect, "%s can't be a member of an intersection "
        "type: its viewpoint can be tag, which can't read %s", m,
        ast_print_type(ast_childidx(m, 1), opt->strtab), NULL);
      break;
    }

    // Having the same capability is transitive, so comparing each member with
    // the first is enough.
    if((m != first) && !same_cap_eph(first, m, opt))
      ok = isect_error(check, isect, "%s and %s can't be members of the same "
        "intersection type: every member must have the same capability and "
        "ephemerality", first, ast_print_type(m, opt->strtab), NULL);
  }

  ast_free_unattached(members);
  return ok;
}

static bool walk_all(pass_opt_t* opt, ast_t* type, ast_t* at, amp_t amp,
  bool kinds_only);

// Checks each intersection type in `type`, which comes from expanding an alias.
static bool walk(isect_check_t* check, ast_t* type, amp_t amp)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      if(amp == AMP_TYPE)
      {
        if(!check_isect(check, type))
          return false;

        amp = AMP_MEMBER;
      }
      break;

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      break;

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(check->walked[amp], type, &ignored))
        return true;

      alias_memo_put(check->walked[amp], type, NULL);
      ast_t* unfolded = typealias_unfold_keep_isects(type);

      if(unfolded == NULL)
        return true;

      bool ok = walk(check, unfolded, amp);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      if(check->skip_typeargs)
        return true;

      // A viewpoint doesn't change the capabilities inside a nominal type.
      if(check->kinds_only)
        return walk_all(check->opt, type, check->at, AMP_TYPE, false);

      amp = AMP_TYPE;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!walk(check, child, amp))
      return false;
  }

  return true;
}

static bool walk_with_memos(isect_check_t* check, ast_t* type, amp_t amp)
{
  for(int i = 0; i < AMP_MEANINGS; i++)
    check->walked[i] = alias_memo_create();

  bool ok = walk(check, type, amp);

  for(int i = 0; i < AMP_MEANINGS; i++)
    alias_memo_free(check->walked[i]);

  return ok;
}

static bool walk_all(pass_opt_t* opt, ast_t* type, ast_t* at, amp_t amp,
  bool kinds_only)
{
  isect_check_t check = {opt, at, {NULL}, kinds_only, false};
  return walk_with_memos(&check, type, amp);
}

bool isect_types_valid(ast_t* type, pass_opt_t* opt)
{
  return walk_all(opt, type, NULL, AMP_TYPE, false);
}

bool isect_types_valid_outside_typeargs(ast_t* type, pass_opt_t* opt)
{
  isect_check_t check = {opt, NULL, {NULL}, false, true};
  return walk_with_memos(&check, type, AMP_TYPE);
}

bool check_viewed_alias_isects(pass_opt_t* opt, ast_t* ref)
{
  pony_assert(ast_id(ref) == TK_TYPEALIASREF);
  return walk_all(opt, ref, ref, AMP_TYPE, true);
}

bool check_isect_types(pass_opt_t* opt, ast_t* ast)
{
  if(is_addressof_type(opt->check.frame->type, opt))
    return true;

  pony_assert((ast_id(ast) == TK_ISECTTYPE) ||
    (ast_id(ast) == TK_TYPEALIASREF));
  amp_t amp;

  if(!amp_at(ast, &amp))
    return true;

  if(ast_id(ast) == TK_TYPEALIASREF)
    return walk_all(opt, ast, ast, amp, false);

  // The types inside a written intersection are in the tree, so they are
  // checked on their own.
  isect_check_t check = {opt, ast, {NULL}, false, false};
  return (amp != AMP_TYPE) || check_isect(&check, ast);
}
