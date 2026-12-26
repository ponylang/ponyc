#include "genfun.h"
#include "genmutate.h"
#include "genname.h"
#include "genbox.h"
#include "gencall.h"
#include "gentrace.h"
#include "gencontrol.h"
#include "gendesc.h"
#include "genexpr.h"
#include "gengc.h"
#include "genopt.h"
#include "genreference.h"
#include "gentype.h"
#include "../pass/names.h"
#include "../pkg/ifdef.h"
#include "../type/assemble.h"
#include "../type/subtype.h"
#include "../type/reify.h"
#include "../type/lookup.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/mem/pool.h"
#include "../../libponyrt/mem/heap.h"
#include "../../common/lto_attributes.h"
#include "ponyassert.h"
#include <string.h>

static void compile_method_free(void* p)
{
  POOL_FREE(compile_method_t, p);
}

static void name_param(compile_t* c, reach_type_t* t, reach_method_t* m,
  LLVMValueRef func, const char* name, unsigned index, size_t line, size_t pos)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  compile_method_t* c_m = (compile_method_t*)m->c_method;

  LLVMValueRef value = LLVMGetParam(func, index);
  LLVMSetValueName(value, name);

  LLVMValueRef alloc = LLVMBuildAlloca(c->builder, c_t->mem_type, name);
  value = gen_assign_cast(c, c_t->mem_type, value, t->ast_cap);
  LLVMBuildStore(c->builder, value, alloc);
  codegen_setlocal(c, name, alloc, NULL);

  LLVMMetadataRef info;

  if(index == 0)
  {
    info = LLVMDIBuilderCreateArtificialVariable(c->di,
      c_m->di_method, name, index + 1, c_m->di_file,
      (unsigned)ast_line(m->fun->ast), c_t->di_type);
  } else {
    info = LLVMDIBuilderCreateParameterVariable(c->di, c_m->di_method,
      name, strlen(name), index + 1, c_m->di_file,
      (unsigned)ast_line(m->fun->ast), c_t->di_type, false, LLVMDIFlagZero);
  }

  LLVMMetadataRef expr = LLVMDIBuilderCreateExpression(c->di, NULL, 0);

  LLVMDIBuilderInsertDeclare(c->di, alloc, info, expr,
    (unsigned)line, (unsigned)pos, c_m->di_method,
    LLVMGetInsertBlock(c->builder));
}

static void name_params(compile_t* c, reach_type_t* t, reach_method_t* m,
  LLVMValueRef func)
{
  unsigned offset = 0;

  if(m->cap != TK_AT)
  {
    // Name the receiver 'this'.
    name_param(c, t, m, func, c->str_this, 0, ast_line(m->fun->ast),
      ast_pos(m->fun->ast));
    offset = 1;
  }

  ast_t* params = ast_childidx(m->fun->ast, 3);
  ast_t* param = ast_child(params);

  // Name each parameter.
  for(size_t i = 0; i < m->param_count; i++)
  {
    reach_param_t* r_param = &m->params[i];
    name_param(c, r_param->type, m, func, r_param->name, (unsigned)i + offset,
      ast_line(param), ast_pos(param));

    param = ast_sibling(param);
  }
}

static bool is_class_constructor(reach_type_t* t, reach_method_t* m)
{
  return (t->underlying == TK_CLASS) && (ast_id(m->fun->ast) == TK_NEW);
}

static void make_signature(compile_t* c, reach_type_t* t,
  reach_method_name_t* n, reach_method_t* m, bool message_type)
{
  // Count the parameters, including the receiver if the method isn't bare.
  size_t count = m->param_count;
  size_t offset = 0;
  if(m->cap != TK_AT)
  {
    count++;
    offset++;
  }

  size_t tparam_size = count * sizeof(LLVMTypeRef);

  if(message_type)
  {
    if (tparam_size == 0)
      tparam_size = sizeof(LLVMTypeRef);
    tparam_size += tparam_size + (2 * sizeof(LLVMTypeRef));
  }

  LLVMTypeRef* tparams = (LLVMTypeRef*)ponyint_pool_alloc_size(tparam_size);
  LLVMTypeRef* mparams = NULL;

  if(message_type)
    mparams = &tparams[count];

  compile_type_t* c_t = (compile_type_t*)t->c_type;
  compile_method_t* c_m = (compile_method_t*)m->c_method;

  // Get a type for the receiver.
  if(m->cap != TK_AT)
    tparams[0] = c_t->use_type;

  // Get a type for each parameter.
  for(size_t i = 0; i < m->param_count; i++)
  {
    compile_type_t* p_c_t = (compile_type_t*)m->params[i].type->c_type;
    tparams[i + offset] = p_c_t->use_type;

    if(message_type)
      mparams[i + offset + 2] = p_c_t->mem_type;
  }

  // Partiality decides this method's LLVM calling convention: a partial
  // method's vtable slot returns `{T, i1}`, a non-partial one returns `T`.
  // reach_method_is_partial is the shared definition, so this ABI choice and
  // the slot assignment in make_mangled_name (reach/reach.c) cannot diverge.
  c_m->is_partial = reach_method_is_partial(m);

  // Generate the function type.
  // Bare methods returning None return void to maintain compatibility with C.
  // Class constructors return void to avoid clobbering nocapture information.
  // Partial functions wrap the return type with an error flag.
  bool is_void_return = reach_method_is_bare_void(m) ||
    (n->name == c->str__final) || is_class_constructor(t, m);

  if(is_void_return)
  {
    LLVMTypeRef ret = c_m->is_partial ? c->i1 : c->void_type;
    c_m->func_type = LLVMFunctionType(ret, tparams, (int)count, false);
  }
  else
  {
    LLVMTypeRef ret = ((compile_type_t*)m->result->c_type)->use_type;
    if(c_m->is_partial)
      ret = error_flag_type(c, ret);
    c_m->func_type = LLVMFunctionType(ret, tparams, (int)count, false);
  }

  if(message_type)
  {
    mparams[0] = c->i32;
    mparams[1] = c->i32;
    mparams[2] = c->ptr;

    c_m->msg_type = LLVMStructTypeInContext(c->context, mparams, (int)count + 2,
      false);
  }

  ponyint_pool_free_size(tparam_size, tparams);
}

// For a method whose body a trait or interface supplied, that trait's method
// whose body is written at the same source position; NULL for a type's own
// method.
static ast_t* body_donor_method(ast_t* fun)
{
  ast_t* donor = (ast_t*)ast_data(fun);
  ast_t* body = ast_childidx(fun, 7);

  if((donor == NULL) || (ast_id(body) == TK_NONE) ||
    ((ast_id(donor) != TK_TRAIT) && (ast_id(donor) != TK_INTERFACE)))
    return NULL;

  ast_t* members = ast_childidx(donor, 4);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    ast_t* group = (ast_id(m) == TK_METHODGROUP) ? m : NULL;
    ast_t* each = (group != NULL) ? ast_child(group) : m;

    for(; each != NULL; each = (group != NULL) ? ast_sibling(each) : NULL)
    {
      ast_t* b = ast_childidx(each, 7);

      if((b != NULL) && (ast_id(b) != TK_NONE) &&
        (ast_source(b) == ast_source(body)) &&
        (ast_line(b) == ast_line(body)) && (ast_pos(b) == ast_pos(body)))
        return each;
    }
  }

  return NULL;
}

static void make_function_debug(compile_t* c, reach_type_t* t,
  reach_method_t* m, LLVMValueRef func)
{
  // Count the parameters, including the receiver and the result.
  size_t count = m->param_count + 1;
  size_t offset = 1;
  if(m->cap != TK_AT)
  {
    count++;
    offset++;
  }

  size_t md_size = count * sizeof(reach_type_t*);
  LLVMMetadataRef* md = (LLVMMetadataRef*)ponyint_pool_alloc_size(md_size);
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  compile_method_t* c_m = (compile_method_t*)m->c_method;

  md[0] = ((compile_type_t*)m->result->c_type)->di_type;
  if(m->cap != TK_AT)
    md[1] = c_t->di_type;

  for(size_t i = 0; i < m->param_count; i++)
    md[i + offset] = ((compile_type_t*)m->params[i].type->c_type)->di_type;

  // An inherited method's debug info names the file and line of the method
  // whose body it has, which can differ from the trait that gave its
  // signature.
  ast_t* body_method = body_donor_method(m->fun->ast);
  unsigned line = (unsigned)ast_line(m->fun->ast);

  if(m->is_default_arg)
  {
    // A default argument can be inherited from another file too.
    c_m->di_file = codegen_difile_of(c, ast_source(m->fun->ast));
  } else if(body_method != NULL) {
    c_m->di_file = codegen_difile_of(c, ast_source(body_method));
    line = (unsigned)ast_line(body_method);
  } else {
    c_m->di_file = c_t->di_file;
  }

  LLVMMetadataRef subroutine = LLVMDIBuilderCreateSubroutineType(c->di,
    c_m->di_file, md, (unsigned int)count, LLVMDIFlagZero);

  LLVMMetadataRef scope;

  if(c_t->di_type_embed != NULL)
    scope = c_t->di_type_embed;
  else
    scope = c_t->di_type;

#ifdef _MSC_VER
  // CodeView on Windows doesn't like "non-class" methods
  if (c_t->primitive != NULL)
  {
    scope = LLVMDIBuilderCreateNamespace(c->di, c->di_unit, t->name,
      c_t->di_file, (unsigned)ast_line(t->ast));
  }
#endif

  ast_t* id = ast_childidx(m->fun->ast, 1);

  c_m->di_method = LLVMDIBuilderCreateMethod(c->di, scope, ast_name(id),
    LLVMGetValueName(func), c_m->di_file, line, subroutine, func,
    c->opt->release);

  ponyint_pool_free_size(md_size, md);
}

static void set_inline_policy(compile_t* c, reach_type_t* t, reach_method_t* m,
  LLVMValueRef func)
{
  if(reach_method_needs_ffi(t, m))
  {
    // See PONY_ATTR_NEEDS_FFI. This overrides an annotation.
    LLVM_DECLARE_ATTRIBUTEREF(noinline_attr, noinline, 0);
    LLVMAddAttributeAtIndex(func, LLVMAttributeFunctionIndex, noinline_attr);

    LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
      PONY_ATTR_NEEDS_FFI, sizeof(PONY_ATTR_NEEDS_FFI) - 1, "", 0);
    LLVMAddAttributeAtIndex(func, LLVMAttributeFunctionIndex, attr);
    return;
  }

  // Inline this into its callers, so that the inline policy of the method that
  // it is for decides at the call, as in a call with all the arguments. The
  // methods that evaluate the default arguments aren't always inlined: a
  // default argument can call methods with default arguments, and each level of
  // that would multiply the size of the code.
  if(m->omits && c->opt->release)
  {
    LLVM_DECLARE_ATTRIBUTEREF(inline_attr, alwaysinline, 0);
    LLVMAddAttributeAtIndex(func, LLVMAttributeFunctionIndex, inline_attr);
    return;
  }

  // For a forwarding wrapper, m->fun is the supertype or anchor declaration,
  // so its inline annotations must not apply to the wrapper.
  if(!m->forwarding && (ast_id(m->fun->ast) == TK_FUN))
  {
    lexint_t* inline_val = NULL;

    if(ast_annotation_value(m->fun->ast, "inline", c->opt->strtab,
      &inline_val))
    {
      if(inline_val != NULL)
      {
        char buf[32];
        int len = snprintf(buf, sizeof(buf), "%llu",
          (unsigned long long)inline_val->low);
        LLVMAttributeRef attr = LLVMCreateStringAttribute(
          c->context, "function-inline-threshold",
          strlen("function-inline-threshold"), buf, (unsigned)len);
        LLVMAddAttributeAtIndex(func, LLVMAttributeFunctionIndex, attr);
      } else {
        LLVMAttributeRef attr = LLVMCreateEnumAttribute(
          c->context, LLVMGetEnumAttributeKindForName("alwaysinline", 12), 0);
        LLVMAddAttributeAtIndex(func, LLVMAttributeFunctionIndex, attr);
      }
    }
    else if(ast_has_annotation(m->fun->ast, "noinline", c->opt->strtab))
    {
      LLVMAttributeRef attr = LLVMCreateEnumAttribute(
        c->context, LLVMGetEnumAttributeKindForName("noinline", 8), 0);
      LLVMAddAttributeAtIndex(func, LLVMAttributeFunctionIndex, attr);
    }
  }
}

// CopyStackRoots (src/libponylto/copy_stack_roots.cc) adds stack slots only to
// a function with the pony.never_recurses attribute. The inliner moves a
// callee's entry-block slots into the caller, so codegen marks a function only
// when neither it nor any function that it can be inlined into is in a call
// cycle. Otherwise each level of the recursion would use more stack.
//
// A Dispatch function and a behavior or actor-constructor handler meet that
// requirement. Only Dispatch calls a handler, so the inliner can put a handler
// only into its Dispatch. Only the runtime calls Dispatch, through a function
// pointer, so the inliner puts Dispatch into no function, and no call cycle
// passes through Dispatch or a handler. That stops holding if the runtime ever
// runs an actor's messages from inside a behavior (see ponyint_actor_run in
// src/libponyrt/actor/actor.h).
//
// LLVM's norecurse attribute doesn't fit. It says only that no call path from
// the function leads back to it, and LLVM infers it for a function that a
// recursive function calls. An attribute rather than metadata: MergeFunctions
// compares attributes but ignores metadata, so a marked function never merges
// with an unmarked one.
void genfun_mark_never_recurses(compile_t* c, LLVMValueRef fun)
{
  LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
    PONY_ATTR_NEVER_RECURSES, sizeof(PONY_ATTR_NEVER_RECURSES) - 1, "", 0);
  LLVMAddAttributeAtIndex(fun, LLVMAttributeFunctionIndex, attr);
}

static bool forwarding_traps(compile_t* c, reach_type_t* t,
  reach_method_t* m, reach_method_t* m2);

static void make_prototype(compile_t* c, reach_type_t* t,
  reach_method_name_t* n, reach_method_t* m)
{
  if(m->intrinsic)
    return;

  // Behaviours and actor constructors also have handler functions.
  bool handler = false;
  bool is_trait = false;

  switch(ast_id(m->fun->ast))
  {
    case TK_NEW:
      handler = t->underlying == TK_ACTOR;
      break;

    case TK_BE:
      handler = true;
      break;

    default: {}
  }

  switch(t->underlying)
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
      is_trait = true;
      break;

    default:
      pony_assert(0);
      return;
  }

  make_signature(c, t, n, m, handler || is_trait);

  if(is_trait)
    return;

  compile_method_t* c_m = (compile_method_t*)m->c_method;

  if(!handler)
  {
    // Generate the function prototype.
    c_m->func = codegen_addfun(c, m->full_name, c_m->func_type, true);
    genfun_param_attrs(c, t, m, c_m->func);
    make_function_debug(c, t, m, c_m->func);
  } else {
    size_t count = LLVMCountParamTypes(c_m->func_type);
    size_t buf_size = count * sizeof(LLVMTypeRef);
    LLVMTypeRef* tparams = (LLVMTypeRef*)ponyint_pool_alloc_size(buf_size);
    LLVMGetParamTypes(c_m->func_type, tparams);

    // Generate the sender prototype.
    const char* sender_name = genname_be(m->full_name, c->opt->strtab);
    c_m->func = codegen_addfun(c, sender_name, c_m->func_type, true);
    genfun_param_attrs(c, t, m, c_m->func);

    // If the method is a forwarding mangling, we don't need the handler.
    if(!m->forwarding)
    {
      // Change the return type to void for the handler.
      LLVMTypeRef handler_type = LLVMFunctionType(c->void_type, tparams,
        (int)count, false);

      // Generate the handler prototype.
      c_m->func_handler = codegen_addfun(c, m->full_name, handler_type, true);
      genfun_mark_never_recurses(c, c_m->func_handler);
      genfun_param_attrs(c, t, m, c_m->func_handler);
      make_function_debug(c, t, m, c_m->func_handler);
    }

    ponyint_pool_free_size(buf_size, tparams);
  }

  set_inline_policy(c, t, m, c_m->func);

  // For a behaviour or actor constructor, \noalloc\ covers the handler, not
  // the sender, which allocates and sends a message. A non-trap forwarding
  // wrapper for one calls its sender and gets no attribute. For trapping
  // wrappers and `ifdef`-excluded methods (except `_final`, which runs
  // embedded finalisers before the body), set `traps_only` instead of
  // attaching PONY_ATTR_NOALLOC: virtual-call analysis skips `traps_only`
  // methods, and omitting the attribute keeps unselected `ifdef` branches
  // from activating the LTO \noalloc\ pass.
  LLVMValueRef target = NULL;

  if(m->forwarding)
  {
    c_m->forward_target = reach_method(t, m->cap, n->name, m->typeargs, c->opt);
    c_m->traps_only = forwarding_traps(c, t, m, c_m->forward_target);

    if(!c_m->traps_only && (n->id != TK_BE) &&
      !((n->id == TK_NEW) && (t->underlying == TK_ACTOR)))
      target = c_m->func;
  } else if((m->fun != NULL) && (n->name != c->str__final) &&
    ifdef_excludes_method(m->fun->ast, c->opt)) {
    c_m->traps_only = true;
  } else {
    target = handler ? c_m->func_handler : c_m->func;
  }

  if((target != NULL) && m->noalloc)
  {
    c->has_noalloc = true;
    codegen_mark_noalloc_fun(c, target);

    if(m->omits)
    {
      LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
        PONY_ATTR_FILLS_DEFAULTS, sizeof(PONY_ATTR_FILLS_DEFAULTS) - 1, "", 0);
      LLVMAddAttributeAtIndex(target, LLVMAttributeFunctionIndex, attr);
    }
  }

  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(n->name == c->str__final)
  {
    // Store the finaliser and use the C calling convention and an external
    // linkage.
    pony_assert(c_t->final_fn == NULL);
    c_t->final_fn = c_m->func;
    LLVMSetFunctionCallConv(c_m->func, LLVMCCallConv);
    LLVMSetLinkage(c_m->func, LLVMExternalLinkage);
  }

  if(n->cap == TK_AT)
  {
    codegen_use_c_abi(c, c_m->func);
    gencall_extend_c_result(c, c_m->func, m->result->ast);
    LLVMSetLinkage(c_m->func, LLVMExternalLinkage);
    LLVMSetUnnamedAddr(c_m->func, false);

    if(t->bare_method == m)
    {
      pony_assert(c_t->instance == NULL);
      c_t->instance = c_m->func;
    }
  }
}

static void add_get_behavior_name_case(compile_t* c, reach_type_t* t,
  const char* be_name, uint32_t index)
{
  // Add a case to the get behavior name function to handle this message type.
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  codegen_startfun(c, c_t->get_behavior_name_fn, NULL, NULL, NULL, false);
  LLVMBasicBlockRef block = codegen_block(c, "handler");
  LLVMValueRef id = LLVMConstInt(c->i32, index, false);
  LLVMAddCase(c_t->get_behavior_name_switch, id, block);

  LLVMPositionBuilderAtEnd(c->builder, block);

  // hack to get the behavior name since it's always a "tag_" prefix
  const char* name = genname_behavior_name(t->name, be_name + 4, c->opt->strtab);

  LLVMValueRef ret = codegen_string(c, name, strlen(name));
  genfun_build_ret(c, ret);
  codegen_finishfun(c);
}

static void add_dispatch_case(compile_t* c, reach_type_t* t,
  reach_param_t* params, uint32_t index, LLVMValueRef handler,
  LLVMTypeRef fun_type, LLVMTypeRef msg_type)
{
  // Add a case to the dispatch function to handle this message.
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  codegen_startfun(c, c_t->dispatch_fn, NULL, NULL, NULL, false);
  LLVMBasicBlockRef block = codegen_block(c, "handler");
  LLVMValueRef id = LLVMConstInt(c->i32, index, false);
  LLVMAddCase(c_t->dispatch_switch, id, block);

  // Destructure the message.
  LLVMPositionBuilderAtEnd(c->builder, block);
  LLVMValueRef ctx = LLVMGetParam(c_t->dispatch_fn, 0);
  LLVMValueRef this_ptr = LLVMGetParam(c_t->dispatch_fn, 1);
  LLVMValueRef msg = LLVMGetParam(c_t->dispatch_fn, 2);

  size_t count = LLVMCountParamTypes(fun_type);
  size_t params_buf_size = count * sizeof(LLVMTypeRef);
  LLVMTypeRef* param_types =
    (LLVMTypeRef*)ponyint_pool_alloc_size(params_buf_size);
  LLVMGetParamTypes(fun_type, param_types);

  size_t args_buf_size = count * sizeof(LLVMValueRef);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(args_buf_size);
  args[0] = this_ptr;

  for(int i = 1; i < (int)count; i++)
  {
    LLVMValueRef field = LLVMBuildStructGEP2(c->builder, msg_type, msg, i + 2,
      "");
    LLVMTypeRef field_type = LLVMStructGetTypeAtIndex(msg_type, i + 2);
    args[i] = LLVMBuildLoad2(c->builder, field_type, field, "");
    args[i] = gen_assign_cast(c, param_types[i], args[i],
      params[i - 1].type->ast_cap);
  }

  // Trace the message.
  if(gentrace_params_needed(c, params, count - 1))
  {
    gencall_runtime(c, "pony_gc_recv", &ctx, 1, "");

    c->trace_owner = t;

    for(size_t i = 1; i < count; i++)
      gentrace(c, ctx, args[i], params[i - 1].ast);

    c->trace_owner = NULL;
    gencall_runtime(c, "pony_recv_done", &ctx, 1, "");
  }

  // Call the handler.
  codegen_call(c, LLVMGlobalGetValueType(handler), handler, args, count, true);
  genfun_build_ret_void(c);
  codegen_finishfun(c);
  ponyint_pool_free_size(args_buf_size, args);
  ponyint_pool_free_size(params_buf_size, param_types);
}

static void call_embed_finalisers(compile_t* c, reach_type_t* t,
  ast_t* call_location, LLVMValueRef obj)
{
  for(uint32_t i = 0; i < t->field_count; i++)
  {
    reach_field_t* field = &t->fields[i];
    if(!field->embed)
      continue;

    LLVMValueRef final_fn = ((compile_type_t*)field->type->c_type)->final_fn;
    if(final_fn == NULL)
      continue;

    final_fn = codegen_resolve_function(c, final_fn);
    LLVMTypeRef final_fn_type = LLVMGlobalGetValueType(final_fn);

    LLVMValueRef field_ref = gentype_embed_ptr(c, t, obj, i);
    codegen_debugloc(c, call_location);
    LLVMBuildCall2(c->builder, final_fn_type, final_fn, &field_ref, 1, "");
    codegen_debugloc(c, NULL);
  }
}

static bool
genfun_has_terminator(compile_t* c)
{
  LLVMBasicBlockRef current_block = LLVMGetInsertBlock(c->builder);

  pony_assert(current_block);

  return LLVMGetBasicBlockTerminator(current_block);
}

LLVMValueRef
genfun_build_ret(compile_t* c, LLVMValueRef v)
{
  if (!genfun_has_terminator(c)) {
    return LLVMBuildRet(c->builder, v);
  }

  return NULL;
}

LLVMValueRef
genfun_build_ret_void(compile_t* c)
{
  if (!genfun_has_terminator(c)) {
    return LLVMBuildRetVoid(c->builder);
  }

  return NULL;
}

// Generates the body of m. Nothing runs a method of a literal that an ifdef
// leaves out, and reach doesn't go through its body, so what the body uses has
// no types and methods here.
static LLVMValueRef gen_method_body(compile_t* c, reach_method_t* m)
{
  ast_t* body = ast_childidx(m->fun->ast, 7);

  if(!ifdef_excludes_method(m->fun->ast, c->opt))
    return gen_expr(c, body);

  codegen_debugloc(c, body);
  codegen_trap(c);
  codegen_debugloc(c, NULL);
  return GEN_NOVALUE;
}

static bool genfun_fun(compile_t* c, reach_type_t* t, reach_method_t* m,
  LLVMValueRef func)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  pony_assert(c_m->func != NULL);

  AST_GET_CHILDREN(m->fun->ast, cap, id, typeparams, params, result, guard,
    can_error, body);

  codegen_startfun(c, func, c_m->di_file, c_m->di_method, m->fun,
    ast_id(cap) == TK_AT);
  c->frame->is_partial = c_m->is_partial;
  c->frame->reach_method = m;
  name_params(c, t, m, func);
  bool collecting = func == c_m->gc_func;
  if(collecting)
  {
    c->frame->gc_may_collect = true;
    c->frame->gc_parent = LLVMGetParam(func, LLVMCountParams(func) - 1);
    if(t->underlying != TK_ACTOR)
      c->frame->gc_receiver = replace_cap_and_ephemeral(t->ast, m->cap,
        TK_NONE);

    gengc_start_copy(c, m, body);
  }

  bool finaliser = c_m->func == c_t->final_fn;

  if(finaliser)
    call_embed_finalisers(c, t, body, gen_this(c, NULL));

  LLVMValueRef value = gen_method_body(c, m);

  if(value == NULL)
    return false;

  if(value != GEN_NOVALUE)
  {
    if(finaliser || reach_method_is_bare_void(m))
    {
      codegen_scope_lifetime_end(c);
      codegen_debugloc(c, ast_childlast(body));

      genfun_build_ret_void(c);
    } else {
      LLVMTypeRef f_type = LLVMGlobalGetValueType(c_m->func);
      LLVMTypeRef r_type = LLVMGetReturnType(f_type);

      ast_t* body_type = deferred_reify(m->fun, ast_type(body), c->opt);

      if(c_m->is_partial)
      {
        LLVMTypeRef unwrapped = LLVMStructGetTypeAtIndex(r_type, 0);
        LLVMValueRef ret = gen_assign_cast(c, unwrapped, value, body_type);

        ast_free_unattached(body_type);

        if(ret == NULL)
          return false;

        gengc_exit_poll(c, ret, body, NULL);
        codegen_scope_lifetime_end(c);
        codegen_debugloc(c, ast_childlast(body));

        ret = wrap_result(c, ret, LLVMConstInt(c->i1, 0, false));
        genfun_build_ret(c, ret);
      } else {
        LLVMValueRef ret = gen_assign_cast(c, r_type, value, body_type);

        if(ret == NULL)
        {
          ast_free_unattached(body_type);
          return false;
        }

        if(c->opt->mutate)
        {
          bool suppress_rvr = false;

          // Compiler-generated eq/ne on primitives are not user code and
          // their mutant records land on the wrong source line.
          if(ast_checkflag(m->fun->ast, AST_FLAG_SYNTHESIZED))
            suppress_rvr = true;

          if(!suppress_rvr)
          {
            ast_t* r_result = deferred_reify(m->fun, result, c->opt);
            ret = mutate_rvr(c, body, ret, r_result, body_type);
            ast_free_unattached(r_result);
          }
        }

        ast_free_unattached(body_type);

        gengc_exit_poll(c, ret, body, NULL);
        codegen_scope_lifetime_end(c);
        codegen_debugloc(c, ast_childlast(body));

        if(collecting && genfun_gc_returns_nothing(m))
          genfun_build_ret_void(c);
        else
          genfun_build_ret(c, ret);
      }
    }

    codegen_debugloc(c, NULL);
  }

  ast_free_unattached(c->frame->gc_receiver);
  codegen_finishfun(c);

  return true;
}

bool genfun_gc_returns_nothing(reach_method_t* m)
{
  return !((compile_method_t*)m->c_method)->is_partial &&
    is_none(m->result->ast);
}

LLVMValueRef genfun_gc_target(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  compile_method_t* cm = (compile_method_t*)m->c_method;
  if(cm->gc_func == NULL)
  {
    size_t previous = c->current_module_index;
    if(c->per_module_count > 0)
      codegen_switch_module(c, ((compile_type_t*)t->c_type)->module_index);
    unsigned n = LLVMCountParamTypes(cm->func_type);
    size_t bytes = (n + 1) * sizeof(LLVMTypeRef);
    LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(bytes);
    LLVMGetParamTypes(cm->func_type, params);
    params[n] = c->ptr;
    LLVMTypeRef result = genfun_gc_returns_nothing(m) ? c->void_type :
      LLVMGetReturnType(cm->func_type);
    LLVMTypeRef type = LLVMFunctionType(result, params, n + 1, false);
    ponyint_pool_free_size(bytes, params);
    const char* name = genname_program_fn(m->full_name, ".gc", c->opt->strtab);
    cm->gc_func = codegen_addfun(c, name, type, true);
    LLVMSetVisibility(cm->gc_func, LLVMHiddenVisibility);
    LLVMAttributeRef original = LLVMCreateStringAttribute(c->context,
      PONY_ATTR_GC_ORIGINAL, sizeof(PONY_ATTR_GC_ORIGINAL) - 1, m->full_name,
      (unsigned)strlen(m->full_name));
    LLVMAddAttributeAtIndex(cm->gc_func, LLVMAttributeFunctionIndex, original);
    if(gengc_method_recursive(m))
    {
      LLVMAttributeRef needs_poll = LLVMCreateStringAttribute(c->context,
        PONY_ATTR_GC_NEEDS_POLL, sizeof(PONY_ATTR_GC_NEEDS_POLL) - 1, "", 0);
      LLVMAddAttributeAtIndex(cm->gc_func, LLVMAttributeFunctionIndex,
        needs_poll);
    }
    set_inline_policy(c, t, m, cm->gc_func);
    cm->gc_owner = t;
    cm->gc_method = m;
    cm->gc_next = c->gc_pending;
    c->gc_pending = cm;
    if(c->per_module_count > 0)
      codegen_switch_module(c, previous);
  }
  return codegen_resolve_function(c, cm->gc_func);
}

bool genfun_gc_bodies(compile_t* c)
{
  while(c->gc_pending != NULL)
  {
    compile_method_t* cm = c->gc_pending;
    c->gc_pending = cm->gc_next;
    reach_type_t* t = cm->gc_owner;
    if(c->per_module_count > 0)
      codegen_switch_module(c, ((compile_type_t*)t->c_type)->module_index);
    LLVMMetadataRef original = cm->di_method;
    make_function_debug(c, t, cm->gc_method, cm->gc_func);
    bool ok = genfun_fun(c, t, cm->gc_method, cm->gc_func);
    cm->di_method = original;
    if(!ok)
      return false;
  }
  return true;
}

static bool genfun_be(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  pony_assert(c_m->func != NULL);
  pony_assert(c_m->func_handler != NULL);

  AST_GET_CHILDREN(m->fun->ast, cap, id, typeparams, params, result, guard,
    can_error, body);

  // Generate the handler.
  codegen_startfun(c, c_m->func_handler, c_m->di_file, c_m->di_method, m->fun,
    false);
  c->frame->reach_method = m;
  name_params(c, t, m, c_m->func_handler);
  c->frame->gc_may_collect = true;

  LLVMValueRef value = gen_method_body(c, m);

  if(value == NULL)
    return false;

  if(value != GEN_NOVALUE)
  {
    codegen_scope_lifetime_end(c);
    genfun_build_ret_void(c);
  }

  codegen_finishfun(c);

  // Generate the sender.
  codegen_startfun(c, c_m->func, NULL, NULL, m->fun, false);

  if(c_m->traps_only)
  {
    codegen_trap(c);
    codegen_finishfun(c);
  } else {
    size_t buf_size = (m->param_count + 1) * sizeof(LLVMValueRef);
    LLVMValueRef* param_vals = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);
    LLVMGetParams(c_m->func, param_vals);

    // 'this' can be of another reach type that is the same type. If one of
    // those doesn't handle this message, let the sender of 'this' send its own.
    if(!gencall_linked_actors_handle_message(c, t, m, ast_name(id)))
    {
      LLVMValueRef desc = gendesc_fetch(c, param_vals[0]);
      LLVMValueRef own_desc = codegen_resolve_global(c,
        ((compile_type_t*)t->c_type)->desc);
      LLVMBasicBlockRef own_block = codegen_block(c, "own_type");
      LLVMBasicBlockRef other_block = codegen_block(c, "other_type");
      LLVMValueRef is_own = LLVMBuildICmp(c->builder, LLVMIntEQ, desc, own_desc,
        "");
      LLVMBuildCondBr(c->builder, is_own, own_block, other_block);

      LLVMPositionBuilderAtEnd(c->builder, other_block);
      LLVMValueRef sender = gendesc_vtable(c, desc, m->vtable_index);
      LLVMValueRef ret = codegen_call(c, c_m->func_type, sender, param_vals,
        m->param_count + 1, true);
      genfun_build_ret(c, ret);

      LLVMPositionBuilderAtEnd(c->builder, own_block);
    }

    // Send the arguments in a message to 'this'.
    gen_send_message(c, m, param_vals, params);

    // Return None.
    genfun_build_ret(c, codegen_resolve_global(c, c->none_instance));
    codegen_finishfun(c);

    ponyint_pool_free_size(buf_size, param_vals);
  }

  // Add the dispatch case.
  add_dispatch_case(c, t, m->params, m->vtable_index, c_m->func_handler,
    c_m->func_type, c_m->msg_type);

  add_get_behavior_name_case(c, t, m->name, m->vtable_index);

  return true;
}

static bool genfun_new(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  pony_assert(c_m->func != NULL);

  AST_GET_CHILDREN(m->fun->ast, cap, id, typeparams, params, result, guard,
    can_error, body);

  codegen_startfun(c, c_m->func, c_m->di_file, c_m->di_method, m->fun, false);
  c->frame->is_partial = c_m->is_partial;
  c->frame->reach_method = m;
  name_params(c, t, m, c_m->func);

  LLVMValueRef value = gen_method_body(c, m);

  if(value == NULL)
    return false;

  // When every path through the body jumps away, each path has returned
  // already.
  if(value == GEN_NOVALUE)
  {
    codegen_finishfun(c);
    return true;
  }

  // Return 'this'.
  if(c_t->primitive == NULL)
    value = LLVMGetParam(c_m->func, 0);

  codegen_scope_lifetime_end(c);
  codegen_debugloc(c, ast_childlast(body));
  if(t->underlying == TK_CLASS)
  {
    if(c_m->is_partial)
      genfun_build_ret(c, LLVMConstInt(c->i1, 0, false));
    else
      genfun_build_ret_void(c);
  }
  else
  {
    if(c_m->is_partial)
    {
      LLVMValueRef ret = wrap_result(c, value,
        LLVMConstInt(c->i1, 0, false));
      genfun_build_ret(c, ret);
    }
    else
      genfun_build_ret(c, value);
  }
  codegen_debugloc(c, NULL);

  codegen_finishfun(c);

  return true;
}

static bool genfun_newbe(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  pony_assert(c_m->func != NULL);
  pony_assert(c_m->func_handler != NULL);

  AST_GET_CHILDREN(m->fun->ast, cap, id, typeparams, params, result, guard,
    can_error, body);

  // Generate the handler.
  codegen_startfun(c, c_m->func_handler, c_m->di_file, c_m->di_method, m->fun,
    false);
  c->frame->reach_method = m;
  name_params(c, t, m, c_m->func_handler);
  if(t->field_count == 0)
    c->frame->gc_may_collect = true;

  LLVMValueRef value = gen_method_body(c, m);

  if(value == NULL)
    return false;

  if(value != GEN_NOVALUE)
  {
    codegen_scope_lifetime_end(c);
    genfun_build_ret_void(c);
  }
  codegen_finishfun(c);

  // Generate the sender.
  codegen_startfun(c, c_m->func, NULL, NULL, m->fun, false);

  if(c_m->traps_only)
  {
    codegen_trap(c);
    codegen_finishfun(c);
  } else {
    size_t buf_size = (m->param_count + 1) * sizeof(LLVMValueRef);
    LLVMValueRef* param_vals = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);
    LLVMGetParams(c_m->func, param_vals);

    // Send the arguments in a message to 'this'.
    gen_send_message(c, m, param_vals, params);

    // Return 'this'.
    genfun_build_ret(c, param_vals[0]);
    codegen_finishfun(c);

    ponyint_pool_free_size(buf_size, param_vals);
  }

  // Add the dispatch case.
  add_dispatch_case(c, t, m->params, m->vtable_index, c_m->func_handler,
    c_m->func_type, c_m->msg_type);

  add_get_behavior_name_case(c, t, m->name, m->vtable_index);

  return true;
}

static void copy_subordinate(reach_method_t* m)
{
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  reach_method_t* m2 = m->subordinate;

  while(m2 != NULL)
  {
    compile_method_t* c_m2 = (compile_method_t*)m2->c_method;
    c_m2->func_type = c_m->func_type;
    c_m2->func = c_m->func;
    c_m2->is_partial = c_m->is_partial;
    c_m2->traps_only = c_m->traps_only;
    m2 = m2->subordinate;
  }
}

static void genfun_implicit_final_prototype(compile_t* c, reach_type_t* t,
  reach_method_t* m)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  compile_method_t* c_m = (compile_method_t*)m->c_method;

  c_m->func_type = LLVMFunctionType(c->void_type, &c_t->use_type, 1, false);
  c_m->func = codegen_addfun(c, m->full_name, c_m->func_type, true);

  c_t->final_fn = c_m->func;
  LLVMSetFunctionCallConv(c_m->func, LLVMCCallConv);
  LLVMSetLinkage(c_m->func, LLVMExternalLinkage);
}

static bool genfun_implicit_final(compile_t* c, reach_type_t* t,
  reach_method_t* m)
{
  compile_method_t* c_m = (compile_method_t*)m->c_method;

  codegen_startfun(c, c_m->func, NULL, NULL, NULL, false);
  call_embed_finalisers(c, t, NULL, gen_this(c, NULL));
  genfun_build_ret_void(c);
  codegen_finishfun(c);

  return true;
}

static bool genfun_allocator(compile_t* c, reach_type_t* t)
{
  switch(t->underlying)
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      break;

    default:
      return true;
  }

  compile_type_t* c_t = (compile_type_t*)t->c_type;

  // No allocator for machine word types or pointers.
  if((c_t->primitive != NULL) || is_pointer(t->ast) || is_nullable_pointer(t->ast))
    return true;

  const char* funname = genname_alloc(t->name, c->opt->strtab);
  LLVMTypeRef ftype = LLVMFunctionType(c_t->use_type, NULL, 0, false);
  LLVMValueRef fun = codegen_addfun(c, funname, ftype, true);
  if(t->underlying != TK_PRIMITIVE)
  {
    LLVM_DECLARE_ATTRIBUTEREF(noalias_attr, noalias, 0);
    LLVM_DECLARE_ATTRIBUTEREF(align_attr, align, HEAP_MIN);

    LLVMAddAttributeAtIndex(fun, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fun, LLVMAttributeReturnIndex, align_attr);

    size_t size = (size_t)LLVMABISizeOfType(c->target_data, c_t->structure);
    if (size > 0) {
      LLVM_DECLARE_ATTRIBUTEREF(deref_attr, dereferenceable, size);
      LLVMAddAttributeAtIndex(fun, LLVMAttributeReturnIndex, deref_attr);
    }
  }
  codegen_startfun(c, fun, NULL, NULL, NULL, false);

  LLVMValueRef result;

  switch(t->underlying)
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
      // Allocate the object or return the global instance.
      result = gencall_alloc(c, t, NULL);
      break;

    case TK_ACTOR:
      // Allocate the actor.
      result = gencall_create(c, t, NULL);
      break;

    default:
      pony_assert(0);
      return false;
  }

  genfun_build_ret(c, result);
  codegen_finishfun(c);
  return true;
}

// Cast an argument or the result of a forwarding method from the type `from` to
// l_type, the type of `to`. mangle_converts_without_box in reach/reach.c lists
// the conversions that can't allocate. If one of them starts to allocate, a
// release build rejects valid programs.
//
// Methods of several supertypes can share the forwarding method, and it has the
// types of one of them. So a boxed value can be one that the forwarding
// method's type doesn't allow. A boxed tuple is unboxed by its descriptor. A
// boxed number is unboxed as `to`. For an argument, that is the type in the
// method that the forwarding method calls. For a result, it's the same number
// type in all the methods that share the forwarding method, because each number
// type and Bool has a mangle of its own.
static bool is_reach_machine_word(reach_type_t* t)
{
  return t->can_be_boxed && (t->underlying == TK_PRIMITIVE);
}

static LLVMValueRef forward_value(compile_t* c, LLVMTypeRef l_type,
  reach_type_t* to, LLVMValueRef value, reach_type_t* from)
{
  bool boxed = LLVMGetTypeKind(LLVMTypeOf(value)) == LLVMPointerTypeKind;

  if(boxed && is_reach_machine_word(to))
  {
    value = gen_unbox(c, to->ast_cap, value);
    return gen_assign_cast(c, l_type, value, to->ast_cap);
  }

  if((to->underlying != TK_TUPLETYPE) || (LLVMTypeOf(value) == l_type))
    return gen_assign_cast(c, l_type, value, from->ast_cap);

  if(boxed)
    return gen_unbox_tuple(c, to, value);

  pony_assert(from->field_count == to->field_count);
  LLVMValueRef result = LLVMGetUndef(l_type);

  for(uint32_t i = 0; i < to->field_count; i++)
  {
    LLVMValueRef element = forward_value(c, LLVMStructGetTypeAtIndex(l_type, i),
      to->fields[i].type, LLVMBuildExtractValue(c->builder, value, i, ""),
      from->fields[i].type);
    result = LLVMBuildInsertValue(c->builder, result, element, i, "");
  }

  return result;
}

// Whether forward_value can cast a value from `from` to `to`. Rejects
// distinct machine-word types because they are never subtypes of each other,
// even when can_assign_cast accepts their LLVM types.
static bool can_forward_value(reach_type_t* from, reach_type_t* to)
{
  if(from == to)
    return true;

  LLVMTypeRef from_type = ((compile_type_t*)from->c_type)->use_type;
  bool boxed = LLVMGetTypeKind(from_type) == LLVMPointerTypeKind;

  if(is_reach_machine_word(from) && is_reach_machine_word(to))
    return false;

  if(boxed && is_reach_machine_word(to))
    return true;

  if(to->underlying != TK_TUPLETYPE)
    return can_assign_cast(from, to);

  if(boxed)
    return true;

  if((from->underlying != TK_TUPLETYPE) ||
    (from->field_count != to->field_count))
    return false;

  for(uint32_t i = 0; i < to->field_count; i++)
  {
    if(!can_forward_value(from->fields[i].type, to->fields[i].type))
      return false;
  }

  return true;
}

// The index of m's parameter i in the method that m forwards to.
static size_t forward_index(reach_method_t* m, size_t i)
{
  return m->omits ? m->present[i] : i;
}

// Whether genfun_forward can make a method of t with the signature of m that
// calls m2, t's own method. m2 is NULL when t's own method takes another number
// of type arguments, or when reach left it out because it can't take m's.
static bool can_forward(reach_type_t* t, reach_method_t* m,
  reach_method_t* m2, pass_opt_t* opt)
{
  if((m2 == NULL) || ((m->cap == TK_AT) != (m2->cap == TK_AT)) ||
    (m->omits ? !reach_has_omitted_defaults(m2, m, opt) :
    (m->param_count != m2->param_count)))
    return false;

  if(reach_method_is_partial(m2) && !reach_method_is_partial(m))
    return false;

  // A class constructor returns no value, and its caller uses the receiver.
  if(is_class_constructor(t, m) != is_class_constructor(t, m2))
    return false;

  for(size_t i = 0; i < m->param_count; i++)
  {
    if(!can_forward_value(m->params[i].type,
      m2->params[forward_index(m, i)].type))
      return false;
  }

  return can_forward_value(m2->result, m->result);
}

static bool forwarding_traps(compile_t* c, reach_type_t* t,
  reach_method_t* m, reach_method_t* m2)
{
  return !can_forward(t, m, m2, c->opt) ||
    ((m2->fun != NULL) && ifdef_excludes_method(m2->fun->ast, c->opt));
}

static bool genfun_forward(compile_t* c, reach_type_t* t,
  reach_method_name_t* n, reach_method_t* m)
{
  (void)n;
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  pony_assert(c_m->func != NULL);

  reach_method_t* m2 = c_m->forward_target;
  pony_assert(m2 != m);

  codegen_startfun(c, c_m->func, c_m->di_file, c_m->di_method, m->fun,
    m->cap == TK_AT);
  c->frame->is_partial = c_m->is_partial;

  // Reach gives a method of an intersection to each member that has a method
  // with its name, and from there to types that don't implement the other
  // members. So m can be for a call that never has a t as its receiver, and t's
  // own method can't always take that call. A method of an object literal in an
  // unselected ifdef branch can never run either.
  if(c_m->traps_only)
  {
    codegen_debugloc(c, m->fun->ast);
    codegen_trap(c);
    codegen_debugloc(c, NULL);
    codegen_finishfun(c);
    return true;
  }

  compile_method_t* c_m2 = (compile_method_t*)m2->c_method;

  // A bare method has no receiver.
  size_t offset = (m->cap == TK_AT) ? 0 : 1;
  size_t count = m2->param_count + offset;
  pony_assert((m->param_count + offset) == LLVMCountParams(c_m->func));
  size_t buf_size = count * sizeof(LLVMValueRef);

  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);

  memset(args, 0, buf_size);

  if(offset != 0)
    args[0] = LLVMGetParam(c_m->func, 0);

  for(size_t i = 0; i < m->param_count; i++)
  {
    size_t index = forward_index(m, i);
    reach_type_t* param = m2->params[index].type;
    args[index + offset] = forward_value(c,
      ((compile_type_t*)param->c_type)->use_type, param,
      LLVMGetParam(c_m->func, (unsigned)(i + offset)), m->params[i].type);
  }

  codegen_debugloc(c, m2->fun->ast);

  for(size_t i = 0; i < m2->param_count; i++)
  {
    if(args[i + offset] == NULL)
      args[i + offset] = gencall_default_arg(c, t, m2, i);
  }

  LLVMValueRef fwd_fn = codegen_resolve_function(c, c_m2->func);
  LLVMValueRef ret = codegen_call(c, LLVMGlobalGetValueType(fwd_fn),
    fwd_fn, args, (int)count, m->cap != TK_AT);
  codegen_debugloc(c, NULL);

  if(c_m->is_partial)
  {
    LLVMTypeRef f_type = LLVMGlobalGetValueType(c_m->func);
    LLVMTypeRef r_type = LLVMGetReturnType(f_type);

    if(r_type == c->i1)
    {
      if(c_m2->is_partial)
      {
        // Both partial class constructors: i1 passes through directly.
        genfun_build_ret(c, ret);
      }
      else
      {
        // Target is non-partial class constructor (returns void).
        // Wrapper is partial: return false (no error).
        genfun_build_ret(c, LLVMConstInt(c->i1, 0, false));
      }
    }
    else
    {
      LLVMTypeRef unwrapped = LLVMStructGetTypeAtIndex(r_type, 0);

      if(c_m2->is_partial)
      {
        if(LLVMTypeOf(ret) != r_type)
        {
          // After an error the result is undefined, and a cast can read
          // through it. So cast only when there's no error.
          LLVMBasicBlockRef error_block = codegen_block(c, "forward_error");
          LLVMBasicBlockRef value_block = codegen_block(c, "forward_value");
          LLVMBuildCondBr(c->builder, unwrap_error(c, ret), error_block,
            value_block);

          LLVMPositionBuilderAtEnd(c->builder, error_block);
          genfun_build_ret(c, wrap_result(c, LLVMGetUndef(unwrapped),
            LLVMConstInt(c->i1, 1, false)));

          LLVMPositionBuilderAtEnd(c->builder, value_block);
          LLVMValueRef value = forward_value(c, unwrapped, m->result,
            unwrap_result(c, ret), m2->result);
          ret = wrap_result(c, value, LLVMConstInt(c->i1, 0, false));
        }

        genfun_build_ret(c, ret);
      }
      else
      {
        // Target is non-partial: cast result, wrap with false (no error).
        ret = forward_value(c, unwrapped, m->result, ret, m2->result);
        ret = wrap_result(c, ret, LLVMConstInt(c->i1, 0, false));
        genfun_build_ret(c, ret);
      }
    }
  }
  else if(LLVMGetReturnType(c_m->func_type) == c->void_type)
  {
    genfun_build_ret_void(c);
  }
  else
  {
    // The call gave no value, so the wrapper returns the None instance.
    if(reach_method_is_bare_void(m2))
      ret = codegen_resolve_global(c, c->none_instance);

    ret = forward_value(c, ((compile_type_t*)m->result->c_type)->use_type,
      m->result, ret, m2->result);
    genfun_build_ret(c, ret);
  }

  codegen_finishfun(c);
  ponyint_pool_free_size(buf_size, args);

  // On an actor, add a dispatch case that calls the concrete method's handler,
  // so that a send through the supertype can be traced at the send site. The
  // case casts the arguments to the handler's parameter types and traces them
  // as m's, so both methods must take their parameters with the same
  // representations. Both must be behaviors or constructors: a concrete fun has
  // no handler, and a supertype's fun has no message type.
  //
  // actor_handles_message must reject a send that has no case here, which
  // would be undefined behavior, and a send from a method with this mangled
  // name whose parameters trace differently from m's.
  //
  // No send goes to a method that omits arguments. Its sender fills them in and
  // calls the actor's own sender.
  if((t->underlying == TK_ACTOR) && !m->omits)
  {
    token_id fun_id = ast_id(m->fun->ast);
    token_id fun_id2 = ast_id(m2->fun->ast);

    if(((fun_id == TK_BE) || (fun_id == TK_NEW)) &&
      ((fun_id2 == TK_BE) || (fun_id2 == TK_NEW)))
    {
      if(reach_params_same_representation(m, m2))
      {
        pony_assert(c_m2->func_handler != NULL);
        add_dispatch_case(c, t, m->params, m->vtable_index,
          c_m2->func_handler, c_m2->func_type, c_m->msg_type);

        add_get_behavior_name_case(c, t, m->name, m->vtable_index);
      }
    }
  }

  return true;
}

static bool genfun_method(compile_t* c, reach_type_t* t,
  reach_method_name_t* n, reach_method_t* m)
{
  if(m->intrinsic)
  {
    if(m->internal && (n->name == c->str__final))
    {
      if(!genfun_implicit_final(c, t, m))
        return false;
    }
  } else if(m->forwarding) {
    if(!genfun_forward(c, t, n, m))
      return false;
  } else {
    switch(ast_id(m->fun->ast))
    {
      case TK_NEW:
        if(t->underlying == TK_ACTOR)
        {
          if(!genfun_newbe(c, t, m))
            return false;
        } else {
          if(!genfun_new(c, t, m))
            return false;
        }
        break;

      case TK_BE:
        if(!genfun_be(c, t, m))
          return false;
        break;

      case TK_FUN:
        if(!genfun_fun(c, t, m, ((compile_method_t*)m->c_method)->func))
          return false;
        break;

      default:
        pony_assert(0);
        return false;
    }
  }

  return true;
}

static void genfun_param_deref_attr(compile_t* c, LLVMValueRef fun,
  LLVMValueRef param, unsigned int param_index, compile_type_t* param_c_t)
{
  LLVMTypeRef param_type = LLVMTypeOf(param);

  // If the parameter is a pointer to an object, tell LLVM the size of the
  // object in bytes that are dereferenceable via that pointer, if we know.
  if (LLVMGetTypeKind(param_type) == LLVMPointerTypeKind) {
    LLVMTypeRef structure = param_c_t->structure;
    if (structure != NULL) {
      size_t size = (size_t)LLVMABISizeOfType(c->target_data, structure);
      if (size > 0) {
        LLVM_DECLARE_ATTRIBUTEREF(deref_attr, dereferenceable, size);
        LLVMAddAttributeAtIndex(fun, param_index, deref_attr);
      }
    }
  }
}

void genfun_param_attrs(compile_t* c, reach_type_t* t, reach_method_t* m,
  LLVMValueRef fun)
{
  // Its receiver can be null.
  if(m->is_default_arg)
    return;

  LLVM_DECLARE_ATTRIBUTEREF(noalias_attr, noalias, 0);

  LLVMValueRef param = LLVMGetFirstParam(fun);
  reach_type_t* type = t;
  token_id cap = m->cap;
  int i = 0;
  int offset = 1;

  if(cap == TK_AT)
  {
    i = 1;
    offset = 0;
  }

  while(param != NULL)
  {
    // One forwarding method can stand for methods of several supertypes, whose
    // parameters can have different capabilities and types from m's. So m's
    // parameters don't show whether an argument is unaliased or how many of its
    // bytes are dereferenceable. The receiver always has type t.
    if(m->forwarding && (i > 0))
      return;

    LLVMTypeRef m_type = LLVMTypeOf(param);
    if(LLVMGetTypeKind(m_type) == LLVMPointerTypeKind)
    {
      if(i > 0)
      {
        type = m->params[i-1].type;
        cap = m->params[i-1].cap;
      } else if(ast_id(m->fun->ast) == TK_NEW) {
        param = LLVMGetNextParam(param);
        ++i;
        continue;
      }

      if(type->underlying != TK_ACTOR)
      {
        switch(cap)
        {
          case TK_ISO:
            LLVMAddAttributeAtIndex(fun, i + offset, noalias_attr);
            break;

          case TK_TRN:
          case TK_REF:
          case TK_TAG:
          case TK_VAL:
          case TK_BOX:
            break;

          default:
            pony_assert(0);
            break;
        }
      }
    }

    genfun_param_deref_attr(c, fun, param, i + offset,
      (compile_type_t*)(i > 0 ? m->params[i - 1].type->c_type : t->c_type));

    param = LLVMGetNextParam(param);
    ++i;
  }
}

void genfun_allocate_compile_methods(compile_t* c, reach_type_t* t)
{
  (void)c;

  size_t i = HASHMAP_BEGIN;
  reach_method_name_t* n;

  while((n = reach_method_names_next(&t->methods, &i)) != NULL)
  {
    size_t j = HASHMAP_BEGIN;
    reach_method_t* m;

    while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
    {
      compile_method_t* c_m = POOL_ALLOC(compile_method_t);
      memset(c_m, 0, sizeof(compile_method_t));
      c_m->free_fn = compile_method_free;
      m->c_method = (compile_opaque_t*)c_m;
    }
  }
}

bool genfun_method_sigs(compile_t* c, reach_type_t* t)
{
  size_t i = HASHMAP_BEGIN;
  reach_method_name_t* n;

  while((n = reach_method_names_next(&t->methods, &i)) != NULL)
  {
    size_t j = HASHMAP_BEGIN;
    reach_method_t* m;

    while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
    {
      if(m->internal && (n->name == c->str__final))
        genfun_implicit_final_prototype(c, t, m);
      else
        make_prototype(c, t, n, m);

      copy_subordinate(m);
    }
  }

  if(!genfun_allocator(c, t))
    return false;

  return true;
}

// A value of a bare lambda type is the lambda's function, so a call through any
// bare lambda type that the lambda fits has to use that function's C signature.
// The type checker accepts only equivalent signatures, and type_use_storage
// gives equivalent types one C form. If they still differ, this reports an
// error, because a call with another signature could crash the program or give
// wrong values.
static bool bare_lambda_forms_match(compile_t* c, reach_type_t* t)
{
  reach_method_t* m = t->bare_method;

  if(m == NULL)
    return true;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* super;

  while((super = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    reach_method_t* m2 = super->bare_method;

    // A bare method whose result is None returns void. None has the same mangle
    // as any pointer.
    if((m2 == NULL) || (reach_params_same_representation(m, m2) &&
      (strcmp(m->result->mangle, m2->result->mangle) == 0) &&
      (reach_method_is_bare_void(m) == reach_method_is_bare_void(m2))))
      continue;

    ast_error(c->opt->check.errors, m->fun->ast,
      "can't compile this bare lambda: the program also uses an equivalent "
      "bare lambda type that passes a parameter or the result in another way");
    ast_error_continue(c->opt->check.errors, m2->fun->ast,
      "the other bare lambda type is here");
    return false;
  }

  return true;
}

bool genfun_method_bodies(compile_t* c, reach_type_t* t)
{
  switch(t->underlying)
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      break;

    default:
      return true;
  }

  if(!bare_lambda_forms_match(c, t))
    return false;

  size_t i = HASHMAP_BEGIN;
  reach_method_name_t* n;

  while((n = reach_method_names_next(&t->methods, &i)) != NULL)
  {
    size_t j = HASHMAP_BEGIN;
    reach_method_t* m;

    // First pass: non-forwarding methods (generates handlers that forwarding
    // dispatch cases will reference).
    while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
    {
      if(!m->forwarding)
      {
        if(!genfun_method(c, t, n, m))
        {
          if(!codegen_has_errors(c))
          {
            pony_assert(m->fun != NULL);
            ast_error(c->opt->check.errors, m->fun->ast,
              "internal failure: code generation failed for method %s",
              m->full_name);
          }

          return false;
        }
      }
    }

    // Second pass: forwarding methods (may need handlers from first pass).
    j = HASHMAP_BEGIN;
    while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
    {
      if(m->forwarding)
      {
        if(!genfun_method(c, t, n, m))
        {
          if(!codegen_has_errors(c))
          {
            pony_assert(m->fun != NULL);
            ast_error(c->opt->check.errors, m->fun->ast,
              "internal failure: code generation failed for method %s",
              m->full_name);
          }

          return false;
        }
      }
    }
  }

  return true;
}

static bool need_primitive_call(compile_t* c, const char* method)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if(t->underlying != TK_PRIMITIVE)
      continue;

    reach_method_name_t* n = reach_method_name(t, method);

    if(n == NULL)
      continue;

    return true;
  }

  return false;
}

static void primitive_call(compile_t* c, const char* method)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if(t->underlying != TK_PRIMITIVE)
      continue;

    // The runtime calls a primitive's _init and _final on a val.
    // reachable_method in reach/reach.c always adds that version.
    reach_method_t* m = reach_method(t, TK_VAL, method, NULL, c->opt);
    pony_assert((m != NULL) || (reach_method_name(t, method) == NULL));

    if((m == NULL) || ifdef_excludes_method(m->fun->ast, c->opt))
      continue;

    compile_type_t* c_t = (compile_type_t*)t->c_type;
    compile_method_t* c_m = (compile_method_t*)m->c_method;
    LLVMValueRef resolved_fn = codegen_resolve_function(c, c_m->func);
    LLVMValueRef resolved_inst = codegen_resolve_global(c, c_t->instance);
    LLVMValueRef value = codegen_call(c, LLVMGlobalGetValueType(resolved_fn),
      resolved_fn, &resolved_inst, 1, true);

    if(c->str__final == method)
      LLVMSetInstructionCallConv(value, LLVMCCallConv);
  }
}

void genfun_primitive_calls(compile_t* c)
{
  LLVMTypeRef fn_type = NULL;

  if(need_primitive_call(c, c->str__init))
  {
    fn_type = LLVMFunctionType(c->void_type, NULL, 0, false);
    // The dot keeps these names apart from the name of an export, which has
    // only letters, digits and underscores.
    const char* fn_name = genname_program_fn(c->filename, ".primitives_init",
      c->opt->strtab);
    c->primitives_init = LLVMAddFunction(c->module, fn_name, fn_type);

    codegen_startfun(c, c->primitives_init, NULL, NULL, NULL, false);
    primitive_call(c, c->str__init);
    genfun_build_ret_void(c);
    codegen_finishfun(c);
  }

  if(need_primitive_call(c, c->str__final))
  {
    if(fn_type == NULL)
      fn_type = LLVMFunctionType(c->void_type, NULL, 0, false);
    const char* fn_name = genname_program_fn(c->filename, ".primitives_final",
      c->opt->strtab);
    c->primitives_final = LLVMAddFunction(c->module, fn_name, fn_type);

    codegen_startfun(c, c->primitives_final, NULL, NULL, NULL, false);
    primitive_call(c, c->str__final);
    genfun_build_ret_void(c);
    codegen_finishfun(c);
  }
}
