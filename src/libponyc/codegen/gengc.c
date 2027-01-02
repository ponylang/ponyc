#include "gengc.h"
#include "gcroots.h"
#include "ponyassert.h"
#include "gencall.h"
#include "genexpr.h"
#include "gentrace.h"
#include "gentype.h"
#include "genfun.h"
#include "gencontrol.h"
#include "genopt.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/mem/pool.h"
#include "../../common/lto_attributes.h"
#include "../../common/lto_metadata.h"
#include "../../common/runtime_names.h"
#include <string.h>
#include "../expr/control.h"
#include "../pass/sugar.h"
#include "../type/alias.h"
#include "../type/cap.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/viewpoint.h"
#include "../pass/expr.h"
#include "../pkg/ifdef.h"

bool gengc_contains_pointer(LLVMTypeRef type)
{
  switch(LLVMGetTypeKind(type))
  {
    case LLVMPointerTypeKind:
      return true;
    case LLVMStructTypeKind:
      for(unsigned i = 0; i < LLVMCountStructElementTypes(type); i++)
      {
        if(gengc_contains_pointer(LLVMStructGetTypeAtIndex(type, i)))
          return true;
      }
      return false;
    case LLVMArrayTypeKind:
    case LLVMVectorTypeKind:
    case LLVMScalableVectorTypeKind:
      return gengc_contains_pointer(LLVMGetElementType(type));
    default:
      return false;
  }
}

void gengc_native_store(compile_t* c, LLVMTypeRef type, LLVMValueRef dest)
{
  if(gengc_contains_pointer(type))
    gencall_runtime(c, PONY_GC_NATIVE_STORE_NAME, &dest, 1, "");
}

typedef enum
{
  ON_ALL,
  ON_POSIX,
  ON_MACOS,
  ON_FREEBSD,
  ON_WINDOWS
} ffi_platform_t;

// The foreign functions that an actor can call and still collect during its
// behaviors. Add a function only after reading what it does, in its source or
// in its specification:
// - After it returns, nothing outside of Pony holds a pointer that it got, or
//   memory that it allocated on the Pony heap.
// - It runs no Pony code. C can get an object from that code and keep it. So a
//   function that takes no pointer needs a place in this table too.
// - It doesn't store one of its pointer arguments through another one, as
//   strtod does.
// - If it returns one of its pointer arguments, that argument points at
//   numbers. A trace of the result doesn't keep what the memory refers to.
// Give the platform if the function isn't on all of them. On another one, the
// name can belong to a function that someone else wrote. The `use` declaration
// must match the function: if it declares an integer result for a function that
// returns Pony memory, nothing keeps that memory alive.
static const struct
{
  const char* name;
  ffi_platform_t platform;
} noncapturing_ffi[] =
{
  {"memcmp", ON_ALL}, {"acos", ON_ALL}, {"acosf", ON_ALL}, {"acosh", ON_ALL},
  {"acoshf", ON_ALL}, {"asin", ON_ALL}, {"asinf", ON_ALL}, {"asinh", ON_ALL},
  {"asinhf", ON_ALL}, {"atan", ON_ALL}, {"atan2", ON_ALL}, {"atan2f", ON_ALL},
  {"atanf", ON_ALL}, {"atanh", ON_ALL}, {"atanhf", ON_ALL}, {"cbrt", ON_ALL},
  {"cbrtf", ON_ALL}, {"cosh", ON_ALL}, {"coshf", ON_ALL}, {"frexp", ON_ALL},
  {"ldexp", ON_ALL}, {"logb", ON_ALL}, {"logbf", ON_ALL}, {"sinh", ON_ALL},
  {"sinhf", ON_ALL}, {"tan", ON_ALL}, {"tanf", ON_ALL}, {"tanh", ON_ALL},
  {"tanhf", ON_ALL}, {"rename", ON_ALL}, {"pony_actor_set_pinned", ON_ALL},
  {"pony_actor_stats", ON_ALL}, {"pony_actor_unset_pinned", ON_ALL},
  {"pony_ctx", ON_ALL}, {"pony_exitcode", ON_ALL},
  {"pony_get_exitcode", ON_ALL}, {"pony_scheduler_stats", ON_ALL},
  {"pony_tracing_disable_categories", ON_ALL},
  {"pony_tracing_enable_categories", ON_ALL},
  {"pony_tracing_set_categories", ON_ALL}, {"pony_triggergc", ON_ALL},
  {"pony_schedulers", ON_ALL}, {"pony_active_schedulers", ON_ALL},
  {"pony_min_schedulers", ON_ALL}, {"pony_scheduler_index", ON_ALL},
  {"pony_scheduler_yield", ON_ALL},
  {"pony_os_clear_errno", ON_ALL},
  {"pony_os_cwd", ON_ALL}, {"pony_os_eexist", ON_ALL},
  {"pony_os_errno", ON_ALL}, {"pony_os_fstat", ON_ALL},
  {"pony_os_fstatat", ON_ALL}, {"pony_os_ftruncate", ON_ALL},
  {"pony_os_lseek", ON_ALL}, {"pony_os_realpath", ON_ALL},
  {"pony_os_stat", ON_ALL}, {"pony_os_std_flush", ON_ALL},
  {"pony_os_std_print", ON_ALL}, {"pony_os_std_write", ON_ALL},
  {"pony_os_stderr", ON_ALL}, {"pony_os_stdin_setup", ON_ALL},
  {"pony_os_stdout", ON_ALL}, {"pony_os_stdout_setup", ON_ALL},
  {"pony_os_writev_max", ON_ALL}, {"ponyint_at_fdcwd", ON_POSIX},
  {"ponyint_at_removedir", ON_POSIX}, {"ponyint_cpu_tick", ON_ALL},
  {"ponyint_cpu_time", ON_ALL}, {"ponyint_formattime", ON_ALL},
  {"ponyint_gmtime", ON_ALL}, {"ponyint_hash_block", ON_ALL},
  {"ponyint_hash_block64", ON_ALL}, {"ponyint_o_cloexec", ON_ALL},
  {"ponyint_o_creat", ON_ALL}, {"ponyint_o_directory", ON_POSIX},
  {"ponyint_o_nofollow", ON_POSIX}, {"ponyint_o_nonblock", ON_POSIX},
  {"ponyint_o_rdonly", ON_ALL}, {"ponyint_o_rdwr", ON_ALL},
  {"ponyint_strtod", ON_ALL}, {"ponyint_strtof", ON_ALL},
  {"ponyint_timegm", ON_ALL}, {"internal.x86.cpuid", ON_ALL},
  {"internal.x86.rdtscp", ON_ALL},
  {"chmod", ON_POSIX}, {"chown", ON_POSIX}, {"close", ON_POSIX},
  {"closedir", ON_POSIX}, {"fchmod", ON_POSIX}, {"fchmodat", ON_POSIX},
  {"fchown", ON_POSIX}, {"fchownat", ON_POSIX}, {"fcntl", ON_POSIX},
  {"fdatasync", ON_POSIX}, {"fsync", ON_POSIX}, {"gettimeofday", ON_POSIX},
  {"ldexpf", ON_POSIX}, {"mkdir", ON_POSIX}, {"mkdirat", ON_POSIX},
  {"open", ON_POSIX}, {"openat", ON_POSIX}, {"read", ON_POSIX},
  {"renameat", ON_POSIX}, {"snprintf", ON_POSIX}, {"symlink", ON_POSIX},
  {"symlinkat", ON_POSIX}, {"unlinkat", ON_POSIX}, {"writev", ON_POSIX},
  {"ponyint_clock_gettime", ON_POSIX}, {"ponyint_futimes", ON_POSIX},
  {"ponyint_unix_fdopendir", ON_POSIX}, {"ponyint_unix_opendir", ON_POSIX},
  {"ponyint_unix_readdir", ON_POSIX}, {"ponyint_utimensat", ON_POSIX},
  {"ponyint_utimes", ON_POSIX},
  {"clock_gettime_nsec_np", ON_MACOS},
  {"__cap_rights_clear", ON_FREEBSD}, {"__cap_rights_get", ON_FREEBSD},
  {"__cap_rights_init", ON_FREEBSD}, {"__cap_rights_set", ON_FREEBSD},
  {"cap_enter", ON_FREEBSD}, {"cap_rights_contains", ON_FREEBSD},
  {"cap_rights_limit", ON_FREEBSD}, {"cap_rights_merge", ON_FREEBSD},
  {"cap_rights_remove", ON_FREEBSD},
  {"AdjustTokenPrivileges", ON_WINDOWS}, {"CloseHandle", ON_WINDOWS},
  {"CreateSymbolicLinkA", ON_WINDOWS}, {"FindClose", ON_WINDOWS},
  {"FindFirstFileA", ON_WINDOWS}, {"FindNextFileA", ON_WINDOWS},
  {"FlushFileBuffers", ON_WINDOWS}, {"GetCurrentProcess", ON_WINDOWS},
  {"GetLastError", ON_WINDOWS}, {"GetSystemTimeAsFileTime", ON_WINDOWS},
  {"LookupPrivilegeValueA", ON_WINDOWS}, {"OpenProcessToken", ON_WINDOWS},
  {"QueryPerformanceCounter", ON_WINDOWS},
  {"QueryPerformanceFrequency", ON_WINDOWS}, {"_chmod", ON_WINDOWS},
  {"_close", ON_WINDOWS}, {"_get_osfhandle", ON_WINDOWS},
  {"_mkdir", ON_WINDOWS}, {"_open", ON_WINDOWS}, {"_read", ON_WINDOWS},
  {"_rmdir", ON_WINDOWS}, {"_scprintf", ON_WINDOWS},
  {"_snprintf", ON_WINDOWS}, {"_unlink", ON_WINDOWS},
  {"_utime64", ON_WINDOWS}, {"_write", ON_WINDOWS}, {"scalbnf", ON_WINDOWS},
  {"pony_os_abs_path", ON_WINDOWS},
  {"ponyint_windows_find_data", ON_WINDOWS},
  {"ponyint_windows_find_data_free", ON_WINDOWS},
  {"ponyint_windows_readdir", ON_WINDOWS}
};

bool gengc_noncapturing_ffi(compile_t* c, const char* name)
{
  for(size_t i = 0; i < sizeof(noncapturing_ffi) / sizeof(noncapturing_ffi[0]);
    i++)
  {
    if(strcmp(name, noncapturing_ffi[i].name) != 0)
      continue;

    switch(noncapturing_ffi[i].platform)
    {
      case ON_ALL: return true;
      case ON_POSIX: return !target_is_windows(c->opt->triple);
      case ON_MACOS: return target_is_macosx(c->opt->triple);
      case ON_FREEBSD: return target_is_freebsd(c->opt->triple);
      case ON_WINDOWS: return target_is_windows(c->opt->triple);
    }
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

// True if a Pointer of this type, which must be reified, refers to memory that
// holds no reference. A trace of such a Pointer then keeps everything that the
// program can reach through it. A Pointer[None] can refer to anything.
static bool points_to_plain_data(compile_t* c, ast_t* type)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);
    if(unfolded == NULL)
      return false;
    bool plain = points_to_plain_data(c, unfolded);
    ast_free_unattached(unfolded);
    return plain;
  }

  if(!is_pointer(type))
    return false;

  ast_t* arg = ast_child(ast_childidx(type, 2));
  ast_t* opened = viewpoint_open_members(arg, NULL);
  ast_t* element = (opened != NULL) ? opened : arg;
  bool plain = !is_none(element) && !gentrace_needed(c, element);
  ast_free_unattached(opened);
  return plain;
}

bool gengc_borrowed_address(compile_t* c, ast_t* expr)
{
  token_id operand = ast_id(ast_child(expr));
  if(((operand != TK_VARREF) && (operand != TK_FVARREF)) ||
    !borrowed_ffi_argument(c, expr))
    return false;

  ast_t* type = deferred_reify(c->frame->reify, ast_type(expr), c->opt);
  bool plain = points_to_plain_data(c, type);
  ast_free_unattached(type);
  return plain;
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
  return false;
}

static bool local_only_borrowed(compile_t* c, ast_t* decl);

static bool borrowed_result(compile_t* c, ast_t* expr)
{
  if(borrowed_pointer(c, expr))
    return true;
  ast_t* parent = ast_parent(expr);
  if(ast_id(parent) != TK_ASSIGN || ast_childidx(parent, 1) != expr)
    return false;
  ast_t* left = ast_child(parent);
  return ast_id(left) == TK_LET &&
    local_only_borrowed(c, left);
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
  if(LLVMIsNull(value) || ((ast_id(type) == TK_NOMINAL) && !is_pointer(type) &&
    !is_nullable_pointer(type)))
    return;
  type = deferred_reify(c->frame->reify, type, c->opt);
  bool raw = (is_pointer(type) && !points_to_plain_data(c, type)) ||
    is_nullable_pointer(type);
  ast_free_unattached(type);
  if(raw && !borrowed_result(c, expr))
    gencall_runtime(c, "ponyint_gc_native_alias", NULL, 0, "");
}

// The first child of ast from child on that has generated code. The condition
// of a repeat has none if it can't be reached.
static ast_t* generated_child(ast_t* ast, ast_t* child)
{
  if((child != NULL) && repeat_in_unreached_cond(ast, child))
    return ast_sibling(child);

  return child;
}

typedef struct gc_method_facts_t
{
  // The declarations of the `let` locals with a read through which something
  // may keep the local's pointer.
  hashmap_t escaping;
  // The body has an `addressof` of a local variable.
  bool takes_local_address;
} gc_method_facts_t;

static bool same_decl(void* a, void* b)
{
  return a == b;
}

static void find_facts(compile_t* c, gc_method_facts_t* facts, ast_t* ast)
{
  if((ast_id(ast) == TK_LETREF) && !borrowed_pointer(c, ast))
  {
    void* decl = ast_data(ast);
    ponyint_hashmap_put(&facts->escaping, decl, ponyint_hash_ptr(decl),
      same_decl);
  } else if((ast_id(ast) == TK_ADDRESS) &&
    (ast_id(ast_child(ast)) == TK_VARREF)) {
    facts->takes_local_address = true;
  }

  for(ast_t* child = ast_child(ast); child != NULL;
    child = generated_child(ast, ast_sibling(child)))
    find_facts(c, facts, child);
}

static gc_method_facts_t* method_facts(compile_t* c, compile_frame_t* f)
{
  if(f->gc_facts == NULL)
  {
    f->gc_facts = POOL_ALLOC(gc_method_facts_t);
    ponyint_hashmap_init(&f->gc_facts->escaping, 0);
    f->gc_facts->takes_local_address = false;
    find_facts(c, f->gc_facts, ast_childidx(f->reify->ast, 7));
  }
  return f->gc_facts;
}

static bool local_only_borrowed(compile_t* c, ast_t* decl)
{
  size_t index = HASHMAP_UNKNOWN;
  return ponyint_hashmap_get(&method_facts(c, c->frame->function)->escaping,
    decl, ponyint_hash_ptr(decl), same_decl, &index) == NULL;
}

typedef struct gc_root_t
{
  // The object or the tuple, or the stack slot that holds it.
  LLVMValueRef value;
  bool is_slot;
  // For a root of a site, its index in what gcroots_live lists for the site.
  size_t live;
  LLVMTypeRef stored_type;
  // Not owned.
  ast_t* type;
  struct gc_root_t* next;
} gc_root_t;

static void free_roots(gc_root_t* roots)
{
  while(roots != NULL)
  {
    gc_root_t* next = roots->next;
    POOL_FREE(gc_root_t, roots);
    roots = next;
  }
}

static gc_root_t* push_root(gc_root_t* roots, LLVMValueRef value,
  bool is_slot, ast_t* type)
{
  gc_root_t* root = POOL_ALLOC(gc_root_t);
  root->value = value;
  root->is_slot = is_slot;
  root->live = 0;
  root->stored_type = is_slot ? LLVMGetAllocatedType(value) : LLVMTypeOf(value);
  root->type = type;
  root->next = roots;
  return root;
}

static LLVMValueRef load_root(compile_t* c, gc_root_t* root)
{
  return root->is_slot ?
    LLVMBuildLoad2(c->builder, root->stored_type, root->value, "") :
    root->value;
}

static bool traceable_slot(compile_t* c, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool traceable = traceable_slot(c, unfolded);
      ast_free_unattached(unfolded);
      return traceable;
    }
    case TK_NOMINAL:
      if(is_pointer(type))
        return points_to_plain_data(c, type);
      return !is_nullable_pointer(type) &&
        ast_id((ast_t*)ast_data(type)) != TK_STRUCT;
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* t = ast_child(type); t != NULL; t = ast_sibling(t))
      {
        if(!traceable_slot(c, t))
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
  if(!traceable_slot(c, type))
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

static gc_helper_root_t* fill_gc_helper_roots(compile_t* c, gc_root_t* roots,
  size_t count, gc_helper_root_t* stack_buf)
{
  pony_assert(count > 0);
  gc_helper_root_t* buf = (count <= GC_HELPER_STACK_ROOTS) ? stack_buf :
    (gc_helper_root_t*)ponyint_pool_alloc_size(
      count * sizeof(gc_helper_root_t));
  size_t i = 0;

  for(gc_root_t* r = roots; r != NULL; r = r->next, i++)
  {
    reach_type_t* t = reach_type(c->reach, r->type, c->opt);
    pony_assert(t != NULL);
    compile_type_t* ct = (compile_type_t*)t->c_type;
    buf[i].slot_type = r->stored_type;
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
  gc_root_t* roots)
{
  if(roots == NULL)
  {
    gencall_runtime(c, "ponyint_gc_finish", &trace_ctx, 1, "");
    return;
  }

  unsigned n = 1;
  for(gc_root_t* r = roots; r != NULL; r = r->next)
    n++;
  size_t root_count = n - 1;
  size_t bytes = n * sizeof(LLVMTypeRef);
  LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(bytes);
  size_t args_size = n * sizeof(LLVMValueRef);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(args_size);
  params[0] = c->ptr;
  args[0] = trace_ctx;
  unsigned i = 1;
  for(gc_root_t* r = roots; r != NULL; r = r->next, i++)
  {
    params[i] = r->stored_type;
    args[i] = borrow_root(c, load_root(c, r));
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
    for(gc_root_t* r = roots; r != NULL; r = r->next, i++)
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

// Builds the check for a collection. The builder is then in the block that runs
// if there is one. Sets resume to the block that runs afterwards.
static LLVMValueRef start_poll(compile_t* c, LLVMValueRef actor,
  LLVMBasicBlockRef* resume)
{
  compile_frame_t* f = c->frame->function;
  LLVMValueRef args[] = {codegen_ctx(c),
    f->gc_parent != NULL ? f->gc_parent : LLVMConstNull(c->ptr), actor};
  LLVMValueRef trace_ctx = gencall_runtime(c, "ponyint_gc_poll", args, 3, "");
  LLVMBasicBlockRef marking = codegen_block(c, "gc_trace");
  *resume = codegen_block(c, "gc_resume");
  LLVMBuildCondBr(c->builder, LLVMBuildIsNotNull(c->builder, trace_ctx, ""),
    marking, *resume);
  LLVMPositionBuilderAtEnd(c->builder, marking);
  return trace_ctx;
}

// A point where the collector can run. gengc_finish gives it its roots.
typedef struct gc_site_t
{
  // Its index in the function's gcroots_t.
  size_t index;
  // The method that a collecting call calls, and the name that the call uses. m
  // is NULL if this is a poll.
  reach_type_t* t;
  reach_method_t* m;
  const char* method_name;
  // The method returns after this call, which gets no frame record.
  bool tail;
  // For a tail call, the slot of what the called copy keeps alive, or NULL.
  LLVMValueRef kept_slot;
  // The condition for this call to run in place of an ordinary one, or NULL.
  LLVMValueRef has_stack;
  // Set by gengc_finish.
  bool refused;
  gc_root_t* roots;
  struct gc_site_t* next;
} gc_site_t;

static gc_site_t* add_site(compile_t* c, LLVMValueRef call)
{
  compile_frame_t* f = c->frame->function;
  gc_site_t* site = POOL_ALLOC(gc_site_t);
  memset(site, 0, sizeof(gc_site_t));
  site->index = gcroots_add_site(f->gc_roots, call);
  site->next = f->gc_sites;
  f->gc_sites = site;
  return site;
}

// Whether f is a collecting dispatch, if f can collect. Of the functions that
// collect, only a dispatch has no method.
static bool is_dispatch(compile_frame_t* f)
{
  return f->reach_method == NULL;
}

// The actor that a poll here needs. A collecting dispatch looks it up at each
// poll and not in the entry block, because an arm of a .gc.tail_dispatch that
// calls a recursive copy usually doesn't poll.
static LLVMValueRef poll_actor(compile_t* c)
{
  if(!is_dispatch(c->frame->function))
    return gc_actor(c);

  LLVMValueRef ctx = codegen_ctx(c);
  return gencall_runtime(c, PONY_GC_ACTOR_NAME, &ctx, 1, "");
}

static void add_poll(compile_t* c)
{
  LLVMBasicBlockRef resume;
  LLVMValueRef call = start_poll(c, poll_actor(c), &resume);
  LLVMBuildBr(c->builder, resume);
  LLVMPositionBuilderAtEnd(c->builder, resume);
  add_site(c, call);
}

void gengc_free_frame(compile_frame_t* frame)
{
  if(frame->gc_facts != NULL)
  {
    ponyint_hashmap_destroy(&frame->gc_facts->escaping, NULL);
    POOL_FREE(gc_method_facts_t, frame->gc_facts);
  }

  while(frame->gc_sites != NULL)
  {
    gc_site_t* next = frame->gc_sites->next;
    free_roots(frame->gc_sites->roots);
    POOL_FREE(gc_site_t, frame->gc_sites);
    frame->gc_sites = next;
  }

  gcroots_free(frame->gc_roots);
}

static bool is_value(LLVMValueRef value)
{
  return (value != NULL) && (value != GEN_NOVALUE) && (value != GEN_NOTNEEDED);
}

LLVMValueRef gengc_value(compile_t* c, LLVMValueRef value, ast_t* expr)
{
  gcroots_t* roots = c->frame->function->gc_roots;
  if((roots == NULL) || !is_value(value) || (ast_type(expr) == NULL))
    return value;

  // The type of expr holds only from here on.
  return gcroots_set_type(roots, c->builder, value, ast_type(expr),
    c->frame->reify, expr, false);
}

LLVMValueRef gengc_take_address(compile_t* c, LLVMValueRef slot)
{
  gcroots_t* roots = c->frame->function->gc_roots;
  return (roots != NULL) ? gcroots_take_address(roots, c->builder, slot) : slot;
}

LLVMValueRef gengc_chain_result(compile_t* c, LLVMValueRef receiver)
{
  gcroots_t* roots = c->frame->function->gc_roots;
  if(roots == NULL)
    return receiver;

  return gcroots_new_name(roots, c->builder, receiver);
}

LLVMValueRef gengc_reified_value(compile_t* c, LLVMValueRef value, ast_t* type)
{
  gcroots_t* roots = c->frame->function->gc_roots;
  if((roots == NULL) || !is_value(value) ||
    !gengc_contains_pointer(LLVMTypeOf(value)))
    return value;

  // type can be one that deferred_reify_for_check returned. The collector needs
  // the type that value is stored as.
  ast_t* stored = ast_dup(type);
  type_use_storage(&stored, c->opt);
  return gcroots_set_type(roots, c->builder, value, stored, NULL, NULL, true);
}

LLVMValueRef gengc_new_value(compile_t* c, LLVMValueRef value, ast_t* type)
{
  gcroots_t* roots = c->frame->function->gc_roots;
  if((roots == NULL) || !is_value(value))
    return value;

  value = gcroots_new_name(roots, c->builder, value);
  return gengc_reified_value(c, value, type);
}

LLVMValueRef gengc_owned_value(compile_t* c, LLVMValueRef value, ast_t* type)
{
  if((c->frame->function->gc_roots == NULL) || !is_value(value) ||
    !gengc_contains_pointer(LLVMTypeOf(value)))
    return value;

  value = gcroots_new_name(c->frame->function->gc_roots, c->builder, value);
  ast_t* owned = consume_type(type, TK_NONE, true, NULL, c->opt);
  // Without a type, gengc_finish refuses each site where value is live.
  if(owned == NULL)
    return value;

  value = gengc_reified_value(c, value, owned);
  ast_free_unattached(owned);
  return value;
}

// The static type of `this` in the body of m, a function of t. In a `fun tag`,
// it can be another actor's object, also if m->cap isn't `tag`.
static ast_t* this_type(reach_type_t* t, reach_method_t* m)
{
  bool is_tag = ast_id(ast_child(m->fun->ast)) == TK_TAG;
  return replace_cap_and_ephemeral(t->ast, is_tag ? TK_TAG : m->cap, TK_NONE);
}

LLVMValueRef gengc_owned_receiver(compile_t* c, LLVMValueRef value,
  reach_type_t* t, reach_method_t* m)
{
  ast_t* type = this_type(t, m);
  value = gengc_owned_value(c, value, type);
  ast_free_unattached(type);
  return value;
}

void gengc_not_root(compile_t* c, LLVMValueRef value)
{
  gcroots_t* roots = c->frame->function->gc_roots;
  if(roots != NULL)
    gcroots_add_not_root(roots, value);
}

void gengc_local(compile_t* c, ast_t* decl, LLVMValueRef slot)
{
  gcroots_t* roots = c->frame->function->gc_roots;
  if(roots == NULL)
    return;

  gcroots_add_slot(roots, slot, ast_type(ast_child(decl)), c->frame->reify,
    false);
}

LLVMValueRef gengc_param(compile_t* c, const char* name, unsigned index)
{
  LLVMValueRef param = LLVMGetParam(codegen_fun(c), index);
  if((c->frame->function->gc_roots == NULL) ||
    !gengc_contains_pointer(LLVMTypeOf(param)))
    return param;

  LLVMValueRef slot = codegen_getlocal(c, name, NULL);
  pony_assert(slot != NULL);
  LLVMValueRef value = LLVMBuildLoad2(c->builder, LLVMGetAllocatedType(slot),
    slot, "");
  if(LLVMTypeOf(value) == LLVMTypeOf(param))
    return value;

  // A tuple with a Bool is stored in another form. `this` is never such a
  // tuple.
  pony_assert(index > 0);
  reach_method_t* m = c->frame->function->reach_method;
  return gen_assign_cast(c, LLVMTypeOf(param), value,
    m->params[index - 1].type->ast_cap);
}

void gengc_start_function(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  compile_frame_t* f = c->frame;
  pony_assert(f->is_function);
  if(m->noalloc)
    return;

  f->gc_roots = gcroots_new();
  gcroots_add_slot(f->gc_roots, codegen_getlocal(c, c->str_this, NULL),
    this_type(t, m), NULL, true);

  for(ast_t* param = ast_child(ast_childidx(f->reify->ast, 3)); param != NULL;
    param = ast_sibling(param))
  {
    LLVMValueRef slot = codegen_getlocal(c, ast_name(ast_child(param)), NULL);
    pony_assert(slot != NULL);
    gcroots_add_slot(f->gc_roots, slot, ast_childidx(param, 1), f->reify,
      false);
  }
}

void gengc_start_dispatch(compile_t* c, LLVMValueRef parent)
{
  compile_frame_t* f = c->frame;
  pony_assert(f->is_function && is_dispatch(f));
  f->gc_roots = gcroots_new();
  f->gc_parent = parent;
}

// False if the current function doesn't collect, or if a field is consumed and
// not yet assigned again.
static bool can_collect_here(compile_t* c)
{
  compile_frame_t* f = c->frame->function;
  return (f->gc_roots != NULL) && !f->gc_field_consumed;
}

bool gengc_poll(compile_t* c)
{
  if(!can_collect_here(c))
    return false;

  add_poll(c);
  return true;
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

// True if ast allocates nothing, except to box a value, can't raise an error,
// and reads no receiver, parameter or local variable that the collector has to
// know about, other than the local that result declares. readable, if it isn't
// NULL, is the name of a parameter or `this`, which ast can read too.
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

// True if assignment gives the previous value of a local, and something uses
// it.
static bool gives_old_local(compile_t* c, ast_t* assignment)
{
  return (ast_id(ast_child(assignment)) == TK_VARREF) &&
    is_result_needed(assignment, c->opt);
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
      if(gives_old_local(c, next) ||
        !needs_no_frame(c, value, result, readable))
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
// code that runs in between can read too.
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
        if((result == NULL) || gives_old_local(c, parent) ||
          !polls_with_local(c, result))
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
      case TK_IFTYPE_SET:
        ast = parent;
        break;

      case TK_IFTYPE:
        if(ast != ast_childidx(parent, 2))
          return false;
        ast = ast_parent(parent);
        break;

      case TK_CASE:
        if(ast != ast_childidx(parent, 2))
          return false;
        ast = ast_parent(ast_parent(parent));
        break;

      case TK_MATCH:
        if(ast != ast_childidx(parent, 2))
          return false;
        ast = parent;
        break;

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
    add_poll(c);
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

// Adds the attribute that name names to call. If it calls a collecting
// dispatch, the calls in there to recursive collecting copies get the attribute
// too, if they end an arm. Those come directly before a return, which LLVM
// needs for a jump. A call that evaluates a default argument doesn't.
static void mark_call(compile_t* c, LLVMValueRef call, bool dispatch,
  const char* name)
{
  LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context, name,
    (unsigned)strlen(name), "", 0);
  LLVMAddCallSiteAttribute(call, LLVMAttributeFunctionIndex, attr);
  if(!dispatch)
    return;

  // A copy that isn't recursive doesn't poll before it returns, so a call to it
  // can go to an ordinary method. It isn't in the caller's cycle either. A
  // recursive copy that evaluates a default argument can be in that cycle. The
  // call to it gets no attribute: it can't be a jump, because the dispatch
  // still has to call the target, and the rest of the arm polls.
  LLVMValueRef fun = LLVMGetCalledValue(call);
  for(LLVMBasicBlockRef block = LLVMGetFirstBasicBlock(fun); block != NULL;
    block = LLVMGetNextBasicBlock(block))
  {
    for(LLVMValueRef inst = LLVMGetFirstInstruction(block); inst != NULL;
      inst = LLVMGetNextInstruction(inst))
    {
      if((LLVMIsACallInst(inst) != NULL) &&
        (LLVMIsAReturnInst(LLVMGetNextInstruction(inst)) != NULL) &&
        (LLVMIsAFunction(LLVMGetCalledValue(inst)) != NULL) &&
        (LLVMGetStringAttributeAtIndex(LLVMGetCalledValue(inst),
          LLVMAttributeFunctionIndex, PONY_ATTR_GC_NEEDS_POLL,
          sizeof(PONY_ATTR_GC_NEEDS_POLL) - 1) != NULL))
        LLVMAddCallSiteAttribute(inst, LLVMAttributeFunctionIndex, attr);
    }
  }
}

LLVMValueRef gengc_dispatch_poll(compile_t* c, LLVMValueRef value,
  reach_method_t* m)
{
  ast_t* type = result_type(c, m);
  value = gengc_owned_value(c, value, type);
  ast_free_unattached(type);
  add_poll(c);
  return value;
}

// value is the result of a cast to `type`, a type in the current method. If the
// cast boxed a value, this gives the box its static type. Returns the value to
// use from here on.
static LLVMValueRef set_box_type(compile_t* c, LLVMValueRef value, ast_t* type)
{
  compile_frame_t* f = c->frame->function;
  if((f->gc_roots == NULL) || !is_value(value) ||
    gcroots_has_type(f->gc_roots, value))
    return value;

  ast_t* reified = deferred_reify(c->frame->reify, type, c->opt);
  value = gengc_reified_value(c, value, reified);
  ast_free_unattached(reified);
  return value;
}

LLVMValueRef gengc_exit_poll(compile_t* c, LLVMValueRef value, ast_t* expr,
  ast_t* type)
{
  compile_frame_t* f = c->frame->function;
  if(!f->gc_recursive_copy)
    return value;

  if((expr != NULL) && branches_polled(c, expr))
    return value;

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
    return value;
  }

  if((expr == NULL) || is_result_needed(expr, c->opt))
    value = set_box_type(c, value,
      (type != NULL) ? type : ast_childidx(f->reify->ast, 4));

  add_poll(c);
  return value;
}

void gengc_start_copy(compile_t* c, reach_method_t* m)
{
  // A recursive method may have no loop to poll in, so it polls on entry
  // and, through gengc_exit_poll, before it returns.
  bool recursive = gengc_method_recursive(m);
  c->frame->function->gc_recursive_copy = recursive;
  if(recursive)
    add_poll(c);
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

// Gives call, a collecting call, a record of the caller's roots.
static void add_frame_record(compile_t* c, LLVMValueRef call,
  gc_root_t* roots)
{
  unsigned n = 2;
  for(gc_root_t* r = roots; r != NULL; r = r->next)
    n++;
  size_t bytes = n * sizeof(LLVMTypeRef);
  LLVMTypeRef* fields = (LLVMTypeRef*)ponyint_pool_alloc_size(bytes);
  fields[0] = c->ptr;
  fields[1] = c->ptr;
  unsigned index = 2;
  for(gc_root_t* r = roots; r != NULL; r = r->next)
    fields[index++] = r->stored_type;
  LLVMTypeRef type = LLVMStructTypeInContext(c->context, fields, n, false);
  ponyint_pool_free_size(bytes, fields);
  size_t root_count = n - 2;
  LLVMValueRef frame = entry_alloca(c, type, "gc_frame");
  gc_helper_root_t stack_roots[GC_HELPER_STACK_ROOTS];
  gc_helper_root_t* lookup_roots = fill_gc_helper_roots(c, roots, root_count,
    stack_roots);
  size_t helper_index = HASHMAP_UNKNOWN;
  LLVMValueRef trace = find_gc_helper(c, GC_HELPER_TRACE_FRAME, lookup_roots,
    root_count, &helper_index);
  if(trace == NULL)
  {
    trace = LLVMAddFunction(c->module, "gc_trace_frame", c->trace_fn);
    LLVMSetLinkage(trace, LLVMPrivateLinkage);
    LLVMSetUnnamedAddress(trace, LLVMGlobalUnnamedAddr);
    cache_gc_helper(c, GC_HELPER_TRACE_FRAME, lookup_roots, root_count,
      helper_index, trace);
    codegen_startfun(c, trace, NULL, NULL, NULL, false);
    LLVMValueRef ctx = LLVMGetParam(trace, 0);
    LLVMValueRef record = LLVMGetParam(trace, 1);
    index = 2;
    for(gc_root_t* r = roots; r != NULL; r = r->next)
    {
      LLVMValueRef field = frame_slot(c, type, record, index++);
      trace_value(c, ctx, LLVMBuildLoad2(c->builder, r->stored_type, field, ""),
        r->type);
    }
    LLVMBuildRetVoid(c->builder);
    codegen_finishfun(c);
  }
  free_gc_helper_lookup_roots(lookup_roots, stack_roots, root_count);

  // The builder takes the debug location of the call from it.
  LLVMPositionBuilderBefore(c->builder, call);
  LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);
  unsigned parent = LLVMGetNumArgOperands(call) - 1;
  gencall_lifetime_start(c, frame);
  LLVMBuildStore(c->builder, LLVMGetOperand(call, parent),
    frame_slot(c, type, frame, 0));
  LLVMBuildStore(c->builder, trace, frame_slot(c, type, frame, 1));
  index = 2;
  for(gc_root_t* r = roots; r != NULL; r = r->next)
    LLVMBuildStore(c->builder, borrow_root(c, load_root(c, r)),
      frame_slot(c, type, frame, index++));

  LLVMValueRef record = frame;
  if(c->opt->release && target_is_linux(c->opt->triple) &&
    target_is_x86(c->opt->triple) && !target_is_ilp32(c->opt->triple) &&
    native_signature(LLVMGetCalledValue(call)) &&
    native_signature(codegen_fun(c)))
  {
    LLVMMetadataRef fields_md[] = {LLVMValueAsMetadata(trace),
      LLVMValueAsMetadata(LLVMConstInt(c->i32, n, false))};
    LLVMMetadataRef layout = LLVMMDNodeInContext2(c->context, fields_md, 2);
    LLVMSetMetadata(call, LLVMGetMDKindIDInContext(c->context,
      PONY_MD_GC_FRAME, sizeof(PONY_MD_GC_FRAME) - 1),
      LLVMMetadataAsValue(c->context, layout));

    // The link-time choice can replace this address with a tagged frame
    // pointer. Earlier optimizers must not infer alignment from the alloca.
    LLVMTypeRef fn = LLVMFunctionType(c->ptr, &c->ptr, 1, false);
    LLVMValueRef identity = LLVMGetInlineAsm(fn, "", 0, "=r,0", 4,
      false, false, LLVMInlineAsmDialectATT, false);
    record = LLVMBuildCall2(c->builder, fn, identity, &frame, 1, "gc_record");
    LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
      PONY_ATTR_GC_RECORD, sizeof(PONY_ATTR_GC_RECORD) - 1, "", 0);
    LLVMAddCallSiteAttribute(record, LLVMAttributeFunctionIndex, attr);
  }

  LLVMSetOperand(call, parent, record);
  LLVMPositionBuilderBefore(c->builder, LLVMGetNextInstruction(call));
  LLVMSetCurrentDebugLocation2(c->builder, location);
  gencall_lifetime_end(c, frame);
}

// True if type holds an iso that the current actor may have given away, and
// that the collector would read. It doesn't read what an iso! refers to. If
// owned is true, the actor still owns each iso^ in it.
static bool holds_lost_iso(ast_t* type, bool owned)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      token_id eph = ast_id(ast_childidx(type, 4));
      return (ast_id(ast_childidx(type, 3)) == TK_ISO) &&
        (eph != TK_ALIASED) && (!owned || (eph != TK_EPHEMERAL));
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool holds = (unfolded == NULL) || holds_lost_iso(unfolded, owned);
      ast_free_unattached(unfolded);
      return holds;
    }

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(holds_lost_iso(child, owned))
          return true;
      }
      return false;

    default:
      return false;
  }
}

// True if the current actor still owns, at site, each object that live holds as
// an iso^. index is that of live in what gcroots_live lists for site. The actor
// owned the object when the expression gave it, and still does if nothing has
// used the value, because giving the object away is a use. For example, a guard
// can consume what a pattern captured from the operand of a `match`, and the
// next case uses the operand again.
static bool is_owned(compile_t* c, gc_site_t* site, size_t index,
  gcroots_live_t* live)
{
  if(gcroots_used_before(c->frame->gc_roots, site->index, index))
    return false;

  // This is always so in a collecting dispatch, which has no reify.
  if(live->expr == NULL)
    return true;

  // The result of a behavior or a constructor has a consumed type, but the
  // compiler doesn't consume the variables in it.
  ast_t* method = c->frame->reify->ast;
  if(ast_id(method) == TK_FUN)
    return true;

  return !is_method_result(ast_childidx(method, 7), live->expr);
}

// Adds what is live after site to its roots. Returns false if something can't
// be traced.
static bool find_roots(compile_t* c, gc_site_t* site)
{
  gcroots_t* g = c->frame->gc_roots;
  if(gcroots_has_unknown(g, site->index))
    return false;

  size_t count = gcroots_live_count(g, site->index);
  for(size_t i = 0; i < count; i++)
  {
    gcroots_live_t live = gcroots_live(g, c->opt, site->index, i);
    if((site->kept_slot != NULL) && (live.value == site->kept_slot))
      continue;

    ast_t* type = live.type;
    root_need_t need = root_need(c, type);
    if(need == ROOT_NOT_NEEDED)
      continue;

    bool may_be_lost = !live.is_slot && holds_lost_iso(type, false);
    // A variable that is read later hasn't been consumed.
    if(may_be_lost && gcroots_kept_by_slot(g, site->index, i))
      continue;

    reach_type_t* t = reach_type(c->reach, type, c->opt);
    compile_type_t* c_t = (t != NULL) ? (compile_type_t*)t->c_type : NULL;
    LLVMTypeRef stored = live.is_slot ? LLVMGetAllocatedType(live.value) :
      LLVMTypeOf(live.value);
    bool ok = (need == ROOT_NEEDED) && (c_t != NULL) &&
      ((stored == c_t->use_type) || (stored == c_t->mem_type)) &&
      (!may_be_lost || !holds_lost_iso(type, is_owned(c, site, i, &live)));

    if(!ok)
      return false;

    site->roots = push_root(site->roots, live.value, live.is_slot, type);
    site->roots->live = i;
  }

  // A tail call has no frame record.
  return !site->tail || (site->roots == NULL);
}

static void remove_poll(LLVMValueRef call, compile_t* c)
{
  LLVMValueRef branch = LLVMGetBasicBlockTerminator(
    LLVMGetInstructionParent(call));
  LLVMValueRef test = LLVMGetCondition(branch);
  LLVMBasicBlockRef marking = LLVMGetSuccessor(branch, 0);
  LLVMBasicBlockRef resume = LLVMGetSuccessor(branch, 1);
  LLVMValueRef actor = LLVMGetOperand(call, 2);
  LLVMPositionBuilderBefore(c->builder, branch);
  LLVMBuildBr(c->builder, resume);
  LLVMInstructionEraseFromParent(branch);
  LLVMInstructionEraseFromParent(test);
  LLVMInstructionEraseFromParent(call);
  // In a collecting dispatch, each poll has its own call that gets the actor.
  if(is_dispatch(c->frame))
    LLVMInstructionEraseFromParent(actor);
  LLVMDeleteBasicBlock(marking);
}

static void make_ordinary(compile_t* c, gc_site_t* site, LLVMValueRef call)
{
  unsigned n = LLVMGetNumArgOperands(call) - 1;
  size_t bytes = n * sizeof(LLVMValueRef);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(bytes);
  for(unsigned i = 0; i < n; i++)
    args[i] = LLVMGetOperand(call, i);

  LLVMPositionBuilderBefore(c->builder, call);
  LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);
  LLVMBasicBlockRef block = LLVMGetInstructionParent(call);
  LLVMBasicBlockRef rest = gcroots_split_block(call);
  LLVMPositionBuilderAtEnd(c->builder, block);
  LLVMSetCurrentDebugLocation2(c->builder, location);
  LLVMValueRef result = gencall_ordinary(c, site->t, site->m,
    site->method_name, args, n);
  LLVMBuildBr(c->builder, rest);
  ponyint_pool_free_size(bytes, args);

  // A copy that returns `None` returns nothing, and nothing uses the call.
  if(LLVMGetFirstUse(call) != NULL)
    LLVMReplaceAllUsesWith(call, result);
  LLVMInstructionEraseFromParent(call);
}

static void add_poll_roots(compile_t* c, LLVMValueRef call, gc_root_t* roots)
{
  LLVMBasicBlockRef marking = LLVMGetSuccessor(LLVMGetBasicBlockTerminator(
    LLVMGetInstructionParent(call)), 0);
  LLVMValueRef branch = LLVMGetBasicBlockTerminator(marking);
  LLVMBasicBlockRef resume = LLVMGetSuccessor(branch, 0);
  LLVMPositionBuilderBefore(c->builder, branch);
  LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);
  LLVMInstructionEraseFromParent(branch);
  LLVMPositionBuilderAtEnd(c->builder, marking);
  LLVMSetCurrentDebugLocation2(c->builder, location);
  finish_with_roots(c, call, roots);
  LLVMBuildBr(c->builder, resume);
}

void gengc_finish(compile_t* c)
{
  compile_frame_t* f = c->frame;
  gcroots_t* g = f->gc_roots;
  if(g == NULL)
    return;

  pony_assert(f->is_function);
  if(f->gc_sites == NULL)
  {
    gcroots_drop_names(g);
    return;
  }

  if(f->ctx != NULL)
    gcroots_add_not_root(g, f->ctx);
  if(f->gc_actor != NULL)
    gcroots_add_not_root(g, f->gc_actor);
  if(f->gc_parent != NULL)
    gcroots_add_not_root(g, f->gc_parent);
  gcroots_analyse(g, f->fun);

  for(gc_site_t* site = f->gc_sites; site != NULL; site = site->next)
    site->refused = (gcroots_site_call(g, site->index) != NULL) &&
      !find_roots(c, site);

  for(gc_site_t* site = f->gc_sites; site != NULL; site = site->next)
  {
    if(!site->refused)
      continue;

    LLVMValueRef call = gcroots_site_call(g, site->index);
    if(site->has_stack != NULL)
    {
      // Always make the ordinary call, as if too little of the stack were left.
      LLVMReplaceAllUsesWith(site->has_stack, LLVMConstInt(c->i1, 0, false));
      LLVMInstructionEraseFromParent(site->has_stack);
      if(LLVMGetFirstUse(call) != NULL)
        LLVMReplaceAllUsesWith(call, LLVMGetPoison(LLVMTypeOf(call)));
      LLVMInstructionEraseFromParent(call);
    }
    else if(site->m != NULL)
      make_ordinary(c, site, call);
    else
      remove_poll(call, c);
  }

  for(gc_site_t* site = f->gc_sites; site != NULL; site = site->next)
  {
    LLVMValueRef call = gcroots_site_call(g, site->index);
    if((call == NULL) || site->refused)
      continue;

    // make_ordinary can have replaced the value of a root.
    for(gc_root_t* root = site->roots; root != NULL; root = root->next)
      root->value = gcroots_live(g, c->opt, site->index, root->live).value;

    if(site->m == NULL)
      add_poll_roots(c, call, site->roots);
    else if(site->roots != NULL)
      add_frame_record(c, call, site->roots);
  }

  gcroots_drop_names(g);

  if((f->gc_actor != NULL) && (LLVMGetFirstUse(f->gc_actor) == NULL))
    LLVMInstructionEraseFromParent(f->gc_actor);
}

static bool is_number_or_none(pass_opt_t* opt, deferred_reification_t* reify,
  ast_t* expr)
{
  ast_t* type = ast_type(expr);
  if((type == NULL) || is_typecheck_error(type))
    return false;
  type = deferred_reify(reify, type, opt);
  bool ok = is_machine_word(type) || is_none(type);
  ast_free_unattached(type);
  return ok;
}

// True if all that expr does is compute with numbers that it gets from locals,
// parameters and fields. It can loop, but not allocate, not even to box a
// number.
static bool only_computes(pass_opt_t* opt, deferred_reification_t* reify,
  ast_t* expr)
{
  switch(ast_id(expr))
  {
    case TK_INT:
    case TK_FLOAT:
    case TK_TRUE:
    case TK_FALSE:
    case TK_LETREF:
    case TK_VARREF:
    case TK_PARAMREF:
    case TK_LET:
    case TK_VAR:
      return is_number_or_none(opt, reify, expr);

    case TK_NONE:
      return true;

    case TK_FVARREF:
    case TK_FLETREF:
      return (ast_id(ast_child(expr)) == TK_THIS) &&
        is_number_or_none(opt, reify, expr);

    case TK_CALL:
    {
      if(gencall_creates_primitive(opt, expr))
        return is_number_or_none(opt, reify, expr);

      AST_GET_CHILDREN(expr, postfix, positional, named, question);
      return gencall_is_inline(opt, reify, expr) &&
        (ast_id(question) != TK_QUESTION) &&
        only_computes(opt, reify, ast_child(postfix)) &&
        only_computes(opt, reify, positional);
    }

    case TK_ASSIGN:
    case TK_IF:
    case TK_WHILE:
    case TK_REPEAT:
      if(is_result_needed(expr, opt) && !is_number_or_none(opt, reify, expr))
        return false;
      break;

    case TK_SEQ:
    case TK_POSITIONALARGS:
      break;

    default:
      return false;
  }

  for(ast_t* child = ast_child(expr); child != NULL; child = ast_sibling(child))
  {
    if(!only_computes(opt, reify, child))
      return false;
  }
  return true;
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
  // A method that only computes doesn't need to collect, even if it loops.
  ast_t* body = ast_childidx(m->fun->ast, 7);
  ast_t* result = m->result->ast;
  return !((is_machine_word(result) || is_none(result)) &&
    only_computes(c->opt, m->fun, body));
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
// gengc_call and gencall_gc_dispatch can choose, and the methods that evaluate
// default arguments in a dispatch. It also includes targets of calls that end
// up as ordinary calls, such as calls whose roots can't be traced.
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
      reach_method_t* concrete = gencall_gc_concrete(c, sub, e->method);
      if(concrete == NULL)
        continue;

      for(size_t p = 0; p < concrete->param_count; p++)
      {
        reach_method_t* default_arg = gencall_gc_default(e->method, concrete,
          p);
        if((default_arg != NULL) && base_eligible(c, sub, default_arg))
          list = push_node(list, sub, default_arg);
      }

      concrete = reach_method_canonical(concrete);
      if(base_eligible(c, sub, concrete))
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

// True if the value of call, a chained call, is its receiver and is needed.
static bool gives_receiver(compile_t* c, ast_t* call)
{
  token_id ref = ast_id(ast_child(call));
  return ((ref == TK_FUNCHAIN) || (ref == TK_BECHAIN)) &&
    is_result_needed(call, c->opt);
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

static bool is_recursive(compile_t* c, reach_method_t* m)
{
  (void)c;
  return gengc_method_recursive(m);
}

static compile_method_t* current_method(compile_t* c)
{
  return (compile_method_t*)reach_method_canonical(
    c->frame->function->reach_method)->c_method;
}

// True if m can call the current method, directly or not.
static bool is_in_cycle(compile_t* c, reach_method_t* m)
{
  m = reach_method_canonical(m);
  return ((compile_method_t*)m->c_method)->gc_cycle ==
    current_method(c)->gc_cycle;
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

// True if value is what the current method got as the LLVM parameter own.
static bool is_own_param(LLVMValueRef value, LLVMValueRef own)
{
  if(value == own)
    return true;

  LLVMValueRef slot = gcroots_loaded_from(value);
  if(slot == NULL)
    return false;

  // name_param stores each parameter in its slot, and nothing else writes
  // there.
  for(LLVMUseRef use = LLVMGetFirstUse(own); use != NULL;
    use = LLVMGetNextUse(use))
  {
    LLVMValueRef store = LLVMGetUser(use);
    if((LLVMIsAStoreInst(store) != NULL) &&
      (LLVMGetOperand(store, 1) == slot))
      return true;
  }
  return false;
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
      (!x86 || (registers <= register_count(c)) ||
        (is_own_param(args[i], own) &&
        (LLVMGetTypeKind(type) != LLVMStructTypeKind)));
  }
  return fits || (registers + 1 <= register_count(c));
}

// True if the arguments of m's collecting copy are all in registers. False if
// that's not known.
static bool fits_registers(compile_t* c, reach_method_t* m)
{
  // The receiver and the parent frame.
  size_t registers = 2;
  for(size_t i = 0; i < m->param_count; i++)
    registers += argument_registers(c,
      ((compile_type_t*)m->params[i].type->c_type)->use_type);
  return registers <= register_count(c);
}

// True if a collecting dispatch for m can end with a jump to target's
// collecting copy, if its caller's call can be a jump.
static bool arm_can_jump(compile_t* c, reach_method_t* m,
  reach_method_t* target)
{
  // A copy with more parameters than the dispatch can need more stack space for
  // its arguments than the dispatch's caller has. On every platform, LLVM makes
  // no jump then.
  if(reach_fills_defaults(m, target) && !fits_registers(c, target))
    return false;

  // After a copy that returns nothing, a dispatch that returns a value would
  // have to return `None`.
  return genfun_gc_returns_nothing(m) || !genfun_gc_returns_nothing(target);
}

reach_method_t* gengc_arm_copy(compile_t* c, reach_type_t* sub,
  reach_method_t* m)
{
  reach_method_t* target = gencall_gc_concrete(c, sub, m);
  if((target == NULL) || !gengc_method_has_copy(c, sub, target))
    return NULL;

  // If the call to a recursive copy isn't a jump, each level of the recursion
  // keeps a stack frame, and no recursion through the dispatch can be a jump:
  // can_jump is false, and the callers check the stack. That usually costs
  // nothing if target has only the parameters of the whole abstract method. The
  // other targets have them too, so none of them can be a jump. If target has
  // more, the others can still be jumps. So this arm calls the ordinary method.
  if((target->param_count > m->whole_count) && gengc_method_recursive(target) &&
    !arm_can_jump(c, m, target))
    return NULL;
  return target;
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
    reach_method_t* target = gengc_arm_copy(c, sub, m);
    if((target != NULL) && test(c, reach_method_canonical(target)))
      return true;
  }
  return false;
}

// True if t is concrete, or if a collecting dispatch for (t, m) can jump to
// each copy that can call the current method. If it can't, a recursion only
// collects while enough of the stack is left. With more subtypes than
// GUARDED_DEVIRT_MAX, each level of an ordinary recursion also keeps a frame.
static bool arms_can_jump(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  if(gencall_is_concrete(t))
    return true;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;
  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    reach_method_t* target = gengc_arm_copy(c, sub, m);
    if((target != NULL) && is_in_cycle(c, target) &&
      !arm_can_jump(c, m, target))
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
  if(!c->opt->release || method_facts(c, f)->takes_local_address)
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

  if(!arms_can_jump(c, t, m))
    return false;

  return (genfun_gc_returns_nothing(f->reach_method) ||
    returns_result(c, site, m)) && arguments_allow_jump(c, args, n);
}

LLVMValueRef gengc_call(compile_t* c, ast_t* site, reach_type_t* t,
  reach_method_t* m, const char* method_name, LLVMValueRef* args, unsigned n)
{
  compile_frame_t* f = c->frame->function;
  // Reach records the calls that a method's body makes. It records none for a
  // forwarding method or a collecting dispatch. Their frames have no
  // reach_method.
  pony_assert((f->reach_method == NULL) || !gencall_gc_routable(t, m) ||
    gengc_call_recorded(c, t, m));
  if(!can_collect_here(c) || !gencall_gc_routable(t, m))
    return NULL;
  reach_method_t* called = m;
  if(gencall_is_concrete(t))
  {
    m = reach_method_canonical(m);
    if(!gengc_method_has_copy(c, t, m))
      return NULL;
  }
  bool tail = false;
  // In a collecting dispatch, this call evaluates a default argument. If the
  // method that does so is recursive, the recursion can come back to the
  // dispatch, whose stack frame stays.
  pony_assert(!is_dispatch(f) || gencall_is_concrete(t));
  bool recursive = is_dispatch(f) ? gengc_method_recursive(m) :
    (f->gc_recursive_copy && can_run(c, t, m, is_in_cycle));
  const char* kept = NULL;
  // A partial call checks for an error after it, so it can't be a jump.
  if((site != NULL) && f->gc_recursive_copy &&
    !((compile_method_t*)m->c_method)->is_partial)
  {
    reach_method_t* current = f->reach_method;
    const char* returned = returned_name(c);
    if((m == current) && passes_name(c, site, returned))
      kept = returned;
    tail = !gives_receiver(c, site) && tail_position(c, site, NULL, kept) &&
      can_run(c, t, m, is_recursive) &&
      (traceable_result(c, m) || !traceable_result(c, current));
  }

  // Deep recursion overflows the stack if each level keeps a stack frame. A
  // collecting call that isn't a jump keeps one. An ordinary call can need
  // less, or none if LLVM makes a loop of the recursion. So this call only
  // collects while enough of the stack is left. Nothing collects during the
  // ordinary call.
  bool checks_stack = recursive && !(tail && can_jump(c, site, t, m, args, n));
  if(checks_stack)
  {
    tail = false;
    kept = NULL;
  }
  LLVMValueRef target = gencall_is_concrete(t) ? genfun_gc_target(c, t, m) :
    gencall_gc_dispatch(c, t, m, has_enclosing_poll(c), tail);
  if(target == NULL)
    return NULL;
  pony_assert(LLVMCountParamTypes(LLVMGlobalGetValueType(target)) == n + 1);

  LLVMValueRef has_stack = NULL;
  LLVMValueRef results[2] = {NULL, NULL};
  LLVMBasicBlockRef blocks[2] = {NULL, NULL};
  LLVMBasicBlockRef called_block = NULL;
  if(checks_stack)
  {
    LLVMValueRef ctx = codegen_ctx(c);
    has_stack = gencall_runtime(c, PONY_GC_HAS_STACK_NAME, &ctx, 1, "");
    LLVMBasicBlockRef collecting = codegen_block(c, "recursion_collects");
    LLVMBasicBlockRef ordinary = codegen_block(c, "recursion_ordinary");
    called_block = codegen_block(c, "recursion_called");
    LLVMValueRef branch = LLVMBuildCondBr(c->builder, has_stack, collecting,
      ordinary);
    unsigned int weights[] =
      {PONY_BRANCHWEIGHT_LIKELY, PONY_BRANCHWEIGHT_UNLIKELY};
    attach_branchweights_metadata(c->context, branch, weights, 2);

    LLVMPositionBuilderAtEnd(c->builder, ordinary);
    results[0] = gencall_ordinary(c, t, called, method_name, args, n);
    // Like a collecting call, this polls after the last allocation. So the
    // actor collects what the ordinary call left, and RemoveCoveredPolls
    // (src/libponylto/remove_covered_polls.cc) can still remove a poll that
    // follows on both paths.
    //
    // A partial method returns its result together with whether it raised an
    // error. If it did, the result can't be traced. So the result gets no type,
    // and the poll is refused if the result has a pointer in it.
    if(!((compile_method_t*)called->c_method)->is_partial)
    {
      ast_t* type = result_type(c, called);
      results[0] = gengc_owned_value(c, results[0], type);
      ast_free_unattached(type);
    }
    add_poll(c);
    blocks[0] = LLVMGetInsertBlock(c->builder);
    LLVMBuildBr(c->builder, called_block);
    LLVMPositionBuilderAtEnd(c->builder, collecting);
  }

  size_t bytes = (n + 1) * sizeof(LLVMValueRef);
  LLVMValueRef* values = (LLVMValueRef*)ponyint_pool_alloc_size(bytes);
  memcpy(values, args, n * sizeof(LLVMValueRef));
  values[n] = (f->gc_parent != NULL) ? f->gc_parent : LLVMConstNull(c->ptr);
  LLVMValueRef result = codegen_call(c, LLVMGlobalGetValueType(target),
    target, values, n + 1, true);
  ponyint_pool_free_size(bytes, values);

  gc_site_t* record = add_site(c, result);
  record->t = t;
  record->m = called;
  record->method_name = method_name;
  record->tail = tail;
  record->has_stack = has_stack;
  if(tail)
  {
    // After the call, this method needs none of its roots, except the one that
    // the called copy keeps alive. The callee roots its receiver and its
    // arguments itself.
    if(kept != NULL)
      record->kept_slot = codegen_getlocal(c, kept, NULL);
    f->gc_tail_call = site;
    f->gc_tail_result = result;
    f->gc_tail_dispatch = !gencall_is_concrete(t);
    // An earlier collecting call can have passed on the address of a frame
    // record in this stack frame. LLVM then treats every later call as one that
    // can use that address, and makes none of them a tail call. This call can't
    // use it: the collector starts at the last argument, which isn't in this
    // stack frame. A foreign function that got the address of a local can have
    // kept that address. The call isn't marked as a tail call then.
    if(c->opt->release && !method_facts(c, f)->takes_local_address)
      LLVMSetTailCall(result, true);
    if(recursive)
      mark_call(c, result, f->gc_tail_dispatch, PONY_ATTR_GC_JUMP);
  }
  if(LLVMTypeOf(result) == c->void_type)
    result = codegen_resolve_global(c, c->none_instance);
  if(!checks_stack)
    return result;

  results[1] = result;
  blocks[1] = LLVMGetInsertBlock(c->builder);
  LLVMBuildBr(c->builder, called_block);
  LLVMPositionBuilderAtEnd(c->builder, called_block);
  result = LLVMBuildPhi(c->builder, LLVMTypeOf(result), "");
  LLVMAddIncoming(result, results, blocks, 2);
  return result;
}
