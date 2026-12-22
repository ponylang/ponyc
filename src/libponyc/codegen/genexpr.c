#include "genexpr.h"
#include "genbox.h"
#include "gencall.h"
#include "gencontrol.h"
#include "gendesc.h"
#include "genident.h"
#include "gengc.h"
#include "genmatch.h"
#include "genname.h"
#include "genoperator.h"
#include "genreference.h"
#include "gentype.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

LLVMValueRef gen_expr(compile_t* c, ast_t* ast)
{
  LLVMValueRef ret;
  bool has_scope = ast_has_scope(ast);

  if(has_scope)
    codegen_pushscope(c, ast);

  switch(ast_id(ast))
  {
    case TK_SEQ:
      ret = gen_seq(c, ast);
      break;

    case TK_FVARREF:
    case TK_FLETREF:
      ret = gen_fieldload(c, ast);
      break;

    case TK_TUPLEELEMREF:
    {
      ret = gen_tupleelemptr(c, ast);
      break;
    }

    case TK_EMBEDREF:
      ret = gen_fieldembed(c, ast);
      break;

    case TK_PARAMREF:
      ret = gen_param(c, ast);
      break;

    case TK_VAR:
    case TK_LET:
    case TK_MATCH_CAPTURE:
      ret = gen_localdecl(c, ast);
      break;

    case TK_VARREF:
    case TK_LETREF:
      ret = gen_localload(c, ast);
      break;

    case TK_TYPEREF:
    case TK_DONTCARE:
    case TK_DONTCAREREF:
    case TK_MATCH_DONTCARE:
      ret = GEN_NOTNEEDED;
      break;

    case TK_IF:
      ret = gen_if(c, ast);
      break;

    case TK_IFTYPE_SET:
      ret = gen_iftype(c, ast);
      break;

    case TK_WHILE:
      ret = gen_while(c, ast);
      break;

    case TK_REPEAT:
      ret = gen_repeat(c, ast);
      break;

    case TK_DISPOSING_BLOCK:
      ret = gen_disposing_block(c, ast);
      break;

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      ret = gen_try(c, ast);
      break;

    case TK_MATCH:
      ret = gen_match(c, ast);
      break;

    case TK_CALL:
      ret = gen_call(c, ast);
      gengc_pointer_result(c, ast, ret);
      break;

    case TK_CONSUME:
    {
      ast_t* ref = ast_childidx(ast, 1);
      ret = gen_expr(c, ref);
      switch(ast_id(ref))
      {
        case TK_LETREF:
        case TK_VARREF:
        {
          const char* name = ast_name(ast_child(ref));
          codegen_local_lifetime_end(c, name, (ast_t*)ast_data(ref));
          break;
        }
        case TK_FVARREF:
        case TK_THIS:
        case TK_PARAMREF:
          break;
        default:
          pony_assert(0);
          break;
      }

      ret = gen_expr_cast(c, ast, ret, ast_type(ref));
      break;
    }

    case TK_RECOVER:
      ret = gen_recover(c, ast);
      break;

    case TK_BREAK:
      ret = gen_break(c, ast);
      break;

    case TK_CONTINUE:
      ret = gen_continue(c, ast);
      break;

    case TK_RETURN:
      ret = gen_return(c, ast);
      break;

    case TK_ERROR:
      ret = gen_error(c, ast);
      break;

    case TK_IS:
      ret = gen_is(c, ast);
      break;

    case TK_ISNT:
      ret = gen_isnt(c, ast);
      break;

    case TK_ASSIGN:
      ret = gen_assign(c, ast);
      break;

    case TK_THIS:
      ret = gen_this(c, ast);
      break;

    case TK_TRUE:
      ret = LLVMConstInt(c->i1, 1, false);
      break;

    case TK_FALSE:
      ret = LLVMConstInt(c->i1, 0, false);
      break;

    case TK_INT:
      ret = gen_int(c, ast);
      break;

    case TK_FLOAT:
      ret = gen_float(c, ast);
      break;

    case TK_STRING:
      ret = gen_string(c, ast);
      break;

    case TK_TUPLE:
      ret = gen_tuple(c, ast);
      break;

    case TK_FFICALL:
      ret = gen_ffi(c, ast);
      gengc_pointer_result(c, ast, ret);
      break;

    case TK_ADDRESS:
      if(!gengc_borrowed_address(c, ast))
        gencall_runtime(c, "ponyint_gc_native_alias", NULL, 0, "");
      ret = gen_addressof(c, ast);
      break;

    case TK_DIGESTOF:
      ret = gen_digestof(c, ast);
      break;

    case TK_COMPILE_INTRINSIC:
      ast_error(c->opt->check.errors, ast, "unimplemented compile intrinsic");
      return NULL;

    case TK_COMPILE_ERROR:
    {
      ast_t* reason_seq = ast_child(ast);
      ast_t* reason = ast_child(reason_seq);
      ast_error(c->opt->check.errors, ast, "compile error: %s",
        ast_name(reason));
      return NULL;
    }

    default:
      ast_error(c->opt->check.errors, ast, "not implemented (codegen unknown)");
      return NULL;
  }

  if(has_scope)
  {
    LLVMBasicBlockRef current_bb = LLVMGetInsertBlock(c->builder);
    LLVMValueRef terminator = LLVMGetBasicBlockTerminator(current_bb);
    if(terminator == NULL)
      codegen_scope_lifetime_end(c);
    codegen_popscope(c);
  }

  return ret;
}

static LLVMValueRef assign_to_tuple(compile_t* c, LLVMTypeRef l_type,
  LLVMValueRef r_value, ast_t* type)
{
  // Cast each component.
  pony_assert(ast_id(type) == TK_TUPLETYPE);

  int count = LLVMCountStructElementTypes(l_type);
  size_t buf_size = count * sizeof(LLVMTypeRef);
  LLVMTypeRef* elements = (LLVMTypeRef*)ponyint_pool_alloc_size(buf_size);
  LLVMGetStructElementTypes(l_type, elements);

  LLVMValueRef result = LLVMGetUndef(l_type);

  ast_t* type_child = ast_child(type);
  int i = 0;

  while(type_child != NULL)
  {
    LLVMValueRef r_child = LLVMBuildExtractValue(c->builder, r_value, i, "");
    LLVMValueRef cast_value = gen_assign_cast(c, elements[i], r_child,
      type_child);

    if(cast_value == NULL)
    {
      ponyint_pool_free_size(buf_size, elements);
      return NULL;
    }

    result = LLVMBuildInsertValue(c->builder, result, cast_value, i, "");
    type_child = ast_sibling(type_child);
    i++;
  }

  ponyint_pool_free_size(buf_size, elements);
  return result;
}

typedef struct tuple_switch_t
{
  LLVMTypeRef l_type;
  LLVMValueRef r_value;
  LLVMValueRef type_switch;
  LLVMValueRef phi;
  LLVMBasicBlockRef unreachable_block;
  LLVMBasicBlockRef post_block;
} tuple_switch_t;

// Start a switch over the type of the boxed tuple r_value. Each case casts it
// to l_type.
static tuple_switch_t tuple_switch_start(compile_t* c, LLVMTypeRef l_type,
  LLVMValueRef r_value)
{
  LLVMValueRef r_desc = gendesc_fetch(c, r_value);
  LLVMValueRef r_typeid = gendesc_typeid(c, r_desc);

  tuple_switch_t s;
  s.l_type = l_type;
  s.r_value = r_value;
  s.unreachable_block = codegen_block(c, "unreachable");
  s.post_block = codegen_block(c, "assign_union_tuple_post");
  s.type_switch = LLVMBuildSwitch(c->builder, r_typeid, s.unreachable_block, 0);

  LLVMPositionBuilderAtEnd(c->builder, s.post_block);
  s.phi = LLVMBuildPhi(c->builder, l_type, "");
  return s;
}

static void tuple_switch_case(compile_t* c, tuple_switch_t* s,
  reach_type_t* sub)
{
  pony_assert(sub->underlying == TK_TUPLETYPE);

  LLVMBasicBlockRef sub_block = codegen_block(c, "assign_union_tuple_sub");
  LLVMAddCase(s->type_switch, LLVMConstInt(c->i32, sub->type_id, false),
    sub_block);
  LLVMPositionBuilderAtEnd(c->builder, sub_block);

  LLVMValueRef r_unbox = gen_unbox(c, sub->ast_cap, s->r_value);
  r_unbox = assign_to_tuple(c, s->l_type, r_unbox, sub->ast_cap);
  LLVMBasicBlockRef this_block = LLVMGetInsertBlock(c->builder);
  LLVMAddIncoming(s->phi, &r_unbox, &this_block, 1);
  LLVMBuildBr(c->builder, s->post_block);
}

static LLVMValueRef tuple_switch_finish(compile_t* c, tuple_switch_t* s)
{
  LLVMMoveBasicBlockAfter(s->unreachable_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, s->unreachable_block);
  LLVMBuildUnreachable(c->builder);

  LLVMMoveBasicBlockAfter(s->post_block, s->unreachable_block);
  LLVMPositionBuilderAtEnd(c->builder, s->post_block);
  return s->phi;
}

static LLVMValueRef assign_union_to_tuple(compile_t* c, LLVMTypeRef l_type,
  LLVMValueRef r_value, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);
  pony_assert(t != NULL);
  pony_assert((t->underlying == TK_UNIONTYPE) ||
    (t->underlying == TK_ISECTTYPE));

  tuple_switch_t s = tuple_switch_start(c, l_type, r_value);
  reach_type_t* sub;
  size_t i = HASHMAP_BEGIN;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
    tuple_switch_case(c, &s, sub);

  return tuple_switch_finish(c, &s);
}

// If t is a union and its only reached subtype is a number type or Bool,
// returns that subtype. Otherwise, returns NULL. t is NULL for a type of an
// expression that reach doesn't have.
static reach_type_t* only_number(reach_type_t* t)
{
  if((t == NULL) || (t->underlying != TK_UNIONTYPE) ||
    (reach_type_cache_size(&t->subtypes) != 1))
    return NULL;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub = reach_type_cache_next(&t->subtypes, &i);
  return is_machine_word(sub->ast) ? sub : NULL;
}

// This has to follow the cases in gen_assign_cast. If it's false for a
// conversion that gen_assign_cast can do, a valid call can run a trap. If it's
// true for one that gen_assign_cast can't do, ponyc crashes or never finishes.
bool can_assign_cast(reach_type_t* from, reach_type_t* to)
{
  LLVMTypeRef from_type = ((compile_type_t*)from->c_type)->use_type;
  LLVMTypeRef to_type = ((compile_type_t*)to->c_type)->use_type;

  if(from_type == to_type)
    return true;

  LLVMTypeKind from_kind = LLVMGetTypeKind(from_type);
  LLVMTypeKind to_kind = LLVMGetTypeKind(to_type);

  if(to_kind == LLVMPointerTypeKind)
    return true;

  if((to_kind == LLVMIntegerTypeKind) && (from_kind == LLVMIntegerTypeKind))
    return true;

  if(to->underlying != TK_TUPLETYPE)
  {
    reach_type_t* number = only_number(from);
    return (number != NULL) && can_assign_cast(number, to);
  }

  if(from->underlying == TK_TUPLETYPE)
  {
    // If from has fewer elements, gen_assign_cast leaves the rest undefined.
    if(from->field_count > to->field_count)
      return false;

    for(uint32_t i = 0; i < from->field_count; i++)
    {
      if(!can_assign_cast(from->fields[i].type, to->fields[i].type))
        return false;
    }

    return true;
  }

  if((from->underlying != TK_UNIONTYPE) && (from->underlying != TK_ISECTTYPE))
    return false;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&from->subtypes, &i)) != NULL)
  {
    if(!can_assign_cast(sub, to))
      return false;
  }

  return true;
}

// Whether a boxed tuple with sub's descriptor can be a value of t. A match can
// accept a tuple of any reach type that is the same type as a subtype of t.
static bool may_be_boxed_tuple_of(compile_t* c, reach_type_t* sub,
  reach_type_t* t)
{
  reach_type_t* s = sub;

  do
  {
    if(is_subtype_ignore_cap(s->ast, t->ast, NULL, c->opt))
      return true;

    s = s->next_same;
  } while(s != sub);

  return false;
}

LLVMValueRef gen_unbox_tuple(compile_t* c, reach_type_t* t,
  LLVMValueRef r_value)
{
  pony_assert(t->underlying == TK_TUPLETYPE);

  tuple_switch_t s = tuple_switch_start(c,
    ((compile_type_t*)t->c_type)->use_type, r_value);
  reach_type_t* sub;
  size_t i = HASHMAP_BEGIN;

  while((sub = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if((sub->underlying == TK_TUPLETYPE) && may_be_boxed_tuple_of(c, sub, t))
      tuple_switch_case(c, &s, sub);
  }

  return tuple_switch_finish(c, &s);
}

LLVMValueRef gen_expr_cast(compile_t* c, ast_t* ast, LLVMValueRef value,
  ast_t* from)
{
  deferred_reification_t* reify = c->frame->reify;

  ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
  reach_type_t* t = reach_type(c->reach, type, c->opt);
  pony_assert(t != NULL);
  ast_free_unattached(type);
  LLVMTypeRef use_type = ((compile_type_t*)t->c_type)->use_type;

  if((value <= GEN_NOVALUE) ||
    ((value != GEN_NOTNEEDED) && (LLVMTypeOf(value) == use_type)))
    return value;

  from = deferred_reify(reify, from, c->opt);
  value = gen_assign_cast(c, use_type, value, from);
  ast_free_unattached(from);
  return value;
}

// Update can_assign_cast when this can do another conversion.
LLVMValueRef gen_assign_cast(compile_t* c, LLVMTypeRef l_type,
  LLVMValueRef r_value, ast_t* type)
{
  if(r_value <= GEN_NOVALUE)
    return r_value;

  pony_assert(r_value != GEN_NOTNEEDED);

  // Unfold type aliases so downstream dispatch sees concrete types.
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded != NULL)
    {
      LLVMValueRef result = gen_assign_cast(c, l_type, r_value, unfolded);
      ast_free_unattached(unfolded);
      return result;
    }
  }

  LLVMTypeRef r_type = LLVMTypeOf(r_value);

  if(r_type == l_type)
    return r_value;

  switch(LLVMGetTypeKind(l_type))
  {
    case LLVMIntegerTypeKind:
      // This can occur for Bool as its value type differs from its memory
      // representation type.
      if(LLVMGetTypeKind(r_type) == LLVMIntegerTypeKind)
      {
        unsigned l_width = LLVMGetIntTypeWidth(l_type);
        unsigned r_width = LLVMGetIntTypeWidth(r_type);

        if(l_width > r_width)
          return LLVMBuildZExt(c->builder, r_value, l_type, "");
        else
          return LLVMBuildTrunc(c->builder, r_value, l_type, "");
      }
      // fallthrough

    case LLVMHalfTypeKind:
    case LLVMFloatTypeKind:
    case LLVMDoubleTypeKind:
    {
      pony_assert(LLVMGetTypeKind(r_type) == LLVMPointerTypeKind);
      reach_type_t* number = only_number(reach_type(c->reach, type, c->opt));

      if(number != NULL)
        type = number->ast_cap;

      r_value = gen_unbox(c, type, r_value);
      pony_assert(LLVMGetTypeKind(LLVMTypeOf(r_value)) != LLVMPointerTypeKind);
      // The value could be needed in either its value representation type or
      // its memory representation type. Cast the unboxed value to ensure the
      // final type is correct.
      return gen_assign_cast(c, l_type, r_value, type);
    }

    case LLVMPointerTypeKind:
      r_value = gen_box(c, type, r_value);

      if(r_value == NULL)
        return NULL;

      return r_value;

    case LLVMStructTypeKind:
      if(LLVMGetTypeKind(r_type) == LLVMPointerTypeKind)
      {
        if(ast_id(type) == TK_TUPLETYPE)
          r_value = gen_unbox(c, type, r_value);
        else
          return assign_union_to_tuple(c, l_type, r_value, type);

        pony_assert(LLVMGetTypeKind(LLVMTypeOf(r_value)) == LLVMStructTypeKind);
      }

      return assign_to_tuple(c, l_type, r_value, type);

    default: {}
  }

  pony_assert(0);
  return NULL;
}
