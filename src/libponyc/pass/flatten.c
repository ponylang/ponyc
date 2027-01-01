#include "flatten.h"
#include "refer.h"
#include "sugar.h"
#include "../ast/printbuf.h"
#include "../ast/stringtab.h"
#include "../pkg/program.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/compattype.h"
#include "../type/isect.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../type/written_type.h"
#include "../verify/fun.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdlib.h>
#include <string.h>

// Whether `type` is in a type argument that comes from an alias's default.
static bool in_alias_default(ast_t* type)
{
  for(ast_t* parent = ast_parent(type); parent != NULL;
    type = parent, parent = ast_parent(type))
  {
    if((ast_id(parent) == TK_TYPEARGS) && (ast_parent(parent) != NULL) &&
      (ast_id(ast_parent(parent)) == TK_TYPEALIASREF) &&
      ast_checkflag(type, AST_FLAG_DEFAULT_TYPEARG))
      return true;
  }

  return false;
}

// A struct or a bare type can't be a member of a union or intersection type.
// Checks `left` and `right`, the two sides of a written union or intersection
// `ast`, before they are flattened into it. A side that is itself a union or
// intersection was checked when it was visited. A type that the compiler
// wrote (AST_FLAG_SYNTHESIZED) is skipped, because it comes from types that
// are checked where the program wrote them. The default of an alias's type
// parameter is also skipped at a use of that alias, because written_type_check
// checks it there.
// Both sides must still be in `ast`: if it's in the body of a recursive alias,
// the check can expand that alias.
static ast_result_t check_forbidden_members(pass_opt_t* opt, ast_t* ast,
  ast_t* left, ast_t* right)
{
  if(ast_checkflag(ast, AST_FLAG_SYNTHESIZED) || in_alias_default(ast))
    return AST_OK;

  ast_result_t r = AST_OK;
  ast_t* sides[2] = {left, right};

  for(int i = 0; i < 2; i++)
  {
    ast_t* m = sides[i];

    if(ast_checkflag(m, AST_FLAG_SYNTHESIZED))
      continue;

    union_member_t kind = type_union_member(m, opt);

    if(kind == UNION_MEMBER_OK)
      continue;

    ast_error(opt->check.errors, m, "%s is %s, so it can't be a member of %s",
      ast_print_type(m, opt->strtab), union_member_desc(kind),
      typeexpr_desc(ast));
    r = AST_ERROR;
  }

  return r;
}

static ast_result_t flatten_union(pass_opt_t* opt, ast_t* ast)
{
  // Flatten unions without testing subtyping. This will be tested after the
  // traits pass, when we have full subtyping information.
  ast_result_t r = AST_OK;

  if(ast_childcount(ast) == 2)
  {
    AST_GET_CHILDREN(ast, left, right);
    r = check_forbidden_members(opt, ast, left, right);
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    child = typeexpr_hoist_same_kind_child(child);

  return r;
}

static ast_result_t flatten_isect(pass_opt_t* opt, ast_t* ast)
{
  // Flatten intersections without testing subtyping. This is to preserve any
  // type guarantees that an element in the intersection might make.
  // If no type argument meets a narrowing, its capability depends on the order
  // in which the capabilities are combined: trn & (box & #read) is trn, but
  // trn & box & #read is empty. Merging a nested intersection changes that.
  if(typeexpr_in_built_constraint(ast))
    return AST_OK;

  ast_result_t r = AST_OK;

  if(ast_childcount(ast) == 2)
  {
    AST_GET_CHILDREN(ast, left, right);
    r = check_forbidden_members(opt, ast, left, right);
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    child = typeexpr_hoist_same_kind_child(child);

  return r;
}

// What a condition, or a constraint that the compiler built, can't hold after
// its type aliases are expanded. For a constraint that the program wrote,
// check_constraint in written_type.c has these rules, and report_written_error
// reports the error.
typedef enum
{
  FORBIDDEN_NONE,
  FORBIDDEN_TUPLE,
  FORBIDDEN_ARROW
} forbidden_t;

// The memo stores a pointer, so each recorded kind points into this table.
static const forbidden_t forbidden_kinds[] =
{
  FORBIDDEN_NONE,
  FORBIDDEN_TUPLE,
  FORBIDDEN_ARROW
};

// The kind of the first forbidden type in `type`: the type itself, a union or
// intersection member, or a type behind an alias reference or with recorded
// steps. Type arguments, lambda type signatures and tuple elements are not part
// of the constraint, so the walk doesn't enter them.
static forbidden_t forbidden_walk(ast_t* type, alias_memo_t* memo,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return FORBIDDEN_TUPLE;

    case TK_ARROW:
    {
      if(viewpoint_recorded_type(type) == NULL)
        return FORBIDDEN_ARROW;

      ast_t* recorded = viewpoint_only_steps(type, opt);

      if(recorded == NULL)
        return FORBIDDEN_NONE;

      forbidden_t found = forbidden_walk(recorded, memo, opt);
      ast_free_unattached(recorded);
      return found;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // A constraint may not be flattened yet, so a member can be a union or
      // an intersection.
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        forbidden_t found = forbidden_walk(child, memo, opt);

        if(found != FORBIDDEN_NONE)
          return found;
      }

      return FORBIDDEN_NONE;

    case TK_TYPEALIASREF:
    {
      // The result for an alias reference depends only on the reference.
      const void* known;

      if(alias_memo_get(memo, type, &known))
        return *(const forbidden_t*)known;

      ast_t* unfolded = typealias_unfold_nested(type);
      forbidden_t found = FORBIDDEN_NONE;

      if(unfolded != NULL)
      {
        found = forbidden_walk(unfolded, memo, opt);
        ast_free_unattached(unfolded);
      }

      alias_memo_put(memo, type, &forbidden_kinds[found]);
      return found;
    }

    default:
      return FORBIDDEN_NONE;
  }
}

// Mark in `used` each of `typeparams` that `type`, the default of a later one,
// uses outside the type arguments of nominal types. This doesn't enter written
// viewpoints, because a constraint with one is an error anyway.
static void mark_used_by_default(ast_t* type, ast_t* typeparams, bool* used)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      size_t i = typealias_typeparam_index(typeparams, type);

      if(i != SIZE_MAX)
        used[i] = true;

      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        mark_used_by_default(child, typeparams, used);

      return;

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if(alias_paths_without(typealias_param_paths(def, i),
          ALIAS_PATH_NOMINAL) != 0)
          mark_used_by_default(arg, typeparams, used);
      }

      return;
    }

    case TK_ARROW:
    {
      ast_t* recorded = viewpoint_recorded_type(type);

      if(recorded != NULL)
        mark_used_by_default(recorded, typeparams, used);

      return;
    }

    default: {}
  }
}

// For each type argument of `ref`, a reference to an alias, whether the
// expansion has it outside the type arguments of nominal types, directly or
// through the default of a later type parameter as mark_used_by_default finds
// it. Sets `count` to the number of type arguments. The caller frees the result
// with ponyint_pool_free_size. Returns NULL when there are none.
static bool* used_typeargs(ast_t* ref, size_t* count)
{
  ast_t* def = (ast_t*)ast_data(ref);
  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ref, 1);
  *count = ast_childcount(typeargs);

  if(*count == 0)
    return NULL;

  bool* used = (bool*)ponyint_pool_alloc_size(*count * sizeof(bool));

  for(size_t i = 0; i < *count; i++)
  {
    used[i] = alias_paths_without(typealias_param_paths(def, i),
      ALIAS_PATH_NOMINAL) != 0;
  }

  // A valid default depends only on the type parameters before it (any
  // reference to itself or a later parameter is eliminated by viewpoint
  // simplification or an unused type argument of a renaming alias), so going
  // backwards marks a type parameter before its own default is looked at.
  for(size_t i = *count; i > 0; i--)
  {
    if(used[i - 1] && ast_checkflag(ast_childidx(typeargs, i - 1),
      AST_FLAG_DEFAULT_TYPEARG))
      mark_used_by_default(ast_childidx(ast_childidx(typeparams, i - 1), 2),
        typeparams, used);
  }

  return used;
}

static void tuple_error(pass_opt_t* opt, ast_t* constraint)
{
  ast_error(opt->check.errors, constraint, "constraint contains a tuple; "
    "tuple types can't be used as type constraints");
}

static void viewpoint_error(pass_opt_t* opt, ast_t* constraint)
{
  ast_error(opt->check.errors, constraint, "constraint contains an arrow type; "
    "arrow types can't be used as type constraints");
}

// The kind of a forbidden type in `type`. A viewpoint that unfolding an alias
// reduces counts only if there is no other forbidden type.
static forbidden_t forbidden_kind(ast_t* type, alias_memo_t* memo,
  pass_opt_t* opt)
{
  forbidden_t found = forbidden_walk(type, memo, opt);

  if(found != FORBIDDEN_NONE)
    return found;

  return written_type_has_arrow(type) ? FORBIDDEN_ARROW : FORBIDDEN_NONE;
}

// Report a tuple or an arrow in `constraint`.
static bool check_forbidden_constraint(pass_opt_t* opt, ast_t* constraint)
{
  alias_memo_t* memo = alias_memo_create();
  forbidden_t kind = forbidden_kind(constraint, memo, opt);
  alias_memo_free(memo);

  switch(kind)
  {
    case FORBIDDEN_NONE:
      return true;

    case FORBIDDEN_TUPLE:
      tuple_error(opt, constraint);
      return false;

    case FORBIDDEN_ARROW:
      viewpoint_error(opt, constraint);
      return false;
  }

  return true;
}

// Whether the viewpoint origin `type` is always one concrete type, or only
// changes the capability of what is read through it. If a type parameter in it
// isn't constructable, that's `*param`.
static bool origin_is_concrete(ast_t* type, ast_t** param, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_THISTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return true;

    case TK_NOMINAL:
      return is_concrete(type);

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(is_constructable(def))
        return true;

      *param = def;
      return false;
    }

    case TK_ARROW:
      // The left side is a viewpoint too, so it has its own check.
      return origin_is_concrete(ast_childidx(type, 1), param, opt);

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!origin_is_concrete(child, param, opt))
          return false;
      }

      return admits_only_concrete(type, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold_defer_arrows(type);
      bool ok = (unfolded != NULL) && origin_is_concrete(unfolded, param, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  return false;
}

// Whether something can be read through every value of the viewpoint origin
// `type`.
static bool origin_is_readable(ast_t* type, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_THISTYPE:
      return true;

    case TK_TAG:
      return false;

    default: {}
  }

  if(!viewpoint_possible_caps(type, caps, ephs, &count, opt))
    return false;

  for(int i = 0; i < count; i++)
  {
    // An `iso!` is a tag.
    cap_aliasing(&caps[i], &ephs[i]);

    if(caps[i] == TK_TAG)
      return false;
  }

  return true;
}

// Check that `origin` can be a viewpoint. Errors are at `at`.
static bool check_origin(pass_opt_t* opt, ast_t* origin, ast_t* at)
{
  if(ast_id(origin) == TK_ERRORTYPE)
    return false;

  ast_t* param = NULL;

  if(!origin_is_concrete(origin, &param, opt))
  {
    if(ast_id(origin) == TK_TYPEPARAMREF)
      ast_error(opt->check.errors, at,
        "type parameter '%s' can't be a viewpoint, because it isn't always one "
        "concrete type", ast_name(ast_child(origin)));
    else
      ast_error(opt->check.errors, at,
        "%s can't be a viewpoint, because it isn't always one concrete type",
        ast_print_type(origin, opt->strtab));

    if(param != NULL)
      explain_not_constructable(param, opt);

    return false;
  }

  if(!origin_is_readable(origin, opt))
  {
    ast_error(opt->check.errors, at,
      "%s can't be a viewpoint, because it can be a tag, and nothing can be "
      "read through a tag", ast_print_type(origin, opt->strtab));
    return false;
  }

  return true;
}

// Check a type parameter that a program wrote as a viewpoint, directly or
// through an alias. The type parameters of an alias are checked where the alias
// is used.
static bool check_written_origin(pass_opt_t* opt, ast_t* origin)
{
  if(typealias_param_in(origin))
    return true;

  // A type parameter has an invalid constraint, which flatten reports.
  if(!viewpoint_typeparams_have_caps(origin))
    return false;

  return check_origin(opt, origin, origin);
}

// Whether `type` has a viewpoint in it, or an alias that can have one.
static bool can_have_viewpoint(ast_t* type)
{
  if((ast_id(type) == TK_ARROW) || (ast_id(type) == TK_TYPEALIASREF))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(can_have_viewpoint(child))
      return true;
  }

  return false;
}

// Whether `type` has a reference to an alias with a type argument that can have
// a viewpoint.
static bool has_viewpoint_argument(ast_t* type)
{
  if((ast_id(type) == TK_TYPEALIASREF) &&
    can_have_viewpoint(ast_childidx(type, 1)))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(has_viewpoint_argument(child))
      return true;
  }

  return false;
}

// Whether a type argument for the alias `def` might be in the left side of a
// viewpoint, in the alias's body or its type parameters. This can be true when
// none is.
static bool alias_has_origin_param(ast_t* def)
{
  ast_t* params = ast_childidx(def, 1);

  // typealias_param_paths leaves out what an alias in the body doesn't use.
  if(can_have_viewpoint(params) ||
    has_viewpoint_argument(typealias_body(def)))
    return true;

  for(alias_viewpoint_t* v = program_alias_viewpoints(def); v != NULL;
    v = v->next)
  {
    if(v->def == def)
      return true;
  }

  size_t count = ast_childcount(params);

  for(size_t i = 0; i < count; i++)
  {
    if(alias_paths_with(typealias_param_paths(def, i),
      ALIAS_PATH_ARROW_LEFT) != 0)
      return true;
  }

  return false;
}

// Check that the left side of `arrow` is something a program can write there.
static bool check_left_side(pass_opt_t* opt, ast_t* arrow)
{
  if(viewpoint_left_side_ok(arrow))
    return true;

  ast_t* left = ast_child(arrow);

  // An alias's default put this type here. check_alias_viewpoints_in reports it
  // at the use of the alias.
  if(((ast_id(left) == TK_TUPLETYPE) ||
    !ast_arrow_has_unbuilt_left(arrow)) && in_alias_default(arrow))
    return true;

  if(ast_id(left) == TK_TAG)
  {
    ast_error(opt->check.errors, left,
      "a tag can't be a viewpoint, because nothing can be read through it");
    return false;
  }

  // An arrow's position is that of its `->`.
  while(ast_id(left) == TK_ARROW)
    left = ast_child(left);

  ast_error(opt->check.errors, left,
    "only 'this', refcaps, and type parameters can be viewpoints");
  return false;
}

// A reference to an alias that a check of viewpoints still has to look at.
typedef struct origin_work_t
{
  ast_t* ref;
  bool in_constraint;
  struct origin_work_t* next;
} origin_work_t;

// One check of the viewpoints in an alias.
typedef struct origin_check_t
{
  // The reference that the program wrote. Errors are here.
  ast_t* at;

  // The references that are found already, as a type and as a constraint.
  alias_memo_t* types;
  alias_memo_t* constraints;

  // What origin_key gives for the references that are found already in a
  // constraint, a default type argument or a type argument that a renaming
  // alias drops, or to an alias whose type arguments grow.
  strlist_t* keys;

  // The references that are found but not looked at, oldest first. That way, a
  // key goes into `keys` with a reference that few steps lead to. The type
  // arguments can get larger with each step.
  origin_work_t* work;
  origin_work_t* last_work;
} origin_check_t;

// Add the capabilities that `type` can have, or `?` if it can have none.
static void add_caps_key(printbuf_t* key, ast_t* type, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, &count, opt))
  {
    printbuf(key, "?");
    return;
  }

  uint32_t set = 0;

  for(int i = 0; i < count; i++)
  {
    uint32_t eph = (ephs[i] == TK_NONE) ? 0 :
      ((ephs[i] == TK_EPHEMERAL) ? 1 : 2);
    pony_assert((caps[i] >= TK_ISO) && (caps[i] <= TK_TAG));
    set |= (uint32_t)1 << (((uint32_t)(caps[i] - TK_ISO) * 3) + eph);
  }

  printbuf(key, "%x", set);
}

// Add a string for each class, type parameter, tuple and intersection that
// `type` is or has as a member of a union, without its type arguments. Each
// string is in `parts` only once.
static void add_origin_parts(strlist_t** parts, ast_t* type, pass_opt_t* opt)
{
  printbuf_t* key = NULL;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        add_origin_parts(parts, child, opt);
      return;

    case TK_ARROW:
      add_origin_parts(parts, ast_childidx(type, 1), opt);
      key = printbuf_new();
      printbuf(key, "->");
      add_caps_key(key, type, opt);
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold_defer_arrows(type);

      if(unfolded != NULL)
      {
        add_origin_parts(parts, unfolded, opt);
        ast_free_unattached(unfolded);
        return;
      }

      key = printbuf_new();
      printbuf(key, "alias");
      break;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      key = printbuf_new();
      printbuf(key, "%p ", ast_data(type));
      add_caps_key(key, type, opt);
      break;

    default:
      // A tuple or an intersection can't be a viewpoint, whatever is in it.
      key = printbuf_new();
      printbuf(key, "%d", ast_id(type));
      break;
  }

  const char* part = stringtab(opt->strtab, key->m);
  printbuf_free(key);

  if(strlist_find(*parts, part) == NULL)
    *parts = strlist_push(*parts, part);
}

static int compare_parts(const void* a, const void* b)
{
  return strcmp(*(const char* const*)a, *(const char* const*)b);
}

// Add what makes the type argument `type` a viewpoint or not. The order of the
// members of a union doesn't matter.
static void add_origin_key(printbuf_t* key, ast_t* type, pass_opt_t* opt)
{
  strlist_t* parts = NULL;
  add_origin_parts(&parts, type, opt);
  size_t count = strlist_length(parts);
  size_t size = count * sizeof(const char*);
  const char** sorted = (const char**)ponyint_pool_alloc_size(size);
  size_t i = 0;

  for(strlist_t* p = parts; p != NULL; p = strlist_next(p))
    sorted[i++] = strlist_data(p);

  qsort((void*)sorted, count, sizeof(const char*), compare_parts);

  for(i = 0; i < count; i++)
    printbuf(key, "%s|", sorted[i]);

  printbuf(key, ",");
  ponyint_pool_free_size(size, (void*)sorted);
  strlist_free(parts);
}

// A string that is the same for two references to an alias if their type
// arguments are the same apart from what is inside a class's type arguments, a
// tuple or an intersection. There are only so many of these strings, however
// large the type arguments get.
static const char* origin_key(ast_t* ref, bool in_constraint, pass_opt_t* opt)
{
  printbuf_t* key = printbuf_new();
  printbuf(key, "%d %p,", in_constraint, ast_data(ref));

  for(ast_t* arg = ast_child(ast_childidx(ref, 1)); arg != NULL;
    arg = ast_sibling(arg))
    add_origin_key(key, arg, opt);

  const char* result = stringtab(opt->strtab, key->m);
  printbuf_free(key);
  return result;
}

// Look at `ref` later, unless none of its type arguments can be the left side
// of a viewpoint or the check has found it before. `can_grow` is whether it's
// in a constraint, a default type argument or a type argument that a renaming
// alias drops. Takes `ref`.
static void add_alias_origins(pass_opt_t* opt, ast_t* ref, bool in_constraint,
  bool can_grow, origin_check_t* check)
{
  alias_memo_t** found = in_constraint ? &check->constraints : &check->types;
  const void* ignored;

  // The type parameters of an alias around `ref` don't have their types yet.
  if(!alias_has_origin_param((ast_t*)ast_data(ref)) ||
    typealias_param_in(ast_childidx(ref, 1)) ||
    alias_memo_get(*found, ref, &ignored))
  {
    ast_free_unattached(ref);
    return;
  }

  // The type arguments in a constraint can get larger each time, and so can the
  // ones in an alias body that no alias uses. Then `found` never has the next
  // reference. This check has to look at those type arguments too, because a
  // viewpoint in one can be an error.
  const alias_growth_t* growth = program_alias_growth((ast_t*)ast_data(ref));

  if(can_grow || ((growth != NULL) && growth->grows))
  {
    const char* key = origin_key(ref, in_constraint, opt);

    if(strlist_find(check->keys, key) != NULL)
    {
      ast_free_unattached(ref);
      return;
    }

    check->keys = strlist_push(check->keys, key);
  }

  alias_memo_add(found, ref, NULL);
  origin_work_t* work = POOL_ALLOC(origin_work_t);
  work->ref = ref;
  work->in_constraint = in_constraint;
  work->next = NULL;

  if(check->work == NULL)
    check->work = work;
  else
    check->last_work->next = work;

  check->last_work = work;
}

// Check the viewpoints in `type`, a part of the definition of the alias that
// `work` names, with the type arguments there. A viewpoint that is itself a
// constraint is an error whatever its left side is, so with `in_constraint`,
// this only checks those in type arguments. `can_grow` is the one of
// add_alias_origins.
static bool check_origins_in(pass_opt_t* opt, ast_t* type, origin_work_t* work,
  bool in_constraint, bool can_grow, origin_check_t* check)
{
  ast_t* params = ast_childidx((ast_t*)ast_data(work->ref), 1);
  ast_t* args = ast_childidx(work->ref, 1);

  if(!in_constraint && (ast_id(type) == TK_ARROW) &&
    typealias_param_in(ast_child(type)))
  {
    ast_t* origin = reify(ast_child(type), params, args, opt, true);
    // A constraint without a capability is an error by itself.
    bool ok = !viewpoint_typeparams_have_caps(origin) ||
      check_origin(opt, origin, check->at);
    ast_free_unattached(origin);

    if(!ok)
    {
      ast_error_continue(opt->check.errors, type,
        "the alias uses it as a viewpoint here");
      return false;
    }
  }

  if((ast_id(type) == TK_TYPEALIASREF) &&
    alias_has_origin_param((ast_t*)ast_data(type)))
  {
    // Reify only the type arguments. For an alias that stands for one of its
    // type parameters, reifying the reference gives that type argument.
    ast_t* ref = ast_dup(type);
    ast_t* ref_args = ast_childidx(ref, 1);
    ast_t* reified = reify(ref_args, params, args, opt, true);
    ast_replace(&ref_args, reified);
    add_alias_origins(opt, ref, in_constraint, can_grow, check);
  }

  if(ast_id(type) == TK_TYPEARGS)
    in_constraint = false;

  // Reification replaces a renaming reference by one of its type arguments. The
  // others can get larger each time too, and program_alias_growth doesn't show
  // that.
  size_t kept = ((ast_id(type) == TK_TYPEARGS) &&
    (ast_id(ast_parent(type)) == TK_TYPEALIASREF)) ?
    typealias_ref_renames(ast_parent(type)) : SIZE_MAX;
  size_t i = 0;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child), i++)
  {
    bool dropped = (kept != SIZE_MAX) && (kept != i);

    if(!check_origins_in(opt, child, work, in_constraint, can_grow || dropped,
      check))
      return false;
  }

  return true;
}

// Check the viewpoints in the definition of the alias that `work` names. Adds
// the aliases in it to `check`.
static bool check_alias_origins(pass_opt_t* opt, origin_work_t* work,
  origin_check_t* check)
{
  ast_t* def = (ast_t*)ast_data(work->ref);
  ast_t* args = ast_childidx(work->ref, 1);

  for(alias_viewpoint_t* v = program_alias_viewpoints(def); v != NULL;
    v = v->next)
  {
    if((v->def == def) && ((v->default_of == SIZE_MAX) ||
      ast_checkflag(ast_childidx(args, v->default_of),
        AST_FLAG_DEFAULT_TYPEARG)) &&
      !check_origins_in(opt, v->arrow, work, false, v->in_params, check))
      return false;
  }

  ast_t* param = ast_child(ast_childidx(def, 1));
  ast_t* arg = ast_child(args);

  while((param != NULL) && (arg != NULL))
  {
    AST_GET_CHILDREN(param, id, constraint, default_type);

    if(!check_origins_in(opt, constraint, work, true, true, check))
      return false;

    if(ast_checkflag(arg, AST_FLAG_DEFAULT_TYPEARG) &&
      !check_origins_in(opt, default_type, work, false, true, check))
      return false;

    param = ast_sibling(param);
    arg = ast_sibling(arg);
  }

  return check_origins_in(opt, typealias_body(def), work, work->in_constraint,
    false, check);
}

// Check the viewpoints that the type arguments of `ref`, a reference to an
// alias, are the left side of once the alias is expanded.
static bool check_alias_viewpoints_in(pass_opt_t* opt, ast_t* ref,
  bool in_constraint)
{
  if(!alias_has_origin_param((ast_t*)ast_data(ref)))
    return true;

  origin_check_t check;
  memset(&check, 0, sizeof(check));
  check.at = ref;
  add_alias_origins(opt, ast_dup(ref), in_constraint, false, &check);
  bool ok = true;

  while(check.work != NULL)
  {
    origin_work_t* work = check.work;
    check.work = work->next;
    ok = ok && check_alias_origins(opt, work, &check);
    ast_free_unattached(work->ref);
    POOL_FREE(origin_work_t, work);
  }

  strlist_free(check.keys);
  alias_memo_free(check.types);
  alias_memo_free(check.constraints);
  return ok;
}


// Report a capability set that reaches a type parameter. `at` is the place of
// the error.
static void report_set_on_param(pass_opt_t* opt, written_error_t* e, ast_t* at)
{
  errors_t* errors = opt->check.errors;
  ast_t* param = (e->param != NULL) ? e->param : e->node;
  const char* name = ast_name(ast_child(param));
  const char* cap = cap_print(e->cap);
  bool direct = e->at == e->node;
  bool alias = ast_id(e->node) == TK_TYPEALIASREF;

  // The type parameter can also be in another alias in the type argument.
  for(ast_t* p = e->param; !direct && (p != NULL) && (p != e->at);
    p = ast_parent(p))
    alias = alias || (ast_id(p) == TK_TYPEALIASREF);

  if(alias)
    ast_error(errors, at,
      "can't apply a capability set to an alias to a type parameter");
  else
    ast_error(errors, at,
      "can't apply a capability set to type parameter '%s'", name);

  if((alias || !direct) && (ast_id(param) == TK_TYPEPARAMREF))
    ast_error_continue(errors, param, "the capability set would apply to type "
      "parameter '%s', and a capability set can't change a type parameter's "
      "capability", name);

  // The advice below is about how to write the capability set. If the set is in
  // an alias, it isn't written at this use, so the advice doesn't apply.
  if(!direct)
    return;

  if((opt->check.frame->iftype_constraint != NULL) ||
    in_typeparam_constraint(e->node))
    ast_error_continue(errors, param,
      "write '%s', or '(%s & %s)' to intersect it with '%s'",
      name, name, cap, cap);
}

static void report_written_error(pass_opt_t* opt, written_error_t* e)
{
  bool direct = e->at == e->node;
  ast_t* at = e->at;
  errors_t* errors = opt->check.errors;

  // Report a capability that the program wrote here at the capability, but an
  // error for a bare type at the type.
  if(direct && (e->cap != TK_NONE) && (e->kind != WRITTEN_ERROR_BARE_CAP))
    at = (ast_id(at) == TK_TYPEALIASREF) ? ast_childidx(at, 2) :
      type_cap_pos(at);

  // Checks of different types can find the same error in the definition of an
  // alias, as if each had a copy of it. Then only the first one is shown.
  ast_mark_copied(at, COPY_SAME);

  switch(e->kind)
  {
    case WRITTEN_ERROR_TUPLE:
      tuple_error(opt, at);
      break;

    case WRITTEN_ERROR_ARROW:
      viewpoint_error(opt, at);
      break;

    case WRITTEN_ERROR_EPHEMERAL:
      if(!direct || (ast_id(e->node) == TK_TYPEALIASREF))
        ast_error(errors, at,
          "can't use an ephemeral (^) type in a type parameter constraint, "
          "including through a type alias");
      else
        ast_error(errors, at,
          "can't specify ephemeral (^) in a type parameter constraint");
      break;

    case WRITTEN_ERROR_TUPLE_CAP:
      ast_error(errors, at, "can't apply a capability to a tuple%s",
        direct ? " type alias" : "");
      ast_error_continue(errors, e->at, "a tuple has no capability of its "
        "own; put capabilities on its elements");
      break;

    case WRITTEN_ERROR_BARE_CAP:
      ast_error(errors, at, "can't apply capability '%s' to a bare type; bare "
        "types always have 'val' capability", cap_print(e->cap));
      break;

    case WRITTEN_ERROR_SET_ON_PARAM:
      report_set_on_param(opt, e, at);
      break;

    case WRITTEN_ERROR_STRUCT_MEMBER:
    case WRITTEN_ERROR_BARE_MEMBER:
    {
      const char* place = typeexpr_desc(ast_parent(e->node));
      ast_error(errors, at,
        "%s can't be a member of %s, including through a type alias",
        union_member_desc((e->kind == WRITTEN_ERROR_STRUCT_MEMBER) ?
          UNION_MEMBER_STRUCT : UNION_MEMBER_BARE), place);
      ast_error_continue(errors, e->node, "it becomes a member of %s here",
        place);
      return;
    }

    case WRITTEN_ERROR_STRUCT_TYPEARG:
    case WRITTEN_ERROR_BARE_TYPEARG:
      ast_error(errors, at, "%s can't be a type argument of %s, including "
        "through a type alias",
        union_member_desc((e->kind == WRITTEN_ERROR_STRUCT_TYPEARG) ?
          UNION_MEMBER_STRUCT : UNION_MEMBER_BARE),
        ast_name(ast_childidx(ast_parent(ast_parent(e->node)), 1)));
      ast_error_continue(errors, e->node, "it becomes a type argument here");
      return;

    case WRITTEN_ERROR_NOT_STRUCT_TYPEARG:
      ast_error(errors, at, "the type argument to NullablePointer must be a "
        "struct, also when a type alias passes it on");
      ast_error_continue(errors, e->node, "the type argument is here");
      return;

    case WRITTEN_ERROR_LIMIT:
      ast_error(errors, at, "type alias expansion is too complex to check");
      return;
  }

  if(!direct)
    ast_error_continue(errors, e->node, (e->cap != TK_NONE) ?
      "the capability is applied here" : "the constraint is here");
}

static bool has_unresolved_name(ast_t* type)
{
  if((ast_id(type) == TK_NOMINAL) && (ast_data(type) == NULL))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if((typealias_is_type_node(child) || (ast_id(child) == TK_TYPEARGS)) &&
      has_unresolved_name(child))
      return true;
  }

  return false;
}

// Whether the program wrote `constraint` as the constraint of the type
// parameter `typeparam`. The constraint of a narrowed type parameter is a copy
// of the condition. A type parameter without a constraint has itself as its
// constraint.
static bool is_written_constraint(ast_t* constraint, ast_t* typeparam)
{
  return (typeparam_origin(typeparam) == NULL) &&
    !is_own_constraint(constraint, typeparam) &&
    !typeexpr_in_built_type(constraint);
}

// Check `ast` against the rules for written types if it's a whole type that the
// program wrote. The walk visits a type before the types in it, so nothing in
// `ast` is flattened yet.
static bool check_if_written_type(pass_opt_t* opt, ast_t* ast)
{
  if(!typealias_is_type_node(ast) || typeexpr_in_built_type(ast) ||
    is_addressof_type(opt->check.frame->type, opt))
    return true;

  ast_t* parent = ast_parent(ast);
  bool constraint = false;

  if(parent != NULL)
  {
    if(typealias_is_type_node(parent))
      return true;

    if((ast_id(parent) == TK_TYPEARGS) && (ast_parent(parent) != NULL) &&
      typealias_is_type_node(ast_parent(parent)))
      return true;

    // The names pass put these here in place of what the program wrote, to give
    // each element of the subject its own right side. The written ones are
    // later children.
    if((iftype_written_right(parent) != NULL) &&
      ((ast_child(parent) == ast) || (ast_childidx(parent, 1) == ast)))
      return true;

    if((ast_id(parent) == TK_TYPEPARAM) && (ast_childidx(parent, 1) == ast))
    {
      if(!is_written_constraint(ast, parent))
        return true;

      constraint = true;
    }
  }

  if(has_unresolved_name(ast))
    return true;

  written_error_t error;

  if(written_type_check(ast, constraint, &error))
    return true;

  report_written_error(opt, &error);
  return false;
}

// Check a use of an alias in an expression, such as `Alias[box->A].create()`.
// `ref` names it, and `typeargs` is NULL if the program wrote no type
// arguments. The refer pass resolves the name after the flatten pass has
// changed the type arguments.
static bool check_alias_in_expr(pass_opt_t* opt, ast_t* ref, ast_t* typeargs)
{
  ast_t* def = refer_find_alias(ref);

  if((def == NULL) || ((typeargs != NULL) && has_unresolved_name(typeargs)))
    return true;

  // The expr pass reports a wrong number of type arguments.
  size_t given = (typeargs != NULL) ? ast_childcount(typeargs) : 0;
  size_t index = 0;

  for(ast_t* tp = ast_child(ast_childidx(def, 1)); tp != NULL;
    tp = ast_sibling(tp), index++)
  {
    if((index >= given) && (ast_id(ast_childidx(tp, 2)) == TK_NONE))
      return true;
  }

  if((index == 0) || (given > index))
    return true;

  written_error_t error;

  if(written_alias_check(def, typeargs, (typeargs != NULL) ? typeargs : ref,
    &error))
    return true;

  report_written_error(opt, &error);
  return false;
}

// Whether `type` contains a reference to a type parameter of `iface`, the
// interface of a lambda type, or of its method.
static bool interface_param_in(ast_t* type, ast_t* iface)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    for(ast_t* p = typeparam_root((ast_t*)ast_data(type)); p != NULL;
      p = ast_parent(p))
    {
      if(p == iface)
        return true;
    }
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(interface_param_in(child, iface))
      return true;
  }

  return false;
}

// Whether `type` is in the interface of a lambda type, and is checked at the
// lambda type because it uses one of the type parameters.
static bool checked_at_lambda_type(pass_opt_t* opt, ast_t* type)
{
  ast_t* iface = opt->check.frame->type;

  return is_generic_lambda_type_def(iface) && !is_addressof_type(iface, opt) &&
    interface_param_in(type, iface);
}

// An alias_descendant_fn. Checks the left side of a viewpoint in a lambda type,
// or the constraint of a type parameter of one. Errors are at `ctx`.
static bool check_lambda_part(ast_t* node, alias_part_t part, pass_opt_t* opt,
  void* ctx)
{
  ast_t* at = (ast_t*)ctx;

  if(part == ALIAS_PART_CONSTRAINT)
  {
    if(typealias_param_decides(node, true) ||
      typeparam_constraint_has_cap(node))
      return true;

    ast_error(opt->check.errors, at,
      "type parameter constraint has no valid capability");
    ast_error_continue(opt->check.errors, node, "the constraint is here");
    return false;
  }

  if(part != ALIAS_PART_VIEWPOINT)
    return true;

  // A constraint without a capability is an error by itself.
  ast_t* origin = ast_child(node);
  return typealias_param_decides(origin, false) ||
    !viewpoint_typeparams_have_caps(origin) || check_origin(opt, origin, at);
}

bool flatten_check_lambda_parts(pass_opt_t* opt, ast_t* type, ast_t* at)
{
  return !lambda_types_checked_here(at, opt) ||
    walk_alias_descendants(type, at, opt, check_lambda_part, at);
}

// Check what the type alias reference `ast` gives when it is expanded.
// `in_constraint` is whether it is in a constraint or a condition.
static ast_result_t check_typealiasref(pass_opt_t* opt, ast_t* ast,
  bool in_constraint)
{
  return (ast_checkflag(ast, AST_FLAG_SYNTHESIZED) ||
    checked_at_lambda_type(opt, ast) ||
    check_alias_viewpoints_in(opt, ast, in_constraint)) ? AST_OK : AST_ERROR;
}

// Report a viewpoint in the written right side of `clause`, an iftype or a
// clause of a guard, if the names pass replaced that side by a tuple. Unfolding
// the alias can reduce the viewpoint, so the tuple might not have it. If the
// tuple has a type that a constraint can't have, this reports nothing, because
// the checks of the narrowings report that type. Call this before the walk
// reduces the viewpoints that are left in the tuple.
static bool check_written_viewpoints(pass_opt_t* opt, ast_t* clause)
{
  ast_t* written = iftype_written_right(clause);

  if(written == NULL)
    return true;

  alias_memo_t* memo = alias_memo_create();
  bool tuple_has_error = false;

  for(ast_t* p = ast_child(ast_childidx(clause, 1));
    (p != NULL) && !tuple_has_error; p = ast_sibling(p))
    tuple_has_error = forbidden_kind(p, memo, opt) != FORBIDDEN_NONE;

  alias_memo_free(memo);

  if(tuple_has_error || !written_type_has_arrow(written))
    return true;

  viewpoint_error(opt, written);
  return false;
}

// Resolve a type parameter to the constraint we should walk, collapsing bare
// self/mutual chains to NULL the way typeparam_constraint does. A bare
// typeparamref constraint is the internal form of an unconstrained parameter
// (`[A]` becomes `A: A`) or a bare chain; typeparam_constraint collapses such
// self/mutual loops to NULL, so they are not self-referential. A compound
// constraint is returned as-is. The result is borrowed, not owned.
static ast_t* effective_constraint(ast_t* def)
{
  ast_t* constraint = ast_childidx(def, 1);

  if(ast_id(constraint) == TK_TYPEPARAMREF)
    return typeparam_constraint(constraint);

  return constraint;
}

// Whether the alias `def` uses its type parameter at `index` outside a nominal
// type's type arguments and the left side of an arrow. Those are the positions
// where constraint_reaches_root stops.
static bool alias_param_is_inlined(ast_t* def, size_t index)
{
  const int stops = ALIAS_PATH_NOMINAL | ALIAS_PATH_ARROW_LEFT;
  return alias_paths_without(typealias_param_paths(def, index), stops) != 0;
}

// Which type parameters count as the root of a walk through a constraint. This
// only makes a difference if the root is a narrowing.
typedef enum
{
  // The root, the type parameter that it narrows, and each other narrowing.
  ROOT_ANY,
  // Like ROOT_ANY for what the constraint itself names, but like ROOT_EXACT for
  // what the constraint of another type parameter names. With `A <: B` and a
  // `B: (A | None)`, the narrowed A leads to the A outside of the condition.
  // That one doesn't lead to the narrowed one, so there is no cycle.
  ROOT_ANY_DIRECT,
  // Only the root itself.
  ROOT_EXACT
} root_match_t;

// Walk a type's structure looking for a reference back to 'root' — the type
// parameter whose constraint we are validating. Descent passes through the
// structural positions that the subtype checker inlines a constraint into
// (union/intersection/tuple members, arrow RHS, and the type arguments that
// an alias uses in those positions) but STOPS at
// TK_NOMINAL: a reference reached behind a constructor (F-bounded
// polymorphism, e.g. `A: Comparable[A]`) is productive and terminates in the
// subtype checker via its nominal cycle guard, so it stays legal.
//
// '*visited' accumulates every other type parameter whose constraint has been
// expanded during this walk. A parameter is added the first time it is
// reached and never removed, so each one is expanded at most once per root.
// This both bounds the walk (re-encountering a parameter — including a cycle
// back-edge — ends that branch) and keeps it linear on constraint graphs that
// fan out, where a path-scoped set would re-walk shared sub-graphs
// exponentially. Suppressing a re-visit can't hide a real cycle: 'root' is
// matched before the visited check, and a reachable 'root' returns true on the
// parameter's first expansion, which short-circuits all the way out.
//
// A reported cycle isn't necessarily centred on 'root': a cycle routed through
// a bare-chain member (collapsed by effective_constraint) may be flagged at a
// neighbouring parameter instead. Every cycle has at least one member flagged
// at its own definition, so the constraint is always rejected; an all-compound
// cycle flags every member. With 'each', the walk goes through every type
// parameter in a bare chain, not only to the constraint at its end.
static bool constraint_reaches_root(ast_t* root, ast_t* type, bool each,
  root_match_t match, astlist_t** visited)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(constraint_reaches_root(root, child, each, match, visited))
          return true;
      }

      return false;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      // Match on canonical type-parameter identity, not AST node identity.
      // A self-reference in the constraint can bind to a different AST node
      // than 'root' yet denote the same type parameter: an iftype condition
      // desugars to a synthetic parameter whose constraint reference binds to
      // the synthetic node at method scope but back to the original it
      // narrows on the lambda/object-literal catch-up path.
      // typeparam_root collapses these copies to one identity.
      if((match == ROOT_EXACT) ? (def == root) :
        (typeparam_root(def) == typeparam_root(root)))
        return true;

      if(astlist_find(*visited, def) != NULL)
        return false;

      *visited = astlist_push(*visited, def);

      ast_t* constraint = each ? ast_childidx(def, 1) :
        effective_constraint(def);

      if(constraint == NULL)
        return false;

      if((match == ROOT_ANY_DIRECT) && (typeparam_origin(root) != NULL))
        match = ROOT_EXACT;

      return constraint_reaches_root(root, constraint, each, match, visited);
    }

    case TK_TYPEALIASREF:
    {
      // An alias body names only the alias's own type parameters, so the
      // expansion reaches root only through a type argument that the alias
      // uses outside a nominal type's type arguments or the left side of an
      // arrow: the positions this function stops at. Unfolding instead would
      // reach each nested alias once for every path to it.
      ast_t* def = (ast_t*)ast_data(type);
      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if(alias_param_is_inlined(def, i) &&
          constraint_reaches_root(root, arg, each, match, visited))
          return true;
      }

      return false;
    }

    case TK_ARROW:
      // The syntax pass rejects an arrow written as a constraint, so an arrow
      // reaches here only inside a type alias's type argument. Walk the
      // right side.
      return constraint_reaches_root(root, ast_childidx(type, 1), each,
        match, visited);

    default:
      // TK_NOMINAL and leaves stop the walk.
      return false;
  }
}

// constraint_reaches_root from the start of a walk.
static bool leads_to(ast_t* root, ast_t* type, bool each, root_match_t match)
{
  // The list never owns the AST nodes it points at (the astlist free fn is
  // NULL), so this frees the cells only.
  astlist_t* visited = NULL;
  bool r = constraint_reaches_root(root, type, each, match, &visited);
  astlist_free(visited);
  return r;
}

bool flatten_leads_to_itself(ast_t* def, ast_t* type)
{
  // A dependent narrowing can have the type parameter that it narrows in its
  // constraint, but not itself. check_own_constraint doesn't check those, so
  // look for `def` itself here, and at each type parameter in a bare chain.
  bool dependent = typeparam_is_dependent_narrowing(def);
  return leads_to(def, type, dependent, dependent ? ROOT_EXACT : ROOT_ANY);
}

bool flatten_leads_to_typeparam(ast_t* typeparam, ast_t* type)
{
  return leads_to(typeparam, type, true, ROOT_ANY);
}

// Report the type parameter `def` if it's in its own constraint.
static bool check_own_constraint(pass_opt_t* opt, ast_t* def,
  ast_t* constraint)
{
  if(constraint == NULL)
    return true;

  // This can lead to a type parameter that it narrows, but not back to the
  // narrowing. See keep_outer_dependents.
  if((typeparam_origin(def) != NULL) && typeparam_is_dependent_narrowing(def))
    return true;

  // If the constraint is only another type parameter, `constraint` is that
  // one's, so the walk starts past what `def` itself names.
  root_match_t match = (ast_id(ast_childidx(def, 1)) == TK_TYPEPARAMREF) &&
    (typeparam_origin(def) != NULL) ? ROOT_EXACT : ROOT_ANY_DIRECT;

  if(!leads_to(def, constraint, false, match))
    return true;

  ast_error(opt->check.errors, def, "type parameter '%s' can't appear "
    "directly in its own constraint", ast_name(ast_child(def)));
  ast_error_continue(opt->check.errors, ast_childidx(def, 1),
    "constraint is here");
  return false;
}

static ast_result_t flatten_typeparam(pass_opt_t* opt, ast_t* ast)
{
  // The check of written types has reported a constraint that isn't allowed.
  ast_t* declared = ast_childidx(ast, 1);

  if(is_written_constraint(declared, ast) &&
    !written_type_can_be_constraint(declared))
    return AST_OK;

  return check_own_constraint(opt, ast, effective_constraint(ast)) ?
    AST_OK : AST_ERROR;
}

// Report each written constraint in `typeparams` that allows no capability,
// unless it names another type parameter without one. That has the error then.
// This comes before the constraints are flattened, because one of them can name
// a type parameter whose constraint is wrong, and flatten_typeparamref would
// report that too.
static bool check_declared_caps(pass_opt_t* opt, ast_t* typeparams)
{
  bool ok = true;

  for(ast_t* def = ast_child(typeparams); def != NULL; def = ast_sibling(def))
  {
    ast_t* declared = ast_childidx(def, 1);

    if(is_written_constraint(declared, def) &&
      written_type_can_be_constraint(declared) &&
      !typeparam_constraint_has_cap(declared))
    {
      ast_error(opt->check.errors, declared,
        "type parameter constraint has no valid capability");
      ok = false;
    }
  }

  return ok;
}

// A copy of `constraint`, the constraint of the narrowing `def`, with only the
// right side of a condition where `def` has no other constraint.
static ast_t* written_constraint(ast_t* constraint, ast_t* def)
{
  if(ast_id(constraint) != TK_ISECTTYPE)
    return ast_dup(constraint);

  ast_t* child = ast_child(constraint);
  ast_t* first = written_constraint(child, def);
  child = ast_sibling(child);

  if((child != NULL) && (ast_sibling(child) == NULL) &&
    is_own_constraint(first, def))
  {
    ast_free_unattached(first);
    return ast_dup(typeparam_written_right(child));
  }

  ast_t* r = ast_from(constraint, TK_ISECTTYPE);
  ast_append(r, first);

  for(; child != NULL; child = ast_sibling(child))
    ast_append(r, ast_dup(child));

  return r;
}

// The narrowing after `def` that `ast`, an iftype or a guard, makes, or the
// first if `def` is NULL.
static ast_t* next_narrowing(ast_t* ast, ast_t* def)
{
  token_id id = ast_id(ast);
  bool clauses = (id == TK_IFTYPEGUARD_AND) || (id == TK_IFTYPEGUARD_OR);
  ast_t* clause = clauses ? ast_child(ast) : ast;

  if(def != NULL)
  {
    clause = typeparam_origin(def);
    def = ast_sibling(def);
  } else {
    def = ast_child(typeparam_narrowing_store(clause));
  }

  while((def == NULL) && clauses && ((clause = ast_sibling(clause)) != NULL))
    def = ast_child(typeparam_narrowing_store(clause));

  return def;
}

// Report each narrowing that `ast`, an iftype or a guard, makes that is in its
// own constraint. finish_narrowing can replace a type parameter with its
// constraint, so this has to come first.
static bool check_narrowings(pass_opt_t* opt, ast_t* ast)
{
  bool modified = false;

  for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
    def = next_narrowing(ast, def))
    modified = modified || (typeparam_modified_narrowing(def) != NULL);

  // flatten_typeparam finds the error if no narrowing changes.
  if(!modified)
    return true;

  // One narrowing can lead to another, so change all of them for the check.
  ast_t* constraints = ast_from(ast, TK_NONE);

  for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
    def = next_narrowing(ast, def))
  {
    ast_t* constraint = ast_childidx(def, 1);
    ast_swap(constraint, written_constraint(constraint, def));
    ast_append(constraints, constraint);
  }

  bool ok = true;

  for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
    def = next_narrowing(ast, def))
    ok = check_own_constraint(opt, def, effective_constraint(def)) && ok;

  for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
    def = next_narrowing(ast, def))
  {
    ast_t* written = ast_childidx(def, 1);
    ast_swap(written, ast_pop(constraints));
    ast_free_unattached(written);
  }

  ast_free_unattached(constraints);
  return ok;
}

// Finish the constraint of `def` if it is a narrowing whose subject has `!` or
// `^`. `typeparam_finish_narrowing` can drop or replace the constraint's copy
// of the right side, so check forbidden constraint forms on that copy first;
// type aliases are checked where the condition or guard is written. When
// `use_right` is false, an error in the condition or guard is already reported.
static bool finish_narrowing(pass_opt_t* opt, ast_t* def, bool use_right)
{
  bool ok = true;
  ast_t* narrowing = typeparam_modified_narrowing(def);

  while(narrowing != NULL)
  {
    // Leave out a right side that has an error, so no later check reports the
    // error again.
    ast_t* right = ast_childidx(narrowing, 1);
    bool right_ok = use_right && check_forbidden_constraint(opt, right);
    typeparam_finish_narrowing(def, narrowing, right_ok);
    // The new constraint can have a copy of what an alias stands for. That copy
    // can be marked as finished for this pass when the type arguments in it
    // aren't.
    ast_resetpass(ast_childidx(def, 1), PASS_NAME_RESOLUTION);
    ok = right_ok && ok;
    narrowing = typeparam_modified_narrowing(def);
  }

  return ok;
}

// `type` names a type parameter in the constraint of `subject`, which `owner`
// narrows. If it names a narrowing that leads back to `subject`, name the type
// parameter from outside of that condition, as far out as necessary. In
// `iftype B <: A then iftype A <: B`, the narrowed B has A in its constraint,
// so the inner condition uses the B from outside of the outer one. The A in the
// inner branch can then allow more than it has to. The same goes for two parts
// of one condition, as in `iftype (A, B) <: (B, A)`.
static void name_outside_condition(ast_t* type, ast_t* subject, ast_t* owner)
{
  ast_t* def = (ast_t*)ast_data(type);

  // The declared type parameter can lead to the one that `subject` narrows, but
  // not to the narrowing.
  while(typeparam_origin(def) != NULL)
  {
    bool own = typeparam_narrowed_by(def, owner);

    bool dependent = typeparam_is_dependent_narrowing(def);

    // With (A, B) <: (B, A) and no other constraint, A and B only name each
    // other, and that allows any type.
    if(own && !dependent && (effective_constraint(def) == NULL))
      return;

    // check_own_constraint skips a dependent narrowing, and a cycle can go
    // through a bare chain, so look at each type parameter in one here.
    bool each = own;

    // What an outer condition says about a type parameter is also left out if
    // it only leads to the type parameter that `subject` narrows. The paths
    // through the constraint could double with each condition otherwise.
    bool outer = !own ||
      (dependent && (typeparam_origin(typeparam_parent(def)) != NULL));

    if(!leads_to(subject, type, each, outer ? ROOT_ANY : ROOT_ANY_DIRECT))
      return;

    // The one outside can be a dependent narrowing too. Each of those leads to
    // the subject's narrowing in its condition, so naming one of them would
    // double the paths through the constraint with each condition.
    do
    {
      def = typeparam_parent(def);
    } while(own && (typeparam_origin(def) != NULL) &&
      typeparam_is_dependent_narrowing(def));

    ast_setdata(type, def);
  }
}

// In `type`, a part of the constraint of `subject` or of the right side for it,
// name the outer type parameter in place of each narrowing that leads back to
// `subject`. With `A <: B` and a `B: A`, the narrowed A would otherwise be in
// its own constraint. Like constraint_reaches_root, this stops at a nominal
// type: with `A <: Foo[B]`, the B is the narrowed one.
static void name_outer_dependents(ast_t* type, ast_t* subject, ast_t* owner)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        name_outer_dependents(child, subject, owner);
      return;

    case TK_TYPEPARAMREF:
      name_outside_condition(type, subject, owner);
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if(alias_param_is_inlined(def, i))
          name_outer_dependents(arg, subject, owner);
      }
      return;
    }

    case TK_ARROW:
      name_outer_dependents(ast_childidx(type, 1), subject, owner);
      return;

    default: {}
  }
}

// name_outer_dependents for `right`, the right side that an iftype or a clause
// of the guard `owner` has for `subject`.
static void name_outer_in_right(ast_t* subject, ast_t* right, ast_t* owner)
{
  if(ast_id(subject) == TK_TUPLETYPE)
  {
    ast_t* r = ast_child(right);

    for(ast_t* s = ast_child(subject); s != NULL; s = ast_sibling(s))
    {
      name_outer_in_right(s, r, owner);
      r = ast_sibling(r);
    }

    return;
  }

  if(ast_id(subject) == TK_TYPEPARAMREF)
    name_outer_dependents(right, (ast_t*)ast_data(subject), owner);
}

// Whether `outer` is further out than the type parameter that `def` narrows.
// `def` is a narrowing that `owner` makes.
static bool narrows_through_outer(ast_t* def, ast_t* outer, ast_t* owner)
{
  ast_t* p = typeparam_parent(def);

  // Two clauses of a guard can narrow the same type parameter.
  while(typeparam_narrowed_by(p, owner))
    p = typeparam_parent(p);

  for(p = typeparam_parent(p); p != NULL; p = typeparam_parent(p))
  {
    if(p == outer)
      return true;
  }

  return false;
}

// The narrowing that `owner` makes for the type parameter `def`, or NULL.
static ast_t* narrowing_for(ast_t* owner, ast_t* def)
{
  ast_t* found = NULL;

  for(ast_t* n = next_narrowing(owner, NULL); n != NULL;
    n = next_narrowing(owner, n))
  {
    if(typeparam_root(n) == typeparam_root(def))
      found = n;
  }

  return found;
}

// Whether `type`, the constraint of a narrowing outside of `owner`, names a
// type parameter that is itself narrowed there. name_outer_dependents leaves
// such a name.
static bool names_outer_dependent(ast_t* type, ast_t* owner)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* narrowing = narrowing_for(owner, def);

    if((narrowing != NULL) && narrows_through_outer(narrowing, def, owner))
      return true;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(names_outer_dependent(child, owner))
      return true;
  }

  return false;
}

// Bind each reference in `type`, a copy of the constraint of a narrowing
// outside of `owner`, to the narrowing that `owner` makes, except where that
// constraint names an outer type parameter on purpose.
static void rebind_to_narrowings(ast_t* type, ast_t* owner)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* narrowing = narrowing_for(owner, def);

    if((narrowing != NULL) && !narrows_through_outer(narrowing, def, owner))
    {
      ast_setdata(type, narrowing);
      // The capability comes from the constraint of what it names.
      if(!type_starts_with_pending_capset(type))
        type_set_start_cap(type, TK_NONE);
    }
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    rebind_to_narrowings(child, owner);
}

// The part of the constraint of `def`, which `owner` narrows, that is a copy of
// the constraint outside of `owner`, or NULL if there is none outside.
static ast_t* outside_constraint(ast_t* def, ast_t* owner)
{
  ast_t* copy = ast_childidx(def, 1);

  // Each clause of a guard adds its right side to what the earlier ones made.
  while(typeparam_narrowed_by(def, owner))
  {
    if(ast_id(copy) != TK_ISECTTYPE)
      return NULL;

    copy = ast_child(copy);
    def = typeparam_parent(def);
  }

  ast_t* constraint = ast_childidx(def, 1);

  // A type parameter without a constraint has itself as one. A narrowing has no
  // copy of that.
  if((ast_id(constraint) == TK_TYPEPARAMREF) &&
    (typeparam_root((ast_t*)ast_data(constraint)) == typeparam_root(def)))
    return NULL;

  return copy;
}

// Keep each narrowing that `owner`, an iftype or a guard, makes out of its own
// constraint, where the narrowing of another type parameter would lead back to
// it.
static void keep_outer_dependents(ast_t* owner)
{
  // The scope pass copied the constraint of a narrowing outside of `owner`
  // before this changed it there.
  for(ast_t* def = next_narrowing(owner, NULL); def != NULL;
    def = next_narrowing(owner, def))
  {
    if(!typeparam_is_dependent_narrowing(def))
      continue;

    ast_t* outer = ast_childidx(typeparam_parent(def), 1);

    if(names_outer_dependent(outer, owner))
    {
      ast_set_copy_kind(outer, COPY_SAME);
      ast_t* copy = ast_dup(outer);
      rebind_to_narrowings(copy, owner);
      // This pass can be done for `outer`, but the copy has new references.
      ast_resetpass(copy, PASS_NAME_RESOLUTION);
      ast_t* constraint = ast_childidx(def, 1);
      ast_replace(&constraint, copy);
    }
  }

  // Start with the constraints from outside of the condition. With
  // `A <: B and B <: D` and a `B: A`, the constraint of B names the outer A
  // then, and A can have the narrowed B in its own, so A is a D too.
  for(ast_t* def = next_narrowing(owner, NULL); def != NULL;
    def = next_narrowing(owner, def))
  {
    ast_t* copy = outside_constraint(def, owner);

    if(!typeparam_is_dependent_narrowing(def) && (copy != NULL))
      name_outer_dependents(copy, def, owner);
  }

  for(ast_t* def = next_narrowing(owner, NULL); def != NULL;
    def = next_narrowing(owner, def))
  {
    if(!typeparam_is_dependent_narrowing(def))
      name_outer_dependents(ast_childidx(def, 1), def, owner);
  }

  // guard_simplify_on_method makes a narrowing again from the right sides.
  bool clauses = (ast_id(owner) == TK_IFTYPEGUARD_AND) ||
    (ast_id(owner) == TK_IFTYPEGUARD_OR);

  for(ast_t* clause = clauses ? ast_child(owner) : owner; clause != NULL;
    clause = clauses ? ast_sibling(clause) : NULL)
    name_outer_in_right(ast_child(clause), ast_childidx(clause, 1), owner);
}

// Report each type in `right`, the right side for `subject` in an iftype
// condition, that allows no capability. A tuple or a viewpoint in it has
// another error.
static bool check_written_caps(pass_opt_t* opt, ast_t* subject, ast_t* right)
{
  if(ast_id(subject) == TK_TUPLETYPE)
  {
    bool ok = true;
    ast_t* r = ast_child(right);

    for(ast_t* s = ast_child(subject); s != NULL; s = ast_sibling(s))
    {
      ok = check_written_caps(opt, s, r) && ok;
      r = ast_sibling(r);
    }

    return ok;
  }

  alias_memo_t* memo = alias_memo_create();
  forbidden_t kind = forbidden_kind(right, memo, opt);
  alias_memo_free(memo);

  if((kind != FORBIDDEN_NONE) || typeparam_constraint_has_cap(right))
    return true;

  ast_error(opt->check.errors, right,
    "type parameter constraint has no valid capability");
  return false;
}

typedef struct narrowing_snapshot_t
{
  ast_t* def;
  ast_t* constraint;
} narrowing_snapshot_t;

static bool has_modified_subject(ast_t* type)
{
  if(type == NULL)
    return false;

  if((ast_id(type) == TK_ISECTTYPE) &&
    ast_checkflag(type, AST_FLAG_MODIFIED_SUBJECT))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(has_modified_subject(c))
      return true;
  }

  return false;
}

static bool is_self_typeparamref(ast_t* type, ast_t* tp)
{
  return (type != NULL) && (ast_id(type) == TK_TYPEPARAMREF) &&
    (typeparam_root((ast_t*)ast_data(type)) == typeparam_root(tp));
}

// Return a sound upper bound for `other` by dropping deferred defaults and
// unfinished modified narrowings from `c`, or NULL if `c` contributes no bound
// without them.
static ast_t* strip_deferred_from_constraint(ast_t* c, ast_t* other)
{
  if((c == NULL) || is_self_typeparamref(c, other))
    return NULL;

  if((ast_id(c) == TK_ISECTTYPE) &&
    ast_checkflag(c, AST_FLAG_MODIFIED_SUBJECT))
  {
    if(ast_childcount(c) == 2)
      return strip_deferred_from_constraint(ast_child(c), other);

    return NULL;
  }

  if(ast_id(c) == TK_ISECTTYPE)
  {
    ast_t* r = ast_from(c, TK_ISECTTYPE);

    for(ast_t* child = ast_child(c); child != NULL; child = ast_sibling(child))
    {
      ast_t* stripped = strip_deferred_from_constraint(child, other);

      if(stripped != NULL)
        ast_append(r, stripped);
    }

    size_t count = ast_childcount(r);

    if(count == 0)
    {
      ast_free_unattached(r);
      return NULL;
    }

    if(count == 1)
    {
      ast_t* only = ast_pop(r);
      ast_free_unattached(r);
      return only;
    }

    return r;
  }

  if(!reify_has_deferred_default(c) && !has_modified_subject(c))
    return ast_dup(c);

  return NULL;
}

static ast_t* upper_bound_without_deferred(ast_t* other, ast_t* ast)
{
  ast_t* p = typeparam_parent(other);

  while((p != NULL) && typeparam_narrowed_by(p, ast) &&
    (reify_has_deferred_default(ast_childidx(p, 1)) ||
      (typeparam_modified_narrowing(p) != NULL)))
    p = typeparam_parent(p);

  ast_t* base = ast_childidx((p != NULL) ? p : typeparam_root(other), 1);
  ast_t* stripped = strip_deferred_from_constraint(ast_childidx(other, 1),
    other);
  ast_t* ub;

  if(stripped == NULL)
  {
    ub = ast_dup(base);
  } else if((ast_id(base) == TK_NONE) || is_self_typeparamref(base, other)) {
    ub = stripped;
  } else {
    ub = ast_from(other, TK_ISECTTYPE);
    ast_append(ub, ast_dup(base));
    ast_append(ub, stripped);
  }

  ast_setflag_tree(ub, AST_FLAG_SYNTHESIZED);
  return ub;
}

static ast_t* strip_modified_right(ast_t* right, ast_t* other)
{
  if((right != NULL) && (ast_id(right) == TK_ISECTTYPE) &&
    ast_checkflag(right, AST_FLAG_MODIFIED_SUBJECT) &&
    (ast_childcount(right) == 1))
  {
    ast_t* inner = strip_modified_right(ast_child(right), other);

    if(inner == NULL)
      return NULL;

    ast_t* wrap = ast_from(right, TK_ISECTTYPE);
    ast_setflag(wrap, AST_FLAG_MODIFIED_SUBJECT);

    if(ast_checkflag(right, AST_FLAG_ALIASED_SUBJECT))
      ast_setflag(wrap, AST_FLAG_ALIASED_SUBJECT);

    ast_append(wrap, inner);
    return wrap;
  }

  return strip_deferred_from_constraint(right, other);
}


static void finish_narrowing_silent(pass_opt_t* opt, ast_t* def)
{
  errors_t* saved_errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  finish_narrowing(opt, def, true);
  errors_free(opt->check.errors);
  opt->check.errors = saved_errors;
}

// Swap `swap_defs[0..swap_count-1]` to sound upper bounds free of deferred
// defaults and unfinished modified narrowings, preserving non-deferred
// conjuncts and `!`/`^` subject markers across every modified-subject clause.
static void swap_deferred_to_upper_bounds(pass_opt_t* opt, ast_t* ast,
  ast_t** swap_defs, ast_t** swap_origs, ast_t** swap_ubs, size_t swap_count)
{
  for(size_t i = 0; i < swap_count; i++)
    swap_ubs[i] = upper_bound_without_deferred(swap_defs[i], ast);

  for(size_t i = 0; i < swap_count; i++)
  {
    ast_t* orig = ast_childidx(swap_defs[i], 1);
    swap_origs[i] = orig;
    ast_swap(orig, swap_ubs[i]);
  }

  for(size_t i = 0; i < swap_count; i++)
  {
    size_t mod_count = 0;

    for(ast_t* n = swap_origs[i]; (n != NULL) && (ast_id(n) == TK_ISECTTYPE);
      n = ast_child(n))
    {
      if(ast_checkflag(n, AST_FLAG_MODIFIED_SUBJECT) &&
        (ast_childcount(n) == 2))
        mod_count++;
    }

    if(mod_count == 0)
      continue;

    ast_t** mod_nodes = (ast_t**)ponyint_pool_alloc_size(
      mod_count * sizeof(ast_t*));
    size_t mod_idx = 0;

    for(ast_t* n = swap_origs[i]; (n != NULL) && (ast_id(n) == TK_ISECTTYPE);
      n = ast_child(n))
    {
      if(ast_checkflag(n, AST_FLAG_MODIFIED_SUBJECT) &&
        (ast_childcount(n) == 2))
        mod_nodes[mod_idx++] = n;
    }

    for(size_t m = mod_count; m > 0; m--)
    {
      ast_t* mod_node = mod_nodes[m - 1];
      ast_t* stripped_right = strip_modified_right(ast_childidx(mod_node, 1),
        swap_defs[i]);

      if(stripped_right == NULL)
        continue;

      ast_t* current_ub = ast_childidx(swap_defs[i], 1);
      ast_t* mod_copy = typeparam_narrowed_constraint(ast_dup(current_ub),
        stripped_right, true);

      if(ast_data(mod_node) != NULL)
        ast_setdata(mod_copy, ast_data(mod_node));

      ast_replace(&current_ub, mod_copy);
      finish_narrowing_silent(opt, swap_defs[i]);
      ast_setflag_tree(ast_childidx(swap_defs[i], 1), AST_FLAG_SYNTHESIZED);
    }

    ponyint_pool_free_size(mod_count * sizeof(ast_t*), mod_nodes);
  }
}

static void restore_upper_bound_swaps(ast_t** swap_defs, ast_t** swap_origs,
  size_t swap_count)
{
  for(size_t i = 0; i < swap_count; i++)
  {
    ast_t* tmp_ub = ast_childidx(swap_defs[i], 1);
    ast_swap(tmp_ub, swap_origs[i]);
    ast_free_unattached(tmp_ub);
  }
}

static void restore_narrowing_snapshots(narrowing_snapshot_t* snaps,
  size_t count)
{
  for(size_t i = count; i > 0; i--)
  {
    ast_t* constraint = ast_childidx(snaps[i - 1].def, 1);
    ast_replace(&constraint, snaps[i - 1].constraint);
  }
}

static bool has_non_body_deferred_default(ast_t* ast)
{
  bool is_iftype = (ast_id(ast) == TK_IFTYPE);
  size_t idx = 0;

  for(ast_t* child = ast_child(ast); child != NULL;
    child = ast_sibling(child), idx++)
  {
    if(is_iftype && (idx == 2))
      continue;

    if(reify_has_deferred_default(child))
      return true;
  }

  return false;
}

// Resolve deferred defaults in the narrowing constraints and written
// condition/guard clauses of `ast` (an iftype or a guard).
static bool resolve_narrowing_deferred_defaults(pass_opt_t* opt, ast_t* ast)
{
  size_t n_narrowings = 0;

  for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
    def = next_narrowing(ast, def))
    n_narrowings++;

  narrowing_snapshot_t* snaps = (n_narrowings > 0) ?
    (narrowing_snapshot_t*)ponyint_pool_alloc_size(
      n_narrowings * sizeof(narrowing_snapshot_t)) : NULL;
  size_t snap_count = 0;

  ast_t** narrowing_roots = (n_narrowings > 0) ?
    (ast_t**)ponyint_pool_alloc_size(n_narrowings * sizeof(ast_t*)) : NULL;
  ast_t** swap_defs = (n_narrowings > 0) ?
    (ast_t**)ponyint_pool_alloc_size(n_narrowings * sizeof(ast_t*)) : NULL;
  ast_t** swap_origs = (n_narrowings > 0) ?
    (ast_t**)ponyint_pool_alloc_size(n_narrowings * sizeof(ast_t*)) : NULL;
  ast_t** swap_ubs = (n_narrowings > 0) ?
    (ast_t**)ponyint_pool_alloc_size(n_narrowings * sizeof(ast_t*)) : NULL;

  bool ok = true;

  while(ok)
  {
    bool progress = true;

    while(progress && ok)
    {
      progress = false;

      if(n_narrowings > 0)
      {
        size_t idx = 0;

        for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
          def = next_narrowing(ast, def))
          narrowing_roots[idx++] = ast_childidx(def, 1);

        // Suppress errors while tentative narrowing finishes are active; stale
        // over-approximations are discarded when any sibling resolves.
        reify_deferred_flags_t flags = REIFY_DEFERRED_SKIP_NARROWINGS |
          REIFY_DEFERRED_ALLOW_WAIT |
          ((snap_count > 0) ? REIFY_DEFERRED_NO_ERRORS : REIFY_DEFERRED_NONE);
        reify_deferred_stats_t stats = {false, false, false};

        if(!reify_resolve_deferred_defaults_list(narrowing_roots, n_narrowings,
          flags, &stats, opt))
        {
          ok = false;
          break;
        }

        if(stats.changed)
        {
          if(snap_count > 0)
          {
            restore_narrowing_snapshots(snaps, snap_count);
            snap_count = 0;
          }

          progress = true;
          continue;
        }
      }

      bool has_ready_modified = false;

      for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
        def = next_narrowing(ast, def))
      {
        if((typeparam_modified_narrowing(def) != NULL) &&
          !reify_has_deferred_default(ast_childidx(def, 1)))
        {
          has_ready_modified = true;
          break;
        }
      }

      if(has_ready_modified)
      {
        // Temporarily replace deferred sibling narrowings with sound upper
        // bounds so finish_narrowing never reads an unresolved default.
        size_t swap_count = 0;

        for(ast_t* other = next_narrowing(ast, NULL); other != NULL;
          other = next_narrowing(ast, other))
        {
          if(reify_has_deferred_default(ast_childidx(other, 1)))
            swap_defs[swap_count++] = other;
        }

        if(swap_count > 0)
          swap_deferred_to_upper_bounds(opt, ast, swap_defs, swap_origs,
            swap_ubs, swap_count);

        for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
          def = next_narrowing(ast, def))
        {
          if((typeparam_modified_narrowing(def) == NULL) ||
            reify_has_deferred_default(ast_childidx(def, 1)))
            continue;

          pony_assert(snap_count < n_narrowings);
          snaps[snap_count].def = def;
          snaps[snap_count].constraint = ast_dup(ast_childidx(def, 1));
          snap_count++;

          finish_narrowing_silent(opt, def);
          progress = true;
        }

        if(swap_count > 0)
          restore_upper_bound_swaps(swap_defs, swap_origs, swap_count);
      }
    }

    if(!ok)
      break;

    size_t swap_count = 0;

    for(ast_t* other = next_narrowing(ast, NULL); other != NULL;
      other = next_narrowing(ast, other))
    {
      if(reify_has_deferred_default(ast_childidx(other, 1)))
        swap_defs[swap_count++] = other;
    }

    if(swap_count == 0)
      break;

    swap_deferred_to_upper_bounds(opt, ast, swap_defs, swap_origs, swap_ubs,
      swap_count);

    // Copied narrowing constraints are detached from TK_PROGRAM, so their own
    // default prechecks are skipped, but prechecks on attached definitions
    // they reach are kept. The written condition/guard clauses are checked
    // while attached below.
    reify_deferred_stats_t ub_stats = {false, false, false};
    reify_resolve_deferred_defaults_list(swap_origs, swap_count,
      REIFY_DEFERRED_STOP_ON_CHANGE | REIFY_DEFERRED_NO_ERRORS,
      &ub_stats, opt);

    if(!ub_stats.changed)
    {
      reify_resolve_deferred_defaults_list(swap_origs, swap_count,
        REIFY_DEFERRED_NONE, NULL, opt);
      ok = false;
    }

    restore_upper_bound_swaps(swap_defs, swap_origs, swap_count);

    if(ok)
    {
      restore_narrowing_snapshots(snaps, snap_count);
      snap_count = 0;
    }
  }

  // Resolve deferred defaults in the written condition/guard clauses while
  // tentative narrowing finishes remain active.
  if(ok)
  {
    bool is_iftype = (ast_id(ast) == TK_IFTYPE);
    size_t idx = 0;

    for(ast_t* child = ast_child(ast); child != NULL;
      child = ast_sibling(child), idx++)
    {
      if(is_iftype && (idx == 2))
        continue;

      if(!reify_resolve_deferred_defaults_fixpoint(child, REIFY_DEFERRED_NONE,
        opt))
      {
        ok = false;
        break;
      }
    }
  }

  // Restore original constraints so check_narrowings validates every clause.
  restore_narrowing_snapshots(snaps, snap_count);

  if(n_narrowings > 0)
  {
    ponyint_pool_free_size(n_narrowings * sizeof(narrowing_snapshot_t), snaps);
    ponyint_pool_free_size(n_narrowings * sizeof(ast_t*), narrowing_roots);
    ponyint_pool_free_size(n_narrowings * sizeof(ast_t*), swap_defs);
    ponyint_pool_free_size(n_narrowings * sizeof(ast_t*), swap_origs);
    ponyint_pool_free_size(n_narrowings * sizeof(ast_t*), swap_ubs);
  }

  return ok;
}

// Check and finish the narrowings that `ast`, an iftype or a guard, makes.
static ast_result_t finish_narrowings(pass_opt_t* opt, ast_t* ast)
{
  if(program_has_deferred_defaults(ast) && has_non_body_deferred_default(ast) &&
    !resolve_narrowing_deferred_defaults(opt, ast))
    return AST_FATAL;

  keep_outer_dependents(ast);
  bool use_right = check_narrowings(opt, ast);
  bool ok = use_right;
  bool clauses = (ast_id(ast) == TK_IFTYPEGUARD_AND) ||
    (ast_id(ast) == TK_IFTYPEGUARD_OR);

  for(ast_t* clause = clauses ? ast_child(ast) : ast; clause != NULL;
    clause = clauses ? ast_sibling(clause) : NULL)
  {
    bool clause_ok = check_written_viewpoints(opt, clause) && use_right &&
      check_written_caps(opt, ast_child(clause), ast_childidx(clause, 1));
    ok = clause_ok && ok;
  }

  for(ast_t* def = next_narrowing(ast, NULL); def != NULL;
    def = next_narrowing(ast, def))
    ok = finish_narrowing(opt, def, use_right) && ok;

  return ok ? AST_OK : AST_ERROR;
}

static bool is_alias_lambda_constraint_param(ast_t* ast, pass_opt_t* opt)
{
  ast_t* constraint = opt->check.frame->constraint;

  if(constraint == NULL)
    return false;

  ast_t* def = (ast_t*)ast_data(ast);

  if((def == NULL) || !ast_checkflag(def, AST_FLAG_ALIAS_TYPEPARAM))
    return false;

  ast_t* tp = ast_parent(constraint);
  ast_t* tps = (tp != NULL) ? ast_parent(tp) : NULL;
  ast_t* owner = (tps != NULL) ? ast_parent(tps) : NULL;
  return (owner != NULL) && (ast_id(owner) == TK_FUN);
}

ast_result_t flatten_typeparamref(pass_opt_t* opt, ast_t* ast)
{
  if(type_starts_with_pending_capset(ast))
  {
    if(is_alias_lambda_constraint_param(ast, opt))
      return AST_OK;

    // The check of the written type has reported it, unless the compiler made
    // this reference.
    if(errors_get_count(opt->check.errors) == 0)
    {
      written_error_t error = {WRITTEN_ERROR_SET_ON_PARAM, ast, ast,
        type_start_cap(ast), ast};
      report_written_error(opt, &error);
    }

    return AST_ERROR;
  }

  // The check of written types reports a constraint that the program wrote and
  // that isn't allowed, where the type parameter is declared. So this reports
  // one only in a constraint that the compiler built.
  ast_t* constraint = typeparam_constraint(ast);

  if(constraint != NULL)
  {
    if(!ast_checkflag(constraint, AST_FLAG_SYNTHESIZED))
    {
      if(!written_type_can_be_constraint(constraint))
        return AST_ERROR;
    } else if(!check_forbidden_constraint(opt, constraint)) {
      return AST_ERROR;
    }
  }

  // This also gives a capability in a branch that no type argument takes.
  // check_written_caps reports a condition that no type can meet, and
  // check_declared_caps a constraint.
  typeparam_set_cap(ast);

  if(type_start_cap(ast) == TK_NONE)
  {
    if(errors_get_count(opt->check.errors) == 0)
    {
      ast_error(opt->check.errors, constraint,
        "type parameter constraint has no valid capability");
      ast_error_continue(opt->check.errors, (ast_t*)ast_data(ast),
        "type parameter definition is here");
    }

    return AST_ERROR;
  }

  return AST_OK;
}

// The code around `type` that can say that it never runs: the nearest TK_IFTYPE
// with `type` in its branch, or the method with `type` outside its guard. NULL
// if there's neither. Both have to stay in the tree until the deferred checks.
// Those of a nested run can come after the expr pass, so a rewrite there has to
// move an iftype and not free it after a copy.
//
// The type of a lambda's capture is the type of a field in the lambda's class,
// which isn't in the code around the lambda.
static ast_t* place_of(ast_t* type)
{
  ast_t* child = type;

  for(ast_t* p = ast_parent(type); p != NULL; child = p, p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_IFTYPE:
        if(child == ast_childidx(p, 2))
          return p;

        break;

      case TK_LAMBDACAPTURE:
        if(child == ast_childidx(p, 1))
          return NULL;

        break;

      case TK_FUN:
      case TK_BE:
      case TK_NEW:
        return (child != ast_childidx(p, 5)) ? p : NULL;

      default: {}
    }
  }

  return NULL;
}

typedef enum
{
  // Run check_whole with intersection checks.
  DEFER_WHOLE,

  // Run check_whole without intersection checks (intersections are absent from
  // the expansion or checked elsewhere).
  DEFER_WHOLE_NO_ISECTS,

  // Run check_whole without intersection checks on an alias in the provides
  // list of the entity, unless the list has AST_FLAG_PROVIDES_REPORTED.
  DEFER_PROVIDED_ALIAS,

  // Run constraint and refused-capability checks on an adapted alias reference.
  DEFER_REF_ONLY,

  // Run intersection checks only (constraints and refused caps are checked on
  // an earlier sibling).
  DEFER_ISECTS_ONLY,

  // Run check_viewed_alias_isects on an unreduced copy of a flattened
  // viewpoint with an alias outside nominal types on its right side.
  DEFER_VIEWED_ARROW,

  // Run isect_check_default_precheck on a pre-reduction default type argument.
  DEFER_DEFAULT_PRECHECK
} deferred_kind_t;

typedef struct deferred_type_t
{
  deferred_kind_t kind;
  ast_t* type;
  ast_t* owned_temps;
  ast_t* place;
  ast_t* entity;
  isect_amp_t amp;
  bool in_alias_constraint;
  bool before_view;
  struct deferred_type_t* next;
} deferred_type_t;

// Entries are kept in the FIFO order flatten removed them.
struct deferred_types_t
{
  deferred_type_t* head;
  deferred_type_t* tail;
};

static void defer_append(pass_opt_t* opt, deferred_type_t* entry)
{
  entry->next = NULL;

  if(opt->deferred_viewpoint_types == NULL)
  {
    opt->deferred_viewpoint_types = POOL_ALLOC(deferred_types_t);
    opt->deferred_viewpoint_types->head = entry;
    opt->deferred_viewpoint_types->tail = entry;
    return;
  }

  opt->deferred_viewpoint_types->tail->next = entry;
  opt->deferred_viewpoint_types->tail = entry;
}

// Takes ownership of unattached `copy`.
static void defer_type_at(pass_opt_t* opt, deferred_kind_t kind, ast_t* copy,
  ast_t* place, bool in_alias_constraint, isect_amp_t amp)
{
  deferred_type_t* entry = POOL_ALLOC(deferred_type_t);
  entry->kind = kind;
  entry->type = copy;
  entry->owned_temps = NULL;
  entry->place = place;
  entry->entity = opt->check.frame->type;
  entry->amp = amp;
  entry->in_alias_constraint = in_alias_constraint;
  entry->before_view = false;
  entry->next = NULL;
  defer_append(opt, entry);
}

void flatten_defer_default_precheck(pass_opt_t* opt, ast_t* pre_reduce,
  ast_t* owned_temps, ast_t* owner, bool in_alias_constraint, bool before_view,
  isect_amp_t amp)
{
  deferred_type_t* entry = POOL_ALLOC(deferred_type_t);
  entry->kind = DEFER_DEFAULT_PRECHECK;
  entry->type = pre_reduce;
  entry->owned_temps = owned_temps;
  entry->place = (owner != NULL) ? place_of(owner) : NULL;
  ast_t* entity = (owner != NULL) ? typealias_enclosing_entity(owner) : NULL;
  entry->entity = (entity != NULL) ? entity :
    ((opt->check.frame != NULL) ? opt->check.frame->type : NULL);
  entry->amp = amp;
  entry->in_alias_constraint = in_alias_constraint;
  entry->before_view = before_view;
  entry->next = NULL;
  defer_append(opt, entry);
}

static void defer_type(pass_opt_t* opt, deferred_kind_t kind, ast_t* type)
{
  defer_type_at(opt, kind, ast_dup(type), place_of(type), false,
    ISECT_AMP_TYPE);
}

static bool in_alias_body_or_default(ast_t* type)
{
  ast_t* child = type;

  for(ast_t* p = ast_parent(type); p != NULL; child = p, p = ast_parent(p))
  {
    if((ast_id(p) == TK_PROVIDES) && (ast_parent(p) != NULL) &&
      (ast_id(ast_parent(p)) == TK_TYPE))
      return true;

    if((ast_id(p) == TK_TYPEPARAM) && (child == ast_childidx(p, 2)) &&
      (ast_id(ast_parent(ast_parent(p))) == TK_TYPE))
      return true;
  }

  return false;
}

// Whether intersection types in `type` are checked at each use of the
// enclosing alias. Without an alias parameter, a lambda interface's
// intersections are the same at every use, and what flatten puts in place of
// `type` can hide an invalid one.
static bool checked_at_uses(pass_opt_t* opt, ast_t* type)
{
  return (is_alias_lambda_type(opt->check.frame->type, opt) &&
    typealias_param_or_lifted_in(type)) || in_alias_body_or_default(type);
}

static void defer_whole(pass_opt_t* opt, ast_t* type)
{
  defer_type(opt,
    checked_at_uses(opt, type) ? DEFER_WHOLE_NO_ISECTS : DEFER_WHOLE, type);
}

static void defer_whole_no_isects(pass_opt_t* opt, ast_t* type)
{
  defer_type(opt, DEFER_WHOLE_NO_ISECTS, type);
}

static void defer_ref_only(pass_opt_t* opt, ast_t* ref)
{
  defer_type(opt, DEFER_REF_ONLY, ref);
}

static bool in_unused_alias_typearg(ast_t* type)
{
  ast_t* child = type;

  for(ast_t* p = ast_parent(type); p != NULL; child = p, p = ast_parent(p))
  {
    alias_paths_t paths;

    if((ast_id(p) == TK_TYPEARGS) &&
      typealias_typearg_paths(p, child, &paths, NULL) && (paths == 0))
      return true;
  }

  return false;
}

// Whether `left` is in a default or built type argument and matches an earlier
// sibling in that type argument list (where constraints and refused caps are
// checked). When returning true, sets `*needs_isect_check` to true if no
// matching earlier sibling is checked unmodified at ISECT_AMP_TYPE.
static bool left_copied_from_earlier_arg(ast_t* left, bool* needs_isect_check)
{
  bool matched_unchecked = false;
  ast_t* cur = left;

  for(ast_t* p = ast_parent(cur);
    (p != NULL) && (typealias_is_type_node(p) || (ast_id(p) == TK_TYPEARGS));
    cur = p, p = ast_parent(cur))
  {
    if((ast_id(p) != TK_TYPEARGS) ||
      !ast_checkflag(cur, AST_FLAG_BUILT_TYPE | AST_FLAG_DEFAULT_TYPEARG))
      continue;

    for(ast_t* sib = ast_child(p); (sib != NULL) && (sib != cur);
      sib = ast_sibling(sib))
    {
      if(!type_same_tree(sib, left))
        continue;

      if(isect_typearg_checked_unmodified(p, sib))
      {
        *needs_isect_check = false;
        return true;
      }

      matched_unchecked = true;
    }
  }

  if(matched_unchecked)
  {
    *needs_isect_check = true;
    return true;
  }

  return false;
}

static void defer_arrow_left(pass_opt_t* opt, ast_t* left, bool skip_isects)
{
  switch(ast_id(left))
  {
    case TK_TYPEALIASREF:
    case TK_NOMINAL:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    {
      if(typealias_in_synthesized_type(left))
        break;

      bool needs_isect_check = false;

      if(left_copied_from_earlier_arg(left, &needs_isect_check))
      {
        if(!skip_isects && needs_isect_check &&
          !in_unused_alias_typearg(left) && !checked_at_uses(opt, left))
          defer_type(opt, DEFER_ISECTS_ONLY, left);
        break;
      }

      if(skip_isects || in_unused_alias_typearg(left))
        defer_whole_no_isects(opt, left);
      else
        defer_whole(opt, left);
      break;
    }

    case TK_TYPEPARAMREF:
      if(cap_series_has_conversion(left) && !typealias_param_in(left))
        defer_whole(opt, left);
      break;

    default:
      break;
  }
}

static bool right_needs_defer(ast_t* right)
{
  switch(ast_id(right))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEALIASREF:
    case TK_ARROW:
      return true;

    default:
      return false;
  }
}

static void defer_adapted(pass_opt_t* opt, ast_t* type,
  bool viewed_isects_deferred, bool in_unfolded_alias);

static void defer_arrows_in_type(pass_opt_t* opt, ast_t* type,
  bool viewed_isects_deferred)
{
  if(ast_id(type) == TK_ARROW)
  {
    AST_GET_CHILDREN(type, left, right);
    defer_arrow_left(opt, left, viewed_isects_deferred);
    defer_adapted(opt, right, viewed_isects_deferred, true);
    return;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    defer_arrows_in_type(opt, child, viewed_isects_deferred);
}

// Record what viewpoint_type removes from the tree when it adapts `type`.
// This follows viewpoint_type_impl and view_down (type/viewpoint.c): it unfolds
// an alias reference that isn't inside a nominal type, adapts each member of a
// union, intersection or tuple, adapts inner arrows (deferring a removed left
// side and adapting the right side), and keeps a nominal type whole. A
// type argument of an unfolded alias stays in the result where the alias body
// puts it unmodified in a nominal type and not on the left side of `->` (though
// deferred arrows inside it still reduce on substitution).
static void defer_adapted(pass_opt_t* opt, ast_t* type,
  bool viewed_isects_deferred, bool in_unfolded_alias)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        defer_adapted(opt, child, viewed_isects_deferred, in_unfolded_alias);
      return;

    case TK_TYPEALIASREF:
    {
      defer_ref_only(opt, type);
      ast_t* def = (ast_t*)ast_data(type);
      size_t index = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), index++)
      {
        alias_paths_t paths = alias_paths_without(
          typealias_param_paths(def, index), ALIAS_PATH_ARROW_LEFT);
        alias_paths_t unmod_nom = alias_paths_with(
          alias_paths_without(paths, ALIAS_PATH_MODIFIED), ALIAS_PATH_NOMINAL);

        if(unmod_nom != 0)
        {
          if(reify_has_any_arrow(arg))
            defer_arrows_in_type(opt, arg, viewed_isects_deferred);
          continue;
        }

        if(paths != 0)
          defer_adapted(opt, arg, viewed_isects_deferred, true);
        else
          defer_whole_no_isects(opt, arg);
      }
      return;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      defer_arrow_left(opt, left,
        viewed_isects_deferred && in_unfolded_alias);
      defer_adapted(opt, right, viewed_isects_deferred, in_unfolded_alias);
      return;
    }

    default: {}
  }
}

// Check the capabilities and the lambda types in what `ref`, a reference to an
// alias, stands for.
static bool check_ref_parts(pass_opt_t* opt, ast_t* ref)
{
  return (!typealias_ref_needs_cap_unfold(ref) ||
    !type_report_refused_cap(opt, ref, ref)) &&
    flatten_check_lambda_parts(opt, ref, ref) &&
    verify_lambda_type_params(opt, ref);
}

bool flatten_check_alias_use(pass_opt_t* opt, ast_t* ref)
{
  return check_alias_viewpoints_in(opt, ref, false) &&
    check_ref_parts(opt, ref);
}

static bool check_whole(pass_opt_t* opt, ast_t* type, bool check_isects)
{
  bool ok = true;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
      ok = check_alias_ref_constraints(opt, type) &&
        (!check_isects || check_isect_types(opt, type));

      if(ok && !check_ref_parts(opt, type))
        return false;
      break;

    case TK_ISECTTYPE:
      if(check_isects)
        ok = check_isect_types(opt, type);
      break;

    case TK_NOMINAL:
      ok = check_nominal_constraints(opt, type) &&
        (!check_isects || check_lambda_type_isects(opt, type));

      if(ok && lambda_type_checked_here(type, opt) &&
        (!flatten_check_lambda_parts(opt, type, type) ||
          type_report_refused_cap(opt, type, type) ||
          !verify_lambda_type_params(opt, type)))
        return false;
      break;

    case TK_TYPEPARAMREF:
      typeparam_canonicalize_explicit_cap(type, type);
      ok = !type_report_refused_cap(opt, type, type);
      break;

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!check_whole(opt, child, check_isects))
      ok = false;
  }

  return ok;
}

static bool check_isects_only(pass_opt_t* opt, ast_t* type)
{
  bool ok = true;

  if((ast_id(type) == TK_TYPEALIASREF) || (ast_id(type) == TK_ISECTTYPE))
    ok = check_isect_types(opt, type);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(!check_isects_only(opt, child))
      ok = false;
  }

  return ok;
}

bool flatten_check_deferred_types(pass_opt_t* opt)
{
  deferred_types_t* deferred = opt->deferred_viewpoint_types;

  if(deferred == NULL)
    return true;

  opt->deferred_viewpoint_types = NULL;
  bool ok = true;
  deferred_type_t* entry = deferred->head;

  while(entry != NULL)
  {
    deferred_type_t* next = entry->next;
    bool entry_ok = true;

    // Isolate each deferred check from any enclosing pass frame, then restore
    // the entity frame where the type was written. The checks do nothing in the
    // interface of a lambda type, so they run without its frame.
    frame_push(&opt->check, NULL);
    bool pushed_entity = (entry->entity != NULL) &&
      !is_alias_lambda_type(entry->entity, opt) &&
      !is_generic_lambda_type_def(entry->entity) &&
      frame_push(&opt->check, entry->entity);

    // The checks accept some types in code that never runs. They look for that
    // code around the type.
    if(entry->place != NULL)
      ast_set_unlisted_parent(entry->type,
        ast_childidx(entry->place,
          (ast_id(entry->place) == TK_IFTYPE) ? 2 : 7));

    switch(entry->kind)
    {
      case DEFER_REF_ONLY:
        entry_ok = check_alias_ref_constraints(opt, entry->type) &&
          check_ref_parts(opt, entry->type);
        break;

      case DEFER_VIEWED_ARROW:
        entry_ok = check_viewed_alias_isects(opt, entry->type,
          entry->in_alias_constraint, entry->amp);
        break;

      case DEFER_DEFAULT_PRECHECK:
        entry_ok = isect_check_default_precheck(opt, entry->type,
          entry->owned_temps, entry->type, entry->in_alias_constraint,
          entry->before_view, entry->amp);
        break;

      case DEFER_ISECTS_ONLY:
        entry_ok = check_isects_only(opt, entry->type);
        break;

      case DEFER_WHOLE_NO_ISECTS:
        entry_ok = check_whole(opt, entry->type, false);
        break;

      case DEFER_WHOLE:
        entry_ok = check_whole(opt, entry->type, true);
        break;

      case DEFER_PROVIDED_ALIAS:
        entry_ok = ast_checkflag(ast_childidx(entry->entity, 3),
          AST_FLAG_PROVIDES_REPORTED) || check_whole(opt, entry->type, false);
        break;
    }

    if(pushed_entity)
      frame_pop(&opt->check);

    frame_pop(&opt->check);

    if(!entry_ok)
      ok = false;

    ast_free(entry->type);

    if(entry->owned_temps != NULL)
      ast_free(entry->owned_temps);

    POOL_FREE(deferred_type_t, entry);
    entry = next;
  }

  POOL_FREE(deferred_types_t, deferred);
  return ok;
}

deferred_types_t* flatten_take_deferred_types(pass_opt_t* opt)
{
  deferred_types_t* deferred = opt->deferred_viewpoint_types;
  opt->deferred_viewpoint_types = NULL;
  return deferred;
}

void flatten_restore_deferred_types(pass_opt_t* opt, deferred_types_t* outer)
{
  deferred_types_t* inner = opt->deferred_viewpoint_types;
  opt->deferred_viewpoint_types = outer;

  if(inner == NULL)
    return;

  if(opt->deferred_viewpoint_types == NULL)
  {
    opt->deferred_viewpoint_types = inner;
    return;
  }

  opt->deferred_viewpoint_types->tail->next = inner->head;
  opt->deferred_viewpoint_types->tail = inner->tail;
  POOL_FREE(deferred_types_t, inner);
}

void flatten_discard_deferred_types(pass_opt_t* opt)
{
  deferred_types_t* deferred = opt->deferred_viewpoint_types;

  if(deferred == NULL)
    return;

  opt->deferred_viewpoint_types = NULL;
  deferred_type_t* entry = deferred->head;

  while(entry != NULL)
  {
    deferred_type_t* next = entry->next;
    ast_free(entry->type);

    if(entry->owned_temps != NULL)
      ast_free(entry->owned_temps);

    POOL_FREE(deferred_type_t, entry);
    entry = next;
  }

  POOL_FREE(deferred_types_t, deferred);
}

static bool arrow_has_written_cap(ast_t* node)
{
  if(node == NULL)
    return false;

  switch(ast_id(node))
  {
    case TK_TYPEPARAMREF:
      return ast_checkflag(ast_childidx(node, 1), AST_FLAG_WRITTEN_CAP) ||
        cap_series_has_conversion(node);

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(node);

      if((ast_id(ast_childidx(node, 2)) != TK_NONE) ||
        ((def != NULL) && typealias_has_body_cap(def)))
        return true;
      break;
    }

    default: {}
  }

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    if(arrow_has_written_cap(child))
      return true;
  }

  return false;
}

static bool defer_after_nominal_args(ast_t* arrow)
{
  AST_GET_CHILDREN(arrow, left, right);
  return arrow_has_written_cap(arrow) ||
    isect_has_alias_isect_or_arrow(left) ||
    isect_has_alias_isect_or_arrow(right) ||
    typealias_param_or_lifted_in(arrow);
}

// Whether this arrow must stay unreduced until an enclosing arrow, type alias,
// or interface of a lambda type is processed. Keeping it unreduced preserves
// four invariants:
// 1. Deferral covers every position typealias.c's apply_cap_to_type descends
//    into. A capability set on an alias reference applies under the viewpoint,
//    so the viewpoint must still be there.
// 2. An enclosing viewpoint adapts inner viewpoints top-down before an inner
//    non-ephemeral `iso->` compacts non-sendable tuple elements into `iso`.
// 3. An alias body's arrows are reduced only after type arguments are
//    substituted, so bare-type and intersection checks apply to the
//    instantiated arguments rather than the alias's own type parameters.
// 4. Unfolding an alias that applies a viewpoint, capability, or modifier to a
//    type argument applies that change before inner arrows are reduced and
//    intersection-checked.
static bool in_enclosing_arrow_or_alias(ast_t* arrow)
{
  ast_t* child = arrow;
  ast_t* parent = ast_parent(child);
  bool crossed_arrow_boundary = false;
  bool crossed_nominal_args = false;

  while(parent != NULL)
  {
    if(!crossed_arrow_boundary && (ast_id(parent) == TK_TYPEARGS))
    {
      bool ref_modified = false;
      alias_paths_t paths;

      if(typealias_typearg_paths(parent, child, &paths, &ref_modified))
      {
        typealias_arrow_defer_t defer = typealias_typearg_arrow_defer(paths,
          ref_modified);

        if(defer == TYPEALIAS_ARROW_DEFER)
          return true;

        if((defer == TYPEALIAS_ARROW_RESET) &&
          (viewpoint_recorded_type(arrow) == NULL))
          crossed_arrow_boundary = true;
      }
    }

    if(viewpoint_defers_arrow_container(parent))
    {
      child = parent;
      parent = ast_parent(child);
      continue;
    }

    switch(ast_id(parent))
    {
      case TK_TYPEARGS:
      case TK_NOMINAL:
        crossed_arrow_boundary = true;
        crossed_nominal_args = true;
        child = parent;
        parent = ast_parent(child);
        continue;

      case TK_ARROW:
        if(!crossed_arrow_boundary && (ast_childidx(parent, 1) == child))
          return true;

        crossed_arrow_boundary = true;
        child = parent;
        parent = ast_parent(child);
        continue;

      case TK_PROVIDES:
      {
        ast_t* def = ast_parent(parent);
        return (def != NULL) && (ast_id(def) == TK_TYPE) &&
          (!crossed_nominal_args || defer_after_nominal_args(arrow));
      }

      case TK_TYPEPARAM:
      {
        ast_t* typeparams = ast_parent(parent);
        ast_t* def = (typeparams != NULL) ? ast_parent(typeparams) : NULL;

        if((def != NULL) && (ast_id(def) == TK_TYPE))
          return (ast_childidx(parent, 2) == child) &&
            (!crossed_nominal_args || defer_after_nominal_args(arrow));

        if((def != NULL) && ((ast_id(def) == TK_FUN) ||
          (ast_id(def) == TK_BE) || (ast_id(def) == TK_NEW)))
        {
          crossed_arrow_boundary = true;
          child = parent;
          parent = ast_parent(child);
          continue;
        }

        return false;
      }

      case TK_PARAM:
      case TK_PARAMS:
      case TK_TYPEPARAMS:
      case TK_FUN:
      case TK_BE:
      case TK_NEW:
      case TK_MEMBERS:
        crossed_arrow_boundary = true;
        child = parent;
        parent = ast_parent(child);
        continue;

      case TK_INTERFACE:
        return is_generic_lambda_type_def(parent) &&
          (!crossed_nominal_args || defer_after_nominal_args(arrow));

      default:
        return false;
    }
  }

  return false;
}

// Whether this arrow is a viewpoint that written_type_has_arrow finds in a type
// parameter's constraint. It is an error there, and later checks of the
// constraint find it only while it is unreduced. This includes the supertype of
// an iftype: the constraint of the type parameter that the iftype narrows has a
// copy of it.
static bool in_constraint_viewpoint(ast_t* arrow)
{
  if(viewpoint_recorded_type(arrow) != NULL)
    return false;

  ast_t* child = arrow;
  ast_t* parent = ast_parent(child);

  while(viewpoint_defers_arrow_container(parent))
  {
    if(ast_id(parent) == TK_TYPEARGS)
    {
      size_t count;
      bool* used = used_typeargs(ast_parent(parent), &count);
      bool counts = used[ast_index(child)];
      ponyint_pool_free_size(count * sizeof(bool), used);

      if(!counts)
        return false;
    }

    child = parent;
    parent = ast_parent(child);
  }

  return (parent != NULL) && (ast_id(parent) == TK_TYPEPARAM) &&
    (ast_childidx(parent, 1) == child);
}

// Record `arrow`, which is in the definition of an alias or in the interface of
// a lambda type. Each use checks the viewpoints in the definition, and reducing
// `arrow` can remove one: `val->A` is an `A val`, and `T iso^->A` can erase
// `T iso^`. A use can come before the definition or after it.
static void keep_written_viewpoint(ast_t* arrow)
{
  bool in_params = false;
  size_t default_of = SIZE_MAX;
  ast_t* child = arrow;
  ast_t* def = ast_parent(arrow);
  ast_t* method = NULL;

  while((def != NULL) && (ast_id(def) != TK_TYPE))
  {
    if((ast_id(def) == TK_FUN) || (ast_id(def) == TK_BE) ||
      (ast_id(def) == TK_NEW))
    {
      if(method == NULL)
        method = def;
    } else if((ast_id(def) == TK_INTERFACE) &&
      is_generic_lambda_type_def(def)) {
      program_add_alias_viewpoint((method != NULL) ? method : def,
        ast_dup(arrow), false, SIZE_MAX);
      return;
    } else if((ast_id(def) == TK_TYPEPARAM) &&
      (ast_id(ast_parent(ast_parent(def))) == TK_TYPE)) {
      in_params = true;

      if(ast_childidx(def, 2) == child)
        default_of = ast_index(def);
    }

    child = def;
    def = ast_parent(def);
  }

  pony_assert(def != NULL);
  program_add_alias_viewpoint(def, ast_dup(arrow), in_params, default_of);
}

// Whether `arrow` sits in a context where an entity's own `this->` must use
// the full {ref, val, box} range even inside a primitive: method signatures or
// guards (excluding method bodies and parameter default arguments), or
// non-capture/non-field-initializer positions of nested object or lambda
// literals.
static bool arrow_uses_own_full_this_range(ast_t* arrow)
{
  bool in_field_init = false;
  bool in_def_arg = false;

  for(ast_t* p = ast_parent(arrow), *child = arrow; p != NULL;
    child = p, p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_PARAM:
        if(child == ast_childidx(p, 2))
          in_def_arg = true;
        break;

      case TK_FLET:
      case TK_FVAR:
      case TK_EMBED:
        if(child == ast_childidx(p, 2))
          in_field_init = true;
        break;

      case TK_LAMBDA:
      case TK_BARELAMBDA:
        if(child != ast_childidx(p, 4))
          return true;

        in_field_init = false;
        in_def_arg = false;
        break;

      case TK_OBJECT:
        if(!in_field_init)
          return true;

        in_field_init = false;
        in_def_arg = false;
        break;

      case TK_FUN:
      case TK_NEW:
      case TK_BE:
        if((child != ast_childidx(p, 7)) && !in_def_arg)
          return true;

        in_field_init = false;
        in_def_arg = false;
        break;

      case TK_PRIMITIVE:
      case TK_CLASS:
      case TK_ACTOR:
      case TK_STRUCT:
      case TK_TRAIT:
      case TK_INTERFACE:
        return false;

      default: {}
    }
  }

  return false;
}

static bool arrow_has_typeparam(ast_t* type);

static void arrow_ctx_has_typeparam(ast_t** typep, void* env)
{
  bool* found = (bool*)env;

  if(!*found && arrow_has_typeparam(*typep))
    *found = true;
}

static bool arrow_has_typeparam(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return true;

    case TK_ARROW:
    {
      if(arrow_has_typeparam(ast_child(type)) ||
        arrow_has_typeparam(ast_childidx(type, 1)))
        return true;

      if(ast_arrow_view_ctx(type) != NULL)
      {
        bool found = false;
        viewpoint_ctx_each_type(type, arrow_ctx_has_typeparam, &found);
        return found;
      }

      return false;
    }

    case TK_NOMINAL:
      return arrow_has_typeparam(ast_childidx(type, 2));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(arrow_has_typeparam(child))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
      return true;

    default:
      return false;
  }
}

static void copy_arrow_flags(ast_t* dst, ast_t* src)
{
  if(ast_checkflag(src, AST_FLAG_SYNTHESIZED))
    ast_setflag_tree(dst, AST_FLAG_SYNTHESIZED);

  if(ast_checkflag(src, AST_FLAG_DEFAULT_TYPEARG))
    ast_setflag(dst, AST_FLAG_DEFAULT_TYPEARG);

  if(ast_checkflag(src, AST_FLAG_BUILT_TYPE))
    ast_setflag(dst, AST_FLAG_BUILT_TYPE);
}

static ast_t* reduce_written_arrow(pass_opt_t* opt, ast_t* arrow,
  bool resolve_steps, bool in_isect, bool own_full)
{
  bool saved_comparing = opt->check.comparing_methods;
  bool saved_isect = opt->check.in_isect_norm;

  if(in_isect)
    opt->check.in_isect_norm = true;

  if(own_full)
    opt->check.comparing_methods = true;

  bool in_typeargs = viewpoint_in_typeargs(arrow);
  ast_t* r_ast = resolve_steps ?
    viewpoint_reduce_resolve_steps(arrow, in_typeargs, opt) :
    viewpoint_reduce(arrow, ast_child(arrow), in_typeargs, opt);

  opt->check.comparing_methods = saved_comparing;
  opt->check.in_isect_norm = saved_isect;

  if(r_ast == NULL)
    return NULL;

  copy_arrow_flags(r_ast, arrow);
  return r_ast;
}

static bool in_enclosing_arrow_spine(ast_t* arrow)
{
  ast_t* child = arrow;
  ast_t* parent = ast_parent(child);

  while(parent != NULL)
  {
    switch(ast_id(parent))
    {
      case TK_ARROW:
        return true;

      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
      case TK_TUPLETYPE:
        child = parent;
        parent = ast_parent(child);
        continue;

      default:
        return false;
    }
  }

  return false;
}

static bool flatten_re_reduce_arrow_impl(pass_opt_t* opt, ast_t** astp);

static bool flatten_re_reduce_left_arrows(pass_opt_t* opt, ast_t** astp)
{
  if((astp == NULL) || (*astp == NULL))
    return false;

  switch(ast_id(*astp))
  {
    case TK_ARROW:
      return flatten_re_reduce_arrow_impl(opt, astp);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      bool changed = false;
      ast_t* child = ast_child(*astp);

      while(child != NULL)
      {
        ast_t* next = ast_sibling(child);
        ast_t* cur = child;

        if(flatten_re_reduce_left_arrows(opt, &cur))
          changed = true;

        child = next;
      }

      return changed;
    }

    default:
      return false;
  }
}

static bool flatten_re_reduce_arrow_impl(pass_opt_t* opt, ast_t** astp)
{
  bool has_this = viewpoint_spine_contains_any_this(*astp);

  if(!has_this && !viewpoint_arrow_origin_deferred_in_flatten(*astp))
    return false;

  ast_t* left = ast_child(*astp);
  bool left_changed = flatten_re_reduce_left_arrows(opt, &left);

  if(left_changed)
    has_this = viewpoint_spine_contains_any_this(*astp);

  bool has_tp = has_this && arrow_has_typeparam(*astp);

  if(!left_changed && has_this && !has_tp && viewpoint_this_can_be_ref(opt))
    return false;

  if(!viewpoint_can_reduce_arrow(*astp))
    return left_changed;

  bool in_isect = has_this && viewpoint_entity_has_restricted_this(opt) &&
    type_in_value_isect(*astp);
  bool own_full = has_this && !viewpoint_this_can_be_ref(opt) &&
    arrow_uses_own_full_this_range(*astp);

  if(!left_changed && has_this && !has_tp && (in_isect || own_full))
    return false;

  left = ast_child(*astp);
  ast_t* right = ast_sibling(left);

  if(has_this && (ast_id(left) == TK_THISTYPE) &&
    ((ast_id(right) == TK_TYPEPARAMREF) || (ast_id(right) == TK_NOMINAL)) &&
    arrow_mods_empty(*astp) && (ast_arrow_view_ctx(*astp) == NULL))
  {
    bool saved_comparing = opt->check.comparing_methods;
    bool saved_isect = opt->check.in_isect_norm;

    if(in_isect)
      opt->check.in_isect_norm = true;

    if(own_full)
      opt->check.comparing_methods = true;

    ast_t* simp = viewpoint_simplify_in_type(*astp, opt);
    opt->check.comparing_methods = saved_comparing;
    opt->check.in_isect_norm = saved_isect;

    if(simp == *astp)
      return left_changed;

    copy_arrow_flags(simp, *astp);
    ast_replace(astp, simp);
    *astp = typeexpr_hoist_same_kind_child(*astp);
    return true;
  }

  ast_t* r_ast = reduce_written_arrow(opt, *astp, false, in_isect, own_full);

  if(r_ast == NULL)
    return left_changed;

  if(type_same_tree(r_ast, *astp))
  {
    ast_free_unattached(r_ast);
    return left_changed;
  }

  ast_replace(astp, r_ast);
  *astp = typeexpr_hoist_same_kind_child(*astp);
  return true;
}

void flatten_re_reduce_arrow(pass_opt_t* opt, ast_t** astp)
{
  if(in_enclosing_arrow_spine(*astp) || in_enclosing_arrow_or_alias(*astp) ||
    in_constraint_viewpoint(*astp))
    return;

  flatten_re_reduce_arrow_impl(opt, astp);
}

void flatten_re_reduce_arrows_in_tree(pass_opt_t* opt, ast_t** astp)
{
  if((astp == NULL) || (*astp == NULL))
    return;

  ast_t* child = ast_child(*astp);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);
    flatten_re_reduce_arrows_in_tree(opt, &child);
    child = next;
  }

  if(ast_id(*astp) == TK_ARROW)
    flatten_re_reduce_arrow(opt, astp);
}

static bool check_embed_type_node(pass_opt_t* opt, ast_t* type, ast_t* error_at,
  bool allow_deferred)
{
  bool ok = true;
  ast_t* check_type = type;
  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);
    if(unfolded != NULL)
      check_type = unfolded;
    else
      ok = false;
  }

  if(allow_deferred && ok && (ast_id(check_type) == TK_ARROW) &&
    viewpoint_arrow_origin_deferred_in_flatten(check_type))
  {
    ast_free_unattached(unfolded);
    return true;
  }

  if(ok &&
    (ast_id(check_type) != TK_NOMINAL ||
      is_pointer(check_type) || is_nullable_pointer(check_type)))
    ok = false;

  if(ok)
  {
    ast_t* def = (ast_t*)ast_data(check_type);

    if(def == NULL)
    {
      ok = false;
    } else {
      switch(ast_id(def))
      {
        case TK_STRUCT:
        case TK_CLASS:
          break;

        default:
          ok = false;
          break;
      }
    }
  }

  if(!ok)
  {
    ast_free_unattached(unfolded);
    ast_error(opt->check.errors, error_at,
      "embedded fields must be classes or structs");
    return false;
  }

  if(cap_single(check_type) == TK_TAG)
  {
    ast_free_unattached(unfolded);
    ast_error(opt->check.errors, error_at, "embedded fields cannot be tag");
    return false;
  }

  ast_free_unattached(unfolded);
  return true;
}

static bool check_embed_type(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, id, type, init);
  (void)id;
  (void)init;
  return check_embed_type_node(opt, type, type, true);
}

ast_t* flatten_re_reduce_deferred_copy(pass_opt_t* opt, ast_t* type)
{
  bool saved_comparing = opt->check.comparing_methods;

  if(!viewpoint_this_can_be_ref(opt) && arrow_uses_own_full_this_range(type))
    opt->check.comparing_methods = true;

  ast_t* tmp = (ast_id(type) == TK_TYPEALIASREF) ?
    typealias_unfold(type) : ast_dup(type);

  if((tmp != NULL) && (ast_id(tmp) == TK_ARROW))
    flatten_re_reduce_arrows_in_tree(opt, &tmp);

  opt->check.comparing_methods = saved_comparing;
  return tmp;
}

static bool type_may_have_arrow_arg(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ARROW:
    case TK_TYPEALIASREF:
      return true;

    case TK_TYPEARGS:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_may_have_arrow_arg(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

bool flatten_type_may_have_deferred_arrow(ast_t* type)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_ARROW)
    return viewpoint_arrow_origin_deferred_in_flatten(type);

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    return (def != NULL) && (ast_id(def) == TK_TYPE) &&
      (typealias_body_has_cap_reachable_arrow(def) ||
        type_may_have_arrow_arg(ast_childidx(type, 1)));
  }

  return false;
}

bool flatten_finalize_deferred_arrows(ast_t* ast, pass_opt_t* opt)
{
  if((ast == NULL) || ast_checkflag(ast, AST_FLAG_PRESERVE))
    return true;

  switch(ast_id(ast))
  {
    case TK_PROGRAM:
    case TK_MODULE:
    case TK_FILE:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
    case TK_TRAIT:
    case TK_INTERFACE:
    case TK_MEMBERS:
    case TK_METHODGROUP:
      break;

    case TK_EMBED:
    {
      ast_t* type = ast_childidx(ast, 1);

      if(!flatten_type_may_have_deferred_arrow(type))
        return true;

      unfold_scope_begin();
      ast_t* tmp = flatten_re_reduce_deferred_copy(opt, type);

      if(tmp == NULL)
      {
        bool ok = check_embed_type_node(opt, type, type, false);
        unfold_scope_end();
        return ok;
      }

      bool ok = check_embed_type_node(opt, tmp, type, false);
      ast_free_unattached(tmp);
      unfold_scope_end();
      return ok;
    }

    case TK_FUN:
    {
      if(ast_id(ast_childidx(ast, 7)) == TK_NONE)
        return true;

      ast_t* result = ast_childidx(ast, 4);

      if(flatten_type_may_have_deferred_arrow(result))
      {
        bool pop_fun = frame_push(&opt->check, ast);
        unfold_scope_begin();
        ast_t* tmp = flatten_re_reduce_deferred_copy(opt, result);

        if(tmp != NULL)
        {
          sugar_fun_body_with_result(ast, tmp, opt);
          ast_free_unattached(tmp);
        }

        unfold_scope_end();

        if(pop_fun)
          frame_pop(&opt->check);
      }

      return true;
    }

    default:
      return true;
  }

  bool pop = frame_push(&opt->check, ast);
  bool ok = true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!flatten_finalize_deferred_arrows(child, opt))
      ok = false;
  }

  if(pop)
    frame_pop(&opt->check);

  return ok;
}

static ast_result_t flatten_arrow(pass_opt_t* opt, ast_t** astp)
{
  if((program_has_type_errortype(*astp) ||
      (errors_get_count(opt->check.errors) > 0)) &&
    type_has_errortype(*astp))
    return AST_ERROR;

  AST_GET_CHILDREN(*astp, left, right);

  // Flattening the left side can leave a type that can't be a viewpoint. If the
  // left side was already wrong as written, pre_pass_flatten has reported it.
  if(!viewpoint_left_side_ok(*astp))
  {
    if(errors_get_count(opt->check.errors) == 0)
      check_left_side(opt, *astp);

    return AST_ERROR;
  }

  bool in_constraint = in_constraint_viewpoint(*astp);
  bool at_uses = checked_at_lambda_type(opt, *astp);

  if(!in_constraint && !at_uses && ast_arrow_has_unbuilt_left(*astp) &&
    !check_written_origin(opt, left))
    return AST_ERROR;

  // Keep arrows inside an enclosing arrow's RHS or a type alias until the
  // outermost arrow adapts them top-down or alias unfolding reduces them. Keep
  // an arrow in a constraint, so that later checks of the constraint find it.
  if(in_enclosing_arrow_or_alias(*astp) || in_constraint)
    return AST_OK;

  // A type parameter in the arrow has an invalid constraint. Flatten reports
  // that at the type parameter or at a reference to it, so this adds no
  // message.
  if(!viewpoint_typeparams_have_caps(*astp))
    return AST_ERROR;

  if(typealias_param_in(*astp) || at_uses)
    keep_written_viewpoint(*astp);

  bool has_this = viewpoint_spine_contains_any_this(*astp);
  bool in_isect = has_this && type_in_value_isect(*astp);
  bool own_full = has_this && !viewpoint_this_can_be_ref(opt) &&
    arrow_uses_own_full_this_range(*astp);
  ast_t* r_ast = reduce_written_arrow(opt, *astp, true, in_isect, own_full);

  if(r_ast == NULL)
    return AST_ERROR;

  // The check of each lambda type uses the record of the viewpoint.
  if(at_uses && !is_alias_lambda_type(opt->check.frame->type, opt))
  {
    ast_replace(astp, r_ast);
    return AST_OK;
  }

  if(!((ast_id(r_ast) == TK_ARROW) && type_same_tree(ast_child(r_ast), left)))
    defer_arrow_left(opt, left, false);

  if(right_needs_defer(right) &&
    !type_same_tree(r_ast, right) &&
    !((ast_id(r_ast) == TK_ARROW) &&
      type_same_tree(ast_childidx(r_ast, 1), right)))
  {
    isect_amp_t amp = ISECT_AMP_TYPE;
    bool defer_viewed_isects = !is_addressof_type(opt->check.frame->type,
      opt) && isect_viewed_arrow_amp(*astp, &amp);
    defer_adapted(opt, right, defer_viewed_isects, false);

    if(defer_viewed_isects)
    {
      ast_t* copy = ast_dup(*astp);
      ast_t* opened = viewpoint_or_alias_open(left, opt);

      if(opened != NULL)
      {
        ast_t* copy_left = ast_child(copy);
        ast_replace(&copy_left, opened);
        ast_arrow_mark_provenance(copy);
      }

      bool alias_constraint = typealias_in_alias_constraint(*astp);
      isect_mark_viewed_arrow_result(copy, r_ast, alias_constraint, amp);
      defer_type_at(opt, DEFER_VIEWED_ARROW, copy, place_of(*astp),
        alias_constraint, amp);
    }
  }
  ast_replace(astp, r_ast);
  return AST_OK;
}

// Process the given provides type
static bool flatten_provided_type(pass_opt_t* opt, ast_t* provides_type,
  ast_t* error_at, ast_t* list_parent, ast_t** list_end)
{
  pony_assert(error_at != NULL);
  pony_assert(provides_type != NULL);
  pony_assert(list_parent != NULL);
  pony_assert(list_end != NULL);

  switch(ast_id(provides_type))
  {
    case TK_PROVIDES:
    case TK_ISECTTYPE:
      // Flatten all children
      for(ast_t* p = ast_child(provides_type); p != NULL; p = ast_sibling(p))
      {
        if(!flatten_provided_type(opt, p, error_at, list_parent, list_end))
          return false;
      }

      return true;

    case TK_NOMINAL:
    {
      // Check type is a trait or interface
      ast_t* def = (ast_t*)ast_data(provides_type);
      pony_assert(def != NULL);

      if(ast_id(def) != TK_TRAIT && ast_id(def) != TK_INTERFACE)
      {
        ast_error(opt->check.errors, error_at,
          "invalid provides type. Can only be interfaces, traits and intersects of those.");
        ast_error_continue(opt->check.errors, provides_type,
          "invalid type here");
        return false;
      }

      // Add type to new provides list. A provides list ignores the capability
      // that an alias gives a type. Subtype checks set the capability of each
      // type in the list, and they can't do that if it has recorded changes.
      ast_list_append(list_parent, list_end, provides_type);
      ast_setdata(*list_end, ast_data(provides_type));
      type_clear_changes(*list_end);

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(provides_type);

      if(unfolded == NULL)
        return false;

      bool r = flatten_provided_type(opt, unfolded, error_at,
        list_parent, list_end);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_ARROW:
      // check_provides_type in syntax.c rejects a viewpoint that isn't in a type
      // alias. A viewpoint only changes capabilities.
      return flatten_provided_type(opt, ast_childidx(provides_type, 1),
        error_at, list_parent, list_end);

    default:
      ast_error(opt->check.errors, error_at,
        "invalid provides type. Can only be interfaces, traits and intersects of those.");
      ast_error_continue(opt->check.errors, provides_type, "invalid type here");
      return false;
  }
}

// The flattened list doesn't have the aliases in `provides`, so the expr pass
// can't check their type arguments. Defer that check.
static void defer_provided_aliases(pass_opt_t* opt, ast_t* provides)
{
  switch(ast_id(provides))
  {
    case TK_PROVIDES:
    case TK_ISECTTYPE:
      for(ast_t* p = ast_child(provides); p != NULL; p = ast_sibling(p))
        defer_provided_aliases(opt, p);

      break;

    case TK_TYPEALIASREF:
      defer_type(opt, DEFER_PROVIDED_ALIAS, provides);
      break;

    default: {}
  }
}

// Flatten a provides type into a list, checking all types are traits or
// interfaces
static ast_result_t flatten_provides_list(pass_opt_t* opt, ast_t* provider,
  int index)
{
  pony_assert(provider != NULL);

  ast_t* provides = ast_childidx(provider, index);

  if(ast_id(provides) == TK_NONE)
    return AST_OK;

  ast_t* list = ast_from(provides, TK_PROVIDES);
  ast_t* list_end = NULL;

  if(!flatten_provided_type(opt, provides, provider, list, &list_end))
  {
    ast_free(list);
    return AST_ERROR;
  }

  pony_assert(opt->check.frame->type == provider);
  defer_provided_aliases(opt, provides);
  ast_replace(&provides, list);
  return AST_OK;
}

enum
{
  REACH_UNMOD = 1 << 0,
  REACH_MOD = 1 << 1
};

typedef struct tp_cycle_state_t
{
  ast_t* root;
  uint8_t mask;
} tp_cycle_state_t;

typedef struct tp_cycle_vec_t
{
  tp_cycle_state_t stack[32];
  tp_cycle_state_t* items;
  size_t count;
  size_t cap;
} tp_cycle_vec_t;

static void tp_cycle_vec_init(tp_cycle_vec_t* v)
{
  v->items = v->stack;
  v->count = 0;
  v->cap = 32;
}

static uint8_t tp_cycle_vec_add(tp_cycle_vec_t* v, ast_t* root, uint8_t mask)
{
  for(size_t i = 0; i < v->count; i++)
  {
    if(v->items[i].root == root)
    {
      uint8_t added = (uint8_t)(mask & (uint8_t)~v->items[i].mask);
      v->items[i].mask |= mask;
      return added;
    }
  }

  if(v->count == v->cap)
  {
    size_t new_cap = v->cap * 2;
    tp_cycle_state_t* next;

    if(v->items == v->stack)
    {
      next = (tp_cycle_state_t*)ponyint_pool_alloc_size(
        new_cap * sizeof(tp_cycle_state_t));
      memcpy(next, v->stack, v->count * sizeof(tp_cycle_state_t));
    } else {
      next = (tp_cycle_state_t*)ponyint_pool_realloc_size(
        v->cap * sizeof(tp_cycle_state_t),
        new_cap * sizeof(tp_cycle_state_t), v->items);
    }

    v->items = next;
    v->cap = new_cap;
  }

  v->items[v->count].root = root;
  v->items[v->count].mask = mask;
  v->count++;
  return mask;
}

static void tp_cycle_vec_free(tp_cycle_vec_t* v)
{
  if(v->items != v->stack)
    ponyint_pool_free_size(v->cap * sizeof(tp_cycle_state_t), v->items);
}

static bool check_cyclic_cap_walk(pass_opt_t* opt, ast_t* tp, ast_t* target,
  ast_t* type, uint8_t mod_mask, tp_cycle_vec_t* visited)
{
  if((type == NULL) || (mod_mask == 0))
    return true;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!check_cyclic_cap_walk(opt, tp, target, child, mod_mask, visited))
          return false;
      }
      return true;

    case TK_NOMINAL:
      return true;

    case TK_ARROW:
      return check_cyclic_cap_walk(opt, tp, target, ast_childidx(type, 1),
        REACH_MOD, visited);

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return true;

      ast_t* root = typeparam_root(def);
      bool ref_mod = !cap_series_empty(type) || (type_eph(type) != TK_NONE) ||
        ast_checkflag(ast_childidx(type, 1), AST_FLAG_WRITTEN_CAP);
      uint8_t step_mask = ref_mod ? REACH_MOD : mod_mask;

      if(root == target)
      {
        if((step_mask & REACH_MOD) != 0)
        {
          ast_error(opt->check.errors, tp,
            "type parameter '%s' has a cyclic capability or modifier "
            "constraint", ast_name(ast_child(tp)));
          ast_error_continue(opt->check.errors, type,
            ref_mod ?
              "capability or modifier applied to '%s' here closes the cycle" :
              "reference to '%s' here closes the cycle",
            ast_name(ast_child(type)));
          return false;
        }

        return true;
      }

      uint8_t new_mask = tp_cycle_vec_add(visited, root, step_mask);

      if(new_mask == 0)
        return true;

      ast_t* next_con = ast_childidx(root, 1);

      if((next_con != NULL) && (ast_id(next_con) != TK_NONE) &&
        !is_own_constraint(next_con, root))
      {
        if(!check_cyclic_cap_walk(opt, tp, target, next_con, new_mask,
          visited))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* inner_def = (ast_t*)ast_data(type);

      if((inner_def == NULL) || (ast_id(inner_def) != TK_TYPE))
        return true;

      ast_t* inner_tps = ast_childidx(inner_def, 1);
      size_t param_count = ast_childcount(inner_tps);

      if(param_count == 0)
        return true;

      bool ref_mod = (ast_id(ast_childidx(type, 2)) != TK_NONE) ||
        (ast_id(ast_childidx(type, 3)) != TK_NONE);
      uint8_t edge_mask = ref_mod ? REACH_MOD : mod_mask;
      const int blocking = ALIAS_PATH_NOMINAL | ALIAS_PATH_ARROW_LEFT;
      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1));
        (arg != NULL) && (i < param_count); arg = ast_sibling(arg), i++)
      {
        alias_paths_t paths = alias_paths_without(
          typealias_param_paths(inner_def, i), blocking);

        if(paths == 0)
          continue;

        uint8_t arg_mask = 0;

        if(alias_paths_without(paths, ALIAS_PATH_MODIFIED) != 0)
          arg_mask |= edge_mask;

        if(alias_paths_with(paths, ALIAS_PATH_MODIFIED) != 0)
          arg_mask |= REACH_MOD;

        if((arg_mask != 0) &&
          !check_cyclic_cap_walk(opt, tp, target, arg, arg_mask, visited))
          return false;
      }

      return true;
    }

    default:
      return true;
  }
}

static bool check_cyclic_cap_constraints(pass_opt_t* opt, ast_t* typeparams)
{
  bool ok = true;

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    if((typeparam_origin(tp) != NULL) ||
      ast_checkflag(ast_childidx(tp, 1), AST_FLAG_SYNTHESIZED))
      continue;

    ast_t* constraint = ast_childidx(tp, 1);

    if((constraint == NULL) || (ast_id(constraint) == TK_NONE))
      continue;

    tp_cycle_vec_t visited;
    tp_cycle_vec_init(&visited);

    if(!check_cyclic_cap_walk(opt, tp, typeparam_root(tp), constraint,
      REACH_UNMOD, &visited))
      ok = false;

    tp_cycle_vec_free(&visited);
  }

  return ok;
}

ast_result_t pre_pass_flatten(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;
  bool ok = check_if_written_type(options, ast);

  // An iftype's narrowings come after its then branch in the tree, and a
  // guard's come after the method's parameters and result. Those can name the
  // narrowings, so finish the narrowings first.
  switch(ast_id(ast))
  {
    case TK_ARROW:
      // Reducing a viewpoint in the left side can leave a type parameter there,
      // so check what the program wrote.
      ok = check_left_side(options, ast) && ok;
      break;

    case TK_QUALIFY:
      ok = check_alias_in_expr(options, ast_child(ast), ast_childidx(ast, 1));
      break;

    case TK_REFERENCE:
    case TK_DOT:
      if(ast_id(ast_parent(ast)) != TK_QUALIFY)
        ok = check_alias_in_expr(options, ast, NULL);
      break;

    case TK_TYPEPARAMS:
      ok = check_cyclic_cap_constraints(options, ast);
      ok = check_declared_caps(options, ast) && ok;
      break;

    case TK_IFTYPE:
    {
      ast_result_t r = finish_narrowings(options, ast);

      if(r == AST_FATAL)
        return AST_FATAL;

      ok = (r == AST_OK);

      if(program_has_deferred_defaults(ast) &&
        reify_has_deferred_default_outside_narrowings(ast_childidx(ast, 2)) &&
        !reify_resolve_deferred_defaults_fixpoint(ast_childidx(ast, 2),
          REIFY_DEFERRED_SKIP_NARROWINGS, options))
        return AST_FATAL;

      break;
    }

    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    {
      ast_t* guard = ast_childidx(ast, 5);

      if(ast_id(guard) != TK_NONE)
      {
        ast_result_t r = finish_narrowings(options, guard);

        if(r == AST_FATAL)
          return AST_FATAL;

        ok = (r == AST_OK);

        if(program_has_deferred_defaults(ast))
        {
          // Guard narrowings apply to params (3), result (4), and body (7),
          // not to the method's own typeparams (2; outside_own_guard in
          // names.c).
          size_t children[] = {3, 4, 7};

          for(size_t i = 0; i < 3; i++)
          {
            ast_t* child = ast_childidx(ast, children[i]);

            if(reify_has_deferred_default_outside_narrowings(child) &&
              !reify_resolve_deferred_defaults_fixpoint(child,
                REIFY_DEFERRED_SKIP_NARROWINGS, options))
              return AST_FATAL;
          }
        }
      }

      break;
    }

    default: {}
  }

  return ok ? AST_OK : AST_ERROR;
}

ast_result_t pass_flatten(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;

  switch(ast_id(ast))
  {
    case TK_UNIONTYPE:
      return flatten_union(options, ast);

    case TK_ISECTTYPE:
      return flatten_isect(options, ast);

    case TK_FUN:
      // The sugar pass calls this too, but type aliases aren't resolved and
      // viewpoints aren't reduced there.
      sugar_fun_body(ast, options);
      break;

    case TK_ARROW:
      return flatten_arrow(options, astp);

    case TK_TYPEPARAM:
      return flatten_typeparam(options, ast);

    case TK_TYPEPARAMREF:
      return flatten_typeparamref(options, ast);

    case TK_TYPEALIASREF:
    {
      if(is_addressof_type(options->check.frame->type, options))
        break;

      ast_t* iftype_constraint = options->check.frame->iftype_constraint;
      ast_t* constraint = options->check.frame->constraint;
      bool in_constraint = (constraint != NULL) || (iftype_constraint != NULL);
      bool in_iftype = iftype_constraint != NULL;

      // An iftype condition's or guard's supertype is also copied into the
      // narrowed type parameter's constraint. The written supertype is checked
      // where it is written, so skip the copy and report each error once.
      if((constraint != NULL) && !in_iftype)
      {
        ast_t* owner = typeparam_origin(ast_parent(constraint));

        if((owner != NULL) &&
          ((ast_id(owner) == TK_IFTYPE) || (ast_id(owner) == TK_IFTYPEGUARD)))
          break;
      }

      return check_typealiasref(options, ast, in_constraint);
    }

    case TK_EMBED:
      return check_embed_type(options, ast) ? AST_OK : AST_ERROR;

    case TK_ACTOR:
    case TK_CLASS:
    case TK_STRUCT:
    case TK_PRIMITIVE:
    case TK_TRAIT:
    case TK_INTERFACE:
      return flatten_provides_list(options, ast, 3);

    default: {}
  }

  return AST_OK;
}
