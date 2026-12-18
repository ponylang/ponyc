#include "program.h"
#include "package.h"
#include "../ast/stringtab.h"
#include "../codegen/genopt.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>


// A trait method and its template: a closed copy taken when the trait's
// methods were complete and bound where written, before any check of them.
typedef struct template_t
{
  ast_t* method;
  ast_t* copy;
} template_t;

static size_t template_hash(template_t* t)
{
  return ponyint_hash_ptr(t->method);
}

static bool template_cmp(template_t* a, template_t* b)
{
  return a->method == b->method;
}

static void template_free(template_t* t)
{
  ast_free(t->copy);
  POOL_FREE(template_t, t);
}

DECLARE_HASHMAP(template_map, template_map_t, template_t);
DEFINE_HASHMAP(template_map, template_map_t, template_t, template_hash,
  template_cmp, template_free);

// Map from an attached inherited method to its original written method.
typedef struct provided_origin_t
{
  ast_t* method;
  ast_t* origin;
} provided_origin_t;

static size_t provided_origin_hash(provided_origin_t* e)
{
  return ponyint_hash_ptr(e->method);
}

static bool provided_origin_cmp(provided_origin_t* a, provided_origin_t* b)
{
  return a->method == b->method;
}

static void provided_origin_free(provided_origin_t* e)
{
  POOL_FREE(provided_origin_t, e);
}

DECLARE_HASHMAP(provided_origin_map, provided_origin_map_t, provided_origin_t);
DEFINE_HASHMAP(provided_origin_map, provided_origin_map_t, provided_origin_t,
  provided_origin_hash, provided_origin_cmp, provided_origin_free);

typedef struct ast_ptr_entry_t
{
  ast_t* node;
} ast_ptr_entry_t;

static size_t ast_ptr_hash(ast_ptr_entry_t* e)
{
  return ponyint_hash_ptr(e->node);
}

static bool ast_ptr_cmp(ast_ptr_entry_t* a, ast_ptr_entry_t* b)
{
  return a->node == b->node;
}

static void ast_ptr_free(ast_ptr_entry_t* e)
{
  POOL_FREE(ast_ptr_entry_t, e);
}

DECLARE_HASHMAP(ast_ptr_set, ast_ptr_set_t, ast_ptr_entry_t);
DEFINE_HASHMAP(ast_ptr_set, ast_ptr_set_t, ast_ptr_entry_t, ast_ptr_hash,
  ast_ptr_cmp, ast_ptr_free);

typedef struct member_simplify_entry_t
{
  ast_t* entity;
  const char* name;
  bool ok;
} member_simplify_entry_t;

static size_t member_simplify_hash(member_simplify_entry_t* e)
{
  return ponyint_hash_ptr(e->entity) ^ (ponyint_hash_ptr(e->name) * 31);
}

static bool member_simplify_cmp(member_simplify_entry_t* a,
  member_simplify_entry_t* b)
{
  return (a->entity == b->entity) && (a->name == b->name);
}

static void member_simplify_free(member_simplify_entry_t* e)
{
  POOL_FREE(member_simplify_entry_t, e);
}

DECLARE_HASHMAP(member_simplify_map, member_simplify_map_t,
  member_simplify_entry_t);
DEFINE_HASHMAP(member_simplify_map, member_simplify_map_t,
  member_simplify_entry_t, member_simplify_hash, member_simplify_cmp,
  member_simplify_free);

typedef struct member_simplifying_frame_t
{
  ast_t* entity;
  const char* name;
  bool hit_in_progress;
  struct member_simplifying_frame_t* next;
} member_simplifying_frame_t;

// The paths of each type parameter of a type alias definition, as
// typealias.c records them.
typedef struct alias_paths_entry_t
{
  ast_t* def;
  uint16_t* paths;
  size_t count;
} alias_paths_entry_t;

static size_t alias_paths_hash(alias_paths_entry_t* e)
{
  return ponyint_hash_ptr(e->def);
}

static bool alias_paths_cmp(alias_paths_entry_t* a, alias_paths_entry_t* b)
{
  return a->def == b->def;
}

static void alias_paths_free(alias_paths_entry_t* e)
{
  if(e->count > 0)
    ponyint_pool_free_size(e->count * sizeof(uint16_t), e->paths);

  POOL_FREE(alias_paths_entry_t, e);
}

DECLARE_HASHMAP(alias_paths_map, alias_paths_map_t, alias_paths_entry_t);
DEFINE_HASHMAP(alias_paths_map, alias_paths_map_t, alias_paths_entry_t,
  alias_paths_hash, alias_paths_cmp, alias_paths_free);

// Whether a type alias definition renames one of its type parameters, as
// typealias.c records it.
typedef struct alias_renames_entry_t
{
  ast_t* def;
  size_t index;
} alias_renames_entry_t;

static size_t alias_renames_hash(alias_renames_entry_t* e)
{
  return ponyint_hash_ptr(e->def);
}

static bool alias_renames_cmp(alias_renames_entry_t* a,
  alias_renames_entry_t* b)
{
  return a->def == b->def;
}

static void alias_renames_free(alias_renames_entry_t* e)
{
  POOL_FREE(alias_renames_entry_t, e);
}

DECLARE_HASHMAP(alias_renames_map, alias_renames_map_t, alias_renames_entry_t);
DEFINE_HASHMAP(alias_renames_map, alias_renames_map_t, alias_renames_entry_t,
  alias_renames_hash, alias_renames_cmp, alias_renames_free);

// A method type parameter and its one renamed copy.
typedef struct alpha_typeparam_t
{
  ast_t* typeparam;
  ast_t* alpha;
  struct alpha_typeparam_t* next;
} alpha_typeparam_t;

// Per program state.
typedef struct program_t
{
  module_group_list_t* module_groups;
  uint32_t next_module_id;
  strlist_t* libpaths;
  strlist_t* libs;
  // C shim objects emitted by gencshim, in module-walk order (deterministic).
  // The platform linkers append these to the link line in this order.
  // gencshim_done makes gencshim idempotent: AST passes are re-entry-guarded per
  // node, but a resumed ast_passes_program would otherwise recompile every
  // shim and append its objects to this list a second time.
  strlist_t* c_objects;
  bool gencshim_done;
  size_t lib_args_size;
  size_t lib_args_alloced;
  char* lib_args;

  // Embedded LLD support (set by program_lib_build_args_embedded)
  const char** embedded_paths;
  size_t embedded_path_count;
  const char** embedded_libs;
  size_t embedded_lib_count;

  // The traits and interfaces whose expr pass is running (innermost first);
  // the anonymous classes made while a default argument was checked, waiting
  // for that check to finish, in the order they were made; and whether those
  // classes are being finished now.
  astlist_t* trait_checks;
  astlist_t* deferred;
  bool draining;
  attach_state_t attach_state;
  bool completeness_failed;


  // Parameters whose default argument is being checked, innermost first.
  astlist_t* default_checks;

  template_map_t templates;
  provided_origin_map_t provided_origins;
  ast_ptr_set_t local_methods;
  ast_ptr_set_t simplified_entities;
  member_simplify_map_t member_simplified;
  member_simplifying_frame_t* member_simplifying;
  size_t member_simplifying_depth;
  bool simplify_failed;
  alias_paths_map_t alias_paths;
  alias_renames_map_t alias_renames;

  // One renamed copy of each method type parameter (reify.c).
  alpha_typeparam_t* alpha_typeparams;
} program_t;


// Append the given text to the program's lib args, handling reallocs.
static void append_to_args(program_t* program, const char* text)
{
  pony_assert(program != NULL);
  pony_assert(text != NULL);

  size_t text_len = strlen(text);
  size_t new_len = program->lib_args_size + text_len + 1; // +1 for terminator

  if(new_len > program->lib_args_alloced)
  {
    size_t new_alloc = 2 * new_len; // 2* so there's spare space for next arg
    char* new_args = (char*)ponyint_pool_alloc_size(new_alloc);
    memcpy(new_args, program->lib_args, program->lib_args_size + 1);
    ponyint_pool_free_size(program->lib_args_alloced, program->lib_args);
    program->lib_args = new_args;
    program->lib_args_alloced = new_alloc;
  }

  memcpy(program->lib_args + program->lib_args_size, text, text_len + 1);
  program->lib_args_size = new_len - 1; // Don't add terminator to length
}


program_t* program_create()
{
  program_t* p = POOL_ALLOC(program_t);
  p->module_groups = NULL;
  p->next_module_id = 0;
  p->libpaths = NULL;
  p->libs = NULL;
  p->c_objects = NULL;
  p->gencshim_done = false;
  p->lib_args_size = -1;
  p->lib_args = NULL;

  p->embedded_paths = NULL;
  p->embedded_path_count = 0;
  p->embedded_libs = NULL;
  p->embedded_lib_count = 0;

  p->trait_checks = NULL;
  p->deferred = NULL;
  p->draining = false;
  p->attach_state = ATTACH_NOT_RUN;
  p->completeness_failed = false;
  p->default_checks = NULL;
  template_map_init(&p->templates, 64);
  provided_origin_map_init(&p->provided_origins, 64);
  ast_ptr_set_init(&p->local_methods, 64);
  ast_ptr_set_init(&p->simplified_entities, 32);
  member_simplify_map_init(&p->member_simplified, 64);
  p->member_simplifying = NULL;
  p->member_simplifying_depth = 0;
  p->simplify_failed = false;
  alias_paths_map_init(&p->alias_paths, 16);
  alias_renames_map_init(&p->alias_renames, 16);
  p->alpha_typeparams = NULL;

  return p;
}


void program_free(program_t* program)
{
  pony_assert(program != NULL);

  module_group_list_free(program->module_groups);
  astlist_free(program->trait_checks);
  astlist_free(program->deferred);
  astlist_free(program->default_checks);
  template_map_destroy(&program->templates);
  provided_origin_map_destroy(&program->provided_origins);
  ast_ptr_set_destroy(&program->local_methods);
  ast_ptr_set_destroy(&program->simplified_entities);
  member_simplify_map_destroy(&program->member_simplified);

  while(program->member_simplifying != NULL)
  {
    member_simplifying_frame_t* next = program->member_simplifying->next;
    POOL_FREE(member_simplifying_frame_t, program->member_simplifying);
    program->member_simplifying = next;
  }

  alias_paths_map_destroy(&program->alias_paths);
  alias_renames_map_destroy(&program->alias_renames);

  while(program->alpha_typeparams != NULL)
  {
    alpha_typeparam_t* next = program->alpha_typeparams->next;
    ast_free(program->alpha_typeparams->alpha);
    POOL_FREE(alpha_typeparam_t, program->alpha_typeparams);
    program->alpha_typeparams = next;
  }



  strlist_free(program->libpaths);
  strlist_free(program->libs);
  strlist_free(program->c_objects);

  if(program->lib_args != NULL)
    ponyint_pool_free_size(program->lib_args_alloced, program->lib_args);

  if(program->embedded_paths != NULL)
    ponyint_pool_free_size(
      program->embedded_path_count * sizeof(const char*),
      program->embedded_paths);

  if(program->embedded_libs != NULL)
    ponyint_pool_free_size(
      program->embedded_lib_count * sizeof(const char*),
      program->embedded_libs);

  POOL_FREE(program_t, program);
}


uint32_t program_assign_module_id(ast_t* ast)
{
  pony_assert(ast != NULL);
  pony_assert(ast_id(ast) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(ast);
  pony_assert(data != NULL);

  return data->next_module_id++;
}

#if defined(PLATFORM_IS_WINDOWS)
#define INVALID_LOCATOR_CHARS "\t\r\n\"'`;$|&<>%*?[]{}"
#else
#define INVALID_LOCATOR_CHARS "\t\r\n\"'`;$|&<>%*?[]{}()"
#endif

static const char* quoted_locator(pass_opt_t* opt, ast_t* use,
  const char* locator)
{
  pony_assert(locator != NULL);

  if(strpbrk(locator, INVALID_LOCATOR_CHARS) != NULL)
  {
    if(use != NULL)
      ast_error(opt->check.errors, use, "use URI contains invalid characters");

    return NULL;
  }

  size_t len = strlen(locator);
  char* quoted = (char*)ponyint_pool_alloc_size(len + 3);
  quoted[0] = '"';
  memcpy(quoted + 1, locator, len);
  quoted[len + 1] = '"';
  quoted[len + 2] = '\0';

  return stringtab_consume(opt->strtab, quoted, len + 3);
}

/// Process a "lib:" scheme use command.
bool use_library(ast_t* use, const char* locator, ast_t* name,
  pass_opt_t* options)
{
  (void)name;

  const char* libname = quoted_locator(options, use, locator);

  if(libname == NULL)
    return false;

  ast_t* p = ast_nearest(use, TK_PROGRAM);
  program_t* prog = (program_t*)ast_data(p);
  pony_assert(prog->lib_args == NULL); // Not yet built args

  if(strlist_find(prog->libs, libname) != NULL) // Ignore duplicate
    return true;

  prog->libs = strlist_append(prog->libs, libname);
  return true;
}


/// Process a "path:" scheme use command.
bool use_path(ast_t* use, const char* locator, ast_t* name,
  pass_opt_t* options)
{
  (void)name;
  char absolute[FILENAME_MAX];
  const char* prefix = NULL;

  if(!is_path_absolute(locator)) {
    ast_t* pkg_ast = ast_nearest(use, TK_MODULE);
    prefix = module_path(pkg_ast);
  }

  path_cat(prefix, locator, absolute);
  const char* libpath = quoted_locator(options, use, absolute);

  if(libpath == NULL)
    return false;

  ast_t* prog_ast = ast_nearest(use, TK_PROGRAM);
  program_t* prog = (program_t*)ast_data(prog_ast);
  pony_assert(prog->lib_args == NULL); // Not yet built args

  if(strlist_find(prog->libpaths, libpath) != NULL) // Ignore duplicate
    return true;

  prog->libpaths = strlist_append(prog->libpaths, libpath);
  return true;
}


void program_lib_build_args(ast_t* program, pass_opt_t* opt,
  const char* path_preamble, const char* rpath_preamble,
  const char* global_preamble, const char* global_postamble,
  const char* lib_premable, const char* lib_postamble)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);
  pony_assert(global_preamble != NULL);
  pony_assert(global_postamble != NULL);
  pony_assert(lib_premable != NULL);
  pony_assert(lib_postamble != NULL);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);
  pony_assert(data->lib_args == NULL); // Not yet built args
  pony_assert(data->embedded_paths == NULL); // Mutually exclusive

  // Start with an arbitrary amount of space
  data->lib_args_alloced = 256;
  data->lib_args = (char*)ponyint_pool_alloc_size(data->lib_args_alloced);
  data->lib_args[0] = '\0';
  data->lib_args_size = 0;

  // Library paths defined in the source code.
  for(strlist_t* p = data->libpaths; p != NULL; p = strlist_next(p))
  {
    const char* libpath = strlist_data(p);
    append_to_args(data, path_preamble);
    append_to_args(data, libpath);
    append_to_args(data, " ");

    if(rpath_preamble != NULL)
    {
      append_to_args(data, rpath_preamble);
      append_to_args(data, libpath);
      append_to_args(data, " ");
    }
  }

  // Library paths from the command line and environment variable.
  for(strlist_t* p = opt->module_search_paths; p != NULL; p = strlist_next(p))
  {
    const char* libpath = quoted_locator(opt, NULL, strlist_data(p));

    if(libpath == NULL)
      continue;

    append_to_args(data, path_preamble);
    append_to_args(data, libpath);
    append_to_args(data, " ");

    if(rpath_preamble != NULL)
    {
      append_to_args(data, rpath_preamble);
      append_to_args(data, libpath);
      append_to_args(data, " ");
    }
  }

  // Library names.
  append_to_args(data, global_preamble);

  for(strlist_t* p = data->libs; p != NULL; p = strlist_next(p))
  {
    const char* lib = strlist_data(p);
    bool amble = !is_path_absolute(&lib[1]);

    if(amble)
      append_to_args(data, lib_premable);

    append_to_args(data, lib);

    if(amble)
      append_to_args(data, lib_postamble);

    append_to_args(data, " ");
  }

  append_to_args(data, global_postamble);
}


const char* program_lib_args(ast_t* program)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);
  pony_assert(data->lib_args != NULL); // Args have been built

  return data->lib_args;
}


// Strip the surrounding quotes added by quoted_locator().
static const char* unquote(const char* quoted, pass_opt_t* opt)
{
  pony_assert(quoted != NULL);

  size_t len = strlen(quoted);
  pony_assert(len >= 2);
  pony_assert(quoted[0] == '"');
  pony_assert(quoted[len - 1] == '"');

  size_t unquoted_len = len - 2;
  char* buf = (char*)ponyint_pool_alloc_size(unquoted_len + 1);
  memcpy(buf, quoted + 1, unquoted_len);
  buf[unquoted_len] = '\0';

  return stringtab_consume(opt->strtab, buf, unquoted_len + 1);
}


// True if a cross build must leave this module search path out of the link:
// the host OS added it (see os_search_paths), so it holds the build machine's
// libraries. Call is_cross_compiling last: it needs opt->triple, which a
// caller with no OS paths can leave NULL.
static bool skip_link_search_path(pass_opt_t* opt, const char* path)
{
  return (opt->os_search_paths != NULL)
    && (strlist_find(opt->os_search_paths, path) != NULL)
    && is_cross_compiling(opt);
}

void program_lib_build_args_embedded(ast_t* program, pass_opt_t* opt)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);
  pony_assert(data->lib_args == NULL); // Mutually exclusive
  pony_assert(data->embedded_paths == NULL); // Not yet built

  // Count valid paths from source code and CLI/PONYPATH.
  // Two-pass: first count valid entries, then allocate exactly.
  size_t path_count = 0;
  for(strlist_t* p = data->libpaths; p != NULL; p = strlist_next(p))
    path_count++;
  for(strlist_t* p = opt->module_search_paths; p != NULL; p = strlist_next(p))
  {
    if(skip_link_search_path(opt, strlist_data(p)))
      continue;

    if(quoted_locator(opt, NULL, strlist_data(p)) != NULL)
      path_count++;
  }

  // Allocate and populate path array.
  if(path_count > 0)
  {
    data->embedded_paths = (const char**)ponyint_pool_alloc_size(
      path_count * sizeof(const char*));
    data->embedded_path_count = path_count;

    size_t i = 0;
    for(strlist_t* p = data->libpaths; p != NULL; p = strlist_next(p))
      data->embedded_paths[i++] = unquote(strlist_data(p), opt);

    for(strlist_t* p = opt->module_search_paths; p != NULL;
      p = strlist_next(p))
    {
      if(skip_link_search_path(opt, strlist_data(p)))
        continue;

      const char* quoted = quoted_locator(opt, NULL, strlist_data(p));
      if(quoted != NULL)
        data->embedded_paths[i++] = unquote(quoted, opt);
    }
  }

  // Count libraries.
  size_t lib_count = 0;
  for(strlist_t* p = data->libs; p != NULL; p = strlist_next(p))
    lib_count++;

  // Allocate and populate library array.
  if(lib_count > 0)
  {
    data->embedded_libs = (const char**)ponyint_pool_alloc_size(
      lib_count * sizeof(const char*));
    data->embedded_lib_count = lib_count;

    size_t i = 0;
    for(strlist_t* p = data->libs; p != NULL; p = strlist_next(p))
      data->embedded_libs[i++] = unquote(strlist_data(p), opt);
  }
}


bool program_gencshim_done(ast_t* program)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);

  return data->gencshim_done;
}


void program_set_gencshim_done(ast_t* program)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);

  data->gencshim_done = true;
}


// Unlike the embedded_libs accessors these walk the strlist (O(count) /
// O(index)), a deliberate divergence: shim counts are small (one entry per
// .c file in the program) and the list never converts to an array.
void program_add_c_object(ast_t* program, const char* path)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);
  pony_assert(path != NULL);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);

  data->c_objects = strlist_append(data->c_objects, path);
}


size_t program_c_object_count(ast_t* program)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);

  size_t count = 0;

  for(strlist_t* p = data->c_objects; p != NULL; p = strlist_next(p))
    count++;

  return count;
}


const char* program_c_object_at(ast_t* program, size_t index)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);

  strlist_t* p = data->c_objects;

  for(size_t i = 0; i < index; i++)
  {
    pony_assert(p != NULL);
    p = strlist_next(p);
  }

  pony_assert(p != NULL);
  return strlist_data(p);
}


size_t program_lib_path_count(ast_t* program)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);

  return data->embedded_path_count;
}


const char* program_lib_path_at(ast_t* program, size_t index)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);
  pony_assert(index < data->embedded_path_count);

  return data->embedded_paths[index];
}


size_t program_lib_count(ast_t* program)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);

  return data->embedded_lib_count;
}


const char* program_lib_at(ast_t* program, size_t index)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);
  pony_assert(index < data->embedded_lib_count);

  return data->embedded_libs[index];
}


void program_dump(ast_t* program)
{
  pony_assert(program != NULL);
  pony_assert(ast_id(program) == TK_PROGRAM);

  program_t* data = (program_t*)ast_data(program);
  pony_assert(data != NULL);

  if(data->module_groups == NULL)
  {
    ast_t* first_module = ast_child(program);
    pony_assert(first_module != NULL);
    data->module_groups = module_dependency_groups(first_module);
  }

  size_t i = 0;
  module_group_list_t* iter = data->module_groups;

  while(iter != NULL)
  {
    printf("Group " __zu "\n", i);
    module_group_t* group = module_group_list_data(iter);
    module_group_dump(group);
    putchar('\n');
    iter = module_group_list_next(iter);
    i++;
  }
}


static program_t* program_of(ast_t* ast)
{
  ast_t* program = ast_nearest(ast, TK_PROGRAM);
  pony_assert(program != NULL);
  return (program_t*)ast_data(program);
}


void program_trait_check_begin(ast_t* entity)
{
  program_t* p = program_of(entity);
  p->trait_checks = astlist_push(p->trait_checks, entity);
}


void program_trait_check_end(ast_t* entity)
{
  program_t* p = program_of(entity);
  ast_t* top = NULL;
  p->trait_checks = astlist_pop(p->trait_checks, &top);
  pony_assert(top == entity);
  (void)top;
}


bool program_trait_check_in_progress(ast_t* entity)
{
  program_t* p = program_of(entity);
  return astlist_find(p->trait_checks, entity) != NULL;
}


void program_default_check_begin(ast_t* anchor, ast_t* param)
{
  program_t* p = program_of(anchor);
  p->default_checks = astlist_push(p->default_checks, param);
}


bool program_default_check_end(ast_t* anchor, ast_t* param)
{
  program_t* p = program_of(anchor);

  if((p->default_checks == NULL) ||
    (astlist_data(p->default_checks) != param))
    return false;

  ast_t* top = NULL;
  p->default_checks = astlist_pop(p->default_checks, &top);
  return true;
}


bool program_default_check_in_progress(ast_t* anchor, ast_t* param)
{
  return astlist_find(program_of(anchor)->default_checks, param) != NULL;
}


bool program_any_default_check(ast_t* anchor)
{
  return program_of(anchor)->default_checks != NULL;
}


astlist_t* program_default_checks(ast_t* anchor)
{
  return program_of(anchor)->default_checks;
}


void program_defer_class(ast_t* entity)
{
  program_t* p = program_of(entity);
  p->deferred = astlist_append(p->deferred, entity);
}


ast_t* program_next_deferred(ast_t* ast)
{
  program_t* p = program_of(ast);

  if(p->deferred == NULL)
    return NULL;

  ast_t* entity = NULL;
  p->deferred = astlist_pop(p->deferred, &entity);
  return entity;
}


bool program_draining(ast_t* ast)
{
  return program_of(ast)->draining;
}


attach_state_t program_attach_state(ast_t* ast)
{
  return program_of(ast)->attach_state;
}


void program_set_attach_state(ast_t* ast, attach_state_t state)
{
  program_of(ast)->attach_state = state;
}


bool program_completeness_failed(ast_t* ast)
{
  return program_of(ast)->completeness_failed;
}


void program_set_completeness_failed(ast_t* ast)
{
  program_of(ast)->completeness_failed = true;
}


void program_set_draining(ast_t* ast, bool draining)
{
  program_of(ast)->draining = draining;
}


void program_set_template(ast_t* anchor, ast_t* method, ast_t* copy)
{
  program_t* p = program_of(anchor);
  template_t* t = POOL_ALLOC(template_t);
  t->method = method;
  t->copy = copy;
  template_t* prev = template_map_put(&p->templates, t);

  if(prev != NULL)
    template_free(prev);
}


ast_t* program_template(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  template_t key;
  key.method = method;
  size_t index = HASHMAP_UNKNOWN;
  template_t* t = template_map_get(&p->templates, &key, &index);
  return (t == NULL) ? NULL : t->copy;
}


void program_remove_template(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  template_t key;
  key.method = method;
  template_t* prev = template_map_remove(&p->templates, &key);

  if(prev != NULL)
    template_free(prev);
}


void program_set_provided_origin(ast_t* anchor, ast_t* method, ast_t* origin)
{
  program_t* p = program_of(anchor);
  provided_origin_t* e = POOL_ALLOC(provided_origin_t);
  e->method = method;
  e->origin = origin;
  provided_origin_t* prev = provided_origin_map_put(&p->provided_origins, e);

  if(prev != NULL)
    provided_origin_free(prev);
}


ast_t* program_provided_origin(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  provided_origin_t key;
  key.method = method;
  size_t index = HASHMAP_UNKNOWN;
  provided_origin_t* e = provided_origin_map_get(&p->provided_origins, &key,
    &index);
  return (e == NULL) ? NULL : e->origin;
}


void program_remove_provided_origin(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  provided_origin_t key;
  key.method = method;
  provided_origin_t* prev = provided_origin_map_remove(&p->provided_origins,
    &key);

  if(prev != NULL)
    provided_origin_free(prev);
}


void program_set_local_method(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  ast_ptr_entry_t key;
  key.node = method;
  size_t index = HASHMAP_UNKNOWN;

  if(ast_ptr_set_get(&p->local_methods, &key, &index) != NULL)
    return;

  ast_ptr_entry_t* e = POOL_ALLOC(ast_ptr_entry_t);
  e->node = method;
  ast_ptr_set_putindex(&p->local_methods, e, index);
}


bool program_is_local_method(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  ast_ptr_entry_t key;
  key.node = method;
  size_t index = HASHMAP_UNKNOWN;
  return ast_ptr_set_get(&p->local_methods, &key, &index) != NULL;
}


void program_remove_local_method(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  ast_ptr_entry_t key;
  key.node = method;
  ast_ptr_entry_t* prev = ast_ptr_set_remove(&p->local_methods, &key);

  if(prev != NULL)
    ast_ptr_free(prev);
}


bool program_entity_simplified(ast_t* entity)
{
  program_t* p = program_of(entity);
  ast_ptr_entry_t key;
  key.node = entity;
  size_t index = HASHMAP_UNKNOWN;
  return ast_ptr_set_get(&p->simplified_entities, &key, &index) != NULL;
}


void program_set_entity_simplified(ast_t* entity)
{
  program_t* p = program_of(entity);
  ast_ptr_entry_t key;
  key.node = entity;
  size_t index = HASHMAP_UNKNOWN;

  if(ast_ptr_set_get(&p->simplified_entities, &key, &index) != NULL)
    return;

  ast_ptr_entry_t* e = POOL_ALLOC(ast_ptr_entry_t);
  e->node = entity;
  ast_ptr_set_putindex(&p->simplified_entities, e, index);
}


bool program_member_simplify_status(ast_t* entity, const char* name, bool* ok)
{
  program_t* p = program_of(entity);
  member_simplify_entry_t key;
  key.entity = entity;
  key.name = name;
  size_t index = HASHMAP_UNKNOWN;
  member_simplify_entry_t* e = member_simplify_map_get(&p->member_simplified,
    &key, &index);

  if(e == NULL)
    return false;

  if(ok != NULL)
    *ok = e->ok;

  return true;
}


void program_set_member_simplify_status(ast_t* entity, const char* name,
  bool ok)
{
  program_t* p = program_of(entity);
  member_simplify_entry_t key;
  key.entity = entity;
  key.name = name;
  size_t index = HASHMAP_UNKNOWN;
  member_simplify_entry_t* e = member_simplify_map_get(&p->member_simplified,
    &key, &index);

  if(e != NULL)
  {
    e->ok = ok;
    return;
  }

  e = POOL_ALLOC(member_simplify_entry_t);
  e->entity = entity;
  e->name = name;
  e->ok = ok;
  member_simplify_map_putindex(&p->member_simplified, e, index);
}


void program_member_simplify_begin(ast_t* entity, const char* name)
{
  program_t* p = program_of(entity);
  member_simplifying_frame_t* f = POOL_ALLOC(member_simplifying_frame_t);
  f->entity = entity;
  f->name = name;
  f->hit_in_progress = false;
  f->next = p->member_simplifying;
  p->member_simplifying = f;
  p->member_simplifying_depth++;
}


bool program_member_simplify_end(ast_t* entity, const char* name)
{
  program_t* p = program_of(entity);
  member_simplifying_frame_t* f = p->member_simplifying;
  pony_assert(f != NULL);
  pony_assert((f->entity == entity) && (f->name == name));
  (void)entity;
  (void)name;
  bool hit = f->hit_in_progress;
  p->member_simplifying = f->next;
  p->member_simplifying_depth--;
  POOL_FREE(member_simplifying_frame_t, f);
  return hit;
}


void program_member_simplify_mark_hit(ast_t* anchor)
{
  program_t* p = program_of(anchor);

  if(p->member_simplifying != NULL)
    p->member_simplifying->hit_in_progress = true;
}


bool program_member_simplifying(ast_t* entity, const char* name)
{
  program_t* p = program_of(entity);

  for(member_simplifying_frame_t* f = p->member_simplifying; f != NULL;
    f = f->next)
  {
    if((f->entity == entity) && (f->name == name))
      return true;
  }

  return false;
}


size_t program_member_simplify_depth(ast_t* anchor)
{
  return program_of(anchor)->member_simplifying_depth;
}


bool program_simplify_failed(ast_t* anchor)
{
  return program_of(anchor)->simplify_failed;
}


void program_set_simplify_failed(ast_t* anchor, bool failed)
{
  program_of(anchor)->simplify_failed = failed;
}


void program_set_alias_param_paths(ast_t* def, uint16_t* paths, size_t count)
{
  program_t* p = program_of(def);
  alias_paths_entry_t* e = POOL_ALLOC(alias_paths_entry_t);
  e->def = def;
  e->paths = paths;
  e->count = count;
  alias_paths_map_put(&p->alias_paths, e);
}


const uint16_t* program_alias_param_paths(ast_t* def)
{
  program_t* p = program_of(def);
  alias_paths_entry_t key;
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  alias_paths_entry_t* e = alias_paths_map_get(&p->alias_paths, &key, &index);

  return (e == NULL) ? NULL : e->paths;
}


void program_set_alias_renames(ast_t* def, size_t index)
{
  program_t* p = program_of(def);
  alias_renames_entry_t key;
  key.def = def;
  size_t i = HASHMAP_UNKNOWN;
  alias_renames_entry_t* e = alias_renames_map_get(&p->alias_renames, &key,
    &i);

  if(e != NULL)
  {
    e->index = index;
    return;
  }

  e = POOL_ALLOC(alias_renames_entry_t);
  e->def = def;
  e->index = index;
  alias_renames_map_putindex(&p->alias_renames, e, i);
}


bool program_alias_renames(ast_t* def, size_t* index)
{
  program_t* p = program_of(def);
  alias_renames_entry_t key;
  key.def = def;
  size_t i = HASHMAP_UNKNOWN;
  alias_renames_entry_t* e = alias_renames_map_get(&p->alias_renames, &key,
    &i);

  if(e == NULL)
    return false;

  *index = e->index;
  return true;
}


ast_t* program_alpha_typeparam(ast_t* typeparam)
{
  program_t* p = program_of(typeparam);

  for(alpha_typeparam_t* l = p->alpha_typeparams; l != NULL; l = l->next)
  {
    if(l->typeparam == typeparam)
      return l->alpha;
  }

  ast_t* alpha = ast_dup(typeparam);
  ast_setdata(alpha, alpha);

  alpha_typeparam_t* l = POOL_ALLOC(alpha_typeparam_t);
  l->typeparam = typeparam;
  l->alpha = alpha;
  l->next = p->alpha_typeparams;
  p->alpha_typeparams = l;
  return alpha;
}
