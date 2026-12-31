#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

class ObjectTest : public PassTest
{};

TEST_F(ObjectTest, ObjectProvidesClass)
{
   const char* src =
    "class X1\n"
    "\n"
    "actor Main\n"
    "  new create(e: Env) =>\n"
    "    let obj = object is X1 end\n";
  TEST_ERRORS_1(src, "invalid provides type. Can only be interfaces, traits and intersects of those.");
}

TEST_F(ObjectTest, ClassProvidesUnionOfInterfaces)
{
  const char* src =
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "\n"
    "class X1 is (I1 | I2)\n"
    "\n"
    "actor Main\n"
    "  new create(e: Env) =>\n"
    "    None\n";
  TEST_ERRORS_1(src, "invalid provides type. Can only be interfaces, traits and intersects of those.");
}

TEST_F(ObjectTest, ObjectProvidesUnionInterfaces)
{
  const char* src =
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "\n"
    "actor Main\n"
    "  new create(e: Env) =>\n"
    "    let obj = object is (I1 | I2) end";
  TEST_ERRORS_1(src, "invalid provides type. Can only be interfaces, traits and intersects of those.");
}

TEST_F(ObjectTest, ClassProvidesTypeAliasUnionInterfaces)
{
  const char* src =
    "interface I1\n"
    "interface I2\n"
    "type T1000 is (I1 | I2)\n"
    "\n"
    "class X1 is T1000\n"
    "\n"
    "actor Main\n"
    "  new create(e: Env) =>\n"
    "    None";
  TEST_ERRORS_1(src, "invalid provides type. Can only be interfaces, traits and intersects of those.");
}

TEST_F(ObjectTest, ObjectProvidesTypeAliasUnionInterfaces)
{
  const char* src =
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "type T1000 is (I1 | I2)\n"
    "\n"
    "actor Main\n"
    "  new create(e: Env) =>\n"
    "    object is T1000 end";
  TEST_ERRORS_1(src, "invalid provides type. Can only be interfaces, traits and intersects of those.");
}

TEST_F(ObjectTest, ObjectProvidesTypeAliasUnionTraits)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type T3 is (T1 | T2)\n"
    "\n"
    "actor Main\n"
    "  new create(e: Env) =>\n"
    "    object is T3 end";
  TEST_ERRORS_1(src, "invalid provides type. Can only be interfaces, traits and intersects of those.");
}


TEST_F(ObjectTest, ObjectProvidesNestedUnionTypeAliasProvides)
{
  const char* src =
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "trait TR1\n"
    "type T1 is (I1 | I2)\n"
    "\n"
    "actor Main\n"
    "  new create(e: Env) =>\n"
    "    let obj = object is (TR1 & T1)end";
  TEST_ERRORS_1(src, "invalid provides type. Can only be interfaces, traits and intersects of those.");
}

TEST_F(ObjectTest, ObjectProvidesEnclosingTrait)
{
  // From issue #4451: object literal inside a trait method that implements
  // the same trait should compile without crashing.
  const char* src =
    "trait Printer\n"
    "  fun double(): Printer =>\n"
    "    object ref is Printer\n"
    "      fun apply() => None\n"
    "    end\n"
    "  fun apply() => None\n";
  TEST_COMPILE(src);
}

TEST_F(ObjectTest, ObjectProvidesEnclosingTraitWithTypeParams)
{
  // Variant of issue #4451 with type parameters on the trait.
  const char* src =
    "trait Printer[A]\n"
    "  fun double(): Printer[A] =>\n"
    "    object ref is Printer[A]\n"
    "      fun apply() => None\n"
    "    end\n"
    "  fun apply() => None\n";
  TEST_COMPILE(src);
}

TEST_F(ObjectTest, ObjectInMethodWithUnionConstraint)
{
  // From issue #2924: an object literal inside a method whose type parameter
  // has a union constraint with mixed capabilities should compile.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bar[F: (U32 val | String ref)]() =>\n"
    "    object val end\n";
  TEST_COMPILE(src);
}

TEST_F(ObjectTest, ObjectInMethodWithUnionConstraintShare)
{
  // Union of val and tag derives #share.
  const char* src =
    "actor Tag1\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bar[F: (U32 val | Tag1 tag)]() =>\n"
    "    object val end\n";
  TEST_COMPILE(src);
}

TEST_F(ObjectTest, ObjectInMethodWithUnionConstraintSend)
{
  // Union of iso and tag derives #send.
  const char* src =
    "class iso Iso1\n"
    "  new iso create() => None\n"
    "actor Tag2\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bar[F: (Iso1 iso | Tag2 tag)]() =>\n"
    "    object val end\n";
  TEST_COMPILE(src);
}

TEST_F(ObjectTest, ObjectInMethodWithUnionConstraintAlias)
{
  // Union of ref and tag derives #alias.
  const char* src =
    "actor Tag3\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bar[F: (String ref | Tag3 tag)]() =>\n"
    "    object val end\n";
  TEST_COMPILE(src);
}

TEST_F(ObjectTest, ObjectInMethodWithUnionConstraintAndIftype)
{
  // From issue #2924: iftype inside an object literal that captures type
  // parameters from a method with a union constraint.
  const char* src =
    "interface box FnBox[A, B]\n"
    "  fun apply(a: A): B ?\n"
    "interface ref FnRef[A, B]\n"
    "  fun ref apply(a: A): B ?\n"
    "type Fn[A, B] is (FnBox[A, B] box | FnRef[A, B] ref)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun bar[A, B, F: Fn[A, B]](f: F) =>\n"
    "    object ref\n"
    "      fun ref foo(a: A) ? =>\n"
    "        iftype F <: FnBox[A, B] box then f(consume a)?\n"
    "        elseif F <: FnRef[A, B] ref then f(consume a)?\n"
    "        else error\n"
    "        end\n"
    "    end\n";
  TEST_COMPILE(src);
}

TEST_F(ObjectTest, ErrorInLiteralStopsOnlyItsOwnProgram)
{
  // An error inside an object literal stops the first program's expr pass.
  // The second program, built with the same pass options, must still be
  // checked and report its own error.
  const char* stops =
    "class C\n"
    "  fun f(): Any =>\n"
    "    object fun g(): U8 => None end";

  const char* other =
    "class D\n"
    "  fun g(): U8 => None";

  DO(test_error(stops, "expr"));
  ASSERT_EQ(1U, errors_get_count(opt.check.errors));

  DO(test_error(other, "expr"));
  ASSERT_EQ(2U, errors_get_count(opt.check.errors));
}

TEST_F(ObjectTest, ObjectProvidesTypeParameterRejectedWithoutCrash)
{
  const char* cases[] = {
    "primitive P\n"
    "  fun f[A](x: A) => object is A end\n",

    "class C[A]\n"
    "  fun f() => object is A end\n",

    "trait T\n"
    "primitive P\n"
    "  fun f[A](x: A) => object is (A & T) end\n",

    "trait T\n"
    "type Al[A] is (A & T)\n"
    "primitive P\n"
    "  fun f[A]() => object is Al[A] end\n",

    "type Id[A] is A\n"
    "primitive P\n"
    "  fun f[A]() => object is Id[A] end\n",

    "primitive P\n"
    "  fun f[A](x: Any = object is A end) => None\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src, "expr",
      "invalid provides type. Can only be interfaces, traits and intersects "
      "of those.",
      "invalid type here"));
  }
}

TEST_F(ObjectTest, ObjectProvidesConcreteTypeRejectedWithoutCrash)
{
  const char* cases[] = {
    "class C\n"
    "  fun f() => object is C end\n",

    "actor A\n"
    "  fun f() => object is A end\n",

    "primitive P\n"
    "  fun f() => object is P end\n",

    "struct S\n"
    "  fun f() => object is S end\n",

    "type Self is C\n"
    "class C\n"
    "  fun f() => object is Self end\n",

    "class A\n"
    "  fun f() => object is B end\n"
    "class B\n"
    "  fun g() => object is A end\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src, "expr",
      "invalid provides type. Can only be interfaces, traits and intersects "
      "of those.",
      "invalid type here"));
  }
}

TEST_F(ObjectTest, ObjectProvidesAliasNonTraitRejectedWithoutCrash)
{
  const char* cases[] = {
    "type View[A] is A->C\n"
    "class C\n"
    "  fun f[A: Con #read]() => object is View[A] end\n",

    "trait T\n"
    "type U is (T | None)\n"
    "primitive P\n"
    "  fun f() => object is U end\n",

    "trait T\n"
    "type Tup is (T, T)\n"
    "primitive P\n"
    "  fun f() => object is Tup end\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src, "expr",
      "invalid provides type. Can only be interfaces, traits and intersects "
      "of those.",
      "invalid type here"));
  }
}

TEST_F(ObjectTest, ObjectProvidesViewpointChecksTraitFirst)
{
  // The error in the trait is reported, and not the one in the literal.
  const char* provides[] = {"T", "View[A]"};

  for(const char* type : provides)
  {
    std::string src = std::string("type View[L: Con #read] is L->T\n"
      "primitive P\n"
      "  fun f[A: Con #read]() =>\n"
      "    object is ") + type + "\n"
      "      fun z(): U8 => None\n"
      "    end\n"
      "trait T\n"
      "  fun m(): U8 => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    DO(test_error(src.c_str(), "expr"));
    ASSERT_EQ(1u, errors_get_count(opt.check.errors));
    ASSERT_EQ(8u, errors_get_first(opt.check.errors)->line);
  }
}

TEST_F(ObjectTest, ObjectProvidesTraitWithExprErrorPropagates)
{
  const char* src =
    "primitive P\n"
    "  fun f() => object is (Good & Bad) end\n"
    "trait Good\n"
    "  fun ok(): U8 => 1\n"
    "trait Bad\n"
    "  fun broken(): U8 => None\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ObjectTest, ObjectProvidesForwardDeclaredTraitsInterfacesAndAliases)
{
  const char* src =
    "primitive P\n"
    "  fun direct_trait(): U8 => (object is TDirect end).m()\n"
    "  fun direct_iface(): U8 => (object is IDirect end).m()\n"
    "  fun isect(): U8 => (object is (TIsect & IIsect) end).n()\n"
    "  fun alias_isect(): U8 => (object is A2 end).m()\n"
    "  fun generic_alias(): U8 => (object is Wrap[IWrap] end).m()\n"
    "  fun default_arg(x: TDefault val = object is TDefault end): U8 =>\n"
    "    x.m()\n"
    "type A1 is (TAlias & IAlias)\n"
    "type A2 is A1\n"
    "type Wrap[X] is X\n"
    "trait TDirect\n"
    "  fun m(): U8 => 1\n"
    "interface IDirect\n"
    "  fun m(): U8 => 2\n"
    "trait TIsect\n"
    "  fun m(): U8 => 3\n"
    "interface IIsect\n"
    "  fun n(): U8 => 4\n"
    "trait TAlias\n"
    "  fun m(): U8 => 5\n"
    "interface IAlias\n"
    "  fun n(): U8 => 6\n"
    "interface IWrap\n"
    "  fun m(): U8 => 7\n"
    "trait TDefault\n"
    "  fun m(): U8 => P.default_arg()\n";

  TEST_COMPILE(src);
}

TEST_F(ObjectTest, MethodWithoutResultTypeReturnsNone)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun get(): U64 => 3\n"
    "      fun twice() => get() * 2\n"
    "    end\n"
    "    o.twice() + 1\n";

  const char* errs[] = {"couldn't find 'add' in 'None'", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 7));
}
