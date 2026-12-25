#include "gentrace.h"
#include "gencall.h"
#include "gendesc.h"
#include "genexpr.h"
#include "genfun.h"
#include "genname.h"
#include "gentagged.h"
#include "genprim.h"
#include "tracemode.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/matchtype.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../../libponyrt/gc/embedflags.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
  TRACE_DYNAMIC,
  TRACE_TUPLE
} trace_t;

/**
 * type: The type of the element being traced.
 *
 * orig: The top level type being traced, consumed: the trace probes what
 * code can extract from it.
 *
 * tuple: This begins as NULL. If we trace through a tuple, this becomes a
 * tuple of "don't care" of the right cardinality, with the element of the
 * tuple being tested substituted into the right place. In other words, (A, B)
 * becomes the tuple (A, _) when tracing the first element, and (_, B) when
 * tracing the second element. The data of each "don't care" is the type it
 * replaces (see with_sibling_types).
 */
static void trace_dynamic(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  ast_t* type, ast_t* orig, ast_t* tuple,
  LLVMBasicBlockRef next_block);

static bool holder_may_hold_box(compile_t* c, ast_t* type);
static bool holder_may_hold_traced_box(compile_t* c, ast_t* type);
static LLVMValueRef call_trace_box(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef box, LLVMValueRef key);

// Whether the program takes the fallback: reach->any_typeargs_differ is set
// when two types are one type at run time and the type checker doesn't treat
// them as equivalent. They differ in a ^, such as G[String iso] and
// G[String iso^] (#8005), or comparing them takes the type checker too many
// steps. Such a program keeps tuple trace functions, and its holders test
// values against each member (trace_by_members) and trace intersections by
// parts.
//
// TODO(#8086): remove this and trace_by_members, with everything that only
// trace_by_members reaches, here and in matchtype.c, and compile_t's
// traced_type.
static bool takes_fallback(compile_t* c)
{
  return c->reach->any_typeargs_differ;
}

static trace_t trace_type(ast_t* type, compile_t* c);
static void call_tuple_walk_fields(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef fields, LLVMValueRef desc, int mode);
static LLVMValueRef trace_as_fun(compile_t* c, int mode, bool routed);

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
    }
  }

  return trace;
}

// The trace for an intersection from its parts' traces: a val part makes it
// val, then a ref or box part makes it mutable, then a tag part makes it tag.
// This is how the trace for an intersection was chosen before trace_isect_cap,
// kept for programs where holders keep testing each member (see
// takes_fallback).
static trace_t isect_trace_by_parts(ast_t* type, compile_t* c)
{
  trace_t trace = TRACE_DYNAMIC;
  bool dynamic = false;

  for(ast_t* child = ast_child(type);
    child != NULL;
    child = ast_sibling(child))
  {
    switch(trace_type(child, c))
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
    }
  }

  if(dynamic)
    return TRACE_DYNAMIC;

  return trace;
}

static trace_t trace_type_isect(ast_t* type, compile_t* c)
{
  if(takes_fallback(c))
    return isect_trace_by_parts(type, c);

  bool dynamic = false;

  for(ast_t* child = ast_child(type);
    child != NULL;
    child = ast_sibling(child))
  {
    switch(trace_type(child, c))
    {
      case TRACE_NONE:
      case TRACE_NULLABLE_POINTER:
        // Can't be in an isect.
        pony_assert(0);
        return TRACE_NONE;

      case TRACE_PRIMITIVE:
        return TRACE_PRIMITIVE;

      case TRACE_DYNAMIC:
      case TRACE_TUPLE:
        dynamic = true;
        break;

      default: {}
    }
  }

  // If any member is traced through each value's descriptor, trace the
  // intersection that way too.
  if(dynamic)
    return TRACE_DYNAMIC;

  // Distributing an intersection over a union part can give union members
  // with different capabilities, so no one capability describes the type.
  if(trace_isect_has_union_part(type))
    return TRACE_DYNAMIC;

  switch(trace_member_cap(type))
  {
    case TK_TAG:
      return TRACE_TAG_UNKNOWN;

    case TK_VAL:
      return TRACE_VAL_UNKNOWN;

    default: {}
  }

  return TRACE_MUT_UNKNOWN;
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

static bool stronger_mode(int a, int b);

static ast_t* unfold_alias(ast_t* type, ast_t** unfolded);

// Traces the target of the NullablePointer at object, whose type is type, if
// it isn't null, with the capability that trace_nullable_target_cap gives, and
// a nested NullablePointer's target the same way.
//
// With no_weaker, a target is never traced as immutable when its own
// capability gives a mutable trace. The trace that tests a value against each
// member of its holder in turn, trace_by_members, traces a boxed tuple's
// element once for each tuple member of a union, and the first trace that
// isn't opaque sets the struct's mode, so an immutable trace from one member
// could win over a mutable one from another. An opaque trace never sets it,
// so a tag NullablePointer's target is traced opaquely, though a non-tag
// NullablePointer element of another member still traces it.
static void trace_nullable_pointer_target(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, ast_t* type, bool no_weaker)
{
  ast_t* unfolded_type;
  type = unfold_alias(type, &unfolded_type);
  pony_assert(ast_id(type) == TK_NOMINAL);

  ast_t* unfolded;
  ast_t* elem = unfold_alias(ast_child(ast_childidx(type, 2)), &unfolded);
  pony_assert(ast_id(elem) == TK_NOMINAL);

  token_id own = cap_single(elem);
  token_id cap = trace_nullable_target_cap(cap_single(type), own);
  int mode = trace_cap_mode(cap);

  if(no_weaker && (mode != PONY_TRACE_OPAQUE) &&
    stronger_mode(trace_cap_mode(own), mode))
    cap = own;

  ast_t* target = replace_cap_and_ephemeral(elem, cap, TK_NONE);

  LLVMValueRef test = LLVMBuildIsNull(c->builder, object, "");
  LLVMBasicBlockRef is_false = codegen_block(c, "");
  LLVMBasicBlockRef is_true = codegen_block(c, "");
  LLVMBuildCondBr(c->builder, test, is_true, is_false);

  LLVMPositionBuilderAtEnd(c->builder, is_false);

  // A NullablePointer's value is its target's address, so a nested one's
  // target is at the same address.
  if(no_weaker && is_nullable_pointer(target))
    trace_nullable_pointer_target(c, ctx, object, target, true);
  else
    gentrace(c, ctx, object, target);

  LLVMBuildBr(c->builder, is_true);

  LLVMMoveBasicBlockAfter(is_true, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, is_true);
  ast_free_unattached(target);

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  if(unfolded_type != NULL)
    ast_free_unattached(unfolded_type);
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

static void trace_unknown_mode(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, int mode, bool routed)
{
  LLVMValueRef args[3];
  args[0] = ctx;
  args[1] = object;
  args[2] = LLVMConstInt(c->i32, mode, false);
  gencall_runtime(c,
    routed ? "pony_traceunknown_routed" : "pony_traceunknown", args, 3, "");
}

static void trace_unknown(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  int mutability, ast_t* type)
{
  // Only a trace that can reach a type sharing an address with an object of
  // another type needs the runtime to check the object's descriptor for
  // PONY_EMBED_ROUTED.
  trace_unknown_mode(c, ctx, object, mutability, may_be_routed(c, type));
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

// While a union or intersection member is traced or probed, it stands in for
// the compound type in the tuple pattern.
static ast_t* member_standin_begin(ast_t* compound, ast_t* member)
{
  ast_t* standin = ast_dup(member);
  ast_swap(compound, standin);
  return standin;
}

static void member_standin_end(ast_t* compound, ast_t* standin)
{
  ast_swap(standin, compound);
  ast_free_unattached(standin);
}

#define TRACE_MODE_COUNT (PONY_TRACE_OPAQUE + 1)

pony_static_assert((PONY_TRACE_MUTABLE == 0) &&
  (PONY_TRACE_IMMUTABLE == 1) && (PONY_TRACE_OPAQUE == 2),
  "trace modes are ordered from the one that traces the most");

// Whether code can extract a value with the capability cap.
typedef bool (*extractable_fn)(token_id cap, void* data);

// Whether cap is trn, ref or box: code that can read a value held with cap
// reads it as box.
static bool is_box_family(token_id cap)
{
  return (cap == TK_TRN) || (cap == TK_REF) || (cap == TK_BOX);
}

// Whether type is written trn, ref or box, not as an alias. Such a type in a
// tuple pattern gets the mutable trace without a probe, because the probes
// can reject a read that code makes with narrower types for the sibling
// elements. A trn! is probed: its object can be another actor's object held as
// a tag member. TODO(#8005): remove this with the trace_by_members fallback.
static bool unprobed_in_tuples(ast_t* type)
{
  return (type_eph(type) != TK_ALIASED) && is_box_family(cap_single(type));
}

// The trace mode for a value held with the capability cap. For a trn, ref or
// box value, probes box, which gives the mutable mode. Otherwise probes iso
// when cap is iso, then val unless cap is tag. Then probes tag. Returns the
// mode for the first capability that code can extract the value with, or -1
// if code can't extract it with any of them.
static int probe_trace_mode(token_id cap, extractable_fn extractable,
  void* data)
{
  if(is_box_family(cap))
  {
    // Code that can read a trn, ref or box value as box reads fields that no
    // other actor changes: the object is this actor's, or a val. When code
    // can't read it as box, the same object can be another actor's object held
    // as a tag member, so the probe falls through to tag.
    if(extractable(TK_BOX, data))
      return PONY_TRACE_MUTABLE;
  } else {
    pony_assert((cap == TK_ISO) || (cap == TK_VAL) || (cap == TK_TAG));

    if((cap == TK_ISO) && extractable(TK_ISO, data))
      return PONY_TRACE_MUTABLE;

    if((cap != TK_TAG) && extractable(TK_VAL, data))
      return PONY_TRACE_IMMUTABLE;
  }

  if(extractable(TK_TAG, data))
    return PONY_TRACE_OPAQUE;

  return -1;
}

static bool is_interface_or_trait(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) && !is_known(type);
}

// Reports, once for each traced type, that its trace mode rests on a pair of
// types whose check stopped before it decided.
static void report_undecided_trace(compile_t* c, match_indet_t* indet)
{
  ast_t* type = c->traced_type;
  errorframe_t frame = NULL;
  ast_error_frame(&frame, type,
    "the compiler can't decide how to trace a value of this type for garbage "
    "collection: a check of its types stopped before it decided");
  ast_error_frame(&frame, type, "type to trace: %s",
    ast_print_type(type, c->opt->strtab));
  matchtype_note_indet(&frame, type, indet, c->opt);
  ast_error_frame(&frame, type,
    "the compiler makes this check only in some programs: when a generic type "
    "is used with type arguments that differ only in ^, such as G[C iso] and "
    "G[C iso^], and when it can't decide whether two type arguments are the "
    "same. Using the same type argument in each place avoids the check");
  matchtype_note_stopped(&frame, type, STOPPED_COMPARE, indet->operand,
    indet->pattern, c->opt);
  codegen_hold_report(c, REPORT_TRACE, type, NULL, NULL, &frame);
}

// A "don't care" for the element type elem, which must outlive it.
static ast_t* dont_care_for(ast_t* elem)
{
  ast_t* dontcare = ast_from(elem, TK_DONTCARETYPE);
  ast_setdata(dontcare, elem);
  return dontcare;
}

static void fill_sibling_types(ast_t* tuple)
{
  for(ast_t* child = ast_child(tuple); child != NULL;
    child = ast_sibling(child))
  {
    if(ast_id(child) == TK_TUPLETYPE)
    {
      fill_sibling_types(child);
    } else if((ast_id(child) == TK_DONTCARETYPE) &&
      (ast_data(child) != NULL)) {
      ast_replace(&child, ast_dup((ast_t*)ast_data(child)));
    }
  }
}

// A copy of pattern with the types that its "don't care" elements stand for.
static ast_t* with_sibling_types(ast_t* pattern)
{
  ast_t* full = ast_dup(pattern);

  if(ast_id(full) == TK_TUPLETYPE)
    fill_sibling_types(full);

  return full;
}

// Whether code can extract pattern from orig, by either of two probes:
//
// - With the sibling elements of a tuple pattern as "don't care", and with
//   subtype checks (see is_extractable_subtype_only).
// - With the types of the sibling elements, and with could_overlap. A
//   sibling's type can rule out a tuple member of orig that denies the
//   element, so code can take out an element that the first probe rejects.
//
// Code can match with narrower types than orig holds, so an answer of no from
// one probe doesn't prove that code can't extract the element. A trace mode
// chosen from an answer that rests on a check that stopped before it decided
// could trace too little or read another actor's fields, so such an answer is
// a compile error.
static bool probe_extractable(compile_t* c, ast_t* orig, ast_t* pattern)
{
  bool r =
    is_extractable_subtype_only(orig, pattern, c->opt) == MATCHTYPE_ACCEPT;
  ast_t* full = with_sibling_types(pattern);
  match_indet_t indet = {false, NULL, NULL};

  if(is_extractable(orig, full, &indet, c->opt) == MATCHTYPE_ACCEPT)
    r = true;

  if(indet.set)
    report_undecided_trace(c, &indet);

  match_indet_clear(&indet);
  ast_free_unattached(full);
  return r;
}

typedef struct nominal_probe_t
{
  compile_t* c;
  ast_t* type;
  ast_t* orig;
  ast_t* match_type;
} nominal_probe_t;

static bool nominal_extractable(token_id cap, void* data)
{
  nominal_probe_t* p = (nominal_probe_t*)data;
  type_replace_cap(p->type, cap);
  return probe_extractable(p->c, p->orig, p->match_type);
}

static int trace_cap_nominal_probe(compile_t* c, ast_t* type, ast_t* orig,
  ast_t* match_type)
{
  pony_assert(ast_id(type) == TK_NOMINAL);

  // match_type is type itself unless type is an element of a tuple pattern.
  if((match_type != type) && unprobed_in_tuples(type))
    return PONY_TRACE_MUTABLE;

  // This probe runs after reachability, on a copy that only it uses, so it
  // replaces the capability rather than recording changes. An iso! or trn!
  // member is probed as tag or box: its object can be a live iso or trn.
  token_id orig_cap = cap_single(type);
  type_replace_cap(type, orig_cap);

  // The probe tests the pattern without ephemerality. The trace probes the
  // consumed holder type on both the sending and the receiving side.
  type_set_eph(type, TK_NONE);

  nominal_probe_t p = {c, type, orig, match_type};
  return probe_trace_mode(orig_cap, nominal_extractable, &p);
}

static int trace_cap_nominal(compile_t* c, ast_t* type, ast_t* orig,
  ast_t* tuple)
{
  pony_assert(ast_id(type) == TK_NOMINAL);

  ast_t* match_type = (tuple == NULL) ? type : tuple;
  ast_t* match_type_dup = ast_dup(match_type);
  ast_t* type_dup = find_dup(match_type, match_type_dup, type);
  pony_assert(type_dup != NULL);

  int ret = trace_cap_nominal_probe(c, type_dup, orig, match_type_dup);

  ast_free_unattached(match_type_dup);
  return ret;
}

static bool always_extractable(token_id cap, void* data)
{
  (void)cap;
  (void)data;
  return true;
}

// Whether trace mode a is stronger than trace mode b: it traces more of the
// object. -1, for a value that code can't extract at all, is the weakest.
static bool stronger_mode(int a, int b)
{
  if(a < 0)
    return false;

  return (b < 0) || (a < b);
}

// Whether code can extract pattern from orig, with pattern standing in for type
// in the tuple pattern if there is one.
static bool extractable_as(compile_t* c, ast_t* type, ast_t* pattern,
  ast_t* orig, ast_t* tuple)
{
  if(tuple == NULL)
    return probe_extractable(c, orig, pattern);

  ast_t* standin = member_standin_begin(type, pattern);
  bool r = probe_extractable(c, orig, tuple);
  member_standin_end(type, standin);
  return r;
}

// The trace mode for an object of the class type sub held as the abstract type
// in the tuple pattern if there is one.
static int class_trace_mode(compile_t* c, ast_t* sub, ast_t* type,
  ast_t* orig, ast_t* tuple)
{
  // The run-time type stands in for type with the capability of type's alias.
  // It stays an alias when type is one, so that in a tuple pattern it is
  // probed as type is.
  token_id eph = (type_eph(type) == TK_ALIASED) ? TK_ALIASED : TK_NONE;
  ast_t* probe = replace_cap_and_ephemeral(sub, cap_single(type), eph);
  int mode;

  if(tuple == NULL)
  {
    mode = trace_cap_nominal(c, probe, orig, NULL);
  } else {
    ast_t* standin = member_standin_begin(type, probe);
    mode = trace_cap_nominal(c, standin, orig, tuple);
    member_standin_end(type, standin);
  }

  ast_free_unattached(probe);
  return mode;
}

typedef struct tuple_probe_t
{
  compile_t* c;
  reach_type_t* sub;
  ast_t* type;
  ast_t* orig;
  ast_t* tuple;
} tuple_probe_t;

// Whether code can extract any one element of a tuple of the type sub, with
// the capability cap, when the tuple is held as the abstract type in the tuple
// pattern. A match on a boxed tuple doesn't test the capabilities its elements
// had when it was built, so the probe lifts every element to cap.
static bool tuple_element_extractable(token_id cap, void* data)
{
  tuple_probe_t* p = (tuple_probe_t*)data;
  ast_t* lifted = replace_cap_and_ephemeral(p->sub->ast, cap, TK_NONE);
  size_t count = ast_childcount(lifted);
  bool r = false;

  for(size_t i = 0; (i < count) && !r; i++)
  {
    ast_t* pattern = ast_from(lifted, TK_TUPLETYPE);
    size_t j = 0;

    for(ast_t* child = ast_child(lifted);
      child != NULL;
      child = ast_sibling(child))
    {
      if(j == i)
        ast_append(pattern, ast_dup(child));
      else
        ast_append(pattern, dont_care_for(child));

      j++;
    }

    r = extractable_as(p->c, p->type, pattern, p->orig, p->tuple);
    ast_free_unattached(pattern);
  }

  ast_free_unattached(lifted);
  return r;
}

// The trace mode for a boxed or inline tuple of the type sub held as the
// abstract type in the tuple pattern if there is one.
static int tuple_trace_mode(compile_t* c, reach_type_t* sub, ast_t* type,
  ast_t* orig, ast_t* tuple)
{
  tuple_probe_t p = {c, sub, type, orig, tuple};
  return probe_trace_mode(cap_single(type), tuple_element_extractable, &p);
}

static void trace_dynamic_tuple(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type, ast_t* orig, ast_t* tuple);

// Run-time types and the trace mode for each. by_descriptor is true when the
// abstract type is trn, ref, box or trn!. Code that can read a tuple held as
// such a type reads each element with the capability it had when the tuple was
// built. So a tuple with a stronger mode is traced through its descriptor,
// which traces each element with that capability, and not element by element.
typedef struct subtype_modes_t
{
  reach_type_t** types;
  int* modes;
  size_t count;
  size_t alloc;
  bool by_descriptor;
} subtype_modes_t;

static void subtype_modes_push(subtype_modes_t* s, reach_type_t* t, int mode)
{
  if(s->count == s->alloc)
  {
    size_t alloc = (s->alloc == 0) ? 8 : (s->alloc * 2);
    s->types = (reach_type_t**)ponyint_pool_realloc_size(
      s->alloc * sizeof(reach_type_t*), alloc * sizeof(reach_type_t*),
      s->types);
    s->modes = (int*)ponyint_pool_realloc_size(s->alloc * sizeof(int),
      alloc * sizeof(int), s->modes);
    s->alloc = alloc;
  }

  s->types[s->count] = t;
  s->modes[s->count] = mode;
  s->count++;
}

static void subtype_modes_free(subtype_modes_t* s)
{
  if(s->alloc > 0)
  {
    ponyint_pool_free_size(s->alloc * sizeof(reach_type_t*), s->types);
    ponyint_pool_free_size(s->alloc * sizeof(int), s->modes);
  }
}

// Puts a ^ on each `iso` and `trn` type inside the type arguments of each
// nominal in type.
static void add_inner_ephemerals(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* changed = reach_with_inner_ephemerality(type, TK_EPHEMERAL);

      if(changed != NULL)
        ast_replace(&type, changed);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* next = ast_sibling(child);
        add_inner_ephemerals(child);
        child = next;
      }
      return;
    }

    default: {}
  }
}

// Counts the types with a ^ inside the type arguments of the nominals in type,
// in *count. Takes the ^ off those whose bit isn't in keep.
static void keep_inner_ephemerals(ast_t* type, bool inside, uint32_t keep,
  size_t* count)
{
  if(ast_id(type) == TK_NOMINAL)
  {
    if(inside && (type_eph(type) == TK_EPHEMERAL))
    {
      if((*count < 32) && ((keep & ((uint32_t)1 << *count)) == 0))
        type_set_eph(type, TK_NONE);

      (*count)++;
    }

    inside = true;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    keep_inner_ephemerals(child, inside, keep, count);
}

// The most types that can have a ^ or not in the forms of a holder that
// deciding_form checks. Each one doubles the number of forms.
#define MAX_HOLDER_EPHEMERALS 4

typedef struct deciding_form_t
{
  // The type that decides how to trace the object.
  ast_t* form;

  // Whether two of the types that the object can have disagree.
  bool conflict;
} deciding_form_t;

// Joins the mode of form, held by orig as type, with *mode. Returns false if
// they disagree. A type that orig can't hold has no mode, and agrees with any.
static bool join_mode(compile_t* c, int* mode, ast_t* form, ast_t* type,
  ast_t* orig)
{
  int m = class_trace_mode(c, form, type, orig, NULL);

  if((m >= 0) && (*mode >= 0) && (m != *mode))
    return false;

  if(m >= 0)
    *mode = m;

  return true;
}

// An object of the class sub can have any of several types that differ only in
// ^ inside them: they share a descriptor. This finds the one that decides how
// to trace the object when orig holds it as type.
//
// If the types that orig can hold need the same trace, it's one of those. If
// not, it's sub->ast. For example, (T0[X iso] tag | T[X iso^] box) can hold
// another actor's C[X iso] as a tag, and this actor's C[X iso^] as a box. The
// trace can't tell them apart (#8005). With the stronger mode, it could walk
// another actor's object while that actor changes it.
//
// Orig can be the type of a field in a generic type. That has several forms
// too, and one trace function, which is made for one of them. So all forms of
// orig have to agree. If it has too many to check, that counts as a conflict.
// And if orig can't hold any type that reach found, the forms of sub with every
// ^ and with none are tried.
static deciding_form_t deciding_form(compile_t* c, reach_type_t* sub,
  ast_t* type, ast_t* orig)
{
  pony_assert(sub->underlying == TK_CLASS);

  // The parent lets add_inner_ephemerals replace the whole type.
  ast_t* parent = ast_from(orig, TK_TUPLETYPE);
  ast_append(parent, ast_dup(orig));
  add_inner_ephemerals(ast_child(parent));
  ast_t* every = ast_child(parent);
  size_t ephemerals = 0;
  keep_inner_ephemerals(every, false, UINT32_MAX, &ephemerals);

  deciding_form_t r = {NULL, ephemerals > MAX_HOLDER_EPHEMERALS};
  int mode = -1;
  reach_spelling_t made[2] = {{sub->ast_plain, NULL, &made[1]},
    {sub->ast_ephemeral, NULL, NULL}};
  reach_spelling_t found = {sub->ast, NULL, sub->spellings};
  reach_spelling_t* lists[2] = {&found, &made[0]};

  for(int i = 0; (i < 2) && (r.form == NULL) && !r.conflict; i++)
  {
    for(reach_spelling_t* f = lists[i]; (f != NULL) && !r.conflict;
      f = f->next)
    {
      if(f->ast == NULL)
        continue;

      if((r.form == NULL) &&
        (class_trace_mode(c, f->ast, type, orig, NULL) >= 0))
        r.form = f->ast;

      r.conflict = !join_mode(c, &mode, f->ast, type, orig);

      for(uint32_t keep = 0; (keep < ((uint32_t)1 << ephemerals)) &&
        !r.conflict; keep++)
      {
        ast_t* holder = ast_dup(every);
        size_t n = 0;
        keep_inner_ephemerals(holder, false, keep, &n);
        r.conflict = !join_mode(c, &mode, f->ast, type, holder);
        ast_free_unattached(holder);
      }
    }
  }

  if((r.form == NULL) || r.conflict)
    r.form = sub->ast;

  ast_free_unattached(parent);
  return r;
}

// Whether a reachable run-time type of the abstract type, held in the tuple
// pattern if there is one, has a stronger trace mode than mutability, the
// mode for type itself. Code can extract a run-time type where it can't
// extract type, because the run-time type can rule out the other members of
// orig. For example, code can't match a U val out of a (T tag | U val),
// because a class can provide both T and U, but it can match out a class C
// for which the match check proves that no value is both a C and a T.
//
// If so, adds to s every run-time type of type, with its mode, and returns
// true. With stronger_tuples_only, probes only the tuple types and adds only
// those with a stronger mode.
static bool add_subtype_modes(compile_t* c, subtype_modes_t* s, ast_t* type,
  ast_t* orig, ast_t* tuple, int mutability, bool stronger_tuples_only)
{
  pony_assert(ast_id(type) == TK_NOMINAL);
  pony_assert(s->count == 0);

  // No run-time type can have a stronger mode when type is concrete, when code
  // can't extract type even as tag, or when type's capability allows no mode
  // stronger than mutability.
  token_id cap = cap_single(type);

  if(is_known(type) || (mutability < 0) || !stronger_mode(
    probe_trace_mode(cap, always_extractable, NULL), mutability))
    return false;

  s->by_descriptor = is_box_family(cap);

  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if(t == NULL)
    return false;

  bool stronger = false;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    // Actors and primitives keep mutability. An actor is always traced as tag,
    // and a primitive, including a boxed machine word, references nothing.
    int mode = mutability;

    if(sub->underlying == TK_TUPLETYPE)
    {
      mode = tuple_trace_mode(c, sub, type, orig, tuple);
    } else if((sub->underlying == TK_CLASS) && !stronger_tuples_only) {
      // In a tuple, sub->ast decides. The modes don't show if two types in it
      // conflict: they're for the tuple type, and not for one element.
      ast_t* form = (tuple == NULL) ?
        deciding_form(c, sub, type, orig).form : sub->ast;
      mode = class_trace_mode(c, form, type, orig, tuple);
    }

    if(stronger_mode(mode, mutability))
      stronger = true;
    else
      mode = mutability;

    if(!stronger_tuples_only || (mode != mutability))
      subtype_modes_push(s, sub, mode);
  }

  if(!stronger)
    s->count = 0;

  return stronger;
}

// Whether the entry i in s, which add_subtype_modes filled for a type with the
// trace mode mutability, is a tuple type with a stronger mode that isn't traced
// by its descriptor. Such a tuple's elements are traced one at a time, each as
// code can extract it.
static bool traces_tuple_elements(subtype_modes_t* s, size_t i, int mutability)
{
  return !s->by_descriptor && (s->types[i]->underlying == TK_TUPLETYPE) &&
    stronger_mode(s->modes[i], mutability);
}

// Traces the elements of a tuple of the type sub, at fields and described by
// desc. mode is the tuple's trace mode. The elements are lifted to iso when
// mode is PONY_TRACE_MUTABLE, and to val otherwise. Each element is traced as
// it is when a tuple of the lifted type is held as orig, with the lifted tuple
// standing in for type in the tuple pattern if there is one.
static void trace_tuple_elements(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef fields, LLVMValueRef desc, reach_type_t* sub, int mode,
  ast_t* type, ast_t* orig, ast_t* tuple)
{
  pony_assert((mode == PONY_TRACE_MUTABLE) || (mode == PONY_TRACE_IMMUTABLE));
  token_id cap = (mode == PONY_TRACE_MUTABLE) ? TK_ISO : TK_VAL;
  ast_t* lifted = replace_cap_and_ephemeral(sub->ast, cap, TK_NONE);

  if(tuple == NULL)
  {
    trace_dynamic_tuple(c, ctx, fields, desc, lifted, orig, NULL);
  } else {
    ast_t* standin = member_standin_begin(type, lifted);
    trace_dynamic_tuple(c, ctx, fields, desc, standin, orig, tuple);
    member_standin_end(type, standin);
  }

  ast_free_unattached(lifted);
}

// Traces object, held as the abstract type in the tuple pattern if there is
// one and described by desc, with the mode for its run-time type when that
// mode is stronger than mutability, the mode for type. Each block that traces
// with a stronger mode then branches to next_block. The object's type must
// provide type, so that its type id is one of the run-time types of type.
//
// Returns true, with the builder positioned where the trace with mutability
// goes, when some run-time type still needs that trace. Otherwise returns
// false.
static bool trace_stronger_subtypes(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, LLVMValueRef desc, ast_t* type, ast_t* orig,
  ast_t* tuple, int mutability, LLVMBasicBlockRef next_block)
{
  subtype_modes_t s = {NULL, NULL, 0, 0, false};

  if(!add_subtype_modes(c, &s, type, orig, tuple, mutability, false))
  {
    subtype_modes_free(&s);
    return true;
  }

  // s holds every run-time type of type, so the default can be the most
  // common mode among the types not traced element by element.
  int other_mode = mutability;
  size_t counts[TRACE_MODE_COUNT] = {0};

  for(size_t i = 0; i < s.count; i++)
  {
    if(!traces_tuple_elements(&s, i, mutability))
      counts[s.modes[i]]++;
  }

  for(int m = 0; m < TRACE_MODE_COUNT; m++)
  {
    if(counts[m] > counts[other_mode])
      other_mode = m;
  }

  LLVMBasicBlockRef blocks[TRACE_MODE_COUNT] = {NULL};
  blocks[other_mode] = codegen_block(c, "");
  size_t cases = 0;

  for(size_t i = 0; i < s.count; i++)
  {
    if(traces_tuple_elements(&s, i, mutability) || (s.modes[i] != other_mode))
      cases++;
  }

  LLVMValueRef sw = NULL;

  if(cases > 0)
  {
    sw = LLVMBuildSwitch(c->builder, gendesc_typeid(c, desc),
      blocks[other_mode], (unsigned)cases);
  } else {
    LLVMBuildBr(c->builder, blocks[other_mode]);
  }

  for(size_t i = 0; i < s.count; i++)
  {
    int m = s.modes[i];
    LLVMValueRef id = LLVMConstInt(c->i32, s.types[i]->type_id, false);

    if(traces_tuple_elements(&s, i, mutability))
    {
      LLVMBasicBlockRef tuple_block = codegen_block(c, "");
      LLVMAddCase(sw, id, tuple_block);
      LLVMBasicBlockRef current = LLVMGetInsertBlock(c->builder);
      LLVMMoveBasicBlockAfter(tuple_block, current);
      LLVMPositionBuilderAtEnd(c->builder, tuple_block);
      trace_unknown(c, ctx, object, PONY_TRACE_OPAQUE, orig);
      LLVMValueRef fields = gendesc_ptr_to_fields(c, object, desc);
      trace_tuple_elements(c, ctx, fields, desc, s.types[i], m, type, orig,
        tuple);
      LLVMBuildBr(c->builder, next_block);
      LLVMPositionBuilderAtEnd(c->builder, current);
      continue;
    }

    if(m == other_mode)
      continue;

    if(blocks[m] == NULL)
      blocks[m] = codegen_block(c, "");

    LLVMAddCase(sw, id, blocks[m]);
  }

  for(int m = 0; m < TRACE_MODE_COUNT; m++)
  {
    if((blocks[m] == NULL) || (m == mutability))
      continue;

    LLVMMoveBasicBlockAfter(blocks[m], LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, blocks[m]);
    trace_unknown(c, ctx, object, m, type);
    LLVMBuildBr(c->builder, next_block);
  }

  bool base_needed = blocks[mutability] != NULL;

  if(base_needed)
  {
    LLVMMoveBasicBlockAfter(blocks[mutability],
      LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, blocks[mutability]);
  }

  subtype_modes_free(&s);
  return base_needed;
}

static void gentrace_site(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* holder, bool send);

static LLVMValueRef holder_trace_fun(compile_t* c, ast_t* type);

// Traces `value`, a tuple of the type `type`. type_use_storage replaced the
// union `members` with that type. Its elements don't say which ones belong
// together, so the trace function of the union tests at run time which members
// the value matches.
static void trace_stored_union(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef value, ast_t* type, ast_t* members)
{
  if(!gentrace_needed(c, type))
    return;

  reach_type_t* t = reach_type(c->reach, type, c->opt);
  pony_assert(t != NULL);
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  value = gen_assign_cast(c, c_t->mem_type, value, type);

  LLVMBasicBlockRef block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef entry = LLVMGetEntryBasicBlock(codegen_fun(c));
  LLVMValueRef first = LLVMGetFirstInstruction(entry);

  if(first != NULL)
    LLVMPositionBuilderBefore(c->builder, first);
  else
    LLVMPositionBuilderAtEnd(c->builder, entry);

  LLVMValueRef slot = LLVMBuildAlloca(c->builder, c_t->mem_type, "");
  LLVMPositionBuilderAtEnd(c->builder, block);
  LLVMBuildStore(c->builder, value, slot);

  LLVMValueRef args[2] = {ctx, slot};
  codegen_call(c, c->trace_fn, holder_trace_fun(c, members), args, 2, true);
}

static void trace_tuple(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* type, bool send)
{
  pony_assert(ast_id(type) == TK_TUPLETYPE);
  unsigned i = 0;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    LLVMValueRef elem = LLVMBuildExtractValue(c->builder, value, i, "");
    gentrace_site(c, ctx, elem, child, send);
    i++;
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

    if(tuple != NULL)
    {
      ast_t* standin = member_standin_begin(type, child);
      trace_dynamic(c, ctx, object, standin, orig, tuple, next_block);
      member_standin_end(type, standin);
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
static bool inline_tuple_readable(compile_t* c, ast_t* type, ast_t* orig,
  ast_t* tuple)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(is_known(type))
        return false;

      // Code that can read an inline tuple held as a trn, ref, box or trn!
      // type reads each element with the capability it had when the tuple was
      // built, and the descriptor traces each element with that capability.
      if(is_box_family(cap_single(type)))
        return true;

      int mutability = trace_cap_nominal(c, type, orig, tuple);
      return (mutability == PONY_TRACE_MUTABLE) ||
        (mutability == PONY_TRACE_IMMUTABLE);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* standin = member_standin_begin(type, child);
        bool r = inline_tuple_readable(c, standin, orig, tuple);
        member_standin_end(type, standin);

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
      bool r = inline_tuple_readable(c, unfolded, orig, tuple);
      ast_swap(unfolded, type);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  return false;
}

// An i1 that is true when the inline tuple described by desc provides an
// interface member of `type` that traces the tuple as opaque, or NULL when
// `type` has no such member. A tuple provides an interface only when the
// interface is empty. Such a tuple has no struct, Pointer, NullablePointer or
// bare-lambda element, so the opaque walk can read it.
static LLVMValueRef opaque_member_provided(compile_t* c, LLVMValueRef desc,
  ast_t* type, ast_t* orig, ast_t* tuple)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      // A tuple can provide an interface, never a trait.
      if(ast_id(def) != TK_INTERFACE)
        return NULL;

      if(reach_type(c->reach, type, c->opt) == NULL)
        return NULL;

      if(trace_cap_nominal(c, type, orig, tuple) != PONY_TRACE_OPAQUE)
        return NULL;

      return gendesc_istrait(c, desc, type);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      LLVMValueRef result = NULL;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* standin = member_standin_begin(type, child);
        LLVMValueRef test = opaque_member_provided(c, desc, standin, orig,
          tuple);
        member_standin_end(type, standin);

        if(test == NULL)
          continue;

        result = (result == NULL) ? test :
          LLVMBuildOr(c->builder, result, test, "");
      }

      return result;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_swap(type, unfolded);
      LLVMValueRef test = opaque_member_provided(c, desc, unfolded, orig,
        tuple);
      ast_swap(unfolded, type);
      ast_free_unattached(unfolded);
      return test;
    }

    default: {}
  }

  return NULL;
}

// Traces the elements of an inline tuple at fields, described by desc, when
// type is an element type in the tuple pattern and type, or an interface or
// trait member of it, has a stronger trace mode for the tuple's run-time type
// than for itself.
static void trace_stronger_inline_tuples(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef fields, LLVMValueRef desc, ast_t* type, ast_t* orig,
  ast_t* tuple)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(is_known(type))
        return;

      int mutability = trace_cap_nominal(c, type, orig, tuple);
      subtype_modes_t s = {NULL, NULL, 0, 0, false};

      if(add_subtype_modes(c, &s, type, orig, tuple, mutability, true))
      {
        LLVMBasicBlockRef done_block = codegen_block(c, "");
        LLVMValueRef sw = LLVMBuildSwitch(c->builder, gendesc_typeid(c, desc),
          done_block, (unsigned)s.count);
        LLVMBasicBlockRef current = LLVMGetInsertBlock(c->builder);

        for(size_t i = 0; i < s.count; i++)
        {
          LLVMBasicBlockRef tuple_block = codegen_block(c, "");
          LLVMAddCase(sw, LLVMConstInt(c->i32, s.types[i]->type_id, false),
            tuple_block);
          LLVMMoveBasicBlockAfter(tuple_block, current);
          LLVMPositionBuilderAtEnd(c->builder, tuple_block);
          trace_tuple_elements(c, ctx, fields, desc, s.types[i], s.modes[i],
            type, orig, tuple);
          LLVMBuildBr(c->builder, done_block);
          current = LLVMGetInsertBlock(c->builder);
        }

        LLVMMoveBasicBlockAfter(done_block, current);
        LLVMPositionBuilderAtEnd(c->builder, done_block);
      }

      subtype_modes_free(&s);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* standin = member_standin_begin(type, child);
        trace_stronger_inline_tuples(c, ctx, fields, desc, standin, orig,
          tuple);
        member_standin_end(type, standin);
      }
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return;

      ast_swap(type, unfolded);
      trace_stronger_inline_tuples(c, ctx, fields, desc, unfolded, orig, tuple);
      ast_swap(unfolded, type);
      ast_free_unattached(unfolded);
      return;
    }

    default: {}
  }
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

// Trace a tuple as each tuple member of type. `tuple` is the tuple pattern that
// has type as an element, or NULL if there's none. Tracing as a tuple member
// whose cardinality differs from the descriptor's traces nothing.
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

        if(tuple == NULL)
        {
          trace_inline_tuple_members(c, ctx, ptr, desc, child, orig, NULL);
          continue;
        }

        ast_t* standin = member_standin_begin(type, child);
        trace_inline_tuple_members(c, ctx, ptr, desc, standin, orig, tuple);
        member_standin_end(type, standin);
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

// Whether the reach type t is the same nominal type as type, such as
// Pair[(E2 & E1)] for Pair[(E1 & E2)]. A member's run-time test and the
// choice of its mode must accept the same run-time types; if they differ, a
// live member adds no capability and its object is traced as opaque.
static bool same_nominal(compile_t* c, reach_type_t* t, ast_t* type)
{
  return (ast_id(t->ast) == TK_NOMINAL) &&
    reach_same_nominal(c->reach, t->ast, type, c->opt);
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

  LLVMValueRef result = gendesc_isstruct(c, desc, type);

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return result;
}

static void trace_dynamic_tuple(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type, ast_t* orig, ast_t* tuple)
{
  // Build a "don't care" type of our cardinality.
  size_t cardinality = ast_childcount(type);
  ast_t* dontcare = ast_from(type, TK_TUPLETYPE);

  for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
    ast_append(dontcare, dont_care_for(elem));

  // Replace our type in the tuple type with the "don't care" type.
  bool in_tuple = (tuple != NULL);

  if(in_tuple)
    ast_swap(type, dontcare);
  else
    tuple = dontcare;

  // Inside a containing tuple, always check cardinality dynamically. Otherwise,
  // skip the check when orig is a subtype of tuple, because the runtime value
  // always has this cardinality.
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
        LLVMValueRef is_bare_field = gendesc_tuple_field_is_bare(c, desc,
          cardinality, index);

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
          // function. Do the same here. Otherwise, when an interface or trait
          // member of the element type has a stronger mode for the tuple's
          // run-time type, trace the elements one at a time, as a boxed tuple
          // with that run-time type is traced.
          if(inline_tuple_readable(c, swap, orig, tuple))
          {
            trace_inline_tuple_fields(c, ctx, field_ptr, field_desc);
          } else {
            trace_stronger_inline_tuples(c, ctx, field_ptr, field_desc, swap,
              orig, tuple);

            // An inline tuple held through a member that traces it as opaque
            // keeps its elements alive, as a boxed tuple held through tag
            // does.
            LLVMValueRef walk = opaque_member_provided(c, field_desc, swap,
              orig, tuple);

            if(walk != NULL)
            {
              LLVMBasicBlockRef walk_block = codegen_block(c, "");
              LLVMBasicBlockRef walked_block = codegen_block(c, "");
              LLVMBuildCondBr(c->builder, walk, walk_block, walked_block);
              LLVMPositionBuilderAtEnd(c->builder, walk_block);
              call_tuple_walk_fields(c, ctx, field_ptr, field_desc,
                PONY_TRACE_OPAQUE);
              LLVMBuildBr(c->builder, walked_block);
              LLVMMoveBasicBlockAfter(walked_block,
                LLVMGetInsertBlock(c->builder));
              LLVMPositionBuilderAtEnd(c->builder, walked_block);
            }
          }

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
        trace_nullable_pointer_target(c, ctx, object, child, true);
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

// The object described by desc matches type. Branches to next if that's only
// because two other types that share its descriptor and that of type fit
// (deciding_form), and it isn't sure that this object can be traced as type.
// Either its types disagree on the trace, or it needs a weaker one than type.
// For a tuple, or in one, that's never sure.
static void skip_unsure_subtypes(compile_t* c, LLVMValueRef desc,
  ast_t* type, ast_t* orig, ast_t* tuple, int mutability,
  LLVMBasicBlockRef next)
{
  reach_type_t* t = is_known(type) ? NULL : reach_type(c->reach, type, c->opt);

  if(t == NULL)
    return;

  LLVMValueRef sw = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(((sub->underlying != TK_CLASS) && (sub->underlying != TK_TUPLETYPE)) ||
      !reach_matches_by_spelling(t, sub))
      continue;

    if((sub->underlying == TK_CLASS) && (tuple == NULL))
    {
      deciding_form_t d = deciding_form(c, sub, type, orig);

      if(!d.conflict && !stronger_mode(mutability,
        class_trace_mode(c, d.form, type, orig, NULL)))
        continue;
    }

    if(sw == NULL)
    {
      LLVMBasicBlockRef block = codegen_block(c, "");
      sw = LLVMBuildSwitch(c->builder, gendesc_typeid(c, desc), block, 1);
      LLVMMoveBasicBlockAfter(block, LLVMGetInsertBlock(c->builder));
      LLVMPositionBuilderAtEnd(c->builder, block);
    }

    LLVMAddCase(sw, LLVMConstInt(c->i32, sub->type_id, false), next);
  }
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

  int mutability = trace_cap_nominal(c, type, orig, tuple);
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

  // The probe never gives a mode stronger than the member's own capability
  // allows, so tracing as the member with the probe's capability never
  // strengthens the member's trace.
  pony_assert((cap_single(type) != TK_TAG) || (dst_cap == TK_TAG));
  pony_assert((cap_single(type) != TK_VAL) || (dst_cap != TK_ISO));

  ast_t* dst_type = ast_dup(type);
  type_replace_cap(dst_type, dst_cap);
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

  // A struct doesn't point to its descriptor. The caller has compared the one in
  // the descriptor of the tuple that it's in, and trace_stronger_subtypes needs
  // none for a struct.
  LLVMValueRef desc = NULL;
  LLVMValueRef test = LLVMConstInt(c->i1, 1, false);

  if(ast_id(def) != TK_STRUCT)
  {
    desc = gendesc_fetch(c, object);
    test = gendesc_isnominal(c, desc, type);
  }

  LLVMBasicBlockRef is_true = codegen_block(c, "");
  LLVMBuildCondBr(c->builder, test, is_true, is_false);

  // Trace as this type.
  LLVMPositionBuilderAtEnd(c->builder, is_true);

  if(desc != NULL)
    skip_unsure_subtypes(c, desc, type, orig, tuple, mutability,
      is_false);

  if(trace_stronger_subtypes(c, ctx, object, desc, type, orig, tuple,
    mutability, next_block))
  {
    gentrace(c, ctx, object, dst_type);

    // If we have traced as mut or val, we're done with this element.
    // Otherwise, continue tracing this as if the match had been unsuccessful.
    if(mutability != PONY_TRACE_OPAQUE)
      LLVMBuildBr(c->builder, next_block);
    else
      LLVMBuildBr(c->builder, is_false);
  }

  ast_free_unattached(dst_type);

  // Carry on, whether we have traced or not.
  LLVMMoveBasicBlockAfter(is_false, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, is_false);
}

static void trace_dynamic(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  ast_t* type, ast_t* orig, ast_t* tuple,
  LLVMBasicBlockRef next_block)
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
        // A caller passes an alias with no parent only with tuple == NULL,
        // so trace_dynamic_tuple's in_tuple branch never runs and the
        // missing parent does not matter. The recursive self-call below
        // keeps an attached type attached.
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

static ast_t* unfold_alias(ast_t* type, ast_t** unfolded)
{
  *unfolded = NULL;

  if(ast_id(type) != TK_TYPEALIASREF)
    return type;

  *unfolded = typealias_unfold(type);
  return (*unfolded != NULL) ? *unfolded : type;
}

// A holder type with a top-level alias unfolded, and how to trace a value
// held through it.
typedef struct holder_info_t
{
  // How the value is stored.
  ast_t* type;
  ast_t* unfolded;

  // `type` with the unions that type_use_storage replaced. A trace function
  // for a holder uses this, because the stored tuple doesn't say which
  // elements belong together.
  ast_t* members;
  ast_t* restored;
  trace_t method;
} holder_info_t;

static void holder_info_init(compile_t* c, holder_info_t* h, ast_t* holder)
{
  h->type = unfold_alias(holder, &h->unfolded);
  h->restored = type_without_storage(h->type);
  h->members = (h->restored != NULL) ? h->restored : h->type;
  h->method = trace_type(h->type, c);
}

static void holder_info_free(holder_info_t* h)
{
  ast_free_unattached(h->restored);

  if(h->unfolded != NULL)
    ast_free_unattached(h->unfolded);
}

static bool trace_needed(compile_t* c, holder_info_t* h)
{
  switch(h->method)
  {
    case TRACE_NONE:
      pony_assert(0);
      return false;

    // A machine-word holder holds the raw word, which has no heap object.
    case TRACE_MACHINE_WORD:
    case TRACE_PRIMITIVE:
      return false;

    case TRACE_TUPLE:
    {
      pony_assert(ast_id(h->type) == TK_TUPLETYPE);

      for(ast_t* child = ast_child(h->type); child != NULL;
        child = ast_sibling(child))
      {
        if(gentrace_needed(c, child))
          return true;
      }

      return false;
    }

    default: {}
  }

  return true;
}

bool gentrace_needed(compile_t* c, ast_t* holder)
{
  holder_info_t h;
  holder_info_init(c, &h, holder);
  bool result = trace_needed(c, &h);
  holder_info_free(&h);
  return result;
}

bool gentrace_params_needed(compile_t* c, reach_param_t* params,
  size_t count)
{
  for(size_t i = 0; i < count; i++)
  {
    if(gentrace_needed(c, params[i].ast))
      return true;
  }

  return false;
}

// Whether two holder types are the same type. A nominal type's definition,
// type arguments, capability and ephemerality decide; its other children
// record only how the type was written, such as an explicit package name.
// With unordered, the members of a union or an intersection outside type
// arguments are compared as a multiset: tracing an object doesn't depend on
// member order. Reach names type arguments in the order written, so they stay
// ordered, both in a nominal type and in a type alias reference.
static bool holder_type_same(ast_t* a, ast_t* b, bool unordered)
{
  if(ast_id(a) != ast_id(b))
    return false;

  switch(ast_id(a))
  {
    case TK_NOMINAL:
      return (ast_data(a) == ast_data(b)) &&
        holder_type_same(ast_childidx(a, 2), ast_childidx(b, 2), false) &&
        (ast_id(ast_childidx(a, 3)) == ast_id(ast_childidx(b, 3))) &&
        (ast_id(ast_childidx(a, 4)) == ast_id(ast_childidx(b, 4)));

    case TK_ID:
      return ast_name(a) == ast_name(b);

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      if(ast_data(a) != ast_data(b))
        return false;

      unordered = false;
      break;

    case TK_ARROW:
    case TK_CAPENTRY:
      return type_same_tree(a, b);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      if(!unordered)
        break;

      size_t n = ast_childcount(a);

      if(n != ast_childcount(b))
        return false;

      // Each member of a matches a different member of b.
      bool* used = (bool*)ponyint_pool_alloc_size(n * sizeof(bool));
      memset(used, 0, n * sizeof(bool));
      bool same = true;

      for(ast_t* ca = ast_child(a); same && (ca != NULL);
        ca = ast_sibling(ca))
      {
        same = false;
        size_t k = 0;

        for(ast_t* cb = ast_child(b); cb != NULL; cb = ast_sibling(cb), k++)
        {
          if(!used[k] && holder_type_same(ca, cb, true))
          {
            used[k] = true;
            same = true;
            break;
          }
        }
      }

      ponyint_pool_free_size(n * sizeof(bool), used);
      return same;
    }

    default: {}
  }

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!holder_type_same(ca, cb, unordered))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

// A hash of a holder type that is the same for any two types holder_type_same
// accepts with the same unordered.
static size_t holder_type_hash(ast_t* type, bool unordered)
{
  size_t h = ponyint_hash_size((size_t)ast_id(type));

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      h ^= ponyint_hash_ptr(ast_data(type));
      h = (h * 31) + holder_type_hash(ast_childidx(type, 2), false);
      h = (h * 31) + (size_t)ast_id(ast_childidx(type, 3));
      return (h * 31) + (size_t)ast_id(ast_childidx(type, 4));

    case TK_ID:
      return h ^ ponyint_hash_ptr(ast_name(type));

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      h ^= ponyint_hash_ptr(ast_data(type));
      unordered = false;
      break;

    case TK_ARROW:
    case TK_CAPENTRY:
      return type_tree_hash(type);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      if(unordered)
      {
        // A sum doesn't depend on the members' order.
        for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
          h += holder_type_hash(c, true);

        return h;
      }
      break;

    default: {}
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    h = (h * 31) + holder_type_hash(c, unordered);

  return h;
}

// Whether holder keys compare union and intersection members in any order.
// A program that takes the fallback traces members in order, so its
// keys keep the order.
static bool keys_unordered(compile_t* c)
{
  return !takes_fallback(c);
}

bool gentrace_params_agree(compile_t* c, reach_method_t* a, reach_method_t* b)
{
  if(a->param_count != b->param_count)
    return false;

  for(size_t i = 0; i < a->param_count; i++)
  {
    holder_info_t a_info;
    holder_info_t b_info;
    holder_info_init(c, &a_info, a->params[i].ast);
    holder_info_init(c, &b_info, b->params[i].ast);
    // Member order can change what trace_type returns for a union, and the
    // send traces with a's result while the receive traces with b's, so the
    // two results must agree too.
    bool same = (a_info.method == b_info.method) &&
      holder_type_same(a_info.type, b_info.type, keys_unordered(c)) &&
      holder_type_same(a_info.members, b_info.members, keys_unordered(c));
    holder_info_free(&a_info);
    holder_info_free(&b_info);

    if(!same)
      return false;
  }

  return true;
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
    if(gentrace_needed(c, t->fields[i].ast))
    {
      need_trace = true;
      break;
    }
  }

  if(!need_trace)
    return;

  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(t->underlying == TK_TUPLETYPE)
  {
    c_t->embed_flags |= PONY_TUPLE_HAS_TRACED_ELEMENT;

    // A boxed tuple's elements are traced by the holder's trace function or a
    // walk, never through its descriptor. Programs that take the
    // fallback still trace boxes through their descriptors.
    if(!takes_fallback(c))
      return;
  }

  c_t->trace_fn = codegen_addfun(c, genname_trace(t->name, c->opt->strtab),
    c->trace_fn, true);
}

// Replaces each iso! with tag and each trn! with box, in *type and in its
// union, intersection and tuple members, and unfolds the type aliases among
// them. Type arguments keep their capabilities. The caller must own *type.
// Until #7012 is fixed, matching accepts extractions through an iso! or trn!
// member that its alias, tag or box, rejects, so the probes see the alias
// capability instead.
static void resolve_aliased_members(ast_t** type)
{
  switch(ast_id(*type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(*type);
        child != NULL;
        child = ast_sibling(child))
        resolve_aliased_members(&child);
      return;

    case TK_NOMINAL:
      if(type_eph(*type) == TK_ALIASED)
      {
        type_replace_cap(*type, cap_single(*type));
        type_set_eph(*type, TK_NONE);
      }
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(*type);

      if(unfolded != NULL)
      {
        ast_replace(type, unfolded);
        resolve_aliased_members(type);
      }
      return;
    }

    default: {}
  }
}

struct holder_trace_t
{
  // The holder type, owned by the cache.
  ast_t* type;
  LLVMValueRef fun;

  // Whether the key compares union and intersection members in any order.
  bool unordered;

  // The next entry, in request order.
  holder_trace_t* next;
};

static size_t holder_trace_hash(holder_trace_t* h)
{
  return holder_type_hash(h->type, h->unordered);
}

static bool holder_trace_cmp(holder_trace_t* a, holder_trace_t* b)
{
  pony_assert(a->unordered == b->unordered);
  return holder_type_same(a->type, b->type, a->unordered);
}

static void holder_trace_free(holder_trace_t* h)
{
  ast_free_unattached(h->type);
  POOL_FREE(holder_trace_t, h);
}

DEFINE_HASHMAP(holder_traces, holder_traces_t, holder_trace_t,
  holder_trace_hash, holder_trace_cmp, holder_trace_free);

// Declares a generated trace function in the first module. It isn't inlined:
// one call at every site keeps the code size from growing with the number of
// sites, and keeps a send in one basic block, so the optimiser can still merge
// consecutive sends. Pass pony_abi false for a function the runtime calls; it
// gets the C convention.
static LLVMValueRef trace_fun_decl(compile_t* c, const char* name,
  LLVMTypeRef type, bool pony_abi)
{
  pony_assert(!c->holder_traces_done);
  size_t previous = c->current_module_index;

  if(c->per_module_count > 0)
    codegen_switch_module(c, 0);

  LLVMValueRef fun = codegen_addfun(c,
    genname_program_fn(c->filename, name, c->opt->strtab), type, pony_abi);
  LLVMSetVisibility(fun, LLVMHiddenVisibility);

  if(!pony_abi)
    codegen_use_c_abi(c, fun);

  LLVM_DECLARE_ATTRIBUTEREF(noinline_attr, noinline, 0);
  LLVMAddAttributeAtIndex(fun, LLVMAttributeFunctionIndex, noinline_attr);

  if(c->per_module_count > 0)
    codegen_switch_module(c, previous);

  return fun;
}

// The trace function for a holder type whose trace tests the value's
// run-time type, declared in the first module. Each holder type gets one,
// and gentrace_holder_bodies emits the bodies.
static LLVMValueRef holder_trace_fun(compile_t* c, ast_t* type)
{
  holder_trace_t key;
  key.type = type;
  key.unordered = keys_unordered(c);
  size_t index = HASHMAP_UNKNOWN;
  holder_trace_t* h = holder_traces_get(&c->holder_traces, &key, &index);

  if(h == NULL)
  {
    char name[48];
    snprintf(name, sizeof(name), GENTRACE_HOLDER_NAME "%zu",
      holder_traces_size(&c->holder_traces));

    h = POOL_ALLOC(holder_trace_t);
    h->type = ast_dup(type);
    h->unordered = key.unordered;
    h->next = NULL;
    h->fun = trace_fun_decl(c, name, c->trace_fn, true);

    holder_traces_putindex(&c->holder_traces, h, index);

    if(c->holder_trace_last == NULL)
      c->holder_trace_first = h;
    else
      c->holder_trace_last->next = h;

    c->holder_trace_last = h;
  }

  return codegen_resolve_function(c, h->fun);
}

// A part state is the local, val and unique flags of trace_caps_t for the
// parts of an intersection, as a 3-bit index: bit 0 is local, bit 1 val and
// bit 2 unique. A set of part states is a bit mask with bit i set for state i.
#define PART_STATES 8

// The set holding only the state of one part with the capability cap. A tag
// part gives state 0.
static uint8_t part_state_set(token_id cap)
{
  trace_caps_t parts = {false, false, false, false};

  if(cap != TK_TAG)
    trace_caps_add(&parts, cap);

  return (uint8_t)(1 << ((parts.local ? 1 : 0) | (parts.val ? 2 : 0) |
    (parts.unique ? 4 : 0)));
}

// The flags of the part state i.
static trace_caps_t part_state_caps(int i)
{
  trace_caps_t parts = {false, false, false, false};
  parts.local = (i & 1) != 0;
  parts.val = (i & 2) != 0;
  parts.unique = (i & 4) != 0;
  return parts;
}

// A holder type with its aliases unfolded and each nominal's reach type looked
// up, built once for all the run-time types an object held through it can
// have.
typedef struct object_type_t object_type_t;

struct object_type_t
{
  // TK_NOMINAL, TK_UNIONTYPE or TK_ISECTTYPE; TK_NONE for any other type,
  // such as a tuple or an alias that doesn't unfold, which no class, actor or
  // primitive matches.
  token_id id;

  // The type, with an alias unfolded.
  ast_t* ast;

  // For a nominal: its reach type, whether it's a trait or an interface, its
  // capability, and the part-state set for that capability.
  reach_type_t* t;
  bool abstract;
  token_id cap;
  uint8_t state;

  // For a union or an intersection: its members.
  size_t count;
  object_type_t* children;

  // The unfolded alias this node was built from, if any.
  ast_t* owned;
};

static void object_type_init(compile_t* c, object_type_t* n, ast_t* type)
{
  memset(n, 0, sizeof(object_type_t));
  n->id = TK_NONE;
  n->ast = type;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      token_id def = ast_id((ast_t*)ast_data(type));
      n->id = TK_NOMINAL;
      n->ast = type;
      n->t = reach_type(c->reach, type, c->opt);
      n->abstract = (def == TK_INTERFACE) || (def == TK_TRAIT);
      n->cap = cap_single(type);
      n->state = part_state_set(n->cap);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      n->id = ast_id(type);
      n->count = ast_childcount(type);
      n->children = (object_type_t*)ponyint_pool_alloc_size(
        n->count * sizeof(object_type_t));
      size_t i = 0;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        object_type_init(c, &n->children[i++], child);

      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        object_type_init(c, n, unfolded);
        n->owned = unfolded;
      }

      return;
    }

    default: {}
  }
}

static void object_type_destroy(object_type_t* n)
{
  for(size_t i = 0; i < n->count; i++)
    object_type_destroy(&n->children[i]);

  if(n->count > 0)
    ponyint_pool_free_size(n->count * sizeof(object_type_t), n->children);

  if(n->owned != NULL)
    ast_free_unattached(n->owned);
}

// Whether an object of the run-time type k matches the nominal n, ignoring
// capabilities, as a match on n does at run time. For a trait or interface,
// that's what the trait bitmap records. For a class, actor or primitive, it's
// whether k is its reach type or the same nominal type.
static bool object_leaf_live(compile_t* c, object_type_t* n, reach_type_t* k)
{
  if(n->abstract)
    return (n->t != NULL) && reach_matches(n->t, k);

  if(n->t == k)
    return true;

  return same_nominal(c, k, n->ast);
}

// The part states an object of the run-time type k can have through n, as a
// part of an intersection. A union part gives the states of each member, so
// this is the same as distributing the intersection over its union parts.
static uint8_t object_part_states(compile_t* c, object_type_t* n,
  reach_type_t* k)
{
  switch(n->id)
  {
    case TK_NOMINAL:
      return object_leaf_live(c, n, k) ? n->state : 0;

    case TK_UNIONTYPE:
    {
      uint8_t states = 0;

      for(size_t i = 0; i < n->count; i++)
        states |= object_part_states(c, &n->children[i], k);

      return states;
    }

    case TK_ISECTTYPE:
    {
      // Only state 0: no part added yet.
      uint8_t states = 1;

      for(size_t i = 0; (i < n->count) && (states != 0); i++)
      {
        uint8_t part = object_part_states(c, &n->children[i], k);
        uint8_t joined = 0;

        for(int a = 0; a < PART_STATES; a++)
        {
          if((states & (1 << a)) == 0)
            continue;

          for(int b = 0; b < PART_STATES; b++)
          {
            if((part & (1 << b)) != 0)
              joined |= (uint8_t)(1 << (a | b));
          }
        }

        states = joined;
      }

      return states;
    }

    default: {}
  }

  return 0;
}

// Adds to caps the capability of each member of n that can hold an object of
// the run-time type k.
static void add_object_caps(compile_t* c, trace_caps_t* caps, object_type_t* n,
  reach_type_t* k)
{
  switch(n->id)
  {
    case TK_NOMINAL:
      if(object_leaf_live(c, n, k))
        trace_caps_add(caps, n->cap);
      return;

    case TK_UNIONTYPE:
      for(size_t i = 0; i < n->count; i++)
        add_object_caps(c, caps, &n->children[i], k);
      return;

    case TK_ISECTTYPE:
    {
      uint8_t states = object_part_states(c, n, k);

      for(int i = 0; i < PART_STATES; i++)
      {
        if((states & (1 << i)) == 0)
          continue;

        trace_caps_t parts = part_state_caps(i);
        trace_caps_add(caps, trace_isect_cap(&parts));
      }
      return;
    }

    default: {}
  }
}

static void add_candidate(reach_type_cache_t* set, reach_type_t* t)
{
  switch(t->underlying)
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    {
      size_t index = HASHMAP_UNKNOWN;

      if(reach_type_cache_get(set, t, &index) == NULL)
        reach_type_cache_putindex(set, t, index);
      return;
    }

    default: {}
  }
}

// Adds to set the concrete, non-tuple run-time types that a nominal in n can
// match: a trait's or interface's reach subtypes, and a concrete type's own
// reach type.
static void add_candidates(reach_type_cache_t* set, object_type_t* n)
{
  if(n->id == TK_NOMINAL)
  {
    if(n->t == NULL)
      return;

    add_candidate(set, n->t);
    size_t i = HASHMAP_BEGIN;
    reach_type_t* sub;

    while((sub = reach_type_cache_next(&n->t->subtypes, &i)) != NULL)
      add_candidate(set, sub);

    return;
  }

  for(size_t i = 0; i < n->count; i++)
    add_candidates(set, &n->children[i]);
}

// The trace mode for an object of the run-time type k held through holder, or
// -1 if no member can hold it.
static int object_mode(compile_t* c, object_type_t* holder, reach_type_t* k)
{
  trace_caps_t caps = {false, false, false, false};
  add_object_caps(c, &caps, holder, k);

  if(!caps.tag && !caps.local && !caps.val && !caps.unique)
    return -1;

  return trace_caps_mode(&caps);
}

// Adds to set the run-time types an object held through holder, built from
// type, can have.
static void object_candidates(compile_t* c, reach_type_cache_t* set,
  object_type_t* holder, ast_t* type)
{
  add_candidates(set, holder);
  reach_type_t* whole = reach_type(c->reach, type, c->opt);
  pony_assert(whole != NULL);

  if(whole != NULL)
  {
    size_t i = HASHMAP_BEGIN;
    reach_type_t* sub;

    while((sub = reach_type_cache_next(&whole->subtypes, &i)) != NULL)
      add_candidate(set, sub);
  }
}

typedef struct object_mode_t
{
  reach_type_t* type;
  int mode;
} object_mode_t;

static int compare_object_modes(const void* a, const void* b)
{
  uint32_t l = ((const object_mode_t*)a)->type->type_id;
  uint32_t r = ((const object_mode_t*)b)->type->type_id;
  return (l < r) ? -1 : ((l > r) ? 1 : 0);
}

// Whether a run-time type's trace mode changes how the runtime traces it. A
// primitive, including a boxed machine word, references nothing, and an actor
// goes to the actor trace whatever the mode, so only a class's mode does.
static bool object_mode_matters(reach_type_t* t)
{
  return t->underlying == TK_CLASS;
}

// Traces object, described by desc and held through type, with the mode
// object_mode gives for its run-time type, then branches to done. A class
// whose mode differs from the switch default gets a case; every other type
// takes the default.
static void trace_object_by_mode(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, LLVMValueRef desc, ast_t* type, LLVMBasicBlockRef done)
{
  object_type_t holder;
  object_type_init(c, &holder, type);
  reach_type_cache_t set;
  reach_type_cache_init(&set, 16);
  object_candidates(c, &set, &holder, type);

  size_t size = reach_type_cache_size(&set);
  size_t alloc = ((size > 0) ? size : 1) * sizeof(object_mode_t);
  object_mode_t* modes = (object_mode_t*)ponyint_pool_alloc_size(alloc);
  size_t count = 0;
  size_t counts[TRACE_MODE_COUNT] = {0};
  size_t i = HASHMAP_BEGIN;
  reach_type_t* k;

  while((k = reach_type_cache_next(&set, &i)) != NULL)
  {
    int mode = object_mode(c, &holder, k);

    // Some candidates match no member, such as a T1 that isn't a T2 for a
    // (T1 & T2) member.
    if(mode < 0)
      continue;

    modes[count].type = k;
    modes[count].mode = mode;
    count++;

    if(object_mode_matters(k))
      counts[mode]++;
  }

  // Sorted by type id, so the switch's cases don't depend on the order of the
  // hash map.
  qsort(modes, count, sizeof(object_mode_t), compare_object_modes);

  // The default is the most common class mode, so for a holder with an Any
  // member the switch has a case only for each class whose mode differs. A
  // tie goes to opaque, then immutable.
  int fallback = PONY_TRACE_OPAQUE;

  if(counts[PONY_TRACE_IMMUTABLE] > counts[fallback])
    fallback = PONY_TRACE_IMMUTABLE;

  if(counts[PONY_TRACE_MUTABLE] > counts[fallback])
    fallback = PONY_TRACE_MUTABLE;

  // A run-time type can match a member as the same nominal type with a reach
  // type of its own, such as Pair[(E2 & E1)] for Pair[(E1 & E2)], so also
  // check whether those run-time types can be routed.
  bool routed = may_be_routed(c, type);

  for(size_t j = 0; !routed && (j < count); j++)
    routed = type_may_be_routed(modes[j].type, 0);

  LLVMBasicBlockRef blocks[TRACE_MODE_COUNT] = {NULL};
  blocks[fallback] = codegen_block(c, "");
  size_t cases = 0;

  for(size_t j = 0; j < count; j++)
  {
    if(object_mode_matters(modes[j].type) && (modes[j].mode != fallback))
      cases++;
  }

  if(cases == 0)
  {
    LLVMBuildBr(c->builder, blocks[fallback]);
  } else {
    LLVMValueRef sw = LLVMBuildSwitch(c->builder, gendesc_typeid(c, desc),
      blocks[fallback], (unsigned)cases);

    for(size_t j = 0; j < count; j++)
    {
      int m = modes[j].mode;

      if(!object_mode_matters(modes[j].type) || (m == fallback))
        continue;

      if(blocks[m] == NULL)
        blocks[m] = codegen_block(c, "");

      LLVMAddCase(sw, LLVMConstInt(c->i32, modes[j].type->type_id, false),
        blocks[m]);
    }
  }

  for(int m = 0; m < TRACE_MODE_COUNT; m++)
  {
    if(blocks[m] == NULL)
      continue;

    LLVMMoveBasicBlockAfter(blocks[m], LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, blocks[m]);
    trace_unknown_mode(c, ctx, object, m, routed);
    LLVMBuildBr(c->builder, done);
  }

  ponyint_pool_free_size(alloc, modes);
  reach_type_cache_destroy(&set);
  object_type_destroy(&holder);
}

// Traces object, held through holder, by testing it against each member of
// holder, then branches to done.
//
// If `desc` isn't NULL, `object` points to the fields of a tuple with that
// descriptor instead.
static void trace_by_members(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, LLVMValueRef desc, ast_t* holder,
  LLVMBasicBlockRef done)
{
  // trace_dynamic swaps nodes in the type it walks, so it gets a copy.
  ast_t* type = ast_dup(holder);

  // Code can consume a value before it matches on it, and a match on an iso^
  // or trn^ member can take out what a match on an iso or trn member can't.
  // So the trace probes what code can take out of a consumed holder.
  ast_t* orig = consume_type(holder, TK_NONE, true, NULL, c->opt);

  if((orig == NULL) || (orig == holder))
    orig = ast_dup(holder);

  resolve_aliased_members(&orig);
  LLVMBasicBlockRef next_block = codegen_block(c, "");

  // Each probe of a tuple element matches the element's siblings again (see
  // probe_extractable).
  ast_t* results = matchtype_keep_results(holder);
  c->traced_type = holder;

  if(desc != NULL)
    trace_inline_tuple_members(c, ctx, object, desc, type, orig, NULL);
  else
    trace_dynamic(c, ctx, object, type, orig, NULL, next_block);

  c->traced_type = NULL;
  matchtype_drop_results(results);
  ast_free_unattached(orig);
  ast_free_unattached(type);

  LLVMBuildBr(c->builder, next_block);
  LLVMMoveBasicBlockAfter(next_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, next_block);
  LLVMBuildBr(c->builder, done);
}

pony_static_assert((sizeof(((compile_t*)NULL)->trace_as_fn) ==
  (TRACE_MODE_COUNT * sizeof(LLVMValueRef))) &&
  (sizeof(((compile_t*)NULL)->trace_as_routed_fn) ==
  (TRACE_MODE_COUNT * sizeof(LLVMValueRef))) &&
  (sizeof(((compile_t*)NULL)->trace_top_fn) ==
  (TRACE_MODE_COUNT * sizeof(LLVMValueRef))) &&
  (sizeof(((compile_t*)NULL)->trace_top_routed_fn) ==
  (TRACE_MODE_COUNT * sizeof(LLVMValueRef))) &&
  (sizeof(((compile_t*)NULL)->tuple_walk_fn) ==
  (TRACE_MODE_COUNT * sizeof(LLVMValueRef))) &&
  (sizeof(((compile_t*)NULL)->tuple_walk_fields_fn) ==
  (TRACE_MODE_COUNT * sizeof(LLVMValueRef))),
  "compile_t's mode-indexed arrays have one entry for each trace mode");

// Indexed by mode. The MSVC build compiles this file as C++, which has no
// array designators, so the order is checked instead.
pony_static_assert((PONY_TRACE_MUTABLE == 0) && (PONY_TRACE_IMMUTABLE == 1) &&
  (PONY_TRACE_OPAQUE == 2), "mode_suffix is in the order of the trace modes");

static const char* const mode_suffix[TRACE_MODE_COUNT] =
  {".mut", ".imm", ".opaque"};

static LLVMValueRef tuple_walk_fun(compile_t* c, int mode);
static LLVMValueRef tuple_walk_fields_fun(compile_t* c, int mode,
  LLVMTypeRef* type);

// The box branch of a holder trace function traces a boxed or inline tuple
// with the members of its holder that can hold it: each tuple member whose
// elements all match the tuple's, ignoring capabilities, and each
// empty-interface member that the tuple's type is a subtype of. It traces
// each element with the mode for the capabilities of the element's holders:
// the matching tuple members' element types and the live interface members.

// Capability bits of a trace mask, one for each field of trace_caps_t.
#define MASK_TAG 1
#define MASK_LOCAL 2
#define MASK_VAL 4
#define MASK_UNIQUE 8

static uint8_t caps_mask(const trace_caps_t* caps)
{
  return (uint8_t)((caps->tag ? MASK_TAG : 0) |
    (caps->local ? MASK_LOCAL : 0) | (caps->val ? MASK_VAL : 0) |
    (caps->unique ? MASK_UNIQUE : 0));
}

static uint8_t cap_mask(token_id cap)
{
  trace_caps_t caps = {false, false, false, false};
  trace_caps_add(&caps, cap);
  return caps_mask(&caps);
}

// One member of the holder of a value at one level of the box branch: its type
// and the run-time bit for whether the value can be held through it.
typedef struct box_member_t
{
  ast_t* type;
  LLVMValueRef live;

  // True when the value is known to match this member at compile time, so
  // live needs no test of its own.
  bool matched;
} box_member_t;

typedef struct box_holder_t
{
  size_t count;
  size_t alloc;
  box_member_t* members;
} box_holder_t;

static void box_holder_init(box_holder_t* h)
{
  h->count = 0;
  h->alloc = 0;
  h->members = NULL;
}

// Adds a member. The holder takes ownership of type.
static void box_holder_add(box_holder_t* h, ast_t* type, LLVMValueRef live)
{
  if(h->count == h->alloc)
  {
    size_t alloc = (h->alloc == 0) ? 4 : (h->alloc * 2);
    box_member_t* members = (box_member_t*)ponyint_pool_alloc_size(
      alloc * sizeof(box_member_t));

    if(h->count > 0)
    {
      memcpy(members, h->members, h->count * sizeof(box_member_t));
      ponyint_pool_free_size(h->alloc * sizeof(box_member_t), h->members);
    }

    h->members = members;
    h->alloc = alloc;
  }

  h->members[h->count].type = type;
  h->members[h->count].live = live;
  h->members[h->count].matched = false;
  h->count++;
}

static void box_holder_destroy(box_holder_t* h)
{
  for(size_t i = 0; i < h->count; i++)
    ast_free_unattached(h->members[i].type);

  if(h->alloc > 0)
    ponyint_pool_free_size(h->alloc * sizeof(box_member_t), h->members);
}

typedef struct box_gen_t
{
  compile_t* c;
  LLVMValueRef ctx;

  // When not NULL, an i1: every immutable leaf is traced as mutable.
  LLVMValueRef upgrade;

  // The box being traced is the holder function's own value, not one nested
  // in it. The holder function visits that box before its element code runs,
  // so the element code doesn't.
  bool top;

  // With top, an i1: whether the holder function's own box has a traced
  // element, as the holder function tested it before the element code.
  // NULL without top.
  LLVMValueRef top_traced;
} box_gen_t;

// An i1 stack slot in the entry block of the function being generated, set
// to false at the current position.
static LLVMValueRef box_slot(compile_t* c)
{
  LLVMBasicBlockRef block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef entry = LLVMGetEntryBasicBlock(codegen_fun(c));
  LLVMValueRef first = LLVMGetFirstInstruction(entry);

  if(first != NULL)
    LLVMPositionBuilderBefore(c->builder, first);
  else
    LLVMPositionBuilderAtEnd(c->builder, entry);

  LLVMValueRef slot = LLVMBuildAlloca(c->builder, c->i1, "");
  LLVMPositionBuilderAtEnd(c->builder, block);
  LLVMBuildStore(c->builder, LLVMConstInt(c->i1, 0, false), slot);
  return slot;
}

static LLVMValueRef box_and(compile_t* c, LLVMValueRef a, LLVMValueRef b)
{
  if(a == NULL)
    return b;

  return LLVMBuildAnd(c->builder, a, b, "");
}

static LLVMValueRef box_or(compile_t* c, LLVMValueRef a, LLVMValueRef b)
{
  if(a == NULL)
    return b;

  return LLVMBuildOr(c->builder, a, b, "");
}

// Moves the builder to a new block that follows the current one.
static void box_continue(compile_t* c, LLVMBasicBlockRef block)
{
  LLVMMoveBasicBlockAfter(block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, block);
}

// The trace mode for a capability mask: trace_caps_mode of the capabilities
// in the mask, and opaque for no capability.
static LLVMValueRef mask_mode(compile_t* c, LLVMValueRef mask)
{
  // Each mode fits in two bits, so the sixteen modes pack into one i32 that
  // the mask shifts.
  uint32_t table = (uint32_t)PONY_TRACE_OPAQUE;

  for(int m = 1; m < 16; m++)
  {
    trace_caps_t caps;
    caps.tag = (m & MASK_TAG) != 0;
    caps.local = (m & MASK_LOCAL) != 0;
    caps.val = (m & MASK_VAL) != 0;
    caps.unique = (m & MASK_UNIQUE) != 0;
    table |= (uint32_t)trace_caps_mode(&caps) << (2 * m);
  }

  LLVMValueRef shift = LLVMBuildShl(c->builder,
    LLVMBuildZExt(c->builder, mask, c->i32, ""), LLVMConstInt(c->i32, 1, false),
    "");
  return LLVMBuildAnd(c->builder,
    LLVMBuildLShr(c->builder, LLVMConstInt(c->i32, table, false), shift, ""),
    LLVMConstInt(c->i32, 3, false), "");
}

// The mask of the members whose live bit is set, each with its own mask.
static LLVMValueRef combine_masks(compile_t* c, box_holder_t* h,
  const uint8_t* masks)
{
  LLVMValueRef zero = LLVMConstInt(c->i8, 0, false);
  LLVMValueRef mask = zero;

  for(size_t m = 0; m < h->count; m++)
  {
    if(masks[m] == 0)
      continue;

    LLVMValueRef bits = LLVMConstInt(c->i8, masks[m], false);
    mask = LLVMBuildOr(c->builder, mask,
      LLVMBuildSelect(c->builder, h->members[m].live, bits, zero, ""), "");
  }

  return mask;
}

// Applies the upgrade to one leaf's mode. Returns the mode to trace with.
static LLVMValueRef leaf_mode(box_gen_t* g, LLVMValueRef mode)
{
  compile_t* c = g->c;
  LLVMValueRef mut = LLVMConstInt(c->i32, PONY_TRACE_MUTABLE, false);

  // A mode known at compile time other than immutable doesn't change.
  if(LLVMIsAConstantInt(mode) &&
    (LLVMConstIntGetZExtValue(mode) != PONY_TRACE_IMMUTABLE))
    return mode;

  if(g->upgrade != NULL)
  {
    LLVMValueRef imm = LLVMConstInt(c->i32, PONY_TRACE_IMMUTABLE, false);
    LLVMValueRef is_imm = LLVMBuildICmp(c->builder, LLVMIntEQ, mode, imm, "");
    mode = LLVMBuildSelect(c->builder,
      LLVMBuildAnd(c->builder, g->upgrade, is_imm, ""), mut, mode, "");
  }

  return mode;
}

// Traces object, whose descriptor is desc, with mode.
static void box_trace_leaf(box_gen_t* g, LLVMValueRef object,
  LLVMValueRef desc, LLVMValueRef mode)
{
  compile_t* c = g->c;
  mode = leaf_mode(g, mode);
  LLVMValueRef args[4] = {g->ctx, object, desc, mode};
  gencall_runtime(c, "pony_traceknown_routed", args, 4, "");
}

// Visits the boxed tuple box, whose descriptor is desc, as opaque. Tuples are
// never routed.
static void visit_box(compile_t* c, LLVMValueRef ctx, LLVMValueRef box,
  LLVMValueRef desc)
{
  LLVMValueRef args[4] = {ctx, box, desc,
    LLVMConstInt(c->i32, PONY_TRACE_OPAQUE, false)};
  gencall_runtime(c, "pony_traceknown", args, 4, "");
}

// Walks a boxed tuple (box not NULL) or an inline tuple's fields with mode,
// a run-time value.
static void box_walk(box_gen_t* g, LLVMValueRef box, LLVMValueRef fields,
  LLVMValueRef desc, LLVMValueRef mode)
{
  compile_t* c = g->c;
  mode = leaf_mode(g, mode);

  // A select picks the walk function, so each kind of call is emitted once
  // instead of once per mode. A mode known at compile time needs only its
  // own walk.
  int fixed = LLVMIsAConstantInt(mode) ?
    (int)LLVMConstIntGetZExtValue(mode) : -1;
  LLVMValueRef is_mut = LLVMBuildICmp(c->builder, LLVMIntEQ, mode,
    LLVMConstInt(c->i32, PONY_TRACE_MUTABLE, false), "");
  LLVMValueRef is_imm = LLVMBuildICmp(c->builder, LLVMIntEQ, mode,
    LLVMConstInt(c->i32, PONY_TRACE_IMMUTABLE, false), "");
  LLVMBasicBlockRef done = codegen_block(c, "walked");
  pony_assert(!g->top || (g->top_traced != NULL));
  bool maybe_box = !LLVMIsNull(box) && !g->top;

  if(maybe_box)
  {
    LLVMValueRef is_box = LLVMBuildIsNotNull(c->builder, box, "");
    LLVMBasicBlockRef boxed = codegen_block(c, "walk_box");
    LLVMBasicBlockRef fields_block = codegen_block(c, "walk_fields");
    LLVMBuildCondBr(c->builder, is_box, boxed, fields_block);
    box_continue(c, boxed);

    // A nested box can be reached from many paths, so its walk goes
    // through the runtime, which limits how often a walk runs on a box.
    LLVMValueRef walk = (fixed >= 0) ? tuple_walk_fun(c, fixed) :
      LLVMBuildSelect(c->builder, is_mut,
        tuple_walk_fun(c, PONY_TRACE_MUTABLE),
        LLVMBuildSelect(c->builder, is_imm,
          tuple_walk_fun(c, PONY_TRACE_IMMUTABLE),
          tuple_walk_fun(c, PONY_TRACE_OPAQUE), ""), "");
    LLVMBasicBlockRef nested = codegen_block(c, "walk_nested");
    LLVMBasicBlockRef visit = codegen_block(c, "visit_nested");
    LLVMBuildCondBr(c->builder, gendesc_has_traced_element(c, desc), nested,
      visit);
    box_continue(c, nested);
    LLVMValueRef args[3] = {g->ctx, box, walk};
    gencall_runtime(c, "ponyint_trace_tuple", args, 3, "");
    LLVMBuildBr(c->builder, done);
    box_continue(c, visit);
    visit_box(c, g->ctx, box, desc);
    LLVMBuildBr(c->builder, done);

    box_continue(c, fields_block);
  }

  // A tuple with no traced element has nothing to walk.
  LLVMBasicBlockRef walk_block = codegen_block(c, "walk");
  LLVMBuildCondBr(c->builder,
    g->top ? g->top_traced : gendesc_has_traced_element(c, desc), walk_block,
    done);
  box_continue(c, walk_block);

  LLVMTypeRef type;
  LLVMValueRef walk = (fixed >= 0) ? tuple_walk_fields_fun(c, fixed, &type) :
    LLVMBuildSelect(c->builder, is_mut,
      tuple_walk_fields_fun(c, PONY_TRACE_MUTABLE, &type),
      LLVMBuildSelect(c->builder, is_imm,
        tuple_walk_fields_fun(c, PONY_TRACE_IMMUTABLE, &type),
        tuple_walk_fields_fun(c, PONY_TRACE_OPAQUE, &type), ""), "");
  LLVMValueRef args[3] = {g->ctx, fields, desc};
  codegen_call(c, type, walk, args, 3, true);
  LLVMBuildBr(c->builder, done);
  box_continue(c, done);
}

static LLVMValueRef value_match(box_gen_t* g, LLVMValueRef fields,
  LLVMValueRef info, LLVMValueRef field_desc, ast_t* type);

// Whether a value with the descriptor desc matches the trait or interface
// type, ignoring capabilities: whether its trait bitmap has type's bit. A
// tuple's elements and a holder's members are types the program writes, so
// reach has a type for each; when ponyc is built without assertions, a
// missing one counts as a match.
//
// It doesn't match if that's only because of other types that share the
// descriptors (reach_matches_by_spelling): those types can need different
// traces.
static LLVMValueRef iface_match(compile_t* c, LLVMValueRef desc, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if(t == NULL)
  {
    pony_assert(0);
    return LLVMConstInt(c->i1, 1, false);
  }

  LLVMValueRef match = gendesc_istrait(c, desc, type);
  LLVMValueRef type_id = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(!reach_matches_by_spelling(t, sub))
      continue;

    if(type_id == NULL)
      type_id = gendesc_typeid(c, desc);

    match = LLVMBuildAnd(c->builder, match, LLVMBuildICmp(c->builder,
      LLVMIntNE, type_id, LLVMConstInt(c->i32, sub->type_id, false), ""), "");
  }

  return match;
}

// Whether a bare element, which holds a function address, matches type: a
// bare type or a Pointer[None], which a bare type is a subtype of. Keep in
// sync with is_x_sub_x in subtype.c, which states that subtype rule.
static bool accepts_bare(compile_t* c, ast_t* type)
{
  ast_t* unfolded;
  type = unfold_alias(type, &unfolded);
  bool r = false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        r |= accepts_bare(c, child);
      break;

    case TK_ISECTTYPE:
      r = true;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        r &= accepts_bare(c, child);
      break;

    case TK_NOMINAL:
      r = is_bare(type, c->opt) || (is_pointer(type) &&
        is_none(ast_child(ast_childidx(type, 2))));
      break;

    default: {}
  }

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return r;
}

// A function that tests whether the elements of a tuple, given its fields and
// its descriptor of the tuple type's arity, match the tuple type's elements,
// ignoring capabilities. Each tuple type gets one, so a nested tuple type's
// test is emitted once however many holders and levels test it.
typedef struct tuple_matcher_t
{
  ast_t* type;
  LLVMValueRef fun;
  struct tuple_matcher_t* next;
} tuple_matcher_t;

static LLVMTypeRef tuple_matcher_type(compile_t* c)
{
  LLVMTypeRef params[2] = {c->ptr, c->ptr};
  return LLVMFunctionType(c->i1, params, 2, false);
}

static LLVMValueRef tuple_matcher(compile_t* c, ast_t* tuple)
{
  for(tuple_matcher_t* m = c->tuple_matchers; m != NULL; m = m->next)
  {
    if(holder_type_same(m->type, tuple, keys_unordered(c)))
      return codegen_resolve_function(c, m->fun);
  }

  char name[48];
  snprintf(name, sizeof(name), "TupleMatch.%zu", c->tuple_matcher_count++);
  tuple_matcher_t* m = POOL_ALLOC(tuple_matcher_t);
  m->type = ast_dup(tuple);
  m->fun = trace_fun_decl(c, name, tuple_matcher_type(c), true);

  // Only bodies in the first module call it.
  LLVMSetLinkage(m->fun, LLVMPrivateLinkage);
  m->next = c->tuple_matchers;
  c->tuple_matchers = m;
  return codegen_resolve_function(c, m->fun);
}

// Whether the elements of the tuple at fields, whose descriptor desc has
// the arity of tuple, match tuple's elements, ignoring capabilities.
static LLVMValueRef tuple_elements_match(box_gen_t* g, LLVMValueRef fields,
  LLVMValueRef desc, ast_t* tuple)
{
  compile_t* c = g->c;
  LLVMValueRef args[2] = {fields, desc};
  return codegen_call(c, tuple_matcher_type(c), tuple_matcher(c, tuple), args,
    2, true);
}

static void tuple_matcher_body(compile_t* c, tuple_matcher_t* m)
{
  codegen_startfun(c, m->fun, NULL, NULL, NULL, false);
  box_gen_t gen = {c, NULL, NULL, false, NULL};
  box_gen_t* g = &gen;
  ast_t* tuple = m->type;
  LLVMValueRef fields = LLVMGetParam(m->fun, 0);
  LLVMValueRef desc = LLVMGetParam(m->fun, 1);
  size_t n = ast_childcount(tuple);
  LLVMBasicBlockRef no = codegen_block(c, "no");
  size_t j = 0;

  for(ast_t* elem = ast_child(tuple); elem != NULL; elem = ast_sibling(elem))
  {
    LLVMValueRef info = gendesc_fieldinfo(c, desc, j);
    LLVMValueRef bare = gendesc_tuple_field_is_bare(c, desc, n, j);
    LLVMBasicBlockRef next = codegen_block(c, "element");

    if(bare != NULL)
    {
      // Never load a bare field as a pointer.
      LLVMBasicBlockRef not_bare = codegen_block(c, "not_bare");
      LLVMBuildCondBr(c->builder, bare,
        accepts_bare(c, elem) ? next : no, not_bare);
      box_continue(c, not_bare);
    }

    LLVMValueRef test = value_match(g, fields, info,
      gendesc_fielddesc(c, info), elem);
    LLVMBuildCondBr(c->builder, test, next, no);
    box_continue(c, next);
    j++;
  }

  LLVMBuildRet(c->builder, LLVMConstInt(c->i1, 1, false));
  box_continue(c, no);
  LLVMBuildRet(c->builder, LLVMConstInt(c->i1, 0, false));
  codegen_finishfun(c);
}

// The fields and descriptor of a tuple of `arity` elements held at a
// position: a boxed tuple at an abstract position, or an inline tuple at a
// concrete one. Leaves the builder in a block reached only for such a tuple,
// and branches to `other` for any other value.
static void tuple_at(box_gen_t* g, LLVMValueRef fields, LLVMValueRef info,
  LLVMValueRef field_desc, size_t arity, LLVMBasicBlockRef other,
  LLVMValueRef* tuple_fields, LLVMValueRef* tuple_desc)
{
  compile_t* c = g->c;
  LLVMBasicBlockRef join = codegen_block(c, "tuple");
  LLVMBasicBlockRef boxed = codegen_block(c, "boxed");
  LLVMBasicBlockRef typed = codegen_block(c, "typed");
  LLVMBuildCondBr(c->builder, LLVMBuildIsNull(c->builder, field_desc, ""),
    boxed, typed);

  box_continue(c, boxed);
  LLVMValueRef value = gendesc_fieldload(c, fields, info);

  if(gentagged_has_any_taggable(c))
  {
    LLVMBasicBlockRef heap = codegen_block(c, "heap");
    LLVMBuildCondBr(c->builder, gentagged_is_tagged(c, value), other, heap);
    box_continue(c, heap);
  }

  LLVMValueRef desc = gendesc_fetch(c, value);
  LLVMValueRef count = LLVMConstInt(c->i32, arity, false);
  LLVMValueRef is_box = LLVMBuildAnd(c->builder,
    LLVMBuildIsNotNull(c->builder, gendesc_fieldlist(c, desc), ""),
    LLVMBuildICmp(c->builder, LLVMIntEQ, gendesc_fieldcount(c, desc), count,
      ""), "");

  LLVMValueRef box_fields = gendesc_ptr_to_fields(c, value, desc);
  LLVMBasicBlockRef boxed_end = LLVMGetInsertBlock(c->builder);
  LLVMBuildCondBr(c->builder, is_box, join, other);

  box_continue(c, typed);
  LLVMValueRef kind = LLVMBuildAnd(c->builder, gendesc_typeid(c, field_desc),
    LLVMConstInt(c->i32, 3, false), "");
  LLVMValueRef is_inline = LLVMBuildAnd(c->builder,
    LLVMBuildICmp(c->builder, LLVMIntEQ, kind, LLVMConstInt(c->i32, 2, false),
      ""),
    LLVMBuildICmp(c->builder, LLVMIntEQ, gendesc_fieldcount(c, field_desc),
      count, ""), "");

  LLVMValueRef inline_fields = gendesc_fieldptr(c, fields, info);
  LLVMBasicBlockRef typed_end = LLVMGetInsertBlock(c->builder);
  LLVMBuildCondBr(c->builder, is_inline, join, other);

  box_continue(c, join);
  LLVMBasicBlockRef from[2] = {boxed_end, typed_end};
  LLVMValueRef field_lists[2] = {box_fields, inline_fields};
  LLVMValueRef descs[2] = {desc, field_desc};
  *tuple_fields = LLVMBuildPhi(c->builder, c->ptr, "");
  LLVMAddIncoming(*tuple_fields, field_lists, from, 2);
  *tuple_desc = LLVMBuildPhi(c->builder, c->ptr, "");
  LLVMAddIncoming(*tuple_desc, descs, from, 2);
}

// Whether a tuple element at an abstract or concrete position matches the
// tuple type tuple: a boxed or inline tuple of tuple's arity whose elements
// match.
static LLVMValueRef tuple_match(box_gen_t* g, LLVMValueRef fields,
  LLVMValueRef info, LLVMValueRef field_desc, ast_t* tuple)
{
  compile_t* c = g->c;
  LLVMValueRef slot = box_slot(c);
  LLVMBasicBlockRef done = codegen_block(c, "tuple_matched");
  LLVMValueRef tuple_fields;
  LLVMValueRef tuple_desc;
  tuple_at(g, fields, info, field_desc, ast_childcount(tuple), done,
    &tuple_fields, &tuple_desc);
  LLVMBuildStore(c->builder,
    tuple_elements_match(g, tuple_fields, tuple_desc, tuple), slot);
  LLVMBuildBr(c->builder, done);
  box_continue(c, done);
  return LLVMBuildLoad2(c->builder, c->i1, slot, "");
}

// The descriptor of a field's value: the field's descriptor if it isn't NULL,
// otherwise the descriptor of the value loaded from the field, decoding a
// tagged machine word.
static LLVMValueRef value_desc(box_gen_t* g, LLVMValueRef fields,
  LLVMValueRef info, LLVMValueRef field_desc)
{
  compile_t* c = g->c;
  LLVMBasicBlockRef entry = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef loaded = codegen_block(c, "loaded");
  LLVMBasicBlockRef join = codegen_block(c, "desc");
  LLVMBuildCondBr(c->builder, LLVMBuildIsNull(c->builder, field_desc, ""),
    loaded, join);

  box_continue(c, loaded);
  LLVMValueRef value = gendesc_fieldload(c, fields, info);
  LLVMValueRef desc;

  if(gentagged_has_any_taggable(c))
    desc = gentagged_fetch_desc_or_heap_all(c, value, "box");
  else
    desc = gendesc_fetch(c, value);

  LLVMBasicBlockRef loaded_end = LLVMGetInsertBlock(c->builder);
  LLVMBuildBr(c->builder, join);

  box_continue(c, join);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->ptr, "");
  LLVMValueRef values[2] = {field_desc, desc};
  LLVMBasicBlockRef blocks[2] = {entry, loaded_end};
  LLVMAddIncoming(phi, values, blocks, 2);
  return phi;
}

// Whether the value of a field matches the nominal type, ignoring
// capabilities: by descriptor for a struct, by trait bitmap for a trait or
// interface, and by type id, among the reach types of the same nominal type,
// for a class, actor or primitive.
static LLVMValueRef nominal_match(box_gen_t* g, LLVMValueRef fields,
  LLVMValueRef info, LLVMValueRef field_desc, ast_t* type)
{
  compile_t* c = g->c;

  if(is_struct_type(type))
    return is_struct_desc(c, field_desc, type);

  token_id def = ast_id((ast_t*)ast_data(type));
  LLVMValueRef desc = value_desc(g, fields, info, field_desc);

  if((def == TK_INTERFACE) || (def == TK_TRAIT))
    return iface_match(c, desc, type);

  LLVMValueRef id = gendesc_typeid(c, desc);
  LLVMValueRef result = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_next_same_nominal(c->reach, type, &i, c->opt)) != NULL)
    result = box_or(c, result, LLVMBuildICmp(c->builder, LLVMIntEQ, id,
      LLVMConstInt(c->i32, t->type_id, false), ""));

  return (result != NULL) ? result : LLVMConstInt(c->i1, 0, false);
}

// Whether the value of a field matches type, ignoring capabilities: a union
// if any member matches, an intersection if every part does.
static LLVMValueRef value_match(box_gen_t* g, LLVMValueRef fields,
  LLVMValueRef info, LLVMValueRef field_desc, ast_t* type)
{
  compile_t* c = g->c;
  ast_t* unfolded;
  type = unfold_alias(type, &unfolded);
  LLVMValueRef result;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      bool any = ast_id(type) == TK_UNIONTYPE;
      result = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        LLVMValueRef test = value_match(g, fields, info, field_desc, child);
        result = any ? box_or(c, result, test) : box_and(c, result, test);
      }

      if(result == NULL)
        result = LLVMConstInt(c->i1, any ? 0 : 1, false);
      break;
    }

    case TK_TUPLETYPE:
      result = tuple_match(g, fields, info, field_desc, type);
      break;

    case TK_NOMINAL:
      // A bare type matches only a bare field, which the caller tests.
      if(is_bare(type, c->opt))
        result = LLVMConstInt(c->i1, 0, false);
      else
        result = nominal_match(g, fields, info, field_desc, type);
      break;

    default:
      result = LLVMConstInt(c->i1, 0, false);
      break;
  }

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return result;
}

static void box_level(box_gen_t* g, LLVMValueRef box, LLVMValueRef fields,
  LLVMValueRef desc, box_holder_t* holder);

// The struct type at the end of a chain of NullablePointers, and the
// capability to trace it with for a holder member of type, or TK_NONE if
// type isn't a struct.
static token_id struct_target(compile_t* c, ast_t* type, reach_type_t** t)
{
  ast_t* unfolded;
  type = unfold_alias(type, &unfolded);
  token_id cap = TK_NONE;
  *t = NULL;

  if(is_struct_type(type))
  {
    // A copy, so each level can be unfolded and freed in turn.
    ast_t* current = ast_dup(type);
    cap = cap_single(current);

    while(is_nullable_pointer(current))
    {
      ast_t* elem_unfolded;
      ast_t* elem = unfold_alias(ast_child(ast_childidx(current, 2)),
        &elem_unfolded);
      cap = trace_nullable_target_cap(cap, cap_single(elem));
      ast_t* next = ast_dup(elem);

      if(elem_unfolded != NULL)
        ast_free_unattached(elem_unfolded);

      ast_free_unattached(current);
      current = next;
    }

    *t = reach_type(c->reach, current, c->opt);
    ast_free_unattached(current);
  }

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return cap;
}

// Traces a struct, Pointer or NullablePointer element: the members of its
// holder that have a struct type at this position match it by descriptor, so
// each one's capability is known at compile time.
static void box_struct_element(box_gen_t* g, LLVMValueRef fields,
  LLVMValueRef info, box_holder_t* h)
{
  compile_t* c = g->c;
  size_t count = h->count;
  uint8_t* masks = (uint8_t*)ponyint_pool_alloc_size(count);
  reach_type_t** targets = (reach_type_t**)ponyint_pool_alloc_size(
    count * sizeof(reach_type_t*));
  bool* done_member = (bool*)ponyint_pool_alloc_size(count);

  for(size_t m = 0; m < count; m++)
  {
    token_id cap = struct_target(c, h->members[m].type, &targets[m]);
    masks[m] = (cap == TK_NONE) ? 0 : cap_mask(cap);
    done_member[m] = (cap == TK_NONE) || (targets[m] == NULL);
  }

  // Members whose struct targets are the same nominal type, which
  // is_struct_desc matches by the same descriptors, are traced together with
  // their capabilities combined. Only one such group can match the field.
  for(size_t m = 0; m < count; m++)
  {
    if(done_member[m])
      continue;

    reach_type_t* target = targets[m];
    uint8_t* group = (uint8_t*)ponyint_pool_alloc_size(count);
    LLVMValueRef any = NULL;

    for(size_t k = 0; k < count; k++)
    {
      group[k] = 0;

      if(!done_member[k] && ((targets[k] == target) ||
        reach_same_nominal(c->reach, targets[k]->ast, target->ast, c->opt)))
      {
        group[k] = masks[k];
        done_member[k] = true;
        any = box_or(c, any, h->members[k].live);
      }
    }

    LLVMBasicBlockRef trace_block = codegen_block(c, "struct");
    LLVMBasicBlockRef next = codegen_block(c, "struct_done");
    LLVMBuildCondBr(c->builder, any, trace_block, next);
    box_continue(c, trace_block);
    LLVMValueRef object = gendesc_fieldload(c, fields, info);

    if(is_pointer(target->ast))
    {
      LLVMValueRef args[2] = {g->ctx, object};
      gencall_runtime(c, "pony_trace", args, 2, "");
    } else {
      LLVMBasicBlockRef nonnull = codegen_block(c, "nonnull");
      LLVMBuildCondBr(c->builder, LLVMBuildIsNull(c->builder, object, ""),
        next, nonnull);
      box_continue(c, nonnull);
      compile_type_t* c_t = (compile_type_t*)target->c_type;
      box_trace_leaf(g, object, codegen_resolve_global(c, c_t->desc),
        mask_mode(c, combine_masks(c, h, group)));
    }

    LLVMBuildBr(c->builder, next);
    box_continue(c, next);
    ponyint_pool_free_size(count, group);
  }

  ponyint_pool_free_size(count, done_member);
  ponyint_pool_free_size(count * sizeof(reach_type_t*), targets);
  ponyint_pool_free_size(count, masks);
}

// Adds to set every reach type of the same nominal type as a concrete leaf of
// n, which a member's run-time test accepts for that leaf.
static void add_same_nominal_candidates(compile_t* c, reach_type_cache_t* set,
  object_type_t* n)
{
  if(n->id != TK_NOMINAL)
  {
    for(size_t i = 0; i < n->count; i++)
      add_same_nominal_candidates(c, set, &n->children[i]);

    return;
  }

  if(n->abstract)
    return;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_next_same_nominal(c->reach, n->ast, &i, c->opt)) != NULL)
    add_candidate(set, t);
}

typedef struct box_case_t
{
  reach_type_t* type;
  uint8_t* masks;
} box_case_t;

static int compare_box_cases(const void* a, const void* b)
{
  uint32_t l = ((const box_case_t*)a)->type->type_id;
  uint32_t r = ((const box_case_t*)b)->type->type_id;
  return (l < r) ? -1 : ((l > r) ? 1 : 0);
}

// Traces an object element, whose descriptor is desc, with the mode for the
// live members of its holder that can hold its run-time type.
static void box_object_element(box_gen_t* g, LLVMValueRef object,
  LLVMValueRef desc, box_holder_t* h)
{
  compile_t* c = g->c;
  size_t count = h->count;
  object_type_t* types = (object_type_t*)ponyint_pool_alloc_size(
    count * sizeof(object_type_t));
  reach_type_cache_t set;
  reach_type_cache_init(&set, 16);

  for(size_t m = 0; m < count; m++)
  {
    object_type_init(c, &types[m], h->members[m].type);
    add_candidates(&set, &types[m]);
    add_same_nominal_candidates(c, &set, &types[m]);
  }

  size_t size = reach_type_cache_size(&set);
  size_t alloc = ((size > 0) ? size : 1) * sizeof(box_case_t);
  box_case_t* cases = (box_case_t*)ponyint_pool_alloc_size(alloc);
  size_t ncases = 0;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* k;

  while((k = reach_type_cache_next(&set, &i)) != NULL)
  {
    // Only a class's mode changes how the runtime traces it.
    if(!object_mode_matters(k))
      continue;

    cases[ncases].type = k;
    cases[ncases].masks = (uint8_t*)ponyint_pool_alloc_size(count);

    for(size_t m = 0; m < count; m++)
    {
      trace_caps_t caps = {false, false, false, false};
      add_object_caps(c, &caps, &types[m], k);
      cases[ncases].masks[m] = caps_mask(&caps);
    }

    ncases++;
  }

  qsort(cases, ncases, sizeof(box_case_t), compare_box_cases);

  // Each member's default is its most common mask, so a holder with an Any
  // member has a case only for each class whose mask differs. A tie goes to
  // the lower mask.
  uint8_t* defaults = (uint8_t*)ponyint_pool_alloc_size(count);

  for(size_t m = 0; m < count; m++)
  {
    size_t counts[16] = {0};

    for(size_t j = 0; j < ncases; j++)
      counts[cases[j].masks[m]]++;

    uint8_t best = 0;

    for(uint8_t v = 1; v < 16; v++)
    {
      if(counts[v] > counts[best])
        best = v;
    }

    defaults[m] = best;
  }

  LLVMBasicBlockRef join = codegen_block(c, "object_mode");
  LLVMBasicBlockRef fallback = codegen_block(c, "default");
  size_t nswitch = 0;

  for(size_t j = 0; j < ncases; j++)
  {
    if(memcmp(cases[j].masks, defaults, count) != 0)
      nswitch++;
  }

  LLVMValueRef sw = NULL;

  if(nswitch > 0)
  {
    sw = LLVMBuildSwitch(c->builder, gendesc_typeid(c, desc), fallback,
      (unsigned)nswitch);
  } else {
    LLVMBuildBr(c->builder, fallback);
  }

  LLVMValueRef* masks = (LLVMValueRef*)ponyint_pool_alloc_size(
    (nswitch + 1) * sizeof(LLVMValueRef));
  LLVMBasicBlockRef* froms = (LLVMBasicBlockRef*)ponyint_pool_alloc_size(
    (nswitch + 1) * sizeof(LLVMBasicBlockRef));
  size_t nmasks = 0;

  for(size_t j = 0; j < ncases; j++)
  {
    if(memcmp(cases[j].masks, defaults, count) == 0)
      continue;

    LLVMBasicBlockRef block = codegen_block(c, "case");
    LLVMAddCase(sw, LLVMConstInt(c->i32, cases[j].type->type_id, false),
      block);
    box_continue(c, block);
    masks[nmasks] = combine_masks(c, h, cases[j].masks);
    froms[nmasks] = LLVMGetInsertBlock(c->builder);
    nmasks++;
    LLVMBuildBr(c->builder, join);
  }

  box_continue(c, fallback);
  masks[nmasks] = combine_masks(c, h, defaults);
  froms[nmasks] = LLVMGetInsertBlock(c->builder);
  nmasks++;
  LLVMBuildBr(c->builder, join);

  box_continue(c, join);
  LLVMValueRef mask = LLVMBuildPhi(c->builder, c->i8, "");
  LLVMAddIncoming(mask, masks, froms, (unsigned)nmasks);
  box_trace_leaf(g, object, desc, mask_mode(c, mask));

  ponyint_pool_free_size((nswitch + 1) * sizeof(LLVMBasicBlockRef), froms);
  ponyint_pool_free_size((nswitch + 1) * sizeof(LLVMValueRef), masks);
  ponyint_pool_free_size(count, defaults);

  for(size_t j = 0; j < ncases; j++)
    ponyint_pool_free_size(count, cases[j].masks);

  ponyint_pool_free_size(alloc, cases);
  reach_type_cache_destroy(&set);

  for(size_t m = 0; m < count; m++)
    object_type_destroy(&types[m]);

  ponyint_pool_free_size(count * sizeof(object_type_t), types);
}

// Whether any member of h has a struct type (structs) or a non-struct type
// (!structs) at this position.
static bool holder_has(compile_t* c, box_holder_t* h, bool structs)
{
  for(size_t m = 0; m < h->count; m++)
  {
    reach_type_t* t;

    if((struct_target(c, h->members[m].type, &t) != TK_NONE) == structs)
      return true;
  }

  return false;
}

// Whether a value held through type can be a tuple: type has a tuple member
// or an empty-interface member.
static bool type_may_hold_tuple(compile_t* c, ast_t* type)
{
  ast_t* tuples;
  ast_t* ifaces;
  trace_holder_split(type, &tuples, &ifaces, c->opt);
  bool any = (ast_childcount(tuples) > 0) || (ast_childcount(ifaces) > 0);
  ast_free_unattached(tuples);
  ast_free_unattached(ifaces);
  return any;
}

static bool holder_may_hold_tuple(compile_t* c, box_holder_t* h)
{
  for(size_t m = 0; m < h->count; m++)
  {
    if(type_may_hold_tuple(c, h->members[m].type))
      return true;
  }

  return false;
}

// Traces element i of a tuple of arity n, held through h.
static void box_element(box_gen_t* g, LLVMValueRef fields, LLVMValueRef desc,
  size_t n, size_t i, box_holder_t* h)
{
  compile_t* c = g->c;
  LLVMBasicBlockRef next = codegen_block(c, "next_element");
  LLVMValueRef bare = gendesc_tuple_field_is_bare(c, desc, n, i);

  if(bare != NULL)
  {
    LLVMBasicBlockRef not_bare = codegen_block(c, "not_bare");
    LLVMBuildCondBr(c->builder, bare, next, not_bare);
    box_continue(c, not_bare);
  }

  LLVMValueRef info = gendesc_fieldinfo(c, desc, i);
  LLVMValueRef field_desc = gendesc_fielddesc(c, info);

  if(holder_has(c, h, true))
    box_struct_element(g, fields, info, h);

  if(holder_has(c, h, false))
  {
    bool tuples = holder_may_hold_tuple(c, h);
    LLVMBasicBlockRef object_block = codegen_block(c, "element_object");
    LLVMValueRef objects[2];
    LLVMValueRef object_descs[2];
    LLVMBasicBlockRef object_from[2];
    LLVMBasicBlockRef pointer = codegen_block(c, "pointer");
    LLVMBasicBlockRef typed = codegen_block(c, "typed");
    LLVMBuildCondBr(c->builder, LLVMBuildIsNull(c->builder, field_desc, ""),
      pointer, typed);

    // An abstract position holds a pointer: an object, a boxed tuple or
    // machine word, or a tagged machine word, which has nothing to trace.
    box_continue(c, pointer);
    LLVMValueRef value = gendesc_fieldload(c, fields, info);

    if(gentagged_has_any_taggable(c))
    {
      LLVMBasicBlockRef heap = codegen_block(c, "heap");
      LLVMBuildCondBr(c->builder, gentagged_is_tagged(c, value), next, heap);
      box_continue(c, heap);
    }

    LLVMValueRef value_desc = gendesc_fetch(c, value);
    LLVMBasicBlockRef nested = tuples ? codegen_block(c, "nested") : NULL;
    LLVMValueRef boxes[2];
    LLVMValueRef field_lists[2];
    LLVMValueRef descs[2];
    LLVMBasicBlockRef nested_from[2];

    objects[0] = value;
    object_descs[0] = value_desc;

    if(tuples)
    {
      boxes[0] = value;
      field_lists[0] = gendesc_ptr_to_fields(c, value, value_desc);
      descs[0] = value_desc;
      nested_from[0] = LLVMGetInsertBlock(c->builder);
      LLVMBuildCondBr(c->builder,
        LLVMBuildIsNotNull(c->builder, gendesc_fieldlist(c, value_desc), ""),
        nested, object_block);
    } else {
      LLVMBuildBr(c->builder, object_block);
    }

    object_from[0] = LLVMGetInsertBlock(c->builder);

    // A concrete position: by its type id, an inline tuple (4n + 2), a
    // machine word (4n), an object (odd) or a struct (-1), traced above.
    box_continue(c, typed);
    LLVMValueRef id = gendesc_typeid(c, field_desc);
    LLVMValueRef kind = LLVMBuildAnd(c->builder, id,
      LLVMConstInt(c->i32, 3, false), "");
    LLVMBasicBlockRef typed_object = codegen_block(c, "typed_object");

    if(tuples)
    {
      boxes[1] = LLVMConstNull(c->ptr);
      field_lists[1] = gendesc_fieldptr(c, fields, info);
      descs[1] = field_desc;
      nested_from[1] = LLVMGetInsertBlock(c->builder);
    }

    LLVMValueRef sw = LLVMBuildSwitch(c->builder, kind, typed_object, 2);
    LLVMAddCase(sw, LLVMConstInt(c->i32, 0, false), next);
    LLVMAddCase(sw, LLVMConstInt(c->i32, 2, false), tuples ? nested : next);

    box_continue(c, typed_object);
    LLVMBasicBlockRef traced = codegen_block(c, "typed_traced");
    LLVMBuildCondBr(c->builder, LLVMBuildICmp(c->builder, LLVMIntEQ, id,
      LLVMConstInt(c->i32, (uint32_t)-1, false), ""), next, traced);
    box_continue(c, traced);
    objects[1] = gendesc_fieldload(c, fields, info);
    object_descs[1] = field_desc;
    object_from[1] = LLVMGetInsertBlock(c->builder);
    LLVMBuildBr(c->builder, object_block);

    // A tuple, boxed at an abstract position or inline at a concrete one, is
    // traced by the same code.
    if(tuples)
    {
      box_continue(c, nested);
      LLVMValueRef box = LLVMBuildPhi(c->builder, c->ptr, "");
      LLVMAddIncoming(box, boxes, nested_from, 2);
      LLVMValueRef nested_fields = LLVMBuildPhi(c->builder, c->ptr, "");
      LLVMAddIncoming(nested_fields, field_lists, nested_from, 2);
      LLVMValueRef nested_desc = LLVMBuildPhi(c->builder, c->ptr, "");
      LLVMAddIncoming(nested_desc, descs, nested_from, 2);
      box_gen_t inner = *g;
      inner.top = false;
      inner.top_traced = NULL;
      box_level(&inner, box, nested_fields, nested_desc, h);
      LLVMBuildBr(c->builder, next);
    }

    box_continue(c, object_block);
    LLVMValueRef object = LLVMBuildPhi(c->builder, c->ptr, "");
    LLVMAddIncoming(object, objects, object_from, 2);
    LLVMValueRef object_desc = LLVMBuildPhi(c->builder, c->ptr, "");
    LLVMAddIncoming(object_desc, object_descs, object_from, 2);
    box_object_element(g, object, object_desc, h);
  }

  LLVMBuildBr(c->builder, next);
  box_continue(c, next);
}

// Traces the elements of a tuple of arity n, given the live bit of each tuple
// member of that arity.
static void box_elements(box_gen_t* g, LLVMValueRef box, LLVMValueRef fields,
  LLVMValueRef desc, size_t n, box_holder_t* tuples, LLVMValueRef* live,
  box_holder_t* ifaces)
{
  compile_t* c = g->c;

  // The box itself is traced as opaque: the elements are traced one by one.
  if(!LLVMIsNull(box) && !g->top)
  {
    LLVMBasicBlockRef boxed = codegen_block(c, "box_visit");
    LLVMBasicBlockRef visited = codegen_block(c, "box_visited");
    LLVMBuildCondBr(c->builder, LLVMBuildIsNotNull(c->builder, box, ""),
      boxed, visited);
    box_continue(c, boxed);
    LLVMValueRef args[4] = {g->ctx, box, desc,
      LLVMConstInt(c->i32, PONY_TRACE_OPAQUE, false)};
    gencall_runtime(c, "pony_traceknown", args, 4, "");
    LLVMBuildBr(c->builder, visited);
    box_continue(c, visited);
  }

  for(size_t i = 0; i < n; i++)
  {
    box_holder_t h;
    box_holder_init(&h);

    for(size_t m = 0; m < tuples->count; m++)
    {
      if(ast_childcount(tuples->members[m].type) == n)
      {
        box_holder_add(&h,
          ast_dup(ast_childidx(tuples->members[m].type, i)), live[m]);
        h.members[h.count - 1].matched = true;
      }
    }

    for(size_t m = 0; m < ifaces->count; m++)
      box_holder_add(&h, ast_dup(ifaces->members[m].type),
        ifaces->members[m].live);

    box_element(g, fields, desc, n, i, &h);
    box_holder_destroy(&h);
  }
}

// Returns the shared mask as a constant when every interface member that isn't
// tag has the same mask, and otherwise returns mask, the run-time combination.
// On box_level_body's no-tuple path no tag member is live, because
// box_level_body walks the value as opaque when one is. A value the level holds
// has a live non-tag interface member there, so the run-time mask equals the
// shared mask. leaf_mode applies any upgrade to the constant mode as it does to
// a run-time one.
static LLVMValueRef known_mask(compile_t* c, box_holder_t* ifaces,
  const uint8_t* masks, LLVMValueRef mask)
{
  uint8_t only = 0;

  for(size_t m = 0; m < ifaces->count; m++)
  {
    if(trace_member_cap(ifaces->members[m].type) == TK_TAG)
      continue;

    if((only != 0) && (only != masks[m]))
      return mask;

    only = masks[m];
  }

  if(only == 0)
    return mask;

  return LLVMConstInt(c->i8, only, false);
}

static void box_level_body(box_gen_t* g, LLVMValueRef box,
  LLVMValueRef fields, LLVMValueRef desc, box_holder_t* tuples,
  box_holder_t* ifaces)
{
  compile_t* c = g->c;
  LLVMBasicBlockRef done = codegen_block(c, "level_done");

  // A live tag interface member makes the whole value opaque.
  LLVMValueRef tag = NULL;

  for(size_t m = 0; m < ifaces->count; m++)
  {
    if(trace_member_cap(ifaces->members[m].type) == TK_TAG)
      tag = box_or(c, tag, ifaces->members[m].live);
  }

  if(tag != NULL)
  {
    LLVMBasicBlockRef opaque = codegen_block(c, "opaque");
    LLVMBasicBlockRef rest = codegen_block(c, "rest");
    LLVMBuildCondBr(c->builder, tag, opaque, rest);
    box_continue(c, opaque);
    box_walk(g, box, fields, desc,
      LLVMConstInt(c->i32, PONY_TRACE_OPAQUE, false));
    LLVMBuildBr(c->builder, done);
    box_continue(c, rest);
  }

  // Pool sizes, never 0.
  size_t ntuples = (tuples->count > 0) ? tuples->count : 1;
  size_t nifaces = (ifaces->count > 0) ? ifaces->count : 1;

  // The interface members' masks, for a value that no tuple member holds.
  uint8_t* iface_masks = (uint8_t*)ponyint_pool_alloc_size(nifaces);

  for(size_t m = 0; m < ifaces->count; m++)
    iface_masks[m] = cap_mask(trace_member_cap(ifaces->members[m].type));

  LLVMBasicBlockRef no_tuple = codegen_block(c, "no_tuple");
  LLVMValueRef* live = (LLVMValueRef*)ponyint_pool_alloc_size(
    ntuples * sizeof(LLVMValueRef));

  // A value of one arity can match only the tuple members of that arity.
  size_t* arities = (size_t*)ponyint_pool_alloc_size(
    ntuples * sizeof(size_t));
  size_t narities = 0;

  for(size_t m = 0; m < tuples->count; m++)
  {
    size_t n = ast_childcount(tuples->members[m].type);
    bool seen = false;

    for(size_t a = 0; a < narities; a++)
      seen |= arities[a] == n;

    if(!seen)
      arities[narities++] = n;
  }

  if(narities > 0)
  {
    LLVMValueRef sw = LLVMBuildSwitch(c->builder, gendesc_fieldcount(c, desc),
      no_tuple, (unsigned)narities);

    for(size_t a = 0; a < narities; a++)
    {
      size_t n = arities[a];
      LLVMBasicBlockRef arity_block = codegen_block(c, "arity");
      LLVMAddCase(sw, LLVMConstInt(c->i32, n, false), arity_block);
      box_continue(c, arity_block);

      // A tuple that only one tuple member can hold, with no interface
      // member, matches that member without a test.
      bool only = (tuples->count == 1) && (ifaces->count == 0);
      LLVMValueRef any = NULL;

      for(size_t m = 0; m < tuples->count; m++)
      {
        live[m] = LLVMConstInt(c->i1, 0, false);
        ast_t* tuple = tuples->members[m].type;

        if(ast_childcount(tuple) != n)
          continue;

        live[m] = tuples->members[m].live;

        if(!only && !tuples->members[m].matched)
          live[m] = LLVMBuildAnd(c->builder, live[m],
            tuple_elements_match(g, fields, desc, tuple), "");

        any = box_or(c, any, live[m]);
      }

      LLVMBasicBlockRef elements = codegen_block(c, "elements");
      LLVMBuildCondBr(c->builder, any, elements, no_tuple);
      box_continue(c, elements);
      box_elements(g, box, fields, desc, n, tuples, live, ifaces);
      LLVMBuildBr(c->builder, done);
    }
  } else {
    LLVMBuildBr(c->builder, no_tuple);
  }

  // No tuple member holds the value: walk it with the interface members'
  // mode. Every value matches some member of its holder, so a value with no
  // live member means the matching is wrong: a program built with --debug
  // traps here. Any other build walks such a value with the mode of
  // known_mask's constant mask, or as opaque when the mask isn't constant.
  // Neither walk is safe for a tuple with a bare or struct element.
  box_continue(c, no_tuple);
  LLVMValueRef mask = combine_masks(c, ifaces, iface_masks);

  if(!c->opt->release)
  {
    LLVMValueRef none = LLVMBuildICmp(c->builder, LLVMIntEQ, mask,
      LLVMConstInt(c->i8, 0, false), "");
    LLVMBasicBlockRef trap_block = codegen_block(c, "unheld");
    LLVMBasicBlockRef held = codegen_block(c, "held");
    LLVMBuildCondBr(c->builder, none, trap_block, held);
    box_continue(c, trap_block);
    codegen_trap(c);
    box_continue(c, held);
  }

  box_walk(g, box, fields, desc, mask_mode(c, known_mask(c, ifaces,
    iface_masks, mask)));
  LLVMBuildBr(c->builder, done);
  box_continue(c, done);

  ponyint_pool_free_size(ntuples * sizeof(size_t), arities);
  ponyint_pool_free_size(ntuples * sizeof(LLVMValueRef), live);
  ponyint_pool_free_size(nifaces, iface_masks);
}

// Traces a boxed tuple (box not NULL) or an inline tuple at fields, whose
// descriptor is desc, held through the members of holder.
static void box_level(box_gen_t* g, LLVMValueRef box, LLVMValueRef fields,
  LLVMValueRef desc, box_holder_t* holder)
{
  compile_t* c = g->c;
  box_holder_t tuples;
  box_holder_t ifaces;
  box_holder_init(&tuples);
  box_holder_init(&ifaces);

  for(size_t m = 0; m < holder->count; m++)
  {
    ast_t* t;
    ast_t* in;
    trace_holder_split(holder->members[m].type, &t, &in, c->opt);
    LLVMValueRef live = holder->members[m].live;

    // An element type with one tuple member, no interface member and no
    // intersection member is known to match already, so its tuple member
    // needs no test here.
    bool matched = holder->members[m].matched &&
      (ast_childcount(t) == 1) && (ast_childcount(in) == 0) &&
      !has_isect(holder->members[m].type);

    for(ast_t* x = ast_child(t); x != NULL; x = ast_sibling(x))
    {
      // The same tuple type from several members is one member live when
      // any of them is.
      bool merged = false;

      for(size_t k = 0; (k < tuples.count) && !merged; k++)
      {
        if((tuples.members[k].matched == matched) &&
          holder_type_same(tuples.members[k].type, x, keys_unordered(c)))
        {
          tuples.members[k].live = LLVMBuildOr(c->builder,
            tuples.members[k].live, live, "");
          merged = true;
        }
      }

      if(!merged)
      {
        box_holder_add(&tuples, ast_dup(x), live);
        tuples.members[tuples.count - 1].matched = matched;
      }
    }

    // An interface member holds a tuple whose type reach counts among its
    // subtypes, which leaves out a tuple with a struct element.
    for(ast_t* x = ast_child(in); x != NULL; x = ast_sibling(x))
    {
      LLVMValueRef test = live;

      if(ast_id(x) == TK_ISECTTYPE)
      {
        for(ast_t* p = ast_child(x); p != NULL; p = ast_sibling(p))
          test = LLVMBuildAnd(c->builder, test, iface_match(c, desc, p), "");
      } else {
        test = LLVMBuildAnd(c->builder, test, iface_match(c, desc, x), "");
      }

      // The same interface type from several members, such as an Any iso
      // that every level of a nested holder repeats, is one member live when
      // any of them is.
      bool merged = false;

      for(size_t k = 0; (k < ifaces.count) && !merged; k++)
      {
        if(holder_type_same(ifaces.members[k].type, x, keys_unordered(c)))
        {
          ifaces.members[k].live = LLVMBuildOr(c->builder,
            ifaces.members[k].live, test, "");
          merged = true;
        }
      }

      if(!merged)
        box_holder_add(&ifaces, ast_dup(x), test);
    }

    ast_free_unattached(t);
    ast_free_unattached(in);
  }

  // Code can take a value out through a live iso or trn interface member and
  // write its leaves, and matching ignores capabilities, so a tuple member
  // with val elements can be live for the same value. So while such a member
  // is live, every immutable leaf below it is traced as mutable, which also
  // reaches every field an immutable trace reaches.
  // trace_unique_tuple_modes in tracemode.c states this rule for the unit
  // tests; if the two differ, those tests pin a rule this doesn't emit.
  box_gen_t trace = *g;

  for(size_t m = 0; m < ifaces.count; m++)
  {
    token_id cap = trace_member_cap(ifaces.members[m].type);

    if((cap == TK_ISO) || (cap == TK_TRN))
      trace.upgrade = box_or(c, trace.upgrade, ifaces.members[m].live);
  }

  box_level_body(&trace, box, fields, desc, &tuples, &ifaces);

  box_holder_destroy(&tuples);
  box_holder_destroy(&ifaces);
}

// Traces the boxed tuple object, whose descriptor is desc, held through type.
static void trace_box(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  LLVMValueRef desc, ast_t* type, LLVMValueRef traced)
{
  box_gen_t g = {c, ctx, NULL, true, traced};
  box_holder_t holder;
  box_holder_init(&holder);
  box_holder_add(&holder, ast_dup(type), LLVMConstInt(c->i1, 1, false));
  box_level(&g, object, gendesc_ptr_to_fields(c, object, desc), desc,
    &holder);
  box_holder_destroy(&holder);
}

// The body of the trace function for a union that is stored as the tuple type
// `stored`. It gets a pointer to the elements.
static void stored_union_trace_body(compile_t* c, holder_trace_t* h,
  ast_t* stored)
{
  codegen_startfun(c, h->fun, NULL, NULL, NULL, false);
  LLVMValueRef ctx = LLVMGetParam(h->fun, 0);
  LLVMValueRef fields = LLVMGetParam(h->fun, 1);
  LLVMBasicBlockRef done = codegen_block(c, "done");

  reach_type_t* t = reach_type(c->reach, stored, c->opt);
  pony_assert(t != NULL);
  LLVMValueRef desc = codegen_resolve_global(c,
    ((compile_type_t*)t->c_type)->desc);

  if(takes_fallback(c))
  {
    trace_by_members(c, ctx, fields, desc, h->type, done);
  } else {
    box_gen_t g = {c, ctx, NULL, false, NULL};
    box_holder_t holder;
    box_holder_init(&holder);
    box_holder_add(&holder, ast_dup(h->type), LLVMConstInt(c->i1, 1, false));
    box_level(&g, LLVMConstNull(c->ptr), fields, desc, &holder);
    box_holder_destroy(&holder);
    LLVMBuildBr(c->builder, done);
  }

  LLVMMoveBasicBlockAfter(done, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, done);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

static void holder_trace_body(compile_t* c, holder_trace_t* h)
{
  ast_t* stored = type_with_storage(h->type, c->opt);

  if((stored != NULL) && (type_stored_union(stored) != NULL))
  {
    stored_union_trace_body(c, h, stored);
    ast_free_unattached(stored);
    return;
  }

  ast_free_unattached(stored);
  codegen_startfun(c, h->fun, NULL, NULL, NULL, false);
  LLVMValueRef ctx = LLVMGetParam(h->fun, 0);
  LLVMValueRef object = LLVMGetParam(h->fun, 1);
  LLVMBasicBlockRef done = codegen_block(c, "done");

  if(gentagged_has_any_taggable(c))
  {
    LLVMBasicBlockRef heap = codegen_block(c, "heap");
    LLVMBuildCondBr(c->builder, gentagged_is_tagged(c, object), done, heap);
    LLVMPositionBuilderAtEnd(c->builder, heap);
  }

  // When two nominal types are one type at run time but their type arguments
  // aren't equivalent, a match can take a readable reference out of a value
  // that a tag member holds, and reach can leave a type out of the run-time
  // types of a holder that can hold it. trace_caps_mode and the switch on the
  // type id don't cover either. So every holder in such a program tests the
  // value against each member, and intersections are traced by
  // isect_trace_by_parts.
  if(takes_fallback(c))
  {
    trace_by_members(c, ctx, object, NULL, h->type, done);
  } else {
    // Only a tuple's descriptor has a field list. A boxed tuple is traced by
    // testing it against the members that can hold a box, and any other
    // object with the mode for its run-time type.
    LLVMValueRef desc = gendesc_fetch(c, object);
    bool boxes = holder_may_hold_box(c, h->type) &&
      type_may_hold_tuple(c, h->type);

    if(!boxes)
    {
      trace_object_by_mode(c, ctx, object, desc, h->type, done);
    } else {
      LLVMBasicBlockRef box_block = codegen_block(c, "box");
      LLVMBasicBlockRef object_block = codegen_block(c, "object");
      LLVMBuildCondBr(c->builder,
        LLVMBuildIsNotNull(c->builder, gendesc_fieldlist(c, desc), ""),
        box_block, object_block);

      LLVMPositionBuilderAtEnd(c->builder, object_block);
      trace_object_by_mode(c, ctx, object, desc, h->type, done);

      // The box is visited here, before its element code runs. When reach finds
      // a type with a traced element among those the holder can hold, a box
      // with a traced element goes through the runtime's (box, key) cache with
      // this function as the key: its walk depends only on the holder type and
      // the box, so a hit means this trace has already walked the box this
      // way.
      LLVMMoveBasicBlockAfter(box_block, LLVMGetInsertBlock(c->builder));
      LLVMPositionBuilderAtEnd(c->builder, box_block);
      LLVMBasicBlockRef elements = codegen_block(c, "box_elements");
      LLVMValueRef traced = NULL;
      LLVMBasicBlockRef flagged = NULL;

      if(holder_may_hold_traced_box(c, h->type))
      {
        flagged = codegen_block(c, "box_flagged");
        LLVMBasicBlockRef unflagged = codegen_block(c, "box_unflagged");
        LLVMBuildCondBr(c->builder, gendesc_has_traced_element(c, desc),
          flagged, unflagged);
        LLVMPositionBuilderAtEnd(c->builder, flagged);
        LLVMBuildCondBr(c->builder, call_trace_box(c, ctx, object, h->fun),
          elements, done);
        LLVMPositionBuilderAtEnd(c->builder, unflagged);
      } else {
        // Reach can leave a type out, so the element code tests the flag at
        // run time and walks a box whose type reach left out.
        traced = gendesc_has_traced_element(c, desc);
      }

      visit_box(c, ctx, object, desc);
      LLVMBasicBlockRef visited_from = LLVMGetInsertBlock(c->builder);
      LLVMBuildBr(c->builder, elements);
      LLVMPositionBuilderAtEnd(c->builder, elements);

      if(flagged != NULL)
      {
        // The element code's walk test reuses what the branch above tested.
        traced = LLVMBuildPhi(c->builder, c->i1, "traced");
        LLVMValueRef values[2] = {LLVMConstInt(c->i1, 1, false),
          LLVMConstInt(c->i1, 0, false)};
        LLVMBasicBlockRef blocks[2] = {flagged, visited_from};
        LLVMAddIncoming(traced, values, blocks, 2);
      }

      trace_box(c, ctx, object, desc, h->type, traced);
      LLVMBuildBr(c->builder, done);
    }
  }

  LLVMMoveBasicBlockAfter(done, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, done);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

// Declares one of the functions for tracing with one mode in the first module,
// the first time a site needs it.
static LLVMValueRef mode_fun(compile_t* c, LLVMValueRef* fun, const char* name,
  LLVMTypeRef type, bool pony_abi)
{
  if(*fun == NULL)
    *fun = trace_fun_decl(c, name, type, pony_abi);

  return codegen_resolve_function(c, *fun);
}

// Returns the function that traces a value with the mode `mode`, whatever its
// run-time type. That function visits a boxed tuple as opaque and, if the
// tuple has a traced element, walks its elements with `mode` through the
// runtime, which limits how often a walk runs on a box. For opaque, it's
// TraceTag.
static LLVMValueRef trace_as_fun(compile_t* c, int mode, bool routed)
{
  pony_assert((mode >= 0) && (mode < TRACE_MODE_COUNT));
  char name[32];

  if(mode == PONY_TRACE_OPAQUE)
    snprintf(name, sizeof(name), "%s%s",
      routed ? "TraceTagRouted" : "TraceTag", mode_suffix[mode]);
  else
    snprintf(name, sizeof(name), "%s%s",
      routed ? "TraceAsRouted" : "TraceAs", mode_suffix[mode]);

  LLVMValueRef* fun = routed ? &c->trace_as_routed_fn[mode] :
    &c->trace_as_fn[mode];
  return mode_fun(c, fun, name, c->trace_fn, true);
}

// Returns the function that a send calls to trace an argument whose holder is
// traced as an unknown val or mutable, with the mode `mode`. It traces a boxed
// tuple as emit_trace_top does.
static LLVMValueRef trace_top_fun(compile_t* c, int mode, bool routed)
{
  pony_assert((mode >= 0) && (mode < TRACE_MODE_COUNT));
  char name[32];
  snprintf(name, sizeof(name), "%s%s", routed ? "TraceTopRouted" : "TraceTop",
    mode_suffix[mode]);
  LLVMValueRef* fun = routed ? &c->trace_top_routed_fn[mode] :
    &c->trace_top_fn[mode];
  return mode_fun(c, fun, name, c->trace_fn, true);
}

// The walk with the mode `mode` over a box's elements. The runtime calls it
// from its trace stack, so it has the C convention.
static LLVMValueRef tuple_walk_fun(compile_t* c, int mode)
{
  pony_assert((mode >= 0) && (mode < TRACE_MODE_COUNT));
  char name[32];
  snprintf(name, sizeof(name), "TupleWalk%s", mode_suffix[mode]);
  return mode_fun(c, &c->tuple_walk_fn[mode], name, c->trace_fn,
    false);
}

// The walk with the mode `mode` over a tuple's fields.
static LLVMValueRef tuple_walk_fields_fun(compile_t* c, int mode,
  LLVMTypeRef* type)
{
  pony_assert((mode >= 0) && (mode < TRACE_MODE_COUNT));
  LLVMTypeRef params[3] = {c->ptr, c->ptr, c->ptr};
  *type = LLVMFunctionType(c->void_type, params, 3, false);
  char name[32];
  snprintf(name, sizeof(name), "TupleWalkFields%s", mode_suffix[mode]);
  return mode_fun(c, &c->tuple_walk_fields_fn[mode], name, *type,
    true);
}

static void call_tuple_walk_fields(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef fields, LLVMValueRef desc, int mode)
{
  LLVMTypeRef type;
  LLVMValueRef fun = tuple_walk_fields_fun(c, mode, &type);
  LLVMValueRef args[3] = {ctx, fields, desc};
  codegen_call(c, type, fun, args, 3, true);
}

// Traces the boxed tuple `box` opaquely and walks its elements with `mode`.
static void call_trace_tuple(compile_t* c, LLVMValueRef ctx, LLVMValueRef box,
  int mode)
{
  LLVMValueRef args[3];
  args[0] = ctx;
  args[1] = box;
  args[2] = tuple_walk_fun(c, mode);
  gencall_runtime(c, "ponyint_trace_tuple", args, 3, "");
}

// Visits a boxed tuple with a traced element through the runtime's (box, key)
// cache and returns an i1: whether the caller walks the box now. A cache hit
// skips the walk, so key must name the caller's walk exactly.
static LLVMValueRef call_trace_box(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef box, LLVMValueRef key)
{
  LLVMValueRef args[3] = {ctx, box, key};
  return gencall_runtime(c, "ponyint_trace_box", args, 3, "");
}

static void trace_as_body(compile_t* c, LLVMValueRef fun, int mode,
  bool routed)
{
  codegen_startfun(c, fun, NULL, NULL, NULL, false);
  LLVMValueRef ctx = LLVMGetParam(fun, 0);
  LLVMValueRef object = LLVMGetParam(fun, 1);
  LLVMBasicBlockRef done = codegen_block(c, "done");

  if(gentagged_has_any_taggable(c))
  {
    LLVMBasicBlockRef heap = codegen_block(c, "heap");
    LLVMBuildCondBr(c->builder, gentagged_is_tagged(c, object), done, heap);
    LLVMPositionBuilderAtEnd(c->builder, heap);
  }

  // Only a tuple's descriptor has a field list. A box is always visited as
  // opaque, and a walk gives its elements the mode.
  LLVMValueRef desc = gendesc_fetch(c, object);
  LLVMValueRef is_box = LLVMBuildIsNotNull(c->builder,
    gendesc_fieldlist(c, desc), "");
  LLVMBasicBlockRef box_block = codegen_block(c, "box");
  LLVMBasicBlockRef object_block = codegen_block(c, "object");
  LLVMBuildCondBr(c->builder, is_box, box_block, object_block);

  // A box with no traced element is only visited.
  LLVMPositionBuilderAtEnd(c->builder, box_block);
  LLVMBasicBlockRef walk_block = codegen_block(c, "walk");
  LLVMBasicBlockRef visit_block = codegen_block(c, "visit");
  LLVMBuildCondBr(c->builder, gendesc_has_traced_element(c, desc), walk_block,
    visit_block);
  LLVMPositionBuilderAtEnd(c->builder, walk_block);
  call_trace_tuple(c, ctx, object, mode);
  LLVMBuildBr(c->builder, done);
  LLVMPositionBuilderAtEnd(c->builder, visit_block);
  visit_box(c, ctx, object, desc);
  LLVMBuildBr(c->builder, done);

  LLVMPositionBuilderAtEnd(c->builder, object_block);
  trace_unknown_mode(c, ctx, object, mode, routed);
  LLVMBuildBr(c->builder, done);

  LLVMPositionBuilderAtEnd(c->builder, done);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

// Traces object, held through a holder traced as an unknown val or mutable,
// with mode, then branches to done: skips a tagged pointer, visits a boxed
// tuple without a traced element as opaque, passes a boxed tuple with one to
// ponyint_trace_box and walks its elements with mode when that returns true,
// and traces any other object with mode.
static void emit_trace_top(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  int mode, bool routed, LLVMBasicBlockRef done)
{
  if(gentagged_has_any_taggable(c))
  {
    LLVMBasicBlockRef heap = codegen_block(c, "heap");
    LLVMBuildCondBr(c->builder, gentagged_is_tagged(c, object), done, heap);
    LLVMPositionBuilderAtEnd(c->builder, heap);
  }

  // Only a tuple's descriptor has a field list.
  LLVMValueRef desc = gendesc_fetch(c, object);
  LLVMBasicBlockRef box_block = codegen_block(c, "box");
  LLVMBasicBlockRef object_block = codegen_block(c, "object");
  LLVMBuildCondBr(c->builder,
    LLVMBuildIsNotNull(c->builder, gendesc_fieldlist(c, desc), ""), box_block,
    object_block);

  // The key is the mode's TupleWalk function: the walk depends only on the
  // mode.
  LLVMPositionBuilderAtEnd(c->builder, box_block);
  LLVMBasicBlockRef flagged = codegen_block(c, "flagged");
  LLVMBasicBlockRef visit_block = codegen_block(c, "visit");
  LLVMBuildCondBr(c->builder, gendesc_has_traced_element(c, desc), flagged,
    visit_block);
  LLVMPositionBuilderAtEnd(c->builder, visit_block);
  visit_box(c, ctx, object, desc);
  LLVMBuildBr(c->builder, done);
  LLVMPositionBuilderAtEnd(c->builder, flagged);
  LLVMBasicBlockRef walk_block = codegen_block(c, "walk");
  LLVMBuildCondBr(c->builder,
    call_trace_box(c, ctx, object, tuple_walk_fun(c, mode)), walk_block, done);
  LLVMPositionBuilderAtEnd(c->builder, walk_block);
  call_tuple_walk_fields(c, ctx, gendesc_ptr_to_fields(c, object, desc), desc,
    mode);
  LLVMBuildBr(c->builder, done);

  LLVMPositionBuilderAtEnd(c->builder, object_block);
  trace_unknown_mode(c, ctx, object, mode, routed);
  LLVMBuildBr(c->builder, done);
}

static void trace_top_body(compile_t* c, LLVMValueRef fun, int mode,
  bool routed)
{
  codegen_startfun(c, fun, NULL, NULL, NULL, false);
  LLVMBasicBlockRef done = codegen_block(c, "done");
  emit_trace_top(c, LLVMGetParam(fun, 0), LLVMGetParam(fun, 1), mode, routed,
    done);
  LLVMPositionBuilderAtEnd(c->builder, done);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

static void tuple_walk_body(compile_t* c, int mode)
{
  LLVMValueRef fun = c->tuple_walk_fn[mode];
  codegen_startfun(c, fun, NULL, NULL, NULL, false);
  LLVMValueRef ctx = LLVMGetParam(fun, 0);
  LLVMValueRef box = LLVMGetParam(fun, 1);
  LLVMValueRef desc = gendesc_fetch(c, box);
  call_tuple_walk_fields(c, ctx, gendesc_ptr_to_fields(c, box, desc), desc,
    mode);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

static int compare_tuple_type_ids(const void* a, const void* b)
{
  uint32_t x = (*(reach_type_t* const*)a)->type_id;
  uint32_t y = (*(reach_type_t* const*)b)->type_id;
  return (x > y) - (x < y);
}

// Whether no element of tuple type t, at any inline depth, is a struct or a
// bare type.
static bool elements_walkable(reach_type_t* t)
{
  for(uint32_t e = 0; e < t->field_count; e++)
  {
    reach_type_t* ft = t->fields[e].type;

    if((ft->type_id == (uint32_t)-1) || (ft->bare_method != NULL))
      return false;

    if((ft->underlying == TK_TUPLETYPE) && !elements_walkable(ft))
      return false;
  }

  return true;
}

// Whether tuple type t gets a case in TupleWalkFields: t has a traced element
// and reach records an interface among its supertypes (reach keeps a concrete
// type's supertypes in its subtypes map). A boxed tuple reaches a walk through
// an interface member, an unknown holder type such as Any, or an abstract
// element of a walked box, so these are the boxes the walks see. A walk also
// receives inline tuples, and any type without a case takes the loop; a case
// runs only for the one type its type id names. A tuple can provide only an
// empty interface, and only when each element is a subtype of it, so such a
// tuple has no struct, Pointer, NullablePointer or bare-lambda element: each
// element is an object, a boxed tuple, an inline tuple or a machine word.
// elements_walkable keeps a type that breaks this out of the cases.
static bool walk_receives(reach_type_t* t)
{
  if((t->underlying != TK_TUPLETYPE) ||
    ((((compile_type_t*)t->c_type)->embed_flags &
      PONY_TUPLE_HAS_TRACED_ELEMENT) == 0) || !elements_walkable(t))
    return false;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* super;

  while((super = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(super->underlying == TK_INTERFACE)
      return true;
  }

  return false;
}

// Traces the elements of a tuple of type t at fields with mode. Each element is
// classified as tuple_walk_fields_body's loop classifies it at run time,
// because make_field_list builds the loop's field list from the same type. Two
// kinds of element get no trace here that the loop traces: an inline tuple
// with no traced element and a primitive that isn't a machine word. Neither
// needs a trace (TRACE_PRIMITIVE).
static void walk_tuple_elements(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef fields, reach_type_t* t, int mode)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  for(uint32_t e = 0; e < t->field_count; e++)
  {
    reach_type_t* ft = t->fields[e].type;
    compile_type_t* f_c_t = (compile_type_t*)ft->c_type;
    LLVMValueRef ptr = LLVMBuildStructGEP2(c->builder, c_t->primitive,
      fields, e, "");

    if(f_c_t->desc == NULL)
    {
      LLVMValueRef args[2];
      args[0] = ctx;
      args[1] = LLVMBuildLoad2(c->builder, c->ptr, ptr, "");
      codegen_call(c, c->trace_fn, trace_as_fun(c, mode, true), args, 2,
        true);
      continue;
    }

    switch(ft->type_id & 3)
    {
      case 2:
        if((f_c_t->embed_flags & PONY_TUPLE_HAS_TRACED_ELEMENT) != 0)
          walk_tuple_elements(c, ctx, ptr, ft, mode);
        break;

      case 0:
        break;

      default:
      {
        if(ft->underlying != TK_PRIMITIVE)
          gentrace_known(c, ctx, LLVMBuildLoad2(c->builder, c->ptr, ptr, ""),
            ft, mode);
        break;
      }
    }
  }
}

// Whether tuple types a and b have the same element reach types, so that
// walk_tuple_elements gives them the same code. Tuples that differ only in
// their elements' capabilities are separate reach types.
static bool same_elements(reach_type_t* a, reach_type_t* b)
{
  if(a->field_count != b->field_count)
    return false;

  for(uint32_t e = 0; e < a->field_count; e++)
  {
    if(a->fields[e].type != b->fields[e].type)
      return false;
  }

  return true;
}

// Branches on desc's type id to a case for each tuple type a walk can receive,
// and leaves the builder at the block for any other descriptor. Types with the
// same element reach types share a case. Cases go to the types with the
// lowest type ids, up to GENTRACE_TUPLE_WALK_CASES distinct cases.
static void walk_known_tuples(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef fields, LLVMValueRef desc, int mode)
{
  size_t count = 0;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if(walk_receives(t))
      count++;
  }

  if(count == 0)
    return;

  reach_type_t** types = (reach_type_t**)ponyint_pool_alloc_size(
    count * sizeof(reach_type_t*));
  size_t n = 0;
  i = HASHMAP_BEGIN;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if(walk_receives(t))
      types[n++] = t;
  }

  qsort(types, count, sizeof(reach_type_t*), compare_tuple_type_ids);

  // The first type of each distinct case, and its block.
  reach_type_t* firsts[GENTRACE_TUPLE_WALK_CASES];
  LLVMBasicBlockRef blocks[GENTRACE_TUPLE_WALK_CASES];
  size_t cases = 0;
  LLVMBasicBlockRef other = codegen_block(c, "other_tuple");
  LLVMValueRef sw = LLVMBuildSwitch(c->builder, gendesc_typeid(c, desc), other,
    (unsigned)count);

  for(size_t k = 0; k < count; k++)
  {
    size_t m = 0;

    while((m < cases) && !same_elements(firsts[m], types[k]))
      m++;

    if(m == cases)
    {
      if(cases == GENTRACE_TUPLE_WALK_CASES)
        continue;

      firsts[cases] = types[k];
      blocks[cases] = codegen_block(c, "known_tuple");
      LLVMPositionBuilderAtEnd(c->builder, blocks[cases]);
      walk_tuple_elements(c, ctx, fields, types[k], mode);
      LLVMBuildRetVoid(c->builder);
      cases++;
    }

    LLVMAddCase(sw, LLVMConstInt(c->i32, types[k]->type_id, false),
      blocks[m]);
  }

  ponyint_pool_free_size(count * sizeof(reach_type_t*), types);
  LLVMPositionBuilderAtEnd(c->builder, other);
}

// Walks a tuple's fields with the function's mode.
static void tuple_walk_fields_body(compile_t* c, int mode)
{
  LLVMValueRef fun = c->tuple_walk_fields_fn[mode];
  codegen_startfun(c, fun, NULL, NULL, NULL, false);
  LLVMValueRef ctx = LLVMGetParam(fun, 0);
  LLVMValueRef fields = LLVMGetParam(fun, 1);
  LLVMValueRef desc = LLVMGetParam(fun, 2);

  walk_known_tuples(c, ctx, fields, desc, mode);

  LLVMValueRef count = gendesc_fieldcount(c, desc);
  LLVMValueRef list = gendesc_fieldlist(c, desc);
  LLVMBasicBlockRef entry = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef cond = codegen_block(c, "cond");
  LLVMBasicBlockRef body = codegen_block(c, "body");
  LLVMBasicBlockRef next = codegen_block(c, "next");
  LLVMBasicBlockRef done = codegen_block(c, "done");
  LLVMBuildBr(c->builder, cond);

  LLVMPositionBuilderAtEnd(c->builder, cond);
  LLVMValueRef i = LLVMBuildPhi(c->builder, c->i32, "");
  LLVMValueRef zero = LLVMConstInt(c->i32, 0, false);
  LLVMAddIncoming(i, &zero, &entry, 1);
  LLVMValueRef more = LLVMBuildICmp(c->builder, LLVMIntULT, i, count, "");
  LLVMBuildCondBr(c->builder, more, body, done);

  LLVMPositionBuilderAtEnd(c->builder, body);
  LLVMValueRef info = gendesc_fieldinfo_at(c, list, i);
  LLVMValueRef field_desc = gendesc_fielddesc(c, info);
  LLVMValueRef field_ptr = gendesc_fieldptr(c, fields, info);

  LLVMBasicBlockRef pointer_block = codegen_block(c, "pointer");
  LLVMBasicBlockRef typed_block = codegen_block(c, "typed");
  LLVMBuildCondBr(c->builder, LLVMBuildIsNull(c->builder, field_desc, ""),
    pointer_block, typed_block);

  // An element of an abstract type is a pointer: an object, a boxed tuple or
  // a boxed machine word, or a tagged pointer.
  LLVMPositionBuilderAtEnd(c->builder, pointer_block);
  LLVMValueRef args[2];
  args[0] = ctx;
  args[1] = gendesc_fieldload(c, fields, info);
  codegen_call(c, c->trace_fn, trace_as_fun(c, mode, true), args, 2, true);
  LLVMBuildBr(c->builder, next);

  // A concrete element: by its type id, an inline tuple (4n + 2), a machine
  // word (4n) or an object (odd).
  LLVMPositionBuilderAtEnd(c->builder, typed_block);
  LLVMValueRef id = gendesc_typeid(c, field_desc);
  LLVMValueRef kind = LLVMBuildAnd(c->builder, id,
    LLVMConstInt(c->i32, 3, false), "");
  LLVMBasicBlockRef inline_block = codegen_block(c, "inline");
  LLVMBasicBlockRef object_block = codegen_block(c, "object");
  LLVMValueRef sw = LLVMBuildSwitch(c->builder, kind, object_block, 2);
  LLVMAddCase(sw, LLVMConstInt(c->i32, 2, false), inline_block);
  LLVMAddCase(sw, LLVMConstInt(c->i32, 0, false), next);

  LLVMPositionBuilderAtEnd(c->builder, inline_block);
  call_tuple_walk_fields(c, ctx, field_ptr, field_desc, mode);
  LLVMBuildBr(c->builder, next);

  LLVMPositionBuilderAtEnd(c->builder, object_block);

  // A struct (type id -1) has no object header, and no tuple these walks see
  // has a struct element.
  if(!c->opt->release)
  {
    LLVMValueRef is_struct = LLVMBuildICmp(c->builder, LLVMIntEQ, id,
      LLVMConstInt(c->i32, (uint32_t)-1, false), "");
    LLVMBasicBlockRef trap_block = codegen_block(c, "struct");
    LLVMBasicBlockRef traced_block = codegen_block(c, "traced");
    LLVMBuildCondBr(c->builder, is_struct, trap_block, traced_block);
    LLVMPositionBuilderAtEnd(c->builder, trap_block);
    codegen_trap(c);
    LLVMPositionBuilderAtEnd(c->builder, traced_block);
  }

  LLVMValueRef known[4];
  known[0] = ctx;
  known[1] = gendesc_fieldload(c, fields, info);
  known[2] = field_desc;
  known[3] = LLVMConstInt(c->i32, mode, false);
  gencall_runtime(c, "pony_traceknown_routed", known, 4, "");
  LLVMBuildBr(c->builder, next);

  LLVMPositionBuilderAtEnd(c->builder, next);
  LLVMValueRef inc = LLVMBuildAdd(c->builder, i, LLVMConstInt(c->i32, 1, false),
    "");
  LLVMBasicBlockRef next_end = LLVMGetInsertBlock(c->builder);
  LLVMAddIncoming(i, &inc, &next_end, 1);
  LLVMBuildBr(c->builder, cond);

  LLVMPositionBuilderAtEnd(c->builder, done);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

static bool needs_body(LLVMValueRef fun)
{
  return (fun != NULL) && (LLVMCountBasicBlocks(fun) == 0);
}

void gentrace_holder_bodies(compile_t* c)
{
  pony_assert(!c->holder_traces_done);

  if(c->per_module_count > 0)
    codegen_switch_module(c, 0);

  size_t count = holder_traces_size(&c->holder_traces);

  // In the order the functions were requested, so the output doesn't depend
  // on where the holder types are in memory.
  for(holder_trace_t* h = c->holder_trace_first; h != NULL; h = h->next)
  {
    holder_trace_body(c, h);

    // A body traces nested values itself, never through another holder
    // function.
    pony_assert(holder_traces_size(&c->holder_traces) == count);
  }

  (void)count;

  // A body emitted here can declare another of these functions, so this loop
  // emits bodies until every declared function has one.
  bool emitted = true;

  while(emitted)
  {
    emitted = false;

    for(tuple_matcher_t* m = c->tuple_matchers; m != NULL; m = m->next)
    {
      if(needs_body(m->fun))
      {
        tuple_matcher_body(c, m);
        emitted = true;
      }
    }

    for(int mode = 0; mode < TRACE_MODE_COUNT; mode++)
    {
      if(needs_body(c->trace_as_fn[mode]))
      {
        trace_as_body(c, c->trace_as_fn[mode], mode, false);
        emitted = true;
      }

      if(needs_body(c->trace_as_routed_fn[mode]))
      {
        trace_as_body(c, c->trace_as_routed_fn[mode], mode, true);
        emitted = true;
      }

      if(needs_body(c->trace_top_fn[mode]))
      {
        trace_top_body(c, c->trace_top_fn[mode], mode, false);
        emitted = true;
      }

      if(needs_body(c->trace_top_routed_fn[mode]))
      {
        trace_top_body(c, c->trace_top_routed_fn[mode], mode, true);
        emitted = true;
      }

      if(needs_body(c->tuple_walk_fn[mode]))
      {
        tuple_walk_body(c, mode);
        emitted = true;
      }

      if(needs_body(c->tuple_walk_fields_fn[mode]))
      {
        tuple_walk_fields_body(c, mode);
        emitted = true;
      }
    }
  }

  while(c->tuple_matchers != NULL)
  {
    tuple_matcher_t* m = c->tuple_matchers;
    c->tuple_matchers = m->next;
    ast_free_unattached(m->type);
    POOL_FREE(tuple_matcher_t, m);
  }

  c->holder_traces_done = true;
}

// Whether a value held through type can be a boxed tuple, and with traced,
// one with an element the GC traces: some such tuple type is among its
// run-time types, or the type has no reach type, so its run-time types are
// unknown.
static bool may_hold_box(compile_t* c, ast_t* type, bool traced)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if(t == NULL)
    return true;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if((sub->underlying == TK_TUPLETYPE) && (!traced ||
      ((((compile_type_t*)sub->c_type)->embed_flags &
        PONY_TUPLE_HAS_TRACED_ELEMENT) != 0)))
      return true;
  }

  return false;
}

static bool holder_may_hold_box(compile_t* c, ast_t* type)
{
  return may_hold_box(c, type, false);
}

static bool holder_may_hold_traced_box(compile_t* c, ast_t* type)
{
  return may_hold_box(c, type, true);
}

// Traces a value held through type, a holder traced as an unknown val or
// mutable, such as Any val, Any iso, (Any val | None) or an empty interface:
// its trace has the mode mode whatever the value's run-time type. A boxed
// tuple's descriptor can have no trace function, so a value that can be one
// is traced by code that walks its elements.
static void trace_top(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  int mode, ast_t* type, bool send)
{
  // A boxed tuple with no traced element has nothing to walk, and its visit
  // can have any mode.
  if(!holder_may_hold_traced_box(c, type))
  {
    trace_unknown(c, ctx, value, mode, type);
    return;
  }

  bool routed = may_be_routed(c, type);

  // At a send, one call keeps the send in one basic block, so the optimiser
  // can still merge consecutive sends. Elsewhere, the trace is inline, which
  // keeps an object's trace one runtime call.
  if(send)
  {
    LLVMValueRef args[2] = {ctx, value};
    codegen_call(c, c->trace_fn, trace_top_fun(c, mode, routed), args, 2, true);
    return;
  }

  LLVMBasicBlockRef done = codegen_block(c, "traced");
  emit_trace_top(c, ctx, value, mode, routed, done);
  LLVMMoveBasicBlockAfter(done, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, done);
}

static void gentrace_site(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* holder, bool send)
{
  holder_info_t h;
  holder_info_init(c, &h, holder);
  ast_t* type = h.type;

  switch(h.method)
  {
    case TRACE_NONE:
      pony_assert(0);
      break;

    // A machine-word holder holds the raw word, which has no heap object.
    case TRACE_MACHINE_WORD:
      pony_assert(LLVMGetTypeKind(LLVMTypeOf(value)) != LLVMPointerTypeKind);
      break;

    case TRACE_PRIMITIVE:
      break;

    case TRACE_NULLABLE_POINTER:
      trace_nullable_pointer_target(c, ctx, value, type, false);
      break;

    case TRACE_VAL_KNOWN:
      trace_known(c, ctx, value, type, PONY_TRACE_IMMUTABLE);
      break;

    case TRACE_VAL_UNKNOWN:
      trace_top(c, ctx, value, PONY_TRACE_IMMUTABLE, type, send);
      break;

    case TRACE_MUT_KNOWN:
      trace_known(c, ctx, value, type, PONY_TRACE_MUTABLE);
      break;

    case TRACE_MUT_UNKNOWN:
      trace_top(c, ctx, value, PONY_TRACE_MUTABLE, type, send);
      break;

    case TRACE_TAG_KNOWN:
      trace_known(c, ctx, value, type, PONY_TRACE_OPAQUE);
      break;

    case TRACE_TAG_UNKNOWN:
      if(holder_may_hold_box(c, type))
      {
        LLVMValueRef args[2];
        args[0] = ctx;
        args[1] = value;
        codegen_call(c, c->trace_fn,
          trace_as_fun(c, PONY_TRACE_OPAQUE, may_be_routed(c, type)), args, 2,
          true);
      } else {
        trace_unknown(c, ctx, value, PONY_TRACE_OPAQUE, type);
      }
      break;

    case TRACE_DYNAMIC:
    {
      LLVMValueRef args[2];
      args[0] = ctx;
      args[1] = value;
      codegen_call(c, c->trace_fn, holder_trace_fun(c, h.members), args, 2,
        true);
      break;
    }

    case TRACE_TUPLE:
      if(type_stored_union(type) != NULL)
        trace_stored_union(c, ctx, value, type, h.members);
      else
        trace_tuple(c, ctx, value, type, send);
      break;
  }

  holder_info_free(&h);
}

void gentrace(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* holder)
{
  gentrace_site(c, ctx, value, holder, false);
}

void gentrace_send(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* holder)
{
  gentrace_site(c, ctx, value, holder, true);
}
