#include "names.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../type/subtype.h"
#include "../type/cap.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/typeparam.h"
#include "../pkg/package.h"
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

// Resolve each name in `type`, a part of an alias's body, that is one of the
// alias's own type parameters.
static bool resolve_alias_typeparams(pass_opt_t* opt, ast_t* type,
  ast_t* typeparams)
{
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    // Resolving a name replaces the node.
    ast_t* next = ast_sibling(child);

    if(!resolve_alias_typeparams(opt, child, typeparams))
      return false;

    child = next;
  }

  if((ast_id(type) != TK_NOMINAL) || (ast_id(ast_child(type)) != TK_NONE))
    return true;

  const char* name = ast_name(ast_childidx(type, 1));

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    if(ast_name(ast_child(tp)) == name)
      return names_nominal(opt, type, &type, false);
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
  // walk gets to the alias. In the copy of the body, the name of a type
  // parameter would find nothing, or a different type with the same name.
  if((ast_id(typeparams) != TK_NONE) &&
    ((pass_id)ast_checkflag(provides, AST_FLAG_PASS_MASK) <
      PASS_NAME_RESOLUTION) &&
    !resolve_alias_typeparams(opt, provides, typeparams))
    return false;

  if(!resolve_default_typeargs(opt, typeparams, typeargs, ast))
    return false;

  size_t written_args = ast_childcount(typeargs);

  if(!reify_defaults(typeparams, typeargs, true, opt))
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

  // Change to a typealiasref.
  bool synthesized = ast_checkflag(ast, AST_FLAG_SYNTHESIZED);

  REPLACE(astp,
    NODE(TK_TYPEALIASREF,
      TREE(id)
      TREE(typeargs)
      TREE(cap)
      TREE(eph)));

  if(synthesized)
    ast_setflag(*astp, AST_FLAG_SYNTHESIZED);

  // As in names_type, this applies a written `!` or `^` to #send* or #any*.
  type_set_start_cap(*astp, type_start_cap(*astp));
  ast_setdata(*astp, def);

  if(!expr)
    ast_resetpass(*astp, PASS_NAME_RESOLUTION);

  return true;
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

  REPLACE(astp,
    NODE(TK_TYPEPARAMREF,
      TREE(id)
      TREE(cap)
      TREE(ephemeral)));

  ast = *astp;

  if(synthesized)
    ast_setflag(ast, AST_FLAG_SYNTHESIZED);

  if(opt->check.frame->iftype_body != NULL)
    def = ast_get(ast, name);

  // The constraint of a type parameter with no written one is the type
  // parameter itself. In a method with an iftype guard, the name finds the
  // narrowed type parameter, which would make the guard hold for every type
  // argument.
  ast_t* parent = ast_parent(ast);

  if((ast_id(parent) == TK_TYPEPARAM) && (typeparam_root(parent) == parent) &&
    (typeparam_root(def) == parent))
    def = parent;

  ast_setdata(*astp, def);
  return true;
}

// A default type argument is a copy of its definition's default, which can be
// marked as past later passes than the type it is added to, as in a literal's
// class made during the expr pass. Mark the defaults that reify_defaults added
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

  set_default_cap(ast, def);

  // We keep the actual module id for printing out in errors, etc.
  ast_append(ast, mod_id);
  ast_replace(&mod_id, module_id(def, opt));

  // Store our definition for later use.
  ast_setdata(ast, def);

  if(!resolve_default_typeargs(opt, typeparams, typeargs, ast))
    return false;

  size_t written = ast_childcount(typeargs);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(!names_typeargs(opt, typeargs))
    return false;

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

ast_result_t pre_pass_names(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;

  // The walk resolves each node after its children. Resolve a type
  // parameter's default before the walk enters it, so that a use inside the
  // default that needs this same default sees the type parameter marked.
  if((ast_id(ast) == TK_TYPEPARAM) && (typeparam_origin(ast) == NULL) &&
    !resolve_default_typearg(options, ast, NULL))
    return AST_FATAL;

  return AST_OK;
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
