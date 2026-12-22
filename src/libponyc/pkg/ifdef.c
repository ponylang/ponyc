#include "ifdef.h"
#include "buildflagset.h"
#include "../ast/ast.h"
#include "../ast/astbuild.h"
#include "../ast/lexer.h"
#include "../ast/symtab.h"
#include "platformfuns.h"
#include "program.h"
#include "../pass/pass.h"
#include "ponyassert.h"
#include <stdio.h>
#include <string.h>


// Normalise the given ifdef condition.
static void cond_normalise(ast_t** astp, pass_opt_t* opt)
{
  pony_assert(astp != NULL);

  ast_t* ast = *astp;
  pony_assert(ast != NULL);

  switch(ast_id(ast))
  {
    case TK_AND:
    {
      ast_setid(ast, TK_IFDEFAND);

      AST_GET_CHILDREN(ast, left, right, question);
      pony_assert(ast_id(question) == TK_NONE);
      ast_remove(question);
      cond_normalise(&left, opt);
      cond_normalise(&right, opt);
      break;
    }

    case TK_OR:
    {
      ast_setid(ast, TK_IFDEFOR);

      AST_GET_CHILDREN(ast, left, right, question);
      pony_assert(ast_id(question) == TK_NONE);
      ast_remove(question);
      cond_normalise(&left, opt);
      cond_normalise(&right, opt);
      break;
    }

    case TK_NOT:
    {
      ast_setid(ast, TK_IFDEFNOT);

      AST_GET_CHILDREN(ast, child);
      cond_normalise(&child, opt);
      break;
    }

    case TK_STRING:
    {
      ast_setid(ast, TK_ID);

      REPLACE(astp,
        NODE(TK_IFDEFFLAG,
          TREE(*astp)));

      break;
    }

    case TK_REFERENCE:
    {
      const char* name = ast_name(ast_child(ast));
      if(strcmp(name, OS_POSIX_NAME) == 0)
      {
        REPLACE(astp,
          NODE(TK_IFDEFOR,
            NODE(TK_IFDEFOR,
              NODE(TK_IFDEFFLAG, ID(OS_LINUX_NAME))
              NODE(TK_IFDEFFLAG, ID(OS_MACOSX_NAME)))
            NODE(TK_IFDEFFLAG, ID(OS_BSD_NAME))));
        break;
      }

      ast_setid(ast, TK_IFDEFFLAG);
      break;
    }

    case TK_SEQ:
    {
      // Remove the sequence node.
      pony_assert(ast_childcount(ast) == 1);
      ast_t* child = ast_pop(ast);
      pony_assert(child != NULL);

      cond_normalise(&child, opt);
      ast_replace(astp, child);
      break;
    }

    case TK_IFDEFAND:
    case TK_IFDEFOR:
    case TK_IFDEFNOT:
    case TK_IFDEFFLAG:
      // Already normalised.
      break;

    default:
      pony_assert(0);
      break;
  }
}


// Evaluate the given ifdef condition for the given config, or our target build
// if no config is given.
static bool cond_eval(ast_t* ast, buildflagset_t* config, bool release,
  pass_opt_t* opt)
{
  pony_assert(ast != NULL);

  switch(ast_id(ast))
  {
    case TK_NONE:
      // No condition to evaluate
      return true;

    case TK_IFDEFAND:
    {
      AST_GET_CHILDREN(ast, left, right);
      return cond_eval(left, config, release, opt) &&
        cond_eval(right, config, release, opt);
    }

    case TK_IFDEFOR:
    {
      AST_GET_CHILDREN(ast, left, right);
      return cond_eval(left, config, release, opt) ||
        cond_eval(right, config, release, opt);
    }

    case TK_IFDEFNOT:
      return !cond_eval(ast_child(ast), config, release, opt);

    case TK_IFDEFFLAG:
    {
      const char* name = ast_name(ast_child(ast));

      if(config != NULL)
        // Lookup flag in given config.
        return buildflagset_get(config, name);

      // No config given, lookup platform flag for current build.
      bool val;
      if(os_is_target(name, release, &val, opt))
      {
        return val;
      }

      // Not a platform flag, must be a user flag.
      return is_userflag_defined(opt->user_flags, name);
    }

    default:
      pony_assert(0);
      return false;
  }
}


// Find the build config flags used in the given ifdef condition.
static void find_flags_in_cond(ast_t* ast, buildflagset_t* config)
{
  pony_assert(ast != NULL);
  pony_assert(config != NULL);

  switch(ast_id(ast))
  {
    case TK_NONE:
      // No guard, no flags.
      break;

    case TK_IFDEFAND:
    case TK_IFDEFOR:
    {
      AST_GET_CHILDREN(ast, left, right);
      find_flags_in_cond(left, config);
      find_flags_in_cond(right, config);
      break;
    }

    case TK_IFDEFNOT:
      find_flags_in_cond(ast_child(ast), config);
      break;

    case TK_IFDEFFLAG:
    {
      const char* name = ast_name(ast_child(ast));
      buildflagset_add(config, name);
      break;
    }

    default:
      pony_assert(0);
      break;
  }
}


// Find the build config flags used in the guard conditions for all FFI
// declarations for the specified FFI name in the specified module.
static bool find_decl_flags(ast_t* module, const char* ffi_name,
  buildflagset_t* config)
{
  pony_assert(module != NULL);
  pony_assert(ffi_name != NULL);
  pony_assert(config != NULL);

  bool had_decl = false;

  // FFI declarations are module wide, so check all files in module.
  for(ast_t* m = ast_child(module); m != NULL; m = ast_sibling(m))
  {
    // Find all the FFI declarations in this file.
    for(ast_t* use = ast_child(m); use != NULL; use = ast_sibling(use))
    {
      if(ast_id(use) == TK_USE)
      {
        AST_GET_CHILDREN(use, alias, decl, guard);

        if(ast_id(decl) == TK_FFIDECL && ffi_name == ast_name(ast_child(decl)))
        {
          // We have an FFI declaration for the specified name.
          had_decl = true;

          if(ast_id(guard) != TK_NONE)
            find_flags_in_cond(guard, config);
        }
      }
    }
  }

  return had_decl;
}


typedef struct ffi_decl_t
{
  ast_t* decl;
  const char* config;
} ffi_decl_t;


// Find the declaration for the specified FFI name that is valid for the given
// build config.
// The declaration found is stored in the given decl info argument.
// There must be exactly one valid declaration.
// If a declaration is already specified in the given decl info this must be
// the same as the one found.
// All other cases are errors, which will be reported by this function.
// Returns: true on success, false on failure.
static bool find_decl_for_config(ast_t* call, ast_t* module,
  const char* ffi_name, buildflagset_t* config, ffi_decl_t* decl_info,
  pass_opt_t* opt)
{
  pony_assert(call != NULL);
  pony_assert(module != NULL);
  pony_assert(ffi_name != NULL);
  pony_assert(config != NULL);
  pony_assert(decl_info != NULL);

  bool had_valid_decl = false;

  // FFI declarations are module wide, so check all files in module.
  for(ast_t* m = ast_child(module); m != NULL; m = ast_sibling(m))
  {
    // Find all the FFI declarations in this file.
    for(ast_t* use = ast_child(m); use != NULL; use = ast_sibling(use))
    {
      if(ast_id(use) == TK_USE)
      {
        AST_GET_CHILDREN(use, alias, decl, guard);

        if(ast_id(decl) == TK_FFIDECL && ffi_name == ast_name(ast_child(decl)))
        {
          // We have an FFI declaration for the specified name.
          if(cond_eval(guard, config, false, opt))
          {
            // This declaration is valid for this config.
            had_valid_decl = true;

            if(decl_info->decl != NULL)
            {
              // We already have a decalaration, is it the same one?
              if(decl_info->decl != decl)
              {
                ast_error(opt->check.errors, call,
                  "Multiple possible declarations for FFI call");
                ast_error_continue(opt->check.errors, decl_info->decl,
                  "This declaration valid for config: %s", decl_info->config);
                ast_error_continue(opt->check.errors, decl,
                  "This declaration valid for config: %s",
                  buildflagset_print(config));
                return false;
              }
            }
            else
            {
              // Store the declaration found.
              // We store the config string incase we need it for error
              // messages later. We stringtab it because the version we are
              // given is in a temporary buffer.
              decl_info->decl = decl;
              decl_info->config = stringtab(opt->strtab, buildflagset_print(config));
            }
          }
        }
      }
    }
  }

  if(!had_valid_decl)
  {
    ast_error(opt->check.errors, call,
      "No FFI declaration found for '%s' in config: %s", ffi_name,
      buildflagset_print(config));
    return false;
  }

  return true;
}


// Check the number of configs we have to process and print a warning if it's a
// lot.
static void check_config_count(buildflagset_t* config, ast_t* location)
{
  pony_assert(config != NULL);
  pony_assert(location != NULL);

  double config_count = buildflagset_configcount(config);

  if(config_count > 10000)
  {
    source_t* source = ast_source(location);
    const char* file = NULL;

    if(source != NULL)
      file = source->file;

    if(file == NULL)
      file = "";

    printf("Processing %g configs at %s:" __zu ", this may take some time\n",
      config_count, file, ast_line(location));
  }
}


// Whether the given condition is true for any config.
static bool cond_possible(ast_t* cond, pass_opt_t* opt)
{
  buildflagset_t* config = buildflagset_create();
  find_flags_in_cond(cond, config);
  check_config_count(config, cond);
  buildflagset_startenum(config);
  bool possible = false;

  while(!possible && buildflagset_next(config))
    possible = cond_eval(cond, config, false, opt);

  buildflagset_free(config);
  return possible;
}


// Find the declaration for the given FFI call that is valid for the given
// build config, within the specified ifdef condition (NULL for none).
// Returns: true on success, false on failure.
static bool find_ffi_decl(ast_t* ast, ast_t* module, ast_t* ifdef_cond,
  ast_t** out_decl, pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  pony_assert(module != NULL);
  pony_assert(out_decl != NULL);

  const char* ffi_name = ast_name(ast_child(ast));
  buildflagset_t* config = buildflagset_create();

  // Find all the relevant build flags.
  if(ifdef_cond != NULL)
    find_flags_in_cond(ifdef_cond, config);

  if(!find_decl_flags(module, ffi_name, config))
  {
    // There are no declarations for this FFI.
    buildflagset_free(config);
    *out_decl = NULL;
    return true;
  }

  check_config_count(config, ast);
  ffi_decl_t decl_info = { NULL, NULL };
  buildflagset_startenum(config);

  while(buildflagset_next(config))
  {
    if(ifdef_cond == NULL || cond_eval(ifdef_cond, config, false, opt))
    {
      // ifdef condition true, or not in an ifdef.
      // Look for valid FFI declaration.
      if(!find_decl_for_config(ast, module, ffi_name, config, &decl_info, opt))
      {
        // Config has failed.
        buildflagset_free(config);
        return false;
      }

      pony_assert(decl_info.decl != NULL);
    }
  }

  buildflagset_free(config);
  pony_assert(decl_info.decl != NULL);
  *out_decl = decl_info.decl;
  return true;
}


bool ifdef_cond_normalise(ast_t** astp, pass_opt_t* opt)
{
  pony_assert(astp != NULL);
  pony_assert(*astp != NULL);

  if(ast_id(*astp) == TK_NONE)  // No condition to normalise.
    return true;

  cond_normalise(astp, opt);

  // Check whether condition can ever be true.
  return cond_possible(*astp, opt);
}


// The values that a condition can have.
typedef struct cond_values_t
{
  bool can_be_true;
  bool can_be_false;
} cond_values_t;

// The values that the given condition can have for the given data model.
static cond_values_t cond_values(ast_t* ast, data_model_t model)
{
  cond_values_t r = {true, true};

  switch(ast_id(ast))
  {
    case TK_IFDEFAND:
    case TK_IFDEFOR:
    {
      AST_GET_CHILDREN(ast, left, right);
      cond_values_t a = cond_values(left, model);
      cond_values_t b = cond_values(right, model);

      if(ast_id(ast) == TK_IFDEFAND)
      {
        r.can_be_true = a.can_be_true && b.can_be_true;
        r.can_be_false = a.can_be_false || b.can_be_false;
      } else {
        r.can_be_true = a.can_be_true || b.can_be_true;
        r.can_be_false = a.can_be_false && b.can_be_false;
      }
      break;
    }

    case TK_IFDEFNOT:
    {
      cond_values_t a = cond_values(ast_child(ast), model);
      r.can_be_true = a.can_be_false;
      r.can_be_false = a.can_be_true;
      break;
    }

    case TK_IFDEFFLAG:
    {
      const char* name = ast_name(ast_child(ast));
      data_model_t flag = DATA_MODEL_ALL;

      if(strcmp(name, OS_ILP32_NAME) == 0)
        flag = DATA_MODEL_ILP32;
      else if(strcmp(name, OS_LLP64_NAME) == 0)
        flag = DATA_MODEL_LLP64;
      else if(strcmp(name, OS_LP64_NAME) == 0)
        flag = DATA_MODEL_LP64;

      if(flag != DATA_MODEL_ALL)
      {
        r.can_be_true = flag == model;
        r.can_be_false = flag != model;
      }
      break;
    }

    default:
      pony_assert(0);
      break;
  }

  return r;
}


static const struct
{
  data_model_t model;
  const char* excluded_annotation;
} data_models[] =
{
  { DATA_MODEL_ILP32, "ponyint_not_ilp32" },
  { DATA_MODEL_LLP64, "ponyint_not_llp64" },
  { DATA_MODEL_LP64, "ponyint_not_lp64" }
};

static const size_t data_model_count =
  sizeof(data_models) / sizeof(data_models[0]);


int ifdef_data_models(ast_t* cond)
{
  pony_assert(cond != NULL);

  int models = 0;

  for(size_t i = 0; i < data_model_count; i++)
  {
    if(cond_values(cond, data_models[i].model).can_be_true)
      models |= data_models[i].model;
  }

  return models;
}


void data_models_mark(ast_t* ast, int models, pass_opt_t* opt)
{
  pony_assert(ast != NULL);

  for(size_t i = 0; i < data_model_count; i++)
  {
    if((models & data_models[i].model) == 0)
      ast_add_internal_annotation(ast, data_models[i].excluded_annotation,
        opt->strtab);
  }
}


int data_models_at(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);

  int models = DATA_MODEL_ALL;

  for(; ast != NULL; ast = ast_parent(ast))
  {
    for(size_t i = 0; i < data_model_count; i++)
    {
      if(ast_has_annotation(ast, data_models[i].excluded_annotation,
        opt->strtab))
        models &= ~data_models[i].model;
    }

    // The expr pass marks the branches of an ifdef when it removes the ifdef,
    // which is after it has checked them.
    ast_t* parent = ast_parent(ast);

    if((parent != NULL) && (ast_id(parent) == TK_IFDEF))
    {
      AST_GET_CHILDREN(parent, cond, then_clause, else_clause, else_cond);

      if(ast == then_clause)
        models &= ifdef_data_models(cond);
      else if(ast == else_clause)
        models &= ifdef_data_models(else_cond);
    }
  }

  return models;
}


bool ifdef_cond_eval(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);

  if(ast_id(ast) == TK_NONE)  // No condition to evaluate
    return true;

  return cond_eval(ast, NULL, opt->release, opt);
}


ast_t* ifdef_enclosing_cond(typecheck_t* t, pass_opt_t* opt)
{
  ast_t* outer = t->frame->literal_ifdef_cond;
  ast_t* inner = t->frame->ifdef_cond;

  if((outer == NULL) || (inner == NULL))
    return ast_dup((outer != NULL) ? outer : inner);

  ast_t* both = ast_from(inner, TK_IFDEFAND);
  ast_append(both, outer);
  ast_append(both, inner);

  if(cond_possible(both, opt))
    return both;

  ast_free_unattached(both);
  return ast_dup(inner);
}


bool ffi_get_decl(typecheck_t* t, ast_t* ast, ast_t** out_decl,
  pass_opt_t* opt)
{
  pony_assert(t != NULL);
  pony_assert(ast != NULL);
  pony_assert(out_decl != NULL);

  const char* ffi_name = ast_name(ast_child(ast));

  // Get the symbol table for our containing ifdef (if any) directly. We can't
  // just search up through scopes as normal since FFI declarations in outer
  // scopes may not be valid within our ifdef.
  ast_t* ifdef = t->frame->ifdef_clause;
  pony_assert(ifdef != NULL);

  symtab_t* symtab = ast_get_symtab(ifdef);
  sym_status_t status;
  ast_t* decl = symtab_find(symtab, ffi_name, &status);

  if(status == SYM_ERROR)
    // We've already found an error with that FFI name in this context.
    return false;

  if(status == SYM_NONE)
  {
    // We've not looked that up yet.
    pony_assert(decl == NULL);
    ast_t* cond = ifdef_enclosing_cond(t, opt);
    bool found = find_ffi_decl(ast, t->frame->module, cond, &decl, opt);
    ast_free_unattached(cond);

    if(!found)
    {
      // That went wrong. Record that so we don't try again.
      bool ok = symtab_add(symtab, ffi_name, NULL, SYM_ERROR, opt->strtab);
      (void)ok;
      pony_assert(ok);
      return false;
    }

    // Store declaration found for next time, including if we found nothing.
    bool ok = symtab_add(symtab, ffi_name, decl, SYM_FFIDECL, opt->strtab);
    (void)ok;
    pony_assert(ok);
  } else {
    pony_assert(status == SYM_FFIDECL);
  }

  *out_decl = decl;
  return true;
}


bool ifdef_excludes_method(ast_t* method, pass_opt_t* opt)
{
  ast_t* def = ast_parent(method);

  if((def != NULL) && (ast_id(def) == TK_METHODGROUP))
    def = ast_parent(def);

  if((def != NULL) && (ast_id(def) == TK_MEMBERS))
    def = ast_parent(def);

  if((def == NULL) || !ast_checkflag(def, AST_FLAG_OBJECT_LITERAL))
    return false;

  ast_t* literal_ifdef = program_literal_ifdef(def);

  if((literal_ifdef == NULL) ||
    ifdef_cond_eval(ast_child(literal_ifdef), opt))
    return false;

  // A default argument is copied to the calls that use it, and they can be in
  // code for our target.
  for(const anon_key_t* key = program_anon_key(def); key != NULL;
    key = program_anon_key(key->enclosing))
  {
    if(key->slot == ANON_SLOT_PARAM_DEFAULT)
      return false;
  }

  return true;
}


bool ifdef_excludes_ffi_call(ast_t* method, ast_t* decl, pass_opt_t* opt)
{
  pony_assert(ast_id(decl) == TK_FFIDECL);
  ast_t* use = ast_parent(decl);
  pony_assert(ast_id(use) == TK_USE);

  return !ifdef_cond_eval(ast_childidx(use, 2), opt) &&
    ifdef_excludes_method(method, opt);
}


bool ffi_is_by_value(ast_t* decl, strtable_t* strtab)
{
  pony_assert(ast_id(decl) == TK_FFIDECL);
  AST_GET_CHILDREN(decl, id, result, params);

  if(ast_has_annotation(ast_child(result), "by_value", strtab))
    return true;

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    if(ast_has_annotation(param, "by_value", strtab))
      return true;
  }

  return false;
}
