#include "genexport.h"
#include "genname.h"
#include "../ast/ast.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../ast/stringtab.h"
#include "../pkg/package.h"
#include "../reach/reach.h"
#include "../type/assemble.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "paths.h"
#include "ponyassert.h"
#include "../../common/create_file.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

# define PATH_SLASH '/'

// The name of a generated header, or of a C function in one.
typedef struct c_name_t
{
  const char* name;

  // The package that the header or the function is for.
  ast_t* package;

  // The `use` of the package that the name comes from, or NULL for the
  // program's own package.
  ast_t* use;
} c_name_t;

static size_t c_name_hash(c_name_t* n)
{
  return ponyint_hash_ptr(n->name);
}

static bool c_name_cmp(c_name_t* a, c_name_t* b)
{
  return a->name == b->name;
}

static void c_name_free(c_name_t* n)
{
  POOL_FREE(c_name_t, n);
}

DECLARE_HASHMAP(c_names, c_names_t, c_name_t);
DEFINE_HASHMAP(c_names, c_names_t, c_name_t, c_name_hash, c_name_cmp,
  c_name_free);

// Record the name of a header or of a function for `package`. Report an error
// and return false if another package has that name. `name` has to be in the
// string table. `use` is NULL for the program's own package. Add the names of
// that package last, because an error about one of them is reported at the
// `use` of the other package.
static bool add_c_name(c_names_t* names, const char* name, bool is_header,
  ast_t* package, ast_t* use, pass_opt_t* opt)
{
  c_name_t key = {name, NULL, NULL};
  size_t index = HASHMAP_UNKNOWN;
  c_name_t* other = c_names_get(names, &key, &index);

  if(other == NULL)
  {
    c_name_t* n = POOL_ALLOC(c_name_t);
    n->name = name;
    n->package = package;
    n->use = use;
    c_names_put(names, n);
    return true;
  }

  if(other->package == package)
    return true;

  errors_t* errors = opt->check.errors;
  const char* kind = is_header ? "header" : "function";
  ast_t* at = (use != NULL) ? use : other->use;
  const char* path = ast_name(ast_childidx(at, 1));
  const char* new_name =
    (strcmp(resolve_use_name(at), "other") == 0) ? "another" : "other";

  if(use != NULL)
  {
    ast_error(errors, at, "two packages have the same C %s '%s': %s and %s",
      kind, name, module_path(other->package), module_path(package));
    ast_error_continue(errors, other->use, "the other package is used here");
    ast_error_continue(errors, at,
      "use one of them by a different name, as in: use %s = \"%s\"",
      new_name, path);
  } else {
    ast_error(errors, at, "package %s has the same C %s '%s' as the program",
      module_path(other->package), kind, name);
    ast_error_continue(errors, at,
      "use the package by a different name, as in: use %s = \"%s\"",
      new_name, path);
  }

  ast_error_continue(errors, at, "C code then has to include %s_export.h for "
    "it, and call functions that start with %s_", new_name, new_name);

  if((use == NULL) && is_header)
    ast_error_continue(errors, at,
      "or give the program a different name with --bin-name");

  return false;
}

static const char* c_type_for_pony_name(const char* name)
{
  if(strcmp(name, "Bool") == 0) return "bool";
  if(strcmp(name, "I8") == 0) return "int8_t";
  if(strcmp(name, "I16") == 0) return "int16_t";
  if(strcmp(name, "I32") == 0) return "int32_t";
  if(strcmp(name, "I64") == 0) return "int64_t";
  if(strcmp(name, "I128") == 0) return "__int128_t";
  if(strcmp(name, "ILong") == 0) return "long";
  if(strcmp(name, "ISize") == 0) return "intptr_t";
  if(strcmp(name, "U8") == 0) return "uint8_t";
  if(strcmp(name, "U16") == 0) return "uint16_t";
  if(strcmp(name, "U32") == 0) return "uint32_t";
  if(strcmp(name, "U64") == 0) return "uint64_t";
  if(strcmp(name, "U128") == 0) return "__uint128_t";
  if(strcmp(name, "ULong") == 0) return "unsigned long";
  if(strcmp(name, "USize") == 0) return "size_t";
  if(strcmp(name, "F32") == 0) return "float";
  if(strcmp(name, "F64") == 0) return "double";
  return NULL;
}

// `type`, from the signature of `fun`, with the type arguments of the exported
// type in place. If that gives an alias, returns what the alias is for. The
// caller frees the result with ast_free_unattached.
static ast_t* export_signature_type(deferred_reification_t* fun, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* r_type = deferred_reify(fun, type, opt);

  if(ast_id(r_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(r_type);
    pony_assert(unfolded != NULL);
    ast_free_unattached(r_type);
    r_type = unfolded;
  }

  return r_type;
}

static void print_c_type(printbuf_t* buf, deferred_reification_t* fun,
  ast_t* type, bool is_result, pass_opt_t* opt)
{
  ast_t* r_type = export_signature_type(fun, type, opt);
  pony_assert((ast_id(r_type) != TK_ARROW) &&
    (ast_id(r_type) != TK_TYPEPARAMREF));
  const char* c_name = NULL;

  if(is_result && is_none(r_type))
    c_name = "void";
  else if(ast_id(r_type) == TK_NOMINAL)
    c_name = c_type_for_pony_name(ast_name(ast_childidx(r_type, 1)));

  printbuf(buf, "%s", (c_name != NULL) ? c_name : "void*");
  ast_free_unattached(r_type);
}

bool module_has_exports(ast_t* module, pass_opt_t* opt)
{
  for(ast_t* file = ast_child(module); file != NULL;
    file = ast_sibling(file))
  {
    for(ast_t* node = ast_child(file); node != NULL;
      node = ast_sibling(node))
    {
      token_id id = ast_id(node);

      if(id != TK_CLASS && id != TK_PRIMITIVE && id != TK_STRUCT &&
        id != TK_ACTOR && id != TK_TYPE)
        continue;

      if(ast_has_annotation(node, "c_api", opt->strtab))
        return true;
    }
  }

  return false;
}

ast_t* export_type(ast_t* node, pass_opt_t* opt)
{
  ast_t* def = node;
  ast_t* typeargs = NULL;
  ast_t* unfolded = NULL;

  if(ast_id(node) == TK_TYPE)
  {
    ast_t* type = ast_child(ast_childidx(node, 3));

    if((type != NULL) && (ast_id(type) == TK_TYPEALIASREF))
      type = unfolded = typealias_unfold(type);

    if((type == NULL) || (ast_id(type) != TK_NOMINAL))
    {
      if(unfolded != NULL)
        ast_free_unattached(unfolded);

      return NULL;
    }

    def = (ast_t*)ast_data(type);
    typeargs = ast_childidx(type, 2);
  }

  ast_t* nominal = type_builtin_args(opt, def, ast_name(ast_child(def)),
    typeargs);

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return nominal;
}

// Whether `type`, from the signature of `fun`, has a C type. A tuple doesn't,
// and neither does a viewpoint that gives no type, such as `tag->Foo`.
static bool has_c_type(deferred_reification_t* fun, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* r_type = export_signature_type(fun, type, opt);
  token_id id = ast_id(r_type);
  ast_free_unattached(r_type);
  return (id != TK_TUPLETYPE) && (id != TK_ARROW);
}

static bool should_export_method(deferred_reification_t* fun, pass_opt_t* opt)
{
  AST_GET_CHILDREN(fun->ast, cap, id, typeparams, params, result, guard,
    can_error);

  if((ast_id(cap) == TK_AT) || (ast_name(id)[0] == '_') ||
    (ast_id(typeparams) != TK_NONE) || (ast_id(can_error) == TK_QUESTION))
    return false;

  if(!has_c_type(fun, result, opt))
    return false;

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    if(!has_c_type(fun, ast_childidx(param, 1), opt))
      return false;
  }

  return true;
}

deferred_reification_t* export_method(ast_t* type, ast_t* member,
  pass_opt_t* opt)
{
  ast_t* method = (ast_id(member) == TK_METHODGROUP) ?
    ast_child(member) : member;

  AST_GET_CHILDREN(method, cap, id);

  // A bare function has no receiver.
  if((ast_id(method) != TK_FUN) || (ast_id(cap) == TK_AT))
    return NULL;

  deferred_reification_t* fun = reach_selected_method(type, ast_id(cap),
    ast_name(id), opt);

  if((fun != NULL) && !should_export_method(fun, opt))
  {
    deferred_reify_free(fun);
    return NULL;
  }

  return fun;
}

static void print_method_signature(printbuf_t* buf, const char* c_name,
  deferred_reification_t* fun, bool is_primitive, pass_opt_t* opt)
{
  ast_t* params = ast_childidx(fun->ast, 3);
  ast_t* return_type = ast_childidx(fun->ast, 4);
  bool first_param = true;

  printbuf(buf, "extern ");
  print_c_type(buf, fun, return_type, true, opt);
  printbuf(buf, " %s(", c_name);

  if(!is_primitive)
  {
    printbuf(buf, "void* pony_this");
    first_param = false;
  }

  if(ast_id(params) != TK_NONE)
  {
    for(ast_t* param = ast_child(params); param != NULL;
      param = ast_sibling(param))
    {
      ast_t* param_id = ast_child(param);
      ast_t* param_type = ast_childidx(param, 1);

      if(!first_param)
        printbuf(buf, ", ");

      char sanitized_param[256];
      strncpy(sanitized_param, ast_nice_name(param_id),
        sizeof(sanitized_param) - 1);
      sanitized_param[sizeof(sanitized_param) - 1] = '\0';
      sanitize_c_name(sanitized_param);

      print_c_type(buf, fun, param_type, false, opt);
      printbuf(buf, " %s", sanitized_param);
      first_param = false;
    }
  }

  if(first_param)
    printbuf(buf, "void");

  printbuf(buf, ");\n");
}

void sanitize_c_name(char* name)
{
  for(char* p = name; *p != '\0'; p++)
  {
    if(!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
      (*p >= '0' && *p <= '9') || *p == '_'))
      *p = '_';
  }
}

const char* export_c_name(const char* prefix, const char* type,
  const char* method, pass_opt_t* opt)
{
  printbuf_t* buf = printbuf_new();

  if(prefix[0] != '\0')
    printbuf(buf, "%s_", prefix);

  printbuf(buf, "%s_%s", type, method);
  sanitize_c_name(buf->m);
  const char* name = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  return name;
}

// `use` is NULL for the program's own package.
static bool gen_consumer_header(ast_t* exported_pkg, ast_t* use,
  const char* use_name, const char* sym_prefix, const char* output,
  c_names_t* headers, c_names_t* functions, pass_opt_t* opt)
{
  printbuf_t* header_buf = printbuf_new();
  printbuf(header_buf, "%s_export.h", use_name);
  const char* header_name = stringtab(opt->strtab, header_buf->m);
  printbuf_free(header_buf);

  if(!add_c_name(headers, header_name, true, exported_pkg, use, opt))
    return false;

  char header_path[FILENAME_MAX];
  int written = snprintf(header_path, sizeof(header_path), "%s%c%s", output,
    PATH_SLASH, header_name);

  if((written < 0) || ((size_t)written >= sizeof(header_path)))
  {
    errorf(opt->check.errors, NULL, "export header path is too long");
    return false;
  }

  FILE* fp = ponyint_create_file(header_path, 0666, PONY_CREATE_TEXT);

  if(fp == NULL)
  {
    errorf(opt->check.errors, NULL, "couldn't write export header to %s: %s",
      header_path, strerror(errno));
    return false;
  }

  fprintf(fp,
    "#pragma once\n"
    "\n"
    "/* Auto-generated by ponyc -- do not edit. */\n"
    "\n"
    "#include <stddef.h>\n"
    "#include <stdint.h>\n"
    "#include <stdbool.h>\n"
    "\n"
    "#if defined(_MSC_VER) && !defined(__clang__)\n"
    "typedef struct __int128_t { uint64_t low; int64_t high; } __int128_t;\n"
    "typedef struct __uint128_t { uint64_t low; uint64_t high; } "
      "__uint128_t;\n"
    "#endif\n"
    "\n"
    "#ifdef __cplusplus\n"
    "extern \"C\" {\n"
    "#endif\n"
    "\n");

  printbuf_t* buf = printbuf_new();

  for(ast_t* module = ast_child(exported_pkg); module != NULL;
    module = ast_sibling(module))
  {
    for(ast_t* node = ast_child(module); node != NULL;
      node = ast_sibling(node))
    {
      token_id nid = ast_id(node);

      if(nid != TK_CLASS && nid != TK_PRIMITIVE && nid != TK_STRUCT &&
        nid != TK_ACTOR && nid != TK_TYPE)
        continue;

      if(!ast_has_annotation(node, "c_api", opt->strtab))
        continue;

      const char* bare_name = ast_name(ast_child(node));

      ast_t* type = export_type(node, opt);
      ast_t* def = (type != NULL) ? (ast_t*)ast_data(type) : NULL;
      const char* not_exportable = NULL;

      if(def == NULL)
        not_exportable = "only type aliases for a single concrete type can be "
          "exported";
      else if(ast_id(def) == TK_TRAIT)
        not_exportable = "type alias for \\c_api\\ must refer to a class, "
          "primitive, struct, or actor, not a trait";
      else if(ast_id(def) == TK_INTERFACE)
        not_exportable = "type alias for \\c_api\\ must refer to a class, "
          "primitive, struct, or actor, not an interface";
      else if(is_machine_word(type))
        not_exportable = "type alias for \\c_api\\ can't be for a number or "
          "Bool";

      if(not_exportable != NULL)
      {
        ast_error(opt->check.errors, node, "%s", not_exportable);
        ast_free_unattached(type);
        printbuf_free(buf);
        fclose(fp);
        remove(header_path);
        return false;
      }

      printbuf_t* namebuf = printbuf_new();

      if(sym_prefix[0] != '\0')
        printbuf(namebuf, "%s_%s", sym_prefix, bare_name);
      else
        printbuf(namebuf, "%s", bare_name);

      sanitize_c_name(namebuf->m);
      const char* type_name = namebuf->m;

      printbuf(buf, "/* %s */\n", type_name);

      int exported_count = 0;
      bool ok = true;

      for(ast_t* member = ast_child(ast_childidx(def, 4));
        ok && (member != NULL); member = ast_sibling(member))
      {
        deferred_reification_t* fun = export_method(type, member, opt);

        if(fun == NULL)
          continue;

        const char* c_name = export_c_name(sym_prefix, bare_name,
          ast_name(ast_childidx(fun->ast, 1)), opt);

        if(strcmp(c_name, GENNAME_RUNTIME_OVERRIDE_DEFAULTS) == 0)
        {
          ast_error(opt->check.errors, member, "this method can't be exported "
            "to C as '%s': the runtime calls Main's runtime_override_defaults "
            "method by that name", c_name);
          ast_error_continue(opt->check.errors, member,
            "give the method a different name");
          ok = false;
        } else {
          ok = add_c_name(functions, c_name, false, exported_pkg, use, opt);
        }

        print_method_signature(buf, c_name, fun, ast_id(def) == TK_PRIMITIVE,
          opt);
        exported_count++;
        deferred_reify_free(fun);
      }

      ast_free_unattached(type);

      if(exported_count == 0)
      {
        ast_error(opt->check.errors, node,
          "exported type '%s' has no exportable methods", bare_name);
        ok = false;
      }

      if(!ok)
      {
        printbuf_free(namebuf);
        printbuf_free(buf);
        fclose(fp);
        remove(header_path);
        return false;
      }

      printbuf_free(namebuf);
      printbuf(buf, "\n");
    }
  }

  fwrite(buf->m, 1, buf->offset, fp);
  printbuf_free(buf);

  fprintf(fp,
    "#ifdef __cplusplus\n"
    "}\n"
    "#endif\n");

  // Later calls can overwrite the errno of a failed write, so only fclose's is
  // reported.
  bool write_failed = (ferror(fp) != 0);
  int close_errno = 0;

  if(fclose(fp) != 0)
  {
    write_failed = true;
    close_errno = errno;
  }

  if(close_errno != 0)
  {
    errorf(opt->check.errors, NULL, "couldn't write export header to %s: %s",
      header_path, strerror(close_errno));
    remove(header_path);
    return false;
  }

  if(write_failed)
  {
    errorf(opt->check.errors, NULL, "couldn't write export header to %s",
      header_path);
    remove(header_path);
    return false;
  }

  if(opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Export header: %s\n", header_path);

  return true;
}

const char* resolve_use_name(ast_t* use_node)
{
  ast_t* alias_id = ast_child(use_node);
  ast_t* locator = ast_childidx(use_node, 1);

  if(ast_id(locator) != TK_STRING)
    return NULL;

  if(ast_id(alias_id) == TK_ID)
    return ast_name(alias_id);

  const char* path = ast_name(locator);
  const char* slash = strrchr(path, '/');
  return (slash != NULL) ? slash + 1 : path;
}

bool genexport_header(ast_t* program, pass_opt_t* opt)
{
  bool ok = true;
  const char* output = (opt->output != NULL) ? opt->output : ".";

  c_names_t headers;
  c_names_t functions;
  c_names_init(&headers, 8);
  c_names_init(&functions, 64);

  pony_mkdir(output);

  for(ast_t* module = ast_child(program); module != NULL;
    module = ast_sibling(module))
  {
    for(ast_t* file = ast_child(module); file != NULL;
      file = ast_sibling(file))
    {
      for(ast_t* node = ast_child(file); node != NULL;
        node = ast_sibling(node))
      {
        if(ast_id(node) != TK_USE)
          continue;

        const char* use_name = resolve_use_name(node);

        if(use_name == NULL)
          continue;

        ast_t* used_mod = (ast_t*)ast_data(node);

        if(used_mod == NULL || ast_id(used_mod) != TK_MODULE)
          continue;

        if(!module_has_exports(used_mod, opt))
          continue;

        module_set_needs_export_include(module);

        printbuf_t* prefix_buf = printbuf_new();
        printbuf(prefix_buf, "%s", use_name);
        sanitize_c_name(prefix_buf->m);

        if(!gen_consumer_header(used_mod, node, use_name, prefix_buf->m,
          output, &headers, &functions, opt))
          ok = false;

        printbuf_free(prefix_buf);
      }
    }
  }

  ast_t* main_mod = ast_child(program);

  if(module_has_exports(main_mod, opt))
  {
    const char* main_name = module_filename(main_mod);

    if((opt->bin_name != NULL) && (opt->bin_name[0] != '\0'))
      main_name = opt->bin_name;

    module_set_needs_export_include(main_mod);

    if(!gen_consumer_header(main_mod, NULL, main_name, "", output, &headers,
      &functions, opt))
      ok = false;
  }

  c_names_destroy(&headers);
  c_names_destroy(&functions);
  return ok;
}
