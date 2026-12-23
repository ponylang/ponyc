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
#include "../type/cap.h"
#include "../type/typealias.h"
#include "../type/lookup.h"
#include "ponyassert.h"

typedef enum
{
  WEIGHT_NONE,
  WEIGHT_LIKELY,
  WEIGHT_UNLIKELY
} match_weight_t;

typedef enum
{
  MATCH_OK,     // Fall-through block continues with pattern matched.
  MATCH_NEVER,  // Statically impossible or jumped away; block terminated.
  MATCH_ERR     // Codegen failure.
} match_result_t;

// Incremental prefix pattern built left to right when a case's full reified
// pattern type does not match `root_type`. Checking `root_type` against the
// prefix (with TK_DONTCARETYPE for not-yet-visited positions) reuses
// matchtype.c's union narrowing, viewpoint-arrow, and Any-tuple rules so
// matching prefix elements still run before a later mismatch. When the full
// case already matches, callers pass prefix == NULL to skip prefix checks.
typedef struct match_prefix_t
{
  ast_t* root_type;
  ast_t* root_prefix;
} match_prefix_t;

static bool check_type(compile_t* c, LLVMValueRef ptr, LLVMValueRef desc,
  ast_t* pattern_type, LLVMBasicBlockRef next_block, match_weight_t weight);

static match_result_t dynamic_match_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, ast_t* leaf_type,
  match_prefix_t* prefix, ast_t** slotp, LLVMBasicBlockRef next_block);

static match_result_t dynamic_match_object(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc, ast_t* pattern, ast_t* leaf_type,
  match_prefix_t* prefix, ast_t** slotp, LLVMBasicBlockRef next_block);

static match_result_t static_match(compile_t* c, LLVMValueRef value,
  ast_t* type, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block);

static match_result_t match_never(compile_t* c, LLVMBasicBlockRef next_block)
{
  if(next_block != NULL)
  {
    codegen_scope_lifetime_end(c);
    LLVMBuildBr(c->builder, next_block);
  } else {
    LLVMBuildUnreachable(c->builder);
  }

  return MATCH_NEVER;
}

static ast_t* unwrap_pattern(ast_t* pattern)
{
  while(true)
  {
    if(ast_id(pattern) == TK_SEQ)
    {
      ast_t* inner = pattern_unwrap_seq(pattern);

      if(inner == pattern)
        return pattern;

      pattern = inner;
    } else if((ast_id(pattern) == TK_TUPLE) &&
      (ast_child(pattern) != NULL) &&
      (ast_sibling(ast_child(pattern)) == NULL)) {
      pattern = ast_child(pattern);
    } else {
      return pattern;
    }
  }
}

static void prefix_set_tuple_slot(ast_t** slotp, ast_t* from, size_t size)
{
  ast_t* tup = ast_from(from, TK_TUPLETYPE);

  for(size_t i = 0; i < size; i++)
    ast_append(tup, ast_from(from, TK_DONTCARETYPE));

  ast_replace(slotp, tup);
}

static bool prefix_type_accepts(compile_t* c, ast_t* operand,
  ast_t* prefix_pattern)
{
  if(ast_id(prefix_pattern) == TK_DONTCARETYPE)
    return true;

  return is_matchtype_with_consumed_pattern(operand, prefix_pattern, NULL,
    c->opt) == MATCHTYPE_ACCEPT;
}

static bool prefix_check_tuple(compile_t* c, match_prefix_t* prefix,
  ast_t** slotp, ast_t* pattern, size_t size)
{
  if(prefix == NULL)
    return true;

  prefix_set_tuple_slot(slotp, pattern, size);
  return prefix_type_accepts(c, prefix->root_type, prefix->root_prefix);
}

static bool prefix_check_leaf(compile_t* c, match_prefix_t* prefix,
  ast_t** slotp, ast_t* leaf_type)
{
  if(prefix == NULL)
    return true;

  ast_replace(slotp, ast_dup(leaf_type));
  return prefix_type_accepts(c, prefix->root_type, prefix->root_prefix);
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

static match_weight_t case_weight(compile_t* c, ast_t* ast)
{
  ast_t* the_case = ast_nearest(ast, TK_CASE);

  if(ast_has_annotation(the_case, "likely", c->opt->strtab))
    return WEIGHT_LIKELY;

  if(ast_has_annotation(the_case, "unlikely", c->opt->strtab))
    return WEIGHT_UNLIKELY;

  return WEIGHT_NONE;
}

static ast_t* eq_param_type(compile_t* c, ast_t* pattern)
{
  ast_t* pattern_type = deferred_reify(c->frame->reify, ast_type(pattern),
    c->opt);

  if(has_isect(pattern_type))
  {
    // gen_pattern_eq can call a method that takes more types than the eq method
    // that the type checker used. A runtime type test ignores capabilities, and
    // the type checker compared the operand's capabilities only with the
    // parameter of the method that it used. So test for that parameter's type.
    ast_free_unattached(pattern_type);
    return reach_pattern_eq_type(c->frame->reify, pattern, c->opt);
  }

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
  LLVMBasicBlockRef next_block, match_weight_t weight)
{
  LLVMValueRef field_count = gendesc_fieldcount(c, desc);
  LLVMValueRef count = LLVMConstInt(c->i32, size, false);
  LLVMValueRef test = LLVMBuildICmp(c->builder, LLVMIntEQ, count, field_count,
    "");

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  if(next_block == NULL)
    next_block = continue_block;

  LLVMValueRef br = LLVMBuildCondBr(c->builder, test, continue_block,
    next_block);

  make_branchweights(c, br, weight);

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
}

static bool check_tuple(compile_t* c, LLVMValueRef ptr, LLVMValueRef desc,
  ast_t* pattern_type, LLVMBasicBlockRef next_block, match_weight_t weight)
{
  // First check cardinality.
  size_t size = ast_childcount(pattern_type);
  check_cardinality(c, desc, size, next_block, weight);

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

static match_result_t check_value(compile_t* c, ast_t* pattern,
  ast_t* param_type, ast_t* value_type, LLVMValueRef value,
  LLVMBasicBlockRef next_block)
{
  reach_type_t* t = reach_type(c->reach, param_type, c->opt);
  LLVMValueRef r_value = gen_assign_cast(c,
    ((compile_type_t*)t->c_type)->use_type, value, value_type);

  if(r_value == NULL)
    return MATCH_ERR;

  LLVMValueRef result = gen_pattern_eq(c, pattern, r_value, param_type,
    next_block != NULL);

  if(result == NULL)
    return MATCH_ERR;

  if(result == GEN_NOVALUE)
    return MATCH_NEVER;

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  if(next_block == NULL)
    next_block = continue_block;

  LLVMValueRef br = LLVMBuildCondBr(c->builder, result, continue_block,
    next_block);

  make_branchweights(c, br, case_weight(c, pattern));

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return MATCH_OK;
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

static match_result_t dynamic_tuple_element(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block, int elem)
{
  ast_t* leaf_type = NULL;

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      // Ignore the element.
      return MATCH_OK;

    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      leaf_type = deferred_reify(c->frame->reify, ast_type(pattern), c->opt);

      if(!prefix_check_leaf(c, prefix, slotp, leaf_type))
      {
        ast_free_unattached(leaf_type);
        return match_never(c, next_block);
      }

      if((ast_id(pattern) == TK_MATCH_CAPTURE) &&
        (gen_localdecl(c, pattern) == NULL))
      {
        ast_free_unattached(leaf_type);
        return MATCH_ERR;
      }

      break;

    case TK_TUPLE:
      if(!prefix_check_tuple(c, prefix, slotp, pattern,
        ast_childcount(pattern)))
        return match_never(c, next_block);
      break;

    default:
      leaf_type = eq_param_type(c, pattern);

      if(!prefix_check_leaf(c, prefix, slotp, leaf_type))
      {
        ast_free_unattached(leaf_type);
        return match_never(c, next_block);
      }
      break;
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

  // Both branches emit the same element pattern as sibling paths, so isolate
  // local lifetimes, early_termination, and nested prefix-slot mutations.
  codegen_local_lifetime_state_t lifetime_state;
  codegen_local_lifetime_save(c, &lifetime_state);
  bool saved_early_term = c->frame->early_termination;

  // Load the object, load its descriptor, and continue from there.
  LLVMPositionBuilderAtEnd(c->builder, null_block);
  LLVMValueRef object_ptr = field_ptr;
  LLVMValueRef object = LLVMBuildLoad2(c->builder, c->ptr, object_ptr, "");

  LLVMValueRef object_desc = gentagged_fetch_desc_or_heap_all(c, object,
    "dte");

  match_result_t null_res = dynamic_match_object(c, object, object_desc,
    pattern, leaf_type, prefix, slotp, next_block);

  if(null_res == MATCH_ERR)
  {
    ast_free_unattached(leaf_type);
    codegen_local_lifetime_free(&lifetime_state);
    return MATCH_ERR;
  }

  if(null_res == MATCH_OK)
    LLVMBuildBr(c->builder, continue_block);

  // Continue with the pointer and descriptor.
  codegen_local_lifetime_restore(c, &lifetime_state);
  codegen_local_lifetime_free(&lifetime_state);
  c->frame->early_termination = saved_early_term;

  // Reset nested tuple slots mutated while compiling the null branch.
  if((prefix != NULL) && (ast_id(pattern) == TK_TUPLE))
    prefix_set_tuple_slot(slotp, pattern, ast_childcount(pattern));

  LLVMMoveBasicBlockAfter(nonnull_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, nonnull_block);

  match_result_t nonnull_res = dynamic_match_ptr(c, field_ptr, field_desc,
    pattern, leaf_type, prefix, slotp, next_block);
  ast_free_unattached(leaf_type);

  if(nonnull_res == MATCH_ERR)
    return MATCH_ERR;

  pony_assert(null_res == nonnull_res);

  if(nonnull_res == MATCH_NEVER)
  {
    LLVMDeleteBasicBlock(continue_block);
    return MATCH_NEVER;
  }

  LLVMBuildBr(c->builder, continue_block);

  // Merge the two branches.
  LLVMMoveBasicBlockAfter(continue_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return MATCH_OK;
}

static match_result_t dynamic_tuple_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block)
{
  // First check cardinality.
  size_t size = ast_childcount(pattern);
  pony_assert((prefix == NULL) || (ast_id(*slotp) == TK_TUPLETYPE));
  check_cardinality(c, desc, size, next_block, case_weight(c, pattern));

  // If we get here, the match expression has the right cardinality.
  ast_t* pattern_child = ast_child(pattern);

  for(int i = 0; pattern_child != NULL; i++)
  {
    ast_t* pattern_expr = unwrap_pattern(pattern_child);
    ast_t* elem_slot = (prefix != NULL) ? ast_childidx(*slotp, i) : NULL;
    match_result_t res = dynamic_tuple_element(c, ptr, desc, pattern_expr,
      prefix, (prefix != NULL) ? &elem_slot : NULL, next_block, i);

    if(res != MATCH_OK)
      return res;

    pattern_child = ast_sibling(pattern_child);
  }

  return MATCH_OK;
}

static LLVMValueRef load_tuple_field_value(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern_type);

// Returns the value to pass to gen_assign_cast with type, which object matches:
// the loaded tuple if type is a tuple, and object otherwise. ptr points to the
// object's fields.
static LLVMValueRef load_object_value(compile_t* c, LLVMValueRef object,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if((t != NULL) && (t->underlying == TK_TUPLETYPE))
    return load_tuple_field_value(c, ptr, desc, type);

  return object;
}

// Load a tuple that matches t from ptr, with the layout that desc describes.
static LLVMValueRef load_tuple_elements(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, reach_type_t* t)
{
  LLVMTypeRef tuple_type = ((compile_type_t*)t->c_type)->use_type;
  LLVMValueRef result = LLVMGetUndef(tuple_type);

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    ast_t* type = t->fields[i].ast;
    LLVMTypeRef elem_type = LLVMStructGetTypeAtIndex(tuple_type, i);
    LLVMValueRef field_info = gendesc_fieldinfo(c, desc, i);
    LLVMValueRef field_ptr = gendesc_fieldptr(c, ptr, field_info);
    LLVMValueRef field_desc = gendesc_fielddesc(c, field_info);

    // A field without a descriptor is a pointer to an object.
    LLVMBasicBlockRef null_block = codegen_block(c, "load_null_desc");
    LLVMBasicBlockRef nonnull_block = codegen_block(c, "load_nonnull_desc");
    LLVMBasicBlockRef continue_block = codegen_block(c, "load_merge");
    LLVMValueRef test = LLVMBuildIsNull(c->builder, field_desc, "");
    LLVMBuildCondBr(c->builder, test, null_block, nonnull_block);

    LLVMPositionBuilderAtEnd(c->builder, null_block);
    LLVMValueRef value = LLVMBuildLoad2(c->builder, c->ptr, field_ptr, "");

    if(t->fields[i].type->underlying == TK_TUPLETYPE)
    {
      LLVMValueRef object_desc = gendesc_fetch(c, value);
      value = load_tuple_field_value(c,
        gendesc_ptr_to_fields(c, value, object_desc), object_desc, type);
    }

    LLVMValueRef values[2];
    LLVMBasicBlockRef blocks[2];
    values[0] = gen_assign_cast(c, elem_type, value, type);
    blocks[0] = LLVMGetInsertBlock(c->builder);
    LLVMBuildBr(c->builder, continue_block);

    LLVMMoveBasicBlockAfter(nonnull_block, blocks[0]);
    LLVMPositionBuilderAtEnd(c->builder, nonnull_block);
    value = load_tuple_field_value(c, field_ptr, field_desc, type);
    values[1] = gen_assign_cast(c, elem_type, value, type);
    blocks[1] = LLVMGetInsertBlock(c->builder);
    LLVMBuildBr(c->builder, continue_block);

    LLVMMoveBasicBlockAfter(continue_block, blocks[1]);
    LLVMPositionBuilderAtEnd(c->builder, continue_block);
    LLVMValueRef phi = LLVMBuildPhi(c->builder, elem_type, "");
    LLVMAddIncoming(phi, values, blocks, 2);
    result = LLVMBuildInsertValue(c->builder, result, phi, i, "");
  }

  return result;
}

// Load a tuple that matches t from ptr. Its layout is the one that desc
// describes, and not always t's: a (U8, U8) matches (Any val, U8), and an
// (Any val, U8) can match (U8, U8).
static LLVMValueRef load_tuple(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, reach_type_t* t)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  LLVMBasicBlockRef same_block = codegen_block(c, "tuple_same_layout");
  LLVMBasicBlockRef other_block = codegen_block(c, "tuple_other_layout");
  LLVMBasicBlockRef merge_block = codegen_block(c, "tuple_merge");
  LLVMValueRef same = LLVMBuildICmp(c->builder, LLVMIntEQ, desc,
    codegen_resolve_global(c, c_t->desc), "");
  LLVMBuildCondBr(c->builder, same, same_block, other_block);

  LLVMValueRef values[2];
  LLVMBasicBlockRef blocks[2];

  LLVMPositionBuilderAtEnd(c->builder, same_block);
  values[0] = LLVMBuildLoad2(c->builder, c_t->use_type, ptr, "");
  LLVMBuildBr(c->builder, merge_block);
  blocks[0] = same_block;

  LLVMMoveBasicBlockAfter(other_block, same_block);
  LLVMPositionBuilderAtEnd(c->builder, other_block);
  values[1] = load_tuple_elements(c, ptr, desc, t);
  LLVMBuildBr(c->builder, merge_block);
  blocks[1] = LLVMGetInsertBlock(c->builder);

  LLVMMoveBasicBlockAfter(merge_block, blocks[1]);
  LLVMPositionBuilderAtEnd(c->builder, merge_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c_t->use_type, "");
  LLVMAddIncoming(phi, values, blocks, 2);
  return phi;
}

// Whether a type that is a pointer has a reached subtype whose values are stored
// in a tuple as they are: a number or a tuple.
static bool has_unboxed_subtype(reach_type_t* t)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    LLVMTypeRef use_type = ((compile_type_t*)sub->c_type)->use_type;

    if(LLVMGetTypeKind(use_type) != LLVMPointerTypeKind)
      return true;
  }

  return false;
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
// When pattern_type is a union, an intersection, an interface or a trait, its
// use_type is a pointer, and the actual field data may still be a raw unboxed
// primitive (e.g. a U8 matched against (U8 | U16)). In that case we must box
// the raw value into a heap object so the caller sees a uniform pointer
// representation.
static LLVMValueRef load_tuple_field_value(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern_type)
{
  reach_type_t* t = reach_type(c->reach, pattern_type, c->opt);

  if(t->underlying == TK_TUPLETYPE)
    return load_tuple(c, ptr, desc, t);

  LLVMTypeRef use_type = ((compile_type_t*)t->c_type)->use_type;

  if(LLVMGetTypeKind(use_type) != LLVMPointerTypeKind)
    return LLVMBuildLoad2(c->builder, use_type, ptr, "");

  // The code to box a value would make the \noalloc\ check reject the method.
  if(!has_unboxed_subtype(t))
    return LLVMBuildLoad2(c->builder, c->ptr, ptr, "");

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

static match_result_t dynamic_value_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, ast_t* param_type,
  LLVMBasicBlockRef next_block)
{
  // Check the runtime type. We pass a pointer to the fields because we may
  // still need to match a tuple type inside a type expression.
  if(!check_type(c, ptr, desc, param_type, next_block,
    case_weight(c, pattern)))
    return MATCH_ERR;

  LLVMValueRef value = load_tuple_field_value(c, ptr, desc, param_type);

  return check_value(c, pattern, param_type, param_type, value, next_block);
}

static match_result_t dynamic_capture_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, ast_t* pattern_type,
  LLVMBasicBlockRef next_block)
{
  // Check the runtime type. We pass a pointer to the fields because we may
  // still need to match a tuple type inside a type expression.
  if(!check_type(c, ptr, desc, pattern_type, next_block,
    case_weight(c, pattern)))
    return MATCH_ERR;

  if(ast_id(pattern) == TK_MATCH_DONTCARE)
    return MATCH_OK;

  LLVMValueRef value = load_tuple_field_value(c, ptr, desc, pattern_type);
  LLVMValueRef r = gen_assign_value(c, pattern, value, pattern_type);
  return (r != NULL) ? MATCH_OK : MATCH_ERR;
}

static match_result_t dynamic_match_ptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, ast_t* leaf_type,
  match_prefix_t* prefix, ast_t** slotp, LLVMBasicBlockRef next_block)
{
  pony_assert(pattern == unwrap_pattern(pattern));
  pony_assert((ast_id(pattern) != TK_NONE) &&
    (ast_id(pattern) != TK_DONTCAREREF));

  switch(ast_id(pattern))
  {
    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      // Capture the match expression (or element thereof).
      return dynamic_capture_ptr(c, ptr, desc, pattern, leaf_type, next_block);

    case TK_TUPLE:
      // Destructure the match expression (or element thereof).
      return dynamic_tuple_ptr(c, ptr, desc, pattern, prefix, slotp,
        next_block);

    default:
      // Test the match expression (or element thereof).
      return dynamic_value_ptr(c, ptr, desc, pattern, leaf_type, next_block);
  }
}

static match_result_t dynamic_value_object(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc, ast_t* pattern, ast_t* param_type,
  LLVMBasicBlockRef next_block)
{
  LLVMValueRef ptr = safe_ptr_to_fields(c, object, desc);

  // Check the runtime type. We pass a pointer to the fields because we may
  // still need to match a tuple type inside a type expression.
  if(!check_type(c, ptr, desc, param_type, next_block,
    case_weight(c, pattern)))
    return MATCH_ERR;

  LLVMValueRef value = load_object_value(c, object, ptr, desc, param_type);
  return check_value(c, pattern, param_type, param_type, value, next_block);
}

static match_result_t dynamic_capture_object(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc, ast_t* pattern, ast_t* pattern_type,
  LLVMBasicBlockRef next_block)
{
  LLVMValueRef ptr = safe_ptr_to_fields(c, object, desc);

  // Check the runtime type. We pass a pointer to the fields because we may
  // still need to match a tuple type inside a type expression.
  if(!check_type(c, ptr, desc, pattern_type, next_block,
    case_weight(c, pattern)))
    return MATCH_ERR;

  if(ast_id(pattern) == TK_MATCH_DONTCARE)
    return MATCH_OK;

  // As long as the type is correct, we can assign it. We pass the type of the
  // pattern as the type of the value, and gen_assign_value() unboxes a number.
  LLVMValueRef value = load_object_value(c, object, ptr, desc, pattern_type);
  LLVMValueRef r = gen_assign_value(c, pattern, value, pattern_type);
  return (r != NULL) ? MATCH_OK : MATCH_ERR;
}

static match_result_t dynamic_match_object(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc, ast_t* pattern, ast_t* leaf_type,
  match_prefix_t* prefix, ast_t** slotp, LLVMBasicBlockRef next_block)
{
  pony_assert(pattern == unwrap_pattern(pattern));
  pony_assert((ast_id(pattern) != TK_NONE) &&
    (ast_id(pattern) != TK_DONTCAREREF));

  switch(ast_id(pattern))
  {
    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      // Capture the match expression (or element thereof).
      return dynamic_capture_object(c, object, desc, pattern, leaf_type,
        next_block);

    case TK_TUPLE:
    {
      LLVMValueRef ptr = safe_ptr_to_fields(c, object, desc);

      // Destructure the match expression (or element thereof).
      return dynamic_tuple_ptr(c, ptr, desc, pattern, prefix, slotp,
        next_block);
    }

    default:
      // Test the match expression (or element thereof).
      return dynamic_value_object(c, object, desc, pattern, leaf_type,
        next_block);
  }
}

static match_result_t static_tuple_from_tuple(compile_t* c, LLVMValueRef value,
  ast_t* type, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block)
{
  // The full-case or prefix check has already confirmed matching cardinality.
  pony_assert(LLVMGetTypeKind(LLVMTypeOf(value)) == LLVMStructTypeKind);
  pony_assert((prefix == NULL) || (ast_id(*slotp) == TK_TUPLETYPE));
  pony_assert(ast_childcount(type) == ast_childcount(pattern));

  // We have a static type.
  ast_t* type_child = ast_child(type);
  ast_t* pattern_child = ast_child(pattern);

  // Destructure the tuple and continue pattern matching on each element.
  for(int i = 0; pattern_child != NULL; i++)
  {
    LLVMValueRef elem = LLVMBuildExtractValue(c->builder, value, i, "");
    ast_t* elem_slot = (prefix != NULL) ? ast_childidx(*slotp, i) : NULL;

    match_result_t res = static_match(c, elem, type_child, pattern_child,
      prefix, (prefix != NULL) ? &elem_slot : NULL, next_block);

    if(res != MATCH_OK)
      return res;

    type_child = ast_sibling(type_child);
    pattern_child = ast_sibling(pattern_child);
  }

  pony_assert(type_child == NULL);
  return MATCH_OK;
}

static match_result_t static_tuple(compile_t* c, LLVMValueRef value,
  ast_t* type, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block)
{
  if(!prefix_check_tuple(c, prefix, slotp, pattern, ast_childcount(pattern)))
    return match_never(c, next_block);

  // Peel type aliases and viewpoint arrows only to choose LLVM struct vs
  // boxed-pointer representation; prefix->root_type stays unmodified.
  ast_t* repr_type = type;
  ast_t* unfolded = NULL;

  while(true)
  {
    if(ast_id(repr_type) == TK_ARROW)
    {
      repr_type = ast_childidx(repr_type, 1);
    } else if(ast_id(repr_type) == TK_TYPEALIASREF) {
      ast_t* next = typealias_unfold(repr_type);
      pony_assert(next != NULL);
      ast_free_unattached(unfolded);
      unfolded = next;
      repr_type = unfolded;
    } else {
      break;
    }
  }

  match_result_t res;

  switch(ast_id(repr_type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_NOMINAL:
    {
      pony_assert((ast_id(repr_type) != TK_NOMINAL) ||
        is_top_type(repr_type, true, c->opt));

      reach_type_t* t = reach_type(c->reach, repr_type, c->opt);
      LLVMValueRef desc;

      if(t != NULL)
        desc = gentagged_fetch_desc_or_heap(c, value, t, "tup");
      else
        desc = gendesc_fetch(c, value);

      LLVMValueRef ptr = safe_ptr_to_fields(c, value, desc);
      res = dynamic_tuple_ptr(c, ptr, desc, pattern, prefix, slotp,
        next_block);
      break;
    }

    case TK_TUPLETYPE:
      res = static_tuple_from_tuple(c, value, repr_type, pattern, prefix,
        slotp, next_block);
      break;

    default:
      res = match_never(c, next_block);
      break;
  }

  ast_free_unattached(unfolded);
  return res;
}

static match_result_t static_value(compile_t* c, LLVMValueRef value,
  ast_t* type, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block)
{
  // Get the type of the right-hand side of the pattern's eq() function.
  ast_t* param_type = eq_param_type(c, pattern);

  if(!prefix_check_leaf(c, prefix, slotp, param_type))
  {
    ast_free_unattached(param_type);
    return match_never(c, next_block);
  }

  if(!is_subtype_ignore_cap(type, param_type, NULL, c->opt))
  {
    // An unboxed tuple that matches `param_type` elementwise without being a
    // subtype of it requires an unsupported layout conversion
    // (ponylang/ponyc#7775). check_capture_tuple_layout rejects this except
    // when a type argument or narrowed call result supplies the tuple type;
    // there the pattern doesn't match.
    if(LLVMTypeOf(value) != c->ptr)
    {
      ast_free_unattached(param_type);
      return match_never(c, next_block);
    }

    // Switch to dynamic value checking.
    reach_type_t* t = reach_type(c->reach, type, c->opt);
    LLVMValueRef desc;

    // A struct has no descriptor to read, and no other type is its subtype.
    if((t != NULL) && (t->underlying == TK_STRUCT))
    {
      ast_free_unattached(param_type);
      return match_never(c, next_block);
    }

    if(t != NULL)
      desc = gentagged_fetch_desc_or_heap(c, value, t, "val");
    else
      desc = gendesc_fetch(c, value);

    match_result_t res = dynamic_value_object(c, value, desc, pattern,
      param_type, next_block);
    ast_free_unattached(param_type);
    return res;
  }

  match_result_t res = check_value(c, pattern, param_type, type, value,
    next_block);
  ast_free_unattached(param_type);
  return res;
}

static match_result_t static_capture(compile_t* c, LLVMValueRef value,
  ast_t* type, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block)
{
  // The pattern is a capture. Make sure we are the right type, then assign.
  ast_t* pattern_type = deferred_reify(c->frame->reify, ast_type(pattern),
    c->opt);

  if(!prefix_check_leaf(c, prefix, slotp, pattern_type))
  {
    ast_free_unattached(pattern_type);
    return match_never(c, next_block);
  }

  bool is_sub = is_subtype_ignore_cap(type, pattern_type, NULL, c->opt);
  reach_type_t* t = is_sub ? NULL : reach_type(c->reach, type, c->opt);

  // See static_value above: an unboxed tuple requiring layout conversion
  // (ponylang/ponyc#7775) doesn't match here, and neither does a struct of
  // another type.
  if(!is_sub && ((LLVMTypeOf(value) != c->ptr) ||
    ((t != NULL) && (t->underlying == TK_STRUCT))))
  {
    ast_free_unattached(pattern_type);
    return match_never(c, next_block);
  }

  if(ast_id(pattern) == TK_MATCH_CAPTURE)
  {
    // Generate the alloca.
    if(gen_localdecl(c, pattern) == NULL)
    {
      ast_free_unattached(pattern_type);
      return MATCH_ERR;
    }
  }

  if(!is_sub)
  {
    // Switch to dynamic capture.
    LLVMValueRef desc;

    if(t != NULL)
      desc = gentagged_fetch_desc_or_heap(c, value, t, "cap");
    else
      desc = gendesc_fetch(c, value);

    match_result_t res = dynamic_capture_object(c, value, desc, pattern,
      pattern_type, next_block);
    ast_free_unattached(pattern_type);
    return res;
  }

  ast_free_unattached(pattern_type);
  return (gen_assign_value(c, pattern, value, type) != NULL) ?
    MATCH_OK : MATCH_ERR;
}

static match_result_t static_match(compile_t* c, LLVMValueRef value,
  ast_t* type, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block)
{
  pattern = unwrap_pattern(pattern);

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
      return MATCH_OK;

    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
      // Capture the match expression (or element thereof).
      return static_capture(c, value, type, pattern, prefix, slotp,
        next_block);

    case TK_TUPLE:
      // Destructure the match expression (or element thereof).
      return static_tuple(c, value, type, pattern, prefix, slotp, next_block);

    default:
      // Test the match expression (or element thereof).
      return static_value(c, value, type, pattern, prefix, slotp, next_block);
  }
}

static match_result_t guard_match(compile_t* c, ast_t* guard,
  LLVMBasicBlockRef next_block)
{
  if(ast_id(guard) == TK_NONE)
    return MATCH_OK;

  LLVMValueRef value = gen_expr(c, guard);

  if(value == NULL)
    return MATCH_ERR;

  if(value == GEN_NOVALUE)
    return MATCH_NEVER;

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  if(next_block == NULL)
    next_block = continue_block;

  LLVMValueRef br = LLVMBuildCondBr(c->builder, value, continue_block,
    next_block);

  make_branchweights(c, br, case_weight(c, guard));

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return MATCH_OK;
}

static bool case_body(compile_t* c, ast_t* match, bool polls_branches,
  ast_t* body, LLVMBasicBlockRef post_block, LLVMValueRef phi,
  LLVMTypeRef phi_type)
{
  LLVMValueRef body_value = gen_expr(c, body);

  // If it returns, we don't branch to the post block.
  if(body_value == GEN_NOVALUE)
    return true;

  bool needed = is_result_needed(body, c->opt);
  if(needed)
  {
    ast_t* body_type = deferred_reify(c->frame->reify, ast_type(body), c->opt);
    body_value = gen_assign_cast(c, phi_type, body_value, body_type);
    ast_free_unattached(body_type);

    if(body_value == NULL)
      return false;
  }

  if(polls_branches)
    gengc_exit_poll(c, body_value, body, ast_type(match));

  if(needed)
  {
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

  if((match_value == NULL) || (match_value == GEN_NOVALUE))
  {
    ast_free_unattached(match_type);
    return match_value;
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

    bool ok = true;
    ast_t* full_pattern_type = deferred_reify(reify, ast_type(the_case),
      c->opt);
    matchtype_t full_match = is_matchtype_with_consumed_pattern(match_type,
      full_pattern_type, NULL, c->opt);
    ast_free_unattached(full_pattern_type);

    match_prefix_t prefix;
    match_prefix_t* prefixp = NULL;
    ast_t** slotp = NULL;

    if(full_match != MATCHTYPE_ACCEPT)
    {
      prefix.root_type = match_type;
      prefix.root_prefix = ast_from(pattern, TK_DONTCARETYPE);
      prefixp = &prefix;
      slotp = &prefix.root_prefix;
    }

    // Check the pattern incrementally left to right.
    match_result_t res = static_match(c, match_value, match_type, pattern,
      prefixp, slotp, next_block);

    if(prefixp != NULL)
      ast_free_unattached(prefix.root_prefix);

    switch(res)
    {
      case MATCH_OK:
      {
        // Check the guard. Omit lifetime markers for guard locals because
        // guard_match branches to next_block without ending lifetimes.
        c->frame->omit_new_local_lifetimes = true;
        match_result_t guard_res = guard_match(c, guard, next_block);
        c->frame->omit_new_local_lifetimes = false;

        // Case body.
        if(guard_res == MATCH_OK)
          ok = case_body(c, ast, polls_branches, body, post_block, phi,
            phi_type);
        else if(guard_res == MATCH_ERR)
          ok = false;
        break;
      }

      case MATCH_NEVER:
        // Pattern already terminated the block; skip guard and case body.
        break;

      case MATCH_ERR:
        ok = false;
        break;
    }

    if(ok && (next_block != NULL))
      LLVMMoveBasicBlockAfter(next_block, LLVMGetInsertBlock(c->builder));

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
    if(LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(c->builder)) == NULL)
      codegen_scope_lifetime_end(c);
    codegen_popscope(c);

    if(!ok)
      return NULL;
  }

  if(post_block != NULL)
  {
    if(LLVMGetFirstUse(LLVMBasicBlockAsValue(post_block)) == NULL)
    {
      if(needed)
      {
        pony_assert(LLVMCountIncoming(phi) == 0);
        LLVMInstructionEraseFromParent(phi);
      }

      LLVMDeleteBasicBlock(post_block);
      return GEN_NOVALUE;
    }

    LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, post_block);
  }

  return phi;
}
