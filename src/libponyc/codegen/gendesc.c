#include "gendesc.h"
#include "gengc.h"
#include "../../common/lto_metadata.h"
#include "../../libponyrt/gc/embedflags.h"
#include "genbox.h"
#include "gencall.h"
#include "genexpr.h"
#include "genfun.h"
#include "genname.h"
#include "gentagged.h"
#include "genopt.h"
#include "gentype.h"
#include "../type/matchtype.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../ast/stringtab.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

static LLVMValueRef make_unbox_function(compile_t* c, reach_type_t* t,
  reach_method_t* m)
{
  // Create a new unboxing function that forwards to the real function. A bare
  // method has no receiver to unbox.
  pony_assert(m->cap != TK_AT);
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  LLVMValueRef resolved_func = codegen_resolve_function(c, c_m->func);
  LLVMTypeRef f_type = LLVMGlobalGetValueType(resolved_func);
  int count = LLVMCountParamTypes(f_type);

  // Leave space for a receiver if it's a constructor vtable entry.
  size_t buf_size = (count + 1) * sizeof(LLVMTypeRef);
  LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(buf_size);
  LLVMGetParamTypes(f_type, params);
  LLVMTypeRef ret_type = LLVMGetReturnType(f_type);

  // The unbox function returns whatever the real function returns. When the
  // real function is a partial-slot forwarding wrapper it already returns the
  // `{T, i1}` error-flag form, so no extra wrapping happens here: partiality
  // is segregated into its own vtable slot (and thus its own forwarding
  // function) by the mangled name.
  LLVMTypeRef unbox_ret_type = ret_type;

  const char* unbox_name = genname_unbox(m->full_name, c->opt->strtab);
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(ast_id(m->fun->ast) != TK_NEW)
  {
    // It's the same type, but it takes the boxed type instead of the primitive
    // type as the receiver.
    params[0] = c_t->structure_ptr;
  } else {
    // For a constructor, the unbox_fun has a receiver, even though the real
    // method does not.
    memmove(&params[1], &params[0], count * sizeof(LLVMTypeRef*));
    params[0] = c_t->structure_ptr;
    count++;
  }

  LLVMTypeRef unbox_type = LLVMFunctionType(unbox_ret_type, params, count,
    false);
  LLVMValueRef unbox_fun = codegen_addfun(c, unbox_name, unbox_type, true);
  codegen_startfun(c, unbox_fun, NULL, NULL, NULL, false);

  // For taggable types the pointer may be a tagged value, not a heap
  // object.
  LLVMValueRef this_ptr = LLVMGetParam(unbox_fun, 0);
  LLVMValueRef primitive = gen_unbox(c, t->ast_cap, this_ptr);

  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);

  if(ast_id(m->fun->ast) != TK_NEW)
  {
    // If it's not a constructor, pass the extracted primitive as the receiver.
    args[0] = primitive;

    for(int i = 1; i < count; i++)
      args[i] = LLVMGetParam(unbox_fun, i);
  } else {
    count--;

    for(int i = 0; i < count; i++)
      args[i] = LLVMGetParam(unbox_fun, i + 1);
  }

  LLVMValueRef result = codegen_call(c, LLVMGlobalGetValueType(resolved_func),
    resolved_func, args, count, true);

  genfun_build_ret(c, result);

  codegen_finishfun(c);

  ponyint_pool_free_size(buf_size, params);
  ponyint_pool_free_size(buf_size, args);
  return unbox_fun;
}

static LLVMValueRef make_desc_ptr(compile_t* c, LLVMValueRef func)
{
  return func == NULL ? LLVMConstNull(c->ptr) : func;
}

static LLVMValueRef* trait_bitmap32(compile_t* c, reach_type_t* t)
{
  size_t bm_size = c->trait_bitmap_size * sizeof(uint32_t);

  uint32_t* bm = (uint32_t*)ponyint_pool_alloc_size(bm_size);
  memset(bm, 0, bm_size);

  size_t i = HASHMAP_BEGIN;
  reach_type_t* provide;

  while((provide = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    pony_assert(provide->type_id != (uint32_t)-1);
    uint32_t index = provide->type_id >> 5;
    pony_assert(index < c->trait_bitmap_size);
    uint32_t bit = provide->type_id & 31;
    bm[index] |= 1 << bit;
  }

  LLVMValueRef* bitmap = (LLVMValueRef*)ponyint_pool_alloc_size(
    c->trait_bitmap_size * sizeof(LLVMValueRef));

  for(i = 0; i < c->trait_bitmap_size; i++)
    bitmap[i] = LLVMConstInt(c->intptr, bm[i], false);

  ponyint_pool_free_size(bm_size, bm);

  return bitmap;
}

static LLVMValueRef* trait_bitmap64(compile_t* c, reach_type_t* t)
{
  size_t bm_size = c->trait_bitmap_size * sizeof(uint64_t);

  uint64_t* bm = (uint64_t*)ponyint_pool_alloc_size(bm_size);
  memset(bm, 0, bm_size);

  size_t i = HASHMAP_BEGIN;
  reach_type_t* provide;

  while((provide = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    pony_assert(provide->type_id != (uint32_t)-1);
    uint64_t index = provide->type_id >> 6;
    pony_assert(index < c->trait_bitmap_size);
    uint64_t bit = provide->type_id & 63;
    bm[index] |= (uint64_t)1 << bit;
  }

  LLVMValueRef* bitmap = (LLVMValueRef*)ponyint_pool_alloc_size(
    c->trait_bitmap_size * sizeof(LLVMValueRef));

  for(i = 0; i < c->trait_bitmap_size; i++)
    bitmap[i] = LLVMConstInt(c->intptr, bm[i], false);

  ponyint_pool_free_size(bm_size, bm);

  return bitmap;
}

static LLVMValueRef make_trait_bitmap(compile_t* c, reach_type_t* t)
{
  LLVMTypeRef map_type = LLVMArrayType(c->intptr, c->trait_bitmap_size);

  if(t->bare_method != NULL)
    return LLVMConstNull(c->ptr);

  LLVMValueRef* bitmap;
  if(target_is_ilp32(c->opt->triple))
    bitmap = trait_bitmap32(c, t);
  else
    bitmap = trait_bitmap64(c, t);

  LLVMValueRef bitmap_array = LLVMConstArray(c->intptr, bitmap,
    c->trait_bitmap_size);

  ponyint_pool_free_size(c->trait_bitmap_size * sizeof(LLVMValueRef), bitmap);

  // Create a global to hold the array.
  const char* name = genname_traitmap(t->name, c->opt->strtab);
  LLVMValueRef global = LLVMAddGlobal(c->module, map_type, name);
  LLVMSetGlobalConstant(global, true);
  LLVMSetLinkage(global, LLVMExternalLinkage);
  LLVMSetInitializer(global, bitmap_array);

  return global;
}

static LLVMValueRef make_name(compile_t* c, reach_type_t* t)
{
  return codegen_string(c, t->name, strlen(t->name));
}

static LLVMValueRef make_field_count(compile_t* c, reach_type_t* t)
{
  if(t->underlying != TK_TUPLETYPE)
    return LLVMConstInt(c->i32, 0, false);

  return LLVMConstInt(c->i32, t->field_count, false);
}

static LLVMValueRef make_field_offset(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(t->field_count == 0)
  {
    if(c_t->primitive != NULL)
    {
      // Boxable numeric type: the value is at element 1 of the boxed struct.
      // Element 0 is the descriptor pointer. There can be padding between
      // them.
      return LLVMConstInt(c->i32,
        LLVMOffsetOfElement(c->target_data, c_t->structure, 1), false);
    }

    return LLVMConstInt(c->i32, 0, false);
  }

  return LLVMConstInt(c->i32,
    LLVMOffsetOfElement(c->target_data, c_t->structure,
      gentype_field_index(t, 0)), false);
}

static LLVMValueRef make_first_embed(compile_t* c, reach_type_t* t)
{
  reach_type_t* f = gentype_first_embed(c, t);

  if(f == NULL)
    return LLVMConstNull(c->ptr);

  return codegen_resolve_global(c, ((compile_type_t*)f->c_type)->desc);
}

static LLVMValueRef make_might_reference_actor(compile_t* c, reach_type_t* t)
{
  (void)t;

  return LLVMConstInt(c->i1, 1, false);
}

static LLVMValueRef make_field_list(compile_t* c, reach_type_t* t)
{
  // The list is an array of field descriptors.
  uint32_t count;

  if(t->underlying == TK_TUPLETYPE)
    count = t->field_count;
  else
    count = 0;

  LLVMTypeRef field_type = LLVMArrayType(c->field_descriptor, count);

  // If we aren't a tuple, return a null pointer to a list.
  if(count == 0)
    return LLVMConstNull(c->ptr);

  // Create a constant array of field descriptors.
  size_t buf_size = count * sizeof(LLVMValueRef);
  LLVMValueRef* list = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  for(uint32_t i = 0; i < count; i++)
  {
    LLVMValueRef fdesc[2];
    fdesc[0] = LLVMConstInt(c->i32, LLVMOffsetOfElement(c->target_data,
      c_t->primitive, i), false);
    compile_type_t* f_c_t = (compile_type_t*)t->fields[i].type->c_type;

    if(f_c_t->desc != NULL)
    {
      // We are a concrete type.
      fdesc[1] = codegen_resolve_global(c, f_c_t->desc);
    } else {
      // We aren't a concrete type.
      fdesc[1] = LLVMConstNull(c->ptr);
    }

    list[i] = LLVMConstStructInContext(c->context, fdesc, 2, false);
  }

  LLVMValueRef field_array = LLVMConstArray(c->field_descriptor, list, count);

  // Create a global to hold the array.
  const char* name = genname_fieldlist(t->name, c->opt->strtab);
  LLVMValueRef global = LLVMAddGlobal(c->module, field_type, name);
  LLVMSetGlobalConstant(global, true);
  LLVMSetLinkage(global, LLVMExternalLinkage);
  LLVMSetInitializer(global, field_array);

  ponyint_pool_free_size(buf_size, list);
  return global;
}

static LLVMValueRef make_vtable(compile_t* c, reach_type_t* t)
{
  if(t->vtable_size == 0)
    return LLVMConstArray(c->ptr, NULL, 0);

  size_t buf_size = t->vtable_size * sizeof(LLVMValueRef);
  LLVMValueRef* vtable = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);
  memset(vtable, 0, buf_size);
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  size_t i = HASHMAP_BEGIN;
  reach_method_name_t* n;

  while((n = reach_method_names_next(&t->methods, &i)) != NULL)
  {
    size_t j = HASHMAP_BEGIN;
    reach_method_t* m;

    while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
    {
      if(m->is_default_arg)
        continue;

      uint32_t index = m->vtable_index;
      pony_assert(index != (uint32_t)-1);
      pony_assert(vtable[index] == NULL);
      LLVMValueRef func = ((compile_method_t*)m->c_method)->func;

      if((c_t->primitive != NULL) && !m->internal && (m->cap != TK_AT))
      {
        func = make_unbox_function(c, t, m);
        vtable[index] = func;
      } else {
        vtable[index] = make_desc_ptr(c, codegen_resolve_function(c, func));
      }

      if(m->address_taken)
        gencall_extend_c_result(c, func, m->result->ast);

      if(m->c_callback_index != UINT32_MAX)
      {
        pony_assert(vtable[m->c_callback_index] == NULL);
        vtable[m->c_callback_index] = codegen_c_callback(c, func, false);
      }

      if(m->void_callback_index != UINT32_MAX)
      {
        pony_assert(vtable[m->void_callback_index] == NULL);
        vtable[m->void_callback_index] = codegen_c_callback(c, func, true);
      }
    }
  }

  for(uint32_t i = 0; i < t->vtable_size; i++)
  {
    if(vtable[i] == NULL)
      vtable[i] = LLVMConstNull(c->ptr);
  }

  LLVMValueRef r = LLVMConstArray(c->ptr, vtable, t->vtable_size);
  ponyint_pool_free_size(buf_size, vtable);
  return r;
}

void gendesc_basetype(compile_t* c, LLVMTypeRef desc_type)
{
  LLVMTypeRef params[DESC_LENGTH];

  params[DESC_ID] = c->i32;
  params[DESC_SIZE] = c->i32;
  params[DESC_FIELD_COUNT] = c->i32;
  params[DESC_FIELD_OFFSET] = c->i32;
  params[DESC_INSTANCE] = c->ptr;
  params[DESC_NAME] = c->ptr;
  params[DESC_GET_BEHAVIOR_NAME] = c->ptr;
  params[DESC_TRACE] = c->ptr;
  params[DESC_DISPATCH] = c->ptr;
  params[DESC_FINALISE] = c->ptr;
  params[DESC_EVENT_NOTIFY] = c->i32;
  params[DESC_MIGHT_REFERENCE_ACTOR] = c->i1;
  params[DESC_EMBED_FLAGS] = c->i8;
  params[DESC_TRAITS] = c->ptr;
  params[DESC_FIELDS] = c->ptr;
  params[DESC_VTABLE] = LLVMArrayType(c->ptr, 0);

  LLVMStructSetBody(desc_type, params, DESC_LENGTH, false);
}

void gendesc_type(compile_t* c, reach_type_t* t)
{
  switch(t->underlying)
  {
    case TK_TUPLETYPE:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      break;

    default:
      return;
  }

  const char* desc_name = genname_descriptor(t->name, c->opt->strtab);
  uint32_t vtable_size = t->vtable_size;

  if(t->underlying != TK_TUPLETYPE)
    vtable_size = t->vtable_size;

  compile_type_t* c_t = (compile_type_t*)t->c_type;
  c_t->desc_type = LLVMStructCreateNamed(c->context, desc_name);
  LLVMTypeRef params[DESC_LENGTH];

  params[DESC_ID] = c->i32;
  params[DESC_SIZE] = c->i32;
  params[DESC_FIELD_COUNT] = c->i32;
  params[DESC_FIELD_OFFSET] = c->i32;
  params[DESC_INSTANCE] = c->ptr;
  params[DESC_NAME] = c->ptr;
  params[DESC_GET_BEHAVIOR_NAME] = c->ptr;
  params[DESC_TRACE] = c->ptr;
  params[DESC_DISPATCH] = c->ptr;
  params[DESC_FINALISE] = c->ptr;
  params[DESC_EVENT_NOTIFY] = c->i32;
  params[DESC_MIGHT_REFERENCE_ACTOR] = c->i1;
  params[DESC_EMBED_FLAGS] = c->i8;
  params[DESC_TRAITS] = c->ptr;
  params[DESC_FIELDS] = c->ptr;
  params[DESC_VTABLE] = LLVMArrayType(c->ptr, vtable_size);

  LLVMStructSetBody(c_t->desc_type, params, DESC_LENGTH, false);

  c_t->desc = LLVMAddGlobal(c->module, c_t->desc_type, desc_name);
  LLVMSetGlobalConstant(c_t->desc, true);
  LLVMSetLinkage(c_t->desc, LLVMExternalLinkage);
  codegen_place_in_descriptor_section(c, c_t->desc);
  LLVMSetMetadataStr(c_t->desc, PONY_MD_DESCRIPTOR,
    LLVMMDNodeInContext(c->context, NULL, 0));
}

void gendesc_init(compile_t* c, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(c_t->desc_type == NULL)
    return;

  // Initialise the global descriptor.
  uint32_t event_notify_index = reach_vtable_index(t, c->str__event_notify, c->opt);

  LLVMValueRef args[DESC_LENGTH];
  args[DESC_ID] = LLVMConstInt(c->i32, t->type_id, false);
  args[DESC_SIZE] = LLVMConstInt(c->i32, c_t->alloc_size, false);
  args[DESC_FIELD_COUNT] = make_field_count(c, t);
  args[DESC_FIELD_OFFSET] = make_field_offset(c, t);
  if(t->underlying == TK_STRUCT)
    args[DESC_INSTANCE] = make_first_embed(c, t);
  else
    args[DESC_INSTANCE] = make_desc_ptr(c, c_t->instance);
  args[DESC_NAME] = make_name(c, t);
  args[DESC_GET_BEHAVIOR_NAME] = make_desc_ptr(c, c_t->get_behavior_name_fn);
  args[DESC_TRACE] = make_desc_ptr(c, c_t->trace_fn);
  args[DESC_DISPATCH] = make_desc_ptr(c, c_t->dispatch_fn);
  args[DESC_FINALISE] = make_desc_ptr(c, c_t->final_fn);
  args[DESC_EVENT_NOTIFY] = LLVMConstInt(c->i32, event_notify_index, false);
  args[DESC_MIGHT_REFERENCE_ACTOR] = make_might_reference_actor(c, t);
  args[DESC_EMBED_FLAGS] = LLVMConstInt(c->i8, c_t->embed_flags, false);
  args[DESC_TRAITS] = make_trait_bitmap(c, t);
  args[DESC_FIELDS] = make_field_list(c, t);
  args[DESC_VTABLE] = make_vtable(c, t);

  LLVMValueRef desc = LLVMConstNamedStruct(c_t->desc_type, args, DESC_LENGTH);
  LLVMSetInitializer(c_t->desc, desc);
  LLVMSetGlobalConstant(c_t->desc, true);
}

static LLVMValueRef desc_field(compile_t* c, LLVMValueRef desc, int index)
{
  LLVMTypeRef field_type = LLVMStructGetTypeAtIndex(c->descriptor_type, index);
  LLVMValueRef ptr = LLVMBuildStructGEP2(c->builder, c->descriptor_type, desc,
    index, "");
  LLVMValueRef field = LLVMBuildLoad2(c->builder, field_type, ptr, "");
  gengc_not_root(c, field);
  return field;
}

LLVMValueRef gendesc_fetch(compile_t* c, LLVMValueRef object)
{
  LLVMValueRef ptr = LLVMBuildStructGEP2(c->builder, c->object_type, object,
    0, "");
  LLVMValueRef desc = LLVMBuildLoad2(c->builder, c->ptr, ptr, "");
  gengc_not_root(c, desc);
  return desc;
}

LLVMValueRef gendesc_typeid(compile_t* c, LLVMValueRef desc)
{
  return desc_field(c, desc, DESC_ID);
}

LLVMValueRef gendesc_instance(compile_t* c, LLVMValueRef desc)
{
  return desc_field(c, desc, DESC_INSTANCE);
}

LLVMValueRef gendesc_has_traced_element(compile_t* c, LLVMValueRef desc)
{
  LLVMValueRef flags = desc_field(c, desc, DESC_EMBED_FLAGS);
  LLVMValueRef bit = LLVMBuildAnd(c->builder, flags,
    LLVMConstInt(c->i8, PONY_TUPLE_HAS_TRACED_ELEMENT, false), "");
  return LLVMBuildIsNotNull(c->builder, bit, "");
}

LLVMValueRef gendesc_dispatch(compile_t* c, LLVMValueRef desc)
{
  return desc_field(c, desc, DESC_DISPATCH);
}

LLVMValueRef gendesc_vtable(compile_t* c, LLVMValueRef desc, size_t colour)
{
  LLVMValueRef vtable = LLVMBuildStructGEP2(c->builder, c->descriptor_type,
    desc, DESC_VTABLE, "VTABLE");

  LLVMValueRef gep[2];
  gep[0] = LLVMConstInt(c->i32, 0, false);
  gep[1] = LLVMConstInt(c->i32, colour, false);

  LLVMValueRef func_ptr = LLVMBuildInBoundsGEP2(c->builder,
    LLVMArrayType(c->ptr, 0), vtable, gep, 2, "");
  LLVMValueRef fun = LLVMBuildLoad2(c->builder, c->ptr, func_ptr, "");
  gengc_not_root(c, fun);
  return fun;
}

LLVMValueRef gendesc_ptr_to_fields(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc)
{
  // Skip the descriptor.
  LLVMValueRef offset = desc_field(c, desc, DESC_FIELD_OFFSET);
  offset = LLVMBuildZExt(c->builder, offset, c->intptr, "");

  return LLVMBuildInBoundsGEP2(c->builder, c->i8, object, &offset, 1, "");
}

LLVMValueRef gendesc_fieldcount(compile_t* c, LLVMValueRef desc)
{
  return desc_field(c, desc, DESC_FIELD_COUNT);
}

LLVMValueRef gendesc_fieldinfo(compile_t* c, LLVMValueRef desc, size_t index)
{
  return gendesc_fieldinfo_at(c, gendesc_fieldlist(c, desc),
    LLVMConstInt(c->i32, index, false));
}

LLVMValueRef gendesc_fieldlist(compile_t* c, LLVMValueRef desc)
{
  return desc_field(c, desc, DESC_FIELDS);
}

LLVMValueRef gendesc_fieldinfo_at(compile_t* c, LLVMValueRef fields,
  LLVMValueRef index)
{
  LLVMValueRef field_desc = LLVMBuildInBoundsGEP2(c->builder,
    c->field_descriptor, fields, &index, 1, "");
  return LLVMBuildLoad2(c->builder, c->field_descriptor, field_desc, "");
}

LLVMValueRef gendesc_fieldptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef field_info)
{
  LLVMValueRef offset = LLVMBuildExtractValue(c->builder, field_info, 0, "");
  offset = LLVMBuildZExt(c->builder, offset, c->intptr, "");
  return LLVMBuildInBoundsGEP2(c->builder, c->i8, ptr, &offset, 1, "");
}

LLVMValueRef gendesc_fieldload(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef field_info)
{
  LLVMValueRef field_ptr = gendesc_fieldptr(c, ptr, field_info);
  // gendesc_fieldload is called from trace functions, no need for TBAA metadata
  // here.
  return LLVMBuildLoad2(c->builder, c->ptr, field_ptr, "");
}

LLVMValueRef gendesc_fielddesc(compile_t* c, LLVMValueRef field_info)
{
  return LLVMBuildExtractValue(c->builder, field_info, 1, "");
}

LLVMValueRef gendesc_size(compile_t* c, LLVMValueRef desc)
{
  return desc_field(c, desc, DESC_SIZE);
}

LLVMValueRef gendesc_fieldoffset(compile_t* c, LLVMValueRef desc)
{
  return desc_field(c, desc, DESC_FIELD_OFFSET);
}

LLVMValueRef gendesc_isnominal(compile_t* c, LLVMValueRef desc, ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);

  switch(ast_id(def))
  {
    case TK_INTERFACE:
    case TK_TRAIT:
      return gendesc_istrait(c, desc, type);

    case TK_STRUCT:
      return gendesc_isstruct(c, desc, type);

    case TK_PRIMITIVE:
    case TK_CLASS:
    case TK_ACTOR:
      return gendesc_isentity(c, desc, type);

    default: {}
  }

  pony_assert(0);
  return GEN_NOVALUE;
}

LLVMValueRef gendesc_istrait(compile_t* c, LLVMValueRef desc, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);
  pony_assert(t != NULL);
  LLVMValueRef trait_id = LLVMConstInt(c->intptr, t->type_id, false);

  LLVMValueRef shift;
  LLVMValueRef mask;
  if(target_is_ilp32(c->opt->triple))
  {
    shift = LLVMConstInt(c->intptr, 5, false);
    mask = LLVMConstInt(c->intptr, 31, false);
  } else {
    shift = LLVMConstInt(c->intptr, 6, false);
    mask = LLVMConstInt(c->intptr, 63, false);
  }

  shift = LLVMBuildLShr(c->builder, trait_id, shift, "");
  mask = LLVMBuildAnd(c->builder, trait_id, mask, "");
  mask = LLVMBuildShl(c->builder, LLVMConstInt(c->intptr, 1, false), mask, "");

  LLVMValueRef bitmap = desc_field(c, desc, DESC_TRAITS);

  LLVMValueRef args[2];
  args[0] = LLVMConstInt(c->intptr, 0, false);
  args[1] = shift;

  LLVMValueRef index = LLVMBuildInBoundsGEP2(c->builder,
    LLVMArrayType(c->intptr, 0), bitmap, args, 2, "");
  index = LLVMBuildLoad2(c->builder, c->intptr, index, "");

  LLVMValueRef has_trait = LLVMBuildAnd(c->builder, index, mask, "");
  has_trait = LLVMBuildICmp(c->builder, LLVMIntNE, has_trait,
    LLVMConstInt(c->intptr, 0, false), "");

  return has_trait;
}

LLVMValueRef gendesc_isentity(compile_t* c, LLVMValueRef desc, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if(t == NULL)
    return GEN_NOVALUE;

  // The object can have the descriptor of any reach type that is this type.
  LLVMValueRef result = NULL;
  reach_type_t* s = t;

  do
  {
    compile_type_t* c_t = (compile_type_t*)s->c_type;
    LLVMValueRef test = LLVMBuildICmp(c->builder, LLVMIntEQ, desc,
      codegen_resolve_global(c, c_t->desc), "");
    result = (result == NULL) ? test :
      LLVMBuildOr(c->builder, result, test, "");
    s = s->next_same;
  } while(s != t);

  return result;
}

// Reports two structs for which the compiler can't decide whether they are the
// same type. A test that leaves out the descriptor of one could miss a value,
// and a test that accepts it could read a value as the wrong struct. `tested`
// is the type that the test is for, and the error is reported there.
static void report_undecided_struct(compile_t* c, ast_t* tested, ast_t* a,
  ast_t* b)
{
  codegen_order_types(c, &a, &b);
  errorframe_t frame = NULL;
  ast_error_frame(&frame, tested,
    "the compiler can't decide whether two struct types are the same type, so "
    "it can't generate a test that tells them apart");
  ast_error_frame(&frame, a, "one type: %s",
    ast_print_type(a, c->opt->strtab));
  ast_error_frame(&frame, b, "the other type: %s",
    ast_print_type(b, c->opt->strtab));
  matchtype_note_stopped(&frame, tested, STOPPED_COMPARE, NULL, NULL, c->opt);
  codegen_hold_report(c, REPORT_STRUCT, a, b, NULL, &frame);
}

LLVMValueRef gendesc_isstruct(compile_t* c, LLVMValueRef desc, ast_t* type)
{
  LLVMValueRef result = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;
  reach_undecided_t undecided;

  while((t = reach_next_may_be_same_nominal(c->reach, type, &i, &undecided,
    c->opt)) != NULL)
  {
    if(undecided.set)
    {
      report_undecided_struct(c, type, undecided.a, undecided.b);
      continue;
    }

    compile_type_t* c_t = (compile_type_t*)t->c_type;

    if(c_t->desc == NULL)
      continue;

    LLVMValueRef test = LLVMBuildICmp(c->builder, LLVMIntEQ, desc,
      codegen_resolve_global(c, c_t->desc), "");
    result = (result == NULL) ? test :
      LLVMBuildOr(c->builder, result, test, "");
  }

  return (result != NULL) ? result : LLVMConstInt(c->i1, 0, false);
}

// A test of whether desc is the descriptor of a reachable tuple type with
// `cardinality` elements and a bare type at `index`. If `type` isn't NULL, the
// bare type has to be a subtype of `type`. NULL if there is no such tuple type.
static LLVMValueRef test_bare_field(compile_t* c, LLVMValueRef desc,
  size_t cardinality, size_t index, ast_t* type)
{
  LLVMValueRef result = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if((t->underlying != TK_TUPLETYPE) || (t->field_count != cardinality) ||
      (t->fields[index].type->bare_method == NULL))
      continue;

    compile_type_t* c_t = (compile_type_t*)t->c_type;

    if(c_t->desc == NULL)
      continue;

    // If the check stops without an answer, the case that needs it is an error
    // (see check_bare_elements in genmatch.c).
    bool stopped;

    if((type != NULL) && !is_subtype_ignore_cap_noting_guard(
      t->fields[index].type->ast, type, &stopped, c->opt))
      continue;

    LLVMValueRef test = LLVMBuildICmp(c->builder, LLVMIntEQ, desc,
      codegen_resolve_global(c, c_t->desc), "");
    result = (result == NULL) ? test :
      LLVMBuildOr(c->builder, result, test, "");
  }

  return result;
}

LLVMValueRef gendesc_tuple_field_is_bare(compile_t* c, LLVMValueRef desc,
  size_t cardinality, size_t index)
{
  return test_bare_field(c, desc, cardinality, index, NULL);
}

LLVMValueRef gendesc_tuple_field_has_bare_type(compile_t* c, LLVMValueRef desc,
  size_t cardinality, size_t index, ast_t* type)
{
  LLVMValueRef test = test_bare_field(c, desc, cardinality, index, type);
  return (test != NULL) ? test : LLVMConstInt(c->i1, 0, false);
}
