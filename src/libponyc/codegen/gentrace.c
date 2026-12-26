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
#include "../type/overlap.h"
#include "../type/subtype.h"
#include "../type/typeforms.h"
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

static bool holder_may_hold_box(compile_t* c, ast_t* type);
static bool holder_may_hold_traced_box(compile_t* c, ast_t* type);
static LLVMValueRef call_trace_box(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef box, LLVMValueRef key);

// Whether the program takes the fallback: reach->any_typeargs_differ is set
// when two types are one type at run time and the type checker doesn't treat
// them as equivalent, because comparing them takes too many steps. Such a
// program keeps tuple trace functions, and traces intersections
// by parts. The trace mode of a class held through a union or an intersection,
// in a tuple element too, comes from what code can match out of that type
// (probed_object_mode) and not from the capabilities of its members.
//
// TODO(#8086): when the cause above is gone, remove takes_fallback,
// probed_holder_t, the functions that take one apart from member_mask, and
// mode_mask. From member_mask, remove `probe` and match_shared. Then remove
// what only those use, here and in matchtype.c, and compile_t's traced_type.
// Also remove shared_types and what uses it, overlap_any_cap_sub in overlap.c,
// members_conflict, shared_code_forms, and compile_t's trace_owner,
// trace_written, shared_holder and shared_forms.
static bool takes_fallback(compile_t* c)
{
  return c->reach->any_typeargs_differ;
}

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
    }
  }

  return trace;
}

// The trace for an intersection from its parts' traces: a val part makes it
// val, then a ref or box part makes it mutable, then a tag part makes it tag.
// This is how the trace for an intersection was chosen before trace_isect_cap,
// kept for programs that take the fallback (see takes_fallback).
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

static ast_t* unfold_alias(ast_t* type, ast_t** unfolded);

// Traces the target of the NullablePointer at object, whose type is type, if
// it isn't null, with the capability that trace_nullable_target_cap gives, and
// a nested NullablePointer's target the same way.
static void trace_nullable_pointer_target(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, ast_t* type)
{
  ast_t* unfolded_type;
  type = unfold_alias(type, &unfolded_type);
  pony_assert(ast_id(type) == TK_NOMINAL);

  ast_t* unfolded;
  ast_t* elem = unfold_alias(ast_child(ast_childidx(type, 2)), &unfolded);
  pony_assert(ast_id(elem) == TK_NOMINAL);

  token_id cap = trace_nullable_target_cap(cap_single(type),
    cap_single(elem));
  ast_t* target = replace_cap_and_ephemeral(elem, cap, TK_NONE);

  LLVMValueRef test = LLVMBuildIsNull(c->builder, object, "");
  LLVMBasicBlockRef is_false = codegen_block(c, "");
  LLVMBasicBlockRef is_true = codegen_block(c, "");
  LLVMBuildCondBr(c->builder, test, is_true, is_false);

  LLVMPositionBuilderAtEnd(c->builder, is_false);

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


static void trace_with_desc(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, LLVMValueRef desc, bool routed, int mutability)
{
  LLVMValueRef args[4];
  args[0] = ctx;
  args[1] = object;
  args[2] = desc;
  args[3] = LLVMConstInt(c->i32, mutability, false);
  gencall_runtime(c, routed ? "pony_traceknown_routed" : "pony_traceknown",
    args, 4, "");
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

  trace_with_desc(c, ctx, object, codegen_resolve_global(c, c_t->desc),
    (c_t->embed_flags & PONY_EMBED_ROUTED) != 0, mutability);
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
    // A boxed tuple is never embedded, but a walk of the box traces its
    // elements. So a tuple counts as routed when one of its elements can be.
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

#define TRACE_MODE_COUNT (PONY_TRACE_OPAQUE + 1)

pony_static_assert((PONY_TRACE_MUTABLE == 0) &&
  (PONY_TRACE_IMMUTABLE == 1) && (PONY_TRACE_OPAQUE == 2),
  "trace modes are ordered from the one that traces the most");

// Which iso and trn types some type arguments hold.
enum
{
  UNIQUE_PLAIN = 1 << 0,
  UNIQUE_EPHEMERAL = 1 << 1,
  UNIQUE_ALIASED = 1 << 2,
  UNIQUE_ANY = UNIQUE_PLAIN | UNIQUE_EPHEMERAL | UNIQUE_ALIASED
};

// The set of UNIQUE_* values for the iso and trn types in `type`, which is a
// type argument or a list of them.
static uint8_t unique_types(ast_t* type)
{
  uint8_t set = 0;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      AST_GET_CHILDREN(type, package, id, args, cap, eph);
      set = unique_types(args);

      if((ast_id(cap) != TK_ISO) && (ast_id(cap) != TK_TRN))
        return set;

      switch(ast_id(eph))
      {
        case TK_EPHEMERAL: return set | UNIQUE_EPHEMERAL;
        case TK_ALIASED: return set | UNIQUE_ALIASED;
        default: return set | UNIQUE_PLAIN;
      }
    }

    case TK_TYPEALIASREF:
    {
      if(typealias_is_recursive((ast_t*)ast_data(type)))
        return UNIQUE_ANY;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return UNIQUE_ANY;

      set = unique_types(unfolded);
      ast_free_unattached(unfolded);
      return set;
    }

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    set |= unique_types(child);

  return set;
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
    "the compiler makes this check only in some programs: when it can't decide "
    "whether two type arguments of a generic type are the same. Using the same "
    "type argument in each place avoids the check");
  matchtype_note_stopped(&frame, type, STOPPED_COMPARE, indet->operand,
    indet->pattern, c->opt);
  codegen_hold_report(c, REPORT_TRACE, type, NULL, NULL, &frame);
}

// Reports, once for each type, that code shared by several types would need two
// trace modes for the type (see members_conflict).
static void report_conflicting_trace(compile_t* c)
{
  ast_t* type = c->shared_holder;
  errorframe_t frame = NULL;
  ast_error_frame(&frame, type,
    "the compiler can't decide how to trace a value of this type for garbage "
    "collection: it is in generic code that is used with type arguments that "
    "differ only in ^, such as G[C iso] and G[C iso^]. For one of them, the "
    "program can read an object that it can't read for the other");
  ast_error_frame(&frame, type, "type to trace: %s",
    ast_print_type(type, c->opt->strtab));
  ast_error_frame(&frame, type,
    "to compile this, use the same type argument in each place");
  codegen_hold_report(c, REPORT_TRACE, type, NULL, NULL, &frame);
}

// Whether code can extract pattern from orig, by either of two probes:
// is_extractable_subtype_only, and is_extractable, which uses could_overlap. If
// the answer of is_extractable rests on a check that stopped before it decided,
// the trace could follow too little or read another actor's fields, so that is
// a compile error.
static bool probe_extractable(compile_t* c, ast_t* orig, ast_t* pattern)
{
  bool r =
    is_extractable_subtype_only(orig, pattern, c->opt) == MATCHTYPE_ACCEPT;
  match_indet_t indet = {false, NULL, NULL};

  if(is_extractable(orig, pattern, &indet, c->opt) == MATCHTYPE_ACCEPT)
    r = true;

  if(indet.set)
    report_undecided_trace(c, &indet);

  match_indet_clear(&indet);
  return r;
}

// Whether code can extract the nominal type pattern from orig with the
// capability cap, which it gives to pattern.
static bool extractable_as(compile_t* c, ast_t* orig, ast_t* pattern,
  token_id cap)
{
  type_replace_cap(pattern, cap);
  return probe_extractable(c, orig, pattern);
}

// The trace mode for a value that orig holds as pattern with the capability
// cap: the mode for the first of iso, ref, val, box and tag that code can
// extract the value with, or -1 if code can't extract it with any of them. It
// leaves out iso and ref when cap isn't iso, val when cap isn't iso or val, and
// box when cap is tag. It changes the capability of pattern.
static int probe_trace_mode(compile_t* c, ast_t* orig, ast_t* pattern,
  token_id cap)
{
  // A trn member that can hold the same object as an iso member keeps code from
  // extracting it as iso, but not as ref.
  if((cap == TK_ISO) && (extractable_as(c, orig, pattern, TK_ISO) ||
    extractable_as(c, orig, pattern, TK_REF)))
    return PONY_TRACE_MUTABLE;

  if(((cap == TK_ISO) || (cap == TK_VAL)) &&
    extractable_as(c, orig, pattern, TK_VAL))
    return PONY_TRACE_IMMUTABLE;

  // Code that can read a value as box reads fields that no other actor changes:
  // the object is this actor's, or a val. That can be so for an iso or val
  // member that code can't extract as iso or val, because a box member can hold
  // the same object. When code can't read it as box, the object can be another
  // actor's, held as a tag member.
  if((cap != TK_TAG) && extractable_as(c, orig, pattern, TK_BOX))
    return PONY_TRACE_MUTABLE;

  if(extractable_as(c, orig, pattern, TK_TAG))
    return PONY_TRACE_OPAQUE;

  return -1;
}

// The trace mode for a value that orig holds as the nominal type, or -1 if code
// can't extract it.
static int trace_cap_nominal(compile_t* c, ast_t* type, ast_t* orig)
{
  pony_assert(ast_id(type) == TK_NOMINAL);

  // An iso! or trn! member is probed as tag or box: its object can be a live
  // iso or trn. The probe tests the pattern without ephemerality, because orig
  // is the consumed holder type.
  token_id cap = cap_single(type);
  ast_t* pattern = ast_dup(type);
  type_set_eph(pattern, TK_NONE);
  int mode = probe_trace_mode(c, orig, pattern, cap);
  ast_free_unattached(pattern);
  return mode;
}

// Whether trace mode a is stronger than trace mode b: it traces more of the
// object. -1, for a value that code can't extract at all, is the weakest.
static bool stronger_mode(int a, int b)
{
  if(a < 0)
    return false;

  return (b < 0) || (a < b);
}

// The trace mode for an object of the class type sub that orig holds as type.
static int class_trace_mode(compile_t* c, ast_t* sub, ast_t* type,
  ast_t* orig)
{
  // The run-time type stands in for type, with the capability of type's alias.
  ast_t* probe = replace_cap_and_ephemeral(sub, cap_single(type), TK_NONE);
  int mode = trace_cap_nominal(c, probe, orig);
  ast_free_unattached(probe);
  return mode;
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

// Whether holder keys compare union and intersection members in any order. In a
// program that takes the fallback, member order can change an object's trace
// mode (see probed_leaves_mode), so its keys keep the order.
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
    // walk. In a program that takes the fallback, reach can miss that a holder
    // can hold a box, and the runtime then traces the box through its
    // descriptor.
    if(!takes_fallback(c))
      return;
  }

  c_t->trace_fn = codegen_addfun(c, genname_trace(t->name, c->opt->strtab),
    c->trace_fn, true);
}

// Replaces each iso! with tag and each trn! with box, in *type and in its
// union, intersection and tuple members, and unfolds the type aliases among
// them so tracing probes see normalized alias capabilities directly. Type
// arguments keep their capabilities. The caller must own *type.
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

  // The set that shared_code_forms gives for the code that traces with this
  // function.
  uint8_t shared_forms;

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

// Whether `ast` has an A! for a type parameter A, also in the body of an alias
// that it uses.
static bool writes_aliased_param(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_TYPEPARAMREF:
      return type_eph(ast) == TK_ALIASED;

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(ast);

      if((type_eph(ast) == TK_ALIASED) || typealias_is_recursive(def))
        return true;

      ast_t* body = typealias_body(def);

      if((body == NULL) || writes_aliased_param(body))
        return true;
      break;
    }

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(writes_aliased_param(child))
      return true;
  }

  return false;
}

// TODO(#8086): types whose type arguments differ in a ^ don't share code, so
// nothing should need this, shared_types or members_conflict.
//
// Whether the code being generated is shared by types whose type arguments
// differ only in a ^, or can be shared by such methods. The result is 0 if not,
// or if nothing in the code is made from an A!. Otherwise it is the set of
// UNIQUE_EPHEMERAL and UNIQUE_PLAIN for the type arguments that the code was
// generated with (see members_conflict).
static uint8_t shared_code_forms(compile_t* c)
{
  if(!takes_fallback(c))
    return 0;

  uint8_t forms = 0;
  ast_t* written = NULL;

  if(c->trace_owner != NULL)
  {
    if(!c->trace_owner->typeargs_differ)
      return 0;

    written = (c->trace_written != NULL) ? c->trace_written :
      (ast_t*)ast_data(c->trace_owner->ast);
    forms = unique_types(ast_childidx(c->trace_owner->ast, 2)) &
      (UNIQUE_EPHEMERAL | UNIQUE_PLAIN);
  } else {
    // This is the function that generates a method's body, or one that traces
    // the variables of that body. Reach doesn't record all the type arguments
    // that the program uses with a method.
    compile_frame_t* f = c->frame;

    while((f != NULL) && (f->reach_method == NULL))
      f = f->prev;

    if(f == NULL)
      return 0;

    deferred_reification_t* fun = f->reach_method->fun;

    if(fun->type_typeargs != NULL)
      forms |= unique_types(fun->type_typeargs);

    if(fun->method_typeargs != NULL)
      forms |= unique_types(fun->method_typeargs);

    // A method made from a default argument has a scope and no parent.
    ast_t* members = f->reach_method->is_default_arg ?
      ast_scope_parent(fun->ast) : ast_parent(fun->ast);
    written = (members != NULL) ? ast_parent(members) : NULL;
    forms &= UNIQUE_EPHEMERAL;
  }

  return ((forms != 0) && (written != NULL) && writes_aliased_param(written)) ?
    forms : 0;
}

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
    h->shared_forms = 0;
    h->next = NULL;
    h->fun = trace_fun_decl(c, name, c->trace_fn, true);

    holder_traces_putindex(&c->holder_traces, h, index);

    if(c->holder_trace_last == NULL)
      c->holder_trace_first = h;
    else
      c->holder_trace_last->next = h;

    c->holder_trace_last = h;
  }

  h->shared_forms |= shared_code_forms(c);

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

  // For a nominal in a program that takes the fallback: see shared_types.
  // NULL in any other program.
  reach_type_cache_t* shared;

  // For a union or an intersection: its members.
  size_t count;
  object_type_t* children;

  // The unfolded alias this node was built from, if any.
  ast_t* owned;
};

// For a nominal type `type` of a holder, the run-time types that `type` doesn't
// match, but that a holder that shares its code can hold as this member.
//
// If a G[X iso] and a G[X iso^] shared their code, it would have the types of
// only one of the two. Inside G[A], a Box[(A | None)] or a Box[A!] is another
// type for each of them. The two types differ only in the ^ and the ! of their
// iso and trn type arguments, and in the order of a union.
//
// Such a type can also be one that no holder has as this member. So a trace
// uses these types only for a value that no member matches.
typedef struct shared_types_t
{
  const char* name;
  reach_type_cache_t types;
  struct shared_types_t* next;
} shared_types_t;

static bool is_abstract_nominal(ast_t* type)
{
  token_id def = ast_id((ast_t*)ast_data(type));
  return (def == TK_INTERFACE) || (def == TK_TRAIT);
}

typedef struct keyed_type_t
{
  const char* key;
  reach_type_t* type;
} keyed_type_t;

static void init_keyed_types(compile_t* c)
{
  size_t count = 0;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* k;

  while(reach_types_next(&c->reach->types, &i) != NULL)
    count++;

  c->keyed_types = (keyed_type_t*)ponyint_pool_alloc_size(
    (count + 1) * sizeof(keyed_type_t));
  c->keyed_type_count = 0;
  c->keyed_type_alloc = count + 1;
  i = HASHMAP_BEGIN;

  while((k = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if((ast_id(k->ast) != TK_NOMINAL) || is_abstract_nominal(k->ast) ||
      (unique_types(ast_childidx(k->ast, 2)) == 0))
      continue;

    const char* key = type_form_key(k->ast, KEY_IGNORES_EPH_AND_ALIASED,
      c->opt->strtab);

    if(key != NULL)
    {
      keyed_type_t keyed = {key, k};
      c->keyed_types[c->keyed_type_count++] = keyed;
    }
  }
}

static void add_shared_type(shared_types_t* s, reach_type_t* k)
{
  size_t index = HASHMAP_UNKNOWN;

  if(reach_type_cache_get(&s->types, k, &index) == NULL)
    reach_type_cache_putindex(&s->types, k, index);
}

// Gives each iso and trn type in `type`, a type argument or a list of them, the
// ephemerality `to` if it has the ephemerality `from`.
static void replace_unique_eph(ast_t* type, token_id from, token_id to)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    if(typealias_is_recursive((ast_t*)ast_data(type)))
      return;

    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return;

    ast_replace(&type, unfolded);
    replace_unique_eph(type, from, to);
    return;
  }

  ast_t* children = type;

  if(ast_id(type) == TK_NOMINAL)
  {
    token_id cap = type_cap(type);

    if(((cap == TK_ISO) || (cap == TK_TRN)) && (type_eph(type) == from))
      type_set_eph(type, to);

    children = ast_childidx(type, 2);
  }

  ast_t* child = ast_child(children);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);
    replace_unique_eph(child, from, to);
    child = next;
  }
}

// Whether the run-time type k provides a trait or an interface with this key.
static bool provides_key(compile_t* c, reach_type_t* k, ast_t* def,
  const char* key)
{
  ast_t* provided = ast_from(k->ast, TK_ISECTTYPE);
  subtype_append_provided(k->ast, provided, c->opt);
  bool r = false;

  for(ast_t* p = ast_child(provided); (p != NULL) && !r; p = ast_sibling(p))
    r = (ast_data(p) == def) && (type_form_key(p, KEY_IGNORES_EPH_AND_ALIASED,
      c->opt->strtab) == key);

  ast_free_unattached(provided);
  return r;
}

// Adds the shared types of the trait or interface `type`.
static void add_shared_subtypes(compile_t* c, shared_types_t* s, ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);
  reach_type_t* t = reach_type(c->reach, type, c->opt);
  const char* key = type_form_key(type, KEY_IGNORES_EPH_AND_ALIASED,
    c->opt->strtab);

  // An A! is an X iso! in a G[X iso] and an X iso in a G[X iso^].
  ast_t* others[2] = {ast_dup(type), ast_dup(type)};
  replace_unique_eph(ast_childidx(others[0], 2), TK_NONE, TK_ALIASED);
  replace_unique_eph(ast_childidx(others[1], 2), TK_ALIASED, TK_NONE);
  bool methods = ast_id(def) == TK_INTERFACE;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* k;

  while((k = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if((ast_id(k->ast) != TK_NOMINAL) || ((k->underlying != TK_CLASS) &&
      (k->underlying != TK_ACTOR) && (k->underlying != TK_PRIMITIVE)) ||
      ((t != NULL) && reach_has_subtype(t, k)))
      continue;

    bool shared = (key != NULL) && provides_key(c, k, def, key);

    // The first check is faster than the others and rules out most types.
    if(!shared && methods &&
      (overlap_any_cap_sub(k->ast, type, c->opt) != OVERLAP_NO))
    {
      for(size_t j = 0; (j < 2) && !shared; j++)
        shared =
          overlap_any_form_sub(k->ast, others[j], c->opt) == OVERLAP_MAYBE;
    }

    if(shared)
      add_shared_type(s, k);
  }

  ast_free_unattached(others[0]);
  ast_free_unattached(others[1]);
}

static reach_type_cache_t* shared_types(compile_t* c, ast_t* type)
{
  pony_assert(takes_fallback(c) && (ast_id(type) == TK_NOMINAL));
  const char* name = genname_type(type, c->opt->strtab);

  for(shared_types_t* s = c->shared_types; s != NULL; s = s->next)
  {
    if(s->name == name)
      return &s->types;
  }

  shared_types_t* s = POOL_ALLOC(shared_types_t);
  s->name = name;
  reach_type_cache_init(&s->types, 4);
  s->next = c->shared_types;
  c->shared_types = s;

  if(unique_types(ast_childidx(type, 2)) == 0)
    return &s->types;

  if(is_abstract_nominal(type))
  {
    add_shared_subtypes(c, s, type);
    return &s->types;
  }

  const char* key = type_form_key(type, KEY_IGNORES_EPH_AND_ALIASED,
    c->opt->strtab);

  if(key == NULL)
    return &s->types;

  if(c->keyed_types == NULL)
    init_keyed_types(c);

  reach_type_t* t = reach_type(c->reach, type, c->opt);

  for(size_t i = 0; i < c->keyed_type_count; i++)
  {
    reach_type_t* k = c->keyed_types[i].type;

    if((c->keyed_types[i].key == key) && (k != t) && !same_nominal(c, k, type))
      add_shared_type(s, k);
  }

  return &s->types;
}

// Whether a value held through `type` can match it only by shared_types.
static bool holds_shared_types(compile_t* c, ast_t* type)
{
  if(!takes_fallback(c))
    return false;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return !is_bare(type, c->opt) &&
        (reach_type_cache_size(shared_types(c, type)) > 0);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(holds_shared_types(c, child))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = holds_shared_types(c, unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  return false;
}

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

      if(takes_fallback(c))
        n->shared = shared_types(c, type);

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

// Whether a holder can hold an object of the run-time type k as the nominal n,
// ignoring capabilities. For a trait or interface, that's the test that
// iface_match makes at run time. For a class, actor or primitive, it's whether
// k is its reach type or the same nominal type. With match_shared, k can also
// be one of n's shared types.
static bool object_leaf_live(compile_t* c, object_type_t* n, reach_type_t* k,
  bool match_shared)
{
  size_t index = HASHMAP_UNKNOWN;

  if(match_shared && (n->shared != NULL) &&
    (reach_type_cache_get(n->shared, k, &index) != NULL))
    return true;

  if(n->abstract)
    return (n->t != NULL) && reach_has_subtype(n->t, k);

  if(n->t == k)
    return true;

  return same_nominal(c, k, n->ast);
}

// The part states an object of the run-time type k can have through n, as a
// part of an intersection. A union part gives the states of each member, so
// this is the same as distributing the intersection over its union parts.
static uint8_t object_part_states(compile_t* c, object_type_t* n,
  reach_type_t* k, bool match_shared)
{
  switch(n->id)
  {
    case TK_NOMINAL:
      return object_leaf_live(c, n, k, match_shared) ? n->state : 0;

    case TK_UNIONTYPE:
    {
      uint8_t states = 0;

      for(size_t i = 0; i < n->count; i++)
        states |= object_part_states(c, &n->children[i], k, match_shared);

      return states;
    }

    case TK_ISECTTYPE:
    {
      // Only state 0: no part added yet.
      uint8_t states = 1;

      for(size_t i = 0; (i < n->count) && (states != 0); i++)
      {
        uint8_t part = object_part_states(c, &n->children[i], k,
          match_shared);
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
  reach_type_t* k, bool match_shared)
{
  switch(n->id)
  {
    case TK_NOMINAL:
      if(object_leaf_live(c, n, k, match_shared))
        trace_caps_add(caps, n->cap);
      return;

    case TK_UNIONTYPE:
      for(size_t i = 0; i < n->count; i++)
        add_object_caps(c, caps, &n->children[i], k, match_shared);
      return;

    case TK_ISECTTYPE:
    {
      uint8_t states = object_part_states(c, n, k, match_shared);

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

// Adds to set every reach type of the same nominal type as a concrete leaf of
// n, which a member's run-time test accepts for that leaf, and the leaf's
// shared types.
static void add_same_nominal_candidates(compile_t* c, reach_type_cache_t* set,
  object_type_t* n)
{
  if(n->id != TK_NOMINAL)
  {
    for(size_t i = 0; i < n->count; i++)
      add_same_nominal_candidates(c, set, &n->children[i]);

    return;
  }

  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  if(n->shared != NULL)
  {
    while((t = reach_type_cache_next(n->shared, &i)) != NULL)
      add_candidate(set, t);
  }

  if(n->abstract)
    return;

  i = HASHMAP_BEGIN;

  while((t = reach_next_same_nominal(c->reach, n->ast, &i, c->opt)) != NULL)
    add_candidate(set, t);
}

// Whether a run-time type's trace mode changes how the runtime traces it. A
// primitive, including a boxed machine word, references nothing, and an actor
// goes to the actor trace whatever the mode, so only a class's mode does.
static bool object_mode_matters(reach_type_t* t)
{
  return t->underlying == TK_CLASS;
}

// The trace mode for an object of the class k that orig holds as the nominal
// type of the leaf n, or -1 if code can't extract it as that.
static int probed_leaf_mode(compile_t* c, object_type_t* n, ast_t* orig,
  reach_type_t* k)
{
  int mode = trace_cap_nominal(c, n->ast, orig);

  if((mode < 0) || !n->abstract || (n->t == NULL))
    return mode;

  // Code can extract a run-time type where it can't extract the abstract type,
  // because the run-time type can rule out the other members of orig. For
  // example, code can't match a U val out of a (T tag | U val), because a class
  // can provide both T and U, but it can match out a class C for which the
  // match check proves that no value is both a C and a T.
  int class_mode = class_trace_mode(c, k->ast, n->ast, orig);
  return stronger_mode(class_mode, mode) ? class_mode : mode;
}

// The trace mode for an object of the class k that orig holds: that of the
// first leaf of n that gives a mode other than opaque. Opaque if no leaf does,
// and -1 if code can't extract the object through any leaf.
static int probed_leaves_mode(compile_t* c, object_type_t* n, ast_t* orig,
  reach_type_t* k, bool match_shared)
{
  if(n->id == TK_NOMINAL)
    return object_leaf_live(c, n, k, match_shared) ?
      probed_leaf_mode(c, n, orig, k) : -1;

  int mode = -1;

  for(size_t i = 0; i < n->count; i++)
  {
    int m = probed_leaves_mode(c, &n->children[i], orig, k, match_shared);

    if((m >= 0) && (m != PONY_TRACE_OPAQUE))
      return m;

    if(m >= 0)
      mode = m;
  }

  return mode;
}

// In a program that takes the fallback, a type whose objects have trace modes
// that come from probes.
typedef struct probed_holder_t
{
  object_type_t* members;
  ast_t* type;

  // type after a consume: what code can match out of a value held through type.
  ast_t* orig;

  // The scope of the kept match results, or NULL if another scope was already
  // in progress.
  ast_t* results;
} probed_holder_t;

// members was built from type. Both must outlive the probed holder.
static void probed_holder_init(compile_t* c, probed_holder_t* p,
  object_type_t* members, ast_t* type)
{
  p->members = members;
  p->type = type;

  // Code can consume a value before it matches on it, and a match on an iso^
  // or trn^ member can take out what a match on an iso or trn member can't.
  // So the trace probes what code can take out of a consumed holder.
  p->orig = consume_type(type, TK_NONE, true, NULL, c->opt);

  if((p->orig == NULL) || (p->orig == type))
    p->orig = ast_dup(type);

  resolve_aliased_members(&p->orig);

  // The probes for each run-time type match the same types again.
  p->results = matchtype_keep_results(type);
}

static void probed_holder_destroy(probed_holder_t* p)
{
  matchtype_drop_results(p->results);
  ast_free_unattached(p->orig);
}

// Looks at the members of n that can hold an object of the run-time type k.
// Sets *read if code can read the object through one of them, and *tag if one
// of them is a tag member. Returns false if one of those tag members has no iso
// or trn type argument without a ^.
static bool tag_members_vary(compile_t* c, object_type_t* n, reach_type_t* k,
  bool* read, bool* tag)
{
  if(n->id == TK_UNIONTYPE)
  {
    bool vary = true;

    for(size_t i = 0; i < n->count; i++)
    {
      if(!tag_members_vary(c, &n->children[i], k, read, tag))
        vary = false;
    }

    return vary;
  }

  trace_caps_t caps = {false, false, false, false};
  add_object_caps(c, &caps, n, k, false);

  if(caps.local || caps.val || caps.unique)
    *read = true;

  if(!caps.tag)
    return true;

  *tag = true;

  if(n->id == TK_NOMINAL)
    return (unique_types(ast_childidx(n->ast, 2)) & UNIQUE_PLAIN) != 0;

  for(size_t i = 0; i < n->count; i++)
  {
    if((n->children[i].id == TK_NOMINAL) &&
      ((unique_types(ast_childidx(n->children[i].ast, 2)) & UNIQUE_PLAIN) != 0))
      return true;
  }

  return false;
}

// Whether n has a tag member made from an A! that can hold an object of the
// run-time type k in another type that shares the code, and not in this one.
static bool other_tag_member(compile_t* c, object_type_t* n, reach_type_t* k)
{
  for(size_t i = 0; i < n->count; i++)
  {
    if(other_tag_member(c, &n->children[i], k))
      return true;
  }

  return (n->id == TK_NOMINAL) && (n->cap == TK_TAG) &&
    ((unique_types(ast_childidx(n->ast, 2)) & UNIQUE_ALIASED) != 0) &&
    !object_leaf_live(c, n, k, false) && object_leaf_live(c, n, k, true);
}

// Whether the types that share this code need two trace modes for an object of
// the class k that is held through one of the `count` types in members.
//
// In a G[X iso^], a (Box[A] val | Box[A!] tag) is a
// (Box[X iso^] val | Box[X iso] tag). The compiler doesn't tell the
// two apart in a match (ponylang/ponyc#8005), and the trace must leave out the
// fields: another actor can change those of the tag member. In a G[X iso], the
// second member is a Box[X iso!], which has another descriptor. So code can
// match out the first, and the trace must follow its fields. If the two G
// shared their code, one trace would have to do both.
//
// The members are those of the type that the code was generated with. If that
// is the G[X iso^], the tag member made from the A! has no ^. If it is the
// G[X iso], that member has a `!`, and holds the object only as a shared type.
static bool members_conflict(compile_t* c, object_type_t* members,
  size_t count, reach_type_t* k)
{
  bool held = false;

  for(size_t i = 0; (i < count) && !held; i++)
    held = object_part_states(c, &members[i], k, false) != 0;

  if(!held)
  {
    trace_caps_t caps = {false, false, false, false};

    for(size_t i = 0; i < count; i++)
      add_object_caps(c, &caps, &members[i], k, true);

    return caps.tag && (caps.local || caps.val || caps.unique);
  }

  bool vary = true;
  bool read = false;
  bool tag = false;

  for(size_t i = 0; i < count; i++)
  {
    if(!tag_members_vary(c, &members[i], k, &read, &tag))
      vary = false;
  }

  if(!read)
    return false;

  if(tag)
    return vary && ((c->shared_forms & UNIQUE_EPHEMERAL) != 0);

  bool other = false;

  for(size_t i = 0; (i < count) && !other; i++)
    other = other_tag_member(c, &members[i], k);

  return other && ((c->shared_forms & UNIQUE_PLAIN) != 0);
}

// Reports an error if members_conflict is true for an object that the tuple
// types a and b can hold as the same element.
static void check_tuple_members(compile_t* c, ast_t* a, ast_t* b)
{
  if((ast_childcount(a) != ast_childcount(b)) ||
    ((overlap_any_cap_sub(a, b, c->opt) == OVERLAP_NO) &&
    (overlap_any_cap_sub(b, a, c->opt) == OVERLAP_NO)))
    return;

  ast_t* a_elem = ast_child(a);
  ast_t* b_elem = ast_child(b);

  for(; a_elem != NULL;
    a_elem = ast_sibling(a_elem), b_elem = ast_sibling(b_elem))
  {
    object_type_t members[2];
    reach_type_cache_t set;
    reach_type_cache_init(&set, 16);
    object_type_init(c, &members[0], a_elem);
    object_type_init(c, &members[1], b_elem);

    for(size_t m = 0; m < 2; m++)
    {
      add_candidates(&set, &members[m]);
      add_same_nominal_candidates(c, &set, &members[m]);
    }

    size_t i = HASHMAP_BEGIN;
    reach_type_t* k;

    while((k = reach_type_cache_next(&set, &i)) != NULL)
    {
      if(object_mode_matters(k) && members_conflict(c, members, 2, k))
        report_conflicting_trace(c);
    }

    reach_type_cache_destroy(&set);
    object_type_destroy(&members[0]);
    object_type_destroy(&members[1]);
  }
}

// The trace mode for an object of the run-time type k. An object that code
// can't extract is opaque.
static int probed_object_mode(compile_t* c, probed_holder_t* p,
  reach_type_t* k)
{
  if(!object_mode_matters(k))
    return PONY_TRACE_OPAQUE;

  bool match_shared = object_part_states(c, p->members, k, false) == 0;
  c->traced_type = p->type;
  int mode = probed_leaves_mode(c, p->members, p->orig, k, match_shared);

  if(mode < 0)
    mode = PONY_TRACE_OPAQUE;

  if((c->shared_forms != 0) && members_conflict(c, p->members, 1, k))
    report_conflicting_trace(c);

  c->traced_type = NULL;
  return mode;
}

// The trace mode for an object of the run-time type k held through holder, or
// -1 if no member can hold it.
static int object_mode(compile_t* c, object_type_t* holder, reach_type_t* k)
{
  trace_caps_t caps = {false, false, false, false};
  add_object_caps(c, &caps, holder, k, false);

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

// Traces object, described by desc and held through type, with the mode
// object_mode gives for its run-time type, or probed_object_mode in a program
// that takes the fallback, then branches to done. A class whose mode differs
// from the switch default gets a case; every other type takes the default.
static void trace_object_by_mode(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, LLVMValueRef desc, ast_t* type, LLVMBasicBlockRef done)
{
  object_type_t holder;
  object_type_init(c, &holder, type);
  reach_type_cache_t set;
  reach_type_cache_init(&set, 16);
  object_candidates(c, &set, &holder, type);
  bool probed = takes_fallback(c);
  probed_holder_t probes;

  if(probed)
  {
    add_same_nominal_candidates(c, &set, &holder);
    probed_holder_init(c, &probes, &holder, type);
  }

  size_t size = reach_type_cache_size(&set);
  size_t alloc = ((size > 0) ? size : 1) * sizeof(object_mode_t);
  object_mode_t* modes = (object_mode_t*)ponyint_pool_alloc_size(alloc);
  size_t count = 0;
  size_t counts[TRACE_MODE_COUNT] = {0};
  size_t i = HASHMAP_BEGIN;
  reach_type_t* k;

  while((k = reach_type_cache_next(&set, &i)) != NULL)
  {
    int mode = probed ? probed_object_mode(c, &probes, k) :
      object_mode(c, &holder, k);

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
  // tie goes to opaque, then immutable. With the probes, the default is opaque:
  // reach can leave a type out of the run-time types of a holder that can hold
  // it.
  int fallback = PONY_TRACE_OPAQUE;

  if(!probed && (counts[PONY_TRACE_IMMUTABLE] > counts[fallback]))
    fallback = PONY_TRACE_IMMUTABLE;

  if(!probed && (counts[PONY_TRACE_MUTABLE] > counts[fallback]))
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

  if(probed)
    probed_holder_destroy(&probes);

  object_type_destroy(&holder);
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
// empty-interface member that the tuple's type is a subtype of. The element's
// holders are the matching tuple members' element types and the live interface
// members. The mode for each element comes from the capabilities of its
// holders, or, for a class in a program that takes the fallback, from
// probed_object_mode for each holder with a dynamic trace.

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

static trace_caps_t mask_caps(uint8_t mask)
{
  trace_caps_t caps;
  caps.tag = (mask & MASK_TAG) != 0;
  caps.local = (mask & MASK_LOCAL) != 0;
  caps.val = (mask & MASK_VAL) != 0;
  caps.unique = (mask & MASK_UNIQUE) != 0;
  return caps;
}

// The mask for an object with the trace mode `mode` through a member with these
// capabilities: the capabilities if they give that mode, and otherwise a
// capability that does.
static uint8_t mode_mask(const trace_caps_t* caps, int mode)
{
  if(trace_caps_mode(caps) == mode)
    return caps_mask(caps);

  switch(mode)
  {
    case PONY_TRACE_MUTABLE: return MASK_LOCAL;
    case PONY_TRACE_IMMUTABLE: return MASK_VAL;
    default: return MASK_TAG;
  }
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

  // No member matches the value, so members also match their shared types.
  bool match_shared;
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
    trace_caps_t caps = mask_caps((uint8_t)m);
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

// Whether a holder can hold a value with the descriptor desc as the trait or
// interface type, ignoring capabilities. That's so when the value's trait
// bitmap has type's bit, or when reach records the value's type as a subtype
// of type that a match doesn't accept. A tuple's elements and a holder's
// members are types the program writes, so reach has a type for each; when
// ponyc is built without assertions, a missing one counts as a match.
//
// TODO(#8005): remove the loop. It's for types that differ only in a ^, and
// those have their own descriptors and code.
static LLVMValueRef iface_match(compile_t* c, LLVMValueRef desc, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if(t == NULL)
  {
    pony_assert(0);
    return LLVMConstInt(c->i1, 1, false);
  }

  LLVMValueRef match = gendesc_istrait(c, desc, type);
  LLVMValueRef id = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(reach_matches(t, sub))
      continue;

    if(id == NULL)
      id = gendesc_typeid(c, desc);

    LLVMValueRef same = LLVMBuildICmp(c->builder, LLVMIntEQ, id,
      LLVMConstInt(c->i32, sub->type_id, false), "");
    match = LLVMBuildOr(c->builder, match, same, "");
  }

  return match;
}

// How a tuple element's type matches a bare element, which holds a function
// address.
typedef enum
{
  BARE_NEVER,

  // It's a bare type, so the bare element's type decides.
  BARE_BY_TYPE,

  // It's a Pointer[None], which every bare type is a subtype of. Keep in
  // sync with is_nominal_sub_entity in subtype.c, which states that rule.
  BARE_ALWAYS
} bare_element_t;

// How `type`, the type of a tuple element and not an alias, matches a bare
// element. Neither a bare type nor a pointer can be in a union or an
// intersection.
static bare_element_t bare_element(compile_t* c, ast_t* type)
{
  if(ast_id(type) != TK_NOMINAL)
    return BARE_NEVER;

  if(is_bare(type, c->opt))
    return BARE_BY_TYPE;

  if(is_pointer(type) && is_none(ast_child(ast_childidx(type, 2))))
    return BARE_ALWAYS;

  return BARE_NEVER;
}

typedef enum
{
  BARE_UNRELATED,
  BARE_RELATED,

  // A check stopped before it decided. The trace takes the types as related,
  // because a tuple that matches no member of its holder can't be traced safely
  // (see box_level_body). check_undecided_bare reports an error if the answer
  // changes how an object is traced.
  BARE_UNDECIDED
} bare_relation_t;

// Two types for which bare_types_related is BARE_UNDECIDED.
typedef struct undecided_bare_t
{
  ast_t* value;
  ast_t* member;
  struct undecided_bare_t* next;
} undecided_bare_t;

// Whether two types, each a bare type or a pointer, are the same type. The
// capability of the type itself doesn't count, because the type in a value has
// none.
static bool same_bare_type(ast_t* a, ast_t* b)
{
  return (ast_data(a) == ast_data(b)) &&
    holder_type_same(ast_childidx(a, 2), ast_childidx(b, 2), false);
}

static bare_relation_t compare_bare_types(compile_t* c, ast_t* value,
  ast_t* member)
{
  bool stopped;

  if(type_includes(member, value, &stopped, c->opt))
    return BARE_RELATED;

  // The check the other way around compares the same signatures, so it can
  // stop too, and a check that stops is slow. It can still succeed if the check
  // above reached its limit on steps or depth. Then the result is undecided for
  // two related types, and the program can get an error that it doesn't need.
  if(stopped)
    return BARE_UNDECIDED;

  if(type_includes(value, member, &stopped, c->opt))
    return BARE_RELATED;

  return stopped ? BARE_UNDECIDED : BARE_UNRELATED;
}

// Whether the type of a bare element or a pointer in a value, and the type that
// a member of the holder has for this element, are related: one of the two is a
// subtype of the other. At least one of them is a bare type.
static bare_relation_t bare_types_related(compile_t* c, ast_t* value,
  ast_t* member)
{
  // A comparison that stops is slow, and check_undecided_bare can need the same
  // one many times.
  for(undecided_bare_t* u = c->undecided_bare; u != NULL; u = u->next)
  {
    if(same_bare_type(u->value, value) && same_bare_type(u->member, member))
      return BARE_UNDECIDED;
  }

  bare_relation_t result = compare_bare_types(c, value, member);

  if(result == BARE_UNDECIDED)
  {
    undecided_bare_t* u = POOL_ALLOC(undecided_bare_t);
    u->value = ast_dup(value);
    u->member = ast_dup(member);
    u->next = c->undecided_bare;
    c->undecided_bare = u;
  }

  return result;
}

// Whether element `index` of a tuple that has the descriptor of `tuple` can be
// held as the bare type `type`.
//
// Either type can include the other. A value moves only to supertypes of the
// type that it was boxed with, so `type` can include the element's type in
// `tuple`. A union that is stored in place has the descriptor of its widest
// tuple, and a value in it can be held as a narrower one. So the element's type
// in `tuple` can include `type`.
//
// The two can also be unrelated. The widest tuple is chosen without regard to
// each ^, but a ^ counts when a value moves. So a value can have the widest
// tuple's descriptor, be held as another tuple type of the union, and move from
// there to a type that isn't related to the widest one. So `type` is also
// compared with the other tuple types of the union.
//
// An element with the type Pointer[None] in `tuple` can be a pointer or a bare
// value. In ((Pointer[None] tag, C ref) | (@{(): None}, C tag)), the C in both
// tuples is traced as a tag, so the objects in its fields can be freed while
// the C is held. No code can read them. A match rejects an operand with a bare
// type, and it can't capture the C on its own as a C ref, because the C can be
// a C tag. If the first of these changes (#7715), a match must still not take
// the C out of such a union as ref.
//
// If the result is BARE_UNDECIDED and `stopped` isn't NULL, `stopped` gets a
// copy of each type for which the comparison with `type` is undecided. The bare
// type `type` can hold the element if any one of them is related to it.
static bare_relation_t may_be_held_as_bare(compile_t* c, reach_type_t* tuple,
  size_t index, ast_t* type, ast_t* stopped)
{
  reach_type_t* t = tuple->fields[index].type;

  if((t->bare_method == NULL) && !is_pointer(t->ast))
    return BARE_UNRELATED;

  bare_relation_t result = bare_types_related(c, t->ast, type);

  if(result == BARE_RELATED)
    return result;

  if((result == BARE_UNDECIDED) && (stopped != NULL))
    ast_append(stopped, ast_dup(t->ast));

  for(reach_stored_tuple_t* s = c->reach->stored_tuples; s != NULL;
    s = s->next)
  {
    if(s->tuple_name != tuple->name)
      continue;

    for(ast_t* m = ast_child(s->members); m != NULL; m = ast_sibling(m))
    {
      ast_t* unfolded;
      ast_t* elem = unfold_alias(ast_childidx(m, index), &unfolded);
      bare_relation_t related = (bare_element(c, elem) == BARE_BY_TYPE) ?
        bare_types_related(c, elem, type) : BARE_UNRELATED;

      if(related == BARE_UNDECIDED)
      {
        result = related;

        if(stopped != NULL)
          ast_append(stopped, ast_dup(elem));
      }

      if(unfolded != NULL)
        ast_free_unattached(unfolded);

      if(related == BARE_RELATED)
        return related;
    }
  }

  return result;
}

// Whether element `index` of a tuple of `arity` elements, whose descriptor is
// desc, matches the bare type `type`. A bare value has no descriptor, so the
// descriptor of its tuple decides.
static LLVMValueRef bare_match(compile_t* c, LLVMValueRef desc, size_t arity,
  size_t index, ast_t* type)
{
  LLVMValueRef result = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if((t->underlying != TK_TUPLETYPE) || (t->field_count != arity))
      continue;

    compile_type_t* c_t = (compile_type_t*)t->c_type;

    if(c_t->desc == NULL)
      continue;

    bare_relation_t related = may_be_held_as_bare(c, t, index, type, NULL);

    if(related == BARE_UNRELATED)
      continue;

    result = box_or(c, result, LLVMBuildICmp(c->builder, LLVMIntEQ, desc,
      codegen_resolve_global(c, c_t->desc), ""));
  }

  return (result != NULL) ? result : LLVMConstInt(c->i1, 0, false);
}

// A function that tests whether the elements of a tuple, given its fields and
// its descriptor of the tuple type's arity, match the tuple type's elements,
// ignoring capabilities. Each tuple type gets one, so a nested tuple type's
// test is emitted once however many holders and levels test it.
typedef struct tuple_matcher_t
{
  ast_t* type;

  // Whether the elements also match their shared types.
  bool match_shared;
  LLVMValueRef fun;
  struct tuple_matcher_t* next;
} tuple_matcher_t;

static LLVMTypeRef tuple_matcher_type(compile_t* c)
{
  LLVMTypeRef params[2] = {c->ptr, c->ptr};
  return LLVMFunctionType(c->i1, params, 2, false);
}

static LLVMValueRef tuple_matcher(compile_t* c, ast_t* tuple,
  bool match_shared)
{
  for(tuple_matcher_t* m = c->tuple_matchers; m != NULL; m = m->next)
  {
    if((m->match_shared == match_shared) &&
      holder_type_same(m->type, tuple, keys_unordered(c)))
      return codegen_resolve_function(c, m->fun);
  }

  char name[48];
  snprintf(name, sizeof(name), "TupleMatch.%zu", c->tuple_matcher_count++);
  tuple_matcher_t* m = POOL_ALLOC(tuple_matcher_t);
  m->type = ast_dup(tuple);
  m->match_shared = match_shared;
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
  return codegen_call(c, tuple_matcher_type(c),
    tuple_matcher(c, tuple, g->match_shared), args, 2, true);
}

// At compile time, check_undecided_bare finds the tuples that this accepts
// without match_shared. If the two differ, it misses an error or reports one
// for a valid program.
static void tuple_matcher_body(compile_t* c, tuple_matcher_t* m)
{
  codegen_startfun(c, m->fun, NULL, NULL, NULL, false);
  box_gen_t gen = {c, NULL, NULL, false, NULL, m->match_shared};
  box_gen_t* g = &gen;
  ast_t* tuple = m->type;
  LLVMValueRef fields = LLVMGetParam(m->fun, 0);
  LLVMValueRef desc = LLVMGetParam(m->fun, 1);
  size_t n = ast_childcount(tuple);
  LLVMBasicBlockRef no = codegen_block(c, "no");
  size_t j = 0;

  for(ast_t* elem = ast_child(tuple); elem != NULL; elem = ast_sibling(elem))
  {
    LLVMBasicBlockRef next = codegen_block(c, "element");
    ast_t* unfolded;
    ast_t* elem_type = unfold_alias(elem, &unfolded);
    bare_element_t elem_bare = bare_element(c, elem_type);
    LLVMValueRef match = (elem_bare == BARE_BY_TYPE) ?
      bare_match(c, desc, n, j, elem_type) : NULL;

    if(unfolded != NULL)
      ast_free_unattached(unfolded);

    if(match != NULL)
    {
      LLVMBuildCondBr(c->builder, match, next, no);
      box_continue(c, next);
      j++;
      continue;
    }

    LLVMValueRef info = gendesc_fieldinfo(c, desc, j);
    LLVMValueRef bare = gendesc_tuple_field_is_bare(c, desc, n, j);

    if(bare != NULL)
    {
      // Never load a bare field as a pointer.
      LLVMBasicBlockRef not_bare = codegen_block(c, "not_bare");
      LLVMBuildCondBr(c->builder, bare,
        (elem_bare == BARE_ALWAYS) ? next : no, not_bare);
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
// capabilities: by descriptor for a struct, as iface_match tests it for a trait
// or interface, and by type id, among the reach types of the same nominal type,
// for a class, actor or primitive. With g->match_shared, the shared
// types of the type match too.
static LLVMValueRef nominal_match(box_gen_t* g, LLVMValueRef fields,
  LLVMValueRef info, LLVMValueRef field_desc, ast_t* type)
{
  compile_t* c = g->c;

  bool is_struct = is_struct_type(type);
  LLVMValueRef desc = is_struct ? field_desc :
    value_desc(g, fields, info, field_desc);
  LLVMValueRef result = NULL;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  if(g->match_shared)
  {
    reach_type_cache_t* shared = shared_types(c, type);

    while((t = reach_type_cache_next(shared, &i)) != NULL)
      result = box_or(c, result, is_struct ? is_struct_desc(c, desc, t->ast) :
        LLVMBuildICmp(c->builder, LLVMIntEQ, gendesc_typeid(c, desc),
          LLVMConstInt(c->i32, t->type_id, false), ""));
  }

  if(is_struct)
    return box_or(c, result, is_struct_desc(c, desc, type));

  token_id def = ast_id((ast_t*)ast_data(type));

  if((def == TK_INTERFACE) || (def == TK_TRAIT))
    return box_or(c, result, iface_match(c, desc, type));

  LLVMValueRef id = gendesc_typeid(c, desc);
  i = HASHMAP_BEGIN;

  while((t = reach_next_same_nominal(c->reach, type, &i, c->opt)) != NULL)
    result = box_or(c, result, LLVMBuildICmp(c->builder, LLVMIntEQ, id,
      LLVMConstInt(c->i32, t->type_id, false), ""));

  return (result != NULL) ? result : LLVMConstInt(c->i1, 0, false);
}

// Whether the value of a field matches type, ignoring capabilities: a union
// if any member matches, an intersection if every part does. Apart from tuple
// types and shared types, type_holds does the same at compile time. If the two
// differ, check_undecided_bare misses an error or reports one for a valid
// program.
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
      // tuple_matcher_body tests an element of a bare type, and a bare type
      // can't be in a union or an intersection.
      pony_assert(!is_bare(type, c->opt));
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

// The capabilities, as a mask, that a member of a holder gives an object of the
// type k that it holds, or 0 if it doesn't hold it. `probe` is NULL for a type
// that isn't probed. With match_shared, the member also holds its shared types.
static uint8_t member_mask(compile_t* c, object_type_t* type, reach_type_t* k,
  bool match_shared, probed_holder_t* probe)
{
  trace_caps_t caps = {false, false, false, false};
  add_object_caps(c, &caps, type, k, false);

  if(match_shared && (caps_mask(&caps) == 0))
    add_object_caps(c, &caps, type, k, true);

  if((probe == NULL) || (caps_mask(&caps) == 0))
    return caps_mask(&caps);

  return mode_mask(&caps, probed_object_mode(c, probe, k));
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

  // Code can take the element out and hold it through the type of one member's
  // element. A trace of that holder must not follow fields that this trace
  // didn't keep, so both have to give the object the same mode. As in
  // gentrace_site, only a type with a dynamic trace is probed.
  probed_holder_t* probes = NULL;
  bool* probed = NULL;

  if(takes_fallback(c))
  {
    probes = (probed_holder_t*)ponyint_pool_alloc_size(
      count * sizeof(probed_holder_t));
    probed = (bool*)ponyint_pool_alloc_size(count * sizeof(bool));

    for(size_t m = 0; m < count; m++)
    {
      probed[m] = trace_type(h->members[m].type, c) == TRACE_DYNAMIC;

      if(probed[m])
        probed_holder_init(c, &probes[m], &types[m], h->members[m].type);
    }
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

    // An object that no member matches needs its shared types. It can get here
    // without g->match_shared too, because box_level_body doesn't test a tuple
    // that only one tuple member can hold.
    bool held = false;

    for(size_t m = 0; (m < count) && !held; m++)
      held = object_part_states(c, &types[m], k, false) != 0;

    for(size_t m = 0; m < count; m++)
    {
      cases[ncases].masks[m] = member_mask(c, &types[m], k,
        g->match_shared || !held,
        ((probed != NULL) && probed[m]) ? &probes[m] : NULL);
    }

    ncases++;
  }

  qsort(cases, ncases, sizeof(box_case_t), compare_box_cases);

  // Each member's default is its most common mask, so a holder with an Any
  // member has a case only for each class whose mask differs. A tie goes to
  // the lower mask. With the probes, the default is opaque, as in
  // trace_object_by_mode.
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

    defaults[m] = ((probed != NULL) && probed[m]) ? MASK_TAG : best;
  }

  if(probed != NULL)
  {
    // The first holder owns the scope of the kept results, so it goes last.
    for(size_t m = count; m > 0; m--)
    {
      if(probed[m - 1])
        probed_holder_destroy(&probes[m - 1]);
    }

    ponyint_pool_free_size(count * sizeof(bool), probed);
    ponyint_pool_free_size(count * sizeof(probed_holder_t), probes);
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
  box_holder_t* ifaces, box_holder_t* holder)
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

  // No tuple member holds the value. If no interface member holds it either,
  // and a member of the holder has shared types, box_level traces it again with
  // those. Otherwise this walks it with the interface members' mode.
  //
  // Every value matches a member of its holder or one of the member's shared
  // types. So a value that matches neither means that the matching is wrong,
  // and a program built with --debug traps here. Any other build walks such a
  // value with the mode of known_mask's constant mask, or as opaque when the
  // mask isn't constant. Neither walk is safe for a tuple with a bare or struct
  // element.
  box_continue(c, no_tuple);
  LLVMValueRef mask = combine_masks(c, ifaces, iface_masks);
  bool again = false;

  for(size_t m = 0; !g->match_shared && !again && (m < holder->count); m++)
    again = holds_shared_types(c, holder->members[m].type);

  if(again)
  {
    LLVMValueRef none = LLVMBuildICmp(c->builder, LLVMIntEQ, mask,
      LLVMConstInt(c->i8, 0, false), "");
    LLVMBasicBlockRef again_block = codegen_block(c, "again");
    LLVMBasicBlockRef held = codegen_block(c, "held");
    LLVMBuildCondBr(c->builder, none, again_block, held);
    box_continue(c, again_block);
    box_gen_t second = *g;
    second.match_shared = true;
    box_level(&second, box, fields, desc, holder);
    LLVMBuildBr(c->builder, done);
    box_continue(c, held);
  } else if(!c->opt->release) {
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
  // trace_unique_tuple_modes in tracemode.c states the same rule. If the two
  // differ, check_undecided_bare misses an error or reports one for a valid
  // program.
  box_gen_t trace = *g;

  for(size_t m = 0; m < ifaces.count; m++)
  {
    token_id cap = trace_member_cap(ifaces.members[m].type);

    if((cap == TK_ISO) || (cap == TK_TRN))
      trace.upgrade = box_or(c, trace.upgrade, ifaces.members[m].live);
  }

  for(size_t a = 0; (c->shared_forms != 0) && (a < tuples.count); a++)
  {
    for(size_t b = a + 1; b < tuples.count; b++)
      check_tuple_members(c, tuples.members[a].type, tuples.members[b].type);
  }

  box_level_body(&trace, box, fields, desc, &tuples, &ifaces, holder);

  box_holder_destroy(&tuples);
  box_holder_destroy(&ifaces);
}

// Traces the boxed tuple object, whose descriptor is desc, held through type.
static void trace_box(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  LLVMValueRef desc, ast_t* type, LLVMValueRef traced)
{
  box_gen_t g = {c, ctx, NULL, true, traced, false};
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

  box_gen_t g = {c, ctx, NULL, false, NULL, false};
  box_holder_t holder;
  box_holder_init(&holder);
  box_holder_add(&holder, ast_dup(h->type), LLVMConstInt(c->i1, 1, false));
  box_level(&g, LLVMConstNull(c->ptr), fields, desc, &holder);
  box_holder_destroy(&holder);
  LLVMBuildBr(c->builder, done);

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

  // Only a tuple's descriptor has a field list. A boxed tuple is traced by
  // testing it against the members that can hold a box, and any other
  // object with the mode for its run-time type.
  LLVMValueRef desc = gendesc_fetch(c, object);
  // In a program that takes the fallback, reach can leave a tuple type out of
  // the run-time types of a holder that can hold it.
  bool boxes = (takes_fallback(c) || holder_may_hold_box(c, h->type)) &&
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

// check_undecided_bare compares each tuple type that a value can have with each
// traced type, one element at a time. A slot is an element of the value. A row
// is one way in which the traced type can still hold the value: a tuple or an
// empty interface of it, with the undecided pairs that this needs. Its cells
// are the types in it for the slots that aren't compared yet. The check
// follows one object of the value at a time and compares the trace modes that
// the rows give it.
//
// The check continues only once from each list of rows at a slot (see
// seen_rows). But the number of lists can double with each abstract element of
// the value, if each of them rules out a different tuple of the union. Rows
// with equivalent lambda types that are written in different places also stay
// apart, so the check gets slow if deeply nested unions write them out at each
// level.

typedef struct check_block_t
{
  struct check_block_t* next;
  size_t size;
} check_block_t;

// A bare type in an undecided pair. Two types that are subtypes of each other
// get the same id, such as one lambda type that is written in two places.
typedef struct check_bare_t
{
  ast_t* type;
  size_t id;
  struct check_bare_t* next;
} check_bare_t;

// A set of pairs of bare types. A set with the same ids can exist twice, if two
// pairs have one id. Then the check only does some work again.
typedef struct check_pairs_t
{
  struct check_pair_t* pair;
  struct check_pairs_t* rest;
  struct check_pairs_t* next;
} check_pairs_t;

// Two bare types for which bare_types_related is BARE_UNDECIDED. Pairs with the
// same id have the same answer.
typedef struct check_pair_t
{
  check_bare_t* value;
  check_bare_t* member;
  size_t id;

  // The sets that start with this pair.
  check_pairs_t* sets;
  struct check_pair_t* next;
} check_pair_t;

// The run-time types that a value of the type t can have, sorted by name.
typedef struct check_types_t
{
  reach_type_t* t;
  reach_type_t** types;
  size_t count;
  struct check_types_t* next;
} check_types_t;

// Whether a cell can hold a value of one run-time type.
typedef struct check_hold_t
{
  bool known;

  // The type is a tuple type, and the cell has a tuple type of that size. So
  // the elements are compared one by one.
  bool open;

  // If `open` is set, this covers only the empty interfaces in the cell.
  bool holds;
  trace_leaf_t leaf;
} check_hold_t;

// The type in a row that holds one element of the value.
typedef struct check_cell_t
{
  // NULL for an element of a tuple that an empty interface with the capability
  // `cap` holds.
  ast_t* type;
  token_id cap;

  // Whether the type has a tuple type with a bare element.
  bool bare;

  // One for each type of the slot. NULL until the first is needed.
  check_hold_t* holds;

  // The cell of the next slot in the same row.
  struct check_cell_t* next;

  // The next cell in the slot's list.
  struct check_cell_t* down;
} check_cell_t;

typedef struct check_row_t
{
  // One for each slot that isn't compared yet, in the order of the slots.
  check_cell_t* cells;

  // The pairs that have to be related for this row to hold the value.
  check_pairs_t* pairs;

  // The capabilities that the row gives the object that the check follows.
  trace_leaf_t leaf;
  struct check_row_t* next;
} check_row_t;

// The rows that the check has already had at one slot.
typedef struct check_seen_t
{
  check_row_t* rows;
  struct check_seen_t* next;
} check_seen_t;

// An element of the value that isn't compared yet: the tuple type and the index
// that it's at.
typedef struct check_slot_t
{
  reach_type_t* tuple;
  size_t index;

  // NULL for a bare value or a pointer, which line_up_bare compares.
  check_types_t* types;
  check_cell_t* cells;
  check_seen_t* seen;

  // The memory that lives as long as the slot.
  check_block_t** blocks;
  struct check_slot_t* next;
} check_slot_t;

typedef struct check_t
{
  compile_t* c;
  ast_t* holder;

  // The tuple type of the value.
  reach_type_t* value;
  check_block_t* blocks;
  check_pair_t* pairs;
  size_t pair_count;
  check_bare_t* bare_types;
  check_types_t* types;
} check_t;

static void* check_alloc(check_block_t** blocks, size_t size)
{
  size += sizeof(check_block_t);
  check_block_t* block = (check_block_t*)ponyint_pool_alloc_size(size);
  memset(block, 0, size);
  block->next = *blocks;
  block->size = size;
  *blocks = block;
  return block + 1;
}

static void check_free(check_block_t* blocks)
{
  while(blocks != NULL)
  {
    check_block_t* block = blocks;
    blocks = block->next;
    ponyint_pool_free_size(block->size, block);
  }
}

// Reports an error that names `pair`, one of the undecided pairs that decide
// which tuples of the union match the value. That decides the trace mode of an
// object of the type `object`.
static void report_undecided_bare(check_t* k, check_pair_t* pair,
  reach_type_t* object)
{
  compile_t* c = k->c;
  ast_t* a = pair->value->type;
  ast_t* b = pair->member->type;
  codegen_order_types(c, &a, &b);

  errorframe_t frame = NULL;
  ast_error_frame(&frame, k->holder,
    "the compiler can't decide how to trace a value of this type for garbage "
    "collection. The compiled program compares the type of a bare lambda in "
    "a tuple to find which tuple of a union the value matches, and a check "
    "of two bare lambda types stopped before it decided");
  ast_error_frame(&frame, k->holder, "type to trace: %s",
    ast_print_type(k->holder, c->opt->strtab));

  ast_error_frame(&frame, k->holder, "the compiler compared this type: %s",
    ast_print_type_no_cap(a, c->opt->strtab));
  ast_error_frame(&frame, k->holder, "with this type: %s",
    ast_print_type_no_cap(b, c->opt->strtab));
  ast_error_frame(&frame, k->holder,
    "the program uses this tuple type, which a value here can have: %s",
    ast_print_type_no_cap(k->value->ast, c->opt->strtab));
  ast_error_frame(&frame, k->holder,
    "the tuples of the union give different capabilities to the value of this "
    "type in that tuple: %s",
    ast_print_type_no_cap(object->ast, c->opt->strtab));
  ast_error_frame(&frame, k->holder,
    "if each tuple gives that value the same capability, the compiler doesn't "
    "need to know which tuple matches");

  matchtype_note_stopped(&frame, k->holder, STOPPED_COMPARE, NULL, NULL,
    c->opt);
  codegen_hold_report(c, REPORT_TRACE, k->holder, NULL, NULL, &frame);
}

static check_bare_t* find_check_bare(check_t* k, ast_t* type)
{
  compile_t* c = k->c;
  size_t id = 0;

  for(check_bare_t* b = k->bare_types; b != NULL; b = b->next)
  {
    if(same_bare_type(b->type, type))
      return b;

    id++;
  }

  for(check_bare_t* b = k->bare_types; b != NULL; b = b->next)
  {
    bool stopped;

    if(type_includes(b->type, type, &stopped, c->opt) &&
      type_includes(type, b->type, &stopped, c->opt))
    {
      id = b->id;
      break;
    }
  }

  check_bare_t* b = (check_bare_t*)check_alloc(&k->blocks,
    sizeof(check_bare_t));
  b->type = ast_dup(type);
  b->id = id;
  b->next = k->bare_types;
  k->bare_types = b;
  return b;
}

// The pair of `value`, the type of a bare element in a value, and `member`, the
// type in a row. Two pairs get the same id if they have the same two types, in
// either order. Types that are subtypes of each other count as the same.
static check_pair_t* find_check_pair(check_t* k, ast_t* value, ast_t* member)
{
  check_bare_t* a = find_check_bare(k, value);
  check_bare_t* b = find_check_bare(k, member);
  size_t id = k->pair_count;

  for(check_pair_t* p = k->pairs; p != NULL; p = p->next)
  {
    if(((p->value == a) && (p->member == b)) ||
      ((p->value == b) && (p->member == a)))
      return p;

    if(((p->value->id == a->id) && (p->member->id == b->id)) ||
      ((p->value->id == b->id) && (p->member->id == a->id)))
      id = p->id;
  }

  check_pair_t* p = (check_pair_t*)check_alloc(&k->blocks,
    sizeof(check_pair_t));
  p->value = a;
  p->member = b;
  p->id = id;
  p->next = k->pairs;
  k->pairs = p;
  k->pair_count++;
  return p;
}

static bool has_pair(check_pairs_t* pairs, check_pair_t* pair)
{
  for(; pairs != NULL; pairs = pairs->rest)
  {
    if(pairs->pair->id == pair->id)
      return true;
  }

  return false;
}

static check_pairs_t* make_check_pairs(check_t* k, check_pair_t* pair,
  check_pairs_t* rest)
{
  for(check_pairs_t* p = pair->sets; p != NULL; p = p->next)
  {
    if(p->rest == rest)
      return p;
  }

  check_pairs_t* p = (check_pairs_t*)check_alloc(&k->blocks,
    sizeof(check_pairs_t));
  p->pair = pair;
  p->rest = rest;
  p->next = pair->sets;
  pair->sets = p;
  return p;
}

// The set with `pair` added. The pairs in a set have different ids, and the
// highest id is first.
static check_pairs_t* add_check_pair(check_t* k, check_pairs_t* pairs,
  check_pair_t* pair)
{
  if((pairs == NULL) || (pairs->pair->id < pair->id))
    return make_check_pairs(k, pair, pairs);

  if(pairs->pair->id == pair->id)
    return pairs;

  return make_check_pairs(k, pairs->pair,
    add_check_pair(k, pairs->rest, pair));
}

// Whether `type`, an empty interface or an intersection of them, can hold the
// tuple type t.
static bool iface_holds(compile_t* c, ast_t* type, reach_type_t* t)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
    {
      if(!iface_holds(c, p, t))
        return false;
    }

    return true;
  }

  // As in iface_match, an interface that reach doesn't have counts as a match.
  reach_type_t* iface = reach_type(c->reach, type, c->opt);
  pony_assert(iface != NULL);
  return (iface == NULL) || reach_has_subtype(iface, t);
}

// A tuple type that has_object has looked into.
typedef struct check_looked_t
{
  reach_type_t* tuple;
  struct check_looked_t* next;
} check_looked_t;

// Whether a value of the type t can have an object whose trace depends on a
// capability.
static bool has_object(compile_t* c, reach_type_t* t, check_looked_t** looked,
  check_block_t** blocks)
{
  if(t->is_trait)
  {
    size_t i = HASHMAP_BEGIN;
    reach_type_t* sub;

    while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
    {
      if(sub->used && has_object(c, sub, looked, blocks))
        return true;
    }

    return false;
  }

  if(t->underlying != TK_TUPLETYPE)
    return object_mode_matters(t);

  // A tuple type can hold itself, such as (Any val, U8).
  for(check_looked_t* p = *looked; p != NULL; p = p->next)
  {
    if(p->tuple == t)
      return false;
  }

  check_looked_t* p = (check_looked_t*)check_alloc(blocks,
    sizeof(check_looked_t));
  p->tuple = t;
  p->next = *looked;
  *looked = p;

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    if(has_object(c, t->fields[i].type, looked, blocks))
      return true;
  }

  return false;
}

// Adds the capability `cap` of an empty interface to `leaf`, if a value of the
// type t has an object whose trace depends on it. The interface holds the
// value, or a tuple that the value is in.
static void add_iface_cap(compile_t* c, trace_leaf_t* leaf, token_id cap,
  reach_type_t* t)
{
  check_looked_t* looked = NULL;
  check_block_t* blocks = NULL;
  bool found = has_object(c, t, &looked, &blocks);
  check_free(blocks);

  if(!found)
    return;

  trace_caps_add(&leaf->caps, cap);

  if((cap == TK_ISO) || (cap == TK_TRN))
    leaf->unique_tuple = true;
}

// Whether the element type `type` can hold a value of the concrete type t,
// ignoring capabilities. If t is a tuple type, this covers only the empty
// interfaces in `type`, and the caller compares t with the tuple types in it.
// Adds the capabilities that `type` gives the value to `leaf`. The caller
// passes an empty leaf, or NULL if it doesn't need them. Apart from tuple
// types, this is value_match at compile time, for a type that isn't bare. It
// leaves out shared types (see shared_types), because a value needs them only
// in code that two types share.
static bool type_holds(compile_t* c, ast_t* type, reach_type_t* t,
  trace_leaf_t* leaf)
{
  if(t->underlying == TK_TUPLETYPE)
  {
    ast_t* tuples;
    ast_t* ifaces;
    trace_holder_split(type, &tuples, &ifaces, c->opt);
    bool holds = false;

    for(ast_t* x = ast_child(ifaces); x != NULL; x = ast_sibling(x))
    {
      if(iface_holds(c, x, t))
      {
        if(leaf != NULL)
          add_iface_cap(c, leaf, trace_member_cap(x), t);

        holds = true;
      }
    }

    ast_free_unattached(tuples);
    ast_free_unattached(ifaces);
    return holds;
  }

  if(t->underlying == TK_STRUCT)
  {
    ast_t* unfolded;
    ast_t* nominal = unfold_alias(type, &unfolded);
    bool holds = is_struct_type(nominal) && same_nominal(c, t, nominal);

    if(unfolded != NULL)
      ast_free_unattached(unfolded);

    if(holds && (leaf != NULL))
    {
      reach_type_t* target;
      token_id cap = struct_target(c, type, &target);

      if((target != NULL) && !is_pointer(target->ast))
        trace_caps_add(&leaf->caps, cap);
    }

    return holds;
  }

  object_type_t object;
  object_type_init(c, &object, type);
  bool probed = (leaf != NULL) && takes_fallback(c) && object_mode_matters(t) &&
    (trace_type(type, c) == TRACE_DYNAMIC);
  probed_holder_t probe;

  if(probed)
    probed_holder_init(c, &probe, &object, type);

  uint8_t mask = member_mask(c, &object, t, false, probed ? &probe : NULL);

  if(probed)
    probed_holder_destroy(&probe);

  object_type_destroy(&object);

  if((leaf != NULL) && object_mode_matters(t))
    leaf->caps = mask_caps(mask);

  return mask != 0;
}

// Whether `type` has a tuple type of n elements (see trace_holder_split).
static bool has_tuple(compile_t* c, ast_t* type, size_t n)
{
  ast_t* tuples;
  ast_t* ifaces;
  trace_holder_split(type, &tuples, &ifaces, c->opt);
  bool found = false;

  for(ast_t* x = ast_child(tuples); (x != NULL) && !found; x = ast_sibling(x))
    found = ast_childcount(x) == n;

  ast_free_unattached(tuples);
  ast_free_unattached(ifaces);
  return found;
}

// Whether `type` has a tuple type with an element of a bare type, at any depth.
static bool has_bare_element(compile_t* c, ast_t* type)
{
  ast_t* tuples;
  ast_t* ifaces;
  trace_holder_split(type, &tuples, &ifaces, c->opt);
  bool found = false;

  for(ast_t* x = ast_child(tuples); (x != NULL) && !found; x = ast_sibling(x))
  {
    for(ast_t* e = ast_child(x); (e != NULL) && !found; e = ast_sibling(e))
    {
      ast_t* unfolded;
      ast_t* elem = unfold_alias(e, &unfolded);
      found = (bare_element(c, elem) == BARE_BY_TYPE) ||
        has_bare_element(c, elem);

      if(unfolded != NULL)
        ast_free_unattached(unfolded);
    }
  }

  ast_free_unattached(tuples);
  ast_free_unattached(ifaces);
  return found;
}

// Whether the element type `type` can hold element `index` of a tuple that has
// the descriptor of `tuple`. The element is a concrete value and not a tuple.
// This is what tuple_matcher_body does for such an element, at compile time.
// See may_be_held_as_bare for `stopped`.
static bare_relation_t element_held(compile_t* c, reach_type_t* tuple,
  size_t index, ast_t* type, ast_t* stopped)
{
  reach_type_t* t = tuple->fields[index].type;
  bare_element_t bare = bare_element(c, type);

  if(bare == BARE_BY_TYPE)
    return may_be_held_as_bare(c, tuple, index, type, stopped);

  bool holds = (t->bare_method != NULL) ? (bare == BARE_ALWAYS) :
    type_holds(c, type, t, NULL);
  return holds ? BARE_RELATED : BARE_UNRELATED;
}

static int compare_type_names(const void* a, const void* b)
{
  return strcmp((*(reach_type_t* const*)a)->name,
    (*(reach_type_t* const*)b)->name);
}

// The run-time types that a value of the type t can have. They are in the order
// of their names, so the error doesn't depend on the order of a hash map.
static check_types_t* find_check_types(check_t* k, reach_type_t* t)
{
  for(check_types_t* p = k->types; p != NULL; p = p->next)
  {
    if(p->t == t)
      return p;
  }

  check_types_t* p = (check_types_t*)check_alloc(&k->blocks,
    sizeof(check_types_t));
  p->t = t;
  p->next = k->types;
  k->types = p;

  if(!t->is_trait)
  {
    p->types = (reach_type_t**)check_alloc(&k->blocks, sizeof(reach_type_t*));
    p->types[p->count++] = t;
    return p;
  }

  p->types = (reach_type_t**)check_alloc(&k->blocks,
    reach_type_cache_size(&t->subtypes) * sizeof(reach_type_t*));
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(sub->used)
      p->types[p->count++] = sub;
  }

  qsort(p->types, p->count, sizeof(reach_type_t*), compare_type_names);
  return p;
}

// Whether the cell can hold a value of the type slot->types->types[index].
static check_hold_t* cell_holds(check_t* k, check_slot_t* slot,
  check_cell_t* cell, size_t index)
{
  if(cell->holds == NULL)
    cell->holds = (check_hold_t*)check_alloc(slot->blocks,
      slot->types->count * sizeof(check_hold_t));

  check_hold_t* h = &cell->holds[index];

  if(h->known)
    return h;

  reach_type_t* t = slot->types->types[index];
  h->known = true;

  if(cell->type == NULL)
  {
    h->holds = true;
    add_iface_cap(k->c, &h->leaf, cell->cap, t);
    return h;
  }

  h->open = (t->underlying == TK_TUPLETYPE) &&
    has_tuple(k->c, cell->type, t->field_count);
  h->holds = type_holds(k->c, cell->type, t, &h->leaf);
  return h;
}

static bool leaf_same(const trace_leaf_t* a, const trace_leaf_t* b)
{
  return (caps_mask(&a->caps) == caps_mask(&b->caps)) &&
    (a->unique_tuple == b->unique_tuple);
}

static bool row_same_but_pairs(const check_row_t* a, const check_row_t* b)
{
  return (a->cells == b->cells) && leaf_same(&a->leaf, &b->leaf);
}

static bool rows_same(const check_row_t* a, const check_row_t* b)
{
  while((a != NULL) && (b != NULL))
  {
    if((a->pairs != b->pairs) || !row_same_but_pairs(a, b))
      return false;

    a = a->next;
    b = b->next;
  }

  return a == b;
}

// Adds a copy of `from` with the given cells to the end of the list at `*tail`.
static check_row_t* add_check_row(check_block_t** blocks, check_row_t*** tail,
  check_row_t* from, check_cell_t* cells)
{
  check_row_t* row = (check_row_t*)check_alloc(blocks, sizeof(check_row_t));
  *row = *from;
  row->cells = cells;
  row->next = NULL;
  **tail = row;
  *tail = &row->next;
  return row;
}

static bool has_pairs(check_pairs_t* pairs, check_pairs_t* others)
{
  for(; others != NULL; others = others->rest)
  {
    if(!has_pair(pairs, others->pair))
      return false;
  }

  return true;
}

// Adds a copy of `row` to the end of the list. If two rows differ only in their
// pairs, and one has all pairs of the other, the list keeps only the other.
// That row holds the value whenever the one with more pairs does, and both give
// the object the same capabilities. Without this, each level of unions in
// tuples could double the number of rows.
static void merge_check_row(check_block_t** blocks, check_row_t** list,
  check_row_t* row)
{
  while(*list != NULL)
  {
    check_row_t* other = *list;

    if(row_same_but_pairs(other, row))
    {
      if(has_pairs(row->pairs, other->pairs))
        return;

      if(has_pairs(other->pairs, row->pairs))
      {
        *list = other->next;
        continue;
      }
    }

    list = &other->next;
  }

  add_check_row(blocks, &list, row, row->cells);
}

// Whether the check already continued from these rows at this slot. If so, the
// slots after it would give the same result again. If not, adds the rows.
static bool seen_rows(check_slot_t* slot, check_row_t* rows)
{
  for(check_seen_t* s = slot->seen; s != NULL; s = s->next)
  {
    if(rows_same(s->rows, rows))
      return true;
  }

  check_seen_t* s = (check_seen_t*)check_alloc(slot->blocks,
    sizeof(check_seen_t));
  check_row_t** tail = &s->rows;

  for(check_row_t* row = rows; row != NULL; row = row->next)
    add_check_row(slot->blocks, &tail, row, row->cells);

  s->next = slot->seen;
  slot->seen = s;
  return false;
}

// The rows that can hold the value of `slot`, a bare value or a pointer.
static check_row_t* line_up_bare(check_t* k, check_block_t** blocks,
  check_slot_t* slot, check_row_t* rows)
{
  compile_t* c = k->c;
  check_row_t* result = NULL;

  for(check_row_t* row = rows; row != NULL; row = row->next)
  {
    // An empty interface can't hold a tuple with a bare element or a pointer.
    if(row->cells->type == NULL)
      continue;

    ast_t* unfolded;
    ast_t* type = unfold_alias(row->cells->type, &unfolded);
    check_row_t next = *row;
    next.cells = row->cells->next;
    ast_t* stopped = ast_from(type, TK_UNIONTYPE);
    bare_relation_t related = element_held(c, slot->tuple, slot->index, type,
      stopped);

    if(related == BARE_RELATED)
      merge_check_row(blocks, &result, &next);

    // The row holds the value if any one of the types is related, so each of
    // them gets a row.
    for(ast_t* x = ast_child(stopped);
      (related == BARE_UNDECIDED) && (x != NULL); x = ast_sibling(x))
    {
      next.pairs = add_check_pair(k, row->pairs, find_check_pair(k, x, type));
      merge_check_row(blocks, &result, &next);
    }

    ast_free_unattached(stopped);

    if(unfolded != NULL)
      ast_free_unattached(unfolded);
  }

  return result;
}

// The rows that can hold a value of the type slot->types->types[index]. With
// `follow`, each row gets the capabilities for that value.
static check_row_t* line_up_value(check_t* k, check_block_t** blocks,
  check_slot_t* slot, size_t index, check_row_t* rows, bool follow)
{
  check_row_t* result = NULL;

  for(check_row_t* row = rows; row != NULL; row = row->next)
  {
    check_hold_t* h = cell_holds(k, slot, row->cells, index);

    if(!h->holds)
      continue;

    check_row_t next = *row;
    next.cells = row->cells->next;

    if(follow)
      next.leaf = h->leaf;

    merge_check_row(blocks, &result, &next);
  }

  return result;
}

// Whether the rest of the slots can still lead to a conflict. They can only
// remove a row, or replace it with rows for the types in one of its cells.
static bool can_conflict(check_slot_t* slots, check_row_t* rows,
  reach_type_t* object)
{
  // Without an object to follow yet, a later slot can give one.
  bool leaves = (object == NULL) && (slots != NULL);
  bool pairs = false;

  for(check_row_t* row = rows; row != NULL; row = row->next)
  {
    leaves |= !leaf_same(&row->leaf, &rows->leaf);

    // If all rows need the same pairs, all of them match or none does.
    pairs |= row->pairs != rows->pairs;

    for(check_cell_t* cell = row->cells; cell != NULL; cell = cell->next)
      pairs |= cell->bare;
  }

  return leaves && pairs;
}

// The order in which to compare the elements of a tuple. The bare ones go
// first, because without an undecided pair the others often need no work. The
// abstract ones go last, because each type that can be there is compared
// separately.
static int slot_order(reach_type_t* t)
{
  if((t->bare_method != NULL) || is_pointer(t->ast))
    return 0;

  if(t->is_trait)
    return 3;

  return (t->underlying == TK_TUPLETYPE) ? 2 : 1;
}

static void line_up(check_t* k, check_slot_t* slots, check_row_t* rows,
  reach_type_t* object);

// Adds a cell for the slot to the front of the row's cells: element
// `slot->index` of `tuple`, or, if `tuple` is NULL, an element of a tuple that
// an empty interface with the capability `cap` holds. Rows with the same types
// from this slot on share their cells, so merge_check_row can compare pointers.
static void add_check_cell(check_t* k, check_slot_t* slot, check_row_t* row,
  ast_t* tuple, token_id cap)
{
  ast_t* type = (tuple != NULL) ? ast_childidx(tuple, slot->index) : NULL;

  for(check_cell_t* x = slot->cells; x != NULL; x = x->down)
  {
    if((x->next == row->cells) && (x->cap == cap) &&
      ((x->type == type) || ((x->type != NULL) && (type != NULL) &&
      holder_type_same(x->type, type, keys_unordered(k->c)))))
    {
      row->cells = x;
      return;
    }
  }

  check_cell_t* cell = (check_cell_t*)check_alloc(slot->blocks,
    sizeof(check_cell_t));

  if(type != NULL)
  {
    cell->type = type;
    cell->bare = has_bare_element(k->c, type);
  }

  cell->cap = cap;
  cell->next = row->cells;
  cell->down = slot->cells;
  slot->cells = cell;
  row->cells = cell;
}

// Compares a value of the tuple type t in the slot before `rest`. Each of its
// elements gets a slot, and each tuple type or empty interface that may hold it
// gets a row.
static void line_up_tuple(check_t* k, reach_type_t* t, check_slot_t* rest,
  check_row_t* rows, reach_type_t* object)
{
  compile_t* c = k->c;
  check_block_t* blocks = NULL;
  size_t n = t->field_count;
  check_slot_t* all = (check_slot_t*)check_alloc(&blocks,
    n * sizeof(check_slot_t));
  check_slot_t* slots = rest;
  size_t count = 0;

  for(int o = 3; o >= 0; o--)
  {
    for(size_t i = 0; i < n; i++)
    {
      if(slot_order(t->fields[i].type) != o)
        continue;

      check_slot_t* slot = &all[count++];
      slot->tuple = t;
      slot->index = i;
      slot->types = (o != 0) ? find_check_types(k, t->fields[i].type) : NULL;
      slot->blocks = &blocks;
      slot->next = slots;
      slots = slot;
    }
  }

  pony_assert(count == n);

  // Owns the types that the new cells point to.
  ast_t* owner = ast_from(k->holder, TK_UNIONTYPE);
  check_row_t* result = NULL;
  check_row_t** tail = &result;

  for(check_row_t* row = rows; row != NULL; row = row->next)
  {
    check_cell_t* cell = row->cells;

    if(cell->type == NULL)
    {
      check_row_t* next = add_check_row(&blocks, &tail, row, cell->next);

      for(size_t i = 0; i < n; i++)
        add_check_cell(k, &all[i], next, NULL, cell->cap);

      continue;
    }

    ast_t* tuples;
    ast_t* ifaces;
    trace_holder_split(cell->type, &tuples, &ifaces, c->opt);
    ast_append(owner, tuples);
    ast_append(owner, ifaces);

    for(ast_t* x = ast_child(tuples); x != NULL; x = ast_sibling(x))
    {
      if(ast_childcount(x) != n)
        continue;

      check_row_t* next = add_check_row(&blocks, &tail, row, cell->next);

      for(size_t i = 0; i < n; i++)
        add_check_cell(k, &all[i], next, x, TK_NONE);
    }

    for(ast_t* x = ast_child(ifaces); x != NULL; x = ast_sibling(x))
    {
      if(!iface_holds(c, x, t))
        continue;

      check_row_t* next = add_check_row(&blocks, &tail, row, cell->next);

      for(size_t i = 0; i < n; i++)
        add_check_cell(k, &all[i], next, NULL, trace_member_cap(x));
    }
  }

  line_up(k, slots, result, object);
  ast_free_unattached(owner);
  check_free(blocks);
}

// Reports an error for each two rows between which an undecided pair decides,
// if that changes the trace mode of `object`. All slots have been compared.
static void check_rows(check_t* k, check_block_t** blocks, check_row_t* rows,
  reach_type_t* object)
{
  size_t count = 0;
  size_t pair_count = 0;

  for(check_row_t* row = rows; row != NULL; row = row->next)
  {
    count++;

    for(check_pairs_t* p = row->pairs; p != NULL; p = p->rest)
      pair_count++;
  }

  trace_row_t* modes = (trace_row_t*)check_alloc(blocks,
    count * sizeof(trace_row_t));
  size_t* checks = (size_t*)check_alloc(blocks, pair_count * sizeof(size_t));
  size_t i = 0;

  for(check_row_t* row = rows; row != NULL; row = row->next, i++)
  {
    modes[i].leaf = row->leaf;
    modes[i].checks = checks;

    for(check_pairs_t* p = row->pairs; p != NULL; p = p->rest)
      modes[i].checks[modes[i].check_count++] = p->pair->id;

    checks += modes[i].check_count;
  }

  i = 0;

  // codegen_hold_report keeps one of the reports for each traced type.
  for(check_row_t* row = rows; row != NULL; row = row->next, i++)
  {
    size_t j = 0;

    for(check_row_t* other = rows; other != NULL; other = other->next, j++)
    {
      if(!trace_row_changes(modes, count, i, j))
        continue;

      for(check_pairs_t* p = other->pairs; p != NULL; p = p->rest)
      {
        if(!has_pair(row->pairs, p->pair))
          report_undecided_bare(k, p->pair, object);
      }
    }
  }
}

// Compares the values of the slots with the rows. `object` is the type of the
// object that the check follows, or NULL if it doesn't follow one yet.
static void line_up(check_t* k, check_slot_t* slots, check_row_t* rows,
  reach_type_t* object)
{
  check_block_t* blocks = NULL;

  while((slots != NULL) && (rows != NULL) && (slots->types == NULL))
  {
    rows = line_up_bare(k, &blocks, slots, rows);
    slots = slots->next;
  }

  if((rows == NULL) || !can_conflict(slots, rows, object))
  {
    check_free(blocks);
    return;
  }

  if(slots == NULL)
  {
    check_rows(k, &blocks, rows, object);
    check_free(blocks);
    return;
  }

  if(seen_rows(slots, rows))
  {
    check_free(blocks);
    return;
  }

  for(size_t i = 0; i < slots->types->count; i++)
  {
    // A tuple is compared element by element only if a row has a tuple type for
    // it. So each time, the types of the rows lose one level of tuples, and
    // this ends even when a tuple type can hold itself.
    reach_type_t* t = slots->types->types[i];
    bool open = false;

    for(check_row_t* row = rows; (row != NULL) && !open; row = row->next)
      open = cell_holds(k, slots, row->cells, i)->open;

    if(open)
    {
      line_up_tuple(k, t, slots->next, rows, object);
      continue;
    }

    // The object to follow can be this value or a value in a later slot.
    if(object == NULL)
      line_up(k, slots->next, line_up_value(k, &blocks, slots, i, rows, true),
        t);

    line_up(k, slots->next, line_up_value(k, &blocks, slots, i, rows, false),
      object);
  }

  check_free(blocks);
}

// Reports an error for each traced type in which an undecided check of two bare
// types changes the trace mode of an object. The trace takes the types as
// related. So without the error, the collector could free objects that the
// program can still reach through an object in the value.
//
// The check covers each tuple type that the program uses. For a union that is
// stored in place, it covers only the tuple type that the union is stored as.
// may_be_held_as_bare compares the bare elements of its other tuples.
static void check_undecided_bare(compile_t* c)
{
  reach_use_parts(c->reach, c->opt);
  check_t k;
  memset(&k, 0, sizeof(check_t));
  k.c = c;

  for(holder_trace_t* h = c->holder_trace_first; h != NULL; h = h->next)
  {
    if(!has_bare_element(c, h->type))
      continue;

    k.holder = h->type;
    check_cell_t cell;
    memset(&cell, 0, sizeof(check_cell_t));
    cell.type = h->type;
    check_row_t row;
    memset(&row, 0, sizeof(check_row_t));
    row.cells = &cell;
    ast_t* stored = type_with_storage(h->type, c->opt);

    // As in stored_union_trace_body, each value has the descriptor of the type
    // that the union is stored as.
    if((stored != NULL) && (type_stored_union(stored) != NULL))
    {
      k.value = reach_type(c->reach, stored, c->opt);
      pony_assert(k.value != NULL);
      line_up_tuple(&k, k.value, NULL, &row, NULL);
      ast_free_unattached(stored);
      continue;
    }

    ast_free_unattached(stored);
    size_t i = HASHMAP_BEGIN;

    while((k.value = reach_types_next(&c->reach->types, &i)) != NULL)
    {
      if(k.value->used && (k.value->underlying == TK_TUPLETYPE))
        line_up_tuple(&k, k.value, NULL, &row, NULL);
    }
  }

  for(check_bare_t* b = k.bare_types; b != NULL; b = b->next)
    ast_free_unattached(b->type);

  check_free(k.blocks);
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
    c->shared_holder = h->type;
    c->shared_forms = h->shared_forms;
    holder_trace_body(c, h);

    // A body traces nested values itself, never through another holder
    // function.
    pony_assert(holder_traces_size(&c->holder_traces) == count);
  }

  c->shared_holder = NULL;
  c->shared_forms = 0;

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

  if(c->undecided_bare != NULL)
    check_undecided_bare(c);

  while(c->undecided_bare != NULL)
  {
    undecided_bare_t* u = c->undecided_bare;
    c->undecided_bare = u->next;
    ast_free_unattached(u->value);
    ast_free_unattached(u->member);
    POOL_FREE(undecided_bare_t, u);
  }

  while(c->shared_types != NULL)
  {
    shared_types_t* s = c->shared_types;
    c->shared_types = s->next;
    reach_type_cache_destroy(&s->types);
    POOL_FREE(shared_types_t, s);
  }

  if(c->keyed_types != NULL)
  {
    ponyint_pool_free_size(c->keyed_type_alloc * sizeof(keyed_type_t),
      c->keyed_types);
    c->keyed_types = NULL;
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

static void trace_known(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  ast_t* type, int mutability)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  // The object can have one of the type's shared types. Then its own descriptor
  // says how to trace its fields. A struct has no descriptor.
  if((mutability != PONY_TRACE_OPAQUE) && (t->underlying == TK_CLASS) &&
    holds_shared_types(c, type))
  {
    bool routed = type_may_be_routed(t, 0);
    reach_type_cache_t* shared = shared_types(c, type);
    size_t i = HASHMAP_BEGIN;
    reach_type_t* k;

    while(!routed && ((k = reach_type_cache_next(shared, &i)) != NULL))
      routed = type_may_be_routed(k, 0);

    trace_with_desc(c, ctx, object, gendesc_fetch(c, object), routed,
      mutability);
    return;
  }

  gentrace_known(c, ctx, object, t, mutability);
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
      trace_nullable_pointer_target(c, ctx, value, type);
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
