#include "isect.h"
#include "../pass/expr.h"
#include "cap.h"
#include "guard.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "ponyassert.h"
#include <string.h>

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

// The number of nodes in the type arguments of the outermost use of `def` that
// the walk is in.
typedef struct lambda_size_t
{
  ast_t* def;
  size_t nodes;
  struct lambda_size_t* next;
} lambda_size_t;

// What to check of the members of an intersection outside nominal types. Inside
// them it's always everything.
typedef enum
{
  RULES_ALL,

  // Only what kind of type each member is.
  RULES_KINDS,

  // The same, and RULES_ALL for the type after a viewpoint follows: right after
  // this, or at each use of the alias if its type parameter is the viewpoint. A
  // union that can become one type there isn't an error yet.
  RULES_KINDS_BEFORE_VIEW,

  RULES_COUNT
} isect_rules_t;

typedef struct isect_check_t
{
  pass_opt_t* opt;

  // Where to report an error, or NULL to report none.
  ast_t* at;

  // The alias references and viewpoints already walked, for each set of rules
  // and each meaning of `&`.
  alias_memo_t* walked[RULES_COUNT][AMP_MEANINGS];

  isect_rules_t rules;

  // Don't check the type arguments of nominal types.
  bool skip_typeargs;

  // The walk is in a type as it's written, and not in what an alias stands for.
  // An `&` or an alias that is written inside a nominal type or on the left
  // side of a viewpoint is checked on its own.
  bool written;

  // Don't compare capabilities after a viewpoint that names a type parameter of
  // an alias. That is for the body of the alias, where each use is checked with
  // the type argument. A constraint isn't part of a use.
  bool defer_alias_params;

  // The interfaces for lambda types in aliases that the walk is in, and how
  // large the type arguments of the first of them for each interface are.
  astlist_t* lambdas;
  lambda_size_t* sizes;

  // Whether to go on after the usual number of uses of a lambda type in its own
  // signature, and whether a walk has stopped there where it could go on.
  bool all_uses;
  bool stopped;

  // The interfaces for lambda types that finds_isect is true for, and the ones
  // that it's false for.
  astlist_t* with_isect;
  astlist_t* without_isect;

  // Copies of method type parameters, to free after the walk.
  astlist_t* typeparams;

  // How many nodes of types the walk has been in inside those interfaces, and
  // whether that's too many.
  size_t steps;
  bool too_complex;
} isect_check_t;

// If the signature of a lambda type in an alias has an `&`, there can be
// exponentially more types to check than the program has aliases.
#define ISECT_WALK_MAX 16384

static isect_check_t new_check(pass_opt_t* opt, ast_t* at)
{
  isect_check_t check;
  memset(&check, 0, sizeof(check));
  check.opt = opt;
  check.at = at;
  return check;
}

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
    split = viewpoint_reifyarrow_with(a, b, NULL, &r_a, &r_b, opt);
  else if(ast_id(b) == TK_ARROW)
    split = viewpoint_reifyarrow_with(b, a, NULL, &r_b, &r_a, opt);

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

// The first alias in `type` that isn't inside a nominal type or on the left
// side of a viewpoint, or NULL.
static ast_t* alias_outside_nominal(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
      return type;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* alias = alias_outside_nominal(child);

        if(alias != NULL)
          return alias;
      }

      return NULL;

    case TK_ARROW:
      return alias_outside_nominal(ast_childidx(type, 1));

    default:
      return NULL;
  }
}

// forbidden_kind for a type as it's written. After a viewpoint, a union can
// become one type: `(I1 iso | I1 ref)` becomes `I1 val` after `val->`. So a
// union counts as its first member if the members are subtypes of each other
// apart from the capabilities.
static const char* forbidden_written_kind(ast_t* member, pass_opt_t* opt)
{
  ast_t* type = member;

  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  if(ast_id(type) != TK_UNIONTYPE)
    return forbidden_kind(type);

  ast_t* members = type_union_members(type);
  ast_t* first = ast_child(members);
  bool one_type = true;

  for(ast_t* m = ast_sibling(first); one_type && (m != NULL);
    m = ast_sibling(m))
    one_type = is_subtype_ignore_cap(m, first, NULL, opt) &&
      is_subtype_ignore_cap(first, m, NULL, opt);

  const char* kind = forbidden_kind(one_type ? first : type);
  ast_free_unattached(members);
  return kind;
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
    } else if((ast_id(child) == TK_ARROW) &&
      (alias_outside_nominal(child) != NULL) &&
      viewpoint_can_reduce_arrow(child)) {
      // The flatten pass has kept this viewpoint because of a recursive alias.
      member = viewpoint_reduce(child, ast_child(child), false, opt);

      if(member == NULL)
        member = child;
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

  if(check->at != isect)
    ast_error_frame(&frame, isect, "the intersection type is here");

  if(advice != NULL)
    ast_error_frame(&frame, check->at, "%s", advice);

  errorframe_report(&frame, check->opt->check.errors);
  return false;
}

// Whether the type arguments of `ref`, a nominal type or an alias reference,
// fit their constraints. With `this_can_be_ref`, `this` can be a ref even in a
// primitive.
static bool typeargs_fit(ast_t* ref, bool this_can_be_ref, pass_opt_t* opt)
{
  ast_t* typeparams = ast_childidx((ast_t*)ast_data(ref), 1);
  ast_t* typeargs = ast_childidx(ref, (ast_id(ref) == TK_NOMINAL) ? 2 : 1);
  bool saved = opt->check.comparing_methods;
  opt->check.comparing_methods = saved || this_can_be_ref;
  bool ok = check_constraints(NULL, typeparams, typeargs, false, opt);
  opt->check.comparing_methods = saved;
  return ok;
}

// Finds a type in `type`, a member of an intersection type in a primitive, that
// has a type argument outside its constraint only if `this` is a ref. Returns
// NULL if there is none. An intersection type inside `type` is checked on its
// own.
static ast_t* fails_for_ref_this(ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) == TK_ISECTTYPE)
    return NULL;

  if(((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEALIASREF)) &&
    typeargs_fit(type, false, opt) && !typeargs_fit(type, true, opt))
    return type;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* found = fails_for_ref_this(child, opt);

    if(found != NULL)
      return found;
  }

  return NULL;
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
    const char* kind = (check->rules == RULES_KINDS_BEFORE_VIEW) ?
      forbidden_written_kind(m, opt) : forbidden_kind(m);

    if(kind != NULL)
    {
      ok = isect_error(check, isect, "%s is %s, so it can't be a member of an "
        "intersection type: only traits and interfaces can", m, kind,
        (ast_id(m) == TK_TYPEPARAMREF) ? "combine the types in the "
          "constraint of a type parameter instead" : NULL);
      break;
    }

    // An intersection type is normalized for each capability of `this`, ref in
    // a primitive too. So its members have to be valid with a ref.
    if(!check->skip_typeargs && !viewpoint_this_can_be_ref(opt) &&
      type_contains_thistype(m))
    {
      ast_t* fails = fails_for_ref_this(m, opt);

      if((fails != NULL) && !guard_never_runs(check->at, fails, NULL, opt))
      {
        ok = isect_error(check, isect, "%s can't be in an intersection type: "
          "its type argument is outside its constraint if %s is a ref", fails,
          "this", "in an intersection type, this can be a ref in a primitive "
          "too");
        break;
      }
    }

    if(check->rules != RULES_ALL)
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

static bool walk(isect_check_t* check, ast_t* type, amp_t amp);

static size_t count_in(astlist_t* list, ast_t* ast)
{
  size_t count = 0;

  for(astlist_t* l = list; l != NULL; l = astlist_next(l))
  {
    if(astlist_data(l) == ast)
      count++;
  }

  return count;
}

// Whether `type`, or a definition of an alias or of a lambda type in an alias
// that it names, has an `&` in it. `seen` has the definitions that the search
// has been in.
static bool finds_isect(ast_t* type, astlist_t** seen, pass_opt_t* opt)
{
  ast_t* def = NULL;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_TYPEALIASREF:
      def = (ast_t*)ast_data(type);
      break;

    case TK_NOMINAL:
      def = (ast_t*)ast_data(type);

      if(!is_alias_lambda_type(def, opt))
        def = NULL;

      break;

    default: {}
  }

  if((def != NULL) && (count_in(*seen, def) == 0))
  {
    *seen = astlist_push(*seen, def);

    // The body of the alias, or the method of the interface.
    ast_t* in = (ast_id(def) == TK_TYPE) ? typealias_body(def) :
      ast_childidx(def, 4);

    if((in != NULL) && finds_isect(in, seen, opt))
      return true;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(finds_isect(c, seen, opt))
      return true;
  }

  return false;
}

static size_t count_nodes(ast_t* ast)
{
  size_t count = 1;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    count += count_nodes(child);

  return count;
}

// Whether `type` names a type parameter of a method in a lambda type that the
// walk is in.
static bool names_lambda_typeparam(isect_check_t* check, ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* typeparams = ast_parent((ast_t*)ast_data(type));
    return (typeparams != NULL) &&
      (count_in(check->typeparams, typeparams) > 0);
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(names_lambda_typeparam(check, child))
      return true;
  }

  return false;
}

// Checks the intersection types in the signature of `type`, if that is the
// interface for a lambda type in an alias's body.
static bool walk_alias_lambda(isect_check_t* check, ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);

  if(!is_alias_lambda_type(def, check->opt))
    return true;

  if(count_in(check->without_isect, def) > 0)
    return true;

  // Without an `&` in the signature, there's nothing to check in it, however
  // many different type arguments the alias gets. The type arguments themselves
  // have been checked.
  if(count_in(check->with_isect, def) == 0)
  {
    astlist_t* seen = astlist_push(NULL, def);
    bool found = finds_isect(ast_childidx(def, 4), &seen, check->opt);
    astlist_free(seen);

    if(!found)
    {
      check->without_isect = astlist_push(check->without_isect, def);
      return true;
    }

    check->with_isect = astlist_push(check->with_isect, def);
  }

  AST_GET_CHILDREN(def, def_id, typeparams);
  ast_t* typeargs = ast_childidx(type, 2);

  // A recursive alias can use the lambda type in its own signature. After as
  // many uses as the lambda type has type parameters, each type argument has
  // had the chance to get to every type parameter.
  //
  // With `all_uses`, the walk goes on. Type arguments that aren't larger than
  // the first ones, and don't name a type parameter that the walk made, are
  // finite in number.
  //
  // TODO(#9363): other type arguments can be new ones each time. What only
  // comes up later isn't checked.
  size_t nodes = count_nodes(typeargs);
  size_t outer = count_in(check->lambdas, def);

  if(outer > 0)
  {
    lambda_size_t* first = check->sizes;

    while((first != NULL) && (first->def != def))
      first = first->next;

    pony_assert(first != NULL);
    size_t uses = (ast_id(typeparams) == TK_TYPEPARAMS) ?
      ast_childcount(typeparams) : 0;

    if(outer > uses)
    {
      if((nodes > first->nodes) || names_lambda_typeparam(check, typeargs))
        return true;

      if(!check->all_uses)
      {
        check->stopped = true;
        return true;
      }
    }
  }

  lambda_size_t size = {def, nodes, check->sizes};

  if(outer == 0)
    check->sizes = &size;

  check->lambdas = astlist_push(check->lambdas, def);
  bool ok = true;

  for(ast_t* m = ast_child(ast_childidx(def, 4)); ok && (m != NULL);
    m = ast_sibling(m))
  {
    AST_GET_CHILDREN(m, cap, id, m_typeparams, params, result);
    ast_t* r_typeparams = NULL;

    if(ast_id(m_typeparams) == TK_TYPEPARAMS)
    {
      r_typeparams = typealias_reify_keep_isects(m_typeparams, typeparams,
        typeargs, check->opt);

      if(r_typeparams != NULL)
      {
        // The memos can name these type parameters, so they have to stay.
        check->typeparams = astlist_push(check->typeparams, r_typeparams);

        for(ast_t* p = ast_child(r_typeparams); p != NULL; p = ast_sibling(p))
          ast_setdata(p, p);

        guard_rebind_method_typeparams(r_typeparams, m_typeparams,
          r_typeparams);
        ok = walk(check, r_typeparams, AMP_TYPE);
      }
    }

    ast_t* types[] = {params, result};

    for(size_t i = 0; ok && (i < 2); i++)
    {
      ast_t* reified = typealias_reify_keep_isects(types[i], typeparams,
        typeargs, check->opt);

      if(reified == NULL)
        continue;

      if(r_typeparams != NULL)
        guard_rebind_method_typeparams(reified, m_typeparams, r_typeparams);

      ok = walk(check, reified, AMP_TYPE);
      ast_free_unattached(reified);
    }
  }

  ast_t* ignored;
  check->lambdas = astlist_pop(check->lambdas, &ignored);

  if(outer == 0)
    check->sizes = size.next;

  return ok;
}

// The outermost viewpoint that applies to `ref`, or NULL.
static ast_t* viewpoint_around(ast_t* ref)
{
  ast_t* arrow = NULL;
  ast_t* child = ref;

  for(ast_t* parent = ast_parent(ref); parent != NULL;
    child = parent, parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
      case TK_TUPLETYPE:
        break;

      case TK_ARROW:
        if(child != ast_childidx(parent, 1))
          return arrow;

        arrow = parent;
        break;

      default:
        return arrow;
    }
  }

  return arrow;
}

// Checks a viewpoint whose right side has an alias in it. The flatten pass
// leaves one in a type argument if the alias is recursive. The members of an
// intersection type need the same capability after the viewpoint, and not as
// they are written.
static bool walk_viewed_alias(isect_check_t* check, ast_t* arrow, amp_t amp)
{
  const void* ignored;
  alias_memo_t* walked = check->walked[check->rules][amp];

  if(alias_memo_get(walked, arrow, &ignored))
    return true;

  alias_memo_put(walked, arrow, NULL);
  AST_GET_CHILDREN(arrow, left, right);

  if(!check->written && !walk(check, left, AMP_TYPE))
    return false;

  // This also checks everything inside nominal types.
  isect_rules_t rules = check->rules;

  if(rules == RULES_ALL)
    check->rules = RULES_KINDS_BEFORE_VIEW;

  bool ok = walk(check, right, amp);
  check->rules = rules;

  if(!ok || (rules != RULES_ALL) ||
    (check->defer_alias_params && typealias_param_in(arrow)))
    return ok;

  ast_t* viewed = typealias_view_keep_isects(arrow, check->opt);

  if(viewed == NULL)
    return true;

  // What can't be reduced yet is checked once its type parameters have types.
  if(ast_id(viewed) != TK_ARROW)
  {
    bool skip_typeargs = check->skip_typeargs;
    check->skip_typeargs = true;
    ok = walk(check, viewed, amp);
    check->skip_typeargs = skip_typeargs;
  }

  ast_free_unattached(viewed);
  return ok;
}

// Checks each intersection type in `type`, which comes from expanding an alias.
static bool walk(isect_check_t* check, ast_t* type, amp_t amp)
{
  if((check->lambdas != NULL) && (++check->steps > ISECT_WALK_MAX))
  {
    check->too_complex = true;
    return false;
  }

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
      break;

    case TK_ARROW:
      if((alias_outside_nominal(type) != NULL) &&
        (viewpoint_can_reduce_arrow(type) ||
          (check->defer_alias_params && typealias_param_in(type))))
        return walk_viewed_alias(check, type, amp);
      break;

    case TK_TYPEPARAM:
    {
      // Only the signature of a lambda type has one of these.
      AST_GET_CHILDREN(type, id, constraint, default_typearg);
      return walk(check, constraint, AMP_CONSTRAINT) &&
        walk(check, default_typearg, AMP_TYPE);
    }

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      alias_memo_t* walked = check->walked[check->rules][amp];

      if(alias_memo_get(walked, type, &ignored))
        return true;

      alias_memo_put(walked, type, NULL);
      ast_t* unfolded = typealias_unfold_keep_isects(type);

      if(unfolded == NULL)
        return true;

      bool written = check->written;
      check->written = false;
      bool ok = walk(check, unfolded, amp);
      check->written = written;
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      if(check->skip_typeargs || check->written)
        return true;

      // A viewpoint doesn't change the capabilities inside a nominal type.
      if(check->rules != RULES_ALL)
      {
        isect_rules_t rules = check->rules;
        check->rules = RULES_ALL;
        bool ok = walk(check, type, AMP_TYPE);
        check->rules = rules;
        return ok;
      }

      amp = AMP_TYPE;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!walk(check, child, amp))
      return false;
  }

  // The type arguments go first. walk_alias_lambda skips a lambda type that is
  // nested in itself too many times, and `walked` would then also skip the same
  // type as a type argument.
  return (ast_id(type) != TK_NOMINAL) || walk_alias_lambda(check, type);
}

static bool walk_once(isect_check_t* check, ast_t* type, amp_t amp)
{
  for(int i = 0; i < AMP_MEANINGS; i++)
  {
    for(int j = 0; j < RULES_COUNT; j++)
      check->walked[j][i] = alias_memo_create();
  }

  bool ok = walk(check, type, amp);

  for(int i = 0; i < AMP_MEANINGS; i++)
  {
    for(int j = 0; j < RULES_COUNT; j++)
      alias_memo_free(check->walked[j][i]);
  }

  return ok;
}

static bool walk_with_memos(isect_check_t* check, ast_t* type, amp_t amp)
{
  bool ok = walk_once(check, type, amp);

  if(check->too_complex)
  {
    if(check->at != NULL)
    {
      ast_error(check->opt->check.errors, check->at,
        "type alias expansion is too complex to check its intersection types");
    } else {
      // It isn't known to be invalid.
      ok = true;
    }
  } else if(ok && check->stopped) {
    // This can be too much to check for a valid type, so that isn't an error
    // here. A walk that goes further can also miss a type that the first one
    // checks, because it reaches a type sooner on a path that stops after it.
    check->all_uses = true;
    check->steps = 0;
    ok = walk_once(check, type, amp) || check->too_complex;
  }

  while(check->typeparams != NULL)
  {
    ast_t* typeparams;
    check->typeparams = astlist_pop(check->typeparams, &typeparams);
    ast_free_unattached(typeparams);
  }

  astlist_free(check->with_isect);
  astlist_free(check->without_isect);
  return ok;
}

static bool walk_all(pass_opt_t* opt, ast_t* type, ast_t* at, amp_t amp)
{
  isect_check_t check = new_check(opt, at);
  return walk_with_memos(&check, type, amp);
}

bool isect_types_valid(ast_t* type, pass_opt_t* opt)
{
  return walk_all(opt, type, NULL, AMP_TYPE);
}

bool isect_types_valid_outside_typeargs(ast_t* type, pass_opt_t* opt)
{
  isect_check_t check = new_check(opt, NULL);
  check.skip_typeargs = true;
  return walk_with_memos(&check, type, AMP_TYPE);
}

bool check_viewed_alias_isects(pass_opt_t* opt, ast_t* ref,
  bool in_alias_constraint)
{
  pony_assert(ast_id(ref) == TK_TYPEALIASREF);
  isect_check_t check = new_check(opt, ref);
  check.rules = RULES_KINDS;
  check.defer_alias_params = !in_alias_constraint;
  return walk_with_memos(&check, ref, AMP_TYPE);
}

bool check_provided_lambda_isects(pass_opt_t* opt, ast_t* type)
{
  pony_assert(ast_id(ast_parent(type)) == TK_PROVIDES);
  ast_t* provider = ast_parent(ast_parent(type));

  // The body of an alias is in a TK_PROVIDES too.
  if((ast_id(provider) == TK_TYPE) ||
    !is_alias_lambda_type((ast_t*)ast_data(type), opt))
    return true;

  isect_check_t check = new_check(opt, provider);
  return walk_with_memos(&check, type, AMP_CONSTRAINT);
}

bool check_isect_types(pass_opt_t* opt, ast_t* ast)
{
  if(is_addressof_type(opt->check.frame->type, opt) ||
    is_alias_lambda_type(opt->check.frame->type, opt))
    return true;

  pony_assert((ast_id(ast) == TK_ISECTTYPE) ||
    (ast_id(ast) == TK_TYPEALIASREF));
  amp_t amp;

  if(!amp_at(ast, &amp))
    return true;

  // One check of a viewpoint covers all aliases in it, and each written `&`
  // that isn't inside a nominal type.
  ast_t* arrow = viewpoint_around(ast);

  if((arrow != NULL) && viewpoint_can_reduce_arrow(arrow))
  {
    ast_t* first = alias_outside_nominal(arrow);

    if(first != NULL)
    {
      if((ast != first) || !amp_at(arrow, &amp))
        return true;

      isect_check_t check = new_check(opt, ast);
      check.written = true;
      return walk_with_memos(&check, arrow, amp);
    }
  }

  if(ast_id(ast) == TK_TYPEALIASREF)
    return walk_all(opt, ast, ast, amp);

  // The types inside a written intersection are in the tree, so they are
  // checked on their own.
  isect_check_t check = new_check(opt, ast);
  return (amp != AMP_TYPE) || check_isect(&check, ast);
}
