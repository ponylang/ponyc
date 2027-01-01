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

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(ArrayTest, InferElementTypeEmptyArrayDropsUnconsumableCandidate)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[U8] | I[String iso^]) = []\n"
    "    let b: (I[String iso^] | Array[U8]) = []\n"
    "    let it1: (Iterator[String iso^] | Iterator[U8]) = [].values()\n"
    "    let it2: (Iterator[U8] | Iterator[String iso^]) = [].values()";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeSingleUnconsumableCandidateFallsBack)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: I[String iso^] = [recover iso String end]";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");

  TearDown();
  SetUp();
  const char* explicit_as =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: I[String iso^] = [as String iso^: recover iso String end]";

  TEST_ERRORS_1(explicit_as, "invalid specified array element type");
}


TEST_F(ArrayTest, InferElementTypeDuplicateUnconsumableCandidatesFallBack)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (I[String iso^] | I[String iso^]) =\n"
    "      [recover iso String end]";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(ArrayTest, InferElementTypeEmptyArraySingleUnconsumableIsRejected)
{
  const char* arr_src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: I[String iso^] = []";

  TEST_ERRORS_1(arr_src,
    "an empty array literal must specify the element type or it must be "
    "inferable from context");

  TearDown();
  SetUp();
  const char* iter_src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let it: Iterator[String iso^] = [].values()";

  TEST_ERRORS_1(iter_src,
    "an empty array literal must specify the element type or it must be "
    "inferable from context");
}


TEST_F(ArrayTest, InferElementTypeUnionInForwardTypeAlias)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Arr | Array[U8]) = [recover iso String end]\n"

    "type Arr is Array[(String iso | String val)]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeUnfoldedUnionInGenericApplyInterface)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->(String iso | T!) ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (I[String iso^] | Array[U8]) = [recover iso String end]";

  TEST_COMPILE(src);
}


TEST_F(ArrayTest, InferElementTypeUnfoldedUnionInGenericValuesInterface)
{
  const char* src =
    "interface V[T: #any*]\n"
    "  fun values(): Iterator[this->(String iso | T!)]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (V[String iso^] | Array[U8]) = [recover iso String end]";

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

// An interface can have both `apply` and `values`. Each of them can give the
// element type, and one with a wider type doesn't hide the other one.
TEST_F(ArrayTest, InferElementTypeFromEachMethodOfAnInterface)
{
  TEST_COMPILE(
    "interface WideApply\n"
    "  fun apply(i: USize): (String | None) ?\n"
    "  fun values(): Iterator[String]\n"

    "interface WideValues\n"
    "  fun apply(i: USize): String ?\n"
    "  fun values(): Iterator[(String | None)]\n"

    "primitive P\n"
    "  fun f() =>\n"
    "    let a: WideApply = []\n"
    "    let b: WideApply val = [\"b\"]\n"
    "    let c: WideValues = []\n"
    "    let d: WideValues val = [\"d\"]");
}


// An alias can stand for the USize, the Iterator or the element type, and a
// type parameter of the interface can stand for the USize.
TEST_F(ArrayTest, InferElementTypeFromMethodWithOtherNamesForItsTypes)
{
  TEST_COMPILE(
    "type Index is USize\n"
    "type Iter[A] is Iterator[A]\n"
    "type Opt[A] is (A | None)\n"

    "interface AliasApply\n"
    "  fun apply(i: Index): String ?\n"

    "interface AliasValues\n"
    "  fun values(): Iter[String]\n"

    "interface GenericIndex[I, A]\n"
    "  fun apply(i: I): A ?\n"

    "interface ThisInAlias[A]\n"
    "  fun apply(i: USize): Opt[this->A] ?\n"

    "interface ThisInAliasInUnion[A]\n"
    "  fun apply(i: USize): (Opt[this->A] | U8) ?\n"

    "interface ThisInTuple[A]\n"
    "  fun apply(i: USize): (this->A, U8) ?\n"

    "primitive P\n"
    "  fun f() =>\n"
    "    let a: AliasApply = []\n"
    "    let b: AliasValues = []\n"
    "    let c: GenericIndex[USize, String] = []\n"
    "    let d: ThisInAlias[String ref] = []\n"
    "    let e: ThisInAliasInUnion[String ref] = []\n"
    "    let g: ThisInTuple[String ref] = []");
}


// ponyc can't tell whether the iftype of the specialization holds. Only the
// specialization has a signature that can give an element type.
TEST_F(ArrayTest, InferElementTypeFromInterfaceWithUndecidedSpecialization)
{
  TEST_ERRORS_1(
    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"

    "interface I[A]\n"
    "  fun values(): (Iterator[A] | None)\n"
    "  fun values(): Iterator[A] iftype A <: Grow2[U8]\n"

    "primitive P\n"
    "  fun f() =>\n"
    "    let x: (I[Grow1[U8]] | Array[U8]) = []",
    "can't determine the element type of this array literal");
}


// If the iftype of a specialization holds, the specialization replaces the
// method without one. An array of (U8 | None) isn't an I[U8].
TEST_F(ArrayTest, InferElementTypeFromInterfaceWithSpecialization)
{
  TEST_COMPILE(
    "interface I[A]\n"
    "  fun apply(i: USize): (A | None) ?\n"
    "  fun apply(i: USize): A iftype A <: U8 ?\n"

    "primitive P\n"
    "  fun f() =>\n"
    "    let x: I[String] = []\n"
    "    let y: I[U8] = []\n"
    "    let z: I[U8] val = [1]");
}


// The interface's type argument has a viewpoint through the `this` of f. An
// element has that viewpoint. It doesn't have the one through the `this` of the
// interface's method.
TEST_F(ArrayTest, InferElementTypeKeepsViewpointOfTheMethodAround)
{
  TEST_COMPILE(
    "class C\n"

    "interface HasApply[A]\n"
    "  fun apply(i: USize): A ?\n"

    "interface HasValues[A]\n"
    "  fun values(): Iterator[A]\n"

    "interface Reads[A]\n"
    "  fun apply(i: USize): this->A ?\n"

    "class K\n"
    "  fun f(c: this->C box, d: this->C) =>\n"
    "    let x: HasApply[this->C box] = []\n"
    "    let y: HasValues[this->C box] = []\n"
    "    let z: Reads[this->C] = []\n"
    "    let u: HasApply[this->C box] = [c]\n"
    "    let v: HasValues[this->C box] = [c]\n"
    "    let w: Reads[this->C] = [d]");
}


// The `this` in the type argument is that of the interface's method, so the
// type of an element can't name it. Ignores doesn't use its type parameter, so
// an array of an Ignores with any type argument fits the interface.
TEST_F(ArrayTest, InferNoElementTypeThatNamesTheInterfacesOwnThis)
{
  for(const char* method : {"apply(i: USize): this->Box[this->C] ?",
    "apply(i: USize): Ignores[this->C] val ?",
    "values(): Iterator[this->Box[this->C]]",
    "values(): Iterator[Ignores[this->C] val]"})
  {
    std::string interfaces =
      "class C\n"
      "class Box[A]\n"

      "interface Ignores[A]\n"
      "  fun foo()\n"

      "interface I\n"
      "  fun " + std::string(method) + "\n";

    std::string one = interfaces +
      "primitive P\n"
      "  fun f() =>\n"
      "    let x: I = []";

    SCOPED_TRACE(one);
    TearDown();
    SetUp();
    TEST_ERRORS_1(one.c_str(),
      "an empty array literal must specify the element type");

    TearDown();
    SetUp();
    std::string other = interfaces +
      "primitive P\n"
      "  fun f() =>\n"
      "    let x: (I | Array[U8]) = []\n"
      "    let y: (Array[U8] | I) = []";

    TEST_COMPILE(other.c_str());
  }
}


// The type of an element is the same for each capability that the `this` of the
// interface's method can have.
TEST_F(ArrayTest, InferElementTypeThatDoesntNeedTheInterfacesOwnThis)
{
  for(const char* result : {"Box[Drop[this->C]] val", "Fun[this->C]",
    "{(Drop[this->C]): U8} val", "Box[Fun[this->C]] val", "Tree[this->C]",
    "(Fun[this->C] | None)"})
  {
    for(bool values : {false, true})
    {
      std::string src =
        "class C\n"
        "class Box[A]\n"
        "type Drop[X] is None\n"
        "type Fun[X] is {(Drop[X]): U8} val\n"
        "type Tree[X] is (Array[Tree[X]] val | val->X)\n"

        "interface I\n" +
        (values ? "  fun values(): Iterator[" + std::string(result) + "]\n" :
          "  fun apply(i: USize): " + std::string(result) + " ?\n") +

        "primitive P\n"
        "  fun f() =>\n"
        "    let x: I = []";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


// The methods have to be box. `values` can't be partial, and it has to return
// an Iterator. An array fits each of these interfaces.
TEST_F(ArrayTest, InferNoElementTypeFromAMethodWithAnotherSignature)
{
  for(const char* method : {"fun ref apply(i: USize): U8 ?",
    "fun ref values(): Iterator[U8]", "fun values(): Iterator[U8] ?",
    "fun values(): LikeIterator"})
  {
    std::string src =
      "interface LikeIterator\n"
      "  fun ref has_next(): Bool\n"
      "  fun ref next(): U8 ?\n"

      "interface I\n"
      "  " + std::string(method) + "\n"

      "primitive P\n"
      "  fun f() =>\n"
      "    let x: I = []";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "an empty array literal must specify the element type");
  }
}


// `apply` and `values` give two different types.
TEST_F(ArrayTest, InferElementTypeFromTwoMethodsWithDifferentTypes)
{
  struct { const char* apply; const char* values; const char* error; } cases[] =
  {
    // The union of them is an element type that fits too.
    {"W", "H", NULL},
    // Bare types can't be in a union.
    {"@{(W): U8}", "@{(H): U8}",
      "an empty array literal must specify the element type"},
    // ponyc can't tell whether these are one type.
    {"Grow1[U8]", "Grow2[U8]",
      "can't determine the element type of this array literal"},
    // ponyc can't tell whether an array of the second type fits.
    {"Grow1[U8]", "(Grow1[U8] | Grow2[U8])",
      "can't determine the element type of this array literal"}};

  for(const auto& c : cases)
  {
    std::string src =
      "interface val W\n"
      "  fun foo(a: U8)\n"
      "interface val H\n"
      "  fun foo(b: U8)\n"
      "interface val Grow1[A]\n"
      "  fun f(): Grow1[Array[A]]\n"
      "interface val Grow2[A]\n"
      "  fun f(): Grow2[Array[A]]\n"

      "interface I\n"
      "  fun apply(i: USize): " + std::string(c.apply) + " ?\n"
      "  fun values(): Iterator[" + c.values + "]\n"

      "primitive P\n"
      "  fun f() =>\n"
      "    let x: I = []";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), c.error);
    }
  }
}


// The element type comes from Names, because Any gives none.
TEST_F(ArrayTest, InferElementTypeFromAnInterfaceAndNotFromTheElements)
{
  const char* names =
    "interface Names\n"
    "  fun apply(i: USize): (String | None) ?\n"
    "  fun values(): Iterator[String]\n"

    "primitive P\n"
    "  fun f(n: U8) =>\n";

  std::string inferred = std::string(names) +
    "    let x: (Names | Any ref) = [n]";
  TEST_ERRORS_1(inferred.c_str(),
    "array element not a subtype of specified array type");

  TearDown();
  SetUp();
  std::string written = std::string(names) +
    "    let x: (Names | Any ref) = [as U8: n]\n"
    "    let y: (Names val | Array[U8] val) = [as U8:]";
  TEST_COMPILE(written.c_str());
}


// The literal can be each of the types, and both of them give an element type.
TEST_F(ArrayTest, InferNoElementTypeFromAnInterfaceAndAnotherArray)
{
  for(const char* type : {"(Names val | Array[U8] val)",
    "(Array[U8] val | Names val)"})
  {
    std::string src =
      "interface Names\n"
      "  fun apply(i: USize): (String | None) ?\n"
      "  fun values(): Iterator[String]\n"

      "primitive P\n"
      "  fun f() =>\n"
      "    let x: " + std::string(type) + " = []";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "an empty array literal must specify the element type");
  }
}


// The Seq[U8] is the expected type of the result of `values`, not of the array.
TEST_F(ArrayTest, InferNoElementTypeForValuesFromAnArrayInterface)
{
  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: Seq[U8] = [].values()",
    "an empty array literal must specify the element type");
}


// Each tuple has its own type for the array. If the array can be an array type
// in some of them, only those tuples decide whether it needs a `recover`.
// Otherwise, all of them do.
TEST_F(ArrayTest, RecoverForTheArrayTypesInTuples)
{
  const char* alternatives[][2] = {
    {"(U8, Array[U8] val)", "(None, Any ref)"},
    // This one has an array type too, but the array can't be an Array[U16].
    {"(U8, Array[U8] val)", "(None, (Array[U16] val | Any ref))"},
    {"(U8, Array[U8] val)", "(None, (Reads[U16] val | Any ref))"},
    {"(U8, (Reads[U8] val & HasPush val))", "(None, Any ref)"},
    {"(U8, ((Reads[U8] val | PushAndRead val) & HasPush val))",
      "(None, Any ref)"},
    {"(U8, (Array[U8] val | None))", "(None, Any ref)"},
    {"(U8, Arr)", "(None, Any ref)"},
    {"(U8, A)", "(None, (Array[U16] val | Any ref))"},
    {"(U8, B)", "(None, Any ref)"},
    {"(U8, this->Array[U8] ref)", "(None, Any ref)"},
    // The array isn't a Reads[U16]. It fits the other member of the union.
    {"(U8, Array[U8] val)",
      "(None, ((Reads[U16] ref | Any ref) & HasPush ref))"},
    // A type argument for D can't be an Array[U16].
    {"(None, Any ref)", "(U8, D)"},
    // A type argument for R can be a type that isn't an Array.
    {"(U8, Array[U8] val)", "(None, (R | Any ref))"},
    // An array can't have the element type that this interface needs.
    {"(U8, Array[U8] val)", "(None, Star[(C iso^ | U8)] ref)"},
    // It can only be the Any, which needs the recover.
    {"(U8, Any val)", "(None, Array[U16] val)"}};

  for(const auto& alts : alternatives)
  {
    for(bool swapped : {false, true})
    {
      std::string src =
        "interface Reads[A]\n"
        "  fun apply(i: USize): this->A ?\n"

        "interface HasPush\n"
        "  fun ref push(value: U8)\n"

        "interface PushAndRead\n"
        "  fun ref push(value: U8)\n"
        "  fun apply(i: USize): U8 ?\n"

        "class C\n"
        "type Arr is Array[U8] val\n"

        "interface Star[T: #any*]\n"
        "  fun apply(i: USize): this->T ?\n"

        "primitive P\n"
        "  fun f[A: Array[U8] val, B: (Array[U8] val | Array[U8] iso),\n"
        "    D: ((Array[U8] val | Array[U16] val) & Array[U8] val),\n"
        "    R: Reads[U8] val](n: U8) =>\n"
        "    let x: (" + std::string(alts[swapped ? 1 : 0]) + " | " +
        alts[swapped ? 0 : 1] + ") = (n, [as U8: n])";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


// An element that can't be sent is an error in a `recover`.
TEST_F(ArrayTest, NoRecoverIfATypeInTheTuplesTakesTheArray)
{
  for(const char* type : {
    // An array is never a NotAnArray.
    "((U8, Any ref) | (None, NotAnArray val))",
    "((None, NotAnArray val) | (U8, Any ref))",
    "((U8, Reads[String ref] ref) | (None, Array[String ref] val))",
    "((None, Array[String ref] val) | (U8, Reads[String ref] ref))",
    "((U8, (Array[String ref] val | Any ref)) | (None, Bool))",
    // An array is a Reads, but not an Other.
    "((U8, Any ref) | (None, (Reads[String ref] val & Other val)))",
    // A type argument for A, B or D can be an Array[U16].
    "((U8, Any ref) | (None, A))",
    "((U8, Any ref) | (None, B))",
    "((U8, Any ref) | (None, D))"})
  {
    std::string src =
      "interface Reads[A]\n"
      "  fun apply(i: USize): this->A ?\n"

      "interface NotAnArray\n"
      "  fun apply(i: USize): this->String ref ?\n"
      "  fun other()\n"

      "interface Other\n"
      "  fun other()\n"

      "primitive P\n"
      "  fun f[A: (Array[String ref] val | Array[U16] val),\n"
      "    B: ((Array[String ref] val | Array[U16] val) &\n"
      "      Reads[(String ref | U16)] val),\n"
      "    D: (A | Array[String ref] iso)](n: U8, s: String ref)\n"
      "  =>\n"
      "    let x: " + std::string(type) + " = (n, [as String ref: s])";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// An Array[U8] can't be an Array[U16], so none of the array types counts. The
// Any ref takes the array without a `recover`, but not in a tuple with a U8.
TEST_F(ArrayTest, NoRecoverForAnArrayTypeInTuplesThatTheArrayCantBe)
{
  for(const char* type : {
    "((U8, (Array[U16] val | Any val)) | (None, Any ref))",
    "((None, Any ref) | (U8, (Array[U16] val | Any val)))"})
  {
    std::string src =
      "primitive P\n"
      "  fun f(n: U8) =>\n"
      "    let x: " + std::string(type) + " = (n, [as U8: n])";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  }
}


// [as String ref: s] can be the Array[String ref] val, but not an Array[U16].
// So it gets a `recover`, and s can't be in one, although the Any ref takes the
// array without it.
TEST_F(ArrayTest, RecoverForTheArrayTypesInTuplesNeedsSendableElements)
{
  for(const char* type : {
    "((U8, Array[String ref] val) | (None, (Array[U16] val | Any ref)))",
    "((None, (Array[U16] val | Any ref)) | (U8, Array[String ref] val))",
    "((U8, Array[String ref] val) | (None, Any ref))"})
  {
    std::string src =
      "primitive P\n"
      "  fun f(s: String ref) =>\n"
      "    let x: " + std::string(type) + " = (None, [as String ref: s])";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "array element not a subtype of specified array type");
  }
}


// ponyc can't tell whether an array of Grow1[U8] is a Seq[Grow2[U8]].
TEST_F(ArrayTest, RecoverForAnUndecidedArrayTypeInTuples)
{
  const char* header =
    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "primitive P\n"
    "  fun f(g: Grow1[U8]) =>\n";

  // The answer is the same whether or not it is one: the array needs a
  // `recover` with the Array val and with the Any val, and none with the
  // Array ref.
  for(const char* type : {
    "((U8, Seq[Grow2[U8]] val) | (None, Array[Grow1[U8]] val))",
    "((None, Array[Grow1[U8]] val) | (U8, Seq[Grow2[U8]] val))",
    "((U8, Seq[Grow2[U8]] val) | (None, Any val))",
    "((None, Any val) | (U8, Seq[Grow2[U8]] val))",
    "((U8, Seq[Grow2[U8]] val) | (None, Array[Grow1[U8]] ref))",
    "((None, Array[Grow1[U8]] ref) | (U8, Seq[Grow2[U8]] val))"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src = std::string(header) +
      "    let x: " + type + " = (None, [as Grow1[U8]: g])";
    TEST_COMPILE(src.c_str());
  }

  // It can be the Any ref as it is, but that only counts if it isn't a Seq.
  for(const char* type : {
    "((U8, Seq[Grow2[U8]] val) | (None, Any ref))",
    "((None, Any ref) | (U8, Seq[Grow2[U8]] val))",
    // Only the tuple with the Bool makes a difference.
    "((U8, (Seq[Grow2[U8]] val | Any ref)) | (Bool, Seq[Grow2[U8]] val) |\n"
      "      (None, Any ref))",
    "((Bool, Seq[Grow2[U8]] val) | (U8, (Seq[Grow2[U8]] val | Any ref)) |\n"
      "      (None, Any ref))"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src = std::string(header) +
      "    let x: " + type + " = (None, [as Grow1[U8]: g])";
    TEST_ERRORS_1(src.c_str(),
      "can't determine whether this array literal requires recovery");
  }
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

TEST_F(ArrayTest, UnionOfArraysWithGenericLambdaInsideItself)
{
  // `L[L[W]]` is a generic lambda type inside a copy of itself. The type of `z`
  // is one array if `x` and `y` have the same type. W and H are subtypes of
  // each other, but not the same type. T can't be inferred from a union of two
  // arrays.
  for(bool same : {true, false})
  {
    std::string src = std::string(
      "interface val W\n  fun area(w: U8, h: U8): U8\n"
      "interface val H\n  fun area(h: U8, w: U8): U8\n"
      "type Ph[Z] is U8\n"
      "type L[X] is {[Y](Y, U8): X}\n"
      "primitive P\n  fun f[T](x: Array[T]) => None\n"
      "class C\n  fun apply(c: Bool, x: Array[L[L[W]]], "
      "y: Array[{[Y](Y, U8): {[Z](Z, Ph[Y]): ") + (same ? "W" : "H") +
      "}}]) =>\n    let z = if c then x else y end\n    P.f(z)";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(same)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(),
        "could not infer the type arguments of 'f' from this call's arguments");
    }
  }
}

TEST_F(ArrayTest, EmptyArrayForStructsWithGenericLambdaInsideItself)
{
  // An empty array literal needs one type. Two arrays of structs only give one
  // if they are the same type. `L[L[U8]]` is a generic lambda type inside a
  // copy of itself.
  const char* prelude =
    "type Ph[Z] is U8\n"
    "type L[X] is {[Y](Y, U8): X}\n"
    "struct S[A]\n"
    "class C\n  fun apply() =>\n    let x: ";
  std::string same = std::string(prelude) +
    "(Array[S[L[L[U8]]]] | Array[S[{[Y](Y, U8): {[Z](Z, Ph[Y]): U8}}]]) = []";
  std::string different = std::string(prelude) +
    "(Array[S[L[L[U8]]]] | Array[S[{[Y](Y, U8): {[Z](Y, Ph[Y]): U8}}]]) = []";

  TEST_COMPILE(same.c_str());
  TearDown();
  SetUp();
  TEST_ERRORS_1(different.c_str(),
    "an empty array literal must specify the element type or it must be "
    "inferable from context");
}

TEST_F(ArrayTest, EmptyArrayForStructsWithAliasInGenericLambda)
{
  // V[Y] is Y val, and Y is a val, so both arrays have the same type.
  const char* src =
    "type V[X] is X val\n"
    "struct S[A]\n"
    "class C\n  fun apply() =>\n    let x: "
    "(Array[S[{[Y: Any val](V[Y])}]] | Array[S[{[Y: Any val](Y)}]]) = []";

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
    "    t: S[I2], b: @{(I1): U8}) =>\n    let x: ";

  const char* valid[] =
  {
    "(Array[I1] | Array[I2]) = []",
    "(Array[I1] | Array[I2]) = [P]",
    "(Array[I2] | Array[I1]) = [P; i]",
    "(Array[I1] | Array[(I1 | None)] | Array[I2]) = [P]",
    "(Array[I1] | Array[(I1 | None)] | Array[I2]) = [P; None]",
    "(Array[I1] | Array[I2] | Array[(I1 | I2)]) = [i; u]",
    "(Iterator[I1] | Iterator[I2]) = [P].values()",
    "(Array[T1] | Array[T2]) = [{(x) => x.f(7, 9) }]",
    "(Array[T2] | Array[T1]) = [{(x) => x.f(7, 9) }]",
    // One tuple takes the place of these two in a union.
    "(Array[(I1, U8)] | Array[(I2, U8)]) = [(P, 3)]",
    "(Array[(I2, U8)] | Array[(I1, U8)]) = [(P, 3)]",
    "(Array[S[I1]] | Array[S[I2]] | Array[U8]) = [U8(1)]",
    // For non-empty literals with multiple uncombinable equivalent struct or
    // bare-function candidates, the compiler types the literal from its
    // elements.
    "(Array[S[I1]] | Array[S[I2]]) = [s]",
    "(Array[S[I2]] | Array[S[I1]]) = [s]",
    "(Array[@{(I1): U8}] | Array[@{(I2): U8}]) = [b]",
    "(Array[@{(I2): U8}] | Array[@{(I1): U8}]) = [b]"
  };

  for(auto& local : valid)
  {
    std::string src = std::string(prelude) + local;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  const char* empty_uncombinable[] =
  {
    "(Array[S[I1]] | Array[S[I2]]) = []",
    "(Array[S[I2]] | Array[S[I1]]) = []",
    "(Array[@{(I1): U8}] | Array[@{(I2): U8}]) = []",
    "(Array[@{(I2): U8}] | Array[@{(I1): U8}]) = []"
  };

  for(auto& local : empty_uncombinable)
  {
    std::string src = std::string(prelude) + local;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "an empty array literal must specify the element type or it must be "
      "inferable from context");
  }

  const char* mixed_structs[] =
  {
    "(Array[S[I1]] | Array[S[I2]]) = [s; t]",
    "(Array[S[I2]] | Array[S[I1]]) = [s; t]"
  };

  for(auto& local : mixed_structs)
  {
    std::string src = std::string(prelude) + local;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "a struct can't be a member of a union type");
  }

  const char* bare_literal_fallback[] =
  {
    "(Array[@{(I1): U8}] | Array[@{(I2): U8}]) = [@{(y: I1): U8 => 1 }]",
    "(Array[@{(I2): U8}] | Array[@{(I1): U8}]) = [@{(y: I1): U8 => 1 }]"
  };

  for(auto& local : bare_literal_fallback)
  {
    std::string src = std::string(prelude) + local;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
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
  TEST_ERRORS_1(elements.c_str(),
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

TEST_F(ArrayTest, UnionAntecedentEnforcesImplicitRecoverIso)
{
  const char* cross_actor_send =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Other\n"
    "  be steal(xs: (Array[Holder ref] iso | Array[U32] iso)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Other.steal([h])\n"
    "    h.n = 42";
  DO(test_expected_error_with_frame(cross_actor_send, "expr",
    "argument not assignable to parameter",
    "argument type is Array[Holder tag] iso^"));

  for(const char* cap : {"val", "iso", "trn"})
  {
    SCOPED_TRACE(cap);
    TearDown();
    SetUp();
    std::string src = std::string(
      "class Holder\n"
      "  var n: U8 = 0\n"
      "primitive Foo\n"
      "  fun take(xs: (Array[U8] ") + cap + " | Array[U32] " + cap + ")) =>\n"
      "    None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let h: Holder ref = Holder\n"
      "    Foo.take([h.n = 1; U8(2)])";
    TEST_ERRORS_2(src.c_str(),
      "can't assign to field of non-sendable object inside of a recover "
      "expression",
      "left side must be something that can be assigned to");
  }

  TearDown();
  SetUp();
  const char* hetero_mutation =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive Foo\n"
    "  fun take(xs: (Array[U8] val | Array[U32] iso)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Foo.take([h.n = 1; U8(2)])";
  TEST_ERRORS_2(hetero_mutation,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");

  TearDown();
  SetUp();
  const char* consume_ref =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Other\n"
    "  be steal(xs: (Array[Holder ref] iso | Array[U32] iso)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Other.steal([consume h])";
  TEST_ERRORS_1(consume_ref, "argument not assignable to parameter");

  TearDown();
  SetUp();
  const char* consume_iso =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Other\n"
    "  be steal(xs: (Array[Holder ref] iso | Array[U32] iso)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = recover Holder end\n"
    "    Other.steal([consume h])";
  TEST_COMPILE(consume_iso);

  TearDown();
  SetUp();
  const char* nested_ref =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Other\n"
    "  be steal(xs: (Array[Array[Holder ref] ref] iso | Array[U32] iso)) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Other.steal([[h]])\n"
    "    h.n = 42";
  TEST_ERRORS_1(nested_ref, "argument not assignable to parameter");

  // `[h]` still needs an inner `recover iso` for `xs` even though `h` is local
  // to the outer `recover`.
  TearDown();
  SetUp();
  const char* inner_local_in_recover =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: U8 = recover val\n"
    "      let h: Holder ref = Holder\n"
    "      let xs: (Array[Holder ref] iso | Array[U32] iso) = [h]\n"
    "      h.n = 1\n"
    "      U8(0)\n"
    "    end";
  DO(test_expected_error_with_frame(inner_local_in_recover, "expr",
    "right side must be a subtype of left side",
    "Array[Holder tag] iso^"));

  TearDown();
  SetUp();
  const char* explicit_recover_local =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let xs: (Array[Holder ref] iso | Array[U32] iso) =\n"
    "      recover iso let h: Holder ref = Holder; [h] end";
  TEST_COMPILE(explicit_recover_local);

  TearDown();
  SetUp();
  const char* alias_union =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "type U is (Array[Holder ref] iso | Array[U32] iso)\n"
    "actor Other\n"
    "  be steal(xs: U) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Other.steal([h])";
  TEST_ERRORS_1(alias_union, "argument not assignable to parameter");

  TearDown();
  SetUp();
  const char* interface_union =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Other\n"
    "  be steal(xs: (Seq[Holder ref] iso | Seq[U32] iso)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Other.steal([h])";
  TEST_ERRORS_1(interface_union, "argument not assignable to parameter");

  TearDown();
  SetUp();
  const char* valid_recovered_unions =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "interface val Showable\n"
    "  fun box show(): U8\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val | Array[U32] val) = [U8(1); U8(2)]\n"
    "    let b: (Array[Holder tag] val | Array[U32] val) = [h]\n"
    "    let c: (Seq[U8] val | Seq[U32] val) = [U8(1)]\n"
    "    let d: (Array[U8] val | Array[String] val) = [1; 2]\n"
    "    let e: (Array[U8] val | Array[U32] iso) = [U8(1)]\n"
    "    let f: (Array[U8] val | (Seq[U32] val & Showable val)) = [U8(1)]";
  TEST_COMPILE(valid_recovered_unions);

  // Untyped numeric literals inside an implicitly recovered union array
  // literal compile when nested inside an explicit or implicit outer `recover`.
  TearDown();
  SetUp();
  const char* numeric_array_in_outer_recover =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "  new ref create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let xs: Array[(Array[U8] val | Array[String] val)] val = [[1; 2]]\n"
    "    let r: U8 = recover val\n"
    "      let a: (Array[U8] val | Array[String] val) = [1; 2]\n"
    "      let b: (Array[(U8 | Holder ref)] val | Array[String] val) =\n"
    "        [1; Holder]\n"
    "      U8(0)\n"
    "    end";
  TEST_COMPILE(numeric_array_in_outer_recover);

  // When every `Array`-compatible branch requires recovery, the compiler
  // implicitly recovers the literal even when a branch is a `val` interface
  // without `apply` or `values` (such as `HasPush[U64] val`).
  TearDown();
  SetUp();
  const char* val_interface_union_recovers =
    "interface val HasPush[A]\n"
    "  fun ref push(value: A)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[U8] val | Array[U32] val | HasPush[U64] val) = [U8(1)]\n"
    "    let b: (Array[U8] val | Array[U32] val | HasPush[U64] val) =\n"
    "      [as U64: 1]";
  TEST_COMPILE(val_interface_union_recovers);

  // `HasPush[U64]` gives no element type, so a literal that only fits it isn't
  // recovered.
  TearDown();
  SetUp();
  const char* no_element_type_from_push =
    "interface val HasPush[A]\n"
    "  fun ref push(value: A)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[U8] val | Array[U32] val | HasPush[U64] val) = [U64(1)]";
  TEST_ERRORS_1(no_element_type_from_push,
    "this array literal needs a recover to be");

  TearDown();
  SetUp();
  const char* val_interface_union_rejects_mutation =
    "interface val HasPush[A]\n"
    "  fun ref push(value: A)\n"
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val | Array[U32] val | HasPush[U64] val) =\n"
    "      [(h.n = 1; U8(2))]";
  TEST_ERRORS_2(val_interface_union_rejects_mutation,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");

  // Aliased `iso!` (`tag`) accepts `Array[Holder ref] ref` without recovery,
  // while ephemeral `iso^` return types require recovery.
  TearDown();
  SetUp();
  const char* aliased_iso_accepts_ref =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive EphemeralCheck\n"
    "  fun ret_iso_eph(): (Array[U8] iso^ | Array[U32] iso^) => [U8(1)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[Holder ref] iso! | Array[U32] iso!) = [h]";
  TEST_COMPILE(aliased_iso_accepts_ref);

  TearDown();
  SetUp();
  const char* ephemeral_iso_union_rejects_mutation =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive EphemeralCheck\n"
    "  fun ret_iso_eph(h: Holder ref): (Array[U8] iso^ | Array[U32] iso^) =>\n"
    "    [(h.n = 1; U8(2))]";
  TEST_ERRORS_2(ephemeral_iso_union_rejects_mutation,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");

  TearDown();
  SetUp();
  const char* isect_still_rejects_ref =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "interface val Showable\n"
    "  fun box show(): U8\n"
    "actor Other\n"
    "  be steal(xs: (Array[Holder ref] iso |\n"
    "    (Seq[U32] val & Showable val))) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Other.steal([h])";
  DO(test_expected_error_with_frame(isect_still_rejects_ref, "expr",
    "argument not assignable to parameter",
    "argument type is Array[Holder tag] iso^"));

  // After a failed deferred literal coercion inside an implicit `recover iso`,
  // the compiler type-checks following statements in the outer frame.
  TearDown();
  SetUp();
  const char* ambiguous_union =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val | Array[U32] val) = [1; 2]\n"
    "    h.n = 1";
  TEST_ERRORS_1(ambiguous_union, "Multiple possible types for literal");

  TearDown();
  SetUp();
  const char* ctor_early_union =
    "primitive Mask\n"
    "  fun op_and(v: U8): U8 => v\n"
    "class Gallery\n"
    "  fun ref mix(xs: (Array[U8] val | Array[U32] val)) => None\n"
    "primitive Galleries\n"
    "  fun of(p: Paint ref): Gallery => Gallery\n"
    "class Paint\n"
    "  var code: U8\n"
    "  new create(mask: Mask, flag: Bool, other: Paint ref) =>\n"
    "    Galleries.of(if flag then this else other end)\n"
    "      .mix([mask and (code = 1; U8(2))])";
  TEST_ERRORS_1(ctor_early_union,
    "can't assign to field of non-sendable object inside of a recover "
    "expression");
}

TEST_F(ArrayTest, MixedCapabilityUnionRecoversIfElementTypeNeedsIt)
{
  const char* ref_branch_ok =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[Holder ref] ref | Array[U32] iso) = [h]";
  TEST_COMPILE(ref_branch_ok);

  // The compiler keeps `[s]` outside `recover` when another union branch
  // accepts `Array[Super ref] ref`, even though `Sub ref` is more specific
  // than `Super ref`.
  TearDown();
  SetUp();
  const char* supertype_ref_branch_ok =
    "trait ref Super\n"
    "class ref Sub is Super\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: Super ref = Sub\n"
    "    let a: (Array[Sub ref] val | Array[Super ref] ref |\n"
    "      Array[U32] val) = [s]";
  TEST_COMPILE(supertype_ref_branch_ok);

  // `[h]` fits the `ref` interface as it is, so it gets no `recover`.
  TearDown();
  SetUp();
  const char* ref_interface_branch_ok =
    "interface ref HasPush[A]\n"
    "  fun ref push(value: A)\n"
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val | Array[U32] val | HasPush[Holder ref] ref) =\n"
    "      [h]";
  TEST_COMPILE(ref_interface_branch_ok);

  TearDown();
  SetUp();
  const char* mixed_iso_ref_leak =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive Foo\n"
    "  fun take(xs: (Array[Holder ref] iso | Array[U32] ref)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Foo.take([h])";
  TEST_ERRORS_1(mixed_iso_ref_leak,
    "array element not a subtype of specified array type");

  TearDown();
  SetUp();
  const char* mixed_iso_mutation =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive Foo\n"
    "  fun take(xs: (Array[U8] ref | Array[U32] iso)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    Foo.take([(h.n = 1; U32(2))])";
  TEST_ERRORS_2(mixed_iso_mutation,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");

  TearDown();
  SetUp();
  const char* mixed_iso_recovered =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[Holder ref] ref | Array[U32] iso) = [U32(1)]";
  TEST_COMPILE(mixed_iso_recovered);

  TearDown();
  SetUp();
  const char* mixed_iso_explicit =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[Holder ref] ref | Array[U32] iso) =\n"
    "      recover iso [U32(1)] end\n"
    "    let b: (Array[Holder ref] ref | Array[U32] iso) = [as U32: U32(1)]";
  TEST_COMPILE(mixed_iso_explicit);
}

TEST_F(ArrayTest, ValuesReceiverUnionDoesNotImplicitlyRecover)
{
  // `Array[Holder ref] iso | Array[U32] iso` is on the `.values()` target, not
  // `[h]`; `ponyc` must not implicitly recover `[h]` for it.
  const char* values_iterator_union =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let it: (Iterator[Holder ref] | Iterator[U32] |\n"
    "      Array[Holder ref] iso | Array[U32] iso) = [h].values()";
  TEST_COMPILE(values_iterator_union);
}

TEST_F(ArrayTest, UnionAntecedentRecoveryClassification)
{
  // Traits, non-`Array` interfaces, and interfaces with incompatible method
  // arity, type-parameter count, kind, receiver capability, partiality,
  // parameter/return types, or active `iftype` specializations cannot accept
  // an `Array`, so the compiler still implicitly recovers the literal for the
  // `val` branches.
  const char* non_array_branches_recover =
    "trait ref MyTrait\n"
    "interface ref Showable\n"
    "  fun box show(): U8\n"
    "interface ref BadPushArity\n"
    "  fun ref push()\n"
    "interface ref BadPushTP\n"
    "  fun ref push[X](value: U8)\n"
    "interface ref BadPushCap\n"
    "  fun box push(value: U8)\n"
    "interface ref BadPushKind\n"
    "  new ref push(value: U8)\n"
    "interface ref BadCreateCap\n"
    "  new iso create(len: USize)\n"
    "interface ref BadBePush\n"
    "  be push(value: U8)\n"
    "interface ref BadBeOther\n"
    "  be ping()\n"
    "interface ref BadApplyTotal\n"
    "  fun box apply(i: USize): U8\n"
    "interface ref StringLookup\n"
    "  fun box apply(key: String): U8 ?\n"
    "interface ref StringPush\n"
    "  fun ref push(value: U8): String\n"
    "interface ref MapLike[K, V]\n"
    "  fun box apply(key: K): this->V ?\n"
    "interface ref GuardedPushStrict[A]\n"
    "  fun ref push(value: A)\n"
    "  fun box push(value: A) iftype A <: U8\n"
    "interface ref GuardedMethodGroup[A]\n"
    "  fun box show(): U8\n"
    "  fun box show(): U8 iftype A <: U8\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[U8] val | Array[U32] val | MyTrait ref) = [U8(1)]\n"
    "    let b: (Array[U8] val | Array[U32] val | Showable ref) = [U8(1)]\n"
    "    let c: (Array[U8] val | Array[U32] val | BadPushArity ref) = [U8(1)]\n"
    "    let d: (Array[U8] val | Array[U32] val | BadPushTP ref) = [U8(1)]\n"
    "    let e: (Array[U8] val | Array[U32] val | BadPushCap ref) = [U8(1)]\n"
    "    let f: (Array[U8] val | Array[U32] val | BadPushKind ref) = [U8(1)]\n"
    "    let g: (Array[U8] val | Array[U32] val | BadCreateCap ref) = [U8(1)]\n"
    "    let h: (Array[U8] val | Array[U32] val | BadBePush ref) = [U8(1)]\n"
    "    let i: (Array[U8] val | Array[U32] val | BadBeOther ref) = [U8(1)]\n"
    "    let j: (Array[U8] val | Array[U32] val | BadApplyTotal ref) =\n"
    "      [U8(1)]\n"
    "    let k: (Array[U8] val | Array[U32] val | {(String): U8 ?} ref) =\n"
    "      [U8(1)]\n"
    "    let l: (Array[U8] val | Array[U32] val | StringLookup ref) = [U8(1)]\n"
    "    let m: (Array[U8] val | Array[U32] val | StringPush ref) = [U8(1)]\n"
    "    let n: (Array[U8] val | Array[U32] val | MapLike[String, U8] ref) =\n"
    "      [U8(1)]\n"
    "    let o: (Array[U8] val | Array[U32] val |\n"
    "      GuardedPushStrict[U8] ref) = [U8(1)]\n"
    "    let p: (Array[U8] val | Array[U32] val |\n"
    "      GuardedMethodGroup[String] ref) = [U8(1)]";
  TEST_COMPILE(non_array_branches_recover);

  // `[h]` fits compatible `ref` interfaces as it is, so it gets no `recover`
  // (contravariant `fun` receiver cap, covariant `new` cap, total `Array`
  // method matching a partial interface method, and active compatible `iftype`
  // specializations).
  TearDown();
  SetUp();
  const char* compatible_ref_interfaces =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "interface ref RefApply\n"
    "  fun ref apply(i: USize): Holder box ?\n"
    "interface ref PartialPush[A]\n"
    "  fun ref push(value: A) ?\n"
    "interface ref BoxCreate\n"
    "  new box create(len: USize)\n"
    "interface ref GuardedPushOk[A]\n"
    "  fun box push(value: A)\n"
    "  fun ref push(value: A) iftype A <: Holder ref\n"
    "interface ref GuardedPushGroup[A]\n"
    "  fun ref push(value: A)\n"
    "  fun ref push(value: A) iftype A <: U8\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val | Array[U32] val | RefApply ref) = [h]\n"
    "    let b: (Array[U8] val | Array[U32] val |\n"
    "      PartialPush[Holder ref] ref) = [h]\n"
    "    let c: (Array[U8] val | Array[U32] val | BoxCreate ref) = [h]\n"
    "    let d: (Array[U8] val | Array[U32] val |\n"
    "      GuardedPushOk[Holder ref] ref) = [h]\n"
    "    let e: (Array[U8] val | Array[U32] val |\n"
    "      GuardedPushGroup[Holder ref] ref) = [h]";
  TEST_COMPILE(compatible_ref_interfaces);

  // The compiler skips implicit recovery when every member of an intersection
  // accepts `Array[...] ref`. It implicitly recovers the literal when an
  // intersection cannot be satisfied by any `Array` or has only `val` members.
  TearDown();
  SetUp();
  const char* intersection_branches =
    "interface box ReadSeq[A]\n"
    "  fun box apply(i: USize): this->A ?\n"
    "trait ref HasA\n"
    "trait ref HasB\n"
    "class ref HasAB is (HasA & HasB)\n"
    "trait ref MyTrait\n"
    "class Holder\n"
    "  var n: U8 = 0\n"
    "interface ref HasPush[A]\n"
    "  fun ref push(value: A)\n"
    "interface ref EmptyIface\n"
    "interface ref StringLookup\n"
    "  fun box apply(key: String): U8 ?\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ab: HasAB ref = HasAB\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val |\n"
    "      (ReadSeq[HasA ref] box & ReadSeq[HasB ref] box)) = [ab]\n"
    "    let b: (Array[U8] val | Array[U32] val |\n"
    "      (ReadSeq[Any box] ref & HasPush[Holder ref] ref)) = [h]\n"
    "    let c: (Array[U8] val | Array[U32] val |\n"
    "      (HasPush[Holder ref] ref & EmptyIface ref)) = [h]\n"
    "    let d: (Array[U8] val | Array[U32] val |\n"
    "      (Seq[Holder ref] ref & MyTrait ref)) = [U8(1)]\n"
    "    let e: (Array[U8] val | (Seq[U32] val & HasPush[U32] val)) =\n"
    "      [U32(1)]\n"
    "    let f: (Array[U8] val | Array[U32] val |\n"
    "      (HasPush[Holder ref] ref & StringLookup ref)) = [U8(1)]";
  TEST_COMPILE(intersection_branches);

  // A covariant `ref` branch whose element type cannot be consumed still
  // accepts `Array[Holder ref] ref` without recovery.
  TearDown();
  SetUp();
  const char* unconsumable_covariant_ref_branch =
    "interface box ReadSeq[A: #any*]\n"
    "  fun box apply(i: USize): this->A ?\n"
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val | Array[U32] val |\n"
    "      ReadSeq[(String iso^ | Holder ref)] ref) = [h]";
  TEST_COMPILE(unconsumable_covariant_ref_branch);

  // The compiler uses a type parameter branch's lower bound to check
  // recovery, including union/intersection lower bounds, capability sets, and
  // aliased `iso`/`trn` type parameters.
  TearDown();
  SetUp();
  const char* typeparam_branches =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "interface ref HasPush[A]\n"
    "  fun ref push(value: A)\n"
    "type ArrU8Pair is (Array[U8] ref | Array[U8] box)\n"
    "type ArrU32Pair is (Array[U32] ref | Array[U32] box)\n"
    "primitive GenericCheck\n"
    "  fun unconstrained[T](): (Array[U8] val | Array[U32] val | T) =>\n"
    "    [U8(1)]\n"
    "  fun ref_bound[T: Array[Holder ref] ref](h: Holder ref):\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [h]\n"
    "  fun val_bound[T: Array[U8] val, U: Array[U32] val](): (T | U) =>\n"
    "    [U8(1)]\n"
    "  fun mixed_union_bound[T: (Array[Holder ref] ref | String ref)]():\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun union_ref_bound[T: (Array[Holder ref] ref |\n"
    "    Array[Holder ref] box)](h: Holder ref):\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [h]\n"
    "  fun union_val_bound[T: (Array[U8] val | Array[U8] iso),\n"
    "    U: (Array[U32] val | Array[U32] iso)](): (T | U)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun distinct_array_union_bound[T: (Array[U8] ref | Array[U32] ref)]():\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun nested_alias_union_bound[T: (ArrU8Pair | ArrU32Pair)]():\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun union_of_isect_bound[T: ((Array[U8] #read & HasPush[U8] ref) |\n"
    "    (Array[U32] #read & HasPush[U32] ref))]():\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun isect_second_member_ref[X: Any ref,\n"
    "    T: ((Array[X] ref & Array[Holder ref] ref) |\n"
    "      (Seq[X] ref & Array[Holder ref] ref))]\n"
    "    (h: Holder ref): (T | Array[U8] val)\n"
    "  =>\n"
    "    [h]\n"
    "  fun isect_second_member_val[X: Any val,\n"
    "    T: ((Array[X] val & Array[U32] val) |\n"
    "      (Seq[X] val & Array[U32] val))](): T\n"
    "  =>\n"
    "    [U32(1)]\n"
    "  fun iface_in_union_bound[T: (Array[Holder ref] ref |\n"
    "    Seq[Holder ref] ref)](): (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun tp_in_union_bound[U: Array[Holder ref] ref,\n"
    "    T: (U | Array[Holder ref] ref)]():\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun isect_union_bound[T: (Array[Holder ref] ref &\n"
    "    (Seq[Holder ref] ref | String ref))](h: Holder ref):\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [h]\n"
    "  fun known_isect_fallback[U: Array[Holder ref] ref,\n"
    "    T: (U & (Seq[Holder ref] ref | String ref))](h: Holder ref):\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [h]\n"
    "  fun aliased_iso_bound[A: Array[U8] iso, B: Array[U32] iso]():\n"
    "    (A! | B!)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun aliased_trn_bound[A: Array[U8] trn, B: Array[U32] trn]():\n"
    "    (A! | B!)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun capset_read[A: Array[U8] #read, B: Array[U32] #read](): (A | B) =>\n"
    "    [U8(1)]\n"
    "  fun capset_send[A: Array[U8] #send, B: Array[U32] #send](): (A | B) =>\n"
    "    [U8(1)]\n"
    "  fun capset_alias[A: Array[U8] #alias, B: Array[U32] #alias]():\n"
    "    (A | B)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun capset_any[A: Array[U8] #any, B: Array[U32] #any](): (A | B) =>\n"
    "    [U8(1)]";
  TEST_COMPILE(typeparam_branches);

  // The compiler enforces recover-block rules on elements for a
  // `val`-constrained or `#read`-constrained type parameter union.
  TearDown();
  SetUp();
  const char* typeparam_val_rejects_mutation =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive GenericCheck\n"
    "  fun val_bound[T: Array[U8] val, U: Array[U32] val](h: Holder ref):\n"
    "    (T | U)\n"
    "  =>\n"
    "    [(h.n = 1; U8(2))]";
  TEST_ERRORS_2(typeparam_val_rejects_mutation,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");

  TearDown();
  SetUp();
  const char* typeparam_capset_read_rejects_ref =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive GenericCheck\n"
    "  fun capset_read[A: Array[Holder ref] #read, B: Array[U32] #read]\n"
    "    (h: Holder ref): (A | B)\n"
    "  =>\n"
    "    [h]";
  DO(test_expected_error_with_frame(typeparam_capset_read_rejects_ref, "expr",
    "function body isn't the result type",
    "body type: Array[Holder tag] iso^"));

  // The compiler resolves active `iftype` and method-guard narrowings on the
  // antecedent before checking recovery.
  TearDown();
  SetUp();
  const char* iftype_narrowed_branches =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive NarrowCheck\n"
    "  fun early_ret[T](h: Holder ref):\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    iftype T <: Array[Holder ref] ref then\n"
    "      return [h]\n"
    "    end\n"
    "    [U8(1)]\n"
    "  fun tail_iftype[T](h: Holder ref):\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    iftype T <: Array[Holder ref] ref then\n"
    "      [h]\n"
    "    else\n"
    "      [U8(1)]\n"
    "    end\n"
    "  fun guarded[T](h: Holder ref):\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun guarded[T](h: Holder ref):\n"
    "    (Array[U8] val | Array[U32] val | T)\n"
    "    iftype T <: Array[Holder ref] ref\n"
    "  =>\n"
    "    [h]";
  TEST_COMPILE(iftype_narrowed_branches);

  // The compiler reports an error for invalid assignment targets inside an
  // `iftype` body instead of crashing when narrowing the antecedent.
  TearDown();
  SetUp();
  const char* iftype_invalid_lhs_literal =
    "primitive NarrowInvalidLhs\n"
    "  fun lit[T]() =>\n"
    "    iftype T <: U8 then\n"
    "      1 = [U8(1)]\n"
    "    end";
  TEST_ERRORS_1(iftype_invalid_lhs_literal,
    "left side must be something that can be assigned to");

  TearDown();
  SetUp();
  const char* iftype_invalid_lhs_error =
    "primitive NarrowInvalidErrorLhs\n"
    "  fun err[T]() ? =>\n"
    "    iftype T <: U8 then\n"
    "      (error) = [U8(1)]\n"
    "    end";
  TEST_ERRORS_1(iftype_invalid_lhs_error,
    "left side must be something that can be assigned to");

  // The compiler uses a viewpoint-adapted branch's lower bound.
  TearDown();
  SetUp();
  const char* arrow_branches =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "class Viewer\n"
    "  fun box box_needs_recover():\n"
    "    (this->Array[U8] ref | this->Array[U32] ref)\n"
    "  =>\n"
    "    [U8(1)]\n"
    "  fun box tag_accepts_ref(h: Holder ref):\n"
    "    (Array[U8] val | this->Array[Holder ref] tag)\n"
    "  =>\n"
    "    [h]\n"
    "  fun ref param_arrow_accepts_ref[A: Holder ref](h: Holder ref):\n"
    "    (A->Array[Holder ref] ref | Array[U32] val)\n"
    "  =>\n"
    "    [h]";
  TEST_COMPILE(arrow_branches);

  // The compiler unfolds type alias branches before checking recovery.
  TearDown();
  SetUp();
  const char* alias_branches =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "type ValPair is (Array[U8] val | Array[U32] val)\n"
    "type RefHolders is Array[Holder ref] ref\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: ValPair = [U8(1)]\n"
    "    let b: (ValPair | RefHolders) = [h]";
  TEST_COMPILE(alias_branches);
}

TEST_F(ArrayTest, IndeterminateRecoverReportsError)
{
  const char* header =
    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "interface ref HasPush[A]\n"
    "  fun ref push(value: A)\n";

  // Report an error for an explicit `as` literal when the recursion-divergence
  // guard stops the capability-ignored subtype check.
  std::string explicit_ignore_stopped = std::string(header) +
    "primitive P\n"
    "  fun test(g1: Grow1[U8]) =>\n"
    "    let xs: Seq[Grow2[U8]] val = [as Grow1[U8]: g1]";
  TEST_ERRORS_1(explicit_ignore_stopped.c_str(),
    "can't determine whether this array literal requires recovery: "
    "a check of its types stopped before it decided");

  // Report an error for an explicit `as` literal when the recursion-divergence
  // guard stops the capability-checked subtype check while the
  // capability-ignored check succeeds.
  TearDown();
  SetUp();
  std::string explicit_sub_stopped = std::string(header) +
    "primitive P\n"
    "  fun test(g1: Grow1[U8]) =>\n"
    "    let xs: (Array[Grow1[U8]] val | HasPush[Grow2[U8]] ref) =\n"
    "      [as Grow1[U8]: g1]";
  TEST_ERRORS_1(explicit_sub_stopped.c_str(),
    "can't determine whether this array literal requires recovery: "
    "a check of its types stopped before it decided");

  // When every branch requires recovery, the compiler wraps the literal before
  // visiting elements even if another branch involves recursive interfaces.
  for(const char* target : {
    "((Seq[Grow1[U8]] val & HasPush[Grow2[U8]] val) | Array[U32] val)",
    "(Array[U32] val | (Seq[Grow1[U8]] val & HasPush[Grow2[U8]] val))"})
  {
    SCOPED_TRACE(target);
    TearDown();
    SetUp();
    std::string ok_src = std::string(header) +
      "primitive P\n"
      "  fun test() =>\n"
      "    let xs: " + target + " = [U32(1)]";
    TEST_COMPILE(ok_src.c_str());
  }

  // Whatever the order of the union, `[U32(1)]` fits the `ref` branch, and
  // ponyc can't tell whether `[g1]` needs a `recover`.
  for(const char* target : {
    "((Seq[Grow1[U8]] val & HasPush[Grow2[U8]] val) | Array[U32] ref)",
    "(Array[U32] ref | (Seq[Grow1[U8]] val & HasPush[Grow2[U8]] val))"})
  {
    SCOPED_TRACE(target);
    TearDown();
    SetUp();
    std::string ok_src = std::string(header) +
      "primitive P\n"
      "  fun test() =>\n"
      "    let xs: " + target + " = [U32(1)]";
    TEST_COMPILE(ok_src.c_str());

    TearDown();
    SetUp();
    std::string err_src = std::string(header) +
      "primitive P\n"
      "  fun test(g1: Grow1[U8]) =>\n"
      "    let xs: " + target + " = [g1]";
    TEST_ERRORS_1(err_src.c_str(),
      "can't determine whether this array literal requires recovery: "
      "a check of its types stopped before it decided");
  }
}

TEST_F(ArrayTest, InferElementTypeDropsGenericEphemeralCandidates)
{
  const char* src =
    "interface I[T: #any*]\n"
    "  fun apply(i: USize): this->T ?\n"
    "primitive P\n"
    "  fun apply_ephemeral() =>\n"
    "    let a: (I[String iso^] | Array[U8]) = []\n"
    "    let b: (Array[U8] | I[String iso^]) = []\n"
    "    let c: (I[String trn^] | Array[U8]) = []\n"
    "    let d: (Array[U8] | I[String trn^]) = []\n"
    "  fun send_eph[A: Any #send]() =>\n"
    "    let it1: (Iterator[A^] | Iterator[U8]) = [].values()\n"
    "    let it2: (Iterator[U8] | Iterator[A^]) = [].values()\n"
    "    let it3: (Iterator[A^] | Iterator[U8]) = [1].values()\n"
    "  fun send_star[A: Any #send*]() =>\n"
    "    let a: (I[A] | Array[U8]) = []\n"
    "    let b: (Array[U8] | I[A]) = []\n"
    "  fun any_star[A: Any #any*]() =>\n"
    "    let a: (I[A] | Array[U8]) = []\n"
    "    let b: (Array[U8] | I[A]) = []\n"
    "  fun fallback_supertype() =>\n"
    "    let it: (Iterator[String iso^] | Any ref) =\n"
    "      [recover iso String end].values()";

  TEST_COMPILE(src);

  TearDown();
  SetUp();
  const char* sole_generic_eph =
    "primitive P\n"
    "  fun send_eph[A: Any #send]() =>\n"
    "    let it: Iterator[A^] = [].values()";

  TEST_ERRORS_1(sole_generic_eph,
    "an empty array literal must specify the element type or it must be "
    "inferable from context");
}

TEST_F(ArrayTest, InferElementTypeFiltersTypedElementsBeforeSupertypeElimination)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let a: (Array[U8] | Array[(U8 | None)]) = [U8(1); None]\n"
    "    let b: (Array[(U8 | None)] | Array[U8]) = [U8(1); None]\n"
    "    let c: (Array[U8] | Array[(U8 | U16)]) = [1]\n"
    "    let d: (Array[U8] | Array[(U8 | U16)]) = [U8(1); 2]\n"
    "    let e: (Array[U8] | Array[(U8 | U16)]) = [U16(1)]\n"
    "    let f: (Array[U8] val | Array[(U8 | None)] ref) = [1; 2]\n"
    "    let f2: (Array[F32] val | Array[(F32 | None)] ref) = [1.0; 2.0]\n"
    "    let f3: (Array[I8] val | Array[(I8 | None)] ref) = [-1]\n"
    "    let f4: (Array[U8] val | Array[(U8 | None)] ref) = [1 + 2]\n"
    "    let f5: (Array[U8] val | Array[(U8 | None)] ref) = [(1); 2]\n"
    "    let f6: (Array[(U8, U8)] val | Array[((U8, U8) | None)] ref) =\n"
    "      [(1, 2)]\n"
    "    let g: (Array[U8] val | Array[(U8 | None)] ref) = [U8(1); None]\n"
    "    let h1: (Array[U8] | Array[Any val]) = []\n"
    "    let h2: (Array[Any val] | Array[U8]) = []\n"
    "    let h3: (Iterator[U8] | Iterator[(U8 | None)]) = [].values()\n"
    "    let h4: (Iterator[(U8 | None)] | Iterator[U8]) = [].values()";

  TEST_COMPILE(src);

  // `U8` is the element type, so the literal needs a `recover`. The sequence
  // isn't safe in it.
  TearDown();
  SetUp();
  const char* side_effect_lit =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val | Array[(U8 | None)] ref) = [(h.n = 1; 1)]";

  TEST_ERRORS_2(side_effect_lit,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(ArrayTest, InferElementTypeContinuesPastLiteralsAndDeferredElements)
{
  const char* src =
    "primitive P\n"
    "  fun apply(c: Bool) =>\n"
    "    let a: (Array[U8] | Array[U16]) = [1; U16(2)]\n"
    "    let b: (Array[U8] | Array[U16]) = [U16(2); 1]\n"
    "    let a2: (Array[F32] | Array[F64]) = [1.0; F64(2.0)]\n"
    "    let a3: (Array[U16] | Array[U8]) = [1 + 2; U8(3)]\n"
    "    let d: (Array[U8] | Array[(U8 | None)]) = [1; None]\n"
    "    let e: (Array[(U8, U8)] | Array[(U16, U16)]) =\n"
    "      [(1, 2); (U16(3), U16(4))]\n"
    "    let f: (Array[U8] | Array[U16]) =\n"
    "      [if c then 1 else 2 end; U16(3)]\n"
    "    let g: (Array[Array[U8]] | Array[Array[U16]]) = [[]; [as U16: 1]]\n"
    "    let h: (Array[Array[U8]] | Array[Array[U16]]) = [[as U16: 1]; []]\n"
    "    let k: (Array[{(U8): U8} val] | Array[{(U16): U16} val]) =\n"
    "      [{(x) => x }; {(x: U16): U16 => x }]";

  TEST_COMPILE(src);

  TearDown();
  SetUp();
  const char* jumps_away =
    "primitive P\n"
    "  fun apply() ? =>\n"
    "    let a: (Array[U8] | Array[U16]) = [U16(1); (error)]";

  TEST_ERRORS_1(jumps_away,
    "an array can't contain an expression that jumps away with no value");

  TearDown();
  SetUp();
  const char* jumps_away_after_literal =
    "primitive P\n"
    "  fun apply(c: Bool) ? =>\n"
    "    let a = if c then [1; (error)] else [as U8: 1] end";

  TEST_ERRORS_1(jumps_away_after_literal,
    "an array can't contain an expression that jumps away with no value");

  TearDown();
  SetUp();
  const char* error_then_typed =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let a: (Array[U8] | Array[U32]) = [undefined; 1; U32(2)]";

  TEST_ERRORS_1(error_then_typed, "can't find declaration of 'undefined'");
}

TEST_F(ArrayTest, InferElementTypeRespectsElementOrderingGuards)
{
  const char* ctor_op_and =
    "primitive Mask\n"
    "  fun op_and(v: Bool): Bool => v\n"
    "class C\n"
    "  var n: U16\n"
    "  new create(mask: Mask) =>\n"
    "    let a: (Array[Array[U8]] | Array[Array[U16]]) =\n"
    "      [\n"
    "        (mask and (n = 1; true); [])\n"
    "        (let self = this; [as U16: self.get()])\n"
    "        [as U16: 2]\n"
    "      ]\n"
    "  fun get(): U16 => n";

  TEST_COMPILE(ctor_op_and);

  TearDown();
  SetUp();
  const char* ctor_match =
    "class C\n"
    "  var n: U16\n"
    "  new create(x: U16) =>\n"
    "    let a: (Array[Array[U8]] | Array[Array[U16]]) =\n"
    "      [\n"
    "        (match x | let y: U16 => n = y end; [])\n"
    "        (let self = this; [as U16: self.get()])\n"
    "        [as U16: 2]\n"
    "      ]\n"
    "  fun get(): U16 => n";

  TEST_COMPILE(ctor_match);

  TearDown();
  SetUp();
  const char* discarded_assign =
    "primitive P\n"
    "  fun f(flag: Bool) =>\n"
    "    var x: U8\n"
    "    let a: (Array[Array[U8]] | Array[Array[U16]]) =\n"
    "      [\n"
    "        (flag and (x = U8(1); true); [])\n"
    "        (if flag then x = U8(2) else 3 end; [as U16: 4])\n"
    "        [as U16: 5]\n"
    "      ]";

  TEST_ERRORS_1(discarded_assign, "Cannot infer type of unused literal");

  TearDown();
  SetUp();
  const char* scope_decl =
    "primitive Mask\n"
    "  fun op_and(v: Bool): Bool => v\n"
    "class C\n"
    "  var n: U16\n"
    "  new create(mask: Mask) =>\n"
    "    let a: (Array[Array[U8]] | Array[Array[U16]]) =\n"
    "      [\n"
    "        [as U16: 1]\n"
    "        (mask and (n = 1; true); [])\n"
    "        let v = this.get()\n"
    "        v\n"
    "      ]\n"
    "  fun get(): Array[U16] => [1]";

  const char* errs[] = {
    "the left side is undefined but its value is used",
    NULL
  };
  DO(test_expected_errors(scope_decl, "verify", errs));
}


TEST_F(ArrayTest, RecoverDecidedAfterElementTypeIsInferred)
{
  // The element type is `U8`, and only the val branch has that.
  for(const char* target : {
    "(Array[U8] val | Array[(U8 | None)] ref)",
    "(Array[(U8 | None)] ref | Array[U8] val)",
    "(Array[U8] iso | Array[(U8 | None)] ref)",
    "(Array[U8] trn | Array[(U8 | None)] ref)",
    "(Seq[U8] val | Array[(U8 | None)] ref)"})
  {
    SCOPED_TRACE(target);
    TearDown();
    SetUp();
    std::string src = std::string(
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: ") + target + " = [U8(1)]\n"
      "    let b: " + target + " = [as U8: 1]\n"
      "    let c: " + target + " = [(let x: U8 = 1; x + 1)]\n"
      "    let d: " + target + " =\n"
      "      [match U8(3) | let n: U8 => n end]\n"
      "    let e: " + target + " = [object val fun f(): U8 => 1 end.f()]\n"
      "    let f: " + target + " = [{(y: U8): U8 => y }(1)]\n"
      "    let g: " + target + " = [try error else U8(2) end]";
    TEST_COMPILE(src.c_str());
  }

  // The first element is typed again too.
  TearDown();
  SetUp();
  const char* first_element =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] val | Array[(U8 | None)] ref) =\n"
    "      [(h.n = 1; U8(1)); U8(2)]";
  TEST_ERRORS_2(first_element,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");

  // The elements are typed two times. A `break` in one gives the loop its value
  // one time, with the type that it has inside the `recover`.
  const char* loop_header =
    "class Holder\n"
    "primitive P\n"
    "  fun test(c: Bool, h: Holder ref) =>\n"
    "    let r: ";
  const char* loop_body =
    " = while true do\n"
    "      let a: (Array[U8] val | Array[(U8 | None)] ref) =\n"
    "        [if c then break VALUE else U8(2) end]\n"
    "      break U8(7)\n"
    "    end";

  auto loop_source = [&](const char* type, const char* value)
  {
    std::string body = loop_body;
    body.replace(body.find("VALUE"), 5, value);
    return std::string(loop_header) + type + body;
  };

  TearDown();
  SetUp();
  TEST_COMPILE(loop_source("(U8 | None)", "1").c_str());
  TearDown();
  SetUp();
  TEST_COMPILE(loop_source("(Holder tag | U8 | None)", "h").c_str());
  TearDown();
  SetUp();
  TEST_ERRORS_1(loop_source("(Holder ref | U8 | None)", "h").c_str(),
    "right side must be a subtype of left side");

  // Either type of array takes this element, and `ref` is enough.
  TearDown();
  SetUp();
  const char* ref_is_enough =
    "class Holder\n"
    "  var n: U8 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let a: (Array[U8] ref | Array[(U8 | None)] val) = [(h.n = 1; U8(2))]";
  TEST_COMPILE(ref_is_enough);
}

TEST_F(ArrayTest, NoRecoverWithoutOneInferredElementType)
{
  const char* header =
    "interface val I1\n"
    "  fun f(a: U8, b: U8): U8\n"
    "interface val I2\n"
    "  fun f(b: U8, a: U8): U8\n"
    "struct val S[A: Any val]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: S[I1] val = S[I1]\n"
    "    let a: (Array[S[I1] val] val | Array[S[I2] val] val) = ";

  std::string inferred = std::string(header) + "[s]";
  TEST_ERRORS_1(inferred.c_str(), "this array literal needs a recover to be");

  for(const char* literal : {
    "[as S[I1] val: s]",
    "recover val [s] end",
    "recover val [as S[I1] val: s] end"})
  {
    SCOPED_TRACE(literal);
    TearDown();
    SetUp();
    std::string written = std::string(header) + literal;
    TEST_COMPILE(written.c_str());
  }

  // ponyc can't tell whether a `recover` would help.
  TearDown();
  SetUp();
  const char* undecided =
    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "interface val HasPush[A]\n"
    "  fun ref push(value: A)\n"
    "primitive P\n"
    "  fun test(g1: Grow1[U8]) =>\n"
    "    let a: (Array[U8] val | Array[U32] val | HasPush[Grow2[U8]] val) =\n"
    "      [g1]";
  TEST_ERRORS_1(undecided,
    "can't determine whether this array literal requires recovery");

  // The literal doesn't fit with a `recover` either.
  TearDown();
  SetUp();
  std::string wrong = std::string(header) + "[env]";
  TEST_ERRORS_1(wrong.c_str(), "right side must be a subtype of left side");
}

TEST_F(ArrayTest, IndeterminateElementTypeReportsError)
{
  const char* header =
    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "interface val I1\n"
    "  fun f(a: U8, b: U8): U8\n"
    "interface val I2\n"
    "  fun f(b: U8, a: U8): U8\n"
    "interface Pusher[A, B]\n"
    "  fun apply(i: USize): this->A ?\n"
    "  fun ref push(value: B)\n"
    "primitive P\n"
    "  fun test(g1: Grow1[U8], g2: Grow2[U8]) =>\n"
    "    let xs: ";
  const char* error = "can't determine the element type of this array literal: "
    "a check of its types stopped before it decided";

  for(const char* rest : {
    "(Array[Grow1[U8]] | Array[Grow2[U8]]) = [g1]",
    "(Array[Grow2[U8]] | Array[Grow1[U8]]) = [g1]",
    "(Array[Grow1[U8]] | Array[Grow2[U8]] | Array[None]) = [g2]",
    // No element decides it.
    "(Array[Grow1[U8]] | Array[Grow2[U8]]) = []",
    // One of them can be a supertype of the other.
    "(Array[Grow1[U8]] | Array[(Grow2[U8] | None)]) = []",
    // ponyc can't tell whether the first two are one type.
    "(Array[Grow1[U8]] | Array[Grow2[U8]] | Array[U8]) = [U8(1)]",
    // ponyc can't tell whether `Grow2[U8]` takes `g1`.
    "(Array[(Grow2[U8] | None)] | Array[(Grow1[U8] | U8)]) = [g1]",
    "(Array[Grow1[U8]] | Array[(Grow2[U8] | None)]) = [g1]",
    // ponyc can't tell whether an array fits the interface.
    "Pusher[Grow1[U8], Grow2[U8]] = [g1]",
    "(Pusher[Grow1[U8], Grow2[U8]] | Array[Grow1[Grow1[U8]]]) = []",
    "(Pusher[Grow1[U8], Grow2[U8]] | Array[None]) = [g1]",
    // The two element types are one, and neither interface decides it.
    "(Pusher[(Grow1[U8] | I1), (Grow2[U8] | I1)] |\n"
    "      Pusher[(Grow1[U8] | I2), (Grow2[U8] | I2)]) = [g1]"})
  {
    SCOPED_TRACE(rest);
    TearDown();
    SetUp();
    std::string src = std::string(header) + rest;
    TEST_ERRORS_1(src.c_str(), error);
  }

  // The check that stops doesn't decide these.
  for(const char* rest : {
    "(Array[(Grow1[U8] | None)] | Array[Grow2[U8]]) = [None]",
    "(Pusher[Grow1[U8], Grow2[U8]] | Array[None]) = [None]",
    "(Pusher[Grow1[U8], Grow2[U8]] | Array[Grow1[U8]]) = [g1]",
    "(Array[Grow1[U8]] | Pusher[Grow1[U8], Grow2[U8]]) = [g1]",
    "(Array[(Grow1[U8] | None)] | Array[(Grow2[U8] | U8)]) = [g1; None]"})
  {
    SCOPED_TRACE(rest);
    TearDown();
    SetUp();
    std::string src = std::string(header) + rest;
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(ArrayTest, IftypeElementTakesElementType)
{
  const char* header =
    "interface val I1\n"
    "  fun f(a: U8, b: U8): U8\n"
    "interface val I2\n"
    "  fun f(b: U8, a: U8): U8\n"
    "struct val S[A: Any val]\n"
    "primitive P\n"
    "  fun test[T: Any val](x: T, s1: S[I1] val, s2: S[I2] val, u: U8) =>\n"
    "    let xs: ";

  for(const char* rest : {
    "Array[S[I1] val] = [iftype T <: U8 then s1 else s2 end]",
    "Array[S[I1] val] val = [iftype T <: U8 then s1 else s2 end]",
    "Array[S[I1] val] = [as S[I1] val: iftype T <: U8 then s1 else s2 end]",
    "Array[S[I1] val] = [s1; iftype T <: U8 then s1 else s2 end; s2]",
    "(Array[S[I1] val] | Array[U8]) =\n"
    "      [iftype T <: U8 then s1 else s2 end; s1]",
    "(Array[U8] | Array[S[I1] val]) =\n"
    "      [s1; iftype T <: U8 then s1 else s2 end]",
    "(Array[S[I1] val] val | Array[U8] val) =\n"
    "      [iftype T <: U8 then s1 else s2 end; s1]",
    "(Array[S[I1] val] val | Array[U8] ref) =\n"
    "      [iftype T <: U8 then s1 else s2 end; s1]",
    "(Array[S[I1] val] | Array[U8]) =\n"
    "      [(let y = u; iftype T <: U8 then s1 else (y; s2) end); s1]",
    "(Array[S[I1] val] | Array[U8]) =\n"
    "      [iftype T <: U8 then s1 elseif T <: U16 then s2 else s1 end; s1]",
    "(Array[S[I1] val] | Array[U8]) =\n"
    "      [iftype T <: U8 then\n"
    "        iftype T <: U8 then s2 else s1 end else s2 end; s1]",
    // The iftype has a type without the element type, and it decides.
    "(Array[S[I1] val] | Array[U8]) = [iftype T <: U8 then u else u end]",
    // `u` decides.
    "(Array[U8] | Array[U16]) = [iftype T <: U8 then 1 else 2 end; u]",
    // The then branch fits with the narrowing of the condition.
    "Array[S[I1] val] = [iftype T <: S[I1] val then x else s2 end]",
    "(Array[S[I1] val] | Array[U8]) =\n"
    "      [iftype T <: S[I1] val then x else s2 end; s1]",
    // The branches have one type, but only each branch fits.
    "Array[T] = [iftype T <: U8 then U8(1) else x end]",
    "Array[T] = [as T: iftype T <: U8 then 1 else x end]"})
  {
    SCOPED_TRACE(rest);
    TearDown();
    SetUp();
    std::string src = std::string(header) + rest;
    TEST_COMPILE(src.c_str());
  }

  // Each error is reported one time.
  struct { const char* rest; const char* error; } invalid[] = {
    // No other element decides the element type.
    {"(Array[S[I1] val] | Array[S[I2] val]) =\n"
      "      [iftype T <: U8 then s1 else s2 end]",
      "a struct can't be a member of a union type"},
    // A branch doesn't fit the element type.
    {"(Array[S[U8] val] | Array[U8]) =\n"
      "      [iftype T <: U8 then s1 else s2 end; S[U8]]",
      "a struct can't be a member of a union type"},
    {"(Array[S[I1] val] | Array[U8]) =\n"
      "      [iftype T <: U8 then s1 else undefined end; s1]",
      "can't find declaration of 'undefined'"},
    {"(Array[S[I1] val] | Array[U8]) =\n"
      "      [iftype T <: U8 then undefined else s2 end; s1]",
      "can't find declaration of 'undefined'"}};

  for(auto& i : invalid)
  {
    SCOPED_TRACE(i.rest);
    TearDown();
    SetUp();
    std::string src = std::string(header) + i.rest;
    TEST_ERRORS_1(src.c_str(), i.error);
  }
}


TEST_F(ArrayTest, DiscardedIftypeTakesNoType)
{
  // The value of the iftype isn't what's assigned.
  const char* src =
    "class C\n"
    "  var f: U8 = 0\n"
    "primitive P\n"
    "  fun test[T](u: U16, c: C ref) =>\n"
    "    let x: U8 = (iftype T <: U8 then 1 else u end; 5)\n"
    "    var y: U8 = 0\n"
    "    y = (iftype T <: U8 then 1 else u end; 5)\n"
    "    c.f = (iftype T <: U8 then 1 else u end; 5)\n"
    "    let a: Array[U8] = [(iftype T <: U8 then 1 else u end; 5)]";
  TEST_COMPILE(src);
}


TEST_F(ArrayTest, ElementsTypedTwiceKeepOtherCodeIntact)
{
  const char* header =
    "class H\n"
    "interface val Fn\n"
    "  fun box apply(): U8\n"
    "primitive P\n"
    "  fun take(x: U32) => None\n"
    "  fun test() =>\n";

  // The local is visible after the literal, but its declaration has no value.
  std::string declares_local = std::string(header) +
    "    let a: (Array[H ref] ref | Array[U32] val) = [let q: U32 = 7]\n"
    "    take(q)";
  TEST_ERRORS_1(declares_local.c_str(),
    "right side must be a subtype of left side");

  // The second element isn't typed before the element type is known.
  TearDown();
  SetUp();
  std::string untyped_element = std::string(header) +
    "    let b: (Array[H ref] ref | Array[Array[U32] val] val) =\n"
    "      [recover val [as U32: 1] end; [var q: U32 = 7; U32(8)]]\n"
    "    take(q)";
  TEST_ERRORS_1(untyped_element.c_str(),
    "right side must be a subtype of left side");

  // Typing the element also types the default argument, and that makes
  // anonymous types that the call uses.
  TearDown();
  SetUp();
  std::string default_argument = std::string(header) +
    "    Q()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test()\n"
    "primitive Q\n"
    "  fun apply(a: (Array[H ref] ref | Array[U8] val) = [D()]) => None\n"
    "primitive D\n"
    "  fun apply(f: Fn = object val is Fn\n"
    "      let n: U8 = 1\n"
    "      fun apply(): U8 =>\n"
    "        let c = {(): U8 => n }\n"
    "        c()\n"
    "    end): U8 =>\n"
    "    f()";
  DO(test_compile(default_argument.c_str(), "ir"));

  TearDown();
  SetUp();
  std::string default_error = std::string(header) +
    "    let c: (Array[H ref] ref | Array[U8] val) = [D()]\n"
    "primitive D\n"
    "  fun apply(f: Fn = object val is Fn\n"
    "      fun apply(): U8 => error\n"
    "    end): U8 =>\n"
    "    f()";
  const char* errs[] = {"function signature is not marked as partial but the "
    "function body can raise an error", NULL};
  DO(test_expected_errors(default_error.c_str(), "verify", errs));
}


TEST_F(ArrayTest, ManyElementsTypedTwice)
{
  // A copy that used some stack for each element would overflow it.
  std::string src =
    "class H\n"
    "primitive P\n"
    "  fun test(u: U32) =>\n"
    "    let a: (Array[H ref] ref | Array[U32] val) = [";

  for(int i = 0; i < 100000; i++)
    src += "u\n";

  src += "]";
  TEST_COMPILE(src.c_str());
}


TEST_F(ArrayTest, LiteralCapabilityAndInferenceCases)
{
  struct Case
  {
    const char* name;
    const char* src;
  };

  const Case cases[] = {
    {"AsIso",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[T] =>\n"
      "    [as T: C1; C2; C3]\n"},
    {"AsIsoConsumedElements",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[T] =>\n"
      "    let c1: C1 iso = C1\n"
      "    let c2: C2 iso = C2\n"
      "    let c3: C3 iso = C3\n"
      "    [as T: consume c1; consume c2; consume c3]\n"},
    {"AsVal",
      "trait val T\n"
      "primitive P1 is T\n"
      "primitive P2 is T\n"
      "primitive P3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[T] =>\n"
      "    [as T: P1; P2; P3]\n"},
    {"InferFromApplyInterface",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "interface ArrayishOfT\n"
      "  fun apply(index: USize): this->T ?\n"
      "primitive Foo\n"
      "  fun apply(): ArrayishOfT =>\n"
      "    [C1; C2; C3]\n"},
    {"InferFromApplyInterfaceBoxElementInTuple",
      "trait box T\n"
      "class box C1 is T\n"
      "  new box create() => None\n"
      "class box C2 is T\n"
      "  new box create() => None\n"
      "class box C3 is T\n"
      "  new box create() => None\n"
      "interface ArrayishOfTAndU64\n"
      "  fun apply(index: USize): this->(T, U64) ?\n"
      "primitive Foo\n"
      "  fun apply(): ArrayishOfTAndU64 =>\n"
      "    [(C1, 1); (C2, 2); (C3, 3)]\n"},
    {"InferFromApplyInterfaceValElementNoArrowThis",
      "trait val T\n"
      "primitive P1 is T\n"
      "primitive P2 is T\n"
      "primitive P3 is T\n"
      "interface ArrayishOfT\n"
      "  fun apply(index: USize): T ?\n"
      "primitive Foo\n"
      "  fun apply(): ArrayishOfT =>\n"
      "    [P1; P2; P3]\n"},
    {"InferFromArrayIso",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[T] iso^ =>\n"
      "    [C1; C2; C3]\n"},
    {"InferFromArrayType",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[T] =>\n"
      "    [C1; C2; C3]\n"},
    {"InferFromArrayIsoWithAs",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[T] iso^ =>\n"
      "    [as T: C1; C2; C3]\n"},
    {"InferFromArrayVal",
      "trait val T\n"
      "primitive P1 is T\n"
      "primitive P2 is T\n"
      "primitive P3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[T] val =>\n"
      "    [P1; P2; P3]\n"},
    {"InferFromInterfaceWithTypeParam",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "interface Arrayish[A]\n"
      "  fun apply(index: USize): this->A ?\n"
      "primitive Foo\n"
      "  fun apply(): Arrayish[T] =>\n"
      "    [C1; C2; C3]\n"},
    {"NoAsIso",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[(C1 | C2 | C3)] =>\n"
      "    [C1; C2; C3]\n"},
    {"NoAsIsoConsumedElements",
      "trait iso T\n"
      "class iso C1 is T\n"
      "class iso C2 is T\n"
      "class iso C3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[(C1 | C2 | C3)] =>\n"
      "    let c1: C1 iso = C1\n"
      "    let c2: C2 iso = C2\n"
      "    let c3: C3 iso = C3\n"
      "    [consume c1; consume c2; consume c3]\n"},
    {"NoAsVal",
      "trait val T\n"
      "primitive P1 is T\n"
      "primitive P2 is T\n"
      "primitive P3 is T\n"
      "primitive Foo\n"
      "  fun apply(): Array[(P1 | P2 | P3)] =>\n"
      "    [P1; P2; P3]\n"},
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_compile(c.src, "verify"));
  }
}


TEST_F(ArrayTest, LiteralInferenceAgainstBuiltinInterfaces)
{
  const char* src =
    "trait iso T\n"
    "class iso C1 is T\n"
    "class iso C2 is T\n"
    "class iso C3 is T\n"

    "interface ArrayishOfArrayOfT\n"
    "  fun values(): Iterator[this->Array[T]]^\n"

    "primitive Foo\n"
    "  fun read_seq_and_read_element(): (ReadSeq[U8] & ReadElement[U8]) =>\n"
    "    [1; 2; 3]\n"
    "  fun seq(): Seq[T] =>\n"
    "    [C1; C2; C3]\n"
    "  fun values_with_iterator_antecedent(): (Iterator[U8] | None) =>\n"
    "    [1; 2; 3].values()\n"
    "  fun values_of_array_interface(): ArrayishOfArrayOfT =>\n"
    "    [[C1]; [C2]; [C3]]\n";

  set_builtin(nullptr);
  DO(test_compile(src, "verify"));
}

TEST_F(ArrayTest, UnionInReadSeqStripsThisArrow)
{
  // Regression for #4281: strip this-> from union members when inferring an
  // array literal passed to ReadSeq[Union].
  const char* src =
    "type Foo is (Bar box | Baz box | Bool)\n"
    "class Bar\n"
    "  embed _items: Array[Foo] = _items.create()\n"
    "  new create(items: ReadSeq[Foo]) =>\n"
    "    for item in items.values() do\n"
    "      _items.push(item)\n"
    "    end\n"
    "class Baz\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bar = Bar([true; Bar([false])])\n";

  set_builtin(nullptr);
  DO(test_compile(src, "verify"));
}


TEST_F(ArrayTest, LiteralForUnionWhoseMembersTakeTypesThatDontCombine)
{
  // An Array[U8] val and an Array[U8] ref don't combine into one type, so the
  // array isn't recovered automatically. A constructor call follows the same
  // rule.
  const char* const reason = "is not a subtype of Array[U8 val] val^";
  const char* const advice = "the union's members take types that can't be "
    "combined into one type, so this value isn't recovered automatically. "
    "Perhaps you meant to put it in a 'recover' expression";

  struct literal_case_t
  {
    const char* argument;
    // A frame of the error, or NULL if the argument fits both members.
    const char* frame;
  };

  const literal_case_t cases[] =
  {
    {"[as U8: 1]", reason},
    {"[as U8: 1]", advice},
    {"[as U8: ]", reason},
    {"[as U8: ]", advice},
    {"recover [as U8: 1] end", NULL},
    {"iftype A <: U8 then [as U8: 1] else recover [as U8: 2] end end", reason},
    {"iftype A <: U8 then recover [as U8: 1] end\n"
      "      else recover [as U8: 2] end end", NULL},
    {"if c then [as U8: 1] else [as U8: 2] end", reason},
    {"(let d = c; [as U8: 1])", reason}
  };

  for(const char* receiver : {"(I1 | I2)", "(I2 | I1)"})
  {
    for(const auto& c : cases)
    {
      SCOPED_TRACE(std::string(receiver) + " " + c.argument);
      std::string src = std::string(
        "interface val I1\n"
        "  fun take(x: Array[U8] val)\n"
        "interface val I2\n"
        "  fun take(x: Array[U8] ref)\n"
        "primitive P\n"
        "  fun f[A: Any val](r: ") + receiver + ", c: Bool) =>\n"
        "    r.take(" + c.argument + ")\n";
      TearDown();
      SetUp();

      if(c.frame == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        DO(test_expected_error_with_frame(src.c_str(), "expr",
          "argument not assignable to parameter", c.frame));
      }
    }
  }

  // An explicit `recover` doesn't help if an element isn't sendable.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class C\n"
    "interface val I1\n"
    "  fun take(x: Array[C] val)\n"
    "interface val I2\n"
    "  fun take(x: Array[C] ref)\n"
    "primitive P\n"
    "  fun f(r: (I1 | I2), c: C) => r.take([as C: c])\n",
    "argument not assignable to parameter");

  for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
    e = e->frame)
    EXPECT_NE(0, strcmp(e->msg, advice));
}


TEST_F(ArrayTest, LiteralIsRecoveredForAnIntersection)
{
  const char* const decls =
    "interface CanRead\n"
    "  fun apply(index: USize): U8 ?\n"
    "interface CanPush\n"
    "  fun ref push(value: U8)\n"
    "interface val I1\n"
    "  fun take(x: Array[U8] val)\n"
    "interface val I2\n"
    "  fun take(x: Array[U8] box)\n"
    "interface val I3\n"
    "  fun take(x: CanRead val)\n"
    "interface val I4\n"
    "  fun take(x: CanPush val)\n"
    "primitive P\n";

  const char* const methods[] =
  {
    // The types that the members take combine into one type, or into an
    // intersection.
    "fun f(r: (I1 | I2)) => r.take([as U8: 1])",
    "fun f(r: (I2 | I1)) => r.take([1; 2])",
    "fun f(r: (I3 | I4)) => r.take([as U8: 1])",

    // The same without a call.
    "fun f(): (CanRead val & CanPush val) => [as U8: 1]",
    "fun f(): (CanRead iso & CanPush iso) => [as U8: 1]",
    "fun f(): (CanRead iso^ & CanPush iso^) => [as U8: 1]",
    "fun f(): (CanRead iso^ & CanPush iso^) => [as U8: ]",
    "fun f(): (CanRead trn^ & CanPush trn^) => [as U8: 1]",
    "fun f(): ((CanRead iso^ & CanPush iso^), U8) => ([as U8: 1], 1)",
    "fun f(c: Bool): (CanRead iso^ & CanPush iso^) =>\n"
    "    if c then return [as U8: 1] end\n"
    "    [as U8: 2]",
    "fun f() => let x: (CanRead iso & CanPush iso) = [as U8: 1]"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(decls) + "  " + method + "\n").c_str());
  }
}

TEST_F(ArrayTest, UnionWithATypeParameterThatIsAnArrayRefDoesntRecover)
{
  // B can only be an `Array[T ref] ref`, whatever A is. In a `recover`, c is a
  // `C tag`, and an array of those doesn't fit B.
  const char* src =
    "trait T\n"
    "class C is T\n"
    "primitive P[A: Any ref, B: (A & Array[T ref] ref)]\n"
    "  fun f(c: C ref): (B | Array[String] iso^) => [c]\n";

  TEST_COMPILE(src);
}
