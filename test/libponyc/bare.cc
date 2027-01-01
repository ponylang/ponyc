#include <gtest/gtest.h>
#include <platform.h>

#include <ast/stringtab.h>
#include <codegen/codegen.h>
#include <type/lookup.h>
#include <type/subtype.h>

#include "util.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>


#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERROR(src, err) \
  { const char* errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

// Checks one rejected program. The errors of an earlier program in the same
// test would add to its own, so this starts from a new fixture.
#define TEST_ERROR_FRAME(src, err, frame) \
  { TearDown(); \
    SetUp(); \
    DO(test_expected_error_with_frame(src, "ir", err, frame)); }

// Checks one rejected program with exactly these notes on its only error, from
// a new fixture.
#define TEST_ERROR_NOTES(src, err, ...) \
  { TearDown(); \
    SetUp(); \
    const char* errs[] = {err, NULL}; \
    const char* notes[] = {__VA_ARGS__}; \
    const char** frames[] = {notes, NULL}; \
    DO(test_expected_error_frames(src, "ir", errs, frames)); }

#define BARE_IN_UNION \
  "@{(U32): U32} val is a bare type, so it can't be a member of a union type"
#define BARE_IN_ISECT \
  "@{(U32): U32} val is a bare type, so it can't be a member of an " \
  "intersection type"


class BareTest : public PassTest
{};


TEST_F(BareTest, BareMethod_Simple)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  fun @foo() =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareMethod_ConstructorCantBeBare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  new @foo() =>\n"
    "    None";

  TEST_ERROR(src, "actor constructor cannot specify bareness");
}


TEST_F(BareTest, BareMethod_BehaviourCantBeBare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  be @foo() =>\n"
    "    None";

  TEST_ERROR(src, "actor behaviour cannot specify bareness");
}


TEST_F(BareTest, BareMethod_ThisReference)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  fun @foo() =>\n"
    "    this";

  TEST_ERROR(src, "can't reference 'this' in a bare method");
}


TEST_F(BareTest, BareMethod_Subtyping)
{
  const char* src =
    "interface I1\n"
    "  fun @foo()\n"

    "interface I2\n"
    "  fun bar()\n"

    "interface I3\n"
    "  fun foo()\n"

    "interface I4\n"
    "  fun @bar()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t = this\n"
    "    let o = object ref\n"
    "      fun foo() => None\n"
    "      fun @bar() => None\n"
    "    end\n"

    "    let i1: I1 = t\n"
    "    let i2: I2 = t\n"
    "    let i3: I3 = o\n"
    "    let i4: I4 = o\n"

    "  fun @foo() =>\n"
    "    None\n"

    "  fun bar() =>\n"
    "    None";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("t"), type_of("i3"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t"), type_of("i4"), NULL, &opt));
}


TEST_F(BareTest, BareMethod_AbstractCall)
{
  const char* src =
    "interface I\n"
    "  fun @foo()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    I.foo()";

  TEST_ERROR(src, "a bare method cannot be called on an abstract type "
    "reference");
}


TEST_F(BareTest, BareMethod_EqInMatchPatternIsNotExhaustive)
{
  const char* src =
    "primitive A\n"
    "  fun @eq(that: Any tag): Bool => true\n"
    "primitive B\n"

    "class Foo\n"
    "  fun apply(x: (A | B)) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | A => None\n"
    "    | B => None\n"
    "    end";

  TEST_ERROR(src, "match marked \\exhaustive\\ is not exhaustive");
}


TEST_F(BareTest, BareMethod_PartialApplicationYieldsBareLambda)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = this~foo()\n"

    "  fun @foo() => None";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareMethod_PartialApplicationArguments)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = this~foo(42)\n"

    "  fun @foo(x: U8) => None";

  TEST_ERROR(src, "the partial application of a bare method cannot take "
    "arguments");
}


TEST_F(BareTest, BareMethod_PartialApplicationTypeArguments)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = this~foo()\n"

    "  fun @foo[A](x: U8) => None";

  TEST_ERROR(src, "not enough type arguments");
}


TEST_F(BareTest, BareLambda_Simple)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{() => None}";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareLambda_IsVal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} val = @{() => None}";

  TEST_COMPILE(src);
}

TEST_F(BareTest, BareLambda_CantChangeCap)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{() => None} ref";

  TEST_ERROR(src, "a bare lambda can only have a 'val' capability");
}


TEST_F(BareTest, BareLambda_TypeCantChangeCap)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} ref = @{() => None}";

  TEST_ERROR(src, "a bare lambda can only have a 'val' capability");
}


TEST_F(BareTest, BareLambda_Captures)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{()(env) => None}";

  TEST_ERROR(src, "a bare lambda cannot specify captures");
}


TEST_F(BareTest, BareLambda_ThisReference)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{() => this}";

  TEST_ERROR(src, "can't reference 'this' in a bare method");
}


TEST_F(BareTest, BareLambda_ReceiverCap)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{ref() => None}";

  TEST_ERROR(src, "a bare lambda cannot specify a receiver capability");
}


TEST_F(BareTest, BareLambda_TypeParameters)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = @{[A]() => None}";

  TEST_ERROR(src, "a bare lambda cannot specify type parameters");
}


TEST_F(BareTest, BareLambda_TypeTypeParameters)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: @{[A]()}";

  TEST_ERROR(src, "a bare lambda cannot specify type parameters");
}


TEST_F(BareTest, BareMethod_CantBePartial)
{
  const char* src =
    "primitive P\n"
    "  fun @foo() ? => error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR(src, "a bare method cannot be partial");
}


TEST_F(BareTest, BareMethod_CantBePartialInInterface)
{
  const char* src =
    "interface I\n"
    "  fun @foo() ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR(src, "a bare method cannot be partial");
}


TEST_F(BareTest, BareMethod_CantBePartialInTrait)
{
  const char* src =
    "trait T\n"
    "  fun @foo() ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR(src, "a bare method cannot be partial");
}


TEST_F(BareTest, BareMethod_CantBePartialInObjectLiteral)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    object\n"
    "      fun @foo() ? => error\n"
    "    end";

  TEST_ERROR(src, "a bare method cannot be partial");
}


TEST_F(BareTest, BareMethod_HandlesErrorInBody)
{
  const char* src =
    "primitive H\n"
    "  fun apply(fail: Bool): I32 ? => if fail then error end; 1\n"

    "primitive P\n"
    "  fun @foo(fail: Bool): I32 =>\n"
    "    try H(fail)? else -1 end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.foo(true)";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareLambda_HandlesErrorInBody)
{
  const char* src =
    "primitive H\n"
    "  fun apply(fail: Bool): I32 ? => if fail then error end; 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = @{(fail: Bool): I32 => try H(fail)? else -1 end}\n"
    "    x(true)";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareLambda_CantBePartial)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = @{() ? => error}";

  TEST_ERROR(src, "a bare lambda cannot be partial");
}


TEST_F(BareTest, BareLambda_TypeCantBePartial)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"

    "  fun foo(x: @{() ?}) => None";

  TEST_ERROR(src, "a bare lambda type cannot be partial");
}


TEST_F(BareTest, BareLambda_TypeCantBePartialInFFIDeclaration)
{
  const char* src =
    "use @foo[None](x: @{() ?})\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR(src, "a bare lambda type cannot be partial");
}


TEST_F(BareTest, BareLambda_Subtyping)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let concrete_bare = @{() => None}\n"
    "    let concrete_nonbare = {() => None}\n"
    "    let interface_bare: @{()} = concrete_bare\n"
    "    let interface_nonbare: {()} val = concrete_nonbare";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("concrete_bare"),
    type_of("interface_nonbare"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("concrete_nonbare"),
    type_of("interface_bare"), NULL, &opt));
}


TEST_F(BareTest, BareType_Union)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (U8 | @{()}) = @{() => None}";

  TEST_ERROR(src,
    "@{()} val is a bare type, so it can't be a member of a union type");
}


TEST_F(BareTest, BareType_Match)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (U8, @{()}) = (42, @{() => None})\n"
    "    match a\n"
    "    | (let _: U8, _) => None\n"
    "    end";

  TEST_COMPILE(src);
}


// A value that is bare itself has no descriptor to test. As an element of a
// tuple, it can be captured with its own type, but not compared with a value.
TEST_F(BareTest, MatchOnBareValue)
{
  auto program = [](const char* expr)
  {
    return std::string(
      "type Fn is @{(): U8}\n"
      "type Pair is ((Fn, U8) | (@{(U8): U8}, U8))\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let f: Fn = @{(): U8 => 1}\n"
      "    let p: Pair = (f, 1)\n"
      "    ") + expr + "\n";
  };

  struct { const char* expr; const char* errs[3]; } cases[] =
  {
    {"match f | let n: U8 => None end",
      {"this pattern can never match",
        "a match operand cannot have a bare type", NULL}},
    {"match p | let g: Fn => None end",
      {"a match pattern cannot have a bare type", NULL}},
    {"match p | (let g: Fn) => None end",
      {"a match pattern cannot have a bare type", NULL}},
    {"try p as Fn end",
      {"a match pattern cannot have a bare type", NULL}},
    {"match p | (f, let n: U8) => None end",
      {"a match pattern cannot compare an element with a value of a bare type",
        NULL}},
    {"match p | (let g: Any val, let n: U8) => None end",
      {"this pattern can never match", NULL}},
    {"match p | (let g: @{(): U16}, let n: U8) => None end",
      {"this pattern can never match", NULL}}
  };

  for(size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++)
  {
    SCOPED_TRACE(cases[i].expr);
    TearDown();
    SetUp();
    DO(test_expected_errors(program(cases[i].expr).c_str(), "ir",
      cases[i].errs));
  }
}


// Each union has a C as a ref and a C as a tag, and the bare type in the tuple
// decides which one a value has. If the check can't rule out that one value has
// both bare types, the C can't be a ref.
TEST_F(BareTest, MatchCapabilityBesideBareType)
{
  auto program = [](const char* first, const char* second)
  {
    return std::string(
      "class C\n"
      "class G[A: Any #any]\n"
      "type Fn[A: Any #any] is @{(A): None}\n"
      "class Test[T: Any val]\n"
      "  fun f(x: ((") + first + ", C tag) | (" + second + ", C ref))) =>\n"
      "    match x\n"
      "    | (let g: " + second + ", let c: C ref) => None\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
  };

  struct { const char* first; const char* second; bool ok; } cases[] =
  {
    {"@{(): None}", "@{(U8): None}", true},
    {"@{(): None}", "@{(): U8}", true},
    {"@{(C ref): None}", "@{(C box): None}", true},
    {"Fn[C ref]", "Fn[C box]", true},
    {"@{(G[C iso]): None}", "@{(G[C val]): None}", true},
    {"@{(T): None}", "@{(): None}", true},

    {"@{(U8): None}", "@{(U8): None}", false},
    {"@{(T): None}", "@{(U8): None}", false},

    // No value has both types, but the check doesn't compare a ^ in a signature
    // with a type parameter.
    {"@{(T): C iso}", "@{(T): C iso^}", false}
  };

  for(size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++)
  {
    std::string src = program(cases[i].first, cases[i].second);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(cases[i].ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "this capture violates capabilities, because "
        "the match would need to differentiate by capability at runtime "
        "instead of matching on type alone");
    }
  }
}


// The type checker can tell each pair of bare types apart, but the descriptor
// of a stored tuple doesn't show which one the value has. The garbage collector
// could then trace a C ref as a C tag, and a match could take the wrong case.
TEST_F(BareTest, MatchBareTypesThatLookTheSame)
{
  auto program = [](const char* made, const char* value, const char* operand,
    const char* match)
  {
    return std::string(
      "class X\n"
      "class C\n"
      "interface val MakesIso\n"
      "  fun f(): X iso\n"
      "interface val MakesEph\n"
      "  fun f(): X iso^\n"
      // MakesIso is a subtype of MakesEph only if a ^ makes no difference.
      "interface val Choose[A: Any val]\n"
      "  fun number(): String iftype A <: MakesEph\n"
      "  fun number(): U8 iftype A <: Any val\n"
      "  fun number(): (U8 | String)\n"
      "interface val HasU8\n"
      "  fun number(): U8\n"
      "type Eph is @{(): X iso^}\n"
      "type TakesEph is @{(MakesEph): U8}\n"
      "type Wide is @{(Choose[MakesIso]): X iso^}\n"
      "type Narrow is @{(Choose[MakesIso]): X iso}\n"
      "type Stored is ((Wide, C) | (Narrow, C))\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let made: ") + made + " = " + value + "\n"
      "    f(made)\n"
      "  fun f(x: (" + operand + ")) =>\n"
      "    " + match + "\n";
  };

  struct
  {
    const char* made;
    const char* value;
    const char* operand;
    const char* match;
    const char* types[2];
  } cases[] =
  {
    {"(Eph, C)", "(@{(): X iso^ => X}, C)",
      "(@{(): X iso}, C tag) | (@{(): X iso^}, C ref)",
      "match x | (let g: @{(): X iso^}, let c: C ref) => None end",
      {"@{(): X iso^}", "@{(): X iso}"}},
    {"(Eph, C)", "(@{(): X iso^ => X}, C)",
      "(@{(): X iso}, C tag) | (@{(): X iso^}, C ref) | None",
      "try x as (@{(): X iso^}, C ref) end",
      {"@{(): X iso^}", "@{(): X iso}"}},
    {"(U8, (Eph, C))", "(1, (@{(): X iso^ => X}, C))",
      "(U8, (@{(): X iso}, C tag)) | (U8, (@{(): X iso^}, C ref))",
      "match x | (_, (let g: @{(): X iso^}, let c: C ref)) => None end",
      {"@{(): X iso^}", "@{(): X iso}"}},
    {"(TakesEph, C)", "(@{(m: MakesEph): U8 => 1}, C)",
      "(@{(MakesIso): U8}, C tag) | (@{(MakesEph): U8}, C ref)",
      "match x | (let g: @{(MakesEph): U8}, let c: C ref) => None end",
      {"@{(MakesEph): U8}", "@{(MakesIso): U8}"}},

    // The pattern takes both types.
    {"(Eph, C)", "(@{(): X iso^ => X}, C)",
      "(@{(): X iso}, C) | (@{(): X iso^}, C) | None",
      "match x | let t: ((@{(): X iso}, C) | (@{(): X iso^}, C)) => None end",
      {"@{(): X iso^}", "@{(): X iso}"}},
    {"(Eph, C)", "(@{(): X iso^ => X}, C)",
      "(@{(): X iso}, C) | (@{(): X iso^}, C) | None",
      "try x as ((@{(): X iso}, C) | (@{(): X iso^}, C)) end",
      {"@{(): X iso^}", "@{(): X iso}"}},

    // The value is a Narrow, but it's stored as a Wide.
    {"Stored", "(@{(h: HasU8): X iso => recover X end}, C)",
      "(@{(Choose[MakesIso]): X iso^}, C ref) | (@{(HasU8): X iso}, C ref)",
      "match x | (let g: @{(Choose[MakesIso]): X iso^}, let c: C ref) => None "
      "end",
      {"@{(Choose[MakesIso]): X iso^}", "@{(HasU8): X iso}"}},
    {"Stored", "(@{(h: HasU8): X iso => recover X end}, C)",
      "(@{(Choose[MakesIso]): X iso^}, C ref) | (@{(HasU8): X iso}, C ref)",
      "match x | (let g: @{(HasU8): X iso}, let c: C ref) => None end",
      {"@{(Choose[MakesIso]): X iso^}", "@{(HasU8): X iso}"}}
  };

  for(size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++)
  {
    std::string src = program(cases[i].made, cases[i].value, cases[i].operand,
      cases[i].match);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"this pattern has a bare lambda type that looks the "
      "same as another one when the program runs", NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));

    std::string has = std::string("a value can have this type: ") +
      cases[i].types[0] + " val";
    std::string looks_like = std::string("it looks the same as this type: ") +
      cases[i].types[1] + " val";
    EXPECT_TRUE(has_info(has.c_str()));
    EXPECT_TRUE(has_info(looks_like.c_str()));
  }
}


// The check whether one of the two bare types is a subtype of the other stops
// at a limit without an answer, so ponyc doesn't know which one a value has. C
// functions make the values, because a program that makes them itself is an
// error.
TEST_F(BareTest, MatchBareTypesThatCantBeCompared)
{
  const char* src =
    "use @get_two[Two]()\n"
    "use @get_three[Three]()\n"
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    f((@get_two(), 1))\n"
    "    let z: (Three, U16) = (@get_three(), 1)\n"
    "  fun f(x: ((Two, U8) | None)) =>\n"
    "    match x\n"
    "    | (let g: Two, let n: U8) => None\n"
    "    end\n";

  const char* errs[] = {"the compiler can't decide whether this pattern can "
    "match a value that reaches it", NULL};
  DO(test_expected_errors(src, "ir", errs));
  EXPECT_TRUE(has_info("the check that stopped compared this type: "
    "@{(GrowThree[U8]): None} val"));
  EXPECT_TRUE(has_info("with this type: Two"));
}


// `this` is complete in the first argument only because the match in the second
// one is exhaustive and sets `code` in each case.
TEST_F(BareTest, ExhaustiveMatchOnBareElementCompletesThis)
{
  const char* src =
    "type Get is @{(): U32}\n"
    "type Add is @{(U8): U32}\n"
    "class Gallery\n"
    "  fun ref on_fn(f: {(): U8} val) => None\n"
    "primitive Galleries\n"
    "  fun of(paint: Paint ref): Gallery => Gallery\n"
    "class Paint\n"
    "  var code: U8\n"
    "  new create(z: ((Get, U8) | (Add, U8)), flag: Bool, other: Paint)\n"
    "  =>\n"
    "    Galleries.of(if flag then this else other end).on_fn(match z\n"
    "      | (let g: Get, _) => code = 1; {() => 3}\n"
    "      | (let a: Add, _) => code = 2; {() => 4} end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


// The two bare types are the same type for some type arguments, so a value can
// be in both unions as a tuple.
TEST_F(BareTest, IntersectUnionsWithBareTypesThatTypeArgumentsCanMakeEqual)
{
  const char* ephemeral =
    "trait T1[A: Any #any]\n"
    "  fun f(): ((@{(): A}, U8) | None)\n"
    "trait T2[A: Any #any]\n"
    "  fun f(): ((@{(): A^}, U8) | None)\n"
    "class Gen[A: Any #any]\n"
    "  fun go(k: (T1[A] & T2[A])) =>\n"
    "    let r: None = k.f()";

  TEST_ERROR_FRAME(ephemeral, "can't use 'f' of (T1[A #any] ref & T2[A #any] "
    "ref): the 'f' methods return types that can't be combined into one type",
    "this returns ((@{(): A^}[A #any] val, U8 val) | None val)");

  const char* guard =
    "interface val Choose[A: Any val]\n"
    "  fun number(): String iftype A <: Env\n"
    "  fun number(): U8 iftype A <: Any val\n"
    "  fun number(): (U8 | String)\n"
    "interface val HasU8\n"
    "  fun number(): U8\n"
    "trait T1[A: Any val]\n"
    "  fun f(): ((@{(Choose[A]): U32}, U8) | None)\n"
    "trait T2\n"
    "  fun f(): ((@{(HasU8): U32}, U8) | None)\n"
    "class Gen[A: Any val]\n"
    "  fun go(k: (T1[A] & T2)) =>\n"
    "    let r: None = k.f()";

  TEST_ERROR_FRAME(guard, "can't use 'f' of (T1[A val] ref & T2 ref): the 'f' "
    "methods return types that can't be combined into one type",
    "this returns ((@{(HasU8): U32} val, U8 val) | None val)");
}

// The type argument can't be the bare lambda, so only None is in both unions.
TEST_F(BareTest, IntersectUnionsWithBareTypeAndTypeParameter)
{
  const char* src =
    "trait T1[A: #share]\n"
    "  fun f(): ((A, U8) | None)\n"
    "trait T2\n"
    "  fun f(): ((@{(U8): U8}, U8) | None)\n"
    "class Gen[A: #share]\n"
    "  fun go(k: (T1[A] & T2)) =>\n"
    "    let r: None = k.f()\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  // The type argument can be (@{(U8): U8}, U8). Then a nested tuple is in both.
  const char* nested =
    "trait T1[A: #share]\n"
    "  fun f(): ((A, U8) | None)\n"
    "trait T2\n"
    "  fun f(): (((@{(U8): U8}, U8), U8) | None)\n"
    "class Gen[A: #share]\n"
    "  fun go(k: (T1[A] & T2)) =>\n"
    "    let r: None = k.f()";

  TEST_ERROR_FRAME(nested, "can't use 'f' of (T1[A #share] ref & T2 ref): the "
    "'f' methods return types that can't be combined into one type",
    "this returns (((@{(U8): U8} val, U8 val), U8 val) | None val)");
}


TEST_F(BareTest, BareType_TypeArgument)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[@{()}]()\n"

    "  fun foo[A]() => None";

  TEST_ERROR(src, "a bare type cannot be used as a type argument");
}


TEST_F(BareTest, BareType_SubUnion)
{
  const char* src =
    "type BareFn is @{(U32): U32}\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bare = @{(x: U32): U32 => x}\n"
    "    let bare_alias: BareFn = bare\n"
    "    let none: None = None\n"
    "    let nonbare = {(x: U32): U32 => x}\n"
    "    let nonbare_union: ({(U32): U32} val | None) = None";

  TEST_COMPILE(src);

  // A program can't write a union with a bare member, but a method guard
  // with `or` can narrow a type parameter's bound to one.
  ast_t* bare = type_of("bare");
  ast_t* bare_alias = type_of("bare_alias");
  ast_t* union_val = typeexpr_of(TK_UNIONTYPE, {"bare", "none"});
  ast_t* alias_union_val = typeexpr_of(TK_UNIONTYPE, {"bare_alias", "none"});
  ast_t* nonbare = type_of("nonbare");
  ast_t* nonbare_union = type_of("nonbare_union");

  ASSERT_ID(TK_NOMINAL, bare);
  ASSERT_ID(TK_TYPEALIASREF, bare_alias);
  ASSERT_ID(TK_NOMINAL, nonbare);
  ASSERT_ID(TK_UNIONTYPE, nonbare_union);

  EXPECT_FALSE(is_subtype(bare, union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype_constraint(bare, union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype_ignore_cap(bare, union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype(bare_alias, alias_union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype_constraint(bare_alias, alias_union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype_ignore_cap(bare_alias, alias_union_val, NULL, &opt));

  EXPECT_TRUE(is_subtype(nonbare, nonbare_union, NULL, &opt));
  EXPECT_TRUE(is_subtype_constraint(nonbare, nonbare_union, NULL, &opt));
  EXPECT_TRUE(is_subtype_ignore_cap(nonbare, nonbare_union, NULL, &opt));

  errorframe_t frame = NULL;
  EXPECT_FALSE(is_subtype(bare, union_val, &frame, &opt));
  ASSERT_NE(frame, (errorframe_t)NULL);
  EXPECT_STREQ("a bare type cannot be in a union type", frame->msg);
  errorframe_discard(&frame);
}


TEST_F(BareTest, BareType_SubIsect)
{
  const char* src =
    "type BareFn is @{(U32): U32}\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bare = @{(x: U32): U32 => x}\n"
    "    let bare_alias: BareFn = bare\n"
    "    let nonbare = {(x: U32): U32 => x}\n"
    "    let nonbare_isect: ({(U32): U32} val & {(U32): U32} val) = nonbare";

  TEST_COMPILE(src);

  // A program can't write an intersection with a bare member, but an iftype
  // condition can narrow a type parameter's bound to one.
  ast_t* bare = type_of("bare");
  ast_t* bare_alias = type_of("bare_alias");
  ast_t* isect_param = typeexpr_of(TK_ISECTTYPE, {"bare", "bare"});
  ast_t* alias_isect_param =
    typeexpr_of(TK_ISECTTYPE, {"bare_alias", "bare_alias"});
  ast_t* nonbare = type_of("nonbare");
  ast_t* nonbare_isect = type_of("nonbare_isect");

  ASSERT_ID(TK_NOMINAL, bare);
  ASSERT_ID(TK_TYPEALIASREF, bare_alias);
  ASSERT_ID(TK_NOMINAL, nonbare);
  ASSERT_ID(TK_ISECTTYPE, nonbare_isect);

  EXPECT_FALSE(is_subtype(bare, isect_param, NULL, &opt));
  EXPECT_FALSE(is_subtype_constraint(bare, isect_param, NULL, &opt));
  EXPECT_FALSE(is_subtype_ignore_cap(bare, isect_param, NULL, &opt));
  EXPECT_FALSE(is_subtype(bare_alias, alias_isect_param, NULL, &opt));
  EXPECT_FALSE(
    is_subtype_constraint(bare_alias, alias_isect_param, NULL, &opt));
  EXPECT_FALSE(
    is_subtype_ignore_cap(bare_alias, alias_isect_param, NULL, &opt));

  EXPECT_TRUE(is_subtype(nonbare, nonbare_isect, NULL, &opt));
  EXPECT_TRUE(is_subtype_constraint(nonbare, nonbare_isect, NULL, &opt));
  EXPECT_TRUE(is_subtype_ignore_cap(nonbare, nonbare_isect, NULL, &opt));

  errorframe_t frame = NULL;
  EXPECT_FALSE(is_subtype(bare, isect_param, &frame, &opt));
  ASSERT_NE(frame, (errorframe_t)NULL);
  EXPECT_STREQ("a bare type cannot be in an intersection type", frame->msg);
  errorframe_discard(&frame);
}


TEST_F(BareTest, BareType_IftypeReturnUnion)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](a: A): (@{(U32): U32} | A) =>\n"
    "    iftype A <: U32 then\n"
    "      @{(x: U32): U32 => x}\n"
    "    else\n"
    "      a\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.g[U32](1)\n"
    "    P.g[String](\"hi\")";

  TEST_ERROR(src, BARE_IN_UNION);
}


TEST_F(BareTest, BareType_IftypeExplicitReturnUnion)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](a: A): (@{(U32): U32} | A) =>\n"
    "    iftype A <: U32 then\n"
    "      return @{(x: U32): U32 => x}\n"
    "    else\n"
    "      a\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.g[U32](1)\n"
    "    P.g[String](\"hi\")";

  TEST_ERROR(src, BARE_IN_UNION);
}


TEST_F(BareTest, BareType_IftypeReturnIsect)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): ((@{(U32): U32} & @{(U32): U32}), A) ? =>\n"
    "    iftype A <: U32 then\n"
    "      (@{(x: U32): U32 => x}, U32(1))\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end";

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(BareTest, BareType_IftypeExplicitReturnIsect)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): ((@{(U32): U32} & @{(U32): U32}), A) ? =>\n"
    "    iftype A <: U32 then\n"
    "      return (@{(x: U32): U32 => x}, U32(1))\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end";

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(BareTest, BareType_IftypeReturnIsectElseBranch)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): (@{(U32): U32} & @{(U32): U32}) ? =>\n"
    "    iftype A <: U32 then\n"
    "      error\n"
    "    else\n"
    "      @{(n: U32): U32 => n}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end";

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(BareTest, BareType_TupleInUnionWithBareUnion)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (((@{(U32): U32} | U32), U32) | String) =\n"
    "      (@{(x: U32): U32 => x}, U32(1))";

  TEST_ERROR(src, BARE_IN_UNION);
}


TEST_F(BareTest, BareType_TupleInUnionWithBareIsect)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (((@{(U32): U32} & @{(U32): U32}), U32) | String) =\n"
    "      (@{(x: U32): U32 => x}, U32(1))";

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(BareTest, BareType_NonBareIftypeReturnUnion)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): (({(U32): U32} val | None), A) ? =>\n"
    "    iftype A <: U32 then\n"
    "      ({(x: U32): U32 => x}, U32(1))\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end\n"
    "    try P.g[String]()? end";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareType_NonBareIftypeReturnIsect)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): (({(U32): U32} val & {(U32): U32} val), A) ? =>\n"
    "    iftype A <: U32 then\n"
    "      ({(x: U32): U32 => x}, U32(1))\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end\n"
    "    try P.g[String]()? end";

  TEST_COMPILE(src);
}

TEST_F(BareTest, BareLambda_UntypedParameterInferredFromContext)
{
  // The parameter's type comes from the bare lambda type it's assigned to.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: @{(U8): U8} = @{(x) => x}";

  TEST_COMPILE(src);
}


// A call to a bare function or a bare lambda takes any `Pointer[A]` for a
// `Pointer[None]` parameter when the capabilities fit.

struct PointerNoneArg
{
  const char* arg_type;
  const char* param_type;
  const char* arg;
};


// A program that passes `c.arg`, with a parameter `a` of type `c.arg_type` in
// scope, to a parameter of type `c.param_type`.
static std::string pointer_none_call(const PointerNoneArg& c,
  const char* callee, const char* call)
{
  return std::string(
    "type P8 is Pointer[U8] box\n"
    "type PN is Pointer[None] box\n"
    "type Word is USize\n"
    "struct S\n"

    "class C\n"
    "  let field: Pointer[U8] ref = Pointer[U8]\n"
    "  let name: String ref = String\n"
    "  fun @bare(n: U8, q: ") + c.param_type + ") => None\n"
    "  fun go(a: " + c.arg_type + ") =>\n" + callee + call + "\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C\n";
}


static std::vector<std::string> pointer_none_calls(const PointerNoneArg& c)
{
  std::string lambda = std::string("    let f = @{(n: U8, q: ") +
    c.param_type + ") => None}\n";
  std::string lambda_type = std::string("    let f: @{(U8, ") + c.param_type +
    ")} = @{(n: U8, q: " + c.param_type + ") => None}\n";
  std::string arg = c.arg;

  return {
    pointer_none_call(c, "", ("    bare(1, " + arg + ")").c_str()),
    pointer_none_call(c, "",
      ("    bare(where q = " + arg + ", n = 1)").c_str()),
    pointer_none_call(c, lambda.c_str(), ("    f(1, " + arg + ")").c_str()),
    pointer_none_call(c, lambda_type.c_str(),
      ("    f(1, " + arg + ")").c_str())
  };
}


TEST_F(BareTest, BareCall_PointerNoneTakesPointerWhoseCapabilityFits)
{
  const PointerNoneArg cases[] =
  {
    {"Pointer[U8] ref", "Pointer[None] ref", "a"},
    {"Pointer[U8] ref", "Pointer[None] box", "a"},
    {"Pointer[U8] ref", "Pointer[None] tag", "a"},
    {"Pointer[U8] val", "Pointer[None] val", "a"},
    {"Pointer[U8] val", "Pointer[None] box", "a"},
    {"Pointer[U8] box", "Pointer[None] tag", "a"},
    {"Pointer[U8] iso", "Pointer[None] iso", "consume a"},
    {"Pointer[U8] iso", "Pointer[None] val", "consume a"},
    {"Pointer[U8] iso", "Pointer[None] tag", "a"},
    {"Pointer[U8] trn", "Pointer[None] trn", "consume a"},
    {"Pointer[U8] trn", "Pointer[None] box", "a"},
    {"Pointer[S] ref", "Pointer[None] ref", "a"},
    {"Pointer[None] ref", "Pointer[None] ref", "a"},
    // Aliases on both sides.
    {"P8", "PN", "a"},
    // A viewpoint: `this->Pointer[U8] ref`.
    {"U8", "Pointer[None] box", "field"},
    {"Pointer[U8] val", "val->Pointer[None] ref", "a"},
    {"U8", "val->Pointer[None] ref", "Pointer[U8]"},
    // A constructor call is recovered to the parameter's capability.
    {"U8", "Pointer[None] ref", "Pointer[U8]"},
    {"U8", "Pointer[None] iso", "Pointer[U8]"},
    {"U8", "Pointer[None] trn", "Pointer[U8].create()"},
    {"U8", "Pointer[None] val", "Pointer[U8]"},
  };

  for(const PointerNoneArg& c : cases)
  {
    for(const std::string& src : pointer_none_calls(c))
    {
      SCOPED_TRACE(src);
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(BareTest, BareCall_PointerNoneChecksCapability)
{
  const struct
  {
    PointerNoneArg call;
    const char* reason;
  } cases[] =
  {
    {{"Pointer[U8] box", "Pointer[None] iso", "a"},
      "box is not a subcap of iso^"},
    {{"Pointer[U8] box", "Pointer[None] val", "a"},
      "box is not a subcap of val^"},
    {{"Pointer[U8] box", "Pointer[None] ref", "a"},
      "box is not a subcap of ref^"},
    {{"Pointer[U8] val", "Pointer[None] ref", "a"},
      "val is not a subcap of ref^"},
    {{"Pointer[U8] tag", "Pointer[None] box", "a"},
      "tag is not a subcap of box"},
    {{"Pointer[U8] ref", "Pointer[None] val", "a"},
      "ref is not a subcap of val^"},
    // Not consumed.
    {{"Pointer[U8] iso", "Pointer[None] iso", "a"},
      "iso is not a subcap of iso^"},
    {{"Pointer[U8] trn", "Pointer[None] trn", "a"},
      "trn is not a subcap of trn^"},
    {{"P8", "Pointer[None] ref", "a"},
      "box is not a subcap of ref^"},
    {{"U8", "Pointer[None] ref", "field"},
      "this->Pointer[U8 val] ref is checked as this->Pointer[None val] ref"},
    {{"Pointer[U8] box", "val->Pointer[None] ref", "a"},
      "Pointer[U8 val] box is checked as Pointer[None val] box"},
  };

  for(const auto& c : cases)
  {
    for(const std::string& src : pointer_none_calls(c.call))
    {
      SCOPED_TRACE(src);
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter", c.reason);
    }
  }
}


TEST_F(BareTest, BareCall_PointerNoneToPointerNoneIsCheckedAsItself)
{
  const char* src =
    "class C\n"
    "  fun @bare(q: Pointer[None] ref) => None\n"
    "  fun go(a: Pointer[None] box) =>\n"
    "    bare(a)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C\n";

  TEST_ERROR_FRAME(src, "argument not assignable to parameter",
    "box is not a subcap of ref^");

  for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
    e = e->frame)
  {
    EXPECT_TRUE(strstr(e->msg, "is checked as") == NULL) << e->msg;
  }
}


TEST_F(BareTest, BareCall_PointerNoneTakesOnlyPointers)
{
  const struct
  {
    PointerNoneArg call;
    const char* reason;
  } cases[] =
  {
    {{"USize", "Pointer[None] tag", "a"},
      "USize val is not a subtype of Pointer[None val] tag"},
    {{"Word", "Pointer[None] tag", "a"},
      "USize val is not a subtype of Pointer[None val] tag"},
    // A viewpoint: `this->String ref`.
    {{"U8", "Pointer[None] box", "name"},
      "String ref is not a subtype of Pointer[None val] box"},
    {{"NullablePointer[S] ref", "Pointer[None] ref", "a"},
      "NullablePointer[S ref] ref is not a subtype of Pointer[None val] ref^"},
    // Only `Pointer[None]` takes another pointer.
    {{"Pointer[U8] ref", "Pointer[U16] ref", "a"},
      "Pointer[U8 val] ref has different type arguments than "
      "Pointer[U16 val] ref^"},
    {{"Pointer[U8] ref", "Pointer[None box] ref", "a"},
      "Pointer[U8 val] ref has different type arguments than "
      "Pointer[None box] ref^"},
  };

  for(const auto& c : cases)
  {
    for(const std::string& src : pointer_none_calls(c.call))
    {
      SCOPED_TRACE(src);
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter", c.reason);
    }
  }
}


TEST_F(BareTest, NonBareCall_PointerNoneTakesOnlyPointerNone)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(q: Pointer[None] ref) => None}\n"
    "    f(Pointer[U8])\n";

  TEST_ERROR_FRAME(src, "argument not assignable to parameter",
    "Pointer[U8 val] ref^ has different type arguments than "
    "Pointer[None val] ref^");
}


TEST_F(BareTest, BareTypeIsNoPointer)
{
  const char* const caps[] = {"iso", "trn", "ref", "val", "box", "tag"};
  // Only an FFI call can have an `addressof` argument.
  const char* const values[] = {"f", "@{() => None}"};
  const char* const addresses[] = {"addressof P.fn", "addressof P.bare",
    "addressof M.behave", "addressof G[U8].fn"};
  const char* const ffi_use = "class C$N\n  fun m(f: F) => @take_$C($V)\n";
  // $C is a capability, $V is a bare value, and $N is a number.
  const char* const uses[] =
  {
    "class C$N\n  fun m(f: F) =>\n    let x: Pointer[None] $C = $V\n",
    "class C$N\n  var x: Pointer[None] $C\n  new create(f: F) => x = $V\n",
    "class C$N\n  fun m(f: F): Pointer[None] $C => $V\n",
    "class C$N\n  fun take(x: Pointer[None] $C) => None\n"
      "  fun m(f: F) => take($V)\n",
    "class C$N\n  fun m(f: F) =>\n"
      "    let x: (Pointer[None] $C, U8) = ($V, 1)\n",
    ffi_use
  };

  // One program holds all the combinations, because each program loads builtin.
  std::string src;

  for(const char* cap : caps)
    src += std::string("use @take_") + cap + "[None](p: Pointer[None] " + cap +
      ")\n";

  src += "type F is @{()}\n"
    "primitive P\n  fun fn() => None\n  fun @bare() => None\n"
    "primitive G[A]\n  fun fn() => None\n"
    "actor M\n  be behave() => None\n";
  std::vector<std::string> texts;

  auto add = [&](const char* use, const char* cap, const char* value)
  {
    std::string text = use;
    const std::pair<const char*, std::string> parts[] =
      {{"$C", cap}, {"$V", value}, {"$N", std::to_string(texts.size())}};

    for(const auto& part : parts)
    {
      for(size_t p; (p = text.find(part.first)) != std::string::npos; )
        text.replace(p, 2, part.second);
    }

    texts.push_back(text);
    src += text;
  };

  for(const char* cap : caps)
  {
    for(const char* use : uses)
    {
      for(const char* value : values)
        add(use, cap, value);
    }

    for(const char* address : addresses)
      add(ffi_use, cap, address);
  }

  DO(test_error(src.c_str(), "expr"));
  EXPECT_EQ(texts.size(), errors_get_count(opt.check.errors));

  for(size_t i = 0; i < texts.size(); i++)
  {
    SCOPED_TRACE(texts[i]);
    DO(check_frame_contains(i, "a C function pointer needs a bare lambda type, "
      "@{(...): R}, and not a Pointer"));
  }
}


TEST_F(BareTest, PointerIsNoBareLambda)
{
  for(const char* use : {
    "@take(Pointer[None])",
    "@take(Pointer[U8])",
    "@take(iftype A <: U8 then Pointer[None] else f end)",
    "let h: @{(U8): None} = Pointer[None]"})
  {
    std::string src = std::string("use @take[None](cb: @{(U8): None})\n"
      "primitive P\n"
      "  fun g[A: Any val](f: @{(U8): None}) =>\n    ") + use + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "expr"));
    EXPECT_EQ((size_t)1, errors_get_count(opt.check.errors));
    DO(check_frame_contains(0, "a Pointer isn't a C function pointer, and a "
      "bare lambda type has no null value"));
  }
}


TEST_F(BareTest, BareLambdaInIftypeBranchIsNoPointer)
{
  for(const char* arg : {
    "iftype A <: U8 then @{() => None} else q end",
    "iftype A <: U8 then q else @{() => None} end"})
  {
    std::string src = std::string("use @take[None](p: Pointer[None])\n"
      "primitive P\n"
      "  fun g[A: Any val](q: Pointer[None]) =>\n    @take(") + arg + ")\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "expr"));
    EXPECT_EQ((size_t)1, errors_get_count(opt.check.errors));
    DO(check_frame_contains(0, "and not a Pointer"));
  }
}


TEST_F(BareTest, BareTypeIsOutsideAPointerConstraint)
{
  // A type parameter with a bare constraint is the only bare type argument that
  // a program can write.
  const char* src =
    "class C[A: Pointer[None] val]\n"
    "primitive P\n"
    "  fun g[F: @{()} val](x: C[F]) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_error(src, "expr"));
  EXPECT_EQ((size_t)1, errors_get_count(opt.check.errors));
  DO(check_frame_contains(0, "and not a Pointer"));
}


TEST_F(BareTest, AddressOfMethodOnViewedFieldForPointerParameter)
{
  // A bare lambda type can't name `this`, so the parameter's type isn't the
  // only thing to change.
  for(const char* p : {"Pointer[None]", "Pointer[U8] tag"})
  {
    std::string src = std::string("use @take[None](cb: ") + p + ")\n"
      "class D\n"
      "  fun cb() => None\n"
      "class C\n"
      "  let d: D = D\n"
      "  fun f() => @take(addressof d.cb)\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "expr"));
    EXPECT_EQ((size_t)1, errors_get_count(opt.check.errors));
    DO(check_frame_contains(0, "assign it to a local of type D box and take "
      "the address through the local"));
  }
}


TEST_F(BareTest, CFunctionPointerTakesMatchingBareTypeAndVariadicTakesAny)
{
  const char* src =
    "use @take[None](cb: @{(U8): None})\n"
    "use @take_any[None](...)\n"

    "type F is @{(U8): None}\n"

    "primitive P\n"
    "  fun fn(x: U8): None => None\n"
    "  fun @bare(x: U8): None => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: F = @{(x: U8): None => None}\n"
    "    @take(f)\n"
    "    @take(@{(x: U8): None => None})\n"
    "    @take(addressof P.bare)\n"
    "    @take_any(f, @{() => None}, addressof P.fn, addressof P.bare,\n"
    "      addressof M.behave)\n"

    "actor M\n"
    "  be behave() => None\n";

  TEST_COMPILE(src);
}


TEST_F(BareTest, FFICall_PointerNoneTakesAnyPointerOrUSize)
{
  const char* src =
    "use @take[None](p: Pointer[None] iso)\n"
    "struct S\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"

    "  fun go(b: Pointer[U8] box, t: Pointer[U8] tag, u: USize,\n"
    "    n: NullablePointer[S])\n"
    "  =>\n"
    "    @take(b)\n"
    "    @take(t)\n"
    "    @take(u)\n"
    "    @take(n)\n";

  TEST_COMPILE(src);
}


// Each branch of an iftype that is the argument is checked against the
// parameter's type.

#define BARE_CALL_IFTYPE(param, branch) \
  "class G[A: Any #read]\n" \
  "  fun go(p: Pointer[U8] val, b: Pointer[U8] box, u: USize) =>\n" \
  "    let f = @{(q: " param ") => None}\n" \
  "    f(" branch ")\n" \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    G[U8].go(Pointer[U8], Pointer[U8], 0)\n" \
  "    G[U16].go(Pointer[U8], Pointer[U8], 0)\n"

#define STRUCT_IN_UNION \
  "and a struct can't be a member of a union type"


TEST_F(BareTest, BareCall_PointerNoneTakesIftypeBranches)
{
  TEST_COMPILE(BARE_CALL_IFTYPE("Pointer[None] val",
    "iftype A <: U8 then p else Pointer[None] end"));
  TEST_COMPILE(BARE_CALL_IFTYPE("Pointer[None] val",
    "(iftype A <: U8 then p else Pointer[U16] end)"));
  TEST_COMPILE(BARE_CALL_IFTYPE("Pointer[None] iso",
    "iftype A <: U8 then Pointer[U8] else Pointer[U16] end"));

  // The inner iftype has a type of its own that isn't the parameter's.
  TEST_COMPILE(BARE_CALL_IFTYPE("Pointer[None] val",
    "iftype A <: U8 then "
    "iftype A <: U16 then Pointer[U8] else Pointer[U8] end else p end"));

  // An iftype in each branch of an iftype.
  TEST_COMPILE(BARE_CALL_IFTYPE("Pointer[None] val",
    "iftype A <: U8 then iftype A <: U16 then p else Pointer[U16] end "
    "elseif A <: U32 then Pointer[None] else p end"));

  // Both branches have one type.
  TEST_COMPILE(BARE_CALL_IFTYPE("Pointer[None] val",
    "iftype A <: U8 then p else p end"));
}


TEST_F(BareTest, BareCall_PointerNoneChecksEachIftypeBranch)
{
  TEST_ERROR_FRAME(BARE_CALL_IFTYPE("Pointer[None] val",
    "iftype A <: U8 then b else Pointer[None] end"), STRUCT_IN_UNION,
    "this branch's value has type Pointer[U8 val] box, which isn't a subtype "
    "of Pointer[None val] val^");
  TEST_ERROR_FRAME(BARE_CALL_IFTYPE("Pointer[None] val",
    "iftype A <: U8 then Pointer[None] else b end"), STRUCT_IN_UNION,
    "this branch's value has type Pointer[U8 val] box, which isn't a subtype "
    "of Pointer[None val] val^");
  TEST_ERROR_FRAME(BARE_CALL_IFTYPE("Pointer[None] val",
    "iftype A <: U8 then p else iftype A <: U16 then p else b end end"),
    "argument not assignable to parameter",
    "this branch's value has type Pointer[U8 val] box, which isn't a subtype "
    "of Pointer[None val] val^");
  TEST_ERROR_FRAME(BARE_CALL_IFTYPE("Pointer[None] tag",
    "iftype A <: U8 then p else u end"), STRUCT_IN_UNION,
    "this branch's value has type USize val, which isn't a subtype of "
    "Pointer[None val] tag");
}


TEST_F(BareTest, NonBareCall_PointerNoneChecksIftypeBranches)
{
  const char* src =
    "class G[A: Any #read]\n"
    "  fun go(p: Pointer[U8] val) =>\n"
    "    let f = {(q: Pointer[None] val) => None}\n"
    "    f(iftype A <: U8 then p else Pointer[None] end)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U8].go(Pointer[U8])\n";

  TEST_ERROR_FRAME(src, STRUCT_IN_UNION,
    "this branch's value has type Pointer[U8 val] val, which isn't a subtype "
    "of Pointer[None val] val^");

  src =
    "class G[A: Any #read]\n"
    "  fun take(q: Pointer[None] val) => None\n"
    "  fun go(p: Pointer[U8] val) =>\n"
    "    take(iftype A <: U8 then p else Pointer[None] end)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U8].go(Pointer[U8])\n";

  TEST_ERROR_FRAME(src, STRUCT_IN_UNION,
    "this branch's value has type Pointer[U8 val] val, which isn't a subtype "
    "of Pointer[None val] val^");
}


TEST_F(BareTest, PointerNoneTakesOnlyPointerNoneOutsideBareCallArguments)
{
  const struct
  {
    const char* value;
    const char* error; // NULL for the error of the place that takes the value.
    const char* reason;
  } values[] =
  {
    {"p", NULL, " has different type arguments than Pointer[None val] val"},
    {"iftype A <: U8 then p else p end", NULL,
      ", which isn't a subtype of Pointer[None val] val"},
    {"iftype A <: U8 then p else n end", STRUCT_IN_UNION,
      ", which isn't a subtype of Pointer[None val] val"},
  };

  for(const auto& v : values)
  {
    std::string value = v.value;
    const struct
    {
      std::string body;
      const char* error;
    } places[] =
    {
      {"    let x: Pointer[None] val = " + value + "\n    n\n",
        "right side must be a subtype of left side"},
      {"    " + value + "\n", "function body isn't the result type"},
      {"    if c then return " + value + " end\n    n\n",
        "returned value isn't the return type"},
    };

    for(const auto& place : places)
    {
      std::string src =
        "class G[A: Any #read]\n"
        "  fun f(c: Bool, p: Pointer[U8] val, n: Pointer[None] val):\n"
        "    Pointer[None] val\n"
        "  =>\n" + place.body +
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    None\n";

      SCOPED_TRACE(src);
      TEST_ERROR_FRAME(src.c_str(),
        (v.error != NULL) ? v.error : place.error, v.reason);
    }
  }
}


TEST_F(BareTest, BareFunction_PointerNoneDefaultArgumentIsPointerNone)
{
  const struct
  {
    const char* value;
    const char* error;
    const char* reason;
  } defaults[] =
  {
    {"Pointer[U8]",
      "default argument is not a subtype of the parameter type",
      "Pointer[U8 val] ref^ has different type arguments than "
      "Pointer[None val] ref^"},
    {"iftype A <: U8 then Pointer[U8] else Pointer[U8] end",
      "default argument is not a subtype of the parameter type",
      "this branch's value has type Pointer[U8 val] ref^, which isn't a "
      "subtype of Pointer[None val] ref^"},
    {"iftype A <: U8 then Pointer[U8] else Pointer[None] end", STRUCT_IN_UNION,
      "this branch's value has type Pointer[U8 val] ref^, which isn't a "
      "subtype of Pointer[None val] ref^"},
  };

  for(const auto& d : defaults)
  {
    std::string src = std::string(
      "class G[A: Any #read]\n"
      "  fun @bare(q: Pointer[None] ref = ") + d.value + ") => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    None\n";

    SCOPED_TRACE(src);
    TEST_ERROR_FRAME(src.c_str(), d.error, d.reason);
  }
}


TEST_F(BareTest, FFICall_PointerNoneTakesIftypeBranches)
{
  // Unlike bare calls, fixed-parameter FFI calls accept pointers of any
  // capability, NullablePointer, and USize in Pointer[None] iftype branches.
  TEST_COMPILE(
    "use @take[None](p: Pointer[None] tag)\n"
    "use @take_iso[None](p: Pointer[None] iso)\n"
    "struct S\n"
    "  var x: U8 = 0\n"
    "class G[A: Any #read]\n"
    "  fun f(p: Pointer[U8] box, q: Pointer[A] val, u: USize) =>\n"
    "    @take(iftype A <: U8 then p else q end)\n"
    "    @take_iso(iftype A <: U8 then p else Pointer[I32] end)\n"
    "    @take(iftype A <: U8 then NullablePointer[S].none() else q end)\n"
    "    @take(iftype A <: U8 then u else q end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U8].f(Pointer[U8], Pointer[U8], 0)\n"
    "    G[U16].f(Pointer[U8], Pointer[U16], 0)\n");

  TEST_ERROR_FRAME(
    "use @take[None](p: Pointer[None] tag)\n"
    "class G[A: Any #read]\n"
    "  fun f(p: Pointer[U8] val) =>\n"
    "    @take(iftype A <: U8 then p else U8(0) end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n",
    STRUCT_IN_UNION,
    "this branch's value has type U8 val^, which isn't a subtype of "
    "Pointer[None val] tag");
}


TEST_F(BareTest, BareCall_IftypeInsideAnotherExpressionIsNotTheArgument)
{
  // The value of the iftype goes to the `if`, not to the parameter.
  TEST_ERROR(BARE_CALL_IFTYPE("Pointer[None] val",
    "if true then iftype A <: U8 then p else Pointer[U16] end else p end"),
    STRUCT_IN_UNION);
}


#define CREATE_NOT_CONSTRUCTOR "create is not a constructor on this type"

TEST_F(BareTest, BareCreate_ImplicitUseNeedsConstructor)
{
  // The compiler adds `T.create` to each of these.
  const struct
  {
    const char* use;
    const char* second_error;
  } uses[] =
  {
    {"let u: U32 = T", NULL},
    {"T()", NULL},
    {"T.f()", NULL},
    {"T.v", NULL},
    {"T.v = 1", "left side must be something that can be assigned to"},
    {"T(1) = 2", NULL},
    {"T + 1", NULL},
    {"-T", NULL},
    {"T.>f()", NULL},
    {"T~f()", NULL},
    {"take(T)", NULL},
    {"T[U8](1)", NULL},
    {"@sink(addressof T.f)",
      "can only take the address of a local, field or method"},
  };

  // In the last three, create isn't bare.
  const char* types[] =
  {
    "class T\n"
    "  var v: U32 = 0\n"
    "  new make() => None\n"
    "  fun @create(): U32 => 1\n",

    "actor T\n"
    "  var v: U32 = 0\n"
    "  new make() => None\n"
    "  fun @create(): U32 => 1\n",

    // Without a constructor.
    "class T\n"
    "  var v: U32 = 0\n"
    "  fun @create(): U32 => 1\n",

    // The result has every member that the uses name.
    "class T\n"
    "  var v: U32 = 0\n"
    "  new make() => None\n"
    "  fun @create(): T => T.make()\n",

    "class T\n"
    "  var v: U32 = 0\n"
    "  new make() => None\n"
    "  fun create(): U32 => 1\n",

    "actor T\n"
    "  var v: U32 = 0\n"
    "  new make() => None\n"
    "  be create() => None\n",

    "class T\n"
    "  var v: U32 = 0\n"
    "  var create: U32 = 1\n"
    "  new make() => None\n",
  };

  for(const char* type : types)
  {
    for(const auto& u : uses)
    {
      std::string src = std::string("use @sink[None](...)\n") + type +
        "  fun tag f(): U32 => 2\n"
        "  fun tag apply[X: Any val = U8](x: U32 = 0): U32 => 3\n"
        "  fun tag update(i: U32, value: U32): U32 => i\n"
        "  fun tag add(x: U32): U32 => x\n"
        "  fun tag neg(): U32 => 4\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    " + u.use + "\n"
        "  fun take(u: U32) => None\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      const char* errs[] = {CREATE_NOT_CONSTRUCTOR, u.second_error, NULL};
      DO(test_expected_errors(src.c_str(), "ir", errs));
    }
  }
}


TEST_F(BareTest, BareCreate_ImplicitUseErrorPosition)
{
  const struct
  {
    const char* use;
    size_t pos;
  } cases[] =
  {
    {"T", 5},
    {"T.f()", 6},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class T\n"
      "  new make() => None\n"
      "  fun @create(): U32 => 1\n"
      "  fun f(): U32 => 2\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    ") + c.use + "\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), CREATE_NOT_CONSTRUCTOR);
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_EQ(7u, e->line);
    ASSERT_EQ(c.pos, e->pos);
  }
}


TEST_F(BareTest, BareCreate_ImplicitUseWithArguments)
{
  // The type of the lambda and of the array comes from create's parameter.
  const struct
  {
    const char* param;
    const char* arg;
  } cases[] =
  {
    {"x: U32", "1"},
    {"x: {(U32): U32} val", "{(y) => y}"},
    {"x: Array[U32]", "[]"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class T\n"
      "  new make() => None\n"
      "  fun @create(") + c.param + "): U32 => 1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    T(" + c.arg + ")\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), CREATE_NOT_CONSTRUCTOR);
  }
}


TEST_F(BareTest, BareCreate_ImplicitUseOnTypeParameter)
{
  const struct
  {
    const char* param;
    const char* use;
  } cases[] =
  {
    {"x: U32", "A(1)"},
    {"", "A"},
    {"", "A.f()"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class T\n"
      "  new make() => None\n"
      "  fun @create(") + c.param + "): U32 => 1\n"
      "  fun f(): U32 => 2\n"
      "class G[A: T]\n"
      "  fun g(): U32 => " + c.use + "\n"
      "actor Main\n"
      "  new create(env: Env) => G[T].g()\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), CREATE_NOT_CONSTRUCTOR);
  }
}


TEST_F(BareTest, BareCreate_WrittenUse)
{
  TEST_COMPILE(
    "use @sink[None](...)\n"
    "class T\n"
    "  new make() => None\n"
    "  fun @create(x: U32): U32 => x\n"
    "  fun f(): U32 => 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    T.create(1)\n"
    "    T~create()(1)\n"
    "    T.make().f()\n"
    "    @sink(addressof T.create)\n");
}


TEST_F(BareTest, BareCreate_BareMemberNeedsNoCreate)
{
  // A bare function has no receiver, so the compiler doesn't add `T.create`.
  TEST_COMPILE(
    "class T\n"
    "  new make() => None\n"
    "  fun @create(): U32 => 1\n"
    "  fun @g(): U32 => 2\n"
    "  fun @add(x: U32): U32 => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    T.g()\n"
    "    T + 1\n");
}


#define ADDRESSOF_ABSTRACT \
  "can't take the address of a bare method on an abstract type reference"

#define NOT_CONCRETE_NOTE "isn't a class, actor, primitive or struct"

#define CONSTRAINT_NOTE \
  "this type parameter's constraint isn't constructable"

static const char* const static_receiver_types =
  "use @sink[None](...)\n"
  "trait val HasBare\n"
  "  fun @f(): None => None\n"
  "  fun @g[X: Any val](): None => None\n"
  "interface val IBare\n"
  "  fun @f(): None => None\n"
  "trait val Make is HasBare\n"
  "  new val create()\n"
  "class val C is Make\n"
  "  new val create() => None\n"
  "class val C2 is Make\n"
  "  new val create() => None\n"
  "primitive P\n"
  "  fun @f(): None => None\n"
  "struct S\n"
  "  fun @f(): None => None\n"
  "actor Act\n"
  "  fun @f(): None => None\n"
  "class Gen[X: Any val]\n"
  "  fun @f(): None => None\n"
  "type AliasC is C\n"
  "type AliasTrait is HasBare\n"
  "type AliasUnion is (C | C2)\n"
  "type AliasCaps is (C ref | C val)\n"
  "type AliasTraits is (HasBare & Make)\n"
  "type AliasClassView is val->C ref\n"
  "type Id[X: Make] is X\n"
  "type IdBare[X: HasBare] is X\n"
  "type View[X: Make] is val->X\n"
  "type ViewBare[X: HasBare] is val->X\n"
  "type ReadC[X: Any #read] is X->C ref\n"
  "type ReadBare[X: Any #read] is X->HasBare ref\n";

#define BARE_CALL_ABSTRACT \
  "a bare method cannot be called on an abstract type reference"

#define BARE_PARTIAL_ABSTRACT \
  "can't partially apply a bare method of an abstract type"

static const char* const bare_receiver_types =
  "trait val NoMake\n"
  "  fun @f(): U64 => 1\n"
  "trait val Make is NoMake\n"
  "  new val create()\n"
  "  fun @g[X: Any val](x: X): (X | None) => x\n"
  "  fun @wider(x: U8): (U64 | None) => 1\n"
  "class val C is (Make & Wide)\n"
  "  new val create() => None\n"
  "  fun @f(): U64 => 2\n"
  "  fun @g[X: Any val](x: X): X => x\n"
  "  fun @wider(x: (U8 | U16)): U64 => 2\n"
  "  fun @only_c(): U64 => 3\n"
  "trait val Wide\n"
  "  fun @wider(x: (U8 | U16)): (U64 | None) => 1\n"
  "class val D\n"
  "  new val create() => None\n"
  "  fun @f(x: U8, y: U8): U64 => 4\n"
  "class val FieldF\n"
  "  let f: U64 = 8\n"
  "  new val create() => None\n"
  "class val E\n"
  "  new val create() => None\n"
  "  fun f(): U64 => 5\n"
  "class val F\n"
  "  new val create() => None\n"
  "  fun @f[X: Any val = U8](x: X): X => x\n"
  "class val Inc[X: C] is Make\n"
  "  new val create() => None\n"
  "  fun @f(): U64 => 6\n"
  "class val Gen[X: Any #share]\n"
  "  new val create() => None\n"
  "  fun @f(): U64 => 7\n"
  "type AliasGen[X: Any #share] is Gen[X]\n"
  "class val H\n"
  "  new val create() => None\n"
  "  fun @f[X: Any val](x: X): U64 => 9\n"
  "trait val MakeDefault\n"
  "  new val create()\n"
  "  fun @f[X: Any val = U8](x: X): U64 => 10\n"
  "type Same is (C val | C val)\n"
  "type AliasTraits is (NoMake & Wide)\n"
  "type BareFun is @{(): U64} val\n"
  "type Id[X: Any val] is X\n"
  "type View[X: Any val] is val->X\n";


TEST_F(BareTest, AddressofBareMethod_AbstractTypeReference)
{
  const char* receivers[] = {"HasBare", "IBare", "Make", "AliasTrait",
    "AliasUnion", "AliasCaps", "AliasTraits"};
  const char* methods[] = {"f", "g[U8]"};

  for(const char* receiver : receivers)
  {
    for(const char* method : methods)
    {
      // IBare has no g.
      if((strcmp(receiver, "IBare") == 0) && (method[0] == 'g'))
        continue;

      std::string src = std::string(static_receiver_types) +
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    @sink(addressof " + receiver + "." + method + ")\n";

      SCOPED_TRACE(src);
      TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT, NOT_CONCRETE_NOTE,
        NULL);
    }
  }
}


TEST_F(BareTest, AddressofBareMethod_AbstractTypeReferenceErrorPosition)
{
  std::string src = std::string(static_receiver_types) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @sink(addressof HasBare.f)\n";

  TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT,
    "HasBare val isn't a class, actor, primitive or struct", NULL);

  errormsg_t* e = errors_get_first(opt.check.errors);
  EXPECT_EQ(11u, e->pos);
  EXPECT_EQ(e->line, e->frame->line);
  EXPECT_EQ(21u, e->frame->pos);
}


TEST_F(BareTest, AddressofBareMethod_AbstractTypeReferenceWithOneSubtype)
{
  // Exactly one reachable type provides HasBare, so `addressof HasBare.f` has
  // only one possible target.
  TEST_ERROR_NOTES(
    "use @sink[None](...)\n"
    "trait val HasBare\n"
    "  fun @f(): None => None\n"
    "primitive P is HasBare\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: HasBare = P\n"
    "    @sink(addressof HasBare.f)\n", ADDRESSOF_ABSTRACT, NOT_CONCRETE_NOTE,
    NULL);
}


TEST_F(BareTest, AddressofBareMethod_ConcreteTypeReference)
{
  const char* receivers[] = {"C", "P", "S", "Act", "Gen[U8]", "AliasC",
    "AliasClassView"};

  for(const char* receiver : receivers)
  {
    std::string src = std::string(static_receiver_types) +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    @sink(addressof " + receiver + ".f)\n";

    SCOPED_TRACE(receiver);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, AddressofBareMethod_TypeParameterNotConstructable)
{
  const struct
  {
    const char* constraint;
    const char* argument;
  } cases[] =
  {
    {"HasBare", "HasBare"},
    {"HasBare", "C"},
    {"IBare", "P"},
    {"(C ref | C val)", "C"},
    {"(C | C)", "C"},
    {"(HasBare & IBare)", "C"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(static_receiver_types) +
      "class G[A: " + c.constraint + "]\n"
      "  fun go() => @sink(addressof A.f)\n"
      "actor Main\n"
      "  new create(env: Env) => G[" + c.argument + "].go()\n";

    SCOPED_TRACE(src);
    TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT, CONSTRAINT_NOTE, NULL);
  }
}


TEST_F(BareTest, AddressofBareMethod_AliasViewpointOrConstraintLeadsToAbstract)
{
  std::string src = std::string(static_receiver_types) +
    "class G[A: HasBare]\n"
    "  fun go() => nested[A]()\n"
    "  fun nested[B: A]() => @sink(addressof B.f)\n"
    "actor Main\n"
    "  new create(env: Env) => G[C].go()\n";

  TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT, CONSTRAINT_NOTE, NULL);

  src = std::string(static_receiver_types) +
    "class G[A: HasBare]\n"
    "  fun go() => @sink(addressof A.g[U8])\n"
    "actor Main\n"
    "  new create(env: Env) => G[C].go()\n";

  TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT, CONSTRAINT_NOTE, NULL);

  for(const char* alias : {"IdBare", "ViewBare"})
  {
    src = std::string(static_receiver_types) +
      "class G[A: HasBare]\n"
      "  fun go() => @sink(addressof " + alias + "[A].f)\n"
      "actor Main\n"
      "  new create(env: Env) => G[C].go()\n";

    SCOPED_TRACE(alias);
    TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT, CONSTRAINT_NOTE, NULL);
  }

  // The viewpoint leads to a trait, not to a type parameter.
  src = std::string(static_receiver_types) +
    "class G[A: C #read]\n"
    "  fun go() => @sink(addressof ReadBare[A].f)\n"
    "actor Main\n"
    "  new create(env: Env) => G[C].go()\n";

  TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT, NOT_CONCRETE_NOTE, NULL);
}


TEST_F(BareTest, AddressofBareMethod_NarrowingDoesNotMakeConstructable)
{
  const struct
  {
    const char* expr;
    bool in_literal;
  } uses[] =
  {
    {"@sink(addressof A.f)", false},
    {"{() => @sink(addressof A.f)}()", true},
    {"object fun x() => @sink(addressof A.f) end.x()", true},
  };

  for(const char* narrowed : {"Make", "C"})
  {
    for(const auto& use : uses)
    {
      std::string cond = std::string("iftype A <: ") + narrowed;
      std::string bodies[] =
      {
        "  fun go() => " + cond + " then " + use.expr + " end\n",
        "  fun go() => None\n"
        "  fun go() " + cond + " => " + use.expr + "\n",
      };

      for(const std::string& body : bodies)
      {
        for(const char* params : {"[A: HasBare]", "[A]"})
        {
          // An iftype expression doesn't narrow A inside a literal, so an
          // unconstrained A has no method f there.
          if(use.in_literal && (strcmp(params, "[A]") == 0) &&
            (body.find(" then ") != std::string::npos))
            continue;

          std::string src = std::string(static_receiver_types) +
            "class G" + params + "\n" + body +
            "actor Main\n"
            "  new create(env: Env) => G[C].go()\n";

          SCOPED_TRACE(src);

          TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT, CONSTRAINT_NOTE,
            NULL);
        }
      }
    }
  }
}


TEST_F(BareTest, AddressofBareMethod_NarrowedConstraintOfAnotherParameter)
{
  // The guard narrows A, and B's constraint names A.
  std::string src = std::string(static_receiver_types) +
    "class G[A: HasBare]\n"
    "  fun go[B: A]() => None\n"
    "  fun go[B: A]() iftype A <: Make => @sink(addressof B.f)\n"
    "actor Main\n"
    "  new create(env: Env) => G[C].go[C]()\n";

  TEST_ERROR_NOTES(src.c_str(), ADDRESSOF_ABSTRACT, CONSTRAINT_NOTE, NULL);
}


TEST_F(BareTest, AddressofBareMethod_TypeParameterConstructable)
{
  const char* uses[] =
  {
    "class G[A: Make]\n"
    "  fun go() => @sink(addressof A.f)\n",

    "class G[A: C]\n"
    "  fun go() => @sink(addressof A.f)\n",

    "class G[A: (IBare & Make)]\n"
    "  fun go() => @sink(addressof A.f)\n",

    "class G[A: Make]\n"
    "  fun go() => nested[A]()\n"
    "  fun nested[B: A]() => @sink(addressof B.f)\n",

    "class G[A: Make]\n"
    "  fun go() => @sink(addressof A.g[U8])\n",

    "class G[A: Make]\n"
    "  fun go() => @sink(addressof Id[A].f)\n",

    "class G[A: Make]\n"
    "  fun go() => @sink(addressof View[A].f)\n",

    "class G[A: C #read]\n"
    "  fun go() => @sink(addressof ReadC[A].f)\n",

    "class G[A: Make]\n"
    "  fun go() => {() => @sink(addressof A.f)}()\n",

    "class G[A: Make]\n"
    "  fun go() => iftype A <: C then @sink(addressof A.f) end\n",

    "class G[A: Make]\n"
    "  fun go() => None\n"
    "  fun go() iftype A <: C => {() => @sink(addressof A.f)}()\n",
  };

  for(const char* use : uses)
  {
    std::string src = std::string(static_receiver_types) + use +
      "actor Main\n"
      "  new create(env: Env) => G[C].go()\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, AddressofBareMethod_AbstractValueReceiver)
{
  const char* uses[] =
  {
    // C and C2 have the same signature for f.
    "class G[A: (C | C2)]\n"
    "  fun go(a: A) => @sink(addressof a.f)\n",

    "class G[A: HasBare]\n"
    "  fun go(a: A) => @sink(addressof a.f)\n",

    // The value gives the function to use at run time.
    "class G[A: HasBare]\n"
    "  fun go(a: HasBare) => @sink(addressof a.f)\n",

    // A value whose type is a narrowed parameter, in a literal.
    "class G[A: HasBare]\n"
    "  fun go(a: A) => None\n"
    "  fun go(a: A) iftype A <: Make =>\n"
    "    {(b: A) => @sink(addressof b.f)}(a)\n",
  };

  for(const char* use : uses)
  {
    std::string src = std::string(static_receiver_types) + use +
      "actor Main\n"
      "  new create(env: Env) => G[C].go(C)\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, BareReceiver_TypeParameterConstructable)
{
  const struct
  {
    const char* params;
    const char* body;
  } cases[] =
  {
    {"A: Make", "A.f()"},
    {"A: Make", "let p: @{(): U64} val = A~f()"},
    {"A: Make", "let p: @{(): U64} val = a~f()"},
    {"A: Make", "A.g[U8](1)"},
    {"A: Make", "let p: @{(U8): (U8 | None)} val = A~g[U8]()"},
    {"A: Make", "let p: @{(U8): (U8 | None)} val = a~g[U8]()"},
    {"A: C", "A.only_c()"},
    {"A: C", "let p: @{(): U64} val = A~only_c()"},
    {"A: C", "let p: @{(): U64} val = a~only_c()"},
    {"A: (NoMake & Make)", "A.f()"},
    {"A: (NoMake & Make)", "let p: @{(): U64} val = A~f()"},
    {"A: (NoMake & Make)", "let p: @{(): U64} val = a~f()"},
    {"A: Make", "nested[A](a)"},
    {"A: Make", "Id[A].f()"},
    {"A: Make", "let p: @{(): U64} val = Id[A]~f()"},
    {"A: Make", "let i: Id[A] = a; let p: @{(): U64} val = i~f()"},
    {"A: Make", "View[A].f()"},
    {"A: Make", "let p: @{(): U64} val = View[A]~f()"},
    {"A: Make", "let v: View[A] = a; let p: @{(): U64} val = v~f()"},
    {"A: Make", "let p: @{(): U64} val = View[Id[A]]~f()"},
    {"A: Make", "let p = View[A]~create(); let m: A = p()"},
    {"A: Make", "let p: @{(): U64} val = _a~f()"},
    {"A: Make", "let p: @{(): U64} val = _i~f()"},
    {"A: Make", "{() => A.f(); let p: @{(): U64} val = A~f()}()"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_receiver_types) +
      "class G[" + c.params + "]\n"
      "  let _a: A = A.create()\n"
      "  let _i: Id[A] = A.create()\n"
      "  fun go(a: A) => " + c.body + "\n"
      "  fun nested[B: A](b: B) =>\n"
      "    B.f()\n"
      "    let p: @{(): U64} val = B~f()\n"
      "    let q: @{(): U64} val = b~f()\n"
      "actor Main\n"
      "  new create(env: Env) => G[C].go(C)\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, BareReceiver_InsideIftype)
{
  // The lambda of a partial application is defined outside the iftype, so it
  // has the signature of the receiver's method there.
  const char* bodies[] =
  {
    "iftype A <: C then let n: U64 = A.only_c() end",
    "iftype A <: C then let p: @{(U8): (U64 | None)} val = A~wider() end",
    "iftype A <: C then let p: @{((U8 | U16)): U64} val = a~wider() end",
    "iftype A <: C then let p: @{(): U64} val = a~only_c() end",
    "iftype A <: C then let p: @{(U8): (U8 | None)} val = A~g[U8]() end",
    "iftype A <: C then let p: @{(U8): U8} val = a~g[U8]() end",
    "iftype A <: C then let p = A~g[A](); p(a) end",
    "iftype A <: Wide then iftype A <: C then\n"
    "    let p: @{(U8): (U64 | None)} val = A~wider()\n"
    "    let q: @{((U8 | U16)): U64} val = a~wider()\n"
    "    end end",
  };

  for(const char* body : bodies)
  {
    std::string src = std::string(bare_receiver_types) +
      "class G[A: Make]\n"
      "  fun go(a: A) => " + body + "\n"
      "actor Main\n"
      "  new create(env: Env) => G[C].go(C)\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, BareReceiver_InsideIftypeInGuardedMethod)
{
  // The guard holds for the whole method, so it still narrows A in the lambda.
  std::string src = std::string(bare_receiver_types) +
    "class G[A: Make]\n"
    "  fun go(a: A) => None\n"
    "  fun go(a: A) iftype A <: C =>\n"
    "    iftype A <: Make then\n"
    "      let p: @{((U8 | U16)): U64} val = A~wider()\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => G[C].go(C)\n";

  TEST_COMPILE(src.c_str());
}


TEST_F(BareTest, BareReceiver_InsideIftypeErrors)
{
  const struct
  {
    const char* params;
    const char* body;
    const char* error;
    const char* note;
    const char* outside_note;
  } cases[] =
  {
    // No type argument for A can be an E, because E has an ordinary `f`.
    {"A: Make", "iftype A <: E then a~f() end", "can't use 'f' of",
      "in Make val, it's a bare method", "in E val, it's an ordinary method"},
    {"A: Make", "iftype A <: E then A~f() end", "can't use 'f' of",
      "in Make val, it's a bare method", "in E val, it's an ordinary method"},
    // A field isn't a method of another kind.
    {"A: FieldF", "iftype A <: Make then A~f() end",
      "can't partially apply 'f', because it isn't a bare method outside the "
      "iftype", "this is 'f' outside the iftype",
      "a partial application is defined outside the iftype, where this is "
      "A val"},
    {"A: Make", "iftype A <: AliasTraits then a~f() end",
      BARE_PARTIAL_ABSTRACT, NOT_CONCRETE_NOTE,
      "a partial application is defined outside the iftype"},
    // No type can have both methods.
    {"A: Make", "iftype A <: D then A~f() end",
      "don't have the same number of parameters", "one method is here",
      "another method is here"},
    {"A: Make", "iftype A <: D then a~f() end",
      "don't have the same number of parameters", "one method is here",
      "another method is here"},
    {"A: Make", "iftype A <: F then a~f() end",
      "don't have the same number of", "one method is here",
      "another method is here"},
    {"A: Make", "iftype A <: H then a~f() end",
      "don't have the same number of type parameters", "one method is here",
      "another method is here"},
    {"A: MakeDefault", "iftype A <: C then a~f() end",
      "don't have the same number of type parameters", "one method is here",
      "another method is here"},
    {"A: Make", "iftype A <: C then A~only_c() end",
      "couldn't find 'only_c' in 'Make'",
      "a partial application is defined outside the iftype, where this is "
      "A val"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_receiver_types) +
      "class G[" + c.params + "]\n"
      "  fun go(a: A) => " + c.body + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TEST_ERROR_NOTES(src.c_str(), c.error, c.note, c.outside_note, NULL);
  }
}


TEST_F(BareTest, BareReceiver_Abstract)
{
  const struct
  {
    const char* params;
    const char* expr;
    const char* error;
    const char* note;
  } cases[] =
  {
    {"A: NoMake", "A.f()", BARE_CALL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: NoMake", "A~f()", BARE_PARTIAL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: NoMake", "a~f()", BARE_PARTIAL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: NoMake", "Id[A].f()", BARE_CALL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: NoMake", "View[A]~f()", BARE_PARTIAL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: (C val | C val)", "A.f()", BARE_CALL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: (C val | C val)", "A~f()", BARE_PARTIAL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: (C val | C val)", "a~f()", BARE_PARTIAL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: Same", "A.f()", BARE_CALL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: (C | NoMake)", "A~f()", BARE_PARTIAL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: AliasTraits", "A.f()", BARE_CALL_ABSTRACT, CONSTRAINT_NOTE},
    {"A: NoMake", "AliasTraits.f()", BARE_CALL_ABSTRACT, NOT_CONCRETE_NOTE},
    {"A: NoMake", "iftype A <: C then A.f() end", BARE_CALL_ABSTRACT,
      CONSTRAINT_NOTE},
    {"A: NoMake", "iftype A <: C then A~f() end", BARE_PARTIAL_ABSTRACT,
      CONSTRAINT_NOTE},
    {"A: NoMake", "iftype A <: C then a~f() end", BARE_PARTIAL_ABSTRACT,
      CONSTRAINT_NOTE},
    {"A: NoMake", "NoMake.f()", BARE_CALL_ABSTRACT, NOT_CONCRETE_NOTE},
    {"A: NoMake", "NoMake~f()", BARE_PARTIAL_ABSTRACT, NOT_CONCRETE_NOTE},
    {"A: NoMake", "t~f()", BARE_PARTIAL_ABSTRACT,
      "NoMake val isn't a class, actor, primitive or struct"},
    {"A: NoMake", "u~f()", BARE_PARTIAL_ABSTRACT, NOT_CONCRETE_NOTE},
    {"A: NoMake", "i~f()", BARE_PARTIAL_ABSTRACT, NOT_CONCRETE_NOTE},
    {"A: NoMake", "BareFun~apply()", BARE_PARTIAL_ABSTRACT, NOT_CONCRETE_NOTE},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_receiver_types) +
      "class G[" + c.params + "]\n"
      "  fun go(a: A, t: NoMake, u: (NoMake | C), i: (NoMake & Other)) =>\n"
      "    " + c.expr + "\n"
      "trait val Other\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TEST_ERROR_NOTES(src.c_str(), c.error, c.note, NULL);
  }
}


TEST_F(BareTest, BareReceiver_NarrowedByGuard)
{
  for(const char* expr : {"A.f()", "A~f()", "a~f()"})
  {
    std::string src = std::string(bare_receiver_types) +
      "class G[A: NoMake]\n"
      "  fun go(a: A) => None\n"
      "  fun go(a: A) iftype A <: C => " + expr + "\n"
      "actor Main\n"
      "  new create(env: Env) => G[C].go(C)\n";

    SCOPED_TRACE(src);
    TEST_ERROR_NOTES(src.c_str(), (strchr(expr, '~') != NULL) ?
      BARE_PARTIAL_ABSTRACT : BARE_CALL_ABSTRACT, CONSTRAINT_NOTE, NULL);
  }
}


TEST_F(BareTest, BareReceiver_InsideIftypeThatChangesCapability)
{
  // The iftype narrows the capability of A from #share to val. Outside it, the
  // capability of A is still #share.
  const char* receivers[] = {"g", "Gen[A]", "this", "AliasGen[A]", "z"};

  for(const char* receiver : receivers)
  {
    std::string src = std::string(bare_receiver_types) +
      "class val G[A: Any #share]\n"
      "  new val create() => None\n"
      "  fun @f(): U64 => 8\n"
      "  fun go(g: Gen[A], z: AliasGen[A]) =>\n"
      "    iftype A <: U8 then\n"
      "      let p: @{(): U64} val = " + receiver + "~f()\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => G[U8].go(Gen[U8], Gen[U8])\n";

    SCOPED_TRACE(receiver);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, BareReceiver_TypeArgumentInvalidOutsideIftype)
{
  std::string types = std::string(bare_receiver_types) +
    "class G[A: Make]\n";
  std::string main =
    "actor Main\n"
    "  new create(env: Env) => G[C].go()\n";

  std::string src;

  for(const char* body : {"Inc[A]~f()", "let i = Inc[A]; i~f()"})
  {
    src = types + "  fun go() => iftype A <: C then " + body + " end\n" + main;

    SCOPED_TRACE(body);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), "type argument is outside its constraint");
  }

  // The outside type of `b` is Inc[A], where A is no longer narrowed.
  src = types +
    "  fun go() => None\n"
    "  fun both[B: Any val](b: B) =>\n"
    "    iftype A <: C then iftype B <: Inc[A] then b~f() end end\n" + main;

  TEST_ERROR_NOTES(src.c_str(), BARE_PARTIAL_ABSTRACT, CONSTRAINT_NOTE, NULL);

  src = types +
    "  fun go() => None\n"
    "  fun both[B: Make](b: B) =>\n"
    "    iftype A <: C then iftype B <: Inc[A] then b~f() end end\n" + main;

  TEST_ERROR_NOTES(src.c_str(),
    "can't partially apply 'f', because its receiver's type isn't valid "
    "outside the iftype", "has a type argument outside its constraint there",
    NULL);
}


TEST_F(BareTest, BareReceiver_InvalidIntersection)
{
  // The parameter's type is an error, and the body is checked after it.
  const char* params[] = {"[A: Make](r: (C & NoMake))",
    "[A: Make](r: (A & NoMake))", "[A: Make](r: Both)"};

  for(const char* param : params)
  {
    std::string src = std::string(bare_receiver_types) +
      "type Both is (C & NoMake)\n"
      "primitive Q\n"
      "  fun go" + param + " => r~f()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(param);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), "so it can't be a member of an intersection type");
  }
}


TEST_F(BareTest, BareReceiver_ErrorPosition)
{
  const char* exprs[] = {"NoMake.f()", "NoMake~f()"};

  for(const char* expr : exprs)
  {
    std::string src = std::string(bare_receiver_types) +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    " + expr + "\n";

    SCOPED_TRACE(expr);
    TEST_ERROR_NOTES(src.c_str(), (strchr(expr, '~') != NULL) ?
      BARE_PARTIAL_ABSTRACT : BARE_CALL_ABSTRACT, NOT_CONCRETE_NOTE, NULL);

    errormsg_t* e = errors_get_first(opt.check.errors);
    EXPECT_EQ(11u, e->pos);
    EXPECT_EQ(e->line, e->frame->line);
    EXPECT_EQ(5u, e->frame->pos);
  }
}


TEST_F(BareTest, BareReceiver_NoallocAndFinal)
{
  const struct
  {
    const char* method;
    const char* error;
  } cases[] =
  {
    {"  fun \\noalloc\\ go(): U64 => A.quiet()\n", NULL},
    {"  fun \\noalloc\\ go(): U64 => A.loud()\n",
      "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
      "method"},
    {"  fun go(): U64 => 1\n"
     "  fun _final() => A.loud()\n",
      "_final cannot create actors or send messages"},
    {"  fun go(): U64 => 1\n"
     "class F[A: C]\n"
     "  fun _final() => A.loud()\n", NULL},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "trait val Make\n"
      "  new val create()\n"
      "  fun \\noalloc\\ @quiet(): U64 => 1\n"
      "  fun @loud(): U64 => 1\n"
      "class val C is Make\n"
      "  new val create() => None\n"
      "class G[A: Make]\n") + c.method +
      "actor Main\n"
      "  new create(env: Env) => G[C].go()\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "ir", errs));
    }
  }
}


TEST_F(BareTest, BareReceiver_PartialOnConcreteTypeWithViewpoint)
{
  // `this` and the field have viewpoint types in a box method.
  std::string src = std::string(bare_receiver_types) +
    "class Leaf\n"
    "  fun @f(): U64 => 1\n"
    "class Tree\n"
    "  let _leaf: Leaf = Leaf\n"
    "  fun @g(): U64 => 2\n"
    "  fun box go() =>\n"
    "    let p: @{(): U64} val = this~g()\n"
    "    let q: @{(): U64} val = _leaf~f()\n"
    "class GenTree[A: Any #read]\n"
    "  let _leaf: Leaf = Leaf\n"
    "  fun @g(): U64 => 3\n"
    "  fun box go() =>\n"
    "    let p: @{(): U64} val = this~g()\n"
    "    let q: @{(): U64} val = _leaf~f()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Tree.go()\n"
    "    GenTree[U8].go()\n";

  TEST_COMPILE(src.c_str());
}


TEST_F(BareTest, BareReceiver_PartialOnBareLambda)
{
  // The partial application of a bare lambda is the bare lambda itself.
  std::string src = std::string(bare_receiver_types) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: BareFun = @{(): U64 => 1}\n"
    "    let p: @{(): U64} val = b~apply()\n";

  TEST_COMPILE(src.c_str());
}


TEST_F(BareTest, BareReceiver_InsideIftypeSameTypeOutside)
{
  // Gen's constraint names its own type parameter, so `Gen[A]` is valid only
  // with the capability that A has outside the iftype.
  std::string src =
    "trait Self[T]\n"
    "class val V is Self[V]\n"
    "  new val create() => None\n"
    "class val Gen[X: Self[X] #share]\n"
    "  new val create() => None\n"
    "  fun @f(): U64 => 7\n"
    "class G[A: Self[A] #share]\n"
    "  fun go(g: Gen[A]) =>\n"
    "    iftype A <: V then let p: @{(): U64} val = g~f() end\n"
    "actor Main\n"
    "  new create(env: Env) => G[V].go(Gen[V])\n";

  TEST_COMPILE(src.c_str());

  // The alias is public and the type that it names is private.
  TearDown();
  SetUp();
  add_module("lib",
    "type Pub[X: Any #share] is _Priv[X]\n"
    "class val _Priv[X: Any #share]\n"
    "  new val create() => None\n"
    "  fun @f(): U64 => 1\n"
    "primitive MakePub\n"
    "  fun apply(): Pub[U8] => _Priv[U8]\n");

  src =
    "use \"lib\"\n"
    "class G[A: Any #share]\n"
    "  fun go(z: Pub[A]) =>\n"
    "    iftype A <: U8 then let p: @{(): U64} val = z~f() end\n"
    "actor Main\n"
    "  new create(env: Env) => G[U8].go(MakePub())\n";

  TEST_COMPILE(src.c_str());
}


// The constraint still says outside of the iftype that `a` is a C. A FieldF
// isn't a Make, so there `a` is an A.
TEST_F(BareTest, BareReceiver_InsideIftypeTypeFromTheConstraint)
{
  const std::pair<const char*, const char*> cases[] =
    {{"C", "NoMake"}, {"Make", "FieldF"}};

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_receiver_types) +
      "class G[A: " + c.first + "]\n"
      "  fun go(a: A) => iftype A <: " + c.second + " then a~f() end\n"
      "actor Main\n"
      "  new create(env: Env) => G[C].go(C)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, BareReceiver_InsideIftypeDefaultTypeArgument)
{
  // The default of X is Gen's type parameter, which is A outside both iftypes.
  std::string src = std::string(
    "trait val Make\n"
    "  new val create()\n"
    "class val C is Make\n"
    "  new val create() => None\n"
    "class val Gen[T: Any #share] is Make\n"
    "  new val create() => None\n"
    "  fun @f[X: Any #share = T](x: X): X => x\n"
    "class G[A: Any #share, B: Make]\n"
    "  fun go(b: B) =>\n"
    "    iftype A <: U8 then iftype B <: Gen[A] then b~f() end end\n"
    "actor Main\n"
    "  new create(env: Env) => G[U8, C].go(C)\n");

  TEST_COMPILE(src.c_str());
}


TEST_F(BareTest, BareReceiver_IsoValue)
{
  const char* src =
    "trait Make\n"
    "  new iso create()\n"
    "  fun @f(): U64 => 1\n"
    "class C is Make\n"
    "  new iso create() => None\n"
    "class G[A: Make iso]\n"
    "  fun go(a: A) => let p: @{(): U64} val = a~f()\n"
    "actor Main\n"
    "  new create(env: Env) => G[C iso].go(C)\n";

  TEST_COMPILE(src);
}


// Declarations that the bare lambda types in the tests below use.
#define SIGNATURE_TYPES \
  "trait val T1\n" \
  "trait val T2 is T1\n" \
  "class C\n" \
  "type ValOrBox is (C val | C box)\n" \
  "interface val Fn[A: Any val]\n" \
  "  fun apply(x: A)\n" \
  "interface val OtherFn[A: Any val]\n" \
  "  fun apply(x: A)\n"

TEST_F(BareTest, BareLambdaTypes_EquivalentSignatures)
{
  // In each pair, every parameter type and the result type is statically
  // equivalent to the matching type in the other signature.
  const char* pairs[][2] =
  {
    {"@{(U32): U32}", "@{(U32): U32}"},
    {"@{(U32): None}", "@{(U32)}"},
    {"@{((U32 | None)): None}", "@{((None | U32)): None}"},
    {"@{(): (U32 | None)}", "@{(): (None | U32)}"},
    {"@{(T2): None}", "@{((T1 & T2)): None}"},
    {"@{(): T2}", "@{(): (T1 & T2)}"},
    {"@{((U32, T2)): None}", "@{((U32, (T1 & T2))): None}"},
    {"@{((C val | C box)): None}", "@{((C box | C val)): None}"},
    {"@{((C val | C box)): None}", "@{(ValOrBox): None}"},
    {"@{(): ValOrBox}", "@{(): (C val | C box)}"},
    {"@{(Fn[C val]): None}", "@{(OtherFn[C val]): None}"},
    {"@{(@{(T2): None}): None}", "@{(@{((T1 & T2)): None}): None}"}
  };

  for(const auto& pair : pairs)
  {
    std::string src = std::string(
      SIGNATURE_TYPES
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun to(x: ") + pair[0] + "): " + pair[1] + " => x\n"
      "  fun from(x: " + pair[1] + "): " + pair[0] + " => x\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, BareLambdaTypes_OtherSignatures)
{
  // Neither type of a pair is a subtype of the other. As ordinary lambda types,
  // one of them would be.
  const char* pairs[][2] =
  {
    // A machine word against a pointer.
    {"@{(): U32}", "@{(): (U32 | None)}"},
    {"@{((U32 | None))}", "@{(U32)}"},
    {"@{(U64, String): U32}", "@{(U64, String): Any val}"},
    {"@{(U64, Any val): U32}", "@{(U64, U32): U32}"},
    {"@{(): (U32, U32)}", "@{(): (U32, Any val)}"},
    // No result against a pointer.
    {"@{(): None}", "@{(): Any val}"},
    // Pointers.
    {"@{(): T2}", "@{(): T1}"},
    {"@{(T1)}", "@{(T2)}"},
    // Capabilities.
    {"@{(C box)}", "@{(C ref)}"},
    {"@{(): C iso^}", "@{(): C iso}"},
    {"@{(): C iso^}", "@{(): C val}"},
    // Types inside the signature.
    {"@{({(T2)} val)}", "@{({(T1)} val)}"},
    {"@{(): Fn[T1]}", "@{(): Fn[T2]}"}
  };

  for(const auto& pair : pairs)
  {
    std::string src = std::string(
      SIGNATURE_TYPES
      "type First is ") + pair[0] + "\n"
      "type Second is " + pair[1] + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun z(first: First, second: Second,\n"
      "    plain_first: " + (pair[0] + 1) + " val,\n"
      "    plain_second: " + (pair[1] + 1) + " val) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());

    ast_t* plain_first = type_of("plain_first");
    ast_t* plain_second = type_of("plain_second");
    EXPECT_NE(is_subtype(plain_first, plain_second, NULL, &opt),
      is_subtype(plain_second, plain_first, NULL, &opt));

    ast_t* first = type_of("first");
    ast_t* second = type_of("second");
    EXPECT_FALSE(is_subtype(first, second, NULL, &opt));
    EXPECT_FALSE(is_subtype(second, first, NULL, &opt));
    EXPECT_FALSE(is_subtype_constraint(first, second, NULL, &opt));
    EXPECT_FALSE(is_subtype_constraint(second, first, NULL, &opt));
    EXPECT_FALSE(is_subtype_ignore_cap(first, second, NULL, &opt));
    EXPECT_FALSE(is_subtype_ignore_cap(second, first, NULL, &opt));
  }
}


TEST_F(BareTest, BareLambdaTypes_SubtypesOfEachOtherWithOtherSignatures)
{
  // The types in a pair have different capabilities, so they aren't the same
  // type, though each is a subtype of the other.
  const char* pairs[][2] =
  {
    {"@{(C box)}", "@{((C ref | C box))}"},
    {"@{(C box)}", "@{(ValOrBox)}"},
    {"@{(C tag)}", "@{((C ref | C tag))}"},
    {"@{((C ref | C box))}", "@{((C val | C box))}"},
    {"@{(): C box}", "@{(): (C val | C box)}"},
    {"@{(U8, C box): U8}", "@{(U8, (C val | C box)): U8}"},
    {"@{((C box, U8))}", "@{(((C val | C box), U8))}"},
    {"@{(@{(C box)})}", "@{(@{((C val | C box))})}"},
    {"@{(Array[C box] val)}", "@{(Array[(C val | C box)] val)}"}
  };

  for(size_t i = 0; i < (sizeof(pairs) / sizeof(pairs[0])); i++)
  {
    const auto& pair = pairs[i];
    std::string src = std::string(
      SIGNATURE_TYPES
      "type First is ") + pair[0] + "\n"
      "type Second is " + pair[1] + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun z(first: First, second: Second,\n"
      "    plain_first: " + (pair[0] + 1) + " val,\n"
      "    plain_second: " + (pair[1] + 1) + " val) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());

    // The last two have the difference in a bare lambda type and in a type
    // argument, where it matters for an ordinary lambda type too.
    bool plain_fits = i < 7;
    ast_t* plain_first = type_of("plain_first");
    ast_t* plain_second = type_of("plain_second");
    EXPECT_EQ(plain_fits,
      is_subtype(plain_first, plain_second, NULL, &opt));
    EXPECT_EQ(plain_fits,
      is_subtype(plain_second, plain_first, NULL, &opt));

    ast_t* first = type_of("first");
    ast_t* second = type_of("second");
    EXPECT_FALSE(is_subtype(first, second, NULL, &opt));
    EXPECT_FALSE(is_subtype(second, first, NULL, &opt));
    EXPECT_FALSE(is_subtype_constraint(first, second, NULL, &opt));
    EXPECT_FALSE(is_subtype_constraint(second, first, NULL, &opt));
    EXPECT_FALSE(is_subtype_ignore_cap(first, second, NULL, &opt));
    EXPECT_FALSE(is_subtype_ignore_cap(second, first, NULL, &opt));
  }
}


#define OTHER_SIGNATURE \
  "two bare lambda types must have the same parameter types and result type"

// ponyc can't tell whether a Grow is a GrowMore of the same type argument in
// one direction, but in the other one, method g is missing.
TEST_F(BareTest, BareLambdaTypes_OneDirectionWithoutAnswer)
{
  const char* src =
    "class W[A]\n"
    "interface Grow[A]\n"
    "  fun f(): Grow[W[A]]\n"
    "interface GrowMore[A]\n"
    "  fun f(): GrowMore[W[A]]\n"
    "  fun g()\n"
    "type First is @{(Grow[U8]): None}\n"
    "type Second is @{(GrowMore[U8]): None}\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun z(first: First): Second => first\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "@{(Grow[U8]): None} val is not a subtype of @{(GrowMore[U8]): None} val: "
    OTHER_SIGNATURE));
}

TEST_F(BareTest, BareLambda_OtherSignatureIsAnError)
{
  struct
  {
    const char* expr;
    const char* expected;
    const char* why;
  } cases[] =
  {
    // As an ordinary method, each signature would be a subtype of the expected
    // one.
    {"@{(x: U32): U32 => x}", "@{(U32): (U32 | None)}",
      "None val is not a subtype of U32 val"},
    {"@{(x: (U32 | None)): U32 => 0}", "@{(U32): U32}",
      "the parameter types U32 val and (U32 val | None val) aren't the same"},
    {"P~narrow()", "@{(U32): (U32 | None)}",
      "None val is not a subtype of U32 val"},
    // Each type is a subtype of the other, but they aren't the same.
    {"@{(x: C box): U32 => 0}", "@{((C val | C box)): U32}",
      "the parameter types C box and (C val | C box) aren't the same"},
    {"@{(x: C box): U32 => 0}", "@{((C val | C box)): U32}",
      "the capabilities in (C val | C box) and C box aren't the same, though "
      "each is a subtype of the other"},
    {"@{(): C box => C}", "@{(): (C val | C box)}",
      "the result types (C val | C box) and C box aren't the same"},
    {"@{(): C box => C}", "@{(): (C val | C box)}",
      "the capabilities in (C val | C box) and C box aren't the same, though "
      "each is a subtype of the other"},
    {"P~boxed()", "@{((C val | C box)): U32}",
      "the parameter types C box and (C val | C box) aren't the same"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class C\n"
      "primitive P\n"
      "  fun @narrow(x: U32): U32 => x\n"
      "  fun @boxed(x: C box): U32 => 0\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let f: ") + c.expected + " = " + c.expr + "\n";

    SCOPED_TRACE(src);
    TEST_ERROR_FRAME(src.c_str(), "right side must be a subtype of left side",
      c.why);
    TEST_ERROR_FRAME(src.c_str(), "right side must be a subtype of left side",
      OTHER_SIGNATURE);

    // A signature has no constraint.
    DO(check_no_frame_contains(0, "constraint"));
  }
}

// Without its capability, ponyc can't tell whether an I1[U8] is an I2[U8].
TEST_F(BareTest, BareLambda_OtherCapabilityOfATypeWithoutAnswer)
{
  const char* src =
    "interface I1[A]\n"
    "  fun f(): I1[Array[A]] box\n"
    "interface I2[A]\n"
    "  fun f(): I2[Array[A]] box\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun z(g: @{((I1[U8] val | I1[U8] box))}) =>\n"
    "    let h: @{(I2[U8] box)} = g\n";

  TEST_ERROR_FRAME(src, "right side must be a subtype of left side",
    "the capabilities in (I1[U8 val] val | I1[U8 val] box) and I2[U8 val] box "
    "aren't the same");
}


TEST_F(BareTest, BareLambda_OtherSignatureFromAddressof)
{
  // The receiver of `addressof c.m` is the first parameter.
  TEST_ERROR_FRAME(
    "use @take[None](f: @{(C ref): None})\n"
    "class C\n"
    "  fun box m(): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C box = C\n"
    "    @take(addressof c.m)\n",
    "argument not assignable to parameter", OTHER_SIGNATURE);

  // Each parameter type is a subtype of the other, but they aren't the same.
  TEST_ERROR_FRAME(
    "use @take[None](f: @{((C val | C box)): None})\n"
    "class C\n"
    "primitive P\n"
    "  fun @boxed(x: C box): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @take(addressof P.boxed)\n",
    "argument not assignable to parameter", OTHER_SIGNATURE);
}


TEST_F(BareTest, BareLambda_TypeParameterInIftype)
{
  // An A in the lambda's text is A, as in the type of g, not the condition's
  // type. A number that fits T is a machine word as an A and a pointer as a T.
  const char* src =
    "interface val T\n"
    "primitive P\n"
    "  fun f[A: Any val](a: A): U32 =>\n"
    "    iftype A <: T then\n"
    "      let g: @{(A): U32} = @{(x: A): U32 => 0}\n"
    "      let h: @{(A): A} = @{(x) => x}\n"
    "      g(h(a))\n"
    "    else\n"
    "      1\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32](1)\n"
    "    P.f[None](None)\n";

  TEST_COMPILE(src);
}

TEST_F(BareTest, BareLambda_ConditionTypeInIftype)
{
  // The condition's type isn't A, so the signatures differ.
  TEST_ERROR_FRAME(
    "interface val T\n"
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: T then\n"
    "      let g: @{(A): U32} = @{(x: T): U32 => 0}\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "right side must be a subtype of left side", OTHER_SIGNATURE);
}


TEST_F(BareTest, BareLambda_IftypeConditionTypeInBoth)
{
  // The trait or the interface in both the lambda and its type.
  TEST_COMPILE(
    "interface val T\n"
    "  fun f(): U32\n"
    "class val C\n"
    "  new val create() => None\n"
    "  fun f(): U32 => 1\n"
    "primitive P\n"
    "  fun f[A: Any val](a: A): U32 =>\n"
    "    iftype A <: T then\n"
    "      let g: @{(T): U32} = @{(x: T): U32 => x.f()}\n"
    "      g(a)\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C](C)\n");
}


TEST_F(BareTest, BareLambda_OtherSignatureInAMethodOfAnInterface)
{
  TEST_ERROR_FRAME(
    "interface val HasCallback\n"
    "  fun callback(): @{(U32): (U32 | None)}\n"
    "class val C\n"
    "  new val create() => None\n"
    "  fun callback(): @{(U32): U32} => @{(x: U32): U32 => x}\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: HasCallback = C\n",
    "right side must be a subtype of left side", OTHER_SIGNATURE);
}


TEST_F(BareTest, BareLambda_EquivalentSignatureInAnotherForm)
{
  // A bare lambda with the result type None returns nothing, and one with the
  // union R[None] does the same.
  TEST_COMPILE(
    "type R[A] is (A | None)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: @{(): R[None]} = @{(): None => None}\n");

  // Q[(U32, (U8 | None))] is a union of two tuples. It's stored in place, like
  // the tuple that it is equivalent to.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "type Q[A] is (A | (U32, None))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: @{(): Q[(U32, (U8 | None))]} =\n"
    "      @{(): (U32, (U8 | None)) => (1, None)}\n");

  // Here a type argument makes the result that union.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "primitive K[A: Any val]\n"
    "  fun f(g: @{(): (A | (U32, None))}): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g = @{(): (U32, (U8 | None)) => (1, None)}\n"
    "    K[(U32, (U8 | None))].f(g)\n");
}


TEST_F(BareTest, BareLambda_UnionOfOneMachineWordIsPassedAsTheWord)
{
  // P[U32] is (U32 | U32 box), and each member is the machine word U32.
  // W[U32] is (U32 | U32).
  const char* bodies[] =
  {
    "let f: @{(U32): P[U32]} = @{(n: U32): (U32 box | U32) => n}",
    "let f: @{(P[U32]): None} = @{(n: (U32 box | U32)): None => None}",
    "let f: @{(U8, P[U32]): None} =\n"
    "      @{(a: U8, n: (U32 box | U32)): None => None}",
    "let f: @{(U32): W[U32]} = @{(n: U32): U32 => n}",
    "let f: @{(W[U32]): None} = @{(n: U32): None => None}",
    NULL
  };

  for(size_t i = 0; bodies[i] != NULL; i++)
  {
    std::string src = std::string(
      "type P[A] is (A | U32 box)\n"
      "type W[A] is (A | U32)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    ") + bodies[i] + "\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BareTest, BareLambda_WrittenThisViewpointRejected)
{
  // The error doesn't depend on what is around the bare lambda, or on whether
  // the viewpoint changes the type.
  const char* src =
    "actor A\n"
    "  let field: @{(U8)} = @{(a: this->U8) => None}\n"
    "  fun param() =>\n"
    "    @{(a: this->String ref) => None}\n"
    "  fun result() =>\n"
    "    @{(a: String val): this->String val => a}\n"
    "  fun body() =>\n"
    "    @{() => let a: this->U8 = 1}\n"
    "  fun type_argument() =>\n"
    "    @{(a: Array[this->String ref] ref) => None}\n"
    "  fun bare_lambda_type() =>\n"
    "    @{(a: @{(this->String ref)}) => None}\n"
    "  fun default_argument() =>\n"
    "    @{(a: U8 = (let b: this->U8 = 1; b)) => None}\n"
    "  fun inner_capture_value() =>\n"
    "    @{() => {()(a = (let b: this->U8 = 1; b)) => None}}\n"
    "  fun inner_field_initialiser() =>\n"
    "    @{() =>\n"
    "      object\n"
    "        let a: U8 = (let b: this->U8 = 1; b)\n"
    "      end}\n"
    "  fun in_regular_lambda() =>\n"
    "    {() => @{(a: this->String ref) => None}}\n"
    "  fun ref ref_method() =>\n"
    "    @{(a: this->String ref) => None}\n"
    "  new constructor() =>\n"
    "    @{(a: this->String ref) => None}\n"
    "  be behaviour() =>\n"
    "    @{(a: this->String ref) => None}\n"
    "  fun @bare_method() =>\n"
    "    @{(a: this->String ref) => None}";

  const char* err = "can't use 'this' for a viewpoint in a bare lambda";
  const char* errs[] = {err, err, err, err, err, err, err, err, err, err, err,
    err, err, err, NULL};
  DO(test_expected_errors(src, "syntax", errs));

  DO(check_error_at(0, 2, 30));
  DO(check_error_at(1, 4, 11));
  DO(check_error_at(2, 6, 24));
  DO(check_error_at(3, 8, 20));
  DO(check_error_at(4, 10, 17));
  DO(check_error_at(5, 12, 14));
  DO(check_error_at(6, 14, 24));
  DO(check_error_at(7, 16, 29));
  DO(check_error_at(8, 20, 29));
  DO(check_error_at(9, 23, 18));
  DO(check_error_at(10, 25, 11));
  DO(check_error_at(11, 27, 11));
  DO(check_error_at(12, 29, 11));
  DO(check_error_at(13, 31, 11));
}


TEST_F(BareTest, BareLambda_WrittenThisViewpointOfAnotherReceiver)
{
  // In type_only, `this` is the method's own receiver. In the others, it's the
  // receiver of the literal inside the bare lambda. The literals' methods are
  // called so that they are reachable.
  const char* src =
    "class C\n"
    "  fun type_only(h: @{(this->String ref): this->String ref}) =>\n"
    "    let i: @{(this->String ref): this->String ref} = h\n"
    "  fun inner_lambda() =>\n"
    "    @{() =>\n"
    "      let l = {(a: this->String ref): this->String ref => a}\n"
    "      l(\"abc\")}\n"
    "  fun inner_method() =>\n"
    "    @{() =>\n"
    "      let o =\n"
    "        object\n"
    "          fun f(a: this->String ref): this->String ref =>\n"
    "            let b: this->String ref = a\n"
    "            b\n"
    "        end\n"
    "      o.f(\"abc\")}\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    c.type_only(@{(a: String ref): String ref => a})\n"
    "    c.inner_lambda()\n"
    "    c.inner_method()";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareFunction_OverrideCanHaveAnotherSignature)
{
  // A bare function called through a trait goes through the vtable, which can
  // hold a function that converts the arguments and the result.
  TEST_COMPILE(
    "trait T\n"
    "  fun @f(x: U32): (U32 | None)\n"
    "class C is T\n"
    "  fun @f(x: (U32 | None)): U32 => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T = C\n");
}


TEST_F(BareTest, BareMethod_IntersectionMembersWithOtherConstraints)
{
  // Each member's method can take one of the type arguments, and neither can
  // take a third.
  const char* types =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"

    "interface A\n"
    "  fun @m[T: P1](x: U32): U32\n"

    "interface B\n"
    "  fun @m[T: P2](x: U32): U32\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  std::string good = std::string(types) +
    "primitive Test\n"
    "  fun f(x: (A & B)): U32 =>\n"
    "    x.m[P1](1)\n"
    "    x.m[P2](2)";

  TEST_COMPILE(good.c_str());

  TearDown();
  SetUp();

  std::string bad = std::string(types) +
    "primitive Test\n"
    "  fun f(x: (A & B)): U32 =>\n"
    "    x.m[P3](1)";

  {
    const char* errs[] = {"type argument is outside its constraint",
      "type argument is outside its constraint", NULL};
    DO(test_expected_errors(bad.c_str(), "ir", errs));
  }
}


TEST_F(BareTest, BareMethod_IntersectionMembersWithOtherParameterNames)
{
  // The names are those of the method that the call is checked against.
  const char* types =
    "primitive P1\n"
    "primitive P2\n"

    "interface A\n"
    "  fun @m[T: P1](first: U32): U32\n"

    "interface B\n"
    "  fun @m[T: P2](second: U32): U32\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"

    "class C\n"
    "  new create() => None\n"
    "  fun @m[T: P2](second: U32): U32 => second\n"

    "primitive Test\n";

  std::string good = std::string(types) +
    "  fun f(x: (A & B)): U32 => x.m[P1](where first = 1)\n"
    "  fun g(x: (A & B)): U32 => x.m[P2](where second = 1)\n"
    "  fun h(x: ((A & B) | C)): U32 => x.m[P2](where second = 1)";

  TEST_COMPILE(good.c_str());

  for(const char* call : {"m[P1](where second = 1)", "m[P2](where first = 1)"})
  {
    TearDown();
    SetUp();

    std::string bad = std::string(types) +
      "  fun f(x: (A & B)): U32 => x." + call;

    TEST_ERROR(bad.c_str(), "not a parameter name");
  }
}


TEST_F(BareTest, BareMethod_BareAndOrdinaryMethodsOfType)
{
  const char* src =
    "interface A\n"
    "  fun @m()\n"

    "interface B\n"
    "  fun m()\n"

    "interface C\n"
    "  fun other()\n"

    "type Alias is (C & A)\n"

    "class Test[\n"
    "  UnionOfBare: (A | A box),\n"
    "  UnionOfBoth: (A | B),\n"
    "  UnionWithout: (A | C),\n"
    "  BareFirst: (C & A & B),\n"
    "  OrdinaryFirst: (B & A),\n"
    "  SkipsUnion: ((A | B) & B),\n"
    "  SkipsOtherUnion: ((B | A) & A),\n"
    "  UnionOfMixed: ((A & B) | (B & A))]\n"
    "  fun f(a: UnionOfBare, b: UnionOfBoth, c: UnionWithout, d: BareFirst,\n"
    "    e: OrdinaryFirst, g: SkipsUnion, h: SkipsOtherUnion, i: Alias,\n"
    "    j: this->A, k: UnionOfMixed) => None";

  DO(test_compile(src, "expr"));

  const char* m = stringtab(opt.strtab, "m");
  EXPECT_TRUE(lookup_is_bare(type_of("a"), m));
  EXPECT_FALSE(lookup_is_bare(type_of("b"), m));
  EXPECT_FALSE(lookup_is_bare(type_of("c"), m));
  EXPECT_FALSE(lookup_is_bare(type_of("d"), m));
  EXPECT_FALSE(lookup_is_bare(type_of("e"), m));
  EXPECT_FALSE(lookup_is_bare(type_of("g"), m));
  EXPECT_TRUE(lookup_is_bare(type_of("h"), m));
  EXPECT_TRUE(lookup_is_bare(type_of("i"), m));
  EXPECT_TRUE(lookup_is_bare(type_of("j"), m));
  EXPECT_FALSE(lookup_is_bare(type_of("k"), m));

  // No object can have these types.
  EXPECT_TRUE(lookup_mixes_kinds(type_of("d"), m));
  EXPECT_TRUE(lookup_mixes_kinds(type_of("e"), m));
  EXPECT_TRUE(lookup_mixes_kinds(type_of("k"), m));

  for(const char* name : {"a", "b", "c", "g", "h", "i", "j"})
    EXPECT_FALSE(lookup_mixes_kinds(type_of(name), m)) << name;
}


typedef std::vector<std::string> Slots;

class BareVtableTest : public BareTest
{
protected:
  // The result type and the parameter types of each function in the type's
  // vtable whose name starts with prefix, sorted, such as "ptr(i8)".
  Slots slots(const char* type, const char* prefix)
  {
    Slots found;
    std::string desc = std::string(type) + "$Desc";
    LLVMValueRef init = NULL;

    for(LLVMModuleRef from : modules())
    {
      LLVMValueRef global = LLVMGetNamedGlobal(from, desc.c_str());

      if((init == NULL) && (global != NULL))
        init = LLVMGetInitializer(global);
    }

    if(init == NULL)
    {
      ADD_FAILURE() << "no descriptor " << desc;
      return found;
    }

    LLVMValueRef vtable = LLVMGetOperand(init, LLVMGetNumOperands(init) - 1);

    for(int i = 0; i < LLVMGetNumOperands(vtable); i++)
    {
      LLVMValueRef fn = LLVMIsAFunction(LLVMGetOperand(vtable, i));

      if(fn == NULL)
        continue;

      size_t len = 0;
      const char* name = LLVMGetValueName2(fn, &len);

      if(std::string(name, len).rfind(prefix, 0) != 0)
        continue;

      // addressof gives the function in the slot to C.
      EXPECT_EQ(LLVMGetFunctionCallConv(fn), (unsigned)LLVMCCallConv)
        << std::string(name, len);

      char* printed = LLVMPrintTypeToString(LLVMGlobalGetValueType(fn));
      std::string text(printed);
      LLVMDisposeMessage(printed);
      text.erase(std::remove(text.begin(), text.end(), ' '), text.end());
      found.push_back(text);
    }

    std::sort(found.begin(), found.end());
    return found;
  }

  // LLVM's verifier reports a wrapper that passes or returns a value of the
  // wrong type. The "ir" pass doesn't run it.
  void verify_modules()
  {
    for(LLVMModuleRef from : modules())
    {
      char* msg = NULL;
      EXPECT_FALSE(LLVMVerifyModule(from, LLVMReturnStatusAction, &msg)) << msg;
      LLVMDisposeMessage(msg);
    }
  }

private:
  // Each package has its own module.
  std::vector<LLVMModuleRef> modules()
  {
    std::vector<LLVMModuleRef> all;
    all.push_back(compile->module);

    for(size_t i = 0; i < compile->per_module_count; i++)
    {
      if(compile->per_module_states[i].module != compile->module)
        all.push_back(compile->per_module_states[i].module);
    }

    return all;
  }
};

TEST_F(BareVtableTest, WiderParameterGetsWrapperWithTraitSignature)
{
  TEST_COMPILE(
    "trait T\n"
    "  fun @one(x: U8): U64\n"
    "  fun @middle(a: U64, x: U8, b: U32): U64\n"
    "  fun @tuple(x: (U8, U16)): U64\n"
    "  fun @result(): Any val\n"
    "class C is T\n"
    "  fun @one(x: Any val): U64 => 1\n"
    "  fun @middle(a: U64, x: Any val, b: U32): U64 => a\n"
    "  fun @tuple(x: Any val): U64 => 1\n"
    "  fun @result(): U64 => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T val = C\n"
    "    t.one(1)\n"
    "    t.middle(1, 2, 3)\n"
    "    t.tuple((1, 2))\n"
    "    t.result()\n");

  verify_modules();
  EXPECT_EQ(slots("C", "C$one"), Slots({"i64(i8)", "i64(ptr)"}));
  EXPECT_EQ(slots("C", "C$middle"),
    Slots({"i64(i64,i8,i32)", "i64(i64,ptr,i32)"}));
  Slots tuple = slots("C", "C$tuple");
  EXPECT_EQ(tuple.size(), (size_t)2);
  EXPECT_EQ(std::count(tuple.begin(), tuple.end(), "i64(ptr)"), 1);
  EXPECT_EQ(slots("C", "C$result"), Slots({"i64()", "ptr()"}));
}


TEST_F(BareVtableTest, NoneOverrideOfUnionResultGetsItsOwnSlot)
{
  TEST_COMPILE(
    "type Nothing is None\n"
    "trait T\n"
    "  fun @union(): (U64 | None)\n"
    "  fun @alias(): (U64 | None)\n"
    "  fun @any(): Any val\n"
    "class C is T\n"
    "  fun @union(): None => None\n"
    "  fun @alias(): Nothing => None\n"
    "  fun @any(): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T val = C\n"
    "    t.union()\n"
    "    t.alias()\n"
    "    t.any()\n");

  verify_modules();
  EXPECT_EQ(slots("C", "C$union"), Slots({"ptr()", "void()"}));
  EXPECT_EQ(slots("C", "C$alias"), Slots({"ptr()", "void()"}));
  EXPECT_EQ(slots("C", "C$any"), Slots({"ptr()", "void()"}));
}


TEST_F(BareVtableTest, TwoTraitsWithVoidAndUnionResultsGetTwoWrappers)
{
  TEST_COMPILE(
    "trait T1\n"
    "  fun @f(x: U8): (U64 | None)\n"
    "trait T2\n"
    "  fun @f(x: U8): None\n"
    "class C is (T1 & T2)\n"
    "  fun @f(x: Any val): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t1: T1 val = C\n"
    "    let t2: T2 val = C\n"
    "    t1.f(1)\n"
    "    t2.f(1)\n");

  verify_modules();
  EXPECT_EQ(slots("C", "C$f"), Slots({"ptr(i8)", "void(i8)", "void(ptr)"}));
}


TEST_F(BareVtableTest, SameSignatureHasOneSlot)
{
  TEST_COMPILE(
    "trait T\n"
    "  fun @value(x: U8): (U64 | None)\n"
    "  fun @none(x: U8): None\n"
    "class C is T\n"
    "  fun @value(x: U8): (U64 | None) => None\n"
    "  fun @none(x: U8): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T val = C\n"
    "    t.value(1)\n"
    "    t.none(1)\n");

  verify_modules();
  EXPECT_EQ(slots("C", "C$value"), Slots({"ptr(i8)"}));
  EXPECT_EQ(slots("C", "C$none"), Slots({"void(i8)"}));
}


TEST_F(BareVtableTest, BoxedPrimitiveHasNoUnboxWrapper)
{
  // An unbox wrapper takes the boxed receiver as its first parameter.
  std::string builtin = default_builtin();
  std::string u8 = "  new create(a: U8 = 0) => a\n";
  size_t pos = builtin.find(u8);
  ASSERT_NE(pos, std::string::npos);
  builtin.insert(pos + u8.size(),
    "  fun @no_parameters(): U64 => 1\n"
    "  fun @byte(x: U8): U8 => x\n"
    "  fun @wider(x: Any val): U64 => 1\n");
  set_builtin(builtin.c_str());

  TEST_COMPILE(
    "interface val T\n"
    "  fun @no_parameters(): U64\n"
    "  fun @byte(x: U8): U8\n"
    "  fun @wider(x: U16): U64\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T = U8(3)\n"
    "    t.no_parameters()\n"
    "    t.byte(1)\n"
    "    t.wider(2)\n");

  verify_modules();
  EXPECT_EQ(slots("U8", "U8$no_parameters"), Slots({"i64()"}));
  EXPECT_EQ(slots("U8", "U8$byte"), Slots({"i8(i8)"}));
  EXPECT_EQ(slots("U8", "U8$wider"), Slots({"i64(i16)", "i64(ptr)"}));
}


// Methods named `m` of each kind, and types with them.
#define MIXED_KINDS \
  "interface A\n" \
  "  fun @m(): U32\n" \
  "  fun @add(o: U32): U32\n" \
  "  fun @apply(): U32\n" \
  "  fun @eq(o: U32): Bool\n" \
  "  fun @values(): Iterator[U8]\n" \
  "interface A2\n" \
  "  fun @m(): U32\n" \
  "  fun a2()\n" \
  "interface B\n" \
  "  fun m(): U32\n" \
  "  fun add(o: U32): U32\n" \
  "  fun apply(): U32\n" \
  "  fun eq(o: U32): Bool\n" \
  "  fun values(): Iterator[U8]\n" \
  "interface C\n" \
  "  fun other()\n" \
  "interface N\n" \
  "  new val m()\n" \
  "class CA\n" \
  "  fun @m(): U32 => 1\n" \
  "class CB\n" \
  "  fun m(): U32 => 2\n" \
  "type AB is (A & B)\n" \
  "type CAB is (C & AB)\n" \
  "class Field\n" \
  "  let x: (A & B)\n" \
  "  new create(x': (A & B)) => x = x'\n" \
  "  fun f(): U32 => \n"

TEST_F(BareTest, IntersectionThatMixesKindsOfMethods)
{
  // No object can have two of the kinds, so no call on it can run.
  struct { const char* use; const char* err; } cases[] = {
    {"f(x: (A & B)) => x.m()", "can't use 'm' of (A ref & B ref)"},
    {"f(x: (B & A)) => x.m()", "can't use 'm' of (B ref & A ref)"},
    {"f(x: (A & B)) => x.>m()", "can't use 'm' of"},
    {"f(x: (B & A)) => x.>m()", "can't use 'm' of"},
    {"f(x: (A & B)) => x~m()", "can't use 'm' of"},
    {"f(x: (B & A)) => x~m()", "can't use 'm' of"},

    // Code that the compiler turns into a call.
    {"f(x: (A & B)) => x + 1", "can't use 'add' of"},
    {"f(x: (B & A)) => x + 1", "can't use 'add' of"},
    {"f(x: (A & B)) => x()", "can't use 'apply' of"},
    {"f(x: (B & A)) => x()", "can't use 'apply' of"},
    {"f(x: (A & B)) => for i in x.values() do None end",
      "can't use 'values' of"},
    {"f(x: (A & B)) => match U32(1) | x => true else false end",
      "can't use 'eq' of"},
    {"f(x: (B & A)) => match U32(1) | x => true else false end",
      "can't use 'eq' of"},

    // The intersection can be a part of the type, or what it names.
    {"f(x: (A & C & B)) => x.m()", "can't use 'm' of"},
    {"f(x: (A & A2 & B)) => x.m()", "can't use 'm' of"},
    {"f(x: AB) => x.m()", "can't use 'm' of"},
    {"f(x: CAB) => x.m()", "can't use 'm' of"},
    {"f[X: ((A | B) & (B | N val) & (A | N val))](x: X) => x.m()",
      "can't use 'm' of"},
    {"f(x: ((A & B) | CA)) => x.m()", "can't use 'm' of"},
    {"f(x: (CB | (A & B))) => x.m()", "can't use 'm' of"},
    {"f(x: Field) => x.x.m()", "can't use 'm' of"},
    {"f[X: (A & B)](x: this->X) => x.m()", "can't use 'm' of"},
    {"f[X: (A & B)](x: box->X) => x.m()", "can't use 'm' of"},
    {"f[X: (A & B)](x: X) => x.m()", "can't use 'm' of"},
    {"f[X: (B & A)](x: X) => x.m()", "can't use 'm' of"},
    {"f[X: A](x: X) => iftype X <: B then x.m() end", "can't use 'm' of"},
    {"f[X: B](x: X) => iftype X <: A then x.m() end", "can't use 'm' of"},

    // A constructor is another kind.
    {"f(x: (N val & B val)) => x.m()", "can't use 'm' of"},
    {"f(x: (B val & N val)) => x.m()", "can't use 'm' of"},
    {"f(x: (N val & A val)) => x.m()", "can't use 'm' of"},
    {"f[X: (N val & B val)]() => X.m()", "can't use 'm' of"},
    {"f[X: (B val & N val)]() => X.m()", "can't use 'm' of"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.use);
    TearDown();
    SetUp();

    std::string src = std::string(MIXED_KINDS) + "    1\n"
      "primitive P\n  fun " + c.use + "\n";
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

TEST_F(BareTest, IntersectionThatMixesKindsOfMethods_AddressOf)
{
  for(const char* type : {"(A & B)", "(B & A)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();

    std::string src = std::string("use @f[None](...)\n")
      + MIXED_KINDS "    1\n"
      "primitive P\n  fun f(x: " + type + ") => @f(addressof x.m)\n";
    const char* errs[] = {"can't use 'm' of",
      "can only take the address of a local, field or method", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

TEST_F(BareTest, IntersectionThatMixesKindsOfMethods_Notes)
{
  const char* src =
    "interface A\n  fun @m(): U32\n"
    "interface B\n  fun m(): U32\n"
    "interface C\n  fun other()\n"
    "interface N\n  new val m()\n"
    "primitive P\n"
    "  fun f(x: (A val & B val & C val & N val)) => x.m()\n";

  TEST_ERROR_NOTES(src, "can't use 'm' of (A val & B val & C val & N val): the "
    "members' 'm' methods are of different kinds, so no object can have all of "
    "them",
    "in A val, it's a bare method", "in B val, it's an ordinary method",
    "in N val, it's a constructor", NULL);

  // A member can have several kinds, or none.
  src =
    "interface A\n  fun @m(): U32\n"
    "interface B\n  fun m(): U32\n"
    "interface N\n  new val m()\n"
    "primitive P\n"
    "  fun f[X: (A val | B val)](x: X) =>\n"
    "    iftype X <: N val then x.m() end\n";

  TEST_ERROR_NOTES(src, "can't use 'm' of ((A val | B val) & N val)",
    "in (A val | B val), it can be of more than one kind",
    "in N val, it's a constructor", NULL);

  src =
    "interface A\n  fun @m(): U32\n"
    "interface B\n  fun m(): U32\n"
    "interface C\n  fun other()\n"
    "type AB is (A val & B val)\n"
    "primitive P\n"
    "  fun f(x: (C val & AB)) => x.m()\n";

  TEST_ERROR_NOTES(src, "can't use 'm' of (C val & AB)",
    "in AB, the methods are of different kinds too", NULL);
}

TEST_F(BareTest, PatternWithADifferentEqInEachMemberHasOneError)
{
  const char* src =
    "interface A\n  fun @eq(o: U32): Bool\n"
    "interface B\n  fun eq(o: U32): Bool\n"
    "primitive P\n"
    "  fun f(x: (A | B)) => match U32(1) | x => true else false end\n";

  TEST_ERROR(src,
    "a member of the union type has an incompatible method signature");
}

TEST_F(BareTest, IntersectionThatDoesNotMixKindsOfMethods)
{
  for(const char* use : {
    // Only one kind.
    "f(x: (A & A2)): U32 => x.m()",
    "f(x: (A & C)): U32 => x.m()",
    "f(x: (C & B)): U32 => x.m()",

    // The kinds differ, but the call uses another method.
    "f(x: (A & B & C)) => x.other()",

    // In the branch, an X is always the type that the iftype checks for.
    "f[X: (CA | CB)](x: X): U32 => iftype X <: CB then x.m() else 0 end",
    "f[X: (CA | CB)](x: X): U32 => iftype X <: CA then x.m() else 0 end",
    "f[X: ((A & B) | CA)](x: X): U32 => iftype X <: CA then x.m() else 0 end",

      // Generic code can get a type argument that has such an intersection.
    "f(x: (A & B)): U32 => bare[(A & B)](x)",
    "f(x: (B & A)): U32 => bare[(B & A)](x)",
    "f(x: (A & B)): U32 => ordinary[(A & B)](x)",
    "f(x: (B & A)): U32 => ordinary[(B & A)](x)",
    "f(x: ((A & B) | CA)): U32 => bare2[((A & B) | CA)](x)"})
  {
    SCOPED_TRACE(use);
    TearDown();
    SetUp();

    std::string src = std::string(MIXED_KINDS) + "    1\n"
      "interface JustM\n  fun @m(): U32\n"
      "primitive P\n"
      "  fun bare[X: A](x: X): U32 => x.m()\n"
      "  fun bare2[X: JustM](x: X): U32 => x.m()\n"
      "  fun ordinary[X: B](x: X): U32 => x.m()\n"
      "  fun " + use + "\n"
      "actor Main\n  new create(env: Env) => None\n";
    DO(test_compile(src.c_str(), "expr"));
  }
}


TEST_F(BareTest, BareCall_PointerNoneAutoRecoverTypeParam)
{
  std::string builtin = default_builtin();
  builtin +=
    "\ntype BuiltinPtrAlias is Pointer[None] val\n"
    "primitive BuiltinBarePtrAutoRecover\n"
    "  fun @take_none(p: Pointer[None] val) => None\n"
    "  fun @take_tp[T: Pointer[None] #any](p: T) => None\n"
    "  fun test_target_narrowed[A: Pointer[None] #any](c: Bool,\n"
    "    p: Pointer[U8] val)\n"
    "  =>\n"
    "    iftype A <: Pointer[None] val then\n"
    "      take_tp[A](Pointer[U8])\n"
    "      take_tp[A](if c then Pointer[U8] else p end)\n"
    "      let lam = @{(x: A) => None}\n"
    "      lam(Pointer[U8])\n"
    "      lam(if c then Pointer[U8] else p end)\n"
    "    end\n"
    "  fun test_target_alias_isect[A: Pointer[None] #any]() =>\n"
    "    iftype A <: BuiltinPtrAlias then\n"
    "      take_tp[A](Pointer[U8])\n"
    "    end\n"
    "  fun test_arg_ctor[A: Pointer[U8] #read, B: Pointer[None] #any]() =>\n"
    "    take_none(A.create())\n"
    "    let lam = @{(x: Pointer[None] val) => None}\n"
    "    lam(A.create())\n"
    "    iftype B <: Pointer[None] val then\n"
    "      take_tp[B](A.create())\n"
    "      let lam_b = @{(x: B) => None}\n"
    "      lam_b(A.create())\n"
    "    end\n"
    "  fun test_arg_narrowed[A: Any #any](a: A) =>\n"
    "    iftype A <: Pointer[U8] val then\n"
    "      take_none(a)\n"
    "    end\n"
    "  fun test_arg_mod_subject[A: Pointer[U8] #any*](a: A!) =>\n"
    "    iftype A! <: Pointer[U8] val then\n"
    "      take_none(a)\n"
    "    end\n"
    "  fun test_arg_mixed_isect[A: Any #send](a: A) =>\n"
    "    iftype A <: Pointer[U8] #read then\n"
    "      take_none(a)\n"
    "    end\n"
    "  fun test_arg_isect_ptr_first[A: Pointer[U8] #read](a: A) =>\n"
    "    iftype A <: Any #send then\n"
    "      take_none(a)\n"
    "    end\n"
    "  fun test_arg_arrow[A: Pointer[U8] #read](a: val->A) =>\n"
    "    take_none(a)\n"
    "  fun test_arg_union[P1: Pointer[U8] val, P2: Pointer[U16] val,\n"
    "    A: (P1 | P2)](a: A)\n"
    "  =>\n"
    "    take_none(a)\n"
    "  fun test_arg_union_narrowed[P1: Pointer[U8] #read, A: (P1 | U8)](\n"
    "    a: A)\n"
    "  =>\n"
    "    iftype A <: Pointer[U8] val then\n"
    "      take_none(a)\n"
    "    end\n";
  set_builtin(builtin.c_str());

  TEST_COMPILE(
    "actor Main\n"
    "  new create(env: Env) => None\n");
}


TEST_F(BareTest, BareCall_PointerNoneAutoRecoverTypeParamErrors)
{
  const char* cases[] = {
    // Non-single-cap type-parameter target does not recover Pointer[U8].
    "primitive BuiltinBareErr\n"
    "  fun @take_tp[T: Pointer[None] #any](p: T) => None\n"
    "  fun f[A: Pointer[None] #read]() =>\n"
    "    take_tp[A](Pointer[U8])\n",
    // Uncollapsed compound target (Pointer[None] val & Pointer[None] ref).
    "class TakeVal\n"
    "  fun @f(p: Pointer[None] val) => None\n"
    "class TakeRef\n"
    "  fun @f(p: Pointer[None] ref) => None\n"
    "primitive BuiltinBareErr\n"
    "  fun f(r: (TakeVal | TakeRef)) =>\n"
    "    r.f(Pointer[U8])\n",
    // Uncollapsed compound target (Pointer[None] val & Pointer[U8] val).
    "class TakeNone\n"
    "  fun @f(p: Pointer[None] val) => None\n"
    "class TakeU8\n"
    "  fun @f(p: Pointer[U8] val) => None\n"
    "primitive BuiltinBareErr\n"
    "  fun f(r: (TakeNone | TakeU8)) =>\n"
    "    r.f(Pointer[U8])\n",
    // Partial union containing a non-Pointer member must be rejected.
    "primitive BuiltinBareErr\n"
    "  fun @take_none(p: Pointer[None] val) => None\n"
    "  fun f[P1: Pointer[U8] val, A: (P1 | None)](a: A) =>\n"
    "    take_none(a)\n",
    // Unconstrained type parameter is not a Pointer type.
    "primitive BuiltinBareErr\n"
    "  fun @take_none(p: Pointer[None] val) => None\n"
    "  fun f[A](a: A) =>\n"
    "    take_none(a)\n",
    // Mutually narrowed cyclic type parameters terminate cleanly.
    "primitive BuiltinBareErr\n"
    "  fun @take_none(p: Pointer[None] val) => None\n"
    "  fun f[A, B](a: A) =>\n"
    "    iftype A <: B then\n"
    "      iftype B <: A then\n"
    "        take_none(a)\n"
    "      end\n"
    "    end\n",
    // Recursive type alias is not a Pointer type.
    "class BuiltinBox[T]\n"
    "type BuiltinRec is (BuiltinBox[BuiltinRec] val | U8)\n"
    "primitive BuiltinBareErr\n"
    "  fun @take_none(p: Pointer[None] val) => None\n"
    "  fun f(a: BuiltinRec) =>\n"
    "    take_none(a)\n",
  };

  for(const char* extra : cases)
  {
    SCOPED_TRACE(extra);
    TearDown();
    SetUp();
    std::string builtin = default_builtin();
    builtin += "\n";
    builtin += extra;
    set_builtin(builtin.c_str());

    TEST_ERROR(
      "actor Main\n"
      "  new create(env: Env) => None\n",
      "argument not assignable to parameter");
  }

  // Capability mismatch on a Pointer[U8] ref type-parameter value.
  {
    TearDown();
    SetUp();
    std::string builtin = default_builtin();
    builtin +=
      "\nprimitive BuiltinBareErr\n"
      "  fun @take_none(p: Pointer[None] val) => None\n"
      "  fun f[A: Pointer[U8] ref](a: A) =>\n"
      "    take_none(a)\n";
    set_builtin(builtin.c_str());

    DO(test_expected_error_with_frame(
      "actor Main\n"
      "  new create(env: Env) => None\n",
      "ir",
      "argument not assignable to parameter",
      "is checked as Pointer[None val] ref"));
  }

  // Indeterminate type-parameter target in a bare call reports an error.
  {
    TearDown();
    SetUp();
    std::string builtin = default_builtin();
    builtin +=
      "\nclass BuiltinW[A]\n"
      "interface BuiltinGrowTwo[A]\n"
      "  fun f(): BuiltinGrowTwo[BuiltinW[A]]\n"
      "interface BuiltinGrowThree[A]\n"
      "  fun f(): BuiltinGrowThree[BuiltinW[A]]\n"
      "class BuiltinImpl\n"
      "  new ref create() => None\n"
      "  fun f(): BuiltinGrowThree[BuiltinW[U8]] => f()\n"
      "primitive BuiltinBareIndet\n"
      "  fun @take_tp[T: Any #any](p: T) => None\n"
      "  fun f[A: (BuiltinImpl val & BuiltinGrowTwo[U8] val)]() =>\n"
      "    take_tp[A](BuiltinImpl)\n";
    set_builtin(builtin.c_str());

    TEST_ERROR(
      "actor Main\n"
      "  new create(env: Env) => None\n",
      "can't determine whether this constructor call recovers");
  }
}
