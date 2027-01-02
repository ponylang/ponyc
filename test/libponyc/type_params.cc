#include <gtest/gtest.h>
#include <platform.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <ast/ast.h>
#include <type/subtype.h>
#include <type/typeparam.h>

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
{
protected:
  // Whether a frame of the first error contains `msg`. A failure lists the
  // frames.
  testing::AssertionResult first_error_has_frame(const char* msg)
  {
    errormsg_t* e = errors_get_first(opt.check.errors);

    if(e == NULL)
      return testing::AssertionFailure() << "no error";

    std::string frames;

    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    {
      if(strstr(f->msg, msg) != NULL)
        return testing::AssertionSuccess();

      frames += "\n  ";
      frames += f->msg;
    }

    return testing::AssertionFailure() << "no frame contains \"" << msg
      << "\"; frames:" << frames;
  }
};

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

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InAliasBody)
{
  const char* src =
    "type Outer[Y] is (Id[Y] | None)\n"
    "class C\n"
    "  fun f(a: P[Outer[U8]]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InTypeArg)
{
  const char* src =
    "type Id[Y] is Y\n"
    "class C\n"
    "  fun f(a: P[Id[Later[U8]]]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Later[Y] is (Y | None)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InTuple)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[(Id[U8], None)]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_RecursiveAlias)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Tree[U8]]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Tree[Y] is (Y | Array[Tree[Y]])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Id[String]]): P[String, Array[String]] => a\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n"
    "type Id[Y: Any #any] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_Aliased)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Id[C iso]]) => None\n"
    "class P[X, Z = X!]\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_Ephemeral)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Id[U8]]) => None\n"
    "class P[X: #share, Z = Array[(X^ | None)]]\n"
    "type Id[Y] is (Y | None)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InDefaultOfDefault)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Id[U8]]) => None\n"
    "class P[X: #share, Z = P2[box->X]]\n"
    "class P2[X: #share, Z = Array[X^]]\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InWrittenDefault)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[U8]) => None\n"
    "class P[X, Z = Array[box->Id[X]]]\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_UnionInViewpoint)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Id[(String | Array[U8])]]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_UsedInItsOwnBody)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[U]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type U is (String val | Array[P[U]] val)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InAliasDefault)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Id[U8]]) => None\n"
    "type P[X, Z = Array[box->X]] is (X | Z)\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InDefaultOfEarlierParam)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[U8]) => None\n"
    "class P[X, Y = Id[X], Z = Array[box->Y]]\n"
    "type Id[Q] is Q\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InWrittenViewpoint)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[box->Id[U8]]) => None\n"
    "class P[X, Z = X]\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InClassInAliasBody)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Id[U8]]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Id[Y] is Array[box->Later[Y]]\n"
    "type Later[W] is W\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InItsOwnBody)
{
  const char* src =
    "class P[X, Z = Array[box->X]]\n"
    "type U[Y] is (Array[P[U[String]]] | Y)\n"
    "class C\n"
    "  fun f(a: U[None]) =>\n"
    "    match a\n"
    "    | let x: Array[P[U[String]]] box => None\n"
    "    | None => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_MutuallyRecursive)
{
  const char* src =
    "class P[X, Z = Array[box->X]]\n"
    "type A[Y] is (Array[P[B]] | Y)\n"
    "type B is (Array[P[A[String]]] | None)\n"
    "class C\n"
    "  fun f(a: A[U8], b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_InItsOwnTypeParams)
{
  const char* src =
    "class C\n"
    "  fun f(a: Id[U8]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Id[Y, W = P[Id[U8, None]]] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_FromAnotherPackage)
{
  const char* pkg =
    "type Id[Y: Any #any] is Y\n";

  add_module("pkg", pkg);

  const char* src =
    "use \"pkg\"\n"
    "class C\n"
    "  fun f(a: P[Id[String]]): P[String, Array[String]] => a\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_SameNameAtTheUse)
{
  const char* src =
    "class C[Y]\n"
    "  fun f(a: P[Id[U8]]): P[U8, Array[U8]] => a\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Id[Y] is Y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_SameNameInTheUsingPackage)
{
  const char* pkg =
    "type Id[Y] is Y\n";

  add_module("pkg", pkg);

  const char* src =
    "use \"pkg\"\n"
    "class Y\n"
    "class C\n"
    "  fun f(a: P[Id[U8]]): P[U8, Array[U8]] => a\n"
    "class P[X, Z = Array[box->X]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_ConstraintDeclaredLater)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Id[String]]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Id[Y: S val] is (Y | Array[Y!] | None)\n"
    "type S is (String | None)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAlias_UsesTheClassInAnArgumentThatIsNotViewed)
{
  const char* src =
    "class Q[X, Z = P[U8, A]]\n"
    "class P[X, W, D = Array[box->X]]\n"
    "type A is (None | Array[Q[U8]])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAlias_UsesTheClassInAnUnusedArgument)
{
  const char* src =
    "class Q[X, Z = P[Ignore[A]]]\n"
    "class P[X, Z = Array[box->X]]\n"
    "type Ignore[Y] is None\n"
    "type A is (None | Array[Q[U8]])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAlias_UsesTheClassThatHasTheDefault)
{
  const char* src =
    "class P[X, Z = P2[Id[X]]]\n"
    "class P2[X, Z = Array[box->X]]\n"
    "type Id[Y] is (Y | P[Y])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAlias_CycleIsAnError)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[A]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type A is B\n"
    "type B is A\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive");
}

TEST_F(TypeParamsTest, DefaultWithAlias_GrowingArgumentsIsAnError)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[T[U8]]) => None\n"
    "class P[X, Z = Array[box->X]]\n"
    "type T[Y] is (Y | Array[box->T[Array[Y]]])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src,
    "type alias 'T' can't be infinitely recursive: its type arguments grow at "
    "each level of the recursion");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_Viewpoint)
{
  const char* src =
    "type A is B\n"
    "type B is A\n"
    "class P[X, Z = Array[box->X]]\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_AsViewpoint)
{
  const char* src =
    "type A is B\n"
    "type B is A\n"
    "class P[X: Any #any, Z: Any #any = Array[X->C]]\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_Aliased)
{
  const char* src =
    "type A is B\n"
    "type B is A\n"
    "class P[X: Any #any, Z: Any #any = Array[X!]]\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_Ephemeral)
{
  const char* src =
    "type A is B\n"
    "type B is A\n"
    "class P[X: Any #any, Z: Any #any = X^]\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_InUnion)
{
  const char* src =
    "type A is B\n"
    "type B is A\n"
    "class P[X: Any #any, Z: Any #any = (X | None)]\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_InUnionArgument)
{
  const char* src =
    "type A is B\n"
    "type B is A\n"
    "class P[X: Any #any, Z: Any #any = Array[X!]]\n"
    "class C\n"
    "  fun f(a: P[(None | A)]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_AliasedTwice)
{
  const char* src =
    "type A is B\n"
    "type B is A\n"
    "class P[X: Any #any, Z: Any #any = Array[X!]]\n"
    "class C\n"
    "  fun f(a: P[A!]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_GrowingArguments)
{
  const char* src =
    "type T[Y] is (Y | Array[box->T[Array[Y]]])\n"
    "class P[X, Z = Array[box->X]]\n"
    "class C\n"
    "  fun f(a: P[T[U8]]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'T' can't be infinitely recursive: its type "
    "arguments grow at each level of the recursion");
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_Viewpoint)
{
  add_module("zz",
    "type Id[Y: Any #any] is (_Priv | Y)\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Id[String]]) => None\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_NamedPackage)
{
  add_module("zz",
    "type Id[Y: Any #any] is (Public | Y)\n"
    "class Public\n");

  const char* src =
    "use z = \"zz\"\n"
    "class C\n"
    "  fun f(a: P[z.Id[String]]) => None\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_Aliased)
{
  add_module("zz",
    "type Id[Y: Any #any] is (_Priv | Y)\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Id[String]]) => None\n"
    "class P[X: Any #any, Z: Any #any = Array[X!]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_Ephemeral)
{
  add_module("zz",
    "type Plain is _Priv\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Plain]) => None\n"
    "class P[X: Any #any, Z: Any #any = G[X^]]\n"
    "class G[Y: Any #any*]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_AliasedInTuple)
{
  add_module("zz",
    "type Plain is _Priv\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[(Plain, U8)]) => None\n"
    "class P[X: Any #any, Z: Any #any = Array[X!]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_ViewpointOfAliased)
{
  const char* src =
    "type A is (U8 | B)\n"
    "type B is (U16 | A)\n"
    "class D\n"
    "class P[X: Any #any, Y: Any #any = X->D, Z: Any #any = Y!]\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_AliasedViewpoint)
{
  const char* src =
    "type A is (U8 | B)\n"
    "type B is (U16 | A)\n"
    "class D\n"
    "class P[X: Any #any, Y: Any #any = ref->X, Z: Any #any = Y!]\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> B -> A)");
}

TEST_F(TypeParamsTest, DefaultWithRecursiveAlias_ViewpointArgument)
{
  const char* src =
    "class P[X: Any #any, Z: Any #any = X!]\n"
    "type A is (None | P[iso->A])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithRecursiveAlias_EphemeralViewpoint)
{
  const char* src =
    "class P[X: Any #any, Y: Any #any = box->X, Z: Any #any = Y^]\n"
    "type A is (None | P[A])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A = None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithRecursiveAlias_RenamedArgument)
{
  const char* src =
    "type L[X: Any #any, Y: Any #any = X!] is\n"
    "  (None | X | Array[L[Id[Y]]])\n"
    "type Id[Q: Any #any] is Q\n"
    "class C\n"
    "  fun f(a: L[String]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasOfTrait_RepeatedUnionMember)
{
  const char* src =
    "trait T\n"
    "type S is T\n"
    "type U[X: Any #any, Y: Any #any = (X | T)] is Y\n"
    "class C is U[S]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_WrittenCapability)
{
  add_module("zz",
    "type Id is (_Priv | None)\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Id iso]) => None\n"
    "class P[X: Any #any, Z: Any #any = Array[X!]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_EphemeralViewpoint)
{
  add_module("zz",
    "type Id is (_Priv | None)\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[box->Id]) => None\n"
    "class P[X: Any #any, Z: Any #any = X^]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_Recursive)
{
  add_module("zz",
    "type Id is (_Priv | None | _Box[Id])\n"
    "class _Priv\n"
    "class _Box[Y: Any #any]\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Id]) => None\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_ClassWithDefault)
{
  add_module("zz",
    "type Id is (_Priv | None)\n"
    "class _Priv[Y: Any #any = _Other]\n"
    "class _Other\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Id]) => None\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_ModifiedTwice)
{
  add_module("zz",
    "type Id is (_Priv | None)\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Id]) => None\n"
    "class P[X: Any #any, Y: Any #any = (X^ | C), Z: Any #any = G[Y]]\n"
    "type G[X: Any #any, Y: Any #any = X!] is Array[Y]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_ArgumentHasDefault)
{
  add_module("zz",
    "type Plain is Array[_Priv]\n"
    "class _Priv[X: Any #any = U8]\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Local iso]) => None\n"
    "type Local is (Plain | None)\n"
    "class P[X: Any #any, Z: Any #any = X!]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_InRecursiveAlias)
{
  add_module("zz", "type Small is U8\n");

  const char* src =
    "use z = \"zz\"\n"
    "class P[X: Any #any, Y: Any #any = box->X, Z: Any #any = Y^]\n"
    "type M is (None | P[M] | z.Small)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun f(a: M) => None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_ViewpointAndItsAlias)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]): P[Late, D iso, D tag] => a\n"
    "  fun g(a: P[Late, D iso, D tag]): P[Late] => a\n"
    "class P[X: Con iso, Y: Any #any = X->D, Z: Any #any = Y!]\n"
    "type Late is Later\n"
    "type Later is H iso\n"
    "class H\n"
    "class D\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_ViewedAndItsAlias)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]): P[Late, H iso, H tag] => a\n"
    "  fun g(a: P[Late, H iso, H tag]): P[Late] => a\n"
    "class P[X: Any #any, Y: Any #any = iso->X, Z: Any #any = Y!]\n"
    "type Late is Later\n"
    "type Later is H ref\n"
    "class H\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasDeclaredLater_UnionViewedThroughTrn)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = trn->X]\n"
    "type Late is (Later | D)\n"
    "type Later is H trn\n"
    "class H\n"
    "primitive D\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithRecursiveAliasDeclaredLater_InADefault)
{
  const char* src =
    "class C\n"
    "  fun f(a: U[None]) =>\n"
    "    match a\n"
    "    | let x: Array[P[U[String]]] box => None\n"
    "    | None => None\n"
    "    end\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n"
    "type U[Y: Any #any] is (Array[P[U[String]]] | Y)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_AliasArgument)
{
  const char* src =
    "type Id[Q: Any #any] is Q\n"
    "type A is (U8 | Id[A] | Late)\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"
    "class P[X: Any #any, Z: Any #any = X!]\n"
    "type Late is U8\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "type alias 'A' can't be infinitely recursive "
    "(cycle: A -> A)");
}

TEST_F(TypeParamsTest, DefaultWithIllegalAliasDeclaredFirst_MissingArgument)
{
  const char* src =
    "type A is (U8 | B)\n"
    "type B is (U16 | A)\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"
    "class P[X: Any #any, Y: Any #any = X!, Z: Any #any]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "not enough type arguments");
}

TEST_F(TypeParamsTest, DefaultWithAliasArgument_NotResolvedYet)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[G[Late]]) => None\n"
    "class P[X: Any #any, Z: Any #any = box->X]\n"
    "type G[Q: Any #any, R: Any #any = U8] is (Q | None)\n"
    "type Late is (U8 | D)\n"
    "class D\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithRecursiveAliasArgument_Unused)
{
  const char* src =
    "type Ignore[Q: Any #any] is None\n"
    "type A is (U8 | Ignore[A] | Late)\n"
    "class C\n"
    "  fun f(a: P[A]) => None\n"
    "class P[X: Any #any, Z: Any #any = box->X]\n"
    "type Late is U8\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_SameNameInBoth)
{
  add_module("zz",
    "type Alias is (Same | None)\n"
    "type View is (Same box | None)\n"
    "class Same\n");

  const char* src =
    "use z = \"zz\"\n"
    "class Same\n"
    "class C\n"
    "  fun f(a: P[z.Alias]): P[z.Alias, Array[z.View]] => a\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_ViewedThenAliased)
{
  add_module("zz",
    "type Plain is _Priv\n"
    "type Iso is iso->_Priv\n"
    "type Tag is Iso!\n"
    "class _Priv\n");

  const char* src =
    "use z = \"zz\"\n"
    "class C\n"
    "  fun f(a: P[z.Plain]): P[z.Plain, z.Iso, z.Tag] => a\n"
    "class P[X: Any #any, Y: Any #any = iso->X, Z: Any #any = Y!]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_AsViewpoint)
{
  add_module("zz",
    "type Plain is _Priv\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Plain]) => None\n"
    "class P[X: Con #read, Z: Any #any = Array[X->String]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasFromAnotherPackage_ViewedThenAsViewpoint)
{
  add_module("zz",
    "type Plain is _Priv\n"
    "class _Priv\n");

  const char* src =
    "use \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Plain]) => None\n"
    "class P[X: Any #any, Y: Con #read = box->X, Z: Any #any = Y->String]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithLongAliasChain)
{
  // Too long for a search that calls itself for each alias.
  const size_t chain_len = 50000;
  std::string src =
    "class C\n"
    "  fun f(a: P[A0]) => None\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n";

  for(size_t i = 0; i < chain_len; i++)
  {
    src += "type A" + std::to_string(i) + " is A" + std::to_string(i + 1) +
      "\n";
  }

  src += "type A" + std::to_string(chain_len) + " is String\n";
  TEST_COMPILE(src.c_str());
}

TEST_F(TypeParamsTest, DefaultWithLongAliasChainToRecursiveAlias)
{
  // Asking for each alias of the chain whether it's recursive has to be fast.
  const size_t chain_len = 50000;
  std::string last = "A" + std::to_string(chain_len);
  std::string src =
    "class C\n"
    "  fun f(a: P[A0]): P[A0, Array[box->A0]] => a\n"
    "class P[X: Any #any, Z: Any #any = Array[box->X]]\n";

  for(size_t i = 0; i < chain_len; i++)
  {
    src += "type A" + std::to_string(i) + " is A" + std::to_string(i + 1) +
      "\n";
  }

  src += "type " + last + " is (None | Array[" + last + "])\n";
  TEST_COMPILE(src.c_str());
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

// With Y: X!, Y's type argument is X's type argument aliased. When X can be
// iso or trn, a Y isn't an X. See ponylang/ponyc#7931.

TEST_F(TypeParamsTest, AliasedConstraintChain_NotSubtype)
{
  const char* src =
    "class A\n"
    "  var x: U64 = 0\n"
    "  fun ref set(v: U64) => x = v\n"

    "primitive Bad\n"
    "  fun forge[X, Y: X!](y: Y): X =>\n"
    "    y\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A val = recover val A end\n"
    "    let a_tag: A tag = a\n"
    "    Bad.forge[A iso, A tag](a_tag).set(42)\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "ir", errs));

  // The error names Y's constraint and the capability rule that failed.
  ASSERT_TRUE(first_error_has_frame(
    "Y #alias ^ is not a subtype of X #any: Y's constraint is X #any !"));
  ASSERT_TRUE(first_error_has_frame(
    "X #any ! is not a subtype of X #any: #any! is not a subcap of #any"));
}

TEST_F(TypeParamsTest, AliasedConstraintChain_CapSetNotSubtype)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[X: A #any, Y: X!](y: Y): X => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_SendNotSubtype)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[X: A #send, Y: X!](y: Y): X => consume y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_UnionNotSubtype)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun f[X: (A iso | B ref), Y: X!](y: Y): X => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_MultiHopNotSubtype)
{
  const char* src =
    "primitive P\n"
    "  fun f[X, Y: X!, Z: Y](z: Z): X => z\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "ir", errs));

  ASSERT_TRUE(first_error_has_frame("Z's constraint is Y"));
  ASSERT_TRUE(first_error_has_frame("Y's constraint is X #any !"));
}

TEST_F(TypeParamsTest, AliasedConstraintChain_DefaultTypeArgNotInConstraint)
{
  const char* src =
    "class C[X, Y: X = X!]\n"
    "primitive P\n"
    "  fun f[Z](c: C[Z]) => None\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_ClassNotSubtype)
{
  const char* src =
    "class C[X, Y: X!]\n"
    "  var y: Y\n"
    "  new create(y': Y) => y = y'\n"
    "  fun ref get(): X => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_IftypeNarrowedNotSubtype)
{
  // Y is box when X is trn, so a Y #read still isn't an X.
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[X: A #any, Y: X!](y: Y): (X | None) =>\n"
    "    iftype Y <: A #read then y else None end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_LambdaNotSubtype)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[X: A #any, Y: X!](y: Y): X =>\n"
    "    {(y': Y): X => y'}(y)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_ObjectLiteralNotSubtype)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[X: A #any, Y: X!](y: Y): X =>\n"
    "    object\n"
    "      fun apply(y': Y): X => y'\n"
    "    end.apply(y)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_GuardedObjectLiteralNotSubtype)
{
  // The guard narrows Y's constraint to (X! & A box). Y is box when X is trn.
  const char* src =
    "class A\n"
    "class C[X: A #any, Y: X!]\n"
    "  fun f(y: Y, x: X): X iftype Y <: A box =>\n"
    "    object\n"
    "      fun apply(y': Y): X => y'\n"
    "    end.apply(y)\n"
    "  fun f(y: Y, x: X): X => consume x\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_IsectLambdaNotSubtype)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[X: A #any, Y: (X! & A #any)](y: Y): X =>\n"
    "    {(y': Y): X => y'}(y)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_UnionLambdaNotSubtype)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[X: A #any, Y: (X! | None)](y: Y): (X | None) =>\n"
    "    {(y': Y): (X | None) => y'}(y)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_ArrowNotSubtype)
{
  // With X iso and Y tag, val->Y is tag but val->X is val.
  const char* src =
    "primitive P\n"
    "  fun f[X, Y: X!](y: val->Y): val->X => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_TupleNotSubtype)
{
  const char* src =
    "primitive P\n"
    "  fun f[X, Y: X!](y: (Y, Y)): (X, X) => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_FieldViewNotSubtype)
{
  // Through a ref receiver, this->X is X.
  const char* src =
    "class C[X, Y: X!]\n"
    "  var y: Y\n"
    "  new create(y': Y) => y = y'\n"
    "  fun get(): this->X => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasedConstraintChain_TypeArgOutsideConstraint)
{
  // Y's type argument need not have X's capability, so Y can't be the type
  // argument for G's Y2, whose type argument must have X2's.
  const char* src =
    "class G[X2, Y2: X2]\n"
    "  fun get(y: Y2): X2 => y\n"
    "primitive P\n"
    "  fun f[X, Y: X!](y: Y): X => G[X, Y].get(y)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, AliasedTypeArgOutsideSameTypeParamConstraint)
{
  // X! and X stand for the same type argument, but X! is its alias, which
  // isn't X's capability when X is iso or trn.
  const char* src =
    "primitive P\n"
    "  fun g[X2, Y2: X2](y: Y2): X2 => y\n"
    "  fun f[X](x: X!): X => g[X, X!](x)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  DO(test_expected_errors(src, "ir", errs));

  ASSERT_TRUE(first_error_has_frame("X #any ! is not in constraint X #any: "
    "when the type argument is iso, iso! is not in constraint iso"));
}

TEST_F(TypeParamsTest, AliasedConstraintMethodNotCompatible)
{
  // T's f accepts a Y whose type argument is an alias of X's. C's f needs
  // a Y with X's capability, so C's f can't stand in for T's.
  const char* src =
    "trait T[X]\n"
    "  fun f[Y: X!](y: Y): X\n"
    "class C[X] is T[X]\n"
    "  fun f[Y: X](y: Y): X => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type does not implement its provides list");
}

TEST_F(TypeParamsTest, AliasedConstraintChainMethodNotCompatible)
{
  // T's f accepts a Z whose type argument has Y's capability, an alias of
  // X's. C's f needs a Z with X's capability.
  const char* src =
    "trait T[X, Y: X!]\n"
    "  fun f[Z: Y](z: Z): X!\n"
    "class C[X, Y: X!] is T[X, Y]\n"
    "  fun f[Z: X](z: Z): X! => z\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type does not implement its provides list");
}

TEST_F(TypeParamsTest, MethodWithAliasedConstraintNotCompatible)
{
  // When X is iso, T's f accepts an iso Y, but C's f requires a tag Y.
  const char* src =
    "trait T[X]\n"
    "  fun f[Y: X](y: Y): X!\n"
    "class C[X] is T[X]\n"
    "  fun f[Y: X!](y: Y): X! => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "ir", errs));

  ASSERT_TRUE(first_error_has_frame("X #any is not in constraint X #any !: "
    "when the type argument is iso, iso is not in constraint iso!"));
}

TEST_F(TypeParamsTest, TypeArgNarrowedWithTheTypeParamInItsConstraint)
{
  // Z's type argument has X's capability, which the iftype narrows to #read.
  const char* src =
    "class A\n"
    "class G[X2, Y2: X2]\n"
    "primitive P\n"
    "  fun f[X: A #any, Z: X](z: Z) =>\n"
    "    iftype X <: A #read then G[X, Z] end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, AliasedConstraintCycleRejected)
{
  // A cyclic type parameter constraint that applies a capability or modifier
  // (`X: Y!, Y: X`) is rejected during type flattening.
  const char* src =
    "primitive P\n"
    "  fun f[X: Y!, Y: X](x: X): Y => x\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "type parameter 'X' has a cyclic capability or modifier constraint",
    "type parameter 'Y' has a cyclic capability or modifier constraint",
    NULL};
  DO(test_expected_errors(src, "flatten", errs));
}

TEST_F(TypeParamsTest, AliasedConstraintChain_ValidUses)
{
  // Aliasing ref, val, box or tag gives the same capability, and an X! can
  // hold any Y.
  const char* src =
    "class A\n"
    "class C[X: A #read, Y: X!]\n"
    "  var y: Y\n"
    "  new create(y': Y) => y = y'\n"
    "  fun get(): this->X => y\n"
    "  fun ref get_ref(): X => y\n"
    "  fun alias_param(y': Y!): X => y'\n"
    "class Same[X2, Y2: X2]\n"
    "  fun get(y: Y2): X2 => y\n"
    "class D[X, Y: X!]\n"
    "  var y: Y\n"
    "  new create(y': Y) => y = y'\n"
    "  fun box get_box(): box->X => y\n"
    "trait T[X]\n"
    "  fun f[Y: X!](y: Y): X!\n"
    "class E[X] is T[X]\n"
    "  fun f[Y: X!](y: Y): X! => y\n"
    "class G[X: A #any, Y: X!]\n"
    "  fun f(y: Y): X! iftype Y <: A box =>\n"
    "    object\n"
    "      fun apply(y': Y): X! => y'\n"
    "    end.apply(y)\n"
    "  fun f(y: Y): X! => y\n"

    "primitive P\n"
    "  fun read[X: A #read, Y: X!](y: Y): X => y\n"
    "  fun share[X: A #share, Y: X!](y: Y): X => y\n"
    "  fun alias_set[X: A #alias, Y: X!](y: Y): X => y\n"
    "  fun ref_cap[X: A ref, Y: X!](y: Y): X => y\n"
    "  fun to_alias[X, Y: X!](y: Y): X! => y\n"
    "  fun box_view[X, Y: X!](y: box->Y): box->X => y\n"
    "  fun tuple_alias[X, Y: X!](y: (Y, Y)): (X!, X!) => y\n"
    "  fun consumed[X: A #any, Y: X!](y: Y): X! => consume y\n"
    "  fun send[X: A #send, Y: X!](y: Y): X! => y\n"
    "  fun hop_alias[X, Y: X!, Z: Y](z: Z): X! => z\n"
    "  fun hop_plain[X, Y: X!, Z: Y](z: Z): Y => z\n"
    "  fun two_alias[X: A #read, Y: X!, Z: Y!](z: Z): X => z\n"
    "  fun forward[X: A #read, Y: X!](y: Y): X => read[X, Y](y)\n"
    "  fun forward_alias[X: A #any, Y: X!](y: Y): X! =>\n"
    "    Same[X!, Y].get(y)\n"
    "  fun same_alias[X](x: X!): X! => Same[X!, X!].get(x)\n"
    "  fun lambda[X: A #read, Y: X!](y: Y): X => {(y': Y): X => y'}(y)\n"
    "  fun obj[X: A #read, Y: X!](y: Y): X =>\n"
    "    object\n"
    "      fun apply(y': Y): X => y'\n"
    "    end.apply(y)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ModifiedTypeParamInConstraint_LambdaAndObjectUses)
{
  // Inside a lambda or object literal, a ! in an enclosing type parameter's
  // constraint means what it means in the enclosing method.
  const char* src =
    "class Box2[T]\n"
    "primitive P\n"
    "  fun alias_lambda[X, Y: Box2[X!]](y: Y): Box2[X!] =>\n"
    "    {(y': Y): Box2[X!] => y'}(y)\n"
    "  fun alias_obj[X, Y: Box2[X!]](y: Y): Y =>\n"
    "    object\n"
    "      fun apply(y': Y): Y => y'\n"
    "    end.apply(y)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, PartialApplication_KeepsWrittenModifiers)
{
  // A partial application keeps the ! and ^ written in the method's parameter
  // and result types.
  const char* src =
    "class Box2[T]\n"
    "primitive P\n"
    "  fun id[X](x: X!): X! => x\n"
    "  fun alias_partial[X](x: X!): X! => (P~id[X]())(x)\n"
    "  fun idb[X, Y: Box2[X!]](y: Y): Box2[X!] => y\n"
    "  fun nested_partial[X, Y: Box2[X!]](y: Y): Box2[X!] =>\n"
    "    (P~idb[X, Y]())(y)\n"
    "  fun take[X](x: X): X^ => consume x\n"
    "  fun eph_partial[X](x: X): X^ => (P~take[X]())(consume x)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// A type argument for Y in `Y: Z`, where Z has a capability set, must be in
// the constraint for each capability Z's type argument can have, not just for
// one of them. See ponylang/ponyc#7963.

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_ConcreteArgNotInConstraint)
{
  const char* src =
    "trait T\n"
    "class A is T\n"
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun h[Z: A #any]() => C[Z, A ref]\n"
    "  fun k[Z: A #any]() => C[Z, A val]\n"
    "  fun t[Z: A #any]() => C[Z, A tag]\n"
    "  fun r[Z: A #read]() => C[Z, A val]\n"
    "  fun a[Z: A #alias]() => C[Z, A ref]\n"
    "  fun s[Z: A #share]() => C[Z, A tag]\n"
    "  fun i[Z: (A #any & T #any)]() => C[Z, A ref]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_FailingCapabilityFrames)
{
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun h[Z: A #any]() => C[Z, A ref]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  const char* frame1[] = {
    "argument: A ref",
    "constraint: Z #any",
    "A ref is not in constraint A iso: ref is not in constraint iso",
    "A ref is not in constraint Z #any: when the type argument is iso",
    NULL};
  const char** frames[] = {frame1, NULL};
  DO(test_expected_error_frames(src, "ir", errs, frames));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_FailsForEveryCapability)
{
  // When the argument fails for every capability, the error doesn't name
  // one of them.
  const char* src =
    "class A\n"
    "class B\n"
    "class C[X, Y: X]\n"
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[Z: A #any]() => C[Id[Z] val, A ref]\n"
    "  fun g[Z: A #any]() => C[Z, B ref]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  const char* frame1[] = {
    "argument: A ref",
    "constraint: Id[Z #any] val",
    "A ref is not in constraint A val: ref is not in constraint val",
    NULL};
  const char* frame2[] = {
    "argument: B ref",
    "constraint: Z #any",
    "B ref is not a subtype of A #any",
    NULL};
  const char** frames[] = {frame1, frame2, NULL};
  DO(test_expected_error_frames(src, "ir", errs, frames));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_EphemeralConstraint)
{
  // When Z is A trn, A iso^ isn't in constraint A trn^.
  const char* src =
    "class A\n"
    "class C[X: #any*, Y: X]\n"
    "primitive P\n"
    "  fun f[Z: A #any]() => C[Z^, A iso^]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  const char* frame1[] = {
    "argument: A iso^",
    "constraint: Z #any ^",
    "A iso^ is not in constraint A trn^: iso^ is not in constraint trn^",
    "A iso^ is not in constraint Z #any ^: when the type argument is trn",
    NULL};
  const char** frames[] = {frame1, NULL};
  DO(test_expected_error_frames(src, "ir", errs, frames));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_ArgInMethodBody)
{
  // With Z as A iso, this would turn an A ref into an A iso.
  const char* src =
    "class A\n"
    "  var x: U64 = 0\n"
    "class C[X, Y: X]\n"
    "  fun f(y: Y): X^ => consume y\n"
    "primitive P\n"
    "  fun h[Z: A #any](a: A ref): Z^ => C[Z, A ref].f(a)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_AliasedTypeParamArg)
{
  const char* src =
    "class A\n"
    "class G[X2, Y2: X2]\n"
    "primitive P\n"
    "  fun g[X2, Y2: X2](y: Y2): X2 => y\n"
    "  fun f[X: A #any, Y: X!](y: Y) => G[X, Y]\n"
    "  fun h[X: A #send](x: X!): X => g[X, X!](x)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_UnrelatedTypeParamArg)
{
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun f[Z: A #any, W: A #any]() => C[Z, W]\n"
    "  fun g[Z: A #any, W: A #read]() => C[Z, W]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_AliasedConstraint)
{
  const char* src =
    "class A\n"
    "class D[X, Y: X!]\n"
    "primitive P\n"
    "  fun f[Z: A #share]() => D[Z, A val]\n"
    "  fun g[Z: A #read]() => D[Z, A box]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_ConstraintChain)
{
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun f[V: A #any, Z: V]() => C[Z, A ref]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_IftypeNarrowedToSet)
{
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun f[Z: Any #any]() =>\n"
    "    iftype Z <: A #read then C[Z, A ref] end\n"
    "  fun g[Z: A #alias]() =>\n"
    "    iftype Z <: A #send then C[Z, A val] end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  // In g, Z narrows to A #share, and A val doesn't fit Z as A tag.
  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_ProvidesList)
{
  const char* src =
    "class A\n"
    "trait T[X, Y: X]\n"
    "class K[Z: A #any] is T[Z, A ref]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_MethodGuard)
{
  // The guard narrows Z to A #read, and A ref doesn't fit Z as A val.
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "class K[Z: A #any]\n"
    "  fun f() iftype Z <: A ref or Z <: A val => C[Z, A ref]\n"
    "  fun f() => None\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_LambdaBody)
{
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun f[Z: A #any]() => {() => C[Z, A ref]; None}\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_ObjectBody)
{
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun f[Z: A #any]() =>\n"
    "    object\n"
    "      fun apply() => C[Z, A ref]\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_DefaultTypeArg)
{
  const char* src =
    "class A\n"
    "class C[X, Y: X = X!]\n"
    "primitive P\n"
    "  fun f[Z: A #any]() => C[Z]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_InferredTypeArg)
{
  const char* src =
    "class A\n"
    "primitive G\n"
    "  fun g[X, Y: X](x: X, y: Y) => None\n"
    "primitive P\n"
    "  fun h[Z: A #any](z: Z, a: A ref) => G.g(consume z, a)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_UnionConstraint)
{
  const char* src =
    "class A\n"
    "class D[X, Y: (X | None)]\n"
    "primitive P\n"
    "  fun f[Z: A #any]() => D[Z, A ref]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_MethodNotCompatible)
{
  // When X is iso, T's f accepts a tag Y, but C's f requires an iso Y.
  const char* src =
    "class A\n"
    "trait T[X: A #any]\n"
    "  fun f[Y: X!](y: Y): X\n"
    "class C[X: A #any] is T[X]\n"
    "  fun f[Y: X](y: Y): X => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type does not implement its provides list");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_TraitMethodConstraint)
{
  // When X is iso, T's f accepts an A ref Y, but C's f requires an iso Y.
  const char* src =
    "class A\n"
    "trait T[X: A #any]\n"
    "  fun f[Y: A ref](y: Y): None\n"
    "class C[X: A #any] is T[X]\n"
    "  fun f[Y: X](y: Y): None => None\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "type does not implement its provides list");
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_NoLowerBoundMessage)
{
  // A trait or interface constraint has no lower bound, and the error
  // says so once, not once for each capability of the set.
  const char* src =
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun f[Z: Any #share]() => C[Z, String ref]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  const char* frame1[] = {
    "argument: String ref",
    "constraint: Z #share",
    "String ref is not a subtype of Z #share: the type parameter has no lower "
      "bounds",
    NULL};
  const char** frames[] = {frame1, NULL};
  DO(test_expected_error_frames(src, "ir", errs, frames));
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_NarrowedByAUnion)
{
  // Z's constraint allows ref, val and box, and the iftype allows ref and tag.
  // So Z's type argument is A ref inside the iftype.
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "primitive P\n"
    "  fun h[Z: A #read]() =>\n"
    "    iftype Z <: (A ref | A tag) then C[Z, A ref] end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, CapSetTypeParamConstraint_ValidUses)
{
  // A written capability set in a constraint is met by any one of its
  // members. An argument with a capability conversion, such as Id[Z] val,
  // has that capability whatever Z's type argument is, also when Z is
  // narrowed by a union.
  const char* src =
    "class A\n"
    "class C[X, Y: X]\n"
    "class D[X, Y: X!]\n"
    "class E[X: A #any]\n"
    "class U[X, Y: (X | None)]\n"
    "class G[X2, Y2: X2]\n"
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun single[Z: A ref]() => C[Z, A ref]\n"
    "  fun same[Z: A #any]() => C[Z, Z]\n"
    "  fun chain[Z: A #any, W: Z]() => C[Z, W]\n"
    "  fun alias_same[Z: A #share]() => D[Z, Z]\n"
    "  fun alias_bang[Z: A #any]() => D[Z, Z!]\n"
    "  fun read_alias[X: A #read, Y: X!]() => G[X, Y]\n"
    "  fun narrowed[Z: A #any]() =>\n"
    "    iftype Z <: A ref then C[Z, A ref] end\n"
    "  fun written() => E[A ref]\n"
    "  fun none[Z: A #any]() => U[Z, None]\n"
    "  fun conv_val[Z: A #any]() => C[Id[Z] val, A val]\n"
    "  fun conv_tag[Z: A #any]() => C[Id[Z] tag, A tag]\n"
    "  fun conv_box[Z: A #read]() => C[Id[Z] box, A box]\n"
    "  fun narrowed_conv[Z: A #any]() =>\n"
    "    iftype Z <: A #read then C[Id[Z] val, A val] end\n"
    "  fun union_conv[Z: (A #read & (A ref | A box))]() =>\n"
    "    C[Id[Z] val, A val]\n"
    "class K[Z: A #any]\n"
    "  fun guard_conv() iftype Z <: A ref or Z <: A box =>\n"
    "    C[Id[Z] val, A val]\n"
    "  fun guard_conv() => None\n"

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
    "primitive Mk[K: Con #read]\n"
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
    "primitive Mk[K: Con #read]\n"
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
    "primitive Mk[K: Con #read]\n"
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
    "primitive Mk[K: Con #read]\n"
    "  fun make(): Holder[K->String ref] => Holder[K->String ref]";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ViewpointTypeArgTrnDoesNotSatisfyReadConstraint)
{
  // K->String trn is String trn when K is ref, and trn isn't in #read.
  const char* src =
    "class Holder[A: String #read]\n"
    "primitive Mk[K: Con #read]\n"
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

// Type parameters constrained by other type parameters. See
// ponylang/ponyc#6920.

TEST_F(TypeParamsTest, ConstraintChainThroughIsectDeclaredLater)
{
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[C: B, B: (A & Show val), A: Any val]\n"
    "  new create() => None\n"
    "  fun f(c: C): U8 => c.show()\n"

    "actor Main\n"
    "  new create(env: Env) => G[Item, Item, Item].f(Item)";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ConstraintCycleHasNoMethods)
{
  // `[A: B, B: A]` constrains nothing, so a B has no `show`. See
  // ponylang/ponyc#6920.
  const char* src =
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[A: B, B: A]\n"
    "  new create() => None\n"
    "  fun f(b: B): U8 => b.show()\n";

  TEST_ERRORS_1(src, "couldn't find 'show' in 'B'");
}

TEST_F(TypeParamsTest, ConstraintLeadingIntoCycleHasNoMethods)
{
  // C's constraint leads into the loop between A and B, so the error names B,
  // the first type parameter on the loop. `[A, C: A]` names A the same way.
  const char* src =
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[C: B, B: A, A: B]\n"
    "  new create() => None\n"
    "  fun f(c: C): U8 => c.show()\n";

  TEST_ERRORS_1(src, "couldn't find 'show' in 'B'");
}

TEST_F(TypeParamsTest, ConstraintChainToUnconstrainedHasNoMethods)
{
  const char* src =
    "class G[A, B: A]\n"
    "  new create() => None\n"
    "  fun f(b: B): U8 => b.show()\n";

  TEST_ERRORS_1(src, "couldn't find 'show' in 'A'");
}

TEST_F(TypeParamsTest, ConstraintCycleOfThreeHasNoMethods)
{
  const char* src =
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[A: B, B: C, C: A]\n"
    "  new create() => None\n"
    "  fun f(b: B): U8 => b.show()\n";

  TEST_ERRORS_1(src, "couldn't find 'show' in 'B'");
}

TEST_F(TypeParamsTest, UnionConstraintKeepsMemberThatAdmitsMore)
{
  // `I1 ref` is a subtype of `(I1 tag & I2 box)`, but only `I1 ref` admits
  // `C ref`.
  const char* src =
    "interface I1\n"
    "interface I2\n"
    "class C\n"
    "primitive P\n"
    "  fun u[T: ((I1 tag & I2 box) | I1 ref)](x: T): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.u[C ref](C)\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionConstraintOfTwoCapabilitiesAdmitsBoth)
{
  const char* src =
    "class C\n"
    "primitive P[A: (C ref | C box)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P[C ref]\n"
    "    P[C box]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionInIntersectionConstraintAdmitsEachMember)
{
  const char* src =
    "interface I1\n"
    "  fun a(): U8\n"
    "interface I2\n"
    "  fun b(): U8\n"
    "class C\n"
    "  fun a(): U8 => 1\n"
    "  fun b(): U8 => 2\n"
    "primitive P[A: ((I1 ref | I1 box) & I2 #read)]\n"
    "  fun f(x: A): U8 => x.a() + x.b()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P[C ref]\n"
    "    P[C box]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionConstraintDoesNotAdmitOtherCapability)
{
  const char* src =
    "class C\n"
    "primitive P[A: (C ref | C box)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P[C val]\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, FieldReadThroughUnionConstraintOfTwoCapabilitiesRejected)
{
  // Each member has the field, but ponyc can't read a field through a union.
  const char* src =
    "class C\n"
    "  let n: U32 = 7\n"
    "primitive P[A: (C ref | C box)]\n"
    "  fun f(x: A): U32 => x.n\n";

  const char* errs[] = {
    "can't lookup field n in C ref in a union type",
    "can't lookup field n in C box in a union type",
    NULL
  };

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeParamsTest, OrGuardOfTwoCapabilitiesDoesNotNarrowToOne)
{
  // In f's guarded body, A can be `C ref`. If A were narrowed to `C box`
  // alone, Cast[A] would return a `box`, here a `val`, as a `C ref`.
  const char* src =
    "class C\n"
    "  var n: U32 = 1\n"
    "primitive Cast[X: C box]\n"
    "  fun apply(b: C box): X => b\n"
    "primitive P[A: Any #read]\n"
    "  fun f(b: C box, a: A): A => a\n"
    "  fun f(b: C box, a: A): A iftype A <: C ref or A <: C box =>\n"
    "    Cast[A](b)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: C val = recover val C end\n"
    "    let w: C ref = P[C ref].f(v, C)\n"
    "    w.n = 99\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, UnionInIntersectionInUnionConstraintAdmitsEachMember)
{
  const char* src =
    "interface I1\n"
    "  fun a(): U8\n"
    "interface I2\n"
    "  fun b(): U8\n"
    "class C\n"
    "  fun a(): U8 => 1\n"
    "  fun b(): U8 => 2\n"
    "class D\n"
    "primitive P[A: (((I1 ref | I1 box) & I2 #read) | D ref)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P[C ref]\n"
    "    P[C box]\n"
    "    P[D ref]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionConstraintDropsMemberThatAdmitsNothingMore)
{
  // The constraint is one type, and its methods can be called.
  const char* src =
    "class C\n"
    "  fun n(): U32 => 7\n"
    "type Same is C ref\n"
    "primitive First[A: (C ref | Same)]\n"
    "  fun f(x: A): U32 => x.n()\n"
    "primitive Last[A: (Same | C ref)]\n"
    "  fun f(x: A): U32 => x.n()\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionConstraintKeepsMemberThatIsNotSubtype)
{
  // `I #read` admits `C ref`, but `C ref` isn't a subtype of it. If the
  // constraint were `I #read` alone, it would be constructable, and `I ref`
  // wouldn't fit it.
  const char* src =
    "interface I\n"
    "  new create()\n"
    "class C\n"
    "  new create() => None\n"
    "primitive P[A: (C ref | I #read)]\n"
    "primitive Q\n"
    "  fun f() => P[I ref]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionInTypeArgumentThroughAliasIsNotAConstraint)
{
  // W has its type parameter in a type argument of G, so the union isn't a
  // constraint. `G[C box]` doesn't fit, because type arguments have to be
  // equal.
  const char* src =
    "type W[X: Any #read] is G[X] ref\n"
    "class C\n"
    "  var n: U32 = 1\n"
    "interface H[X: Any #read]\n"
    "  fun f[T: X](b: C box): T\n"
    "primitive J\n"
    "  fun f[T: C box](b: C box): T => b\n"
    "class G[X: Any #read]\n"
    "  let h: H[X] val\n"
    "  new create(h': H[X] val) => h = h'\n"
    "primitive P[Y: W[(C ref | C box)]]\n"
    "  fun go(y: Y, b: C box): C ref => y.h.f[C ref](b)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g: G[C box] ref = G[C box](J)\n"
    "    let v: C val = recover val C end\n"
    "    let w: C ref = P[G[C box] ref].go(g, v)\n"
    "    w.n = 99\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeParamsTest, UnionInTypeArgumentOfConstraintAdmitsEachMember)
{
  // G's type argument has both members, so `Y` can be a `C ref`.
  const char* src =
    "class C\n"
    "class G[X: Any #read]\n"
    "  fun get[Y: X](y: Y): Y => y\n"
    "primitive P[A: G[(C ref | C box)] ref]\n"
    "  fun f(x: A, c: C ref): C ref => x.get[C ref](c)\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionConstraintOfMethodInUnionAlias)
{
  // f in I takes `C ref`, and so does f in K, so K is a subtype of I, and
  // `Either` is `I`. A K is still an Either.
  const char* src =
    "class C\n"
    "interface val I\n"
    "  fun f[X: C ref](x: X): None\n"
    "primitive K\n"
    "  fun f[X: (C ref | C box)](x: X): None => None\n"
    "type Either is (I | K)\n"
    "primitive P\n"
    "  fun g(): Either => K\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionConstraintOfAliasAdmitsEachMember)
{
  const char* src =
    "class C\n"
    "class G[X]\n"
    "type Only[X: (C ref | C box)] is G[X]\n"
    "primitive P\n"
    "  fun f(a: Only[C ref], b: Only[C box]) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, BoxIsNotAnyTypeInUnionConstraint)
{
  // A can be `C ref`.
  const char* src =
    "class C\n"
    "primitive P[A: (C ref | C box)]\n"
    "  fun f(b: C box): A => b\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, MethodWithNarrowerConstraintThanUnionRejected)
{
  // I's f takes `C ref`, and P's doesn't.
  const char* src =
    "class C\n"
    "interface val I\n"
    "  fun f[A: (C ref | C box)](): None\n"
    "primitive P\n"
    "  fun f[A: C box](): None => None\n"
    "primitive Q\n"
    "  fun g(): I => P\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, GuardAfterUnionGuardOfTwoCapabilitiesUnreachable)
{
  const char* src =
    "class C\n"
    "primitive P[A: Any #read]\n"
    "  fun f(): U8 iftype A <: (C ref | C box) => 1\n"
    "  fun f(): U8 iftype A <: C ref => 2\n"
    "  fun f(): U8 => 0\n";

  TEST_ERRORS_1(src, "unreachable");
}

TEST_F(TypeParamsTest, UnionConstraintOfLambdaAdmitsEachMember)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(r: C ref, b: C box) =>\n"
    "    let l = {[A: (C ref | C box)](x: A) => None}\n"
    "    l[C ref](r)\n"
    "    l[C box](b)\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionConstraintOfTwoCapabilitiesIsNotConstructable)
{
  // `(I ref | I box)` admits I itself, which has no code for its constructor.
  const char* src =
    "interface I\n"
    "  new create()\n"
    "primitive P[A: (I ref | I box)]\n"
    "  fun f() => A.create()\n"
    "primitive Q\n"
    "  fun f() => P[I ref].f(); P[I box].f()\n";

  TEST_ERRORS_1(src, "can't call a constructor on type parameter A, because "
    "its constraint isn't constructable");
}

TEST_F(TypeParamsTest, UnionConstraintWithDefaultCapabilitiesAdmitsEachMember)
{
  // The union is `(I box | C ref)`.
  const char* src =
    "interface box I\n"
    "  fun a(): U8\n"
    "class C\n"
    "  fun a(): U8 => 1\n"
    "primitive P[A: (I | C)]\n"
    "primitive Q\n"
    "  fun f() => P[C]; P[I]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, TypeArgumentsOnTypeParameterInExpression)
{
  // In an expression, they are the type arguments of `apply`.
  const char* prefix =
    "trait HasApply\n"
    "  new val create()\n"
    "  fun apply[X: Any val](x: X): X => x\n"
    "trait NoCreate\n"
    "  fun apply[X: Any val](x: X): X => x\n"
    "class G[A: HasApply val, N: NoCreate val, U]\n";

  const char* tests[][2] = {
    {"fun f(): U8 => A[U8](1)", NULL},
    {"fun f() => A[U8]", "can't reference a method without calling it"},
    {"fun f() => A[U8, U8](1)", "too many type arguments"},
    {"fun f() => N[U8](1)", "couldn't find 'create' in 'NoCreate'"},
    {"fun f() => U[U8](1)", "couldn't find 'apply' in 'U'"},
    {"fun f(x: A[U8]) => None",
      "can't qualify a type parameter with type arguments"}};

  for(auto test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(prefix) + "  " + test[0] + "\n";

    if(test[1] == NULL)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), test[1]);
  }
}

static const char* union_constraint_types =
  "trait T\n"
  "  fun box t(): None => None\n"
  "class C is T\n"
  "  fun ref r(): None => None\n"
  "  fun box b(): None => None\n"
  "class D is T\n"
  "  fun ref r(): None => None\n"
  "  fun box b(): None => None\n"
  "class E\n"
  "class G[X]\n"
  "primitive Q\n"
  "class H[X: Any #any, W: X]\n"
  "type CRefOrVal is (C ref | C val)\n"
  "type CRefOrT is (C ref | T box)\n"
  "type Or[X: Any #any] is (X | C box)\n"
  "type AndC[X: Any #any] is (X & C ref)\n"
  "type JustD is D ref\n"
  "interface Get\n"
  "  fun get(): U8\n"
  "class HasGet[X: Any val]\n"
  "  let x: X\n"
  "  new create(x': X) => x = x'\n"
  "  fun get(): X => x\n"
  "type Alias[X: Any #any] is X!\n"
  "type OrDBox[X: Any #any] is (X | D box)\n"
  "actor Main\n"
  "  new create(env: Env) => None\n"
  "primitive P\n";

TEST_F(TypeParamsTest, ValueThatFitsEveryElementOfAUnionConstraint)
{
  const char* tests[] = {
    "fun f[A: (C ref | C box)](): A => C",
    "fun f[A: (C ref | C box)](s: C ref): A => s",
    "fun f[A: (C val | C box)](s: C val): A => s",
    "fun f[A: (C trn | C box)](s: C trn): A => consume s",
    "fun f[A: (C iso | C tag)](s: C iso): A => consume s",
    "fun f[A: (C ref | C box | C tag)](s: C ref): A => s",
    "fun f[A: (Or[C ref] | C tag)](s: C ref): A => s",
    "fun f[A: Or[C ref]](s: C ref): A => s",
    "fun f[A: (C ref | C box), B: A](s: C ref): B => s",
    "fun f[A: ((C ref | C box) & T #read)](s: C ref): A => s",
    "fun f[A: ((C ref & T ref) | C box)](s: C ref): A => s",
    // A is a C ref here, though one union has a D and the other a val.
    "fun f[A: ((C ref | D ref) & (C ref | C val))](s: C ref): A => s",
    "fun f[A: C #any](s: C ref): None =>\n"
    "    iftype A <: (C ref | C box) then let a: A = s end",
    "fun f[A: (Q val | Q box)](): A => Q",
    "fun f[A: (Main tag | Main ref)](s: Main ref): A => s",
    "fun f[A: (G[U8] ref | G[U8] box)](s: G[U8] ref): A => s",
    // For each type argument, box->A is one that the value fits.
    "fun f[A: (C ref | C val)](s: C val): box->A => s",
    "fun f[A: (C trn | C box)](s: {ref(): C trn} ref): box->A => s()",
    "fun f[A: C iso](c: C iso) => let y: A! = consume c",
    // A! is a C tag for C iso, and a C box for C trn.
    "fun f[A: (C trn | C box)](s: {(): C trn^}): A! => s()",
    "fun f[A: C iso](s: {(): C iso^}): A! => s()",
    "fun f[A: C #send](s: {(): C iso^}): A! => s()",
    "fun f[A: C iso](c: C iso) => let y: A! = c",
    "fun f[A: C trn](c: C trn) => let y: A! = c",
    "fun f[A: C iso](c: C iso, g: {(A!)}) => g(c)",
    "fun f[A: C iso, B: A](c: A) => let y: B! = c",
    "fun f[A: C #any](c: C iso) =>\n"
    "    iftype A <: C iso then let y: A! = c end",
    "fun f[A: (C trn & (C trn | C box))](c: C trn) => let y: A! = c",
    "fun f[A: C #send](s: C val): A! => s",
    "fun f[A: (C trn | C box)](s: {ref(): C ref} ref): A! => s()",
    "fun f[A: (C iso | C tag)](s: {ref(): C iso} ref): A => s()",
    // C iso! is a C tag, and C trn! is a C box.
    "fun f[A: (C iso! | C box)](s: C box): A => s",
    "fun f[A: (C trn! | C ref)](s: C ref): A => s",
    "fun f[A: (Alias[C iso] | C box)](s: C box): A => s",
    "fun f[A: ((C iso! | C ref) & T #any)](s: C ref): A => s",
    "fun f[A: (C trn! | C ref), B: A](s: C ref): B => s",
    // The union doesn't change what a plain type beside it accepts.
    "fun f[A: Any #any, B: (C trn & (A | D box))](\n"
    "    s: {ref(): C trn} ref): B => s()",
    "fun f[A: C trn, X: (C trn | C box), B: (A & (X | None))](\n"
    "    s: {ref(): C trn} ref): B => s()",
    "fun f[A: C trn, B: (A & (C trn | C box))](s: {ref(): C trn} ref): B =>\n"
    "    s()",
    // The value fits each type that the type parameter in the union allows.
    "fun f[A: C ref, B: (A | C box)](s: C ref): B => s",
    "fun f[A: C ref, B: (C box | A)](s: C ref): B => s",
    "fun f[A: C ref, B: ((A & C ref) | C box)](s: C ref): B => s",
    "fun f[A: C ref, B: ((A | C box) & C #read)](s: C ref): B => s",
    "fun f[A: C ref, B: Or[A]](s: C ref): B => s",
    "fun f[A: (C ref | C box), B: (A | C tag)](s: C ref): B => s",
    "fun f[A: ((D ref | C iso) & (D #read | C trn)), B: (A | D ref)](\n"
    "    s: D ref): B => s",
    "fun f[A: ((C box & T box) | C box), B: (A | C box)](s: C ref): B => s",
    "fun f[A: (C box | C tag), B: ((A & C box) | C box)](s: C ref): B => s",
    "fun f[A: C iso, B: ((A & C iso) | C tag)](s: {ref(): C iso} ref): B =>\n"
    "    s()",
    "fun f[A: C iso, B: (A | C tag)](): B => C",
    // Only a C ref is in (A & C ref), whatever A is.
    "fun f[A: T ref, B: ((A & C ref) | C box)](s: C ref): B => s",
    "fun f[A: Any #any, B: ((C ref & A) | C box)](s: C ref): B => s",
    // Through more than one type parameter, and through a shared one.
    "fun f[A: C ref, B: (A | C box), X: (B | C tag)](s: C ref): X => s",
    "fun f[A: C ref, X: (A | C box), Y: (C box | A), Z: (X | Y)](\n"
    "    s: C ref): Z => s",
    "fun f[A: C iso](): None =>\n"
    "    iftype A <: (D box | C #send) then\n"
    "      let h: (H[A, C iso] | None) = None\n"
    "    end",
    // The A! of a C trn^ is a C trn, so only (C trn^, C trn) enters the inner
    // branch, where both box->A! and B! are C box.
    "fun f[A: C #any*, B: A!](): None =>\n"
    "    iftype A <: (C trn^ | C ref) then\n"
    "      iftype B <: C trn then\n"
    "        let h: (H[box->A!, B!] | None) = None\n"
    "      end\n"
    "    end"
  };

  for(const char* test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test + "\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(TypeParamsTest, ValueThatDoesntFitEveryElementOfAUnionConstraint)
{
  const char* body = "function body isn't the result type";
  const char* assign = "right side must be a subtype of left side";
  const char* outside = "type argument is outside its constraint";

  // `s()` is a value that nothing has recovered, unlike a constructor call.
  const char* tests[][2] = {
    {"fun f[A: (C ref | C val)](s: C ref): A => s", body},
    {"fun f[A: (C ref | C box)](s: C box): A => s", body},
    {"fun f[A: (C ref | D ref)](s: C ref): A => s", body},
    {"fun f[A: CRefOrVal](s: C ref): A => s", body},
    {"fun f[A: (CRefOrT | C box)](s: C ref): A => s", body},
    {"fun f[A: (C ref | T box)](s: C ref): A => s", body},
    // A trait has subtypes that the constraint doesn't name.
    {"fun f[A: ((C ref | D ref) & T ref)](s: C ref): A => s", body},
    {"fun f[A: ((C ref | D ref) & T ref & D ref)](s: C ref): A => s", body},
    // Two unions, and the value fits only one element of each.
    {"fun f[A: ((C ref | D ref) & (C ref | D ref | E ref))](s: C ref): A => s",
      body},
    {"fun f[A: (C ref | C val)](s: C ref): box->A => s", body},
    // The type argument can be C trn^ or C iso^, and the value can have other
    // aliases.
    {"fun f[A: (C #send* | C tag)](s: {ref(): C iso} ref): A => s()", body},
    {"fun f[A: Any #any, B: (C #any* & (A | D box))](\n"
      "    s: {ref(): C trn} ref): B => s()", body},
    // The value has to fit each type that a type parameter in the union allows.
    {"fun f[A: C ref, B: (A | D ref)](s: C ref): B => s", body},
    {"fun f[A: C val, B: (A | C box)](s: C ref): B => s", body},
    {"fun f[A: (C ref | C val), B: (A | C box)](s: C ref): B => s", body},
    {"fun f[A: C ref, B: Or[A], X: (B | D ref)](s: C ref): X => s", body},
    // A trait has subtypes that the constraint doesn't name, also if another
    // type parameter names it.
    {"fun f[A: T ref, B: (A | C box)](s: C ref): B => s", body},
    {"fun f[A: Any #any, B: (A | C box)](s: C ref): B => s", body},
    {"fun f[A: T ref, B: ((A & T ref) | C box)](s: C ref): B => s", body},
    // A can be (C ref | C val), and then B can be only one of those.
    {"fun f[A: (C ref | C val), B: (A | C box)](s: A): B => s", body},
    // A! can be C iso or C trn, and c still has another alias.
    {"fun f[A: C #send*](c: C iso) => let y: A! = c", assign},
    {"fun f[A: C #any*](c: C trn) => let y: A! = c", assign},
    {"fun f[A: C #send*](c: C iso, g: {(A!)}) => g(c)",
      "argument not assignable to parameter"},
    {"fun f[A: C #send*, B: A](c: A!) => let y: B! = c", assign},
    {"fun f[A: C #any*](c: C iso) =>\n"
      "    iftype A <: C iso^ then let y: A! = c end", assign},
    {"fun f[A: (C #any* & (C #any* | C box))](c: C trn) => let y: A! = c",
      assign},
    // For C box, iso->A is a tag.
    {"fun f[A: (C trn | C box)](s: iso->A) =>\n"
      "    match consume s | let y: A => None end",
      "this capture violates capabilities"},
    // A constraint check compares exactly, and A! can be a C tag.
    {"fun f[A: C iso]() => let h: (H[A!, C iso^] | None) = None", outside},
    {"fun f[A: C #send*](s: C val): A! => s", body},
    // A! can be C trn, which a C ref isn't.
    {"fun f[A: (C #any* | C box)](s: {ref(): C ref} ref): A! => s()", body},
    {"fun f[A: C #any](s: C ref): None =>\n"
      "    iftype A <: (C ref | C box) then None else let a: A = s end",
      assign},
    {"fun f[A: (C ref | C iso | C tag)](s: C val): None =>\n"
      "    iftype A <: (C #send | C tag) then let a: A = s end", assign},
    // B can be C trn^ when A is C trn^, and then B! is C trn while box->A! is
    // C box.
    {"fun f[A: C #any*, B: A](): None =>\n"
      "    iftype A <: (C trn^ | C ref) then\n"
      "      iftype B <: C trn^ then\n"
      "        let h: (H[box->A!, B!] | None) = None\n"
      "      end\n"
      "    end", outside},
    // A! is a C tag when A is C iso.
    {"fun f[A: C iso](): None =>\n"
      "    let h: (H[A!, C iso] | None) = None", outside},
    // A C val is a C #read and a C val, but A isn't always C val.
    {"fun f[A: (C #read | C val)](): None =>\n"
      "    let h: (H[A, C val] | None) = None", outside}
  };

  for(auto test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test[0] +
      "\n";
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), test[1]);
  }
}

TEST_F(TypeParamsTest, ValueThatFitsAClassInAnIntersectionConstraint)
{
  const char* tests[] = {
    // B can only be a C ref, whatever A is.
    "fun f[A: T ref, B: (A & C ref)](s: C ref): B => s",
    "fun f[A: T ref, B: (C ref & A)](s: C ref): B => s",
    "fun f[A: T ref, B: (A & C #any)](s: C ref): B => s",
    "fun f[A: T ref, B: (A & (T ref & C ref))](s: C ref): B => s",
    "fun f[A: T ref, X: A, B: (X & A & C ref)](s: C ref): B => s",
    "fun f[A: Any ref, B: (A & G[A] ref)](s: G[A] ref): B => s",
    "fun f[A: T iso, B: (A & C iso)](): B => C",
    "fun f[A: Any val, B: (A & U8)](s: U8): B => s",
    // No A gets to the inner branch.
    "fun f[A: T ref](a: A, s: C ref, d: D ref): A =>\n"
      "    iftype A <: C ref then iftype A <: D ref then d else s end\n"
      "    else a end",
    // A can be the E.
    "fun f[A: Any ref, B: (G[E ref] ref & G[A] ref)](s: G[E ref] ref): B => s",
    "fun f[A: Any ref, B: (G[E ref] ref & G[A] ref)](s: G[A] ref): B => s",
    "fun f[A: Any ref, B: ((G[A] ref | G[A] val) & G[E ref] #any)]\n"
      "    (s: G[A] iso): B => consume s",
    // The value is a Get if B can be anything.
    "fun f[X: Any val, A: Any ref, B: (A & HasGet[X] ref & Get ref)]\n"
      "    (s: HasGet[X] ref): B => s",
    "fun f[A: T ref, B: AndC[A]](s: C ref): B => s",
    "fun f[A: T ref, B: T ref](b: B, s: C ref): B =>\n"
    "    iftype B <: (A & C ref) then s else b end",
    "fun f[A: T ref, B: (A & C ref)](b: B, s: C ref): B =>\n"
    "    if true then b else s end",
    // B can only be an A.
    "fun f[A: T ref, B: (A & C ref)](b: B): A => b"
  };

  for(const char* test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test + "\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

// The constraints of the type parameters decide together what a type argument
// can be.
TEST_F(TypeParamsTest, TypeArgumentFitsInEachCaseOfTheConstraints)
{
  struct { const char* method; bool fits; } cases[] =
  {
    // A has to be a U8.
    {"f[A: Any val, B: (Box[A] & Box[U8])](): Need[A] => Need[A]", true},
    {"f[A: Any val, B: (Box[A] & Box[U8])]() => P.need[A]()", true},
    {"f[A: Any val, K: Need[A], B: (Box[A] & Box[U8])]() => None", true},
    {"f[A: Any val, B: Box[A]]() => iftype B <: Box[U8] then Need[A] end",
      true},
    {"f[A: Any val, B: (Box[A] & (Box[U8] | Box[U16])),\n"
      "    K: (Box[A] & (Box[U8] | Box[U32]))]() => Need[A]", true},
    {"f[A: Any val, B: Box[A]]() => Need[A]", false},
    {"f[A: Any val, B: (Box[A] & (Box[U8] | Box[U16]))]() => Need[A]", false},

    // A is a union, and N needs a concrete type argument.
    {"f[A: Any val, B: (Box[A] & Box[(U8 | U16)])]() => Need[A]", false},

    // A type parameter names the other one in its constraint.
    {"f[A: Any val, B: (Box[A] & Box[(U8 | U16)])]() => Two[A, U8]", true},
    {"f[A: Any val, B: (Box[A] & Box[(U8 | U16)])]() => Two[U8, A]", false},
    {"f[A: Any val, K: Any val, B: (Pair[A, K] &\n"
      "    (Pair[U8, U16] | Pair[U16, U8]))]() => Two[(U8 | U16), A]", true},

    // The capability has to be the same as in the constraint.
    {"f[A, B: (Box[A] & Box[C iso])]() => Two[A, C iso]", true},
    {"f[A, B: (Box[A] & Box[C iso])]() => Two[A, C val]", false},
    {"f[A, B: (Box[A] & Box[C iso])]() => Two[A, C tag]", false},
    {"f[A: C #read, B: (Box[A] & Box[C ref])]() => Two[A, C ref]", true},
    {"f[A: C #read, B: (Box[A] & Box[C ref])]() => Two[A, C box]", false},
    {"f[A, B: (Box[A] & Box[C val])]() => Two[A, C iso]", false},

    // A type parameter without a constraint doesn't allow an iso^.
    {"f[A: C #any, B: (Box[A] & Box[C iso])]() => Hold[A^]", false},
    {"f[A: C #any, K, B: (Pair[A, K] & Pair[A, U8])]() => Hold[A^]", false},
    {"f[A: C #any*, B: (Star[A] & Star[C iso^])]() => Hold[A]", false},
    {"f[A: C #any*, B: (Star[A] & Star[C iso])]() => Hold[A]", true},
    {"f[A: C #any, B: (Box[A] & Box[C val])]() => Hold[A^]", true},

    // The type argument is inferred.
    {"f[A: Any val, B: (Box[A] & Box[U8])](a: A) => P.take(a)", true},
    {"f[A: Any val, B: Box[A]](a: A) => P.take(a)", false},

    // An object literal and a partial application, which becomes one, only have
    // the type parameters that they name.
    {"f[A: Any val, B: (Box[A] & Box[U8])]() => P~need[A]()", false},
    {"f[A: Any val, B: (Box[A] & Box[U8])]() =>\n"
      "    object fun m() => Need[A] end", false},
    {"f[A: Any val, B: (Box[A] & Box[U8])]() =>\n"
      "    object fun m(b: (B | None)) => Need[A] end", true},

    // Z and Y have to be the same.
    {"f[Z: C #any, Y: Z]() => Two[Y, Z]", true},
    {"f[Z: C #any, Y: (Z | None)]() => Two[Z, Y]", false},

    // No type is a C and a D, so Z can only be a C ref.
    {"f[Z: (C #any & (C ref | D val))]() => Two[Z, C ref]", true},
    {"f[Z: (C #any & (D val | C ref))]() => Two[Z, C ref]", true},
    {"f[W: C #any, Z: (W & (C ref | D val))]() => Two[Z, C ref]", true},
    {"f[Z: (C #any & (C ref | C val))]() => Two[Z, C ref]", false},

    // Q can be a (C ref | C val), also without the D.
    {"f[Q: (Any #read & (C #any | D iso)), R: Q]() => Two[R, Q]", false},
    {"f[Q: (Any #read & (C #any | D iso))]() => NeedC[Q]", false},
    {"f[Q: (Any #read & (C #any | D iso)), R: Q]() => NeedC[(Q | R)]", false},
    {"f[Q: (Any #read & (C #any | D iso)),\n"
      "    B: (Box[Q] & (Box[(C val | C ref)] | Box[C ref]))]() => NeedC[Q]",
      false},
    {"f[Q: (C #read & (C ref | D iso))]() => NeedC[Q]", true},

    // A type can be a T1 and a T2.
    {"f[Z: (T1 #any & (T1 ref | T2 val))]() => Two[Z, T1 ref]", false},

    // K has to be a (U8 | U16), and its constraint doesn't allow a U8.
    {"f[A: Any val, K: (A & (U16 | U32)), B: (Box[(U8 | U16)] & Box[K])]() =>\n"
      "    Two[(U8 | U32), A]", false},

    // No type argument fits.
    {"f[A: Any val, B: (Box[A] & Box[U8] & Box[U16])]() => Need[A]", false}
  };

  const std::string start =
    "class C\n"
    "class D\n"
    "trait T1\n"
    "trait T2\n"
    "class val Box[X]\n"
    "class val Pair[X, Y]\n"
    "class val Need[N: U8]\n"
    "class val Two[X, Y: X]\n"
    "class val Hold[X]\n"
    "class val NeedC[X: C #any]\n"
    "class val Star[X: Any #any*]\n"
    "primitive P\n"
    "  fun need[N: U8]() => None\n"
    "  fun take[N: U8](n: N) => None\n"
    "  fun ";

  for(const auto& c : cases)
  {
    std::string src = start + c.method + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.fits)
    {
      TEST_COMPILE(src.c_str());
    } else {
      // NeedC needs a concrete type argument, and a union is in its constraint.
      TEST_ERRORS_1(src.c_str(), (strstr(c.method, "NeedC") != NULL) ?
        "a constructable constraint can only be fulfilled by a concrete type "
        "argument" : "type argument is outside its constraint");
    }
  }
}

// Lookup finds the method that accepts the type argument, in each order of the
// members.
TEST_F(TypeParamsTest, MethodThatTakesAnEqualTypeParameter)
{
  struct { const char* receiver; const char* result; bool fits; } cases[] =
  {
    {"(T1 & T3)", "Any val", true},
    {"(T3 & T1)", "Any val", true},

    // The foo of T3 takes a C.
    {"(T1 & T3)", "C", false},
    {"(T3 & T1)", "C", false},
    {"(K | T1)", "Any val", true},
    {"(K | T1)", "C", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class val Box[X]\n"
      "class val C\n"
      "interface val T1\n"
      "  fun foo[N: U8](n: N): Any val\n"
      "interface val T3\n"
      "  fun foo[N: C](n: N): C\n"
      "class val K\n"
      "  fun foo[N: (U8 | C)](n: N): N => n\n"
      "primitive P\n"
      "  fun f[A: Any val, B: (Box[A] & Box[U8])](k: ") + c.receiver +
      ", a: A): " + c.result + " =>\n"
      "    k.foo[A](a)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.fits)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

// The type parameters of a type also decide together.
TEST_F(TypeParamsTest, TypeArgumentInATypeFitsInEachCaseOfTheConstraints)
{
  for(bool fits : {true, false})
  {
    std::string params = std::string("[A: Any val, B: (Box[A] & Box[") +
      (fits ? "U8" : "U16") + "])]";

    for(const char* decl : {"class K@\n  let n: (Need[A] | None) = None\n",
      "class K@ is Tr[A]\n", "actor K@\n  be f(n: Need[A]) => None\n",
      "type K@ is (Need[A] | B)\n"})
    {
      std::string src = decl;
      src.replace(src.find('@'), 1, params);
      src = "class val Box[X]\n"
        "class val Need[N: U8]\n"
        "trait Tr[N: U8]\n" + src;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(fits)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
      }
    }
  }
}

TEST_F(TypeParamsTest, TypeArgumentThatIsTheOnlyTypeInAConstraint)
{
  // The second type is the only one that X can be.
  const char* valid[][2] = {
    {"X: (C val & V), V: Any val", "C val"},
    {"X: (V & C val), V: Any val", "C val"},
    {"X: (C ref & V), V: Any ref", "C ref"},
    {"X: (C val & V & W), V: Any val, W: T val", "C val"},
    {"X: (AliasC & V), V: Any val", "C val"},
    {"X: (C val & V), V: Any val", "AliasC"},
    {"X: (G[V] val & V), V: Any val", "G[V] val"},
    {"X: (C #any & V), V: T ref", "C ref"},
    {"X: Y, Y: (C val & V), V: Any val", "C val"},
    {"X: (C val | Y), Y: C val", "C val"},
    {"X: ((C val | Y) & V), Y: C val, V: Any val", "C val"},
    {"X: ((C val & V) | (C val & W)), V: Any val, W: Any val", "C val"},
    {"X: (C val | C val)", "C val"},
    {"X: (Any tag & W!), W: C iso", "C tag"},
    {"X: (C tag | W!), W: C iso", "C tag"},
    {"X: (Any val & W!), W: C val", "C val"},
    // W! is the same type for each capability that W can have.
    {"X: (C tag | W!), W: (C iso | C tag)", "C tag"},
    {"X: (C box | W!), W: (C trn | C box)", "C box"}};

  // The last text is in the details of the error.
  const char* invalid[][3] = {
    {"X: (C val & V), V: Any val", "D val",
      "D val is not in constraint X val: it isn't in constraint C val"},
    {"X: (C box & V), V: Any box", "C ref",
      "C ref is not in constraint X box: it isn't in constraint C box"},
    {"X: (C val & V), V: Any val", "C box",
      "argument: C box"},
    {"X: (C val & V), V: Any val", "V",
      "argument: V"},
    {"X: (C #read & V), V: Any #read", "C val",
      "argument: C val"},
    {"X: (C #any & V), V: T ref", "C val",
      "argument: C val"},
    {"X: (T val & V), V: Any val", "C val",
      "argument: C val"},
    {"X: (C val & T2 val)", "C val", "C val does not implement trait T2 val"},
    {"X: (C val | D val)", "C val",
      "C val is not in constraint X val: it isn't in constraint D val, an "
      "element of (C val | D val)"},
    {"X: ((C val | D val) & V), V: Any val", "C val",
      "argument: C val"},
    {"X: ((C val & V) | (D val & W)), V: Any val, W: Any val", "C val",
      "C val is not in constraint X val: it isn't in constraint D val, a "
      "member of (D val & W val), an element of ((C val & V val) | (D val & "
      "W val))"},
    {"X: (C val | Y), Y: D val", "C val",
      "argument: C val"},
    {"X: (C val | Y), Y: Any val", "C val",
      "argument: C val"},
    {"X: (C val | T val)", "C val",
      "argument: C val"},
    {"X: (C #read | Y), Y: C #read", "C val",
      "argument: C val"},
    // W! can be a C tag, and so X can be one too.
    {"X: (Any tag & W!), W: C #any", "C val",
      "argument: C val"},
    {"X: (Any tag & W!), W: C #send", "C val",
      "argument: C val"},
    {"X: (C tag & W!), W: C #any", "C val",
      "argument: C val"},
    {"X: (C val | W!), W: C #send", "C val",
      "C val is not in constraint X #share: it isn't in constraint W #send !, "
      "an element of (C val | W #send !)"},
    {"X: (W! | V), W: C #send, V: C val", "C val",
      "argument: C val"},
    {"X: (AliasOf[W!] & Any tag), W: C #any", "C val",
      "argument: C val"},
    // W! can be a C box.
    {"X: (Any box & W!), W: C #any", "C ref",
      "argument: C ref"},
    {"X: (Any box & W!), W: C #any", "C val",
      "argument: C val"}};

  const std::string types =
    "trait T\n"
    "trait T2\n"
    "class C is T\n"
    "class D is T\n"
    "class G[Z: Any #any]\n"
    "type AliasC is C val\n"
    "type AliasOf[Z: Any #any] is Z\n"
    "class Two[A: Any #any, B: A]\n"
    "primitive P\n";

  auto program = [&](const char* const* p)
  {
    return types + "  fun f[" + p[0] + "]() =>\n"
      "    let q: (Two[X, " + p[1] + "] | None) = None\n";
  };

  for(const auto& v : valid)
  {
    std::string src = program(v);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  for(const auto& v : invalid)
  {
    std::string src = program(v);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "type argument is outside its constraint", v[2]));
  }

  // In the branch, the constraint of X is String val & V.
  std::string src = types +
    "  fun f[X: String val, V: Any val]() =>\n"
    "    iftype X <: V then\n"
    "      let q: (Two[X, String val] | None) = None\n"
    "    end\n";
  TearDown();
  SetUp();
  TEST_COMPILE(src.c_str());
}

TEST_F(TypeParamsTest, TypeArgumentForAConstraintWithSharedTypeParameters)
{
  // Each type parameter is in the constraints of the next two, so there are
  // 2^30 paths to the first two. This must not check each path.
  for(const char* alias : {"", "!"})
  {
    std::string src =
      "class C\n"
      "class Two[A: Any #any, B: A]\n"
      "primitive P\n"
      "  fun f[X0: C #read, Y0: C #read";

    for(int i = 1; i <= 30; i++)
    {
      std::string last = std::to_string(i - 1);
      std::string x = "X" + last + alias;
      std::string y = "Y" + last + alias;
      src += ", X" + std::to_string(i) + ": (" + x + " | " + y + ")";
      src += ", Y" + std::to_string(i) + ": (" + y + " | " + x + ")";
    }

    src += "]() =>\n    let q: (Two[X30, C val] | None) = None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
  }
}

TEST_F(TypeParamsTest, GuardWithATypeParameterThatCanHaveAnotherCapability)
{
  // f returns a Text for a C val if X is a C tag.
  const char* params[] = {
    "X: (Any tag & W!), W: C #any",
    "X: (C val | W!), W: C #send",
    "X: (W! | V), W: C #send, V: C val"};

  for(const char* p : params)
  {
    std::string names = strstr(p, "V: ") ? "X, W, V" : "X, W";
    std::string src = std::string("class C\n"
      "class val Num\n"
      "class val Text\n"
      "class Q[") + p + "]\n"
      "  fun f[A: Any #any](): Num iftype A <: X => Num\n"
      "  fun f[A: Any #any](): (Num | Text) => Text\n"
      "primitive P\n"
      "  fun g[" + p + "](q: Q[" + names + "] box): Num =>\n"
      "    q.f[C val]()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(TypeParamsTest, TypeArgumentThatIsTheOnlyTypeInAConstraintIsTheSameType)
{
  // X can only be a C val, so G[X] and G[C val] are the same type.
  const std::string start =
    "class C\n"
    "class G[Z: Any #any]\n"
    "primitive P\n"
    "  fun f[X: (C val & V), V: Any val](a: G[C val], b: G[X])";

  const char* valid[] = {
    ": G[X] => a",
    ": G[C val] => b",
    ": U8 => match a | let x: G[X] => 1 end"};

  for(const char* v : valid)
  {
    std::string src = start + v + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  const char* invalid[][2] = {
    {": U8 => match a | let x: G[X] => 1 else 2 end",
      "match is exhaustive, the else clause is unreachable"},
    {": G[X] ? => a as G[X]", "Cannot cast to same type"}};

  for(const auto& v : invalid)
  {
    std::string src = start + v[0] + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), v[1]);
  }
}

TEST_F(TypeParamsTest, ValueThatDoesntFitAnIntersectionConstraint)
{
  const char* body = "function body isn't the result type";

  const char* tests[][2] = {
    {"fun f[A: T ref, B: (A & C ref)](s: D ref): B => s", body},
    {"fun f[A: T ref, B: (A & C ref)](s: C box): B => s", body},
    // B can be a C with any capability that A can have.
    {"fun f[A: T #any, B: (A & C #any)](s: C ref): B => s", body},
    // A trait has subtypes that the constraint doesn't name.
    {"fun f[A: T ref, B: (A & T ref)](s: C ref): B => s", body},
    // Nothing fits B, so nothing can call f.
    {"fun f[A: T ref, B: (A & C ref & D ref)](s: C ref): B => s", NULL},
    {"fun f[A: T ref, B: (A & C ref & JustD)](s: C ref): B => s", NULL},
    {"fun f[A: T ref, B: (A & E ref & T ref)](s: E ref): B => s", NULL},
    // A can be a type other than `E ref`.
    {"fun f[A: Any ref, B: (A & G[A] ref)](s: G[E ref] ref): B => s", body},
    // B is always a C ref, so the match and the cast always succeed.
    {"fun f[A: T ref, B: (A & C ref)](c: C ref) =>\n"
      "    match c | let y: B => None else None end",
      "match is exhaustive, the else clause is unreachable"},
    {"fun f[A: T ref, B: (A & C ref)](c: C ref) ? =>\n"
      "    c as B", "Cannot cast to same type"}
  };

  for(const auto& test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test[0] +
      "\n";
    SCOPED_TRACE(src);

    if(test[1] == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), test[1]);
    }
  }
}

TEST_F(TypeParamsTest, UnionConstraintErrorNamesTheElement)
{
  const char* tests[][2] = {
    {"fun f[A: (C ref | C val)](s: C box): A => s",
      "C box^ is not a subtype of A #read: it isn't a subtype of C ref, an "
      "element of (C ref | C val)"},
    // D ref is in one element of the union.
    {"fun f[A: ((D ref & T ref) | C ref)](s: C ref): A => s",
      "C ref^ is not a subtype of A ref: it isn't a subtype of D ref, a member "
      "of (D ref & T ref), an element of ((D ref & T ref) | C ref)"},
    // The C val fits the intersection in the union, so D ref is the reason.
    {"fun f[A: (((C ref | C val) & C val) | D ref)](s: C val): A => s",
      "it isn't a subtype of D ref, an element of"},
    {"fun f[A: ((E ref | T ref) & D ref)](s: E ref): A => s",
      "E ref^ is not a subtype of A ref: it isn't a subtype of D ref"},
    // The element is in the constraint of a type parameter in the union.
    {"fun f[A: (C ref | D ref), B: (A | C box)](s: C ref): B => s",
      "it isn't a subtype of D ref"},
    // Neither member of the intersection fits. The one with the union says
    // more.
    {"fun f[A: C #any](s: C box): None =>\n"
      "    iftype A <: (C trn | C ref) then let a: A = s end",
      "it isn't a subtype of C trn^, an element of (C trn^ | C ref)"}
  };

  for(auto test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test[0] +
      "\n";
    SCOPED_TRACE(src);
    DO(test_error(src.c_str(), "expr"));
    ASSERT_TRUE(first_error_has_frame(test[1]));
  }
}

TEST_F(TypeParamsTest, UnionConstraintErrorWithOneElementLeft)
{
  // In this branch, the only element left of the union is C iso.
  std::string src = std::string(union_constraint_types) +
    "  fun f[A: (C iso | C tag)](s: {ref(): C tag} ref): None =>\n"
    "    iftype A <: C iso then let a: A = s() end\n";

  DO(test_error(src.c_str(), "expr"));
  ASSERT_TRUE(first_error_has_frame("it isn't a subtype of C iso^"));
  ASSERT_FALSE(first_error_has_frame("an element of"));
}

TEST_F(TypeParamsTest, MethodCallOnAFieldWithAUnionConstraint)
{
  // In a fun box method, a is this->A. A is never a tag.
  std::string prefix = std::string(union_constraint_types) +
    "class V[A: (C trn | D box)]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n";
  std::string in_box = prefix + "  fun box m() => a.b()\n";
  TEST_COMPILE(in_box.c_str());

  TearDown();
  SetUp();
  std::string in_ref = prefix + "  fun ref m() => a.b()\n";
  TEST_COMPILE(in_ref.c_str());
}

TEST_F(TypeParamsTest, UnionConstraintPermitsOnlyItsCapabilities)
{
  // The smallest capability set with trn and box is #any, which has iso and tag
  // too. For (C trn | D box), the type argument can't be either.
  const char* tests[][2] = {
    {"fun f[A: (C trn | C box)](x: A) => x.b()", NULL},
    {"fun f[A: C #read](x: A) => None\n"
      "  fun g[X: (C ref | C val)](x: (X | C ref)) => f(x)", NULL},
    {"fun f[A: (C val | C box)](s: box->A) =>\n"
      "    let y: (A! | E ref) = s", NULL},
    {"fun f[A: (C trn | D box)](x: A) => x.b()", NULL},
    {"fun f[A: (C trn | D val)](x: A) => x.b()", NULL},
    {"fun f[A: (C trn | D ref)](x: A) => (consume x).r()", NULL},
    {"fun f[A: (C trn | D box), B: A](x: B) => x.b()", NULL},
    {"fun f[A: ((C trn | D box) & T #any)](x: A) => x.b()", NULL},
    {"fun f[A: OrDBox[C trn]](x: A) => x.b()", NULL},
    {"fun f[A: ((C trn | D box | C tag) & T #any)](x: A) => x.b()",
      "receiver type is not a subtype of target type"},
    // A can be a C tag.
    {"fun f[X: C tag, A: (X | C trn | C box)](x: A) => x.b()",
      "receiver type is not a subtype of target type"},
    // C trn! is a C box.
    {"fun f[A: (C trn! | C trn)](x: A) => (consume x).r()",
      "receiver type is not a subtype of target type"},
    // The iso is recovered for the call.
    {"fun f[A: (C iso | C box)](x: A) => x.b()", NULL},
    {"fun f[A: (C iso | C tag)](x: A) => x.b()",
      "receiver type is not a subtype of target type"},
    {"fun f[A: (C trn | C box)](x: A) => x.r()",
      "receiver type is not a subtype of target type"}
  };

  for(auto test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test[0] +
      "\n";
    SCOPED_TRACE(src);

    if(test[1] == NULL)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), test[1]);
  }
}

TEST_F(TypeParamsTest, UnionConstraintReceiverErrorNamesAPermittedCapability)
{
  // The type argument can't be iso, which #any has too.
  std::string src = std::string(union_constraint_types) +
    "  fun f[A: (C trn | C tag)](x: A) => x.b()\n";

  DO(test_error(src.c_str(), "expr"));
  ASSERT_TRUE(first_error_has_frame("this method needs a box receiver, but "
    "the receiver can be C tag"));

  // A trn can be recovered as a ref, and a val can't.
  TearDown();
  SetUp();
  src = std::string(union_constraint_types) +
    "  fun f[A: (C trn | C val)](x: A) => x.r()\n";

  DO(test_error(src.c_str(), "expr"));
  ASSERT_TRUE(first_error_has_frame("this method needs a ref receiver, but "
    "the receiver can be C val"));

  // An alias for the type parameter.
  TearDown();
  SetUp();
  src = std::string(union_constraint_types) +
    "  fun f[A: (C trn | C val)](x: Or[A]) => x.r()\n";
  src.replace(src.find("type Or["), 0, "type Id[X: Any #any] is X\n");
  src.replace(src.find("x: Or[A]"), 8, "x: Id[A]");

  DO(test_error(src.c_str(), "expr"));
  ASSERT_TRUE(first_error_has_frame("this method needs a ref receiver, but "
    "the receiver can be C val"));
}

TEST_F(TypeParamsTest, UnionConstraintWithAnEphemeralTypeArgument)
{
  // When A is C iso^, A! is a C iso and box->A is a C tag.
  const char* assign = "right side must be a subtype of left side";
  const char* tests[][2] = {
    {"fun f[A: (C #send* | C box), B: A!](s: box->B) =>\n"
      "    let y: (B | E ref) = s", assign},
    {"fun f[A: (C #any* | C val), B: A!](s: box->B) =>\n"
      "    let y: (B | E ref) = s", assign},
    {"fun f[A: (C #send* | C box)](s: box->A) =>\n"
      "    let y: (A! | E ref) = s", assign},
    // B! is a C box when A is C trn^ and B is C trn, but trn->A! is a C trn.
    {"fun f[A: (C #any* | C box), B: A!](s: {(): B!}): trn->A! => s()",
      "function body isn't the result type"}
  };

  for(auto test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test[0] +
      "\n";
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), test[1]);
  }
}

TEST_F(TypeParamsTest, UnionConstraintDoesntWidenAMatch)
{
  // iso->C ref can't be captured as C ref, so iso->A can't be captured as A.
  const char* tests[][2] = {
    {"fun f[A: (C ref | C val)](s: iso->A) =>\n"
      "    match s | let y: A => None end",
      "this capture violates capabilities"},
    {"fun f[A: (C ref | C val)](s: iso->A) ? =>\n"
      "    s as A",
      "this capture violates capabilities"}
  };

  for(auto test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test[0] +
      "\n";
    SCOPED_TRACE(src);
    DO(test_error(src.c_str(), "expr"));
    ASSERT_NE((void*)NULL, strstr(errors_get_first(opt.check.errors)->msg,
      test[1])) << errors_get_first(opt.check.errors)->msg;
  }
}

TEST_F(TypeParamsTest, MatchOnAValueThatAlwaysFitsAUnionConstraint)
{
  const char* tests[][2] = {
    {"fun f[A: (C ref | C box)](c: C ref) =>\n"
      "    match c | let y: A => None end", NULL},
    {"fun f[A: (C ref | C box)](c: C ref) =>\n"
      "    match c | let y: A => None else None end",
      "match is exhaustive, the else clause is unreachable"},
    {"fun f[A: (C ref | C box)](c: C ref) =>\n"
      "    match c | let y: A => None | let z: C ref => None end",
      "match contains unreachable cases"},
    {"fun f[A: (C ref | C box)](c: C ref) ? =>\n"
      "    c as A", "Cannot cast to subtype"},
    {"fun f[A: C ref, B: (A | C box)](c: C ref) =>\n"
      "    match c | let y: B => None | let z: C ref => None end",
      "match contains unreachable cases"},
    {"fun f[A: C ref, B: (A | C box)](c: C ref) =>\n"
      "    match c | let y: B => None else None end",
      "match is exhaustive, the else clause is unreachable"},
    {"fun f[A: C ref, B: (A | C box)](c: C ref) ? =>\n"
      "    c as B", "Cannot cast to subtype"},
    {"fun f[A: (C ref | D ref)](c: C ref) =>\n"
      "    match c | let y: A => None else None end", NULL}
  };

  for(auto test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test[0] +
      "\n";
    SCOPED_TRACE(src);

    if(test[1] == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      DO(test_error(src.c_str(), "expr"));
      ASSERT_NE((void*)NULL, strstr(errors_get_first(opt.check.errors)->msg,
        test[1])) << errors_get_first(opt.check.errors)->msg;
    }
  }
}

TEST_F(TypeParamsTest, InferredTypeWithAValueThatFitsAUnionConstraint)
{
  // The C fits A, so the array's element type and the type of x are A!, not a
  // union with C.
  const char* tests[] = {
    "fun f[A: (C trn | C box)](a: A) =>\n"
    "    let y = [a; C]\n"
    "    let z: Array[A!] = y",
    "fun f[A: (C ref | C box)](a: A) =>\n"
    "    let y = [a; C]\n"
    "    let z: Array[A!] = y",
    "fun f[A: (C trn | C box)](b: Bool, a: A) =>\n"
    "    var x = if b then C else a end\n"
    "    x = C"
  };

  for(const char* test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(union_constraint_types) + "  " + test + "\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(TypeParamsTest, UnionConstraintOfTypeParametersBoundedTime)
{
  // Each level has two paths to the one below it. Following each path in the
  // lower bounds multiplies the time by two to four for every level.
  std::string params = "A0: C ref, B0: C ref";

  for(int i = 1; i <= 25; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    std::string constraint = ": ((A" + p + " & C ref) | (B" + p + " & C ref))";
    params += ", A" + n + constraint + ", B" + n + constraint;
  }

  std::string src = std::string(union_constraint_types) + "  fun f[" + params +
    "](): None => None\n";
  TEST_COMPILE(src.c_str());
}

TEST_F(TypeParamsTest, ValueForAUnionConstraintOfTypeParametersBoundedTime)
{
  // There are 2^25 paths to the two type parameters at the bottom, and in the
  // second method, only one of those takes the value.
  for(const char* bottom : {"C ref", "D ref"})
  {
    TearDown();
    SetUp();

    std::string params = std::string("A0: C ref, B0: ") + bottom;

    for(int i = 1; i <= 25; i++)
    {
      std::string n = std::to_string(i);
      std::string p = std::to_string(i - 1);
      params += ", A" + n + ": (A" + p + " | B" + p + "), B" + n + ": (B" + p +
        " | A" + p + ")";
    }

    std::string src = std::string(union_constraint_types) + "  fun f[" +
      params + "](s: C ref): A25 => s\n";
    SCOPED_TRACE(bottom);

    if(!strcmp(bottom, "C ref"))
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(TypeParamsTest, TypeParametersBesideAUnionConstraintBoundedTime)
{
  // The value doesn't fit. Trying each type parameter beside the union for it
  // doubles the time for every level.
  std::string params = "A0: C trn, B0: C trn";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    std::string constraint = ": (A" + p + " & B" + p + " & (C trn | C box))";
    params += ", A" + n + constraint + ", B" + n + constraint;
  }

  std::string src = std::string(union_constraint_types) + "  fun f[" + params +
    "](s: C ref): A40 => s\n";
  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(TypeParamsTest, AliasFanOutInAUnionConstraintBoundedTime)
{
  // There are 2^30 paths through the aliases to the unions at the bottom.
  std::string types;

  for(const char* t : {"M", "N"})
    types += std::string("type ") + t + "0[X] is (C trn | D box)\n";

  for(int i = 1; i <= 30; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    types += "type M" + n + "[X] is (M" + p + "[X] | N" + p + "[X])\n";
    types += "type N" + n + "[X] is (N" + p + "[X] | M" + p + "[X])\n";
  }

  std::string src = types + union_constraint_types +
    "  fun ok[A: M30[None]](x: A) => x.b()\n"
    "  fun bad[A: M30[None]](s: C ref): A => s\n";
  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodInUnion)
{
  // Every member leads to a check of the whole union again.
  const char* src =
    "interface val T[P0: Any val, P1: Any val, P2: Any val]\n"
    "  fun m[Z0: P0, Z1: P1, Z2: P2](): (T[Z0, Z1, Z2] val |\n"
    "    T[Z0, P1, P2] val | T[P0, Z1, P2] val | T[P0, P1, Z2] val | String)\n"
    "interface val G[P0: Any val, P1: Any val, P2: Any val]\n"
    "  fun m[Z0: P0, Z1: P1, Z2: P2](): (G[Z0, Z1, Z2] val |\n"
    "    G[Z0, P1, P2] val | G[P0, Z1, P2] val | G[P0, P1, Z2] val | String)\n"
    "primitive P\n"
    "  fun f(g: G[U8, U8, U8] val): T[U8, U8, U8] val => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveMethodWithDoublingTypeArgument)
{
  // The type argument doubles at each step, so a check that goes past the
  // recursion limit for it doesn't end in a reasonable time.
  const char* src =
    "interface val T[A: Any val]\n"
    "  fun m(): T[(A, A)]\n"
    "interface val G[A: Any val]\n"
    "  fun m(): G[(A, A)]\n"
    "primitive F\n"
    "  fun go(g: G[U8]): T[U8] => g\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveGuardThatNeedsManyTypes)
{
  // It takes 6 steps to find that Q is a subtype of I. The second method is the
  // one that runs, so the result isn't a String.
  const char* src =
    "interface val I[A: Any val, B: Any val]\n"
    "  fun f(): I[B, A]\n"
    "class val Q[A: Any val, B: Any val, C: Any val]\n"
    "  new val create() => None\n"
    "  fun f(): Q[B, C, A] => Q[B, C, A]\n"
    "primitive H[X: Any val]\n"
    "  fun get(): (U64 | Bool) => true\n"
    "  fun get(): U64 iftype X <: I[U8, U16] => 7\n"
    "  fun get(): Bool iftype X <: Any val => false\n"
    "primitive P\n"
    "  fun f(): Bool =>\n"
    "    H[Q[U8, U16, U32]].get()\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, MatchThatNeedsManyTypesChecksTheCapability)
{
  // It takes 6 steps to find that a Three is a Two. If the type checker says
  // that it isn't one, and reach says that it is, the match changes a val.
  const char* src =
    "interface Two[A: Any val, B: Any val]\n"
    "  fun f(): Two[B, A] box\n"
    "  fun ref set()\n"
    "class Three[A: Any val, B: Any val, C: Any val]\n"
    "  var n: U64 = 1\n"
    "  fun f(): Three[B, C, A] box => Three[B, C, A]\n"
    "  fun ref set() => n = 7\n"
    "primitive P\n"
    "  fun f(x: (Three[U8, U16, U32] val | Two[U8, U16] ref)) =>\n"
    "    match x\n"
    "    | let t: Two[U8, U16] ref => t.set()\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, GenericMatchThatNeedsManyTypesChecksTheCapability)
{
  // The type parameters are in scope, so the check takes 6 steps, as it does with
  // real types.
  const char* src =
    "interface Two[A: Any val, B: Any val]\n"
    "  fun f(): Two[B, A] box\n"
    "  fun ref set()\n"
    "class Three[A: Any val, B: Any val, C: Any val]\n"
    "  var n: U64 = 1\n"
    "  fun f(): Three[B, C, A] box => Three[B, C, A]\n"
    "  fun ref set() => n = 7\n"
    "primitive P[A: Any val, B: Any val, C: Any val]\n"
    "  fun f(x: (Three[A, B, C] tag | Two[A, B] ref)) =>\n"
    "    match x\n"
    "    | let t: Two[A, B] ref => t.set()\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, MatchOfTypeArgumentsThatNeedManyTypesChecksTheCapability)
{
  // The type arguments of the two Cells are equivalent.
  const char* src =
    "interface val I[A: Any val, B: Any val]\n"
    "  fun f(): I[B, A]\n"
    "interface val J[P: Any val, Q: Any val, R: Any val]\n"
    "  fun f(): J[Q, R, P]\n"
    "class Cell[X]\n"
    "  var n: U64 = 1\n"
    "  fun ref set() => n = 7\n"
    "class D\n"
    "  fun ref set() => None\n"
    "primitive M\n"
    "  fun change(x: (Cell[I[U8, U16]] box | D ref)) =>\n"
    "    match x\n"
    "    | let c: (Cell[J[U8, U16, U32]] ref | D ref) => c.set()\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, MatchOfATupleThatNeedsManyTypesChecksTheCapability)
{
  // The first element fits both members, so the pattern can take the second one
  // from either.
  const char* src =
    "interface val I[A: Any val, B: Any val]\n"
    "  fun f(): I[B, A]\n"
    "class val K[A: Any val, B: Any val, C: Any val]\n"
    "  new val create() => None\n"
    "  fun f(): K[B, C, A] => K[B, C, A]\n"
    "class val Other\n"
    "  new val create() => None\n"
    "  fun f(): Other => Other\n"
    "class Obj\n"
    "primitive P\n"
    "  fun f(x: ((K[U8, U16, U32], Obj iso) | (Other, Obj val))) =>\n"
    "    match x\n"
    "    | (let i: I[U8, U16], let c: Obj val) => None\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, GenericMatchThatNeedsTooManyTypesChecksTheCapability)
{
  // The types grow at each step, so the check stops at its limit. A Many can
  // still be a Two.
  const char* src =
    "interface Two[A: Any val]\n"
    "  fun f(): Two[Array[A] val] box\n"
    "  fun ref set()\n"
    "class Many[A: Any val]\n"
    "  fun f(): Many[Array[A] val] box => Many[Array[A] val]\n"
    "  fun ref set() => None\n"
    "primitive P[A: Any val]\n"
    "  fun f(x: (Many[A] tag | Two[A] ref)) =>\n"
    "    match x\n"
    "    | let t: Two[A] ref => t.set()\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, GenericMatchOfAnInterfaceThatNeedsTooManyTypesChecksTheCapability)
{
  // See GenericMatchThatNeedsTooManyTypesChecksTheCapability.
  const char* src =
    "interface Two[A: Any val]\n"
    "  fun f(): Two[Array[A] val] box\n"
    "  fun ref set()\n"
    "class Many[A: Any val]\n"
    "  fun f(): Many[Array[A] val] box => Many[Array[A] val]\n"
    "  fun ref set() => None\n"
    "primitive P[A: Any val]\n"
    "  fun f(x: (Two[A] tag | Many[A] ref)) =>\n"
    "    match x\n"
    "    | let t: Many[A] ref => t.set()\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, GenericMatchThatNeedsTooManyTypesCanMatch)
{
  // See GenericMatchThatNeedsTooManyTypesChecksTheCapability.
  const char* src =
    "interface Two[A: Any val]\n"
    "  fun f(): Two[Array[A] val] box\n"
    "  fun ref set()\n"
    "class Many[A: Any val]\n"
    "  fun f(): Many[Array[A] val] box => Many[Array[A] val]\n"
    "  fun ref set() => None\n"
    "class Other\n"
    "primitive P[A: Any val]\n"
    "  fun f(x: (Many[A] ref | Other)) =>\n"
    "    match x\n"
    "    | let t: Two[A] ref => t.set()\n"
    "    end\n"
    "primitive Q[A: Any val]\n"
    "  fun f(x: (Two[A] ref | Other)) =>\n"
    "    match x\n"
    "    | let t: Many[A] ref => t.set()\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, MatchThatNeedsTooManyTypesChecksTheCapability)
{
  // The types grow at each step, so the check stops at its limit. The two cells
  // can still be one type.
  const char* src =
    "interface val X1[A: Any val]\n"
    "  fun f(): X1[Array[A] val]\n"
    "interface val X2[A: Any val]\n"
    "  fun f(): X2[Array[A] val]\n"
    "trait Tr[T]\n"
    "  fun ref set()\n"
    "class Cell[T] is Tr[T]\n"
    "  fun ref set() => None\n"
    "class D\n"
    "  fun ref set() => None\n"
    "primitive P\n"
    "  fun f(x: (Cell[X1[U8]] box | D ref)) =>\n"
    "    match x\n"
    "    | let c: (Cell[X2[U8]] ref | D ref) => c.set()\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, AsThatNeedsTooManyTypesChecksTheCapability)
{
  // See MatchThatNeedsTooManyTypesChecksTheCapability.
  const char* src =
    "interface val X1[A: Any val]\n"
    "  fun f(): X1[Array[A] val]\n"
    "interface val X2[A: Any val]\n"
    "  fun f(): X2[Array[A] val]\n"
    "trait Tr[T]\n"
    "  fun ref set()\n"
    "class Cell[T] is Tr[T]\n"
    "  fun ref set() => None\n"
    "class D\n"
    "  fun ref set() => None\n"
    "primitive P\n"
    "  fun f(x: (Cell[X1[U8]] box | D ref)) ? =>\n"
    "    (x as (Cell[X2[U8]] ref | D ref)).set()\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities");
}

TEST_F(TypeParamsTest, MatchOfATraitThatNeedsTooManyTypesChecksTheCapability)
{
  // See MatchThatNeedsTooManyTypesChecksTheCapability.
  const char* src =
    "interface val X1[A: Any val]\n"
    "  fun f(): X1[Array[A] val]\n"
    "interface val X2[A: Any val]\n"
    "  fun f(): X2[Array[A] val]\n"
    "trait Tr[T]\n"
    "  fun ref set()\n"
    "class Cell[T] is Tr[T]\n"
    "  fun ref set() => None\n"
    "class D\n"
    "  fun ref set() => None\n"
    "primitive P\n"
    "  fun f(x: (Cell[X1[U8]] box | D ref)) =>\n"
    "    match x\n"
    "    | let c: (Tr[X2[U8]] ref | D ref) => c.set()\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, MatchOfTwoTypeArgumentsThatNeedTooManyTypesChecksTheCapability)
{
  // The check of the first type argument fails, so the whole check fails before
  // it gets to the second. X can be a U8.
  const char* src =
    "class val A\n"
    "class val Box[T]\n"
    "type Three is (A | Box[(A | Box[(A | Box[Three])])])\n"
    "type Four is (A | Box[(A | Box[(A | Box[(A | Box[Four])])])])\n"
    "class Cell[T, U]\n"
    "  fun ref set() => None\n"
    "class D\n"
    "  fun ref set() => None\n"
    "primitive P[X: Any val]\n"
    "  fun f(x: (Cell[X, Four] box | D ref)) =>\n"
    "    match x\n"
    "    | let c: (Cell[U8, Three] ref | D ref) => c.set()\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(TypeParamsTest, GuardThatFallsThroughWithATypeThatNeedsManyTypes)
{
  // The first case can keep the operand as a ref and fall through. Then the
  // second one can't have it as an iso.
  const char* src =
    "interface Two[A: Any val, B: Any val]\n"
    "  fun f(): Two[B, A] box\n"
    "  fun ref set()\n"
    "class Three[A: Any val, B: Any val, C: Any val]\n"
    "  var n: U64 = 1\n"
    "  fun f(): Three[B, C, A] box => Three[B, C, A]\n"
    "  fun ref set() => n = 7\n"
    "class Keeper\n"
    "  var kept: (Two[U8, U16] ref | None) = None\n"
    "  fun ref keep(t: Two[U8, U16] ref): Bool => kept = t; false\n"
    "  fun ref run(x: (Three[U8, U16, U32] iso | Two[U8, U16] iso)) =>\n"
    "    match consume x\n"
    "    | let t: Two[U8, U16] ref if keep(t) => None\n"
    "    | let y: Three[U8, U16, U32] iso => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "this case can bind the match operand as "
    "Three[U8 val, U16 val, U32 val] iso, but an earlier case can expose it as "
    "Two[U8 val, U16 val] ref and fall through");
}

TEST_F(TypeParamsTest, MatchOfAWholeTupleThatNeedsManyTypes)
{
  // Whether the tuple can match and whether it's a subtype both take 6 steps.
  const char* src =
    "interface val Two[A: Any val, B: Any val]\n"
    "  fun f(): Two[B, A]\n"
    "class val Three[A: Any val, B: Any val, C: Any val]\n"
    "  new val create() => None\n"
    "  fun f(): Three[B, C, A] => Three[B, C, A]\n"
    "interface Iface\n"
    "  fun name(): String\n"
    "primitive P\n"
    "  fun f(x: ((Three[U8, U16, U32], Iface val) | String | None)) =>\n"
    "    match x\n"
    "    | let t: ((Two[U8, U16], Iface val) | String) => None\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ConversionToOwnInterfaceReorderedInBody)
{
  // G.m gives a Z, which is an R and not a Q. The Q in scope is S's own.
  const char* src =
    "interface S[Q: Any val, R: Any val]\n"
    "  fun box m[Z: Q](z: Z): R\n"
    "  fun box up(g: G[R, Q] box): S[R, Q] box => g\n"
    "class G[A: Any val, B: Any val]\n"
    "  fun box m[Z: A](z: Z): Z => z\n"
    "  fun box up(g: G[B, A] box): S[B, A] box => up(g)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, ConversionToOwnInterfaceReorderedInBodyThatFits)
{
  const char* src =
    "interface S[Q: Any val, R: Any val]\n"
    "  fun box m[Z: Q](z: Z): R\n"
    "  fun box up(g: G[R, Q] box): S[R, Q] box => g\n"
    "class G[A: Any val, B: Any val]\n"
    "  fun box m[Z: A](z: Z): B => m[Z](z)\n"
    "  fun box up(g: G[B, A] box): S[B, A] box => up(g)\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ConversionToOwnInterfaceReorderedInBodyWithCapSets)
{
  const char* src =
    "class C\n"
    "interface S[Q: C #read, R: C #read]\n"
    "  fun box m[Z: Q](z: Z): R\n"
    "  fun box cast(x: R): Q =>\n"
    "    let s: S[R, Q] box = G[R, Q]\n"
    "    s.m[R](consume x)\n"
    "class G[A: C #read, B: C #read]\n"
    "  new create() => None\n"
    "  fun box m[Z: A](z: Z): Z => consume z\n"
    "  fun box cast(x: B): A => cast(consume x)\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, ConversionToOwnInterfaceReorderedParameter)
{
  // S.m takes a Z, which is an R. G.m needs a Q.
  const char* src =
    "interface S[Q: Any val, R: Any val]\n"
    "  fun box m[Z: Q](z: Z): None\n"
    "  fun box up(g: G[R, Q] box) =>\n"
    "    let s: S[R, Q] box = g\n"
    "class G[A: Any val, B: Any val]\n"
    "  fun box m[Z: A](z: B): None => None\n"
    "  fun box up(g: G[B, A] box) => None\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, ConversionToOwnInterfaceReorderedWithGuard)
{
  const char* src =
    "interface val Named\n"
    "  fun box name(): None\n"
    "interface S[Q: Any val, R: Any val]\n"
    "  fun box m[Z: Q](z: Z): R\n"
    "  fun box m[Z: Q](z: Z): R iftype Z <: Named\n"
    "  fun box up(g: G[R, Q] box): S[R, Q] box => g\n"
    "class G[A: Any val, B: Any val]\n"
    "  fun box m[Z: A](z: Z): Z => z\n"
    "  fun box m[Z: A](z: Z): Z iftype Z <: Named => z\n"
    "  fun box up(g: G[B, A] box): S[B, A] box => up(g)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, IntersectionKeepsItsTypeParameterApart)
{
  // F[A].f gives an A, the type parameter of I.f in scope, for any argument.
  const char* src =
    "interface val I\n"
    "  fun box f[A: Any val](a: A): A =>\n"
    "    let c: (F[A] val & H val) = C[A](a)\n"
    "    let i: I val = c\n"
    "    a\n"
    "  fun box h(): None\n"
    "interface val F[X: Any val]\n"
    "  fun box f[A: Any val](a: A): X\n"
    "interface val H\n"
    "  fun box h(): None\n"
    "class val C[X: Any val]\n"
    "  let _x: X\n"
    "  new val create(x: X) => _x = x\n"
    "  fun box f[A: Any val](a: A): X => _x\n"
    "  fun box h(): None => None\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, BoundKeepsTheTupleOfAUnion)
{
  // `Z` can be the tuple, so a `Z` isn't always a C1.
  const char* src =
    "class val C1\n"
    "class val C2\n"
    "interface val P[Q: Any val]\n"
    "  fun pick[Z: Q](z: Z): C1\n"
    "class val G[Q: Any val]\n"
    "  fun pick[Z: Q](z: Z): Z => z\n"
    "primitive Foo\n"
    "  fun apply(g: G[(C1 | (C1, C2))]): P[(C1 | (C1, C2))] => g\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, BoundThatIsATuple)
{
  const char* src =
    "class val C1\n"
    "class val C2\n"
    "interface val P[Q: Any val]\n"
    "  fun pick[Z: Q](z: Z): Any val\n"
    "class val G[Q: Any val]\n"
    "  fun pick[Z: Q](z: Z): Z => z\n"
    "primitive Foo\n"
    "  fun apply(g: G[(C1, C2)]): P[(C1, C2)] => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, BoundThatIsAnotherTuple)
{
  const char* src =
    "class val C1\n"
    "class val C2\n"
    "interface val P[Q: Any val]\n"
    "  fun pick[Z: Q](z: Z): (C2, C1)\n"
    "class val G[Q: Any val]\n"
    "  fun pick[Z: Q](z: Z): Z => z\n"
    "primitive Foo\n"
    "  fun apply(g: G[(C1, C2)]): P[(C1, C2)] => g\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, UnionCallComparesFilledInMethods)
{
  // S[R, Q].m gives a Q and G[R, Q].m gives an R.
  const char* src =
    "interface S[Q: Any val, R: Any val]\n"
    "  fun box m[Z: Q](z: Z): R\n"
    "  fun box bad(u: (S[R, Q] box | G[R, Q] box), x: R): Q => u.m[R](x)\n"
    "class G[A: Any val, B: Any val]\n"
    "  fun box m[Z: A](z: Z): Z => z\n";

  TEST_ERRORS_1(src,
    "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveMethodDoesNotMixUpItsTypeParameters)
{
  // T[Q, Z] promises the Z of the call before. G[A, Z] gives the new Z.
  const char* src =
    "interface T[Q: Any val, R: Any val]\n"
    "  fun box m[Z: Q](z: Z): (R, T[Q, Z] box)\n"
    "interface G[A: Any val, B: Any val]\n"
    "  fun box m[Z: A](z: Z): (Z, G[A, Z] box)\n"
    "primitive P\n"
    "  fun f(g: G[Any val, Any val] box): T[Any val, Any val] box => g\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveMethodDoesNotMixUpAnOlderTypeParameter)
{
  const char* src =
    "interface T[Q: Any val, R: Any val, X: Any val]\n"
    "  fun box m[Z: X](z: Z): (Q, T[R, Z, X] box)\n"
    "interface G[A: Any val, B: Any val, X: Any val]\n"
    "  fun box m[Z: X](z: Z): (Z, G[B, Z, X] box)\n"
    "primitive P\n"
    "  fun f(g: G[Any val, Any val, Any val] box) =>\n"
    "    let t: T[Any val, Any val, Any val] box = g\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, SelfCallKeepsTheReceiverTypeParameter)
{
  // The receiver is a Z, so the result is Z->C, whatever the call passes for Z.
  const char* src =
    "class C\n"
    "class I\n"
    "  let c: C = C\n"
    "  fun box m[Z: I #read](z: Z, v: I val): this->C =>\n"
    "    let x: C val = z.m[I val](v, v)\n"
    "    c\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, RecursiveConversionFromAnIntersection)
{
  const char* src =
    "interface val T[Q: Any val]\n"
    "  fun m[Z: Q](z: Z): T[Z]\n"
    "  fun n(): U8\n"
    "interface val A[Q: Any val]\n"
    "  fun m[Z: Q](z: Z): (A[Z] & B)\n"
    "interface val B\n"
    "  fun n(): U8\n"

    "class C[Q: Any val]\n"
    "  fun conv(x: (A[Q] & B)): T[Q] => x";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveConversionFromAnIntersectionThatLosesAMethod)
{
  const char* src =
    "interface val T[Q: Any val]\n"
    "  fun m[Z: Q](z: Z): T[Z]\n"
    "  fun n(): U8\n"
    "interface val A[Q: Any val]\n"
    "  fun m[Z: Q](z: Z): (A[Z] & D)\n"
    "interface val B\n"
    "  fun n(): U8\n"
    "interface val D\n"
    "  fun other(): U8\n"

    "class C[Q: Any val]\n"
    "  fun conv(x: (A[Q] & B)): T[Q] => x";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, GenericLambdaResultFromABoundedInterfaceMethod)
{
  const char* src =
    "interface val Fn[Q: Any val]\n"
    "  fun apply[Z: Q](z: Z): Z\n"

    "class C\n"
    "  fun f() =>\n"
    "    let f': Fn[U8] = {[Z: U8](z) => z}";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, SelfCallComparesTheReceiverTypeParameter)
{
  // `r.g` returns an A->X, and that is what `r.f` takes.
  const char* src =
    "class X\n"
    "interface I\n"
    "  fun box g(): this->X\n"
    "  fun box f[A: I #read](r: A, a: this->X) => r.f[C](C, r.g())\n"
    "class C\n"
    "  let _x: X = X\n"
    "  fun box g(): this->X => _x\n"
    "  fun box f[A: I #read](r: A, a: this->X) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, CallKeepsTheReceiverTypeParameterOfItsInterface)
{
  // The method is K[C]'s, and the receiver is a T, so the result is T->X.
  const char* types =
    "class X\n"
    "class C is K[C]\n"
    "  let x: X = X\n"
    "  fun box get(): this->X => x\n"
    "  fun box put(a: this->X) => None\n"
    "interface K[T: K[C] #read]\n"
    "  new tag create()\n"
    "  fun box get(): this->X\n"
    "  fun box put(a: this->X)\n";

  TEST_COMPILE((std::string(types) +
    "  fun box result(r: T): T->X => r.get()\n"
    "  fun box argument(r: T) => r.put(r.get())\n").c_str());

  TearDown();
  SetUp();
  TEST_ERRORS_1((std::string(types) +
    "  fun box result(r: T): X => r.get()\n").c_str(),
    "function body isn't the result type");
}

TEST_F(TypeParamsTest, BoundedMethodResult)
{
  // Z is bounded by String in both.
  const char* src =
    "interface T[Q: Any val]\n"
    "  fun box m[Z: Q](z: Z): Q\n"
    "class G[A: Any val]\n"
    "  fun box m[Z: A](z: Z): Z => z\n"
    "class K[A: Any val] is T[A]\n"
    "  fun box m[Z: A](z: Z): Z => z\n"
    "primitive P[B: Any val]\n"
    "  fun concrete(g: G[String] box): T[String] box => g\n"
    "  fun generic(g: G[B] box): T[B] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, BoundedMethodParameter)
{
  const char* src =
    "interface T[Q: Any val]\n"
    "  fun box m[Z: Q](z: Z): None\n"
    "class G[A: Any val]\n"
    "  fun box m[Z: A](z: A): None => None\n"
    "primitive P\n"
    "  fun f(g: G[String] box): T[String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, BoundedMethodResultWithGuard)
{
  const char* src =
    "interface val Named\n"
    "  fun box name(): None\n"
    "interface T[Q: Any val]\n"
    "  fun box m[Z: Q](z: Z): Q\n"
    "  fun box m[Z: Q](z: Z): Q iftype Z <: Named\n"
    "class G[A: Any val]\n"
    "  fun box m[Z: A](z: Z): Z => z\n"
    "  fun box m[Z: A](z: Z): Z iftype Z <: Named => z\n"
    "primitive P\n"
    "  fun f(g: G[String] box): T[String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethod)
{
  // Each step gives Z a constraint that names the Z before it.
  const char* src =
    "interface T[Q: Any val]\n"
    "  fun box m[Z: Q](z: Z): T[Z] box\n"
    "class G[A: Any val]\n"
    "  new create() => None\n"
    "  fun box m[Z: A](z: Z): G[Z] box => G[Z]\n"
    "primitive P\n"
    "  fun f(g: G[String] box): T[String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodWithNestedConstraint)
{
  const char* src =
    "interface B[A: Any val]\n"
    "  fun box b(): (A | None)\n"
    "interface T[Q: Any val]\n"
    "  fun box m[Z: B[Q] val](z: Z): T[Z] box\n"
    "class G[A: Any val]\n"
    "  new create() => None\n"
    "  fun box m[Z: B[A] val](z: Z): G[Z] box => G[Z]\n"
    "primitive P\n"
    "  fun f(g: G[String] box): T[String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodsCloseInAnyOrder)
{
  // The two methods reach each other's types.
  const char* src =
    "interface T[Q: Any val, R: Any val]\n"
    "  fun box m0[Y: Q](x: T[Q, Y] box): T[Q, Q] box\n"
    "  fun box m1[Y: R, Z: R](x: T[Q, Y] box): T[Q, Z] box\n"
    "interface G[Q: Any val, R: Any val]\n"
    "  fun box m0[Y: Q](x: T[Q, Y] box): G[Q, Q] box\n"
    "  fun box m1[Y: R, Z: R](x: T[Q, Y] box): G[Q, Z] box\n"
    "primitive P\n"
    "  fun f(g: G[U8, String] box): T[U8, String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodsWithSwappedArguments)
{
  const char* src =
    "interface B[A: Any val]\n"
    "  fun box b(): (A | None)\n"
    "interface T[Q: Any val, R: Any val]\n"
    "  fun box m0[Y: Any val, Z: R](x: B[Q] val): T[Z, Z] box\n"
    "  fun box m1[Y: B[R] val](x: T[Q, B[Q] val] box): T[R, Q] box\n"
    "interface G[Q: Any val, R: Any val]\n"
    "  fun box m0[Y: Any val, Z: R](x: B[Q] val): G[Z, Z] box\n"
    "  fun box m1[Y: B[R] val](x: T[Q, B[Q] val] box): G[R, Q] box\n"
    "primitive P\n"
    "  fun f(g: G[U8, String] box): T[U8, String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, BoundedMethodTypeParametersThatBoundEachOther)
{
  const char* src =
    "interface C[A]\n"
    "  fun box c(that: A): Bool\n"
    "interface T[Q: Any val]\n"
    "  fun box m[Y: Z, Z: Q, X: (C[X] val & Q)](y: Y, x: X):\n"
    "    (Q, Z, T[Q] box)\n"
    "interface G[A: Any val]\n"
    "  fun box m[Y: Z, Z: A, X: (C[X] val & A)](y: Y, x: X):\n"
    "    (X, Y, G[A] box)\n"
    "class val V is C[V val]\n"
    "  fun box c(that: V val): Bool => true\n"
    "primitive P\n"
    "  fun f(g: G[V val] box): T[V val] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ConstraintKeepsTheTypeParameterThatItNames)
{
  // W is bounded by the Q of the step that made it, so the second m can't have
  // a W that fits its own Q.
  const char* src =
    "interface B[X: Any val]\n"
    "  fun box b(x: X): String\n"
    "interface D[X: Any val]\n"
    "  fun box d(): (X | None)\n"
    "interface T[Q: Any val, S: Any val, P: Any val, C1: Any val,\n"
    "  C2: Any val,\n"
    "  K: Any val, N: Any val]\n"
    "  fun box p(): (B[Q] val | P)\n"
    "  fun box m[Z: D[Q] val](z: Z): T[Z, S, P, C2, K, K, N] val\n"
    "  fun box n[W: B[Q] val](w: W):\n"
    "    (T[Q, W, C1, C1, C2, K, Any val] val | N)\n"
    "interface G[Q: Any val, S: Any val, P: Any val, C1: Any val,\n"
    "  C2: Any val,\n"
    "  K: Any val, N: Any val]\n"
    "  fun box p(): S\n"
    "  fun box m[Z: D[Q] val](z: Z): G[Z, S, P, C2, K, K, N] val\n"
    "  fun box n[W: B[Q] val](w: W): G[Q, W, C1, C1, C2, K, Any val] val\n"
    "class val X2\n"
    "  fun box d(): None => None\n"
    "class val X3\n"
    "  fun box d(): None => None\n"
    "primitive S0\n"
    "  fun box b(x: Any val): String => \"\"\n"
    "primitive W0\n"
    "  fun box b(x: X2): String => \"\"\n"
    "type K0 is B[X3] val\n"
    "type N0 is T[X2, W0, K0, K0, K0, K0, Any val] val\n"
    "primitive Convert\n"
    "  fun f(g: G[U64, S0, Any val, Any val, Any val, K0, N0] val) =>\n"
    "    let t: T[U64, S0, Any val, Any val, Any val, K0, N0] val = g\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, TypeArgumentIsNotTheMethodsOwnTypeParameter)
{
  // C[A].f gives the A of the call before. I.f gives its own A.
  const char* src =
    "interface val I\n"
    "  fun box f[A: Any val](a: A): A =>\n"
    "    let i: I val = C[A](a)\n"
    "    a\n"
    "class val C[X: Any val]\n"
    "  let _x: X\n"
    "  new val create(x: X) => _x = x\n"
    "  fun box f[A: Any val](a: A): X => _x\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, TypeArgumentIsNotTheMethodsOwnTypeParameterInRecursion)
{
  // At the second step, G gives the Z of the first one.
  const char* src =
    "interface T[Q: Any val]\n"
    "  fun box m[Z: Any val](z: Z): ((Z | Q), T[String] box)\n"
    "interface G[A: Any val]\n"
    "  fun box m[Z: Any val](z: Z): (A, G[Z] box)\n"
    "primitive P\n"
    "  fun f(g: G[Any val] box): T[Any val] box => g\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, IntersectionInRecursionKeepsTheMethodsTypeParameter)
{
  // At the second step, the intersection gives the Z of the first one.
  const char* src =
    "interface T[Q: Any val]\n"
    "  fun box m[Z: Any val](z: Z): ((Z | Q), T[String] box)\n"
    "  fun box h(): None\n"
    "interface G[A: Any val]\n"
    "  fun box m[Z: Any val](z: Z): (A, (G[Z] box & H box))\n"
    "interface H\n"
    "  fun box h(): None\n"
    "primitive P\n"
    "  fun f(g: (G[Any val] box & H box)): T[Any val] box => g\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, UnionCallKeepsTheTypeArgument)
{
  // C[A].f returns the A of the call to I.f and not its own A.
  auto src = [](const char* call)
  {
    return std::string(
      "interface val I\n"
      "  fun box f[A: Any val](a: A): A =>\n"
      "    let u: (I val | C[A] val) = C[A](a)\n"
      "    ") + call + "\n"
      "class val C[X: Any val]\n"
      "  let _x: X\n"
      "  new val create(x: X) => _x = x\n"
      "  fun box f[A: Any val](a: A): X => _x\n";
  };

  TEST_COMPILE(src("u.f[A](a)").c_str());
  TEST_ERRORS_1(src("let r: U8 = u.f[U8](1); a").c_str(),
    "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, UnionCallKeepsTheTypeArgumentInAnIntersection)
{
  auto src = [](const char* call)
  {
    return std::string(
      "interface val C[X: Any val]\n"
      "  fun box f[A: Any val](a: A): X\n"
      "interface val H\n"
      "  fun box h(): None\n"
      "interface val I\n"
      "  fun box f[A: Any val](a: A): A =>\n"
      "    ") + call + "\n"
      "  fun box u[B: Any val](): (I val | (C[B] val & H val))\n";
  };

  TEST_COMPILE(src("u[A]().f[A](a)").c_str());
  TEST_ERRORS_1(src("let r: U8 = u[A]().f[U8](1); a").c_str(),
    "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, ConversionInOwnMethodWithBoundedTypeParameter)
{
  // From issue #6885.
  const char* src =
    "interface I[X: Any val]\n"
    "  fun f[A: Any val, B: A](a: A, b: B, x: X): U8 =>\n"
    "    let i: I[A] = C[A]\n"
    "    1\n"
    "class C[X: Any val]\n"
    "  fun f[A: Any val, B: A](a: A, b: A, x: X): U8 => 1\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ConversionInOwnMethodWithParameterOfClassType)
{
  // From issue #6885. I[A].f takes any B for b.
  const char* src =
    "interface I[X: Any val]\n"
    "  fun f[A: Any val, B: A](a: A, b: B, x: X): U8 =>\n"
    "    let i: I[A] = C[A]\n"
    "    1\n"
    "class C[X: Any val]\n"
    "  fun f[A: Any val, B: A](a: A, b: X, x: X): U8 => 1\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, OverrideOfConstraintChainFromTrait)
{
  // From issue #8218.
  const char* src =
    "class val D\n"
    "trait T[X: Any val]\n"
    "  fun f[A: X, B: A](b: B)\n"
    "class S is T[D val]\n"
    "  fun f[A: D val, B: D val](b: B) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodThroughAnotherMethod)
{
  // m1 leads to a second chain through m0, which closes at its third step.
  const char* src =
    "interface B[A: Any val]\n"
    "  fun box b(): (A | None)\n"
    "interface T[Q: Any val, R: Any val]\n"
    "  fun box m0[Y: Q](x: R): T[Y, R] box\n"
    "  fun box m1[Y: B[Q] val](x: T[R, R] box): T[R, R] box\n"
    "interface G[Q: Any val, R: Any val]\n"
    "  fun box m0[Y: Q](x: R): G[Y, R] box\n"
    "  fun box m1[Y: B[Q] val](x: T[R, R] box): G[R, R] box\n"
    "primitive P\n"
    "  fun f(g: G[U8, String] box): T[U8, String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveMethodDoesNotReplaceABoundedTypeParameter)
{
  // H[X].m gives an A for any Y. T[Q].m gives a B for a Y that is a Q.
  const char* src =
    "interface val B[Y: Any val]\n"
    "  fun f(y: Y): String\n"
    "  fun g(): T[Any val] val\n"
    "interface val A[X: Any val, Y: Any val]\n"
    "  fun f(x: X): String\n"
    "  fun g(): H[X] val\n"
    "interface val T[Q: Any val]\n"
    "  fun m[Y: Q, Z: A[Q, Y] val](z: Z): (B[Y] val, T[Y] val)\n"
    "interface val G[Q: Any val]\n"
    "  fun m[Y: Any val, Z: Any val](z: B[Y] val): (B[Y] val, G[Y] val)\n"
    "interface val H[X: Any val]\n"
    "  fun m[Y: Any val, Z: Any val](z: Any val): (A[X, Y] val, G[Y] val)\n"
    "primitive P\n"
    "  fun f(g: G[Any val] val) =>\n"
    "    let t: T[Any val] val = g\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, NarrowedTypeArgumentIsNotTheMethodsOwnTypeParameter)
{
  // In the iftype, Q is bounded by the Z of the call before.
  const char* src =
    "interface val T[Q: Any val]\n"
    "  fun m[Z: Any val](z: Z, q: Q): Z =>\n"
    "    iftype Q <: Z then\n"
    "      let g: T[Q] val = G[Q](q)\n"
    "    end\n"
    "    z\n"
    "class val G[Q: Any val]\n"
    "  let _q: Q\n"
    "  new val create(q: Q) => _q = q\n"
    "  fun m[Z: Any val](z: Z, q: Q): Q => _q\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodResultWithinEarlierBound)
{
  // Each Z is bounded by the Z before it, and the first one by String.
  const char* src =
    "interface T[Q: Any val, R: Any val]\n"
    "  fun box m[Z: Q](z: Z): (R, String, T[Z, Z] box)\n"
    "interface G[A: Any val, B: Any val]\n"
    "  fun box m[Z: A](z: Z): (Z, Z, G[Z, Z] box)\n"
    "primitive P\n"
    "  fun f(g: G[String, String] box): T[String, String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodWithGrowingChain)
{
  // Y is bounded by the Z before it, and that Z by a B of the Y before it.
  const char* src =
    "interface B[A: Any val]\n"
    "  fun box b(): (A | None)\n"
    "interface T[Q: Any val]\n"
    "  fun box m[Y: Q, Z: B[Y] val](x: T[Y] box): T[Z] box\n"
    "interface G[Q: Any val]\n"
    "  fun box m[Y: Q, Z: B[Y] val](x: T[Y] box): G[Z] box\n"
    "primitive P\n"
    "  fun f(g: G[U8] box): T[U8] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveConversionInOwnBoundedMethod)
{
  const char* src =
    "interface T[Q: Any val, R: Any val]\n"
    "  fun box m[Y: R](x: Y): T[Y, Any val] box =>\n"
    "    let t: T[Q, R] box = G[Q, R]\n"
    "    m[Y](x)\n"
    "class G[Q: Any val, R: Any val]\n"
    "  new create() => None\n"
    "  fun box m[Y: R](x: Y): G[Y, Any val] box => G[Y, Any val]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodWithoutSupertype)
{
  // At the second step Z is bounded by an S, which is no Any.
  const char* src =
    "class \\nosupertype\\ S[A]\n"
    "class val C\n"
    "interface T[Q]\n"
    "  fun box m[Z: Q](z: Z): (Any tag, T[S[Z] val] box)\n"
    "interface G[A]\n"
    "  fun box m[Z: A](z: Z): (Z!, G[S[Z] val] box)\n"
    "primitive P\n"
    "  fun f(g: G[C val] box) =>\n"
    "    let t: T[C val] box = g\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodKeepsTheDeclaredConstraint)
{
  // Each Z is a Box, and so a Named, whatever it is a Box of.
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"
    "interface val Box[A: Any val] is Named\n"
    "  fun get(): A\n"
    "interface T[Q: Any val]\n"
    "  fun box m[Z: Box[Q] val](z: Z): (Named, T[Z] box)\n"
    "interface G[A: Any val]\n"
    "  fun box m[Z: Box[A] val](z: Z): (Z, G[Z] box)\n"
    "primitive P\n"
    "  fun f(g: G[String] box): T[String] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ViewedTypeParameterDoesNotHaveTheConstraintOfItsOwner)
{
  // make and take are called with W seen through box, a C box or a D val.
  const char* src =
    "class C\n"
    "class val D\n"
    "interface T[Q: Any #any]\n"
    "  fun box m(q: Q): (C ref | D val)\n"
    "interface V[Q: Any #any]\n"
    "  fun box v[Z: Q](): T[Z] box\n"
    "interface P[B: Any #any]\n"
    "  fun box a(): V[(C ref | D val)] box\n"
    "  fun box b(): V[B] box\n"
    "class G[A: Any #any]\n"
    "  fun box m(q: A): A^ => consume q\n"
    "class H[A: Any #any]\n"
    "  fun box v[Z: A](): G[Z] box => G[Z]\n"
    "class GP[B: Any #any]\n"
    "  fun box a(): H[(C ref | D val)] box => H[(C ref | D val)]\n"
    "  fun box b(): H[B] box => H[B]\n"
    "primitive Mk\n"
    "  fun make[X: (C box | D val)](x: X): GP[X] box => GP[X]\n"
    "  fun take[X: (C box | D val)](x: X, t: P[X] box): (C ref | D val) =>\n"
    "    t.b().v[X]().m(x)\n"
    "class Hold[W: (C ref | D val)]\n"
    "  let w: W\n"
    "  new create(w': W) => w = consume w'\n"
    "  fun box conv(): (C ref | D val) => Mk.take(w, Mk.make(w))\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodWithManyTypeParameters)
{
  const char* src =
    "interface T[Q0: Any val, Q1: Any val, Q2: Any val, Q3: Any val,\n"
    "    Q4: Any val, Q5: Any val, Q6: Any val, Q7: Any val, Q8: Any\n"
    "    val]\n"
    "  fun box m[Z0: Q0, Z1: Q1, Z2: Q2, Z3: Q3, Z4: Q4, Z5: Q5, Z6:\n"
    "    Q6, Z7: Q7, Z8: Q8]():\n"
    "    T[Z0, Z1, Z2, Z3, Z4, Z5, Z6, Z7, Z8] box\n"
    "interface G[Q0: Any val, Q1: Any val, Q2: Any val, Q3: Any val,\n"
    "    Q4: Any val, Q5: Any val, Q6: Any val, Q7: Any val, Q8: Any\n"
    "    val]\n"
    "  fun box m[Z0: Q0, Z1: Q1, Z2: Q2, Z3: Q3, Z4: Q4, Z5: Q5, Z6:\n"
    "    Q6, Z7: Q7, Z8: Q8]():\n"
    "    G[Z0, Z1, Z2, Z3, Z4, Z5, Z6, Z7, Z8] box\n"
    "primitive P[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "    A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any\n"
    "    val]\n"
    "  fun f(g: G[A0, A1, A2, A3, A4, A5, A6, A7, A8] box):\n"
    "    T[A0, A1, A2, A3, A4, A5, A6, A7, A8] box\n"
    "  =>\n"
    "    g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodThroughAliasOfItsTypeParameter)
{
  // Both methods need the same constraint for Z, or Z! is Z in only one.
  const char* src =
    "class S[A: Any #any]\n"
    "interface T[Q: Any #any]\n"
    "  fun box m[Z: Q](): T[S[Z!] ref] box\n"
    "interface G[A: Any #any]\n"
    "  fun box m[Z: A](): G[S[Z!] ref] box\n"
    "primitive P\n"
    "  fun f(g: G[String val] box): T[String val] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodThroughEphemeralTypeParameter)
{
  // Z^ doesn't have the constraint of Z, so each step has a new constraint.
  const char* src =
    "interface val I\n"
    "interface T[Q: Any val]\n"
    "  fun box m[Z: Q](z: Z): T[Z^] box\n"
    "interface G[A: Any val]\n"
    "  fun box m[Z: A](z: Z): G[Z^] box\n"
    "primitive P\n"
    "  fun f(g: G[I] box): T[I] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodThatStartsAgain)
{
  // f starts again with a new Q, and so with a new constraint for Z.
  const char* src =
    "interface val B[A]\n"
    "  fun b(): (A | None)\n"
    "interface T[Q]\n"
    "  fun box m[Z: B[Q] val](): T[Z] box\n"
    "  fun box f(): T[String] box\n"
    "interface G[A]\n"
    "  fun box m[Z: B[A] val](): G[Z] box\n"
    "  fun box f(): G[String] box\n"
    "primitive P\n"
    "  fun f(g: G[U8] box): T[U8] box => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, TwoRecursiveBoundedMethods)
{
  const char* src =
    "interface val B[A: Any val]\n"
    "  fun b(): A\n"
    "interface val T[Q: Any val]\n"
    "  fun m[Z: B[Q] val](z: Z): T[Z]\n"
    "  fun n[Y: B[Q] val](y: Y): T[Y]\n"
    "interface val G[A: Any val]\n"
    "  fun m[Z: B[A] val](z: Z): G[Z]\n"
    "  fun n[Y: B[A] val](y: Y): G[Y]\n"
    "primitive P\n"
    "  fun f(g: G[String]): T[String] => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodWithGuardEnds)
{
  // A guard makes a new narrowed Z at each step. This is about the check
  // ending: it stops at the recursion limit.
  const char* src =
    "interface val B[A: Any val]\n"
    "  fun b(): A\n"
    "interface val T[Q: Any val]\n"
    "  fun m[Z: B[Q] val](z: Z): (String, T[Z])\n"
    "  fun m[Z: B[Q] val](z: Z): (String, T[Z]) iftype Z <: B[String] val\n"
    "interface val G[A: Any val]\n"
    "  fun m[Z: B[A] val](z: Z): (String, G[Z])\n"
    "  fun m[Z: B[A] val](z: Z): (Z, G[Z]) iftype Z <: B[B[String] val] val\n"
    "primitive P\n"
    "  fun f(g: G[String]) =>\n"
    "    let t: T[String] = g\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(TypeParamsTest, RecursiveConversionKeepsTheTypeParameterInScope)
{
  // The Z in scope and its copies all take part. The Z in scope has to keep its
  // place.
  const char* src =
    "interface val T[Q: Any val, R: Any val]\n"
    "  fun m[Z: R](z: Z): T[Z, Q] =>\n"
    "    let k: T[Z, Z] = G[Z, Z]\n"
    "    m[Z](z)\n"
    "class val G[Q: Any val, R: Any val]\n"
    "  new val create() => None\n"
    "  fun m[Z: R](z: Z): G[Z, Q] => G[Z, Q]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveConversionWithGrowingArgumentInOwnMethod)
{
  const char* src =
    "interface val Box[A: Any val]\n"
    "  fun get(): A\n"
    "interface val T[Q: Any val, R: Any val]\n"
    "  fun m0[Y: Q](): T[Box[R], Y] =>\n"
    "    let k: T[R, Y] = G[R, Y]\n"
    "    m0[Y]()\n"
    "class val G[Q: Any val, R: Any val]\n"
    "  new val create() => None\n"
    "  fun m0[Y: Q](): G[Box[R], Y] => G[Box[R], Y]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveConversionThroughParameterInOwnMethod)
{
  const char* src =
    "interface val T[Q: Any val, R: Any val]\n"
    "  fun m[Z: R](): T[Z, String] =>\n"
    "    let k: T[Z, Q] = G[Z, Q]\n"
    "    m[Z]()\n"
    "  fun n(x: G[Q, (Q | None)]): None\n"
    "class val G[Q: Any val, R: Any val]\n"
    "  new val create() => None\n"
    "  fun m[Z: R](): G[Z, String] => G[Z, String]\n"
    "  fun n(x: T[Q, (Q | None)]): None => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodThatStartsAgainWithGrowingArgument)
{
  // The copies of Y that both methods make take the check past the recursion
  // limit.
  const char* src =
    "interface val B[A]\n"
    "  fun b(): (A | None)\n"
    "class val S[A]\n"
    "interface val T[Q]\n"
    "  fun m0[Y: Q](): T[S[Y] val] val\n"
    "  fun m1[Y: B[Q] val](): T[Any val] val\n"
    "interface val G[Q]\n"
    "  fun m0[Y: Q](): G[S[Y] val] val\n"
    "  fun m1[Y: B[Q] val](): G[Any val] val\n"
    "primitive F\n"
    "  fun f(g: G[String]): T[String] => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, ManyRecursiveBoundedMethods)
{
  // Each of the six methods leads back to the interface with its own type
  // parameter, and the check has to end.
  const char* src =
    "interface T[Q: Any val]\n"
    "  fun box m0[Z: Q](z: Z): T[Z] box\n"
    "  fun box m1[Z: Q](z: Z): T[Z] box\n"
    "  fun box m2[Z: Q](z: Z): T[Z] box\n"
    "  fun box m3[Z: Q](z: Z): T[Z] box\n"
    "  fun box m4[Z: Q](z: Z): T[Z] box\n"
    "  fun box m5[Z: Q](z: Z): T[Z] box\n"
    "class G[A: Any val]\n"
    "  new create() => None\n"
    "  fun box m0[Z: A](z: Z): G[Z] box => G[Z]\n"
    "  fun box m1[Z: A](z: Z): G[Z] box => G[Z]\n"
    "  fun box m2[Z: A](z: Z): G[Z] box => G[Z]\n"
    "  fun box m3[Z: A](z: Z): G[Z] box => G[Z]\n"
    "  fun box m4[Z: A](z: Z): G[Z] box => G[Z]\n"
    "  fun box m5[Z: A](z: Z): G[Z] box => G[Z]\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveMethodKeepsWhichTypeParametersAreConcrete)
{
  // Z and W come from different type parameters, and only Z needs a concrete
  // type argument. So T[Z] doesn't stand for T[W].
  const char* src =
    "class val C\n"
    "interface val T[Q: Any val]\n"
    "  fun m[Z: C val](): T[Z]\n"
    "  fun n[W: Q](): T[W]\n"
    "  fun k[K: Q](): None\n"
    "interface val G[Q: Any val]\n"
    "  fun m[Z: C val](): G[Z]\n"
    "  fun n[W: Q](): G[W]\n"
    "  fun k[K: C val](): None\n"
    "primitive P\n"
    "  fun f(g: G[C val]): T[C val] => g\n";

  TEST_ERRORS_1(src, "function body isn't the result type");

  // All of these constraints are the type Mk. A union doesn't make W need a
  // concrete type argument, so W can be (C | D).
  const char* constraints[][2] =
  {
    {"Mk", "(Mk | Mk)"},
    {"Mk", "(Mk | C)"},
    {"Same[Mk]", "Same[(Mk | Mk)]"},
  };

  for(const char* const* c : constraints)
  {
    std::string params = std::string("[Z: ") + c[0] + ", W: " + c[1] + "]";
    std::string both = "interface val Mk\n"
      "  new val create()\n"
      "  fun name(): String\n"
      "type Same[Q: Any val] is Q\n"
      "class val C\n"
      "  new val create() => None\n"
      "  fun name(): String => \"C\"\n"
      "interface val T[Q: Any val]\n"
      "  fun m" + params + "(): (T[Z], T[W])\n"
      "  fun k[K: Q](): String\n"
      "interface val G[Q: Any val]\n"
      "  fun m" + params + "(): (G[Z], G[W])\n"
      "  fun k[K: Mk](): String\n"
      "primitive P\n"
      "  fun f(g: G[C]): T[C] => g\n";

    TearDown();
    SetUp();
    TEST_ERRORS_1(both.c_str(), "function body isn't the result type");
  }
}

TEST_F(TypeParamsTest, RecursiveBoundedMethodWithTwoTypeParameters)
{
  // Y's constraint and X's constraint both match the constraint `Q`. Only one
  // of the two makes the later types the same.
  const char* src =
    "interface val T[Q: Any val, R: Any val]\n"
    "  fun m[X: Q, Y: X](): T[Y, Q]\n"
    "interface val G[Q: Any val, R: Any val]\n"
    "  fun m[X: Q, Y: X](): G[Y, Q]\n"
    "primitive F\n"
    "  fun go(g: G[U8, String]): T[U8, String] => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveMethodWithGrowingGuardedBound)
{
  // The bound of the narrowed type parameter gets larger at each step, and the
  // guard is evaluated at each one. The work must not multiply with each step.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "interface T[Q]\n"
    "  fun m[Y: Q](): T[Y] box\n"
    "  fun m[Y: Q](): T[Y] box iftype Y <: Array[Q] val\n"
    "class G[Q]\n"
    "  new create() => None\n"
    "  fun name(): String => \"\"\n"
    "  fun m[Y: Q](): G[Y] box => G[Y]\n"
    "  fun m[Y: Q](): G[Y] box iftype Y <: Array[Q] val => G[Y]\n"
    "primitive F\n"
    "  fun f[Q](g: G[Q] box): (T[Q] box | Named box) => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveMethodWithGuardThatNamesItsTypeParameter)
{
  // Each step adds a type parameter, and the bounds of all of them are compared
  // to evaluate the guard. The work must not multiply with each one.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "interface T[Q, R]\n"
    "  fun m[Y: Q](): T[Y, Q] box\n"
    "  fun m[Y: Q](): T[Y, Q] box iftype Y <: Array[Y] val\n"
    "class G[Q, R]\n"
    "  new create() => None\n"
    "  fun name(): String => \"\"\n"
    "  fun m[Y: Q](): G[Y, Q] box => G[Y, Q]\n"
    "  fun m[Y: Q](): G[Y, Q] box iftype Y <: Array[Y] val => G[Y, Q]\n"
    "primitive F\n"
    "  fun f[Q, R](g: G[Q, R] box): (T[Q, R] box | Named box) => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, RecursiveMethodWithGuardsThatCompareTheSameBounds)
{
  // Each step compares the clauses of these guards with each other, and most of
  // the comparisons need the same pairs of bounds. The work must not repeat for
  // each comparison. Only the time matters here. The last guard of each method
  // is unreachable, which a later pass reports.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "interface T[Q: Any val]\n"
    "  fun m[Y: Q](): (Q, T[Q] box)\n"
    "  fun m[Y: Q](): (Q, T[Q] box)\n"
    "    iftype Q <: (Array[Q] val | Array[Y] val)\n"
    "  fun m[Y: Q](): (Q, T[Q] box) iftype Q <: Array[Q] val\n"
    "interface G[Q: Any val]\n"
    "  fun name(): String\n"
    "  fun m[Y: Q](): (Q, G[Q] box)\n"
    "  fun m[Y: Q](): (Q, G[Q] box)\n"
    "    iftype Q <: (Array[Q] val | Array[Y] val)\n"
    "  fun m[Y: Q](): (Q, G[Q] box) iftype Q <: Array[Q] val\n"
    "primitive F\n"
    "  fun f[Q: Any val](g: G[Q] box): (T[Q] box | Named box) => g\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, GuardWithBoundsThatNameATypeParameterTwice)
{
  // Each bound names the type parameter before it twice. The search for an
  // empty intersection must look at each type parameter once.
  std::string params = "Z0: Any val";

  for(int i = 1; i < 30; i++)
  {
    std::string prev = "Z" + std::to_string(i - 1);
    params += ", Z" + std::to_string(i) + ": (" + prev + " & Box[" + prev +
      "] val)";
  }

  std::string src =
    "interface val Named\n"
    "  fun name(): String\n"
    "interface val Box[A]\n"
    "  fun b(): (A | None)\n"
    "primitive F\n"
    "  fun f[" + params + "](z: Z29): U32 => 0\n"
    "  fun f[" + params + "](z: Z29): U32 iftype Z29 <: Named val => 1\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(TypeParamsTest, RecursiveConversionThatNeedsManyTypes)
{
  // Reach checks an accepted conversion again, from other types in the same
  // cycle and with a type argument for each type parameter. It has to accept
  // each of those too.
  const char* cycle =
    "interface val D\n"
    "  fun k(): Q\n"
    "interface val Q\n"
    "  fun g(): D\n"
    "class val W[X]\n"
    "  new val create() => None\n"
    "  fun g(): C[K1] => C[K1](K1)\n"
    "class val C[A: Any val]\n"
    "  let _a: A\n"
    "  new val create(a: A) => _a = a\n"
    "  fun k(): A => _a\n"
    "primitive K1 fun g(): C[K2] => C[K2](K2)\n"
    "primitive K2 fun g(): C[K3] => C[K3](K3)\n"
    "primitive K3 fun g(): C[K4] => C[K4](K4)\n"
    "primitive K4 fun g(): C[W[W[W[W[U8]]]]] => C[W[W[W[W[U8]]]]](W[W[W[W[U8]]]])\n"
    "primitive P\n"
    "  fun shallow(c: C[K1]): D => c\n"
    "  fun deep(c: C[W[W[W[W[U8]]]]]): D => c\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.shallow(C[K1](K1)).k().g()\n";

  DO(test_compile(cycle, "reach"));

  // The first check of a C against a D names only Z. Y comes in through the
  // constraint of Z.
  const char* bound =
    "interface val D[B1, B2, B3, B4]\n"
    "  fun r(): D[B2, B3, B4, B1]\n"
    "  fun k(): (Q | None)\n"
    "class val C[A: Q val, B1, B2, B3, B4]\n"
    "  new val create() => None\n"
    "  fun r(): C[A, B2, B3, B4, B1] => C[A, B2, B3, B4, B1]\n"
    "  fun k(): (A | None) => None\n"
    "interface val Q\n"
    "  fun g(): D[U8, U16, U32, U64]\n"
    "class val P[Y: Q val]\n"
    "  new val create() => None\n"
    "  fun g(): C[Y, U8, U16, U32, U64] => C[Y, U8, U16, U32, U64]\n"
    "interface val F[Y: Q val]\n"
    "  fun m[Z: P[Y] val](): D[U8, U16, U32, U64]\n"
    "class val E[Y: Q val]\n"
    "  new val create() => None\n"
    "  fun m[Z: P[Y] val](): C[Z, U8, U16, U32, U64] => C[Z, U8, U16, U32, U64]\n"
    "primitive Conv\n"
    "  fun go[Y: Q val](e: E[Y]): F[Y] => e\n"
    "class val Start\n"
    "  new val create() => None\n"
    "  fun g(): C[Start, U8, U16, U32, U64] => C[Start, U8, U16, U32, U64]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Conv.go[Start](E[Start]).m[P[Start]]().r().k()\n";

  TearDown();
  SetUp();
  DO(test_compile(bound, "reach"));
}

TEST_F(TypeParamsTest, RecursiveMethodKeepsTheConstraintOfATypeParameter)
{
  // Z is an A, so G[Z, A].f fits T[Z, A].f. It isn't a Y, so G[Z, Y].f doesn't
  // fit T[Z, Y].f.
  const char* src =
    "interface val T[P: Any val, R: Any val]\n"
    "  fun f(p: P): R\n"
    "  fun n[Y: Any val](): T[P, Y]\n"
    "interface val G[P: Any val, R: Any val]\n"
    "  fun f(p: P): P\n"
    "  fun n[Y: Any val](): G[P, Y]\n"
    "interface val U\n"
    "  fun m[A: Any val, Z: A](): T[Z, A]\n"
    "interface val V\n"
    "  fun m[A: Any val, Z: A](): G[Z, A]\n"
    "primitive F\n"
    "  fun go(v: V): U => v\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, IntersectionCallKeepsTheTypeArgument)
{
  // J[A].f returns the A of the call to I.f and not its own A, so no type joins
  // the two results.
  const char* src =
    "interface val J[X: Any val]\n"
    "  fun box f[A: Any val](a: A): X\n"
    "interface val I\n"
    "  fun box g[B: Any val](): (I val & J[B] val)\n"
    "  fun box f[A: Any val](a: A): (A | None) =>\n"
    "    let u = g[A]()\n"
    "    let r: (U64 | None) = u.f[U64](1)\n"
    "    None\n";

  TEST_ERRORS_1(src, "return types that can't be combined into one type");
}

TEST_F(TypeParamsTest, IntersectionCallComparesMethodsWithTheTypeArgument)
{
  // L.foo can't take the U8, so the call compares the foo of K with that of
  // J[B], which takes the B of the call to K.foo and not its own.
  const char* src =
    "interface val L\n"
    "  fun foo[C: String, D: Any val, E: Any val](x: None, y: U8): U8\n"
    "interface val K\n"
    "  fun foo[B: Any val, D: Any val, E: Any val](x: B, y: U8): U8 =>\n"
    "    try\n"
    "      let v: (L & K & J[B]) = Get.apply[(L & K & J[B])]()?\n"
    "      v.foo[U8, U8, U8](U8(1), 0)\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "interface val J[Z: Any val]\n"
    "  fun foo[C: Any val, D: Any val, E: Any val](x: Z, y: U8): U8\n"
    "primitive Get\n"
    "  fun apply[Z: Any val](): Z ? => error\n";

  TEST_COMPILE(src);
}

TEST_F(TypeParamsTest, UnionOfIntersectionsCallKeepsTheTypeArgument)
{
  // L.foo can't take the Array. R.foo takes its own type argument, and the foo
  // of J[B] takes the B of the call to R.foo, which an Array isn't.
  const char* src =
    "interface val L\n"
    "  fun foo[C: String](x: String, y: String): String\n"
    "  fun l(): None\n"
    "interface val J[Z: Any val]\n"
    "  fun foo[C: Any val](x: Z, y: String): String\n"
    "trait val R\n"
    "  fun foo[B: Any val](x: B, y: String): String =>\n"
    "    try\n"
    "      let v: ((L & R) | (L & J[B])) = Get.apply[(L & J[B])]()?\n"
    "      v.foo[Array[U8] val](recover val Array[U8] end, \"\")\n"
    "    else\n"
    "      \"\"\n"
    "    end\n"
    "  fun l(): None => None\n"
    "primitive Get\n"
    "  fun apply[Z: Any val](): Z ? => error\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(TypeParamsTest, RecursiveConversionThatRotatesManyTypeParameters)
{
  // The first four and the last five change places at each step, so the types
  // are the same again after 20 steps.
  const char* src =
    "interface val T[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "  A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val]\n"
    "  fun m[Z0: A0, Z1: A1, Z2: A2, Z3: A3, Z4: A4, Z5: A5, Z6: A6, Z7: A7,\n"
    "    Z8: A8](): T[Z1, Z2, Z3, Z0, Z5, Z6, Z7, Z8, Z4]\n"
    "class val G[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "  A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val]\n"
    "  new val create() => None\n"
    "  fun m[Z0: A0, Z1: A1, Z2: A2, Z3: A3, Z4: A4, Z5: A5, Z6: A6, Z7: A7,\n"
    "    Z8: A8](): G[Z1, Z2, Z3, Z0, Z5, Z6, Z7, Z8, Z4] =>\n"
    "    G[Z1, Z2, Z3, Z0, Z5, Z6, Z7, Z8, Z4]\n"
    "primitive P\n"
    "  fun f(): T[U8, U16, U32, U64, I8, I16, I32, I64, None] =>\n"
    "    G[U8, U16, U32, U64, I8, I16, I32, I64, None]\n";

  TEST_COMPILE(src);

  // Groups of two, three and five take 30 steps.
  const char* more_steps =
    "primitive K\n"
    "interface val T[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "  A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val,\n"
    "  A9: Any val]\n"
    "  fun m[Z0: A0, Z1: A1, Z2: A2, Z3: A3, Z4: A4, Z5: A5, Z6: A6, Z7: A7,\n"
    "    Z8: A8, Z9: A9](): T[Z1, Z0, Z3, Z4, Z2, Z6, Z7, Z8, Z9, Z5]\n"
    "class val G[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "  A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val,\n"
    "  A9: Any val]\n"
    "  new val create() => None\n"
    "  fun m[Z0: A0, Z1: A1, Z2: A2, Z3: A3, Z4: A4, Z5: A5, Z6: A6, Z7: A7,\n"
    "    Z8: A8, Z9: A9](): G[Z1, Z0, Z3, Z4, Z2, Z6, Z7, Z8, Z9, Z5] =>\n"
    "    G[Z1, Z0, Z3, Z4, Z2, Z6, Z7, Z8, Z9, Z5]\n"
    "primitive P\n"
    "  fun f(): T[U8, U16, U32, U64, I8, I16, I32, I64, None, K] =>\n"
    "    G[U8, U16, U32, U64, I8, I16, I32, I64, None, K]\n";

  TEST_COMPILE(more_steps);
}

TEST_F(TypeParamsTest, BoundThatIsAViewpointKeepsTheAlias)
{
  // An alias of an iso isn't an iso.
  const char* src =
    "interface Take[Q: Any #any]\n"
    "  fun take[Z: Q](z: Z): Q\n"
    "class Bad[A: Any #any]\n"
    "  new create() => None\n"
    "  fun take[Z: A](z: Z): Z! => z\n"
    "class Holds[T: Any #any]\n"
    "  fun f(b: Bad[this->T]): Take[this->T] => b\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveConversionThatReordersManyTypeParameters)
{
  // The type parameter of P.f is the same type in each place, so for it all
  // orders are the same. renew() then gives reach the same check with six types,
  // which can't take each other's place.
  const char* src =
    "interface val T[A0: Any val, A1: Any val, A2: Any val,\n"
    "  A3: Any val, A4: Any val, A5: Any val]\n"
    "  fun a[Y0: Any val, Y1: Any val, Y2: Any val]():\n"
    "    T[A4, A5, A3, Y0, Y1, Y2]\n"
    "  fun b[Y0: Any val, Y1: Any val, Y2: Any val]():\n"
    "    T[A4, A3, A5, Y0, Y1, Y2]\n"
    "  fun c[Y0: Any val, Y1: Any val, Y2: Any val]():\n"
    "    T[Y0, Y1, Y2, A0, A1, A2]\n"
    "  fun renew[Z0: Any val, Z1: Any val, Z2: Any val,\n"
    "    Z3: Any val, Z4: Any val, Z5: Any val]():\n"
    "    T[Z0, Z1, Z2, Z3, Z4, Z5]\n"
    "class val G[A0: Any val, A1: Any val, A2: Any val,\n"
    "  A3: Any val, A4: Any val, A5: Any val]\n"
    "  new val create() => None\n"
    "  fun a[Y0: Any val, Y1: Any val, Y2: Any val]():\n"
    "    G[A4, A5, A3, Y0, Y1, Y2]\n"
    "  =>\n"
    "    G[A4, A5, A3, Y0, Y1, Y2]\n"
    "  fun b[Y0: Any val, Y1: Any val, Y2: Any val]():\n"
    "    G[A4, A3, A5, Y0, Y1, Y2]\n"
    "  =>\n"
    "    G[A4, A3, A5, Y0, Y1, Y2]\n"
    "  fun c[Y0: Any val, Y1: Any val, Y2: Any val]():\n"
    "    G[Y0, Y1, Y2, A0, A1, A2]\n"
    "  =>\n"
    "    G[Y0, Y1, Y2, A0, A1, A2]\n"
    "  fun renew[Z0: Any val, Z1: Any val, Z2: Any val,\n"
    "    Z3: Any val, Z4: Any val, Z5: Any val]():\n"
    "    G[Z0, Z1, Z2, Z3, Z4, Z5]\n"
    "  =>\n"
    "    G[Z0, Z1, Z2, Z3, Z4, Z5]\n"
    "primitive P\n"
    "  fun f[X: Any val](): T[X, X, X, X, X, X] => G[X, X, X, X, X, X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8]().renew[U8, U16, U32, U64, I8, I16]()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(TypeParamsTest, RecursiveConversionThatReordersCopies)
{
  // After three calls of b, each type argument is another copy of X. The other
  // two methods put those copies in every order.
  const char* src =
    "interface T[A: Any val, B: Any val, C: Any val]\n"
    "  fun a(): T[A, C, B]\n"
    "  fun b[X: Any val](): T[X, A, B]\n"
    "  fun c(): T[C, B, A]\n"
    "class G[A: Any val, B: Any val, C: Any val]\n"
    "  new create() => None\n"
    "  fun a(): G[A, C, B] => G[A, C, B]\n"
    "  fun b[X: Any val](): G[X, A, B] => G[X, A, B]\n"
    "  fun c(): G[C, B, A] => G[C, B, A]\n"
    "primitive P\n"
    "  fun f(): T[U8, U8, U8] => G[U8, U8, U8]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f().b[U16]().a().c()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(TypeParamsTest, RecursiveConversionThatPermutesTypeParameters)
{
  // The two methods of Quad give all 24 orders of the types. Each order is a
  // different type, also with type parameters.
  const char* src =
    "interface val Quad[A: Any val, B: Any val, C: Any val, D: Any val]\n"
    "  fun rotate(): Quad[B, C, D, A]\n"
    "  fun swap(): Quad[B, A, C, D]\n"
    "class val Four[A: Any val, B: Any val, C: Any val, D: Any val]\n"
    "  new val create() => None\n"
    "  fun rotate(): Four[B, C, D, A] => Four[B, C, D, A]\n"
    "  fun swap(): Four[B, A, C, D] => Four[B, A, C, D]\n"
    "interface val Maker\n"
    "  fun make[A: Any val, B: Any val, C: Any val, D: Any val]():\n"
    "    Quad[A, B, C, D]\n"
    "class val MakeFour\n"
    "  new val create() => None\n"
    "  fun make[A: Any val, B: Any val, C: Any val, D: Any val]():\n"
    "    Four[A, B, C, D]\n"
    "  =>\n"
    "    Four[A, B, C, D]\n"
    "primitive P\n"
    "  fun f(): Maker => MakeFour\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f().make[U8, U16, U32, U64]().rotate().swap()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(TypeParamsTest, RecursiveConversionThatMixesRenamings)
{
  // Each method alone gets back to the same type parameters after a few steps.
  // The two together put them in many orders.
  const char* src =
    "interface val T[A0: Any val, A1: Any val, A2: Any val]\n"
    "  fun m0(): T[A1, A2, A0]\n"
    "  fun m1[Y: Any val](): T[A2, A1, Y]\n"
    "class val G[A0: Any val, A1: Any val, A2: Any val]\n"
    "  new val create() => None\n"
    "  fun m0(): G[A1, A2, A0] => G[A1, A2, A0]\n"
    "  fun m1[Y: Any val](): G[A2, A1, Y] => G[A2, A1, Y]\n"
    "interface val Maker\n"
    "  fun make[X0: Any val, X1: Any val, X2: Any val](): T[X0, X1, X2]\n"
    "class val MakeG\n"
    "  new val create() => None\n"
    "  fun make[X0: Any val, X1: Any val, X2: Any val](): G[X0, X1, X2] =>\n"
    "    G[X0, X1, X2]\n"
    "primitive P\n"
    "  fun f(): Maker => MakeG\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f().make[U8, U16, U32]().m0().m1[U64]()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(TypeParamsTest, RecursiveConversionThatReplacesEachOfManyTypeParameters)
{
  // Each method puts a new type parameter in the place of one of the eleven.
  // The methods fit each other, so this is valid. But there are too many
  // combinations of old and new ones to check.
  const char* src =
    "interface val T[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "  A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val,\n"
    "  A9: Any val, A10: Any val]\n"
    "  fun m0[Y: Any val](): T[Y, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "  fun m1[Y: Any val](): T[A0, Y, A2, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "  fun m2[Y: Any val](): T[A0, A1, Y, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "  fun m3[Y: Any val](): T[A0, A1, A2, Y, A4, A5, A6, A7, A8, A9, A10]\n"
    "  fun m4[Y: Any val](): T[A0, A1, A2, A3, Y, A5, A6, A7, A8, A9, A10]\n"
    "  fun m5[Y: Any val](): T[A0, A1, A2, A3, A4, Y, A6, A7, A8, A9, A10]\n"
    "  fun m6[Y: Any val](): T[A0, A1, A2, A3, A4, A5, Y, A7, A8, A9, A10]\n"
    "  fun m7[Y: Any val](): T[A0, A1, A2, A3, A4, A5, A6, Y, A8, A9, A10]\n"
    "  fun m8[Y: Any val](): T[A0, A1, A2, A3, A4, A5, A6, A7, Y, A9, A10]\n"
    "  fun m9[Y: Any val](): T[A0, A1, A2, A3, A4, A5, A6, A7, A8, Y, A10]\n"
    "  fun m10[Y: Any val](): T[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, Y]\n"
    "class val G[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "  A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val,\n"
    "  A9: Any val, A10: Any val]\n"
    "  new val create() => None\n"
    "  fun m0[Y: Any val](): G[Y, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10] =>\n"
    "    G[Y, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "  fun m1[Y: Any val](): G[A0, Y, A2, A3, A4, A5, A6, A7, A8, A9, A10] =>\n"
    "    G[A0, Y, A2, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "  fun m2[Y: Any val](): G[A0, A1, Y, A3, A4, A5, A6, A7, A8, A9, A10] =>\n"
    "    G[A0, A1, Y, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "  fun m3[Y: Any val](): G[A0, A1, A2, Y, A4, A5, A6, A7, A8, A9, A10] =>\n"
    "    G[A0, A1, A2, Y, A4, A5, A6, A7, A8, A9, A10]\n"
    "  fun m4[Y: Any val](): G[A0, A1, A2, A3, Y, A5, A6, A7, A8, A9, A10] =>\n"
    "    G[A0, A1, A2, A3, Y, A5, A6, A7, A8, A9, A10]\n"
    "  fun m5[Y: Any val](): G[A0, A1, A2, A3, A4, Y, A6, A7, A8, A9, A10] =>\n"
    "    G[A0, A1, A2, A3, A4, Y, A6, A7, A8, A9, A10]\n"
    "  fun m6[Y: Any val](): G[A0, A1, A2, A3, A4, A5, Y, A7, A8, A9, A10] =>\n"
    "    G[A0, A1, A2, A3, A4, A5, Y, A7, A8, A9, A10]\n"
    "  fun m7[Y: Any val](): G[A0, A1, A2, A3, A4, A5, A6, Y, A8, A9, A10] =>\n"
    "    G[A0, A1, A2, A3, A4, A5, A6, Y, A8, A9, A10]\n"
    "  fun m8[Y: Any val](): G[A0, A1, A2, A3, A4, A5, A6, A7, Y, A9, A10] =>\n"
    "    G[A0, A1, A2, A3, A4, A5, A6, A7, Y, A9, A10]\n"
    "  fun m9[Y: Any val](): G[A0, A1, A2, A3, A4, A5, A6, A7, A8, Y, A10] =>\n"
    "    G[A0, A1, A2, A3, A4, A5, A6, A7, A8, Y, A10]\n"
    "  fun m10[Y: Any val](): G[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, Y] =>\n"
    "    G[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, Y]\n"
    "interface val Maker\n"
    "  fun make[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "    A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val,\n"
    "    A9: Any val, A10: Any val]():\n"
    "    T[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "class val MakeG\n"
    "  new val create() => None\n"
    "  fun make[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "    A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val,\n"
    "    A9: Any val, A10: Any val]():\n"
    "    G[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "  =>\n"
    "    G[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10]\n"
    "primitive P\n"
    "  fun f(): Maker => MakeG\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveConversionThatReplacesManyTypeParameters)
{
  // Each step drops the first type and adds a new one at the end. It takes ten
  // steps until none of the first ones is left.
  const char* src =
    "interface val T[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "  A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val,\n"
    "  A9: Any val]\n"
    "  fun m[Z: Any val](): T[A1, A2, A3, A4, A5, A6, A7, A8, A9, Z]\n"
    "class val G[A0: Any val, A1: Any val, A2: Any val, A3: Any val,\n"
    "  A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val,\n"
    "  A9: Any val]\n"
    "  new val create() => None\n"
    "  fun m[Z: Any val](): G[A1, A2, A3, A4, A5, A6, A7, A8, A9, Z] =>\n"
    "    G[A1, A2, A3, A4, A5, A6, A7, A8, A9, Z]\n"
    "interface val Maker\n"
    "  fun make[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val,\n"
    "    A5: Any val, A6: Any val, A7: Any val, A8: Any val, A9: Any val]():\n"
    "    T[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9]\n"
    "class val MakeG\n"
    "  new val create() => None\n"
    "  fun make[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val,\n"
    "    A5: Any val, A6: Any val, A7: Any val, A8: Any val, A9: Any val]():\n"
    "    G[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9]\n"
    "  =>\n"
    "    G[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9]\n"
    "primitive P\n"
    "  fun f(): Maker => MakeG\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f().make[U8, U16, U32, U64, I8, I16, I32, I64, None, String]()\n"
    "      .m[U8]()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(TypeParamsTest, BoundThatIsATupleKeepsTheAliasOfAnElement)
{
  // An alias of an iso isn't an iso.
  const char* src =
    "class C\n"
    "interface Take[Q: Any #any]\n"
    "  fun take[Z: Q](z: Z): (C iso^, U8)\n"
    "class Bad[A: Any #any]\n"
    "  new create() => None\n"
    "  fun take[Z: A](z: Z): Z! => z\n"
    "primitive P\n"
    "  fun f(b: Bad[(C iso, U8)]): Take[(C iso, U8)] => b\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveConversionInADefaultBodyThatNeedsManyTypes)
{
  // The Z in the body is one type, and each copy of it can be another one. So
  // T[Z, Z, Z, Z] and T[Z', Z, Z, Z] are different types.
  const char* src =
    "interface val T[A: Any val, B: Any val, C: Any val, D: Any val]\n"
    "  fun r(): T[B, C, D, A]\n"
    "  fun m[Z: Any val](): T[Z, B, C, D] ? =>\n"
    "    let t: T[Z, Z, Z, Z] = G[Z, Z, Z, Z]\n"
    "    error\n"
    "class val G[A: Any val, B: Any val, C: Any val, D: Any val]\n"
    "  new val create() => None\n"
    "  fun r(): G[B, C, D, A] => G[B, C, D, A]\n"
    "  fun m[Z: Any val](): G[Z, B, C, D] => G[Z, B, C, D]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T[U8, U16, U32, U64] = G[U8, U16, U32, U64]\n"
    "    try t.r().m[I8]()? end\n";

  DO(test_compile(src, "reach"));
}

TEST_F(TypeParamsTest, RecursiveConversionThatAddsATypeParameterToAUnion)
{
  // The type parameter of each step is another one, so the union gets larger at
  // every step and the check never ends.
  const char* src =
    "interface Source[A: Any val]\n"
    "  fun or_else[B: Any val](b: B): Source[(A | B)]\n"
    "class Just[A: Any val]\n"
    "  fun or_else[B: Any val](b: B): Just[(A | B)] => Just[(A | B)]\n"
    "primitive P\n"
    "  fun f(j: Just[U8]): Source[U8] => j\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveMethodReturnsAnEarlierTypeArgument)
{
  // The third step of a First returns the value given to the first one, and not its
  // own argument.
  const char* src =
    "interface val Steps[R: Any val]\n"
    "  fun step[Z: Any val](z: Z): (Z, Steps[Z])\n"
    "class val Same[R: Any val]\n"
    "  new val create() => None\n"
    "  fun step[Z: Any val](z: Z): (Z, Same[Z]) => (z, Same[Z])\n"
    "class val First\n"
    "  new val create() => None\n"
    "  fun step[Z: Any val](z: Z): (Z, Second[Z]) => (z, Second[Z](z))\n"
    "class val Second[R: Any val]\n"
    "  let _r: R\n"
    "  new val create(r: R) => _r = r\n"
    "  fun step[Z: Any val](z: Z): (Z, Third[R, Z]) => (z, Third[R, Z](_r))\n"
    "class val Third[R: Any val, Q: Any val]\n"
    "  let _r: R\n"
    "  new val create(r: R) => _r = r\n"
    "  fun step[Z: Any val](z: Z): (R, Same[Z]) => (_r, Same[Z])\n"
    "primitive P\n"
    "  fun f(): Steps[U8] => First\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveMethodReturnsAnotherTypeParameter)
{
  // The step of an E returns its Y where Steps has the Z of the step before, and
  // Y isn't bounded by that one.
  const char* src =
    "interface val Steps[Q: Any val]\n"
    "  fun step[Z: Any val, Y: Z](y: Y): (Q, Steps[Z])\n"
    "class val E\n"
    "  new val create() => None\n"
    "  fun step[Z: Any val, Y: Z](y: Y): (Y, Steps[Z]) => (y, D[Z](y))\n"
    "class val D[Q: Any val]\n"
    "  let _q: Q\n"
    "  new val create(q: Q) => _q = q\n"
    "  fun step[Z: Any val, Y: Z](y: Y): (Q, E) => (_q, E)\n"
    "primitive P\n"
    "  fun f(): Steps[U8] => D[U8](1)\n";

  const char* errs[] = {"function body isn't the result type",
    "function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeParamsTest, RecursiveMethodWithAGuardOnAnotherTypeParameter)
{
  // The guard of C.f names the A of C and the guard of T.f names String. In
  // conv, C is a C[B, A], so they differ.
  const char* src =
    "interface val T[A: Any val, B: Any val]\n"
    "  fun f[X: B](): U8 iftype X <: String\n"
    "  fun f[X: B](): (U8 | String)\n"
    "  fun conv(): T[B, A] => C[B, A]\n"
    "primitive C[A: Any val, B: Any val]\n"
    "  fun f[X: B](): U8 iftype X <: A => 1\n"
    "  fun f[X: B](): (U8 | String) => \"d\"\n"
    "  fun conv(): T[B, A] => conv()\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, GuardedMethodThatNoTupleCanCall)
{
  // No type is both a tuple and a Shows, so nothing can call Pair.show.
  // Pair itself is valid, and so is a type parameter that stands for a tuple.
  const char* bounds[] = {
    "[B: (A & Shows val)]",
    "[X: A, B: (X & Shows val)]",
    "[X: A, Y: (X & Shows val), B: Y]"
  };

  for(const char* bound : bounds)
  {
    std::string src = std::string(
      "interface val Shows\n"
      "  fun shows(): String\n"
      "trait val Codec[A: Any val]\n"
      "  fun name(): String\n"
      "  fun show") + bound + "(b: B): U8 => 0\n"
      "  fun show" + bound + "(b: B): U8 iftype B <: U8 => 1\n"
      "class val Pair is Codec[(U8, String)]\n"
      "  new val create() => None\n"
      "  fun name(): String => \"pair\"\n"
      "interface val HasShow[A: Any val]\n"
      "  fun show" + bound + "(b: B): U8\n"
      "primitive P\n"
      "  fun f(): HasShow[(U8, String)] => Pair\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(TypeParamsTest, BoundThatIsNarrowedByAGuardStaysNarrowed)
{
  // `Z` is bounded by the type parameter of the guard. In a method with the
  // guard, that one is a `Named`, so `Z` is one too.
  const char* method =
    "interface val Named\n"
    "  fun name(): String\n"
    "interface val J[Q: Named]\n"
    "  fun k[Z: Q](z: Z): Named\n"
    "class val D[Q: Named]\n"
    "  new val create() => None\n"
    "  fun k[Z: Q](z: Z): Z => z\n"
    "trait val S\n"
    "  fun m[X: Any val](): Any val => None\n"
    "  fun m[X: Any val](): J[X] iftype X <: Named\n"
    "class val U is S\n"
    "  fun m[X: Any val](): Any val => None\n"
    "  fun m[X: Any val](): D[X] iftype X <: Named => D[X]\n";
  const char* type =
    "interface val Named\n"
    "  fun name(): String\n"
    "interface val J[Q: Named]\n"
    "  fun k[Z: Q](z: Z): Named\n"
    "class val D[Q: Named]\n"
    "  new val create() => None\n"
    "  fun k[Z: Q](z: Z): Z => z\n"
    "trait val S[A: Any val]\n"
    "  fun m(): Any val => None\n"
    "  fun m(): J[A] iftype A <: Named\n"
    "class val U[A: Any val] is S[A]\n"
    "  fun m(): Any val => None\n"
    "  fun m(): D[A] iftype A <: Named => D[A]\n";

  DO(test_compile(method, "expr"));

  TearDown();
  SetUp();
  DO(test_compile(type, "expr"));
}

TEST_F(TypeParamsTest, RecursiveMethodWithAGuardOnItsBoundedTypeParameter)
{
  const char* src =
    "interface val I[Q: Any val, R: Any val]\n"
    "  fun m[X: Any val](): I[X, X]\n"
    "  fun n[Z: R](): Any val\n"
    "  fun n[Z: R](): I[R, Z] iftype Z <: C1\n"
    "class val C1\n"
    "class val C[Q: Any val, R: Any val]\n"
    "  fun m[X: Any val](): C[X, X] => m[X]()\n"
    "  fun n[Z: R](): Any val => None\n"
    "  fun n[Z: R](): C[R, Z] iftype Z <: C1 => C[R, Z]\n"
    "primitive P\n"
    "  fun f(c: C[C1, C1]): I[C1, C1] => c\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TypeParamsTest, GuardNarrowsTheBoundOfAnotherTypeParameter)
{
  // The guard also bounds Y, because Y's constraint names X.
  const char* start =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): String iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (Y | String)\n";
  const char* accepted[] =
  {
    // An override in a type that inherits the method.
    "interface val N[A: Any val] is T[A]\n"
    "  fun f[X: A, Y: X](y: Y): Y iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (Y | String)\n",

    // A conversion, with a type parameter and with a type.
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): Y iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (Y | String)\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n"
    "  fun h(n: N[String]): T[String] => n\n",
  };

  for(size_t i = 0; i < (sizeof(accepted) / sizeof(accepted[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string src = std::string(start) + accepted[i];
    DO(test_compile(src.c_str(), "expr"));
  }

  TearDown();
  SetUp();

  std::string conversion = std::string(start) +
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): (Y | U8) iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (Y | String)\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  TEST_ERRORS_1(conversion.c_str(), "function body isn't the result type");

  TearDown();
  SetUp();

  std::string override = std::string(start) +
    "interface val N[A: Any val] is T[A]\n"
    "  fun f[X: A, Y: X](y: Y): (Y | U8) iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (Y | String)\n";
  TEST_ERRORS_1(override.c_str(), "type does not implement its provides list");
}

TEST_F(TypeParamsTest, GuardDoesntNarrowTheBoundInTheMethodWithoutAGuard)
{
  const char* src =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): String iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): String\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): Y iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): Y\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, ClausesOfAGuardNarrowABoundTogether)
{
  // Z is an S1 because of X, and an S2 because of Y.
  const char* start =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "trait val S2\n"
    "  fun s2(): U8\n"
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X, Z: Y](z: Z): (S1 & S2) iftype X <: S1 and Y <: S2\n"
    "  fun f[X: A, Y: X, Z: Y](z: Z): Any val\n";
  const char* methods =
    "  fun f[X: A, Y: X, Z: Y](z: Z): Z iftype X <: S1 and Y <: S2\n"
    "  fun f[X: A, Y: X, Z: Y](z: Z): Any val\n";

  std::string override = std::string(start) +
    "interface val N[A: Any val] is T[A]\n" + methods;
  DO(test_compile(override.c_str(), "expr"));

  TearDown();
  SetUp();

  std::string conversion = std::string(start) +
    "interface val N[A: Any val]\n" + methods +
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  DO(test_compile(conversion.c_str(), "expr"));
}

TEST_F(TypeParamsTest, GuardThatNamesTheTypeParameterThatItNarrows)
{
  const char* guards[][2] =
  {
    {"Eq2[X]", "X <: Eq2[X]"},
    {"(Eq2[X] & Eq2[Y])", "X <: Eq2[Y] and Y <: Eq2[X]"},
  };

  for(size_t i = 0; i < (sizeof(guards) / sizeof(guards[0])); i++)
  {
    std::string start = std::string(
      "interface val Eq2[Q: Any val]\n"
      "  fun same(q: Q): Bool\n"
      "interface val T[A: Any val]\n"
      "  fun f[X: A, Y: X](y: Y): ") + guards[i][0] + " iftype " +
      guards[i][1] + "\n"
      "  fun f[X: A, Y: X](y: Y): Any val\n";
    std::string methods = std::string(
      "  fun f[X: A, Y: X](y: Y): Y iftype ") + guards[i][1] + "\n"
      "  fun f[X: A, Y: X](y: Y): Any val\n";

    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string override = start + "interface val N[A: Any val] is T[A]\n" +
      methods;
    DO(test_compile(override.c_str(), "expr"));

    TearDown();
    SetUp();

    std::string conversion = start + "interface val N[A: Any val]\n" +
      methods +
      "primitive P\n"
      "  fun g[A: Any val](n: N[A]): T[A] => n\n"
      "  fun h(n: N[String]): T[String] => n\n";
    DO(test_compile(conversion.c_str(), "expr"));
  }
}

TEST_F(TypeParamsTest, GuardNarrowsABoundThroughOtherTypeParameters)
{
  const char* src =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X, Z: Y](z: Z): String iftype X <: String\n"
    "  fun f[X: A, Y: X, Z: Y](z: Z): Any val\n"
    "  fun g[X: A, Y: (X | None)](y: Y): (String | None) iftype X <: String\n"
    "  fun g[X: A, Y: (X | None)](y: Y): Any val\n"
    "interface val N[A: Any val] is T[A]\n"
    "  fun f[X: A, Y: X, Z: Y](z: Z): Z iftype X <: String\n"
    "  fun f[X: A, Y: X, Z: Y](z: Z): Any val\n"
    "  fun g[X: A, Y: (X | None)](y: Y): Y iftype X <: String\n"
    "  fun g[X: A, Y: (X | None)](y: Y): Any val\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TypeParamsTest, GuardNarrowsTheBoundInARecursiveConversion)
{
  const char* src =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): String iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (Y | String)\n"
    "  fun next[B: Any val](): T[B]\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): Y iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (Y | String)\n"
    "  fun next[B: Any val](): N[B]\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n"
    "  fun h(n: N[String]): T[String] => n\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TypeParamsTest, GuardNarrowsTheBoundThatAMethodUsesAsATypeArgument)
{
  // Each step of the check compares f for a Y from the step before.
  const char* src =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): T[Y] iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (T[Y] | None)\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): N[Y] iftype X <: String\n"
    "  fun f[X: A, Y: X](y: Y): (N[Y] | None)\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n"
    "  fun h(n: N[String]): T[String] => n\n"
    "  fun k[A: Any val](n: N[N[A]]): T[N[A]] => n\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TypeParamsTest, GuardedBoundUsesTheTypeArgumentOfTheInterface)
{
  // The guard alone doesn't make Y a U8. The type argument of N does.
  const char* accepted[] =
  {
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): A iftype X <: (U8 | None)\n"
    "  fun f[X: A, Y: X](y: Y): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): Y iftype X <: (U8 | None)\n"
    "  fun f[X: A, Y: X](y: Y): Any val\n"
    "primitive P\n"
    "  fun g(n: N[U8]): T[U8] => n\n"
    "  fun h[A: Any val](n: N[A]): T[A] => n\n",

    // The override's type parameters are bounded by the type argument.
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): A iftype X <: (U8 | None)\n"
    "  fun f[X: A, Y: X](y: Y): Any val\n"
    "interface val N is T[U8]\n"
    "  fun f[X: U8, Y: X](y: Y): Y iftype X <: (U8 | None)\n"
    "  fun f[X: U8, Y: X](y: Y): Any val\n",

    // Only the guard names A.
    "interface val T[A: Any val]\n"
    "  fun f[X: Any val, Y: X](y: Y): A iftype X <: A\n"
    "  fun f[X: Any val, Y: X](y: Y): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: Any val, Y: X](y: Y): Y iftype X <: A\n"
    "  fun f[X: Any val, Y: X](y: Y): Any val\n"
    "primitive P\n"
    "  fun g(n: N[U8]): T[U8] => n\n",
  };

  // N's f returns a U8 where conv promises one that returns an A. The A of N
  // isn't the A of conv.
  const char* rejected[] =
  {
    "interface val T[A: Any val, R: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): R iftype X <: (U8 | None)\n"
    "  fun f[X: A, Y: X](y: Y): Any val\n"
    "  fun conv(n: N[U8]): T[U8, A] => n\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](y: Y): Y iftype X <: (U8 | None)\n"
    "  fun f[X: A, Y: X](y: Y): Any val\n"
    "  fun conv(n: N[U8]): T[U8, A]\n",

    "interface val T[A: Any val, R: Any val]\n"
    "  fun f[X: Any val, Y: X](y: Y): R iftype X <: A\n"
    "  fun f[X: Any val, Y: X](y: Y): Any val\n"
    "  fun conv(n: N[U8]): T[U8, A] => n\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: Any val, Y: X](y: Y): Y iftype X <: A\n"
    "  fun f[X: Any val, Y: X](y: Y): Any val\n"
    "  fun conv(n: N[U8]): T[U8, A]\n",
  };

  for(size_t i = 0; i < (sizeof(accepted) / sizeof(accepted[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    DO(test_compile(accepted[i], "expr"));
  }

  for(size_t i = 0; i < (sizeof(rejected) / sizeof(rejected[0])); i++)
  {
    TearDown();
    SetUp();
    TEST_ERRORS_1(rejected[i], "function body isn't the result type");
  }
}

TEST_F(TypeParamsTest, ClausesOnABoundRuleASpecializationOut)
{
  // Y is an X, so it can't be a U8 if X is a String. No type arguments satisfy
  // the guard, so the method without a guard doesn't have to return a String.
  const char* start =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](): String iftype Y <: U8 and X <: String\n"
    "  fun f[X: A, Y: X](): (U8 | String)\n";
  const char* rest[] =
  {
    "interface val N[A: Any val] is T[A]\n",

    "interface val N[A: Any val] is T[A]\n"
    "interface val M is (T[String] & N[String])\n",

    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](): (U8 | String)\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n",
  };

  for(size_t i = 0; i < (sizeof(rest) / sizeof(rest[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string src = std::string(start) + rest[i];
    DO(test_compile(src.c_str(), "expr"));
  }

  TearDown();
  SetUp();

  // Here X and Y can both be a U8.
  const char* possible =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](): String iftype Y <: U8 and X <: (U8 | String)\n"
    "  fun f[X: A, Y: X](): (U8 | String)\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](): (U8 | String)\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  TEST_ERRORS_1(possible, "function body isn't the result type");
}

TEST_F(TypeParamsTest, ClauseOnTheInterfacesTypeParameterNarrowsABound)
{
  const char* accepted[] =
  {
    "interface val T[A: Any val]\n"
    "  fun f[Y: A](y: Y): String iftype A <: String\n"
    "  fun f[Y: A](y: Y): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[Y: A](y: Y): Y iftype A <: String\n"
    "  fun f[Y: A](y: Y): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n",

    "interface val T[A: Any val]\n"
    "  fun f[X: Any val, Y: X](y: Y): String iftype X <: A and A <: String\n"
    "  fun f[X: Any val, Y: X](y: Y): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: Any val, Y: X](y: Y): Y iftype X <: A and A <: String\n"
    "  fun f[X: Any val, Y: X](y: Y): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n",

    "interface val T[A: Any val]\n"
    "  fun f[Y: A](y: Y): String iftype A <: String\n"
    "  fun f[Y: A](y: Y): Any val\n"
    "interface val N[A: Any val] is T[A]\n"
    "  fun f[Y: A](y: Y): Y iftype A <: String\n"
    "  fun f[Y: A](y: Y): Any val\n",
  };

  for(size_t i = 0; i < (sizeof(accepted) / sizeof(accepted[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    DO(test_compile(accepted[i], "expr"));
  }

  TearDown();
  SetUp();

  const char* rejected =
    "interface val T[A: Any val]\n"
    "  fun f[Y: A](y: Y): String iftype A <: (String | U8)\n"
    "  fun f[Y: A](y: Y): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[Y: A](y: Y): Y iftype A <: (String | U8)\n"
    "  fun f[Y: A](y: Y): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  TEST_ERRORS_1(rejected, "function body isn't the result type");
}

TEST_F(TypeParamsTest, GuardsOfBothMethodsNarrowABound)
{
  // Where N's first f and T's first f are both chosen, X is an S1 and an S2. So
  // Y is an S1 because of N's guard, and T's f returns one.
  const char* start =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "trait val S2\n"
    "  fun s2(): U8\n"
    "trait val S3\n"
    "  fun s3(): U8\n"
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](x: X, y: Y): S1 iftype X <: S2\n"
    "  fun f[X: A, Y: X](x: X, y: Y): Any val\n"
    "interface val N[A: Any val]\n";
  const char* rest =
    "  fun f[X: A, Y: X](x: X, y: Y): S1 iftype X <: S2\n"
    "  fun f[X: A, Y: X](x: X, y: Y): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";

  std::string accepted = std::string(start) +
    "  fun f[X: A, Y: X](x: X, y: Y): Y iftype X <: S1\n" + rest;
  DO(test_compile(accepted.c_str(), "expr"));

  TearDown();
  SetUp();

  std::string rejected = std::string(start) +
    "  fun f[X: A, Y: X](x: X, y: Y): Y iftype X <: S3\n" + rest;
  TEST_ERRORS_1(rejected.c_str(), "function body isn't the result type");
}

TEST_F(TypeParamsTest, ClausesCoverAGuardThroughABound)
{
  // Y is a String because X is one, so N's second f is never chosen where T's
  // first one is.
  const char* src =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](x: X, y: Y): U8 iftype X <: String\n"
    "  fun f[X: A, Y: X](x: X, y: Y): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](x: X, y: Y): U8 iftype Y <: String and X <: String\n"
    "  fun f[X: A, Y: X](x: X, y: Y): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  DO(test_compile(src, "expr"));

  TearDown();
  SetUp();

  // An H[String] is an H[Y] when Y is a String. N's guard says nothing about X,
  // so only T's does that.
  const char* in_typearg =
    "interface val H[Q: Any val]\n"
    "  fun c(q: Q)\n"
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X, V: Any val](): U8\n"
    "    iftype V <: H[String] and X <: String\n"
    "  fun f[X: A, Y: X, V: Any val](): (U8 | None)\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X, V: Any val](): U8 iftype V <: H[Y]\n"
    "  fun f[X: A, Y: X, V: Any val](): (U8 | None)\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  DO(test_compile(in_typearg, "expr"));

  // N's second f is chosen where Y is an X. With T's guard, X is a Y then, so
  // X, Y and Z are the same type. That is an S1, so N's first f is chosen.
  struct
  {
    const char* params;
    const char* t_guard;
    const char* n_guard;
  } cycles[] =
  {
    {"X: A, Y: A", "X <: Y and Y <: S1", "Y <: X"},
    {"X: A, Y: A", "Y <: S1 and X <: Y", "Y <: X"},
    {"X: A, Y: A, Z: A", "X <: Y and Y <: Z and Z <: S1", "Z <: X"},
  };

  for(const auto& c : cycles)
  {
    std::string f = std::string("  fun f[") + c.params + "](): ";
    std::string cycle = "trait val S1\n"
      "  fun s1(): U8\n"
      "interface val T[A: Any val]\n" +
      f + "U8 iftype " + c.t_guard + "\n" +
      f + "Any val\n"
      "interface val N[A: Any val]\n" +
      f + "U8 iftype X <: S1\n" +
      f + "String iftype " + c.n_guard + "\n" +
      f + "(U8 | String)\n"
      "primitive P\n"
      "  fun g[A: Any val](n: N[A]): T[A] => n\n";

    TearDown();
    SetUp();
    DO(test_compile(cycle.c_str(), "expr"));
  }

  TearDown();
  SetUp();

  // Here N's guard needs more than T's.
  const char* rejected =
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](x: X, y: Y): U8 iftype Y <: String\n"
    "  fun f[X: A, Y: X](x: X, y: Y): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](x: X, y: Y): U8 iftype Y <: String and X <: String\n"
    "  fun f[X: A, Y: X](x: X, y: Y): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  TEST_ERRORS_1(rejected, "function body isn't the result type");
}

TEST_F(TypeParamsTest, ClausesNarrowABoundInAnyOrder)
{
  const char* start =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "trait val S2\n"
    "  fun s2(): U8\n"
    "interface val F[Q: Any val]\n"
    "  fun p(): Q\n"
    "interface val G[Q: Any #read]\n"
    "  fun q(): Q\n";
  const char* end =
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";

  // The type parameters, the guards of T's and N's f, and what those return.
  const char* accepted[][5] =
  {
    // N's clause on Y comes before T's clause on X.
    {"X: A, Y: X", "X <: S1", "S1", "Y <: S2", "Y"},
    {"X: Any val, Y: X", "X <: S1", "S1", "Y <: S2", "Y"},
    {"Y: A", "A <: S1", "S1", "Y <: S2", "Y"},
    {"X: A, Y: X", "Y <: S2 and X <: S1", "S1", "Y <: S2 and X <: S1", "Y"},

    // Z is a Y, and Y is an X.
    {"X: A, Y: X, Z: A", "X <: S1 and Z <: Y", "S1", "X <: S1 and Z <: Y",
      "Z"},
    {"X: Any val, Y: X, Z: Any val", "X <: S1 and Z <: Y", "S1",
      "X <: S1 and Z <: Y", "Z"},
    {"X: A, Y: X, Z: A", "Z <: Y and X <: S1", "S1", "Z <: Y and X <: S1",
      "Z"},
    {"X: A, Y: X, Z: Any val", "X <: S1 and Z <: F[Y]", "F[S1]",
      "X <: S1 and Z <: F[Y]", "Z"},

    // Only with all the clauses together is Z a val, as in G[Z].
    {"X: Any #read, Y: X, Z: Any #read, V: Any val",
      "Z <: Y and X <: S1 and V <: G[Z]", "G[Z]",
      "Z <: Y and X <: S1 and V <: G[Z]", "V"},
    {"X: Any #read, Y: X, Z: Any #read, V: Any val",
      "V <: G[Z] and Z <: Y and X <: S1", "G[Z]",
      "V <: G[Z] and Z <: Y and X <: S1", "V"},

    // The two guards bound type parameters by each other, and one of those is
    // an S1. So all of them are.
    {"X: A, Y: X, Z: X", "Y <: Z and X <: S1", "S1", "Z <: Y", "Z"},
    {"X: A, Y: A, Z: Y", "Y <: S1 and X <: Z", "S1", "Y <: X", "X"},
    {"X: A, Y: A, Z: Y", "X <: Z and A <: S1", "S1", "Y <: X", "Z"},
    {"X: A, Y: A", "X <: Y and Y <: S1", "S1", "Y <: X", "Y"},
    {"X: A, Y: A", "Y <: S1 and X <: Y", "S1", "Y <: X", "Y"},

    // The type parameters in the cycle are all the same type.
    {"X: Any val, Y: A", "A <: X", "X", "X <: Y", "Y"},
    {"X: Any val, Y: Any val, Z: Y", "Y <: X", "X", "X <: Z", "Z"},
    {"X: Any val, Y: A, Z: X", "A <: X and X <: S1 and Z <: A", "F[X]",
      "X <: Y", "F[Y]"},
  };
  const char* rejected[][5] =
  {
    {"X: A, Y: X", "X <: S1", "S2", "Y <: S1", "Y"},
    {"X: A, Y: X, Z: A", "X <: S1 and Z <: Y", "S2", "X <: S1 and Z <: Y",
      "Z"},

    // Here Y is a Z.
    {"X: A, Y: X, Z: A", "X <: S1 and Y <: Z", "S1", "X <: S1 and Y <: Z",
      "Z"},

    // Together the two clauses make each one a bound of the other.
    {"X: A, Y: A", "X <: Y", "S1", "Y <: X", "Y"},
    {"X: A, Y: X, Z: X", "Y <: Z and X <: S1", "S2", "Z <: Y", "Z"},
    {"X: A, Y: A, Z: Y", "X <: Z and A <: S1", "S2", "Y <: X", "Z"},
    {"X: A, Y: A, Z: A", "X <: Y and Z <: S1", "S1", "Y <: X", "Y"},

    // Z isn't in the cycle.
    {"X: A, Y: A, Z: A", "X <: Y", "Z", "Y <: X", "Y"},
    {"X: A, Y: A, Z: A", "X <: Y", "Y", "Y <: X", "Z"},
  };

  auto make = [&](const char* const* c) -> std::string
  {
    std::string def = std::string("  fun f[") + c[0] + "](): Any val\n";
    return std::string(start) + "interface val T[A: Any val]\n"
      "  fun f[" + c[0] + "](): " + c[2] + " iftype " + c[1] + "\n" + def +
      "interface val N[A: Any val]\n"
      "  fun f[" + c[0] + "](): " + c[4] + " iftype " + c[3] + "\n"
      "  fun f[" + c[0] + "](): (" + c[4] + " | " + c[2] + ")\n" + end;
  };

  for(size_t i = 0; i < (sizeof(accepted) / sizeof(accepted[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string src = make(accepted[i]);
    DO(test_compile(src.c_str(), "expr"));
  }

  for(size_t i = 0; i < (sizeof(rejected) / sizeof(rejected[0])); i++)
  {
    TearDown();
    SetUp();
    std::string src = make(rejected[i]);
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(TypeParamsTest, ClausesKeepABoundThatTheRestOfTheCycleGetsFromIt)
{
  // Z is an A only through X, so X's constraint has to keep A, which T's guard
  // makes an S2. The type parameters, and N's guard.
  const char* methods[][2] =
  {
    {"X: A, Y: X, Z: Any val", "Z <: Y"},
    {"X: A, Z: Any val", "Z <: X"},
  };

  for(size_t i = 0; i < (sizeof(methods) / sizeof(methods[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string f = std::string("  fun f[") + methods[i][0] + "](): ";
    std::string last = f + "S2 iftype X <: Z and X <: S1 and A <: S2\n" +
      f + "Any val\n";
    std::string src = "trait val S1\n"
      "  fun s1(): U8\n"
      "trait val S2\n"
      "  fun s2(): U8\n"
      "interface val T[A: Any val]\n" + last +
      "interface val N[A: Any val]\n" +
      f + "Z iftype " + methods[i][1] + "\n" + last +
      "primitive P\n"
      "  fun g[A: Any val](n: N[A]): T[A] => n\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(TypeParamsTest, ClausesThatBoundEachOtherAcrossACycle)
{
  // The guards bound A, Y and Z by each other, and N's one also bounds X, which
  // Y and Z are bounded by. Nothing makes Z an S1, so N's first f can't be T's.
  const char* src =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "interface val T[A: Any #read]\n"
    "  fun f[X: Any #read, Y: X, Z: X](): S1 box iftype Y <: Z and Z <: A\n"
    "  fun f[X: Any #read, Y: X, Z: X](): Any tag\n"
    "interface val N[A: Any #read]\n"
    "  fun f[X: Any #read, Y: X, Z: X](): Z\n"
    "    iftype A <: Z and Z <: Y and X <: Any ref\n"
    "  fun f[X: Any #read, Y: X, Z: X](): S1 box iftype Y <: Z and Z <: A\n"
    "  fun f[X: Any #read, Y: X, Z: X](): Any tag\n"
    "primitive P\n"
    "  fun g[A: Any #read](n: N[A]): T[A] => n\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, ClausesThatBoundEachOtherCompileInBoundedTime)
{
  // T's guard bounds each type parameter by the ones before it, and N's guard
  // by the ones after it.
  const int count = 14;
  std::string params;
  std::string down;
  std::string up;

  for(int i = 0; i < count; i++)
  {
    std::string x = "X" + std::to_string(i);
    params += ((i > 0) ? ", " : "") + x + ": A";

    for(int j = 0; j < i; j++)
    {
      std::string y = "X" + std::to_string(j);
      down += x + " <: " + y + " and ";
      up += ((i > 1) ? " and " : "") + y + " <: " + x;
    }
  }

  std::string f = "  fun f[" + params + "](): ";
  std::string src = "trait val S1\n"
    "  fun s1(): U8\n"
    "interface val T[A: Any val]\n" +
    f + "S1 iftype " + down + "X5 <: S1\n" +
    f + "Any val\n"
    "interface val N[A: Any val]\n" +
    f + "X7 iftype " + up + "\n" +
    f + "X5 iftype X5 <: S1\n" +
    f + "Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TypeParamsTest, GuardedMethodNeedsTheBoundInATypeArgument)
{
  // Y is an S1 where the guards of f hold, so the check of G[Y] against F[Y]
  // doesn't need g's second specialization. That one grows without end.
  const char* src =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "interface val F[Q: Any val]\n"
    "  fun g(): Any val iftype Q <: S1\n"
    "  fun g(): F[Array[Q] val] iftype Q <: Any val\n"
    "  fun g(): Any val\n"
    "interface val G[Q: Any val]\n"
    "  fun g(): Any val iftype Q <: S1\n"
    "  fun g(): G[Array[Array[Q] val] val] iftype Q <: Any val\n"
    "  fun g(): Any val\n"
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](): F[Y] iftype X <: S1\n"
    "  fun f[X: A, Y: X](): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, Y: X](): G[Y] iftype X <: S1\n"
    "  fun f[X: A, Y: X](): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TypeParamsTest, GuardedMethodReturnsTheBoundInATypeArgument)
{
  // Y is a String where the guard X <: String holds, so F[Y] is an F[String].
  const char* start =
    "interface val F[Q: Any val]\n"
    "  fun p(): Q\n"
    "interface val T[A: Any val]\n";
  const char* end =
    "  fun f[X: A, Y: X](y: Y): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  const char* middle =
    "  fun f[X: A, Y: X](y: Y): Any val\n"
    "interface val N[A: Any val]\n";
  const char* accepted[][2] =
  {
    {"  fun f[X: A, Y: X](y: Y): F[String] iftype X <: String\n",
      "  fun f[X: A, Y: X](y: Y): F[Y] iftype X <: String\n"},
    {"  fun f[X: A, Y: X](y: Y): (Array[Y] val, F[String])\n"
      "    iftype X <: String\n",
      "  fun f[X: A, Y: X](y: Y): (Array[Y] val, F[Y])\n"
      "    iftype X <: String\n"},
  };

  for(size_t i = 0; i < (sizeof(accepted) / sizeof(accepted[0])); i++)
  {
    std::string src = std::string(start) + accepted[i][0] + middle +
      accepted[i][1] + end;
    DO(test_compile(src.c_str(), "expr"));
    TearDown();
    SetUp();
  }

  // Y can be a U8 here.
  std::string src = std::string(start) +
    "  fun f[X: A, Y: X](y: Y): F[String] iftype X <: (String | U8)\n" +
    middle +
    "  fun f[X: A, Y: X](y: Y): F[Y] iftype X <: (String | U8)\n" + end;
  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(TypeParamsTest, GuardedBoundInATypeArgumentUsesTheInterfacesTypeArgument)
{
  // The guard makes Y a U8 in N[U8] and T[U8, A], and F[U8] isn't an F[A]. The
  // A in N's guard isn't the A in T[U8, A].
  const char* src =
    "interface val F[Q: Any val]\n"
    "  fun p(): Q\n"
    "interface val T[A: Any val, R: Any val]\n"
    "  fun f[X: Any val, Y: X](y: Y): F[R] iftype X <: A\n"
    "  fun f[X: Any val, Y: X](y: Y): Any val\n"
    "  fun conv(n: N[U8]): T[U8, A] => n\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: Any val, Y: X](y: Y): F[Y] iftype X <: A\n"
    "  fun f[X: Any val, Y: X](y: Y): Any val\n"
    "  fun conv(n: N[U8]): T[U8, A]\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveMethodsWithGuardsThatMakeACycle)
{
  // The guards and the constraints of the methods can together bound the type
  // parameters by each other.
  struct program_t
  {
    const char* params;
    const char* first;
    const char* second;
  };

  const program_t programs[] =
  {
    {"M: B", "SELF[B, A] iftype A <: M", "SELF[A, M] iftype A <: S1"},
    {"M: A, N: M", "SELF[A, N] iftype B <: M", "SELF[N, A] iftype B <: A"},
    {"M: A, N: B", "SELF[A, B] iftype N <: A", "SELF[N, A] iftype M <: A"},
  };

  for(const program_t& p : programs)
  {
    std::string src =
      "trait val S1\n"
      "  fun s1(): U8\n"
      "trait val S2\n"
      "  fun s2(): U8\n";

    for(const char* name : {"TT", "NN"})
    {
      std::string method = std::string("  fun f[") + p.params + "](): ";
      std::string type = "interface val SELF[A: Any val, B: Any val]\n" +
        method + p.first + "\n" + method + p.second + "\n" + method +
        "Any val\n";

      for(size_t at = type.find("SELF"); at != std::string::npos;
        at = type.find("SELF"))
        type.replace(at, 4, name);

      src += type;
    }

    src += "primitive P\n"
      "  fun g[A: Any val, B: Any val](n: NN[A, B]): TT[A, B] => n\n";

    TearDown();
    SetUp();

    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(TypeParamsTest, RecursiveMethodWithGrowingBoundsThatEnds)
{
  // The types in this check grow SUBTYPE_GROWTH_LIMIT times through the bounds
  // of M and X before it gets back to a pair that it has seen.
  const char* src =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "trait val S2\n"
    "  fun s2(): U8\n"
    "interface val T[A: Any val, B: Any val]\n"
    "  fun f[M: (A & S2), X: M](): T[X, B] iftype M <: S1\n"
    "  fun f[M: (A & S2), X: M](): T[M, A] iftype A <: S2\n"
    "  fun f[M: (A & S2), X: M](): Any val\n"
    "interface val N[A: Any val, B: Any val]\n"
    "  fun f[M: (A & S2), X: M](): N[X, B] iftype M <: S1\n"
    "  fun f[M: (A & S2), X: M](): N[M, A] iftype A <: S2\n"
    "  fun f[M: (A & S2), X: M](): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val, B: Any val](n: N[A, B]): T[A, B] => n\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TypeParamsTest, SpecializationHiddenThroughABound)
{
  // `later` holds only for types that `earlier` holds for, because of the
  // constraints.
  const char* groups[][3] =
  {
    // If X is a D, then Y is one too.
    {"X: A, Y: X", "Y <: D", "X <: D"},
    {"X: A, Y: X", "Y <: D", "Y <: Any val and X <: D"},
    {"X: A, Y: X", "Y <: D", "X <: D and Y <: Any val"},
    {"X: A, Y: X, Z: Y", "Z <: D", "X <: D"},
    {"X: A, Y: (X & S)", "Y <: D", "X <: D"},
    {"X: A, Y: X", "Y <: D and X <: S", "X <: D"},

    // The type parameter of the interface.
    {"X: A, Y: X", "Y <: D", "A <: D"},

    // Y has the capability of X.
    {"X: C #any, Y: X", "Y <: C box", "X <: C box"},
    {"X: C #any, Y: X!", "Y <: C tag", "X <: C iso"},

    // The type parameter of a generic method in an interface has the bound of
    // X.
    {"X: A, Y: Src[X]", "Y <: Dst[X]", "X <: D"},
    {"X: A, Y: Src[X]", "Y <: Dst[X]", "Y <: Src[X] and X <: D"},
    {"X: A, V: X, Y: Src[V]", "Y <: Dst[V]", "X <: D"},
    {"X: A, Y: SrcG[X]", "Y <: DstG[X]", "X <: D"},
    {"X: A, V: X, Y: SrcG[V]", "Y <: DstG[V]", "X <: D"}
  };

  for(const auto& group : groups)
  {
    std::string sig = std::string("  fun f[") + group[0] + "](): U8";
    std::string src = "class C\ninterface val S\n  fun s(): U8\n"
      "class val D is S\n  fun s(): U8 => 0\n"
      "interface val Src[E: Any val]\n  fun m[Z: E](z: Z): Z\n"
      "interface val Dst[E: Any val]\n  fun m[Z: E](z: Z): S\n"
      "interface val G[E: Any val]\n  fun g(): E\n"
      "interface val GS\n  fun g(): S\n"
      "interface val SrcG[E: Any val]\n  fun m[Z: G[E]](z: Z): Z\n"
      "interface val DstG[E: Any val]\n  fun m[Z: G[E]](z: Z): GS\n"
      "interface val T[A: Any val]\n" +
      sig + " iftype " + group[1] + "\n" +
      sig + " iftype " + group[2] + "\n" + sig + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"specialization is unreachable because a previous "
      "guard matches all the same types", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(TypeParamsTest, SpecializationThatMayBeHiddenThroughABound)
{
  // The type that `next` returns grows at each step, so the comparison of I
  // with J doesn't end.
  const char* src =
    "interface val I[E]\n  fun next(): I[Array[E] ref]\n"
    "interface val J[E]\n  fun next(): J[Array[E] ref]\n"
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: X](): U8 iftype Y <: I[U8] val\n"
    "  fun f[X: A, Y: X](): U8 iftype X <: J[U8] val\n"
    "  fun f[X: A, Y: X](): U8\n";

  const char* errs[] = {"cannot decide whether a previous guard shadows this "
    "specialization", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TypeParamsTest, SpecializationNotHiddenThroughABound)
{
  const char* groups[][3] =
  {
    // Y can be a D when X isn't one.
    {"X: A, Y: X", "X <: D", "Y <: D"},
    {"X: A, Y: (X | U8)", "Y <: D", "X <: D"},
    {"X: A, Y: A", "Y <: D", "X <: D"},

    // X can be a union of C box and C val.
    {"X: Any #any, Y: X", "Y <: C box", "X <: (C box | C val)"},

    // The constraint of Y or V leads to X, which `earlier` narrows to a type
    // that `later` narrows. That doesn't show that `earlier` holds.
    {"X: A, Y: X, Z: Any val", "X <: Z", "Z <: D and Y <: S"},
    {"X: A, Y: X, V: Y, Z: Any val", "X <: Z", "Z <: D and V <: S"},
    {"X: A, Y: X, Z: Any val", "X <: (Z | None)", "Z <: D and Y <: S"},
    {"X: A, Y: X", "X <: I[Y] val", "Y <: D"},
    {"X: I[Y] val, Y: I[X] val", "Y <: D", "X <: S"},
    {"X: A, Y: A, Z: Any val", "A <: Z", "Z <: D and Y <: S"},

    // The clauses of `later` and the constraints make a cycle.
    {"X, Y: X", "X <: D", "X <: Y"},
    {"X, Y: X", "X <: D", "X <: Y!"},
    {"X, Y: X, Z: Y", "Y <: S", "X <: Z"},
    {"X, Y, Z: Y", "Y <: D", "Y <: X and X <: Z"},
    {"X, Y: X, Z: Y, V", "Y <: V", "X <: Z"}
  };

  for(const auto& group : groups)
  {
    std::string sig = std::string("  fun f[") + group[0] + "](): U8";
    std::string src = "class C\ninterface val S\n  fun s(): U8\n"
      "class val D is S\n  fun s(): U8 => 0\n"
      "interface val I[E]\n  fun i(e: E)\n"
      "interface val T[A: Any val]\n" +
      sig + " iftype " + group[1] + "\n" +
      sig + " iftype " + group[2] + "\n" + sig + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TypeParamsTest, RecursiveMethodWithABoundThatAGuardNarrows)
{
  const char* start =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "trait val S2\n"
    "  fun s2(): U8\n"
    "interface val F[Q: Any val]\n"
    "  fun p(): Q\n";
  const char* end =
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  const char* types[] =
  {
    "interface val T[A: Any val]\n"
    "  fun f[X: A](): T[X] iftype X <: F[A]\n"
    "  fun f[X: A](): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A](): N[X] iftype X <: F[A]\n"
    "  fun f[X: A](): Any val\n",

    "interface val T[A: Any val]\n"
    "  fun f[X: Any val, Y: X](): T[Y] iftype X <: F[A]\n"
    "  fun f[X: Any val, Y: X](): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: Any val, Y: X](): N[Y] iftype X <: F[A]\n"
    "  fun f[X: Any val, Y: X](): Any val\n",

    // The guard has to narrow Y outside the type arguments only.
    "interface val T[A: Any val]\n"
    "  fun f[X: F[A], Y: X](y: Y): (S2, T[Y]) iftype X <: S2\n"
    "  fun f[X: F[A], Y: X](y: Y): (Any val, T[Y])\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: F[A], Y: X](y: Y): (Y, N[Y]) iftype X <: S2\n"
    "  fun f[X: F[A], Y: X](y: Y): (Any val, N[Y])\n",

    // The constraint of k's X makes Y an S1, and so does the guard of f.
    "interface val T[A: Any val]\n"
    "  fun k[X: (A & S1), Y: X](): T[Y]\n"
    "  fun f[X: A, Y: X](): S1 iftype X <: S1\n"
    "  fun f[X: A, Y: X](): Any val\n"
    "interface val N[A: Any val]\n"
    "  fun k[X: (A & S1), Y: X](): N[Y]\n"
    "  fun f[X: A, Y: X](): Y iftype X <: S1\n"
    "  fun f[X: A, Y: X](): Any val\n",
  };

  for(size_t i = 0; i < (sizeof(types) / sizeof(types[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string src = std::string(start) + types[i] + end;
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(TypeParamsTest, RecursiveMethodNeedsTheBoundsOfAnEarlierCheck)
{
  // N[A] is a T[A] only if A is an S1. X or Y takes the place of A in the
  // methods' results.
  const char* start =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "trait val S2\n"
    "  fun s2(): U8\n"
    "interface val T[A: Any val]\n"
    "  fun g(): S1\n";
  const char* middle =
    "interface val N[A: Any val]\n"
    "  fun g(): A\n";
  const char* end =
    "primitive P\n"
    "  fun h[A: S1](n: N[A]): T[A] => n\n";
  const char* accepted[][2] =
  {
    {"  fun f[X: Any val, Y: S1](): (T[Y], None)\n",
      "  fun f[X: Any val, Y: S1](): (N[Y], None)\n"},
    {"  fun f[X: Any val](): T[X] iftype X <: S1\n"
      "  fun f[X: Any val](): Any val\n",
      "  fun f[X: Any val](): N[X] iftype X <: S1\n"
      "  fun f[X: Any val](): Any val\n"},
  };
  const char* rejected[][2] =
  {
    // X is at another place than Y, and has a weaker bound.
    {"  fun f[X: Any val, Y: S1](): (T[Y], T[X])\n",
      "  fun f[X: Any val, Y: S1](): (N[Y], N[X])\n"},

    // The guard doesn't make X an S1.
    {"  fun f[X: Any val](): T[X] iftype X <: S2\n"
      "  fun f[X: Any val](): Any val\n",
      "  fun f[X: Any val](): N[X] iftype X <: S2\n"
      "  fun f[X: Any val](): Any val\n"},
  };

  for(size_t i = 0; i < (sizeof(accepted) / sizeof(accepted[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string src = std::string(start) + accepted[i][0] + middle +
      accepted[i][1] + end;
    DO(test_compile(src.c_str(), "expr"));
  }

  for(size_t i = 0; i < (sizeof(rejected) / sizeof(rejected[0])); i++)
  {
    TearDown();
    SetUp();
    std::string src = std::string(start) + rejected[i][0] + middle +
      rejected[i][1] + end;
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(TypeParamsTest, RecursiveMethodKeepsWhichTypeParametersAreTheSame)
{
  // N is a T only if A is a B. In the third f, the first two type arguments are
  // Y and X, and Y is an X. In the first f, they are Y and B, and Y isn't a B.
  const char* src =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "primitive M0\n"
    "primitive M1\n"
    "primitive M2\n"
    "interface val T[A: Any val, B: Any val, D: Any val, E: Any val,\n"
    "  M: Any val]\n"
    "  fun m(): B\n"
    "  fun f[X: (E & D), Y: X](): T[Y, B, S1, E, M1] iftype M <: M2\n"
    "  fun f[X: (E & D), Y: X](): T[Y, X, S1, E, M2] iftype M <: M1\n"
    "  fun f[X: (E & D), Y: X](): T[Y, X, S1, E, M1] iftype X <: S1\n"
    "  fun f[X: (E & D), Y: X](): Any val\n"
    "interface val N[A: Any val, B: Any val, D: Any val, E: Any val,\n"
    "  M: Any val]\n"
    "  fun m(): A\n"
    "  fun f[X: (E & D), Y: X](): N[Y, B, S1, E, M1] iftype M <: M2\n"
    "  fun f[X: (E & D), Y: X](): N[Y, X, S1, E, M2] iftype M <: M1\n"
    "  fun f[X: (E & D), Y: X](): N[Y, X, S1, E, M1] iftype X <: S1\n"
    "  fun f[X: (E & D), Y: X](): Any val\n"
    "primitive P\n"
    "  fun g[E: Any val](n: N[E, E, E, E, M0]): T[E, E, E, E, M0] => n\n";
  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, RecursiveMethodDoesntUseTheConstraintOfAnotherTypeParameter)
{
  // S[U8] isn't a T[U8]. Z's constraint says that M can't be a U8, but N can.
  const char* start =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "interface val T[A: Any val]\n";
  const char* f[][2] =
  {
    {"  fun f[M: Any val, N: Any val, Z: (M & S1)](): (T[M], T[N])\n",
      "  fun f[M: Any val, N: Any val, Z: (M & S1)](): (S[M], S[N])\n"},
    {"  fun f[M: Any val, N: Any val, Z: Any val](): (T[M], T[N])\n",
      "  fun f[M: Any val, N: Any val, Z: Any val](): (S[M], S[N])\n"},
  };

  for(size_t i = 0; i < (sizeof(f) / sizeof(f[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string src = std::string(start) + f[i][0] +
      "  fun g(): U64 iftype A <: U8\n"
      "  fun g(): Any val\n"
      "interface val S[A: Any val]\n" + f[i][1] +
      "  fun g(): Any val\n"
      "primitive P\n"
      "  fun h(s: S[None]): T[None] => s\n";
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// An interface with a method that has a specialization for each trait.
// `method` is the method without its guard, and SELF in it stands for `name`.
static std::string recursive_specializations(const char* name, size_t count,
  const char* method, const char* default_method)
{
  std::string src = "interface val SELF[A: Any val]\n"
    "  fun tagged(): U8\n";

  for(size_t i = 0; i < count; i++)
  {
    src += std::string("  fun ") + method + " iftype X <: S" +
      std::to_string(i) + "\n";
  }

  src += std::string("  fun ") + default_method + "\n";

  for(size_t at = src.find("SELF"); at != std::string::npos;
    at = src.find("SELF"))
    src.replace(at, 4, name);

  return src;
}

TEST_F(TypeParamsTest, RecursiveSpecializationsCompileInBoundedTime)
{
  // A method and the one without a guard.
  const char* methods[][2] =
  {
    {"f[X: A, Y: X](y: Y): SELF[Y]", "f[X: A, Y: X](y: Y): (SELF[Y] | None)"},
    {"f[X: Any val, Y: X](): SELF[Y]",
      "f[X: Any val, Y: X](): (SELF[Y] | None)"},
    {"f[X: Any #read, Y: Array[X] val](): SELF[Y]",
      "f[X: Any #read, Y: Array[X] val](): (SELF[Y] | None)"},
    {"f[X: A, Y: OrNone[X]](): SELF[Y]",
      "f[X: A, Y: OrNone[X]](): (SELF[Y] | None)"},
    {"f[X: (B0 & B1)](): SELF[X]", "f[X: (B0 & B1)](): (SELF[X] | None)"},

    // One result for the type parameter in the guard and one for another that
    // it bounds.
    {"f[X: A, Y: X](y: Y): (SELF[Y] | SELF[X])",
      "f[X: A, Y: X](y: Y): (SELF[Y] | SELF[X] | None)"},
  };

  const size_t count = 12;
  std::string traits = "type OrNone[Q: Any val] is (Q | None)\n"
    "trait val B0\n"
    "  fun b0(): U8\n"
    "trait val B1\n"
    "  fun b1(): U8\n";

  for(size_t i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    traits += "trait val S" + n + "\n  fun s" + n + "(): U8\n";
  }

  for(size_t i = 0; i < (sizeof(methods) / sizeof(methods[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string src = traits +
      recursive_specializations("T", count, methods[i][0], methods[i][1]) +
      recursive_specializations("N", count, methods[i][0], methods[i][1]) +
      "primitive P\n"
      "  fun g[A: Any val](n: N[A]): T[A] => n\n";
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(TypeParamsTest, GuardsThatNameTheirInterfaceCompileInBoundedTime)
{
  // The type parameters of f, the type of its parameter, the results of T's and
  // N's f, another method of the interface, and what the first guard bounds X
  // by. SELF is the interface.
  const char* methods[][6] =
  {
    {"X: Any val", "X", "U8", "U8", "fun p(): A", "SELF[X]"},
    {"X: Any val", "X", "(U8 | None)", "U8", "fun p(): A", "SELF[X]"},
    {"X: Any val", "X", "Get[X]", "Box1[X]", "fun p(): A", "SELF[X]"},
    {"X: Any val", "Many[A] val", "U8", "U8", "fun p(): A", "SELF[X]"},
    {"X: Any val", "Get[X]", "U8", "U8", "fun p(): A", "SELF[X]"},
    {"X: Any val", "{(X): U8} val", "U8", "U8", "fun p(): A", "SELF[X]"},
    {"X: Any val", "X", "U8", "U8", "", "SELF[X]"},
    {"X: Any val, Y: X", "X", "U8", "U8", "fun p(): A", "SELF[Y]"},
    {"X: Any val, Y: X", "X", "(U8 | None)", "U8", "fun p(): A", "SELF[Y]"},
  };

  for(size_t i = 0; i < (sizeof(methods) / sizeof(methods[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    const char* const* m = methods[i];
    std::string src = "interface val Get[A: Any val]\n"
      "  fun get(): A\n"
      "interface val Many[A: Any val]\n"
      "  fun apply(i: USize): A\n"
      "  fun values(): Many[A] val\n"
      "class val Box1[A: Any val]\n"
      "  let a: A\n"
      "  new val create(a': A) => a = a'\n"
      "  fun get(): A => a\n"
      "trait val S1\n"
      "  fun s1(): U8\n"
      "trait val S2\n"
      "  fun s2(): U8\n";

    for(int is_n = 0; is_n < 2; is_n++)
    {
      std::string name = (is_n == 0) ? "T" : "N";
      std::string f = std::string("  fun f[") + m[0] + "](x: " + m[1] +
        "): " + m[2 + is_n];
      std::string def = "interface val " + name + "[A: Any val]\n"
        "  " + m[4] + "\n" +
        f + " iftype X <: " + name + (m[5] + 4) + "\n" +
        f + " iftype X <: S1\n" +
        f + " iftype X <: S2\n" +
        f + "\n";

      src += def;
    }

    src += "primitive P\n"
      "  fun g[A: Any val](n: N[A]): T[A] => n\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(TypeParamsTest, BoundsThatShareTypeParametersAreCheckedInBoundedTime)
{
  // The bounds of X1, X2 and X3 each name the type parameter before it twice,
  // and the check of f's result starts again with X3 as A. If a walk through the
  // bounds looked at a type parameter each time a bound names it, each step
  // would take eight times as long as the one before it.
  const char* src =
    "trait val S\n"
    "interface val F[P1: Any val, Q1: Any val]\n"
    "  fun p(): P1\n"
    "  fun q(): Q1\n"
    "interface val T[A: Any val]\n"
    "  fun f[X0: A, X1: Any val, X2: Any val, X3: Any val, Y: X3](y: Y):\n"
    "    T[X3] iftype X0 <: S and X1 <: F[X0, X0] and X2 <: F[X1, X1] and\n"
    "    X3 <: F[X2, X2]\n"
    "  fun f[X0: A, X1: Any val, X2: Any val, X3: Any val, Y: X3](y: Y):\n"
    "    Any val\n"
    "interface val N[A: Any val]\n"
    "  fun f[X0: A, X1: Any val, X2: Any val, X3: Any val, Y: X3](y: Y):\n"
    "    N[X3] iftype X0 <: S and X1 <: F[X0, X0] and X2 <: F[X1, X1] and\n"
    "    X3 <: F[X2, X2]\n"
    "  fun f[X0: A, X1: Any val, X2: Any val, X3: Any val, Y: X3](y: Y):\n"
    "    Any val\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TypeParamsTest, GuardThatAddsABoundAtEachStepIsCheckedInBoundedTime)
{
  // Each step of the check adds a type parameter to the bounds of A or B, so
  // the check has to stop when they lead to too many. If the bounds kept each
  // member more than once, they would also double at each step.
  const char* src =
    "interface val T[A: Any val, B: Any val]\n"
    "  fun f[M: B](): (T[B, A], T[A, M]) iftype A <: M\n"
    "  fun f[M: B](): Any val\n"
    "interface val N[A: Any val, B: Any val]\n"
    "  fun f[M: B](): (N[B, A], N[A, M]) iftype A <: M\n"
    "  fun f[M: B](): Any val\n"
    "primitive P\n"
    "  fun g[A: Any val, B: Any val](n: N[A, B]): T[A, B] => n\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(TypeParamsTest, ChainThatEndsAfterEachTypeParameterIsNarrowed)
{
  // Each step of the check adds one of S0, S1 and S2 to the bounds of A. The
  // check ends when A has all of them, so growing bounds alone must not stop
  // it.
  std::string src =
    "trait val S0\n"
    "  fun s0(): U8\n"
    "trait val S1\n"
    "  fun s1(): U8\n"
    "trait val S2\n"
    "  fun s2(): U8\n";

  for(const char* name : {"T", "N"})
  {
    src += std::string("interface val ") + name + "[A: Any val]\n";

    for(const char* i : {"0", "1", "2"})
    {
      std::string method = std::string("  fun f") + i +
        "[X0: A, X1: A, X2: A](): ";
      src += method + name + "[X" + i + "]\n"
        "    iftype X0 <: S0 and X1 <: S1 and X2 <: S2\n" +
        method + "Any val\n";
    }
  }

  src += "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  SCOPED_TRACE(src);
  DO(test_compile(src.c_str(), "expr"));
}

// An interface called `name` with type parameters A0, A1 and so on.
// Each of `orders` gives it a method that returns the interface with the
// method's type parameters in that order. With `guarded`, that is only so if
// each type parameter has a bound of its own.
static std::string moves_typeparams(const char* name,
  const std::vector<std::vector<int>>& orders, bool guarded)
{
  size_t count = orders[0].size();
  std::string type = std::string("interface val ") + name + "[";
  std::string params;
  std::string guard;

  for(size_t i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    std::string sep = (i == 0) ? "" : ", ";
    type += sep + "A" + n + ": Any val";
    params += sep + "B" + n + ": A" + n;
    guard += ((i == 0) ? " iftype B" : " and B") + n + " <: S" + n;
  }

  type += "]\n";

  for(size_t m = 0; m < orders.size(); m++)
  {
    std::string method = "  fun f" + std::to_string(m) + "[" + params + "](): ";
    std::string args;

    for(int i : orders[m])
      args += (args.empty() ? "B" : ", B") + std::to_string(i);

    type += method + name + "[" + args + "]" + (guarded ? guard : "") + "\n";

    if(guarded)
      type += method + "Any val\n";
  }

  return type;
}

TEST_F(TypeParamsTest, MethodsThatMoveTypeParametersCompileInBoundedTime)
{
  // Each step of these checks has new type parameters, and each of those is
  // bounded by one from the step before it. The check has to close when a step
  // has the same bounds as an earlier one, although there are more type
  // parameters between them and the first ones.
  struct
  {
    std::vector<std::vector<int>> orders;
    bool guarded;
  } cases[] =
  {
    {{{1, 2, 3, 4, 5, 6, 0}}, false},
    {{{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 0}}, false},
    {{{1, 0, 2, 3}, {1, 2, 3, 0}}, false},
    {{{1, 0, 2, 3, 4}, {1, 2, 3, 4, 0}}, false},
    {{{1, 2, 3, 4, 0}}, true},
    {{{1, 2, 3, 4, 5, 6, 0}}, true}
  };

  for(size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++)
  {
    if(i > 0)
    {
      TearDown();
      SetUp();
    }

    std::string src;
    std::string params;
    std::string args;

    for(size_t j = 0; j < cases[i].orders[0].size(); j++)
    {
      std::string n = std::to_string(j);
      src += "trait val S" + n + "\n  fun s" + n + "(): U8\n";
      params += (args.empty() ? "A" : ", A") + n + ": Any val";
      args += (args.empty() ? "A" : ", A") + n;
    }

    src += moves_typeparams("T", cases[i].orders, cases[i].guarded) +
      moves_typeparams("N", cases[i].orders, cases[i].guarded) +
      "primitive P\n"
      "  fun g[" + params + "](n: N[" + args + "]): T[" + args + "] => n\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(TypeParamsTest, CheckThatEndsCanNarrowManyTypeParameters)
{
  // Each step moves the type arguments by one place, and each place has a guard
  // with another trait. So a type parameter gets a new bound at every step until
  // it has moved out, and the last pairs lead to more than 20 narrowed ones.
  // Seven of those are the ones that the pair names. The check still ends, so
  // that can't make it stop.
  const int count = 7;
  std::string traits;
  std::string all;
  std::string params;
  std::string bounds;
  std::string bparams;
  std::string args;
  std::string moved;
  std::string guard;

  for(int i = 0; i < count; i++)
    all += ((i == 0) ? "S" : " & S") + std::to_string(i);

  for(int i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    std::string sep = (i == 0) ? "" : ", ";
    traits += "trait val S" + n + "\n  fun s" + n + "(): U8\n";
    params += sep + "A" + n + ": Any val";
    bounds += sep + "A" + n + ": (" + all + ")";
    bparams += "B" + n + ": A" + n + ", ";
    args += sep + "A" + n;
    moved += (i == 0) ? "" : ("B" + n + ", ");
    guard += ((i == 0) ? "B" : " and B") + n + " <: S" + n;
  }

  std::string src = traits;

  for(const char* name : {"T", "N"})
  {
    std::string method = "  fun f[" + bparams + "X: Any val](): ";
    src += std::string("interface val ") + name + "[" + params + "]\n" +
      method + name + "[" + moved + "X] iftype " + guard + "\n" +
      method + "Any val\n";
  }

  src += "primitive P\n"
    "  fun g[" + bounds + "](n: N[" + args + "]): T[" + args + "] => n\n";
  TEST_COMPILE(src.c_str());
}

TEST_F(TypeParamsTest, StepWithoutTheBoundOfAnEarlierStepIsCompared)
{
  // f moves the type arguments. For the first two steps, the first one has the
  // bound S. For the third one it doesn't, so N's `first` returns less than S.
  const char* src =
    "trait val S\n"
    "  fun s(): U8\n"
    "interface val T[A: Any val, B: Any val, C: Any val]\n"
    "  fun first(): S\n"
    "  fun f[X: A, Y: B, Z: C](): T[Y, Z, X]\n"
    "interface val N[A: Any val, B: Any val, C: Any val]\n"
    "  fun first(): A\n"
    "  fun f[X: A, Y: B, Z: C](): N[Y, Z, X]\n"
    "primitive P\n"
    "  fun g[A: S, B: S, C: Any val](n: N[A, B, C]): T[A, B, C] => n\n";

  TEST_ERRORS_1(src, "function body isn't the result type");

  TearDown();
  SetUp();

  // With the bound for all three, it is a subtype.
  std::string all = src;
  size_t c = all.rfind("C: Any val");
  all.replace(c, strlen("C: Any val"), "C: S");
  DO(test_compile(all.c_str(), "expr"));
}

TEST_F(TypeParamsTest, GuardsThatNameTheTypeOfTheResultCompileInBoundedTime)
{
  // The results are the two types that the check is about, so comparing them
  // takes no time. Comparing the guards of earlier methods does.
  std::string src;

  for(const char* name : {"T", "N"})
  {
    std::string t = name;
    std::string f = "  fun f[X: Any val, Y: Any val](x: X): " + t + "[A]";
    src += "interface val " + t + "[A: Any val]\n"
      "  fun pp(): A\n" +
      f + " iftype X <: " + t + "[Y] and Y <: " + t + "[X]\n" +
      f + " iftype X <: " + t + "[Y]\n" +
      f + " iftype Y <: " + t + "[X]\n" +
      f + "\n";
  }

  src += "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TypeParamsTest, CoveredMethodsDontCompareTheirResults)
{
  // Where both guards of f hold, the first f of each interface is chosen. So
  // E1 isn't compared with E2, which never ends. That comparison would leave
  // fewer steps for the one of g's results.
  const char* src =
    "trait val S1\n"
    "  fun s1(): U8\n"
    "trait val S2\n"
    "  fun s2(): U8\n"
    "interface val E1[A: Any val]\n"
    "  fun e(): E1[Array[A] val]\n"
    "interface val E2[A: Any val]\n"
    "  fun e(): E2[Array[A] val]\n"
    "interface val RT[A: Any val]\n"
    "  fun a(): Any val\n"
    "  fun r1(): RT[Array[U8] val]\n"
    "  fun r2(): RT[Array[Array[U8] val] val]\n"
    "  fun r3(): RT[Array[Array[Array[U8] val] val] val]\n"
    "  fun r4(): RT[Array[Array[Array[Array[U8] val] val] val] val]\n"
    "interface val RN[A: Any val]\n"
    "  fun a(): Any val\n"
    "  fun r1(): RN[Array[U8] val]\n"
    "  fun r2(): RN[Array[Array[U8] val] val]\n"
    "  fun r3(): RN[Array[Array[Array[U8] val] val] val]\n"
    "  fun r4(): RN[Array[Array[Array[Array[U8] val] val] val] val]\n"
    "interface val T\n"
    "  fun f[X: Any val](): E2[U8] iftype X <: S1\n"
    "  fun f[X: Any val](): E1[U8] iftype X <: S2\n"
    "  fun f[X: Any val](): Any val\n"
    "  fun g(): RT[U8]\n"
    "interface val N\n"
    "  fun f[X: Any val](): E2[U8] iftype X <: S1\n"
    "  fun f[X: Any val](): E1[U8] iftype X <: S2\n"
    "  fun f[X: Any val](): Any val\n"
    "  fun g(): RN[U8]\n"
    "primitive P\n"
    "  fun h(n: N): T => n\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TypeParamsTest, RecursiveMethodWithTypeParametersOfOneBoundCompilesInBoundedTime)
{
  const char* src =
    "trait val S\n"
    "  fun s(): U8\n"
    "interface val T[A: Any val]\n"
    "  fun f[X: A, B: X, C: X, D: X, E: X](e: E): (T[B] | T[C] | T[D] | T[E])\n"
    "    iftype X <: S\n"
    "  fun f[X: A, B: X, C: X, D: X, E: X](e: E): Any val\n"
    "  fun tagged(): U8\n"
    "interface val N[A: Any val]\n"
    "  fun f[X: A, B: X, C: X, D: X, E: X](e: E): (N[B] | N[C] | N[D] | N[E])\n"
    "    iftype X <: S\n"
    "  fun f[X: A, B: X, C: X, D: X, E: X](e: E): Any val\n"
    "  fun tagged(): U8\n"
    "primitive P\n"
    "  fun g[A: Any val](n: N[A]): T[A] => n\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TypeParamsTest, ChainOfGuardedMethodsWithoutAnAnswerCompilesInBoundedTime)
{
  // The check of the last two interfaces can't end. If each guarded method were
  // compared a second time, each interface would double the time.
  const size_t count = 16;
  std::string src =
    "interface val F[Q: Any val]\n"
    "  fun p(): Q\n";

  for(size_t i = 0; i <= count; i++)
  {
    for(const char* name : {"T", "N"})
    {
      std::string next = name + std::to_string(i + 1);
      src += std::string("interface val ") + name + std::to_string(i) +
        "[A: Any val]\n";

      if(i < count)
        src += "  fun f[X: A, Y: X](y: F[Y]): " + next +
          "[A] iftype X <: String\n"
          "  fun f[X: A, Y: X](y: F[Y]): Any val\n";
      else
        src += std::string("  fun f[Z: Any val](): ") + name +
          std::to_string(i) + "[Z] iftype Z <: F[A]\n"
          "  fun f[Z: Any val](): Any val\n";
    }
  }

  src +=
    "primitive P\n"
    "  fun g[A: Any val](n: N0[A]): (T0[A] | N0[A]) => n\n";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_AsViewpoint)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]): P[Late, String] => a\n"
    "class P[X: Con #read, Y: Any #any = X->String]\n"
    "class G[T: Any #any = U8]\n"
    "type Late is G\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_ViewedThenAliased)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]): P[Late, G iso, G tag] => a\n"
    "class P[X: Any #any, Y: Any #any = iso->X, Z: Any #any = Y!]\n"
    "class G[T: Any #any = U8]\n"
    "type Late is G\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_DefaultIsLateAlias)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]): P[Late, G[H[U16], H[U16] iso] iso, String] => a\n"
    "class P[X: Con #read, Y: Any #any = iso->X, Z: Any #any = X->String]\n"
    "class G[T: Any #any = Late2, S: Any #any = iso->T!]\n"
    "class H[T: Any #any = U16]\n"
    "type Late is G\n"
    "type Late2 is H\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_AliasHasDefault)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]): P[Late, String] => a\n"
    "class P[X: Con #read, Y: Any #any = X->String]\n"
    "class G[T: Any #any]\n"
    "type Late is Mid\n"
    "type Mid[T: Any #any = Late2] is G[T]\n"
    "type Late2 is (H | None)\n"
    "class H[T: Any #any = U16]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_InUnion)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]): P[Late, box->Late] => a\n"
    "class P[X: Any #any, Y: Any #any = box->X]\n"
    "class G[T: Any #any = U8]\n"
    "type Late is (G | Array[G] box)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_TooFewArguments)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = X->String]\n"
    "class G[T: Any #any]\n"
    "type Late is G\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src,
    "not enough type arguments");
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_TooManyArguments)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = X->String]\n"
    "class G[T: Any #any]\n"
    "type Late is G[U8, U8]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src,
    "too many type arguments");
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_UnknownName)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = X->String]\n"
    "class G[T: Any #any]\n"
    "type Late is G[Missing]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src,
    "can't find definition of 'Missing'");
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_UnknownNameInDefault)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = X->String]\n"
    "class G[T: Any #any = Missing]\n"
    "type Late is G\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src,
    "can't find definition of 'Missing'");
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_NotAType)
{
  add_module("zz",
    "class Unused\n");

  const char* src =
    "use zz = \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = X->String]\n"
    "class G[T: Any #any = U8]\n"
    "type Late is G[zz]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src, "definition of 'zz' is not a type");
}

TEST_F(TypeParamsTest,
  DefaultWithAliasOfClassWithDefault_PrivateInAnotherPackage)
{
  add_module("zz",
    "class _G[T: Any #any = U8]\n");

  const char* src =
    "use zz = \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = X->String]\n"
    "type Late is zz._G\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src,
    "can't access a private type from another module");
}

TEST_F(TypeParamsTest,
  DefaultWithAliasOfClassWithDefault_DefaultIsPrivateInAnotherPackage)
{
  add_module("zz",
    "class G[T: Any #any = _Alias]\n"
    "type _Alias is _H\n"
    "class _H[T: Any #any = U8]\n");

  const char* src =
    "use zz = \"zz\"\n"
    "class C\n"
    "  fun f(a: P[Late]): P[Late, String] => a\n"
    "class P[X: Con #read, Y: Any #any = X->String]\n"
    "type Late is zz.G\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeParamsTest, DefaultWithAliasOfClassWithDefault_DefaultNeedsTheAlias)
{
  // The compiler resolves this default first, so it can't resolve `G` in the
  // alias before it's finished.
  const char* src =
    "class G[T: Any #any = Array[Late]]\n"
    "type Late is (None | G)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE_IR(src);
}

// Each call of `step` returns an interface whose type arguments name the type
// parameters of the last two calls, and whose own type parameter constraint
// names the one from two calls ago. Stepper's second `step` returns String
// where Steps returns Y, so Stepper is not a subtype of Steps.
TEST_F(TypeParamsTest, GenericMethodWithMismatchPassesTypeParameterOn)
{
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"
    "interface val Other\n"
    "  fun other(): String\n"
    "interface val Steps[Q: Any val, R: Any val]\n"
    "  fun step[Z: (R | Named), Y: Z](y: Y): (Any val, Steps[Z, Q])\n"
    "  fun step[Z: (R | Named), Y: Z](y: Y): (Y, Steps[Z, Q])\n"
    "    iftype Y <: Other\n"
    "class val Stepper[Q: Any val, R: Any val]\n"
    "  new val create() => None\n"
    "  fun step[Z: (R | Named), Y: Z](y: Y): (Any val, Stepper[Z, Q]) =>\n"
    "    (\"default\", Stepper[Z, Q])\n"
    "  fun step[Z: (R | Named), Y: Z](y: Y): (String, Stepper[Z, Q])\n"
    "    iftype Y <: Other\n"
    "  =>\n"
    "    (\"other\", Stepper[Z, Q])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let steps: Steps[U8, U16] = Stepper[U8, U16]\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 19));
  ASSERT_TRUE(has_info(
    "String val is not a subtype of Y val: the type parameter has no lower "
    "bounds"));
}

// The field of the class in an intersection, or in one that an iftype makes
// from the constraint and the condition.
TEST_F(TypeParamsTest, FieldOfTypeParameterWithAnIntersectionConstraint)
{
  static const struct { const char* constraint; const char* condition;
    const char* body; const char* error; } cases[] =
  {
    {"(C #read & Any #read)", NULL, "let y: U8 = x.n", NULL},
    {"(Any #read & C #read)", NULL, "let y: U8 = x.n", NULL},
    {"((C box & T box) & Any box)", NULL, "let y: U8 = x.n", NULL},
    {"C #any", "C #read", "let y: U8 = x.n", NULL},
    {"C #any", "C ref", "let y: D ref = x.d", NULL},
    {"C #read", "T #read", "let y: U8 = x.n", NULL},
    // The field is read through the capability of the type parameter.
    {"(C box & T box)", NULL, "let y: D box = x.d", NULL},
    {"(C box & T box)", NULL, "let y: D ref = x.d",
      "right side must be a subtype of left side"},
    {"C #any", "C box", "let y: D ref = x.d",
      "right side must be a subtype of left side"},
    {"(C tag & T tag)", NULL, "x.n", "can't read a field through A tag"},
    {"Any #any", "C #read", "x.n",
      "can't read a field through type parameter 'A', because it isn't always "
      "one concrete type"},
    {"(C ref & T ref)", NULL, "x._hidden", "couldn't find '_hidden'"},
    {"(C ref & T ref)", NULL, "x.other", "couldn't find 'other'"},
    {"(T ref & Any ref)", NULL, "x.n", "couldn't find 'n'"},
    {"(C ref & T ref)", NULL, "x.n = 2", "left side is immutable"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T\n"
      "class D\n"
      "class C is T\n"
      "  var n: U8 = 1\n"
      "  let d: D ref = D\n"
      "  let _hidden: U8 = 1\n"
      "primitive P\n"
      "  fun f[A: " + std::string(c.constraint) + "](x: A) =>\n";

    if(c.condition != NULL)
      src += std::string("    iftype A <: ") + c.condition + " then\n      " +
        c.body + "\n    end\n";
    else
      src += std::string("    ") + c.body + "\n";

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

// Several members of the constraint name the class. The field has the most
// specific of their types, whatever their order. It's an error if there is
// none.
TEST_F(TypeParamsTest, FieldOfTypeParameterWithSeveralClassesInTheConstraint)
{
  const char* conflict = "can't use field 'v' of ";

  static const struct { const char* a; const char* b; bool ok; } cases[] =
  {
    {"K[X, U8] ref", "K[X, U8] ref", true},
    {"K[X, U8] ref", "K[U8, U8] ref", true},
    {"K[X, X] ref", "K[U8, U8] ref", true},
    {"(K[X, U8] ref & K[U8, X] ref)", "K[X, X] ref", true},
    // One type, written in two ways.
    {"K[(U8 | U16), U8] ref", "K[(U16 | U8), U8] ref", true},
    {"K[X, U8] ref", "K[U8, X] ref", false},
    {"(K[X, U8] ref & K[U8, X] ref)", "K[U8, U8] ref", false},
    {"K[X, U8] ref", "K[Y, U8] ref", false},
    {"K[W, U8] ref", "K[H, U8] ref", false},
    // G and GZ each put a generic lambda type inside a copy of itself. Only GZ
    // uses its Z.
    {"K[G[U8, U16], U8] ref", "K[G[U8, String], U8] ref", true},
    {"K[GZ[U8, W], U8] ref", "K[GZ[U8, H], U8] ref", false},
    // ponyc can't tell whether the two types for G's Z are the same, but G
    // doesn't use it.
    {"K[G[U8, GC[U8, U16]], U8] ref", "K[G[U8, GC[U8, String]], U8] ref", true}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string first = order ? c.b : c.a;
      std::string second = order ? c.a : c.b;
      std::string src =
        "type G[X, Z] is (None | {[Y](Y): Array[G[Y, Z]]} val)\n"
        "type GZ[X, Z] is (None | {[Y](Y, Z): Array[GZ[Y, Z]]} val)\n"
        "type GC[X: Any val, Z] is (None | {[Y: X](Y): Array[GC[Y, Z]]} val)\n"
        "interface val W\n"
        "  fun area(w: U8, h: U8): U8\n"
        "interface val H\n"
        "  fun area(h: U8, w: U8): U8\n"
        "class K[S: Any val, T: Any val]\n"
        "  let v: (S, T)\n"
        "  new create(s: S, t: T) => v = (s, t)\n"
        "primitive P\n"
        "  fun f[X: Any val, Y: Any val, A: " + first + "](x: A) =>\n"
        "    iftype X <: U8 then\n"
        "      iftype Y <: U8 then\n"
        "        iftype A <: " + second + " then\n"
        "          x.v\n"
        "        end\n"
        "      end\n"
        "    end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.ok)
      {
        TEST_COMPILE(src.c_str());
      } else {
        DO(test_error(src.c_str(), "expr"));
        ASSERT_NE((const char*)NULL,
          strstr(errors_get_first(opt.check.errors)->msg, conflict));
      }
    }
  }

  // The types of the field differ only in a modifier, a viewpoint or a
  // capability.
  for(const char* other : {"K[X!] ref", "K[box->X] ref", "K[X tag] ref"})
  {
    for(int order = 0; order < 2; order++)
    {
      std::string a = order ? other : "K[X] ref";
      std::string b = order ? "K[X] ref" : other;
      std::string src =
        "class K[S: Any #any]\n"
        "  let v: (S | None) = None\n"
        "primitive P\n"
        "  fun f[X: Any #any, A: (" + a + " & " + b + ")](x: A) =>\n"
        "    x.v\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_error(src.c_str(), "expr"));
      ASSERT_NE((const char*)NULL,
        strstr(errors_get_first(opt.check.errors)->msg,
          "and neither is more specific"));
    }
  }

  // The outer iftype gives X another capability than A's constraint names.
  for(const char* branches : {"X <: Any val|A <: K[X] ref",
    "A <: K[X] ref|X <: Any val"})
  {
    std::string both = branches;
    size_t bar = both.find('|');
    std::string src =
      "class K[S: Any #any]\n"
      "  let v: (S | None) = None\n"
      "primitive P\n"
      "  fun f[X: Any #any, A: K[X] #any](x: A) =>\n"
      "    iftype " + both.substr(0, bar) + " then\n"
      "      iftype " + both.substr(bar + 1) + " then x.v end\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // Two classes have a field with the name.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class C\n"
    "  let v: U8 = 1\n"
    "class D\n"
    "  let v: U8 = 2\n"
    "primitive P\n"
    "  fun f[A: (C ref & D ref)](x: A) => x.v\n",
    "more than one class in it has a field with that name");

  // Where X is a U8, the field is an X, and not only a U8. The iftypes can be
  // in either order.
  static const struct { const char* constraint; const char* outer;
    const char* inner; } narrowings[] =
  {
    {"K[X] #any", "X <: U8", "A <: K[U8] ref"},
    {"K[U8] #any", "X <: U8", "A <: K[X] ref"},
    {"K[X] #any", "A <: K[U8] ref", "X <: U8"},
    {"K[U8] #any", "A <: K[X] ref", "X <: U8"},
    {"(K[X] ref & K[U8] ref)", "X <: U8", "X <: U8"},
    {"(K[U8] ref & K[X] ref)", "X <: U8", "X <: U8"}
  };

  for(const auto& n : narrowings)
  {
    std::string src =
      "class K[S: Any val]\n"
      "  let v: S\n"
      "  new create(s: S) => v = s\n"
      "primitive P\n"
      "  fun f[X: Any val, A: " + std::string(n.constraint) +
      "](x: A): (X | None) =>\n"
      "    iftype " + n.outer + " then\n"
      "      iftype " + n.inner + " then\n"
      "        let y: U8 = x.v\n"
      "        x.v\n"
      "      end\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// There are 2^40 paths from the last alias to the first one.
TEST_F(TypeParamsTest, FieldOfTypeParameterWithRepeatedAliasesBoundedTime)
{
  std::string src =
    "trait T\n"
    "class C is T\n"
    "  var n: U8 = 1\n"
    "type X0 is (C ref & T ref)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string below = std::to_string(i - 1);
    src += "type X" + std::to_string(i) + " is (X" + below + " & (T ref & X" +
      below + "))\n";
  }

  src += "primitive P\n"
    "  fun f[A: X40](x: A) => ";

  TEST_COMPILE((src + "x.n\n").c_str());
  TearDown();
  SetUp();
  TEST_ERRORS_1((src + "x.other\n").c_str(), "couldn't find 'other'");
}

// Only the first member has the method, so the lookup goes through all levels
// of unions and intersections.
TEST_F(TypeParamsTest, MethodOfTypeParameterWithNestedConstraintBoundedTime)
{
  // Each level has traits of its own, so no member is redundant.
  std::string traits = "trait T\n";
  std::string constraint = "T ref";

  for(int i = 0; i < 25; i++)
  {
    std::string n = std::to_string(i);
    traits += "trait Or" + n + "\ntrait And" + n + "\n";
    constraint = "(And" + n + " ref & (Or" + n + " ref | " + constraint + "))";
  }

  std::string src = traits +
    "class C\n"
    "  fun m(): U8 => 1\n"
    "primitive P\n"
    "  fun f[A: (C ref & " + constraint + ")](x: A): U8 => x.m()\n";
  TEST_COMPILE(src.c_str());
}

// The alias is a C box as the type of a value, but the type argument can be a
// C ref or a C box, as with the alias alone.
TEST_F(TypeParamsTest, FieldOfTypeParameterWithAUnionInAnAlias)
{
  for(const char* constraint : {"ReadC", "(ReadC & T box)", "(T box & ReadC)"})
  {
    std::string src =
      "trait T\n"
      "class C is T\n"
      "  var n: U8 = 1\n"
      "type ReadC is (C ref | C box)\n"
      "primitive P\n"
      "  fun f[A: " + std::string(constraint) + "](x: A): U8 => x.n\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "because it isn't always one concrete type");
  }
}

// K.v is consumed when f reads the v of another class.
TEST_F(TypeParamsTest, FieldOfTypeParameterIsNotAConsumedFieldOfAnotherClass)
{
  for(const char* constraint : {"D ref", "(D ref & T ref)", "(T ref & D ref)"})
  {
    std::string src =
      "trait T\n"
      "class D is T\n"
      "  var v: U8 = 0\n"
      "class I\n"
      "primitive P\n"
      "  fun f[A: " + std::string(constraint) + "](x: A, i: I iso): I iso^ =>\n"
      "    x.v\n"
      "    consume i\n"
      "class K\n"
      "  var v: I iso = recover I end\n"
      "  fun ref go(d: D) => v = P.f[D](d, consume v)\n"
      "actor Main\n"
      "  new create(env: Env) => K.go(D)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "ir"));
  }
}

// It doesn't matter if some members of the constraint are in an alias or in the
// constraint of another type parameter.
TEST_F(TypeParamsTest, FieldOfTypeParameterWithGroupedConstraint)
{
  static const struct { const char* other; bool ok; } cases[] =
  {
    {"K[X, X] ref", true},
    {"K[U8, U8] ref", false},
    {"Any ref", false}
  };

  for(const auto& c : cases)
  {
    for(const char* group : {"(K[X, U8] ref & K[U8, X] ref)", "Both[X]", "B",
      "(K[X, U8] ref & Last[X])"})
    {
      std::string src =
        "class K[S: Any val, T: Any val]\n"
        "  let v: (S, T)\n"
        "  new create(s: S, t: T) => v = (s, t)\n"
        "type Last[X: Any val] is K[U8, X] ref\n"
        "type Both[X: Any val] is (K[X, U8] ref & K[U8, X] ref)\n"
        "primitive P\n"
        "  fun f[X: Any val, B: (K[X, U8] ref & K[U8, X] ref),\n"
        "    A: (" + std::string(group) + " & " + c.other + ")](x: A) =>\n"
        "    iftype X <: U8 then x.v end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.ok)
      {
        TEST_COMPILE(src.c_str());
      } else {
        DO(test_error(src.c_str(), "expr"));
        ASSERT_NE((const char*)NULL,
          strstr(errors_get_first(opt.check.errors)->msg,
            "can't use field 'v' of "));
      }
    }
  }
}

// An error in a default argument of a method is reported once.
TEST_F(TypeParamsTest, DefaultArgumentOnAnIntersectionHasOneError)
{
  TEST_ERRORS_1(
    "interface N\n"
    "  fun n()\n"
    "trait val T\n"
    "  fun f(x: U8 = P.s().f()): U8\n"
    "class val C is (T & N)\n"
    "  fun f(x: U8 = 1): U8 => x\n"
    "  fun n() => None\n"
    "primitive P\n"
    "  fun s(): (T & N val) => C\n"
    "  fun g(): U8 => s().f()\n",
    "uses itself through default arguments");
}

TEST_F(TypeParamsTest, TypeParameterAsItsOwnTypeArgument)
{
  // A type parameter can be the type argument for itself. Its constraint can
  // name another type parameter, and then that one needs a type argument with
  // which the constraint still holds.
  std::string prelude =
    "interface Format1[A]\n"
    "  fun fmt(a: A): String\n"
    "interface HasText\n"
    "  fun text(): String\n"
    "interface Makes\n"
    "  new val create()\n";

  for(const char* program : {
    "class Own[X, F: Format1[X] val]\n"
      "  fun f() => Own[U64, F]",
    "class Own[X, F: Format1[X] val]\n"
      "  fun f(t: Own[U64, F]) => None",
    "type Own[X, F: Format1[X] val] is (None | Array[Own[U64, F]])",
    "trait Own[X, F: Format1[X] val]\n"
      "  fun f(t: Own[U64, F])",
    "class Own[X, F: Format1[X] val]\n"
      "  fun f[Y]() => Own[Y, F]",
    "class Own[X, F: Format1[X] val]\n"
      "  fun f() => Own[Array[X], F]",
    "class Own[X: Any #any, F: Format1[X] val]\n"
      "  fun f() => Own[X tag, F]",
    "class Own[X, F: X]\n"
      "  fun f() => Own[U64, F]",
    "class Own[X, F: (Format1[X] val & HasText val)]\n"
      "  fun f() => Own[U64, F]"})
  {
    SCOPED_TRACE(program);
    TearDown();
    SetUp();
    TEST_ERRORS_1((prelude + program).c_str(),
      "type argument is outside its constraint");
  }

  for(const char* program : {
    "class Own[X, F: Format1[X] val]\n"
      "  fun f() => Own[X, F]",
    "type Own[X, F: Format1[X] val] is (None | Array[Own[X, F]])",
    "class Own[X, F: HasText val]\n"
      "  fun f() => Own[U64, F]",
    "class Own[X, F]\n"
      "  fun f() => Own[U64, F]",
    "class Own[X, F: X]\n"
      "  fun f() => Own[X, F]",
    "class Own[X: Format1[X] #read]\n"
      "  fun f() => Own[X]",
    "class C is HasText\n"
      "  fun text(): String => \"\"\n"
      "class Own[X: ((C iso | C val) & HasText #send)]\n"
      "  fun f() => Own[X]",
    "class Own[X, F: ((Format1[X] iso | Format1[X] val) & HasText #send)]\n"
      "  fun f() => Own[X, F]",
    "class Own[X, F: ((Format1[X] iso | Format1[X] val) & HasText #send)]\n"
      "  fun f() =>\n"
      "    iftype X <: HasText val then Own[X, F] end",
    "class Own[X: Format1[X] #any]\n"
      "  fun f(t: Own[X]) => None",
    "class Own[F: (Any val & Makes val)]\n"
      "  fun f() => Own[F]",
    "class Own[X, F: (Format1[X] val | None)]\n"
      "  fun f() => Own[X, F]",
    "class Own[X, F: Format1[X] val]\n"
      "  fun f() =>\n"
      "    iftype X <: HasText val then Own[X, F] end",
    "class Own[X, F: ((Format1[X] iso | Format1[X] val) & HasText #send)]\n"
      "  fun f() =>\n"
      "    iftype F <: HasText val then Own[X, F] end",
    "primitive Own\n"
      "  fun f[X, F: ((Format1[X] iso | Format1[X] val) & HasText #send)](\n"
      "    n: Bool): None\n"
      "  =>\n"
      "    if n then f[X, F](false) end",
    "class Own[X, F: Format1[X] val]\n"
      "  fun f() =>\n"
      "    object fun g() => Own[X, F] end"})
  {
    SCOPED_TRACE(program);
    TearDown();
    SetUp();
    TEST_COMPILE((prelude + program).c_str());
  }
}

// A type argument must fit each member of the trait's constraint. So an
// override's constraint only has to allow the capabilities that all the members
// allow.
TEST_F(TypeParamsTest, OverrideOfIntersectionConstraintWithCombinedCapability)
{
  static const struct { const char* constraint; const char* override; bool ok; }
    cases[] =
  {
    {"(T #any & Any #share)", "T #share", true},
    {"(Any #share & T #any)", "T #share", true},
    {"(T #any & Any #share)", "T #send", true},
    {"(T #any & Any val)", "T val", true},
    {"(T #share & Any #read)", "T val", true},
    {"(T #any & (U #any & Any #share))", "U #share", true},
    {"(T #any & U #any & Any #share)", "(T #share & U #share)", true},
    {"((T #any | U #any) & Any #share)", "(T #share | U #share)", true},
    {"((T #any & Any #share) | U val)", "(T #share | U val)", true},
    {"(Both #any & Any #share)", "U #share", true},
    {"(G[A] #any & Any #share)", "G[A] #share", true},
    {"(T #share & Any tag)", "T tag", true},
    {"(T #alias & Any tag)", "T tag", true},
    {"((T ref | U val) & Any #share)", "U val", true},
    {"(T #any* & Any #send*)", "T #send*", true},
    {"(T #any & #share)", "T #share", true},

    // No capability is exactly what is left.
    {"(T #any & (Any ref | Any val))", "T #read", true},
    {"(T #any & (Any iso | Any tag))", "T #send", true},
    {"(T #any & (U ref | V tag))", "T #alias", true},
    {"(T #any & (Any ref | Any val))", "(T ref | T val)", true},

    // The override's constraint is a union, and Any #share rules out T ref.
    {"((T ref | U val) & Any #share)", "(U val | V val)", true},
    {"((T ref | U val) & Any #share)", "(U val | T val)", true},
    {"((T ref | U #any) & Any #share)", "(U #share | V val)", true},
    {"((T ref | U #any) & Any #share)", "(U #share | V #share)", true},

    // C1 isn't a V, so only the choice with T is possible.
    {"((C1 #any | T #any) & V #any & Any #share)", "T #share", true},

    // The choice with C1 doesn't count, so its capability doesn't either.
    {"(T #any & (U val | C1 ref))", "T val", true},
    {"(T #any & (U #read | C1 tag))", "T #read", true},

    // A choice of types without a common capability doesn't count.
    {"((T ref | U val) & (V #read | W #send))",
      "((T ref & V ref) | (U val & (V val | W val)))", true},
    {"((V #read | W #send) & (T ref | U val))",
      "((T ref & V ref) | (U val & (V val | W val)))", true},
    {"((T ref | U val) & (V ref | W val))",
      "((T ref & V ref) | (U val & W val))", true},
    {"((T ref | T val) & (U ref | U val))",
      "((T ref & U ref) | (T val & U val))", true},
    {"((T #any | (Any box & U #share)) & Any #alias)", "T #alias", true},
    {"((T #any | (Any ref & U val)) & Any #read)", "T #read", true},
    {"((T #share | (Any box & U tag)) & Any #any)", "T #share", true},

    // No type argument fits the constraint.
    {"((C1 val | C2 val) & (C3 val | V tag))", "T val", true},

    // TU counts for each union, and not only for the first one.
    {"((TU | V val) & (TU | W val) & Any #share)", "(T val | W val)", true},

    // Nothing is left of one part of the constraint.
    {"(((T #any & U ref) | V val) & Any #share)", "V val", true},
    {"((((T ref | U ref) & V #any) | V val) & Any #share)", "V val", true},
    {"((Both ref | V val) & Any #share)", "V val", true},
    {"(Either & Any #share)", "U val", true},

    // The override's constraint is an alias.
    {"(T #any & Any val)", "TVal", true},
    {"(T #any & U #any & Any val)", "BothVal", true},
    {"((T #any & Any val) | U ref)", "Either2", true},
    {"(T #any & Any #share)", "TVal", false},

    // Each type that fits TU fits the union too.
    {"(TU & (TU | V val) & Any #share)", "T val", true},

    {"(T #any & Any #read)", "T #share", false},
    {"(T #any & Any #read)", "T box", false},
    {"(T #share & Any #read)", "T tag", false},
    {"(T #any & Any #share)", "U #share", false},
    {"(T #any & Any #share)", "(T #share & U #share)", false},
    {"((T #any | U #any) & Any #share)", "T #share", false},
    {"(T #any* & Any #send*)", "T #send", false},
    {"(T #any & (Any ref | Any val))", "T val", false},
    {"(T #any & (U val | C1 ref))", "U ref", false},
    {"(TU & (TU | V val) & Any #share)", "V val", false},
    {"((T ref | U val) & (V ref | W val))", "(T ref & V ref)", false},
    {"((T ref | U val) & Any #share)", "(T val | V val)", false},
    {"((C1 #any | T #any) & V #any & Any #share)", "C1 #share", false},
    {"((C1 #any | T #any) & V #any & Any #share)", "T val", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "trait G[X: Any #any]\n"
      "trait V\n"
      "trait W\n"
      "class C1\n"
      "class C2\n"
      "class C3\n"
      "type Both is (T & U)\n"
      "type TU is (T val & U val)\n"
      "type Either is (T ref | U val)\n"
      "type Either2 is (T val | U ref)\n"
      "type TVal is T val\n"
      "type BothVal is (T val & U val)\n"
      "trait Base\n"
      "  fun f[A: " + std::string(c.constraint) + "](): None\n"
      "class K is Base\n"
      "  fun f[A: " + std::string(c.override) + "](): None => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "type does not implement its provides list");
    }
  }
}

// A class can be used as an interface if its method's constraint allows each
// type argument that the interface's intersection allows. Sometimes only two
// members together have all the methods of the constraint's type.
TEST_F(TypeParamsTest, MethodWithCombinedCapabilityFitsAnInterface)
{
  static const struct { const char* constraint; bool ok; } cases[] =
  {
    {"T #share", true},
    {"Both #share", true},
    {"Both val", false},
    {"Other #share", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T\n"
      "  fun tag t(): None => None\n"
      "trait U\n"
      "  fun tag u(): None => None\n"
      "trait Other\n"
      "interface Both\n"
      "  fun tag t(): None\n"
      "  fun tag u(): None\n"
      "interface I\n"
      "  fun f[A: (T #any & U #any & Any #share)](): None\n"
      "class K\n"
      "  fun f[A: " + std::string(c.constraint) + "](): None => None\n"
      "primitive P\n"
      "  fun g(k: K): I => k\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }

  TearDown();
  SetUp();
  TEST_COMPILE(
    "trait T\n"
    "trait Base[C: T #any]\n"
    "  fun f[A: (C & Any #share)](): None\n"
    "class K[C: T #any] is Base[C]\n"
    "  fun f[A: T #share](): None => None\n");

  // The type argument puts an iso^ in the constraint.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "trait T\n"
    "trait V\n"
    "trait Base[C: Any #any*]\n"
    "  fun f[A: (T #any* & C)](): None\n"
    "class K is Base[V iso^]\n"
    "  fun f[A: T #send*](): None => None\n");
}

// I1 and I2 accept the same type arguments for `f`, so a case for one after the
// other can't be reached. The same goes for a specialization whose guard allows
// the same types as an earlier one.
TEST_F(TypeParamsTest, CombinedCapabilityDecidesWhatIsReachable)
{
  const char* types =
    "trait T\n"
    "trait U\n"
    "interface I1\n"
    "  fun f[A: (T #any & Any #share)](): U8\n"
    "interface I2\n"
    "  fun f[A: T #share](): U8\n";

  std::string match = std::string(types) +
    "primitive P\n"
    "  fun g(x: (I1 | I2)): U8 =>\n"
    "    match x\n"
    "    | let i: I1 => 1\n"
    "    | let i: I2 => 2\n"
    "    end\n";
  TEST_ERRORS_1(match.c_str(), "match contains unreachable cases");

  TearDown();
  SetUp();
  std::string match_else = std::string(types) +
    "primitive P\n"
    "  fun g(x: I2): U8 =>\n"
    "    match x | let i: I1 => 1 else 2 end\n";
  TEST_ERRORS_1(match_else.c_str(),
    "match is exhaustive, the else clause is unreachable");

  TearDown();
  SetUp();
  std::string as = std::string(types) +
    "primitive P\n"
    "  fun g(x: I2): U8 =>\n"
    "    try (x as I1).f[T val]() else 0 end\n";
  TEST_ERRORS_1(as.c_str(), "Cannot cast to same type");

  TearDown();
  SetUp();
  std::string guard = std::string(types) +
    "primitive P\n"
    "  fun h[A: Any #any](): U8 => 0\n"
    "  fun h[A: Any #any](): U8 iftype A <: (T #share | U ref) => 1\n"
    "  fun h[A: Any #any](): U8\n"
    "    iftype A <: ((T #any & Any #share) | U ref) => 2\n";
  TEST_ERRORS_1(guard.c_str(), "specialization is unreachable because a "
    "previous guard matches all the same types");
}

// A lambda gets its parameter types from an intersection of two interfaces if
// their constraints allow the same type arguments.
TEST_F(TypeParamsTest, LambdaForInterfacesWithEqualCombinedCapability)
{
  for(bool ok : {true, false})
  {
    std::string src =
      "trait T\n"
      "interface F1\n"
      "  fun apply[A: (T #any & Any #share)](x: U8): U8\n"
      "interface F2\n"
      "  fun apply[A: T " + std::string(ok ? "#share" : "#send") +
      "](x: U8): U8\n"
      "primitive P\n"
      "  fun h(f: (F1 & F2)) => None\n"
      "  fun g() => h({[A: T " + std::string(ok ? "#share" : "#send") +
      "](x) => x})\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "a lambda parameter must specify a type or be "
        "inferable from context");
    }
  }
}

// A type parameter with an intersection as its constraint can be a type
// argument for a constraint that allows the same types with the capabilities
// that all the members allow. The intersection can be in a union.
TEST_F(TypeParamsTest, TypeArgumentWithCombinedCapability)
{
  static const struct { const char* from; const char* to; bool ok; } cases[] =
  {
    {"((T #any & Any #share) | U ref)", "(T #share | U ref)", true},
    {"(T #share & Any tag)", "T tag", true},
    {"((T #any & Any #read) | U ref)", "(T #share | U ref)", false},
    {"(T #share & Any #send)", "T tag", false},

    // C! can be a val.
    {"(C! & U #any)", "U #alias", true},
    {"(C! & U #any)", "U tag", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "primitive P\n"
      "  fun f[A: " + std::string(c.to) + "](): None => None\n"
      "  fun g[C: T #any, A: " + std::string(c.from) + "](): None => f[A]()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
    }
  }
}

// K is an I. CI isn't one, because X isn't one of the types in I's constraint.
// ponyc must be able to show both for many members that each allow iso^.
TEST_F(TypeParamsTest, CombinedCapabilityOfManyMembersHasAnAnswer)
{
  std::string traits;
  std::string members;

  for(int i = 0; i < 10; i++)
  {
    traits += "trait T" + std::to_string(i) + "\n";
    members += "T" + std::to_string(i) + " #any* & ";
  }

  std::string src = traits +
    "trait X\n"
    "interface I\n"
    "  fun m[A: (" + members + "Any #send*)](): U8\n"
    "class CI\n"
    "  fun m[A: X #send*](): U8 => 1\n"
    "class K\n"
    "  fun m[A: T0 #send*](): U8 => 1\n"
    "primitive P\n"
    "  fun i(k: K): I => k\n"
    "  fun g[A: Any #any](): U8 => 0\n"
    "  fun g[A: Any #any](): U8 iftype A <: I ref => 1\n"
    "  fun g[A: Any #any](): U8 iftype A <: CI ref => 2\n";
  TEST_COMPILE(src.c_str());
}

// The first constraint has aliases that name the ones of the level below twice,
// so they stand for a very large type. ponyc needs each of them only once. The
// second one has many different types, and there is no answer for that.
TEST_F(TypeParamsTest, CombinedCapabilityOfVeryLargeConstraint)
{
  for(bool aliases : {true, false})
  {
    std::string types =
      "trait T\n"
      "trait E\n"
      "trait F\n";
    std::string constraint;

    if(aliases)
    {
      types +=
        "type A0 is (E val & F val)\n"
        "type B0 is (F val & E val)\n";

      for(int i = 1; i <= 40; i++)
      {
        std::string n = std::to_string(i);
        std::string below = std::to_string(i - 1);
        types += "type A" + n + " is (A" + below + " & B" + below + ")\n"
          "type B" + n + " is (B" + below + " & (A" + below + " | E val))\n";
      }

      constraint = "A40";
    } else {
      constraint = "E val";

      for(int i = 0; i < 1100; i++)
      {
        std::string n = std::to_string(i);
        types += "trait M" + n + "\n";
        constraint += " & M" + n + " val";
      }
    }

    std::string src = types +
      "interface val Base\n"
      "  fun f[A: (" + constraint + " & T #any)](): None\n"
      "class val K\n"
      "  new val create() => None\n"
      "  fun f[A: T val](): None => None\n"
      "primitive P\n"
      "  fun g[X: Any val](): U8 =>\n"
      "    iftype X <: Base then 1 else 2 end\n"
      "actor Main\n"
      "  new create(env: Env) => P.g[K]()\n";
    SCOPED_TRACE(aliases);
    TearDown();
    SetUp();

    if(aliases)
    {
      TEST_COMPILE_IR(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "cannot decide whether K val is a subtype of "
        "Base val in this iftype condition");
    }
  }
}

// The second method has an alias as its constraint that is also a part of the
// first one's. No type argument fits C1 and C2, or T and C1. An alias with such
// a member of a union, and one next to too many choices, get the same answer in
// both places.
TEST_F(TypeParamsTest, CombinedCapabilityOfAliasDoesntDependOnTheOrderOfMethods)
{
  std::string choices;
  std::string traits;

  for(int i = 0; i < 11; i++)
  {
    std::string n = std::to_string(i);
    traits += "trait Q" + n + "\n"
      "trait R" + n + "\n";
    choices += " & (Q" + n + " val | R" + n + " val)";
  }

  const std::string constraints[][2] =
  {
    {"(One & U val)", "One"},
    {"(None1" + choices + " & T val)", "None1"}
  };

  for(const auto& c : constraints)
  {
    for(bool alias_first : {true, false})
    {
      std::string src = traits +
        "trait T\n"
        "trait U\n"
        "class C1\n"
        "class C2\n"
        "class C3 is (T & U)\n"
        "type One is ((C1 val & C2 val) | C3 val)\n"
        "type None1 is (C1 val & C2 val)\n"
        "interface Base\n"
        "  fun f[A: " + c[alias_first ? 1 : 0] + "](): None\n"
        "  fun g[A: " + c[alias_first ? 0 : 1] + "](): None\n"
        "class K\n"
        "  fun f[A: T val](): None => None\n"
        "  fun g[A: T val](): None => None\n"
        "primitive P\n"
        "  fun h(k: K): Base => k\n";
      SCOPED_TRACE(c[1] + (alias_first ? " first" : " last"));
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// K[C] is a Base[C], so it has to be one for each type argument too. If not,
// the method table of K for that Base is empty, and a call through it crashes.
// For many of these type arguments, nothing fits the constraint of f in Base.
TEST_F(TypeParamsTest, GenericClassWithCombinedCapabilityFitsForEachTypeArg)
{
  static const struct { const char* base; const char* k; } constraints[] =
  {
    {"(C & Any val)", "C val"},
    {"(C & Any val)", "(U ref | C val)"},
    {"((C tag | V val) & (C box | V val))", "V val"},
    {"(C & T val & Any #share)", "T val"},
    {"(C & (C1 val | C2 val))", "(C1 val | C2 val)"}
  };

  const char* typeargs[] = {"T ref", "T val", "T iso", "C1 val", "C2 ref",
    "(T ref | T val)", "(T iso | None)", "(T val & U val)", "None", "A1",
    "(T ref, U8)", "(T val, U8)", "(U8, U8, U8)", "((T ref | T val), U8)",
    "((T iso | U val), U8)", "(((T ref | T val), U8), U8)",
    "((T val, U8) | None)", "((T ref, U8) | (T val, U8))", "{(U8): U8} ref",
    "Array[T] val", "Any ref", "TU", "(TU, U8)", "Big10"};

  for(const auto& c : constraints)
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "trait V\n"
      "class C1\n"
      "class C2 is T\n"
      "actor A1 is T\n"
      "type TU is (T val & U val)\n"
      "type Big0 is (T ref, T ref)\n";

    for(int n = 1; n <= 10; n++)
    {
      std::string below = "Big" + std::to_string(n - 1);
      src += "type Big" + std::to_string(n) + " is (" + below + ", " + below +
        ")\n";
    }

    src +=
      "interface Base[C: Any #any]\n"
      "  fun f[A: " + std::string(c.base) + "](): None\n"
      "class K[C: Any #any]\n"
      "  fun f[A: " + c.k + "](): None => None\n"
      "primitive P\n"
      "  fun g[C: Any #any](k: K[C]): Base[C] => k\n";
    size_t i = 0;

    for(const char* arg : typeargs)
    {
      src += "  fun g" + std::to_string(i++) + "(k: K[" + arg + "]): Base[" +
        arg + "] => k\n";
    }

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// With some type arguments of the class, nothing can call f. Then its types
// can't go wrong, and each K[C] is still a Base[C].
TEST_F(TypeParamsTest, GenericClassWithAMethodThatNothingCanCall)
{
  static const struct { const char* c; const char* base; const char* k; }
    methods[] =
  {
    // Another type parameter names the one that nothing fits.
    {"Any #any", "[Z: (C & Any #share), A: Z](): None",
      "[Z: (C & Any #share), A: Any #share](): None"},
    {"Any #any", "[Z: (C & T #any & Any #share), A: Z](): None",
      "[Z: T #share, A: T #share](): None"},
    // The parameter and the result.
    {"Any #any", "[A: (C & Any #share)](x: A): None",
      "[A: (C & Any #share)](x: Any tag): None"},
    {"Any #any", "[A: (C & T #any & Any #share)](x: A): None",
      "[A: T #share](x: Any tag): None"},
    // A tuple in the constraint of another type parameter.
    {"Any #any", "[Z: C, A: (Z & Any #share)](x: A): None",
      "[Z: C, A: (Z & Any #share)](x: C): None"},
    {"Any #any", "[Y: C, Z: Y, A: (Z & Any #send)](x: A): None",
      "[Y: C, Z: Y, A: (Z & Any #send)](x: C): None"},
    // Part of a constraint that no value can have, behind an alias.
    {"Any #any", "[A: ((Any #send & OrBoth[C]) | C)](x: A): None",
      "[A: ((Any #send & OrBoth[C]) | C)](x: C): None"},
    {"Any #any", "[A: (C1 val & C2 val)](x: U8): U8",
      "[A: Any #any](x: String): None"},
    // C has no constraint that rules out an iso^.
    {"Any #any*", "[A: (C & Any #any)](): None", "[A](): None"}
  };

  const char* typeargs[] = {"T ref", "T val", "T tag", "C1 iso", "None",
    "(T ref, U8)", "(T val, U8)", "(T ref | T val)"};

  for(const auto& m : methods)
  {
    std::string src =
      "trait T\n"
      "class C1\n"
      "class C2\n"
      "type OrBoth[X: Any #any] is ((T ref & C1 val) | X)\n"
      "interface Base[C: " + std::string(m.c) + "]\n"
      "  fun f" + m.base + "\n"
      "class K[C: " + m.c + "]\n"
      "  fun f" + m.k + " => None\n"
      "primitive P\n"
      "  fun g[C: " + m.c + "](k: K[C]): Base[C] => k\n";
    size_t i = 0;

    for(const char* arg : typeargs)
    {
      src += "  fun g" + std::to_string(i++) + "(k: K[" + arg + "]): Base[" +
        arg + "] => k\n";
    }

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// Nothing can call f of Base. `?` and specializations make no difference then
// either. What doesn't depend on types does.
TEST_F(TypeParamsTest, OnlyTheShapeOfAnUncallableMethodCounts)
{
  static const struct { const char* base; const char* k; bool ok; } methods[] =
  {
    {"fun f[A: (C1 val & C2 val)](): None",
      "fun f[A: (C1 val & C2 val)](): None ? => error", true},
    {"fun f[A: (C1 val & C2 val)](x: A): None iftype A <: C1 val\n"
      "  fun f[A: (C1 val & C2 val)](x: A): None",
      "fun f[A: (C1 val & C2 val)](x: U8): U8 => 0", true},

    // The compiler can't decide the guard.
    {"fun f[A: (C1 val & C2 val)](): None iftype C <: Compared ref\n"
      "  fun f[A: (C1 val & C2 val)](): None",
      "fun f[A: U8](): None => None", true},

    {"fun f[A: (C1 val & C2 val)](): None",
      "fun ref f[A: (C1 val & C2 val)](): None => None", false},
    {"fun f[A: (C1 val & C2 val)](): None",
      "fun f[A: (C1 val & C2 val)](x: U8): None => None", false},
    {"fun f[A: (C1 val & C2 val)](): None",
      "fun f[A: (C1 val & C2 val), B](): None => None", false},
    {"fun f[A: (C1 val & C2 val)](x: U8 = 0): None",
      "fun f[A: (C1 val & C2 val)](x: U8): None => None", false}
  };

  for(const auto& m : methods)
  {
    std::string src =
      "class val C1\n"
      "class val C2\n"
      "interface Compared\n"
      "  fun max[A: (Text ref & Compared ref)](): None\n"
      "interface Named\n"
      "  fun name(): U8\n"
      "class Text\n"
      "  fun max[A: Named ref](): None => None\n"
      "interface Base[C: Any #any]\n"
      "  " + std::string(m.base) + "\n"
      "class K\n"
      "  " + m.k + "\n"
      "primitive P\n"
      "  fun g(k: K): Base[Text ref] => k\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(m.ok)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// For the value of a type parameter, a part of the constraint that no value can
// have doesn't count. The type argument puts that part there.
TEST_F(TypeParamsTest, ValueCantHaveEachPartOfItsConstraint)
{
  // `view` is the viewpoint of the parameter in both methods.
  static const struct { const char* constraint; const char* param;
    const char* arg; const char* view; } methods[] =
  {
    // One element of the tuple can be a val, and the other can't.
    {"(Any val & (T #any | C))", "T val", "(T ref, U8)", ""},
    {"(Any val & OrT[C])", "T val", "(T ref, U8)", ""},
    {"((Any #send & OrBoth[C]) | C)", "C", "(T val | C1 ref)", ""},
    {"((Any #send & OrBoth[C]) | C)", "C", "(T ref, U8)", ""},
    {"((T ref & U val) | C)", "C", "C1 ref", "box->"},
    {"((T ref & U val) | C)", "C", "C1 val", "this->"},
    {"((T ref & U val) | C)", "C", "U8", "ref->"},
    {"OrBoth[C]", "C", "C1 iso", "box->"},
    {"(Any val & (T ref | C))", "C", "U8", "this->"}
  };

  for(const auto& m : methods)
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "class C1\n"
      "type OrT[X: Any #any] is (T val | X)\n"
      "type OrBoth[X: Any #any] is ((T ref & U val) | X)\n"
      "interface Base[C: Any #any]\n"
      "  fun f[A: " + std::string(m.constraint) + "](x: " + m.view + "A): U8\n"
      "class K[C: Any #any]\n"
      "  fun f[A: " + m.constraint + "](x: " + m.view + m.param +
        "): U8 => 0\n"
      "primitive P\n"
      "  fun g(k: K[" + m.arg + "]): Base[" + m.arg + "] => k\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// The value of a type parameter can only have some of the types of a union in
// its constraint. The union can be in the constraint of another type parameter,
// and an `&` can be inside it.
TEST_F(TypeParamsTest, ValueHasTheTypesLeftOfAUnionInItsConstraint)
{
  static const struct { const char* params; const char* value;
    const char* result; const char* args; } cases[] =
  {
    // D isn't a T2. Without `args`, the body isn't the result type.
    {"A: (C val | D val), X: (A & T2 val)", "X", "C val", "C val, C val"},
    {"A: (C val | D val), X: (T2 val & A)", "X", "C val", "C val, C val"},
    {"A: (D val | C val), X: (A & T2 val)", "X", "C val", "C val, C val"},
    {"A: (C val | D val), X: (A & T2 val)", "X", "(U8 | C val)",
      "C val, C val"},
    {"A: (C val | D val), B: (A | E val), X: (B & T1 val)", "X", "A",
      "C val, C val, C val"},
    {"A: (C val | D val), B: T2 val, X: (A & B)", "X", "C val",
      "C val, C val, C val"},
    {"A: (C ref | D ref | C box), X: (A & T2 #any)", "X", "C box",
      "C ref, C ref"},
    {"A: ((C val | D val) & Any #any), X: (A & T2 val)", "X", "C val",
      "C val, C val"},

    // The union is further away.
    {"A: (C val | D val), B: A, X: (B & T2 val)", "X", "C val",
      "C val, C val, C val"},
    {"A: (C val | D val), B: (A | D val), X: (B & T2 val)", "X", "C val",
      "C val, C val, C val"},
    {"A: (C val | D val), B: (A & T1 val), X: (T2 val & B)", "X", "C val",
      "C val, C val, C val"},
    {"A: (C val | D val), X: ((A | D val) & T2 val)", "X", "C val",
      "C val, C val"},
    {"A: (C val | D val), X: (OrD[A] & T2 val)", "X", "C val",
      "C val, C val"},
    {"A: OrD[C val], X: (A & T2 val)", "X", "C val", "C val, C val"},
    {"A: (C val | D val), B: (C val | E val), X: (A & B)", "X", "C val",
      "C val, C val, C val"},

    // The members of the `&` allow only a val.
    {"A: ((T1 #any & Any val) | T2 ref)", "A", "(T1 val | T2 ref)", "C val"},
    {"A: (T2 ref | (Any val & T1 #any))", "A", "(T1 val | T2 ref)", "D val"},
    {"A: ((T1 #any & (T2 #any & Any val)) | T3 ref)", "A",
      "((T1 val & T2 val) | T3 ref)", "C val"},
    {"A: ((T1 #any & AnyVal) | T2 ref)", "A", "(T1 val | T2 ref)", "C val"},
    {"A: ((T1 #any & (Any val | T2 val)) | T2 ref)", "A",
      "(T1 val | T2 ref)", "C ref"},
    {"A: ((T1 #any & Any val) | T2 ref), X: A", "X", "(T1 val | T2 ref)",
      "C val, C val"},
    {"A: ((Any val & ValOrBox) | T3 ref)", "A", "(T1 val | T2 val | T3 ref)",
      "C val"},
    {"A: ((T1 #any & Any #read) | T2 tag)", "A", "(T1 box | T2 tag)",
      "C box"},

    {"A: (C val | D val), X: (A & T1 val)", "X", "C val", NULL},
    {"A: (C val | D val | T2 val), X: (A & T2 val)", "X", "C val", NULL},
    {"A: (C ref | D ref), X: (A & T2 ref)", "X", "C val", NULL},
    {"A: (C val | D val), X: ((A & T2 val) | D val)", "X", "C val", NULL},
    {"A: ((T1 #any & Any #read) | T2 ref)", "A", "(T1 val | T2 ref)", NULL},
    {"A: ((T1 #any & Any val) | T2 ref)", "A", "(T1 ref | T2 ref)", NULL},

    // A B can be a tuple, so the compiler doesn't limit it to a val.
    {"B: Any #any, A: ((B & Any val) | T2 ref)", "A", "(B val | T2 ref)", NULL},

    {"A: ((T1 #any & (Any val | T2 box)) | T2 ref)", "A",
      "(T1 val | T2 ref)", NULL}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "trait T3\n"
      "class C is (T1 & T2)\n"
      "class D is T1\n"
      "class E is T2\n"
      "type OrD[Y: Any #any] is (Y | D val)\n"
      "type AnyVal is Any val\n"
      "type ValOrBox is (T1 val | T2 box)\n"
      "primitive P\n"
      "  fun f[" + std::string(c.params) + "](x: " + c.value + "): " +
        c.result + " => x\n"
      "primitive Q[" + c.params + "]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" +
      ((c.args != NULL) ? ("    Q[" + std::string(c.args) + "]\n") : "") +
      "    None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.args != NULL)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// No type argument fits X, because an A that is a val is a C, and neither C nor
// D is a T3. The method is still valid.
TEST_F(TypeParamsTest, ValueThatNoTypeArgumentAllowsKeepsItsTypes)
{
  const char* src =
    "trait T2\n"
    "trait T3\n"
    "class C is T2\n"
    "class D\n"
    "primitive P\n"
    "  fun f[A: (T2 box | C val), X: ((A | D val) & T3 val)](x: X): A => x\n";
  TEST_COMPILE(src);
}

// Each type parameter has the one before it twice in its constraint, so the
// bounds of the last one written out are very large.
TEST_F(TypeParamsTest, UnionsInTheConstraintsOfManyTypeParametersBoundedTime)
{
  std::string params = "A0: (C val | D val)";

  for(int i = 1; i < 40; i++)
  {
    std::string b = "A" + std::to_string(i - 1);
    params += ", A" + std::to_string(i) + ": ((" + b + " | D val) & (" + b +
      " | E val))";
  }

  std::string src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class D is T1\n"
    "class E is T1\n"
    "primitive P\n"
    "  fun f[" + params + ", X: (A39 & T2 val)](x: X): T2 val => x\n"
    "  fun g[" + params + ", X: (A39 & T2 val)](x: X): D val => x\n";
  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");

  // A long chain in which each type parameter has the one before it once. The
  // compiler uses the bounds for the first one, and the second one has too many
  // types for that.
  for(int count : {32, 80})
  {
    params = "A0: (C val | D val)";

    for(int i = 1; i < count; i++)
      params += ", A" + std::to_string(i) + ": (A" + std::to_string(i - 1) +
        " & T1 val)";

    params += ", X: (A" + std::to_string(count - 1) + " & T2 val)";
    src =
      "trait T1\n"
      "trait T2\n"
      "class C is (T1 & T2)\n"
      "class D is T1\n"
      "primitive P\n"
      "  fun f[" + params + "](x: X): " + ((count == 32) ? "C" : "T2") +
        " val => x\n"
      "  fun g[" + params + "](x: X): D val => x\n";
    SCOPED_TRACE(count);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// Method comparison uses the same union-in-constraint and
// capability-intersection narrowing rules as value checks, keeping interface
// subtyping transitive.
TEST_F(TypeParamsTest, OverrideUsesUnionAndIntersectionConstraints)
{
  // The method in the trait and the one in the class.
  static const struct { const char* super; const char* sub; } cases[] =
  {
    // Each X in the trait's method is a C val.
    {"[A: (C val | D val), X: (A & T2 val)]()",
      "[A: (C val | D val), X: (C val | E val)]()"},
    {"[A: (C val | D val), B: A, X: (B & T2 val)]()",
      "[A: (C val | D val), B: A, X: (C val | E val)]()"},
    {"[A: (C val | D val), X: (A! & T2 val)]()",
      "[A: (C val | D val), X: (C val | E val)]()"},
    {"[A: (C val | D val), X: (A & T2 val)](x: X)",
      "[A: (C val | D val), X: (A & T2 val)](x: C val)"},

    // Each A is a T1 val or a T2 ref.
    {"[A: ((T1 #any & Any val) | T2 ref)](x: A)",
      "[A: ((T1 #any & Any val) | T2 ref)](x: (T1 val | T2 ref))"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "class C is (T1 & T2)\n"
      "class D is T1\n"
      "class E is T2\n"
      "trait Base\n"
      "  fun f" + std::string(c.super) + ": None\n"
      "class K is Base\n"
      "  fun f" + c.sub + ": None => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// A method comparison inside a value check uses the same constraint rules as
// the value check itself.
TEST_F(TypeParamsTest, MethodsOfAValueUseUnionAndIntersectionConstraints)
{
  static const char* const bodies[] =
  {
    "interface Base[X: Any val]\n"
      "  fun f(x: X): None\n"
      "class K\n"
      "  fun f(x: C val): None => None\n"
      "primitive P\n"
      "  fun g[A: (C val | D val), X: (A & T2 val)](k: K): Base[X] => k\n",
    "interface Base\n"
      "  fun f(): C val\n"
      "interface K[X: Any val]\n"
      "  fun f(): X\n"
      "primitive P\n"
      "  fun g[A: (C val | D val), X: (A & T2 val)](k: K[X]): Base => k\n",
    "interface Base[X]\n"
      "  fun f(x: X): None\n"
      "class K\n"
      "  fun f(x: (T1 val | T2 ref)): None => None\n"
      "primitive P\n"
      "  fun g[A: ((T1 #any & Any val) | T2 ref)](k: K): Base[A] => k\n",
    "interface Base\n"
      "  fun f(): (T1 val | T2 ref)\n"
      "interface K[X: Any #any]\n"
      "  fun f(): X\n"
      "primitive P\n"
      "  fun g[A: ((T1 #any & Any val) | T2 ref)](k: K[A]): Base => k\n"
  };

  for(const char* body : bodies)
  {
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "class C is (T1 & T2)\n"
      "class D is T1\n" + std::string(body);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// B is a C val, because a D isn't a T2. Small's wider constraint (B | C #share)
// is still a supertype of Large's B.
TEST_F(TypeParamsTest, UnionKeepsAMemberThatOnlyFitsBecauseOfAConstraint)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class D is T1\n"
    "interface val Small\n"
    "  fun f[A: (C #any | D #any), B: (A & T2 val), X: (B | C #share)]()\n"
    "interface val Large\n"
    "  fun f[A: (C #any | D #any), B: (A & T2 val), X: B]()\n"
    "primitive P\n"
    "  fun f(x: Small): Large => x\n";
  TEST_COMPILE(src);
}

// A is a (T1 val | T3 ref), because Any val only allows a val. Small and Large
// stay compatible whether the union tuple is in the result or parameter.
TEST_F(TypeParamsTest, UnionKeepsATupleThatOnlyFitsBecauseOfAnIntersection)
{
  static const struct { const char* small; const char* large; } cases[] =
  {
    {"(x: A): (A, U8)", "(x: A): ((A, U8) | ((T1 val | T3 ref), U8))"},
    {"(x: ((A, U8) | ((T1 val | T3 ref), U8)))", "(x: (A, U8))"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T1\n"
      "trait T3\n"
      "interface val Small\n"
      "  fun f[A: ((T1 #any & Any val) | T3 ref)]" + std::string(c.small) + "\n"
      "interface val Large\n"
      "  fun f[A: ((T1 #any & Any val) | T3 ref)]" + c.large + "\n"
      "primitive P\n"
      "  fun f(x: Small): Large => x\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// An X is a D or a RotI, and T2 rules out the D, so it's a RotJ. The bound of A
// has a DivI, whose method gives a DivI with larger type arguments each time.
// The compiler stops a comparison of that with a DivJ at a limit. That can't
// change the answer for the RotI.
TEST_F(TypeParamsTest, ValueFitsWithoutTheUnionInItsConstraint)
{
  std::string types =
    "trait val T2\n"
    "class val D\n"
    "class val E\n";

  for(const char* n : {"DivI", "DivJ"})
  {
    std::string params;
    std::string args;

    for(int i = 0; i < 8; i++)
    {
      std::string a = "A" + std::to_string(i);
      std::string comma = (i > 0) ? ", " : "";
      params += comma + a + ": Any val";
      args += comma + "(" + a + ", " + a + ")";
    }

    types += "interface val " + std::string(n) + "[" + params + "]\n"
      "  fun d(): " + n + "[" + args + "]\n";
  }

  for(const char* n : {"RotI", "RotJ"})
    types += "interface val " + std::string(n) +
      "[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val]\n"
      "  fun r(): " + n + "[A1, A2, A3, A4, A0]\n";

  std::string div = "[U8, U8, U8, U8, U8, U8, U8, U8]";
  std::string rot = "[U8, U16, U32, U64, I8]";
  std::string src = types +
    "primitive P\n"
    "  fun f[A: (E | DivI" + div + "), X: (T2 & A & (D | RotI" + rot + "))]\n"
    "    (x: X): (DivJ" + div + " | RotJ" + rot + ")\n"
    "  => x\n";
  TEST_COMPILE(src.c_str());
}

// Value checks and method checks both use the union in the constraint of S, so
// Foo[Foo[(A | C)]] and Foo[Foo[C]] agree regardless of member order.
TEST_F(TypeParamsTest, OrderOfValueAndMethodChecksWithAUnionInAConstraint)
{
  const char* header =
    "trait val T1\n"
    "trait val T2\n"
    "class val C is (T1 & T2)\n"
    "class val D is T1\n"
    "class val Foo[X: Any val]\n"
    "interface val Ret[Y: Any val]\n"
    "  fun g(): Foo[Foo[Y]]\n"
    "interface val Ret2[Y: Any val]\n"
    "  fun g(): Foo[Foo[Y]]\n"
    "type ValueFirst[Y: Any val] is (Foo[Foo[Y]], Ret[Y])\n"
    "type ValueFirst2[Y: Any val] is (Foo[Foo[Y]], Ret2[Y])\n"
    "type MethodFirst[Y: Any val] is (Ret[Y], Foo[Foo[Y]])\n"
    "type MethodFirst2[Y: Any val] is (Ret2[Y], Foo[Foo[Y]])\n"
    "type UnionMethodFirst[Y: Any val] is\n"
    "  ((Ret2[Y], Any val) | (Any val, Foo[Foo[Y]]))\n"
    "type UnionValueFirst[Y: Any val] is\n"
    "  ((Any val, Foo[Foo[Y]]) | (Ret2[Y], Any val))\n";
  const struct { const char* sub; const char* super; } cases[] =
  {
    {"ValueFirst[(A | C)]", "ValueFirst2[C]"},
    {"MethodFirst[(A | C)]", "MethodFirst2[C]"},
    {"ValueFirst[C]", "ValueFirst2[(A | C)]"},
    {"MethodFirst[C]", "MethodFirst2[(A | C)]"},
    {"MethodFirst[C]", "UnionMethodFirst[(A | C)]"},
    {"MethodFirst[C]", "UnionValueFirst[(A | C)]"},
    {"MethodFirst[(A | C)]", "UnionMethodFirst[C]"},
    {"MethodFirst[(A | C)]", "UnionValueFirst[C]"}
  };

  // A primitive's methods can't have a `ref` receiver, and a class's can.
  for(const char* kind : {"class", "primitive"})
  {
    for(const auto& c : cases)
    {
      std::string src = std::string(header) + kind + " P\n"
        "  fun f[S: (C val | D val), A: (S & T2 val)](x: " + c.sub + "): " +
        c.super + " => x\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// The value is an iso or a trn, so a program can't keep it and give it away.
TEST_F(TypeParamsTest, ValueWithAUnionInItsConstraintKeepsItsAliasingRules)
{
  const char* assign = "right side must be a subtype of left side";
  const char* result = "function body isn't the result type";
  const struct { const char* params; const char* body; const char* error; }
    cases[] =
  {
    {"A: (C iso | D iso), X: (A & T2 iso)", "(x: X): C iso^ => consume x",
      NULL},
    {"A: (C iso | D iso), X: (A & T2 iso)", "(x: X): C tag => x", NULL},
    {"A: (C iso | D iso), X: (A & T2 iso)",
      "(x: X): C iso^ =>\n    let c: C iso = x\n    consume x", assign},
    {"A: (C trn | D trn), X: (A & T2 trn)", "(x: X): C trn^ => consume x",
      NULL},
    {"A: (C trn | D trn), X: (A & T2 trn)", "(x: X): C box => x", NULL},
    {"A: (C trn | D trn), X: (A & T2 trn)",
      "(x: X): C trn^ =>\n    let c: C trn = x\n    consume x", assign},
    {"A: (C iso | D iso), X: (A & T2 iso)", "(x: X!): C tag => x", NULL},
    {"A: (C iso | D iso), X: (A & T2 iso)", "(x: X!): C box => x", result},

    // The members of the `&` allow only an iso.
    {"A: ((T1 #any & Any iso) | T2 val)",
      "(x: A): (T1 iso^ | T2 val) => consume x", NULL},
    {"A: ((T1 #any & Any iso) | T2 val)",
      "(x: A): (T1 iso^ | T2 val) =>\n    let a: (T1 iso | T2 val) = x\n"
      "    consume x", assign}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "class C is (T1 & T2)\n"
      "class D is T1\n"
      "primitive P\n"
      "  fun f[" + std::string(c.params) + "]" + c.body + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

// Each value fits only because of a union in a constraint.
TEST_F(TypeParamsTest, ValueWithAUnionInItsConstraintFitsWhereverItGoes)
{
  static const char* const bodies[] =
  {
    "  fun f[A: (C val | D val), X: (A & T2 val)](x: X): C val => x\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](x: X): C val =>\n"
      "    if true then return x end\n"
      "    x\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](x: X) =>\n"
      "    let c: C val = x\n"
      "    var d: C val = c\n"
      "    d = x\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](x: X) =>\n"
      "    g(x)\n"
      "    g(where c = x)\n"
      "    this~g(x)\n"
      "  fun g(c: C val) => None\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](x: X) =>\n"
      "    [as C val: x]\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](x: X): C val =>\n"
      "    if true then x else C end\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](x: X): {(): C val} =>\n"
      "    {()(x): C val => x }\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](c: C val = P.make[X]())"
        " =>\n"
      "    None\n"
      "  fun make[Y: Any val](): Y => make[Y]()\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](x: X): {box()} =>\n"
      "    this~g(x)\n"
      "  fun g(c: C val) => None\n",
    "  fun f[A: (C ref | D ref), X: (A & T2 ref)](r: R[A, X]):\n"
      "    {box(): (X | C box)}\n"
      "  =>\n"
      "    r~ret()\n",
    "  fun f[A: (C ref | D ref), X: (A & T2 ref)](r: R[A, X]):\n"
      "    {box((X | C box))}\n"
      "  =>\n"
      "    r~arg()\n",
    "  fun f[A: (U8 | C val), X: A](x: X): U8 =>\n"
      "    1 + (iftype X <: Real[U8] val then x else 0 end)\n",
    "  fun f[A: (C val | D val), X: (A & T2 val), Y: Any val](x: X) =>\n"
      "    @thing(x)\n"
      "    @thing(iftype Y <: U8 then x else x end)\n",
    "  fun f[A: (C val | D val), X: (A & T2 val), Y: Any val](x: X, y: Y): Y\n"
      "  =>\n"
      "    iftype Y <: C val then return x end\n"
      "    y\n",

    // The compiler recovers these constructor calls.
    "  fun f[A: (C val | D val), X: (A & T2 val)](): Foo[C val] iso^ =>\n"
      "    Foo[(X | C val)]\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](): Foo[C val] iso^ =>\n"
      "    if true then return Foo[(X | C val)] end\n"
      "    Foo[C val]\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)](\n"
      "    a: Foo[C val] iso = Foo[(X | C val)]) => None\n",
    "  fun f[A: (C val | D val), X: (A & T2 val)]() =>\n"
      "    [as Foo[C val] iso: Foo[(X | C val)]]\n",

    "  fun f[A: (C val | D val), X: Any val](x: X): C val ? =>\n"
      "    iftype X <: (A & T2 val) then\n"
      "      let c: C val = x\n"
      "      c\n"
      "    else error end\n",
    "  fun f[X: Any #any](x: X): (T1 val | T2 ref) ? =>\n"
      "    iftype X <: ((T1 #any & Any val) | T2 ref) then\n"
      "      let c: (T1 val | T2 ref) = consume x\n"
      "      consume c\n"
      "    else error end\n",
    "  fun f[X: ((T1 #any & Any val) | T2 ref)](x: X): (T1 val | T2 ref) ? "
        "=>\n"
      "    iftype X <: T1 #any then\n"
      "      let c: (T1 val | T2 ref) = consume x\n"
      "      consume c\n"
      "    else error end\n"
  };

  for(const char* body : bodies)
  {
    std::string src =
      "use @thing[None](c: C val)\n"
      "trait T1\n"
      "trait T2\n"
      "class C is (T1 & T2)\n"
      "class D is T1\n"
      "class Foo[Y: Any #any]\n"
      "  new create() => None\n"
      "class R[A: (C ref | D ref), X: (A & T2 ref)]\n"
      "  fun box ret(): (this->X | C box) => C\n"
      "  fun box arg(f: (this->X | C box)) => None\n"
      "primitive P\n" + std::string(body) +
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

// DD is a Small and Small is a Large, so DD is also a Large. Therefore X can
// be DD, and bad cannot return X as CC (whether called directly or through Y).
TEST_F(TypeParamsTest, TransitiveInterfaceDoesNotRuleOutSubtypeInConstraint)
{
  const char* src =
    "trait val T1\n"
    "trait val T2\n"
    "class val C is (T1 & T2)\n"
    "class val D is T1\n"
    "class val E\n"
    "interface val Small\n"
    "  fun f[A: (C | D), X: ((C | D) & T2)](): None\n"
    "interface val Large\n"
    "  fun f[A: (C | D), X: (A & T2)](): None\n"
    "class val CC\n"
    "  fun f[A: (C | D), X: (C | D)](): None => None\n"
    "class val DD\n"
    "  fun f[A: (C | D), X: (C | E)](): None => None\n"
    "primitive P\n"
    "  fun bad[A: (CC | DD), X: (A & Large)](x: X): CC => x\n"
    "  fun step[Y: (DD & Small)](y: Y): CC => bad[DD, Y](y)\n";
  TEST_ERRORS_1(src, "function body isn't the result type");
}

// The hint has to use the same check as the assignment or FFI call.
TEST_F(TypeParamsTest, ConsumeHintForAValueWithAUnionInItsConstraint)
{
  static const struct { const char* body; const char* error; } cases[] =
  {
    {"    let c: C iso = x\n", "right side must be a subtype of left side"},
    {"    @thing(x)\n", "argument not assignable to parameter"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "use @thing[None](c: C iso)\n"
      "trait T1\n"
      "trait T2\n"
      "class C is (T1 & T2)\n"
      "class D is T1\n"
      "primitive P\n"
      "  fun f[A: (C iso | D iso), X: (A & T2 iso)](x: X) =>\n" +
      std::string(c.body);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.error);
    ASSERT_TRUE(
      first_error_has_frame("Perhaps you meant to consume this variable"));
  }
}

// In distributed_isect_sub_x, an intersection that already fits without
// type-parameter bounds still succeeds when paired with another part that
// requires the bounds.
TEST_F(TypeParamsTest, ValueWithPlainAndBoundedIntersectionsInTuple)
{
  const char* src_iface =
    "interface val I\n"
    "  fun foo(): None\n"
    "trait val E\n"
    "trait val F\n"
    "class val C is (E & F)\n"
    "  fun foo(): None => None\n"
    "class val D is (E & F)\n"
    "trait val T1\n"
    "trait val T2\n"
    "class val G is (T1 & T2)\n"
    "class val H is T1\n"
    "primitive P\n"
    "  fun f[A: (E | F), X: ((C | D) & I & A), B: (G | H), Y: (B & T2)]\n"
    "    (x: (X, Y)): (C, G)\n"
    "  => x\n";
  TEST_COMPILE(src_iface);

  TearDown();
  SetUp();

  const char* src_uninh =
    "trait val T1\n"
    "trait val T2\n"
    "class val C is (T1 & T2)\n"
    "class val D is T1\n"
    "class val E is T2\n"
    "primitive P\n"
    "  fun f[A0: (D | E), A: (A0 & T2), X: ((C | D) & T2 & A),\n"
    "    B: (C | D), Y: (B & T2)](x: (X, Y)): (C, C)\n"
    "  => x\n";
  TEST_COMPILE(src_uninh);
}

// Type arguments, specialization return types, match exhaustiveness, and `as`
// casts all use the same union-in-constraint narrowing rules as value checks.
TEST_F(TypeParamsTest, AllChecksUseAUnionInTheConstraintOfATypeParameter)
{
  static const struct { const char* code; const char* error; } cases[] =
  {
    {"class Foo[Y: (C val | E val)]\n"
      "interface I\n"
      "  fun f[A: (C val | D val), X: (A & T2 val)](): Foo[X]\n",
      NULL},
    {"trait Foo[Y: (C val | E val)]\n"
      "class K[A: (C val | D val), X: (A & T2 val)] is Foo[X]\n",
      NULL},
    {"primitive P\n"
      "  fun f[A: (C val | D val), X: (A & T2 val)](x: X) => g[X](x)\n"
      "  fun g[Y: (C val | E val)](y: Y) => None\n",
      NULL},
    {"class Q\n"
      "  fun f[A: (C val | D val), X: (A & T2 val), B: Any #any](x: X): C val"
        " => x\n"
      "  fun f[A: (C val | D val), X: (A & T2 val), B: Any #any](x: X): X\n"
      "    iftype B <: U8 => x\n",
      NULL},
    {"class Q\n"
      "  fun f[A: ((T1 #any & Any val) | T2 ref), B: Any #any](a: A):\n"
      "    (T1 val | T2 ref)\n"
      "  => consume a\n"
      "  fun f[A: ((T1 #any & Any val) | T2 ref), B: Any #any](a: A): A\n"
      "    iftype B <: U8 => consume a\n",
      NULL},

    {"primitive P\n"
      "  fun f[A: (C val | D val), X: (A & T2 val)](x: X): U8 =>\n"
      "    match x\n"
      "    | let c: C val => 1\n"
      "    else 2 end\n",
      "match is exhaustive, the else clause is unreachable"},
    {"primitive P\n"
      "  fun f[A: (C val | D val), X: (A & T2 val)](x: X): C val ? =>\n"
      "    x as C val\n",
      "Cannot cast to subtype"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "class C is (T1 & T2)\n"
      "class D is T1\n"
      "class E is T2\n" + std::string(c.code) +
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error != NULL)
    {
      TEST_ERRORS_1(src.c_str(), c.error);
    } else {
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

// The types in an `&` beside a type parameter don't count for the limit of the
// types in constraints, but the `&` has limits for its own types and for the
// choices. A check over a limit has the answer that it has without the
// constraints.
TEST_F(TypeParamsTest, UnionsInConstraintsAreUsedUpToTheLimits)
{
  static const struct
  {
    // How many traits are in the `&`, and in a union in it.
    int traits;
    int beside;

    // How many types are in the constraint of A, how many type parameters like
    // A there are, and whether the constraint is an alias.
    int in_constraint;
    int params;
    bool alias;

    bool ok;
  } cases[] =
  {
    {254, 0, 2, 1, false, true},
    {255, 0, 2, 1, false, false},
    {0, 63, 2, 1, false, true},
    {0, 64, 2, 1, false, false},
    {0, 0, 64, 1, false, true},
    {0, 0, 65, 1, false, false},
    {0, 0, 64, 1, true, true},
    {0, 0, 65, 1, true, false},
    {0, 0, 2, 7, false, true},
    {0, 0, 2, 8, false, false}
  };

  for(const auto& c : cases)
  {
    std::string types = "trait T2\n";
    std::string provides = "T2";
    std::string isect = "T2 val";

    for(int i = 0; i < c.traits; i++)
    {
      std::string s = "S" + std::to_string(i);
      types += "trait " + s + "\n";
      provides += " & " + s;
      isect += " & " + s + " val";
    }

    if(c.beside > 0)
    {
      isect += " & (T2 val";

      for(int i = 0; i < c.beside; i++)
      {
        std::string u = "B" + std::to_string(i);
        types += "trait " + u + "\n";
        isect += " | " + u + " val";
      }

      isect += ")";
    }

    types += "class C is (" + provides + ")\n";
    std::string params;

    if(c.params == 1)
    {
      std::string constraint = "(C val";

      for(int i = 1; i < c.in_constraint; i++)
      {
        std::string d = "D" + std::to_string(i);
        types += "class " + d + "\n";
        constraint += " | " + d + " val";
      }

      constraint += ")";

      if(c.alias)
      {
        types += "type All is " + constraint + "\n";
        constraint = "All";
      }

      isect += " & A0";
      params = "A0: " + constraint + ", ";
    } else {
      for(int p = 0; p < c.params; p++)
      {
        std::string constraint = "(C val";

        for(int i = 1; i < c.in_constraint; i++)
        {
          // Distinct class per parameter p and slot i so each param's union is
          // disjoint from the others.
          std::string d = "D" + std::to_string(p) + "x" + std::to_string(i);
          types += "class " + d + "\n";
          constraint += " | " + d + " val";
        }

        constraint += ")";
        std::string a = "A" + std::to_string(p);
        isect += " & " + a;
        params += a + ": " + constraint + ", ";
      }
    }

    std::string src = types +
      "primitive P\n"
      "  fun f[" + params + "X: (" + isect + ")](x: X): C val => x\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

// The constraint of each type parameter leads to an alias for many types.
TEST_F(TypeParamsTest, UnionInALargeAliasInAChainOfConstraintsBoundedTime)
{
  std::string types = "trait T1\ntrait T2\n";
  std::string provides = "T1";
  std::string big = "(C val | D val)";

  for(int i = 0; i < 300; i++)
  {
    std::string s = "S" + std::to_string(i);
    types += "trait " + s + "\n";
    provides += " & " + s;
    big += " & " + s + " val";
  }

  types += "class C is (T2 & " + provides + ")\n"
    "class D is (" + provides + ")\n"
    "type Big is (" + big + ")\n";
  std::string params = "A0: Big";

  for(int i = 1; i < 12; i++)
    params += ", A" + std::to_string(i) + ": (A" + std::to_string(i - 1) +
      " & T1 val)";

  std::string src = types +
    "primitive P\n"
    "  fun f[" + params + ", X: (A11 & T2 val)](x: X): T2 val => x\n"
    "  fun g[" + params + ", X: (A11 & T2 val)](x: X): C val => x\n";
  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

// An alias in an `&` only gets the capabilities that the `&` allows if it
// doesn't stand for too many types.
TEST_F(TypeParamsTest, ValueHasTheCapabilitiesOfAnAliasUpToALimit)
{
  for(int traits : {255, 256})
  {
    std::string types = "trait T1\ntrait T3\n";
    std::string alias = "type W is (T1 val";

    for(int i = 0; i < traits; i++)
    {
      std::string s = "S" + std::to_string(i);
      types += "trait " + s + "\n";
      alias += " | " + s + " ref";
    }

    std::string src = types + alias + ")\n"
      "primitive P\n"
      "  fun f[A: ((Any val & W) | T3 ref)](x: A): (T1 val | T3 ref) => x\n";
    SCOPED_TRACE(traits);
    TearDown();
    SetUp();

    if(traits == 255)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }

    // With a non-#any outer capability (#read), the large-alias fallback keeps
    // WB (whose members all fit #read) at 256 traits but still unfolds WT
    // (whose tag members do not fit #read).
    std::string alias_box = "type WB is (T1 val";
    std::string alias_tag = "type WT is (T1 val";

    for(int i = 0; i < traits; i++)
    {
      std::string s = "S" + std::to_string(i);
      alias_box += " | " + s + " box";
      alias_tag += " | " + s + " tag";
    }

    std::string src_box = types + alias_box + ")\n"
      "primitive P\n"
      "  fun f[B: ((Any val & WB) | T3 ref), A: (B & Any #read)](x: A):\n"
      "    (T3 ref | T1 val)\n"
      "  => x\n";
    SCOPED_TRACE(src_box);
    TearDown();
    SetUp();

    if(traits == 255)
    {
      TEST_COMPILE(src_box.c_str());
    } else {
      TEST_ERRORS_1(src_box.c_str(), "function body isn't the result type");
    }

    std::string src_tag = types + alias_tag + ")\n"
      "primitive P\n"
      "  fun f[B: ((Any val & WT) | T3 ref), A: (B & Any #read)](x: A):\n"
      "    (T3 ref | T1 val)\n"
      "  => x\n";
    SCOPED_TRACE(src_tag);
    TearDown();
    SetUp();
    TEST_COMPILE(src_tag.c_str());
  }
}

// Each alias has the one before it twice, so the last one stands for a type
// with more than a billion members.
TEST_F(TypeParamsTest, ValueWithRepeatedAliasesInAnIntersectionBoundedTime)
{
  // The second type in each alias, the member of the union in the constraint,
  // the result type, and whether the check compiles. X30 has only ref.
  static const struct
  {
    const char* second;
    const char* member;
    const char* result;
    bool ok;
  } cases[] =
  {
    {"E ref", "(T2 #any & X30)", "(T2 ref | U val)", true},
    {"E box", "(T2 #any & X30)", "(T2 ref | U val)", true},
    {"E box", "X30", "(T val | U val)", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T\n"
      "trait T2\n"
      "trait U\n"
      "trait E\n"
      "type X0 is T ref\n";

    for(int i = 1; i <= 30; i++)
    {
      std::string last = "X" + std::to_string(i - 1);
      src += "type X" + std::to_string(i) + " is (" + last + " & (" + last +
        " | " + c.second + "))\n";
    }

    src +=
      "primitive P\n"
      "  fun f[A: (" + std::string(c.member) + " | U val)](x: A):\n"
      "    " + std::string(c.result) + "\n"
      "  =>\n"
      "    x\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// A pattern can match an interface if nothing can call the method that doesn't
// fit. The compiler doesn't know that for D.
TEST_F(TypeParamsTest, MatchOnInterfaceWithAMethodThatMayBeUncallable)
{
  for(const char* method : {"(): None ? => error", "(): U8 => 0"})
  {
    std::string src =
      "trait T\n"
      "interface Base[C: Any #any]\n"
      "  fun f[A: (C & T val)](): None\n"
      "class K[C: Any #any]\n"
      "  fun f[A: (C & T val)]" + std::string(method) + "\n"
      "primitive P\n"
      "  fun g[C: Any #any, D: Any #any](x: K[C]): U8 =>\n"
      "    match x\n"
      "    | let b: Base[D] => 1\n"
      "    else 2 end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(TypeParamsTest, UncallableMethodWithNoallocInATrait)
{
  const char* src =
    "class val C1\n"
    "class val C2\n"
    "trait Base\n"
    "  fun \\noalloc\\ f[A: (C1 val & C2 val)](): None\n"
    "class K is Base\n"
    "  fun f[A: (C1 val & C2 val)](): None => None\n";
  TEST_COMPILE(src);

  TearDown();
  SetUp();
  src =
    "trait T\n"
    "trait Base\n"
    "  fun \\noalloc\\ f[A: T ref](): None\n"
    "class K is Base\n"
    "  fun f[A: T ref](): None => None\n";
  TEST_ERRORS_1(src, "type does not implement its provides list");
}

// Something can call f. So its types still count.
TEST_F(TypeParamsTest, MethodThatSomethingCanCallHasToFit)
{
  static const struct { const char* base; const char* k; } methods[] =
  {
    {"[A: (T #any & Any #share)](x: A): None",
      "[A: T #share](x: U tag): None"},
    {"[A: (T #any & Any #share)](): U8", "[A: T #share](): String"},
    {"[A: (T #any & Any #share)](): None", "[A: T #share](): None ?"},
    {"[A: T val](x: A): None", "[A: T val](x: U val): None"}
  };

  for(const auto& m : methods)
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "interface Base\n"
      "  fun f" + std::string(m.base) + "\n"
      "class K\n"
      "  fun f" + m.k + " => " +
        (strchr(m.k, '?') ? "error" : strstr(m.k, "String") ? "\"\"" : "None") +
      "\n"
      "primitive P\n"
      "  fun g(k: K): Base => k\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// The type arguments of the class limit the capabilities that B and D can have.
// That also has to work for a tuple, which has every capability that one of its
// elements has.
TEST_F(TypeParamsTest, GenericClassWithLimitedTypeParametersFitsForEachTypeArg)
{
  static const struct
  {
    const char* c;
    const char* d;
    const char* b;
    const char* base;
    const char* k;
  } constraints[] =
  {
    {"Any val", "Any #any", "Any #any", "(C & B)", "B val"},
    {"Any val", "Any #any", "T #any", "(C & B)", "B val"},
    {"Any val", "Any #any", "Any #any", "(C & D)", "D val"},
    {"Any val", "Any val", "Any #any", "((C | B) & (B & C val))", "B val"},
    {"Any val", "Any #any", "C", "(B & D)", "D val"},
    {"Any val", "Any val", "Any #any", "(D & C)", "C val"}
  };

  const char* cs[] = {"U8", "T val", "(U8, U8)", "(T val, U8)", "PairOf[U8]",
    "((T val | U val), U8)", "((U8, U8) | None)", "((T val, U8), T val)"};
  const char* ds[] = {"T val", "(T val, U8)", "((T val, U8) | T val)"};
  const char* any_ds[] = {"T ref", "((T ref | T val), U8)", "(T ref, T val)"};

  for(const auto& c : constraints)
  {
    std::string head = "[C: " + std::string(c.c) + ", D: " + c.d + "]";
    std::string src =
      "trait T\n"
      "trait U\n"
      "type PairOf[X: Any #any] is (X, X)\n"
      "interface Base" + head + "\n"
      "  fun f[B: " + c.b + ", A: " + c.base + "](): None\n"
      "class K" + head + "\n"
      "  fun f[B: " + c.b + ", A: " + c.k + "](): None => None\n"
      "primitive P\n"
      "  fun g" + head + "(k: K[C, D]): Base[C, D] => k\n";
    size_t i = 0;

    auto add = [&](const char* arg, const char* d)
    {
      std::string args = "[" + std::string(arg) + ", " + d + "]";
      src += "  fun g" + std::to_string(i++) + "(k: K" + args + "): Base" +
        args + " => k\n";
    };

    for(const char* arg : cs)
    {
      for(const char* d : ds)
        add(arg, d);

      if(std::string(c.d) == "Any #any")
      {
        for(const char* d : any_ds)
          add(arg, d);
      }
    }

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// The first elements of the tuples can be the same type, and the second ones
// can't. So no type argument fits both.
TEST_F(TypeParamsTest, CombinedCapabilityOfTuplesThatDifferInOneElement)
{
  for(bool ok : {true, false})
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "class C1\n"
      "class C2\n"
      "interface Base[C: Any #any, D: Any #any]\n"
      "  fun f[A: (C & D)](): None\n"
      "class K\n"
      "  fun f[A: U val](): None => None\n"
      "primitive P\n"
      "  fun g(k: K): Base[(T val, C1 val), (T val, " +
        std::string(ok ? "C2" : "C1") + " val)] => k\n";
    SCOPED_TRACE(ok);
    TearDown();
    SetUp();

    if(ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

// The constraints name interfaces that have methods with such constraints too.
TEST_F(TypeParamsTest, CombinedCapabilityInsideAnotherConstraint)
{
  static const struct { const char* type; const char* interface; bool ok; }
    cases[] =
  {
    {"K1", "Out", true},
    {"K2", "Out", false},
    {"R1", "R2", true},
    {"R2", "R1", true},
    {"R3", "R1", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "interface In1\n"
      "  fun p[X: (T #any & Any #share)](): None\n"
      "interface In2\n"
      "  fun p[X: T #share](): None\n"
      "interface In3\n"
      "  fun p[X: T #share](): U8\n"
      "interface Out\n"
      "  fun f[A: (In1 #any & Any #share)](): None\n"
      "class K1\n"
      "  fun f[A: (U ref | In3 #share | In2 #share)](): None => None\n"
      "class K2\n"
      "  fun f[A: (U ref | In3 #share)](): None => None\n"
      "interface R1\n"
      "  fun f[A: (R1 #any & Any #share)](): None\n"
      "interface R2\n"
      "  fun f[A: R2 #share](): None\n"
      "interface R3\n"
      "  fun f[A: R3 val](): None\n"
      "primitive P\n"
      "  fun g(x: " + std::string(c.type) + "): " + c.interface + " => x\n";
    SCOPED_TRACE(std::string(c.type) + " as " + c.interface);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

// In the iftype, C and D are only a val. So is the A that has both types.
TEST_F(TypeParamsTest, TypeArgumentWithNarrowedTypeParametersInItsBound)
{
  static const struct { const char* iftype; const char* to; bool ok; } cases[] =
  {
    {"A! <: Any val", "T val", true},
    {"A <: Any ref", "T ref", true},
    {"A <: Stringable val", "T val", true},
    {"A <: Any val", "U val", true},
    {"A <: Any val", "T ref", false},
    {"A <: Any #share", "T box", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "interface Stringable\n"
      "  fun string(): U8\n"
      "primitive P\n"
      "  fun f[A: " + std::string(c.to) + "](): None => None\n"
      "  fun g[C: T #any, D: U #read, A: (C & D)](): None =>\n"
      "    iftype " + c.iftype + " then f[A]() end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
    }
  }

  TearDown();
  SetUp();
  TEST_COMPILE(
    "trait T\n"
    "trait U\n"
    "type Both[X: Any #any, Y: Any #any] is (X & Y)\n"
    "primitive P\n"
    "  fun f[A: T val](): None => None\n"
    "  fun g[C: T #any, D: U #read, A: (Both[C, D] & Any val)](): None =>\n"
    "    f[A]()\n");
}

// Two methods with the same constraint, which K compares with two different
// ones. The order of the methods doesn't change if K is a Base.
TEST_F(TypeParamsTest, CombinedCapabilityDoesntDependOnTheOrderOfMethods)
{
  std::string traits;
  std::string many = "E val";

  for(int i = 0; i < 1100; i++)
  {
    std::string n = std::to_string(i);
    traits += "trait M" + n + "\n";
    many += " & M" + n + " val";
  }

  struct { std::string constraint; const char* one; const char* both;
    const char* error; } cases[] =
  {
    // No type argument fits.
    {"(C1 val & C2 val)", "I1 val", "(I1 val | I2 val)", NULL},
    {"(C1 #any & C2 #share)", "I1 val", "(I1 val | I2 val)", NULL},
    // Too large.
    {"(" + many + " & T #any)", "T val", "(Z val | T val)",
      "cannot decide whether K val is a subtype of Base val in this iftype "
      "condition"}
  };

  for(const auto& c : cases)
  {
    for(bool one_first : {true, false})
    {
      std::string src = traits +
        "trait T\n"
        "trait Z\n"
        "trait E\n"
        "interface val I1\n"
        "  fun tag m(): U8\n"
        "interface val I2\n"
        "  fun tag m(): Bool\n"
        "class val C1\n"
        "class val C2\n"
        "interface val Base\n"
        "  fun f[A: " + c.constraint + "](): None\n"
        "  fun g[A: " + c.constraint + "](): None\n"
        "class val K\n"
        "  new val create() => None\n"
        "  fun f[A: " + (one_first ? c.one : c.both) + "](): None => None\n"
        "  fun g[A: " + (one_first ? c.both : c.one) + "](): None => None\n"
        "primitive P\n"
        "  fun g[X: Any val](): U8 =>\n"
        "    iftype X <: Base then 1 else 2 end\n";

      if(c.error == NULL)
        src += "  fun h(k: K): Base => k\n";

      src +=
        "actor Main\n"
        "  new create(env: Env) => P.g[K]()\n";
      SCOPED_TRACE(std::string(c.both) + (one_first ? " last" : " first"));
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE_IR(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }
}

// Each alias has two unions with an alias of the level below. No alias repeats
// where a type argument has to fit both.
TEST_F(TypeParamsTest, CombinedCapabilityOfNestedUnionsBoundedTime)
{
  std::string src =
    "trait T\n"
    "trait Z\n"
    "trait Q0\n"
    "trait R0\n"
    "type A0 is (T | Q0)\n"
    "type B0 is (T | R0)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string below = std::to_string(i - 1);
    src += "trait Q" + n + "\n"
      "trait R" + n + "\n"
      "type A" + n + " is ((A" + below + " | Q" + n + ") & (B" + below +
        " | R" + n + "))\n"
      "type B" + n + " is ((B" + below + " | Q" + n + ") & (A" + below +
        " | R" + n + "))\n";
  }

  src +=
    "trait Base\n"
    "  fun f[A: (A40 #any & Any #share)](): None\n"
    "class K is Base\n"
    "  fun f[A: Z #share](): None => None\n";
  TEST_ERRORS_1(src.c_str(), "type does not implement its provides list");
}

// The members have different capabilities, and there are 512 choices from the
// unions. The override's constraint has 30 types.
TEST_F(TypeParamsTest, CombinedCapabilityOfManyChoicesBoundedTime)
{
  std::string types =
    "trait T\n"
    "  fun tag t(): None => None\n";
  std::string members;
  std::string override_types;

  for(int i = 0; i < 9; i++)
  {
    std::string n = std::to_string(i);
    types += "trait L" + n + "\n  fun tag l(): None => None\n"
      "trait R" + n + "\n  fun tag l(): None => None\n";
    members += "(L" + n + " #any | R" + n + " #any) & ";
  }

  for(int i = 0; i < 29; i++)
  {
    std::string n = std::to_string(i);
    types += "interface M" + n + "\n  fun tag m" + n + "(): None\n";
    override_types += "M" + n + " #any | ";
  }

  std::string src = types +
    "interface J\n"
    "  fun tag t(): None\n"
    "  fun tag l(): None\n"
    "trait Base\n"
    "  fun f[A: (" + members + "T #any & Any #share)](): None\n"
    "class K is Base\n"
    "  fun f[A: (" + override_types + "J #share)](): None => None\n";
  TEST_COMPILE(src.c_str());
}

// Each combination of capabilities for two members and an override. The
// override is valid exactly if it allows each capability that both members
// allow.
TEST_F(TypeParamsTest, OverrideOfIntersectionConstraintWithEachCapability)
{
  static const struct
  {
    const char* name;
    std::set<std::string> allows;
  } caps[] =
  {
    {"iso", {"iso"}},
    {"trn", {"trn"}},
    {"ref", {"ref"}},
    {"val", {"val"}},
    {"box", {"box"}},
    {"tag", {"tag"}},
    {"#read", {"ref", "val", "box"}},
    {"#send", {"iso", "val", "tag"}},
    {"#share", {"val", "tag"}},
    {"#alias", {"ref", "val", "box", "tag"}},
    {"#any", {"iso", "trn", "ref", "val", "box", "tag"}},
    {"#send*", {"iso^", "iso", "val", "tag"}},
    {"#any*", {"iso^", "trn^", "iso", "trn", "ref", "val", "box", "tag"}}
  };

  std::string src = "trait T\n";
  size_t line = 1;
  std::map<size_t, std::string> invalid;

  for(const auto& a : caps)
  {
    for(const auto& b : caps)
    {
      std::set<std::string> both;

      for(const auto& cap : a.allows)
      {
        if(b.allows.count(cap) != 0)
          both.insert(cap);
      }

      // A constraint can't be written like that.
      if(both.empty())
        continue;

      for(const auto& c : caps)
      {
        std::string i = std::to_string(line);
        std::string constraint = std::string("(T ") + a.name + " & Any " +
          b.name + ")";
        src += "trait B" + i + "\n  fun f[A: " + constraint + "](): None\n"
          "class K" + i + " is B" + i + "\n  fun f[A: T " + c.name +
          "](): None => None\n";

        if(!std::includes(c.allows.begin(), c.allows.end(), both.begin(),
          both.end()))
          invalid[line + 3] = constraint + " and T " + c.name;

        line += 4;
      }
    }
  }

  TEST_ERROR(src.c_str());

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
  {
    ASSERT_STREQ("type does not implement its provides list", e->msg);
    ASSERT_EQ((size_t)1, invalid.erase(e->line)) << "valid, but an error: line "
      << e->line;
  }

  for(const auto& i : invalid)
    ADD_FAILURE() << "accepted: " << i.second;
}

// A member of the trait's constraint is the type parameter C of the trait.
TEST_F(TypeParamsTest, OverrideOfIntersectionWithTypeParameterOfTrait)
{
  static const struct
  {
    const char* c;
    const char* constraint;
    const char* override;
    bool ok;
  } cases[] =
  {
    {"T #any", "(C & Any val)", "T val", true},
    {"T #any", "(C & Any val)", "C", true},
    {"T #any", "(C & Any val)", "C val", true},
    {"T #any", "(C & Any val)", "C tag", false},

    // No capability is exactly ref and val.
    {"(Any ref | Any val)", "(T #any & C)", "T #read", true},
    {"(Any ref | Any val)", "(T #any & C)", "T val", false},

    // If C is an iso or a trn, C! is a tag or a box, and C doesn't allow that.
    {"T #any", "(C! & Any tag)", "C", false},
    {"T #any", "(C! & Any #read)", "C", false},
    {"T #any", "(C! & Any #read)", "C!", true},

    // Here, C! can only be a val or an alias of an iso.
    {"(T val & U val)", "(C! & Any #share)", "T val", true},
    {"(T val | T iso)", "(C! & Any #share)", "T #share", true},
    {"(T val | T iso)", "(C! & Any #share)", "T val", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "trait T\n"
      "trait U\n"
      "trait Base[C: " + std::string(c.c) + "]\n"
      "  fun f[A: " + c.constraint + "](): None\n"
      "class K[C: " + c.c + "] is Base[C]\n"
      "  fun f[A: " + c.override + "](): None => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "type does not implement its provides list");
    }
  }
}

// The error shows the constraints as the program has them.
TEST_F(TypeParamsTest, OverrideOfIntersectionConstraintErrorShowsBoth)
{
  TEST_ERRORS_1(
    "trait T\n"
    "trait Base\n"
    "  fun f[A: (T #any & Any #read)](): None\n"
    "class K is Base\n"
    "  fun f[A: T #share](): None => None\n",
    "type does not implement its provides list");

  ASSERT_TRUE(first_error_has_frame("type parameter constraint T #share is "
    "not a supertype of (T #any & Any #read)"));
  ASSERT_TRUE(first_error_has_frame("no element of (T #any & Any #read) is a "
    "subtype of T #share"));
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_TypeRefValidAndConstraintError)
{
  // Generic type reference where viewpoint simplification eliminates B,
  // compiled to IR with an explicit check on the resolved default type.
  TEST_COMPILE_IR(
    "class C[A: Any val, B: String #read = B->A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[String val] = C[String val]\n"
    "    let exact: C[String val, String val] = c\n");

  // Constraint mismatch on simplified default reports a constraint error, not
  // a missing type argument.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class C[A: Any val, B: String #read = B->A]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(c: C[U8]) => None\n",
    "type argument is outside its constraint");

  // Closed type alias as earlier argument.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type ValStr is String val\n"
    "class C[A: Any val, B: String #read = B->A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[ValStr] = C[ValStr]\n"
    "    let exact: C[String val, String val] = c\n");

  // Alias constraint on B.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type StrVal is String val\n"
    "class C[A: Any #any, B: StrVal = B->A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[String ref] = C[String ref]\n"
    "    let exact: C[String ref, String val] = c\n");

  // Capability and alias modifiers clearing `^` on alias and union constraints.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class C\n"
    "class Box[T: Any #any]\n"
    "type Hat is String iso^\n"
    "type HatVal is C val^\n"
    "type HatRef is String ref^\n"
    "type HatRefAlias is HatRef!\n"
    "type Id[X: Any #any] is X\n"
    "type Bang[Y: Any #any] is Y!\n"
    "class C1[A: Any #any, B: Hat val = B->A]\n"
    "class C2[A: Any #any, B: Hat! = B->A]\n"
    "class C3[A: Any #any, B: HatRefAlias! = B->A]\n"
    "class C4[A: Any #any, B: Bang[Id[C val^]] = B->A]\n"
    "class C5[A: Any val, B: Bang[HatVal] = B->A]\n"
    "class C6[A: Any val, B: Bang[(C val^ | String val^)] = D->A, D: C #read = C val]\n"
    "class C7[A: Any val, B: Bang[Box[String val^] val] = B->A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c1: C1[String ref] = C1[String ref]\n"
    "    let e1: C1[String ref, String val] = c1\n"
    "    let c2: C2[String iso] = C2[String iso]\n"
    "    let e2: C2[String iso, String iso] = c2\n"
    "    let c3: C3[String ref] = C3[String ref]\n"
    "    let e3: C3[String ref, String ref] = c3\n"
    "    let c4: C4[C ref] = C4[C ref]\n"
    "    let e4: C4[C ref, C val] = c4\n"
    "    let c5: C5[C val] = C5[C val]\n"
    "    let e5: C5[C val, C val] = c5\n"
    "    let c6: C6[C val] = C6[C val]\n"
    "    let e6: C6[C val, C val, C val] = c6\n"
    "    let c7: C7[Box[String val^] val] = C7[Box[String val^] val]\n"
    "    let e7: C7[Box[String val^] val, Box[String val^] val] = c7\n");

  // Outer non-deferred arrow over an inner deferred arrow, and transitive
  // dependent constraint specialization (live and dead iftype branches).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface I1\n"
    "interface I2\n"
    "class MyVal\n"
    "  new create() => None\n"
    "class Box[T: Any #any]\n"
    "class K1[X: MyVal #read, B: MyVal #read = X->(B->MyVal val)]\n"
    "  new create() => None\n"
    "class K2[X: MyVal #read,\n"
    "  B: Box[(I1 val & I2 val)] #read = Box[X->(B->(I1 val & I2 val))]]\n"
    "  new create() => None\n"
    "class Trans[A: MyVal #read, B: A = A, D: B = D->MyVal val]\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun nested[X: MyVal #read]() =>\n"
    "    let a: K1[X, MyVal val] = K1[X].create()\n"
    "    let b: K2[X, Box[(I1 val & I2 val)]] = K2[X].create()\n"
    "  fun trans[X: MyVal #read]() =>\n"
    "    iftype X <: MyVal val then\n"
    "      let t: Trans[X, MyVal val, MyVal val] = Trans[X].create()\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.nested[MyVal ref]()\n"
    "    P.trans[MyVal val]()\n"
    "    P.trans[MyVal ref]()\n");

  // Non-dangling default containing a deferred alias reference (valid and
  // dangling).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type IsoStr[A: Any iso, B: String #read = B->String val] is String iso\n"
    "class K[A: Any iso, D: Any #any = IsoStr[A]!]\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: K[String iso] = K[String iso].create()\n"
    "    let exact: K[String iso, String tag] = k\n");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "type IsoStr[A: Any iso, B: String #read = B->String val] is String iso\n"
    "class K[A: Any iso, D: Any #any = IsoStr[A]!]\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: K[String iso] = K[String iso].create()\n"
    "    let bad: K[String iso, String iso] = k\n",
    "right side must be a subtype of left side");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type BadInner[A: Any #any, B: String #read = B->A] is B\n"
    "class K[A: Any #any, D: Any #any = BadInner[A]]\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    K[String ref].create()\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Zero-written-arg deferred default and non-dangling prefix default followed
  // by a deferred default.
  TearDown();
  SetUp();
  opt.check_tree = true;
  TEST_COMPILE_IR(
    "class C[B: String #read = B->String val]\n"
    "class P[A: Any val = String val, B: String #read = B->A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let ec: C[String val] = c\n"
    "    let p: P = P\n"
    "    let ep: P[String val, String val] = p\n");

  // Deferred default followed by a parameter with no default.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class C[A: Any val, B: String #read = B->A, D: Any val]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(c: C[String val]) => None\n",
    "not enough type arguments");

  // Dependent constraints on later type parameters specialize against earlier
  // type arguments (`B: A = B->String ref` and `B: A = B->A`).
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "class C1[A: String #read, B: A = B->String ref]\n"
    "class C2[A: String #read, B: A = B->A]\n"
    "type Alias1[A: String #read, B: A = B->String ref] is B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c1: C1[String val] = C1[String val]\n"
    "    let e1: C1[String val, String val] = c1\n"
    "    let c2: C2[String ref] = C2[String ref]\n"
    "    let e2: C2[String ref, String ref] = c2\n"
    "    let a1: Alias1[String val] = \"ok\"\n"
    "    let ea1: String val = a1\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class C1[A: String #read, B: A = B->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f[T: String #read](c: C1[T]) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Later-sibling arrow-left defaults and transitive later-sibling constraints.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "class C1[A: Any #any, B: String #read = D->A, D: String val = String val]\n"
    "class C2[A: Any #any, B: String #read = D->A, D: E = String val, E: String val = String val]\n"
    "class C3[A: Any #any, B: D = B->A, D: String val = String val]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c1: C1[String ref] = C1[String ref]\n"
    "    let e1: C1[String ref, String val, String val] = c1\n"
    "    let c2: C2[String ref] = C2[String ref]\n"
    "    let e2: C2[String ref, String val, String val, String val] = c2\n"
    "    let c3: C3[String ref] = C3[String ref]\n"
    "    let e3: C3[String ref, String val, String val] = c3\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class C[A: Any #any, B: String #read = D->A, D: String #read = String val]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(c: C[String ref]) => None\n",
    "not enough type arguments",
    "default refers to type parameter D");

  // Forward-declared generic class after Main.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[String val] = C[String val]\n"
    "class C[A: Any val, B: String #read = B->A]\n");

  // Deferred default inside another type parameter constraint and
  // forward-declared D.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class K[X: C[String val]]\n"
    "class UseD[T: D[C[String val] val]]\n"
    "class D[X: C[String val] val, Y: X = Y->C[String val] val]\n"
    "class C[A: Any val, B: String #read = B->A]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Forward-referencing sibling constraint.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type ValRec is (None | Box[ValRec] val)\n"
    "type H[P: Any #any, Q: String #read = Q->String val] is Box[P] val\n"
    "class D[A: Any val, B: String #read = B->String val]\n"
    "type C[A: B, E: D[A], B: H[ValRec]] is E\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Default referencing an enclosing type parameter on the arrow RHS (called
  // from inside Outer so E is not substituted before default resolution).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "class Outer[E: String val]\n"
    "  fun f[B: String #read = B->(E->String ref)](): Box[B] => Box[B]\n"
    "  fun g(): Box[String val] => f()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[String val] = Outer[String val].g()\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "class OuterBad[E: String #read]\n"
    "  fun f[B: String #read = B->(E->String ref)](): Box[B] => Box[B]\n"
    "  fun g() => f()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Renaming alias default eliminates unused later parameter after
  // normalization.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "type Pick[X: Any #any, Y: Any #any] is X\n"
    "class C[A: Any val, B: String #read = Pick[A, B]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[String val] = C[String val]\n"
    "    let exact: C[String val, String val] = c\n");

  // Nested viewpoint `A->(B->A)` and alias-typed default `Id[B->A]`.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type Id[X: Any #any] is X\n"
    "class C[A: String val, B: String #read = A->(B->A)]\n"
    "type MyAlias[A: Any val, B: String #read = Id[B->A]] is B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[String val] = C[String val]\n"
    "    let s: MyAlias[String val] = \"ok\"\n"
    "    let es: String val = s\n");

  // Trait inheritance with viewpoint-simplified default.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "trait T[A: Any val, B: String #read = B->A]\n"
    "class K is T[String val]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: K = K\n"
    "    let t: T[String val, String val] = k\n");

  // `this->String val` inside `fun box` simplifies, while `this->String ref`
  // stays dangling.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "class C[A: Any #any, B: String #read = B->A]\n"
    "primitive P\n"
    "  fun box f(): C[this->String val] => C[this->String val]\n"
    "class Foo\n"
    "  fun box g(): C[this->String val] => C[this->String val]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: C[String val, String val] = P.f()\n"
    "    let b: C[String val, String val] = Foo.g()\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class C[A: Any #any, B: String #read = B->A]\n"
    "class Foo\n"
    "  fun box f(): C[this->String ref] => C[this->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Object literal and lambda catch-up passes preserve capabilities and
  // modifiers on nested deferred aliases.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "type ValStr is String val\n"
    "class C[A: Any val, B: String #read = B->A]\n"
    "type MyWrap[A: Any val, B: String #read = B->A] is C[A, B]\n"
    "type RefStr[A: Any val, B: String #read = B->A] is String ref\n"
    "type IsoStr[A: Any val, B: String #read = B->A] is String iso\n"
    "class CapWrap[X: Any #any, Y: Any #any = X val]\n"
    "  new create() => None\n"
    "class ModWrap[X: Any #any, Y: Any #any = X!]\n"
    "  new create() => None\n"
    "interface I\n"
    "  fun f(): C[ValStr]\n"
    "  fun g(): MyWrap[ValStr]\n"
    "  fun h(): CapWrap[RefStr[String val], String val]\n"
    "  fun m(): ModWrap[IsoStr[String val], String tag]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: I val = object is I\n"
    "      fun f(): C[ValStr] => C[ValStr]\n"
    "      fun g(): MyWrap[ValStr] => C[ValStr]\n"
    "      fun h(): CapWrap[RefStr[String val]] => CapWrap[RefStr[String val]]\n"
    "      fun m(): ModWrap[IsoStr[String val]] => ModWrap[IsoStr[String val]]\n"
    "    end\n"
    "    let lam = {(): ModWrap[IsoStr[String val], String tag] =>\n"
    "      ModWrap[IsoStr[String val]]\n"
    "    }\n"
    "    let o2 = object\n"
    "      fun foo[X: {(MyWrap[ValStr])} val,\n"
    "        Y: {(MyWrap[ValStr])} val](x: X, y: Y) =>\n"
    "        None\n"
    "    end\n"
    "    o2.foo({(x: C[String val, String val]) => None},\n"
    "      {(x: C[String val, String val]) => None})\n");

  // Object literal iftype with a nested deferred default that depends on a
  // sibling narrowing in the same tuple condition.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class C[A: Any #any, B: String #read = B->A]\n"
    "type Two[X: Any #any, Y: Any #any] is (X, Y)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun f[T: String #read, U: Any #any]() =>\n"
    "        iftype (T, U) <: Two[String val, C[T->String ref]] then None end\n"
    "    end\n");

  // Capability on a default derived from a deferred alias must not drop in
  // object literals.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "type RefStr[A: Any val, B: String #read = B->A] is String ref\n"
    "class Wrap[X: Any #any, Y: Any #any = X val]\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun f(w: Wrap[RefStr[String val], String ref]): Wrap[RefStr[String val]] => w\n"
    "    end\n",
    "function body isn't the result type");

  // Cross-package private type inside a viewpoint-simplified default,
  // instantiated from both the defining package and an importing package.
  TearDown();
  SetUp();
  add_module("other",
    "class _Secret\n"
    "  new create() => None\n"
    "class Boxed[A: Any val, B: _Secret #read = B->A]\n"
    "  new create() => None\n"
    "class Boxed2[A: U8, B: _Secret #read = B->(A->_Secret val)]\n"
    "  new create() => None\n"
    "primitive Maker\n"
    "  fun make(): Boxed[_Secret val] => Boxed[_Secret val]\n");
  TEST_COMPILE(
    "use \"other\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b = Maker.make()\n"
    "    let b2: Boxed2[U8] = Boxed2[U8]\n");
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_ChainedAndNested)
{
  // Chained defaults: D = B and D = D->B.
  TEST_COMPILE_IR(
    "class C1[A: Any val, B: String #read = B->A, D: String #read = B]\n"
    "class C2[A: Any val, B: String #read = B->A, D: String #read = D->B]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c1: C1[String val] = C1[String val]\n"
    "    let e1: C1[String val, String val, String val] = c1\n"
    "    let c2: C2[String val] = C2[String val]\n"
    "    let e2: C2[String val, String val, String val] = c2\n");

  // Deeply nested waiting generics across a multi-pass chain (must complete
  // linearly).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface Base\n"
    "  new val create()\n"
    "class val N[A: Base val, B: Base #read = B->A] is Base\n"
    "  new val create() => None\n"
    "class val S0[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T1 is S0[String val] val\n"
    "class val S1[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T2 is S1[T1] val\n"
    "class val S2[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T3 is S2[T2] val\n"
    "class val S3[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T4 is S3[T3] val\n"
    "class val S4[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T5 is S4[T4] val\n"
    "class val S5[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T6 is S5[T5] val\n"
    "class val S6[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T7 is S6[T6] val\n"
    "class val S7[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T8 is S7[T7] val\n"
    "class val S8[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T9 is S8[T8] val\n"
    "class val S9[A: Any #any, B: String #read = B->String val] is Base\n"
    "  new val create() => None\n"
    "type T10 is S9[T9] val\n"
    "class Trigger\n"
    "  fun f(x: N[N[N[N[N[N[N[N[T10] val] val] val] val] val] val] val] val) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Nested Outer[Inner[ValStr]] and forward-declared Outer with nested alias.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type ValStr is String val\n"
    "class Inner[A: Any val, B: String #read = B->A]\n"
    "class Outer[A: Any #any, B: String #read = B->String val]\n"
    "type MyAlias[A: Any val, B: String #read = B->A] is B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: Outer[Inner[ValStr]] = Outer[Inner[ValStr]]\n"
    "    let f: FwdOuter[ValStr] = FwdOuter[ValStr]\n"
    "class FwdOuter[A: Any val, B: String #read = B->MyAlias[ValStr]]\n");

  // Strict left-to-right error order: Y fails before Z.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Outer[X: Any #any, Y: String #read = Y->X, Z: String #read = Z->X]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(o: Outer[String ref]) => None\n",
    "not enough type arguments",
    "default refers to type parameter Y");
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_AliasesAndRecursion)
{
  // Non-recursive alias and reverse declaration-ordered alias chain.
  TEST_COMPILE_IR(
    "type ValStr is String val\n"
    "type MyAlias[A: Any val, B: String #read = B->A] is B\n"
    "type Alias3 is MyAlias[Alias2]\n"
    "type Alias2 is MyAlias[Alias1]\n"
    "type Alias1 is MyAlias[ValStr]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: Alias3 = \"ok\"\n"
    "    let exact: String val = s\n");

  // DAG-shaped alias chain completes linearly without exponential blowup.
  TearDown();
  SetUp();
  {
    std::string src =
      "interface DagIfc\n"
      "  new create()\n"
      "class Pair[X: Any val, Y: Any val] is DagIfc\n"
      "  new create() => None\n"
      "type D0 is String val\n";

    for(int i = 1; i <= 25; i++)
    {
      std::string prev = "D" + std::to_string(i - 1);
      src += "type D" + std::to_string(i) + " is Pair[" + prev + ", " + prev +
        "] val\n";
    }

    src +=
      "type Pick[A: Any val, B: DagIfc #read = B->A] is B\n"
      "type Top is Pick[D25]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TEST_COMPILE(src.c_str());
  }

  // Deep parameterized diamond alias DAG completes without exponential
  // unfolding.
  {
    TearDown();
    SetUp();
    std::string src =
      "class Holder[A: Any #any, B: String #read = B->A]\n"
      "type P18[X: String val] is (X | Holder[X->String ref])\n";

    for(int i = 17; i >= 0; i--)
    {
      src += "type P" + std::to_string(i) + "[X: String val] is (P" +
        std::to_string(i + 1) + "[X] | P" + std::to_string(i + 1) + "[X])\n";
    }

    src +=
      "class Use[A: Any #any, B: (P0[String val] & String val) = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(u: Use[String ref]) =>\n"
      "    let exact: Use[String ref, String val] = u\n"
      "    None\n";
    TEST_COMPILE(src.c_str());
  }

  // Renaming alias whose body renames its deferred default slot `B`.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "type PickSecond[A: Any #any, B: String #read = B->A] is B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: PickSecond[String val] = \"ok\"\n"
    "    let exact: String val = s\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type PickSecond[A: Any #any, B: String #read = B->A] is B\n"
    "type Bad is PickSecond[String ref]\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Deferred modifier on an alias whose body holds a deferred default waiting
  // on a recursive alias preserves `!` and alias intersection prechecks.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "class C\n"
    "class Box[T: Any #any]\n"
    "type Rec is (String val | Box[Rec] val)\n"
    "type Wrap[A: Any #any, B: (Rec & String #read) = B->String ref] is A\n"
    "type Mid is (Wrap[C iso] | Rec)\n"
    "type AliasedMid is Mid!\n"
    "type First[A: Any #any, B: Any #any] is A\n"
    "class FirstC[A: Any val, B: String #read = First[B->A, A]]\n"
    "type UseFirst is FirstC[String val]\n"
    "type Maker[A: Any val, B: String #read = B->A] is {(): B}\n"
    "type UseMaker is Maker[String val]\n"
    "type MakerP[A: Any val, B: String #read = B->A] is {[T: Any val](T): B}\n"
    "type UseMakerP is MakerP[String val]\n"
    "type MakerBox[A: Any val, B: String #read = B->A] is Box[{(): B}]\n"
    "type UseMakerBox is MakerBox[String val]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(x: AliasedMid, u: UseFirst, m: UseMaker, mp: UseMakerP,\n"
    "    mb: UseMakerBox)\n"
    "  =>\n"
    "    let y: (C tag | Rec) = x\n"
    "    let eu: FirstC[String val, String val] = u\n"
    "    None\n");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class C\n"
    "class Box[T: Any #any]\n"
    "type Rec is (String val | Box[Rec] val)\n"
    "type Wrap[A: Any #any, B: (Rec & String #read) = B->String ref] is A\n"
    "type Mid is (Wrap[C iso] | Rec)\n"
    "type AliasedMid is Mid!\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(x: AliasedMid) =>\n"
    "    let y: (C iso | Rec) = consume x\n",
    "right side must be a subtype of left side");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class C\n"
    "class Box[T: Any #any]\n"
    "type Both[A: Any #any, B: Any #any] is (A & B)\n"
    "type AliasOf[Y: Any #any] is Y!\n"
    "type Rec is (String val | Box[Rec] val)\n"
    "type W[A: Any #any, B: (Rec & String #read) = B->String ref] is A\n"
    "type Bad[X: Any #any] is (AliasOf[X->Both[C, C]] | W[U8])\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(x: Bad[C box]) => None\n",
    "C box is a class, so it can't be a member of an intersection type");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class C\n"
    "class Box[T: Any #any]\n"
    "type Both[A: Any #any, B: Any #any] is (A & B)\n"
    "type AliasOf[Y: Any #any] is Y!\n"
    "type Rec is (String val | Box[Rec] val)\n"
    "type W[A: Any #any, B: (Rec & String #read) = B->String ref] is A\n"
    "type Bad[X: Any #any] is (Box[AliasOf[X->Both[C, C]]] | W[U8])\n"
    "type Ok[X: Any #any] is (Bad[X], U8)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f[T: Any #any, U: Any #any]() =>\n"
    "    iftype (T, U) <: Ok[C box] then None end\n",
    "C box is a class, so it can't be a member of an intersection type");

  // Alias-lambda interface (valid and dangling error) and non-generic lambda
  // interface.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type ValStr is String val\n"
    "class C[A: Any val, B: String #read = B->A]\n"
    "type MyFn[T: Any #any] is {(C[ValStr]): T} val\n"
    "type H[A: Any val, B: String #read = B->A] is B\n"
    "type Early is {(): H[String val]} val\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class C[A: Any #any, B: String #read = B->A]\n"
    "type BadFn[T: Any #any] is {(C[String ref]): T} val\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Recursive aliases with deferred defaults, mutual recursion, renaming
  // aliases, deferred modifiers, and `Rec!` / `Rec^`.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "class Box[T: Any #any]\n"
    "type ValStr is String val\n"
    "type StrVal is String val\n"
    "type ValRec is (None | Box[ValRec] val)\n"
    "type Rec1[A: Any val, B: StrVal = B->String ref] is (None | Box[Rec1[A]] val)\n"
    "type Rec2[A: Any #any, B: String ref = B->String ref] is (None | Box[Rec2[A]])\n"
    "type H[A: Any #any, B: U8 = B->U8] is Box[B] val\n"
    "type AcycRec is (None | H[AcycRec])\n"
    "type BaseRec is (Box[BaseRec] | H[BaseRec])\n"
    "type GenRec[X: Any #any] is (None | Box[GenRec[X]] | H[GenRec[X]])\n"
    "type MutR[A: Any val, B: String #read = B->String val] is (None | Box[MutS[A]])\n"
    "type MutS[A: Any val, B: String #read = B->String val] is (None | Box[MutR[A]])\n"
    "type PickB[A: Any #any, B: String #read = B->String val] is A\n"
    "type RenRec[X: Any #any] is (None | Box[RenRec[PickB[X]]])\n"
    "type ModRec[X: Any #any] is (None | Box[ModRec[PickB[X!]]])\n"
    "type BangUse is Rec1[ValStr]!\n"
    "type HatUse is Rec1[ValStr]^\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Rec1[ValStr] = None\n"
    "    let b: Rec2[ValRec] = None\n"
    "    let c: AcycRec = None\n"
    "    let d: GenRec[U8] = None\n"
    "    let e: MutR[ValStr] = None\n"
    "    let f: RenRec[U8] = None\n"
    "    let g: ModRec[U8] = None\n"
    "    let h: BangUse = None\n"
    "    let i: HatUse = None\n");

  // Negative expansive renaming alias.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class Box[T: Any #any]\n"
    "type PickB[A: Any #any, B: String #read = B->String val] is A\n"
    "type BadRen[X: Any #any] is (None | Box[BadRen[PickB[Box[X]]]])\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "type alias 'BadRen' can't be infinitely recursive: its type arguments "
    "grow at each level of the recursion");

  // Modified-alias constraint (`Bang[X]!` intersected with `None val`).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type Rec is (None | Box[Rec])\n"
    "type Bang[X: Any #any] is X!\n"
    "type D[X: Any #any, Y: Any #any = Bang[X]!] is Y\n"
    "type C[A: Any #any, B: (D[Rec] & None val) = B->A] is B\n"
    "type Use is C[None]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: Use = None\n");

  // Outer deferred alias depending on a waiting inner deferred alias (direct,
  // indirect through Wrap, and wrapped in a nominal `Box[Y->X]` in a cycle).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type Use1 is Outer[Inner[U8]]\n"
    "type Use2 is Outer[Wrap[U8]]\n"
    "type Wrap[X: Any #any] is Inner[X]\n"
    "type Rec is (U8 | Box[Inner[U8]] val | D[U8])\n"
    "type Inner[A: Any #any, B: (Rec & String #read) = B->String ref] is String val\n"
    "type Outer[A: Any #any, B: String #read = B->A] is Box[B] val\n"
    "type D[A: Any #any, B: String #read = B->String val] is String val\n"
    "type Rec2[X: Any #any] is (None | Box[Rec2[X]])\n"
    "type Mid[X: Any val, Y: (None | Box[Rec2[U8]] val) = Y->X] is Y\n"
    "type NomWrap[X: Any #any, Y: Any ref = Box[Y->X]] is (None | Y)\n"
    "type CycleA is (Mid[None] | Box[CycleB] ref)\n"
    "type CycleB is NomWrap[CycleA]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Capability on a trailing default (`Z = X val`) must not drop when `X` is a
  // deferred alias waiting on a recursive constraint.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class Mut\n"
    "  fun ref mutate() => None\n"
    "class Box[T: Any #any]\n"
    "type Rec is (Box[Rec] val | D[U8])\n"
    "type D[A: Any #any, B: String #read = B->String val] is String val\n"
    "type RefMut[A: Any #any, B: (Rec & String #read) = B->String ref] is Mut ref\n"
    "type Outer[X: Any #any, Y: String #read = Y->String val, Z: Any #any = X val] is Z\n"
    "type Use is Outer[RefMut[U8]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m: Use = recover val Mut end\n"
    "    m.mutate()\n",
    "receiver type is not a subtype of target type");

  // Renaming wrapper over a deferred alias must preserve waiting behavior.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type Rec is (Box[C[U8]] val | Wrap[D[U8]])\n"
    "type Pick[A: Any #any, B: (Rec & String #read) = B->String ref] is A\n"
    "type Wrap[T: Any #any] is Pick[T]\n"
    "type C[A: Any #any, B: (Rec & String #read) = B->String ref] is B\n"
    "type D[A: Any #any, B: String #read = B->String val] is String ref\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_SiblingAndSoundness)
{
  // Sibling deferred alias waiting inside recursive union (valid).
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type Rec is (Box[C[U8]] val | D[U8])\n"
    "type C[A: Any #any, B: (Rec & String #read) = B->String ref] is Box[B] val\n"
    "type D[A: Any #any, B: String #read = B->String val] is String val\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Sibling soundness rejection when D resolves to String ref.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type Rec is (Box[C[U8]] val | D[U8])\n"
    "type C[A: Any #any, B: (Rec & String #read) = B->String ref] is Box[B] val\n"
    "type D[A: Any #any, B: String #read = B->String val] is String ref\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Waiting parameter inside a nominal type argument of a constraint does not
  // block resolution.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "interface val SelfIfc[T: Any #any]\n"
    "  new val create()\n"
    "class val SelfImpl\n"
    "  new val create() => None\n"
    "type Rec is (U8 | C[U8, U8] | D[U8])\n"
    "type C[X: Rec, A: Any #any, B: SelfIfc[X] val = B->SelfImpl ref] is Box[B] val\n"
    "type D[A: Any #any, B: String #read = B->String val] is Box[B] val\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Argument-substituted chained alias `Id[D[U8]]` / `Wrap[D[U8]]`.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type Id[T: Any #any] is T\n"
    "type Wrap[T: Any #any] is Id[T]\n"
    "type Rec is (Box[C[U8]] val | Wrap[D[U8]])\n"
    "type C[A: Any #any, B: (Rec & String #read) = B->String ref] is Box[B] val\n"
    "type D[A: Any #any, B: String #read = B->String val] is String val\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Modified union alias containing a waiting deferred alias is rejected as
  // dangling.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type Alias4[T: Any #any] is (String iso^ | T)\n"
    "type Alias5[T: Any #any] is Alias4[T]!\n"
    "type Rec is (Box[C[U8]] val | Alias5[D[U8]])\n"
    "type C[A: Any #any, B: (Rec & String #read) = B->String ref] is B\n"
    "type D[A: Any #any, B: String #read = B->String val] is String ref\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Nested same-definition recursive wrapper over a waiting deferred alias.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type RecWrap[T: Any #any] is (Box[RecWrap[T]] val | T)\n"
    "type Rec is (Box[C[U8]] val | D[U8])\n"
    "type C[A: Any #any, B: (RecWrap[RecWrap[D[U8]]] & String #read) = B->String ref] is B\n"
    "type D[A: Any #any, B: String #read = B->String val] is String ref\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Alias-cleared `^` constraints produce dangling-default errors without
  // spurious constraint errors.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type Hat is String iso^\n"
    "type Wrap[X: Any #any*] is (X! | X ref)\n"
    "type C[A: Any #any, B: (Wrap[Hat] & String #any) = B->A] is B\n"
    "type U is C[String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type Rec is (None | Box[Rec])\n"
    "type Wrap[X: Any #any*] is (X val | X ref)\n"
    "type C[A: Any #any, B: (Wrap[Rec^] & String #read) = B->A] is B\n"
    "type U is C[String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Cyclic deferred alias in a recursive union is rejected as dangling.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type Rec is (Box[U8] | D[U8])\n"
    "type D[A: Any #any, B: (Rec & String #read) = B->String ref] is B\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_IllegalExpansiveAliasesNoHang)
{
  struct IllegalCase
  {
    const char* src;
    const char* error;
  };

  const IllegalCase cases[] = {
    // Forward-declared expansive alias in a capset constraint.
    {
      "class Box[T: Any #any]\n"
      "type C[A: Any #any, B: A #read = B->String ref] is B\n"
      "type U is C[Grow[U8]]\n"
      "type Grow[X: Any #any] is Grow[Box[X]]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    // Expansive alias passed in an earlier typearg to a dependent constraint
    // (both directly and while waiting on a recursive alias).
    {
      "type Use[A: Any #any, B: A = B->String ref] is B\n"
      "type Trigger is Use[Grow[String ref]]\n"
      "type Grow[X: Any ref] is Grow[Array[X] ref]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    {
      "class C\n"
      "type Rec is (C ref | Array[Rec] ref)\n"
      "type RefDefault[A: Any ref, X: Any ref, B: Any ref = B->A,\n"
      "  D: Any #any = Grow[Array[X] ref]] is D\n"
      "type Grow[X: Any ref] is RefDefault[Rec, X]\n"
      "type Use[A: Any #any, B: A = B->String ref] is B\n"
      "type Trigger is Use[Grow[C ref]]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    // Expansive alias in union and intersection defaults.
    {
      "class Box[T: Any #any]\n"
      "type C[A: Any, B: String #read = (A | B->String val)] is B\n"
      "type U is C[Grow[U8]]\n"
      "type Grow[X: Any] is Grow[Box[X]]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    {
      "class Box[T: Any #any]\n"
      "type C[A: Any, B: String #read = (A & B->String val)] is B\n"
      "type U is C[Grow[U8]]\n"
      "type Grow[X: Any] is Grow[Box[X]]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    // Expansive or cyclic alias used as a type parameter constraint.
    {
      "class Box[T: Any #any]\n"
      "type Grow[X: Any] is Grow[Box[X]]\n"
      "type C[A: Any, B: Grow[U8] = B->A] is Box[B]\n"
      "type Use is C[String val]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    {
      "class Box[T: Any #any]\n"
      "type Grow[X: Any] is Grow[Box[X]]\n"
      "type Wrap is (U8 | Grow[U8])\n"
      "type C[A: Any, B: Wrap = B->A] is Box[B]\n"
      "type Use is C[String val]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    {
      "class Box[T: Any #any]\n"
      "type Bad is Bad\n"
      "type C[A: Any, B: Bad = B->A] is Box[B]\n"
      "type Use is C[String val]\n",
      "type alias 'Bad' can't be infinitely recursive"
    },

    // Forward-declared expansive alias reached through a lambda interface.
    {
      "class Box[T: Any #any]\n"
      "type Early is {(): Grow[U8]} val\n"
      "type C1[A: Any, B: String #read = B->A] is B\n"
      "type Trigger is C1[Early]\n"
      "type Boom is C1[Grow[U8]]\n"
      "type Grow[X: Any] is Grow[Box[X]]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    // Chained and union expansive aliases hidden behind deferred defaults.
    {
      "type Helper[A: Any val, B: Any #read = Bad->A] is B\n"
      "type Bad is Helper[U8]\n",
      "type alias 'Bad' can't be infinitely recursive"
    },

    {
      "class Box[T: Any #any]\n"
      "type H[A: Any, B: String #read = B->A] is A\n"
      "type Grow[X: Any] is H[Grow[Box[X]] val]\n"
      "type C[A: Any, B: String #read = B->A] is B\n"
      "type U is C[Grow[U8]]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    {
      "class Box[T: Any #any]\n"
      "type H[A: Any, B: String #read = B->A] is A\n"
      "type Grow[X: Any] is (None | H[Grow[Box[X]]])\n"
      "type C[A: Any, B: String #read = B->A] is B\n"
      "type U is C[Grow[U8]]\n",
      "type alias 'Grow' can't be infinitely recursive"
    },

    // Alias-only cycles hidden behind deferred defaults.
    {
      "type H[A: Any, B: String #read = B->A] is A\n"
      "type Bad is H[Bad]\n",
      "type alias 'Bad' can't be infinitely recursive"
    },

    {
      "type H[A: Any, B: String ref = B->A] is A\n"
      "type Bad is H[Bad]\n",
      "type alias 'Bad' can't be infinitely recursive"
    },

    {
      "class Box[T: Any #any]\n"
      "type H[A: Any, B: String ref = (B->Box[U8])->A] is B\n"
      "type Wrap[X: Any] is H[X]\n"
      "type Bad is Wrap[Bad]\n"
      "primitive P\n"
      "  fun f[T: Any, U: Any]() =>\n"
      "    iftype (T, U) <: Bad then None end\n",
      "the supertype in an iftype condition can't use a type alias that is "
      "infinitely recursive"
    }
  };

  for(const IllegalCase& c : cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, c.error);
  }
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_IftypeAndGuardEarlyResolution)
{
  // Expression-position alias.
  TEST_COMPILE(
    "type ValStr is String val\n"
    "class C[A: Any val, B: String #read = B->A]\n"
    "  new create() => None\n"
    "type MyAlias[A: Any val, B: String #read = B->A] is C[A, B]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    MyAlias[ValStr].create()\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class C[A: Any, B: String #read = B->A]\n"
    "  new create() => None\n"
    "type MyAlias[A: Any, B: String #read = B->A] is C[A, B]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    MyAlias[String ref].create()\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // iftype subject aliases.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type MySubj[A: String ref, B: String ref = B->A] is B\n"
    "type Alias1[A: String ref] is MySubj[A]\n"
    "type SubAlias[A: String #any, B: String #read = B->(A->String ref)] is A\n"
    "type DeferSubj[X: Any #any, B: String #read = B->String val] is X\n"
    "type PlainSubj[X: Any #any] is X\n"
    "type PairSubj[A: String ref, B: Any #any, D: String ref = D->A] is (B, D)\n"
    "primitive P\n"
    "  fun f[X: String ref, Y: Any #any, T: String #any]() =>\n"
    "    iftype MySubj[X] <: String ref then None end\n"
    "    iftype Alias1[X] <: String ref then None end\n"
    "    iftype (DeferSubj[X], PlainSubj[Y]) <: (String ref, U8) then None end\n"
    "    iftype PairSubj[X, Y] <: (U8, String ref) then None end\n"
    "    iftype T! <: String val then\n"
    "      iftype SubAlias[T] <: String val then None end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type BadSubj[A: Any #any, B: String #read = B->A] is B\n"
    "primitive P\n"
    "  fun f[X: Any #any]() =>\n"
    "    iftype BadSubj[String ref] <: String val then None end\n",
    "not enough type arguments",
    "default refers to type parameter B");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type DeferBad[X: Any #any, B: String #read = B->X] is X\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any]() =>\n"
    "    iftype (DeferBad[X], Y) <: (String val, U8) then None end\n",
    "not enough type arguments",
    "default refers to type parameter B");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type BadPairSubj[A: Any #any, B: String #read = B->A] is (A, B)\n"
    "primitive P\n"
    "  fun f[X: Any #any]() =>\n"
    "    iftype BadPairSubj[String ref] <: (String ref, String val) then None end\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Early alias resolution inside object literals and lambdas.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type DeferSubj[X: Any #any, B: String #read = B->String val] is X\n"
    "type DeferSubjB[X: String ref, B: String ref = B->X] is B\n"
    "type DeferPair[A: Any val, B: String #read = B->A] is (A, Box[B])\n"
    "type DeferInner[A: Any val, B: String #read = B->A] is Box[B]\n"
    "type DeferOuter[X: Any #any, B: String #read = B->String val] is (X, Box[B])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun f[X: String ref, Y: Any #any]() =>\n"
    "        iftype DeferSubj[X] <: String ref then None end\n"
    "        iftype DeferSubjB[X] <: String ref then None end\n"
    "        iftype (X, Y) <: DeferPair[String val] then None end\n"
    "        iftype (X, Y) <: DeferOuter[DeferInner[String val]] then None end\n"
    "    end\n"
    "    let lam = {[X: String ref, Y: Any #any]() =>\n"
    "      iftype DeferSubj[X] <: String ref then None end\n"
    "      iftype DeferSubjB[X] <: String ref then None end\n"
    "      iftype (X, Y) <: DeferPair[String val] then None end\n"
    "      iftype (X, Y) <: DeferOuter[DeferInner[String val]] then None end\n"
    "    }\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type DeferBad[X: Any #any, B: String #read = B->X] is X\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun f[X: Any #any]() =>\n"
    "        iftype DeferBad[X] <: String val then None end\n"
    "    end\n",
    "not enough type arguments",
    "default refers to type parameter B");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type DeferBadB[X: Any #any, B: String #read = B->X] is B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun f[X: Any #any]() =>\n"
    "        iftype DeferBadB[X] <: String val then None end\n"
    "    end\n",
    "not enough type arguments",
    "default refers to type parameter B");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "type DeferBadB[X: Any #any, B: String #read = B->X] is B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let lam = {[X: Any #any]() =>\n"
    "      iftype DeferBadB[X] <: String val then None end\n"
    "    }\n",
    "not enough type arguments",
    "default refers to type parameter B");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type DeferBadPair[A: Any #any, B: String #read = B->A] is (A, Box[B])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let lam = {[X: Any #any, Y: Any #any]() =>\n"
    "      iftype (X, Y) <: DeferBadPair[String ref] then None end\n"
    "    }\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Nested deferred defaults inside alias type arguments and compound bodies,
  // plus a deep diamond renaming-alias chain on a tuple iftype RHS (must
  // complete linearly).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type Id[A: Any val, B: String #read = B->A] is Box[B]\n"
    "type MyPair[A: Any val, B: String #read = B->A] is (A, Box[B])\n"
    "type PairTup[X: Any #any] is (X, (X | U8))\n"
    "type R0[X: Any #any] is R1[R1[X]]\n"
    "type R1[X: Any #any] is R2[R2[X]]\n"
    "type R2[X: Any #any] is R3[R3[X]]\n"
    "type R3[X: Any #any] is R4[R4[X]]\n"
    "type R4[X: Any #any] is R5[R5[X]]\n"
    "type R5[X: Any #any] is R6[R6[X]]\n"
    "type R6[X: Any #any] is R7[R7[X]]\n"
    "type R7[X: Any #any] is R8[R8[X]]\n"
    "type R8[X: Any #any] is R9[R9[X]]\n"
    "type R9[X: Any #any] is R10[R10[X]]\n"
    "type R10[X: Any #any] is R11[R11[X]]\n"
    "type R11[X: Any #any] is R12[R12[X]]\n"
    "type R12[X: Any #any] is R13[R13[X]]\n"
    "type R13[X: Any #any] is R14[R14[X]]\n"
    "type R14[X: Any #any] is R15[R15[X]]\n"
    "type R15[X: Any #any] is R16[R16[X]]\n"
    "type R16[X: Any #any] is R17[R17[X]]\n"
    "type R17[X: Any #any] is R18[R18[X]]\n"
    "type R18[X: Any #any] is R19[R19[X]]\n"
    "type R19[X: Any #any] is R20[R20[X]]\n"
    "type R20[X: Any #any] is X\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any]() =>\n"
    "    iftype (X, Y) <: PairTup[Id[String val]] then None end\n"
    "    iftype (X, Y) <: R0[MyPair[String val]] then None end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // iftype tuple right-hand side aliases.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type ValStr is String val\n"
    "type StrVal is String val\n"
    "type MyPair[A: Any #any, B: StrVal = B->A] is (A, Box[B])\n"
    "type Outer is MyPair[String val]\n"
    "type Id[T: Any #any] is T\n"
    "type Wrap[U: Any #any] is Id[U]\n"
    "type BangPair is MyPair[String val]!\n"
    "type BangWrap[T: Any #any] is T!\n"
    "type MyRefPair[A: Any #any, B: String ref = B->A] is (A, Box[B])\n"
    "type ValAlias[A: Any val, B: String #read = B->A] is Box[B]\n"
    "type TupWrap[X: Any #any] is (X, String val)\n"
    "type ValDef[A: String val, B: String #read = B->(A->String ref)] is Box[B]\n"
    "type DupTup[X: Any #any] is (X, X)\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any, T: String val]() =>\n"
    "    iftype (X, Y) <: MyPair[String val] then None end\n"
    "    iftype (X, Y) <: MyPair[ValStr] then None end\n"
    "    iftype (X, Y) <: Outer then None end\n"
    "    iftype (X, Y) <: Wrap[MyPair[String val]] then None end\n"
    "    iftype (X, Y) <: Id[Id[MyPair[String val]]] then None end\n"
    "    iftype (X, Y) <: BangPair! then None end\n"
    "    iftype (X, Y) <: BangWrap[MyPair[String val]!] then None end\n"
    "    let lam = {() =>\n"
    "      iftype (X, Y) <: DupTup[ValDef[T]]! then None end\n"
    "    }\n"
    "    let obj = object\n"
    "      fun g[A: Any #any, B: Any #any]() =>\n"
    "        iftype (A, B) <: TupWrap[ValAlias[String val]]! then None end\n"
    "    end\n"
    "  fun g[X: String ref, Y: Any #any, Z: Any #any]()\n"
    "    iftype (Y, Z) <: MyRefPair[X] => None\n"
    "  fun g[X: String ref, Y: Any #any, Z: Any #any]() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // `!` on a tuple alias wrapping a deferred `String iso` alias inside an
  // object literal must narrow to `String tag`, not `String iso`.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "type IsoStr[A: Any iso, B: String #read = B->String val] is String iso\n"
    "type Tup[X: Any #any] is (X, String val)\n"
    "type BangWrap[X: Any #any] is X!\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun f[T: Any #any, U: Any #any](t: T) =>\n"
    "        iftype (T, U) <: BangWrap[Tup[IsoStr[String iso]]!] then\n"
    "          let s: String iso = consume t\n"
    "        end\n"
    "    end\n",
    "right side must be a subtype of left side");

  // Sibling waiting in iftype right-hand side.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type Rec is (Box[C[U8]] val | D[U8])\n"
    "type C[A: Any #any, B: (Rec & String #read) = B->String ref] is (A, Box[B])\n"
    "type D[A: Any #any, B: String #read = B->String val] is String val\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any]() =>\n"
    "    iftype (X, Y) <: C[U8] then None end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Cyclic deferred alias in iftype right-hand side rejects cleanly.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type Rec is (Box[U8] | D[U8])\n"
    "type D[A: Any #any, B: (Rec & String #read) = B->String ref] is (A, Box[B])\n"
    "primitive P\n"
    "  fun f[X: Any #any]() =>\n"
    "    iftype X <: D[U8] then None end\n",
    "not enough type arguments",
    "default refers to type parameter B");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class Box[T: Any #any]\n"
    "type Rec is (Box[U8] | D[U8])\n"
    "type D[A: Any #any, B: (Rec & String #read) = B->String ref] is (A, Box[B])\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any]() =>\n"
    "    iftype (X, Y) <: D[U8] then None end\n",
    "iftype subtype is a tuple but supertype isn't");

  // Nested modified tuple alias error reports the dangling default.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type BadPair[A: Any #any, B: String #read = B->String ref] is (A, Box[B])\n"
    "type BangBad is BadPair[String val]!\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any]() =>\n"
    "    iftype (X, Y) <: BangBad! then None end\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Early tuple-alias resolution resolves nested deferred nominal defaults
  // (both valid and dangling).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class C[A: Any #any, B: String #read = B->A]\n"
    "type PairNom is (U8, C[String val])\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any](y: Y) =>\n"
    "    iftype (X, Y) <: PairNom then\n"
    "      let c: C[String val, String val] = y\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class C[A: Any #any, B: String #read = B->A]\n"
    "type BadPairNom is (U8, C[String ref])\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any]() =>\n"
    "    iftype (X, Y) <: BadPairNom then None end\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Self-referencing viewpoint nested inside an unreduced outer viewpoint
  // over a recursive alias still simplifies when the inner viewpoint removes
  // the self-reference.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface CtorIfc\n"
    "  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n"
    "  new create() => None\n"
    "type Rec[X: Any #any] is (X | Array[Rec[X]])\n"
    "class C[A: String #read, B: CtorIfc #read = Box[A->Rec[B->String val]]]\n"
    "class Use[T: String #read]\n"
    "  fun f(c: C[T]): C[T, Box[T->Rec[String val]]] => c\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_NarrowedConstraints)
{
  TEST_COMPILE_IR(
    "interface CtorIfc\n"
    "  new create()\n"
    "class ValCls is CtorIfc\n"
    "  new create() => None\n"
    "class Box[T: Any #any] is CtorIfc\n"
    "  new create() => None\n"
    "trait T1[T: Any #any]\n"
    "trait T2[T: Any #any]\n"
    "class C[A: Any #any, B: String #read = B->A]\n"
    "type ValRec is (None | Box[ValRec] val)\n"
    "type H[A: Any val, B: String #read = B->String val] is Box[B] val\n"
    "type MyBoxAlias[A: Any #any, B: String #read = B->A] is Box[B]\n"
    "type MyBoxVal[A: Any #any, B: String #read = B->A] is Box[B] val\n"
    "type MyT1Val[A: Any #any, B: String #read = B->A] is T1[B] val\n"
    "type MyT2Val[A: Any #any, B: String #read = B->A] is T2[B] val\n"
    "type MyUnionAlias[A: Any #any, T: Any #any, B: String #read = B->A] is (Box[B] | T)\n"
    "type Tup[T: Any #any] is (ValCls val, T)\n"
    "class C2[A: CtorIfc #read, B: String #read = B->(A->String ref), D: String #read = D->B]\n"
    "type IdDef[T: CtorIfc #read, U: ValCls #read = U->(T->ValCls ref)] is U\n"
    "primitive P\n"
    "  fun f1[X: CtorIfc #any]() =>\n"
    "    iftype X! <: ValCls val then\n"
    "      let c: C[X->String ref] = C[X->String ref]\n"
    "      let exact: C[String val, String val] = c\n"
    "    end\n"
    "  fun f2[X: CtorIfc #read](c: C[X->String ref]): C[X->String ref]\n"
    "    iftype X! <: ValCls val\n"
    "  =>\n"
    "    let local_c: C[X->String ref] = C[X->String ref]\n"
    "    local_c\n"
    "  fun f2[X: CtorIfc #read](c: C[X->String ref, String val]): C[X->String ref, String val] => c\n"
    "  fun f2_or[X: CtorIfc val]()\n"
    "    iftype X <: ValCls val or X <: MyBoxVal[X->String ref] => None\n"
    "  fun f2_or[X: CtorIfc val]() => None\n"
    "  fun f2_nested[X: CtorIfc #any, Y: CtorIfc #any]() =>\n"
    "    iftype X! <: ValCls val then\n"
    "      let outer_c: C[X->String ref] = C[X->String ref]\n"
    "      iftype Y! <: ValCls val then\n"
    "        let inner_c: C[Y->String ref] = C[Y->String ref]\n"
    "      end\n"
    "    end\n"
    "  fun f3[X: CtorIfc #any, Y: X]() =>\n"
    "    iftype X <: ValCls val then\n"
    "      let c: C[Y->String ref] = C[Y->String ref]\n"
    "    end\n"
    "  fun f4[X: CtorIfc #any]() =>\n"
    "    iftype X <: H[ValRec] then\n"
    "      let c: C[X->String ref] = C[X->String ref]\n"
    "    end\n"
    "  fun f5[X: CtorIfc #read](c: C[X->String ref]) iftype X <: H[ValRec] => None\n"
    "  fun f5[X: CtorIfc #read](c: C[X->String ref, String val]) => None\n"
    "  fun f6[X: CtorIfc #any, Y: CtorIfc #any]() =>\n"
    "    iftype (X!, Y) <: (ValCls val, C[X->String ref]) then None end\n"
    "    iftype (X!, Y) <: (ValCls val, MyBoxAlias[X->String ref]) then None end\n"
    "    iftype (X!, Y) <: Tup[C[X->String ref]] then None end\n"
    "  fun f7[X: CtorIfc #any, Y: CtorIfc #any]()\n"
    "    iftype X! <: ValCls val and Y <: C[X->String ref] => None\n"
    "  fun f7[X: CtorIfc #any, Y: CtorIfc #any]() => None\n"
    "  fun f8[X: CtorIfc #any, Y: CtorIfc #any]()\n"
    "    iftype X! <: ValCls val and Y <: MyBoxAlias[X->String ref] => None\n"
    "  fun f8[X: CtorIfc #any, Y: CtorIfc #any]() => None\n"
    "  fun f9[X: CtorIfc #any, Y: CtorIfc #any]()\n"
    "    iftype Y! <: MyBoxAlias[X->String ref] and X! <: ValCls val => None\n"
    "  fun f9[X: CtorIfc #any, Y: CtorIfc #any]() => None\n"
    "  fun f10[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]()\n"
    "    iftype X! <: ValCls val and Y <: MyBoxVal[X->String ref] and\n"
    "      Z <: MyBoxVal[Y->String ref]\n"
    "  => None\n"
    "  fun f10[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]() => None\n"
    "  fun f11[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]()\n"
    "    iftype Z <: MyBoxVal[Y->String ref] and Y <: MyBoxVal[X->String ref] and\n"
    "      X! <: ValCls val\n"
    "  => None\n"
    "  fun f11[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]() => None\n"
    "  fun f12[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]() =>\n"
    "    iftype (X!, Y, Z) <: (ValCls val, MyBoxVal[X->String ref], MyBoxVal[Y->String ref])\n"
    "    then None end\n"
    "  fun f13[X: CtorIfc val]() =>\n"
    "    iftype X <: MyBoxVal[X->String ref] then None end\n"
    "    iftype X! <: MyBoxVal[X->String ref] then None end\n"
    "  fun f14[X: CtorIfc #any, Y: CtorIfc val]()\n"
    "    iftype X <: Y and Y <: MyBoxVal[X->String ref] => None\n"
    "  fun f14[X: CtorIfc #any, Y: CtorIfc val]() => None\n"
    "  fun f15[X: CtorIfc #any, Y: CtorIfc val]()\n"
    "    iftype X! <: Y and Y <: MyBoxVal[X->String ref] => None\n"
    "  fun f15[X: CtorIfc #any, Y: CtorIfc val]() => None\n"
    "  fun f16[X: CtorIfc #any]()\n"
    "    iftype X <: ValCls val and X <: MyBoxVal[X->String ref] => None\n"
    "  fun f16[X: CtorIfc #any]() => None\n"
    "  fun f17[X: CtorIfc #any]()\n"
    "    iftype X! <: ValCls val and X <: MyBoxVal[X->String ref] => None\n"
    "  fun f17[X: CtorIfc #any]() => None\n"
    "  fun f18[X: CtorIfc #any, Y: X]() =>\n"
    "    iftype (X, Y) <: (ValCls val, MyBoxVal[Y->String ref]) then None end\n"
    "  fun f19[X: CtorIfc #any]() =>\n"
    "    iftype X <: (ValCls val & MyBoxVal[X->String ref]) then None end\n"
    "    iftype X <: (ValCls val^ & MyBoxVal[X->String ref]) then None end\n"
    "    iftype X! <: (ValCls val & MyBoxVal[X->String ref]) then None end\n"
    "  fun f20[X: CtorIfc #read]() =>\n"
    "    iftype X <: (MyT1Val[X->String val] & MyT2Val[X->String ref]) then None end\n"
    "    iftype X <: (MyT2Val[X->String ref] & MyT1Val[X->String val]) then None end\n"
    "  fun f21[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]()\n"
    "    iftype X! <: (Y & ValCls val) and Y <: MyBoxVal[X->String ref] and\n"
    "      Z <: MyBoxVal[Y->String ref]\n"
    "  => None\n"
    "  fun f21[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]() => None\n"
    "  fun f22[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]()\n"
    "    iftype X! <: (Y & ValCls val) and Z <: MyBoxVal[Y->String ref] and\n"
    "      Y <: MyBoxVal[X->String ref]\n"
    "  => None\n"
    "  fun f22[X: CtorIfc #any, Y: CtorIfc #any, Z: CtorIfc #any]() => None\n"
    "  fun f23[X: CtorIfc #any, Y: CtorIfc #any]()\n"
    "    iftype X! <: (Y & ValCls val) and Y <: MyBoxVal[X->String ref]\n"
    "  =>\n"
    "    None\n"
    "  fun f23[X: CtorIfc #any, Y: CtorIfc #any]() => None\n"
    "  fun f24[X: CtorIfc #any, Y: CtorIfc #any, Z: Y]() =>\n"
    "    iftype (X!, Y) <: (ValCls val, MyUnionAlias[X->String ref, Z]) then None end\n"
    "  fun f25[X: CtorIfc #any, Y: CtorIfc #any]()\n"
    "    iftype Y! <: ValCls val and X <: MyBoxAlias[Y->String ref] and X! <: CtorIfc #any\n"
    "  => None\n"
    "  fun f25[X: CtorIfc #any, Y: CtorIfc #any]() => None\n"
    "  fun f26[X: CtorIfc #any, Y: CtorIfc #any]() =>\n"
    "    iftype (X!, Y) <: (ValCls val, C2[X]) then None end\n"
    "    iftype (X!, Y) <: (ValCls val, C2[IdDef[X]]) then None end\n"
    "  fun f27[W: CtorIfc #any, Y: CtorIfc #any, X: CtorIfc #any, Z: CtorIfc #any]()\n"
    "    iftype W! <: ValCls val and Y <: MyBoxVal[W->String ref] and\n"
    "      X! <: Y and Z <: MyBoxVal[X->String ref]\n"
    "  => None\n"
    "  fun f27[W: CtorIfc #any, Y: CtorIfc #any, X: CtorIfc #any, Z: CtorIfc #any]() => None\n"
    "  fun f28[X: String #read, Y: Any #any]()\n"
    "    iftype X! <: (Y & String val) and Y! <: MyUnionAlias[X->String ref, X]\n"
    "  => None\n"
    "  fun f28[X: String #read, Y: Any #any]() => None\n"
    "  fun f29[X: String #any]() =>\n"
    "    iftype X^ <: (String val^ & MyBoxVal[X->String ref]) then None end\n"
    "  fun f30[X: String #any]()\n"
    "    iftype X! <: MyBoxVal[X->String ref] and X! <: String val => None\n"
    "  fun f30[X: String #any]() => None\n"
    "  fun f31[X: String #any]()\n"
    "    iftype X! <: String val and X! <: MyBoxVal[X->String ref] and\n"
    "      X! <: Any #read => None\n"
    "  fun f31[X: String #any]() => None\n"
    "  fun f32[U: MyBoxVal[String val]]() iftype U! <: MyBoxVal[U->String ref]\n"
    "  => None\n"
    "  fun f32[U: MyBoxVal[String val]]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f1[ValCls val]()\n"
    "    P.f2[ValCls val](C[String val])\n"
    "    P.f2_nested[ValCls val, ValCls val]()\n");

  // Soundness rejections on narrowed constraints, modified upper-bound
  // preservation (`!`/`^`), iftype bodies, and guarded method signatures.
  const char* bad_narrowings[] = {
    // Union narrowing with ref member.
    "class Box[T: Any #any]\n"
    "type C[A: Any #any, B: String #read = B->A] is Box[B] ref\n"
    "type D[A: Any #any, B: String #read = B->A] is Box[B] val\n"
    "primitive P\n"
    "  fun f[Z: Any #any, Y: Any #any, X: Any #any]()\n"
    "    iftype Z <: D[Y->String ref] and Y <: (U8 | C[X->String ref]) and\n"
    "      X! <: String val\n"
    "  => None\n",

    // Deferred sibling inside a union bound on a modified narrowing.
    "class Box[T: Any #any]\n"
    "type MyRefAlias[A: Any #any, B: String #read = B->A] is Box[B] ref\n"
    "primitive P\n"
    "  fun f[X: Any #any, Y: Any #any]()\n"
    "    iftype X! <: (Y | String val) and Y <: (String iso | MyRefAlias[X->String ref])\n"
    "  => None\n",

    // Unconstrained self-referencing narrowing must reject as dangling.
    "class Box[T: Any #any]\n"
    "type MyRefAlias[A: Any #any, B: String #read = B->A] is Box[B] ref\n"
    "primitive P\n"
    "  fun g[X: Any #any]() =>\n"
    "    iftype X <: MyRefAlias[X->String ref] then None end\n",

    // Union with deferred member must never narrow X to String val.
    "class Box[T: Any #any]\n"
    "type MyRefAlias[A: Any #any, B: String #read = B->A] is Box[B] ref\n"
    "primitive P\n"
    "  fun g[X: Any #any]() =>\n"
    "    iftype X <: (String val | MyRefAlias[X->String ref]) then None end\n",

    // Ephemeral ref conjunct with deferred sibling must reject as dangling.
    "class Box[T: Any #any]\n"
    "type MyRefAlias[A: Any #any, B: String #read = B->A] is Box[B] ref\n"
    "primitive P\n"
    "  fun g[X: Any #any]() =>\n"
    "    iftype X <: (String ref^ & MyRefAlias[X->String ref]) then None end\n",

    // Modified `!` upper bound preserves `!` inversion (`X! <: String box`
    // allows `String ref`, so `X->String ref` does not simplify).
    "class Box[T: Any #any]\n"
    "type MyBoxVal[A: Any #any, B: String #read = B->A] is Box[B] val\n"
    "primitive P\n"
    "  fun g[X: String #any]() =>\n"
    "    iftype X! <: (String box & MyBoxVal[X->String ref]) then None end\n",

    // Modified `^` upper bound preserves `^` inversion (`X^ <: String iso^`
    // leaves `X` as `iso`, so `X->String ref` does not simplify).
    "class Box[T: Any #any]\n"
    "type MyBoxVal[A: Any #any, B: String #read = B->A] is Box[B] val\n"
    "primitive P\n"
    "  fun g[X: String #any]() =>\n"
    "    iftype X^ <: (String iso^ & MyBoxVal[X->String ref]) then None end\n",

    // Dangling deferred default inside an iftype body.
    "class Holder[A: Any #any, B: String #read = B->A]\n"
    "primitive P\n"
    "  fun g[X: String #any]() =>\n"
    "    iftype X! <: String box then\n"
    "      let h: (Holder[X->String ref] | None) = None\n"
    "    end\n",

    // Dangling deferred default inside a guarded method's param, return type,
    // body, typeparams (a method's own guard does not narrow its type
    // parameters), and `or` guard.
    "class Holder[A: Any #any, B: String #read = B->A]\n"
    "class K[T: String #any]\n"
    "  fun f(x: Holder[T->String ref]) iftype T! <: String box => None\n"
    "  fun f(x: Holder[String val]) => None\n",

    "class Holder[A: Any #any, B: String #read = B->A]\n"
    "class K[T: String #any]\n"
    "  fun f(): (Holder[T->String ref] | None) iftype T! <: String box => None\n"
    "  fun f(): (Holder[String val] | None) => None\n",

    "class Holder[A: Any #any, B: String #read = B->A]\n"
    "class K[T: String #any]\n"
    "  fun f() iftype T! <: String box =>\n"
    "    let h: (Holder[T->String ref] | None) = None\n"
    "  fun f() => None\n",

    "class Holder[A: Any #any, B: String #read = B->A]\n"
    "class K[T: String #any]\n"
    "  fun f[U: Any #any = Holder[T->String ref]]() iftype T! <: String val => None\n"
    "  fun f[U: Any #any = Holder[String val]]() => None\n",

    "class Box[T: Any #any]\n"
    "type MyBoxVal[A: Any #any, B: String #read = B->A] is Box[B] val\n"
    "primitive P\n"
    "  fun f[X: String #any]()\n"
    "    iftype X <: String val or X <: MyBoxVal[X->String ref] => None\n"
    "  fun f[X: String #any]() => None\n"
  };

  for(const char* src : bad_narrowings)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR_WITH_NOTE(src, "not enough type arguments",
      "default refers to type parameter B");
  }

  // Direct self-referencing modified narrowing is rejected as a cyclic
  // constraint rather than a dangling default.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class Box[T: Any #any]\n"
    "type MyUnionAlias[A: Any #any, T: Any #any, B: String #read = B->A] is (Box[B] | T)\n"
    "primitive P\n"
    "  fun g[X: String #read, Y: Any #any]() =>\n"
    "    iftype (X!, Y!) <: (String val, MyUnionAlias[X->String ref, Y]) then None end\n",
    "type parameter 'Y' can't appear directly in its own constraint");
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_SelfReferentialGenericConstraints)
{
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "interface val SelfIfc[T: Any #any]\n"
    "  new val create()\n"
    "class val SelfImpl\n"
    "  new val create() => None\n"
    "class SelfC[A: Any #any, B: SelfIfc[SelfC[A]] val = B->SelfImpl ref]\n"
    "type SelfBoxVal[P: Any #any, Q: String #read = Q->String val] is Box[Q] val\n"
    "class SelfK[A: SelfBoxVal[SelfK[Box[String val] val] val], B: A = B->Box[String val] ref]\n"
    "type SelfFn[T: Any #any] is {(SelfK[Box[String val] val]): T} val\n"
    "primitive Helper\n"
    "  fun g[X: Any val]() =>\n"
    "    iftype X <: Box[SelfC[X]] val then None end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: SelfC[U8] = SelfC[U8]\n"
    "    let b: SelfK[Box[String val] val] = SelfK[Box[String val] val]\n");

  // Mutually waiting cyclic generic constraint rejects as dangling.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type MyWrap[P: Any #any, Q: String #read = Q->P] is Box[Q]\n"
    "class SelfBad[A: Any #any, B: MyWrap[B] = B->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(b: SelfBad[U8]) => None\n",
    "not enough type arguments",
    "default refers to type parameter Q");
}

TEST_F(TypeParamsTest, ViewpointSimplifiedDefault_InvalidConstraintsAndNegatives)
{
  // Self-references on generic types: caller B inside Box[B] val succeeds,
  // Box[B] ref rejects as dangling.
  TEST_COMPILE(
    "interface CtorIfc\n"
    "  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n"
    "  new create() => None\n"
    "class C[A: Any val, B: CtorIfc #read = B->A]\n"
    "  fun ok(): (C[Box[B] val, Box[B] val] | None) =>\n"
    "    let x: (C[Box[B] val] | None) = None\n"
    "    x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "interface CtorIfc\n"
    "  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n"
    "  new create() => None\n"
    "class C[A: Any #any, B: CtorIfc #read = B->A]\n"
    "  fun bad(): (C[Box[B] ref] | None) => None\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Reified method constraints where B's constraint depends on Foo's type
  // parameter X (viewpoint, tuple, and ephemeral `^`).
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "class Foo[X: Any #any*]\n"
    "  fun f_view[A: Any val, B: (X | String val) = D->A, D: String val = String val]() => None\n"
    "  fun f_tup[A: X, B: X = D->A, D: String val = String val]() => None\n"
    "  fun f_eph[A: X, B: X = D->A, D: String ref = String ref]() => None\n"
    "class Bar\n"
    "  fun box g() =>\n"
    "    Foo[this->String ref].f_view[String val]()\n"
    "    Foo[(U8, U8)].f_tup[(U8, U8)]()\n"
    "    Foo[String iso^].f_eph[String iso^]()\n"
    "actor Main\n"
    "  new create(env: Env) => Bar.g()\n");

  // Invalid constraints with deferred defaults report real constraint or
  // recursion errors without crashing or emitting spurious dangling errors.
  struct InvalidConstraintCase
  {
    const char* src;
    const char* error;
  };

  const InvalidConstraintCase invalid_constraints[] = {
    {
      "type Tup is (U8, U8)\n"
      "class C[A: Any, B: Tup = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: C[String ref] = C[String ref]\n",
      "tuple types can't be used as type constraints"
    },

    {
      "class C[A: Any, B: (String ref & String val) = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: C[String ref] = C[String ref]\n",
      "type parameter constraint has no valid capability"
    },

    {
      "type HatIso is String iso^\n"
      "class MyBad[A: Any, B: HatIso = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: MyBad[String ref] = MyBad[String ref]\n",
      "can't use an ephemeral (^) type in a type parameter constraint"
    },

    {
      "type HatVal is String val^\n"
      "class MyBad[A: Any, B: HatVal = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: MyBad[String ref] = MyBad[String ref]\n",
      "can't use an ephemeral (^) type in a type parameter constraint"
    },

    {
      "type Hat is String iso^\n"
      "type ConsumeHat is Hat^\n"
      "class MyBad[A: Any, B: ConsumeHat = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: MyBad[String ref] = MyBad[String ref]\n",
      "can't use an ephemeral (^) type in a type parameter constraint"
    },

    {
      "type Tup is (U8, U8)\n"
      "class C[A: Tup, B: A = B->String val]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: C[String val] = C[String val]\n",
      "tuple types can't be used as type constraints"
    },

    {
      "class MyBad[A: (String ref & String val), B: String #read = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: MyBad[String val] = MyBad[String val]\n",
      "type parameter constraint has no valid capability"
    },

    {
      "type Bad is Bad\n"
      "type C[A: Any, B: String #read = B->A] is B\n"
      "type U is C[Bad->String val]\n",
      "type alias 'Bad' can't be infinitely recursive"
    },

    {
      "type Bad is Bad\n"
      "type Wrap is Bad->String val\n"
      "type C[A: Any, B: String #read = B->A] is B\n"
      "type U is C[Wrap]\n",
      "type alias 'Bad' can't be infinitely recursive"
    },

    {
      "class Box[T: Any #any]\n"
      "type RecWrap[T: Any] is (Box[RecWrap[T]] | T)\n"
      "type C[A: Any, B: RecWrap[(U8, U8)] = B->A] is B\n"
      "type U is C[String ref]\n",
      "tuple types can't be used as type constraints"
    },

    {
      "type Tup is (U8, U8)\n"
      "type BadSubj[A: Any, B: Tup = B->A] is B\n"
      "primitive P\n"
      "  fun f[X: Any]() =>\n"
      "    iftype BadSubj[X] <: String val then None end\n",
      "the subtype in an iftype condition must be a type parameter"
    },

    {
      "type Tup is (U32, U32)\n"
      "type Bad[A: Any #any, B: Tup = B->A] is B\n"
      "class Use\n"
      "  fun f(x: box->Bad[String ref]) => None\n",
      "tuple types can't be used as type constraints"
    },

    {
      "type Tup is (U32, U32)\n"
      "type Bad[A: Any #any, B: Tup = B->A] is B\n"
      "class Use\n"
      "  fun f(x: Bad[String ref]!) => None\n",
      "tuple types can't be used as type constraints"
    },

    {
      "type Tup is (U32, U32)\n"
      "type Bad[A: Any #any, B: Tup = B->A] is B\n"
      "class Use\n"
      "  fun f(x: Bad[String ref] val) => None\n",
      "tuple types can't be used as type constraints"
    },

    {
      "type Tup is (U32, U32)\n"
      "type Bad[A: Any #any, B: Tup = B->A] is B\n"
      "class Use is Bad[String ref]\n",
      "tuple types can't be used as type constraints"
    },

    {
      "type View[X: String #read] is X->String ref\n"
      "class C[X: String #read, A: Any #any, B: View[X] = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: C[String val, String ref] = C[String val, String ref]\n",
      "arrow types can't be used as type constraints"
    },

    {
      "type Hat[X: Any #any] is X^\n"
      "class C[A: Any #any, B: Hat[String val] = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: C[String ref] = C[String ref]\n",
      "can't use an ephemeral (^) type in a type parameter constraint"
    },

    {
      "type View[X: Any #any] is box->X\n"
      "class C[A: Any #any, B: View[String ref] = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: C[String ref] = C[String ref]\n",
      "arrow types can't be used as type constraints"
    }
  };

  for(const InvalidConstraintCase& c : invalid_constraints)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERROR(c.src);
    ASSERT_GT(errors_get_count(opt.check.errors), 0U);
    bool found_expected = false;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      EXPECT_EQ(strstr(e->msg, "not enough type arguments"), nullptr)
        << "unexpected dangling-default error: " << e->msg;
      EXPECT_EQ(strstr(e->msg, "<type error>"), nullptr)
        << "unexpected <type error> in diagnostic: " << e->msg;

      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      {
        EXPECT_EQ(strstr(f->msg, "<type error>"), nullptr)
          << "unexpected <type error> in frame: " << f->msg;
      }

      if(strstr(e->msg, c.error) != NULL)
        found_expected = true;
    }

    EXPECT_TRUE(found_expected) << "expected error not found: " << c.error;
  }

  // Negative controls: unreduced viewpoints and non-arrow-left dangling refs.
  struct DanglingCase
  {
    const char* src;
    const char* param;
  };

  const DanglingCase dangling_cases[] = {
    {
      "class C[A: Any #any, B: String #read = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(c: C[String ref]) => None\n",
      "default refers to type parameter B"
    },

    {
      "type MyAlias[A: Any #any, B: String #read = B->A] is B\n"
      "type Use is MyAlias[String ref]\n",
      "default refers to type parameter B"
    },

    {
      "class Box[T: Any #any]\n"
      "type Rec[A: Any #any, B: String #read = B->A] is (None | Box[Rec[A]])\n"
      "type Use is Rec[String ref]\n",
      "default refers to type parameter B"
    },

    {
      "class C[A: Any val, B: String #read = (B->A, B)]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(c: C[String val]) => None\n",
      "default refers to type parameter B"
    },

    {
      "class C[A: Any val, B: String #read = B->D, D: String val = String val]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(c: C[String val]) => None\n",
      "default refers to type parameter D"
    },

    {
      "class C[A: Any val, B: String #read = D, D: String val = String val]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(c: C[String val]) => None\n",
      "default refers to type parameter D"
    },

    {
      "class C[A: Any val, B: String #read = B->B]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(c: C[String val]) => None\n",
      "default refers to type parameter B"
    },

    {
      "type Drop[X: Any #any] is String val\n"
      "class C[A: Any val, B: String #read = Drop[B]]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(c: C[String val]) => None\n",
      "default refers to type parameter B"
    }
  };

  auto check_no_type_error = [](errors_t* errs, const char* required_frame)
  {
    bool found_frame = (required_frame == NULL);

    for(errormsg_t* e = errors_get_first(errs); e != NULL; e = e->next)
    {
      EXPECT_EQ(strstr(e->msg, "<type error>"), nullptr)
        << "unexpected <type error> in diagnostic: " << e->msg;

      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      {
        EXPECT_EQ(strstr(f->msg, "<type error>"), nullptr)
          << "unexpected <type error> in frame: " << f->msg;

        if((required_frame != NULL) &&
          (strstr(f->msg, required_frame) != NULL))
          found_frame = true;
      }
    }

    EXPECT_TRUE(found_frame)
      << "expected error frame containing: " << required_frame;
  };

  for(const DanglingCase& c : dangling_cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERROR_WITH_NOTE(c.src, "not enough type arguments", c.param);
    check_no_type_error(opt.check.errors, NULL);
  }

  // Bare typeref whose defaults leave a dangling parameter is rejected.
  TearDown();
  SetUp();
  {
    const char* errs[] = {"not enough type arguments", NULL};
    const char* frame_strs[] = {
      "definition is here",
      "type arguments are inferred only from the arguments of a constructor call",
      NULL
    };
    const char** frames[] = {frame_strs, NULL};
    DO(test_expected_error_frames(
      "class Bad[A: Any #any = String ref, B: String #read = B->A]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Bad\n",
      "expr", errs, frames));
  }

  // Uninhabited specialized constraints (direct, transitive, and inside an
  // iftype branch) produce a constraint error without `<type error>` in the
  // diagnostic.
  const char* uninhabited_cases[] = {
    "class C[A: String #read, B: (A & Any ref) = B->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(c: C[String val]) => None\n",

    "class C[A: String #read, B: D = B->String ref,\n"
    "  D: (A & Any ref) = String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(c: C[String val]) => None\n",

    "class C[A: String #read, B: (A & Any ref) = B->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f[T: Any #any]() =>\n"
    "    iftype T <: U8 then\n"
    "      let p: (C[String val] | None) = None\n"
    "    end\n"
  };

  for(const char* src : uninhabited_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "type argument is outside its constraint");
    check_no_type_error(opt.check.errors, "argument: String");
    check_no_type_error(opt.check.errors, "constraint:");
  }

  // Cyclic dependency between an alias body and a viewpoint-simplified default
  // terminates with a compile error rather than recursing infinitely.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Box[T: Any #any]\n"
    "type Bad[A: Any #any] is (None | Box[Helper[A]] val)\n"
    "type Helper[X: Any #any, Y: Any #read = Y->Bad[X]] is (X, Y)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(x: Bad[U8]) => None\n",
    "not enough type arguments",
    "default type argument is cyclic");

  // A dead nested iftype branch containing a viewpoint-simplified default
  // compiles.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class C[A: String #read, B: A = B->String ref]\n"
    "primitive P\n"
    "  fun f[X: String #read]() =>\n"
    "    iftype X <: String val then\n"
    "      iftype X <: String ref then\n"
    "        let p: (C[X] | None) = None\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[String val]()\n");

  // A parameter retained only inside an ephemeral arrow's viewpoint context
  // remains dangling and is rejected.
  TearDown();
  SetUp();
  TEST_ERROR_WITH_NOTE(
    "class Foo\n"
    "class C[A: Any #any, B: Any #read = Foo iso^ -> (A, B -> Foo box)]\n"
    "class Use[T: Any #any]\n"
    "  fun test(x: C[T]) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u = Use[String ref]\n",
    "not enough type arguments",
    "default refers to type parameter B");

  // Alias defaults simplified through viewpoints or folded unions compile when
  // instantiated in expressions, including deeply nested default DAGs.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type GoodWrap is String val\n"
    "class Inner[A: Any #any = U8, B: String #read = B->GoodWrap]\n"
    "type Outer[X: Any #any, Y: Any #any = Box[box->Inner[U8]]] is Y\n"
    "type OuterUnion[X: Any #any,\n"
    "  Y: Any #any = (Inner[U8] | Inner[U8])] is Y\n"
    "type Id[T: Any #any] is T\n"
    "type D0[A: Any ref, B: Any ref = B->Id[A]] is B\n"
    "type D1[A: Any ref, B: Any #any = (D0[A], D0[A])] is B\n"
    "type D2[A: Any ref, B: Any #any = (D1[A], D1[A])] is B\n"
    "type D3[A: Any ref, B: Any #any = (D2[A], D2[A])] is B\n"
    "type D4[A: Any ref, B: Any #any = (D3[A], D3[A])] is B\n"
    "type D5[A: Any ref, B: Any #any = (D4[A], D4[A])] is B\n"
    "type D6[A: Any ref, B: Any #any = (D5[A], D5[A])] is B\n"
    "type D7[A: Any ref, B: Any #any = (D6[A], D6[A])] is B\n"
    "type D8[A: Any ref, B: Any #any = (D7[A], D7[A])] is B\n"
    "type D9[A: Any ref, B: Any #any = (D8[A], D8[A])] is B\n"
    "type D10[A: Any ref, B: Any #any = (D9[A], D9[A])] is B\n"
    "type D11[A: Any ref, B: Any #any = (D10[A], D10[A])] is B\n"
    "type D12[A: Any ref, B: Any #any = (D11[A], D11[A])] is B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(): (Outer[U8] | OuterUnion[U8] | D12[String ref] | None)\n"
    "      => None}\n");
}

// DD is a subtype of Small and Small is a subtype of Large, so DD must not be
// ruled out from ((CC | DD) & Large).
TEST_F(TypeParamsTest, DirectUnionIntersectionInterfaceDoesNotRuleOutSubtype)
{
  const char* src =
    "trait val T1\n"
    "trait val T2\n"
    "class val C is (T1 & T2)\n"
    "class val D is T1\n"
    "class val ZZ\n"
    "interface val Small\n"
    "  fun f[A: (C | D), X: ((C | D) & T2)](): String\n"
    "interface val Large\n"
    "  fun f[A: (C | D), X: (A & T2)](): String\n"
    "class val DD\n"
    "  fun f[A: (C | D), X: (C | ZZ)](): String => \"dd\"\n"
    "class val CC\n"
    "  fun f[A: (C | D), X: (C | D)](): String => \"cc\"\n"
    "primitive P\n"
    "  fun bad[X: ((CC | DD) & Large)](x: X): CC => x\n"
    "  fun step[Y: (DD & Small)](y: Y): CC => bad[Y](y)\n";
  TEST_ERRORS_1(src, "function body isn't the result type");
}

// Constructability checks use the original (unrebound) subtype type parameter
// and enforce admits_only_concrete contravariantly so override checking stays
// aligned with reify's typearg_concrete_if_required.
TEST_F(TypeParamsTest, ConstructableOverrideUsesOriginalSubtypeConstraint)
{
  const char* ok_src =
    "trait val T1\n"
    "trait val T2\n"
    "class val C is (T1 & T2)\n"
    "  new val create() => None\n"
    "class val D is T1\n"
    "  new val create() => None\n"
    "interface val Super\n"
    "  fun f[B: C val, Y: ((C val | D val) & T2 val)](): None\n"
    "class val Sub\n"
    "  fun f[A: (C val | D val), X: (A & T2 val)](): None => None\n"
    "primitive P\n"
    "  fun check(s: Sub): Super => s\n";
  TEST_COMPILE(ok_src);

  TearDown();
  SetUp();

  // Sub's X: (C val | C val) admits only a concrete type argument, whereas
  // Super's X: ((C val | D val) & T2 val) does not guarantee concrete without
  // distribution (T2 has no constructor), so the override is rejected with
  // the admits-only-concrete diagnostic.
  const char* reject_src =
    "trait val T2\n"
    "class val C is T2\n"
    "  new val create() => None\n"
    "class val D\n"
    "interface val Super\n"
    "  fun f[X: ((C val | D val) & T2 val)](): U8\n"
    "class val Sub\n"
    "  fun f[X: (C val | C val)](): U8 => 3\n"
    "primitive P\n"
    "  fun check(s: Sub): Super => s\n";
  TEST_ERRORS_1(reject_src, "function body isn't the result type");
  ASSERT_TRUE(first_error_has_frame("admits only a concrete type argument"));
  ASSERT_TRUE(first_error_has_frame(
    "this type parameter's constraint doesn't guarantee a concrete type "
    "argument"));
  ASSERT_FALSE(first_error_has_frame("a union doesn't count"));
}

// Generic class R[T] whose X: (T | C val) becomes concrete when T = C val
// cannot be definitely refuted against Large's X: ((C val | D val) & T2 val)
// in reachability (which would omit R[C val] from Large's vtable); meanwhile a
// union constraint whose other member is provably uninhabited (FITS_NONE) still
// guarantees concrete so KeepsPart[Lone val] <: TakesPart[Lone val] compiles.
TEST_F(TypeParamsTest, NarrowedConcreteIsectInReachIsIndeterminateNotSilent)
{
  const char* src =
    "trait val T2\n"
    "class val C is T2\n"
    "  new val create() => None\n"
    "class val D\n"
    "interface val Large\n"
    "  fun box f[X: ((C val | D val) & T2 val)](): U8\n"
    "  fun box g(): U8\n"
    "class val R[T: Any val]\n"
    "  fun box f[X: (T | C val)](): U8 => 3\n"
    "  fun box g(): U8 => 3\n"
    "primitive P\n"
    "  fun up[T: Any val](r: R[T] val): Large val => r\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: Large val = P.up[C val](R[C val])\n"
    "    l.g()\n";
  DO(test_error(src, "reach"));
  ASSERT_EQ(errors_get_count(opt.check.errors), (size_t)1);
  ASSERT_NE(nullptr, strstr(errors_get_first(opt.check.errors)->msg,
    "cannot decide whether R[C val] is a subtype of Large"));

  TearDown();
  SetUp();

  const char* uninhab_union_ok_src =
    "trait Named\n"
    "class val Lone\n"
    "  new val create() => None\n"
    "interface TakesPart[C: Any #any]\n"
    "  fun put[A: ((C iso & Named val) | C)](x: A): U8\n"
    "class KeepsPart[C: Any #any]\n"
    "  new create() => None\n"
    "  fun put[A: C](x: C): U8 => 1\n"
    "primitive P\n"
    "  fun part[C: Any #any](x: KeepsPart[C]): TakesPart[C] => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: TakesPart[Lone val] = P.part[Lone val](KeepsPart[Lone val])\n"
    "    t.put[Lone val](Lone)\n";
  DO(test_compile(uninhab_union_ok_src, "reach"));
}

// Under CHECK_CAP_EQ, per-choice capability combination recovers precision
// after pre-distribution capset_cover widens {ref, val} to #read, while
// rejecting ((C #any | D #any) & A! & Any box) <: A when A can be C trn.
TEST_F(TypeParamsTest, PerChoiceCapabilityCombinationPrecisionAndSoundness)
{
  const char* valid_src =
    "trait T1\n"
    "interface val Super\n"
    "  fun f[X: (T1 #any & (Any ref | Any val))](): U8\n"
    "class val Sub\n"
    "  fun f[X: (T1 ref | T1 val)](): U8 => 1\n"
    "primitive P\n"
    "  fun check(s: Sub): Super => s\n";
  TEST_COMPILE(valid_src);

  TearDown();
  SetUp();

  const char* invalid_src =
    "class C\n"
    "class D\n"
    "interface val Super\n"
    "  fun f[A: (C trn | D box), X: ((C #any | D #any) & A! & Any box)](): U8\n"
    "class val Sub\n"
    "  fun f[A: (C trn | D box), X: A](): U8 => 1\n"
    "primitive P\n"
    "  fun check(s: Sub): Super => s\n";
  TEST_ERRORS_1(invalid_src, "function body isn't the result type");

  TearDown();
  SetUp();

  // Imprecise upper bounds in expand_isect_typeparam (such as capset_cover on
  // `{ref, val}`) are still sound upper bounds and must not abort expansion of
  // themselves or of exact sibling type parameters in an intersection.
  const char* imprecise_bounds_src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class D is T1\n"
    "primitive Check\n"
    "  fun f[A: ((C #any | D #any) & (Any ref | Any val)),\n"
    "    X: (A & T2 val)](x: X): C box\n"
    "  =>\n"
    "    x\n"
    "  fun g[A: (C val | D val), A1: T1 #send*, Y: (A1! & Any val),\n"
    "    X: (A & T2 val & Y)](x: X): C val\n"
    "  =>\n"
    "    x\n";
  TEST_COMPILE(imprecise_bounds_src);
}

// Single struct and bare lambda constraints are not treated as vacuous during
// normal type-checking, while a struct intersected with an interface is ruled
// out by name_rules_out.
TEST_F(TypeParamsTest, StructAndBareLambdaConstraintsAreNotVacuous)
{
  const char* struct_method_src =
    "struct S\n"
    "  var x: U8 = 0\n"
    "interface val Super\n"
    "  fun f[A: S ref](): U8\n"
    "class val Bad\n"
    "  fun f[A: S ref](): String => \"no\"\n"
    "primitive P\n"
    "  fun check(b: Bad): Super => b\n";
  TEST_ERRORS_1(struct_method_src, "function body isn't the result type");

  TearDown();
  SetUp();

  const char* struct_isect_src =
    "struct S\n"
    "  var x: U8 = 0\n"
    "interface I\n"
    "  fun m(): U8\n"
    "interface val Super\n"
    "  fun f[A: S ref, X: (A & I ref)](): U8\n"
    "class val Good\n"
    "  fun f[A: S ref, X: (A & I ref)](): String => \"vacuous\"\n"
    "primitive P\n"
    "  fun check(g: Good): Super => g\n";
  TEST_COMPILE(struct_isect_src);

  TearDown();
  SetUp();

  const char* bare_method_src =
    "interface val Super\n"
    "  fun f[A: @{(): None} val](): U8\n"
    "class val Bad\n"
    "  fun f[A: @{(): None} val](): String => \"no\"\n"
    "primitive P\n"
    "  fun check(b: Bad): Super => b\n";
  TEST_ERRORS_1(bare_method_src, "function body isn't the result type");
}

// Receiver capability checks for `this->` signatures skip capabilities
// incompatible with the supertype's receiver (`fun val` tests `val`, not
// `ref`) for both generic guarded methods and non-generic methods (including
// unguarded methods with `this->` only in the signature), and default witness
// checking selects the fallback specialization when definitely refuted.
TEST_F(TypeParamsTest, ReceiverCapCheckSkipsIncompatibleAndFindsDefaultWitness)
{
  const char* receiver_cap_src =
    "trait T1\n"
    "trait T2\n"
    "class Tag\n"
    "interface val SuperGen\n"
    "  fun val f[T: Any val](): Tag val\n"
    "  fun val f[T: Any val](): Tag val iftype T <: U8\n"
    "class val SubGen\n"
    "  let _t: Tag ref = Tag\n"
    "  fun box f[T: Any val](): this->Tag ref => _t\n"
    "  fun box f[T: Any val](): this->Tag ref iftype T <: U8 => _t\n"
    "class Cell[T: Any #any]\n"
    "interface SuperPlain\n"
    "  fun val f(): Tag val\n"
    "interface SuperPlainBox\n"
    "  fun box f(): Tag val\n"
    "interface SuperGenBox\n"
    "  fun box f[T: Any val](): Tag val\n"
    "class SubPlain[A: Any #any]\n"
    "  let _t: Tag ref = Tag\n"
    "  fun box f(): this->Tag ref => _t\n"
    "  fun box f(): Tag val iftype A <: Cell[this->Tag ref] ref => Tag\n"
    "interface SuperSigThis\n"
    "  fun box f(x: (this->T2 ref & this->T1 ref)): U8\n"
    "class SubSigThis\n"
    "  fun box f(x: U8): U8 => 1\n"
    "class Holder\n"
    "  let sg_s: SubGen val = SubGen\n"
    "  let sg_i: SuperGen val\n"
    "  let sgb_s: SubGen box = SubGen\n"
    "  let sgb_i: SuperGenBox box\n"
    "  let sp_s: SubPlain[Cell[Tag val] ref] box =\n"
    "    SubPlain[Cell[Tag val] ref]\n"
    "  let sp_i: SuperPlain box\n"
    "  let spb_s: SubPlain[Cell[Tag val] ref] box =\n"
    "    SubPlain[Cell[Tag val] ref]\n"
    "  let spb_i: SuperPlainBox box\n"
    "  let st_s: SubSigThis box = SubSigThis\n"
    "  let st_i: SuperSigThis box\n"
    "  new create(sg: SuperGen val, sgb: SuperGenBox box,\n"
    "    sp: SuperPlain box, spb: SuperPlainBox box,\n"
    "    st: SuperSigThis box)\n"
    "  =>\n"
    "    sg_i = sg; sgb_i = sgb; sp_i = sp; spb_i = spb; st_i = st\n";
  TEST_COMPILE(receiver_cap_src);

  {
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of("sg_s"), type_of("sg_i"),
      &stopped, &opt);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(stopped);
  }
  {
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of("sgb_s"), type_of("sgb_i"),
      &stopped, &opt);
    ASSERT_FALSE(ok);
    ASSERT_FALSE(stopped);
  }
  {
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of("sp_s"), type_of("sp_i"),
      &stopped, &opt);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(stopped);
  }
  {
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of("spb_s"), type_of("spb_i"),
      &stopped, &opt);
    ASSERT_FALSE(ok);
    ASSERT_FALSE(stopped);
  }
  {
    // Unguarded `fun box` with `this->` only in its signature is refuted
    // definitely via method_sig_has_this for receiver cap `ref`.
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of("st_s"), type_of("st_i"),
      &stopped, &opt);
    ASSERT_FALSE(ok);
    ASSERT_FALSE(stopped);
  }

  TearDown();
  SetUp();

  // Guarded default method genuinely fails for T = String (not covered by
  // T <: U8): reachability definitely refutes Sub <: Super and selects the
  // String specialization rather than U8 or indeterminate.
  const char* default_witness_src =
    "interface val Super\n"
    "  fun box f[T: Any val](): U8\n"
    "class val Sub\n"
    "  fun box f[T: Any val](): (U8 | String) => \"no\"\n"
    "  fun box f[T: Any val](): U8 iftype T <: U8 => 1\n"
    "primitive Check\n"
    "  fun test[A: Any val](): (U8 | String) => \"fallback\"\n"
    "  fun test[A: Any val](): U8 iftype A <: Super => 1\n"
    "  fun test[A: Any val](): String iftype A <: Any val => \"not-sub\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String = Check.test[Sub]()\n"
    "    None\n";
  DO(test_compile(default_witness_src, "reach"));
}

// Bound expansion and intersection simplification preserve a modified-subject
// wrapper (AST_FLAG_MODIFIED_SUBJECT / AST_FLAG_ALIASED_SUBJECT) without
// flattening or stripping its flag into an uninhabited intersection.
TEST_F(TypeParamsTest, IsectBoundExpansionPreservesModifiedSubjectWrapper)
{
  const char* src =
    "class C\n"
    "class D\n"
    "class Holder[A: (C iso | D iso)]\n"
    "  let a_iso: A\n"
    "  let a_aliased: A!\n"
    "  let cd_iso: (C iso | D iso)\n"
    "  let c_tag: C tag\n"
    "  let str: String\n"
    "  new create(a: A, aa: A!, cd: (C iso | D iso), ct: C tag, s: String) =>\n"
    "    a_iso = consume a; a_aliased = aa; cd_iso = consume cd\n"
    "    c_tag = ct; str = s\n";
  TEST_COMPILE(src);

  bool modified = false;
  ast_t* marked = typeparam_subject_right(type_of("c_tag"),
    type_of("a_aliased"), &modified);
  bool narrowed_sub = true;
  bool outer_sub = true;

  if(modified)
  {
    ast_t* narrowed = typeparam_narrowed_constraint(ast_dup(type_of("cd_iso")),
      marked, modified);

    // Without preserving AST_FLAG_MODIFIED_SUBJECT in simplify() and
    // expand_isect_bounds(), narrowed collapses to ((C iso | D iso) & C tag),
    // which typeparam_combine_constraint_caps rejects as
    // COMBINE_CAPS_IMPOSSIBLE and makes narrowed <: String hold vacuously.
    narrowed_sub = is_subtype_constraint(narrowed, type_of("str"), NULL, &opt);

    // Also test expand_isect_bounds when an outer intersection pairs a type
    // parameter with a sibling intersection carrying AST_FLAG_MODIFIED_SUBJECT.
    ast_t* outer = ast_from(narrowed, TK_ISECTTYPE);
    ast_append(outer, ast_dup(type_of("a_iso")));
    ast_append(outer, narrowed);
    outer_sub = is_subtype_constraint(outer, type_of("str"), NULL, &opt);
    ast_free_unattached(outer);
  } else {
    ast_free_unattached(marked);
  }

  ASSERT_TRUE(modified);
  ASSERT_FALSE(narrowed_sub);
  ASSERT_FALSE(outer_sub);
}

// Joint-witness soundness: when C2 fails the return-type check while
// satisfying SubDisjoint's earlier guard, and C1 fails that earlier guard
// while passing the return-type check, SubDisjoint <: SuperDisjoint stays
// indeterminate. Genuine default mismatches (parameter, constraint, and
// constructability) are definitely refuted, while a covariant bare method
// `fun @f` on a regular interface is not falsely rejected by bare-lambda
// exactness.
TEST_F(TypeParamsTest, JointWitnessSoundnessAndDefaultMethodChecks)
{
  const char* src =
    "trait val HasNew\n"
    "  new val create()\n"
    "class val C1 is HasNew\n"
    "  new val create() => None\n"
    "class val C2 is HasNew\n"
    "  new val create() => None\n"
    "interface val SuperDisjoint\n"
    "  fun box f[T: HasNew val](x: T): T\n"
    "  fun box f[T: HasNew val](x: T): C1 val iftype T <: (C1 val | C2 val)\n"
    "class val SubDisjoint\n"
    "  fun box f[T: HasNew val](x: T): T => x\n"
    "  fun box f[T: HasNew val](x: T): C1 val iftype T <: C2 val => C1\n"
    "interface val SuperParam\n"
    "  fun box f[T: Any val](x: (U8 | String)): U8\n"
    "class val SubParam\n"
    "  fun box f[T: Any val](x: U8): U8 => x\n"
    "  fun box f[T: Any val](x: (U8 | String)): U8 iftype T <: U8 => 1\n"
    "interface val SuperCons\n"
    "  fun box f[T: Any val](): U8\n"
    "class val SubCons\n"
    "  fun box f[T: U8](): U8 => 1\n"
    "  fun box f[T: Any val](): U8 iftype T <: U8 => 1\n"
    "interface val SuperConstruct\n"
    "  fun box f[T: (HasNew val | HasNew val)](): U8\n"
    "class val SubConstruct\n"
    "  fun box f[T: HasNew val](): U8 =>\n"
    "    let t = T\n"
    "    1\n"
    "  fun box f[T: HasNew val](): U8 iftype T <: C1 val => 1\n"
    "interface val SuperBareCov\n"
    "  fun @f[T: HasNew val](x: T): T\n"
    "  fun @f[T: HasNew val](x: T): (C1 val | None)\n"
    "    iftype T <: (C1 val | C2 val)\n"
    "class val SubBareCov\n"
    "  fun @f[T: HasNew val](x: T): T => x\n"
    "  fun @f[T: HasNew val](x: T): (C1 val | None) iftype T <: C2 val => C1\n"
    "class Holder\n"
    "  let dj_s: SubDisjoint val = SubDisjoint\n"
    "  let dj_i: SuperDisjoint val\n"
    "  let pm_s: SubParam val = SubParam\n"
    "  let pm_i: SuperParam val\n"
    "  let cn_s: SubCons val = SubCons\n"
    "  let cn_i: SuperCons val\n"
    "  let ct_s: SubConstruct val = SubConstruct\n"
    "  let ct_i: SuperConstruct val\n"
    "  let bc_s: SubBareCov val = SubBareCov\n"
    "  let bc_i: SuperBareCov val\n"
    "  new create(dj: SuperDisjoint val, pm: SuperParam val,\n"
    "    cn: SuperCons val, ct: SuperConstruct val, bc: SuperBareCov val)\n"
    "  =>\n"
    "    dj_i = dj; pm_i = pm; cn_i = cn; ct_i = ct; bc_i = bc\n";

  TEST_COMPILE(src);

  auto check = [&](const char* s, const char* i, bool expect_stopped)
  {
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of(s), type_of(i), &stopped, &opt);
    ASSERT_FALSE(ok) << s << " <: " << i;
    ASSERT_EQ(expect_stopped, stopped) << s << " <: " << i;
  };

  check("dj_s", "dj_i", true);
  check("pm_s", "pm_i", false);
  check("cn_s", "cn_i", false);
  check("ct_s", "ct_i", false);
  check("bc_s", "bc_i", true);
}

// is_typeparam_direct_sub_x_rec decomposes intersections inside unions so
// X <: ((X & I1 val) | T2 val) succeeds by proving X <: X directly and
// X <: I1 val via X's upper bound.
TEST_F(TypeParamsTest, TypeParamDirectSubIsectInsideUnion)
{
  const char* src =
    "interface val I1\n"
    "  fun m(): U8\n"
    "trait val T2\n"
    "primitive P\n"
    "  fun g[X: I1 val, Y: ((X & I1 val) | T2 val)](): U8 => 1\n"
    "  fun ok[X: I1 val](): U8 => g[X, X]()\n";
  TEST_COMPILE(src);
}

// Default method mismatch cannot definitely refute S <: Super when S's
// specialization covers every valid instantiation of Super's constraint (here
// K: C val and M: ((C | D) & T2) forces M = C, so K <: M always holds).
TEST_F(TypeParamsTest, CoveredDefaultMethodIsNotDefinitelyRefuted)
{
  const char* src =
    "trait val T1\n"
    "trait val T2\n"
    "class val C is (T1 & T2)\n"
    "class val D is T1\n"
    "interface val Super\n"
    "  fun box f[K: C val, M: ((C | D) & T2)](): U8\n"
    "class val S\n"
    "  fun box f[K: C val, M: ((C | D) & T2)](): (U8 | String) => \"\"\n"
    "  fun box f[K: C val, M: ((C | D) & T2)](): U8 iftype K <: M => 1\n"
    "class Pick[A: Any val]\n"
    "  fun box apply(): String => \"not a Super\"\n"
    "  fun box apply(): String iftype A <: Super => \"Super\"\n"
    "actor Main\n"
    "  new create(env: Env) => Pick[S].apply()\n";
  const char* errs[] = {
    "cannot decide whether S val is a subtype of Super val in this iftype "
    "condition",
    NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// typeparam_lower_inside preserves LOWER_SCAN_IMPRECISE even when
// constraint_cap returns a non-NULL lower bound cleanly.
TEST_F(TypeParamsTest, TypeParamLowerInsidePreservesScanImprecision)
{
  const char* src =
    "trait val T1\n"
    "class val C is T1\n"
    "class val D\n"
    "class Holder[B: ((C val & T1 val) | D val)]\n"
    "  let b_t: B\n"
    "  new create(b: B) => b_t = b\n";
  TEST_COMPILE(src);

  alias_memo_t* memo = NULL;
  bool imprecise = false;
  ast_t* res = typeparam_lower_inside(type_of("b_t"), &memo, &imprecise, &opt);
  bool has_res = (res != NULL);
  ast_free_unattached(res);
  alias_memo_free(memo);
  ASSERT_TRUE(has_res);
  ASSERT_TRUE(imprecise);
}

// Recursive tuple constraints (self-recursive and mutually recursive) must
// terminate in constraint_fits / choice_fits without stack overflow, and under
// closed sound refutation stop as indeterminate rather than definite false.
TEST_F(TypeParamsTest, RecursiveTupleConstraintTerminates)
{
  const char* src =
    "interface val IRecClosed\n"
    "  fun f[C: Any val, X: (C & Any val)](c: C): U8\n"
    "class val SRecClosed\n"
    "  fun f[C: Any val, X: String val](c: C): U8 => 0\n"
    "class Holder[A: Any val, B: Any val]\n"
    "  let a_t: A\n"
    "  let b_t: B\n"
    "  let u8_t: U8 = 0\n"
    "  let str_t: String = \"\"\n"
    "  let s_cl: SRecClosed val = SRecClosed\n"
    "  let i_cl: IRecClosed val\n"
    "  new create(a: A, b: B, ic: IRecClosed val) =>\n"
    "    a_t = a; b_t = b; i_cl = ic\n";
  TEST_COMPILE(src);

  ast_t* a_ref = type_of("a_t");
  ast_t* b_ref = type_of("b_t");
  ast_t* u8_t = type_of("u8_t");
  ast_t* str_t = type_of("str_t");

  // Self-recursive tuple constraint: A: (A, U8).
  ast_t* def_a = (ast_t*)ast_data(a_ref);
  ast_t* orig_a = ast_childidx(def_a, 1);
  ast_t* saved_a = ast_dup(orig_a);
  ast_t* self_tup = ast_from(a_ref, TK_TUPLETYPE);
  ast_append(self_tup, ast_dup(a_ref));
  ast_append(self_tup, ast_dup(u8_t));
  ast_replace(&orig_a, self_tup);

  ast_t* self_isect = ast_from(a_ref, TK_ISECTTYPE);
  ast_append(self_isect, ast_dup(a_ref));
  ast_append(self_isect, ast_dup(a_ref));
  bool self_ok = is_subtype_constraint(self_isect, str_t, NULL, &opt);
  ast_free_unattached(self_isect);

  // Closed sound refutation on a cyclic tuple constraint stops as
  // indeterminate rather than returning definite false.
  bool closed_ok = true;
  bool closed_stopped = false;
  {
    ast_t* i_def = (ast_t*)ast_data(type_of("i_cl"));
    ast_t* i_fun = ast_get(i_def, stringtab(opt.strtab, "f"));
    ast_t* ic_tp = ast_child(ast_childidx(i_fun, 2));
    ast_t* ic_cons = ast_childidx(ic_tp, 1);
    ast_t* saved_ic = ast_dup(ic_cons);
    ast_t* ic_ref = ast_childidx(ast_child(ast_childidx(i_fun, 3)), 1);
    ast_t* ic_tup = ast_from(ic_ref, TK_TUPLETYPE);
    ast_append(ic_tup, ast_dup(ic_ref));
    ast_append(ic_tup, ast_dup(u8_t));
    ast_replace(&ic_cons, ic_tup);

    ast_t* s_def = (ast_t*)ast_data(type_of("s_cl"));
    ast_t* s_fun = ast_get(s_def, stringtab(opt.strtab, "f"));
    ast_t* sc_tp = ast_child(ast_childidx(s_fun, 2));
    ast_t* sc_cons = ast_childidx(sc_tp, 1);
    ast_t* saved_sc = ast_dup(sc_cons);
    ast_t* sc_ref = ast_childidx(ast_child(ast_childidx(s_fun, 3)), 1);
    ast_t* sc_tup = ast_from(sc_ref, TK_TUPLETYPE);
    ast_append(sc_tup, ast_dup(sc_ref));
    ast_append(sc_tup, ast_dup(u8_t));
    ast_replace(&sc_cons, sc_tup);

    closed_ok = is_subtype_noting_guard(type_of("s_cl"), type_of("i_cl"),
      &closed_stopped, &opt);

    ast_t* cur_ic = ast_childidx(ic_tp, 1);
    ast_replace(&cur_ic, saved_ic);
    ast_t* cur_sc = ast_childidx(sc_tp, 1);
    ast_replace(&cur_sc, saved_sc);
  }

  // Mutually recursive tuple constraint: A: (B, U8), B: (A, U8).
  ast_t* def_b = (ast_t*)ast_data(b_ref);
  ast_t* orig_b = ast_childidx(def_b, 1);
  ast_t* saved_b = ast_dup(orig_b);
  ast_t* a_to_b = ast_from(a_ref, TK_TUPLETYPE);
  ast_append(a_to_b, ast_dup(b_ref));
  ast_append(a_to_b, ast_dup(u8_t));
  ast_t* cur_a = ast_childidx(def_a, 1);
  ast_replace(&cur_a, a_to_b);

  ast_t* b_to_a = ast_from(b_ref, TK_TUPLETYPE);
  ast_append(b_to_a, ast_dup(a_ref));
  ast_append(b_to_a, ast_dup(u8_t));
  ast_replace(&orig_b, b_to_a);

  ast_t* mut_isect = ast_from(a_ref, TK_ISECTTYPE);
  ast_append(mut_isect, ast_dup(a_ref));
  ast_append(mut_isect, ast_dup(b_ref));
  bool mut_ok = is_subtype_constraint(mut_isect, str_t, NULL, &opt);
  ast_free_unattached(mut_isect);

  // Restore original constraints before asserting or fixture teardown.
  cur_a = ast_childidx(def_a, 1);
  ast_replace(&cur_a, saved_a);
  ast_t* cur_b = ast_childidx(def_b, 1);
  ast_replace(&cur_b, saved_b);

  ASSERT_FALSE(self_ok);
  ASSERT_FALSE(closed_ok);
  ASSERT_TRUE(closed_stopped);
  ASSERT_FALSE(mut_ok);
}
