#include "assemble.h"
#include "typealias.h"
#include "subtype.h"
#include "cap.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../expr/literal.h"
#include "../pass/names.h"
#include "typeparam.h"
#include "../pass/flatten.h"
#include "../pass/expr.h"
#include "ponyassert.h"

static void append_one_to_union(pass_opt_t* opt, ast_t* ast, ast_t* append)
{
  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    if(is_subtype_exact_dontcare(append, child, opt))
    {
      // If the incoming type is a subtype of a type that is already in the
      // union, then do not bother to append it.
      return;
    } else if(is_subtype_exact_dontcare(child, append, opt)) {
      // If a type in the union is a subtype of the incoming type, then remove
      // it from the union.
      ast_remove(child);
    }

    child = next;
  }

  // Always dup `append`: see type_typeexpr's input-preservation invariant.
  ast_append(ast, ast_dup(append));
}

static void append_one_to_isect(pass_opt_t* opt, ast_t* ast, ast_t* append)
{
  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    if(is_subtype_exact_dontcare(child, append, opt))
    {
      // If the incoming type is a supertype of a type that is already in the
      // intersection, then do not bother to append it.
      return;
    } else if(is_subtype_exact_dontcare(append, child, opt)) {
      // If a type in the intersection is a supertype of the incoming type,
      // then remove it from the intersection.
      ast_remove(child);
    }

    child = next;
  }

  // Always dup `append`: see type_typeexpr's input-preservation invariant.
  ast_append(ast, ast_dup(append));
}

static void append_one_to_typeexpr(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union)
{
  if(is_union)
    append_one_to_union(opt, ast, append);
  else
    append_one_to_isect(opt, ast, append);
}

static void append_to_typeexpr(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union)
{
  if(ast_id(ast) == ast_id(append))
  {
    // Add each element of the typeexpr to the new typeexpr.
    ast_t* child = ast_child(append);

    while(child != NULL)
    {
      append_one_to_typeexpr(opt, ast, child, is_union);
      child = ast_sibling(child);
    }
  } else {
    append_one_to_typeexpr(opt, ast, append, is_union);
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
// children are dup'd copies of the input children, or — when a single-
// element collapse fires — a fresh `ast_dup` of a single input child.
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

  if(is_subtype_exact_dontcare(l_type, r_type, opt))
  {
    if(is_union)
      return r_type;
    else
      return l_type;
  }

  if(is_subtype_exact_dontcare(r_type, l_type, opt))
  {
    if(is_union)
      return l_type;
    else
      return r_type;
  }

  ast_t* type = ast_from(l_type, t);
  append_to_typeexpr(opt, type, l_type, is_union);
  append_to_typeexpr(opt, type, r_type, is_union);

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
    return branch_type;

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
    return control_type;
  }

  // No literals here, just union the types
  return type_union(opt, control_type, type);
}

ast_t* type_union(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  return type_typeexpr(opt, TK_UNIONTYPE, l_type, r_type);
}

ast_t* type_isect(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  return type_typeexpr(opt, TK_ISECTTYPE, l_type, r_type);
}

// Append the members of `type` to `members`, as a destructuring assignment
// sees them: type aliases expanded and nested unions flattened.
static void destructure_members(ast_t* type, ast_t* members)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        destructure_members(unfolded, members);
        ast_free_unattached(unfolded);
      } else {
        ast_append(members, ast_dup(type));
      }
      return;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        destructure_members(child, members);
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
  destructure_members(type, members);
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

ast_t* type_for_fun(ast_t* ast)
{
  AST_GET_CHILDREN(ast, cap, name, typeparams, params, result);
  token_id fcap = ast_id(cap);

  if(fcap == TK_NONE)
    fcap = TK_TAG;

  // The params may already have types attached. If we build the function type
  // directly from those we'll get nested types which can mess things up. To
  // avoid this make a clean version of the params without types.
  ast_t* clean_params = ast_dup(params);

  for(ast_t* p = ast_child(clean_params); p != NULL; p = ast_sibling(p))
    ast_settype(p, NULL);

  BUILD(fun, ast,
    NODE(TK_FUNTYPE,
      NODE(fcap) TREE(typeparams) TREE(clean_params) TREE(result)));

  return fun;
}

ast_t* type_isect_fun(pass_opt_t* opt, ast_t* a, ast_t* b)
{
  token_id ta = ast_id(a);
  token_id tb = ast_id(b);

  if(((ta == TK_NEW) || (tb == TK_NEW)) && (ta != tb))
    return NULL;

  AST_GET_CHILDREN(a, a_cap, a_id, a_typeparams, a_params, a_result, a_guard,
    a_throw);
  AST_GET_CHILDREN(b, b_cap, b_id, b_typeparams, b_params, b_result, b_guard,
    b_throw);

  // Must have the same name.
  if(ast_name(a_id) != ast_name(b_id))
    return NULL;

  // Must have the same number of type parameters and parameters.
  if((ast_childcount(a_typeparams) != ast_childcount(b_typeparams)) ||
    (ast_childcount(a_params) != ast_childcount(b_params)))
    return NULL;

  // Contravariant receiver cap.
  token_id tcap;
  token_id a_tcap = ast_id(a_cap);
  token_id b_tcap = ast_id(b_cap);

  if(is_cap_sub_cap(b_tcap, TK_NONE, a_tcap, TK_NONE))
    tcap = a_tcap;
  else if(is_cap_sub_cap(a_tcap, TK_NONE, b_tcap, TK_NONE))
    tcap = b_tcap;
  else
    tcap = TK_BOX;

  // Result is the intersection of the results.
  ast_t* result = type_isect(opt, a_result, b_result);

  // Covariant throws.
  token_id throws;

  if((ast_id(a_throw) == TK_NONE) || (ast_id(b_throw) == TK_NONE))
    throws = TK_NONE;
  else
    throws = TK_QUESTION;

  BUILD(fun, a,
    NODE(tcap)
    TREE(a_id)
    NODE(TK_TYPEPARAMS)
    NODE(TK_PARAMS)
    TREE(result)
    NODE(throws)
    );

  // TODO: union typeparams and params
  // handling typeparam names is tricky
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
