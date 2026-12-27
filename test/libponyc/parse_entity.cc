#include <gtest/gtest.h>
#include "util.h"


// Parsing tests regarding entities, methods, fields and use commamnds

#define TEST_ERROR(src) DO(test_error(src, "syntax"))
#define TEST_COMPILE(src) DO(test_compile(src, "syntax"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "syntax", errs)); }


class ParseEntityTest : public PassTest
{};


// Basic tests

TEST_F(ParseEntityTest, Rubbish)
{
  const char* src = "rubbish";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, Empty)
{
  const char* src = "";

  TEST_COMPILE(src);
}


// Actors

TEST_F(ParseEntityTest, ActorMinimal)
{
  const char* src = "actor Foo";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ActorCApi)
{
  const char* src = "actor @ Foo";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ActorMaximal)
{
  const char* src =
    "actor Foo[A] is T"
    "  \"Doc\""
    "  let f1:T1"
    "  let f2:T2 = 5"
    "  var f3:P3.T3"
    "  var f4:T4 = 9"
    "  new m1() => 1"
    "  be m2() => 2"
    "  fun ref m3() => 3";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ActorCanBeCalledMain)
{
  const char* src = "actor Main";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ActorCannotSpecifyCapability)
{
  const char* src = "actor box Foo";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ActorCannotBeGenericAndCApi)
{
  const char* src = "actor @ Foo[A]";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ActorCannotBeDontcare)
{
  const char* src = "actor _";

  TEST_ERROR(src);
}


// Classes

TEST_F(ParseEntityTest, ClassMinimal)
{
  const char* src = "class Foo";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ClassMaximal)
{
  const char* src =
    "class box Foo[A] is T"
    "  \"Doc\""
    "  let f1:T1"
    "  \"member Doc\""
    "  let f2:T2 = 5"
    "  var f3:P3.T3"
    "  var f4:T4 = 9"
    "  new m1() => 1"
    "  fun ref m2() => 2";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ClassCannotBeCalledMain)
{
  const char* src = "class Main";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ClassCannotHaveBehaviour)
{
  const char* src = "class Foo be m() => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ClassCannotBeCApi)
{
  const char* src = "class @ Foo";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ClassCannotBeDontcare)
{
  const char* src = "class _";

  TEST_ERROR(src);
}


// Primitives

TEST_F(ParseEntityTest, PrimitiveMinimal)
{
  const char* src = "primitive Foo";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, PrimitiveMaximal)
{
  const char* src =
    "primitive Foo[A] is T"
    "  \"Doc\""
    "  new m1() => 1"
    "  fun ref m3() => 3";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, PrimitiveCannotBeCalledMain)
{
  const char* src = "primitive Main";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, PrimitiveCannotHaveFields)
{
  const char* src = "primitive Foo var x:U32";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, PrimitiveCannotSpecifyCapability)
{
  const char* src = "primitive box Foo";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, PrimitiveCannotHaveBehaviour)
{
  const char* src = "primitive Foo be m() => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, PrimitiveCannotBeCApi)
{
  const char* src = "primitive @ Foo";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, PrimitiveCannotBeDontcare)
{
  const char* src = "primitive _";

  TEST_ERROR(src);
}


// Traits

TEST_F(ParseEntityTest, TraitMinimal)
{
  const char* src = "trait Foo";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, TraitMaximal)
{
  const char* src =
    "trait box Foo[A] is T"
    "  \"Doc\""
    "  be m1() => 1"
    "  fun ref m2() => 2";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, TraitCannotBeCalledMain)
{
  const char* src = "trait Main";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, TraitCannotHaveFields)
{
  const char* src = "trait Foo var x:U32";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, TraitConstructorCannotHaveBody)
{
  const char* src = "trait Foo new m() => 3";

  TEST_ERRORS_1(src, "trait constructor cannot specify body");
}


TEST_F(ParseEntityTest, TraitCannotBeCApi)
{
  const char* src = "trait @ Foo";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, TraitCannotBeDontcare)
{
  const char* src = "trait _";

  TEST_ERROR(src);
}


// Interfaces

TEST_F(ParseEntityTest, InterfaceMinimal)
{
  const char* src = "interface Foo";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, InterfaceMaximal)
{
  const char* src =
    "interface box Foo[A] is T"
    "  \"Doc\""
    "  be m1() => 1"
    "  fun ref m2() => 2";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, InterfaceCannotBeCalledMain)
{
  const char* src = "interface Main";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, InterfaceCannotHaveFields)
{
  const char* src = "interface Foo var x:U32";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, InterfaceConstructorCannotHaveBody)
{
  const char* src = "interface Foo new m() => 3";

  TEST_ERRORS_1(src, "interface constructor cannot specify body");
}


TEST_F(ParseEntityTest, InterfaceCannotBeCApi)
{
  const char* src = "interface @ Foo";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, InterfaceCannotBeDontcare)
{
  const char* src = "interface _";

  TEST_ERROR(src);
}


// Aliases

TEST_F(ParseEntityTest, Alias)
{
  const char* src = "type Foo is Bar";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, AliasMustHaveType)
{
  const char* src = "type Foo";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, AliasCannotBeDontcare)
{
  const char* src = "type _ is Foo";

  TEST_ERROR(src);
}


// Functions

TEST_F(ParseEntityTest, FunctionMinimal)
{
  const char* src = "class Foo fun ref apply() => 3";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, FunctionMaximal)
{
  const char* src = "actor Foo fun ref m[A](y:U32):I16 ? => 3";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, FunctionCannotHaveEllipsis)
{
  const char* src = "class Foo fun ref m(x:U32, ...) => 3";

  TEST_ERRORS_1(src, "... may only appear in FFI declarations");
}


TEST_F(ParseEntityTest, TraitFunctionBodiesAreOptional)
{
  const char* src = "trait Foo fun ref m()";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, InterfaceFunctionBodiesAreOptional)
{
  const char* src = "interface Foo fun ref m()";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ClassFunctionMustHaveBody)
{
  const char* src = "class Foo fun ref m()";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ClassBareFunctionCannotHaveCapability)
{
  const char* src = "class Foo fun ref @m() => 3";

  TEST_ERRORS_1(src, "syntax error: expected method name after capability");
}


TEST_F(ParseEntityTest, PrimitiveBareFunctionCannotHaveCapability)
{
  const char* src = "primitive Foo fun ref @m() => 3";

  TEST_ERRORS_1(src, "syntax error: expected method name after capability");
}


TEST_F(ParseEntityTest, TraitBareFunctionCannotHaveCapability)
{
  const char* src = "trait Foo fun ref @m()";

  TEST_ERRORS_1(src, "syntax error: expected method name after capability");
}


TEST_F(ParseEntityTest, InterfaceBareFunctionCannotHaveCapability)
{
  const char* src = "interface Foo fun ref @m()";

  TEST_ERRORS_1(src, "syntax error: expected method name after capability");
}


TEST_F(ParseEntityTest, FunctionCannotBeDontcare)
{
  const char* src = "class Foo fun _() => 3";

  TEST_ERROR(src);
}


// Behaviours

TEST_F(ParseEntityTest, Behaviour)
{
  const char* src = "actor Foo be m() => 3";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, BehaviourCannotHaveCapability)
{
  const char* src = "actor Foo be ref m() => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, BehaviourCannotHaveEllipsis)
{
  const char* src = "actor Foo be m(x:U32, ...) => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, BehaviourCannotHaveReturnType)
{
  const char* src = "actor Foo be m():U32 => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, BehaviourCannotBePartial)
{
  const char* src = "actor Foo be m() ? => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ActorBehaviourMustHaveBody)
{
  const char* src = "actor Foo be m()";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, TraitBehaviourBodiesAreOptional)
{
  const char* src = "trait Foo be m()";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, InterfaceBehaviourBodiesAreOptional)
{
  const char* src = "interface Foo be m()";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, TraitBehaviourCannotBeBare)
{
  const char* src = "trait Foo be @m()";

  TEST_ERRORS_1(src, "trait behaviour cannot specify bareness");
}


TEST_F(ParseEntityTest, InterfaceBehaviourCannotBeBare)
{
  const char* src = "interface Foo be @m()";

  TEST_ERRORS_1(src, "interface behaviour cannot specify bareness");
}


TEST_F(ParseEntityTest, BehaviourCannotBeDontcare)
{
  const char* src = "actor Foo be _() => 3";

  TEST_ERROR(src);
}


// Constructors

TEST_F(ParseEntityTest, ConstructorMinimal)
{
  const char* src = "class Foo new create() => 3";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ConstructorMaximal)
{
  const char* src = "class Foo new m[A](y:U32) ? => 3";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, PrimitiveConstructorCannotHaveCapability)
{
  const char* src = "primitive Foo new val m() => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ActorConstructorCannotHaveCapability)
{
  const char* src = "actor Foo new tag m() => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ConstructorCannotHaveEllipsis)
{
  const char* src = "class Foo new m(x:U32, ...) => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ConstructorCannotHaveReturnType)
{
  const char* src = "class Foo new m():U32 => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ActorConstructorCannotBePartial)
{
  const char* src = "actor Foo new m() ? => 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ConstructorMustHaveBody)
{
  const char* src = "class Foo new m()";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ConstructorCannotBeDontcare)
{
  const char* src = "class Foo new _() => 3";

  TEST_ERROR(src);
}


// Double arrow

TEST_F(ParseEntityTest, DoubleArrowMissing)
{
  const char* src = "class Foo fun ref f() 1";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, DoubleArrowWithoutBody)
{
  const char* src = "class Foo fun ref f() =>";

  TEST_ERROR(src);
}


// Field tests

TEST_F(ParseEntityTest, FieldMustHaveType)
{
  const char* src = "class Foo var bar";

  TEST_ERROR(src);
}

TEST_F(ParseEntityTest, FieldCanHaveADocString)
{
  const char* src =
    "class Foo"
    "  var baz: U8 "
    "  \"field docstring\""
    "  "
    "  let bool: Bool = true"
    "  \"\"\""
    "  multiline"
    "  field"
    "  docstring"
    "  \"\"\""
    "  embed data: Array[U8] = data.create(0)"
    "  \"\"\"embed field docstring\"\"\"";
  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, LetFieldMustHaveType)
{
  const char* src = "class Foo let bar";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, FieldCannotBeDontcare)
{
  const char* src =
    "class Foo let _: None";

  TEST_ERROR(src);
}


// Provides list tests

TEST_F(ParseEntityTest, ProvidesListCanBeIntersect)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"

    "class Foo is (T1 & T2)";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ProvidesListCannotBeUnion)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"

    "class Foo is (T1 | T2)";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ProvidesListCannotBeTuple)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"

    "class Foo is (T1, T2)";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ProvidesListCannotBeArrow)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"

    "class Foo is T1->T2";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, ProvidesListCannotHaveCapability)
{
  const char* src =
    "trait T1\n"

    "class Foo is T1 ref";

  TEST_ERROR(src);
}


// Use command

TEST_F(ParseEntityTest, UseUri)
{
  const char* src =
    "use \"foo1\"\n"
    "use bar = \"foo2\"\n"
    "use \"foo3\" if debug\n"
    "use bar = \"foo4\" if debug";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, UseFfi)
{
  const char* src =
    "use @foo1[U32](a:I32, b:String, ...)\n"
    "use @foo2[U32]() if debug";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, UseMustBeBeforeClass)
{
  const char* src = "class Foo use \"foo\"";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, UseFfiMustHaveReturnType)
{
  const char* src = "use @foo()";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, UseFfiMustHaveOnlyOneReturnType)
{
  const char* src = "use @foo[U8, U16]()";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, UseFfiCannotHaveDefaultArguments)
{
  const char* src = "use @foo[U32](x:U32 = 3)";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, UseFfiEllipsisMustBeLast)
{
  const char* src = "use @foo[U32](a:U32, ..., b:U32)";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, UseGuardsAreExpressions)
{
  const char* src = "use \"foo\" if linux and debug";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, UseGuardsDoNotAllowOperatorPrecedence)
{
  const char* src1 = "use \"foo\" if (linux and debug) or windows";

  TEST_COMPILE(src1);

  const char* src2 = "use \"foo\" if linux and debug or windows";

  TEST_ERROR(src2);
}


TEST_F(ParseEntityTest, UseGuardsUserAndPlatformFlagsCanCollide)
{
  const char* src1 = "use \"foo\" if \"linuxfoo\"";

  TEST_COMPILE(src1);

  const char* src2 = "use \"foo\" if \"linux\"";

  TEST_ERROR(src2);

  const char* src3 = "use \"foo\" if \"LINUX\"";

  TEST_ERROR(src3);
}


TEST_F(ParseEntityTest, UseGuardsOutlawedFlagName)
{
  const char* src1 = "use \"foo\" if \"ndebug\"";

  TEST_ERROR(src1);

  const char* src2 = "use \"foo\" if \"NDEBUG\"";

  TEST_ERROR(src2);
}


TEST_F(ParseEntityTest, UserFlagInCondition)
{
  const char* src =
    "use \"foo\" if \"wombat\"";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, UnquotedUserFlagInCondition)
{
  const char* src =
    "use \"foo\" if wombat";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, OsNameCaseSensitiveInConditionRight)
{
  const char* src =
    "use \"foo\" if windows";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, OsNameCaseSensitiveInConditionWrong)
{
  const char* src =
    "use \"foo\" if WINDOWS";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, UseUriCannotBeDontcare)
{
  const char* src =
    "use _ = \"foo\"";

  TEST_ERROR(src);
}


// Compile intrinsic

TEST_F(ParseEntityTest, CompileIntrinsicAllowedAsFunctionBody)
{
  const char* src =
    "class Foo\n"
    "  fun m() =>\n"
    "    compile_intrinsic";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, DocstringAllowedBeforeCompileIntrinsic)
{
  const char* src =
    "class Foo\n"
    "  fun m() =>\n"
    "    \"We do something\"\n"
    "    compile_intrinsic";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, TwoDocstringsNotAllowedBeforeCompileIntrinsic)
{
  const char* src =
    "class Foo\n"
    "  fun m() =>\n"
    "    \"We do something\"\n"
    "    \"And something else\"\n"
    "    compile_intrinsic";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, NonDocExpressionNotAllowedBeforeCompileIntrinsic)
{
  const char* src =
    "class Foo\n"
    "  fun m() =>\n"
    "    let x = 3\n"
    "    compile_intrinsic";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, DocstringNotAllowedAfterCompileIntrinsic)
{
  const char* src =
    "class Foo\n"
    "  fun m() =>\n"
    "    compile_intrinsic\n"
    "    \"We do something\"";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, NonDocExpressionNotAllowedAfterCompileIntrinsic)
{
  const char* src =
    "class Foo\n"
    "  fun m() =>\n"
    "    compile_intrinsic\n"
    "    let x = 3";

  TEST_ERROR(src);
}


TEST_F(ParseEntityTest, CompileIntrinsicNotAllowedInControlStructure)
{
  const char* src =
    "class Foo\n"
    "  fun m() =>\n"
    "    if x then\n"
    "      compile_intrinsic\n"
    "    end";

  TEST_ERROR(src);
}


// A this-> viewpoint is valid only in a fun box. See ponylang/ponyc#7381.

#define TEST_THIS_ERROR(src) \
  { const char* errs[] = \
      {"can only use 'this' for a viewpoint in a box function", NULL}; \
    DO(test_expected_errors(src, "syntax", errs)); }


TEST_F(ParseEntityTest, ThisViewpointInDefaultFun)
{
  const char* src =
    "class C\n"
    "  fun f(x: this->C ref): this->C ref => x";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ThisViewpointInFunBox)
{
  const char* src =
    "class C\n"
    "  fun box f(x: this->C ref): this->C ref => x";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ThisViewpointInFunRef)
{
  const char* src =
    "class C\n"
    "  fun ref f(x: this->C ref) => None";

  TEST_THIS_ERROR(src);
}


TEST_F(ParseEntityTest, ThisViewpointInBehaviour)
{
  const char* src =
    "actor A\n"
    "  be b(x: this->String val) => None";

  TEST_THIS_ERROR(src);
}


TEST_F(ParseEntityTest, ThisViewpointInDefaultConstructor)
{
  const char* src =
    "class C\n"
    "  new create(x: this->C ref) => None";

  TEST_THIS_ERROR(src);
}


TEST_F(ParseEntityTest, ThisViewpointInBoxConstructor)
{
  const char* src =
    "class C\n"
    "  new box create(x: this->C ref) => None";

  TEST_THIS_ERROR(src);
}


TEST_F(ParseEntityTest, ThisViewpointInConstructorBody)
{
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    let y: this->C ref = C";

  TEST_THIS_ERROR(src);
}


TEST_F(ParseEntityTest, ThisViewpointInLambdaTypeInBehaviour)
{
  // A lambda type's this-> reads through the behaviour's receiver.
  const char* src =
    "actor A\n"
    "  be b() =>\n"
    "    let g: {(this->String ref)} = {(x: String ref) => None}";

  TEST_THIS_ERROR(src);
}


TEST_F(ParseEntityTest, ThisViewpointInObjectLiteralFunInBehaviour)
{
  // The object literal's fun is the method the this-> is written in.
  const char* src =
    "actor A\n"
    "  be b() =>\n"
    "    object\n"
    "      fun f(x: this->String ref): this->String ref => x\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ThisViewpointInLambdaInConstructor)
{
  // The this-> is the lambda's own.
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    let f = {(x: this->String ref): this->String ref => x}";

  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, SyntaxErrorsNameTheExpectedAndTheLastMatched)
{
  struct
  {
    const char* src;
    const char* error;
  } cases[] = {
    // After a keyword, a symbol, an identifier, a string and a rule.
    {"class", "syntax error: expected name after class"},
    {"use \"a\" if", "syntax error: expected use condition after if"},
    {"class C fun f(", "syntax error: expected ) after ("},
    {"class C let x:", "syntax error: expected field type after :"},
    {"class C let x",
      "syntax error: expected mandatory type declaration on field after x"},
    {"class C fun f() => g(where x 2)", "syntax error: expected = after x"},
    {"class C fun f() => @\"foo\"", "syntax error: expected ( after foo"},
    {"class C fun f(x: U8 y: U8) => None",
      "syntax error: expected ) after parameters"},
    // The expected token is a keyword, and its description isn't given.
    {"class C fun f() => for x y do None end",
      "syntax error: expected in after iterator name"},
    // A token that ends a structure.
    {"class C fun f() => if true then 1",
      "syntax error: unterminated if expression"},
    // Nothing matched.
    {")", "syntax error: no code found"}
  };

  for(auto& test : cases)
  {
    SCOPED_TRACE(test.src);

    const char* errs[] = {test.error, NULL};
    DO(test_expected_errors(test.src, "parse", errs));
    ASSERT_STREQ(test.error, errors_get_first(opt.check.errors)->msg);

    // Reset the compiler state between programs.
    TearDown();
    SetUp();
  }
}

TEST_F(ParseEntityTest, ThisViewpointInProvidesListOfLiteral)
{
  const char* src =
    "trait T[A]\n"
    "class C\n"
    "  fun box f() => object is T[this->String ref] end";

  const char* errs[] = {
    "can't use 'this' for a viewpoint in a provides list", NULL};
  DO(test_expected_errors(src, "syntax", errs));

  // A lambda type in the list, and a literal in a lambda.
  TearDown();
  SetUp();
  src =
    "trait T[A]\n"
    "class C\n"
    "  fun box f() =>\n"
    "    {() => object is T[{(this->String ref)} val] end}\n"
    "  fun box g() =>\n"
    "    object is T[box->String ref] fun h(x: this->String ref) => None end";
  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(ParseEntityTest, ThisViewpointInFieldTypeOfLiteral)
{
  const char* src =
    "class C\n"
    "  fun box f(h: Array[this->String ref] box) =>\n"
    "    object\n"
    "      let q: Array[this->String ref] box = h\n"
    "    end\n"
    "    object\n"
    "      var q: (this->String ref | None) = None\n"
    "    end\n"
    "    object\n"
    "      let q: {(): this->String ref} box = {() => String}\n"
    "    end";

  const char* errs[] = {
    "can't use 'this' for a viewpoint in the type of a field",
    "can't use 'this' for a viewpoint in the type of a field",
    "can't use 'this' for a viewpoint in the type of a field", NULL};
  DO(test_expected_errors(src, "syntax", errs));

  // The initialiser is in f.
  TearDown();
  SetUp();
  src =
    "class C\n"
    "  fun box f(h: this->String ref) =>\n"
    "    object\n"
    "      let q: USize = Array[this->String ref].>push(h).size()\n"
    "    end";
  TEST_COMPILE(src);
}

TEST_F(ParseEntityTest, ThisViewpointInLambdaWithCapability)
{
  // The `this` in the lambda's types is the lambda. With iso, the caller would
  // see the result as an iso, and the lambda would have checked it as less.
  const char* start =
    "class C\n"
    "  fun f(y: this->C ref) =>\n"
    "    let g = {";
  const char* end = "(x: this->C ref) => None}\n";
  std::string box = std::string(start) + "box" + end;
  TEST_COMPILE(box.c_str());

  for(const char* cap : {"iso", "trn", "ref", "val", "tag"})
  {
    SCOPED_TRACE(cap);
    TearDown();
    SetUp();
    std::string src = std::string(start) + cap + end;
    const char* errs[] = {
      "can only use 'this' for a viewpoint in a box function", NULL};
    DO(test_expected_errors(src.c_str(), "syntax", errs));
  }

  // The captures are evaluated in f.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class C\n"
    "  fun f(y: this->C ref) =>\n"
    "    let g = {ref()(z = (let w: this->C ref = y; w)) => None}\n");
}


TEST_F(ParseEntityTest, ThisViewpointInTypeOfCapture)
{
  const char* src =
    "class C\n"
    "  fun box f(h: Array[this->String ref] box) =>\n"
    "    {()(q: Array[this->String ref] box = h) => None}";

  const char* errs[] = {
    "can't use 'this' for a viewpoint in the type of a capture", NULL};
  DO(test_expected_errors(src, "syntax", errs));

  // The value is in f. So is the type of `_`, because nothing is captured.
  TearDown();
  SetUp();
  src =
    "class C\n"
    "  fun box f(h: this->String ref) =>\n"
    "    {()(q = Array[this->String ref].>push(h)) => None}\n"
    "    {()(_: this->String ref = h) => None}";
  TEST_COMPILE(src);
}


TEST_F(ParseEntityTest, ThisViewpointInCaptureInConstructorOrBehaviour)
{
  // The captures are evaluated in the constructor or the behaviour, so a this->
  // in them can't bind to the receiver of the lambda.
  for(const char* method : {
    "actor A\n  new create()",
    "class A\n  new box create()",
    "actor A\n  be f()"})
  {
    for(const char* lambda : {
      "{()(p = (let z: this->String val = \"\"; U8(1))) => None}",
      "{()(_: this->String val = \"\") => None}",
      "{()(p = {()(q = (let z: this->String val = \"\"; U8(1))) => None})\n"
      "      => None}"})
    {
      std::string src = std::string(method) + " =>\n    " + lambda;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_THIS_ERROR(src.c_str());
    }

    // This capture is evaluated in a lambda, and binds to its receiver.
    std::string src = std::string(method) + " =>\n"
      "    {() =>\n"
      "      {()(p = (let z: this->String val = \"\"; U8(1))) => None}}";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(ParseEntityTest, ObjectLiteralFieldWithoutTypeRejected)
{
  struct Case
  {
    const char* name;
    const char* src;
    size_t err_line;
  } const cases[] = {
    {"single_line",
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object let x = U8(5) fun g(): U8 => x end\n"
      "    o.g()\n",
      3},
    {"multiline",
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object\n"
      "      let x = U32(3)\n"
      "      fun get() => x\n"
      "    end\n"
      "    o.get()\n",
      4}
  };

  const char* errs[] = {
    "syntax error: expected mandatory type declaration on field after x",
    NULL
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_expected_errors(c.src, "syntax", errs));
    DO(check_error_line(0, c.err_line));
  }
}
