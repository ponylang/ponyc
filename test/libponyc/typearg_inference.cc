#include <gtest/gtest.h>
#include <platform.h>
#include <type/subtype.h>

#include "util.h"

#include <algorithm>
#include <string>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_COMPILE_IR(src) DO(test_compile(src, "ir"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_EQUIV(src, expect) DO(test_equiv(src, "expr", expect, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class TypeArgInferenceTest : public PassTest
{
protected:
  // Checks that `src` compiles, or gives the one error `error` if that isn't
  // NULL.
  void check_default_row(const std::string& src, const char* error)
  {
    TearDown();
    SetUp();

    if(error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), error);
    }
  }
};


// --- Simple inference from a single argument ---

TEST_F(TypeArgInferenceTest, SingleParam_DirectPosition)
{
  // foo(U8(1)) should infer A = U8
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, TwoParams_DirectPosition)
{
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), \"hello\")\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8, String val](U8(1), \"hello\")\n";

  TEST_EQUIV(inferred, explicit_form);
}


// --- Default-first rule ---

TEST_F(TypeArgInferenceTest, DefaultKept_WhenArgFits)
{
  // A has default U8; argument is U8 — default is kept.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = U8](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = U8](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultOverridden_WhenArgDoesNotFit)
{
  // A has default U8; argument is String — inferred type overrides default.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = U8](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(\"hello\")\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = U8](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[String val](\"hello\")\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_WhenItViolatesItsConstraint)
{
  // The arguments fit the default, (String iso | None), but the default has an
  // iso member, which #alias doesn't allow. The arguments decide B.
  const char* inferred =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B, also: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(String iso | None)].init(None, None)\n";

  const char* explicit_form =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B, also: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(String iso | None)].init[None](None, None)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_InferredTypeIsWidened)
{
  // Without the default, B is inferred as String ref, which isn't in the
  // constraint, and is widened to String box, which is.
  const char* inferred =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B, also: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String ref = String\n"
    "    Holder[(String iso | String box)].init(s, s)\n";

  const char* explicit_form =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B, also: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String ref = String\n"
    "    Holder[(String iso | String box)].init[String box](s, s)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_WhenItMeetsItsConstraint)
{
  // The default is wider than the argument, and is kept.
  const char* inferred =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B, also: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(String | None)].init(None, None)\n";

  const char* explicit_form =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B, also: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(String | None)].init[(String | None)](None, None)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_WhenConstraintNamesLaterTypeParam)
{
  // A's constraint names B. A's default meets it with B's default, U8.
  const char* inferred =
    "interface val Has[T]\n"
    "  fun has(): T\n"
    "primitive Item is Has[U8]\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[A: Has[B] = Has[U8], B: Any val = U8](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Item)\n";

  const char* explicit_form =
    "interface val Has[T]\n"
    "  fun has(): T\n"
    "primitive Item is Has[U8]\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[A: Has[B] = Has[U8], B: Any val = U8](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Has[U8], U8](Item)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultThatViolatesItsConstraint_LiteralArg)
{
  // Literals give no type for B, so the compiler uses the default.
  const char* src =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B, also: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(String iso | U8)].init(0, 1)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeArgInferenceTest, DefaultDropped_InferredTypeViolatesConstraint)
{
  // The argument fits the default, but neither the default nor the argument's
  // type meets the constraint. The error is about the argument's type.
  const char* src =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(String iso | None)].init(recover iso String end)\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  const char* frame[] = {
    "argument: String iso",
    "constraint: ((String iso | None val) & Any #alias)",
    "String iso is not in constraint Any #alias: iso is not in constraint "
      "#alias",
    "String iso is not a subtype of every element of ((String iso | None "
      "val) & Any #alias)",
    "'B' was inferred as String iso from this argument",
    NULL};
  const char** frames[] = {frame, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, DefaultDropped_NotConcreteForConstructable)
{
  // The default meets the constraint as a subtype, but a constraint with a
  // constructor needs a concrete type argument.
  const char* inferred =
    "interface val Make\n"
    "  new val create()\n"
    "primitive P\n"
    "primitive Q\n"
    "primitive Bar\n"
    "  fun foo[A: Make = (P | Q)](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(P)\n";

  const char* explicit_form =
    "interface val Make\n"
    "  new val create()\n"
    "primitive P\n"
    "primitive Q\n"
    "primitive Bar\n"
    "  fun foo[A: Make = (P | Q)](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[P](P)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_TupleParameter)
{
  // B is inferred from positions inside a tuple.
  const char* inferred =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: (B, B)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(String iso | None)].init((None, None))\n";

  const char* explicit_form =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: (B, B)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(String iso | None)].init[None]((None, None))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_NamesEarlierTypeParam)
{
  // B's default and constraint name A, which the first argument decides.
  const char* inferred =
    "class Pair[A, B: (A & Any #send) = A]\n"
    "  new create(a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: (String ref | None) = None\n"
    "    Pair(u, None)\n";

  const char* explicit_form =
    "class Pair[A, B: (A & Any #send) = A]\n"
    "  new create(a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: (String ref | None) = None\n"
    "    Pair[(String ref | None), None](u, None)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_CallInTheGenericItself)
{
  // The default names Y, and the type argument for Y names the X around the
  // call. That X is the same type parameter as the one being inferred.
  const struct { const char* def; const char* inferred; const char* written; }
    rows[] =
  {
    {"primitive P\n"
      "  fun h[Y: Any val, X: Any val = Named[Y]](y: Y, x: X): Array[X] =>\n"
      "    let xs = Array[X]\n",
      "h(x, C)", "h[X, Named[X]](x, C)"},
    {"primitive P\n"
      "  fun h[Y: Any val, X: Any val = Named[Y]](y: Y, x: X): Array[X] =>\n"
      "    let xs = Array[X]\n",
      "h(x, CV)", "h[X, Named[X]](x, CV)"},
    {"class val P[Y: Any val, X: Any val = Named[Y]]\n"
      "  new val create(y: Y, x: X) => None\n"
      "  fun h(x: X): Array[X] =>\n"
      "    let xs = Array[X]\n",
      "P(x, C)", "P[X, Named[X]](x, C)"},

    // No argument gives a type for X.
    {"primitive P\n"
      "  fun h[Y: Any val, X: Any val = Named[Y]](y: Y, x: (X | None) = None)\n"
      "    : Array[X]\n"
      "  =>\n"
      "    let xs = Array[X]\n",
      "h(x)", "h[(X | None), Named[(X | None)]](x)"}
  };

  for(const auto& row : rows)
  {
    std::string prelude = std::string(
      "interface val Named[T: Any val]\n"
      "  fun name(): String\n"
      "class C\n"
      "  new create() => None\n"
      "  fun name(): String => \"C\"\n"
      "class CV\n"
      "  new val create() => None\n"
      "  fun name(): String => \"CV\"\n") + row.def + "    ";
    std::string inferred = prelude + row.inferred + "\n    xs\n";
    std::string written = prelude + row.written + "\n    xs\n";
    SCOPED_TRACE(inferred);
    TearDown();
    SetUp();
    TEST_EQUIV(inferred.c_str(), written.c_str());
  }
}

TEST_F(TypeArgInferenceTest, DefaultDropped_NamesCallersTypeParam)
{
  // The default is the caller's own type parameter in a union.
  const char* inferred =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B) => None\n"
    "class M[K]\n"
    "  fun f() => Holder[(K | None)].init(None)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  new init[B: (A & Any #alias) = A](from: B) => None\n"
    "class M[K]\n"
    "  fun f() => Holder[(K | None)].init[None](None)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_CallInTheGenericItself)
{
  // A is inferred as a type that names the caller's own A, the same type
  // parameter as the one being inferred. B's constraint is still decided.
  const char* inferred =
    "class Pair[A, B: (A & Any #send) = A]\n"
    "  new create(a: A, b: B) => None\n"
    "  fun again() =>\n"
    "    let u: (A | None) = None\n"
    "    Pair(u, None)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class Pair[A, B: (A & Any #send) = A]\n"
    "  new create(a: A, b: B) => None\n"
    "  fun again() =>\n"
    "    let u: (A | None) = None\n"
    "    Pair[(A! | None), None](u, None)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_OtherArgForLaterTypeParam)
{
  // b's type says nothing about A.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Any val = U8](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Item, U8(1))\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Any val = U8](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Wide, U8](Item, U8(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_IsoArgForEarlierTypeParam)
{
  // b's type says nothing about A.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[B: Any #any, A: Any val = Wide](b: B, a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(recover iso String end, Item)\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[B: Any #any, A: Any val = Wide](b: B, a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[String iso, Wide](recover iso String end, Item)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_TupleWithLaterTypeParam)
{
  // Only the tuple's first element counts for A. The second, an iso^ value,
  // would drop the default.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Any #any](x: (A, B)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo((Item, recover iso String end))\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Any #any](x: (A, B)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Wide, String iso]((Item, recover iso String end))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_TupleWithUnboundTypeParam)
{
  // The arguments give no type for B, and the tuple's first element doesn't fit
  // A's default.
  const char* inferred =
    "primitive Item\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = U8, B: Any val = U8](x: (A, (B | None))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo((Item, None))\n";

  const char* explicit_form =
    "primitive Item\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = U8, B: Any val = U8](x: (A, (B | None))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Item, U8]((Item, None))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_TupleAliasArgument)
{
  // The argument's type is an alias for a tuple.
  const char* inferred =
    "primitive Item\n"
    "type ItemNone is (Item, None)\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = U8, B: Any val = U8](x: (A, (B | None))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: ItemNone = (Item, None)\n"
    "    Bar.foo(t)\n";

  const char* explicit_form =
    "primitive Item\n"
    "type ItemNone is (Item, None)\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = U8, B: Any val = U8](x: (A, (B | None))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: ItemNone = (Item, None)\n"
    "    Bar.foo[Item, U8](t)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_IsoWithUnboundTypeParam)
{
  // The arguments give no type for B, so only the iso^ element's own type
  // counts, and it fits A's default.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any #any = Any val, B: Any val = U8](x: (A, (B | None))) "
      "=> None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo((recover iso String end, None))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any #any = Any val, B: Any val = U8](x: (A, (B | None))) "
      "=> None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Any val, U8]((recover iso String end, None))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_GenericParamWithLaterTypeParam)
{
  // x fits Two[Wide, U8], with the type that x gives for B.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Two[X, Y]\n"
    "  fun x(): X\n"
    "  fun y(): Y\n"
    "primitive IsTwo is Two[Item, U8]\n"
    "  fun x(): Item => Item\n"
    "  fun y(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Any val](x: Two[A, B]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(IsTwo)\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Two[X, Y]\n"
    "  fun x(): X\n"
    "  fun y(): Y\n"
    "primitive IsTwo is Two[Item, U8]\n"
    "  fun x(): Item => Item\n"
    "  fun y(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Any val](x: Two[A, B]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Wide, U8](IsTwo)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_GenericParamWithLaterTypeParam)
{
  // Cell[Item, U8] isn't a Cell[Wide, U8].
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "class Cell[X, Y]\n"
    "  new create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Any val](x: Cell[A, B]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Cell[Item, U8])\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "class Cell[X, Y]\n"
    "  new create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Any val](x: Cell[A, B]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Item, U8](Cell[Item, U8])\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralFitsOnlyInferredType)
{
  // The literal can't take its type from Any val.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), 2)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), 2)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ViolatesConstraintOnLaterTypeParam)
{
  // A's constraint names B. With the type that b gives for B, A's default
  // violates it.
  const char* inferred =
    "primitive Item\n"
    "interface val Has[T]\n"
    "  fun got(): T\n"
    "primitive HasItem is Has[Item]\n"
    "  fun got(): Item => Item\n"
    "primitive Bar\n"
    "  fun foo[A: Has[B] = Has[(Item | None)], B: Any val](a: A, b: B) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(HasItem, Item)\n";

  const char* explicit_form =
    "primitive Item\n"
    "interface val Has[T]\n"
    "  fun got(): T\n"
    "primitive HasItem is Has[Item]\n"
    "  fun got(): Item => Item\n"
    "primitive Bar\n"
    "  fun foo[A: Has[B] = Has[(Item | None)], B: Any val](a: A, b: B) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[HasItem, Item](HasItem, Item)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ViolatesConstraintOnLaterDefault)
{
  // A's default meets its constraint with the type that b gives for B, but not
  // with B's own default, which B keeps.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Eats[T]\n"
    "  fun eat(t: T)\n"
    "primitive EatsWide is Eats[Wide]\n"
    "  fun eat(t: Wide) => None\n"
    "primitive Bar\n"
    "  fun foo[A: Eats[B] = Eats[Item], B: Any val = Wide](a: A, b: B) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(EatsWide, Item)\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Eats[T]\n"
    "  fun eat(t: T)\n"
    "primitive EatsWide is Eats[Wide]\n"
    "  fun eat(t: Wide) => None\n"
    "primitive Bar\n"
    "  fun foo[A: Eats[B] = Eats[Item], B: Any val = Wide](a: A, b: B) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[EatsWide, Wide](EatsWide, Item)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ViolatesConstraintOnUnboundParam)
{
  // The arguments give no type for B, which keeps its default. A's default
  // violates its constraint with that.
  const char* inferred =
    "primitive Item\n"
    "interface val Has[T]\n"
    "  fun got(): T\n"
    "primitive HasItem is Has[Item]\n"
    "  fun got(): Item => Item\n"
    "primitive Bar\n"
    "  fun foo[A: Has[B] = Has[(Item | None)], B: Any val = Item](a: A) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(HasItem)\n";

  const char* explicit_form =
    "primitive Item\n"
    "interface val Has[T]\n"
    "  fun got(): T\n"
    "primitive HasItem is Has[Item]\n"
    "  fun got(): Item => Item\n"
    "primitive Bar\n"
    "  fun foo[A: Has[B] = Has[(Item | None)], B: Any val = Item](a: A) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[HasItem, Item](HasItem)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_IsoMeetsConstraintOnLaterTypeParam)
{
  // HC iso meets A's constraint with the type that b gives for B, so the iso^
  // argument infers iso.
  const char* inferred =
    "primitive Item\n"
    "interface val Has[T]\n"
    "  fun got(): T\n"
    "class HC is Has[Item]\n"
    "  fun got(): Item => Item\n"
    "primitive Bar\n"
    "  fun foo[A: Has[B] #any = Has[Item] val, B: Any val](a: A, b: B) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(recover iso HC end, Item)\n";

  const char* explicit_form =
    "primitive Item\n"
    "interface val Has[T]\n"
    "  fun got(): T\n"
    "class HC is Has[Item]\n"
    "  fun got(): Item => Item\n"
    "primitive Bar\n"
    "  fun foo[A: Has[B] #any = Has[Item] val, B: Any val](a: A, b: B) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[HC iso, Item](recover iso HC end, Item)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ConstructorTypeParamInTuple)
{
  // The constructor's own type parameter M has no type yet. The tuple's first
  // element doesn't fit A's default.
  const char* inferred =
    "class C[A: Any #any = U8]\n"
    "  new create[M: Any #any](x: (A, M)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C((env, env))\n";

  const char* explicit_form =
    "class C[A: Any #any = U8]\n"
    "  new create[M: Any #any](x: (A, M)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[Env]((env, env))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ConstructorTypeParamInGeneric)
{
  // Cell[Item, U8] gives M, and isn't a Cell[U8, U8].
  const char* inferred =
    "primitive Item\n"
    "class Cell[X, Y]\n"
    "  new create() => None\n"
    "class C[A: Any #any = U8]\n"
    "  new create[M: Any #any](x: Cell[A, M]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C(Cell[Item, U8])\n";

  const char* explicit_form =
    "primitive Item\n"
    "class Cell[X, Y]\n"
    "  new create() => None\n"
    "class C[A: Any #any = U8]\n"
    "  new create[M: Any #any](x: Cell[A, M]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[Item](Cell[Item, U8])\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_IsoWithConstructorTypeParam)
{
  // x names the constructor's own type parameter M, so only the iso^ element's
  // own type counts, and it fits A's default.
  const char* inferred =
    "class C[A: Any #any = Any val]\n"
    "  new create[M: Any #any](x: (M, A)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C((env, recover iso String end))\n";

  const char* explicit_form =
    "class C[A: Any #any = Any val]\n"
    "  new create[M: Any #any](x: (M, A)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[Any val]((env, recover iso String end))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorTypeParamFromOtherArg)
{
  // x gives M an exact type, but M keeps its own default, so that type can't
  // rule out A's default for y.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Two[X, Y]\n"
    "  fun x(): X\n"
    "  fun y(): Y\n"
    "primitive IsTwo is Two[Item, U8]\n"
    "  fun x(): Item => Item\n"
    "  fun y(): U8 => 0\n"
    "class C[A: Any #any = Wide]\n"
    "  new create[M: Any #any = Any val](x: Two[A, M], y: (A | M)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C(IsTwo, None)\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Two[X, Y]\n"
    "  fun x(): X\n"
    "  fun y(): Y\n"
    "primitive IsTwo is Two[Item, U8]\n"
    "  fun x(): Item => Item\n"
    "  fun y(): U8 => 0\n"
    "class C[A: Any #any = Wide]\n"
    "  new create[M: Any #any = Any val](x: Two[A, M], y: (A | M)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[Wide](IsTwo, None)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorTypeParamFromOtherElement)
{
  // The tuple's first element gives M an exact type, but M keeps its own
  // default, so that type can't rule out A's default for the second.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Two[X, Y]\n"
    "  fun x(): X\n"
    "  fun y(): Y\n"
    "primitive IsTwo is Two[Item, U8]\n"
    "  fun x(): Item => Item\n"
    "  fun y(): U8 => 0\n"
    "class C[A: Any #any = Wide]\n"
    "  new create[M: Any #any = Any val](x: (Two[A, M], (A | M))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C((IsTwo, None))\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Two[X, Y]\n"
    "  fun x(): X\n"
    "  fun y(): Y\n"
    "primitive IsTwo is Two[Item, U8]\n"
    "  fun x(): Item => Item\n"
    "  fun y(): U8 => 0\n"
    "class C[A: Any #any = Wide]\n"
    "  new create[M: Any #any = Any val](x: (Two[A, M], (A | M))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[Wide]((IsTwo, None))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_LaterConstraintNeedsInferredType)
{
  // a fits A's default, so A is Wide, although EatsItem needs A to be Item.
  const char* src =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "interface val Eats[T]\n"
    "  fun eat(t: T)\n"
    "primitive EatsItem is Eats[Item]\n"
    "  fun eat(t: Item) => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Wide, B: Eats[A]](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Item, EatsItem)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(TypeArgInferenceTest, DefaultKept_LiteralFitsIt)
{
  // The literal can take its type only from the default's U8.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U8 | String)](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(\"x\", 2)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U8 | String)](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[(U8 | String)](\"x\", 2)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_TupleLiteralFitsIt)
{
  // The tuple of literals takes its type from (U8, U8).
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U8 | U16 | (U8, U8))](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), (3, 4))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U8 | U16 | (U8, U8))](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[(U8 | U16 | (U8, U8))](U8(1), (3, 4))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ControlBlockLiteral)
{
  // Neither branch can take its type from Any val.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), if true then 2 else 3 end)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), if true then 2 else 3 end)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ParameterTypeAliasArgument)
{
  // a gives a type for A. x doesn't, because its type is an alias, but it rules
  // out A's default.
  const char* inferred =
    "primitive Item\n"
    "type P2[X, Y] is (X, (Y | None))\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = (U8 | Item), B: Any val = U8](a: A, x: "
      "P2[Cell[A], B])\n"
    "  =>\n"
    "    None\n"
    "class val Cell[T]\n"
    "  new val create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Item, (Cell[Item], None))\n";

  const char* explicit_form =
    "primitive Item\n"
    "type P2[X, Y] is (X, (Y | None))\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = (U8 | Item), B: Any val = U8](a: A, x: "
      "P2[Cell[A], B])\n"
    "  =>\n"
    "    None\n"
    "class val Cell[T]\n"
    "  new val create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Item, U8](Item, (Cell[Item], None))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorTypeParamWithDefault)
{
  // x gives M an exact type, U8, with which it doesn't fit A's default. M keeps
  // its own default, with which it does.
  const char* inferred =
    "primitive Item\n"
    "interface val Get[X, Y]\n"
    "  fun get(): (X | Y)\n"
    "primitive IsGet is Get[Item, U8]\n"
    "  fun get(): (Item | U8) => Item\n"
    "class C[A: Any val = None]\n"
    "  new create[M: Any val = Any val](x: Get[A, M]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C(IsGet)\n";

  const char* explicit_form =
    "primitive Item\n"
    "interface val Get[X, Y]\n"
    "  fun get(): (X | Y)\n"
    "primitive IsGet is Get[Item, U8]\n"
    "  fun get(): (Item | U8) => Item\n"
    "class C[A: Any val = None]\n"
    "  new create[M: Any val = Any val](x: Get[A, M]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[None](IsGet)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_WrittenConstructorTypeArg)
{
  // x gives M an exact type, U8, with which it doesn't fit A's default. It does
  // with the type argument that the call writes for M.
  const char* inferred =
    "primitive Item\n"
    "interface val Get[X, Y]\n"
    "  fun get(): (X | Y)\n"
    "primitive IsGet is Get[Item, U8]\n"
    "  fun get(): (Item | U8) => Item\n"
    "class C[A: Any val = None]\n"
    "  new create[M: Any val](x: Get[A, M]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.create[Any val](IsGet)\n";

  const char* explicit_form =
    "primitive Item\n"
    "interface val Get[X, Y]\n"
    "  fun get(): (X | Y)\n"
    "primitive IsGet is Get[Item, U8]\n"
    "  fun get(): (Item | U8) => Item\n"
    "class C[A: Any val = None]\n"
    "  new create[M: Any val](x: Get[A, M]) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[None].create[Any val](IsGet)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_OtherDefaultViolatesConstraint)
{
  // B's default violates B's constraint. A's default violates A's constraint
  // only with B's default, so it is kept once B's is dropped.
  const char* inferred =
    "primitive Item\n"
    "interface val Eats[T]\n"
    "  fun eat(t: T)\n"
    "primitive EatsItem is Eats[Item]\n"
    "  fun eat(t: Item) => None\n"
    "primitive Bar\n"
    "  fun foo[A: Eats[B] = Eats[Item], B: (Item | None) = Any val](a: A, "
      "b: B) =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(EatsItem, Item)\n";

  const char* explicit_form =
    "primitive Item\n"
    "interface val Eats[T]\n"
    "  fun eat(t: T)\n"
    "primitive EatsItem is Eats[Item]\n"
    "  fun eat(t: Item) => None\n"
    "primitive Bar\n"
    "  fun foo[A: Eats[B] = Eats[Item], B: (Item | None) = Any val](a: A, "
      "b: B) =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Eats[Item], Item](EatsItem, Item)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ThenLaterDefaultNamesCallersParam)
{
  // Without its default, A is the caller's own B. B's default then names the
  // type parameter being inferred, so B's type comes from its argument.
  const char* inferred =
    "primitive Item\n"
    "interface val Eats[T]\n"
    "  fun eat(t: T)\n"
    "primitive EatsItem is Eats[Item]\n"
    "  fun eat(t: Item) => None\n"
    "class Trio[A: Any val = Any box, B: Eats[C] = (A | None),\n"
    "  C: (Item | None) = Any val]\n"
    "  new create(a: A, b: B, c: C) => None\n"
    "  fun again(b: B) =>\n"
    "    Trio(b, EatsItem, Item)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "primitive Item\n"
    "interface val Eats[T]\n"
    "  fun eat(t: T)\n"
    "primitive EatsItem is Eats[Item]\n"
    "  fun eat(t: Item) => None\n"
    "class Trio[A: Any val = Any box, B: Eats[C] = (A | None),\n"
    "  C: (Item | None) = Any val]\n"
    "  new create(a: A, b: B, c: C) => None\n"
    "  fun again(b: B) =>\n"
    "    Trio[B, EatsItem, Item](b, EatsItem, Item)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ThenInferredTypeViolatesConstraint)
{
  // Without its default, A is the caller's own B, and B's default names the
  // type parameter being inferred. B's inferred type violates its constraint.
  const char* src =
    "class Pair[A: Any val = Any box, B: Any val = (A | None)]\n"
    "  new create(a: A, b: B) => None\n"
    "  fun again(b: B) =>\n"
    "    let s: String ref = String\n"
    "    Pair(b, s)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERROR(src);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralInUnionParameter)
{
  // 2 can't take its type from (Any val | None).
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: (A | None)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), 2)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: (A | None)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), 2)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_NegatedLiteral)
{
  // -2 can't take its type from Any val.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(I8(1), -2)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[I8](I8(1), -2)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralInTupleParameter)
{
  // 2 can't take its type from Any val.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: (A, String)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), (2, \"x\"))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: (A, String)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), (2, \"x\"))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_NumberDoesNotFitTupleDefault)
{
  // 2 can't take its type from the tuple, and can be a U8 or a U16.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U8 | U16 | (U8, U8))](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), 2)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U8 | U16 | (U8, U8))](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), 2)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_NamesDefaultThatViolatesConstraint)
{
  // B's default names A, and violates B's constraint only with A's default,
  // which violates A's constraint. B's is kept once A's is dropped.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "  fun got(): U8 => 0\n"
    "interface val Has[T]\n"
    "  fun got(): T\n"
    "interface val Src[T]\n"
    "  fun src(): T\n"
    "interface val SrcItem\n"
    "  fun src(): Item\n"
    "primitive Impl\n"
    "  fun src(): Item => Item\n"
    "primitive Bar\n"
    "  fun foo[C: Any val = U8, A: Has[C] = Wide, B: SrcItem = Src[A]](a: A,\n"
    "    b: B, c: C)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Item, Impl, U8(1))\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "  fun got(): U8 => 0\n"
    "interface val Has[T]\n"
    "  fun got(): T\n"
    "interface val Src[T]\n"
    "  fun src(): T\n"
    "interface val SrcItem\n"
    "  fun src(): Item\n"
    "primitive Impl\n"
    "  fun src(): Item => Item\n"
    "primitive Bar\n"
    "  fun foo[C: Any val = U8, A: Has[C] = Wide, B: SrcItem = Src[A]](a: A,\n"
    "    b: B, c: C)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8, Item, Src[Item]](Item, Impl, U8(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_TypedElementBesideLiteral)
{
  // Array[U8] isn't an Array[Any val].
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: (Array[A], U8)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), (Array[U8], 2))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: (Array[A], U8)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), (Array[U8], 2))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_TypedBranchBesideLiteral)
{
  // Array[U8] isn't an Array[Any val].
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: (Array[A] | U8)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), if true then Array[U8] else 2 end)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val](a: A, b: (Array[A] | U8)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), if true then Array[U8] else 2 end)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralBesideUnboundTypeParam)
{
  // 2 can't take its type from Any val. The arguments give no type for B, so 3
  // doesn't count.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = U8](a: A, b: (A, B)) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), (2, 3))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = U8](a: A, b: (A, B)) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8, U8](U8(1), (2, 3))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_TypedElementFitsLaterDefault)
{
  // c fits both defaults. It doesn't fit A's default with the type that b gives
  // for B, but B keeps its default.
  const char* inferred =
    "class val Both[X: Any val, Y: Any val]\n"
    "  new val create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = Any val](a: A, b: B,\n"
    "    c: (Both[A, B], U8))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), U8(2), (Both[Any val, Any val], 2))\n";

  const char* explicit_form =
    "class val Both[X: Any val, Y: Any val]\n"
    "  new val create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = Any val](a: A, b: B,\n"
    "    c: (Both[A, B], U8))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Any val, Any val](U8(1), U8(2), "
      "(Both[Any val, Any val], 2))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_TypedElementFitsNoLaterType)
{
  // c fits A's default neither with B's default nor with the type that b gives
  // for B.
  const char* inferred =
    "class val Both[X: Any val, Y: Any val]\n"
    "  new val create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = Any val](a: A, b: B,\n"
    "    c: (Both[A, B], U8))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), U8(2), (Both[U8, U8], 2))\n";

  const char* explicit_form =
    "class val Both[X: Any val, Y: Any val]\n"
    "  new val create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = Any val](a: A, b: B,\n"
    "    c: (Both[A, B], U8))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8, U8](U8(1), U8(2), (Both[U8, U8], 2))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralBesideLaterDefault)
{
  // The arguments give no type for B, so it is U8 or None, and 2 can be a U8 or
  // a U16.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U16 | None), B: Any val = (U8 | None)](a: A,\n"
    "    b: (A | B))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(None, 2)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U16 | None), B: Any val = (U8 | None)](a: A,\n"
    "    b: (A | B))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[None, (U8 | None)](None, 2)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralBesideLaterInferredType)
{
  // B is U8, because b doesn't fit its default. 2 can then be a U16 or a U8
  // with A's default.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U16 | None), B: Any val = None](a: A, b: B,\n"
    "    c: (A | B))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(None, U8(1), 2)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = (U16 | None), B: Any val = None](a: A, b: B,\n"
    "    c: (A | B))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[None, U8](None, U8(1), 2)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralBesideRejectedDefault)
{
  // B's default violates its constraint, so B is Item. Cell[Wide] then fits c
  // only if A is Wide.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "interface val Got\n"
    "  fun got(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "  fun got(): U8 => 0\n"
    "class val Cell[X: Any val]\n"
    "  new val create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Got = Wide](a: A, b: B,\n"
    "    c: ((Cell[A] | Cell[B]), U8))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let w: Wide = Item\n"
    "    Bar.foo(w, Item, (Cell[Wide], 2))\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "interface val Got\n"
    "  fun got(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "  fun got(): U8 => 0\n"
    "class val Cell[X: Any val]\n"
    "  new val create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Got = Wide](a: A, b: B,\n"
    "    c: ((Cell[A] | Cell[B]), U8))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let w: Wide = Item\n"
    "    Bar.foo[Wide, Item](w, Item, (Cell[Wide], 2))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_LiteralBesideMixedLaterTypes)
{
  // B keeps its default, and C doesn't. d fits A's default only with both.
  const char* inferred =
    "class val Three[X: Any val, Y: Any val, Z: Any val]\n"
    "  new val create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = Any val, C: Any val = U16](\n"
    "    a: A, b: B, c: C, d: (Three[A, B, C], U8))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: Three[Any val, Any val, U8] = Three[Any val, Any val, U8]\n"
    "    Bar.foo(U8(1), U8(2), U8(3), (t, 2))\n";

  const char* explicit_form =
    "class val Three[X: Any val, Y: Any val, Z: Any val]\n"
    "  new val create() => None\n"
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = Any val, C: Any val = U16](\n"
    "    a: A, b: B, c: C, d: (Three[A, B, C], U8))\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: Three[Any val, Any val, U8] = Three[Any val, Any val, U8]\n"
    "    Bar.foo[Any val, Any val, U8](U8(1), U8(2), U8(3), (t, 2))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralForDefaultThatNamesIt)
{
  // The arguments give no type for C, so it is B, and B is A. 2 can't take its
  // type from Any val.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = A, C: Any val = B](a: A, "
      "c: C)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), 2)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = A, C: Any val = B](a: A, "
      "c: C)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8, U8, U8](U8(1), 2)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralForKeptDefaultThatNamesIt)
{
  // 3 can't take its type from Any val, B's default. B's default is A, so
  // dropping A's default is enough.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = A](a: A, b: B, c: B) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (U8 | None) = U8(1)\n"
    "    Bar.foo(x, None, 3)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val = Any val, B: Any val = A](a: A, b: B, c: B) => "
      "None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (U8 | None) = U8(1)\n"
    "    Bar.foo[(U8 | None), (U8 | None)](x, None, 3)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_ConstraintDependsOnViolatingDefault)
{
  // A's default violates its constraint. C's constraint names B, whose default
  // names A, so C's default meets it once A's default is dropped.
  const char* inferred =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "interface val Got\n"
    "  fun got(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "  fun got(): U8 => 0\n"
    "interface val Src[T: Any val]\n"
    "  fun src(): T\n"
    "interface val Eats[T: Any val]\n"
    "  fun eat(t: T)\n"
    "interface val EatsSrcItem\n"
    "  fun eat(t: Src[Item])\n"
    "primitive Impl\n"
    "  fun eat(t: Src[Item]) => None\n"
    "primitive Bar\n"
    "  fun foo[C: Eats[B] = EatsSrcItem, A: Got = Wide, B: Any val = Src[A]](\n"
    "    c: C, a: A)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Impl, Item)\n";

  const char* explicit_form =
    "interface val Wide\n"
    "  fun has(): U8\n"
    "interface val Got\n"
    "  fun got(): U8\n"
    "primitive Item is Wide\n"
    "  fun has(): U8 => 0\n"
    "  fun got(): U8 => 0\n"
    "interface val Src[T: Any val]\n"
    "  fun src(): T\n"
    "interface val Eats[T: Any val]\n"
    "  fun eat(t: T)\n"
    "interface val EatsSrcItem\n"
    "  fun eat(t: Src[Item])\n"
    "primitive Impl\n"
    "  fun eat(t: Src[Item]) => None\n"
    "primitive Bar\n"
    "  fun foo[C: Eats[B] = EatsSrcItem, A: Got = Wide, B: Any val = Src[A]](\n"
    "    c: C, a: A)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[EatsSrcItem, Item, Src[Item]](Impl, Item)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_ConstraintNamesOwnViewpoint)
{
  // B's default names B as a viewpoint, which makes no difference to a U8. P's
  // constraint names B.
  const char* inferred =
    "interface val Got\n"
    "  fun got(): U8\n"
    "interface val Has[X: Any val]\n"
    "  fun has(): X\n"
    "primitive Item\n"
    "  fun got(): U8 => 0\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[P: Has[B] = Any val, Q: Got = Any val, A: Any val = U8,\n"
    "    B: Con val = B->A](p: P, q: Q)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(Item, Item)\n";

  const char* explicit_form =
    "interface val Got\n"
    "  fun got(): U8\n"
    "interface val Has[X: Any val]\n"
    "  fun has(): X\n"
    "primitive Item\n"
    "  fun got(): U8 => 0\n"
    "  fun has(): U8 => 0\n"
    "primitive Bar\n"
    "  fun foo[P: Has[B] = Any val, Q: Got = Any val, A: Any val = U8,\n"
    "    B: Con val = B->A](p: P, q: Q)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[Item, Item, U8, U8](Item, Item)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, LiteralMisfitsDefaultWithOwnViewpoint)
{
  // B's default names B as a viewpoint, which makes no difference to a U8.
  const char* src =
    "primitive Bar\n"
    "  fun foo[T: Any val = Any val, A: Any val = U8, B: Any val = "
      "B->A](t: T,\n"
    "    b: B)\n"
    "  =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), 1.5)\n";

  TEST_ERROR(src);
}

TEST_F(TypeArgInferenceTest, Widened_ConstructorCallInTheGenericItself)
{
  // A is inferred as a type that names the caller's own A. B's constraint is
  // still decided, so String ref is widened to fit it.
  const char* inferred =
    "class Pair[A, B: (A & Any #send)]\n"
    "  new create(a: A, b: B) => None\n"
    "  fun again(s: String ref) =>\n"
    "    let u: (A | String tag) = s\n"
    "    Pair(u, s)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class Pair[A, B: (A & Any #send)]\n"
    "  new create(a: A, b: B) => None\n"
    "  fun again(s: String ref) =>\n"
    "    let u: (A | String tag) = s\n"
    "    Pair[(A! | String tag), String tag](u, s)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_MethodCallInTheGenericItself)
{
  // As a method's own type parameters, not a class's.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A, B: (A & Any #send)](a: A, b: B) =>\n"
    "    let s: String ref = String\n"
    "    let u: (A | String tag) = s\n"
    "    foo(u, s)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A, B: (A & Any #send)](a: A, b: B) =>\n"
    "    let s: String ref = String\n"
    "    let u: (A | String tag) = s\n"
    "    foo[(A! | String tag), String tag](u, s)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_CallersOwnTypeParamInMethod)
{
  // b's type is the caller's own B. It doesn't meet (Any tag | None), and B tag
  // does.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any #share, B: (A | None)](a: A, b: B) =>\n"
    "    let v: Any tag = None\n"
    "    foo(v, b)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeArgInferenceTest, Widened_CallersOwnTypeParamInIftype)
{
  // As in a method, with a B that the iftype narrows.
  const char* src =
    "class Pair[A: Any #share, B: (A | None)]\n"
    "  new create(a: A, b: B) => None\n"
    "  fun again(v: Any tag, b: B) =>\n"
    "    iftype B <: String val then\n"
    "      Pair(v, b)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeArgInferenceTest, NotWidened_CallersOwnTypeParams)
{
  // With A for A, the caller's own B meets B's constraint.
  const char* inferred =
    "class Pair[A: Any #share, B: (A | None)]\n"
    "  new create(a: A, b: B) => None\n"
    "  fun again(a: A, b: B) =>\n"
    "    Pair(a, b)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class Pair[A: Any #share, B: (A | None)]\n"
    "  new create(a: A, b: B) => None\n"
    "  fun again(a: A, b: B) =>\n"
    "    Pair[A, B](a, b)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_UnionToConcreteType)
{
  // (C ref | C val) satisfies the constraint, but A needs a concrete type.
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call(u: (C ref | C val)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call(u: (C ref | C val)) =>\n"
    "    foo[C box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_NestedUnionToConcreteType)
{
  // The alias puts a union in the union.
  const char* inferred =
    "type Shared is (C val | C trn)\n"

    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call(u: (C ref | Shared)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "type Shared is (C val | C trn)\n"

    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call(u: (C ref | Shared)) =>\n"
    "    foo[C box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_NestedUnionIsFlat)
{
  // With box, C ref is C box and Either is (C box | D box), so C box would be
  // in the union twice.
  const char* src =
    "class C\n"
    "class D\n"
    "type Either is (C val | D val)\n"

    "primitive Bar\n"
    "  fun foo[A: (C box | D box)](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (C ref | Either)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[(C box | D box)] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_UnionWithAliasInTypeArgument)
{
  // The members have the same type argument, written in two ways.
  const char* inferred =
    "type Num is U8\n"

    "class G[T: Any #any]\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: G[U8] #read](a: A) => None\n"
    "  fun call(u: (G[Num] ref | G[U8] val)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "type Num is U8\n"

    "class G[T: Any #any]\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: G[U8] #read](a: A) => None\n"
    "  fun call(u: (G[Num] ref | G[U8] val)) =>\n"
    "    foo[G[Num] box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_UnionWithReorderedTypeArgument)
{
  const char* inferred =
    "class G[T: Any #any]\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: G[(U8 | None)] #read](a: A) => None\n"
    "  fun call(u: (G[(U8 | None)] ref | G[(None | U8)] val)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class G[T: Any #any]\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: G[(U8 | None)] #read](a: A) => None\n"
    "  fun call(u: (G[(U8 | None)] ref | G[(None | U8)] val)) =>\n"
    "    foo[G[(U8 | None)] box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_UnionWithLambdaTypeArgument)
{
  // Each lambda type that is written has an interface of its own.
  const char* src =
    "class G[T: Any #any]\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: G[{(U8)} val] #read](a: A) => None\n"
    "  fun call(u: (G[{(U8)} val] ref | G[{(U8)} val] val)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeArgInferenceTest, Widened_TypeParamThatIsOtherMember)
{
  // T box and C box are the same type.
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call[T: C ref](u: (T | C val)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call[T: C ref](u: (T | C val)) =>\n"
    "    foo[C box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_TypeParamAfterOtherMember)
{
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call[T: C ref](u: (C val | T)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call[T: C ref](u: (C val | T)) =>\n"
    "    foo[C box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_TypeParamNarrowedToOtherMember)
{
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call[T: (C ref | C val)](t: T, c: C ref) =>\n"
    "    iftype T <: C val then\n"
    "      let u: (T | C ref) = c\n"
    "      foo(u)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call[T: (C ref | C val)](t: T, c: C ref) =>\n"
    "    iftype T <: C val then\n"
    "      let u: (T | C ref) = c\n"
    "      foo[C box](u)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_TwoTypeParamsThatAreOtherMember)
{
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call[T: C ref, U: C ref](u: (T | U | C val)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"
    "  fun call[T: C ref, U: C ref](u: (T | U | C val)) =>\n"
    "    foo[C box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_TypeParamWithUnionInNarrowedBound)
{
  // G[I1] and G[I2] are subtypes of each other, so T can still be either of
  // them. Its bound has a union in it.
  const char* inferred =
    "interface I1\n"
    "  fun n(): U8\n"

    "interface I2\n"
    "  fun n(): U8\n"

    "class D\n"

    "class G[T: Any #any]\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: G[I1] #read](a: A) => None\n"
    "  fun call[T: (G[I1] ref | D ref)](t: T, c: G[I1] val) =>\n"
    "    iftype T <: G[I2] ref then\n"
    "      let u: (T | G[I1] val) = c\n"
    "      foo(u)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "interface I1\n"
    "  fun n(): U8\n"

    "interface I2\n"
    "  fun n(): U8\n"

    "class D\n"

    "class G[T: Any #any]\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: G[I1] #read](a: A) => None\n"
    "  fun call[T: (G[I1] ref | D ref)](t: T, c: G[I1] val) =>\n"
    "    iftype T <: G[I2] ref then\n"
    "      let u: (T | G[I1] val) = c\n"
    "      foo[G[I1] box](u)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_RecursiveAliasStaysSeparate)
{
  // A recursive alias doesn't merge with what it names.
  const char* src =
    "type Rec is (None | Array[Rec])\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (G[Rec] ref | G[(None | Array[Rec])] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[(G[Rec] tag | G[(None val | Array[Rec] ref)] tag)] ref is not a "
    "subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_SameRecursiveAlias)
{
  const char* src =
    "type Rec is (None | Array[Rec])\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (G[Rec] ref | G[Rec] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[G[Rec] tag] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_AliasOfRecursiveAlias)
{
  const char* src =
    "type Rec is (None | Array[Rec])\n"
    "type Doc is Rec\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (G[Doc] ref | G[Rec] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[G[Doc] tag] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_GenericAliasOfRecursiveAlias)
{
  const char* src =
    "type Rec is (None | Array[Rec])\n"
    "type Id[X] is X\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (G[Id[Rec]] ref | G[Rec] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[G[Id[Rec]] tag] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_AliasOfRecursiveAliasInUnion)
{
  const char* src =
    "type Rec is (None | Array[Rec])\n"
    "type Doc is Rec\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (G[(Doc | U8)] ref | G[(U8 | Rec)] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[G[(Doc | U8 val)] tag] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_EphemeralAliasOfRecursiveAlias)
{
  const char* src =
    "type Rec is (None | Array[Rec])\n"
    "type Doc is Rec\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (G[Doc^] ref | G[Rec^] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[G[Doc^] tag] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_AliasOfRecursiveAliasStaysSeparate)
{
  // Doc is the same type as Rec, not as what Rec names.
  const char* src =
    "type Rec is (None | Array[Rec])\n"
    "type Doc is Rec\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (G[Doc] ref | G[(None | Array[Rec])] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[(G[Doc] tag | G[(None val | Array[Rec] ref)] tag)] ref is not a "
    "subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_AliasRecursiveInLambdaStaysSeparate)
{
  const char* src =
    "type Rec is (None | {(Rec)} val)\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (G[Rec] ref | G[(None | {(Rec)} val)] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[(G[Rec] tag | G[(None val | {(Rec)} val)] tag)] ref is not a "
    "subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_AliasNamedOnlyInItsConstraint)
{
  // R isn't recursive, because its body doesn't name it.
  const char* src =
    "type R[X: (U8 | Array[R[U8]])] is (None | {(X)} val)\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: G[(None | {(U8)} val)] #read](a: A) => None\n"
    "  fun call(u: (G[R[U8]] ref | G[(None | {(U8)} val)] val)) => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(TypeArgInferenceTest, Widened_TypeParamWithOtherTypeArgument)
{
  // G[I1] and G[I2] are subtypes of each other, but they are different types.
  const char* src =
    "interface I1\n"
    "  fun n(): U8\n"

    "interface I2\n"
    "  fun n(): U8\n"

    "class G[T: Any #any]\n"

    "primitive Bar\n"
    "  fun foo[A: Any #share](a: A): Array[A] => Array[A]\n"
    "  fun call[T: G[I1] ref](u: (T | G[I2] val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[(T tag | G[I2 ref] tag)] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, Widened_UnionToConcreteTypeForConstructor)
{
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "class Box[A: C #read]\n"
    "  new create(a: A) => None\n"

    "primitive Bar\n"
    "  fun call(u: (C ref | C val)) =>\n"
    "    Box(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "class Box[A: C #read]\n"
    "  new create(a: A) => None\n"

    "primitive Bar\n"
    "  fun call(u: (C ref | C val)) =>\n"
    "    Box[C box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_UnionWithViewpointToConcreteType)
{
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"

    "class Holder\n"
    "  let c: C ref = C\n"
    "  fun get(): (this->C ref | C val) => c\n"
    "  fun call() =>\n"
    "    Bar.foo(get())\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"

    "class Holder\n"
    "  let c: C ref = C\n"
    "  fun get(): (this->C ref | C val) => c\n"
    "  fun call() =>\n"
    "    Bar.foo[C box](get())\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, Widened_ViewpointsWithOneUpperBound)
{
  // Both viewpoints have the upper bound C box, which A gets once.
  const char* src =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: (C box | None)](a: A): Array[A] => Array[A]\n"

    "class Holder\n"
    "  let c: C ref = C\n"
    "  fun get(): (this->C ref | this->C trn | None) => c\n"
    "  fun call(): U8 => Bar.foo(get())\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[(C box | None val)] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, NotWidened_UnionForConstraintWithoutConstructor)
{
  // A needs no concrete type here, so it keeps the union.
  const char* inferred =
    "interface Named\n"
    "  fun name(): String\n"

    "class C\n"
    "  fun name(): String => \"C\"\n"

    "primitive Bar\n"
    "  fun foo[A: Named #read](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (C ref | C val)): Array[(C ref | C val)] =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "interface Named\n"
    "  fun name(): String\n"

    "class C\n"
    "  fun name(): String => \"C\"\n"

    "primitive Bar\n"
    "  fun foo[A: Named #read](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (C ref | C val)): Array[(C ref | C val)] =>\n"
    "    foo[(C ref | C val)](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, NotWidened_UnionOfTwoClasses)
{
  // No capability makes one type of C and D.
  const char* src =
    "interface Make\n"
    "  new ref create()\n"

    "class C\n"
    "  new create() => None\n"

    "class D\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: Make #read](a: A) => None\n"
    "  fun call(u: (C ref | D val)) => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "a constructable constraint can only be fulfilled by a concrete type "
    "argument",
    "argument: (C ref | D val)"));
}

TEST_F(TypeArgInferenceTest, Widened_InterfacesWithEqualMethodsStaySeparate)
{
  // I1 and I2 are subtypes of each other, but they are different types.
  const char* src =
    "interface I1\n"
    "  fun n(): U8\n"

    "interface I2\n"
    "  fun n(): U8\n"

    "primitive Bar\n"
    "  fun foo[A: I1 box](a: A): Array[A] => Array[A]\n"
    "  fun call(u: (I1 ref | I2 val)): U8 => foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "Array[(I1 box | I2 box)] ref is not a subtype of U8 val"));
}

TEST_F(TypeArgInferenceTest, DefaultKept_InferredTypeIsNotConcrete)
{
  // The argument fits the default, but its alias doesn't. T can't replace the
  // default, because A needs a concrete type.
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #any = C val](a: A) => None\n"
    "  fun call[T: (C iso | C trn)](t: T) =>\n"
    "    foo(consume t)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #any = C val](a: A) => None\n"
    "  fun call[T: (C iso | C trn)](t: T) =>\n"
    "    foo[C val](consume t)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_AliasOfUnionMemberDoesNotFit)
{
  // Only the alias of the iso^ member doesn't fit the default.
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #any = C val](a: A) => None\n"
    "  fun call(u: (C val | C iso^)) =>\n"
    "    foo(consume u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #any = C val](a: A) => None\n"
    "  fun call(u: (C val | C iso^)) =>\n"
    "    foo[C val](consume u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultDropped_InferredTypeIsWidenedToConcrete)
{
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #any = C val](a: A) => None\n"
    "  fun call(u: (C ref | C val)) =>\n"
    "    foo(u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "primitive Bar\n"
    "  fun foo[A: C #any = C val](a: A) => None\n"
    "  fun call(u: (C ref | C val)) =>\n"
    "    foo[C box](u)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, DefaultKept_NotConcreteForConstructor)
{
  const char* inferred =
    "class C\n"
    "  new create() => None\n"

    "class Box[A: C #any = C val]\n"
    "  new create(a: A) => None\n"

    "primitive Bar\n"
    "  fun call[T: (C iso | C trn)](t: T) =>\n"
    "    Box(consume t)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* explicit_form =
    "class C\n"
    "  new create() => None\n"

    "class Box[A: C #any = C val]\n"
    "  new create(a: A) => None\n"

    "primitive Bar\n"
    "  fun call[T: (C iso | C trn)](t: T) =>\n"
    "    Box[C val](consume t)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, MethodReference_Constrained)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"

    "primitive Bar\n"
    "  fun foo[A: C #read](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C\n"
    "    Bar.foo(c.v)\n";

  TEST_ERRORS_1(src, "can't reference a method without calling it");
}

TEST_F(TypeArgInferenceTest, MethodReference_Unconstrained)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"

    "primitive Bar\n"
    "  fun foo[A](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C\n"
    "    Bar.foo(c.v)\n";

  TEST_ERRORS_1(src, "can't reference a method without calling it");
}

TEST_F(TypeArgInferenceTest, MethodReference_Default)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"

    "primitive Bar\n"
    "  fun foo[A: C #any = C val](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C\n"
    "    Bar.foo(c.v)\n";

  TEST_ERRORS_1(src, "can't reference a method without calling it");
}

TEST_F(TypeArgInferenceTest, MethodReference_DefaultNamesEarlierTypeParam)
{
  const char* src =
    "class C\n"
    "  fun v(): U8 => 1\n"

    "primitive Bar\n"
    "  fun foo[A: C #read, B: A = A](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) => Bar.foo(C.v, C.v)\n";

  TEST_ERRORS_2(src, "can't reference a method without calling it",
    "can't reference a method without calling it");
}

TEST_F(TypeArgInferenceTest, MethodReference_Constructor)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"

    "class Box[A: C #read]\n"
    "  new create(a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C\n"
    "    Box(c.v)\n";

  TEST_ERRORS_1(src, "can't reference a method without calling it");
}

TEST_F(TypeArgInferenceTest, BareLambda_UntypedParam)
{
  // x gives A, and then y's type comes from f's type.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A](f: @{(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(@{(y) => y}, U32(1))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A](f: @{(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U32](@{(y) => y}, U32(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, BareLambda_UntypedParamInBranches)
{
  // Each branch is a bare lambda with an untyped parameter.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A](f: @{(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(if true then @{(y) => y} else @{(z) => z} end, U32(1))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A](f: @{(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U32](if true then @{(y) => y} else @{(z) => z} end, U32(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, BareLambda_UntypedParamConstructor)
{
  // The constructor call infers the type's type argument.
  const char* inferred =
    "class Foo[A: Any val]\n"
    "  new create(f: @{(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo(@{(y) => y}, U32(1))\n";

  const char* explicit_form =
    "class Foo[A: Any val]\n"
    "  new create(f: @{(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U32](@{(y) => y}, U32(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, BreakValue_UntypedLambda)
{
  // The break's value is the loop's, so its lambda waits for x to give A.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A](f: {(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    Bar.foo(\n"
    "      while c do\n"
    "        break {(y) => y}\n"
    "      else\n"
    "        {(y: U32): U32 => y}\n"
    "      end,\n"
    "      U32(1))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A](f: {(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    Bar.foo[U32](\n"
    "      while c do\n"
    "        break {(y) => y}\n"
    "      else\n"
    "        {(y: U32): U32 => y}\n"
    "      end,\n"
    "      U32(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, BreakValue_UntypedLambdaInElseOfInnerLoop)
{
  // A break in a loop's else clause leaves the loop around it.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A](f: {(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    Bar.foo(\n"
    "      while c do\n"
    "        while c do c = false else break {(y) => y} end\n"
    "        {(y: U32): U32 => y}\n"
    "      else\n"
    "        {(y: U32): U32 => y}\n"
    "      end,\n"
    "      U32(1))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A](f: {(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    Bar.foo[U32](\n"
    "      while c do\n"
    "        while c do c = false else break {(y) => y} end\n"
    "        {(y: U32): U32 => y}\n"
    "      else\n"
    "        {(y: U32): U32 => y}\n"
    "      end,\n"
    "      U32(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, BreakValue_UntypedLambdaInRepeat)
{
  // As in a while loop.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A](f: {(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    Bar.foo(\n"
    "      repeat\n"
    "        if c then break end\n"
    "        if c then break {(y) => y} end\n"
    "        {(y: U32): U32 => y}\n"
    "      until c else\n"
    "        {(y: U32): U32 => y}\n"
    "      end,\n"
    "      U32(1))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A](f: {(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    Bar.foo[U32](\n"
    "      repeat\n"
    "        if c then break end\n"
    "        if c then break {(y) => y} end\n"
    "        {(y: U32): U32 => y}\n"
    "      until c else\n"
    "        {(y: U32): U32 => y}\n"
    "      end,\n"
    "      U32(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, BreakValue_TypedValueGivesTypeArg)
{
  // A value with its own type doesn't wait, and gives A.
  const char* src =
    "primitive Bar\n"
    "  fun only[A: Any val](a: A): A => a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let f = {(y: U32): U32 => y}\n"
    "    Bar.only(while c do break {(y: U32): U32 => y} else f end)\n"
    "    Bar.only(while c do break recover val [as U32: 1] end else\n"
    "      recover val Array[U32] end end)";

  TEST_COMPILE(src);
}

TEST_F(TypeArgInferenceTest, BreakValue_UntypedArrayGivesNoTypeArg)
{
  // The array literal waits for A, as it does outside a break.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    Bar.foo(while c do break [U32(1)] else Array[U32] end)";

  TEST_ERRORS_1(src, "could not infer the type arguments of 'foo'");
}

TEST_F(TypeArgInferenceTest, BreakValue_LeavesLoopAroundTheCall)
{
  // The break leaves a loop outside the argument, so its value isn't the
  // argument's value and the argument doesn't wait.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A](f: {(A): A}, x: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let a: ({(U32): U32} val | None) =\n"
    "      while c do\n"
    "        Bar.foo({(y) => y}, if c then U32(1) else break {(y) => y} end)\n"
    "        None\n"
    "      else\n"
    "        None\n"
    "      end\n";

  TEST_COMPILE(src);
}


// --- Multiple arguments for the same type parameter ---

TEST_F(TypeArgInferenceTest, TwoArgs_SameTypeParam_SameType)
{
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), U8(2))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), U8(2))\n";

  TEST_EQUIV(inferred, explicit_form);
}


// --- Nested position inference ---

TEST_F(TypeArgInferenceTest, NestedPosition_ArrayElement)
{
  // fun foo[A: Any val](a: Array[A] val) => None
  // foo(recover val [as String val: "hello"] end) — A inferred from Array
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(recover val [as String val: \"hello\"] end)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[String val](recover val [as String val: \"hello\"] end)\n";

  TEST_EQUIV(inferred, explicit_form);
}


// --- M1 errors (no evidence) ---

TEST_F(TypeArgInferenceTest, M1_NoPosition)
{
  // Type parameter not mentioned in any parameter type.
  // Falls through to defaults-only path since no param mentions A.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1))\n";

  TEST_ERRORS_1(src, "not enough type arguments");
}

TEST_F(TypeArgInferenceTest, M1_LiteralOnly)
{
  // All arguments at bindable positions are literals — no evidence.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(1)\n";

  TEST_ERRORS_1(src, "could not infer the type arguments");
}


// --- M2 error (conflict) ---

TEST_F(TypeArgInferenceTest, M2_Conflict)
{
  // Two arguments for the same type parameter with incompatible types.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), \"hello\")\n";

  TEST_ERRORS_1(src, "conflicting types for type parameter");
}


// --- Self-call equivalence ---

TEST_F(TypeArgInferenceTest, SelfCall_Equiv)
{
  // fun foo[A: Any val](a: A, b: A) calling foo(a, b)
  // should be equivalent to foo[A](a, b)
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A): A =>\n"
    "    foo(a, b)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), U8(2))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A): A =>\n"
    "    foo[A](a, b)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), U8(2))\n";

  TEST_EQUIV(inferred, explicit_form);
}


// --- Same-name caller equivalence ---

TEST_F(TypeArgInferenceTest, SameNameCaller_Equiv)
{
  // fun bar[A: Any val](a: A) => Baz.foo(a)
  // should be equivalent to Baz.foo[A](a)
  const char* inferred =
    "primitive Baz\n"
    "  fun foo[A: Any val](a: A): A => a\n"

    "primitive Bar\n"
    "  fun bar[A: Any val](a: A): A =>\n"
    "    Baz.foo(a)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.bar[U8](U8(1))\n";

  const char* explicit_form =
    "primitive Baz\n"
    "  fun foo[A: Any val](a: A): A => a\n"

    "primitive Bar\n"
    "  fun bar[A: Any val](a: A): A =>\n"
    "    Baz.foo[A](a)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.bar[U8](U8(1))\n";

  TEST_EQUIV(inferred, explicit_form);
}


// --- The type argument is the type that is stated for a value ---

// A type argument is the type that is stated for the value, with each member of
// a union. For a value, `(C ref | C box)` and `C box` are the same, but
// `Box[(C ref | C box)]` and `Box[C box]` aren't.
class StatedUnionTest : public TypeArgInferenceTest
{
protected:
  // Checks that a method with the parameters `params`, the result type
  // `result` and the body `body` compiles or gives `error`.
  void check_method(const char* params, const char* result, const char* body,
    const char* error)
  {
    std::string src = std::string(
      "use @g[None](p: Pointer[None])\n"
      "class C\n"
      "  new create() => None\n"
      "  fun get() => None\n"
      "type R is (C ref | C box)\n"
      "type B is (Bool | Bool box)\n"
      "type V is (C iso^ | C val)\n"
      "class Box[A]\n"
      "  new create(a: A) => None\n"
      "class Two[A]\n"
      "  new create(a: A, b: A) => None\n"
      "class Eq\n"
      "  fun eq(that: Eq box): B => true\n"
      "type Mixed is (R | D)\n"
      "class D\n"
      "  var x: (C ref | C box) = C\n"
      "  var t: (C ref | C tag) = C\n"
      "  var e: (Eq ref | C tag) = C\n"
      "  fun get() => None\n"
      "type T is ((C ref | C box), U8)\n"
      "type Pair[A] is (A, U8)\n"
      "type Alias[A] is A\n"
      "type TR is (C ref, U8)\n"
      "type TB is (C box, U8)\n"
      "primitive P\n"
      "  fun make(): (C ref | C box) => C\n"
      "  fun tuple(): T => (C, 1)\n"
      "  fun ephemeral(): (C iso^ | C val) => recover val C end\n"
      "  fun value(x: C val) => None\n"
      "  fun two[A: Any #any](a: A, b: A) => None\n"
      "  fun elem[A: Any #any](x: Box[A] box) => None\n"
      "  fun f(") + params + "): " + result + " =>\n"
      "    " + body + "\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, error));
  }
};

TEST_F(StatedUnionTest, TypeArgumentHasEachMember)
{
  const char* const whole = "Box[(C ref | C box)]";
  const char* const shorter = "Box[C box]";
  const char* const wrong = "function body isn't the result type";

  const struct { const char* params; const char* body; } rows[] =
  {
    {"c: (C ref | C box)", "Box(c)"},
    {"c: (C box | C ref)", "Box(c)"},
    {"c: R", "Box(c)"},
    {"c: (C ref | C box)", "Box(consume c)"},
    {"c: (C ref | C box)", "Box((None; c))"},
    {"c: (C ref | C box)", "let d = c; Box(d)"},
    {"c: C ref", "let d: (C ref | C box) = c; Box(d)"},
    {"t: ((C ref | C box), U8)", "Box(t._1)"},
    {"t: ((C ref | C box), U8)", "(let c, let n) = t; Box(c)"},
    {"t: (R, U8)", "(let c, let n) = t; Box(c)"},
    {"t: T", "Box(t._1)"},
    {"t: T", "let c = t._1; Box(c)"},
    {"t: T", "(let c, let n) = t; Box(c)"},
    {"t: (T, U8)", "Box(t._1._1)"},
    {"t: Pair[(C ref | C box)]", "Box(t._1)"},
    {"t: Pair[T]", "Box(t._1._1)"},
    {"c: C", "Box(P.tuple()._1)"},

    // A chain gives its receiver.
    {"c: (C ref | C box)", "Box(c.>get())"},
    {"c: R", "Box(c.>get())"},
    {"c: R", "Box(c.>get().>get())"},
    {"c: Alias[R]", "Box(c.>get())"},
    {"c: (R | D)", "let d = c.>get(); match d | let r: R => Box(r) "
      "else Box[(C ref | C box)](C) end"},
    {"c: (C ref | C box)", "Box((c).>get())"},
    {"c: (C ref | C box)", "let d = c.>get(); Box(d)"},
    {"c: C", "Box(P.make())"},

    // Each branch states the same type.
    {"c: (C ref | C box), b: Bool", "Box(if b then c else c end)"},
    {"c: (C ref | C box), d: R, b: Bool", "Box(if b then c else d end)"},
    {"c: (C ref | C box), d: R, b: Bool",
      "Box(if b then c elseif b then d else c end)"},
    {"c: (C ref | C box), d: (C box | C ref), b: Bool",
      "Box(if b then c else d end)"},
    {"c: (C ref | C box), d: R, b: Bool",
      "Box(if b then consume c else d end)"},
    {"c: (C ref | C box), b: Bool",
      "Box(while b do if b then break c end; c else c end)"},
    {"t: (((C ref | C box), U8) | ((C box | C ref), U16))",
      "(let c, let n) = t; Box(c)"}
  };

  for(const auto& row : rows)
  {
    DO(check_method(row.params, whole, row.body, NULL));
    DO(check_method(row.params, shorter, row.body, wrong));
  }

  // The type stays as it's stated in the capture of an object literal or a
  // lambda, and `as` and a match capture state one.
  const char* const optional = "c: (C ref | C box | None)";
  DO(check_method("c: (C ref | C box)", whole,
    "let o = object fun ref m(): Box[(C ref | C box)] => Box(c) end; o.m()",
    NULL));
  DO(check_method("c: C", whole,
    "let l = {(d: (C ref | C box)): Box[(C ref | C box)] => Box(d)}; l(c)",
    NULL));
  DO(check_method(optional, "Box[(C ref | C box)] ?",
    "Box(c as (C ref | C box))", NULL));
  DO(check_method(optional, whole,
    "match c | let m: R => Box(m) else Box[(C ref | C box)](C) end", NULL));

  // A union of tuples, in a tuple, that aliases name.
  DO(check_method("t: (((TR | TB), U8), U8)",
    "Box[((((C ref, U8) | (C box, U8)), U8), U8)]", "Box(t)", NULL));
  DO(check_method("t: (((TR | TB), U8), U8)", "Box[((TB, U8), U8)]", "Box(t)",
    wrong));

  // The whole tuple has a stated type too.
  DO(check_method("t: T", "Box[((C ref | C box), U8)]", "Box(t)", NULL));
  DO(check_method("t: ((C ref | C box), U8)", "Box[(C box, U8)]", "Box(t)",
    wrong));

  // A type argument that is written out stays.
  DO(check_method("c: (C ref | C box)", shorter, "Box[C box](c)", NULL));
}

TEST_F(StatedUnionTest, TypeArgumentFromTwoArguments)
{
  DO(check_method("c: (C ref | C box), d: C ref", "Two[(C ref | C box)]",
    "Two(c, d)", NULL));
  DO(check_method("c: (C ref | C box), d: R", "Two[(C ref | C box)]",
    "Two(c, d)", NULL));
  DO(check_method("c: (C ref | C box)", "Two[(C ref | C box)]",
    "Two(c, c.>get())", NULL));
  DO(check_method("c: (C ref | C box), d: C box", "Two[C box]",
    "Two[C box](c, d)", NULL));

  for(const char* body : {"Two(c, d)", "Two(d, c)"})
    DO(check_method("c: (C ref | C box), d: C box", "Two[C box]", body,
      "the arguments give conflicting types for type parameter 'A'"));

  DO(check_method("c: ((C iso | C tag), U8), d: (C tag, U8)", "None",
    "P.two(c, d)", NULL));

  // The alias of a `C iso` is a `C tag`, and that of a `C trn` is a `C box`.
  DO(check_method("c: (C iso | C tag), d: C tag", "None", "P.two(c, d)", NULL));
  DO(check_method("c: (C trn | C box), d: C box", "None", "P.two(c, d)", NULL));
}

TEST_F(StatedUnionTest, ArrayLiteralElements)
{
  const char* const wrong = "function body isn't the result type";

  for(const char* body : {"let a = [c]; a", "let a = [c; c]; a",
    "let a = [c; d]; a", "let a = [d; c]; a"})
  {
    const char* params = "c: (C ref | C box), d: R";
    DO(check_method(params, "Array[(C ref | C box)]", body, NULL));
    DO(check_method(params, "Array[C box]", body, wrong));
  }

  DO(check_method("c: (C ref | C box)", "Array[C box]", "[c]", NULL));
  DO(check_method("c: (C ref | C box), d: C ref", "Array[C box]",
    "let a = [c; d]; a", NULL));
}

// Nobody states the union of the types of two branches, so it has no member
// that a value doesn't need. The types can be written in any order.
TEST_F(StatedUnionTest, BranchesWithDifferentTypes)
{
  const struct { const char* params; const char* x; const char* y;
    const char* result; } rows[] =
  {
    {"x: C ref, y: C box", "x", "y", "Box[C box]"},
    {"x: (C ref | C box), y: C ref", "x", "if b then x else y end",
      "Box[C box]"},
    {"x: (C ref | C box), y: C ref", "x", "y", "Box[C box]"},
    {"x: (C ref | C box), y: C box", "x", "y", "Box[C box]"},
    {"x: (C ref | C box), y: (C val | C box)", "x", "y", "Box[C box]"},
    {"x: (C ref | C box)", "x", "None", "Box[(C box | None)]"},
    {"x: (C ref | C box | None)", "x", "None", "Box[(C box | None)]"},
    {"x: (C ref | C box), y: (C ref | C box | None)", "x", "y",
      "Box[(C box | None)]"}
  };

  for(const auto& row : rows)
  {
    std::string params = std::string("b: Bool, ") + row.params;

    for(bool swap : {false, true})
    {
      std::string x = swap ? row.y : row.x;
      std::string y = swap ? row.x : row.y;
      std::string bodies[] =
      {
        "Box(if b then " + x + " else " + y + " end)",
        "Box(match b | true => " + x + " else " + y + " end)",
        "Box(try if b then error end; " + x + " else " + y + " end)",
        "Box(while b do if b then break " + x + " end; " + y + " else " + x +
          " end)",
        "(let p, let q) = if b then (" + x + ", U8(1)) else (" + y +
          ", U16(2)) end; Box(p)"
      };

      for(const std::string& body : bodies)
        DO(check_method(params.c_str(), row.result, body.c_str(), NULL));
    }
  }
}

// The same element from each tuple of a union, which can't be read as `_1`.
TEST_F(StatedUnionTest, DestructuredUnionOfTuples)
{
  DO(check_method("t: ((C ref, U8) | (C box, U16))", "Box[C box]",
    "(let c, let n) = t; Box(c)", NULL));
}

// A field can be captured by an object literal, and that reads it too.
TEST_F(StatedUnionTest, Field)
{
  const struct { const char* type; const char* result; const char* body;
    const char* error; } rows[] =
  {
    {"(C ref | C box)", "Box[(C ref | C box)]", "Box(x)", NULL},
    {"R", "Box[(C ref | C box)]", "Box(x)", NULL},
    {"(C ref | C box)", "Box[C box]", "Box(x)",
      "function body isn't the result type"},
    {"(C ref | C box)", "Box[(C ref | C box)]",
      "let o = object let y: (C ref | C box) = x "
      "fun ref m(): Box[(C ref | C box)] => Box(y) end; o.m()", NULL},
    {"(C ref | C box)", "Box[(C ref | C box)]",
      "let l = {ref()(x): Box[(C ref | C box)] => Box(x)}; l()", NULL},
    {"(C iso^ | C val)", "Box[C val]", "Box(x)", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "type R is (C ref | C box)\n"
      "class Box[A]\n"
      "  new create(a: A) => None\n"
      "class K\n"
      "  let x: ") + row.type + "\n"
      "  new create(x': " + row.type + ") => x = x'\n"
      "  fun ref f(): " + row.result + " => " + row.body + "\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// An alias in the receiver's type can stand for a union with members that a
// value doesn't need, also inside another alias or an intersection.
TEST_F(StatedUnionTest, ReceiverWithAnAliasInItsType)
{
  for(const char* type : {"GR", "(GR & H box)", "Both", "(GR | D)", "Mixed"})
  {
    for(const char* call : {"c.get()", "c.>get()", "c.>get().>get()",
      "W(c).f()", "W[A](c).f()"})
    {
      std::string body = call;
      size_t at = body.find("[A]");

      if(at != std::string::npos)
        body.replace(at, 3, std::string("[") + type + "]");

      std::string src = std::string("trait G\n"
        "  fun get(): U8 => 1\n"
        "trait H\n"
        "  fun hh(): U8 => 2\n"
        "class C is (G & H)\n"
        "  new create() => None\n"
        "class D is G\n"
        "  new create() => None\n"
        "type GR is (G ref | G box)\n"
        "type Both is (GR & H box)\n"
        "type Mixed is (GR | D)\n"
        "class W[A: G #read]\n"
        "  let a: A\n"
        "  new create(a': A) => a = a'\n"
        "  fun f(): U8 => a.get()\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let c: ") + type + " = C\n"
        "    " + body + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE_IR(src.c_str());
    }
  }
}

// A `tag` doesn't allow a read of any member of the type of a field.
TEST_F(StatedUnionTest, FieldThroughATag)
{
  for(const char* type : {"U64", "(U64 | U64 box)", "(U64 | None)",
    "(U64, U8)", "((U64 | None), U8)"})
  {
    for(const char* method : {
      "  fun f(d: K tag) => d.x\n",
      "  fun f(d: K tag) => d.x is d.x\n",
      "  fun tag f() => let l = {()(x) => None}\n"})
    {
      std::string src = std::string("class K\n"
        "  let x: ") + type + "\n"
        "  new create(x': " + type + ") => x = x'\n" + method;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_error(src.c_str(), "expr"));
      errormsg_t* e = errors_get_first(opt.check.errors);
      ASSERT_NE((void*)NULL, e);
      ASSERT_STREQ("can't read a field through K tag", e->msg);
    }

    // A type parameter that can be a tag doesn't allow it either.
    for(const char* cap : {"#any", "#read"})
    {
      std::string src = std::string("class K\n"
        "  let x: ") + type + "\n"
        "  new create(x': " + type + ") => x = x'\n"
        "primitive P\n"
        "  fun f[A: K " + cap + "](a: A) => a.x\n";
      SCOPED_TRACE(src);
      DO(check_default_row(src, (strcmp(cap, "#read") == 0) ? NULL :
        "can't read a field through A #any"));
    }
  }
}

// A field, a parameter, a local, a capture or an array element can't hold an
// ephemeral value, so an ephemeral member that another one makes redundant
// isn't in its type.
TEST_F(StatedUnionTest, EphemeralMember)
{
  const struct { const char* params; const char* result; const char* body; }
    rows[] =
  {
    {"c: (C iso^ | C val)", "Box[C val]", "Box(c)"},
    {"c: (C iso^ | C ref | C box)", "Box[(C ref | C box)]", "Box(c)"},
    {"c: C", "Box[C val]", "Box(P.ephemeral())"},
    {"c: C", "None", "let d = P.ephemeral(); P.value(d)"},
    {"c: (C iso | C val)", "None", "let d = consume c; P.value(d)"},
    {"c: (C iso | C val)", "None",
      "(let d, let n) = (consume c, U8(1)); P.value(d)"},
    {"c: (C iso | C val)", "None", "P.value((consume c).>get())"},
    {"c: (C iso | C val)", "None",
      "let l = {ref()(d = consume c) => P.value(d)}; l()"},
    {"c: (C iso | C val)", "None",
      "let a = [consume c]; for d in a.values() do P.value(d) end"},
    {"c: C", "None",
      "let d = recover let e: (C ref | C box) = C; e end; P.value(d); "
      "P.value(d)"},
    {"c: C", "None",
      "P.elem(recover let e: (Box[U8] ref | Box[U8] box) = Box[U8](1); e end)"}
  };

  for(const auto& row : rows)
    DO(check_method(row.params, row.result, row.body, NULL));
}

// A union never gives the type argument of a generic type in it.
TEST_F(StatedUnionTest, GenericTypeInAUnion)
{
  DO(check_method("x: (Box[U8] ref | Box[U8] box)", "None", "P.elem[U8](x)",
    NULL));
  DO(check_method("x: (Box[U8] ref | Box[U8] box)", "None", "P.elem(x)",
    "could not infer the type arguments of 'elem' from this call's arguments"));
}

// A value of `(Bool | Bool box)` can be used wherever a value of `Bool box`
// can. The same goes for the other unions here.
TEST_F(StatedUnionTest, UsesOfTheValue)
{
  const struct { const char* params; const char* result; const char* body; }
    rows[] =
  {
    {"x: (Bool | Bool box)", "U8", "if x then 1 else 2 end"},
    {"x: B", "U8", "if x then 1 else 2 end"},
    {"x: B", "None", "while x do None end"},
    {"x: B", "None", "repeat None until x end"},
    {"x: B, n: U8", "U8", "match n | 1 if x => 1 else 2 end"},
    {"x: Eq, y: Eq", "U8", "if x == y then 1 else 2 end"},
    {"x: (R | D)", "None", "x.>get()"},
    {"x: Mixed", "None", "x.>get()"},
    {"x: Mixed", "None", "x.>get().>get()"},
    {"x: (Mixed, U8)", "None", "x._1.>get()"},
    {"x: Mixed", "None", "x.get()"},
    {"x: Eq", "U8", "match x | Eq => 1 else 2 end"},
    {"x: (USize | USize box)", "None", "@g(x)"},
    {"b: Bool", "(C iso^ | C val)", "C"},
    {"b: Bool", "V", "C"},
    {"b: Bool", "(C iso^ | C val)", "if b then C else C end"},
    // The type of the field is safe to write here, and in the next one the type
    // of the value is.
    {"d: D iso", "None", "d.t = C; None"},
    {"d: D iso, x: (C ref | C tag)", "None", "d.e = x; None"},
    {"d: D trn, x: (C ref | C tag)", "None", "d.t = x; None"},
    {"d: D iso, x: (C ref | C tag)", "None", "(d.t, let n) = (x, U8(1)); None"}
  };

  for(const auto& row : rows)
    DO(check_method(row.params, row.result, row.body, NULL));
}


// --- Pre-order hook: antecedent-dependent arguments ---

TEST_F(TypeArgInferenceTest, PreOrder_LambdaGetsReifiedType)
{
  // The lambda's parameter type depends on the inferred type parameter.
  // The pre-order hook infers A=U8 from the first argument, reifies
  // the parameter types, then the normal pass visits the lambda against
  // the reified type.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, f: {(A): A} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), {(x: U8): U8 => x})\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, f: {(A): A} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), {(x: U8): U8 => x})\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, PreOrder_LambdaUntypedParams)
{
  // Regression test for issue #5981: lambda parameters without explicit
  // types should be inferred from the reified parameter type after type
  // argument inference.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, f: {(A): A} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), {(x) => x})\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, f: {(A): A} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), {(x) => x})\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, PreOrder_LambdaInRecover)
{
  // Untyped lambda inside a recover block at a type-parameter-dependent
  // position.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, f: {(A): A} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), recover val {(x) => x} end)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, f: {(A): A} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), recover val {(x) => x} end)\n";

  TEST_EQUIV(inferred, explicit_form);
}


// --- Constructor-path inference ---

TEST_F(TypeArgInferenceTest, ConstructorPath_BareTyperef)
{
  // Foo(x) -> Foo[String val](x)
  const char* inferred =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo(\"hello\")\n";

  const char* explicit_form =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[String val](\"hello\")\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, ConstructorPath_DotCreate)
{
  // Foo.create(x) -> Foo[String val].create(x)
  const char* inferred =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo.create(\"hello\")\n";

  const char* explicit_form =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[String val].create(\"hello\")\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, ConstructorPath_LambdaUntypedParams)
{
  // Constructor path: lambda with untyped parameters at a position whose
  // type mentions the class type parameter.
  const char* inferred =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  let _f: {(A): A} val\n"
    "  new create(a: A, f: {(A): A} val) => _a = a; _f = f\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo(U8(1), {(x) => x})\n";

  const char* explicit_form =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  let _f: {(A): A} val\n"
    "  new create(a: A, f: {(A): A} val) => _a = a; _f = f\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U8](U8(1), {(x) => x})\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, ConstructorPath_TwoParams)
{
  // Two class type params inferred from constructor args.
  const char* inferred =
    "class Pair[A: Any val, B: Any val]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  new create(a: A, b: B) => _a = a; _b = b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Pair(U8(1), \"hello\")\n";

  const char* explicit_form =
    "class Pair[A: Any val, B: Any val]\n"
    "  let _a: A\n"
    "  let _b: B\n"
    "  new create(a: A, b: B) => _a = a; _b = b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Pair[U8, String val](U8(1), \"hello\")\n";

  TEST_EQUIV(inferred, explicit_form);
}


TEST_F(TypeArgInferenceTest, M4_MethodCall_NotConstructor)
{
  // Foo.some_fun(x) — type args not inferred on non-constructor calls.
  const char* src =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun get(): A => _a\n"

    "primitive Bar\n"
    "  fun apply() =>\n"
    "    Foo.get()\n";

  TEST_ERRORS_1(src, "not enough type arguments");
}


// --- Codegen survival: inferred type args must survive through IR ---

TEST_F(TypeArgInferenceTest, Codegen_SimpleInference)
{
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A): A => a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = Bar.foo(U8(42))\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeArgInferenceTest, Codegen_TwoParamInference)
{
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val](a: A, b: B): A => a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = Bar.foo(U8(42), \"hello\")\n";

  TEST_COMPILE_IR(src);
}


// --- H1: unbound reasons that had no tests ---

TEST_F(TypeArgInferenceTest, M1_NoArgument)
{
  // A is mentioned at a bindable position but no argument is given there.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: U8 = 0) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(where b = U8(1))\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "no argument was given for any parameter whose type could determine "
      "'A'",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_Dependent)
{
  // The only argument for a parameter that mentions A is an array literal,
  // whose type is inferred from the parameter, so it can't determine A.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo([U8(1); U8(2)])\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "this argument cannot determine 'A'",
    "its type is inferred from the parameter",
    "with the type argument written, this argument's type comes from the "
      "parameter",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_NoEvidence_Lambda)
{
  // From issue #6730. The lambda's type is an anonymous class that doesn't
  // provide the parameter's lambda type, so it has no type to take A from.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](f: {(A): A} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo({(x: U8): U8 => x})\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument, "
      "{(U8): U8} val^",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));

  // The second frame points at the argument, not at the call.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->frame);
  errormsg_t* arg_frame = e->frame->frame;
  ASSERT_NE((void*)NULL, arg_frame);
  EXPECT_EQ((size_t)5, arg_frame->line);
  EXPECT_EQ((size_t)13, arg_frame->pos);
}

TEST_F(TypeArgInferenceTest, M1_NoEvidence_StructuralInterface)
{
  // From issue #6730. MyBox has Box[U8]'s methods but doesn't provide Box,
  // so its type has no Box[...] to take A from.
  const char* src =
    "interface Box[A: Any val]\n"
    "  fun get(): A\n"

    "class val MyBox\n"
    "  fun get(): U8 => 1\n"

    "primitive Bar\n"
    "  fun foo[A: Any val](b: Box[A] val): A => b.get()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(MyBox)\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument, MyBox iso^",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_NoEvidence_UnrelatedType)
{
  // From issue #6730.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String = \"hi\"\n"
    "    Bar.foo(s)\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument, String val",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_NoEvidence_ThenNonBindableParam)
{
  // A later parameter that mentions A only where no argument can determine
  // it doesn't replace the reason from the argument that gave no evidence.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val, b: (A | None) = None) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String = \"hi\"\n"
    "    Bar.foo(s)\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument, String val",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_NoEvidence_ThenBindableParamWithoutArgument)
{
  // A later parameter that could determine A, but has no argument, doesn't
  // replace the reason from the argument that gave no evidence.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val,\n"
    "    b: Array[A] val = recover val Array[A] end) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String = \"hi\"\n"
    "    Bar.foo(s)\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument, String val",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_Literal_ThenNoEvidence)
{
  // A literal argument for A before an argument that gave no evidence is
  // still reported as the only argument that could have determined A.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](b: A, a: Array[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String = \"hi\"\n"
    "    Bar.foo(1, s)\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could only be determined by this argument",
    "a literal has no type of its own until the parameter type is known",
    "give the literal a type, as in 'U8(1)'",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_NoEvidence_ThenLiteral)
{
  // A literal argument for A after an argument that gave no evidence is
  // reported as the only argument that could have determined A.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String = \"hi\"\n"
    "    Bar.foo(s, 1)\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could only be determined by this argument",
    "a literal has no type of its own until the parameter type is known",
    "give the literal a type, as in 'U8(1)'",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_NotBindable)
{
  // A is mentioned by a parameter's type only inside a union, where no
  // argument can determine it.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val](a: ((A | None), Array[B] val)) =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] val = recover val Array[U8] end\n"
    "    Bar.foo((None, x))\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' is mentioned by the type of a parameter of 'foo', but only where no "
      "argument can determine it",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_NotBindable_ThenBindableWithoutArgument)
{
  // A is first mentioned only where no argument can determine it; a later
  // parameter that could determine A has no argument, so the reason is a
  // missing argument. The argument for `c` determines only B, so it must not
  // be blamed for A.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val, B: Any val](a: (A | None),\n"
    "    b: Array[A] val = recover val Array[A] end, c: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(None where c = U8(1))\n";

  const char* errs[] = {"could not infer the type arguments of 'foo'", NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "no argument was given for any parameter whose type could determine "
      "'A'",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, M1_DefaultUndecided)
{
  // A's default is B, but B cannot be determined from the arguments.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val = B, B: Any val](b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1))\n";

  TEST_ERRORS_1(src, "could not infer the type arguments");
}


// --- M3: state transitions ---

TEST_F(TypeArgInferenceTest, SupertypeMerge)
{
  // Two arguments with incompatible types for the same type parameter.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), USize(2))\n";

  TEST_ERRORS_1(src, "conflicting types for type parameter");
}

TEST_F(TypeArgInferenceTest, BoundToPinned_NestedOverridesDirect)
{
  // First argument at direct position → Bound. Second at nested → Pinned.
  // Pinned wins over direct.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: Array[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(U8(1), recover val [as U8: U8(2)] end)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: Array[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](U8(1), recover val [as U8: U8(2)] end)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, PinnedConflict_TwoNestedDisagree)
{
  // Two nested positions give different exact types → Pinned then Conflict.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val, b: Array[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(recover val [as U8: U8(1)] end, "
    "            recover val [as String val: \"hello\"] end)\n";

  TEST_ERRORS_1(src, "conflicting types for type parameter");
}


// --- M5: provides_walk ---

TEST_F(TypeArgInferenceTest, ProvidesWalk_InterfaceArg)
{
  // Argument type implements an interface matching the parameter type.
  // provides_walk finds the match through the implements chain.
  const char* inferred =
    "interface Gettable[A: Any val]\n"
    "  fun get(): A\n"

    "primitive GetU8 is Gettable[U8]\n"
    "  fun get(): U8 => U8(0)\n"

    "primitive Bar\n"
    "  fun foo[A: Any val](s: Gettable[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(GetU8)\n";

  const char* explicit_form =
    "interface Gettable[A: Any val]\n"
    "  fun get(): A\n"

    "primitive GetU8 is Gettable[U8]\n"
    "  fun get(): U8 => U8(0)\n"

    "primitive Bar\n"
    "  fun foo[A: Any val](s: Gettable[A] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](GetU8)\n";

  TEST_EQUIV(inferred, explicit_form);
}


// --- M6: two-level inference (class + method type params) ---

TEST_F(TypeArgInferenceTest, TwoLevel_ClassAndMethodTypeParams)
{
  // Constructor path infers the class type parameter; then method-level
  // inference infers B from the second argument.
  const char* inferred =
    "class Box2[A: Any val]\n"
    "  let _a: A\n"
    "  new create[B: Any val](a: A, b: B) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Box2(U8(1), \"hello\")\n";

  const char* explicit_form =
    "class Box2[A: Any val]\n"
    "  let _a: A\n"
    "  new create[B: Any val](a: A, b: B) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Box2[U8].create[String val](U8(1), \"hello\")\n";

  TEST_EQUIV(inferred, explicit_form);
}


// --- L12: named constructor, array skip, conflict continuation text ---

TEST_F(TypeArgInferenceTest, ConstructorPath_NamedConstructor)
{
  // Foo.from_u8(x) — a named constructor, not `create`.
  const char* inferred =
    "class Wrap[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  new from_u8(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrap.from_u8(U8(42))\n";

  const char* explicit_form =
    "class Wrap[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  new from_u8(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrap[U8].from_u8(U8(42))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, PreOrder_ArraySkippedAtBindablePosition)
{
  // Array literal at a bindable position is skipped during inference;
  // the second argument determines A, and the array is typed afterward.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo(recover val [as U8: U8(1)] end, U8(2))\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: Array[A] val, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.foo[U8](recover val [as U8: U8(1)] end, U8(2))\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, SubtypeMerge_WidensToSupertype)
{
  // Two arguments where one is a subtype of the other: the supertype wins.
  // U8 <: (U8 | String val), so passing U8 and (U8 | String val) should
  // resolve to (U8 | String val).
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (U8 | String val) = U8(1)\n"
    "    Bar.foo(U8(2), x)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (U8 | String val) = U8(1)\n"
    "    Bar.foo[(U8 | String val)](U8(2), x)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, EphemeralIso_MergesWithVal)
{
  // An iso^ argument is a subtype of val; inference should pick val.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] val = [as U8: 1]\n"
    "    let y: Array[U8] iso = recover iso [as U8: 2] end\n"
    "    Bar.foo(x, consume y)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] val = [as U8: 1]\n"
    "    let y: Array[U8] iso = recover iso [as U8: 2] end\n"
    "    Bar.foo[Array[U8] val](x, consume y)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, EphemeralIso_ReversedOrder_MergesWithVal)
{
  // Same as above but with iso^ first and val second.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] iso = recover iso [as U8: 1] end\n"
    "    let y: Array[U8] val = [as U8: 2]\n"
    "    Bar.foo(consume x, y)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] iso = recover iso [as U8: 1] end\n"
    "    let y: Array[U8] val = [as U8: 2]\n"
    "    Bar.foo[Array[U8] val](consume x, y)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, EphemeralTrn_MergesWithVal)
{
  // A trn^ argument is a subtype of val; inference should pick val.
  // Non-ephemeral trn is NOT a subtype of val, so this reaches the
  // un-aliased subtype check that the iso tests do not.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] val = [as U8: 1]\n"
    "    let y: Array[U8] trn = recover trn [as U8: 2] end\n"
    "    Bar.foo(x, consume y)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] val = [as U8: 1]\n"
    "    let y: Array[U8] trn = recover trn [as U8: 2] end\n"
    "    Bar.foo[Array[U8] val](x, consume y)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, EphemeralTrn_ReversedOrder_MergesWithVal)
{
  // trn^ first, val second — reversed argument order for trn^.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] trn = recover trn [as U8: 1] end\n"
    "    let y: Array[U8] val = [as U8: 2]\n"
    "    Bar.foo(consume x, y)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] trn = recover trn [as U8: 1] end\n"
    "    let y: Array[U8] val = [as U8: 2]\n"
    "    Bar.foo[Array[U8] val](consume x, y)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, EphemeralIso_MergesWithRef)
{
  // iso^ is also a subtype of ref; inference should pick ref.
  const char* inferred =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] ref](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] ref = Array[U8]\n"
    "    let y: Array[U8] iso = recover iso Array[U8] end\n"
    "    Bar.foo(x, consume y)\n";

  const char* explicit_form =
    "primitive Bar\n"
    "  fun foo[A: Array[U8] ref](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Array[U8] ref = Array[U8]\n"
    "    let y: Array[U8] iso = recover iso Array[U8] end\n"
    "    Bar.foo[Array[U8] ref](x, consume y)\n";

  TEST_EQUIV(inferred, explicit_form);
}

TEST_F(TypeArgInferenceTest, EphemeralIso_ConflictsWithDifferentBaseType)
{
  // Consumed iso with a different base type must still conflict.
  const char* src =
    "primitive Bar\n"
    "  fun foo[A: Any val](a: A, b: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: String iso = recover iso String end\n"
    "    Bar.foo(U8(1), consume x)\n";

  TEST_ERRORS_1(src, "conflicting types for type parameter");
}

TEST_F(TypeArgInferenceTest, ConsumedIso_SatisfiesBoxConstraintInUnion)
{
  // A consumed iso argument alongside a val argument with a union box
  // constraint. Both arguments fit the default BS box, so inference keeps
  // it.
  const char* src =
    "type BS is (String | Array[U8] val)\n"

    "primitive Checker\n"
    "  fun apply[S: BS box = BS box](xs: S, ys: S): Bool => true\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let expected: Array[U8] val = [as U8: 1; 2; 3]\n"
    "    var received: Array[U8] iso = recover iso [as U8: 4; 5; 6] end\n"
    "    Checker(expected, consume received)\n";

  TEST_COMPILE(src);
}


// Diagnostics for methods inherited from a trait show the type parameter
// names written in the trait.

TEST_F(TypeArgInferenceTest, InheritedMethod_MissingMemberErrorUsesSourceName)
{
  // The error is reported once, for the trait's method.
  const char* src =
    "trait T\n"
    "  fun f[B](b: B): B => b.foo()\n"

    "class C is T\n";

  const char* errs[] = {
    "couldn't find 'foo' in 'B'",
    NULL
  };

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, InheritedMethod_ConstraintErrorUsesSourceName)
{
  const char* src =
    "interface val Named\n"
    "  fun name(): U8\n"

    "trait T\n"
    "  fun show[R: Named val](r: R): U8 => r.name()\n"

    "class C is T\n"

    "primitive P\n"
    "  fun apply(c: C) =>\n"
    "    c.show(P)\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  const char* frame0[] = {
    "argument: P val",
    "constraint: Named val",
    "P val is not a subtype of Named val",
    "'R' was inferred as P val from this argument",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, InheritedMethod_ConflictErrorUsesSourceName)
{
  const char* src =
    "trait T\n"
    "  fun pick[R: Any val](a: R, b: R): R => a\n"

    "class C is T\n"

    "primitive P\n"
    "  fun apply(c: C) =>\n"
    "    c.pick(U8(1), \"x\")\n";

  const char* errs[] = {
    "the arguments give conflicting types for type parameter 'R'", NULL};
  const char* frame0[] = {
    "this argument gives U8 val for 'R'",
    "this argument gives String val for 'R'",
    "the types must be the same",
    "the type that every argument fits is used",
    "write the type argument to choose between them",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, InheritedMethod_UnboundErrorUsesSourceName)
{
  const char* src =
    "trait T\n"
    "  fun make[R: Any val, S: Any val](s: S): (R | None) => None\n"

    "class C is T\n"

    "primitive P\n"
    "  fun apply(c: C) =>\n"
    "    c.make(U8(1))\n";

  const char* errs[] = {"could not infer the type arguments of 'make'", NULL};
  const char* frame0[] = {
    "type parameter 'R' could not be determined",
    "'R' is not mentioned by the type of any parameter of 'make'",
    "no argument can determine 'R'",
    "write the type arguments explicitly",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, InheritedMethod_DanglingDefaultErrorUsesSourceName)
{
  const char* src =
    "trait T\n"
    "  fun f[A: Any val = B, B: Any val = U32](): None => None\n"

    "class C is T\n"

    "primitive P\n"
    "  fun apply(c: C) =>\n"
    "    c.f()\n";

  const char* errs[] = {"not enough type arguments", NULL};
  const char* frame0[] = {"default refers to type parameter B", NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, InheritedMethod_LambdaCaptureErrorUsesSourceName)
{
  // The lambda passes the captured `r`, whose type is the method's own type
  // parameter, to a primitive that only takes U8. The error is reported once,
  // for lib's Mapper, and names the parameter as it is written.
  add_module("lib",
    "primitive Take\n"
    "  fun apply(x: U8) => None\n"

    "trait Mapper\n"
    "  fun lift[R: Any val](r: R): {()} val =>\n"
    "    {() => Take(r)}");

  const char* src =
    "use l = \"lib\"\n"

    "class Holder is l.Mapper";

  const char* errs[] = {"argument not assignable to parameter", NULL};
  const char* frame0[] = {
    "argument type is R val",
    "parameter type requires U8 val^",
    "Any val is not a subtype of U8 val^",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_HintNamesType)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Foo(s)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Foo' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'Foo[T](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_NamedConstructorHint)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new make(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Foo.make(s)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Foo' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'Foo[T].make(...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_PartialApplicationHint)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new make(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Foo~make(s)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Foo' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'Foo[T]~make(...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_ActorHint)
{
  const char* src =
    "actor Act[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Act(s)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Act' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'Act[T](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_PackageQualifiedHint)
{
  add_module("lib",
    "class Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None");

  const char* src =
    "use l = \"lib\"\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    l.Foo(s)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'l.Foo' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'l.Foo[T](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_WrittenMethodTypeArgsKept)
{
  // The call writes the constructor's type arguments. The constructor's type
  // parameter can't be inferred, so a hint without them wouldn't compile.
  const char* src =
    "class Baz[A: Any val]\n"
    "  new make[B: Any val](a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Baz.make[U8](s)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Baz' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'Baz[T].make[...](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_WrittenMethodTypeArgsKeptTilde)
{
  const char* src =
    "class Baz[A: Any val]\n"
    "  new make[B: Any val](a: Array[A] val, b: Array[B] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String, a: Array[U8] val) =>\n"
    "    Baz~make[U8](s, a)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Baz' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'Baz[T]~make[...](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_NoMethodTypeArgsWritten)
{
  const char* src =
    "class Baz[A: Any val]\n"
    "  new make[B: Any val](a: Array[A] val, b: Array[B] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String, a: Array[U8] val) =>\n"
    "    Baz.make(s, a)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Baz' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'Baz[T].make(...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_ParameterFrameNamesConstructor)
{
  // The hint names Foo, which has the type parameters. The frame names
  // create, which has the parameters.
  const char* src =
    "class Foo[A: Any val, B: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(a: Array[U8] val) =>\n"
    "    Foo(a)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Foo' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'B' could not be determined",
    "'B' is not mentioned by the type of any parameter of 'create'",
    "no argument can determine 'B'",
    "write the type arguments explicitly, as in 'Foo[T](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorConflict_HintNamesType)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: A, b: A) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo(U8(1), \"x\")\n";

  const char* errs[] = {
    "the arguments give conflicting types for type parameter 'A'", NULL};
  const char* frame0[] = {
    "this argument gives U8 val for 'A'",
    "this argument gives String val for 'A'",
    "the types must be the same",
    "the type that every argument fits is used",
    "write the type argument to choose between them, as in 'Foo[T](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorConstraintFailure_OneError)
{
  const char* src =
    "class Foo[A: Unsigned val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(a: Array[String] val) =>\n"
    "    Foo(a)\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorBadNamedArgument_OneError)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(a: Array[U8] val) =>\n"
    "    Foo(where b = a)\n";

  const char* errs[] = {"not a parameter name", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorArgumentError_OneError)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Foo(s.nope())\n";

  const char* errs[] = {"couldn't find 'nope' in 'String'", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorDefaultedTypeParam_LaterErrorsKept)
{
  // When inference fails, the compiler uses the type's default type arguments
  // and still reports the errors that they cause.
  const char* src =
    "trait T\n"
    "primitive X is T\n"
    "primitive Y is T\n"
    "primitive Q\n"
    "class Foo[A: T val = Q]\n"
    "  new create(a: A, b: A) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo(X, Y)\n";

  const char* errs[] = {
    "the arguments give conflicting types for type parameter 'A'",
    "type argument is outside its constraint",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorDefaultedPrivateType_ReportsPrivate)
{
  add_module("lib",
    "class _Foo[A: Any val = U8]\n"
    "  new create(a: A, b: A) => None");

  const char* src =
    "use l = \"lib\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    l._Foo(U8(1), \"x\")\n";

  const char* errs[] = {
    "can't access a private type from another module",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorJumpAwayArgument)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo(return)\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorJumpAwayArgumentError)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    try Foo(error) end\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorJumpAwayArgumentBreak)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    while true do Foo(break) end\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorJumpAwayArguments_FirstReported)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: Array[A] val, b: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo(return, return)\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodJumpAwayArgument)
{
  const char* src =
    "primitive Bar\n"
    "  fun make[B: Any val](b: Array[B] val) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Bar.make(return)\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodJumpAwayArgumentError)
{
  const char* src =
    "primitive Bar\n"
    "  fun make[B: Any val](b: Array[B] val) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    try Bar.make(error) end\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, NestedJumpAwayArgument)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: A) => None\n"

    "primitive Bar\n"
    "  fun make[B: Any val](b: Array[B] val): U8 => 0\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo(Bar.make(return))\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodUnbound_HintNamesMethod)
{
  // Bar has no type parameters, so its constructor's own type parameter is
  // inferred as for a method.
  const char* src =
    "primitive Bar\n"
    "  new make[B: Any val](b: Array[B] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Bar.make(s)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'make' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'B' could not be determined",
    "'B' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'make[T](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorUnbound_TwoArgsWrittenMethodTypeArgs)
{
  const char* src =
    "class Baz[A: Any val]\n"
    "  new make[B: Any val](a: Array[A] val, b: Array[B] val) => None\n"

    "primitive P\n"
    "  fun apply(s: String, a: Array[U8] val) =>\n"
    "    Baz.make[U8](s, a)\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Baz' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' could not be determined from the type of this argument",
    "write the type arguments explicitly, as in 'Baz[T].make[...](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorConflict_ConstructorWithoutTypeParams)
{
  // The call writes type arguments for a constructor that has no type
  // parameters, so the hint doesn't keep a place for them.
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: A, b: A) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo.create[U8](U8(1), \"x\")\n";

  const char* errs[] = {
    "the arguments give conflicting types for type parameter 'A'", NULL};
  const char* frame0[] = {
    "this argument gives U8 val for 'A'",
    "this argument gives String val for 'A'",
    "the types must be the same",
    "the type that every argument fits is used",
    "write the type argument to choose between them, as in "
      "'Foo[T].create(...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorNotBindable_FrameNamesConstructor)
{
  const char* src =
    "class Foo[A: Any val, B: Any val]\n"
    "  new create(a: ((A | None), Array[B] val)) => None\n"

    "primitive P\n"
    "  fun apply(x: Array[U8] val) =>\n"
    "    Foo((None, x))\n";

  const char* errs[] = {
    "could not infer the type arguments of 'Foo' from this call's arguments",
    NULL};
  const char* frame0[] = {
    "type parameter 'A' could not be determined",
    "'A' is mentioned by the type of a parameter of 'create', but only where "
      "no argument can determine it",
    "write the type arguments explicitly, as in 'Foo[T](...)'",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TypeArgInferenceTest, ConstructorDefaultedBadNamedArg_OneError)
{
  const char* src =
    "class Foo[A: Any val = U8]\n"
    "  new create(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(a: Array[U8] val) =>\n"
    "    Foo(where b = a)\n";

  const char* errs[] = {"not a parameter name", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorJumpAwayArgument_NotFirst)
{
  const char* src =
    "class Foo[A: Any val, B: Any val]\n"
    "  new create(a: Array[A] val, b: Array[B] val) => None\n"

    "primitive P\n"
    "  fun apply(a: Array[U8] val) =>\n"
    "    Foo(a, return)\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodJumpAwayArgument_NotFirst)
{
  const char* src =
    "primitive Bar\n"
    "  fun make[A: Any val, B: Any val](a: Array[A] val, b: Array[B] val) =>\n"
    "    None\n"

    "primitive P\n"
    "  fun apply(a: Array[U8] val) =>\n"
    "    Bar.make(a, return)\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, JumpAwayArgument_InferenceSucceeds_ReportedOnce)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(x: U8, a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(a: Array[U8] val) =>\n"
    "    Foo(return, a)\n";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodTooManyArguments_OneError)
{
  const char* src =
    "primitive M\n"
    "  fun m[B: Any val](b: B) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    M.m(U8(1), U8(1))\n";

  const char* errs[] = {
    "too many arguments",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodPartialTooManyArguments_OneError)
{
  const char* src =
    "primitive M\n"
    "  fun m[B: Any val](b: B) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    M~m(U8(1), U8(1))\n";

  const char* errs[] = {
    "too many arguments",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorDefaultedTooManyArguments_OneError)
{
  const char* src =
    "class Foo[A: Any val = U8]\n"
    "  new create(a: A) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo(U8(1), U8(1))\n";

  const char* errs[] = {
    "too many arguments",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodBadNamedArg_OneError)
{
  const char* src =
    "primitive M\n"
    "  fun m[B: Any val](b: B) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    M.m(where c = U8(1))\n";

  const char* errs[] = {
    "not a parameter name",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodUpdateSugarWithoutValue_OneError)
{
  const char* src =
    "class U\n"
    "  fun update[B: Any val](i: B, v: B) => None\n"

    "primitive P\n"
    "  fun apply(u: U) =>\n"
    "    u(U8(1)) = U8(2)\n";

  const char* errs[] = {
    "cannot use sugar, update() has no parameter named \"value\"",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodDuplicateNamedArg_OneError)
{
  const char* src =
    "primitive M\n"
    "  fun m2[B: Any val](a: B, b: B, c: B) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    M.m2(U8(1) where c = U8(2), c = U8(3))\n";

  const char* errs[] = {
    "named argument is already supplied",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodTooManyArguments_OtherArgumentErrorKept)
{
  const char* src =
    "primitive M\n"
    "  fun m[B: Any val](b: B) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    M.m(U8(1), s.nope())\n";

  const char* errs[] = {
    "too many arguments",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodBadNamedArg_MismatchNotReported)
{
  // A call to a method with no type parameters also reports only the bad named
  // argument here, and not that "x" doesn't match U8.
  const char* src =
    "primitive M\n"
    "  fun m3[B: Any val](a: B, b: U8, c: B) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    M.m3(U8(1), \"x\", U8(2) where d = U8(1))\n";

  const char* errs[] = {
    "not a parameter name",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorDefaultedTooManyArgs_OtherArgErrorKept)
{
  const char* src =
    "class Foo[A: Any val = U8]\n"
    "  new create(a: A) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Foo(U8(1), s.nope())\n";

  const char* errs[] = {
    "too many arguments",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodBadNamedArg_OtherArgumentErrorKept)
{
  const char* src =
    "primitive M\n"
    "  fun m3[B: Any val](a: B, b: U8, c: B) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    M.m3(U8(1), s.nope(), U8(2) where d = U8(1))\n";

  const char* errs[] = {
    "not a parameter name",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodBadNamedArg_InnerErrorKept)
{
  const char* src =
    "primitive M\n"
    "  fun m[B: Any val](b: B) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    M.m(where c = s.nope())\n";

  const char* errs[] = {
    "not a parameter name",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorBadNamedArg_InnerErrorKept)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: A) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Foo(where c = s.nope())\n";

  const char* errs[] = {
    "not a parameter name",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorDefaultedBadNamedArg_InnerErrorKept)
{
  const char* src =
    "class Foo[A: Any val = U8]\n"
    "  new create(a: A) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Foo(where c = s.nope())\n";

  const char* errs[] = {
    "not a parameter name",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MethodDuplicateNamedArg_InnerErrorKept)
{
  const char* src =
    "primitive M\n"
    "  fun m2[B: Any val](a: B, c: B) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    M.m2(U8(1) where c = U8(1), c = s.nope())\n";

  const char* errs[] = {
    "named argument is already supplied",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, UpdateSugarNoValueParam_InnerErrorKept)
{
  const char* src =
    "primitive M\n"
    "  fun update[A: Any val](i: A) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    M(U8(1)) = s.nope()\n";

  const char* errs[] = {
    "cannot use sugar, update() has no parameter named \"value\"",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, PartialAppBadNamedArg_InnerErrorKept)
{
  const char* src =
    "primitive M\n"
    "  fun m[B: Any val](b: B) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    M~m(where c = s.nope())\n";

  const char* errs[] = {
    "not a parameter name",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MultipleBadNamedArgs_AllInnerErrorsKept)
{
  const char* src =
    "primitive M\n"
    "  fun m2[B: Any val](a: B, c: B) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    M.m2(where a = s.nope1(), d = s.nope2(), e = s.nope3())\n";

  const char* errs[] = {
    "not a parameter name",
    "couldn't find 'nope1' in 'String'",
    "couldn't find 'nope2' in 'String'",
    "couldn't find 'nope3' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, BadNamedArgEmptyArrayLiteral)
{
  const char* src =
    "primitive M\n"
    "  fun m[B: Any val](b: B) => None\n"

    "class Foo[A: Any val]\n"
    "  new create(a: A) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    M.m(where c = [])\n"
    "    Foo(where c = [])\n";

  const char* errs[] = {
    "not a parameter name",
    "an empty array literal must specify the element type",
    "not a parameter name",
    "an empty array literal must specify the element type",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, PrivateGenericType_FailedInferenceReportsPrivate)
{
  add_module("lib",
    "class _Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None");

  const char* src =
    "use l = \"lib\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    l._Foo(\"s\")\n"
    "    l._Foo~create(\"s\")\n";

  const char* errs[] = {
    "can't access a private type from another module",
    "can't access a private type from another module",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, PrivateGenericType_BareTyperefReportsPrivate)
{
  add_module("lib",
    "class _Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None");

  const char* src =
    "use l = \"lib\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let x = l._Foo\n";

  const char* errs[] = {
    "can't access a private type from another module",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, PrivateConstructor_FailedInferenceReportsPrivate)
{
  add_module("lib",
    "class Foo[A: Any val]\n"
    "  new _make(a: Array[A] val) => None\n"
    "  new _zero() => None\n"
    "  new _poly[B: Any val](a: Array[A] val) => None\n"
    "class Def[A: Any val = U8]\n"
    "  new _make(a: A, b: A) => None");

  const char* src =
    "use l = \"lib\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    l.Foo._make(\"s\")\n"
    "    l.Foo~_make(\"s\")\n"
    "    l.Foo._poly[U16](\"s\")\n"
    "    l.Foo._zero()\n"
    "    l.Def._make(U8(1), \"x\")\n";

  const char* errs[] = {
    "can't lookup private methods from outside the module",
    "can't lookup private methods from outside the module",
    "can't lookup private methods from outside the module",
    "can't lookup private methods from outside the module",
    "can't lookup private methods from outside the module",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, PrivateConstructor_UnaliasedUseReportsPrivate)
{
  add_module("lib",
    "class Foo[A: Any val]\n"
    "  new _make(a: Array[A] val) => None");

  const char* src =
    "use \"lib\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo._make(\"s\")\n";

  const char* errs[] = {
    "can't lookup private methods from outside the module",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, PrivateTypeAndPrivateConstructor_ReportsType)
{
  add_module("lib",
    "class _Bar[A: Any val]\n"
    "  new _make(a: Array[A] val) => None");

  const char* src =
    "use l = \"lib\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    l._Bar._make(\"s\")\n";

  const char* errs[] = {
    "can't access a private type from another module",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, PrivateTypeAndConstructor_InnerArgErrorKept)
{
  add_module("lib",
    "class _Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"
    "class Foo[A: Any val]\n"
    "  new _make(a: Array[A] val) => None");

  const char* src =
    "use l = \"lib\"\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    l._Foo(s.nope())\n"
    "    l.Foo._make(s.nope())\n";

  const char* errs[] = {
    "can't access a private type from another module",
    "couldn't find 'nope' in 'String'",
    "can't lookup private methods from outside the module",
    "couldn't find 'nope' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, SameModulePrivateTypeAndConstructor_InferOk)
{
  const char* src =
    "class _Foo[A: Any val]\n"
    "  new create(a: Array[A] val) => None\n"

    "class Foo[A: Any val]\n"
    "  new _make(a: Array[A] val) => None\n"

    "primitive P\n"
    "  fun apply(a: Array[U8] val) =>\n"
    "    _Foo(a)\n"
    "    Foo._make(a)\n";

  TEST_COMPILE(src);
}

TEST_F(TypeArgInferenceTest, ConstructorChain_ReportsCannotChainConstructor)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new make(a: A) => None\n"
    "  new gen[B: Any val](a: A, b: B) => None\n"
    "  new _priv(a: A) => None\n"

    "actor Act[A: Any val]\n"
    "  new make(a: A) => None\n"

    "class NoParams[A: Any val]\n"
    "  new make() => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo.>make(U8(1))\n"
    "    Foo.>gen[U8](U8(1), U8(2))\n"
    "    Foo.>_priv(U8(1))\n"
    "    Act.>make(U8(1))\n"
    "    NoParams.>make()\n";

  const char* errs[] = {
    "can't do method chaining on a constructor",
    "can't do method chaining on a constructor",
    "can't do method chaining on a constructor",
    "can't do method chaining on a constructor",
    "can't do method chaining on a constructor",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorChain_PrivateFromOtherModule)
{
  add_module("lib",
    "class Foo[A: Any val]\n"
    "  new _make(a: A) => None\n"
    "class _Priv[A: Any val]\n"
    "  new make(a: A) => None");

  const char* src =
    "use l = \"lib\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    l.Foo.>_make(U8(1))\n"
    "    l._Priv.>make(U8(1))\n"
    "    l._Priv.nope(U8(1))\n";

  const char* errs[] = {
    "can't lookup private methods from outside the module",
    "can't access a private type from another module",
    "can't access a private type from another module",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MissingMember_PostfixAndNonMemberNames)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new make(a: A) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo.nope(U8(1))\n"
    "    Foo.nope[U8](U8(1))\n"
    "    Foo~nope(U8(1))\n"
    "    Foo.>nope(U8(1))\n"
    "    Foo.nope\n"
    "    Foo.A\n"
    "    Foo.U8(U8(1))\n";

  const char* errs[] = {
    "couldn't find 'nope' in 'Foo'",
    "couldn't find 'nope' in 'Foo'",
    "couldn't find 'nope' in 'Foo'",
    "couldn't find 'nope' in 'Foo'",
    "couldn't find 'nope' in 'Foo'",
    "couldn't find 'A' in 'Foo'",
    "couldn't find 'U8' in 'Foo'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, MissingMember_ImplicitCreateCallAndBareTyperef)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new make(a: A) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo(U8(1))\n"
    "    let x = Foo\n"
    "    (U8(0), Foo)\n";

  const char* errs[] = {
    "couldn't find 'create' in 'Foo'",
    "couldn't find 'create' in 'Foo'",
    "couldn't find 'create' in 'Foo'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ConstructorChainAndMissingMember_ArgErrorsKept)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new make(a: A) => None\n"

    "primitive P\n"
    "  fun apply(s: String) =>\n"
    "    Foo.nope(s.bad())\n"
    "    Foo.>make(s.bad())\n";

  const char* errs[] = {
    "couldn't find 'nope' in 'Foo'",
    "couldn't find 'bad' in 'String'",
    "can't do method chaining on a constructor",
    "couldn't find 'bad' in 'String'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ExistingNonCtorAndHasCreate_ReportMissingTypeArgs)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: A) => None\n"
    "  fun bar(a: A) => None\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    Foo.>bar(U8(1))\n"
    "    Foo~bar(U8(1))\n"
    "    let x = Foo\n";

  const char* errs[] = {
    "not enough type arguments",
    "not enough type arguments",
    "not enough type arguments",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, FailedMethodCall_UntypedLambdaNoFalseError)
{
  const char* src =
    "primitive M\n"
    "  fun l[B: Any val](b: B, f: {(U8): U8} val) => None\n"
    "  fun c[B: Real[B] val](b: B, f: {(U8): U8} val) => None\n"
    "  fun u[B: Any val](b: B, f: ({(U8): U8} val | None)) => None\n"
    "  fun t[B: Any val](b: B, f: ({(U8): U8} val, U8)) => None\n"
    "  fun a[B: Any val](b: B, f: Array[{(U8): U8} val] val) => None\n"
    "  fun k(x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    M.l(U8(1), {(x) => x}, U8(3))\n"
    "    M.l(U8(1), {(x) => x} where zz = U8(3))\n"
    "    M.l(U8(1) where f = {(x) => x}, zz = U8(3))\n"
    "    M.l(1, {(x) => x})\n"
    "    M.c(\"s\", {(x) => x})\n"
    "    M.c[String](\"s\", {(x) => x})\n"
    "    M.u(U8(1), {(x) => x}, U8(3))\n"
    "    M.t(U8(1), ({(x) => x}, U8(2)), U8(3))\n"
    "    M.a(U8(1), recover val [{(x) => x}] end, U8(3))\n"
    "    M.k(where zz = U8(1))\n";

  const char* errs[] = {
    "too many arguments",
    "not a parameter name",
    "not a parameter name",
    "could not infer the type arguments of 'l'",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "too many arguments",
    "too many arguments",
    "too many arguments",
    "not a parameter name",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, FailedMethodCall_UntypedLambdaBodyErrorKept)
{
  const char* src =
    "primitive M\n"
    "  fun l[B: Any val](b: B, f: {(U8): U8} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    M.l(U8(1), {(x) => x.bad()}, U8(3))\n";

  const char* errs[] = {
    "too many arguments",
    "couldn't find 'bad' in 'U8'",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, FailedConstructorCall_UntypedLambdaNoFalseError)
{
  const char* src =
    "class C[B: Any val]\n"
    "  new create(b: B, f: {(U8): U8} val) => None\n"
    "  new make(b: B, f: {(U8): U8} val) => None\n"

    "class R[B: Real[B] val]\n"
    "  new create(b: B, f: {(U8): U8} val) => None\n"

    "primitive P[B: Any val]\n"
    "  fun apply(f: {(U8): U8} val) => None\n"

    "primitive M\n"
    "  fun k(x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C(U8(1), {(x) => x}, U8(3))\n"
    "    C.make(U8(1), {(x) => x}, U8(3))\n"
    "    C(1, {(x) => x})\n"
    "    C(U8(1) where f = {(x) => x}, zz = U8(3))\n"
    "    R(\"s\", {(x) => x})\n"
    "    R[String](\"s\", {(x) => x})\n"
    "    P({(x) => x})\n"
    "    M.k(where zz = U8(1))\n";

  const char* errs[] = {
    "too many arguments",
    "too many arguments",
    "could not infer the type arguments of 'C'",
    "not a parameter name",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "not enough type arguments",
    "not a parameter name",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TypeArgInferenceTest, ValidConstructorCall_NonGenericLambdaAndArray)
{
  const char* src =
    "class C[B: Any val]\n"
    "  new create(b: B, f: {(U8): U8} val, a: Array[U8] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C(U8(1), {(x) => x}, [1; 2])\n";

  TEST_COMPILE(src);
}

TEST_F(TypeArgInferenceTest, UnusedTypeParamInLambdaParam_NotEnoughTypeArgs)
{
  const char* src =
    "primitive M\n"
    "  fun l[B: Any val](f: {(U8): U8} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    M.l({(x: U8): U8 => x})\n";

  TEST_ERRORS_1(src, "not enough type arguments");
}

TEST_F(TypeArgInferenceTest, GenericClassWithThisViewpointLambdaType)
{
  const char* src =
    "class Foo[A: Any #read, B: Any val]\n"
    "  fun box f(x: {(this->A)}) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[U8, String].f({(a: U8) => None})\n";

  TEST_COMPILE_IR(src);
}

TEST_F(TypeArgInferenceTest, UnconstrainedParamConstructor_NoStackOverflow)
{
  const char* src =
    "class C[B]\n"
    "  new create(x: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C({(x) => x})\n";

  TEST_ERRORS_2(src,
    "could not infer the type arguments of 'C'",
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(TypeArgInferenceTest, CrossConstrainedParamConstructor_NoLeak)
{
  const char* src =
    "class C[A: Any val, B: {(A): A} val]\n"
    "  new create(x: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C({(x) => x})\n";

  TEST_ERRORS_2(src,
    "could not infer the type arguments of 'C'",
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(TypeArgInferenceTest, GenericFieldCallWithLambda_NoCrash)
{
  const char* src =
    "class C[B: Any val]\n"
    "  let f: U8 = 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f({(x) => x})\n";

  TEST_ERRORS_2(src,
    "not enough type arguments",
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(TypeArgInferenceTest, RawConstructorMember_ThisConstraintNotLeaked)
{
  const char* src =
    "interface val Fn[T]\n"
    "  fun apply(x: T)\n"

    "class Item\n"

    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun box make[B: Fn[this->Item ref] val](f: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[U8, U8].make({(x) => None})\n";

  TEST_ERRORS_2(src,
    "too many type arguments",
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(TypeArgInferenceTest, RawConstructorMember_ThisDirectNotLeaked)
{
  const char* src =
    "interface val Fn[T]\n"
    "  fun apply(x: T)\n"

    "class Item\n"

    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun box make2(f: Fn[this->Item ref] val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[U8, U8].make2({(x) => None})\n";

  TEST_ERRORS_2(src,
    "too many type arguments",
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(TypeArgInferenceTest, PrivateConstructor_DoesNotLeakParamToLambda)
{
  add_module("lib",
    "class Foo[B: Any val]\n"
    "  new _make(b: B, f: {(U8): U8} val) => None");

  const char* src =
    "use l = \"lib\"\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    l.Foo._make(U8(1), {(x) => x})\n";

  TEST_ERRORS_2(src,
    "can't lookup private methods from outside the module",
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(TypeArgInferenceTest, GenericConstructor_LambdaMentionsOnlyCtorTypeParam)
{
  const char* src =
    "class C[B: Any val]\n"
    "  new create[D: Any val](b: B, d: D, f: {(D): D} val) => None\n"
    "  new make[D: Any val](b: B, d: D, f: {(D): D} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C(U8(1), \"hi\", {(x) => x})\n"
    "    C.make[String](U8(1), \"hi\", {(x) => x})\n";

  TEST_COMPILE(src);
}


// A repeat loop whose body always breaks, with the value `a` or `b`. The array
// literal in its condition has no `as` type.
#define ALWAYS_BREAKS_WITH(a, b) \
  "repeat " \
  "  match c " \
  "  | true => break " a " " \
  "  | false => break " b " " \
  "  end " \
  "until if c then break [U8(3)] else true end end"
#define ALWAYS_BREAKS ALWAYS_BREAKS_WITH("U8(1)", "U8(2)")

// A repeat loop whose condition can run, with the value `a`, or an array
// literal that needs a type. The match has no `else`, but it isn't exhaustive,
// because its second case has a guard.
#define MAY_REPEAT(a) \
  "repeat " \
  "  match c " \
  "  | true => break " a " " \
  "  | let _: Bool if c => break " a " " \
  "  end; " \
  a " " \
  "until if c then break [3] else true end end"

TEST_F(TypeArgInferenceTest, RepeatConditionUnreachedAfterExhaustiveMatch)
{
  // Each call needs a type argument that the values in a loop's body give.
  struct { const char* body; const char* type; } cases[] = {
    {"one(" ALWAYS_BREAKS ")", "U8 val"},
    {"two(" ALWAYS_BREAKS ", U8(3))", "U8 val"},
    {"two(U8(3), " ALWAYS_BREAKS ")", "U8 val"},
    // The number literal gets its type from the loop.
    {"two(3, " ALWAYS_BREAKS ")", "U8 val"},
    {"Box(" ALWAYS_BREAKS ")", "Box[U8 val] ref"},
    // The class and the constructor have a type parameter each.
    {"Box2(" ALWAYS_BREAKS ", true)", "Box2[U8 val] ref"},
    {"Box2(true, " ALWAYS_BREAKS ")", "Box2[Bool val] ref"},
    {"Box2(" ALWAYS_BREAKS ", " ALWAYS_BREAKS_WITH("true", "None") ")",
      "Box2[U8 val] ref"},
    {"one(one(" ALWAYS_BREAKS "))", "U8 val"},
    {"one((" ALWAYS_BREAKS ", true))", "(U8 val, Bool val)"},
    {"one((let b = not c; " ALWAYS_BREAKS "))", "U8 val"},
    {"one(recover val " ALWAYS_BREAKS " end)", "U8 val"},
    // The match needs the type of its operand.
    {"one(match " ALWAYS_BREAKS " | let y: U8 => y end)", "U8 val"},
    // The loop's body always leaves the loop, but not with a match at its end.
    {"one(repeat if c then match c | true => break U8(1) | false => "
      "break U8(2) end else break U8(4) end "
      "until if c then break [U8(3)] else true end end)", "U8 val"},
    {"one(repeat try break U8(1) then None end "
      "until if c then break [U8(3)] else true end end)", "U8 val"},
    // The loop gets its expected type through another control expression.
    {"one(if c then " ALWAYS_BREAKS " else U8(4) end)", "U8 val"},
    {"one(match c | true => " ALWAYS_BREAKS " else U8(4) end)", "U8 val"},
    {"one(try if c then error else " ALWAYS_BREAKS " end else U8(4) end)",
      "U8 val"},
    {"one(try " ALWAYS_BREAKS " then None end)", "U8 val"},
    {"one(while c do " ALWAYS_BREAKS " else U8(4) end)", "U8 val"},
    {"one(while c do break " ALWAYS_BREAKS " else U8(4) end)", "U8 val"},
    {"one(ifdef debug then " ALWAYS_BREAKS " else U8(4) end)", "U8 val"},
    {"one(iftype T <: U8 then " ALWAYS_BREAKS " else U8(4) end)", "U8 val"},
    {"one(with d = r do " ALWAYS_BREAKS " end)", "U8 val"},
    // The break is in a call in the condition.
    {"one(repeat match c | true => break U8(1) | false => break U8(2) end "
      "until one(if c then break [U8(3)] else true end) end)", "U8 val"},
    // The loop is in the condition of another one.
    {"one(repeat match c | true => U8(1) | false => U8(2) end until ("
      ALWAYS_BREAKS_WITH("true", "false") ") end)", "U8 val"},
    // The outer loop's body has another loop, and always leaves the outer one.
    {"one(repeat match " ALWAYS_BREAKS_WITH("true", "false")
      " | true => break U8(1) | false => break U8(2) end "
      "until if c then break [U8(3)] else true end end)", "U8 val"},
    // The values of the breaks don't need an expected type.
    {"one(" ALWAYS_BREAKS_WITH("[as U8: 1]", "[as U8: 2]") ").values().next()?",
      "U8 val"},
    {"one(" ALWAYS_BREAKS_WITH("{(x: U8): U8 => x}", "{(x: U8): U8 => 1}")
      ")(1)", "U8 val"},
    {"one(" ALWAYS_BREAKS_WITH("object val fun f(): U8 => 1 end", "None") ")",
      NULL},
    // The order of the arguments doesn't change the type argument.
    {"two(" ALWAYS_BREAKS_WITH("1", "2") ", " ALWAYS_BREAKS ")", "U8 val"},
    {"two(" ALWAYS_BREAKS ", " ALWAYS_BREAKS_WITH("1", "2") ")", "U8 val"},
    {"two(" ALWAYS_BREAKS ", " ALWAYS_BREAKS_WITH("U8(1)", "None") ")",
      "(U8 val | None val)"},
    {"two(" ALWAYS_BREAKS_WITH("U8(1)", "None") ", " ALWAYS_BREAKS ")",
      "(U8 val | None val)"},
    // The break in the inner loop's `else` leaves the outer loop.
    {"one(repeat match c | true => break U8(1) | false => break U8(2) end "
      "until while c do break true else break [U8(3)] end end)", "U8 val"}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.body);
    TearDown();
    SetUp();

    std::string src = std::string("class Box[A: Any val]\n"
      "  new create(x: A) => None\n"
      "class Box2[A: Any val]\n"
      "  new create[B: Any val](x: A, y: B) => None\n"
      "class D\n"
      "  fun dispose() => None\n"
      "primitive P\n"
      "  fun one[A: Any val](x: A): A => x\n"
      "  fun two[A: Any val](x: A, y: A): A => x\n"
      "  fun f[T: Any val](c: Bool, r: D) =>\n"
      "    let z = ") + t.body;

    TEST_COMPILE(src.c_str());
    ast_t* type = type_of("z");
    ASSERT_NE((void*)NULL, type);

    // An object literal's type has a generated name.
    if(t.type != NULL)
    {
      ASSERT_STREQ(t.type, ast_print_type(type, opt.strtab));
    }
  }
}


TEST_F(TypeArgInferenceTest, RepeatConditionUnreachedSameAsExplicitTypeArgs)
{
  struct { const char* before; const char* type; const char* arg; } cases[] = {
    {"one", "[U8]", "(" ALWAYS_BREAKS ")"},
    {"Box", "[U8]", "(" ALWAYS_BREAKS ")"},
    {"one", "[U8]", "(recover val " ALWAYS_BREAKS " end)"},
    {"one", "[U8]", "(match c | true => " ALWAYS_BREAKS " else U8(4) end)"},
    {"one", "[U8]", "(try " ALWAYS_BREAKS " then None end)"},
    {"one", "[U8]", "(repeat try break U8(1) then None end "
      "until if c then break [U8(3)] else true end end)"},
    {"one", "[U8]", "(repeat match " ALWAYS_BREAKS_WITH("true", "false")
      " | true => break U8(1) | false => break U8(2) end "
      "until if c then break [U8(3)] else true end end)"},
    {"arr", "[U8]", "(" ALWAYS_BREAKS ", " MAY_REPEAT("a") ")"},
    {"rra", "[U8]", "(" MAY_REPEAT("a") ", " ALWAYS_BREAKS ")"}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(std::string(t.before) + t.arg);
    TearDown();
    SetUp();

    std::string start = std::string("class Box[A: Any val]\n"
      "  new create(x: A) => None\n"
      "primitive P\n"
      "  fun one[A: Any val](x: A) => None\n"
      "  fun arr[A: Any val](x: A, y: Array[A]) => None\n"
      "  fun rra[A: Any val](y: Array[A], x: A) => None\n"
      "  fun f(c: Bool, a: Array[U8]) =>\n"
      "    ") + t.before;
    std::string end = std::string(t.arg) + "\n"
      "actor Main\n"
      "  new create(env: Env) => P.f(true, Array[U8])\n";
    std::string inferred = start + end;
    std::string explicit_form = start + t.type + end;

    TEST_EQUIV(inferred.c_str(), explicit_form.c_str());
    TearDown();
    SetUp();
    TEST_COMPILE_IR(inferred.c_str());
  }
}


TEST_F(TypeArgInferenceTest, RepeatThatWaitsKeepsExpectedType)
{
  // In each call, at least one loop needs the parameter's type, so it must not
  // be checked before the type arguments are known.
  for(const char* body : {
    "arr(U8(1), repeat a until if c then break [3] else true end end)",
    // The array literal around the break isn't the value, but the [3] is.
    "arr(U8(1), repeat a until\n"
      "try [if c then break [3] else true end](0)? else true end end)",
    "arr(U8(1), " MAY_REPEAT("a") ")",
    "arr(U8(1), repeat match c | true => break a | false => continue end "
      "until if c then break [3] else true end else a end)",
    "arr(U8(1), if c then repeat a until if c then break [3] else true end end "
      "else a end)",
    "arr(U8(1), repeat match c | true => break [1] | false => break [2] end "
      "until true end)",
    "ArrBox(U8(1), repeat a until if c then break [3] else true end end)",
    "fn(U8(1), repeat g until if c then break {(x) => x + 1} else true end "
      "end)",
    "fn(U8(1), repeat match c | true => break g else g end "
      "until if c then break {(x) => x + 1} else true end end)",
    // The typed array literals are only a val because of the parameter.
    "val_arr(U8(1), if c then "
      "repeat v until if c then break [as U8: 3] else true end end else "
      "repeat v until if c then break [3] else true end end end)",
    "def(" ALWAYS_BREAKS_WITH("[as U8: 1]", "[as U8: 2]") ")",
    "def(repeat [as U8: 1] until if c then break [3] else true end end)",
    // The first loop gives the type argument. The body of the second loop has
    // no break, so it never leaves the loop.
    "val_arr(" ALWAYS_BREAKS ", "
      "repeat [as U8: 1] until if c then break [3] else true end end)",
    // `x` determines A, so only the last argument is checked early.
    "three(U8(1), " ALWAYS_BREAKS_WITH("[as U8: 1]", "[as U8: 2]") ", "
      ALWAYS_BREAKS ")",
    // An argument for `y` can't determine A, because its type is a union.
    "opt(" ALWAYS_BREAKS ", " ALWAYS_BREAKS_WITH("[as U8: 1]", "None") ")"})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string("class ArrBox[A: Any val]\n"
      "  new create(x: A, y: Array[A]) => None\n"
      "primitive P\n"
      "  fun arr[A: Any val](x: A, y: Array[A]) => None\n"
      "  fun val_arr[A: Any val](x: A, y: Array[A] val) => None\n"
      "  fun fn[A: Any val](x: A, y: {(A): A}) => None\n"
      "  fun def[A: Any val = U8](x: Array[A] val) => None\n"
      "  fun three[A: Any val, B: Any val](x: A, y: Array[A] val, z: B) =>\n"
      "    None\n"
      "  fun opt[A: Any val](x: A, y: (Array[A] val | None)) => None\n"
      "  fun f(c: Bool, a: Array[U8], v: Array[U8] val, g: {(U8): U8})\n"
      "  =>\n"
      "    ") + body;

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(TypeArgInferenceTest, RepeatErrorsBeforeTypeArgsAreKnown)
{
  const char* no_type_arg =
    "could not infer the type arguments of 'arr' from this call's arguments";
  const char* subtype = "right side must be a subtype of left side";

  struct { const char* body; const char* err; } cases[] = {
    // The array literal can be the value of the loop, so it needs a type.
    {"arr(repeat a until if c then break [3] else true end end)", no_type_arg},
    {"arr(" MAY_REPEAT("a") ")", no_type_arg},
    {"arr(repeat match c | true => break a | false => continue end "
      "until if c then break [3] else true end else a end)", no_type_arg},
    {"arr(repeat try if c then error else break a end then None end; a "
      "until if c then break [3] else true end end)", no_type_arg},
    {"arr(repeat a until "
      "try [if c then break [3] else true end](0)? else true end end)",
      no_type_arg},
    {"Arr(" MAY_REPEAT("a") ")",
      "could not infer the type arguments of 'Arr' from this call's arguments"},
    // The error in the loop's body hides the inference error.
    {"arr(repeat let n: U8 = \"\"; match c | true => break a end; a "
      "until if c then break [3] else true end end)", subtype},
    {"Arr(repeat let n: U8 = \"\"; match c | true => break a end; a "
      "until if c then break [3] else true end end)", subtype},
    // This error stops the pass.
    {"arr(" ALWAYS_BREAKS_WITH("(a as Array[U8])", "a") ")", "Cannot cast"},
    {"Arr(" ALWAYS_BREAKS_WITH("(a as Array[U8])", "a") ")", "Cannot cast"},
    // The loop has no value.
    {"arr(repeat match c | true => return | false => return end "
      "until if c then break [U8(3)] else true end end)",
      "an argument can't be an expression that jumps away with no value"},
    // In the recover, `d` is a tag, so the value can't be a val.
    {"one(recover val " ALWAYS_BREAKS_WITH("d", "d") " end)",
      "can't recover to this capability"},
    // The compiler can't look into the argument of `Box` before it knows the
    // type argument of `Box`. The program is valid, but needs `one[U8]`.
    {"one(repeat Box(if c then break " ALWAYS_BREAKS " else U8(4) end); U8(5) "
      "until true end)",
      "could not infer the type arguments of 'one' from this call's arguments"},
    // The same with an array literal around the break.
    {"one(repeat let w: Array[U8] = [as U8: if c then break " ALWAYS_BREAKS
      " else 4 end]; U8(5) until true end)",
      "could not infer the type arguments of 'one' from this call's arguments"},
    {"arr(repeat let w: Array[U8] = [as U8: if c then break [3] else 4 end]; "
      "a until true end)", no_type_arg}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.body);
    TearDown();
    SetUp();

    std::string src = std::string("class D\n"
      "class Arr[A: Any val]\n"
      "  new create(x: Array[A]) => None\n"
      "class Box[A: Any val]\n"
      "  new create(x: A) => None\n"
      "primitive P\n"
      "  fun one[A: Any #any](x: A) => None\n"
      "  fun arr[A: Any val](x: Array[A]) => None\n"
      "  fun f(c: Bool, a: Array[U8], d: D) =>\n"
      "    ") + t.body;

    TEST_ERRORS_1(src.c_str(), t.err);
  }
}


TEST_F(TypeArgInferenceTest, RepeatNeedsTypeArgsWithAnErrorInItsBody)
{
  // The call needs its type argument written. The compiler also wraps the array
  // literal in a `recover`, so `d` is a tag in it.
  const char* src =
    "class D\n"
    "primitive P\n"
    "  fun one[A: Any #any](x: A) => None\n"
    "  fun f(c: Bool, d: D) =>\n"
    "    one(repeat let w: Array[D] val = [as D: if c then break " ALWAYS_BREAKS
    "      else d end]; U8(5) until true end)\n";

  TEST_ERRORS_2(src,
    "could not infer the type arguments of 'one' from this call's arguments",
    "array element not a subtype of specified array type");
}


TEST_F(TypeArgInferenceTest, ArrayLiteralOutsideTheValueOfTheArgument)
{
  // The array literals don't give the arguments their values, so they need no
  // type from the parameter.
  struct { const char* body; const char* type; } cases[] = {
    {"one(if try [c](0)? else c end then U8(1) else U8(2) end)", "U8 val"},
    {"one(if c then U8(1) elseif try [c](0)? else c end then U8(2) "
      "else U8(3) end)", "U8 val"},
    {"one(while try [c](0)? else c end do U8(1) else U8(2) end)", "U8 val"},
    {"one(repeat U8(1) until try [c](0)? else c end end)", "U8 val"},
    {"one(match try [c](0)? else c end | true => U8(1) else U8(2) end)",
      "U8 val"},
    {"one(match c | let x: Bool if try [c](0)? else c end => U8(1) "
      "else U8(2) end)", "U8 val"},
    {"one(try if c then error else U8(1) end else U8(2) then "
      "try [c](0)? else c end end)", "U8 val"},
    {"Box(if try [c](0)? else c end then U8(1) else U8(2) end)",
      "Box[U8 val] ref"},
    {"two(if try [c](0)? else c end then U8(1) else None end, "
      "if try [c](0)? else c end then U8(1) else U8(2) end)",
      "(U8 val | None val)"},
    {"one(if try [c](0)? else c end then a else a end)", "Array[U8 val] val"},
    {"one(match c | (try [c](0)? else c end) => U8(3) else U8(4) end)",
      "U8 val"},
    {"one(match [c] | let y: Array[Bool] => U8(1) end)", "U8 val"},
    {"one(try if c then error else U8(1) end else U8(2) then [c] end)",
      "U8 val"},
    {"one([c].push(c))", "None val"},
    {"one(if c then [c].push(c) else U8(1) end)", "(None val | U8 val)"},
    {"one((c, [c].push(c)))", "(Bool val, None val)"},
    {"one(try [c](0)? else c end)", "Bool val"}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.body);
    TearDown();
    SetUp();

    std::string src = std::string("class Box[A: Any val]\n"
      "  new create(x: A) => None\n"
      "primitive P\n"
      "  fun one[A: Any val](x: A): A => x\n"
      "  fun two[A: Any val](x: A, y: A): A => x\n"
      "  fun f(c: Bool, a: Array[U8] val) =>\n"
      "    let z = ") + t.body;

    TEST_COMPILE(src.c_str());
    ast_t* type = type_of("z");
    ASSERT_NE((void*)NULL, type);
    ASSERT_STREQ(t.type, ast_print_type(type, opt.strtab));
  }
}


TEST_F(TypeArgInferenceTest, ArrayLiteralInTheValueOfTheArgument)
{
  // An array literal in a branch still needs the type of the parameter.
  for(const char* body : {
    "arr(if c then a else [1] end)",
    "arr(if try [c](0)? else c end then a else [1] end)",
    "arr(match c | true => a else [1] end)",
    "arr(try if c then error else a end else [1] end)"})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun arr[A: Any val](x: Array[A]) => None\n"
      "  fun f(c: Bool, a: Array[U8]) =>\n"
      "    ") + body;

    TEST_ERRORS_1(src.c_str(), "could not infer the type arguments of 'arr' "
      "from this call's arguments");
  }
}


TEST_F(TypeArgInferenceTest, ValuesOfArrayLiteralNeedsTheParameterType)
{
  // The type expected for the result of `.values()` gives the array literal its
  // element type. No other method does that.
  const char* prelude =
    "primitive P\n"
    "  fun iter[A: Any val](x: Iterator[A], y: A) => None\n"
    "  fun f(c: Bool) =>\n"
    "    ";

  std::string inferred = std::string(prelude) + "iter([1].values(), U8(2))";
  TEST_COMPILE(inferred.c_str());

  TearDown();
  SetUp();
  std::string branch = std::string(prelude) +
    "iter(if c then [1].values() else [2].values() end, U8(2))";
  TEST_COMPILE(branch.c_str());

  TearDown();
  SetUp();
  const char* open =
    "primitive P\n"
    "  fun iter[A: Any val](x: Iterator[A]) => None\n"
    "  fun f() =>\n"
    "    iter([U8(1)].values())";
  TEST_ERRORS_1(open, "could not infer the type arguments of 'iter' from this "
    "call's arguments");
}


TEST_F(TypeArgInferenceTest, LiteralOutsideTheValueGivesOneError)
{
  // The call doesn't wait for a type for these literals, so the only error is
  // the one for the literal, and not one for the call too.
  struct { const char* body; const char* error; } cases[] = {
    {"one(if [] then U8(1) else U8(2) end)",
      "an empty array literal must specify the element type or it must be "
      "inferable from context"},
    {"one({(x) => x}(1))",
      "a lambda parameter must specify a type or be inferable from context"}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.body);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun one[A: Any val](x: A): A => x\n"
      "  fun f(c: Bool) =>\n"
      "    ") + t.body;

    TEST_ERRORS_1(src.c_str(), t.error);
  }
}


TEST_F(TypeArgInferenceTest, LiteralThatAMethodIsCalledOnDoesNotPutOff)
{
  // The array literal isn't the value of the argument.
  for(const char* body : {"def([U8(1)](0)?)",
    "two(U8(1), try [U8(1); None](0)? else None end)",
    "let z: Array[T1] = eat([e](0)?, t)"})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string("trait val T1\n"
      "trait val T2 is T1\n"
      "interface val Eat[A: Any val]\n"
      "  fun eat(x: A)\n"
      "primitive P\n"
      "  fun two[A: Any val](x: A, y: A) => None\n"
      "  fun def[A: Any val = U16](x: A) => None\n"
      "  fun eat[A: Any val](g: Eat[A], x: A): Array[A] => [x]\n"
      "  fun f(e: Eat[T1], t: T2) ? =>\n"
      "    [U8(1)](0)?\n"
      "    ") + body;

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(TypeArgInferenceTest, LiteralInAConditionDoesNotChangeTheCall)
{
  // Each call is compiled with two conditions in place of %: `c`, and one with
  // an array literal. The literal gets no type from the parameter, so the result
  // is the same.
  const char* branches = "the branches of this expression have different bare "
    "lambda types";
  const char* not_assignable = "argument not assignable to parameter";

  struct { const char* body; const char* error; } cases[] =
  {
    {"two(U8(1), if % then U8(1) else None end)", NULL},
    {"two(if % then U8(1) else None end, U8(1))", NULL},
    {"two(U8(1), match % | true => U8(1) else None end)", NULL},
    {"two(U8(1), while % do U8(1) else None end)", NULL},
    {"def(repeat U8(2) until % end)", NULL},
    {"two(None, (U8(1); if % then U8(1) else None end))", NULL},
    {"def(if % then U8(1) else U8(2) end)", NULL},
    {"Two(U8(1), if % then U8(1) else None end)", NULL},

    // An untyped literal in the value still waits for the parameter's type.
    {"arr(U8(1), if % then [3] else v end)", NULL},
    {"fn(U8(1), if % then {(x) => x} else g end)", NULL},

    // With a written type argument, the branches get the parameter's type.
    {"bare[T2](t, if % then p else q end)", NULL},

    // The `if` gives A an exact type, so it isn't the type of `t`.
    {"let z: Array[T1] = eat(if % then e else e end, t)", NULL},
    {"let z: Array[T1] = tae(t, if % then e else e end)", NULL},

    // The branches have equivalent types, so they combine without the type of
    // the parameter.
    {"bare(t, if % then p else q end)", NULL},
    {"bare(if % then t else t end, if % then p else q end)", NULL},
    {"bare(t, repeat if c then p else q end until % end)", NULL},

    // The iftype isn't directly the argument, so its branches need one type.
    {"fit[None](None, if % then (iftype T <: U32 then r else s end) else s "
      "end)", branches},
    {"fit(None, if % then (iftype T <: U32 then r else s end) else s end)",
      branches},
    {"fit(None, repeat if c then (iftype T <: U32 then r else s end) else s "
      "end until % end)", branches},
    {"arr(U8(1), if % then [as U8: 3] else v end)", not_assignable}
  };

  for(const auto& t : cases)
  {
    for(const char* condition : {"c", "try [c](0)? else c end"})
    {
      std::string body = t.body;

      for(size_t at = body.find('%'); at != std::string::npos;
        at = body.find('%'))
        body.replace(at, 1, condition);

      SCOPED_TRACE(body);
      TearDown();
      SetUp();

      std::string src = "trait val T1\n"
        "trait val T2 is T1\n"
        "interface val Eat[A: Any val]\n"
        "  fun eat(x: A)\n"
        "class Two[A: Any val]\n"
        "  new create(x: A, y: A) => None\n"
        "primitive P[T: Any val]\n"
        "  fun two[A: Any val](x: A, y: A) => None\n"
        "  fun def[A: Any val = U16](x: A) => None\n"
        "  fun arr[A: Any val](x: A, y: Array[A] val) => None\n"
        "  fun fn[A: Any val](x: A, y: {(A): A} val) => None\n"
        "  fun bare[A: Any val](x: A, y: @{(A): U32}) => None\n"
        "  fun fit[A: Any val](x: A, y: @{(A, T): U32}) => None\n"
        "  fun eat[A: Any val](g: Eat[A], x: A): Array[A] => [x]\n"
        "  fun tae[A: Any val](x: A, g: Eat[A]): Array[A] => [x]\n"
        "  fun f(c: Bool, t: T2, p: @{(T2): U32}, q: @{((T1 & T2)): U32},\n"
        "    r: @{(None, U32): U32}, s: @{(None, T): U32},\n"
        "    v: Array[U8] val, g: {(U8): U8} val, e: Eat[T1])\n"
        "  =>\n"
        "    " + body;

      if(t.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      }
      else
      {
        TEST_ERRORS_1(src.c_str(), t.error);
      }
    }
  }
}


TEST_F(TypeArgInferenceTest, ErrorInArgumentWithATypeFailsTheExprPass)
{
  // The loop gets a type from its else, so the call has no error of its own.
  // test_expected_errors checks that the compile fails too.
  for(const char* body : {
    "arr(while c do break (let n: U8 = \"\"; a) else a end)",
    "Box(while c do break (let n: U8 = \"\"; a) else a end)"})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string("class Box[A: Any val]\n"
      "  new create(x: Array[A]) => None\n"
      "primitive P\n"
      "  fun arr[A: Any val](x: Array[A]) => None\n"
      "  fun f(c: Bool, a: Array[U8]) =>\n"
      "    ") + body;

    TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  }
}


// W and H are subtypes of each other, and so are Get[W] and Get[H].
static const char* const evidence_types =
  "interface val W\n"
  "  fun area(width: U8, height: U8): U8\n"
  "interface val H\n"
  "  fun area(height: U8, width: U8): U8\n"
  "interface val Get[T: Any #any]\n"
  "  fun get(): T\n"
  "trait val From[T: Any val]\n"
  "  fun from(): T\n"
  "primitive P is (W & H)\n"
  "  fun area(a: U8, b: U8): U8 => a\n"
  "primitive FromWH is (From[W] & From[H])\n"
  "  fun from(): P => P\n"
  "primitive FromHW is (From[H] & From[W])\n"
  "  fun from(): P => P\n"
  "trait val Animal\n"
  "primitive Cat is Animal\n"
  "primitive Dog is Animal\n"
  "trait val Zoo is From[Animal]\n"
  "primitive FromCatAnimal is (From[Cat] & From[Animal])\n"
  "  fun from(): Cat => Cat\n"
  "primitive FromCatZoo is (From[Cat] & Zoo)\n"
  "  fun from(): Cat => Cat\n"
  "interface Phantom[T: Any #any]\n"
  "  fun phantom()\n"
  "class C\n"
  "type Rec[X] is (None | (X, Array[Rec[X]]))\n"
  "type Rec2[X] is (None | (X, Array[Rec2[X]]))\n"
  "type Either is (Cat | Dog)\n"
  "type Id[X] is X\n"
  "primitive F\n"
  "  fun one[T: Any val](g: Get[T]): T => g.get()\n"
  "  fun from[T: Any val](g: From[T]): T => g.from()\n"
  "  fun default[T: Any val = W](a: T, b: T) => None\n"
  "  fun two[T: Any #any](a: T, b: T) => None\n"
  "  fun three[T: Any #any](a: T, b: T, c: T) => None\n"
  "  fun nested[T: Any #any](a: Get[T], b: Get[T]) => None\n"
  "  fun last[T: Any #any](a: T, b: T, c: Get[T]) => None\n"
  "  fun first[T: Any #any](c: Get[T], a: T, b: T) => None\n";


TEST_F(TypeArgInferenceTest, EquivalentTypesConflict)
{
  // Neither type is narrower than the other, and they aren't the same type.
  struct { const char* params; const char* call; } cases[] =
  {
    {"x: (Get[W] & Get[H])", "one(x)"},
    {"x: (Get[H] & Get[W])", "one(x)"},
    {"x: None", "from(FromWH)"},
    {"x: None", "from(FromHW)"},
    {"x: W, y: H", "two(x, y)"},
    {"x: Get[W], y: Get[H]", "nested(x, y)"},
    {"x: Get[W], y: Get[H]", "two(x, y)"},
    {"x: (U8, W), y: (U8, H)", "two(x, y)"},
    {"x: {(W)} val, y: {(H)} val", "two(x, y)"},

    // Every type that a provides list has for the trait counts.
    {"x: None", "from(FromCatAnimal)"},
    {"x: None", "from(FromCatZoo)"},

    // A default doesn't settle it.
    {"x: W, y: H", "default(x, y)"},

    // A call of the first one can infer X, but not a call of the second one.
    {"x: {[X: Any val](X)} val, y: {[X: Any val](Id[X])} val", "two(x, y)"},

    {"x: {[X: Any val, Y: Any val](X, Y)} val, "
      "y: {[X: Any val, Y: Any val](X, Id[Y])} val", "two(x, y)"},

    // A call of the first one can leave out the type argument.
    {"x: {[X: Any val = U8](): X} val, y: {[X: Any val](): X} val",
      "two(x, y)"},

    // The type parameter of Phantom isn't in its methods.
    {"x: Phantom[C ref], y: Phantom[this->C ref]", "two(x, y)"},
    {"x: Phantom[C val], y: Phantom[C ref]", "two(x, y)"},
    {"x: Phantom[A], y: Phantom[A!]", "two(x, y)"},

    // A recursive alias isn't the same type as what it names.
    {"x: Rec[U8], y: (None | (U8, Array[Rec[U8]]))", "two(x, y)"},
    {"x: Rec[U8], y: Rec2[U8]", "two(x, y)"},
    {"x: Get[Rec[U8]], y: Get[(None | (U8, Array[Rec[U8]]))]", "nested(x, y)"}
  };

  for(const auto& c : cases)
  {
    std::string call = c.call;
    size_t args = call.find("(x, y)");

    for(bool swap : {false, true})
    {
      if(swap)
      {
        if(args == std::string::npos)
          break;

        call.replace(args, 6, "(y, x)");
      }

      SCOPED_TRACE(std::string(c.params) + " F." + call);
      TearDown();
      SetUp();

      std::string src = std::string(evidence_types) +
        "class Q[A: Any #any]\n  fun q(" + c.params + ") =>\n    F." + call +
        "\n";
      TEST_ERRORS_1(src.c_str(), "conflicting types for type parameter 'T'");
    }
  }
}


TEST_F(TypeArgInferenceTest, TypeParameterAndItsConstraintConflict)
{
  // S can only be a String val, but it isn't the same type.
  for(const char* call : {"two(x, y)", "two(y, x)"})
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();

    std::string src = std::string("primitive F\n"
      "  fun two[T: Any val](a: T, b: T) => None\n"
      "primitive P\n"
      "  fun p[S: String val](x: S, y: String val) => F.") + call + "\n";

    TEST_ERRORS_1(src.c_str(), "conflicting types for type parameter 'T'");
  }
}


TEST_F(TypeArgInferenceTest, EquivalentInIftypeConflict)
{
  // In the branch, A is a U8, but it isn't the same type.
  const char* src =
    "primitive F\n"
    "  fun two[T: Any val](a: T, b: T) => None\n"
    "primitive P\n"
    "  fun p[A: Any val](x: A) =>\n"
    "    iftype A <: U8 then F.two(x, U8(1)) end\n";

  TEST_ERRORS_1(src, "conflicting types for type parameter 'T'");
}


TEST_F(TypeArgInferenceTest, SameTypeWrittenDifferentlyMerges)
{
  struct { const char* typeparams; const char* a; const char* b; } cases[] =
  {
    {"", "Either", "(Dog | Cat)"},
    {"", "Id[W]", "W"},
    {"", "(W & Animal)", "(Animal & W)"},
    {"", "{(U8): U8} val", "{(U8): U8} val"},
    {"", "{[X: Any val](X): X} val", "{[Y: Any val](Y): Y} val"},
    {"", "{[X: Any val, Y: Any val]((Id[X], Y))} val",
      "{[X: Any val, Y: Any val]((X, Y))} val"},
    {"[S: Con #read]", "{[X: Any #read](X, S): S->X} val",
      "{[X: Any #read](X, S): S->X} val"},
    {"", "Rec[U8]", "Rec[Id[U8]]"},
    {"", "Id[Rec[U8]]", "Rec[U8]"},

    // The viewpoints don't make the two types different.
    {"[S: Con val, T: Any val]", "S->T", "T"},
    {"[T: Any val]", "this->T", "T"},
    {"[T: Any #share]", "this->T", "T"},
    {"[S: Con val, U: Con val, T: Any #read]", "S->T", "U->T"},
    {"[S: Con val, T: Any val]", "(S->T | None)", "(None | T)"},
    {"[S: Con val, T: Any val]", "(U8, S->T)", "(U8, T)"},
    {"[S: Con val, T: Any val]", "Array[S->T] val", "Array[T] val"},

    // The ! or the ^ doesn't change the type.
    {"[T: Any val]", "T!", "T"},
    {"[T: Any val]", "T^", "T"},
    {"[T: Any #read]", "T!", "T"},
    {"[T: Any tag]", "(T! | None)", "(None | T)"},

    // The viewpoint makes the ! or the ^ irrelevant.
    {"[T: Any #any]", "box->T!", "box->T"},
    {"[T: Any #any]", "box->T^", "box->T"},
    {"[T: Any #send]", "box->T!", "box->T"},
    {"[T: Any #any]", "(box->T! | None)", "(None | box->T)"},
    {"[S: Con val, T: Any #any]", "S->T^", "S->T"},
    {"[S: Con val]", "S->C iso^", "S->C iso"},
    {"[S: Con #read]", "S->C trn!", "S->C box"},

    // The same for the type parameter of a lambda type.
    {"[S: Con val]", "{[X: Any val](X): S->X} val", "{[X: Any val](X): X} val"},
    {"", "{[X: Any val](X): X!} val", "{[X: Any val](X): X} val"},
    {"", "{[X: Any val](X!)} val", "{[Y: Any val](Y)} val"}
  };

  for(const auto& c : cases)
  {
    for(bool swap : {false, true})
    {
      const char* a = swap ? c.b : c.a;
      const char* b = swap ? c.a : c.b;
      SCOPED_TRACE(std::string(c.typeparams) + " " + a + " and " + b);

      for(const char* call : {"two", "nested"})
      {
        TearDown();
        SetUp();

        bool nested = call[0] == 'n';
        std::string src = std::string(evidence_types) + "class Q" +
          c.typeparams + "\n  fun q(x: " + (nested ? "Get[" : "") + a +
          (nested ? "]" : "") + ", y: " + (nested ? "Get[" : "") + b +
          (nested ? "]" : "") + ") =>\n    F." + call + "(x, y)\n";
        TEST_COMPILE(src.c_str());
      }
    }
  }
}


TEST_F(TypeArgInferenceTest, OrderOfArgumentsDoesNotMatter)
{
  // The arguments, and the type argument that every order of them gives.
  struct { const char* call; const char* typearg; } cases[] =
  {
    {"three%(Cat, Dog, x)", "Animal"},
    {"three%(Cat, x, Dog)", "Animal"},
    {"three%(x, Cat, Dog)", "Animal"},
    {"three%(Cat, Dog, y)", "Either"},
    {"three%(y, Dog, Cat)", "Either"},

    // Some of the arguments are subtypes of each other.
    {"three%(x, Cat, y)", "Animal"},
    {"three%(y, x, Cat)", "Animal"},

    // The exact type from a part of a parameter's type wins.
    {"last%(Cat, Dog, z)", "Animal"},
    {"first%(z, Cat, Dog)", "Animal"},
    {"last%(Cat, Cat, z)", "Animal"},
    {"first%(z, Cat, Cat)", "Animal"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.call);
    TearDown();
    SetUp();

    std::string call = c.call;
    size_t at = call.find('%');
    std::string src = std::string(evidence_types) +
      "class Q\n  fun q(x: Animal, y: Either, z: Get[Animal]) =>\n    F.";
    std::string inferred = src + call.substr(0, at) + call.substr(at + 1) +
      "\n";
    std::string written = src + call.substr(0, at) + "[" + c.typearg + "]" +
      call.substr(at + 1) + "\n";
    TEST_EQUIV(inferred.c_str(), written.c_str());
  }
}


TEST_F(TypeArgInferenceTest, NarrowestTypeThatFitsWins)
{
  // h.t gives val->A!, which is wider than val->A. Both arguments fit both.
  const char* src =
    "class Hold[X: Any #any]\n"
    "  let t: X\n"
    "  new create(a: X) => t = consume a\n"
    "primitive F\n"
    "  fun pick[T: Any #any](a: T, b: T): T => consume a\n"
    "class Q[A: Any #any]\n"
    "  fun q1(y: val->A, h: Hold[A] val): val->A =>\n"
    "    F.pick(h.t, y)\n"
    "  fun q2(y: val->A, h: Hold[A] val): val->A =>\n"
    "    F.pick(y, h.t)\n";

  TEST_COMPILE(src);
}


TEST_F(TypeArgInferenceTest, WiderTypeArgumentOfAViewIsNoView)
{
  // For a ref, box->A is a box, which a #share type parameter can't be. The
  // type argument is the bound, a tag, and a tag isn't a box->A.
  std::string start =
    "class C\n"
    "class val D\n"
    "type Both is (C ref | D val)\n"
    "primitive F\n"
    "  fun same[X: Any #share](x: X): X => x\n"
    "  fun give[X: Any #share](x: X, f: {(X)} val) => f(x)\n"
    "  fun give_either[X: (C tag | D val)](x: X, f: {(X)} val) => f(x)\n"
    "  fun read[X: (C box | D val)](x: X) => None\n"
    "class Q\n";

  TEST_ERRORS_1((start +
    "  fun q[A: C #any](x: box->A): box->A => F.same(x)\n").c_str(),
    "function body isn't the result type");
  TearDown();
  SetUp();
  TEST_ERRORS_1((start +
    "  fun q[A: C #any](x: box->A, f: {(box->A)} val) =>\n"
    "    F.give(x, f)\n").c_str(),
    "argument not assignable to parameter");
  TearDown();
  SetUp();
  TEST_ERRORS_1((start +
    "  fun q[A: (C #any | D val)](x: box->A, f: {(box->A)} val) =>\n"
    "    F.give_either(x, f)\n").c_str(),
    "type argument is outside its constraint");

  for(const char* fun : {
    "q[A: C #any](x: box->A): C tag => F.same(x)",
    "q[A: C #any](x: box->A, f: {(C tag)} val) => F.give(x, f)",
    "q[A: C #share](x: box->A): box->A => F.same(x)",
    // Each member of the constraint fits a member of the other one.
    "q[A: (C ref | D val)](x: box->A) => F.read(x)",
    "q[A: Both](x: box->A) => F.read(x)",
    "q[A: (C tag | D val)](x: box->A, f: {(box->A)} val) => "
      "F.give_either(x, f)"})
  {
    SCOPED_TRACE(fun);
    TearDown();
    SetUp();
    TEST_COMPILE((start + "  fun " + fun + "\n").c_str());
  }
}


TEST_F(TypeArgInferenceTest, ElementsOfAnArray)
{
  for(const char* cap : {"", ": Any #any", ": Any #send", ": Any #read"})
  {
    for(const char* call : {"Same(x, xs(1)?)", "Same(xs(1)?, x)",
      "Same(x, consume y)", "Same(consume y, x)", "Same(xs(0)?, xs(1)?)",
      "Same(if b then x else None end, try xs(1)? else None end)"})
    {
      SCOPED_TRACE(std::string("[A") + cap + "] " + call);
      TearDown();
      SetUp();

      std::string src = std::string("primitive Same\n"
        "  fun apply[T](a: T, b: T) => None\n"
        "class Q\n  fun q[A") + cap + "](xs: Array[A] box, x: box->A, "
        "y: box->A, b: Bool) ? =>\n    xs(2)?\n    " + call + "\n";
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(TypeArgInferenceTest, ConsumedAndUnconsumedArgument)
{
  // The unconsumed argument can't be passed as an iso or a trn, so its alias
  // is the type argument.
  for(const char* cap : {"iso", "trn"})
  {
    for(const char* call : {
      "two(consume x, y)", "two(y, consume x)",
      "three(consume x, consume z, y)", "three(y, consume x, consume z)",
      "two((consume x, U8(1)), (y, U8(1)))",
      "two(if b then consume x else None end, if b then y else None end)",
      "read(consume x, y)", "read(y, consume x)",
      "two(consume x, consume z)", "Pair(consume x, y)", "Pair(y, consume x)"})
    {
      // Nothing that a #read constraint allows takes an iso that isn't
      // consumed.
      if((cap[0] == 'i') && (call[0] == 'r'))
        continue;

      SCOPED_TRACE(std::string(cap) + " " + call);
      TearDown();
      SetUp();

      bool pair = call[0] == 'P';
      std::string src = std::string(evidence_types) +
        "class Pair[T]\n  new create(a: T, b: T) => None\n"
        "primitive R\n  fun read[T: C #read](a: T, b: T) => None\n"
        "class Q\n  fun q(x: C " + cap + ", y: C " + cap + ", z: C " + cap +
        ", b: Bool) =>\n    " + (pair ? "" : (call[0] == 'r') ? "R." : "F.") +
        call + "\n";
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(TypeArgInferenceTest, LargeUnionMergesWithItself)
{
  // With more members than this, comparing each with each takes more than
  // GUARD_WORK_LIMIT.
  std::string src = evidence_types;
  std::string type = "(";

  for(int i = 0; i < 460; i++)
  {
    std::string name = "P" + std::to_string(i);
    src += "primitive " + name + "\n";
    type += (i > 0 ? " | " : "") + name;
  }

  src += "type Big is " + type + ")\n"
    "class Q\n  fun q(x: Big, y: Get[Big], z: Get[" + type + ")]) =>\n"
    "    F.two(x, x)\n    F.nested(y, y)\n    F.nested(y, z)\n";
  TEST_COMPILE(src.c_str());
}


TEST_F(TypeArgInferenceTest, ConflictErrorNamesBothTypes)
{
  struct
  {
    const char* call;
    const char* a;
    const char* b;
    const char* why;
  } cases[] =
  {
    {"one(x)",
      "this argument gives W val for 'T', from (Get[W val] val & Get[H val] ",
      "this argument gives H val for 'T', from (Get[W val] val & Get[H val] ",
      "each type is a subtype of the other, but they aren't the same type"},
    {"two(w, h)",
      "this argument gives W val for 'T'",
      "this argument gives H val for 'T'",
      "every argument fits both types, but they aren't the same type"},

    // Cat fits Animal, so the error names Cat and W.
    {"three(Cat, an, w)",
      "this argument gives Cat val for 'T'",
      "this argument gives W val for 'T'",
      "the types must be the same, or one a subtype of the other"},

    // Without the viewpoint they would be the same.
    {"nested(v, r)",
      "this argument gives this->C ref for 'T', from Get[",
      "this argument gives C ref for 'T', from Get[",
      "the types must be exactly the same, because 'T' is only a part of"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.call);
    TearDown();
    SetUp();

    std::string src = std::string(evidence_types) +
      "class Q\n  fun q(x: (Get[W] & Get[H]), w: W, h: H, an: Animal, "
      "v: Get[this->C ref], r: Get[C ref]) =>\n    F." +
      c.call + "\n";
    const char* errs[] = {
      "the arguments give conflicting types for type parameter 'T'", NULL};
    std::vector<const char*> frame = {c.a, c.b, c.why};

    if(c.call[1] == 'h')
      frame.push_back("the type that every argument fits is used");

    frame.push_back("write the type argument to choose between them");
    frame.push_back(NULL);
    const char** frames[] = {frame.data(), NULL};

    DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
  }
}


TEST_F(TypeArgInferenceTest, DefaultTypeArgWithIftypeNumericLiteral)
{
  const char* valid_src =
    "type Pair[X: Any val] is (X, X)\n"
    "type Tup[X: Any val] is (X, Bool)\n"
    "interface val HasAdd[A: Real[A] val]\n"
    "  fun add(a: A): A\n"
    "interface val ContraBox[E]\n"
    "  fun put(e: E)\n"
    "class val CBox[E] is ContraBox[E]\n"
    "  fun put(e: E) => None\n"
    "struct S\n"
    "  var x: U8 = 0\n"
    "class val RecBox[E]\n"
    "class val ValBox[X: Any val]\n"
    "  let v: X\n"
    "  new val create(v': X) => v = v'\n"
    "class PrunedBox[X: Any val = (Bool | String)]\n"
    "  new create(x: (Array[X] | Any val), y: X) => None\n"
    "class val GenCtor[X: Any val]\n"
    "  new val create[Y: Any val](x: X, y: Y) => None\n"
    "class val GenCtorNum[X: Any val]\n"
    "  new val create[Y: (U8 | U16)](x: X, y: Y) => None\n"
    "interface val IMarker\n"
    "  fun m(): None\n"
    "interface IRefMarker\n"
    "  fun box m(): None\n"
    "class val U8Only[E: (U8 | None)]\n"
    "class val U16Only[E: (U16 | None)]\n"
    "  fun m(): None => None\n"
    "class val OtherMarker is IMarker\n"
    "  fun m(): None => None\n"
    "class U16OnlyRef[E: (U16 | None)]\n"
    "  new ref create() => None\n"
    "  fun box m(): None => None\n"
    "class val Encl[A: (U8 | U16)]\n"
    "  fun h[Y: Any val](x: A, y: Y): A => x\n"
    "primitive P\n"
    "  fun id[X: Any val](x: X): X => x\n"
    "  fun g[A: (U8 | U16 | String), X: Any val = A](d: A, x: X): X => x\n"
    "  fun g_any[A: Any #any, X: Any #any = A](d: A, x: X): X => consume x\n"
    "  fun g_rec_any[A: Any #any, X: (RecBox[X] val | A) = A](\n"
    "    d: A, x: X): X => consume x\n"
    "  fun g_num[A: (U8 | U16 | U32 | F32), X: Any val = A](\n"
    "    d: A, x: X): X => x\n"
    "  fun g_pair_num[A: (U8 | U16 | U32 | F32), X: Any val = A](\n"
    "    d: A, x: (X, X)): X => x._1\n"
    "  fun g_arr[A: (U8 | U16 | U32 | F32), X: Any #any = Array[A]](\n"
    "    d: A, x: X): X => x\n"
    "  fun g_bit[A: (U64 | F64), X: Any val = A](d: A, x: X): X => x\n"
    "  fun g_formal_op[A: Any val, X: Any val = A](d: A, x: X): X => x\n"
    "  fun g_unwriteable_tup[T: (U16 | U8 | None),\n"
    "    X: Any val = (Any val, T)](d: T, x: X): X => x\n"
    "  fun g_pruned_tup[T: (U16 | U8 | None),\n"
    "    X: Any val = (IMarker, T)](d: T, x: (IMarker | X)): (IMarker | X)\n"
    "  => x\n"
    "  fun g_pruned_rec[T: (U16 | U8 | None),\n"
    "    X: Any val = (IRefMarker val | T)](\n"
    "    d: T, x: (Any ref | X)): (Any ref | X)\n"
    "  => x\n"
    "  fun g_pruned_direct[X: (RecBox[X] val | U8 | U16) = (U8 | U16)](\n"
    "    x: (IMarker | X), y: X): X\n"
    "  => y\n"
    "  fun g_pruned_direct_rec[X: (RecBox[X] val | U8 | U16) = (U8 | U16)](\n"
    "    x: (IRefMarker val | X), y: X): X\n"
    "  => y\n"
    "  fun g_pruned_direct_tup[X: (RecBox[X] val | U8 | U16) = (U8 | U16)](\n"
    "    x: ((IMarker, U8) | X), y: X): X\n"
    "  => y\n"
    "  fun f_pruned_arr[X: Any val = (Bool | String)](\n"
    "    x: (Array[X] | Any val), y: X): Array[X]\n"
    "  => Array[X]\n"
    "  fun f_pruned_union[A: (U8 | U16),\n"
    "    X: (A | U16 | String) = (A | U16 | String)](\n"
    "    d: A, x: (U8 | X), y: X): Array[X]\n"
    "  => Array[X]\n"
    "  fun f_bool_add[A: (U64 | String), X: Any val = (A | Bool)](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun f_bool[A: (U8 | String), X: Any val = (A | Bool)](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun f_float[T: (Real[T] val & Number), X: Any val = (T | Bool)](\n"
    "    d: T, x: X, y: X): X => x\n"
    "  fun f_float_pair[T: (Real[T] val & Number), X: Any val = (T | Bool)](\n"
    "    d: T, x: (X, X), y: X): X => y\n"
    "  fun f_float_other[T: (Real[T] val & Number),\n"
    "    X: Any val = (T | (F32, F32) | Bool)](d: T, x: X, y: X): X => x\n"
    "  fun f_any_pair[T: (U8 | None | String), X: Any val = Any val](\n"
    "    d: T, x: (X, U8), y: X): X => y\n"
    "  fun f_same[A: (U8 | String), X: Any val = A](d: A, x: X, y: X): X => x\n"
    "  fun f_pair[A: (U8 | F32 | String), X: Any val = A](\n"
    "    d: A, x: (X, X), y: X): X => y\n"
    "  fun f_alias_pair[A: (U8 | F32 | String), X: Any val = A](\n"
    "    d: A, x: Pair[X], y: X): X => y\n"
    "  fun f_tup[A: (U8 | String), X: Any val = ((A | Bool), Bool)](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun f_alias_tup[A: (U8 | String), X: Any val = Tup[(A | Bool)]](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun f_union_tup[A: (U8 | String),\n"
    "    X: Any val = ((Bool, Bool, Bool) | ((A | Bool), Bool))](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun f_ctrl[A: (U8 | String), X: Any val = (A | (A, A))](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun f_ambig[A: (U8 | String), X: Any val = (A | U16)](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun f_bare[A: (U8 | String), X: Any val = A](d: A, x: X, y: X): X => x\n"
    "  fun f_contra[T: (U8 | String | None), A: Any val = T,\n"
    "    X: Any val = (A | Bool)](\n"
    "    t: Array[T], d: ContraBox[A], x: X, y: X): X => x\n"
    "  fun f_contra_tup[T: (U8 | String), A: Any val = T,\n"
    "    X: Any val = ((A | Bool), Bool)](\n"
    "    t: Array[T], d: ContraBox[A], x: X, y: X): X => x\n"
    "  fun f_contra_alias_tup[T: (U8 | String), A: Any val = T,\n"
    "    X: Any val = Tup[(A | Bool)]](\n"
    "    t: Array[T], d: ContraBox[A], x: X, y: X): X => x\n"
    "  fun f_contra_union_tup[T: (U8 | String), A: Any val = T,\n"
    "    X: Any val = ((Bool, Bool, Bool) | ((A | Bool), Bool))](\n"
    "    t: Array[T], d: ContraBox[A], x: X, y: X): X => x\n"
    "  fun f_contra_pair[T: (U8 | String), A: Any val = T,\n"
    "    X: Any val = (A | Bool)](\n"
    "    t: Array[T], d: ContraBox[A], x: (X, X), y: X): X => y\n"
    "  fun f_contra_pair_u8[T: (U8 | String | None), A: Any val = T,\n"
    "    X: Any val = (A | Bool)](\n"
    "    t: Array[T], d: ContraBox[A], x: (X, U8), y: X): X => y\n"
    "  fun f_contra_other[T: (U8 | String), A: Any val = T,\n"
    "    X: Any val = (A | (U16, U16))](\n"
    "    t: Array[T], d: ContraBox[A], x: (X, U8), y: X): X => y\n"
    "  fun f_view_uif[T: String #read, A: String #read = T,\n"
    "    X: Any #any = (A->Real[U8] ref | Bool)](\n"
    "    t: Array[T], d: ContraBox[A], x: X, y: X): X => x\n"
    "  fun f_view_uif_ok[T: String #read,\n"
    "    X: Any #any = (T->Real[U8] box | Bool)](d: T, x: X, y: X): X => x\n"
    "  fun f_tup_top[T: (U8 | String tag), X: Any val = Any val](\n"
    "    d: T, x: ((T, Bool) | X), y: X): Array[X]\n"
    "  => Array[X]\n"
    "  fun f_view_mix[T: String #read, A: String #read = T,\n"
    "    X: Any #any = ((A->Real[U8] ref, Bool) | (U8, String))](\n"
    "    t: Array[T], d: ContraBox[A], x: X, y: X): X => x\n"
    "  fun test_kept[A: (U8 | U16 | String)](a: A) =>\n"
    "    let r1: A = g(a, iftype A <: U8 then 1 else a end)\n"
    "    let r2: A = g(a, (iftype A <: U8 then 1 else a end))\n"
    "    let r3: A =\n"
    "      g(a, iftype A <: U8 then 1 elseif A <: U16 then 256 else a end)\n"
    "  fun test_kept_with_evidence[A: (U8 | String), B: A, C: (U8 | String)](\n"
    "    cond: Bool, a: A, b: B) ?\n"
    "  =>\n"
    "    let r1: (A | Bool) =\n"
    "      f_bool(a, iftype A <: U8 then 1 else true end, true)\n"
    "    let r2: A =\n"
    "      f_same(a,\n"
    "        iftype A <: U8 then\n"
    "          1\n"
    "        elseif A <: String then\n"
    "          \"hi\"\n"
    "        else\n"
    "          error\n"
    "        end,\n"
    "        b)\n"
    "    let r3: A =\n"
    "      f_same(a,\n"
    "        (iftype A <: U8 then\n"
    "          1\n"
    "        elseif A <: String then\n"
    "          \"hi\"\n"
    "        else\n"
    "          error\n"
    "        end),\n"
    "        b)\n"
    "    let r4: A =\n"
    "      f_pair(a, iftype A <: U8 then (1, U8(2)) else (a, a) end, b)\n"
    "    let r5: A =\n"
    "      f_alias_pair(a, iftype A <: U8 then (1, U8(2)) else (a, a) end, b)\n"
    "    let r6: ((A | Bool), Bool) =\n"
    "      f_tup(a,\n"
    "        (iftype A <: (Real[A] val & Number) then 1 else true end, true),\n"
    "        (true, true))\n"
    "    let r6a: Tup[(A | Bool)] =\n"
    "      f_alias_tup(a,\n"
    "        (iftype A <: (Real[A] val & Number) then 1 else true end, true),\n"
    "        (true, true))\n"
    "    let r6b: ((Bool, Bool, Bool) | ((A | Bool), Bool)) =\n"
    "      f_union_tup(a,\n"
    "        (iftype A <: (Real[A] val & Number) then 1 else true end, true),\n"
    "        (true, true))\n"
    "    let r7: (A | Bool) =\n"
    "      f_bool(a,\n"
    "        if cond then\n"
    "          iftype A <: (Real[A] val & Number) then 1 else true end\n"
    "        else\n"
    "          true\n"
    "        end,\n"
    "        true)\n"
    "    let r7b: (A | Bool) =\n"
    "      f_bool(a,\n"
    "        recover val\n"
    "          iftype A <: (Real[A] val & Number) then 1 else true end\n"
    "        end,\n"
    "        true)\n"
    "    let r8: A =\n"
    "      f_pair(a,\n"
    "        iftype A <: U8 then\n"
    "          iftype C <: String then (1, U8(2)) else (U8(2), 1) end\n"
    "        else\n"
    "          (a, a)\n"
    "        end,\n"
    "        b)\n"
    "    let r9: (A | (A, A)) =\n"
    "      f_ctrl(a,\n"
    "        iftype A <: U8 then\n"
    "          if cond then 1 else (U8(2), U8(3)) end\n"
    "        else\n"
    "          a\n"
    "        end,\n"
    "        b)\n"
    "    let r10: A =\n"
    "      f_same(a,\n"
    "        iftype A <: String then error elseif A <: U8 then 1 else a end,\n"
    "        b)\n"
    "  fun test_direct_nonconcrete_float[T: (Real[T] val & Number)](\n"
    "    cond: Bool, t: T)\n"
    "  =>\n"
    "    let r1: (T | Bool) =\n"
    "      f_float(t, iftype T <: Float then 1.0 else true end, true)\n"
    "    let r2: (T | Bool) =\n"
    "      f_float_pair(t,\n"
    "        iftype T <: Float then (t, 1.0) else (true, true) end,\n"
    "        true)\n"
    "    let r3: (T | (F32, F32) | Bool) =\n"
    "      f_float_other(t,\n"
    "        iftype T <: Float then\n"
    "          if cond then t else (1.0, 1.0) end\n"
    "        else\n"
    "          true\n"
    "        end,\n"
    "        true)\n"
    "  fun test_direct_unwriteable_keeps_default[T: (U8 | None | String)](\n"
    "    t: T)\n"
    "  =>\n"
    "    let r: Any val =\n"
    "      f_any_pair(t,\n"
    "        iftype T <: (U8 | None) then (U8Only[T], 1) else (U8(0), 1) end,\n"
    "        U8(0))\n"
    "  fun test_uninferred_call_sibling_unify[A: (U8 | U16 | String)](\n"
    "    a: A)\n"
    "  =>\n"
    "    let u1: U8 = id(iftype A <: U8 then 1 else U8(0) end)\n"
    "    let u2: ValBox[U8] = ValBox(iftype A <: U8 then 1 else U8(0) end)\n"
    "    let u3: U8 = g(a, iftype A <: U8 then 1 else U8(0) end)\n"
    "    let u4: GenCtor[U8] =\n"
    "      GenCtor(U8(0), iftype A <: U8 then 1 else U8(0) end)\n"
    "    let u5 = f_pruned_arr(iftype A <: U8 then 1 else U8(0) end, true)\n"
    "    let u5_check: Array[(Bool | String)] = u5\n"
    "    let u6 =\n"
    "      PrunedBox(where x = iftype A <: U8 then 1 else U8(0) end,\n"
    "        y = true)\n"
    "    let u6_check: PrunedBox[(Bool | String)] = u6\n"
    "    let u7 =\n"
    "      f_pruned_arr(iftype A <: U8 then 1 + 2 else U64(0) end, true)\n"
    "    let u7_check: Array[(Bool | String)] = u7\n"
    "    let u8 =\n"
    "      f_pruned_arr(\n"
    "        iftype A <: U8 then (1 + 2, 3) else (U64(0), U64(0)) end,\n"
    "        true)\n"
    "    let u8_check: Array[(Bool | String)] = u8\n"
    "    let u9 =\n"
    "      f_pruned_arr(\n"
    "        iftype A <: U8 then (\"hi\", 1) else (\"bye\", U64(0)) end,\n"
    "        true)\n"
    "    let u9_check: Array[(Bool | String)] = u9\n"
    "    let u10: U8 =\n"
    "      id(iftype A <: U8 then recover val 1 end else U8(0) end)\n"
    "    let u11: (U16 | U8) =\n"
    "      id(\n"
    "        iftype A <: (U8 | U16) then\n"
    "          iftype A <: U16 then 256 else U16(0) end\n"
    "        else\n"
    "          U8(0)\n"
    "        end)\n"
    "  fun test_pruned_union_sibling_unify[A: (U8 | U16)](a: A) =>\n"
    "    let r: Array[(A | U16 | String)] =\n"
    "      f_pruned_union(a, iftype A <: U8 then 1 else U8(0) end, \"hi\")\n"
    "  fun test_unify_failure_no_branch_mutation[\n"
    "    A: (U8 | U16 | U32 | F32)](a: A) ?\n"
    "  =>\n"
    "    let r1: A =\n"
    "      g_any(a,\n"
    "        iftype A <: U16 then\n"
    "          U16(0)\n"
    "        elseif A <: S val then\n"
    "          recover val S end\n"
    "        elseif A <: U8 then\n"
    "          1\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r1a: A =\n"
    "      g_rec_any(a,\n"
    "        iftype A <: U16 then\n"
    "          U16(0)\n"
    "        elseif A <: S val then\n"
    "          recover val S end\n"
    "        elseif A <: U8 then\n"
    "          1\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r2: A =\n"
    "      g_num(a,\n"
    "        iftype A <: U16 then\n"
    "          1\n"
    "        elseif A <: F32 then\n"
    "          1.0\n"
    "        elseif A <: U8 then\n"
    "          U8(0)\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r2a: A =\n"
    "      g_pair_num(a,\n"
    "        iftype A <: U16 then\n"
    "          (1, 1)\n"
    "        elseif A <: F32 then\n"
    "          (1.0, 1.0)\n"
    "        elseif A <: U8 then\n"
    "          (U8(0), U8(0))\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r3: A =\n"
    "      g_num(a,\n"
    "        iftype A <: U32 then\n"
    "          1\n"
    "        elseif A <: U16 then\n"
    "          256\n"
    "        elseif A <: U8 then\n"
    "          U8(0)\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r3a: A =\n"
    "      g_pair_num(a,\n"
    "        iftype A <: U32 then\n"
    "          (1, 1)\n"
    "        elseif A <: U16 then\n"
    "          (256, 256)\n"
    "        elseif A <: U8 then\n"
    "          (U8(0), U8(0))\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    // Untyped array literals are deferred during call argument inference and
    // coerced against default `X = Array[A]`.
    "    let r3b: Array[A] =\n"
    "      g_arr(a,\n"
    "        iftype A <: U32 then\n"
    "          [1]\n"
    "        elseif A <: U16 then\n"
    "          [256]\n"
    "        elseif A <: U8 then\n"
    "          Array[U8]\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r4: A =\n"
    "      g_num(a,\n"
    "        iftype A <: U32 then\n"
    "          256\n"
    "        elseif A <: U16 then\n"
    "          1\n"
    "        elseif A <: U8 then\n"
    "          U8(0)\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r5: A =\n"
    "      g_num(a,\n"
    "        iftype A <: F32 then\n"
    "          1.0\n"
    "        elseif A <: U16 then\n"
    "          1\n"
    "        elseif A <: U8 then\n"
    "          U8(0)\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r6: A =\n"
    "      g_num(a,\n"
    "        iftype A <: U32 then\n"
    "          256\n"
    "        else\n"
    "          iftype A <: U16 then\n"
    "            1\n"
    "          elseif A <: U8 then\n"
    "            U8(0)\n"
    "          else\n"
    "            error\n"
    "          end\n"
    "        end)\n"
    "  fun test_kept_binop_nondirect[A: (U64 | String)](cond: Bool, a: A) =>\n"
    "    let r: (A | Bool) =\n"
    "      f_bool_add(a,\n"
    "        if cond then\n"
    "          iftype A <: (Real[A] val & Number & HasAdd[A]) then\n"
    "            1 + 2\n"
    "          else\n"
    "            true\n"
    "          end\n"
    "        else\n"
    "          true\n"
    "        end,\n"
    "        true)\n"
    "  fun test_bitop_vs_float_sibling[A: (U64 | F64)](a: A) ? =>\n"
    "    let r1: A =\n"
    "      g_bit(a,\n"
    "        iftype A <: U64 then\n"
    "          1 << 2\n"
    "        elseif A <: F64 then\n"
    "          F64(0)\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r2: A =\n"
    "      g_bit(a,\n"
    "        iftype A <: U64 then\n"
    "          not 1\n"
    "        elseif A <: F64 then\n"
    "          F64(0)\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "  fun test_formal_op_sibling[A: (Real[A] val & Unsigned)](a: A) =>\n"
    "    let r: A =\n"
    "      g_formal_op(a, iftype A <: U64 then 1 << 2 else a end)\n"
    "  fun test_formal_op_sibling_ok[\n"
    "    A: (Real[A] val & Unsigned & HasAdd[A])](a: A)\n"
    "  =>\n"
    "    let r = f_pruned_arr(iftype A <: U64 then 1 + 2 else a end, true)\n"
    "    let r_check: Array[(Bool | String)] = r\n"
    "  fun test_unify_unwriteable_sibling[T: (U16 | U8 | None)](\n"
    "    cond: Bool, t: T) ?\n"
    "  =>\n"
    "    let r1: (Any val, T) =\n"
    "      g_unwriteable_tup(t,\n"
    "        iftype T <: U16 then\n"
    "          (U16Only[T], 1)\n"
    "        elseif T <: U8 then\n"
    "          (\"hi\", U8(0))\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r2: (IMarker | (IMarker, T)) =\n"
    "      g_pruned_tup(t,\n"
    "        iftype T <: U16 then\n"
    "          (U16Only[T], 1)\n"
    "        elseif T <: U8 then\n"
    "          (OtherMarker, U8(0))\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r3: (Any ref | IRefMarker val | T) =\n"
    "      g_pruned_rec(t,\n"
    "        iftype T <: U16 then\n"
    "          recover val if cond then U16OnlyRef[T] else 1 end end\n"
    "        elseif T <: U8 then\n"
    "          U8(0)\n"
    "        else\n"
    "          error\n"
    "        end)\n"
    "    let r4: (U8 | U16) =\n"
    "      g_pruned_direct(\n"
    "        iftype T <: U16 then\n"
    "          if cond then U16Only[T] else 1 end\n"
    "        elseif T <: U8 then\n"
    "          U8(0)\n"
    "        else\n"
    "          error\n"
    "        end,\n"
    "        U16(0))\n"
    "    let r5: (U8 | U16) =\n"
    "      g_pruned_direct_rec(\n"
    "        iftype T <: U16 then\n"
    "          recover val if cond then U16OnlyRef[T] else 1 end end\n"
    "        elseif T <: U8 then\n"
    "          U8(0)\n"
    "        else\n"
    "          error\n"
    "        end,\n"
    "        U16(0))\n"
    "    let r6: (U8 | U16) =\n"
    "      g_pruned_direct_tup(\n"
    "        iftype T <: U16 then\n"
    "          if cond then (U16Only[T], 1) else 1 end\n"
    "        elseif T <: U8 then\n"
    "          (OtherMarker, U8(0))\n"
    "        elseif T <: None then\n"
    "          U8(0)\n"
    "        else\n"
    "          error\n"
    "        end,\n"
    "        U16(0))\n"
    "  fun test_enclosing_param_still_defers[A: (U8 | U16)]() ? =>\n"
    "    let r: A =\n"
    "      Encl[A].h(\n"
    "        iftype A <: U16 then 1 elseif A <: U8 then U8(0) else error end,\n"
    "        true)\n"
    "    let c: GenCtorNum[U8] =\n"
    "      GenCtorNum.create[A](U8(0),\n"
    "        iftype A <: U16 then 1 elseif A <: U8 then U8(0) else error end)\n"
    "  fun test_typed_tuple_branch[A: (U8 | F32 | String), B: A](\n"
    "    a: A, b: B)\n"
    "  =>\n"
    "    let r1: A =\n"
    "      f_pair(a,\n"
    "        iftype A <: U8 then\n"
    "          (U8(1), U8(2))\n"
    "        elseif A <: F32 then\n"
    "          (1.0, F32(2))\n"
    "        else\n"
    "          (a, a)\n"
    "        end,\n"
    "        b)\n"
    "    let r2: A =\n"
    "      f_alias_pair(a,\n"
    "        iftype A <: U8 then\n"
    "          (U8(1), U8(2))\n"
    "        elseif A <: F32 then\n"
    "          (1.0, F32(2))\n"
    "        else\n"
    "          (a, a)\n"
    "        end,\n"
    "        b)\n"
    "  fun test_nondirect_outside_rejects_default[T: (U8 | String)](\n"
    "    cond: Bool, t: Array[T], d: CBox[(U8 | String)])\n"
    "  =>\n"
    "    // Inside an `if` or tuple, `1` leaves `iftype T <: U8` as `U8`,\n"
    "    // which does not fit `(T | Bool)`, so the compiler rejects default\n"
    "    // `A = T` and infers `A = (U8 | String)`.\n"
    "    let r1: (U8 | String | Bool) =\n"
    "      f_contra(t, d,\n"
    "        if cond then iftype T <: U8 then 1 else true end else true end,\n"
    "        true)\n"
    "    let r1a: (U8 | String | Bool) =\n"
    "      f_contra(t, d,\n"
    "        if cond then\n"
    "          iftype T <: U8 then 1 + 2 else true end\n"
    "        else\n"
    "          true\n"
    "        end,\n"
    "        true)\n"
    "    let r1b: (U8 | String | Bool) =\n"
    "      f_contra(t, d,\n"
    "        recover val iftype T <: U8 then 1 else true end end,\n"
    "        true)\n"
    "    let r2: ((U8 | String | Bool), Bool) =\n"
    "      f_contra_tup(t, d,\n"
    "        (iftype T <: U8 then 1 else true end, true),\n"
    "        (true, true))\n"
    "    let r2a: Tup[(U8 | String | Bool)] =\n"
    "      f_contra_alias_tup(t, d,\n"
    "        (iftype T <: U8 then 1 else true end, true),\n"
    "        (true, true))\n"
    "    let r2b: ((Bool, Bool, Bool) | ((U8 | String | Bool), Bool)) =\n"
    "      f_contra_union_tup(t, d,\n"
    "        (iftype T <: U8 then 1 else true end, true),\n"
    "        (true, true))\n"
    "    // The `else` branch is checked unnarrowed: neither `U8(2)` nor `1`\n"
    "    // fits `(T | Bool)`, so the compiler rejects `A = T` and infers\n"
    "    // `A = (U8 | String)`.\n"
    "    let r3: (U8 | String | Bool) =\n"
    "      f_contra_pair(t, d,\n"
    "        iftype T <: U8 then (1, true) else (U8(2), 1) end,\n"
    "        true)\n"
    "    // Put `1` in the `U8` slot so only `U8(2)` fails `(T | Bool)`.\n"
    "    let r4: (U8 | String | Bool) =\n"
    "      f_contra_pair_u8(t, d,\n"
    "        iftype T <: U8 then (1, 1) else (U8(2), 1) end,\n"
    "        true)\n"
    "    let r5: (U8 | String | Bool) =\n"
    "      f_contra_pair_u8(t, d,\n"
    "        if cond then\n"
    "          iftype T <: U8 then (U8(2), 1) else (true, 1) end\n"
    "        else\n"
    "          (true, 1)\n"
    "        end,\n"
    "        true)\n"
    "    let r6: (U8 | String | Bool) =\n"
    "      f_contra_pair(t, d,\n"
    "        (iftype T <: U8 then 1 else true end, true),\n"
    "        true)\n"
    "    let r7: (U8 | String | Bool) =\n"
    "      f_contra_pair_u8(t, d,\n"
    "        (iftype T <: U8 then U8(2) else true end, 1),\n"
    "        true)\n"
    "  fun test_nondirect_typed_narrowed_leaving[T: (U8 | String)](\n"
    "    cond: Bool, cond2: Bool, s: T, t: Array[T], d: CBox[(U8 | String)])\n"
    "  =>\n"
    "    let r1: (U8 | String | Bool) =\n"
    "      f_contra_pair_u8(t, d,\n"
    "        if cond then\n"
    "          iftype T <: U8 then (s, 1) else (true, 1) end\n"
    "        else\n"
    "          (true, 1)\n"
    "        end,\n"
    "        true)\n"
    "    let r2: (U8 | String | (U16, U16)) =\n"
    "      f_contra_other(t, d,\n"
    "        if cond then\n"
    "          iftype T <: U8 then\n"
    "            (if cond2 then s else (1, 1) end, 1)\n"
    "          else\n"
    "            ((U16(0), U16(0)), 1)\n"
    "          end\n"
    "        else\n"
    "          ((U16(0), U16(0)), 1)\n"
    "        end,\n"
    "        (U16(0), U16(0)))\n"
    "  fun test_nondirect_concrete_uif_viewpoint[T: String #read](\n"
    "    cond: Bool, t: Array[T], d: CBox[String box])\n"
    "  =>\n"
    "    let r: (Real[U8] box | Bool) =\n"
    "      f_view_uif(t, d,\n"
    "        if cond then\n"
    "          iftype T <: Any val then 1 else true end\n"
    "        else\n"
    "          true\n"
    "        end,\n"
    "        true)\n"
    "  fun test_nondirect_concrete_uif_viewpoint_ok[T: String #read](\n"
    "    cond: Bool, t: T)\n"
    "  =>\n"
    "    let r: (T->Real[U8] box | Bool) =\n"
    "      f_view_uif_ok(t,\n"
    "        if cond then\n"
    "          iftype T <: Any val then 1 else true end\n"
    "        else\n"
    "          true\n"
    "        end,\n"
    "        true)\n"
    "  fun test_nondirect_tuple_top_type[T: (U8 | String tag)](\n"
    "    cond: Bool, t: T)\n"
    "  =>\n"
    "    let r: Array[Any val] =\n"
    "      f_tup_top(t,\n"
    "        if cond then\n"
    "          iftype T <: U8 then (1, true) else \"hi\" end\n"
    "        else\n"
    "          \"hi\"\n"
    "        end,\n"
    "        \"hi\")\n"
    "  fun test_nondirect_tuple_union_no_mix[T: String #read](\n"
    "    cond: Bool, t: Array[T], d: CBox[String box]) ?\n"
    "  =>\n"
    "    let r1: ((Real[U8] box, Bool) | (U8, String)) =\n"
    "      f_view_mix(t, d,\n"
    "        if cond then\n"
    "          iftype T <: Any val then (1, true) else (U8(0), \"hi\") end\n"
    "        else\n"
    "          (U8(0), \"hi\")\n"
    "        end,\n"
    "        (U8(0), \"hi\"))\n"
    "    let r2: ((Real[U8] box, Bool) | (U8, String)) =\n"
    "      f_view_mix(t, d,\n"
    "        (iftype T <: Any val then 1 else error end, true),\n"
    "        (U8(0), \"hi\"))\n"
    "  fun test_direct_and_nondirect[T: (U8 | String | None)](\n"
    "    cond: Bool, s: T, t: Array[T], d: CBox[(U8 | String | None)])\n"
    "  =>\n"
    "    let r1: (U8 | String | None | Bool) =\n"
    "      f_contra(t, d,\n"
    "        iftype T <: (U8 | String) then\n"
    "          if cond then iftype T <: U8 then 1 else true end else true end\n"
    "        else\n"
    "          true\n"
    "        end,\n"
    "        true)\n"
    "    let r2: (U8 | String | None | Bool) =\n"
    "      f_contra_pair_u8(t, d,\n"
    "        iftype T <: (U8 | String) then\n"
    "          if cond then\n"
    "            iftype T <: U8 then (s, 1) else (true, 1) end\n"
    "          else\n"
    "            (true, 1)\n"
    "          end\n"
    "        else\n"
    "          (true, 1)\n"
    "        end,\n"
    "        true)\n"
    "  fun test_direct_keeps_with_inner_nondirect[\n"
    "    T: (Real[T] val & Number), C: (U8 | String)](cond: Bool, t: T)\n"
    "  =>\n"
    "    let r: (T | Bool) =\n"
    "      f_float(t,\n"
    "        iftype T <: Float then\n"
    "          if cond then\n"
    "            iftype C <: String then 1.0 else true end\n"
    "          else\n"
    "            true\n"
    "          end\n"
    "        else\n"
    "          true\n"
    "        end,\n"
    "        true)\n"
    "  fun test_rejected_ambig[A: (U8 | String)](a: A) ? =>\n"
    "    // Narrowing A to U8 makes (A | U16) ambiguous for 1, so the default\n"
    "    // (A | U16) is rejected and X is inferred as U16 from U16(3).\n"
    "    let r: U16 =\n"
    "      f_ambig(a, iftype A <: U8 then 1 else error end, U16(3))\n"
    "  fun test_outer_iftype_bare_literal[A: (U8 | String), B: A](\n"
    "    a: A, b: B)\n"
    "  =>\n"
    "    iftype A <: U8 then\n"
    "      let r: A = f_bare(a, 1, b)\n"
    "    end\n"
    "  fun test_outer_iftype_nonconcrete_float[T: (Real[T] val & Number)](\n"
    "    t: T)\n"
    "  =>\n"
    "    iftype T <: Float then\n"
    "      let r: (T | Bool) = f_float(t, 1.0, true)\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test_kept[U8](U8(0))\n"
    "    P.test_kept[U16](U16(0))\n"
    "    P.test_kept[String](\"s\")\n"
    "    P.test_direct_nonconcrete_float[F32](true, F32(0))\n"
    "    P.test_direct_nonconcrete_float[F64](false, F64(0))\n"
    "    P.test_direct_nonconcrete_float[U8](true, U8(0))\n"
    "    P.test_direct_unwriteable_keeps_default[U8](U8(0))\n"
    "    P.test_direct_unwriteable_keeps_default[None](None)\n"
    "    P.test_direct_unwriteable_keeps_default[String](\"s\")\n"
    "    P.test_uninferred_call_sibling_unify[U8](U8(0))\n"
    "    P.test_uninferred_call_sibling_unify[U16](U16(0))\n"
    "    P.test_uninferred_call_sibling_unify[String](\"s\")\n"
    "    P.test_pruned_union_sibling_unify[U8](U8(0))\n"
    "    P.test_pruned_union_sibling_unify[U16](U16(0))\n"
    "    P.test_typed_tuple_branch[U8, U8](U8(0), U8(1))\n"
    "    P.test_typed_tuple_branch[F32, F32](F32(0), F32(1))\n"
    "    P.test_typed_tuple_branch[String, String](\"a\", \"b\")\n"
    "    P.test_nondirect_outside_rejects_default[U8](\n"
    "      true, Array[U8], CBox[(U8 | String)])\n"
    "    P.test_nondirect_outside_rejects_default[String](\n"
    "      false, Array[String], CBox[(U8 | String)])\n"
    "    P.test_nondirect_typed_narrowed_leaving[U8](\n"
    "      true, true, U8(0), Array[U8], CBox[(U8 | String)])\n"
    "    P.test_nondirect_typed_narrowed_leaving[String](\n"
    "      false, false, \"s\", Array[String], CBox[(U8 | String)])\n"
    "    P.test_nondirect_concrete_uif_viewpoint[String val](\n"
    "      true, Array[String val], CBox[String box])\n"
    "    P.test_nondirect_concrete_uif_viewpoint[String ref](\n"
    "      false, Array[String ref], CBox[String box])\n"
    "    P.test_nondirect_concrete_uif_viewpoint_ok[String val](true, \"s\")\n"
    "    P.test_nondirect_concrete_uif_viewpoint_ok[String box](false, \"s\")\n"
    "    P.test_nondirect_tuple_top_type[U8](true, U8(0))\n"
    "    P.test_nondirect_tuple_top_type[String tag](false, \"s\")\n"
    "    P.test_direct_and_nondirect[U8](\n"
    "      true, U8(0), Array[U8], CBox[(U8 | String | None)])\n"
    "    P.test_direct_and_nondirect[String](\n"
    "      true, \"s\", Array[String], CBox[(U8 | String | None)])\n"
    "    P.test_direct_and_nondirect[None](\n"
    "      false, None, Array[None], CBox[(U8 | String | None)])\n"
    "    P.test_direct_keeps_with_inner_nondirect[F32, String](true, F32(0))\n"
    "    P.test_direct_keeps_with_inner_nondirect[F64, U8](true, F64(0))\n"
    "    P.test_direct_keeps_with_inner_nondirect[U8, String](false, U8(0))\n"
    "    P.test_kept_binop_nondirect[U64](true, U64(0))\n"
    "    P.test_kept_binop_nondirect[String](false, \"s\")\n"
    "    P.test_formal_op_sibling[U64](U64(0))\n"
    "    P.test_formal_op_sibling[U8](U8(0))\n"
    "    P.test_formal_op_sibling_ok[U64](U64(0))\n"
    "    P.test_formal_op_sibling_ok[U128](U128(0))\n"
    "    try\n"
    "      P.test_unify_unwriteable_sibling[U16](true, U16(0))?\n"
    "      P.test_unify_unwriteable_sibling[U8](false, U8(0))?\n"
    "      P.test_unify_unwriteable_sibling[None](true, None)?\n"
    "      P.test_bitop_vs_float_sibling[U64](U64(0))?\n"
    "      P.test_bitop_vs_float_sibling[F64](F64(0))?\n"
    "      P.test_nondirect_tuple_union_no_mix[String val](\n"
    "        true, Array[String val], CBox[String box])?\n"
    "      P.test_nondirect_tuple_union_no_mix[String ref](\n"
    "        false, Array[String ref], CBox[String box])?\n"
    "      P.test_unify_failure_no_branch_mutation[U8](U8(0))?\n"
    "      P.test_unify_failure_no_branch_mutation[U16](U16(0))?\n"
    "      P.test_unify_failure_no_branch_mutation[U32](U32(0))?\n"
    "      P.test_unify_failure_no_branch_mutation[F32](F32(0))?\n"
    "      P.test_enclosing_param_still_defers[U8]()?\n"
    "      P.test_enclosing_param_still_defers[U16]()?\n"
    "      P.test_kept_with_evidence[U8, U8, U8](true, U8(0), U8(1))?\n"
    "      P.test_kept_with_evidence[U8, U8, String](false, U8(0), U8(1))?\n"
    "      P.test_kept_with_evidence[String, String, U8](true, \"a\", \"b\")?\n"
    "      P.test_rejected_ambig[U8](U8(0))?\n"
    "      P.test_rejected_ambig[String](\"s\")?\n"
    "    end\n"
    "    P.test_outer_iftype_bare_literal[U8, U8](U8(0), U8(1))\n"
    "    P.test_outer_iftype_bare_literal[String, String](\"a\", \"b\")\n"
    "    P.test_outer_iftype_nonconcrete_float[F32](F32(0))\n"
    "    P.test_outer_iftype_nonconcrete_float[F64](F64(0))\n"
    "    P.test_outer_iftype_nonconcrete_float[U8](U8(0))";

  DO(test_compile(valid_src, "reach"));

  // An `iftype` inside `if` does not narrow the default for typed elements:
  // `U8(2)` does not fit `(A | Bool)`, so the compiler infers `X = Bool` and
  // cannot infer a type for `1`.
  TearDown();
  SetUp();
  const char* nondirect_iftype =
    "primitive P\n"
    "  fun f_pair[A: (U8 | String), X: Any val = (A | Bool)](\n"
    "    d: A, x: (X, X), y: X): X => y\n"
    "  fun test[A: (U8 | String)](cond: Bool, a: A) =>\n"
    "    f_pair(a,\n"
    "      if cond then\n"
    "        iftype A <: U8 then (1, U8(2)) else (true, true) end\n"
    "      else\n"
    "        (true, true)\n"
    "      end,\n"
    "      true)";
  TEST_ERRORS_1(nondirect_iftype,
    "could not infer literal type, no valid types found");

  // The `else` branch is checked unnarrowed: `"hi"` does not fit `(A | Bool)`,
  // so the compiler infers `X = Bool` and cannot infer a type for `1`.
  TearDown();
  SetUp();
  const char* unnarrowed_else_rejects =
    "primitive P\n"
    "  fun f[A: (U8 | String), X: Any val = (A | Bool)](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun test[A: (U8 | String)](a: A) =>\n"
    "    f(a, iftype A <: U8 then 1 else \"hi\" end, true)";
  TEST_ERRORS_1(unnarrowed_else_rejects,
    "could not infer literal type, no valid types found");

  // Narrowing an `iftype` branch must not mask ephemeral `(T | U8)^` on a
  // typed element, so the compiler rejects `A`'s default and infers `A = U8`.
  TearDown();
  SetUp();
  const char* ephemeral_param_not_masked_non_literal =
    "interface val CovBox[E]\n"
    "  fun get(): E ?\n"
    "class val Box[E] is CovBox[E]\n"
    "  fun get(): E ? => error\n"
    "primitive P\n"
    "  fun f[T: (String val | String iso), A: Any #any = (T | U8),\n"
    "    X: Any #any = A^](t: Array[T], d: CovBox[A], x: (X, U8)): U8\n"
    "  => x._2\n"
    "  fun test[T: (String val | String iso)](t: Array[T], d: Box[U8]) ? =>\n"
    "    let r: U8 =\n"
    "      f(t, d, iftype T <: String val then (U8(2), 1) else error end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      P.test[String val](Array[String val], Box[U8])?\n"
    "      P.test[String iso](Array[String iso], Box[U8])?\n"
    "    end";
  DO(test_compile(ephemeral_param_not_masked_non_literal, "reach"));

  // Narrowing an `iftype` branch must not mask ephemeral `(T | U8)^` on a
  // numeric literal, so the compiler rejects `A`'s default and infers `A = U8`.
  TearDown();
  SetUp();
  const char* ephemeral_param_not_masked_literal =
    "interface val CovBox[E]\n"
    "  fun get(): E ?\n"
    "class val Box[E] is CovBox[E]\n"
    "  fun get(): E ? => error\n"
    "primitive P\n"
    "  fun g[T: (String val | String iso), A: Any #any = (T | U8),\n"
    "    X: Any #any = A^](t: Array[T], d: CovBox[A], x: X): X\n"
    "  => consume x\n"
    "  fun test[T: (String val | String iso)](t: Array[T], d: Box[U8]) ? =>\n"
    "    let r: U8 =\n"
    "      g(t, d, iftype T <: String val then 1 else error end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      P.test[String val](Array[String val], Box[U8])?\n"
    "      P.test[String iso](Array[String iso], Box[U8])?\n"
    "    end";
  DO(test_compile(ephemeral_param_not_masked_literal, "reach"));

  TearDown();
  SetUp();
  const char* op_array_iftype_no_assert =
    "primitive P\n"
    "  fun f[A: (U8 | String), X: Any #any = Array[A]](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun test[A: (U8 | String)](a: A) =>\n"
    "    f(a, -[iftype A <: U8 then 1 else a end], Array[A])";
  TEST_ERRORS_1(op_array_iftype_no_assert,
    "couldn't find 'neg' in 'Array'");

  // The compiler conservatively rejects default `X = (Array[A] | U8)` for an
  // array literal containing an `iftype`, so it infers `X = U8` from `y`.
  TearDown();
  SetUp();
  const char* op_array_iftype_rejects_default =
    "primitive P\n"
    "  fun f[A: (U8 | String), X: Any #any = (Array[A] | U8)](\n"
    "    d: A, x: X, y: X): X => x\n"
    "  fun test[A: (U8 | String)](a: A) =>\n"
    "    f(a, -[iftype A <: U8 then 1 else a end], U8(0))";
  TEST_ERRORS_1(op_array_iftype_rejects_default,
    "could not infer literal type, no valid types found");

  // `U8Only[T]` cannot be written outside the inner `iftype`, so the compiler
  // rejects default `X = Any val` and infers `X = Item` for `z`.
  TearDown();
  SetUp();
  const char* unwriteable_narrowed_leaving =
    "class val Item\n"
    "  fun ok(): U8 => 0\n"
    "class val U8Only[E: (U8 | None)]\n"
    "primitive P\n"
    "  fun f[T: (U8 | None | String), X: Any val = Any val](\n"
    "    t: T, z: {(X): U8} val, x: (X, U8), y: X): U8 => z(y)\n"
    "  fun test[T: (U8 | None | String)](cond: Bool, t: T) =>\n"
    "    f(t,\n"
    "      {(v) => v.ok()},\n"
    "      if cond then\n"
    "        iftype T <: (U8 | None) then\n"
    "          (U8Only[T], 1)\n"
    "        else\n"
    "          (Item, 1)\n"
    "        end\n"
    "      else\n"
    "        (Item, 1)\n"
    "      end,\n"
    "      Item)";
  TEST_ERRORS_1(unwriteable_narrowed_leaving,
    "this value is used outside the iftype");

  // Same check when the tuple target comes from a reified type-parameter
  // default rather than a syntactic tuple parameter type.
  TearDown();
  SetUp();
  const char* unwriteable_narrowed_leaving_reified_tuple =
    "primitive Item\n"
    "  fun ok(): U8 => 0\n"
    "class val U8Only[E: (U8 | None)]\n"
    "primitive P\n"
    "  fun f[T: (U8 | None | String), X: Any val = (Any val, U8)](\n"
    "    t: T, z: {(X): U8} val, x: X, y: X): U8 => z(y)\n"
    "  fun test[T: (U8 | None | String)](cond: Bool, t: T) =>\n"
    "    f(t,\n"
    "      {(v) => v._1.ok()},\n"
    "      if cond then\n"
    "        iftype T <: (U8 | None) then\n"
    "          (U8Only[T], 1)\n"
    "        else\n"
    "          (Item, 1)\n"
    "        end\n"
    "      else\n"
    "        (Item, 1)\n"
    "      end,\n"
    "      (Item, U8(0)))";
  TEST_ERRORS_1(unwriteable_narrowed_leaving_reified_tuple,
    "this value is used outside the iftype");

  // Only the RHS of `+` enters an `iftype`: `1` leaves `iftype T <: U64` as
  // `U64`, which does not fit `(T | Bool)`, so the compiler rejects default
  // `X = (T | Bool)`, infers `X = Bool` for `z`, and fails only on `1 + ...`.
  TearDown();
  SetUp();
  const char* binop_rhs_iftype_rejects_default =
    "interface val HasAdd[A: Real[A] val]\n"
    "  fun add(a: A): A\n"
    "primitive P\n"
    "  fun f[T: (Real[T] val & Number & HasAdd[T]),\n"
    "    X: Any val = (T | Bool)](\n"
    "    d: T, z: {(X): U8} val, x: X, y: X): U8 => z(y)\n"
    "  fun test[T: (Real[T] val & Number & HasAdd[T])](t: T) ? =>\n"
    "    f(t,\n"
    "      {(v) => if v then 1 else 0 end},\n"
    "      1 + (iftype T <: U64 then 1 else error end),\n"
    "      true)";
  TEST_ERRORS_1(binop_rhs_iftype_rejects_default,
    "could not infer literal type, no valid types found");

  // Sibling unification must not mutate `1` to `U8` before `recover ref` fails;
  // coercion against the call's default `X = A` types `1` as `A val`.
  TearDown();
  SetUp();
  const char* unify_recover_ref_no_wrong_sibling_type =
    "primitive P\n"
    "  fun g[A: (U8 | U16), X: Any val = A](d: A, x: X): X => x\n"
    "  fun test[A: (U8 | U16)](a: A) ? =>\n"
    "    g(a,\n"
    "      iftype A <: U16 then\n"
    "        recover ref 1 end\n"
    "      elseif A <: U8 then\n"
    "        U8(0)\n"
    "      else\n"
    "        error\n"
    "      end)";
  DO(test_expected_error_with_frame(unify_recover_ref_no_wrong_sibling_type,
    "expr", "can't recover to this capability", "expression type is A val"));

  // Sibling-unification checks on operator literals must use the receiver's
  // coerced type rather than a scalar UIF from a mixed sibling union: for
  // `-(1, 2)` and `-[1]`, unification stays deferred instead of typing branch
  // 1's `1` as `U8`.
  TearDown();
  SetUp();
  const char* unify_op_tuple_receiver_no_branch_mutation =
    "primitive P\n"
    "  fun g[A: (U8 | U16 | String | Bool), X: Any val = (A | (U8, U8))](\n"
    "    d: A, x: X): X => x\n"
    "  fun test[A: (U8 | U16 | String | Bool)](a: A) ? =>\n"
    "    let r: (A | (U8, U8)) =\n"
    "      g(a,\n"
    "        iftype A <: U16 then\n"
    "          1\n"
    "        elseif A <: String then\n"
    "          -(1, 2)\n"
    "        elseif A <: U8 then\n"
    "          U8(0)\n"
    "        elseif A <: Bool then\n"
    "          (U8(0), U8(0))\n"
    "        else\n"
    "          error\n"
    "        end)";
  TEST_ERRORS_1(unify_op_tuple_receiver_no_branch_mutation,
    "lookup on a tuple must take the form _X, where X is an integer");

  TearDown();
  SetUp();
  const char* unify_op_array_receiver_no_branch_mutation =
    "primitive P\n"
    "  fun g[A: (U8 | U16 | Array[U8]), X: Any #any = A](d: A, x: X): X => x\n"
    "  fun test[A: (U8 | U16 | Array[U8])](a: A) ? =>\n"
    "    let r: A =\n"
    "      g(a,\n"
    "        iftype A <: U16 then\n"
    "          1\n"
    "        elseif A <: Array[U8] then\n"
    "          -[1]\n"
    "        elseif A <: U8 then\n"
    "          U8(0)\n"
    "        elseif A <: Array[U8] then\n"
    "          Array[U8]\n"
    "        else\n"
    "          error\n"
    "        end)";
  TEST_ERRORS_1(unify_op_array_receiver_no_branch_mutation,
    "couldn't find 'neg' in 'Array'");
}


// The argument's type can be a `val` or a `box` too, and the constraint doesn't
// allow all of its capabilities. The type argument can't be that type then,
// and a tag doesn't fit the other parameter or the result.
TEST_F(TypeArgInferenceTest, ViewpointThatDoesntFitTheConstraint)
{
  const std::string prelude =
    "class C\n"
    "class Cell[T: C #any]\n"
    "  var x: T\n"
    "  new create(x': T) => x = consume x'\n"
    "class Pick[U: C tag]\n"
    "  new create(u: U) => None\n"
    "  fun pick(u: U): U => u\n"
    "primitive G\n"
    "  fun as_tag[B: C tag](x: B, f: {(B)} val) => None\n"
    "  fun as_share[B: C #share](x: B, f: {(B)} val) => None\n"
    "class P\n"
    "  ";

  const struct
  {
    const char* method;
    const char* error;
  } programs[] = {
    {"fun f[A: C #any](x: box->A!, g: {(box->A!)} val) => G.as_share(x, g)",
      "argument not assignable to parameter"},
    {"fun f[A: C #any](x: box->A, g: {(box->A)} val) => G.as_tag(x, g)",
      "argument not assignable to parameter"},
    {"fun f[A: C #read](x: iso->A, g: {(iso->A)} val) => G.as_share(x, g)",
      "argument not assignable to parameter"},
    {"fun f[A: C #read](x: iso->A, g: {(iso->A)} val) => G.as_tag(x, g)",
      "argument not assignable to parameter"},
    {"fun f[T: C #any](b: Cell[T] box, t: C tag): box->T =>\n"
      "    Pick(b.x).pick(t)",
      "function body isn't the result type"},
  };

  for(const auto& p : programs)
  {
    SCOPED_TRACE(p.method);
    TearDown();
    SetUp();
    const char* errs[] = {p.error, NULL};
    DO(test_expected_errors((prelude + p.method).c_str(), "expr", errs));
  }

  // With a tag, the same call is valid.
  TearDown();
  SetUp();
  TEST_COMPILE((prelude + "fun f[T: C #any](b: Cell[T] box, t: C tag): C tag =>"
    " Pick(b.x).pick(t)").c_str());
}


// A call `f(a, args)` whose result is assigned to a `result`, so it only
// compiles if the type argument for X is a subtype of that. `a` is the
// constraint of A, `x` is the constraint and the default of X, and `params` are
// the parameters after the one for `a`. `error` is NULL if it compiles. Some
// rows expect an error because the default can't stay. If it stayed by mistake,
// there would be another error than the one in the row. Others expect an error
// because the default stays, and `result` needs a different type.
struct default_row_t
{
  const char* a;
  const char* x;
  const char* params;
  const char* args;
  const char* result;
  const char* error;
};

static std::string default_row_src(const default_row_t& row)
{
  return std::string("class C\n"
    "  new create() => None\n"
    "class D\n"
    "  new create(c: C) => None\n"
    "class W\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f[A: ") + row.a + ", X: " + row.x + "](d: A, " + row.params +
    "): X^ => consume x\n"
    "  fun test[A: " + row.a + "](a: A, cv: C val, cr: C, c: Bool) ? =>\n"
    "    let r: " + row.result + " = f(a, " + row.args + ")\n"
    "    error\n";
}

static const char* const not_in_constraint =
  "type argument is outside its constraint";
static const char* const wrong_result =
  "right side must be a subtype of left side";

TEST_F(TypeArgInferenceTest, DefaultKept_EachIftypeBranchFitsIt)
{
  const char* us = "(U8 | String)";
  const char* xa = "Any val = A";

  const default_row_t rows[] =
  {
    {us, xa, "x: X", "iftype A <: U8 then U8(1) else a end", "A", NULL},
    {us, xa, "x: X", "(iftype A <: U8 then U8(1) else a end)", "A", NULL},
    {us, xa, "x: X",
      "iftype A <: U8 then U8(1) elseif A <: String then \"s\" else a end",
      "A", NULL},
    {us, xa, "x: X",
      "iftype A <: U8 then iftype A <: U8 then U8(1) else a end else a end",
      "A", NULL},

    // The iftype's condition also holds in another control structure in its
    // then branch.
    {us, xa, "x: X", "iftype A <: U8 then if c then U8(1) else a end "
      "else a end", "A", NULL},
    {us, xa, "x: X", "iftype A <: U8 then match c | true => U8(1) else a end "
      "else a end", "A", NULL},
    {us, xa, "x: X", "iftype A <: U8 then "
      "while c do if c then break U8(1) end; a else a end else a end", "A",
      NULL},

    // One branch needs the condition of the inner iftype, or the inner else
    // branch needs the condition of the outer one.
    {"(U8 | U16 | String)", xa, "x: X",
      "iftype A <: (U8 | U16) then iftype A <: U8 then U8(1) else a end "
      "else a end", "A", NULL},
    {"(U8 | U16 | String)", xa, "x: X",
      "iftype A <: U8 then iftype A <: U16 then U16(0) else U8(1) end "
      "else a end", "A", NULL},

    {us, xa, "x: X", "iftype A <: U8 then U8(1) else error end", "A", NULL},
    {us, xa, "y: X, x: X", "a, iftype A <: U8 then U8(1) else a end", "A",
      NULL},
    {us, xa, "y: U8, x: X", "1 where x = iftype A <: U8 then U8(1) else a end",
      "A", NULL},

    // The else branch has no narrowing.
    {us, xa, "x: X", "iftype A <: U8 then a else U8(1) end", "A", wrong_result},
    {us, xa, "x: X", "iftype A <: U8 then a else U8(1) end", "(A | U8)",
      NULL},

    // The condition of an iftype inside another control structure doesn't
    // narrow the parameter's type, so the U8(1) has to fit A itself.
    {us, xa, "x: X",
      "if c then iftype A <: U8 then U8(1) else a end else a end", "A",
      wrong_result},
    {us, xa, "x: X",
      "if c then iftype A <: U8 then U8(1) else a end else a end", "(A | U8)",
      NULL},

    // An iso^ fits a val default, but its alias doesn't, so the inferred type
    // is used.
    {us, "Any #any = C val", "x: X",
      "iftype A <: U8 then recover iso C end else recover iso C end end",
      "C iso", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = default_row_src(row);
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorCallIsRecovered)
{
  const char* us = "(U8 | String)";
  const char* uc = "(U8 | C val)";

  const default_row_t rows[] =
  {
    // A C ref isn't a valid type argument.
    {us, "Any val = C val", "x: X", "C", "C val", NULL},
    {us, "C #send = C val", "x: X", "C", "C val", NULL},
    {us, "Any #share = C val", "x: X", "C", "C val", NULL},
    {us, "Any val = C val", "x: X", "(C)", "C val", NULL},
    {us, "Any val = C val", "y: X, x: X", "C, C", "C val", NULL},
    {uc, "Any val = C val", "x: X", "iftype A <: C val then C else cv end",
      "C val", NULL},

    // An array literal or a lambda has no type yet, but no other type argument
    // is valid.
    {us, "Any val = C val", "x: X, y: Array[X]", "C, [cv]", "C val", NULL},
    {us, "Any val = C val", "x: X, y: {(X): X}", "C, {(x) => x}", "C val",
      NULL},
    {us, "Any val = C val", "x: X, y: (X, Array[U8])", "C, (cv, [1])",
      "C val", NULL},

    // The call also recovers a C in a branch of any other control structure.
    {us, "Any val = C val", "x: X", "if c then C else C end", "C val", NULL},
    {us, "Any val = C val", "x: X", "if c then C else cv end", "C val", NULL},
    {us, "Any val = C val", "x: X", "if c then C else error end", "C val",
      NULL},
    {us, "Any val = C val", "x: X",
      "if c then match c | true => C | false => cv end else C end", "C val",
      NULL},
    {us, "Any val = C val", "x: X",
      "while c do if c then break C end; cv else C end", "C val", NULL},
    {us, "Any val = C val", "x: X", "try C else cv end", "C val", NULL},
    {us, "Any val = C val", "x: X",
      "repeat if c then break C end; cv until c end", "C val", NULL},
    {us, "Any val = C val", "x: X", "ifdef linux then C else C end", "C val",
      NULL},
    {us, "Any val = C val", "x: X", "with w = W do C end", "C val", NULL},
    {us, "Any val = C val", "x: X", "(let n: U8 = 1; if c then C else cv end)",
      "C val", NULL},
    {us, "Any val = Any val", "x: X", "if c then C else \"s\" end", "Any val",
      NULL},
    {us, "Any val = C val", "x: X", "if c then C else cr end", "C val",
      not_in_constraint},
    {us, "Any val = C val", "x: X", "if c then C else None end", "C val",
      not_in_constraint},

    // With a literal in another branch.
    {"(U8 | U16 | C val)", "Any val = Any val", "x: X",
      "iftype A <: U8 then 1 elseif A <: U16 then U8(0) else C end", "Any val",
      NULL},

    // A C ref is a valid type argument here, so X is C ref, not the default.
    {us, "Any #any = C val", "x: X", "if c then C else C end", "C ref", NULL},
    {us, "Any #any = C val", "x: X", "C", "C ref", NULL},
    {us, "C #read = C val", "x: X", "C", "C ref", NULL},
    {"(U8 | U16 | C val)", "Any #any = Any val", "x: X",
      "iftype A <: U8 then 1 elseif A <: U16 then U8(0) else C end",
      "(U8 | C ref)", NULL},

    // The call doesn't recover these.
    {us, "Any val = C val", "x: X", "cr", "C val", not_in_constraint},
    {us, "Any val = D val", "x: X", "D(cr)", "D val", not_in_constraint},
    {us, "Any val = (C val, C val)", "x: X", "(C, C)", "(C val, C val)",
      not_in_constraint},
    {us, "Any val = (C val | U8)", "x: X", "C", "(C val | U8)",
      not_in_constraint}
  };

  for(const auto& row : rows)
  {
    std::string src = default_row_src(row);
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// Inside the if, the iftype's condition doesn't narrow the type that G[A] has
// to fit, and its type counts as it is outside of the iftype. There it isn't a
// Src[C val], so the call can't use the default for X.
TEST_F(TypeArgInferenceTest, DefaultDropped_IftypeInOtherControlStructure)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "interface val Src[X: Any #share]\n"
    "  fun n(): X\n"
    "class val G[T: Any #share]\n"
    "  new val create() => None\n"
    "  fun n(): T => n()\n"
    "class val D\n"
    "  new val create() => None\n"
    "  fun n(): C val => n()\n"
    "primitive P\n"
    "  fun f[X: Any #share = C val](x: X, y: Src[X]): Array[X] => Array[X]\n"
    "  fun t[A: (C val | C tag)](c: Bool) =>\n"
    "    let r: Array[C tag] =\n"
    "      f(C, if c then iftype A <: C val then G[A] else D end else D end)\n";
  DO(check_default_row(src, NULL));
}

// The condition of an iftype inside another kind of control structure doesn't
// narrow the parameter's type, so a G[U8] there doesn't fit the default. If the
// default doesn't stay, X is outside its constraint.
TEST_F(TypeArgInferenceTest, DefaultKept_IftypeInOtherControlStructure)
{
  struct { const char* value; const char* error; } const rows[] =
  {
    {"if c then iftype A <: U8 then G[A] else G[A] end else G[A] end", NULL},
    {"match c | true => iftype A <: U8 then G[A] else G[A] end "
      "else G[A] end", NULL},
    {"while c do iftype A <: U8 then G[A] else G[A] end else G[A] end", NULL},
    {"iftype A <: (U8 | U16) then if c then iftype A <: U8 then G[A] "
      "else G[A] end else G[A] end else G[A] end", NULL},

    {"if c then iftype A <: U8 then G[U8] else G[A] end else G[A] end",
      not_in_constraint},
    {"iftype A <: (U8 | U16) then if c then iftype A <: U8 then G[U8] "
      "else G[A] end else G[A] end else G[A] end", not_in_constraint},

    // The outer condition is enough here.
    {"iftype A <: U8 then if c then iftype A <: U8 then G[U8] else G[A] end "
      "else G[A] end else G[A] end", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class G[T: Any val]\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[A: (U8 | U16 | String), X: Any val = G[A] val](a: A, x: X,\n"
      "    y: X): X\n"
      "  =>\n"
      "    x\n"
      "  fun t[A: (U8 | U16 | String)](a: A, c: Bool) ? =>\n"
      "    let r: G[A] val = f(a, ") + row.value +
      ", iftype A <: U8 then G[U8] else G[A] end)\n"
      "    error\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// A G[A] is a HasN only where A is known to be a U8. Inside the if, or as the
// value of a break that leaves the iftype, that G[A] has to fit the parameter
// outside the iftype.
TEST_F(TypeArgInferenceTest, DefaultKept_FitsOnlyWithTheIftypeCondition)
{
  struct { const char* value; const char* error; } const rows[] =
  {
    {"iftype A <: U8 then G[A] else D end", NULL},
    {"if c then iftype A <: U8 then G[A] else D end else D end",
      not_in_constraint},
    {"while c do iftype A <: U8 then break G[A] end; D else D end",
      not_in_constraint},
    {"while c do iftype A <: U8 then if c then break G[A] end end; D "
      "else D end", not_in_constraint}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("interface val HasN\n"
      "  fun n(): U8\n"
      "class G[T: Any val]\n"
      "  new create() => None\n"
      "  fun n(): T => n()\n"
      "class D\n"
      "  new create() => None\n"
      "  fun n(): U8 => 1\n"
      "primitive P\n"
      "  fun f[X: Any val = HasN](x: X) => None\n"
      "  fun t[A: (U8 | String)](c: Bool) =>\n"
      "    f(") + row.value + ")\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// The [ct] needs X to be C tag, but it has no type yet when the type arguments
// are picked. The default doesn't stay if the other argument fits with C tag. A
// G[A] fits only with the condition, so it doesn't fit outside of the iftype.
TEST_F(TypeArgInferenceTest, DefaultDropped_BreakFitsOutsideTheIftype)
{
  const char* element_error =
    "array element not a subtype of specified array type";

  struct { const char* value; const char* error; } const rows[] =
  {
    {"while c do iftype A <: Fn[C tag] then break G[Fn[C tag]] end; D "
      "else D end", NULL},
    {"while c do iftype A <: Fn[C tag] then break G[A] end; D else D end",
      element_error},
    {"if c then iftype A <: Fn[C tag] then G[A] else D end else D end",
      element_error}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "interface val Fn[X: Any #share]\n"
      "  fun apply(x: X): None\n"
      "interface val Src[X: Any #share]\n"
      "  fun n(): Fn[X]\n"
      "class val G[T: Any val]\n"
      "  new val create() => None\n"
      "  fun n(): T => n()\n"
      "class val D\n"
      "  new val create() => None\n"
      "  fun n(): Fn[C tag] => n()\n"
      "primitive P\n"
      "  fun f[X: Any #share = C val](x: X, y: Src[X], z: Array[X]) => None\n"
      "  fun t[A: (Fn[C tag] | Fn[C val])](c: Bool, ct: C tag) =>\n"
      "    f(C, ") + row.value + ", [ct])\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// The 1 has no type yet when we check the default, because it can't take the
// type of the other branch. The call still recovers the C in that branch. With
// #share, C tag is a valid type argument without the default, but the 1 doesn't
// fit that.
TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorCallNextToUntypedLiteral)
{
  struct { const char* constraint; const char* value; const char* error; }
  const rows[] =
  {
    {"Any val", "C", NULL},
    {"Any #share", "C", NULL},
    {"Any val", "cr", "type argument is outside its constraint"},
    {"Any #share", "cr",
      "could not infer literal type, no valid types found"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("interface val AddsU8\n"
      "  fun add(y: U8): U8\n"
      "class C is AddsU8\n"
      "  new create() => None\n"
      "  fun add(y: U8): U8 => y\n"
      "primitive P\n"
      "  fun g[A: (U8 | U16 | C val), X: ") + row.constraint +
      " = AddsU8](d: A,\n"
      "    y: X, x: X): X^\n"
      "  =>\n"
      "    consume x\n"
      "  fun f[A: (U8 | U16 | C val)](a: A, cr: C ref) ? =>\n"
      "    let r: AddsU8 = g(a, C, iftype A <: U8 then 1 else " + row.value +
      " end)\n"
      "    error\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorCallAndLiteralInBranches)
{
  // C has to become a C val to fit the default, and a C ref isn't valid for X.
  // Without the default, that's an error.
  const struct { const char* param; const char* arg; } rows[] =
  {
    {"X", "if k then 1 else C end"},
    {"Same[X]", "if k then 1 else C end"},
    {"X", "if k then 1 elseif k then C else (if k then C else 2 end) end"},
    {"X", "(None; if k then (None; 1) else (None; C) end)"},
    {"X", "match n | let u: U8 => 1 else C end"},
    {"X", "match n | let u: U8 => C | None => 1 end"},
    {"X", "match n | let u: U8 if k => 1 | let v: U8 => C else C end"},
    {"X", "match n | let u: U8 => (if k then C else 1 end) | None => C end"},
    {"X", "if k then (match n | let u: U8 => 1 | None => C end) else C end"},
    {"X", "while k do if k then break C else 1 end else C end"},
    {"X", "try if k then error end; C else 1 end"},
    {"X", "if k then C elseif k then return C else 1 end"},
    {"X", "iftype A <: U8 then 1 else (if k then C else C end) end"},
    {"X", "iftype A <: U8 then (if k then C else 1 end) else C end"},
    {"X", "if k then (iftype A <: U8 then 1 else C end) else C end"}
  };

  const char* prelude =
    "interface val AddsU8\n"
    "  fun add(y: U8): U8\n"
    "class C is AddsU8\n"
    "  new create() => None\n"
    "  fun add(y: U8): U8 => y\n"
    "type Same[X: Any val] is X\n"
    "primitive P\n"
    "  fun f[A: (U8 | String)](k: Bool, n: (U8 | None)): AddsU8 =>\n"
    "    ";

  for(const auto& row : rows)
  {
    std::string method = std::string(
      "  fun two[X: Any val = AddsU8](y: X, x: ") + row.param + "): X => x\n";
    std::string inferred = std::string(prelude) + "two(C, " + row.arg + ")\n" +
      method;
    std::string written = std::string(prelude) + "two[AddsU8](C, " + row.arg +
      ")\n" + method;
    SCOPED_TRACE(inferred);
    TearDown();
    SetUp();
    TEST_EQUIV(inferred.c_str(), written.c_str());
  }
}

TEST_F(TypeArgInferenceTest, DefaultKept_NarrowedBranchNextToLiteralFitsIt)
{
  // A is a U8 in the `then` branch, also for the branches of the `if` in there.
  const char* prelude =
    "interface val Adds[T: Any val]\n"
    "  fun add(y: T): T\n"
    "class G[T: Any val]\n"
    "  new create() => None\n"
    "  fun add(y: T): T => y\n"
    "primitive P\n"
    "  fun f[A: (U8 | U16 | String), X: Any val = Adds[A]](a: A, y: X, x: X)\n"
    "    : X\n"
    "  =>\n"
    "    x\n"
    "  fun g[A: (U8 | U16 | String)](a: A, k: Bool): Adds[A] =>\n"
    "    f";
  const char* args =
    "(a, G[A],\n"
    "      iftype A <: U8 then (if k then G[U8] else 1 end) else G[A] end)\n";
  std::string inferred = std::string(prelude) + args;
  std::string written = std::string(prelude) + "[A, Adds[A]]" + args;
  TEST_EQUIV(inferred.c_str(), written.c_str());
}

TEST_F(TypeArgInferenceTest, DefaultKept_BranchesFitItThroughLaterTypeParam)
{
  // The default of Y is X. The C fits the default of X once it's recovered, so
  // X keeps its default, although b's own type is a valid X too.
  const char* const args[] =
  {
    "if k then U8(1) else C end",
    "if k then 1 else C end",
    "match n | let u: U8 => 1 else C end",
    "match n | let u: U8 => 1 | None => C end",
    "iftype A <: U8 then 1 else C end"
  };

  const char* prelude =
    "interface val AddsU8\n"
    "  fun add(y: U8): U8\n"
    "interface val AddsAndMuls\n"
    "  fun add(y: U8): U8\n"
    "  fun mul(y: U8): U8\n"
    "class C is AddsAndMuls\n"
    "  new create() => None\n"
    "  fun add(y: U8): U8 => y\n"
    "  fun mul(y: U8): U8 => y\n"
    "primitive P\n"
    "  fun f[X: Any val = AddsU8, Y: Any val = X](x: X, y: Y): Array[X] =>\n"
    "    Array[X]\n"
    "  fun g[A: (U8 | String)](b: AddsAndMuls, k: Bool, n: (U8 | None)) =>\n"
    "    let xs = f";

  for(const char* arg : args)
  {
    std::string inferred = std::string(prelude) + "(b, " + arg + ")\n    xs\n";
    std::string written = std::string(prelude) + "[AddsU8, AddsU8](b, " + arg +
      ")\n    xs\n";
    SCOPED_TRACE(inferred);
    TearDown();
    SetUp();
    TEST_EQUIV(inferred.c_str(), written.c_str());
  }
}

TEST_F(TypeArgInferenceTest, DefaultDropped_BranchNextToLiteralMisfits)
{
  // One branch doesn't fit the default, whatever the others do. The call
  // recovers no constructor call in a tuple.
  const struct { const char* param; const char* arg; } rows[] =
  {
    {"X", "if k then 1 elseif k then C else (if k then s else 2 end) end"},
    {"X", "if k then 1.5 else C end"},
    {"X", "match k | true => C | false => (if k then s else 2 end) end"},
    {"(X, U8)", "(if k then C else 1 end, 1)"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "interface val AddsU8\n"
      "  fun add(y: U8): U8\n"
      "class C is AddsU8\n"
      "  new create() => None\n"
      "  fun add(y: U8): U8 => y\n"
      "primitive P\n"
      "  fun two[X: Any val = AddsU8](y: X, x: ") + row.param +
      ") => None\n"
      "  fun f(k: Bool, s: String) =>\n"
      "    two(C, " + row.arg + ")\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, "type argument is outside its constraint"));
  }
}

// Because of the literal, the default for X doesn't stay, although the call
// recovers the C next to it. X can be Sub, and that accepts both arguments. In
// the second row, it isn't known yet whether Sub is valid for X, because its
// constraint names Y.
TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralNextToConstructorCall)
{
  const char* const typeparams[] =
  {
    "X: Any val = Sup",
    "X: (Y | Sup) = Sup, Y: Any val = Sub"
  };

  for(const char* params : typeparams)
  {
    std::string src = std::string("interface val Sub\n"
      "  fun add(y: U8): U8\n"
      "  fun mul(y: U8): U8\n"
      "interface val Sup\n"
      "  fun add(y: U8): U8\n"
      "class C is Sub\n"
      "  new create() => None\n"
      "  fun add(y: U8): U8 => y\n"
      "  fun mul(y: U8): U8 => y\n"
      "primitive P\n"
      "  fun f[") + params + "](x: X, y: X): Array[X] =>\n"
      "    Array[X]\n"
      "  fun t[A: (U8 | U16 | C val)](i: Sub): Array[Sub] =>\n"
      "    f(i, iftype A <: U8 then 1 else C end)\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

TEST_F(TypeArgInferenceTest, DefaultKept_LiteralTakesTypeOfOtherBranch)
{
  const char* us = "(U8 | String)";
  const char* uus = "(U8 | U16 | String)";
  const char* pair = "Any val = (A, Any val)";

  const default_row_t rows[] =
  {
    // Each branch fits the default, also the ones of the inner iftype. The 300
    // fits the type of the inner iftype's other branch.
    {us, pair, "x: X", "iftype A <: U8 then iftype A <: U8 then (1, 2) else "
      "(a, U16(0)) end else (a, U8(0)) end", "(A, Any val)", NULL},
    {us, pair, "x: X", "iftype A <: U8 then iftype A <: U8 then (1, 300) else "
      "(a, U16(0)) end else (a, U8(0)) end", "(A, Any val)", NULL},
    {us, pair, "x: X", "iftype A <: U8 then iftype A <: U8 then (1, 2) else "
      "(a, \"q\") end else (a, U8(0)) end", "(A, Any val)", NULL},

    // The 2 takes its type from the same place in another branch's tuple.
    // Without the default, X would be (A, String) here, and the literals don't
    // fit that. So these rows compile only if the default stays.
    {us, pair, "y: X, x: X",
      "(a, \"hi\"), iftype A <: U8 then (1, 2) else (a, U8(0)) end",
      "(A, Any val)", NULL},
    {us, pair, "y: X, x: X",
      "(a, \"hi\"), iftype A <: U8 then (1, 2 + 3) else (a, U8(0)) end",
      "(A, Any val)", NULL},
    {us, pair, "y: X, x: X",
      "(a, \"hi\"), iftype A <: U8 then (1, recover val 2 + 3 end) "
      "else (a, U8(0)) end", "(A, Any val)", NULL},
    {us, pair, "y: X, x: X",
      "(a, \"hi\"), iftype A <: U8 then (1, if c then 2 else 3 end) "
      "else (a, U8(0)) end", "(A, Any val)", NULL},
    {us, pair, "y: X, x: X",
      "(a, \"hi\"), iftype A <: U8 then (1, iftype A <: U8 then 2 else \"q\" "
      "end) else (a, U8(0)) end", "(A, Any val)", NULL},

    // The type from the other branch has to fit in its own branch.
    {uus, "Any val = (A | U16)", "x: X",
      "iftype A <: U8 then 1 elseif A <: U8 then U8(0) else error end",
      "(A | U16)", NULL},

    // The whole tuple has to fit, not only each element.
    {uus, "Any val = (U8 | U16 | (A, U8))", "x: X",
      "iftype A <: U8 then (U8(0), U8(0)) else (1, 2) end",
      "(U8 | U16 | (A, U8))", wrong_result},

    // The parameter type can be a tuple with X in it. The type comes from the
    // same place in the tuple of the other branch.
    {us, "Any val = Any val", "y: (A, X), x: X",
      "iftype A <: U8 then (1, 2) else (a, U8(0)) end, a", "Any val", NULL},
    {us, "Any val = Any val", "y: (A, X), x: X",
      "iftype A <: U8 then (1, iftype A <: U8 then 2 else \"q\" end) "
      "else (a, U8(0)) end, a", "Any val", NULL},
    {us, "Any val = Any val", "y: (String, (A, X)), x: X",
      "iftype A <: U8 then (\"\", (1, 2)) else (\"\", (a, U8(0))) end, a",
      "Any val", NULL},

    // With the default, the literal gets U8. The 256 isn't in the range of
    // that, so the default doesn't stay there. The 255 is, and the default
    // stays with or without the type of the other branch.
    {"(U8 | U16)", "Any val = Any val", "x: X",
      "iftype A <: U16 then 255 elseif A <: U8 then U8(0) else error end",
      "Any val", NULL},
    {"(U8 | U16)", "Any val = Any val", "x: X",
      "iftype A <: U16 then 255 elseif A <: U8 then U8(0) else error end",
      "U8", wrong_result},
    {"(U8 | U16)", "Any val = Any val", "y: X, x: X",
      "a, iftype A <: U16 then 256 elseif A <: U8 then U8(0) else error end",
      "A", NULL},

    // With the default, the literals get F64, which has no op_and.
    {"(U64 | F64)", "Any val = Any val", "y: X, x: X",
      "a, iftype A <: U64 then 1 and 2 elseif A <: F64 then F64(0) "
      "else error end", "A", NULL},
    {"(U64 | F64)", "Any val = (A, Any val)", "y: X, x: X",
      "(a, a), iftype A <: U64 then (1, 1 and 2) elseif A <: F64 then "
      "(a, F64(0)) else error end", "(A, A)", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = default_row_src(row);
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// Each kind of call that infers type arguments can recover a constructor call
// for the default. The exceptions are in DefaultDropped_ReceiverHasMembers and
// DefaultDropped_PartialApplicationIsStricter.
TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorCallInEachKindOfCall)
{
  const char* const bodies[] =
  {
    "let r: Holder[C val] = Holder(C)",
    "let r: Holder[C val] = Holder.create(C)",
    "let r: Act[C val] = Act(C)",
    "let r: C val = f(C)",
    "let r: C val = f.apply(C)",
    "let r: C val = f(where x = C)",
    "let r: F = f.>apply(C)",
    "act.b(C)",
    "let r: Pair[C val] = Pair.make(C, C)",

    // `y` could be a value of the constructor's own type parameter, but the
    // call doesn't give it one.
    "let r: Opt[C val] = Opt.make(C)"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class Holder[X: Any val = C val]\n"
      "  new create(x: X) => None\n"
      "actor Act[X: Any val = C val]\n"
      "  new create(x: X) => None\n"
      "  be b[Y: Any val = C val](y: Y) => None\n"
      "primitive F\n"
      "  fun apply[X: Any val = C val](x: X): X => x\n"
      "class Pair[X: Any val = C val]\n"
      "  new make[Y: Any val = C val](x: X, y: Y) => None\n"
      "class Opt[X: Any val = C val]\n"
      "  new make[Y: Any val = String](x: X, y: (X | Y | None) = None) =>\n"
      "    None\n"
      "primitive P\n"
      "  fun test(f: F, act: Act[C val]) =>\n"
      "    ") + body + "\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// Every argument fits the default for X without a recovery, and a later default
// names it. The argument for `z` or `y` is valid in the call, but the check of
// the later default rejects it. That's no reason to use the type of the
// arguments for X.
// These calls compile without the loose rule for defaults too.
TEST_F(TypeArgInferenceTest, DefaultKept_LaterDefaultNamesTypeParam)
{
  const char* types =
    "class C\n"
    "  new create() => None\n"
    "class K[X: Any val = Any val, Z: Any val = X]\n"
    "  new create[W: Any val](x: X, z: box->Z, q: (Z | W | None), w: W)\n"
    "  =>\n"
    "    None\n"
    "class D[T: Any val]\n"
    "  new create() => None\n"
    "class E\n"
    "  fun m[A: Any val, X: Any val = (A | None), Y: Any val = D[X] val]\n"
    "    (a: A, x: X, y: box->Y) => None\n"
    "primitive P\n"
    "  fun f[B: (U8 | String)](e: E, b: B, cv: C val) =>\n"
    "    ";

  const char* bodies[] =
  {
    "K(U8(1), C, None, U8(2))",
    "let k: K[Any val, Any val] = K(cv, C, None, U8(2))",
    "iftype B <: U8 then e~m(b, None, D[(B | None)]) end"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string(types) + body + "\n    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// Every argument fits the default for X as it is. The default for Y stays only
// because the call recovers `C`, and Z depends on both. So Y is the one that
// gets the inferred type if `z` doesn't fit.
TEST_F(TypeArgInferenceTest, DefaultKept_OnlyRecoveredDefaultIsRejected)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "class D[T: Any #share]\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun k[X: Any val = Any val, Y: Any #share = C val,\n"
    "    Z: Any #any = D[(X, Y)] val](x: X, y: Y, z: box->Z): (X, Y)\n"
    "  =>\n"
    "    (x, y)\n"
    "  fun f(d1: D[(Any val, C tag)] val, d2: D[(Any val, C val)] val) =>\n"
    "    let r: (Any val, C tag) = k(U8(1), C, d1)\n"
    "    let s: (Any val, C val) = k(U8(1), C, d2)\n"
    "    None\n";
  TEST_COMPILE(src);
}

// The type of the parameter is an alias for a tuple with X in it.
TEST_F(TypeArgInferenceTest, DefaultKept_LiteralInParameterWithAliasType)
{
  const char* const calls[][2] =
  {
    {"Pair[A, X]", "iftype A <: U8 then (1, 2) else (a, U8(0)) end"},
    {"(String, Pair[A, X])",
      "iftype A <: U8 then (\"\", (1, 2)) else (\"\", (a, U8(0))) end"}
  };

  for(const auto& call : calls)
  {
    std::string src = std::string(
      "type Pair[A: Any val, X: Any val] is (A, X)\n"
      "primitive P\n"
      "  fun f[A: (U8 | String), X: Any val = Any val](a: A, y: ") + call[0] +
      ", x: X) =>\n"
      "    None\n"
      "  fun g[A: (U8 | String)](a: A) =>\n"
      "    f(a, " + call[1] + ", a)\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The type of `w` names X and the constructor's Z. An argument that gives Z's
// type is checked before X gets its type argument, so the default can stay.
TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorTypeParamIsKnown)
{
  const char* src =
    "class C[T: Any #any]\n"
    "  new create() => None\n"
    "class Q[A: (U8 | String), X: Any val = (A | None)]\n"
    "  new create[Z: Any val](a: A, x: X, w: (C[Z], X)) => None\n"
    "primitive P\n"
    "  fun f[A: (U8 | String)](a: A, c: C[String]) =>\n"
    "    let q: Q[A, (A | None)] =\n"
    "      Q(a, iftype A <: U8 then U8(1) else a end, (c, a))\n";
  TEST_COMPILE(src);
}

// `C` gives C ref for X and `cv` gives C val. That's an error, even though both
// fit the default.
TEST_F(TypeArgInferenceTest, ConstructorCallConflictsWithDefault)
{
  const char* const calls[] = {"f(C, cv)", "f(cv, C)"};

  for(const char* call : calls)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[X: Any val = C val](x: X, y: X) => None\n"
      "  fun g(cv: C val) => ") + call + "\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src,
      "the arguments give conflicting types for type parameter 'X'"));
  }
}

// An argument fits the default only once the call recovers it, or only branch
// by branch. Another argument has an array literal or a lambda in it, so
// nothing can check that one against the default before X has a type argument.
// So X gets the type that the first argument gives, C tag or (A | U8), because
// that's a valid type argument.
TEST_F(TypeArgInferenceTest, DefaultDropped_ArgWithoutTypeCannotBeChecked)
{
  const char* us = "(U8 | String)";
  const char* xc = "Any #share = C val";
  const char* xa = "Any val = A";
  const char* ct = "recover tag C end";
  const char* branches = "iftype A <: U8 then U8(1) else a end, ";

  const struct
  {
    const char* x;
    const char* params;
    std::string args;
    const char* result;
  } rows[] =
  {
    {xc, "x: X, y: Array[X]", std::string("C, [") + ct + "]", "C tag"},
    {xc, "x: X, y: {(X): X}", "C, {(x): C tag => x}", "C tag"},
    {xc, "x: X, y: (X, Array[U8])", std::string("C, (") + ct + ", [1])",
      "C tag"},
    {xc, "x: X, y: ((X, Array[U8]) | None)",
      std::string("C, (") + ct + ", [U8(1)])", "C tag"},
    {xc, "x: X, y: (X, {(U8): U8})", std::string("C, (") + ct +
      ", {(z) => z})", "C tag"},
    {xc, "x: X, y: (X | Array[U8])",
      std::string("C, if c then ") + ct + " else [1] end", "C tag"},
    {xa, "x: X, y: Array[X]", std::string(branches) + "[U8(1)]", "(A | U8)"},
    {xa, "x: X, y: ((X, Array[U8]) | None)",
      std::string(branches) + "(U8(7), [1])", "(A | U8)"}
  };

  for(const auto& row : rows)
  {
    std::string src = default_row_src(
      {us, row.x, row.params, row.args.c_str(), row.result, NULL});
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }

  // The first two calls also accept the default as a written type argument, but
  // then the result has another type. In the third one, the array literal
  // doesn't fit the default for X, and Y gets another type argument too.
  const char* const results[] =
  {
    "let r: Array[C tag] = list(C, [cv])",
    "let r: Array[(A | U8)] =\n"
    "      branch(a, iftype A <: U8 then U8(1) else a end, [a])",
    "let r: Array[C tag] = mix(C, [recover tag C end], cv)"
  };

  for(const char* body : results)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun list[X: Any #share = C val](x: X, y: Array[X]): Array[X] => y\n"
      "  fun branch[A: (U8 | String), X: Any val = A](a: A, x: X,\n"
      "    y: Array[X]): Array[X]\n"
      "  =>\n"
      "    y\n"
      "  fun mix[X: Any #share = C val, Y: Any #share = X](x: X,\n"
      "    y: Array[X], z: Y): Array[X]\n"
      "  =>\n"
      "    y\n"
      "  fun f[A: (U8 | String)](a: A, cv: C val) =>\n"
      "    ") + body + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }

  // The array literal is for a Y, and Y's default is X.
  const char* later_default =
    "class C\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f[X: Any #share = C val, Y: Any #share = X](x: X,\n"
    "    y: (Y, Array[U8])): X\n"
    "  =>\n"
    "    x\n"
    "  fun g(ct: C tag): C tag => f(C, (ct, [1]))\n";
  TearDown();
  SetUp();
  TEST_COMPILE(later_default);
}

// Nothing can check the array literal before the type arguments are known. But
// `gv` doesn't fit C tag, which X would be without the default. So the default
// stays.
TEST_F(TypeArgInferenceTest, DefaultKept_TypedArgMisfitsInferredType)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "class val G[T: Any #any]\n"
    "  new val create() => None\n"
    "primitive P\n"
    "  fun f[X: Any #share = C val](x: X, y: (G[X] | U8), z: Array[X]) =>\n"
    "    None\n"
    "  fun g(cv: C val, gv: G[C val]) =>\n"
    "    f(C, gv, [cv])\n";

  TEST_COMPILE(src);
}

// The 1 doesn't get a type from the default for Y, which fits C only once the
// call recovers it. The default for X fits its argument as it is, so that one
// stays, whichever of the two is declared first.
TEST_F(TypeArgInferenceTest, DefaultDropped_LiteralMisfitsLooseDefaultFirst)
{
  const char* const rows[][2] =
  {
    {"X: Any val = (U16 | String), Y: Any #share = Any val", "(X | Y)"},
    {"Y: Any #share = Any val, X: Any val = (U16 | String)", "(X | Y)"},
    {"X: Any val = (U16 | String), Y: Any #share = Any val", "((X | Y), X)"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[") + row[0] + "](x: X, y: Y, z: " + row[1] +
      "): Array[X]\n"
      "  =>\n"
      "    Array[X]\n"
      "  fun g(): Array[(U16 | String)] =>\n"
      "    f(\"s\", C, " + ((row[1][1] == '(') ? "(1, 1)" : "1") + ")\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The constraint for X names Y, which has no type argument yet when X gets
// one. So it isn't known if C ref is valid for X, and X doesn't get its
// default.
TEST_F(TypeArgInferenceTest, DefaultDropped_ConstraintNamesLaterTypeParam)
{
  const char* const typeparams[] =
  {
    "X: Y = C val, Y: Any #read = X",
    "X: (Y | None) = C val, Y: Any #any = (C ref | C val)"
  };

  for(const char* tp : typeparams)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[") + tp + "](x: X): X^ => consume x\n"
      "  fun g(): C ref => f(C)\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The literal in the tuple gets its type from the parameter in any case. The
// typed part of the tuple has to fit the default too, if another argument fits
// it only once the call recovers that one, or only branch by branch.
TEST_F(TypeArgInferenceTest, DefaultDropped_TypedPartOfLiteralTupleMisfits)
{
  const char* const bodies[] =
  {
    "let r: C tag = P.m1(C, (ct, 1))",
    "let r: C tag = P.m1(C, (C, 1))",
    "let r: C tag = P.m2(C, (C, 1, C))",
    "let r: C tag = P.m4(C, (1, (ct, 1)))",
    "let r: C tag = P.m1(if c then C else C end, if c then (ct, 1) else None "
    "end)",
    "let r: (A | U8) =\n"
    "      P.m3(a, iftype A <: U8 then U8(1) else a end, (U8(7), 1))",

    // The default stays here.
    "let r: C val = P.m1(C, (cv, 1))",
    "let r: A = P.m3(a, iftype A <: U8 then U8(1) else a end, (a, 1))"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun m1[X: Any #share = C val](x: X, y: ((X, U8) | None)): X => x\n"
      "  fun m2[X: Any #share = C val](x: X, y: (None | (X, U8, X))): X =>\n"
      "    x\n"
      "  fun m3[A: (U8 | String), X: Any val = A](a: A, x: X,\n"
      "    y: (None | (X, U8))): X\n"
      "  =>\n"
      "    x\n"
      "  fun m4[X: Any #share = C val](x: X,\n"
      "    y: (U8, ((X, U8) | None))): X\n"
      "  =>\n"
      "    x\n"
      "primitive R\n"
      "  fun f[A: (U8 | String)](c: Bool, a: A, ct: C tag, cv: C val) =>\n"
      "    ") + body + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// An argument fits the default for X only once the call recovers it, only
// branch by branch, or only because a literal takes the type of another branch.
// The default doesn't stay if that makes another type argument invalid. If a
// constructor's own type parameter depends on X, nothing can check that yet,
// and the default doesn't stay because the inferred type argument can be valid.
TEST_F(TypeArgInferenceTest, DefaultDropped_MakesOtherTypeArgInvalid)
{
  const char* const bodies[] =
  {
    // The constraint of a later type parameter names X.
    "let r: (C tag, C tag) = P.con(C, C)",
    "let r: (C tag, C tag) = P.con(if c then C else C end, ct)",
    "let r: (C tag, C tag) = P.con_array(C, [as C tag: ct])",

    // The later constraint names X through another constraint, or a default.
    "let r: (C tag, C tag) = P.con_con(C, C, C)",
    "let r: (C tag, C tag) = P.con_default(C, C)",

    // The default for Y violates its constraint first.
    "let r: (C tag, C tag) = P.other_default(C, C)",

    // The default for Y is only valid without the default for X.
    "let r: (C tag, C tag) = P.unused(C)",
    "let r: (C tag, C tag) = P.unused_same(C)",

    // The default for W doesn't stay either, although it could.
    "let r: (Array[C tag], C tag) = P.two(C, C, C)",

    // The 2 takes its type from the other branch.
    "let r: G[(A, U8)] = L[A].lit((a, U8(0)),\n"
    "      iftype A <: U8 then (1, 2) else (a, U8(0)) end, G[(A, U8)])",

    // The type parameters of a class, and of both.
    "K(C, C)",
    "Q(C, C)",
    "Q.create[C tag](C, ct)",
    "Q.default(C)",
    "let q: Q[C tag] = Q.only_default(C)",

    // The default stays here.
    "let r: (C val, C val) = P.con(C, cv)"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class val G[T: Any #any]\n"
      "  new val create() => None\n"
      "class K[X: Any #share = C val, Y: X]\n"
      "  new create(x: X, y: Y) => None\n"
      "class Q[X: Any #share = C val]\n"
      "  new create[Y: X](x: X, y: Y) => None\n"
      "  new default[Y: X = C tag](x: X) => None\n"
      "  new only_default[Y: Any tag = X](x: X) => None\n"
      "primitive P\n"
      "  fun con[X: Any #share = C val, Y: X](x: X, y: Y): (X, Y) => (x, y)\n"
      "  fun con_array[X: Any #share = C val, Y: X](x: X, y: Array[Y]):\n"
      "    (X, Y)\n"
      "  =>\n"
      "    con_array[X, Y](x, y)\n"
      "  fun con_con[X: Any #share = C val, Y: X, Z: Y](x: X, y: Y, z: Z):\n"
      "    (X, Z)\n"
      "  =>\n"
      "    (x, z)\n"
      "  fun con_default[X: Any #share = C val, Y: Any #share = X, Z: Y](\n"
      "    x: X, z: Z): (X, Z)\n"
      "  =>\n"
      "    (x, z)\n"
      "  fun other_default[X: Any #share = C val, Y: (X | None) = Any val](\n"
      "    x: X, y: Y): (X, Y)\n"
      "  =>\n"
      "    (x, y)\n"
      "  fun unused[X: Any #share = C val, Y: X = C tag](x: X): (X, Y) =>\n"
      "    unused[X, Y](x)\n"
      "  fun unused_same[X: Any #share = C val, Y: Any tag = X](x: X): (X, Y)\n"
      "  =>\n"
      "    unused_same[X, Y](x)\n"
      "  fun two[W: Any #share = C val, X: Any #share = C val, Y: X](w: W,\n"
      "    x: X, y: Y): (Array[W], Y)\n"
      "  =>\n"
      "    (Array[W], y)\n"
      "class L[A: (U8 | String)]\n"
      "  new create() => None\n"
      "  fun lit[X: Any val = (A, Any val), Y: G[X]](w: X, x: X, y: Y): Y =>\n"
      "    y\n"
      "primitive R\n"
      "  fun f[A: (U8 | String)](c: Bool, a: A, ct: C tag, cv: C val) =>\n"
      "    ") + body + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The default for X changes the type argument for Y, which then doesn't fit an
// argument for Y or can't be checked against one.
TEST_F(TypeArgInferenceTest, DefaultDropped_ChangesLaterTypeArg)
{
  struct { const char* decl; const char* call; } const rows[] =
  {
    // The default for Y names X. With C val for X, Y doesn't get its default.
    {"fun f[X: Any #share = C val, Y: Any #share = (X | U16)]\n"
      "    (x: X, y: Y, z: Y)", "C, ct, 1"},
    {"fun f[X: Any #share = C val, Y: Any #share = (X | String)]\n"
      "    (x: X, y: Y, z: Array[Y])", "C, ct, [\"s\"]"},
    {"fun f[X: Any #share = C val, Y: Any #share = (X | None)]\n"
      "    (x: X, y: Y, z: {(U8): Y})", "C, ct, {(q) => None}"},
    {"fun f[X: Any #share = C val, Y: Any #send = X]\n"
      "    (x: X, y: Y, z: (Y | None))", "C, recover iso C end, cv"},
    {"fun f[X: Any #share = C val, Y: Any val = (G[X] | U8)]\n"
      "    (x: X, y: Y, z: Y)", "C, G[C tag], 1"},
    {"fun f[B: (U8 | String), X: Any val = B, Y: Any val = (X | U16)]\n"
      "    (b: B, x: X, y: Y, z: Array[Y])",
      "a, iftype A <: U8 then U8(1) else a end, U8(2), [U16(3)]"},

    // A constraint names the other type parameter.
    {"fun f[X: Any #share = C val, Y: (X | None) = C val]\n"
      "    (x: X, y: Y, z: Array[Y])", "C, C, [ct]"},
    {"fun f[B: (U8 | String), X: (Y | None) = B, Y: Any val = (B | U8)]\n"
      "    (b: B, x: X, y: Array[X])",
      "a, iftype A <: U8 then U8(1) else a end, [U8(1)]"},
    {"fun f[X: Any #share = C val, Y: (X | None) = C val]\n"
      "    (x: X, y: Y, z: (Y | None))", "C, cv, C"},

    // The default for Y is X, and the constraint of Z names X.
    {"fun f[B: (U8 | String), X: Any val = (B, Any val), Y: Any val = X,\n"
      "    Z: G[X]](b: B, x: X, y: Y, z: Z)",
      "a, (a, U8(0)), iftype A <: U8 then (1, 2) else (a, U8(0)) end,\n"
      "      G[(A, U8)]"},

    // The default for V is X, and a constructor's own type parameter names V.
    {"new q1[Z: Any val](x: X, y: (V | Z), z: Z)", "C, ct, \"a\""},
    {"new q2[Z: V](x: X, z: Z)", "C, ct"},
    {"new q3[Z: V = C tag](x: X)", "C"}
  };

  for(auto& row : rows)
  {
    std::string decl = row.decl;
    bool ctor = decl.compare(0, 3, "new") == 0;
    std::string call = ctor ? "Q." + decl.substr(4, 2) : "P.f";
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class val G[T: Any #any]\n"
      "  new val create() => None\n") +
      (ctor ? "class Q[X: Any #share = C val, V: Any #share = X]\n  " :
      "primitive P\n  ") + decl + " => None\n"
      "primitive R\n"
      "  fun f[A: (U8 | String)](a: A, ct: C tag, cv: C val) =>\n"
      "    " + call + "(" + row.call + ")\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// A constructor's own type parameters get their types after X, so nothing can
// check them with the default for X yet. It stays, because the other type
// argument, C ref, isn't valid.
TEST_F(TypeArgInferenceTest, DefaultKept_ConstructorTypeParamDependsOnIt)
{
  const char* const bodies[] =
  {
    "Q(C, \"a\", \"b\")",
    "Q.create[String](C, \"a\", \"b\")",
    "Q.constraint(C, cv)",
    "Q.default(C, [cv])"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class Q[X: Any val = C val]\n"
      "  new create[Z: Any val](x: X, y: (X | Z), z: Z) => None\n"
      "  new constraint[Z: X](x: X, z: Z) => None\n"
      "  new default[Z: Any val = X](x: X, z: Array[Z]) => None\n"
      "primitive P\n"
      "  fun f(cv: C val) =>\n"
      "    let q: Q[C val] = ") + body + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// While the call infers its type arguments, `this` is a K tag, because the code
// before it has no types yet. As a K tag, it only fits the parameter's type if
// X is C val. The call accepts it as a K ref, and then X can be C tag. The
// arrays need that.
TEST_F(TypeArgInferenceTest, DefaultDropped_ThisMayBeComplete)
{
  const char* const values[] = {"this", "(None; this)"};

  for(const char* value : values)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "primitive Mask\n"
      "  fun op_and(v: U8): U8 => v\n"
      "interface ref AsRef[T]\n"
      "  fun ref b(x: T): None\n"
      "interface tag AsTag[T]\n"
      "  fun tag m(x: T): None\n"
      "primitive P\n"
      "  fun f[X: Any #share = C val](x: X, z: Array[X],\n"
      "    y: (AsRef[X] ref | AsTag[X] tag)) => None\n"
      "class K\n"
      "  var n: U8\n"
      "  new create(ct: C tag, c: Bool, mask: Mask) =>\n"
      "    P.f(C,\n"
      "      while c do\n"
      "        let v = if c then n = 1; break [ct] else U8(0) end\n"
      "        mask and (n = 1; v)\n"
      "        break [ct]\n"
      "      else\n"
      "        n = 1\n"
      "        [ct]\n"
      "      end, ") + value + ")\n"
      "  fun ref b(x: C tag): None => None\n"
      "  fun tag m(x: C val): None => None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The call recovers the C next to the 1 if Y's type argument is AddsU8. So it
// doesn't need the default for X, and the array literal needs C tag.
TEST_F(TypeArgInferenceTest, DefaultDropped_RecoveredNextToLiteral)
{
  const char* const args[] =
  {
    "if c then 1 else C end, [ct]",
    "while c do if c then break 1 end; C else C end, [ct]"
  };

  for(const char* arg : args)
  {
    std::string src = std::string("interface val AddsU8\n"
      "  fun add(y: U8): U8\n"
      "class C is AddsU8\n"
      "  new create() => None\n"
      "  fun add(y: U8): U8 => y\n"
      "primitive P\n"
      "  fun f[X: Any #share = C val,\n"
      "    Y: (Any val | C ref) = (X | AddsU8 | C ref)](\n"
      "    x: X, y: Y, z: Y, w: Array[X])\n"
      "  =>\n"
      "    None\n"
      "  fun g(c: Bool, ai: AddsU8, ct: C tag) =>\n"
      "    f(C, ai, ") + arg + ")\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// Without the default for X, the last argument doesn't fit. The array literal
// has no type yet, so it doesn't show whether it fits the default.
TEST_F(TypeArgInferenceTest, DefaultKept_LiteralMisfitsWithoutIt)
{
  struct
  {
    const char* param;
    const char* arg;
  } const rows[] =
  {
    {"(U8 | AsTag[X] tag)", "if c then 1 else this end"},
    {"(U8, AsTag[X] tag)", "(1, this)"},
    {"(AsTag[X] tag | (U8, AsTag[X] tag))", "(1, this)"},
    {"(U8 | AsTag[X] tag)", "match c | true => 1 else this end"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "interface AsTag[T]\n"
      "  fun tag m(x: T): None\n"
      "primitive P\n"
      "  fun f[X: Any #share = C val](x: X, z: Array[X], y: ") + row.param +
      ") =>\n"
      "    None\n"
      "class K\n"
      "  new create(c: Bool, cv: C val) =>\n"
      "    P.f(C, [cv], " + row.arg + ")\n"
      "  fun tag m(x: C val): None => None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// A bare function takes any Pointer for a Pointer[None]. So the call accepts
// None for X, although a Pointer[(C val | None)] isn't a Pointer[None], and the
// array literal needs C tag for Y.
TEST_F(TypeArgInferenceTest, DefaultDropped_BareCallTakesAnyPointer)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun @b[Y: Any #share = C val, X: (C val | None) = (Y | None)](y: Y,\n"
    "    x: X, p: Pointer[(X | None)] tag, z: Array[Y]): None => None\n"
    "  fun t(ct: C tag) =>\n"
    "    P.b(C, None, Pointer[(C val | None)], [ct])\n";
  DO(check_default_row(src, NULL));
}

// `n` has no value yet, so `this` stays a K tag. That only fits the parameter's
// type if X is C val. So the default stays, although the array literal has no
// type yet.
TEST_F(TypeArgInferenceTest, DefaultKept_ThisStaysIncomplete)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "interface tag AsTag[T]\n"
    "  fun tag m(x: T): None\n"
    "primitive P\n"
    "  fun f[X: Any #share = C val](x: X, z: Array[X], y: AsTag[X] tag) =>\n"
    "    None\n"
    "class K\n"
    "  var n: U8\n"
    "  new create(cv: C val) =>\n"
    "    P.f(C, [cv], this)\n"
    "    n = 1\n"
    "  fun tag m(x: C val): None => None\n";
  DO(check_default_row(src, NULL));
}

// In code that never runs, a type argument can be outside its constraint. So
// K[A] ref doesn't show that the call needs the default for X, and the array
// literal needs K[A] ref.
TEST_F(TypeArgInferenceTest, DefaultDropped_InvalidWhereCodeNeverRuns)
{
  const char* const methods[] =
  {
    "  fun g[A: U8](a: A, k: K[A] ref) =>\n"
    "    iftype A <: String then f(K[A](a), [k]) end\n",
    "  fun g[A: U8](a: A, k: K[A] ref) =>\n"
    "    iftype A <: String then Q(K[A](a), [k]) end\n",
    "  fun g[A: (U8 | String)](a: A, k: K[A] ref) => None\n"
    "  fun g[A: (U8 | String)](a: A, k: K[A] ref) iftype A <: U8 =>\n"
    "    iftype A <: String then f(K[A](a), [k]) end\n"
  };

  for(const char* method : methods)
  {
    std::string src = std::string("class K[T: Any #any]\n"
      "  new create(t: T) => None\n"
      "class Q[X: Any val = Any val]\n"
      "  new create(x: X, y: Array[X]) => None\n"
      "primitive P\n"
      "  fun f[X: Any val = Any val](x: X, y: Array[X]) => None\n") + method;
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The argument fits the default for X only branch by branch. With that default,
// Y is a union. In code that never runs, a union of concrete types meets a
// constraint with a constructor, so the default stays.
TEST_F(TypeArgInferenceTest, DefaultKept_NotConcreteWhereCodeNeverRuns)
{
  std::string src =
    "interface val Ctor\n"
    "  new val create()\n"
    "primitive U\n"
    "primitive V\n"
    "  fun v() => None\n"
    "class K[T: Any #any]\n"
    "  new create() => None\n"
    "class P[A: ((U | V) & Ctor), B: Any val]\n"
    "  new create() => None\n"
    "  fun f[X: Any val = (A | K[B] val), Y: Ctor val = X](x: X) => None\n"
    "  fun g() ? =>\n"
    "    iftype B <: U then\n"
    "      iftype B <: V then\n"
    "        f";
  std::string args = "(iftype A <: U then U else error end)\n"
    "      end\n"
    "    end\n";

  TEST_EQUIV((src + args).c_str(), (src + "[(A | K[B] val)]" + args).c_str());
}

// In code that never runs, a function and a constructor accept the same type
// arguments: one outside its constraint, and a union of concrete types. But not
// one inside its constraint that isn't concrete itself.
TEST_F(TypeArgInferenceTest, WrittenTypeArg_NotConcreteWhereCodeNeverRuns)
{
  const char* not_concrete = "a constructable constraint can only be "
    "fulfilled by a concrete type argument";
  const char* outside = "type argument is outside its constraint";

  // `never` is the error in code that never runs, and `runs` in other code.
  const struct { const char* arg; const char* never; const char* runs; }
    rows[] =
  {
    {"(U | K[B] val)", NULL, outside},
    {"(M[U8] | M[B])", NULL, not_concrete},
    {"(M[Nested[B]] | M[Other[B]])", NULL, not_concrete},
    {"Ctor val", not_concrete, not_concrete}
  };

  for(const auto& row : rows)
  {
    for(const char* method : {"f", "make"})
    {
      std::string head = "interface val Ctor\n"
        "  new val create()\n"
        "primitive U\n"
        "primitive V\n"
        "  fun v() => None\n"
        "interface val Nested[T: Any #any]\n"
        "  fun add(y: U8): Nested[Nested[T]]\n"
        "interface val Other[T: Any #any]\n"
        "  fun add(y: U8): Other[Other[T]]\n"
        "class val M[T: Any #any]\n"
        "  new val create() => None\n"
        "class K[T: Any #any]\n"
        "  new create() => None\n"
        "class C\n"
        "  new create() => None\n"
        "  new make[Y: Ctor val]() => None\n"
        "  fun f[Y: Ctor val]() => None\n"
        "primitive P[B: Any val]\n"
        "  fun g() =>\n";
      std::string call = std::string("C.") + method + "[" + row.arg + "]()";
      std::string never = head + "    iftype B <: U then iftype B <: V then " +
        call + " end end\n";
      std::string runs = head + "    " + call + "\n";
      SCOPED_TRACE(never);
      DO(check_default_row(never, row.never));
      DO(check_default_row(runs, row.runs));
    }
  }
}

// The argument fits the default for X only branch by branch. But no type
// satisfies B's constraint, so (A | B) can't be a type argument when the
// receiver's type names a trait with an iftype method.
TEST_F(TypeArgInferenceTest, DefaultDropped_UnsatisfiableIntersection)
{
  struct { const char* method; const char* call; } const rows[] =
  {
    {"new create() => None\n"
     "  fun f[X: Any val = (A | S)](x: X) => None\n", "r.f("},
    {"new create[X: Any val = (A | S)](x: X) => None\n",
     "R[A, B, Tr[U8] ref]("}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("trait Tr[Q: Any val]\n"
      "  fun g(): U8 => 0\n"
      "  fun g(): U8 iftype Q <: U8 => 1\n"
      "class R[A: (U8 | String), S: Any val, W: Any #any]\n"
      "  ") + row.method +
      "primitive P[A: (U8 | String), B: (U8 val & String val)]\n"
      "  fun t(a: A, r: R[A, B, Tr[U8] ref]) =>\n"
      "    " + row.call + "iftype A <: U8 then U8(1) else a end)\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// Nothing can check the array literal or the constructor's own type parameter
// before the type arguments are known. They don't depend on X, so the default
// for X still stays.
TEST_F(TypeArgInferenceTest, DefaultKept_UncheckedPartDoesNotDependOnIt)
{
  const char* const bodies[] =
  {
    "let r: Array[C val] = f(C, \"s\", [\"t\"])",
    "let r: Q[C val, String] = Q(C, \"s\", \"t\")"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class Q[X: Any #share = C val, V: Any val = String]\n"
      "  new create[Z: V](x: X, v: V, z: Z) => None\n"
      "primitive P\n"
      "  fun f[X: Any #share = C val, Y: Any val](x: X, y: Y, z: Array[Y]):\n"
      "    Array[X]\n"
      "  =>\n"
      "    Array[X]\n"
      "  fun g() =>\n"
      "    ") + body + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The argument fits the default for X only branch by branch. With the default,
// the result isn't sendable. An iso receiver or one from outside a recover
// expression can't return that, so the default doesn't stay.
TEST_F(TypeArgInferenceTest, DefaultDropped_ReceiverCannotReturnResult)
{
  struct { const char* call; const char* error; } const rows[] =
  {
    {"let z: (A | U8) = r.f(", NULL},
    {"let z: (A | U8) = r.b(", NULL},
    {"let z: (A | U8) = h.r.f(", NULL},
    {"let z: (A | U8) = recover val q.f(", NULL},

    // The default stays here. For `k`, the call is an error without it.
    {"let z: (A | U8) = q.f(", "right side must be a subtype of left side"},
    {"let z: (A | C ref) = q.f(", NULL},
    {"r.k(", NULL},
    {"r.>k(", NULL}
  };

  for(const auto& row : rows)
  {
    std::string call = row.call;
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class val G[T: Any #any]\n"
      "  new val create() => None\n"
      "class R\n"
      "  new create() => None\n"
      "  fun ref f[A: Any val, X: Any #any = (A | C ref)](a: A, x: X): X =>\n"
      "    consume x\n"
      "  fun b[A: Any val, X: Any #any = (A | C ref)](a: A, x: X): X =>\n"
      "    consume x\n"
      "  fun ref k[A: Any val, X: Any #any = (A | C ref),\n"
      "    Z: G[X] = G[(A | C ref)]](a: A, x: X): X\n"
      "  =>\n"
      "    consume x\n"
      "class H\n"
      "  var r: R iso = recover iso R end\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun g[A: (U8 | String)](a: A, h: H, q: R) =>\n"
      "    let r: R iso = recover iso R end\n"
      "    ") + call + "a, iftype A <: U8 then U8(1) else a end)" +
      ((call.find("recover") != std::string::npos) ? " end" : "") + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }

  // The result isn't sendable without the default either.
  const char* neither =
    "class C\n"
    "  new create() => None\n"
    "class R\n"
    "  new create() => None\n"
    "  fun ref f[X: Any #share = C val](x: X): (X, C ref) => (x, C)\n"
    "primitive P\n"
    "  fun g() =>\n"
    "    let r: R iso = recover iso R end\n"
    "    let z = r.f(C)\n";
  TearDown();
  SetUp();
  TEST_ERRORS_1(neither, "receiver type is not a subtype of target type");
}

// Other type arguments can change which members of an intersection count, and
// whether the members of a union agree. So if the receiver is a union or an
// intersection, the call gets its type arguments without the loose rule for
// defaults.
TEST_F(TypeArgInferenceTest, DefaultDropped_ReceiverHasMembers)
{
  struct { const char* receiver; const char* call; const char* error; }
    const rows[] =
  {
    // The members disagree if one of them keeps its default.
    {"(Val | None2)", "let r: Array[C tag] = o.m(C)", NULL},
    {"(Val | Tag)", "let r: Array[C tag] = o.m(C)", NULL},
    {"(T1 & T2)", "o.m(C)", NULL},

    // They agree, but the call can't recover the second C for a union.
    {"(Val | Val2)", "let r: Array[C tag] = o.n(C, C)", NULL},
    {"(T1 & T2)", "o.n(C, C)", NULL},

    // The two results only have a common type without the default.
    {"(T1 & T2)", "let r: C tag = o.r(C)", NULL},

    // T2 only counts with the default, and has another name for y.
    {"(T1 & T2)", "o.s(C where y = 1)", NULL},

    // Only T1 counts with the default, and it has another type for y.
    {"(T1 & T2)", "o.v(C, U64(3))", NULL},

    // Each member accepts its own receiver, but can't return a C ref.
    {"(Box val | Ref iso)", "let z: (A | U8) = o.f(a, "
      "iftype A <: U8 then U8(1) else a end)", NULL},

    // Other ways to write such a receiver.
    {"Alias", "let r: Array[C tag] = o.m(C)", NULL},
    {"T", "let r: Array[C tag] = o.m(C)", NULL},
    {"box->T", "let r: Array[C tag] = o.m(C)", NULL},

    // An iftype narrows S.
    {"S", "iftype S <: Val box then let r: Array[C tag] = o.m(C) end", NULL},
    {"S", "iftype S <: Val box then o.only(C) end",
      "type argument is outside its constraint"},

    // These calls need the default as a written type argument.
    {"(Val | Val2)", "let r: Array[C val] = o.m[C val](C)", NULL},
    {"(Val | Val2)", "let r: Array[C val] = o.m(C)",
      "right side must be a subtype of left side"},
    {"(Val | Val2)", "o.only(C)", "type argument is outside its constraint"},
    {"(T1 & T2)", "o.only(C)", "type argument is outside its constraint"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class Val\n"
      "  new create() => None\n"
      "  fun m[X: Any #share = C val](x: X): Array[X] => Array[X]\n"
      "  fun n[X: Any #share = C val](x: X, y: X): Array[X] => Array[X]\n"
      "  fun only[X: Any val = C val](x: X) => None\n"
      "class Val2\n"
      "  new create() => None\n"
      "  fun m[X: Any #share = C val](x: X): Array[X] => Array[X]\n"
      "  fun n[X: Any #share = C val](x: X, y: (X | None)): Array[X] =>\n"
      "    Array[X]\n"
      "  fun only[X: Any val = C val](x: X) => None\n"
      "class Tag\n"
      "  new create() => None\n"
      "  fun m[X: Any #share = C tag](x: X): Array[X] => Array[X]\n"
      "class None2\n"
      "  new create() => None\n"
      "  fun m[X: Any #share](x: X): Array[X] => Array[X]\n"
      "type Alias is (Val | Tag)\n"
      "trait T1\n"
      "  fun m[X: Any #share = C val](x: X)\n"
      "  fun n[X: Any #share = C val](x: X, y: X)\n"
      "  fun only[X: Any val = C val](x: X)\n"
      "  fun r[X: Any #share = C val](x: X): X\n"
      "  fun s[X: Any #share = C val](x: X, y: U8)\n"
      "  fun v[X: Any #share = Any val](x: X, y: U8)\n"
      "trait T2\n"
      "  fun m[X: Any #share = C tag](x: X)\n"
      "  fun n[X: Any #share = C val](x: X, y: None)\n"
      "  fun only[X: Any val = C val](x: X)\n"
      "  fun r[X: Any #share = C val](x: X): C ref\n"
      "  fun s[X: Any val = C val](x: X, z: U8)\n"
      "  fun v[X: C #share](x: Any tag, y: U64)\n"
      "interface Box\n"
      "  fun f[A: Any val, X: Any #any = (A | C ref)](a: A, x: X): X\n"
      "interface Ref\n"
      "  fun ref f[A: Any val, X: Any #any = (A | C ref)](a: A, x: X): X\n"
      "primitive P\n"
      "  fun f[A: (U8 | String), T: (Val | Tag), S: Any #any](a: A,\n"
      "    o: ") + row.receiver + ")\n"
      "  =>\n"
      "    " + row.call + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// T2.f only counts for the call if X is C val, and it can't raise an error. A
// later pass checks whether the call needs a question mark.
TEST_F(TypeArgInferenceTest, DefaultDropped_MemberThatIsNotPartial)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "trait T1\n"
    "  fun f[X: Any #share = C val](x: X) ?\n"
    "trait T2\n"
    "  fun f[X: Any val = C val](x: X)\n"
    "class Both is (T1 & T2)\n"
    "  new create() => None\n"
    "  fun f[X: Any #share = C val](x: X) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: (T1 & T2) = Both\n"
    "    try i.f(C)? end\n";

  DO(test_compile(src, "verify"));
}

// With the default for X, Y gets the type of `q`, which is the Z of the method
// around the call. The default for Z is Y, so it would be that outer Z. The
// compiler can't tell that from the Z that the call infers, so it can't use the
// default for Z. Then the default for X doesn't stay.
TEST_F(TypeArgInferenceTest, DefaultDropped_LaterDefaultUndecided)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f[X: Any #share = C val, Y: X = C tag, Z: C tag = Y](x: X, y: Y,\n"
    "    z: (Z | None)): X\n"
    "  =>\n"
    "    match z\n"
    "    | let q: Z => let t: C tag = f(C, q, None)\n"
    "    end\n"
    "    x\n";

  TEST_COMPILE(src);
}

// The error in a branch is the only one.
TEST_F(TypeArgInferenceTest, DefaultKept_BranchWithError)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f[X: Any val = C val](x: X) => None\n"
    "  fun g(c: Bool, d: Bool) =>\n"
    "    f(while c do if d then break U8(\"a\") end; C else C end)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

// The type of `y` also names a type parameter that is decided after X. In a
// method call, `y` is checked with the default for X once every type argument
// is known. The constructor's own type parameters in `Q` get their types too
// late for that. The default for X doesn't stay there, because C tag can be
// valid.
TEST_F(TypeArgInferenceTest, DefaultDropped_ArgWithLaterTypeParamMisfits)
{
  const char* const bodies[] =
  {
    "m1(C, C)",
    "m1(C, ct)",
    "m1(if c then C else C end, ct)",
    "m2(C, (ct, U8(1)))",
    "m3(a, iftype A <: U8 then U8(1) else a end, U8(2))",
    "Q(C, ct, \"a\")",
    "Q.with_default(C, ct)",

    // The default stays here.
    "let r: C val = m1(C, cv)",
    "let r: C val = m1(C, \"a\")"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class Q[X: Any #share = C val]\n"
      "  new create[Z: Any val](x: X, y: (X | Z), z: Z) => None\n"
      "  new with_default[Z: Any val = String](x: X, y: (X | Z)) => None\n"
      "primitive P\n"
      "  fun m1[X: Any #share = C val, Y: Any val = String](x: X, y: (X | Y))\n"
      "    : X\n"
      "  =>\n"
      "    x\n"
      "  fun m2[X: Any #share = C val, Y: Any val = String](x: X,\n"
      "    y: ((X | Y), U8)) => None\n"
      "  fun m3[A: (U8 | U16), X: Any val = A, Y: Any val = String](a: A,\n"
      "    x: X, y: (X | Y)) => None\n"
      "  fun test[A: (U8 | U16)](a: A, c: Bool, ct: C tag, cv: C val) =>\n"
      "    ") + body + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The examples in "Call-site type-argument inference discards or rejects a
// default type argument that fails argument, constraint, or numeric-literal
// checks" (design/language/type-inference.md) in which it depends on a numeric
// literal whether the default stays.
TEST_F(TypeArgInferenceTest, DefaultWithNumericLiteral_DesignExamples)
{
  const char* decls =
    "class Holder[A]\n"
    "  new create() => None\n"
    "  fun init[B: (A & #alias) = A](from: B, len: USize): B => from\n"
    "primitive Ops\n"
    "  fun same[A: Any val = Any val](a: A, b: A): A => a\n"
    "primitive P\n";

  const char* const valid[] =
  {
    "  fun f(): U8 => Holder[U8].init(0, 10)\n",
    "  fun f(): U8 => Ops.same(U8(1), 2)\n",
    "  fun f[T: (U8 | U16)](t: T): T ? =>\n"
    "    Ops.same(t, iftype T <: U16 then 256 elseif T <: U8 then U8(0)\n"
    "      else error end)\n"
  };

  for(const char* method : valid)
  {
    std::string src = std::string(decls) + method;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // The `2` can be a U8, so the iftype has a type of its own: U8.
  std::string src = std::string(decls) +
    "  fun f[T: (U8 | U16)](t: T): T ? =>\n"
    "    Ops.same(t, iftype T <: U16 then 2 elseif T <: U8 then U8(0)\n"
    "      else error end)\n";
  TearDown();
  SetUp();
  TEST_ERRORS_1(src.c_str(),
    "the arguments give conflicting types for type parameter 'A'");
}

// A partial application stores its arguments. It doesn't recover a constructor
// call or check a typed control structure branch by branch. So the default has
// to fit without that, and without a literal that takes its type from another
// branch.
TEST_F(TypeArgInferenceTest, DefaultDropped_PartialApplicationIsStricter)
{
  const char* const bodies[] =
  {
    "f~g(b, iftype B <: U8 then U8(1) else b end)",
    "f~g(where x = iftype B <: U8 then U8(1) else b end, d = b)",
    "f~h(C)",
    "f~h(if true then C else C end)",
    "Holder~create(C)",
    "Holder2~make(C)",
    "act~b(C)",
    "f~i(iftype A <: U8 then 1 elseif A <: U16 then U8(0) else C end)",
    "f~j(b, iftype B <: U8 then iftype B <: U8 then (1, 2) else (b, U16(0)) "
      "end else (b, U8(0)) end)"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class Holder[X: Any #send = C val]\n"
      "  new create(x: X) => None\n"
      "primitive F\n"
      "  fun g[A: (U8 | String), X: Any val = A](d: A, x: X) => None\n"
      "  fun h[X: Any #send = C val](x: X) => None\n"
      "  fun i[X: Any #share = Any val](x: X) => None\n"
      "  fun j[A: (U8 | String), X: Any val = (A, Any val)](d: A, x: X) =>\n"
      "    None\n"
      "class Holder2\n"
      "  new make[X: Any #send = C val](x: X) => None\n"
      "actor Act\n"
      "  be b[X: Any #send = C val](x: X) => None\n"
      "primitive P\n"
      "  fun test[A: (U8 | U16 | C val), B: (U8 | String)](a: A, b: B, f: F,\n"
      "    act: Act)\n"
      "  =>\n"
      "    ") + body + "\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }

  // A C ref isn't a valid type argument, but the default still doesn't stay.
  DO(check_default_row("class C\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f[X: Any val = C val](x: X) => None\n"
    "  fun g() => P~f(C)\n", "type argument is outside its constraint"));
}


TEST_F(TypeArgInferenceTest, TypesOfBuiltinThatTakeAStruct)
{
  // These types can have a struct as a type argument, and inferring it gives
  // the same type as writing it. Other generic types can't have one.
  std::string prelude =
    "struct S\n"
    "  new create() => None\n"
    "class K\n"
    "class Box[A]\n"
    "  new create(a: A) => None\n"
    "type Alias is S\n"
    "class P\n"
    "  ";

  for(const char* method : {
    "fun f(s: S): NullablePointer[S] => NullablePointer(s)",
    "fun f(s: S): NullablePointer[S] => NullablePointer.create(s)",
    "fun f(): NullablePointer[S] => NullablePointer(S)",
    "fun f(s: S val): NullablePointer[S val] => NullablePointer(s)",
    "fun f(s: S iso): NullablePointer[S iso] => NullablePointer(consume s)",
    "fun f(s: S) => let make = NullablePointer~create(s); make()",
    "let s: S = S\n"
      "  fun f(): NullablePointer[this->S] => NullablePointer(s)",
    "let s: Alias = S\n"
      "  fun f(): NullablePointer[this->Alias] => NullablePointer(s)",
    // The builtin package of the tests doesn't have this one.
    "fun f(p: Pointer[S]): Array[S] => Array.from_cpointer(p, 1)",
    "fun f(p: Pointer[@{()} val]): Array[@{()} val] =>\n"
      "    Array.from_cpointer(p, 1)"})
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();

    if(strstr(method, "from_cpointer") != NULL)
      set_builtin(NULL);

    TEST_COMPILE((prelude + method).c_str());
  }

  const struct
  {
    const char* method;
    const char* error;
  } errors[] = {
    {"let k: K = K\n  fun f() => NullablePointer(k)",
      "the type argument to NullablePointer must be a struct"},
    {"fun f(k: K) => NullablePointer(k)",
      "the type argument to NullablePointer must be a struct"},
    {"fun f(s: S) => Box(s)", "a struct cannot be used as a type argument"},
    {"fun f(b: @{()} val) => Box(b)",
      "a bare type cannot be used as a type argument"}
  };

  for(const auto& e : errors)
  {
    SCOPED_TRACE(e.method);
    TearDown();
    SetUp();
    TEST_ERRORS_1((prelude + e.method).c_str(), e.error);
  }
}

// Two arguments can write one type in different ways: as a union of tuples, as
// a tuple with a union in it, or with aliases for any part. If the types are
// equal, they don't conflict.
TEST_F(TypeArgInferenceTest, EqualNestedTuplesWithAliasesDontConflict)
{
  static const struct { const char* a; const char* b; bool equal; } pairs[] =
  {
    {"(((W, U8), U8) | ((H, U8), U8))",
      "((((WF, U8), U8), U8) | (((HF, U8), U8), U8))", true},
    {"((W, U8) | (H, U8))", "(((WF | HF), U8), U8)", true},
    {"((W | H), U8)", "(((WF | HF), U8), U8)", true},
    {"(U8, (Pair[W] | Pair[H]))", "(U8, (((HF | WF), U8), U8))", true},
    {"((W, H) | (H, W))", "((W | H), ((WF | HF), U8))", true},

    // The result is still a union.
    {"((W | None | H), U8)", "((None | ((WF | HF), U8)), U8)", true},

    // A member that the join gives twice, an alias for one type, and two ways
    // to write one element.
    {"((W | H | ((WF | HF), U8)), U8)", "(((WF | HF), U8), U8)", true},
    {"(((N8, WF) | (U8, HF)), U8)", "((U8, (WF | HF)), U8)", true},
    {"((NW | NH), U8)", "((U8, (WF | HF)), U8)", true},
    {"((AW | AH), U8)", "((Array[(U8 | None)] val, (WF | HF)), U8)", true},

    // Two of the tuples can only be joined after another two.
    {"((Pair[Pair[W]] | ((Pair[H] | (H, N8)), U8) | "
      "(((W, N8) | Pair[H]), N8)), U8)",
      "((((((HF | WF), U8), U8), U8) | Pair[Pair[H]]), U8)", true},

    // A struct can't be in a union, so these stay two tuples.
    {"((SW | SH), U8)", "(((S[WF], U8) | (S[HF], U8)), U8)", true},
    {"((SW | SH), U8)", "((S[WF], U8), U8)", false},

    // One of the types is missing in the other argument.
    {"((W | H), U8)", "((WF, U8), U8)", false},
    {"((W, U8) | (H, U8))", "((H, U8) | (H, U8))", false},

    // Another element, and another number of tuples around it.
    {"((W | H), U8)", "(((WF | HF), U16), U8)", false},
    {"((W | H), U8)", "((((WF | HF), U8), U8), U8)", false},

    // A viewpoint of a recursive alias beside them.
    {"((V | W | H), U8)", "((V | ((WF | HF), U8)), U8)", true},

    // A recursive alias only agrees with itself.
    {"((R1 | R2), U8)", "((S1 | S2), U8)", false},
    {"(R1, (W | H))", "(R1, ((WF | HF), U8))", true}
  };

  for(const auto& p : pairs)
  {
    for(bool swap : {false, true})
    {
      std::string src =
        "interface val WF\n"
        "  fun area(width: U32, height: U32): U32\n"
        "interface val HF\n"
        "  fun area(height: U32, width: U32): U32\n"
        "type W is (WF, U8)\n"
        "type H is (HF, U8)\n"
        "type Pair[X] is (X, U8)\n"
        "struct S[X: Any val]\n"
        "type SW is (S[WF], U8)\n"
        "type SH is (S[HF], U8)\n"
        "type N8 is U8\n"
        "type NW is (N8, WF)\n"
        "type NH is (U8, HF)\n"
        "type AW is (Array[(U8 | None)] val, WF)\n"
        "type AH is (Array[(None | U8)] val, HF)\n"
        "type R is (Array[R] | None)\n"
        "type V is box->R\n"
        "type R1 is (WF, (Array[(R1 | R2)] val | None))\n"
        "type R2 is (HF, (Array[(R1 | R2)] val | None))\n"
        "type S1 is (WF, (Array[(S1 | S2)] val | None))\n"
        "type S2 is (HF, (Array[(S1 | S2)] val | None))\n"
        "primitive P\n"
        "  fun same[N](a: N, b: N) => None\n"
        "  fun inside[N](a: (N, U8), b: Array[N]) => None\n"
        "  fun f(x: " + std::string(swap ? p.b : p.a) + ", y: " +
          (swap ? p.a : p.b) + ") =>\n"
        "    same(x, y)\n"
        "  fun g(x: (" + (swap ? p.b : p.a) + ", U8), y: Array[" +
          (swap ? p.a : p.b) + "]) =>\n"
        "    inside(x, y)\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(p.equal)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errs[] = {
          "the arguments give conflicting types for type parameter 'N'",
          "the arguments give conflicting types for type parameter 'N'", NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      }
    }
  }
}

// Each alias has the one below it twice. Written out, A30 has about two billion
// tuples.
TEST_F(TypeArgInferenceTest, EqualNestedTuplesInBoundedTime)
{
  std::string src =
    "interface val WF\n"
    "  fun area(width: U32, height: U32): U32\n"
    "interface val HF\n"
    "  fun area(height: U32, width: U32): U32\n"
    "type A0 is (WF, U8)\n"
    "type B0 is (HF, U8)\n"
    "type C0 is ((WF | HF), U8)\n"
    "type D0 is ((WF | HF), WF)\n"
    "type E0 is (HF, HF)\n"
    "type F0 is (WF, HF)\n"
    "type G0 is (HF, WF)\n";

  for(int i = 1; i <= 30; i++)
  {
    for(const char* name : {"A", "B", "C", "D", "E", "F", "G"})
    {
      std::string below = name + std::to_string(i - 1);
      src += "type " + (name + std::to_string(i)) + " is (" + below + ", " +
        below + ")\n";
    }
  }

  src +=
    "primitive P\n"
    "  fun same[N](a: N, b: N) => None\n"
    "  fun f(x: (A30 | B30), y: C30) => same(x, y)\n"
    "  fun g(x: (D30 | E30), y: (F30 | G30)) => same(x, y)\n"
    "  fun h(x: (A30 | B30), y: (C30 | A30)) => same(x, y)\n";

  DO(test_compile(src.c_str(), "expr"));
}

// The members of the second union are in the other order, so nearly every pair
// that is compared differs. In the second function, each member also has tuples
// that could be joined with others.
TEST_F(TypeArgInferenceTest, LargeUnionsInAnotherOrder)
{
  std::string src =
    "interface val WF\n"
    "  fun area(width: U32, height: U32): U32\n"
    "interface val HF\n"
    "  fun area(height: U32, width: U32): U32\n"
    "type W is (WF, U8)\n"
    "type H is (HF, U8)\n";
  std::string arrays[2];
  std::string tuples[2];

  for(int i = 0; i < 80; i++)
  {
    std::string p = "P" + std::to_string(i);
    std::string sep = (i > 0) ? " | " : "";
    src += "primitive " + p + "\n";
    arrays[0] += sep + "Array[(" + p + " | None)] val";
    arrays[1] = "Array[(None | " + p + ")] val" + sep + arrays[1];
    tuples[0] += sep + "((W | H | (" + p + ", U8)), U16)";
    tuples[1] = "((((WF | HF), U8) | (" + p + ", U8)), U16)" + sep + tuples[1];
  }

  src +=
    "primitive P\n"
    "  fun same[N](a: Array[N] val, b: Array[N] val) => None\n"
    "  fun f(x: Array[(" + arrays[0] + ")] val, y: Array[(" + arrays[1] +
      ")] val) => same(x, y)\n"
    "  fun g(x: Array[(" + tuples[0] + ")] val, y: Array[(" + tuples[1] +
      ")] val) => same(x, y)\n";

  DO(test_compile(src.c_str(), "expr"));
}

// The viewpoint of a recursive alias leads from the union back to itself.
TEST_F(TypeArgInferenceTest, EqualTuplesBesideAViewpointOfTheirRecursiveAlias)
{
  const char* prelude =
    "interface val WF\n"
    "  fun area(width: U32, height: U32): U32\n"
    "interface val HF\n"
    "  fun area(height: U32, width: U32): U32\n"
    "type W is (WF, U8)\n"
    "type H is (HF, U8)\n"
    "type R is Array[(box->R | W | H)]\n"
    "type S is Array[(box->S | W | H)]\n"
    "type Q is (Array[(box->Q | W | H)] | None)\n"
    "primitive P\n"
    "  fun same[N](a: N, b: N) => None\n";

  const char* methods[] =
  {
    "  fun f(x: ((box->R | W | H), U8), y: ((box->S | W | H), U8)) =>\n"
    "    same(x, y)\n",
    "  fun f(x: ((box->Q | W | H), U8), y: ((box->Q | H | W), U8)) =>\n"
    "    same(x, y)\n",
    "  fun f(x: ((box->Q | W | H), (U8 | None)),\n"
    "    y: ((box->Q | W | H), (None | U8)))\n"
    "  =>\n"
    "    same(x, y)\n",
    "  fun f(x: ((box->R | W | H), U8),\n"
    "    y: ((box->S | ((WF | HF), U8)), U8))\n"
    "  =>\n"
    "    same(x, y)\n"
  };

  for(const char* m : methods)
  {
    std::string src = std::string(prelude) + m;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(TypeArgInferenceTest, EqualTuplesBesideARecursiveAlias)
{
  // Joining W and H doesn't open R, so each type still has R as it is written.
  const char* tests[][2] =
  {
    {"x: (W | H | R), y: (C | R)", NULL},
    {"x: Array[(W | H | R)], y: Array[(C | R)]", NULL},
    {"x: Array[(R | H | W)], y: Array[(C | R)]", NULL},
    {"x: {(U16): (W | H | R)} val, y: {(U16): (C | R)} val", NULL},
    {"x: {((W | H | R)): U8} val, y: {((R | C)): U8} val", NULL},
    {"x: ({(U16): (W | H | R)} val, U8), y: ({(U16): (C | R)} val, U8)", NULL},
    // R isn't the same type as what it names.
    {"x: (W | H | R), y: (C | Array[R] | None)",
      "the arguments give conflicting types for type parameter 'N'"}
  };

  for(auto test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(
      "interface val WF\n"
      "  fun area(width: U32, height: U32): U32\n"
      "interface val HF\n"
      "  fun area(height: U32, width: U32): U32\n"
      "type W is (WF, U8)\n"
      "type H is (HF, U8)\n"
      "type C is ((WF | HF), U8)\n"
      "type R is (Array[R] | None)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive P\n"
      "  fun same[N](a: N, b: N) => None\n"
      "  fun f(") + test[0] + ") => same(x, y)\n";
    SCOPED_TRACE(src);

    if(test[1] == NULL)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), test[1]);
  }
}

TEST_F(TypeArgInferenceTest, EqualTuplesInAGenericLambdaType)
{
  // Each alias has the one below it twice, and all of them name T.
  std::string src =
    "interface val WF\n"
    "  fun area(width: U32, height: U32): U32\n"
    "interface val HF\n"
    "  fun area(height: U32, width: U32): U32\n"
    "type A0[T] is (WF, T)\n"
    "type B0[T] is (HF, T)\n";

  for(int i = 1; i <= 25; i++)
  {
    for(const char* name : {"A", "B"})
    {
      std::string below = name + std::to_string(i - 1) + "[T]";
      src += "type " + (name + std::to_string(i)) + "[T] is (" + below + ", " +
        below + ")\n";
    }
  }

  src +=
    "primitive P\n"
    "  fun same[N](a: N, b: N) => None\n";
  std::string equal = src +
    "  fun f(x: {[T: Any val]((A25[T] | B25[T]))} val,\n"
    "    y: {[T: Any val]((B25[T] | A25[T]))} val)\n"
    "  =>\n"
    "    same(x, y)\n"
    "  fun g(x: {[T: Any val](((A0[T] | B0[T]), T))} val,\n"
    "    y: {[T: Any val]((((WF | HF), T), T))} val)\n"
    "  =>\n"
    "    same(x, y)\n";
  DO(test_compile(equal.c_str(), "expr"));

  // T and V are in other places.
  TearDown();
  SetUp();
  std::string different = src +
    "  fun f(x: {[T: Any val, V: Any val](((A0[T] | B0[T]), V))} val,\n"
    "    y: {[T: Any val, V: Any val]((((WF | HF), V), T))} val)\n"
    "  =>\n"
    "    same(x, y)\n";
  TEST_ERRORS_1(different.c_str(),
    "the arguments give conflicting types for type parameter 'N'");
}

// The two tuples join only if T is an I1. The same aliases with the T of another
// lambda type have to be joined on their own.
TEST_F(TypeArgInferenceTest, EqualTuplesInLambdaTypesWithOtherConstraints)
{
  std::string src =
    "interface val WF\n"
    "  fun area(width: U32, height: U32): U32\n"
    "interface val HF\n"
    "  fun area(height: U32, width: U32): U32\n"
    "interface val I1\n"
    "  fun one(): U8\n"
    "type X[T: Any val] is (T | I1)\n"
    "type M1[T: Any val] is (WF, X[T], I1, (U8 | None))\n"
    "type K1[T: Any val] is (HF, I1, X[T], (U8 | None))\n"
    "type M2[T: Any val] is (WF, X[T], I1, (None | U8))\n"
    "type K2[T: Any val] is (HF, I1, X[T], (None | U8))\n"
    "primitive P\n"
    "  fun same[N](a: N, b: N) => None\n";

  // Where the compiler puts a type parameter in memory depends on how many
  // there are, so try some numbers.
  for(int n = 0; n < 60; n++)
  {
    std::string params[2];

    for(int i = 0; i < 6; i++)
    {
      std::string lambda = "{[";

      for(int z = 0; z < ((n + (i * 3)) % 5); z++)
        lambda += "Z" + std::to_string(z) + ": Any val, ";

      lambda += std::string("T: ") + ((((n >> (i % 6)) & 1) != 0) ? "I1" :
        "Any val") + "](";
      std::string rest;

      for(int u = 0; u < ((n * (i + 1)) % 7); u++)
        rest += ", U8";

      for(int side = 0; side < 2; side++)
      {
        std::string type = (side == 0) ? "((K2[T] | M2[T]), U8)" :
          "((M1[T] | K1[T]), U8)";
        params[side] += ((i > 0) ? ", " : "") + lambda + type + rest + "): " +
          type + "} val";
      }
    }

    src += "  fun f" + std::to_string(n) + "(x: (" + params[0] + "), y: (" +
      params[1] + ")) => same(x, y)\n";
  }

  DO(test_compile(src.c_str(), "expr"));
}

// If the parameter can give a type argument, the literals in an iftype argument
// take their types from the other branches, if all of them can. Otherwise each
// one takes the type that the parameter allows in its branch, and then one from
// the other branches.
TEST_F(TypeArgInferenceTest, IftypeArgumentLiteralsAndDefaults)
{
  const struct
  {
    const char* src;
    const char* error;
  } rows[] =
  {
    // Issue #9195: outside of its branch `a` is an `A`, so the default fits.
    {"class C[A: (U8 | String)]\n"
      "  fun f[X: Any val = U64](x: (X | A)) => None\n"
      "  fun g(a: A) =>\n"
      "    f(iftype A <: U8 then a else 250 + 10 end)", NULL},

    // Issue #9196: the literals of an inner iftype.
    {"class C[A: (U8 | String)]\n"
      "  fun f[X: Any val = (U64 | A)](x: X) => None\n"
      "  fun g(a: A) =>\n"
      "    f(iftype A <: (U8 | String) then\n"
      "      iftype A <: U8 then a else 250 + 10 end else 256 end)", NULL},
    {"class C[A: Any val]\n"
      "  fun f[X: Any val](x: X) => None\n"
      "  fun g() =>\n"
      "    f(iftype A <: U8 then U8(0) else\n"
      "      iftype A <: String then 300 else U16(1) end end)", NULL},

    // A type parameter of a class, of a constructor, and a partial application.
    {"class val W[X: Any val = String]\n"
      "  new val create(x: X) => None\n"
      "class C[A: Any val]\n"
      "  fun g() =>\n"
      "    W(iftype A <: U8 then U8(0) else\n"
      "      iftype A <: String then 300 else U16(1) end end)", NULL},
    {"class val Z\n"
      "  new val create[X: Any val](x: X) => None\n"
      "class C[A: Any val]\n"
      "  fun g() =>\n"
      "    Z.create(iftype A <: U8 then U8(0) else\n"
      "      iftype A <: String then 300 else U16(1) end end)", NULL},
    {"class C[A: Any val]\n"
      "  fun f[X: Any val](x: X) => None\n"
      "  fun g() =>\n"
      "    this~f(iftype A <: U8 then U8(0) else\n"
      "      iftype A <: String then 300 else U16(1) end end)", NULL},

    // The other branches decide, because the default allows both types.
    {"class C[A: (U8 | U16)]\n"
      "  fun f[X: Any val = (U8 | U16)](x: X) => None\n"
      "  fun g() =>\n"
      "    f(iftype A <: (U8 | U16) then\n"
      "      iftype A <: U16 then 250 + 10 else U8(0) end else 256 end)",
      "Literal value is out of range for type (U8)"},

    // A tuple isn't checked branch by branch.
    {"class C[A: (U8 | String)]\n"
      "  fun f[X: Any val, Y: Any val = U16](x: (X, (Y | A))) => None\n"
      "  fun g(a: A) =>\n"
      "    f(iftype A <: U8 then (\"s\", a) else (\"s\", 1) end)",
      "argument not assignable to parameter"}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(row.src);
    check_default_row(row.src, row.error);
  }
}

TEST_F(TypeArgInferenceTest, IftypeArgumentWaitsForTypeArgument)
{
  // Only[A] is valid only where the condition holds, so the iftype has no type
  // before the call has a type argument for X.
  const char* prelude =
    "interface val Small\n"
    "  fun small() => None\n"
    "class val Only[T: Small]\n"
    "  new val create() => None\n"
    "class val Fits[T: Small]\n"
    "  new val create() => None\n"
    "  fun small() => None\n"
    "interface val Tiny\n"
    "  fun tiny() => None\n"
    "class val OnlyTiny[T: Tiny]\n"
    "  new val create() => None\n"
    "class val W[X: Any val]\n"
    "  new val create(x: X, y: X) => None\n"
    "primitive M1\n"
    "  fun f[X: Any val = Any val](x: X) => None\n"
    "  fun two[X: Any val](x: X, y: X) => None\n"
    "primitive M2\n"
    "  fun f[X: Any val = Any val](x: X) => None\n"
    "  fun two[X: Any val](x: X, y: X) => None\n"
    "trait val T1\n"
    "  fun t[X: Any val = Any val](x: X) => None\n"
    "trait val T2\n"
    "  fun t[X: Any val = Any val](x: X) => None\n"
    "class C[A: Any val]\n";

  const struct { const char* method; const char* call; const char* error; }
    rows[] =
  {
    // The default gives X, and each branch fits it.
    {"fun f[X: Any val = Any val](x: X) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end)",
      NULL},

    // X is the default, not a type that joins the branches.
    {"fun f[X: Any val = Any val](x: X): Array[X] => Array[X]",
      "let r: Array[Any val] = f(iftype A <: Small then Only[A] else U8(0) "
      "end)",
      NULL},

    // Two arguments wait, a branch jumps away, or a branch is a tuple with a
    // literal in it.
    {"fun f[X: Any val = Any val](x: X, y: X) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end, iftype A <: Small "
      "then Only[A] else U8(0) end)",
      NULL},
    {"fun f[X: Any val = Any val](x: X) => None",
      "f(iftype A <: Small then Only[A] else return end)",
      NULL},
    {"fun f[X = (Any val, U8)](x: X) => None",
      "f(iftype A <: Small then (Only[A], 1) else (U8(0), 2) end)",
      NULL},

    // A literal in another branch takes its type from its siblings.
    {"fun f[X: Any val = Any val](x: X, y: X) => None",
      "f(iftype A <: Small then Only[A] elseif A <: U8 then 1 else U8(0) "
      "end, U8(0))",
      NULL},
    {"fun f[X: Any val = Any val](x: X) => None",
      "f(iftype A <: Small then Only[A] elseif A <: U8 then 300 else U8(0) "
      "end)",
      "Literal value is out of range for type (U8)"},

    // Another argument gives X, before or after the iftype.
    {"fun f[X: Any val](x: X, y: X) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end, v)",
      NULL},
    {"fun f[X: Any val](x: X, y: X) => None",
      "f(v, iftype A <: Small then Only[A] else U8(0) end)",
      NULL},

    // A branch doesn't fit the type that X gets.
    {"fun f[X: Any val](x: X, y: X) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end, U8(1))",
      "argument not assignable to parameter"},
    {"fun f[X: Any val = U8](x: X) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end)",
      "argument not assignable to parameter"},

    // Nothing gives X.
    {"fun f[X: Any val](x: X) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end)",
      "could not infer the type arguments of 'f' from this call's arguments"},

    // X is only a part of the parameter's type.
    {"fun f[X: Any val = Any val](x: (X | None)) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end)",
      NULL},

    // One branch fits the part of the parameter's type that doesn't name X, and
    // another one waits.
    {"fun f[X: Any val = Any val](x: (X | Small)) => None",
      "f(iftype A <: Small then Fits[A] elseif A <: Tiny then OnlyTiny[A] "
      "else U8(0) end)",
      NULL},

    // The type of the other parameter has X in it.
    {"fun f[X: Any val](x: X, y: Array[X]) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end, Array[Any val])",
      NULL},
    {"fun f[X: Any val](x: X, y: Array[X]) => None",
      "f(iftype A <: Small then Only[A] else U8(0) end, Array[U8])",
      "argument not assignable to parameter"},

    // A constructor, and a receiver that is a union or an intersection.
    {"fun f(x: W[Any val]) => None",
      "f(W(iftype A <: Small then Only[A] else U8(0) end, v))", NULL},
    {"fun f(x: Any val) => None",
      "f(W(iftype A <: Small then Only[A] else U8(0) end, U8(1)))",
      "argument not assignable to parameter"},
    {"fun f(m: (M1 | M2)) => None",
      "(if true then M1 else M2 end).f("
      "iftype A <: Small then Only[A] else U8(0) end)", NULL},

    {"fun f(m: (M1 | M2)) => None",
      "(if true then M1 else M2 end).two(iftype A <: Small then Only[A] else "
      "U8(0) end, U8(1))",
      "argument not assignable to parameter"},
    {"fun f(m: (T1 & T2)) => m.t(iftype A <: Small then Only[A] else U8(0) "
      "end)",
      "None",
      NULL},

    // The iftype is in a branch of another one, or at the end of a sequence.
    // The whole argument waits then too.
    {"fun f[X: Any val](x: X) => None",
      "f(iftype A <: String then U8(1) else iftype A <: Small then Only[A] "
      "else U8(0) end end)",
      "could not infer the type arguments of 'f' from this call's arguments"},
    {"fun f[X: Any val](x: X) => None",
      "f((None; iftype A <: Small then Only[A] else U8(0) end))",
      "could not infer the type arguments of 'f' from this call's arguments"},
    {"fun f[X: Any val = Any val](x: X) => None",
      "f(iftype A <: String then U8(1) else iftype A <: Small then Only[A] "
      "else U8(0) end end)",
      NULL},
    {"fun f[X: Any val = Any val](x: X) => None",
      "f((None; iftype A <: Small then Only[A] else U8(0) end))",
      NULL},

    // A named argument and a partial application.
    {"fun f[X: Any val = Any val](x: X) => None",
      "f(where x = iftype A <: Small then Only[A] else U8(0) end)",
      NULL},
    {"fun f[X: Any val = Any val](x: X) => None",
      "this~f(iftype A <: Small then Only[A] else U8(0) end)",
      NULL},

    // An argument doesn't wait for an iftype in an if, a tuple or a recover.
    {"fun f[X: Any val = Any val](x: X) => None",
      "f(recover val iftype A <: Small then Only[A] else U8(0) end end)",
      "this value is used outside the iftype"},
    {"fun f[X: Any val = Any val](x: X) => None",
      "f(if true then iftype A <: Small then Only[A] else U8(0) end else "
      "U8(1) end)",
      "this value is used outside the iftype"},
    {"fun f[X: Any val = Any val](x: X) => None",
      "f((iftype A <: Small then Only[A] else U8(0) end, U8(1)))",
      "this value is used outside the iftype"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(prelude) + "  " + row.method +
      "\n  fun g(v: Any val) =>\n    " + row.call;
    SCOPED_TRACE(src);
    check_default_row(src, row.error);
  }
}

TEST_F(TypeArgInferenceTest, IftypeArgumentWithDeclaredTypeIsEvidence)
{
  // Marker is the part of the parameter's type that doesn't name X. Only[A]
  // fits it, so the iftype has a type, such as (Marker | Array[U8]). That rules
  // out the default of X.
  const char* prelude =
    "interface val Small\n"
    "  fun small() => None\n"
    "interface val Marker\n"
    "  fun mark() => None\n"
    "class val Only[T: Small]\n"
    "  new val create() => None\n"
    "  fun mark() => None\n"
    "primitive M1\n"
    "  fun f[X: Any val = Any val](x: (Array[X] | Marker), y: X) => None\n"
    "primitive M2\n"
    "  fun f[X: Any val = Any val](x: (Array[X] | Marker), y: X) => None\n"
    "class W[X: Any val = Any val]\n"
    "  new create(x: (Array[X] | Marker), y: X) => None\n"
    "primitive L\n"
    "  fun f[X: Any val = Any val](x: (X | Marker), y: X) => None\n"
    "class C[A: Any val]\n"
    "  fun g(r: Array[U8], m: (M1 | M2)) =>\n    ";

  const char* calls[] =
  {
    "M1.f(iftype A <: Small then Only[A] else r end, U8(1))",
    "m.f(iftype A <: Small then Only[A] else r end, U8(1))",
    "W(iftype A <: Small then Only[A] else r end, U8(1))",
    "M1~f(iftype A <: Small then Only[A] else r end, U8(1))",
    "L.f(iftype A <: Small then Only[A] else 3 end, U8(1))"
  };

  for(const char* call : calls)
  {
    SCOPED_TRACE(call);
    check_default_row(std::string(prelude) + call, NULL);
  }
}

// Whether a U8 is a Nested[None] has no answer, because comparing their methods
// never ends. The same goes for an E and a Nested[None], a V tag and an
// NT[None], a V iso and an NTIso[None], a CV ref and an NR[None], and a CV val
// and an NV[None].
static const char* const undecided_types =
  "interface val Nested[T: Any #any]\n"
  "  fun add(y: U8): Nested[Nested[T]]\n"
  "interface tag NT[T: Any #any]\n"
  "  fun tag go(y: U8): NT[NT[T]]\n"
  "interface iso NTIso[T: Any #any]\n"
  "  fun tag go(y: U8): NT[NT[T]]\n"
  "interface ref NR[T: Any #any]\n"
  "  fun ref back(y: U8): NR[NR[T]]\n"
  "interface val NV[T: Any #any]\n"
  "  fun box go(y: U8): NV[NV[T]]\n"
  "class V\n"
  "  new iso create() => None\n"
  "  fun tag go(y: U8): V tag => this\n"
  "class CV\n"
  "  new create() => None\n"
  "  fun ref back(y: U8): CV => this\n"
  "  fun box go(y: U8): CV val => recover CV end\n"
  "interface val Eats[T: Any val]\n"
  "  fun eat(a: T): None\n"
  "primitive EatsE\n"
  "  fun eat(a: E): None => None\n"
  "primitive EatsAny\n"
  "  fun eat(a: Any val): None => None\n"
  "primitive E\n"
  "  fun add(y: U8): E => E\n"
  "  fun eat(a: String): None => None\n";

TEST_F(TypeArgInferenceTest, UndecidedCheck)
{
  const char* prelude =
    "class W[X: Any val = Nested[None]]\n"
    "  new create(x: X) => None\n"
    "interface tag Makes[T: Any #any]\n"
    "  new tag create()\n"
    "  fun tag go(y: U8): Makes[Makes[T]]\n"
    "interface tag Abstract\n"
    "  new tag create()\n"
    "  fun tag go(y: U8): Abstract\n"
    "class Made is Makes[None]\n"
    "  new tag create() => None\n"
    "  fun tag go(y: U8): (Abstract & Makes[Makes[None]]) => go(y)\n"
    "interface val EatsE2[T: Any #any]\n"
    "  fun mul(y: U8): EatsE2[EatsE2[T]]\n"
    "  fun eat(a: E): None\n"
    "primitive MayEatE2\n"
    "  fun mul(y: U8): MayEatE2 => MayEatE2\n"
    "  fun eat(a: E): None => None\n"
    "class K[A: V #any]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "primitive P\n";

  // `info` is the part of the error that names two types: the type argument if
  // the check without an answer passes, and the one if it fails.
  const struct { const char* method; const char* call; const char* info;
    const char* error; } rows[] =
  {
    {"fun f[X: Any val = Nested[None]](x: X) => None", "f(u)",
      "use Nested[None val] val or U8 val for 'X'", NULL},
    {"fun f[X: Any val = (Nested[None] | String)](x: X) => None", "f(u)",
      "use (Nested[None val] val | String val) or U8 val for 'X'", NULL},
    {"fun f[X: Any val = Nested[None]](x: X, y: X) => None", "f(u, u)",
      "use Nested[None val] val or U8 val for 'X'", NULL},
    {"fun f[X: Any val = Nested[None]](x: X) => None",
      "f(if true then u else U8(2) end)",
      "use Nested[None val] val or U8 val for 'X'", NULL},
    {"fun f[X: Any val = Nested[None]](x: X) => None",
      "f(if true then u else 2 end)",
      "use Nested[None val] val or U8 val for 'X'", NULL},
    {"fun f[X: Any val = Nested[None]](x: (X, U8)) => None", "f((u, u))",
      "use Nested[None val] val or U8 val for 'X'", NULL},
    {"fun f[X: Any val = Nested[None]](x: X) => None", "this~f(u)",
      "use Nested[None val] val or U8 val for 'X'", NULL},
    {"fun f(w: W) => None", "W(u)",
      "use Nested[None val] val or U8 val for 'X'", NULL},

    // The default names another type parameter.
    {"fun f[X: Any val, Y: Any val = Nested[X]](x: X, y: Y) => None",
      "f(None, u)", "use Nested[None val] val or U8 val for 'Y'", NULL},

    // Written type arguments, and an argument that fits for certain.
    {"fun f[X: Any val = Nested[None]](x: X) => None", "f[U8](u)", NULL, NULL},
    {"fun f[X: Any val = Nested[None]](x: X) => None", "f[Nested[None]](u)",
      NULL, "argument not assignable to parameter"},
    {"fun f[X: Any val = (Nested[None] | String)](x: X): Array[X] => [x]",
      "let a: Array[(Nested[None] | String)] = f(\"s\")", NULL, NULL},

    // Something else rules out the default: the argument, another argument
    // before or after it, the constraint, or an argument with a literal.
    {"fun f[X: Any val = Nested[None]](x: X): X => x",
      "let s: String = f(\"s\")", NULL, NULL},
    {"fun f[X: Any val = Nested[None]](x: X, y: Array[X]): X => x",
      "let r: U8 = f(u, Array[U8])", NULL, NULL},
    {"fun f[X: Any val = Nested[None]](x: Array[X], y: X): X => y",
      "let r: U8 = f(Array[U8], u)", NULL, NULL},
    {"fun f[X: U8 = Nested[None]](x: X): X => x", "let r: U8 = f(u)", NULL,
      NULL},
    {"fun f[X: Any val = Nested[None]](x: X, y: (Array[X], U8)): X => x",
      "let r: U8 = f(u, (Array[U8], 1))", NULL, NULL},

    // The default may be outside the constraint.
    {"fun f[X: (Nested[None] | String) = (U8 | String)](x: X) => None",
      "f(\"s\")", "use (U8 val | String val) or String val for 'X'", NULL},

    // Y isn't valid, whatever X is.
    {"fun f[X: Any val = Nested[None], Y: String](x: X, y: Y) => None",
      "f(u, u)", NULL, "type argument is outside its constraint"},

    // Whether the default is inside the constraint has no answer. But the
    // constraint needs a concrete type, and the default isn't one.
    {"fun f[X: Makes[None] = Abstract](x: X): X => x",
      "let r: Made tag = f(Made)", NULL, NULL},

    // The default of X rules out the default of A, but the argument with the
    // literal then rules out the default of X.
    {"fun f[A: Eats[X] = (EatsE | EatsAny), X: Any val = Nested[None]]"
      "(a: A, x: X, y: (Array[X], U8)) => None",
      "f(EatsE, E, (Array[E], 1))",
      "use EatsE val or (EatsE val | EatsAny val) for 'A'", NULL},

    // Whether each argument fits its default has no answer. A gets its default
    // only if the first argument fits it and the second one doesn't.
    {"fun f[A: Eats[X] = EatsE2[None], X: Any val = Nested[None]]"
      "(a: A, x: X, y: (Array[X], U8)) => None",
      "f(MayEatE2, E, (Array[E], 1))",
      "use EatsE2[None val] val or MayEatE2 val for 'A'", NULL},

    // If the value next to the literal doesn't fit the default of X, that rules
    // out the default of A.
    {"fun f[A: Any val = (String | None), "
      "X: Any val = (Nested[None] | Eats[A])](a: A, y: (X, U8)): A => a",
      "f(\"s\", (E, 1))",
      "use (String val | None val) or String val for 'A'", NULL},

    // A V iso^ fits the default as a V iso. Its alias, a V tag, only fits if
    // it's an NT[None].
    {"fun f[X: Any #any = (NT[None] | V iso)](x: X) => None", "f(V)",
      "use (NT[None val] tag | V iso) or V iso for 'X'", NULL},
    {"fun f[X: Any #any = (NT[None] | V iso)](x: X) => None", "f[V iso](V)",
      NULL, NULL},
    {"fun f[X: Any #any = (NT[None] | V iso)](x: X) => None",
      "f[(NT[None] | V iso)](V)", NULL, NULL},

    // The argument has the type of the default.
    {"fun f[X: Any #any = (NT[None] | V iso)](x: X) => None",
      "let w: (NT[None] | V iso) = V\n    f(consume w)", NULL, NULL},

    // A V iso is outside the constraint, so the default stays.
    {"fun f[X: Any #share = (NT[None] | V val)](x: X): X => x",
      "let r: (NT[None] | V val) = f(V)", NULL, NULL},

    // A V iso may be inside the constraint.
    {"fun f[X: (NTIso[None] | V val) = V val](x: X) => None", "f(V)",
      "use V iso or V val for 'X'", NULL},

    // A recovered CV fits the default, but a CV ref may be inside the
    // constraint.
    {"fun f[X: (NR[None] | CV val) = CV val](x: X) => None", "f(CV)",
      "use CV ref or CV val for 'X'", NULL},

    // The default may be outside the constraint, and a recovered CV fits it.
    {"fun f[X: (NV[None] | CV tag) = CV val](x: X) => None", "f(CV)",
      "use CV val or CV tag for 'X'", NULL},

    // Whether the default of Y is inside its constraint has no answer. If it
    // is, the call keeps the default of X.
    {"fun f[X: Any #share = CV val, Y: (Nested[None] | String) = U8](x: X) =>"
      " None", "f(CV)", "use CV val or CV tag for 'X'", NULL},

    // The argument has a name.
    {"fun f[X: Any val = Nested[None]](x: X) => None", "f(where x = E)",
      "use Nested[None val] val or E val for 'X'", NULL},

    // The default of X stays. Only Y depends on the check.
    {"fun f[X: Any #share = CV val, Y: (NR[None] | CV box)](x: X, y: Y) =>"
      " None", "f(CV, CV)", "use CV ref or CV box for 'Y'", NULL},

    // A recovered CV may fit the default.
    {"fun f[X: Any #share = NV[None]](x: X) => None", "f(CV)",
      "use NV[None val] val or CV tag for 'X'", NULL},

    // There is no default. If a CV ref is outside the constraint, X is a
    // CV box.
    {"fun f[X: (NR[None] | CV box)](x: X) => None", "f(CV)",
      "use CV ref or CV box for 'X'", NULL},

    // The same for the bound of a viewpoint.
    {"fun f[X: (NT[None] | String tag)](x: X) => None\n"
      "  fun h[A: V #any](k: K[A] box) => f(k.a)", "None",
      "use A tag or box->A #any for 'X'", NULL},

    // Y is outside its constraint, but that's no error in a branch that never
    // runs. X still depends on the check.
    {"fun f[X: Any val = Nested[None], Y: Array[String]](x: X, y: Y) => None\n"
      "  fun h[T: U8](t: Array[T]) => iftype T <: String then f(E, t) end",
      "None", "use Nested[None val] val or E val for 'X'", NULL},

    // The error for the argument comes first.
    {"fun f[X: Any val = Nested[None]](x: X, y: U8) => None", "f(u, return)",
      NULL, "an argument can't be an expression that jumps away with no value"},
    {"fun f[X: Any val = Nested[None]](x: X, y: X) => None",
      "f(u, None.foo())", NULL, "couldn't find 'foo' in 'None'"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) + prelude + "  " +
      row.method + "\n  fun g(u: U8) =>\n    " + row.call;
    SCOPED_TRACE(src);

    if(row.info == NULL)
    {
      DO(check_default_row(src, row.error));
      continue;
    }

    std::string error = "could not infer the type arguments of '";
    error += (row.call[0] == 'W') ? "W" : "f";
    error += "' from this call's arguments";
    std::string info = std::string("ponyc can't tell whether to ") + row.info;
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr", error.c_str(),
      info.c_str()));
  }
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_Reason)
{
  const char* error =
    "could not infer the type arguments of 'f' from this call's arguments";

  const struct { const char* method; const char* call; const char* info; }
    rows[] =
  {
    {"fun f[X: Any val = Nested[None]](x: X) => None", "f(E)",
      "E val is not a subtype of Nested["},
    {"fun f[X: Any #any = (NT[None] | V iso)](x: X) => None", "f(V)",
      "V tag is not a subtype of NT["},
    {"fun f[X: (NTIso[None] | V val) = V val](x: X) => None", "f(V)",
      "ponyc can't tell whether V iso is inside the constraint of 'X'"},

    // Only an ephemeral V iso can be an NTIso[None].
    {"fun f[X: (NTIso[None] | V val) = NTIso[None]](x: X) => None", "f(V)",
      "ponyc can't tell whether V iso^ is a subtype of NTIso[None val] iso"},

    // Another argument decides X.
    {"fun f[X: Any val = Nested[None], Y: Any val = Nested[String]]"
      "(x: X, xs: Array[X], y: Y) => None", "f(E, Array[E], E)",
      "ponyc can't tell whether E val is a subtype of Nested[String val] val"},

    // If an E isn't a Nested[None], only the union accepts both arguments.
    {"fun f[X: Any val](x: X, y: X) => None\n"
      "  fun h(n: Nested[None], m: (E | Nested[None])) => f(n, m)", "None",
      "ponyc can't tell whether (E val | Nested[None val] val) is a subtype of "
      "Nested[None val] val"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) + "primitive P\n  " +
      row.method + "\n  fun g() =>\n    " + row.call;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr", error, row.info));
    DO(check_frame_contains(0, "comparing their methods never ends"));
  }
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_ReceiverWithMembers)
{
  const char* undecided =
    "could not infer the type arguments of 'f' from this call's arguments";

  const struct { const char* a; const char* b; const char* receiver;
    const char* call; const char* error; } rows[] =
  {
    // Without an answer for A, the type arguments from B don't count either.
    {"[X: Any val = Nested[None]]", "[X: Any val = Any val]", "(A & B)", "f(u)",
      undecided},
    {"[X: Any val = Nested[None]]", "[X: Any val = Any val]", "(B & A)", "f(u)",
      undecided},
    {"[X: Any val = Nested[None]]", "[X: Any val = Any val]", "(A | B)", "f(u)",
      undecided},
    {"[X: Any val = Nested[None]]", "[X: Any val = Any val]", "(B | A)", "f(u)",
      undecided},

    // A default may be outside its constraint, and the call has no argument.
    {"[X: (Nested[None] | String) = U8]", "[X: Any val = U8]", "(A & B)",
      "none()", "type argument is outside its constraint"},
    {"[X: (Nested[None] | String) = U8]", "[X: Any val = U8]", "(B & A)",
      "none()", "type argument is outside its constraint"},

    // A doesn't count, because a U8 is outside its constraint.
    {"[X: String = Nested[None]]", "[X: Any val]", "(A & B)", "f(u)", NULL},
    {"[X: String = Nested[None]]", "[X: Any val]", "(B & A)", "f(u)", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "interface val A\n  fun f" + row.a + "(x: X): None\n"
      "  fun none" + row.a + "(): None\n"
      "  fun only_a(): None\n"
      "interface val B\n  fun f" + row.b + "(x: X): None\n"
      "  fun none" + row.b + "(): None\n"
      "  fun only_b(): None\n"
      "primitive P\n  fun g(r: " + row.receiver + ", u: U8) =>\n    r." +
      row.call;
    SCOPED_TRACE(src);
    check_default_row(src, row.error);
  }
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_ReasonOnAnIntersection)
{
  std::string src = std::string(undecided_types) +
    "interface val A\n"
    "  fun f[X: (Nested[None] | String)](x: X): None\n"
    "interface val B\n"
    "  fun f[X: Any val](x: X): None\n"
    "primitive P\n"
    "  fun g(r: (A & B), e: E) => r.f[E](e)";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "type argument is outside its constraint",
    "to use the 'f' method of another member of (A val & B val), first "
    "assign the receiver to a variable that has the type of that member"));

  // There is no such variable for the member of a union, and no other method to
  // use if the argument is outside the constraint of the other one too.
  const struct { const char* b; const char* receiver; } rows[] =
  {
    {"fun f[X: Any val](x: X): String", "(A | B)"},
    {"fun f[X: String](x: X): String", "(A & B)"}
  };

  for(const auto& row : rows)
  {
    src = std::string(undecided_types) +
      "interface val A\n"
      "  fun f[X: Any val = Nested[None]](x: X): None\n"
      "interface val B\n"
      "  " + row.b + "\n"
      "primitive P\n"
      "  fun g(r: " + row.receiver + ", e: E) => r.f(e)";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "could not infer the type arguments of 'f' from this call's arguments",
      "ponyc can't tell whether E val is a subtype of Nested[None val] val"));
    DO(check_no_frame_contains(0, "first assign the receiver"));
  }
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_TooMany)
{
  // Each default needs its own check without an answer. The constraints rule
  // out all of the defaults, so the type arguments don't depend on those
  // checks. But 7 checks have more combinations of answers than we try. An
  // argument that is an ephemeral value doesn't need two checks. We don't make
  // the checks if the default doesn't depend on another type parameter.
  struct { int count; const char* depends_on; const char* arg;
    const char* error; } rows[] =
  {
    {6, "Z", "e", NULL},
    {6, "Z", "E", NULL},
    {6, "Z", "make()", NULL},
    {7, "Z", "e",
      "could not infer the type arguments of 'f' from this call's arguments"},
    {7, "U8", "e", NULL}
  };

  for(auto& row : rows)
  {
    std::string src = undecided_types;
    std::string typeparams = "Y: Any val, Z: Any val = E";
    std::string params = "y: Y, z: Z";
    std::string args = "e, e";

    for(int i = 0; i < row.count; i++)
    {
      std::string n = std::to_string(i);
      src += "primitive T" + n + "\n";
      typeparams += ", X" + n + ": E = Nested[(T" + n + ", " +
        row.depends_on + ")]";
      params += ", x" + n + ": X" + n;
      args += std::string(", ") + row.arg;
    }

    src += "primitive P\n  fun f[" + typeparams + "](" + params +
      ") => None\n  fun make(): AliasOfE^ => E\n"
      "  fun g(e: E) => f(" + args + ")\n"
      "type AliasOfE is E";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_AnswerThatDoesNotMatter)
{
  // The alias of a V iso^ doesn't fit any of these defaults, and a V iso is
  // inside the constraint. So each type argument is a V iso, whether or not the
  // V iso^ fits the default. There are seven, because that would be too many
  // checks without an answer.
  std::string src = std::string(undecided_types) +
    "primitive P\n"
    "  fun f[A: Any iso = NTIso[U8], B: Any iso = NTIso[U16],\n"
    "    C: Any iso = NTIso[U32], D: Any iso = NTIso[U64],\n"
    "    F: Any iso = NTIso[I8], G: Any iso = NTIso[I16],\n"
    "    H: Any iso = NTIso[I32]]\n"
    "    (a: A, b: B, c: C, d: D, f': F, g': G, h: H)\n"
    "  =>\n"
    "    None\n";

  std::string inferred = src + "  fun g() => f(V, V, V, V, V, V, V)";
  std::string written = src + "  fun g() =>\n    f[V iso, V iso, V iso, V iso, "
    "V iso, V iso, V iso](V, V, V, V, V, V, V)";
  TEST_EQUIV(inferred.c_str(), written.c_str());
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_OneAnswerForAUnionAndItsMember)
{
  // A C isn't a String. So if it fits the default of X, it fits the default of
  // A too. With two members that have no answer, it can fit only one of them.
  const struct { const char* def; const char* error; } rows[] =
  {
    {"(Endless[None] | String)", NULL},
    {"(String | Endless[None])", NULL},
    {"(String | (Endless[None] | U8))", NULL},
    {"(Endless[None] | Endless[U8])",
      "could not infer the type arguments of 'f' from this call's arguments"}
  };

  for(const auto& row : rows)
  {
    std::string src =
      "interface val Endless[T: Any #any]\n"
      "  fun mul(y: U8): Endless[Endless[T]]\n"
      "  fun eat(c: C): None\n"
      "interface val Eats[T: Any val]\n"
      "  fun eat(a: T): None\n"
      "primitive C\n"
      "  fun mul(y: U8): C => C\n"
      "  fun eat(c: C): None => None\n"
      "primitive P\n"
      "  fun f[A: Eats[X] = Endless[None], X: Any val = " +
      std::string(row.def) + "]\n"
      "    (a: A, x: X, y: (Array[X], U8)): A\n"
      "  =>\n"
      "    a\n"
      "  fun g(): C => f(C, C, (Array[C], 1))";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_MemberThatTheReceiverCantUse)
{
  // An iso can only use a ref method if the result can leave it, or if nothing
  // uses the result.
  const char* undecided = "type argument is outside its constraint";
  const struct { const char* result; const char* receiver; const char* call;
    const char* error; } rows[] =
  {
    {"String ref", "(A iso & B iso)", "r.f[E](e)", NULL},
    {"String ref", "(A iso & B iso)", "r.f(e)", NULL},
    {"String ref", "(B iso & A iso)", "r.f[E](e)", NULL},
    {"String ref", "(B iso & A iso)", "r.f(e)", NULL},
    {"String ref", "AB", "r.f[E](e)", NULL},
    {"String ref", "AB", "r.f(e)", NULL},
    {"Array[X]", "(A iso & B iso)", "r.f[E](e)", NULL},
    {"Array[X]", "(B iso & A iso)", "r.f[E](e)", NULL},
    {"String val", "(A box & B box)", "r.f[E](e)", NULL},
    {"String val", "(A box & B box)", "r.f(e)", NULL},

    // A partial application has an alias of the receiver, here a tag.
    {"U8", "(A iso & B iso)", "r~f[E](e)()", NULL},
    {"U8", "(A iso & B iso)", "r~f(e)()", NULL},

    {"U8", "(A iso & B iso)", "r.f[E](e)", undecided},
    {"U8", "(A iso & B iso)", "r.f(e)", undecided},
    {"String ref", "(A ref & B ref)", "r.f[E](e)", undecided},
    {"String ref", "(A iso & B iso)", "r.f[E](e); 1", undecided},
    {"String ref", "(A iso & B iso)", "r.f(e); 1", undecided},
    {"String ref", "(A iso & B iso)", "r.>f[E](e); 1", undecided},
    {"String ref", "(A iso & B iso)", "r.>f(e); 1", undecided}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "interface A\n"
      "  fun ref f[X: (Nested[None] | String)](x: X): " + row.result + "\n"
      "interface B\n"
      "  fun tag f[X: Any val](x: X): U8\n"
      "type AB is (A iso & B iso)\n"
      "primitive P\n"
      "  fun g(r: " + row.receiver + ", e: E): U8 =>\n"
      "    " + row.call;
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// An iso can only use a ref method if the arguments are sendable. In a recover,
// that also goes for a receiver from outside of it. The arguments have no types
// yet when ponyc checks written type arguments.
TEST_F(TypeArgInferenceTest, UndecidedCheck_MemberThatTheArgumentsRuleOut)
{
  const char* undecided = "type argument is outside its constraint";
  const char* ab_iso = "(A iso & B iso)";
  const char* ab_ref = "(A ref & B ref)";
  const struct { const char* receiver; const char* call; const char* error; }
    rows[] =
  {
    {ab_iso, "r.f[E](e, k)", NULL},
    {ab_iso, "r.f(e, k)", NULL},
    {"(B iso & A iso)", "r.f[E](e, k)", NULL},
    {"AB", "r.f[E](e, k)", NULL},
    {"(A trn & B trn)", "r.f[E](e, k)", NULL},
    {"(D iso | (A iso & B iso))", "r.f[E](e, k)", NULL},
    {"((B iso & A iso) | D iso)", "r.f[E](e, k)", NULL},
    {ab_iso, "r.f[E](e where k = k)", NULL},
    {ab_iso, "r.f[E](where k = k, x = e)", NULL},
    {ab_iso, "r.f[E](e, if true then v else k end)", NULL},
    {ab_iso, "r.>f[E](e, k); 1", NULL},
    {ab_iso, "r~f[E](e, k)()", NULL},
    {ab_iso, "r~f[E](e)(k)", NULL},
    {ab_iso, "r.f[E, U8](e, k)", NULL},
    {ab_ref, "recover let n: K ref = K; r.f[E](e, n) end", NULL},

    {ab_iso, "r.f[E](e, v)", undecided},
    {ab_iso, "r.f(e, v)", undecided},
    {"(B iso & A iso)", "r.f[E](e, v)", undecided},
    {"(D iso | (A iso & B iso))", "r.f[E](e, v)", undecided},
    {ab_iso, "r.f[E](e where k = v)", undecided},
    {ab_iso, "r.f[E, U8](e, v)", undecided},
    {ab_iso, "r.>f[E](e, v); 1", undecided},
    {ab_ref, "r.f[E](e, k)", undecided},
    {ab_ref, "recover r.f[E](e, v) end", undecided}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "class K\n"
      "interface A\n"
      "  fun ref f[X: (Nested[None] | String), Y: Any val = U8]\n"
      "    (x: X, k: K box): U8\n"
      "interface B\n"
      "  fun tag f[X: Any val, Y: Any val = U8](x: X, k: K box): U8\n"
      "interface D\n"
      "  fun tag f[X: Any val, Y: Any val = U8](x: X, k: K box): U8\n"
      "  fun tag only_d()\n"
      "type AB is (A iso & B iso)\n"
      "primitive P\n"
      "  fun g(r: " + row.receiver + ", e: E, k: K ref, v: K val): U8 =>\n"
      "    " + row.call;
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// Only the constraint in A has a check without an answer.
TEST_F(TypeArgInferenceTest, UndecidedCheck_DefaultsAndCapsOfTheMembers)
{
  const char* undecided = "type argument is outside its constraint";
  const struct { const char* a; const char* b; const char* k;
    const char* error; } rows[] =
  {
    {"fun ref f[X: @, Y: Any #any = K ref]", "fun tag f[X: Any val, "
      "Y: Any #any = K ref]", "k", NULL},

    // A counts with its own default, but not with the one of B.
    {"fun ref f[X: @, Y: Any #any = U8]", "fun tag f[X: Any val, "
      "Y: Any #any = K ref]", "v", undecided},

    // Here the arguments rule out B.
    {"fun tag f[X: @, Y: Any #any = K ref]", "fun ref f[X: Any val, "
      "Y: Any #any = K ref]", "k", undecided}
  };

  for(const auto& row : rows)
  {
    for(const char* receiver : {"(A iso & B iso)", "(B iso & A iso)"})
    {
      std::string a = row.a;
      a.replace(a.find('@'), 1, "(Nested[None] | String)");
      std::string src = std::string(undecided_types) +
        "class K\n"
        "interface A\n"
        "  " + a + "(x: X, k: K box): Y\n"
        "interface B\n"
        "  " + row.b + "(x: X, k: K box): Y\n"
        "primitive P\n"
        "  fun g(r: " + receiver + ", e: E, k: K ref, v: K val): K ref =>\n"
        "    r.f[E](e, " + row.k + ")";
      SCOPED_TRACE(src);
      DO(check_default_row(src, row.error));
    }
  }
}

TEST_F(TypeArgInferenceTest, DefaultThatDependsOnTheGuardsForAReceiver)
{
  // Each `get` with a guard returns a U8, and each one without can return None.
  // If a ref, val or box receiver gets a guarded `get` from I but not from C,
  // a C isn't an I, and T is the type of the argument.
  const char* no_method = "couldn't find 'only_c' in 'I'";
  const char* undecided =
    "could not infer the type arguments of 'f' from this call's arguments";
  const char* foo_ref = "A <: Cell[this->Foo ref] ref";
  const char* foo_box = "A <: Cell[this->Foo box] ref";

  const struct { std::string i; std::string c; const char* typearg;
    const char* error; } rows[] =
  {
    // For a ref receiver.
    {foo_box, foo_ref, "Cell[Foo box] ref", NULL},
    {foo_ref, "", "Cell[Foo ref] ref", NULL},
    // For a val receiver.
    {foo_box, "A <: Cell[Bar] ref", "Cell[Foo val] ref", NULL},
    // For a box receiver.
    {foo_ref, "", "Cell[Foo box] ref", NULL},

    {std::string("A <: Cell[Bar] ref or ") + foo_box, foo_ref,
      "Cell[Foo box] ref", NULL},
    {std::string("A <: Cell[Foo box] ref and ") + foo_box, foo_ref,
      "Cell[Foo box] ref", NULL},

    // A C is an I.
    {foo_box, foo_box, "Cell[Foo box] ref", no_method},
    {foo_box, "A <: Any ref", "Cell[Foo box] ref", no_method},
    {foo_ref, "", "Cell[Bar] ref", no_method},

    // It is here too, but we don't look for that.
    {foo_ref, foo_box, "Cell[Foo box] ref", undecided}
  };

  for(const auto& row : rows)
  {
    std::string a = row.typearg;
    std::string guarded = "  fun box get(a: A): U8 iftype ";
    std::string src =
      "class Foo\n"
      "class Bar\n"
      "class Cell[T: Any #any]\n"
      "interface I[A: Any ref]\n"
      "  fun box get(a: A): (U8 | None)\n" + guarded + row.i + "\n"
      "class C[A: Any ref]\n"
      "  new create() => None\n"
      "  fun box get(a: A): (U8 | None) => None\n" +
      (row.c.empty() ? "" : (guarded + row.c + " => 2\n")) +
      "  fun only_c(): U8 => 1\n"
      "primitive P\n"
      "  fun f[T: Any ref = I[" + a + "] ref](x: T): T => x\n"
      "  fun g(c: C[" + a + "]): U8 => f(c).only_c()";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// The constraint of OnlyI has a check like the ones in
// DefaultThatDependsOnTheGuardsForAReceiver.
TEST_F(TypeArgInferenceTest, MemberWithAConstraintThatDependsOnTheGuards)
{
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #read]\n"
    "interface I[A: Any ref]\n"
    "  fun box get(a: A): (U8 | None)\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo box] ref\n"
    "class C[A: Any ref]\n"
    "  new create() => None\n"
    "  fun box get(a: A): (U8 | None) => None\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo ref] ref => 2\n"
    "interface OnlyI\n"
    "  fun f[T: I[Cell[Foo box] ref] ref](x: T): None\n"
    "interface Each\n"
    "  fun f[T: Any ref](x: T): None\n"
    "primitive P\n"
    "  fun g(r: (OnlyI & Each), c: C[Cell[Foo box] ref] ref) =>\n"
    "    r.f(c)";

  TEST_COMPILE(src);
}

// The receiver can only use the method of A, but the two members had one
// signature for the inference.
TEST_F(TypeArgInferenceTest, OnlyTheMethodThatTheReceiverCanUseGivesTypes)
{
  const struct { const char* constraint; const char* error; } rows[] =
  {
    {"Any val", NULL},
    {"E", NULL},
    {"String", "type argument is outside its constraint"}
  };

  for(const auto& row : rows)
  {
    for(const char* receiver : {"(A iso & B iso)", "(B iso & A iso)"})
    {
      std::string src = std::string(undecided_types) +
        "interface A\n"
        "  fun tag f[X: " + row.constraint + "](x: X): U8\n"
        "interface B\n"
        "  fun ref f[X: E](x: X): String ref\n"
        "primitive P\n"
        "  fun g(r: " + receiver + ", e: E): U8 => r.f(e)";
      SCOPED_TRACE(src);
      DO(check_default_row(src, row.error));
    }
  }
}

// A Square isn't a Shape for a Maker, but the type argument for S is the
// default and not the type of the argument.
TEST_F(TypeArgInferenceTest, DefaultWithAConstraintThatNamesALaterDefault)
{
  const char* src =
    "interface val Shape\n"
    "  fun area(): U8\n"
    "primitive Square\n"
    "  fun area(): U8 => 1\n"
    "interface val Maker[T: Any val]\n"
    "  fun make(): T\n"
    "interface val ShapeMaker\n"
    "  fun make(): Shape\n"
    "primitive SquareMaker\n"
    "  fun make(): Square => Square\n"
    "class Inv[T]\n"
    "primitive P\n"
    "  fun f[M: Maker[S] = ShapeMaker, S: Any val = Shape](m: M, s: S):\n"
    "    Inv[(M, S)]\n"
    "  =>\n"
    "    Inv[(M, S)]\n"
    "  fun g(): Inv[(ShapeMaker, Shape)] => f(SquareMaker, Square)";

  TEST_COMPILE(src);
}

// The default of X0 doesn't meet its constraint. While it still counts, the
// default of X1 doesn't fit the argument, and with the type of the argument for
// X1, the default of X2 doesn't meet its constraint. Without it, both do.
TEST_F(TypeArgInferenceTest, DefaultThatFitsAfterAnEarlierOneIsRejected)
{
  const char* src =
    "interface val Has[X: Any val]\n"
    "  fun has(): X\n"
    "interface val Takes[X: Any val]\n"
    "  fun take(x: X): None\n"
    "interface val Gives[X: Any val]\n"
    "  fun give(): X\n"
    "interface val D0\n"
    "  fun d0(): None\n"
    "primitive A0\n"
    "  fun d0(): None => None\n"
    "  fun has(): U8 => 1\n"
    "primitive A1\n"
    "  fun take(x: A0): None => None\n"
    "interface val D2\n"
    "  fun give(): Takes[A0]\n"
    "primitive A2\n"
    "  fun give(): A1 => A1\n"
    "class Inv[T]\n"
    "primitive P\n"
    "  fun f[X0: Has[X3] = D0, X1: Any val = Takes[X0], X2: Gives[X1] = D2,\n"
    "    X3: Any val = U8](x0: X0, x1: X1, x2: X2): Inv[(X0, X1, X2)]\n"
    "  =>\n"
    "    Inv[(X0, X1, X2)]\n"
    "  fun g(): Inv[(A0, Takes[A0], D2)] => f(A0, A1, A2)";

  TEST_COMPILE(src);
}

// The defaults of X0 and X2 depend on each other. The default of X2 doesn't
// meet its constraint while the one of X0 counts, and it's rejected first.
TEST_F(TypeArgInferenceTest, DefaultRejectedBeforeAnEarlierOne)
{
  const char* src =
    "interface val Has[X: Any val]\n"
    "  fun has(): X\n"
    "interface val Takes[X: Any val]\n"
    "  fun take(x: X): None\n"
    "interface val Gives[X: Any val]\n"
    "  fun give(): X\n"
    "interface val D0\n"
    "  fun d0(): None\n"
    "primitive A0\n"
    "  fun d0(): None => None\n"
    "  fun has(): A2 => A2\n"
    "primitive A1\n"
    "  fun take(x: A0): None => None\n"
    "interface val D2\n"
    "  fun give(): Takes[A0]\n"
    "primitive A2\n"
    "  fun give(): A1 => A1\n"
    "class Inv[T]\n"
    "primitive P\n"
    "  fun f[X0: Has[X2] = D0, X1: Any val = Takes[X0], X2: Gives[X1] = D2]\n"
    "    (x0: X0, x1: X1, x2: X2): Inv[(X0, X1, X2)]\n"
    "  =>\n"
    "    Inv[(X0, X1, X2)]\n"
    "  fun g(): Inv[(A0, Takes[A0], A2)] => f(A0, A1, A2)";

  TEST_COMPILE(src);
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_Constructor)
{
  // The class and its constructor both have type parameters.
  std::string src = std::string(undecided_types) +
    "class D[X: Any val = Nested[None]]\n"
    "  new create[Y: Any val = Nested[String]](x: X, y: Y) => None\n"
    "primitive P\n"
    "  fun g(e: E) => D(e, e)";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "could not infer the type arguments of 'D' from this call's arguments",
    "ponyc can't tell whether to use Nested[None val] val or E val for 'X'"));
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_OtherErrorInTheCall)
{
  // There is an error whether or not the argument fits the default of X.
  const struct { const char* method; const char* call; const char* error; }
    rows[] =
  {
    {"fun f[X: Any val = Nested[None], Y: Any val](x: X) => None", "f(E)",
      "could not infer the type arguments of 'f' from this call's arguments"},
    {"fun f[X: Any val, Y: String](x: X, y: X, z: Y) => None\n"
      "  fun h(n: Nested[None]) => f(E, n, E)", "None",
      "the arguments give conflicting types for type parameter 'X'"},
    {"fun f[X: Any val = Nested[None], Y: Any val](x: X, y: Y, z: Y) => None",
      "f(E, U8(1), \"\")",
      "the arguments give conflicting types for type parameter 'Y'"},
    {"fun f[X: Any iso = V iso](x: X) => None",
      "f(while true do if true then break U8(\"a\") end; V else V end)",
      "argument not assignable to parameter"},
    {"fun f[X: Any val = Nested[None]](x: X, y: U8) => None", "f(E, None)",
      "could not infer the type arguments of 'f' from this call's arguments"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) + "primitive P\n  " +
      row.method + "\n  fun g() =>\n    " + row.call;
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_PointsAtTheArgument)
{
  std::string src = std::string(undecided_types) +
    "primitive P\n"
    "  fun f[X: Any val, Y: Any val = Nested[None]](x: X, y: Y) => None\n"
    "  fun g(e: E, second: E) =>\n"
    "    f(\n"
    "      e,\n"
    "      second)";
  size_t line = (size_t)std::count(src.begin(), src.end(), '\n') + 1;

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "could not infer the type arguments of 'f' from this call's arguments",
    "ponyc can't tell whether to use Nested[None val] val or E val for 'Y'"));
  DO(check_frame_at_line(0, line,
    "ponyc can't tell whether to use Nested[None val] val or E val for 'Y'",
    "second)"));
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_ArgumentThatWaits)
{
  // The type of the second argument depends on X. If the inference fails, the
  // array literal has no element type either.
  std::string src = std::string(undecided_types) +
    "primitive P\n"
    "  fun f[X: (NR[None] | CV val) = CV val](x: X, y: Array[X]) => None\n"
    "  fun g() => f(CV, [])";

  TEST_ERRORS_2(src.c_str(),
    "could not infer the type arguments of 'f' from this call's arguments",
    "an empty array literal must specify the element type or it must be "
    "inferable from context");
  DO(check_frame_contains(0, "use CV ref or CV val for 'X'"));
}

TEST_F(TypeArgInferenceTest, UndecidedCheck_ReceiverWithDifferentSignatures)
{
  const char* undecided =
    "could not infer the type arguments of 'f' from this call's arguments";

  const struct { const char* a; const char* b; const char* receiver;
    const char* call; const char* error; } rows[] =
  {
    // The call writes the type argument.
    {"fun f[X: (Nested[None] | String)](x: X): None",
      "fun f[X: Any val](x: X): None", "(A & B)", "f[U8](u)",
      "type argument is outside its constraint"},
    {"fun f[X: (Nested[None] | String)](x: X): None",
      "fun f[X: Any val](x: X): None", "(B & A)", "f[U8](u)",
      "type argument is outside its constraint"},

    // If a U8 is a Nested[None], A has type arguments. If not, the arguments
    // give conflicting types.
    {"fun f[X: Any val](x: X, y: X): None",
      "fun f[X: Any val = Any val](x: X, y: Any val): None", "(A & B)",
      "f(u, n)", undecided},
    {"fun f[X: Any val](x: X, y: X): None",
      "fun f[X: Any val = Any val](x: X, y: Any val): None", "(B & A)",
      "f(u, n)", undecided},

    // X can be a CV ref or a CV val if only one of them is inside the
    // constraint.
    {"fun f[X: (NR[None] | NV[None])](x: X): None",
      "fun f[X: Any #any](x: X): None", "(A & B)", "f(recover iso CV end)",
      undecided},

    // A doesn't count: one of its type arguments is definitely not valid. It's
    // a type outside its constraint, a struct, or a type that isn't concrete.
    {"fun f[X: Any val = Nested[None], Y: String](x: X, y: Y): None",
      "fun f[X: Any val, Y: Any val](x: X, y: Y): None", "(A & B)", "f(u, u)",
      NULL},
    {"fun f[X: Any val = Nested[None], Y: String](x: X, y: Y): None",
      "fun f[X: Any val, Y: Any val](x: X, y: Y): None", "(B & A)", "f(u, u)",
      NULL},
    {"fun f[X, Y: (Nested[None] | String)](x: X, y: Y): None",
      "fun f[X: Any val = None, Y: Any val = U16](x: S, y: U8): None",
      "(A & B)", "f(s, u)", NULL},
    {"fun f[X: (Nested[None] | String) = U8, Y: String = U8](): None",
      "fun f[X: Any val = U8, Y: Any val = U8](): None", "(A & B)", "f()",
      NULL},
    {"fun f[X: String = U8, Y: (Nested[None] | String) = U8](): None",
      "fun f[X: Any val = U8, Y: Any val = U8](): None", "(A & B)", "f()",
      NULL},
    {"fun f[X: Makes[None] = Abstract](): None",
      "fun f[X: Any tag = Abstract](): None", "(A & B)", "f()", NULL},

    // Without an answer for A, B still has no type arguments, so the union has
    // none.
    {"fun f[X: Any val = Nested[None]](x: X): None",
      "fun f[X: String](x: X): String", "(A | B)", "f(u)",
      "type argument is outside its constraint"},
    {"fun f[X: Any val = Nested[None]](x: X): None",
      "fun f[X: String](x: X): String", "(B | A)", "f(u)",
      "type argument is outside its constraint"},
    {"fun f[X: Any val = Nested[None]](x: X): None",
      "fun f[X: String](x: X): String", "(C | A | B)", "f(u)",
      "type argument is outside its constraint"},

    // The error is about B, and not about A, which doesn't count.
    {"fun f[X: String](x: X): None", "fun f[X: Any val = Nested[None]](x: X):"
      " None", "(A & B)", "f(u)", undecided}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "interface tag Makes[T: Any #any]\n"
      "  new tag create()\n"
      "  fun tag go(y: U8): Makes[Makes[T]]\n"
      "interface tag Abstract\n"
      "  new tag create()\n"
      "  fun tag go(y: U8): Abstract\n"
      "struct S\n"
      "interface val A\n  " + row.a + "\n  fun only_a(): None\n"
      "interface val B\n  " + row.b + "\n  fun only_b(): None\n"
      "interface val C\n  fun f[X: Any val = U8](x: X): U16\n"
      "  fun only_c(): None"
      "\nprimitive P\n  fun g(r: " + row.receiver +
      ", u: U8, n: Nested[None], s: S) =>\n    r." + row.call;
    SCOPED_TRACE(src);
    check_default_row(src, row.error);
  }
}

TEST_F(TypeArgInferenceTest, ViewpointSimplifiedDefault_PartialExplicitAndInferredCalls)
{
  // Partial explicit method call where B->A simplifies to String val.
  TEST_COMPILE_IR(
    "class C[A: Any val, B: Any #any]\n"
    "primitive P\n"
    "  fun f[A: Any val, B: String #read = B->A](): C[A, B] => C[A, B]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let exact: C[String val, String val] = P.f[String val]()\n");

  // Dependent constraint and later-sibling arrow-left defaults on partial
  // explicit and inferred method calls.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "class Box[A: Any #any, B: Any #any, D: Any #any = None]\n"
    "primitive P\n"
    "  fun dep[A: String #read, B: A = B->String ref](x: A): Box[A, B] => Box[A, B]\n"
    "  fun later[A: Any #any, B: String #read = D->A, D: String val = String val](): Box[A, B, D] =>\n"
    "    Box[A, B, D]\n"
    "  fun trans[A: Any #any, B: String #read = D->A, D: E = String val, E: String val = String val](): Box[A, B, D] =>\n"
    "    Box[A, B, D]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Box[String val, String val] = P.dep[String val](\"ok\")\n"
    "    let b: Box[String val, String val] = P.dep(\"ok\")\n"
    "    let c: Box[String ref, String val, String val] = P.later[String ref]()\n"
    "    let d: Box[String ref, String val, String val] = P.trans[String ref]()\n");

  // Dangling default falls back to call-argument binding when B is supplied by
  // a value argument.
  TearDown();
  SetUp();
  TEST_COMPILE_IR(
    "class Pair[A: Any #any, B: Any #any]\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: String #read = B->A](a: A, b: B): Pair[A, B] =>\n"
    "    Pair[A, B]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String ref = String\n"
    "    let exact: Pair[String ref, String val] = P.f(s, \"hi\")\n");

  // When a viewpoint-simplified default does not fit the call arguments,
  // inference falls back to the bound argument type.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Pair[A: Any #any, B: Any #any]\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: String #read = B->A](a: A, b: B): Pair[A, B] =>\n"
    "    Pair[A, B]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: String ref = String\n"
    "    let exact: Pair[String val, String ref] = P.f(\"a\", s)\n");

  // Renaming alias default eliminates unused later parameter on both partial
  // explicit and inferred calls.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type Pick[X: Any #any, Y: Any #any] is X\n"
    "class Pair[A: Any #any, B: Any #any]\n"
    "primitive P\n"
    "  fun f[A: Any val, B: String #read = Pick[A, B]](a: A): Pair[A, B] =>\n"
    "    Pair[A, B]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p1: Pair[String val, String val] = P.f[String val](\"a\")\n"
    "    let p2: Pair[String val, String val] = P.f(\"a\")\n");

  // Partial explicit self-call where caller's B appears inside A = Box[B] val,
  // while callee's own B is eliminated by viewpoint simplification.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface CtorIfc\n"
    "  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n"
    "  new create() => None\n"
    "class Wrap[T: Any #any]\n"
    "primitive P\n"
    "  fun f[A: Any val, B: CtorIfc #read = B->A](x: A, go: Bool): Wrap[B] =>\n"
    "    if go then\n"
    "      let r: Wrap[Box[B] val] = f[Box[B] val](recover val Box[B] end, false)\n"
    "    end\n"
    "    Wrap[B]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Inferred self-call with Box[B] val.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface CtorIfc\n"
    "  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n"
    "  new create() => None\n"
    "class Wrap[T: Any #any]\n"
    "primitive P\n"
    "  fun f[A: Any val, B: CtorIfc #read = B->A](x: A, go: Bool): Wrap[B] =>\n"
    "    if go then\n"
    "      let b: Box[B] val = recover val Box[B] end\n"
    "      let r: Wrap[Box[B] val] = f(b, false)\n"
    "    end\n"
    "    Wrap[B]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Inferred self-call where B: CtorIfc val eliminates B on B->Box[B] ref.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface CtorIfc\n"
    "  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n"
    "  new create() => None\n"
    "class Wrap[T: Any #any]\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: CtorIfc val = B->A](x: A, go: Bool): Wrap[B] =>\n"
    "    if go then\n"
    "      let r: Wrap[Box[B] val] = f(Box[B], false)\n"
    "    end\n"
    "    Wrap[B]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");

  // Negative partial explicit calls.
  struct MethodDanglingCase
  {
    const char* src;
    const char* note;
  };

  const MethodDanglingCase bad_method_defaults[] = {
    {
      "primitive P\n"
      "  fun f[A: Any #any, B: String #read = B->A]() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[String ref]()\n",
      "default refers to type parameter B"
    },

    {
      "primitive P\n"
      "  fun f[A: Any #any, B: String #read = D->A, D: String #read = String val]() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[String ref]()\n",
      "default refers to type parameter D"
    },

    {
      "interface CtorIfc\n"
      "  new create()\n"
      "class Box[T: Any #any] is CtorIfc\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[A: Any #any, B: CtorIfc #read = B->A](x: A, go: Bool) =>\n"
      "    if go then\n"
      "      f[Box[B] ref](Box[B], false)\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[Box[U8] val](recover val Box[U8] end, true)\n",
      "default refers to type parameter B"
    },

    {
      "primitive P\n"
      "  fun f[A: Any val, B: String #read = (B->A, B)]() => None\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[String val]()\n",
      "default refers to type parameter B"
    },

    {
      "primitive P\n"
      "  fun f[A: Any val, B: String #read = B->D, D: String val = String val]() => None\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[String val]()\n",
      "default refers to type parameter B"
    },

    {
      "primitive P\n"
      "  fun f[A: Any val, B: String #read = D, D: String val = String val]() => None\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[String val]()\n",
      "default refers to type parameter D"
    },

    {
      "primitive P\n"
      "  fun f[A: Any val, B: String #read = B->B]() => None\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[String val]()\n",
      "default refers to type parameter B"
    },

    {
      "type Drop[X: Any #any] is String val\n"
      "primitive P\n"
      "  fun f[A: Any val, B: String #read = Drop[B]]() => None\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[String val]()\n",
      "default refers to type parameter B"
    }
  };

  for(const MethodDanglingCase& c : bad_method_defaults)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    const char* errs[] = {"not enough type arguments", NULL};
    const char* frame_strs[] = {c.note, NULL};
    const char** frames[] = {frame_strs, NULL};
    DO(test_expected_error_frames(c.src, "expr", errs, frames));
  }

  // Negative inferred self-call with A = Box[B] ref and B: CtorIfc #read.
  TearDown();
  SetUp();
  {
    const char* errs[] = {
      "could not infer the type arguments of 'f' from this call's arguments",
      NULL
    };
    const char* frame_strs[] = {
      "type parameter 'B' could not be determined",
      "the default for 'B' refers to 'B', which could not be determined",
      "write the type arguments explicitly, as in 'f[T](...)'",
      NULL
    };
    const char** frames[] = {frame_strs, NULL};
    DO(test_expected_error_frames(
      "interface CtorIfc\n"
      "  new create()\n"
      "class Box[T: Any #any] is CtorIfc\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[A: Any #any, B: CtorIfc #read = B->A](x: A, go: Bool) =>\n"
      "    if go then\n"
      "      f(Box[B], false)\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(recover val Box[U8] end, true)\n",
      "expr", errs, frames));
  }

  // Literal rejection follows constraint-to-default dependencies directly and
  // transitively (including a later kept default), and terminates when an
  // earlier kept default triggers walking a self-referencing default.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface Sink[A: Any #any]\n"
    "  fun apply(x: A)\n"
    "primitive P\n"
    "  fun foo[A: String #read = String val, B: A = B->String ref](\n"
    "    sink: Sink[A] val, x: (U8, B)) => None\n"
    "actor Main\n"
    "  fun run(sink: Sink[String box] val) =>\n"
    "    let s: String ref = String\n"
    "    P.foo(sink, (0, s))\n"
    "  new create(env: Env) => None\n");

  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface Sink[A: Any #any]\n"
    "  fun apply(x: A)\n"
    "primitive P\n"
    "  fun foo[A: String #read = String val, B: A = B->String ref,\n"
    "    D: String #read = B](\n"
    "    sink: Sink[A] val, x: (U8, D)) => None\n"
    "actor Main\n"
    "  fun run(sink: Sink[String box] val) =>\n"
    "    let s: String ref = String\n"
    "    P.foo(sink, (0, s))\n"
    "  new create(env: Env) => None\n");

  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface Sink[A: Any #any]\n"
    "  fun apply(x: A)\n"
    "class Box3[X: Any #any, A: Any #any, B: Any #any]\n"
    "primitive P\n"
    "  fun foo[X: Any val = U8, A: String #read = String val,\n"
    "    B: A = B->String ref](\n"
    "    sink_x: Sink[X] val, sink_a: Sink[A] val,\n"
    "    x: (U8, B)): Box3[X, A, B] =>\n"
    "    Box3[X, A, B]\n"
    "actor Main\n"
    "  fun run(sink_x: Sink[U8] val, sink_a: Sink[String box] val) =>\n"
    "    let s: String ref = String\n"
    "    let b: Box3[U8, String box, String box] =\n"
    "      P.foo(sink_x, sink_a, (0, s))\n"
    "  new create(env: Env) => None\n");

  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface Sink[A: Any #any]\n"
    "  fun apply(x: A)\n"
    "primitive P\n"
    "  fun foo[A: String #read = String val, B: D = B->String ref,\n"
    "    D: A = D->String ref](\n"
    "    sink: Sink[A] val, x: (U8, B)) => None\n"
    "actor Main\n"
    "  fun run(sink: Sink[String box] val) =>\n"
    "    let s: String ref = String\n"
    "    P.foo(sink, (0, s))\n"
    "  new create(env: Env) => None\n");

  // Generic constructor calls with inferred type arguments (valid and
  // dangling).
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class C[A: Any #any, B: String #read = B->A]\n"
    "  new create(x: A) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[String val, String val] = C(\"ok\")\n");

  TearDown();
  SetUp();
  {
    const char* errs[] = {
      "could not infer the type arguments of 'C' from this call's arguments",
      NULL
    };
    const char* frame_strs[] = {
      "type parameter 'B' could not be determined",
      "the default for 'B' refers to 'B', which could not be determined",
      "write the type arguments explicitly, as in 'C[T](...)'",
      NULL
    };
    const char** frames[] = {frame_strs, NULL};
    DO(test_expected_error_frames(
      "class C[A: Any #any, B: String #read = B->A]\n"
      "  new create(x: A) => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    C(String)\n",
      "expr", errs, frames));
  }
}

// Types for the tests that call an `f` with the parameters `x: X`, where X's
// default is C val, and `z: Z_TYPE`. The arguments are a `C` and an `O`. The
// `C` fits X's default only by the loose rule for defaults. Without that rule,
// X is a C tag. Then the alias of the `O` doesn't fit, so Y doesn't get its
// default either.
static const char* const loose_x_types =
  "class C\n"
  "  new create() => None\n"
  "interface E1[T: Any #share]\n"
  "  fun box e1(t: T): None\n"
  "interface E2[T: Any #share]\n"
  "  fun tag e2(t: T): None\n"
  "class O\n"
  "  new iso create() => None\n"
  "  fun box e1(t: C tag): None => None\n"
  "  fun tag e2(t: C val): None => None\n"
  "type R[X, Z] is (None | {[Y](Y): Array[R[Y, Z]]})\n";

#define Z_TYPE "(E1[X] iso | E2[X] tag | Y)"

// In the iftype, Q and U8 are equivalent. But a literal can be a U8, and not a
// (U8 | Q).
TEST_F(TypeArgInferenceTest, DefaultDropped_EquivalentTypeArgsDontAgree)
{
  const struct { const char* params; const char* body; const char* error; }
    rows[] =
  {
    // The array literal has no type before the type arguments are known.
    {", w: Array[(U8 | Y)]",
      "let r: Array[(C tag, U8)] = Op[Q].f(C, U8(1), O, [2])", NULL},
    {", w: Array[(U8 | Y)]",
      "let r: Array[(C tag, U8)] = Op[Q].f[C tag, U8](C, U8(1), O, [2])",
      NULL},
    {", w: Array[(U8 | Y)]",
      "let r: Array[(C val, Q)] = Op[Q].f[C val, Q](C, U8(1), O, [2])",
      "could not infer literal type, ambiguous union"},

    // No array literal depends on Y, so X keeps its default.
    {", w: Array[U8]",
      "let r: Array[(C val, Q)] = Op[Q].f(C, U8(1), O, [2])", NULL},
    {"", "let r: Array[(C val, Q)] = Op[Q].f(C, U8(1), O)", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) +
      "primitive Op[P: Any val]\n"
      "  fun f[X: Any #share = C val, Y: Any val = P](x: X, y: Y,\n"
      "    z: " Z_TYPE + row.params + "): Array[(X, Y)]\n"
      "  =>\n"
      "    Array[(X, Y)]\n"
      "class User[Q: (U8 | String)]\n"
      "  fun g() =>\n"
      "    iftype Q <: U8 then\n"
      "      " + row.body + "\n"
      "      None\n"
      "    end\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// The two types for Y are the same type, written in different ways. So the
// array literal doesn't matter, and X keeps its default.
TEST_F(TypeArgInferenceTest, DefaultKept_TypeArgsAgree)
{
  const struct { const char* p; const char* r; const char* q; } rows[] =
  {
    // The order of the members of a union doesn't matter.
    {"(String | U8)", "(U8 | String)", "Any val"},
    {"R[U8, (String | U8)]", "R[U8, (U8 | String)]", "Any val"},

    // R doesn't use its Z.
    {"R[U8, String]", "R[U8, U16]", "Any val"},
    {"Array[R[U8, String]]", "Array[R[U8, U16]]", "Any val"},

    // ponyc can't tell if these have the same viewpoint origins. A call treats
    // them as the same.
    {"View[U8, String]", "View[U8, U16]", "Any val"},
    {"(View[U8, String], (U8 | U8))", "(View[U8, U16], U8)", "Any val"},
    {"(View[U8, String], box->Q)", "(View[U8, U16], Q box)", "C ref"},

    // ponyc can't compare what S stands for, but the type arguments are the
    // same. In the last of these, only the order of the members differs.
    {"S[U8, U16]", "S[U8, Num]", "Any val"},
    {"S[U8, (String | U8)]", "S[U8, (U8 | String)]", "Any val"},
    {"S[U8, S[U8, S[U8, S[U8, S[U8, S[U8, U16]]]]]]",
      "S[U8, S[U8, S[U8, S[U8, S[U8, S[U8, Num]]]]]]", "Any val"},
    {"(S[U8, String] | S[U8, U16])", "(S[U8, U16] | S[U8, String])",
      "Any val"},

    // These are written in two places, or with two names.
    {"{(S[U8, U16])} val", "{(S[U8, Num])} val", "Any val"},
    {"Of[Num]", "S16", "Any val"},
    {"(S[U8, (U8, U16)] | S[U8, (String, U16)])",
      "(S[U8, (String, Num)] | S[U8, (U8, Num)])", "Any val"},

    // ponyc can't compare the type arguments that have an S in them, but Drops
    // and R don't use them.
    {"Drops[S[U8, String]]", "Drops[S[U8, U16]]", "Any val"},
    {"R[U8, S[U8, String]]", "R[U8, S[U8, U16]]", "Any val"},

    // Q is a val, so every viewpoint of it is too.
    {"Q", "val->Q", "Any val"},
    {"Array[Q]", "Array[box->Q]", "Any val"},

    // Q is a ref, so a box->Q is a box.
    {"box->Q", "Q box", "C ref"},
    {"Array[box->Q]", "Array[Q box]", "C ref"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) +
      "type View[X, Z] is (None | {[Y](Y, box->X): Array[View[Y, Z]]})\n"
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type Num is U16\n"
      "type S16 is S[U8, U16]\n"
      "type Of[X] is S[U8, X]\n"
      "type Drops[X] is (None | Array[Drops[X]])\n"
      "primitive Op[P: Any #any]\n"
      "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
      "    z: " Z_TYPE ", w: Array[Y]): (X | None)\n"
      "  =>\n"
      "    None\n"
      "class User[Q: " + row.q + "]\n"
      "  fun g(r: " + row.r + ") =>\n"
      "    let x: (C val | None) = Op[" + row.p + "].f(C, r, O, [r])\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// Inside the iftype, Q and U8 are subtypes of each other, but they aren't the
// same type. So G[U8, Q] and G[U8, U8] are different types if G uses its Z.
// Then the call can't keep the default for Y. X is a C tag instead of its
// default, C val, so the result doesn't fit.
TEST_F(TypeArgInferenceTest, DefaultKept_OnlyIfGenericLambdaInsideItselfAgrees)
{
  const struct { const char* alias; const char* error; } rows[] =
  {
    // This G ignores its Z, so both are the same type.
    {"type G[X, Z] is (None | {[Y](Y): Array[G[Y, Z]]})\n", NULL},
    {"type G[X, Z] is (None | {[Y](Y, Z): Array[G[Y, Z]]})\n",
      "right side must be a subtype of left side"},

    // An alias that isn't recursive gives the same error.
    {"type G[X, Z] is (None | {[Y](Y, Z): Array[Y]})\n",
      "right side must be a subtype of left side"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) + row.alias +
      "primitive Op[P: Any #any]\n"
      "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
      "    z: " Z_TYPE ", w: Array[Y]): (X | None)\n"
      "  =>\n"
      "    None\n"
      "class User[Q: (U8 | String)]\n"
      "  fun g(r: G[U8, U8]) =>\n"
      "    iftype Q <: U8 then\n"
      "      let x: (C val | None) = Op[G[U8, Q]].f(C, r, O, [r])\n"
      "      None\n"
      "    end\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// A call treats a (V | V) and a V as the same type argument. But a (V | V)
// isn't a constraint that makes W constructable, and a V is. So the two
// types for Y differ. The array literal depends on Y, so X is a C tag instead
// of its default, C val.
TEST_F(TypeArgInferenceTest, DefaultDropped_SameAliasMakesOneConstructable)
{
  std::string src = std::string(loose_x_types) +
    "class val V\n"
    "  new val create() => None\n"
    "type Makes[X: Any val] is (None | {[W: X](W): Array[Makes[X]]})\n"
    "primitive Op[P: Any #any]\n"
    "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
    "    z: " Z_TYPE ", w: Array[Y]): Array[X]\n"
    "  =>\n"
    "    Array[X]\n"
    "primitive User\n"
    "  fun g(r: Makes[V]) =>\n"
    "    let x: Array[C tag] = Op[Makes[(V | V)]].f(C, r, O, [r])\n"
    "    None\n";
  DO(check_default_row(src, NULL));
}

// As in DefaultDropped_SameAliasMakesOneConstructable, but ponyc can't compare
// what the alias stands for. Around is a lambda type. Makes, which it uses, is
// recursive.
TEST_F(TypeArgInferenceTest, UndecidedCheck_SameAliasMakesOneConstructable)
{
  for(const char* alias : {"Makes", "Around"})
  {
    std::string name = alias;
    std::string src = std::string(loose_x_types) +
      "class val V\n"
      "  new val create() => None\n"
      "type Makes[X: Any val, Z: Any val] is\n"
      "  (None | {[W: X, Y: Z](W, Y): Array[Makes[X, Y]]})\n"
      "type Around[X: Any val, Z: Any val] is\n"
      "  {[Y: Z](Y): Array[Makes[X, Y]]}\n"
      "primitive Op[P: Any #any]\n"
      "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
      "    z: " Z_TYPE ", w: Array[Y]) =>\n"
      "    None\n"
      "primitive User\n"
      "  fun g(r: " + name + "[V, U8]) =>\n"
      "    Op[" + name + "[(V | V), U8]].f(C, r, O, [r])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "could not infer the type arguments of 'f' from this call's arguments",
      "ponyc can't tell whether to use C val or C tag for 'X'"));
  }
}

// I doesn't use its T, so the two types for Y are subtypes of each other. But
// if Q is a val, one has an I[D val] and the other an I[D box]. So the two
// types for Y differ. The array literal depends on Y, so X is a C tag instead
// of its default, C val.
TEST_F(TypeArgInferenceTest, DefaultDropped_SameAliasOfDifferentViewpoints)
{
  const char* aliases[] =
  {
    "type V[X: B #any] is I[X->D ref]\n",
    "type V[X: B #any] is (None | I[X->D ref] | Array[V[X]])\n"
  };

  for(const char* alias : aliases)
  {
    std::string src = std::string(loose_x_types) +
      "class B\n"
      "class D\n"
      "interface I[T: Any #any]\n"
      "  fun box m(): None\n" + alias +
      "primitive Op[P: Any #any]\n"
      "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
      "    z: " Z_TYPE ", w: Array[Y]): Array[X]\n"
      "  =>\n"
      "    Array[X]\n"
      "class User[Q: B #read]\n"
      "  fun g(r: V[B box]) =>\n"
      "    let x: Array[C tag] = Op[V[Q->B box]].f(C, r, O, [r])\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// ponyc can't tell whether an Empty is a Pairs[U8]. But a Pairs[U8] and a union
// that also has an Empty are different types. The array literal depends on Y,
// so X is a C tag instead of its default, C val.
TEST_F(TypeArgInferenceTest, DefaultDropped_MemberThatMayBeASubtype)
{
  std::string src = std::string(loose_x_types) +
    "interface val Pairs[T: Any val]\n"
    "  fun pairs(): Pairs[(T, T)]\n"
    "primitive Empty\n"
    "  fun pairs(): Empty => Empty\n"
    "primitive Op[P: Any #any]\n"
    "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
    "    z: " Z_TYPE ", w: Array[Y]): Array[X]\n"
    "  =>\n"
    "    Array[X]\n"
    "primitive User\n"
    "  fun g(r: Pairs[U8]) =>\n"
    "    let x: Array[C tag] = Op[(Empty | Pairs[U8])].f(C, r, O, [r])\n"
    "    None\n";
  DO(check_default_row(src, NULL));
}

// ponyc can't tell whether an S[U8, String] and an S[U8, U16] agree, but each
// is a subtype of the other.
TEST_F(TypeArgInferenceTest, UndecidedCheck_TypeArgsMayAgree)
{
  const char* error =
    "could not infer the type arguments of 'f' from this call's arguments";
  const char* info = "ponyc can't tell whether S[U8 val, String val] and "
    "S[U8 val, U16 val] are the same type";

  const struct { const char* params; const char* args; const char* x;
    const char* info; } rows[] =
  {
    // Every argument that depends on Y fits both.
    {"", "", "C val", NULL},

    // The array literal has no type yet. If the two types for Y differ, ponyc
    // can't check it, so the result depends on the missing answer.
    {", w: Array[(Y, U8)]", ", [(r, 1)]", NULL, info},

    // The type of `w` also depends on X. A C val and a C tag differ, so it
    // doesn't matter whether the types for Y do. A C val is also a C tag, but
    // the C tag in the array only fits if X isn't a C val.
    {", w: Array[(X, Y)]", ", [(recover tag C end, r)]", "C tag", NULL},

    // The call doesn't accept a C tag for X. So X is a C val, even if ponyc
    // can't check the array literal.
    {", v: (G[X] | None), w: Array[Y]", ", G[C val], [r]", "C val", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) +
      "class val G[T: Any #any]\n"
      "  new val create() => None\n"
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "primitive Op[P: Any #any]\n"
      "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
      "    z: " Z_TYPE + row.params + "): (X | None)\n"
      "  =>\n"
      "    None\n"
      "primitive User\n"
      "  fun g(r: S[U8, U16]) =>\n"
      "    let x: (" + ((row.x != NULL) ? row.x : "C tag") + " | None) =\n"
      "      Op[S[U8, String]].f(C, r, O" + row.args + ")\n"
      "    None\n";
    SCOPED_TRACE(src);

    if(row.info == NULL)
    {
      DO(check_default_row(src, NULL));
    } else {
      TearDown();
      SetUp();
      DO(test_expected_error_with_frame(src.c_str(), "expr", error, row.info));
    }
  }
}

// If the two types for Y differ, Y doesn't keep its default. If they agree, it
// does. But then both results have the same type for Y, and for each V that
// depends on Y.
TEST_F(TypeArgInferenceTest, UndecidedCheck_OnlyTheTypeThatMayAgree)
{
  const char* rows[][3] =
  {
    {"", "Array[Y]", "[r]"},
    {"", "Array[(Y, U8)]", "[(r, 1)]"},
    {", V: Any #any = Y", "Array[Y]", "[r]"},
    {", V: Any #any = Array[Y]", "Array[Y]", "[r]"},
    {", V: Any #any = Array[Array[Y] val]", "Array[Y]", "[r]"},
    {", V: Any #any = (Y, U8)", "Array[Y]", "[r]"},
    {", V: Any #any = (Array[Y] | None)", "Array[Y]", "[r]"},
    {", V: Any #any = {(Y): Y} val", "Array[Y]", "[r]"},
    {", V: Any #any = Two[Y, Array[Y]]", "Array[Y]", "[r]"},
    {", V: Any #any = Nest[Y]", "Array[Y]", "[r]"},
    {", V: Any #any = S[U8, Y]", "Array[Y]", "[r]"},
    {", V: Any #any = Array[Y], W: Any #any = (V, Y)", "Array[Y]", "[r]"},
    {", V: Any #any = (I[Y] & J[Y])", "Array[Y]", "[r]"},
    {", V: Any #any = Array[box->Y]", "Array[Y]", "[r]"},
    {", V: Any #any = Array[Q->Array[Y]]", "Array[Y]", "[r]"},
    {", V: Any #any = Array[Y]", "Array[V]", "[]"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type Nest[X] is (None | Array[(X, Nest[X])])\n"
      "interface I[T: Any #any]\n"
      "  fun box m(t: T): None\n"
      "interface J[T: Any #any]\n"
      "  fun box n(t: T): None\n"
      "class D\n"
      "class Two[X: Any #any, Z: Any #any]\n"
      "class User[A: (U8 | U16), Q: D #read]\n"
      "  fun f[Y: Any #any = S[U8, String]") + row[0] +
      "](y: Y, z: (A | Y), w: " + row[1] + "): None =>\n"
      "    None\n"
      "  fun g(r: S[U8, U16], a: A) =>\n"
      "    f(r, iftype A <: U8 then U8(1) else r end, " + row[2] + ")\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// If the two types for Y differ, the two for V can still agree.
TEST_F(TypeArgInferenceTest, UndecidedCheck_TypeArgThatMayNotDependOnAnother)
{
  const char* defaults[] =
  {
    "S[U8, Y]",
    "{(Y): Y} val",
    "(Array[Y] | None)",
    "(I[Y] & J[Y])",
    "(S[U8, String], S[U8, Y])",
    "Two[S[U8, String], S[U8, Y]]"
  };

  for(const auto& def : defaults)
  {
    std::string src = std::string(
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "interface I[T: Any #any]\n"
      "  fun box m(t: T): None\n"
      "interface J[T: Any #any]\n"
      "  fun box n(t: T): None\n"
      "class Two[X: Any #any, Z: Any #any]\n"
      "class User[A: (U8 | U16)]\n"
      "  fun f[Y: Any #any = S[U8, String], V: Any #any = ") + def +
      "](y: Y,\n"
      "    z: (A | Y), w: Array[V]): None\n"
      "  =>\n"
      "    None\n"
      "  fun g(r: S[U8, U16], a: A) =>\n"
      "    f(r, iftype A <: U8 then U8(1) else r end, [])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_2(src.c_str(),
      "could not infer the type arguments of 'f' from this call's arguments",
      "an empty array literal must specify the element type");
  }
}

// As in UndecidedCheck_OnlyTheTypeThatMayAgree. The types for V have the same
// parts as the ones for Y, but they are written in another way.
TEST_F(TypeArgInferenceTest, UndecidedCheck_SamePartsWrittenDifferently)
{
  // The default and the type argument for V.
  const char* rows[][2] =
  {
    {"(S[U8, String], U8)", "Pair"},
    {"Old", "S[U8, U16]"},
    {"Old", "New"},
    {"(Old, U8)", "(S[U8, U16], U8)"},
    {"Array[(S[U8, String], U8)]", "WithU8[S[U8, U16]]"},
    {"WithU8[S[U8, String], U8]", "WithU8[S[U8, U16]]"},
    {"Nest[S[U8, String]]", "Nest[S[U8, U16]]"},
    {"Array[S[U8, String] iso]", "Array[S[U8, U16] iso]"},
    {"Array[ArrOf[S[U8, String]] val]", "Array[Array[S[U8, U16]] val]"},
    {"Array[P->I[S[U8, String]] val]", "Array[I[S[U8, U16]] val]"},
    {"(Array[S[U8, String]] | None)", "(None | Array[S[U8, U16]])"},
    {"(I[S[U8, String]] & K)", "(K & I[S[U8, U16]])"},

    // Nothing uses the second type argument as a constraint.
    {"Nest2[S[U8, String], (V1 | V1)]", "Nest2[S[U8, U16], V1]"},
    {"Lambda[S[U8, String], (V1 | V1)]", "Lambda[S[U8, U16], V1]"},
    {"Generic[S[U8, String], (V1 | V1)]", "Generic[S[U8, U16], V1]"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "type S[X: Any val, Z] is (None | {ref[Y: X](Y): Array[S[Y, Z]]} ref)\n"
      "type Pair is (S[U8, U16], U8)\n"
      "type Old is S[U8, String]\n"
      "type New is S[U8, U16]\n"
      "type WithU8[X, Z = U8] is Array[(X, Z)]\n"
      "type ArrOf[X] is Array[X]\n"
      "type Nest[X] is (None | Array[(X, Nest[X])])\n"
      "type Nest2[X, W: Any val] is (None | Array[(X, W, Nest2[X, W])])\n"
      "type Lambda[X, W: Any val] is {(X, W): None} ref\n"
      "type Generic[X, W: Any val] is {[T](X, W, T): None} ref\n"
      "class val V1\n"
      "  new val create() => None\n"
      "interface I[T: Any #any]\n"
      "  fun box m(t: T): None\n"
      "interface K\n"
      "  fun box k(): None\n"
      "class D\n"
      "class User[A: (U8 | U16), P: D #read]\n"
      "  fun f[Y: Any #any = S[U8, String], V: Any #any = ") + row[0] + "](\n"
      "    y: Y, z: (A | Y), w: Array[Y], v: Array[V], zv: (A | V)): None\n"
      "  =>\n"
      "    None\n"
      "  fun g(r: S[U8, U16], a: A, v: Array[" + row[1] + "], e: " + row[1] +
      ") =>\n"
      "    f(r, iftype A <: U8 then U8(1) else r end, [r], v,\n"
      "      iftype A <: U8 then U8(1) else consume e end)\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// ponyc can't compare the S types in the two types for Y. The rest of the two
// is the same type, and it doesn't matter how the program writes it.
TEST_F(TypeArgInferenceTest, UndecidedCheck_OtherPartWrittenDifferently)
{
  const char* rows[][2] =
  {
    {"(U8, S[U8, String])", "D[S[U8, U16]]"},
    {"(U8, S[U8, String])", "D[S[U8, U16], U8]"},
    {"(((String, W) | (String, H)), S[U8, String])",
      "Array[((String, (W | H)), S[U8, U16])]"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) +
      "interface val W\n"
      "  fun area(width: U8, height: U8): U8\n"
      "interface val H\n"
      "  fun area(height: U8, width: U8): U8\n"
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type D[X: Any #any, Z: Any #any = U8] is Array[(Z, X)]\n"
      "primitive Op\n"
      "  fun f[X: Any #share = C val, Y: Any #any = " + row[0] + "](x: X,\n"
      "    y: Array[Y], z: " Z_TYPE ", w: Array[Y]) =>\n"
      "    None\n"
      "primitive User\n"
      "  fun g(r: " + row[1] + ") =>\n"
      "    Op.f(C, r, O, [])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_2(src.c_str(),
      "could not infer the type arguments of 'f' from this call's arguments",
      "an empty array literal must specify the element type");
  }
}

// Whether the two types for Y agree doesn't change the result, and neither does
// whether the two for W do. But ponyc needs one more check without an answer
// for each. Then there can be more combinations than it tries.
TEST_F(TypeArgInferenceTest, UndecidedCheck_TypeArgsMayAgree_Limit)
{
  const struct { int count; bool has_w; bool fits; } rows[] =
  {
    {5, false, true},
    {6, false, false},
    {4, true, true},
    {5, true, false}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type OldY is S[U8, String]\n"
      "type NewY is S[U8, U16]\n"
      "type OldW is S[U8, Bool]\n"
      "type NewW is S[U8, U32]\n";
    std::string typeparams = "A: Any val, B: Any val = E, Y: Any #any = OldY";
    std::string params = "a: A, b: B, y: Y, z: (Q | Y), v: Array[Y]";
    std::string args = "e, e, r, iftype Q <: U8 then U8(1) else r end, [r]";

    if(row.has_w)
    {
      typeparams += ", W: Any #any = OldW";
      params += ", w: W, zw: (Q | W), vw: Array[W]";
      args += ", s, iftype Q <: U8 then U8(1) else s end, [s]";
    }

    for(int i = 0; i < row.count; i++)
    {
      std::string n = std::to_string(i);
      src += "primitive T" + n + "\n";
      typeparams += ", Q" + n + ": E = Nested[(T" + n + ", B)]";
      params += ", q" + n + ": Q" + n;
      args += ", e";
    }

    src += "class User[Q: (U8 | U16)]\n  fun f[" + typeparams + "](" + params +
      "): None => None\n  fun g(r: NewY, s: NewW, e: E) =>\n    f(" + args +
      ")\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.fits ? NULL :
      "could not infer the type arguments of 'f' from this call's arguments"));
  }
}

// ponyc can't compare the two types for A, or the two for B. In some rows, the
// types for A contain the ones for B.
TEST_F(TypeArgInferenceTest, UndecidedCheck_SeveralTypesThatMayAgree)
{
  const struct { const char* params; const char* arg_a; const char* arg_b;
    const char* w_type; const char* w; } rows[] =
  {
    {"A: Any #any = S[U8, String], B: Any #any = S[U8, Bool], "
      "V: Any #any = (A, B)", "S[U8, U16]", "S[U8, U32]", "Array[V]", "[]"},
    {"A: Any #any = S[U8, String], B: Any #any = S[U8, String], "
      "V: Any #any = Array[(B, A)]", "S[U8, U16]", "S[U8, U32]",
      "Array[(A, B)]", "[(ra, rb)]"},
    {"A: Any #any = (S[U8, String], S[U16, String]), "
      "B: Any #any = S[U8, String], V: Any #any = Array[A]",
      "(S[U8, U16], S[U16, U16])", "S[U8, U16]", "Array[V]", "[]"},
    {"B: Any #any = S[U8, String], "
      "A: Any #any = (S[U8, String], S[U16, String]), "
      "V: Any #any = Array[A]",
      "(S[U8, U16], S[U16, U16])", "S[U8, U16]", "Array[V]", "[]"},
    {"A: Any #any = S[U8, S[U8, String]], B: Any #any = S[U8, String]",
      "S[U8, S[U8, S[U8, String]]]", "S[U8, S[U8, S[U8, String]]]",
      "Array[(A, B)]", "[(ra, rb)]"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "class User[Q: (U8 | U16)]\n"
      "  fun f[") + row.params + "](a: A, b: B, za: (Q | A), zb: (Q | B),\n"
      "    w: " + row.w_type + "): None\n"
      "  =>\n"
      "    None\n"
      "  fun g(ra: " + row.arg_a + ", rb: " + row.arg_b + ", q: Q) =>\n"
      "    f(where a = ra, b = rb,\n"
      "      za = iftype Q <: U8 then U8(1) else ra end,\n"
      "      zb = iftype Q <: U8 then U8(1) else rb end, w = " + row.w + ")\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// The two types for Y differ, because W and H do. In the first two rows, V has
// the same two types in it, but not in the same place, or in a place that F
// doesn't use. So V's two types don't have to differ, and ponyc can't tell
// whether they do.
TEST_F(TypeArgInferenceTest, UndecidedCheck_SamePartInAnotherPlace)
{
  const char* rows[][2] =
  {
    {"((S[U8, String], W), (S[U8, U16], H))",
      "((S[U8, U16], W), (S[U8, U16], H))"},
    {"F[(S[U8, String], W), (S[U8, String], W)]",
      "F[(S[U8, U16], H), (S[U8, U16], W)]"},

    // Only the second one has a member that the other doesn't have. So their
    // members don't show that they agree.
    {"(S[U8, String] | S[U8, String] | U8)",
      "(S[U8, String] | U8 | S[U8, U16])"},
    {"(I[S[U8, String]] & I[S[U8, String]] & K)",
      "(I[S[U8, String]] & K & I[S[U8, U16]])"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) +
      "interface val W\n"
      "  fun area(width: U8, height: U8): U8\n"
      "interface val H\n"
      "  fun area(height: U8, width: U8): U8\n"
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type F[X, Z] is Array[Z]\n"
      "interface I[T: Any #any]\n"
      "  fun box m(t: T): None\n"
      "interface K\n"
      "  fun box k(): None\n"
      "primitive Op[P: Any #any, Q: Any #any]\n"
      "  fun f[X: Any #share = C val, Y: Any #any = P, V: Any #any = Q](x: X,\n"
      "    y: Y, v: V, z: (E1[X] iso | E2[X] tag | Y | V), w: Array[V]) =>\n"
      "    None\n"
      "primitive User\n"
      "  fun g(y: (S[U8, U16], H), v: " + row[1] + ") =>\n"
      "    Op[(S[U8, String], W), " + row[0] + "].f(C, y, v, O, [v])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "could not infer the type arguments of 'f' from this call's arguments",
      "ponyc can't tell whether to use C val or C tag for 'X'"));
  }
}

// I doesn't use its T, so ponyc treats an I[Q] and an I[Q box] as the same
// type. It can't compare the two S types next to them, so it can't tell whether
// the two types for Y are the same.
TEST_F(TypeArgInferenceTest, UndecidedCheck_InterfaceWithUnusedTypeArg)
{
  const char* rows[][2] =
  {
    {"(I[Q], S[U8, String])", "(I[Q box], S[U8, U16])"},
    {"I2[Q, S[U8, String]]", "I2[Q box, S[U8, U16]]"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) +
      "class D\n"
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "interface I[T: Any #any]\n"
      "  fun box m(): None\n"
      "interface I2[T: Any #any, U: Any #any]\n"
      "  fun box m(u: U): None\n"
      "primitive Op[P: Any #any]\n"
      "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
      "    z: " Z_TYPE ", w: Array[Y]) =>\n"
      "    None\n"
      "class User[Q: D #read]\n"
      "  fun g(r: " + row[1] + ") =>\n"
      "    Op[" + row[0] + "].f(C, r, O, [r])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "could not infer the type arguments of 'f' from this call's arguments",
      "ponyc can't tell whether to use C val or C tag for 'X'"));
  }
}

// ponyc doesn't match the M of one lambda type with the N of the other. So the
// two viewpoints have different origins, and X isn't its default, C val. When
// https://github.com/ponylang/ponyc/issues/9633 is fixed, X can be a C val.
TEST_F(TypeArgInferenceTest, DefaultDropped_ViewpointsOfOtherOrigins)
{
  std::string src = std::string(loose_x_types) +
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "primitive Op[P: Any #any]\n"
    "  fun f[X: Any #share = C val, Y: Any #any = P](x: X, y: Y,\n"
    "    z: " Z_TYPE ", w: Array[Y]): Array[X]\n"
    "  =>\n"
    "    Array[X]\n"
    "class User\n"
    "  fun g(r: {[N: (Key val & Boxed val)](N->Foo ref): None} val) =>\n"
    "    let x: Array[C tag] =\n"
    "      Op[{[M: (Key val & Boxed val)](M->Foo ref): None} val]\n"
    "        .f(C, r, O, [r])\n";
  TEST_COMPILE(src.c_str());
}

// ponyc can't compare the two types for Y. But the two for W differ, so the two
// for V do too, and X isn't its default, C val.
TEST_F(TypeArgInferenceTest, DefaultDropped_OtherPartUndecided)
{
  std::string src = std::string(loose_x_types) +
    "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
    "interface I[T: Any #any]\n"
    "  fun box m(): None\n"
    "primitive Op\n"
    "  fun f[X: Any #share = C val, Y: Any #any = S[U8, String],\n"
    "    W: Any #any = I[X], V: Any #any = (Y, W)](x: X, y: Y,\n"
    "    z: " Z_TYPE ", v: Array[V]): Array[X]\n"
    "  =>\n"
    "    Array[X]\n"
    "primitive User\n"
    "  fun g(r: S[U8, U16]) =>\n"
    "    let x: Array[C tag] = Op.f(C, r, O, [])\n";
  TEST_COMPILE(src.c_str());
}

// ponyc can't even tell whether the two types for Y are subtypes of each other.
// Y has only its default, which depends on X.
TEST_F(TypeArgInferenceTest, UndecidedCheck_TypeArgsMayNotBeEquivalent)
{
  std::string src = std::string(loose_x_types) +
    "type Grow[X, Z] is (None | {(X): Array[Grow[Array[X], Z]]})\n"
    "primitive Op\n"
    "  fun f[X: Any #share = C val, Y: Any #any = Grow[U8, X]](x: X,\n"
    "    z: " Z_TYPE ", w: Array[Y]) => None\n"
    "primitive User\n"
    "  fun g() => Op.f(C, O, [None])\n";
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "could not infer the type arguments of 'f' from this call's arguments",
    "ponyc can't tell whether Grow[U8 val, C val] and Grow[U8 val, C tag] are "
    "the same type"));
}

// ponyc needs an answer to two checks of the same types: whether one is a
// subtype of the other, and whether they are the same. A yes to the first isn't
// one to the second.
TEST_F(TypeArgInferenceTest, UndecidedCheck_SubtypeMayNotBeTheSame)
{
  const char* src =
    "type Grow[X, Z] is (None | {(X): Array[Grow[Array[X], Z]]})\n"
    "primitive Op\n"
    "  fun f[Y: Any #any = Grow[U8, String]](y: Y): None => None\n"
    "  fun g(r: Grow[U8, U16]) => f(r)\n";
  TEST_ERRORS_1(src,
    "could not infer the type arguments of 'f' from this call's arguments");
}

// The two viewpoints have the same origin. The union names two type parameters,
// in another order in each viewpoint.
TEST_F(TypeArgInferenceTest, DefaultKept_ViewpointOfUndecidedAlias)
{
  const char* src =
    "type Num is U16\n"
    "type Grow[X, Z] is (None | {ref(X): Array[Grow[Array[X], Z]]} ref)\n"
    "class Origin\n"
    "class K[X: Any #any*]\n"
    "class User[T: Origin iso, B: Any #any, D: Any #any]\n"
    "  fun f[Y: Any #any* = T^->(Array[Grow[U8, Num]], (B | D))](y: K[Y]) =>\n"
    "    None\n"
    "  fun g(r: K[T^->(Array[Grow[U8, U16]], (D | B))]) => f(r)\n";
  DO(check_default_row(src, NULL));
}

// Only one of the two types for Y is an alias at each level. The work must not
// double with each level.
TEST_F(TypeArgInferenceTest, UndecidedCheck_NestedAliasesTakeLittleWork)
{
  std::string src =
    "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
    "type A0 is ((S[U8, String], S[U8, String]),\n"
    "  (S[U8, String], S[U8, String]))\n"
    "type B0 is (S[U8, U16], S[U8, U16])\n";

  for(int i = 1; i <= 16; i++)
  {
    for(std::string name : {"A", "B"})
    {
      std::string below = name + std::to_string(i - 1);
      std::string pair = "(" + below + ", " + below + ")";
      src += "type " + name + std::to_string(i) + " is (" + pair + ", " +
        pair + ")\n";
    }
  }

  src +=
    "class User[A: (U8 | U16)]\n"
    "  fun f[Y: Any #any = A16](y: Array[Y], z: (A | Array[Y]),\n"
    "    w: Array[Y]): None\n"
    "  =>\n"
    "    None\n"
    "  fun g(r: Array[(B16, B16)]) =>\n"
    "    f(r, iftype A <: U8 then U8(1) else r end, [])\n";
  TEST_COMPILE(src.c_str());
}

// ponyc can't tell whether the two types for Y agree. But if X were a C tag, W
// wouldn't meet its constraint. So X keeps its default, C val.
TEST_F(TypeArgInferenceTest, UndecidedCheck_OtherResultBreaksConstraint)
{
  std::string src = std::string(loose_x_types) +
    "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
    "primitive Op[P: Any #any]\n"
    "  fun f[X: Any #share = C val, W: Array[X] = Array[C val],\n"
    "    Y: Any #any = P](x: X, y: Y, z: " Z_TYPE ", w: Array[Y]): Array[X]\n"
    "  =>\n"
    "    Array[X]\n"
    "primitive User\n"
    "  fun g(r: S[U8, U16]) =>\n"
    "    let x: Array[C val] = Op[S[U8, String]].f(C, r, O, [r])\n";
  TEST_COMPILE(src.c_str());
}

// ponyc can't compare two Grow types with different type arguments. The two for
// Y have the same ones, but the program writes them in another way.
TEST_F(TypeArgInferenceTest, DefaultKept_SameTypeArgsOfUndecidedAlias)
{
  const struct { const char* def; const char* params; const char* args; }
    rows[] =
  {
    {"Grow[U8, H[X]]", "x: X, z: " Z_TYPE ", w: Array[Y]", "C, O, []"},
    {"Grow[U8, U16]", "x: X, y: Y, z: " Z_TYPE ", w: Array[Y]", "C, r, O, [r]"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) +
      "type H[X] is U16\n"
      "type Num is U16\n"
      "type Grow[X, Z] is (None | {(X): Array[Grow[Array[X], Z]]})\n"
      "primitive Op\n"
      "  fun f[X: Any #share = C val, Y: Any #any = " + row.def + "](\n"
      "    " + row.params + "): Array[X]\n"
      "  =>\n"
      "    Array[X]\n"
      "primitive User\n"
      "  fun g(r: Grow[U8, Num]) =>\n"
      "    let x: Array[C val] = Op.f(" + row.args + ")\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// A constructor's own type parameter M has a default. If that depends on Y, it
// matters whether the two types for Y are the same.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ConstructorTypeParamDependsOnIt)
{
  const struct { const char* def; const char* type; bool ok; } rows[] =
  {
    {"U8", "U8", true},
    {"Array[Y]", "Array[S[U8, U16]]", false}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(loose_x_types) +
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "class K[X: Any #share = C val, Y: Any #any = S[U8, String]]\n"
      "  new create[M: Any #any = " + row.def + "](x: X, y: Y,\n"
      "    z: " Z_TYPE ", m: M)\n"
      "  =>\n"
      "    None\n"
      "primitive User\n"
      "  fun g(r: S[U8, U16], m: " + row.type + ") =>\n"
      "    let x: K[C val, S[U8, U16]] = K(C, r, O, m)\n"
      "    None\n";
    SCOPED_TRACE(src);

    if(row.ok)
    {
      DO(check_default_row(src, NULL));
    } else {
      TearDown();
      SetUp();
      DO(test_expected_error_with_frame(src.c_str(), "expr",
        "could not infer the type arguments of 'K' from this call's arguments",
        "ponyc can't tell whether to use C val or C tag for 'X'"));
    }
  }
}

// As in UndecidedCheck_TypeArgsMayAgree, for a call with many type parameters.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ManyTypeParams)
{
  const struct { const char* w; const char* w_arg; const char* x; } rows[] =
  {
    {"Array[(X, Y)]", "[(recover tag C end, r)]", "C tag"},
    {"None", "None", "C val"},
    {"Array[Y]", "[r]", NULL}
  };

  for(const auto& row : rows)
  {
    std::string typeparams;

    for(int i = 0; i < 17; i++)
      typeparams += "F" + std::to_string(i) + ": Any val = U8, ";

    std::string src = std::string(loose_x_types) +
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "primitive Op\n"
      "  fun f[" + typeparams + "X: Any #share = C val,\n"
      "    Y: Any #any = S[U8, String]](x: X, y: Y, z: " Z_TYPE ",\n"
      "    w: " + row.w + "): Array[X]\n"
      "  =>\n"
      "    Array[X]\n"
      "primitive User\n"
      "  fun g(r: S[U8, U16]) =>\n"
      "    let x: Array[" + ((row.x != NULL) ? row.x : "C tag") + "] =\n"
      "      Op.f(C, r, O, " + row.w_arg + ")\n"
      "    None\n";
    SCOPED_TRACE(src);

    if(row.x != NULL)
    {
      DO(check_default_row(src, NULL));
    } else {
      TearDown();
      SetUp();
      DO(test_expected_error_with_frame(src.c_str(), "expr",
        "could not infer the type arguments of 'f' from this call's arguments",
        "ponyc can't tell whether S[U8 val, String val] and "
        "S[U8 val, U16 val] are the same type"));
    }
  }
}

// ponyc can't tell whether the two types for Y agree. Only in the last row can
// that change the result. The constraints rule out the defaults of the Qs, and
// each of those needs a check without an answer. So there are as many
// combinations of answers as ponyc tries, and one more check is too many.
TEST_F(TypeArgInferenceTest, UndecidedCheck_TypeArgsMayAgree_Combinations)
{
  const struct { const char* w; const char* w_arg; const char* v;
    const char* v_arg; const char* x; } rows[] =
  {
    // Every argument that depends on Y fits both types.
    {"None", "None", "None", "None", "C val"},

    // ponyc can't check the array literal for X, and X is known to differ. So
    // it doesn't matter that ponyc can't check the one for Y either.
    {"Array[X]", "[recover tag C end]", "Array[Y]", "[r]", "C tag"},

    // The C tag doesn't fit the default for X. That rules out the result with
    // the default.
    {"((X, U8) | None)", "(recover tag C end, 1)", "Array[Y]", "[r]", "C tag"},

    // The call doesn't accept a C tag for X. That rules out the result without
    // the default, and ponyc doesn't have to know that the other one fits.
    {"(G[X] | None)", "G[C val]", "Array[Y]", "[r]", "C val"},

    // X depends on whether the two types for Y are the same.
    {"None", "None", "Array[Y]", "[r]", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) + loose_x_types +
      "class val G[T: Any #any]\n"
      "  new val create() => None\n"
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n";
    std::string typeparams = "X: Any #share = C val, A: Any val, "
      "B: Any val = E, Y: Any #any = S[U8, String]";
    std::string params = std::string("x: X, a: A, b: B, w: ") + row.w +
      ", y: Y, z: " Z_TYPE ", v: " + row.v;
    std::string args = std::string("C, e, e, ") + row.w_arg + ", r, O, " +
      row.v_arg;

    for(int i = 0; i < 6; i++)
    {
      std::string n = std::to_string(i);
      src += "primitive T" + n + "\n";
      typeparams += ", Q" + n + ": E = Nested[(T" + n + ", B)]";
      params += ", q" + n + ": Q" + n;
      args += ", e";
    }

    src += "primitive P\n  fun f[" + typeparams + "](" + params +
      "): (X | None) => None\n  fun g(r: S[U8, U16], e: E) =>\n"
      "    let x: (" + ((row.x != NULL) ? row.x : "C val") +
      " | None) = f(" + args + ")\n    None";
    SCOPED_TRACE(src);

    if(row.x != NULL)
    {
      DO(check_default_row(src, NULL));
    } else {
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(),
        "could not infer the type arguments of 'f' from this call's "
        "arguments");
    }
  }
}

#undef Z_TYPE

// W and H are subtypes of each other, but they aren't the same type.
TEST_F(TypeArgInferenceTest, ArraysWithGenericLambdaInsideItself)
{
  for(bool same : {true, false})
  {
    std::string src = std::string(
      "interface val W\n  fun area(w: U8, h: U8): U8\n"
      "interface val H\n  fun area(h: U8, w: U8): U8\n"
      "type Ph[Z] is U8\n"
      "type L[X] is {[Y](Y, U8): X}\n"
      "primitive P\n"
      "  fun f[T](x: Array[T], y: Array[T]) => None\n"
      "class C\n"
      "  fun apply(x: Array[L[L[W]]],\n"
      "    y: Array[{[Y](Y, U8): {[Z](Z, Ph[Y]): ") + (same ? "W" : "H") +
      "}}])\n"
      "  =>\n"
      "    P.f(x, y)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(same)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(),
        "the arguments give conflicting types for type parameter 'T'");
    }
  }
}

// If an O is a Never[None], Y keeps its default, P. If it isn't, Y is the type
// of `y`.
TEST_F(TypeArgInferenceTest, UndecidedCheck_EquivalentResultsDontAgree)
{
  const struct { const char* user; const char* info; } rows[] =
  {
    // Q is a val, so a val->Q is the same type.
    {"class User[Q: Any val]\n"
      "  fun g(r: val->Q) => Op[Q].f(r, O)\n", NULL},

    // Q is a ref, so a box->Q is a box.
    {"class User[Q: Foo ref]\n"
      "  fun g(r: Q box) => Op[box->Q].f(r, O)\n", NULL},

    // In the iftype, Q and U8 are equivalent, but they aren't the same type.
    {"class User[Q: (U8 | String)]\n"
      "  fun g() =>\n"
      "    iftype Q <: U8 then Op[Q].f(U8(1), O) end\n",
      "ponyc can't tell whether to use Q val or U8 val for 'Y'"},

    // Each constraint names the Y of the lambda type around it, so ponyc can't
    // tell if these are the same.
    {"class User\n"
      "  fun g(r: S[U8, U16]) => Op[S[U8, String]].f(r, O)\n",
      "ponyc can't tell whether to use S[U8 val, String val] or "
      "S[U8 val, U16 val] for 'Y'"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "class Foo\n"
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "interface tag Never[T: Any #any]\n"
      "  fun tag go(y: U8): Never[Never[T]]\n"
      "interface iso HasA\n"
      "  fun box a(): None\n"
      "class O\n"
      "  new iso create() => None\n"
      "  fun box a(): None => None\n"
      "  fun tag go(y: U8): O tag => this\n"
      "primitive Op[P: Any #any]\n"
      "  fun f[Y: Any #any = P](y: Y, z: (HasA | Never[None] | Y)) =>\n"
      "    None\n") + row.user;
    SCOPED_TRACE(src);

    if(row.info == NULL)
    {
      DO(check_default_row(src, NULL));
    } else {
      TearDown();
      SetUp();
      DO(test_expected_error_with_frame(src.c_str(), "expr",
        "could not infer the type arguments of 'f' from this call's arguments",
        row.info));
    }
  }
}

// ponyc can't always tell whether a literal argument fits a default. Each row
// gives the two choices and the reason in the error, or NULL if the call
// compiles.
TEST_F(TypeArgInferenceTest, UndecidedCheck_Literal)
{
  const char* error =
    "could not infer the type arguments of 'f' from this call's arguments";

  const struct { const char* method; const char* call; const char* choice;
    const char* reason; } rows[] =
  {
    {"fun f[X: Any val = (Nested[None] | String)](x: X, y: X) => None",
      "f(s, 1)", "use (Nested[None val] val | String val) or String val",
      "which number types are subtypes of (Nested[None val] val | String val)"},
    {"fun f[X: Any val = (Nested[None] | String)](x: X, y: X) => None",
      "f(1, s)", "use (Nested[None val] val | String val) or String val",
      "which number types are subtypes of (Nested[None val] val | String val)"},
    {"fun f[X: Any val = (Nested[None] | F32)](x: X, y: X) => None",
      "f(F32(2), 1.5)", "use (Nested[None val] val | F32 val) or F32 val",
      "which number types are subtypes of (Nested[None val] val | F32 val)"},
    {"fun f[X: Any val = (Nested[None] | U16)](x: X, y: (X, String)) => None",
      "f(u, (1, s))", "use (Nested[None val] val | U16 val) or U16 val for 'X'",
      "which number types are subtypes of"},

    // Only a U8 has an `add` like the one of Nested, so the literal is one.
    {"fun f[X: Any val = (Nested[None] | U8)](x: X, y: X) => None",
      "f(U8(1), 1)", NULL, NULL},

    // Another branch has a type that the literal can get.
    {"fun f[X: Any val = (Nested[None] | U16)](x: X, y: (X | None)) => None",
      "f(u, iftype Q <: U8 then 1 else u end)",
      "use (Nested[None val] val | U16 val) or U16 val for 'X'",
      "which number types are subtypes of"},

    // The type argument is written.
    {"fun f[X: Any val = (Nested[None] | U16)](x: X, y: (X | None)) => None",
      "f[U16](u, iftype Q <: U8 then 1 else u end)", NULL, NULL},

    // One number type is enough, and a String isn't one.
    {"fun f[X: Any val = (U8 | String)](x: X, y: X) => None", "f(s, 1)", NULL,
      NULL},
    {"fun f[X: Any val = (Bool | U16)](x: X, y: X) => None", "f(u, 1)", NULL,
      NULL},

    // The second 1 is known not to fit the default, so the call can't keep it.
    {"fun f[X: Any val = ((Nested[None] | U16), (U8 | U16))]\n"
      "    (x: X, y: X) => None",
      "f((u, u), (1, 1))", NULL, NULL},
    {"fun f[X: Any val = ((Nested[None] | U16), (U8 | U16))]\n"
      "    (x: X, y: X) => None",
      "f((u, u), (1, u))", "ponyc can't tell whether to use",
      "which number types are subtypes of ((Nested[None val] val | U16 val), "}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) + "primitive P\n  " +
      row.method + "\n  fun g[Q: (U8 | String)](u: U16, s: String) =>\n    " +
      row.call + "\n    None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.choice == NULL)
    {
      TEST_COMPILE(src.c_str());
      continue;
    }

    DO(test_expected_error_with_frame(src.c_str(), "expr", error, row.choice));
    DO(check_frame_contains(0, row.reason));
  }
}

// The receiver can't return a C ref, so each type parameter gets the type of
// its argument whether or not the literals fit its default. If each literal
// were a check of its own, there would be too many.
TEST_F(TypeArgInferenceTest, UndecidedCheck_NumberLiteralsAreOneCheck)
{
  const struct { const char* type; const char* suffix; } lits[] =
  {
    {"U16", ""},
    {"F32", ".5"}
  };

  for(const auto& lit : lits)
  {
    std::string typeparams;
    std::string params;
    std::string args;
    std::string results;
    std::string values;
    std::string targets;

    for(const char* name : {"X", "Y", "Z"})
    {
      std::string t = name;
      std::string n = (t == "X") ? "x" : ((t == "Y") ? "y" : "z");
      typeparams += ", " + t + ": Any #any = (A | C ref | Nested[None])";
      params += ", " + n + ": " + t;
      args += ", iftype A <: Bool then true else a end";
      results += ((t == "X") ? "" : ", ") + t;
      values += ((t == "X") ? "consume " : ", consume ") + n;
      targets += ((t == "X") ? "let " : ", let ") + n + ": (A | Bool)";
    }

    for(const char* name : {"X", "Y", "Z"})
    {
      for(int i = 0; i < 4; i++)
      {
        std::string n = std::to_string(i);
        params += std::string(", ") + ((name[0] == 'X') ? "x" :
          ((name[0] == 'Y') ? "y" : "z")) + n + ": (" + name + " | " +
          lit.type + ")";
        args += ", " + n + lit.suffix;
      }
    }

    std::string src = std::string(undecided_types) +
      "class C\n"
      "  new create() => None\n"
      "class R\n"
      "  new create() => None\n"
      "  fun ref f[A: Any val" + typeparams + "]\n"
      "    (a: A" + params + "): (" + results + ")\n"
      "  =>\n"
      "    (" + values + ")\n"
      "primitive P\n"
      "  fun g[A: (Bool | String)](a: A) =>\n"
      "    let r: R iso = recover iso R end\n"
      "    (" + targets + ") = r.f(a" + args + ")\n"
      "    None\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

// ponyc can't tell whether the first parts of the tuples fit the default. A
// last argument of `(1, 1)` is known not to fit it, so the others don't matter.
// If each tuple before it were a check of its own, there would be too many.
// With `(1, u)`, no argument is known not to fit, and the call is an error.
TEST_F(TypeArgInferenceTest, UndecidedCheck_LiteralKnownNotToFitComesLast)
{
  std::string params;
  std::string args;

  for(int i = 0; i < 12; i++)
  {
    params += ", y" + std::to_string(i) + ": (X | (U16, Bool))";
    args += ", (1, true)";
  }

  const struct { const char* last; bool ok; } rows[] =
  {
    {"(1, 1)", true},
    {"(1, u)", false}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "primitive P\n"
      "  fun f[X: Any val = ((Nested[None] | U16), (U8 | U16))]\n"
      "    (x: X" + params + ", z: X) => None\n"
      "  fun g(u: U16) =>\n"
      "    f((u, u)" + args + ", " + row.last + ")\n"
      "    None";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.ok ? NULL :
      "could not infer the type arguments of 'f' from this call's arguments"));
  }
}

// It can be slow to find out that ponyc can't tell whether a literal fits. The
// limit on the work fails if each of the resolutions of the call does it again.
TEST_F(TypeArgInferenceTest, UndecidedCheck_LiteralsTakeLittleWork)
{
  std::string params;
  std::string args;

  for(int i = 0; i < 10; i++)
  {
    std::string n = std::to_string(i);
    params += ", x" + n + ": (X | U16)";
    args += ", recover val " + n + " end";
  }

  std::string src = std::string(undecided_types) +
    "class C\n"
    "  new create() => None\n"
    "class R\n"
    "  new create() => None\n"
    "  fun ref f[A: Any val, X: Any #any = (A | C ref | Nested[None])]\n"
    "    (a: A, x: X" + params + "): X => consume x\n"
    "primitive P\n"
    "  fun g[A: (Bool | String)](a: A) =>\n"
    "    let r: R iso = recover iso R end\n"
    "    let z: (A | Bool) =\n"
    "      r.f(a, iftype A <: Bool then true else a end" + args + ")\n"
    "    None\n";
  SCOPED_TRACE(src);

  size_t before = subtype_work_count();
  subtype_count_work(true);
  test_compile(src.c_str(), "expr");
  subtype_count_work(false);
  ASSERT_FALSE(HasFatalFailure());
  ASSERT_LT(subtype_work_count() - before, (size_t)1000000);
}

static const char* const undecided_boxes =
  "interface val Other[T: Any #any]\n"
  "  fun add(y: U8): Other[Other[T]]\n"
  "interface val Make\n"
  "  new val create()\n"
  "class val Box[A: Any #any]\n"
  "  new val create() => None\n"
  "type Boxes is (Box[Nested[None]] | Box[Other[None]])\n"
  "type Same is (Box[Nested[None]] | Box[Nested[None]])\n"
  "type Differ is (Box[U8] | Box[U16])\n";

// A needs a concrete type argument, so B and C have the same one. So a union of
// them is one concrete type. D can have another one.
TEST_F(TypeArgInferenceTest, WrittenTypeArg_UnionWithASubtypeIsConcrete)
{
  const struct { const char* type; const char* error; } rows[] =
  {
    {"(A | B)", NULL},
    {"(B | A)", NULL},
    {"(A | B | C)", NULL},
    {"(B | C | A)", NULL},
    {"(C | A | B)", NULL},
    {"(B | C)", NULL},
    {"(B | D)", "a constructable constraint can only be fulfilled by a "
      "concrete type argument"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "interface val Make\n"
      "  new val create()\n"
      "class val Need[T: Make val]\n"
      "  new val create() => None\n"
      "primitive P\n"
      "  fun f[A: Make val, B: A, C: A, D: Make val](x: Need[") + row.type +
      "]) => None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// It can be slow to find out that ponyc can't tell whether two types are the
// same. The limit on the work fails if each type in a union is compared with
// all the others.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ConcreteUnionTakesLittleWork)
{
  std::string types;
  std::string members;

  for(int i = 0; i < 16; i++)
  {
    std::string n = "Grow" + std::to_string(i);
    types += "interface val " + n + "[T: Any #any, U: Any #any]\n"
      "  fun add(y: U8): " + n + "[" + n + "[T, U], " + n + "[U, T]]\n";
    members += ((i == 0) ? "Box[" : " | Box[") + n + "[None, None]]";
  }

  std::string src = std::string(undecided_types) + undecided_boxes + types +
    "primitive P\n"
    "  fun f[X: Make val = (" + members + ")](x: X) => None\n"
    "  fun g(x: Box[Grow0[None, None]]) => f(x)\n";
  SCOPED_TRACE(src);

  const char* errors[] = {"could not infer the type arguments of 'f' from this "
    "call's arguments", NULL};
  size_t before = subtype_work_count();
  subtype_count_work(true);
  test_expected_errors(src.c_str(), "expr", errors);
  subtype_count_work(false);
  ASSERT_FALSE(HasFatalFailure());
  ASSERT_LT(subtype_work_count() - before, (size_t)2000000);
}

// The limit on the work fails if each of the resolutions of the call checks
// again whether a new object can become a val.
TEST_F(TypeArgInferenceTest, UndecidedCheck_NewObjectsTakeLittleWork)
{
  std::string params;
  std::string args;

  for(int i = 0; i < 20; i++)
  {
    params += ((i == 0) ? "x" : ", x") + std::to_string(i) + ": X";
    args += (i == 0) ? "C(b)" : ", C(b)";
  }

  std::string src = std::string(undecided_types) +
    "type B is (NT[None] tag | V ref)\n"
    "class C\n"
    "  new create(b: B) => None\n"
    "primitive P\n"
    "  fun f[X: (C box | C val) = C val](" + params + ") => None\n"
    "  fun g(b: B) => f(" + args + ")\n";
  SCOPED_TRACE(src);

  const char* errors[] = {"could not infer the type arguments of 'f' from this "
    "call's arguments", NULL};
  size_t before = subtype_work_count();
  subtype_count_work(true);
  test_expected_errors(src.c_str(), "expr", errors);
  subtype_count_work(false);
  ASSERT_FALSE(HasFatalFailure());
  ASSERT_LT(subtype_work_count() - before, (size_t)200000);
}

// A union is one concrete type only if all of its types are the same.
TEST_F(TypeArgInferenceTest, UndecidedCheck_UnionThatMayBeOneType)
{
  const char* of_f =
    "could not infer the type arguments of 'f' from this call's arguments";
  const char* of_names =
    "could not infer the type arguments of 'names' from this call's arguments";
  const char* of_make =
    "could not infer the type arguments of 'make' from this call's arguments";

  const struct { const char* call; const char* error; const char* choice; }
    rows[] =
  {
    {"P.f(b)", of_f, "ponyc can't tell whether to use Boxes or"},
    {"P.f[Box[Nested[None]]](b)", NULL, NULL},
    {"P.same(b)", NULL, NULL},
    {"P.differ(Box[U8])", NULL, NULL},

    // A Box[U8] is known to be another type than a Box[Nested[None]].
    {"P.three(b)", NULL, NULL},
    {"P.last(b)", NULL, NULL},
    {"W[Box[Nested[None]]](b)", NULL, NULL},

    // The default names another type parameter.
    {"P.names(n, b)", of_names, "ponyc can't tell whether to use"},

    // The type parameter is the constructor's own.
    {"W0.make(b)", of_make, "ponyc can't tell whether to use Boxes or"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) + undecided_boxes +
      "class W[X: Make val = Boxes]\n"
      "  new create(x: X) => None\n"
      "class W0\n"
      "  new make[X: Make val = Boxes](x: X) => None\n"
      "primitive P\n"
      "  fun f[X: Make val = Boxes](x: X) => None\n"
      "  fun same[X: Make val = Same](x: X) => None\n"
      "  fun differ[X: Make val = Differ](x: X) => None\n"
      "  fun three[X: Make val =\n"
      "    (Box[U8] | Box[Nested[None]] | Box[Other[None]])](x: X) => None\n"
      "  fun last[X: Make val =\n"
      "    (Box[Nested[None]] | Box[Other[None]] | Box[U8])](x: X) => None\n"
      "  fun names[A: Any #any, X: Make val = (Box[A] | Box[Other[None]])]\n"
      "    (a: A, x: X) => None\n"
      "  fun g(b: Box[Nested[None]], n: Nested[None]) =>\n"
      "    " + row.call + "\n    None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.error == NULL)
    {
      TEST_COMPILE(src.c_str());
      continue;
    }

    DO(test_expected_error_with_frame(src.c_str(), "expr", row.error,
      row.choice));
    DO(check_frame_contains(0, "whether all the types in"));
  }

  // If the inference fails for a class, its default is checked too, and that
  // gives a second error.
  std::string src = std::string(undecided_types) + undecided_boxes +
    "class W[X: Make val = Boxes]\n"
    "  new create(x: X) => None\n"
    "primitive P\n"
    "  fun g(b: Box[Nested[None]]) => W(b)";
  TearDown();
  SetUp();
  TEST_ERRORS_2(src.c_str(),
    "could not infer the type arguments of 'W' from this call's arguments",
    "a constructable constraint can only be fulfilled by a concrete type "
    "argument");
}

// Each method of an intersection that needs a concrete type counts if ponyc
// can't tell whether the type argument is one.
TEST_F(TypeArgInferenceTest, UndecidedCheck_IsectDefaultThatMayBeOneType)
{
  const char* not_concrete = "a constructable constraint can only be fulfilled "
    "by a concrete type argument";
  const char* of_n =
    "could not infer the type arguments of 'n' from this call's arguments";

  const struct { const char* type; const char* call; const char* error; }
    rows[] =
  {
    {"Boxes", "r.m()", not_concrete},
    {"Boxes", "r.n(b)", of_n},

    // Only the other method takes this default.
    {"Differ", "r.m()", NULL}
  };

  for(const auto& row : rows)
  {
    std::string type = row.type;
    std::string src = std::string(undecided_types) + undecided_boxes +
      "trait Need\n"
      "  fun m[X: Make val = " + type + "](): None\n"
      "  fun n[X: Make val = " + type + "](x: X): None\n"
      "trait Take\n"
      "  fun m[X: Any val = " + type + "](): None\n"
      "  fun n[X: Any val = " + type + "](x: X): None\n"
      "  fun only_take(): None\n"
      "primitive P\n"
      "  fun g(r: (Need & Take), b: Box[Nested[None]]) =>\n"
      "    " + row.call + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));

    if(row.error != NULL)
    {
      DO(check_frame_contains(0, "whether all the types in Boxes"));
      DO(check_frame_contains(0, "first assign the receiver to a variable"));
    }
  }
}

// Whether (M[Nested[B]] | M[Other[B]]) is one type is the same check with every
// capability. So no answer gives the call a wider one, and the type argument is
// the type of the argument.
TEST_F(TypeArgInferenceTest, UndecidedCheck_OneTypeWithEachCapability)
{
  const struct { const char* constraint; const char* cap; } rows[] =
  {
    {"Make2 #read", "ref"},
    {"Make2 #any", "val"}
  };

  for(const auto& row : rows)
  {
    std::string cap = row.cap;
    std::string head = std::string(undecided_types) +
      "interface val Other[T: Any #any]\n"
      "  fun add(y: U8): Other[Other[T]]\n"
      "interface Make2\n"
      "  new create()\n"
      "class M[T: Any #any]\n"
      "  new create() => None\n"
      "primitive Q\n"
      "primitive N\n"
      "class C[Y: " + row.constraint + "]\n"
      "  new create(y: Y) => None\n"
      "primitive P[B: Any val]\n"
      "  fun g(m: (M[Nested[B]] " + cap + " | M[Other[B]] " + cap + ")) =>\n"
      "    ";
    std::string never = head +
      "iftype B <: Q then iftype B <: N then C(m) end end\n";
    std::string runs = head + "C(m)\n    None\n";
    SCOPED_TRACE(head);
    DO(check_default_row(never, NULL));
    DO(check_default_row(runs, "a constructable constraint can only be "
      "fulfilled by a concrete type argument"));
    DO(check_frame_contains(0, "whether all the types in"));
  }
}

// The type arguments depend on the check in code that never runs too. But a
// call that writes either of the two compiles there.
TEST_F(TypeArgInferenceTest, UndecidedCheck_DefaultWhereCodeNeverRuns)
{
  const struct { const char* call; const char* error; } rows[] =
  {
    {"f(b)",
      "could not infer the type arguments of 'f' from this call's arguments"},
    {"f[(Box[Nested[B]] | Box[Other[B]])](b)", NULL},
    {"f[Box[Nested[B]]](b)", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) + undecided_boxes +
      "primitive M\n"
      "primitive N\n"
      "primitive P[B: Any val]\n"
      "  fun f[X: Make val = (Box[Nested[B]] | Box[Other[B]])](x: X) => None\n"
      "  fun g(b: Box[Nested[B]]) =>\n"
      "    iftype B <: M then iftype B <: N then " + row.call + " end end\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// Only `X` needs one concrete type, so `Y` keeps its default whatever the
// answer is.
TEST_F(TypeArgInferenceTest, UndecidedCheck_SameDefaultWithoutAConstructor)
{
  std::string src = std::string(undecided_types) + undecided_boxes +
    "primitive M\n"
    "primitive N\n"
    "type Bs[B: Any val] is (Box[Nested[B]] | Box[Other[B]])\n"
    "primitive P[B: Any val]\n"
    "  fun f[X: Make val = Bs[B], Y: Any val = Bs[B]](x: X, y: Y) => None\n"
    "  fun g(m: Bs[B], b: Box[Nested[B]]) =>\n"
    "    iftype B <: M then iftype B <: N then f(m, b) end end\n";
  SCOPED_TRACE(src);
  TEST_COMPILE(src.c_str());
}

// An iso^ and an iso are never the same type. It doesn't matter that ponyc
// can't tell whether the two types of the other default are.
TEST_F(TypeArgInferenceTest, UndecidedCheck_UnionsWithOtherCapsAreOtherChecks)
{
  std::string src = std::string(undecided_types) +
    "interface Mk\n"
    "  new val create()\n"
    "class Bx[A: Any #any]\n"
    "  new val create() => None\n"
    "class val Out[A: Any #any*]\n"
    "  new val create() => None\n"
    "interface val Other2[T: Any #any]\n"
    "  fun add(y: U8): Other2[Other2[T]]\n"
    "primitive M\n"
    "primitive N\n"
    "primitive P[B: Any val]\n"
    "  fun f[X: Mk #any* = (Bx[Nested[B]] val | Bx[Other2[B]] val),\n"
    "    Y: Mk #any* = (Bx[Nested[B]] iso^ | Bx[Other2[B]] iso)]\n"
    "    (x: X!, y: Y!): Out[Y]\n"
    "  =>\n"
    "    Out[Y]\n"
    "  fun g(x: (Bx[Nested[B]] val | Bx[Other2[B]] val),\n"
    "    y: Bx[Nested[B]] tag)\n"
    "  =>\n"
    "    iftype B <: M then\n"
    "      iftype B <: N then\n"
    "        let z: Out[Bx[Nested[B]] tag] = f(x, y)\n"
    "      end\n"
    "    end\n";
  SCOPED_TRACE(src);
  TEST_COMPILE(src.c_str());
}

// ponyc can't tell whether `Gs` is inside the constraint, or whether it's one
// concrete type.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ConstraintAndConcreteType)
{
  std::string src = std::string(undecided_types) + undecided_boxes +
    "interface val Mk[T: Any #any]\n"
    "  new val create()\n"
    "  fun go(y: U8): Mk[Mk[T]]\n"
    "class val G[A: Any #any]\n"
    "  new val create() => None\n"
    "  fun go(y: U8): G[A] => G[A]\n"
    "type Gs is (G[Nested[None]] | G[Other[None]])\n"
    "primitive P\n"
    "  fun f[X: Mk[None] = Gs](x: X) => None\n"
    "  fun g(b: G[Nested[None]]) => f(b)\n";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "could not infer the type arguments of 'f' from this call's arguments",
    "ponyc can't tell whether to use Gs or"));
  DO(check_frame_contains(0, "whether all the types in Gs are the same type"));
}

// The note about a check is at what it checks: the literal or the new object in
// an argument, or the call for its result.
TEST_F(TypeArgInferenceTest, UndecidedCheck_PointsAtWhatItChecks)
{
  const struct { const char* call; const char* note; const char* at; } rows[] =
  {
    {"lit(\n"
      "      u, (\n"
      "      1, s))",
      "ponyc can't tell which number types are subtypes of "
      "(Nested[None val] val | U16 val)", "      1, s))"},
    {"obj(if k then\n"
      "      C(b) else\n"
      "      C(b) end)",
      "ponyc can't tell whether this new object can be C val",
      "      C(b) end)"},
    {"let z: (Q | U8) = r.res(\n"
      "      q,\n"
      "      iftype Q <: U8 then U8(1) else q end)",
      "ponyc can't tell whether a receiver of type R iso can return "
      "(Q val | B)", "    let z: (Q | U8) = r.res("},
    {"let z: (Q | U8) = recover val o.res(\n"
      "      q,\n"
      "      iftype Q <: U8 then U8(1) else q end) end",
      "ponyc can't tell whether (Q val | B) is sendable. The receiver isn't "
      "sendable and is from outside this recover expression, so it can only "
      "return something sendable", "    let z: (Q | U8) = recover val o.res("}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "type B is (NT[None] tag | V ref)\n"
      "class C\n"
      "  new create(b: Any tag) => None\n"
      "class R\n"
      "  new create() => None\n"
      "  fun ref res[D: Any val, X: Any #any = (D | B)](d: D, x: X): X =>\n"
      "    consume x\n"
      "primitive P\n"
      "  fun lit[X: Any val = (Nested[None] | U16)](x: X, y: (X, String)) =>\n"
      "    None\n"
      "  fun obj[X: (C box | C val) = C val](x: X) => None\n"
      "  fun g[Q: (U8 | String)](q: Q, u: U16, s: String, k: Bool, b: B,\n"
      "    o: R)\n"
      "  =>\n"
      "    let r: R iso = recover iso R end\n"
      "    " + row.call + "\n"
      "    None\n";
    size_t at = src.find(row.at);
    ASSERT_NE(at, std::string::npos);
    size_t line =
      (size_t)std::count(src.begin(), src.begin() + (long)at, '\n') + 1;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "could not infer the type arguments of", row.note));
    DO(check_frame_at_line(0, line, row.note, row.at));
  }
}

// `may` can leave an iso or trn object only if every V is an NT[None], and
// ponyc can't tell. `can` always can, and `cannot` never can.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ResultThatMayNotLeaveTheReceiver)
{
  const char* error =
    "could not infer the type arguments of 'f' from this call's arguments";
  const char* may = "(NT[None] tag | V ref)";
  const char* can = "(Any tag | V ref)";
  const char* cannot = "(String tag | V ref)";

  const struct { const char* b; const char* call; const char* error; } rows[] =
  {
    {may, "let z: (Q | U8) = r.f(", error},
    {may, "let z: (Q | U8) = r.b(", "could not infer the type arguments of 'b' "
      "from this call's arguments"},
    {may, "let z: (Q | U8) = recover val o.f(", error},
    {may, "let z: (Q | U8) = t.f(", error},
    {may, "let z: (Q | U8) = ra.f(", error},
    {may, "let z: (Q | U8) = ta.f(", error},
    {may, "let z: (Q | U8) = tp.f(", error},
    {may, "let z = r.f[Q, (Q | U8)](", NULL},

    // The call doesn't need the result, or the receiver can return anything.
    {may, "r.f(", NULL},
    {may, "r.>f(", NULL},
    {may, "o.f(", NULL},

    {cannot, "let z: (Q | U8) = r.f(", NULL},
    {cannot, "let z: (Q | U8) = r.b(", NULL},
    {cannot, "let z: (Q | U8) = tp.f(", NULL},
    {cannot, "let z: (Q | U8) = recover val o.f(", NULL},

    // The default stays.
    {can, "let z: Any tag = r.f(", NULL},
    {can, "let z: (Q | U8) = r.f(",
      "right side must be a subtype of left side"},
    {can, "let z: (Q | U8) = recover val o.f(",
      "can't recover to this capability"}
  };

  for(const auto& row : rows)
  {
    std::string call = row.call;
    std::string b = row.b;
    std::string src = std::string(undecided_types) +
      "class R[B: Any #any]\n"
      "  new create() => None\n"
      "  fun ref f[D: Any val, X: Any #any = (D | B)](d: D, x: X): X =>\n"
      "    consume x\n"
      "  fun b[D: Any val, X: Any #any = (D | B)](d: D, x: X): X =>\n"
      "    consume x\n"
      "type RIso is R[" + b + "] iso\n"
      "type RTrn is R[" + b + "] trn\n"
      "primitive P\n"
      "  fun g[Q: (U8 | String), T: R[" + b + "] iso](q: Q, o: R[" + b + "],\n"
      "    tp: T)\n"
      "  =>\n"
      "    let r: R[" + b + "] iso = recover iso R[" + b + "] end\n"
      "    let t: R[" + b + "] trn = recover trn R[" + b + "] end\n"
      "    let ra: RIso = recover iso R[" + b + "] end\n"
      "    let ta: RTrn = recover trn R[" + b + "] end\n"
      "    " + call + "q, iftype Q <: U8 then U8(1) else q end)" +
      ((call.find("recover") != std::string::npos) ? " end" : "") + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));

    if((row.error != NULL) && (b == may))
      DO(check_frame_contains(0,
        (call.find("recover") != std::string::npos) ?
        "The receiver isn't sendable and is from outside this recover "
        "expression" :
        "ponyc can't tell whether a receiver of"));
  }
}

// The result also has a B, so the receiver can rule out every type argument. In
// the first row, ponyc can't tell whether it does. No type argument is known to
// work then, so the error is about the receiver with the default. With the
// default of `f`, the receiver can't return the C ref. With the default of `h`,
// ponyc can't tell. In the second row, the receiver can return a B, and in the
// last one it can't.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ResultWithoutTheDefault)
{
  const char* no = "receiver type is not a subtype of target type";
  const struct { const char* b; const char* f_error; const char* h_error; }
    rows[] =
  {
    {"(NT[None] tag | V ref)", no,
      "ponyc can't tell whether this receiver can call 'h'"},
    {"(Any tag | V ref)", NULL, NULL},
    {"(String tag | V ref)", no, no}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "class C\n"
      "  new create() => None\n"
      "type B is " + row.b + "\n"
      "class R\n"
      "  new create() => None\n"
      "  fun ref f[A: Any val, X: Any #any = (A | C ref)](a: A, x: X): (X, B)\n"
      "  =>\n"
      "    f[A, X](a, consume x)\n"
      "  fun ref h[A: Any val, X: Any #any = (A | B)](a: A, x: X): (X, B) =>\n"
      "    h[A, X](a, consume x)\n"
      "primitive P\n"
      "  fun g[A: (U8 | String)](a: A) =>\n"
      "    let r: R iso = recover iso R end\n"
      "    (let z: ";
    std::string args = "(a, iftype A <: U8 then U8(1) else a end)\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src + "(A | U8), let b: B) = r.f" + args,
      row.f_error));
    DO(check_default_row(src + "Any tag, let b: B) = r.h" + args,
      row.h_error));
  }
}

// Each branch of the argument fits the default of X if a CV is an NV[None]. But
// the receiver can't return a C ref, so the type argument is the type of the
// argument whether or not it is.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ReceiverRulesTheDefaultOut)
{
  const char* const calls[] =
  {
    "let z: (A | U8 | CV val) = r.f(",
    "let z: (A | U8 | CV val) = r.b(",
    "let z: (A | U8 | CV val) = recover val o.f(",
    "let z: (A | U8 | CV val) = r.f[A, (A | U8 | CV val)]("
  };

  for(const char* text : calls)
  {
    std::string call = text;
    std::string src = std::string(undecided_types) +
      "class C\n"
      "  new create() => None\n"
      "class R\n"
      "  new create() => None\n"
      "  fun ref f[A: Any val, X: Any #any = (A | C ref | NV[None])]\n"
      "    (a: A, x: X): X => consume x\n"
      "  fun b[A: Any val, X: Any #any = (A | C ref | NV[None])]\n"
      "    (a: A, x: X): X => consume x\n"
      "primitive P\n"
      "  fun g[A: (U8 | String)](a: A, k: Bool, o: R, c: CV val) =>\n"
      "    let r: R iso = recover iso R end\n"
      "    " + call + "a,\n"
      "      iftype A <: U8 then U8(1) else if k then a else c end end)" +
      ((call.find("recover") != std::string::npos) ? " end" : "") + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, NULL));
  }
}

// If ponyc can't tell whether an argument can be written into an iso receiver,
// the error is about the receiver, whatever the type arguments are. In `h`, the
// default and the type of the argument differ.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ArgumentForAnIsoReceiver)
{
  const struct { const char* b; const char* error; } rows[] =
  {
    {"(NT[None] tag | V ref)",
      "ponyc can't tell whether this receiver can call"},
    {"(String tag | V ref)", "receiver type is not a subtype of target type"},
    {"(Any tag | V ref)", NULL}
  };

  for(const auto& row : rows)
  {
    std::string b = row.b;
    std::string src = std::string(undecided_types) +
      "class R[B: Any #any]\n"
      "  new create() => None\n"
      "  fun ref f[X: Any #any = B](b: B, x: X) => None\n"
      "  fun ref h[D: Any val, X: Any #any = (D | V ref)]\n"
      "    (b: B, d: D, x: X): X\n"
      "  =>\n"
      "    consume x\n"
      "primitive P\n"
      "  fun g[Q: (U8 | String)](b: " + b + ", q: Q) =>\n"
      "    let r: R[" + b + "] iso = recover iso R[" + b + "] end\n"
      "    ";
    std::string f = src + "r.f(b, U8(1))\n";
    std::string h = src + "let z: (Q | U8) =\n"
      "      r.h(b, q, iftype Q <: U8 then U8(1) else q end)\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(f, row.error));
    DO(check_default_row(h, row.error));
  }
}

// If the receiver rules the default out, but no other type argument works, the
// error is about the receiver. An error about the other type argument would
// name a type that the program doesn't have.
TEST_F(TypeArgInferenceTest, DefaultKept_ReceiverErrorIfNoTypeArgWorks)
{
  const char* error = "receiver type is not a subtype of target type";
  const struct { const char* typeparams; const char* params; const char* args;
    const char* error; } rows[] =
  {
    // The type of the argument works.
    {"", "", "", NULL},

    {", Z: G[X] = G[(A | U16 | C ref)]", "", "", error},
    {"", ", y: (X | None)", ", C", error},
    {"", ", y: (X | None)", ", 7", error}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "  new create() => None\n"
      "class val G[T: Any #any]\n"
      "  new val create() => None\n"
      "class R\n"
      "  new create() => None\n"
      "  fun ref f[A: Any val, X: Any #any = (A | U16 | C ref)") +
      row.typeparams + "]\n"
      "    (a: A, x: X" + row.params + "): X\n"
      "  =>\n"
      "    consume x\n"
      "primitive P\n"
      "  fun g[A: (Bool | String)](a: A) =>\n"
      "    let r: R iso = recover iso R end\n"
      "    let z: (A | Bool) =\n"
      "      r.f(a, iftype A <: Bool then true else a end" + row.args + ")\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// A new object can become a val only if the arguments of its constructor can be
// in a val.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ConstructorThatMayBeRecovered)
{
  const char* error =
    "could not infer the type arguments of 'f' from this call's arguments";
  const char* may = "(NT[None] tag | V ref)";
  const char* can = "(Any tag | V ref)";
  const char* cannot = "(String tag | V ref)";

  // `result` is the capability of the C that the call returns.
  const struct { const char* b; const char* call; const char* result;
    const char* error; } rows[] =
  {
    {may, "f(C[B](b))", "box", error},
    {may, "f(if k then C[B](b) else C[B](b) end)", "box", error},
    {may, "f(C[B].tuple((b, 1)))", "box", error},
    {can, "f(C[B](b))", "val", NULL},
    {cannot, "f(C[B](b))", "box", NULL},
    {cannot, "f(C[B](b))", "val", "right side must be a subtype of left side"},

    // The V ref is known not to fit in a val.
    {may, "f(C[B].two(b, v))", "box", NULL},
    {may, "f(C[B].two_reversed(v, b))", "box", NULL},
    {may, "f(C[B].pair((b, v)))", "box", NULL},

    // A C doesn't fit the default, whether or not it can be a val.
    {may, "other(C[B](b))", "box", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(undecided_types) +
      "class C[T: Any #any]\n"
      "  new create(t: T) => None\n"
      "  new two(t: T, v: V ref) => None\n"
      "  new two_reversed(v: V ref, t: T) => None\n"
      "  new tuple(t: (T, U8)) => None\n"
      "  new pair(t: (T, V ref)) => None\n"
      "class D\n"
      "  new create() => None\n"
      "type B is " + row.b + "\n"
      "primitive F[T: Any #any]\n"
      "  fun f[X: (C[T] box | C[T] val) = C[T] val](x: X): X => consume x\n"
      "  fun other[X: (C[T] box | C[T] val | D val) = D val](x: X): X =>\n"
      "    consume x\n"
      "primitive P\n"
      "  fun g(b: B, k: Bool, v: V ref) =>\n"
      "    let z: C[B] " + row.result + " = F[B]." + row.call + "\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));

    if(row.error == error)
      DO(check_frame_contains(0, "can't tell whether this new object can be"));
  }
}

// A C ref is known not to fit the defaults, so it doesn't matter whether the
// new objects do. If each of them were a check, there would be too many.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ArgumentKnownNotToFitComesLast)
{
  std::string params;
  std::string args;

  for(const char* name : {"X", "Y"})
  {
    std::string param = (name[0] == 'X') ? "x" : "y";

    for(int i = 0; i < 8; i++)
    {
      params += ", " + param + std::to_string(i) + ": " + name;
      args += ", C(b)";
    }

    params += ", " + param + ": " + name;
    args += ", r";
  }

  std::string src = std::string(undecided_types) +
    "type B is (NT[None] tag | V ref)\n"
    "class C\n"
    "  new create(b: B) => None\n"
    "class val Out[A: Any #any]\n"
    "  new val create() => None\n"
    "primitive P\n"
    "  fun f[X: (C box | C val) = C val, Y: (C box | C val) = C val]\n"
    "    (u: U8" + params + "): Out[(X, Y)]\n"
    "  =>\n"
    "    Out[(X, Y)]\n"
    "  fun g(b: B, r: C ref): Out[(C box, C box)] =>\n"
    "    f(0" + args + ")\n";
  SCOPED_TRACE(src);
  TEST_COMPILE(src.c_str());
}

// Each argument has a branch with a C ref, which is known not to fit the
// default, and one with a new object. If each new object were a check, there
// would be too many.
TEST_F(TypeArgInferenceTest, UndecidedCheck_BranchKnownNotToFitComesLast)
{
  std::string typeparams;
  std::string params;
  std::string args;
  std::string results;
  std::string types;

  for(int i = 0; i < 7; i++)
  {
    std::string sep = (i == 0) ? "" : ", ";
    std::string n = std::to_string(i);
    typeparams += sep + "X" + n + ": (C box | C val) = C val";
    params += sep + "x" + n + ": X" + n;
    args += sep + "if k then C(b) else r end";
    results += sep + "X" + n;
    types += sep + "C box";
  }

  std::string src = std::string(undecided_types) +
    "type B is (NT[None] tag | V ref)\n"
    "class C\n"
    "  new create(b: B) => None\n"
    "class val Out[A: Any #any]\n"
    "  new val create() => None\n"
    "primitive P\n"
    "  fun f[" + typeparams + "](" + params + "): Out[(" + results + ")] =>\n"
    "    Out[(" + results + ")]\n"
    "  fun g(b: B, r: C ref, k: Bool): Out[(" + types + ")] =>\n"
    "    f(" + args + ")\n";
  SCOPED_TRACE(src);
  TEST_COMPILE(src.c_str());
}

// ponyc can't tell which capability a new object needs to be an `A`.
TEST_F(TypeArgInferenceTest, UndecidedCheck_CapThatAConstructorNeeds)
{
  const struct { const char* call; bool ok; } rows[] =
  {
    {"f(Impl)", false},
    {"f(if k then Impl else Impl end)", false},

    // A V ref can't be in an iso, a trn or a val. A V trn can be in a val, and
    // ponyc can't tell about `b`.
    {"f(Impl.with_ref(v))", true},
    {"f(Impl.with_trn(consume t))", false},
    {"f(Impl.with_b(b))", false},

    // No capability makes a Z an `A`.
    {"f(Z)", true},
    {"f(if k then Z else Z end)", true},

    // The type argument is written.
    {"f[Impl box](Impl)", true}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class W[A]\n"
      "interface Grow2[A]\n"
      "  fun f(): Grow2[W[A]]\n"
      "interface Grow3[A]\n"
      "  fun f(): Grow3[W[A]]\n"
      "interface tag NT[T: Any #any]\n"
      "  fun tag go(y: U8): NT[NT[T]]\n"
      "class V\n"
      "  fun tag go(y: U8): V tag => this\n"
      "type B is (NT[None] tag | V ref)\n"
      "class Z\n"
      "  new create() => None\n"
      "class Impl\n"
      "  new create() => None\n"
      "  new with_ref(v: V ref) => None\n"
      "  new with_trn(v: V trn) => None\n"
      "  new with_b(b: B) => None\n"
      "  fun f(): Grow3[W[U8]] => f()\n"
      "primitive P[A: (Impl val & Grow2[U8] val)]\n"
      "  fun f[X: (Impl box | Impl val | Z box) = A](x: X): X => consume x\n"
      "  fun g(k: Bool, v: V ref, t: V trn, b: B) =>\n"
      "    ") + row.call + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.ok)
    {
      TEST_COMPILE(src.c_str());
      continue;
    }

    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "could not infer the type arguments of 'f' from this call's arguments",
      "ponyc can't tell whether this new object can be A val"));
  }
}

// If nothing can be in the second part of A's constraint, each `A` is a val.
// Then the call can recover the new object to one.
TEST_F(TypeArgInferenceTest, UndecidedCheck_TypeParameterThatMayHaveOneCap)
{
  const char* error =
    "could not infer the type arguments of 'f' from this call's arguments";
  const char* not_subtype = "right side must be a subtype of left side";

  const struct { const char* other; const char* as_default;
    const char* as_box; } rows[] =
  {
    {"(Impl ref & Bad ref)", NULL, not_subtype},
    {"(Impl ref & Grow2[U8] ref)", error, error},
    {"Impl ref", not_subtype, NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class W[A]\n"
      "interface Grow2[A]\n"
      "  fun f(): Grow2[W[A]]\n"
      "interface Grow3[A]\n"
      "  fun f(): Grow3[W[A]]\n"
      "interface Bad\n"
      "  fun nope(): U8\n"
      "class Impl\n"
      "  new create() => None\n"
      "  fun f(): Grow3[W[U8]] => f()\n"
      "class Plain\n"
      "  new create() => None\n"
      "primitive P[A: (Plain val | ") + row.other + ")]\n"
      "  fun f[X: (Plain box | Plain val | Impl ref) = A](x: X): X =>\n"
      "    consume x\n"
      "  fun g() =>\n"
      "    let z: ";
    SCOPED_TRACE(src);
    DO(check_default_row(src + "A = f(Plain)\n", row.as_default));

    if(row.as_default == error)
      DO(check_frame_contains(0, "can't tell whether this new object can be"));

    DO(check_default_row(src + "Plain box = f(Plain)\n", row.as_box));
  }
}

// A written union has to be one concrete type too, if the constraint has a
// constructor. On an intersection, a member counts if ponyc can't tell whether
// its method takes the type arguments.
TEST_F(TypeArgInferenceTest, UndecidedCheck_WrittenUnionThatMayBeOneType)
{
  // `hint` is whether the error says how to use the other member's method.
  const struct { const char* call; bool ok; bool hint; } rows[] =
  {
    {"P.f[Boxes]()", false, false},
    {"P.f[Same]()", true, false},
    {"P.f[Differ]()", false, false},
    {"W[Boxes]", false, false},
    {"W[Same]", true, false},

    {"r.m[Boxes]()", false, true},
    {"a.m[Boxes]()", false, true},
    {"t.m[Boxes]()", false, true},
    {"q.m[Boxes]()", false, true},

    // There is no receiver to assign.
    {"T.make[Boxes]()", false, false},
    {"r.m[Same]()", true, false},

    // Only the other member takes this one.
    {"r.m[Differ]()", true, false}
  };

  for(const auto& row : rows)
  {
    std::string call = row.call;
    std::string src = std::string(undecided_types) + undecided_boxes +
      "class W[X: Make val]\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[X: Make val]() => None\n"
      "trait Need\n"
      "  new make[X: Make val]()\n"
      "  fun m[X: Make val](): None\n"
      "trait Take\n"
      "  new make[X: Any val]()\n"
      "  fun m[X: Any val](): None\n"
      "  fun only_take(): None\n"
      "type Both is (Need & Take)\n"
      "primitive Q\n"
      "  fun g[T: (Need & Take)](r: (Need & Take), a: Both, t: T, q: box->T)\n"
      "  =>\n"
      "    " + call + "\n"
      "    None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.ok)
    {
      TEST_COMPILE(src.c_str());
      continue;
    }

    const char* error = "a constructable constraint can only be fulfilled by a "
      "concrete type argument";
    const char* note = "ponyc can't tell whether all the types in Boxes are "
      "the same type";

    if(call.find("Boxes") != std::string::npos)
    {
      DO(test_expected_error_with_frame(src.c_str(), "expr", error, note));

      if(row.hint)
        DO(check_frame_contains(0, "first assign the receiver to a variable"));
      else
        DO(check_no_frame_contains(0, "first assign the receiver"));
    } else {
      TEST_ERRORS_1(src.c_str(), error);
      DO(check_no_frame_contains(0, "can't tell"));
    }
  }
}

// A val receiver can return any result, so the check without an answer makes no
// difference. For an iso receiver, the two answers give different type
// arguments.
TEST_F(TypeArgInferenceTest, UndecidedCheck_ResultOfAValReceiver)
{
  const struct { const char* cap; const char* error; } rows[] =
  {
    {"val", NULL},
    {"iso", "could not infer the type arguments of 'f' from this call's "
      "arguments"}
  };

  for(const auto& row : rows)
  {
    std::string cap = row.cap;
    std::string src = std::string(undecided_types) +
      "class R[B: Any #any]\n"
      "  new create() => None\n"
      "  fun box f[D: Any val, X: Any #any = (D | B)](d: D, x: X): X =>\n"
      "    consume x\n"
      "primitive P\n"
      "  fun g[Q: (U8 | String)]\n"
      "    (q: Q, r: R[(NT[None] tag | V ref)] " + cap + ")\n"
      "  =>\n"
      "    let z = r.f(q, iftype Q <: U8 then U8(1) else q end)\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, row.error));
  }
}

// To infer `Z`, ponyc tries a wider type that has an `A tag` or an `A box` in
// it. Not every constraint allows that, and sometimes ponyc can't tell. Then it
// tries both answers, and it's an error if they give different types.
TEST_F(TypeArgInferenceTest, CapabilityOfATypeParameterThatIsUndecided)
{
  // A can be a bare type only if a `Grow[U8]` is a `Loop`. If it isn't, no type
  // can be a B. ponyc can't tell which is true.
  static const char* const share = "A: #share, "
    "B: (Pair[A, Grow[U8] val] val & HasPair[A, Loop val] val)";
  static const char* const any = "A: #any, "
    "B: (Pair[A, Grow[U8] val] val & HasPair[A, Loop val] val)";
  static const char* const maybe_tag =
    "A: ((C tag | Grow[U8] val) & (C tag | Loop val))";

  static const struct
  {
    const char* typeparams;
    const char* arg_type;
    const char* call;

    // NULL if it's undecided.
    const char* inferred;
  } cases[] =
  {
    {any, "(box->A | None)", "W.share(x)", NULL},
    {any, "(None | box->A)", "W.share(x)", NULL},

    // No viewpoint gets a wider type here, so each member gets the capability.
    {any, "A", "W.share(x)", NULL},
    {any, "(A | C iso)", "W.share(x)", NULL},
    {any, "(box->A | C iso)", "W.share(x)", NULL},
    {any, "OrIso[A]", "W.share(x)", NULL},

    // Here the answer doesn't matter, because a type that leaves A as it is
    // fits. For a viewpoint, also inside an alias, ponyc tries that type first.
    {share, "A", "W.share(x)", "A"},
    {share, "(box->X | None | A)", "W.share(x)", "(X tag | None | A)"},
    {share, "(View[X] | A)", "W.share(x)", "(X tag | None | A)"},
    {share, "(A | View[X])", "W.share(x)", "(A | X tag | None)"},
    {maybe_tag, "(View[X] | A)", "W.share(x)", "(X tag | None | A)"},

    // A `val` fits, and it's more specific than a `box` or a `tag`.
    {share, "(A val | C iso)", "W.share(consume x)", "(A val | C val)"},

    // ponyc can't tell if a `Grow[U8]` is a `Loop`, or a `GrowA` a `GrowB`.
    // That doesn't matter, because only members that are the same type merge.
    {"A: Grow[U8] ref", "(A | Loop ref | Loop2 ref)", "W.only_box(x)",
      "(A box | Loop box | Loop2 box)"},
    {"A: Inv[GrowA[U8] val] ref", "(A | Inv[GrowB[U8] val] val)",
      "W.only_box(x)", "(A box | Inv[GrowB[U8] val] box)"},

    // A constraint that ponyc can decide.
    {"A: C tag", "(A | U8)", "W.only_tag(x)", "(A | U8 tag)"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Pair[X, Y]\n"
      "  fun get(): (X, Y) ? => error\n"
      "interface HasPair[X, Y]\n"
      "  fun get(): (X, Y) ?\n"
      "class Grow[X]\n"
      "  fun f(): Grow[Array[X]] => Grow[Array[X]]\n"
      "interface Loop\n"
      "  fun f(): Loop\n"
      "interface Loop2\n"
      "  fun f(): Loop2\n"
      "interface GrowA[X]\n"
      "  fun f(): GrowA[Array[X]]\n"
      "interface GrowB[X]\n"
      "  fun f(): GrowB[Array[X]]\n"
      "class Inv[X]\n"
      "class C\n"
      "type View[X: C #any] is (box->X | None)\n"
      "type OrIso[X] is (X | C iso)\n"
      "primitive W\n"
      "  fun share[Z: #share](z: Z): Inv[Z] => Inv[Z]\n"
      "  fun only_tag[Z: Any tag](z: Z): Inv[Z] => Inv[Z]\n"
      "  fun only_box[Z: Any box](z: Z): Inv[Z] => Inv[Z]\n"
      "class T[X: C #any, " + std::string(c.typeparams) + "]\n"
      "  fun f(x: " + c.arg_type + ") =>\n"
      "    let r" + ((c.inferred != NULL) ?
        (": Inv[" + std::string(c.inferred) + "]") : "") + " = " + c.call;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.inferred != NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {"could not infer the type arguments", NULL};
      const char* frame[] = {"ponyc can't tell whether to use",
        "ponyc can't tell if the constraints on 'A' allow bare types",
        "constrain it to 'Any'",
        "ponyc can't tell if this constraint excludes bare types",
        "write the type arguments explicitly", NULL};
      const char** frames[] = {frame, NULL};
      DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
    }
  }
}

// Each argument can be an iso or a val, but not for the same E and F. So both
// only fit an `A tag`, and A can't have that if it can be a bare type.
TEST_F(TypeArgInferenceTest, UndecidedCapabilityThatTwoArgumentsNeed)
{
  static const struct
  {
    const char* typeparams;
    const char* error;
  } cases[] =
  {
    {"A: Any #any", NULL},
    {"A: #any", "the arguments give conflicting types for type parameter 'Z'"},
    {"A: #any, B: (Pair[A, Grow[U8] val] val & HasPair[A, Loop val] val)",
      "could not infer the type arguments"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Pair[X, Y]\n"
      "  fun get(): (X, Y) ? => error\n"
      "interface HasPair[X, Y]\n"
      "  fun get(): (X, Y) ?\n"
      "class Grow[X]\n"
      "  fun f(): Grow[Array[X]] => Grow[Array[X]]\n"
      "interface Loop\n"
      "  fun f(): Loop\n"
      "class Hold[X]\n"
      "  var item: X\n"
      "  new create(x: X) => item = consume x\n"
      "primitive W\n"
      "  fun two[Z](a: Z, b: Z) => None\n"
      "class T[" + std::string(c.typeparams) + ", E: Any #any, F: Any #any]\n"
      "  fun f(h: Hold[(A, E)] iso, g: Hold[(A, F)] iso) =>\n"
      "    (let x, _) = (consume h).item\n"
      "    (let y, _) = (consume g).item\n"
      "    W.two(x, y)";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

// A viewpoint can have a `tag` even if ponyc can't tell which capabilities A
// can have.
TEST_F(TypeArgInferenceTest, ViewpointWithUndecidedCapabilities)
{
  static const struct
  {
    const char* a;
    const char* arg_type;
  } cases[] =
  {
    {"((C iso | Grow[U8] box) & (C iso | Loop box))", "iso->A"},
    {"((C tag | Grow[U8] ref) & (C tag | Loop ref))", "box->A"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Grow[X]\n"
      "  fun f(): Grow[Array[X]] => Grow[Array[X]]\n"
      "interface Loop\n"
      "  fun f(): Loop\n"
      "class C\n"
      "primitive W\n"
      "  fun share[Z: #share](z: Z) => None\n"
      "class T[A: " + std::string(c.a) + "]\n"
      "  fun f(x: " + c.arg_type + ") => W.share(x)";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

// The wider type has an `A tag` or an `A box` in it, whichever capabilities A
// can have. It's an error, because ponyc can't tell if that is the same type as
// A itself.
TEST_F(TypeArgInferenceTest, UndecidedCapabilitiesOfATypeParameter)
{
  for(const char* cap : {"tag", "box"})
  {
    std::string member = (strcmp(cap, "tag") == 0) ? "val" : "ref";
    std::string src =
      "class Grow[X]\n"
      "  fun f(): Grow[Array[X]] => Grow[Array[X]]\n"
      "interface Loop\n"
      "  fun f(): Loop\n"
      "class C\n"
      "primitive W\n"
      "  fun w[Z: Any " + std::string(cap) + "](z: Z) => None\n"
      "class T[A: ((C " + cap + " | Grow[U8] " + member + ") & (C " + cap +
      " | Loop " + member + "))]\n"
      "  fun f(x: (A | U8)) => W.w(x)";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"because ponyc can't tell which capabilities its "
      "constraint allows", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

// An answer about one of the type parameters in `xs` would double the number of
// combinations to try, and for seven of them that's more than ponyc tries for
// one call. So it may only ask for an answer that matters.
TEST_F(TypeArgInferenceTest, UndecidedCapabilitiesThatDontMatter)
{
  static const struct
  {
    const char* set;
    const char* before;
    const char* after;
    const char* error;
  } cases[] =
  {
    // D can be a bare type, so it can't be a `box` or a `tag`.
    {"#any", "(D | ", ")", "type argument is outside its constraint"},
    {"#any", "(", " | D)", "type argument is outside its constraint"},
    {"#any", "(box->", " | box->D)", "type argument is outside its constraint"},

    // A `val` fits.
    {"#share", "(", " val | C iso)", NULL}
  };

  for(const auto& c : cases)
  {
    std::string typeparams = "D: #any";
    std::string zs;
    std::string params_z;
    std::string xs;
    std::string args;

    for(int i = 0; i < 7; i++)
    {
      std::string n = std::to_string(i);
      std::string sep = (i > 0) ? ", " : "";
      typeparams += ", A" + n + ": " + c.set + ", B" + n + ": (Pair[A" + n +
        ", Grow[U8] val] val & HasPair[A" + n + ", Loop val] val)";
      zs += sep + "Z" + n + ": #share";
      params_z += sep + "z" + n + ": Z" + n;
      xs += sep + "x" + n + ": " + c.before + "A" + n + c.after;
      args += sep + "consume x" + n;
    }

    std::string src =
      "class Pair[X, Y]\n"
      "  fun get(): (X, Y) ? => error\n"
      "interface HasPair[X, Y]\n"
      "  fun get(): (X, Y) ?\n"
      "class Grow[X]\n"
      "  fun f(): Grow[Array[X]] => Grow[Array[X]]\n"
      "interface Loop\n"
      "  fun f(): Loop\n"
      "class C\n"
      "primitive W\n"
      "  fun share[" + zs + "](" + params_z + ") => None\n"
      "class T[" + typeparams + "]\n"
      "  fun f(" + xs + ") =>\n"
      "    W.share(" + args + ")";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

// Two arguments give the same type for A, also if one is written as an alias
// for a viewpoint.
TEST_F(TypeArgInferenceTest, SameViewpointWrittenAsAnAlias)
{
  static const struct { const char* a; const char* b; } cases[] =
  {
    {"T->K ref", "View[T, K ref]"},
    {"T->K ref", "View[U, K ref]"},
    {"T->U->K ref", "T->View[U, K ref]"},
    {"T->T->K ref", "View[T, View[T, K ref]]"},
    {"(T->K ref | None)", "(View[T, K ref] | None)"},
    {"(T->K ref | None)", "Maybe[T, K ref]"},
    {"(T->K ref, U8)", "(View[T, K ref], U8)"}
  };

  for(const auto& c : cases)
  {
    for(const char* arg : {"$", "Array[$]"})
    {
      for(bool swap : {false, true})
      {
        std::string a = arg;
        std::string b = arg;
        a.replace(a.find('$'), 1, swap ? c.b : c.a);
        b.replace(b.find('$'), 1, swap ? c.a : c.b);
        std::string src =
          "class Boxed\n"
          "class K\n"
          "type View[O: Any #read, X: Any #any] is O->X\n"
          "type Maybe[O: Any #read, X: Any #any] is (O->X | None)\n"
          "primitive F\n"
          "  fun same[A: Any #any](a: A, b: A) => None\n"
          "primitive Q\n"
          "  fun q[T: Boxed #read, U: T](a: " + a + ", b: " + b + ") =>\n"
          "    F.same(a, b)\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        DO(test_compile(src.c_str(), "verify"));
      }
    }
  }
}

// Types for the tests of unions of equivalent tuples. W and H are equivalent.
static const char* const tuple_union_decls =
  "interface val W\n"
  "  fun w(): U8\n"
  "interface val H\n"
  "  fun w(): U8\n"
  "interface val Grow1[X]\n"
  "  fun f(x: Grow1[Array[X] val] val)\n"
  "interface val Grow2[X]\n"
  "  fun f(x: Grow2[Array[X] val] val)\n"
  "primitive P\n"
  "  fun w(): U8 => 0\n"
  "class C\n"
  "class Cell[X]\n"
  "struct S[X]\n"
  "type Id1[X] is X\n"
  "type Id2[X] is X\n"
  "type Drop[X] is U8\n"
  "type In[X] is (X, U8)\n"
  "type PairW[X] is (W, X)\n"
  "type PairH[X] is (H, X)\n"
  "type Joined[X] is ((W, X) | (H, X))\n"
  "type TupW is (U8, S[W] val)\n"
  "type TupH is (U8, S[H] val)\n"
  "type R1 is (W, (None | Array[R1]))\n"
  "type R2 is (H, (None | Array[R2]))\n"
  "type G1 is (Grow1[U8], (None | Array[G1] val))\n"
  "type G2 is (Grow2[U8], (None | Array[G2] val))\n"
  "type Rec[X] is (X | Array[Rec[X]] val)\n"
  "type RecDrop[X] is (U8 | Array[RecDrop[X]] val)\n";

// A written union of equivalent tuples is one tuple, and a call can infer a
// type argument from its elements. The aliases in the union are only a part of
// how the tuple is written. An alias for the whole type, or for an element of a
// tuple that isn't in a union, still keeps a call from inferring it.
TEST_F(TypeArgInferenceTest, ParameterThatIsAUnionOfEquivalentTuples)
{
  static const char* const no_args = "not enough type arguments";

  static const struct { const char* type; const char* arg; const char* error; }
    cases[] =
  {
    {"((W, A) | (H, A))", "(P, U8(1))", NULL},
    {"(PairW[A] | PairH[A])", "(P, U8(1))", NULL},
    {"((W, Id1[A]) | (H, Id1[A]))", "(P, U8(1))", NULL},
    {"((W, Id1[A]) | (H, Id2[A]))", "(P, U8(1))", NULL},
    {"((W, Id1[Id2[A]]) | PairH[A])", "(P, U8(1))", NULL},
    {"((W, In[A]) | (H, In[A]))", "(P, (U8(1), U8(2)))", NULL},
    {"(((W, Id1[A]) | (H, Id1[A])), U8)", "((P, U8(1)), U8(2))", NULL},
    {"((PairW[A] | PairH[A]), U8)", "((P, U8(1)), U8(2))", NULL},
    {"((Joined[A] | (W, A)), U8)", "((P, U8(1)), U8(2))", NULL},
    {"((W, Joined[A]) | (H, Joined[A]))", "(P, (P, U8(1)))", NULL},
    {"((W, (PairW[A] | PairH[A])) | (H, (PairH[A] | PairW[A])))",
      "(P, (P, U8(1)))", NULL},
    {"Joined[A]", "(P, U8(1))", no_args},
    {"(Joined[A], U8)", "((P, U8(1)), U8(2))", no_args},
    {"Id1[A]", "U8(1)", no_args},
    {"(Id1[A], U8)", "(U8(1), U8(2))", no_args},
    {"((W, A) | (U8, A))", "(P, U8(1))", no_args},
    {"((W, Drop[A]) | (H, Drop[A]))", "(P, U8(1))", no_args},
    {"Cell[Drop[A]]", "Cell[U8]", no_args},
    {"Cell[RecDrop[A]]", "Cell[RecDrop[U8]]", no_args},
    {"((W, Rec[A]) | (H, Rec[A]))", "(P, U8(1))", no_args},
    {"(A | None)", "U8(1)", no_args}
  };

  for(const auto& c : cases)
  {
    DO(check_default_row(std::string(tuple_union_decls) +
      "primitive T\n"
      "  fun f[A: Any val](x: " + c.type + ") => None\n"
      "  fun run() => f(" + c.arg + ")\n", c.error));
  }
}

// The values of an if have one type. Its order makes no difference if one value
// has a type that is the same tuple twice.
TEST_F(TypeArgInferenceTest, ArgumentWithOneTupleTwiceInABranch)
{
  // `g` and `t` give the same tuple twice. So does `n`, as an element.
  for(const char* arg : {"f(if b then g.get() else s end)",
    "f(if b then t else s end)", "f(if b then s else t end)",
    "f(if b then s else g.get() end)",
    "f(match b | true => g.get() else s end)", "f(try g.get() else s end)",
    "f(if b then t elseif c then g.get() else s end)",
    "n(if b then g.nested() else e end)",
    "n(if b then e else g.nested() end)"})
  {
    DO(check_default_row(std::string(
      "type Twice is ((U8, Bool) | (U8, Bool))\n"
      "class Gen[X: Any val]\n"
      "  fun get(): ((X, Bool) | (U8, Bool)) => (U8(1), true)\n"
      "  fun nested(): (Bool, ((X, Bool) | (U8, Bool))) =>\n"
      "    (true, (U8(1), true))\n"
      "primitive T\n"
      "  fun f[A: Any val](x: (A, Bool)): A => x._1\n"
      "  fun n[A: Any val](x: (Bool, (A, Bool))): A => x._2._1\n"
      "  fun run(g: Gen[U8], b: Bool, c: Bool, s: (U8, Bool), t: Twice,\n"
      "    e: (Bool, (U8, Bool))): U8 =>\n"
      "    ") + arg + "\n", NULL));
  }
}

// Each alias names the one below it twice. None of them has something to infer
// from.
TEST_F(TypeArgInferenceTest, NestedAliasesInAUnionOfTuplesInBoundedTime)
{
  std::string src = tuple_union_decls;
  src += "type E0[X] is (X | None)\n";

  for(int i = 1; i <= 24; i++)
  {
    std::string below = "E" + std::to_string(i - 1) + "[X]";
    src += "type E" + std::to_string(i) + "[X] is (" + below + ", " + below +
      ")\n";
  }

  DO(check_default_row(src +
    "primitive T\n"
    "  fun f[A: Any val](x: ((W, E24[A]) | (H, E24[A])), y: A) => None\n"
    "  fun run() => f(None, U8(1))\n", "argument not assignable to parameter"));
}

// The type argument of the class makes the tuples equivalent.
TEST_F(TypeArgInferenceTest, TypeArgumentMakesTuplesOfAParameterEquivalent)
{
  for(const char* c : {"W", "U8"})
  {
    DO(check_default_row(std::string(tuple_union_decls) +
      "class val K[Q: Any val]\n"
      "  fun f[A: Any val](x: ((Q, A) | (H, A))) => None\n"
      "primitive T\n"
      "  fun run(k: K[" + c + "]) => k.f((P, U8(1)))\n",
      (*c == 'W') ? NULL : "not enough type arguments"));
  }
}

// A parameter that is a tuple takes an argument that can be one of several
// tuples, if those are equivalent and not only one tuple that is written twice.
TEST_F(TypeArgInferenceTest, ArgumentThatIsAUnionOfEquivalentTuples)
{
  static const char* const not_inferred =
    "could not infer the type arguments of 'f' from this call's arguments";
  static const char* const conflict =
    "the arguments give conflicting types for type parameter 'A'";

  static const struct { const char* param; const char* arg; const char* error; }
    cases[] =
  {
    {"(A, Any)", "(R1 | R2)", NULL},
    {"(A, S[W] val)", "((U8, S[W] val) | (U8, S[H] val))", NULL},
    {"(A, S[W] val)", "(TupW | TupH)", NULL},
    {"Cell[(A, S[W] val)]", "Cell[(TupW | TupH)]", NULL},
    // The tuples can't be joined, and they give two types for A.
    {"(U8, A)", "(TupW | TupH)", conflict},
    {"(A, Any)", "((U8, U16) | (U8, U16))", not_inferred},
    {"(A, Any)", "((U8, U16) | (U16, U8))", not_inferred},
    {"(A, Any)", "((U8, W) | (U8, H) | None)", not_inferred},
    {"(A, Any)", "((U8, W) | (U8, H) | (U8, U8, U8))", not_inferred},
    // As constraints, the two don't admit the same types.
    {"(A, Any)", "((U8, (C ref | C box)) | (U8, C box))", not_inferred},
    {"(A, Any)", "(G1 | G2)",
      "can't tell whether the tuples in (G1 | G2) are equivalent"},
    // Nothing to infer comes from the undecided one.
    {"(A, (Any, Any))", "(U8, (G1 | G2))", NULL},
    // One tuple that isn't equivalent to another one settles it.
    {"(A, Any)", "(G1 | G2 | (String, U8))", not_inferred}
  };

  for(const auto& c : cases)
  {
    DO(check_default_row(std::string(tuple_union_decls) +
      "primitive T\n"
      "  fun f[A](x: " + c.param + ") => None\n"
      "  fun run(a: " + c.arg + ") => f(a)\n", c.error));
  }

  // A default type argument isn't used if ponyc can't tell what the argument
  // is.
  DO(check_default_row(std::string(tuple_union_decls) +
    "primitive T\n"
    "  fun f[A = Any val](x: (A, Any)) => None\n"
    "  fun run(a: (G1 | G2)) => f(a)\n",
    "can't tell whether the tuples in (G1 | G2) are equivalent"));

  // The constraint of B counts here, and not what the iftype makes of it. No B
  // is both.
  DO(check_default_row(std::string(tuple_union_decls) +
    "primitive T\n"
    "  fun f[A](x: (A, Any)) => None\n"
    "  fun run[B: U8](a: ((U8, B) | (U8, U16))) =>\n"
    "    iftype B <: U16 then f(a) end\n", not_inferred));
}

// The constraint of B can say what D has to be. That decides which inferred
// type arguments and which defaults are valid.
TEST_F(TypeArgInferenceTest, TypeArgumentFitsByTheConstraints)
{
  const char* outside = "type argument is outside its constraint";
  const char* result = "function body isn't the result type";
  const char* both = "(Box[D] & Box[Impl val])";

  struct { const char* b; const char* method; const char* call;
    const char* error; } cases[] =
  {
    // D is sendable.
    {both, "[X: Any #send](x: X): X^ => consume x", "D => t(d)", NULL},
    {"Box[D]", "[X: Any #send](x: X): X^ => consume x", "D => t(d)", result},
    {"Box[D]", "[X: Any #send](x: X): X^ => consume x",
      "D => iftype B <: Box[Impl val] then t(d) else d end", NULL},
    {"Box[D]", "[X: Any #send](x: X): X^ => consume x",
      "D => iftype B <: Box[Impl val] then d else t(d) end", result},

    // The default is a G[D] val, and so is the recovered object.
    {both, "[X: G[D] val = D->G[D] ref](x: X): X => x",
      "G[D] val => t(G[D].create())", NULL},
    {both, "[X: G[D] val = D->G[D] ref](x: X): X => x",
      "G[D] val => t(if c then G[D].create() else G[D].create_val() end)",
      NULL},
    {"(Box[D] & Box[Impl ref])", "[X: G[D] val = D->G[D] ref](x: X) => None",
      "None => t(G[D].create())", outside},
    {"Box[D]", "[X: G[D] val = D->G[D] ref](x: X) => None",
      "None => t(G[D].create())", outside},

    // The new object is a ref, and D has to be a box.
    {"(Box[D] & Box[Impl box])", "[X: D = D](x: X): X => consume x",
      "D => t(D.create())", NULL},

    {both, "[X: Other val](x: X) => None", "None => t(d)", outside},

    // The type argument for X isn't widened to a tag.
    {both, "[X: Any #send](x: X): Inv[X] => Inv[X]", "Inv[D] => t(d)", NULL},
    {"Box[D]", "[X: Any #send](x: X): Inv[X] => Inv[X]",
      "Inv[Impl tag] => t(d)", NULL},

    // D fits the default, so the default stays.
    {both, "[X: Any #any = (Impl val | None)](x: X): Inv[X] => Inv[X]",
      "Inv[(Impl val | None)] => t(d)", NULL},
    {"Box[D]", "[X: Any #any = (Impl val | None)](x: X): Inv[X] => Inv[X]",
      "Inv[D] => t(d)", NULL},

    // The default of Y names X.
    {both, "() => None",
      "Two[(Impl val | None), (Impl val | None)] => Two(d, d)", NULL},

    // A receiver with two members.
    {both, "[X: Any #any = (Impl val | None)](x: X): Inv[X] => Inv[X]",
      "Inv[(Impl val | None)] => let m: (M1 | M2) = M1; m.t(d)", NULL},

    // The class of a lambda or a partial application only has D, so it can't
    // have a Keep[D].
    {both, "() => None", "Any => let k = Keep(d); {() => k }", outside},
    {both, "() => None", "Any => let k = Keep[Impl tag](d); {() => k }", NULL},

    // A constructor call infers the type arguments of the class.
    {both, "() => None", "Keep[D] => Keep(d)", NULL},
    {"Box[D]", "() => None", "Keep[Impl tag] => Keep(d)", NULL},

    // The class of a partial application only has D, so X is a tag there.
    {both, "[X: Any #send](x: X) => None", "None => (this~t(d))()", NULL},
    {both, "() => None", "Keep[Impl tag] => (Keep~create(d))()", NULL},
    {"Box[D]", "[X: Any #send](x: X) => None",
      "None => iftype B <: Box[Impl val] then (this~t(d))() end", NULL}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class Impl\n"
      "  new ref create() => None\n"
      "class Other\n"
      "class Box[T: Any #any]\n"
      "class Inv[T: Any #any]\n"
      "class Keep[X: Any #send]\n"
      "  new create(x: X) => None\n"
      "class Two[X: Any #any = (Impl val | None), Y: Any #any = X]\n"
      "  new create(x: X, y: Y) => None\n"
      "primitive M1\n"
      "  fun t[X: Any #any = (Impl val | None)](x: X): Inv[X] => Inv[X]\n"
      "primitive M2\n"
      "  fun t[X: Any #any = (Impl val | None)](x: X): Inv[X] => Inv[X]\n"
      "class G[T: Any #any]\n"
      "  new ref create() => None\n"
      "  new val create_val() => None\n"
      "class Q[D: Impl #read, B: ") + c.b + "]\n"
      "  fun t" + c.method + "\n"
      "  fun go(c: Bool, d: D): " + c.call + "\n";
    SCOPED_TRACE(src);
    DO(check_default_row(src, c.error));
  }
}
