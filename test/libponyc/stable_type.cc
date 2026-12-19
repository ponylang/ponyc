#include <gtest/gtest.h>
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "verify"))
#define TEST_ERROR(src) DO(test_error(src, "verify"))

class StableTypeTest : public PassTest
{};

TEST_F(StableTypeTest, EphemeralIsoReturnShouldCompile)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun good(): A iso^ =>\n"
    "    recover A end\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, IncompatibleIsectReturnShouldCompile)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun good(): (A ref & A val) =>\n"
    "    recover A end\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, GenericSelfIsectShouldCompile)
{
  const char* src =
    "class Generic[A]\n"
    "  fun doit(a: A) =>\n"
    "    let x: (A & A) = consume a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, CompatibleIsectLetField)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  let x: (A box & A val) = recover A end\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, EphemeralIsoEmbedField)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  embed x: A iso^ = recover A end\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, IncompatibleIsectLetField)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  let x: (A ref & A val) = recover A end\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, EphemeralIsoLetField)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  let x: A iso^ = recover A end\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, EphemeralIsoVarField)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  var x: A iso^ = recover A end\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, IncompatibleIsectLet)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A ref & A val) = recover A end\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, IncompatibleIsectVar)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (A ref & A val) = recover A end\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, EphemeralTrnLet)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: A trn^ = recover A end\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, EphemeralTrnVar)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: A trn^ = recover A end\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, EphemeralIsoLet)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: A iso^ = recover A end\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, EphemeralIsoVar)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: A iso^ = recover A end\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, EphemeralIsoParameter)
{
  // parameters should reject even if never called
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(a: A iso^) =>\n"
    "    None\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, IncompatibleIsectParameter)
{
  // parameters should reject even if never called
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(a: (A ref & A val)) =>\n"
    "    None\n";

  TEST_ERROR(src);
}

TEST_F(StableTypeTest, DoubleEphemeralInstantiation)
{
  const char* src =
    "class Generic[T]\n"
    "  fun get(f: {(): T^}): T =>\n"
    "    f()\n"
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Generic[A iso^].get({() => A})\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, EphemeralInstantiationRespectsEphemeralUnions)
{
  const char* src =
    "type Arg is (A iso | None)\n"
    "class Generic[T]\n"
    "  fun get(f: {(): T^}): T =>\n"
    "    f()\n"
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Generic[Arg^].get({() => A})\n";

  TEST_COMPILE(src);
}
TEST_F(StableTypeTest, EphemeralInstantiationRespectsUnionsOfEphemerals)
{
  const char* src =
    "type Arg is (A iso^ | None)\n"
    "class Generic[T]\n"
    "  fun get(f: {(): T^}): T =>\n"
    "    f()\n"
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Generic[Arg].get({() => A})\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, IncompatibleThirdIsectMemberLet)
{
  // From issue #6880.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A ref & A box & A val) = recover A end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleThirdIsectMemberVar)
{
  // From issue #6880.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (A ref & A box & A val) = recover A end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleThirdIsectMemberLetField)
{
  // From issue #6880.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  let x: (A ref & A box & A val) = recover A end\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleThirdIsectMemberParameter)
{
  // From issue #6880.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(a: (A ref & A box & A val)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, CompatibleThreeMemberIsectShouldCompile)
{
  const char* src =
    "trait TQ\n"
    "  fun ref set(n: U64)\n"
    "trait TO\n"
    "trait TM\n"
    "  fun val get(): U64\n"
    "class C is (TQ & TO & TM)\n"
    "  var _n: U64 = 0\n"
    "  fun ref set(n: U64) => _n = n\n"
    "  fun val get(): U64 => _n\n"

    "actor Main\n"
    "  new create(env: Env) => g(C)\n"
    "  fun g(x: (TQ ref & TO ref & TM box)) =>\n"
    "    let y: (TQ ref & TO ref & TM box) = x\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, ConsumeIsectToCapUnconvertibleMember)
{
  const char* src =
    "trait A\n"
    "  fun box a(): U64 => 1\n"
    "trait B\n"
    "  fun tag b(): U64 => 2\n"
    "class C is (A & B)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A iso & B tag) = recover C end\n"
    "    consume val x\n";

  const char* errs[] = {"can't consume to this capability", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleIsectPairWithoutFirstMemberParameter)
{
  // From issue #6880. Only the second and third members are incompatible.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(a: (A box & A ref & A val)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleIsectWithTypeParamParameter)
{
  // From issue #6880. A type parameter with an `#any` constraint isn't
  // compatible with `TQ ref`.
  const char* src =
    "trait TQ\n"
    "trait TO\n"
    "class G[A: Any #any]\n"
    "  fun f(x: (TO ref & TQ ref & A)) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, CompatibleIsectAliasMemberShouldCompile)
{
  const char* src =
    "trait TQ\n"
    "trait TO\n"
    "trait TM\n"
    "type QB is (TQ ref & TM box)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (QB & TO ref)) =>\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, UnionAliasIsectMemberShouldCompile)
{
  const char* src =
    "trait TQ\n"
    "trait TO\n"
    "trait TM\n"
    "type U is (TQ ref | TM val)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (U & TO box)) =>\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, AllEphemeralUnionParamDirectReturn)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (String iso^ | Array[U8] iso^)): (String iso^ | Array[U8] iso^) =>\n"
    "    x\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, AllEphemeralUnionParamExplicitReturn)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (String iso^ | Array[U8] iso^)): (String iso^ | Array[U8] iso^) =>\n"
    "    if true then return x end\n"
    "    x\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionParamFirst)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (String iso^ | U8)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionParamMiddle)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (U8 | String iso^ | Bool)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionParamLast)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (U8 | String iso^)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralTrnUnionParam)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (U8 | String trn^)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionBehaviourParam)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  be g(x: (U8 | String iso^)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionLambdaParam)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: (U8 | String iso^)) => None}\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionLambdaDontcareCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {()(_: (U8 | String iso^) = U8(1)) => None}\n"
    "    None\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionDefaultParam)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(x: (U8 | String iso^) = U8(1)) =>\n"
    "    None\n";

  const char* errs[] = {
    "invalid parameter type for a parameter with a default argument",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralIsoUnionLetLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (U8 | String iso^) = U8(1)\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralIsoUnionVarLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (U8 | String iso^) = U8(1)\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralTrnUnionLetLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (U8 | String trn^) = U8(1)\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralTrnUnionVarLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (U8 | String trn^) = U8(1)\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralIsoUnionLetField)
{
  const char* src =
    "actor Main\n"
    "  let x: (U8 | String iso^) = U8(1)\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralTrnUnionVarField)
{
  const char* src =
    "actor Main\n"
    "  var x: (U8 | String trn^) = U8(1)\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, AllEphemeralUnionLetLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (String iso^ | Array[U8] iso^) = recover String end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, AllEphemeralUnionVarField)
{
  const char* src =
    "actor Main\n"
    "  var x: (String iso^ | Array[U8] iso^) = recover String end\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionArrayElement)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = [as (U8 | String iso^): U8(1)]\n";

  const char* errs[] = {"invalid specified array element type", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PartialEphemeralUnionMatchCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: (U8 | String iso) = U8(1)\n"
    "    match consume v\n"
    "    | let x: (U8 | String iso^) => None\n"
    "    end\n";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsectParamFirst)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (C iso^ & T tag)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsectParamLast)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (T tag & C iso^)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnIsectParam)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun g(x: (C trn^ & T tag)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsectLetLocal)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (C iso^ & T tag) = recover C end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleIsectInsideUnionParam)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(x: ((A ref & B val) | C ref)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, UnconsumableUnionAliasInsideIsectParam)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "trait C\n"
    "type U is (A iso^ | B ref)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(x: (U & C tag)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, TypeAliasUnconsumableUnionParam)
{
  const char* src =
    "type BadU is (U8 | String iso^)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(x: BadU) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, TypeAliasEphemeralIsectParam)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "type BadI is (C iso^ & T tag)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(x: BadI) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, TupleContainingUnconsumableUnionParam)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(x: (U8, (U8 | String iso^))) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, TupleContainingEphemeralIsectParam)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun bad(x: (U8, (C iso^ & T tag))) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, ArrowUnconsumableUnionParam)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun box bad(x: this->(U8 | String iso^)) =>\n"
    "    None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IftypeNarrowedUnconsumableUnionReturn)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any #any](x: (U8 | A^)): (U8 | A^) =>\n"
    "    iftype A <: Any iso then\n"
    "      return x\n"
    "    end\n"
    "    x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  const char* errs[] = {"can't return this value: its type", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, ConsumeUnionToCapUnconvertibleMemberSecond)
{
  const char* src =
    "class A\n"
    "  var n: U64 = 42\n"
    "class B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (A ref | B tag) = B\n"
    "    let y = consume box x\n"
    "    None\n";

  const char* errs[] = {"can't consume to this capability", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, ConsumeUnionToCapUnconvertibleMemberFirst)
{
  const char* src =
    "class A\n"
    "  var n: U64 = 42\n"
    "class B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (B tag | A ref) = B\n"
    "    let y = consume box x\n"
    "    None\n";

  const char* errs[] = {"can't consume to this capability", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, ConsumeUnionAndIsectToCapValidShouldCompile)
{
  const char* src_union_box =
    "class A\n"
    "class B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (A ref | B val) = A\n"
    "    let y: (A box | B box) = consume box x\n"
    "    None\n";

  const char* src_union_tag =
    "class A\n"
    "class B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (A ref | B tag) = B\n"
    "    let y: (A tag | B tag) = consume tag x\n"
    "    None\n";

  const char* src_isect_val =
    "trait A\n"
    "trait B\n"
    "class C is (A & B)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A iso & B iso) = recover C end\n"
    "    let y: (A val & B val) = consume val x\n"
    "    None\n";

  TEST_COMPILE(src_union_box);
  TEST_COMPILE(src_union_tag);
  TEST_COMPILE(src_isect_val);
}

TEST_F(StableTypeTest, EphemeralReceiverFieldAssignValidShouldCompile)
{
  const char* src_iso_ok =
    "class A\n"
    "class C\n"
    "  var f: (U8 | A ref) = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    let old: (U8 | A iso) = ((consume c).f = U8(1))\n"
    "    None\n";

  const char* src_trn_ok =
    "class A\n"
    "class C\n"
    "  var f: (U8 | A ref) = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C trn = recover trn C end\n"
    "    let old: (U8 | A trn) = ((consume c).f = U8(1))\n"
    "    None\n";

  const char* src_single_ok =
    "class A\n"
    "class C\n"
    "  var f: A ref = A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun test(c: C iso, a: A iso): A iso^ =>\n"
    "    (consume c).f = consume a\n";

  TEST_COMPILE(src_iso_ok);
  TEST_COMPILE(src_trn_ok);
  TEST_COMPILE(src_single_ok);
}

TEST_F(StableTypeTest, EphemeralIsoReceiverFieldAssignUnionPreservesMember)
{
  const char* src =
    "class A\n"
    "class C\n"
    "  var f: (U8 | A ref) = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    let bad: U8 = ((consume c).f = U8(1))\n"
    "    None\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnReceiverFieldAssignUnionPreservesMember)
{
  const char* src =
    "class A\n"
    "class C\n"
    "  var f: (U8 | A ref) = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C trn = recover trn C end\n"
    "    let bad: U8 = ((consume c).f = U8(1))\n"
    "    None\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralReceiverFieldAssignIncompatibleIsect)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (A ref & B box) = AB\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun test(c: C iso, ab: AB iso) =>\n"
    "    (consume c).f = consume ab\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralReceiverFieldAssignUnionWrappedIncompatibleIsect)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (U8 | (A ref & B box)) = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    (consume c).f = U8(1)\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralReceiverFieldAssignCompatibleIsectShouldCompile)
{
  const char* src_iso =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (A ref & B tag) = AB\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun test(c: C iso, ab: AB iso): (A iso^ & B tag) =>\n"
    "    (consume c).f = consume ab\n";

  const char* src_trn =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (A ref & B tag) = AB\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun test(c: C trn, ab: AB iso): (A trn^ & B tag) =>\n"
    "    (consume c).f = consume ab\n";

  TEST_COMPILE(src_iso);
  TEST_COMPILE(src_trn);
}

TEST_F(StableTypeTest, GenericCallUnconsumableUnionParam)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any #any](x: (U8 | A)) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.g[String iso^](U8(1))\n";

  const char* errs[] = {"argument not assignable to parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, SubtypeContravariantUnconsumableUnionParam)
{
  const char* src =
    "interface I[A: Any #any]\n"
    "  fun apply(x: (U8 | A))\n"
    "class C\n"
    "  fun apply(x: U8) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I[String iso^] = C\n"
    "    None\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, ConsumeIsectToCapUnconvertibleMemberFirst)
{
  const char* src =
    "trait A\n"
    "  fun box a(): U64 => 1\n"
    "trait B\n"
    "  fun tag b(): U64 => 2\n"
    "class C is (A & B)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (B tag & A iso) = recover C end\n"
    "    consume val x\n";

  const char* errs[] = {"can't consume to this capability", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, ConsumeUnionToCapPreservesAllMembers)
{
  const char* src =
    "class A\n"
    "class B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: (A ref | B val) = A\n"
    "    let bad: A box = consume box x\n"
    "    None\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralReceiverFieldAssignMultiEphemeralIsectShouldCompile)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "trait D\n"
    "class ABD is (A & B & D)\n"
    "type ABRef is (A ref & B ref)\n"
    "class C1\n"
    "  var f: (A ref & B ref) = ABD\n"
    "class C2\n"
    "  var f: (A iso & B iso) = recover ABD end\n"
    "class C3\n"
    "  var f: (U8 | (A ref & B ref)) = 0\n"
    "class CTrn\n"
    "  var f: (A trn & B trn) = recover ABD end\n"
    "class CAlias\n"
    "  var f: ABRef = ABD\n"
    "class C3Way\n"
    "  var f: (A ref & B ref & D ref) = ABD\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun assign_c1_iso(c: C1 iso, x: ABD iso): (A iso^ & B iso^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun assign_c1_trn(c: C1 trn, x: ABD iso): (A trn^ & B trn^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun assign_c2_iso(c: C2 iso, x: ABD iso): (A iso^ & B iso^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun assign_c2_trn(c: C2 trn, x: ABD iso): (A iso^ & B iso^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun assign_ctrn_iso(c: CTrn iso, x: ABD iso): (A iso^ & B iso^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun assign_ctrn_trn(c: CTrn trn, x: ABD iso): (A trn^ & B trn^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun assign_c3_iso_stmt(c: C3 iso) =>\n"
    "    (consume c).f = U8(1)\n"
    "  fun assign_c3_iso_a(c: C3 iso): (U8 | A iso^) =>\n"
    "    (consume c).f = U8(1)\n"
    "  fun assign_c3_iso_b(c: C3 iso): (U8 | B iso^) =>\n"
    "    (consume c).f = U8(1)\n"
    "  fun assign_c3_trn_stmt(c: C3 trn) =>\n"
    "    (consume c).f = U8(1)\n"
    "  fun assign_c3_trn_a(c: C3 trn): (U8 | A trn^) =>\n"
    "    (consume c).f = U8(1)\n"
    "  fun assign_c3_trn_b(c: C3 trn): (U8 | B trn^) =>\n"
    "    (consume c).f = U8(1)\n"
    "  fun assign_alias_iso(c: CAlias iso, x: ABD iso): (A iso^ & B iso^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun assign_3way_iso(c: C3Way iso, x: ABD iso): (A iso^ & B iso^ & D iso^) =>\n"
    "    (consume c).f = consume x\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, ReifyMixedEphemeralIsectShouldCompile)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "trait D\n"
    "type EphAB is (A iso^ & B iso^)\n"
    "primitive P\n"
    "  fun make[T: Any #any](): T^ ? =>\n"
    "    error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let x: (A iso & B iso) = P.make[(A iso^ & B iso)]()?\n"
    "      let xr: (A iso & B iso) = P.make[(A iso & B iso^)]()?\n"
    "      let v: (A val & B val) = P.make[(A iso^ & B iso)]()?\n"
    "      let t: (A trn & B trn) = P.make[(A trn^ & B trn)]()?\n"
    "      let tr: (A trn & B trn) = P.make[(A trn & B trn^)]()?\n"
    "      let tv: (A val & B val) = P.make[(A trn^ & B trn)]()?\n"
    "      let a1: (A val & B val & D val) = P.make[(EphAB & D iso)]()?\n"
    "      let a2: (A val & B val & D val) = P.make[(D iso & EphAB)]()?\n"
    "      None\n"
    "    end\n"
    "  fun reify_arrow_tp[T: A iso, U: B iso]() =>\n"
    "    try\n"
    "      let r1: (A val & B val) = P.make[(T^ & ref->U)]()?\n"
    "      let r2: (A val & B val) = P.make[(ref->U & T^)]()?\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, EphemeralReceiverFieldAssignNonNominalIsectShouldCompile)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "trait D\n"
    "class ABD is (A & B & D)\n"
    "type ABRef is (A ref & B ref)\n"
    "class CGAny[T: Any #any]\n"
    "  var f: (None | (T & T)) = None\n"
    "class CGIso[T: A iso, U: B iso]\n"
    "  var f: (None | (T & U)) = None\n"
    "class CGTag[T: B #any]\n"
    "  var f: (None | (A tag & T)) = None\n"
    "class CGIsoNom[T: B iso]\n"
    "  var f: (None | (A iso & T)) = None\n"
    "class CUnionIsect\n"
    "  var f: ((A ref | B ref) & D ref) = ABD\n"
    "class CUnionIsectRev\n"
    "  var f: (D ref & (A ref | B ref)) = ABD\n"
    "class CNestedIsect\n"
    "  var f: (ABRef & D ref) = ABD\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f_any_iso[T: Any #any](c: CGAny[T] iso) =>\n"
    "    (consume c).f = None\n"
    "  fun f_any_trn[T: Any #any](c: CGAny[T] trn) =>\n"
    "    (consume c).f = None\n"
    "  fun f_iso_iso[T: A iso, U: B iso](c: CGIso[T, U] iso) =>\n"
    "    (consume c).f = None\n"
    "  fun f_iso_trn[T: A iso, U: B iso](c: CGIso[T, U] trn) =>\n"
    "    (consume c).f = None\n"
    "  fun f_tag_iso[T: B #any](c: CGTag[T] iso) =>\n"
    "    (consume c).f = None\n"
    "  fun f_tag_trn[T: B #any](c: CGTag[T] trn) =>\n"
    "    (consume c).f = None\n"
    "  fun f_isonom_iso[T: B iso](c: CGIsoNom[T] iso) =>\n"
    "    (consume c).f = None\n"
    "  fun f_isonom_trn[T: B iso](c: CGIsoNom[T] trn) =>\n"
    "    (consume c).f = None\n"
    "  fun f_union_iso(c: CUnionIsect iso, x: ABD iso): ((A iso^ | B iso^) & D iso^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun f_union_trn(c: CUnionIsect trn, x: ABD iso): ((A trn^ | B trn^) & D trn^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun f_union_rev_iso(c: CUnionIsectRev iso, x: ABD iso): (D iso^ & (A iso^ | B iso^)) =>\n"
    "    (consume c).f = consume x\n"
    "  fun f_nested_iso(c: CNestedIsect iso, x: ABD iso): (A iso^ & B iso^ & D iso^) =>\n"
    "    (consume c).f = consume x\n"
    "  fun f_nested_trn(c: CNestedIsect trn, x: ABD iso): (A trn^ & B trn^ & D trn^) =>\n"
    "    (consume c).f = consume x\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, EphemeralTrnReceiverFieldAssignIncompatibleRefBoxIsect)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (A ref & B box) = AB\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun test(c: C trn, ab: AB iso) =>\n"
    "    (consume c).f = consume ab\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsoReceiverFieldAssignIncompatibleTrnBoxIsect)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (A trn & B box) = recover AB end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun test(c: C iso, ab: AB iso) =>\n"
    "    (consume c).f = consume ab\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnReceiverFieldAssignIncompatibleTrnBoxIsect)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (A trn & B box) = recover AB end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun test(c: C trn, ab: AB iso) =>\n"
    "    (consume c).f = consume ab\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsoReceiverFieldAssignUnionIsectPreservesMember)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (U8 | (A ref & B ref)) = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    let bad: U8 = ((consume c).f = U8(1))\n"
    "    None\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnReceiverFieldAssignUnionIsectPreservesMember)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "class C\n"
    "  var f: (U8 | (A ref & B ref)) = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C trn = recover trn C end\n"
    "    let bad: U8 = ((consume c).f = U8(1))\n"
    "    None\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsoIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad(x: (A iso^ & B iso^)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsoMixedIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad(x: (A iso^ & B iso)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad(x: (A trn^ & B trn^)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnMixedIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad(x: (A trn^ & B trn)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralAnyIsectParamRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (T^ & T^)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralAnyMixedIsectParamRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (T^ & T)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowAnyIsectParamRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (ref->T^ & ref->T^)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowAnyMixedIsectParamRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (T^ & ref->T)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowSendIsectParamRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #send](x: (ref->T^ & ref->T^)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowSendMixedIsectParamRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #send](x: (T^ & ref->T)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowLhsTypeParamIsectParamRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[U: Any iso, T: NonTuple #any](x: (U^->T & U^->T)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowSendIsectLetRejected)
{
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun boom[T: A #send](y: (ref->T & ref->T)) =>\n"
    "    let x: (ref->T^ & ref->T^) = consume y\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralAnyTagIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (T^ & A tag)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralSendTagIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #send](x: (T^ & A tag)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralAnyAliasedIsectParamRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (T^ & T!)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowAnyReversedMixedIsectParamRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (ref->T & T^)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsoIsectLetRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A iso^ & B iso^) = recover AB end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralIsoMixedIsectLetRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A iso^ & B iso) = recover AB end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnIsectLetRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A trn^ & B trn^) = recover AB end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnMixedIsectLetRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class AB is (A & B)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A trn^ & B trn) = recover AB end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, CompatibleArrowIsectShouldCompile)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C1[T: B #read]\n"
    "  fun test(x: (A box & trn->T)) => None\n"
    "class C2[T: B #any]\n"
    "  fun test(x: (A tag & trn->T)) => None\n"
    "class C3[T: B #read]\n"
    "  fun test(x: (trn->T & trn->T)) => None\n"
    "class C4\n"
    "  fun box test(x: (B box & this->A trn)) => None\n"
    "class C5[T: Any #read]\n"
    "  fun test(x: (B box & T->A trn)) => None\n"
    "class C6[U: Any trn, T: B #read]\n"
    "  fun test(x: (A box & U->T)) => None\n"
    "class C7[T: Any #read]\n"
    "  fun test(x: (B box & trn->T->A trn)) => None\n"
    "class C8[U: A box, T: B #read]\n"
    "  fun test(x: (trn->U & trn->T)) => None\n"
    "class C9[U: A tag, T: B #any]\n"
    "  fun test(x: (trn->U & trn->T)) => None\n"
    "class C10[T: B #read]\n"
    "  fun test(x: (trn->T & A box)) => None\n"
    "class C11[U: A box, T: B #read]\n"
    "  fun test(x: (trn->T & U)) => None\n"
    "class CSendBox[Dummy: Any #send, T: Any #send]\n"
    "  fun box check(v: (A tag & this->T)) => None\n"
    "class C12[T: Any #send]\n"
    "  fun test(c: CSendBox[T^, T] trn, x: (A tag & T)) =>\n"
    "    c.check(consume x)\n"
    "class C13\n"
    "  fun box test(x: (this->A trn & this->B box)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, ConcretizedTypeParamArrowIsectShouldCompile)
{
  const char* src =
    "trait B\n"
    "trait I[T: I[T] #read]\n"
    "  fun box get(): (this->T & this->B box)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun test[T: I[T] #read](maker: {(): T} val) =>\n"
    "    let cv = recover val maker() end\n"
    "    let x = cv.get()\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, IncompatibleArrowConcreteLhsTypeParamReadIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: Any trn, T: B #read]\n"
    "  fun bad(x: (A trn & U->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleNestedArrowTrnReadIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[T: B #read]\n"
    "  fun bad(x: (A trn & trn->trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// Instantiating Dummy with T! places T! ahead of T in C[T!, T]; reification
// must apply each occurrence's own modifier, not apply ! to the unaliased T.
TEST_F(StableTypeTest, EphemeralIsoReceiverFieldAssignAliasedTypeArgIsectRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class C[Dummy: NonTuple #any, T: NonTuple #any]\n"
    "  var f: (None | (T! & T)) = None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: NonTuple #any](c: C[T!, T] iso) =>\n"
    "    (consume c).f = None\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnReceiverFieldAssignAliasedTypeArgIsectRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class C[Dummy: NonTuple #any, T: NonTuple #any]\n"
    "  var f: (None | (T! & T)) = None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: NonTuple #any](c: C[T!, T] trn) =>\n"
    "    (consume c).f = None\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowTrnReadIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[T: B #read]\n"
    "  fun test(x: (A trn & trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowTrnAliasIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[T: B #alias]\n"
    "  fun test(x: (A trn & trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowIsoAnyIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[T: B #any]\n"
    "  fun test(x: (A iso & trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowTypeParamTrnReadIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: A trn, T: B #read]\n"
    "  fun test(x: (U & trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowTypeParamIsoAnyIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: A iso, T: B #any]\n"
    "  fun test(x: (U & trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowArrowTrnReadIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: A trn, T: B #read]\n"
    "  fun test(x: (trn->U & trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowArrowReversedTrnReadIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: A trn, T: B #read]\n"
    "  fun test(x: (trn->T & trn->U)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowArrowIsoAnyIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: A iso, T: B #any]\n"
    "  fun test(x: (trn->U & trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowThisTrnIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C\n"
    "  fun box bad(x: (B trn & this->A trn)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowLhsTypeParamReadIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[T: Any #read]\n"
    "  fun bad(x: (B val & T->A ref)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowSendLhsIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: Any #send]\n"
    "  fun bad(x: (A tag & U->B ref)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleNestedArrowTagLhsIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: Any tag, T: B #read]\n"
    "  fun bad(x: (A tag & U->trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowArrowSendLhsIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[V: A tag, U: Any #send]\n"
    "  fun bad(x: (trn->V & U->B ref)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowArrowReversedSendLhsIsectRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[V: A tag, U: Any #send]\n"
    "  fun bad(x: (U->B ref & trn->V)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowArrowTagLhsFirstRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C[U: Any tag, T: B #read]\n"
    "  fun bad(x: (U->A ref & trn->T)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, IncompatibleArrowArrowThisRefValRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "class C\n"
    "  fun box bad(x: (this->A ref & this->B val)) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, PrimitiveIncompatibleArrowThisRefValAccepted)
{
  const char* src =
    "primitive P\n"
    "  fun box check_isect(x: (this->String ref & String val)): String val =>\n"
    "    x";

  // A primitive's `this` is never ref, so the intersection is never empty.
  DO(test_compile(src, "verify"));
}

TEST_F(StableTypeTest, EphemeralIsoReceiverFieldAssignUnionInIsectIncompatibleBranchRejected)
{
  const char* src =
    "trait D\n"
    "class A is D\n"
    "class BD is D\n"
    "class C\n"
    "  var f: ((A ref | BD box) & D ref) = BD\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad(c: C iso) =>\n"
    "    (consume c).f = recover BD end\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralTrnReceiverFieldAssignUnionInIsectIncompatibleBranchRejected)
{
  const char* src =
    "trait D\n"
    "class A is D\n"
    "class BD is D\n"
    "class C\n"
    "  var f: ((A ref | BD box) & D ref) = BD\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad(c: C trn) =>\n"
    "    (consume c).f = recover BD end\n";

  const char* errs[] = {"Invalid result type for assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, UnionInIsectIncompatibleBranchLetRejected)
{
  const char* src =
    "trait D\n"
    "class A is D\n"
    "class BD is D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: ((A iso | BD val) & D iso) = recover BD end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralAnyUnionInIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: ((T^ | A ref) & B tag)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralSendUnionInIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #send](x: ((T^ | A ref) & B tag)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralAnyAliasedUnionInIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: ((T^ | A box) & T!)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowUnionInIsectParamRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "trait B\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[U: Any iso, T: NonTuple #any](x: ((U^->T | U8) & B tag)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, UnionInIsectReversedNominalIncompatibleBranchLetRejected)
{
  const char* src =
    "trait D\n"
    "class A is D\n"
    "class BD is D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (D iso & (A iso | BD val)) = recover BD end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralAnyAliasedReversedUnionInIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (T! & (T^ | A box))) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, EphemeralArrowReversedUnionInIsectParamRejected)
{
  const char* src =
    "trait A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bad[T: Any #any](x: (ref->T & (A ref | T^))) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

#define GENERIC_EPH_NOTE \
  "the type, or an element of it, is iso^ or trn^ for some type arguments " \
  "or receiver, and a local or field can't have such a type"

TEST_F(StableTypeTest, GenericEphemeralLocalRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun dup[T: Inner #send](x: T): (T, T) =>\n"
    "    let y: T^ = consume x\n"
    "    let a: T = y\n"
    "    let b: T = y\n"
    "    (consume a, consume b)\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralAnyLocalRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #any](x: T) =>\n"
    "    let y: T^ = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralFieldRejected)
{
  const char* src =
    "class Inner\n"
    "class Holder[T: Inner #send]\n"
    "  var f: T^\n"
    "  new create(x: T) => f = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralTupleLocalRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let y: (T^, U8) = (consume x, 0)\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralUnionVarAssignedLaterRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[T](x: T) =>\n"
    "    var y: (T^ | None) = None\n"
    "    y = consume x\n";

  const char* errs[] = {
    "Invalid type for field of assignment",
    "Invalid type for field of assignment",
    NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralVarWithoutInitialiserRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    var y: T^\n"
    "    y = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralDestructuringLetRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    (let y: T^, let z: U8) = (consume x, U8(0))\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralObjectLiteralFieldRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let o = object ref\n"
    "      var z: T^ = consume x\n"
    "    end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralActorLiteralFieldRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let a = object\n"
    "      var z: T^ = consume x\n"
    "      be go() => None\n"
    "    end\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralAliasLocalRejected)
{
  const char* src =
    "type Eph[X] is X^\n"
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let y: Eph[T] = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralAliasCaptureRejected)
{
  const char* src =
    "type Eph[X] is X^\n"
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let l = {ref()(y: Eph[T] = consume x) => None } ref\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralAliasDontcareCaptureRejected)
{
  const char* src =
    "type Eph[X] is X^\n"
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let l = {()(_: Eph[T] = consume x) => None }\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralTypeArgumentFieldAssignRejected)
{
  const char* src =
    "class Inner\n"
    "class Foo[A: Any #send]\n"
    "  var f: (A | None) = None\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let foo = Foo[T^]\n"
    "    foo.f = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// `this` in a class's `fun box` can be `ref`, and `ref->iso^` is `iso^`.
TEST_F(StableTypeTest, GenericEphemeralThisArrowLocalRejected)
{
  const char* src =
    "class Inner\n"
    "class C[T: Inner #send]\n"
    "  fun box f(x: T) =>\n"
    "    let y: this->T^ = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralRefArrowLocalRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let y: ref->T^ = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// `R->T` is `iso` for `R = Main ref` and `T = Inner iso`.
TEST_F(StableTypeTest, GenericEphemeralTypeParamArrowLocalRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[R: Any #read, T: Inner #send](x: T) =>\n"
    "    let y: R->T^ = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, GenericEphemeralAliasModifierLocalRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    let y: Id[T]^ = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, EphemeralIsoLetHasNoTypeParamNote)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f(x: Inner iso) =>\n"
    "    let y: Inner iso^ = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, EphemeralTrnLetHasNoTypeParamNote)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f(x: Inner trn) =>\n"
    "    let y: Inner trn^ = consume x\n";

  const char* errs[] = {"Invalid type for field of assignment", NULL};
  const char* frame[] = {NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// The initialiser is assigned in each constructor.
TEST_F(StableTypeTest, GenericEphemeralFieldInitialiserRejected)
{
  const char* src =
    "class Inner\n"
    "class Holder[T: Inner #send]\n"
    "  var f: (T^ | None) = None\n"
    "  new create() => None\n"
    "  new other() => None\n";

  const char* errs[] = {
    "Invalid type for field of assignment",
    "Invalid type for field of assignment",
    NULL};
  const char* frame[] = {GENERIC_EPH_NOTE, NULL};
  const char** frames[] = {frame, frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(StableTypeTest, BindingTypesThatCannotBeUniqueShouldCompile)
{
  const char* src =
    "type Eph[X] is X^\n"
    "class Inner\n"
    "primitive P[U: Inner #send]\n"
    "  fun this_arrow(x: U) =>\n"
    "    let y: this->U^ = consume x\n"
    "primitive Q\n"
    "  fun plain[T: Inner #send](x: T) =>\n"
    "    let y: T = consume x\n"
    "  fun read[B: Any #read](x: B) =>\n"
    "    let y: B^ = consume x\n"
    "  fun box_arrow[T: Inner #send](x: T) =>\n"
    "    let y: box->T^ = x\n"
    "  fun aliased[T: Inner #send](x: T) =>\n"
    "    let y: Eph[T!] = x\n"
    "  fun narrowed[T: Inner #send](x: T) =>\n"
    "    iftype T <: Inner val then\n"
    "      let y: T^ = consume x\n"
    "    end\n"
    "  fun share[T: Inner #share](x: T) =>\n"
    "    let y: T^ = consume x\n"
    "  fun alias[T: Inner #alias](x: T) =>\n"
    "    let y: T^ = consume x\n"
    "  fun concrete(x: Inner ref, z: Inner val) =>\n"
    "    let y: Inner ref^ = x\n"
    "    let w: Inner val^ = z\n"
    "  fun read_arrow[T: Inner #read](x: T) =>\n"
    "    let y: ref->T^ = x\n"
    "  fun share_left[R: Any #share, T: Inner #send]() =>\n"
    "    let y: (R->T^ | None) = None\n"
    "  fun iso_receiver[T: Inner #send](x: T, h: Holder[T] iso) =>\n"
    "    h.f = consume x\n"
    "class Holder[T: Inner #send]\n"
    "  var f: (T | None) = None\n"
    "class Shared[T: Inner #share]\n"
    "  var f: T^\n"
    "  new create(x: T) => f = consume x\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, NonMutableArrowOverUniqueEphemeralShouldCompile)
{
  const char* src =
    "class Inner\n"
    "primitive PrimIso[A: Inner iso]\n"
    "  fun box param_concrete(x: this->Inner iso^) => None\n"
    "  fun box param_tp(x: this->A^) => None\n"
    "  fun box local_concrete(x: this->Inner iso) =>\n"
    "    let y: this->Inner iso^ = consume x\n"
    "  fun box local_tp(x: this->A) =>\n"
    "    let y: this->A^ = consume x\n"
    "primitive Q\n"
    "  fun box_param[A: Inner iso](x: box->A^) => None\n"
    "  fun box_trn_param[A: Inner trn](x: box->A^) => None\n"
    "  fun val_param[A: Inner iso](x: val->A^) => None\n"
    "  fun share_param[R: Any #share, A: Inner iso](x: R->A^) => None\n"
    "  fun box_local[A: Inner iso](x: box->A) =>\n"
    "    let y: box->A^ = consume x\n"
    "  fun val_local[A: Inner iso](x: val->A) =>\n"
    "    let y: val->A^ = consume x\n";

  TEST_COMPILE(src);
}

TEST_F(StableTypeTest, RefArrowOverIsoTypeParamRejectedAsParam)
{
  const char* src =
    "class Inner\n"
    "primitive Q\n"
    "  fun bad[A: Inner iso](x: ref->A^) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(StableTypeTest, ClassThisArrowOverConcreteIsoRejectedAsParam)
{
  const char* src =
    "class Inner\n"
    "class G\n"
    "  fun box bad(x: this->Inner iso^) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}
