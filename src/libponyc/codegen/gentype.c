#include "gentype.h"
#include "genbox.h"
#include "gendesc.h"
#include "genexpr.h"
#include "genfun.h"
#include "genident.h"
#include "genname.h"
#include "genopt.h"
#include "genprim.h"
#include "genreference.h"
#include "gentrace.h"
#include "../ast/id.h"
#include "../expr/lambda.h"
#include "../pkg/package.h"
#include "../type/cap.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../../libponyrt/gc/embedflags.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdlib.h>
#include <string.h>
#include <llvm-c/DebugInfo.h>

static void compile_type_free(void* p)
{
  POOL_FREE(compile_type_t, p);
}

static void allocate_compile_types(compile_t* c)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    compile_type_t* c_t = POOL_ALLOC(compile_type_t);
    memset(c_t, 0, sizeof(compile_type_t));
    c_t->free_fn = compile_type_free;
    t->c_type = (compile_opaque_t*)c_t;

    if((c->per_module_count > 0) && (ast_id(t->ast) == TK_NOMINAL))
    {
      ast_t* def = (ast_t*)ast_data(t->ast);
      ast_t* pkg = ast_nearest(def, TK_MODULE);
      c_t->module_index = codegen_module_index_for_module(c, pkg);
    }

    genfun_allocate_compile_methods(c, t);
  }
}

static bool make_opaque_struct(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  switch(ast_id(t->ast))
  {
    case TK_NOMINAL:
    {
      switch(t->underlying)
      {
        case TK_INTERFACE:
        case TK_TRAIT:
          c_t->use_type = c->ptr;
          c_t->mem_type = c->ptr;
          return true;

        default: {}
      }

      // Find the primitive type, if there is one.
      AST_GET_CHILDREN(t->ast, pkg, id);
      const char* mod_name = ast_name(pkg);
      const char* name = ast_name(id);

      char* triple = c->opt->triple;
      bool ilp32 = target_is_ilp32(triple);
      bool llp64 = target_is_llp64(triple);
      bool lp64 = target_is_lp64(triple);

      if(mod_name == c->str_builtin)
      {
        if(name == c->str_I8)
          c_t->primitive = c->i8;
        else if(name == c->str_U8)
          c_t->primitive = c->i8;
        else if(name == c->str_I16)
          c_t->primitive = c->i16;
        else if(name == c->str_U16)
          c_t->primitive = c->i16;
        else if(name == c->str_I32)
          c_t->primitive = c->i32;
        else if(name == c->str_U32)
          c_t->primitive = c->i32;
        else if(name == c->str_I64)
          c_t->primitive = c->i64;
        else if(name == c->str_U64)
          c_t->primitive = c->i64;
        else if(name == c->str_I128)
          c_t->primitive = c->i128;
        else if(name == c->str_U128)
          c_t->primitive = c->i128;
        else if(ilp32 && name == c->str_ILong)
          c_t->primitive = c->i32;
        else if(ilp32 && name == c->str_ULong)
          c_t->primitive = c->i32;
        else if(ilp32 && name == c->str_ISize)
          c_t->primitive = c->i32;
        else if(ilp32 && name == c->str_USize)
          c_t->primitive = c->i32;
        else if(lp64 && name == c->str_ILong)
          c_t->primitive = c->i64;
        else if(lp64 && name == c->str_ULong)
          c_t->primitive = c->i64;
        else if(lp64 && name == c->str_ISize)
          c_t->primitive = c->i64;
        else if(lp64 && name == c->str_USize)
          c_t->primitive = c->i64;
        else if(llp64 && name == c->str_ILong)
          c_t->primitive = c->i32;
        else if(llp64 && name == c->str_ULong)
          c_t->primitive = c->i32;
        else if(llp64 && name == c->str_ISize)
          c_t->primitive = c->i64;
        else if(llp64 && name == c->str_USize)
          c_t->primitive = c->i64;
        else if(name == c->str_F32)
          c_t->primitive = c->f32;
        else if(name == c->str_F64)
          c_t->primitive = c->f64;
        else if(name == c->str_Bool)
        {
          c_t->primitive = c->i1;
          c_t->use_type = c->i1;

          // The memory representation of Bool is 32 bits wide on Darwin PPC32,
          // 8 bits wide everywhere else.
          if(target_is_ppc(triple) && ilp32 && target_is_macosx(triple))
            c_t->mem_type = c->i32;
          else
            c_t->mem_type = c->i8;

          return true;
        }
        else if(name == c->str_Pointer)
        {
          c_t->use_type = c->ptr;
          c_t->mem_type = c->ptr;
          return true;
        }
        else if(name == c->str_NullablePointer)
        {
          c_t->use_type = c->ptr;
          c_t->mem_type = c->ptr;
          return true;
        }
      }

      if(t->bare_method == NULL)
      {
        c_t->structure = LLVMStructCreateNamed(c->context, t->name);
        c_t->structure_ptr = c->ptr;

        if(c_t->primitive != NULL)
          c_t->use_type = c_t->primitive;
        else
          c_t->use_type = c_t->structure_ptr;

        c_t->mem_type = c_t->use_type;
      } else {
        c_t->structure = c->ptr;
        c_t->structure_ptr = c->ptr;
        c_t->use_type = c->ptr;
        c_t->mem_type = c->ptr;
      }

      return true;
    }

    case TK_TUPLETYPE:
      c_t->primitive = LLVMStructCreateNamed(c->context, t->name);
      c_t->use_type = c_t->primitive;
      c_t->mem_type = c_t->primitive;
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // Just a raw object pointer.
      c_t->use_type = c->ptr;
      c_t->mem_type = c->ptr;
      return true;

    default: {}
  }

  pony_assert(0);
  return false;
}

static void make_debug_basic(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  uint64_t size = LLVMABISizeOfType(c->target_data, c_t->primitive);
  uint64_t align = LLVMABIAlignmentOfType(c->target_data, c_t->primitive);
  unsigned encoding;

  if(is_bool(t->ast))
  {
    encoding = DW_ATE_boolean;
  } else if(is_float(t->ast)) {
    encoding = DW_ATE_float;
  } else if(is_signed(t->ast)) {
    encoding = DW_ATE_signed;
  } else {
    encoding = DW_ATE_unsigned;
  }

  (void)align;
  c_t->di_type = LLVMDIBuilderCreateBasicType(c->di, t->name, strlen(t->name),
    8 * size, encoding, LLVMDIFlagZero);
}

static void make_debug_prototype(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  c_t->di_type = LLVMDIBuilderCreateReplaceableStruct(c->di,
    t->name, c->di_unit, c_t->di_file, (unsigned)ast_line(t->ast));

  if(t->underlying != TK_TUPLETYPE)
  {
    c_t->di_type_embed = c_t->di_type;
    uint64_t size_bytes = LLVMABISizeOfType(c->target_data, c_t->mem_type);
    uint32_t align_bytes = LLVMABIAlignmentOfType(c->target_data, c_t->mem_type);

    c_t->di_type = LLVMDIBuilderCreatePointerType(c->di, c_t->di_type_embed,
      size_bytes * 8, align_bytes * 8, 0, 0, 0);
  }
}

static void make_debug_info(compile_t* c, reach_type_t* t)
{
  ast_t* def = (ast_t*)ast_data(t->ast);
  source_t* source;

  if(def != NULL)
    source = ast_source(def);
  else
    source = ast_source(t->ast);

  compile_type_t* c_t = (compile_type_t*)t->c_type;
  c_t->di_file = codegen_difile_of(c, source);

  switch(t->underlying)
  {
    case TK_TUPLETYPE:
    case TK_STRUCT:
      make_debug_prototype(c, t);
      return;

    case TK_PRIMITIVE:
    {
      if(c_t->primitive != NULL)
        make_debug_basic(c, t);
      else
        make_debug_prototype(c, t);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_CLASS:
    case TK_ACTOR:
      make_debug_prototype(c, t);
      return;

    default: {}
  }

  pony_assert(0);
}

static void make_box_type(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(c_t->primitive == NULL)
    return;

  const char* box_name = genname_box(t->name, c->opt->strtab);
  c_t->structure = LLVMStructCreateNamed(c->context, box_name);

  LLVMTypeRef elements[2];
  elements[0] = c->ptr;
  elements[1] = c_t->mem_type;
  LLVMStructSetBody(c_t->structure, elements, 2, false);

  c_t->structure_ptr = c->ptr;
}

static void make_global_instance(compile_t* c, reach_type_t* t)
{
  // Not a primitive type.
  if(t->underlying != TK_PRIMITIVE)
    return;

  compile_type_t* c_t = (compile_type_t*)t->c_type;

  // No instance for machine word types.
  if(c_t->primitive != NULL)
    return;

  if(t->bare_method != NULL)
    return;

  // share_global_instances gives it the instance of another type.
  if(reach_instance_type(t) != t)
    return;

  // Create a unique global instance.
  const char* inst_name = genname_instance(t->name, c->opt->strtab);
  LLVMValueRef value = LLVMConstNamedStruct(c_t->structure, &c_t->desc, 1);
  c_t->instance = LLVMAddGlobal(c->module, c_t->structure, inst_name);
  LLVMSetInitializer(c_t->instance, value);
  LLVMSetGlobalConstant(c_t->instance, true);
  LLVMSetLinkage(c_t->instance, LLVMExternalLinkage);
  codegen_place_in_constant_section(c, c_t->instance);
}

static void share_global_instances(compile_t* c)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if((t->underlying != TK_PRIMITIVE) || (t->bare_method != NULL))
      continue;

    reach_type_t* owner = reach_instance_type(t);

    if(owner == t)
      continue;

    LLVMValueRef instance = ((compile_type_t*)owner->c_type)->instance;
    pony_assert(instance != NULL);
    ((compile_type_t*)t->c_type)->instance = instance;
  }
}

static void make_get_behavior_name(compile_t* c, reach_type_t* t)
{
  // Do nothing if we're not an actor.
  if(t->underlying != TK_ACTOR)
    return;

  // Create a dispatch function.
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  const char* get_behavior_name_name = genname_get_behavior_name(t->name, c->opt->strtab);
  c_t->get_behavior_name_fn = codegen_addfun(c, get_behavior_name_name, c->get_behavior_name_fn, true);
  LLVMSetFunctionCallConv(c_t->get_behavior_name_fn, LLVMCCallConv);
  LLVMSetLinkage(c_t->get_behavior_name_fn, LLVMExternalLinkage);
  codegen_startfun(c, c_t->get_behavior_name_fn, NULL, NULL, NULL, false);

  LLVMBasicBlockRef default_block = codegen_block(c, "default");

  // Read the message ID.
  LLVMValueRef msg_id = LLVMGetParam(c_t->get_behavior_name_fn, 0);

  // Store a reference to the dispatch switch. When we build behaviours, we
  // will add cases to this switch statement based on message ID.
  c_t->get_behavior_name_switch = LLVMBuildSwitch(c->builder, msg_id, default_block, 0);

  // Mark the default case as unreachable.
  LLVMPositionBuilderAtEnd(c->builder, default_block);
  const char* name = genname_behavior_name(t->name, "*UNKNOWN*", c->opt->strtab);
  LLVMValueRef ret = codegen_string(c, name, strlen(name));
  genfun_build_ret(c, ret);

  codegen_finishfun(c);
}

static void make_dispatch(compile_t* c, reach_type_t* t)
{
  // Do nothing if we're not an actor.
  if(t->underlying != TK_ACTOR)
    return;

  // Create a dispatch function.
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  const char* dispatch_name = genname_dispatch(t->name, c->opt->strtab);
  c_t->dispatch_fn = codegen_addfun(c, dispatch_name, c->dispatch_fn, true);
  LLVMSetFunctionCallConv(c_t->dispatch_fn, LLVMCCallConv);
  LLVMSetLinkage(c_t->dispatch_fn, LLVMExternalLinkage);
  genfun_mark_never_recurses(c, c_t->dispatch_fn);
  codegen_startfun(c, c_t->dispatch_fn, NULL, NULL, NULL, false);

  LLVMBasicBlockRef unreachable = codegen_block(c, "unreachable");

  // Read the message ID.
  LLVMValueRef msg = LLVMGetParam(c_t->dispatch_fn, 2);
  LLVMValueRef id_ptr = LLVMBuildStructGEP2(c->builder, c->msg_type, msg, 1, "");
  LLVMTypeRef id_type = LLVMStructGetTypeAtIndex(c->msg_type, 1);
  LLVMValueRef id = LLVMBuildLoad2(c->builder, id_type, id_ptr, "id");

  // Store a reference to the dispatch switch. When we build behaviours, we
  // will add cases to this switch statement based on message ID.
  c_t->dispatch_switch = LLVMBuildSwitch(c->builder, id, unreachable, 0);

  // Mark the default case as unreachable.
  LLVMPositionBuilderAtEnd(c->builder, unreachable);
  LLVMBuildUnreachable(c->builder);

  codegen_finishfun(c);
}

static bool make_struct(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  LLVMTypeRef type;
  bool packed = false;

  if(t->bare_method != NULL)
    return true;

  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
      return true;

    case TK_TUPLETYPE:
      type = c_t->primitive;
      break;

    case TK_STRUCT:
    {
      // Pointer and NullablePointer will have no structure.
      if(c_t->structure == NULL)
        return true;

      type = c_t->structure;
      ast_t* def = (ast_t*)ast_data(t->ast);
      if(ast_has_annotation(def, "packed", c->opt->strtab))
        packed = true;

      break;
    }

    case TK_PRIMITIVE:
      // Machine words will have a primitive.
      if(c_t->primitive != NULL)
      {
        // For machine words, the allocated size is the boxed size.
        c_t->alloc_size = (size_t)LLVMABISizeOfType(c->target_data,
          c_t->structure);
        return true;
      }

      type = c_t->structure;
      break;

    case TK_CLASS:
    case TK_ACTOR:
      type = c_t->structure;
      break;

    default:
      pony_assert(0);
      return false;
  }

  // A tuple's fields are the elements of its unboxed type (c_t->primitive).
  uint32_t extra =
    (t->underlying == TK_TUPLETYPE) ? 0 : gentype_field_index(t, 0);
  size_t buf_size = (t->field_count + extra) * sizeof(LLVMTypeRef);
  LLVMTypeRef* elements = (LLVMTypeRef*)ponyint_pool_alloc_size(buf_size);

  // Create the type descriptor as element 0.
  if(extra > 0)
    elements[0] = c->ptr;

  // Create the actor pad as element 1.
  if(extra > 1)
    elements[1] = c->actor_pad;

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    compile_type_t* f_c_t = (compile_type_t*)t->fields[i].type->c_type;

    if(t->fields[i].embed)
      elements[i + extra] = f_c_t->structure;
    else
      elements[i + extra] = f_c_t->mem_type;

    if(elements[i + extra] == NULL)
    {
      pony_assert(0);
      return false;
    }
  }

  LLVMStructSetBody(type, elements, t->field_count + extra, packed);
  ponyint_pool_free_size(buf_size, elements);
  return true;
}

static bool embed_has_no_size(compile_t* c, reach_type_t* t, uint32_t i)
{
  if(!t->fields[i].embed)
    return false;

  compile_type_t* f_c_t = (compile_type_t*)t->fields[i].type->c_type;
  return LLVMABISizeOfType(c->target_data, f_c_t->structure) == 0;
}

// Whether an embedded field with no size is at the end of t, either directly
// or through an embedded field that ends where t ends.
static bool ends_in_no_size(compile_t* c, reach_type_t* t)
{
  if((t->underlying != TK_STRUCT) && (t->underlying != TK_CLASS) &&
    (t->underlying != TK_ACTOR))
    return false;

  compile_type_t* c_t = (compile_type_t*)t->c_type;
  uint64_t size = LLVMABISizeOfType(c->target_data, c_t->structure);

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    if(!t->fields[i].embed)
      continue;

    uint64_t offset = LLVMOffsetOfElement(c->target_data, c_t->structure,
      gentype_field_index(t, i));
    compile_type_t* f_c_t = (compile_type_t*)t->fields[i].type->c_type;
    uint64_t f_size = LLVMABISizeOfType(c->target_data, f_c_t->structure);

    if(offset + f_size != size)
      continue;

    if((f_size == 0) || ends_in_no_size(c, t->fields[i].type))
      return true;
  }

  return false;
}

// The size of an allocated object of t. A field with no size at the end of t
// has the address one past the end of t's structure, and the GC finds the
// object that holds an address by the heap slot or actor allocation the
// address is in. One more byte puts that address inside the holder. A type
// with no size keeps size 0, because the runtime traces a type whose
// descriptor size is 0 as opaque; gencall_allocstruct still gives its objects
// a byte. The LLVM structure doesn't change, so field offsets and the size of
// t where it is embedded stay the same as in C.
static size_t alloc_size_of(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  size_t size = (size_t)LLVMABISizeOfType(c->target_data, c_t->structure);

  if((size > 0) && ends_in_no_size(c, t))
    size++;

  return size;
}

static LLVMMetadataRef make_debug_field(compile_t* c, reach_type_t* t,
  uint32_t i)
{
  const char* name;
  char buf[32];
  LLVMDIFlags flags = LLVMDIFlagZero;
  uint64_t offset = 0;
  ast_t* ast;
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(t->underlying != TK_TUPLETYPE)
  {
    ast_t* def = (ast_t*)ast_data(t->ast);
    ast_t* members = ast_childidx(def, 4);
    ast = ast_childidx(members, i);
    // The field that holds a bound argument of a partial application has the
    // parameter's name in the source.
    name = has_generated_names(def, c->opt) ?
      ast_nice_name(ast_child(ast)) : ast_name(ast_child(ast));

    if(is_name_private(name))
      flags = (LLVMDIFlags)(flags | LLVMDIFlagPrivate);

    offset = LLVMOffsetOfElement(c->target_data, c_t->structure,
      gentype_field_index(t, i));
  } else {
    snprintf(buf, 32, "_%d", i + 1);
    name = buf;
    ast = t->ast;
    offset = LLVMOffsetOfElement(c->target_data, c_t->primitive, i);
  }

  LLVMTypeRef type;
  LLVMMetadataRef di_type;
  compile_type_t* f_c_t = (compile_type_t*)t->fields[i].type->c_type;

  if(t->fields[i].embed)
  {
    type = f_c_t->structure;
    di_type = f_c_t->di_type_embed;
  } else {
    type = f_c_t->mem_type;
    di_type = f_c_t->di_type;
  }

  uint64_t size = LLVMABISizeOfType(c->target_data, type);
  uint64_t align = LLVMABIAlignmentOfType(c->target_data, type);

  return LLVMDIBuilderCreateMemberType(c->di, c->di_unit, name, strlen(name),
    c_t->di_file, (unsigned)ast_line(ast), 8 * size, (uint32_t)(8 * align),
    8 * offset, flags, di_type);
}

static void make_debug_fields(compile_t* c, reach_type_t* t)
{
  LLVMMetadataRef* fields = NULL;
  size_t fields_buf_size = 0;

  if(t->field_count > 0)
  {
    fields_buf_size = t->field_count * sizeof(LLVMMetadataRef);
    fields = (LLVMMetadataRef*)ponyint_pool_alloc_size(fields_buf_size);

    for(uint32_t i = 0; i < t->field_count; i++)
      fields[i] = make_debug_field(c, t, i);
  }

  LLVMTypeRef type;
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(t->underlying != TK_TUPLETYPE)
    type = c_t->structure;
  else
    type = c_t->primitive;

  uint64_t size = 0;
  uint64_t align = 0;

  if(type != NULL)
  {
    size = LLVMABISizeOfType(c->target_data, type);
    align = LLVMABIAlignmentOfType(c->target_data, type);
  }

  LLVMMetadataRef di_type = LLVMDIBuilderCreateStructType(c->di, c->di_unit,
    t->name, strlen(t->name), c_t->di_file, (unsigned) ast_line(t->ast),
    8 * size, (uint32_t)(8 * align), LLVMDIFlagZero, 0, fields, t->field_count,
    0, 0, t->name, strlen(t->name));

  if(fields != NULL)
    ponyint_pool_free_size(fields_buf_size, fields);

  if(t->underlying != TK_TUPLETYPE)
  {
    LLVMMetadataReplaceAllUsesWith(c_t->di_type_embed, di_type);
    c_t->di_type_embed = di_type;
  } else {
    LLVMMetadataReplaceAllUsesWith(c_t->di_type, di_type);
    c_t->di_type = di_type;
  }
}

static void make_debug_final(compile_t* c, reach_type_t* t)
{
  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      make_debug_fields(c, t);
      return;

    case TK_PRIMITIVE:
    {
      compile_type_t* c_t = (compile_type_t*)t->c_type;
      if(c_t->primitive == NULL)
        make_debug_fields(c, t);
      return;
    }

    default: {}
  }

  pony_assert(0);
}

static void make_intrinsic_methods(compile_t* c, reach_type_t* t)
{
  if(t->can_be_boxed)
  {
    gen_digestof_fun(c, t);
    if(ast_id(t->ast) == TK_TUPLETYPE)
      gen_is_tuple_fun(c, t);
  }

  if(ast_id(t->ast) != TK_NOMINAL)
    return;

  // Find the primitive type, if there is one.
  AST_GET_CHILDREN(t->ast, pkg, id);
  const char* mod_name = ast_name(pkg);
  const char* name = ast_name(id);

  if(mod_name == c->str_builtin)
  {
    if(name == c->str_Pointer)
      genprim_pointer_methods(c, t);
    else if(name == c->str_NullablePointer)
      genprim_nullable_pointer_methods(c, t);
    else if(name == c->str_DoNotOptimise)
      genprim_donotoptimise_methods(c, t);
    else if(name == c->str_Platform)
      genprim_platform_methods(c, t);
  }
}

static bool make_trace(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(c_t->trace_fn == NULL)
    return true;

  if(t->underlying == TK_CLASS)
  {
    // Special case the array trace function.
    AST_GET_CHILDREN(t->ast, pkg, id);
    const char* mod_name = ast_name(pkg);
    const char* name = ast_name(id);

    if((mod_name == c->str_builtin) && (name == c->str_Array))
    {
      genprim_array_trace(c, t);
      return true;
    }
  }

  // Generate the trace function.
  codegen_startfun(c, c_t->trace_fn, NULL, NULL, NULL, false);
  LLVMSetFunctionCallConv(c_t->trace_fn, LLVMCCallConv);
  LLVMSetLinkage(c_t->trace_fn, LLVMExternalLinkage);

  LLVMValueRef ctx = LLVMGetParam(c_t->trace_fn, 0);
  LLVMValueRef object = LLVMGetParam(c_t->trace_fn, 1);

  LLVMTypeRef structure = c_t->structure;
  bool boxed_tuple = t->underlying == TK_TUPLETYPE;

  if(boxed_tuple)
  {
    // A tuple has a trace function only in a program that takes the fallback
    // (gentrace.c, takes_fallback). Skip over the box's descriptor now. It
    // avoids multi-level GEPs later.
    object = LLVMBuildStructGEP2(c->builder, c_t->structure, object, 1, "");
    structure = c_t->primitive;
  }

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    reach_field_t* f = &t->fields[i];
    compile_type_t* f_c_t = (compile_type_t*)f->type->c_type;

    if(!f->embed)
    {
      // Call the trace function indirectly depending on rcaps.
      uint32_t index = boxed_tuple ? i : gentype_field_index(t, i);
      LLVMValueRef field = LLVMBuildStructGEP2(c->builder, structure, object,
        index, "");
      field = LLVMBuildLoad2(c->builder, f_c_t->mem_type, field, "");
      ast_t* field_type = f->ast;
      field = gen_assign_cast(c, f_c_t->use_type, field, field_type);
      gentrace(c, ctx, field, field_type);
    } else {
      // Call the trace function directly without marking the field.
      LLVMValueRef trace_fn = f_c_t->trace_fn;

      if(trace_fn != NULL)
      {
        trace_fn = codegen_resolve_function(c, trace_fn);
        LLVMTypeRef trace_fn_type = LLVMGlobalGetValueType(trace_fn);
        LLVMValueRef args[2];
        args[0] = ctx;
        args[1] = gentype_embed_ptr(c, t, object, i);

        LLVMBuildCall2(c->builder, trace_fn_type, trace_fn, args, 2, "");
      }
    }
  }

  genfun_build_ret_void(c);
  codegen_finishfun(c);
  return true;
}

// Sets a flag on every type embedded in t, directly or through other embedded
// objects.
static void flag_embedded(reach_type_t* t, uint8_t flag)
{
  for(uint32_t i = 0; i < t->field_count; i++)
  {
    if(!t->fields[i].embed)
      continue;

    compile_type_t* f_c_t = (compile_type_t*)t->fields[i].type->c_type;

    if((f_c_t->embed_flags & flag) == 0)
    {
      f_c_t->embed_flags |= flag;
      flag_embedded(t->fields[i].type, flag);
    }
  }
}

LLVMValueRef gentype_embed_ptr(compile_t* c, reach_type_t* t,
  LLVMValueRef object, uint32_t index)
{
  pony_assert(t->fields[index].embed);

  compile_type_t* c_t = (compile_type_t*)t->c_type;
  return LLVMBuildStructGEP2(c->builder, c_t->structure, object,
    gentype_field_index(t, index), "");
}

uint32_t gentype_field_index(reach_type_t* t, uint32_t index)
{
  if(t->underlying != TK_STRUCT)
    index++;

  if(t->underlying == TK_ACTOR)
    index++;

  return index;
}

reach_type_t* gentype_first_embed(compile_t* c, reach_type_t* t)
{
  if(t->underlying != TK_STRUCT)
    return NULL;

  compile_type_t* c_t = (compile_type_t*)t->c_type;

  // A struct has no header, so an embedded field at offset 0 shares the
  // struct's address. Fields with no size can also sit at offset 0; the one
  // with a non-zero size is the object that starts the struct.
  for(uint32_t i = 0; i < t->field_count; i++)
  {
    if(LLVMOffsetOfElement(c->target_data, c_t->structure, i) != 0)
      return NULL;

    if(t->fields[i].embed && !embed_has_no_size(c, t, i))
      return t->fields[i].type;
  }

  return NULL;
}

// Flags as routed the type of each field with a size embedded in t that
// starts at offset in t. A field nested deeper that starts at the same offset
// is the first field of a struct, which compute_embed_flags routes through
// gentype_first_embed.
static void route_at(compile_t* c, reach_type_t* t, uint64_t offset)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    if(!t->fields[i].embed || embed_has_no_size(c, t, i))
      continue;

    if(LLVMOffsetOfElement(c->target_data, c_t->structure,
      gentype_field_index(t, i)) == offset)
    {
      compile_type_t* f_c_t = (compile_type_t*)t->fields[i].type->c_type;
      f_c_t->embed_flags |= PONY_EMBED_ROUTED;
    }
  }
}

// Flags as routed each type with a size that shares its address with a field
// with no size embedded in t, where t starts at base in root. A field with no
// size has its C address, so it shares its address with whatever starts at
// its offset: root when root is a struct and the offset is 0, or another
// embedded field. A field at the end of a root that Pony allocates is inside
// root's allocation (see alloc_size_of), so it shares no address outside
// root.
static void route_at_no_size(compile_t* c, reach_type_t* root,
  reach_type_t* t, uint64_t base)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    if(!t->fields[i].embed)
      continue;

    uint64_t offset = base + LLVMOffsetOfElement(c->target_data,
      c_t->structure, gentype_field_index(t, i));

    if(embed_has_no_size(c, t, i))
    {
      if((offset == 0) && (root->underlying == TK_STRUCT))
        ((compile_type_t*)root->c_type)->embed_flags |= PONY_EMBED_ROUTED;

      route_at(c, root, offset);
    } else {
      route_at_no_size(c, root, t->fields[i].type, offset);
    }
  }
}

// Whether a finaliser that runs for an object of type t needs what the object
// refers to (final_needs_refs in reach.h). The finalisers that run are the
// _final of t and those of its embedded fields, at any depth
// (call_embed_finalisers in genfun.c).
static bool finalisers_need_refs(compile_t* c, reach_type_t* t)
{
  // A type that embeds an object with a finaliser has one too.
  if(((compile_type_t*)t->c_type)->final_fn == NULL)
    return false;

  reach_method_t* m = reach_method(t, TK_BOX, c->str__final, NULL, c->opt);
  pony_assert(m != NULL);

  if(m->final_needs_refs)
    return true;

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    if(t->fields[i].embed && finalisers_need_refs(c, t->fields[i].type))
      return true;
  }

  return false;
}

// Records the PONY_EMBED_* flags and PONY_FINAL_NEEDS_NO_REFS
// (gc/embedflags.h) of each type.
static void compute_embed_flags(compile_t* c)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    compile_type_t* c_t = (compile_type_t*)t->c_type;

    // Only a class instance is an object that a collection can keep for its
    // finaliser.
    if((t->underlying == TK_CLASS) && (c_t->final_fn != NULL) &&
      !finalisers_need_refs(c, t))
      c_t->embed_flags |= PONY_FINAL_NEEDS_NO_REFS;

    for(uint32_t f = 0; f < t->field_count; f++)
    {
      if(!t->fields[f].embed)
        continue;

      compile_type_t* f_c_t = (compile_type_t*)t->fields[f].type->c_type;

      if(t->underlying == TK_ACTOR)
        c_t->embed_flags |= PONY_EMBED_ACTOR_LOOKUP;

      if(embed_has_no_size(c, t, f))
        f_c_t->embed_flags |= PONY_EMBED_ROUTED;
    }

    route_at_no_size(c, t, t, 0);

    if(t->underlying == TK_ACTOR)
      flag_embedded(t, PONY_EMBED_IN_ACTOR);

    reach_type_t* first = gentype_first_embed(c, t);

    if(first != NULL)
    {
      // The struct and its first embedded field share an address.
      c_t->embed_flags |= PONY_EMBED_ROUTED;
      ((compile_type_t*)first->c_type)->embed_flags |=
        PONY_EMBED_ROUTED | PONY_EMBED_AT_START;
    }
  }
}

static void switch_to_type_module(compile_t* c, reach_type_t* t)
{
  if(c->per_module_count > 0)
  {
    compile_type_t* c_t = (compile_type_t*)t->c_type;
    codegen_switch_module(c, c_t->module_index);
  }
}

static bool generate_types(compile_t* c)
{
  reach_type_t* t;
  size_t i;

  // A run that hit the type depth/size limit left partially-built stub types
  // behind; the codegen drivers must fail before reaching codegen. Assert the
  // contract here so a future driver that forgets the reach_limit_exceeded
  // check fails loudly in debug builds instead of generating code for stubs.
  pony_assert(!reach_limit_exceeded(c->reach));

  if(target_is_ilp32(c->opt->triple))
    c->trait_bitmap_size = ((c->reach->trait_type_count + 31) & ~31) >> 5;
  else
    c->trait_bitmap_size = ((c->reach->trait_type_count + 63) & ~63) >> 6;

  allocate_compile_types(c);
  genprim_builtins(c);

  if(c->opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Data prototypes\n");

  i = HASHMAP_BEGIN;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    switch_to_type_module(c, t);

    if(!make_opaque_struct(c, t))
      return false;

    gendesc_type(c, t);
    make_debug_info(c, t);
    make_box_type(c, t);
    make_dispatch(c, t);
    make_get_behavior_name(c, t);
    gentrace_prototype(c, t);
  }

  // Numeric size table goes in the main module.
  if(c->per_module_count > 0)
    codegen_switch_module(c, 0);
  c->numeric_sizes = gen_numeric_size_table(c);

  if(c->opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Data types\n");

  i = HASHMAP_BEGIN;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    switch_to_type_module(c, t);

    if(!make_struct(c, t))
      return false;

    make_global_instance(c, t);
  }

  share_global_instances(c);

  // Cache the instance of None, which is used as the return value for
  // behaviour calls.
  t = reach_type_name(c->reach, "None", c->opt);
  pony_assert(t != NULL);
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  c->none_instance = c_t->instance;

  if(c->opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Function prototypes\n");

  i = HASHMAP_BEGIN;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    switch_to_type_module(c, t);
    compile_type_t* c_t = (compile_type_t*)t->c_type;

    // For machine words and tuples, the allocated size is the boxed size.
    if(c_t->structure != NULL)
      c_t->alloc_size = alloc_size_of(c, t);

    make_debug_final(c, t);
    make_intrinsic_methods(c, t);

    if(!genfun_method_sigs(c, t))
      return false;
  }

  // Before any trace is generated, and after sizes are known.
  compute_embed_flags(c);

  if(c->opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Functions\n");

  i = HASHMAP_BEGIN;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    switch_to_type_module(c, t);

    if(!genfun_method_bodies(c, t))
      return false;
  }

  if(!genfun_gc_bodies(c))
    return false;

  // Primitive init/final go in the main module.
  if(c->per_module_count > 0)
    codegen_switch_module(c, 0);
  genfun_primitive_calls(c);

  if(c->opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Descriptors\n");

  i = HASHMAP_BEGIN;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    switch_to_type_module(c, t);

    if(!make_trace(c, t))
      return false;

    gendesc_init(c, t);
  }

  // After the last call to gentrace.
  gentrace_holder_bodies(c);

  // Switch back to the main module so program entry code emits into the right
  // place.
  if(c->per_module_count > 0)
    codegen_switch_module(c, 0);

  return true;
}

bool gentypes(compile_t* c)
{
  bool ok = generate_types(c);

  // genmatch, gentrace and gendesc hold an error for what they can't generate
  // and go on, so one compile can report several. It doesn't always report them
  // all: when no case of a match can be generated, the code after the match
  // isn't either. Code generation then stops before it writes a file.
  codegen_report_held(c);
  return ok && !codegen_has_errors(c);
}
