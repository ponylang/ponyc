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
        break;
      }
      default: {}
    }

    member = ast_sibling(member);
  }

  return ok;
}

