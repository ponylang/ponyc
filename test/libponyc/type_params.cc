#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include <ast/ast.h>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_COMPILE_IR(src) DO(test_compile(src, "ir"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_EQUIV(src, expect) DO(test_equiv(src, "expr", expect, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERROR_WITH_NOTE(src, primary, note) \
  { const char* errs[] = {primary, NULL}; \
    const char* frame_strs[] = {note, NULL}; \
    const char** frames[] = {frame_strs, NULL}; \
    DO(test_expected_error_frames(src, "ir", errs, frames)); }

class TypeParamsTest : public PassTest
{};

TEST_F(TypeParamsTest, DefaultCapInConstraint_ClassGetsRef)
{
  // From issue #5116. A bare class name in a constraint uses the class's
  // default cap (ref), so a ref-receiver method is callable.
  const char* src =
    "class C\n"
    "  fun ref mutate() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C](C)\n"

    "  fun foo[A: C](x: A) =>\n"
    "    x.mutate()";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, DefaultCapInConstraint_ValNotSubtypeOfRef)
{
  // From issue #5116. A bare class name in a constraint uses the class's
  // default cap (ref). A val type argument does not satisfy a ref constraint.
  const char* src =
    "class C\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C val = recover val C end\n"
    "    foo[C val](c)\n"

    "  fun foo[A: C](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, ReifySimultaneously)
{
  // From issue #1870
  const char* src =
    "interface State[S, I, O]\n"
    " fun val apply(state: S, input: I): (S, O)\n"
    " fun val bind[O2](next: State[S, O, O2]): State[S, I, O2]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, DefaultRefersToEarlierParam_FunEquiv)
{
  // From issue #3540. A default naming an earlier parameter is reified.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A, B = A](a: A, b: B): None => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[String](\"a\", \"b\")\n";

  const char* expect =
    "primitive Bar\n"
    "  fun foo[A, B = A](a: A, b: B): None => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[String, String](\"a\", \"b\")\n";

  TEST_EQUIV(src, expect);
}

TEST_F(TypeParamsTest, DefaultRefersToEarlierParam_ClassAnnotation)
{
  const char* src =
    "class Foo[A: Any val, B: Any val = A]\n"
    "  let x: A\n"
    "  let y: B\n"
    "  new create(x': A, y': B) =>\n"
    "    x = x'\n"
    "    y = y'\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Foo[String] = Foo[String](\"hello\", \"world\")\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultRefersToEarlierParam_Alias)
{
  const char* src =
    "class Foo[A: Any val, B: Any val = A]\n"
    "  let x: A\n"
    "  let y: B\n"
    "  new create(x': A, y': B) =>\n"
    "    x = x'\n"
    "    y = y'\n"

    "type Bar[A: Any val, B: Any val = A] is Foo[A, B]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Bar[U8] = Foo[U8](U8(1), U8(2))\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultRefersToEarlierParam_Recursive)
{
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val = A](a: A, again: Bool): None =>\n"
    "    if again then\n"
    "      foo[A](a, false)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[String](\"hello\", true)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultRefersToEarlierParam_ArrowRegression)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  fun f[B: Any #read = this->A](x: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U8].f(U8(1))\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultRefersToEarlierParam_IterIssue3540)
{
  // The original program from issue #3540.
  const char* src =
    "class Iter[A, I: Iterator[A] ref = Iterator[A] ref] is Iterator[A]\n"
    "  let _inner: I\n"
    "  new create(inner: I) =>\n"
    "    _inner = inner\n"
    "  fun ref has_next(): Bool =>\n"
    "    _inner.has_next()\n"
    "  fun ref next(): A ? =>\n"
    "    _inner.next()?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let iter = Iter[U8]([as U8: 0].values())\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultRefersToEarlierParam_ThreeLevelChain)
{
  // Three-level default chain: C defaults to B, B defaults to A.
  const char* src =
    "class Foo[A: Any val, B: Any val = A, C: Any val = B]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  let _c: C\n"
    "  new create(a: A, b: B, c: C) =>\n"
    "    _a = a\n"
    "    _b = b\n"
    "    _c = c\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U8](U8(1), U8(2), U8(3))\n";

  TEST_COMPILE_IR(src);
}


// Issue #5962: lambda type as a type parameter default.

TEST_F(TypeParamsTest, LambdaDefault_MethodForm)
{
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val = {(U8): U8} val](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: U8): U8 => x} val\n"
    "    Bar.foo(f)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_ClassForm)
{
  const char* src =
    "class Foo[A: Any val = {(U8): U8} val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: U8): U8 => x} val\n"
    "    Foo(f)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_ClassAnnotation)
{
  const char* src =
    "class Foo[A: Any val = {(U8): U8} val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: U8): U8 => x} val\n"
    "    let x: Foo = Foo(f)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_PartialExplicit_Class)
{
  const char* src =
    "class Foo[A: Any val, B: Any val = {(U8): U8} val]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  new create(a: A, b: B) =>\n"
    "    _a = a\n"
    "    _b = b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: U8): U8 => x} val\n"
    "    Foo[U8](U8(1), f)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_PartialExplicit_Method)
{
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val = {(U8): U8} val](a: A, b: B)"
    "  => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: U8): U8 => x} val\n"
    "    Bar.foo[U8](U8(1), f)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_OwnTypeParams_Single)
{
  // {[X: Any val](X): X} val as a default on the only type param.
  // The interface ends up with no type params (only the defaulted one,
  // which is dropped).
  const char* src =
    "class Foo[A: Any val = {[X: Any val](X): X} val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[X: Any val](x: X): X => x} val\n"
    "    Foo(f)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_OwnTypeParams_WithEarlierSibling)
{
  // {[X: Any val](X): X} val as a default with an earlier sibling.
  // The interface keeps A (the earlier sibling).
  const char* src =
    "class Foo[A: Any val, B: Any val = {[X: Any val](X): X} val]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  new create(a: A, b: B) =>\n"
    "    _a = a\n"
    "    _b = b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[X: Any val](x: X): X => x} val\n"
    "    Foo[U8](U8(1), f)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_AliasWrittenStillWorks)
{
  const char* src =
    "type Fn is {(U8): U8} val\n"

    "primitive Bar\n"
    "  fun foo[A: Any val = Fn](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: U8): U8 => x} val\n"
    "    Bar.foo(f)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_SelfRefWithWrittenArg)
{
  // [A = {(A): A} val] used as Foo[U8] — the type argument is written,
  // so the default is not used and the self-reference is harmless.
  const char* src =
    "class Foo[A: Any val = {(A): A} val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U8](U8(1))\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, LambdaDefault_ConstraintKept_WrittenArgs)
{
  // B is kept because A's constraint names B.
  const char* src =
    "class Foo[A: (B | None), B: Any val = {(U8): U8} val]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  new create(a: A, b: B) =>\n"
    "    _a = a\n"
    "    _b = b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: U8): U8 => x} val\n"
    "    Foo[None, {(U8): U8} val](None, f)\n";

  TEST_COMPILE_IR(src);
}


// Issue #5957: default naming itself or a later sibling.

TEST_F(TypeParamsTest, DanglingDefault_ClassAnnotation)
{
  const char* src =
    "class Foo[A: Any val = B, B: Any val = U8]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo = Foo\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, DanglingDefault_MethodCall)
{
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val = B, B: Any val = U8](x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1))\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, DanglingDefault_PartialExplicit_Class)
{
  const char* src =
    "class Foo[A: Any val, B: Any val = C, C: Any val = U8]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U8](U8(1))\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter C");
}

TEST_F(TypeParamsTest, DanglingDefault_PartialExplicit_Method)
{
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val = C, C: Any val = U8]"
    "(x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1))\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter C");
}

TEST_F(TypeParamsTest, DanglingDefault_SelfRef_Class)
{
  const char* src =
    "class Foo[A: Any val = A]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo = Foo\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter A");
}

TEST_F(TypeParamsTest, DanglingDefault_SelfRef_Method)
{
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val = A](x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1))\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter A");
}

TEST_F(TypeParamsTest, DanglingDefault_Nested)
{
  const char* src =
    "class Foo[A: Any val = Array[B] val, B: Any val = U8]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo = Foo\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, DanglingDefault_Alias)
{
  const char* src =
    "class Foo[A: Any val = B, B: Any val = U8]\n"
    "  new create() => None\n"

    "type Bar is Foo\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Bar = Foo\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, DanglingDefault_LambdaSelfRef_Unused)
{
  // A self-referencing lambda default at an unreached annotation site.
  // The default has no meaning (it refers to itself) and is rejected.
  const char* src =
    "class Foo[A: Any val = {(A): A} val]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo = Foo\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter A");
}

TEST_F(TypeParamsTest, DanglingDefault_LambdaConstraintKeepsB)
{
  // A defaults to B, B defaults to a lambda. The dangling check fires
  // on A's default because it names B (a later sibling).
  const char* src =
    "class Foo[A: Any val = B, B: Any val = {(U8): U8} val]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo = Foo\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, DanglingDefault_LambdaOwnParam_NamesLaterSibling)
{
  // {[X: B](X): X} val as a default on A, where B is a later sibling.
  const char* src =
    "class Foo[A: Any val = {[X: B](X): X} val, B: Any val = U8]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo = Foo\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, DanglingDefault_LambdaConstraintNamesB)
{
  // B's default {(A): U8} val names A, and A's constraint (B | None) names B.
  // The constraint dependency keeps B in the sugared interface, making the
  // nominal $0[A, B] reference B.
  const char* src =
    "class Foo[A: (B | None), B: Any val = {(A): U8} val]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo[None] = Foo[None]\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, LambdaDefault_UnusedEarlierParamWithForwardConstraint)
{
  const char* src =
    "class Foo[A: (B | None), B: Any val = {(U8): U8} val]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Foo[None] = Foo[None]\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DanglingDefault_LambdaOwnParamDefaultedByLater)
{
  // {[X: Any val = B](X): X} val where B is a later sibling. The
  // lambda's own type parameter X has a default naming B.
  const char* src =
    "class Foo[A: Any val = {[X: Any val = B](X): X} val,"
    " B: Any val = U8]\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: Any val = {[X: Any val = B](X): X} val,"
    " B: Any val = U8](x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1))\n";

  TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
    "default refers to type parameter B");
}

// Green pins for #5957: these must keep compiling.

TEST_F(TypeParamsTest, DanglingDefault_ConstraintOnly_Green)
{
  // A constraint naming a later sibling is legal.
  const char* src =
    "class Foo[A: (B | None), B: Any val = U8]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  new create(a: A, b: B) =>\n"
    "    _a = a\n"
    "    _b = b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U8](U8(1), U8(2))\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DanglingDefault_WrittenArgs_Green)
{
  // Dangling default, but all type arguments are written, so the default
  // is never used.
  const char* src =
    "class Foo[A: Any val = B, B: Any val = U8]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  new create(a: A, b: B) =>\n"
    "    _a = a\n"
    "    _b = b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U8, U8](U8(1), U8(2))\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DanglingDefault_DefinitionOnly_Green)
{
  // A definition with a dangling default that is only ever used with
  // written type arguments keeps compiling.
  const char* src =
    "class Foo[A: Any val = B, B: Any val = U8]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  new create(a: A, b: B) =>\n"
    "    _a = a\n"
    "    _b = b\n"

    "primitive Bar\n"
    "  fun foo(x: Foo[U8, U8]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Foo[U8, U8](U8(1), U8(2)))\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DanglingDefault_RecursiveMethod_Green)
{
  // A method that calls itself with [B] — B is the method's own type
  // parameter whose default is A (an earlier sibling). The call supplies
  // B from the caller's scope, so no dangling reference. The recursive
  // call passes b (type B) as both arguments; in the recursive frame
  // A=B and B=A (from the default), so both parameters accept B.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val = A](a: A, b: B,"
    " again: Bool): None =>\n"
    "    if again then\n"
    "      foo[B](b, b, false)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[String](\"hello\", \"world\", true)\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DanglingDefault_ReturnUsesLaterParam_Green)
{
  // fun g(): (Foo[B] | None) with both arguments written at the call.
  const char* src =
    "class Foo[A: Any val, B: Any val = A]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun g(): (Foo[B] val | None) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Foo[U8, U8] val = Foo[U8](U8(1))\n"
    "    f.g()\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, ConstrainedByTypeParam_DirectAssignment)
{
  // From issue #1697: Y constrained by X implies Y <: X.
  const char* src =
    "class A[X, Y: X]\n"
    "  fun foo(y: Y) =>\n"
    "    let x: X = consume y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ConstrainedByTypeParam_CrossClassTypeArg)
{
  // From issue #1697: Y constrained by X can be passed as a type argument
  // to another class with the same constraint.
  const char* src =
    "class B[X, Y: X]\n"
    "class A[X, Y: X]\n"
    "  var f: B[X, Y] = B[X, Y]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ConstrainedByTypeParam_Transitive)
{
  // Transitive constraint: Z: Y and Y: X implies Z <: X directly, not just
  // Z <: Y and Y <: X as separate single steps.
  const char* src =
    "class A[X, Y: X, Z: Y]\n"
    "  fun foo(z: Z) =>\n"
    "    let x: X = consume z\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ConstrainedByTypeParam_ReverseNotSubtype)
{
  // X is NOT constrained by Y, so X <: Y must fail.
  const char* src =
    "class A[X, Y: X]\n"
    "  fun foo(x: X) =>\n"
    "    let y: Y = consume x\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERROR(src);
}

TEST_F(TypeParamsTest, ConstrainedByTypeParam_SelfReferentialStillWorks)
{
  // A type using itself with its own params should still compile.
  const char* src =
    "class A[X, Y: X]\n"
    "  var f: A[X, Y] = A[X, Y]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// A concrete capability constraint requires that exact capability. See
// ponylang/ponyc#7421.

TEST_F(TypeParamsTest, ValDoesNotSatisfyBoxConstraint)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] val = [as U8: 1]\n"
    "    foo[Array[U8] val](a)\n"

    "  fun foo[A: Array[U8] box](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, RefDoesNotSatisfyBoxConstraint)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = Array[U8]\n"
    "    foo[Array[U8] ref](a)\n"

    "  fun foo[A: Array[U8] box](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, TrnDoesNotSatisfyBoxConstraint)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] trn = recover trn Array[U8] end\n"
    "    foo[Array[U8] trn](consume a)\n"

    "  fun foo[A: Array[U8] box](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, IsoDoesNotSatisfyBoxConstraint)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] iso = recover iso Array[U8] end\n"
    "    foo[Array[U8] iso](consume a)\n"

    "  fun foo[A: Array[U8] box](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, TagDoesNotSatisfyBoxConstraint)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] tag = recover tag Array[U8] end\n"
    "    foo[Array[U8] tag](a)\n"

    "  fun foo[A: Array[U8] box](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, ValDoesNotSatisfyRefConstraint)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] val = [as U8: 1]\n"
    "    foo[Array[U8] val](a)\n"

    "  fun foo[A: Array[U8] ref](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, RefDoesNotSatisfyValConstraint)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U8] ref = Array[U8]\n"
    "    foo[Array[U8] ref](a)\n"

    "  fun foo[A: Array[U8] val](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

// From issue #6732. Inside `C`'s own `f[A]`, the `x` of `C[A].f[U8]` has type
// `A`, not `U8`, so `2` isn't accepted for it.
TEST_F(TypeParamsTest, MethodTypeParamAsOwnClassTypeArgRejectsWrongArgument)
{
  const char* src =
    "class C[X: Any val]\n"
    "  fun f[A: Any val](a: A, x: X, depth: U64): X =>\n"
    "    if depth > 0 then\n"
    "      C[A].f[U8](1, 2, depth - 1)\n"
    "    end\n"
    "    x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String].f[String](\"a\", \"ok\", 1)";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

// From issue #6732: passing `a`, whose type is `A`, as `x` of `C[A]`.
TEST_F(TypeParamsTest, MethodTypeParamAsOwnClassTypeArgAcceptsRightArgument)
{
  const char* src =
    "class C[X: Any val]\n"
    "  fun f[A: Any val](a: A, x: X, depth: U64): X =>\n"
    "    if depth > 0 then\n"
    "      let r: A = C[A].f[U8](1, a, depth - 1)\n"
    "    end\n"
    "    x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String].f[U32](1, \"ok\", 1)";

  TEST_COMPILE(src);
}

// From issue #6732: `C[A]` is a subtype of `I[A]` inside `C`'s own `f[A]`.
TEST_F(TypeParamsTest, MethodTypeParamAsOwnClassTypeArgSubtype)
{
  const char* src =
    "interface I[X: Any val]\n"
    "  fun f[A: Any val](a: A, x: X): U8\n"

    "class C[X: Any val]\n"
    "  fun f[A: Any val](a: A, x: X): U8 =>\n"
    "    let i: I[A] = C[A]\n"
    "    1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I[U8] = C[U8]\n"
    "    i.f[U32](1, 2)";

  TEST_COMPILE(src);
}

// A variant of issue #6732, with the method's type parameter inside a union
// type argument in the subtype check, `C[(A | None)]`.
TEST_F(TypeParamsTest, MethodTypeParamInNestedOwnClassTypeArgSubtype)
{
  const char* src =
    "interface I[X: Any val]\n"
    "  fun f[A: Any val](a: A, x: X): U8\n"

    "class C[X: Any val]\n"
    "  fun f[A: Any val](a: A, x: X): U8 =>\n"
    "    let i: I[(A | None)] = C[(A | None)]\n"
    "    1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I[U8] = C[U8]\n"
    "    i.f[U32](1, 2)";

  TEST_COMPILE(src);
}

// A variant of issue #6732, with the method's type parameter inside a union
// type argument of its class, `C[(A | None)]`.
TEST_F(TypeParamsTest, MethodTypeParamInNestedOwnClassTypeArg)
{
  const char* src =
    "class C[X: Any val]\n"
    "  fun f[A: Any val](a: A, x: X, depth: U64) =>\n"
    "    if depth > 0 then\n"
    "      let n: (A | None) = None\n"
    "      C[(A | None)].f[U8](1, n, depth - 1)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String].f[U32](1, \"x\", 1)";

  TEST_COMPILE(src);
}

// A variant of issue #6732, where the class's type argument is the method's
// second type parameter, and the method's own type arguments put its first
// type parameter in the second position.
TEST_F(TypeParamsTest, MethodTypeParamsPermutedAsOwnClassTypeArgs)
{
  const char* src =
    "class C[X: Any val]\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B, x: X, depth: U64) =>\n"
    "    if depth > 0 then\n"
    "      C[B].f[U8, A](1, a, b, depth - 1)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String].f[U32, I64](7, -3, \"ok\", 1)";

  TEST_COMPILE(src);
}

// A variant of issue #6732. Inside `C`'s own `f[A]`, `C[A]`'s `f` takes an `x`
// of type `A`, and `I2`'s `f` takes an `x` of its own type parameter `B`, so
// `C[A]` isn't a subtype of `I2`.
TEST_F(TypeParamsTest, MethodTypeParamAsOwnClassTypeArgRejectsWrongSubtype)
{
  const char* src =
    "interface I2\n"
    "  fun f[B: Any val](a: B, x: B): U8\n"

    "class C[X: Any val]\n"
    "  fun f[A: Any val](a: A, x: X): U8 =>\n"
    "    let i: I2 = C[A]\n"
    "    1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String].f[String](\"a\", \"ok\")";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// A variant of issue #6732, through a generic constructor: the `x` of
// `C[A].create[U8]` has type `A`.
TEST_F(TypeParamsTest, CtorTypeParamAsOwnClassTypeArgAcceptsRightArgument)
{
  const char* src =
    "class C[X: Any val]\n"
    "  new create[A: Any val](a: A, x: X, depth: U64) =>\n"
    "    if depth > 0 then\n"
    "      C[A].create[U8](1, a, depth - 1)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String].create[U32](1, \"ok\", 1)";

  TEST_COMPILE(src);
}

// A variant of issue #6732, through a generic constructor: `2` isn't
// accepted for an `x` of type `A`.
TEST_F(TypeParamsTest, CtorTypeParamAsOwnClassTypeArgRejectsWrongArgument)
{
  const char* src =
    "class C[X: Any val]\n"
    "  new create[A: Any val](a: A, x: X, depth: U64) =>\n"
    "    if depth > 0 then\n"
    "      C[A].create[U8](1, 2, depth - 1)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String].create[String](\"a\", \"ok\", 1)";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

// A variant of issue #6732, with permuted method type parameters: the `x` of
// `C[B].f[U8, A]` has type `B`, so `a` isn't accepted for it.
TEST_F(TypeParamsTest, MethodTypeParamsPermutedAsOwnClassTypeArgsRejectsWrong)
{
  const char* src =
    "class C[X: Any val]\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B, x: X, depth: U64) =>\n"
    "    if depth > 0 then\n"
    "      C[B].f[U8, A](1, a, a, depth - 1)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String].f[U32, I64](7, -3, \"ok\", 1)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(TypeParamsTest, SameNamedAliasesFromDifferentModulesInUnion)
{
  // Substituting arrays of the same-named aliases from pa and pb into (A | B)
  // must keep both union members, in either order, so an argument of either
  // type is accepted.
  add_module("pa",
    "type Foo is U8\n"
    "type W[X] is (X | U8)");
  add_module("pb",
    "type Foo is String\n"
    "type W[X] is (X | String)");

  const char* cases[][2] =
  {
    // type arguments, argument type
    {"Array[a.Foo], Array[b.Foo]", "Array[a.Foo]"},
    {"Array[a.Foo], Array[b.Foo]", "Array[b.Foo]"},
    {"Array[b.Foo], Array[a.Foo]", "Array[a.Foo]"},
    {"Array[b.Foo], Array[a.Foo]", "Array[b.Foo]"},
    {"Array[a.W[None]], Array[b.W[None]]", "Array[a.W[None]]"},
    {"Array[a.W[None]], Array[b.W[None]]", "Array[b.W[None]]"},
    {"Array[b.W[None]], Array[a.W[None]]", "Array[a.W[None]]"},
    {"Array[b.W[None]], Array[a.W[None]]", "Array[b.W[None]]"},
  };

  for(auto& c : cases)
  {
    std::string src =
      "use a = \"pa\"\n"
      "use b = \"pb\"\n"

      "primitive P\n"
      "  fun f[A, B](x: (A | B)): (A | B) => x\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let arr: ";
    src += c[1];
    src += " = ";
    src += c[1];
    src += "\n    P.f[";
    src += c[0];
    src += "](arr)";

    SCOPED_TRACE(src);
    TEST_COMPILE_IR(src.c_str());
  }
}

TEST_F(TypeParamsTest, SameAliasNestedInUnionDeduplicates)
{
  // Each recursive call adds Array[N] val to the union again. Deduplicating
  // that member keeps the type from growing with each call.
  const char* src =
    "type N is None\n"

    "primitive P\n"
    "  fun f[A](again: Bool) =>\n"
    "    if again then P.f[(A | Array[N] val)](again) end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8](true)";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, SameAliasWithDifferentTypeArgsStaysTwoUnionMembers)
{
  add_module("pa",
    "type W[X] is (X | U8)");

  const char* args[] = {"Array[a.W[None]]", "Array[a.W[Bool]]"};

  for(auto arg : args)
  {
    std::string src =
      "use a = \"pa\"\n"

      "primitive P\n"
      "  fun f[A, B](x: (A | B)): (A | B) => x\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let arr: ";
    src += arg;
    src += " = ";
    src += arg;
    src += "\n    P.f[Array[a.W[None]], Array[a.W[Bool]]](arr)";

    SCOPED_TRACE(src);
    TEST_COMPILE_IR(src.c_str());
  }
}

TEST_F(TypeParamsTest, ShadowingBuiltinClassDiffersOnlyByCase)
{
  const char* src =
    "class C[StrinG]\n"
    "  fun f(x: StrinG): StrinG => x";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, ShadowingBuiltinMethodDiffersOnlyByCase)
{
  const char* src =
    "primitive P\n"
    "  fun f[StrinG]() => None";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, ShadowingBuiltinAliasDiffersOnlyByCase)
{
  const char* src = "type Alias[StrinG] is U8";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

// Lambda and object-literal bodies expand during pass_expr (after pass_import),
// so these two tests pin rejection via catch-up pass_scope rather than
// names_typeparam_def.
TEST_F(TypeParamsTest, ShadowingBuiltinLambdaDiffersOnlyByCase)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let l = {[StrinG]() => None}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'StrinG'",
    "previous use of 'StrinG' differs only by case");
}

TEST_F(TypeParamsTest, ShadowingBuiltinLambdaTypeDiffersOnlyByCase)
{
  const char* src = "type L is {[StrinG](): None}";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, ShadowingBuiltinObjectLiteralMethodDiffersOnlyByCase)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g[StrinG]() => None\n"
    "    end";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'StrinG'",
    "previous use of 'StrinG' differs only by case");
}

TEST_F(TypeParamsTest, UnreferencedLambdaTypeShadowsEnclosingDiffersOnlyByCase)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f(cb: {[FOO](FOO): FOO}) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, UnreferencedLambdaTypeShadowsEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f(cb: {[Foo](): None}) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'Foo'",
    "previous use of 'Foo'");
}

TEST_F(TypeParamsTest, NestedLambdaShadowsUnreferencedEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    {() => {[FOO]() => None}}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, DoublyNestedLambdaShadowsUnreferencedEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    {() => {() => {[FOO]() => None}}}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInNestedLambdaShadowsUnreferencedEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    {() => {(cb: {[FOO](): None}) => None}}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, NestedObjectLiteralMethodShadowsUnreferencedEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    {() => object fun g[Foo]() => None end}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'Foo'",
    "previous use of 'Foo'");
}

TEST_F(TypeParamsTest, NestedLambdaShadowsUnreferencedMethodTypeParam)
{
  const char* src =
    "class C\n"
    "  fun f[Foo]() =>\n"
    "    {() => {[FOO]() => None}}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInDefaultShadowsEarlierTypeParam)
{
  const char* src =
    "class C[A, B = {[A](): None}]";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'A'",
    "previous use of 'A'");
}

TEST_F(TypeParamsTest, LambdaTypeInMethodDefaultShadowsEarlierTypeParam)
{
  const char* src =
    "class C\n"
    "  fun f[A, B = {[A](): None}]() => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'A'",
    "previous use of 'A'");
}

TEST_F(TypeParamsTest, LambdaTypeInMethodDefaultShadowsEntityTypeParam)
{
  const char* src =
    "class C[A]\n"
    "  fun f[B = {[A](): None}]() => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'A'",
    "previous use of 'A'");
}

TEST_F(TypeParamsTest, LambdaTypeInDefaultShadowsDefaultedTypeParam)
{
  // Every type parameter in a list counts as an enclosing type parameter
  // for each default in that list.
  const char* src =
    "class C[Foo = {[FOO](FOO): FOO}]";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInDefaultShadowsLaterTypeParamDifferingByCase)
{
  const char* src =
    "class C[A = {[FOO](FOO): FOO}, Foo = U8]";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInDefaultShadowsLaterTypeParamSameName)
{
  const char* src =
    "class C[A = {[B](): None}, B]";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'B'",
    "previous use of 'B'");
}

TEST_F(TypeParamsTest, LambdaTypeInMethodDefaultShadowsLaterTypeParam)
{
  const char* src =
    "class C\n"
    "  fun f[A = {[FOO](FOO): FOO}, Foo]() => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInMethodDefaultShadowsDefaultedTypeParam)
{
  const char* src =
    "class C\n"
    "  fun f[Foo = {[FOO](FOO): FOO}]() => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInTypeAliasDefaultShadowsLaterTypeParam)
{
  const char* src =
    "type T[A = {[B](): None}, B] is A";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'B'",
    "previous use of 'B'");
}

TEST_F(TypeParamsTest, LambdaTypeInLambdaTypeResultShadowsEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f(cb: {(): {[FOO](): None}}) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInLambdaTypeParamShadowsEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f(cb: {({[Foo](): None}): None}) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'Foo'",
    "previous use of 'Foo'");
}

TEST_F(TypeParamsTest, LambdaTypeInConstraintShadowsEnclosing)
{
  const char* src =
    "class C[Foo, B: {[FOO](): None} val]";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInTypeAliasShadowsAliasTypeParam)
{
  const char* src =
    "type T[Foo] is {[FOO](): None}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, ShadowedTypeParamKeepsItsConstraintInLambdaType)
{
  // Foo's constraint names A, which nothing else uses.
  const char* src =
    "class C[A, Foo: Array[A]]\n"
    "  fun f(cb: {[FOO](): None}) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, ShadowedTypeParamKeepsItsConstraintInNestedLambda)
{
  const char* src =
    "class C[A, Foo: Array[A]]\n"
    "  fun f() =>\n"
    "    {() => {[FOO]() => None}}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaShadowsUnreferencedEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    {[FOO]() => None}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, ObjectLiteralMethodShadowsUnreferencedEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    object fun g[Foo]() => None end";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'Foo'",
    "previous use of 'Foo'");
}

TEST_F(TypeParamsTest, ObjectLiteralInObjectLiteralShadowsUnreferencedEnclosing)
{
  const char* src =
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    object fun g() => object fun h[FOO]() => None end end";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, NestedLambdaShadowsEnclosingLambdaTypeParam)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    {[Foo]() => {[FOO]() => None}}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInLambdaShadowsEnclosingLambdaTypeParam)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    {[Foo](cb: {[FOO](): None}) => None}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'FOO'",
    "previous use of 'FOO' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInConstructorSignatureShadowsTypeParam)
{
  const char* src =
    "class C\n"
    "  new create[Bar](cb: {[BAR](): None}) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'BAR'",
    "previous use of 'BAR' differs only by case");
}

TEST_F(TypeParamsTest, LambdaTypeInConstructorDefaultShadowsTypeParam)
{
  const char* src =
    "class C\n"
    "  new create[A, B = {[A](): None}]() => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'A'",
    "previous use of 'A'");
}

TEST_F(TypeParamsTest, LiteralInConstructorDefaultArgumentShadowsTypeParam)
{
  const char* src =
    "class C\n"
    "  new create[Bar](x: Any = {() => {[BAR]() => None}}) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'BAR'",
    "previous use of 'BAR' differs only by case");
}

TEST_F(TypeParamsTest, NestedLambdaInConstructorShadowsMentionedTypeParam)
{
  // The outer lambda mentions Bar, so its anonymous class takes Bar.
  const char* src =
    "class C\n"
    "  new create[Bar]() =>\n"
    "    {(b: Bar) => {[BAR]() => None}}";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'BAR'",
    "previous use of 'BAR' differs only by case");
}

TEST_F(TypeParamsTest, FieldInitialiserReusesConstructorTypeParam)
{
  // A field initialiser can't see a constructor's type parameters.
  const char* srcs[] = {
    "class C\n"
    "  let x: Any = Array[{[BAR](): None} val]\n"
    "  new create[Bar]() => None",
    "class C\n"
    "  let x: Any = {() => {[Bar]() => None}}\n"
    "  new create[Bar]() => None"
  };

  for(const char* src : srcs)
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src);
  }
}

TEST_F(TypeParamsTest, NestedLiteralTypeParamWithOtherName)
{
  const char* srcs[] = {
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    {() => {[Bar]() => None}}",
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    {() => let x: {[Bar](Bar): Bar} = {[Bar](b: Bar): Bar => b}}",
    "class C[Foo]\n"
    "  fun f() =>\n"
    "    object fun g[Bar]() => None end",
    "class C[Foo]\n"
    "  fun h(cb: {[Bar](Bar): Bar}) => None"
  };

  for(const char* src : srcs)
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src);
  }
}

TEST_F(TypeParamsTest, ShadowingLaterPackageTypeDiffersOnlyByCase)
{
  const char* src =
    "class D[FOO]\n"
    "  fun f(x: FOO): FOO => x\n"
    "class Foo";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, ShadowingImportedTypeDiffersOnlyByCase)
{
  add_module("dep", "class Bar");

  const char* unaliased =
    "use \"dep\"\n"
    "class C[BAR]\n"
    "  fun f(x: BAR): BAR => x";

  TEST_ERROR_WITH_NOTE(unaliased,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, ShadowingAliasedImportAllowed)
{
  add_module("dep", "class Bar");

  const char* aliased =
    "use d = \"dep\"\n"
    "class C[Bar]\n"
    "  fun f(x: Bar): Bar => x\n"
    "class D[BAR]\n"
    "  fun f(x: BAR): BAR => x";

  TEST_COMPILE(aliased);
}

TEST_F(TypeParamsTest, UnreferencedConstrainedShadowsBuiltinExact)
{
  const char* src = "class C[String: Any val]";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type is defined here");
}

TEST_F(TypeParamsTest, UnreferencedConstrainedShadowsLaterTypeExact)
{
  const char* src =
    "class D[Foo: Any val]\n"
    "class Foo";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type is defined here");
}

TEST_F(TypeParamsTest, UnreferencedConstrainedShadowsImportedExact)
{
  add_module("dep", "class Bar");

  const char* src =
    "use \"dep\"\n"
    "class E[Bar: Any val]";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type is defined here");
}

TEST_F(TypeParamsTest, UnreferencedConstrainedShadowsBuiltinCase)
{
  const char* src = "class C[StrinG: Any val]";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, UnreferencedConstrainedShadowsLaterTypeCase)
{
  const char* src =
    "class D[FOO: Any val]\n"
    "class Foo";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, UnreferencedConstrainedShadowsImportedCase)
{
  add_module("dep", "class Bar");

  const char* src =
    "use \"dep\"\n"
    "class E[BAR: Any val]";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, UnreferencedConstrainedMethodShadowsBuiltinCase)
{
  const char* src =
    "primitive P\n"
    "  fun f[StrinG: Any val]() => None";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, UnreferencedConstrainedLambdaTypeShadowsBuiltinCase)
{
  const char* src = "type L is {[StrinG: Any val](): None}";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

TEST_F(TypeParamsTest, UnreferencedConstrainedAliasShadowsBuiltinCase)
{
  const char* src = "type Alias[StrinG: Any val] is U8";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter shadows existing type",
    "existing type differs only by case");
}

// Smoke pin for iftype and guard narrowings; a colliding narrowing is
// unreachable in pass_names for valid programs because the original type
// parameter is checked in the same file.
TEST_F(TypeParamsTest, IftypeNarrowingsStillCompile)
{
  const char* src =
    "trait T[A: Any val, B: Any val]\n"
    "  fun f(): U8 =>\n"
    "    iftype A <: U8 then\n"
    "      1\n"
    "    else\n"
    "      2\n"
    "    end\n"

    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype A <: U8 and B <: U8 => 1\n"

    "  fun h(): U8 => 0\n"
    "  fun h(): U8 iftype A <: U8 or A <: U16 => 1\n"

    "  fun lit(): U8 =>\n"
    "    let l = {(): U8 =>\n"
    "      iftype A <: U8 then 1 else 2 end\n"
    "    }\n"
    "    l()\n"

    "class C is T[U8, U8]\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, AliasDefaultNamesItsOwnAliasWithArgument)
{
  // G is G[G[U8]], which is U8.
  const char* src =
    "type G[X = G[U8]] is X\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: G = 42\n"
    "    let y: U8 = x";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, AliasDefaultNamesItsOwnAliasWithLaterDefault)
{
  // G[U8] is G[U8, G[Array[U8], U8]], which is G[Array[U8], U8], which is U8.
  const char* src =
    "type G[X, Y = G[Array[X], U8]] is Y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: G[U8] = 42\n"
    "    let y: U8 = x";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, ClassDefaultNamesItsOwnClassWithArgument)
{
  const char* src =
    "class C[X = C[U8]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultNeedsAnotherDefaultOfItsOwnType)
{
  // X's default needs Y's default, not its own: C is C[C[U8, U8], U8], and
  // G is G[G[U8, U8], U8], which is (U8 | U8 | U8).
  const char* src =
    "class C[X = C[U8], Y = U8]\n"
    "type G[X = G[U8], Y = U8] is (X | Y)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let g: G = U8(1)\n"
    "    let y: U8 = g";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultsThatNameEachOtherWithArguments)
{
  // A is A[B[U8]] and B is B[A[B[U8]]], in either order of definition.
  const char* srcs[] = {
    "class A[X = B[U8]]\n"
    "class B[Y = A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A = A\n"
    "    let b: B = B",

    "class B[Y = A]\n"
    "class A[X = B[U8]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A = A\n"
    "    let b: B = B"
  };

  for(auto src : srcs)
  {
    SCOPED_TRACE(src);
    TEST_COMPILE_IR(src);
  }
}

TEST_F(TypeParamsTest, AliasDefaultThatNeedsItself)
{
  // G is G[G], which is G[G[G]], without end. The definition is an error
  // even when nothing uses it.
  const char* src =
    "type G[X = G] is X\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "default type argument for 'X' depends on itself");
}

TEST_F(TypeParamsTest, ClassDefaultThatNeedsItself)
{
  const char* src =
    "class C[X = C]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "default type argument for 'X' depends on itself");
}

TEST_F(TypeParamsTest, ClassDefaultThatNeedsItselfWhenUsed)
{
  const char* src =
    "class C[X = C]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: (C | None) = None";

  TEST_ERRORS_1(src, "default type argument for 'X' depends on itself");
}

TEST_F(TypeParamsTest, ClassDefaultsThatNeedEachOther)
{
  const char* src =
    "class A[X = B]\n"
    "class B[Y = A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "default type argument for 'X' depends on itself",
    "this use needs the default before the default is resolved");
}

TEST_F(TypeParamsTest, AliasDefaultsThatNeedEachOther)
{
  const char* src =
    "type A[X = B] is X\n"
    "type B[Y = A] is Y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "default type argument for 'X' depends on itself",
    "this use needs the default before the default is resolved");
}

TEST_F(TypeParamsTest, AliasAndClassDefaultsThatNeedEachOther)
{
  const char* src =
    "type A[X = B] is X\n"
    "class B[Y = A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "default type argument for 'X' depends on itself",
    "this use needs the default before the default is resolved");
}

TEST_F(TypeParamsTest, DefaultUseWithTooFewTypeArguments)
{
  // The C in Y's default has no argument for X, which has no default. It
  // never needs Y's default.
  const char* src =
    "class C[X, Y = C]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "not enough type arguments");
}

// Call-site inference widens a capability inferred from direct positions to
// the unique most specific one the constraint allows. See
// ponylang/ponyc#7421.

TEST_F(TypeParamsTest, InferredRefAndValWidenToBoxConstraint)
{
  // ref and val are each subtypes of box, the only capability allowed.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: Array[U8] ref = Array[U8]\n"
    "    let v: Array[U8] val = recover val Array[U8] end\n"
    "    foo(r)\n"
    "    foo(v)\n"

    "  fun foo[A: Array[U8] box](x: A) => None";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredEphemeralIsoWidensToBoxConstraint)
{
  // iso^ can be passed as box, the only capability allowed.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: Array[U8] iso = recover iso Array[U8] end\n"
    "    foo(consume i)\n"

    "  fun foo[A: Array[U8] box](x: A) => None";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredTrnLocalSatisfiesReadConstraint)
{
  // A trn local passes as trn!, which is box, so A is Array[U8] box.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: Array[U8] trn = recover trn Array[U8] end\n"
    "    foo(t)\n"

    "  fun foo[A: Array[U8] #read](x: A) => None";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredIsoDoesNotWidenToBoxConstraint)
{
  // A non-ephemeral iso doesn't subtype box.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: Array[U8] iso = recover iso Array[U8] end\n"
    "    foo(i)\n"

    "  fun foo[A: Array[U8] box](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, InferredEphemeralIsoIsAmbiguousInReadConstraint)
{
  // iso^ subtypes both ref and val, neither of which is more specific.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: Array[U8] iso = recover iso Array[U8] end\n"
    "    foo(consume i)\n"

    "  fun foo[A: Array[U8] #read](x: A) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, InferredNestedPositionDoesNotWiden)
{
  // Array's type argument is invariant: A must be Array[U8] ref exactly,
  // which isn't box.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let xs: Array[Array[U8] ref] = Array[Array[U8] ref]\n"
    "    foo(xs)\n"

    "  fun foo[A: Array[U8] box](xs: Array[A]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, InferredTypeParamWidensToBoxConstraint)
{
  // B #read widens to B box, which satisfies Named box.
  const char* src =
    "interface Named\n"
    "  fun box name(): String\n"
    "primitive Q\n"
    "  fun h[A: Named box](a: A): String => a.name()\n"
    "  fun g[B: Named #read](b: B): String => h(b)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredRefWidensToMemberOfMixedUnionConstraint)
{
  // Only String box among the union's members accepts a String ref.
  const char* src =
    "primitive Q\n"
    "  fun f[A: (String box | Array[U8] val)](a: A) => None\n"
    "  fun g(s: String ref) => f(s)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredRefWidensToTagConstraint)
{
  // ref is a subtype of tag, the only capability allowed.
  const char* src =
    "primitive Q\n"
    "  fun f[A: String tag](a: A) => None\n"
    "  fun g(r: String ref) => f(r)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredEphemeralTrnWidensToBoxConstraint)
{
  // trn^ can be passed as box, the only capability allowed.
  const char* src =
    "primitive Q\n"
    "  fun f[A: String box](a: A) => None\n"
    "  fun g(t: String trn) => f(consume t)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredEphemeralTrnIsAmbiguousInReadConstraint)
{
  // trn^ subtypes both ref and val, neither of which is more specific.
  const char* src =
    "primitive Q\n"
    "  fun f[A: String #read](a: A) => None\n"
    "  fun g(t: String trn) => f(consume t)";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, InferredWidensAcrossTwoArguments)
{
  // The bound is String val, from v, and the consumed iso fits it; both fit
  // String box.
  const char* src =
    "primitive Q\n"
    "  fun f[A: String box](a: A, b: A) => None\n"
    "  fun g(v: String val, i: String iso) => f(v, consume i)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredConstructorTypeArgWidens)
{
  // Constructor type arguments widen the same way.
  const char* src =
    "class Holder[A: String box]\n"
    "  new create(a: A) => None\n"
    "primitive Q\n"
    "  fun g(r: String ref) => Holder(r)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferenceKeepsDefaultForEphemeralIsoArgument)
{
  // An iso^ argument can be passed as the default String box, and widening
  // String iso within #read would be ambiguous, so inference keeps the
  // default.
  const char* src =
    "primitive Q\n"
    "  fun f[A: String #read = String box](x: A) => None\n"
    "  fun g(i: String iso) => f(consume i)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredConcreteTypeParamWidensToBoxConstraint)
{
  // B is always String ref, so A = B box is String box when g is
  // instantiated.
  const char* src =
    "primitive Q\n"
    "  fun take_box[A: String box](s: A): USize => 0\n"
    "  fun g[B: String ref](b: B): USize => take_box(b)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredUnionArgumentWidensToBoxConstraint)
{
  // Each member widens to box: (C1 box | C2 box) satisfies Named box.
  const char* src =
    "interface Named\n"
    "  fun box name(): String\n"
    "class C1\n"
    "  fun box name(): String => \"c1\"\n"
    "class C2\n"
    "  fun box name(): String => \"c2\"\n"
    "primitive Q\n"
    "  fun f[A: Named box](a: A) => None\n"
    "  fun g(x: (C1 ref | C2 ref)) => f(x)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredAliasArgumentWidensToBoxConstraint)
{
  // BS unfolds to (String val | Array[U8] val), which widens to box.
  const char* src =
    "type BS is (String val | Array[U8] val)\n"
    "primitive Q\n"
    "  fun f[A: (String box | Array[U8] box)](a: A) => None\n"
    "  fun g(x: BS) => f(x)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredWidensForConstraintNamingTheTypeParam)
{
  // Same[A] box names A, so each candidate is judged with itself as A.
  const char* src =
    "interface Same[T]\n"
    "  fun box same(that: box->T): Bool\n"
    "class C\n"
    "  fun box same(that: C box): Bool => true\n"
    "primitive Q\n"
    "  fun f[A: Same[A] box](a: A) => None\n"
    "  fun g(c: C ref) => f(c)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferenceKeepsIsoForEphemeralIsoArgumentInSendConstraint)
{
  // String iso satisfies #send, so inference keeps it rather than the
  // String val default, and a returns as String iso^.
  const char* src =
    "primitive Q\n"
    "  fun f[A: String #send = String val](a: A): A^ => consume a\n"
    "  fun g(i: String iso): String iso^ => f(consume i)";

  TEST_COMPILE(src);
}

// A viewpoint type argument has to give the constraint's exact capability
// for every capability its left side can have. See ponylang/ponyc#7573.

TEST_F(TypeParamsTest, ViewpointTypeArgDoesNotSatisfyBoxConstraint)
{
  // K->String trn is String trn when K is ref.
  const char* src =
    "class Holder[A: String box]\n"
    "primitive Mk[K: Any #read]\n"
    "  fun make(): Holder[K->String trn] => Holder[K->String trn]";

  // Both the result type and the constructor call are rejected.
  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeParamsTest, ViewpointTypeArgDoesNotSatisfyTagConstraint)
{
  // K->String iso is String iso when K is ref.
  const char* src =
    "class Holder[A: String tag]\n"
    "primitive Mk[K: Any #read]\n"
    "  fun make(): Holder[K->String iso] => Holder[K->String iso]";

  // Both the result type and the constructor call are rejected.
  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeParamsTest, ViewpointTypeArgSatisfiesValConstraint)
{
  // K->String val is String val for every capability K can have.
  const char* src =
    "class Holder[A: String val]\n"
    "primitive Mk[K: Any #read]\n"
    "  fun make(): Holder[K->String val] => Holder[K->String val]";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredViewpointWidensToBoxConstraint)
{
  // _s is this->String ref, which every receiver can pass as String box.
  const char* src =
    "class C\n"
    "  let _s: String ref = String\n"
    "  fun box f(): USize => take_box(_s)\n"
    "  fun box take_box[A: String box](s: A): USize => 0";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ThisViewpointTypeArgDoesNotSatisfyBoxConstraint)
{
  // this->String ref is String ref when this is ref.
  const char* src =
    "class Holder[A: String box]\n"
    "class C\n"
    "  fun box f(): Holder[this->String ref] => Holder[this->String ref]";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeParamsTest, ViewpointTypeArgSatisfiesReadConstraint)
{
  // K->String ref is String ref, val or box, each in #read.
  const char* src =
    "class Holder[A: String #read]\n"
    "primitive Mk[K: Any #read]\n"
    "  fun make(): Holder[K->String ref] => Holder[K->String ref]";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ViewpointTypeArgTrnDoesNotSatisfyReadConstraint)
{
  // K->String trn is String trn when K is ref, and trn isn't in #read.
  const char* src =
    "class Holder[A: String #read]\n"
    "primitive Mk[K: Any #read]\n"
    "  fun make(): Holder[K->String trn] => Holder[K->String trn]";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeParamsTest, InferredViewpointResultIsWidened)
{
  // id(_s) infers A = String box, not this->String ref, so it returns a
  // String box.
  const char* src =
    "class C\n"
    "  let _s: String ref = String\n"
    "  fun box f(): this->String ref => id(_s)\n"
    "  fun box id[A: String box](s: A): A => s";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, InferredOptionalViewpointWidensToUnionConstraint)
{
  // (this->String ref | None) widens its viewpoint to String box and keeps
  // None val.
  const char* src =
    "class C\n"
    "  var _s: (String ref | None) = None\n"
    "  fun box f(): USize => take(_s)\n"
    "  fun box take[A: (String box | None)](a: A): USize => 0";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, InferredTypeParamViewpointWidensToBoxConstraint)
{
  // _a is this->A, whose right side is a type parameter.
  const char* src =
    "class C[A: Any ref]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun box f(): USize => take_box(_a)\n"
    "  fun box take_box[B: Any box](b: B): USize => 0";

  TEST_COMPILE(src);
}
