#include "genmatch.h"
#include "gengc.h"
#include "gencall.h"
#include "gencontrol.h"
#include "gendesc.h"
#include "genfun.h"
#include "gengc.h"
#include "genexpr.h"
#include "gentagged.h"
#include "genoperator.h"
#include "genopt.h"
#include "genreference.h"
#include "../expr/match.h"
#include "../pass/expr.h"
#include "../type/subtype.h"
#include "../type/matchtype.h"
#include "../type/alias.h"
#include "../type/typealias.h"
#include "../type/viewpoint.h"
#include "../type/lookup.h"
#include "ponyassert.h"

typedef enum
{
  WEIGHT_NONE,
  WEIGHT_LIKELY,
  WEIGHT_UNLIKELY
} match_weight_t;

static bool check_type(compile_t* c, LLVMValueRef ptr, LLVMValueRef desc,
  ast_t* pattern_type, LLVMBasicBlockRef next_block, match_weight_t weight);

static bool dynamic_match_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block);

static bool dynamic_match_object(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block);

static bool static_match(compile_t* c, LLVMValueRef value, ast_t* type,
  ast_t* pattern, LLVMBasicBlockRef next_block);

// An unboxed tuple that isn't a subtype of the type a pattern binds it as
// would need a conversion to another layout. Code generation has no such
// conversion (ponylang/ponyc#7775). The type checker rejects such a pattern
// (check_capture_tuple_layout in expr/match.c), except where only a type
// argument, or the narrowed result type of a call, makes the match type that
// tuple. There the pattern doesn't match.
static bool unconvertible_tuple_doesnt_match(compile_t* c,
  LLVMBasicBlockRef next_block)
{
  // The pattern can't be the one that makes the match exhaustive: for that,
  // the match type would have to be a subtype of the pattern's type.
  pony_assert(next_block != NULL);
  LLVMBuildBr(c->builder, next_block);
  LLVMPositionBuilderAtEnd(c->builder,
    codegen_block(c, "unconvertible_tuple"));
  return true;
}

static void make_branchweights(compile_t* c, LLVMValueRef br,
  match_weight_t weight)
{
  switch(weight)
  {
    case WEIGHT_LIKELY:
    {
      unsigned int weights[] =
        {PONY_BRANCHWEIGHT_LIKELY, PONY_BRANCHWEIGHT_UNLIKELY};
      attach_branchweights_metadata(c->context, br, weights, 2);
      break;
    }

    case WEIGHT_UNLIKELY:
    {
      unsigned int weights[] =
        {PONY_BRANCHWEIGHT_UNLIKELY, PONY_BRANCHWEIGHT_LIKELY};
      attach_branchweights_metadata(c->context, br, weights, 2);
      break;
    }

    default: {}
  }
}

static ast_t* eq_param_type(compile_t* c, ast_t* pattern)
{
  ast_t* pattern_type = deferred_reify(c->frame->reify, ast_type(pattern),
    c->opt);
  // Pass from=NULL so lookup skips its private-access checks (which are gated on
  // from != NULL && opt != NULL). Codegen must not re-enforce access control,
  // which is why this historically passed a NULL opt; but opt is now needed so
  // the subtype machinery (is_bare) can intern into this compilation's table.
  deferred_reification_t* fun = lookup(c->opt, NULL, pattern_type, c->str_eq);

  AST_GET_CHILDREN(fun->ast, cap, id, typeparams, params, result, guard,
    partial);
  ast_t* param = ast_child(params);
  ast_t* type = ast_childidx(param, 1);

  ast_t* r_type = deferred_reify(fun, type, c->opt);

  ast_free_unattached(pattern_type);
  deferred_reify_free(fun);
  return r_type;
}

static bool check_nominal(compile_t* c, LLVMValueRef desc, ast_t* pattern_type,
  LLVMBasicBlockRef next_block, match_weight_t weight)
{
  LLVMValueRef test = gendesc_isnominal(c, desc, pattern_type);

  if(test == GEN_NOVALUE)
    return false;

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  if(next_block == NULL)
    next_block = continue_block;

  LLVMValueRef br = LLVMBuildCondBr(c->builder, test, continue_block,
    next_block);

  make_branchweights(c, br, weight);

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return true;
}

static LLVMValueRef safe_ptr_to_fields(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc)
{
  if(!gentagged_has_any_taggable(c))
    return gendesc_ptr_to_fields(c, object, desc);

  LLVMValueRef is_tagged = gentagged_is_tagged(c, object);

  LLVMBasicBlockRef tagged_block = codegen_block(c, "ptf_tagged");
  LLVMBasicBlockRef heap_block = codegen_block(c, "ptf_heap");
  LLVMBasicBlockRef merge_block = codegen_block(c, "ptf_merge");
  LLVMBuildCondBr(c->builder, is_tagged, tagged_block, heap_block);

  LLVMPositionBuilderAtEnd(c->builder, tagged_block);
  LLVMValueRef null_ptr = LLVMConstNull(c->ptr);
  LLVMBuildBr(c->builder, merge_block);

  LLVMMoveBasicBlockAfter(heap_block, tagged_block);
  LLVMPositionBuilderAtEnd(c->builder, heap_block);
  LLVMValueRef heap_ptr = gendesc_ptr_to_fields(c, object, desc);
  LLVMBasicBlockRef heap_from = LLVMGetInsertBlock(c->builder);
  LLVMBuildBr(c->builder, merge_block);

  LLVMMoveBasicBlockAfter(merge_block, heap_from);
  LLVMPositionBuilderAtEnd(c->builder, merge_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->ptr, "");
  LLVMValueRef ptrs[2] = {null_ptr, heap_ptr};
  LLVMBasicBlockRef blocks[2] = {tagged_block, heap_from};
  LLVMAddIncoming(phi, ptrs, blocks, 2);
  return phi;
}

static void check_cardinality(compile_t* c, LLVMValueRef desc, size_t size,
  LLVMBasicBlockRef next_block)
{
  LLVMValueRef field_count = gendesc_fieldcount(c, desc);
  LLVMValueRef count = LLVMConstInt(c->i32, size, false);
  LLVMValueRef test = LLVMBuildICmp(c->builder, LLVMIntEQ, count, field_count,
    "");

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  if(next_block == NULL)
    next_block = continue_block;

  LLVMBuildCondBr(c->builder, test, continue_block, next_block);
  LLVMPositionBuilderAtEnd(c->builder, continue_block);
}

static bool check_tuple(compile_t* c, LLVMValueRef ptr, LLVMValueRef desc,
  ast_t* pattern_type, LLVMBasicBlockRef next_block, match_weight_t weight)
{
  // First check cardinality.
  size_t size = ast_childcount(pattern_type);
  check_cardinality(c, desc, size, next_block);

  // If we get here, the match expression has the right cardinality.
  ast_t* pattern_child = ast_child(pattern_type);

  for(int i = 0; pattern_child != NULL; i++)
  {
    // Get the field offset and field descriptor from the tuple descriptor.
    LLVMValueRef field_info = gendesc_fieldinfo(c, desc, i);
    LLVMValueRef field_ptr = gendesc_fieldptr(c, ptr, field_info);
    LLVMValueRef field_desc = gendesc_fielddesc(c, field_info);

    // If we have a null descriptor, load the object.
    LLVMBasicBlockRef null_block = codegen_block(c, "null_desc");
    LLVMBasicBlockRef nonnull_block = codegen_block(c, "nonnull_desc");
    LLVMBasicBlockRef continue_block = codegen_block(c, "merge_desc");
    LLVMValueRef test = LLVMBuildIsNull(c->builder, field_desc, "");
    LLVMBuildCondBr(c->builder, test, null_block, nonnull_block);

    // Load the object, load its descriptor, and continue from there.
    LLVMPositionBuilderAtEnd(c->builder, null_block);
    LLVMValueRef object_ptr = field_ptr;
    LLVMValueRef object = LLVMBuildLoad2(c->builder, c->ptr, object_ptr,
      "");

    LLVMValueRef object_desc = gentagged_fetch_desc_or_heap_all(c, object,
      "ct_obj");

    object_ptr = safe_ptr_to_fields(c, object, object_desc);

    if(!check_type(c, object_ptr, object_desc, pattern_child, next_block,
      weight))
      return false;

    LLVMBuildBr(c->builder, continue_block);

    // Continue with the pointer and descriptor.
    LLVMMoveBasicBlockAfter(nonnull_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, nonnull_block);

    if(!check_type(c, field_ptr, field_desc, pattern_child, next_block,
      weight))
      return false;

    LLVMBuildBr(c->builder, continue_block);

    // Merge the two branches.
    LLVMMoveBasicBlockAfter(continue_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, continue_block);
    pattern_child = ast_sibling(pattern_child);
  }

  return true;
}

static bool check_union_or_isect(compile_t* c, LLVMValueRef desc,
  ast_t* pattern_type, LLVMBasicBlockRef next_block, match_weight_t weight)
{
  LLVMValueRef test = gendesc_istrait(c, desc, pattern_type);

  if(test == GEN_NOVALUE)
    return false;

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  if(next_block == NULL)
    next_block = continue_block;

  LLVMValueRef br = LLVMBuildCondBr(c->builder, test, continue_block,
    next_block);

  make_branchweights(c, br, weight);

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return true;
}

static bool check_type(compile_t* c, LLVMValueRef ptr, LLVMValueRef desc,
  ast_t* pattern_type, LLVMBasicBlockRef next_block, match_weight_t weight)
{
  switch(ast_id(pattern_type))
  {
    case TK_NOMINAL:
      // We are trying to capture the match expression as a nominal.
      return check_nominal(c, desc, pattern_type, next_block, weight);

    case TK_TUPLETYPE:
      // We are trying to capture the match expression as a tuple.
      return check_tuple(c, ptr, desc, pattern_type, next_block, weight);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // We are trying to capture the match expression as a union or intersection.
      return check_union_or_isect(c, desc, pattern_type, next_block, weight);

    case TK_ARROW:
      // We are trying to capture the match expression as a viewpoint type, so
      // try again with the right-hand side of the arrow.
      return check_type(c, ptr, desc, ast_childidx(pattern_type, 1),
        next_block, weight);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(pattern_type);
      pony_assert(unfolded != NULL);

      bool ok = check_type(c, ptr, desc, unfolded, next_block, weight);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool check_value(compile_t* c, ast_t* pattern, ast_t* param_type,
  LLVMValueRef value, LLVMBasicBlockRef next_block)
{
  reach_type_t* t = reach_type(c->reach, param_type, c->opt);
  LLVMValueRef r_value = gen_assign_cast(c,
    ((compile_type_t*)t->c_type)->use_type, value, param_type);

  if(r_value == NULL)
    return false;

  LLVMValueRef result = gen_pattern_eq(c, pattern, r_value,
    next_block != NULL);

  if(result == NULL)
    return false;

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  if(next_block == NULL)
    next_block = continue_block;

  LLVMValueRef br = LLVMBuildCondBr(c->builder, result, continue_block,
    next_block);

  handle_branch_prediction_default(c->context, br, ast_parent(pattern), c);

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return true;
}

// Box a raw unboxed value (numeric primitive or inline tuple) into a heap-
// allocated object using the value's runtime descriptor.  field_ptr points to
// the raw data inside a tuple's fields area; field_desc is the descriptor for
// that field's concrete type.
//
// Type-id encoding (see reach.c type_id assignment):
//   odd  → object (class/actor), stored as a pointer — never needs this path
//   even → numeric primitive or tuple, stored as raw inline data
static LLVMValueRef box_field_with_descriptor(compile_t* c,
  LLVMValueRef field_ptr, LLVMValueRef field_desc)
{
  // Read the object size from the descriptor.
  LLVMValueRef size = gendesc_size(c, field_desc);
  LLVMValueRef size_ext = LLVMBuildZExt(c->builder, size, c->intptr, "");

  // Allocate a new object.
  LLVMValueRef alloc_args[2];
  alloc_args[0] = codegen_ctx(c);
  alloc_args[1] = size_ext;
  LLVMValueRef object = gencall_runtime(c, "pony_alloc", alloc_args, 2, "");

  // Store the descriptor at offset 0.
  LLVMValueRef desc_ptr = LLVMBuildStructGEP2(c->builder, c->object_type,
    object, 0, "");
  LLVMBuildStore(c->builder, field_desc, desc_ptr);

  // Copy the raw data into the object's value area.  DESC_FIELD_OFFSET gives
  // the byte offset from the object start to the value/fields area, respecting
  // alignment (e.g. I128 on x86-64 has the value at offset 16, not 8).
  LLVMValueRef obj_data = gendesc_ptr_to_fields(c, object, field_desc);
  LLVMValueRef field_offset = gendesc_fieldoffset(c, field_desc);
  LLVMValueRef field_offset_ext = LLVMBuildZExt(c->builder, field_offset,
    c->intptr, "");
  LLVMValueRef copy_size = LLVMBuildSub(c->builder, size_ext,
    field_offset_ext, "");
  gencall_memcpy(c, obj_data, field_ptr, copy_size);

  return object;
}

static bool dynamic_tuple_element(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block, int elem)
{
  // If we have a capture, generate the alloca now.
  switch(ast_id(pattern))
  {
    case TK_MATCH_CAPTURE:
      if(gen_localdecl(c, pattern) == NULL)
        return false;
      break;

    case TK_DONTCAREREF:
      // Ignore the element.
      return true;

    default: {}
  }

  // Get the field offset and field descriptor from the tuple descriptor.
  LLVMValueRef field_info = gendesc_fieldinfo(c, desc, elem);
  LLVMValueRef field_ptr = gendesc_fieldptr(c, ptr, field_info);
  LLVMValueRef field_desc = gendesc_fielddesc(c, field_info);

  // If we have a null descriptor, load the object.
  LLVMBasicBlockRef null_block = codegen_block(c, "null_desc");
  LLVMBasicBlockRef nonnull_block = codegen_block(c, "nonnull_desc");
  LLVMBasicBlockRef continue_block = codegen_block(c, "merge_desc");
  LLVMValueRef test = LLVMBuildIsNull(c->builder, field_desc, "");
  LLVMBuildCondBr(c->builder, test, null_block, nonnull_block);

  codegen_local_lifetime_state_t lifetime_state;
  codegen_local_lifetime_save(c, &lifetime_state);

  // Load the object, load its descriptor, and continue from there.
  LLVMPositionBuilderAtEnd(c->builder, null_block);
  LLVMValueRef object_ptr = field_ptr;
  LLVMValueRef object = LLVMBuildLoad2(c->builder, c->ptr, object_ptr, "");

  LLVMValueRef object_desc = gentagged_fetch_desc_or_heap_all(c, object,
    "dte");

  if(!dynamic_match_object(c, object, object_desc, pattern, next_block))
  {
    codegen_local_lifetime_free(&lifetime_state);
    return false;
  }

  LLVMBuildBr(c->builder, continue_block);

  // Continue with the pointer and descriptor.
  codegen_local_lifetime_restore(c, &lifetime_state);
  codegen_local_lifetime_free(&lifetime_state);

  LLVMMoveBasicBlockAfter(nonnull_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, nonnull_block);

  if(!dynamic_match_ptr(c, field_ptr, field_desc, pattern, next_block))
    return false;

  LLVMBuildBr(c->builder, continue_block);

  // Merge the two branches.
  LLVMMoveBasicBlockAfter(continue_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return true;
}

static bool dynamic_tuple_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block)
{
  // First check cardinality.
  size_t size = ast_childcount(pattern);
  check_cardinality(c, desc, size, next_block);

  // If we get here, the match expression has the right cardinality.
  ast_t* pattern_child = ast_child(pattern);

  for(int i = 0; pattern_child != NULL; i++)
  {
    pony_assert(ast_id(pattern_child) == TK_SEQ);
    ast_t* pattern_expr = pattern_unwrap_seq(pattern_child);

    if(!dynamic_tuple_element(c, ptr, desc, pattern_expr, next_block, i))
      return false;

    pattern_child = ast_sibling(pattern_child);
  }

  return true;
}

// Load the value of a tuple field whose concrete type is described by desc,
// using pattern_type to determine the expected LLVM representation.
//
// The field at ptr may be a raw inline value or an object pointer, depending
// on the runtime type_id from the descriptor:
//   odd  type_id → object (class/actor), data at ptr is a pointer
//   even type_id → numeric or tuple, data at ptr is raw inline data
// See reach.c for the type_id assignment scheme.
//
// When pattern_type's use_type is a pointer (union, interface, trait, or
// class), the actual field data may still be a raw unboxed primitive (e.g. a
// U8 matched against (U8 | U16)). In that case we must box the raw value
// into a heap object so the caller sees a uniform pointer representation.
static LLVMValueRef load_tuple_field_value(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern_type)
{
  reach_type_t* t = reach_type(c->reach, pattern_type, c->opt);
  LLVMTypeRef use_type = ((compile_type_t*)t->c_type)->use_type;

  if(LLVMGetTypeKind(use_type) != LLVMPointerTypeKind)
    return LLVMBuildLoad2(c->builder, use_type, ptr, "");

  // The pattern expects a pointer. Check the runtime type_id to determine
  // whether the field data is an object pointer (odd type_id) or raw inline
  // data (even type_id).
  LLVMValueRef type_id = gendesc_typeid(c, desc);
  LLVMValueRef is_odd = LLVMBuildAnd(c->builder, type_id,
    LLVMConstInt(c->i32, 1, false), "");
  LLVMValueRef is_object = LLVMBuildICmp(c->builder, LLVMIntNE, is_odd,
    LLVMConstInt(c->i32, 0, false), "");

  LLVMBasicBlockRef object_block = codegen_block(c, "value_is_object");
  LLVMBasicBlockRef raw_block = codegen_block(c, "value_is_raw");
  LLVMBasicBlockRef merge_block = codegen_block(c, "value_merge");
  LLVMBuildCondBr(c->builder, is_object, object_block, raw_block);

  // Object: load the pointer directly.
  LLVMPositionBuilderAtEnd(c->builder, object_block);
  LLVMValueRef object_value = LLVMBuildLoad2(c->builder, c->ptr, ptr, "");
  LLVMBuildBr(c->builder, merge_block);
  LLVMBasicBlockRef object_from = LLVMGetInsertBlock(c->builder);

  // Raw value: box it into a heap-allocated object.
  LLVMMoveBasicBlockAfter(raw_block, object_from);
  LLVMPositionBuilderAtEnd(c->builder, raw_block);
  LLVMValueRef boxed_value = box_field_with_descriptor(c, ptr, desc);
  LLVMBuildBr(c->builder, merge_block);
  LLVMBasicBlockRef raw_from = LLVMGetInsertBlock(c->builder);

  // Merge.
  LLVMMoveBasicBlockAfter(merge_block, raw_from);
  LLVMPositionBuilderAtEnd(c->builder, merge_block);
  LLVMValueRef value = LLVMBuildPhi(c->builder, c->ptr, "");
  LLVMValueRef values[2] = {object_value, boxed_value};
  LLVMBasicBlockRef blocks[2] = {object_from, raw_from};
  LLVMAddIncoming(value, values, blocks, 2);
  return value;
}

static bool dynamic_value_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block)
{
  // Get the type of the right-hand side of the pattern's eq() function.
  ast_t* param_type = eq_param_type(c, pattern);

  ast_t* the_case = ast_parent(pattern);
  match_weight_t weight;
  if(ast_has_annotation(the_case, "likely", c->opt->strtab))
    weight = WEIGHT_LIKELY;
  else if(ast_has_annotation(the_case, "unlikely", c->opt->strtab))
    weight = WEIGHT_UNLIKELY;
  else
    weight = WEIGHT_NONE;

  // Check the runtime type. We pass a pointer to the fields because we may
  // still need to match a tuple type inside a type expression.
  if(!check_type(c, ptr, desc, param_type, next_block, weight))
    return false;

  LLVMValueRef value = load_tuple_field_value(c, ptr, desc, param_type);

  return check_value(c, pattern, param_type, value, next_block);
}

static bool dynamic_capture_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block)
{
  ast_t* pattern_type = deferred_reify(c->frame->reify, ast_type(pattern),
    c->opt);

  ast_t* the_case = ast_parent(pattern);
  match_weight_t weight;
  if(ast_has_annotation(the_case, "likely", c->opt->strtab))
    weight = WEIGHT_LIKELY;
  else if(ast_has_annotation(the_case, "unlikely", c->opt->strtab))
    weight = WEIGHT_UNLIKELY;
  else
    weight = WEIGHT_NONE;

  // Check the runtime type. We pass a pointer to the fields because we may
  // still need to match a tuple type inside a type expression.
  if(!check_type(c, ptr, desc, pattern_type, next_block, weight))
  {
    ast_free_unattached(pattern_type);
    return false;
  }

  LLVMValueRef value = load_tuple_field_value(c, ptr, desc, pattern_type);

  LLVMValueRef r = gen_assign_value(c, pattern, value, pattern_type);

  ast_free_unattached(pattern_type);
  return r != NULL;
}

static bool dynamic_match_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block)
{
  switch(ast_id(pattern))
  {
    case TK_NONE:
      return true;

    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      // Capture the match expression (or element thereof).
      return dynamic_capture_ptr(c, ptr, desc, pattern, next_block);

    case TK_TUPLE:
    {
      // Treat a one element tuple as its component expression.
      ast_t* child = ast_child(pattern);

      if(ast_sibling(child) == NULL)
        return dynamic_match_ptr(c, ptr, desc, child, next_block);

      // Destructure the match expression (or element thereof).
      return dynamic_tuple_ptr(c, ptr, desc, pattern, next_block);
    }

    default:
      // Test the match expression (or element thereof).
      return dynamic_value_ptr(c, ptr, desc, pattern, next_block);
  }

  return true;
}

static bool dynamic_value_object(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block)
{
  // Get the type of the right-hand side of the pattern's eq() function.
  ast_t* param_type = eq_param_type(c, pattern);

  LLVMValueRef ptr = safe_ptr_to_fields(c, object, desc);

  ast_t* the_case = ast_parent(pattern);
  match_weight_t weight;
  if(ast_has_annotation(the_case, "likely", c->opt->strtab))
    weight = WEIGHT_LIKELY;
  else if(ast_has_annotation(the_case, "unlikely", c->opt->strtab))
    weight = WEIGHT_UNLIKELY;
  else
    weight = WEIGHT_NONE;

  // Check the runtime type. We pass a pointer to the fields because we may
  // still need to match a tuple type inside a type expression.
  if(!check_type(c, ptr, desc, param_type, next_block, weight))
    return false;

  return check_value(c, pattern, param_type, object, next_block);
}

static bool dynamic_capture_object(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block)
{
  ast_t* pattern_type = deferred_reify(c->frame->reify, ast_type(pattern),
    c->opt);

  LLVMValueRef ptr = safe_ptr_to_fields(c, object, desc);

  ast_t* the_case = ast_parent(pattern);
  match_weight_t weight;
  if(ast_has_annotation(the_case, "likely", c->opt->strtab))
    weight = WEIGHT_LIKELY;
  else if(ast_has_annotation(the_case, "unlikely", c->opt->strtab))
    weight = WEIGHT_UNLIKELY;
  else
    weight = WEIGHT_NONE;

  // Check the runtime type. We pass a pointer to the fields because we may
  // still need to match a tuple type inside a type expression.
  if(!check_type(c, ptr, desc, pattern_type, next_block, weight))
  {
    ast_free_unattached(pattern_type);
    return false;
  }

  // As long as the type is correct, we can assign it, with gen_assign_value()
  // handling boxing and unboxing. We pass the type of the pattern as the type
  // of the object.
  LLVMValueRef r = gen_assign_value(c, pattern, object, pattern_type);

  ast_free_unattached(pattern_type);
  return r != NULL;
}

static bool dynamic_match_object(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc, ast_t* pattern, LLVMBasicBlockRef next_block)
{
  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      return true;

    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      // Capture the match expression (or element thereof).
      return dynamic_capture_object(c, object, desc, pattern, next_block);

    case TK_TUPLE:
    {
      // Treat a one element tuple as its component expression.
      ast_t* child = ast_child(pattern);

      if(ast_sibling(child) == NULL)
        return dynamic_match_object(c, object, desc, child, next_block);

      LLVMValueRef ptr = safe_ptr_to_fields(c, object, desc);

      // Destructure the match expression (or element thereof).
      return dynamic_tuple_ptr(c, ptr, desc, pattern, next_block);
    }

    default:
      // Test the match expression (or element thereof).
      return dynamic_value_object(c, object, desc, pattern, next_block);
  }

  return true;
}

static bool static_tuple_from_tuple(compile_t* c, LLVMValueRef value,
  ast_t* type, ast_t* pattern, LLVMBasicBlockRef next_block)
{
  // The match expression is a tuple. The type checker will have made sure
  // it's the right cardinality and each element has a useful type relation
  // with the pattern.
  pony_assert(LLVMGetTypeKind(LLVMTypeOf(value)) == LLVMStructTypeKind);

  // We have a static type.
  ast_t* type_child = ast_child(type);
  ast_t* pattern_child = ast_child(pattern);

  // Destructure the tuple and continue pattern matching on each element.
  for(int i = 0; pattern_child != NULL; i++)
  {
    pony_assert(ast_id(pattern_child) == TK_SEQ);
    ast_t* pattern_expr = pattern_unwrap_seq(pattern_child);
    LLVMValueRef elem = LLVMBuildExtractValue(c->builder, value, i, "");

    if(!static_match(c, elem, type_child, pattern_expr, next_block))
      return false;

    type_child = ast_sibling(type_child);
    pattern_child = ast_sibling(pattern_child);
  }

  pony_assert(type_child == NULL);
  return true;
}

static bool static_tuple(compile_t* c, LLVMValueRef value, ast_t* type,
  ast_t* pattern, LLVMBasicBlockRef next_block)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_NOMINAL:
    {
      pony_assert((ast_id(type) != TK_NOMINAL) || is_top_type(type, true, c->opt));

      reach_type_t* t = reach_type(c->reach, type, c->opt);
      LLVMValueRef desc;

      if(t != NULL)
        desc = gentagged_fetch_desc_or_heap(c, value, t, "tup");
      else
        desc = gendesc_fetch(c, value);

      LLVMValueRef ptr = safe_ptr_to_fields(c, value, desc);
      return dynamic_tuple_ptr(c, ptr, desc, pattern, next_block);
    }

    case TK_TUPLETYPE:
      return static_tuple_from_tuple(c, value, type, pattern, next_block);

    case TK_ARROW:
      return static_tuple(c, value, ast_childidx(type, 1), pattern,
        next_block);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);

      bool ok = static_tuple(c, value, unfolded, pattern, next_block);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  // Can't match.
  LLVMBuildBr(c->builder, next_block);
  return true;
}

static bool static_value(compile_t* c, LLVMValueRef value, ast_t* type,
  ast_t* pattern, LLVMBasicBlockRef next_block)
{
  // Get the type of the right-hand side of the pattern's eq() function.
  ast_t* param_type = eq_param_type(c, pattern);

  if(!is_subtype_ignore_cap(type, param_type, NULL, c->opt))
  {
    if(LLVMTypeOf(value) != c->ptr)
    {
      ast_free_unattached(param_type);
      return unconvertible_tuple_doesnt_match(c, next_block);
    }

    // Switch to dynamic value checking.

    reach_type_t* t = reach_type(c->reach, type, c->opt);
    LLVMValueRef desc;

    if(t != NULL)
      desc = gentagged_fetch_desc_or_heap(c, value, t, "val");
    else
      desc = gendesc_fetch(c, value);

    return dynamic_value_object(c, value, desc, pattern, next_block);
  }

  return check_value(c, pattern, param_type, value, next_block);
}

static bool static_capture(compile_t* c, LLVMValueRef value, ast_t* type,
  ast_t* pattern, LLVMBasicBlockRef next_block)
{
  // The pattern is a capture. Make sure we are the right type, then assign.

  if(ast_id(pattern) == TK_MATCH_CAPTURE)
  {
    // Generate the alloca
    if(gen_localdecl(c, pattern) == NULL)
      return false;
  }

  ast_t* pattern_type = deferred_reify(c->frame->reify, ast_type(pattern),
    c->opt);

  bool is_sub = is_subtype_ignore_cap(type, pattern_type, NULL, c->opt);

  ast_free_unattached(pattern_type);

  if(!is_sub)
  {
    if(LLVMTypeOf(value) != c->ptr)
      return unconvertible_tuple_doesnt_match(c, next_block);

    // Switch to dynamic capture.

    reach_type_t* t = reach_type(c->reach, type, c->opt);
    LLVMValueRef desc;

    if(t != NULL)
      desc = gentagged_fetch_desc_or_heap(c, value, t, "cap");
    else
      desc = gendesc_fetch(c, value);

    return dynamic_capture_object(c, value, desc, pattern, next_block);
  }

  return gen_assign_value(c, pattern, value, type) != NULL;
}

static bool static_match(compile_t* c, LLVMValueRef value, ast_t* type,
  ast_t* pattern, LLVMBasicBlockRef next_block)
{
  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      return true;

    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      // Capture the match expression (or element thereof).
      return static_capture(c, value, type, pattern, next_block);

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(pattern);

      if(element == pattern)
        return static_value(c, value, type, pattern, next_block);

      return static_match(c, value, type, element, next_block);
    }

    case TK_TUPLE:
    {
      // Tuples must have multiple elements, or they aren't tuples.
      pony_assert(ast_child(pattern) != NULL);
      pony_assert(ast_sibling(ast_child(pattern)) != NULL);

      // Destructure the match expression (or element thereof).
      return static_tuple(c, value, type, pattern, next_block);
    }

    default:
      // Test the match expression (or element thereof).
      return static_value(c, value, type, pattern, next_block);
  }

  return true;
}

static bool guard_match(compile_t* c, ast_t* guard,
  LLVMBasicBlockRef next_block)
{
  if(ast_id(guard) == TK_NONE)
    return true;

  LLVMValueRef value = gen_expr(c, guard);

  if(value == NULL)
    return false;

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  if(next_block == NULL)
    next_block = continue_block;

  LLVMBuildCondBr(c->builder, value, continue_block, next_block);
  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return true;
}

static bool case_body(compile_t* c, ast_t* match, bool polls_branches,
  ast_t* body, LLVMBasicBlockRef post_block, LLVMValueRef phi,
  LLVMTypeRef phi_type)
{
  LLVMValueRef body_value = gen_expr(c, body);

  // If it returns, we don't branch to the post block.
  if(body_value == GEN_NOVALUE)
    return true;

  if(is_result_needed(body, c->opt))
  {
    ast_t* body_type = deferred_reify(c->frame->reify, ast_type(body), c->opt);
    body_value = gen_assign_cast(c, phi_type, body_value, body_type);
    ast_free_unattached(body_type);

    if(body_value == NULL)
      return false;

    if(polls_branches)
      gengc_exit_poll(c, body_value, body, ast_type(match));

    LLVMBasicBlockRef block = LLVMGetInsertBlock(c->builder);
    LLVMAddIncoming(phi, &body_value, &block, 1);
  }

  codegen_scope_lifetime_end(c);
  LLVMBuildBr(c->builder, post_block);
  return true;
}

LLVMValueRef gen_match(compile_t* c, ast_t* ast)
{
  bool needed = is_result_needed(ast, c->opt);
  AST_GET_CHILDREN(ast, match_expr, cases, else_expr);
  bool polls_branches = gengc_polls_branches(c, ast);

  // We will have no type if all cases jump away.
  LLVMTypeRef phi_type = NULL;

  deferred_reification_t* reify = c->frame->reify;

  if(needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
    reach_type_t* t_phi = reach_type(c->reach, type, c->opt);
    phi_type = ((compile_type_t*)t_phi->c_type)->use_type;
    ast_free_unattached(type);
  }

  ast_t* match_type = deferred_reify(reify, ast_type(match_expr), c->opt);

  // A call whose method declares a narrower machine word or tuple result than
  // the call is matched as that narrower type, so the value isn't boxed to the
  // call's type only to be unboxed again by the patterns.
  ast_t* inner = match_expr;

  while((ast_id(inner) == TK_SEQ) && (ast_childcount(inner) == 1))
    inner = ast_child(inner);

  LLVMValueRef match_value;
  ast_t* narrow = NULL;

  if(ast_id(inner) == TK_CALL)
  {
    match_value = gen_call_narrow(c, inner, &narrow);
    gengc_pointer_result(c, inner, match_value);

    if(narrow != NULL)
    {
      ast_free_unattached(match_type);
      match_type = narrow;
    }
  } else {
    match_value = gen_expr(c, match_expr);
  }

  LLVMBasicBlockRef pattern_block = codegen_block(c, "case_pattern");
  LLVMBasicBlockRef else_block = NULL;
  LLVMBasicBlockRef post_block = NULL;
  LLVMBasicBlockRef next_block = NULL;

  // Jump to the first case.
  LLVMBuildBr(c->builder, pattern_block);

  LLVMValueRef phi = GEN_NOVALUE;

  if(!ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    // Start the post block so that a case can modify the phi node.
    post_block = codegen_block(c, "match_post");
    LLVMPositionBuilderAtEnd(c->builder, post_block);

    if(needed)
      phi = LLVMBuildPhi(c->builder, phi_type, "");
    else
      phi = GEN_NOTNEEDED;
  }

  // Create else block only if this isn't an exhaustive match
  // (a match with no else expression).
  if(ast_id(else_expr) != TK_NONE)
    else_block = codegen_block(c, "match_else");

  // Iterate over the cases.
  ast_t* the_case = ast_child(cases);

  while(the_case != NULL)
  {
    ast_t* next_case = ast_sibling(the_case);

    if(next_case != NULL)
      next_block = codegen_block(c, "case_pattern");
    else
      next_block = else_block;

    AST_GET_CHILDREN(the_case, pattern, guard, body);
    LLVMPositionBuilderAtEnd(c->builder, pattern_block);
    codegen_pushscope(c, the_case);

    ast_t* pattern_type = deferred_reify(reify, ast_type(the_case), c->opt);
    bool ok = true;

    matchtype_t match = is_matchtype_with_consumed_pattern(match_type, pattern_type, NULL, c->opt);

    ast_free_unattached(pattern_type);

    if(match != MATCHTYPE_ACCEPT)
    {
      if (next_block != NULL)
      {
        // If there's no possible match, jump directly to the next block.
        LLVMBuildBr(c->builder, next_block);
      } else {
        LLVMBuildUnreachable(c->builder);
      }
    } else {
      // Check the pattern.
      ok = static_match(c, match_value, match_type, pattern, next_block);

      // Check the guard. Omit lifetime markers for guard locals because
      // guard_match branches to next_block without ending lifetimes.
      c->frame->omit_new_local_lifetimes = true;
      ok = ok && guard_match(c, guard, next_block);
      c->frame->omit_new_local_lifetimes = false;

      // Case body.
      ok = ok && case_body(c, ast, polls_branches, body, post_block, phi,
        phi_type);

      if(next_block != NULL)
        LLVMMoveBasicBlockAfter(next_block, LLVMGetInsertBlock(c->builder));
    }

    codegen_popscope(c);

    if(!ok)
    {
      ast_free_unattached(match_type);
      return NULL;
    }

    the_case = next_case;
    pattern_block = next_block;
  }

  ast_free_unattached(match_type);

  // Else body.
  if(else_block != NULL)
  {
    LLVMMoveBasicBlockAfter(else_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, else_block);
    codegen_pushscope(c, else_expr);
    bool ok = case_body(c, ast, polls_branches, else_expr,
      post_block, phi, phi_type);
    codegen_scope_lifetime_end(c);
    codegen_popscope(c);

    if(!ok)
      return NULL;
  }

  if(post_block != NULL)
  {
    LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, post_block);
  }

  return phi;
}
