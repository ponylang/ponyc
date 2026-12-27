#include "assemble.h"
#include "alias.h"
#include "isect.h"
#include "typealias.h"
#include "guard.h"
#include "overlap.h"
#include "subtype.h"
#include "cap.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../ast/printbuf.h"
#include "../expr/literal.h"
#include "../pass/names.h"
#include "typeparam.h"
#include "../pass/flatten.h"
#include "../pass/expr.h"
#include "../pkg/package.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdlib.h>
#include <string.h>

static bool names_tuple(ast_t* type)
{
  if(ast_id(type) != TK_TYPEALIASREF)
    return ast_id(type) == TK_TUPLETYPE;

  ast_t* unfolded = typealias_unfold(type);
  bool tuple = (unfolded != NULL) && (ast_id(unfolded) == TK_TUPLETYPE);
  ast_free_unattached(unfolded);
  return tuple;
}

// Whether `t` drops `member` for `other`, neither of which is itself a `t`.
// With `narrower`, `member` is already known to be a subtype of `other`, or in
// an intersection, `other` to be a subtype of `member`.
static bool drops_one_member(token_id t, ast_t* member, ast_t* other,
  bool narrower, pass_opt_t* opt)
{
  if(type_same_tree(member, other))
    return true;

  // A union drops the narrower type, and an intersection drops the wider one.
  bool is_union = t == TK_UNIONTYPE;
  ast_t* sub = is_union ? member : other;
  ast_t* super = is_union ? other : member;

  if(!narrower && !is_subtype_exact_dontcare(sub, super, opt))
    return false;

  if(!is_subtype_exact_dontcare(super, sub, opt) ||
    guard_equivalent_types_merge(sub, super, opt))
    return true;

  // Don't keep two tuples that are subtypes of each other. Code can't use an
  // element of a union, so `f()._2` would be an error if both stayed.
  // type_union, type_isect and type_join replace the one that stays with a
  // tuple joined from both, if there is one.
  return names_tuple(member) && names_tuple(other);
}

bool typeexpr_drops_member(token_id t, ast_t* member, ast_t* other,
  pass_opt_t* opt)
{
  pony_assert((t == TK_UNIONTYPE) || (t == TK_ISECTTYPE));

  // If every member is dropped, then the whole type is a subtype of `other`, or
  // a supertype in an intersection. So the members of a type that fails this
  // check don't have to be collected.
  bool is_union = t == TK_UNIONTYPE;

  if(!is_subtype_exact_dontcare(is_union ? member : other,
    is_union ? other : member, opt))
    return false;

  astlist_t* members = NULL;
  astlist_t* others = NULL;
  astlist_t* owned = NULL;
  guard_typeexpr_members(member, t, &members, &owned);
  guard_typeexpr_members(other, t, &others, &owned);
  bool drops = true;

  for(astlist_t* m = members; drops && (m != NULL); m = astlist_next(m))
  {
    drops = false;

    for(astlist_t* o = others; !drops && (o != NULL); o = astlist_next(o))
    {
      bool whole = (astlist_data(m) == member) && (astlist_data(o) == other);
      drops = drops_one_member(t, astlist_data(m), astlist_data(o), whole, opt);
    }
  }

  astlist_free(members);
  astlist_free(others);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  return drops;
}

bool types_can_combine(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(!is_eqtype(a, b, NULL, opt))
    return false;

  return guard_equivalent_types_merge(a, b, opt) ||
    ((type_union_member(a, opt) == UNION_MEMBER_OK) &&
    (type_union_member(b, opt) == UNION_MEMBER_OK));
}

bool types_are_equivalent(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return is_subtype_exact_dontcare(a, b, opt) &&
    is_subtype_exact_dontcare(b, a, opt);
}

// The state of a type_join.
typedef struct join_t
{
  // The types are those of parameters.
  bool is_param;

  // No type joins two parts of the types.
  bool conflict;
} join_t;

// type_join for two tuples with as many elements: a tuple with the union or the
// intersection of each two elements. For a union, the tuples have to be
// equivalent. Code can't use an element of a union of tuples.
static ast_t* join_tuples(pass_opt_t* opt, token_id t, bool is_param, ast_t* a,
  ast_t* b)
{
  ast_t* tuple = ast_from(a, TK_TUPLETYPE);
  ast_t* b_elem = ast_child(b);

  for(ast_t* elem = ast_child(a); elem != NULL; elem = ast_sibling(elem))
  {
    ast_t* joined = type_join(opt, t, is_param, elem, b_elem);

    if(joined == NULL)
    {
      ast_free_unattached(tuple);
      return NULL;
    }

    ast_append(tuple, joined);
    b_elem = ast_sibling(b_elem);
  }

  return tuple;
}

// The tuple that `t` has for `a` and `b`, two equivalent tuples of which
// typeexpr_drops_member keeps only one although they aren't the same. NULL if
// they are something else. Also NULL if there is no such tuple, and then this
// sets join->conflict, if `join` isn't NULL.
static ast_t* join_equivalent_tuples(pass_opt_t* opt, token_id t, ast_t* a,
  ast_t* b, join_t* join)
{
  if((ast_id(a) != TK_TUPLETYPE) || (ast_id(b) != TK_TUPLETYPE) ||
    (ast_childcount(a) != ast_childcount(b)) || type_same_tree(a, b) ||
    !types_are_equivalent(a, b, opt) || guard_equivalent_types_merge(a, b, opt))
    return NULL;

  ast_t* joined = join_tuples(opt, t, (join != NULL) && join->is_param, a, b);

  if((joined == NULL) && (join != NULL))
    join->conflict = true;

  return joined;
}

// Whether `type` is a tuple, or a union or an intersection with one as a
// member, also through aliases.
static bool has_tuple(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool found = (unfolded != NULL) && has_tuple(unfolded);
      ast_free_unattached(unfolded);
      return found;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_tuple(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static void append_one_to_union(pass_opt_t* opt, ast_t* ast, ast_t* append,
  join_t* join)
{
  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    if(typeexpr_drops_member(TK_UNIONTYPE, append, child, opt))
    {
      ast_t* joined = join_equivalent_tuples(opt, TK_UNIONTYPE, child, append,
        join);

      if(joined != NULL)
        ast_replace(&child, joined);

      return;
    } else if(typeexpr_drops_member(TK_UNIONTYPE, child, append, opt)) {
      ast_remove(child);
    }

    child = next;
  }

  // Always dup `append`: see type_typeexpr's input-preservation invariant.
  ast_append(ast, ast_dup(append));
}

static void append_one_to_isect(pass_opt_t* opt, ast_t* ast, ast_t* append,
  join_t* join)
{
  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    if(typeexpr_drops_member(TK_ISECTTYPE, append, child, opt))
    {
      ast_t* joined = join_equivalent_tuples(opt, TK_ISECTTYPE, child, append,
        join);

      if(joined != NULL)
        ast_replace(&child, joined);

      return;
    } else if(typeexpr_drops_member(TK_ISECTTYPE, child, append, opt)) {
      ast_remove(child);
    }

    child = next;
  }

  // Always dup `append`: see type_typeexpr's input-preservation invariant.
  ast_append(ast, ast_dup(append));
}

// Adds `append` to `ast`, a union or an intersection. If `join` isn't NULL,
// this is for type_join: a member goes if another one is more specific (see
// guard_type_is_more_specific). join->conflict is set when `append` has a tuple
// that is equivalent to one in `ast` and can't be joined with it. The one in
// `ast` stays then.
static void append_one_to_typeexpr(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union, join_t* join)
{
  if(join != NULL)
  {
    ast_t* child = ast_child(ast);

    while(child != NULL)
    {
      if(guard_type_is_more_specific(child, append, opt))
        return;

      ast_t* next = ast_sibling(child);

      if(guard_type_is_more_specific(append, child, opt))
        ast_remove(child);

      child = next;
    }
  }

  if(is_union)
    append_one_to_union(opt, ast, append, join);
  else
    append_one_to_isect(opt, ast, append, join);
}

static void append_to_typeexpr(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union, join_t* join)
{
  // An alias stays, unless its type has a tuple, because that tuple can be
  // equivalent to one in `ast`.
  if((ast_id(append) == TK_TYPEALIASREF) && has_tuple(append))
  {
    ast_t* unfolded = typealias_unfold(append);
    append_to_typeexpr(opt, ast, unfolded, is_union, join);
    ast_free_unattached(unfolded);
    return;
  }

  if(ast_id(ast) == ast_id(append))
  {
    // Add each element of the typeexpr to the new typeexpr.
    ast_t* child = ast_child(append);

    while(child != NULL)
    {
      append_to_typeexpr(opt, ast, child, is_union, join);
      child = ast_sibling(child);
    }
  } else {
    append_one_to_typeexpr(opt, ast, append, is_union, join);
  }
}

// Combine two type expressions into a single tree.
//
// Input-preservation invariant: this function never mutates or frees
// its inputs (`l_type`, `r_type`). Callers retain full ownership and can
// free orphan inputs afterwards with `ast_free_unattached`. The
// invariant is enforced by `append_one_to_union` and
// `append_one_to_isect`, which always dup `append` before handing it to
// `ast_append`; without that dup, `ast_append` would reparent an orphan
// input directly into the freshly-built root, consuming it. The single-
// element collapse path below frees its locally-built `type` and its
// dup'd children only — no input is reachable from that free.
//
// The return value is one of: `l_type` or `r_type` unchanged (from an
// early-return branch below), a freshly-built union/isect tree whose
// children are dup'd copies of the input children or tuples joined from
// them, or — when a single-element collapse fires — one such child.
// In all three cases the returned tree is independent of the inputs'
// root nodes, so callers that need to reclaim orphan inputs can
// compare the return value against each input and call
// `ast_free_unattached` on any mismatch.
static ast_t* type_typeexpr(pass_opt_t* opt, token_id t, ast_t* l_type,
  ast_t* r_type)
{
  bool is_union = t == TK_UNIONTYPE;

  if(l_type == NULL)
    return r_type;

  if(r_type == NULL)
    return l_type;

  // Two equivalent tuples can become a third one.
  if(!has_tuple(l_type) || !has_tuple(r_type) ||
    type_same_tree(l_type, r_type))
  {
    if(typeexpr_drops_member(t, l_type, r_type, opt))
      return r_type;

    if(typeexpr_drops_member(t, r_type, l_type, opt))
      return l_type;
  }

  ast_t* type = ast_from(l_type, t);
  append_to_typeexpr(opt, type, l_type, is_union, NULL);
  append_to_typeexpr(opt, type, r_type, is_union, NULL);

  // If there's only one element, remove the type expression node.
  ast_t* child = ast_child(type);

  if(ast_sibling(child) == NULL)
  {
    child = ast_dup(child);
    ast_free_unattached(type);
    type = child;
  }

  return type;
}

static ast_t* type_base(ast_t* from, const char* module, const char* name,
  ast_t* typeargs, pass_opt_t* opt)
{
  if(typeargs == NULL)
    typeargs = ast_from(from, TK_NONE);

  BUILD(ast, from,
    NODE(TK_NOMINAL,
      ID(module)
      ID(name)
      TREE(typeargs)
      NONE
      NONE));

  return ast;
}

ast_t* type_builtin(pass_opt_t* opt, ast_t* from, const char* name)
{
  return type_builtin_args(opt, from, name, NULL);
}

ast_t* type_builtin_args(pass_opt_t* opt, ast_t* from, const char* name,
  ast_t* typeargs)
{
  ast_t* ast = type_base(from, NULL, name, typeargs, opt);

  if(!names_nominal(opt, from, &ast, false))
  {
    ast_error(opt->check.errors, from, "unable to validate '%s'", name);
    ast_free(ast);
    return NULL;
  }

  return ast;
}

ast_t* type_pointer_to(pass_opt_t* opt, ast_t* to)
{
  BUILD(pointer, to,
    NODE(TK_NOMINAL,
      NONE // Module
      ID("Pointer")
      NODE(TK_TYPEARGS,
        TREE(to)
        )
      NONE // Capability
      NONE // Ephemeral
      ));

  if(!names_nominal(opt, to, &pointer, false))
  {
    ast_error(opt->check.errors, to, "unable to create Pointer[%s]",
      ast_print_type(to, opt->strtab));
    ast_free(pointer);
    return NULL;
  }

  return pointer;
}

ast_t* type_sugar(ast_t* from, const char* module, const char* name, pass_opt_t* opt)
{
  return type_base(from, module, name, NULL, opt);
}

ast_t* type_sugar_args(ast_t* from, const char* module, const char* name,
  ast_t* typeargs, pass_opt_t* opt)
{
  return type_base(from, module, name, typeargs, opt);
}

ast_t* control_type_add_branch(pass_opt_t* opt, ast_t* control_type,
  ast_t* branch)
{
  pony_assert(branch != NULL);

  ast_t* branch_type = ast_type(branch);

  if(is_typecheck_error(branch_type))
  {
    ast_free_unattached(control_type);
    return branch_type;
  }

  if(is_type_literal(branch_type))
  {
    // The new branch is a literal
    if(control_type == NULL)
      control_type = ast_from(branch, TK_LITERAL);

    if(ast_id(control_type) != TK_LITERAL)
    {
      // The current control type is not a literal, fix that
      ast_t* old_control = control_type;
      control_type = ast_from(branch, TK_LITERAL);
      ast_settype(control_type, old_control);
    }

    pony_assert(ast_id(control_type) == TK_LITERAL);

    // Add a literal branch reference to the new branch
    ast_t* member = ast_from(branch, TK_LITERALBRANCH);
    ast_setdata(member, (void*)branch);
    ast_append(control_type, member);

    ast_t* branch_non_lit = ast_type(branch_type);

    if(branch_non_lit != NULL)
    {
      // The branch's literal type has a non-literal component
      ast_t* non_literal_type = ast_type(control_type);
      ast_settype(control_type, type_union(opt, non_literal_type,
        branch_non_lit));
    }

    return control_type;
  }

  return control_type_add_type(opt, control_type, branch_type);
}

ast_t* control_type_add_type(pass_opt_t* opt, ast_t* control_type,
  ast_t* type)
{
  if(control_type != NULL && ast_id(control_type) == TK_LITERAL)
  {
    // New branch is not literal, but the control structure is
    // Add new branch type to the control structure's non-literal aspect
    ast_t* non_literal_type = ast_type(control_type);
    non_literal_type = type_union(opt, non_literal_type, type);
    ast_settype(control_type, non_literal_type);
    ast_free_unattached(type);
    return control_type;
  }

  // No literals here, just union the types
  return type_union_owned(opt, control_type, type);
}

ast_t* type_union(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  return type_typeexpr(opt, TK_UNIONTYPE, l_type, r_type);
}

ast_t* type_union_owned(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  ast_t* type = type_union(opt, l_type, r_type);

  if(type != l_type)
    ast_free_unattached(l_type);

  if(type != r_type)
    ast_free_unattached(r_type);

  return type;
}

ast_t* type_isect(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  return type_typeexpr(opt, TK_ISECTTYPE, l_type, r_type);
}

// Adds each of `types` that isn't equivalent to one of `others`, and that is a
// subtype of `other`, which has those, to `result`, a union.
static void add_unmatched(pass_opt_t* opt, ast_t* result, astlist_t* types,
  astlist_t* others, ast_t* other)
{
  for(astlist_t* m = types; m != NULL; m = astlist_next(m))
  {
    ast_t* type = astlist_data(m);
    bool matched = false;

    for(astlist_t* o = others; !matched && (o != NULL); o = astlist_next(o))
      matched = types_are_equivalent(type, astlist_data(o), opt);

    if(!matched && is_subtype_exact_dontcare(type, other, opt))
      append_one_to_union(opt, result, type, NULL);
  }
}

// The intersection of `a` and `b`, at least one of which is a union: the union
// of the intersections of each two members that are equivalent or can overlap.
// NULL if two of those have no valid one, such as Array[I1] and Array[I2] in
// (Array[I1] | Array[I2]) and (Array[I1] | None), even if the other members
// include them. For parameters, such members don't count if the others make up
// the whole type. That's enough to check an argument that has a type. One that
// takes its type from the parameter uses type_intersect_all.
static ast_t* intersect_unions(pass_opt_t* opt, bool is_param, ast_t* a,
  ast_t* b)
{
  // Two members of one union can have no intersection, such as Array[I1] and
  // Array[I2]. That isn't a conflict if both unions are the same type.
  if(types_are_equivalent(a, b, opt) && guard_types_merge(a, b, opt))
    return ast_dup(a);

  astlist_t* a_members = NULL;
  astlist_t* b_members = NULL;
  astlist_t* owned = NULL;
  guard_typeexpr_members(a, TK_UNIONTYPE, &a_members, &owned);
  guard_typeexpr_members(b, TK_UNIONTYPE, &b_members, &owned);
  ast_t* result = ast_from(a, TK_UNIONTYPE);
  join_t join = {is_param, false};

  // If one type includes the other, two members that aren't equivalent add
  // nothing.
  bool related = is_subtype_exact_dontcare(a, b, opt) ||
    is_subtype_exact_dontcare(b, a, opt);

  for(astlist_t* m = a_members; m != NULL; m = astlist_next(m))
  {
    for(astlist_t* o = b_members; o != NULL; o = astlist_next(o))
    {
      if(!types_are_equivalent(astlist_data(m), astlist_data(o), opt) &&
        (related || (could_overlap(astlist_data(m), astlist_data(o), opt) ==
          OVERLAP_NO)))
        continue;

      ast_t* joined = type_join(opt, TK_ISECTTYPE, is_param, astlist_data(m),
        astlist_data(o));

      if(joined == NULL)
      {
        join.conflict = true;
        continue;
      }

      append_to_typeexpr(opt, result, joined, true, &join);
      ast_free_unattached(joined);
    }
  }

  add_unmatched(opt, result, a_members, b_members, b);
  add_unmatched(opt, result, b_members, a_members, a);
  bool conflict = join.conflict && !(is_param &&
    is_subtype_exact_dontcare(a, result, opt) &&
    is_subtype_exact_dontcare(b, result, opt));
  conflict = conflict || (ast_child(result) == NULL);

  astlist_free(a_members);
  astlist_free(b_members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);

  if(conflict)
  {
    ast_free_unattached(result);
    return NULL;
  }

  return result;
}

// type_join for two types that aren't aliases, and that aren't the same.
static ast_t* join_unfolded(pass_opt_t* opt, token_id t, bool is_param,
  ast_t* a, ast_t* b)
{
  bool is_union = t == TK_UNIONTYPE;

  if(!is_union && (ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE) &&
    (ast_childcount(a) == ast_childcount(b)) &&
    !typeexpr_drops_member(t, a, b, opt) &&
    !typeexpr_drops_member(t, b, a, opt))
    return join_tuples(opt, t, is_param, a, b);

  // Two equivalent tuples can become a third one.
  if(!has_tuple(a) || !has_tuple(b))
  {
    if(typeexpr_drops_member(t, b, a, opt))
      return ast_dup(a);

    if(typeexpr_drops_member(t, a, b, opt))
      return ast_dup(b);
  }

  ast_t* joined;
  join_t join = {is_param, false};

  if(!is_union &&
    ((ast_id(a) == TK_UNIONTYPE) || (ast_id(b) == TK_UNIONTYPE)))
  {
    joined = intersect_unions(opt, is_param, a, b);

    if(joined == NULL)
      return NULL;
  } else {
    // The members of `a` don't have to be compared with each other again,
    // unless an alias can be for a union with a tuple.
    if((ast_id(a) == t) && !has_tuple(a))
    {
      joined = ast_dup(a);
    } else {
      joined = ast_from(a, t);
      append_to_typeexpr(opt, joined, a, is_union, &join);
    }

    append_to_typeexpr(opt, joined, b, is_union, &join);
  }

  if(ast_childcount(joined) == 1)
  {
    ast_t* child = ast_pop(joined);
    ast_free_unattached(joined);
    joined = child;
  }

  // A union can't have a struct or a bare type as one of several members.
  union_member_t kind;

  if(is_union && (ast_id(joined) == TK_UNIONTYPE) &&
    (typeexpr_forbidden_member(joined, opt, &kind, NULL) != NULL))
    join.conflict = true;

  // isect_types_valid leaves bare types to the check of written types.
  if(join.conflict || (!is_union && (!isect_types_valid(joined, opt) ||
    ((ast_id(joined) == TK_ISECTTYPE) && is_bare(joined, opt)))))
  {
    ast_free_unattached(joined);
    return NULL;
  }

  return joined;
}

ast_t* type_join(pass_opt_t* opt, token_id t, bool is_param, ast_t* a, ast_t* b)
{
  pony_assert((t == TK_UNIONTYPE) || (t == TK_ISECTTYPE));

  if(type_same_tree(a, b) || guard_type_is_more_specific(a, b, opt))
    return ast_dup(a);

  if(guard_type_is_more_specific(b, a, opt))
    return ast_dup(b);

  ast_t* a_type = (ast_id(a) == TK_TYPEALIASREF) ? typealias_unfold(a) : a;
  ast_t* b_type = (ast_id(b) == TK_TYPEALIASREF) ? typealias_unfold(b) : b;
  ast_t* joined = NULL;

  if((a_type != NULL) && (b_type != NULL))
    joined = join_unfolded(opt, t, is_param, a_type, b_type);

  if(a_type != a)
    ast_free_unattached(a_type);

  if(b_type != b)
    ast_free_unattached(b_type);

  return joined;
}

// The time that an intersection takes grows with the square of its branches.
// With more than this, it's an error.
#define INTERSECT_MAX_BRANCHES 1024

bool takes_fewer(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  ast_t* c_sub = consume_type(sub, TK_NONE, false, NULL, opt);
  ast_t* c_super = consume_type(super, TK_NONE, false, NULL, opt);
  bool fewer = (c_sub != NULL) && (c_super != NULL) &&
    is_subtype(c_sub, super, NULL, opt) && !is_subtype(c_super, sub, NULL, opt);
  ast_free_unattached(c_sub);
  ast_free_unattached(c_super);
  return fewer;
}

// Whether `a` stands for `b` too in an intersection. For parameters, so does
// one that takes fewer arguments. For those of eq methods, equivalent types
// count as one.
static bool stands_for(ast_t* a, ast_t* b, isect_use_t use, pass_opt_t* opt)
{
  if(type_same_tree(a, b) || guard_type_is_more_specific(a, b, opt))
    return true;

  if(use != ISECT_OF_RESULTS)
    return takes_fewer(a, b, opt) || ((use == ISECT_OF_EQ_PARAMS) ?
      types_are_equivalent(a, b, opt) : guard_types_merge(a, b, opt));

  return is_subtype_exact_dontcare(a, b, opt) &&
    (!is_subtype_exact_dontcare(b, a, opt) || guard_types_merge(a, b, opt));
}

// The capability of `type`, if it is a single one and not ephemeral. If not,
// TK_NONE.
static token_id single_cap(ast_t* type)
{
  ast_t* cap;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      cap = ast_childidx(type, 3);
      break;

    case TK_TYPEPARAMREF:
      cap = ast_childidx(type, 1);
      break;

    default:
      return TK_NONE;
  }

  if(ast_id(ast_sibling(cap)) != TK_NONE)
    return TK_NONE;

  switch(ast_id(cap))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return ast_id(cap);

    default:
      return TK_NONE;
  }
}

// Whether no value has the capabilities of both `a` and `b`, such as ref and
// val. A consumed iso fits both, but ephemeral types don't count for the rule
// of a match.
static bool caps_exclude(ast_t* a, ast_t* b)
{
  if(ast_id(a) == TK_ISECTTYPE)
  {
    for(ast_t* c = ast_child(a); c != NULL; c = ast_sibling(c))
    {
      if(caps_exclude(c, b))
        return true;
    }

    return false;
  }

  if(ast_id(b) == TK_ISECTTYPE)
    return caps_exclude(b, a);

  token_id cap = single_cap(a);
  token_id other = single_cap(b);
  token_id eph = TK_NONE;

  return (cap != TK_NONE) && (other != TK_NONE) &&
    cap_glb(&cap, &eph, other, TK_NONE) && (eph != TK_NONE);
}

// The type of the values that have both `a` and `b`, if one of them is a
// concrete type and the other one an interface or a trait that it provides,
// with another capability. For a Seq[U8] ref and an Array[U8] box, it's an
// Array[U8] ref. NULL if not. The caller frees it.
static ast_t* narrow_to_concrete(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  token_id cap = single_cap(a);
  token_id other = single_cap(b);
  token_id eph = TK_NONE;

  if((cap == TK_NONE) || (other == TK_NONE) || (ast_id(a) != TK_NOMINAL) ||
    (ast_id(b) != TK_NOMINAL) || (is_concrete(a) == is_concrete(b)) ||
    !cap_glb(&cap, &eph, other, TK_NONE) || (eph != TK_NONE))
    return NULL;

  ast_t* narrow = ast_dup(is_concrete(a) ? a : b);
  ast_setid(ast_childidx(narrow, 3), cap);

  if(is_subtype(narrow, a, NULL, opt) && is_subtype(narrow, b, NULL, opt))
    return narrow;

  ast_free_unattached(narrow);
  return NULL;
}

// Adds `type` to `branch`, an intersection. Leaves out a type that another one
// stands for. Returns false if no value is in the branch. For a result, that
// doesn't count if it's only because of capabilities.
static bool add_to_branch(ast_t* branch, ast_t* type, isect_use_t use,
  pass_opt_t* opt)
{
  ast_t* child = ast_child(branch);
  ast_t* narrow = NULL;

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    if(stands_for(child, type, use, opt))
      return true;

    if(stands_for(type, child, use, opt))
      ast_remove(child);
    else if((use == ISECT_OF_PARAMS) &&
      ((narrow = narrow_to_concrete(child, type, opt)) != NULL))
    {
      ast_remove(child);
      bool added = add_to_branch(branch, narrow, use, opt);
      ast_free_unattached(narrow);
      return added;
    }
    else if(!types_are_equivalent(child, type, opt) &&
      ((could_overlap(child, type, opt) == OVERLAP_NO) ||
      ((use != ISECT_OF_RESULTS) && caps_exclude(child, type))))
      return false;

    child = next;
  }

  ast_append(branch, ast_dup(type));
  return true;
}

// Whether each type of the branch `a` is also in the branch `b`.
static bool branch_has_types(ast_t* b, ast_t* a)
{
  for(ast_t* m = ast_child(a); m != NULL; m = ast_sibling(m))
  {
    ast_t* o = ast_child(b);

    while((o != NULL) && !type_same_tree(m, o))
      o = ast_sibling(o);

    if(o == NULL)
      return false;
  }

  return true;
}

// Adds each branch that `branch` gives with a member of `members` to `added`,
// which has `*count` of them. Returns false if there are too many.
static bool split_branch(ast_t* branch, astlist_t* members, ast_t** added,
  size_t* count, isect_use_t use, pass_opt_t* opt)
{
  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    ast_t* one = ast_dup(branch);
    bool keep = add_to_branch(one, astlist_data(m), use, opt);

    for(size_t j = 0; keep && (j < *count); j++)
      keep = !branch_has_types(added[j], one) ||
        !branch_has_types(one, added[j]);

    if(!keep)
    {
      ast_free_unattached(one);
      continue;
    }

    if(*count == INTERSECT_MAX_BRANCHES)
    {
      ast_free_unattached(one);
      return false;
    }

    added[(*count)++] = one;
  }

  return true;
}

static void free_branches(ast_t** branches, size_t count)
{
  for(size_t j = 0; j < count; j++)
    ast_free_unattached(branches[j]);
}

typedef enum isect_t
{
  ISECT_TYPE,
  // No value has all the types. In a union, such a branch doesn't count.
  ISECT_NO_VALUE,
  // The types have no intersection, or too many branches.
  ISECT_CONFLICT
} isect_t;

static isect_t intersect_types(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count, ast_t** result);

// Sets `*result` to the intersection of the `count` tuples in `tuples`: that of
// the elements at each position.
static isect_t intersect_tuples(pass_opt_t* opt, isect_use_t use,
  ast_t** tuples, size_t count, ast_t** result)
{
  *result = NULL;
  size_t slots = ast_childcount(tuples[0]);

  for(size_t t = 1; t < count; t++)
  {
    if(ast_childcount(tuples[t]) != slots)
      return ISECT_NO_VALUE;
  }

  size_t size = count * sizeof(ast_t*);
  ast_t** elems = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t* tuple = ast_from(tuples[0], TK_TUPLETYPE);
  isect_t found = ISECT_TYPE;

  // An element without a value counts more than a conflict in another one.
  for(size_t i = 0; (found != ISECT_NO_VALUE) && (i < slots); i++)
  {
    for(size_t t = 0; t < count; t++)
      elems[t] = ast_childidx(tuples[t], i);

    ast_t* elem;
    isect_t r = intersect_types(opt, use, elems, count, &elem);

    if(r == ISECT_TYPE)
      ast_append(tuple, elem);
    else
      found = r;
  }

  ponyint_pool_free_size(size, elems);

  if(found == ISECT_TYPE)
    *result = tuple;
  else
    ast_free_unattached(tuple);

  return found;
}

// If `branch` has several tuples, replaces them with their intersection. That
// goes before the other types: a tuple can have an element that isn't an Any
// val, while the intersection of all tuples is one.
static isect_t intersect_tuples_of_branch(pass_opt_t* opt, isect_use_t use,
  ast_t* branch)
{
  size_t size = ast_childcount(branch) * sizeof(ast_t*);
  ast_t** tuples = (ast_t**)ponyint_pool_alloc_size(size);
  size_t count = 0;

  for(ast_t* c = ast_child(branch); c != NULL; c = ast_sibling(c))
  {
    if(ast_id(c) == TK_TUPLETYPE)
      tuples[count++] = c;
  }

  isect_t found = ISECT_TYPE;

  if(count > 1)
  {
    ast_t* tuple;
    found = intersect_tuples(opt, use, tuples, count, &tuple);

    if(found == ISECT_TYPE)
    {
      for(size_t t = 0; t < count; t++)
        ast_remove(tuples[t]);

      if(!add_to_branch(branch, tuple, use, opt))
        found = ISECT_NO_VALUE;

      ast_free_unattached(tuple);
    }
  }

  ponyint_pool_free_size(size, tuples);
  return found;
}

// Gives the interfaces and traits in `branch` the capability of a value that has
// all of them. For an I1 val and an I2 box, that's val. An intersection can't
// have members with different capabilities. This does nothing if `branch` has
// other types.
static void narrow_abstract_caps(ast_t* branch)
{
  token_id cap = TK_TAG;
  token_id eph = TK_NONE;

  for(ast_t* c = ast_child(branch); c != NULL; c = ast_sibling(c))
  {
    if((ast_id(c) != TK_NOMINAL) || is_concrete(c) ||
      (single_cap(c) == TK_NONE) ||
      !cap_glb(&cap, &eph, single_cap(c), TK_NONE) || (eph != TK_NONE))
      return;
  }

  for(ast_t* c = ast_child(branch); c != NULL; c = ast_sibling(c))
    ast_setid(ast_childidx(c, 3), cap);
}

// Sets `*result` to the intersection of the types in `branch`.
static isect_t intersect_branch(pass_opt_t* opt, isect_use_t use,
  ast_t* branch, ast_t** result)
{
  *result = NULL;
  isect_t found = intersect_tuples_of_branch(opt, use, branch);

  if(found != ISECT_TYPE)
    return found;

  if(use == ISECT_OF_PARAMS)
    narrow_abstract_caps(branch);

  ast_t* joined = ast_dup(ast_child(branch));

  for(ast_t* c = ast_childidx(branch, 1); (joined != NULL) && (c != NULL);
    c = ast_sibling(c))
  {
    ast_t* both = type_join(opt, TK_ISECTTYPE, false, joined, c);
    ast_free_unattached(joined);
    joined = both;
  }

  *result = joined;
  return (joined != NULL) ? ISECT_TYPE : ISECT_CONFLICT;
}

typedef struct split_type_t
{
  astlist_t* members;
  size_t count;
  const char* name;
} split_type_t;

static int compare_split_types(const void* a, const void* b)
{
  const split_type_t* x = (const split_type_t*)a;
  const split_type_t* y = (const split_type_t*)b;

  if(x->count != y->count)
    return (x->count < y->count) ? -1 : 1;

  return strcmp(x->name, y->name);
}

static int compare_names(const void* a, const void* b)
{
  return strcmp(*(const char* const*)a, *(const char* const*)b);
}

// Adds the package of each nominal type in `type` to `buf`. Types in different
// packages can have the same name.
static void print_packages(printbuf_t* buf, ast_t* type)
{
  if(ast_id(type) == TK_NOMINAL)
    printbuf(buf, "@%s", module_name((ast_t*)ast_data(type)));

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    print_packages(buf, c);
}

// A name for the union of the `count` types in `members` that doesn't depend on
// their order.
static const char* name_of_members(astlist_t* members, size_t count,
  pass_opt_t* opt)
{
  size_t size = count * sizeof(const char*);
  const char** names = (const char**)ponyint_pool_alloc_size(size);
  size_t n = 0;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    printbuf_t* one = printbuf_new();
    ast_print_type_to(one, astlist_data(m));
    print_packages(one, astlist_data(m));
    names[n++] = stringtab(opt->strtab, one->m);
    printbuf_free(one);
  }

  qsort(names, count, sizeof(const char*), compare_names);
  printbuf_t* buf = printbuf_new();

  for(size_t i = 0; i < count; i++)
    printbuf(buf, "%s|", names[i]);

  const char* name = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  ponyint_pool_free_size(size, names);
  return name;
}

// Adds `type`, or the types of the union that it stands for, to `members`. This
// ends for a recursive alias, because that has itself only in type arguments.
static void unfold_member(ast_t* type, astlist_t** members, astlist_t** owned)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded != NULL)
    {
      *owned = astlist_push(*owned, unfolded);
      unfold_member(unfolded, members, owned);
      return;
    }
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      unfold_member(c, members, owned);

    return;
  }

  *members = astlist_append(*members, type);
}

// Sets `*members` to the types of the union `type`, or to `type`. They aren't
// aliases, so that a tuple counts as one.
static void split_members(ast_t* type, astlist_t** members, astlist_t** owned)
{
  astlist_t* folded = NULL;
  guard_typeexpr_members(type, TK_UNIONTYPE, &folded, owned);

  for(astlist_t* m = folded; m != NULL; m = astlist_next(m))
    unfold_member(astlist_data(m), members, owned);

  astlist_free(folded);
}

// Splits `whole`, an intersection, into branches, and sets `*result` to the
// union of the types that they give.
static isect_t intersect_branches(pass_opt_t* opt, isect_use_t use,
  ast_t* whole, ast_t** result)
{
  size_t type_count = ast_childcount(whole);
  size_t types_size = type_count * sizeof(split_type_t);
  split_type_t* types = (split_type_t*)ponyint_pool_alloc_size(types_size);
  astlist_t* owned = NULL;
  size_t n = 0;

  for(ast_t* type = ast_child(whole); type != NULL; type = ast_sibling(type))
  {
    split_type_t* split = &types[n++];
    split->members = NULL;
    split_members(type, &split->members, &owned);
    split->count = astlist_length(split->members);
    split->name = "";
  }

  // The number of branches on the way depends on the order of the types. So
  // take them in one that doesn't depend on how the program writes them.
  if(type_count > 2)
  {
    for(size_t i = 0; i < type_count; i++)
      types[i].name = name_of_members(types[i].members, types[i].count, opt);

    qsort(types, type_count, sizeof(split_type_t), compare_split_types);
  }

  size_t size = INTERSECT_MAX_BRANCHES * sizeof(ast_t*);
  ast_t** from = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t** to = (ast_t**)ponyint_pool_alloc_size(size);
  size_t left = 1;
  bool ok = true;
  from[0] = ast_from(whole, TK_ISECTTYPE);

  for(size_t i = 0; ok && (i < type_count); i++)
  {
    size_t added = 0;

    for(size_t j = 0; ok && (j < left); j++)
      ok = split_branch(from[j], types[i].members, to, &added, use,
        opt);

    free_branches(from, left);
    ast_t** last = from;
    from = to;
    to = last;
    left = added;
  }

  ast_t* all = ast_from(whole, TK_UNIONTYPE);

  for(size_t j = 0; ok && (j < left); j++)
  {
    ast_t* one;
    isect_t r = intersect_branch(opt, use, from[j], &one);

    if(r == ISECT_TYPE)
    {
      join_t join = {false, false};
      append_to_typeexpr(opt, all, one, true, &join);
      ast_free_unattached(one);
      ok = !join.conflict;
    } else {
      ok = r == ISECT_NO_VALUE;
    }
  }

  isect_t found = ISECT_TYPE;

  if(!ok)
    found = ISECT_CONFLICT;
  else if(ast_child(all) == NULL)
    found = ISECT_NO_VALUE;

  if((found == ISECT_TYPE) && (ast_childcount(all) == 1))
  {
    ast_t* child = ast_pop(all);
    ast_free_unattached(all);
    all = child;
  }

  if((found == ISECT_TYPE) && !isect_types_valid(all, opt))
    found = ISECT_CONFLICT;

  if(found == ISECT_TYPE)
    *result = all;
  else
    ast_free_unattached(all);

  free_branches(from, left);
  ponyint_pool_free_size(size, from);
  ponyint_pool_free_size(size, to);

  for(size_t i = 0; i < type_count; i++)
    astlist_free(types[i].members);

  ponyint_pool_free_size(types_size, types);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  return found;
}

// Sets `*result` to the intersection of the `count` types in `types`.
static isect_t intersect_types(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count, ast_t** result)
{
  *result = NULL;
  ast_t* whole = ast_from(types[0], TK_ISECTTYPE);

  // A type that another one stands for doesn't count, also if it has a member
  // that has no intersection with a member of the other one.
  for(size_t i = 0; i < count; i++)
  {
    bool add = true;
    ast_t* child = ast_child(whole);

    while(add && (child != NULL))
    {
      ast_t* next = ast_sibling(child);

      if(stands_for(child, types[i], use, opt))
        add = false;
      else if(stands_for(types[i], child, use, opt))
        ast_remove(child);

      child = next;
    }

    if(add)
      ast_append(whole, ast_dup(types[i]));
  }

  isect_t found = ISECT_TYPE;

  if(ast_childcount(whole) == 1)
    *result = ast_dup(ast_child(whole));
  else
    found = intersect_branches(opt, use, whole, result);

  ast_free_unattached(whole);

  // Copies have the scope of the node that they were copied from. That's a part
  // of `whole` here.
  if(*result != NULL)
    ast_set_scope(*result, ast_parent(types[0]));

  return found;
}

ast_t* type_intersect_all(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count)
{
  ast_t* result;
  intersect_types(opt, use, types, count, &result);
  return result;
}

// Append the members of `type` to `members`, as a destructuring assignment
// sees them: type aliases expanded and nested unions flattened. `seen` has the
// aliases already expanded, which add nothing when they repeat.
static void destructure_members(ast_t* type, ast_t* members,
  alias_memo_t* seen)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(seen, type, &ignored))
        return;

      alias_memo_put(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded != NULL)
      {
        destructure_members(unfolded, members, seen);
        ast_free_unattached(unfolded);
      } else {
        ast_append(members, ast_dup(type));
      }
      return;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        destructure_members(child, members, seen);
      return;

    default:
      // A copy: `type` can be a type with no parent, such as an expression's
      // type, which appending would take over.
      ast_append(members, ast_dup(type));
      return;
  }
}

static ast_t* destructure_member_list(ast_t* type)
{
  ast_t* members = ast_blank(TK_NONE);
  alias_memo_t* seen = alias_memo_create();
  destructure_members(type, members, seen);
  alias_memo_free(seen);
  return members;
}

token_id type_destructure_check(ast_t* type, size_t arity)
{
  ast_t* members = destructure_member_list(type);
  token_id result = TK_TUPLETYPE;

  if(ast_childcount(members) == 1)
  {
    ast_t* only = ast_child(members);

    if(ast_id(only) != TK_TUPLETYPE)
      result = ast_id(only);
    else if(ast_childcount(only) != arity)
      result = TK_NONE;
  } else {
    for(ast_t* member = ast_child(members); member != NULL;
      member = ast_sibling(member))
    {
      if((ast_id(member) != TK_TUPLETYPE) ||
        (ast_childcount(member) != arity))
      {
        // An intersection member gives TK_ISECTTYPE, the same result as an
        // intersection on its own.
        result = (ast_id(member) == TK_ISECTTYPE) ? TK_ISECTTYPE :
          TK_UNIONTYPE;
        break;
      }
    }
  }

  ast_free(members);
  return result;
}

ast_t* type_destructure_elem(pass_opt_t* opt, ast_t* type, size_t index)
{
  ast_t* members = destructure_member_list(type);
  ast_t* elem_type = NULL;

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
  {
    pony_assert(ast_id(member) == TK_TUPLETYPE);
    ast_t* member_elem = ast_childidx(member, index);
    ast_t* prev = elem_type;
    elem_type = type_union(opt, prev, member_elem);

    if(elem_type != prev)
      ast_free_unattached(prev);
  }

  // The element can be a node of `members`, which is freed here.
  if((elem_type != NULL) && (ast_parent(elem_type) != NULL))
    elem_type = ast_dup(elem_type);

  ast_free(members);
  return elem_type;
}

ast_t* type_for_class(pass_opt_t* opt, ast_t* def, ast_t* ast,
  token_id cap, token_id ephemeral, bool expr)
{
  AST_GET_CHILDREN(def, id, typeparams);

  BUILD(typeargs, ast, NODE(TK_NONE));

  BUILD(type, ast,
    NODE(TK_NOMINAL,
      NODE(TK_NONE)
      TREE(id)
      TREE(typeargs)
      NODE(cap)
      NODE(ephemeral)));

  if(ast_id(typeparams) == TK_TYPEPARAMS)
  {
    ast_setid(typeargs, TK_TYPEARGS);
    ast_t* typeparam = ast_child(typeparams);

    // Once names are resolved, each argument refers to the class's own
    // parameter rather than naming it: at `ast`, a method's type parameter
    // with the same name would hide the class's. Before then (the sugar pass)
    // the names pass resolves the names where the class is written.
    bool by_name = (pass_id)ast_checkflag(def, AST_FLAG_PASS_MASK) <
      PASS_NAME_RESOLUTION;

    while(typeparam != NULL)
    {
      ast_t* typeparam_id = ast_child(typeparam);

      if(by_name)
      {
        ast_t* typearg = type_sugar(ast, NULL, ast_name(typeparam_id), opt);
        ast_set_nice_name(ast_childidx(typearg, 1),
          ast_nice_name(typeparam_id), opt->strtab);
        ast_append(typeargs, typearg);
        typeparam = ast_sibling(typeparam);
        continue;
      }

      BUILD(typearg, ast,
        NODE(TK_TYPEPARAMREF,
          NICE_ID(ast_name(typeparam_id), ast_nice_name(typeparam_id))
          NONE
          NONE));
      ast_setdata(typearg, typeparam);

      // Inside an iftype, refer to the narrowing of the parameter in scope.
      ast_setdata(typearg, typeparam_resolve(typearg, ast, opt->strtab));
      ast_append(typeargs, typearg);

      if(expr)
        flatten_typeparamref(opt, typearg);

      typeparam = ast_sibling(typeparam);
    }
  }

  if(expr)
    names_nominal_def(opt, &type, def, false);

  return type;
}

ast_t* type_for_this(pass_opt_t* opt, ast_t* ast, token_id cap,
  token_id ephemeral)
{
  typecheck_t* t = &opt->check;
  return type_for_class(opt, t->frame->type, ast, cap, ephemeral, false);
}

ast_t* type_for_fun(ast_t* method, ast_t* source)
{
  AST_GET_CHILDREN(method, cap, name, typeparams, params, result);
  token_id fcap = ast_id(cap);

  if(fcap == TK_NONE)
    fcap = TK_TAG;

  // The params may already have types attached. If we build the function type
  // directly from those we'll get nested types which can mess things up. To
  // avoid this make a clean version of the params without types.
  ast_t* clean_params = ast_dup(params);

  for(ast_t* p = ast_child(clean_params); p != NULL; p = ast_sibling(p))
  {
    ast_settype(p, NULL);
    ast_t* def_arg = ast_childidx(p, 2);

    if(ast_id(def_arg) != TK_NONE)
      ast_setdata(def_arg, source);
  }

  BUILD(fun, method,
    NODE(TK_FUNTYPE,
      NODE(fcap) TREE(typeparams) TREE(clean_params) TREE(result)));

  return fun;
}

typedef enum cap_write_t
{
  CAP_WRITE_CONVERT,
  CAP_WRITE_START,
  CAP_WRITE_REPLACE
} cap_write_t;

static ast_t* write_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral, cap_write_t write, capentry_kind_t kind, ast_t* pos)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);
      type = ast_from(type, ast_id(type));

      while(child != NULL)
      {
        ast_append(type, write_cap_and_ephemeral(child, cap, ephemeral, write,
          kind, pos));
        child = ast_sibling(child);
      }

      return type;
    }

    case TK_TYPEALIASREF:
    {
      // An alias reference holds no recorded changes. A converted or replaced
      // capability is written on the types it unfolds to, so it reaches a
      // viewpoint or a tuple element in the alias body as it would without
      // the alias.
      if(((write == CAP_WRITE_CONVERT) || (write == CAP_WRITE_REPLACE)) &&
        (cap != TK_NONE))
      {
        ast_t* unfolded = typealias_unfold(type);

        if(unfolded != NULL)
        {
          ast_t* r_type = write_cap_and_ephemeral(unfolded, cap, ephemeral,
            write, kind, pos);
          ast_free_unattached(unfolded);
          return r_type;
        }
      }

      type = ast_dup(type);

      if(cap != TK_NONE)
      {
        if(write == CAP_WRITE_REPLACE)
          type_replace_cap(type, cap);
        else
          type_set_start_cap(type, cap);
      }

      type_set_eph(type, ephemeral);
      return type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      type = ast_dup(type);

      if(cap != TK_NONE)
      {
        if(type_normalize_bare_cap(type, cap))
          return type;

        switch(write)
        {
          case CAP_WRITE_CONVERT:
            type_convert(type, kind, cap, cap, TK_NONE, type_eph(type), pos);
            break;

          case CAP_WRITE_START:
            type_set_start_cap(type, cap);
            break;

          case CAP_WRITE_REPLACE:
            type_replace_cap(type, cap);
            break;
        }
      }

      type_set_eph(type, ephemeral);
      return type;
    }

    case TK_ARROW:
      // Just use the lhs of the viewpoint type.
      return write_cap_and_ephemeral(ast_childidx(type, 1), cap, ephemeral,
        write, kind, pos);

    default: {}
  }

  pony_assert(0);
  return NULL;
}

ast_t* convert_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral, capentry_kind_t kind, ast_t* pos)
{
  pony_assert((kind == CAPENTRY_RECOVER_OUTER) ||
    (kind == CAPENTRY_LOOKUP_RECEIVER) || (kind == CAPENTRY_NEED));

  return write_cap_and_ephemeral(type, cap, ephemeral, CAP_WRITE_CONVERT,
    kind, pos);
}

ast_t* set_start_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral)
{
  // Setting the start records no change, so the kind and position are unused.
  return write_cap_and_ephemeral(type, cap, ephemeral, CAP_WRITE_START,
    CAPENTRY_NEED, NULL);
}

ast_t* replace_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral)
{
  // Replacing records no change, so the kind and position are unused.
  return write_cap_and_ephemeral(type, cap, ephemeral, CAP_WRITE_REPLACE,
    CAPENTRY_NEED, NULL);
}
