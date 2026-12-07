#include "names.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../type/reify.h"
#include "../type/typeparam.h"
#include "../pkg/package.h"
#include "ponyassert.h"

static bool resolve_default_typeargs(pass_opt_t* opt, ast_t* typeparams)
{
  for(ast_t* tp = ast_child(typeparams);
    tp != NULL;
    tp = ast_sibling(tp))
  {
    ast_t* defarg = ast_childidx(tp, 2);

    if(ast_id(defarg) != TK_NONE)
    {
      if(ast_visit_scope(&defarg, NULL, pass_names, opt,
        PASS_NAME_RESOLUTION) != AST_OK)
        return false;
    }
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

static bool names_typealias(pass_opt_t* opt, ast_t** astp, ast_t* def,
  bool expr)
{
  ast_t* ast = *astp;
  AST_GET_CHILDREN(ast, pkg, id, typeargs, cap, eph);

  // The alias body is name-resolved by the top-down names-pass walk;
  // recursion through aliases is legal and checked later by
  // PASS_TYPEALIAS_RECURSION.
  AST_GET_CHILDREN(def, alias_id, typeparams, def_cap, provides);

  if(!resolve_default_typeargs(opt, typeparams))
    return false;

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(!names_typeargs(opt, typeargs))
    return false;

  if(expr)
  {
    if(!check_constraints(typeargs, typeparams, typeargs, true, opt))
      return false;
  }

  // Change to a typealiasref.
  REPLACE(astp,
    NODE(TK_TYPEALIASREF,
      TREE(id)
      TREE(typeargs)
      TREE(cap)
      TREE(eph)));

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
  REPLACE(astp,
    NODE(TK_TYPEPARAMREF,
      TREE(id)
      TREE(cap)
      TREE(ephemeral)));

  ast = *astp;

  if(opt->check.frame->iftype_body != NULL)
    def = ast_get(ast, name, NULL);

  ast_setdata(*astp, def);
  return true;
}

static bool names_type(pass_opt_t* opt, ast_t** astp, ast_t* def)
{
  ast_t* ast = *astp;
  AST_GET_CHILDREN(ast, mod_id, id, typeargs, cap, eph);
  AST_GET_CHILDREN(def, def_id, typeparams, def_cap);
  token_id tcap = ast_id(cap);

  if(tcap == TK_NONE)
  {
    tcap = ast_id(def_cap);
  }

  ast_setid(cap, tcap);

  // We keep the actual module id for printing out in errors, etc.
  ast_append(ast, mod_id);
  ast_replace(&mod_id, module_id(def, opt));

  // Store our definition for later use.
  ast_setdata(ast, def);

  if(!resolve_default_typeargs(opt, typeparams))
    return false;

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(!names_typeargs(opt, typeargs))
    return false;

  return true;
}

static ast_t* get_module_scope(pass_opt_t* opt, ast_t* scope, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_NOMINAL);
  ast_t* mod_id = ast_child(ast);

  // Find our actual module.
  if(ast_id(mod_id) != TK_NONE)
  {
    const char* name = ast_name(mod_id);

    if(is_name_internal_test(name))
      scope = ast_get(ast_nearest(scope, TK_PROGRAM), name, NULL);
    else
      scope = ast_get(scope, name, NULL);

    if((scope == NULL) || (ast_id(scope) != TK_MODULE))
    {
      ast_error(opt->check.errors, mod_id, "can't find module '%s'", name);
      return NULL;
    }
  }

  return scope;
}

ast_t* names_def(pass_opt_t* opt, ast_t* ast)
{
  ast_t* def = (ast_t*)ast_data(ast);

  if(def != NULL)
    return def;

  AST_GET_CHILDREN(ast, mod_id, type_id, typeparams, cap, eph);
  ast_t* scope = get_module_scope(opt, ast, ast);

  return ast_get(scope, ast_name(type_id), NULL);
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

  ast_t* def = ast_get(r_scope, name, NULL);

  bool r = true;

  if(def == NULL)
  {
    ast_error(opt->check.errors, type_id,
      "can't find definition of '%s'", name);
    r = false;
  } else {
    // Check for a private type.
    if(!local_module && is_name_private(name))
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
      return names_type(opt, astp, def);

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
  ast_t* existing = ast_get_case(file, name, NULL, opt->strtab);

  if(existing != NULL)
  {
    ast_t* exact = ast_get(file, name, NULL);
    ast_error(opt->check.errors, ast, "type parameter shadows existing type");
    ast_error_continue(opt->check.errors, existing,
      (exact == NULL) ?
        "existing type differs only by case" :
        "existing type is defined here");
    return false;
  }

  return true;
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
