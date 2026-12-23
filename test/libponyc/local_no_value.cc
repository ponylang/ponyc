#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }


class LocalNoValueTest : public PassTest
{};


TEST_F(LocalNoValueTest, ReceiverOfInfixOperatorRejected)
{
  // From issue #7741
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    var x: U8 + 1\n"
    "    x = 3";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, LetValueRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    let a: U8 = var p: U8\n"
    "    p = 1";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, FieldValueRejected)
{
  const char* src =
    "class C\n"
    "  var f: U8 = 0\n"
    "  new create() =>\n"
    "    f = var p: U8\n"
    "    p = 1";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, ArrayElementRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    let a = [var p: U8; U8(2)]\n"
    "    p = 1";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, MatchValuePatternRejected)
{
  // From issue #7915. An array element is the only way a declaration reaches a
  // value pattern.
  const char* src =
    "primitive P\n"
    "  fun f(b: Bool): U8 =>\n"
    "    match b\n"
    "    | [var p: U8].values().has_next() =>\n"
    "      p = 1\n"
    "      p\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, MatchGuardRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f(b: Bool): U8 =>\n"
    "    match b\n"
    "    | true if var g: Bool =>\n"
    "      g = true\n"
    "      1\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, IfConditionRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    if var b: Bool then b = true else b = false end";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, WhileConditionRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    while var b: Bool do b = false else b = false end";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, IsOperandRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    if var x: (U8 | None) is None then x = 1 else x = 2 end";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, AndOperandRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    var b: Bool and true\n"
    "    b = true";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, OrOperandRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    var b: Bool or true\n"
    "    b = true";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, AsOperandRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    try\n"
    "      var x: (U8 | None) as U8\n"
    "      x = 1\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, InfixReceiverInThenClauseRejected)
{
  // A then clause's value is discarded, but a receiver in it is still used. The
  // early return gives the then clause two entry paths; the error is reported
  // once.
  const char* src =
    "class C\n"
    "  new create(c: Bool) =>\n"
    "    var y: U8\n"
    "    try\n"
    "      if c then return end\n"
    "      y = 1\n"
    "    then\n"
    "      var k: U8 + 1\n"
    "      k = 2\n"
    "      y = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, InIfdefBranchForAnotherPlatformRejected)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    ifdef windows then\n"
    "      var x: U8 + 1\n"
    "      x = 3\n"
    "    else\n"
    "      var y: U8 + 1\n"
    "      y = 3\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't use a local declaration without an initialiser as a value",
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, ReturnValueRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f(b: Bool): U8 =>\n"
    "    if b then return var x: U8 end\n"
    "    0";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, BreakValueRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f(b: Bool): U8 =>\n"
    "    while b do\n"
    "      break var y: U8\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use a local declaration without an initialiser as a value");
}


TEST_F(LocalNoValueTest, NotLastInUsedSequenceAllowed)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    let y = (var x: U8; x = 1; x)";

  TEST_COMPILE(src);
}


TEST_F(LocalNoValueTest, LastInThenClauseOfUsedTryNotReported)
{
  // A then clause's value is discarded even when the try's value is used, so
  // only definite assignment reports k.
  const char* src =
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  new create() =>\n"
    "    let y: U8 = try Q()? else U8(2) then var k: U8 end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}



TEST_F(LocalNoValueTest, InConditionSequenceAllowed)
{
  const char* src =
    "class C\n"
    "  new create(c: Bool) =>\n"
    "    if var x: U8; c then x = 1 else x = 2 end";

  TEST_COMPILE(src);
}


TEST_F(LocalNoValueTest, TupleAssignmentTargetAllowed)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    (var a: U8, var b: U8) = (1, 2)";

  TEST_COMPILE(src);
}


TEST_F(LocalNoValueTest, ParenthesisedAssignmentTargetAllowed)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    (let a: U8) = 1";

  TEST_COMPILE(src);
}

TEST_F(LocalNoValueTest, RecoverBodyIsUsed)
{
  // Nothing uses the recover. Its body is used all the same.
  const char* tests[][2] = {
    {"recover let x: U8 = 1 end",
      "the left side is undefined but its value is used"},
    {"recover var x: U8 = 1 end",
      "the left side is undefined but its value is used"},
    {"recover unassigned = 1 end",
      "the left side is undefined but its value is used"},
    {"recover None; let x: U8 = 1 end",
      "the left side is undefined but its value is used"},
    {"recover if c then let x: U8 = 1 else U8(2) end end",
      "the left side is undefined but its value is used"},
    {"recover while c do let x: U8 = 1 end end",
      "the left side is undefined but its value is used"},
    {"recover var x: U8 end",
      "can't use a local declaration without an initialiser as a value"},
    {"recover consume s; s = recover String end end",
      "can't use a consumed local or field in an expression"},
    {"recover i.h() end",
      "receiver type is not a subtype of target type"},
    {"recover if c then S else None end end",
      "a struct can't be a member of a union type"}};

  for(auto test : tests)
  {
    SCOPED_TRACE(test[0]);
    TearDown();
    SetUp();

    std::string src = std::string(
      "struct S\n"
      "class I\n"
      "  new iso create() => None\n"
      "  fun ref h(): I => I\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c = true\n"
      "    let i: I iso = I\n"
      "    var s: String iso = recover String end\n"
      "    var unassigned: U8\n"
      "    ") + test[0] + "\n"
      "    unassigned = 1\n";
    TEST_ERRORS_1(src.c_str(), test[1]);
  }
}

TEST_F(LocalNoValueTest, DiscardedRecoverWithValueAllowed)
{
  const char* src =
    "class I\n"
    "  new iso create() => None\n"
    "  fun ref h(): I => I\n"
    "  fun ref g() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = true\n"
    "    let i: I iso = I\n"
    "    var x: U8 = 0\n"
    "    recover x = 1 end\n"
    "    recover i.g() end\n"
    "    recover val I end\n"
    "    recover if c then U8(1) else return end end\n"
    "    recover let y: U8 = 1; y end\n"
    "    recover while c do x = 2 end end\n"
    "    i.h()\n";

  TEST_COMPILE(src);
}
