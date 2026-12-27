#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/genopt.h>

#include <string>

#include "util.h"

// Compile, reach, and IR tests for inherited literals using the test builtin.
// Tests that inspect anonymous_classes() counts live in inherited_literal.cc.
class InheritedLiteralCompileTest : public PassTest
{
protected:
  // `depth + 1` traits where each trait's two literals provide the next trait
  // with A and with Array[A] val.
  std::string fan_out_traits(size_t depth)
  {
    std::string src;

    for(size_t i = 0; i < depth; i++)
    {
      std::string t = "T" + std::to_string(i);
      std::string next = "T" + std::to_string(i + 1);
      src += "trait " + t + "[A: Any val]\n";
      src += "  fun a" + std::to_string(i) + "(): Any val => object val is " +
        next + "[A] end\n";
      src += "  fun b" + std::to_string(i) + "(): Any val => object val is " +
        next + "[Array[A] val] end\n";
    }

    src += "trait T" + std::to_string(depth) + "[A: Any val]\n";
    src += "  fun z(): String => \"z\"\n";
    src += "class val C is T0[U8]\n";
    src += "  new val create() => None\n";
    src += "actor Main\n";
    src += "  new create(env: Env) => C.a0(); C.b0()\n";
    return src;
  }

  // `depth` levels of traits declared bottom-up (T_depth .. T0), each with
  // typed returns of the next trait with A and Array[A] val.
  std::string growth_array_fan_out(size_t depth)
  {
    std::string src =
      "trait T" + std::to_string(depth) + "[A: Any val]\n"
      "  fun z(): String => \"z\"\n";

    for(size_t i = depth; i > 0; i--)
    {
      size_t cur = i - 1;
      std::string t = "T" + std::to_string(cur);
      std::string next = "T" + std::to_string(i);
      src += "trait " + t + "[A: Any val]\n";
      src += "  fun a" + std::to_string(cur) + "(): " + next +
        "[A] val => object val is " + next + "[A] end\n";
      src += "  fun b" + std::to_string(cur) + "(): " + next +
        "[Array[A] val] val => object val is " + next + "[Array[A] val] end\n";
    }

    src +=
      "primitive K\n"
      "  fun mk(): T0[U8] val => object val is T0[U8] end\n"
      "class val C2\n"
      "  new val create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => K.mk().a0(); K.mk().b0()\n";
    return src;
  }
};

TEST_F(InheritedLiteralCompileTest, UnprovidedAndUncalledTraitLiteralsCompile)
{
  struct Case
  {
    const char* name;
    const char* src;
  } const cases[] = {
    {"capture_of_overridable_call_without_inheritor",
      "primitive Name\n"
      "  fun apply[X](x: X): String =>\n"
      "    iftype X <: U64 then \"u64\" else \"other\" end\n"
      "  fun cat(a: String, b: String): String => a\n"
      "trait T[A: Any val]\n"
      "  fun get(): (U64 | None) => None\n"
      "  fun label(): String => \"leaf\"\n"
      "  fun m(): T[Array[A] val] val =>\n"
      "    let v = get()\n"
      "    object val is T[Array[A] val]\n"
      "      fun label(): String =>\n"
      "        Name.cat(Name[(U64 | None)](v), Name(v))\n"
      "    end\n"
      "class val C\n"
      "  new val create() => None\n"
      "  fun get(): U64 => 1\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"captures_local_in_trait_without_inheritor",
      "trait T\n"
      "  fun get(): U64 => 1\n"
      "  fun m(): Any val =>\n"
      "    let v = get()\n"
      "    object val\n"
      "      fun label(): U64 => v + 1\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"captures_self_and_lambda_without_inheritor",
      "trait Convert[In: Any val, Out: Any val]\n"
      "  fun apply(src: In): Out\n"
      "  fun val into[Into: Any val](from: {(Out): Into} val):\n"
      "    Convert[In, Into] val\n"
      "  =>\n"
      "    let self: Convert[In, Out] val = this\n"
      "    object val is Convert[In, Into]\n"
      "      fun apply(src: In): Into => from(self(src))\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"captures_this_typed_as_trait_with_no_implementer",
      "trait T\n"
      "  fun name(): String => \"T\"\n"
      "  fun val m(): T val =>\n"
      "    let me: T val = this\n"
      "    object val is T\n"
      "      fun name(): String => me.name()\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"captures_this_with_no_provider",
      "trait T\n"
      "  fun name(): String => \"T\"\n"
      "  fun val m(): T val =>\n"
      "    let me = this\n"
      "    object val is T\n"
      "      fun name(): String => me.name()\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"growing_cycle_between_traits_without_inheritor",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"T\"\n"
      "  fun m(): U[Array[A] val] val => object val is U[Array[A] val] end\n"
      "trait U[A: Any val]\n"
      "  fun n(): String => \"U\"\n"
      "  fun k(): V[Array[A] val] val => object val is V[Array[A] val] end\n"
      "trait V[A: Any val]\n"
      "  fun n(): String => \"V\"\n"
      "  fun j(): U[Array[A] val] val => object val is U[Array[A] val] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"growing_interface_literal_unused",
      "interface I[A: Any val]\n"
      "  fun n(): String => \"I\"\n"
      "  fun m(): I[Array[A] val] val => object val is I[Array[A] val] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"growing_literal_in_generic_class_never_instantiated",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "class G[B: Any val] is T[B]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"growing_literal_inherited_by_generic_subtrait",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "trait T2[B: Any val] is T[B]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"growing_literal_inherited_by_subtrait_no_class",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "trait T2 is T[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"growing_type_in_iftype_branch_no_provider",
      "interface val Showable\n"
      "  fun show(): String\n"
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): String =>\n"
      "    iftype A <: Showable val then\n"
      "      (object val is T[Array[A] val] end).n()\n"
      "    else \"other\" end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"inherited_body_keeps_trait_types_no_inheritor",
      "trait Foo\n"
      "  fun mk(): (U8 | None)\n"
      "  fun f(): String =>\n"
      "    var v = mk()\n"
      "    let s1 = match v | let u: U8 => \"u8\" | None => \"none\" end\n"
      "    v = None\n"
      "    s1\n"
      "  fun g(): Foo val => object val is Foo fun mk(): U8 => 3 end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"literal_of_own_trait_in_unprovided_trait",
      "trait T\n"
      "  fun m(): T val => object val is T end\n"
      "  fun n(): String => \"n\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"map_combinator_renamed_parameters_no_inheritor",
      "trait Src[T0: Any val]\n"
      "  fun val get(): T0\n"
      "  fun val map[Z: Any val](f: {(T0): Z} val): Src[Z] val =>\n"
      "    let self: Src[T0] val = this\n"
      "    object val is Src[Z]\n"
      "      fun val get(): Z => f(self.get())\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"map_combinator_without_inheritor",
      "trait Src[A: Any val]\n"
      "  fun val get(): A\n"
      "  fun val map[Z: Any val](f: {(A): Z} val): Src[Z] val =>\n"
      "    let self: Src[A] val = this\n"
      "    object val is Src[Z]\n"
      "      fun val get(): Z => f(self.get())\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"mutual_traits_growing_without_inheritor",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"T\"\n"
      "  fun a(): U[A] val => object val is U[A] end\n"
      "  fun b(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "trait U[B: Any val]\n"
      "  fun n(): String => \"U\"\n"
      "  fun k(): T[B] val => object val is T[B] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"own_trait_literal_calls_later_method_unprovided",
      "trait T\n"
      "  fun cat(a: String, b: String): String => a\n"
      "  fun p(s: String): String => cat((object val is T end).name(), s)\n"
      "  fun name(): String => \"T\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"polymorphic_recursion_across_two_unprovided_traits",
      "trait T[A: Any val]\n"
      "  fun m(): U[Array[A] val] val => object val is U[Array[A] val] end\n"
      "trait U[A: Any val]\n"
      "  fun n(): String => \"U\"\n"
      "  fun k(): U[Array[A] val] val => object val is U[Array[A] val] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"polymorphic_recursion_in_unprovided_trait",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"polymorphic_recursion_inside_lambda_unprovided",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): {(): T[Array[A] val] val} val =>\n"
      "    {(): T[Array[A] val] val => object val is T[Array[A] val] end}\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"recursion_through_growing_literal_without_inheritor",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "  fun d(k: U64): U64 => if k == 0 then 0 else m().d(k - 1) + 1 end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"recursion_through_subtrait_in_unprovided_trait",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"T\"\n"
      "  fun m(): T[Array[A] val] val => object val is S[Array[A] val] end\n"
      "trait S[A: Any val] is T[A]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"three_growing_literals_in_one_trait",
      "class val W1[X: Any val]\n"
      "class val W2[X: Any val]\n"
      "class val W3[X: Any val]\n"
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m1(): T[W1[A]] val => object val is T[W1[A]] end\n"
      "  fun m2(): T[W2[A]] val => object val is T[W2[A]] end\n"
      "  fun m3(): T[W3[A]] val => object val is T[W3[A]] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"three_type_arguments_rewritten_returned_as_any",
      "trait T[A0: Any val, A1: Any val, A2: Any val]\n"
      "  fun name(): String => \"t\"\n"
      "  fun f0(): Any val => object val is T[U8, A1, A2] end\n"
      "  fun f1(): Any val => object val is T[A0, U8, A2] end\n"
      "  fun f2(): Any val => object val is T[A0, A1, U8] end\n"
      "class val C is T[U16, U16, U16]\n"
      "  new val create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"three_type_arguments_rewritten_without_inheritor",
      "trait T[A0: Any val, A1: Any val, A2: Any val]\n"
      "  fun name(): String => \"t\"\n"
      "  fun f0(): T[U8, A1, A2] val => object val is T[U8, A1, A2] end\n"
      "  fun f1(): T[A0, U8, A2] val => object val is T[A0, U8, A2] end\n"
      "  fun f2(): T[A0, A1, U8] val => object val is T[A0, A1, U8] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"traits_build_growing_literals_class_provides_one",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): U[Array[A] val] val => object val is U[Array[A] val] end\n"
      "trait U[A: Any val]\n"
      "  fun k(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "class C is U[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"traits_build_growing_literals_of_each_other",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"T\"\n"
      "  fun m(): U[Array[A] val] val => object val is U[Array[A] val] end\n"
      "trait U[A: Any val]\n"
      "  fun n(): String => \"U\"\n"
      "  fun k(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"traits_build_growing_literals_one_has_no_defaults",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): U[Array[A] val] val => object val is U[Array[A] val] end\n"
      "trait U[A: Any val]\n"
      "  fun k(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"union_type_argument_in_unused_trait",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[(A | U8)] val => object val is T[(A | U8)] end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"wrap_same_type_argument_without_inheritor",
      "trait Src[T0: Any val]\n"
      "  fun val get(): T0\n"
      "  fun val wrap(f: {(T0): T0} val): Src[T0] val =>\n"
      "    let self: Src[T0] val = this\n"
      "    object val is Src[T0]\n"
      "      fun val get(): T0 => f(self.get())\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_compile(c.src, "reach"));
  }
}

TEST_F(InheritedLiteralCompileTest, CaptureInPlainClassMethodCompilesToIR)
{
  const char* src =
    "class C\n"
    "  fun get(): U64 => 1\n"
    "  fun m(): Any val =>\n"
    "    let v = get()\n"
    "    object val\n"
    "      fun label(): U64 => v + 1\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => C.m()\n";

  DO(test_compile(src, "ir"));
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(InheritedLiteralCompileTest,
  CapturesValueNarrowedByOverrideCompilesToIR)
{
  // The test builtin lacks string(), size(), and u8().
  set_builtin(NULL);

  const char* src =
    "trait T\n"
    "  fun get(): (U8 | String) => U8(1)\n"
    "  fun m(): Any val =>\n"
    "    let v = get()\n"
    "    object val fun k(): U8 => v.string().size().u8() end\n"
    "class C1 is T\n"
    "  fun get(): String => \"x\"\n"
    "actor Main\n"
    "  new create(env: Env) => C1.m()\n";

  DO(test_compile(src, "ir"));
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(InheritedLiteralCompileTest, FanOutThroughTraitChainReaches)
{
  for(size_t depth : {12u, 24u})
  {
    SCOPED_TRACE(depth);
    TearDown();
    SetUp();
    std::string src = fan_out_traits(depth);
    DO(test_compile(src.c_str(), "reach"));
  }
}

TEST_F(InheritedLiteralCompileTest, ArrayTypeArgFanOutGrowthReaches)
{
  for(size_t depth : {12u, 22u})
  {
    SCOPED_TRACE(depth);
    TearDown();
    SetUp();
    std::string src = growth_array_fan_out(depth);
    DO(test_compile(src.c_str(), "reach"));
  }
}

TEST_F(InheritedLiteralCompileTest, SixParameterPermutationsNamedClassReaches)
{
  const char* src =
    "trait T[A1, A2, A3, A4, A5, A6]\n"
    "  fun rot(): T[A2, A3, A4, A5, A6, A1] val\n"
    "  fun swp(): T[A2, A1, A3, A4, A5, A6] val\n"
    "class val R[A1, A2, A3, A4, A5, A6] is T[A1, A2, A3, A4, A5, A6]\n"
    "  new val create() => None\n"
    "  fun rot(): T[A2, A3, A4, A5, A6, A1] val => R[A2, A3, A4, A5, A6, A1]\n"
    "  fun swp(): T[A2, A1, A3, A4, A5, A6] val => R[A2, A1, A3, A4, A5, A6]\n"
    "class C is T[U8, U16, U32, U64, I8, I16]\n"
    "  new create() => None\n"
    "  fun rot(): T[U16, U32, U64, I8, I16, U8] val =>\n"
    "    R[U16, U32, U64, I8, I16, U8]\n"
    "  fun swp(): T[U16, U8, U32, U64, I8, I16] val =>\n"
    "    R[U16, U8, U32, U64, I8, I16]\n"
    "actor Main\n"
    "  new create(env: Env) => C.rot().swp().rot()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(InheritedLiteralCompileTest, RotateAndSwapReachAll720Orders)
{
  const char* src =
    "trait T[A1, A2, A3, A4, A5, A6]\n"
    "  fun rot(): T[A2, A3, A4, A5, A6, A1] val =>\n"
    "    object is T[A2, A3, A4, A5, A6, A1] end\n"
    "  fun swp(): T[A2, A1, A3, A4, A5, A6] val =>\n"
    "    object is T[A2, A1, A3, A4, A5, A6] end\n"
    "class C is T[U8, U16, U32, U64, I8, I16]\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => C.rot().swp().rot()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(InheritedLiteralCompileTest, UnprovidedTraitGrowingLiteralsInIftypeCompile)
{
  struct Case
  {
    const char* name;
    const char* src;
  } const cases[] = {
    {"growing_union_literal_no_provider",
      "interface val Showable\n"
      "  fun show(): String\n"
      "trait Foo[A: Any val]\n"
      "  fun mk(): A\n"
      "  fun f(): String =>\n"
      "    iftype A <: Showable val then mk().show() else \"other\" end\n"
      "  fun w(): Foo[(Array[A] val | None)] val =>\n"
      "    object val is Foo[(Array[A] val | None)]\n"
      "      fun mk(): (Array[A] val | None) => None\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"or_none_literal_no_provider",
      "interface val Showable\n"
      "  fun show(): String\n"
      "primitive P\n"
      "trait Foo[A: Any val]\n"
      "  fun mk(): A\n"
      "  fun f(): String =>\n"
      "    iftype A <: Showable val then mk().show() else \"other\" end\n"
      "  fun w(): Foo[(A | None)] val =>\n"
      "    object val is Foo[(A | None)]\n"
      "      fun mk(): (A | None) => None\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"object_literal_in_iftype_branch_of_unused_trait",
      "trait T[A: Any val]\n"
      "  fun depth(): USize => 0\n"
      "trait U[A: Any val]\n"
      "  fun make(): USize =>\n"
      "    iftype A <: U8 then\n"
      "      let inner: T[Array[A] val] val =\n"
      "        object val is T[Array[A] val] end\n"
      "      inner.depth()\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_compile(c.src, "reach"));
  }
}
