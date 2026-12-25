#include <gtest/gtest.h>
#include "util.h"

#include <string>

// Literal type inference and limit checks.

#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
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
    "class G[X: Any #any, Y: Any #any, Z: (Real[Z] val & Number)]\n"
    "  fun bar() =>\n"
    "    let a: X->Y->Z = 2";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The left side of a viewpoint can change the capability of an interface, and
// that decides which numbers fit.
static std::string viewpoint_param(const char* type, const char* arg)
{
  return std::string("type R is Real[U8] ref\n"
    "interface I[S: Any #read]\n"
    "  fun f(x: ") + type + ")\n"
    "class Foo10\n"
    "  fun test[S: Any #read](i: I[S] val) =>\n"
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

TEST_F(LiteralTest, Is_ViewpointWithoutLowerBound)
{
  // S can be a tag, so no number fits S->U8. The literal still gets a type.
  const char* src =
    "class Foo10\n"
    "  fun test[S: Any #any](x: S->U8): Bool => x is 79\n";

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
