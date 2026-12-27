#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <utility>
#include <vector>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_COMPILE_IN_DEFAULTS(decls, method) \
  DO(compile_in_defaults(decls, method))

#define TEST_ERROR_IN_DEFAULTS(decls, method, err) \
  DO(reject_in_defaults(decls, method, err))


// A program whose trait or interface `T1`, as `kind` says, has the default
// method `method`, which class U1 inherits. `decls` come first.
static std::string in_default(const char* kind, const char* decls,
  const char* method)
{
  return std::string(decls) + kind + " T1\n" + method +
    "class U1 is T1\nactor Main\n  new create(env: Env) => None\n";
}

// `src` with an interface in place of each trait.
static std::string with_interfaces(const char* src)
{
  std::string r = src;

  for(size_t i = r.find("trait "); i != std::string::npos;
    i = r.find("trait ", i))
    r.replace(i, 5, "interface");

  return r;
}

// Object literals and lambdas in the default methods and the default arguments
// of traits and interfaces. Their text means the same, and gets the same
// errors, as in a class.
class DefaultLiteralTest : public PassTest
{
protected:
  // Compiles `method` as the default method of a trait and of an interface.
  void compile_in_defaults(const char* decls, const char* method)
  {
    DO(test_compile(in_default("trait", decls, method).c_str(), "ir"));
    DO(test_compile(in_default("interface", decls, method).c_str(), "ir"));
  }

  // Compiles `src`, or checks that it gets the one error `err`, with its traits
  // and with interfaces in place of them. Each of `modules` is the path and the
  // source of a package that it uses.
  void check_traits_and_interfaces(const char* src, const char* err = NULL,
    const std::vector<std::pair<const char*, const char*>>& modules = {})
  {
    for(bool interfaces : {false, true})
    {
      TearDown();
      SetUp();

      std::vector<std::string> texts;
      texts.push_back(interfaces ? with_interfaces(src) : src);

      for(const auto& m : modules)
        texts.push_back(interfaces ? with_interfaces(m.second) : m.second);

      for(size_t i = 0; i < modules.size(); i++)
        add_module(modules[i].first, texts[i + 1].c_str());

      SCOPED_TRACE(texts[0]);

      if(err == NULL)
      {
        TEST_COMPILE(texts[0].c_str());
      } else {
        TEST_ERRORS_1(texts[0].c_str(), err);
      }
    }
  }

  // `method` gets the one error `err` as the default method of a trait and of
  // an interface.
  void reject_in_defaults(const char* decls, const char* method,
    const char* err)
  {
    for(const char* kind : {"trait", "interface"})
    {
      TearDown();
      SetUp();
      TEST_ERRORS_1(in_default(kind, decls, method).c_str(), err);
    }
  }
};


TEST_F(DefaultLiteralTest, DefaultTypeArgViewpointOfClassTypeInLambda)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class C2[X: Con #read, Y = X->Foo ref]\n",
    "  fun f() =>\n"
    "    let l = {(x: C2[Foo]) => None}\n");
}

TEST_F(DefaultLiteralTest, DefaultTypeArgViewpointOfLambdaTypeInLambda)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class C2[X, Y = box->X]\n",
    "  fun f() =>\n"
    "    let l = {(x: C2[{()}]) => None}\n");
}

// `B->A` is a legal viewpoint, also where the default puts it under `box->`.
TEST_F(DefaultLiteralTest, DefaultTypeArgOverViewpointInObjectField)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class G[X]\n"
    "class C2[X, Y = G[box->X]]\n",
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    let o = object\n"
    "      let z: (C2[G[B->A]] | None) = None\n"
    "    end\n");
}

TEST_F(DefaultLiteralTest, DefaultTypeArgViewpointOfUnionRejected)
{
  TEST_ERROR_IN_DEFAULTS(
    "class C2[X: Con #read, Y = X->X]\n",
    "  fun f[A: Any #read]() =>\n"
    "    let l = {(x: C2[(A | None)]) => None}\n",
    "type argument is outside its constraint");
}

TEST_F(DefaultLiteralTest, DefaultTypeArgViewpointOfAliasOfUnionRejected)
{
  TEST_ERROR_IN_DEFAULTS(
    "type View[X] is box->X\n"
    "class C2[X, T: Con #read = View[X], Y = T->X]\n",
    "  fun f[A: Con #read]() =>\n"
    "    let l = {(x: C2[(A | None)]) => None}\n",
    "a constructable constraint can only be fulfilled by a concrete type "
    "argument");
}

TEST_F(DefaultLiteralTest, AliasOfViewpointInLambdaResult)
{
  TEST_COMPILE_IN_DEFAULTS(
    "type Opt[Y] is (Y | None)\n",
    "  fun f[A: Any #read]() =>\n"
    "    let l = {(): Opt[box->A] => None}\n");
}

TEST_F(DefaultLiteralTest, LambdaTypeAsTypeArgInLambda)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class G[X]\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n",
    "  fun f(): USize =>\n"
    "    let l = {(m: G[{()}]): USize => m.size()}\n"
    "    l(G[{()}])\n");
}

TEST_F(DefaultLiteralTest, LambdaTypeAsTypeArgInObjectLiteral)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class G[X]\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n",
    "  fun f(): USize =>\n"
    "    let o = object fun g(m: G[{()}]): USize => m.size() end\n"
    "    o.g(G[{()}])\n");
}

// The constraint of `E` holds for `A` only under the condition, so the literal
// tests the condition again.
TEST_F(DefaultLiteralTest,
  IftypeDefaultLambdaRepeatsConditionThatNamesItsParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface val E[X: E[X]]\n"
    "  fun e(x: X): Bool\n",
    "  fun f[A: Any val](a: A): Bool =>\n"
    "    iftype A <: E[A] then\n"
    "      {(x: A): Bool => iftype A <: E[A] then x.e(x) else false end}(a)\n"
    "    else\n"
    "      false\n"
    "    end\n");
}

TEST_F(DefaultLiteralTest, IftypeDefaultLambdaTypeOfNarrowedParameterAsTypeArg)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class G[X]\n",
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: U8 then\n"
    "      let l = {(x: G[{(A)}]) => None}\n"
    "    end\n");
}

TEST_F(DefaultLiteralTest,
  IftypeDefaultLambdaTypeOfNarrowedParameterUnderViewpoint)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class G[X]\n",
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: U8 then\n"
    "      let l = {(x: G[box->{(A)}]) => None}\n"
    "    end\n");
}

TEST_F(DefaultLiteralTest, IftypeDefaultLambdaInnerSupertypeWithLambdaType)
{
  TEST_COMPILE_IN_DEFAULTS(
    "trait val Bar\n"
    "trait val G[X]\n",
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: Bar val then\n"
    "      let l = {() => iftype A <: G[{(A)} val] val then None end}\n"
    "    end\n");
}

TEST_F(DefaultLiteralTest,
  IftypeDefaultLambdaInnerSupertypeWithDefaultTypeArgViewpoint)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "trait val Bar\n"
    "trait val G[X]\n"
    "class D[X, Y = box->X]\n",
    "  fun f[A: Con val](a: A) =>\n"
    "    iftype A <: Bar val then\n"
    "      let l = {() => iftype A <: G[D[{(A)} val]] val then None end}\n"
    "    end\n");
}

TEST_F(DefaultLiteralTest, IftypeDefaultActorLiteralFieldInitialiser)
{
  TEST_COMPILE_IN_DEFAULTS(
    "trait Bar\n",
    "  fun f[A: Any #read]() =>\n"
    "    let o = object\n"
    "      let z: (Any tag | None) =\n"
    "        iftype A <: Bar #any then None else None end\n"
    "      be g() => None\n"
    "    end\n");
}

TEST_F(DefaultLiteralTest, IftypeDefaultLambdaIftypeAsOperand)
{
  TEST_COMPILE_IN_DEFAULTS(
    "",
    "  fun f[A: Any val](a: A): U8 =>\n"
    "    let l = {(x: U8): U8 => x + (iftype A <: U8 then 1 else 2 end)}\n"
    "    l(0)\n");
}

// An `iftype` in a literal doesn't apply the condition of the `iftype` around
// the literal.
TEST_F(DefaultLiteralTest, IftypeInLiteralTextCantUseTheEnclosingCondition)
{
  const struct { const char* literal; const char* error; } cases[] =
  {
    {"{(x: A): U32 => iftype A <: U8 then x.v() else 0 end}",
      "couldn't find 'v'"},
    {"{(x: A): U32 =>\n"
      "        iftype A <: U16 then 1 elseif A <: U8 then x.v() else 0 end\n"
      "      }",
      "couldn't find 'v'"},
    {"object\n"
      "        fun g(x: A) => iftype A <: U8 then let y: HasV = x end\n"
      "      end",
      "right side must be a subtype of left side"},
    {"{(x: A) =>\n"
      "        let m = {(y: A): U32 => iftype A <: U8 then y.v() else 0 end}\n"
      "        m(x)\n"
      "      }",
      "couldn't find 'v'"}
  };

  for(const auto& c : cases)
  {
    for(const char* kind : {"trait", "interface", "primitive"})
    {
      TearDown();
      SetUp();
      std::string src = std::string(
        "interface val HasV\n"
        "  fun v(): U32\n") + kind + " T1\n"
        "  fun f[A: Any val](a: A) =>\n"
        "    iftype A <: HasV then\n"
        "      let l = " + c.literal + "\n"
        "    end\n";
      SCOPED_TRACE(src);
      TEST_ERRORS_1(src.c_str(), c.error);
      // Without the inner condition, the first text ends in "in 'Any'".
      ASSERT_STREQ(c.error, errors_get_first(opt.check.errors)->msg);
    }
  }
}

TEST_F(DefaultLiteralTest, IftypeInLiteralTextCanTestTheEnclosingConditionToo)
{
  for(const char* kind : {"trait", "interface", "primitive"})
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "interface val HasV\n"
      "  fun v(): U32\n") + kind + " T1\n"
      "  fun f[A: Any val](a: A) =>\n"
      "    iftype A <: HasV then\n"
      "      let l = {(x: A): U32 =>\n"
      "        iftype A <: (U8 & HasV) then x.v() else 0 end\n"
      "      }\n"
      "    end\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(DefaultLiteralTest, InheritedLiteralOwnTypeParamViewpointOverUnion)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class K[X]\n",
    "  fun f() =>\n"
    "    let o = object\n"
    "      fun g[Q: Con #read](x: K[Q->(Foo ref | None)]) => None\n"
    "    end\n");
}

TEST_F(DefaultLiteralTest, InheritedLiteralViewpointOverUnion)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class K[X]\n",
    "  fun f[A: Con #read]() =>\n"
    "    let l = {(x: K[A->(Foo ref | None)]) => None}\n");
}

// Two provided defaults that hold literals never clash, however they are
// written.
TEST_F(DefaultLiteralTest, LiteralDefaultsNameOwnTypeParamsAccepted)
{
  const char* src =
    "trait A[X]\n"
    "  fun f(x: Any val = {(y: X) => None} val)\n"
    "trait B[Y]\n"
    "  fun f(x: Any val = {(y: Y) => None} val)\n"
    "trait C[Z] is (A[Z] & B[Z])";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsNameOwnMethodTypeParamsAccepted)
{
  const char* src =
    "trait A\n"
    "  fun f[X](x: Any val = {(y: X) => None} val)\n"
    "trait B\n"
    "  fun f[Y](x: Any val = {(y: Y) => None} val)\n"
    "trait C is (A & B)";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest,
  LiteralDefaultsWithWrittenAndDefaultCapabilityAccepted)
{
  const char* src =
    "class Foo\n"
    "trait A\n"
    "  fun f(x: Any val = {(y: Foo) => None} val)\n"
    "trait B\n"
    "  fun f(x: Any val = {(y: Foo ref) => None} val)\n"
    "trait C is (A & B)";

  DO(check_traits_and_interfaces(src));
}

// The argument of each type isn't resolved in the traits pass.
TEST_F(DefaultLiteralTest,
  LiteralDefaultsWithDefaultCapabilityOfUnresolvedTypeAccepted)
{
  const struct { const char* a; const char* b; } cases[] =
  {
    {"{(y: Array[{()}]) => None} val", "{(y: Array[{()}] ref) => None} val"},
    {"{(y: Array[({()}, U8)]) => None} val",
      "{(y: Array[({()}, U8)] ref) => None} val"},
    {"{(y: Array[Array[{()}]]) => None} val",
      "{(y: Array[Array[{()}] ref] ref) => None} val"},
    {"{(y: {(Array[{()}])}) => None} val",
      "{(y: {(Array[{()}] ref)}) => None} val"},
    {"object val fun g[Q](y: Array[Q]) => None end",
      "object val fun g[Q](y: Array[Q] ref) => None end"}
  };

  for(const auto& c : cases)
  {
    for(const char* provider : {"trait C", "interface C", "class C"})
    {
      TearDown();
      SetUp();
      std::string src = std::string(
        "trait A\n"
        "  fun f(x: Any val = ") + c.a + ")\n"
        "trait B\n"
        "  fun f(x: Any val = " + c.b + ") => None\n" +
        provider + " is (A & B)";
      SCOPED_TRACE(src);

      if(std::string(provider) != "class C")
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(),
          "method 'f' is provided both with and without a body");
      }
    }
  }
}

// `Array`'s default capability is `ref`.
TEST_F(DefaultLiteralTest, LiteralDefaultsWithOtherCapabilityAccepted)
{
  for(const char* other : {"Array[{()}]", "Array[{()}] ref"})
  {
    std::string src = std::string(
      "trait A\n"
      "  fun f(x: Any val = {(y: Array[{()}] val) => None} val)\n"
      "trait B\n"
      "  fun f(x: Any val = {(y: ") + other + ") => None} val)\n"
      "trait C is (A & B)";

    DO(check_traits_and_interfaces(src.c_str()));
  }
}

TEST_F(DefaultLiteralTest,
  LiteralDefaultsWithDefaultCapabilityOfEachKindOfTypeAccepted)
{
  const struct { const char* kind; const char* cap; } kinds[] =
  {
    {"trait", "ref"}, {"trait val", "val"}, {"interface", "ref"},
    {"interface tag", "tag"}, {"primitive", "val"}, {"struct", "ref"},
    {"actor", "tag"}, {"class", "ref"}, {"class val", "val"}
  };

  for(const auto& k : kinds)
  {
    TearDown();
    SetUp();
    std::string src = std::string(k.kind) + " K[X]\n"
      "trait A\n"
      "  fun f(x: Any val = {(y: K[{()}]) => None} val)\n"
      "trait B\n"
      "  fun f(x: Any val = {(y: K[{()}] " + k.cap + ") => None} val)\n"
      "trait C is (A & B)";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultsWithWrittenAndDefaultTypeArgAccepted)
{
  const char* src =
    "class G[X, Y = U8]\n"
    "trait A\n"
    "  fun f(x: Any val = {(y: G[U8]) => None} val)\n"
    "trait B\n"
    "  fun f(x: Any val = {(y: G[U8, U8]) => None} val)\n"
    "trait C is (A & B)";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsWithViewpointDefaultTypeArgAccepted)
{
  const char* src =
    "class Foo\n"
    "class G[X: Con #read, Y = X->Foo ref]\n"
    "trait A\n"
    "  fun f(x: Any val = {(y: G[Foo]) => None} val)\n"
    "trait B\n"
    "  fun f(x: Any val = {(y: G[Foo ref]) => None} val)\n"
    "trait C is (A & B)";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsWithLambdaTypeArgAccepted)
{
  const char* src =
    "class G[X]\n"
    "trait A[X]\n"
    "  fun f(x: Any val = {(y: G[{(X)}]) => None} val)\n"
    "trait B[Y]\n"
    "  fun f(x: Any val = {(y: G[{(Y)}]) => None} val)\n"
    "trait C[Z] is (A[Z] & B[Z])";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest,
  LiteralDefaultsWithViewpointDefaultOfLambdaTypeArgAccepted)
{
  const char* src =
    "class Foo\n"
    "class G[X, Y = box->X]\n"
    "trait A\n"
    "  fun f(x: Any val = {(y: G[{()}]) => None} val)\n"
    "trait B\n"
    "  fun f(x: Any val = {(y: G[{()}]) => None} val)\n"
    "trait C is (A & B)";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsWithOwnTypeParamAccepted)
{
  const char* src =
    "trait A[X]\n"
    "  fun f(x: Any val =\n"
    "    object val fun g[Q](y: Array[Q], z: X) => None end)\n"
    "trait B[Y]\n"
    "  fun f(x: Any val =\n"
    "    object val fun g[Q](y: Array[Q], z: Y) => None end)\n"
    "trait C[Z] is (A[Z] & B[Z])";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest,
  LiteralDefaultsWithIftypeOnOwnMethodTypeParamAccepted)
{
  const char* src =
    "trait val N\n"
    "trait A\n"
    "  fun f[X: Any val](x: Any val = {() =>\n"
    "    iftype X <: N then let q: (X | None) = None end} val)\n"
    "trait B\n"
    "  fun f[Y: Any val](x: Any val = {() =>\n"
    "    iftype Y <: N then let q: (Y | None) = None end} val)\n"
    "trait C is (A & B)";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsWithGuardedMethodAccepted)
{
  const char* src =
    "trait val N\n"
    "trait A[X: Any val]\n"
    "  fun f(x: Any val = object val\n"
    "    fun g(y: X): U8 => 0\n"
    "    fun g(y: X): U8 iftype X <: N => 1\n"
    "  end)\n"
    "trait B[Y: Any val]\n"
    "  fun f(x: Any val = object val\n"
    "    fun g(y: Y): U8 => 0\n"
    "    fun g(y: Y): U8 iftype Y <: N => 1\n"
    "  end)\n"
    "trait C[Z: Any val] is (A[Z] & B[Z])";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsUnderDifferentTypeArgsAccepted)
{
  const char* src =
    "trait A[X]\n"
    "  fun f(x: Any val = {(y: X) => None} val)\n"
    "trait C is (A[U8] & A[U16])";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsNameTypesOfDifferentPackagesAccepted)
{
  const char* a =
    "class Foo\n"
    "trait A\n"
    "  fun f(x: Any val = {(y: Foo) => None} val)";

  const char* b =
    "class Foo\n"
    "trait B\n"
    "  fun f(x: Any val = {(y: Foo) => None} val)";

  const char* src =
    "use a = \"a\"\n"
    "use b = \"b\"\n"
    "trait C is (a.A & b.B)";

  DO(check_traits_and_interfaces(src,
    NULL,
    {{"a", a}, {"b", b}}));
}

// `Q` isn't resolved in the traits pass, but `G` is.
TEST_F(DefaultLiteralTest, LiteralDefaultsNameGenericTypesOfTwoPackagesAccepted)
{
  const char* a =
    "class G[X]\n"
    "trait A\n"
    "  fun f(x: Any val = object val fun g[Q](y: G[Q]) => None end)";

  const char* b =
    "class G[X]\n"
    "trait B\n"
    "  fun f(x: Any val = object val fun g[Q](y: G[Q]) => None end)";

  const char* src =
    "use a = \"a\"\n"
    "use b = \"b\"\n"
    "trait C is (a.A & b.B)";

  DO(check_traits_and_interfaces(src,
    NULL,
    {{"a", a}, {"b", b}}));
}

TEST_F(DefaultLiteralTest,
  LiteralDefaultsNameEachKindOfTypeOfTwoPackagesAccepted)
{
  const struct { const char* a; const char* b; } decls[] =
  {
    {"trait G[X]\n", "trait G[X]\n"},
    {"interface G[X]\n", "interface G[X]\n"},
    {"primitive G[X]\n", "primitive G[X]\n"},
    {"struct G[X]\n", "struct G[X]\n"},
    {"actor G[X]\n", "actor G[X]\n"},
    {"type G[X] is Array[X]\n", "type G[X] is (Array[X] | None)\n"}
  };

  for(const auto& d : decls)
  {
    std::string a = std::string(d.a) +
      "trait A\n"
      "  fun f(x: Any val = {(y: G[{()}]) => None} val)";
    std::string b = std::string(d.b) +
      "trait B\n"
      "  fun f(x: Any val = {(y: G[{()}]) => None} val)";

    const char* src =
      "use a = \"a\"\n"
      "use b = \"b\"\n"
      "trait C is (a.A & b.B)";

    DO(check_traits_and_interfaces(src,
      NULL,
      {{"a", a.c_str()}, {"b", b.c_str()}}));
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultsOfTwoPackagesNameOneTypeAccepted)
{
  const char* a =
    "trait A\n"
    "  fun f(x: Any val = {(y: Array[{()}]) => None} val)";

  const char* b =
    "trait B\n"
    "  fun f(x: Any val = {(y: Array[{()}]) => None} val)";

  const char* src =
    "use a = \"a\"\n"
    "use b = \"b\"\n"
    "trait C is (a.A & b.B)";

  DO(check_traits_and_interfaces(src, NULL, {{"a", a}, {"b", b}}));
}

// `X` in the default is the package's primitive, not the type parameter of a
// type that provides the trait.
TEST_F(DefaultLiteralTest, LiteralDefaultNamesValueShadowedInProvider)
{
  const char* a =
    "primitive X\n"
    "trait T\n"
    "  fun f(x: Any val = {(): Any val => X} val)";

  const char* src =
    "use a = \"a\"\n"
    "trait T2[X] is a.T\n"
    "trait C is (T2[U8] & a.T)";

  DO(check_traits_and_interfaces(src, NULL, {{"a", a}}));
}

TEST_F(DefaultLiteralTest, LiteralDefaultOwnTypeParamNamedLikeProvidersType)
{
  const char* a =
    "trait T\n"
    "  fun f(x: Any val = object val fun g[Q](y: Q) => None end)";

  const char* src =
    "use a = \"a\"\n"
    "class Q\n"
    "trait T2 is a.T\n"
    "trait C is (T2 & a.T)";

  DO(check_traits_and_interfaces(src, NULL, {{"a", a}}));
}

TEST_F(DefaultLiteralTest, LiteralDefaultWithUnknownNameRejected)
{
  const struct { const char* type; const char* err; } cases[] =
  {
    {"Nope[{()}]", "can't find definition of 'Nope'"},
    {"zz.Nope[{()}]", "can't find module 'zz'"},
    {"Nope", "can't find definition of 'Nope'"},
    {"Array", "not enough type arguments"},
    {"X[{()}]", "can't qualify a type parameter with type arguments"},
    {"lib._G[{()}]", "can't access a private type from another module"},
    {"lib._G[U8]", "can't access a private type from another module"},
    {"lib._Al[U8]", "can't access a private type from another module"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "use lib = \"lib\"\n"
      "trait A[X]\n"
      "  fun f(x: Any val = {(y: ") + c.type + ") => None} val) => None\n"
      "class C is A[U8]";

    DO(check_traits_and_interfaces(src.c_str(), c.err,
      {{"lib", "class _G[X]\ntype _Al[X] is Array[X]"}}));
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultsOfBehavioursAccepted)
{
  const char* src =
    "trait A[X]\n"
    "  be f(x: Any val = {(y: X) => None} val)\n"
    "trait B[Y]\n"
    "  be f(x: Any val = {(y: Y) => None} val)\n"
    "trait C[Z] is (A[Z] & B[Z])";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultOfSecondParameterAccepted)
{
  const char* src =
    "trait A[X]\n"
    "  fun f(z: U8, x: Any val = {(y: X) => None} val)\n"
    "trait B[Y]\n"
    "  fun f(z: U8, x: Any val = {(y: Y) => None} val)\n"
    "trait C[Z] is (A[Z] & B[Z])";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsOfSpecializedMethodAccepted)
{
  const char* rest =
    "trait A[X: Any val]\n"
    "  fun f(x: Any val = {(y: X) => None} val): U8 => 0\n"
    "  fun f(x: Any val = {(y: X) => None} val): U8 iftype X <: N => 1\n"
    "trait B[Y: Any val]\n"
    "  fun f(x: Any val = {(y: Y) => None} val): U8 => 0\n"
    "  fun f(x: Any val = {(y: Y) => None} val): U8 iftype Y <: N => 1\n"
    "trait C[Z: Any val] is (A[Z] & B[Z])";

  // Every `Any val` type fits the first `N` when it is an interface, so the
  // guard always holds.
  for(const char* n : {"trait val N\n", "trait val N\n  fun n(): U8\n"})
    DO(check_traits_and_interfaces((std::string(n) + rest).c_str()));
}

// The default of a specialization whose guard always holds, or has a clause
// that always holds, matches the same default in another trait. The method's
// type parameter can be bounded by the trait's.
TEST_F(DefaultLiteralTest, LiteralDefaultNamesNarrowedMethodTypeParamAccepted)
{
  const char* literals[] =
  {
    "{(y: A) => None} val",
    "{() => G[A]} val",
    "{() => iftype A <: U8 then None end} val",
    "{() => iftype A <: U8 then None elseif A <: String then None end} val",
    "{() => iftype A <: E[A] then None end} val",
    "object val fun g(y: (A | None)): U8 => 1 end"
  };

  // The guard in `T1`, and the one in `T2`, if it has one.
  const struct { const char* a; const char* b; } guards[] =
  {
    {"A <: B", NULL},
    {"A <: N", "A <: N and A <: Any val"},
    {"A <: N and A <: B", "A <: N"}
  };

  const char* rest[] =
  {
    "trait C is (T1[Any val] & T2[Any val])",
    "trait C is (T2[Any val] & T1[Any val])",
    "trait T3 is (T1[Any val] & T2[Any val])\ntrait C is T3"
  };

  for(const char* constraint : {"Any val", "B"})
  {
    for(const char* literal : literals)
    {
      std::string f = std::string("  fun f[A: ") + constraint +
        "](x: Any val = " + literal + "): U8";

      for(const auto& g : guards)
      {
        std::string a = "trait T1[B: Any val]\n" + f + " => 1\n" +
          f + " iftype " + g.a + " => 2\n";
        std::string b = "trait T2[B: Any val]\n" + f + "\n";

        if(g.b != NULL)
          b += f + " iftype " + g.b + "\n";

        for(const char* r : rest)
        {
          std::string src =
            "class G[X]\n"
            "trait val E[X]\n"
            "  fun e(): X\n"
            "trait val N\n"
            "  fun n(): U8\n" + a + b + r;

          SCOPED_TRACE(src);
          DO(check_traits_and_interfaces(src.c_str()));
        }
      }
    }
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultNamesNarrowedRefTypeParamAccepted)
{
  const char* src =
    "trait T1[B: Any ref]\n"
    "  fun f[A: Any ref](x: Any val = {(y: A) => None} val): U8 => 1\n"
    "  fun f[A: Any ref](x: Any val = {(y: A) => None} val): U8\n"
    "    iftype A <: B => 2\n"
    "trait T2\n"
    "  fun f[A: Any ref](x: Any val = {(y: A) => None} val): U8\n"
    "trait C is (T1[Any ref] & T2)";

  DO(check_traits_and_interfaces(src));
}

// The traits give `B` different constraints, so the capability of `D` differs
// in their templates. With the same type argument for `B`, the methods have the
// same constraint for `D`.
TEST_F(DefaultLiteralTest, LiteralDefaultNamesTypeParamBoundedByTraitsAccepted)
{
  const char* defaults[] =
  {
    "{(y: D) => None} val",
    "{(y: Array[D]) => None} val",
    "{(y: box->D) => None} val",
    "{() => iftype D <: U8 then None end} val",
    "object val fun g(y: (D | None)) => None end"
  };

  const struct { const char* a; const char* b; } bounds[] =
  {
    {"Any val", "Any #any"},
    {"Any #any", "Any val"},
    {"Any #share", "Any #read"}
  };

  const char* guards[] = {NULL, "B <: Any val", "D <: B"};

  for(const char* def : defaults)
  {
    std::string f = std::string("  fun f[D: B](x: Any val = ") + def + "): U8";

    for(const auto& b : bounds)
    {
      for(const char* g : guards)
      {
        std::string src = std::string("trait T1[B: ") + b.a + "]\n" +
          f + " => 1\n";

        if(g != NULL)
          src += f + " iftype " + g + " => 2\n";

        src += std::string("trait T2[B: ") + b.b + "]\n" + f + "\n"
          "trait C[Z: Any val] is (T1[Z] & T2[Z])\n"
          "trait K is (T2[U8] & T1[U8])";

        SCOPED_TRACE(src);
        DO(check_traits_and_interfaces(src.c_str()));
      }
    }
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultWithViewpointOfOwnTypeParamAccepted)
{
  const char* src =
    "class Foo\n"
    "trait T[A: Con #read]\n"
    "  fun f[D: Con #read](x: Any val = {(y: A->(D | None)) => None} val) =>\n"
    "    None\n"
    "trait M[A: Con #read] is T[A]\n"
    "class C is (T[Foo ref] & M[Foo ref])";

  DO(check_traits_and_interfaces(src));
}

// #send* and #any* have members that are ephemeral, so a type parameter with
// one records a `!` or a `^` as a change of its capability.
TEST_F(DefaultLiteralTest,
  LiteralDefaultWithEphemeralityOfStarTypeParamAccepted)
{
  const char* literals[] =
  {
    "{(y: A!) => None} val",
    "{(): (A^ | None) => None} val",
    "{(y: A!): (A! | None) => iftype A <: U8 then None end} val"
  };

  // The declaration of f in T1 and in T2, the guard of a specialization in T1,
  // and the provides list. T2 has that specialization too, with `Any tag`
  // instead of B.
  const struct { const char* a; const char* b; const char* guard;
    const char* provides; } cases[] =
  {
    {"T1[A: Any #send*] f", "T2[A: Any #send*] f", "", "T1[Z] & T2[Z]"},
    {"T1[A: Any #any*] f", "T2[A: Any #any*] f", "", "T2[Z] & T1[Z]"},
    {"T1[B: Any #any*] f[A: B]", "T2[B: Any #send*] f[A: B]", "",
      "T1[U8] & T2[U8]"},
    {"T1[B: Any #send*] f[A: B]", "T2[B: Any val] f[A: B]", "",
      "T1[U8] & T2[U8]"},
    {"T1[B: Any val] f[A: B]", "T2[B: Any #any*] f[A: B]", "",
      "T2[U8] & T1[U8]"},
    {"T1[B: Any #any] f[A: Any #send*]", "T2 f[A: Any #send*]", "A <: B",
      "T1[Any tag] & T2"},
    {"T1[B: Any #any] f[A: Any #any*]", "T2 f[A: Any #any*]", "A! <: B",
      "T2 & T1[Any tag]"}
  };

  for(const char* literal : literals)
  {
    for(const auto& c : cases)
    {
      std::string a = c.a;
      std::string b = c.b;
      size_t split_a = a.rfind(" f");
      size_t split_b = b.rfind(" f");
      std::string params = std::string("(x: Any val = ") + literal + "): U8";
      std::string fun_a = "  fun " + a.substr(split_a + 1) + params;
      std::string src = "trait " + a.substr(0, split_a) + "\n" + fun_a +
        " => 1\n";

      if(c.guard[0] != '\0')
        src += fun_a + " iftype " + c.guard + " => 2\n";

      std::string fun_b = "  fun " + b.substr(split_b + 1) + params;
      src += "trait " + b.substr(0, split_b) + "\n" + fun_b + "\n";

      if(c.guard[0] != '\0')
      {
        std::string guard = c.guard;
        guard.replace(guard.rfind('B'), 1, "Any tag");
        src += fun_b + " iftype " + guard + "\n";
      }

      src += std::string("trait C[Z: Any #send*] is (") + c.provides + ")\n";
      SCOPED_TRACE(src);
      DO(check_traits_and_interfaces(src.c_str()));
    }
  }
}

TEST_F(DefaultLiteralTest,
  LiteralDefaultWithOtherEphemeralityOfTypeParamAccepted)
{
  const struct { const char* a; const char* b; } types[] =
  {
    {"A!", "A"},
    {"A", "A!"},
    {"A^", "A"},
    {"A!", "A^"}
  };

  for(const char* cap : {"#send", "#send*", "#any", "#any*"})
  {
    for(const auto& t : types)
    {
      auto fun = [&](const char* type) {
        return std::string("  fun f[A: Any ") + cap +
          "](x: Any val = {(): (" + type + " | None) => None} val): U8";
      };
      std::string src = "trait T1\n" + fun(t.a) + " => 1\n"
        "trait T2\n" + fun(t.b) + "\n"
        "trait C is (T1 & T2)";
      SCOPED_TRACE(src);
      DO(check_traits_and_interfaces(src.c_str()));
    }
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultWithAliasedStarConstraint)
{
  // The constraint in T1, and the one in T2.
  const struct { const char* a; const char* b; } caps[] =
  {
    {"#send*!", "#send"},
    {"#any*!", "#any"},
    {"#send*", "#send"},
    {"#any*", "#any"}
  };

  const char* literals[][2] =
  {
    {"{[X: ", "]() => None} val"},
    {"object val fun g[X: ", "]() => None end"}
  };

  // The type argument of H isn't resolved in the default of an inherited
  // method, so H gets its capability in another way than Any.
  const char* types[] = {"Any ", "H[{()}] "};

  for(const auto& c : caps)
  {
    for(const auto& literal : literals)
    {
      for(const char* type : types)
      {
        for(const char* provides : {"T1 & T2", "T2 & T1"})
        {
          auto fun = [&](const char* cap) {
            return std::string("  fun f(x: Any val = ") + literal[0] + type +
              cap + literal[1] + "): U8";
          };
          std::string src = "class H[Q: Any #any]\n"
            "trait T1\n" + fun(c.a) + " => 1\n"
            "trait T2\n" + fun(c.b) + "\n"
            "trait C is (" + provides + ")";
          SCOPED_TRACE(src);
          DO(check_traits_and_interfaces(src.c_str()));
        }
      }
    }
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultNamesOtherNarrowedTypeParamAccepted)
{
  const struct { const char* a; const char* b; } defaults[] =
  {
    {"{(y: A) => None} val", "{(y: D) => None} val"},
    {"{() => iftype A <: U8 then None end} val",
      "{() => iftype D <: U8 then None end} val"}
  };

  for(const auto& d : defaults)
  {
    std::string a = std::string("  fun f[A: Any val, D: Any val]("
      "x: Any val = ") + d.a + "): U8";
    std::string src =
      "trait T1[B: Any val]\n" + a + " => 1\n" + a + " iftype A <: B => 2\n"
      "trait T2\n"
      "  fun f[A: Any val, D: Any val](x: Any val = " + d.b + "): U8\n"
      "trait C is (T1[Any val] & T2)";

    SCOPED_TRACE(src);
    DO(check_traits_and_interfaces(src.c_str()));
  }
}

// After the traits pass, the compiler simplifies the specializations that `B`
// and `T3` inherit, which makes each `f` again.
TEST_F(DefaultLiteralTest, LiteralDefaultOfRebuiltMethodAccepted)
{
  const char* rest =
    "trait A[X: Any val]\n"
    "  fun f(x: Any val = {(y: X) => None} val): U8 => 0\n"
    "  fun f(x: Any val = {(y: X) => None} val): U8 iftype X <: N => 1\n"
    "trait B[Y: Any val] is A[Y]\n"
    "  fun f(x: Any val = {(y: Y) => None} val): U8 iftype Y <: N => 2\n"
    "trait T3[Z: Any val] is (B[Z] & A[Z])\n"
    "primitive P\n"
    "  fun g(u: B[U8]): A[U8] => u\n"
    "  fun h[Z: Any val](u: T3[Z]): B[Z] => u\n";

  // Every `Any val` type fits the first `N` when it is an interface, so the
  // guard always holds.
  for(const char* n : {"trait val N\n", "trait val N\n  fun n(): U8\n"})
    DO(check_traits_and_interfaces((std::string(n) + rest).c_str()));
}

TEST_F(DefaultLiteralTest,
  LiteralDefaultsNameQualifiedTypesOfTwoPackagesAccepted)
{
  const char* oa = "class G[X]";
  const char* ob = "class G[X]";
  const char* a =
    "use o = \"oa\"\n"
    "trait A\n"
    "  fun f(x: Any val = object val fun g[Q](y: o.G[Q]) => None end)";
  const char* b =
    "use o = \"ob\"\n"
    "trait B\n"
    "  fun f(x: Any val = object val fun g[Q](y: o.G[Q]) => None end)";

  const char* src =
    "use a = \"a\"\n"
    "use b = \"b\"\n"
    "trait C is (a.A & b.B)";

  DO(check_traits_and_interfaces(src,
    NULL,
    {{"oa", oa}, {"ob", ob}, {"a", a}, {"b", b}}));
}

TEST_F(DefaultLiteralTest, LiteralDefaultsWithNestedUnresolvedTypeArgAccepted)
{
  for(const char* nested : {"H[{()}]", "Al[{()}]"})
  {
    std::string src = std::string(
      "class Foo\n"
      "class H[X]\n"
      "type Al[X] is H[X]\n"
      "class G[X: Con #read, Y = X->Foo ref]\n"
      "trait A\n"
      "  fun f(x: Any val = {(y: G[") + nested + "]) => None} val)\n"
      "trait B\n"
      "  fun f(x: Any val = {(y: G[" + nested + "]) => None} val)\n"
      "trait C is (A & B)";

    DO(check_traits_and_interfaces(src.c_str()));
  }
}

// `{()}` isn't resolved in the traits pass, so the first type has
// no `Y` there.
TEST_F(DefaultLiteralTest,
  LiteralDefaultsWithUnresolvedAndDefaultTypeArgAccepted)
{
  const char* src =
    "class G[X, Y = U8]\n"
    "trait A\n"
    "  fun f(x: Any val = {(y: G[{()}]) => None} val)\n"
    "trait B\n"
    "  fun f(x: Any val = {(y: G[{()}, U8]) => None} val)\n"
    "trait C is (A & B)";

  DO(check_traits_and_interfaces(src));
}

TEST_F(DefaultLiteralTest, LiteralDefaultWithBareTypeArgRejected)
{
  const char* src =
    "class Foo\n"
    "class G[X: Con #read, Y = X->Foo ref]\n"
    "trait A\n"
    "  fun f(x: Any val = {(y: G[@{()}]) => None} val)";

  DO(check_traits_and_interfaces(src,
    "a bare type cannot be used as a type argument"));
}

// The type of a call that supplies the argument holds an unchecked copy of the
// default. A call that doesn't supply it uses the checked default, and the
// calls checked after it do too, so each program has one call.
TEST_F(DefaultLiteralTest, CallsOfMethodWithLiteralDefault)
{
  const struct { const char* type; const char* literal; } defaults[] =
  {
    // A default type argument made from a lambda type.
    {"class G[X, Y = X^]\n", "{(y: G[{()}]) => None} val"},
    {"class H[X: #any*]\nclass G[X, Y = H[X^]]\n",
      "{(y: G[{()}]) => None} val"},
    {"class G[X, Y = trn->X]\n", "{(y: G[{()}]) => None} val"},
    {"class G[X, Y = box->X]\n",
      "object val let z: (G[{()}] val | None) = None end"},
    // A viewpoint that is written in the literal.
    {"class G[X]\n", "{(y: G[box->{()}]) => None} val"},
    {"", "{[Q: Con #read](y: Q->Foo ref) => None} val"},
    {"", "{[Q: Con #read](y: Q->(Foo ref | None)) => None} val"},
    {"", "object val fun g[Q: Con #read](y: Q->Foo ref) => None end"},
    // The lambda type is a member of a union or a tuple.
    {"class G[X, Y = box->X]\n", "{(y: G[({()}, U8)]) => None} val"},
    {"class G[X, Y = box->X]\n", "{(y: G[({()} | None)]) => None} val"},
    {"class G[X]\n", "{(y: G[box->({()}, U8)]) => None} val"},
    {"class G[X]\n", "{(y: G[box->({()} | None)]) => None} val"},
    {"", "{(y: box->({()} | None)) => None} val"},
    // An alias with a lambda type as its argument.
    {"class G[X]\ntype Al[X] is G[X]\n", "{(y: Al[{()}]) => None} val"}
  };

  const char* calls[] =
  {
    "(u: U1): U8 => u.f()",
    "(u: U1): U8 => u.f(None)",
    "(u: U1): U8 => let g = u~f(None); g()",
    "(u: T1): U8 => u.f()",
    "(u: T1): U8 => u.f(None)"
  };

  for(const auto& d : defaults)
  {
    for(const char* call : calls)
    {
      for(const char* kind : {"trait", "interface"})
      {
        TearDown();
        SetUp();
        std::string src = std::string("class Foo\n") + d.type + kind + " T1\n"
          "  fun f(x: Any val = " + d.literal + "): U8 => 0\n"
          "class U1 is T1\n"
          "  new create() => None\n"
          "primitive P\n"
          "  fun apply" + call + "\n"
          "actor Main\n"
          "  new create(env: Env) => P(U1)\n";
        SCOPED_TRACE(src);
        DO(test_compile(src.c_str(), "ir"));
      }
    }
  }
}

// The viewpoint has a type parameter of the method on its left.
TEST_F(DefaultLiteralTest, CallsOfGenericMethodWithLiteralDefault)
{
  const char* literals[] =
  {
    "{(y: A->Foo ref) => None} val",
    "{(y: A->(Foo ref | None)) => None} val"
  };

  const char* calls[] =
  {
    "(u: U1): U8 => u.f[Foo]()",
    "(u: U1): U8 => u.f[Foo](None)",
    "(u: T1): U8 => u.f[Foo]()",
    "(u: T1): U8 => u.f[Foo](None)"
  };

  for(const char* literal : literals)
  {
    for(const char* call : calls)
    {
      for(const char* kind : {"trait", "interface"})
      {
        TearDown();
        SetUp();
        std::string src = std::string("class Foo\n") + kind + " T1\n"
          "  fun f[A: Con #read](x: Any val = " + literal + "): U8 => 0\n"
          "class U1 is T1\n"
          "  new create() => None\n"
          "primitive P\n"
          "  fun apply" + call + "\n"
          "actor Main\n"
          "  new create(env: Env) => P(U1)\n";
        SCOPED_TRACE(src);
        DO(test_compile(src.c_str(), "ir"));
      }
    }
  }
}

// The call is checked before the type that declares the method.
TEST_F(DefaultLiteralTest, CallBeforeDeclarationWithLiteralDefault)
{
  for(const char* type : {"primitive Z\n", "class Z\n  new create() => None\n"})
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class Foo\n"
      "actor Main\n"
      "  new create(env: Env) => Z.f(None)\n") + type +
      "  fun f(x: Any val = {[Q: Con #read](y: Q->Foo ref) => None} val) =>\n"
      "    None\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "ir"));
  }
}

// `T3` gets a body for `f` from two traits, so it has none. The default is
// checked in those traits, not in `T3`. Names in the literals are also the
// names of a parameter of `f`, a local of its body, or another method of the
// trait.
TEST_F(DefaultLiteralTest, LiteralDefaultOfMethodWithTwoBodies)
{
  const char* params[] =
  {
    "x: Any val = {(x: U32): U32 => x} val",
    "x: Any val = {(): U32 => let x: U32 = 3; x} val",
    "x: Any val = object val fun g(x: U32): U32 => x end",
    "x: Any val = {(q: U32): U32 => q} val",
    "x: Any val = {(g: U32): U32 => g} val",
    "x: Any val = {(): U32 => let g: U32 = 3; g} val",
    "x: Any val = object val fun g(): U32 => 3 fun h(): U32 => g() end",
    "x: Any val = {(): G[U8] iso^ => let g = recover iso G[U8] end; consume g}"
      " val",
    "x: Any val = {(): U32 => iftype A <: U8 then 1 else 2 end} val",
    "x: Any val = {(): U32 => iftype Q <: U8 then 1 else 2 end} val",
    "x: Any val = {(y: Al[{()}]) => None} val",
    "x: Any val = {(): Al[{()}] => {() => None}} val",
    "x: Any val = {[Z](y: AlG[Z]): G[Z] => y} val",
    "x: Any val = {(y: box->A, z: G[A]) => None} val",
    "x: Any val = {(y: box->{()}) => None} val"
  };

  const char* calls[] =
  {
    "(t: T3[U8]): U32 => t.f[U8]()", "(t: T3[U8]): U32 => t.f[U8](None)",
    "(t: T4): U32 => t.f[U8]()", "(t: T4): U32 => t.f[U8](None)"
  };

  for(const char* p : params)
  for(const char* call : calls)
  {
    std::string src = std::string(
      "class G[X]\n"
      "  new create() => None\n"
      "type Al[X] is X\n"
      "type AlG[X] is G[X]\n"
      "trait T1[A: Any #read]\n"
      "  fun g(): U32 => 1\n"
      "  fun f[Q: Any val](") + p + "): U32 => let q: U32 = 1; q\n"
      "trait T2[A: Any #read]\n"
      "  fun g(): U32\n"
      "  fun f[Q: Any val](" + p + "): U32 => let q: U32 = 2; q\n"
      "trait T3[A: Any #read] is (T1[A] & T2[A])\n"
      "trait T4 is T3[U8]\n"
      "primitive P\n"
      "  fun g" + call;

    DO(check_traits_and_interfaces(src.c_str()));
  }
}

// `T0`'s specialization replaces its unguarded method in `T2`, so `T2` takes
// the default argument of the specialization.
TEST_F(DefaultLiteralTest, MethodWithTwoBodiesTakesOnlyTheSignature)
{
  const char* src =
    "trait T0[A]\n"
    "  fun f(x: U32 = 1): U32 => x\n"
    "  fun f(x: U32 = 2): U32 iftype A <: U8 => x\n"
    "trait T1\n"
    "  fun f(x: U32 = 2): U32 => x\n"
    "trait T2 is (T0[U8] & T1)\n"
    "trait T3 is T2";

  DO(test_compile(src, "verify"));

  for(const char* type : {"T2", "T3"})
  {
    SCOPED_TRACE(type);
    ast_t* f = lookup_member(type, "f");
    ASSERT_NE((void*)NULL, f);
    ASSERT_EQ(TK_FUN, ast_id(f));
    ASSERT_EQ(TK_NONE, ast_id(ast_childidx(f, 7)));

    ast_t* def_arg = ast_childidx(ast_child(ast_childidx(f, 3)), 2);
    ASSERT_EQ(TK_INT, ast_id(ast_child(def_arg)));
    ASSERT_EQ((uint64_t)2, ast_int(ast_child(def_arg))->low);
  }
}

// The subtype checks of the provides lists simplify the specializations that
// `T` inherits, which makes each `g` again and frees the first one. The
// lambda's parameters have the names of those methods. There are six methods
// and four classes so that later allocations can reuse the memory of a freed
// method.
TEST_F(DefaultLiteralTest, LiteralDefaultNamesMethodsThatAreMadeAgain)
{
  std::string methods;
  std::string params;
  std::string sum;

  for(int i = 0; i < 6; i++)
  {
    std::string g = "g" + std::to_string(i);
    methods += "  fun " + g + "(): U8 => 1\n"
      "  fun " + g + "(): U8 iftype X <: N => 1\n";
    params += ((i > 0) ? ", " : "") + g + ": U8";
    sum += ((i > 0) ? "; " : "") + g;
  }

  std::string h = "  fun h(y: Any val = {(" + params + "): U8 => " + sum +
    "} val): U8";

  std::string src =
    "trait val N\n"
    "primitive P is N\n"
    "trait T0[X: Any val]\n" + methods +
    "trait T[X: Any val] is T0[P]\n" +
    h + " => 1\n" +
    h + " iftype X <: N => 2\n"
    "class U0 is T[P]\n"
    "class U1 is T[P]\n"
    "class U2 is T[P]\n"
    "class U3 is T[P]";

  DO(check_traits_and_interfaces(src.c_str()));
}

// The default is checked in the package that it is written in, so it can name a
// private type there.
TEST_F(DefaultLiteralTest, DefaultOfMethodWithTwoBodiesNamesPrivateType)
{
  const char* lib =
    "primitive _P\n"
    "  fun n(): U32 => 1\n"
    "trait T1\n"
    "  fun f(x: U32 = _P.n()): U32 => 1\n"
    "trait T2\n"
    "  fun f(x: U32 = _P.n()): U32 => 2";

  const char* src =
    "use lib = \"lib\"\n"
    "trait T3 is (lib.T1 & lib.T2)";

  DO(check_traits_and_interfaces(src, NULL, {{"lib", lib}}));
}

TEST_F(DefaultLiteralTest, MethodWithTwoBodiesHasNoBodyInClass)
{
  const char* src =
    "trait T1\n"
    "  fun f(x: Any val = {(x: U32): U32 => x} val): U32 => 1\n"
    "trait T2\n"
    "  fun f(x: Any val = {(x: U32): U32 => x} val): U32 => 2\n"
    "trait T3 is (T1 & T2)\n"
    "class C is T3";

  DO(check_traits_and_interfaces(src,
    "multiple possible bodies for method f, local disambiguation required"));
}

// `T3` takes the signature from the first of the three. An abstract method and
// one with a body are checked in the same way.
TEST_F(DefaultLiteralTest, LiteralDefaultOfAbstractMethodAndTwoBodies)
{
  for(const char* provides :
    {"T0 & T1 & T2", "T1 & T0 & T2", "T1 & T2 & T0"})
  {
    std::string src = std::string(
      "trait T0\n"
      "  fun f(x: Any val = {(q: U32): U32 => q} val): U32\n"
      "trait T1\n"
      "  fun f(x: Any val = {(q: U32): U32 => q} val): U32 =>\n"
      "    let q: U32 = 1; q\n"
      "trait T2\n"
      "  fun f(x: Any val = {(q: U32): U32 => q} val): U32 =>\n"
      "    let q: U32 = 2; q\n"
      "trait T3 is (") + provides + ")\n"
      "trait T4 is T3\n"
      "primitive P\n"
      "  fun g(t: T3): U32 => t.f(); t.f(None)\n"
      "  fun h(t: T4): U32 => t.f(); t.f(None)";
    DO(check_traits_and_interfaces(src.c_str()));
  }
}

TEST_F(DefaultLiteralTest, DefaultOfAbstractMethodAndTwoBodiesNamesPrivateType)
{
  const char* lib =
    "primitive _P\n"
    "  fun n(): U32 => 1\n"
    "trait T0\n"
    "  fun f(x: U32 = _P.n()): U32\n"
    "trait T1\n"
    "  fun f(x: U32 = _P.n()): U32 => 1\n"
    "trait T2\n"
    "  fun f(x: U32 = _P.n()): U32 => 2";

  for(const char* provides :
    {
      "lib.T0 & lib.T1 & lib.T2", "lib.T1 & lib.T0 & lib.T2",
      "lib.T1 & lib.T2 & lib.T0"
    })
  {
    std::string src = std::string(
      "use lib = \"lib\"\n"
      "trait T3 is (") + provides + ")\n"
      "trait T4 is T3\n"
      "primitive P\n"
      "  fun g(t: T3): U32 => t.f(); t.f(1)\n"
      "  fun h(t: T4): U32 => t.f(); t.f(1)";
    DO(check_traits_and_interfaces(src.c_str(), NULL, {{"lib", lib}}));
  }
}

TEST_F(DefaultLiteralTest, ErrorOfMethodWithTwoBodiesReportedOnce)
{
  const char* src =
    "trait T1\n"
    "  fun f(x: U32 = \"s\"): U32 => 1\n"
    "trait T2\n"
    "  fun f(x: U32 = \"s\"): U32 => 2\n"
    "trait T3 is (T1 & T2)\n"
    "trait T4 is T3\n"
    "class C is T3\n"
    "  fun f(x: U32 = 1): U32 => 3";
  const char* e = "default argument is not a subtype of the parameter type";
  const char* errs[] = {e, e, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_at(0, 2, 18));
  DO(check_error_at(1, 4, 18));
}

TEST_F(DefaultLiteralTest, ErrorOfSpecializedMethodWithTwoBodiesReportedOnce)
{
  const char* src =
    "trait val N\n"
    "  fun n(): U8\n"
    "trait A[X: Any val]\n"
    "  fun f(x: U32 = \"s\"): U8 => 0\n"
    "  fun f(x: U32 = \"s\"): U8 iftype X <: N => 1\n"
    "trait B[Y: Any val]\n"
    "  fun f(x: U32 = \"s\"): U8 => 0\n"
    "  fun f(x: U32 = \"s\"): U8 iftype Y <: N => 1\n"
    "trait C[Z: Any val] is (A[Z] & B[Z])\n"
    "trait D[Z: Any val] is C[Z]\n";
  const char* e = "default argument is not a subtype of the parameter type";
  const char* errs[] = {e, e, e, e, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_at(0, 4, 18));
  DO(check_error_at(1, 5, 18));
  DO(check_error_at(2, 7, 18));
  DO(check_error_at(3, 8, 18));
}

TEST_F(DefaultLiteralTest, CallsOfSpecializedMethodWithTwoBodies)
{
  const char* lib =
    "primitive _P\n"
    "  fun n(): U32 => 1\n"
    "trait val N\n"
    "  fun n(): U8\n"
    "trait A[X: Any val]\n"
    "  fun f(x: U32 = _P.n()): U8 => 0\n"
    "  fun f(x: U32 = _P.n()): U8 iftype X <: N => 1\n"
    "trait B[Y: Any val]\n"
    "  fun f(x: U32 = _P.n()): U8 => 0\n"
    "  fun f(x: U32 = _P.n()): U8 iftype Y <: N => 1\n";
  const char* src =
    "use lib = \"lib\"\n"
    "primitive Q is lib.N\n"
    "  fun n(): U8 => 1\n"
    "trait C[Z: Any val] is (lib.A[Z] & lib.B[Z])\n"
    "trait D[Z: Any val] is C[Z]\n"
    "primitive P\n"
    "  fun g(t: C[U8]): U8 => t.f(); t.f(1)\n"
    "  fun h(t: D[U8]): U8 => t.f(); t.f(1)\n"
    "  fun i(t: C[Q]): U8 => t.f(); t.f(1)\n"
    "  fun j(t: D[Q]): U8 => t.f(); t.f(1)\n"
    "  fun k[Z: Any val](t: D[Z]): U8 => t.f(); t.f(1)";
  DO(check_traits_and_interfaces(src, NULL, {{"lib", lib}}));
}

TEST_F(DefaultLiteralTest, DefaultOfCoveredSpecializationWithoutBody)
{
  const char* lib =
    "class C\n"
    "primitive _P\n"
    "  fun n(): U32 => 1\n"
    "trait T[A, P, Q]\n"
    "  fun f(x: U32 = _P.n()): U8 => 0\n"
    "  fun f(x: U32 = _P.n()): U8 iftype A <: P => 1\n"
    "  fun f(x: U32 = _P.n()): U8 iftype A <: Q\n";
  const char* src =
    "use lib = \"lib\"\n"
    "class K[Z: lib.C #read, Y: Z, A: Any #any] is lib.T[A, Y, Z]";
  DO(check_traits_and_interfaces(src, NULL, {{"lib", lib}}));
}

// C needs no body for the specialization, because its guard never holds there.
// In M, the guard can hold.
TEST_F(DefaultLiteralTest, PrivateNameInDefaultForGuardThatNeverHolds)
{
  const char* lib =
    "primitive _P\n"
    "  fun n(): U32 => 1\n"
    "trait T1[P: Any val, Q: Any val]\n"
    "  fun f[X: P](x: U32 = _P.n()): U8 => 0\n"
    "  fun f[X: P](x: U32 = _P.n()): U8 iftype P <: U8 and X <: Q => 1\n"
    "trait T2[P: Any val, Q: Any val] is T1[P, Q]\n"
    "  fun f[X: P](x: U32 = _P.n()): U8 iftype P <: U8 and X <: Q => 2\n";
  const char* programs[] = {
    "use lib = \"lib\"\n"
    "class C[P: Any val] is (lib.T1[P, String] & lib.T2[P, String])",

    "use lib = \"lib\"\n"
    "trait M[P: Any val, Q: Any val] is (lib.T1[P, Q] & lib.T2[P, Q])\n"
    "class C[P: Any val] is M[P, String]"
  };

  for(const char* src : programs)
  {
    SCOPED_TRACE(src);
    DO(check_traits_and_interfaces(src, NULL, {{"lib", lib}}));
  }
}

TEST_F(DefaultLiteralTest, CodegenOfSpecializedMethodWithTwoBodies)
{
  const char* src =
    "trait val Value\n"
    "  fun value(): U32\n"
    "trait val N\n"
    "  fun n(): U8\n"
    "trait A[X: Any val]\n"
    "  fun f(x: Value = object val is Value fun value(): U32 => 2 end):"
    " U32 => x.value()\n"
    "  fun f(x: Value = object val is Value fun value(): U32 => 2 end):"
    " U32 iftype X <: N => x.value()\n"
    "trait B[X: Any val]\n"
    "  fun f(x: Value = object val is Value fun value(): U32 => 2 end):"
    " U32 => x.value()\n"
    "  fun f(x: Value = object val is Value fun value(): U32 => 2 end):"
    " U32 iftype X <: N => x.value()\n"
    "trait C[Z: Any val] is (A[Z] & B[Z])\n"
    "class K[Z: Any val] is C[Z]\n"
    "  new create() => None\n"
    "  fun f(x: Value = object val is Value fun value(): U32 => 7 end):"
    " U32 => x.value()\n"
    "  fun f(x: Value = object val is Value fun value(): U32 => 7 end):"
    " U32 iftype Z <: N => x.value()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[U8] = K[U8]\n"
    "    c.f()\n";
  DO(test_compile(src, "ir"));
}

// `D` gives `PP` its type parameters in the other order. `PP` gets two bodies
// for each `f`, so none of its `f`s has a body. A call through `D` uses the
// default that is checked in `P2`.
TEST_F(DefaultLiteralTest, CallsThroughTraitOfSpecializedMethodWithTwoBodies)
{
  const char* defaults[] =
  {
    "{(y: Al[{()}]) => None} val",
    "{(): U32 => iftype P <: C val then 1 else 2 end} val"
  };

  for(const char* def : defaults)
  {
    std::string f = std::string("  fun f(x: Any val = ") + def + "): U8";
    std::string methods = f + " => 0\n" +
      f + " iftype Q <: P => 1\n" +
      f + " iftype P <: Q => 2\n";

    std::string src =
      "class C\n"
      "type Al[X] is X\n"
      "trait P2[P, Q]\n" + methods +
      "trait P3[P, Q]\n" + methods +
      "trait PP[P, Q] is (P2[P, Q] & P3[P, Q])\n"
      "trait D[Z: C #read, Y: Z] is PP[Y, Z]\n"
      "primitive U\n"
      "  fun g[Z: C #read, Y: Z](d: D[Z, Y]): U8 => d.f()\n"
      "  fun h[Z: C #read, Y: Z](d: D[Z, Y]): U8 => d.f(None)";

    SCOPED_TRACE(src);
    DO(check_traits_and_interfaces(src.c_str()));
  }
}

// `D` gets a body for `f` from two traits. After the traits pass, the compiler
// simplifies the specializations that `D` inherits, which makes its `f` again.
// The new copy can still point to a type parameter of the freed one, so `D`
// must not check the default again.
TEST_F(DefaultLiteralTest, DefaultOfMethodWithTwoBodiesNamesTypeParameter)
{
  const char* src =
    "trait val E\n"
    "  new val create()\n"
    "primitive P is E\n"
    "trait T0[A: E val]\n"
    "  fun f(x: E = A.create()): U32 => 1\n"
    "  fun f(x: E = A.create()): U32 iftype A <: P => 2\n"
    "trait T1[A: E val]\n"
    "  fun f(x: E = A.create()): U32 => 3\n"
    "trait D is (T0[P] & T1[P])";

  DO(check_traits_and_interfaces(src));

  // A check would give the default a type.
  ast_t* f = lookup_member("D", "f");
  ASSERT_NE(nullptr, f);
  ASSERT_EQ(TK_FUN, ast_id(f));
  ast_t* def = ast_childidx(ast_child(ast_childidx(f, 3)), 2);
  ASSERT_EQ(TK_SEQ, ast_id(def));
  ASSERT_EQ(nullptr, ast_type(def));
}

TEST_F(DefaultLiteralTest, LiteralDefaultWithEnclosingStarEphemeralityAccepted)
{
  for(const char* cap : {"#send*", "#any*"})
  {
    for(const char* provides : {"T1[A] & T2[A]", "T2[A] & T1[A]"})
    {
      std::string src = std::string(
        "trait T1[A: Any ") + cap + "]\n"
        "  fun f(g: Any val = {(): A! ? => error} val): None\n"
        "trait T2[A: Any " + cap + "]\n"
        "  fun f(g: Any val = {(): A ? => error} val): None\n"
        "trait Sub[A: Any " + cap + "] is (" + provides + ")\n";
      SCOPED_TRACE(src);
      DO(check_traits_and_interfaces(src.c_str()));
    }
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultWithEqualStarEphemeralityAccepted)
{
  for(const char* cap : {"#send*", "#any*"})
  {
    for(const char* provides : {"T1[A] & T2[A]", "T2[A] & T1[A]"})
    {
      std::string src = std::string(
        "trait T1[A: Any ") + cap + "]\n"
        "  fun f(g: Any val = {(): A! ? => error} val): None => None\n"
        "trait T2[A: Any " + cap + "]\n"
        "  fun f(g: Any val = {(): A! ? => error} val): None\n"
        "trait Sub[A: Any " + cap + "] is (" + provides + ")\n";
      SCOPED_TRACE(src);
      DO(check_traits_and_interfaces(src.c_str()));
    }
  }
}

TEST_F(DefaultLiteralTest, LiteralDefaultWithUnresolvedTypeParamNameAccepted)
{
  const char* pairs[][2] = {
    {"x: P", "x: Q"},
    {"x: G[P]", "x: G[Q]"},
  };

  for(size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
  {
    for(const char* provides : {"T1 & T2", "T2 & T1"})
    {
      std::string src = std::string(
        "class G[X]\n"
        "trait T1\n"
        "  fun f(cb: Any val = object val fun g[P, Q](") + pairs[i][0] +
        ") => None end) => None\n"
        "trait T2\n"
        "  fun f(cb: Any val = object val fun g[P, Q](" + pairs[i][1] +
        ") => None end)\n"
        "trait Sub is (" + provides + ")\n";
      SCOPED_TRACE(src);
      DO(check_traits_and_interfaces(src.c_str()));
    }
  }

  // Resolved package-qualified nominals match across traits in inherited
  // signatures.
  const std::vector<std::pair<const char*, const char*>> lib_mod = {
    {"lib", "class Foo\ntype Pair[X] is (X, Foo iso)\n"},
  };

  for(const char* provides : {"T1 & T2", "T2 & T1"})
  {
    std::string match_src = std::string(
      "use l = \"lib\"\n"
      "use \"lib\"\n"
      "trait T1\n"
      "  fun f(x: l.Foo val) => None\n"
      "trait T2\n"
      "  fun f(x: Foo val)\n"
      "trait Sub is (") + provides + ")\n";
    SCOPED_TRACE(match_src);
    DO(check_traits_and_interfaces(match_src.c_str(), NULL, lib_mod));

    std::string alias_qual = std::string(
      "use l = \"lib\"\n"
      "use \"lib\"\n"
      "trait T1\n"
      "  fun f(cb: Any val = object val fun g(x: l.Pair[{()}]) => None end)"
      " => None\n"
      "trait T2\n"
      "  fun f(cb: Any val = object val fun g(x: Pair[{()}]) => None end)\n"
      "trait Sub is (") + provides + ")\n";
    SCOPED_TRACE(alias_qual);
    DO(check_traits_and_interfaces(alias_qual.c_str(),
      NULL, lib_mod));

    TearDown();
    SetUp();
    std::string alias_eph = std::string(
      "class Foo\n"
      "type Pair[X] is (X, Foo iso)\n"
      "trait T1\n"
      "  fun f(cb: Any val = object val fun g(x: Pair[{()}] val^) => None"
      " end)\n"
      "trait T2\n"
      "  fun f(cb: Any val = object val fun g(x: Pair[{()}] val) => None"
      " end)\n"
      "trait Sub is (") + provides + ")\n";
    SCOPED_TRACE(alias_eph);
    DO(test_compile(alias_eph.c_str(), "traits"));
  }
}

TEST_F(DefaultLiteralTest, UnprovidedAndUncalledDefaultLiteralsCompile)
{
  struct Case
  {
    const char* name;
    const char* src;
  } const cases[] = {
    {"calls_method_on_own_trait_literal",
      "trait T\n"
      "  fun name(): String => \"T\"\n"
      "  fun p(x: String = \"d\"): String => x\n"
      "  fun r(y: String = (object val is T end).p()): String => y\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"growing_trait_literal_default_no_provider",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun f(x: T[Array[A] val] val = object val is T[Array[A] val] end):\n"
      "    String\n"
      "  => x.n()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"lambda_on_trait_type_param_no_inheritor",
      "interface val Showable\n"
      "  fun show(): String\n"
      "trait T[A: Showable val]\n"
      "  fun run(a: A,\n"
      "    f: {(A): String} val = {(x: A): String => x.show()}): String\n"
      "  => f(a)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"lambda_over_trait_type_parameter_never_called",
      "interface val Showable\n"
      "  fun show(): String\n"
      "primitive N is Showable\n"
      "  fun show(): String => \"n\"\n"
      "trait T[A: Showable val]\n"
      "  fun run(a: A,\n"
      "    f: {(A): String} val = {(x: A): String => x.show()}): String\n"
      "  => f(a)\n"
      "class C is T[N]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"literal_grows_type_argument_without_inheritor",
      "trait U[B: Any val]\n"
      "  fun h(x: Any val = object val is T[B] end): String => \"h\"\n"
      "trait T[A: Any val]\n"
      "  fun m(u: U[Array[A] val] val): String => u.h()\n"
      "  fun n(): String => \"T\"\n"
      "primitive UP[B: Any val] is U[B]\n"
      "class val CC\n"
      "  new val create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"literal_of_own_interface_no_provider",
      "interface T\n"
      "  fun name(): String => \"T\"\n"
      "  fun p(x: T val = object val is T end): String => x.name()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"own_trait_literal_call_in_unprovided_trait",
      "trait T\n"
      "  fun name(): String => \"T\"\n"
      "  fun p(x: String = (object val is T end).name()): String => \"c\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"own_trait_literal_unused_in_unprovided_trait",
      "trait T\n"
      "  fun name(): String => \"T\"\n"
      "  fun p(x: T val = object val is T end): String => \"const\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"self_providing_literal_without_inheritor",
      "trait T\n"
      "  fun name(): String => \"T\"\n"
      "  fun p(x: T val = object val is T end): String => x.name()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"subtrait_literal_default_no_provider",
      "trait T\n"
      "  fun name(): String => \"T\"\n"
      "  fun p(x: T val = object val is U end): String => x.name()\n"
      "trait U is T\n"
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

TEST_F(DefaultLiteralTest, DefaultLambdaCallsPackageHelperTraitAsType)
{
  add_module("lib",
    "primitive Helper\n"
    "  fun tag tagit(s: String): String => s\n"
    "trait T\n"
    "  fun show(s: String,\n"
    "    f: {(String): String} val =\n"
    "      {(x: String): String => Helper.tagit(x)}):\n"
    "    String\n"
    "  => f(s)\n");

  const char* src =
    "use l = \"lib\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (l.T | None) = None\n";

  DO(test_compile(src, "reach"));
}

TEST_F(DefaultLiteralTest, DefaultLambdaUsingLibTypeUncalled)
{
  add_module("lib",
    "primitive Helper\n"
    "  fun tag tagit(s: String): String => s\n"
    "trait T\n"
    "  fun show(s: String,\n"
    "    f: {(String): String} val =\n"
    "      {(x: String): String => Helper.tagit(x)}):\n"
    "    String\n"
    "  => f(s)\n");

  const char* src =
    "use l = \"lib\"\n"
    "class C is l.T\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src, "reach"));
}

TEST_F(DefaultLiteralTest, DefaultLambdaUsingLibTraitTypeParamUncalled)
{
  add_module("lib",
    "interface val Showable\n"
    "  fun show(): String\n"
    "primitive N is Showable\n"
    "  fun show(): String => \"n\"\n"
    "trait T[A: Showable val]\n"
    "  fun run(a: A,\n"
    "    f: {(A): String} val = {(x: A): String => x.show()}): String\n"
    "  => f(a)\n");

  const char* src =
    "use l = \"lib\"\n"
    "class C is l.T[l.N]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src, "reach"));
}
