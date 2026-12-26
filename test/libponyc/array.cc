#include <gtest/gtest.h>
#include <platform.h>
#include <cstring>
#include <string>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class ArrayTest : public PassTest
{};


TEST_F(ArrayTest, AsIsoAliasedElements)
{
  const char* src =
    "trait iso T\n"
    "class iso C1 is T\n"
    "class iso C2 is T\n"
    "class iso C3 is T\n"

    "primitive Foo\n"
    "  fun apply(): Array[T] =>\n"
    "    let c1: C1 = C1\n"
    "    let c2: C2 = C2\n"
    "    let c3: C3 = C3\n"
    "    [as T: c1; c2; c3]";

  TEST_ERRORS_1(src, "array element not a subtype of specified array type");
}

TEST_F(ArrayTest, NoAsIsoAliasedElements)
{
  const char* src =
    "trait iso T\n"
    "class iso C1 is T\n"
    "class iso C2 is T\n"
    "class iso C3 is T\n"

    "primitive Foo\n"
    "  fun apply(): Array[(C1 | C2 | C3)] =>\n"
    "    let c1: C1 = C1\n"
    "    let c2: C2 = C2\n"
    "    let c3: C3 = C3\n"
    "    [c1; c2; c3]";

  TEST_ERRORS_1(src,
    "array element not a subtype of specified array type");
}

TEST_F(ArrayTest, InferFromApplyInterfaceIsoElementNoArrowThis)
{
  const char* src =
    "trait iso T\n"
    "class iso C1 is T\n"
    "class iso C2 is T\n"
    "class iso C3 is T\n"

    "interface ArrayishOfT\n"
    "  fun apply(index: USize): T ?\n"

    "primitive Foo\n"
    "  fun apply(): ArrayishOfT =>\n"
    "    [C1; C2; C3]";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(ArrayTest, InferFromArrayValWithAs)
{
  const char* src =
    "trait val T\n"
    "primitive P1 is T\n"
    "primitive P2 is T\n"
    "primitive P3 is T\n"

    "primitive Foo\n"
    "  fun apply(): Array[T] val =>\n"
    "    [as T: P1; P2; P3]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferFromArrayIsoMustBeRecovered)
{
  const char* src =
    "trait T\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "class C3 is T\n"

    "primitive Foo\n"
    "  fun apply(): Array[T] iso^ =>\n"
    "    let c1: C1 = C1\n"
    "    let c2: C2 = C2\n"
    "    let c3: C3 = C3\n"
    "    [c1; c2; c3]";

  TEST_ERRORS_1(src, "array element not a subtype of specified array type");
}


TEST_F(ArrayTest, InferFromArrayValMustBeRecovered)
{
  const char* src =
    "trait T\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "class C3 is T\n"

    "primitive Foo\n"
    "  fun apply(): Array[T] val =>\n"
    "    let c1: C1 = C1\n"
    "    let c2: C2 = C2\n"
    "    let c3: C3 = C3\n"
    "    [c1; c2; c3]";

  TEST_ERRORS_1(src, "array element not a subtype of specified array type");
}


TEST_F(ArrayTest, InferFromArrayIsoMayBeExplicitlyRecovered)
{
  const char* src =
    "trait T\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "class C3 is T\n"

    "primitive Foo\n"
    "  fun apply(): Array[T] iso^ =>\n"
    "    recover\n"
    "      let c1: C1 = C1\n"
    "      let c2: C2 = C2\n"
    "      let c3: C3 = C3\n"
    "      [c1; c2; c3]\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferFromArrayValMayBeExplicitlyRecovered)
{
  const char* src =
    "trait T\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "class C3 is T\n"

    "primitive Foo\n"
    "  fun apply(): Array[T] val =>\n"
    "    recover\n"
    "      let c1: C1 = C1\n"
    "      let c2: C2 = C2\n"
    "      let c3: C3 = C3\n"
    "      [c1; c2; c3]\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferFromArrayBoxNeedNotRecovered)
{
  const char* src =
    "trait T\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "class C3 is T\n"

    "primitive Foo\n"
    "  fun apply(): Array[T] box =>\n"
    "    let c1: C1 = C1\n"
    "    let c2: C2 = C2\n"
    "    let c3: C3 = C3\n"
    "    [c1; c2; c3]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, EmptyArrayLiteral)
{
  const char* src =
    "trait T\n"

    "class Foo\n"
    "  let a1: Array[T] = []\n"
    "  let a2: (U64 | Array[T] | None) = []";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, EmptyArrayLiteralMustBeInferable)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let a1 = []\n"
    "    let a2: (Array[T1] | Array[T2]) = []";

  TEST_ERRORS_2(src,
    "must specify the element type or it must be inferable",
    "must specify the element type or it must be inferable");
}


TEST_F(ArrayTest, EmbedFieldFromEmptyArrayLiteral)
{
  const char* src =
    "class Foo\n"
    "  embed _a: Array[U32] = []\n"
    "  fun ref push(x: U32) => _a.push(x)";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, EmbedFieldFromNonEmptyArrayLiteral)
{
  const char* src =
    "class Foo\n"
    "  embed a: Array[U32] = [1]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print(Foo.a.size().string())";

  set_builtin(nullptr);

  DO(test_compile(src, "ir"));
}


TEST_F(ArrayTest, EmbedFieldFromLocalArrayFails)
{
  const char* src =
    "class Foo\n"
    "  embed _a: Array[Array[U32]]\n"
    "  new create() =>\n"
    "    ((_a)) = (let a = Array[Array[U32]].create(1);"
    "      a.push([as U32: 1]); a)";

  TEST_ERRORS_1(src, "an embedded field must be assigned using a constructor");
}

TEST_F(ArrayTest, EmbedFieldFromLoopBreakAliasFails)
{
  const char* src =
    "class Foo\n"
    "  embed _a: Array[U32]\n"
    "  new create(b: Bool) =>\n"
    "    let a = Array[U32]\n"
    "    _a = while b do\n"
    "      if b then break a end\n"
    "      break Array[U32]\n"
    "    else\n"
    "      Array[U32]\n"
    "    end";

  TEST_ERRORS_1(src, "an embedded field must be assigned using a constructor");
}

TEST_F(ArrayTest, EmbedFieldFromRepeatBodyAliasFails)
{
  const char* src =
    "class Foo\n"
    "  embed _a: Array[U32]\n"
    "  new create() =>\n"
    "    let a = Array[U32]\n"
    "    _a = repeat a until Bool(true) end";

  TEST_ERRORS_1(src, "an embedded field must be assigned using a constructor");
}

TEST_F(ArrayTest, EmbedFieldFromNestedLoopElseBreakWrongType)
{
  const char* src =
    "class Foo\n"
    "  embed _a: Array[U32]\n"
    "  new create(b: Bool) =>\n"
    "    _a = while b do\n"
    "      let inner = while b do None else break Array[U64] end\n"
    "      Array[U32]\n"
    "    else\n"
    "      Array[U32]\n"
    "    end";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(ArrayTest, NonEmptyTupleArrayLiteral)
{
  // A multi-element literal desugars to a temp local filled by push() calls;
  // check a representative literal (including tuple elements) type checks.
  const char* src =
    "primitive Foo\n"
    "  fun apply(): Array[(U32, U32)] val =>\n"
    "    [(0x41, 0x5A); (0xC0, 0xD6); (0x100, 0x100)]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, NestedArrayLiteral)
{
  // A literal whose elements are themselves array literals recurses through the
  // desugar (a sequence with a temp local, nested inside another).
  const char* src =
    "primitive Foo\n"
    "  fun apply(): Array[Array[U8]] =>\n"
    "    [[as U8: 1; 2]; [as U8: 3; 4]]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, NonEmptyArrayLiteralCompilesThroughReach)
{
  // The desugared sequence is an expression-position rawseq, not a scoped seq.
  // The full-tree well-formedness check only runs once compilation proceeds
  // into reach, so a literal has to be compiled at least that far to exercise
  // it -- the "expr"-pass cases above stop short of it.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U32] = [1; 2; 3]\n"
    "    env.out.print(a.size().string())";

  set_builtin(nullptr);

  DO(test_compile(src, "ir"));
}


TEST_F(ArrayTest, NamedLiteralArgumentToCallableObject)
{
  // The parameter is val on purpose: without the antecedent the literal would
  // be Array[U8] ref, which is not a subtype of the val parameter.
  const char* src =
    "class Callable\n"
    "  fun apply(x: Array[U8] val) => None\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let f = Callable\n"
    "    f(where x = [as U8: 1])";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, NamedLiteralArgumentToUnionOfCallableObjects)
{
  const char* src =
    "class C1\n"
    "  fun apply(x: Array[U8] val) => None\n"

    "class C2\n"
    "  fun apply(x: Array[U8] val) => None\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let f: (C1 | C2) = C1\n"
    "    f(where x = [as U8: 1])";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, NamedLiteralArgumentInfersElementType)
{
  // The literal has no element type of its own; the antecedent from the named
  // parameter supplies it.
  const char* src =
    "class Callable\n"
    "  fun apply(x: Array[U8] val) => None\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let f = Callable\n"
    "    f(where x = [1])";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, LiteralArgumentToUpdateSugarOnCallableField)
{
  // `o(0) = v` is sugar for a call to `o.update`, which here is a field
  // holding a callable object rather than a method, so the call's receiver is
  // that object.
  const char* src =
    "class Inner\n"
    "  fun apply(key: USize, value: Array[U8] val) => None\n"

    "class Outer\n"
    "  let update: Inner = Inner\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let o = Outer\n"
    "    o(0) = [as U8: 1]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, AutoRecoverExplainsLoweredCapability)
{
  const char* src =
    "class C\n"

    "primitive Foo\n"
    "  fun apply(): Array[C] val =>\n"
    "    let c: C = C\n"
    "    [c]";

  const char* errs[] = {
    "array element not a subtype of specified array type",
    NULL
  };
  const char* frame0[] = {
    "array type:",
    "element type:",
    "is not a subtype of",
    "is C ref but is treated as C tag because it is used inside a "
      "recover block",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}


TEST_F(ArrayTest, InferElementTypeDropsUnconsumableCandidate)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "class A\n"
    "class B\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[(A | B)] | I[String iso^]) = [A; B]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeDropsUnconsumableUnionCandidate)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "class A\n"
    "class B\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[(A | B)] | I[(String iso^ | None)]) = [A; B]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeDropsUnconsumableBeforeSupertypeElimination)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[String ref] | I[String iso^]) =\n"
    "      [recover iso String end]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeDropsUnconsumableWithLiteralElementsAutoRecover)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[U8] val | I[String iso^]) = [1; 2]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeDropsUnconsumableWithMultipleRemaining)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "class A\n"
    "class B\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[(A | B)] | Array[U8] | I[String iso^]) = [A; B]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeDropsUnconsumableWhenRemainingDoesNotMatch)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "class A\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[U8] | I[String iso^]) = [A]";

  TEST_ERRORS_1(src, "array element not a subtype of specified array type");
}


TEST_F(ArrayTest, InferElementTypeAllCandidatesUnconsumable)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "class A\n"
    "class B\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (I[A iso^] | I[(A iso^ | B iso^)]) = [A]";

  TEST_ERRORS_1(src, "invalid specified array element type: (A iso^ | B iso^)");
}


TEST_F(ArrayTest, InferElementTypeEmptyArrayWithUnconsumableCandidateRemainsAmbiguous)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[U8] | I[String iso^]) = []";

  TEST_ERRORS_1(src,
    "an empty array literal must specify the element type or it must be "
    "inferable from context");
}


TEST_F(ArrayTest, InferElementTypeSingleUnconsumableCandidateReportsInvalid)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: I[String iso^] = [recover iso String end]";

  TEST_ERRORS_1(src, "invalid specified array element type");
}


TEST_F(ArrayTest, InferElementTypeDuplicateUnconsumableCandidatesReportInvalid)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (I[String iso^] | I[String iso^]) =\n"
    "      [recover iso String end]";

  TEST_ERRORS_1(src, "invalid specified array element type");
}


TEST_F(ArrayTest, InferElementTypeEmptyArraySingleUnconsumableIsRejected)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: I[String iso^] = []";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(ArrayTest, InferElementTypeUnionInForwardTypeAlias)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Arr | Array[U8]) = [recover iso String end]\n"

    "type Arr is Array[(String iso | String iso)]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeUnfoldedUnionInGenericApplyInterface)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->(String iso | T) ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (I[String iso] | Array[U8]) = [recover iso String end]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeUnfoldedUnionInGenericValuesInterface)
{
  const char* src =
    "interface V[T: #any]\n"
    "  fun values(): Iterator[this->(String iso | T)]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (V[String iso] | Array[U8]) = [recover iso String end]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeUndefinedElementInMultiCandidateLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[U8] | Array[U32]) = [undefined]";

  TEST_ERRORS_1(src, "can't find declaration of 'undefined'");
}

TEST_F(ArrayTest, InferFromChainedTypeParamConstraint)
{
  // X's constraint is Y, whose constraint gives the element type.
  const char* src =
    "class C[X: Y, Y: Array[U8] ref]\n"
    "  fun f() =>\n"
    "    let a: X = [1; 2]";

  TEST_COMPILE(src);
}

TEST_F(ArrayTest, InferFromArraysOfEquivalentTypes)
{
  // I1 and I2 are subtypes of each other, but they have different parameter
  // names. The parameters of T1 and T2 differ in the same way.
  const char* prelude =
    "interface val I1\n  fun f(a: U8, b: U8): U8\n"
    "interface val I2\n  fun f(b: U8, a: U8): U8\n"
    "interface val T1\n  fun apply(x: I1): U8\n"
    "interface val T2\n  fun apply(x: I2): U8\n"
    "primitive P\n  fun f(x: U8, y: U8): U8 => x\n"
    "struct S[A: Any val]\n"
    "class C\n  fun apply(i: (I1 & I2), u: (I1 | I2), s: S[I1],\n"
    "    t: S[I2]) =>\n    let x: ";

  const char* valid[] =
  {
    "(Array[I1] | Array[I2]) = []",
    "(Array[I1] | Array[I2]) = [P]",
    "(Array[I2] | Array[I1]) = [P; i]",
    "(Array[I1] | Array[(I1 | None)] | Array[I2]) = [P]",
    "(Array[I1] | Array[I2] | Array[(I1 | I2)]) = [i; u]",
    "(Iterator[I1] | Iterator[I2]) = [P].values()",
    "(Array[T1] | Array[T2]) = [{(x) => x.f(7, 9) }]",
    "(Array[T2] | Array[T1]) = [{(x) => x.f(7, 9) }]",
    // A union has only one of these tuples.
    "(Array[(I1, U8)] | Array[(I2, U8)]) = [(P, 3)]",
    "(Array[(I2, U8)] | Array[(I1, U8)]) = [(P, 3)]",
    // Different structs and bare types can't be in a union.
    "(Array[S[I1]] | Array[S[I2]]) = []",
    "(Array[S[I1]] | Array[S[I2]]) = [s; t]",
    "(Array[S[I2]] | Array[S[I1]]) = [s; t]",
    "(Array[@{(I1): U8}] | Array[@{(I2): U8}]) = []",
    "(Array[@{(I1): U8}] | Array[@{(I2): U8}]) = [@{(y: I1): U8 => 1 }]",
    "(Array[@{(I2): U8}] | Array[@{(I1): U8}]) = [@{(y: I1): U8 => 1 }]"
  };

  for(auto& local : valid)
  {
    std::string src = std::string(prelude) + local;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  const char* bare[] =
  {
    "(Array[@{(I1): U8}] | Array[@{(I2): U8}]) = [@{(y): U8 => 1 }]",
    "(Array[@{(I2): U8}] | Array[@{(I1): U8}]) = [@{(y): U8 => 1 }]"
  };

  for(auto& local : bare)
  {
    std::string src = std::string(prelude) + local;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "a lambda parameter must specify a type or be "
      "inferable from context");
  }

  const char* by_name[] =
  {
    "(Array[T1] | Array[T2]) = [{(x) => x.f(where a = 7, b = 9) }]",
    "(Array[T2] | Array[T1]) = [{(x) => x.f(where a = 7, b = 9) }]"
  };

  for(auto& local : by_name)
  {
    std::string src = std::string(prelude) + local;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "expr"));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    EXPECT_NE((void*)NULL, strstr(e->msg, "can't pass 'a' by name")) << e->msg;
  }
}

TEST_F(ArrayTest, LiteralOutsideTheValueIgnoresExpectedType)
{
  // The literal isn't what `x` gets, so its element type comes from its
  // elements.
  for(const char* value : {
    "if [c](0)? then a else a end",
    "if c then a elseif [c](0)? then a else a end",
    "while [c](0)? do a else a end",
    "repeat a until [c](0)? end",
    "match [c](0)? | true => a else a end",
    "match c | let y: Bool if [c](0)? => a else a end",
    "match c | [c](0)? => a else a end",
    "match [c] | let y: Array[Bool] => a end",
    "try error else a then [c](0)? end",
    "try error else a then [c] end",
    "[a](0)?",
    "(if c then [a] else [a] end)(0)?"})
  {
    SCOPED_TRACE(value);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun f(c: Bool, a: Array[U8]) ? =>\n"
      "    let x: Array[U8] = ") + value;

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(ArrayTest, MatchOperandLiteralCannotUseTypeOfMatch)
{
  const char* prelude =
    "primitive P\n"
    "  fun f(a: Array[U8]) =>\n"
    "    let x: Array[U8] = ";

  std::string elements = std::string(prelude) +
    "match [1; 2] | let y: Array[U8] => y end";
  TEST_ERRORS_2(elements.c_str(),
    "cannot infer type for literal match expression",
    "cannot infer type for literal match expression");

  TearDown();
  SetUp();
  std::string empty = std::string(prelude) +
    "match [] | let y: Array[U8] => y end";
  TEST_ERRORS_1(empty.c_str(), "an empty array literal must specify the "
    "element type or it must be inferable from context");

  TearDown();
  SetUp();
  std::string written = std::string(prelude) +
    "match [as U8: 1; 2] | let y: Array[U8] => y end";
  TEST_COMPILE(written.c_str());

  // The literal isn't recovered to the capability that `x` expects.
  TearDown();
  SetUp();
  const char* recovered =
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: Array[U8] val =\n"
    "      match [as U8: 1; 2] | let y: Array[U8] val => y end";
  TEST_ERRORS_2(recovered, "this capture violates capabilities",
    "right side must be a subtype of left side");
}

TEST_F(ArrayTest, ValuesOfLiteralUsesExpectedType)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let x: Iterator[U8] = [1; 2].values()\n"
    "    let y: Iterator[U8] = if c then [1].values() else [2].values() end";

  TEST_COMPILE(src);
}

TEST_F(ArrayTest, LiteralAsConditionOrPatternGetsNoExpectedType)
{
  // None of these are valid. The error shows that the literal doesn't get the
  // type of `x`: with it, the error would be that it isn't a Bool, or that it
  // has no `eq`.
  for(const char* value : {
    "if [] then a else a end",
    "while [] do a else a end",
    "repeat a until [] end",
    "match c | let y: Bool if [] => a else a end",
    "match c | [] => a else a end"})
  {
    SCOPED_TRACE(value);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun f(c: Bool, a: Array[U8]) =>\n"
      "    let x: Array[U8] = ") + value;

    TEST_ERRORS_1(src.c_str(), "an empty array literal must specify the "
      "element type or it must be inferable from context");
  }
}
