#include "type.h"
#include "../type/typealias.h"
#include "ponyassert.h"


static bool embed_struct_field_has_finaliser(pass_opt_t* opt, ast_t* field,
  ast_t* base)
{
  // Flatten's TK_EMBED handling rejects an embed field whose type, with
  // aliases expanded, isn't a class or struct.
  ast_t* def = typealias_nominal_def(ast_type(field));
  pony_assert(def != NULL);

  ast_t* final = ast_get(def, stringtab(opt->strtab, "_final"), NULL);

  if(final != NULL)
  {
    ast_error(opt->check.errors, base,
      "a struct cannot have a field with a _final method");

    if(field != base)
      ast_error_continue(opt->check.errors, field, "nested field is here");

    ast_error_continue(opt->check.errors, final, "_final method is here");

    return false;
  }

  ast_t* members = ast_childidx(def, 4);
  ast_t* member = ast_child(members);

  bool ok = true;

  while(member != NULL)
  {
    if(ast_id(member) == TK_EMBED)
    {
      if(!embed_struct_field_has_finaliser(opt, member, base))
        ok = false;
    }

    member = ast_sibling(member);
  }

  return ok;
}

bool verify_struct(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_STRUCT);

  ast_t* members = ast_childidx(ast, 4);
  ast_t* member = ast_child(members);

  bool ok = true;

  while(member != NULL)
  {
    if(ast_id(member) == TK_EMBED)
    {
      if(!embed_struct_field_has_finaliser(opt, member, member))
        ok = false;
    }

    member = ast_sibling(member);
  }

  return ok;
}

// An interface can't have a \noalloc\ method. The syntax pass rejects one
// written on the interface, so one here came from a provided trait.
static bool verify_interface_method_alloc(pass_opt_t* opt, ast_t* interface,
  ast_t* method)
{
  if(!ast_has_annotation(method, "noalloc", opt->strtab))
    return true;

  ast_error(opt->check.errors, ast_child(interface),
    "interface %s inherits the 'noalloc' method %s, but interfaces can't have "
    "'noalloc' methods", ast_name(ast_child(interface)),
    ast_name(ast_childidx(method, 1)));
  ast_error_continue(opt->check.errors, method,
    "the 'noalloc' method is declared here");
  return false;
}

bool verify_interface(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_INTERFACE);

  bool ok = true;

  AST_GET_CHILDREN(ast, id, typeparams, defcap, provides, members, c_api);
  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
      {
        const char* type_id_name = ast_name(ast_childidx(member, 1));

        if(is_name_private(type_id_name))
        {
          ast_error(opt->check.errors, ast_childidx(member, 1),
            "interfaces can't have private methods, only traits can");
          ok = false;
        }

        if(!verify_interface_method_alloc(opt, ast, member))
          ok = false;
        break;
      }
      case TK_METHODGROUP:
      {
        ast_t* default_method = ast_child(member);
        const char* type_id_name = ast_name(ast_childidx(default_method, 1));

        if(is_name_private(type_id_name))
        {
          ast_error(opt->check.errors, ast_childidx(default_method, 1),
            "interfaces can't have private methods, only traits can");
          ok = false;
        }

        // Report a method group once.
        for(ast_t* method = ast_child(member); method != NULL;
          method = ast_sibling(method))
        {
          if(!verify_interface_method_alloc(opt, ast, method))
          {
            ok = false;
            break;
          }
        }
        break;
      }
      default: {}
    }

    member = ast_sibling(member);
  }

  return ok;
}

