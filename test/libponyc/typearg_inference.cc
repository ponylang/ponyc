#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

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
{};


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
    "argument type is this->R val",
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
    // The branches have different bare lambda types, so they only combine with
    // the parameter's type as the expected type.
    "bare(t, repeat match c | true => break p | false => break q end "
      "until if c then break [U8(3)] else true end end)",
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

    std::string src = std::string("trait val T1\n"
      "trait val T2 is T1\n"
      "class ArrBox[A: Any val]\n"
      "  new create(x: A, y: Array[A]) => None\n"
      "primitive P\n"
      "  fun arr[A: Any val](x: A, y: Array[A]) => None\n"
      "  fun val_arr[A: Any val](x: A, y: Array[A] val) => None\n"
      "  fun fn[A: Any val](x: A, y: {(A): A}) => None\n"
      "  fun bare[A: Any val](x: A, y: @{(A): U32}) => None\n"
      "  fun def[A: Any val = U8](x: Array[A] val) => None\n"
      "  fun three[A: Any val, B: Any val](x: A, y: Array[A] val, z: B) =>\n"
      "    None\n"
      "  fun opt[A: Any val](x: A, y: (Array[A] val | None)) => None\n"
      "  fun f(c: Bool, a: Array[U8], v: Array[U8] val, g: {(U8): U8}, t: T2,\n"
      "    p: @{(T2): U32}, q: @{((T1 & T2)): U32})\n"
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

    // The branches only fit with the parameter's type, but they aren't untyped
    // literals, so the argument isn't put off.
    {"bare(t, if % then p else q end)", branches},
    {"bare(if % then t else t end, if % then p else q end)", branches},
    {"bare(t, repeat if c then p else q end until % end)", branches},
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
        "primitive P\n"
        "  fun two[A: Any val](x: A, y: A) => None\n"
        "  fun def[A: Any val = U16](x: A) => None\n"
        "  fun arr[A: Any val](x: A, y: Array[A] val) => None\n"
        "  fun fn[A: Any val](x: A, y: {(A): A} val) => None\n"
        "  fun bare[A: Any val](x: A, y: @{(A): U32}) => None\n"
        "  fun eat[A: Any val](g: Eat[A], x: A): Array[A] => [x]\n"
        "  fun tae[A: Any val](x: A, g: Eat[A]): Array[A] => [x]\n"
        "  fun f(c: Bool, t: T2, p: @{(T2): U32}, q: @{((T1 & T2)): U32},\n"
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
