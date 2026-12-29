#include "genmatch.h"
#include "genbox.h"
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
#include "gentrace.h"
#include "../expr/match.h"
#include "../expr/operator.h"
#include "../pass/expr.h"
#include "../pass/traits.h"
#include "../type/subtype.h"
#include "../type/matchtype.h"
#include "../type/overlap.h"
#include "../type/alias.h"
#include "../type/cap.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../type/lookup.h"
#include "../ast/printbuf.h"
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
  // Statically impossible, jumped away, or a case that is a compile error;
  // block terminated.
  MATCH_NEVER,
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
  // The case, and its pattern's type.
  ast_t* the_case;
  ast_t* case_type;
  bool consume_pattern;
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
  match_indet_t* undecided, LLVMBasicBlockRef next_block);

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

// Whether `args` is a list of at least one type argument.
static bool has_typeargs(ast_t* args)
{
  return (args != NULL) && (ast_id(args) == TK_TYPEARGS) &&
    (ast_child(args) != NULL);
}

static void print_typeargs(printbuf_t* buf, ast_t* args, strtable_t* strtab)
{
  if(!has_typeargs(args))
    return;

  const char* before = "[";

  for(ast_t* arg = ast_child(args); arg != NULL; arg = ast_sibling(arg))
  {
    printbuf(buf, "%s%s", before, ast_print_type(arg, strtab));
    before = ", ";
  }

  printbuf(buf, "]");
}

// Whether `test` holds for the match type or the pattern type of `the_case`,
// before reification.
static bool case_types_have(ast_t* the_case, bool (*test)(ast_t* type))
{
  ast_t* match_expr = ast_child(ast_parent(ast_parent(the_case)));
  return test(ast_type(match_expr)) || test(ast_type(the_case));
}

// The type whose method is generated, when it inherits that method from a
// generic trait or interface, or NULL. In its copy of the method, the type
// arguments replace the type parameters.
static ast_t* inherits_generic_method(compile_t* c)
{
  deferred_reification_t* reify = c->frame->reify;

  if(ast_id(reify->thistype) != TK_NOMINAL)
    return NULL;

  ast_t* entity = (ast_t*)ast_data(reify->thistype);

  if(!method_written_in_trait(entity, reify->ast))
    return NULL;

  ast_t* typeparams = ast_childidx((ast_t*)ast_data(reify->ast), 1);
  return (ast_id(typeparams) == TK_NONE) ? NULL : entity;
}

// Starts the error `msg` for a case, with the reified types.
static errorframe_t case_error(compile_t* c, ast_t* the_case,
  ast_t* match_type, ast_t* pattern_type, const char* msg)
{
  ast_t* pattern = ast_child(the_case);
  errorframe_t frame = NULL;
  ast_error_frame(&frame, pattern, "%s", msg);
  ast_error_frame(&frame, pattern, "match type: %s",
    ast_print_type(match_type, c->opt->strtab));
  ast_error_frame(&frame, pattern, "pattern type: %s",
    ast_print_type(pattern_type, c->opt->strtab));
  return frame;
}

// Adds to the error for a case the reified method that holds the case, such as
// "in Iter[Stringable box].maybe", and holds the error. The types in the error
// come from the method's type arguments or its receiver, which the source of
// the case doesn't show. The receiver is in the text only when the types of the
// case depend on it: otherwise it says nothing about them, and one receiver
// stands for all.
static void hold_case_error(compile_t* c, ast_t* the_case, ast_t* match_type,
  ast_t* pattern_type, errorframe_t* frame)
{
  deferred_reification_t* reify = c->frame->reify;
  ast_t* receiver = reify->thistype;
  strtable_t* strtab = c->opt->strtab;
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s.%s", ast_print_type_no_cap(receiver, strtab),
    ast_name(ast_childidx(reify->ast, 1)));
  print_typeargs(buf, reify->method_typeargs, strtab);
  const char* name = stringtab(strtab, buf->m);
  printbuf(buf, ", with a receiver of type %s",
    ast_print_type(receiver, strtab));
  const char* method = stringtab(strtab, buf->m);
  printbuf_free(buf);

  ast_error_frame(frame, reify->ast, "in %s",
    case_types_have(the_case, type_contains_thistype) ? method : name);

  bool generic = has_typeargs(reify->method_typeargs) ||
    ((ast_id(receiver) == TK_NOMINAL) &&
    has_typeargs(ast_childidx(receiver, 2)));

  // The program's own package is its first one.
  if(generic && (ast_nearest(the_case, TK_MODULE) !=
    ast_child(ast_nearest(the_case, TK_PROGRAM))))
  {
    ast_error_frame(frame, reify->ast, "the program uses %s with these type "
      "arguments, perhaps through another type", name);
  }

  ast_t* heir = inherits_generic_method(c);

  if(heir != NULL)
  {
    ast_error_frame(frame, heir, "this type inherits the method, and a type "
      "argument in a provides list can decide the match type or the pattern "
      "type");
  }

  codegen_hold_report(c, REPORT_CASE, match_type, pattern_type, method, frame);
}

// Reports that a case can't be generated: whether `pattern_type` can match a
// value of `match_type` rests on a check of `indet`'s pair of types that
// stopped before it decided. A case generated from that answer could fail to
// match a value it should match, and in an exhaustive match reach unreachable
// code.
static void report_undecided_case(compile_t* c, ast_t* the_case,
  ast_t* match_type, ast_t* pattern_type, match_indet_t* indet)
{
  ast_t* pattern = ast_child(the_case);
  errorframe_t frame = case_error(c, the_case, match_type, pattern_type,
    "the compiler can't decide whether this pattern can match a value that "
    "reaches it: a check of its types stopped before it decided");
  matchtype_note_indet(&frame, pattern, indet, c->opt);
  matchtype_note_stopped(&frame, pattern, STOPPED_CASE, indet->operand,
    indet->pattern, c->opt);
  hold_case_error(c, the_case, match_type, pattern_type, &frame);
}

// Reports a case that can't be generated and can't be left out. `reason` says
// why it can't be left out.
static void report_unsafe_case(compile_t* c, ast_t* the_case,
  ast_t* match_type, ast_t* pattern_type, const char* reason)
{
  ast_t* pattern = ast_child(the_case);
  errorframe_t frame = case_error(c, the_case, match_type, pattern_type,
    "this pattern is unsafe in this method for some type arguments or "
    "receivers: the match would need to differentiate by capability at run "
    "time");

  if(case_types_have(the_case, type_contains_thistype))
  {
    ast_error_frame(&frame, pattern, "the match type or the pattern type "
      "depends on the receiver, and the compiler generates a box method for "
      "each receiver capability, called or not");
  }

  const char* advice = "";

  if(case_types_have(the_case, type_has_typeparamref) ||
    (inherits_generic_method(c) != NULL))
    advice = ", or use other type arguments";

  ast_error_frame(&frame, pattern, "%s. To compile this, change the pattern%s",
    reason, advice);
  hold_case_error(c, the_case, match_type, pattern_type, &frame);
}

static matchtype_t matchtype_codegen_for(ast_t* operand, ast_t* pattern,
  bool consume_pattern, match_indet_t* indet, pass_opt_t* opt)
{
  return consume_pattern ?
    is_matchtype_codegen(operand, pattern, indet, opt) :
    is_matchtype_codegen_direct(operand, pattern, indet, opt);
}

static matchtype_t matchtype_some_value_for(ast_t* operand, ast_t* pattern,
  bool consume_pattern, match_indet_t* indet, pass_opt_t* opt)
{
  return consume_pattern ?
    is_matchtype_some_value(operand, pattern, indet, opt) :
    is_matchtype_some_value_direct(operand, pattern, indet, opt);
}

// Checks a case that the match check denies for the reified types. The
// expression pass accepts a case for a type parameter or a viewpoint that a
// type argument or a receiver can make unsafe. `left` holds the values that the
// earlier cases leave, of the match type and of the pattern.
//
// Returns true when the case is an error, and reports it. Otherwise the case is
// generated as never matching. That is right when the earlier cases take every
// value that the pattern can match, or when the pattern can't match or can't
// safely take any value that is left of the match type. Such a value goes to an
// else or to another case. If there is neither, report_lost_values reports the
// case later. Never matching is wrong when the pattern can safely take some
// value that is left, and when the check stops before it decides.
//
// TODO(#3956): remove this when the expression pass proves, where a generic
// method is defined, that its cases are safe for every type argument and
// receiver. See "`match` and `as` test runtime type descriptors, never
// capabilities" in design/PONY_LANGUAGE_DESIGN.md.
static bool check_denied_case(compile_t* c, ast_t* match_type,
  match_left_t* left, ast_t* the_case, ast_t* pattern_type,
  bool consume_pattern)
{
  ast_t* pattern = ast_child(the_case);
  ast_t* expr_type = deferred_reify_for_check(c->frame->reify,
    ast_type(pattern), c->opt);

  ast_t* left_type;
  ast_t* pattern_left = match_left_pattern_type(left, pattern, expr_type,
    pattern_type, &left_type, c->opt);
  ast_free_unattached(expr_type);
  bool taken = ast_child(pattern_left) == NULL;
  match_indet_t indet = {false, NULL, NULL};
  matchtype_t some = taken ? MATCHTYPE_REJECT :
    matchtype_some_value_for(left_type, pattern_left, consume_pattern, &indet,
      c->opt);
  ast_free_unattached(left_type);
  ast_free_unattached(pattern_left);
  bool error = true;

  if(indet.set)
    report_undecided_case(c, the_case, match_type, pattern_type, &indet);
  else if(some != MATCHTYPE_ACCEPT)
    error = false;
  else if(left->work == 0)
    report_unsafe_case(c, the_case, match_type, pattern_type,
      "the match has too many combinations of types to check which values may "
      "reach the pattern, so the compiler can't skip it");
  else
    report_unsafe_case(c, the_case, match_type, pattern_type,
      "the pattern is unsafe for some values of the match type, but it can "
      "safely take a value that may reach it, so the compiler can't generate "
      "it or skip it");

  match_indet_clear(&indet);
  return error;
}

// Reports each case of a match without an else that is left out, although only
// that case takes some value. The expression pass counts the case of a primitive
// as taking each value of that primitive, but a type argument can make eq's
// parameter a type that the primitive can't safely have. `left` holds the values
// that the generated cases leave.
static void report_lost_values(compile_t* c, ast_t* cases, ast_t* match_type,
  match_left_t* left)
{
  deferred_reification_t* reify = c->frame->reify;

  for(ast_t* the_case = ast_child(cases); the_case != NULL;
    the_case = ast_sibling(the_case))
  {
    ast_t* pattern = ast_child(the_case);
    ast_t* pattern_type = deferred_reify_for_check(reify, ast_type(the_case),
      c->opt);
    match_indet_t indet = {false, NULL, NULL};
    matchtype_t r = is_matchtype_codegen(match_type, pattern_type, &indet,
      c->opt);

    if(r == MATCHTYPE_DENY_CAP)
    {
      ast_t* expr_type = deferred_reify_for_check(reify, ast_type(pattern),
        c->opt);
      ast_t* left_type;
      ast_t* pattern_left = match_left_pattern_type(left, pattern, expr_type,
        pattern_type, &left_type, c->opt);

      if((ast_child(pattern_left) != NULL) &&
        (is_matchtype_some_value(left_type, pattern_left, &indet, c->opt) !=
          MATCHTYPE_REJECT))
      {
        report_unsafe_case(c, the_case, match_type, pattern_type,
          (left->work == 0) ?
          "the match has no else, and too many combinations of types to check "
          "that the other cases take every value that this pattern matches, so "
          "the compiler can't skip it" :
          "the match has no else, and no other case takes some value that this "
          "pattern matches, so the compiler can't skip it");
      }

      ast_free_unattached(expr_type);
      ast_free_unattached(left_type);
      ast_free_unattached(pattern_left);
    }

    match_indet_clear(&indet);
    ast_free_unattached(pattern_type);
  }
}

static bool prefix_type_accepts(compile_t* c, match_prefix_t* prefix)
{
  if(ast_id(prefix->root_prefix) == TK_DONTCARETYPE)
    return true;

  match_indet_t indet = {false, NULL, NULL};
  bool accepts = matchtype_codegen_for(prefix->root_type, prefix->root_prefix,
    prefix->consume_pattern, &indet, c->opt) == MATCHTYPE_ACCEPT;

  if(indet.set)
  {
    report_undecided_case(c, prefix->the_case, prefix->root_type,
      prefix->case_type, &indet);
    accepts = false;
  }

  match_indet_clear(&indet);
  return accepts;
}

static bool prefix_check_tuple(compile_t* c, match_prefix_t* prefix,
  ast_t** slotp, ast_t* pattern, size_t size)
{
  if(prefix == NULL)
    return true;

  prefix_set_tuple_slot(slotp, pattern, size);
  return prefix_type_accepts(c, prefix);
}

static bool prefix_check_leaf(compile_t* c, match_prefix_t* prefix,
  ast_t** slotp, ast_t* leaf_type)
{
  if(prefix == NULL)
    return true;

  ast_replace(slotp, ast_dup(leaf_type));
  return prefix_type_accepts(c, prefix);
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

// Tests element `index` of a tuple with `size` elements and the descriptor
// `desc`, if the pattern has a bare type there or the element can be a bare
// value. A bare value has no descriptor, so the tuple's descriptor shows its
// type. `type` is the type that the element has to have, or NULL if the pattern
// has a tuple there.
//
// Returns true for a bare type, because the element needs no other test. For
// another type, the code after this runs only if the element isn't bare, so it
// can read the element as an object.
static bool check_bare_element(compile_t* c, LLVMValueRef desc, size_t size,
  size_t index, ast_t* type, LLVMBasicBlockRef next_block,
  match_weight_t weight)
{
  bool bare = (type != NULL) && is_directly_bare(type, c->opt);

  // Each value that gets here matches, or no value has a bare type here.
  if((next_block == NULL) || (!bare && !c->match_bare))
    return bare;

  LLVMValueRef test = bare ?
    gendesc_tuple_field_has_bare_type(c, desc, size, index, type) :
    gendesc_tuple_field_is_bare(c, desc, size, index);

  // No reachable tuple has a bare value there.
  if(test == NULL)
    return false;

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  LLVMValueRef br = LLVMBuildCondBr(c->builder, test,
    bare ? continue_block : next_block, bare ? next_block : continue_block);

  if(bare)
    make_branchweights(c, br, weight);

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return bare;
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
    if(check_bare_element(c, desc, size, i, pattern_child, next_block, weight))
    {
      pattern_child = ast_sibling(pattern_child);
      continue;
    }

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

static bool is_abstract_reach_type(reach_type_t* t)
{
  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
      return true;

    default:
      return false;
  }
}

// False only if no value of the type `from` can be a value of the type `to`.
static bool may_have_type(reach_type_t* from, reach_type_t* to)
{
  if((from == to) || is_abstract_reach_type(from) || is_abstract_reach_type(to))
    return true;

  if((from->underlying != TK_TUPLETYPE) || (to->underlying != TK_TUPLETYPE))
    return (ast_id(from->ast) == TK_NOMINAL) &&
      (ast_id(to->ast) == TK_NOMINAL) &&
      (ast_data(from->ast) == ast_data(to->ast));

  if(from->field_count != to->field_count)
    return false;

  for(uint32_t i = 0; i < from->field_count; i++)
  {
    if(!may_have_type(from->fields[i].type, to->fields[i].type))
      return false;
  }

  return true;
}

// The tuples in the union `type` that a boxed tuple can match with its
// elements, although the type of the box isn't a subtype of the union. They are
// the members of a new union, as they're stored. NULL if there are none.
static ast_t* tuples_matched_by_elements(compile_t* c, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if((t == NULL) || (t->underlying != TK_UNIONTYPE))
    return NULL;

  ast_t* members = type_union_members(type);
  ast_t* tuples = ast_from(type, TK_UNIONTYPE);
  ast_t* m;

  while((m = ast_pop(members)) != NULL)
  {
    bool matched = false;

    if(ast_id(m) == TK_TUPLETYPE)
    {
      type_use_storage(&m, c->opt);
      reach_type_t* member = reach_type(c->reach, m, c->opt);
      reach_type_t* other;
      size_t i = HASHMAP_BEGIN;

      while((member != NULL) && !matched &&
        ((other = reach_types_next(&c->reach->types, &i)) != NULL))
      {
        size_t j = HASHMAP_UNKNOWN;
        matched = (other->underlying == TK_TUPLETYPE) &&
          may_have_type(other, member) &&
          (reach_type_cache_get(&t->subtypes, other, &j) == NULL);
      }
    }

    if(matched)
      ast_append(tuples, m);
    else
      ast_free_unattached(m);
  }

  ast_free_unattached(members);

  if(ast_child(tuples) != NULL)
    return tuples;

  ast_free_unattached(tuples);
  return NULL;
}

static bool may_match_by_elements(compile_t* c, ast_t* type)
{
  ast_t* tuples = tuples_matched_by_elements(c, type);
  bool any = tuples != NULL;
  ast_free_unattached(tuples);
  return any;
}

static bool check_union_or_isect(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern_type, LLVMBasicBlockRef next_block,
  match_weight_t weight)
{
  LLVMValueRef test = gendesc_istrait(c, desc, pattern_type);

  if(test == GEN_NOVALUE)
    return false;

  LLVMBasicBlockRef continue_block = codegen_block(c, "pattern_continue");
  ast_t* tuples = NULL;

  if(next_block == NULL)
    next_block = continue_block;
  else
    tuples = tuples_matched_by_elements(c, pattern_type);

  LLVMBasicBlockRef other_block = (tuples == NULL) ? next_block :
    codegen_block(c, "pattern_member");
  LLVMValueRef br = LLVMBuildCondBr(c->builder, test, continue_block,
    other_block);

  make_branchweights(c, br, weight);
  bool ok = true;

  if(tuples != NULL)
  {
    for(ast_t* m = ast_child(tuples); ok && (m != NULL); m = ast_sibling(m))
    {
      LLVMPositionBuilderAtEnd(c->builder, other_block);
      other_block = (ast_sibling(m) == NULL) ? next_block :
        codegen_block(c, "pattern_member");
      ok = check_tuple(c, ptr, desc, m, other_block, weight);

      if(ok)
        LLVMBuildBr(c->builder, continue_block);
    }

    ast_free_unattached(tuples);
  }

  LLVMPositionBuilderAtEnd(c->builder, continue_block);
  return ok;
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
      return check_union_or_isect(c, ptr, desc, pattern_type, next_block,
        weight);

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

// Matches the bare value at `ptr`, an element of a tuple, that has the type
// `type`.
static match_result_t match_bare_element(compile_t* c, LLVMValueRef ptr,
  ast_t* pattern, ast_t* type, LLVMBasicBlockRef next_block)
{
  if(ast_id(pattern) == TK_MATCH_DONTCARE)
    return MATCH_OK;

  LLVMValueRef value = LLVMBuildLoad2(c->builder, c->ptr, ptr, "");

  if(ast_id(pattern) == TK_MATCH_CAPTURE)
    return (gen_assign_value(c, pattern, value, type) != NULL) ?
      MATCH_OK : MATCH_ERR;

  return check_value(c, pattern, type, type, value, next_block);
}

static match_result_t dynamic_tuple_element(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  LLVMBasicBlockRef next_block, size_t size, int elem)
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
      leaf_type = deferred_reify_for_check(c->frame->reify, ast_type(pattern),
        c->opt);

      if(!prefix_check_leaf(c, prefix, slotp, leaf_type))
      {
        ast_free_unattached(leaf_type);
        return match_never(c, next_block);
      }

      type_use_storage(&leaf_type, c->opt);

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
      leaf_type = reach_pattern_eq_type(c->frame->reify, pattern, c->opt);

      if(!prefix_check_leaf(c, prefix, slotp, leaf_type))
      {
        ast_free_unattached(leaf_type);
        return match_never(c, next_block);
      }

      type_use_storage(&leaf_type, c->opt);
      break;
  }

  bool bare = check_bare_element(c, desc, size, elem, leaf_type, next_block,
    case_weight(c, pattern));

  // Get the field offset and field descriptor from the tuple descriptor.
  LLVMValueRef field_info = gendesc_fieldinfo(c, desc, elem);
  LLVMValueRef field_ptr = gendesc_fieldptr(c, ptr, field_info);

  if(bare)
  {
    match_result_t res = match_bare_element(c, field_ptr, pattern, leaf_type,
      next_block);
    ast_free_unattached(leaf_type);
    return res;
  }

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
      prefix, (prefix != NULL) ? &elem_slot : NULL, next_block, size, i);

    if(res != MATCH_OK)
      return res;

    pattern_child = ast_sibling(pattern_child);
  }

  return MATCH_OK;
}

static LLVMValueRef load_tuple_field_value(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern_type);

static LLVMValueRef load_union_value(compile_t* c, LLVMValueRef object,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type);

static LLVMValueRef load_pointer_value(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern_type);

// Returns the value to pass to gen_assign_cast with type, which object matches:
// the loaded tuple if type is a tuple, and otherwise object, or a box that
// load_union_value copied it to. ptr points to the object's fields.
static LLVMValueRef load_object_value(compile_t* c, LLVMValueRef object,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if((t != NULL) && (t->underlying == TK_TUPLETYPE))
    return load_tuple_field_value(c, ptr, desc, type);

  return load_union_value(c, object, ptr, desc, type);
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

    if(t->fields[i].type->bare_method != NULL)
    {
      LLVMValueRef bare = LLVMBuildLoad2(c->builder, elem_type, field_ptr, "");
      result = LLVMBuildInsertValue(c->builder, result, bare, i, "");
      continue;
    }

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
    } else if(may_match_by_elements(c, type)) {
      LLVMValueRef object_desc = gentagged_fetch_desc_or_heap_all(c, value,
        "field");
      value = load_union_value(c, value,
        safe_ptr_to_fields(c, value, object_desc), object_desc, type);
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

  return load_union_value(c, NULL, ptr, desc, pattern_type);
}

// Returns the value to use as `type`, which it matches and which isn't a tuple.
// If `object` is NULL, the value is at `ptr`. If not, `object` is the value and
// `ptr` points to its fields.
//
// A tuple can match a tuple in `type` element by element, and have another type
// than each member of `type`. It's copied to a box with the type of the tuple
// that it matches. The value of a union has to have the run-time type of one of
// the union's reachable subtypes, because gen_assign_cast and genident.c switch
// on them.
static LLVMValueRef load_union_value(compile_t* c, LLVMValueRef object,
  LLVMValueRef ptr, LLVMValueRef desc, ast_t* type)
{
  ast_t* tuples = tuples_matched_by_elements(c, type);

  if(tuples == NULL)
    return (object != NULL) ? object : load_pointer_value(c, ptr, desc, type);

  LLVMBasicBlockRef same_block = codegen_block(c, "member_same");
  LLVMBasicBlockRef next_block = codegen_block(c, "member_other");
  LLVMBasicBlockRef merge_block = codegen_block(c, "member_merge");
  LLVMBuildCondBr(c->builder, gendesc_istrait(c, desc, type), same_block,
    next_block);

  LLVMPositionBuilderAtEnd(c->builder, merge_block);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->ptr, "");

  LLVMPositionBuilderAtEnd(c->builder, same_block);
  LLVMValueRef value = (object != NULL) ? object :
    load_pointer_value(c, ptr, desc, type);
  LLVMBasicBlockRef from = LLVMGetInsertBlock(c->builder);
  LLVMAddIncoming(phi, &value, &from, 1);
  LLVMBuildBr(c->builder, merge_block);

  for(ast_t* m = ast_child(tuples); m != NULL; m = ast_sibling(m))
  {
    LLVMPositionBuilderAtEnd(c->builder, next_block);

    // check_type has found that one matches, so the last one needs no test.
    if(ast_sibling(m) != NULL)
    {
      next_block = codegen_block(c, "member_other");
      check_tuple(c, ptr, desc, m, next_block, WEIGHT_NONE);
    }

    value = gen_box(c, m, load_tuple_field_value(c, ptr, desc, m));
    pony_assert(value != NULL);
    from = LLVMGetInsertBlock(c->builder);
    LLVMAddIncoming(phi, &value, &from, 1);
    LLVMBuildBr(c->builder, merge_block);
  }

  ast_free_unattached(tuples);
  LLVMPositionBuilderAtEnd(c->builder, merge_block);
  return phi;
}

// The value of a type that isn't a tuple, from `ptr` in a tuple's fields.
static LLVMValueRef load_pointer_value(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef desc, ast_t* pattern_type)
{
  reach_type_t* t = reach_type(c->reach, pattern_type, c->opt);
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
  match_indet_t* undecided, LLVMBasicBlockRef next_block)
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
      prefix, (prefix != NULL) ? &elem_slot : NULL, undecided, next_block);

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
  match_indet_t* undecided, LLVMBasicBlockRef next_block)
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
        slotp, undecided, next_block);
      break;

    default:
      res = match_never(c, next_block);
      break;
  }

  ast_free_unattached(unfolded);
  return res;
}

// Whether a value of `type` is always a value of `pattern_type`. A bare value,
// or one that's neither an object nor a tuple, can't be tested at run time, so
// if the check has no answer for one, this sets *stopped. It keeps the first
// such pair in `undecided`.
static bool is_static_subtype(compile_t* c, LLVMValueRef value, ast_t* type,
  ast_t* pattern_type, match_indet_t* undecided, bool* stopped)
{
  bool is_sub = is_subtype_ignore_cap_noting_guard(type, pattern_type, stopped,
    c->opt);
  LLVMTypeKind kind = LLVMGetTypeKind(LLVMTypeOf(value));
  *stopped = *stopped && !is_sub && (is_directly_bare(type, c->opt) ||
    ((kind != LLVMPointerTypeKind) && (kind != LLVMStructTypeKind)));

  if(*stopped && !undecided->set)
  {
    undecided->set = true;
    undecided->operand = ast_dup(type);
    undecided->pattern = ast_dup(pattern_type);
  }

  return is_sub;
}

// Whether `value`, of the type `t`, can match `pattern_type`, a type that `t`
// isn't a subtype of. A struct or a bare value has no descriptor to read. A
// value that's stored in place has the type `t`, but a tuple can still match
// another tuple, or one in a union, element by element.
static bool can_match_dynamically(compile_t* c, LLVMValueRef value,
  reach_type_t* t, ast_t* pattern_type)
{
  if(t == NULL)
    return true;

  if((t->underlying == TK_STRUCT) || (t->bare_method != NULL))
    return false;

  if(LLVMTypeOf(value) == c->ptr)
    return true;

  if(t->underlying != TK_TUPLETYPE)
    return false;

  reach_type_t* p = reach_type(c->reach, pattern_type, c->opt);

  if((p != NULL) && (p->underlying == TK_TUPLETYPE))
    return true;

  ast_t* tuples = tuples_matched_by_elements(c, pattern_type);
  ast_free_unattached(tuples);
  return tuples != NULL;
}

static match_result_t static_value(compile_t* c, LLVMValueRef value,
  ast_t* type, ast_t* pattern, match_prefix_t* prefix, ast_t** slotp,
  match_indet_t* undecided, LLVMBasicBlockRef next_block)
{
  // Get the type of the right-hand side of the eq() function that the pattern
  // was checked with.
  ast_t* param_type = reach_pattern_eq_type(c->frame->reify, pattern,
    c->opt);

  if(!prefix_check_leaf(c, prefix, slotp, param_type))
  {
    ast_free_unattached(param_type);
    return match_never(c, next_block);
  }

  type_use_storage(&param_type, c->opt);

  bool stopped = false;

  if(!is_static_subtype(c, value, type, param_type, undecided, &stopped))
  {
    if(stopped)
    {
      ast_free_unattached(param_type);
      return MATCH_OK;
    }

    reach_type_t* t = reach_type(c->reach, type, c->opt);

    if(!can_match_dynamically(c, value, t, param_type))
    {
      ast_free_unattached(param_type);
      return match_never(c, next_block);
    }

    // Switch to dynamic value checking. See static_capture for the box.
    value = gen_box(c, type, value);
    pony_assert(value != NULL);
    LLVMValueRef desc;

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
  match_indet_t* undecided, LLVMBasicBlockRef next_block)
{
  // The pattern is a capture. Make sure we are the right type, then assign.
  ast_t* pattern_type = deferred_reify_for_check(c->frame->reify,
    ast_type(pattern), c->opt);

  if(!prefix_check_leaf(c, prefix, slotp, pattern_type))
  {
    ast_free_unattached(pattern_type);
    return match_never(c, next_block);
  }

  type_use_storage(&pattern_type, c->opt);

  bool stopped = false;
  bool is_sub = is_static_subtype(c, value, type, pattern_type, undecided,
    &stopped);

  if(stopped)
  {
    ast_free_unattached(pattern_type);
    return MATCH_OK;
  }

  reach_type_t* t = is_sub ? NULL : reach_type(c->reach, type, c->opt);

  if(!is_sub && !can_match_dynamically(c, value, t, pattern_type))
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
    // Switch to dynamic capture. A tuple can match with its elements, and have
    // another layout than the pattern's type. Reading it from a box converts
    // it.
    value = gen_box(c, type, value);
    pony_assert(value != NULL);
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
  match_indet_t* undecided, LLVMBasicBlockRef next_block)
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
        undecided, next_block);

    case TK_TUPLE:
      // Destructure the match expression (or element thereof).
      return static_tuple(c, value, type, pattern, prefix, slotp, undecided,
        next_block);

    default:
      // Test the match expression (or element thereof).
      return static_value(c, value, type, pattern, prefix, slotp, undecided,
        next_block);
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

  if(body_value == NULL)
    return false;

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

// Adds to `parts` a copy of each member of `type` that isn't a union, or with
// `size` > 0, a copy of element `index` of each member that's a tuple with
// `size` elements. The capability that a viewpoint gives a member is left out.
static void add_parts(ast_t* parts, ast_t* type, size_t size, size_t index)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
        add_parts(parts, m, size, index);
      break;

    case TK_ARROW:
      add_parts(parts, ast_childidx(type, 1), size, index);
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);
      add_parts(parts, unfolded, size, index);
      ast_free_unattached(unfolded);
      break;
    }

    default:
      if(size == 0)
        ast_append(parts, ast_dup(type));
      else if((ast_id(type) == TK_TUPLETYPE) && (ast_childcount(type) == size))
        ast_append(parts, ast_dup(ast_childidx(type, index)));
      break;
  }
}

// A case that check_bare_elements looks at, with its reified types.
typedef struct bare_case_t
{
  ast_t* the_case;
  ast_t* match_type;
  ast_t* pattern_type;
} bare_case_t;

// Reports that a case can't be generated: a value of the match type can have
// the bare type `boxed`, and its descriptor doesn't show whether it has the
// type `other` instead. `stopped` is true if the check of the two types stopped
// without an answer. A case can have more than one such pair.
// codegen_hold_report keeps the same one on each host.
static void report_unclear_bare(compile_t* c, const bare_case_t* bc,
  ast_t* boxed, ast_t* other, bool stopped)
{
  // A reachable type doesn't have the capability that the type was written
  // with, and a bare type is always a val.
  boxed = ast_dup(boxed);
  type_replace_cap(boxed, TK_VAL);

  if(stopped)
  {
    match_indet_t indet = {true, boxed, other};
    report_undecided_case(c, bc->the_case, bc->match_type, bc->pattern_type,
      &indet);
  } else {
    ast_t* pattern = ast_child(bc->the_case);
    errorframe_t frame = case_error(c, bc->the_case, bc->match_type,
      bc->pattern_type, "this pattern has a bare lambda type that looks the "
      "same as another one when the program runs");
    ast_error_frame(&frame, pattern, "a value can have this type: %s",
      ast_print_type(boxed, c->opt->strtab));
    ast_error_frame(&frame, pattern, "it looks the same as this type: %s",
      ast_print_type(other, c->opt->strtab));
    ast_error_frame(&frame, pattern, "a '^' in the signature of a bare lambda "
      "makes no difference when the program runs, unless it's in a type "
      "argument. The same is true for an iftype guard that depends on such a "
      "'^'. To compile this, change the types so that the pattern and the "
      "value that is matched use only one of these two types");
    hold_case_error(c, bc->the_case, bc->match_type, bc->pattern_type, &frame);
  }

  ast_free_unattached(boxed);
}

// Checks element `index` of the tuples with `size` elements in the match type,
// where the pattern has the bare type `pattern`. The types of the element in
// the match type are the children of `operands`.
//
// The descriptor of a tuple shows the bare type that the tuple was boxed with.
// That isn't always the type of the value: a union of tuples whose bare types
// differ only in a ^ that isn't in a type argument is stored as one of them.
// The garbage collector doesn't tell such types apart either, so it can trace
// the other elements with the capabilities of another member of the match type.
// The type checker does tell them apart, so it doesn't compare those
// capabilities with the pattern's.
//
// TODO(#8086): when the names of reachable types have each ^, a descriptor
// shows the type of the value. Then only the error for a pair without an answer
// is still needed here, until ponyc can compare all types.
static bool check_bare_types(compile_t* c, const bare_case_t* bc,
  ast_t* operands, size_t size, size_t index, ast_t* pattern)
{
  bool ok = true;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&c->reach->types, &i)) != NULL)
  {
    if((t->underlying != TK_TUPLETYPE) || (t->field_count != size) ||
      (t->fields[index].type->bare_method == NULL))
      continue;

    ast_t* boxed = t->fields[index].type->ast;
    bool stopped;
    bool fits = is_subtype_ignore_cap_noting_guard(boxed, pattern, &stopped,
      c->opt);

    if(!fits && !stopped &&
      !gentrace_bare_element_may_be(c, t, index, pattern, &stopped))
      continue;

    bool reaches = false;

    for(ast_t* o = ast_child(operands); !reaches && (o != NULL);
      o = ast_sibling(o))
    {
      bool o_stopped = false;
      reaches = is_directly_bare(o, c->opt) &&
        (is_subtype_ignore_cap_noting_guard(boxed, o, &o_stopped, c->opt) ||
        o_stopped);
    }

    if(!reaches)
      continue;

    if(!fits)
    {
      report_unclear_bare(c, bc, boxed, pattern, stopped);
      ok = false;
      continue;
    }

    for(ast_t* o = ast_child(operands); o != NULL; o = ast_sibling(o))
    {
      if(is_directly_bare(o, c->opt) &&
        gentrace_bare_element_may_be(c, t, index, o, &stopped) &&
        (could_overlap(o, pattern, c->opt) == OVERLAP_NO))
      {
        report_unclear_bare(c, bc, boxed, o, stopped);
        ok = false;
      }
    }
  }

  return ok;
}

// Whether a descriptor shows if a value of `operand` has each bare type in the
// tuples of `pattern`. If not, this reports errors.
static bool check_bare_elements(compile_t* c, const bare_case_t* bc,
  ast_t* operand, ast_t* pattern)
{
  ast_t* tuples = ast_from(pattern, TK_UNIONTYPE);
  add_parts(tuples, pattern, 0, 0);
  bool ok = true;

  for(ast_t* p = ast_child(tuples); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) != TK_TUPLETYPE)
      continue;

    size_t size = ast_childcount(p);
    size_t index = 0;

    for(ast_t* e = ast_child(p); e != NULL; e = ast_sibling(e))
    {
      if(is_bare(e, c->opt))
      {
        ast_t* operands = ast_from(operand, TK_UNIONTYPE);
        add_parts(operands, operand, size, index);
        ok = (is_directly_bare(e, c->opt) ?
          check_bare_types(c, bc, operands, size, index, e) :
          check_bare_elements(c, bc, operands, e)) && ok;
        ast_free_unattached(operands);
      }

      index++;
    }
  }

  ast_free_unattached(tuples);
  return ok;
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

  // Whether a case can match depends on capabilities, so it's decided with the
  // type that the type checker used. match_type says how the value is stored.
  ast_t* checked_type = deferred_reify_for_check(reify, ast_type(match_expr),
    c->opt);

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
      ast_free_unattached(checked_type);
      checked_type = narrow;
    }
  } else {
    match_value = gen_expr(c, match_expr);
  }

  ast_t* match_type = ast_dup(checked_type);
  type_use_storage(&match_type, c->opt);

  if((match_value == NULL) || (match_value == GEN_NOVALUE))
  {
    ast_free_unattached(match_type);
    ast_free_unattached(checked_type);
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

  bool match_bare = is_bare(checked_type, c->opt);
  match_left_t left;
  match_left_init(&left, checked_type);

  // Whether a case is left out because it would be unsafe, and whether a case
  // is an error.
  bool left_out = false;
  bool has_error = false;
  bool consume_pattern = !ast_has_annotation(ast,
    SYNTHETIC_AS_MATCH_ANNOTATION, c->opt->strtab);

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
    ast_t* full_pattern_type = deferred_reify_for_check(reify,
      ast_type(the_case), c->opt);
    match_indet_t indet = {false, NULL, NULL};
    matchtype_t full_match = matchtype_codegen_for(checked_type,
      full_pattern_type, consume_pattern, &indet, c->opt);
    bool failed = false;

    if(indet.set)
    {
      report_undecided_case(c, the_case, checked_type, full_pattern_type,
        &indet);
      failed = true;
    } else if((full_match != MATCHTYPE_ACCEPT) &&
      (full_match != MATCHTYPE_REJECT)) {
      failed = check_denied_case(c, checked_type, &left, the_case,
        full_pattern_type, consume_pattern);
      left_out = true;
    }

    if(!failed && (full_match != MATCHTYPE_REJECT))
    {
      bare_case_t bc = {the_case, checked_type, full_pattern_type};
      failed = !check_bare_elements(c, &bc, checked_type, full_pattern_type);
    }

    match_indet_clear(&indet);
    has_error = has_error || failed;

    match_prefix_t prefix;
    match_prefix_t* prefixp = NULL;
    ast_t** slotp = NULL;

    if(full_match != MATCHTYPE_ACCEPT)
    {
      prefix.root_type = checked_type;
      prefix.root_prefix = ast_from(pattern, TK_DONTCARETYPE);
      prefix.the_case = the_case;
      prefix.case_type = full_pattern_type;
      prefix.consume_pattern = consume_pattern;
      prefixp = &prefix;
      slotp = &prefix.root_prefix;
    }

    // Check the pattern incrementally left to right. A case with the error
    // above is generated as never matching, so that code generation can go
    // on to report other errors before it stops.
    // An eq in the pattern can have a match in its arguments.
    bool outer_bare = c->match_bare;
    c->match_bare = match_bare;
    match_result_t res = failed ? match_never(c, next_block) :
      static_match(c, match_value, match_type, pattern, prefixp, slotp,
        &indet, next_block);
    c->match_bare = outer_bare;

    // Another part of the pattern can still rule out a match, so an undecided
    // part is an error only if none does.
    if((res == MATCH_OK) && indet.set)
    {
      report_undecided_case(c, the_case, checked_type, full_pattern_type,
        &indet);
      has_error = true;
      res = match_never(c, next_block);
    }

    match_indet_clear(&indet);

    if(prefixp != NULL)
      ast_free_unattached(prefix.root_prefix);

    ast_free_unattached(full_pattern_type);

    if((full_match == MATCHTYPE_ACCEPT) && (res == MATCH_OK))
    {
      ast_t* expr_type = deferred_reify_for_check(reify, ast_type(pattern),
        c->opt);
      match_left_take(&left, the_case, expr_type, c->opt);
      ast_free_unattached(expr_type);
    }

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
      match_left_free(&left);
      ast_free_unattached(match_type);
      ast_free_unattached(checked_type);
      return NULL;
    }

    the_case = next_case;
    pattern_block = next_block;
  }

  if((else_block == NULL) && left_out && !has_error)
  {
    pony_assert(consume_pattern);
    report_lost_values(c, cases, checked_type, &left);
  }

#ifndef PONY_NDEBUG
  // Without an else, a value that no case takes would reach unreachable code.
  // The expression pass found cases that take every value.
  if((else_block == NULL) && !codegen_has_errors(c))
  {
    ast_t* left_type = match_left_type(&left, c->opt);
    pony_assert((left.work == 0) || (ast_child(left_type) == NULL));
    ast_free_unattached(left_type);
  }
#endif

  match_left_free(&left);
  ast_free_unattached(match_type);
  ast_free_unattached(checked_type);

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
