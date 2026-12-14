#include "gentrace.h"
#include "gencall.h"
#include "gendesc.h"
#include "genfun.h"
#include "genname.h"
#include "gentagged.h"
#include "genprim.h"
#include "../type/cap.h"
#include "../type/matchtype.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../../libponyrt/gc/embedflags.h"
#include "ponyassert.h"

// Arranged from most specific to least specific.
typedef enum
{
  TRACE_NONE,
  TRACE_NULLABLE_POINTER,
  TRACE_MACHINE_WORD,
  TRACE_PRIMITIVE,
  TRACE_VAL_KNOWN,
  TRACE_VAL_UNKNOWN,
  TRACE_MUT_KNOWN,
  TRACE_MUT_UNKNOWN,
  TRACE_TAG_KNOWN,
  TRACE_TAG_UNKNOWN,
  TRACE_STATIC,
  TRACE_DYNAMIC,
  TRACE_TUPLE
} trace_t;

/**
 * type: The type of the element being traced.
 *
 * orig: The original top level type being traced.
 *
 * tuple: This begins as NULL. If we trace through a tuple, this becomes a
 * tuple of "don't care" of the right cardinality, with the element of the
 * tuple being tested substituted into the right place. In other words, (A, B)
 * becomes the tuple (A, _) when tracing the first element, and (_, B) when
 * tracing the second element.
 */
static void trace_dynamic(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  ast_t* type, ast_t* orig, ast_t* tuple, LLVMBasicBlockRef next_block);

static trace_t trace_type(ast_t* type, compile_t* c);

static trace_t trace_union_machine_word(trace_t a)
{
  switch(a)
  {
    case TRACE_MACHINE_WORD:
    case TRACE_PRIMITIVE:
    case TRACE_VAL_KNOWN:
    case TRACE_VAL_UNKNOWN:
      return TRACE_VAL_UNKNOWN;

    case TRACE_MUT_KNOWN:
    case TRACE_MUT_UNKNOWN:
      return TRACE_MUT_UNKNOWN;

    case TRACE_TAG_KNOWN:
    case TRACE_TAG_UNKNOWN:
      return TRACE_TAG_UNKNOWN;

    case TRACE_DYNAMIC:
    case TRACE_TUPLE:
      return TRACE_DYNAMIC;

    default: {}
  }

  pony_assert(0);
  return TRACE_NONE;
}

static trace_t trace_union_primitive(trace_t a)
{
  switch(a)
  {
    case TRACE_PRIMITIVE:
      return TRACE_PRIMITIVE;

    case TRACE_MACHINE_WORD:
    case TRACE_VAL_KNOWN:
    case TRACE_VAL_UNKNOWN:
      return TRACE_VAL_UNKNOWN;

    case TRACE_MUT_KNOWN:
    case TRACE_MUT_UNKNOWN:
      return TRACE_MUT_UNKNOWN;

    case TRACE_TAG_KNOWN:
    case TRACE_TAG_UNKNOWN:
      return TRACE_TAG_UNKNOWN;

    case TRACE_DYNAMIC:
    case TRACE_TUPLE:
      return TRACE_DYNAMIC;

    default: {}
  }

  pony_assert(0);
  return TRACE_NONE;
}

static trace_t trace_union_val(trace_t a)
{
  switch(a)
  {
    case TRACE_MACHINE_WORD:
    case TRACE_PRIMITIVE:
    case TRACE_VAL_KNOWN:
    case TRACE_VAL_UNKNOWN:
      return TRACE_VAL_UNKNOWN;

    case TRACE_MUT_KNOWN:
    case TRACE_MUT_UNKNOWN:
    case TRACE_TAG_KNOWN:
    case TRACE_TAG_UNKNOWN:
    case TRACE_DYNAMIC:
    case TRACE_TUPLE:
      return TRACE_DYNAMIC;

    default: {}
  }

  pony_assert(0);
  return TRACE_NONE;
}

static trace_t trace_union_mut(trace_t a)
{
  switch(a)
  {
    case TRACE_MACHINE_WORD:
    case TRACE_PRIMITIVE:
    case TRACE_MUT_KNOWN:
    case TRACE_MUT_UNKNOWN:
      return TRACE_MUT_UNKNOWN;

    case TRACE_VAL_KNOWN:
    case TRACE_VAL_UNKNOWN:
    case TRACE_TAG_KNOWN:
    case TRACE_TAG_UNKNOWN:
    case TRACE_DYNAMIC:
    case TRACE_TUPLE:
      return TRACE_DYNAMIC;

    default: {}
  }

  pony_assert(0);
  return TRACE_NONE;
}

static trace_t trace_union_tag(trace_t a)
{
  switch(a)
  {
    case TRACE_MACHINE_WORD:
    case TRACE_PRIMITIVE:
    case TRACE_TAG_KNOWN:
    case TRACE_TAG_UNKNOWN:
      return TRACE_TAG_UNKNOWN;

    case TRACE_VAL_KNOWN:
    case TRACE_VAL_UNKNOWN:
    case TRACE_MUT_KNOWN:
    case TRACE_MUT_UNKNOWN:
    case TRACE_DYNAMIC:
    case TRACE_TUPLE:
      return TRACE_DYNAMIC;

    default: {}
  }

  pony_assert(0);
  return TRACE_NONE;
}

static trace_t trace_type_union(ast_t* type, compile_t* c)
{
  trace_t trace = TRACE_NONE;

  for(ast_t* child = ast_child(type);
    child != NULL;
    child = ast_sibling(child))
  {
    trace_t t = trace_type(child, c);

    switch(trace)
    {
      case TRACE_NONE:
        trace = t;
        break;

      case TRACE_NULLABLE_POINTER:
        // Can't be in a union.
        pony_assert(0);
        return TRACE_NONE;

      case TRACE_MACHINE_WORD:
        trace = trace_union_machine_word(t);
        break;

      case TRACE_PRIMITIVE:
        trace = trace_union_primitive(t);
        break;

      case TRACE_MUT_KNOWN:
      case TRACE_MUT_UNKNOWN:
        trace = trace_union_mut(t);
        break;

      case TRACE_VAL_KNOWN:
      case TRACE_VAL_UNKNOWN:
        trace = trace_union_val(t);
        break;

      case TRACE_TAG_KNOWN:
      case TRACE_TAG_UNKNOWN:
        trace = trace_union_tag(t);
        break;

      case TRACE_DYNAMIC:
      case TRACE_TUPLE:
        return TRACE_DYNAMIC;

      case TRACE_STATIC:
        // Can't happen here.
        pony_assert(0);
        return TRACE_DYNAMIC;
    }
  }

  return trace;
}

static trace_t trace_type_isect(ast_t* type, compile_t* c)
{
  trace_t trace = TRACE_DYNAMIC;
  bool dynamic = false;

  for(ast_t* child = ast_child(type);
    child != NULL;
    child = ast_sibling(child))
  {
    trace_t t = trace_type(child, c);

    switch(t)
    {
      case TRACE_NONE:
      case TRACE_NULLABLE_POINTER:
        // Can't be in an isect.
        pony_assert(0);
        return TRACE_NONE;

      case TRACE_PRIMITIVE:
        return TRACE_PRIMITIVE;

      case TRACE_MACHINE_WORD:
      case TRACE_VAL_KNOWN:
      case TRACE_VAL_UNKNOWN:
        trace = TRACE_VAL_UNKNOWN;
        break;

      case TRACE_MUT_KNOWN:
      case TRACE_MUT_UNKNOWN:
        if(trace != TRACE_VAL_UNKNOWN)
          trace = TRACE_MUT_UNKNOWN;
        break;

      case TRACE_TAG_KNOWN:
      case TRACE_TAG_UNKNOWN:
        if((trace != TRACE_MUT_UNKNOWN) && (trace != TRACE_VAL_UNKNOWN))
          trace = TRACE_TAG_UNKNOWN;
        break;

      case TRACE_DYNAMIC:
      case TRACE_TUPLE:
        dynamic = true;
        break;

      case TRACE_STATIC:
        // Can't happen here.
        pony_assert(0);
        break;
    }
  }

  // If any member is traced through each value's descriptor, trace the
  // intersection that way too.
  if(dynamic)
    return TRACE_DYNAMIC;

  return trace;
}

static trace_t trace_type_nominal(ast_t* type, compile_t* c)
{
  if(is_bare(type, c->opt))
  {
    return TRACE_PRIMITIVE;
  }

  ast_t* def = (ast_t*)ast_data(type);
  switch(ast_id(def))
  {
    case TK_INTERFACE:
    case TK_TRAIT:
      switch(cap_single(type))
      {
        case TK_VAL:
          return TRACE_VAL_UNKNOWN;

        case TK_TAG:
          return TRACE_TAG_UNKNOWN;

        default: {}
      }

      return TRACE_MUT_UNKNOWN;

    case TK_PRIMITIVE:
    {
      if(is_machine_word(type))
        return TRACE_MACHINE_WORD;

      return TRACE_PRIMITIVE;
    }

    case TK_STRUCT:
    case TK_CLASS:
      if(is_nullable_pointer(type))
        return TRACE_NULLABLE_POINTER;

      switch(cap_single(type))
      {
        case TK_VAL:
          return TRACE_VAL_KNOWN;

        case TK_TAG:
          return TRACE_TAG_KNOWN;

        default: {}
      }

      return TRACE_MUT_KNOWN;

    case TK_ACTOR:
      return TRACE_TAG_KNOWN;

    default: {}
  }

  pony_assert(0);
  return TRACE_NONE;
}

static trace_t trace_type(ast_t* type, compile_t* c)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return trace_type_union(type, c);

    case TK_ISECTTYPE:
      return trace_type_isect(type, c);

    case TK_TUPLETYPE:
      return TRACE_TUPLE;

    case TK_NOMINAL:
      return trace_type_nominal(type, c);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
      {
        // Reify failure or escaped legality-pass cycle (depth cap).
        // At codegen, neither should happen. Fall back to TRACE_DYNAMIC
        // — the most conservative classification — so a runtime trace
        // call still happens even if the type's exact shape is lost.
        pony_assert(false);
        return TRACE_DYNAMIC;
      }

      trace_t result = trace_type(unfolded, c);
      ast_free_unattached(unfolded);
      return result;
    }

    default: {}
  }

  pony_assert(0);
  return TRACE_DYNAMIC;
}

static trace_t trace_type_dst_cap(trace_t src_trace, trace_t dst_trace,
  ast_t* src_type)
{
  // A trace method suitable for tracing src with the refcap of dst.
  switch(src_trace)
  {
    case TRACE_NONE:
    case TRACE_MACHINE_WORD:
    case TRACE_NULLABLE_POINTER:
    case TRACE_PRIMITIVE:
    case TRACE_DYNAMIC:
    case TRACE_TAG_KNOWN:
    case TRACE_TAG_UNKNOWN:
      return src_trace;

    case TRACE_TUPLE:
      if(dst_trace == TRACE_TUPLE)
        return TRACE_TUPLE;
      return TRACE_DYNAMIC;

    case TRACE_VAL_KNOWN:
      switch(dst_trace)
      {
        case TRACE_DYNAMIC:
          return TRACE_STATIC;

        case TRACE_TAG_KNOWN:
        case TRACE_TAG_UNKNOWN:
          return TRACE_TAG_KNOWN;

        default:
          return TRACE_VAL_KNOWN;
      }

    case TRACE_VAL_UNKNOWN:
      switch(dst_trace)
      {
        case TRACE_DYNAMIC:
          if(ast_id(src_type) == TK_NOMINAL)
            return TRACE_STATIC;
          return TRACE_DYNAMIC;

        case TRACE_TAG_UNKNOWN:
          return TRACE_TAG_UNKNOWN;

        default:
          return TRACE_VAL_UNKNOWN;
      }

    case TRACE_MUT_KNOWN:
      switch(dst_trace)
      {
        case TRACE_DYNAMIC:
          return TRACE_STATIC;

        case TRACE_TAG_KNOWN:
        case TRACE_TAG_UNKNOWN:
          return TRACE_TAG_KNOWN;

        case TRACE_VAL_KNOWN:
        case TRACE_VAL_UNKNOWN:
          return TRACE_VAL_KNOWN;

        default:
          return TRACE_MUT_KNOWN;
      }

    case TRACE_MUT_UNKNOWN:
      switch(dst_trace)
      {
        case TRACE_DYNAMIC:
          if(ast_id(src_type) == TK_NOMINAL)
            return TRACE_STATIC;
          return TRACE_DYNAMIC;

        case TRACE_TAG_UNKNOWN:
          return TRACE_TAG_UNKNOWN;

        case TRACE_VAL_UNKNOWN:
          return TRACE_VAL_UNKNOWN;

        default:
          return TRACE_MUT_UNKNOWN;
      }

    case TRACE_STATIC:
      // Can't happen here.
      pony_assert(0);
      return src_trace;

    default:
      pony_assert(0);
      return src_trace;
  }
}

static void trace_nullable_pointer(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, ast_t* type)
{
  // Only trace the element if it isn't NULL.
  ast_t* type_args = ast_childidx(type, 2);
  ast_t* elem = ast_child(type_args);

  LLVMValueRef test = LLVMBuildIsNull(c->builder, object, "");
  LLVMBasicBlockRef is_false = codegen_block(c, "");
  LLVMBasicBlockRef is_true = codegen_block(c, "");
  LLVMBuildCondBr(c->builder, test, is_true, is_false);

  LLVMPositionBuilderAtEnd(c->builder, is_false);
  gentrace(c, ctx, object, object, elem, elem);
  LLVMBuildBr(c->builder, is_true);

  LLVMMoveBasicBlockAfter(is_true, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, is_true);
}

void gentrace_known(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  reach_type_t* t, int mutability)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  // A Pointer can point at the start of an object of another type, such as a
  // struct, and has no trace function. A Pointer is traced as opaque and with
  // no type. A non-opaque visit would mark that object's allocation as traced
  // without tracing its fields, and a visit with a type would leave the
  // Pointer's type in the object map as the type of the object at that
  // address.
  if(is_pointer(t->ast))
  {
    LLVMValueRef args[2];
    args[0] = ctx;
    args[1] = object;
    gencall_runtime(c, "pony_trace", args, 2, "");
    return;
  }

  LLVMValueRef args[4];
  args[0] = ctx;
  args[1] = object;
  args[2] = codegen_resolve_global(c, c_t->desc);
  args[3] = LLVMConstInt(c->i32, mutability, false);

  if((c_t->embed_flags & PONY_EMBED_ROUTED) != 0)
    gencall_runtime(c, "pony_traceknown_routed", args, 4, "");
  else
    gencall_runtime(c, "pony_traceknown", args, 4, "");
}

static void trace_known(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  ast_t* type, int mutability)
{
  gentrace_known(c, ctx, object, reach_type(c->reach, type, c->opt),
    mutability);
}

// True if an object of this reach type, or of any subtype of an abstract one,
// can share an address with an object of another type (PONY_EMBED_ROUTED).
static bool type_may_be_routed(reach_type_t* t, int depth)
{
  if((((compile_type_t*)t->c_type)->embed_flags & PONY_EMBED_ROUTED) != 0)
    return true;

  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    {
      // A bound on the walk, so it ends even if the subtype sets ever contain
      // abstract types; past this depth, treat the type as routed.
      if(depth > 32)
        return true;

      size_t i = HASHMAP_BEGIN;
      reach_type_t* sub;

      while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
      {
        if(type_may_be_routed(sub, depth + 1))
          return true;
      }

      return false;
    }

    default:
      return false;
  }
}

// True if an object traced through a value of this static type can be of a
// type that shares an address with an object of another type
// (PONY_EMBED_ROUTED). Any type it can't resolve or classify counts as true.
static bool may_be_routed(compile_t* c, ast_t* type)
{
  if(type == NULL)
    return true;

  switch(ast_id(type))
  {
    // A boxed tuple is never embedded, but trace_dynamic traces the box, and
    // any element that matches none of the element types, as the enclosing
    // type (orig). So a tuple counts as routed when one of its elements can be.
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(may_be_routed(c, child))
          return true;
      }

      return false;
    }

    case TK_NOMINAL:
    {
      reach_type_t* t = reach_type(c->reach, type, c->opt);
      return (t == NULL) || type_may_be_routed(t, 0);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return true;

      bool routed = may_be_routed(c, unfolded);
      ast_free_unattached(unfolded);
      return routed;
    }

    default:
      return true;
  }
}

static void trace_unknown(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  int mutability, ast_t* type)
{
  LLVMValueRef args[3];
  args[0] = ctx;
  args[1] = object;
  args[2] = LLVMConstInt(c->i32, mutability, false);

  // Only a trace that can reach a type sharing an address with an object of
  // another type needs the runtime to check the object's descriptor for
  // PONY_EMBED_ROUTED.
  if(may_be_routed(c, type))
    gencall_runtime(c, "pony_traceunknown_routed", args, 3, "");
  else
    gencall_runtime(c, "pony_traceunknown", args, 3, "");
}

static ast_t* find_dup(ast_t* original, ast_t* duplicate, ast_t* target)
{
  if(original == target)
    return duplicate;

  ast_t* original_child = ast_child(original);
  ast_t* duplicate_child = ast_child(duplicate);

  while(original_child != NULL)
  {
    pony_assert(duplicate_child != NULL);

    ast_t* found = find_dup(original_child, duplicate_child, target);
    if(found != NULL)
      return found;

    original_child = ast_sibling(original_child);
    duplicate_child = ast_sibling(duplicate_child);
  }

  pony_assert(duplicate_child == NULL);
  return NULL;
}

// A value of an intersection has each member's type. While a member is
// traced, it stands in for the intersection in the tuple pattern.
static ast_t* isect_standin_begin(ast_t* isect, ast_t* member)
{
  ast_t* standin = ast_dup(member);
  ast_swap(isect, standin);
  return standin;
}

static void isect_standin_end(ast_t* isect, ast_t* standin)
{
  ast_swap(standin, isect);
  ast_free_unattached(standin);
}

static int trace_cap_nominal_probe(pass_opt_t* opt, ast_t* type, ast_t* orig,
  ast_t* match_type)
{
  pony_assert(ast_id(type) == TK_NOMINAL);

  // This probe runs after reachability, on a copy that only it uses, so it
  // replaces the capability rather than recording changes.
  token_id orig_cap = type_cap(type);
  type_replace_cap(type, orig_cap);

  // Ephemerality applies only to sender-side ownership transfer. Including it
  // in receiver-side matching can produce different trace operations on each
  // side.
  if(type_eph(type) == TK_EPHEMERAL)
    type_set_eph(type, TK_NONE);

  // We can have a non-sendable rcap if we're tracing a field in a type's trace
  // function. In this case we must always recurse and we have to trace the
  // field as mutable.
  if((orig_cap == TK_TRN) || (orig_cap == TK_REF) || (orig_cap == TK_BOX))
    return PONY_TRACE_MUTABLE;

  // If code can extract the source type from the destination type with a
  // given cap, then we must trace as this cap. Try iso, val and tag in that
  // order.
  if(orig_cap == TK_ISO)
  {
    if(is_extractable(orig, match_type, opt) == MATCHTYPE_ACCEPT)
      return PONY_TRACE_MUTABLE;

    type_replace_cap(type, TK_VAL);
  }

  if(type_cap(type) == TK_VAL)
  {
    if(is_extractable(orig, match_type, opt) == MATCHTYPE_ACCEPT)
      return PONY_TRACE_IMMUTABLE;

    type_replace_cap(type, TK_TAG);
  }

  pony_assert(type_cap(type) == TK_TAG);

  if(is_extractable(orig, match_type, opt) == MATCHTYPE_ACCEPT)
    return PONY_TRACE_OPAQUE;

  return -1;
}

static int trace_cap_nominal(pass_opt_t* opt, ast_t* type, ast_t* orig,
  ast_t* tuple)
{
  pony_assert(ast_id(type) == TK_NOMINAL);

  ast_t* match_type = (tuple == NULL) ? type : tuple;
  ast_t* match_type_dup = ast_dup(match_type);
  ast_t* type_dup = find_dup(match_type, match_type_dup, type);
  pony_assert(type_dup != NULL);

  int ret = trace_cap_nominal_probe(opt, type_dup, orig, match_type_dup);

  ast_free_unattached(match_type_dup);
  return ret;
}

static void trace_static(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  ast_t* src_type, ast_t* dst_type)
{
  pony_assert(ast_id(src_type) == TK_NOMINAL);

  int mutability = trace_cap_nominal(c->opt, src_type, dst_type, NULL);
  pony_assert(mutability != -1);

  if(is_known(src_type))
    trace_known(c, ctx, object, src_type, mutability);
  else
    trace_unknown(c, ctx, object, mutability, src_type);
}

static void trace_tuple(compile_t* c, LLVMValueRef ctx, LLVMValueRef src_value,
  LLVMValueRef dst_value, ast_t* src_type, ast_t* dst_type)
{
  int i = 0;

  // We're a tuple, determined statically.
  if(ast_id(dst_type) == TK_TUPLETYPE)
  {
    ast_t* src_child = ast_child(src_type);
    ast_t* dst_child = ast_child(dst_type);
    while((src_child != NULL) && (dst_child != NULL))
    {
      // Extract each element and trace it.
      LLVMValueRef elem = LLVMBuildExtractValue(c->builder, dst_value, i, "");
      gentrace(c, ctx, elem, elem, src_child, dst_child);
      i++;
      src_child = ast_sibling(src_child);
      dst_child = ast_sibling(dst_child);
    }
    pony_assert(src_child == NULL && dst_child == NULL);
  } else {
    // This is a boxed tuple. Trace the box, then handle the elements.
    trace_unknown(c, ctx, dst_value, PONY_TRACE_OPAQUE, src_type);

    // Extract the elements from the original unboxed tuple.
    pony_assert(LLVMGetTypeKind(LLVMTypeOf(src_value)) == LLVMStructTypeKind);

    ast_t* src_child = ast_child(src_type);
    while(src_child != NULL)
    {
      LLVMValueRef elem = LLVMBuildExtractValue(c->builder, src_value, i, "");
      gentrace(c, ctx, elem, elem, src_child, src_child);
      i++;
      src_child = ast_sibling(src_child);
    }
  }
}

// Whether type is a struct, or an alias of one.
static bool is_struct_type(ast_t* type)
{
  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return false;

    type = unfolded;
  }

  bool r = (ast_id(type) == TK_NOMINAL) &&
    (ast_id((ast_t*)ast_data(type)) == TK_STRUCT);

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return r;
}

static void trace_dynamic_union_or_isect(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, ast_t* type, ast_t* orig, ast_t* tuple,
  LLVMBasicBlockRef next_block)
{
  // Trace as every type. This results in maximal tracing. It also results in
  // all tuple elements eventually being maximally traced.
  for(ast_t* child = ast_child(type);
    child != NULL;
    child = ast_sibling(child))
  {
    // No value of a union or intersection is a struct, because a struct is a
    // subtype of neither. A struct has no descriptor in its memory, so
    // tracing as one would read any object as the struct.
    if(is_struct_type(child))
      continue;

    if((tuple != NULL) && (ast_id(type) == TK_ISECTTYPE))
    {
      ast_t* standin = isect_standin_begin(type, child);
      trace_dynamic(c, ctx, object, standin, orig, tuple, next_block);
      isect_standin_end(type, standin);
    } else {
      trace_dynamic(c, ctx, object, child, orig, tuple, next_block);
    }
  }

  // No type matched. This may be a boxed primitive: trace it here. The value
  // can be any type the enclosing type (orig) allows, so choose between the
  // routed and plain call by that type, not by the union or intersection this
  // call is walking.
  if(gentagged_has_any_taggable(c))
  {
    // A tagged pointer has no heap object — skip tracing.
    LLVMValueRef is_tagged = gentagged_is_tagged(c, object);
    LLVMBasicBlockRef trace_block = codegen_block(c, "trace_fallback");
    LLVMBasicBlockRef skip_block = codegen_block(c, "trace_skip_tag");
    LLVMBuildCondBr(c->builder, is_tagged, skip_block, trace_block);

    LLVMPositionBuilderAtEnd(c->builder, trace_block);
    trace_unknown(c, ctx, object, PONY_TRACE_OPAQUE, orig);
    LLVMBuildBr(c->builder, skip_block);

    LLVMMoveBasicBlockAfter(skip_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, skip_block);
  }
  else
  {
    trace_unknown(c, ctx, object, PONY_TRACE_OPAQUE, orig);
  }
}

// Whether type, or a member of a union or intersection in it, satisfies
// leaf.
static bool has_member(ast_t* type, bool (*leaf)(ast_t* type))
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(has_member(child, leaf))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = has_member(unfolded, leaf);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  return leaf(type);
}

static bool is_tuple(ast_t* type)
{
  return ast_id(type) == TK_TUPLETYPE;
}

static bool is_interface_or_trait(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) && !is_known(type);
}

static bool has_tuple_member(ast_t* type)
{
  return has_member(type, is_tuple);
}

// type without its tuple members, or NULL if nothing is left.
static ast_t* strip_tuple_members(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return NULL;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* stripped = ast_from(type, ast_id(type));
      size_t count = 0;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* member = strip_tuple_members(child);

        if(member != NULL)
        {
          ast_append(stripped, member);
          count++;
        }
      }

      if(count == 0)
      {
        ast_free_unattached(stripped);
        return NULL;
      }

      if(count == 1)
      {
        ast_t* member = ast_pop(stripped);
        ast_free_unattached(stripped);
        return member;
      }

      return stripped;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return ast_dup(type);

      ast_t* stripped = strip_tuple_members(unfolded);
      ast_free_unattached(unfolded);
      return stripped;
    }

    default: {}
  }

  return ast_dup(type);
}

// Whether an interface or trait member of type, an element type in the tuple
// pattern, would trace a boxed tuple as mutable or immutable.
static bool inline_tuple_readable(pass_opt_t* opt, ast_t* type, ast_t* orig,
  ast_t* tuple)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(is_known(type))
        return false;

      int mutability = trace_cap_nominal(opt, type, orig, tuple);
      return (mutability == PONY_TRACE_MUTABLE) ||
        (mutability == PONY_TRACE_IMMUTABLE);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        bool r;

        if(ast_id(type) == TK_ISECTTYPE)
        {
          ast_t* standin = isect_standin_begin(type, child);
          r = inline_tuple_readable(opt, standin, orig, tuple);
          isect_standin_end(type, standin);
        } else {
          r = inline_tuple_readable(opt, child, orig, tuple);
        }

        if(r)
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      ast_swap(type, unfolded);
      bool r = inline_tuple_readable(opt, unfolded, orig, tuple);
      ast_swap(unfolded, type);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  return false;
}

// Trace the fields of an inline tuple with its descriptor's trace function,
// which takes the tuple as if it were boxed. The pointer passed is not a real
// box: make_trace's boxed tuple trace function only skips to the fields.
static void trace_inline_tuple_fields(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef ptr, LLVMValueRef desc)
{
  LLVMValueRef trace_fn = gendesc_trace(c, desc);
  LLVMValueRef has_fn = LLVMBuildIsNotNull(c->builder, trace_fn, "");
  LLVMBasicBlockRef call_block = codegen_block(c, "");
  LLVMBasicBlockRef done_block = codegen_block(c, "");
  LLVMBuildCondBr(c->builder, has_fn, call_block, done_block);

  LLVMMoveBasicBlockAfter(call_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, call_block);
  LLVMValueRef offset = gendesc_fieldoffset(c, desc);
  offset = LLVMBuildZExt(c->builder, offset, c->intptr, "");
  offset = LLVMBuildNeg(c->builder, offset, "");
  LLVMValueRef box = LLVMBuildInBoundsGEP2(c->builder, c->i8, ptr, &offset,
    1, "");
  LLVMValueRef args[2];
  args[0] = ctx;
  args[1] = box;
  LLVMBuildCall2(c->builder, c->trace_fn, trace_fn, args, 2, "");
  LLVMBuildBr(c->builder, done_block);

  LLVMMoveBasicBlockAfter(done_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, done_block);
}

static void trace_dynamic_tuple(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type, ast_t* orig, ast_t* tuple);

// Trace a tuple as each tuple member of type, which is in the tuple pattern.
// Tracing as a tuple member whose cardinality differs from the descriptor's
// traces nothing.
static void trace_inline_tuple_members(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type, ast_t* orig, ast_t* tuple)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      trace_dynamic_tuple(c, ctx, ptr, desc, type, orig, tuple);
      return;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!has_tuple_member(child))
          continue;

        if(ast_id(type) == TK_ISECTTYPE)
        {
          ast_t* standin = isect_standin_begin(type, child);
          trace_inline_tuple_members(c, ctx, ptr, desc, standin, orig, tuple);
          isect_standin_end(type, standin);
        } else {
          trace_inline_tuple_members(c, ctx, ptr, desc, child, orig, tuple);
        }
      }
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return;

      ast_swap(type, unfolded);
      trace_inline_tuple_members(c, ctx, ptr, desc, unfolded, orig, tuple);
      ast_swap(unfolded, type);
      ast_free_unattached(unfolded);
      return;
    }

    default: {}
  }
}

// Returns a test of whether desc is the descriptor of a struct equivalent to
// type, or NULL if type isn't a struct. The test is false if no such struct
// is reachable.
static LLVMValueRef is_struct_desc(compile_t* c, LLVMValueRef desc,
  ast_t* type)
{
  if(!is_struct_type(type))
    return NULL;

  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);
    type = unfolded;
  }

  LLVMValueRef result = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if((t->underlying != TK_STRUCT) ||
      !reach_same_nominal(t->ast, type, c->opt))
      continue;

    compile_type_t* c_t = (compile_type_t*)t->c_type;

    if(c_t->desc == NULL)
      continue;

    LLVMValueRef test = LLVMBuildICmp(c->builder, LLVMIntEQ, desc,
      codegen_resolve_global(c, c_t->desc), "");

    if(result == NULL)
      result = test;
    else
      result = LLVMBuildOr(c->builder, result, test, "");
  }

  if(result == NULL)
    result = LLVMConstInt(c->i1, 0, false);

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return result;
}

// Returns a test of whether desc is the descriptor of a tuple of cardinality
// elements whose element at index has a bare type, or NULL if no such tuple
// is reachable.
static LLVMValueRef tuple_field_is_bare(compile_t* c, LLVMValueRef desc,
  size_t cardinality, size_t index)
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

    LLVMValueRef test = LLVMBuildICmp(c->builder, LLVMIntEQ, desc,
      codegen_resolve_global(c, c_t->desc), "");

    if(result == NULL)
      result = test;
    else
      result = LLVMBuildOr(c->builder, result, test, "");
  }

  return result;
}

static void trace_dynamic_tuple(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type, ast_t* orig, ast_t* tuple)
{
  // Build a "don't care" type of our cardinality.
  size_t cardinality = ast_childcount(type);
  ast_t* dontcare = ast_from(type, TK_TUPLETYPE);

  for(size_t i = 0; i < cardinality; i++)
    ast_append(dontcare, ast_from(type, TK_DONTCARETYPE));

  // Replace our type in the tuple type with the "don't care" type.
  bool in_tuple = (tuple != NULL);

  if(in_tuple)
    ast_swap(type, dontcare);
  else
    tuple = dontcare;

  // If the original type is a subtype of the test type, then we are always
  // the correct cardinality. Otherwise, we need to dynamically check
  // cardinality. Inside a containing tuple, the test type keeps the other
  // members of any union on the path to this tuple, so the original type can
  // be a subtype of it through one of those, and we always check.
  LLVMBasicBlockRef is_true = codegen_block(c, "");
  LLVMBasicBlockRef is_false = codegen_block(c, "");

  if(in_tuple || !is_subtype(orig, tuple, NULL, c->opt))
  {
    LLVMValueRef dynamic_count = gendesc_fieldcount(c, desc);
    LLVMValueRef static_count = LLVMConstInt(c->i32, cardinality, false);
    LLVMValueRef test = LLVMBuildICmp(c->builder, LLVMIntEQ, static_count,
      dynamic_count, "");

    // Skip if not the right cardinality.
    LLVMBuildCondBr(c->builder, test, is_true, is_false);
  } else {
    LLVMBuildBr(c->builder, is_true);
  }

  LLVMPositionBuilderAtEnd(c->builder, is_true);

  size_t index = 0;
  ast_t* child = ast_child(type);
  ast_t* dc_child = ast_child(dontcare);

  while(child != NULL)
  {
    switch(trace_type(child, c))
    {
      case TRACE_MACHINE_WORD:
      case TRACE_PRIMITIVE:
        // Skip this element.
        break;

      case TRACE_MUT_KNOWN:
      case TRACE_MUT_UNKNOWN:
      case TRACE_VAL_KNOWN:
      case TRACE_VAL_UNKNOWN:
      case TRACE_TAG_KNOWN:
      case TRACE_TAG_UNKNOWN:
      case TRACE_DYNAMIC:
      case TRACE_TUPLE:
      {
        // The layout of the actual tuple follows the type the value had when
        // it was boxed, so this element can be a pointer, a machine word or
        // an inline tuple, whatever the element's type. Loading inline data
        // as a pointer and dereferencing it crashes. Check the field's
        // type_id category before loading: object type_ids are odd; numeric
        // and tuple type_ids are even. A NULL field descriptor means a
        // non-concrete field type, such as an interface or an intersection,
        // which is always a pointer.
        LLVMValueRef field_info = gendesc_fieldinfo(c, desc, index);
        LLVMValueRef field_desc = gendesc_fielddesc(c, field_info);
        LLVMValueRef is_null = LLVMBuildIsNull(c->builder, field_desc, "");

        LLVMBasicBlockRef null_block = codegen_block(c, "");
        LLVMBasicBlockRef nonnull_block = codegen_block(c, "");
        LLVMBasicBlockRef trace_block = codegen_block(c, "");
        LLVMBasicBlockRef skip_block = codegen_block(c, "");

        // A bare element holds a function pointer, which has no descriptor,
        // so skip it.
        LLVMValueRef is_bare_field = tuple_field_is_bare(c, desc, cardinality,
          index);

        if(is_bare_field != NULL)
        {
          LLVMBasicBlockRef not_bare_block = codegen_block(c, "");
          LLVMBuildCondBr(c->builder, is_bare_field, skip_block,
            not_bare_block);
          LLVMMoveBasicBlockAfter(not_bare_block,
            LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, not_bare_block);
        }

        LLVMBuildCondBr(c->builder, is_null, null_block, nonnull_block);

        LLVMMoveBasicBlockAfter(null_block, LLVMGetInsertBlock(c->builder));
        LLVMMoveBasicBlockAfter(nonnull_block, null_block);
        LLVMPositionBuilderAtEnd(c->builder, nonnull_block);
        LLVMValueRef type_id = gendesc_typeid(c, field_desc);

        // A struct has no descriptor in its memory. Trace a field as a struct
        // only when the element type is a struct and the field's descriptor
        // is an equivalent struct's. For a struct element type, trace no
        // other field: the struct's trace function would read an object's
        // fields as the struct's.
        LLVMValueRef test = is_struct_desc(c, field_desc, child);
        bool struct_element = test != NULL;

        if(!struct_element)
        {
          // Check if the type_id is odd (object). A struct's descriptor has
          // the type_id -1, which is odd, but the struct isn't an object.
          LLVMValueRef is_object = LLVMBuildAnd(c->builder, type_id,
            LLVMConstInt(c->i32, 1, false), "");
          test = LLVMBuildICmp(c->builder, LLVMIntNE, is_object,
            LLVMConstInt(c->i32, 0, false), "");
          LLVMValueRef not_struct = LLVMBuildICmp(c->builder, LLVMIntNE,
            type_id, LLVMConstInt(c->i32, (uint32_t)-1, false), "");
          test = LLVMBuildAnd(c->builder, test, not_struct, "");
        }

        // NULL descriptor: non-concrete type, always a pointer to an object.
        LLVMPositionBuilderAtEnd(c->builder, null_block);
        LLVMBuildBr(c->builder, struct_element ? skip_block : trace_block);

        LLVMPositionBuilderAtEnd(c->builder, nonnull_block);

        // If we are (A, B), turn (_, _) into (A, _).
        ast_t* swap = ast_dup(child);
        ast_swap(dc_child, swap);

        // Only an element type with a tuple member, or an interface or
        // trait, can hold a tuple, inline or boxed. A tuple element type is
        // its own tuple member.
        bool tuple_member = has_tuple_member(swap);
        bool may_be_inline = tuple_member ||
          has_member(swap, is_interface_or_trait);
        LLVMBasicBlockRef inline_block = NULL;

        if(may_be_inline)
        {
          LLVMBasicBlockRef not_object_block = codegen_block(c, "");
          inline_block = codegen_block(c, "");
          LLVMBuildCondBr(c->builder, test, trace_block, not_object_block);

          LLVMMoveBasicBlockAfter(not_object_block,
            LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, not_object_block);
          LLVMValueRef category = LLVMBuildAnd(c->builder, type_id,
            LLVMConstInt(c->i32, 3, false), "");
          LLVMValueRef is_tuple = LLVMBuildICmp(c->builder, LLVMIntEQ,
            category, LLVMConstInt(c->i32, 2, false), "");
          LLVMBuildCondBr(c->builder, is_tuple, inline_block, skip_block);
        } else {
          LLVMBuildCondBr(c->builder, test, trace_block, skip_block);
        }

        // Field is a pointer: load and trace.
        LLVMMoveBasicBlockAfter(trace_block,
          LLVMGetInsertBlock(c->builder));
        LLVMPositionBuilderAtEnd(c->builder, trace_block);
        LLVMBasicBlockRef next_block = codegen_block(c, "");
        LLVMValueRef object = gendesc_fieldload(c, ptr, field_info);

        LLVMBasicBlockRef join_block = NULL;
        LLVMValueRef join_fields[2] = {NULL, NULL};
        LLVMValueRef join_descs[2] = {NULL, NULL};
        LLVMBasicBlockRef join_from[2] = {NULL, NULL};

        if(tuple_member)
        {
          // Trace dynamic as every member but the tuples, even when the
          // element's static type isn't traced dynamically.
          ast_t* stripped = strip_tuple_members(swap);

          if(stripped != NULL)
          {
            ast_swap(swap, stripped);
            trace_dynamic(c, ctx, object, stripped, orig, tuple, next_block);
            ast_swap(stripped, swap);
            ast_free_unattached(stripped);
          }

          LLVMBuildBr(c->builder, next_block);
          LLVMMoveBasicBlockAfter(next_block, LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, next_block);

          // Only a field of a non-concrete type can hold a boxed tuple or a
          // boxed machine word.
          LLVMBasicBlockRef boxable_block = codegen_block(c, "");
          LLVMBuildCondBr(c->builder, is_null, boxable_block, skip_block);
          LLVMMoveBasicBlockAfter(boxable_block,
            LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, boxable_block);

          if(gentagged_has_any_taggable(c))
          {
            // A tagged pointer is never a tuple.
            LLVMValueRef is_tagged = gentagged_is_tagged(c, object);
            LLVMBasicBlockRef untagged_block = codegen_block(c, "");
            LLVMBuildCondBr(c->builder, is_tagged, skip_block, untagged_block);
            LLVMMoveBasicBlockAfter(untagged_block,
              LLVMGetInsertBlock(c->builder));
            LLVMPositionBuilderAtEnd(c->builder, untagged_block);
          }

          LLVMValueRef object_desc = gendesc_fetch(c, object);
          LLVMValueRef object_type_id = gendesc_typeid(c, object_desc);
          LLVMValueRef object_category = LLVMBuildAnd(c->builder,
            object_type_id, LLVMConstInt(c->i32, 3, false), "");
          LLVMValueRef is_box = LLVMBuildICmp(c->builder, LLVMIntEQ,
            object_category, LLVMConstInt(c->i32, 2, false), "");
          LLVMBasicBlockRef box_block = codegen_block(c, "");
          LLVMBasicBlockRef other_block = codegen_block(c, "");
          LLVMBuildCondBr(c->builder, is_box, box_block, other_block);

          // Any other object, such as a boxed machine word, is traced as
          // opaque, as a union traces an object that matched none of its
          // members.
          LLVMMoveBasicBlockAfter(other_block, LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, other_block);
          trace_unknown(c, ctx, object, PONY_TRACE_OPAQUE, orig);
          LLVMBuildBr(c->builder, skip_block);

          // A boxed tuple: trace the box, then its fields.
          LLVMMoveBasicBlockAfter(box_block, LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, box_block);
          trace_unknown(c, ctx, object, PONY_TRACE_OPAQUE, orig);
          join_fields[0] = gendesc_ptr_to_fields(c, object, object_desc);
          join_descs[0] = object_desc;
          join_from[0] = LLVMGetInsertBlock(c->builder);
          join_block = codegen_block(c, "");
          LLVMBuildBr(c->builder, join_block);
        } else {
          // Trace dynamic, even when the element's static type isn't traced
          // dynamically.
          trace_dynamic(c, ctx, object, swap, orig, tuple, next_block);
          LLVMBuildBr(c->builder, next_block);
          LLVMMoveBasicBlockAfter(next_block, LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, next_block);
          LLVMBuildBr(c->builder, skip_block);
        }

        if(may_be_inline)
        {
          // Field is an inline tuple.
          LLVMMoveBasicBlockAfter(inline_block,
            LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, inline_block);
          LLVMValueRef field_ptr = gendesc_fieldptr(c, ptr, field_info);

          // A boxed tuple traced as an interface or trait member, other than
          // as opaque, has its fields traced by its descriptor's trace
          // function. Do the same here.
          if(inline_tuple_readable(c->opt, swap, orig, tuple))
            trace_inline_tuple_fields(c, ctx, field_ptr, field_desc);

          if(tuple_member)
          {
            join_fields[1] = field_ptr;
            join_descs[1] = field_desc;
            join_from[1] = LLVMGetInsertBlock(c->builder);
            LLVMBuildBr(c->builder, join_block);
          } else {
            LLVMBuildBr(c->builder, skip_block);
          }
        }

        if(join_block != NULL)
        {
          LLVMMoveBasicBlockAfter(join_block, LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, join_block);
          LLVMValueRef fields = LLVMBuildPhi(c->builder, c->ptr, "");
          LLVMAddIncoming(fields, join_fields, join_from, 2);
          LLVMValueRef fields_desc = LLVMBuildPhi(c->builder, c->ptr, "");
          LLVMAddIncoming(fields_desc, join_descs, join_from, 2);
          trace_inline_tuple_members(c, ctx, fields, fields_desc, swap, orig,
            tuple);
          LLVMBuildBr(c->builder, skip_block);
        }

        // Restore (A, _) to (_, _).
        ast_swap(swap, dc_child);
        ast_free_unattached(swap);

        LLVMMoveBasicBlockAfter(skip_block, LLVMGetInsertBlock(c->builder));
        LLVMPositionBuilderAtEnd(c->builder, skip_block);
        break;
      }

      case TRACE_NULLABLE_POINTER:
      {
        // The value can be another of the union's tuple members, so this
        // element can hold another type. A struct has no descriptor in its
        // memory, so trace it only when the field's descriptor is this
        // NullablePointer's.
        LLVMValueRef field_info = gendesc_fieldinfo(c, desc, index);
        LLVMValueRef field_desc = gendesc_fielddesc(c, field_info);
        LLVMValueRef test = is_struct_desc(c, field_desc, child);

        LLVMBasicBlockRef trace_block = codegen_block(c, "");
        LLVMBasicBlockRef skip_block = codegen_block(c, "");
        LLVMBuildCondBr(c->builder, test, trace_block, skip_block);

        LLVMMoveBasicBlockAfter(trace_block, LLVMGetInsertBlock(c->builder));
        LLVMPositionBuilderAtEnd(c->builder, trace_block);
        LLVMValueRef object = gendesc_fieldload(c, ptr, field_info);
        gentrace(c, ctx, object, object, child, child);
        LLVMBuildBr(c->builder, skip_block);

        LLVMMoveBasicBlockAfter(skip_block, LLVMGetInsertBlock(c->builder));
        LLVMPositionBuilderAtEnd(c->builder, skip_block);
        break;
      }

      default: {}
    }

    index++;
    child = ast_sibling(child);
    dc_child = ast_sibling(dc_child);
  }

  // Restore the tuple type.
  if(in_tuple)
    ast_swap(dontcare, type);

  ast_free_unattached(dontcare);

  // Continue with other possible tracings.
  LLVMBuildBr(c->builder, is_false);
  LLVMMoveBasicBlockAfter(is_false, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, is_false);
}

static void trace_dynamic_nominal(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, ast_t* type, ast_t* orig, ast_t* tuple,
  LLVMBasicBlockRef next_block)
{
  pony_assert(ast_id(type) == TK_NOMINAL);

  // Skip if a primitive.
  ast_t* def = (ast_t*)ast_data(type);

  if(ast_id(def) == TK_PRIMITIVE)
    return;

  int mutability = trace_cap_nominal(c->opt, type, orig, tuple);
  // If we can't extract the element from the original type, there is no need to
  // trace the element.
  if(mutability == -1)
    return;

  token_id dst_cap = TK_TAG;
  switch(mutability)
  {
    case PONY_TRACE_MUTABLE:
      dst_cap = TK_ISO;
      break;

    case PONY_TRACE_IMMUTABLE:
      dst_cap = TK_VAL;
      break;

    default: {}
  }

  ast_t* dst_type = ast_dup(type);
  type_replace_cap(dst_type, dst_cap);
  if(type_eph(dst_type) == TK_EPHEMERAL)
    type_set_eph(dst_type, TK_NONE);

  // We aren't always this type. We need to check dynamically.
  LLVMBasicBlockRef is_false = codegen_block(c, "");

  if(gentagged_has_any_taggable(c))
  {
    // A tagged pointer is never a non-primitive nominal — skip it
    // before calling gendesc_fetch, which would dereference the tagged pointer.
    LLVMValueRef is_tagged = gentagged_is_tagged(c, object);
    LLVMBasicBlockRef not_tagged_block = codegen_block(c, "trace_not_tagged");
    LLVMBuildCondBr(c->builder, is_tagged, is_false, not_tagged_block);

    LLVMPositionBuilderAtEnd(c->builder, not_tagged_block);
  }

  LLVMValueRef desc = gendesc_fetch(c, object);
  LLVMValueRef test = gendesc_isnominal(c, desc, type);

  LLVMBasicBlockRef is_true = codegen_block(c, "");
  LLVMBuildCondBr(c->builder, test, is_true, is_false);

  // Trace as this type.
  LLVMPositionBuilderAtEnd(c->builder, is_true);
  gentrace(c, ctx, object, object, type, dst_type);

  ast_free_unattached(dst_type);

  // If we have traced as mut or val, we're done with this element. Otherwise,
  // continue tracing this as if the match had been unsuccessful.
  if(mutability != PONY_TRACE_OPAQUE)
    LLVMBuildBr(c->builder, next_block);
  else
    LLVMBuildBr(c->builder, is_false);

  // Carry on, whether we have traced or not.
  LLVMMoveBasicBlockAfter(is_false, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, is_false);
}

static void trace_dynamic(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  ast_t* type, ast_t* orig, ast_t* tuple, LLVMBasicBlockRef next_block)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      trace_dynamic_union_or_isect(c, ctx, object, type, orig, tuple,
        next_block);
      break;

    case TK_TUPLETYPE:
    {
      LLVMBasicBlockRef tuple_block;
      LLVMBasicBlockRef skip_block = NULL;

      if(gentagged_has_any_taggable(c))
      {
        // A tagged pointer is never a tuple — skip.
        LLVMValueRef is_tagged = gentagged_is_tagged(c, object);
        tuple_block = codegen_block(c, "trace_tuple");
        skip_block = codegen_block(c, "trace_skip_tuple");
        LLVMBuildCondBr(c->builder, is_tagged, skip_block, tuple_block);

        LLVMPositionBuilderAtEnd(c->builder, tuple_block);
      }

      // This is a boxed tuple. Trace the box, then handle the elements. The
      // value may also be any other type the enclosing type (orig) allows, so
      // choose between the routed and plain call by that type, not the
      // tuple's.
      trace_unknown(c, ctx, object, PONY_TRACE_OPAQUE, orig);

      LLVMValueRef desc = gendesc_fetch(c, object);
      LLVMValueRef ptr = gendesc_ptr_to_fields(c, object, desc);
      trace_dynamic_tuple(c, ctx, ptr, desc, type, orig, tuple);

      if(skip_block != NULL)
      {
        LLVMBuildBr(c->builder, skip_block);
        LLVMMoveBasicBlockAfter(skip_block, LLVMGetInsertBlock(c->builder));
        LLVMPositionBuilderAtEnd(c->builder, skip_block);
      }
      break;
    }

    case TK_NOMINAL:
      trace_dynamic_nominal(c, ctx, object, type, orig, tuple, next_block);
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        // Splice the unfolded form into the alias's position in its parent.
        // This keeps the tree attached so that downstream code (e.g.
        // trace_dynamic_tuple's ast_swap into the enclosing tuple context)
        // always sees a non-NULL parent.
        //
        // If the alias itself has no parent, the only way to get here is
        // gentrace's own top-level TRACE_DYNAMIC case below, which always
        // passes tuple == NULL, so trace_dynamic_tuple's in_tuple branch
        // never runs and the missing parent does not matter. Every other
        // caller of trace_dynamic passes an attached type, and the recursive
        // self-call below preserves that invariant.
        if(ast_parent(type) != NULL)
        {
          ast_swap(type, unfolded);
          trace_dynamic(c, ctx, object, unfolded, orig, tuple, next_block);
          ast_swap(unfolded, type);
        } else {
          pony_assert(tuple == NULL);
          trace_dynamic(c, ctx, object, unfolded, orig, tuple, next_block);
        }

        ast_free_unattached(unfolded);
      }
      break;
    }

    default: {}
  }
}

typedef struct trace_types_t
{
  ast_t* src;
  ast_t* dst;
  ast_t* src_unfolded;
  ast_t* dst_unfolded;
} trace_types_t;

static ast_t* unfold_alias(ast_t* type, ast_t** unfolded)
{
  *unfolded = NULL;

  if(ast_id(type) != TK_TYPEALIASREF)
    return type;

  *unfolded = typealias_unfold(type);
  return (*unfolded != NULL) ? *unfolded : type;
}

static void trace_types_init(trace_types_t* t, ast_t* src_type,
  ast_t* dst_type)
{
  t->src = unfold_alias(src_type, &t->src_unfolded);
  t->dst = unfold_alias(dst_type, &t->dst_unfolded);

  // gen_assign_cast unboxes a union or intersection value into the
  // destination tuple, so the traced value has the destination's type.
  if(((ast_id(t->src) == TK_UNIONTYPE) || (ast_id(t->src) == TK_ISECTTYPE)) &&
    (ast_id(t->dst) == TK_TUPLETYPE))
    t->src = t->dst;
}

static void trace_types_free(trace_types_t* t)
{
  if(t->src_unfolded != NULL)
    ast_free_unattached(t->src_unfolded);

  if(t->dst_unfolded != NULL)
    ast_free_unattached(t->dst_unfolded);
}

// The caller must unfold a top-level type alias in both types.
static trace_t trace_method_for(compile_t* c, ast_t* src_type, ast_t* dst_type)
{
  trace_t trace_method = trace_type(src_type, c);

  if(src_type != dst_type)
  {
    trace_method = trace_type_dst_cap(trace_method, trace_type(dst_type, c),
      src_type);
  }

  return trace_method;
}

// The caller must unfold a top-level type alias in both types.
static bool trace_needed(compile_t* c, ast_t* src_type, ast_t* dst_type)
{
  switch(trace_method_for(c, src_type, dst_type))
  {
    case TRACE_NONE:
      pony_assert(0);
      return false;

    case TRACE_MACHINE_WORD:
    {
      if(ast_id(dst_type) == TK_NOMINAL)
      {
        ast_t* def = (ast_t*)ast_data(dst_type);

        if(ast_id(def) == TK_PRIMITIVE)
          return false;
      }

      return true;
    }

    case TRACE_PRIMITIVE:
      return false;

    case TRACE_TUPLE:
    {
      pony_assert(ast_id(src_type) == TK_TUPLETYPE);
      pony_assert(ast_id(dst_type) == TK_TUPLETYPE);

      ast_t* src_child = ast_child(src_type);
      ast_t* dst_child = ast_child(dst_type);

      while((src_child != NULL) && (dst_child != NULL))
      {
        if(gentrace_needed(c, src_child, dst_child))
          return true;

        src_child = ast_sibling(src_child);
        dst_child = ast_sibling(dst_child);
      }

      pony_assert((src_child == NULL) && (dst_child == NULL));
      return false;
    }

    default:
      break;
  }

  return true;
}

bool gentrace_needed(compile_t* c, ast_t* src_type, ast_t* dst_type)
{
  trace_types_t t;
  trace_types_init(&t, src_type, dst_type);
  bool result = trace_needed(c, t.src, t.dst);
  trace_types_free(&t);
  return result;
}

void gentrace_prototype(compile_t* c, reach_type_t* t)
{
  switch(t->underlying)
  {
    case TK_CLASS:
    case TK_STRUCT:
    case TK_ACTOR:
    case TK_TUPLETYPE:
      break;

    default:
      return;
  }

  bool need_trace = false;

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    ast_t* field_type = t->fields[i].ast;
    if(gentrace_needed(c, field_type, field_type))
    {
      need_trace = true;
      break;
    }
  }

  if(!need_trace)
    return;

  ((compile_type_t*)t->c_type)->trace_fn = codegen_addfun(c,
    genname_trace(t->name, c->opt->strtab), c->trace_fn, true);
}

void gentrace(compile_t* c, LLVMValueRef ctx, LLVMValueRef src_value,
  LLVMValueRef dst_value, ast_t* src_type, ast_t* dst_type)
{
  trace_types_t t;
  trace_types_init(&t, src_type, dst_type);
  src_type = t.src;
  dst_type = t.dst;
  trace_t trace_method = trace_method_for(c, src_type, dst_type);

  switch(trace_method)
  {
    case TRACE_NONE:
      pony_assert(0);
      break;

    case TRACE_MACHINE_WORD:
    {
      bool boxed = true;

      if(ast_id(dst_type) == TK_NOMINAL)
      {
        ast_t* def = (ast_t*)ast_data(dst_type);
        if(ast_id(def) == TK_PRIMITIVE)
          boxed = false;
      }

      if(boxed)
      {
        if(gentagged_has_any_taggable(c))
        {
          // A tagged pointer has no heap object — skip tracing.
          LLVMValueRef is_tagged = gentagged_is_tagged(c, dst_value);
          LLVMBasicBlockRef trace_block = codegen_block(c, "trace_heap_box");
          LLVMBasicBlockRef skip_block = codegen_block(c, "trace_skip_tag");
          LLVMBuildCondBr(c->builder, is_tagged, skip_block, trace_block);

          LLVMPositionBuilderAtEnd(c->builder, trace_block);
          trace_known(c, ctx, dst_value, src_type, PONY_TRACE_IMMUTABLE);
          LLVMBuildBr(c->builder, skip_block);

          LLVMMoveBasicBlockAfter(skip_block, LLVMGetInsertBlock(c->builder));
          LLVMPositionBuilderAtEnd(c->builder, skip_block);
        }
        else
        {
          trace_known(c, ctx, dst_value, src_type, PONY_TRACE_IMMUTABLE);
        }
      }

      break;
    }

    case TRACE_PRIMITIVE:
      break;

    case TRACE_NULLABLE_POINTER:
      trace_nullable_pointer(c, ctx, dst_value, src_type);
      break;

    case TRACE_VAL_KNOWN:
      trace_known(c, ctx, dst_value, src_type, PONY_TRACE_IMMUTABLE);
      break;

    case TRACE_VAL_UNKNOWN:
      trace_unknown(c, ctx, dst_value, PONY_TRACE_IMMUTABLE, src_type);
      break;

    case TRACE_MUT_KNOWN:
      trace_known(c, ctx, dst_value, src_type, PONY_TRACE_MUTABLE);
      break;

    case TRACE_MUT_UNKNOWN:
      trace_unknown(c, ctx, dst_value, PONY_TRACE_MUTABLE, src_type);
      break;

    case TRACE_TAG_KNOWN:
      trace_known(c, ctx, dst_value, src_type, PONY_TRACE_OPAQUE);
      break;

    case TRACE_TAG_UNKNOWN:
      trace_unknown(c, ctx, dst_value, PONY_TRACE_OPAQUE, src_type);
      break;

    case TRACE_STATIC:
      trace_static(c, ctx, dst_value, src_type, dst_type);
      break;

    case TRACE_DYNAMIC:
    {
      LLVMBasicBlockRef next_block = codegen_block(c, "");
      trace_dynamic(c, ctx, dst_value, src_type, dst_type, NULL, next_block);
      LLVMBuildBr(c->builder, next_block);
      LLVMMoveBasicBlockAfter(next_block, LLVMGetInsertBlock(c->builder));
      LLVMPositionBuilderAtEnd(c->builder, next_block);
      break;
    }

    case TRACE_TUPLE:
      trace_tuple(c, ctx, src_value, dst_value, src_type, dst_type);
      break;
  }

  trace_types_free(&t);
}
