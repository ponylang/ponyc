#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

class WithTest : public PassTest
{};

TEST_F(WithTest, NoEarlyReturnFromWith)
{
  // From issue #4464
  const char* src =
    "class Disposable\n"
    "  new create() => None\n"
    "  fun ref set_exit(x: U32) => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with d = Disposable do\n"
    "      d.set_exit(10)\n"
    "      return\n"
    "    end";

  TEST_ERRORS_1(src,
    "use return only to exit early from a with block, not at the end");
}

TEST_F(WithTest, ReturnEndsNestedWithBlocksAtMethodEnd)
{
  // The inner with block ends the outer one, and the outer one ends the
  // method, so the return exits nothing early.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with a = D do\n"
    "      with b = D do\n"
    "        return\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src,
    "use return only to exit early from a with block, not at the end");
}

TEST_F(WithTest, ReturnEndsWithBlockAtFunctionEnd)
{
  // The sugar pass appends a None to the body of a function that returns
  // None. The with block still ends the function.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    with d = D do\n"
    "      return\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src,
    "use return only to exit early from a with block, not at the end");
}

TEST_F(WithTest, ReturnEndsNestedWithBlocksAtFunctionEnd)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    with a = D do\n"
    "      with b = D do\n"
    "        return\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src,
    "use return only to exit early from a with block, not at the end");
}

TEST_F(WithTest, ReturnEndsWithBlockInsideConditional)
{
  // From issue #7338. The with block is not at the end of the method, so the
  // return exits the method early.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool): U8 =>\n"
    "    if cond then\n"
    "      with d = D do\n"
    "        return 1\n"
    "      end\n"
    "    end\n"
    "    2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, ReturnEndsWithBlockInsideConditionalAtMethodEnd)
{
  // As for a return that ends an if branch, the if is not walked through.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    if cond then\n"
    "      with d = D do\n"
    "        return\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, ReturnEndsNestedWithBlocksInsideConditional)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool): Bool =>\n"
    "    if cond then\n"
    "      with a = D do\n"
    "        with b = D do\n"
    "          return true\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    false\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, ReturnEndsWithBlockInsideLoop)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool): Bool =>\n"
    "    while cond do\n"
    "      with d = D do\n"
    "        return true\n"
    "      end\n"
    "    end\n"
    "    false\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, CodeAfterWithBlockThatReturnsIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with d = D do\n"
    "      return\n"
    "    end\n"
    "    let x = \"foo\"";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterWithBlockWhoseBranchesAllJumpAwayIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    with d = D do\n"
    "      if cond then return else return end\n"
    "    end\n"
    "    let x = \"foo\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, NoneWrittenAfterWithBlockThatReturnsIsUnreachable)
{
  // The function doesn't return None, so the sugar pass appends nothing and
  // the None is code that the user wrote.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(): (Bool | None) =>\n"
    "    with d = D do\n"
    "      return true\n"
    "    end\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, NoneWrittenAfterWithBlockInsideConditionalIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    if cond then\n"
    "      with d = D do\n"
    "        return\n"
    "      end\n"
    "      None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterInnerWithBlockThatReturnsIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    with a = D do\n"
    "      with b = D do\n"
    "        return\n"
    "      end\n"
    "      let x = \"foo\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterWithBlockThatErrorsIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f() ? =>\n"
    "    with d = D do\n"
    "      error\n"
    "    end\n"
    "    let x = \"foo\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.f()? end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterWithBlockThatBreaksIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    while cond do\n"
    "      with d = D do\n"
    "        break\n"
    "      end\n"
    "      let x = \"foo\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterWithBlockThatContinuesIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    while cond do\n"
    "      with d = D do\n"
    "        continue\n"
    "      end\n"
    "      let x = \"foo\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, WithBlockWhoseBranchesAllJumpAwayAtMethodEnd)
{
  // The only thing after the with block is the None that the sugar pass
  // appends, which the user did not write.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    with d = D do\n"
    "      if cond then return else return end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, DontcareInTupleSecondBindingIsRejected)
{
  // Regression: build_with_dispose must recurse through every tuple element.
  // A prior bug returned after the first element, so `_` in a later position
  // was not diagnosed.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with (a, _) = (D.create(), D.create()) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "_ isn't allowed for a variable in a with block");
}

TEST_F(WithTest, BothDontcareInTupleIsRejected)
{
  // Error accumulation: both `_` bindings should be reported, not just the
  // first one.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with (_, _) = (D.create(), D.create()) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "_ isn't allowed for a variable in a with block",
    "_ isn't allowed for a variable in a with block");
}

TEST_F(WithTest, TwoElementTupleWithCompiles)
{
  // Happy path: both bindings get dispose calls. The tuple loop must process
  // every element (regression for early-return bug).
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with (a, b) = (D.create(), D.create()) do\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}
