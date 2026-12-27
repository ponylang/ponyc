#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include "util.h"

// Whether a type argument can be an iso^ or a trn^. Only a constraint with
// #send* or #any* accepts one.

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))
#define TEST_ERRORS(src, ...) \
  { \
    const char* errs[] = {__VA_ARGS__, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); \
  }

static const char* const outside =
  "type argument is outside its constraint";

static const char* const tag_origin =
  "can't be a viewpoint, because it can be a tag";

class EphemeralTypeargsTest : public PassTest
{
protected:
  void check(const std::string& src, bool ok, const char* error = outside)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS(src.c_str(), error);
    }
  }
};

typedef struct constraint_t
{
  const char* text;
  bool iso;
  bool iso_eph;
  bool trn;
  bool trn_eph;
} constraint_t;

// What each constraint accepts of C iso, C iso^, C trn and C trn^.
static const constraint_t constraints[] =
{
  {"",               true,  false, true,  false},
  {": #any",         true,  false, true,  false},
  {": Any #any",     true,  false, true,  false},
  {": C #any",       true,  false, true,  false},
  {": #send",        true,  false, false, false},
  {": Any #send",    true,  false, false, false},
  {": C iso",        true,  false, false, false},
  {": C trn",        false, false, true,  false},
  {": (C iso | C trn)", true, false, true, false},
  {": #send*",       true,  true,  false, false},
  {": Any #send*",   true,  true,  false, false},
  {": #any*",        true,  true,  true,  true},
  {": C #any*",      true,  true,  true,  true},
  {": (C iso | C #send*)", true, true, false, false},
};

TEST_F(EphemeralTypeargsTest, TypeArgumentMatchesTheConstraintExactly)
{
  const char* args[] = {"C iso", "C iso^", "C trn", "C trn^"};

  for(const constraint_t& c : constraints)
  {
    const bool ok[] = {c.iso, c.iso_eph, c.trn, c.trn_eph};

    for(int i = 0; i < 4; i++)
    {
      std::string head = std::string("class C\n");
      std::string arg = args[i];
      std::string param = std::string("[A") + c.text + "]";
      std::string main = "actor Main\n  new create(env: Env) => ";

      // A field's type.
      check(head + "class G" + param + "\nclass H\n  var g: (G[" + arg +
        "] | None) = None\n" + main + "H\n", ok[i]);

      // A method's type argument.
      check(head + "primitive P\n  fun f" + param + "() => None\n" + main +
        "P.f[" + arg + "]()\n", ok[i]);

      // A default type argument. The compiler checks it where a type uses it.
      check(head + "class G[A" + c.text + " = " + arg + "]\nclass H\n"
        "  var g: (G | None) = None\n" + main + "H\n", ok[i]);

      // A provided trait.
      check(head + "trait T" + param + "\nclass H is T[" + arg + "]\n" + main +
        "H\n", ok[i]);

      // A type argument that an alias names.
      check(head + "type Al is " + arg + "\nprimitive P\n  fun f" + param +
        "() => None\n" + main + "P.f[Al]()\n", ok[i]);
    }
  }
}

// A set that has no iso and no trn has nothing for a ^ to change.
TEST_F(EphemeralTypeargsTest, SetWithoutIsoAndTrnRejectsEphemeral)
{
  for(const char* set : {"#read", "#share", "#alias"})
  {
    for(const char* arg : {"C iso^", "C trn^"})
      check(std::string("class C\nprimitive P\n  fun f[A: ") + set +
        "]() => None\nactor Main\n  new create(env: Env) => P.f[" + arg +
        "]()\n", false);
  }
}

// ref^ and the like are the same as ref.
TEST_F(EphemeralTypeargsTest, EphemeralOfOtherCapabilityIsAccepted)
{
  for(const char* arg : {"C ref^", "C val^", "C box^", "C tag^"})
    check(std::string("class C\nprimitive P\n  fun f[A]() => None\n"
      "actor Main\n  new create(env: Env) => P.f[") + arg + "]()\n", true);
}

TEST_F(EphemeralTypeargsTest, TupleHoldsAnEphemeralElement)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun plain[A]() => None\n"
    "  fun star[A: #any*]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.star[(C iso^, U8)]()\n"
    "    P.star[(U8, (C trn^, U8))]()\n"
    "    P.plain[(C iso, U8)]()\n"
    "    P.plain[(C iso^, U8)]()\n"
    "    P.plain[(U8, (C trn^, U8))]()\n"
    "    P.plain[(C iso^ | None)]()\n";

  TEST_ERRORS(src, outside, outside, outside);
}

// The type argument is a type parameter, which can be an iso^ if its own
// constraint accepts one.
TEST_F(EphemeralTypeargsTest, TypeParameterAsTypeArgument)
{
  const char* src =
    "primitive P\n"
    "  fun plain[A]() => None\n"
    "  fun star[A: #any*]() => None\n"
    "  fun ok1[A]() => plain[A]()\n"
    "  fun ok2[A]() => star[A^]()\n"
    "  fun ok3[A: #any*]() => star[A]()\n"
    "  fun ok4[A: #any*]() => plain[A!]()\n"
    "  fun ok5[A: #read]() => plain[A^]()\n"
    "  fun bad1[A]() => plain[A^]()\n"
    "  fun bad2[A: #any*]() => plain[A]()\n"
    "  fun bad3[A: #send*]() => plain[A]()\n"
    "  fun bad4[A: Any iso]() => plain[A^]()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS(src, outside, outside, outside, outside);
}

// The constraint of D is the type argument for A.
TEST_F(EphemeralTypeargsTest, ConstraintIsAnotherTypeParameter)
{
  const char* src =
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun h[A: #any*, B: A]() => None\n"
    "  fun ok1[A: Any #any]() => h[A, A]()\n"
    "  fun ok2[A: Any #any]() => h[A^, A^]()\n"
    "  fun ok3[A: #any*]() => h[(A | None), A]()\n"
    "  fun bad1[A: Any #any]() => h[A, A^]()\n"
    "  fun bad2[A: Any #any]() => h[A^, A]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.ok1[C iso]()\n"
    "    P.ok2[C iso]()\n"
    "    P.ok3[C iso^]()\n"
    "    P.h[(C iso^ | D iso^), C iso^]()\n"
    "    P.h[(C iso | D iso^), C iso^]()\n";

  TEST_ERRORS(src, outside, outside, outside);
}

// The compiler infers the type of the argument without its ^.
TEST_F(EphemeralTypeargsTest, InferredTypeArgumentHasNoEphemeral)
{
  const char* src =
    "class C\n"
    "class Box[A]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[C iso] = Box(recover iso C end)\n";

  TEST_COMPILE(src);
}

TEST_F(EphemeralTypeargsTest, BuiltinPointerTypes)
{
  const char* src =
    "use @f1[None](x: Pointer[S iso^])\n"
    "use @f2[NullablePointer[S iso^]]()\n"
    "use @f3[None](x: NullablePointer[S iso])\n"
    "struct S\n"
    "  var x: U8 = 0\n"
    "type Eph is S iso^\n"
    "interface Ok\n"
    "  fun a(): Array[String iso]\n"
    "  fun b(): Pointer[String iso]\n"
    "  fun c(): NullablePointer[S iso]\n"
    "interface Bad\n"
    "  fun a(): Array[String iso^]\n"
    "  fun b(): Pointer[String trn^]\n"
    "  fun c(): NullablePointer[S iso^]\n"
    "  fun d(): NullablePointer[Eph]\n"
    "  fun e(): Array[(U8, String iso^)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS(src, outside, outside, outside, outside, outside, outside,
    outside);
}

// The type argument is what a view gives for each type argument of A.
TEST_F(EphemeralTypeargsTest, ViewAsTypeArgument)
{
  struct { const char* params; const char* arg; bool ok;
    const char* error; } rows[] =
  {
    {"A: C iso", "A->C iso", true, nullptr},
    {"A: C iso", "A^->C iso", false, outside},
    {"A: C #any", "A^->C iso", false, tag_origin},
    {"A: C #read", "A^->C iso", true, nullptr},
    {"A: C #any", "ref->C iso^", false, outside},
    {"A: C #any", "box->C iso^", true, nullptr},
    {"A: C #any", "A->C ref", false, tag_origin},
    {"A: C #read", "A->C ref", true, nullptr},
  };

  for(const auto& row : rows)
  {
    check(std::string("class C\n"
      "class G[X]\n"
      "primitive P\n"
      "  fun g[X]() => None\n"
      "  fun f[") + row.params + "]() => g[" + row.arg + "]()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n", row.ok, row.error);
    check(std::string("class C\n"
      "class G[X]\n"
      "primitive P\n"
      "  fun f[") + row.params + "](x: G[" + row.arg + "]) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n", row.ok, row.error);
  }
}

// A parameter is a variable, and a variable can't hold an iso^ or a trn^.
TEST_F(EphemeralTypeargsTest, ParameterCantBeEphemeral)
{
  const char* bad = "illegal type for parameter";
  const char* src =
    "primitive P\n"
    "  fun ok1[A: #read](x: A^) => None\n"
    "  fun ok2[A: #any*](x: A!) => None\n"
    "  fun ok3[A](x: A) => None\n"
    "  fun bad1[A](x: A^) => None\n"
    "  fun bad2[A: Any iso](x: A^) => None\n"
    "  fun bad3[A: #send](x: (A^, U8)) => None\n"
    "  fun bad4[A: #any*](x: A) => None\n"
    "  fun bad5[A: Any #any](x: (A^ | None)) => None\n"
    "  fun bad6[A](x: {(A^): None} val) => None\n"
    "  fun bad7[A](x: @{(A^): None}) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS(src, bad, bad, bad, bad, bad, bad, bad);
}

// TODO(#7382): the condition only holds for a C tag, so a T^ is never an iso^
// after it. This and the program of ConditionOnTagKeepsIsoInParameter should
// compile.
TEST_F(EphemeralTypeargsTest, ConditionOnTagKeepsIsoInTypeArgument)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun g[X]() => None\n"
    "  fun f[T: C #send]() =>\n"
    "    iftype T <: C tag then g[T^]() end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS(src, outside);
}

TEST_F(EphemeralTypeargsTest, ConditionOnTagKeepsIsoInParameter)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[T: C #send]() =>\n"
    "    iftype T <: C tag then let l = {(y: T^) => None} end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS(src, "illegal type for parameter");
}

TEST_F(EphemeralTypeargsTest, ErrorsSayWhatToDo)
{
  const char* src =
    "class C\n"
    "class G[A]\n"
    "class Arr[A: Any #any]\n"
    "  fun init[B: (A & #alias)](b: B) => None\n"
    "class Fill[A: Any #any]\n"
    "  fun apply(a: Arr[A], b: A!) => a.init[A](consume b)\n"
    "interface I\n"
    "  fun b(): G[C iso^]\n"
    "  fun c(): Array[C iso^]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint", NULL};
  const char* init[] = {"argument: A #any", "constraint: (A #any & #alias)",
    "is not a subtype of A #any", "is not a subtype of every element of",
    "A #any can be iso or trn, and #alias doesn't allow that", NULL};
  const char* generic[] = {"argument: C iso^", "constraint: #any",
    "C iso^ is ephemeral, and the type parameter doesn't allow iso^",
    "remove the ^, or give the type parameter a constraint with #any*", NULL};
  const char* builtin[] = {
    "C iso^ is ephemeral, and the type parameter doesn't allow iso^",
    "remove the ^", NULL};
  const char** frames[] = {generic, builtin, init, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));

  TearDown();
  SetUp();
  const char* param_src =
    "primitive P\n"
    "  fun a[A](x: A^) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  const char* param_errs[] = {"illegal type for parameter", NULL};
  const char* param[] = {"If it has a ^, remove that", NULL};
  const char** param_frames[] = {param, NULL};
  DO(test_expected_error_frames(param_src, "verify", param_errs,
    param_frames));
}

// A capability on an alias replaces the capability and the modifier that the
// type has, so Al[X] iso and Id[X] iso are an iso for each X. If the body had
// one type and the caller another, each of these would give a tag as an iso, or
// two references to one iso.
TEST_F(EphemeralTypeargsTest, CapabilityOnAnAliasReplacesTheModifier)
{
  const char* prelude =
    "class C\n"
    "class Sink\n"
    "  fun ref apply(c: C iso) => None\n"
    "type Id[X: #any*] is X\n"
    "type Al[X: #any*] is X!\n"
    "type Iso[X: #any*] is Id[X] iso\n"
    "type View[X: #any*] is ref->Iso[X]\n";

  const struct
  {
    const char* body;
    const char* call;
    const char* error;
  } tests[] = {
    {"fun f[X: C #any*](x: Al[X] iso): C iso^ => consume x",
      "P.f[C iso](t)", "argument not assignable to parameter"},
    {"fun f[X: C #any*](x: Al[X] iso): C iso^ => consume x",
      "P.f[C iso](consume i)", NULL},
    {"fun f[X: C #any*](x: Al[X] iso): C iso^ => consume x",
      "P.f[C iso^](consume i)", NULL},
    {"fun f[X: C #any*](x: Al[X] trn): C trn^ => consume x",
      "P.f[C trn](t)", "argument not assignable to parameter"},
    {"fun f[X: C #send*](x: Al[X] iso): C iso^ => consume x",
      "P.f[C iso](t)", "argument not assignable to parameter"},
    {"fun f[X: C #any*](x: Iso[X], k: {ref(Iso[X]!)}) => (k(x), k(x))",
      "P.f[C iso^](consume i, Sink)", "argument not assignable to parameter"},
    {"fun f[X: C #any*](x: View[X], k: {ref(View[X]!)}) => (k(x), k(x))",
      "P.f[C iso^](consume i, Sink)", "argument not assignable to parameter"},
    {"fun f[X: C #any*](m: {(): Iso[X]^}, k: {ref(Iso[X]!)}) =>\n"
      "    let x: Iso[X] = m()\n"
      "    (k(x), k(x))",
      "P.f[C iso^]({(): C iso^ => recover C end}, Sink)",
      "argument not assignable to parameter"},
    {"fun g[A: C #any](m: {(): A^}, k: {ref(A!)}) => k(m())\n"
      "  fun f[X: C #any*](m: {(): Iso[X]^}, k: {ref(Iso[X]!)}) =>\n"
      "    g[Iso[X]](m, k)",
      "P.f[C iso^]({(): C iso^ => recover C end}, Sink)",
      "argument not assignable to parameter"}
  };

  for(const auto& test : tests)
  {
    TearDown();
    SetUp();
    std::string src = std::string(prelude) +
      "primitive P\n"
      "  " + test.body + "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let i: C iso = recover C end\n"
      "    let t: C tag = C\n"
      "    " + test.call + "\n";
    SCOPED_TRACE(src);

    if(test.error == NULL)
      TEST_COMPILE(src.c_str());
    else
    {
      const char* errs[] = {test.error, NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

// If the constraints allowed an iso^, each of these would give two references
// to one iso.
TEST_F(EphemeralTypeargsTest, BodyCantDuplicateAnEphemeral)
{
  // The body is checked with A! as a tag. For an iso^, A! is an iso.
  const char* cell =
    "class C\n"
    "class Cell[A: Any #any]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "  fun get(): this->A! => a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cell = Cell[C iso^](recover iso C end)\n"
    "    let x: C iso = cell.get()\n"
    "    let y: C iso = cell.get()\n";

  TEST_ERRORS(cell, outside);

  TearDown();
  SetUp();

  // The same class with #any* stores an A!, so get() returns an A!!.
  const char* star =
    "class C\n"
    "class Cell[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun get(): this->A! => a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cell = Cell[C iso^](recover iso C end)\n"
    "    let x: C iso = cell.get()\n";

  TEST_ERRORS(star, "right side must be a subtype of left side");
}

TEST_F(EphemeralTypeargsTest, IftypeConditionIsExact)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A: C #any*](): U8 =>\n"
    "    iftype A <: C iso^ then 1\n"
    "    elseif A <: C iso then 2\n"
    "    elseif A <: C trn^ then 3\n"
    "    elseif A <: C trn then 4\n"
    "    else 5 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C iso^]()\n"
    "    P.f[C iso]()\n"
    "    P.f[C trn^]()\n"
    "    P.f[C trn]()\n"
    "    P.f[C val]()\n";

  TEST_COMPILE(src);
}

// After the condition, A fits what the condition names.
TEST_F(EphemeralTypeargsTest, IftypeNarrowsToWhatItNames)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun plain[A: C iso]() => None\n"
    "  fun star[A: C #send*]() => None\n"
    "  fun ok1[A: C #any*]() => iftype A <: C iso then plain[A]() end\n"
    "  fun ok2[A: C #any*]() => iftype A <: C iso^ then star[A]() end\n"
    "  fun bad[A: C #any*]() => iftype A <: C iso^ then plain[A]() end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.ok1[C iso]()\n"
    "    P.ok2[C iso^]()\n";

  TEST_ERRORS(src, outside);
}

// A capability set doesn't say what a value's type is, so these behave as a
// type parameter without a constraint does.
TEST_F(EphemeralTypeargsTest, MatchOnTypeParameterWithOnlyACapabilitySet)
{
  for(const char* c : {"A", "A: #any", "A: #send", "A: #any*", "A: #send*",
    "B: #any*, A: (B & #alias)"})
  {
    std::string src = std::string("class val C\n"
      "primitive P\n"
      "  fun f[") + c + "](x: (A! | None)): U8 =>\n"
      "    match x\n"
      "    | let c: C => 1\n"
      "    else 2 end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // A member that is only a set makes a union one that allows any type. A type
  // parameter as the pattern works in the same way, and so does the A of an
  // `(A^ | None)`. An alias in the constraint makes no difference.
  for(const char* fun : {
    "fun f[A: (#share | C ref)](x: (A! | None)): U8 =>\n"
      "    match x | let c: C => 1 else 2 end\n",
    "fun f[A: #read](x: (C | None)): U8 =>\n"
      "    match x | let c: A => 1 else 2 end\n",
    "fun f[A: #send](g: {(): (A^ | None)}): U8 =>\n"
      "    match g() | let a: A => 1 else 2 end\n",
    "fun f[B: #any, A: (B & #send)](g: {(): (A^ | None)}): U8 =>\n"
      "    match g() | let a: A => 1 else 2 end\n",
    "fun f[B: #any, A: (Id[B] & #send)](g: {(): (A^ | None)}): U8 =>\n"
      "    match g() | let a: A => 1 else 2 end\n",
    "fun f[B, A: Id[B]](g: {(): (A^ | None)}): U8 =>\n"
      "    match g() | let a: A => 1 else 2 end\n",
    "fun f[A: (#any | C val)](g: {(): (A^ | None)}): U8 =>\n"
      "    match g() | let a: A => 1 else 2 end\n"})
  {
    std::string src = std::string("class val C\n"
      "type Id[X: #any] is X\n"
      "primitive P\n"
      "  ") + fun +
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  TearDown();
  SetUp();

  const char* named =
    "class val C\n"
    "primitive P\n"
    "  fun f[A: Any #any](x: (A! | None)): U8 =>\n"
    "    match x\n"
    "    | let c: C => 1\n"
    "    else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS(named, "this capture violates capabilities, because the match "
    "would need to differentiate by capability at runtime instead of matching "
    "on type alone");
}

// `(A & #alias)` accepts what fits both.
TEST_F(EphemeralTypeargsTest, CapabilitySetInAnIntersection)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A: #any*, B: (A & #alias)]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C, C]()\n"
    "    P.f[C val, C val]()\n"
    "    P.f[(C | None), C]()\n"
    "    P.f[C iso, C iso]()\n"
    "    P.f[C iso^, C iso^]()\n"
    "    P.f[C val, C ref]()\n";

  TEST_ERRORS(src, outside, outside, outside);
}
