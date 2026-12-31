#include "implements.h"
#include "assemble.h"
#include "guard.h"
#include "reify.h"
#include "subtype.h"
#include "viewpoint.h"
#include "../pkg/program.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// Beyond any of these limits, the answer can be false for a type that
// implements the interface.

// Type parameters of both types together.
#define MAX_TYPEPARAMS 8
// Types from the signatures to try for one type parameter.
#define MAX_BOUNDS 6
// Combinations of those to try.
#define MAX_TRIALS 64
// Levels of a type in a signature.
#define MAX_DEPTH 8
// Levels of nested interfaces to compare, with the outermost one.
#define MAX_NESTED 3
// Pairs of methods to compare.
#define MAX_METHODS 500
// Work of the subtype checks (subtype_limit_work).
#define WORK_LIMIT 200000

// Type arguments to try for one type parameter.
typedef struct bounds_t
{
  // For the interface: those from the signatures, then at most two from
  // add_fallbacks. For the other type: the type parameter itself, then those
  // from the signatures.
  ast_t* types[MAX_BOUNDS + 2];
  size_t count;
} bounds_t;

typedef struct solver_t
{
  // The type parameters of the interface and of the other type.
  ast_t* typeparams;
  ast_t* sub_typeparams;

  // For the interface's type parameters, and then for those of the other type.
  bounds_t bounds[MAX_TYPEPARAMS];
  size_t super_count;
  size_t count;

  // The definitions that collect_methods is comparing, from the outermost in.
  ast_t* open_super[MAX_NESTED];
  ast_t* open_sub[MAX_NESTED];
  size_t open_count;

  // How many pairs of methods collect_methods has compared.
  size_t methods;

  // Whether the type doesn't have all of the interface's methods.
  bool lacks_method;
  pass_opt_t* opt;
} solver_t;

struct implements_t
{
  pass_opt_t opt;

  // The table that pass_opt_init made. `opt` has the program's table instead.
  strtable_t* own_strtab;
};

// Makes `type` what a variable holds: `T` for a result of type `T^`.
static void drop_ephemeral(ast_t* type)
{
  ast_t* ephemeral = NULL;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      ephemeral = ast_childidx(type, 4);
      break;

    case TK_TYPEPARAMREF:
      ephemeral = ast_childidx(type, 2);
      break;

    case TK_TYPEALIASREF:
      ephemeral = ast_childidx(type, 3);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        drop_ephemeral(c);
      break;

    case TK_ARROW:
      drop_ephemeral(viewpoint_right_end(type));
      break;

    default: {}
  }

  if((ephemeral != NULL) && (ast_id(ephemeral) == TK_EPHEMERAL))
    ast_setid(ephemeral, TK_NONE);
}

static void replace_this_with_box(ast_t* type)
{
  if(ast_id(type) == TK_THISTYPE)
  {
    ast_setid(type, TK_BOX);
    return;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    replace_this_with_box(c);
}

static void add_type(solver_t* s, size_t index, ast_t* type)
{
  bounds_t* b = &s->bounds[index];

  ast_t* copy = ast_dup(type);
  drop_ephemeral(copy);

  for(size_t i = 0; i < b->count; i++)
  {
    if(is_eqtype(b->types[i], copy, NULL, s->opt))
    {
      ast_free_unattached(copy);
      return;
    }
  }

  b->types[b->count++] = copy;
}

static void add_bound(solver_t* s, size_t index, ast_t* type)
{
  if(s->bounds[index].count < MAX_BOUNDS)
    add_type(s, index, type);
}

static bool typeparam_index(ast_t* typeparams, ast_t* def, size_t* index)
{
  *index = 0;

  for(ast_t* p = ast_child(typeparams); p != NULL; p = ast_sibling(p))
  {
    if(p == def)
      return true;

    (*index)++;
  }

  return false;
}

static bool names_typeparam(ast_t* type, ast_t* typeparams)
{
  size_t index;

  if((ast_id(type) == TK_TYPEPARAMREF) &&
    typeparam_index(typeparams, (ast_t*)ast_data(type), &index))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(names_typeparam(c, typeparams))
      return true;
  }

  return false;
}

static void collect_methods(solver_t* s, ast_t* super_type, ast_t* sub_type,
  int depth);

// Compares two parts in the same place in both signatures. Where one is a type
// parameter of the interface or the other type, adds the other as a bound.
static void collect(solver_t* s, ast_t* super_part, ast_t* sub_part, int depth)
{
  subtype_count_limited(NULL);

  if((depth > MAX_DEPTH) || subtype_work_spent() ||
    (ast_id(super_part) == TK_NONE) || (ast_id(sub_part) == TK_NONE))
    return;

  bool viewed = ast_id(super_part) == TK_ARROW;
  super_part = viewpoint_right_end(super_part);
  ast_t* sub_right = viewpoint_right_end(sub_part);

  if(ast_id(sub_right) == TK_TYPEPARAMREF)
  {
    size_t index;

    if(typeparam_index(s->sub_typeparams, (ast_t*)ast_data(sub_right),
      &index))
    {
      ast_t* bound = super_part;

      // A `C[X]` with an X in the place of an `A: U8` can only match as C[U8].
      if((ast_id(bound) == TK_TYPEPARAMREF) && (ast_data(bound) != NULL))
      {
        ast_t* constraint = ast_childidx((ast_t*)ast_data(bound), 1);

        if(ast_id(constraint) != TK_NONE)
          bound = constraint;
      }

      if(!names_typeparam(bound, s->typeparams))
        add_bound(s, s->super_count + index, bound);
    }
  }

  if(ast_id(super_part) == TK_TYPEPARAMREF)
  {
    size_t index;

    if(typeparam_index(s->typeparams, (ast_t*)ast_data(super_part), &index))
    {
      // For `this->A` and `this->X`, A can be `X`. For `this->A` and `val->X`,
      // A can be `val->X`. A plain `A` can only be the whole type.
      if(viewed)
        add_bound(s, index, sub_right);

      add_bound(s, index, sub_part);

      // `this->X` fits a plain `A` for each capability of `this` only if `A` is
      // `box->X` or wider.
      if(type_contains_thistype(sub_part))
      {
        ast_t* boxed = ast_dup(sub_part);
        replace_this_with_box(boxed);
        add_bound(s, index, boxed);
        ast_free_unattached(boxed);
      }
    }

    return;
  }

  ast_t* super_open = viewpoint_or_alias_open(super_part, s->opt);
  ast_t* sub_open = viewpoint_or_alias_open(sub_part, s->opt);

  if(super_open != NULL)
    super_part = super_open;

  if(sub_open != NULL)
    sub_part = sub_open;

  // An alias such as `type Id[T] is T` can be for a type parameter.
  if(((super_open != NULL) || (sub_open != NULL)) &&
    ((ast_id(viewpoint_right_end(super_part)) == TK_TYPEPARAMREF) ||
    (ast_id(viewpoint_right_end(sub_part)) == TK_TYPEPARAMREF)))
  {
    collect(s, super_part, sub_part, depth + 1);
    ast_free_unattached(super_open);
    ast_free_unattached(sub_open);
    return;
  }

  sub_part = viewpoint_right_end(sub_part);
  token_id super_id = ast_id(super_part);
  token_id sub_id = ast_id(sub_part);

  if((super_id == TK_UNIONTYPE) || (super_id == TK_ISECTTYPE))
  {
    // Leaves out the members of the other type that equal a member that isn't a
    // type parameter. The rest are bounds for the type parameters.
    ast_t* rest = NULL;
    bool many = (sub_id == TK_UNIONTYPE) || (sub_id == TK_ISECTTYPE);
    ast_t* m = many ? ast_child(sub_part) : sub_part;

    while((m != NULL) && !subtype_work_spent())
    {
      bool taken = false;

      for(ast_t* c = ast_child(super_part); c != NULL; c = ast_sibling(c))
      {
        if((ast_id(viewpoint_right_end(c)) != TK_TYPEPARAMREF) &&
          is_eqtype(c, m, NULL, s->opt))
          taken = true;
      }

      if(!taken)
        rest = (rest == NULL) ? ast_dup(m) :
          type_union_owned(s->opt, rest, ast_dup(m));

      m = many ? ast_sibling(m) : NULL;
    }

    if(rest != NULL)
    {
      for(ast_t* c = ast_child(super_part); c != NULL; c = ast_sibling(c))
        collect(s, c, rest, depth + 1);

      ast_free_unattached(rest);
    }
  } else if((sub_id == TK_UNIONTYPE) || (sub_id == TK_ISECTTYPE)) {
    // One member can be enough, as for a parameter that accepts more types.
    for(ast_t* m = ast_child(sub_part); m != NULL; m = ast_sibling(m))
      collect(s, super_part, m, depth + 1);
  } else if((super_id == TK_TUPLETYPE) && (sub_id == TK_TUPLETYPE)) {
    ast_t* b = ast_child(sub_part);

    for(ast_t* a = ast_child(super_part); (a != NULL) && (b != NULL);
      a = ast_sibling(a))
    {
      collect(s, a, b, depth + 1);
      b = ast_sibling(b);
    }
  } else if((super_id == TK_NOMINAL) && (sub_id == TK_NOMINAL)) {
    if(ast_data(super_part) == ast_data(sub_part))
    {
      ast_t* b = ast_child(ast_childidx(sub_part, 2));

      for(ast_t* a = ast_child(ast_childidx(super_part, 2));
        (a != NULL) && (b != NULL); a = ast_sibling(a))
      {
        collect(s, a, b, depth + 1);
        b = ast_sibling(b);
      }
    } else if((ast_id(ast_childidx(super_part, 2)) != TK_NONE) ||
      (ast_id(ast_childidx(sub_part, 2)) != TK_NONE)) {
      collect_methods(s, super_part, sub_part, depth + 1);
    }
  }

  ast_free_unattached(super_open);
  ast_free_unattached(sub_open);
}

static void collect_method(solver_t* s, ast_t* super_type, ast_t* super_method,
  ast_t* sub_type, ast_t* sub_method, int depth)
{
  if((s->methods++ >= MAX_METHODS) || subtype_work_spent())
    return;

  ast_t* a = reify_method_def(super_method,
    ast_childidx((ast_t*)ast_data(super_type), 1), ast_childidx(super_type, 2),
    s->opt);
  ast_t* b = reify_method_def(sub_method,
    ast_childidx((ast_t*)ast_data(sub_type), 1), ast_childidx(sub_type, 2),
    s->opt);

  subtype_count_limited(a);
  subtype_count_limited(b);
  collect(s, ast_childidx(a, 4), ast_childidx(b, 4), depth);

  ast_t* q = ast_child(ast_childidx(b, 3));

  for(ast_t* p = ast_child(ast_childidx(a, 3)); (p != NULL) && (q != NULL);
    p = ast_sibling(p))
  {
    collect(s, ast_childidx(p, 1), ast_childidx(q, 1), depth);
    q = ast_sibling(q);
  }

  ast_free_unattached(a);
  ast_free_unattached(b);
}

static bool is_method(ast_t* ast)
{
  return (ast_id(ast) == TK_FUN) || (ast_id(ast) == TK_BE) ||
    (ast_id(ast) == TK_NEW);
}

static void collect_methods(solver_t* s, ast_t* super_type, ast_t* sub_type,
  int depth)
{
  ast_t* super_def = (ast_t*)ast_data(super_type);
  ast_t* sub_def = (ast_t*)ast_data(sub_type);

  if(s->open_count == MAX_NESTED)
    return;

  for(size_t i = 0; i < s->open_count; i++)
  {
    if((s->open_super[i] == super_def) && (s->open_sub[i] == sub_def))
      return;
  }

  s->open_super[s->open_count] = super_def;
  s->open_sub[s->open_count++] = sub_def;

  for(ast_t* member = ast_child(ast_childidx(super_def, 4)); member != NULL;
    member = ast_sibling(member))
  {
    // The versions of a specialized method are in a group.
    bool grouped = ast_id(member) == TK_METHODGROUP;
    ast_t* m = grouped ? ast_child(member) : member;

    if(!is_method(m))
      continue;

    ast_t* found = ast_get_own(sub_def, ast_name(ast_childidx(m, 1)));

    if(found == NULL)
    {
      s->lacks_method = s->lacks_method || (s->open_count == 1);
      continue;
    }

    bool found_grouped = ast_id(found) == TK_METHODGROUP;

    for(; m != NULL; m = grouped ? ast_sibling(m) : NULL)
    {
      for(ast_t* o = found_grouped ? ast_child(found) : found; o != NULL;
        o = found_grouped ? ast_sibling(o) : NULL)
      {
        if(is_method(o))
          collect_method(s, super_type, m, sub_type, o, depth);
      }
    }
  }

  s->open_count--;
}

static ast_t* chosen(solver_t* s, ast_t* typeparams, size_t first,
  size_t* choice)
{
  ast_t* typeargs = ast_from(typeparams, TK_TYPEARGS);
  size_t count = ast_childcount(typeparams);

  for(size_t i = first; i < (first + count); i++)
    ast_append(typeargs, ast_dup(s->bounds[i].types[choice[i]]));

  return typeargs;
}

static bool typeargs_fit(ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt)
{
  // check_constraints accepts any type parameter as a type argument of an
  // object literal's class. typeargs_fault checks those too.
  return (typeargs_fault(typeparams, typeargs, opt) == TYPEARG_OK) &&
    check_constraints(typeargs, typeparams, typeargs, false, opt);
}

static bool try_typeargs(solver_t* s, ast_t* super_type, ast_t* sub_type,
  size_t* choice)
{
  bool ok = true;
  ast_t* sub = sub_type;
  ast_t* sub_args = NULL;

  if(s->count > s->super_count)
  {
    sub_args = chosen(s, s->sub_typeparams, s->super_count, choice);
    ok = typeargs_fit(s->sub_typeparams, sub_args, s->opt);

    if(ok)
      sub = reify(sub_type, s->sub_typeparams, sub_args, s->opt, true);
  }

  ast_t* super = super_type;

  if(ok && (s->super_count > 0))
  {
    ast_t* args = chosen(s, s->typeparams, 0, choice);

    // A bound can name type parameters of the other type.
    if(sub_args != NULL)
      args = reify(args, s->sub_typeparams, sub_args, s->opt, false);

    // A constraint can name the interface's other parameters.
    if(names_typeparam(args, s->typeparams))
    {
      ast_t* resolved = reify(args, s->typeparams, args, s->opt, true);
      ast_free_unattached(args);
      args = resolved;
    }

    ok = typeargs_fit(s->typeparams, args, s->opt);

    if(ok)
      super = reify(super_type, s->typeparams, args, s->opt, true);

    ast_free_unattached(args);
  }

  ok = ok && is_subtype(sub, super, NULL, s->opt);

  if(sub != sub_type)
    ast_free_unattached(sub);

  if(super != super_type)
    ast_free_unattached(super);

  ast_free_unattached(sub_args);
  return ok;
}

static bool names_def(ast_t* type, ast_t* def)
{
  if((ast_id(type) == TK_TYPEPARAMREF) && ((ast_t*)ast_data(type) == def))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(names_def(c, def))
      return true;
  }

  return false;
}

// Adds the types to try for the interface's type parameter `p` if none from
// the signatures works. `self` refers to `p`.
static void add_fallbacks(solver_t* s, ast_t* p, ast_t* self, size_t index)
{
  bounds_t* b = &s->bounds[index];
  bool unbound = b->count == 0;

  if(b->count > 1)
  {
    ast_t* all = ast_dup(b->types[0]);

    for(size_t i = 1; i < b->count; i++)
      all = type_union_owned(s->opt, all, ast_dup(b->types[i]));

    add_type(s, index, all);
    ast_free_unattached(all);
  }

  ast_t* constraint = ast_childidx(p, 1);

  // A result of `String iso^` fits an `A: String val`, but not as an A of
  // `String iso`.
  if((ast_id(constraint) != TK_NONE) && !names_def(constraint, p))
    add_type(s, index, constraint);

  // Nothing in the signatures depends on `p`, or this didn't find what does.
  // This is after the constraint because add_type leaves out equal types, and
  // `p` equals a constraint such as `Array[A] val`. try_typeargs can replace
  // the A only in the constraint.
  if(unbound)
    add_type(s, index, self);
}

static bool solve(solver_t* s, ast_t* super_type, ast_t* sub_type)
{
  // The type arguments of `sub_type` are its definition's own type parameters.
  // With those, a `C[X]` with `fun value(): X` matches an `I[A]` with
  // `fun value(): A`, for an A of `X`.
  for(size_t i = s->super_count; i < s->count; i++)
    s->bounds[i].types[s->bounds[i].count++] =
      ast_dup(ast_childidx(ast_childidx(sub_type, 2), i - s->super_count));

  // Without type parameters, there is nothing to look for in the signatures.
  if(s->count > 0)
    collect_methods(s, super_type, sub_type, 0);

  if(s->lacks_method)
    return false;

  ast_t* self = ast_child(ast_childidx(super_type, 2));
  ast_t* p = ast_child(s->typeparams);

  for(size_t i = 0; i < s->super_count; i++)
  {
    add_fallbacks(s, p, self, i);
    p = ast_sibling(p);
    self = ast_sibling(self);
  }

  size_t choice[MAX_TYPEPARAMS] = {0};

  for(int trial = 0; (trial < MAX_TRIALS) && !subtype_work_spent(); trial++)
  {
    if(try_typeargs(s, super_type, sub_type, choice))
      return true;

    size_t k = 0;

    while((k < s->count) && (++choice[k] == s->bounds[k].count))
      choice[k++] = 0;

    if(k == s->count)
      break;
  }

  return false;
}

static size_t typeparam_count(ast_t* typeparams)
{
  return (ast_id(typeparams) == TK_NONE) ? 0 : ast_childcount(typeparams);
}

// entity_provides_def gives false for a struct.
static bool names_in_is_clause(ast_t* sub_def, ast_t* super_def)
{
  for(ast_t* p = ast_child(ast_childidx(sub_def, 3)); p != NULL;
    p = ast_sibling(p))
  {
    if((ast_id(p) == TK_NOMINAL) && (ast_data(p) != NULL) &&
      entity_provides_def((ast_t*)ast_data(p), super_def))
      return true;
  }

  return false;
}

bool implements_some_instance(ast_t* sub_def, ast_t* super_def,
  pass_opt_t* opt)
{
  pony_assert((ast_id(super_def) == TK_INTERFACE) ||
    (ast_id(super_def) == TK_TRAIT));

  if((sub_def == super_def) || names_in_is_clause(sub_def, super_def))
    return true;

  if((ast_id(super_def) == TK_TRAIT) || (ast_id(sub_def) == TK_STRUCT))
    return false;

  pass_opt_t* prev = pass_active_opt_push(opt);
  ast_t* sub_type = type_for_class(opt, sub_def, sub_def, TK_REF, TK_NONE,
    true);
  ast_t* super_type = type_for_class(opt, super_def, super_def, TK_REF,
    TK_NONE, true);
  bool ok = false;

  if(!defs_rule_out_subtype(sub_type, super_type))
  {
    subtype_work_limit_t outer = subtype_limit_work(WORK_LIMIT);
    solver_t s;
    memset(&s, 0, sizeof(s));
    s.typeparams = ast_childidx(super_def, 1);
    s.sub_typeparams = ast_childidx(sub_def, 1);
    s.super_count = typeparam_count(s.typeparams);
    s.count = s.super_count + typeparam_count(s.sub_typeparams);
    s.opt = opt;

    if(s.count <= MAX_TYPEPARAMS)
      ok = solve(&s, super_type, sub_type);

    for(size_t i = 0; (i < s.count) && (i < MAX_TYPEPARAMS); i++)
    {
      for(size_t j = 0; j < s.bounds[i].count; j++)
        ast_free_unattached(s.bounds[i].types[j]);
    }

    if(subtype_unlimit_work(outer))
      ok = false;
  }

  ast_free_unattached(sub_type);
  ast_free_unattached(super_type);
  pass_active_opt_pop(prev);
  return ok;
}

implements_t* implements_begin(ast_t* program, strtable_t* strtab)
{
  pass_id program_pass = program_last_pass_done(program);
  pony_assert(program_pass >= PASS_TRAITS);

  implements_t* checks = POOL_ALLOC(implements_t);
  pass_opt_init(&checks->opt);
  checks->opt.program_pass = program_pass;
  checks->own_strtab = checks->opt.strtab;
  checks->opt.strtab = strtab;
  return checks;
}

void implements_end(implements_t* checks)
{
  // pass_opt_done frees the table.
  checks->opt.strtab = checks->own_strtab;
  pass_opt_done(&checks->opt);
  POOL_FREE(implements_t, checks);
}

bool implements_check(implements_t* checks, ast_t* sub_def, ast_t* super_def)
{
  return implements_some_instance(sub_def, super_def, &checks->opt);
}
