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

TEST_F(StableTypeTest, ConsumeIsectToCapDropsMemberShouldCompile)
{
  // `consume val` drops `B tag`, which can't become `val`, instead of
  // rejecting the intersection.
  const char* src =
    "trait A\n"
    "  fun box a(): U64 => 1\n"
    "trait B\n"
    "  fun tag b(): U64 => 2\n"
    "class C is (A & B)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A iso & B tag) = recover C end\n"
    "    let y = consume val x\n"
    "    y.a()\n";

  TEST_COMPILE(src);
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
