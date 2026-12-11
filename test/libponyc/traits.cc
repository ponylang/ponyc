#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>

#include "util.h"

#include <string>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_ERROR_WITH_NOTE(src, primary, note) \
  { const char* errs[] = {primary, NULL}; \
    const char* frame_strs[] = {note, NULL}; \
    const char** frames[] = {frame_strs, NULL}; \
    DO(test_expected_error_frames(src, "expr", errs, frames)); }
// Provided method bodies are attached after the expr pass.
#define TEST_EQUIV(src, expect) \
  DO(test_equiv(src, "completeness", expect, "completeness"))


class TraitsTest : public PassTest
{};


// Basics

TEST_F(TraitsTest, InheritMethod)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32\n"

    "trait T2 is T1";

  const char* expect =
    "trait T1\n"
    "  fun f(): U32\n"

    "trait T2 is T1\n"
    "  fun f(): U32";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, TransitiveTraits)
{
  const char* src =
    "trait T1\n"
    "  fun f1(): U32\n"

    "trait T2 is T1\n"
    "  fun f2(): Bool\n"

    "trait T3 is T2";

  const char* expect =
    "trait T1\n"
    "  fun f1(): U32\n"

    "trait T2 is T1\n"
    "  fun f2(): Bool\n"
    "  fun f1(): U32\n"

    "trait T3 is T2\n"
    "  fun f2(): Bool\n"
    "  fun f1(): U32";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, CannotProvideClass)
{
  const char* src =
    "class C1\n"
    "class C2 is C1";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, SingleTraitLoop)
{
  const char* src =
    "trait T is T\n"
    "class C is T";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiTraitLoop)
{
  const char* src =
    "trait T1 is T2\n"
    "trait T2 is T3\n"
    "trait T3 is T1";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, TraitAndClassNamesDontClash)
{
  const char* src =
    "trait T\n"
    "  fun f(y: U32): U32 => y\n"

    "class C is T\n"
    "  var y: Bool = false";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, TraitMethodAndCLassFieldNamesDoClash)
{
  const char* src =
    "trait T\n"
    "  fun f()\n"

    "class C is T\n"
    "  var f: Bool = false";

  TEST_ERROR(src);
}


// Multiple inheritance without a local definition

TEST_F(TraitsTest, MultiInheritNoLocal)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(x: A, y: U32 = 1): B\n"

    "trait T2\n"
    "  fun f(x: A, y: U32 = 1): B\n"

    "trait T3 is (T1 & T2)";

  const char* expect =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(x: A, y: U32 = 1): B\n"

    "trait T2\n"
    "  fun f(x: A, y: U32 = 1): B\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(x: A, y: U32 = 1): B";

    TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, MultiInheritNoLocalParamTypeFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(x: B)\n"

    "trait T3 is T1, T2";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiInheritNoLocalParamNameFail)
{
  const char* src =
    "trait A\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(y: A)\n"

    "trait T3 is T1, T2";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiInheritNoLocalParamDefaultValueFail)
{
  const char* src =
    "trait T1\n"
    "  fun f(x: U32 = 1)\n"

    "trait T2\n"
    "  fun f(x: U32 = 2)\n"

    "trait T3 is T1, T2";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiInheritNoLocalReturnTypeFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(): A\n"

    "trait T2\n"
    "  fun f(): B\n"

    "trait T3 is T1, T2";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiInheritNoLocalErrorsFail)
{
  const char* src =
    "trait T1\n"
    "  fun f() ?\n"

    "trait T2\n"
    "  fun f()\n"

    "trait T3 is T1, T2";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiInheritNoLocalCapFail)
{
  const char* src =
    "trait T1\n"
    "  fun box f()\n"

    "trait T2\n"
    "  fun ref f()\n"

    "trait T3 is T1, T2";

  TEST_ERROR(src);
}


// Contra- and co-variance

TEST_F(TraitsTest, ParamWrongTypeFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2 is T1\n"
    "  fun f(x: B)";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ReturnWrongTypeFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(): A\n"

    "trait T2 is T1\n"
    "  fun f(): B";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, ParamContravariance)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2 is T1\n"
    "  fun f(x: AB)";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ParamCovarianceFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: AB)\n"

    "trait T2 is T1\n"
    "  fun f(x: A)";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiParamContravariance)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(x: AB)\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(x: AB)";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, MultiParamCovarianceFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(x: AB)\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(x: A)";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, IndependentParamContravariance)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(x: B)\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(x: AB)";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ReturnCovariance)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(): AB\n"

    "trait T2 is T1\n"
    "  fun f(): A";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ReturnContravarianceFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(): A\n"

    "trait T2 is T1\n"
    "  fun f(): AB";

  TEST_ERROR(src);
}


// Default bodies

TEST_F(TraitsTest, ClassGetsTraitBody)
{
  // Need to explicitly state C.create() as otherwise it's added AFTER the
  // functions from T and our ASTs won't match

  const char* src =
    "trait T\n"
    "  fun f(): U32 => 1\n"
    "class C is T\n"
    "  new create() => true";

  const char* expect =
    "trait T\n"
    "  fun f(): U32 => 1\n"
    "class C is T\n"
    "  new create() => true\n"
    "  fun f(): U32 => 1";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, ClassBodyNotOverriddenByTrait)
{
  const char* src =
    "trait T\n"
    "  fun f(): U32 => 1\n"
    "class C is T\n"
    "  fun f(): U32 => 2";

  TEST_COMPILE(src);

  ast_t* f = lookup_member("C", "f");
  ASSERT_ID(TK_FUN, f);

  lexint_t* value = ast_int(ast_child(ast_childidx(f, 7)));

  ASSERT_EQ(0, value->high);
  ASSERT_EQ(2, value->low);
}


TEST_F(TraitsTest, NoBodyFail)
{
  const char* src =
    "trait T\n"
    "  fun f(): U32\n"
    "class C is T";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, AmbiguousBodyTrait)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2\n"
    "  fun f(): U32 => 2\n"

    "trait T3 is (T1 & T2)";

  const char* expect =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2\n"
    "  fun f(): U32 => 2\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(): U32\n";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, AmbiguousBodyClassFail)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"
    "trait T2\n"
    "  fun f(): U32 => 2\n"
    "class C is (T1 & T2)";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, AmbiguousBodyPropogates)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"
    "trait T2\n"
    "  fun f(): U32 => 2\n"
    "trait T3\n"
    "  fun f(): U32 => 3\n"

    "trait T12 is (T1 & T2)\n"

    "class C is (T12 & T3)";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, ParentOverridesGrandparentBody)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2 is T1\n"
    "  fun f(): U32 => 2\n"

    "class C is T2\n"
    "  new create() => true";

  const char* expect =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2 is T1\n"
    "  fun f(): U32 => 2\n"

    "class C is T2\n"
    "  new create() => true\n"
    "  fun f(): U32 => 2";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, DiamondInheritance)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2 is T1\n"
    "trait T3 is T1\n"

    "class C is (T2 & T3)\n"
    "  new create() => true";

  const char* expect =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2 is T1\n"
    "  fun f(): U32 => 1\n"

    "trait T3 is T1\n"
    "  fun f(): U32 => 1\n"

    "class C is (T2 & T3)\n"
    "  new create() => true\n"
    "  fun f(): U32 => 1";

  TEST_EQUIV(src, expect);
}

TEST_F(TraitsTest, DefaultUsedInIntersection)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32\n"

    "trait T2\n"
    "  fun f(): U32 =>\n"
    "    let x: U32 = 1\n"
    "    x\n"

    "class C is (T1 & T2)\n";

  TEST_COMPILE(src);
}


// Method variety

TEST_F(TraitsTest, ClassInheritFunction)
{
  const char* src =
    "trait T\n"
    "  fun f() => None\n"

    "class C is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ClassInheritBehaviourFail)
{
  const char* src =
    "trait T\n"
    "  be f() => None\n"

    "class C is T";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, PrimitiveInheritFunction)
{
  const char* src =
    "trait T\n"
    "  fun f() => None\n"

    "primitive P is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, PrimitiveInheritBehaviourFail)
{
  const char* src =
    "trait T\n"
    "  be f() => None\n"

    "primitive P is T";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, ActorInheritFunction)
{
  const char* src =
    "trait T\n"
    "  fun f() => None\n"

    "actor A is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ActorInheritBehaviour)
{
  const char* src =
    "trait T\n"
    "  be f() => None\n"

    "actor A is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, LetInFunction)
{
  const char* src =
    "trait T\n"
    " fun foo() =>\n"
    "   let x: U32 = 0\n"

    "class Baz is T\n"
    "class Bar is T\n";

  // Tests #684. Issue only kicks in expr pass when
  // let single assignment is checked, but test seems
  // to belong here as fix is in traits.c.
  DO(test_compile(src, "expr"));
}


TEST_F(TraitsTest, TypeargInFunction)
{
  const char* src =
    "trait T[A]\n"
    " fun foo(x: A): A =>\n"
    "   consume x\n"

    "class Baz is T[U32]\n"
    " fun bar(): U32 => foo(U32(0))\n";

  // Tests typearg reification in methods inherited from parameterised traits.
  DO(test_compile(src, "expr"));
}


TEST_F(TraitsTest, TypeargInFunction2)
{
  const char* src =
    "trait T1\n"
    " new val create()\n"

    "trait T2\n"

    "primitive P is (T1 & T2)\n"

    "trait T3[A: T1 val]\n"
    " fun foo(): A =>\n"
    "   A\n"

    "class Baz is T3[P]\n"
    " fun bar(): P => foo()\n";

  // Tests typearg reification in methods inherited from parameterised traits.
  DO(test_compile(src, "expr"));
}


TEST_F(TraitsTest, TypeParamRefBeforeTypeParam)
{
  const char* src =
    "trait T\n"
    "  fun f[X: Y, Y: U32]() => None\n"

    "class C is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, InterfaceStructuralMissingSpecializations)
{
  const char* src =
    "interface Describable[A: Any val]\n"
    "  fun describe(): None\n"
    "  fun describe(): None iftype A <: Stringable val\n"

    "class Container[A: Any val]\n"
    "  fun describe(): None => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: Describable[U32] = Container[U32]";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, LocalMethodGroupAcceptsEquivalentInheritedGuard)
{
  const char* src =
    "trait Group[A: Any val]\n"
    "  fun check(): U64 => 10\n"
    "  fun check(): U64 iftype A <: First => 20\n"

    "primitive Combined[A: Any val] is Group[A]\n"
    "  fun check(): U64 => 30\n"
    "  fun check(): U64 iftype A <: Second => 40\n"

    "interface val First\n"
    "  fun value(): U8\n"

    "interface val Second\n"
    "  fun value(): U8";

  DO(test_compile(src, "verify"));
}


// Member shadowing

TEST_F(TraitsTest, ParamShadowsOwnMethod)
{
  const char* src =
    "actor A\n"
    "  fun foo(foo: U32) => None";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ParamShadowsOwnField)
{
  const char* src =
    "class A\n"
    "  let x: U32 = 0\n"
    "  fun foo(x: U32) => None";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ParamShadowsInheritedMethod)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create(apply: {(): USize}) => None";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, LocalShadowsInheritedMethod)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create() =>\n"
    "    let apply: USize = 10";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ProvidedBodyLocalNamedLikeProviderMethod)
{
  // The default body is written in the interface, where `name` is only a
  // local.
  const char* src =
    "interface ShadowWarrior\n"
    "  fun boo(): String =>\n"
    "    let name: String = \"abc\"\n"
    "    name\n"

    "class X is ShadowWarrior\n"
    "  fun name(): String => \"X\"";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, ProvidedDefaultParamNamedLikeProviderMethod)
{
  const char* src =
    "trait T\n"
    "  fun f(y: U8): U8 => y\n"

    "class C is T\n"
    "  fun y(): U8 => 2";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, ProvidedAbstractParamNamedLikeSubtraitMethod)
{
  // The parameter is written in T, where nothing else is named `y`.
  const char* src =
    "trait T\n"
    "  fun f(y: U8): U8\n"

    "trait S is T\n"
    "  fun y(): U8 => 2";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, ProvidedBodyLocalDiffersByCaseFromProviderMethod)
{
  const char* src =
    "trait T\n"
    "  fun f(): U8 =>\n"
    "    let fOo: U8 = 1\n"
    "    fOo\n"

    "class C is T\n"
    "  fun foo(): U8 => 2";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, OwnMemberOfMixedMethodGroupShadowsMethod)
{
  // The class declares its own `f` next to the specialization it gets from
  // G, so its own body is still checked.
  const char* src =
    "trait G[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U32 val => 7\n"

    "class D[A: Any val] is G[A]\n"
    "  fun f(): U8 =>\n"
    "    let g: U8 = 1\n"
    "    g\n"
    "  fun g(): U8 => 9";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, SubtraitBodyLocalShadowsParentMethod)
{
  // A body written in the subtrait is checked against the methods the
  // subtrait gets from its parent.
  const char* src =
    "trait T\n"
    "  fun f(): String => \"t\"\n"

    "trait S is T\n"
    "  fun g(): String =>\n"
    "    let f = \"x\"\n"
    "    f";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, NoShadowInLambda)
{
  const char* src =
    "interface Foo\n"
    "  fun name(): String => \"Foo\"\n"

    "class Bar is Foo\n"
    "  new create() =>\n"
    "    let f = {(name: String): String => name}";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, InheritedMethodNoConflict)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, CaseInsensitiveClashWithInheritedMethod)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create() =>\n"
    "    let Apply: USize = 10";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, MatchCaptureShadowsInheritedMethod)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create() =>\n"
    "    match USize(10)\n"
    "    | let apply: USize => None\n"
    "    end";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ParamShadowsInheritedBehaviour)
{
  const char* src =
    "trait Foo\n"
    "  be run()\n"

    "actor Bar is Foo\n"
    "  be run() => None\n"
    "  fun foo(run: U32) => None";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ParamShadowsInheritedMethodGroup)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  fun bar(): None => None\n"
    "  fun bar(): None iftype A <: Stringable val => None\n"
    "  fun baz(bar: U32) => None";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiInheritGenericMethodClassTypeParamSameName)
{
  const char* src =
    "trait T1\n"
    "  fun f[T: Any val](x: T): T\n"

    "trait T2\n"
    "  fun f[T: Any val](x: T): T => x\n"

    "class C[T: Any val] is (T1 & T2)";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, MultiInheritGenericMethodTypeParamNameOnlyNoBody)
{
  // The two declarations differ only in the name of their type parameter, so
  // they are one signature (#6733); with no body from either trait, the class
  // has none.
  const char* src =
    "trait T1\n"
    "  fun f[T: Any val](x: T): T\n"

    "trait T2\n"
    "  fun f[U: Any val](x: U): U\n"

    "class C is (T1 & T2)";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, MultiInheritGenericClassVsMethodTypeParamFail)
{
  // In T1's copy, x has the class's T. In T2's copy, x has the method's own T.
  const char* src =
    "trait T1[X: Any val]\n"
    "  fun f[T: Any val](x: X): X\n"

    "trait T2\n"
    "  fun f[T: Any val](x: T): T => x\n"

    "class C[T: Any val] is (T1[T] & T2)";

  const char* errs[] = {"clashing definitions for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, MultiInheritGenericMethodDifferentTypeParamPositionFail)
{
  // The parameter has the method's first type parameter in T1 and its second
  // in T2.
  const char* src =
    "trait T1\n"
    "  fun f[A: Any val, B: Any val](x: A): A\n"

    "trait T2\n"
    "  fun f[A: Any val, B: Any val](x: B): B\n"

    "class C is (T1 & T2)";

  const char* errs[] = {"clashing definitions for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, MultiInheritGenericObjectLiteralVsMethodTypeParamFail)
{
  // The object literal's R is copied from make's R. It is the object
  // literal's own type parameter, not a method's, so A's copy of g, whose
  // parameter has the object literal's R, clashes with B's copy, whose
  // parameter has g's own Q.
  const char* src =
    "trait A[T: Any val]\n"
    "  fun g[Q: Any val](x: T): None\n"

    "trait B\n"
    "  fun g[Q: Any val](x: Q): None => None\n"

    "primitive Maker\n"
    "  fun make[R: Any val](): A[R] =>\n"
    "    object is (A[R] & B) end";

  const char* errs[] = {"clashing definitions for method 'g'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, MultiInheritGenericMethodTypeParamEphemeralFail)
{
  // Both parameters have the method's first type parameter, but only T1's is
  // ephemeral.
  const char* src =
    "trait T1\n"
    "  fun f[A: Any val](x: A^)\n"

    "trait T2\n"
    "  fun f[A: Any val](x: A)\n"

    "class C is (T1 & T2)";

  const char* errs[] = {"clashing definitions for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, SpecializationGuardOnDifferentTypeParamIsNotSubtype)
{
  // The interface's specialization guards its first type parameter, A. C's
  // guards its second, which C also names A.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val\n"

    "class C\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 => 0\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 iftype A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedMethodPackageQualifiedNameKeepsMeaning)
{
  // Inside f, `R` is the method's type parameter and `l.R` is lib's
  // primitive. Both keep those meanings in C's copy, though C has its own `R`.
  add_module("lib",
    "primitive R\n"
    "  fun v(): U8 => 7");

  const char* src =
    "use l = \"lib\"\n"

    "trait T\n"
    "  fun f[R: Any val](r: R): U8 =>\n"
    "    let g = {(): U8 => let x: l.R = l.R; x.v()}\n"
    "    g()\n"

    "class C[R: Any val] is T";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnDifferentTypeParamIsNotSubtypeInIsect)
{
  // Like SpecializationGuardOnDifferentTypeParamIsNotSubtype, through an
  // intersection that contains C.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val\n"

    "interface J\n"
    "  fun g(): U8\n"

    "class C\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 => 0\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 iftype A <: U32 val => 1\n"
    "  fun g(): U8 => 2\n"

    "primitive P\n"
    "  fun apply(c: (C & J)) =>\n"
    "    let i: I = c\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, SpecializationGuardOnOtherTypeIsNotSubtype)
{
  // The guards test the same type parameter against different types.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](a: A): U8\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U32 val\n"

    "class C\n"
    "  fun f[A: Any val](a: A): U8 => 0\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U16 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationMatchingGuardOtherSignatureNotSubtype)
{
  // D's specialization has J's guard, but returns a type J's doesn't allow.
  const char* src =
    "interface J\n"
    "  fun g[A: Any val](): (U8 | None)\n"
    "  fun g[A: Any val](): U8 iftype A <: U32 val\n"

    "class D\n"
    "  fun g[A: Any val](): (U8 | None) => None\n"
    "  fun g[A: Any val](): (U8 | None) iftype A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: J = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'g' is missing a required specialization",
    "this specialization has the required guard but an incompatible "
      "signature",
    "None val is not a subtype of U8 val",
    "not every element of (U8 val | None val) is a subtype of U8 val",
    "method result (U8 val | None val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationGuardOnOtherTypeTwoTypeParamsIsNotSubtype)
{
  // The guards test the type parameter in the same position, with different
  // types.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val\n"

    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U16 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationWithFewerTypeParamsIsNotSubtype)
{
  // Guards are matched by type parameter position, so the guard of a
  // specialization with a different number of type parameters isn't compared.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A): U8\n"
    "  fun f[A: Any val, B: Any val](a: A): U8 iftype A <: U32 val\n"

    "class C\n"
    "  fun f[A: Any val](a: A): U8 => 0\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "methods have a different number of type parameters",
    "method 'f' has an incompatible signature",
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    "this specialization has a different number of type parameters, so its "
      "guard was not compared",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, AndGuardOnOtherTypeParamsIsNotSubtype)
{
  // Both of the inherited guard's clauses test B, while the interface's test
  // A and B. Both type parameters are narrowed to U32, but they are different
  // type parameters.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U32 val\n"

    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype B <: U32 val and B <: U32 val => 1\n"

    "class C is T\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, AndGuardClausesInOtherOrderIsSubtype)
{
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U8 val and B <: U8 val\n"

    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype B <: U8 val and A <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, AndGuardClausesWithDifferentTypesInOtherOrderIsSubtype)
{
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U8 val\n"

    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype B <: U8 val and A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnClassTypeParamIsNotSubtype)
{
  // I's guard tests f's first type parameter. C's tests C's own type
  // parameter, which is U8 in C[U8], the type I's guard compares A against.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U8 val\n"

    "class C[A: Any val]\n"
    "  fun f[X: Any val, B: Any val](a: X, b: B): U8 => 0\n"
    "  fun f[X: Any val, B: Any val](a: X, b: B): U8 iftype A <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C[U8]\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationGuardOnTypeArgIsNotSubtype)
{
  // Both guards test the type's own type parameter, which is U32 for I and
  // String for C.
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply(c: C[String]) =>\n"
    "    let i: I[U32] = c\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationGuardOnNarrowedTypeParamIsSubtype)
{
  // Inside the iftype, A is narrowed, and C[A] is an I[A].
  const char* src =
    "interface Showable\n"
    "  fun show(): U8\n"

    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val](c: C[A]) =>\n"
    "    iftype A <: Showable val then\n"
    "      let i: I[A] = c\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnOtherNarrowedTypeParamIsNotSubtype)
{
  // Inside the iftypes, c is a C[B], which is not an I[A].
  const char* src =
    "interface Showable\n"
    "  fun show(): U8\n"

    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]) =>\n"
    "    iftype A <: Showable val then\n"
    "      iftype B <: Showable val then\n"
    "        let i: I[A] = c\n"
    "      end\n"
    "    end\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationGuardOnTypeParamsNarrowedToSameTypeIsSubtype)
{
  // Inside the iftypes, A and B are both U32, so a C[B] is an I[A].
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]) =>\n"
    "    iftype A <: U32 val then\n"
    "      iftype B <: U32 val then\n"
    "        let i: I[A] = c\n"
    "      end\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnEnclosingGuardNarrowingsIsSubtype)
{
  // In apply's specialization, A and B are both U32, so a C[B] is an I[A].
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U8 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]): U8 => 0\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]): U8\n"
    "    iftype A <: U32 val and B <: U32 val\n"
    "  =>\n"
    "    let i: I[A] = c\n"
    "    i.f()\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnMixedEnclosingNarrowingsIsSubtype)
{
  // A is narrowed by apply's guard and B by an iftype in its body. Both are
  // U32, so a C[B] is an I[A].
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U8 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]): U8 => 0\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]): U8 iftype A <: U32 val =>\n"
    "    iftype B <: U32 val then\n"
    "      let i: I[A] = c\n"
    "      i.f()\n"
    "    else\n"
    "      0\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, TupleGuardWithRenamedTypeParamsIsSubtype)
{
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B) <: (U32 val, U32 val)\n"

    "class C\n"
    "  fun f[X: Any val, Y: Any val](a: X, b: Y): U8 => 0\n"
    "  fun f[X: Any val, Y: Any val](a: X, b: Y): U8\n"
    "    iftype (X, Y) <: (U32 val, U32 val) => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, TupleGuardOnTypeParamsInOtherOrderIsNotSubtype)
{
  // C's guard tests its second type parameter, then its first.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B) <: (U32 val, U32 val)\n"

    "class C\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 => 0\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8\n"
    "    iftype (A, B) <: (U32 val, U32 val) => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, TupleGuardOnClassTypeParamIsNotSubtype)
{
  // C's guard tests C's own type parameter where I's tests f's first type
  // parameter.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B) <: (U8 val, U8 val)\n"

    "class C[Z: Any val]\n"
    "  fun f[X: Any val, Y: Any val](a: X, b: Y): U8 => 0\n"
    "  fun f[X: Any val, Y: Any val](a: X, b: Y): U8\n"
    "    iftype (Z, Y) <: (U8 val, U8 val) => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C[U8]\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, OrGuardClausesInOtherOrderIsSubtype)
{
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"

    "interface val Sized\n"
    "  fun size(): USize\n"

    "interface I[A: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: Named or A <: Sized\n"

    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Sized or A <: Named => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I[String] = C[String]\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, TupleGuardWithDifferentArityIsNotSubtype)
{
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B) <: (U32 val, U32 val)\n"

    "class C[Z: Any val]\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B, Z) <: (U32 val, U32 val, U32 val) => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C[U32]\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SecondSpecializationMatchingGuardOtherSignatureNotSubtype)
{
  // D's second specialization has J's guard, but returns a type J's doesn't
  // allow. The first returns a different type, so the test fails if the first
  // is reported: the expected frames name (U8 val | None val).
  const char* src =
    "interface J\n"
    "  fun g[A: Any val](): (U8 | None)\n"
    "  fun g[A: Any val](): U8 iftype A <: U32 val\n"

    "class D\n"
    "  fun g[A: Any val](): (U8 | None) => None\n"
    "  fun g[A: Any val](): (U8 | String) iftype A <: U16 val => 2\n"
    "  fun g[A: Any val](): (U8 | None) iftype A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: J = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'g' is missing a required specialization",
    "this specialization has the required guard but an incompatible "
      "signature",
    "None val is not a subtype of U8 val",
    "not every element of (U8 val | None val) is a subtype of U8 val",
    "method result (U8 val | None val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, AndGuardWithFewerClausesIsNotSubtype)
{
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"

    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U8 val and B <: U8 val and A <: Named\n"

    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype B <: U8 val and A <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationWithExtraDefaultedTypeParamIsNotSubtype)
{
  // D's specialization has I's guard but an extra type parameter.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](a: A): U8\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U8 val\n"

    "class D\n"
    "  fun f[B: Any val](b: B): U8 => 0\n"
    "  fun f[B: Any val, Z: Any val = None](b: B): U8 iftype B <: U8 val =>\n"
    "    1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: I = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    "this specialization has a different number of type parameters, so its "
      "guard was not compared",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, OrGuardOnOtherTypeParamsIsNotSubtype)
{
  // Inside apply, A and B are different type parameters, so C's guard, which
  // tests its second type parameter, is not I's, which tests its first.
  const char* src =
    "interface I[X: Any val, Y: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: U32 val or X <: U16 val\n"

    "class C[X: Any val, Y: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype Y <: U16 val or Y <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[A, B]) =>\n"
    "    let i: I[A, B] = c\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationWithExtraTypeParamAndOtherGuardIsNotSubtype)
{
  // D has no specialization with I's guard. Its only specialization tests
  // another type and has an extra type parameter.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](a: A): U8\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U16 val\n"

    "class D\n"
    "  fun f[B: Any val](b: B): U8 => 0\n"
    "  fun f[B: Any val, Z: Any val = None](b: B): U8 iftype B <: U32 val =>\n"
    "    1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: I = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    "this specialization has a different number of type parameters, so its "
      "guard was not compared",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationMatchingGuardAfterExtraTypeParamIsReported)
{
  // Both of D's specializations have I's guard. The first has an extra type
  // parameter, so its guard is not compared; the second returns a type I's
  // doesn't allow and is the one reported.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](a: A): (U8 | String)\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U8 val\n"

    "class D\n"
    "  fun f[B: Any val](b: B): (U8 | String) => 0\n"
    "  fun f[B: Any val, Z: Any val = None](b: B): (U8 | String)\n"
    "    iftype B <: U8 val => 1\n"
    "  fun f[B: Any val](b: B): (U8 | String) iftype B <: U8 val => \"x\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: I = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "this specialization has the required guard but an incompatible "
      "signature",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationGuardOnOtherPositionThanTraitNotProvided)
{
  // C's specialization guards its second type parameter, and T's its first,
  // so C doesn't have T's specialization.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val => 1\n"

    "class C is T\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 => 10\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8\n"
    "    iftype A <: U32 val => 2\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    "method 'f' is missing a required specialization",
    "no specialization has this guard",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, OverrideWithRepeatedGuardClauseDoesNotReplace)
{
  // C's guard repeats one of T's clauses, so it isn't T's guard and doesn't
  // replace T's specialization. Both stay in the group, and C's guard covers
  // every type T's does, so T's is reported unreachable.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U8 val => 1\n"

    "class C is T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and A <: U32 val => 2\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, OverrideWithFewerGuardClausesDoesNotReplace)
{
  // C's guard has two of T's three clauses, so it doesn't replace T's
  // specialization. Both stay in the group, and C's guard covers every type
  // T's does, so T's is reported unreachable.
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"

    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U8 val and A <: Named => 1\n"

    "class C is T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U8 val => 2\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedMethodObjectLiteralTypeUsesSourceName)
{
  // The object literal mentions the method's type parameter, so its type takes
  // that parameter, named as written. The error is reported once, for the
  // trait's method.
  const char* src =
    "interface Named\n"
    "  fun name(): U8\n"

    "trait T\n"
    "  fun make[R: Any val](r: R): U8 =>\n"
    "    let x: U8 = object is Named\n"
    "      fun name(): U8 => 0\n"
    "      fun same(r': R): R => r'\n"
    "    end\n"
    "    x\n"

    "class C is T\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL
  };
  const char* frame0[] = {
    "object literal[R val] val^ is not a subtype of U8 val^", NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}


TEST_F(TraitsTest, MachineWordThisAsValueInProvidedMethod)
{
  // Real's default methods use `this` as a value: as an argument, a result, a
  // chain's value, a tuple element and with `is`. U8 takes them from Real. In
  // the bodies U8 gets, the result, the chain, the argument, the tuple's first
  // element and the left side of `is` have type U8.
  std::string builtin = default_builtin();
  std::string real = "trait val Real[A: Real[A] val]\n";
  size_t at = builtin.find(real);
  ASSERT_NE(std::string::npos, at);
  builtin.insert(at + real.size(),
    "  fun val as_arg(): Bool => _Take(this)\n"
    "  fun val as_ret(): Real[A] val => this\n"
    "  fun val as_chain(): Real[A] val => this.>as_arg()\n"
    "  fun val as_tuple(): (Real[A] val, U8) => (this, 1)\n"
    "  fun val as_is(o: Real[A] val): Bool => this is o\n");
  builtin +=
    "primitive _Take\n"
    "  fun apply(x: Any val): Bool => true\n";
  set_builtin(builtin.c_str());

  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    U8(7).as_arg()\n"
    "    U8(7).as_ret()\n"
    "    U8(7).as_chain()\n"
    "    U8(7).as_tuple()\n"
    "    U8(7).as_is(U8(7))\n";

  DO(test_compile(src, "verify"));

  // U8 is in the builtin package, not the test's module.
  ast_t* u8 = NULL;

  for(ast_t* package = ast_child(program); package != NULL;
    package = ast_sibling(package))
  {
    ast_t* found = lookup_in(package, "U8");

    if(found != NULL)
    {
      u8 = found;
      break;
    }
  }

  ASSERT_NE((void*)NULL, u8);

  auto type_name = [](ast_t* ast) -> const char*
  {
    ast_t* type = (ast != NULL) ? ast_type(ast) : NULL;
    return ((type != NULL) && (ast_id(type) == TK_NOMINAL)) ?
      ast_name(ast_childidx(type, 1)) : "";
  };

  auto body = [&](const char* method) -> ast_t*
  {
    ast_t* m = lookup_in(u8, method);
    return (m != NULL) ? ast_childidx(m, 7) : NULL;
  };

  // The whole body, for a result and a chain's value.
  ASSERT_STREQ("U8", type_name(body("as_ret")));
  ASSERT_STREQ("U8", type_name(body("as_chain")));

  // The argument to _Take.
  ast_t* call = ast_child(body("as_arg"));
  ASSERT_EQ(TK_CALL, ast_id(call));
  ast_t* arg = ast_child(ast_childidx(call, 1));
  ASSERT_STREQ("U8", type_name(arg));

  // The tuple's first element.
  ast_t* tuple = ast_child(body("as_tuple"));
  ASSERT_EQ(TK_TUPLE, ast_id(tuple));
  ASSERT_STREQ("U8", type_name(ast_child(tuple)));

  // The left side of `is`.
  ast_t* is = ast_child(body("as_is"));
  ASSERT_EQ(TK_IS, ast_id(is));
  ASSERT_STREQ("U8", type_name(ast_child(is)));
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithLetField)
{
  const char* src =
    "trait T\n"
    "  fun foo(): U8 => 1\n"

    "class C is T\n"
    "  let fOo: U8 = 2";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithVarField)
{
  const char* src =
    "trait T\n"
    "  fun foo(): U8 => 1\n"

    "class C is T\n"
    "  var fOo: U8 = 2";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithEmbedField)
{
  const char* src =
    "class Inner\n"
    "trait T\n"
    "  fun foo(): U8 => 1\n"

    "class C is T\n"
    "  embed fOo: Inner = Inner";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodExactClashWithUseAlias)
{
  add_module("other",
    "trait T\n"
    "  fun foo(): U8 => 1");

  const char* src =
    "use foo = \"other\"\n"
    "class C is foo.T";

  const char* errs[] = {
    "provided method 'foo' clashes with package alias",
    NULL
  };
  const char* frame0[] = {
    "package alias is defined here",
    "method is defined here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithUseAlias)
{
  add_module("other",
    "trait T\n"
    "  fun foo(): U8 => 1");

  const char* src =
    "use fOo = \"other\"\n"
    "class C is fOo.T";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  const char* frame0[] = {
    "package alias is defined here",
    "clashing method is defined here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, ObjectLiteralInheritedMethodClashWithUseAlias)
{
  add_module("other",
    "trait T\n"
    "  fun foo(): U8 => 1");

  const char* src =
    "use foo = \"other\"\n"
    "primitive P\n"
    "  fun make(): foo.T =>\n"
    "    object is foo.T end";

  const char* errs[] = {
    "provided method 'foo' clashes with package alias",
    NULL
  };
  const char* frame0[] = {
    "package alias is defined here",
    "method is defined here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedMethodUseAliasWithPrecedingUsesFindsMatchingAlias)
{
  add_module("unrelated", "primitive U");
  add_module("other",
    "trait T\n"
    "  fun foo(): U8 => 1");

  const char* src =
    "use u = \"unrelated\"\n"
    "use \"other\"\n"
    "use bar = \"other\"\n"
    "use fOo = \"other\"\n"
    "class C is bar.T";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  const char* frame0[] = {
    "package alias is defined here",
    "clashing method is defined here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedMethodWithNonClashingUseAliasCompiles)
{
  add_module("helper", "primitive H");
  add_module("t1",
    "use foo = \"helper\"\n"
    "trait T1\n"
    "  fun bar(): U8 => 1");
  add_module("t2",
    "trait T2\n"
    "  fun foo(): U8 => 2");

  const char* src =
    "use a = \"t1\"\n"
    "use b = \"t2\"\n"
    "class C is (a.T1 & b.T2)";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithLocalMethodGroup)
{
  const char* src =
    "trait T\n"
    "  fun foo(): U8 => 1\n"

    "class C[A: Any val] is T\n"
    "  fun fOo(): U8 => 2\n"
    "  fun fOo(): U8 iftype A <: U8 => 3";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupExactClashWithField)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  let foo: U8 = 3";

  const char* errs[] = {
    "provided method 'foo' clashes with field",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithLetField)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  let fOo: U8 = 3";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithVarField)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  var fOo: U8 = 3";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithEmbedField)
{
  const char* src =
    "class Inner\n"
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  embed fOo: Inner = Inner";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithMethod)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  fun fOo(): U8 => 3";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupExactClashWithUseAlias)
{
  add_module("other",
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2");

  const char* src =
    "use foo = \"other\"\n"
    "class C is foo.T[U8]";

  const char* errs[] = {
    "provided method 'foo' clashes with package alias",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithUseAlias)
{
  add_module("other",
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2");

  const char* src =
    "use fOo = \"other\"\n"
    "class C is fOo.T[U8]";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedBehaviourMethodGroupRejectedOnClass)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "class C is T[U8]";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedBehaviourMethodGroupRejectedOnPrimitive)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "primitive P is T[U8]";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a primitive",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedBehaviourMethodGroupRejectedOnStruct)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "struct S is T[U8]";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a struct",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedBehaviourMethodGroupWithLocalFunRejectedOnClass)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "class C[A: Any val] is T[A]\n"
    "  fun foo() => None";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedDefaultBehaviourWithGuardedFunRejectedOnClass)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun foo() iftype A <: U8 => None\n"

    "trait T2[A: Any val]\n"
    "  be foo() => None\n"

    "class C[A: Any val] is (T1[A] & T2[A])";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMixedFunAndBehaviourMethodGroupRejectedOnClass)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo() => None\n"

    "trait U[A: Any val] is T[A]\n"
    "  be foo() iftype A <: U8 => None\n"

    "class C[A: Any val] is U[A]";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMixedFunAndBehaviourGroupWithLocalFunRejected)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo() => None\n"

    "trait U[A: Any val] is T[A]\n"
    "  be foo() iftype A <: U8 => None\n"

    "class C[A: Any val] is U[A]\n"
    "  fun foo() => None";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, ActorInheritingBehaviourMethodGroupCompiles)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "actor A1 is T[U8]\n"

    "actor A2[A: Any val] is T[A]\n"
    "  be foo() => None";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithMethod)
{
  const char* src =
    "primitive P\n"
    "  fun eQ(that: P): Bool => false";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedNeCaseClashWithMethod)
{
  const char* src =
    "primitive P\n"
    "  fun nE(that: P): Bool => false";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'ne'",
    "previous use of 'nE' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqAndNeBothReportClashes)
{
  const char* src =
    "primitive P\n"
    "  fun eQ(that: P): Bool => false\n"
    "  fun nE(that: P): Bool => false";

  const char* errs[] = {
    "can't reuse name 'eq'",
    "can't reuse name 'ne'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithInheritedMethod)
{
  const char* src =
    "trait T\n"
    "  fun eQ(): Bool => false\n"

    "primitive P is T";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithInheritedMethodGroup)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun eQ(): Bool => false\n"
    "  fun eQ(): Bool iftype A <: U8 => true\n"

    "primitive P[A: Any val] is T[A]";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqExactClashWithUseAlias)
{
  const char* src =
    "use eq = \"builtin\"\n"

    "primitive P";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithUseAlias)
{
  const char* src =
    "use eQ = \"builtin\"\n"

    "primitive P";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedNeExactClashWithUseAlias)
{
  const char* src =
    "use ne = \"builtin\"\n"

    "primitive P";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'ne'",
    "previous use of 'ne'");
}

TEST_F(TraitsTest, PrimitiveSynthesizedNeCaseClashWithUseAlias)
{
  const char* src =
    "use nE = \"builtin\"\n"

    "primitive P";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'ne'",
    "previous use of 'nE' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithConstructor)
{
  const char* src =
    "primitive P\n"
    "  new eQ() => None";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveMethodParamShadowsSynthesizedEq)
{
  const char* src =
    "primitive P\n"
    "  fun a(): U8 => 1\n"
    "  fun foo(eq: U8): U8 => eq";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_EQ(err->frame->line, (size_t)1);
}

TEST_F(TraitsTest, PrimitiveMethodLocalCaseShadowsSynthesizedNe)
{
  const char* src =
    "primitive P\n"
    "  fun foo(): U8 =>\n"
    "    let nE: U8 = 1\n"
    "    nE";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'nE'",
    "previous use of 'ne' differs only by case");
}

TEST_F(TraitsTest, PrimitiveExplicitEqStillChecksShadowingOfSynthesizedNe)
{
  const char* src =
    "primitive P\n"
    "  fun eq(that: P): Bool => true\n"
    "  fun foo(ne: U8): U8 => ne";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'ne'",
    "previous use of 'ne'");
}

TEST_F(TraitsTest, PrimitiveExplicitNeStillChecksShadowingOfSynthesizedEq)
{
  const char* src =
    "primitive P\n"
    "  fun ne(that: P): Bool => false\n"
    "  fun foo(): U8 =>\n"
    "    let eq: U8 = 1\n"
    "    eq";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
}

TEST_F(TraitsTest, PrimitiveLocalMethodGroupParamShadowsSynthesizedEq)
{
  const char* src =
    "primitive P[A: Any val]\n"
    "  fun foo(x: U8): U8 => x\n"
    "  fun foo(eq: U8): U8 iftype A <: U8 => eq";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
}

TEST_F(TraitsTest, PrimitiveInheritedMethodGroupParamNamedEqCompiles)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(x: U8): U8 => x\n"
    "  fun foo(eq: U8): U8 iftype A <: U8 => eq\n"

    "primitive P[A: Any val] is T[A]";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveInheritedTraitMethodParamNamedEqCompiles)
{
  const char* src =
    "trait T\n"
    "  fun foo(eq: U8): U8 => eq\n"

    "primitive P is T";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveMethodNamedThatCompiles)
{
  const char* src =
    "primitive P\n"
    "  fun that(): U8 => 1";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveObjectLiteralCaseClashWithSynthesizedEq)
{
  const char* src =
    "class C\n"
    "  fun foo() =>\n"
    "    object\n"
    "      fun eQ(): Bool => false\n"
    "    end";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveLambdaLocalShadowsSynthesizedEq)
{
  const char* src =
    "class C\n"
    "  fun foo() =>\n"
    "    let f = {(): U8 =>\n"
    "      let eq: U8 = 1\n"
    "      eq\n"
    "    }\n"
    "    f()";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
}

TEST_F(TraitsTest, NonPrimitiveObjectLiteralAndCapturingLambdaAllowEq)
{
  const char* src =
    "class C\n"
    "  fun foo(x: U8): U8 =>\n"
    "    let o = object\n"
    "      let v: U8 = x\n"
    "      fun eQ(): Bool => false\n"
    "    end\n"
    "    let f = {(): U8 =>\n"
    "      let eq: U8 = x\n"
    "      eq\n"
    "    }\n"
    "    f()";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveWithExplicitEqNeAndClassWithCaseDifferingEqCompile)
{
  const char* src =
    "use other = \"builtin\"\n"

    "primitive P\n"
    "  fun eq(that: P): Bool => true\n"
    "  fun ne(that: P): Bool => false\n"

    "class C1\n"
    "  fun eQ(that: C1): Bool => false\n"
    "  fun nE(that: C1): Bool => false\n"

    "class C2\n"
    "  fun foo(eq: U8, ne: U8): U8 => eq + ne";

  TEST_COMPILE(src);
}

// Error frames for ponylang/ponyc#7389.
#define EARLIER_SPEC_FRAME(super) \
  "an earlier specialization of 'f' has an incompatible signature and might " \
  "run in place of the specialization that " super " selects"
#define EARLIER_SPEC_DETAIL(super) \
  "this specialization comes before the one that matches the specialization " \
  "below, and ponyc can't show that " super " selects one of its own " \
  "earlier specializations wherever this specialization's guard holds"

TEST_F(TraitsTest, EarlierSpecializationWithWiderResultRejected)
{
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String)\n"
    "    iftype N <: U16 => \"oops\"\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierPartialSpecializationRejected)
{
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 ?\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype N <: U16 ? =>\n"
    "    error\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 ? => error\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "a partial function is not a subtype of a total function",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationWithoutNoallocRejected)
{
  const char* src =
    "trait val T\n"
    "  fun \\noalloc\\ f[M: Any val](m: M): U8 iftype M <: U8\n"
    "  fun f[M: Any val](m: M): U8\n"

    "primitive C is T\n"
    "  fun f[M: Any val](m: M): U8 iftype M <: U16 => 1\n"
    "  fun \\noalloc\\ f[M: Any val](m: M): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](m: M): U8 => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "a method that implements a 'noalloc' method must also be 'noalloc'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationOnOtherConcreteTypeRejected)
{
  // U8 and U16 are different primitives, but `(U8 & U16)` passes both guards,
  // so C's first specialization runs where T selects its `M <: U8` one.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U16 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationOnTypeParameterRejected)
{
  const char* src =
    "trait val T[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8\n"
    "  fun f(): (U8 | String)\n"

    "primitive C[A: Any val] is T[A]\n"
    "  fun f(): (U8 | String) iftype A <: U16 => \"oops\"\n"
    "  fun f(): U8 iftype A <: U8 => 42\n"
    "  fun f(): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T[A val] val"),
    EARLIER_SPEC_DETAIL("T[A val] val"),
    "T[A val] val selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierTupleGuardSpecializationRejected)
{
  // No element test of C's tuple guard implies T's `M <: U8` guard, so for
  // [U16, U16] C runs that specialization where T selects its `N <: U16` one.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8\n"
    "    iftype (M, N) <: (U16, U16) => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationMatchingLaterGuardRejected)
{
  // C swaps T's two guarded specializations. C's `N <: U16` one comes before
  // its `M <: U8` one and runs for [U8, U16], where T selects `M <: U8`.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "String val is not a subtype of U8 val",
    "method result String val is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationWithSameGuardRejected)
{
  // C's first specialization has T's guard but not T's signature; the one
  // after it matches T, but never runs.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U8 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationThroughInterfaceRejected)
{
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U16 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("I val^"),
    EARLIER_SPEC_DETAIL("I val^"),
    "I val^ selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationThroughIntersectionRejected)
{
  // Neither G nor H alone has all of I's methods, so only the intersection
  // can be a subtype of I. This test differs from
  // EarlierCompatibleSpecializationThroughIntersectionAccepted only in the
  // result of H's first specialization.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"

    "trait val G\n"
    "  fun g(): U8\n"

    "trait val H\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U16 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"

    "primitive P\n"
    "  fun apply(x: (G & H)): I =>\n"
    "    x\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  const char* frame0[] = {
    "function return type: I val",
    "function body type: (G val^ & H val^)",
    "no element of (G val^ & H val^) is a subtype of I val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedGroupWithEarlierSpecializationAccepted)
{
  // C inherits T's group and D copies it. In both, the `N <: U16`
  // specialization comes first, as in T, so wherever it runs, T selects its own
  // `N <: U16` specialization.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) iftype N <: U16 =>\n"
    "    \"n\"\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n"

    "primitive C is T\n"

    "primitive D is T\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) iftype N <: U16 =>\n"
    "    \"d\"\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 7\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 1\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierAndGuardImplyingEarlierGuardAccepted)
{
  // Wherever C's first guard holds, T's `M <: U8` guard holds too, so T selects
  // its first specialization, which C's first one satisfies.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 and N <: U16 => 7\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierTupleGuardImplyingEarlierGuardAccepted)
{
  // The first element test of C's tuple guard implies T's `M <: U8` guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 7\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierCompatibleSpecializationAccepted)
{
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierRefGuardBeforeBoxGuardRejected)
{
  // A `Foo ref` type argument fails a `Foo box` guard, so `A <: Foo ref`
  // doesn't imply `A <: Foo box`. For T[Foo ref, U8], T selects its `B <: U8`
  // specialization, but C runs its first one.
  const char* src =
    "class Foo\n"
    "trait val T[A: Any #read, B: Any val]\n"
    "  fun f(): (U8 | String) iftype A <: Foo box\n"
    "  fun f(): U8 iftype B <: U8\n"
    "  fun f(): (U8 | String)\n"

    "primitive C[A: Any #read, B: Any val] is T[A, B]\n"
    "  fun f(): (U8 | String) iftype A <: Foo ref => \"oops\"\n"
    "  fun f(): (U8 | String) iftype A <: Foo box => 1\n"
    "  fun f(): U8 iftype B <: U8 => 2\n"
    "  fun f(): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T[A #read, B val] val"),
    EARLIER_SPEC_DETAIL("T[A #read, B val] val"),
    "T[A #read, B val] val selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationWithMoreTypeParametersRejected)
{
  // C's second specialization has an extra type parameter, so its signature
  // doesn't satisfy T's and its guard isn't compared with T's guards.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): String iftype M <: U16\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val, Z: Any val = None](): (U8 | String)\n"
    "    iftype M <: U32 => \"z\"\n"
    "  fun f[M: Any val](): String iftype M <: U16 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "methods have a different number of type parameters",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationImplyingAndGuardAccepted)
{
  // C's first guard has every clause of T's first guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): U8\n"
    "    iftype M <: U8 and N <: U8\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): String iftype P <: U32\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): U8\n"
    "    iftype N <: U8 and M <: U8 and P <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): U8\n"
    "    iftype M <: U8 and N <: U8 => 2\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): String\n"
    "    iftype P <: U32 => \"s\"\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierSpecializationImplyingOrGuardAccepted)
{
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16 => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierOrGuardCoveredByTwoEarlierGuardsAccepted)
{
  // Each branch of C's `or` guard implies a different one of T's first two
  // guards, so wherever it holds T selects one of those.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): U8 iftype M <: U16\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 3\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16 => 1\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierSpecializationOnTypeParametersAccepted)
{
  // The guards test T's own type parameters. C's first guard implies T's
  // `B <: U16` guard, and D inherits T's group in T's order.
  const char* src =
    "trait val T[A: Any val, B: Any val]\n"
    "  fun f(): (U8 | String) iftype B <: U16 => \"b\"\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "  fun f(): (U8 | String) => 0\n"
    "primitive C[A: Any val, B: Any val] is T[A, B]\n"
    "  fun f(): (U8 | String) iftype B <: U16 and A <: U8 => \"c\"\n"
    "  fun f(): (U8 | String) iftype B <: U16 => \"d\"\n"
    "  fun f(): U8 iftype A <: U8 => 2\n"
    "  fun f(): (U8 | String) => 3\n"
    "primitive D[A: Any val, B: Any val] is T[A, B]\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardOnOtherSubjectRejected)
{
  // C's `N <: U8` guard doesn't imply T's `M <: U8` guard, though both test
  // against U8. T's second guard tests (U8 | U16) so that C's `N <: U8`
  // specialization isn't the one that matches T's second.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: (U8 | U16)\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: U8 => 2\n"
    "  fun f[M: Any val, N: Any val](): String\n"
    "    iftype N <: (U8 | U16) => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierGuardImplyingPartOfAndGuardRejected)
{
  // C's `M <: U8` guard implies only one clause of T's first guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 and N <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 and N <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierOrGuardPartlyCoveredRejected)
{
  // The `M <: U16` branch of C's `or` guard implies none of T's earlier guards,
  // so for `(U16 & U32)` C runs that specialization where T selects its
  // `M <: U32` one.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16 => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierAndGuardImplyingNoEarlierGuardRejected)
{
  // No clause of C's `and` guard implies T's `M <: U8` guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U16 and N <: U16 => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierCompatibleSpecializationThroughIntersectionAccepted)
{
  // Only the intersection has all of I's methods. H's first specialization
  // comes before the one that matches I's, but returns what I's returns.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"
    "trait val G\n"
    "  fun g(): U8\n"
    "trait val H\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "primitive P\n"
    "  fun apply(x: (G & H)): I =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, SpecializationFromLaterIntersectionMemberAccepted)
{
  // Plain has f but not its specialization, and D has both. Whichever comes
  // first, D provides f.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"
    "trait val Plain\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val D\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val J\n"
    "  fun g(): U8 => 1\n"
    "primitive P\n"
    "  fun a(x: (Plain & D & J)): I =>\n"
    "    x\n"
    "  fun b(x: (D & Plain & J)): I =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, CompatibleMemberAfterEarlierSpecializationAccepted)
{
  // H's first specialization is selected before the one that matches I's
  // and returns what I's doesn't, so H doesn't provide f. D does, whichever
  // comes first.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"
    "trait val H\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U16 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val D\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val J\n"
    "  fun g(): U8 => 1\n"
    "primitive P\n"
    "  fun a(x: (H & D & J)): I =>\n"
    "    x\n"
    "  fun b(x: (D & H & J)): I =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierInterfaceGuardBeforeOtherInterfaceGuardRejected)
{
  // X is an I1 and I1 is an I2, but X isn't an I2: its tuple specialization
  // can't satisfy I2's. So for f[X, U16], T selects its `N <: U16`
  // specialization and C runs its first one. A test against I1 doesn't imply a
  // test against I2.
  const char* src =
    "interface val I2\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"

    "interface val I1\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"

    "primitive X\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16 => 1\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "    iftype (M, N) <: (U8, U16) => \"x\"\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String) => 3\n"

    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) iftype M <: I2\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) iftype M <: I1 =>\n"
    "    \"oops\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) iftype M <: I2 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: U16 => 42\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierGuardOnGenericTypeAccepted)
{
  // T's first guard tests against a type that names N. C's first guard has
  // the same test as one of its clauses.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[N] val\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8\n"
    "    iftype M <: Array[N] val and N <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[N] val => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardWithReorderedUnionAccepted)
{
  // C's first guard tests against T's union with its members in another
  // order, which is the same type. The `M <: Any val` clause keeps C's first
  // guard from matching T's first, so C's second specialization is the match.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (U8 | U16)\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): U8\n"
    "    iftype M <: (U16 | U8) and M <: Any val => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (U8 | U16) => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierAliasGuardAccepted)
{
  // Signed and Unsigned are type aliases. C inherits T's group and D copies
  // it, so the `A <: Signed` specialization comes first in both, as in T.
  const char* src =
    "trait val T\n"
    "  fun f[A: Any val](): I64 iftype A <: Signed => -1\n"
    "  fun f[A: Any val](): U64 iftype A <: Unsigned => 1\n"
    "  fun f[A: Any val](): (I64 | U64) => I64(0)\n"

    "primitive C is T\n"

    "primitive D is T\n"
    "  fun f[A: Any val](): I64 iftype A <: Signed => -2\n"
    "  fun f[A: Any val](): U64 iftype A <: Unsigned => 2\n"
    "  fun f[A: Any val](): (I64 | U64) => I64(3)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardOnTypeArgumentWrittenDifferentlyRejected)
{
  // For I[(Foo val | Foo box), U8], C's first guard has the subject Foo box and
  // I's has (Foo val | Foo box). The two are equal types, but only Foo box
  // passes a Foo box guard, so C runs its first specialization where I
  // selects its `B <: U8` one.
  const char* src =
    "class Foo\n"
    "interface val I[A: Any #read, B: Any val]\n"
    "  fun f(): (U8 | String) iftype A <: Foo box\n"
    "  fun f(): U8 iftype B <: U8\n"
    "  fun f(): (U8 | String)\n"

    "primitive C[A: Any #read, B: Any val]\n"
    "  fun f(): (U8 | String) iftype A <: Foo box => \"oops\"\n"
    "  fun f(): U8 iftype B <: U8 => 2\n"
    "  fun f(): (U8 | String) => 0\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I[(Foo val | Foo box), U8] = C[Foo box, U8]\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("I[(Foo val | Foo box), U8 val] val^"),
    EARLIER_SPEC_DETAIL("I[(Foo val | Foo box), U8 val] val^"),
    "I[(Foo val | Foo box), U8 val] val^ selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierGuardOnOtherTypeArgumentRejected)
{
  // `Array[U16] val` and `Array[U8] val` are different types.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[U8] val\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[U8] val => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[U16] val => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierGuardOnOtherAliasRejected)
{
  // Signed and Unsigned are different type aliases.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Signed\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Signed => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Unsigned => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierAliasGuardMatchingExpansionAccepted)
{
  // C's own specialization tests against an alias for U8, so it takes the
  // place of T's `M <: U8` one, and its guard implies T's.
  const char* src =
    "type Byte is U8\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun f[M: Any val](): String iftype M <: U16 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: Byte => 1\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierTupleGuardContainingWholeTupleGuardAccepted)
{
  // C's first guard has T's whole tuple test as one of its clauses.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16)\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8\n"
    "    iftype (M, N) <: (U8, U16) and M <: Any val => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierWholeTupleGuardOnOtherTypesRejected)
{
  // `(U16, U16)` and `(U8, U16)` are different types.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16)\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U16, U16) => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierTupleGuardImplyingThroughSecondElementAccepted)
{
  // The second element test of C's tuple guard, `N <: U16`, is T's first guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U32, U16) => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: U16 => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardWithReorderedIntersectionAccepted)
{
  // C's first guard tests against T's intersection with its members in another
  // order.
  const char* src =
    "interface val I1\n"
    "  fun i1(): U8\n"
    "interface val I2\n"
    "  fun i2(): U8\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2)\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8\n"
    "    iftype M <: (I2 & I1) and M <: Any val => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2) => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardWithSmallerIntersectionRejected)
{
  // `M <: (I1 & I2)` doesn't imply `M <: (I1 & I2 & I3)`.
  const char* src =
    "interface val I1\n"
    "  fun i1(): U8\n"
    "interface val I2\n"
    "  fun i2(): U8\n"
    "interface val I3\n"
    "  fun i3(): U8\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2 & I3)\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2 & I3) => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2) => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierGuardOnNestedAliasesRejected)
{
  // Q[Q[U16]] is (U16 | None) and P[P[U8]] is (U8 | None), so for f[U16] C runs
  // its first specialization where T selects its `M <: (U16 | U32)` one.
  const char* src =
    "type P[X] is (X | None)\n"
    "type Q[X] is (X | None)\n"
    "trait val T\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: P[P[U8]]\n"
    "  fun f[M: Any val](): U8 iftype M <: (U16 | U32)\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: Q[Q[U16]] => \"oops\"\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: P[P[U8]] => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (U16 | U32) => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierGuardWithRepeatedIntersectionMemberRejected)
{
  // `M <: (I1 & I1 & I2)` has as many members as `M <: (I1 & I2 & I3)` but
  // doesn't imply it.
  const char* src =
    "interface val I1\n"
    "  fun i1(): U8\n"
    "interface val I2\n"
    "  fun i2(): U8\n"
    "interface val I3\n"
    "  fun i3(): U8\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2 & I3)\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2 & I3) => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I1 & I2) => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierGuardImplyingNoBranchOfOrGuardRejected)
{
  // C's `M <: U32` guard implies neither branch of T's first guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16\n"
    "  fun f[M: Any val](): String iftype M <: (U32 | U64)\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U32 => 2\n"
    "  fun f[M: Any val](): String iftype M <: (U32 | U64) => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierGuardOnOtherAliasArgumentRejected)
{
  // Arr[U16] and Arr[U8] name different types.
  const char* src =
    "type Arr[X] is Array[X] val\n"
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Arr[U8]\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Arr[U8] => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Arr[U16] => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    EARLIER_SPEC_FRAME("T val"),
    EARLIER_SPEC_DETAIL("T val"),
    "T val selects this specialization",
    "U8 val is not a subtype of String val",
    "method result U8 val is not a subtype of String val",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}
