#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/codegen.h>

#include <llvm-c/Core.h>

#include <string.h>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

// A match on a call whose reached method returns a narrower machine word than
// the call's type checks the narrow value: the word is boxed only when a
// pattern captures the call's union type.
class CodegenMatchNarrowTest : public PassTest
{
protected:
  // The number of calls to the runtime's allocation functions in the
  // function named `name`, or (size_t)-1 if there is no such function.
  size_t allocations(const char* name)
  {
    LLVMValueRef fun = LLVMGetNamedFunction(compile->module, name);
    size_t count = 0;

    if(fun == NULL)
      return (size_t)-1;

    for(LLVMBasicBlockRef b = LLVMGetFirstBasicBlock(fun); b != NULL;
      b = LLVMGetNextBasicBlock(b))
    {
      for(LLVMValueRef i = LLVMGetFirstInstruction(b); i != NULL;
        i = LLVMGetNextInstruction(i))
      {
        if(LLVMGetInstructionOpcode(i) != LLVMCall)
          continue;

        LLVMValueRef callee = LLVMGetCalledValue(i);
        size_t len = 0;
        const char* callee_name = LLVMGetValueName2(callee, &len);

        if(strncmp(callee_name, "pony_alloc", 10) == 0)
          count++;
      }
    }

    return count;
  }
};

TEST_F(CodegenMatchNarrowTest, NarrowedMachineWordMatchedWithoutBox)
{
  const char* src =
    "trait T\n"
    "  fun v(): (U64 | None)\n"
    "  fun w(): U64 => match v() | let x: U64 => x else 0 end\n"

    "class C is T\n"
    "  var n: U64 = 1\n"
    "  fun v(): U64 => n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.w()";

  TEST_COMPILE(src);

  ASSERT_EQ(allocations("C_box_w_W"), (size_t)0);
}

TEST_F(CodegenMatchNarrowTest, CaptureOfUnionTypeStillBoxes)
{
  const char* src =
    "trait T\n"
    "  fun v(): (U64 | None)\n"
    "  fun w(): U64 =>\n"
    "    match v() | let x: (U64 | None) => try x as U64 else 0 end end\n"

    "class C is T\n"
    "  var n: U64 = 1\n"
    "  fun v(): U64 => n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.w()";

  TEST_COMPILE(src);

  ASSERT_EQ(allocations("C_box_w_W"), (size_t)1);
}
