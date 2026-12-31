#include <platform.h>

#include "../../common/compiler_stack.h"
#include "../../common/threads.h"

void use_compiler_stack_size()
{
  ponyint_thread_set_stack_size(PONY_COMPILER_STACK_SIZE);
}
