#include "sanitise.h"
#include "typeparam.h"
#include "../ast/astbuild.h"
#include "../ast/symtab.h"
#include "../pass/pass.h"
#include "ponyassert.h"
#include "cap.h"


// Whether `type` or a part of it is the one member left of a redundant union.
static bool contains_reduced_union(ast_t* type)
{
  if(ast_checkflag(type, AST_FLAG_WRITTEN_AS_UNION))
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(contains_reduced_union(child))
      return true;
  }

  return false;
}


// Collect the given type parameter
static void collect_type_param(ast_t* orig_param, ast_t* params, ast_t* args, pass_opt_t* opt)
{
  pony_assert(orig_param != NULL);

  // Get original type parameter info
  AST_GET_CHILDREN(orig_param, id, constraint, deflt);
  const char* name = ast_name(id);

  constraint = sanitise_written_type(constraint, opt);
  pony_assert(constraint != NULL);

  // New type parameter has the same constraint as the old one (sanitised)
  if(params != NULL)
  {
    BUILD(new_param, orig_param,
      NODE(TK_TYPEPARAM,
        ID(name)
        TREE(constraint)
        NONE));

    // The new type param is directly bound to the original, so store the
    // original in the data field for use in subtyping checks.
    ast_setdata(new_param, orig_param);

    // The declared constraint decides whether the new type parameter is
    // constructable, so record it if the one above is or can become different.
    // The original can be a narrowing, or a type parameter of an inherited
    // method. And the passes that run on the new type can merge what is left of
    // a redundant union into an intersection around it.
    if((typeparam_root(orig_param) != orig_param) ||
      (ast_type(orig_param) != NULL) ||
      contains_reduced_union(ast_childidx(orig_param, 1)))
      typeparam_record_written(new_param,
        typeparam_written_constraint(orig_param));

    ast_append(params, new_param);
    ast_setid(params, TK_TYPEPARAMS);
  }

  // New type arguments binds to old type parameter
  if(args != NULL)
  {
    BUILD(new_arg, orig_param,
      NODE(TK_NOMINAL,
        NONE  // Module
        ID(name)
        NONE  // Type args
        NONE  // cap
        NONE)); // ephemeral

    ast_append(args, new_arg);
    ast_setid(args, TK_TYPEARGS);
  }
}


void remap_collected_typeparams(ast_t* ast, ast_t* params)
{
  if(ast == NULL)
    return;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if(def != NULL)
    {
      ast_t* root = typeparam_root(def);

      for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
      {
        if(typeparam_root((ast_t*)ast_data(p)) == root)
        {
          ast_setdata(ast, p);
          break;
        }
      }
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    remap_collected_typeparams(child, params);
}


void own_collected_typeparams(ast_t* params)
{
  if(ast_id(params) != TK_TYPEPARAMS)
    return;

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    ast_setdata(p, p);
}


static bool declares_typeparam_without_case(ast_t* ast, const char* no_case,
  pass_opt_t* opt)
{
  if((ast_id(ast) == TK_TYPEPARAM) &&
    (symtab_name_without_case(ast_name(ast_child(ast)), opt->strtab) ==
      no_case))
    return true;

  // An iftype keeps the narrowed type parameters it rebinds in its last
  // child, and a guard in its third. A narrowing declares no new name.
  ast_t* store = NULL;

  if(ast_id(ast) == TK_IFTYPE)
    store = ast_childidx(ast, 3);
  else if(ast_id(ast) == TK_IFTYPEGUARD)
    store = ast_childidx(ast, 2);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if((child != store) &&
      declares_typeparam_without_case(child, no_case, opt))
      return true;
  }

  return false;
}


bool declares_typeparam_named(ast_t* ast, const char* name, pass_opt_t* opt)
{
  if(ast == NULL)
    return false;

  return declares_typeparam_without_case(ast,
    symtab_name_without_case(name, opt->strtab), opt);
}


void collect_type_params(ast_t* ast, ast_t** out_params, ast_t** out_args, pass_opt_t* opt)
{
  pony_assert(ast != NULL);

  // Create params and args as TK_NONE, we'll change them if we find any type
  // params
  ast_t* params = out_params ? ast_from(ast, TK_NONE) : NULL;
  ast_t* args = out_args ? ast_from(ast, TK_NONE) : NULL;

  // Find enclosing entity, or NULL if not within an entity
  ast_t* entity = ast;

  while(entity != NULL && ast_id(entity) != TK_INTERFACE &&
    ast_id(entity) != TK_TRAIT && ast_id(entity) != TK_PRIMITIVE &&
    ast_id(entity) != TK_STRUCT && ast_id(entity) != TK_CLASS &&
    ast_id(entity) != TK_ACTOR && ast_id(entity) != TK_TYPE)
  {
    entity = ast_parent(entity);
  }

  // Find enclosing method, or NULL if not within a method
  ast_t* method = ast;

  while(method != NULL && ast_id(method) != TK_FUN &&
    ast_id(method) != TK_NEW && ast_id(method) != TK_BE)
  {
    method = ast_parent(method);
  }

  // A field initialiser isn't nested in the constructor it was copied into.
  if(ast_in_type_field_init(ast))
    method = NULL;

  // Collect type parameters defined on the entity (if within an entity)
  if(entity != NULL)
  {
    ast_t* entity_t_params = ast_childidx(entity, 1);

    for(ast_t* p = ast_child(entity_t_params); p != NULL; p = ast_sibling(p))
      collect_type_param(p, params, args, opt);
  }

  // Collect type parameters defined on the method (if within a method)
  if(method != NULL)
  {
    ast_t* method_t_params = ast_childidx(method, 2);

    for(ast_t* p = ast_child(method_t_params); p != NULL; p = ast_sibling(p))
      collect_type_param(p, params, args, opt);
  }

  // A constraint can mention the type parameters being collected. Point it at
  // the new parameters.
  if((params != NULL) && (ast_id(params) == TK_TYPEPARAMS))
  {
    for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
      remap_collected_typeparams(ast_childidx(p, 1), params);
  }

  if(out_params != NULL)
    *out_params = params;

  if(out_args != NULL)
    *out_args = args;
}


// Sanitise the given type (sub)AST, which has already been copied: record it
// as past the syntax pass, so the passes after it run on it again where it is
// placed. Type parameter
// and type alias references keep the definition they refer to; the type can
// be placed in a type whose own scope gives their names another meaning, and
// the anonymous type that receives a type parameter reference points it at
// its own parameter by identity (see collect_type_params).
static void sanitise(ast_t** astp, pass_opt_t* opt)
{
  pony_assert(astp != NULL);

  ast_t* type = *astp;
  pony_assert(type != NULL);

  token_id id = ast_id(type);

  // A recorded capability change, an arrow's record of whole-type `!` and `^`
  // steps, and an arrow's view context are not source and no pass processes
  // them. An arrow keeps its record and its view context: both are part of
  // what the type means. A type parameter reference in a view context keeps
  // its capability, because no pass would set it again.
  if((id == TK_CAPENTRY) || (id == TK_VIEWMODS) || (id == TK_VIEWCTX))
    return;

  // A type the compiler builds can hold forms source can't, such as a
  // capability set from a narrowed constraint or a capability on a type alias
  // reference.
  ast_pass_record(type, PASS_SYNTAX);

  if(id == TK_TYPEPARAMREF)
  {
    // Later passes re-derive start capability and ephemerality from the
    // constraint; keep recorded changes and starting ephemerality, but drop a
    // written ! or ^.
    type_set_start_cap(type, TK_NONE);
    type_set_eph(type, TK_NONE);
    type_apply_eph(type, CAP_EPH_STRIP, type);

    ast_pass_record(ast_child(type), PASS_SYNTAX);
    return;
  }

  for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
    sanitise(&p, opt);
}


static void sanitise_keep_ephemerality(ast_t* clean, ast_t* from);

static void sanitise_keep_arrow_ephemerality(ast_t* clean, ast_t* from)
{
  if(ast_id(clean) == TK_ARROW)
  {
    // Ephemerality on the left side of a viewpoint arrow (such as `T^` in
    // `T^->X`) is part of the viewpoint origin rather than inherited from a
    // type parameter constraint, so keep it when sanitising the type.
    sanitise_keep_ephemerality(ast_child(clean), ast_child(from));
    sanitise_keep_arrow_ephemerality(ast_childidx(clean, 1),
      ast_childidx(from, 1));
    return;
  }

  for(ast_t* c = ast_child(clean), *f = ast_child(from);
    (c != NULL) && (f != NULL); c = ast_sibling(c), f = ast_sibling(f))
    sanitise_keep_arrow_ephemerality(c, f);
}


ast_t* sanitise_type(ast_t* type, pass_opt_t* opt)
{
  pony_assert(type != NULL);

  ast_t* new_type = ast_dup(type);
  sanitise(&new_type, opt);
  sanitise_keep_arrow_ephemerality(new_type, type);
  return new_type;
}


ast_t* sanitise_written_type(ast_t* type, pass_opt_t* opt)
{
  ast_t* clean = sanitise_type(type, opt);
  sanitise_keep_ephemerality(clean, type);
  return clean;
}


// Puts back the ephemerality of each type parameter reference in `clean`, a
// type that sanitise_type made from `from`. sanitise_type clears it so that a
// later pass works it out from the parameter's constraint. One that is part of
// the type, such as the `^` of a written `A^`, has to be kept.
static void sanitise_keep_ephemerality(ast_t* clean, ast_t* from)
{
  if(ast_id(clean) == TK_TYPEPARAMREF)
  {
    ast_t* eph = ast_childidx(clean, 2);
    ast_replace(&eph, ast_dup(ast_childidx(from, 2)));

    if(cap_series_ends_in_view(from))
      cap_series_copy_entries(clean, from);

    return;
  }

  for(ast_t* c = ast_child(clean), *f = ast_child(from);
    (c != NULL) && (f != NULL); c = ast_sibling(c), f = ast_sibling(f))
    sanitise_keep_ephemerality(c, f);
}
