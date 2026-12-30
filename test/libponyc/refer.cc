#include <gtest/gtest.h>
#include <platform.h>

#include "consumed_field_errors.h"
#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "refer"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "refer", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "refer", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "refer", errs)); }

#define TEST_ERRORS_4(src, err1, err2, err3, err4) \
  { const char* errs[] = {err1, err2, err3, err4, NULL}; \
    DO(test_expected_errors(src, "refer", errs)); }

#define TEST_VERIFY_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_VERIFY_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_VERIFY_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_VERIFY_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }


class ReferTest : public PassTest
{};


TEST_F(ReferTest, ConsumeThis)
{
  const char* src =
    "class iso C\n"
      "fun iso get(): C iso^ =>\n"
        "consume this\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "(consume c).get()";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeThisReuse)
{
  const char* src =
    "class iso C\n"
      "fun iso get(): C iso^ =>\n"
        "consume this\n"
        "consume this\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "(consume c).get()";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed 'this' in an expression");
}

TEST_F(ReferTest, ConsumeLet)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "P(consume c)";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeLetReassign)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "c = consume c";

  TEST_ERRORS_2(src,
    "can't reassign to a let local",
    "left side must be something that can be assigned to");
}

TEST_F(ReferTest, ConsumeLetField)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "P(consume c)";

  TEST_ERRORS_1(src,
    "can't consume a let or embed field");
}

TEST_F(ReferTest, ConsumeVar)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "P(consume c)";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeVarReuse)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "consume c\n"
        "P(consume c)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ConsumeVarReassign)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "c = consume c";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeVarField)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "P(consume c)";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(ReferTest, ConsumeVarFieldReassign)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C): C iso^ => consume c\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "c = P(consume c)";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ConsumeEmbedField)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "P(consume c)";

  TEST_ERRORS_1(src,
    "can't consume a let or embed field");
}

TEST_F(ReferTest, ConsumeVarTry)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  P(consume c) ?"
        "end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeVarReassignTry)
{
  // Outside a loop, the error point sees c assigned again.
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  let d = consume c\n"
        "  c = consume d\n"
        "  error\n"
        "end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeVarReassignTryInLoop)
{
  // The body assigns c again before its error, which leaves the loop.
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  while true do\n"
        "    let d = consume c\n"
        "    c = consume d\n"
        "    error\n"
        "  end\n"
        "end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeVarFieldTry)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) ? => error\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  P(consume c) ?"
        "end";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(ReferTest, WhileLoopConsumeLet)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "while true do\n"
          "P(consume c)\n"
        "end";

  TEST_VERIFY_ERRORS_1(src,
    "identifier 'c' is consumed when the loop exits");
}

TEST_F(ReferTest, WhileLoopConsumeLetInCondition)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "while P(consume c); true do\n"
          "None\n"
        "end";

  TEST_VERIFY_ERRORS_1(src,
    "identifier 'c' is consumed when the loop exits");
}

TEST_F(ReferTest, WhileLoopDeclareLetAndUseOutside)
{
  const char* src =
    "class val C\n"
      "new val create() => None\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "while let c1 = C; true do\n"
          "let c2 = C\n"
        "else\n"
          "let c3 = C\n"
        "end\n"

        "P(c1)\n"
        "P(c2)\n"
        "P(c3)";

  TEST_ERRORS_3(src,
    "can't find declaration of 'c1'",
    "can't find declaration of 'c2'",
    "can't find declaration of 'c3'");
}

TEST_F(ReferTest, RepeatLoopConsumeLet)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "repeat\n"
          "P(consume c)\n"
        "until false end";

  TEST_VERIFY_ERRORS_1(src,
    "identifier 'c' is consumed when the loop exits");
}

TEST_F(ReferTest, RepeatLoopConsumeLetInCondition)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "repeat\n"
          "None\n"
        "until\n"
          "P(consume c); false\n"
        "end";

  TEST_VERIFY_ERRORS_1(src,
    "identifier 'c' is consumed when the loop exits");
}

TEST_F(ReferTest, RepeatLoopDeclareLetAndUseOutside)
{
  const char* src =
    "class val C\n"
      "new val create() => None\n"

    "primitive P\n"
      "fun apply(c: C) => None\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "repeat\n"
          "let c1 = C\n"
        "until\n"
          "let c2 = C; true\n"
        "else\n"
          "let c3 = C\n"
        "end\n"

        "P(c1)\n"
        "P(c2)\n"
        "P(c3)";

  TEST_ERRORS_3(src,
    "can't find declaration of 'c1'",
    "can't find declaration of 'c2'",
    "can't find declaration of 'c3'");
}

TEST_F(ReferTest, UndefinedVarValueNeeded)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) => None\n"
      "fun apply(): C =>\n"
        "var c = C";

  TEST_VERIFY_ERRORS_1(src,
    "the left side is undefined but its value is used");
}

TEST_F(ReferTest, RepeatLoopDefineVarAndUseOutside)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "var n: U8\n"
        "repeat\n"
          "n = 5\n"
        "until true end\n"
        "let n' = n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatLoopDefineVarAfterBreakAndUseOutside)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "var n: U8\n"
        "repeat\n"
          "if true then break end\n"
          "n = 5\n"
        "until true end\n"
        "let n' = n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, RepeatLoopDefineVarAfterNestedBreakAndUseOutside)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "var n: U8\n"
        "repeat\n"
          "while true do break end\n"
          "n = 5\n"
        "until true end\n"
        "let n' = n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatLoopDefineVarAndUseInCondition)
{
  // From issue #2784
  const char* src =
    "primitive P\n"
      "fun apply(n: U8): Bool => true\n"
    "actor Main\n"
      "new create(env: Env) =>\n"
        "var n: U8\n"
        "repeat\n"
          "n = 5\n"
        "until P(n) end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ConsumeVarFieldReassignSameExpressionConsumedReference)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = (consume c; consume c)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 10, 25, "'c' is consumed here", 10, 6));
}

TEST_F(ReferTest, ConsumeVarFieldReassignSameExpressionReuse)
{
  const char* src =
    "class iso C\n"
      "fun ref blah(d: C): C iso^ =>\n"
        "consume d\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = c.blah(consume c)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 12, 5, "'c' is consumed here", 12, 12));
}

TEST_F(ReferTest, ConsumeVarFieldReassignSameExpressionReuseSubfield)
{
  const char* src =
    "class iso C\n"
      "let s: String\n"
      "new iso create() => s = String\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref blah(d: C, s: String): C iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "c = blah(consume c, c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 14, 21, "'c' is consumed here", 14, 10));
}

TEST_F(ReferTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionConsumedReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = (consume c.s; consume c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 12, 30, "'c.s' is consumed here", 12, 8));
}

TEST_F(ReferTest, ConsumeVarFieldVarSubfieldReassignSameExpressionReuse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref blah(d: Array[U8] iso, t: Array[U8] tag): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s, c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 14, 26, "'c.s' is consumed here", 14, 12));
}

TEST_F(ReferTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionConsumedReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = (consume c.s; consume c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 12, 30, "'c.s' is consumed here", 12, 8));
}

TEST_F(ReferTest, ConsumeLetFieldVarSubfieldReassignSameExpressionReuse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref blah(d: Array[U8] iso, t: Array[U8] tag): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s, c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 14, 26, "'c.s' is consumed here", 14, 12));
}

TEST_F(ReferTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionConsumedReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = (consume c.s; consume c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 12, 30, "'c.s' is consumed here", 12, 8));
}

TEST_F(ReferTest, ConsumeEmbedFieldVarSubfieldReassignSameExpressionReuse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref blah(d: Array[U8] iso, t: Array[U8] tag): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s, c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 14, 26, "'c.s' is consumed here", 14, 12));
}

TEST_F(ReferTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionConsumedReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c: C = C\n"
        "c.s = (consume c.s; consume c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 11, 30, "'c.s' is consumed here", 11, 8));
}

TEST_F(ReferTest, ConsumeVarLocalVarSubfieldReassignSameExpressionReuse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref blah(d: Array[U8] iso, t: Array[U8] tag): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "var c: C = C\n"
        "c.s = blah(consume c.s, c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 13, 26, "'c.s' is consumed here", 13, 12));
}

TEST_F(ReferTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionConsumedReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c: C = C\n"
        "c.s = (consume c.s; consume c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 11, 30, "'c.s' is consumed here", 11, 8));
}

TEST_F(ReferTest, ConsumeLetLocalVarSubfieldReassignSameExpressionReuse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref blah(d: Array[U8] iso, t: Array[U8] tag): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "let c: C = C\n"
        "c.s = blah(consume c.s, c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 13, 26, "'c.s' is consumed here", 13, 12));
}

TEST_F(ReferTest, ConsumeParamVarSubfieldReassignSameExpressionConsumedReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = (consume c.s; consume c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 10, 30, "'c.s' is consumed here", 10, 8));
}

TEST_F(ReferTest, ConsumeParamVarSubfieldReassignSameExpressionReuse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref blah(d: Array[U8] iso, t: Array[U8] tag): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = blah(consume c.s, c.s)\n"
        "error";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 12, 26, "'c.s' is consumed here", 12, 12));
}

TEST_F(ReferTest, ConsumeTupleAccessorOfFunctionValResult)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let a = \"I am a string\"\n"
        "consume a.chop(1)._1";

  TEST_ERRORS_1(src,
    "Consume expressions must specify an identifier or field");
}

TEST_F(ReferTest, DoubleConsumeWithFieldAccessor)
{
  const char* src =
    "class Problem\n"
      "let _unwrap_me: U8 = 0\n"
      "fun iso unwrap() =>\n"
        "let this_iso: Problem iso = consume this\n"
        "consume (consume this_iso)._unwrap_me";

  TEST_ERRORS_1(src,
    "Consume expressions must specify an identifier or field");
}

TEST_F(ReferTest, ConsumeAfterMemberAccessWithConsumeLhs)
{
  const char* src =
    "actor Main\n"
      "new create(env:Env val) =>\n"
        "let f : Foo iso = recover Foo end\n"
        "(consume f).b = recover Bar end\n"
        "let x:Foo tag = consume f\n"
    "class Foo\n"
      "var b: Bar iso\n"
      "new create() =>\n"
        "b = recover Bar end\n"
    "class Bar\n"
      "new create() => None\n";

    TEST_VERIFY_ERRORS_1(src,
      "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ConsumeInvalidExpression)
{
  // From issue #4477
  const char *src =
    "struct FFIBytes\n"
      "var ptr: Pointer[U8 val] = Pointer[U8].create()\n"
      "var length: USize = 0\n"
      "fun iso string(): String val =>\n"
        "recover String.from_cpointer(consume FFIBytes.ptr,"
                                     "consume FFIBytes.length) end\n"
    "actor Main\n"
      "new create(env: Env) =>\n"
        "env.out.print(\"nothing to see here\")\n";

  TEST_ERRORS_2(src,
        "You can't consume an expression that isn't local. More specifically,"
        " you can only consume a local variable (a single lowercase"
        " identifier, with no dots) or a field of this (this followed by a dot"
        " and a single lowercase identifier).",
        "You can't consume an expression that isn't local. More specifically,"
        " you can only consume a local variable (a single lowercase"
        " identifier, with no dots) or a field of this (this followed by a dot"
        " and a single lowercase identifier).");
}

TEST_F(ReferTest, MemberAccessWithConsumeLhs)
{
  const char* src =
    "actor Main\n"
      "new create(env:Env val) =>\n"
        "let f : Foo iso = recover Foo end\n"
        "(consume f).b = recover Bar end\n"
    "class Foo\n"
      "var b: Bar iso\n"
        "new create() =>\n"
          "b = recover Bar end\n"
    "class Bar\n"
      "new create() => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TraitDefaultBodyWithAbstractTraitParam)
{
  // From issue #5833
  const char* src =
    "trait Concrete is Abstract1\n"
      "fun hello(env: Env) =>\n"
        "env.out.print(\"hello\")\n"

    "trait Abstract1\n"
      "fun hello(env: Env)\n"

    "actor Main is Concrete\n"
      "new create(env: Env) =>\n"
        "hello(env)";

  TEST_COMPILE(src);
}


TEST_F(ReferTest, ConsumeAfterErrorInTryElse)
{
  // Issue #862: consume after the last error point in a try body should
  // not prevent using the variable in the else clause.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  P() ?\n"
        "  let d = consume c\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeBeforeErrorInTryElse)
{
  // Consuming a variable before the error point means it IS consumed
  // when entering the else clause.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  P(consume c) ?\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}


TEST_F(ReferTest, ConsumeAfterMultipleErrorsInTryElse)
{
  // Variable consumed after all error points is available in else.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  P() ?\n"
        "  P() ?\n"
        "  let d = consume c\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeAndReassignBetweenErrorsInTryElse)
{
  // Variable consumed and reassigned (same expression) between two error
  // points is still defined at both — else clause can use it.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  P() ?\n"
        "  c = consume c\n"
        "  P() ?\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeAfterErrorInNestedIfTryElse)
{
  // Consume inside a nested if after the last error point is still
  // unreachable on the error path.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  P() ?\n"
        "  if true then\n"
        "    c = consume c\n"
        "  end\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeAfterErrorKeywordInTryElse)
{
  // An `error` keyword inside a conditional is an error point; consumes
  // after it are unreachable on the error path.
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "foo(true)\n"

      "fun foo(cond: Bool) =>\n"
        "let c = C\n"
        "try\n"
        "  if cond then error end\n"
        "  let d = consume c\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeAfterAsCastInTryElse)
{
  // An `as` cast is a syntactic error point; consumes after it are
  // unreachable on the error path.
  const char* src =
    "trait T\n"
    "class C is T\n"
    "class iso D\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c: T = C\n"
        "var d = D\n"
        "try\n"
        "  c = c as C\n"
        "  let e = consume d\n"
        "else\n"
        "  let e = consume d\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, TwoVarsConsumedAtDifferentPointsInTryElse)
{
  // x consumed before the error point is rejected in else; y consumed
  // after the error point is available.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let x = C\n"
        "let y = C\n"
        "try\n"
        "  P(consume x) ?\n"
        "  let z = consume y\n"
        "else\n"
        "  let z = consume x\n"
        "end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}


TEST_F(ReferTest, ConsumeAfterNestedTryInTryElse)
{
  // An inner try swallows its own errors — it is not an error point
  // for the outer try.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  P() ?\n"
        "  try P() ? end\n"
        "  let d = consume c\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeParamAfterErrorInTryElse)
{
  // Parameter consumed after the last error point is available in else.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "foo(C)\n"

      "fun foo(c: C iso) =>\n"
        "try\n"
        "  P() ?\n"
        "  let d = consume c\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeOnMutuallyExclusiveBranchFromErrorInTryElse)
{
  // Error and consume are in different branches of an if inside try.
  // The consume cannot have executed when the error fires, so the
  // variable is available in else.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "foo(true)\n"

      "fun foo(cond: Bool) =>\n"
        "let c = C\n"
        "try\n"
        "  if cond then P() ? else let d = consume c end\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeOnSameBranchAsErrorInTryElse)
{
  // Consume and error on the same branch — the consume happens before
  // the error, so the variable is consumed at the error point and
  // must be rejected in else.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C) ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "foo(true)\n"

      "fun foo(cond: Bool) =>\n"
        "let c = C\n"
        "try\n"
        "  if cond then P(consume c) ? end\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}


TEST_F(ReferTest, ConsumeInConditionWithErrorInBranchTryElse)
{
  // Consume in the condition of an if; error in a branch.
  // The condition executes before either branch, so the variable
  // is consumed at the error point.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "foo(C)\n"

      "fun foo(c: C iso) =>\n"
        "try\n"
        "  let cond = (consume c; true)\n"
        "  if cond then P() ? end\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}


TEST_F(ReferTest, ConsumeInAsCastAtErrorPointTryElse)
{
  // A variable consumed inside an `as` expression is consumed at the
  // error point (as can error), so the else clause cannot use it.
  const char* src =
    "trait T\n"
    "class iso C is T\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let d: (T iso | C iso) = C\n"
        "try\n"
        "  let e = (consume d) as C\n"
        "else\n"
        "  let f = consume d\n"
        "end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}


TEST_F(ReferTest, ConsumeThisAfterErrorInTryElse)
{
  // `consume this` after the last error point is unreachable on the
  // error path, so `this` is available in the else clause.
  const char* src =
    "class iso C\n"
      "var x: U32 = 0\n"
      "fun iso foo(): (C iso^ | None) =>\n"
        "try\n"
        "  P() ?\n"
        "  consume this\n"
        "else\n"
        "  x = 42\n"
        "  None\n"
        "end\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeInMatchCaseWithErrorInOtherCaseTryElse)
{
  // Error and consume are in different match cases inside try.
  // Cases are mutually exclusive, so the variable is available in else.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "foo(U32(1))\n"

      "fun foo(x: (U32 | String val)) =>\n"
        "let c = C\n"
        "try\n"
        "  match x\n"
        "  | let n: U32 => P() ?\n"
        "  | let s: String val => let d = consume c\n"
        "  end\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeAfterWhileWithErrorInTryElse)
{
  // Error is inside a while body, consume is after the while.
  // The while can error, so `c` isn't consumed on the error path.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  while true do\n"
        "    P() ?\n"
        "    break\n"
        "  end\n"
        "  let d = consume c\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeAfterRepeatWithErrorInTryElse)
{
  // Error is inside a repeat body, consume is after the repeat.
  // The repeat can error, so `c` isn't consumed on the error path.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply() ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  repeat\n"
        "    P() ?\n"
        "    break\n"
        "  until true end\n"
        "  let d = consume c\n"
        "else\n"
        "  let d = consume c\n"
        "end";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, AssignMultiDotTypeRef)
{
  const char* src =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder\n"
      "var sub: Sub = Sub\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "OtherHolder.sub.c = 42";

  DO(test_compile(src, "verify"));
}


TEST_F(ReferTest, AssignMultiDotQualifiedTypeRef)
{
  const char* src =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder[A]\n"
      "var sub: Sub = Sub\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "OtherHolder[U32].sub.c = 42";

  DO(test_compile(src, "verify"));
}


TEST_F(ReferTest, AssignMultiDotModuleRefType)
{
  const char* pkg =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder\n"
      "var sub: Sub = Sub";

  add_module("pkg", pkg);

  const char* src =
    "use pkg = \"pkg\"\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "pkg.OtherHolder.sub.c = 42";

  DO(test_compile(src, "verify"));
}


TEST_F(ReferTest, AssignMultiDotModuleRefUnknownType)
{
  const char* pkg =
    "class Existing";

  add_module("pkg", pkg);

  const char* src =
    "use pkg = \"pkg\"\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "pkg.NoSuchType.sub.c = 42";

  TEST_ERRORS_1(src,
    "can't find type 'NoSuchType' in module 'pkg'");
}


TEST_F(ReferTest, ParenthesizedPackageName)
{
  const char* pkg =
    "class C\n"
      "var f: U8 = 0";

  add_module("pkg", pkg);

  const char* src =
    "use pkg = \"pkg\"\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "(pkg).C.create()\n"
        "(pkg).C.f = 42";

  TEST_ERRORS_2(src,
    "a module can only appear as a prefix to a type",
    "a module can only appear as a prefix to a type");
}


TEST_F(ReferTest, ParenthesizedTypeInAPackage)
{
  const char* pkg =
    "class C\n"
      "new create() => None\n"
      "fun get(): U8 => 0\n"
    "class G[T: Any val]\n"
      "new create() => None";

  add_module("pkg", pkg);

  const char* src =
    "use pkg = \"pkg\"\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "(pkg.C).create()\n"
        "(pkg.C).get()\n"
        "(pkg.G[U8]).create()";

  TEST_COMPILE(src);
}


TEST_F(ReferTest, AssignMultiDotLoc)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "__loc.a.b = 42";

  TEST_COMPILE(src);

  const char* errs[] = {
    "couldn't find 'a' in anonymous type",
    "left side must be something that can be assigned to",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(ReferTest, ReferMultiDotTypeRefInConsumeExpr)
{
  const char* src =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder\n"
      "var sub: Sub = Sub\n"

    "class Holder\n"
      "var c: U32 = 0\n"
      "fun id2(a: U32, b: U32): U32 => a\n"
      "fun ref test() =>\n"
        "c = id2(consume c, OtherHolder.sub.c)\n"

    "actor Main\n"
      "new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}


TEST_F(ReferTest, ReferMultiDotLocInConsumeExpr)
{
  const char* src =
    "class Holder\n"
      "var c: U32 = 0\n"
      "fun id2(a: U32, b: USize): U32 => a\n"
      "fun ref test() =>\n"
        "c = id2(consume c, __loc.line())\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_VERIFY_COMPILE(src);
}


TEST_F(ReferTest, ConsumeMultiDotTypeRefSingleError)
{
  const char* src =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder\n"
      "var sub: Sub = Sub\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "consume OtherHolder.sub.c";

  TEST_ERRORS_1(src,
    "You can't consume an expression that isn't local. More specifically,"
    " you can only consume a local variable (a single lowercase"
    " identifier, with no dots) or a field of this (this followed by a dot"
    " and a single lowercase identifier).");
}


TEST_F(ReferTest, ConsumeMultiDotQualifiedTypeRefSameLhs)
{
  const char* src =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder[A]\n"
      "var sub: Sub = Sub\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "OtherHolder[U32].sub.c = consume OtherHolder[U32].sub.c";

  TEST_ERRORS_1(src,
    "You can't consume an expression that isn't local. More specifically,"
    " you can only consume a local variable (a single lowercase"
    " identifier, with no dots) or a field of this (this followed by a dot"
    " and a single lowercase identifier).");
}


TEST_F(ReferTest, ConsumeMultiDotLocSingleError)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "consume __loc.a.b";

  TEST_ERRORS_1(src,
    "You can't consume an expression that isn't local. More specifically,"
    " you can only consume a local variable (a single lowercase"
    " identifier, with no dots) or a field of this (this followed by a dot"
    " and a single lowercase identifier).");
}


TEST_F(ReferTest, ConsumeFieldWithLocMultiDotLhs)
{
  const char* src =
    "class Holder\n"
      "var c: U32 = 0\n"
      "fun ref test() =>\n"
        "__loc.a.b = consume c\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}


TEST_F(ReferTest, MultiDotLhsWithConsumedLocalRhsRejected)
{
  const char* src =
    "class Inner\n"
      "var b: U32 = 0\n"
    "class Outer\n"
      "var a: Inner = Inner\n"
    "class Holder\n"
      "fun f(h: Outer) =>\n"
        "var c: U32 = 0\n"
        "let d = consume c\n"
        "h.a.b = c";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}


TEST_F(ReferTest, ConsumeThisNonexistentField)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "consume this.nonexistent";

  TEST_ERRORS_1(src,
    "can't find declaration of 'nonexistent'");
}


TEST_F(ReferTest, ConsumeMultiDotCallRoot)
{
  const char* src =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder\n"
      "var sub: Sub = Sub\n"

    "class Holder\n"
      "fun get_holder(): OtherHolder => OtherHolder\n"
      "fun ref test() =>\n"
        "consume get_holder().sub.c\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "cannot consume an unknown field type");
}


TEST_F(ReferTest, ConsumeMultiDotUnknownRoot)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "consume unknown.c";

  TEST_ERRORS_2(src,
    "can't find declaration of 'unknown'",
    "cannot consume an unknown field type");
}


TEST_F(ReferTest, ConsumeMultiDotThisUnknownField)
{
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "consume this.nonexistent.c";

  TEST_ERRORS_2(src,
    "can't find declaration of 'nonexistent'",
    "cannot consume an unknown field type");
}


TEST_F(ReferTest, AssignMultiDotCallRootStillCompiles)
{
  const char* src =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder\n"
      "var sub: Sub = Sub\n"

    "class Holder\n"
      "fun get_holder(): OtherHolder => OtherHolder\n"
      "fun ref test() =>\n"
        "get_holder().sub.c = 42\n"

    "actor Main\n"
      "new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}


TEST_F(ReferTest, ConsumeMultiDotModuleRefTypeSingleError)
{
  const char* pkg =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder\n"
      "var sub: Sub = Sub";

  add_module("pkg", pkg);

  const char* src =
    "use pkg = \"pkg\"\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "consume pkg.OtherHolder.sub.c";

  TEST_ERRORS_1(src,
    "You can't consume an expression that isn't local. More specifically,"
    " you can only consume a local variable (a single lowercase"
    " identifier, with no dots) or a field of this (this followed by a dot"
    " and a single lowercase identifier).");
}


TEST_F(ReferTest, ConsumeMultiDotModuleRefUnknownType)
{
  const char* pkg =
    "class Existing";

  add_module("pkg", pkg);

  const char* src =
    "use pkg = \"pkg\"\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "consume pkg.NoSuchType.sub.c";

  TEST_ERRORS_2(src,
    "can't find type 'NoSuchType' in module 'pkg'",
    "You can't consume an expression that isn't local. More specifically,"
    " you can only consume a local variable (a single lowercase"
    " identifier, with no dots) or a field of this (this followed by a dot"
    " and a single lowercase identifier).");
}


TEST_F(ReferTest, ConsumeFieldWithTypeMultiDotSameFieldNameLhs)
{
  const char* src =
    "class Sub\n"
      "var c: U32 = 0\n"

    "class OtherHolder\n"
      "var sub: Sub = Sub\n"

    "class Holder\n"
      "var c: U32 = 0\n"
      "fun ref test() =>\n"
        "OtherHolder.sub.c = consume c\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}


TEST_F(ReferTest, ConsumeFieldWithLocMultiDotSameFieldNameLhs)
{
  const char* src =
    "class Holder\n"
      "var c: U32 = 0\n"
      "fun ref test() =>\n"
        "__loc.a.c = consume c\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}


TEST_F(ReferTest, ConsumeFieldWithOtherLocalSameFieldNameLhs)
{
  const char* src =
    "class Other\n"
      "var c: U32 = 0\n"

    "class Holder\n"
      "var c: U32 = 0\n"
      "fun ref test(o: Other) =>\n"
        "o.c = consume c\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}


TEST_F(ReferTest, ReadFieldAfterConsumeThis)
{
  // Reading the field c reads `this`.
  const char* src =
    "class Holder\n"
      "var c: U32 = 0\n"
      "fun iso test() =>\n"
        "let x = consume this\n"
        "let y = c\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_VERIFY_ERRORS_1(src, "can't use a consumed 'this' in an expression");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
  EXPECT_EQ((size_t)9, e->pos);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_STREQ("'this' is consumed here", e->frame->msg);
  EXPECT_EQ((size_t)4, e->frame->line);
  EXPECT_EQ((size_t)9, e->frame->pos);
}

TEST_F(ReferTest, BreakInNestedWhileConditionSkipsLaterAssignment)
{
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    while true do\n"
    "      var y: String iso = recover String end\n"
    "      keep = consume y\n"
    "      while (if c then break end; y = recover String end; false) do\n"
    "        None\n"
    "      end\n"
    "      let t: String tag = y\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, BreakInWhileConditionSkipsAssignmentForElse)
{
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    while (if c then break end; y = recover String end; false) do\n"
    "      None\n"
    "    else\n"
    "      let t: String tag = y\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, BreakWithValueInWhileConditionSkipsLaterAssignment)
{
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool): USize ? =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    let r = while (if c then break USize(1) end; y = recover String end;"
    " false) do USize(0) else error end\n"
    "    let t: String tag = y\n"
    "    r";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, AssignmentBeforeBreakInWhileCondition)
{
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    while (y = recover String end; if c then break end; false) do\n"
    "      None\n"
    "    else\n"
    "      let t: String tag = y\n"
    "    end\n"
    "    let u: String tag = y";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakInNestedRepeatConditionAfterBodyAssignment)
{
  // The body assigns y before the condition's break can leave the repeat.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    while true do\n"
    "      var y: String iso = recover String end\n"
    "      keep = consume y\n"
    "      repeat\n"
    "        y = recover String end\n"
    "      until (if c then break end; true) end\n"
    "      let t: String tag = y\n"
    "    end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakInNestedLoopElseLeavesRepeat)
{
  // A break in an inner loop's else clause leaves the enclosing repeat
  // before the assignment that follows the inner loop.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    repeat\n"
    "      while c do None else break end\n"
    "      y = recover String end\n"
    "      break\n"
    "    until true end\n"
    "    let t: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, BreakAndContinueInTopLevelLoopCondition)
{
  const char* src =
    "class C\n"
    "  fun f(): USize =>\n"
    "    var n: USize = 0\n"
    "    while (if n > 2 then break end; n = n + 1; true) do None end\n"
    "    repeat None until (if n > 4 then break end; n = n + 1; false) end\n"
    "    while (n = n + 1; if n < 7 then continue end; false) do None end\n"
    "    n";

  TEST_COMPILE(src);
}

TEST_F(ReferTest, LoopConsumeAndReassignInCondition)
{
  const char* src =
    "class iso C\n"
    "primitive P\n"
    "  fun apply(c: C): C^ => consume c\n"
    "class H\n"
    "  fun f(b: Bool) =>\n"
    "    var c = C\n"
        "    while (c = P(consume c); b) do None end\n"
    "    repeat None until (c = P(consume c); true) end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakInWhileConditionBeforeReassigningConsume)
{
  const char* src =
    "class iso C\n"
    "primitive P\n"
    "  fun apply(c: C) => None\n"
    "class H\n"
    "  fun f(b: Bool) =>\n"
    "    var c = C\n"
    "    while (P(consume c); if b then break end; c = C; true) do None end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'c' is consumed when the loop exits");
}

TEST_F(ReferTest, ParenthesizedWhileConditionLocalAfterBreakEndsBeforeElse)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while (if c then break end; let s: String = \"x\"; false) do\n"
    "      \"\"\n"
    "    else\n"
    "      s\n"
    "    end";

  TEST_ERRORS_1(src, "can't find declaration of 's'");
}

TEST_F(ReferTest, BreakInWhileConditionSkipsLocalDeclaredLater)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while if c then break end; let s: String = \"x\"; false do\n"
    "      \"\"\n"
    "    else\n"
    "      s\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakInWhileConditionSkipsLocalUnusedInElse)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while if c then break end; let s: String = \"x\"; false do\n"
    "      s\n"
    "    else\n"
    "      \"fallback\"\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ValueBreakInWhileConditionSkipsLocalAllowsElse)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while if c then break \"early\" end; let s: String = \"x\"; false do\n"
    "      s\n"
    "    else\n"
    "      s\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ValueBreakInWhileConditionInitializerAllowsElse)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while\n"
    "      let s: String = if c then break \"early\" else \"x\" end\n"
    "      false\n"
    "    do\n"
    "      s\n"
    "    else\n"
    "      s\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ValueBreakInWhileConditionWithJumpingElseKeepsLocalDefined)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while if c then break \"early\" end; let s: String = \"x\"; false do\n"
    "      s\n"
    "    else\n"
    "      return \"none\"\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest,
  ValueBreakInWhileConditionWithJumpingBodyAndElseKeepsLocalDefined)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while if c then break \"early\" end; let s: String = \"x\"; false do\n"
    "      return s\n"
    "    else\n"
    "      return \"none\"\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitializedWhileConditionVarDefinedBeforeValueBreak)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): U8 =>\n"
    "    while var x: U8; c do\n"
    "      x = 1\n"
    "      break x\n"
    "    else\n"
    "      return 0\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitializedWhileConditionVarMissingOnOneValueBreakPath)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): U8 =>\n"
    "    while var x: U8; c do\n"
    "      if d then\n"
    "        x = 1\n"
    "        break x\n"
    "      else\n"
    "        break 0\n"
    "      end\n"
    "    else\n"
    "      return 0\n"
    "    end";

  const char* errs[] = {
    "Local variable x is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, BreakInWhileConditionAfterLocalAllowsElse)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while let s: String = \"x\"; if c then break end; false do\n"
    "      s\n"
    "    else\n"
    "      s\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OuterVarConsumedInElseIfBranchPropagatesPastIf)
{
  const char* src =
    "class K\n"
    "class H\n"
    "  fun sink(k: K iso) => None\n"
    "  fun g(a: Bool, b: Bool, k: K iso) =>\n"
    "    if a then\n"
    "      None\n"
    "    elseif b then\n"
    "      sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    sink(consume k)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, OuterVarConsumedInElseIfConditionPropagatesPastIf)
{
  const char* src =
    "class K\n"
    "class H\n"
    "  fun check(k: K iso): Bool => true\n"
    "  fun sink(k: K iso) => None\n"
    "  fun g(a: Bool, k: K iso) =>\n"
    "    if a then\n"
    "      None\n"
    "    elseif check(consume k) then\n"
    "      None\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    sink(consume k)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, OuterVarConsumedInJumpingElseIfConditionStaysLiveAfterIf)
{
  const char* src =
    "class K\n"
    "class H\n"
    "  fun check(k: K iso): Bool => true\n"
    "  fun sink(k: K iso) => None\n"
    "  fun g(a: Bool, k: K iso) =>\n"
    "    if a then\n"
    "      None\n"
    "    elseif check(consume k) then\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    end\n"
    "    sink(consume k)";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, OuterVarUnassignedInThenAssignedInElseIfAndElse)
{
  const char* src =
    "class H\n"
    "  fun g(a: Bool, b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    if a then\n"
    "      None\n"
    "    elseif b then\n"
    "      x = 2\n"
    "    else\n"
    "      x = 3\n"
    "    end\n"
    "    x";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, OuterVarAssignedInAllIfElseIfBranches)
{
  const char* src =
    "class H\n"
    "  fun g(a: Bool, b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    if a then\n"
    "      x = 1\n"
    "    elseif b then\n"
    "      x = 2\n"
    "    else\n"
    "      x = 3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OuterVarAssignedInElseIfAndElseWhenThenReturns)
{
  const char* src =
    "class H\n"
    "  fun g(a: Bool, b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    if a then\n"
    "      return 0\n"
    "    elseif b then\n"
    "      x = 2\n"
    "    else\n"
    "      x = 3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OuterVarUnassignedInIfdefThenAssignedInElseIfAndElse)
{
  const char* src =
    "class H\n"
    "  fun g(): U8 =>\n"
    "    var x: U8\n"
    "    ifdef linux then\n"
    "      None\n"
    "    elseif osx then\n"
    "      x = 2\n"
    "    else\n"
    "      x = 3\n"
    "    end\n"
    "    x";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, OuterVarAssignedInAllIfdefElseIfBranches)
{
  const char* src =
    "class H\n"
    "  fun g(): U8 =>\n"
    "    var x: U8\n"
    "    ifdef linux then\n"
    "      x = 1\n"
    "    elseif osx then\n"
    "      x = 2\n"
    "    else\n"
    "      x = 3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OuterVarUnassignedInIftypeThenAssignedInElseIfAndElse)
{
  const char* src =
    "class H\n"
    "  fun g[A: Any val](a: A): U8 =>\n"
    "    var x: U8\n"
    "    iftype A <: U8 then\n"
    "      None\n"
    "    elseif A <: U16 then\n"
    "      x = 2\n"
    "    else\n"
    "      x = 3\n"
    "    end\n"
    "    x";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, OuterVarAssignedInAllIftypeElseIfBranches)
{
  const char* src =
    "class H\n"
    "  fun g[A: Any val](a: A): U8 =>\n"
    "    var x: U8\n"
    "    iftype A <: U8 then\n"
    "      x = a\n"
    "    elseif A <: U16 then\n"
    "      x = 2\n"
    "    else\n"
    "      x = 3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakInWhileConditionLeavesVariableUndefinedAfterLoop)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    while (if c then break end; y = \"x\"; false) do None end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, AssignmentBeforeAndAfterBreakInWhileCondition)
{
  // y is defined at the break, so the later assignment doesn't matter.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    while (y = recover String end; if c then break end;"
    " y = recover String end; false) do None end\n"
    "    let t: String tag = y";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakWithValueInWhileConditionSkipsElse)
{
  // A break with a value doesn't run the else clause.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool): USize =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    while (if c then break USize(1) end; y = recover String end; false)"
    " do USize(0) else let t: String tag = y; USize(2) end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakInRepeatConditionReachesElse)
{
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    repeat None until (if c then break end; true) else"
    " keep = consume y end\n"
    "    let t: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ContinueInWhileConditionBeforeReassigningConsume)
{
  const char* src =
    "class iso C\n"
    "primitive P\n"
    "  fun apply(c: C) => None\n"
    "class H\n"
    "  fun f(b: Bool) =>\n"
    "    var c = C\n"
    "    while (P(consume c); if b then continue end; c = C; false) do\n"
    "      None\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'c' is consumed when the loop exits");
}

TEST_F(ReferTest, BreakInWhileConditionThenElseReassigns)
{
  // Every path to the code after the loop assigns y: the condition's end
  // runs the body, and the break runs the else clause.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    while (if c then break end; y = recover String end; false) do\n"
    "      None\n"
    "    else\n"
    "      y = recover String end\n"
    "    end\n"
    "    let t: String tag = y";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakWithValueInRepeatConditionAfterBodyContinue)
{
  // The body's continue reaches the condition before the body assigns y.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) ? =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    let r = repeat\n"
    "      if c then continue end\n"
    "      y = recover String end\n"
    "      USize(0)\n"
    "    until (if c then break USize(1) end; true) else error end\n"
    "    let t: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TwoBreaksInRepeatConditionReachElse)
{
  // The first break leaves before y is assigned.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(a: Bool, b: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    repeat None until\n"
    "      if a then break end\n"
    "      y = recover String end\n"
    "      if b then break end\n"
    "      true\n"
    "    else\n"
    "      let t: String tag = y\n"
    "    end\n"
    "    y = recover String end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, BreakInLambdaCaptureInWhileCondition)
{
  // A capture value runs where the lambda is written, so its break leaves the
  // loop before y is assigned.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    while\n"
    "      let f = {()(v: U8 = (if c then break end; U8(1))) => None}\n"
    "      y = recover String end\n"
    "      false\n"
    "    do\n"
    "      None\n"
    "    end\n"
    "    let t: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ContinueInRepeatConditionBeforeReassigningConsume)
{
  const char* src =
    "class iso C\n"
    "primitive P\n"
    "  fun apply(c: C) => None\n"
    "class H\n"
    "  fun f(b: Bool) =>\n"
    "    var c = C\n"
    "    repeat None until (P(consume c); if b then continue end; c = C; true)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'c' is consumed when the loop exits");
}

TEST_F(ReferTest, BreakInLambdaCaptureInRepeatBodyBeforeAssignment)
{
  // A capture value runs where the lambda is written, so its break leaves the
  // repeat before x is assigned.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var x: String\n"
    "    repeat\n"
    "      let f = {()(v: U8 = (if c then break end; U8(1))) => None}\n"
    "      x = \"a\"\n"
    "      break\n"
    "    until true end\n"
    "    x";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInWhileConditionInsideIf)
{
  // The if's merge must not turn x back into defined.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var x: String\n"
    "    if c then\n"
    "      let r = while (if c then break \"v\" end; false) do\n"
    "        x = \"a\"; \"b\"\n"
    "      else\n"
    "        x = \"c\"; \"d\"\n"
    "      end\n"
    "    else\n"
    "      x = \"e\"\n"
    "    end\n"
    "    x";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakInWhileConditionBeforeIfAssignsInsideIf)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var x: String\n"
    "    if c then\n"
    "      while (if c then break end; if c then x = \"a\" else x = \"b\" end;"
    " false) do None else None end\n"
    "    else\n"
    "      x = \"e\"\n"
    "    end\n"
    "    x";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInRepeatConditionAfterContinueInsideIf)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var x: String\n"
    "    if c then\n"
    "      let r = repeat\n"
    "        if c then continue end\n"
    "        x = \"a\"; \"b\"\n"
    "      until (if c then break \"v\" end; true) else x = \"e\"; \"d\" end\n"
    "    else\n"
    "      x = \"f\"\n"
    "    end\n"
    "    x";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, ConsumeThisInLoopIsConsumedWhenLoopExits)
{
  const char* src =
    "class C\n"
    "  fun iso f() =>\n"
    "    while true do\n"
    "      consume this\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "identifier 'this' is consumed when the loop exits");
}

TEST_F(ReferTest, ConsumeThisInConstructorRejected)
{
  for(const char* member : {
    "new create() => let x: C ref = consume this",
    "new create() => consume this",
    "new iso create() => consume tag this",
    "new val create() => (consume this)",
    "new create(b: Bool) ? => if b then consume this; error end",
    "new create(b: Bool) => let x: C ref = consume this; if b then return end",
    // The value of a capture and a field's initialiser are evaluated in the
    // constructor.
    "new create() => {()(x = consume this) => None}",
    "new create() => object let x: Any tag = consume this end"})
  {
    SCOPED_TRACE(member);
    TearDown();
    SetUp();

    std::string src = std::string("class C\n  ") + member;
    TEST_VERIFY_ERRORS_1(src.c_str(), "can't consume 'this' in a constructor");
  }
}

TEST_F(ReferTest, ConsumeThisOutsideConstructorAllowed)
{
  const char* src =
    "class C\n"
    "  var n: C2 iso = C2\n"
    "  new create() =>\n"
    // The `this` in these is that of the literals.
    "    {iso() => consume this} iso\n"
    "    object iso fun iso g() => consume this end\n"
    // This consumes a field.
    "    this.n = (consume this.n; C2)\n"
    "  fun iso f(): C iso^ => consume this\n"
    "  fun ref h() => consume this\n"
    "class C2";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeFieldPathBeforeBreakIsConsumedWhenLoopExits)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class C\n"
    "  var inner: Inner = Inner\n"
    "  fun ref f(b: Bool) =>\n"
    "    while true do\n"
    "      inner.c = (consume inner.c; if b then break end; 1)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "identifier 'inner.c' is consumed when the loop exits");
  DO(check_error_info(0, 7, 45, "'inner.c' is consumed here", 7, 18));
}

TEST_F(ReferTest, ConsumeFieldPathOfConditionLocalInLoopCondition)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    while (let i = Inner; i.c = consume i.c; false) do None end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeFieldPathOfLoopLocalBeforeBreakIsConsumedWhenLoopExits)
{
  // `x` can alias an object that outlives the loop.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      x.c = (consume x.c; if b then break end; 1)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'x.c' is consumed when the loop exits");
  DO(check_error_info(0, 7, 37, "'x.c' is consumed here", 7, 14));
}

TEST_F(ReferTest,
  ConsumeFieldPathOfLoopLocalBeforeContinueIsConsumedWhenLoopExits)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      x.c = (consume x.c; if b then continue end; 1)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'x.c' is consumed when the loop exits");
  DO(check_error_info(0, 7, 37, "'x.c' is consumed here", 7, 14));
}

TEST_F(ReferTest, ConsumeLoopLocalFieldBeforeBreakRestoredByThen)
{
  // The then clause runs while `x.c` is consumed.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      try\n"
    "        x.c = (consume x.c; if b then break end; 1)\n"
    "      then\n"
    "        x.c = 2\n"
    "      end\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'x.c' is consumed when the loop exits");
  DO(check_error_info(0, 8, 39, "'x.c' is consumed here", 8, 16));
}

TEST_F(ReferTest, ConsumeLoopLocalFieldBeforeContinueRestoredByThen)
{
  // The then clause runs while `x.c` is consumed.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      try\n"
    "        x.c = (consume x.c; if b then continue end; 1)\n"
    "      then\n"
    "        x.c = 2\n"
    "      end\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'x.c' is consumed when the loop exits");
  DO(check_error_info(0, 8, 39, "'x.c' is consumed here", 8, 16));
}

TEST_F(ReferTest,
  ConsumeFieldPathOfForLoopVariableBeforeBreakIsConsumedWhenLoopExits)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(xs: Array[Inner], b: Bool) =>\n"
    "    for x in xs.values() do\n"
    "      x.c = (consume x.c; if b then break end; 1)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'x.c' is consumed when the loop exits");
  DO(check_error_info(0, 6, 37, "'x.c' is consumed here", 6, 14));
}

TEST_F(ReferTest, ConsumeLoopLocalFieldInThenClauseBeforeBreak)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      try\n"
    "        if b then break end\n"
    "      then\n"
    "        try x.c = (consume x.c; if b then error end; 1) end\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "this error leaves the assignment to 'x.c' while 'x.c' is consumed",
    "identifier 'x.c' is consumed when the loop exits",
    "identifier 'x.c' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 10, 43, "the assignment to 'x.c' is here", 10, 17));
  DO(check_error_info(1, 8, 19, "'x.c' is consumed here", 10, 20));
  DO(check_error_info(2, 5, 5, "'x.c' is consumed here", 10, 20));
  DO(check_info_at("'x.c' is consumed here", 10, 20));
}

TEST_F(ReferTest, ConsumeThisFieldBeforeReturnInFun)
{
  const char* src =
    "class C\n"
    "  var c: U32 = 0\n"
    "  fun ref f(b: Bool) =>\n"
    "    c = (consume c; if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'c' while 'c' is consumed");
  DO(check_error_info(0, 4, 31, "the assignment to 'c' is here", 4, 7));
  DO(check_info_at("'c' is consumed here", 4, 10));
}

TEST_F(ReferTest, ConsumeThisFieldBeforeReturnInBe)
{
  const char* src =
    "actor A\n"
    "  var c: U32 = 0\n"
    "  be f(b: Bool) =>\n"
    "    this.c = (consume this.c; if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'c' while 'c' is consumed");
  DO(check_error_info(0, 4, 41, "the assignment to 'c' is here", 4, 12));
  DO(check_info_at("'c' is consumed here", 4, 15));
}

TEST_F(ReferTest, ConsumeThisFieldPathBeforeReturn)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class C\n"
    "  var inner: Inner = Inner\n"
    "  fun ref f(b: Bool) =>\n"
    "    inner.c = (consume inner.c; if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'inner.c' while 'inner.c'"
    " is consumed");
  DO(check_error_info(0, 6, 43, "the assignment to 'inner.c' is here", 6, 13));
  DO(check_info_at("'inner.c' is consumed here", 6, 16));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInFun)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 5, 35, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 12));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInConstructor)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class C\n"
    "  new create(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 5, 35, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 12));
}

TEST_F(ReferTest, ConsumeThisFieldPathBeforeReturnInConstructor)
{
  // The check that every field is defined covers `inner` but not `inner.c`.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class C\n"
    "  var inner: Inner\n"
    "  new create(b: Bool) =>\n"
    "    inner = Inner\n"
    "    inner.c = (consume inner.c; if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'inner.c' while 'inner.c'"
    " is consumed");
  DO(check_error_info(0, 7, 43, "the assignment to 'inner.c' is here", 7, 13));
  DO(check_info_at("'inner.c' is consumed here", 7, 16));
}

TEST_F(ReferTest, ConsumeThisFieldBeforeReturnInConstructorReportsOnce)
{
  const char* src =
    "class C\n"
    "  var c: U32\n"
    "  new create(b: Bool) =>\n"
    "    c = 0\n"
    "    c = (consume c; if b then return end; 1)";

  const char* errs[] = {
    "this return leaves the assignment to 'c' while 'c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 5, 31, "the assignment to 'c' is here", 5, 7));
  DO(check_info_at("'c' is consumed here", 5, 10));
}

TEST_F(ReferTest, ConsumeLocalFieldBeforeReturn)
{
  // `x` can alias an object that outlives the method.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    let x = i\n"
    "    x.c = (consume x.c; if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'x.c' while 'x.c' is consumed");
  DO(check_error_info(0, 6, 35, "the assignment to 'x.c' is here", 6, 9));
  DO(check_info_at("'x.c' is consumed here", 6, 12));
}

TEST_F(ReferTest, ConsumeParamFieldInReturnValue)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool): U32 =>\n"
    "    i.c = (if b then return consume i.c end; 1)\n"
    "    0";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 5, 22, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 29));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnRestoredByThen)
{
  // The then clause runs while `i.c` is consumed.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    try\n"
    "      i.c = (consume i.c; if b then return end; 1)\n"
    "    then\n"
    "      i.c = 2\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 6, 37, "the assignment to 'i.c' is here", 6, 11));
  DO(check_info_at("'i.c' is consumed here", 6, 14));
}

TEST_F(ReferTest, ContinueThroughThenClauseThatConsumesField)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive Use\n"
    "  fun apply(x: U32) => None\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool, c: Bool) =>\n"
    "    while b do\n"
    "      i.c = try\n"
    "        if b then continue end\n"
    "        if c then error end\n"
    "        1\n"
    "      else\n"
    "        1\n"
    "      then\n"
    "        Use(consume i.c)\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "identifier 'i.c' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 9, 19, "'i.c' is consumed here", 15, 13));
}

TEST_F(ReferTest, ContinueThroughThenClauseThatConsumesLoopLocalField)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive Use\n"
    "  fun apply(x: U32) => None\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool, c: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      x.c = try\n"
    "        if b then continue end\n"
    "        if c then error end\n"
    "        1\n"
    "      else\n"
    "        1\n"
    "      then\n"
    "        Use(consume x.c)\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "identifier 'x.c' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 10, 19, "'x.c' is consumed here", 16, 13));
}

TEST_F(ReferTest, ThenClauseThatConsumesFieldTwiceReportsOnce)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive Use\n"
    "  fun apply(x: U32) => None\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool, c: Bool) =>\n"
    "    i.c = try\n"
    "      if b then return end\n"
    "      if c then error end\n"
    "      1\n"
    "    else\n"
    "      1\n"
    "    then\n"
    "      if c then Use(consume i.c) else Use(consume i.c) end\n"
    "    end";

  // The two consumes are on different branches, so neither uses a consumed
  // field.
  const char* errs[] = {
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'i.c' while 'i.c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 7, 11, "the assignment to 'i.c' is here", 7, 9));
  DO(check_info_at("'i.c' is consumed here", 14, 21));
}

TEST_F(ReferTest, ConstructorReturnThroughThenClauseThatConsumesField)
{
  const char* src =
    "primitive Use\n"
    "  fun apply(x: U32) => None\n"
    "class C\n"
    "  var c: U32 = 0\n"
    "  new create(b: Bool, d: Bool) =>\n"
    "    c = try\n"
    "      if b then return end\n"
    "      if d then error end\n"
    "      1\n"
    "    else\n"
    "      1\n"
    "    then\n"
    "      Use(consume c)\n"
    "    end";

  const char* errs[] = {
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'c' while 'c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 6, 9, "the assignment to 'c' is here", 6, 7));
  DO(check_info_at("'c' is consumed here", 13, 11));
}

TEST_F(ReferTest, ConsumeParamFieldUnderAndBeforeReturn)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive Use\n"
    "  fun apply(x: U32) => None\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (b and (Use(consume i.c); true); if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 7, 54, "the assignment to 'i.c' is here", 7, 9));
  DO(check_info_at("'i.c' is consumed here", 7, 23));
}

TEST_F(ReferTest, ConsumeThisFieldInIfBranchBeforeReturn)
{
  const char* src =
    "class Cell\n"
    "primitive Sink\n"
    "  fun apply(c: Cell iso) => None\n"
    "class Holder\n"
    "  var c: Cell iso = recover Cell end\n"
    "  fun ref f(cond: Bool) =>\n"
    "    c = if cond then Sink(consume c); return else recover Cell end end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'c' while 'c' is consumed");
  DO(check_error_info(0, 7, 39, "the assignment to 'c' is here", 7, 7));
  DO(check_info_at("'c' is consumed here", 7, 27));
}

TEST_F(ReferTest, ParentWriteOrConsumeInFieldAssignmentRejected)
{
  // Writing the root or an intermediate field doesn't write the consumed
  // field: the object that `x.c` named before still has `c` consumed. After the
  // write, `x.c` names a field that isn't consumed, so the return, the break
  // and the error after it aren't errors. The last method consumes `x` before
  // it writes it, which is one mistake with one error, at the consume.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class Outer\n"
    "  var inner: Inner = Inner\n"
    "primitive P\n"
    "  fun f(i: Inner, j: Inner, b: Bool) =>\n"
    "    var x = i\n"
    "    x.c = (consume x.c; x = j; if b then return end; 1)\n"
    "  fun g(o: Outer, other: Inner, b: Bool) =>\n"
    "    o.inner.c = (consume o.inner.c; o.inner = other\n"
    "      if b then return end; 1)\n"
    "  fun h(i: Inner, j: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      var x = i\n"
    "      x.c = (consume x.c; x = j; if b then break end; 1)\n"
    "    end\n"
    "  fun d(i: Inner, j: Inner) ? =>\n"
    "    var x = i\n"
    "    x.c = (consume x.c; x = j; P.p()?; 1)\n"
    "  fun e(i: Inner, j: Inner, b: Bool) =>\n"
    "    var x = i\n"
    "    x.c = (consume x.c; let y = consume x; x = j\n"
    "      if b then return end; 1)\n"
    "  fun p() ? => error";

  const char* errs[] = {
    CANT_ASSIGN_PARENT("x", "x.c"),
    CANT_ASSIGN_PARENT("o.inner", "o.inner.c"),
    CANT_ASSIGN_PARENT("x", "x.c"),
    CANT_ASSIGN_PARENT("x", "x.c"),
    CANT_CONSUME_PARENT("x", "x.c"),
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 8, 25, "'x.c' is consumed here", 8, 12));
  DO(check_error_info(1, 10, 38, "'o.inner.c' is consumed here", 10, 18));
  DO(check_error_info(2, 15, 27, "'x.c' is consumed here", 15, 14));
  DO(check_error_info(3, 19, 25, "'x.c' is consumed here", 19, 12));
  DO(check_error_info(4, 22, 33, "'x.c' is consumed here", 22, 12));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInRecoverAndIftype)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; recover if b then return end end; 1)\n"
    "  fun g[A](i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; iftype A <: U8 then if b then return end end; 1)";

  const char* msg =
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed";
  const char* errs[] = {msg, msg, NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 5, 43, "the assignment to 'i.c' is here", 5, 9));
  DO(check_error_info(1, 7, 55, "the assignment to 'i.c' is here", 7, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 12));
}

TEST_F(ReferTest, ReturnInNestedConsumingAssignmentsReportsBoth)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, j: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; j.c = (consume j.c; if b then return end; 1); 1)";

  const char* errs[] = {
    CANT_USE("j.c", "i.c"),
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed",
    "this return leaves the assignment to 'j.c' while 'j.c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 5, 41, "'i.c' is consumed here", 5, 12));
  DO(check_error_info(1, 5, 55, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at(1, "'i.c' is consumed here", 5, 12));
  DO(check_error_info(2, 5, 55, "the assignment to 'j.c' is here", 5, 29));
}

TEST_F(ReferTest, ConsumeLambdaCaptureBeforeReturnInCaptureValueCompiles)
{
  // A capture is a field of the lambda's object, which doesn't exist until
  // every capture value has run.
  const char* src =
    "primitive P\n"
    "  fun f(b: Bool) =>\n"
    "    let l = {()(q: U32 = 0,\n"
    "      z: U32 = (q = (consume q; if b then return end; 1); 1)) => None}";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInLoopBody)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; while b do return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 5, 36, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 12));
}

TEST_F(ReferTest, ConstructorReturnThroughCleanupLeavingFieldReportsOnce)
{
  // A `with` cleanup and a try's empty then clause define no field, so each
  // return leaves the assignment with `c` consumed. The error is at the
  // `with`, whose dispose() call the return runs, and at the return in the
  // `try`, whose then clause does nothing.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  var c: U32 = 0\n"
    "  new create(b: Bool) =>\n"
    "    c = (consume c; with d = D do if b then return end end; 1)\n"
    "  new other(b: Bool) =>\n"
    "    c = (consume c; try if b then error end else return end; 1)";

  const char* errs[] = {
    "a return that passes through the dispose() call of this with leaves "
    "the assignment to 'c' while 'c' is consumed",
    "this return leaves the assignment to 'c' while 'c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 7, 21, "the assignment to 'c' is here", 7, 7));
  DO(check_error_info(1, 9, 50, "the assignment to 'c' is here", 9, 7));
  DO(check_info_at("'c' is consumed here", 7, 10));
  DO(check_info_at(
    "this return reaches the dispose() call with 'c' consumed", 7, 45));
}

TEST_F(ReferTest, ReturnErrorFramePointsAtFieldAssignment)
{
  // `let l = ...` is also an assignment, but it doesn't write `i.c`.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c\n"
    "      let l: U32 = if b then return else 1 end\n"
    "      l)";

  const char* errs[] =
    {"this return leaves the assignment to 'i.c' while 'i.c' is consumed",
     NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_NE((void*)NULL,
    strstr(e->frame->msg, "the assignment to 'i.c' is here"));
  EXPECT_EQ(5u, e->frame->line);
  EXPECT_EQ(9u, e->frame->pos);
  DO(check_error_info(0, 6, 30, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 12));
}

TEST_F(ReferTest, ReturnInTupleTargetBeforeConsumedField)
{
  // The right side runs before the left side, and the tuple targets run left
  // to right, so the return runs after the consume and before `i.c` is
  // written.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class K\n"
    "  var d: U32 = 0\n"
    "primitive G\n"
    "  fun apply(k: K): K => k\n"
    "primitive P\n"
    "  fun f(i: Inner, k: K, b: Bool) =>\n"
    "    (G(if b then return else k end).d, i.c) = (1, consume i.c)\n"
    "  fun g(i: Inner, k: K, b: Bool) =>\n"
    "    try\n"
    "      (G(if b then return else k end).d, i.c) = (1, consume i.c)\n"
    "    then\n"
    "      i.c = 2\n"
    "    end";

  const char* msg =
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed";
  const char* errs[] = {msg, msg, NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 9, 18, "the assignment to 'i.c' is here", 9, 45));
  DO(check_error_info(1, 12, 20, "the assignment to 'i.c' is here", 12, 47));
  DO(check_info_at("'i.c' is consumed here", 9, 51));
}

TEST_F(ReferTest, ReturnInTupleTargetAfterConsumedFieldCompiles)
{
  // `i.c` is written before the second target runs.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class K\n"
    "  var d: U32 = 0\n"
    "primitive G\n"
    "  fun apply(k: K): K => k\n"
    "primitive P\n"
    "  fun f(i: Inner, k: K, b: Bool) =>\n"
    "    (i.c, G(if b then return else k end).d) = (consume i.c, 1)";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeTwoFieldsBeforeReturnReportsBoth)
{
  const char* src =
    "class C\n"
    "  var c: U32 = 0\n"
    "  var n: U32 = 0\n"
    "  fun ref f(b: Bool) =>\n"
    "    (c, n) = (consume c, (consume n; if b then return end; 1))";

  const char* errs[] = {
    "this return leaves the assignment to 'c' while 'c' is consumed",
    "this return leaves the assignment to 'n' while 'n' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 5, 48, "the assignment to 'c' is here", 5, 12));
  DO(check_error_info(1, 5, 48, "the assignment to 'n' is here", 5, 12));
  DO(check_info_at("'c' is consumed here", 5, 15));
}

TEST_F(ReferTest, JumpThroughThenClauseThatConsumesAndRestoresFieldCompiles)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive Use\n"
    "  fun apply(x: U32): U32 => x\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool, c: Bool) =>\n"
    "    i.c = try\n"
    "      if b then return end\n"
    "      if c then error end\n"
    "      1\n"
    "    else\n"
    "      1\n"
    "    then\n"
    "      i.c = Use(consume i.c)\n"
    "    end\n"
    "  fun g(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      try\n"
    "        if b then break end\n"
    "      then\n"
    "        i.c = Use(consume i.c)\n"
    "      end\n"
    "    end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakThroughThenClauseThatConsumesThisField)
{
  const char* src =
    "primitive Use\n"
    "  fun apply(x: U32): U32 => x\n"
    "class C\n"
    "  var c: U32 = 0\n"
    "  fun ref f(b: Bool, d: Bool) =>\n"
    "    while b do\n"
    "      c = try\n"
    "        if b then break end\n"
    "        if d then error end\n"
    "        1\n"
    "      else\n"
    "        1\n"
    "      then\n"
    "        Use(consume c)\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "identifier 'c' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 8, 19, "'c' is consumed here", 14, 13));
}

TEST_F(ReferTest, ReturnThroughThenClauseThatConsumesField)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive Use\n"
    "  fun apply(x: U32) => None\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool, c: Bool) =>\n"
    "    i.c = try\n"
    "      if b then return end\n"
    "      if c then error end\n"
    "      1\n"
    "    else\n"
    "      1\n"
    "    then\n"
    "      Use(consume i.c)\n"
    "    end";

  const char* errs[] = {
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'i.c' while 'i.c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 7, 11, "the assignment to 'i.c' is here", 7, 9));
  DO(check_info_at("'i.c' is consumed here", 14, 11));
  // The return's own state doesn't have `i.c` consumed.
  EXPECT_FALSE(
    has_info("this return reaches the then clause with 'i.c' consumed"));
}

TEST_F(ReferTest, ReturnThroughThenClauseThatConsumesFieldRestoredByLaterThen)
{
  // The outer then clause runs while `i.c` is consumed.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive Use\n"
    "  fun apply(x: U32) => None\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool, c: Bool) =>\n"
    "    try\n"
    "      i.c = try\n"
    "        if b then return end\n"
    "        if c then error end\n"
    "        1\n"
    "      else\n"
    "        1\n"
    "      then\n"
    "        Use(consume i.c)\n"
    "      end\n"
    "    then\n"
    "      i.c = 2\n"
    "    end";

  const char* errs[] = {
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'i.c' while 'i.c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 8, 13, "the assignment to 'i.c' is here", 8, 11));
  DO(check_info_at("'i.c' is consumed here", 15, 13));
}

TEST_F(ReferTest, ConsumeTupleElementFieldBeforeReturn)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(pair: (Inner, U32), b: Bool) =>\n"
    "    pair._1.c = (consume pair._1.c; if b then return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'pair._1.c' while 'pair._1.c'"
    " is consumed");
  DO(check_error_info(0, 5, 47,
    "the assignment to 'pair._1.c' is here", 5, 15));
  DO(check_info_at("'pair._1.c' is consumed here", 5, 18));
}

TEST_F(ReferTest, JumpInBranchWithoutConsumeCompiles)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = if b then consume i.c; 1 else return end\n"
    "  fun g(i: Inner, b: Bool) =>\n"
    "    i.c = (if b then return end; consume i.c; 1)\n"
    "  fun h(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      x.c = if b then consume x.c; 1 else break end\n"
    "    end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeLocalFieldBeforeReturnThenRebindsRoot)
{
  // The then clause assigns to the field of another object.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i0: Inner, i1: Inner, b: Bool) =>\n"
    "    var x = i0\n"
    "    try\n"
    "      x.c = (consume x.c; if b then return end; 1)\n"
    "    then\n"
    "      x = i1\n"
    "      x.c = 2\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'x.c' while 'x.c' is consumed");
  DO(check_error_info(0, 7, 37, "the assignment to 'x.c' is here", 7, 11));
  DO(check_info_at("'x.c' is consumed here", 7, 14));
}

TEST_F(ReferTest, ConsumeParamFieldPathBeforeReturnThenReplacesIntermediate)
{
  // The then clause assigns to the field of another object.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class Outer\n"
    "  var inner: Inner = Inner\n"
    "primitive P\n"
    "  fun f(o: Outer, other: Inner, b: Bool) =>\n"
    "    try\n"
    "      o.inner.c = (consume o.inner.c; if b then return end; 1)\n"
    "    then\n"
    "      o.inner = other\n"
    "      o.inner.c = 2\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'o.inner.c' while 'o.inner.c'"
    " is consumed");
  DO(check_error_info(0, 8, 49,
    "the assignment to 'o.inner.c' is here", 8, 17));
  DO(check_info_at("'o.inner.c' is consumed here", 8, 20));
}

TEST_F(ReferTest, ConsumeThisFieldBeforeReturnInConstructorRestoredByThen)
{
  const char* src =
    "class C\n"
    "  var c: U32\n"
    "  new create(b: Bool) =>\n"
    "    c = 0\n"
    "    try\n"
    "      c = (consume c; if b then return end; 1)\n"
    "    then\n"
    "      c = 2\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'c' while 'c' is consumed");
  DO(check_error_info(0, 6, 33, "the assignment to 'c' is here", 6, 9));
  DO(check_info_at("'c' is consumed here", 6, 12));
}

TEST_F(ReferTest, ConsumeThisFieldBeforeReturnInConstructorNotRestoredByThen)
{
  const char* src =
    "class C\n"
    "  var c: U32\n"
    "  var d: U32 = 0\n"
    "  new create(b: Bool) =>\n"
    "    c = 0\n"
    "    try\n"
    "      c = (consume c; if b then return end; 1)\n"
    "    then\n"
    "      d = 2\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'c' while 'c' is consumed");
  DO(check_error_info(0, 7, 33, "the assignment to 'c' is here", 7, 9));
  DO(check_info_at("'c' is consumed here", 7, 12));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnNotRestoredByThen)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "  var d: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    try\n"
    "      i.c = (consume i.c; if b then return end; 1)\n"
    "    then\n"
    "      i.d = 2\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 7, 37, "the assignment to 'i.c' is here", 7, 11));
  DO(check_info_at("'i.c' is consumed here", 7, 14));
}

TEST_F(ReferTest, ReturnAfterFieldRestoredCompiles)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; 1)\n"
    "    if b then return end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInObjectFieldInit)
{
  // A return in a literal's field initialiser leaves `f`.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c\n"
    "      let o = object\n"
    "        var z: U32 = if b then return else 1 end\n"
    "      end\n"
    "      1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 7, 32, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 12));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInObjectFieldInitRestoredByThen)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    try\n"
    "      i.c = (consume i.c\n"
    "        let o = object\n"
    "          var z: U32 = if b then return else 1 end\n"
    "        end\n"
    "        1)\n"
    "    then\n"
    "      i.c = 2\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 8, 34, "the assignment to 'i.c' is here", 6, 11));
  DO(check_info_at("'i.c' is consumed here", 6, 14));
}

TEST_F(ReferTest, ConsumeObjectOwnFieldBeforeReturnInFieldInitCompiles)
{
  // The return leaves `f` before the literal exists, so no code can read `q`.
  const char* src =
    "primitive P\n"
    "  fun f(b: Bool) =>\n"
    "    let o = object\n"
    "      var q: U32 = 0\n"
    "      var z: U32 = (q = (consume q; if b then return end; 1); 1)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ConsumeObjectOwnFieldBeforeReturnInMethod)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let o = object\n"
    "      var q: U32 = 0\n"
    "      fun ref g(b: Bool) => q = (consume q; if b then return end; 1)\n"
    "    end";

  const char* errs[] =
    {"this return leaves the assignment to 'q' while 'q' is consumed", NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 5, 55, "the assignment to 'q' is here", 5, 31));
  DO(check_info_at("'q' is consumed here", 5, 34));
}

TEST_F(ReferTest, ConsumeObjectOwnFieldBeforeReturnInMethodRestoredByThen)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let o = object\n"
    "      var q: U32 = 0\n"
    "      fun ref g(b: Bool) =>\n"
    "        try\n"
    "          q = (consume q; if b then return end; 1)\n"
    "        then\n"
    "          q = 2\n"
    "        end\n"
    "    end";

  const char* errs[] =
    {"this return leaves the assignment to 'q' while 'q' is consumed", NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 7, 37, "the assignment to 'q' is here", 7, 13));
  DO(check_info_at("'q' is consumed here", 7, 16));
}

TEST_F(ReferTest, ConsumeObjectFieldPathBeforeReturnInFieldInit)
{
  // `q` can alias an object that outlives `f`.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    let o = object\n"
    "      var q: Inner = i\n"
    "      var z: U32 = (q.c = (consume q.c; if b then return end; 1); 1)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'q.c' while 'q.c' is consumed");
  DO(check_error_info(0, 7, 51, "the assignment to 'q.c' is here", 7, 25));
  DO(check_info_at("'q.c' is consumed here", 7, 28));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInLambdaCaptureValue)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c\n"
    "      let l = {()(z: U32 = if b then return else 1 end) => None}\n"
    "      1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 6, 38, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 12));
}

TEST_F(ReferTest, ConsumeThisFieldBeforeReturnInTupleAssign)
{
  const char* src =
    "class C\n"
    "  var c: U32 = 0\n"
    "  var n: U32 = 0\n"
    "  fun ref f(b: Bool) =>\n"
    "    (c, n) = (consume c; if b then return end; (1, 1))";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'c' while 'c' is consumed");
  DO(check_error_info(0, 5, 36, "the assignment to 'c' is here", 5, 12));
  DO(check_info_at("'c' is consumed here", 5, 15));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInMatchCase)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, x: (U32 | String)) =>\n"
    "    i.c = match x\n"
    "    | let u: U32 => consume i.c; return\n"
    "    else\n"
    "      1\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 6, 34, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 6, 21));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInTryElse)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; try if b then error end else return end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 5, 54, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at("'i.c' is consumed here", 5, 12));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInWith)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class D\n  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; with d = D do if b then return end end; 1)";

  TEST_VERIFY_ERRORS_1(src,
    "a return that passes through the dispose() call of this with leaves the "
    "assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 8, 25, "the assignment to 'i.c' is here", 8, 9));
  DO(check_info_at("'i.c' is consumed here", 8, 12));
  DO(check_info_at(
    "this return reaches the dispose() call with 'i.c' consumed", 8, 49));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInPartialApplication)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun g(a: U32, b: U32): U32 => a\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; let p = P~g(if b then return else 1 end); 1)";

  TEST_VERIFY_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 6, 47, "the assignment to 'i.c' is here", 6, 9));
  DO(check_info_at("'i.c' is consumed here", 6, 12));
}

TEST_F(ReferTest,
  ConsumeFieldPathOfRepeatLocalBeforeBreakIsConsumedWhenLoopExits)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    repeat\n"
    "      let x = i\n"
    "      x.c = (consume x.c; if b then break end; 1)\n"
    "    until b end";

  TEST_VERIFY_ERRORS_1(src, "identifier 'x.c' is consumed when the loop exits");
  DO(check_error_info(0, 7, 37, "'x.c' is consumed here", 7, 14));
}

TEST_F(ReferTest, ReturnFromLambdaBeforeFieldRestoredCompiles)
{
  // The lambda's return leaves the lambda, not `f`.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; let l = {()(b) => if b then return end}; 1)";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ConsumeParamFieldBeforeReturnInLambdaBody)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let l = {(i: Inner, b: Bool) =>\n"
    "      i.c = (consume i.c; if b then return end; 1)\n"
    "      None}";

  const char* errs[] =
    {"this return leaves the assignment to 'i.c' while 'i.c' is consumed",
     NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 6, 37, "the assignment to 'i.c' is here", 6, 11));
  DO(check_info_at("'i.c' is consumed here", 6, 14));
}

TEST_F(ReferTest, LoopCondDeclFieldConsumedAtContinue)
{
  // A continue in a loop condition leaves `o.f` consumed. `o` holds a fresh
  // object, but the compiler doesn't track what a local aliases, so it rejects
  // a field path through any local.
  const char* src =
    "class Inner\n"
    "class Outer\n"
    "  var f: Inner iso\n"
    "  new create() => f = recover Inner end\n"
    "class C\n"
    "  fun f1(c: Bool) =>\n"
    "    while\n"
    "      var o: Outer = Outer.create()\n"
    "      o.f = (\n"
    "        consume o.f\n"
    "        if c then continue end\n"
    "        recover Inner end\n"
    "      )\n"
    "      c\n"
    "    do\n"
    "      None\n"
    "    end\n"
    "  fun f2(c: Bool) =>\n"
    "    while\n"
    "      let o: Outer = Outer.create()\n"
    "      o.f = (\n"
    "        consume o.f\n"
    "        if c then continue end\n"
    "        recover Inner end\n"
    "      )\n"
    "      c\n"
    "    do\n"
    "      None\n"
    "    end\n"
    "  fun f3(c: Bool) =>\n"
    "    repeat\n"
    "      None\n"
    "    until\n"
    "      match Outer.create()\n"
    "      | let o: Outer =>\n"
    "        o.f = (\n"
    "          consume o.f\n"
    "          if c then continue end\n"
    "          recover Inner end\n"
    "        )\n"
    "      end\n"
    "      c\n"
    "    end";

  TEST_VERIFY_ERRORS_3(src,
    "identifier 'o.f' is consumed when the loop exits",
    "identifier 'o.f' is consumed when the loop exits",
    "identifier 'o.f' is consumed when the loop exits");
  DO(check_error_info(0, 11, 19, "'o.f' is consumed here", 10, 9));
  DO(check_error_info(1, 23, 19, "'o.f' is consumed here", 22, 9));
  DO(check_error_info(2, 38, 21, "'o.f' is consumed here", 37, 11));
}

TEST_F(ReferTest, BreakWithValueOnlyInRepeatConditionSkipsElse)
{
  // Only a break without a value runs the else clause, so None isn't part of
  // the loop's type.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var x: String\n"
    "    let r = repeat\n"
    "      x = \"a\"; \"b\"\n"
    "    until (if c then break \"v\" end; true) end\n"
    "    let z: String = r\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueInWhileBodySkipsLaterAssignment)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while true do\n"
    "      if c then break USize(1) end\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      y = \"e\"\n"
    "      USize(0)\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInRepeatBodySkipsLaterAssignment)
{
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    keep = consume y\n"
    "    let r = repeat\n"
    "      if c then break USize(1) end\n"
    "      y = recover String end\n"
    "      USize(0)\n"
    "    until true end\n"
    "    let t: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, BreakWithValueInWhileBodyAfterAssignment)
{
  // y is assigned before every break.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while true do\n"
    "      y = \"x\"\n"
    "      if c then break USize(1) end\n"
    "      break USize(0)\n"
    "    else\n"
    "      y = \"e\"\n"
    "      USize(0)\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueInWhileBodyInsideIf)
{
  // The if's merge must not turn y back into defined.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    if c then\n"
    "      let r = while true do\n"
    "        if c then break USize(1) end\n"
    "        y = \"x\"\n"
    "        break USize(0)\n"
    "      else\n"
    "        y = \"e\"\n"
    "        USize(0)\n"
    "      end\n"
    "    else\n"
    "      y = \"f\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInLoopBodyIgnoresLoopLocal)
{
  // A local declared in the body doesn't affect a later name outside.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool): String =>\n"
    "    let r = while true do\n"
    "      var z: String iso = recover String end\n"
    "      keep = consume z\n"
    "      if c then break USize(1) end\n"
    "      z = recover String end\n"
    "      break USize(0)\n"
    "    else\n"
    "      USize(0)\n"
    "    end\n"
    "    let z = \"later\"\n"
    "    z";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakWithValueInRepeatBodyAfterContinue)
{
  // y is assigned before both the continue and the break, and in the else
  // clause that a continue can reach.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      y = \"a\"\n"
    "      if c then continue end\n"
    "      if c then break USize(1) end\n"
    "      USize(0)\n"
    "    until true else\n"
    "      y = \"e\"\n"
    "      USize(9)\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueInInnerLoopBody)
{
  // The inner break leaves only the inner loop; the outer loop assigns y.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while true do\n"
    "      let i = while true do\n"
    "        if c then break USize(1) end\n"
    "        break USize(0)\n"
    "      else\n"
    "        USize(0)\n"
    "      end\n"
    "      y = \"a\"\n"
    "      break i\n"
    "    else\n"
    "      y = \"e\"\n"
    "      USize(0)\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueInWhileBodyKeepsConditionLocal)
{
  // x is declared in the condition, which is in the loop's own scope.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while (let x: Bool = c; x) do\n"
    "      if c then break \"b\" end\n"
    "      \"c\"\n"
    "    else\n"
    "      \"e\"\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueInWhileConditionKeepsConditionLocal)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while (let x: Bool = c; if c then break \"b\" end; x) do\n"
    "      \"c\"\n"
    "    else\n"
    "      \"e\"\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakInRepeatConditionIgnoresConditionLocal)
{
  // z is declared in the condition's own scope, not the loop's.
  const char* src =
    "class H\n"
    "  var keep: String val = \"\"\n"
    "  fun ref g(c: Bool): String =>\n"
    "    repeat\n"
    "      None\n"
    "    until\n"
    "      var z: String iso = recover String end\n"
    "      keep = consume z\n"
    "      if c then break end\n"
    "      z = recover String end\n"
    "      true\n"
    "    end\n"
    "    let z = \"later\"\n"
    "    z";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakWithValueInForBodySkipsLaterAssignment)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = for i in [as USize: 1; 2].values() do\n"
    "      if c then break i end\n"
    "      y = \"a\"\n"
    "      i\n"
    "    else\n"
    "      y = \"e\"\n"
    "      USize(0)\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInLambdaDefaultInLoopBody)
{
  // The break in the default argument leaves the loop before y is assigned.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while true do\n"
    "      let l = {()(q: USize = (if c then break USize(1) end; USize(2)))\n"
    "        : USize => q }\n"
    "      y = \"a\"\n"
    "      break l()\n"
    "    else\n"
    "      y = \"e\"\n"
    "      USize(0)\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueIsOnlyExitOfWhile)
{
  // #7260: the else clause returns, so only the break leaves the loop.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueIsOnlyExitOfWhileInPartialMethod)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String ? =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreaksWithValueAreOnlyExitsOfWhileAndAllAssign)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        y = \"a\"\n"
    "        break USize(1)\n"
    "      end\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreaksWithValueAreOnlyExitsOfWhileAndOneSkipsAssignment)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then break USize(1) end\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueIsOnlyExitOfWhileBeforeAssignment)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      break USize(0)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreaksWithValueAreOnlyExitsOfRepeatAndAllAssign)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if d then break end\n"
    "      if c then\n"
    "        y = \"a\"\n"
    "        break USize(1)\n"
    "      end\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    until true else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreaksWithValueAreOnlyExitsOfRepeatAndOneSkipsAssignment)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if d then break end\n"
    "      if c then break USize(1) end\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    until true else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueIsOnlyExitOfForBody)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = for i in [as USize: 1; 2].values() do\n"
    "      y = \"x\"\n"
    "      break i\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueIsOnlyExitOfWhileAfterAssigningConsumedAgain)
{
  // The statuses at the break replace the consumed status from before the loop.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String iso^ =>\n"
    "    var x: String iso = recover String end\n"
    "    let z = consume x\n"
    "    let r = while c do\n"
    "      x = recover String end\n"
    "      break USize(0)\n"
    "    else\n"
    "      return consume z\n"
    "    end\n"
    "    consume x";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakWithValueInInnerLoopIsNotOnlyExitOfOuterLoop)
{
  // The inner loop's else clause leaves the outer loop before y is assigned.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      let q = while c do\n"
    "        y = \"x\"\n"
    "        break USize(0)\n"
    "      else\n"
    "        break USize(7)\n"
    "      end\n"
    "      break q\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInConditionIsOnlyExitOfWhile)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while (if c then y = \"x\"; break USize(0) end; c) do\n"
    "      return \"b\"\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OnlyExitBreaksInWhileConditionAndOneSkipsAssignment)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r =\n"
    "      while\n"
    "        if d then break USize(1) end\n"
    "        if c then y = \"x\"; break USize(0) end\n"
    "        c\n"
    "      do\n"
    "        return \"b\"\n"
    "      else\n"
    "        return \"e\"\n"
    "      end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInConditionSkipsAssignmentBeforeBreakInBody)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while (if d then break USize(1) end; c) do\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreaksWithValueAreOnlyExitsOfWhileAndLastSkipsAssignment)
{
  // The break that skips the assignment comes after the one that makes it.
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        y = \"a\"\n"
    "        break USize(1)\n"
    "      end\n"
    "      break USize(0)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueIsOnlyExitOfForBodyAndOneSkipsAssignment)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = for i in [as USize: 1; 2].values() do\n"
    "      if c then break i end\n"
    "      y = \"x\"\n"
    "      break i\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, OnlyExitBreaksOfWhileAndOneSkipsAssigningConsumedAgain)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): USize =>\n"
    "    var x: String iso = recover String end\n"
    "    let z = consume x\n"
    "    let r = while c do\n"
    "      if d then break USize(1) end\n"
    "      x = recover String end\n"
    "      break USize(0)\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "    let t: String tag = x\n"
    "    r";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, OnlyExitBreaksOfRepeatAfterAssigningConsumedAgain)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String iso^ =>\n"
    "    var x: String iso = recover String end\n"
    "    let z = consume x\n"
    "    let r = repeat\n"
    "      if d then break end\n"
    "      if c then\n"
    "        x = recover String end\n"
    "        break USize(1)\n"
    "      end\n"
    "      x = recover String end\n"
    "      break USize(0)\n"
    "    until true else\n"
    "      return consume z\n"
    "    end\n"
    "    consume x";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakWithValueIsOnlyExitOfWhileAssignsField)
{
  const char* src =
    "class H\n"
    "  var f: String\n"
    "  new create(c: Bool) ? =>\n"
    "    let r = while c do\n"
    "      f = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    let z: String = f";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OnlyExitBreaksOfWhileAndOneSkipsAssigningField)
{
  const char* src =
    "class H\n"
    "  var f: String\n"
    "  new create(c: Bool, d: Bool) ? =>\n"
    "    let r = while c do\n"
    "      if d then break USize(1) end\n"
    "      f = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    let z: String = f";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInInnerLoopElseAssignsBeforeLeavingOuterLoop)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      let q = while c do\n"
    "        y = \"x\"\n"
    "        break USize(0)\n"
    "      else\n"
    "        y = \"i\"\n"
    "        break USize(7)\n"
    "      end\n"
    "      break q\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OnlyExitBreakInRepeatConditionAfterContinueSkipsAssignment)
{
  // The continue reaches the break in the condition before y is assigned.
  const char* src =
    "class H\n"
    "  fun g(d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if d then continue end\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    until (if d then break USize(1) end; false) else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueIsOnlyExitOfWhileInFieldInitialiser)
{
  const char* src =
    "class H\n"
    "  let n: USize =\n"
    "    (var y: USize\n"
    "    let r = while true do\n"
    "      y = 1\n"
    "      break USize(0)\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    y)\n"
    "  new create() ? => None";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OnlyExitBreaksOfWhileInFieldInitialiserAndOneSkipsAssignment)
{
  const char* src =
    "class H\n"
    "  let d: Bool = true\n"
    "  let n: USize =\n"
    "    (var y: USize\n"
    "    let r = while true do\n"
    "      if d then break USize(1) end\n"
    "      y = 1\n"
    "      break USize(0)\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    y)\n"
    "  new create() ? => None";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInWhileWhoseBodyReachesItsEndLeavesVarUndefined)
{
  // When the body reaches its end and the condition becomes false, the loop
  // exits directly past the loop without running else.
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        y = \"x\"\n"
    "        break USize(0)\n"
    "      end\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInForWhoseBodyReachesItsEndLeavesVarUndefined)
{
  const char* src =
    "class H\n"
    "  fun g(a: Array[String] box, c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = for s in a.values() do\n"
    "      if c then\n"
    "        y = s\n"
    "        break USize(0)\n"
    "      end\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInWhileWithElseContinueIsOnlyExit)
{
  // Every path through the body jumps (break or continue), so a false
  // condition always enters the jumping else clause.
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        y = \"x\"\n"
    "        break USize(0)\n"
    "      else\n"
    "        continue\n"
    "      end\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueInForWithElseContinueIsOnlyExit)
{
  const char* src =
    "class H\n"
    "  fun g(a: Array[String] box, c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = for s in a.values() do\n"
    "      if c then\n"
    "        y = s\n"
    "        break USize(0)\n"
    "      else\n"
    "        continue\n"
    "      end\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueInWhileWithValuelessBreakIsOnlyExit)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        y = \"x\"\n"
    "        break USize(0)\n"
    "      else\n"
    "        break\n"
    "      end\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueAndFallthroughBodyBothAssignDefinesAfterLoop)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        y = \"a\"\n"
    "        break USize(0)\n"
    "      end\n"
    "      y = \"b\"\n"
    "      USize(1)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakWithValueInWhileSkipsAssignmentAtEndOfBody)
{
  // y is assigned after the break leaves the loop.
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then break USize(0) end\n"
    "      y = \"x\"\n"
    "      USize(1)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest,
  BreakWithValueInWhileWithBodyEndAssignAndOneBreakSkipsAssignment)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        y = \"x\"\n"
    "        break USize(0)\n"
    "      end\n"
    "      if c then break USize(1) end\n"
    "      y = \"end\"\n"
    "      USize(2)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakWithValueInWhileWhoseElseReachesItsEndNeedsElseToAssign)
{
  // The body always jumps away, so only the else clause leaves y undefined.
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        y = \"x\"\n"
    "        break USize(0)\n"
    "      else\n"
    "        continue\n"
    "      end\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest,
  BreakWithValueInWhileConditionWithFallthroughBodyLeavesVarUndefined)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    var y: String\n"
    "    let r = while\n"
    "      if c then y = \"x\"; break USize(0) end\n"
    "      d\n"
    "    do\n"
    "      USize(1)\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest,
  BreakWithValueInWhileWithFallthroughBodyDoesNotRestoreConsumedVar)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class H\n"
    "  fun g(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        k = K\n"
    "        break USize(0)\n"
    "      end\n"
    "    else\n"
    "      return\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, BreakWithValueInWhileWithFallthroughBodyLeavesFieldUndefined)
{
  const char* src =
    "class H\n"
    "  var f: String\n"
    "  new create(c: Bool, d: Bool) ? =>\n"
    "    let r = while c do\n"
    "      if d then\n"
    "        f = \"x\"\n"
    "        break USize(0)\n"
    "      end\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    let z: String = f";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, UninitializedWhileConditionVarFallthroughWithJumpingElse)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool, d: Bool): U8 =>\n"
    "    while var x: U8; c do\n"
    "      if d then\n"
    "        x = 1\n"
    "        break x\n"
    "      end\n"
    "      0\n"
    "    else\n"
    "      return 0\n"
    "    end";

  const char* errs[] = {
    "Local variable x is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, TryElseSeesConsumeBeforeErrorOnBranch)
{
  // #7062: a consume on a branch that leaves the body by error reaches else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      if c then\n"
    "        Sink(consume x)\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryElseSeesConsumeBeforeErrorInMatchCase)
{
  // #7062: the same with a match case instead of an if.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      match c\n"
    "      | true =>\n"
    "        Sink(consume x)\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryThenSeesConsumeBeforeReturn)
{
  // #7062: a consume on a branch that leaves the body by return reaches then.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(x: C, c: Bool) =>\n"
    "    try\n"
    "      if c then\n"
    "        Sink(consume x)\n"
    "        return\n"
    "      end\n"
    "    then\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryElseIgnoresConsumeBeforeReturn)
{
  // A consume on a branch that returns before every error point doesn't reach
  // else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      if c then\n"
    "        Sink(consume x)\n"
    "        return\n"
    "      end\n"
    "      Q()?\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TryRecoveryPatternOutsideLoop)
{
  // Outside a loop, else can assign again a local that the body consumed.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    var x = C\n"
    "    try\n"
    "      Sink(consume x)\n"
    "      Q()?\n"
    "      x = C\n"
    "    else\n"
    "      x = C\n"
    "    end\n"
    "    x.touch()\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TryRecoveryPatternWithIfOutsideLoop)
{
  // The recovery pattern with the error on a branch.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x = C\n"
    "    try\n"
    "      if c then\n"
    "        Sink(consume x)\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      x = C\n"
    "    end\n"
    "    x.touch()\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TryRecoveryPatternInsideLoop)
{
  // In a loop, else can assign again a local that the body consumed.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x = C\n"
    "    while c do\n"
    "      try\n"
    "        x = P(consume x)?\n"
    "      else\n"
    "        x = C\n"
    "      end\n"
    "    end\n"
    "primitive P\n"
    "  fun apply(c: C): C^ ? => error\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TryErrorFromInnerElseReachesOuterElse)
{
  // An error raised in an inner try's else clause reaches the outer else
  // clause with the inner else clause's consume.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      try\n"
    "        Q()?\n"
    "      else\n"
    "        Sink(consume x)\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryErrorThroughInnerThenReachesOuterElse)
{
  // An error raised in an inner else clause runs the inner then clause before
  // it reaches the outer else clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      try\n"
    "        Q()?\n"
    "      else\n"
    "        error\n"
    "      then\n"
    "        Sink(consume x)\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryReturnThroughInnerThenReachesOuterThen)
{
  // A return runs the inner then clause before it reaches the outer then
  // clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x = C\n"
    "    try\n"
    "      try\n"
    "        if c then return end\n"
    "      then\n"
    "        Sink(consume x)\n"
    "      end\n"
    "      x = C\n"
    "    then\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryElseErrorBeforeReassignment)
{
  // An error point between a consume and the reassignment reaches else with
  // the local consumed.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    var x = C\n"
    "    try\n"
    "      Sink(consume x)\n"
    "      Q()?\n"
    "      x = C\n"
    "      Q()?\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryElseErrorAfterReassignment)
{
  // An error point after the reassignment reaches else with the local
  // defined.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    var x = C\n"
    "    try\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "      x = C\n"
    "      Q()?\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TryElseTwoErrorPointsWorstStatus)
{
  // Of two error points, the one with the local consumed decides else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    var x = C\n"
    "    try\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "      Q()?\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryThenWithoutElseSeesBreakConsume)
{
  // #7062: a loop local consumed before a break reaches the then clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      let x = C\n"
    "      try\n"
    "        if c then\n"
    "          Sink(consume x)\n"
    "          break\n"
    "        end\n"
    "      then\n"
    "        x.touch()\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryThenSeesConsumeBeforeContinue)
{
  // #7062: a loop local consumed before a continue reaches the then clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      let x = C\n"
    "      try\n"
    "        if c then\n"
    "          Sink(consume x)\n"
    "          continue\n"
    "        end\n"
    "      then\n"
    "        x.touch()\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, BreakThroughConsumingThen)
{
  // #7234: a break runs a then clause that consumes a local from outside the
  // loop.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var y = C\n"
    "    while true do\n"
    "      try\n"
    "        Q()?\n"
    "        if c then break end\n"
    "      then\n"
    "        Sink(consume y)\n"
    "      end\n"
    "      y = C\n"
    "    end\n"
    "    y.touch()\n";

  TEST_VERIFY_ERRORS_2(src,
    "identifier 'y' is consumed when the loop exits",
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ContinueThroughConsumingThen)
{
  // #7234: a continue runs a then clause that consumes a local from outside
  // the loop.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var y = C\n"
    "    while c do\n"
    "      try\n"
    "        Q()?\n"
    "        if c then continue end\n"
    "      then\n"
    "        Sink(consume y)\n"
    "      end\n"
    "      y = C\n"
    "    end\n"
    "    y.touch()\n";

  TEST_VERIFY_ERRORS_2(src,
    "identifier 'y' is consumed when the loop exits",
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ConditionBreakThroughConsumingThen)
{
  // #7234: a break in a loop's condition runs a then clause that consumes a
  // local from outside the loop.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var y = C\n"
    "    while (try if c then break end then Sink(consume y) end; y = C; c) do\n"
    "      None\n"
    "    end\n"
    "    y.touch()\n";

  TEST_VERIFY_ERRORS_2(src,
    "identifier 'y' is consumed when the loop exits",
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ValueBreakThenDefinesLocal)
{
  // #7234: an assignment in a then clause counts on the path of a break that
  // runs it.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var y: String\n"
    "    let r = while true do\n"
    "      try\n"
    "        if c then break U8(1) end\n"
    "        y = \"a\"\n"
    "        error\n"
    "      then\n"
    "        y = \"t\"\n"
    "      end\n"
    "      break U8(0)\n"
    "    else\n"
    "      y = \"e\"\n"
    "      U8(0)\n"
    "    end\n"
    "    Use(y)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ConditionBreakThenDefinesLocal)
{
  // #7234: a break in a loop's condition carries the then clause's
  // assignment to the else clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var y: String\n"
    "    while (try if c then break end then y = \"t\" end; c) do\n"
    "      None\n"
    "    else\n"
    "      Use(y)\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakFromLoopElseRunsThen)
{
  // #7063: a break in an inner loop's else clause runs the then clause of the
  // try around the inner loop.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      let x = C\n"
    "      try\n"
    "        while false do None else\n"
    "          Sink(consume x)\n"
    "          break\n"
    "        end\n"
    "      then\n"
    "        x.touch()\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryElseLocalReusesBodyLocalName)
{
  // A local in else that reuses the name of a body local consumed before an
  // error point is a different local.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    try\n"
    "      let x = C\n"
    "      Sink(consume x)\n"
    "      Q()?\n"
    "    else\n"
    "      let x = C\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TryThenLocalReusesBodyLocalName)
{
  // A local in then that reuses the name of a body local consumed before a
  // return is a different local.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    try\n"
    "      let x = C\n"
    "      if c then\n"
    "        Sink(consume x)\n"
    "        return\n"
    "      end\n"
    "    then\n"
    "      let x = C\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TryLocalAfterTryReusesBodyLocalName)
{
  // A local after the try that reuses the name of a consumed body local is a
  // different local.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    try\n"
    "      let x = C\n"
    "      Sink(consume x)\n"
    "      Q()?\n"
    "    end\n"
    "    let x = C\n"
    "    x.touch()\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConditionBreakThenConsumesConditionLocal)
{
  // A while loop's condition local belongs to the loop, so a then clause on a
  // condition break may consume it.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while (let z = C; try if c then break end then Sink(consume z) end; c) do\n"
    "      None\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ConsumeThisAtErrorPointReachesElse)
{
  // `this` consumed by a partial call's argument reaches else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class iso K\n"
    "  var x: U32 = 0\n"
    "  fun iso f(): (K iso^ | None) =>\n"
    "    try\n"
    "      KP(consume this)?\n"
    "    else\n"
    "      Use(x)\n"
    "      None\n"
    "    end\n"
    "primitive KP\n"
    "  fun apply(k: K) ? => error\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed 'this' in an expression");
}

TEST_F(ReferTest, ConsumeThisBeforeReturnReachesThen)
{
  // `this` consumed by a return reaches the then clause that the return runs.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class iso K\n"
    "  var x: U32 = 0\n"
    "  fun iso f(c: Bool): (K iso^ | None) =>\n"
    "    try\n"
    "      if c then return consume this end\n"
    "    then\n"
    "      Use(x)\n"
    "    end\n"
    "    None\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed 'this' in an expression");
}

TEST_F(ReferTest, FieldPathRootDeclaredInLoopBodyConsumedAtBreak)
{
  // `inner` holds a fresh object, but the compiler doesn't track what a local
  // aliases, so it rejects a field path through any local.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class Inner\n"
    "  var c: U32 = 0\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      let r = while true do\n"
    "        let inner = Inner\n"
    "        inner.c = (consume inner.c; if c then break U32(1) end; 1)\n"
    "        U32(0)\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "identifier 'inner.c' is consumed when the loop exits");
  DO(check_error_info(0, 16, 47, "'inner.c' is consumed here", 16, 20));
}

TEST_F(ReferTest, ConstructorReturnThroughThenDefinesField)
{
  // A then clause that a constructor's return runs can define a field.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class K\n"
    "  var f: U32\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then return end\n"
    "    then\n"
    "      f = 1\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ConstructorReturnThroughThenLeavesFieldUndefined)
{
  // A return still needs every field defined after the then clauses it runs.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class K\n"
    "  var f: U32\n"
    "  var g: U32\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then return end\n"
    "    then\n"
    "      g = 1\n"
    "    end\n"
    "    f = 2\n";

  TEST_VERIFY_ERRORS_1(src,
    "all fields must be defined before constructor returns");
}

TEST_F(ReferTest, LetFieldAssignedBeforeErrorAndInElse)
{
  // A let field assigned on every path to else can't be assigned again there.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class K\n"
    "  let f: U32\n"
    "  new create() =>\n"
    "    try\n"
    "      f = 1\n"
    "      Q()?\n"
    "    else\n"
    "      f = 2\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(ReferTest, ThenConditionalAssignmentKeepsFallThroughDefinition)
{
  // A then clause that assigns a local on one branch keeps the definition
  // from the body's end, even when a return reaches the then clause first.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool): U32 =>\n"
    "    var y: U32\n"
    "    try\n"
    "      if c then return 1 end\n"
    "      y = 1\n"
    "      Q()?\n"
    "    else\n"
    "      y = 3\n"
    "    then\n"
    "      if c then y = 2 end\n"
    "    end\n"
    "    y\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatConditionErrorAfterContinueSkipsDefinition)
{
  // A continue that skips the body's assignment reaches the repeat condition's
  // error point with the local undefined.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      x = 1\n"
    "    until (try Q()?; true else Use(x); true end) end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, ErrorPointAsReachesElse)
{
  // An `as` is an error point.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(y: (C | None)) =>\n"
    "    let x = C\n"
    "    try\n"
    "      Sink(consume x)\n"
    "      y as C\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ErrorPointInLambdaCaptureValue)
{
  // A partial call in a lambda's capture value is an error point.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "primitive Q2\n"
    "  fun apply(): U32 ? => error\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      Sink(consume x)\n"
    "      let l = {()(v: U32 = Q2()?): U32 => v}\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ErrorPointInObjectFieldInitialiser)
{
  // A partial call in an object literal's field initialiser is an error point.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "primitive Q2\n"
    "  fun apply(): U32 ? => error\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      Sink(consume x)\n"
    "      let o = object let v: U32 = Q2()? end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, PartialCallInObjectLiteralMethodIsNotAnErrorPoint)
{
  // An object literal's method runs when something calls it, so an error from
  // a partial call in it can't reach else. Only the first `Q()?` can, and `x`
  // isn't consumed there.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "      let o = object fun g() ? => Q()? end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, AsInObjectLiteralMethodIsNotAnErrorPoint)
{
  // An error from an `as` in an object literal's method can't reach else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "      let o = object fun g(a: Any val): Q ? => a as Q end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, PartialCallInLambdaBodyIsNotAnErrorPoint)
{
  // A lambda's body runs when something calls the lambda, so an error from a
  // partial call in it can't reach else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "      let l = {() ? => Q()?}\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, AsInLambdaBodyIsNotAnErrorPoint)
{
  // An error from an `as` in a lambda's body can't reach else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "      let l = {(a: Any val): Q ? => a as Q}\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, LambdaBodyInObjectFieldInitialiserIsNotAnErrorPoint)
{
  // A field initialiser runs where the object literal is written, but the body
  // of a lambda in it doesn't.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "      let o = object let h: {() ?} val = {() ? => Q()?} end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, LambdaBodyInLambdaCaptureValueIsNotAnErrorPoint)
{
  // A capture value runs where the lambda is written, but the body of a lambda
  // in it doesn't.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "      let l = {()(h: {() ?} val = {() ? => Q()?}) => None}\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, PartialCallConsumingArgumentReachesElse)
{
  // A partial call raises its error after its arguments consume.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      P(consume x)?\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n"
    "primitive P\n"
    "  fun apply(c: C) ? => error\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, PartialCallSameExpressionReachesElse)
{
  // An error raised before an assignment finishes leaves its consume in place.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    var x = C\n"
    "    try\n"
    "      x = P(consume x)?\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n"
    "primitive P\n"
    "  fun apply(c: C): C^ ? => error\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ReturnInSameExpressionReachesThen)
{
  // A return inside an assignment leaves its consume in place.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x = C\n"
    "    try\n"
    "      x = if c then Sink(consume x); return else consume x end\n"
    "    then\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ConditionBreakLeavesTryThenDefines)
{
  // A break in a loop's condition that leaves a try runs its then clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var y: String\n"
    "    while (try if c then break end then y = \"t\" end; c) do\n"
    "      None\n"
    "    else\n"
    "      Use(y)\n"
    "    end\n"
    "    Use(y)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakThroughConsumingThenLocalInIfInLoop)
{
  // A local declared in an if inside the loop body may be consumed by a then
  // clause that a break runs.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      if c then\n"
    "        let x = C\n"
    "        try\n"
    "          if c then break end\n"
    "        then\n"
    "          Sink(consume x)\n"
    "        end\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BreakThroughConsumingThenLocalBeforeLoop)
{
  // A local declared before the loop can't be consumed by a then clause that a
  // break runs.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x = C\n"
    "    while c do\n"
    "      if c then\n"
    "        try\n"
    "          if c then break end\n"
    "        then\n"
    "          Sink(consume x)\n"
    "        end\n"
    "        x = C\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src, "identifier 'x' is consumed when the loop exits");
}

TEST_F(ReferTest, TryThenSeesConsumeAfterLastErrorPoint)
{
  // The then clause also runs when the body ends without an error, and x is
  // consumed on that path.
  const char* src =
    "class iso K\n"
    "primitive S\n"
    "  fun apply(k: K iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let x: K iso = K\n"
    "    try\n"
    "      if c then error end\n"
    "      S(consume x)\n"
    "    then\n"
    "      S(consume x)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_at(0, 11, 17));
}

TEST_F(ReferTest, TryInAssignedValueReassignsTargetAfterErrorRejected)
{
  // The error skips the inner assignment. The outer one stores only after its
  // whole value has run, so x is still consumed at the second consume.
  const char* src =
    "class iso K\n"
    "primitive S\n"
    "  fun apply(k: K iso) => None\n"
    "  fun part() ? => error\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    var x: K iso = K\n"
    "    x = (\n"
    "      try\n"
    "        S(consume x)\n"
    "        S.part()?\n"
    "        x = K\n"
    "      end\n"
    "      S(consume x)\n"
    "      K)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_at(0, 14, 17));
}

TEST_F(ReferTest, TryConsumeBesideSameNameOnLeftSideRejected)
{
  // The left side of each first assignment in a try has the name x in it, but
  // the assignment doesn't store to the local x. The error then skips x = K, so
  // x is still consumed after the try.
  const char* src =
    "class iso K\n"
    "class E\n"
    "  var y: K iso = K\n"
    "class D\n"
    "  var x: K iso = K\n"
    "primitive P\n"
    "  fun part(): U32 ? => error\n"
    "  fun eat(k: K iso): E => E\n"
    "  fun get(x: U32): E => E\n"
    "  fun field(d: D) =>\n"
    "    var x: K iso = K\n"
    "    try d.x = consume x; part()?; x = K end\n"
    "    eat(consume x)\n"
    "  fun named_argument() =>\n"
    "    var x: K iso = K\n"
    "    try get(where x = 1).y = consume x; part()?; x = K end\n"
    "    eat(consume x)\n"
    "  fun argument() =>\n"
    "    var x: K iso = K\n"
    "    try eat(consume x).y = K; part()?; x = K end\n"
    "    eat(consume x)\n"
    "  fun tuple(d: D) =>\n"
    "    var x: K iso = K\n"
    "    var n: U32 = 0\n"
    "    try (d.x, n) = (consume x, 1); part()?; x = K end\n"
    "    eat(consume x)";

  const char* err = "can't use a consumed local or field in an expression";
  const char* errs[] = {err, err, err, err, NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_at(0, 13, 17));
  DO(check_error_at(1, 17, 17));
  DO(check_error_at(2, 21, 17));
  DO(check_error_at(3, 26, 17));
}

TEST_F(ReferTest, TryPartialCallInAssignmentWithConsumeCompiles)
{
  // A partial call in an assignment that consumes x is allowed, because nothing
  // uses x while it's consumed.
  const char* src =
    "class iso K\n"
    "class E\n"
    "  var y: K iso = K\n"
    "class D\n"
    "  var x: K iso = K\n"
    "primitive P\n"
    "  fun part(): U32 ? => error\n"
    "  fun eat(k: K iso): E => E\n"
    "  fun make(k: K iso): K iso^ ? => error\n"
    "  fun field(d: D) =>\n"
    "    let x: K iso = K\n"
    "    try d.x = (part()?; consume x) end\n"
    "  fun argument() =>\n"
    "    let x: K iso = K\n"
    "    try eat(consume x).y = (part()?; K) end\n"
    "  fun target() =>\n"
    "    var x: K iso = K\n"
    "    x = (try make(consume x)? else K end)";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ThenReassignmentVisibleAfterTry)
{
  // An assignment in then is visible after the try.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    var x = C\n"
    "    try\n"
    "      Sink(consume x)\n"
    "      Q()?\n"
    "    then\n"
    "      x = C\n"
    "    end\n"
    "    x.touch()\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ReturnConsumeInTryThenUseAfter)
{
  // A consume on a branch that returns from a try doesn't reach the code after
  // the try.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool): C^ =>\n"
    "    let x = C\n"
    "    try\n"
    "      Q()?\n"
    "      if c then\n"
    "        return consume x\n"
    "      end\n"
    "    end\n"
    "    consume x\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, ForLoopInTry)
{
  // A for loop in a try body: its own try catches next's error.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(a: Array[U8]) =>\n"
    "    let x = C\n"
    "    try\n"
    "      for v in a.values() do None end\n"
    "      Q()?\n"
    "      Sink(consume x)\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, WithInTryConsumeBeforeError)
{
  // A consume in a with block reaches else through an error after it.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class H\n"
    "  fun f() =>\n"
    "    let x = C\n"
    "    try\n"
    "      with d = D do\n"
    "        Sink(consume x)\n"
    "        Q()?\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, EnclosingIfAroundTryConsumeOnReturn)
{
  // A try inside an if: a return branch's consume doesn't reach else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    if c then\n"
    "      try\n"
    "        if c then\n"
    "          Sink(consume x)\n"
    "          return\n"
    "        end\n"
    "        Q()?\n"
    "      else\n"
    "        x.touch()\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, BodyLocalConsumedThenValueAndConditionBreaks)
{
  // A body local consumed before a value break and read in then: rejected;
  // a condition break with a then that reads its own local: accepted.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let r = while (try if c then break end then None; c end; c) do\n"
    "      let x = C\n"
    "      try\n"
    "        if c then\n"
    "          Sink(consume x)\n"
    "          break U8(1)\n"
    "        end\n"
    "      then\n"
    "        x.touch()\n"
    "      end\n"
    "      U8(0)\n"
    "    else\n"
    "      U8(2)\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryInLoopElseClause)
{
  // A try in a loop's else clause sees a break's consume in its then clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      while c do\n"
    "        None\n"
    "      else\n"
    "        let x = C\n"
    "        try\n"
    "          if c then\n"
    "            Sink(consume x)\n"
    "            break\n"
    "          end\n"
    "        then\n"
    "          x.touch()\n"
    "        end\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TryBetweenLoops)
{
  // A try between two loops sees the inner loop's else-clause break.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      let x = C\n"
    "      try\n"
    "        while c do\n"
    "          None\n"
    "        else\n"
    "          Sink(consume x)\n"
    "          break\n"
    "        end\n"
    "      then\n"
    "        x.touch()\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, LocalDeclaredAndConsumedInCrossedThenThenBreak)
{
  // A local declared and consumed in a then clause that a break runs belongs
  // to that clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      try\n"
    "        if c then break end\n"
    "      then\n"
    "        let z = C\n"
    "        Sink(consume z)\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, RepeatConditionLocalReadInElseThenReusedAfterLoop)
{
  // A condition local read in a try's else clause, and a later local with
  // the same name after the loop.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool, a: Array[U8]) =>\n"
    "    var n: USize = 0\n"
    "    repeat\n"
    "      n = n + 1\n"
    "      if c then continue end\n"
    "    until\n"
    "      let z: String = \"a\"\n"
    "      try a(n)?; n > 2 else Use(z); true end\n"
    "    end\n"
    "    let z: String = \"q\"\n"
    "    Use(z)\n";

  TEST_COMPILE(src);
}

TEST_F(ReferTest, NestedRepeatConditionLocalReadInInnerElse)
{
  // A local of the outer repeat's condition read in a try's else clause in
  // the inner repeat's condition.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool, a: Array[U8]) =>\n"
    "    var n: USize = 0\n"
    "    var m: USize = 0\n"
    "    repeat\n"
    "      n = n + 1\n"
    "      if c then continue end\n"
    "    until\n"
    "      let z: String = \"a\"\n"
    "      repeat\n"
    "        m = m + 1\n"
    "        if c then continue end\n"
    "      until\n"
    "        try a(m)?; m > 2 else Use(z); true end\n"
    "      end\n"
    "      n > 2\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(ReferTest, RepeatConditionBodyAssignsBeforeContinue)
{
  // The body assigns x before its continue.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x: String\n"
    "    repeat\n"
    "      x = \"a\"\n"
    "      if c then continue end\n"
    "    until (try Q()?; c else Use(x); true end) end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatConditionBodyReassignsConsumedBeforeContinue)
{
  // The body assigns y again before its continue.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  var keep: (C | None) = None\n"
    "  fun ref f(c: Bool, a: Array[U8]) =>\n"
    "    var y = C\n"
    "    keep = consume y\n"
    "    repeat\n"
    "      y = C\n"
    "      if c then continue end\n"
    "    until (try a(0)?; c else y.touch(); true end) end\n"
    "    y = C\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, RepeatConditionAssignsBeforeTry)
{
  // The condition assigns x before the try.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x: String\n"
    "    repeat\n"
    "      if c then continue end\n"
    "    until (x = \"a\"; try Q()?; c else Use(x); true end) end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatConditionReturnThroughThenConstructor)
{
  // The body sets f before its continue, so f is defined when the condition
  // returns through the then clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class K\n"
    "  var f: String\n"
    "  new create(c: Bool, d: Bool, e: Bool) =>\n"
    "    try\n"
    "      repeat\n"
    "        f = \"a\"\n"
    "        if c then continue end\n"
    "      until (if d then return end; e) end\n"
    "      f = \"z\"\n"
    "    then\n"
    "      Use(c)\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, BreakThroughThenNotTouchingConsumedLocal)
{
  // A local consumed before the loop and a break through a then clause
  // that doesn't touch it.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  var keep: (C | None) = None\n"
    "  fun ref f(c: Bool) =>\n"
    "    var y = C\n"
    "    keep = consume y\n"
    "    while c do\n"
    "      try\n"
    "        if c then break end\n"
    "        Use(c)\n"
    "      then\n"
    "        Use(c)\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, RepeatConditionErrorAfterConditionAssignsInOuterTry)
{
  // The condition assigns x before its error point, and an outer try's else
  // clause reads x.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var x: String\n"
    "    try\n"
    "      repeat\n"
    "        if c then continue end\n"
    "      until (x = \"a\"; Q()?; c) end\n"
    "      x = \"b\"\n"
    "    else\n"
    "      Use(x)\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatConditionReassignsConsumedBeforeTry)
{
  // The condition assigns y again before the try's error point.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  var keep: (C | None) = None\n"
    "  fun ref f(c: Bool, a: Array[U8]) =>\n"
    "    var y = C\n"
    "    keep = consume y\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      y = C\n"
    "    until (y = C; try a(0)?; c else y.touch(); true end) end\n"
    "    y = C\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, RepeatConditionElseReadsConsumedAfterSkippingContinue)
{
  // A continue skips the body's assignment, so the condition's else
  // clause reads a local consumed before the loop.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  var keep: (C | None) = None\n"
    "  fun ref f(c: Bool, a: Array[U8]) =>\n"
    "    var y = C\n"
    "    keep = consume y\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      y = C\n"
    "    until (try a(0)?; true else y.touch(); true end) end\n"
    "    y = C\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ObjectFieldInitialiserConsumeThenErrorReachesElse)
{
  // A consume and an error in an object literal's field initialiser reach
  // else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      let o = object\n"
    "        let z: U8 = (if c then Sink(consume x); error end; 0)\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, LambdaCaptureValueConsumeThenErrorReachesElse)
{
  // A consume and an error in a lambda's capture value reach else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      let l = {()(z: U8 = (if c then Sink(consume x); error end; 0)): U8 => z}\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, WithBodyConsumeThenErrorReachesElse)
{
  // A consume and an error in a with block's body reach else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      with d = D do\n"
    "        if c then Sink(consume x); error end\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, MatchGuardConsumeThenErrorReachesElse)
{
  // A consume and an error in a match guard reach else.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      match c\n"
    "      | let b: Bool if (if b then Sink(consume x); error end; true) => None\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ErrorThroughInnerElseAndThenReachesOuterElse)
{
  // An inner body's consume reaches the inner else clause, and the inner else
  // clause's error carries it through the inner then clause to the outer
  // else clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      try\n"
    "        if c then Sink(consume x); error end\n"
    "      else\n"
    "        if c then error end\n"
    "      then\n"
    "        None\n"
    "        None\n"
    "      end\n"
    "    else\n"
    "      x.touch()\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ElseConsumeThenErrorReachesOwnThen)
{
  // A consume before an error in else reaches the same try's then clause.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    let x = C\n"
    "    try\n"
    "      try\n"
    "        Q()?\n"
    "      else\n"
    "        if c then Sink(consume x); error end\n"
    "      then\n"
    "        x.touch()\n"
    "      end\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, BreakThroughTwoThensConsumingSameName)
{
  // A break that runs two then clauses that consume the same local gets one
  // error.
  const char* src =
    "class iso C\n"
    "  fun ref touch() => None\n"
    "primitive Sink\n"
    "  fun apply(c: C) => None\n"
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "primitive Use\n"
    "  fun apply(a: Any box) => None\n"
    "primitive Id\n"
    "  fun apply(c: C): C^ => consume c\n"
    "class H\n"
    "  fun f(c: Bool) =>\n"
    "    var y = C\n"
    "    while c do\n"
    "      try\n"
    "        try\n"
    "          if c then break end\n"
    "        then\n"
    "          y = Id(consume y)\n"
    "        end\n"
    "      then\n"
    "        Sink(consume y)\n"
    "      end\n"
    "      y = C\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(ReferTest, RepeatWithoutElseValueBreakDefinesAfterLoop)
{
  // From issue #7410
  // Nothing runs the else None written for the missing else clause, so the
  // body's end and the break both define x.
  const char* src =
    "actor Main\n"
    "  fun f(c: Bool): U32 =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      if c then x = 1; break U32(1) end\n"
    "      x = 2\n"
    "      U32(2)\n"
    "    until true end\n"
    "    x\n"
    "  new create(env: Env) =>\n"
    "    f(true)";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatWithoutElseValuelessBreakLeavesUndefined)
{
  // A break without a value runs the else None, and that path doesn't define
  // x.
  const char* src =
    "actor Main\n"
    "  fun f(c: Bool): U32 =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      if c then break end\n"
    "      x = 2\n"
    "      U32(2)\n"
    "    until true end\n"
    "    x\n"
    "  new create(env: Env) =>\n"
    "    f(true)";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, TupleAssignLhsLaterConsumeLeavesEarlierTargetConsumed)
{
  // From issue #6946.
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    (y, steal(consume y).f) = (recover String end, U32(1))\n"
    "    let z: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsNestedEarlierTargetConsumedByLaterTarget)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref run() =>\n"
    "    var a: U32 = 0\n"
    "    var y: String iso = recover String end\n"
    "    ((a, y), steal(consume y).f) =\n"
    "      ((U32(1), recover String end), U32(2))\n"
    "    let z: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsLaterNestedTargetConsumesEarlierTarget)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref run() =>\n"
    "    var a: U32 = 0\n"
    "    var y: String iso = recover String end\n"
    "    (y, (steal(consume y).f, a)) =\n"
    "      (recover String end, (U32(1), U32(2)))\n"
    "    let z: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsEarlierConsumeReassignedByLaterTargetCompiles)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    (steal(consume y).f, y) = (U32(1), recover String end)\n"
    "    let z: String tag = y";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TupleAssignLhsNestedEarlierConsumeReassignedLaterCompiles)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref run() =>\n"
    "    var a: U32 = 0\n"
    "    var y: String iso = recover String end\n"
    "    ((steal(consume y).f, a), y) =\n"
    "      ((U32(1), U32(2)), recover String end)\n"
    "    let z: String tag = y";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TupleAssignLhsEarlierConsumeWithUsedResultRejected)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    let r = ((steal(consume y).f, y) = (U32(1), recover String end))";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsEarlierTargetDefinesLocalForLaterTarget)
{
  const char* src =
    "class Box\n"
    "  var a: U32 = 0\n"
    "class T\n"
    "  let _b: Box = Box\n"
    "  fun ref pick(n: U32): Box => _b\n"
    "  fun ref run() =>\n"
    "    var x: U32\n"
    "    (x, pick(x).a) = (U32(1), U32(2))\n"
    "    (var w: U32, pick(w).a) = (U32(3), U32(4))";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsLaterTargetCannotDefineLocalForEarlierTarget)
{
  const char* src =
    "class Box\n"
    "  var a: U32 = 0\n"
    "class T\n"
    "  let _b: Box = Box\n"
    "  fun ref pick(n: U32): Box => _b\n"
    "  fun ref run() =>\n"
    "    var x: U32\n"
    "    (pick(x).a, x) = (U32(1), U32(2))";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, TupleAssignLhsEarlierTargetRestoresConsumedForLaterTarget)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref peek(s: String tag): Box => _b\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    let s = consume y\n"
    "    (y, peek(y).f) = (recover String end, U32(1))";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TupleAssignLhsLaterTargetCannotRestoreConsumedForEarlier)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref peek(s: String tag): Box => _b\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    let s = consume y\n"
    "    (peek(y).f, y) = (U32(1), recover String end)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsEarlierFieldCompletesThisForLaterTarget)
{
  const char* src =
    "class Box\n"
    "  var g: U32 = 0\n"
    "class C\n"
    "  var f: U32\n"
    "  let _b: Box = Box\n"
    "  fun ref helper(): Box => _b\n"
    "  new create() =>\n"
    "    (f, this.helper().g) = (U32(1), U32(2))";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsLaterFieldDoesNotCompleteThisForEarlierTarget)
{
  const char* src =
    "class Box\n"
    "  var g: U32 = 0\n"
    "class C\n"
    "  var f: U32\n"
    "  let _b: Box = Box\n"
    "  fun ref helper(): Box => _b\n"
    "  new create() =>\n"
    "    (this.helper().g, f) = (U32(1), U32(2))";

  const char* errs[] = {
    "receiver type is not a subtype of target type",
    "left side must be something that can be assigned to",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ReferTest, TupleAssignLhsValueTupleMultiDotNotMatchedAsTarget)
{
  const char* src =
    "class Box\n"
    "  var a: U32 = 0\n"
    "class Inner\n"
    "  var c: String iso = recover String end\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  var inner: Inner = Inner\n"
    "  fun ref pick(p: (String iso, String tag)): Box => _b\n"
    "  fun ref run() =>\n"
    "    var z: U32 = 0\n"
    "    (pick((consume inner.c, inner.c)).a, z) = (U32(1), U32(2))";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(ReferTest, TupleAssignLhsValueTupleReadsConsumedSiblingRejected)
{
  const char* src =
    "class Box\n"
    "  var a: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref pick(p: (String iso, String tag)): Box => _b\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    var z: U32 = 0\n"
    "    (pick((consume y, y)).a, z) = (U32(1), U32(2))";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsConsumeReadBeforeLaterReassignRejected)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "  var g: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref peek(s: String tag): Box => _b\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    (steal(consume y).f, peek(y).g, y) =\n"
    "      (U32(1), U32(2), recover String end)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsDuplicateLetTargetRejected)
{
  const char* src =
    "actor Main\n"
    "  fun ref run() =>\n"
    "    (let x: U32, x) = (U32(1), U32(2))";

  TEST_ERRORS_2(src,
    "can't reassign to a let local",
    "left side must be something that can be assigned to");
}

TEST_F(ReferTest, TupleAssignLhsMultipleInvalidTargetsDeduplicatesError)
{
  const char* src =
    "actor Main\n"
    "  fun ref run() =>\n"
    "    (U32(1), U32(2)) = (U32(3), U32(4))";

  TEST_ERRORS_1(src, "left side must be something that can be assigned to");
}

TEST_F(ReferTest, TupleAssignLhsPartialCallBetweenConsumeAndReassignInTry)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "  var g: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref fail(): Box ? => error\n"
    "  fun ref peek(s: String tag) => None\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    try\n"
    "      (steal(consume y).f, fail()?.g, y) =\n"
    "        (U32(1), U32(2), recover String end)\n"
    "    else\n"
    "      peek(y)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsValueTupleFieldConsumeNotMatchedAsTarget)
{
  const char* src =
    "class Box\n"
    "  var a: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  var f: String iso = recover String end\n"
    "  fun ref pick(p: (String iso, String tag)): Box => _b\n"
    "  fun ref run() =>\n"
    "    var z: U32 = 0\n"
    "    (pick((consume this.f, this.f)).a, z) = (U32(1), U32(2))";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(ReferTest, TupleAssignLhsConsumeInTryWhilePartialCallReassignCompiles)
{
  // An error after the consume leaves the loop, so no loop part ends with y
  // consumed.
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "  var g: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref fail(): Box ? => error\n"
    "  fun ref run(cond: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    try\n"
    "      while cond do\n"
    "        (steal(consume y).f, fail()?.g, y) =\n"
    "          (U32(1), U32(2), recover String end)\n"
    "      end\n"
    "    end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, TupleAssignLhsConsumeInTryWhileWithoutPartialCallCompiles)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref fail() ? => error\n"
    "  fun ref run(cond: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    try\n"
    "      while cond do\n"
    "        (steal(consume y).f, y) = (U32(1), recover String end)\n"
    "        fail()?\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsNestedInnerSiblingsReassignInTryWhileCompiles)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref fail() ? => error\n"
    "  fun ref run(cond: Bool) =>\n"
    "    var a: U32 = 0\n"
    "    var y: String iso = recover String end\n"
    "    try\n"
    "      while cond do\n"
    "        (a, (steal(consume y).f, y)) =\n"
    "          (U32(1), (U32(2), recover String end))\n"
    "        fail()?\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsParenthesizedTopLevelReassignInTryWhileCompiles)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref fail() ? => error\n"
    "  fun ref run(cond: Bool) =>\n"
    "    var y: String iso = recover String end\n"
    "    try\n"
    "      while cond do\n"
    "        ((steal(consume y).f, y)) = (U32(1), recover String end)\n"
    "        fail()?\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsParenthesizedTopLevelLaterConsumeRejected)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref run() =>\n"
    "    var y: String iso = recover String end\n"
    "    ((y, steal(consume y).f)) = (recover String end, U32(1))\n"
    "    let z: String tag = y";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, TupleAssignLhsParamMultiDotRestoresFieldForLaterTarget)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "class Inner\n"
    "  var c: String iso = recover String end\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref peek(s: String tag): Box => _b\n"
    "  fun ref run(inner: Inner ref) =>\n"
    "    (inner.c, peek(inner.c).f) = (consume inner.c, U32(1))";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsNestedConsumeOuterReassignInTryWhileCompiles)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref fail() ? => error\n"
    "  fun ref run(cond: Bool) =>\n"
    "    var a: U32 = 0\n"
    "    var y: String iso = recover String end\n"
    "    try\n"
    "      while cond do\n"
    "        ((steal(consume y).f, a), y) =\n"
    "          ((U32(1), U32(2)), recover String end)\n"
    "        fail()?\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsOuterConsumeNestedReassignInTryWhileCompiles)
{
  const char* src =
    "class Box\n"
    "  var f: U32 = 0\n"
    "actor Main\n"
    "  let _b: Box = Box\n"
    "  new create(env: Env) => None\n"
    "  fun ref steal(s: String iso): Box => _b\n"
    "  fun ref fail() ? => error\n"
    "  fun ref run(cond: Bool) =>\n"
    "    var a: U32 = 0\n"
    "    var y: String iso = recover String end\n"
    "    try\n"
    "      while cond do\n"
    "        (steal(consume y).f, (a, y)) =\n"
    "          (U32(1), (U32(2), recover String end))\n"
    "        fail()?\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsEarlierTargetDefinesForTryElseOnLaterError)
{
  const char* src =
    "class Box\n"
    "  var g: U32 = 0\n"
    "class T\n"
    "  fun ref fail(): Box ? => error\n"
    "  fun ref run(): U32 =>\n"
    "    var x: U32\n"
    "    try\n"
    "      (x, fail()?.g) = (U32(1), U32(2))\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TupleAssignLhsLaterTargetDoesNotDefineForTryElseOnEarlierErr)
{
  const char* src =
    "class Box\n"
    "  var g: U32 = 0\n"
    "class T\n"
    "  fun ref fail(): Box ? => error\n"
    "  fun ref run(): U32 =>\n"
    "    var x: U32\n"
    "    try\n"
    "      (fail()?.g, x) = (U32(2), U32(1))\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}


TEST_F(ReferTest, RepeatTrailingValuelessBreakElseConsumesLocal)
{
  // From issue #7763
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var x: String iso = recover String end\n"
    "    var y: String\n"
    "    repeat\n"
    "      y = \"x\"\n"
    "      break\n"
    "    until c else\n"
    "      let q = consume x\n"
    "      None\n"
    "    end\n"
    "    let t: String tag = x";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, RepeatTrailingValuelessBreakElseConsumesThis)
{
  const char* src =
    "class C\n"
    "  fun iso f() =>\n"
    "    repeat\n"
    "      break\n"
    "    until true else\n"
    "      let q = consume this\n"
    "      None\n"
    "    end\n"
    "    let r = this";

  TEST_VERIFY_ERRORS_1(src, "can't use a consumed 'this' in an expression");
}

TEST_F(ReferTest, RepeatTrailingValuelessBreakElseConsumesAndReassigns)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    var x: String iso = recover String end\n"
    "    repeat\n"
    "      break\n"
    "    until true else\n"
    "      let q = consume x\n"
    "      x = recover String end\n"
    "    end\n"
    "    let t: String tag = x";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, RepeatTrailingValuelessBreakElseDefinesAndReadsLocals)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): (String, String) =>\n"
    "    var y: String\n"
    "    var z: String\n"
    "    repeat\n"
    "      y = \"from_body\"\n"
    "      break\n"
    "    until c else\n"
    "      z = y\n"
    "    end\n"
    "    (y, z)";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatMultipleValuelessBreaksAllDefineForElseAndAfter)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    repeat\n"
    "      if c then\n"
    "        y = \"a\"\n"
    "        break\n"
    "      else\n"
    "        y = \"b\"\n"
    "        break\n"
    "      end\n"
    "    until c else\n"
    "      let s: String = y\n"
    "      None\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatMultipleValuelessBreaksOneSkipsDefine)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    repeat\n"
    "      if c then\n"
    "        break\n"
    "      else\n"
    "        y = \"b\"\n"
    "        break\n"
    "      end\n"
    "    until c else\n"
    "      None\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, RepeatBodyAndCondValuelessBreaksBothDefine)
{
  const char* src =
    "class C\n"
    "  fun f(a: Bool, b: Bool): String =>\n"
    "    var y: String\n"
    "    repeat\n"
    "      if a then\n"
    "        y = \"a\"\n"
    "        break\n"
    "      end\n"
    "      y = \"b\"\n"
    "    until (if b then break else true end) else\n"
    "      let s: String = y\n"
    "      None\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatBodyValuelessBreakSkipsDefineBeforeCondValuelessBreak)
{
  const char* src =
    "class C\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var y: String\n"
    "    repeat\n"
    "      if a then\n"
    "        break\n"
    "      end\n"
    "      y = \"b\"\n"
    "    until (if b then break else true end) else\n"
    "      let s: String = y\n"
    "      None\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, RepeatValuelessBreakThroughThenDefinesForElseAndAfter)
{
  const char* src =
    "class C\n"
    "  fun f(): String =>\n"
    "    var y: String\n"
    "    repeat\n"
    "      try\n"
    "        break\n"
    "      then\n"
    "        y = \"from_then\"\n"
    "      end\n"
    "    until true else\n"
    "      let s: String = y\n"
    "      None\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatReassignConsumedBeforeValuelessBreakOrInElse)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    var x: String iso = recover String end\n"
    "    let keep1 = consume x\n"
    "    repeat\n"
    "      x = recover String end\n"
    "      break\n"
    "    until true else\n"
    "      let t1: String tag = x\n"
    "    end\n"
    "    let keep2 = consume x\n"
    "    repeat\n"
    "      break\n"
    "    until true else\n"
    "      x = recover String end\n"
    "    end\n"
    "    let t2: String tag = x";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, RepeatOnlyExitValueBreakWithoutElseDefines)
{
  // From issue #7764
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if c then y = \"x\"; break USize(0) else return \"r\" end\n"
    "    until true end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatOnlyExitValueBreakWithUnreachableExplicitElseRejected)
{
  // From issue #7764
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if c then y = \"x\"; break USize(0) else return \"r\" end\n"
    "    until true else\n"
    "      USize(1)\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "unreachable code");
}

TEST_F(ReferTest, RepeatMultipleValueBreaksOnlyExitsAllAssign)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if c then\n"
    "        y = \"a\"\n"
    "        break USize(0)\n"
    "      end\n"
    "      y = \"b\"\n"
    "      break USize(1)\n"
    "    until true end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatMultipleValueBreaksOnlyExitsOneSkipsAssign)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if c then\n"
    "        break USize(0)\n"
    "      end\n"
    "      y = \"b\"\n"
    "      break USize(1)\n"
    "    until true end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, RepeatMixedValueAndValuelessBreakBothAssign)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if c then y = \"a\"; break end\n"
    "      y = \"b\"\n"
    "      break USize(0)\n"
    "    until true else\n"
    "      USize(1)\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatMixedValueAndValuelessBreakValueSkipsAssign)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if c then y = \"a\"; break end\n"
    "      break USize(0)\n"
    "    until true else\n"
    "      USize(1)\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, RepeatMixedValueAndValuelessBreakValuelessSkipsAssign)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if c then break end\n"
    "      y = \"b\"\n"
    "      break USize(0)\n"
    "    until true else\n"
    "      USize(1)\n"
    "    end\n"
    "    y";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, RepeatMixedValueAndValuelessBreakElseConsumes)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var x: String iso = recover String end\n"
    "    let r = repeat\n"
    "      if c then break USize(0) end\n"
    "      break\n"
    "    until true else\n"
    "      let q = consume x\n"
    "      USize(1)\n"
    "    end\n"
    "    let t: String tag = x";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, RepeatMixedValueAndValuelessBreakElseJumpsAway)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      if c then break end\n"
    "      y = \"b\"\n"
    "      break USize(0)\n"
    "    until true else\n"
    "      return \"e\"\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatUnreachableCondJumpsDoNotSpoilValueBreakDefines)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): (String, String, String) =>\n"
    "    var y: String\n"
    "    let r = repeat\n"
    "      y = \"x\"\n"
    "      break USize(0)\n"
    "    until (if c then break else true end) end\n"
    "    var z: String\n"
    "    let r2 = repeat\n"
    "      z = \"z\"\n"
    "      break USize(0)\n"
    "    until (if c then continue else true end) end\n"
    "    var w: String\n"
    "    let r3 = repeat\n"
    "      if c then\n"
    "        w = \"w\"\n"
    "        break USize(0)\n"
    "      else\n"
    "        return (\"\", \"\", \"\")\n"
    "      end\n"
    "    until (if c then break USize(99) else true end) end\n"
    "    (y, z, w)";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatElseThatNoCondJumpRunsRejected)
{
  // The break in f1's condition has a value. Nothing runs the conditions of f2
  // and f3.
  const char* src =
    "class C\n"
    "  fun f1(c: Bool): String =>\n"
    "    repeat\n"
    "      \"b\"\n"
    "    until (if c then break \"v\" else true end) else\n"
    "      \"e\"\n"
    "    end\n"
    "  fun f2(c: Bool): USize =>\n"
    "    repeat\n"
    "      break USize(0)\n"
    "    until (if c then break else true end) else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun f3(c: Bool): USize =>\n"
    "    repeat\n"
    "      break USize(0)\n"
    "    until (if c then continue else true end) else\n"
    "      USize(1)\n"
    "    end";

  TEST_VERIFY_ERRORS_3(src, "unreachable code", "unreachable code",
    "unreachable code");
}

TEST_F(ReferTest, RepeatReachableCondContinueBlocksBreakOnlyElseDefines)
{
  const char* src =
    "class C\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var y: String\n"
    "    repeat\n"
    "      if a then\n"
    "        y = \"a\"\n"
    "        break\n"
    "      end\n"
    "    until (if b then continue else true end) else\n"
    "      let s: String = y\n"
    "      None\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, RepeatBodyContinueBlocksBreakOnlyElseDefines)
{
  const char* src =
    "class C\n"
    "  fun f(a: Bool) =>\n"
    "    var y: String\n"
    "    repeat\n"
    "      if a then continue end\n"
    "      y = \"a\"\n"
    "      break\n"
    "    until true else\n"
    "      let s: String = y\n"
    "      None\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, RepeatReachableCondContinueReachesElseConsume)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var x: String iso = recover String end\n"
    "    repeat\n"
    "      None\n"
    "    until (if c then continue else true end) else\n"
    "      let q = consume x\n"
    "      None\n"
    "    end\n"
    "    let t: String tag = x";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, InfixBinopDefinesLeftBeforeRight)
{
  const char* src =
    "class C\n"
    "  fun f(): U64 =>\n"
    "    var x: U64\n"
    "    (x = 1; U64(2)) + x";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, InfixBinopRejectsRhsAssignReadInLeft)
{
  const char* src =
    "class C\n"
    "  fun f(): U64 =>\n"
    "    var x: U64\n"
    "    x + (x = 1; U64(2))";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, ExplicitOperatorCallEvaluatesArgBeforeReceiver)
{
  const char* src =
    "class C\n"
    "  fun f(): U64 =>\n"
    "    var x: U64\n"
    "    x.add((x = 1; U64(2)))";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, ExplicitOperatorCallRejectsReceiverAssignReadInArg)
{
  const char* src =
    "class C\n"
    "  fun f(): U64 =>\n"
    "    var x: U64\n"
    "    (x = 1; U64(2)).add(x)";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, UninitVarAssignConsumeOnlyInIfThenRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    if c then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeOnlyInIfElseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    if c then\n"
    "      None\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeInElseIfMissingFirstBranchRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var k: K iso\n"
    "    if a then\n"
    "      None\n"
    "    elseif b then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      k = K\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeInNestedIfPartialRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var k: K iso\n"
    "    if a then\n"
    "      if b then\n"
    "        k = K\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    else\n"
    "      k = K\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeOnlyInIftypeBranchRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C[A]\n"
    "  fun f() =>\n"
    "    var k: K iso\n"
    "    iftype A <: U8 then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeOnlyInMatchCaseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(n: U8) =>\n"
    "    var k: K iso\n"
    "    match n\n"
    "    | 0 =>\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeInMatchNoElseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(n: U8) =>\n"
    "    var k: K iso\n"
    "    match n\n"
    "    | 0 =>\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    | 1 =>\n"
    "      k = K\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeAfterPartialInTryBodyRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(a: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      _maybe(a)?\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeBetweenPartialsInTryBodyRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      _maybe(a)?\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      _maybe(b)?\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeOnlyInTryElseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(a: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      _maybe(a)?\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeConditionallyInTryThenRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(a: Bool, c: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      _maybe(a)?\n"
    "    then\n"
    "      if c then\n"
    "        k = K\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitIfCondVarAssignConsumeOnlyInThenRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    if var k: K iso; c then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitWhileCondVarAssignConsumeOnlyInElseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while var k: K iso; c do\n"
    "      None\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitWhileCondVarAssignConsumeOnlyInCondIfRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while var k: K iso; if c then k = K; Sink(consume k); false else false end do\n"
    "      None\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeOnlyInRepeatElseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    repeat\n"
    "      if c then break end\n"
    "    until true else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeInFieldInitBranchRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  let a: U8 = (var k: K iso; if true then k = K; Sink(consume k) end; 1)\n"
    "  new create() => None";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeInObjectLiteralFieldInitBranchRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    let o = object\n"
    "      let a: U8 = (var k: K iso; if c then k = K; Sink(consume k) end; 1)\n"
    "    end\n"
    "    o.a";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, OuterUninitVarAssignConsumeInObjectLiteralFieldInitBranchRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    let o = object\n"
    "      let a: U8 = (if c then k = K; Sink(consume k) end; 1)\n"
    "    end\n"
    "    o.a";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, ConstructorFieldUndefinedConsumedCapturedInLambdaRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Q\n"
    "  fun apply(b: Bool) ? => if b then error end\n"
    "class C\n"
    "  var f: K iso\n"
    "  new create(a: Bool, b: Bool) =>\n"
    "    try\n"
    "      if a then error end\n"
    "      if b then\n"
    "        f = K\n"
    "        f = (Sink(consume f); Q(b)?; K)\n"
    "      end\n"
    "    else\n"
    "      let fn = {(): K tag => f }\n"
    "      None\n"
    "    end\n"
    "    f = K";

  const char* errs[] = {
    "this error leaves the assignment to 'f' while 'f' is consumed",
    "can't use a consumed local or field in an expression",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_at(0, 13, 35));
  DO(check_error_at(1, 16, 30));
}

TEST_F(ReferTest, RepeatContinueAfterPartialAssignConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "  fun box ok(): Bool => true\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var x: K iso\n"
    "    repeat\n"
    "      if c1 then\n"
    "        if c2 then\n"
    "          x = K\n"
    "          Sink(consume x)\n"
    "        end\n"
    "        continue\n"
    "      end\n"
    "      x = K\n"
    "    until x.ok()\n"
    "    else\n"
    "      x = K\n"
    "    end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, RepeatContinueThroughThenPartialAssignConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "  fun box ok(): Bool => true\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var x: K iso\n"
    "    repeat\n"
    "      try\n"
    "        if c1 then\n"
    "          x = K\n"
    "          continue\n"
    "        end\n"
    "      then\n"
    "        if c2 then\n"
    "          x = K\n"
    "          Sink(consume x)\n"
    "        end\n"
    "      end\n"
    "      x = K\n"
    "    until x.ok()\n"
    "    else\n"
    "      x = K\n"
    "    end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileBodyPartialAssignConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(cond: Bool, c: Bool) =>\n"
    "    var x: K iso\n"
    "    while cond do\n"
    "      if c then\n"
    "        x = K\n"
    "        Sink(consume x)\n"
    "      end\n"
    "    end\n"
    "    x = K";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileBodyPartialAssignConsumeThenPartialAssignRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(cond: Bool, a: Bool, b: Bool) =>\n"
    "    var x: K iso\n"
    "    while cond do\n"
    "      if a then\n"
    "        x = K\n"
    "        Sink(consume x)\n"
    "      end\n"
    "      if b then\n"
    "        x = K\n"
    "      end\n"
    "    end\n"
    "    x = K";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileTryElseAfterPartialAssignConsumeRejected)
{
  // An error after the consume runs the else clause, which doesn't assign x,
  // so a path can end the body with x consumed, which the loop rule rejects.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(cond: Bool, c: Bool) =>\n"
    "    var x: K iso\n"
    "    while cond do\n"
    "      try\n"
    "        if c then\n"
    "          x = K\n"
    "          Sink(consume x)\n"
    "        end\n"
    "        _maybe(c)?\n"
    "        x = K\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    x = K";

  TEST_VERIFY_ERRORS_1(src, "identifier 'x' is consumed when the loop exits");
}

TEST_F(ReferTest, TryThenPartialReassignAfterBodyConsumeDoesNotAllowSecondConsume)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      Sink(consume k)\n"
    "      _maybe(c)?\n"
    "    else\n"
    "      None\n"
    "    then\n"
    "      if d then k = K end\n"
    "    end\n"
    "    Sink(consume k)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, NestedTryThenPartialReassignOnErrorPathDoesNotAllowSecondConsume)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      try\n"
    "        Sink(consume k)\n"
    "        error\n"
    "      else\n"
    "        error\n"
    "      then\n"
    "        if d then k = K end\n"
    "      end\n"
    "    else\n"
    "      Sink(consume k)\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, TryThenConsumeThenPartialReassignDoesNotAllowSecondConsume)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      _maybe(c)?\n"
    "    else\n"
    "      None\n"
    "    then\n"
    "      Sink(consume k)\n"
    "      if d then k = K end\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, ConsumeThisInOneIfBranchStillRejectedOnLaterUse)
{
  const char* src =
    "primitive Sink\n"
    "  fun apply(c: C iso) => None\n"
    "class iso C\n"
    "  fun iso f(b: Bool) =>\n"
    "    if b then\n"
    "      Sink(consume this)\n"
    "    end\n"
    "    this";

  const char* errs[] = {
    "can't use a consumed 'this' in an expression",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignedInBothBranchesOneConsumedValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    if c then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      k = K\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitVarAssignConsumeInOneBranchReassignedAfterIfValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    if c then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end\n"
    "    k = K";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, InitIfCondVarConsumedInOneBranchValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    if var k: K iso = K; c then\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, OuterDefinedVarConsumedInOneBranchValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    if c then\n"
    "      Sink(consume k)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitVarAssignConsumeBeforePartialInTryValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(a: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      _maybe(a)?\n"
    "    else\n"
    "      None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitVarAssignConsumeUnconditionallyInTryThenValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(a: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      _maybe(a)?\n"
    "    then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, TryAssignedBeforeFallthroughWithJumpAndPartialConsumeInThenValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var x: K iso\n"
    "    try\n"
    "      if c1 then return end\n"
    "      x = K\n"
    "      _maybe(c2)?\n"
    "    else\n"
    "      None\n"
    "    then\n"
    "      if c2 then\n"
    "        x = K\n"
    "        Sink(consume x)\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitVarAssignConsumeInWithBodyValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class D\n"
    "  new ref create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f() =>\n"
    "    var k: K iso\n"
    "    with d = D do\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitVarAssignConsumeAndReturnInWithBodyValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class D\n"
    "  new ref create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    with d = D do\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      if c then return else return end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, WhileCondVarAssignConsumeBeforeValueBreakValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: K iso; if c then k = K; Sink(consume k); break U8(1) else true end do\n"
    "      return U8(2)\n"
    "    else\n"
    "      return U8(3)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitIfCondVarAssignedBothBranchesOneConsumedValid)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    if var k: K iso; c then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      k = K\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, RepeatContinueUnassignedThroughThenPartialAssignConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "  fun box ok(): Bool => true\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var x: K iso\n"
    "    repeat\n"
    "      try\n"
    "        if c1 then\n"
    "          continue\n"
    "        end\n"
    "      then\n"
    "        if c2 then\n"
    "          x = K\n"
    "          Sink(consume x)\n"
    "        end\n"
    "      end\n"
    "      x = K\n"
    "    until x.ok()\n"
    "    else\n"
    "      x = K\n"
    "    end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarSameExprPartialConsumeInWhileTryAllowed)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(cond: Bool, c: Bool) =>\n"
    "    var k: K iso\n"
    "    while cond do\n"
    "      try\n"
    "        k = if c then k = K; Sink(consume k); K else K end\n"
    "        error\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    k = K";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, UninitVarSameExprPartialConsumeErrorPathReassignCompiles)
{
  // The else clause assigns k on the error path, so every path through the
  // body ends with k assigned.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun _maybe(b: Bool) ? => if b then error end\n"
    "  fun f(cond: Bool, c: Bool, d: Bool) =>\n"
    "    var k: K iso\n"
    "    while cond do\n"
    "      try\n"
    "        k = (if c then k = K; Sink(consume k) end; _maybe(d)?; K)\n"
    "      else\n"
    "        k = K\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, SubExprExhaustiveMatchThenConsumeOnErrorPathLeavesFieldUndefined)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Q\n"
    "  fun apply(b: Bool) ? => if b then error end\n"
    "class C\n"
    "  var f: K iso\n"
    "  new create(p: (P1 | P2), a: Bool, b: Bool) =>\n"
    "    let t: U8 = (let u: U8 = 1; match p | P1 => f = K | P2 => f = K end; u)\n"
    "    try\n"
    "      if a then error end\n"
    "      if b then\n"
    "        f = K\n"
    "        f = (Sink(consume f); Q(b)?; K)\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end";

  // The partial call leaves the assignment with f consumed. After that
  // error, the constructor's check that every field is defined doesn't run.
  const char* errs[] = {
    "this error leaves the assignment to 'f' while 'f' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 16, 35, "the assignment to 'f' is here", 16, 11));
  DO(check_info_at("'f' is consumed here", 16, 19));
}

TEST_F(ReferTest, ObjectFieldInitExhaustiveMatchThenConsumeOnErrorPathLeavesFieldUndefined)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Q\n"
    "  fun apply(b: Bool) ? => if b then error end\n"
    "class C\n"
    "  var f: K iso\n"
    "  new create(p: (P1 | P2), a: Bool, b: Bool) =>\n"
    "    let o = object\n"
    "      let u: U8 = match p | P1 => f = K; 1 | P2 => f = K; 2 end\n"
    "    end\n"
    "    try\n"
    "      if a then error end\n"
    "      if b then\n"
    "        f = K\n"
    "        f = (Sink(consume f); Q(b)?; K)\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end";

  // The partial call leaves the assignment with f consumed. After that
  // error, the constructor's check that every field is defined doesn't run.
  const char* errs[] = {
    "this error leaves the assignment to 'f' while 'f' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 18, 35, "the assignment to 'f' is here", 18, 11));
  DO(check_info_at("'f' is consumed here", 18, 19));
}

TEST_F(ReferTest, ReadUndefinedConsumedLocalRejected)
{
  const char* src =
    "class iso K\n"
    "  fun box touch() => None\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    if c then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end\n"
    "    k.touch()\n"
    "    k = K";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, DestructiveReadOfUndefinedConsumedLocalRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool): K iso^ =>\n"
    "    var k: K iso\n"
    "    if c then k = K; Sink(consume k) end\n"
    "    k = K";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MultiDotConsumeWithPartialCallBeforeWhileTryRejected)
{
  // The two assignments that consume bx.k have a partial call. The loop's try
  // assigns bx.k without consuming it, so the loop has no error.
  const char* src =
    "class iso K\n"
    "class Boxed\n"
    "  var k: K iso = K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Q\n"
    "  fun apply(b: Bool) ? => if b then error end\n"
    "class C\n"
    "  fun f(cond: Bool, a: Bool, b: Bool) =>\n"
    "    let bx = Boxed\n"
    "    try\n"
    "      bx.k = (Sink(consume bx.k); Q(a)?; K)\n"
    "    else\n"
    "      if b then bx.k = K end\n"
    "    end\n"
    "    try\n"
    "      if a then\n"
    "        bx.k = K\n"
    "        bx.k = (Sink(consume bx.k); Q(a)?; K)\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    while cond do\n"
    "      try\n"
    "        bx.k = K\n"
    "        Q(b)?\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    bx.k = K";

  const char* errs[] = {
    "this error leaves the assignment to 'bx.k' while 'bx.k' is consumed",
    "this error leaves the assignment to 'bx.k' while 'bx.k' is consumed",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)12, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)19, e->line);
}

TEST_F(ReferTest, MultiDotSameExprPartialConsumeInWhileTryAllowed)
{
  const char* src =
    "class iso K\n"
    "class Boxed\n"
    "  var k: K iso = K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Q\n"
    "  fun apply(b: Bool) ? => if b then error end\n"
    "class C\n"
    "  fun f(cond: Bool, a: Bool, b: Bool) =>\n"
    "    let bx = Boxed\n"
    "    while cond do\n"
    "      try\n"
    "        bx.k = (if a then bx.k = K; Sink(consume bx.k) end; K)\n"
    "        Q(b)?\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    bx.k = K";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, WhileMixedValueBreaksKeepUndefinedConsumedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(a: Bool, b: Bool): U8 =>\n"
    "    while var k: K iso; if a then k = K; Sink(consume k); break U8(1) elseif b then break U8(2) else true end do\n"
    "      return U8(3)\n"
    "    else\n"
    "      return U8(4)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileValueBreakAndFallthroughKeepUndefinedConsumedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var k: K iso\n"
    "    let r: U8 = while if a then break U8(1) else b end do\n"
    "      k = K\n"
    "      U8(2)\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      U8(3)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondValuelessBreakElseConsumesOuterUninitVarRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var k: K iso\n"
    "    while if a then break else k = K; b end do\n"
    "      None\n"
    "    else\n"
    "      if b then\n"
    "        k = K\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, OuterUninitVarAssignConsumeOnlyInWhileElseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    while c do\n"
    "      None\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, UninitVarAssignConsumeOnlyInIfdefBranchRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f() =>\n"
    "    var k: K iso\n"
    "    ifdef debug then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarBeforeValuelessBreakRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while var k: U8; (if c then break end); k = 1; false do\n"
    "      None\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarBeforeValuelessBreakAssignConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while var k: K iso; (if c then break end); k = K; Sink(consume k); false do\n"
    "      None\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarBeforeValuelessBreakPartialElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool): U8 =>\n"
    "    while var k: U8; (if c then break end); k = 1; false do\n"
    "      k\n"
    "    else\n"
    "      if d then k = 2 end\n"
    "      0\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarBeforeValuelessBreakBodyJumpsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: U8; (if c then break end); k = 1; false do\n"
    "      return 1\n"
    "    else\n"
    "      2\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarAfterValuelessBreakRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while if c then break end; var k: U8; k = 1; false do\n"
    "      k\n"
    "    else\n"
    "      2\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest,
  WhileCondUninitVarBeforeValuelessBreakInObjectLiteralFieldInitRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    let k: U8 = 0\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        while var k: U8; (if c then break end); k = 1; false do\n"
    "          0\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "    end\n"
    "    k + o.a";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest,
  WhileCondUninitVarBeforeValuelessBreakInTryWithoutThenAssignRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while\n"
    "      var k: U8\n"
    "      try\n"
    "        if c then break end\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      k = 1\n"
    "      false\n"
    "    do\n"
    "      1\n"
    "    else\n"
    "      2\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest,
  WhileCondUninitVarBeforeValuelessBreakInTryWithThenAssignAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while\n"
    "      var k: U8\n"
    "      try\n"
    "        if c then break end\n"
    "      then\n"
    "        k = 1\n"
    "      end\n"
    "      false\n"
    "    do\n"
    "      k\n"
    "    else\n"
    "      k\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, WhileCondUninitVarBeforeValuelessBreakAssignedInElseAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: U8; (if c then break end); k = 1; false do\n"
    "      k\n"
    "    else\n"
    "      k = 2\n"
    "      k\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest,
  WhileCondUninitVarBeforeValuelessBreakAssignConsumeInElseAllowed)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while var k: K iso; (if c then break end); k = K; false do\n"
    "      None\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, WhileCondUninitVarBeforeValuelessBreakElseJumpsAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: U8; (if c then break end); k = 1; false do\n"
    "      1\n"
    "    else\n"
    "      return 2\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, WhileCondInitializedVarAcrossValuelessBreakAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    while if c then break end; var s: String = \"x\"; false do\n"
    "      s\n"
    "    else\n"
    "      \"fallback\"\n"
    "    end\n"
    "  fun g(c: Bool): String =>\n"
    "    while var s: String = if c then break else \"x\" end; false do\n"
    "      s\n"
    "    else\n"
    "      \"fallback\"\n"
    "    end\n"
    "  fun h(c: Bool): U8 =>\n"
    "    while if c then break end; (var a: U8, var b: U8) = (1, 2); false do\n"
    "      a + b\n"
    "    else\n"
    "      0\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, WhileCondUninitVarBodyValueBreakElseAssignsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: U8; c do\n"
    "      break 1\n"
    "    else\n"
    "      k = 2\n"
    "      2\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest,
  WhileCondUninitVarBodyConditionalValueBreakElseAssignsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool): U8 =>\n"
    "    while var k: U8; c do\n"
    "      if d then break 1 end\n"
    "      k = 1\n"
    "      k\n"
    "    else\n"
    "      k = 2\n"
    "      2\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest,
  WhileCondUninitVarBeforeCondValueBreakFallthroughRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: U8; (if c then break 0 end); k = 1; false do\n"
    "      1\n"
    "    else\n"
    "      2\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarBodyValueBreakAssignConsumeElseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: K iso; c do\n"
    "      break U8(1)\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      U8(2)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarValueBreakInObjectLiteralFieldInitRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    let k: U8 = 0\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        while var k: U8; c do\n"
    "          break 1\n"
    "        else\n"
    "          k = 2\n"
    "          2\n"
    "        end\n"
    "    end\n"
    "    k + o.a";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarValueBreakAssignedAllowed)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: U8; c do\n"
    "      k = 1\n"
    "      break k\n"
    "    else\n"
    "      k = 2\n"
    "      2\n"
    "    end\n"
    "  fun g(c: Bool): U8 =>\n"
    "    while var k: K iso; (if c then k = K; Sink(consume k); break U8(1) end); k = K; false do\n"
    "      U8(2)\n"
    "    else\n"
    "      U8(3)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, WhileCondInitializedVarAcrossValueBreakAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    while if c then break \"early\" end; var s: String = \"x\"; false do\n"
    "      s\n"
    "    else\n"
    "      s\n"
    "    end\n"
    "  fun g(c: Bool): String =>\n"
    "    while var s: String = if c then break \"early\" else \"x\" end; false do\n"
    "      s\n"
    "    else\n"
    "      s\n"
    "    end\n"
    "  fun h(c: Bool): U8 =>\n"
    "    while if c then break 0 end; (var a: U8, var b: U8) = (1, 2); false do\n"
    "      a + b\n"
    "    else\n"
    "      a + b\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, WhileCondUninitVarBeforeCondValueBreakOnlyExitsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: U8; (if c then break 0 end); k = 1; false do\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest,
  WhileCondUninitVarBeforeCondValueBreakAssignConsumeOnlyExitsRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while var k: K iso; (if c then break U8(0) end); k = K; Sink(consume k); false do\n"
    "      return U8(1)\n"
    "    else\n"
    "      return U8(2)\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondUninitVarMixedCondValueBreaksOnlyExitsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool): U8 =>\n"
    "    while var k: U8; (if c then break 0 end); k = 1; (if d then break 3 end); false do\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest,
  WhileCondUninitVarValueBreakOnlyExitsInObjectLiteralFieldInitRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    let k: U8 = 0\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        try\n"
    "          while var k: U8; (if c then break U8(0) end); k = 1; false do\n"
    "            error\n"
    "          else\n"
    "            error\n"
    "          end\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "    end\n"
    "    k + o.a";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileCondInitializedVarAcrossValueBreakOnlyExitsAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    while if c then break \"early\" end; var s: String = \"x\"; false do\n"
    "      return s\n"
    "    else\n"
    "      return \"none\"\n"
    "    end\n"
    "  fun g(c: Bool): String =>\n"
    "    while var s: String = if c then break \"early\" else \"x\" end; false do\n"
    "      return s\n"
    "    else\n"
    "      return \"none\"\n"
    "    end\n"
    "  fun h(c: Bool): U8 =>\n"
    "    while if c then break 0 end; (var a: U8, var b: U8) = (1, 2); false do\n"
    "      return a + b\n"
    "    else\n"
    "      return a + b\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, WhileCondUninitVarAfterCondValueBreakAssignedAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool): String =>\n"
    "    while\n"
    "      if c then break \"early\" end\n"
    "      var s: String\n"
    "      if d then s = \"a\" else s = \"b\" end\n"
    "      false\n"
    "    do\n"
    "      s\n"
    "    else\n"
    "      s\n"
    "    end\n"
    "  fun g(c: Bool, d: Bool): String =>\n"
    "    while\n"
    "      if c then break \"early\" end\n"
    "      var s: String\n"
    "      if d then s = \"a\" else s = \"b\" end\n"
    "      false\n"
    "    do\n"
    "      return s\n"
    "    else\n"
    "      return s\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest,
  WhileCondUninitVarAfterCondValueBreakUnassignedOnlyExitsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    while if c then break \"early\" end; var s: String; true do\n"
    "      return \"a\"\n"
    "    else\n"
    "      return \"b\"\n"
    "    end";

  const char* errs[] = {
    "Local variable s is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, WhileInnerScopeUninitVarBeforeValueBreakAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    while (var k: U8; if c then break 0 end; k = 1; false) do\n"
    "      1\n"
    "    else\n"
    "      2\n"
    "    end\n"
    "  fun g(c: Bool, d: Bool): U8 =>\n"
    "    while c do\n"
    "      var k: U8\n"
    "      if d then break 1 end\n"
    "      k = 2\n"
    "      k\n"
    "    else\n"
    "      3\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, MatchGuardUninitVarAssignedOnlyInBodyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c =>\n"
    "      k = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardUninitVarAssignedAndConsumedInBodyRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: K iso; c =>\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardUninitVarConditionallyAssignedInGuardRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; if c then k = 1 end; true =>\n"
    "      k = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest,
  MatchGuardUninitVarConditionallyAssignedAndConsumedInGuardRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: K iso\n"
    "      if c then k = K; Sink(consume k) end; true =>\n"
    "      k = K\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardUninitVarAssignedInJumpingBodyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c =>\n"
    "      k = 1\n"
    "      return k\n"
    "    else\n"
    "      0\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardOnlyCaseUninitVarAssignedInBodyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | if var k: U8; c =>\n"
    "      k = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardSharedBodyUninitVarInFirstCaseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | 1 if var k: U8; c\n"
    "    | 2 if var k: U8 = 0; true =>\n"
    "      k = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardUninitVarNeverAssignedReportedOnce)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c =>\n"
    "      None\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardUninitVarInClassFieldInitRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8 =\n"
    "    match U8(1)\n"
    "    | let v: U8 if var k: U8; true =>\n"
    "      k = 2\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardNestedMatchReentrancyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k1: U8; c =>\n"
    "      match v\n"
    "      | let w: U8 if var k2: U8; c =>\n"
    "        k2 = 1\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "      k1 = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k2 is not assigned a value in all code paths",
    "Local variable k1 is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardMultipleUnassignedVarsBothReported)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var a: U8; var b: U8; c =>\n"
    "      a = 1\n"
    "      b = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "is not assigned a value in all code paths",
    "is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));

  bool saw_a = false;
  bool saw_b = false;

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
  {
    if(strstr(e->msg, "Local variable a ") != NULL)
      saw_a = true;
    else if(strstr(e->msg, "Local variable b ") != NULL)
      saw_b = true;
  }

  ASSERT_TRUE(saw_a);
  ASSERT_TRUE(saw_b);
}

TEST_F(ReferTest, MatchGuardMultipleVarsOnlyUnassignedReported)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var a: U8; var b: U8; a = 1; c =>\n"
    "      b = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable b is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardFieldValuePatternAstReplaceRejected)
{
  const char* src =
    "class C\n"
    "  let _field: U8 = 1\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | _field if var k: U8; c =>\n"
    "      k = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardUninitVarAssignedAndReadInBodySingleError)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c =>\n"
    "      k = 2\n"
    "      let y = k\n"
    "      y\n"
    "    else\n"
    "      0\n"
    "    end";

  const char* errs[] = {
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, MatchGuardJumpingGuardErrorNotMasked)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; return 0 =>\n"
    "      k = 1\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end";

  const char* errs[] = {
    "a match guard can't be an expression that jumps away with no value",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ReferTest, MatchGuardJumpingOperandAndGuardNotMasked)
{
  const char* src =
    "class C\n"
    "  fun f(): U8 =>\n"
    "    match return 0\n"
    "    | let v: U8 if var k: U8; return 0 =>\n"
    "      k = 1\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end";

  const char* errs[] = {
    "a match operand can't be an expression that jumps away with no value",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ReferTest, MatchGuardJumpingOperandAndPatternNotMasked)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    match return 0\n"
    "    | (return 0) if var k: U8; c =>\n"
    "      k = 1\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end";

  const char* errs[] = {
    "a match operand can't be an expression that jumps away with no value",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ReferTest, MatchGuardUninitVarAssignedBeforeGuardEndsAllowed)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun err_fn() ? => error\n"
    "  fun f1(x: U8): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; k = 1; k == 1 =>\n"
    "      k = 2\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f2(x: U8): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8 = 1; k == 1 =>\n"
    "      k = 2\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f3(x: U8, c: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8\n"
    "      if c then return 0 else k = 1; true end =>\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f4(x: U8): U8 ? =>\n"
    "    match x\n"
    "    | let v: U8 if err_fn()?; var k: U8; k = 1; true =>\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f5(x: U8): U8 ? =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; err_fn()?; k = 1; true =>\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f6(x: U8) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: K iso; k = K; Sink(consume k); true =>\n"
    "      k = K\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun f7(x: U8): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if true =>\n"
    "      var b: U8\n"
    "      b = 1\n"
    "      b\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f8(x: U8, c: Bool): U8 =>\n"
    "    var outer: U8\n"
    "    match x\n"
    "    | let v: U8 if if c then outer = 1 end; true =>\n"
    "      outer = 2\n"
    "      outer\n"
    "    else\n"
    "      outer = 3\n"
    "      outer\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, JumpingScopeUninitVarAssignedOnAllPathsCompiles)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun err_fn() ? => error\n"
    "  fun f1(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    if b then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f2(b: Bool): U8 =>\n"
    "    if var x: U8; b then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f3(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "  fun f4(b: Bool) =>\n"
    "    var x: U8\n"
    "    if b then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end\n"
    "  fun f5(a: Bool, b: Bool): U8 =>\n"
    "    if var x: U8; a then\n"
    "      x = 1\n"
    "      return x\n"
    "    elseif var y: U8; b then\n"
    "      x = 2\n"
    "      y = 2\n"
    "      return x + y\n"
    "    else\n"
    "      x = 3\n"
    "      y = 3\n"
    "      return x + y\n"
    "    end\n"
    "  fun f6(v: U8, b: Bool): U8 =>\n"
    "    match v\n"
    "    | 1 =>\n"
    "      var x: U8\n"
    "      if b then\n"
    "        x = 1\n"
    "        return x\n"
    "      else\n"
    "        x = 2\n"
    "        return x\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f7(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    then\n"
    "      x = 3\n"
    "    end\n"
    "  fun f8(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      try\n"
    "        if b then error end\n"
    "        return 1\n"
    "      else\n"
    "        if b then error end\n"
    "        return 2\n"
    "      then\n"
    "        let _: U8 = 0\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    then\n"
    "      x = 4\n"
    "    end\n"
    "  fun f9(b: Bool): U8 ? =>\n"
    "    var x: U8\n"
    "    try\n"
    "      error\n"
    "    else\n"
    "      error\n"
    "    then\n"
    "      x = 1\n"
    "    end\n"
    "  fun f10(b: Bool): U8 =>\n"
    "    try\n"
    "      var x: U8\n"
    "      if b then\n"
    "        x = 1\n"
    "        error\n"
    "      else\n"
    "        x = 2\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f11(b: Bool, v: (U8 | String)): U8 ? =>\n"
    "    var x: U8\n"
    "    err_fn()?\n"
    "    let n = v as U8\n"
    "    x = n\n"
    "    if b then return x else return x end\n"
    "  fun f12(v: (U8 | String)): U8 ? =>\n"
    "    var x: U8\n"
    "    try\n"
    "      error\n"
    "    else\n"
    "      err_fn()?\n"
    "      let n = v as U8\n"
    "      x = n\n"
    "      error\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "  fun f13(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    repeat\n"
    "      x = 1\n"
    "      return x\n"
    "    until\n"
    "      if b then return 0 else true end\n"
    "    end\n"
    "  fun f14(b: Bool): U8 =>\n"
    "    while\n"
    "      if b then return 0 end\n"
    "      if b then break 0 end\n"
    "      var x: U8\n"
    "      if b then break end\n"
    "      if b then continue end\n"
    "      true\n"
    "    do\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f15(b: Bool): U8 =>\n"
    "    while b do\n"
    "      if b then continue end\n"
    "      var x: U8\n"
    "      if b then\n"
    "        x = 1\n"
    "        break x\n"
    "      else\n"
    "        x = 2\n"
    "        continue\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f16(b: Bool): U8 ? =>\n"
    "    var x: U8\n"
    "    with d = D do\n"
    "      err_fn()?\n"
    "      x = 1\n"
    "      if b then error else return x end\n"
    "    end\n"
    "  fun f17(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      with d = D do\n"
    "        if b then error end\n"
    "        x = 1\n"
    "        return x\n"
    "      end\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f18(b: Bool): U8 =>\n"
    "    while var x: U8; b do\n"
    "      repeat\n"
    "        if b then break end\n"
    "      until true\n"
    "      else\n"
    "        x = 3\n"
    "        break x\n"
    "      end\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f19(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      repeat\n"
    "        if b then break end\n"
    "        x = 1\n"
    "        return x\n"
    "      until true\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f20(a: Bool, b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    while b do\n"
    "      if a then break else continue end\n"
    "    end\n"
    "    x = 1\n"
    "    if a then return x else return x end\n"
    "  fun f21(a: Bool, b: Bool) =>\n"
    "    while b do\n"
    "      var x: U8\n"
    "      try\n"
    "        if b then error end\n"
    "        if a then break else continue end\n"
    "      else\n"
    "        return\n"
    "      then\n"
    "        x = 1\n"
    "      end\n"
    "    end\n"
    "  fun f22(b: Bool) =>\n"
    "    let x: U8 = 0\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        try\n"
    "          var x: U8\n"
    "          if b then x = 1; error else x = 2; error end\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "    end\n"
    "  fun f25(b: Bool): U8 =>\n"
    "    while var x: U8; b do\n"
    "      x = 1\n"
    "      break x\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f26(): U8 =>\n"
    "    var x: U8\n"
    "    ifdef debug then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      compile_error \"nope\"\n"
    "    end\n"
    "  fun f27[T: Any #read](): U8 =>\n"
    "    var x: U8\n"
    "    iftype T <: U8 then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f28(v: U8): U8 =>\n"
    "    var x: U8\n"
    "    match v\n"
    "    | 1 =>\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f29(b: Bool) =>\n"
    "    repeat\n"
    "      var x: U8\n"
    "      if b then\n"
    "        x = 1\n"
    "        continue\n"
    "      else\n"
    "        x = 2\n"
    "        return\n"
    "      end\n"
    "    until true\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun f33(b: Bool): U8 =>\n"
    "    while\n"
    "      if b then break end\n"
    "      var x: U8\n"
    "      x = 1\n"
    "      true\n"
    "    do\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f35(b: Bool) =>\n"
    "    var k: K iso\n"
    "    if b then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      return\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      return\n"
    "    end\n"
    "  fun f36(b: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      if b then error end\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end\n"
    "  fun f37(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      try\n"
    "        if b then error end\n"
    "        return 1\n"
    "      else\n"
    "        return 2\n"
    "      then\n"
    "        if b then error end\n"
    "        x = 3\n"
    "      end\n"
    "    else\n"
    "      x = 4\n"
    "      return x\n"
    "    end\n"
    "actor A\n"
    "  let f: U8\n"
    "  new create(b: Bool) =>\n"
    "    var x: U8\n"
    "    f = 1\n"
    "    if b then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end\n"
    "  be msg(b: Bool) =>\n"
    "    var x: U8\n"
    "    if b then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, AllJumpingWithAndTryPropagationCompiles)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(b: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    with d = D do\n"
    "      k = K\n"
    "      if b then return else return end\n"
    "    end\n"
    "  fun f2(b: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    if (if b then k = K; true else false end) then\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    end\n"
    "  fun f3(b: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      try\n"
    "        if b then error end\n"
    "        return\n"
    "      else\n"
    "        return\n"
    "      then\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    until\n"
    "      let r: K tag = k\n"
    "      true\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(ReferTest, JumpingScopeUninitVarPartialCondBothReturnRejected)
{
  const char* src =
    "class C\n"
    "  fun run(c: Bool): String =>\n"
    "    var y: String\n"
    "    if (if c then y = \"a\"; true else false end) then\n"
    "      return \"t\"\n"
    "    else\n"
    "      return \"e\"\n"
    "    end\n"
    "  fun in_repeat(c: Bool) =>\n"
    "    var z: String\n"
    "    repeat\n"
    "      if (if c then z = \"a\"; true else false end) then\n"
    "        break\n"
    "      else\n"
    "        break\n"
    "      end\n"
    "    until true\n"
    "    else\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "Local variable y is not assigned a value in all code paths",
    "Local variable z is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, JumpingScopeUninitVarEarlierUnassignedReturnRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(a: Bool, b: Bool): U8 =>\n"
    "    if a then\n"
    "      var x: U8\n"
    "      if b then\n"
    "        x = 1\n"
    "      else\n"
    "        return 0\n"
    "      end\n"
    "      return x\n"
    "    end\n"
    "    0\n"
    "  fun f2(b: Bool): U8 =>\n"
    "    while var y: U8; if b then y = 1; true else return 0 end do\n"
    "      return y\n"
    "    else\n"
    "      return y\n"
    "    end";

  const char* errs[] = {
    "Local variable x is not assigned a value in all code paths",
    "Local variable y is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, JumpingScopeUninitVarTryThenPartialAndEarlyJumpRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    then\n"
    "      if b then x = 3 end\n"
    "    end\n"
    "  fun f2(b: Bool): U8 =>\n"
    "    var y: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    then\n"
    "      if b then return 0 end\n"
    "      y = 3\n"
    "    end\n"
    "  fun f3(b: Bool): U8 ? =>\n"
    "    var z: U8\n"
    "    try\n"
    "      error\n"
    "    else\n"
    "      error\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "  fun f4(a: Bool, b: Bool) =>\n"
    "    while b do\n"
    "      var w: U8\n"
    "      try\n"
    "        if b then error end\n"
    "        if a then break else continue end\n"
    "      else\n"
    "        return\n"
    "      then\n"
    "        if b then w = 1 end\n"
    "      end\n"
    "    end\n"
    "  fun f5(b: Bool): U8 ? =>\n"
    "    var u: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    then\n"
    "      if b then error end\n"
    "      u = 3\n"
    "    end\n"
    "  fun f6(b: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      if b then error end\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    then\n"
    "      if b then k = K; Sink(consume k) end\n"
    "    end";

  const char* errs[] = {
    "Local variable x is not assigned a value in all code paths",
    "Local variable y is not assigned a value in all code paths",
    "Local variable z is not assigned a value in all code paths",
    "Local variable w is not assigned a value in all code paths",
    "Local variable u is not assigned a value in all code paths",
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, JumpingScopeUninitVarMatchCaseAndGuardRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(v: U8, b: Bool): U8 =>\n"
    "    match v\n"
    "    | 1 =>\n"
    "      var x: U8\n"
    "      if b then x = 1; return x else return 0 end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f2(v: U8, b: Bool): U8 =>\n"
    "    match v\n"
    "    | let _: U8 if var g: U8; true =>\n"
    "      g = 1\n"
    "      return g\n"
    "    else\n"
    "      0\n"
    "    end";

  const char* errs[] = {
    "Local variable x is not assigned a value in all code paths",
    "Local variable g is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, JumpingScopeUninitVarWhileElseJumpRejected)
{
  const char* src =
    "class C\n"
    "  fun f(b: Bool): U8 =>\n"
    "    while b do\n"
    "      while var k: U8; b do\n"
    "        k = 1\n"
    "        return k\n"
    "      else\n"
    "        break 0\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(ReferTest, JumpingScopeUninitVarUnreachableRepeatElseJumpRejected)
{
  // The else clauses leave the method, an enclosing loop and the body of an
  // enclosing try.
  const char* src =
    "class C\n"
    "  fun f1(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    repeat\n"
    "      x = 1\n"
    "      return x\n"
    "    until\n"
    "      if b then return 0 else true end\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f2(a: Bool): U8 =>\n"
    "    while if a then break 0 end; var s: U8; true do\n"
    "      repeat None until true else s = 1; break 1 end\n"
    "      return 2\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "  fun f3(b: Bool): U8 =>\n"
    "    while var u: U8; b do\n"
    "      try\n"
    "        repeat\n"
    "          return 1\n"
    "        until true\n"
    "        else\n"
    "          error\n"
    "        end\n"
    "      else\n"
    "        u = 1\n"
    "        break 0\n"
    "      end\n"
    "    else\n"
    "      return 2\n"
    "    end";

  TEST_VERIFY_ERRORS_3(src, "unreachable code", "unreachable code",
    "unreachable code");
}

TEST_F(ReferTest, JumpingScopeUninitVarWhileEdgeCasesRejected)
{
  const char* src =
    "class C\n"
    "  fun f8(b: Bool): U8 =>\n"
    "    while\n"
    "      if b then break end\n"
    "      var v: U8\n"
    "      v = 1\n"
    "      true\n"
    "    do\n"
    "      return v\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f9(b: Bool): U8 =>\n"
    "    while\n"
    "      var s1: U8\n"
    "      if b then s1 = 1; break s1 end\n"
    "      var s2: U8\n"
    "      true\n"
    "    do\n"
    "      s2 = 1\n"
    "      return s2\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f10(a: Bool): U8 =>\n"
    "    repeat\n"
    "      if a then break end\n"
    "      return 0\n"
    "    until true\n"
    "    else\n"
    "      var d: U8\n"
    "      if a then d = 1; return d else return 1 end\n"
    "    end";

  const char* errs[] = {
    "Local variable v is not assigned a value in all code paths",
    "Local variable s2 is not assigned a value in all code paths",
    "Local variable d is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, JumpingScopeUninitVarIfContinueBreakAndErrorRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(a: Bool): U8 =>\n"
    "    if var x: U8; a then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f2(a: Bool, b: Bool): U8 =>\n"
    "    if a then\n"
    "      0\n"
    "    elseif var y: U8; b then\n"
    "      y = 1\n"
    "      return y\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool) =>\n"
    "    while a do\n"
    "      var c: U8\n"
    "      if b then\n"
    "        c = 1\n"
    "        return\n"
    "      else\n"
    "        continue\n"
    "      end\n"
    "    end\n"
    "  fun f4(a: Bool, b: Bool) =>\n"
    "    while a do\n"
    "      var d: U8\n"
    "      if b then\n"
    "        d = 1\n"
    "        return\n"
    "      else\n"
    "        break\n"
    "      end\n"
    "    end\n"
    "  fun f5(b: Bool): U8 ? =>\n"
    "    var e: U8\n"
    "    if b then e = 1; return e else error end\n"
    "  fun f6(b: Bool): U8 =>\n"
    "    try\n"
    "      var g: U8\n"
    "      if b then g = 1; error else error end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f7(a: Bool, b: Bool): U8 =>\n"
    "    if var p: U8; a then\n"
    "      p = 1\n"
    "      return p\n"
    "    elseif var q: U8; b then\n"
    "      q = 1\n"
    "      return q\n"
    "    else\n"
    "      p = 2\n"
    "      q = 2\n"
    "      return p + q\n"
    "    end\n"
    "  fun f8(b: Bool) =>\n"
    "    repeat\n"
    "      var r: U8\n"
    "      if b then\n"
    "        continue\n"
    "      else\n"
    "        r = 2\n"
    "        return\n"
    "      end\n"
    "    until true\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun f9(b: Bool) =>\n"
    "    let h: U8 = 0\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        try\n"
    "          var h: U8\n"
    "          if b then h = 1; error else error end\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "    end";

  const char* errs[] = {
    "Local variable x is not assigned a value in all code paths",
    "Local variable y is not assigned a value in all code paths",
    "Local variable c is not assigned a value in all code paths",
    "Local variable d is not assigned a value in all code paths",
    "Local variable e is not assigned a value in all code paths",
    "Local variable g is not assigned a value in all code paths",
    "Local variable p is not assigned a value in all code paths",
    "Local variable r is not assigned a value in all code paths",
    "Local variable h is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ReferTest, JumpingScopeUninitVarDeadJumpAfterJumpingIfOnlyUnreachable)
{
  const char* src =
    "class C\n"
    "  fun f1(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    if b then x = 1; return x else x = 2; return x end\n"
    "    if b then return 0 else return 0 end\n"
    "  fun f2(b: Bool): U8 =>\n"
    "    var y: U8\n"
    "    if (if b then y = 1; return y else y = 2; return y end) then\n"
    "      return 0\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f3(b: Bool): U8 =>\n"
    "    var z: U8\n"
    "    while\n"
    "      if b then z = 1; return z else z = 2; return z end\n"
    "      true\n"
    "    do\n"
    "      return 0\n"
    "    else\n"
    "      return 0\n"
    "    end";

  const char* errs[] = {
    "unreachable code",
    "a condition can't be an expression that jumps away with no value",
    "unreachable code",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ReferTest, JumpingScopeUninitVarConstructorIncompleteFieldRejected)
{
  // A return at the end is rejected at expr.
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create() =>\n"
    "    var x: U8\n"
    "    x = 1\n"
    "    return";

  const char* errs[] = {
    "use return only to exit early from a method, not at the end",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ReferTest,
  JumpingScopeUninitVarConstructorEarlyReturnIncompleteFieldRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    var x: U8\n"
    "    x = 1\n"
    "    if c then return end\n"
    "    f = 1";

  TEST_VERIFY_ERRORS_1(src,
    "all fields must be defined before constructor returns");
}

TEST_F(ReferTest, AllJumpingWithAndTryPropagationDeadConditionCompiles)
{
  // Nothing runs the condition, so its variables aren't checked.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(b: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      with d = D do\n"
    "        k = K\n"
    "        if b then return else return end\n"
    "      end\n"
    "    until\n"
    "      let r: K tag = k\n"
    "      true\n"
    "    end\n"
    "  fun f3(b: Bool) =>\n"
    "    var n: K iso = K\n"
    "    repeat\n"
    "      with d = D do\n"
    "        Sink(consume n)\n"
    "        if b then return else return end\n"
    "      end\n"
    "    until\n"
    "      let z: K tag = n\n"
    "      true\n"
    "    end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, AllJumpingWithAndTryPropagationWithContinueRejected)
{
  // A continue runs each condition. In f1, k has a value there.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(b: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      with d = D do\n"
    "        k = K\n"
    "        if b then return else continue end\n"
    "      end\n"
    "    until\n"
    "      let r: K tag = k\n"
    "      true\n"
    "    end\n"
    "  fun f3(b: Bool) =>\n"
    "    var n: K iso = K\n"
    "    repeat\n"
    "      with d = D do\n"
    "        Sink(consume n)\n"
    "        if b then return else continue end\n"
    "      end\n"
    "    until\n"
    "      let z: K tag = n\n"
    "      true\n"
    "    end";

  TEST_VERIFY_ERRORS_2(src,
    "identifier 'n' is consumed when the loop exits",
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, AllJumpingTryThenAssignReadInRepeatConditionCompiles)
{
  // Nothing runs the condition, so its variables aren't checked.
  const char* src =
    "class C\n"
    "  fun f(b: Bool) =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      try\n"
    "        if b then error end\n"
    "        return\n"
    "      else\n"
    "        return\n"
    "      then\n"
    "        x = 1\n"
    "      end\n"
    "    until\n"
    "      let y: U32 = x\n"
    "      true\n"
    "    end";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest,
  AllJumpingTryThenAssignReadInRepeatConditionWithContinueRejected)
{
  // A continue runs the condition.
  const char* src =
    "class C\n"
    "  fun f(b: Bool) =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      try\n"
    "        if b then error end\n"
    "        return\n"
    "      else\n"
    "        continue\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    until\n"
    "      let y: U32 = x\n"
    "      true\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, ConsumeFieldOnLeftSideRejected)
{
  // A later target writes the field in the first method and in the literal. In
  // the second method no later target does.
  const char* src =
    "class iso K\n"
    "primitive S\n"
    "  fun apply(k: K iso): K iso^ => consume k\n"
    "class H\n"
    "  var k: K iso = K\n"
    "  var j: H\n"
    "  new create(h: H) => j = h\n"
    "primitive P\n"
    "  fun field(x: H) =>\n"
    "    ((S(consume x.k); x.j).k, x.k) = (K, K)\n"
    "  fun not_written_after(x: H) =>\n"
    "    (x.k, (S(consume x.k); x.j).k) = (K, K)\n"
    "  fun literal(h: H) =>\n"
    "    object\n"
    "      var a: K iso = K\n"
    "      let b: U8 = (((S(consume a); h).k, a) = (K, K); 1)\n"
    "    end";

  TEST_ERRORS_3(src,
    "Cannot consume a field on the left-hand side of an assignment.",
    "consuming a field is only allowed if it is reassigned in the same "
    "expression",
    "Cannot consume a field on the left-hand side of an assignment.");
  DO(check_error_at(0, 10, 9));
  DO(check_error_at(1, 12, 14));
  DO(check_error_at(2, 16, 24));
}

TEST_F(ReferTest, CtorShorthandOnObjectFieldWithSimplifiedType)
{
  // Both types are C box.
  const char* src =
    "class C\n"
    "  new box create() => None\n"
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let o = object\n"
    "      var a: box->C = recover box C end\n"
    "      var b: Id[C box] = recover box C end\n"
    "      let r1: C box = (a = (consume a; a.create()); a)\n"
    "      let r2: C box = (b = (consume b; b.create()); b)\n"
    "    end\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, CtorShorthandOnObjectFieldWithViewpointAliasRejected)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "type Wrap[A: Any #read] is A->C ref\n"
    "class G[A: Con #read]\n"
    "  fun f(x: A->C ref) =>\n"
    "    let o = object\n"
    "      var a: Wrap[A] = x\n"
    "      let r: None = (a = (consume a; a.create()); None)\n"
    "    end\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(ReferTest, RepeatElseReadsDefinitionBeforeContinue)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): String =>\n"
    "    var x: String\n"
    "    repeat\n"
    "      x = \"a\"\n"
    "      if c then continue end\n"
    "    until true else x end\n"
    "    x\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, RepeatConditionDefinesForCodeAfterLoop)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U64 =>\n"
    "    var y: U64\n"
    "    var n: U64 = 0\n"
    "    repeat n = n + 1 until (y = n; n > 2) end\n"
    "    y\n";

  TEST_VERIFY_COMPILE(src);
}

TEST_F(ReferTest, RepeatConditionSkippedByBreakDoesNotDefine)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U64 =>\n"
    "    var y: U64\n"
    "    var n: U64 = 0\n"
    "    repeat n = n + 1; if c then break end until (y = n; n > 2) end\n"
    "    y\n";

  TEST_VERIFY_ERRORS_1(src,
    "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, CallReportsErrorsInSourceOrder)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    nope1.foo(nope2, nope3 where z = nope4)\n";

  TEST_ERRORS_4(src,
    "can't find declaration of 'nope1'",
    "can't find declaration of 'nope2'",
    "can't find declaration of 'nope3'",
    "can't find declaration of 'nope4'");
}

TEST_F(ReferTest, LibUseAliasNotVisibleInInheritingOrUnrelatedPackage)
{
  const char* ua =
    "primitive Thing\n"
    "  fun name(): String => \"ua.Thing\"\n";
  const char* lib =
    "use u = \"ua\"\n"
    "trait Foo\n"
    "  fun make(): String => u.Thing.name()\n";

  {
    SCOPED_TRACE("with_inheriting_class");
    add_module("ua", ua);
    add_module("lib", lib);
    const char* src =
      "use l = \"lib\"\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Bar.make()\n"
      "    u.Thing.name()\n"
      "class Bar is l.Foo\n";

    const char* errs[] = {"can't find declaration of 'u'", NULL};
    DO(test_expected_errors(src, "refer", errs));
    DO(check_error_source(0, 5, "u.Thing.name()"));
  }

  {
    SCOPED_TRACE("without_inheritor");
    TearDown();
    SetUp();
    add_module("ua", ua);
    add_module("lib", lib);
    const char* src =
      "use l = \"lib\"\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Bar.make()\n"
      "    u.Thing.name()\n";

    const char* errs[] = {
      "can't find declaration of 'Bar'",
      "can't find declaration of 'u'",
      NULL
    };
    DO(test_expected_errors(src, "refer", errs));
    DO(check_error_source(0, 4, "Bar.make()"));
    DO(check_error_source(1, 5, "u.Thing.name()"));
  }
}

TEST_F(ReferTest, DefaultArgumentReferencingParameterRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f(a: U8, b: U8 = a): U8 => b\n"
    "actor Main\n"
    "  new create(env: Env) => P.f(3)\n";

  const char* errs[] = {
    "can't reference a parameter in a default argument",
    NULL
  };
  DO(test_expected_errors(src, "refer", errs));
  DO(check_error_line(0, 2));
}

TEST_F(ReferTest, MatchCaptureUsedBeforeItsDeclarationRejected)
{
  // A tuple pattern matches from left to right, so a capture has no value
  // before the element that declares it. The refer pass checks the body of a
  // lambda or an object literal when the expr pass gets to it.
  for(const char* pattern : {
    "(m, let m: U8)",
    "((m, U8(1)), let m: U8)",
    "(({(): U8 => m })(), let m: U8)",
    "((object fun apply(): U8 => m end)(), let m: U8)"})
  {
    SCOPED_TRACE(pattern);
    TearDown();
    SetUp();

    std::string src =
      "primitive P\n"
      "  fun f(x: Any val) =>\n"
      "    match x\n"
      "    | ";
    src += std::string(pattern) + " => None\n    end";

    const char* errs[] = {"declaration of 'm' appears after use", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}
