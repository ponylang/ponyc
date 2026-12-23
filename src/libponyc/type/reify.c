#include "reify.h"
#include "../pkg/program.h"
#include "../pass/traits.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "type_assume.h"
#include "viewpoint.h"
#include "assemble.h"
#include "alias.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include "cap.h"
#include "guard.h"

static ast_t* find_typearg(ast_t* ast, ast_t* typeparams, ast_t* typeargs)
{
  ast_t* ref_def = NULL;
  switch(ast_id(ast))
  {
    case TK_REFERENCE:
      ref_def = (ast_t*)ast_data(ast);
      if(ref_def == NULL)
        ref_def = ast_get(ast, ast_name(ast_child(ast)), NULL);
      if(ref_def == NULL)
        return NULL;

      // Resolve to the root of the ast_data chain for TK_TYPEPARAM nodes,
      // same as the TK_TYPEPARAMREF case below.
      if(ast_id(ref_def) == TK_TYPEPARAM)
        ref_def = typeparam_root(ref_def);

      break;

    case TK_TYPEPARAMREF:
      ref_def = (ast_t*)ast_data(ast);
      pony_assert(ref_def != NULL);
      ref_def = typeparam_root(ref_def);
      break;

    default:
      pony_assert(0);
  }

  // Iterate pairwise through the typeparams and typeargs,
  // until we find the one corresponding to this ref
  ast_t* typeparam = ast_child(typeparams);
  ast_t* typearg = ast_child(typeargs);

  while((typeparam != NULL) && (typearg != NULL))
  {
    ast_t* param_def = (ast_t*)ast_data(typeparam);
    pony_assert(param_def != NULL);
    param_def = typeparam_root(param_def);

    if(ref_def == param_def)
      return typearg;

    // Not the type variable we are looking for, move on to next
    typeparam = ast_sibling(typeparam);
    typearg = ast_sibling(typearg);
  }

  return NULL;
}

// Whether `ast` contains a TK_ARROW in a structural position that flatten/reify
// can defer (skipping TK_NOMINAL typeargs, which are never deferred).
static bool type_has_deferred_arrow(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if(ast_id(ast) == TK_ARROW)
    return true;

  if(!viewpoint_defers_arrow_container(ast))
    return false;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(type_has_deferred_arrow(child))
      return true;
  }

  return false;
}

static void reify_arrow(ast_t** astp, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_ARROW);

  if(!viewpoint_arrow_ready_to_reduce(ast))
    return;

  AST_GET_CHILDREN(ast, left, right);

  ast_t* r_type = viewpoint_rebuild_arrow(ast, left, right,
    VIEWPOINT_REBUILD_KEEP, opt);

  if(r_type != NULL)
    ast_replace(astp, r_type);
}

static void reduce_deferred_arrows(ast_t** astp, pass_opt_t* opt)
{
  ast_t* ast = *astp;

  if(ast_id(ast) == TK_ARROW)
  {
    if(!viewpoint_arrow_ready_to_reduce(ast))
      return;

    ast_t* left = ast_child(ast);
    reduce_deferred_arrows(&left, opt);
    reify_arrow(astp, opt);
    return;
  }

  if(!viewpoint_defers_arrow_container(ast))
    return;

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    reduce_deferred_arrows(&child, opt);
    child = ast_sibling(child);
  }
}

ast_t* reify_typeparamref_typearg(ast_t* ref, ast_t* typearg, pass_opt_t* opt)
{
  // Replay the reference's recorded capability changes on the type argument.
  // A type argument that is itself a type parameter reference gets the
  // changes after its own.
  ast_t* converted = NULL;

  if(!cap_series_empty(ref))
  {
    converted = typeparam_apply_series(typearg, ref, opt);
    typearg = converted;
  }

  // typeparam_apply_series computed final ephemerality for trailing views.
  if(cap_series_ends_in_view(ref))
    return typearg;

  ast_t* modified = apply_modifier(typearg, type_eph(ref), opt);

  if((converted != NULL) && (modified != converted))
    ast_free_unattached(converted);

  return modified;
}

static void reify_typeparamref(pass_opt_t* opt, ast_t** astp, ast_t* typeparams,
  ast_t* typeargs, bool defer_arrow)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_TYPEPARAMREF);

  ast_t* typearg = find_typearg(ast, typeparams, typeargs);
  if (typearg == NULL)
    return;

  // Reduce any deferred TK_ARROW inside the type argument before entering a
  // non-deferred position (such as nominal typeargs) or applying a capability
  // series or bare modifier.
  ast_t* reduced = NULL;

  if((!defer_arrow || !cap_series_empty(ast) || (type_eph(ast) != TK_NONE)) &&
    type_has_deferred_arrow(typearg))
  {
    reduced = ast_dup(typearg);
    reduce_deferred_arrows(&reduced, opt);
    typearg = reduced;
  }

  ast_t* r_type = reify_typeparamref_typearg(ast, typearg, opt);
  ast_replace(astp, r_type);

  if((reduced != NULL) && (reduced != r_type))
    ast_free_unattached(reduced);
}

static void reify_reference(ast_t** astp, ast_t* typeparams, ast_t* typeargs)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_REFERENCE);

  ast_t* typearg = find_typearg(ast, typeparams, typeargs);
  if (typearg == NULL)
    return;

  ast_setid(ast, TK_TYPEREF);
  ast_add(ast, ast_from(ast, TK_NONE));    // 1st child: module reference
  ast_append(ast, ast_from(ast, TK_NONE)); // 3rd child: type args
  ast_settype(ast, typearg);
}


const char* find_dangling_default_ref(ast_t* ast, ast_t* typeparams,
  size_t pos)
{
  if(ast == NULL)
    return NULL;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* ref_def = typeparam_root((ast_t*)ast_data(ast));
    ast_t* tp = ast_child(typeparams);
    size_t j = 0;

    while(tp != NULL)
    {
      if(j >= pos)
      {
        ast_t* tp_root = typeparam_root(tp);
        if(ref_def == tp_root)
          return ast_name(ast_child(tp));
      }
      tp = ast_sibling(tp);
      j++;
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    const char* name = find_dangling_default_ref(child, typeparams, pos);
    if(name != NULL)
      return name;
  }

  return NULL;
}

// Reify a type parameter's default against the type arguments decided so far.
// Sibling references in the default must already be TK_TYPEPARAMREF nodes
// (via resolve_default_typeargs) so that reify() can substitute them.
ast_t* reify_default(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs_so_far, pass_opt_t* opt)
{
  ast_t* defarg = ast_childidx(typeparam, 2);

  if(ast_id(defarg) == TK_NONE)
    return NULL;

  return reify(defarg, typeparams, typeargs_so_far, opt, true);
}

bool defaults_supply_all_typeargs(ast_t* typeparams, pass_opt_t* opt)
{
  ast_t* typeargs = ast_from(typeparams, TK_NONE);
  bool ok = reify_defaults(typeparams, typeargs, false, opt);
  ast_free_unattached(typeargs);
  return ok;
}

bool reify_defaults(ast_t* typeparams, ast_t* typeargs, bool errors,
  pass_opt_t* opt)
{
  pony_assert(
    (ast_id(typeparams) == TK_TYPEPARAMS) ||
    (ast_id(typeparams) == TK_NONE)
    );
  pony_assert(
    (ast_id(typeargs) == TK_TYPEARGS) ||
    (ast_id(typeargs) == TK_NONE)
    );

  size_t param_count = ast_childcount(typeparams);
  size_t arg_count = ast_childcount(typeargs);

  if(param_count == arg_count)
    return true;

  if(param_count < arg_count)
  {
    if(errors)
    {
      ast_error(opt->check.errors, typeargs, "too many type arguments");
      ast_error_continue(opt->check.errors, typeparams, "definition is here");
    }

    return false;
  }

  // Pick up default type arguments if they exist.
  ast_setid(typeargs, TK_TYPEARGS);
  ast_t* typeparam = ast_childidx(typeparams, arg_count);

  while(typeparam != NULL)
  {
    ast_t* defarg = ast_childidx(typeparam, 2);

    const char* dangling = find_dangling_default_ref(defarg, typeparams,
      arg_count);

    if(dangling != NULL)
    {
      if(errors)
      {
        ast_error(opt->check.errors, typeargs, "not enough type arguments");
        ast_error_continue(opt->check.errors, defarg,
          "default refers to type parameter %s", dangling);
      }

      return false;
    }

    ast_t* reified = reify_default(typeparam, typeparams, typeargs, opt);

    if(reified == NULL)
      break;

    ast_append(typeargs, reified);
    typeparam = ast_sibling(typeparam);
    arg_count++;
  }

  if(typeparam != NULL)
  {
    if(errors)
    {
      ast_error(opt->check.errors, typeargs, "not enough type arguments");
      ast_error_continue(opt->check.errors, typeparams, "definition is here");
    }

    return false;
  }

  return true;
}

static bool written_same_type(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_written_same(a, b);
}

bool type_written_same(ast_t* a, ast_t* b)
{
  if(ast_id(a) != ast_id(b))
    return false;

  switch(ast_id(a))
  {
    case TK_ID:
      return ast_name(a) == ast_name(b);

    case TK_NOMINAL:
    {
      // The same definition with the same arguments and capability, however
      // its module was named where it was written. An ephemeral val, box or
      // tag is the same type as the plain one.
      if((ast_data(a) != ast_data(b)) ||
        !type_written_same(ast_childidx(a, 2), ast_childidx(b, 2)) ||
        (type_cap(a) != type_cap(b)))
        return false;

      switch(type_cap(a))
      {
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
          return true;

        default:
          return type_eph(a) == type_eph(b);
      }
    }

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      // The name alone does not identify the definition: two type
      // parameters, or two aliases from different modules, can share a
      // name.
      if(ast_data(a) != ast_data(b))
        return false;
      break;

    case TK_ARROW:
      if(!viewpoint_arrow_same_marks(a, b, written_same_type, NULL))
        return false;
      break;

    case TK_CAPENTRY:
      // A type parameter's recorded changes are part of the type: two
      // references to it with different changes are different types.
      return cap_entry_same(a, b);

    default: {}
  }

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!type_written_same(ca, cb))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

// A member's unfold, or NULL if the member is not an alias reference. A
// reference whose unfold is being produced, as `T` is while `type T is G[T]`
// unfolds through `G`'s body, is compared as written, the same way
// type_written_same compares an alias reference nested inside a member. The
// answer is the same as with the unfold: that unfold contains the union being
// built, so it can't be the same type as one of the union's members.
static ast_t* unfold_member(ast_t* member)
{
  if((ast_id(member) != TK_TYPEALIASREF) || typealias_unfolding(member))
    return NULL;

  return typealias_unfold(member);
}

// Whether two members of a union or intersection are the same type, looking
// through an alias reference on either side. A type written with an alias
// reaches reify either with the reference still in it or with it unfolded,
// depending on the path, so a comparison that stopped at the reference would
// keep a member on one path and drop it on the other.
static bool same_member(ast_t* a, ast_t* b)
{
  ast_t* ua = unfold_member(a);
  ast_t* ub = unfold_member(b);

  bool same = type_written_same((ua != NULL) ? ua : a, (ub != NULL) ? ub : b);

  if(ua != NULL)
    ast_free_unattached(ua);

  if(ub != NULL)
    ast_free_unattached(ub);

  return same;
}

// Whether this reification replaced a member of a union or intersection: a
// type parameter by its type argument, a non-deferred viewpoint by its
// reduction, or a renaming alias by the type it renames.
static bool is_substituted(ast_t* member, ast_t** before, size_t index,
  size_t count)
{
  return (index < count) && (before[index] != NULL) &&
    (before[index] != member);
}

// Append `m` to `to` unless a member already there is the same type and one
// of the two is a substituted type argument.
static void append_member(ast_t* to, ast_t* m, bool m_subst,
  bool* subst, size_t* count)
{
  size_t i = 0;

  for(ast_t* e = ast_child(to); e != NULL; e = ast_sibling(e), i++)
  {
    if((m_subst || subst[i]) && same_member(m, e))
      return;
  }

  ast_append(to, m);
  subst[(*count)++] = m_subst;
}

// A type argument that is a union, put in place of a member of a union, makes
// a nested union equal to the flat one, and the same type argument for two
// members, or for a member written beside it, repeats a member. Keep what a
// substitution makes flat and without repeats, so instantiations that put
// (A | None) in place of A again and again reach the same type instead of
// growing, and (A | B) with U8 for both is U8.
//
// Only what the reification replaced changes: a nested union or repeated
// member written in the source stays as written. Other paths reach the same
// type without reifying it, and they must name the same type. A viewpoint
// that an alias body keeps for a capability (flatten_arrow) is reduced here,
// where the flatten pass would have reduced and flattened it.
static void flatten_substituted(ast_t** astp, ast_t** before, size_t count)
{
  ast_t* ast = *astp;
  bool changes = false;
  size_t index = 0;

  for(ast_t* m = ast_child(ast); m != NULL; m = ast_sibling(m), index++)
  {
    if(is_substituted(m, before, index, count) && (ast_id(m) == ast_id(ast)))
    {
      changes = true;
      break;
    }
  }

  if(!changes)
  {
    index = 0;

    for(ast_t* m = ast_child(ast); (m != NULL) && !changes;
      m = ast_sibling(m), index++)
    {
      size_t j = 0;

      for(ast_t* e = ast_child(ast); e != m; e = ast_sibling(e), j++)
      {
        if((is_substituted(m, before, index, count) ||
          is_substituted(e, before, j, count)) && same_member(m, e))
        {
          changes = true;
          break;
        }
      }
    }
  }

  if(!changes)
    return;

  size_t cap = 0;
  index = 0;

  for(ast_t* m = ast_child(ast); m != NULL; m = ast_sibling(m), index++)
  {
    if(is_substituted(m, before, index, count) && (ast_id(m) == ast_id(ast)))
      cap += ast_childcount(m);
    else
      cap++;
  }

  bool* subst = (bool*)ponyint_pool_alloc_size(cap * sizeof(bool));
  size_t n = 0;
  ast_t* flat = ast_from(ast, ast_id(ast));
  index = 0;

  for(ast_t* m = ast_child(ast); m != NULL; m = ast_sibling(m), index++)
  {
    bool m_subst = is_substituted(m, before, index, count);

    if(m_subst && (ast_id(m) == ast_id(ast)))
    {
      for(ast_t* c = ast_child(m); c != NULL; c = ast_sibling(c))
        append_member(flat, c, true, subst, &n);
    } else {
      append_member(flat, m, m_subst, subst, &n);
    }
  }

  ponyint_pool_free_size(cap * sizeof(bool), subst);

  // Not a parameter, because unfolding an alias can unfold other aliases
  // through functions that don't know why, and they have to keep them too.
  bool keep = (ast_id(flat) == TK_ISECTTYPE) && typealias_keeping_isects();

  if((ast_childcount(flat) == 1) && !keep)
  {
    ast_t* only = ast_dup(ast_child(flat));
    ast_free(flat);
    flat = only;
  }

  ast_replace(astp, flat);
}

// Whether this reification replaces a type parameter reference in `ast`.
static bool has_substituted_typeparam(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs)
{
  if((ast_id(ast) == TK_TYPEPARAMREF) &&
    (find_typearg(ast, typeparams, typeargs) != NULL))
    return true;

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(has_substituted_typeparam(c, typeparams, typeargs))
      return true;
  }

  return false;
}

// Whether this reification replaces `ast`, a reference to a renaming alias
// such as `Id[X]` whose type arguments it substitutes, by the type argument
// the reference renames. Repeated instantiations that put `Id[A]` in place of
// `A` then reach the same type instead of growing, as `Id[Id[A]]` and
// `Id[Id[Id[A]]]` would. A union or intersection member replaced this way is
// flattened like a substituted type parameter.
static bool renamed_by(ast_t* ast, ast_t* typeparams, ast_t* typeargs)
{
  return (ast_id(ast) == TK_TYPEALIASREF) &&
    (typealias_ref_renames(ast) != SIZE_MAX) &&
    has_substituted_typeparam(ast_childidx(ast, 1), typeparams, typeargs);
}

static void reify_ast_impl(ast_t** astp, ast_t* typeparams, ast_t* typeargs,
  bool defer_arrow, pass_opt_t* opt);

typedef struct reify_env_t
{
  ast_t* typeparams;
  ast_t* typeargs;
  pass_opt_t* opt;
} reify_env_t;

// Substitute into a view context's types with arrows deferred, as into the
// arrow's right side.
static void reify_ctx_type(ast_t** typep, bool is_leaf, void* env)
{
  (void)is_leaf;
  reify_env_t* e = (reify_env_t*)env;
  reify_ast_impl(typep, e->typeparams, e->typeargs, true, e->opt);
}

static void reify_ast_impl(ast_t** astp, ast_t* typeparams, ast_t* typeargs,
  bool defer_arrow, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  ast_t* child = ast_child(ast);

  // For a union or intersection, the members that are type parameters or
  // viewpoints, so that flatten_substituted can tell which members this
  // reification replaced. When defer_arrow is false, reify_arrow reduces
  // viewpoints, including those kept by flatten_arrow for alias capabilities
  // or enclosing arrows.
  bool is_typeexpr = (ast_id(ast) == TK_UNIONTYPE) ||
    (ast_id(ast) == TK_ISECTTYPE);
  size_t count = 0;
  ast_t** before = NULL;

  if(is_typeexpr)
  {
    for(ast_t* m = child; m != NULL; m = ast_sibling(m))
    {
      if((ast_id(m) == TK_TYPEPARAMREF) || (ast_id(m) == TK_ARROW) ||
        renamed_by(m, typeparams, typeargs))
      {
        count = ast_childcount(ast);
        break;
      }
    }
  }

  bool rename = renamed_by(ast, typeparams, typeargs);

  if(count > 0)
  {
    before = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
    size_t i = 0;

    for(ast_t* m = child; m != NULL; m = ast_sibling(m), i++)
    {
      before[i] = ((ast_id(m) == TK_TYPEPARAMREF) ||
        (ast_id(m) == TK_ARROW) ||
        renamed_by(m, typeparams, typeargs)) ? m : NULL;
    }
  }

  if(ast_id(ast) == TK_ARROW)
  {
    // Defer inner TK_ARROW reductions on the right side so the outermost
    // arrow adapts them top-down.
    ast_t* left = child;
    ast_t* right = ast_sibling(left);
    ast_t* alias = (ast_id(left) == TK_TYPEALIASREF) ? ast_dup(left) : NULL;
    reify_ast_impl(&left, typeparams, typeargs, false, opt);

    // A left side that reification replaced, by substitution or by rebuilding
    // an inner arrow, is the compiler's, and so is what an alias stands for
    // once reification has changed its type arguments in place. A left side
    // copied unchanged stays unmarked, so the flatten pass still checks it.
    if((left != child) ||
      ((alias != NULL) && !type_written_same(alias, left)))
      ast_arrow_mark_provenance(*astp);

    ast_free_unattached(alias);

    reify_ast_impl(&right, typeparams, typeargs, true, opt);

    reify_env_t env = {typeparams, typeargs, opt};
    viewpoint_ctx_each_type(ast, reify_ctx_type, &env);
  } else {
    bool child_defer = defer_arrow && viewpoint_defers_arrow_container(ast);

    while(child != NULL)
    {
      reify_ast_impl(&child, typeparams, typeargs, child_defer, opt);
      child = ast_sibling(child);
    }
  }

  // The type of a type parameter is the constraint it was declared with, which
  // substitution doesn't change (typeparam_written_constraint).
  ast_t* type = (ast_id(ast) != TK_TYPEPARAM) ? ast_type(ast) : NULL;

  if(type != NULL)
    reify_ast_impl(&type, typeparams, typeargs, false, opt);

  switch(ast_id(ast))
  {
    case TK_TYPEPARAMREF:
      reify_typeparamref(opt, astp, typeparams, typeargs, defer_arrow);
      break;

    case TK_ARROW:
      if(!defer_arrow)
        reify_arrow(astp, opt);
      break;

    case TK_REFERENCE:
      reify_reference(astp, typeparams, typeargs);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // With no member a type parameter or a viewpoint, none was replaced.
      if(before != NULL)
        flatten_substituted(astp, before, count);
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* renamed = rename ? typealias_unrename(ast) : NULL;

      if(renamed != NULL)
        ast_replace(astp, renamed);
      break;
    }

    default: {}
  }

  if(before != NULL)
    ponyint_pool_free_size(count * sizeof(ast_t*), before);
}

static ast_t* reify_impl(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  bool defer_arrow, pass_opt_t* opt, bool duplicate)
{
  (void)opt;
  pony_assert(
    (ast_id(typeparams) == TK_TYPEPARAMS) ||
    (ast_id(typeparams) == TK_NONE)
    );
  pony_assert(
    (ast_id(typeargs) == TK_TYPEARGS) ||
    (ast_id(typeargs) == TK_NONE)
    );

  ast_t* r_ast;
  if(duplicate)
    r_ast = ast_dup(ast);
  else
    r_ast = ast;

  reify_ast_impl(&r_ast, typeparams, typeargs, defer_arrow, opt);
  return r_ast;
}

ast_t* reify(ast_t* ast, ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt,
  bool duplicate)
{
  return reify_impl(ast, typeparams, typeargs, false, opt, duplicate);
}

ast_t* reify_defer_arrows(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate)
{
  return reify_impl(ast, typeparams, typeargs, true, opt, duplicate);
}

// Point the references to `root` in `ast` at `alpha`.
static void rename_typeparam_refs(ast_t* ast, ast_t* root, ast_t* alpha)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);
    if((def != NULL) && (typeparam_root(def) == root))
      ast_setdata(ast, alpha);
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    rename_typeparam_refs(c, root, alpha);
}

// Whether `type` refers to a type parameter in `roots`, a list of type
// parameters or of references to them. A copy of a type parameter and a
// narrowed one also refer to what their constraints refer to.
static bool mentions_typeparams(ast_t* type, ast_t* roots, astlist_t** seen)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* root = (def != NULL) ? typeparam_root(def) : NULL;

    // What an iftype condition says about a type parameter is in the
    // constraint of the narrowed one.
    if((def != root) && !astlist_find(*seen, def))
    {
      *seen = astlist_push(*seen, def);

      if(mentions_typeparams(ast_childidx(def, 1), roots, seen))
        return true;
    }

    for(ast_t* r = ast_child(roots); (root != NULL) && (r != NULL);
      r = ast_sibling(r))
    {
      ast_t* r_def = (ast_id(r) == TK_TYPEPARAM) ? r : (ast_t*)ast_data(r);

      if(typeparam_root(r_def) == root)
        return true;
    }

    if((root != NULL) && (program_alpha_origin(root) != NULL) &&
      !astlist_find(*seen, root))
    {
      *seen = astlist_push(*seen, root);

      if(mentions_typeparams(ast_childidx(root, 1), roots, seen))
        return true;
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(mentions_typeparams(c, roots, seen))
      return true;
  }

  return false;
}

static bool mentions_any(ast_t* type, ast_t* roots)
{
  if((type == NULL) || (ast_id(roots) == TK_NONE))
    return false;

  astlist_t* seen = NULL;
  bool r = mentions_typeparams(type, roots, &seen);
  astlist_free(seen);
  return r;
}

// Whether `type` refers to a copy of a type parameter, other than to one of
// `own`.
static bool mentions_other_copy(ast_t* type, ast_t* own)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (program_alpha_origin(typeparam_root((ast_t*)ast_data(type))) != NULL) &&
    (typeparam_root_index(own, typeparam_root((ast_t*)ast_data(type))) < 0))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(mentions_other_copy(c, own))
      return true;
  }

  return false;
}

// Whether the constraints in `typeparams` are the ones in the source.
static bool has_source_constraints(ast_t* typeparams)
{
  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    if(!type_assume_same(ast_childidx(tp, 1),
      ast_childidx(typeparam_root(tp), 1), true))
      return false;
  }

  return true;
}

// The type parameter that a copy's constraint names in place of `def`. The
// program keeps the copy after a comparison ends, so the constraint can't name
// a type parameter that the comparison made for itself. It names the root of
// that one instead. The root can still be freed before the copy, if its method
// isn't attached to a type. The constraint is then only read for the addresses
// in it (copies_have_constraints).
static ast_t* lasting_typeparam(ast_t* def)
{
  return typeparam_is_temporary(def) ? typeparam_root(def) : def;
}

static void name_lasting_typeparams(ast_t* ast)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
    ast_setdata(ast, lasting_typeparam((ast_t*)ast_data(ast)));

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    name_lasting_typeparams(c);
}

static void set_copy_caps(ast_t* type)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (program_alpha_origin((ast_t*)ast_data(type)) != NULL))
    typeparam_set_cap(type);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    set_copy_caps(c);
}

// The constraint of `tp` for a copy of it, where the references to its
// siblings `own` are references to the copies `typeargs`.
static ast_t* copied_constraint(ast_t* tp, ast_t* own, ast_t* typeargs)
{
  ast_t* constraint = ast_dup(ast_childidx(tp, 1));
  name_lasting_typeparams(constraint);
  ast_t* arg = ast_child(typeargs);

  for(ast_t* o = ast_child(own); o != NULL; o = ast_sibling(o))
  {
    rename_typeparam_refs(constraint, typeparam_root(o), (ast_t*)ast_data(arg));
    arg = ast_sibling(arg);
  }

  set_copy_caps(constraint);
  return constraint;
}

// For type_assume_hash: a constraint of one of `own` has the same hash as that
// of its copy.
static uint64_t hash_own_ref(ast_t* ref, void* own)
{
  ast_t* def = lasting_typeparam((ast_t*)ast_data(ref));
  int index = typeparam_root_index((ast_t*)own, typeparam_root(def));
  return (index >= 0) ? (uint64_t)index : (uint64_t)(uintptr_t)def;
}

// Whether the copies `typeargs` have the constraints of `own`.
static bool copies_have_constraints(ast_t* typeargs, ast_t* own)
{
  ast_t* arg = ast_child(typeargs);
  bool same = true;

  for(ast_t* tp = ast_child(own); same && (tp != NULL); tp = ast_sibling(tp))
  {
    ast_t* constraint = copied_constraint(tp, own, typeargs);
    same = type_assume_same(constraint, ast_childidx((ast_t*)ast_data(arg), 1),
      true);
    ast_free_unattached(constraint);
    arg = ast_sibling(arg);
  }

  return same;
}

// The number of types that must not mention a method's own type parameters: the
// types the method is filled in for, the type it's compared with, and the two
// types of the outermost subtype check (type_assume_outermost).
#define AVOID_COUNT 5

static bool avoided(ast_t** avoid, ast_t* roots)
{
  for(size_t i = 0; i < AVOID_COUNT; i++)
  {
    if(mentions_any(avoid[i], roots))
      return true;
  }

  return false;
}

// The type arguments that refer to copies of `own`, the type parameters of a
// method or a type, with the constraints in `own`. No type in `avoid` mentions
// the copies.
static ast_t* typeparam_copies(ast_t* own, ast_t** avoid)
{
  size_t hash = 0;

  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
    hash = (hash * 31) +
      (size_t)type_assume_hash(ast_childidx(tp, 1), hash_own_ref, own);

  ast_t* first = typeparam_source(ast_child(own));

  for(const typeparam_copies_t* c = program_typeparam_copies(first, hash);
    c != NULL; c = c->next)
  {
    ast_t* typeargs = c->typeargs;

    if(copies_have_constraints(typeargs, own) && !avoided(avoid, typeargs))
      return typeargs;
  }

  // The program keeps these for longer than own can exist.
  ast_t* typeargs = ast_from(own, TK_TYPEARGS);
  ast_set_scope(typeargs, NULL);

  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* source = typeparam_source(tp);
    pony_assert(!typeparam_is_temporary(source));
    ast_t* copy = program_copy_typeparam(source);
    typeparam_record_written(copy, typeparam_written_constraint(source));

    ast_t* id = ast_child(tp);
    BUILD(ref, tp, NODE(TK_TYPEPARAMREF, TREE(id) NONE NONE));
    ast_setdata(ref, copy);

    // The result type of a lambda can come from here, and the lambda goes
    // through the passes again. They have nothing to do in this.
    ast_pass_record(ref, PASS_EXPR);
    ast_pass_record(ast_childidx(ref, 1), PASS_EXPR);
    ast_append(typeargs, ref);
  }

  ast_t* arg = ast_child(typeargs);

  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* constraint = ast_childidx((ast_t*)ast_data(arg), 1);
    ast_replace(&constraint, copied_constraint(tp, own, typeargs));
    arg = ast_sibling(arg);
  }

  // The capability of a reference comes from the constraint of the copy, and
  // that can be a reference to another copy.
  for(ast_t* a = ast_child(typeargs); a != NULL; a = ast_sibling(a))
  {
    set_copy_caps(ast_childidx((ast_t*)ast_data(a), 1));
    set_copy_caps(a);
  }

  program_add_typeparam_copies(first, hash, typeargs);
  return typeargs;
}

// Whether a constraint of one of `own` grows at each step of a recursive check.
// `B[Z]` does, where `Z` is a copy from an earlier step. So does a type
// parameter with a constraint like that, and `Z^`, because it doesn't have the
// constraint of `Z`.
static bool is_growing_constraint(ast_t* constraint, ast_t* own)
{
  astlist_t* path = NULL;
  bool ends = true;

  while(ends && is_plain_typeparamref(constraint))
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(constraint));

    // The caller looks at the constraint of each of `own`.
    ends = (typeparam_root_index(own, root) < 0) && !astlist_find(path, root);
    path = astlist_push(path, root);
    constraint = ast_childidx(root, 1);
  }

  astlist_free(path);
  return ends && mentions_other_copy(constraint, own);
}

// The type arguments `typeargs`, with a copy of the receiver's type parameter
// in place of each one that mentions a copy from an earlier step.
static ast_t* bounded_typeargs(ast_t* own, ast_t* typeparams, ast_t* typeargs,
  ast_t** avoid)
{
  ast_t* bounded = ast_dup(typeargs);
  ast_t* copy = ast_child(typeparam_copies(typeparams, avoid));
  ast_t* arg = ast_child(bounded);

  while(arg != NULL)
  {
    if(mentions_other_copy(arg, own))
      ast_replace(&arg, ast_dup(copy));

    arg = ast_sibling(arg);
    copy = ast_sibling(copy);
  }

  return bounded;
}

// A check with constraints that grow never meets the same pair again. So fill
// in the constraint from `declared` with copies of the receiver's type
// parameters instead. What holds for every type argument also holds for the
// one that grows.
// A chain of type parameters that ends in another constraint doesn't need that:
// see is_renaming in subtype.c.
static ast_t* bound_growing_constraints(ast_t* own, ast_t* declared,
  ast_t* typeparams, ast_t* typeargs, ast_t** avoid, pass_opt_t* opt)
{
  ast_t* bounded = ast_dup(own);
  ast_t* b_typeargs = NULL;
  ast_t* b = ast_child(bounded);
  ast_t* d = ast_child(declared);

  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
  {
    if(is_growing_constraint(ast_childidx(tp, 1), own))
    {
      if(b_typeargs == NULL)
        b_typeargs = bounded_typeargs(own, typeparams, typeargs, avoid);

      ast_t* constraint = ast_childidx(b, 1);
      ast_replace(&constraint, reify(ast_childidx(d, 1), typeparams, b_typeargs,
        opt, true));
    }

    b = ast_sibling(b);
    d = ast_sibling(d);
  }

  ast_free_unattached(b_typeargs);
  return bounded;
}

// Make a filled in method declare the copies that `typeargs` refers to.
static ast_t* declare_copies(ast_t* r_ast, ast_t* typeargs, pass_opt_t* opt)
{
  r_ast = reify(r_ast, ast_childidx(r_ast, 2), typeargs, opt, false);
  ast_t* arg = ast_child(typeargs);

  for(ast_t* tp = ast_child(ast_childidx(r_ast, 2)); tp != NULL;
    tp = ast_sibling(tp))
  {
    ast_setdata(tp, ast_data(arg));
    arg = ast_sibling(arg);
  }

  return r_ast;
}

// `this` is filled in before the type parameters, because a type argument can
// have a `this` of its own. But `thistype` can also name one of `typeparams`:
// in a method of `I[T: I[C]]`, a call on a `T` finds the method of `I[C]`. The
// `T` that takes the place of `this` has to stay. So this makes `r_ast` refer
// to copies of the type parameters, and returns a list of those to use in place
// of `typeparams`. The caller frees it. NULL if `typeparams` will do.
static ast_t* keep_thistype_apart(ast_t** r_ast, ast_t* typeparams,
  ast_t* typeargs, ast_t* thistype, pass_opt_t* opt)
{
  if((thistype == NULL) || (typeparams == NULL) ||
    !mentions_any(thistype, typeparams) || !type_contains_thistype(*r_ast))
    return NULL;

  ast_t* avoid[AVOID_COUNT] = {typeargs, thistype, NULL, NULL, NULL};
  ast_t* copies = typeparam_copies(typeparams, avoid);
  *r_ast = reify(*r_ast, typeparams, copies, opt, false);

  ast_t* apart = reify(typeparams, typeparams, copies, opt, true);
  ast_t* copy = ast_child(copies);

  for(ast_t* tp = ast_child(apart); tp != NULL; tp = ast_sibling(tp))
  {
    ast_setdata(tp, ast_data(copy));
    copy = ast_sibling(copy);
  }

  return apart;
}

// Fill in `this` and the type arguments of the type. reify_receiver does the
// same steps for a method that has type parameters.
static ast_t* reify_type(ast_t* r_ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* thistype, pass_opt_t* opt)
{
  ast_t* apart = keep_thistype_apart(&r_ast, typeparams, typeargs, thistype,
    opt);

  if(thistype != NULL)
    r_ast = viewpoint_replacethis(r_ast, thistype, false, opt);

  if(typeparams != NULL)
    r_ast = reify(r_ast, (apart != NULL) ? apart : typeparams, typeargs, opt,
      false);

  ast_free_unattached(apart);
  return r_ast;
}

static __pony_thread_local size_t bounded_methods = 0;

size_t reify_bounded_methods(void)
{
  return bounded_methods;
}

// Fill in `r_ast`, a copy of a method, with the receiver's type arguments and
// `thistype`. The result declares no type parameter that `other` mentions. Sets
// `*renamed` if the result declares copies.
static ast_t* reify_receiver(ast_t* r_ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* thistype, ast_t* other, bool* renamed, pass_opt_t* opt)
{
  *renamed = false;
  ast_t* own = ast_childidx(r_ast, 2);

  if(ast_id(own) == TK_NONE)
    return reify_type(r_ast, typeparams, typeargs, thistype, opt);

  ast_t* avoid[AVOID_COUNT] = {typeargs, thistype, other, NULL, NULL};
  type_assume_outermost(TYPE_ASSUME_SUBTYPE, &avoid[3], &avoid[4]);

  if(avoided(avoid, own))
  {
    r_ast = declare_copies(r_ast, typeparam_copies(own, avoid), opt);
    *renamed = true;
  }

  ast_t* apart = keep_thistype_apart(&r_ast, typeparams, typeargs, thistype,
    opt);

  if(apart != NULL)
    typeparams = apart;

  if(thistype != NULL)
    r_ast = viewpoint_replacethis(r_ast, thistype, false, opt);

  if(typeparams == NULL)
    return r_ast;

  own = ast_childidx(r_ast, 2);

  // Only a type argument can bring in a copy from an earlier step.
  ast_t* declared = mentions_other_copy(typeargs, own) ? ast_dup(own) : NULL;

  r_ast = reify(r_ast, typeparams, typeargs, opt, false);
  own = ast_childidx(r_ast, 2);

  if(!has_source_constraints(own))
  {
    bounded_methods++;
    ast_t* bounded = NULL;

    if(declared != NULL)
      bounded = bound_growing_constraints(own, declared, typeparams, typeargs,
        avoid, opt);

    r_ast = declare_copies(r_ast,
      typeparam_copies((bounded != NULL) ? bounded : own, avoid), opt);
    ast_free_unattached(bounded);
    *renamed = true;
  }

  ast_free_unattached(declared);
  ast_free_unattached(apart);
  return r_ast;
}

ast_t* reify_method_def(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  return reify_method_def_apart(ast, typeparams, typeargs, NULL, opt);
}

ast_t* reify_method_def_apart(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* other, pass_opt_t* opt)
{
  switch(ast_id(ast))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      break;

    default:
      pony_assert(false);
  }

  // Duplicate everything except the body and docstring (children 7-8).
  bool dup_child[9] = {true, true, true, true, true, true, true, false, false};
  ast_t* r_ast = ast_dup_partial(ast, dup_child, true, true, true);

  // The method's own type arguments replace its type parameters.
  if(typeparams == ast_childidx(ast, 2))
    return reify(r_ast, typeparams, typeargs, opt, false);

  bool renamed;
  return reify_receiver(r_ast, typeparams, typeargs, NULL, other, &renamed,
    opt);
}

ast_t* typeargs_naming_typeparams(ast_t* typeparams)
{
  BUILD(typeargs, typeparams, NODE(TK_TYPEARGS));

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* id = ast_child(tp);
    BUILD(typearg, tp, NODE(TK_TYPEPARAMREF, TREE(id) NONE NONE));

    // A reified method's type parameters are copies, whose symbol table
    // still binds each name to the original parameter, which its signature
    // refers to.
    ast_t* def = ast_get(tp, ast_name(id), NULL);

    // Unless the method declares renamed copies (declare_copies): its
    // parameter's data is then the renamed copy, which is its own data and
    // in no tree, and its signature refers to that.
    ast_t* alpha = (ast_t*)ast_data(tp);
    if((alpha != NULL) && (alpha != tp) && (ast_data(alpha) == alpha) &&
      (ast_parent(alpha) == NULL))
      def = alpha;

    ast_setdata(typearg, def);
    typeparam_set_cap(typearg);
    ast_append(typeargs, typearg);
  }

  return typeargs;
}

deferred_reification_t* deferred_reify_new(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs, ast_t* thistype)
{
  pony_assert(((typeparams != NULL) && (typeargs != NULL)) ||
    ((typeparams == NULL) && (typeargs == NULL)));

  deferred_reification_t* deferred = POOL_ALLOC(deferred_reification_t);

  deferred->ast = ast;
  deferred->type_typeparams = ast_dup(typeparams);
  deferred->type_typeargs = ast_dup(typeargs);
  deferred->thistype = ast_dup(thistype);
  deferred->method_typeparams = NULL;
  deferred->method_typeargs = NULL;

  return deferred;
}

void deferred_reify_add_method_typeparams(deferred_reification_t* deferred,
  ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt)
{
  pony_assert((deferred->method_typeparams == NULL) &&
    (deferred->method_typeargs == NULL));

  pony_assert(((typeparams != NULL) && (typeargs != NULL)) ||
    ((typeparams == NULL) && (typeargs == NULL)));

  if(typeparams == NULL)
    return;

  ast_t* r_typeparams = ast_dup(typeparams);
  deferred->method_typeargs = ast_dup(typeargs);

  r_typeparams = reify_type(r_typeparams, deferred->type_typeparams,
    deferred->type_typeargs, deferred->thistype, opt);

  deferred->method_typeparams = r_typeparams;
}

// Whether an intersection type that a program wrote can start with `type`: a
// trait, an interface or an intersection, directly or through an alias or a
// viewpoint.
static bool can_start_isect(ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
    return can_start_isect(ast_childidx(type, 1));

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);
    bool r = (unfolded != NULL) && can_start_isect(unfolded);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(type) == TK_ISECTTYPE)
    return true;

  if(ast_id(type) != TK_NOMINAL)
    return false;

  token_id def = ast_id((ast_t*)ast_data(type));
  return (def == TK_TRAIT) || (def == TK_INTERFACE);
}

// The inherited body of a trait's method can have the intersection of a type
// parameter and what an iftype condition says about it as the type of an
// expression. preserve_narrowed_constraint in traits.c makes it, with the type
// parameter first. With a machine word or a tuple as the type argument, a value
// of that intersection would be boxed, and a value of the type argument isn't.
// With a class, code generation can't make an object of the intersection. The
// branch only runs if the type argument meets the condition, so use the type
// argument, even if it isn't a subtype of the condition: `U64 val` meets
// `Any #any`. An intersection stays if the code can have declared it.
static void use_narrowed_typeargs(ast_t** astp)
{
  ast_t* ast = *astp;

  if((ast_id(ast) != TK_UNIONTYPE) && (ast_id(ast) != TK_ISECTTYPE))
    return;

  size_t count = ast_childcount(ast);
  ast_t** before = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  size_t i = 0;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    before[i++] = child;
    use_narrowed_typeargs(&child);
  }

  if(ast_id(ast) == TK_UNIONTYPE)
  {
    // The type argument can repeat a member, or be a union itself.
    flatten_substituted(astp, before, count);
  } else if(!can_start_isect(ast_child(ast))) {
    ast_replace(astp, ast_dup(ast_child(ast)));
  }

  ponyint_pool_free_size(count * sizeof(ast_t*), before);
}

ast_t* deferred_reify_keep_isects(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  ast_t* r_ast = ast_dup(ast);

  r_ast = reify_type(r_ast, deferred->type_typeparams,
    deferred->type_typeargs, deferred->thistype, opt);

  if(deferred->method_typeparams != NULL)
    r_ast = reify(r_ast, deferred->method_typeparams, deferred->method_typeargs,
      opt, false);

  return r_ast;
}

ast_t* deferred_reify(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  ast_t* r_ast = deferred_reify_keep_isects(deferred, ast, opt);
  use_narrowed_typeargs(&r_ast);
  return r_ast;
}

ast_t* deferred_reify_method_def(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  return deferred_reify_method_def_apart(deferred, ast, NULL, opt);
}

ast_t* deferred_reify_method_def_apart(deferred_reification_t* deferred,
  ast_t* ast, ast_t* other, pass_opt_t* opt)
{
  switch(ast_id(ast))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      break;

    default:
      pony_assert(false);
  }

  // Duplicate everything except the body and docstring (children 7-8).
  bool dup_child[9] = {true, true, true, true, true, true, true, false, false};
  ast_t* r_ast = ast_dup_partial(ast, dup_child, true, true, true);

  bool renamed;
  r_ast = reify_receiver(r_ast, deferred->type_typeparams,
    deferred->type_typeargs, deferred->thistype, other, &renamed, opt);

  // The method's own type arguments replace its renamed type parameters.
  if(deferred->method_typeparams != NULL)
    r_ast = reify(r_ast,
      renamed ? ast_childidx(r_ast, 2) : deferred->method_typeparams,
      deferred->method_typeargs, opt, false);

  return r_ast;
}

deferred_reification_t* deferred_reify_dup(deferred_reification_t* deferred)
{
  if(deferred == NULL)
    return NULL;

  deferred_reification_t* copy = POOL_ALLOC(deferred_reification_t);

  copy->ast = deferred->ast;
  copy->type_typeparams = ast_dup(deferred->type_typeparams);
  copy->type_typeargs = ast_dup(deferred->type_typeargs);
  copy->method_typeparams = ast_dup(deferred->method_typeparams);
  copy->method_typeargs = ast_dup(deferred->method_typeargs);
  copy->thistype = ast_dup(deferred->thistype);

  return copy;
}

deferred_reification_t* deferred_reify_dup_for(deferred_reification_t* deferred,
  ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt)
{
  deferred_reification_t* copy = deferred_reify_dup(deferred);
  ast_free_unattached(copy->method_typeparams);
  copy->method_typeparams = NULL;
  ast_free_unattached(copy->method_typeargs);
  copy->method_typeargs = NULL;

  if((typeargs != NULL) && (ast_id(typeparams) != TK_NONE))
    deferred_reify_add_method_typeparams(copy, typeparams, typeargs, opt);

  return copy;
}

void deferred_reify_free(deferred_reification_t* deferred)
{
  if(deferred != NULL)
  {
    ast_free_unattached(deferred->type_typeparams);
    ast_free_unattached(deferred->type_typeargs);
    ast_free_unattached(deferred->method_typeparams);
    ast_free_unattached(deferred->method_typeargs);
    ast_free_unattached(deferred->thistype);
    POOL_FREE(deferred_reification_t, deferred);
  }
}

bool typearg_meets_constraint(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, errorframe_t* errorf, pass_opt_t* opt)
{
  // Generic code relies on a concrete constraint capability for aliasing and
  // sendability, which capability subtyping doesn't keep: trn is a subtype
  // of box, but trn! is box, not trn. So the check is is_subtype_constraint
  // alone, which requires a concrete constraint capability to match exactly.
  ast_t* r_constraint = reify(ast_childidx(typeparam, 1), typeparams,
    typeargs, opt, true);
  bool ok = is_subtype_constraint(typearg, r_constraint, errorf, opt);
  ast_free_unattached(r_constraint);
  return ok;
}

bool typeargs_meet_constraints(ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  ast_t* typearg = ast_child(typeargs);

  for(ast_t* typeparam = ast_child(typeparams); typeparam != NULL;
    typeparam = ast_sibling(typeparam))
  {
    if(!typearg_meets_constraint(typeparam, typearg, typeparams, typeargs, NULL,
      opt))
      return false;

    typearg = ast_sibling(typearg);
  }

  return true;
}

bool typearg_concrete_if_required(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt)
{
  if(is_concrete(typearg))
    return true;

  if(is_constructable(typeparam))
    return false;

  return !admits_only_concrete(ast_childidx(typeparam, 1), opt) ||
    admits_only_concrete(typearg, opt);
}

bool explain_not_concrete(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      explain_not_constructable((ast_t*)ast_data(type), opt);
      return true;

    case TK_ARROW:
      return explain_not_concrete(ast_childidx(type, 1), opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool explained = explain_not_concrete(unfolded, opt);
      ast_free_unattached(unfolded);
      return explained;
    }

    default:
      return false;
  }
}

void report_typearg_not_concrete(ast_t* orig, ast_t* typeparam,
  ast_t* typearg, pass_opt_t* opt)
{
  ast_error(opt->check.errors, orig, "a constructable constraint can only be "
    "fulfilled by a concrete type argument");
  ast_error_continue(opt->check.errors, typearg, "argument: %s",
    ast_print_type(typearg, opt->strtab));
  ast_error_continue(opt->check.errors, typeparam, "constraint: %s",
    ast_print_type(ast_childidx(typeparam, 1), opt->strtab));

  explain_not_concrete(typearg, opt);
}

bool check_constraints(ast_t* orig, ast_t* typeparams, ast_t* typeargs,
  bool report_errors, pass_opt_t* opt)
{
  ast_t* typeparam = ast_child(typeparams);
  ast_t* typearg = ast_child(typeargs);

  while(typeparam != NULL)
  {
    if(is_bare(typearg, opt))
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, typearg,
          "a bare type cannot be used as a type argument");
      }

      return false;
    }

    // A type parameter can be a member of a union type, so a type argument
    // can't be a struct.
    if(type_union_member(typearg, opt) == UNION_MEMBER_STRUCT)
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, typearg,
          "a struct cannot be used as a type argument");
      }

      return false;
    }

    // `typearg` can be a type parameter whose constraint no type satisfies.
    // Constructive refutation treats that constraint as uninhabited, so it can
    // select a different specialization from the one that runs.
    ast_t* owner = ast_parent(typeparams);

    if(owner != NULL)
    {
      ast_t* tp_constraint = ast_childidx(typeparam, 1);
      ast_t* r_constraint = (ast_id(tp_constraint) != TK_NONE) ?
        reify(tp_constraint, typeparams, typeargs, opt, true) : NULL;
      bool bad_isect = guard_type_has_unsatisfiable_isect(typearg,
        r_constraint, opt);
      ast_free_unattached(r_constraint);

      if(bad_isect && guard_owner_involves_iftype_spec(owner, orig))
      {
        if(report_errors)
        {
          ast_error(opt->check.errors, typearg,
            "unsatisfiable or mixed-capability intersection '%s' cannot be "
            "used as a type argument for a type or method with iftype "
            "specializations", ast_print_type(typearg, opt->strtab));
        }

        return false;
      }
    }

    if(ast_id(typearg) == TK_TYPEPARAMREF)
    {
      ast_t* def = (ast_t*)ast_data(typearg);

      if(def == typeparam)
      {
        typeparam = ast_sibling(typeparam);
        typearg = ast_sibling(typearg);
        continue;
      }
    }

    ast_t* constraint = ast_childidx(typeparam, 1);
    errorframe_t info = NULL;

    if(!typearg_meets_constraint(typeparam, typearg, typeparams, typeargs,
      report_errors ? &info : NULL, opt))
    {
      if(report_errors)
      {
        ast_t* r_constraint = reify(constraint, typeparams, typeargs, opt,
          true);
        errorframe_t frame = NULL;
        ast_error_frame(&frame, orig,
          "type argument is outside its constraint");
        ast_error_frame(&frame, typearg,
          "argument: %s", ast_print_type(typearg, opt->strtab));
        ast_error_frame(&frame, typeparam,
          "constraint: %s", ast_print_type(r_constraint, opt->strtab));
        errorframe_append(&frame, &info);
        errorframe_report(&frame, opt->check.errors);
        ast_free_unattached(r_constraint);
      }

      return false;
    }

    if(!typearg_concrete_if_required(typeparam, typearg, opt))
    {
      if(report_errors)
        report_typearg_not_concrete(orig, typeparam, typearg, opt);

      return false;
    }

    typeparam = ast_sibling(typeparam);
    typearg = ast_sibling(typearg);
  }

  pony_assert(typeparam == NULL);
  pony_assert(typearg == NULL);
  return true;
}

bool check_nominal_constraints(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_NOMINAL);
  ast_t* def = (ast_t*)ast_data(ast);

  if(def == NULL)
    return false;

  // For a struct S, the methods of Array[S] have types such as
  // ArrayValues[S, ...], which is valid only when the compiler writes it.
  if(is_addressof_type(def, opt) || is_addressof_type(opt->check.frame->type,
    opt))
    return true;

  // Special case: don't check the constraint of a Pointer or an Array. These
  // builtin types have no constraint on their type parameter, and it is safe
  // to bind a struct as a type argument (which is not safe on any user defined
  // type, as that type might then be used for pattern matching).
  if(is_pointer(ast) || is_literal(ast, "Array"))
    return true;

  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ast, 2);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(is_nullable_pointer(ast))
  {
    // NullablePointer[A] must be bound to a struct.
    pony_assert(ast_childcount(typeargs) == 1);
    ast_t* typeparam = ast_child(typeparams);
    ast_t* typearg = ast_child(typeargs);
    bool ok = false;

    switch(ast_id(typearg))
    {
      case TK_NOMINAL:
      {
        ast_t* def = (ast_t*)ast_data(typearg);

        ok = (def != NULL) && (ast_id(def) == TK_STRUCT);
        break;
      }

      case TK_TYPEPARAMREF:
      {
        ast_t* def = (ast_t*)ast_data(typearg);

        ok = (def != NULL) && (def == typeparam);
        break;
      }

      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(typearg);

        if(unfolded != NULL)
        {
          if(ast_id(unfolded) == TK_NOMINAL)
          {
            ast_t* def = (ast_t*)ast_data(unfolded);
            ok = (def != NULL) && (ast_id(def) == TK_STRUCT);
          }

          ast_free_unattached(unfolded);
        }
        break;
      }

      default: {}
    }

    if(!ok)
    {
      ast_error(opt->check.errors, ast,
        "%s is not allowed: "
        "the type argument to NullablePointer must be a struct",
        ast_print_type(ast, opt->strtab));

      return false;
    }

    return true;
  }

  return check_constraints(typeargs, typeparams, typeargs, true, opt);
}

bool check_alias_ref_constraints(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_TYPEALIASREF);
  ast_t* def = (ast_t*)ast_data(ast);
  pony_assert(def != NULL);

  if(is_addressof_type(opt->check.frame->type, opt))
    return true;

  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ast, 1);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(type_has_deferred_arrow(typeargs))
  {
    ast_t* reduced_args = ast_dup(typeargs);
    ast_t* child = ast_child(reduced_args);

    while(child != NULL)
    {
      reduce_deferred_arrows(&child, opt);
      child = ast_sibling(child);
    }

    bool ok = check_constraints(typeargs, typeparams, reduced_args, true, opt);
    ast_free_unattached(reduced_args);
    return ok;
  }

  return check_constraints(typeargs, typeparams, typeargs, true, opt);
}
