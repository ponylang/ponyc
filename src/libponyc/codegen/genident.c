#include "genident.h"
#include "genbox.h"
#include "gencall.h"
#include "gendesc.h"
#include "genexpr.h"
#include "genfun.h"
#include "gentagged.h"
#include "genopt.h"
#include "../reach/reach_subtype.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

static LLVMValueRef tuple_is_box(compile_t* c, ast_t* left_type,
  reach_type_t* right_type, LLVMValueRef l_value, LLVMValueRef r_value,
  LLVMValueRef r_desc, bool check_cardinality);

static LLVMValueRef gen_is_value(compile_t* c, ast_t* left_type,
  ast_t* right_type, LLVMValueRef l_value, LLVMValueRef r_value);

static LLVMValueRef tuple_is(compile_t* c, ast_t* left_type, ast_t* right_type,
  LLVMValueRef l_value, LLVMValueRef r_value)
{
  // Unfold type aliases to get the actual tuple types.
  ast_t* unfolded_l = NULL;
  ast_t* unfolded_r = NULL;

  if(ast_id(left_type) == TK_TYPEALIASREF)
  {
    unfolded_l = typealias_unfold(left_type);
    if(unfolded_l != NULL) left_type = unfolded_l;
  }

  if(ast_id(right_type) == TK_TYPEALIASREF)
  {
    unfolded_r = typealias_unfold(right_type);
    if(unfolded_r != NULL) right_type = unfolded_r;
  }

  pony_assert(ast_id(left_type) == TK_TUPLETYPE);
  pony_assert(ast_id(right_type) == TK_TUPLETYPE);

  // Tuples of different sizes can't have the same identity.
  if(ast_childcount(left_type) != ast_childcount(right_type))
  {
    ast_free_unattached(unfolded_l);
    ast_free_unattached(unfolded_r);
    return LLVMConstInt(c->i1, 0, false);
  }

  // Pairwise comparison.
  LLVMBasicBlockRef this_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef post_block = codegen_block(c, "post");

  // Set up the phi node.
  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");

  ast_t* left_child = ast_child(left_type);
  ast_t* right_child = ast_child(right_type);
  int i = 0;

  while(left_child != NULL)
  {
    // Set up the next block.
    LLVMBasicBlockRef next_block = codegen_block(c, "next");
    LLVMPositionBuilderAtEnd(c->builder, this_block);

    // Test the element.
    compile_type_t* c_t_left =
      (compile_type_t*)reach_type(c->reach, left_child, c->opt)->c_type;
    compile_type_t* c_t_right =
      (compile_type_t*)reach_type(c->reach, right_child, c->opt)->c_type;
    LLVMValueRef l_elem = LLVMBuildExtractValue(c->builder, l_value, i, "");
    LLVMValueRef r_elem = LLVMBuildExtractValue(c->builder, r_value, i, "");
    l_elem = gen_assign_cast(c, c_t_left->use_type, l_elem, left_child);
    r_elem = gen_assign_cast(c, c_t_right->use_type, r_elem, right_child);
    LLVMValueRef test = gen_is_value(c, left_child, right_child, l_elem,
      r_elem);

    // If false, go directly to the post block.
    LLVMBuildCondBr(c->builder, test, next_block, post_block);
    LLVMBasicBlockRef current_block = LLVMGetInsertBlock(c->builder);
    LLVMAddIncoming(phi, &test, &current_block, 1);

    // Point to the next block.
    LLVMMoveBasicBlockAfter(next_block, LLVMGetInsertBlock(c->builder));
    this_block = next_block;

    left_child = ast_sibling(left_child);
    right_child = ast_sibling(right_child);
    i++;
  }

  // The last block is reached if every element returns true. Jump directly to
  // the post block.
  LLVMPositionBuilderAtEnd(c->builder, this_block);
  LLVMBuildBr(c->builder, post_block);

  LLVMMoveBasicBlockAfter(post_block, this_block);
  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef one = LLVMConstInt(c->i1, 1, false);
  LLVMAddIncoming(phi, &one, &this_block, 1);

  ast_free_unattached(unfolded_l);
  ast_free_unattached(unfolded_r);
  return phi;
}

static LLVMValueRef raw_is_box(compile_t* c, ast_t* left_type,
  LLVMValueRef l_value, LLVMValueRef r_value)
{
  pony_assert(LLVMGetTypeKind(LLVMTypeOf(r_value)) == LLVMPointerTypeKind);

  reach_type_t* l_reach = reach_type(c->reach, left_type, c->opt);
  LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);

  if(gentagged_is_taggable(c, l_reach))
  {
    // r_value may be tagged. Branch on the tag bit.
    LLVMValueRef is_tagged = gentagged_is_tagged(c, r_value);

    LLVMBasicBlockRef tagged_block = codegen_block(c, "is_tagged");
    LLVMBasicBlockRef heap_block = codegen_block(c, "is_heap");
    LLVMBasicBlockRef post_block = codegen_block(c, "is_post");
    LLVMBuildCondBr(c->builder, is_tagged, tagged_block, heap_block);

    // Tagged path: compare type_id and payload.
    LLVMPositionBuilderAtEnd(c->builder, tagged_block);
    LLVMValueRef r_tid = gentagged_typeid(c, r_value);
    LLVMValueRef expected_tid = LLVMConstInt(c->i32, l_reach->type_id, false);
    LLVMValueRef same_tid = LLVMBuildICmp(c->builder, LLVMIntEQ,
      r_tid, expected_tid, "");

    LLVMBasicBlockRef tagged_match_block = codegen_block(c, "is_tagged_match");
    LLVMBasicBlockRef tagged_nomatch_block = codegen_block(c,
      "is_tagged_nomatch");
    LLVMBuildCondBr(c->builder, same_tid, tagged_match_block,
      tagged_nomatch_block);

    LLVMPositionBuilderAtEnd(c->builder, tagged_match_block);
    compile_type_t* l_c_t = (compile_type_t*)l_reach->c_type;
    LLVMValueRef r_payload = gentagged_payload(c, r_value, l_c_t->use_type);
    LLVMValueRef tagged_eq = gen_is_value(c, left_type, left_type,
      l_value, r_payload);
    LLVMBuildBr(c->builder, post_block);
    LLVMBasicBlockRef tagged_match_from = LLVMGetInsertBlock(c->builder);

    LLVMMoveBasicBlockAfter(tagged_nomatch_block, tagged_match_from);
    LLVMPositionBuilderAtEnd(c->builder, tagged_nomatch_block);
    LLVMBuildBr(c->builder, post_block);

    // Heap path: fall through to the original descriptor-based comparison.
    LLVMMoveBasicBlockAfter(heap_block, tagged_nomatch_block);
    LLVMPositionBuilderAtEnd(c->builder, heap_block);

    LLVMValueRef r_desc = gendesc_fetch(c, r_value);
    LLVMValueRef same_type = gendesc_isentity(c, r_desc, left_type);
    pony_assert(same_type != GEN_NOVALUE);

    LLVMBasicBlockRef heap_value_block = codegen_block(c, "is_heap_value");
    LLVMBuildCondBr(c->builder, same_type, heap_value_block, post_block);

    LLVMPositionBuilderAtEnd(c->builder, heap_value_block);
    LLVMValueRef r_unboxed = gen_unbox(c, left_type, r_value);
    LLVMValueRef heap_eq = gen_is_value(c, left_type, left_type,
      l_value, r_unboxed);
    LLVMBuildBr(c->builder, post_block);
    LLVMBasicBlockRef heap_value_from = LLVMGetInsertBlock(c->builder);

    // Merge all paths.
    LLVMMoveBasicBlockAfter(post_block, heap_value_from);
    LLVMPositionBuilderAtEnd(c->builder, post_block);
    LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
    LLVMAddIncoming(phi, &tagged_eq, &tagged_match_from, 1);
    LLVMAddIncoming(phi, &zero, &tagged_nomatch_block, 1);
    LLVMAddIncoming(phi, &zero, &heap_block, 1);
    LLVMAddIncoming(phi, &heap_eq, &heap_value_from, 1);
    return phi;
  }

  if(gentagged_has_any_taggable(c))
  {
    // r_value may be tagged. A tagged value can't match a non-taggable left
    // type, and dereferencing it would segfault.
    LLVMValueRef r_is_tagged = gentagged_is_tagged(c, r_value);
    LLVMBasicBlockRef rib_heap_block = codegen_block(c, "rib_heap");
    LLVMBasicBlockRef post_block = codegen_block(c, "is_post");
    LLVMBuildCondBr(c->builder, r_is_tagged, post_block, rib_heap_block);

    LLVMBasicBlockRef tagged_from = LLVMGetInsertBlock(c->builder);

    LLVMPositionBuilderAtEnd(c->builder, rib_heap_block);
    LLVMValueRef r_desc = gendesc_fetch(c, r_value);
    LLVMValueRef same_type = gendesc_isentity(c, r_desc, left_type);
    pony_assert(same_type != GEN_NOVALUE);

    LLVMBasicBlockRef value_block = codegen_block(c, "is_value");
    LLVMBuildCondBr(c->builder, same_type, value_block, post_block);
    LLVMBasicBlockRef heap_from = LLVMGetInsertBlock(c->builder);

    LLVMPositionBuilderAtEnd(c->builder, value_block);
    r_value = gen_unbox(c, left_type, r_value);
    LLVMValueRef is_value = gen_is_value(c, left_type, left_type, l_value,
      r_value);
    LLVMBuildBr(c->builder, post_block);
    value_block = LLVMGetInsertBlock(c->builder);

    LLVMMoveBasicBlockAfter(post_block, value_block);
    LLVMPositionBuilderAtEnd(c->builder, post_block);
    LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
    LLVMAddIncoming(phi, &is_value, &value_block, 1);
    LLVMAddIncoming(phi, &zero, &tagged_from, 1);
    LLVMAddIncoming(phi, &zero, &heap_from, 1);
    return phi;
  }

  LLVMValueRef r_desc = gendesc_fetch(c, r_value);
  LLVMValueRef same_type = gendesc_isentity(c, r_desc, left_type);
  pony_assert(same_type != GEN_NOVALUE);

  LLVMBasicBlockRef value_block = codegen_block(c, "is_value");
  LLVMBasicBlockRef post_block = codegen_block(c, "is_post");
  LLVMBuildCondBr(c->builder, same_type, value_block, post_block);
  LLVMBasicBlockRef heap_from = LLVMGetInsertBlock(c->builder);

  LLVMPositionBuilderAtEnd(c->builder, value_block);
  r_value = gen_unbox(c, left_type, r_value);
  LLVMValueRef is_value = gen_is_value(c, left_type, left_type, l_value,
    r_value);
  LLVMBuildBr(c->builder, post_block);
  value_block = LLVMGetInsertBlock(c->builder);

  LLVMMoveBasicBlockAfter(post_block, value_block);
  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMAddIncoming(phi, &is_value, &value_block, 1);
  LLVMAddIncoming(phi, &zero, &heap_from, 1);
  return phi;
}

// The size in bytes of the numeric primitive with the given type id.
static LLVMValueRef numeric_size(compile_t* c, LLVMValueRef type_id)
{
  // Numeric type ids are consecutive multiples of four from zero, and each
  // table entry is four bytes, so the type id is the entry's byte offset.
  LLVMValueRef index = LLVMBuildZExt(c->builder, type_id, c->intptr, "");
  LLVMValueRef size = LLVMBuildInBoundsGEP2(c->builder, c->i8,
    codegen_resolve_global(c, c->numeric_sizes), &index, 1, "");
  size = LLVMBuildLoad2(c->builder, c->i32, size, "");
  LLVMSetAlignment(size, 4);
  return LLVMBuildZExt(c->builder, size, c->intptr, "");
}

// Calls the __is function of the boxed tuple l_value, which has the abstract
// type left_type and the descriptor l_desc. r_fields points to the elements of
// a tuple with the descriptor r_desc and the same number of elements.
static LLVMValueRef call_tuple_is(compile_t* c, reach_type_t* left_type,
  LLVMValueRef l_value, LLVMValueRef l_desc, LLVMValueRef r_fields,
  LLVMValueRef r_desc)
{
  reach_method_t* is_fn = reach_method(left_type, TK_BOX,
    stringtab(c->opt->strtab, "__is"), NULL, c->opt);
  pony_assert(is_fn != NULL);

  LLVMValueRef func = gendesc_vtable(c, l_desc, is_fn->vtable_index);
  LLVMTypeRef params[3] = {c->ptr, c->ptr, c->ptr};
  LLVMTypeRef type = LLVMFunctionType(c->i1, params, 3, false);
  LLVMValueRef args[3] = {l_value, r_fields, r_desc};
  LLVMValueRef result = codegen_call(c, type, func, args, 3, true);
  codegen_mark_noalloc_call(c, result);
  return result;
}

// Whether l_value, which isn't tagged and has the descriptor l_desc, is the
// number that r_number points to and that has the descriptor r_desc. Each can
// be a value of any type, but if the descriptors are the same, both values must
// be numbers. r_number doesn't need to be aligned.
static LLVMValueRef box_is_raw_number(compile_t* c, LLVMValueRef l_value,
  LLVMValueRef l_desc, LLVMValueRef r_number, LLVMValueRef r_desc)
{
  LLVMBasicBlockRef type_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef value_block = codegen_block(c, "is_box_num_value");
  LLVMBasicBlockRef post_block = codegen_block(c, "is_box_num_post");
  LLVMMoveBasicBlockAfter(value_block, type_block);
  LLVMMoveBasicBlockAfter(post_block, value_block);

  LLVMValueRef same_type = LLVMBuildICmp(c->builder, LLVMIntEQ, l_desc, r_desc,
    "");
  LLVMBuildCondBr(c->builder, same_type, value_block, post_block);

  LLVMPositionBuilderAtEnd(c->builder, value_block);
  LLVMValueRef args[3];
  args[0] = gendesc_ptr_to_fields(c, l_value, l_desc);
  args[1] = r_number;
  args[2] = numeric_size(c, gendesc_typeid(c, l_desc));
  LLVMValueRef diff = gencall_runtime(c, "memcmp", args, 3, "");
  LLVMValueRef same = LLVMBuildICmp(c->builder, LLVMIntEQ, diff,
    LLVMConstInt(c->i32, 0, false), "");
  LLVMBuildBr(c->builder, post_block);

  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMAddIncoming(phi, &zero, &type_block, 1);
  LLVMAddIncoming(phi, &same, &value_block, 1);
  return phi;
}

// Whether the number in the tagged pointer l_value is the value that r_number
// points to and that has the descriptor r_desc. That can be a value of any
// type. r_number doesn't need to be aligned.
static LLVMValueRef tagged_is_raw_number(compile_t* c, LLVMValueRef l_value,
  LLVMValueRef r_number, LLVMValueRef r_desc)
{
  LLVMBasicBlockRef type_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef size_block = codegen_block(c, "is_tagged_num_size");
  LLVMBasicBlockRef post_block = codegen_block(c, "is_tagged_num_post");
  LLVMMoveBasicBlockAfter(size_block, type_block);
  LLVMMoveBasicBlockAfter(post_block, size_block);

  LLVMValueRef l_typeid = gentagged_typeid(c, l_value);
  LLVMValueRef same_type = LLVMBuildICmp(c->builder, LLVMIntEQ, l_typeid,
    gendesc_typeid(c, r_desc), "");
  LLVMBuildCondBr(c->builder, same_type, size_block, post_block);

  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMAddIncoming(phi, &zero, &type_block, 1);

  // A number in a tagged pointer has 1, 2 or 4 bytes.
  LLVMTypeRef types[] = {c->i32, c->i16, c->i8};
  LLVMBasicBlockRef blocks[3];

  for(int i = 0; i < 3; i++)
  {
    blocks[i] = codegen_block(c, "is_tagged_num_value");
    LLVMMoveBasicBlockBefore(blocks[i], post_block);
  }

  LLVMPositionBuilderAtEnd(c->builder, size_block);
  LLVMValueRef payload = gentagged_payload(c, l_value, c->i64);
  LLVMValueRef size = numeric_size(c, l_typeid);
  LLVMValueRef size_switch = LLVMBuildSwitch(c->builder, size, blocks[0], 2);
  LLVMAddCase(size_switch, LLVMConstInt(c->intptr, 2, false), blocks[1]);
  LLVMAddCase(size_switch, LLVMConstInt(c->intptr, 1, false), blocks[2]);

  for(int i = 0; i < 3; i++)
  {
    LLVMPositionBuilderAtEnd(c->builder, blocks[i]);
    LLVMValueRef number = LLVMBuildLoad2(c->builder, types[i], r_number, "");
    LLVMSetAlignment(number, 1);
    number = LLVMBuildZExt(c->builder, number, c->i64, "");
    LLVMValueRef same = LLVMBuildICmp(c->builder, LLVMIntEQ, payload, number,
      "");
    LLVMBuildBr(c->builder, post_block);
    LLVMAddIncoming(phi, &same, &blocks[i], 1);
  }

  LLVMPositionBuilderAtEnd(c->builder, post_block);
  return phi;
}

// Whether l_value, which has the abstract type left_type, is the number that
// r_number points to and that has the descriptor r_desc.
static LLVMValueRef abstract_is_raw_number(compile_t* c,
  reach_type_t* left_type, LLVMValueRef l_value, LLVMValueRef r_number,
  LLVMValueRef r_desc)
{
  if(!gentagged_has_taggable_subs(c, left_type))
    return box_is_raw_number(c, l_value, gendesc_fetch(c, l_value), r_number,
      r_desc);

  LLVMBasicBlockRef tagged_block = codegen_block(c, "is_raw_num_tagged");
  LLVMBasicBlockRef heap_block = codegen_block(c, "is_raw_num_heap");
  LLVMBasicBlockRef post_block = codegen_block(c, "is_raw_num_post");
  LLVMBuildCondBr(c->builder, gentagged_is_tagged(c, l_value), tagged_block,
    heap_block);

  LLVMPositionBuilderAtEnd(c->builder, tagged_block);
  LLVMValueRef tagged_same = tagged_is_raw_number(c, l_value, r_number, r_desc);
  LLVMBuildBr(c->builder, post_block);
  tagged_block = LLVMGetInsertBlock(c->builder);

  LLVMMoveBasicBlockAfter(heap_block, tagged_block);
  LLVMPositionBuilderAtEnd(c->builder, heap_block);
  LLVMValueRef heap_same = box_is_raw_number(c, l_value,
    gendesc_fetch(c, l_value), r_number, r_desc);
  LLVMBuildBr(c->builder, post_block);
  heap_block = LLVMGetInsertBlock(c->builder);

  LLVMMoveBasicBlockAfter(post_block, heap_block);
  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMAddIncoming(phi, &tagged_same, &tagged_block, 1);
  LLVMAddIncoming(phi, &heap_same, &heap_block, 1);
  return phi;
}

// Whether l_value, which has the abstract type left_type, is the tuple with the
// descriptor r_desc whose elements r_fields points to.
static LLVMValueRef abstract_is_raw_tuple(compile_t* c,
  reach_type_t* left_type, LLVMValueRef l_value, LLVMValueRef r_fields,
  LLVMValueRef r_desc)
{
  LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);
  LLVMBasicBlockRef post_block = codegen_block(c, "is_raw_tuple_post");
  LLVMBasicBlockRef from[2];
  unsigned int count = 0;

  if(gentagged_has_taggable_subs(c, left_type))
  {
    // A tagged pointer is never a tuple.
    LLVMBasicBlockRef heap_block = codegen_block(c, "is_raw_tuple_heap");
    LLVMBuildCondBr(c->builder, gentagged_is_tagged(c, l_value), post_block,
      heap_block);
    from[count++] = LLVMGetInsertBlock(c->builder);
    LLVMPositionBuilderAtEnd(c->builder, heap_block);
  }

  // This is false for a value that isn't a tuple: its descriptor has no
  // elements.
  LLVMValueRef l_desc = gendesc_fetch(c, l_value);
  LLVMValueRef same_size = LLVMBuildICmp(c->builder, LLVMIntEQ,
    gendesc_fieldcount(c, l_desc), gendesc_fieldcount(c, r_desc), "");

  LLVMBasicBlockRef call_block = codegen_block(c, "is_raw_tuple_call");
  LLVMBuildCondBr(c->builder, same_size, call_block, post_block);
  from[count++] = LLVMGetInsertBlock(c->builder);

  LLVMPositionBuilderAtEnd(c->builder, call_block);
  LLVMValueRef same = call_tuple_is(c, left_type, l_value, l_desc, r_fields,
    r_desc);
  LLVMBuildBr(c->builder, post_block);
  call_block = LLVMGetInsertBlock(c->builder);

  LLVMMoveBasicBlockAfter(post_block, call_block);
  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");

  for(unsigned int i = 0; i < count; i++)
    LLVMAddIncoming(phi, &zero, &from[i], 1);

  LLVMAddIncoming(phi, &same, &call_block, 1);
  return phi;
}

// The kind of value that a tuple element holds, from its static type.
typedef enum
{
  ELEMENT_NUMBER,
  ELEMENT_TUPLE,
  ELEMENT_STRUCT,   // The address of a struct, or the address in a Pointer or a
                    // NullablePointer.
  ELEMENT_OBJECT,   // The address of an object of a known type.
  ELEMENT_ABSTRACT  // A pointer to an object or a boxed value, or a tagged
                    // pointer.
} element_kind_t;

static element_kind_t element_kind(ast_t* type)
{
  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);

    if(unfolded != NULL)
      type = unfolded;
  }

  element_kind_t kind = ELEMENT_ABSTRACT;

  if(ast_id(type) == TK_TUPLETYPE)
    kind = ELEMENT_TUPLE;
  else if(is_machine_word(type))
    kind = ELEMENT_NUMBER;
  else if(is_known(type))
    kind = is_entity(type, TK_STRUCT) ? ELEMENT_STRUCT : ELEMENT_OBJECT;

  ast_free_unattached(unfolded);
  return kind;
}

// Whether the number l_value of the type left_type is the number that r_field
// points to and that has the descriptor r_desc.
static LLVMValueRef number_is_raw_number(compile_t* c, ast_t* left_type,
  LLVMValueRef l_value, LLVMValueRef r_field, LLVMValueRef r_desc)
{
  LLVMBasicBlockRef type_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef value_block = codegen_block(c, "is_tuple_bothnum");
  LLVMBasicBlockRef post_block = codegen_block(c, "is_tuple_num_post");

  compile_type_t* c_t =
    (compile_type_t*)reach_type(c->reach, left_type, c->opt)->c_type;
  LLVMValueRef same_type = LLVMBuildICmp(c->builder, LLVMIntEQ, r_desc,
    codegen_resolve_global(c, c_t->desc), "");
  LLVMBuildCondBr(c->builder, same_type, value_block, post_block);

  LLVMPositionBuilderAtEnd(c->builder, value_block);
  LLVMValueRef r_value = LLVMBuildLoad2(c->builder, c_t->mem_type, r_field, "");
  r_value = gen_assign_cast(c, c_t->use_type, r_value, left_type);
  LLVMValueRef same = gen_is_value(c, left_type, left_type, l_value, r_value);
  LLVMBuildBr(c->builder, post_block);
  value_block = LLVMGetInsertBlock(c->builder);

  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMAddIncoming(phi, &zero, &type_block, 1);
  LLVMAddIncoming(phi, &same, &value_block, 1);
  return phi;
}

// Whether a struct of the type `type` and one with the descriptor `desc` can be
// the same value if they have the same address. If the type checker can't say
// whether two types are the same, they can. Otherwise a struct could differ from
// itself.
static LLVMValueRef may_be_same_struct(compile_t* c, LLVMValueRef desc,
  ast_t* type)
{
  LLVMValueRef result = LLVMConstInt(c->i1, 0, false);
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;
  reach_undecided_t undecided;

  while((t = reach_next_may_be_same_nominal(c->reach, type, &i, &undecided,
    c->opt)) != NULL)
  {
    compile_type_t* c_t = (compile_type_t*)t->c_type;

    if(c_t->desc == NULL)
      continue;

    result = LLVMBuildOr(c->builder, result, LLVMBuildICmp(c->builder,
      LLVMIntEQ, desc, codegen_resolve_global(c, c_t->desc), ""), "");
  }

  return result;
}

// Compares l_field, which isn't a tuple, with the element at r_field in a boxed
// tuple. That element has a concrete type with the descriptor r_field_desc, so
// a number or a tuple is stored in place.
static LLVMValueRef tuple_element_is_box_unboxed_element(compile_t* c,
  ast_t* l_field_type, LLVMValueRef l_field, LLVMValueRef r_field,
  LLVMValueRef r_field_desc, element_kind_t kind)
{
  pony_assert(kind != ELEMENT_TUPLE);
  reach_type_t* l_reach = reach_type(c->reach, l_field_type, c->opt);
  int abstract_kinds = (kind == ELEMENT_ABSTRACT) ?
    subtype_kind(l_reach) : SUBTYPE_KIND_NONE;

  LLVMBasicBlockRef num_block = codegen_block(c, "is_tuple_num");
  LLVMBasicBlockRef tuple_block = codegen_block(c, "is_tuple_tuple");
  LLVMBasicBlockRef nonbox_block = codegen_block(c, "is_tuple_nonbox");
  LLVMBasicBlockRef post_block = codegen_block(c, "is_tuple_post");
  LLVMValueRef boxed_mask = LLVMConstInt(c->i32, 3, false);

  LLVMValueRef r_field_typeid = gendesc_typeid(c, r_field_desc);
  LLVMValueRef boxed = LLVMBuildAnd(c->builder, r_field_typeid, boxed_mask,
    "");
  LLVMValueRef box_switch = LLVMBuildSwitch(c->builder, boxed, nonbox_block, 0);
  LLVMAddCase(box_switch, LLVMConstInt(c->i32, 0, false), num_block);
  LLVMAddCase(box_switch, LLVMConstInt(c->i32, 2, false), tuple_block);

  // The result is false unless a case below replaces it.
  LLVMValueRef results[3];
  LLVMBasicBlockRef from[3];

  for(int i = 0; i < 3; i++)
    results[i] = LLVMConstInt(c->i1, 0, false);

  LLVMPositionBuilderAtEnd(c->builder, num_block);

  if(kind == ELEMENT_NUMBER)
  {
    results[0] = number_is_raw_number(c, l_field_type, l_field, r_field,
      r_field_desc);
  } else if((abstract_kinds & SUBTYPE_KIND_NUMERIC) != 0) {
    results[0] = abstract_is_raw_number(c, l_reach, l_field, r_field,
      r_field_desc);
  }

  LLVMBuildBr(c->builder, post_block);
  from[0] = LLVMGetInsertBlock(c->builder);

  LLVMMoveBasicBlockAfter(tuple_block, from[0]);
  LLVMPositionBuilderAtEnd(c->builder, tuple_block);

  if((abstract_kinds & SUBTYPE_KIND_TUPLE) != 0)
  {
    results[1] = abstract_is_raw_tuple(c, l_reach, l_field, r_field,
      r_field_desc);
  }

  LLVMBuildBr(c->builder, post_block);
  from[1] = LLVMGetInsertBlock(c->builder);

  LLVMMoveBasicBlockAfter(nonbox_block, from[1]);
  LLVMPositionBuilderAtEnd(c->builder, nonbox_block);

  if(kind != ELEMENT_NUMBER)
  {
    // A struct can be at the same address as another one that it's embedded in,
    // and a Pointer can hold any address. A struct's descriptor has the type id
    // -1.
    LLVMValueRef same_kind = (kind == ELEMENT_STRUCT) ?
      may_be_same_struct(c, r_field_desc, l_reach->ast) :
      LLVMBuildICmp(c->builder, LLVMIntNE, r_field_typeid,
        LLVMConstInt(c->i32, (uint32_t)-1, false), "");
    LLVMValueRef r_object = LLVMBuildLoad2(c->builder, c->ptr, r_field, "");
    LLVMValueRef same = LLVMBuildICmp(c->builder, LLVMIntEQ, l_field, r_object,
      "");
    results[2] = LLVMBuildAnd(c->builder, same_kind, same, "");
  }

  LLVMBuildBr(c->builder, post_block);
  from[2] = LLVMGetInsertBlock(c->builder);

  LLVMMoveBasicBlockAfter(post_block, from[2]);
  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMAddIncoming(phi, results, from, 3);
  return phi;
}

// Compares a bare element with the element at r_field_ptr in a boxed tuple.
// r_bare is the test of whether that element is bare, or NULL if no reachable
// tuple has a bare element there.
static LLVMValueRef bare_is_box_element(compile_t* c, LLVMValueRef l_field,
  LLVMValueRef r_field_ptr, LLVMValueRef r_bare)
{
  LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);

  if(r_bare == NULL)
    return zero;

  LLVMBasicBlockRef this_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef bare_block = codegen_block(c, "is_tuple_bare");
  LLVMBasicBlockRef post_block = codegen_block(c, "is_tuple_bare_post");
  LLVMBuildCondBr(c->builder, r_bare, bare_block, post_block);

  LLVMPositionBuilderAtEnd(c->builder, bare_block);
  LLVMValueRef r_field = LLVMBuildLoad2(c->builder, c->ptr, r_field_ptr, "");
  LLVMValueRef same = LLVMBuildICmp(c->builder, LLVMIntEQ, l_field, r_field,
    "");
  LLVMBuildBr(c->builder, post_block);

  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMAddIncoming(phi, &zero, &this_block, 1);
  LLVMAddIncoming(phi, &same, &bare_block, 1);
  return phi;
}

static LLVMValueRef tuple_is_box_element(compile_t* c, ast_t* l_field_type,
  bool l_bare, LLVMValueRef l_field, LLVMValueRef r_fields,
  LLVMValueRef r_desc, size_t cardinality, unsigned int field_index)
{
  element_kind_t kind = element_kind(l_field_type);
  LLVMValueRef r_field_info = gendesc_fieldinfo(c, r_desc, field_index);
  LLVMValueRef r_field_ptr = gendesc_fieldptr(c, r_fields, r_field_info);

  // A bare value is a function address. It is the same as another bare value
  // at the same address, and as nothing else. Test the tuple's descriptor for
  // a bare element here, before any code reads the element as an object.
  LLVMValueRef r_bare = gendesc_tuple_field_is_bare(c, r_desc, cardinality,
    field_index);

  if(l_bare)
    return bare_is_box_element(c, l_field, r_field_ptr, r_bare);

  LLVMValueRef r_field_desc = gendesc_fielddesc(c, r_field_info);
  LLVMBasicBlockRef entry_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef continue_block = codegen_block(c, "is_tuple_merge_desc");

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMPositionBuilderAtEnd(c->builder, entry_block);

  if(r_bare != NULL)
  {
    // When the right element is bare, the result is false: the left element
    // isn't bare.
    LLVMBasicBlockRef not_bare_block = codegen_block(c, "is_tuple_not_bare");
    LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);
    LLVMBuildCondBr(c->builder, r_bare, continue_block, not_bare_block);
    LLVMAddIncoming(phi, &zero, &entry_block, 1);

    LLVMMoveBasicBlockAfter(not_bare_block, entry_block);
    LLVMPositionBuilderAtEnd(c->builder, not_bare_block);
  }

  LLVMValueRef field_test;

  if(kind == ELEMENT_TUPLE)
  {
    // tuple_is_box compares the element counts. The count is 0 for a non-tuple.
    tuple_element_t elem = gentagged_tuple_element(c, r_field_ptr,
      r_field_desc, false);
    field_test = tuple_is_box(c, l_field_type, NULL, l_field, elem.fields,
      elem.desc, true);
    LLVMBuildBr(c->builder, continue_block);
    LLVMBasicBlockRef tuple_block = LLVMGetInsertBlock(c->builder);
    LLVMAddIncoming(phi, &field_test, &tuple_block, 1);

    LLVMMoveBasicBlockAfter(continue_block, tuple_block);
    LLVMPositionBuilderAtEnd(c->builder, continue_block);
    return phi;
  }

  LLVMBasicBlockRef null_block = codegen_block(c, "is_tuple_null_desc");
  LLVMBasicBlockRef nonnull_block = codegen_block(c, "is_tuple_nonnull_desc");
  LLVMValueRef test = LLVMBuildIsNull(c->builder, r_field_desc, "");
  LLVMBuildCondBr(c->builder, test, null_block, nonnull_block);

  LLVMPositionBuilderAtEnd(c->builder, null_block);
  LLVMValueRef r_field = LLVMBuildLoad2(c->builder, c->ptr, r_field_ptr,
    "");

  switch(kind)
  {
    case ELEMENT_NUMBER:
      field_test = raw_is_box(c, l_field_type, l_field, r_field);
      break;

    case ELEMENT_STRUCT:
      // The right element is an object.
      field_test = LLVMConstInt(c->i1, 0, false);
      break;

    default:
      field_test = gen_is_value(c, l_field_type, NULL, l_field, r_field);
      break;
  }

  LLVMBuildBr(c->builder, continue_block);
  LLVMBasicBlockRef cur_block = LLVMGetInsertBlock(c->builder);
  LLVMAddIncoming(phi, &field_test, &cur_block, 1);

  LLVMMoveBasicBlockAfter(nonnull_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, nonnull_block);

  field_test = tuple_element_is_box_unboxed_element(c, l_field_type, l_field,
    r_field_ptr, r_field_desc, kind);
  LLVMBuildBr(c->builder, continue_block);
  cur_block = LLVMGetInsertBlock(c->builder);
  LLVMAddIncoming(phi, &field_test, &cur_block, 1);

  LLVMMoveBasicBlockAfter(continue_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return phi;
}

// Compares the tuple l_value with r_value. If r_desc is NULL, r_value is an
// object or a tagged pointer. Otherwise r_desc is the descriptor of a tuple or
// of another type, and r_value points to the elements if it's a tuple.
static LLVMValueRef tuple_is_box(compile_t* c, ast_t* left_type,
  reach_type_t* right_type, LLVMValueRef l_value, LLVMValueRef r_value,
  LLVMValueRef r_desc, bool check_cardinality)
{
  pony_assert(LLVMGetTypeKind(LLVMTypeOf(l_value)) == LLVMStructTypeKind);
  pony_assert(LLVMGetTypeKind(LLVMTypeOf(r_value)) == LLVMPointerTypeKind);

  // Unfold type aliases to get the actual tuple type.
  ast_t* unfolded_left = NULL;

  if(ast_id(left_type) == TK_TYPEALIASREF)
  {
    unfolded_left = typealias_unfold(left_type);

    if(unfolded_left != NULL)
      left_type = unfolded_left;
  }

  size_t cardinality = ast_childcount(left_type);

  // If check_cardinality is false, trust the caller and don't do the check.
  // If check_cardinality is true, we can avoid the check if every possible
  // subtype is a tuple and has the correct cardinality.
  if(check_cardinality && (right_type != NULL))
  {
    check_cardinality = false;

    reach_type_t* r_sub;
    size_t i = HASHMAP_BEGIN;

    while((r_sub = reach_type_cache_next(&right_type->subtypes, &i)) != NULL)
    {
      if((ast_id(r_sub->ast) != TK_TUPLETYPE) ||
        (ast_childcount(r_sub->ast) != cardinality))
      {
        check_cardinality = true;
        break;
      }
    }
  }

  LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);
  LLVMValueRef one = LLVMConstInt(c->i1, 1, false);

  LLVMBasicBlockRef this_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef card_block = NULL;

  if(check_cardinality)
    card_block = codegen_block(c, "is_tuple_card");

  LLVMBasicBlockRef post_block = codegen_block(c, "is_tuple_post");

  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");

  LLVMPositionBuilderAtEnd(c->builder, this_block);

  bool rhs_boxed = (r_desc == NULL);

  if(rhs_boxed)
  {
    if(gentagged_has_any_taggable(c))
    {
      // A tagged pointer is never a tuple.
      LLVMValueRef is_tagged = gentagged_is_tagged(c, r_value);
      LLVMBasicBlockRef heap_block = codegen_block(c, "is_tuple_heap");
      LLVMBasicBlockRef tag_post = codegen_block(c, "is_tuple_tag_post");
      LLVMBuildCondBr(c->builder, is_tagged, tag_post, heap_block);

      LLVMPositionBuilderAtEnd(c->builder, tag_post);
      LLVMValueRef tag_false = LLVMConstInt(c->i1, 0, false);
      LLVMAddIncoming(phi, &tag_false, &tag_post, 1);
      LLVMBuildBr(c->builder, post_block);

      LLVMMoveBasicBlockAfter(heap_block, tag_post);
      LLVMPositionBuilderAtEnd(c->builder, heap_block);
      this_block = heap_block;
    }

    r_desc = gendesc_fetch(c, r_value);
  }

  if(card_block != NULL)
  {
    LLVMValueRef l_card = LLVMConstInt(c->i32, cardinality, false);
    LLVMValueRef r_card = gendesc_fieldcount(c, r_desc);
    LLVMValueRef card_test = LLVMBuildICmp(c->builder, LLVMIntEQ, l_card,
      r_card, "");
    LLVMBuildCondBr(c->builder, card_test, card_block, post_block);
    LLVMAddIncoming(phi, &zero, &this_block, 1);

    LLVMPositionBuilderAtEnd(c->builder, card_block);
  }

  LLVMValueRef r_fields;

  if(rhs_boxed)
    r_fields = gendesc_ptr_to_fields(c, r_value, r_desc);
  else
    r_fields = r_value;

  ast_t* l_child = ast_child(left_type);
  unsigned int i = 0;

  LLVMBasicBlockRef next_block = NULL;

  while(l_child != NULL)
  {
    reach_type_t* t = reach_type(c->reach, l_child, c->opt);
    compile_type_t* c_t = (compile_type_t*)t->c_type;

    LLVMValueRef l_elem = LLVMBuildExtractValue(c->builder, l_value, i, "");
    l_elem = gen_assign_cast(c, c_t->use_type, l_elem, l_child);
    LLVMValueRef elem_test = tuple_is_box_element(c, l_child,
      t->bare_method != NULL, l_elem, r_fields, r_desc, cardinality, i);
    next_block = codegen_block(c, "is_tuple_next");
    LLVMBuildCondBr(c->builder, elem_test, next_block, post_block);
    LLVMBasicBlockRef cur_block = LLVMGetInsertBlock(c->builder);
    LLVMAddIncoming(phi, &zero, &cur_block, 1);

    LLVMPositionBuilderAtEnd(c->builder, next_block);

    l_child = ast_sibling(l_child);
    i++;
  }

  LLVMBuildBr(c->builder, post_block);
  LLVMAddIncoming(phi, &one, &next_block, 1);

  LLVMMoveBasicBlockAfter(post_block, next_block);
  LLVMPositionBuilderAtEnd(c->builder, post_block);
  ast_free_unattached(unfolded_left);
  return phi;
}

static LLVMValueRef box_is_box(compile_t* c, reach_type_t* left_type,
  LLVMValueRef l_value, LLVMValueRef r_value, int sub_kind)
{
  pony_assert(LLVMGetTypeKind(LLVMTypeOf(l_value)) == LLVMPointerTypeKind);
  pony_assert(LLVMGetTypeKind(LLVMTypeOf(r_value)) == LLVMPointerTypeKind);

  LLVMBasicBlockRef this_block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef box_block = codegen_block(c, "is_box");
  LLVMBasicBlockRef num_block = NULL;
  LLVMBasicBlockRef tuple_block = NULL;
  LLVMBasicBlockRef bothtuple_block = NULL;

  if((sub_kind & SUBTYPE_KIND_NUMERIC) != 0)
    num_block = codegen_block(c, "is_num");

  if((sub_kind & SUBTYPE_KIND_TUPLE) != 0)
  {
    tuple_block = codegen_block(c, "is_tuple");
    bothtuple_block = codegen_block(c, "is_bothtuple");
  }

  LLVMBasicBlockRef unreachable_block = codegen_block(c, "unreachable");
  LLVMBasicBlockRef post_block = codegen_block(c, "is_post");

  LLVMValueRef eq_addr = LLVMBuildICmp(c->builder, LLVMIntEQ, l_value, r_value,
    "");
  LLVMBuildCondBr(c->builder, eq_addr, post_block, box_block);

  LLVMPositionBuilderAtEnd(c->builder, box_block);

  LLVMBasicBlockRef tagptr_block = NULL;
  LLVMBasicBlockRef both_tagged_block = NULL;
  LLVMBasicBlockRef mixed_block = NULL;
  LLVMValueRef tagptr_eq = NULL;
  LLVMValueRef mixed_eq = LLVMConstInt(c->i1, 0, false);
  LLVMBasicBlockRef switch_block = box_block;

  if(gentagged_has_any_taggable(c))
  {
    // Either or both of l_value/r_value may be tagged pointers.
    LLVMValueRef l_tagged = gentagged_is_tagged(c, l_value);
    LLVMValueRef r_tagged = gentagged_is_tagged(c, r_value);
    LLVMValueRef either_tagged = LLVMBuildOr(c->builder, l_tagged, r_tagged,
      "");

    tagptr_block = codegen_block(c, "is_tagptr");
    LLVMBasicBlockRef heap_block = codegen_block(c, "is_heap");
    LLVMBuildCondBr(c->builder, either_tagged, tagptr_block, heap_block);

    // Tagged path: at least one side is tagged. If both are tagged, the raw
    // i64 representation encodes type and value, so a direct compare suffices.
    // If only one is tagged, the other can still be the same number in a box:
    // a match that takes a number out of a boxed tuple boxes it without a tag.
    LLVMPositionBuilderAtEnd(c->builder, tagptr_block);
    LLVMValueRef both_tagged = LLVMBuildAnd(c->builder, l_tagged, r_tagged,
      "");

    both_tagged_block = codegen_block(c, "is_both_tagged");
    mixed_block = codegen_block(c, "is_mixed_tag");
    LLVMBuildCondBr(c->builder, both_tagged, both_tagged_block, mixed_block);

    LLVMPositionBuilderAtEnd(c->builder, both_tagged_block);
    LLVMValueRef l_int = LLVMBuildPtrToInt(c->builder, l_value, c->i64, "");
    LLVMValueRef r_int = LLVMBuildPtrToInt(c->builder, r_value, c->i64, "");
    tagptr_eq = LLVMBuildICmp(c->builder, LLVMIntEQ, l_int, r_int, "");
    LLVMBuildBr(c->builder, post_block);

    LLVMMoveBasicBlockAfter(mixed_block, both_tagged_block);
    LLVMPositionBuilderAtEnd(c->builder, mixed_block);

    if((sub_kind & SUBTYPE_KIND_NUMERIC) != 0)
    {
      LLVMValueRef tagged = LLVMBuildSelect(c->builder, l_tagged, l_value,
        r_value, "");
      LLVMValueRef boxed = LLVMBuildSelect(c->builder, l_tagged, r_value,
        l_value, "");
      LLVMValueRef desc = gendesc_fetch(c, boxed);
      mixed_eq = tagged_is_raw_number(c, tagged,
        gendesc_ptr_to_fields(c, boxed, desc), desc);
    }

    LLVMBuildBr(c->builder, post_block);
    mixed_block = LLVMGetInsertBlock(c->builder);

    // Heap path: neither side is tagged, use existing descriptor logic.
    LLVMMoveBasicBlockAfter(heap_block, mixed_block);
    LLVMPositionBuilderAtEnd(c->builder, heap_block);
    switch_block = heap_block;
  }

  LLVMValueRef l_desc = NULL;

  // sub_kind leaves out numbers that only the left type has, so check the left
  // value's kind before calling __is, which only tuples have. When sub_kind has
  // only numbers, no check is needed: the number code compares the descriptors
  // first.
  int left_kind = subtype_kind(left_type);
  bool only_numbers = sub_kind == SUBTYPE_KIND_NUMERIC;
  bool only_tuples = (sub_kind == SUBTYPE_KIND_TUPLE) &&
    (left_kind == SUBTYPE_KIND_TUPLE);
  bool has_other_kind = !only_numbers &&
    ((left_kind & ~(sub_kind & SUBTYPE_KIND_BOXED)) != 0);
  size_t mask_value = has_other_kind ? 3 : 2;
  LLVMValueRef boxed_mask = LLVMConstInt(c->i32, mask_value, false);

  if(only_numbers)
  {
    LLVMBuildBr(c->builder, num_block);
  } else if(only_tuples) {
    LLVMBuildBr(c->builder, tuple_block);
  } else {
    l_desc = gendesc_fetch(c, l_value);
    LLVMValueRef left_boxed = LLVMBuildAnd(c->builder,
      gendesc_typeid(c, l_desc), boxed_mask, "");
    LLVMValueRef box_switch = LLVMBuildSwitch(c->builder, left_boxed,
      has_other_kind ? post_block : unreachable_block, 0);

    if(num_block != NULL)
      LLVMAddCase(box_switch, LLVMConstInt(c->i32, 0, false), num_block);

    if(tuple_block != NULL)
      LLVMAddCase(box_switch, LLVMConstInt(c->i32, 2, false), tuple_block);
  }

  LLVMValueRef is_num = NULL;
  if(num_block != NULL)
  {
    LLVMPositionBuilderAtEnd(c->builder, num_block);

    if(l_desc == NULL)
      l_desc = gendesc_fetch(c, l_value);

    LLVMValueRef r_desc = gendesc_fetch(c, r_value);
    is_num = box_is_raw_number(c, l_value, l_desc,
      gendesc_ptr_to_fields(c, r_value, r_desc), r_desc);
    LLVMBuildBr(c->builder, post_block);
    num_block = LLVMGetInsertBlock(c->builder);
  }

  LLVMValueRef is_tuple = NULL;
  if(tuple_block != NULL)
  {
    LLVMPositionBuilderAtEnd(c->builder, tuple_block);

    if(l_desc == NULL)
      l_desc = gendesc_fetch(c, l_value);

    LLVMValueRef l_card = gendesc_fieldcount(c, l_desc);
    LLVMValueRef r_desc = gendesc_fetch(c, r_value);
    LLVMValueRef r_card = gendesc_fieldcount(c, r_desc);
    LLVMValueRef card_test = LLVMBuildICmp(c->builder, LLVMIntEQ, l_card,
      r_card, "");
    LLVMBuildCondBr(c->builder, card_test, bothtuple_block, post_block);

    LLVMPositionBuilderAtEnd(c->builder, bothtuple_block);
    is_tuple = call_tuple_is(c, left_type, l_value, l_desc,
      gendesc_ptr_to_fields(c, r_value, r_desc), r_desc);
    LLVMBuildBr(c->builder, post_block);
  }

  LLVMPositionBuilderAtEnd(c->builder, unreachable_block);
  LLVMBuildUnreachable(c->builder);

  LLVMPositionBuilderAtEnd(c->builder, post_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
  LLVMValueRef one = LLVMConstInt(c->i1, 1, false);
  LLVMValueRef zero = LLVMConstInt(c->i1, 0, false);
  LLVMAddIncoming(phi, &one, &this_block, 1);

  if(tagptr_block != NULL)
  {
    LLVMAddIncoming(phi, &tagptr_eq, &both_tagged_block, 1);
    LLVMAddIncoming(phi, &mixed_eq, &mixed_block, 1);
  }

  if(bothtuple_block != NULL)
    LLVMAddIncoming(phi, &is_tuple, &bothtuple_block, 1);

  if(num_block != NULL)
    LLVMAddIncoming(phi, &is_num, &num_block, 1);

  if(tuple_block != NULL)
    LLVMAddIncoming(phi, &zero, &tuple_block, 1);

  if(has_other_kind)
    LLVMAddIncoming(phi, &zero, &switch_block, 1);

  return phi;
}

// Whether values of the known types a and b can be the same object or the same
// machine-word value. A known intersection holds only values of its known
// members.
static bool known_may_be_same_object(compile_t* c, ast_t* a, ast_t* b)
{
  switch(ast_id(a))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(a);

      if(unfolded == NULL)
        return false;

      bool r = known_may_be_same_object(c, unfolded, b);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(a); child != NULL;
        child = ast_sibling(child))
      {
        if(is_known(child) && known_may_be_same_object(c, child, b))
          return true;
      }

      return false;

    case TK_ARROW:
      return known_may_be_same_object(c, ast_childidx(a, 1), b);

    case TK_NOMINAL:
      if(ast_id(b) != TK_NOMINAL)
        return known_may_be_same_object(c, b, a);

      return reach_may_be_same_nominal(c->reach, a, b, c->opt);

    default: {}
  }

  return false;
}

// Whether a value of sub can be a value of super, ignoring capabilities. True
// when a recursion-divergence guard, non-monotone boundary, or indeterminate
// iftype guard stopped the check, because a stopped subtype check returns
// false conservatively.
static bool may_be_subtype(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  bool stopped = false;

  if(is_subtype_ignore_cap_noting_guard(sub, super, &stopped, opt))
    return true;

  return stopped;
}

// Whether a value of the abstract type can be a value of the known type. Reach
// records subtypes that may_be_subtype doesn't find: a reach type has the
// supertypes of each one that is the same type.
static bool known_may_be_abstract(compile_t* c, ast_t* known, ast_t* abstract)
{
  if(may_be_subtype(known, abstract, c->opt))
    return true;

  reach_type_t* k = reach_type(c->reach, known, c->opt);
  reach_type_t* a = reach_type(c->reach, abstract, c->opt);

  return (k != NULL) && (a != NULL) && reach_has_subtype(a, k);
}

static LLVMValueRef gen_is_value(compile_t* c, ast_t* left_type,
  ast_t* right_type, LLVMValueRef l_value, LLVMValueRef r_value)
{
  pony_assert(left_type != NULL);

  LLVMTypeRef l_type = LLVMTypeOf(l_value);
  LLVMTypeRef r_type = LLVMTypeOf(r_value);

  bool right_null = right_type == NULL;

  switch(LLVMGetTypeKind(l_type))
  {
    case LLVMIntegerTypeKind:
    {
      if(l_type == r_type)
      {
        // Different types can have the same machine type, such as I64 and
        // U64. Their values never have the same identity.
        if(!right_null &&
          !known_may_be_same_object(c, left_type, right_type))
          return LLVMConstInt(c->i1, 0, false);

        return LLVMBuildICmp(c->builder, LLVMIntEQ, l_value, r_value, "");
      }

      // If left_type can be a subtype of right_type, ignoring capabilities,
      // check if r_value is a boxed numeric primitive.
      if(right_null || may_be_subtype(left_type, right_type, c->opt))
        return raw_is_box(c, left_type, l_value, r_value);

      // It can't have the same identity.
      return LLVMConstInt(c->i1, 0, false);
    }

    case LLVMFloatTypeKind:
    case LLVMDoubleTypeKind:
    {
      // F32 and F64 have different machine types, so the same machine type
      // means the same type. Two floats are the same value when their bits are
      // the same, so 0.0 is not -0.0, and a NaN is itself.
      if(l_type == r_type)
      {
        LLVMTypeRef bits =
          (LLVMGetTypeKind(l_type) == LLVMFloatTypeKind) ? c->i32 : c->i64;
        l_value = LLVMBuildBitCast(c->builder, l_value, bits, "");
        r_value = LLVMBuildBitCast(c->builder, r_value, bits, "");
        return LLVMBuildICmp(c->builder, LLVMIntEQ, l_value, r_value, "");
      }

      // If left_type can be a subtype of right_type, ignoring capabilities,
      // check if r_value is a boxed numeric primitive.
      if(right_null || may_be_subtype(left_type, right_type, c->opt))
        return raw_is_box(c, left_type, l_value, r_value);

      // It can't have the same identity.
      return LLVMConstInt(c->i1, 0, false);
    }

    case LLVMStructTypeKind:
    {
      if(LLVMGetTypeKind(r_type) == LLVMStructTypeKind)
      {
        return tuple_is(c, left_type, right_type, l_value, r_value);
      } else if(right_null || !is_known(right_type)) {
        reach_type_t* r_right = reach_type(c->reach, right_type, c->opt);

        // If right_type is an abstract type, check if r_value is a boxed tuple.
        // A bare lambda type is abstract too, but its value is a function
        // address: the value is never a tuple and has no descriptor to read.
        if((r_right == NULL) || (r_right->bare_method == NULL))
          return tuple_is_box(c, left_type, r_right, l_value, r_value, NULL,
            true);
      }

      // It can't have the same identity.
      return LLVMConstInt(c->i1, 0, false);
    }

    case LLVMPointerTypeKind:
    {
      if(LLVMGetTypeKind(r_type) != LLVMPointerTypeKind)
        return gen_is_value(c, right_type, left_type, r_value, l_value);

      bool left_known = is_known(left_type);
      bool right_known = !right_null && is_known(right_type);
      reach_type_t* r_left = reach_type(c->reach, left_type, c->opt);
      reach_type_t* r_right = !right_null ?
        reach_type(c->reach, right_type, c->opt) : NULL;

      pony_assert(!right_null || (r_left == NULL) ||
        (r_left->bare_method == NULL));

      // A bare value is a function address. Compare the addresses before the
      // checks below: a bare lambda type with no literal in the program has no
      // reachable subtype, and the checks then give false. C can supply a value
      // of such a type.
      if((r_left != NULL) && (r_left->bare_method != NULL) &&
        (r_right != NULL) && (r_right->bare_method != NULL))
        return LLVMBuildICmp(c->builder, LLVMIntEQ, l_value, r_value, "");

      if(!left_known && !right_known)
      {
        int sub_kind = subtype_kind_overlap(r_left, r_right);

        if((sub_kind & SUBTYPE_KIND_BOXED) != 0)
          return box_is_box(c, r_left, l_value, r_value, sub_kind);

        // If the types can be the same, check the address.
        if(sub_kind != SUBTYPE_KIND_NONE)
          return LLVMBuildICmp(c->builder, LLVMIntEQ, l_value, r_value, "");
      } else if(left_known && right_known) {
        if(known_may_be_same_object(c, left_type, right_type))
          return LLVMBuildICmp(c->builder, LLVMIntEQ, l_value, r_value, "");
      } else {
        ast_t* known;
        ast_t* unknown;

        if(left_known)
        {
          known = left_type;
          unknown = right_type;
        } else {
          known = right_type;
          unknown = left_type;
        }

        // If the types can be the same, check the address. Capabilities don't
        // change which object a value is.
        if(right_null || known_may_be_abstract(c, known, unknown))
          return LLVMBuildICmp(c->builder, LLVMIntEQ, l_value, r_value, "");
      }

      // It can't have the same identity.
      return LLVMConstInt(c->i1, 0, false);
    }

    default: {}
  }

  pony_assert(0);
  return NULL;
}

LLVMValueRef gen_is(compile_t* c, ast_t* ast)
{
  AST_GET_CHILDREN(ast, left, right);

  LLVMValueRef l_value = gen_expr(c, left);

  if((l_value == NULL) || (l_value == GEN_NOVALUE))
    return l_value;

  LLVMValueRef r_value = gen_expr(c, right);

  if((r_value == NULL) || (r_value == GEN_NOVALUE))
    return r_value;

  deferred_reification_t* reify = c->frame->reify;
  ast_t* left_type = deferred_reify(reify, ast_type(left), c->opt);
  ast_t* right_type = deferred_reify(reify, ast_type(right), c->opt);

  codegen_debugloc(c, ast);
  LLVMValueRef result = gen_is_value(c, left_type, right_type,
    l_value, r_value);
  codegen_debugloc(c, NULL);

  ast_free_unattached(left_type);
  ast_free_unattached(right_type);
  return result;
}

LLVMValueRef gen_isnt(compile_t* c, ast_t* ast)
{
  AST_GET_CHILDREN(ast, left, right);

  LLVMValueRef l_value = gen_expr(c, left);

  if((l_value == NULL) || (l_value == GEN_NOVALUE))
    return l_value;

  LLVMValueRef r_value = gen_expr(c, right);

  if((r_value == NULL) || (r_value == GEN_NOVALUE))
    return r_value;

  deferred_reification_t* reify = c->frame->reify;
  ast_t* left_type = deferred_reify(reify, ast_type(left), c->opt);
  ast_t* right_type = deferred_reify(reify, ast_type(right), c->opt);

  codegen_debugloc(c, ast);
  LLVMValueRef result = gen_is_value(c, left_type, right_type,
    l_value, r_value);
  result = LLVMBuildNot(c->builder, result, "");
  codegen_debugloc(c, NULL);

  ast_free_unattached(left_type);
  ast_free_unattached(right_type);
  return result;
}

void gen_is_tuple_fun(compile_t* c, reach_type_t* t)
{
  pony_assert(t->underlying == TK_TUPLETYPE);

  reach_method_t* m = reach_method(t, TK_BOX, stringtab(c->opt->strtab, "__is"), NULL, c->opt);

  if(m == NULL)
    return;

  compile_method_t* c_m = (compile_method_t*)m->c_method;

  LLVMTypeRef params[3];
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->ptr;
  c_m->func_type = LLVMFunctionType(c->i1, params, 3, false);
  c_m->func = codegen_addfun(c, m->full_name, c_m->func_type, true);

  codegen_startfun(c, c_m->func, NULL, NULL, NULL, false);
  LLVMValueRef l_value = LLVMGetParam(codegen_fun(c), 0);
  LLVMValueRef r_fields = LLVMGetParam(codegen_fun(c), 1);
  LLVMValueRef r_desc = LLVMGetParam(codegen_fun(c), 2);

  l_value = gen_unbox(c, t->ast_cap, l_value);

  // The callers of __is have already checked the cardinality. Don't recheck it
  // in tuple_is_box().
  LLVMValueRef same_identity = tuple_is_box(c, t->ast_cap, NULL, l_value,
    r_fields, r_desc, false);
  genfun_build_ret(c, same_identity);

  codegen_finishfun(c);
}

LLVMValueRef gen_numeric_size_table(compile_t* c)
{
  uint32_t len = c->reach->numeric_type_count;
  if(len == 0)
    return NULL;

  size_t size = len * sizeof(LLVMValueRef);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(size);

  uint32_t count = 0;
  reach_type_t* t;
  size_t i = HASHMAP_BEGIN;

  while(count < len)
  {
    t = reach_types_next(&c->reach->types, &i);
    pony_assert(t != NULL);

    if(t->is_trait || (t->underlying == TK_STRUCT))
      continue;

    uint32_t type_id = t->type_id;
    if((type_id % 4) == 0)
    {
      size_t type_size = (size_t)LLVMABISizeOfType(c->target_data,
        ((compile_type_t*)t->c_type)->mem_type);
      args[type_id >> 2] = LLVMConstInt(c->i32, type_size, false);
      count++;
    }
  }

  LLVMTypeRef type = LLVMArrayType(c->i32, len);
  LLVMValueRef table = LLVMAddGlobal(c->module, type, "__NumSizeTable");
  LLVMValueRef value = LLVMConstArray(c->i32, args, len);
  LLVMSetInitializer(table, value);
  LLVMSetGlobalConstant(table, true);
  LLVMSetAlignment(table, 4);
  LLVMSetLinkage(table, LLVMExternalLinkage);

  ponyint_pool_free_size(size, args);

  return table;
}
