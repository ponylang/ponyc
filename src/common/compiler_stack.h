#ifndef COMPILER_STACK_H
#define COMPILER_STACK_H

#include <platform.h>

PONY_EXTERN_C_BEGIN

/** Gives the threads that the Pony runtime starts after this call a stack of
 * PONY_COMPILER_STACK_SIZE bytes, the size that ponyc requests for the
 * compiler.
 *
 * The compiler's functions recurse for each type in a chain of types and for
 * each level of a nested expression. Without this call, a tool that runs the
 * compiler on a scheduler thread can overflow that thread's stack on source
 * code that ponyc compiles. Call this from Main's runtime_override_defaults,
 * which runs before the runtime starts its threads.
 *
 * A larger finite soft stack limit replaces this size (see
 * ponyint_thread_set_stack_size). Except on Windows, the stacks are smaller if
 * they would leave too little memory for the program (see
 * ponyint_thread_fit_stack_size).
 */
void use_compiler_stack_size();

PONY_EXTERN_C_END

#endif
