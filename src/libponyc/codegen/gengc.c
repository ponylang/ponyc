#include "gengc.h"
#include "ponyassert.h"
#include "gencall.h"
#include "genexpr.h"
#include "gentrace.h"
#include "gentype.h"
#include "genfun.h"
#include "genopt.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/mem/pool.h"
#include "../../common/lto_attributes.h"
#include "../../common/lto_metadata.h"
#include "../../common/runtime_names.h"
#include <string.h>
#include "../expr/control.h"
#include "../type/cap.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../pass/expr.h"
#include "../pkg/ifdef.h"

bool gengc_contains_pointer(LLVMTypeRef type)
{
  if(LLVMGetTypeKind(type) == LLVMPointerTypeKind)
    return true;
  if(LLVMGetTypeKind(type) == LLVMStructTypeKind)
  {
    for(unsigned i = 0; i < LLVMCountStructElementTypes(type); i++)
    {
      if(gengc_contains_pointer(LLVMStructGetTypeAtIndex(type, i)))
        return true;
    }
  }
  return false;
}

void gengc_native_store(compile_t* c, LLVMTypeRef type, LLVMValueRef dest)
{
  if(gengc_contains_pointer(type))
    gencall_runtime(c, PONY_GC_NATIVE_STORE_NAME, &dest, 1, "");
}

bool gengc_noncapturing_ffi(compile_t* c, const char* name)
{
  static const char* const names[] = {
    "memcmp", "pony_actor_stats", "pony_scheduler_stats",
    "pony_ctx", "pony_os_errno", "pony_os_fstat", "pony_os_lseek",
    "pony_os_stat",
    "pony_os_stdin_setup", "pony_os_stdout_setup", "pony_triggergc",
    "ponyint_cpu_tick", "ponyint_hash_block",
    "ponyint_hash_block64", "ponyint_o_cloexec", "ponyint_o_rdonly"
  };
  if(strcmp(name, "open") == 0 || strcmp(name, "read") == 0 ||
    strcmp(name, "close") == 0 || strcmp(name, "ponyint_clock_gettime") == 0)
    return !target_is_windows(c->opt->triple);
  if(strcmp(name, "_open") == 0 || strcmp(name, "_read") == 0 ||
    strcmp(name, "_close") == 0)
    return target_is_windows(c->opt->triple);
  for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
  {
    if(strcmp(name, names[i]) == 0)
      return true;
  }
  return false;
}

static bool borrowed_ffi_argument(compile_t* c, ast_t* expr)
{
  ast_t* seq = ast_parent(expr);
  if(seq == NULL || ast_id(seq) != TK_SEQ || ast_childlast(seq) != expr)
    return false;
  ast_t* args = ast_parent(seq);
  if(args == NULL || ast_id(args) != TK_POSITIONALARGS)
    return false;
  ast_t* ffi = ast_parent(args);
  return ast_id(ffi) == TK_FFICALL &&
    gengc_noncapturing_ffi(c, ast_name(ast_child(ffi)) + 1);
}

bool gengc_borrowed_address(compile_t* c, ast_t* expr)
{
  ast_t* ref = ast_child(expr);
  return ast_id(ref) == TK_VARREF && borrowed_ffi_argument(c, expr) &&
    is_machine_word(ast_type(ref));
}

static bool borrowed_pointer(compile_t* c, ast_t* expr)
{
  if(borrowed_ffi_argument(c, expr))
    return true;

  ast_t* use = ast_parent(expr);
  if(ast_id(use) == TK_FUNREF && ast_child(use) == expr)
  {
    const char* method = ast_name(ast_childidx(use, 1));
    return strcmp(method, "is_null") == 0 &&
      (is_pointer(ast_type(expr)) || is_nullable_pointer(ast_type(expr)));
  }
  if(ast_id(use) != TK_SEQ || ast_childlast(use) != expr)
    return false;
  ast_t* args = ast_parent(use);
  if(ast_id(args) != TK_POSITIONALARGS || ast_id(ast_parent(args)) != TK_CALL)
    return false;
  ast_t* ctor = ast_child(ast_parent(args));
  if(ast_id(ctor) != TK_NEWREF)
    return false;
  ast_t* receiver = ast_type(ast_child(ctor));
  if(receiver == NULL || ast_id(receiver) != TK_NOMINAL)
    return false;
  AST_GET_CHILDREN(receiver, pkg, id);
  return ast_name(pkg) == c->str_builtin && ast_name(id) == c->str_String &&
    strcmp(ast_name(ast_childidx(ctor, 1)), "copy_cstring") == 0;
}

static bool local_only_borrowed(compile_t* c, const char* name, ast_t* decl);

static bool borrowed_result(compile_t* c, ast_t* expr)
{
  if(borrowed_pointer(c, expr))
    return true;
  ast_t* parent = ast_parent(expr);
  if(ast_id(parent) != TK_ASSIGN || ast_childidx(parent, 1) != expr)
    return false;
  ast_t* left = ast_child(parent);
  return ast_id(left) == TK_LET &&
    local_only_borrowed(c, ast_name(ast_child(left)), left);
}

void gengc_pointer_result(compile_t* c, ast_t* expr, LLVMValueRef value)
{
  if(value == NULL || value == GEN_NOVALUE ||
    value == GEN_NOTNEEDED || LLVMTypeOf(value) != c->ptr ||
    c->frame->reify == NULL)
    return;
  // This method returns right after a tail call and keeps no copy of the
  // pointer. Its caller gets the pointer from a call, and marks the actor then
  // if it has to.
  if(c->frame->function->gc_tail_result == value)
    return;
  ast_t* receiver = c->frame->reify->thistype;
  if(ast_id(receiver) == TK_NOMINAL)
  {
    AST_GET_CHILDREN(receiver, pkg, id);
    if(ast_name(pkg) == c->str_builtin &&
      (ast_name(id) == c->str_Array || ast_name(id) == c->str_String ||
      ast_name(id) == c->str_Pointer))
      return;
  }
  ast_t* type = ast_type(expr);
  bool raw;
  if(ast_id(type) == TK_NOMINAL)
  {
    raw = is_pointer(type) || is_nullable_pointer(type);
  } else {
    ast_t* reified = deferred_reify(c->frame->reify, type, c->opt);
    raw = is_pointer(reified) || is_nullable_pointer(reified);
    ast_free_unattached(reified);
  }
  if(raw && !LLVMIsNull(value) && !borrowed_result(c, expr))
    gencall_runtime(c, "ponyint_gc_native_alias", NULL, 0, "");
}

// The first child of ast from child on that has generated code. The condition of
// a repeat has none if it can't be reached, so nothing in it counts for the
// roots or the polls.
static ast_t* generated_child(ast_t* ast, ast_t* child)
{
  if((child != NULL) && repeat_in_unreached_cond(ast, child))
    return ast_sibling(child);

  return child;
}

static bool contains_local_in_scope(compile_t* c, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_LET:
    case TK_VAR:
    case TK_MATCH_CAPTURE:
      return c == NULL ||
        codegen_getlocal(c, ast_name(ast_child(ast)), ast) != NULL;
    default: {}
  }
  for(ast_t* child = ast_child(ast); child != NULL;
    child = generated_child(ast, ast_sibling(child)))
  {
    if(contains_local_in_scope(c, child))
      return true;
  }
  return false;
}

static bool contains_local(ast_t* ast)
{
  return contains_local_in_scope(NULL, ast);
}

typedef struct gc_use_t
{
  const char* name;
  ast_t* decl;
  size_t last_mention;
  size_t first_consume;
  bool may_escape;
} gc_use_t;

typedef struct gc_statement_t
{
  ast_t* ast;
  size_t index;
  struct gc_statement_t* previous_declaration;
} gc_statement_t;

typedef struct gc_liveness_t
{
  hashmap_t uses;
  hashmap_t statements;
  // The body has an `addressof` of a local variable.
  bool takes_local_address;
} gc_liveness_t;

typedef struct root_site_t
{
  gc_liveness_t* liveness;
  size_t statement;
} root_site_t;

static size_t use_hash(const char* name, ast_t* decl)
{
  return ponyint_hash_ptr(name) ^ ponyint_hash_ptr(decl);
}

static bool same_use(void* a, void* b)
{
  const gc_use_t* ua = (const gc_use_t*)a;
  const gc_use_t* ub = (const gc_use_t*)b;
  return (ua->name == ub->name) && (ua->decl == ub->decl);
}

static void free_use(void* p)
{
  POOL_FREE(gc_use_t, p);
}

static bool same_statement(void* a, void* b)
{
  return ((gc_statement_t*)a)->ast == ((gc_statement_t*)b)->ast;
}

static void free_statement(void* p)
{
  POOL_FREE(gc_statement_t, p);
}

void gengc_free_liveness(gc_liveness_t* liveness)
{
  if(liveness != NULL)
  {
    ponyint_hashmap_destroy(&liveness->uses, free_use);
    ponyint_hashmap_destroy(&liveness->statements, free_statement);
    POOL_FREE(gc_liveness_t, liveness);
  }
}

static gc_statement_t* get_statement(gc_liveness_t* liveness, ast_t* ast)
{
  gc_statement_t key = {ast, 0, NULL};
  size_t index = HASHMAP_UNKNOWN;
  return (gc_statement_t*)ponyint_hashmap_get(&liveness->statements, &key,
    ponyint_hash_ptr(ast), same_statement, &index);
}

static gc_statement_t* index_statement(root_site_t site, ast_t* ast,
  gc_statement_t* previous_declaration)
{
  gc_statement_t* stmt = POOL_ALLOC(gc_statement_t);
  stmt->ast = ast;
  stmt->index = site.statement;
  stmt->previous_declaration = previous_declaration;
  ponyint_hashmap_put(&site.liveness->statements, stmt, ponyint_hash_ptr(ast),
    same_statement);
  return stmt;
}

static bool record_uses(compile_t* c, root_site_t site, ast_t* ast)
{
  const char* name = NULL;
  ast_t* decl = NULL;
  bool consume = ast_id(ast) == TK_CONSUME;
  ast_t* ref = consume ? ast_childidx(ast, 1) : ast;
  switch(ast_id(ref))
  {
    case TK_THIS:
      name = c->str_this;
      break;
    case TK_PARAMREF:
      name = ast_name(ast_child(ref));
      break;
    case TK_LETREF:
    case TK_VARREF:
      name = ast_name(ast_child(ref));
      decl = (ast_t*)ast_data(ref);
      break;
    case TK_LET:
    case TK_VAR:
    case TK_MATCH_CAPTURE:
      if(!consume)
      {
        name = ast_name(ast_child(ref));
        decl = ref;
      }
      break;
    case TK_ADDRESS:
      if(ast_id(ast_child(ref)) == TK_VARREF)
        site.liveness->takes_local_address = true;
      break;
    default: {}
  }
  if(name != NULL)
  {
    gc_use_t key = {name, decl, site.statement, SIZE_MAX, false};
    size_t index = HASHMAP_UNKNOWN;
    size_t hash = use_hash(name, decl);
    gc_use_t* use = (gc_use_t*)ponyint_hashmap_get(&site.liveness->uses, &key,
      hash, same_use, &index);
    if(use == NULL)
    {
      use = POOL_ALLOC(gc_use_t);
      *use = key;
      ponyint_hashmap_putindex(&site.liveness->uses, use, hash, same_use,
        index);
    }
    use->last_mention = site.statement;
    if(ast_id(ast) == TK_LETREF && !borrowed_pointer(c, ast))
      use->may_escape = true;
    if(consume && use->first_consume == SIZE_MAX)
      use->first_consume = site.statement;
  }
  bool declares_local = ast_id(ast) == TK_LET || ast_id(ast) == TK_VAR ||
    ast_id(ast) == TK_MATCH_CAPTURE;
  ast_t* first = ast_child(ast);
  bool sequence = ast_id(ast) == TK_SEQ && first != NULL &&
    ast_sibling(first) != NULL;
  gc_statement_t* previous = NULL;
  for(ast_t* child = first; child != NULL;
    child = generated_child(ast, ast_sibling(child)))
  {
    bool declares = record_uses(c, site, child);
    if(sequence)
    {
      gc_statement_t* stmt = index_statement(site, child, previous);
      if(declares)
        previous = stmt;
    }
    declares_local |= declares;
  }
  return declares_local;
}

// A nested loop can revisit an earlier use in the same top-level statement.
static gc_liveness_t* method_liveness(compile_t* c, compile_frame_t* f)
{
  if(f->gc_liveness == NULL)
  {
    gc_liveness_t* live = POOL_ALLOC(gc_liveness_t);
    f->gc_liveness = live;
    ponyint_hashmap_init(&live->uses, 0);
    ponyint_hashmap_init(&live->statements, 0);
    live->takes_local_address = false;
    root_site_t pos = {live, 0};
    gc_statement_t* previous = NULL;
    ast_t* body = ast_childidx(f->reify->ast, 7);
    for(ast_t* s = ast_child(body); s != NULL; s = ast_sibling(s))
    {
      gc_statement_t* stmt = index_statement(pos, s, previous);
      if(record_uses(c, pos, s))
        previous = stmt;
      pos.statement++;
    }
  }
  return f->gc_liveness;
}

static gc_use_t* get_use(gc_liveness_t* live, const char* name, ast_t* decl)
{
  gc_use_t key = {name, decl, 0, 0, false};
  size_t index = HASHMAP_UNKNOWN;
  return (gc_use_t*)ponyint_hashmap_get(&live->uses, &key,
    use_hash(name, decl), same_use, &index);
}

static bool local_only_borrowed(compile_t* c, const char* name, ast_t* decl)
{
  gc_use_t* use = get_use(method_liveness(c, c->frame->function), name, decl);
  return use == NULL || !use->may_escape;
}

typedef struct stack_root_t
{
  LLVMValueRef slot;
  ast_t* type;
  struct stack_root_t* next;
} stack_root_t;

static void free_roots(stack_root_t* roots)
{
  while(roots != NULL)
  {
    stack_root_t* next = roots->next;
    ast_free_unattached(roots->type);
    POOL_FREE(stack_root_t, roots);
    roots = next;
  }
}

static bool traceable_slot(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool traceable = traceable_slot(unfolded);
      ast_free_unattached(unfolded);
      return traceable;
    }
    case TK_NOMINAL:
      return !is_pointer(type) && !is_nullable_pointer(type) &&
        ast_id((ast_t*)ast_data(type)) != TK_STRUCT;
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* t = ast_child(type); t != NULL; t = ast_sibling(t))
      {
        if(!traceable_slot(t))
          return false;
      }
      return true;
    default:
      return false;
  }
}

typedef enum
{
  ROOT_NOT_NEEDED,
  ROOT_NEEDED,
  ROOT_UNTRACEABLE
} root_need_t;

// Whether a value of this type must be a root when a poll can collect.
static root_need_t root_need(compile_t* c, ast_t* type)
{
  if(!traceable_slot(type))
    return ROOT_UNTRACEABLE;
  bool actor = ast_id(type) == TK_NOMINAL &&
    ast_id((ast_t*)ast_data(type)) == TK_ACTOR;
  if(actor || !gentrace_needed(c, type))
    return ROOT_NOT_NEEDED;
  return ROOT_NEEDED;
}

// A stack slot in the entry block of the function being generated.
static LLVMValueRef entry_alloca(compile_t* c, LLVMTypeRef type,
  const char* name)
{
  LLVMBasicBlockRef block = LLVMGetInsertBlock(c->builder);
  LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);
  LLVMPositionBuilderBefore(c->builder,
    LLVMGetFirstInstruction(LLVMGetEntryBasicBlock(codegen_fun(c))));
  LLVMSetCurrentDebugLocation2(c->builder, NULL);
  LLVMValueRef slot = LLVMBuildAlloca(c->builder, type, name);
  LLVMPositionBuilderAtEnd(c->builder, block);
  LLVMSetCurrentDebugLocation2(c->builder, location);
  return slot;
}

static bool add_root(compile_t* c, root_site_t position, const char* name,
  ast_t* decl, ast_t* type, stack_root_t** roots)
{
  root_need_t need = root_need(c, type);
  bool eligible = need != ROOT_UNTRACEABLE;
  if(need == ROOT_NEEDED)
  {
    gc_use_t* use = get_use(position.liveness, name, decl);
    LLVMValueRef slot = codegen_getlocal(c, name, decl);
    eligible = slot != NULL &&
      (use == NULL || use->first_consume > position.statement);
    if(eligible && use != NULL && use->last_mention >= position.statement)
    {
      stack_root_t* r = POOL_ALLOC(stack_root_t);
      r->slot = slot;
      r->type = type;
      r->next = *roots;
      *roots = r;
      return true;
    }
  }
  ast_free_unattached(type);
  return eligible;
}

static bool add_decl(compile_t* c, root_site_t position, ast_t* decl,
  stack_root_t** roots)
{
  ast_t* id = ast_child(decl);
  bool param = ast_id(decl) == TK_PARAM;
  ast_t* type = param ? ast_childidx(decl, 1) : ast_type(id);
  return add_root(c, position, ast_name(id), param ? NULL : decl,
    deferred_reify(c->frame->reify, type, c->opt), roots);
}

static bool previous_roots(compile_t* c, root_site_t position, ast_t* seq,
  ast_t* site, stack_root_t** roots)
{
  if(ast_child(seq) == site)
    return true;
  gc_statement_t* current = get_statement(position.liveness, site);
  pony_assert(current != NULL);
  for(gc_statement_t* prior = current->previous_declaration; prior != NULL;
    prior = prior->previous_declaration)
  {
    ast_t* stmt = prior->ast;
    if(ast_id(stmt) == TK_ASSIGN)
    {
      AST_GET_CHILDREN(stmt, left, right);
      if(ast_id(left) == TK_LET || ast_id(left) == TK_VAR)
      {
        if(contains_local_in_scope(c, right) ||
          !add_decl(c, position, left, roots))
          return false;
        continue;
      }
    }
    if(contains_local_in_scope(c, stmt))
      return false;
  }
  return true;
}

static bool pattern_roots(compile_t* c, root_site_t position, ast_t* pattern,
  stack_root_t** roots)
{
  if(ast_id(pattern) == TK_MATCH_CAPTURE)
    return add_decl(c, position, pattern, roots);

  if(ast_id(pattern) != TK_TUPLE && ast_id(pattern) != TK_SEQ)
    return !contains_local(pattern);

  for(ast_t* p = ast_child(pattern); p != NULL; p = ast_sibling(p))
  {
    if(!pattern_roots(c, position, p, roots))
      return false;
  }
  return true;
}

static bool collect_roots(compile_t* c, ast_t* site, bool loop_poll,
  stack_root_t** roots)
{
  compile_frame_t* f = c->frame->function;
  if(!f->gc_may_collect)
    return false;
  ast_t* method = f->reify->ast;
  ast_t* body = ast_childidx(method, 7);
  ast_t* through = site;
  while(through != NULL && ast_parent(through) != body)
    through = ast_parent(through);
  if(through == NULL)
    return false;
  if(ast_has_annotation(method, "noalloc", c->opt->strtab))
    return false;
  if(loop_poll && ast_id(site) == TK_WHILE && contains_local(ast_child(site)))
    return false;

  gc_liveness_t* live = method_liveness(c, f);
  root_site_t position = {live, get_statement(live, through)->index};
  if(f->gc_receiver != NULL &&
    !add_root(c, position, c->str_this, NULL, ast_dup(f->gc_receiver),
      roots))
    return false;
  ast_t* params = ast_childidx(method, 3);
  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    if(!add_decl(c, position, param, roots))
      return false;
  }

  while(true)
  {
    ast_t* seq = ast_parent(site);
    if(seq == NULL)
      return false;
    if((ast_id(seq) == TK_ASSIGN || ast_id(seq) == TK_RECOVER) &&
      site == ast_childidx(seq, 1))
    {
      site = seq;
      continue;
    }
    if(ast_id(seq) == TK_MATCH && site == ast_child(seq))
    {
      site = seq;
      continue;
    }
    if(ast_id(seq) != TK_SEQ || !previous_roots(c, position, seq, site, roots))
      return false;
    if(seq == body)
      return true;
    site = ast_parent(seq);
    switch(ast_id(site))
    {
      case TK_SEQ:
        site = seq;
        continue;
      case TK_POSITIONALARGS:
      {
        gc_argument_t* arg = c->gc_arguments;
        while(arg != NULL && arg->expression != seq)
          arg = arg->previous;
        if(arg == NULL)
          return false;
        site = ast_parent(site);
        break;
      }
      case TK_IF:
      case TK_WHILE:
        if(seq == ast_child(site) || contains_local(ast_child(site)))
          return false;
        break;
      case TK_TRY:
      case TK_TRY_NO_CHECK:
        if(seq == ast_childidx(site, 2))
          return false;
        break;
      case TK_RECOVER:
      case TK_RETURN:
        break;
      case TK_CASE:
      {
        AST_GET_CHILDREN(site, pattern, guard, arm);
        if(seq != arm || contains_local(guard) ||
          !pattern_roots(c, position, pattern, roots))
          return false;
        site = ast_parent(ast_parent(site));
        if(contains_local(ast_child(site)))
          return false;
        break;
      }
      case TK_MATCH:
        if(seq != ast_child(site) && (seq != ast_childidx(site, 2) ||
          contains_local(ast_child(site))))
          return false;
        break;
      case TK_REPEAT:
        if(seq != ast_child(site))
          return false;
        break;
      default:
        return false;
    }
  }
}

// A generated root is borrowed until the synchronous collection or nested
// call returns. Keep this use distinct from program uses during stack
// promotion. OptimizeGcCalls removes the identity afterwards.
static LLVMValueRef borrow_root(compile_t* c, LLVMValueRef value)
{
  if(!c->opt->release || LLVMTypeOf(value) != c->ptr)
    return value;

  LLVMTypeRef fn = LLVMFunctionType(c->ptr, &c->ptr, 1, false);
  LLVMValueRef identity = LLVMGetInlineAsm(fn, "", 0, "=r,0", 4,
    true, false, LLVMInlineAsmDialectATT, false);
  LLVMValueRef borrow = LLVMBuildCall2(c->builder, fn, identity, &value, 1,
    "gc_root");
  LLVMSetMetadataStr(borrow, PONY_MD_GC_BORROW,
    LLVMMDNodeInContext(c->context, NULL, 0));
  return borrow;
}

static void trace_value(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);
  compile_type_t* ct = (compile_type_t*)t->c_type;
  value = gen_assign_cast(c, ct->use_type, value, type);
  gentrace(c, ctx, value, type);
}

typedef enum
{
  GC_HELPER_TRACE_FRAME,
  GC_HELPER_FINISH_ROOTS
} gc_helper_kind_t;

typedef struct gc_helper_root_t
{
  LLVMTypeRef slot_type;
  LLVMTypeRef use_type;
  ast_t* type;
} gc_helper_root_t;

struct gc_helper_t
{
  compile_t* c;
  LLVMModuleRef module;
  gc_helper_kind_t kind;
  size_t count;
  gc_helper_root_t* roots;
  LLVMValueRef fun;
};

static size_t gc_helper_hash(gc_helper_t* h)
{
  size_t hash = ponyint_hash_ptr(h->module);
  hash = (hash * 31) + (size_t)h->kind;
  hash = (hash * 31) + h->count;

  for(size_t i = 0; i < h->count; i++)
  {
    hash = (hash * 31) + ponyint_hash_ptr(h->roots[i].slot_type);
    hash = (hash * 31) + ponyint_hash_ptr(h->roots[i].use_type);
    hash = (hash * 31) + gentrace_type_hash(h->c, h->roots[i].type);
  }

  return hash;
}

static bool gc_helper_cmp(gc_helper_t* a, gc_helper_t* b)
{
  if((a->module != b->module) || (a->kind != b->kind) || (a->count != b->count))
    return false;

  for(size_t i = 0; i < a->count; i++)
  {
    if((a->roots[i].slot_type != b->roots[i].slot_type) ||
      (a->roots[i].use_type != b->roots[i].use_type) ||
      !gentrace_type_same(a->c, a->roots[i].type, b->roots[i].type))
      return false;
  }

  return true;
}

static void gc_helper_free(gc_helper_t* h)
{
  for(size_t i = 0; i < h->count; i++)
    ast_free_unattached(h->roots[i].type);

  ponyint_pool_free_size(h->count * sizeof(gc_helper_root_t), h->roots);
  POOL_FREE(gc_helper_t, h);
}

DEFINE_HASHMAP(gc_helpers, gc_helpers_t, gc_helper_t, gc_helper_hash,
  gc_helper_cmp, gc_helper_free);

#define GC_HELPER_STACK_ROOTS 16

static gc_helper_root_t* fill_gc_helper_roots(compile_t* c, stack_root_t* roots,
  size_t count, gc_helper_root_t* stack_buf)
{
  pony_assert(count > 0);
  gc_helper_root_t* buf = (count <= GC_HELPER_STACK_ROOTS) ? stack_buf :
    (gc_helper_root_t*)ponyint_pool_alloc_size(
      count * sizeof(gc_helper_root_t));
  size_t i = 0;

  for(stack_root_t* r = roots; r != NULL; r = r->next, i++)
  {
    reach_type_t* t = reach_type(c->reach, r->type, c->opt);
    pony_assert(t != NULL);
    compile_type_t* ct = (compile_type_t*)t->c_type;
    buf[i].slot_type = LLVMGetAllocatedType(r->slot);
    buf[i].use_type = ct->use_type;
    buf[i].type = r->type;
  }

  return buf;
}

static void free_gc_helper_lookup_roots(gc_helper_root_t* buf,
  gc_helper_root_t* stack_buf, size_t count)
{
  if(buf != stack_buf)
    ponyint_pool_free_size(count * sizeof(gc_helper_root_t), buf);
}

static LLVMValueRef find_gc_helper(compile_t* c, gc_helper_kind_t kind,
  gc_helper_root_t* lookup_roots, size_t count, size_t* index)
{
  gc_helper_t key = {c, c->module, kind, count, lookup_roots, NULL};
  *index = HASHMAP_UNKNOWN;
  gc_helper_t* entry = gc_helpers_get(&c->gc_helpers, &key, index);
  return (entry != NULL) ? entry->fun : NULL;
}

static void cache_gc_helper(compile_t* c, gc_helper_kind_t kind,
  gc_helper_root_t* lookup_roots, size_t count, size_t index, LLVMValueRef fun)
{
  gc_helper_t* entry = POOL_ALLOC(gc_helper_t);
  entry->c = c;
  entry->module = c->module;
  entry->kind = kind;
  entry->count = count;
  entry->roots = (gc_helper_root_t*)ponyint_pool_alloc_size(
    count * sizeof(gc_helper_root_t));
  entry->fun = fun;

  for(size_t i = 0; i < count; i++)
  {
    entry->roots[i].slot_type = lookup_roots[i].slot_type;
    entry->roots[i].use_type = lookup_roots[i].use_type;
    entry->roots[i].type = ast_dup(lookup_roots[i].type);
  }

  gc_helpers_putindex(&c->gc_helpers, entry, index);
}

static void finish_with_roots(compile_t* c, LLVMValueRef trace_ctx,
  stack_root_t* roots)
{
  if(roots == NULL)
  {
    gencall_runtime(c, "ponyint_gc_finish", &trace_ctx, 1, "");
    return;
  }

  unsigned n = 1;
  for(stack_root_t* r = roots; r != NULL; r = r->next)
    n++;
  size_t root_count = n - 1;
  size_t bytes = n * sizeof(LLVMTypeRef);
  LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(bytes);
  size_t args_size = n * sizeof(LLVMValueRef);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(args_size);
  params[0] = c->ptr;
  args[0] = trace_ctx;
  unsigned i = 1;
  for(stack_root_t* r = roots; r != NULL; r = r->next, i++)
  {
    params[i] = LLVMGetAllocatedType(r->slot);
    args[i] = borrow_root(c,
      LLVMBuildLoad2(c->builder, params[i], r->slot, ""));
  }
  LLVMTypeRef type = LLVMFunctionType(c->void_type, params, n, false);
  gc_helper_root_t stack_roots[GC_HELPER_STACK_ROOTS];
  gc_helper_root_t* lookup_roots = fill_gc_helper_roots(c, roots, root_count,
    stack_roots);
  size_t index = HASHMAP_UNKNOWN;
  LLVMValueRef fun = find_gc_helper(c, GC_HELPER_FINISH_ROOTS, lookup_roots,
    root_count, &index);
  if(fun == NULL)
  {
    fun = LLVMAddFunction(c->module, "gc_finish_roots", type);
    LLVMSetLinkage(fun, LLVMPrivateLinkage);
    LLVMSetUnnamedAddress(fun, LLVMGlobalUnnamedAddr);
    cache_gc_helper(c, GC_HELPER_FINISH_ROOTS, lookup_roots, root_count, index,
      fun);
    // libponylto finds the function by this attribute, not by its name, because
    // LLVM can rename it: it numbers each gc_finish_roots after the first in a
    // module, and ThinLTO renames one that it promotes. An attribute rather
    // than metadata: ThinLTO keeps a function's attributes, but not its
    // metadata, on the declaration it imports into another module.
    LLVMAttributeRef finish = LLVMCreateStringAttribute(c->context,
      PONY_ATTR_GC_FINISH_ROOTS, sizeof(PONY_ATTR_GC_FINISH_ROOTS) - 1, "", 0);
    LLVMAddAttributeAtIndex(fun, LLVMAttributeFunctionIndex, finish);
    LLVM_DECLARE_ATTRIBUTEREF(cold, cold, 0);
    LLVM_DECLARE_ATTRIBUTEREF(noinline_attr, noinline, 0);
    LLVM_DECLARE_ATTRIBUTEREF(scoped, captures, 0);
    LLVMAddAttributeAtIndex(fun, LLVMAttributeFunctionIndex, cold);
    LLVMAddAttributeAtIndex(fun, LLVMAttributeFunctionIndex, noinline_attr);
    LLVMBasicBlockRef caller = LLVMGetInsertBlock(c->builder);
    LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);
    LLVMSetCurrentDebugLocation2(c->builder, NULL);
    codegen_startfun(c, fun, NULL, NULL, NULL, false);
    LLVMValueRef marking = LLVMGetParam(fun, 0);
    i = 1;
    for(stack_root_t* r = roots; r != NULL; r = r->next, i++)
    {
      // The runtime keeps no reference to a root after ponyint_gc_finish
      // returns (the comment above ponyint_gc_finish in
      // src/libponyrt/gc/marklocal.c). If it kept one, captures(none)
      // (`scoped`) would let LLVM reuse the root's stack slot while the
      // runtime still refers to it.
      if(params[i] == c->ptr)
        LLVMAddAttributeAtIndex(fun, i + 1, scoped);
      trace_value(c, marking, LLVMGetParam(fun, i), r->type);
    }
    gencall_runtime(c, "ponyint_gc_finish", &marking, 1, "");
    LLVMBuildRetVoid(c->builder);
    codegen_finishfun(c);
    LLVMPositionBuilderAtEnd(c->builder, caller);
    LLVMSetCurrentDebugLocation2(c->builder, location);
  }
  free_gc_helper_lookup_roots(lookup_roots, stack_roots, root_count);
  LLVMBuildCall2(c->builder, type, fun, args, n, "");
  ponyint_pool_free_size(args_size, args);
  ponyint_pool_free_size(bytes, params);
}

static LLVMValueRef gc_actor(compile_t* c)
{
  compile_frame_t* f = c->frame->function;
  if(f->gc_actor != NULL)
    return f->gc_actor;

  LLVMBasicBlockRef this_block = LLVMGetInsertBlock(c->builder);
  LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);
  LLVMMetadataRef entry_loc = f->di_scope != NULL ?
    LLVMDIBuilderCreateDebugLocation(c->context, 0, 0, f->di_scope, NULL) :
    NULL;

  LLVMValueRef ctx = codegen_ctx(c);
  if(LLVMIsAInstruction(ctx) != NULL)
  {
    LLVMValueRef next = LLVMGetNextInstruction(ctx);
    if(next != NULL)
      LLVMPositionBuilderBefore(c->builder, next);
    else
      LLVMPositionBuilderAtEnd(c->builder, LLVMGetInstructionParent(ctx));
  } else {
    LLVMBasicBlockRef entry_block = LLVMGetEntryBasicBlock(f->fun);
    LLVMValueRef first = LLVMGetFirstInstruction(entry_block);
    if(first != NULL)
      LLVMPositionBuilderBefore(c->builder, first);
    else
      LLVMPositionBuilderAtEnd(c->builder, entry_block);
  }

  // Position first: LLVMPositionBuilderBefore replaces the builder's debug
  // location with the target instruction's location.
  LLVMSetCurrentDebugLocation2(c->builder, entry_loc);
  f->gc_actor = gencall_runtime(c, PONY_GC_ACTOR_NAME, &ctx, 1, "");
  LLVMPositionBuilderAtEnd(c->builder, this_block);
  LLVMSetCurrentDebugLocation2(c->builder, location);
  return f->gc_actor;
}

static void emit_poll(compile_t* c, stack_root_t* roots, bool cache_actor)
{
  compile_frame_t* f = c->frame->function;
  LLVMValueRef ctx = codegen_ctx(c);
  LLVMValueRef actor = cache_actor ? gc_actor(c) :
    gencall_runtime(c, PONY_GC_ACTOR_NAME, &ctx, 1, "");
  LLVMValueRef args[] = {ctx,
    f->gc_parent != NULL ? f->gc_parent : LLVMConstNull(c->ptr), actor};
  LLVMValueRef trace_ctx = gencall_runtime(c, "ponyint_gc_poll", args, 3, "");
  LLVMBasicBlockRef marking = codegen_block(c, "gc_trace");
  LLVMBasicBlockRef resume = codegen_block(c, "gc_resume");
  LLVMBuildCondBr(c->builder, LLVMBuildIsNotNull(c->builder, trace_ctx, ""),
    marking, resume);
  LLVMPositionBuilderAtEnd(c->builder, marking);
  finish_with_roots(c, trace_ctx, roots);
  LLVMBuildBr(c->builder, resume);
  LLVMPositionBuilderAtEnd(c->builder, resume);
}

static bool poll(compile_t* c, ast_t* statement, bool loop_poll)
{
  stack_root_t* roots = NULL;
  bool eligible = collect_roots(c, statement, loop_poll, &roots);
  if(eligible)
    emit_poll(c, roots, true);
  free_roots(roots);
  return eligible;
}

bool gengc_poll(compile_t* c, ast_t* loop)
{
  return poll(c, loop, true);
}

// True if ast reads the local that result declares. result can be NULL.
static bool reads_result(ast_t* ast, ast_t* result)
{
  while((ast_id(ast) == TK_SEQ) && (ast_childcount(ast) == 1))
    ast = ast_child(ast);

  if(ast_id(ast) == TK_CONSUME)
    ast = ast_childidx(ast, 1);

  return ((ast_id(ast) == TK_LETREF) || (ast_id(ast) == TK_VARREF)) &&
    (result != NULL) && ((ast_t*)ast_data(ast) == result);
}

// In place of the name of one parameter: every parameter and local, and `this`.
static const char any_name[] = "*";

// The same, in the body of a method that the current one calls.
static const char any_name_in_callee[] = "**";

static bool reads_any_name(const char* readable)
{
  return (readable == any_name) || (readable == any_name_in_callee);
}

// True if ast reads the parameter or `this` that name names.
static bool reads_name(compile_t* c, ast_t* ast, const char* name)
{
  while((ast_id(ast) == TK_SEQ) && (ast_childcount(ast) == 1))
    ast = ast_child(ast);

  switch(ast_id(ast))
  {
    case TK_THIS:
      return name == c->str_this;

    case TK_PARAMREF:
      return ast_name(ast_child(ast)) == name;

    default:
      return false;
  }
}

// True if call is a call of the current method on `this`, and what name names
// is the same in the called copy.
static bool passes_name(compile_t* c, ast_t* call, const char* name)
{
  AST_GET_CHILDREN(call, postfix, positional);
  ast_t* method = c->frame->function->reify->ast;
  if((ast_id(postfix) != TK_FUNREF) ||
    !reads_name(c, ast_child(postfix), c->str_this) ||
    (ast_name(ast_childidx(postfix, 1)) != ast_name(ast_childidx(method, 1))))
    return false;

  if(name == c->str_this)
    return true;

  ast_t* arg = ast_child(positional);
  for(ast_t* param = ast_child(ast_childidx(method, 3)); param != NULL;
    param = ast_sibling(param))
  {
    if(arg == NULL)
      return false;
    if(ast_name(ast_child(param)) == name)
      return reads_name(c, arg, name);
    arg = ast_sibling(arg);
  }
  return false;
}

// True if the value of ast, if it has one, is what name names. The result of a
// call that passes_name accepts is, if the current method returns nothing else.
static bool value_is_name(compile_t* c, ast_t* ast, const char* name)
{
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    return true;

  switch(ast_id(ast))
  {
    case TK_SEQ:
      return value_is_name(c, ast_childlast(ast), name);

    case TK_IF:
      return value_is_name(c, ast_childidx(ast, 1), name) &&
        value_is_name(c, ast_childidx(ast, 2), name);

    case TK_MATCH:
    {
      AST_GET_CHILDREN(ast, value, cases, else_clause);
      for(ast_t* the_case = ast_child(cases); the_case != NULL;
        the_case = ast_sibling(the_case))
      {
        if(!value_is_name(c, ast_childidx(the_case, 2), name))
          return false;
      }
      return (ast_id(else_clause) == TK_NONE) ||
        value_is_name(c, else_clause, name);
    }

    case TK_CALL:
      return passes_name(c, ast, name);

    default:
      return reads_name(c, ast, name);
  }
}

// True if ast allocates nothing, except to box a value, can't raise an error,
// and reads no receiver, parameter or local variable that the collector has to
// know about, other than the local that result declares. readable, if it isn't
// NULL, is any_name or the name of a parameter or `this`, which ast can read
// too. If it's any_name, ast can also call a small_method. The arguments then
// have to be numbers or other values that the collector doesn't trace, or
// `this`.
static bool needs_no_frame(compile_t* c, ast_t* ast, ast_t* result,
  const char* readable);

static ast_t* only_child(ast_t* ast)
{
  while((ast_id(ast) == TK_SEQ) && (ast_childcount(ast) == 1))
    ast = ast_child(ast);

  return ast;
}

// The method that call runs, if it's the only one that it can run and it is
// written in Pony. Otherwise NULL. Returns the instantiation for the call's
// receiver capability rather than its head instantiation because
// `default_args` are stored per capability.
static reach_method_t* known_method(compile_t* c, ast_t* call)
{
  ast_t* postfix = ast_child(call);
  if(ast_id(postfix) != TK_FUNREF)
    return NULL;

  deferred_reification_t* reify = c->frame->reify;
  reach_method_ref_t ref = reach_method_ref(reify, postfix, c->opt);
  reach_type_t* t = reach_type(c->reach, ref.receiver_type, c->opt);
  reach_method_t* m = (t == NULL) ? NULL : reach_method(t,
    ref.this_cap, ref.name, ref.typeargs, c->opt);
  reach_method_ref_free(&ref);
  return ((m != NULL) && gencall_is_concrete(t) &&
    !reach_method_canonical(m)->intrinsic && (m->fun != NULL)) ? m : NULL;
}

// The method that call runs, if it only computes with values that it gets, and
// its receiver is `this` or isn't an object. Otherwise NULL. LLVM inlines such
// a method.
static reach_method_t* small_method(compile_t* c, ast_t* call)
{
  AST_GET_CHILDREN(call, postfix, positional, named, question);
  if((ast_id(postfix) != TK_FUNREF) || (ast_id(named) != TK_NONE) ||
    (ast_id(question) == TK_QUESTION) ||
    !needs_no_frame(c, ast_child(postfix), NULL, c->str_this))
    return NULL;

  reach_method_t* m = known_method(c, call);
  if((m == NULL) || (ast_id(m->fun->ast) != TK_FUN) ||
    ast_has_annotation(m->fun->ast, "noinline", c->opt->strtab))
    return NULL;

  deferred_reification_t* reify = c->frame->reify;
  c->frame->reify = m->fun;
  bool small = needs_no_frame(c, ast_childidx(m->fun->ast, 7), NULL,
    any_name_in_callee);
  c->frame->reify = reify;
  return small ? m : NULL;
}

// True if LLVM can make a loop of recursion that passes each result to call: it
// adds, multiplies or combines the bits of integers. LLVM makes none of `max`.
static bool is_accumulator(compile_t* c, ast_t* call)
{
  reach_method_t* m = small_method(c, call);
  if((m == NULL) || (LLVMGetTypeKind(LLVMGetReturnType(
    ((compile_method_t*)m->c_method)->func_type)) != LLVMIntegerTypeKind))
    return false;

  ast_t* body = only_child(ast_childidx(m->fun->ast, 7));
  if(ast_id(body) != TK_CALL)
    return false;

  ast_t* postfix = ast_child(body);
  ast_t* arg = only_child(ast_child(ast_childidx(body, 1)));
  ast_t* receiver = only_child(ast_child(postfix));
  // `x + x` isn't one: it uses the result twice.
  if((ast_id(receiver) == TK_PARAMREF) && (ast_id(arg) == TK_PARAMREF) &&
    (ast_name(ast_child(receiver)) == ast_name(ast_child(arg))))
    return false;

  static const char* const names[] = {"add", "mul", "op_and", "op_or",
    "op_xor"};
  const char* name = ast_name(ast_childidx(postfix, 1));
  for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
  {
    if(strcmp(name, names[i]) == 0)
      return ((ast_id(receiver) == TK_PARAMREF) ||
        (ast_id(receiver) == TK_THIS) || (ast_id(receiver) == TK_INT)) &&
        ((ast_id(arg) == TK_PARAMREF) || (ast_id(arg) == TK_INT));
  }
  return false;
}

static bool needs_no_frame(compile_t* c, ast_t* ast, ast_t* result,
  const char* readable)
{
  if(reads_result(ast, result))
    return true;

  switch(ast_id(ast))
  {
    case TK_INT:
    case TK_FLOAT:
    case TK_STRING:
    case TK_TRUE:
    case TK_FALSE:
      return true;

    case TK_THIS:
    case TK_PARAMREF:
      if(reads_name(c, ast, readable))
        return true;
      // fallthrough

    case TK_LETREF:
    case TK_VARREF:
    {
      if(reads_any_name(readable))
        return true;

      ast_t* type = deferred_reify(c->frame->reify, ast_type(ast), c->opt);
      bool needed = root_need(c, type) != ROOT_NOT_NEEDED;
      ast_free_unattached(type);
      return !needed;
    }

    case TK_SEQ:
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(!needs_no_frame(c, child, result, readable))
          return false;
      }
      return true;

    case TK_CALL:
    {
      AST_GET_CHILDREN(ast, postfix, positional, named, question);
      if(gencall_creates_primitive(c->opt, ast))
        return true;

      // The call has no argument to look at for these default arguments.
      reach_method_t* m = known_method(c, ast);
      if((m != NULL) && (ast_childcount(positional) < m->param_count))
        return false;

      if((readable == any_name) && (small_method(c, ast) != NULL))
        return needs_no_frame(c, positional, result, c->str_this);

      return gencall_is_inline(c->opt, c->frame->reify, ast) &&
        (ast_id(question) != TK_QUESTION) && (ast_id(named) == TK_NONE) &&
        needs_no_frame(c, ast_child(postfix), result, readable) &&
        needs_no_frame(c, positional, result, readable);
    }

    case TK_OMITTEDARG:
    {
      // The call runs the method that evaluates the default argument.
      reach_method_t* m = known_method(c, ast_parent(ast_parent(ast)));
      if((m == NULL) || (m->default_args == NULL))
        return false;

      reach_method_t* default_arg = m->default_args[ast_index(ast)];
      if(default_arg == NULL)
        return false;

      deferred_reification_t* reify = c->frame->reify;
      c->frame->reify = default_arg->fun;
      bool ok = needs_no_frame(c, ast_childidx(default_arg->fun->ast, 7), NULL,
        c->str_this);
      c->frame->reify = reify;
      return ok;
    }

    case TK_IF:
      if(readable != any_name_in_callee)
        return false;
      // fallthrough

    case TK_NONE:
    case TK_POSITIONALARGS:
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(!needs_no_frame(c, child, result, readable))
          return false;
      }
      return true;

    default:
      return false;
  }
}

// True if each case of match gives the value that it captures.
static bool gives_operand(ast_t* match)
{
  AST_GET_CHILDREN(match, operand, cases, else_clause);
  for(ast_t* the_case = ast_child(cases); the_case != NULL;
    the_case = ast_sibling(the_case))
  {
    AST_GET_CHILDREN(the_case, pattern, guard, body);
    pattern = only_child(pattern);
    body = only_child(body);
    if((ast_id(pattern) != TK_MATCH_CAPTURE) || (ast_id(guard) != TK_NONE) ||
      (ast_id(body) != TK_LETREF) ||
      (ast_name(ast_child(pattern)) != ast_name(ast_child(body))))
      return false;
  }
  return ast_id(else_clause) == TK_NONE;
}

// The declaration of the local that stmt assigns, or NULL.
static ast_t* assigned_local(ast_t* stmt)
{
  if(ast_id(stmt) != TK_ASSIGN)
    return NULL;

  ast_t* left = ast_child(stmt);
  switch(ast_id(left))
  {
    case TK_LET:
    case TK_VAR:
      return left;

    case TK_VARREF:
      return (ast_t*)ast_data(left);

    default:
      return NULL;
  }
}

// True if the clauses that ret, a `return`, runs after it has its value don't
// need this method's frame.
static bool leaves_without_frame(compile_t* c, ast_t* ret,
  const char* readable)
{
  for(ast_t* block = ast_jump_next_cleanup(ret, ret); block != NULL;
    block = ast_jump_next_cleanup(ret, block))
  {
    if((ast_id(block) == TK_DISPOSING_BLOCK) ||
      !needs_no_frame(c, ast_childidx(block, 2), NULL, readable))
      return false;
  }
  return true;
}

// True if nothing after stmt in its sequence needs this method's frame. result
// declares the local that holds the value of stmt, or is NULL. Sets returned to
// the expression of a `return` that follows, if there is one.
static bool ends_sequence(compile_t* c, ast_t* stmt, ast_t* result,
  const char* readable, ast_t** returned)
{
  for(ast_t* next = ast_sibling(stmt); next != NULL; next = ast_sibling(next))
  {
    ast_t* local = assigned_local(next);
    if(local != NULL)
    {
      ast_t* value = ast_childidx(next, 1);
      if(!needs_no_frame(c, value, result, readable))
        return false;
      if(reads_result(value, result))
        result = local;
      continue;
    }
    if(ast_id(next) == TK_RETURN)
    {
      *returned = ast_child(next);
      return needs_no_frame(c, *returned, result, readable) &&
        leaves_without_frame(c, next, readable);
    }
    if(!needs_no_frame(c, next, result, readable))
      return false;
  }
  return true;
}

// The declared result type of m as it's stored, with its capability. Free it
// with ast_free_unattached.
static ast_t* result_type(compile_t* c, reach_method_t* m)
{
  ast_t* type = reach_declared_result(m, c->opt);
  type_use_storage(&type, c->opt);
  return type;
}

// True if the collector can trace m's result. If it can't, a copy of m doesn't
// poll before it returns that result.
static bool traceable_result(compile_t* c, reach_method_t* m)
{
  ast_t* type = result_type(c, m);
  bool traceable = root_need(c, type) != ROOT_UNTRACEABLE;
  ast_free_unattached(type);
  return traceable;
}

// False if a poll at the end of the current method can trace its result, but a
// poll with the value of the local that decl declares can't.
static bool polls_with_local(compile_t* c, ast_t* decl)
{
  ast_t* type = deferred_reify(c->frame->reify, ast_type(ast_child(decl)),
    c->opt);
  bool traceable = root_need(c, type) != ROOT_UNTRACEABLE;
  ast_free_unattached(type);
  return traceable ||
    !traceable_result(c, c->frame->function->reach_method);
}

static bool only_returns_name(compile_t* c, ast_t* ast, const char* name)
{
  // The expression of a `return` can contain another one.
  if((ast_id(ast) == TK_RETURN) && !value_is_name(c, ast_child(ast), name))
    return false;

  for(ast_t* child = ast_child(ast); child != NULL;
    child = generated_child(ast, ast_sibling(child)))
  {
    if(!only_returns_name(c, child, name))
      return false;
  }
  return true;
}

// If the current method always returns `this` or the same one of its
// parameters, this is its name. Otherwise it's NULL. A mutant can return
// `None`.
static const char* returned_name(compile_t* c)
{
  if(c->opt->mutate)
    return NULL;

  ast_t* method = c->frame->function->reify->ast;
  ast_t* body = ast_childidx(method, 7);
  if(value_is_name(c, body, c->str_this) &&
    only_returns_name(c, body, c->str_this))
    return c->str_this;

  for(ast_t* param = ast_child(ast_childidx(method, 3)); param != NULL;
    param = ast_sibling(param))
  {
    const char* name = ast_name(ast_child(param));
    if(value_is_name(c, body, name) && only_returns_name(c, body, name))
      return name;
  }
  return NULL;
}

// True if ast is in tail position: the current method returns after ast, and
// the code that runs in between doesn't need the method's frame. That code
// reads no root, except a local that holds the value of ast, and allocates only
// to box a value. ast can be in a branch of an `if`, `match` or `try` that is
// in tail position itself, or in the expression of a `return`.
//
// If within isn't NULL, the check stops at within and ignores what runs after
// it. ast must then be inside within, or in a sequence that ends with a
// `return` whose expression is within.
//
// readable, if it isn't NULL, is the name of a parameter or `this`, which the
// code that runs in between can read too. If it's any_name, that code can read
// any parameter or local, and ast can be in the `else` clause of a loop, an
// argument of an is_accumulator, or the operand of a `match` that gives it.
// LLVM can make a loop then, but not of a collecting call: it doesn't keep
// those values alive, and the method polls after a loop, a call or a `match`.
static bool tail_position(compile_t* c, ast_t* ast, ast_t* within,
  const char* readable)
{
  ast_t* body = ast_childidx(c->frame->function->reify->ast, 7);
  ast_t* result = NULL;
  while((ast != within) && (ast != body))
  {
    ast_t* parent = ast_parent(ast);
    if(parent == NULL)
      return false;
    switch(ast_id(parent))
    {
      case TK_ASSIGN:
        result = assigned_local(parent);
        if((result == NULL) || !polls_with_local(c, result))
          return false;
        ast = parent;
        continue;

      case TK_SEQ:
      {
        ast_t* returned = NULL;
        if(!ends_sequence(c, ast, result, readable, &returned))
          return false;
        if(returned != NULL)
          return (within == NULL) || (within == returned);
        ast = parent;
        break;
      }

      case TK_IF:
        if(ast == ast_child(parent))
          return false;
        ast = parent;
        break;

      case TK_RECOVER:
        ast = parent;
        break;

      case TK_WHILE:
      case TK_REPEAT:
        if((readable != any_name) || (ast != ast_childidx(parent, 2)))
          return false;
        ast = parent;
        break;

      case TK_CASE:
        if(ast != ast_childidx(parent, 2))
          return false;
        ast = ast_parent(ast_parent(parent));
        break;

      case TK_MATCH:
        if((ast != ast_childidx(parent, 2)) && ((readable != any_name) ||
          (ast != ast_child(parent)) || !gives_operand(parent)))
          return false;
        ast = parent;
        break;

      case TK_POSITIONALARGS:
      {
        ast_t* call = ast_parent(parent);
        if((readable != any_name) || !is_accumulator(c, call))
          return false;
        for(ast_t* arg = ast_sibling(ast); arg != NULL; arg = ast_sibling(arg))
        {
          if(!needs_no_frame(c, arg, NULL, c->str_this))
            return false;
        }
        ast = call;
        break;
      }

      case TK_TRY:
      case TK_TRY_NO_CHECK:
      {
        ast_t* then_clause = ast_childidx(parent, 2);
        if((ast == then_clause) ||
          !needs_no_frame(c, then_clause, NULL, readable))
          return false;
        ast = parent;
        break;
      }

      case TK_RETURN:
        // If within is outside this `return`, the method never gets to the end
        // of within.
        return (within == NULL) && leaves_without_frame(c, parent, readable);

      default:
        return false;
    }
    result = NULL;
  }
  return (within == NULL) || (ast == within);
}

void gengc_error_exit_poll(compile_t* c)
{
  // An error return carries no value, and nothing in this frame is live.
  if(c->frame->function->gc_recursive_copy)
    emit_poll(c, NULL, true);
}

// False if a poll at the end of the current method can trace its result, but a
// poll with the value of construct can't.
static bool polls_with_value(compile_t* c, ast_t* construct)
{
  ast_t* type = ast_type(construct);
  if((type == NULL) || !is_result_needed(construct, c->opt))
    return true;

  type = deferred_reify(c->frame->reify, type, c->opt);
  bool traceable = root_need(c, type) != ROOT_UNTRACEABLE;
  ast_free_unattached(type);
  return traceable ||
    !traceable_result(c, c->frame->function->reach_method);
}

bool gengc_polls_branches(compile_t* c, ast_t* construct)
{
  switch(ast_id(construct))
  {
    case TK_IF:
    case TK_MATCH:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
      return c->frame->function->gc_recursive_copy &&
        tail_position(c, construct, NULL, returned_name(c)) &&
        polls_with_value(c, construct);

    default:
      return false;
  }
}

// True if every path to the end of expr goes through a branch that polls, or
// that ends in a call that does.
static bool branches_polled(compile_t* c, ast_t* expr)
{
  if(ast_id(expr) == TK_RECOVER)
    return branches_polled(c, ast_childidx(expr, 1));

  if(ast_id(expr) != TK_SEQ)
    return gengc_polls_branches(c, expr);

  for(ast_t* child = ast_child(expr); child != NULL; child = ast_sibling(child))
  {
    ast_t* value = (assigned_local(child) != NULL) ?
      ast_childidx(child, 1) : child;
    if(branches_polled(c, value))
      return true;
  }
  return false;
}

// Adds the attribute that name names to call. In a collecting dispatch, the
// calls to recursive collecting copies get it too.
static void mark_call(compile_t* c, LLVMValueRef call, bool dispatch,
  const char* name)
{
  LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context, name,
    (unsigned)strlen(name), "", 0);
  LLVMAddCallSiteAttribute(call, LLVMAttributeFunctionIndex, attr);
  if(!dispatch)
    return;

  // The other copies don't poll before they return, so calls to them can go to
  // an ordinary method. They aren't in the caller's cycle either.
  LLVMValueRef fun = LLVMGetCalledValue(call);
  for(LLVMBasicBlockRef block = LLVMGetFirstBasicBlock(fun); block != NULL;
    block = LLVMGetNextBasicBlock(block))
  {
    for(LLVMValueRef inst = LLVMGetFirstInstruction(block); inst != NULL;
      inst = LLVMGetNextInstruction(inst))
    {
      if((LLVMIsACallInst(inst) != NULL) &&
        (LLVMIsAFunction(LLVMGetCalledValue(inst)) != NULL) &&
        (LLVMGetStringAttributeAtIndex(LLVMGetCalledValue(inst),
          LLVMAttributeFunctionIndex, PONY_ATTR_GC_NEEDS_POLL,
          sizeof(PONY_ATTR_GC_NEEDS_POLL) - 1) != NULL))
        LLVMAddCallSiteAttribute(inst, LLVMAttributeFunctionIndex, attr);
    }
  }
}

// Adds value to roots, if it needs to be a root. Frees type, the type of value,
// or puts it in roots. Returns false if value can't be traced.
static bool add_value_root(compile_t* c, LLVMValueRef value, ast_t* type,
  stack_root_t** roots)
{
  root_need_t need = root_need(c, type);
  if(need != ROOT_NEEDED)
  {
    ast_free_unattached(type);
    return need != ROOT_UNTRACEABLE;
  }

  LLVMValueRef slot = entry_alloca(c, LLVMTypeOf(value), "gc_result");
  LLVMBuildStore(c->builder, value, slot);
  stack_root_t* root = POOL_ALLOC(stack_root_t);
  root->slot = slot;
  root->type = type;
  root->next = *roots;
  *roots = root;
  return true;
}

// Adds the parameter or `this` that name names to roots, if it needs to be a
// root. name can be NULL. Returns false if it can't be traced.
static bool add_name_root(compile_t* c, const char* name, stack_root_t** roots)
{
  compile_frame_t* f = c->frame->function;
  if(name == NULL)
    return true;

  if(name == c->str_this)
    return (f->gc_receiver == NULL) || add_value_root(c,
      LLVMGetParam(codegen_fun(c), 0), ast_dup(f->gc_receiver), roots);

  unsigned index = 1;
  ast_t* param = ast_child(ast_childidx(f->reify->ast, 3));
  while(ast_name(ast_child(param)) != name)
  {
    param = ast_sibling(param);
    index++;
  }
  return add_value_root(c, LLVMGetParam(codegen_fun(c), index),
    deferred_reify(f->reify, ast_childidx(param, 1), c->opt), roots);
}

// Polls with value as the only root, if it needs to be one. Frees type, the
// type of value. Emits nothing if value can't be traced.
static void poll_with_value(compile_t* c, LLVMValueRef value, ast_t* type)
{
  stack_root_t* roots = NULL;
  if(add_value_root(c, value, type, &roots))
  {
    // Used only by gengc_dispatch_poll in .gc.tail_dispatch, whose recursive
    // arms do not poll; emit ponyint_gc_actor locally rather than in entry.
    emit_poll(c, roots, false);
  }
  free_roots(roots);
}

void gengc_dispatch_poll(compile_t* c, LLVMValueRef parent, LLVMValueRef value,
  reach_method_t* m)
{
  c->frame->function->gc_parent = parent;
  poll_with_value(c, value, result_type(c, m));
}

void gengc_exit_poll(compile_t* c, LLVMValueRef value, ast_t* expr,
  ast_t* type)
{
  compile_frame_t* f = c->frame->function;
  if(!f->gc_recursive_copy)
    return;

  if((expr != NULL) && branches_polled(c, expr))
    return;

  // The called copy or the collecting dispatch polls after the last call. A
  // poll here would only stop LLVM from turning that call into a jump. After
  // the call, this method can allocate only to box a value. A level that boxes
  // a value keeps its stack frame, so the stack limits how much garbage that
  // makes.
  if((f->gc_tail_call != NULL) && (expr != NULL) &&
    tail_position(c, f->gc_tail_call, expr, returned_name(c)))
  {
    // This keeps GC call redirection from sending the call to an ordinary
    // method.
    mark_call(c, f->gc_tail_result, f->gc_tail_dispatch,
      PONY_ATTR_GC_NEEDS_POLL);
    return;
  }

  // The value is still live in this frame, if something uses it. After a
  // branch, what returned_name names is live too, because the method can return
  // it. Callers' roots are in their own frames.
  stack_root_t* roots = NULL;
  bool traceable = true;
  if(type != NULL)
    traceable = add_name_root(c, returned_name(c), &roots);

  if((expr == NULL) || is_result_needed(expr, c->opt))
    traceable = add_value_root(c, value, deferred_reify(f->reify,
      (type != NULL) ? type : ast_childidx(f->reify->ast, 4), c->opt),
      &roots) && traceable;

  if(traceable)
    emit_poll(c, roots, true);

  free_roots(roots);
}

void gengc_start_copy(compile_t* c, reach_method_t* m, ast_t* body)
{
  compile_frame_t* f = c->frame->function;
  f->gc_recursive_copy = gengc_method_recursive(m);
  if(!f->gc_recursive_copy)
    return;

  // A recursive method may have no loop to poll in, so it polls on entry
  // and, through gengc_exit_poll, before it returns. If the roots at the first
  // statement can't be traced, they can't be traced at any later statement
  // either, so no call from this body runs a collecting copy.
  if(!poll(c, ast_child(body), false))
    f->gc_entry_declined = true;
}

static LLVMValueRef frame_slot(compile_t* c, LLVMTypeRef type,
  LLVMValueRef frame, unsigned index)
{
  LLVMValueRef offsets[] = {LLVMConstInt(c->i32, 0, false),
    LLVMConstInt(c->i32, index, false)};
  return LLVMBuildInBoundsGEP2(c->builder, type, frame, offsets, 2, "");
}

static bool native_signature(LLVMValueRef fun)
{
  LLVMTypeRef ret = LLVMGetReturnType(LLVMGlobalGetValueType(fun));
  return LLVMCountParams(fun) <= 6 &&
    LLVMGetTypeKind(ret) != LLVMStructTypeKind;
}

static LLVMValueRef caller_frame(compile_t* c, LLVMValueRef parent,
  stack_root_t* roots, LLVMMetadataRef* layout, LLVMValueRef target,
  LLVMValueRef* storage)
{
  if(roots == NULL)
    return parent;
  unsigned n = 2;
  for(stack_root_t* r = roots; r != NULL; r = r->next)
    n++;
  size_t bytes = n * sizeof(LLVMTypeRef);
  LLVMTypeRef* fields = (LLVMTypeRef*)ponyint_pool_alloc_size(bytes);
  fields[0] = c->ptr;
  fields[1] = c->ptr;
  unsigned index = 2;
  for(stack_root_t* r = roots; r != NULL; r = r->next)
    fields[index++] = LLVMGetAllocatedType(r->slot);
  LLVMTypeRef type = LLVMStructTypeInContext(c->context, fields, n, false);
  ponyint_pool_free_size(bytes, fields);
  size_t root_count = n - 2;
  LLVMValueRef frame = entry_alloca(c, type, "gc_frame");
  *storage = frame;
  gc_helper_root_t stack_roots[GC_HELPER_STACK_ROOTS];
  gc_helper_root_t* lookup_roots = fill_gc_helper_roots(c, roots, root_count,
    stack_roots);
  size_t helper_index = HASHMAP_UNKNOWN;
  LLVMValueRef trace = find_gc_helper(c, GC_HELPER_TRACE_FRAME, lookup_roots,
    root_count, &helper_index);
  if(trace == NULL)
  {
    LLVMBasicBlockRef caller = LLVMGetInsertBlock(c->builder);
    LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);
    trace = LLVMAddFunction(c->module, "gc_trace_frame", c->trace_fn);
    LLVMSetLinkage(trace, LLVMPrivateLinkage);
    LLVMSetUnnamedAddress(trace, LLVMGlobalUnnamedAddr);
    cache_gc_helper(c, GC_HELPER_TRACE_FRAME, lookup_roots, root_count,
      helper_index, trace);
    codegen_startfun(c, trace, NULL, NULL, NULL, false);
    LLVMValueRef ctx = LLVMGetParam(trace, 0);
    LLVMValueRef record = LLVMGetParam(trace, 1);
    index = 2;
    for(stack_root_t* r = roots; r != NULL; r = r->next)
    {
      LLVMValueRef field = frame_slot(c, type, record, index++);
      trace_value(c, ctx, LLVMBuildLoad2(c->builder,
        LLVMGetAllocatedType(r->slot), field, ""), r->type);
    }
    LLVMBuildRetVoid(c->builder);
    codegen_finishfun(c);
    LLVMPositionBuilderAtEnd(c->builder, caller);
    LLVMSetCurrentDebugLocation2(c->builder, location);
  }
  free_gc_helper_lookup_roots(lookup_roots, stack_roots, root_count);
  if(c->opt->release && target_is_linux(c->opt->triple) &&
    target_is_x86(c->opt->triple) && !target_is_ilp32(c->opt->triple) &&
    native_signature(target) && native_signature(codegen_fun(c)))
  {
    LLVMMetadataRef fields_md[] = {LLVMValueAsMetadata(trace),
      LLVMValueAsMetadata(LLVMConstInt(c->i32, n, false))};
    *layout = LLVMMDNodeInContext2(c->context, fields_md, 2);
  }
  gencall_lifetime_start(c, frame);
  LLVMBuildStore(c->builder, parent, frame_slot(c, type, frame, 0));
  LLVMBuildStore(c->builder, trace, frame_slot(c, type, frame, 1));
  index = 2;
  for(stack_root_t* r = roots; r != NULL; r = r->next)
  {
    LLVMValueRef value = LLVMBuildLoad2(c->builder,
      LLVMGetAllocatedType(r->slot), r->slot, "");
    LLVMBuildStore(c->builder, borrow_root(c, value),
      frame_slot(c, type, frame, index++));
  }
  if(*layout != NULL)
  {
    // The link-time choice can replace this address with a tagged frame
    // pointer. Earlier optimizers must not infer alignment from the alloca.
    LLVMTypeRef fn = LLVMFunctionType(c->ptr, &c->ptr, 1, false);
    LLVMValueRef identity = LLVMGetInlineAsm(fn, "", 0, "=r,0", 4,
      false, false, LLVMInlineAsmDialectATT, false);
    LLVMValueRef record = LLVMBuildCall2(c->builder, fn, identity, &frame, 1,
      "gc_record");
    LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
      PONY_ATTR_GC_RECORD, sizeof(PONY_ATTR_GC_RECORD) - 1, "", 0);
    LLVMAddCallSiteAttribute(record, LLVMAttributeFunctionIndex, attr);
    return record;
  }
  return frame;
}

static bool allocating_expr(ast_t* expr)
{
  switch(ast_id(expr))
  {
    case TK_CALL:
    {
      token_id ref = ast_id(ast_child(expr));
      if(ref != TK_BEREF && ref != TK_BECHAIN)
        return true;
      // A send allocates its message from the pool. Its arguments and
      // receiver may still allocate on the sending actor's heap.
      break;
    }
    case TK_WHILE:
    case TK_REPEAT:
    // Its default argument can be any expression.
    case TK_OMITTEDARG:
      return true;
    default: {}
  }
  for(ast_t* child = ast_child(expr); child != NULL; child = ast_sibling(child))
  {
    if(allocating_expr(child))
      return true;
  }
  return false;
}

static bool method_eligible(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  // Only a function (TK_FUN) gets a collecting copy. Only behavior handlers, a
  // fieldless actor constructor's handler, collecting copies and collecting
  // dispatches poll, so a non-actor constructor never polls (genfun_be and
  // genfun_newbe in genfun.c make the handlers poll).
  // HeapToStack::canStackAlloc in src/libponylto/heap_to_stack.cc relies on
  // this. After HeapToStack moves an object to the stack, every run of the
  // allocation reuses one address. A poll inside the constructor could then
  // trace the object before the constructor finished building it.
  if(m->intrinsic || m->forwarding || m->cap == TK_AT ||
    ast_id(m->fun->ast) != TK_FUN ||
    ast_name(ast_childidx(m->fun->ast, 1)) == c->str__final ||
    m->noalloc || reach_never_runs(m, c->opt))
    return false;
  AST_GET_CHILDREN(t->ast, module, id);
  if(ast_name(module) == c->str_builtin &&
    (ast_name(id) == c->str_Array || ast_name(id) == c->str_String))
    return false;
  return allocating_expr(ast_childidx(m->fun->ast, 7));
}

static bool base_eligible(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  pony_assert(m == reach_method_canonical(m));
  compile_method_t* cm = (compile_method_t*)m->c_method;
  if(!cm->gc_base_checked)
  {
    cm->gc_base_eligible = method_eligible(c, t, m);
    cm->gc_base_checked = true;
  }
  return cm->gc_base_eligible;
}

typedef struct gc_node_t
{
  reach_type_t* type;
  reach_method_t* method;
  struct gc_node_t* next;
} gc_node_t;

static compile_method_t* node_method(gc_node_t* node)
{
  return (compile_method_t*)node->method->c_method;
}

static gc_node_t* push_node(gc_node_t* list, reach_type_t* t, reach_method_t* m)
{
  gc_node_t* node = POOL_ALLOC(gc_node_t);
  node->type = t;
  node->method = m;
  node->next = list;
  return node;
}

static void free_nodes(gc_node_t* list)
{
  while(list != NULL)
  {
    gc_node_t* next = list->next;
    POOL_FREE(gc_node_t, list);
    list = next;
  }
}

// The concrete methods that base_eligible accepts and that m's recorded calls
// reach, directly or through a collecting dispatch. This includes every target
// gengc_call and gencall_gc_dispatch can choose, and also targets of calls that
// gengc_call compiles as ordinary calls, such as calls whose roots can't be
// traced.
static gc_node_t* successors(compile_t* c, reach_method_t* m)
{
  gc_node_t* list = NULL;
  for(reach_callee_t* e = m->gc_callees; e != NULL; e = e->next)
  {
    if(gencall_is_concrete(e->type))
    {
      reach_method_t* callee = reach_method_canonical(e->method);
      if(base_eligible(c, e->type, callee))
        list = push_node(list, e->type, callee);
      continue;
    }

    size_t i = HASHMAP_BEGIN;
    reach_type_t* sub;
    while((sub = reach_type_cache_next(&e->type->subtypes, &i)) != NULL)
    {
      reach_method_t* concrete = reach_method_canonical(
        gencall_gc_concrete(c, sub, e->method));
      if(concrete != NULL && base_eligible(c, sub, concrete))
        list = push_node(list, sub, concrete);
    }
  }
  return list;
}

typedef struct gc_visit_t
{
  gc_node_t node;
  gc_node_t* successors;
  gc_node_t* next_successor;
  struct gc_visit_t* parent;
} gc_visit_t;

static gc_visit_t* open_visit(compile_t* c, gc_visit_t* parent,
  reach_type_t* t, reach_method_t* m, uint32_t* counter, gc_node_t** stack)
{
  compile_method_t* cm = (compile_method_t*)m->c_method;
  cm->gc_index = cm->gc_lowlink = ++(*counter);
  cm->gc_state = GC_ON_STACK;
  *stack = push_node(*stack, t, m);

  gc_visit_t* visit = POOL_ALLOC(gc_visit_t);
  visit->node.type = t;
  visit->node.method = m;
  visit->node.next = NULL;
  visit->successors = successors(c, m);
  visit->next_successor = visit->successors;
  visit->parent = parent;
  return visit;
}

// Pops the strongly connected component rooted at root and records, for
// every member, whether it is recursive and whether it gets a collecting copy:
// it is recursive, has a loop, or calls a method outside the component that
// gets one.
static void close_component(compile_method_t* root, gc_node_t** stack)
{
  gc_node_t* members = NULL;
  size_t size = 0;
  bool self_call = false;
  bool calls_copy = false;
  compile_method_t* cm;
  do
  {
    gc_node_t* top = *stack;
    *stack = top->next;
    top->next = members;
    members = top;
    cm = node_method(top);
    cm->gc_state = GC_RESOLVED;
    size++;
    self_call |= cm->gc_self_call;
    calls_copy |= top->method->has_loop || cm->gc_calls_copy;
  } while(cm != root);

  bool recursive = size > 1 || self_call;
  for(gc_node_t* n = members; n != NULL; n = n->next)
  {
    cm = node_method(n);
    cm->gc_recursive = recursive;
    cm->gc_cycle = root;
    cm->gc_copy = recursive || calls_copy;
  }
  free_nodes(members);
}

// Tarjan's strongly connected components over the methods reachable from
// (t, m).
static void resolve_components(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  pony_assert(m == reach_method_canonical(m));
  uint32_t counter = 0;
  gc_node_t* stack = NULL;
  gc_visit_t* visit = open_visit(c, NULL, t, m, &counter, &stack);

  while(visit != NULL)
  {
    compile_method_t* cm = node_method(&visit->node);
    gc_node_t* next = visit->next_successor;
    if(next != NULL)
    {
      visit->next_successor = next->next;
      compile_method_t* to = node_method(next);
      if(to == cm)
      {
        cm->gc_self_call = true;
      } else if(to->gc_state == GC_UNVISITED) {
        visit = open_visit(c, visit, next->type, next->method, &counter,
          &stack);
      } else if(to->gc_state == GC_ON_STACK) {
        if(to->gc_index < cm->gc_lowlink)
          cm->gc_lowlink = to->gc_index;
      } else if(to->gc_copy) {
        cm->gc_calls_copy = true;
      }
      continue;
    }

    if(cm->gc_lowlink == cm->gc_index)
      close_component(cm, &stack);

    gc_visit_t* parent = visit->parent;
    if(parent != NULL)
    {
      compile_method_t* pm = node_method(&parent->node);
      if(cm->gc_state == GC_ON_STACK)
      {
        if(cm->gc_lowlink < pm->gc_lowlink)
          pm->gc_lowlink = cm->gc_lowlink;
      } else if(cm->gc_copy) {
        pm->gc_calls_copy = true;
      }
    }
    free_nodes(visit->successors);
    POOL_FREE(gc_visit_t, visit);
    visit = parent;
  }

  pony_assert(stack == NULL);
}

bool gengc_method_has_copy(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  m = reach_method_canonical(m);
  if(!base_eligible(c, t, m))
    return false;
  compile_method_t* cm = (compile_method_t*)m->c_method;
  // Starting a second search from a method still on the search stack would
  // corrupt the first search.
  pony_assert(cm->gc_state != GC_ON_STACK);
  if(cm->gc_state == GC_UNVISITED)
    resolve_components(c, t, m);
  return cm->gc_copy;
}

bool gengc_method_recursive(reach_method_t* m)
{
  m = reach_method_canonical(m);
  compile_method_t* cm = (compile_method_t*)m->c_method;
  pony_assert(cm->gc_state == GC_RESOLVED);
  return cm->gc_recursive;
}

bool gengc_call_recorded(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  reach_method_t* caller = c->frame->function->reach_method;
  if(caller == NULL)
    return false;
  for(reach_callee_t* e = caller->gc_callees; e != NULL; e = e->next)
  {
    if(e->type == t && e->method == m)
      return true;
  }
  return false;
}

static bool has_enclosing_poll(compile_t* c)
{
  for(compile_frame_t* f = c->frame; !f->is_function; f = f->prev)
  {
    if(f->gc_loop_poll)
      return true;
  }
  return false;
}

static bool all_enclosing_loops_poll(compile_t* c)
{
  for(compile_frame_t* f = c->frame; !f->is_function; f = f->prev)
  {
    if(f->is_loop && !f->gc_loop_poll)
      return false;
  }
  return true;
}

static bool is_recursive(compile_t* c, reach_method_t* m)
{
  (void)c;
  return gengc_method_recursive(m);
}

// True if m can call the current method, directly or not.
static bool is_in_cycle(compile_t* c, reach_method_t* m)
{
  m = reach_method_canonical(m);
  compile_method_t* current =
    (compile_method_t*)c->frame->function->reach_method->c_method;
  return ((compile_method_t*)m->c_method)->gc_cycle == current->gc_cycle;
}

// True if m can call the current method, directly or not, and its collecting
// copy returns nothing.
static bool is_in_cycle_and_returns_nothing(compile_t* c, reach_method_t* m)
{
  return is_in_cycle(c, m) && genfun_gc_returns_nothing(m);
}

// True if a collecting call to (t, m) can run a collecting copy that passes
// test.
static bool can_run(compile_t* c, reach_type_t* t, reach_method_t* m,
  bool (*test)(compile_t* c, reach_method_t* m))
{
  if(gencall_is_concrete(t))
    return test(c, reach_method_canonical(m));

  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;
  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(!gencall_is_concrete(sub))
      continue;
    reach_method_t* concrete = reach_method_canonical(
      gencall_gc_concrete(c, sub, m));
    if(concrete != NULL && gengc_method_has_copy(c, sub, concrete) &&
      test(c, concrete))
      return true;
  }
  return false;
}

// True if the current method returns the result of call as it is. If it returns
// anything else after the call, even a constant, it needs a stack frame. Also
// false if a local holds the result, because the method can return something
// else then.
static bool returns_result(compile_t* c, ast_t* call, reach_method_t* m)
{
  if(!is_result_needed(call, c->opt) || genfun_gc_returns_nothing(m))
    return false;

  ast_t* body = ast_childidx(c->frame->function->reify->ast, 7);
  for(ast_t* ast = call; ast != body; ast = ast_parent(ast))
  {
    if(ast_id(ast) == TK_ASSIGN)
      return false;
  }

  LLVMTypeRef type = ((compile_method_t*)m->c_method)->func_type;
  return LLVMGetReturnType(type) ==
    LLVMGetReturnType(LLVMGlobalGetValueType(codegen_fun(c)));
}

// At most how many registers a value of this type takes as an argument.
static size_t argument_registers(compile_t* c, LLVMTypeRef type)
{
  if(LLVMGetTypeKind(type) == LLVMStructTypeKind)
  {
    size_t count = 0;
    for(unsigned i = 0; i < LLVMCountStructElementTypes(type); i++)
      count += argument_registers(c, LLVMStructGetTypeAtIndex(type, i));
    return count;
  }

  size_t word = LLVMPointerSize(c->target_data);
  size_t count = ((size_t)LLVMABISizeOfType(c->target_data, type) + word - 1) /
    word;
  // Some targets skip a register to start a pair at an even one.
  return (count > 1) ? count + 1 : count;
}

// How many arguments a function gets in registers, or 0 if that's not known.
static size_t register_count(compile_t* c)
{
  char* triple = c->opt->triple;
  if(target_is_x86(triple))
    return target_is_ilp32(triple) ? 0 : (target_is_windows(triple) ? 4 : 6);
  if(target_is_arm32(triple))
    return 4;
  return (target_is_arm(triple) || target_is_riscv(triple)) ? 8 : 0;
}

// True if LLVM can turn a collecting call with these arguments, in tail
// position, into a jump. If some of them are on the stack, they have to fit
// where the current method's own are. On x86, each has to be there already, and
// LLVM only recognizes that if it isn't a tuple.
static bool arguments_allow_jump(compile_t* c, LLVMValueRef* args, unsigned n)
{
  LLVMValueRef fun = codegen_fun(c);
  bool x86 = target_is_x86(c->opt->triple);
  // The parent frame is the last argument.
  bool fits = (LLVMCountParams(fun) == n + 1) &&
    (x86 || target_is_arm(c->opt->triple));
  size_t registers = 0;
  for(unsigned i = 0; i < n; i++)
  {
    LLVMTypeRef type = LLVMTypeOf(args[i]);
    registers += argument_registers(c, type);
    LLVMValueRef own = fits ? LLVMGetParam(fun, i) : NULL;
    fits = fits && (type == LLVMTypeOf(own)) &&
      (!x86 || (registers <= register_count(c)) || ((args[i] == own) &&
        (LLVMGetTypeKind(type) != LLVMStructTypeKind)));
  }
  return fits || (registers + 1 <= register_count(c));
}

// `m` omits arguments. True if every collecting copy that a call to m can run
// gets all its arguments in registers. A copy can take more arguments than the
// dispatch that calls it. So on every target, it can need more space on the
// stack than its caller has, and then LLVM makes no jump. In that case, the
// recursion doesn't collect. With more subtypes than GUARDED_DEVIRT_MAX, each
// level of the recursion also keeps a frame.
static bool defaults_fit_registers(compile_t* c, reach_type_t* t,
  reach_method_t* m)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;
  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    reach_method_t* own = gencall_gc_concrete(c, sub, m);
    if(own == NULL)
      continue;

    // The receiver and the parent frame.
    size_t registers = 2;
    for(size_t p = 0; p < own->param_count; p++)
      registers += argument_registers(c,
        ((compile_type_t*)own->params[p].type->c_type)->use_type);
    if(registers > register_count(c))
      return false;
  }
  return true;
}

// True if LLVM turns a collecting call to m, in tail position, into a loop or a
// jump.
static bool can_jump(compile_t* c, ast_t* site, reach_type_t* t,
  reach_method_t* m, LLVMValueRef* args, unsigned n)
{
  compile_frame_t* f = c->frame->function;
  if(method_liveness(c, f)->takes_local_address)
    return false;

  // A method that calls itself becomes a loop, whatever its arguments are.
  if(m == f->reach_method)
    return true;

  // A result that doesn't fit in registers is returned in memory that belongs
  // to the caller. Every target returns a tuple of two registers in them, and
  // on a 32-bit target, a 64-bit number but maybe not a 128-bit one.
  LLVMTypeRef result = LLVMGetReturnType(
    ((compile_method_t*)m->c_method)->func_type);
  size_t limit = (LLVMGetTypeKind(result) == LLVMStructTypeKind) ? 2 : 4;
  if((result != c->void_type) && (argument_registers(c, result) > limit))
    return false;

  if(m->omits && !defaults_fit_registers(c, t, m))
    return false;

  // After a copy that returns nothing, a dispatch that returns a value would
  // have to return `None`.
  if(!genfun_gc_returns_nothing(m) &&
    can_run(c, t, m, is_in_cycle_and_returns_nothing))
    return false;

  return (genfun_gc_returns_nothing(f->reach_method) ||
    returns_result(c, site, m)) && arguments_allow_jump(c, args, n);
}

LLVMValueRef gengc_call(compile_t* c, ast_t* site, reach_type_t* t,
  reach_method_t* m, LLVMValueRef* args, unsigned n)
{
  if(!c->frame->function->gc_may_collect ||
    !gencall_gc_routable(site, t, m, c->opt) || contains_local(site))
    return NULL;
  if(gencall_is_concrete(t))
  {
    m = reach_method_canonical(m);
    if(!gengc_method_has_copy(c, t, m))
      return NULL;
  }
  bool tail = false;
  bool in_cycle = false;
  // A partial call checks for an error after it, so it can't be a jump.
  if(c->frame->function->gc_recursive_copy &&
    !((compile_method_t*)m->c_method)->is_partial)
  {
    reach_method_t* current = c->frame->function->reach_method;
    const char* returned = returned_name(c);
    bool callee_keeps = (m == current) && passes_name(c, site, returned);
    tail = tail_position(c, site, NULL, callee_keeps ? returned : NULL) &&
      can_run(c, t, m, is_recursive) &&
      (traceable_result(c, m) || !traceable_result(c, current));
    in_cycle = can_run(c, t, m, is_in_cycle);

    // Deep recursion overflows the stack if each level keeps a stack frame. If
    // a collecting call would, but LLVM can perhaps make a loop of an ordinary
    // one, make an ordinary one. Then nothing collects until it returns. A
    // debug build has no such loops.
    if(c->opt->release && in_cycle &&
      !(tail && can_jump(c, site, t, m, args, n)) &&
      tail_position(c, site, NULL, any_name))
      return NULL;
  }
  stack_root_t* roots = NULL;
  if(!collect_roots(c, site, false, &roots))
  {
    free_roots(roots);
    return NULL;
  }
  // RemoveIdlePolls (src/libponylto/idle_polls.cc) can remove the callee's
  // polls. Then only the polls of the loops around the call collect what those
  // loops allocate.
  pony_assert(all_enclosing_loops_poll(c));
  LLVMValueRef target = NULL;
  if(gencall_is_concrete(t))
  {
    target = genfun_gc_target(c, t, m);
  } else {
    target = gencall_gc_dispatch(c, t, m, has_enclosing_poll(c), tail);
  }
  if(target == NULL)
  {
    free_roots(roots);
    return NULL;
  }
  pony_assert(LLVMCountParamTypes(LLVMGlobalGetValueType(target)) == n + 1);
  compile_frame_t* f = c->frame->function;
  pony_assert(!f->gc_entry_declined);
  LLVMValueRef parent = f->gc_parent != NULL ? f->gc_parent :
    LLVMConstNull(c->ptr);
  size_t bytes = (n + 1) * sizeof(LLVMValueRef);
  LLVMValueRef* values = (LLVMValueRef*)ponyint_pool_alloc_size(bytes);
  memcpy(values, args, n * sizeof(LLVMValueRef));
  if(tail)
  {
    // After the call, this method needs none of its roots, except the one that
    // the called copy keeps alive. The callee roots its receiver and its
    // arguments itself.
    free_roots(roots);
    roots = NULL;
  }
  LLVMMetadataRef layout = NULL;
  LLVMValueRef storage = NULL;
  values[n] = caller_frame(c, parent, roots, &layout, target, &storage);
  free_roots(roots);
  LLVMValueRef result = codegen_call(c, LLVMGlobalGetValueType(target),
    target, values, n + 1, true);
  if(tail)
  {
    f->gc_tail_call = site;
    f->gc_tail_result = result;
    f->gc_tail_dispatch = !gencall_is_concrete(t);
    // An earlier collecting call can have passed on the address of a frame
    // record in this stack frame. LLVM then treats every later call as one that
    // can use that address, and makes none of them a tail call. This call can't
    // use it: the collector starts at values[n], which isn't in this stack
    // frame. A foreign function that got the address of a local can have kept
    // that address. The call isn't marked as a tail call then.
    if(c->opt->release && !method_liveness(c, f)->takes_local_address)
      LLVMSetTailCall(result, true);
    if(in_cycle)
      mark_call(c, result, f->gc_tail_dispatch, PONY_ATTR_GC_JUMP);
  }
  if(storage != NULL)
    gencall_lifetime_end(c, storage);
  if(layout != NULL && LLVMIsACallInst(result) != NULL)
    LLVMSetMetadata(result, LLVMGetMDKindIDInContext(c->context,
      PONY_MD_GC_FRAME, sizeof(PONY_MD_GC_FRAME) - 1),
      LLVMMetadataAsValue(c->context, layout));
  ponyint_pool_free_size(bytes, values);
  if(LLVMTypeOf(result) == c->void_type)
    return codegen_resolve_global(c, c->none_instance);
  return result;
}
