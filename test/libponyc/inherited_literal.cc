#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <ast/id.h>
#include <pkg/package.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// How many classes object literals and lambdas make: a literal written in a
// trait's method makes one class, when the trait is checked, and every type
// that provides the trait uses that class.
class InheritedLiteralTest : public PassTest
{
protected:
  virtual void SetUp()
  {
    PassTest::SetUp();
    set_builtin(NULL);
  }

  // The anonymous classes (not lambda-type interfaces) in the test package.
  size_t anonymous_classes()
  {
    size_t count = 0;

    for(ast_t* f = ast_child(module); f != NULL; f = ast_sibling(f))
    {
      for(ast_t* e = ast_child(f); e != NULL; e = ast_sibling(e))
      {
        switch(ast_id(e))
        {
          case TK_CLASS:
          case TK_PRIMITIVE:
          case TK_ACTOR:
            if(ast_name(ast_child(e))[0] == '$')
              count++;
            break;

          default: {}
        }
      }
    }

    return count;
  }

  // A chain of `depth` traits, each with two methods whose object literals
  // provide the next trait and capture the receiver, and a class that
  // inherits from the first.
  std::string trait_chain(size_t depth)
  {
    std::string src;

    for(size_t i = 0; i < depth; i++)
    {
      std::string t = "T" + std::to_string(i);
      std::string next = "T" + std::to_string(i + 1);
      src += "trait " + t + "\n";
      src += "  fun name(): String => \"" + t + "\"\n";

      for(const char* m : {"a", "b"})
      {
        src += std::string("  fun val f") + m + "(): " + next + " val =>\n";
        src += "    let me = this\n";
        src += "    object val is " + next + "\n";
        src += std::string("      fun name(): String => \"") + m +
          "\" + me.name()\n";
        src += "    end\n";
      }
    }

    src += "trait T" + std::to_string(depth) + "\n";
    src += "  fun name(): String => \"end\"\n";
    src += "class val C is T0\n";
    src += "  new val create() => None\n";
    src += "actor Main\n";
    src += "  new create(env: Env) =>\n";
    src += "    env.out.print(C.fa().fb().name())\n";
    return src;
  }
};

TEST_F(InheritedLiteralTest, TraitChainOfFour)
{
  // Two literals in each of four traits: one class for each, made in its
  // trait, not one class per path through the chain.
  std::string src = trait_chain(4);
  TEST_COMPILE(src.c_str());
  ASSERT_EQ(8U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, TraitChainOfSixteen)
{
  // As TraitChainOfFour, with sixteen traits: 32 classes.
  std::string src = trait_chain(16);
  TEST_COMPILE(src.c_str());
  ASSERT_EQ(32U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, SelfReferenceSharesTraitClass)
{
  // One class, the trait's, which C uses.
  const char* src =
    "trait T\n"
    "  fun name(): String => \"T\"\n"
    "  fun m(): T val => object val is T end\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = C.m()\n"
    "    let b = a.m()\n"
    "    let c = b.m()\n"
    "    env.out.print((a is b).string() + \" \" + (b is c).string())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, TwoHostsShareTraitClass)
{
  // C1 and C2 share the trait's class.
  const char* src =
    "trait T\n"
    "  fun n(): String => \"n\"\n"
    "  fun m(): T val => object val is T end\n"
    "class C1 is T\n"
    "  new create() => None\n"
    "class C2 is T\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print((C1.m() is C2.m()).string() + \" \" + (C1.m() is C1.m()).string() + \" \" + (C1.m().m() is C2.m().m()).string() + \" \" + (C1.m() is C1.m().m()).string())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, SelfCaptureOneClass)
{
  // The trait's class, which captures me: T val, also serves C.
  const char* src =
    "trait T\n"
    "  fun name(): String => \"T\"\n"
    "  fun val m(): T val =>\n"
    "    let me = this\n"
    "    object val is T\n"
    "      fun name(): String => \"inner of \" + me.name()\n"
    "    end\n"
    "primitive C is T\n"
    "  fun name(): String => \"C\"\n"
    "actor Main\n"
    "  new create(env: Env) => env.out.print(C.m().name()); env.out.print(C.m().m().name())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, ArrayCaptureClassPerTrait)
{
  // One class for T0.fa's literal and one for T1.fa's, each capturing an
  // array of its trait's type.
  const char* src =
    "trait T0\n"
    "  fun name(): String => \"t0\"\n"
    "  fun val fa(): T1 val =>\n"
    "    let me = recover val [this] end\n"
    "    object val is T1\n"
    "      fun name(): String => \"a\" + try me(0)?.name() else \"\" end\n"
    "    end\n"
    "trait T1\n"
    "  fun name(): String => \"t1\"\n"
    "  fun val fa(): T2 val =>\n"
    "    let me = recover val [this] end\n"
    "    object val is T2\n"
    "      fun name(): String => \"a\" + try me(0)?.name() else \"\" end\n"
    "    end\n"
    "trait T2\n"
    "  fun name(): String => \"t2\"\n"
    "class val C is T0\n"
    "  new val create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print(C.fa().fa().name())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(2U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, SubTraitUsesTraitClass)
{
  // T0's class serves S and C, which get fa through S.
  const char* src =
    "trait T0\n"
    "  fun name(): String => \"t0\"\n"
    "  fun val fa(): T2 val =>\n"
    "    let me = recover val [this] end\n"
    "    object val is T2\n"
    "      fun name(): String => \"a\" + try me(0)?.name() else \"\" end\n"
    "    end\n"
    "trait S is T0\n"
    "  fun name(): String => \"s\"\n"
    "trait T2\n"
    "  fun name(): String => \"t2\"\n"
    "class val C is S\n"
    "  new val create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print(C.fa().name())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, ThreeLiteralsThreeClasses)
{
  // One class for each of P's three literals, which also serve C.
  const char* src =
    "trait P\n"
    "  fun name(): String => \"p\"\n"
    "  fun val c0(): P val =>\n"
    "    let me = this\n"
    "    object val is P\n"
    "      fun name(): String => \"c0(\" + me.name() + \")\"\n"
    "    end\n"
    "  fun val c1(): P val =>\n"
    "    let me = this\n"
    "    object val is P\n"
    "      fun name(): String => \"c1(\" + me.name() + \")\"\n"
    "    end\n"
    "  fun val c2(): P val =>\n"
    "    let me = this\n"
    "    object val is P\n"
    "      fun name(): String => \"c2(\" + me.name() + \")\"\n"
    "    end\n"
    "class val C is P\n"
    "  new val create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print(C.c0().c1().c0().name())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(3U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, EachTraitLiteralMakesOneClass)
{
  // A class for each of the 32 trait literals, and one for K's literal.
  const char* src =
    "trait T16[A: Any val]\n"
    "  fun z(): String => \"z\"\n"
    "trait T15[A: Any val]\n"
    "  fun a15(): T16[Array[A] val] val => object val is T16[Array[A] val] end\n"
    "  fun b15(): T16[(A, U8)] val => object val is T16[(A, U8)] end\n"
    "trait T14[A: Any val]\n"
    "  fun a14(): T15[Array[A] val] val => object val is T15[Array[A] val] end\n"
    "  fun b14(): T15[(A, U8)] val => object val is T15[(A, U8)] end\n"
    "trait T13[A: Any val]\n"
    "  fun a13(): T14[Array[A] val] val => object val is T14[Array[A] val] end\n"
    "  fun b13(): T14[(A, U8)] val => object val is T14[(A, U8)] end\n"
    "trait T12[A: Any val]\n"
    "  fun a12(): T13[Array[A] val] val => object val is T13[Array[A] val] end\n"
    "  fun b12(): T13[(A, U8)] val => object val is T13[(A, U8)] end\n"
    "trait T11[A: Any val]\n"
    "  fun a11(): T12[Array[A] val] val => object val is T12[Array[A] val] end\n"
    "  fun b11(): T12[(A, U8)] val => object val is T12[(A, U8)] end\n"
    "trait T10[A: Any val]\n"
    "  fun a10(): T11[Array[A] val] val => object val is T11[Array[A] val] end\n"
    "  fun b10(): T11[(A, U8)] val => object val is T11[(A, U8)] end\n"
    "trait T9[A: Any val]\n"
    "  fun a9(): T10[Array[A] val] val => object val is T10[Array[A] val] end\n"
    "  fun b9(): T10[(A, U8)] val => object val is T10[(A, U8)] end\n"
    "trait T8[A: Any val]\n"
    "  fun a8(): T9[Array[A] val] val => object val is T9[Array[A] val] end\n"
    "  fun b8(): T9[(A, U8)] val => object val is T9[(A, U8)] end\n"
    "trait T7[A: Any val]\n"
    "  fun a7(): T8[Array[A] val] val => object val is T8[Array[A] val] end\n"
    "  fun b7(): T8[(A, U8)] val => object val is T8[(A, U8)] end\n"
    "trait T6[A: Any val]\n"
    "  fun a6(): T7[Array[A] val] val => object val is T7[Array[A] val] end\n"
    "  fun b6(): T7[(A, U8)] val => object val is T7[(A, U8)] end\n"
    "trait T5[A: Any val]\n"
    "  fun a5(): T6[Array[A] val] val => object val is T6[Array[A] val] end\n"
    "  fun b5(): T6[(A, U8)] val => object val is T6[(A, U8)] end\n"
    "trait T4[A: Any val]\n"
    "  fun a4(): T5[Array[A] val] val => object val is T5[Array[A] val] end\n"
    "  fun b4(): T5[(A, U8)] val => object val is T5[(A, U8)] end\n"
    "trait T3[A: Any val]\n"
    "  fun a3(): T4[Array[A] val] val => object val is T4[Array[A] val] end\n"
    "  fun b3(): T4[(A, U8)] val => object val is T4[(A, U8)] end\n"
    "trait T2[A: Any val]\n"
    "  fun a2(): T3[Array[A] val] val => object val is T3[Array[A] val] end\n"
    "  fun b2(): T3[(A, U8)] val => object val is T3[(A, U8)] end\n"
    "trait T1[A: Any val]\n"
    "  fun a1(): T2[Array[A] val] val => object val is T2[Array[A] val] end\n"
    "  fun b1(): T2[(A, U8)] val => object val is T2[(A, U8)] end\n"
    "trait T0[A: Any val]\n"
    "  fun a0(): T1[Array[A] val] val => object val is T1[Array[A] val] end\n"
    "  fun b0(): T1[(A, U8)] val => object val is T1[(A, U8)] end\n"
    "primitive K\n"
    "  fun mk(): T0[U8] val => object val is T0[U8] end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print(\"ok\")\n"
    "    K.mk().a0(); K.mk().b0()\n";

  DO(test_compile(src, "reach"));
  ASSERT_EQ(33U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, GenericTraitLiteralMakesOneClass)
{
  // Two classes, for the literals in f1 and f2. C uses f1's class at [U8].
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun n(): String => \"T1\"\n"
    "  fun f1(): T2[A] val => object val is T2[A] end\n"
    "trait T2[A: Any val]\n"
    "  fun n(): String => \"T2\"\n"
    "  fun f2(): T1[A] val => object val is T1[A] end\n"
    "class val C is T1[U8]\n"
    "  new val create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print((C.f1() is C.f1().f2().f1()).string() + \" \" + (C.f1().f2() is C.f1().f2().f1().f2()).string())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(2U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, LambdaWithoutTypeParameters)
{
  // The lambda mentions no type parameter, so its class takes none.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](): {(): U8} val => {(): U8 => 1}\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = P.f[U8]()\n"
    "    let b = P.f[String]()\n"
    "    env.out.print((a is b).string())\n"
    "    env.out.print(((digestof a) == (digestof b)).string())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());

  size_t checked = 0;

  for(ast_t* f = ast_child(module); f != NULL; f = ast_sibling(f))
  {
    for(ast_t* e = ast_child(f); e != NULL; e = ast_sibling(e))
    {
      token_id id = ast_id(e);

      if(((id == TK_CLASS) || (id == TK_PRIMITIVE) || (id == TK_ACTOR)) &&
        (ast_name(ast_child(e))[0] == '$'))
      {
        ASSERT_EQ(TK_NONE, ast_id(ast_childidx(e, 1)));
        checked++;
      }
    }
  }

  ASSERT_EQ(1U, checked);
}

TEST_F(InheritedLiteralTest, CaptureFreeLiteralOneClass)
{
  // One class for the capture-free literal, written in T's m. C's m and D's m
  // use that class, so they add none.
  const char* src =
    "trait T\n"
    "  fun val m(): T val => object val is T end\n"
    "class val C is T\n"
    "  new val create() => None\n"
    "class val D is T\n"
    "  new val create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = C.m(); let b = a.m(); let d = b.m()\n"
    "    let e = D.m(); let f = e.m()\n"
    "    env.out.print((a is b).string() + \" \" + (b is d).string() + \" \" + (a is e).string() + \" \" + (b is f).string())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, SubTraitWithCapture)
{
  // T0's class for mk, which captures v: (U64 | None) as T0's get() types it
  // and also serves S, and the class for M's literal.
  const char* src =
    "primitive Name\n"
    "  fun apply[X](x: X): String =>\n"
    "    iftype X <: U64 then \"u64\" else \"other\" end\n"
    "trait T0\n"
    "  fun get(): (U64 | None) => None\n"
    "  fun lab(): String => \"t0\"\n"
    "  fun mk(): T0 val =>\n"
    "    let v = get()\n"
    "    object val is T0\n"
    "      fun lab(): String => Name(v)\n"
    "    end\n"
    "trait S is T0\n"
    "  fun get(): U64 => 1\n"
    "  fun mk2(): T0 val => mk()\n"
    "trait M\n"
    "  fun mm(): S val => object val is S end\n"
    "class val C is M\n"
    "  new val create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print(C.mm().mk().lab() + \"|\" + C.mm().mk2().lab())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(2U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, TypedLambdaReturnShared)
{
  // One class for the lambda, shared by C1 and C2.
  const char* src =
    "trait T\n"
    "  fun g(): {(U64): U64} val => {(x) => x}\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print((C1.g() is C2.g()).string() + \" \" + (C1.g() is C1.g()).string())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, TypedLambdaLetShared)
{
  // One class for the lambda, shared by C1 and C2.
  const char* src =
    "trait T\n"
    "  fun g(): {(U64): U64} val =>\n"
    "    let f: {(U64): U64} val = {(x) => x}\n"
    "    f\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print((C1.g() is C2.g()).string() + \" \" + (C1.g() is C1.g()).string())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, TypedLambdaArrayShared)
{
  // One class for the lambda, shared by C1 and C2.
  const char* src =
    "trait T\n"
    "  fun g(): {(U64): U64} val ? =>\n"
    "    let a = [as {(U64): U64} val: {(x) => x}]\n"
    "    a(0)?\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try env.out.print((C1.g()? is C2.g()?).string() + \" \" + (C1.g()? is C1.g()?).string()) end\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

TEST_F(InheritedLiteralTest, TypedLambdaTupleShared)
{
  // One class for the lambda, shared by C1 and C2.
  const char* src =
    "trait T\n"
    "  fun g(): {(U64): U64} val =>\n"
    "    let t: ({(U64): U64} val, U8) = ({(x) => x}, 1)\n"
    "    t._1\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print((C1.g() is C2.g()).string() + \" \" + (C1.g() is C1.g()).string())\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1U, anonymous_classes());
}

namespace
{

struct SourceLocEntry
{
  std::string type_name;
  std::string method_name;
  uint64_t line;
};

std::vector<SourceLocEntry> collect_source_locs(ast_t* pkg)
{
  std::vector<SourceLocEntry> locs;

  for(ast_t* f = ast_child(pkg); f != NULL; f = ast_sibling(f))
  {
    for(ast_t* e = ast_child(f); e != NULL; e = ast_sibling(e))
    {
      if(ast_id(e) != TK_PRIMITIVE)
        continue;

      AST_GET_CHILDREN(e, id, typeparams, cap, provides, members);
      (void)typeparams;
      (void)cap;
      (void)provides;

      if((id == NULL) || (ast_name(id)[0] != '$') || (members == NULL) ||
        (ast_id(members) != TK_MEMBERS))
        continue;

      const char* tname = NULL;
      const char* mname = NULL;
      bool has_line = false;
      uint64_t line_num = 0;

      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
      {
        if(ast_id(m) != TK_FUN)
          continue;

        AST_GET_CHILDREN(m, mcap, fn_id, mtypeparams, params, result, guard,
          can_error, body);
        (void)mcap;
        (void)mtypeparams;
        (void)params;
        (void)result;
        (void)guard;
        (void)can_error;

        if((body == NULL) || (ast_id(body) != TK_SEQ))
          continue;

        ast_t* val = ast_child(body);
        if(val == NULL)
          continue;

        const char* fn = ast_name(fn_id);

        if((strcmp(fn, "type_name") == 0) && (ast_id(val) == TK_STRING))
          tname = ast_name(val);
        else if((strcmp(fn, "method_name") == 0) && (ast_id(val) == TK_STRING))
          mname = ast_name(val);
        else if((strcmp(fn, "line") == 0) && (ast_id(val) == TK_INT))
        {
          has_line = true;
          line_num = ast_int(val)->low;
        }
      }

      if((tname != NULL) && (mname != NULL) && has_line)
        locs.push_back({tname, mname, line_num});
    }
  }

  return locs;
}

bool has_source_loc(const std::vector<SourceLocEntry>& locs,
  const char* type_name, const char* method_name,
  std::optional<uint64_t> line = std::nullopt)
{
  for(const auto& loc : locs)
  {
    if((loc.type_name == type_name) && (loc.method_name == method_name) &&
      (!line.has_value() || (loc.line == *line)))
      return true;
  }

  return false;
}

} // namespace

TEST_F(InheritedLiteralTest,
  SourceLocationTypeNameBesideInheritedCapturingLiteral)
{
  // C inherits T.mk from t.pony, whose object literal captures a local ($1$1).
  // The literal in Entry must report its __loc type_name as $1$2.
  std::string dir = make_test_dir(
    testing::TempDir() + "ponyc_source_loc_two_files");

  struct DirGuard
  {
    std::string path;
    ~DirGuard()
    {
      std::error_code ec;
      std::filesystem::remove_all(path, ec);
      EXPECT_FALSE(ec) << ec.message();
    }
  } guard{dir};

  auto write_file = [&](const char* name, const char* content)
  {
    std::ofstream fh(dir + "/" + name, std::ios::binary);
    fh << content;
    fh.close();
    ASSERT_TRUE(fh.good()) << name;
  };

  DO(write_file("main.pony",
    "class C is T\n"
    "class Entry\n"
    "  fun run() =>\n"
    "    C.mk()\n"
    "    let o = object val fun n(): String => __loc.type_name() end\n"
    "    o.n()\n"));

  DO(write_file("t.pony",
    "trait T\n"
    "  fun mk(): Any val =>\n"
    "    let v: U8 = 1\n"
    "    object val fun k(): U8 => v end\n"));

  std::string builtin_src = std::string(default_builtin()) +
    "interface val SourceLoc\n"
    "  fun file(): String\n"
    "  fun type_name(): String\n"
    "  fun method_name(): String\n"
    "  fun line(): USize\n"
    "  fun pos(): USize\n";
  add_module("builtin", builtin_src.c_str());
  add_module_path("prog", dir.c_str());

  ASSERT_TRUE(limit_passes(&opt, "expr"));
  program = program_load(stringtab(opt.strtab, "prog"), &opt);
  errors_print(opt.check.errors);
  ASSERT_NE((ast_t*)NULL, program);

  ast_t* pkg = ast_child(program);
  ASSERT_NE((ast_t*)NULL, pkg);
  auto locs = collect_source_locs(pkg);
  EXPECT_EQ(1U, locs.size());
  EXPECT_TRUE(has_source_loc(locs, "$1$2", "n"));
}

TEST_F(InheritedLiteralTest, SourceLocationTypeNameOfLibraryTraitLiteralShared)
{
  // lib's trait T returns an object literal whose name() uses __loc.
  // The shared literal class lives in lib ($2$0), and the consumer package
  // creates neither an anonymous class nor a __loc primitive of its own.
  const char* lib_src =
    "interface val Named\n"
    "  fun name(): String\n"
    "trait T\n"
    "  fun mk(): Named val =>\n"
    "    object val is Named\n"
    "      fun name(): String => __loc.type_name()\n"
    "    end\n";

  const char* src =
    "use l = \"lib\"\n"
    "class val C is l.T\n"
    "  new val create() => None\n"
    "class val D is l.T\n"
    "  new val create() => None\n"
    "class Entry\n"
    "  fun run() =>\n"
    "    let t: l.T val = C\n"
    "    C.mk().name()\n"
    "    D.mk().name()\n"
    "    t.mk().name()\n";

  add_source_loc_to_builtin();
  add_module("lib", lib_src);
  TEST_COMPILE(src);

  EXPECT_EQ(0U, anonymous_classes());
  EXPECT_TRUE(collect_source_locs(module).empty());

  ast_t* lib_pkg = ast_get(program, stringtab(opt.strtab, "lib"));
  ASSERT_NE((ast_t*)NULL, lib_pkg);
  auto locs = collect_source_locs(lib_pkg);
  EXPECT_EQ(1U, locs.size());
  EXPECT_TRUE(has_source_loc(locs, "$2$0", "name"));
}

TEST_F(InheritedLiteralTest,
  SourceLocationTypeNamesCountLiteralsNotInheritedMethods)
{
  // Do not add or remove lines in src: assertions below check __loc at
  // lines 7 and 9. Two object literals provide T, whose here() calls Where
  // with a __loc default. o.own's __loc reports $1$1 at line 7, and o2.own's
  // __loc reports $1$3 at line 9 (after o at $1$1 and o.own's __loc primitive
  // at $1$2); o's inherited here() adds no anonymous type.
  const char* src =
    "primitive Where\n"
    "  fun apply(l: SourceLoc = __loc): SourceLoc => l\n"
    "trait T\n"
    "  fun here(): SourceLoc => Where()\n"
    "class Entry\n"
    "  fun run() =>\n"
    "    let o = object val is T fun own(): SourceLoc => Where() end\n"
    "    o.own()\n"
    "    let o2 = object val is T fun own(): String => __loc.type_name() end\n"
    "    o2.own()\n";

  add_source_loc_to_builtin();
  TEST_COMPILE(src);

  auto locs = collect_source_locs(module);
  EXPECT_EQ(3U, locs.size());
  EXPECT_TRUE(has_source_loc(locs, "$1$1", "own", 7));
  EXPECT_TRUE(has_source_loc(locs, "$1$3", "own", 9));
}
