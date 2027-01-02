#include "program.h"
#include "package.h"
#include "../ast/stringtab.h"
#include "../codegen/genopt.h"
#include "../type/cap.h"
#include "../type/typealias.h"
#include "../type/written_type.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>


// A trait method and its template (program_set_template).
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

// The copy of an alias, or of the interface of a lambda type that has an
// alias's type parameters, as the program wrote it.
typedef struct written_def_t
{
  ast_t* def;
  ast_t* copy;
} written_def_t;

static size_t written_def_hash(written_def_t* w)
{
  return ponyint_hash_ptr(w->def);
}

static bool written_def_cmp(written_def_t* a, written_def_t* b)
{
  return a->def == b->def;
}

static void written_def_free(written_def_t* w)
{
  ast_free_unattached(w->copy);
  POOL_FREE(written_def_t, w);
}

DECLARE_HASHMAP(written_def_map, written_def_map_t, written_def_t);
DEFINE_HASHMAP(written_def_map, written_def_map_t, written_def_t,
  written_def_hash, written_def_cmp, written_def_free);

typedef struct method_sources_t
{
  ast_t* method;
  method_source_t* sources;
  bool deferred_clash;
} method_sources_t;

static size_t method_sources_hash(method_sources_t* e)
{
  return ponyint_hash_ptr(e->method);
}

static bool method_sources_cmp(method_sources_t* a, method_sources_t* b)
{
  return a->method == b->method;
}

static void method_sources_free(method_sources_t* e)
{
  method_source_t* s = e->sources;

  while(s != NULL)
  {
    method_source_t* next = s->next;
    POOL_FREE(method_source_t, s);
    s = next;
  }

  POOL_FREE(method_sources_t, e);
}

DECLARE_HASHMAP(method_sources_map, method_sources_map_t, method_sources_t);
DEFINE_HASHMAP(method_sources_map, method_sources_map_t, method_sources_t,
  method_sources_hash, method_sources_cmp, method_sources_free);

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

static size_t alias_growth_hash(alias_growth_t* g)
{
  return ponyint_hash_ptr(g->def);
}

static bool alias_growth_cmp(alias_growth_t* a, alias_growth_t* b)
{
  return a->def == b->def;
}

static void alias_growth_free(alias_growth_t* g)
{
  for(size_t i = 0; i < g->count; i++)
  {
    if(g->params[i].unused_type != NULL)
      ast_free_unattached(g->params[i].unused_type);
  }

  ponyint_pool_free_size(g->count * sizeof(alias_param_growth_t), g->params);
  POOL_FREE(alias_growth_t, g);
}

DECLARE_HASHMAP(alias_growth_map, alias_growth_map_t, alias_growth_t);
DEFINE_HASHMAP(alias_growth_map, alias_growth_map_t, alias_growth_t,
  alias_growth_hash, alias_growth_cmp, alias_growth_free);

DECLARE_HASHMAP(alias_paths_map, alias_paths_map_t, alias_paths_entry_t);
DEFINE_HASHMAP(alias_paths_map, alias_paths_map_t, alias_paths_entry_t,
  alias_paths_hash, alias_paths_cmp, alias_paths_free);

typedef struct alias_step_prechecks_entry_t
{
  ast_t* def;
  alias_step_precheck_t* head;
  size_t count;
} alias_step_prechecks_entry_t;

static size_t alias_step_prechecks_hash(alias_step_prechecks_entry_t* e)
{
  return ponyint_hash_ptr(e->def);
}

static bool alias_step_prechecks_cmp(alias_step_prechecks_entry_t* a,
  alias_step_prechecks_entry_t* b)
{
  return a->def == b->def;
}

static void alias_step_prechecks_free(alias_step_prechecks_entry_t* e)
{
  alias_step_precheck_t* p = e->head;

  while(p != NULL)
  {
    alias_step_precheck_t* next = p->next;
    ast_free_unattached(p->type);

    if(p->owned_temps != NULL)
      ast_free_unattached(p->owned_temps);

    POOL_FREE(alias_step_precheck_t, p);
    p = next;
  }

  POOL_FREE(alias_step_prechecks_entry_t, e);
}

DECLARE_HASHMAP(alias_step_prechecks_map, alias_step_prechecks_map_t,
  alias_step_prechecks_entry_t);
DEFINE_HASHMAP(alias_step_prechecks_map, alias_step_prechecks_map_t,
  alias_step_prechecks_entry_t, alias_step_prechecks_hash,
  alias_step_prechecks_cmp, alias_step_prechecks_free);

typedef struct tp_default_prechecks_entry_t
{
  ast_t* tp;
  typeparam_default_precheck_t* head;
  size_t count;
} tp_default_prechecks_entry_t;

static size_t tp_default_prechecks_hash(tp_default_prechecks_entry_t* e)
{
  return ponyint_hash_ptr(e->tp);
}

static bool tp_default_prechecks_cmp(tp_default_prechecks_entry_t* a,
  tp_default_prechecks_entry_t* b)
{
  return a->tp == b->tp;
}

static void tp_default_prechecks_free(tp_default_prechecks_entry_t* e)
{
  typeparam_default_precheck_t* p = e->head;

  while(p != NULL)
  {
    typeparam_default_precheck_t* next = p->next;
    ast_free_unattached(p->type);

    if(p->owned_temps != NULL)
      ast_free_unattached(p->owned_temps);

    POOL_FREE(typeparam_default_precheck_t, p);
    p = next;
  }

  POOL_FREE(tp_default_prechecks_entry_t, e);
}

DECLARE_HASHMAP(tp_default_prechecks_map, tp_default_prechecks_map_t,
  tp_default_prechecks_entry_t);
DEFINE_HASHMAP(tp_default_prechecks_map, tp_default_prechecks_map_t,
  tp_default_prechecks_entry_t, tp_default_prechecks_hash,
  tp_default_prechecks_cmp, tp_default_prechecks_free);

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

// A recorded yes or no about a type alias definition.
typedef struct alias_answer_entry_t
{
  ast_t* def;
  bool answer;
} alias_answer_entry_t;

static size_t alias_answer_hash(alias_answer_entry_t* e)
{
  return ponyint_hash_ptr(e->def);
}

static bool alias_answer_cmp(alias_answer_entry_t* a,
  alias_answer_entry_t* b)
{
  return a->def == b->def;
}

static void alias_answer_free(alias_answer_entry_t* e)
{
  POOL_FREE(alias_answer_entry_t, e);
}

DECLARE_HASHMAP(alias_answer_map, alias_answer_map_t,
  alias_answer_entry_t);
DEFINE_HASHMAP(alias_answer_map, alias_answer_map_t,
  alias_answer_entry_t, alias_answer_hash, alias_answer_cmp,
  alias_answer_free);

// A copy of a type parameter, and its position among all the copies.
typedef struct alpha_typeparam_t
{
  ast_t* typeparam;
  ast_t* alpha;
  size_t index;
  typeparam_copy_t kind;
  struct alpha_typeparam_t* next;
} alpha_typeparam_t;

static size_t alpha_origin_hash(alpha_typeparam_t* e)
{
  return ponyint_hash_ptr(e->alpha);
}

static bool alpha_origin_cmp(alpha_typeparam_t* a, alpha_typeparam_t* b)
{
  return a->alpha == b->alpha;
}

// The copies by their address. The list of copies owns the entries.
DECLARE_HASHMAP(alpha_origin_map, alpha_origin_map_t, alpha_typeparam_t);
DEFINE_HASHMAP(alpha_origin_map, alpha_origin_map_t, alpha_typeparam_t,
  alpha_origin_hash, alpha_origin_cmp, NULL);

// The copies made of the type parameters of one method or type whose
// constraints have the same hash.
typedef struct typeparam_copies_entry_t
{
  ast_t* typeparam;
  size_t hash;
  typeparam_copies_t* copies;
} typeparam_copies_entry_t;

static size_t typeparam_copies_hash(typeparam_copies_entry_t* e)
{
  return ponyint_hash_ptr(e->typeparam) ^ e->hash;
}

static bool typeparam_copies_cmp(typeparam_copies_entry_t* a,
  typeparam_copies_entry_t* b)
{
  return (a->typeparam == b->typeparam) && (a->hash == b->hash);
}

static void typeparam_copies_free(typeparam_copies_entry_t* e)
{
  while(e->copies != NULL)
  {
    typeparam_copies_t* next = e->copies->next;
    ast_free_unattached(e->copies->typeargs);
    POOL_FREE(typeparam_copies_t, e->copies);
    e->copies = next;
  }

  POOL_FREE(typeparam_copies_entry_t, e);
}

DECLARE_HASHMAP(typeparam_copies_map, typeparam_copies_map_t,
  typeparam_copies_entry_t);
DEFINE_HASHMAP(typeparam_copies_map, typeparam_copies_map_t,
  typeparam_copies_entry_t, typeparam_copies_hash, typeparam_copies_cmp,
  typeparam_copies_free);

// Cached satisfiable capset_t for declared or alpha-copied TK_TYPEPARAMs.
typedef struct typeparam_canon_entry_t
{
  ast_t* tp;
  uint8_t capset;
  capset_status_t status;
} typeparam_canon_entry_t;

static size_t typeparam_canon_hash(typeparam_canon_entry_t* e)
{
  return ponyint_hash_ptr(e->tp);
}

static bool typeparam_canon_cmp(typeparam_canon_entry_t* a,
  typeparam_canon_entry_t* b)
{
  return a->tp == b->tp;
}

static void typeparam_canon_free(typeparam_canon_entry_t* e)
{
  POOL_FREE(typeparam_canon_entry_t, e);
}

DECLARE_HASHMAP(typeparam_canon_map, typeparam_canon_map_t,
  typeparam_canon_entry_t);
DEFINE_HASHMAP(typeparam_canon_map, typeparam_canon_map_t,
  typeparam_canon_entry_t, typeparam_canon_hash, typeparam_canon_cmp,
  typeparam_canon_free);

// Non-owning pointer map from method AST to its cached effective declaration.
typedef struct ast_ptr_pair_t
{
  ast_t* key;
  ast_t* val;
} ast_ptr_pair_t;

static size_t ast_ptr_pair_hash(ast_ptr_pair_t* e)
{
  return ponyint_hash_ptr(e->key);
}

static bool ast_ptr_pair_cmp(ast_ptr_pair_t* a, ast_ptr_pair_t* b)
{
  return a->key == b->key;
}

static void ast_ptr_pair_free(ast_ptr_pair_t* e)
{
  POOL_FREE(ast_ptr_pair_t, e);
}

DECLARE_HASHMAP(ast_ptr_map, ast_ptr_map_t, ast_ptr_pair_t);
DEFINE_HASHMAP(ast_ptr_map, ast_ptr_map_t, ast_ptr_pair_t,
  ast_ptr_pair_hash, ast_ptr_pair_cmp, ast_ptr_pair_free);

// An anonymous definition, its name, its origin, and for an object literal, the
// condition of the `ifdef`s that it's written in. A lookup checks the name too,
// so a definition that a later one replaced at the same address isn't taken for
// it.
typedef struct anon_entry_t
{
  ast_t* def;
  const char* name;
  anon_key_t key;
  ast_t* literal_ifdef;
} anon_entry_t;

static size_t anon_entry_hash(anon_entry_t* e)
{
  return ponyint_hash_ptr(e->def);
}

static bool anon_entry_cmp(anon_entry_t* a, anon_entry_t* b)
{
  return a->def == b->def;
}

static void anon_entry_free(anon_entry_t* e)
{
  ast_free_unattached(e->literal_ifdef);
  POOL_FREE(anon_entry_t, e);
}

DECLARE_HASHMAP(anon_map, anon_map_t, anon_entry_t);
DEFINE_HASHMAP(anon_map, anon_map_t, anon_entry_t, anon_entry_hash,
  anon_entry_cmp, anon_entry_free);

// The number of anonymous definitions made so far with one enclosing
// definition, slot, method, name and index. The key's ordinal field holds the
// count.
static size_t anon_count_hash(anon_key_t* k)
{
  size_t h = ponyint_hash_ptr(k->enclosing);
  h = (h * 31) + (size_t)k->slot;
  h = (h * 31) + ponyint_hash_ptr(k->name);
  h = (h * 31) + ponyint_hash_ptr(k->method);
  return ponyint_hash_size((h * 31) + k->index);
}

static bool anon_count_cmp(anon_key_t* a, anon_key_t* b)
{
  return (a->enclosing == b->enclosing) && (a->slot == b->slot) &&
    (a->name == b->name) && (a->method == b->method) &&
    (a->index == b->index);
}

static void anon_count_free(anon_key_t* k)
{
  POOL_FREE(anon_key_t, k);
}

DECLARE_HASHMAP(anon_counts, anon_counts_t, anon_key_t);
DEFINE_HASHMAP(anon_counts, anon_counts_t, anon_key_t, anon_count_hash,
  anon_count_cmp, anon_count_free);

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
  pass_id last_pass_done;
  bool passes_failed;
  alias_viewpoint_t* alias_viewpoints;
  covered_member_t* covered_members;
  written_def_map_t written_defs;
  struct written_types_t* written_types;

  // Parameters whose default argument is being checked, innermost first.
  astlist_t* default_checks;

  template_map_t templates;
  method_sources_map_t method_sources;
  ast_ptr_set_t local_methods;
  ast_ptr_set_t deferred_body_entities;
  ast_ptr_set_t simplified_entities;
  member_simplify_map_t member_simplified;
  member_simplifying_frame_t* member_simplifying;
  size_t member_simplifying_depth;
  bool simplify_failed;
  alias_paths_map_t alias_paths;
  alias_growth_map_t alias_growth;
  alias_renames_map_t alias_renames;
  alias_step_prechecks_map_t alias_step_prechecks;
  tp_default_prechecks_map_t tp_default_prechecks;
  pending_default_precheck_t* pending_default_prechecks;
  pending_default_precheck_t* pending_default_prechecks_tail;
  bool aliases_resolved;
  bool aliases_checked;
  bool has_deferred_defaults;
  bool has_type_errortype;
  bool recording_alias_answers;
  alias_answer_map_t alias_answers[ALIAS_QUESTION_COUNT];
  ast_ptr_map_t alias_written_bodies;
  ast_ptr_set_t early_checked_aliases;

  // The copies of type parameters (reify.c).
  alpha_typeparam_t* alpha_typeparams;
  alpha_origin_map_t alpha_origins;
  typeparam_copies_map_t typeparam_copies;
  typeparam_canon_map_t typeparam_canon;
  uint64_t cap_canon_gen;
  size_t cap_canon_suppress_depth;

  // See program_constraint_answer.
  alias_memo_t* constraint_answers;

  // See program_tuples_decided.
  alias_memo_t* decided_tuples;

  // See program_alias_parts.
  alias_memo_t* alias_parts;
  ast_ptr_map_t effective_decls;

  // The origins of the anonymous definitions, and the counts that give
  // their ordinals.
  anon_map_t anon_keys;
  anon_counts_t anon_counts;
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
  p->alias_viewpoints = NULL;
  p->covered_members = NULL;
  written_def_map_init(&p->written_defs, 16);
  p->written_types = NULL;
  p->attach_state = ATTACH_NOT_RUN;
  p->last_pass_done = PASS_PARSE;
  p->passes_failed = false;
  p->default_checks = NULL;
  template_map_init(&p->templates, 64);
  method_sources_map_init(&p->method_sources, 64);
  ast_ptr_set_init(&p->local_methods, 64);
  ast_ptr_set_init(&p->deferred_body_entities, 16);
  ast_ptr_set_init(&p->simplified_entities, 32);
  member_simplify_map_init(&p->member_simplified, 64);
  p->member_simplifying = NULL;
  p->member_simplifying_depth = 0;
  p->simplify_failed = false;
  alias_paths_map_init(&p->alias_paths, 16);
  alias_growth_map_init(&p->alias_growth, 1);
  alias_renames_map_init(&p->alias_renames, 16);
  alias_step_prechecks_map_init(&p->alias_step_prechecks, 16);
  tp_default_prechecks_map_init(&p->tp_default_prechecks, 8);
  p->pending_default_prechecks = NULL;
  p->pending_default_prechecks_tail = NULL;
  p->aliases_resolved = false;
  p->aliases_checked = false;
  p->has_deferred_defaults = false;
  p->has_type_errortype = false;
  p->recording_alias_answers = false;

  for(size_t i = 0; i < ALIAS_QUESTION_COUNT; i++)
    alias_answer_map_init(&p->alias_answers[i], 16);

  ast_ptr_map_init(&p->alias_written_bodies, 16);
  ast_ptr_set_init(&p->early_checked_aliases, 16);

  p->alpha_typeparams = NULL;
  alpha_origin_map_init(&p->alpha_origins, 16);
  typeparam_copies_map_init(&p->typeparam_copies, 16);
  typeparam_canon_map_init(&p->typeparam_canon, 64);
  p->constraint_answers = NULL;
  p->decided_tuples = NULL;
  p->alias_parts = NULL;
  p->cap_canon_gen = 0;
  p->cap_canon_suppress_depth = 0;
  ast_ptr_map_init(&p->effective_decls, 64);
  anon_map_init(&p->anon_keys, 16);
  anon_counts_init(&p->anon_counts, 16);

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
  method_sources_map_destroy(&program->method_sources);
  ast_ptr_set_destroy(&program->local_methods);
  ast_ptr_set_destroy(&program->deferred_body_entities);
  ast_ptr_set_destroy(&program->simplified_entities);
  member_simplify_map_destroy(&program->member_simplified);

  while(program->member_simplifying != NULL)
  {
    member_simplifying_frame_t* next = program->member_simplifying->next;
    POOL_FREE(member_simplifying_frame_t, program->member_simplifying);
    program->member_simplifying = next;
  }

  while(program->alias_viewpoints != NULL)
  {
    alias_viewpoint_t* next = program->alias_viewpoints->next;
    ast_free_unattached(program->alias_viewpoints->arrow);
    POOL_FREE(alias_viewpoint_t, program->alias_viewpoints);
    program->alias_viewpoints = next;
  }

  while(program->covered_members != NULL)
  {
    covered_member_t* next = program->covered_members->next;
    ast_free_unattached(program->covered_members->type);
    POOL_FREE(covered_member_t, program->covered_members);
    program->covered_members = next;
  }

  written_types_free(program->written_types);
  written_def_map_destroy(&program->written_defs);
  alias_paths_map_destroy(&program->alias_paths);
  alias_growth_map_destroy(&program->alias_growth);
  alias_renames_map_destroy(&program->alias_renames);
  alias_step_prechecks_map_destroy(&program->alias_step_prechecks);
  tp_default_prechecks_map_destroy(&program->tp_default_prechecks);

  while(program->pending_default_prechecks != NULL)
  {
    pending_default_precheck_t* next = program->pending_default_prechecks->next;
    ast_free_unattached(program->pending_default_prechecks->type);

    if(program->pending_default_prechecks->owned_temps != NULL)
      ast_free_unattached(program->pending_default_prechecks->owned_temps);

    POOL_FREE(pending_default_precheck_t, program->pending_default_prechecks);
    program->pending_default_prechecks = next;
  }

  program->pending_default_prechecks_tail = NULL;

  for(size_t i = 0; i < ALIAS_QUESTION_COUNT; i++)
    alias_answer_map_destroy(&program->alias_answers[i]);

  size_t wb_i = HASHMAP_BEGIN;
  ast_ptr_pair_t* wb;

  while((wb = ast_ptr_map_next(&program->alias_written_bodies, &wb_i)) != NULL)
    ast_free_unattached(wb->val);

  ast_ptr_map_destroy(&program->alias_written_bodies);
  ast_ptr_set_destroy(&program->early_checked_aliases);

  ast_ptr_map_destroy(&program->effective_decls);
  typeparam_canon_map_destroy(&program->typeparam_canon);
  alias_memo_free(program->constraint_answers);
  alias_memo_free(program->decided_tuples);
  alias_memo_free(program->alias_parts);
  typeparam_copies_map_destroy(&program->typeparam_copies);
  alpha_origin_map_destroy(&program->alpha_origins);

  while(program->alpha_typeparams != NULL)
  {
    alpha_typeparam_t* next = program->alpha_typeparams->next;
    ast_free(program->alpha_typeparams->alpha);
    POOL_FREE(alpha_typeparam_t, program->alpha_typeparams);
    program->alpha_typeparams = next;
  }

  anon_map_destroy(&program->anon_keys);
  anon_counts_destroy(&program->anon_counts);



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


// True if the link must leave out this module search path: the host OS added it
// (see os_search_paths), so it holds the build machine's libraries, and the
// program doesn't link against those. Call links_build_machine_libs last: it
// needs opt->triple, which a caller with no OS paths can leave NULL.
static bool skip_link_search_path(pass_opt_t* opt, const char* path)
{
  return (opt->os_search_paths != NULL)
    && (strlist_find(opt->os_search_paths, path) != NULL)
    && !links_build_machine_libs(opt);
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


void program_add_alias_viewpoint(ast_t* def, ast_t* arrow, bool in_params,
  size_t default_of)
{
  program_t* p = program_of(def);
  alias_viewpoint_t* v = POOL_ALLOC(alias_viewpoint_t);
  v->def = def;
  v->arrow = arrow;
  v->in_params = in_params;
  v->default_of = default_of;
  v->next = p->alias_viewpoints;
  p->alias_viewpoints = v;
}


alias_viewpoint_t* program_alias_viewpoints(ast_t* anchor)
{
  return program_of(anchor)->alias_viewpoints;
}


void program_add_covered_member(ast_t* method, ast_t* type)
{
  program_t* p = program_of(method);
  covered_member_t* m = POOL_ALLOC(covered_member_t);
  m->method = method;
  m->type = type;
  m->next = p->covered_members;
  p->covered_members = m;
}


covered_member_t* program_covered_members(ast_t* anchor)
{
  return program_of(anchor)->covered_members;
}


void program_keep_written_def(ast_t* def)
{
  program_t* p = program_of(def);
  written_def_t key = {def, NULL};
  size_t index = HASHMAP_UNKNOWN;

  if(written_def_map_get(&p->written_defs, &key, &index) != NULL)
    return;

  written_def_t* w = POOL_ALLOC(written_def_t);
  w->def = def;
  w->copy = ast_dup(def);
  written_def_map_putindex(&p->written_defs, w, index);
}


ast_t* program_written_def(ast_t* def)
{
  written_def_t key = {def, NULL};
  size_t index = HASHMAP_UNKNOWN;
  written_def_t* w = written_def_map_get(&program_of(def)->written_defs, &key,
    &index);

  return (w != NULL) ? w->copy : NULL;
}


written_types_t* program_written_types(ast_t* anchor)
{
  program_t* p = program_of(anchor);

  if(p->written_types == NULL)
    p->written_types = written_types_create();

  return p->written_types;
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


pass_id program_last_pass_done(ast_t* ast)
{
  return program_of(ast)->last_pass_done;
}


void program_set_last_pass_done(ast_t* ast, pass_id pass)
{
  program_of(ast)->last_pass_done = pass;
}


bool program_passes_failed(ast_t* ast)
{
  return program_of(ast)->passes_failed;
}


void program_set_passes_failed(ast_t* ast)
{
  program_of(ast)->passes_failed = true;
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


static method_source_t* make_method_source(ast_t* entry, ast_t* member,
  bool body)
{
  method_source_t* s = POOL_ALLOC(method_source_t);
  s->entry = entry;
  s->member = member;
  s->body = body;
  s->next = NULL;
  return s;
}


static void invalidate_effective_decl(program_t* p, ast_t* method)
{
  ast_ptr_pair_t ekey;
  ekey.key = method;
  ekey.val = NULL;
  ast_ptr_pair_t* eprev = ast_ptr_map_remove(&p->effective_decls, &ekey);

  if(eprev != NULL)
    ast_ptr_pair_free(eprev);
}


void program_set_method_source(ast_t* anchor, ast_t* method, ast_t* entry,
  ast_t* member, bool body)
{
  program_t* p = program_of(anchor);
  method_sources_t* e = POOL_ALLOC(method_sources_t);
  e->method = method;
  e->sources = make_method_source(entry, member, body);
  e->deferred_clash = false;
  method_sources_t* prev = method_sources_map_put(&p->method_sources, e);

  if(prev != NULL)
    method_sources_free(prev);

  invalidate_effective_decl(p, method);
}


void program_add_method_source(ast_t* anchor, ast_t* method, ast_t* entry,
  ast_t* member, bool body)
{
  program_t* p = program_of(anchor);
  method_source_t* s = program_method_sources(anchor, method);
  pony_assert(s != NULL);

  while(s->next != NULL)
    s = s->next;

  s->next = make_method_source(entry, member, body);
  invalidate_effective_decl(p, method);
}


method_source_t* program_method_sources(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  method_sources_t key;
  key.method = method;
  size_t index = HASHMAP_UNKNOWN;
  method_sources_t* e = method_sources_map_get(&p->method_sources, &key,
    &index);
  return (e == NULL) ? NULL : e->sources;
}


void program_remove_method_sources(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  method_sources_t key;
  key.method = method;
  method_sources_t* prev = method_sources_map_remove(&p->method_sources, &key);

  if(prev != NULL)
    method_sources_free(prev);

  invalidate_effective_decl(p, method);
}


void program_set_method_deferred_clash(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  method_sources_t key;
  key.method = method;
  size_t index = HASHMAP_UNKNOWN;
  method_sources_t* e = method_sources_map_get(&p->method_sources, &key,
    &index);
  pony_assert(e != NULL);
  e->deferred_clash = true;
}


bool program_method_has_deferred_clash(ast_t* anchor, ast_t* method)
{
  program_t* p = program_of(anchor);
  method_sources_t key;
  key.method = method;
  size_t index = HASHMAP_UNKNOWN;
  method_sources_t* e = method_sources_map_get(&p->method_sources, &key,
    &index);
  return (e != NULL) && e->deferred_clash;
}


void program_set_entity_bodies_deferred(ast_t* entity)
{
  program_t* p = program_of(entity);
  ast_ptr_entry_t key;
  key.node = entity;
  size_t index = HASHMAP_UNKNOWN;

  if(ast_ptr_set_get(&p->deferred_body_entities, &key, &index) != NULL)
    return;

  ast_ptr_entry_t* e = POOL_ALLOC(ast_ptr_entry_t);
  e->node = entity;
  ast_ptr_set_putindex(&p->deferred_body_entities, e, index);
}


bool program_entity_bodies_deferred(ast_t* entity)
{
  program_t* p = program_of(entity);
  ast_ptr_entry_t key;
  key.node = entity;
  size_t index = HASHMAP_UNKNOWN;
  return ast_ptr_set_get(&p->deferred_body_entities, &key, &index) != NULL;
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


void program_set_alias_growth(ast_t* def, alias_param_growth_t* params,
  size_t count, bool grows)
{
  alias_growth_t* g = POOL_ALLOC(alias_growth_t);
  g->def = def;
  g->params = params;
  g->count = count;
  g->grows = grows;
  g = alias_growth_map_put(&program_of(def)->alias_growth, g);

  if(g != NULL)
    alias_growth_free(g);
}

const alias_growth_t* program_alias_growth(ast_t* def)
{
  alias_growth_t key;
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  return alias_growth_map_get(&program_of(def)->alias_growth, &key, &index);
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


void program_set_aliases_resolved(ast_t* ast)
{
  program_of(ast)->aliases_resolved = true;
}


bool program_aliases_resolved(ast_t* ast)
{
  return program_of(ast)->aliases_resolved;
}


void program_set_aliases_checked(ast_t* ast)
{
  program_of(ast)->aliases_checked = true;
}


void program_clear_aliases_checked(ast_t* ast)
{
  program_of(ast)->aliases_checked = false;
}


bool program_aliases_checked(ast_t* ast)
{
  return program_of(ast)->aliases_checked;
}


void program_set_has_deferred_defaults(ast_t* ast)
{
  ast_t* program = ast_nearest(ast, TK_PROGRAM);

  if(program != NULL)
    ((program_t*)ast_data(program))->has_deferred_defaults = true;
}


void program_clear_has_deferred_defaults(ast_t* ast)
{
  ast_t* program = ast_nearest(ast, TK_PROGRAM);

  if(program != NULL)
    ((program_t*)ast_data(program))->has_deferred_defaults = false;
}


bool program_has_deferred_defaults(ast_t* ast)
{
  ast_t* program = ast_nearest(ast, TK_PROGRAM);

  if(program == NULL)
    return true;

  return ((program_t*)ast_data(program))->has_deferred_defaults;
}


void program_set_has_type_errortype(ast_t* ast)
{
  ast_t* program = ast_nearest(ast, TK_PROGRAM);

  if(program != NULL)
    ((program_t*)ast_data(program))->has_type_errortype = true;
}


bool program_has_type_errortype(ast_t* ast)
{
  ast_t* program = ast_nearest(ast, TK_PROGRAM);

  if(program == NULL)
    return true;

  return ((program_t*)ast_data(program))->has_type_errortype;
}


void program_record_alias_answers(ast_t* program, bool record)
{
  ((program_t*)ast_data(program))->recording_alias_answers = record;
}


void program_set_alias_answer(ast_t* def, alias_question_t question,
  bool answer)
{
  program_t* p = program_of(def);

  if(!p->recording_alias_answers)
    return;

  alias_answer_entry_t* e = POOL_ALLOC(alias_answer_entry_t);
  e->def = def;
  e->answer = answer;
  alias_answer_map_put(&p->alias_answers[question], e);
}


bool program_alias_answer(ast_t* def, alias_question_t question, bool* answer)
{
  program_t* p = program_of(def);
  alias_answer_entry_t key;
  key.def = def;
  size_t i = HASHMAP_UNKNOWN;
  alias_answer_entry_t* e = alias_answer_map_get(&p->alias_answers[question],
    &key, &i);

  if(e == NULL)
    return false;

  *answer = e->answer;
  return true;
}


void program_alias_body_changed(ast_t* def)
{
  program_t* p = program_of(def);

  // Another alias can have the one that changed as a part.
  alias_memo_free(p->alias_parts);
  p->alias_parts = NULL;
  alias_memo_free(p->decided_tuples);
  p->decided_tuples = NULL;

  for(size_t i = 0; i < ALIAS_QUESTION_COUNT; i++)
  {
    alias_answer_map_destroy(&p->alias_answers[i]);
    alias_answer_map_init(&p->alias_answers[i], 16);
  }

  alias_paths_map_destroy(&p->alias_paths);
  alias_paths_map_init(&p->alias_paths, 16);
  ast_ptr_set_destroy(&p->early_checked_aliases);
  ast_ptr_set_init(&p->early_checked_aliases, 16);
}


void program_set_alias_early_checked(ast_t* def)
{
  if(def == NULL)
    return;

  program_t* p = program_of(def);

  if(p == NULL)
    return;

  ast_ptr_entry_t key;
  key.node = def;
  size_t i = HASHMAP_UNKNOWN;

  if(ast_ptr_set_get(&p->early_checked_aliases, &key, &i) == NULL)
  {
    ast_ptr_entry_t* e = POOL_ALLOC(ast_ptr_entry_t);
    e->node = def;
    ast_ptr_set_putindex(&p->early_checked_aliases, e, i);
  }
}


bool program_alias_early_checked(ast_t* def)
{
  if(def == NULL)
    return false;

  program_t* p = program_of(def);

  if(p == NULL)
    return false;

  ast_ptr_entry_t key;
  key.node = def;
  size_t i = HASHMAP_UNKNOWN;
  return ast_ptr_set_get(&p->early_checked_aliases, &key, &i) != NULL;
}


static size_t precheck_temp_index(ast_t* tp, ast_t* temps)
{
  if((tp == NULL) || (temps == NULL))
    return SIZE_MAX;

  size_t idx = 0;

  for(ast_t* c = ast_child(temps); c != NULL; c = ast_sibling(c), idx++)
  {
    if(c == tp)
      return idx;
  }

  return SIZE_MAX;
}

typedef struct precheck_eq_env_t
{
  ast_t* a_temps;
  ast_t* b_temps;
} precheck_eq_env_t;

static bool precheck_temp_same(ast_t* a, ast_t* b, bool* result, void* env)
{
  precheck_eq_env_t* e = (precheck_eq_env_t*)env;
  ast_t* da = (ast_t*)ast_data(a);
  ast_t* db = (ast_t*)ast_data(b);
  size_t ia = precheck_temp_index(da, e->a_temps);
  size_t ib = precheck_temp_index(db, e->b_temps);

  if((ia == SIZE_MAX) && (ib == SIZE_MAX))
    return false;

  if((ia != ib) ||
    (type_starts_with_pending_capset(a) != type_starts_with_pending_capset(b)))
  {
    *result = false;
    return true;
  }

  // Compare capability, ephemerality, and any recorded cap-series children
  // beyond child 0 (TK_ID), since hook->same replaces normal child recursion.
  type_tree_hook_t hook = {precheck_temp_same, NULL, env};
  ast_t* ca = ast_sibling(ast_child(a));
  ast_t* cb = ast_sibling(ast_child(b));

  while((ca != NULL) && (cb != NULL))
  {
    if(!type_same_tree_hooked(ca, cb, &hook))
    {
      *result = false;
      return true;
    }

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  *result = (ca == NULL) && (cb == NULL);
  return true;
}

static bool precheck_flags_equal(ast_t* a, ast_t* b)
{
  if((a == NULL) || (b == NULL))
    return a == b;

  token_id id = ast_id(a);

  if(id != ast_id(b))
    return false;

  if(((id == TK_ISECTTYPE) || (id == TK_TYPEALIASREF)) &&
    (ast_checkflag(a, AST_FLAG_ISECT_CHECKED) !=
      ast_checkflag(b, AST_FLAG_ISECT_CHECKED)))
    return false;

  if((id == TK_ARROW) &&
    (ast_checkflag(a, AST_FLAG_RECORDED_STEPS) !=
      ast_checkflag(b, AST_FLAG_RECORDED_STEPS)))
    return false;

  if((id == TK_TYPEPARAMREF) &&
    (ast_checkflag(ast_childidx(a, 1), AST_FLAG_WRITTEN_CAP) !=
      ast_checkflag(ast_childidx(b, 1), AST_FLAG_WRITTEN_CAP)))
    return false;

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!precheck_flags_equal(ca, cb))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

static bool precheck_ast_equal(ast_t* a, ast_t* a_temps, ast_t* b,
  ast_t* b_temps)
{
  if((a == NULL) || (b == NULL))
    return a == b;

  precheck_eq_env_t env = {a_temps, b_temps};
  type_tree_hook_t hook = {precheck_temp_same, NULL, &env};
  return type_same_tree_hooked(a, b, &hook) && precheck_flags_equal(a, b);
}

static bool same_default_arg_context(ast_t* a, ast_t* b)
{
  if(a == b)
    return true;

  if((a == NULL) || (b == NULL))
    return false;

  ast_t* pa = ast_parent(a);
  ast_t* pb = ast_parent(b);

  if((pa == NULL) || (pb == NULL) || (ast_id(pa) != TK_TYPEARGS) ||
    (ast_id(pb) != TK_TYPEARGS) || (ast_index(a) != ast_index(b)))
    return false;

  ast_t* ra = ast_parent(pa);
  ast_t* rb = ast_parent(pb);

  if((ra == NULL) || (rb == NULL) || (ast_id(ra) != ast_id(rb)) ||
    (ast_data(ra) != ast_data(rb)))
    return false;

  token_id rid = ast_id(ra);

  if((rid == TK_NOMINAL) || (rid == TK_TYPEALIASREF))
  {
    size_t cap_idx = (rid == TK_NOMINAL) ? 3 : 2;

    if(!type_same_tree(ast_childidx(ra, cap_idx), ast_childidx(rb, cap_idx)) ||
      !type_same_tree(ast_childidx(ra, cap_idx + 1),
        ast_childidx(rb, cap_idx + 1)))
      return false;
  }

  ast_t* ga = ast_parent(ra);
  ast_t* gb = ast_parent(rb);

  if((ga == NULL) || (ga != gb))
    return false;

  token_id gid = ast_id(ga);
  return (gid == TK_TUPLETYPE) || (gid == TK_UNIONTYPE) ||
    (gid == TK_ISECTTYPE);
}


void program_clear_alias_paths(ast_t* anchor)
{
  if(anchor == NULL)
    return;

  program_t* p = program_of(anchor);
  alias_paths_map_destroy(&p->alias_paths);
  alias_paths_map_init(&p->alias_paths, 16);
}


alias_step_precheck_t* program_add_alias_step_precheck_owned(ast_t* def,
  ast_t* type, ast_t* owned_temps, ast_t* method, uint16_t paths,
  bool in_constraint, bool clear_paths, bool* changed_out)
{
  if(changed_out != NULL)
    *changed_out = false;

  program_t* p = program_of(def);
  alias_step_prechecks_entry_t key;
  key.def = def;
  key.head = NULL;
  key.count = 0;
  size_t i = HASHMAP_UNKNOWN;
  alias_step_prechecks_entry_t* e = alias_step_prechecks_map_get(
    &p->alias_step_prechecks, &key, &i);

  if(e == NULL)
  {
    e = POOL_ALLOC(alias_step_prechecks_entry_t);
    e->def = def;
    e->head = NULL;
    e->count = 0;
    alias_step_prechecks_map_putindex(&p->alias_step_prechecks, e, i);
  }

  for(alias_step_precheck_t* cur = e->head; cur != NULL; cur = cur->next)
  {
    if((cur->method == method) && (cur->in_constraint == in_constraint) &&
      precheck_ast_equal(cur->owned_temps, cur->owned_temps, owned_temps,
        owned_temps) &&
      precheck_ast_equal(cur->type, cur->owned_temps, type, owned_temps))
    {
      ast_free_unattached(type);
      ast_free_unattached(owned_temps);

      if((cur->paths | paths) != cur->paths)
      {
        cur->paths |= paths;

        if(changed_out != NULL)
          *changed_out = true;

        if(clear_paths && (ast_id(def) == TK_TYPE))
          program_clear_alias_paths(def);
      }

      return cur;
    }
  }

  alias_step_precheck_t* node = POOL_ALLOC(alias_step_precheck_t);
  node->type = type;
  node->owned_temps = owned_temps;
  node->method = method;
  node->paths = paths;
  node->in_constraint = in_constraint;
  node->next = e->head;
  e->head = node;
  e->count++;

  if(changed_out != NULL)
    *changed_out = true;

  if(clear_paths && (ast_id(def) == TK_TYPE))
    program_clear_alias_paths(def);

  return node;
}


void program_update_alias_step_precheck_paths(ast_t* def,
  alias_step_precheck_t* sp, uint16_t paths, bool clear_paths)
{
  sp->paths |= paths;

  if(clear_paths && (ast_id(def) == TK_TYPE))
    program_clear_alias_paths(def);
}


void program_add_alias_step_precheck(ast_t* def, ast_t* type, uint16_t paths)
{
  program_add_alias_step_precheck_owned(def, ast_dup(type), NULL, NULL, paths,
    false, true, NULL);
}


void program_add_typeparam_default_precheck_owned(ast_t* tp, ast_t* arg,
  ast_t* type, ast_t* owned_temps, const typeparam_default_precheck_t* parent,
  uint16_t frozen_paths, bool paths_frozen)
{
  program_t* p = program_of(tp);
  tp_default_prechecks_entry_t key;
  key.tp = tp;
  key.head = NULL;
  key.count = 0;
  size_t i = HASHMAP_UNKNOWN;
  tp_default_prechecks_entry_t* e = tp_default_prechecks_map_get(
    &p->tp_default_prechecks, &key, &i);

  if(e == NULL)
  {
    e = POOL_ALLOC(tp_default_prechecks_entry_t);
    e->tp = tp;
    e->head = NULL;
    e->count = 0;
    tp_default_prechecks_map_putindex(&p->tp_default_prechecks, e, i);
  }

  for(typeparam_default_precheck_t* cur = e->head; cur != NULL; cur = cur->next)
  {
    bool same_ctx = paths_frozen ?
      (cur->paths_frozen && (cur->frozen_paths == frozen_paths)) :
      (!cur->paths_frozen && same_default_arg_context(cur->arg, arg));

    if((cur->parent == parent) && same_ctx &&
      precheck_ast_equal(cur->owned_temps, cur->owned_temps, owned_temps,
        owned_temps) &&
      precheck_ast_equal(cur->type, cur->owned_temps, type, owned_temps))
    {
      ast_free_unattached(type);
      ast_free_unattached(owned_temps);
      return;
    }
  }

  typeparam_default_precheck_t* node = POOL_ALLOC(typeparam_default_precheck_t);
  node->owner_tp = tp;
  node->arg = paths_frozen ? NULL : arg;
  node->type = type;
  node->owned_temps = owned_temps;
  node->frozen_paths = frozen_paths;
  node->paths_frozen = paths_frozen;
  node->parent = parent;
  node->next = e->head;
  e->head = node;
  e->count++;
}


const typeparam_default_precheck_t* program_typeparam_default_prechecks(
  ast_t* tp)
{
  if(tp == NULL)
    return NULL;

  program_t* p = program_of(tp);
  tp_default_prechecks_entry_t key;
  key.tp = tp;
  key.head = NULL;
  key.count = 0;
  size_t i = HASHMAP_UNKNOWN;
  tp_default_prechecks_entry_t* e = tp_default_prechecks_map_get(
    &p->tp_default_prechecks, &key, &i);
  return (e == NULL) ? NULL : e->head;
}


void program_for_each_typeparam_default_precheck(ast_t* anchor,
  typeparam_default_precheck_fn fn, void* ctx)
{
  if((anchor == NULL) || (fn == NULL))
    return;

  program_t* p = program_of(anchor);
  size_t i = HASHMAP_BEGIN;
  tp_default_prechecks_entry_t* e;

  while((e = tp_default_prechecks_map_next(&p->tp_default_prechecks, &i)) !=
    NULL)
  {
    for(typeparam_default_precheck_t* cur = e->head; cur != NULL;
      cur = cur->next)
      fn(cur, ctx);
  }
}


void program_add_pending_default_precheck(ast_t* anchor, ast_t* owner,
  ast_t* arg, ast_t* type, ast_t* owned_temps,
  const typeparam_default_precheck_t* src_precheck)
{
  pony_assert(program_last_pass_done(anchor) < PASS_TYPEALIAS_RECURSION);
  program_t* p = program_of(anchor);
  pending_default_precheck_t* node = POOL_ALLOC(pending_default_precheck_t);
  node->owner = owner;
  node->arg = arg;
  node->type = type;
  node->owned_temps = owned_temps;
  node->src_precheck = src_precheck;
  node->next = NULL;

  if(p->pending_default_prechecks_tail == NULL)
    p->pending_default_prechecks = node;
  else
    p->pending_default_prechecks_tail->next = node;

  p->pending_default_prechecks_tail = node;
}


bool program_has_pending_default_prechecks(ast_t* anchor)
{
  if(anchor == NULL)
    return false;

  program_t* p = program_of(anchor);
  return p->pending_default_prechecks != NULL;
}


pending_default_precheck_t* program_take_pending_default_prechecks(
  ast_t* anchor)
{
  if(anchor == NULL)
    return NULL;

  program_t* p = program_of(anchor);
  pending_default_precheck_t* head = p->pending_default_prechecks;
  p->pending_default_prechecks = NULL;
  p->pending_default_prechecks_tail = NULL;
  return head;
}


const alias_step_precheck_t* program_alias_step_prechecks(ast_t* def)
{
  if(def == NULL)
    return NULL;

  program_t* p = program_of(def);

  if(p == NULL)
    return NULL;

  alias_step_prechecks_entry_t key;
  key.def = def;
  key.head = NULL;
  size_t i = HASHMAP_UNKNOWN;
  alias_step_prechecks_entry_t* e = alias_step_prechecks_map_get(
    &p->alias_step_prechecks, &key, &i);
  return (e == NULL) ? NULL : e->head;
}


void program_set_alias_written_body(ast_t* def, ast_t* body)
{
  program_t* p = program_of(def);
  ast_ptr_pair_t key;
  key.key = def;
  key.val = NULL;
  size_t i = HASHMAP_UNKNOWN;
  ast_ptr_pair_t* e = ast_ptr_map_get(&p->alias_written_bodies, &key, &i);
  ast_t* copy = ast_dup(body);

  if(e != NULL)
  {
    ast_free_unattached(e->val);
    e->val = copy;
    return;
  }

  e = POOL_ALLOC(ast_ptr_pair_t);
  e->key = def;
  e->val = copy;
  ast_ptr_map_putindex(&p->alias_written_bodies, e, i);
}


ast_t* program_alias_written_body(ast_t* def)
{
  if(def == NULL)
    return NULL;

  program_t* p = program_of(def);

  if(p == NULL)
    return NULL;

  ast_ptr_pair_t key;
  key.key = def;
  key.val = NULL;
  size_t i = HASHMAP_UNKNOWN;
  ast_ptr_pair_t* e = ast_ptr_map_get(&p->alias_written_bodies, &key, &i);
  return (e == NULL) ? NULL : e->val;
}


void program_reset_alias_recursion_caches(ast_t* def)
{
  program_alias_body_changed(def);
  program_t* p = program_of(def);
  alias_growth_map_destroy(&p->alias_growth);
  alias_growth_map_init(&p->alias_growth, 1);
  alias_renames_map_destroy(&p->alias_renames);
  alias_renames_map_init(&p->alias_renames, 16);
}


ast_t* program_copy_typeparam(ast_t* typeparam, typeparam_copy_t kind)
{
  program_t* p = program_of(typeparam);
  ast_t* alpha = ast_dup(typeparam);
  ast_setdata(alpha, alpha);
  ast_set_scope(alpha, ast_nearest(typeparam, TK_PROGRAM));

  alpha_typeparam_t* l = POOL_ALLOC(alpha_typeparam_t);
  l->typeparam = typeparam;
  l->alpha = alpha;
  l->index = (p->alpha_typeparams == NULL) ? 0 :
    (p->alpha_typeparams->index + 1);
  l->kind = kind;
  l->next = p->alpha_typeparams;
  p->alpha_typeparams = l;
  alpha_origin_map_put(&p->alpha_origins, l);
  return alpha;
}


static typeparam_copies_t** copies_link(ast_t* typeparam, size_t hash)
{
  program_t* p = program_of(typeparam);
  typeparam_copies_entry_t key;
  key.typeparam = typeparam;
  key.hash = hash;
  size_t i = HASHMAP_UNKNOWN;
  typeparam_copies_entry_t* e = typeparam_copies_map_get(&p->typeparam_copies,
    &key, &i);

  if(e == NULL)
  {
    e = POOL_ALLOC(typeparam_copies_entry_t);
    e->typeparam = typeparam;
    e->hash = hash;
    e->copies = NULL;
    typeparam_copies_map_putindex(&p->typeparam_copies, e, i);
  }

  return &e->copies;
}


const typeparam_copies_t* program_typeparam_copies(ast_t* typeparam,
  size_t hash)
{
  return *copies_link(typeparam, hash);
}


void program_add_typeparam_copies(ast_t* typeparam, size_t hash,
  ast_t* typeargs, bool reusable)
{
  typeparam_copies_t** link = copies_link(typeparam, hash);

  while(*link != NULL)
    link = &(*link)->next;

  typeparam_copies_t* c = POOL_ALLOC(typeparam_copies_t);
  c->typeargs = typeargs;
  c->reusable = reusable;
  c->next = NULL;
  *link = c;
}


static alpha_typeparam_t* alpha_entry(ast_t* alpha)
{
  // A copy is its own data and has no parent, and its scope is the program. Any
  // other type parameter can be in a method that isn't attached to a type, and
  // the scope of that method can be gone. So don't look above it.
  if((ast_data(alpha) != alpha) || (ast_parent(alpha) != NULL))
    return NULL;

  ast_t* program = ast_scope_parent(alpha);

  if((program == NULL) || (ast_id(program) != TK_PROGRAM))
    return NULL;

  program_t* p = (program_t*)ast_data(program);
  alpha_typeparam_t probe;
  probe.alpha = alpha;
  size_t i = HASHMAP_UNKNOWN;
  return alpha_origin_map_get(&p->alpha_origins, &probe, &i);
}


ast_t* program_alpha_origin(ast_t* alpha)
{
  alpha_typeparam_t* l = alpha_entry(alpha);
  return (l == NULL) ? NULL : l->typeparam;
}


typeparam_copy_t program_alpha_kind(ast_t* alpha)
{
  alpha_typeparam_t* l = alpha_entry(alpha);
  pony_assert(l != NULL);
  return l->kind;
}


size_t program_alpha_index(ast_t* alpha)
{
  alpha_typeparam_t* l = alpha_entry(alpha);
  pony_assert(l != NULL);
  return l->index;
}


bool program_is_method(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return true;

    default:
      return false;
  }
}


static bool is_named_definition(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_TYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return true;

    default:
      return false;
  }
}


const char* program_member_name(ast_t* member)
{
  if(ast_id(member) == TK_METHODGROUP)
    member = ast_child(member);

  return ast_name(ast_childidx(member, 1));
}


bool anon_slot_has_method(anon_slot_t slot)
{
  return (slot == ANON_SLOT_METHOD) || (slot == ANON_SLOT_PARAM_DEFAULT);
}


// The number of methods of one name that a walk of a definition's members
// has passed.
typedef struct name_count_t
{
  const char* name;
  size_t count;
} name_count_t;

static size_t name_count_hash(name_count_t* e)
{
  return ponyint_hash_ptr(e->name);
}

static bool name_count_cmp(name_count_t* a, name_count_t* b)
{
  return a->name == b->name;
}

static void name_count_free(name_count_t* e)
{
  POOL_FREE(name_count_t, e);
}

DECLARE_HASHMAP(name_counts, name_counts_t, name_count_t);
DEFINE_HASHMAP(name_counts, name_counts_t, name_count_t, name_count_hash,
  name_count_cmp, name_count_free);

// Adds n to the count of methods named `name`, and returns the count before.
static size_t name_count_add(name_counts_t* counts, const char* name,
  size_t n)
{
  name_count_t probe;
  probe.name = name;
  size_t i = HASHMAP_UNKNOWN;
  name_count_t* e = name_counts_get(counts, &probe, &i);

  if(e == NULL)
  {
    e = POOL_ALLOC(name_count_t);
    e->name = name;
    e->count = 0;
    name_counts_putindex(counts, e, i);
  }

  size_t before = e->count;
  e->count += n;
  return before;
}

size_t program_method_positions(ast_t* def, method_position_fn fn, void* env)
{
  name_counts_t counts;
  name_counts_init(&counts, 8);
  size_t visited = 0;

  for(ast_t* m = ast_child(ast_childidx(def, 4)); m != NULL;
    m = ast_sibling(m))
  {
    visited++;

    if(ast_id(m) == TK_METHODGROUP)
    {
      size_t n = ast_childcount(m);
      name_count_add(&counts, program_member_name(m), n);

      for(ast_t* g = ast_child(m); g != NULL; g = ast_sibling(g))
        fn(env, g, ast_index(g));

      visited += n;
    } else if(program_is_method(m)) {
      // Before a pass puts the methods of one name in a group, each is a
      // member of its own, and its position follows the positions of the
      // earlier methods of its name.
      fn(env, m, name_count_add(&counts, program_member_name(m), 1));
    }
  }

  name_counts_destroy(&counts);
  return visited;
}


// The node `depth` levels below `top` on the path from `top` down to
// `point`, or NULL when the path is shorter.
static ast_t* path_below(ast_t* top, ast_t* point, size_t depth)
{
  size_t len = 0;

  for(ast_t* n = point; n != top; n = ast_parent(n))
    len++;

  if(depth > len)
    return NULL;

  ast_t* n = point;

  for(size_t i = len; i > depth; i--)
    n = ast_parent(n);

  return n;
}

// Fills in `key` for a point below the method `method`, which is `depth`
// levels below the enclosing definition, when the point is inside the
// default argument of one of the method's parameters. The compiler checks
// such a default when a call first needs it, which can be before it checks
// the method, so the default has a slot of its own. Returns false for every
// other point.
static bool param_default_slot(ast_t* def, ast_t* point, ast_t* method,
  size_t depth, anon_key_t* key)
{
  ast_t* params = path_below(def, point, depth + 1);
  ast_t* param = path_below(def, point, depth + 2);
  ast_t* in_param = path_below(def, point, depth + 3);

  if((params != ast_childidx(method, 3)) || (param == NULL) ||
    (in_param != ast_childidx(param, 2)))
    return false;

  key->slot = ANON_SLOT_PARAM_DEFAULT;
  key->index = ast_index(param);
  return true;
}

// Fills in `key` for a point below `def`, a type or an alias.
static void entity_slot(ast_t* def, ast_t* point, anon_key_t* key)
{
  ast_t* c1 = path_below(def, point, 1);
  ast_t* c2 = path_below(def, point, 2);
  ast_t* c3 = path_below(def, point, 3);
  key->enclosing = def;
  size_t pos = ast_index(c1);

  switch(pos)
  {
    case 1:
      if((c2 != NULL) && (c3 != NULL))
      {
        key->index = ast_index(c2);

        if(c3 == ast_childidx(c2, 1))
        {
          key->slot = ANON_SLOT_CONSTRAINT;
          return;
        }

        if(c3 == ast_childidx(c2, 2))
        {
          key->slot = ANON_SLOT_DEFAULT;
          return;
        }
      }
      break;

    case 3:
      key->slot = (ast_id(def) == TK_TYPE) ? ANON_SLOT_ALIAS :
        ANON_SLOT_PROVIDES;
      return;

    case 4:
    {
      if(c2 == NULL)
        break;

      ast_t* member = c2;
      size_t depth = 2;

      if(ast_id(member) == TK_METHODGROUP)
      {
        member = c3;
        depth = 3;
      }

      if((member != NULL) && program_is_method(member))
      {
        key->name = program_member_name(member);
        key->method = member;

        if(!param_default_slot(def, point, member, depth, key))
          key->slot = ANON_SLOT_METHOD;

        return;
      }

      switch(ast_id(c2))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
          key->slot = ANON_SLOT_FIELD;
          key->name = ast_name(ast_child(c2));
          return;

        default: {}
      }
      break;
    }

    default: {}
  }

  key->slot = ANON_SLOT_OTHER;
  key->name = NULL;
  key->index = pos;
}


// Fills in `key` for a point below the FFI declaration `decl`.
static void ffi_slot(ast_t* decl, ast_t* point, anon_key_t* key)
{
  ast_t* c1 = path_below(decl, point, 1);
  ast_t* c2 = path_below(decl, point, 2);
  key->enclosing = ast_nearest(decl, TK_MODULE);
  key->name = ast_name(ast_child(decl));

  if(c1 == ast_childidx(decl, 1))
  {
    key->slot = ANON_SLOT_FFI_RESULT;
    return;
  }

  if((c1 == ast_childidx(decl, 2)) && (c2 != NULL))
  {
    key->slot = ANON_SLOT_FFI_PARAM;
    key->index = ast_index(c2);
    return;
  }

  key->slot = ANON_SLOT_OTHER;
  key->name = NULL;
  key->index = ast_index(c1);
}


void program_record_anon(ast_t* def, ast_t* point)
{
  anon_key_t key;
  memset(&key, 0, sizeof(anon_key_t));

  ast_t* node = ast_parent(point);

  while(node != NULL)
  {
    if(is_named_definition(node))
    {
      entity_slot(node, point, &key);
      break;
    }

    if(ast_id(node) == TK_FFIDECL)
    {
      ffi_slot(node, point, &key);
      break;
    }

    node = ast_parent(node);
  }

  pony_assert(node != NULL);

  program_t* p = program_of(def);
  size_t i = HASHMAP_UNKNOWN;
  anon_key_t* count = anon_counts_get(&p->anon_counts, &key, &i);

  if(count == NULL)
  {
    count = POOL_ALLOC(anon_key_t);
    *count = key;
    count->ordinal = 0;
    anon_counts_putindex(&p->anon_counts, count, i);
  }

  key.ordinal = count->ordinal++;

  anon_entry_t probe;
  probe.def = def;
  i = HASHMAP_UNKNOWN;
  anon_entry_t* e = anon_map_get(&p->anon_keys, &probe, &i);

  if(e == NULL)
  {
    e = POOL_ALLOC(anon_entry_t);
    e->def = def;
    e->literal_ifdef = NULL;
    anon_map_putindex(&p->anon_keys, e, i);
  }

  e->name = ast_name(ast_child(def));
  e->key = key;
  ast_free_unattached(e->literal_ifdef);
  e->literal_ifdef = NULL;
}


static anon_entry_t* find_anon_entry(ast_t* def)
{
  ast_t* program = ast_nearest(def, TK_PROGRAM);

  if(program == NULL)
    return NULL;

  program_t* p = (program_t*)ast_data(program);
  anon_entry_t probe;
  probe.def = def;
  size_t i = HASHMAP_UNKNOWN;
  anon_entry_t* e = anon_map_get(&p->anon_keys, &probe, &i);

  if((e == NULL) || (e->name != ast_name(ast_child(def))))
    return NULL;

  return e;
}


const anon_key_t* program_anon_key(ast_t* def)
{
  anon_entry_t* e = find_anon_entry(def);
  return (e != NULL) ? &e->key : NULL;
}


void program_set_literal_ifdef(ast_t* def, ast_t* cond, ast_t* value_cond)
{
  anon_entry_t* e = find_anon_entry(def);
  pony_assert((e != NULL) && (e->literal_ifdef == NULL));

  e->literal_ifdef = ast_from(cond, TK_SEQ);
  ast_scope(e->literal_ifdef);
  ast_append(e->literal_ifdef, cond);
  ast_append(e->literal_ifdef,
    (value_cond != NULL) ? value_cond : ast_from(cond, TK_NONE));
}


ast_t* program_literal_ifdef(ast_t* def)
{
  anon_entry_t* e = find_anon_entry(def);
  return (e != NULL) ? e->literal_ifdef : NULL;
}


static ast_t* typeparam_program(ast_t* tp)
{
  if(tp == NULL)
    return NULL;

  ast_t* program = ast_nearest(tp, TK_PROGRAM);

  if(program != NULL)
    return program;

  if((ast_data(tp) == tp) && (ast_parent(tp) == NULL))
  {
    program = ast_scope_parent(tp);

    if((program != NULL) && (ast_id(program) == TK_PROGRAM))
      return program;
  }

  return NULL;
}


bool program_get_typeparam_canon(ast_t* tp, uint8_t* out_capset)
{
  ast_t* program = typeparam_program(tp);

  if(program == NULL)
    return false;

  program_t* p = (program_t*)ast_data(program);
  typeparam_canon_entry_t key;
  key.tp = tp;
  key.capset = 0;
  size_t i = HASHMAP_UNKNOWN;
  typeparam_canon_entry_t* e = typeparam_canon_map_get(&p->typeparam_canon,
    &key, &i);

  if(e == NULL)
    return false;

  if(out_capset != NULL)
    *out_capset = e->capset;

  return true;
}


capset_status_t program_typeparam_canon_status(ast_t* tp)
{
  ast_t* program = typeparam_program(tp);

  if(program == NULL)
    return capset_status_decided();

  program_t* p = (program_t*)ast_data(program);
  typeparam_canon_entry_t key;
  key.tp = tp;
  size_t i = HASHMAP_UNKNOWN;
  typeparam_canon_entry_t* e = typeparam_canon_map_get(&p->typeparam_canon,
    &key, &i);

  return (e != NULL) ? e->status : capset_status_decided();
}


void program_set_typeparam_canon(ast_t* tp, uint8_t capset,
  capset_status_t status)
{
  ast_t* program = typeparam_program(tp);

  if(program == NULL)
    return;

  program_t* p = (program_t*)ast_data(program);
  typeparam_canon_entry_t key;
  key.tp = tp;
  key.capset = capset;
  size_t i = HASHMAP_UNKNOWN;
  typeparam_canon_entry_t* e = typeparam_canon_map_get(&p->typeparam_canon,
    &key, &i);

  if(e != NULL)
  {
    if((e->capset != capset) ||
      (e->status.sat_undecided != status.sat_undecided) ||
      (e->status.maybe_only != status.maybe_only) ||
      (e->status.open != status.open))
    {
      e->capset = capset;
      e->status = status;
      p->cap_canon_gen++;
    }

    return;
  }

  e = POOL_ALLOC(typeparam_canon_entry_t);
  e->tp = tp;
  e->capset = capset;
  e->status = status;
  typeparam_canon_map_putindex(&p->typeparam_canon, e, i);
  p->cap_canon_gen++;
}


// An answer in `memo` is the number that was recorded plus one.
static bool memo_answer(alias_memo_t* memo, ast_t* type, unsigned* answer)
{
  const void* found;

  if(!alias_memo_get(memo, type, &found))
    return false;

  *answer = (unsigned)((uintptr_t)found - 1);
  return true;
}


static void set_memo_answer(program_t* p, alias_memo_t** memo, ast_t* type,
  unsigned answer)
{
  if(p->recording_alias_answers)
    alias_memo_add(memo, type, (const void*)((uintptr_t)answer + 1));
}


bool program_tuples_decided(ast_t* ref)
{
  unsigned answer;
  program_t* p = program_of((ast_t*)ast_data(ref));
  return memo_answer(p->decided_tuples, ref, &answer);
}


void program_set_tuples_decided(ast_t* ref)
{
  program_t* p = program_of((ast_t*)ast_data(ref));
  set_memo_answer(p, &p->decided_tuples, ref, 1);
}


bool program_constraint_answer(ast_t* constraint, unsigned* answer)
{
  ast_t* program = ast_nearest(constraint, TK_PROGRAM);
  return (program != NULL) && memo_answer(
    ((program_t*)ast_data(program))->constraint_answers, constraint, answer);
}


void program_set_constraint_answer(ast_t* constraint, unsigned answer)
{
  ast_t* program = ast_nearest(constraint, TK_PROGRAM);

  if(program == NULL)
    return;

  program_t* p = (program_t*)ast_data(program);
  set_memo_answer(p, &p->constraint_answers, constraint, answer);
}


bool program_alias_parts(ast_t* ref, unsigned* parts)
{
  return memo_answer(program_of((ast_t*)ast_data(ref))->alias_parts, ref,
    parts);
}


void program_set_alias_parts(ast_t* ref, unsigned parts)
{
  program_t* p = program_of((ast_t*)ast_data(ref));

  // Until the names in all aliases are resolved, a part can be missing.
  if(p->aliases_resolved)
    set_memo_answer(p, &p->alias_parts, ref, parts);
}


void program_clear_typeparam_canon(ast_t* tp)
{
  ast_t* program = typeparam_program(tp);

  if(program == NULL)
    return;

  program_t* p = (program_t*)ast_data(program);
  typeparam_canon_entry_t key;
  key.tp = tp;
  key.capset = 0;
  typeparam_canon_entry_t* prev =
    typeparam_canon_map_remove(&p->typeparam_canon, &key);

  if(prev != NULL)
  {
    typeparam_canon_free(prev);
    p->cap_canon_gen++;
  }
}


uint64_t program_cap_canon_gen(ast_t* anchor)
{
  ast_t* program = typeparam_program(anchor);

  if(program == NULL)
    return 0;

  program_t* p = (program_t*)ast_data(program);
  return p->cap_canon_gen;
}


void program_push_suppress_cap_canon(ast_t* anchor)
{
  ast_t* program = typeparam_program(anchor);

  if(program == NULL)
    return;

  program_t* p = (program_t*)ast_data(program);
  p->cap_canon_suppress_depth++;
}


void program_pop_suppress_cap_canon(ast_t* anchor)
{
  ast_t* program = typeparam_program(anchor);

  if(program == NULL)
    return;

  program_t* p = (program_t*)ast_data(program);
  pony_assert(p->cap_canon_suppress_depth > 0);
  p->cap_canon_suppress_depth--;
}


bool program_is_cap_canon_suppressed(ast_t* anchor)
{
  ast_t* program = typeparam_program(anchor);

  if(program == NULL)
    return false;

  program_t* p = (program_t*)ast_data(program);
  return p->cap_canon_suppress_depth > 0;
}


ast_t* program_effective_decl(ast_t* anchor, ast_t* method)
{
  if((anchor == NULL) || (method == NULL))
    return NULL;

  program_t* p = program_of(anchor);
  ast_ptr_pair_t key;
  key.key = method;
  key.val = NULL;
  size_t i = HASHMAP_UNKNOWN;
  ast_ptr_pair_t* e = ast_ptr_map_get(&p->effective_decls, &key, &i);
  return (e == NULL) ? NULL : e->val;
}


void program_set_effective_decl(ast_t* anchor, ast_t* method, ast_t* decl)
{
  if((anchor == NULL) || (method == NULL) || (decl == NULL))
    return;

  program_t* p = program_of(anchor);
  ast_ptr_pair_t key;
  key.key = method;
  key.val = decl;
  size_t i = HASHMAP_UNKNOWN;
  ast_ptr_pair_t* e = ast_ptr_map_get(&p->effective_decls, &key, &i);

  if(e != NULL)
  {
    e->val = decl;
    return;
  }

  e = POOL_ALLOC(ast_ptr_pair_t);
  e->key = method;
  e->val = decl;
  ast_ptr_map_putindex(&p->effective_decls, e, i);
}
