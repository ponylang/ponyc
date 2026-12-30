#ifndef CODEGEN_GENTRACE_H
#define CODEGEN_GENTRACE_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

// Part of the name of each holder trace function.
#define GENTRACE_HOLDER_NAME "HolderTrace."

// The maximum number of distinct cases in a TupleWalkFields function's switch
// on the tuple type id. Other tuple types take the loop over the field list.
#define GENTRACE_TUPLE_WALK_CASES 64

/** Whether a value held through `holder` needs a trace. The holder is the
 * static type through which code holds the value, such as the type of a
 * parameter, field, tuple element, `Array` element or stack root.
 */
bool gentrace_needed(compile_t* c, ast_t* holder);

/** Whether a message with these parameters needs a trace. Use it on both
 * sides of a message, so they agree on whether the message is traced.
 */
bool gentrace_params_needed(compile_t* c, reach_param_t* params,
  size_t count);

void gentrace_prototype(compile_t* c, reach_type_t* t);

void gentrace_known(compile_t* c, LLVMValueRef ctx, LLVMValueRef object,
  reach_type_t* t, int mutability);

/** Hashes `holder` so any two holder types gentrace_type_same accepts get the
 * same hash.
 */
size_t gentrace_type_hash(compile_t* c, ast_t* holder);

/** Whether `a` and `b` are the same holder type, so gentrace traces them the
 * same way. Types that differ only in how they were written, such as with and
 * without a package name, count as the same. Outside the fallback
 * (gentrace.c, takes_fallback), so do types whose union or intersection
 * members are in another order, if trace_type gives the same result for both
 * types (and for each element of a plain tuple).
 */
bool gentrace_type_same(compile_t* c, ast_t* a, ast_t* b);

/** Whether each pair of the two methods' parameter types satisfies
 * gentrace_type_same, which makes their parameters trace the same way.
 */
bool gentrace_params_agree(compile_t* c, reach_method_t* a, reach_method_t* b);

/** Traces `value`, held through `holder`. `value` has the holder's
 * representation. Call gentrace_holder_bodies after the last call.
 */
void gentrace(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* holder);

/** Traces an argument at a send, as gentrace does. Where the argument can be a
 * boxed tuple held through a holder traced as an unknown val or mutable, such
 * as Any val, the trace is one call, so the send stays in one basic block and
 * the optimiser can merge consecutive sends.
 */
void gentrace_send(compile_t* c, LLVMValueRef ctx, LLVMValueRef value,
  ast_t* holder);

/** Whether a trace takes element `index` of a tuple with the descriptor of
 * `tuple` for one with the bare type `type`. That can be true for two types
 * that aren't subtypes of each other: they can differ in a ^ in their
 * signatures. If the check stops before it decides, this returns true and sets
 * *stopped to true. Otherwise it sets *stopped to false.
 */
bool gentrace_bare_element_may_be(compile_t* c, reach_type_t* tuple,
  size_t index, ast_t* type, bool* stopped);

/** Emits the bodies of the generated trace functions: the holder trace
 * functions, the functions that trace a value with one mode, the walks over a
 * tuple's elements, and the tests of whether a tuple matches a tuple type.
 * Also holds a compile error for each traced type in which an undecided check
 * of two bare types changes how an object is traced (see codegen_hold_report).
 * Runs once, after the last call to gentrace or gentrace_send.
 */
void gentrace_holder_bodies(compile_t* c);

PONY_EXTERN_C_END

#endif
