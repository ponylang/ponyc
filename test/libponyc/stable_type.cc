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

  const char* errs[] = {"invalid parameter type", NULL};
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
