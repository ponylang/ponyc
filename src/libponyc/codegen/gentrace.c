#include "gentrace.h"
#include "gencall.h"
#include "gendesc.h"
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
 * tracing the second element.
 *
 * boxes_only: The value is a boxed tuple, so a switch on its type id needs
 * cases only for the tuple types with a mode stronger than the mode for type,
 * and every other type keeps the mode for type.
 */
static void trace_dynamic(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  ast_t* type, ast_t* orig, ast_t* tuple, bool boxes_only,
  LLVMBasicBlockRef next_block);

static bool holder_may_hold_box(compile_t* c, ast_t* type);

static trace_t trace_type(ast_t* type, compile_t* c);
static void call_tuple_walk_fields(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef fields, LLVMValueRef desc);
static LLVMValueRef trace_tag_fun(compile_t* c, bool routed);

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
// kept for programs where holders keep testing each member (#8005; see
// holder_trace_body).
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
  if(c->reach->any_typeargs_differ)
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
// capability gives a mutable trace. A holder's trace function traces a boxed
// tuple's element once for each tuple member of a union, and the first trace
// that isn't opaque sets the struct's mode, so an immutable trace from one
// member could win over a mutable one from another. An opaque trace never
// sets it, so a tag NullablePointer's target is traced opaquely, though a
// non-tag NullablePointer element of another member still traces it.
// TODO(#8022): combine the capabilities of every live member instead.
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

// Whether type is written trn, ref or box, not as an alias. TODO: probe such a
// type when #7823 is fixed. Until then, a tuple pattern's probe treats the
// sibling elements as don't-care and rejects reads that only a sibling
// element's type makes safe, so such a type in a tuple pattern gets the
// mutable trace without a probe. A trn! is probed: its object can be another
// actor's object held as a tag member.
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

typedef struct nominal_probe_t
{
  pass_opt_t* opt;
  ast_t* type;
  ast_t* orig;
  ast_t* match_type;
} nominal_probe_t;

static bool nominal_extractable(token_id cap, void* data)
{
  nominal_probe_t* p = (nominal_probe_t*)data;
  type_replace_cap(p->type, cap);
  return is_extractable(p->orig, p->match_type, p->opt) == MATCHTYPE_ACCEPT;
}

static int trace_cap_nominal_probe(pass_opt_t* opt, ast_t* type, ast_t* orig,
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

  nominal_probe_t p = {opt, type, orig, match_type};
  return probe_trace_mode(orig_cap, nominal_extractable, &p);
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
static bool extractable_as(pass_opt_t* opt, ast_t* type, ast_t* pattern,
  ast_t* orig, ast_t* tuple)
{
  if(tuple == NULL)
    return is_extractable(orig, pattern, opt) == MATCHTYPE_ACCEPT;

  ast_t* standin = member_standin_begin(type, pattern);
  bool r = is_extractable(orig, tuple, opt) == MATCHTYPE_ACCEPT;
  member_standin_end(type, standin);
  return r;
}

// The trace mode for an object of the class sub held as the abstract type in
// the tuple pattern if there is one.
static int class_trace_mode(pass_opt_t* opt, reach_type_t* sub, ast_t* type,
  ast_t* orig, ast_t* tuple)
{
  // The run-time type stands in for type with the capability of type's alias.
  // It stays an alias when type is one, so that in a tuple pattern it is
  // probed as type is.
  token_id eph = (type_eph(type) == TK_ALIASED) ? TK_ALIASED : TK_NONE;
  ast_t* probe = replace_cap_and_ephemeral(sub->ast, cap_single(type), eph);
  int mode;

  if(tuple == NULL)
  {
    mode = trace_cap_nominal(opt, probe, orig, NULL);
  } else {
    ast_t* standin = member_standin_begin(type, probe);
    mode = trace_cap_nominal(opt, standin, orig, tuple);
    member_standin_end(type, standin);
  }

  ast_free_unattached(probe);
  return mode;
}

typedef struct tuple_probe_t
{
  pass_opt_t* opt;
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
        ast_append(pattern, ast_from(child, TK_DONTCARETYPE));

      j++;
    }

    r = extractable_as(p->opt, p->type, pattern, p->orig, p->tuple);
    ast_free_unattached(pattern);
  }

  ast_free_unattached(lifted);
  return r;
}

// The trace mode for a boxed or inline tuple of the type sub held as the
// abstract type in the tuple pattern if there is one.
static int tuple_trace_mode(pass_opt_t* opt, reach_type_t* sub, ast_t* type,
  ast_t* orig, ast_t* tuple)
{
  tuple_probe_t p = {opt, sub, type, orig, tuple};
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

// Whether a reachable run-time type of the abstract type, held in the tuple
// pattern if there is one, has a stronger trace mode than mutability, the
// mode for type itself. Code can extract a run-time type where it can't
// extract type, because the run-time type can rule out the other members of
// orig. For example, code can't match a U val out of a (T tag | U val),
// because a class can provide both T and U, but it can match out a class that
// provides U and not T.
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

    switch(sub->underlying)
    {
      case TK_CLASS:
        if(!stronger_tuples_only)
          mode = class_trace_mode(c->opt, sub, type, orig, tuple);
        break;

      case TK_TUPLETYPE:
        mode = tuple_trace_mode(c->opt, sub, type, orig, tuple);
        break;

      default: {}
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
  ast_t* tuple, int mutability, bool boxes_only, LLVMBasicBlockRef next_block)
{
  subtype_modes_t s = {NULL, NULL, 0, 0, false};

  if(!add_subtype_modes(c, &s, type, orig, tuple, mutability, boxes_only))
  {
    subtype_modes_free(&s);
    return true;
  }

  // Without boxes_only, s holds every run-time type of type, so the default
  // can be the most common mode among the types not traced element by element.
  // With boxes_only, it holds only the stronger tuple types, so the default
  // stays mutability.
  int other_mode = mutability;

  if(!boxes_only)
  {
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

static void trace_tuple(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* type)
{
  pony_assert(ast_id(type) == TK_TUPLETYPE);
  unsigned i = 0;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    LLVMValueRef elem = LLVMBuildExtractValue(c->builder, value, i, "");
    gentrace(c, ctx, elem, child);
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
  bool boxes_only, LLVMBasicBlockRef next_block)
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
      trace_dynamic(c, ctx, object, standin, orig, tuple, boxes_only,
        next_block);
      member_standin_end(type, standin);
    } else {
      trace_dynamic(c, ctx, object, child, orig, tuple, boxes_only,
        next_block);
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

      // Code that can read an inline tuple held as a trn, ref, box or trn!
      // type reads each element with the capability it had when the tuple was
      // built, and the descriptor traces each element with that capability.
      if(is_box_family(cap_single(type)))
        return true;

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
        ast_t* standin = member_standin_begin(type, child);
        bool r = inline_tuple_readable(opt, standin, orig, tuple);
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
      bool r = inline_tuple_readable(opt, unfolded, orig, tuple);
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

      if(trace_cap_nominal(c->opt, type, orig, tuple) != PONY_TRACE_OPAQUE)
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

      int mutability = trace_cap_nominal(c->opt, type, orig, tuple);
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
            trace_dynamic(c, ctx, object, stripped, orig, tuple, false,
              next_block);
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
          trace_dynamic(c, ctx, object, swap, orig, tuple, false, next_block);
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
          if(inline_tuple_readable(c->opt, swap, orig, tuple))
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
              call_tuple_walk_fields(c, ctx, field_ptr, field_desc);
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

static void trace_dynamic_nominal(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, ast_t* type, ast_t* orig, ast_t* tuple,
  bool boxes_only, LLVMBasicBlockRef next_block)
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

  LLVMValueRef desc = gendesc_fetch(c, object);
  LLVMValueRef test = gendesc_isnominal(c, desc, type);

  LLVMBasicBlockRef is_true = codegen_block(c, "");
  LLVMBuildCondBr(c->builder, test, is_true, is_false);

  // Trace as this type.
  LLVMPositionBuilderAtEnd(c->builder, is_true);

  if(trace_stronger_subtypes(c, ctx, object, desc, type, orig, tuple,
    mutability, boxes_only, next_block))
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
  ast_t* type, ast_t* orig, ast_t* tuple, bool boxes_only,
  LLVMBasicBlockRef next_block)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      trace_dynamic_union_or_isect(c, ctx, object, type, orig, tuple,
        boxes_only, next_block);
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
      trace_dynamic_nominal(c, ctx, object, type, orig, tuple, boxes_only,
        next_block);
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
          trace_dynamic(c, ctx, object, unfolded, orig, tuple, boxes_only,
            next_block);
          ast_swap(unfolded, type);
        } else {
          pony_assert(tuple == NULL);
          trace_dynamic(c, ctx, object, unfolded, orig, tuple, boxes_only,
            next_block);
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
  ast_t* type;
  ast_t* unfolded;
  trace_t method;
} holder_info_t;

static void holder_info_init(compile_t* c, holder_info_t* h, ast_t* holder)
{
  h->type = unfold_alias(holder, &h->unfolded);
  h->method = trace_type(h->type, c);
}

static void holder_info_free(holder_info_t* h)
{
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
static bool holder_type_same(ast_t* a, ast_t* b)
{
  if(ast_id(a) != ast_id(b))
    return false;

  switch(ast_id(a))
  {
    case TK_NOMINAL:
      return (ast_data(a) == ast_data(b)) &&
        holder_type_same(ast_childidx(a, 2), ast_childidx(b, 2)) &&
        (ast_id(ast_childidx(a, 3)) == ast_id(ast_childidx(b, 3))) &&
        (ast_id(ast_childidx(a, 4)) == ast_id(ast_childidx(b, 4)));

    case TK_ID:
      return ast_name(a) == ast_name(b);

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      if(ast_data(a) != ast_data(b))
        return false;
      break;

    case TK_ARROW:
    case TK_CAPENTRY:
      return type_same_tree(a, b);

    default: {}
  }

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!holder_type_same(ca, cb))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

// A hash of a holder type that is the same for any two types holder_type_same
// accepts.
static size_t holder_type_hash(ast_t* type)
{
  size_t h = ponyint_hash_size((size_t)ast_id(type));

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      h ^= ponyint_hash_ptr(ast_data(type));
      h = (h * 31) + holder_type_hash(ast_childidx(type, 2));
      h = (h * 31) + (size_t)ast_id(ast_childidx(type, 3));
      return (h * 31) + (size_t)ast_id(ast_childidx(type, 4));

    case TK_ID:
      return h ^ ponyint_hash_ptr(ast_name(type));

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      h ^= ponyint_hash_ptr(ast_data(type));
      break;

    case TK_ARROW:
    case TK_CAPENTRY:
      return type_tree_hash(type);

    default: {}
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    h = (h * 31) + holder_type_hash(c);

  return h;
}

bool gentrace_params_agree(reach_method_t* a, reach_method_t* b)
{
  if(a->param_count != b->param_count)
    return false;

  for(size_t i = 0; i < a->param_count; i++)
  {
    ast_t* a_unfolded;
    ast_t* b_unfolded;
    ast_t* a_type = unfold_alias(a->params[i].ast, &a_unfolded);
    ast_t* b_type = unfold_alias(b->params[i].ast, &b_unfolded);
    bool same = holder_type_same(a_type, b_type);

    if(a_unfolded != NULL)
      ast_free_unattached(a_unfolded);

    if(b_unfolded != NULL)
      ast_free_unattached(b_unfolded);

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

  ((compile_type_t*)t->c_type)->trace_fn = codegen_addfun(c,
    genname_trace(t->name, c->opt->strtab), c->trace_fn, true);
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

  // The next entry, in request order.
  holder_trace_t* next;
};

static size_t holder_trace_hash(holder_trace_t* h)
{
  return holder_type_hash(h->type);
}

static bool holder_trace_cmp(holder_trace_t* a, holder_trace_t* b)
{
  return holder_type_same(a->type, b->type);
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
  size_t index = HASHMAP_UNKNOWN;
  holder_trace_t* h = holder_traces_get(&c->holder_traces, &key, &index);

  if(h == NULL)
  {
    char name[48];
    snprintf(name, sizeof(name), GENTRACE_HOLDER_NAME "%zu",
      holder_traces_size(&c->holder_traces));

    h = POOL_ALLOC(holder_trace_t);
    h->type = ast_dup(type);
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
// that's whether reach counts k among its subtypes, which is what the trait
// bitmap records. For a class, actor or primitive, it's whether k is its reach
// type or the same nominal type.
static bool object_leaf_live(compile_t* c, object_type_t* n, reach_type_t* k)
{
  if(n->abstract)
  {
    if(n->t == NULL)
      return false;

    size_t index = HASHMAP_UNKNOWN;
    return reach_type_cache_get(&n->t->subtypes, k, &index) != NULL;
  }

  if(n->t == k)
    return true;

  return (ast_id(k->ast) == TK_NOMINAL) &&
    reach_same_nominal(k->ast, n->ast, c->opt);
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

// The members of type that a boxed tuple can match: tuples, interfaces, and
// intersections whose every part has such a member. An intersection is kept
// whole. Returns NULL if there are none. The caller owns the result, a new
// tree that trace_dynamic can swap nodes in.
static ast_t* box_members(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return ast_dup(type);

    case TK_NOMINAL:
      if(ast_id((ast_t*)ast_data(type)) == TK_INTERFACE)
        return ast_dup(type);

      return NULL;

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* member = box_members(child);

        if(member == NULL)
          return NULL;

        ast_free_unattached(member);
      }

      return ast_dup(type);

    case TK_UNIONTYPE:
    {
      ast_t* kept = ast_from(type, TK_UNIONTYPE);
      size_t count = 0;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* member = box_members(child);

        if(member != NULL)
        {
          ast_append(kept, member);
          count++;
        }
      }

      if(count == 0)
      {
        ast_free_unattached(kept);
        return NULL;
      }

      if(count == 1)
      {
        ast_t* member = ast_pop(kept);
        ast_free_unattached(kept);
        return member;
      }

      return kept;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* member = box_members(unfolded);
      ast_free_unattached(unfolded);
      return member;
    }

    default: {}
  }

  return NULL;
}

// Traces object, held through holder, by testing it against each member of
// type, then branches to done. type is a new tree, which this function frees;
// trace_dynamic swaps nodes in it.
static void trace_by_members(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef object, ast_t* holder, ast_t* type, bool boxes_only,
  LLVMBasicBlockRef done)
{
  // Code can consume a value before it matches on it, and a match on an iso^
  // or trn^ member can take out what a match on an iso or trn member can't.
  // So the trace probes what code can take out of a consumed holder.
  ast_t* orig = consume_type(holder, TK_NONE, true, NULL, c->opt);

  if((orig == NULL) || (orig == holder))
    orig = ast_dup(holder);

  resolve_aliased_members(&orig);
  LLVMBasicBlockRef next_block = codegen_block(c, "");
  trace_dynamic(c, ctx, object, type, orig, NULL, boxes_only, next_block);
  ast_free_unattached(orig);
  ast_free_unattached(type);

  LLVMBuildBr(c->builder, next_block);
  LLVMMoveBasicBlockAfter(next_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, next_block);
  LLVMBuildBr(c->builder, done);
}

static void holder_trace_body(compile_t* c, holder_trace_t* h)
{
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

  // When two nominal types share a reach type but their type arguments aren't
  // equivalent, such as G[String iso] and G[String iso^] (#8005), a match can
  // take a readable reference out of a value that a tag member holds, and
  // reach can leave a type out of the run-time types of a holder that can hold
  // it. trace_caps_mode and the switch on the type id don't cover either. Until
  // #8005 is fixed, every holder in such a program tests the value against
  // each member, and intersections are traced by isect_trace_by_parts.
  if(c->reach->any_typeargs_differ)
  {
    trace_by_members(c, ctx, object, h->type, ast_dup(h->type), false, done);
  } else {
    // Only a tuple's descriptor has a field list. A boxed tuple is traced by
    // testing it against the members that can hold a box, and any other
    // object with the mode for its run-time type.
    LLVMValueRef desc = gendesc_fetch(c, object);
    ast_t* type = holder_may_hold_box(c, h->type) ?
      box_members(h->type) : NULL;

    if(type == NULL)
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

      LLVMMoveBasicBlockAfter(box_block, LLVMGetInsertBlock(c->builder));
      LLVMPositionBuilderAtEnd(c->builder, box_block);
      trace_by_members(c, ctx, object, h->type, type, true, done);
    }
  }

  LLVMMoveBasicBlockAfter(done, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, done);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

// Declares one of the functions for tracing through tag in the first module,
// the first time a site needs it.
static LLVMValueRef tag_fun(compile_t* c, LLVMValueRef* fun, const char* name,
  LLVMTypeRef type, bool pony_abi)
{
  if(*fun == NULL)
    *fun = trace_fun_decl(c, name, type, pony_abi);

  return codegen_resolve_function(c, *fun);
}

// Returns the function that traces a value held through tag. That function
// visits a boxed tuple as opaque and walks its elements as opaque, so they
// stay alive while the box does.
static LLVMValueRef trace_tag_fun(compile_t* c, bool routed)
{
  if(routed)
    return tag_fun(c, &c->trace_tag_routed_fn, "TraceTagRouted", c->trace_fn,
      true);

  return tag_fun(c, &c->trace_tag_fn, "TraceTag", c->trace_fn, true);
}

// The opaque walk over a box's elements. The runtime calls it from its trace
// stack, so it has the C convention.
static LLVMValueRef tuple_walk_fun(compile_t* c)
{
  return tag_fun(c, &c->tuple_walk_fn, "TupleWalk.opaque", c->trace_fn,
    false);
}

// The opaque walk over a tuple's fields.
static LLVMValueRef tuple_walk_fields_fun(compile_t* c, LLVMTypeRef* type)
{
  LLVMTypeRef params[3] = {c->ptr, c->ptr, c->ptr};
  *type = LLVMFunctionType(c->void_type, params, 3, false);
  return tag_fun(c, &c->tuple_walk_fields_fn, "TupleWalkFields.opaque",
    *type, true);
}

static void call_tuple_walk_fields(compile_t* c, LLVMValueRef ctx,
  LLVMValueRef fields, LLVMValueRef desc)
{
  LLVMTypeRef type;
  LLVMValueRef fun = tuple_walk_fields_fun(c, &type);
  LLVMValueRef args[3] = {ctx, fields, desc};
  codegen_call(c, type, fun, args, 3, true);
}

static void trace_tag_body(compile_t* c, LLVMValueRef fun, bool routed)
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

  // Only a tuple's descriptor has a field list. A tuple's descriptor has a
  // trace function only when some element can hold a pointer to trace, so a
  // box without one has nothing to walk.
  LLVMValueRef desc = gendesc_fetch(c, object);
  LLVMValueRef is_box = LLVMBuildAnd(c->builder,
    LLVMBuildIsNotNull(c->builder, gendesc_fieldlist(c, desc), ""),
    LLVMBuildIsNotNull(c->builder, gendesc_trace(c, desc), ""), "");
  LLVMBasicBlockRef box_block = codegen_block(c, "box");
  LLVMBasicBlockRef object_block = codegen_block(c, "object");
  LLVMBuildCondBr(c->builder, is_box, box_block, object_block);

  LLVMPositionBuilderAtEnd(c->builder, box_block);
  LLVMValueRef args[4];
  args[0] = ctx;
  args[1] = object;
  args[2] = tuple_walk_fun(c);
  args[3] = LLVMConstInt(c->i32, PONY_TRACE_OPAQUE, false);
  gencall_runtime(c, "ponyint_trace_tuple", args, 4, "");
  LLVMBuildBr(c->builder, done);

  LLVMPositionBuilderAtEnd(c->builder, object_block);
  args[2] = LLVMConstInt(c->i32, PONY_TRACE_OPAQUE, false);
  gencall_runtime(c,
    routed ? "pony_traceunknown_routed" : "pony_traceunknown", args, 3, "");
  LLVMBuildBr(c->builder, done);

  LLVMPositionBuilderAtEnd(c->builder, done);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

static void tuple_walk_body(compile_t* c)
{
  LLVMValueRef fun = c->tuple_walk_fn;
  codegen_startfun(c, fun, NULL, NULL, NULL, false);
  LLVMValueRef ctx = LLVMGetParam(fun, 0);
  LLVMValueRef box = LLVMGetParam(fun, 1);
  LLVMValueRef desc = gendesc_fetch(c, box);
  call_tuple_walk_fields(c, ctx, gendesc_ptr_to_fields(c, box, desc), desc);
  LLVMBuildRetVoid(c->builder);
  codegen_finishfun(c);
}

// A tuple that is a subtype of an empty interface, which is the only kind
// these walks see, has no struct, Pointer, NullablePointer or bare-lambda
// element: each element is an object, a boxed tuple, an inline tuple or a
// machine word.
static void tuple_walk_fields_body(compile_t* c)
{
  LLVMValueRef fun = c->tuple_walk_fields_fn;
  codegen_startfun(c, fun, NULL, NULL, NULL, false);
  LLVMValueRef ctx = LLVMGetParam(fun, 0);
  LLVMValueRef fields = LLVMGetParam(fun, 1);
  LLVMValueRef desc = LLVMGetParam(fun, 2);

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
  codegen_call(c, c->trace_fn, trace_tag_fun(c, true), args, 2, true);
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
  call_tuple_walk_fields(c, ctx, field_ptr, field_desc);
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
    unsigned trap_id = LLVMLookupIntrinsicID("llvm.trap", 9);
    LLVMValueRef trap = LLVMGetIntrinsicDeclaration(c->module, trap_id, NULL,
      0);
    LLVMBuildCall2(c->builder, LLVMIntrinsicGetType(c->context, trap_id, NULL,
      0), trap, NULL, 0, "");
    LLVMBuildUnreachable(c->builder);
    LLVMPositionBuilderAtEnd(c->builder, traced_block);
  }

  LLVMValueRef known[4];
  known[0] = ctx;
  known[1] = gendesc_fieldload(c, fields, info);
  known[2] = field_desc;
  known[3] = LLVMConstInt(c->i32, PONY_TRACE_OPAQUE, false);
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

    // A body traces nested values through trace_dynamic, never through
    // another holder function.
    pony_assert(holder_traces_size(&c->holder_traces) == count);
  }

  (void)count;

  // A body of a function for tracing through tag can declare another one, so
  // this loop emits bodies until every declared function has one.
  bool emitted = true;

  while(emitted)
  {
    emitted = false;

    if(needs_body(c->trace_tag_fn))
    {
      trace_tag_body(c, c->trace_tag_fn, false);
      emitted = true;
    }

    if(needs_body(c->trace_tag_routed_fn))
    {
      trace_tag_body(c, c->trace_tag_routed_fn, true);
      emitted = true;
    }

    if(needs_body(c->tuple_walk_fn))
    {
      tuple_walk_body(c);
      emitted = true;
    }

    if(needs_body(c->tuple_walk_fields_fn))
    {
      tuple_walk_fields_body(c);
      emitted = true;
    }
  }

  c->holder_traces_done = true;
}

// Whether a value held through this type can be a boxed tuple: some tuple
// type is among its run-time types, or the type has no reach type, so its
// run-time types are unknown.
static bool holder_may_hold_box(compile_t* c, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if(t == NULL)
    return true;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(sub->underlying == TK_TUPLETYPE)
      return true;
  }

  return false;
}

void gentrace(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* holder)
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
      trace_unknown(c, ctx, value, PONY_TRACE_IMMUTABLE, type);
      break;

    case TRACE_MUT_KNOWN:
      trace_known(c, ctx, value, type, PONY_TRACE_MUTABLE);
      break;

    case TRACE_MUT_UNKNOWN:
      trace_unknown(c, ctx, value, PONY_TRACE_MUTABLE, type);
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
          trace_tag_fun(c, may_be_routed(c, type)), args, 2, true);
      } else {
        trace_unknown(c, ctx, value, PONY_TRACE_OPAQUE, type);
      }
      break;

    case TRACE_DYNAMIC:
    {
      LLVMValueRef args[2];
      args[0] = ctx;
      args[1] = value;
      codegen_call(c, c->trace_fn, holder_trace_fun(c, type), args, 2, true);
      break;
    }

    case TRACE_TUPLE:
      trace_tuple(c, ctx, value, type);
      break;
  }

  holder_info_free(&h);
}
