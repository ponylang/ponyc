#include <gtest/gtest.h>
#include <platform.h>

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

  TEST_COMPILE(src);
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

  TEST_ERRORS_1(src,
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_ERRORS_2(src,
    "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(ReferTest, ConsumeVarReassign)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "c = consume c";

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
}

TEST_F(ReferTest, ConsumeVarReassignTry)
{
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

  TEST_ERRORS_2(src,
    "can't reassign to a consumed identifier in a try expression unless it is"
    " reassigned in the same expression",
    "left side must be something that can be assigned to");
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

  TEST_ERRORS_1(src,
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

  TEST_ERRORS_1(src,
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

  TEST_ERRORS_1(src,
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

  TEST_ERRORS_1(src,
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

  TEST_ERRORS_1(src,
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

  TEST_COMPILE(src);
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

  TEST_ERRORS_1(src,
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

  TEST_COMPILE(src);
}

TEST_F(ReferTest, RepeatLoopDefineVarAndUseInCondition)
{
  // From issue #2784
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "var n: U8\n"
        "repeat\n"
          "n = 5\n"
        "until (n > 2) end";

  TEST_COMPILE(src);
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

      "fun ref blah(d: Array[U8] iso, n: USize): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s, c.s.size())\n"
        "error";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

      "fun ref blah(d: Array[U8] iso, n: USize): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s, c.s.size())\n"
        "error";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

      "fun ref blah(d: Array[U8] iso, n: USize): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s, c.s.size())\n"
        "error";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

      "fun ref blah(d: Array[U8] iso, n: USize): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "var c: C = C\n"
        "c.s = blah(consume c.s, c.s.size())\n"
        "error";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

      "fun ref blah(d: Array[U8] iso, n: USize): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff() ? =>\n"
        "let c: C = C\n"
        "c.s = blah(consume c.s, c.s.size())\n"
        "error";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

      "fun ref blah(d: Array[U8] iso, n: USize): Array[U8] iso^ =>\n"
        "consume d\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = blah(consume c.s, c.s.size())\n"
        "error";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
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

    TEST_ERRORS_2(src,
      "can't use a consumed local or field in an expression",
      "consume must take 'this', a local, or a parameter");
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

  TEST_COMPILE(src);
}

TEST_F(ReferTest, TraitDefaultBodyWithAbstractTraitParam)
{
  // From issue #5833
  const char* src =
    "trait Concrete\n"
      "fun hello(env: Env) =>\n"
        "env.out.print(\"hello\")\n"

    "trait Abstract1\n"
      "fun hello(env: Env)\n"

    "actor Main is (Abstract1 & Concrete)\n"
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

  TEST_COMPILE(src);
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

  TEST_ERRORS_2(src,
    "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
}


TEST_F(ReferTest, ConsumeAfterAsCastInTryElse)
{
  // An `as` cast is a syntactic error point; consumes after it are
  // unreachable on the error path.
  const char* src =
    "trait T\n"
    "class iso C is T\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c: T = C\n"
        "var d = C\n"
        "try\n"
        "  c = c as C\n"
        "  let e = consume d\n"
        "else\n"
        "  let e = consume d\n"
        "end";

  TEST_COMPILE(src);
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

  TEST_ERRORS_2(src,
    "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_ERRORS_2(src,
    "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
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

  TEST_ERRORS_2(src,
    "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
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
        "let c: (T | C) = C\n"
        "let d = C\n"
        "try\n"
        "  let e = (consume d) as C\n"
        "else\n"
        "  let f = consume d\n"
        "end";

  TEST_ERRORS_2(src,
    "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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
      "fun id2(a: U32, b: U32): U32 => a\n"
      "fun ref test() =>\n"
        "c = id2(consume c, __loc.a.b)\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_COMPILE(src);

  const char* errs[] = {
    "couldn't find 'a' in anonymous type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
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


TEST_F(ReferTest, UndefinedFieldRhsWithLocMultiDotLhs)
{
  const char* src =
    "class Holder\n"
      "var c: U32\n"
      "new create() =>\n"
        "__loc.a.b = c\n"
        "c = 0\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "can't use an undefined variable in an expression");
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


TEST_F(ReferTest, ConsumeFieldAfterConsumeThis)
{
  const char* src =
    "class Holder\n"
      "var c: U32 = 0\n"
      "fun iso test() =>\n"
        "let x = consume this\n"
        "consume c\n"

    "actor Main\n"
      "new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "can't use a consumed 'this' in an expression");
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
    "      y.append(\"x\")\n"
    "    end";

  TEST_ERRORS_1(src,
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
    "      y.append(\"x\")\n"
    "    end";

  TEST_ERRORS_1(src,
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
    "    y.append(\"x\")\n"
    "    r";

  TEST_ERRORS_1(src,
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
    "      y.append(\"x\")\n"
    "    end\n"
    "    y.append(\"x\")";

  TEST_COMPILE(src);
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
    "      y.append(\"x\")\n"
    "    end";

  TEST_COMPILE(src);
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
    "    y.append(\"x\")";

  TEST_ERRORS_1(src,
    "can't use an undefined variable in an expression");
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
    "  fun f(n: USize) =>\n"
    "    var c = C\n"
    "    var i = n\n"
    "    while (c = P(consume c); i = i - 1; i > 0) do None end\n"
    "    repeat None until (c = P(consume c); true) end";

  TEST_COMPILE(src);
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

  TEST_ERRORS_1(src, "identifier 'c' is consumed when the loop exits");
}

TEST_F(ReferTest, BreakInWhileConditionSkipsLocalDeclaredLater)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    while (if c then break end; let s: String = \"x\"; false) do\n"
    "      \"\"\n"
    "    else\n"
    "      s\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, BreakInWhileConditionLeavesVariableUndefinedAfterLoop)
{
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var y: String\n"
    "    while (if c then break end; y = \"x\"; false) do None end\n"
    "    y";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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
    "    y.append(\"x\")";

  TEST_COMPILE(src);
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
    " do USize(0) else y.size() end";

  TEST_COMPILE(src);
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
    "    y.append(\"x\")";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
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

  TEST_ERRORS_1(src, "identifier 'c' is consumed when the loop exits");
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
    "    y.append(\"x\")";

  TEST_COMPILE(src);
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
    "    y.append(\"x\")";

  TEST_ERRORS_1(src,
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
    "      y.append(\"x\")\n"
    "    end\n"
    "    y = recover String end";

  TEST_ERRORS_1(src,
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
    "    y.append(\"x\")";

  TEST_ERRORS_1(src,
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

  TEST_ERRORS_1(src, "identifier 'c' is consumed when the loop exits");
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(ReferTest, ConsumeThisInLoopIsConsumedWhenLoopExits)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    while true do\n"
    "      consume this\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'this' is consumed when the loop exits");
}

TEST_F(ReferTest, ConsumeFieldPathBeforeBreakIsConsumedWhenLoopExits)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  new create(env: Env) =>\n"
    "    while true do\n"
    "      inner.c = (consume inner.c; break)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'inner.c' is consumed when the loop exits");
}

TEST_F(ReferTest, ConsumeFieldPathOfConditionLocalInLoopCondition)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    while (let i = Inner; i.c = consume i.c; false) do None end";

  TEST_COMPILE(src);
}

TEST_F(ReferTest, BreakWithValueOnlyInRepeatConditionSkipsElse)
{
  // Only a break without a value runs the else clause.
  const char* src =
    "class H\n"
    "  fun g(c: Bool): String =>\n"
    "    var x: String\n"
    "    let r = repeat\n"
    "      x = \"a\"; \"b\"\n"
    "    until (if c then break \"v\" end; true) else \"e\" end\n"
    "    r + x";

  TEST_COMPILE(src);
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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
    "    y.append(\"x\")";

  TEST_ERRORS_1(src,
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

  TEST_COMPILE(src);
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  // The expr pass reports a local left undefined in its scope.
  DO(test_compile(src, "expr"));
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

  // The expr pass reports a local left undefined in its scope.
  DO(test_compile(src, "expr"));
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

  TEST_COMPILE(src);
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}
