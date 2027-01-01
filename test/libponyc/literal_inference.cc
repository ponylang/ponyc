#include <gtest/gtest.h>
#include "util.h"

#include <algorithm>
#include <string>

// Literal type inference and limit checks.

#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

class LiteralTest : public PassTest
{
  protected:
    void check_type_for_assign(const char* type_name, token_id tk_type, const char* var, const char* src)
    {
      TEST_COMPILE(src);

      ast_t* x_type = type_of(var);      // Find type of x
      ast_t* x = ast_parent(x_type);     // Declaration of foo is parent of type
      ast_t* assign = ast_parent(x);     // Assignment is the parent of declaration of x
      ast_t* three = ast_child(assign);  // Literal is the first child of the assignment
      ast_t* type = ast_type(three);     // Finally we get to the type of the literal

      ASSERT_ID(tk_type, type);

      switch(tk_type) {
        case TK_NOMINAL:
          ASSERT_STREQ(type_name, ast_name(ast_childidx(type, 1)));  // Child index 1 of a nominal is the type name
          break;
        case TK_TYPEPARAMREF:
          ASSERT_STREQ(type_name, ast_name(ast_childidx(type, 0)));  // Child index 0 of a type param is the type name
          break;
        default:
          FAIL(); // Unexpected tk_type
      }
    }

    void check_type(const char* type_name, token_id tk_type, ast_t* ast)
    {
      ast_t* type = ast_type(ast);
      ASSERT_ID(tk_type, type);

      switch(tk_type)
      {
        case TK_NOMINAL:
          ASSERT_STREQ(type_name, ast_name(ast_childidx(type, 1)));  // Child index 1 of a nominal is the type name
          break;
        case TK_TYPEPARAMREF:
          ASSERT_STREQ(type_name, ast_name(ast_childidx(type, 0)));  // Child index 0 of a type param is the type name
          break;
        default:
          FAIL(); // Unexpected tk_type
      }
    }

    // Checks that `src` compiles, or gives the one error `error` if that isn't
    // NULL.
    void check_row(const std::string& src, const char* error)
    {
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), error);
      }
    }

    void check_trivial(const char* type_name, const char* value) {
      const char* src =
        "class Foo\n"
        "  fun f() =>\n"
        "    let x: ";

      std::string str(src);
      str.append(type_name).append(" = ").append(value);

      DO(check_type_for_assign(type_name, TK_NOMINAL, "x", str.c_str()));
    }


    void check_trivial_fail(const char* type_name, const char* value) {
      const char* src =
        "class Foo\n"
        "  fun f() =>\n"
        "    let x: ";

      std::string str(src);
      str.append(type_name).append(" = ").append(value);

      TEST_ERROR(str.c_str());
    }
};


// First the limitations.

TEST_F(LiteralTest, CantInfer_Op_IsLiterals)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    2 is 3";

  // Fails because type of literals cannot be determined. See #369.
  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Op_IsntLiterals)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    2 isnt 2";

  // Fails because type of literals cannot be determined. See #369.
  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Op_ExprIsLiteral)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    (1 + 2) is 3";

  // Fails because type of literals cannot be determined. See #369.
  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Op_IntAndFloat )
{
  const char* src =
    "class Foo10b\n"
    "  fun test(): I32 => 7 and 16.0\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Op_FloatAndInt )
{
  const char* src =
    "class Foo11b\n"
    "  fun test(): I32 => 7.0 and 16\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Op_FloatAndIntReturningFloat )
{
  const char* src =
    "class Foo12b\n"
    "  fun test(): F32 => 7.0 and 16\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Op_IntAndFloatReturningFloat )
{
  const char* src =
    "class Foo13b\n"
    "  fun test(): F32 => 7 and 16.0\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Op_EqualsLiterals )
{
  const char* src =
    "class Foo14b\n"
    "  fun test(): Bool => 34 == 79\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Let_FloatLiteralFromIntType)
{
  DO(check_trivial_fail("U8",   "3.0"));
  DO(check_trivial_fail("U16",  "3.0"));
  DO(check_trivial_fail("U32",  "3.0"));
  DO(check_trivial_fail("U64",  "3.0"));
  DO(check_trivial_fail("U128", "3.0"));

  DO(check_trivial_fail("I8",   "3.0"));
  DO(check_trivial_fail("I16",  "3.0"));
  DO(check_trivial_fail("I32",  "3.0"));
  DO(check_trivial_fail("I64",  "3.0"));
  DO(check_trivial_fail("I128", "3.0"));
}


TEST_F(LiteralTest, CantInfer_Let_NonNumericType)
{
  DO(check_trivial_fail("String", "3"));
  DO(check_trivial_fail("String", "3.0"));

  DO(check_trivial_fail("Bool", "3"));
  DO(check_trivial_fail("Bool", "3.0"));
}


TEST_F(LiteralTest, CantInfer_Let_NoType)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    let x = 17";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Let_AmbiguousUnion1)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    let x: (U8 | U32) = 17";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Let_AmbiguousUnion2)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    let x: (U8 | F32) = 17";  // could be either U8 or F32

  TEST_ERROR(src);
}

TEST_F(LiteralTest, CantInfer_Let_EmptyIntersection)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    let x: (U8 & U32) = 17\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Let_InsufficientlySpecifiedGeneric)
{
  const char* src =
    "class Foo[A]\n"
    "  new create() =>\n"
    "    let x: A = 17";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(LiteralTest, CantInfer_DefaultArg_InsufficientlySpecifiedGeneric)
{
  const char* src =
    "class Foo[A]\n"
    "  new create(field: A = 0) =>\n"
    "    None\n"
    "\n"
    "class Bar\n"
    "  new create() =>\n"
    "    let foo = Foo[U16]()";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}


TEST_F(LiteralTest, CantInfer_Parameter_AmbiguousUnion)
{
  const char* src =
    "class Foo3\n"
    "  fun run() => test(8)\n"
    "  fun test(a: (U8|U32)) => true\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Return_InvalidUnion )
{
  const char* src =
    "class Foo4\n"
    "  fun test(): ( Bool | String ) => 2\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, Array_UnambiguousUnion )
{
  const char* src =
    "class Foo5a\n"
    "  fun run() => test([8])\n"
    "  fun test(a: Array[ (String | I32) ] ): Bool => true\n";

  TEST_COMPILE(src);
}


TEST_F(LiteralTest, CantInfer_Match_LiteralMatchValue )
{
  const char* src =
    "class Foo10c\n"
    "  fun test(): Bool => \n"
    "    match 8\n"
    "    | I16 => true\n"
    "    end\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_Match_InvalidElse)
{
  const char* src =
    "class Foo11c\n"
    "  fun test(q: Bool): I16 => \n"
    "    match q\n"
    "    | true => 1\n"
    "    else\n"
    "      7.0\n"
    "    end\n";

  TEST_ERRORS_1(src, "Inferred possibly integer type I16 for float literal");
}


TEST_F(LiteralTest, CantInfer_Literal_Unused)
{
  const char* src =
    "class Foo12c\n"
    "  fun test(q: Bool): F64 ? => 79; error\n";

  TEST_ERROR(src);
}


TEST_F(LiteralTest, CantInfer_While_InvalidReturnValue)
{
  const char* src =
    "class Foo13c\n"
    "  fun test(): String =>\n"
    "    while true do\n"
    "      72\n"
    "    else\n"
    "      \"\"\n"
    "    end\n";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}


TEST_F(LiteralTest, CantInfer_While_InvalidElseValue )
{
  const char* src =
    "class Foo14c\n"
    "  fun test(): String =>\n"
    "    while true do\n"
    "      \"\"\n"
    "    else\n"
    "      63\n"
    "    end\n";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

// See #3531, inference wasn't being done across partial functions
TEST_F(LiteralTest, CantApply_Partial_Function)
{
  const char* src =
    "class Foo15c\n"
    "  fun test() => \n"
    "    1~add(1)\n";

    TEST_ERROR(src);
}



// Happy paths

TEST_F(LiteralTest, Let_AllNumericTypes)
{
  DO(check_trivial("U8",   "3"));
  DO(check_trivial("U16",  "3"));
  DO(check_trivial("U32",  "3"));
  DO(check_trivial("U64",  "3"));
  DO(check_trivial("U128", "3"));

  DO(check_trivial("I8",   "3"));
  DO(check_trivial("I16",  "3"));
  DO(check_trivial("I32",  "3"));
  DO(check_trivial("I64",  "3"));
  DO(check_trivial("I128", "3"));

  DO(check_trivial("F32",  "3"));
  DO(check_trivial("F64",  "3"));

  DO(check_trivial("F32",  "3.0"));
  DO(check_trivial("F64",  "3.0"));
}


TEST_F(LiteralTest, Let_UnambiguousUnion)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x: (U8 | String) = 3";

  TEST_COMPILE(src);

  DO(check_type("U8", TK_NOMINAL, numeric_literal(3)));
}


// TEST_F(LiteralTest, LetUnambiguousUnionBecauseFloatingLiteral)   -- FIXME currently fails
// {
//   const char* src =
//     "class Foo\n"
//     "  fun f() =>\n"
//     "    let x: (U128 | F64) = 36000.0";  // .0 forces this to be F64

//   DO(check_type_for_assign("F64", TK_NOMINAL, "x", src));
// }


TEST_F(LiteralTest, Let_UnionSameType)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x: (U8 | U8) = 3";

  TEST_COMPILE(src);

  DO(check_type("U8", TK_NOMINAL, numeric_literal(3)));
}


TEST_F(LiteralTest, Let_SufficientlySpecifiedGeneric)
{
  const char* src =
    "class Foo[A: U8]\n"
    "  new create() =>\n"
    "    let x: A = 17";

  TEST_COMPILE(src);

  DO(check_type("A", TK_TYPEPARAMREF, numeric_literal(17)));
}


TEST_F(LiteralTest, Let_Tuple)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    (let x: U8, let y: U32) = (8, 32)";

  TEST_COMPILE(src);

  DO(check_type("U8",  TK_NOMINAL, numeric_literal(8)));
  DO(check_type("U32", TK_NOMINAL, numeric_literal(32)));
}


TEST_F(LiteralTest, Let_NestedTuple)
{
  const char* src =
    "class Foo\n"
    "  new create() =>\n"
    "    ((let w: U8, let x: U16), (let y: U32, let z: U64)) = ((2, 3), (4, 5))";

  TEST_COMPILE(src);

  DO(check_type("U8",  TK_NOMINAL, numeric_literal(2)));
  DO(check_type("U16", TK_NOMINAL, numeric_literal(3)));
  DO(check_type("U32", TK_NOMINAL, numeric_literal(4)));
  DO(check_type("U64", TK_NOMINAL, numeric_literal(5)));
}


TEST_F(LiteralTest, Let_TupleOfGeneric)
{
  const char* src =
    "class Foo[A: U8, B: U32]\n"
    "  new create() =>\n"
    "    (let x: A, let y: A) = (16, 32)";

  TEST_COMPILE(src);

  DO(check_type("A", TK_TYPEPARAMREF, numeric_literal(16)));
  DO(check_type("A", TK_TYPEPARAMREF, numeric_literal(32)));
}


TEST_F(LiteralTest, Let_TupleOfGenericOfGeneric)
{
  const char* src =
    "class Foo[A: U8, B: U32]\n"
    "  new create() =>\n"
    "    (let x: A, let y: B) = (16, 32)";

  TEST_COMPILE(src);

  DO(check_type("A", TK_TYPEPARAMREF, numeric_literal(16)));
  DO(check_type("B", TK_TYPEPARAMREF, numeric_literal(32)));
}


TEST_F(LiteralTest, Let_GenericSubtype)
{
  const char* src =
    " class Foo[A: U8, B: A]\n"
    "  new create() =>\n"
    "    let x: B = 17";

  TEST_COMPILE(src);

  DO(check_type("B", TK_TYPEPARAMREF, numeric_literal(17)));
}


TEST_F(LiteralTest, Parameter_Simple)
{
  const char* src =
    "class Foo1\n"
    "  fun run() => test(128)\n"
    "  fun test(a: U128) => true\n";

  TEST_COMPILE(src);

  DO(check_type("U128", TK_NOMINAL, numeric_literal(128)));
}


TEST_F(LiteralTest, Parameter_SecondParameter)
{
  const char* src =
    "class Foo1a\n"
    "  fun run() => test(\"\", 128)\n"
    "  fun test(a: String, b: U128) => true\n";

  TEST_COMPILE(src);

  DO(check_type("U128",  TK_NOMINAL, numeric_literal(128)));
}


TEST_F(LiteralTest, Parameter_Tuple)
{
  const char* src =
    "class Foo2\n"
    "  fun run() => test((8, 32))\n"
    "  fun test(a: (U8, U32)) => true\n";

  TEST_COMPILE(src);

  DO(check_type("U8",  TK_NOMINAL, numeric_literal(8)));
  DO(check_type("U32", TK_NOMINAL, numeric_literal(32)));
}


TEST_F(LiteralTest, Parameter_NestedTuple)
{
  const char* src =
    "class Foo2a\n"
    "  fun run() => test((8, (\"\", 32)))\n"
    "  fun test(a: (U8, (String, U32)) ) => true\n";

  TEST_COMPILE(src);

  DO(check_type("U8",  TK_NOMINAL, numeric_literal(8)));
  DO(check_type("U32", TK_NOMINAL, numeric_literal(32)));
}


TEST_F(LiteralTest, Parameter_Union)
{
  const char* src =
    "class Foo4\n"
    "  fun run() => test(64)\n"
    "  fun test(a: (Bool | U64 | String) ) => true\n";

  TEST_COMPILE(src);

  DO(check_type("U64",  TK_NOMINAL, numeric_literal(64)));
}


TEST_F(LiteralTest, Parameter_TupleOfUnions)
{
  const char* src =
    "class Foo7\n"
    "  fun run() => test((8, 32))\n"
    "  fun test(a: ((U8 | String), (Bool | U32)) ) => true\n";

  TEST_COMPILE(src);

  DO(check_type("U8",  TK_NOMINAL, numeric_literal(8)));
  DO(check_type("U32", TK_NOMINAL, numeric_literal(32)));
}


TEST_F(LiteralTest, Parameter_Generic)
{
  const char* src =
    "class Foo5[A : U8]\n"
    "  fun run() => test(8)\n"
    "  fun test(a: A) => true\n";

  TEST_COMPILE(src);

  DO(check_type("A",  TK_TYPEPARAMREF, numeric_literal(8)));
}


TEST_F(LiteralTest, Parameter_TupleOfUnionOfGeneric)
{
  const char* src =
    "class Foo7a[A : U32]\n"
    "  fun run() => test((79, 1032))\n"
    "  fun test(a: (U8, (String | A)) ) => true\n";

  TEST_COMPILE(src);

  DO(check_type("U8", TK_NOMINAL, numeric_literal(79)));
  DO(check_type("A",  TK_TYPEPARAMREF, numeric_literal(1032)));
}


TEST_F(LiteralTest, Parameter_GenericSubtype)
{
  const char* src =
    "class Foo6[A : U8, B: A]\n"
    "  fun run() => test(8)\n"
    "  fun test(a: B) => true\n";

  TEST_COMPILE(src);

  DO(check_type("B", TK_TYPEPARAMREF, numeric_literal(8)));
}


TEST_F(LiteralTest, Return_Simple)
{
  const char* src =
    "class Foo1\n"
    "  fun test(): U128 => 17\n";

  TEST_COMPILE(src);

  DO(check_type("U128", TK_NOMINAL, numeric_literal(17)));
}


TEST_F(LiteralTest, Return_TupleOfUnionOfGeneric)
{
  const char* src =
    "class Foo2[A]\n"
    "  fun test(): (String, (U8|A)) => (\"\", 2)\n";

  TEST_COMPILE(src);

  DO(check_type("U8", TK_NOMINAL, numeric_literal(2)));
}


TEST_F(LiteralTest, Return_UnionOfTuple)
{
  const char* src =
    "class Foo3\n"
    "  fun test(): ( (String, U32) | (U16, String) ) => (\"\", 2)\n";

  TEST_COMPILE(src);

  DO(check_type("U32", TK_NOMINAL, numeric_literal(2)));
}


TEST_F(LiteralTest, UseReturn_Simple)
{
  const char* src =
    "class Foo10\n"
    "  fun run() => 8 * test()\n"
    "  fun test(): U8 => 2\n";

  TEST_COMPILE(src);

  DO(check_type("U8", TK_NOMINAL, numeric_literal(8)));
}


TEST_F(LiteralTest, UseReturn_Tuple)
{
  const char* src =
    "class Foo11\n"
    "  fun run() => 8 * test()._2\n"
    "  fun test(): (String, I16) => (\"\", 16)\n";

  TEST_COMPILE(src);

  DO(check_type("I16", TK_NOMINAL, numeric_literal(8)));
}


TEST_F(LiteralTest, Type_Simple)
{
  const char* src =
    "type T is ( (String, U32) | (U16, String) )\n"
    "\n"
    "class Foo1t\n"
    "  fun test(): T => (\"\", 2)\n";

  TEST_COMPILE(src);

  DO(check_type("U32", TK_NOMINAL, numeric_literal(2)));
}


TEST_F(LiteralTest, Array_Simple)
{
  const char* src =
    "class Foo1a\n"
    "  fun test(): Array[U8] => [8]\n";

  TEST_COMPILE(src);

  DO(check_type("U8", TK_NOMINAL, numeric_literal(8)));
}


TEST_F(LiteralTest, Array_Parameter)
{
  const char* src =
    "class Foo2a\n"
    "  fun run() => test([8])\n"
    "  fun test(a: Array[I32]): Bool => true\n";

  TEST_COMPILE(src);

  DO(check_type("I32", TK_NOMINAL, numeric_literal(8)));
}


TEST_F(LiteralTest, Array_ParameterOfUnionOfArray)
{
  const char* src =
    "class Foo3a\n"
    "  fun run() => test([8])\n"
    "  fun test(a: (Array[String] | Array[I32]) ): Bool => true\n";

  TEST_COMPILE(src);

  DO(check_type("I32", TK_NOMINAL, numeric_literal(8)));
}


TEST_F(LiteralTest, Array_ParameterOfArrayOfUnion)
{
  const char* src =
    "class Foo4a\n"
    "  fun run() => test([8; \"\"])\n"
    "  fun test(a: Array[ (String | I32) ] ): Bool => true\n";

  TEST_COMPILE(src);

  DO(check_type("I32", TK_NOMINAL, numeric_literal(8)));
}


TEST_F(LiteralTest, Op_MulLiterals)
{
  const char* src =
    "class Foo1b\n"
    "  fun test(): I64 => 64 * 79\n";

  TEST_COMPILE(src);

  DO(check_type("I64", TK_NOMINAL, numeric_literal(64)));
  DO(check_type("I64", TK_NOMINAL, numeric_literal(79)));
}


TEST_F(LiteralTest, Op_XorLiterals)
{
  const char* src =
    "class Foo2b\n"
    "  fun test(): I64 => 64 xor 79\n";

  TEST_COMPILE(src);

  DO(check_type("I64", TK_NOMINAL, numeric_literal(64)));
  DO(check_type("I64", TK_NOMINAL, numeric_literal(79)));
}


TEST_F(LiteralTest, Op_VarOrLiteral)
{
  const char* src =
    "class Foo2ba\n"
    "  fun test(y: I64): I64 => y or 79\n";

  TEST_COMPILE(src);

  DO(check_type("I64", TK_NOMINAL, numeric_literal(79)));
}


TEST_F(LiteralTest, Op_VarEqualsLiteral)
{
  const char* src =
    "class Foo4b\n"
    "  fun test(y: I32): Bool => y == 79\n";

  TEST_COMPILE(src);

  DO(check_type("I32", TK_NOMINAL, numeric_literal(79)));
}


TEST_F(LiteralTest, Op_LiteralEqualsVar)
{
  const char* src =
    "class Foo5b\n"
    "  fun test(y: I32): Bool => 79 == y\n";

  TEST_COMPILE(src);

  DO(check_type("I32", TK_NOMINAL, numeric_literal(79)));
}


TEST_F(LiteralTest, Op_ParameterOfTupleOfAnd)
{
  const char* src =
    "class Foo3b\n"
    "  fun run() => test((\"\", 64 and 79))\n"
    "  fun test(a: (String, I64)) : Bool => true\n";

  TEST_COMPILE(src);

  DO(check_type("I64", TK_NOMINAL, numeric_literal(64)));
  DO(check_type("I64", TK_NOMINAL, numeric_literal(79)));
}


TEST_F(LiteralTest, If_Simple)
{
  const char* src =
   "class Foo1c\n"
    "  fun test(): USize => if true then 79 elseif false then 234 else 123 end\n";

  TEST_COMPILE(src);

  DO(check_type("USize", TK_NOMINAL, numeric_literal(79)));
  DO(check_type("USize", TK_NOMINAL, numeric_literal(234)));
  DO(check_type("USize", TK_NOMINAL, numeric_literal(123)));
}


TEST_F(LiteralTest, Match_ResultInt)
{
  const char* src =
    "class Foo2c\n"
    "  fun test(q: Bool): I16 => \n"
    "    match q\n"
    "    | true => 1\n"
    "    else\n"
    "      7\n"
    "    end\n";

  TEST_COMPILE(src);

  DO(check_type("I16", TK_NOMINAL, numeric_literal(1)));
  DO(check_type("I16", TK_NOMINAL, numeric_literal(7)));
}


TEST_F(LiteralTest, Match_ResultIntUnreachable)
{
  const char* src =
    "class Foo2c\n"
    "  fun test(q: Bool): I16 => \n"
    "    match q\n"
    "    | true => 1\n"
    "    | false => 7\n"
    "    else\n"
    "      11\n"
    "    end\n";

  TEST_ERRORS_1(src, "match is exhaustive, the else clause is unreachable");
}


TEST_F(LiteralTest, Match_ResultFloat)
{
  const char* src =
    "class Foo3c\n"
    "  fun test(q: Bool): F64 => \n"
    "    match q\n"
    "    | true => 1\n"
    "    else\n"
    "      7\n"
    "    end\n";

  TEST_COMPILE(src);

  DO(check_type("F64", TK_NOMINAL, numeric_literal(1)));
  DO(check_type("F64", TK_NOMINAL, numeric_literal(7)));
}


TEST_F(LiteralTest, Match_PatternTuple)
{
  const char* src =
    "class Foo4c\n"
    "  fun test(q: (U16, F32)): Bool => \n"
    "    match q\n"
    "    | (16, 17) => true\n"
    "    | (32, 33) => false\n"
    "    else\n"
    "      false\n"
    "    end\n";

  TEST_COMPILE(src);

  DO(check_type("U16", TK_NOMINAL, numeric_literal(16)));
  DO(check_type("U16", TK_NOMINAL, numeric_literal(32)));
  DO(check_type("F32", TK_NOMINAL, numeric_literal(17)));
  DO(check_type("F32", TK_NOMINAL, numeric_literal(33)));
}


TEST_F(LiteralTest, Try_ErrorBodyElseLiteral)
{
  const char* src =
    "class Foo5c\n"
    "  fun test(): F64 => try error else 73 end\n";

  TEST_COMPILE(src);

  DO(check_type("F64", TK_NOMINAL, numeric_literal(73)));
}


TEST_F(LiteralTest, Try_ExpressionBody)
{
  const char* src =
    "class Foo6c\n"
    "  fun run() => test(true)\n"
    "  fun test(q: Bool): F64 => try if q then 166 else error end else 73 end\n";

  TEST_COMPILE(src);

  DO(check_type("F64", TK_NOMINAL, numeric_literal(166)));
  DO(check_type("F64", TK_NOMINAL, numeric_literal(73)));
}


TEST_F(LiteralTest, While_TupleResultBreakHasValue)
{
  const char* src =
    "class Foo7c\n"
    "  fun test(): (U128, Bool) =>\n"
    "    while true do\n"
    "      if false then\n"
    "        (72 * 16, true)\n"
    "      else\n"
    "        break (14, true)\n"
    "      end\n"
    "    else\n"
    "      (63 / 12, false)\n"
    "    end\n";

  TEST_COMPILE(src);

  DO(check_type("U128", TK_NOMINAL, numeric_literal(72)));
  DO(check_type("U128", TK_NOMINAL, numeric_literal(16)));
  DO(check_type("U128", TK_NOMINAL, numeric_literal(14)));
  DO(check_type("U128", TK_NOMINAL, numeric_literal(63)));
  DO(check_type("U128", TK_NOMINAL, numeric_literal(12)));
}


TEST_F(LiteralTest, While_TupleResultBreakHasNoValue)
{
  const char* src =
    "class Foo8c\n"
    "  fun test(): (None | (U128, Bool)) =>\n"
    "    while true do\n"
    "      if false then\n"
    "        (72 * 16, true)\n"
    "      else\n"
    "        break\n"
    "      end\n"
    "    else\n"
    "      (63 / 12, false)\n"
    "    end\n";

  TEST_COMPILE(src);

  DO(check_type("U128", TK_NOMINAL, numeric_literal(72)));
  DO(check_type("U128", TK_NOMINAL, numeric_literal(16)));
  DO(check_type("U128", TK_NOMINAL, numeric_literal(63)));
  DO(check_type("U128", TK_NOMINAL, numeric_literal(12)));
}


TEST_F(LiteralTest, For_Simple)
{
  const char* src =
    "class Foo9c\n"
    "  fun test(q: Array[String], r: Bool): U64 =>\n"
    "    for x in q.values() do\n"
    "      if r then 3 else 4 end\n"
    "    else\n"
    "      0\n"
    "    end\n";

  TEST_COMPILE(src);

  DO(check_type("U64", TK_NOMINAL, numeric_literal(3)));
  DO(check_type("U64", TK_NOMINAL, numeric_literal(4)));
  DO(check_type("U64", TK_NOMINAL, numeric_literal(0)));
}

TEST_F(LiteralTest, InheritedMethod_PossiblyIntegerErrorUsesSourceName)
{
  // The error is reported once, for the trait's method, and shows the name
  // written in the trait.
  const char* src =
    "trait T\n"
    "  fun f[N: (Number & Real[N] val)](): N => 1.5\n"

    "class C is T";

  const char* errs[] = {
    "Inferred possibly integer type N for float literal",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}


// The type X->Y->Z is a viewpoint whose right side is a viewpoint.
TEST_F(LiteralTest, Let_NestedViewpoint)
{
  const char* src =
    "class G[X: Con #read, Y: Con #read, Z: (Real[Z] val & Number)]\n"
    "  fun bar() =>\n"
    "    let a: X->Y->Z = 2";

  TEST_COMPILE(src);
  DO(check_type("Z", TK_TYPEPARAMREF, numeric_literal(2)));
}

// The left side of a viewpoint can change the capability of an interface, and
// that decides which numbers fit.
static std::string viewpoint_param(const char* type, const char* arg)
{
  return std::string("type R is Real[U8] ref\n"
    "interface I[S: Con #read]\n"
    "  fun f(x: ") + type + ")\n"
    "class Foo10\n"
    "  fun test[S: Con #read](i: I[S] val) =>\n"
    "    i.f(" + arg + ")\n";
}

TEST_F(LiteralTest, Argument_InterfaceInNestedViewpoint)
{
  for(const char* type : {"this->S->Real[U8] ref", "this->S->R",
    "(this->S->Real[U8] ref | None)", "this->S->(Real[U8] ref & Any ref)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();

    std::string src = viewpoint_param(type, "79");
    TEST_COMPILE(src.c_str());
    DO(check_type("U8", TK_NOMINAL, numeric_literal(79)));
  }

  TearDown();
  SetUp();

  std::string src = viewpoint_param("(String, this->S->Real[U8] ref)",
    "(\"\", 79)");
  TEST_COMPILE(src.c_str());
  DO(check_type("U8", TK_NOMINAL, numeric_literal(79)));
}

TEST_F(LiteralTest, Is_ViewpointThroughTypeParameter)
{
  const char* src =
    "class Foo10\n"
    "  fun test[S: Con #read](x: S->U8): Bool => x is 79\n";

  TEST_COMPILE(src);

  DO(check_type("U8", TK_NOMINAL, numeric_literal(79)));
}

TEST_F(LiteralTest, Argument_AmbiguousInterfaceInNestedViewpoint)
{
  for(const char* type : {"this->S->Any ref", "(U16 | this->S->Any ref)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();

    TEST_ERRORS_1(viewpoint_param(type, "1").c_str(),
      "Multiple possible types for literal");
  }
}

// Each % in these is a branch, and the 2 is a literal in another one. The
// result isn't used.
static const char* const discarded_branches[] = {
  "if c then % else 2 end",
  "if c then 2 else % end",
  "if c then 2 elseif d then % else None end",
  "if c then % elseif d then 2 else None end",
  "match c | true => % else 2 end",
  "match c | true => 2 else % end",
  "ifdef linux then % else 2 end",
  "iftype A <: U8 then % else 2 end",
  "try if c then error end; % else 2 end",
  "while c do 2 else % end",
  "while c do if d then break (%) end; 2 else None end",
  "while c do if d then break 2 end; % else None end",
  "repeat if d then continue end; 2 until c else % end",
  "for i in a.values() do % else 2 end",
  "if c then (if d then % else U8(3) end) else 2 end",
  "if c then if d then U8(3) else % end else 2 end",
  "if c then match d | true => % else U8(3) end else 2 end",
  "if c then while d do U8(3) else % end else 2 end",
  "if c then try % then None end else 2 end",
  "if c then with w = D do % end else 2 end",
  "if c then % else while d do if c then break 2 end; None else None end end"};

static std::string discarded_branch(const char* control, const char* branch)
{
  std::string src =
    "class C\n"
    "  var f: U8\n"
    "  var g: U8 = 0\n"
    "  new create[A](c: Bool, d: Bool, a: Array[U8]) =>\n"
    "    var unassigned: U8\n"
    "    var assigned: U8 = 0\n"
    "    var consumed: U8 = 0\n"
    "    consume consumed\n"
    "    ";
  std::string s = control;
  s.replace(s.find('%'), 1, branch);
  return src + s + "\n"
    "    consumed = 0\n"
    "    unassigned = 0\n"
    "    f = unassigned + assigned\n"
    "primitive D\n"
    "  fun dispose() => None\n";
}


TEST_F(LiteralTest, DiscardedBranchWithNoValueGivesNoType)
{
  for(const char* control : discarded_branches)
  {
    for(const char* branch : {"let x: U8 = 1", "var x: U8 = 1", "let x = U8(1)",
      "_ = U8(1)", "let _: U8 = 1", "(let x: U8, let y: U8) = (1, 1)",
      "(assigned, _) = (1, U8(1))", "(assigned, let x: U8) = (1, 1)",
      "((let x: U8)) = 1", "unassigned = 1",
      "consumed = 1", "f = 1", "(let x: U8 = 1)",
      "None; let x: U8 = 1"})
    {
      SCOPED_TRACE(std::string(control) + " with " + branch);
      TearDown();
      SetUp();

      TEST_ERRORS_1(discarded_branch(control, branch).c_str(),
        "Cannot infer type of unused literal");
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchWithValueGivesType)
{
  for(const char* control : discarded_branches)
  {
    for(const char* branch : {"U8(1)", "assigned = 1", "g = 1",
      "let x: U8 = 1; x"})
    {
      SCOPED_TRACE(std::string(control) + " with " + branch);
      TearDown();
      SetUp();
      TEST_COMPILE(discarded_branch(control, branch).c_str());
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchWithNoValueLeavesOtherBranches)
{
  // The type comes from another branch of the same expression, or from a branch
  // of an outer one.
  for(const char* control : {
    "if c then 2 elseif d then U8(3) else % end",
    "if c then % elseif d then 2 else U8(3) end",
    "match assigned | 1 => 2 | 2 => % else U8(3) end",
    "if c then (if d then 2 elseif c then U8(3) else % end) else None end",
    "if c then (if d then 2 elseif c then U8(3) else % end) else \"a\" end",
    "if c then (if d then 2 elseif c then U8(3) else % end) else U8(4) end",
    "if c then (if d then 2 else % end) else U8(3) end",
    "if c then (if d then 2 else % end) elseif d then \"a\" else U8(3) end",
    "if c then (2, U8(3)) elseif d then % else (U8(4), U8(5)) end"})
  {
    for(const char* branch : {"let x: U16 = 1", "_ = U16(1)", "f = 1"})
    {
      SCOPED_TRACE(std::string(control) + " with " + branch);
      TearDown();
      SetUp();
      TEST_COMPILE(discarded_branch(control, branch).c_str());
    }
  }
}


// A program that has `code` where x is a `U8` in the state that `state` names,
// followed by an unused literal beside an assignment to x.
static std::string literal_beside_x(const std::string& state,
  const std::string& code)
{
  bool field = state == "field";
  std::string before = field ? "None" :
    (state == "consumed") ? "var x: U8 = 0; consume x" : "var x: U8";

  return std::string("class C\n") +
    (field ? "  var x: U8\n" : "") +
    "  new create(c: Bool, u: (U8 | None), e: E, o: O ref) =>\n"
    "    " + before + "\n"
    "    " + code + "\n"
    "    if c then x = 1 else 2 end\n"
    "    x = 3\n"
    "class O\n"
    "  var f: Bool = true\n"
    "  fun ref g(x: Bool): O ref => this\n"
    "primitive Op\n"
    "  fun op_and(x: U8): U8 => x\n"
    "primitive E1\n"
    "primitive E2\n"
    "type E is (E1 | E2)\n";
}


TEST_F(LiteralTest, DiscardedBranchWhereVariableMayHaveNoValue)
{
  // Some way through each of these leaves x without a value.
  for(const char* code : {
    "None",
    "if c then x = 1 end",
    "try if c then error end else x = 1 end",
    "if c and (x = 1; true) then None end",
    "if c or (x = 1; true) then None end",
    "match u | let n: U8 => x = n end",
    "match u | let n: U8 => x = n | None => None end",
    "match u | let n: U8 => return | let n: None => None end",
    "match e | E1 => x = 1 | E2 => None end",
    "while c do x = 1 end",
    "while true do match u | let n: U8 => x = n; break | None => x = 1; break "
      "end end",
    "repeat if c then break end; x = 1 until c end",
    "repeat None until c and (x = 1; c) end",
    "try if c then error end; x = 1 end",
    "try x = 1; if c then error end else None end; consume x"})
  {
    for(const char* state : {"unassigned", "consumed", "field"})
    {
      // A field can't be consumed on its own, or left unset by a return.
      if((strcmp(state, "field") == 0) &&
        ((strstr(code, "consume") != NULL) || (strstr(code, "return") != NULL)))
        continue;

      SCOPED_TRACE(std::string(state) + ": " + code);
      TearDown();
      SetUp();

      TEST_ERRORS_1(literal_beside_x(state, code).c_str(),
        "Cannot infer type of unused literal");
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchWhereVariableHasValue)
{
  // Each of these gives x a value on every path that reaches its end.
  for(const char* code : {
    "x = 1",
    "if c then x = 1 else x = 2 end",
    "if (x = 1; c) and c then None end",
    "match u | let n: U8 => x = n else x = 0 end",
    "match e | E1 => x = 1 | E2 => x = 2 end",
    "while (x = 1; c) do None end",
    "repeat if c then x = 1; break end; x = 2 until c end",
    "repeat if c then x = 1; continue end; x = 2 until c else None end",
    "repeat x = 1; if c then continue end until c else None end",
    "repeat if c then x = 1; continue else x = 2; continue end until c else "
      "None end",
    "repeat if c then x = 1; continue end; return until c else None end",
    "try if c then error end; x = 1 else x = 2 end",
    "try if c then error end then x = 1 end"})
  {
    for(const char* state : {"unassigned", "consumed", "field"})
    {
      // A return can't leave a field unset.
      if((strcmp(state, "field") == 0) && (strstr(code, "return") != NULL))
        continue;

      SCOPED_TRACE(std::string(state) + ": " + code);
      TearDown();
      SetUp();
      DO(test_compile(literal_beside_x(state, code).c_str(), "verify"));
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchTypedBeforeCodeThatRunsFirst)
{
  // The arguments run before the receiver, and the value of an assignment
  // before its target. The compiler types them the other way round.
  const char* branch = "(if c then x = 1 else 2 end; o)";
  const char* every = "match u | let n: U8 => x = n | None => x = 0 end; true";

  for(const std::string& code : {
    std::string(branch) + ".g((" + every + "))",
    std::string(branch) + ".g((match u | let n: U8 => x = n else x = 0 end; "
      "true))",
    std::string(branch) + ".g((Op and (x = 1; U8(1)); true))",
    std::string(branch) + ".g((x = 1; true))",
    std::string(branch) + ".f = (" + every + ")",
    std::string(branch) + ".f = (x = 1; true)",
    std::string("let p = ") + branch + "~g((" + every + "))"})
  {
    SCOPED_TRACE(code);
    TearDown();
    SetUp();
    DO(test_compile(literal_beside_x("unassigned", code).c_str(), "verify"));
  }

  // These leave x without a value whatever the types are.
  for(const char* arg : {
    "true",
    "match u | let n: U8 => x = n else None end; true",
    "match u | let n: U8 => None else x = 0 end; true",
    "match u | let n: U8 => x = n | None => None end; true"})
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();

    std::string code = std::string(branch) + ".g((" + arg + ")); x = 1";
    TEST_ERRORS_1(literal_beside_x("unassigned", code).c_str(),
      "Cannot infer type of unused literal");
  }
}


TEST_F(LiteralTest, DiscardedBranchBesideEachKindOfNumber)
{
  struct { const char* type; const char* number; } cases[] = {
    {"U8", "2"}, {"U32", "'a'"}, {"F64", "2.5"}, {"F64", "-2.5"},
    {"U8", "2 + 3"}, {"U8", "(None; 2)"}, {"U8", "(if d then 2 else 3 end)"}};

  for(auto& t : cases)
  {
    for(bool ok : {true, false})
    {
      SCOPED_TRACE(std::string(t.number) + (ok ? " with" : " without") +
        " a value");
      TearDown();
      SetUp();

      std::string src = std::string(
        "class C\n"
        "  fun f(c: Bool, d: Bool) =>\n"
        "    var x: ") + t.type + (ok ? " = 1" : "") + "\n"
        "    if c then x = 1 else " + t.number + " end\n"
        "    x = 1\n";

      if(ok)
      {
        DO(test_compile(src.c_str(), "verify"));
      }
      else
      {
        TEST_ERRORS_1(src.c_str(), "Cannot infer type of unused literal");
      }
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchWithTupleTargets)
{
  // The assignment has a value only when every target has one.
  struct { const char* branch; const char* literal; bool ok; } cases[] = {
    {"(a, b) = (1, 1)", "(2, 2)", true},
    {"(a, x) = (1, 1)", "(2, 2)", false},
    {"(x, a) = (1, 1)", "(2, 2)", false},
    {"(a, (b, x)) = (1, (1, 1))", "(2, (2, 2))", false},
    // The right side runs before the target gets its value.
    {"a = (consume a) + 1", "2", false},
    {"f = (consume f) + 1", "2", false},
    {"o.f = (consume o.f) + 1", "2", false},
    {"f = 1", "2", true},
    {"o.f = 1", "2", true},
    {"a = (b = 1)", "2", true},
    {"a = (consume b)", "2", true}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.branch);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class C\n"
      "  var f: U8 = 0\n"
      "  fun ref g(c: Bool, o: C ref) =>\n"
      "    var x: U8\n"
      "    var a: U8 = 0\n"
      "    var b: U8 = 0\n"
      "    if c then ") + t.branch + " else " + t.literal + " end\n"
      "    a = 1; b = 1; x = 1\n";

    if(t.ok)
    {
      DO(test_compile(src.c_str(), "verify"));
    }
    else
    {
      TEST_ERRORS_1(src.c_str(), "Cannot infer type of unused literal");
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchWithOtherVariableAssignedBefore)
{
  // Only an earlier value of the assignment's own targets counts.
  struct { const char* code; bool ok; } cases[] = {
    {"f = 1; if c then f = 1 else 2 end", true},
    {"o.f = 1; if c then f = 1 else 2 end", false},
    {"g = 1; if c then f = 1 else 2 end", false},
    {"var y: U8; var z: U8 = 1; if c then y = 1 else 2 end; y = z", false},
    // A field of the object that a field holds has a value.
    {"h = H; if c then h.f = 1 else 2 end", true},
    {"var y: U8; var z: U8; "
      "if c then y = 1; z = 1 else y = 2; z = 2 end; "
      "if c then (y, z) = (1, 1) else (2, 2) end", true}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.code);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class C\n"
      "  var f: U8\n"
      "  var g: U8\n"
      "  var h: H\n"
      "  new create(c: Bool, o: C ref) =>\n"
      "    ") + t.code + "\n"
      "    f = 3; g = 3; h = H\n"
      "class H\n"
      "  var f: U8 = 0\n";

    if(t.ok)
    {
      DO(test_compile(src.c_str(), "verify"));
    }
    else
    {
      TEST_ERRORS_1(src.c_str(), "Cannot infer type of unused literal");
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchAfterReturnOfVariable)
{
  // Returning k consumes it, because its type can be iso, and the `then` clause
  // runs after that.
  for(bool returned : {true, false})
  {
    SCOPED_TRACE(returned);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class iso K\n"
      "class C\n"
      "  fun f(c: Bool): (K iso^ | U8) =>\n"
      "    var k: (K iso | U8) = U8(1)\n"
      "    try\n"
      "      if c then error end\n"
      "      return ") + (returned ? "k" : "U8(1)") + "\n"
      "    then\n"
      "      if c then k = U8(1) else 2 end\n"
      "    end\n"
      "    U8(1)\n";

    if(returned)
    {
      TEST_ERRORS_1(src.c_str(), "Cannot infer type of unused literal");
    }
    else
    {
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchAssignsToEarlierPartOfLiteral)
{
  // Each capture of a lambda and each field of an object literal has a value
  // where a later one gets its own, unless something consumed it.
  struct { const char* code; bool ok; } cases[] = {
    {"{()(n: U8 = 1, m: U8 = (if c then n = 9 else 2 end; n)) => m}", true},
    {"{()(n = U8(1), m = (if c then n = 9 else 2 end; n)) => m}", true},
    {"{()(a, m = (if c then a = 9 else 2 end; a)) => m}", true},
    {"{()(a, _ = (if c then a = 9 else 2 end; a)) => None}", true},
    {"{()(n = U8(1), m = {()(n, k = (if c then n = 9 else 2 end; n)) => k})"
      " => m}", true},
    {"object var n: U8 = 1 let m: U8 = (if c then n = 9 else 2 end; n) end",
      true},
    {"{()(n = U8(1), "
      "m = (n = (foo(consume n); if c then n = 9 else 2 end; 5); n)) => m}",
      false}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.code);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class C\n"
      "  fun foo(n: U8) => None\n"
      "  fun ref f(c: Bool) =>\n"
      "    var a: U8 = 0\n"
      "    let l = ") + t.code + "\n"
      "    None\n";

    if(t.ok)
    {
      DO(test_compile(src.c_str(), "verify"));
    }
    else
    {
      TEST_ERRORS_1(src.c_str(), "Cannot infer type of unused literal");
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchReachedInMoreThanOneWay)
{
  // A `then` clause runs after the body or the `else` clause, and a `repeat`
  // condition after the end of the body or a `continue`.
  const char* branch = "if c then x = 1 else 2 end";

  struct { std::string code; bool ok; } cases[] = {
    {std::string("try x = 1; if c then error end; x = 2 then ") + branch +
      " end", true},
    {std::string("try if c then error end; x = 1 then ") + branch + " end",
      false},
    {std::string("try if c then error end else x = 1 then ") + branch + " end",
      false},
    {std::string("repeat x = 1; if c then continue end until ") + branch +
      "; c end", true},
    {std::string("repeat if c then continue end; x = 1 until ") + branch +
      "; c end", false},
    {std::string("repeat if c then x = 1; continue end until ") + branch +
      "; c end", false}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.code);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class C\n"
      "  fun f(c: Bool) =>\n"
      "    var x: U8\n"
      "    ") + t.code + "\n"
      "    x = 1\n";

    if(t.ok)
    {
      DO(test_compile(src.c_str(), "verify"));
    }
    else
    {
      TEST_ERRORS_1(src.c_str(), "Cannot infer type of unused literal");
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchInCodeThatCannotRun)
{
  // Nothing runs these clauses, so no way to them leaves x without a value.
  for(const char* code : {
    "try None else if c then x = 1 else 2 end end",
    "if c then repeat return until if c then x = 1 else 2 end; c end end"})
  {
    for(const char* state : {"unassigned", "field"})
    {
      SCOPED_TRACE(std::string(state) + ": " + code);
      TearDown();
      SetUp();

      std::string src = (strcmp(state, "field") == 0) ?
        std::string("class C\n  var x: U8\n  new create(c: Bool) =>\n    ") :
        std::string("class C\n  new create(c: Bool) =>\n    var x: U8\n    ");
      // The verify pass rejects a `try` that has no error.
      DO(test_compile((src + code + "\n    x = 3\n").c_str(), "expr"));
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchInEachKindOfBody)
{
  for(bool ok : {true, false})
  {
    // x has a value after the first part only if `ok`.
    std::string code = std::string(ok ? "var x: U8 = 0" : "var x: U8") +
      "; if c then x = 1 else 2 end; x = 3";

    for(const std::string& src : {
      "class C\n  fun f(c: Bool) =>\n    " + code + "\n",
      "actor A\n  be f(c: Bool) =>\n    " + code + "\n",
      "class C[A: Any #any]\n  fun f[B: Any #any](c: Bool) =>\n    " + code +
        "\n",
      "trait T\n  fun f(c: Bool) =>\n    " + code + "\nclass C is T\n",
      "class C\n  let g: U8 = (let c = true; " + code + "; 1)\n",
      // The default argument is copied into each call.
      "class C\n  fun f(c: Bool, g: U8 = (let c' = true; " +
        std::string(ok ? "var x: U8 = 0" : "var x: U8") +
        "; if c' then x = 1 else 2 end; x = 3; 1)) => None\n"
        "  fun h() => f(true); f(false)\n",
      "class C\n  fun f() =>\n    let l = {(c: Bool) => " + code + "}\n",
      "class C\n  fun f(c: Bool) =>\n    let l = {()(g: U8 = (" + code +
        "; 1)) => None}\n",
      "class C\n  fun f(c: Bool) =>\n"
        "    let l = object let g: U8 = (" + code + "; 1) end\n",
      "class C\n  fun f() =>\n"
        "    let l = object fun f(c: Bool) => " + code + " end\n"})
    {
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(ok)
      {
        DO(test_compile(src.c_str(), "verify"));
      }
      else
      {
        TEST_ERRORS_1(src.c_str(), "Cannot infer type of unused literal");
      }
    }
  }
}


static ast_t* find_first(ast_t* ast, token_id id)
{
  if(ast_id(ast) == id)
    return ast;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = find_first(child, id);

    if(found != NULL)
      return found;
  }

  return NULL;
}


TEST_F(LiteralTest, UnusedAssignmentTypeSaysWhetherThereIsAnOldValue)
{
  // Tools read this type (CompileSession.is_sendable in pony_compiler). What
  // is in the other branch makes no difference.
  struct { const char* assign; bool has_value; } cases[] = {
    {"let y: U8 = 1", false},
    {"_ = U8(1)", false},
    {"x = 1", false},
    {"a = 1", true}};

  for(auto& t : cases)
  {
    for(const char* control : {"%", "if c then % else None end",
      "if c then % else U8(2) end"})
    {
      std::string code = control;
      code.replace(code.find('%'), 1, t.assign);
      SCOPED_TRACE(code);
      TearDown();
      SetUp();

      std::string src = "class C\n"
        "  fun f(c: Bool) =>\n"
        "    var x: U8\n"
        "    var a: U8 = 0\n"
        "    " + code + "\n"
        "    x = 2\n";
      DO(test_compile(src.c_str(), "expr"));

      ast_t* body = ast_childidx(lookup_member("C", "f"), 7);
      ast_t* assign = find_first(ast_childidx(body, 2), TK_ASSIGN);
      ASSERT_NE((ast_t*)NULL, assign);
      EXPECT_EQ(t.has_value ? TK_NOMINAL : TK_DONTCARETYPE,
        ast_id(ast_type(assign)));
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchAfterMatchOnEveryValue)
{
  // Each of these assigns x on every path that reaches its end. The cases of
  // each `match` cover every value.
  for(const char* assign : {
    "match u | let n: U8 => x = n | None => x = 0 end",
    "match u | let n: U8 => x = n | None => return end",
    "match c | true => x = 1 | false => x = 0 end",
    "repeat None until (x = 1; c) end",
    "if c then x = 1 else match u | let n: U8 => return | None => return end "
      "end",
    "if c then match u | let n: U8 => return | None => return end else x = 1 "
      "end",
    "try if c then x = 1 else match u | let n: U8 => error | None => error end "
      "end else x = 1 end"})
  {
    for(const char* state : {"var x: U8\n", "var x: U8 = 0; consume x\n",
      ""})
    {
      SCOPED_TRACE(std::string(state) + assign);
      TearDown();
      SetUp();

      // With no local, x is a field that the constructor has to assign.
      std::string src = std::string(
        "class C\n") + ((state[0] == '\0') ? "  var x: U8\n" : "") +
        "  new create(c: Bool, u: (U8 | None)) =>\n"
        "    " + ((state[0] == '\0') ? "None\n" : state) +
        "    " + assign + "\n"
        "    if c then x = 1 else 2 end\n"
        "    if c then 2 else x = 1 end\n";

      if((state[0] == '\0') && (strstr(assign, "return") != NULL))
        continue;

      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(LiteralTest, DiscardedBranchWithNoValueLeavesTupleForOuterBranch)
{
  const char* src =
    "class C\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    if c then\n"
    "      (if d then (1, \"a\") elseif c then U8(3) else let x: U16 = 1 end)\n"
    "    else\n"
    "      (U8(2), \"b\")\n"
    "    end\n"
    "    None\n";

  TEST_COMPILE(src);
}


static std::string replace_all(std::string text, const std::string& from,
  const std::string& to)
{
  for(size_t at = text.find(from); at != std::string::npos;
    at = text.find(from, at + to.size()))
    text.replace(at, from.size(), to);

  return text;
}


// 2.5 can't take the type of the other tuple, so it gets F64 from the expected
// type. The numbers beside it can, and the order doesn't matter.
TEST_F(LiteralTest, TupleElementsGetTheirTypesInAnyOrder)
{
  const struct
  {
    const char* type;
    const char* literals;
    const char* values;
  } tuples[] =
  {
    {"((U8 | U16), (F64 | String))", "(1, 2.5)", "(U8(0), \"a\")"},
    {"((F64 | String), (U8 | U16))", "(2.5, 1)", "(\"a\", U8(0))"},
    {"((U8 | U16), (F64 | String), (U8 | U16))", "(256, 2.5, 2)",
      "(U16(0), \"a\", U8(0))"},
    {"(((F64 | String), (U8 | U16)), (U8 | U16))", "((2.5, 2), 256)",
      "((\"a\", U8(0)), U16(0))"},
    {"((F64 | String), (U8 | U16))", "(2.5, 1 + 2)", "(\"a\", U8(0))"}
  };

  // `%` is the tuple of literals and `$` the one with types.
  const char* const uses[] =
  {
    "let r: T = if c then % else $ end",
    "let r: T = if c then $ else % end",
    "let r: T = if c then % elseif d then % else $ end",
    "let r: T = if c then if d then % else % end else $ end",
    "let r: T = match c | true => % else $ end",
    "let r: T = try if c then error end; % else $ end",
    "let r: T = while c do if d then break % end; $ else $ end",
    "let r: Array[T] = [if c then % else $ end]",
    "g(if c then % else $ end)"
  };

  for(const auto& tuple : tuples)
  {
    for(const char* use : uses)
    {
      std::string body = replace_all(use, "%", tuple.literals);
      body = replace_all(body, "$", tuple.values);
      body = replace_all(body, ": T", std::string(": ") + tuple.type);
      body = replace_all(body, "[T]", std::string("[") + tuple.type + "]");
      std::string src = std::string("primitive P\n"
        "  fun g(x: ") + tuple.type + ") => None\n"
        "  fun f(c: Bool, d: Bool) =>\n"
        "    " + body + "\n"
        "    None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(LiteralTest, TupleElementsGetAllTheirTypesOrNone)
{
  const struct
  {
    const char* use;
    const char* error;
  } rows[] =
  {
    // The 2.5 has no type in the other tuple, so the other literals use the
    // expected type first.
    {"let r: (((U16, U16), None) | (Any val, (F64 | String))) =\n"
     "      if c then ((1, 256), 2.5) else ((U8(0), U8(1)), \"s\") end", NULL},
    {"let r: ((None, (U16, U16)) | ((F64 | String), Any val)) =\n"
     "      if c then (2.5, (1, 256)) else (\"s\", (U8(0), U8(1))) end", NULL},
    {"let r: (((U8, U8), None) | (Any val, (F64 | String))) =\n"
     "      if c then ((256, 2), 2.5) else ((U16(0), U8(1)), \"s\") end",
     "Literal value is out of range for type (U8)"},
    {"let r: ((None, (U8, U8)) | ((F64 | String), Any val)) =\n"
     "      if c then (2.5, (256, 2)) else (\"s\", (U16(0), U8(1))) end",
     "Literal value is out of range for type (U8)"},

    // Each tuple in an array.
    {"let y = Array[(U16, String, String)]\n"
     "    let r: (Array[(U8, F64, None)] |\n"
     "      Seq[(Any val, (F64 | String), String)] box) =\n"
     "      if c then [(256, 2.5, \"z\")] else y end",
     "Literal value is out of range for type (U8)"},
    {"let y = Array[(String, U16, String)]\n"
     "    let r: (Array[(F64, U8, None)] |\n"
     "      Seq[((F64 | String), Any val, String)] box) =\n"
     "      if c then [(2.5, 256, \"z\")] else y end",
     "Literal value is out of range for type (U8)"},

    // An integer type from the inner `if` can't be the type of the 2.5, so it
    // gets the one from the outer `if`.
    {"let r: ((U8 | F32 | F64), (F64 | String)) =\n"
     "      if c then (if c then 2.5 else U8(0) end, 1.5)\n"
     "      else (F64(0), \"a\") end", NULL},
    {"let r: ((F64 | String), (U8 | F32 | F64)) =\n"
     "      if c then (1.5, if c then 2.5 else U8(0) end)\n"
     "      else (\"a\", F64(0)) end", NULL},
    {"g((if c then (if c then 2.5 else U8(0) end, 1.5)\n"
     "      else (F64(0), \"a\") end), (F64(1), \"q\"))", NULL},

    // The types of the inner `if` go before those of the outer one.
    {"let r: (((U8 | U16), (F64 | String)), (F64 | String)) =\n"
     "      if c then (if c then (256, 2.5) else (U16(0), \"a\") end, 1.5)\n"
     "      else ((U8(0), \"a\"), \"b\") end", NULL},
    {"kw(if c then (if c then (256, 2.5) else (U16(0), \"a\") end, 1)\n"
     "      else ((U8(0), \"a\"), U8(0)) end, ((U8(0), \"a\"), U8(0)))",
     NULL},

    // The declared type goes before the types of the inner `if`.
    {"let r: (((U16, U16), None) | (Any val, (F64 | String))) =\n"
     "      if c then if c then ((300, 2), 2.5)\n"
     "        else ((U8(0), U8(1)), \"s\") end\n"
     "      else ((U16(0), U16(0)), F64(1)) end", NULL},
    {"let r: ((None, (U16, U16)) | ((F64 | String), Any val)) =\n"
     "      if c then if c then (2.5, (300, 2))\n"
     "        else (\"s\", (U8(0), U8(1))) end\n"
     "      else (F64(1), (U16(0), U16(0))) end", NULL},

    // The inner tuple can take its types from the inner and the outer branches,
    // with and without a declared type.
    {"let r = if c then if c then (1, 2.5) else (U8(0), \"a\") end\n"
     "      else (U16(0), F32(1)) end", NULL},
    {"let r = if c then if c then (2.5, 1) else (\"a\", U8(0)) end\n"
     "      else (F32(1), U16(0)) end", NULL},
    {"let r = if c then match c | true => (2.5, 1) else (\"a\", U8(0)) end\n"
     "      else (F32(1), U16(0)) end", NULL},
    {"let r = if c then iftype A <: U8 then (2.5, 1) else (\"a\", U8(0)) end\n"
     "      else (F32(1), U16(0)) end", NULL},
    {"let r: ((U8 | U16), (F32 | String)) =\n"
     "      if c then if c then (1, 2.5) else (U8(0), \"a\") end\n"
     "      else (U16(0), F32(1)) end", NULL},
    {"let y = Array[((U8 | U16), (F64 | String))]\n"
     "    let r = if c then [if c then (1, 2.5) else (U8(0), \"a\") end]\n"
     "      else y end", NULL},
    {"let y = Array[((F64 | String), (U8 | U16))]\n"
     "    let r = if c then [if c then (2.5, 1) else (\"a\", U8(0)) end]\n"
     "      else y end", NULL},

    // The call has to get X from the argument, and the argument has no type.
    {"h(if c then if c then (1, 2.5) else (U8(0), \"a\") end\n"
     "      else (U16(0), F32(1)) end)",
     "could not infer the type arguments of 'h' from this call's arguments"},
    {"h(if c then if c then (2.5, 1) else (\"a\", U8(0)) end\n"
     "      else (F32(1), U16(0)) end)",
     "could not infer the type arguments of 'h' from this call's arguments"},

    // The control expression is an element of a tuple. `q` has no type.
    {"((let q, let s: (F64 | String)), let z) =\n"
     "      (if c then (1, 2.5) else (U8(0), \"a\") end, U8(3))\n"
     "    let v: U8 = q", NULL},
    {"((let s: (F64 | String), let q), let z) =\n"
     "      (if c then (2.5, 1) else (\"a\", U8(0)) end, U8(3))\n"
     "    let v: U8 = q", NULL},

    // An iftype in a tuple doesn't use the types of its other branches after
    // the expected type.
    {"let r: (((U8 | U16), (F64 | String)), U8) =\n"
     "      (iftype A <: U8 then (1, 2.5) else (U8(0), \"a\") end, 1)",
     "Multiple possible types for literal"},
    {"let r: (((F64 | String), (U8 | U16)), U8) =\n"
     "      (iftype A <: U8 then (2.5, 1) else (\"a\", U8(0)) end, 1)",
     "Multiple possible types for literal"},

    // The call doesn't use them either, so X isn't the default here.
    {"let v: (U8, (F64 | String)) = (0, \"a\")\n"
     "    kt((iftype A <: U8 then (1, 2.5) else (U8(0), \"a\") end, 1), v)",
     NULL},
    {"let v: ((U8, (F64 | String)), U8) = ((0, \"a\"), 0)\n"
     "    kw((iftype A <: U8 then (1, 2.5) else (U8(0), \"a\") end, 1), v)",
     NULL},

    // The 2.5 is only the first element of the first argument.
    {"gt((if c then (2.5, 1.5) else (U8(0), \"a\") end, 1), (U8(0), \"a\"))",
     "Inferred possibly integer type U8 for float literal"},

    // Each call uses the default for X.
    {"k(if c then (1, 2.5) else (U8(0), \"a\") end, (U8(0), \"a\"))", NULL},
    {"m(if c then (2.5, 1) else (\"a\", U8(0)) end, (\"a\", U8(0)))", NULL},
    {"kt((if c then (1, 2.5) else (U8(0), \"a\") end, 1), (U8(0), \"a\"))",
     NULL},
    {"mt((if c then (2.5, 1) else (\"a\", U8(0)) end, 1), (\"a\", U8(0)))",
     NULL},
    {"kw((if c then (1, 2.5) else (U8(0), \"a\") end, 1),\n"
     "      ((U8(0), \"a\"), U8(0)))", NULL},
    {"mw((if c then (2.5, 1) else (\"a\", U8(0)) end, 1),\n"
     "      ((\"a\", U8(0)), U8(0)))", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("primitive P\n"
      "  fun k[X: Any val = ((U8 | U16), (F64 | String))](x: X, y: X) =>\n"
      "    None\n"
      "  fun m[X: Any val = ((F64 | String), (U8 | U16))](x: X, y: X) =>\n"
      "    None\n"
      "  fun kt[X: Any val = ((U8 | U16), (F64 | String))](x: (X, U8),\n"
      "    y: X) => None\n"
      "  fun mt[X: Any val = ((F64 | String), (U8 | U16))](x: (X, U8),\n"
      "    y: X) => None\n"
      "  fun kw[X: Any val = (((U8 | U16), (F64 | String)), U8)](x: X,\n"
      "    y: X) => None\n"
      "  fun mw[X: Any val = (((F64 | String), (U8 | U16)), U8)](x: X,\n"
      "    y: X) => None\n"
      "  fun g[X: Any val = ((U8 | F32 | F64), (F64 | String))](x: X,\n"
      "    y: X) => None\n"
      "  fun gt[X: Any val = ((U8 | F32 | F64), (F64 | String))](x: (X, U8),\n"
      "    y: X) => None\n"
      "  fun h[X: Any val](x: X) => None\n"
      "  fun f[A: Any val](c: Bool) =>\n"
      "    ") + row.use + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.error != NULL)
    {
      TEST_ERRORS_1(src.c_str(), row.error);
    } else {
      TEST_COMPILE(src.c_str());
    }
  }
}


// In these places nothing gives the literals an expected type. The inner tuple
// takes its types from the inner and the outer branches.
TEST_F(LiteralTest, NestedTupleLiteralsWithoutExpectedType)
{
  const char* uses[] =
  {
    "@; None",
    "(@, U8(0)); None",
    "[@]; None",
    "recover @ end; None",
    "_ = @",
    "_ = (@, U8(0))",
    "try if c then error end then @ end",
    "let r = (@) is (@)",
    "let r = (@) isnt x",
    "try (@) as # end",
    "let r = digestof (@)",
    "let r = (@, U8(0))._1",
    "try [@](0)? end",
    "match @ | let y: Any val => None end",
    "match (@, U8(0)) | (let y: Any val, let z: U8) => None end",
    "match recover @ end | let y: Any val => None end",
    "@any_args(U8(0), (@))",
    "@any_args(U8(0), recover @ end)"
  };

  // Each `@` in a use is the value, and `#` is a type that it can have.
  struct { const char* value; const char* type; } const values[] =
  {
    {"if c then if c then (1, 2.5) else (U8(0), \"a\") end "
      "else (U16(0), F32(1)) end", "(U8, F32)"},
    {"if c then if c then (2.5, 1) else (\"a\", U8(0)) end "
      "else (F32(1), U16(0)) end", "(F32, U8)"}
  };

  for(const char* use : uses)
  {
    for(const auto& value : values)
    {
      std::string text;

      for(const char* p = use; *p != '\0'; p++)
      {
        if((*p == '@') && (strncmp(p, "@any_args", 9) != 0))
          text += value.value;
        else if(*p == '#')
          text += value.type;
        else
          text += *p;
      }

      std::string src = "use @any_args[None](x: U8, ...)\n"
        "primitive P\n"
        "  fun f(c: Bool, x: Any val) =>\n"
        "    " + text + "\n"
        "    None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


// The operand's literals have their types before the cases are checked.
TEST_F(LiteralTest, MatchOnNestedTupleLiteralsChecksTheCases)
{
  const struct
  {
    const char* number;
    const char* match_case;
    const char* error;
  } rows[] =
  {
    {"1", "(let i: U8, let j: F32)", NULL},
    {"1", "(U8(1), let j: F32)", NULL},
    {"1", "let s: Any iso", "this capture violates capabilities"},
    {"1", "let s: Bool", "this pattern can never match"},
    {"1", "(let i: U8, let j: F32, let k: U8)", "this pattern can never match"},
    {"1", "(1, let j: F32)", "Multiple possible types for literal"},
    {"1", "let s: Any val if x", "guard must be a boolean expression"},
    {"300", "(let i: U8, let j: F32)",
      "Literal value is out of range for type (U8)"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("primitive P\n"
      "  fun f(c: Bool, x: U8) =>\n"
      "    match if c then if c then (") + row.number + ", 2.5) "
      "else (U8(0), \"a\") end else (U16(0), F32(1)) end\n"
      "    | " + row.match_case + " => None\n"
      "    end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.error != NULL)
    {
      TEST_ERRORS_1(src.c_str(), row.error);
    } else {
      TEST_COMPILE(src.c_str());
    }
  }
}


// The literals of an operator have one type. With a 2.5 it can't be the U8 of
// the inner `if`, so it's the F64 of the outer one.
TEST_F(LiteralTest, OperatorWithFloatSkipsIntegerTypeOfInnerBranch)
{
  const char* const operators[] =
  {
    "300 + 2.5",
    "2.5 + 300",
    "-1 + 2.5",
    "(if d then 300 else 2 end) + 2.5",
    "2.5 + (if d then 300 else 2 end)",
    "300 + (if d then 2.5 else 1 end)",
    "300 + (recover val 2.5 end)",
    "(1 + 300) * 2.5"
  };

  // `%` is the operator.
  const char* const uses[] =
  {
    "let r: ((U8 | F32 | F64), (F64 | String)) =\n"
      "      if c then (if d then % else U8(0) end, 1.5)\n"
      "      else (F64(0), \"a\") end",
    "let r: ((F64 | String), (U8 | F32 | F64)) =\n"
      "      if c then (1.5, if d then % else U8(0) end)\n"
      "      else (\"a\", F64(0)) end",
    "g((if c then (if d then % else U8(0) end, 1.5)\n"
      "      else (F64(0), \"a\") end), (F64(1), \"q\"))",

    // The 1.5 isn't an operand, although it's in the same array.
    "let y = Array[((F64 | String), (U8 | F32 | F64))]\n"
      "    let r = if c then\n"
      "        [if c then (1.5, if d then % else U8(0) end)\n"
      "         else (\"a\", F64(0)) end]\n"
      "      else y end"
  };

  for(const char* op : operators)
  {
    for(const char* use : uses)
    {
      std::string src = std::string("primitive P\n"
        "  fun g[X: Any val = ((U8 | F32 | F64), (F64 | String))](x: X,\n"
        "    y: X) => None\n"
        "  fun f(c: Bool, d: Bool) =>\n"
        "    ") + replace_all(use, "%", op) + "\n"
        "    None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }

  // The numbers in an array have one type too.
  TearDown();
  SetUp();
  const char* array =
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    let r: ((Array[U8] | Array[F64]), (F64 | String)) =\n"
    "      if c then\n"
    "        (if d then [2.5; if c then 300 else 2 end]\n"
    "         else Array[U8] end, 1.5)\n"
    "      else (Array[F64], \"a\") end\n"
    "    None\n";
  TEST_COMPILE(array);
}


// The error is at the literal that the types of the other branches don't
// settle, and it's the same for each order.
TEST_F(LiteralTest, AmbiguousTupleElementErrorIsAtTheLiteral)
{
  const struct
  {
    const char* use;
    const char* error;
    size_t column;
  } rows[] =
  {
    {"let r = if c then (1, 2) else (x, U8(0)) end",
     "Multiple possible types for literal", 24},
    {"let r = if c then (1, 2) else (U8(0), x) end",
     "Multiple possible types for literal", 27},
    {"let r = if c then (3, if c then 1 else 2 end) else (U8(1), x) end",
     "Multiple possible types for literal", 37},
    {"let q = Array[((U8 | U16), U8)]; let r = if c then [(1, 2)] else q end",
     "Multiple possible types for literal", 58},
    {"let r = if c then (iftype A <: U8 then (1, 2.5) else (U8(0), \"a\") end, "
     "2) else ((x, F64(0)), U8(0)) end",
     "Multiple possible types for literal", 45},
    {"let r = if c then (1, 2) else (y, U8(0)) end",
     "Cannot infer a literal type with multiple formal parameters", 24},

    // The 2.5 can't have the integer type from the inner `if`.
    {"let r = if c then (if c then 2.5 else U8(0) end, 1) else (z, U8(0)) end",
     "Multiple possible types for literal", 34},
    {"if c then (if c then 2.5 else U8(0) end, 1) else (z, U8(0)) end",
     "Multiple possible types for literal", 26},
    {"if c then (if c then 1 + 2.5 else U8(0) end, 1) else (z, U8(0)) end",
     "Multiple possible types for literal", 26},

    // No other type is used after the one from an `iftype`, even if it's an
    // integer type and the literal is a float.
    {"let r: Any val = iftype A <: U8 then 2.5 else U8(0) end",
     "Inferred possibly integer type U8 for float literal", 42},
    {"let r: Any val = iftype A <: U8 then (2, 2.5) else (U8(0), U8(0)) end",
     "Inferred possibly integer type U8 for float literal", 46}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("primitive P\n"
      "  fun f[A: Any val, B: U8, C: U8](c: Bool, x: (U8 | U16), y: (B | C),\n"
      "    z: (F32 | F64)) =>\n"
      "    ") + row.use + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), row.error);
    DO(check_error_at(0, 4, row.column));
  }
}


// 256 gets U8 from the other tuple, although U16 is in the expected type.
TEST_F(LiteralTest, TupleElementAfterOneWithNoTypeIsInRange)
{
  for(const char* tuple : {"(2.5, 256)", "(2.5, 256 + 1)"})
  {
    for(bool literals_first : {true, false})
    {
      const char* values = "(\"a\", U8(0))";
      std::string src = std::string("primitive P\n"
        "  fun f(c: Bool) =>\n"
        "    let r: ((F64 | String), (U8 | U16)) =\n"
        "      if c then ") + (literals_first ? tuple : values) + " else " +
        (literals_first ? values : tuple) + " end\n"
        "    None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "Literal value is out of range for type (U8)");
    }
  }
}


TEST_F(LiteralTest, BreakInUnreachedRepeatConditionHasNoExpectedType)
{
  // Nothing runs the condition of a loop whose body always breaks.
  const char* literal = "could not infer literal type, no valid types found";
  const char* lambda =
    "a lambda parameter must specify a type or be inferable from context";

  struct { const char* body; const char* err; } cases[] = {
    {"let a: Array[U8] = repeat break [1] until "
      "if c then break [2] else true end end", literal},
    {"arr(repeat break [1] until if c then break [2] else true end end)",
      literal},
    {"lam(repeat break {(x) => x} until "
      "if c then break {(x) => x} else true end end)", lambda},
    {"take(repeat break U8(1) until "
      "if c then break {(x) => x} else true end end, U8(2))", lambda},
    // The break in the else of the inner loop leaves the outer one.
    {"arr(repeat break [1] until "
      "while c do break true else break [2] end end)", literal},
    // The expr pass finds that every case jumps away.
    {"arr(repeat match c | true => break [1] | false => break [2] end until "
      "if c then break [3] else true end end)", literal}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.body);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun arr(x: Array[U8]) => None\n"
      "  fun lam(x: {(U8): U8}) => None\n"
      "  fun take[A: Any val](x: A, y: A) => None\n"
      "  fun f(c: Bool) =>\n"
      "    ") + t.body;

    const char* errs[] = {t.err, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}


TEST_F(LiteralTest, BreakInRepeatConditionAllowed)
{
  for(const char* body : {
    "let a: Array[U8] = repeat [1] until if c then break [2] else true end end",
    "arr(repeat [1] until if c then break [2] else true end end)",
    "arr(repeat if c then continue end; break [1] until "
      "if c then break [2] else true end else [3] end)",
    "lam(repeat {(x) => x} until "
      "if c then break {(x) => x} else true end end)",
    // These have a type of their own. The call gets its type argument from the
    // break in the body.
    "take(repeat break U8(1) until "
      "if c then break {(x: U8) => x} else true end end, U8(2))",
    "one(repeat break U8(1) until if c then break [U8(3)] else true end end)",
    "Box(repeat break U8(1) until if c then break [U8(3)] else true end end)",
    "one(repeat break U8(1) until "
      "while c do break true else break [U8(2)] end end)",
    // This break leaves the inner loop.
    "arr(repeat break [1] until "
      "let a: Array[U8] = while c do break [2] else [3] end; c end)"})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string("class Box[A: Any val]\n"
      "  new create(x: A) => None\n"
      "primitive P\n"
      "  fun one[A: Any val](x: A) => None\n"
      "  fun arr(x: Array[U8]) => None\n"
      "  fun lam(x: {(U8): U8}) => None\n"
      "  fun take[A: Any val](x: A, y: A) => None\n"
      "  fun f(c: Bool) =>\n"
      "    ") + body;

    DO(test_compile(src.c_str(), "expr"));
  }
}


TEST_F(LiteralTest, IftypeBranchNarrowsNumericLiteralExpectedType)
{
  const char* src =
    "interface val MyFloat[X: Float]\n"
    "class Foo\n"
    "  new create() => None\n"
    "struct S\n"
    "  var x: U8 = 0\n"
    "primitive P\n"
    "  fun g[A: (U8 | U16 | String), X: Any val = A](x: X): X => x\n"
    "  fun id[A](x: A): A => consume x\n"
    "  fun single[A: (U8 | String)](a: A): A =>\n"
    "    let r: A = iftype A <: U8 then 1 else a end\n"
    "    r\n"
    "  fun elseif_two_narrowings[A: (U8 | U16 | String)](a: A): A =>\n"
    "    let r: A =\n"
    "      iftype A <: U8 then 1 elseif A <: U16 then 256 else a end\n"
    "    r\n"
    "  fun nested[A: (U8 | U16 | String)](a: A): A =>\n"
    "    let r: A =\n"
    "      iftype A <: (U8 | U16) then\n"
    "        iftype A <: U8 then 1 else a end\n"
    "      else\n"
    "        a\n"
    "      end\n"
    "    r\n"
    "  fun nested_inner_wins[A: (U8 | F32 | String)](a: A): A =>\n"
    "    let r: A =\n"
    "      iftype A <: (U8 | F32) then\n"
    "        iftype A <: F32 then 1.0 else a end\n"
    "      else\n"
    "        a\n"
    "      end\n"
    "    r\n"
    "  fun op_literal[A: (U8 | String)](a: A): A =>\n"
    "    let r: A = iftype A <: U8 then 1 + 2 else a end\n"
    "    r\n"
    "  fun tuple_literal[A: (U8 | String)](a: A): (A, A) =>\n"
    "    let r: (A, A) = iftype A <: U8 then (1, 2) else (a, a) end\n"
    "    r\n"
    "  fun recover_literal[A: (U8 | String)](a: A): A =>\n"
    "    let r: A = iftype A <: U8 then recover val 1 end else a end\n"
    "    r\n"
    "  fun return_in_iftype[A: (U8 | U16 | String)](a: A): A =>\n"
    "    iftype A <: U8 then\n"
    "      return 1\n"
    "    elseif A <: U16 then\n"
    "      return 256\n"
    "    end\n"
    "    a\n"
    "  fun return_op_literal[A: (U8 | String)](a: A): A =>\n"
    "    iftype A <: U8 then\n"
    "      return 1 + 2\n"
    "    end\n"
    "    a\n"
    "  fun return_nested_inner_wins[A: (U8 | F32 | String)](a: A): A =>\n"
    "    iftype A <: (U8 | F32) then\n"
    "      iftype A <: F32 then\n"
    "        return 1.0\n"
    "      end\n"
    "    end\n"
    "    a\n"
    "  fun return_concrete_in_iftype[A: (U8 | String)](): U8 =>\n"
    "    iftype A <: U8 then\n"
    "      return 1\n"
    "    end\n"
    "    0\n"
    "  fun return_iftype_mixed_sibling[A: (U8 | U16)](c: Bool): A ? =>\n"
    "    if c then\n"
    "      return\n"
    "        iftype A <: U16 then 1 elseif A <: U8 then U8(0) else error end\n"
    "    end\n"
    "    error\n"
    "  fun explicit_call[A: (U8 | U16 | String)](a: A): A =>\n"
    "    let r1: A = g[A](iftype A <: U8 then 1 else a end)\n"
    "    let r2: A =\n"
    "      g[A, A](iftype A <: U8 then 1 elseif A <: U16 then 256 else a end)\n"
    "    r2\n"
    "  fun mixed_concrete_sibling[A: (U8 | U16)](): A ? =>\n"
    "    iftype A <: U16 then 1 elseif A <: U8 then U8(0) else error end\n"
    "  fun mixed_concrete_sibling_range[A: (U8 | U16)](): A ? =>\n"
    "    iftype A <: U16 then\n"
    "      1\n"
    "    elseif A <: U16 then\n"
    "      256\n"
    "    elseif A <: U8 then\n"
    "      U8(0)\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "  fun partial_tuple_mixed_sibling[A: (U8 | U16)](): A ? =>\n"
    "    (let r: A, let s) =\n"
    "      iftype A <: U16 then\n"
    "        (1, U8(0))\n"
    "      elseif A <: U8 then\n"
    "        (U8(0), U8(0))\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    r\n"
    "  fun sibling_unify_ambiguous_target[A: (U8 | U16)](): (U8 | U16) =>\n"
    "    iftype A <: U8 then 1 else U8(0) end\n"
    "  fun explicit_call_mixed_sibling[A: (U8 | U16)](): A ? =>\n"
    "    g[A, A](\n"
    "      iftype A <: U16 then 1 elseif A <: U8 then U8(0) else error end)\n"
    "  fun explicit_call_named_mixed_sibling[A: (U8 | U16)](): A ? =>\n"
    "    g[A, A](where x =\n"
    "      iftype A <: U16 then 1 elseif A <: U8 then U8(0) else error end)\n"
    "  fun tuple_narrowed_and_any[A: (U8 | U16)](): (A, Any val) ? =>\n"
    "    let r: (A, Any val) =\n"
    "      iftype A <: U16 then\n"
    "        (U16(1), 2)\n"
    "      elseif A <: U8 then\n"
    "        (U8(0), U8(0))\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    r\n"
    "  fun tuple_hybrid_narrowed_and_sibling[A: (U8 | U16)]():\n"
    "    (A, Any val) ?\n"
    "  =>\n"
    "    let r: (A, Any val) =\n"
    "      iftype A <: U16 then\n"
    "        (1, 2)\n"
    "      elseif A <: U8 then\n"
    "        (U8(0), U8(0))\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    r\n"
    "  fun partial_tuple_narrowed_sibling[A: (U8 | String)](): U8 ? =>\n"
    "    (let r: A, let s) =\n"
    "      iftype A <: U8 then\n"
    "        (U8(0), 1)\n"
    "      elseif A <: String then\n"
    "        (\"hi\", U8(0))\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    s\n"
    "  fun ambig_union_narrowed_sibling[A: (U8 | U16 | String)]():\n"
    "    (A | U16) ?\n"
    "  =>\n"
    "    iftype A <: U8 then\n"
    "      1\n"
    "    elseif A <: U8 then\n"
    "      U8(0)\n"
    "    elseif A <: String then\n"
    "      \"hi\"\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "  fun ctor_recovery_sibling[A: (U8 | String)](): Any val =>\n"
    "    let r: Any val =\n"
    "      iftype A <: U8 then\n"
    "        1\n"
    "      elseif A <: String then\n"
    "        U8(0)\n"
    "      else\n"
    "        Foo\n"
    "      end\n"
    "    r\n"
    "  fun nested_inner_sibling_wins[A: (U8 | U16 | String)](): Any val =>\n"
    "    let r: Any val =\n"
    "      iftype A <: (U8 | U16) then\n"
    "        iftype A <: U16 then 256 else U16(0) end\n"
    "      else\n"
    "        U8(0)\n"
    "      end\n"
    "    r\n"
    "  fun nested_outer_sibling_fallback[A: (U8 | String)](): Any val =>\n"
    "    let r: Any val =\n"
    "      iftype A <: (U8 | String) then\n"
    "        iftype A <: U8 then 1 else \"hi\" end\n"
    "      else\n"
    "        U16(0)\n"
    "      end\n"
    "    r\n"
    "  fun nested_hybrid_tuple_fallback[A: (U8 | U16 | String)]():\n"
    "    Any val ?\n"
    "  =>\n"
    "    let r: Any val =\n"
    "      iftype A <: (U8 | U16 | String) then\n"
    "        iftype A <: U16 then\n"
    "          (1, 2)\n"
    "        elseif A <: String then\n"
    "          (\"hi\", U8(0))\n"
    "        else\n"
    "          error\n"
    "        end\n"
    "      else\n"
    "        (U16(0), \"bye\")\n"
    "      end\n"
    "    r\n"
    "  fun nested_array_inner_wins[A: (U8 | U16 | String)](): Any ref =>\n"
    "    let r: Any ref =\n"
    "      iftype A <: (U8 | U16) then\n"
    "        iftype A <: U16 then [256] else Array[U16] end\n"
    "      else\n"
    "        Array[U8]\n"
    "      end\n"
    "    r\n"
    "  fun nested_array_outer_fallback[A: (U8 | String)](): Any ref =>\n"
    "    let r: Any ref =\n"
    "      iftype A <: (U8 | String) then\n"
    "        iftype A <: U8 then [1] else Foo end\n"
    "      else\n"
    "        Array[U16]\n"
    "      end\n"
    "    r\n"
    "  fun float_sibling_fallback[A: (F32 | String)](): Any val =>\n"
    "    let r: Any val = iftype A <: F32 then 1.0 else F32(0) end\n"
    "    r\n"
    "  fun eager_sibling_unify_in_if[A: (U8 | String)](cond: Bool):\n"
    "    Any val\n"
    "  =>\n"
    "    let r: Any val =\n"
    "      if cond then\n"
    "        (iftype A <: U8 then 1 else U8(0) end)\n"
    "      else\n"
    "        U16(0)\n"
    "      end\n"
    "    r\n"
    "  fun var_assign_iftype[A: (U8 | String)](a: A): A =>\n"
    "    var r: A = a\n"
    "    r = iftype A <: U8 then 1 else a end\n"
    "    r\n"
    "  fun param_default_iftype[A: (U8 | String)](\n"
    "    x: (A | None) = iftype A <: U8 then 1 else None end): (A | None)\n"
    "  =>\n"
    "    x\n"
    "  fun lambda_capture_iftype[A: (U8 | String)](a: A): A =>\n"
    "    let fn = {()(x: A = iftype A <: U8 then 1 else a end): A => x}\n"
    "    fn()\n"
    "  fun array_iftype_any_ref[A: (U8 | String)](): Any ref =>\n"
    "    iftype A <: U8 then [1] else Array[U8] end\n"
    "  fun array_iftype_union[A: (U8 | U16)](): (Array[U8] | Array[U16]) ? =>\n"
    "    iftype A <: U16 then\n"
    "      [1]\n"
    "    elseif A <: U8 then\n"
    "      [as U8: 0]\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "  fun array_iftype_narrowed[A: (U8 | String)](a: A): Array[A] =>\n"
    "    iftype A <: U8 then [1] else [a] end\n"
    "  fun iftype_struct_2branch[A](a: A): A ? =>\n"
    "    let r: A =\n"
    "      iftype A <: U8 then 1 elseif A <: S val then a else error end\n"
    "    r\n"
    "  fun iftype_struct_3branch[A](a: A): A ? =>\n"
    "    let r: A =\n"
    "      iftype A <: S val then\n"
    "        a\n"
    "      elseif A <: U8 then\n"
    "        1\n"
    "      elseif A <: String then\n"
    "        \"hi\"\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    r\n"
    "  fun iftype_bare_2branch[A](a: A): A ? =>\n"
    "    let r: A =\n"
    "      iftype A <: U8 then\n"
    "        1\n"
    "      elseif A <: @{(): None} then\n"
    "        a\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    r\n"
    "  fun iftype_struct_seq_body[A](a: A): A ? =>\n"
    "    iftype A <: U8 then 1 elseif A <: S val then a else error end\n"
    "  fun iftype_struct_seq_paren[A](a: A): A ? =>\n"
    "    let r: A =\n"
    "      (iftype A <: U8 then 1 elseif A <: S val then a else error end)\n"
    "    r\n"
    "  fun iftype_struct_seq_call[A](a: A): A ? =>\n"
    "    id[A](iftype A <: U8 then 1 elseif A <: S val then a else error end)\n"
    "  fun iftype_struct_seq_return[A](c: Bool, a: A): A ? =>\n"
    "    if c then\n"
    "      return iftype A <: U8 then\n"
    "        1\n"
    "      elseif A <: S val then\n"
    "        a\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    end\n"
    "    error\n"
    "  fun iftype_struct_seq_nested[A](a: A): A ? =>\n"
    "    let r: A =\n"
    "      iftype A <: Any val then\n"
    "        iftype A <: U8 then 1 elseif A <: S val then a else error end\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    r\n"
    "  fun iftype_bare_seq_body[A](a: A): A ? =>\n"
    "    iftype A <: U8 then 1 elseif A <: @{(): None} then a else error end\n"
    "  fun pre_branch_cache_if[A: (Real[A] val & Number)](cond: Bool): A ? =>\n"
    "    let r: A =\n"
    "      if cond then\n"
    "        1\n"
    "      else\n"
    "        iftype A <: (MyFloat[A] & Float) then 1.0 else error end\n"
    "      end\n"
    "    r\n"
    "  fun array_iftype_float[A: (Real[A] val & Number)](a: A): Array[A] =>\n"
    "    let r: Array[A] =\n"
    "      [1; iftype A <: (MyFloat[A] & Float) then 1.0 else a end]\n"
    "    r\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a1: U8 = P.single[U8](U8(0))\n"
    "    let a2: String = P.single[String](\"s\")\n"
    "    let b1: U8 = P.elseif_two_narrowings[U8](U8(0))\n"
    "    let b2: U16 = P.elseif_two_narrowings[U16](U16(0))\n"
    "    let b3: String = P.elseif_two_narrowings[String](\"s\")\n"
    "    let n1: U8 = P.nested[U8](U8(0))\n"
    "    let n2: U16 = P.nested[U16](U16(0))\n"
    "    let n3: String = P.nested[String](\"s\")\n"
    "    let nw1: U8 = P.nested_inner_wins[U8](U8(0))\n"
    "    let nw2: F32 = P.nested_inner_wins[F32](F32(0))\n"
    "    let nw3: String = P.nested_inner_wins[String](\"s\")\n"
    "    let o1: U8 = P.op_literal[U8](U8(0))\n"
    "    let o2: String = P.op_literal[String](\"s\")\n"
    "    let t1: (U8, U8) = P.tuple_literal[U8](U8(0))\n"
    "    let t2: (String, String) = P.tuple_literal[String](\"s\")\n"
    "    let v1: U8 = P.recover_literal[U8](U8(0))\n"
    "    let v2: String = P.recover_literal[String](\"s\")\n"
    "    let c1: U8 = P.return_in_iftype[U8](U8(0))\n"
    "    let c2: U16 = P.return_in_iftype[U16](U16(0))\n"
    "    let c3: String = P.return_in_iftype[String](\"s\")\n"
    "    let rn1: U8 = P.return_nested_inner_wins[U8](U8(0))\n"
    "    let rn2: F32 = P.return_nested_inner_wins[F32](F32(0))\n"
    "    let rn3: String = P.return_nested_inner_wins[String](\"s\")\n"
    "    let rc1: U8 = P.return_concrete_in_iftype[U8]()\n"
    "    let rc2: U8 = P.return_concrete_in_iftype[String]()\n"
    "    let ro1: U8 = P.return_op_literal[U8](U8(0))\n"
    "    let ro2: String = P.return_op_literal[String](\"s\")\n"
    "    let d1: U8 = P.explicit_call[U8](U8(0))\n"
    "    let d2: U16 = P.explicit_call[U16](U16(0))\n"
    "    let d3: String = P.explicit_call[String](\"s\")\n"
    "    let s1: (U8 | U16) = P.sibling_unify_ambiguous_target[U8]()\n"
    "    let s2: (U8 | U16) = P.sibling_unify_ambiguous_target[U16]()\n"
    "    let ar1: Any ref = P.array_iftype_any_ref[U8]()\n"
    "    let ar2: Any ref = P.array_iftype_any_ref[String]()\n"
    "    let an1: Array[U8] = P.array_iftype_narrowed[U8](U8(0))\n"
    "    let an2: Array[String] = P.array_iftype_narrowed[String](\"s\")\n"
    "    let g1: Array[U8] = P.array_iftype_float[U8](U8(0))\n"
    "    let g2: Array[F32] = P.array_iftype_float[F32](F32(0))\n"
    "    let cr1: Any val = P.ctor_recovery_sibling[U8]()\n"
    "    let cr2: Any val = P.ctor_recovery_sibling[String]()\n"
    "    let ni1: Any val = P.nested_inner_sibling_wins[U16]()\n"
    "    let ni2: Any val = P.nested_inner_sibling_wins[U8]()\n"
    "    let ni3: Any val = P.nested_inner_sibling_wins[String]()\n"
    "    let no1: Any val = P.nested_outer_sibling_fallback[U8]()\n"
    "    let no2: Any val = P.nested_outer_sibling_fallback[String]()\n"
    "    let na1: Any ref = P.nested_array_inner_wins[U16]()\n"
    "    let na2: Any ref = P.nested_array_inner_wins[U8]()\n"
    "    let na3: Any ref = P.nested_array_inner_wins[String]()\n"
    "    let noa1: Any ref = P.nested_array_outer_fallback[U8]()\n"
    "    let noa2: Any ref = P.nested_array_outer_fallback[String]()\n"
    "    let fl1: Any val = P.float_sibling_fallback[F32]()\n"
    "    let fl2: Any val = P.float_sibling_fallback[String]()\n"
    "    let eg1: Any val = P.eager_sibling_unify_in_if[U8](true)\n"
    "    let eg2: Any val = P.eager_sibling_unify_in_if[String](false)\n"
    "    let va1: U8 = P.var_assign_iftype[U8](U8(0))\n"
    "    let va2: String = P.var_assign_iftype[String](\"s\")\n"
    "    let pd1: (U8 | None) = P.param_default_iftype[U8]()\n"
    "    let pd2: (String | None) = P.param_default_iftype[String]()\n"
    "    let lc1: U8 = P.lambda_capture_iftype[U8](U8(0))\n"
    "    let lc2: String = P.lambda_capture_iftype[String](\"s\")\n"
    "    try\n"
    "      let nh1: Any val = P.nested_hybrid_tuple_fallback[U16]()?\n"
    "      let nh2: Any val = P.nested_hybrid_tuple_fallback[String]()?\n"
    "      let f1: U8 = P.pre_branch_cache_if[U8](true)?\n"
    "      let f2: F32 = P.pre_branch_cache_if[F32](false)?\n"
    "      let rm1: U8 = P.return_iftype_mixed_sibling[U8](true)?\n"
    "      let rm2: U16 = P.return_iftype_mixed_sibling[U16](true)?\n"
    "      let m1: U8 = P.mixed_concrete_sibling[U8]()?\n"
    "      let m2: U16 = P.mixed_concrete_sibling[U16]()?\n"
    "      let m3: U8 = P.mixed_concrete_sibling_range[U8]()?\n"
    "      let m4: U16 = P.mixed_concrete_sibling_range[U16]()?\n"
    "      let pt1: U8 = P.partial_tuple_mixed_sibling[U8]()?\n"
    "      let pt2: U16 = P.partial_tuple_mixed_sibling[U16]()?\n"
    "      let m5: U8 = P.explicit_call_mixed_sibling[U8]()?\n"
    "      let m6: U16 = P.explicit_call_mixed_sibling[U16]()?\n"
    "      let mn1: U8 = P.explicit_call_named_mixed_sibling[U8]()?\n"
    "      let mn2: U16 = P.explicit_call_named_mixed_sibling[U16]()?\n"
    "      let ta1: (U8, Any val) = P.tuple_narrowed_and_any[U8]()?\n"
    "      let ta2: (U16, Any val) = P.tuple_narrowed_and_any[U16]()?\n"
    "      let th1: (U8, Any val) =\n"
    "        P.tuple_hybrid_narrowed_and_sibling[U8]()?\n"
    "      let th2: (U16, Any val) =\n"
    "        P.tuple_hybrid_narrowed_and_sibling[U16]()?\n"
    "      let pn1: U8 = P.partial_tuple_narrowed_sibling[U8]()?\n"
    "      let pn2: U8 = P.partial_tuple_narrowed_sibling[String]()?\n"
    "      let am1: (U8 | U16) = P.ambig_union_narrowed_sibling[U8]()?\n"
    "      let am2: (String | U16) =\n"
    "        P.ambig_union_narrowed_sibling[String]()?\n"
    "      let au1: (Array[U8] | Array[U16]) = P.array_iftype_union[U8]()?\n"
    "      let au2: (Array[U8] | Array[U16]) = P.array_iftype_union[U16]()?\n"
    "      let st1: U8 = P.iftype_struct_2branch[U8](U8(0))?\n"
    "      let st2: U8 = P.iftype_struct_3branch[U8](U8(0))?\n"
    "      let st3: String = P.iftype_struct_3branch[String](\"s\")?\n"
    "      let br1: U8 = P.iftype_bare_2branch[U8](U8(0))?\n"
    "      let sb1: U8 = P.iftype_struct_seq_body[U8](U8(0))?\n"
    "      let sp1: U8 = P.iftype_struct_seq_paren[U8](U8(0))?\n"
    "      let sc1: U8 = P.iftype_struct_seq_call[U8](U8(0))?\n"
    "      let sr1: U8 = P.iftype_struct_seq_return[U8](true, U8(0))?\n"
    "      let sn1: U8 = P.iftype_struct_seq_nested[U8](U8(0))?\n"
    "      let bb1: U8 = P.iftype_bare_seq_body[U8](U8(0))?\n"
    "    end";

  DO(test_compile(src, "reach"));
}


TEST_F(LiteralTest, IftypeBranchNumericLiteralErrors)
{
  const char* unnarrowed_else =
    "primitive P\n"
    "  fun f[A: (U8 | String)]() =>\n"
    "    let r: A = iftype A <: U8 then 1 else 2 end";
  TEST_ERRORS_1(unnarrowed_else,
    "could not infer literal type, no valid types found");

  TearDown();
  SetUp();
  const char* float_in_int_branch =
    "primitive P\n"
    "  fun f[A: (U8 | String)](a: A) =>\n"
    "    let r: A = iftype A <: U8 then 1.0 else a end";
  TEST_ERRORS_1(float_in_int_branch,
    "Inferred possibly integer type A for float literal");

  TearDown();
  SetUp();
  const char* failing_nested_tuple =
    "primitive P\n"
    "  fun f[A: (U8 | String)](a: A) =>\n"
    "    let r: ((A, A), U8) =\n"
    "      (iftype A <: U8 then (1.0, 2) else (a, a) end, 3)";
  TEST_ERRORS_1(failing_nested_tuple,
    "Inferred possibly integer type A for float literal");

  TearDown();
  SetUp();
  const char* ambiguous_union_branch =
    "primitive P\n"
    "  fun f[A: (U8 | String)](a: A) =>\n"
    "    let r: (U8 | A) = iftype A <: U8 then 1 else a end";
  TEST_ERRORS_1(ambiguous_union_branch,
    "could not infer literal type, ambiguous union");

  TearDown();
  SetUp();
  const char* ambiguous_union_return =
    "primitive P\n"
    "  fun f[A: (U8 | String)](a: A): (U8 | A) =>\n"
    "    iftype A <: U8 then return 1 end\n"
    "    a";
  TEST_ERRORS_1(ambiguous_union_return,
    "could not infer literal type, ambiguous union");

  TearDown();
  SetUp();
  const char* unnarrowed_else_string =
    "primitive P\n"
    "  fun f[A: (U8 | String)]() =>\n"
    "    let r: A = iftype A <: U8 then 1 else \"hi\" end";
  TEST_ERRORS_1(unnarrowed_else_string,
    "right side must be a subtype of left side");

  TearDown();
  SetUp();
  const char* untyped_let_stays_uncoerced =
    "primitive P\n"
    "  fun f[A: (U8 | String)](a: A) =>\n"
    "    let r = iftype A <: U8 then 1 else a end";
  TEST_ERRORS_1(untyped_let_stays_uncoerced,
    "could not infer literal type, no valid types found");

  TearDown();
  SetUp();
  const char* iftype_float_in_int_mixed_sibling =
    "primitive P\n"
    "  fun f[A: (U8 | U16)]() ? =>\n"
    "    let r: A =\n"
    "      iftype A <: U8 then 1.0 elseif A <: U16 then U16(0) else error end";
  TEST_ERRORS_1(iftype_float_in_int_mixed_sibling,
    "Inferred possibly integer type A for float literal");

  TearDown();
  SetUp();
  const char* iftype_spurious_sibling_range_avoided =
    "primitive P\n"
    "  fun f[A: (U8 | U16)]() ? =>\n"
    "    let r: A =\n"
    "      iftype A <: U16 then\n"
    "        256\n"
    "      elseif A <: U8 then\n"
    "        1.0\n"
    "      elseif A <: U8 then\n"
    "        U8(0)\n"
    "      else\n"
    "        error\n"
    "      end";
  TEST_ERRORS_1(iftype_spurious_sibling_range_avoided,
    "Inferred possibly integer type A for float literal");

  TearDown();
  SetUp();
  const char* iftype_else_literal_no_spurious_range =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](): A =>\n"
    "    let r: A =\n"
    "      iftype A <: U16 then\n"
    "        256\n"
    "      elseif A <: U8 then\n"
    "        U8(0)\n"
    "      else\n"
    "        1\n"
    "      end\n"
    "    r";
  TEST_ERRORS_1(iftype_else_literal_no_spurious_range,
    "right side must be a subtype of left side");

  TearDown();
  SetUp();
  const char* iftype_else_literal_not_masked_by_sibling =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](): A =>\n"
    "    let r: A =\n"
    "      iftype A <: U16 then\n"
    "        1\n"
    "      elseif A <: U8 then\n"
    "        U8(0)\n"
    "      else\n"
    "        2\n"
    "      end\n"
    "    r";
  TEST_ERRORS_1(iftype_else_literal_not_masked_by_sibling,
    "right side must be a subtype of left side");

  TearDown();
  SetUp();
  const char* return_in_else =
    "primitive P\n"
    "  fun f[A: (U8 | String)](): A =>\n"
    "    iftype A <: U8 then return 1 else return 2 end";
  TEST_ERRORS_1(return_in_else,
    "could not infer literal type, no valid types found");

  TearDown();
  SetUp();
  const char* return_float_in_int =
    "primitive P\n"
    "  fun f[A: (U8 | String)](a: A): A =>\n"
    "    iftype A <: U8 then return 1.0 end\n"
    "    a";
  TEST_ERRORS_1(return_float_in_int,
    "Inferred possibly integer type A for float literal");

  TearDown();
  SetUp();
  const char* untyped_let_struct_union =
    "struct S\n"
    "  var x: U8 = 0\n"
    "primitive P\n"
    "  fun f[A: Any #any]() ? =>\n"
    "    let r =\n"
    "      iftype A <: U8 then\n"
    "        1\n"
    "      elseif A <: S ref then\n"
    "        S\n"
    "      elseif A <: String then\n"
    "        \"hi\"\n"
    "      else\n"
    "        error\n"
    "      end";
  TEST_ERRORS_1(untyped_let_struct_union,
    "and a struct can't be a member of a union type");

  TearDown();
  SetUp();
  const char* declared_target_rejects_struct_2branch =
    "struct S\n"
    "  var x: U8 = 0\n"
    "primitive P\n"
    "  fun f[A]() ? =>\n"
    "    let r: U8 =\n"
    "      iftype A <: U8 then\n"
    "        1\n"
    "      elseif A <: S val then\n"
    "        recover val S end\n"
    "      else\n"
    "        error\n"
    "      end";
  TEST_ERRORS_1(declared_target_rejects_struct_2branch,
    "and a struct can't be a member of a union type");

  TearDown();
  SetUp();
  const char* declared_target_rejects_struct_3branch =
    "struct S\n"
    "  var x: U8 = 0\n"
    "primitive P\n"
    "  fun f[A]() ? =>\n"
    "    let r: U8 =\n"
    "      iftype A <: S val then\n"
    "        recover val S end\n"
    "      elseif A <: U8 then\n"
    "        1\n"
    "      elseif A <: String then\n"
    "        \"hi\"\n"
    "      else\n"
    "        error\n"
    "      end";
  TEST_ERRORS_1(declared_target_rejects_struct_3branch,
    "and a struct can't be a member of a union type");

  TearDown();
  SetUp();
  const char* declared_target_rejects_struct_seq =
    "struct S\n"
    "  var x: U8 = 0\n"
    "primitive P\n"
    "  fun f[A](): U8 ? =>\n"
    "    iftype A <: U8 then\n"
    "      1\n"
    "    elseif A <: S val then\n"
    "      recover val S end\n"
    "    else\n"
    "      error\n"
    "    end";
  TEST_ERRORS_1(declared_target_rejects_struct_seq,
    "and a struct can't be a member of a union type");

  TearDown();
  SetUp();
  const char* discarded_iftype_siblings_no_narrow =
    "primitive P\n"
    "  fun f[A: (U8 | String)](c: Bool, a: A) =>\n"
    "    if c then\n"
    "      iftype A <: U8 then\n"
    "        1\n"
    "      elseif A <: String then\n"
    "        let x: U16 = 1\n"
    "      else\n"
    "        a\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    None";
  TEST_ERRORS_1(discarded_iftype_siblings_no_narrow,
    "Cannot infer type of unused literal");

  TearDown();
  SetUp();
  const char* iftype_float_op_order_left =
    "primitive P\n"
    "  fun f[A: (U8 | F32)](): A ? =>\n"
    "    let r: A =\n"
    "      iftype A <: U8 then\n"
    "        1 + 1.0\n"
    "      elseif A <: F32 then\n"
    "        F32(0)\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    r";
  TEST_ERRORS_1(iftype_float_op_order_left,
    "Inferred possibly integer type A for float literal");

  TearDown();
  SetUp();
  const char* iftype_float_op_order_right =
    "primitive P\n"
    "  fun f[A: (U8 | F32)](): A ? =>\n"
    "    let r: A =\n"
    "      iftype A <: U8 then\n"
    "        1.0 + 1\n"
    "      elseif A <: F32 then\n"
    "        F32(0)\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    r";
  TEST_ERRORS_1(iftype_float_op_order_right,
    "Inferred possibly integer type A for float literal");

  TearDown();
  SetUp();
  const char* iftype_in_tuple_no_root_fallback =
    "primitive P\n"
    "  fun f[A: (U8 | String)]() =>\n"
    "    let r: (Any val, U8) =\n"
    "      (iftype A <: U8 then 1 else (U16(0), U16(0)) end, 2)";
  TEST_ERRORS_1(iftype_in_tuple_no_root_fallback,
    "Multiple possible types for literal");

  TearDown();
  SetUp();
  const char* discarded_iftype_array_no_sibling =
    "primitive P\n"
    "  fun f[A: (U8 | String)](c: Bool, a: Array[A]) =>\n"
    "    if c then\n"
    "      iftype A <: U8 then\n"
    "        [1]\n"
    "      elseif A <: String then\n"
    "        let x: U16 = 1\n"
    "      else\n"
    "        a\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    None";
  TEST_ERRORS_1(discarded_iftype_array_no_sibling,
    "Cannot infer type of unused literal");

  TearDown();
  SetUp();
  const char* untyped_let_iftype_out_of_range_diag =
    "primitive P\n"
    "  fun f[A: (U8 | String)]() =>\n"
    "    let r = iftype A <: U8 then 256 else U8(0) end";
  TEST_ERRORS_1(untyped_let_iftype_out_of_range_diag,
    "Literal value is out of range for type (U8)");

  TearDown();
  SetUp();
  const char* dontcare_iftype_out_of_range_diag =
    "primitive P\n"
    "  fun f[A: (U8 | String)]() =>\n"
    "    _ = iftype A <: U8 then 256 else U8(0) end";
  TEST_ERRORS_1(dontcare_iftype_out_of_range_diag,
    "Literal value is out of range for type (U8)");

  TearDown();
  SetUp();
  const char* untyped_let_iftype_struct_uif_single_diag =
    "struct S\n"
    "  var x: U8 = 0\n"
    "primitive P\n"
    "  fun f[A: Any #any]() ? =>\n"
    "    let r =\n"
    "      iftype A <: U8 then\n"
    "        U8(0)\n"
    "      elseif A <: S val then\n"
    "        recover val S end\n"
    "      elseif A <: U16 then\n"
    "        256\n"
    "      else\n"
    "        error\n"
    "      end";
  TEST_ERRORS_1(untyped_let_iftype_struct_uif_single_diag,
    "and a struct can't be a member of a union type");
}


TEST_F(LiteralTest, IfBranchNumericLiteralErrors)
{
  const char* if_out_of_range_diag =
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    let x = if cond then 256 else U8(0) end";
  TEST_ERRORS_1(if_out_of_range_diag,
    "Literal value is out of range for type (U8)");

  TearDown();
  SetUp();
  const char* if_multi_type_diag =
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    let x = if cond then 1 elseif cond then U8(0) else U16(0) end";
  TEST_ERRORS_1(if_multi_type_diag,
    "Multiple possible types for literal");
}


// A literal that can't take the type of the other branches gives one error, and
// using the value of the control structure doesn't add another one. Only the
// other operand of an `is` can still give it a type.
TEST_F(LiteralTest, BranchLiteralGivesOneError)
{
  struct
  {
    const char* literal;
    const char* other;
    const char* error;
  } const values[] =
  {
    {"256", "U8(0)", "Literal value is out of range for type (U8)"},
    {"1", "(if e then U8(0) else U16(0) end)",
      "Multiple possible types for literal"},
    {"-1", "(if e then U8(0) else U16(0) end)",
      "Multiple possible types for literal"},
    {"((1 + 2) * 3)", "(if e then U8(0) else U16(0) end)",
      "Multiple possible types for literal"},
    {"256 + 2", "U8(0)", "Literal value is out of range for type (U8)"}
  };

  const char* const controls[][3] =
  {
    {"if c then ", " else ", " end"},
    {"if c then 1 elseif e then ", " else ", " end"},
    {"if c then (if e then ", " else ", " end) else U8(1) end"},
    {"ifdef \"x\" then ", " else ", " end"},
    {"iftype A <: U8 then ", " else ", " end"},
    {"try if c then error end; ", " else ", " end"},
    {"while c do ", " else ", " end"},
    {"repeat if c then continue end; ", " until e else ", " end"},
    {"for i in [U8(1)].values() do ", " else ", " end"},
    {"match e | true => ", " else ", " end"},
    {"with d = D do (if c then ", " else ", " end) end"}
  };

  const char* const uses[][2] =
  {
    {"let r = ", ""},
    {"let r: (U8 | U16) = ", ""},
    {"let r: Any val = ", ""},
    {"g(", ")"},
    {"(", ") + U8(1)"},
    {"(", ") is U8(1)"},
    {"(", ").string()"},
    {"", ""},
    {"", "; None"},
    {"if e then return ", " end; None"}
  };

  for(const auto& value : values)
  {
    for(const auto& control : controls)
    {
      for(const auto& use : uses)
      {
        std::string src = std::string("class D\n"
          "  new create() => None\n"
          "  fun dispose() => None\n"
          "primitive P\n"
          "  fun g(x: (U8 | U16)) => None\n"
          "  fun f[A: (U8 | String)](c: Bool, e: Bool): Any val =>\n"
          "    ") + use[0] + control[0] + value.literal + control[1] +
          value.other + control[2] + use[1] + "\n";
        const char* error = value.error;

        // An iftype whose branches don't decide takes the type of the other
        // operand. The builtin package of the tests has no U8.neg.
        if((strncmp(control[0], "iftype", 6) == 0) &&
          (strcmp(use[1], ") is U8(1)") == 0) &&
          (strcmp(value.other, "U8(0)") != 0))
          error = (value.literal[0] == '-') ?
            "couldn't find 'neg' in 'U8'" : NULL;

        check_row(src, error);
      }
    }
  }
}


// The literals get a type from the other branches or from the expected type.
// Both operands of an operator get the same type.
TEST_F(LiteralTest, OperatorTakesOneTypeForBothOperands)
{
  const char* const values[] =
  {
    "if c then 1 + 1.5 elseif d then U8(0) else None end",
    "if c then 1 - (2 * 1.5) elseif d then U8(0) else None end",
    "if c then (if d then 1 else 1.5 end) + 1 elseif d then U8(0) else None "
      "end",
    "try if c then error end; 1 + 1.5 else if d then U8(0) else None end end",
    "match c | true => 1 + 1.5 | false => if d then U8(0) else None end end"
  };

  for(const char* value : values)
  {
    std::string src = "primitive P\n"
      "  fun f(c: Bool, d: Bool, y: (F64 | None)): Bool =>\n"
      "    y is (" + std::string(value) + ")\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(true, false, None)\n";
    SCOPED_TRACE(value);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "ir"));
  }

  // Each number is an F64, whichever operand is the float.
  const char* const operators[] =
  {
    "79 + 1.5",
    "1.5 + 79",
    "79 + (256 + 1.5)",
    "(if d then 79 else 1.5 end) + 1",
    "(if d then 1.5 else 79 end) + 1",
    "1 + (if d then 79 else 1.5 end)"
  };

  for(const char* op : operators)
  {
    std::string src = "primitive P\n"
      "  fun f(c: Bool, d: Bool, y: (F64 | None)): Bool =>\n"
      "    y is (if c then " + std::string(op) + " elseif d then U8(0) else "
      "None end)\n";
    SCOPED_TRACE(op);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
    DO(check_type("F64", TK_NOMINAL, numeric_literal(79)));
  }

  TearDown();
  SetUp();
  DO(test_compile(
    "primitive P\n"
    "  fun f(c: Bool, d: Bool, y: ((F64 | None), F64)): Bool =>\n"
    "    y is (if c then (1 + 1.5, 1) elseif d then (U8(0), F64(1))\n"
    "      else (None, F64(1)) end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true, false, (None, 1))\n",
    "ir"));
}

// More than one type among the other branches is an error for an operator as it
// is for a single literal, even if the expected type is one that the literals
// can have. The error is at the first literal.
TEST_F(LiteralTest, OperatorBesideMoreThanOneTypeIsAnError)
{
  struct
  {
    const char* others;
    const char* error;
  } const rows[] =
  {
    {"elseif d then U8(0) else U16(0) end",
      "Multiple possible types for literal"},
    {"elseif d then a else U8(0) end",
      "could not infer literal type, ambiguous union"},
    {"elseif d then a else b end",
      "Cannot infer a literal type with multiple formal parameters"}
  };

  for(const auto& row : rows)
  {
    struct { const char* text; size_t column; } const literals[] =
    {
      {"79", 21},
      {"-79", 22},
      {"79 + 2", 21},
      {"recover 79 + 2 end", 29},
      {"(if d then 79 else 1 end) + 2", 32}
    };

    for(const auto& literal : literals)
    {
      std::string src = std::string("primitive P\n"
        "  fun f[A: (Real[A] val & Number), B: (Real[B] val & Number)](\n"
        "    c: Bool, d: Bool, a: A, b: B, y: U32): Bool =>\n"
        "    y is (if c then ") + literal.text + " " + row.others + ")\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), row.error);
      DO(check_error_at(0, 4, literal.column));
    }
  }
}

// Only U8 is a number with the `add` of Extra, so B is a U8. So the result of
// the `add` of Extra isn't a second type that `1 + 2` could have in B. In the
// call of `ge`, the literals could also get U8 from `Extra`.
TEST_F(LiteralTest, OperatorThatOtherBranchCanTakeOnlyAsOneNumber)
{
  const char* decls =
    "interface val Extra\n"
    "  fun add(y: U8): (U8 | (U8, U8))\n"
    "primitive P\n"
    "  fun ge[T: Any val](x: T, y: (T | Extra)): T => x\n"
    "  fun gg[T: Any val](x: T, y: (T | U8)): T => x\n"
    "  fun f[A: (U8 | String), B: (Real[B] val & Number & Extra)](x: B) =>\n"
    "    ";

  // Use the real builtin. In the reduced one, no numeric type has an `add` that
  // conflicts with the one of Extra.
  set_builtin(NULL);
  TEST_COMPILE((std::string(decls) +
    "ge(\"s\", iftype A <: U8 then (1 + 2) else x end)").c_str());

  TearDown();
  SetUp();
  set_builtin(NULL);
  TEST_COMPILE((std::string(decls) +
    "gg(x, iftype A <: U8 then (1 + 2) else x end)").c_str());
}

// A literal beside an element with an error is valid once that error is fixed.
TEST_F(LiteralTest, ArrayElementErrorBesideLiteralGivesOneError)
{
  struct
  {
    const char* element;
    const char* bad;
    const char* good;
    const char* error;
  } const rows[] =
  {
    {"if e then return % else U8(1) end", "U8(\"a\")", "U8(4)",
      "argument not assignable to parameter"},
    {"if e then return (if c then % else U8(0) end) else U8(1) end", "256", "3",
      "Literal value is out of range for type (U8)"},
    {"match U8(1) | let q: U8 if (if c then % else U8(0) end) == q => U8(1) "
      "else U8(2) end", "256", "3",
      "Literal value is out of range for type (U8)"}
  };

  for(const auto& row : rows)
  {
    for(const char* array : {"[$; 2]", "[2; $]", "[$; U8(2)]"})
    {
      for(const char* cap : {"ref", "val"})
      {
        for(const char* value : {row.bad, row.good})
        {
          std::string element = row.element;
          element.replace(element.find('%'), 1, value);
          std::string literal = array;
          literal.replace(literal.find('$'), 1, element);
          std::string src = "primitive P\n"
            "  fun f(c: Bool, e: Bool): U8 =>\n"
            "    let q: (Array[U8] " + std::string(cap) + " | Array[U16] " +
              cap + ") = " + literal + "\n"
            "    0\n";
          SCOPED_TRACE(src);
          TearDown();
          SetUp();

          if(value == row.good)
            TEST_COMPILE(src.c_str());
          else
            TEST_ERRORS_1(src.c_str(), row.error);
        }
      }
    }
  }

  // Each element's own error is reported.
  TearDown();
  SetUp();
  TEST_ERRORS_2(
    "primitive P\n"
    "  fun f(e: Bool): U8 =>\n"
    "    let q: (Array[U8] | Array[U16]) =\n"
    "      [if e then return U8(\"a\") else U8(1) end; U8(true); 2]\n"
    "    0\n",
    "argument not assignable to parameter",
    "argument not assignable to parameter");
}

// An error in a value of a control structure, an array literal or a tuple is
// the only error, even when another value is a literal.
TEST_F(LiteralTest, ErrorBesideLiteralGivesOneError)
{
  const char* const uses[] =
  {
    // The body or the else of a loop that has a type from a break.
    "let r = while c do if e then break 5 end; % else 1 end",
    "let r = repeat if e then break 5 end; % until c end",
    "let r = while c do if e then break 5 end; 1 else % end",
    "let r = repeat if e then break 5 end; if c then continue end; 1 until c "
      "else % end",

    // The value of a break.
    "let r = while c do if e then break (%) end; 1 else 2 end",
    "let r = while c do if e then break (%) end; if c then break 5 end; 1 "
      "else 2 end",
    "let r = repeat if e then break (%) end; 1 until c end",

    // Another case of a match.
    "let r = match c | true => % | false => 5 end",
    "let r = match c | true => 5 | false => % end",

    // Another element of an array literal or a tuple.
    "let r = [1; %]",
    "let r = [%; 1]",
    "let r = (1, %)",
    "let r = (%, 1)"
  };

  struct
  {
    const char* value;
    const char* error;
  } const values[] =
  {
    {"if c then 256 else U8(0) end",
      "Literal value is out of range for type (U8)"},
    {"U8(\"a\")", "argument not assignable to parameter"}
  };

  for(const auto& value : values)
  {
    for(const char* use : uses)
    {
      std::string body = use;
      body.replace(body.find('%'), 1, value.value);
      std::string src = "primitive P\n"
        "  fun f(c: Bool, e: Bool) =>\n"
        "    " + body + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), value.error);
    }
  }
}


// An error in a case body doesn't hide an error in what the match covers.
TEST_F(LiteralTest, MatchCaseErrorKeepsCoverageErrors)
{
  struct
  {
    const char* match;
    const char* error;
  } const cases[] =
  {
    {"match \\exhaustive\\ x | let y: U8 => U8(\"a\") | let z: String => 1 end",
      "match marked \\exhaustive\\ is not exhaustive"},
    {"match c | true => U8(\"a\") | false => 1 else 2 end",
      "match is exhaustive, the else clause is unreachable"},
    {"match c | true => 1 | false => U8(\"a\") | true => 2 end",
      "match contains unreachable cases"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("primitive P\n"
      "  fun f(c: Bool, x: (U8 | String | None)) =>\n"
      "    let r = ") + c.match + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_2(src.c_str(), "argument not assignable to parameter", c.error);
  }
}


// The other values still give the match or loop its type, so nothing that uses
// the type is a second error.
TEST_F(LiteralTest, ValueWithErrorLeavesTheTypeOfTheOtherValues)
{
  const char* const values[] =
  {
    "match c | true => K(U8(\"a\")) | false => K end",
    "match c | true => K | false => K(U8(\"a\")) end",
    "while c do if e then break K(U8(\"a\")) end; K else K end",
    "repeat if e then break K(U8(\"a\")) end; K until c end"
  };

  const char* const uses[] =
  {
    "(%).k([])",
    "(%).l({(x) => x})",
    "(%).a = []",
    "(%).>k([]).>k([])",
    "let r = %; r.k([])",
    "var r = %; r.l({(x) => x})",
    "let r = %; r.a = [as U8: 1]; r.a = []",
    "(let r, let s) = (%, U8(1)); r.k([])",
    "P.q(%).k([])",
    "P.h(%, [])",
    "P.h(%, recover [] end)"
  };

  for(const char* value : values)
  {
    for(const char* use : uses)
    {
      std::string body = use;
      body.replace(body.find('%'), 1, value);
      std::string src = "class K\n"
        "  var a: Array[U8] = Array[U8]\n"
        "  new create(x: U8 = 0) => None\n"
        "  fun ref k(x: Array[U8]) => None\n"
        "  fun ref l(x: {(U8): U8}) => None\n"
        "primitive P\n"
        "  fun q[T: Any #any](x: T): T^ => consume x\n"
        "  fun h[T: Any #any](y: T, x: Array[T]) => None\n"
        "  fun f(c: Bool, e: Bool) =>\n"
        "    " + body + "\n    None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
    }
  }
}

// After an error outside of a `break`, the `break` values give the loop its
// type.
TEST_F(LiteralTest, LoopWithErrorHasTheTypeOfItsBreakValues)
{
  const char* argument = "argument not assignable to parameter";
  const char* condition = "condition must be a Bool";

  const struct
  {
    const char* loop;
    const char* error;
  } rows[] =
  {
    {"while c do if e then break K end; K(U8(\"a\")) else K end", argument},
    {"while c do if e then break K end; K else K(U8(\"a\")) end", argument},
    {"while \"x\" do if e then break K end; K else K end", condition},
    {"repeat if e then break K end; K(U8(\"a\")) until c end", argument},
    {"repeat if e then break K end; K until \"x\" end", condition},
    {"repeat if e then break K end; K until c else K end", "unreachable code"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class K\n"
      "  new create(x: U8 = 0) => None\n"
      "  fun ref k(x: Array[U8]) => None\n"
      "primitive P\n"
      "  fun f(c: Bool, e: Bool) =>\n"
      "    (") + row.loop + ").k([])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), row.error);
  }
}

// A value that jumps away has no type, but it isn't an error.
TEST_F(LiteralTest, ValueThatJumpsAwayBesideLiteral)
{
  for(const char* body : {
    "let r: (Array[U8] | Array[U16]) = [iftype A <: U8 then U8(1) else return "
      "end]",
    "let r: (Array[U8] | Array[U16]) = [iftype A <: U8 then return else U8(1) "
      "end]",
    "let r: U8 = match c | true => return | false => 1 end",
    "let r: U8 = match c | true => 1 else return end",
    "let r: U8 = while c do if c then break 1 end; return else 2 end"})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string("primitive P\n"
      "  fun f[A: (U8 | U16)](c: Bool) =>\n"
      "    ") + body + "\n").c_str());
  }
}

// A tuple element that jumps away is reported even if another element has an
// error.
TEST_F(LiteralTest, TupleWithAnErrorAndAJumpGivesBothErrors)
{
  for(const char* tuple : {"(1, U8(\"a\"), return)", "(1, return, U8(\"a\"))",
    "(U8(\"a\"), 1, return)", "(return, 1, U8(\"a\"))"})
  {
    std::string src = std::string("primitive P\n"
      "  fun f() =>\n"
      "    let r = ") + tuple + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_2(src.c_str(), "argument not assignable to parameter",
      "a tuple can't contain an expression that jumps away with no value");
  }
}

// An error in a loop's condition, a `break` value that jumps away, or an
// unreachable `else` is the only error, even if another `break` value is a
// literal.
TEST_F(LiteralTest, LoopErrorBesideLiteralBreakGivesOneError)
{
  struct
  {
    const char* loop;
    const char* error;
  } const cases[] =
  {
    {"while \"x\" do if e then break 5 end; 1 else 2 end",
      "condition must be a Bool"},
    {"while c do if e then break 5 end; if c then break (return) end; 1 "
      "else 2 end",
      "break value cannot be an expression that jumps away with no value"},
    {"repeat if e then break 5 end; 1 until c else 2 end",
      "unreachable code"},
    {"repeat if e then break 5 end; 1 until \"x\" end",
      "condition must be a Bool"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("primitive P\n"
      "  fun f(c: Bool, e: Bool) =>\n"
      "    let r = ") + c.loop + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.error);
  }
}


// An iftype can be an element of an array literal with more than one possible
// element type. If one of its literals can't take the type of the other
// branches, that's an error, even if another one can.
TEST_F(LiteralTest, IftypeInArrayWithMoreThanOnePossibleType)
{
  const char* no_operator =
    "primitive P\n"
    "  fun f[A: (U16 | F64 | String)](x: A) =>\n"
    "    let r: (Array[U8] | Array[F64]) =\n"
    "      [iftype A <: F64 then x else (1 and 2) end]";
  TEST_ERRORS_1(no_operator, "couldn't find 'op_and' in 'F64'");
  DO(check_error_at(0, 4, 39));

  TearDown();
  SetUp();
  const char* no_operator_after_number =
    "primitive P\n"
    "  fun f[A: (U16 | F64 | U8)](x: A) =>\n"
    "    let r: (Array[A] | Array[(F64 | U8 | A)]) =\n"
    "      [iftype A <: U16 then 1 elseif A <: F64 then F64(0)\n"
    "        else (1 and 2) end]";
  TEST_ERRORS_1(no_operator_after_number, "couldn't find 'op_and' in 'F64'");

  // The literal can be a U8 here, so the array's type is Array[U8].
  TearDown();
  SetUp();
  const char* number =
    "primitive P\n"
    "  fun f[A: (U8 | String)]() =>\n"
    "    let r: (Array[U8] | Array[U16]) =\n"
    "      [iftype A <: U8 then 1 else U8(0) end]";
  TEST_COMPILE(number);
}


// In a constructor, an argument is visited early if it can complete the object.
// That reports the error in the branch before the array literal gets its type.
TEST_F(LiteralTest, IftypeInArrayWithAnEarlierErrorInABranch)
{
  const char* argument = "argument not assignable to parameter";

  const struct
  {
    const char* branch;
    const char* error;
  } rows[] =
  {
    {"if c then 256 else U8(1) end",
      "Literal value is out of range for type (U8)"},
    {"U8(\"a\")", argument},
    {"(1, U8(\"a\"))", argument},
    {"(1, return)",
      "a tuple can't contain an expression that jumps away with no value"},
    {"match c | true => 1 | false => U8(\"a\") end", argument}
  };

  for(const auto& row : rows)
  {
    for(bool in_then : {true, false})
    {
      std::string src = std::string("class C[A: (U8 | U16)]\n"
        "  var code: U8\n"
        "  new create(x: (U8 | None), c: Bool) =>\n"
        "    foo([(match x | None => code = 1 | let u: U8 => code = 2 end\n"
        "      iftype A <: U8 then ") + (in_then ? row.branch : "U8(1)") +
        " else " + (in_then ? "U8(1)" : row.branch) + " end)])\n"
        "  fun ref foo(xs: (Array[U8] | Array[U16])) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      const char* errors[] = {row.error, NULL};
      DO(test_expected_errors(src.c_str(), "ir", errors));
    }
  }
}

// An iftype with a literal in a nested array literal can be an element.
TEST_F(LiteralTest, IftypeInArrayWithNestedArrayLiteral)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | String)]() =>\n"
    "    let a = [iftype A <: U8 then [1] else [U8(0)] end]\n"
    "    let b = [iftype A <: U8 then [U8(0)] else [1; 2] end]\n"
    "    let c: (Array[Array[U8]] | Array[Array[F64]]) =\n"
    "      [iftype A <: U8 then [1] else [U8(0)] end]\n"
    "    let d: Array[Array[U8]] = a\n"
    "    let e: Array[Array[U8]] = b";
  TEST_COMPILE(src);
}


// An array literal doesn't hide or replace the error for a literal in an iftype
// element, with or without an expected element type.
TEST_F(LiteralTest, IftypeInArrayGivesExactError)
{
  const char* const uses[][2] =
  {
    {"let r = [", "]"},
    {"let r: (Array[U8] | Array[U16]) = [", "]"},
    {"let r: Array[U8] = [", "]"},
    {"[", "].size()"},
    {"[", "]; None"},
    {"let r = [", "; U8(1)]"},
    {"let r = [[", "]]"}
  };

  for(const auto& use : uses)
  {
    std::string src = std::string("primitive P\n"
      "  fun f[A: (U8 | String)](c: Bool) =>\n"
      "    ") + use[0] + "iftype A <: U8 then 256 else U8(0) end" + use[1] +
      "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "Literal value is out of range for type (U8)");
  }

  TearDown();
  SetUp();
  const char* many_types =
    "primitive P\n"
    "  fun f[A: (U8 | String)](c: Bool) =>\n"
    "    let r =\n"
    "      [iftype A <: U8 then 1 else if c then U8(0) else U16(0) end end]";
  TEST_ERRORS_1(many_types, "Multiple possible types for literal");
}


// The other branches have a number type and a type parameter, or two type
// parameters, so the literal's type is ambiguous. The error is at the literal
// and not at one of those types, which can be in another file.
TEST_F(LiteralTest, AmbiguousOtherBranchesErrorIsAtTheLiteral)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: (Real[A] val & Number)](x: A, c: Bool, e: Bool) =>\n"
    "    let r = if c then 1 elseif e then U8(0) else x end";
  TEST_ERRORS_1(src, "could not infer literal type, ambiguous union");

  DO(check_error_at(0, 3, 23));

  TearDown();
  SetUp();
  const char* two_typeparams =
    "primitive P\n"
    "  fun f[A: (Real[A] val & Number), B: (Real[B] val & Number)](x: A,\n"
    "    y: B, c: Bool, e: Bool)\n"
    "  =>\n"
    "    let r = if c then 1 elseif e then x else y end";
  TEST_ERRORS_1(two_typeparams,
    "Cannot infer a literal type with multiple formal parameters");
  DO(check_error_at(0, 5, 23));
}


// If the type of the other branches is ambiguous, the call's inference error is
// the only one.
TEST_F(LiteralTest, AmbiguousOtherBranchesInArgumentGivesOneError)
{
  for(const char* other : {"U8(0)", "b"})
  {
    std::string src = std::string("primitive P\n"
      "  fun h[X: Any #any](x: X) => None\n"
      "  fun f[A: (Real[A] val & Number), B: (Real[B] val & Number)](a: A,\n"
      "    b: B, c: Bool)\n"
      "  =>\n"
      "    h(iftype A <: U8 then 1 else if c then ") + other +
      " else a end end)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "could not infer the type arguments of 'h'");
  }
}


// The literal gets the expected type if the other branches have no type for it.
TEST_F(LiteralTest, BranchLiteralTakesExpectedTypeWithoutOtherNumericBranch)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool, e: Bool): (U16 | String) =>\n"
    "    if c then 79 elseif e then \"a\" else \"b\" end";
  TEST_COMPILE(src);
  DO(check_type("U16", TK_NOMINAL, numeric_literal(79)));
}


// The last branch is a literal that also has a type for its other values. The
// branches before it have other types and no literal.
TEST_F(LiteralTest, LiteralBranchWithOtherValuesAfterOtherTypes)
{
  const char* bodies[] = {
    // match
    "    match n\n"
    "    | 1 => a\n"
    "    | 2 => \"s\"\n"
    "    | 3 => if c then None else 0 end\n"
    "    else a\n"
    "    end\n",

    // while
    "    while c do\n"
    "      if c then break a end\n"
    "      \"s\"\n"
    "    else\n"
    "      if c then None else 0 end\n"
    "    end\n",

    // repeat
    "    repeat\n"
    "      if c then break a end\n"
    "      if c then continue end\n"
    "      \"s\"\n"
    "    until c else\n"
    "      if c then None else 0 end\n"
    "    end\n",

    // iftype
    "    iftype A <: U8 then a\n"
    "    else\n"
    "      if c then \"s\" else 0 end\n"
    "    end\n",

    // if
    "    if c then a\n"
    "    elseif n == 1 then \"s\"\n"
    "    else\n"
    "      if c then None else 0 end\n"
    "    end\n",

    // try
    "    try\n"
    "      if c then error end\n"
    "      if c then a else \"s\" end\n"
    "    else\n"
    "      if c then None else 0 end\n"
    "    end\n"};

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src =
      "primitive P\n"
      "  fun f[A: Any val](a: U8, n: U32, c: Bool): (U8 | String | None) =>\n";
    src += body;
    src += "actor Main\n"
      "  new create(env: Env) => P.f[U8](1, 2, true)\n";
    DO(test_compile(src.c_str(), "ir"));
  }
}


TEST_F(LiteralTest, DefaultArgumentLiteralTypedByTypeParameterRejected)
{
  {
    SCOPED_TRACE("method_type_parameter");
    const char* src =
      "interface val Num[A]\n"
      "  fun add(y: A): A\n"
      "primitive P\n"
      "  fun f[A: (Real[A] val & Num[A] val)](x: A = 255): A => x + 1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[U8]()\n"
      "    P.f[U64]()\n";

    const char* errs[] = {
      "could not infer literal type, no valid types found",
      "could not infer literal type, no valid types found",
      NULL
    };
    DO(test_expected_errors(src, "expr", errs));
    DO(check_error_at(0, 4, 47));
    DO(check_error_at(1, 4, 62));
  }

  {
    SCOPED_TRACE("class_type_parameter");
    TearDown();
    SetUp();
    const char* src =
      "interface val Num[A]\n"
      "  fun add(y: A): A\n"
      "class G[A: (Real[A] val & Num[A] val)]\n"
      "  fun f(x: A = 255): A => x + 1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[U8].f()\n"
      "    G[U64].f()\n";

    const char* errs[] = {
      "could not infer literal type, no valid types found",
      "could not infer literal type, no valid types found",
      NULL
    };
    DO(test_expected_errors(src, "expr", errs));
    DO(check_error_at(0, 4, 16));
    DO(check_error_at(1, 4, 31));
  }
}

TEST_F(LiteralTest, MatchOnLiteralGivesOneError)
{
  for(const char* cases : {"| 2 => 3", "| 2 => 3 | 4 => 5",
    "| let x: U8 => 3 | let y: U16 => 5"})
  {
    std::string src = std::string("primitive P\n"
      "  fun f() =>\n"
      "    match 1 ") + cases + " end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "cannot infer type for literal match expression");
  }
}


// A lambda or an empty array that needs its type from the same call isn't a
// second error.
TEST_F(LiteralTest, ErrorInArgumentOfInferredCallGivesOneError)
{
  const char* argument = "argument not assignable to parameter";
  const char* element = "array element not a subtype of specified array type";

  struct
  {
    const char* value;
    const char* error;
  } const values[] =
  {
    {"U8(\"a\")", argument},
    {"if c then U8(\"a\") else U8(1) end", argument},
    {"match c | true => U8(\"a\") | false => U8(1) end", argument},
    {"match c | true => U8(\"a\") | false => 1 end", argument},
    {"while c do if c then break U8(\"a\") end; U8(1) else U8(2) end",
      argument},
    // The `1` has no type, and it can't be checked without one.
    {"while c do if c then break U8(0) end; 1 else U8(\"a\") end", argument},
    // The inner match has no type, so neither does the `1`.
    {"match c | true => match c | true => 1 | false => U8(\"a\") end "
      "| false => U8(0) end", argument},
    // An array literal with an error stays in the tree as an array literal.
    {"match c | true => [as U8: \"a\"] | false => U8(1) end", element},
    {"while c do if c then break [as U8: \"a\"] end; U8(1) else U8(2) end",
      element},
    {"if c then 256 else U8(0) end",
      "Literal value is out of range for type (U8)"}
  };

  const char* const calls[] =
  {
    "P.g({(x) => x}, %)",
    "P~g({(x) => x}, %)",
    "P.g(if c then {(x) => x} else {(x) => x} end, %)",
    "P.g(match c | true => {(x) => x} | false => {(x) => x} end, %)",
    "P.g(try {(x) => x} else {(x) => x} end, %)",
    "P.g(recover {(x) => x} end, %)",
    "P.g(where y = %, x = if c then {(x) => x} else {(x) => x} end)",
    "P.t(({(x) => x}, 1), %)",
    "P.a([{(x) => x}], %)",
    "P.g({(x) => x} where y = %)",
    "P.g(where y = %, x = {(x) => x})",
    "P.h(%, [])",
    "P.h(where x = [], y = %)",
    "P.h(%, if c then [] else [] end)",
    "P.h(%, match c | true => [] | false => [] end)",
    "P.h(%, try [] else [] end)",
    "P.h(%, recover [] end)",
    "P.h(where x = if c then [] else [] end, y = %)",
    "P.aa(%, [[]])",
    "K({(x) => x}, %)",
    "K.create({(x) => x}, %)",
    // The array has a written element type, so it isn't what needs a type.
    "P.v([as U8: %])",
    "P.v([as U8: 1; %])",
    "P.v([as (U8 | None): %])",
    "P.v(where x = [as U8: %])",
    "P.v(recover [as U8: %] end)",
    "P.j([as U8: %], 1)",
    "P.h(U8(1), [as U8: %])",
    // An iso receiver is only recovered if the arguments are safe for that.
    "P.u(%)",
    "r.u(%)",
    "r.v(%)"
  };

  const char* decls =
    "class R\n"
    "  fun ref u(y: U8) => None\n"
    "  fun ref v(y: (U8 | None)) => None\n"
    "class K[T: Any #any]\n"
    "  new create(x: {(T): T}, y: T) => None\n"
    "primitive P\n"
    "  fun g[T: Any #any](x: {(T): T}, y: T) => None\n"
    "  fun h[T: Any #any](y: T, x: Array[T]) => None\n"
    "  fun t[T: Any #any](x: ({(T): T}, U8), y: T) => None\n"
    "  fun a[T: Any #any](x: Array[{(T): T}], y: T) => None\n"
    "  fun aa[T: Any #any](y: T, x: Array[Array[T]]) => None\n"
    "  fun d[T: Any #any = U8, S: Any #any](x: {(T): S}, y: T) => None\n"
    "  fun e[S: Any #any, T: Any #any = U8](x: {(T): S}, y: T) => None\n"
    "  fun i[T: Any #any](x: {(T): T}, y: U8) => None\n"
    "  fun j[T: Any #any](x: Array[T], y: U8) => None\n"
    "  fun n(y: U8, x: {(U8): U8}) => None\n"
    "  fun v[T: Any #any](x: T) => None\n"
    "  fun o[T: Any #any](z: U8 = 1, x: {(T): T}) => None\n"
    "  fun u(y: U8) => None\n"
    "  fun f(c: Bool, r: R iso) =>\n"
    "    ";

  for(const auto& value : values)
  {
    for(const char* call : calls)
    {
      std::string body = call;
      body.replace(body.find('%'), 1, value.value);
      std::string src = decls + body + "\n    None\n"
        "  fun later() => U8(true)\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      // The compiler goes on to the next method.
      TEST_ERRORS_2(src.c_str(), value.error, argument);
    }
  }

  // The type parameter that the bad argument would determine has a default.
  for(const char* call : {"P.d({(x) => x}, U8(\"a\"))",
    "P.e({(x) => x}, U8(\"a\"))"})
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    TEST_ERRORS_1((std::string(decls) + call + "\n").c_str(), argument);
  }

  // The value with the error gives no second error when the control structure
  // doesn't fit the expected type, and neither does a literal that the error
  // leaves without a type. `own` is whether another value has a type that
  // doesn't fit. The constructor has to be a `ref` one, because a `C iso^`
  // always fits.
  struct
  {
    const char* value;
    const char* error;
    bool own;
  } const controls[] =
  {
    {"repeat if c then break C end; 1 until c else 1 end", "unreachable code",
      false},
    {"repeat if c then break C end; 1 until c else C end", "unreachable code",
      false},
    {"repeat if c then break C end; C until c else 1 end", "unreachable code",
      false},
    {"match c | true => U8(\"a\"); C | false => C end", argument, false},
    {"while c do if c then break (U8(\"a\"); C) end; C else C end", argument,
      false},
    {"while c do if c then break C end; U8(\"a\") else C end", argument, false},
    {"match c | true => C | false => U8(\"a\") end", argument, false},
    {"if c then match c | true => C | false => U8(\"a\") end else C end",
      argument, false},
    {"match c | true => None | false => U8(\"a\") end", argument, true},
    {"while c do if c then break None end; U8(\"a\") else C end", argument,
      true}
  };

  struct
  {
    const char* method;
    const char* own_error;
  } const uses[] =
  {
    {"  fun f(c: Bool) => P.w(%)\n", argument},
    {"  fun f(c: Bool) => let z: C val = %\n",
      "right side must be a subtype of left side"},
    {"  fun f(c: Bool): C val =>\n    if c then return % end\n    C\n",
      "returned value isn't the return type"},
    {"  fun f(c: Bool): C val => %\n",
      "function body isn't the result type"},
    {"  fun f(c: Bool) => [as C val: %]\n",
      "array element not a subtype of specified array type"}
  };

  for(const auto& control : controls)
  {
    for(const auto& use : uses)
    {
      std::string method = use.method;
      method.replace(method.find('%'), 1, control.value);
      std::string src = "class C\n"
        "  new create() => None\n"
        "primitive P\n"
        "  fun w(x: C val) => None\n" + method;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(control.own)
      {
        TEST_ERRORS_2(src.c_str(), control.error, use.own_error);
      } else {
        TEST_ERRORS_1(src.c_str(), control.error);
      }

      // The first error is in the control structure.
      size_t pos = src.find((control.error == argument) ? "\"a\"" :
        "until c else ") + ((control.error == argument) ? 0 : 13);
      size_t line_start = src.rfind('\n', pos) + 1;
      size_t line = 1 + std::count(src.begin(), src.begin() + line_start, '\n');
      check_error_at(0, line, pos - line_start + 1);
    }
  }

  // The type is a union with a struct until the constructor calls are
  // recovered.
  for(const char* value : {
    "if c then S elseif d then S.v() else "
      "(match d | true => S | false => U8(\"a\") end) end",
    "match c | true => S | false => if d then S.v() else U8(\"a\") end end",
    "while c do if d then break U8(\"a\") end; S else S.v() end",
    "if c then S elseif d then S.v() else "
      "while c do if d then break S end; 1 else U8(\"a\") end end"})
  {
    for(const char* use : {"P.w(%)", "let z: S val = %"})
    {
      std::string body = use;
      body.replace(body.find('%'), 1, value);
      std::string src = "struct S\n"
        "  new create() => None\n"
        "  new val v() => None\n"
        "primitive P\n"
        "  fun w(x: S val) => None\n"
        "  fun f(c: Bool, d: Bool) =>\n"
        "    " + body + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), argument);
    }
  }

  // Each value fits the parameter without being recovered, so the receiver can
  // be recovered. That is known only from the branches: a `D ref` isn't safe by
  // itself.
  for(const char* value : {
    "if c then D.t() else match d | true => D | false => U8(\"a\") end end",
    "if c then D.t() else while c do if d then break D end; U8(\"a\") else "
      "D.t() end end"})
  {
    for(const char* call : {"r.x(%)", "r.y(%)", "r.z({(x) => x}, %)"})
    {
      std::string body = call;
      body.replace(body.find('%'), 1, value);
      std::string src = "class D\n"
        "  new create() => None\n"
        "  new tag t() => None\n"
        "class R\n"
        "  fun ref x(v: Any tag) => None\n"
        "  fun ref y(v: (None | D tag)) => None\n"
        "  fun ref z[T: Any #any](g: {(T): T} val, v: T) => None\n"
        "primitive P\n"
        "  fun f(r: R iso, c: Bool, d: Bool) =>\n"
        "    " + body + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), argument);
    }
  }

  // The `1` would be a U8 without the error, and that fits.
  for(const char* value : {
    "while c do if c then break C end; 1 else U8(\"a\") end",
    "match c | true => while c do if c then break C end; 1 else U8(\"a\") end "
      "| false => C end"})
  {
    std::string src = std::string("class C\n"
      "primitive P\n"
      "  fun f(c: Bool) =>\n"
      "    let z: Any val = ") + value + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), argument);
  }

  // Without an error in another argument, it is an error of its own.
  for(const char* call : {"P.i({(x) => x}, 1)",
    "P.i(where y = 1, x = {(x) => x})", "P~i(where y = 1, x = {(x) => x})"})
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    TEST_ERRORS_2((std::string(decls) + call + "\n").c_str(),
      "from this call's arguments",
      "a lambda parameter must specify a type or be inferable from context");
  }

  for(const char* call : {"P.j([], 1)", "P.j(where y = 1, x = [])",
    "P.j(where x = [], y = 1)"})
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    TEST_ERRORS_2((std::string(decls) + call + "\n").c_str(),
      "could not infer the type arguments of 'j' from this call's arguments",
      "an empty array literal must specify the element type");
  }

  // These errors don't come from the call.
  struct
  {
    const char* call;
    const char* first;
    const char* second;
  } const own[] =
  {
    {"P.h(U8(\"a\"), if [] then [] else [] end)", argument,
      "an empty array literal must specify the element type"},
    {"P.g(if {(x) => x} then {(x) => x} else {(x) => x} end, U8(\"a\"))",
      argument,
      "a lambda parameter must specify a type or be inferable from context"},
    {"P.n(U8(\"a\"), {(x) => U8(true)})", argument, argument},
    {"P.h(where x = [])", "could not infer the type arguments of 'h'",
      "an empty array literal must specify the element type"},
    {"P.o(where x = {(x) => x})", "from this call's arguments",
      "a lambda parameter must specify a type or be inferable from context"}
  };

  for(const auto& row : own)
  {
    SCOPED_TRACE(row.call);
    TearDown();
    SetUp();
    TEST_ERRORS_2((std::string(decls) + row.call + "\n").c_str(), row.first,
      row.second);
  }
}


// A program with the method `fun f(d: Bool)`, whose body is the line `body`.
static std::string operator_program(const char* result, const char* body)
{
  return std::string("primitive NumLike\n"
    "  fun add(y: F64): F64 => y\n"
    "  fun neg(): String => \"\"\n"
    "primitive P\n"
    "  fun f(d: Bool): ") + result + " =>\n"
    "    " + body + "\n";
}


// A `recover` has a literal type if one of its values is a literal that can't
// take its type from the others. If it's the argument of an operator, all its
// values need the type that the other operand gets.
TEST_F(LiteralTest, OperatorArgumentRecoverWithAnotherType)
{
  struct { const char* value; size_t column; } const errors[] =
  {
    {"3 + (recover val if d then 2.5 else U8(7) end end)", 10},
    {"3 + (recover val if d then 2.5 else P end end)", 10},
    {"3 + (recover val match d | true => 2.5 end end)", 10},
    {"3 + (recover val while d do 2.5 else None end end)", 10},
    {"3 + (recover val recover val if d then 2.5 else U8(7) end end end)", 10},
    {"3 + (if d then recover val if d then 2.5 else P end end else 1 end)", 10},
    {"1 + (3 + (recover val if d then 2.5 else U8(7) end end))", 15},
    {"(3 + (recover val if d then 2.5 else P end end)) + "
      "(recover val if d then 2.5 else P end end)", 11},
    {"if d then 3 + (recover val if d then 2.5 else P end end) else F64(1) end",
      20}
  };

  for(const auto& row : errors)
  {
    SCOPED_TRACE(row.value);
    std::string src = operator_program("F64", row.value);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
    DO(check_error_at(0, 6, row.column));
  }

  const char* const valid[] =
  {
    // All the values take the type of the other operand.
    "79 + (recover if d then 2.5 else 1 end end)",
    "79 + (recover val if d then 2.5 else return 1 end end)",

    // The `recover` already has a type here, and gives it to the 79.
    "let r = 79 + (recover val if d then 2.5 else F64(7) end end); r",
    "let r = 1 + (79 + (recover val if d then 2.5 else F64(7) end end)); r"
  };

  for(const char* value : valid)
  {
    SCOPED_TRACE(value);
    std::string src = operator_program("F64", value);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
    DO(check_type("F64", TK_NOMINAL, numeric_literal(79)));
  }
}


// The same goes for a type parameter that is a number.
TEST_F(LiteralTest, OperatorOnATypeParameterRecoverWithAnotherType)
{
  struct { const char* body; size_t column; const char* error; } const rows[] =
  {
    {"3 + (recover val if d then 2 else P end end)", 10,
      "argument not assignable to parameter"},
    {"3 + (recover box 2 end)", 10, "argument not assignable to parameter"},

    // The condition of the iftype doesn't apply to the type of the `recover` or
    // the `if` around it.
    {"3 + (recover val iftype A <: U8 then 1 else 2 end end)", 10,
      "argument not assignable to parameter"},
    {"3 + (if d then iftype A <: U8 then 1 else 2 end else 1 end)", 10,
      "argument not assignable to parameter"},
    {"3 + -(iftype A <: U8 then 1 else 2 end)", 9,
      "argument not assignable to parameter"},
    {"(recover tag 2 end) + 3", 25,
      "receiver type is not a subtype of target type"}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(row.body);
    std::string src = std::string("primitive P\n"
      "  fun f[A: (Real[A] val & Number)](d: Bool): A =>\n"
      "    ") + row.body + "\n";
    TearDown();
    SetUp();
    set_builtin(NULL);
    TEST_ERRORS_1(src.c_str(), row.error);
    DO(check_error_at(0, 3, row.column));
  }
}


// The argument also has to be a val. A box can be read, but it isn't enough.
TEST_F(LiteralTest, OperatorArgumentRecoverWithAnotherCapability)
{
  for(const char* value : {"3 + (recover box 2.5 end)",
    "3 + (recover tag 2.5 end)",
    "(recover box 3 end) + (recover box 2.5 end)"})
  {
    SCOPED_TRACE(value);
    std::string src = operator_program("F64", value);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "argument not assignable to parameter",
      "the literals in this operator have the type F64 val"));
  }
}


// An array literal is a literal too, and it isn't a number.
TEST_F(LiteralTest, OperatorArgumentArray)
{
  std::string src = operator_program("(F64 | Array[F64])", "3 + [1.5; 2.5]");
  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
}


// The operator gives an F64 val for a `box` receiver too. A `tag` receiver is
// an error, because it can't be read.
TEST_F(LiteralTest, OperatorReceiverRecoverWithAnotherCapability)
{
  for(const char* value : {"(recover box 2.5 end) + 79",
    "3 + ((recover box 2.5 end) + 79)", "-(recover box -79 end)"})
  {
    SCOPED_TRACE(value);
    std::string src = operator_program("F64", value);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
    DO(check_type("F64", TK_NOMINAL, numeric_literal(79)));
  }

  for(const char* value : {"(recover tag 2.5 end) + 1.5",
    "-(recover tag 2.5 end)"})
  {
    SCOPED_TRACE(value);
    std::string src = operator_program("F64 tag", value);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "receiver type is not a subtype of target type");
  }
}


// The type that inference expects for the operator is the one that it gets.
TEST_F(LiteralTest, OperatorReceiverRecoverInAGenericCall)
{
  const char* src =
    "primitive P\n"
    "  fun g[X: Any val = (F64 | String)](x: X, z: X) => None\n"
    "  fun f[A: Any val](d: Bool) =>\n"
    "    g(\"a\", if d then\n"
    "      iftype A <: U8 then (recover box 2.5 end) + 1.5 else 2 end\n"
    "    else 3 end)\n";
  TEST_COMPILE(src);
}


// The receiver can also be a value of another type that has the operator. Then
// both methods have to accept the argument, and the type of the result is the
// union of their result types.
TEST_F(LiteralTest, OperatorReceiverRecoverWithAnotherTypeWithTheOperator)
{
#define RECEIVER "(recover val if d then 2.5 else NumLike end end)"

  struct { const char* result; const char* value; const char* error; }
    const rows[] =
  {
    {"F64", RECEIVER " + 1.5", NULL},
    {"F64", "3 + (" RECEIVER " + 1.5)", NULL},
    {"(F64 | String)", "-" RECEIVER, NULL},
    {"(F64 | NumLike)", RECEIVER " + " RECEIVER,
      "argument not assignable to parameter"},
    {"(F64 | NumLike)", "-" RECEIVER, "function body isn't the result type"}
  };

#undef RECEIVER

  for(const auto& row : rows)
  {
    SCOPED_TRACE(row.value);
    std::string src = operator_program(row.result, row.value);
    TearDown();
    SetUp();

    if(row.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), row.error);
    }
  }
}


// If the number is a subtype of the other type in the receiver, the receiver
// has that type, and that type isn't a number type. Neither is a type parameter
// that can be another type.
TEST_F(LiteralTest, OperatorReceiverRecoverWithASupertypeOfTheNumber)
{
#define VALUE \
  "(recover val if d then 2.5 else let c: HasAdd ref = C; c end end)"

  struct
  {
    const char* add_result;
    const char* result;
    const char* value;
    const char* error;
  } const rows[] =
  {
    {"F64", "F64", VALUE " + 1.5", NULL},
    {"F64", "HasAdd val", VALUE " + 1.5", NULL},
    {"(F64 | None)", "HasAdd val", VALUE " + 1.5",
      "function body isn't the result type"},
    {"F64", "HasAdd val", VALUE " + " VALUE,
      "argument not assignable to parameter"},
    {"F64", "HasAdd val", "1.5 + " VALUE,
      "argument not assignable to parameter"}
  };

#undef VALUE

  for(const auto& row : rows)
  {
    SCOPED_TRACE(std::string(row.add_result) + ": " + row.value);
    std::string src = std::string("interface HasAdd\n"
      "  fun add(y: F64): ") + row.add_result + "\n"
      "class C\n"
      "  fun add(y: F64): F64 => y\n"
      "primitive P\n"
      "  fun f(d: Bool): " + row.result + " =>\n"
      "    " + row.value + "\n";
    TearDown();
    SetUp();

    if(row.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), row.error);
    }
  }

  const char* src =
    "interface val HasAdd\n"
    "  fun add(y: F64): F64\n"
    "primitive P\n"
    "  fun f[A: HasAdd](a: A): F64 =>\n"
    "    (recover val iftype A <: F64 then 2.5 else a end end) + 1.5\n";
  TearDown();
  SetUp();
  TEST_COMPILE(src);

  src =
    "interface val HasAdd\n"
    "  fun add(y: F64): F64\n"
    "primitive P\n"
    "  fun f[A: HasAdd](a: A): A =>\n"
    "    (recover val iftype A <: F64 then 2.5 else a end end) + 1.5\n";
  TearDown();
  SetUp();
  TEST_ERRORS_1(src, "function body isn't the result type");
}


// The signature and body of a method for sibling_program. `error` is NULL if
// the program is valid.
struct sibling_row_t
{
  const char* signature;
  const char* body;
  const char* error;
};


// A program with that method and the types that the tests of `iftype` branches
// use.
static std::string sibling_program(const char* signature,
  const std::string& body)
{
  return std::string("interface val IM\n"
    "type Pair is (IM, IM)\n"
    "type AnyOrU16 is (Any val | U16)\n"
    "type Rec is (Any val | Array[Rec])\n"
    "type RecPair is (U16 | (String, Array[RecPair]))\n"
    "type RecView is (Any val | Array[box->RecView])\n"
    "type RecViewPair is (Any val | Array[(ref->RecViewPair, U16)])\n"
    "type RecOf[V: D #read] is (Any val | Array[V->RecOf[V]])\n"
    "interface val Tiny\n"
    "  fun tiny(): U8\n"
    "primitive Ti is Tiny\n"
    "  fun tiny(): U8 => 0\n"
    "class val OnlyIM[T: Tiny] is IM\n"
    "class val Only[T: Tiny]\n"
    "  new val create() => None\n"
    "type PA[T: Tiny] is (Only[T], U16)\n"
    "class D\n"
    "  var x: Any val = None\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun par(x: (U8 | U16)) => None\n"
    "  fun any[X: Any val](x: X) => None\n"
    "  fun both(x: Any val) => None\n"
    "  fun mk[T: Tiny](): Only[T] => Only[T]\n"
    "  fun pa[T: Tiny](): PA[T] => (Only[T], U16(3))\n"
    "  fun mt[T: Tiny](): (Only[T], U8) => (Only[T], U8(3))\n"
    "  fun f") + signature + " =>\n    " + body + "\n";
}


#define NO_VALID_TYPES "could not infer literal type, no valid types found"
#define MULTIPLE_TYPES "Multiple possible types for literal"
#define AMBIGUOUS_UNION "could not infer literal type, ambiguous union"
#define RANGE_ERROR(type) "Literal value is out of range for type (" type ")"
#define ANY_VAL "[A: Any val](c: Bool): Any val"
#define ANY_BOX "[A: Any val](c: Bool, b: U8 box): Any box"
#define NO_RESULT "[A: Any val](c: Bool)"


// A literal in one branch of an iftype takes its type from all other branches,
// in each order and wherever the value goes.
TEST_F(LiteralTest, IftypeLiteralSeesAllOtherBranches)
{
  // Four orders of a U8, a literal and a U16 in the branches.
  const char* const orders[] =
  {
    "iftype A <: U8 then U8(0) elseif A <: U16 then 1 else U16(0) end",
    "iftype A <: U8 then U16(0) elseif A <: U16 then 1 else U8(0) end",
    "iftype A <: U8 then 1 elseif A <: U16 then U8(0) else U16(0) end",
    "iftype A <: U8 then U8(0) elseif A <: U16 then U16(0) else 1 end"
  };

  struct
  {
    const char* signature;
    const char* body;
  } const positions[] =
  {
    {ANY_VAL, "#"},
    {ANY_VAL, "if c then return # end\n    None"},
    {ANY_VAL, "recover val # end"},
    {ANY_VAL, "if c then # else U8(0) end"},
    {ANY_VAL, "match c | true => # else U8(0) end"},
    {ANY_VAL, "match # | let x: Any val => x end"},
    {ANY_VAL, "while c do # else U8(0) end"},
    {ANY_VAL, "(\"s\", #)"},
    {"[A: Any val](n: Any val): Bool", "n is #"},
    {"[A: Any val](): Array[(U8 | U16)]", "[#]"},
    {NO_RESULT, "let a = #"},
    {NO_RESULT, "let a: (U8 | U16) = #"},
    {NO_RESULT, "_ = #"},
    {NO_RESULT, "#\n    None"},
    {NO_RESULT, "par(#)"},
    {NO_RESULT, "let a = [as Any val: #]"},
    {NO_RESULT, "let d = D\n    d.x = #"},
    {NO_RESULT, "let l = {()(x = #) => None}"}
  };

  for(const auto& position : positions)
  {
    for(const char* order : orders)
    {
      std::string body = replace_all(position.body, "#", order);
      check_row(sibling_program(position.signature, body), MULTIPLE_TYPES);
    }
  }
}


TEST_F(LiteralTest, IftypeLiteralWithOtherBranches)
{
  const sibling_row_t rows[] =
  {
    // Issue #9198: nothing but the branches decides, so a type parameter and
    // the type that it stands for are two types.
    {"[A: Any val, N: U8](n: N)",
      "let q = iftype A <: U8 then (1, U8(1)) elseif A <: U16 then (n, U8(2)) "
      "else (U8(5), U8(6)) end", AMBIGUOUS_UNION},
    {"[A: Any val, N: U8](n: N)",
      "both(iftype A <: U8 then (1, U8(1)) elseif A <: U16 then (n, U8(2)) "
      "else (U8(5), U8(6)) end)", NO_VALID_TYPES},
    {"[A: Any val, N: U8](n: N)",
      "let q = iftype A <: U8 then 1 elseif A <: U16 then n else U8(5) end",
      AMBIGUOUS_UNION},

    // One type in all branches.
    {ANY_VAL, "iftype A <: U8 then U8(0) elseif A <: U16 then 1 else U8(2) end",
      NULL},
    {ANY_VAL, "iftype A <: U8 then 1 elseif A <: U16 then \"a\" else U8(2) end",
      NULL},
    {ANY_VAL, "iftype A <: U8 then 300 else iftype A <: U16 then 400 "
      "else U16(0) end end", NULL},
    {ANY_VAL, "iftype A <: U8 then U8(0) else iftype A <: U16 then 300 "
      "else U16(0) end end", NULL},

    // The type of `t` is written outside of both iftypes.
    {"[T: Any val, S: Any val](t: T)", "let q = iftype T <: U8 then "
      "iftype S <: U16 then t else \"x\" end elseif T <: String then 300 "
      "else \"y\" end", RANGE_ERROR("U8")},

    // An array literal doesn't choose its type by an iftype without a type.
    {"[A: Any val, N: U8](n: N): (Array[String] | Array[U8])",
      "[iftype A <: U8 then n elseif A <: U16 then 1 else U8(2) end]",
      AMBIGUOUS_UNION},
    {"[A: Any val, N: U8](n: N): Array[U8]",
      "[iftype A <: U8 then n elseif A <: U16 then 1 else U8(2) end]", NULL},

    // The other operand gives no type either.
    {"[A: Any val](): Bool", "None is iftype A <: U8 then U8(0) "
      "elseif A <: U16 then 1 else U16(0) end", NO_VALID_TYPES},

    // A declared type decides if it allows only one.
    {NO_RESULT, "let a: (U8 | String) = iftype A <: U8 then U8(0) "
      "elseif A <: U16 then 1 else \"s\" end", NULL},

    // The expected type gives the first literal its type, and the other branch
    // the second one.
    {"[A: Any val](): ((U16 | String), Any val)",
      "recover val iftype A <: U8 then (2, 1) else (\"s\", U8(0)) end end",
      NULL},
    {"[A: Any val](a: ((U16 | String), Any val)): Bool",
      "a is iftype A <: U8 then (2, 1) else (\"s\", U8(0)) end", NULL},
    {"[A: Any val](c: Bool): ((U16 | String), Any val)",
      "if c then iftype A <: U8 then (2, 1) else (\"s\", U8(0)) end "
      "else (\"x\", \"x\") end", NULL},

    // Each place in a tuple has its own types. A tuple with a literal in it
    // gives the other branches nothing.
    {NO_RESULT, "let q = iftype A <: U8 then (1, 2) "
      "elseif A <: U16 then (U16(0), 3) else (U8(0), U8(0)) end", NULL},
    {NO_RESULT, "let q = iftype A <: U8 then (1, 2) "
      "elseif A <: U16 then (U8(0), U8(0)) else (U16(0), 3) end", NULL},

    // Issue #9199: a target without a declared type.
    {NO_RESULT, "(let x, let y) = iftype A <: U8 then (U8(0), U8(0)) "
      "elseif A <: U16 then (1, 2) else (U16(0), U16(0)) end", MULTIPLE_TYPES},
    {NO_RESULT, "let x = iftype A <: U8 then (U8(0), U8(0)) "
      "elseif A <: U16 then (1, 2) else (U16(0), U16(0)) end", MULTIPLE_TYPES},
    {NO_RESULT, "(let x, let y) = iftype A <: U8 then (1, 2) "
      "else (U8(0), U16(0)) end", NULL},
    {NO_RESULT, "(let x: U8, let y) = iftype A <: U8 then (1, 2) "
      "else (U8(0), U16(0)) end", NULL},
    {NO_RESULT, "(_, _) = iftype A <: U8 then (U8(0), U8(0)) "
      "elseif A <: U16 then (1, 2) else (U16(0), U16(0)) end", MULTIPLE_TYPES},
    {NO_RESULT, "((let x, let y), let z) = iftype A <: U8 then "
      "((U8(0), U8(0)), U8(0)) elseif A <: U16 then ((1, 2), 3) "
      "else ((U16(0), U16(0)), U16(0)) end", MULTIPLE_TYPES},
    {NO_RESULT, "(let q, let r) = iftype A <: U8 then (2, U8(0)) "
      "elseif A <: U16 then (U8(3), \"s\") else (2, 1) end", NO_VALID_TYPES},

    // An inner iftype gives all of its literals a type or none.
    {NO_RESULT, "let q = iftype A <: U8 then iftype A <: String then "
      "(\"s\", U8(1)) elseif A <: U16 then (U8(0), 2) else (3, 4) end "
      "else \"x\" end", NO_VALID_TYPES},
    {NO_RESULT, "let q = iftype A <: U8 then iftype A <: String then "
      "(\"s\", U8(1)) elseif A <: U16 then (3, 4) else (U8(0), 2) end "
      "else \"x\" end", NO_VALID_TYPES},
    {NO_RESULT, "let q = iftype A <: U8 then iftype A <: String then "
      "(\"s\", U8(1)) elseif A <: U16 then (U8(0), 2) else (3, 4) end "
      "else (U16(7), U8(8)) end", NULL},

    // An inner iftype that may have no value gives the others no type.
    {NO_RESULT, "iftype A <: U8 then 1 elseif A <: U32 then U8(3) "
      "else iftype A <: U16 then U16(3) else (let x: U8 = U8(2)) end end\n"
      "    None", NULL},
    {NO_RESULT, "iftype A <: U8 then 1 else iftype A <: U16 then U16(3) "
      "else (let x: U8 = U8(2)) end end\n    None",
      "Cannot infer type of unused literal"}
  };

  for(const sibling_row_t& row : rows)
    check_row(sibling_program(row.signature, row.body), row.error);
}


// Only a number type gives a literal in another branch a type, whatever its
// capability is.
TEST_F(LiteralTest, IftypeLiteralNextToABranchThatIsNotANumber)
{
  const sibling_row_t rows[] =
  {
    {"[A: Any val](x: Any val): Any val",
      "iftype A <: U8 then 1 elseif A <: U16 then U16(0) else x end", NULL},
    {"[A: Any val](x: Any val): Any val",
      "iftype A <: U8 then x elseif A <: U16 then 1 else U16(0) end", NULL},
    {"[A: Any val](x: IM): (U8 | U16 | IM)",
      "iftype A <: U8 then 1 elseif A <: U16 then U16(0) else x end", NULL},
    {"[A: Any val](x: Any val)",
      "any(iftype A <: U8 then 1 elseif A <: U16 then x else U16(0) end)",
      NULL},
    {"[A: Any val](x: (Real[U8] val | U16)): Any val",
      "iftype A <: U8 then 1 elseif A <: U16 then x else x end", NULL},
    {"[A: Any val](x: Real[U8] val): Any val",
      "iftype A <: U8 then 1 elseif A <: U16 then x else x end",
      MULTIPLE_TYPES},
    {"[A: Any val](x: Pair): Any val",
      "iftype A <: U8 then (1, 2) elseif A <: U16 then x "
      "else (U8(1), U16(2)) end", NULL},
    {"[A: Any val](x: ((IM, String) | (U16, U8))): Any val",
      "iftype A <: U8 then (1, 2) elseif A <: U16 then x else x end", NULL},
    {"[A: Any val](x: (U8, Any val))",
      "let q = iftype A <: U8 then (1, 2) elseif A <: U16 then x "
      "else (\"s\", U8(1)) end", NULL},
    {ANY_BOX, "iftype A <: U8 then b elseif A <: U16 then 1 else U16(0) end",
      MULTIPLE_TYPES},
    {ANY_BOX, "iftype A <: U8 then U16(0) elseif A <: U16 then 1 else b end",
      MULTIPLE_TYPES},

    // A trait gives no type, so that comes from further out.
    {"[A: Any val](x: Real[U8] val): Any val", "iftype A <: U8 then U16(0) "
      "else iftype A <: U32 then x else 70000 end end", RANGE_ERROR("U16")},
    {"[A: Any val](x: Real[U8] val, n: U16): Bool",
      "n is iftype A <: U8 then x else 70000 end", RANGE_ERROR("U16")},

    // An alias counts like the type that it stands for.
    {"[A: Any val](x: AnyOrU16)", "let q = iftype A <: U8 then x "
      "elseif A <: U16 then 1 else U16(0) end", NULL},

    // An array of them gives nothing either.
    {"[A: Any val](x: Array[Any val])",
      "let q = iftype A <: U16 then x elseif A <: U8 then [70000] "
      "else [U16(2)] end", RANGE_ERROR("U16")},
    {"[A: Any val](x: Array[Any val])",
      "let q = iftype A <: U16 then [U16(2)] elseif A <: U8 then [70000] "
      "else x end", RANGE_ERROR("U16")},
    {"[A: Any val](x: Array[(Any val, U8)])",
      "let q = iftype A <: U16 then x elseif A <: U8 then [(1, 300)] "
      "else [(U16(2), U8(3))] end", RANGE_ERROR("U8")},

    // One member without a type outside, so the union has none.
    {"[T: Any val](): (U8 | U16 | IM)", "iftype T <: String then 1 "
      "elseif T <: Tiny then let y: (Only[T] | U16) = U16(3); y "
      "else None end", MULTIPLE_TYPES},

    // Each value of an if counts on its own.
    {"[T: Any val](c: Bool): (U8 | U16 | IM)", "iftype T <: String then 1 "
      "elseif T <: Tiny then if c then Only[T] else U16(3) end "
      "else None end", NULL},

    // The same if it's seen through a viewpoint.
    {"[A: Any val, V: D #read](x: V->Array[Any val])",
      "let q = iftype A <: U16 then x elseif A <: U8 then [70000] "
      "else [U16(2)] end", RANGE_ERROR("U16")},
    {"[A: Any val, V: D #read](x: V->Array[Any val])",
      "let q = iftype A <: U16 then [70000] elseif A <: U8 then x "
      "else [U16(2)] end", RANGE_ERROR("U16")},
    {"[A: Any val, V: D #read](x: V->(Array[Any val] | Array[U16]))",
      "let q = iftype A <: U16 then x elseif A <: U8 then [70000] "
      "else x end", RANGE_ERROR("U16")},

    // Issue #9200: `Only[T]` has no type outside of its branch.
    {"[T: (U8 | U16 | Ti | String)](): (U8 | U16 | IM)",
      "iftype T <: String then 1 elseif T <: Tiny then Only[T] "
      "else U16(0) end", NULL},
    {"[T: (U8 | U16 | Ti | String)](): ((U8 | U16 | IM), (U8 | U16))",
      "iftype T <: String then (1, 2) elseif T <: Tiny then "
      "(Only[T], U16(0)) else (U16(0), U16(1)) end", NULL},

    // Only the second element of that branch has a type outside.
    {"[T: (U8 | U16 | Ti | String)](): ((U8 | U16 | IM), "
      "(U8 | U16 | String))", "iftype T <: String then (1, 70000) "
      "elseif T <: Tiny then (Only[T], U16(0)) else (U16(0), \"s\") end",
      RANGE_ERROR("U16")},
    {"[T: (U8 | U16 | Ti | String)](): ((U8 | U16 | IM), "
      "(U8 | U16 | String))", "iftype T <: String then (1, 70000) "
      "elseif T <: Tiny then pa[T]() else (U16(0), \"s\") end",
      RANGE_ERROR("U16")},

    {"[T: Any val](): (U16 | IM)",
      "iftype T <: String then 1 elseif T <: Tiny then mk[T]() "
      "else U16(0) end", NULL},
    {"[T: Any val](): (U8 | U16 | IM)",
      "iftype T <: String then 70000 else recover val iftype T <: Tiny then "
      "OnlyIM[T] else U16(0) end end end", RANGE_ERROR("U16")},
    {"[T: Any val](): (U8 | U16 | IM)",
      "iftype T <: String then recover val (None; recover val "
      "iftype T <: Tiny then OnlyIM[T] else U16(0) end end) end "
      "else 70000 end",
      RANGE_ERROR("U16")},
    {"[T: Any val](): ((U16 | IM), U8)",
      "iftype T <: String then (1, 2) elseif T <: Tiny then mt[T]() "
      "else (U16(0), U8(0)) end", NULL}
  };

  for(const sibling_row_t& row : rows)
    check_row(sibling_program(row.signature, row.body), row.error);
}


// The alias of `x` names itself in an Array. The `Any val` in it gives a
// literal no type at any depth, so the literal gets the U16 of the last branch.
TEST_F(LiteralTest, IftypeLiteralNextToARecursiveAlias)
{
  const sibling_row_t rows[] =
  {
    {"[A: Any val](x: Rec)", "let q = iftype A <: U16 then x "
      "elseif A <: U8 then 70000 else U16(2) end", RANGE_ERROR("U16")},
    {"[A: Any val](x: Rec)", "let q = iftype A <: U16 then x "
      "elseif A <: U8 then [70000] else [U16(2)] end", RANGE_ERROR("U16")},
    {"[A: Any val](x: Rec)", "let q = iftype A <: U16 then x "
      "elseif A <: U8 then [[70000]] else [[U16(2)]] end",
      RANGE_ERROR("U16")},
    {"[A: Any val](x: Array[Rec])", "let q = iftype A <: U16 then x "
      "elseif A <: U8 then [70000] else [U16(2)] end", RANGE_ERROR("U16")},
    {"[A: Any val, V: D #read](x: V->Array[Rec])",
      "let q = iftype A <: U16 then x elseif A <: U8 then [70000] "
      "else [U16(2)] end", RANGE_ERROR("U16")},

    // The alias names itself through a viewpoint.
    {"[A: Any val](x: RecView)", "let q = iftype A <: U16 then x "
      "elseif A <: U8 then 70000 else U16(2) end", RANGE_ERROR("U16")},
    {"[A: Any val](x: RecView)", "let q = iftype A <: U16 then x "
      "elseif A <: U8 then [70000] else [U16(2)] end", RANGE_ERROR("U16")},
    {"[A: Any val](x: RecViewPair)", "let q = iftype A <: U16 then x "
      "elseif A <: U8 then 70000 else U16(2) end", RANGE_ERROR("U16")},
    {"[A: Any val, V: D #read](x: RecOf[V])", "let q = iftype A <: U16 then x "
      "elseif A <: U8 then [70000] else [U16(2)] end", RANGE_ERROR("U16")},

    // The alias has the type for the literal.
    {"[A: Any val](x: RecPair)",
      "let q = iftype A <: U16 then x else 70000 end", RANGE_ERROR("U16")},
    {"[A: Any val](x: RecPair)",
      "let q = iftype A <: U16 then x else (\"s\", [70000]) end",
      RANGE_ERROR("U16")},
    {"[A: Any val](x: RecPair)",
      "let q = iftype A <: U16 then x else (\"s\", [1]) end", NULL}
  };

  for(const sibling_row_t& row : rows)
    check_row(sibling_program(row.signature, row.body), row.error);
}


// The error of a literal that is out of range names its type.
TEST_F(LiteralTest, IftypeLiteralTypeFromAnotherBranchOrOperand)
{
  const sibling_row_t rows[] =
  {
    // A tuple with a literal in it gives the literals in other branches of its
    // iftype no type, so this one is a U32 in both orders.
    {ANY_VAL, "if c then iftype A <: U8 then (5000000000, U8(0)) "
      "elseif A <: U16 then (U16(9), 2) else (\"s\", U8(7)) end "
      "else (U32(5), U8(6)) end", RANGE_ERROR("U32")},
    {ANY_VAL, "if c then iftype A <: U8 then (5000000000, U8(0)) "
      "elseif A <: U16 then (\"s\", U8(7)) else (U16(9), 2) end "
      "else (U32(5), U8(6)) end", RANGE_ERROR("U32")},
    {ANY_VAL, "if c then iftype A <: U8 then (70000, U8(0)) "
      "elseif A <: U16 then (U16(9), 2) else (\"s\", U8(7)) end "
      "else (U32(5), U8(6)) end", NULL},
    {NO_RESULT, "let q = iftype A <: U8 then (1, U8(0)) "
      "elseif A <: U16 then (U16(9), 2) else (\"s\", U8(7)) end",
      NO_VALID_TYPES},

    // The same in another control expression, but not in its condition.
    {"[A: Any val](n: U8, c: Bool): Bool", "n is if c then "
      "iftype A <: U8 then U8(0) elseif A <: U16 then 300 else U16(0) end "
      "else return false end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8, c: Bool): Bool", "n is match c | true => "
      "iftype A <: U8 then U8(0) elseif A <: U16 then 300 else U16(0) end "
      "else \"s\" end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8, c: Bool): Bool", "n is try if c then error end; "
      "iftype A <: U8 then U8(0) elseif A <: U16 then 300 else U16(0) end "
      "else \"s\" end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8, c: Bool): Bool", "n is while c do "
      "break iftype A <: U8 then U8(0) elseif A <: U16 then 300 "
      "else U16(0) end else \"s\" end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8, c: Bool): Bool", "n is repeat "
      "iftype A <: U8 then U8(0) elseif A <: U16 then 300 else U16(0) end "
      "until c end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8, x: Any val): Bool", "n is if x is "
      "iftype A <: U8 then U8(0) elseif A <: U16 then 1 else U16(0) end "
      "then U8(1) else U8(2) end", MULTIPLE_TYPES},
    {"[A: Any val](n: U8): Bool", "n is if "
      "(iftype A <: U8 then U8(0) elseif A <: U16 then 1 else U16(0) end; "
      "true) then U8(1) else U8(2) end", MULTIPLE_TYPES},

    // A literal as the other operand decides nothing.
    {"[A: Any val](): Bool", "(iftype A <: U8 then U8(0) elseif A <: U16 "
      "then 1 else U16(0) end) is 1", MULTIPLE_TYPES},

    // The other operand decides if the branches don't. That goes for an iftype
    // in a tuple, in a branch of another iftype and in a pattern as well.
    {"[A: Any val](n: (U8, U8)): Bool", "n is (iftype A <: U8 then U8(0) "
      "elseif A <: U16 then 300 else U16(0) end, U8(1))", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8): Bool", "n is iftype A <: String then U8(5) else "
      "(iftype A <: U8 then U8(0) elseif A <: U16 then 300 "
      "else U16(0) end) end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8): Bool", "n is iftype A <: String then "
      "iftype A <: U8 then U8(0) elseif A <: U16 then 300 else U16(0) end "
      "else U8(5) end", RANGE_ERROR("U8")},
    {"[A: Any val, N: U8](n: U8, m: N): Bool",
      "match n | (iftype A <: U8 then U8(0) elseif A <: U16 then 300 "
      "else m end) => true else false end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8): Bool", "n is iftype A <: U8 then U8(0) "
      "elseif A <: U16 then 300 else U16(0) end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8): Bool", "n is iftype A <: U8 then 1 "
      "elseif A <: U16 then U8(0) else U16(0) end", NULL},
    {"[A: Any val](n: U8): Bool", "iftype A <: U8 then U8(0) "
      "elseif A <: U16 then 300 else U16(0) end isnt n", RANGE_ERROR("U8")},
    {"[A: Any val](n: F64): Bool", "n is iftype A <: U8 then U8(0) "
      "elseif A <: U16 then 1.5 else U16(0) end", NULL},
    {"[A: Any val](n: (U8, U8)): Bool", "n is iftype A <: U8 then "
      "(U8(0), U8(0)) elseif A <: U16 then (300, U8(1)) "
      "else (U16(0), U8(1)) end", RANGE_ERROR("U8")},
    {"[A: Any val](n: U8): Bool", "n is recover val iftype A <: U8 then U8(0) "
      "elseif A <: U16 then 300 else U16(0) end end", RANGE_ERROR("U8")},

    // The branches agree, so the other operand doesn't matter.
    {"[A: Any val](n: U8): Bool", "n is iftype A <: U8 then U16(0) "
      "elseif A <: U16 then 70000 else U16(0) end", RANGE_ERROR("U16")}
  };

  for(const sibling_row_t& row : rows)
    check_row(sibling_program(row.signature, row.body), row.error);
}


TEST_F(LiteralTest, IftypeLiteralsInsideAnotherControlExpression)
{
  // One literal could get a type from the other branches and the other two
  // can't. The order of the branches makes no difference.
  const char* const chains[] =
  {
    "iftype A <: String then (n, 11) elseif A <: U16 then (12, 13) "
      "else (\"s\", n) end",
    "iftype A <: String then (12, 13) elseif A <: U16 then (n, 11) "
      "else (\"s\", n) end"
  };

  const char* const uses[][2] =
  {
    {"", ""},
    {"if c then ", " else (\"s\", \"s\") end"},
    {"let q = if c then ", " else (\"s\", \"s\") end"},
    {"match c | true => ", " else (\"s\", \"s\") end"},
    {"while c do ", " else (\"s\", \"s\") end"}
  };

  for(const char* chain : chains)
  {
    for(const auto& use : uses)
    {
      std::string body = std::string(use[0]) + chain + use[1];
      check_row(sibling_program("[A: Any val](c: Bool, n: U8): Any val",
        body.c_str()), NO_VALID_TYPES);
    }
  }
}


// The error is the one from the check against the types of the other branches.
TEST_F(LiteralTest, UnusedLiteralNextToAnotherBranch)
{
  const char* const bodies[] =
  {
    "if c then 1 else \"s\" end\n    None",
    "if c then 1 + 2 else \"s\" end\n    None",
    "while c do 1 else \"s\" end\n    None",
    "iftype A <: U8 then 1 else \"s\" end\n    None",
    "match (if c then 1 else \"s\" end) | let x: Any val => None end",
    "try None then if c then 1 else \"s\" end end",
    "let q = if c then 1 else \"s\" end",
    "@take(if c then 1 else \"s\" end)",
    "(if c then 1 else \"s\" end) is 1",
    "1 isnt (if c then 1 else \"s\" end)",
    "digestof (if c then 1 else \"s\" end)",
    "try (if c then 1 else \"s\" end) as String end"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    std::string src = "use @take[None](...)\n" + sibling_program(NO_RESULT,
      body);
    TEST_ERRORS_1(src.c_str(), NO_VALID_TYPES);
    TearDown();
    SetUp();
  }
}


// A literal gets a number type from any other branch, wherever that is. A type
// that a number fits, but that isn't a number type, gives it none. In each
// control expression, $1, $2 and $3 are the values.
TEST_F(LiteralTest, TypeFromEachOfTheOtherBranches)
{
  // `one_level` is whether no value is in a control expression of its own. If
  // one is, the literal tries the types from that one first.
  const struct
  {
    bool one_level;
    const char* code;
  } controls[] =
  {
    {true, "if c then $1 elseif d then $2 else $3 end"},
    {true, "ifdef debug then $1 elseif linux then $2 else $3 end"},
    {true, "match n | 0 => $1 | 1 => $2 else $3 end"},
    {true, "while c do if d then break $1 end; $2 else $3 end"},
    {true, "repeat if c then break $1 elseif d then break $2 end; $3 "
      "until c end"},
    {true, "iftype T <: U8 then $1 elseif T <: U16 then $2 else $3 end"},
    {false, "if c then $1 else if d then $2 else $3 end end"},
    {false, "if c then if d then $1 else $2 end else $3 end"},
    {false, "if c then $1 else (d; recover if d then $2 else $3 end end) end"},
    {false, "try if c then error end; if d then $1 else $2 end else $3 end"},
    {false, "while c do $1 else if d then $2 else $3 end end"},
    {false, "if c then $1 else iftype T <: U8 then $2 else $3 end end"},
    {false, "if c then $1 else with x = D do if d then $2 else $3 end end end"},
    {false, "iftype T <: U8 then $1 else if c then $2 else $3 end end"}
  };

  const struct
  {
    const char* literal;
    const char* other;
    const char* number;
    const char* error;
  } rows[] =
  {
    {"300", "a", "u", RANGE_ERROR("U8")},
    {"300", "r", "u", RANGE_ERROR("U8")},
    {"300", "s", "w", NULL},
    {"300", "i", "w", NULL},
    {"300", "a", "(None; w)", NULL},
    {"300", "a", "n16", NULL},
    {"300", "r", "a", MULTIPLE_TYPES},
    {"(300, a)", "(a, a)", "(w, a)", NULL},
    {"(300, a)", "(a, a)", "(u, a)", RANGE_ERROR("U8")},
    {"1", "u", "w", MULTIPLE_TYPES}
  };

  const int orders[][3] = {{0, 1, 2}, {1, 0, 2}, {2, 1, 0}};

  for(const auto& control : controls)
  {
    for(const auto& row : rows)
    {
      if(!control.one_level && (row.literal[0] == '1'))
        continue;

      for(const auto& order : orders)
      {
        const char* values[] = {row.literal, row.other, row.number};
        std::string body = control.code;

        for(int i = 0; i < 3; i++)
        {
          std::string name = "$" + std::to_string(i + 1);
          body.replace(body.find(name), 2, values[order[i]]);
        }

        std::string src =
          "interface val IM\n"
          "interface val Adder\n"
          "  fun add(y: U8): Any val\n"
          "type Alias is (None | U16)\n"
          "class D\n"
          "  new create() => None\n"
          "  fun ref dispose() => None\n"
          "primitive P\n"
          "  fun f[T: Any val](c: Bool, d: Bool, n: U8, a: Any val, u: U8,\n"
          "    w: U16, r: Real[U8] val, s: Adder, i: IM, n16: Alias)\n"
          "    : Any val\n"
          "  =>\n"
          "    " + body + "\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(row.error == NULL)
        {
          DO(test_compile(src.c_str(), "expr"));
        } else {
          TEST_ERRORS_1(src.c_str(), row.error);
        }
      }
    }
  }
}


// The values that count for a literal, and the ones that don't.
TEST_F(LiteralTest, TypeFromOtherBranchesThatCount)
{
  const struct
  {
    const char* body;
    const char* error;
  } rows[] =
  {
    // r gives the literal no type, so it's a U16 and not a U8.
    {"if c then w else if d then 300 else r end end", NULL},

    // An elseif gets no type from the branches after it alone.
    {"if c then w elseif d then 2 else u end", MULTIPLE_TYPES},
    {"if c then u elseif d then 1.5 else F32(2) end", MULTIPLE_TYPES},
    {"if c then (w, None) elseif d then (1, None) else (u, None) end",
      MULTIPLE_TYPES},
    {"ifdef windows then w elseif linux then 2 else u end", MULTIPLE_TYPES},
    {"let y: (U8 | U16) = if c then w elseif d then 2 else u end",
      MULTIPLE_TYPES},

    // A branch that jumps away has no value.
    {"if c then w elseif d then return None else 300 end", NULL},

    // This break gives its value to the outer loop.
    {"while c do while d do None else break w end; 300 else 300 end", NULL},
    // And this one to the inner loop.
    {"while c do (while d do break u else u end; 300) else w end", NULL},

    // The `a` gives the float no type.
    {"if c then F32(1) else if d then 1.5 else a end end", NULL},
    // A float doesn't get the U8 from the inner branch. For the outer if, the
    // U8 counts too. A recover makes no difference.
    {"if c then F32(1) else if d then 1.5 else u end end", MULTIPLE_TYPES},
    {"if c then F32(1) else recover val if d then 1.5 else u end end end",
      MULTIPLE_TYPES},

    // Nothing uses the value of this if.
    {"if c then 1 elseif d then w end\n    None", NULL},

    // Each element of a tuple counts on its own.
    {"if c then (300, 300) elseif d then (w, a) else (a, w) end", NULL},
    {"if c then (1, 300) elseif d then (w, a) else (a, u) end",
      RANGE_ERROR("U8")},
    // But not if the tuple has a literal too.
    {"if c then (1, 2) elseif d then (w, 3) else (a, a) end",
      "could not infer literal type, no valid types found"},

    {"if c then [300] elseif d then x else [w] end", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src =
      "primitive P\n"
      "  fun f(c: Bool, d: Bool, a: Any val, u: U8, w: U16,\n"
      "    r: Real[U8] val, x: Array[Any val]): Any =>\n"
      "    " + std::string(row.body) + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      TEST_ERRORS_1(src.c_str(), row.error);
    }
  }
}


// ponyc can't tell whether a number is an Exp[None], because that leads to an
// endless series of other types. If that makes a difference for the type of a
// literal, it's an error.
TEST_F(LiteralTest, NumberTypesThatCannotBeDecided)
{
#define UNDECIDED(type) "could not infer literal type, because ponyc can't " \
  "tell which number types are subtypes of " type
#define NO_TYPEARGS \
  "could not infer the type arguments of 't' from this call's arguments"

  const struct
  {
    const char* method;
    const char* error;
  } rows[] =
  {
    {"fun f(): (Exp[None] | U16) => 1",
      UNDECIDED("(Exp[None val] val | U16 val")},
    {"fun f(): (Exp[None] | F32) => 1.5",
      UNDECIDED("(Exp[None val] val | F32 val")},
    {"fun f(): Exp[None] => 1", UNDECIDED("Exp[None val] val")},
    {"fun f(): ((Exp[None] | U16), U8) => (1, 2)",
      UNDECIDED("((Exp[None val] val | U16 val")},
    {"fun f(): Array[(Exp[None] | U16)] => [1]",
      UNDECIDED("(Exp[None val] val | U16 val")},
    {"fun f(): ((Exp[None] & Any val) | U16) => 1",
      UNDECIDED("((Exp[None val] val & Any val)")},

    {"fun f(): Al => 1", UNDECIDED("Al")},
    {"fun f(): (Many[None] | U16) => 1",
      UNDECIDED("(Many[None val] val | U16 val")},

    // A type parameter next to such a type, and one with it in its constraint.
    {"fun f[A: U16](): (Exp[None] | A) => 1",
      UNDECIDED("(Exp[None val] val | A val")},
    {"fun f[A: U8](): (Exp[None] | A) => 1",
      UNDECIDED("(Exp[None val] val | A val")},
    {"fun f[A: (Real[A] val & Number & Exp[None])](a: A): A => 1",
      UNDECIDED("A val")},
    {"fun f[A: (Real[A] val & Number & Exp[None])](): box->A => 1",
      UNDECIDED("box->A val")},
    {"fun f[A: Exp[None]](x: A): Any val =>\n"
      "    iftype A <: Number then let y: A = 1; y else x end",
      UNDECIDED("A val")},

    // One number type that fits is enough for an integer literal. A float
    // literal needs a type that can't be an integer, also in another branch.
    {"fun f[A: (Real[A] val & Number & (Exp[None] | U16))](): A => 1", NULL},
    {"fun f[A: (Real[A] val & Number & Part[None])](): A => 1", NULL},
    {"fun f[A: (Real[A] val & Number & (Exp[None] | F32))](): A => 1", NULL},
    {"fun f[A: (Real[A] val & Number & (Exp[None] | F32))](): A => 1.5",
      UNDECIDED("A val")},
    {"fun f[A: (Real[A] val & Number & (Exp[None] | F32)), B: Any val]\n"
      "    (a: A, b: Bool): Any val =>\n"
      "    iftype B <: U8 then if b then a else 1.5 end else F64(0) end",
      UNDECIDED("(A val ^)")},
    {"fun f[A: (Real[A] val & Number & (Exp[None] | F32)), B: Any val]\n"
      "    (a: A): Any val => iftype B <: U8 then a else 1.5 end",
      UNDECIDED("(A val ^)")},

    // If ponyc can't decide on the declared type, the types of the other
    // branches aren't tried.
    {"fun f[A: Any val](): (Exp[None] | String) =>\n"
      "    iftype A <: U8 then 1 else U16(0) end",
      UNDECIDED("(Exp[None val] val | String val")},

    // Or the types of an outer iftype, if it can't decide on an inner one.
    {"fun f[A: (Real[A] val & Number & Exp[None]), B: Any val, C: Any val]\n"
      "    (a: A): Any val => iftype B <: U8 then\n"
      "      iftype C <: U8 then 70000 else a end\n"
      "    else U16(0) end", UNDECIDED("(A val ^)")},
    {"fun f[A: (Real[A] val & Number & Exp[None]), B: Any val, C: Any val]\n"
      "    (a: A): Any val => iftype B <: U8 then\n"
      "      iftype C <: U8 then (1, 70000) else (U8(1), a) end\n"
      "    else (U8(1), U16(0)) end", UNDECIDED("((U8 val^, A val ^))")},

    // The other values of an if or a match come before the expected type. Only
    // a U8 is an Adder.
    {"fun f[A: (Real[A] val & Number & Exp[None])](a: A, b: Bool): Adder =>\n"
      "    if b then a else 1 end", UNDECIDED("(A val ^)")},
    {"fun f[A: (Real[A] val & Number & Exp[None])](a: A, b: Bool): Adder =>\n"
      "    match b | true => a else 1 end", UNDECIDED("(A val ^)")},
    {"fun f[A: (Real[A] val & Number & Exp[None])](a: A, b: Bool): Any val =>"
      "\n    if b then a else 1 end", UNDECIDED("(A val ^)")},

    // A peer operand doesn't decide either.
    {"fun f[A: (Real[A] val & Number & Exp[None]), B: Any val](a: A): Bool =>"
      "\n    (iftype B <: U8 then 70000 else a end) is U32(1)",
      UNDECIDED("(A val)")},

    // Such a type in another branch isn't a number type, so it gives the
    // literal no type.
    {"fun f(x: Exp[None], b: Bool): Adder => if b then x else 1 end",
      "can't find the type of this expression: ponyc can't tell whether "
      "(Exp[None val] val^ | U8 val) has a member that is a subtype of another "
      "one"},
    {"fun f(x: Exp[None], b: Bool): Adder =>\n"
      "    match b | true => x else 1 end",
      "can't find the type of this expression: ponyc can't tell whether "
      "(Exp[None val] val^ | U8 val) has a member that is a subtype of another "
      "one"},
    {"fun f[A: Any val, B: Any val](x: Exp[None]): Any val =>\n"
      "    iftype A <: U8 then iftype B <: U8 then 70000 else x end\n"
      "    else U16(0) end", "Literal value is out of range for type (U16)"},
    {"fun f[A: Any val](x: Exp[None]): Any val =>\n"
      "    iftype A <: U8 then 1 else x end", MULTIPLE_TYPES},
    {"fun f[A: Any val](x: Exp[None]): Adder =>\n"
      "    iftype A <: U8 then x else 1 end",
      "can't find the type of this expression: ponyc can't tell whether "
      "(Exp[None val] val^ | U8 val) has a member that is a subtype of another "
      "one"},

    // The call can keep a default type argument, or use the type of the other
    // argument.
    {"fun t[X: Any val = (Exp[None] | U16)](x: X, y: X) => None\n"
      "  fun f() => t(1, U16(2))", NO_TYPEARGS},
    {"fun t[X: Any val = (Exp[None] | U16)](x: (X, U8), y: X) => None\n"
      "  fun f() => t((1, 2), U16(2))", NO_TYPEARGS},

    // With a written type argument, only the literal can be an error.
    {"fun t[X: Any val = (Exp[None] | U16)](x: X, y: X) => None\n"
      "  fun f() => t[(Exp[None] | U16)](1, U16(2))",
      UNDECIDED("(Exp[None val] val | U16 val")},
    {"fun t[X: Any val = (Exp[None] | U16)](x: (X, U8), y: X) => None\n"
      "  fun f() => t[(Exp[None] | U16)]((1, 2), U16(2))",
      UNDECIDED("((Exp[None val] val | U16 val")},
    {"fun t[X: Any val = (Exp[None] | U16)](x: X, y: X) => None\n"
      "  fun f() => t[U16](1, U16(2))", NULL},

    // The type that ponyc can't decide on makes no difference here.
    {"fun f(): (Exp[None] | U8) => 300",
      "Literal value is out of range for type (U8)"},
    {"fun f(): ((Exp[None] & Tiny) | U16) => 70000",
      "Literal value is out of range for type (U16)"},

    // The other literal in the tuple already rules the default out.
    {"fun t[X: Any val = ((Exp[None] | U16), (U8 | U32))](x: X, y: X) => None\n"
      "  fun f(y: (U16, U8)) => t((1, 2), y)", NULL},
    {"fun t[X: Any val = ((U8 | U32), (Exp[None] | U16))](x: X, y: X) => None\n"
      "  fun f(y: (U8, U16)) => t((1, 2), y)", NULL},
    {"fun f(): (Exp[None] | U16 | U32) => 1", MULTIPLE_TYPES},
    {"fun f[A: U16](): (Exp[None] | A | U8) => 1", AMBIGUOUS_UNION},
    {"fun f[A: Any val](): Any val => iftype A <: U8 then 1 else U16(0) end",
      NULL},
    {"fun f(): (Exp[None] | U16) => U16(1)", NULL},
    {"fun t[X: Any val = (Exp[None] | U16)](x: X, y: X) => None\n"
      "  fun f[A: Any val]() =>\n"
      "    t(iftype A <: U8 then 1 else U16(2) end, U16(2))", NULL}
  };

#undef UNDECIDED
#undef NO_TYPEARGS

  for(const auto& row : rows)
    check_row(std::string("interface val Many[T: Any #any]\n"
      "  fun neg(): Many[Many[T]]\n"
      "interface val Part[T: Any #any]\n"
      "  fun neg(): (I8 | Many[T])\n"
      "interface val Adder\n"
      "  fun add(y: U8): Any val\n"
      "interface val Tiny\n"
      "  fun tiny(): U8\n"
      "interface val Exp[T: Any #any]\n"
      "  fun add(y: U8): Exp[Exp[T]]\n"
      "type Al is (Exp[None] | U16)\n"
      "primitive P\n"
      "  ") + row.method + "\n", row.error);
}

#undef NO_VALID_TYPES
#undef MULTIPLE_TYPES
#undef AMBIGUOUS_UNION
#undef RANGE_ERROR
#undef ANY_VAL
#undef ANY_BOX
#undef NO_RESULT
