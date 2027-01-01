#include "names.h"
#include "flatten.h"
#include "typealias_recursion.h"
#include "scope.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../type/subtype.h"
#include "../type/alias.h"
#include "../type/cap.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/typeparam.h"
#include "../type/typealias.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

// A default that needs itself while it is being resolved, directly or through
// another type's default, can never be completed. `use` is the reference that
// needs the default, or NULL when the walk reaches the type parameter itself.
// That walk resolves the default where it is written, in the walk's own frame,
// so a name in the default resolves as it would anywhere else at that point.
static bool resolve_default_typearg(pass_opt_t* opt, ast_t* typeparam,
  ast_t* use)
{
  ast_t* defarg = ast_childidx(typeparam, 2);

  if(ast_id(defarg) == TK_NONE)
    return true;

  if(ast_checkflag(typeparam, AST_FLAG_RECURSE_1))
  {
    pony_assert(use != NULL);
    ast_error(opt->check.errors, defarg,
      "default type argument for '%s' depends on itself",
      ast_name(ast_child(typeparam)));

    // A use inside the default itself is already where the error points.
    if(ast_nearest(use, TK_TYPEPARAM) != typeparam)
      ast_error_continue(opt->check.errors, use,
        "this use needs the default before the default is resolved");

    return false;
  }

  ast_setflag(typeparam, AST_FLAG_RECURSE_1);
  ast_result_t r = (use == NULL) ?
    ast_visit(&defarg, pre_pass_names, pass_names, opt,
      PASS_NAME_RESOLUTION) :
    ast_visit_scope(&defarg, pre_pass_names, pass_names, opt,
      PASS_NAME_RESOLUTION);
  ast_clearflag(typeparam, AST_FLAG_RECURSE_1);
  return r == AST_OK;
}

// Resolve the defaults that a use with these type arguments needs: those of
// the type parameters it supplies no argument for, up to the first type
// parameter without a default, where the use has too few type arguments.
static bool resolve_default_typeargs(pass_opt_t* opt, ast_t* typeparams,
  ast_t* typeargs, ast_t* use)
{
  for(ast_t* tp = ast_childidx(typeparams, ast_childcount(typeargs));
    (tp != NULL) && (ast_id(ast_childidx(tp, 2)) != TK_NONE);
    tp = ast_sibling(tp))
  {
    if(!resolve_default_typearg(opt, tp, use))
      return false;
  }

  return true;
}

static bool names_typeargs(pass_opt_t* opt, ast_t* typeargs)
{
  for(ast_t* typearg = ast_child(typeargs);
    typearg != NULL;
    typearg = ast_sibling(typearg))
  {
    if(ast_visit_scope(&typearg, NULL, pass_names, opt,
      PASS_NAME_RESOLUTION) != AST_OK)
      return false;
  }

  return true;
}

// The definition that bind_names found for the name of `nominal`, or NULL.
static ast_t* bound_def(ast_t* nominal)
{
  return (ast_t*)ast_data(ast_child(nominal));
}

// Make each name in `type`, a part of an alias's body, mean the same type in a
// copy of it in another place.
//
// This resolves only the names of the alias's own type parameters. For the
// others, it records the definition on the node of the package: every nominal
// type has that node, and nothing else uses its data. The definition stays
// there until the names pass resolves the name, or for good in a copy that the
// pass doesn't visit.
static bool bind_names(pass_opt_t* opt, ast_t* type)
{
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    // Resolving a name replaces the node.
    ast_t* next = ast_sibling(child);

    if(!bind_names(opt, child))
      return false;

    child = next;
  }

  if((ast_id(type) != TK_NOMINAL) || (ast_data(type) != NULL))
    return true;

  AST_GET_CHILDREN(type, package, id);

  // Leave the error about a private type for the names pass.
  if((ast_id(package) != TK_NONE) && is_name_private(ast_name(id)))
    return true;

  ast_t* def = names_def(type);

  if(def == NULL)
    return true;

  if(ast_id(def) == TK_TYPEPARAM)
    return names_nominal(opt, type, &type, false);

  switch(ast_id(def))
  {
    case TK_TYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      ast_setdata(package, def);
      return true;

    default:
      return true;
  }
}

// Fill in the default type arguments that `typeargs` doesn't have.
static bool fill_defaults(pass_opt_t* opt, ast_t* typeparams, ast_t* typeargs,
  bool defer_arrows)
{
  ast_t* missing = ast_childidx(typeparams, ast_childcount(typeargs));

  if(missing == NULL)
    return reify_defaults(typeparams, typeargs, true, opt);

  // Filling in a default can unfold an alias, and that might not end if the
  // alias is illegal. The recursion pass rejects the program, so then any type
  // will do here.
  ast_t* illegal = find_illegal_alias(opt, typeargs);

  for(ast_t* tp = missing; (tp != NULL) && (illegal == NULL);
    tp = ast_sibling(tp))
    illegal = find_illegal_alias(opt, ast_childidx(tp, 2));

  if(illegal != NULL)
  {
    ast_setid(typeargs, TK_TYPEARGS);

    for(ast_t* tp = missing;
      (tp != NULL) && (ast_id(ast_childidx(tp, 2)) != TK_NONE);
      tp = ast_sibling(tp))
      ast_append(typeargs, ast_dup(illegal));
  }

  size_t written = ast_childcount(typeargs);
  bool ok;

  if(opt->in_names_pass)
    ok = reify_defaults_deferred(typeparams, typeargs, true, defer_arrows, opt);
  else if(defer_arrows)
    ok = reify_defaults_defer_arrows(typeparams, typeargs, true, opt);
  else
    ok = reify_defaults(typeparams, typeargs, true, opt);

  if(!ok)
    return false;

  // A default is a copy of its definition's default, which can be past name
  // resolution, but the type arguments that it copied in can have names that
  // aren't resolved.
  for(ast_t* arg = ast_childidx(typeargs, written); arg != NULL;
    arg = ast_sibling(arg))
  {
    reify_mark_copied_arrows(arg);

    if(!names_resolved(arg))
      ast_resetpass(arg, PASS_SUGAR);
  }

  return true;
}

static bool names_typealias(pass_opt_t* opt, ast_t** astp, ast_t* def,
  bool expr)
{
  ast_t* ast = *astp;
  AST_GET_CHILDREN(ast, pkg, id, typeargs, cap, eph);

  // The alias body is name-resolved by the names-pass walk; recursion
  // through aliases is legal and checked later by PASS_TYPEALIAS_RECURSION.
  AST_GET_CHILDREN(def, alias_id, typeparams, def_cap, provides);

  // Filling in a default type argument can unfold this reference before that
  // walk gets to the alias. In the copy of the body, a name would find nothing,
  // or a different type with the same name, if it's a type parameter of the
  // alias or if the alias is in another package.
  if(((pass_id)ast_checkflag(provides, AST_FLAG_PASS_MASK) <
      PASS_NAME_RESOLUTION) && !ast_checkflag(def, AST_FLAG_BODY_BOUND))
  {
    ast_setflag(def, AST_FLAG_BODY_BOUND);

    if(!bind_names(opt, provides))
      return false;
  }

  // As in set_default_cap, a change can be recorded here already, such as the
  // capability of an alias whose body names this one. An alias reference has no
  // recorded changes. A conversion gives the same capability whatever it starts
  // from, so that's the capability of the reference.
  if(cap_series_has_conversion(ast))
  {
    if(type_start_cap(ast) == TK_NONE)
      type_set_start_cap(ast, TK_TAG);

    token_id r_cap = type_cap(ast);
    token_id r_eph = type_eph(ast);
    type_replace_cap(ast, r_cap);
    type_set_eph(ast, r_eph);
  }

  // Convert to a TK_TYPEALIASREF with `def` attached before filling defaults so
  // default prechecks see the alias definition and parameter paths.
  bool synthesized = ast_checkflag(ast, AST_FLAG_SYNTHESIZED);
  bool built = ast_checkflag(ast, AST_FLAG_BUILT_TYPE);

  ast_t* package_node = ast_pop(ast);
  ast_t* id_node = ast_pop(ast);
  ast_t* typeargs_node = ast_pop(ast);
  ast_t* cap_node = ast_pop(ast);
  ast_t* eph_node = ast_pop(ast);
  ast_free_unattached(package_node);

  REPLACE(astp,
    NODE(TK_TYPEALIASREF,
      TREE(id_node)
      TREE(typeargs_node)
      TREE(cap_node)
      TREE(eph_node)));

  ast = *astp;
  typeargs = ast_childidx(ast, 1);

  if(synthesized)
    ast_setflag(ast, AST_FLAG_SYNTHESIZED);

  if(built)
    ast_setflag(ast, AST_FLAG_BUILT_TYPE);

  // As in names_type, this applies a written `!` or `^` to #send* or #any*.
  type_set_start_cap(ast, type_start_cap(ast));
  ast_setdata(ast, def);

  if(!resolve_default_typeargs(opt, typeparams, typeargs, ast))
    return false;

  size_t written_args = ast_childcount(typeargs);

  // Defer alias viewpoints even when expr is true; expr_nominal checks them.
  if(!fill_defaults(opt, typeparams, typeargs, true))
    return false;

  if(!names_typeargs(opt, typeargs))
    return false;

  for(ast_t* arg = ast_childidx(typeargs, written_args); arg != NULL;
    arg = ast_sibling(arg))
    ast_setflag(arg, AST_FLAG_DEFAULT_TYPEARG);

  if(expr)
  {
    if(!check_constraints(typeargs, typeparams, typeargs, true, opt))
      return false;
  }

  if(!expr)
    ast_resetpass(*astp, PASS_NAME_RESOLUTION);

  return true;
}

// A guard narrows type parameters in the method's parameters, result and body,
// but not in the constraints and defaults of the method's own type parameters.
// With `[A, B: A]` and a guard `A <: B`, the narrowed A would be in its own
// constraint. The guard's narrowings are in the method's symbol table, so a
// name in the type parameter list finds them.
//
// `ref` names the type parameter `def`. If `ref` is in such a list, returns
// `def` without the narrowings of that method's guard.
static ast_t* outside_own_guard(ast_t* ref, ast_t* def)
{
  for(ast_t* p = ref; p != NULL; p = ast_parent(p))
  {
    if(ast_id(p) != TK_TYPEPARAMS)
      continue;

    ast_t* method = ast_parent(p);

    if((method == NULL) || !program_is_method(method))
      continue;

    ast_t* guard = ast_childidx(method, 5);

    while(typeparam_narrowed_by(def, guard))
      def = typeparam_parent(def);
  }

  return def;
}

static bool names_typeparam(pass_opt_t* opt, ast_t** astp, ast_t* def)
{
  ast_t* ast = *astp;
  AST_GET_CHILDREN(ast, module_id, id, typeargs, cap, ephemeral);
  pony_assert(ast_id(module_id) == TK_NONE);

  if(ast_id(typeargs) != TK_NONE)
  {
    ast_error(opt->check.errors, typeargs,
      "can't qualify a type parameter with type arguments");
    return false;
  }

  const char* name = ast_name(id);

  // Change to a typeparamref.
  bool synthesized = ast_checkflag(ast, AST_FLAG_SYNTHESIZED);
  bool built = ast_checkflag(ast, AST_FLAG_BUILT_TYPE);

  REPLACE(astp,
    NODE(TK_TYPEPARAMREF,
      TREE(id)
      TREE(cap)
      TREE(ephemeral)));

  ast = *astp;

  if(synthesized)
    ast_setflag(ast, AST_FLAG_SYNTHESIZED);

  if(built)
    ast_setflag(ast, AST_FLAG_BUILT_TYPE);

  if(opt->check.frame->iftype_body != NULL)
    def = ast_get(ast, name);

  def = outside_own_guard(ast, def);
  ast_setdata(*astp, def);

  ast_t* cap_node = ast_childidx(*astp, 1);
  ast_t* eph_node = ast_childidx(*astp, 2);

  if(ast_id(eph_node) == TK_EPHEMERAL)
    ast_setflag(eph_node, AST_FLAG_WRITTEN_EPHEMERAL);

  if(ast_id(cap_node) != TK_NONE)
  {
    if(!is_cap_set(ast_id(cap_node)))
    {
      token_id written_cap = ast_id(cap_node);
      token_id written_eph = ast_id(eph_node);
      bool had_hat = (written_eph == TK_EPHEMERAL);

      ast_setid(cap_node, TK_NONE);
      ast_setid(eph_node, TK_NONE);

      token_id c_cap = written_cap;
      token_id c_eph = written_eph;

      if(!is_alias_body_typeparam(*astp, def))
        cap_resolve_concrete_modifier(&c_cap, &c_eph);

      type_convert(*astp, CAPENTRY_ALIAS, c_cap, c_cap, TK_NONE, TK_NONE,
        cap_node);
      type_set_eph(*astp, c_eph);

      ast_setflag(ast_childidx(*astp, 1), AST_FLAG_WRITTEN_CAP);

      if(had_hat)
        ast_setflag(type_eph_node(*astp), AST_FLAG_WRITTEN_EPHEMERAL);
    } else {
      ast_setflag(cap_node, AST_FLAG_WRITTEN_CAP);
    }
  }

  return true;
}

// A default type argument is a copy of its definition's default, which can be
// marked as past later passes than the type it is added to, as in a literal's
// class made during the expr pass. Mark the defaults that fill_defaults added
// after the first `written` type arguments as past name resolution only, so
// the later passes visit them.
static void reset_added_defaults(ast_t* typeargs, size_t written)
{
  for(ast_t* arg = ast_childidx(typeargs, written); arg != NULL;
    arg = ast_sibling(arg))
    ast_resetpass(arg, PASS_NAME_RESOLUTION);
}

// Give the nominal type `type` the capability that its definition `def`, a
// class, actor, struct, primitive, trait or interface, declares, if the type is
// written without one.
static void set_default_cap(ast_t* type, ast_t* def)
{
  // In a default type argument such as `X!` or `box->X`, a change can be
  // recorded on the type that X stands for before that type has a definition.
  // Then the capability in `def` is what the change starts from.
  token_id cap = type_start_cap(type);

  if((cap != TK_NONE) && !cap_series_empty(type))
    return;

  if(cap == TK_NONE)
    cap = ast_id(ast_childidx(def, 2));

  // `#send*!` is #send, and so on. This applies a written `!` or `^` to the
  // set.
  type_set_start_cap(type, cap);
}

static bool names_type(pass_opt_t* opt, ast_t** astp, ast_t* def, bool expr)
{
  ast_t* ast = *astp;
  AST_GET_CHILDREN(ast, mod_id, id, typeargs, cap, eph);
  AST_GET_CHILDREN(def, def_id, typeparams);

  if(ast_id(eph) == TK_EPHEMERAL)
    ast_setflag(eph, AST_FLAG_WRITTEN_EPHEMERAL);

  set_default_cap(ast, def);

  // We keep the actual module id for printing out in errors, etc. An alias that
  // unfolded to this type before it had a definition has left a place for it.
  ast_setdata(mod_id, NULL);
  ast_t* original_id = ast_childidx(ast, 5);

  if(original_id != NULL)
    ast_replace(&original_id, mod_id);
  else
    ast_append(ast, mod_id);

  ast_replace(&mod_id, module_id(def, opt));

  // Store our definition for later use.
  ast_setdata(ast, def);

  if(!resolve_default_typeargs(opt, typeparams, typeargs, ast))
    return false;

  size_t written = ast_childcount(typeargs);

  // Defer alias viewpoints only when PASS_FLATTEN will still run (!expr).
  if(!fill_defaults(opt, typeparams, typeargs, !expr))
    return false;

  if(!names_typeargs(opt, typeargs))
    return false;

  for(ast_t* arg = ast_childidx(typeargs, written); arg != NULL;
    arg = ast_sibling(arg))
    ast_setflag(arg, AST_FLAG_BUILT_TYPE);

  if(!expr)
    reset_added_defaults(typeargs, written);

  return true;
}

// The scope a nominal type's name is looked up in, or NULL when it names a
// package that isn't visible.
static ast_t* find_module_scope(ast_t* scope, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_NOMINAL);
  ast_t* mod_id = ast_child(ast);

  // Find our actual module.
  if(ast_id(mod_id) != TK_NONE)
  {
    const char* name = ast_name(mod_id);

    if(is_name_internal_test(name))
      scope = ast_get(ast_nearest(scope, TK_PROGRAM), name);
    else
      scope = ast_get(scope, name);

    if((scope == NULL) || (ast_id(scope) != TK_MODULE))
      return NULL;
  }

  return scope;
}

static ast_t* get_module_scope(pass_opt_t* opt, ast_t* scope, ast_t* ast)
{
  ast_t* r_scope = find_module_scope(scope, ast);

  if(r_scope == NULL)
  {
    ast_t* mod_id = ast_child(ast);
    ast_error(opt->check.errors, mod_id, "can't find module '%s'",
      ast_name(mod_id));
  }

  return r_scope;
}

ast_t* names_def(ast_t* ast)
{
  ast_t* def = (ast_t*)ast_data(ast);

  if(def != NULL)
    return def;

  def = bound_def(ast);

  if(def != NULL)
    return def;

  AST_GET_CHILDREN(ast, mod_id, type_id, typeparams, cap, eph);
  ast_t* scope = find_module_scope(ast, ast);

  if(scope == NULL)
    return NULL;

  return ast_get(scope, ast_name(type_id));
}

void names_record_def(ast_t* type)
{
  pony_assert(!names_resolved(ast_childidx(type, 2)));
  ast_t* def = names_def(type);

  if(def == NULL)
    return;

  switch(ast_id(def))
  {
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      set_default_cap(type, def);
      ast_setdata(type, def);
      return;

    case TK_TYPE:
      ast_setdata(type, def);
      return;

    default: {}
  }
}

bool names_resolved(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_LAMBDATYPE:
    case TK_BARELAMBDATYPE:
      return false;

    case TK_NOMINAL:
      if(ast_data(type) == NULL)
        return false;
      break;

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!names_resolved(child))
      return false;
  }

  return true;
}

bool names_nominal(pass_opt_t* opt, ast_t* scope, ast_t** astp, bool expr)
{
  ast_t* ast = *astp;

  if(ast_data(ast) != NULL)
    return true;

  AST_GET_CHILDREN(ast, mod_id, type_id, typeparams, cap, eph);

  // Keep some stats.
  opt->check.stats.names_count++;

  if(ast_id(cap) == TK_NONE)
    opt->check.stats.default_caps_count++;

  ast_t* bound = bound_def(ast);

  if(bound != NULL)
    return names_nominal_def(opt, astp, bound, expr);

  ast_t* r_scope = get_module_scope(opt, scope, ast);

  if(r_scope == NULL)
    return false;

  bool local_module =
    (r_scope == scope) || (r_scope == ast_nearest(ast, TK_MODULE));

  // Find our definition.
  const char* name = ast_name(type_id);

  if(is_name_dontcare(name))
  {
    ast_error(opt->check.errors, type_id,
      "can't use '_' as a type name");
    return false;
  }

  ast_t* def = ast_get(r_scope, name);

  bool r = true;

  if((def == NULL) && is_bare_cap_set(ast))
  {
    ast_error(opt->check.errors, type_id,
      "can't use a capability set without a type: the builtin package is for "
      "another version of the compiler");
    r = false;
  } else if(def == NULL) {
    ast_error(opt->check.errors, type_id,
      "can't find definition of '%s'", name);

    if(!local_module)
      explain_builtin_path(r_scope, type_id, opt);

    r = false;
  } else {
    // Check for a private type.
    if(!local_module && is_name_private(name) && !is_bare_cap_set(ast))
    {
      ast_error(opt->check.errors, type_id,
        "can't access a private type from another module");
      r = false;
    }

    if(!names_nominal_def(opt, astp, def, expr))
      r = false;
  }

  return r;
}

bool names_nominal_def(pass_opt_t* opt, ast_t** astp, ast_t* def, bool expr)
{
  switch(ast_id(def))
  {
    case TK_TYPE:
      return names_typealias(opt, astp, def, expr);

    case TK_TYPEPARAM:
      return names_typeparam(opt, astp, def);

    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return names_type(opt, astp, def, expr);

    default:
    {
      ast_t* type_id = ast_childidx(*astp, 1);
      ast_error(opt->check.errors, type_id,
        "definition of '%s' is not a type", ast_name(type_id));
      return false;
    }
  }
}

static bool names_typeparam_def(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_TYPEPARAM);

  if(typeparam_origin(ast) != NULL)
    return true;

  ast_t* file = ast_nearest(ast, TK_FILE);
  pony_assert(file != NULL);

  const char* name = ast_name(ast_child(ast));
  ast_t* existing = ast_get_case(file, name, opt->strtab);

  if(existing != NULL)
  {
    ast_t* exact = ast_get(file, name);
    ast_error(opt->check.errors, ast, "type parameter shadows existing type");
    ast_error_continue(opt->check.errors, existing,
      (exact == NULL) ?
        "existing type differs only by case" :
        "existing type is defined here");
    return false;
  }

  return true;
}

// What a type alias stands for in the subject of an iftype condition or guard:
// one of its own type parameters, or a tuple of them. `params` is NULL until
// that is known.
typedef struct alias_params_t
{
  ast_t* def;
  ast_t* params;
} alias_params_t;

static size_t alias_params_hash(alias_params_t* a)
{
  return ponyint_hash_ptr(a->def);
}

static bool alias_params_cmp(alias_params_t* a, alias_params_t* b)
{
  return a->def == b->def;
}

static void alias_params_free(alias_params_t* a)
{
  ast_free_unattached(a->params);
  POOL_FREE(alias_params_t, a);
}

DECLARE_HASHMAP(alias_params_map, alias_params_map_t, alias_params_t);
DEFINE_HASHMAP(alias_params_map, alias_params_map_t, alias_params_t,
  alias_params_hash, alias_params_cmp, alias_params_free);

// The expansion of `written`, a subject or an element of one. `what` is
// "condition" or "guard".
typedef struct expansion_t
{
  pass_opt_t* opt;
  ast_t* written;
  const char* what;
  alias_params_map_t aliases;
} expansion_t;

static ast_t* expand_type(expansion_t* e, ast_t* type);

static void subject_error(expansion_t* e)
{
  errors_t* errors = e->opt->check.errors;
  ast_error(errors, e->written, "the subtype in an iftype %s must be a type "
    "parameter or a tuple of type parameters", e->what);

  if(ast_id(e->written) == TK_TYPEALIASREF)
    ast_error_continue(errors, e->written, "this type alias stands for "
      "something else");
}

// Apply `op`, which stands for one or more `!` and `^`, to `params`, a type
// parameter or a tuple of them.
static void apply_op(ast_t* params, cap_eph_op_t op)
{
  if(ast_id(params) == TK_TUPLETYPE)
  {
    for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
      apply_op(p, op);

    return;
  }

  // `(A!)^`, `(A!)!` and `(A^)!` are each different from `A`, `A!` and `A^` for
  // an A that can be an iso^, so a second one can't replace the first.
  type_record_eph(params, op, params);
}

// Apply each `!` and `^` on `type`, a type parameter or a type alias, to
// `params`, in order. More than one is always recorded. A single one can be
// recorded or in type_eph.
static void apply_modifiers(ast_t* params, ast_t* type)
{
  if(cap_series_eph_only(type))
  {
    cap_eph_op_t ops[CAP_EPH_OPS_MAX];
    int count = cap_series_eph_ops(type, ops);

    for(int i = 0; i < count; i++)
      apply_op(params, ops[i]);
  } else if(type_eph(type) != TK_NONE) {
    apply_op(params, cap_eph_op(type_eph(type)));
  }
}

// What `def`, a type alias, stands for. The result belongs to `e`. Returns NULL
// after reporting an error.
static ast_t* expand_alias(expansion_t* e, ast_t* def)
{
  alias_params_t key = {def, NULL};
  size_t index = HASHMAP_UNKNOWN;
  alias_params_t* found = alias_params_map_get(&e->aliases, &key, &index);

  if(found != NULL)
  {
    // An alias that is still being expanded is part of its own body.
    if(found->params == NULL)
      subject_error(e);

    return found->params;
  }

  // The walk may not have reached the alias yet.
  if(ast_visit_scope(&def, pre_pass_names, pass_names, e->opt,
    PASS_NAME_RESOLUTION) != AST_OK)
    return NULL;

  alias_params_t* entry = POOL_ALLOC(alias_params_t);
  entry->def = def;
  entry->params = NULL;
  alias_params_map_put(&e->aliases, entry);

  entry->params = expand_type(e, typealias_body(def));
  return entry->params;
}

// The type that `param`, a type parameter that `alias` stands for, is in
// `alias`, a reference to that type alias.
static ast_t* expand_argument(expansion_t* e, ast_t* alias, ast_t* param)
{
  size_t index = typealias_typeparam_index(
    ast_childidx((ast_t*)ast_data(alias), 1), param);
  pony_assert(index != SIZE_MAX);

  ast_t* arg = expand_type(e, ast_childidx(ast_childidx(alias, 1), index));

  if(arg != NULL)
    apply_modifiers(arg, param);

  return arg;
}

// Add `element` to `tuple`. Returns NULL after freeing both if `element` can't
// be in a tuple of type parameters.
static ast_t* add_element(expansion_t* e, ast_t* tuple, ast_t* element)
{
  if((element != NULL) && (ast_id(element) != TK_TUPLETYPE))
  {
    ast_append(tuple, element);
    return tuple;
  }

  if(element != NULL)
    subject_error(e);

  ast_free_unattached(element);
  ast_free_unattached(tuple);
  return NULL;
}

// expand_type for a viewpoint. One that the program wrote can't be in a
// subject.
static ast_t* expand_viewpoint(expansion_t* e, ast_t* arrow)
{
  ast_t* recorded = viewpoint_recorded_type(arrow);

  if(recorded == NULL)
  {
    subject_error(e);
    return NULL;
  }

  ast_t* params = expand_type(e, recorded);
  cap_eph_op_t ops[2];
  size_t count = (params != NULL) ? arrow_mods_ops(arrow, ops) : 0;

  for(size_t i = 0; i < count; i++)
    apply_op(params, ops[i]);

  return params;
}

// The type parameter or the tuple of type parameters that `type` stands for,
// with any `!` or `^` on them. Returns NULL after reporting an error.
static ast_t* expand_type(expansion_t* e, ast_t* type)
{
  // In an object literal or a lambda, `type` can be in an alias whose unions
  // are folded already. A written union isn't a type parameter.
  if(ast_checkflag(type, AST_FLAG_WRITTEN_AS_UNION))
  {
    subject_error(e);
    return NULL;
  }

  if(ast_id(type) == TK_ARROW)
    return expand_viewpoint(e, type);

  bool is_param = ast_id(type) == TK_TYPEPARAMREF;

  if(ast_id(type) == TK_TUPLETYPE)
  {
    ast_t* tuple = ast_from(type, TK_TUPLETYPE);

    for(ast_t* p = ast_child(type); (p != NULL) && (tuple != NULL);
      p = ast_sibling(p))
      tuple = add_element(e, tuple, expand_type(e, p));

    return tuple;
  }

  if(!is_param && (ast_id(type) != TK_TYPEALIASREF))
  {
    subject_error(e);
    return NULL;
  }

  ast_t* cap = ast_childidx(type, is_param ? 1 : 2);

  if(is_param ? (ast_checkflag(cap, AST_FLAG_WRITTEN_CAP) != 0) :
    (ast_id(cap) != TK_NONE))
  {
    ast_error(e->opt->check.errors, e->written, "the subtype in an iftype %s "
      "can't have a capability", e->what);
    ast_error_continue(e->opt->check.errors, cap, "the capability is here");
    return NULL;
  }

  if(is_param)
  {
    pass_opt_t* opt = e->opt;
    BUILD(param, type,
      NODE(TK_TYPEPARAMREF,
        ID(ast_name(ast_child(type)))
        NONE
        NONE));
    ast_setdata(param, ast_data(type));
    apply_modifiers(param, type);
    return param;
  }

  ast_t* params = expand_alias(e, (ast_t*)ast_data(type));

  if(params == NULL)
    return NULL;

  if(ast_checkflag(ast_childidx(type, 1), AST_FLAG_DEFAULT_DEFERRED))
  {
    ast_t* def_tps = ast_childidx((ast_t*)ast_data(type), 1);
    size_t arg_count = ast_childcount(ast_childidx(type, 1));
    bool needs_deferred = false;

    if(ast_id(params) == TK_TUPLETYPE)
    {
      for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
      {
        if(typealias_typeparam_index(def_tps, p) >= arg_count)
        {
          needs_deferred = true;
          break;
        }
      }
    } else if(typealias_typeparam_index(def_tps, params) >= arg_count) {
      needs_deferred = true;
    }

    if(needs_deferred)
    {
      bool can_unfold = false;

      if(!reify_resolve_early_alias_defaults(type, &can_unfold, e->opt))
        return NULL;

      if(!can_unfold)
      {
        subject_error(e);
        return NULL;
      }
    }
  }

  ast_t* result;

  if(ast_id(params) == TK_TUPLETYPE)
  {
    result = ast_from(type, TK_TUPLETYPE);

    for(ast_t* p = ast_child(params); (p != NULL) && (result != NULL);
      p = ast_sibling(p))
      result = add_element(e, result, expand_argument(e, type, p));
  } else {
    result = expand_argument(e, type, params);
  }

  if(result != NULL)
    apply_modifiers(result, type);

  return result;
}

// The reference to a type parameter `param` as it is before its name is
// resolved, at the position of `written`.
static ast_t* unresolved_param(pass_opt_t* opt, ast_t* written, ast_t* param)
{
  AST_GET_CHILDREN(param, id, cap, eph);
  BUILD(subject, written,
    NODE(TK_NOMINAL,
      NONE
      ID(ast_name(id))
      NONE
      TREE(cap)
      TREE(eph)));
  return subject;
}

// The subject that `written`, a subject or an element of one, stands for.
// Returns NULL after reporting an error.
static ast_t* expand_written(expansion_t* e, ast_t* written)
{
  if((ast_id(written) == TK_TYPEPARAMREF) &&
    !ast_checkflag(ast_childidx(written, 1), AST_FLAG_WRITTEN_CAP))
    return unresolved_param(e->opt, written, written);

  e->written = written;
  ast_t* params = expand_type(e, written);

  if(params == NULL)
    return NULL;

  ast_t* subject;

  if(ast_id(params) == TK_TUPLETYPE)
  {
    subject = ast_from(written, TK_TUPLETYPE);

    for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
      ast_append(subject, unresolved_param(e->opt, written, p));
  } else {
    subject = unresolved_param(e->opt, written, params);
  }

  ast_free_unattached(params);
  return subject;
}

// Whether `type`, written as a subject or as an element of one, is a type alias
// or a name that nothing defines, which resolving it reports.
static bool needs_expanding(ast_t* type)
{
  if((ast_id(type) != TK_NOMINAL) || (ast_data(type) != NULL))
    return false;

  ast_t* def = names_def(type);
  return (def == NULL) || (ast_id(def) == TK_TYPE);
}

// Replace the subject of `ast`, an iftype condition or a clause of a guard, by
// the type parameters that its type aliases stand for. The written subject
// becomes the last child of `ast`, so the later passes check it. Without a type
// alias in the subject, this does nothing unless `always`. That is for a right
// side that is expanded, as the written one comes after the written subject.
static bool expand_subject_aliases(pass_opt_t* opt, ast_t* ast,
  const char* what, bool always)
{
  ast_t* written = ast_child(ast);
  bool expand = always || needs_expanding(written);

  if(ast_id(written) == TK_TUPLETYPE)
  {
    for(ast_t* p = ast_child(written); p != NULL; p = ast_sibling(p))
      expand = expand || needs_expanding(p);
  }

  if(!expand)
    return true;

  if(ast_visit_scope(&written, NULL, pass_names, opt,
    PASS_NAME_RESOLUTION) != AST_OK)
    return false;

  expansion_t e;
  e.opt = opt;
  e.written = written;
  e.what = what;
  alias_params_map_init(&e.aliases, 8);
  ast_t* subject;

  if(ast_id(written) == TK_TUPLETYPE)
  {
    subject = ast_from(written, TK_TUPLETYPE);

    for(ast_t* p = ast_child(written); (p != NULL) && (subject != NULL);
      p = ast_sibling(p))
      subject = add_element(&e, subject, expand_written(&e, p));
  } else {
    subject = expand_written(&e, written);
  }

  alias_params_map_destroy(&e.aliases);

  if(subject == NULL)
    return false;

  ast_setflag_tree(subject, AST_FLAG_SYNTHESIZED);
  ast_swap(written, subject);
  ast_append(ast, written);
  return true;
}

// Give `ast`, the tuple that `written` stands for, the position of `written`,
// as an error in it is about the use of the alias there. The parts that are
// type arguments of `written` keep their position, so an error in both the
// tuple and one of those is reported once.
static void set_expanded_pos(ast_t* ast, ast_t* written)
{
  for(ast_t* arg = ast_child(ast_childidx(written, 2)); arg != NULL;
    arg = ast_sibling(arg))
  {
    if((ast_source(ast) == ast_source(arg)) &&
      (ast_line(ast) == ast_line(arg)) && (ast_pos(ast) == ast_pos(arg)))
      return;
  }

  ast_setpos(ast, ast_source(written), ast_line(written), ast_pos(written));

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    set_expanded_pos(child, written);
}

static void report_iftype_illegal_alias(pass_opt_t* opt, ast_t* at,
  ast_t* illegal, const char* what)
{
  ast_error(opt->check.errors, at, "the supertype in an iftype %s "
    "can't use a type alias that is infinitely recursive", what);

  if(at != illegal)
    ast_error_continue(opt->check.errors, illegal,
      "a type parameter of the supertype has the alias in its constraint");

  ast_error_continue(opt->check.errors, (ast_t*)ast_data(illegal),
    "type alias '%s' is declared here", ast_name(ast_child(illegal)));
}

// Replace `*astp`, the right side of an iftype condition or of a clause of a
// guard, by the type that it stands for if it's a type alias. `what` is
// "condition" or "guard".
static bool unfold_right(pass_opt_t* opt, ast_t** astp, const char* what)
{
  if((ast_id(*astp) == TK_ARROW) && (viewpoint_recorded_type(*astp) != NULL))
  {
    // Keep child 1 attached while recursing so ast_visit_scope finds the
    // enclosing TK_FILE.
    ast_t* saved = ast_dup(*astp);
    ast_t* right = ast_childidx(*astp, 1);
    bool ok = unfold_right(opt, &right, what);

    // Only a tuple replaces the right side.
    if(ok && (ast_id(right) == TK_TUPLETYPE))
    {
      cap_eph_op_t ops[2];
      size_t count = arrow_mods_ops(*astp, ops);
      ast_replace(astp, add_steps(right, ops, count, opt));
      ast_free_unattached(saved);
    } else {
      ast_replace(astp, saved);
    }

    return ok;
  }

  while((ast_id(*astp) == TK_TYPEALIASREF) || needs_expanding(*astp))
  {
    // A name in the body of a recursive alias might not be resolved yet.
    if(ast_visit_scope(astp, NULL, pass_names, opt,
      PASS_NAME_RESOLUTION) != AST_OK)
      return false;

    if(ast_id(*astp) != TK_TYPEALIASREF)
      return true;

    // Unfolding this might not end.
    ast_t* illegal = find_illegal_alias(opt, *astp);

    if(illegal != NULL)
    {
      report_iftype_illegal_alias(opt, illegal, illegal, what);
      return false;
    }

    if(program_has_deferred_defaults(*astp))
    {
      bool can_unfold = false;
      bool chain_changed = false;

      if(!reify_resolve_early_alias_chain(*astp, &can_unfold, &chain_changed,
        opt))
        return false;

      if(!can_unfold)
      {
        illegal = find_illegal_alias_in_constraints(*astp, opt);

        if(illegal == NULL)
          return true;

        report_iftype_illegal_alias(opt, *astp, illegal, what);
        return false;
      }

      if(chain_changed)
      {
        illegal = find_illegal_alias(opt, *astp);

        if(illegal != NULL)
        {
          report_iftype_illegal_alias(opt, illegal, illegal, what);
          return false;
        }
      }
    }

    ast_t* unfolded = typealias_unfold(*astp);

    if(unfolded == NULL)
      return true;

    ast_replace(astp, unfolded);

    if(ast_id(*astp) == TK_ARROW)
      return unfold_right(opt, astp, what);
  }

  return true;
}

// If the subject of `ast`, an iftype condition or a clause of a guard, is a
// tuple and the right side is a type alias of a tuple, replace the right side
// by that tuple, so each element of the subject has its own right side. The
// written subject and the written right side become the last children of `ast`,
// so the later passes check them. `subject_expanded` is whether the written
// subject is there already.
static bool expand_right_alias(pass_opt_t* opt, ast_t* ast, const char* what,
  bool subject_expanded)
{
  AST_GET_CHILDREN(ast, subject, written);

  if((ast_id(subject) != TK_TUPLETYPE) || !needs_expanding(written))
    return true;

  // This leaves the names in `written` for the walk, which resolves them with
  // the narrowings in scope. Skip default prechecks owned under this
  // speculative copy, but keep prechecks on attached definitions it reaches;
  // `written` is checked after it is attached.
  ast_t* right = ast_dup(written);
  ast_swap(written, right);
  ast_t* prev_spec = opt->speculative_clause;
  opt->speculative_clause = ast;
  bool ok = unfold_right(opt, &right, what);
  opt->speculative_clause = prev_spec;

  // A union in an alias can be folded already when the passes reach an object
  // literal or a lambda. One of equivalent tuples can be a tuple then.
  if(!ok || (ast_id(right) != TK_TUPLETYPE) ||
    ast_checkflag(right, AST_FLAG_WRITTEN_AS_UNION))
  {
    // scope_narrowings reports a right side that isn't a tuple.
    ast_replace(&right, written);
    return ok;
  }

  set_expanded_pos(right, written);
  ast_set_copy_kind(written, COPY_SAME);
  // In an object literal or a lambda, the alias can be past later passes. In a
  // recursive alias, a name might not be resolved yet.
  ast_resetpass(right, PASS_SCOPE);

  if(!subject_expanded && !expand_subject_aliases(opt, ast, what, true))
  {
    ast_free_unattached(written);
    return false;
  }

  ast_append(ast, written);
  return true;
}

static bool expand_aliases(pass_opt_t* opt, ast_t* ast, const char* what)
{
  size_t children = ast_childcount(ast);

  return expand_subject_aliases(opt, ast, what, false) &&
    expand_right_alias(opt, ast, what, ast_childcount(ast) > children);
}

static bool expand_iftype_aliases(pass_opt_t* opt, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_IFTYPE:
      return expand_aliases(opt, ast, "condition");

    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return expand_iftype_aliases(opt, ast_childidx(ast, 5));

    case TK_IFTYPEGUARD:
      return expand_aliases(opt, ast, "guard");

    case TK_IFTYPEGUARD_AND:
    case TK_IFTYPEGUARD_OR:
      for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
      {
        if(!expand_iftype_aliases(opt, p))
          return false;
      }
      return true;

    default:
      return true;
  }
}

ast_result_t pre_pass_names(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;

  // The walk resolves each node after its children. Resolve a type
  // parameter's default before the walk enters it, so that a use inside the
  // default that needs this same default sees the type parameter marked.
  if((ast_id(ast) == TK_TYPEPARAM) && (typeparam_origin(ast) == NULL) &&
    !resolve_default_typearg(options, ast, NULL))
    return AST_FATAL;

  // Expand the aliases before scope_narrowings, which pairs the elements of the
  // two sides. The subject and the type arguments of its aliases are outside
  // the condition or guard, so their names can't mean the narrowings.
  if(!expand_iftype_aliases(options, ast))
    return AST_FATAL;

  return scope_narrowings(options, ast);
}

ast_result_t pass_names(ast_t** astp, pass_opt_t* options)
{
  switch(ast_id(*astp))
  {
    case TK_NOMINAL:
      if(!names_nominal(options, *astp, astp, false))
        return AST_FATAL;
      break;

    case TK_TYPEPARAM:
      if(!names_typeparam_def(options, *astp))
        return AST_FATAL;
      break;

    default: {}
  }

  return AST_OK;
}
