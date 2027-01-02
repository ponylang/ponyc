#include <gtest/gtest.h>
#include <platform.h>

#include <type/guard.h>
#include <type/isect.h>
#include <type/reify.h>
#include <type/typealias.h>

#include "util.h"

#include <map>
#include <set>
#include <string>


// Every member of an intersection type must be a trait or an interface. Members
// that are written as traits or interfaces get the capability that they have
// together. In an alias's definition, they all must have the same one.

#define DEFS \
  "trait T1\n" \
  "  fun box a(): U64 => 1\n" \
  "trait T2\n" \
  "  fun box b(): U64 => 2\n" \
  "trait T3\n" \
  "  fun box c(): U64 => 3\n" \
  "class C is (T1 & T2)\n" \
  "class D is T1\n" \
  "class G[A: Any #any*]\n"

#define MAIN \
  "actor Main\n" \
  "  new create(env: Env) => None\n"

// A class with the members `members`, in a program with DEFS.
#define IN_CLASS(members) DEFS "class X\n" members MAIN

// Each of these can follow another in one test: they start a new compile.
#define VALID(src) \
  { TearDown(); \
    SetUp(); \
    DO(test_compile(src, "verify")); }

#define INVALID(src, err) \
  { TearDown(); \
    SetUp(); \
    const char* errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define INVALID_TWICE(src, err) \
  { TearDown(); \
    SetUp(); \
    const char* errs[] = {err, err, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define KIND(type, kind) \
  type " is " kind ", so it can't be a member of an intersection type: only " \
  "traits and interfaces can"

#define CAPS(first, second) \
  first " and " second " can't be members of the same intersection type: " \
  "every member must have the same capability and ephemerality"

#define NO_CAP(first, second) \
  first " and " second " can't be members of the same intersection type: no " \
  "value has both capabilities"

class IsectTest : public PassTest
{};


// Aliases with a default type argument that puts a `^`, a `!` or both on a type
// that can have one already.
#define MODIFIERS(any) \
  "type Id[A: " any "] is A\n" \
  "type Consumed[A: " any ", B: " any " = A^] is B\n" \
  "type Aliased[A: " any ", B: " any " = A!] is B\n" \
  "type AliasedConsumed[A: " any ", B: " any " = A!, Z: " any " = B^] is Z\n" \
  "type ConsumedAliased[A: " any ", B: " any " = A^, Z: " any " = B!] is Z\n"

TEST_F(IsectTest, CapabilitiesDifferBehindADefaultTypeArgument)
{
  const struct
  {
    const char* type;
    const char* err;
  } cases[] = {
    {"Consumed[Id[(T1 iso & T2 ref)]^]", NO_CAP("T1 iso^", "T2 ref^")},
    {"Consumed[Id[(T1 iso & T2 ref)]!]", CAPS("T1 iso!", "T2 ref^")},
    {"Aliased[Id[(T1 iso & T2 ref)]^]", NO_CAP("T1 iso", "T2 ref")},
    {"Aliased[Id[(T1 iso & T2 ref)]!]", CAPS("T1 iso!", "T2 ref")},
    {"AliasedConsumed[Id[(T1 iso & T2 ref)]^]", NO_CAP("T1 iso^", "T2 ref^")},
    {"ConsumedAliased[Id[(T1 iso & T2 ref)]^]", NO_CAP("T1 iso", "T2 ref")},
    {"Consumed[Id[((T1 iso & T2 ref) | None)]^]",
      NO_CAP("T1 iso^", "T2 ref^")}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.type);
    std::string src = std::string(DEFS MODIFIERS("Any #any*")
      "class User\n"
      "  fun f(x: ") + c.type + ") => None\n" MAIN;
    INVALID(src.c_str(), c.err);
  }

  // An iso^ isn't an #any, and the default type argument's intersection also
  // has mismatched capabilities.
  {
    TearDown();
    SetUp();
    const char* errs[] = {
      "type argument is outside its constraint",
      NO_CAP("T1 iso^", "T2 ref^"), NULL};
    DO(test_expected_errors(DEFS MODIFIERS("Any #any")
      "class User\n"
      "  fun f(x: Consumed[Id[(T1 iso & T2 ref)]^]) => None\n" MAIN,
      "verify", errs));
  }

  // The right side of a condition is a tuple behind the alias.
  INVALID(DEFS MODIFIERS("Any #any*")
    "class User[A: Any #any, B: Any #any]\n"
    "  fun f() =>\n"
    "    iftype (A, B) <: Consumed[Id[((T1 iso & T2 ref), T2 ref)]^]\n"
    "    then None else None end\n" MAIN,
    "type parameter constraint has no valid capability");
}

TEST_F(IsectTest, CapabilitiesAreTheSameBehindADefaultTypeArgument)
{
  for(const char* type : {"Consumed[Id[(T1 iso & T2 iso)]!]",
    "Aliased[Id[(T1 iso & T2 iso)]^]", "Aliased[Id[(T1 iso & T2 iso)]!]",
    "AliasedConsumed[Id[(T1 iso & T2 iso)]!]",
    "ConsumedAliased[Id[(T1 iso & T2 iso)]^]"})
  {
    SCOPED_TRACE(type);
    std::string src = std::string(DEFS MODIFIERS("Any #any*")
      "class User\n"
      "  fun f(x: ") + type + ") => None\n" MAIN;
    VALID(src.c_str());
  }
}

TEST_F(IsectTest, CapabilitiesDifferUnderRepeatedAliases)
{
  // No value has the type that Drop gets, but Drop doesn't use it.
  std::string src = DEFS MODIFIERS("Any #any*")
    "type Drop[A: Any #any*] is U64\n"
    "type P0[A: Any #any*] is (A, A)\n";

  for(int i = 1; i <= 26; i++)
  {
    std::string p = "P" + std::to_string(i - 1) + "[A]";
    src += "type P" + std::to_string(i) + "[A: Any #any*] is (" + p + ", " + p +
      ")\n";
  }

  VALID((src + "class User\n"
    "  fun f(x: Drop[P26[(T1 iso & T2 ref)]^]) => None\n" MAIN).c_str());
}

TEST_F(IsectTest, TraitsWithOneCapability)
{
  VALID(IN_CLASS("  fun f(x: (T1 ref & T2 ref)) => None\n"));
  VALID(IN_CLASS("  fun f(x: ((T1 val & T2 val) & Any val)) => None\n"));
  VALID(IN_CLASS("  fun f(): (T1 iso^ & T2 iso^) => recover C end\n"));
}


TEST_F(IsectTest, ForbiddenMembers)
{
  INVALID(IN_CLASS("  fun f(x: (C box & T1 box)) => None\n"),
    KIND("C box", "a class"));
  INVALID(IN_CLASS("  fun f(x: (T1 val & U8)) => None\n"),
    KIND("U8 val", "a primitive"));
  INVALID(IN_CLASS("  fun f(x: (Main & T1 tag)) => None\n"),
    KIND("Main tag", "an actor"));
  INVALID(IN_CLASS("  fun f(x: ((U8, U8) & Any val)) => None\n"),
    KIND("(U8 val, U8 val)", "a tuple type"));
  INVALID(IN_CLASS("  fun f(x: ((T1 box | T2 box) & Any box)) => None\n"),
    KIND("(T1 box | T2 box)", "a union type"));
}


// The intersection type from each issue that needed one to go wrong.
TEST_F(IsectTest, TypesFromIssues)
{
  #define TYPE(type) IN_CLASS("  fun f(x: " type ") => None\n")

  // ponylang/ponyc#4125
  INVALID(TYPE("((USize, USize) & C)"),
    KIND("(USize val, USize val)", "a tuple type"));
  // ponylang/ponyc#6895 and ponylang/ponyc#7705
  INVALID(TYPE("(T1 ref & T2 val)"), NO_CAP("T1 ref", "T2 val"));
  // ponylang/ponyc#7071
  INVALID(TYPE("((U8, T1 val) & (U8, T2 val))"),
    KIND("(U8 val, T1 val)", "a tuple type"));
  // ponylang/ponyc#7079
  INVALID(TYPE("(U32 & Any val)"), KIND("U32 val", "a primitive"));
  // ponylang/ponyc#7095
  INVALID(TYPE("G[(C & D)]"), KIND("C ref", "a class"));
  // ponylang/ponyc#7536
  INVALID(TYPE("(C box & T1 box)"), KIND("C box", "a class"));
  // ponylang/ponyc#7625
  INVALID(TYPE("((USize, USize) & Any val)"),
    KIND("(USize val, USize val)", "a tuple type"));
  // ponylang/ponyc#7631
  VALID(TYPE("(T1 tag & Any val)"));
  // ponylang/ponyc#7676
  INVALID(TYPE("(((C iso, C iso) | (D iso, D iso)) & Any iso)"),
    KIND("((C iso, C iso) | (D iso, D iso))", "a union type"));
}


TEST_F(IsectTest, TypeParameterMember)
{
  INVALID(IN_CLASS("  fun f[T: T1 box](x: (T & T2 box)) => None\n"),
    KIND("T box", "a type parameter"));
}


TEST_F(IsectTest, DifferentCapabilities)
{
  const char* caps[] = {"iso^", "iso", "trn^", "trn", "ref", "val", "box",
    "tag"};

  // What a value with both capabilities has.
  const std::map<std::pair<std::string, std::string>, std::string> both = {
    {{"iso", "tag"}, "iso"}, {{"trn", "box"}, "trn"}, {{"trn", "tag"}, "trn"},
    {{"ref", "box"}, "ref"}, {{"ref", "tag"}, "ref"}, {{"val", "box"}, "val"},
    {{"val", "tag"}, "val"}, {{"box", "tag"}, "box"}};

  for(std::string a : caps)
  {
    for(std::string b : caps)
    {
      SCOPED_TRACE(a + " & " + b);
      auto found = both.find({a, b});

      if(found == both.end())
        found = both.find({b, a});

      std::string t1 = "T1 " + a;
      std::string t2 = "T2 " + b;
      std::string isect = "(" + t1 + " & " + t2 + ")";

      if((a == b) || (found != both.end()))
      {
        // An invariant type argument shows that the types are the same.
        std::string cap = (a == b) ? a : found->second;
        std::string merged = "(T1 " + cap + " & T2 " + cap + ")";
        std::string src = std::string(DEFS "class X\n"
          "  fun f(x: G[") + isect + "]): G[" + merged + "] => x\n" MAIN;
        VALID(src.c_str());
      } else {
        std::string src = std::string(DEFS "class X\n"
          "  fun f(x: G[") + isect + "]) => None\n" MAIN;
        // The capabilities alone can go together.
        std::string a_cap = a.substr(0, 3);
        std::string b_cap = b.substr(0, 3);
        bool only_eph = (a_cap == b_cap) || (both.count({a_cap, b_cap}) > 0) ||
          (both.count({b_cap, a_cap}) > 0);
        std::string err = t1 + " and " + t2 + " can't be members of the same "
          "intersection type: " + (only_eph ? "every member must have the same "
          "capability and ephemerality" : "no value has both capabilities");
        INVALID(src.c_str(), err.c_str());
      }
    }
  }

  VALID(IN_CLASS("  fun f(x: G[(T1 tag & T2 box & T3 val)]):\n"
    "    G[(T1 val & T2 val & T3 val)] => x\n"));
  VALID(IN_CLASS("  fun f(x: G[((T1 ref & T2 box) & T3 tag)]):\n"
    "    G[(T1 ref & T2 ref & T3 ref)] => x\n"));
  INVALID(IN_CLASS("  fun f(x: (T1 box & T2 ref & T3 val)) => None\n"),
    NO_CAP("T2 ref", "T3 val"));

  INVALID(IN_CLASS("  fun f(x: (T1 val & (T2 tag & (T3 box & T1 ref)))) =>\n"
    "    None\n"),
    NO_CAP("T1 val", "T1 ref"));
  INVALID(IN_CLASS("  fun f(x: (this->T3 ref & T1 ref & T2 val)) => None\n"),
    NO_CAP("T1 ref", "T2 val"));

  // An alias as a member has to have the same capability. The order of the
  // members makes no difference.
  for(const char* type : {"(T1 val & T2 box & M)", "(M & T1 val & T2 box)",
    "(M & (T1 val & T2 box))", "(T1 val & M & T2 box)",
    "((T1 val & T2 box) & M)"})
  {
    SCOPED_TRACE(type);
    std::string src = std::string("type M is T3 val\n" DEFS "class X\n"
      "  fun f(x: ") + type + ") => None\n" MAIN;
    TearDown();
    SetUp();
    const char* errs[] = {"every member must have the same capability and "
      "ephemerality", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
  INVALID(IN_CLASS("  fun f(x: (T1 val & (T2 box & T3 ref))) => None\n"),
    NO_CAP("T1 val", "T3 ref"));
  INVALID(IN_CLASS("  fun f(x: ((T1 ref & T2 val) & T3 tag)) => None\n"),
    NO_CAP("T1 ref", "T2 val"));
}

// In different places, and in types that are compared before type checking.
TEST_F(IsectTest, DifferentCapabilitiesInAProgram)
{
  const char* decls[] =
  {
    "class X\n  let x: (T1 ref & T2 box)\n"
    "  new create(x': (T1 ref & T2 ref)) => x = x'\n",
    "class X\n  fun f(x: ((T1 ref & T2 box) | None)):\n"
    "    ((T1 ref & T2 ref) | None) => x\n",
    "class X\n  fun f(x: ((T1 ref & T2 box), U8)):\n"
    "    ((T1 ref & T2 ref), U8) => x\n",
    "class X\n  fun f(x: {((T1 ref & T2 box)): U8} val):\n"
    "    {((T1 ref & T2 ref)): U8} val => x\n",
    "class X\n  fun f(x: (T1 ref & T2 ref)): U64 =>\n"
    "    let y: (T1 ref & T2 box) = x\n    y.a() + y.b()\n",
    "class X\n  fun f(x: (T1 box | None)): U64 =>\n"
    "    match x\n    | let y: (T1 box & T2 tag) => y.b()\n"
    "    else 0 end\n",
    "class X\n  fun f(x: T1 box): (T1 box & T2 box) ? =>\n"
    "    x as (T1 box & T2 tag)\n",

    // The guards of inherited methods.
    "interface I\n  fun g(): (T1 ref & T2 ref)\n"
    "trait Tr[A]\n  fun m(): U8 => 1\n  fun m(): U8 iftype A <: I ref => 2\n"
    "class Y\n  fun g(): (T1 ref & T2 box) => g()\n"
    "class X is Tr[Y ref]\n",

    // Two traits provide the same method.
    "trait Ta\n  fun g(): (T1 ref & T2 ref)\n"
    "trait Tb\n  fun g(): (T2 tag & T1 ref)\n"
    "trait X is (Ta & Tb)\n",
    "trait Tg[A]\n  fun g(x: A): None\n"
    "trait Ta is Tg[(T1 ref & T2 box)]\n"
    "trait Tb is Tg[(T1 ref & T2 ref)]\n"
    "trait X is (Ta & Tb)\n",

    // A constraint reads the methods, also through an alias.
    "interface I\n  fun g(): (T1 ref & T2 ref)\n"
    "class Need[A: I ref]\n"
    "type N is Need[Y ref]\n"
    "class Y\n  fun g(): (T1 ref & T2 box) => g()\n"
    "class X\n  fun f(x: N) => None\n",

    // A copy of an iftype's condition, and of a guard.
    "class X\n  fun h(x: Array[(T1 ref & T2 ref)]) => None\n"
    "  fun f[A](x: A) =>\n"
    "    iftype A <: Array[(T1 ref & T2 box)] ref then h(x) end\n",
    "class X\n  fun h(x: Array[(T1 ref & T2 ref)]) => None\n"
    "  fun f[A](x: A) iftype A <: Array[(T1 ref & T2 box)] ref => h(x)\n"
    "  fun f[A](x: A) => None\n",

    // A type argument of an alias, and its copy in a default.
    "type Same[A: Any #any, B: Any #any = A] is B\n"
    "class X\n  fun f(x: Same[(T1 ref & T2 box)]): (T1 ref & T2 ref) => x\n",

    // An alias of a lambda type.
    "type L is {((T1 ref & T2 box)): U8} val\n"
    "class X\n  fun f(x: L): {((T1 ref & T2 ref)): U8} val => x\n"
  };

  for(std::string decl : decls)
  {
    // The passes go through the types in the order of the program.
    VALID((std::string(DEFS) + decl + MAIN).c_str());
    VALID((decl + MAIN DEFS).c_str());
  }
}

// A viewpoint comes before the capabilities that the members have together.
TEST_F(IsectTest, DifferentCapabilitiesInAViewpoint)
{
#define VIEW_ALIASES \
  "type Nothing is None\n" \
  "type Pair is (T1 ref & T2 val)\n" \
  "type Id[A: Any #any] is A\n" \
  "type Seen[A: Any #any] is box->A\n" \
  "type SeenDefault[A: Any #any, B: Any #any = box->A] is B\n" \
  "type Same is (T1 val & T3 val)\n"

#define VIEWED(type) VIEW_ALIASES DEFS \
  "class X\n  fun f(x: " type ") => None\n" MAIN

  VALID(DEFS "class X\n  fun f(x: G[box->(T1 ref & T2 val)]):\n"
    "    G[(T1 val & T2 val)] => x\n" MAIN);
  VALID(VIEWED("box->((T1 ref & T2 val) | None)"));
  VALID(VIEWED("box->((T1 ref & T2 val) | Nothing)"));
  VALID(VIEWED("G[box->((T1 ref & T2 val), U8)]"));
  VALID(VIEWED("val->box->(T1 ref & T2 val)"));
  VALID(VIEWED("(T3 val & box->(T1 iso & T2 ref))"));
  INVALID(VIEWED("ref->(T1 ref & T2 val)"), NO_CAP("T1 ref", "T2 val"));

  // The viewpoint makes the ref an iso^ and the box a val.
  for(std::string type : {"(T1 ref & T2 box)", "((T1 ref & T2 box) | None)",
    "((T1 ref & T2 box), U8)"})
  {
    SCOPED_TRACE(type);
    INVALID((DEFS "class X\n"
      "  fun f[A: C iso](x: G[A^->" + type + "]) => None\n" MAIN).c_str(),
      NO_CAP("T1 iso^", "T2 val"));
  }

  // An alias gives the intersection. In a type argument, the capabilities have
  // to go together before the viewpoint.
  INVALID(VIEWED("box->Id[(T1 ref & T2 val)]"), CAPS("T1 box", "T2 val"));
  INVALID(VIEWED("Seen[(T1 ref & T2 val)]"), CAPS("T1 box", "T2 val"));
  INVALID(VIEWED("(T3 val & box->Id[(T1 iso & T2 ref)])"),
    CAPS("T3 val", "T1 tag"));
  INVALID(VIEWED("box->Pair"), CAPS("T1 box", "T2 val"));
  INVALID(VIEWED("SeenDefault[(T1 ref & T2 val)]"), CAPS("T1 box", "T2 val"));

  VALID(VIEWED("Id[((T1 ref & T2 box) & T3 tag)]"));
  VALID(VIEWED("Id[(T3 tag & (T1 ref & T2 box))]"));

  // An alias beside the intersection doesn't matter.
  VALID(VIEWED("box->((T1 ref & T2 val) | Same)"));
  VALID(VIEWED("G[box->((T1 ref & T2 val), Same)]"));
  VALID(VIEWED("box->((T1 ref & T2 val) | Nothing | Nothing)"));
  VALID(VIEWED("G[box->((T1 ref & T2 val) | (T2 ref & T3 val))]"));
  INVALID(VIEWED("box->(Id[(T1 ref & T2 val)] & T3 val)"),
    CAPS("T1 box", "T2 val"));
  INVALID(VIEWED("box->((T1 ref & T2 val) | Pair)"), CAPS("T1 box", "T2 val"));
  INVALID(VIEWED("box->((T1 ref & T2 val) & Id[(T1 iso & T2 ref)])"),
    CAPS("T1 box", "T2 val"));

  // A recursive alias keeps the viewpoint in a type argument as written, until
  // something opens it.
  VALID("type Rec is (None | Array[Rec])\n" DEFS "class X\n"
    "  fun f(x: G[box->(Rec | (T1 ref & T2 val))]):\n"
    "    G[box->(Rec | (T1 val & T2 val))] => x\n" MAIN);
  VALID("type Rec is (None | Array[Rec])\n" DEFS "class X\n"
    "  fun f(x: G[ref->((T1 ref & T2 box) | Rec)]) => None\n" MAIN);

  // A lambda type that names a type parameter keeps the viewpoint as written.
  VALID(VIEW_ALIASES DEFS "class X\n"
    "  fun f[A: Any #any](x: {(box->(T1 ref & T2 val), A)} val) => None\n"
    MAIN);
#undef VIEWED
#undef VIEW_ALIASES
}

// In a constraint, the capabilities stay as they are. No type argument is both
// a ref and a box.
TEST_F(IsectTest, DifferentCapabilitiesInAConstraint)
{
  INVALID(IN_CLASS("  fun f(x: Y[C ref]) => None\n")
    "class Y[A: ((T1 ref & T2 box) | U8)]\n",
    "type argument is outside its constraint");
  VALID(IN_CLASS("  fun f(x: Y[C ref]) => None\n")
    "class Y[A: ((T1 ref & T2 ref) | U8)]\n");
  INVALID(DEFS "class X[A: (T1 ref & T2 box)]\n" MAIN,
    "type parameter constraint has no valid capability");

  // So does one in a type argument of an alias that is the constraint. Only the
  // T3 val can be a type argument of Y, and `B` is a val, whether the first
  // constraint names it or not. If Y took a `(T1 ref & T2 ref)`, `f` could give
  // another actor an object that `H` can change.
  const char* defs = DEFS
    "type Id[A: Any #any] is A\n"
    "interface Mk[A: Any #any]\n  fun ref apply(): A\n"
    "class M[A: Any #any]\n  fun ref apply(): A => apply()\n";
  const char* body = "]\n  fun f(h: H): Any val => h()\n" MAIN;
  const struct
  {
    const char* params;
    const char* good;
    const char* bad;
  } orders[] = {
    {"H: Mk[B] ref, B: Id[((T1 ref & T2 box) | T3 val)]",
      "M[T3 val] ref, T3 val", "M[(T1 ref & T2 ref)] ref, (T1 ref & T2 ref)"},
    {"B: Id[((T1 ref & T2 box) | T3 val)], H: Mk[B] ref",
      "T3 val, M[T3 val] ref", "(T1 ref & T2 ref), M[(T1 ref & T2 ref)] ref"}};

  for(auto& o : orders)
  {
    SCOPED_TRACE(o.params);
    std::string y = std::string(defs) + "class Y[" + o.params + body +
      "class Z\n  fun f(y: Y[";
    VALID((y + o.good + "]) => None\n").c_str());
    INVALID((y + o.bad + "]) => None\n").c_str(),
      "type argument is outside its constraint");
  }
}

// An alias can be a constraint too, where the capabilities stay as they are.
TEST_F(IsectTest, DifferentCapabilitiesInAnAlias)
{
  // The `!` in the default comes after the check of the type argument.
  INVALID(DEFS
    "type Aliased[A: Any #any, B: Any #any = A!] is B\n"
    "class X\n  fun f(x: Aliased[(T1 iso & T2 ref)]) => None\n" MAIN,
    CAPS("T1 iso!", "T2 ref"));
  INVALID(DEFS
    "type Aliased[A: Any #any, B: Any #any = A!] is B\n"
    "class X\n  fun f(x: Aliased[(T2 ref & T1 iso)]) => None\n" MAIN,
    CAPS("T2 ref", "T1 iso!"));

  const char* alias = "type Pair is (T1 ref & T2 box)\n";
  const char* user = "class X\n  fun f(x: Pair) => None\n" MAIN;
  const char* constraint = "class X[A: Pair]\n" MAIN;

  for(bool first : {false, true})
  {
    std::string defs = first ? std::string(alias) + DEFS :
      std::string(DEFS) + alias;
    INVALID((defs + user).c_str(), CAPS("T1 ref", "T2 box"));
    INVALID((defs + constraint).c_str(),
      "type parameter constraint has no valid capability");
  }
}


// `^` on a ref, val, box or tag gives the same type.
TEST_F(IsectTest, DifferentEphemerality)
{
  // iso! is a tag.
  VALID(IN_CLASS("  fun f(x: (T1 iso! & T2 tag)) => None\n"));
  VALID(IN_CLASS("  fun f(x: (T1 iso! & T2 iso)) => None\n"));
  INVALID(IN_CLASS("  fun f(): (T1 iso^ & T2 iso) => recover C end\n"),
    CAPS("T1 iso^", "T2 iso"));
  INVALID(IN_CLASS("  fun f(): (T1 trn^ & T2 trn) => recover C end\n"),
    CAPS("T1 trn^", "T2 trn"));
  VALID(IN_CLASS("  fun f(x: G[(T1 ref^ & T2 ref)]) => None\n"));
  VALID(IN_CLASS("  fun f(x: G[(T1 val^ & T2 val)]) => None\n"));
  VALID(IN_CLASS("  fun f(x: G[(T1 box^ & T2 box)]) => None\n"));
  VALID(IN_CLASS("  fun f(x: G[(T1 tag^ & T2 tag)]) => None\n"));

  // An iso viewpoint makes iso^ iso^, and makes iso a tag.
  VALID(IN_CLASS(
    "  fun f[T: C iso](x: G[(T->T1 iso^ & T2 iso^)]) => None\n"));
  INVALID(IN_CLASS(
    "  fun f[T: C iso](x: G[(T->T1 iso & T->T2 iso^)]) => None\n"),
    CAPS("T1 iso", "T2 iso^"));
}


TEST_F(IsectTest, ViewpointGivesOneCapability)
{
  VALID(IN_CLASS("  fun f(x: val->(T1 ref & T2 box)) => None\n"));
  VALID(IN_CLASS("  fun f(x: (this->T1 ref & this->T2 ref)) => None\n"));
  VALID(IN_CLASS(
    "  fun f[T: Con #read](x: (T->T1 ref & T->T2 ref)) => None\n"));
}


TEST_F(IsectTest, ViewpointGivesDifferentCapabilities)
{
  INVALID(IN_CLASS("  fun f[T: Con #read](x: (T->C ref & T->T1 ref)) => None\n"),
    KIND("T #read->C ref", "a class"));
  INVALID(IN_CLASS("  fun f[T: Con #read](x: (T->T1 ref & T2 ref)) => None\n"),
    CAPS("T #read->T1 ref", "T2 ref"));
  INVALID(IN_CLASS("  fun f(x: val->(U8 & T1 val)) => None\n"),
    KIND("U8 val", "a primitive"));
}


TEST_F(IsectTest, ViewpointThatCanBeTag)
{
  INVALID(IN_CLASS(
    "  fun f[T: Con #any](x: (T->T1 ref & T2 ref)) => None\n"),
    "T #any can't be a viewpoint, because it can be a tag, and nothing can be "
    "read through a tag");
}


TEST_F(IsectTest, InsideATypeArgument)
{
  INVALID(IN_CLASS("  fun f(x: G[(T1 ref & T2 val)]) => None\n"),
    NO_CAP("T1 ref", "T2 val"));
  INVALID(IN_CLASS(
    "  fun g[T: Any #alias]() => None\n"
    "  fun f() => g[(T1 ref & T2 val)]()\n"),
    NO_CAP("T1 ref", "T2 val"));
  INVALID(DEFS "class X[T: Any #any = (T1 ref & T2 val)]\n" MAIN,
    NO_CAP("T1 ref", "T2 val"));
}


TEST_F(IsectTest, InAnExpression)
{
  INVALID(IN_CLASS("  fun f(x: Any box) ? => x as (C box & T1 box)\n"),
    KIND("C box", "a class"));
  INVALID(IN_CLASS(
    "  fun f(x: Any box) =>\n"
    "    match x\n"
    "    | let y: (C box & T1 box) => None\n"
    "    end\n"),
    KIND("C box", "a class"));
}


TEST_F(IsectTest, InALambdaType)
{
  VALID(IN_CLASS("  fun f(x: {((T1 ref & T2 box))} val) => None\n"));
}


TEST_F(IsectTest, AliasIsCheckedWhereItIsUsed)
{
  VALID(DEFS "type P is (T1 ref & T2 val)\n" MAIN);
  VALID(DEFS
    "type P is (T1 ref & T2 box)\n"
    "class X\n"
    "  fun f(x: val->P) => None\n" MAIN);
  INVALID(DEFS
    "type P is (T1 ref & T2 val)\n"
    "class X\n"
    "  fun f(x: P) => None\n" MAIN,
    NO_CAP("T1 ref", "T2 val"));
}


TEST_F(IsectTest, AliasInsideAnAlias)
{
  const char* bodies[] = {"P", "G[P]", "(P | None)", "(P, U8)", NULL};

  for(const char** body = bodies; *body != NULL; body++)
  {
    std::string src = DEFS "type P is (T1 ref & T2 val)\ntype Q is ";
    src += *body;
    src += "\nclass X\n  fun f(x: Q) => None\n" MAIN;
    INVALID(src.c_str(), NO_CAP("T1 ref", "T2 val"));
  }
}


TEST_F(IsectTest, AliasTypeParameterMember)
{
  INVALID(DEFS
    "type P[T: Any #alias] is (T & T1 ref)\n"
    "class X\n"
    "  fun f(x: P[C ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
}


// The members of an alias's intersection can all become the same type.
TEST_F(IsectTest, AliasWithTheSameTypeForEveryMember)
{
  #define BOTH DEFS "type Both[A, B] is (A & B)\n"

  INVALID(BOTH "class X\n  fun f(x: Both[C, C]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(BOTH "class X\n  fun f(x: G[Both[U8, U8]]) => None\n" MAIN,
    KIND("U8 val", "a primitive"));
  INVALID(BOTH "class X\n  fun f[A: Any box](x: Both[A, A]) => None\n" MAIN,
    KIND("A box", "a type parameter"));
  INVALID(BOTH
    "type Twice[A] is Both[A, A]\n"
    "class X\n"
    "  fun f(x: Twice[(C, C)]) => None\n" MAIN,
    KIND("(C ref, C ref)", "a tuple type"));
  INVALID(BOTH
    "type Opt[A, B] is ((A & B) | None)\n"
    "class X\n"
    "  fun f(x: Opt[C, C]) => None\n" MAIN,
    KIND("C ref", "a class"));

  // The intersection is in a type argument that the alias's body modifies.
  INVALID(BOTH
    "type Eph[A] is A^\n"
    "type EphBoth[A] is Eph[Both[A, A]]\n"
    "class X\n"
    "  fun f(): EphBoth[C] => C\n" MAIN,
    KIND("C ref^", "a class"));

  VALID(BOTH "class X\n  fun f(x: Both[T1, T1]) => None\n" MAIN);
  VALID(BOTH "class X[A: Both[C, C]]\n" MAIN);
}


// Each alias uses its type argument twice, so checking the outermost one has
// to expand each distinct reference once.
TEST_F(IsectTest, AliasesNestedDeeply)
{
  std::string type = "T1";

  for(int i = 0; i < 22; i++)
    type = "Twice[" + type + "]";

  std::string src = DEFS "type Twice[A] is (A! & A!)\n"
    "class X\n  fun f(x: " + type + ") => None\n" MAIN;
  VALID(src.c_str());
}


// A type argument of an alias means what it means where the alias's body puts
// it.
TEST_F(IsectTest, AliasTypeArgument)
{
  #define ALIASES DEFS \
    "type Both[A, B] is (A & B)\n" \
    "type Id[A] is A\n" \
    "type View[A] is val->A\n" \
    "type Unused[A] is U8\n"

  VALID(ALIASES "class X[A: Id[(T1 val & C val)]]\n" MAIN);
  VALID(ALIASES "class X[A: Both[Both[T1 val, C val], T2 val]]\n" MAIN);
  VALID(ALIASES
    "class X\n"
    "  fun f[A: Any val](x: A) =>\n"
    "    iftype A <: Id[Both[T1 val, C val]] then None end\n" MAIN);
  VALID(ALIASES "class X\n  fun f(x: View[(T1 ref & T2 box)]) => None\n" MAIN);
  VALID(ALIASES "class X\n  fun f(x: Unused[(T1 ref & C ref)]) => None\n" MAIN);

  INVALID(ALIASES "class X\n  fun f(x: Id[(T1 ref & C ref)]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(ALIASES
    "class X\n  fun f(x: View[(T1 ref & C box)]) => None\n" MAIN,
    KIND("C box", "a class"));
  INVALID(ALIASES "class X[A: Id[G[(T1 ref & C ref)]] ref]\n" MAIN,
    KIND("C ref", "a class"));
}


TEST_F(IsectTest, AliasAsAnExpression)
{
  #define CELLS DEFS \
    "class Cell[A: Any #any]\n" \
    "  new create() => None\n" \
    "  new other() => None\n" \
    "primitive Prim[A: Any #any]\n" \
    "  fun m() => None\n" \
    "type Bad is Cell[(T1 ref & C ref)]\n" \
    "type BadAgain is Bad\n" \
    "type BadPrim is Prim[(T1 ref & C ref)]\n" \
    "type Generic[A: Any #any] is Cell[(T1 ref & A)]\n" \
    "type Default[A: Any #any = (T1 ref & C ref)] is Cell[A]\n" \
    "type ViewCell[A: Any #any] is Cell[val->A]\n" \
    "type UnusedCell[A: Any #any] is Cell[U8]\n"

  const char* exprs[] = {"Bad", "Bad()", "Bad.create()", "Bad.other()",
    "BadAgain", "BadPrim.m()", "Generic[C ref]", "Default", NULL};

  for(const char** e = exprs; *e != NULL; e++)
  {
    std::string src =
      std::string(CELLS "class X\n  fun f() => let x = ") + *e + "\n" MAIN;
    INVALID(src.c_str(), KIND("C ref", "a class"));
  }

  VALID(CELLS "class X\n  fun f() => let x = Generic[T2 ref]\n" MAIN);
  VALID(CELLS "class X\n  fun f() => let x = ViewCell[(T1 ref & T2 box)]\n"
    MAIN);
  VALID(CELLS "class X\n  fun f() => let x = UnusedCell[(T1 ref & C ref)]\n"
    MAIN);
}


// A viewpoint over an alias is applied to the alias's expansion.
TEST_F(IsectTest, ViewpointOverAnAlias)
{
  #define VIEWED_ALIASES ALIASES "type Twice[A] is Both[A, A]\n" \
    "type InG[A: Any #any, B: Any #any] is G[(A & B)]\n" \
    "type First[A, B] is A\n"
  #define VIEWED(type) VIEWED_ALIASES \
    "class X\n  fun f(x: " type ") => None\n" MAIN
  #define LEFT(type) VIEWED_ALIASES \
    "class X\n  fun f[T: Con #read](x: " type ") => None\n" MAIN

  INVALID(VIEWED("val->Both[C, C]"), KIND("C ref", "a class"));
  INVALID(VIEWED("this->Both[C, C]"), KIND("C ref", "a class"));
  INVALID(VIEWED("val->Both[U8, U8]"), KIND("U8 val", "a primitive"));
  INVALID(VIEWED("val->Twice[C]"), KIND("C ref", "a class"));
  INVALID(VIEWED("G[val->(Twice[C] | None)]"), KIND("C ref", "a class"));
  INVALID(VIEWED("val->InG[C, C]"), KIND("C ref", "a class"));
  VALID(VIEWED("val->InG[T1, T1]"));

  // On the left, the alias is replaced by what it stands for.
  INVALID(LEFT("Both[T, T]->T1 ref"), KIND("T #read", "a type parameter"));
  VALID(LEFT("First[T, Both[T, T]]->T1 ref"));

  VALID(VIEWED("val->Both[T1 ref, T2 box]"));
  VALID(VIEWED("val->Twice[T1]"));
  VALID(VIEWED("val->Unused[(T1 ref & C ref)]"));
  VALID(VIEWED("val->Unused[G[(T1 ref & C ref)]]"));
}


TEST_F(IsectTest, AliasDefaultTypeArgument)
{
  #define DEFAULTED DEFS "type W[A: Any #any = (T1 ref & C ref)] is A\n"

  VALID(DEFAULTED MAIN);
  VALID(DEFAULTED "class X[A: W]\n" MAIN);
  INVALID(DEFAULTED "class X\n  fun f(x: W) => None\n" MAIN,
    KIND("C ref", "a class"));
}


// The `&` in P combines constraints in one use, and is an intersection type in
// the other.
TEST_F(IsectTest, AliasUsedWithBothMeanings)
{
  INVALID(DEFS
    "type P is (T1 val & C val)\n"
    "type U is (P | G[P])\n"
    "class X[A: U]\n" MAIN,
    KIND("C val", "a class"));
}


TEST_F(IsectTest, AliasMemberOfAnIntersection)
{
  INVALID(DEFS
    "type P is (C ref & T1 ref)\n"
    "class X\n"
    "  fun f(x: (P & T2 ref)) => None\n" MAIN,
    KIND("C ref", "a class"));
}


// What the note on each error says.
TEST_F(IsectTest, ErrorNotes)
{
  DO(test_expected_error_with_frame(DEFS
    "type P is (T1 ref & T2 val)\n"
    "class X\n"
    "  fun f(x: P) => None\n" MAIN, "verify", NO_CAP("T1 ref", "T2 val"),
    "the intersection type is here"));

  TearDown();
  SetUp();
  DO(test_expected_error_with_frame(
    IN_CLASS("  fun f[T: T1 box](x: (T & T2 box)) => None\n"), "verify",
    KIND("T box", "a type parameter"),
    "combine the types in the constraint of a type parameter instead"));
}


TEST_F(IsectTest, RecursiveAlias)
{
  VALID(DEFS
    "class B[A: Any #read]\n"
    "type R is (None | B[R] val)\n"
    "class X\n"
    "  fun f(x: R) => None\n" MAIN);
}


// An `&` that combines constraints isn't an intersection type.
TEST_F(IsectTest, Constraints)
{
  VALID(IN_CLASS(
    "  fun f[A: Any val, B: Any val](x: A, y: B) =>\n"
    "    iftype (A, B) <: ((C val & T1 val), (D val & T1 val)) then None end\n"));
  VALID(DEFS "class X[T: (C val & T1 val)]\n" MAIN);
  VALID(IN_CLASS("  fun f[T: (Any val & T1 #read)](x: T) => None\n"));
  VALID(IN_CLASS(
    "  fun f[T: Any val](x: T) =>\n"
    "    iftype T <: (Any val & T1 #read) then None end\n"));
  VALID(DEFS
    "class X[T: Any val]\n"
    "  fun f(): U8 iftype T <: ((C val & T1 val) | U8) => 1\n"
    "  fun f(): U8 => 2\n" MAIN);
}


// The tuple that an alias on the right side of an iftype stands for has a
// constraint for each type parameter.
TEST_F(IsectTest, ConstraintsInAnAliasOfATuple)
{
  const char* decls = DEFS
    "type W is ((C val & T1 val), (Any val & T1 val))\n"
    "type Pair[A, B] is (A, B)\n"
    "class X[A: Any val, B: Any val]\n";

  for(const char* right : {"W", "Pair[(C val & T1 val), (Any val & T1 val)]"})
  {
    SCOPED_TRACE(right);
    std::string cond = std::string("(A, B) <: ") + right;

    std::string condition = std::string(decls) +
      "  fun f() => iftype " + cond + " then None end\n" MAIN;
    VALID(condition.c_str());

    std::string guard = std::string(decls) +
      "  fun f() => None\n"
      "  fun f() iftype " + cond + " => None\n" MAIN;
    VALID(guard.c_str());

    std::string and_guard = std::string(decls) +
      "  fun f[D1: Any val]() => None\n"
      "  fun f[D1: Any val]() iftype D1 <: Any val and " + cond +
      " => None\n" MAIN;
    VALID(and_guard.c_str());
  }

  // In a type argument, it's an intersection type.
  INVALID(DEFS
    "type W is (G[(T1 ref & T2 val)] ref, U8)\n"
    "class X[A: Any #any, B: Any val]\n"
    "  fun f() => iftype (A, B) <: W then None end\n" MAIN,
    NO_CAP("T1 ref", "T2 val"));
}


TEST_F(IsectTest, TypeArgumentInAConstraint)
{
  VALID(DEFS "type P[T: (C val & T1 val)] is T\n" MAIN);
  INVALID(DEFS "type P[T: G[(T1 ref & T2 val)] ref] is T\n" MAIN,
    NO_CAP("T1 ref", "T2 val"));
  INVALID(DEFS "trait TG[A: Any #any]\nclass X is TG[(T1 ref & T2 val)]\n" MAIN,
    NO_CAP("T1 ref", "T2 val"));
  INVALID(DEFS
    "class X[T: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: G[(T1 ref & T2 val)] ref => 1\n" MAIN,
    NO_CAP("T1 ref", "T2 val"));
  INVALID(DEFS "class X[T: G[(T1 ref & T2 val)] ref]\n" MAIN,
    NO_CAP("T1 ref", "T2 val"));
  INVALID(IN_CLASS(
    "  fun f[T: Any ref](x: T) =>\n"
    "    iftype T <: G[(T1 ref & T2 val)] then None end\n"),
    NO_CAP("T1 ref", "T2 val"));
}


// A value that leaves an iftype branch has a valid type, whatever the
// condition combines.
TEST_F(IsectTest, IftypeExitKeepsAMemberThatCoversTheOthers)
{
  VALID(IN_CLASS(
    "  fun f[T: Any val](x: T, d: C val): C val =>\n"
    "    iftype T <: (C val & T1 val) then x else d end\n"));
  VALID(IN_CLASS(
    "  fun f[A: T1 val, T: Any val](x: T, d: A): A =>\n"
    "    iftype T <: (A & T1 val) then x else d end\n"));
}


TEST_F(IsectTest, IftypeExitReplacesATypeParameter)
{
  VALID(IN_CLASS(
    "  fun f[A: T2 val, T: Any val](x: T, d: C val): U64 =>\n"
    "    let r = iftype T <: (A & T1 val) then x else d end\n"
    "    r.a() + r.b()\n"));
  VALID(IN_CLASS(
    "  fun f[A, T: Any val](x: T, d: C val): U64 =>\n"
    "    let r = iftype T <: (A & T1 val) then x else d end\n"
    "    r.a()\n"));
}


TEST_F(IsectTest, IftypeExitCheckedAgainstTheTypeParameter)
{
  VALID(IN_CLASS(
    "  fun f[P: T1 val, T: Any val](x: T, d: P): P =>\n"
    "    let r: P = iftype T <: (P & T2 val) then x else d end\n"
    "    r\n"));
}


TEST_F(IsectTest, IftypeExitAppliesEachUnionMember)
{
  VALID(IN_CLASS(
    "  fun f[T: Any val](x: T, d: C val): U64 =>\n"
    "    (iftype T <: ((C val | D val) & T2 val) then x else d end).b()\n"));
  VALID(IN_CLASS(
    "  fun f[T: Any val](x: T, d: C val): U64 =>\n"
    "    (iftype T <: ((T1 val | U8) & T2 val) then x else d end).b()\n"));
}


TEST_F(IsectTest, IftypeExitKeepsEachPossibleUnionMember)
{
  #define TWO_CLASSES DEFS "class E is (T1 & T2)\n"
  #define EXIT(cond, result) \
    "class X\n" \
    "  fun f[T: Any val](x: T): " result " ? =>\n" \
    "    let r = iftype T <: (" cond ") then x else error end\n" \
    "    r\n" MAIN

  INVALID(TWO_CLASSES EXIT("(C val | E val) & T2 val", "C val"),
    "function body isn't the result type");
  INVALID(TWO_CLASSES EXIT("(C val | E val) & T2 val", "E val"),
    "function body isn't the result type");
  VALID(TWO_CLASSES EXIT("(C val | E val) & T2 val", "(C val | E val)"));
}


// With A's constraint in place of A, every value of one member is a value of
// the other. The type that leaves the branch is the wider member.
TEST_F(IsectTest, IftypeExitMergesUnionMembers)
{
  for(const char* cond : {"(A | C val)", "(C val | A)"})
  {
    for(const char* result : {"C val", "(T1 val & T2 val)"})
    {
      std::string src = std::string(DEFS
        "class X\n"
        "  fun f[A: T1 val, T: Any val](x: T): ") + result + " ? =>\n"
        "    let r = iftype T <: (" + cond + " & T2 val) then x else error end\n"
        "    r\n" MAIN;

      if(result[0] == '(')
      {
        VALID(src.c_str());
      } else {
        INVALID(src.c_str(), "function body isn't the result type");
      }
    }
  }
}


// A type parameter in one union member doesn't limit the others.
TEST_F(IsectTest, IftypeExitTypeParameterInTwoUnionMembers)
{
  VALID(IN_CLASS(
    "  fun f[A: T2 val, T: Any val](x: T): U64 ? =>\n"
    "    (iftype T <: ((A & T1 val) | (A & T3 val)) then x else error end)\n"
    "      .b()\n"));
  VALID(IN_CLASS(
    "  fun f[P: T2 val, A: ((P & T1 val) | (P & T3 val)), T: Any val](x: T)\n"
    "    : U64 ?\n"
    "  =>\n"
    "    (iftype T <: (A & T1 val) then x else error end).b()\n"));
}


// Neither the class nor the interface can be left out, and they can't be
// members of an intersection type, so the value keeps its own type.
TEST_F(IsectTest, IftypeExitWithNoValidType)
{
  VALID(
    "interface I\n"
    "  fun m(): U8\n"
    "interface Src[A]\n"
    "  fun m(): A\n"
    "class val K[A: Any val] is Src[A]\n"
    "  let v: A\n"
    "  new val create(v': A) => v = v'\n"
    "  fun m(): A => v\n"
    "class X\n"
    "  fun f[A: Any val, T: Any val](x: T): T ? =>\n"
    "    let r = iftype T <: (K[A] val & I val) then x else error end\n"
    "    r\n" MAIN);
}


TEST_F(IsectTest, IftypeExitOtherConditions)
{
  VALID(DEFS
    "type Cond[A] is (A & T1 val)\n"
    "class X\n"
    "  fun f[A: T2 val, T: Any val](x: T): U64 ? =>\n"
    "    (iftype T <: Cond[A] then x else error end).b()\n" MAIN);

  // No value can meet the condition.
  VALID(IN_CLASS(
    "  fun f[T: Any val](x: T): T ? =>\n"
    "    let r = iftype T <: (D val & T3 val) then x else error end\n"
    "    r\n"));

  // The condition says nothing about the value, so it has what the constraint
  // says.
  VALID(IN_CLASS(
    "  fun f[A, B, T: Any val](x: T): Array[Any val] ? =>\n"
    "    let r = [iftype T <: (A & B) then x else error end]\n"
    "    r\n"));
}


TEST_F(IsectTest, IftypeExitLeavesOutAnImpossibleUnionMember)
{
  VALID(IN_CLASS(
    "  fun f[T: Any val](x: T): T1 val ? =>\n"
    "    let r = iftype T <: ((D val & T3 val) | C val) then x else error end\n"
    "    r\n"));
}


TEST_F(IsectTest, IftypeCapture)
{
  VALID(IN_CLASS(
    "  fun f[A: T2 val, T: Any val](x: T): {(): U64} val =>\n"
    "    iftype T <: (A & T1 val) then\n"
    "      {(): U64 => x.a() + x.b()} val\n"
    "    else\n"
    "      {(): U64 => 0} val\n"
    "    end\n"));
}


// D doesn't provide T2, so T can only be a C. The capture, the field and the
// receiver of the partial application each have to fit C.
TEST_F(IsectTest, IftypeCaptureWithAUnionInTheCondition)
{
  for(const char* value : {
    "{(): U64 => x.b()} val",
    "object val\n"
    "        let y: T = x\n"
    "        fun apply(): U64 => x.b()\n"
    "      end",
    "x~b()"})
  {
    SCOPED_TRACE(value);
    std::string src = DEFS
      "class X\n"
      "  fun f[T: Any val](x: T): {(): U64} val =>\n"
      "    iftype T <: ((C val | D val) & T2 val) then\n"
      "      " + std::string(value) + "\n"
      "    else\n"
      "      {(): U64 => 0} val\n"
      "    end\n" MAIN;
    VALID(src.c_str());
  }
}


// A type that meets ((A | B) & C) meets ((A & C) | (B & C)), without the ones
// that no type can meet.
TEST_F(IsectTest, UnionInAConstraint)
{
  static const struct { const char* constraint; const char* type; bool ok; }
    cases[] =
  {
    // D doesn't provide T2.
    {"((C val | D val) & T2 val)", "C val", true},
    {"(T2 val & (C val | D val))", "C val", true},
    {"((C val | D val) & T2 val)", "D val", false},
    {"((C val | D val) & T2 val)", "C box", true},
    {"(((C val | D val) & T1 val) & (T2 val | T3 val))", "C val", true},
    {"(Both & T2 val)", "C val", true},
    // Two different classes.
    {"((C val | D val) & (E val | C val))", "C val", true},
    // Both remain.
    {"((C val | E val) & T2 val)", "C val", false},
    {"((C val | D val | E val) & T2 val)", "(C val | E val)", true},
    {"((T1 val | T3 val) & T2 val)",
      "((T1 val & T2 val) | (T3 val & T2 val))", true},
    // Another type can provide T1 and T2.
    {"((C val | T1 val) & T2 val)", "C val", false},
    // Only one of them is sendable. The type parameter's own capability decides
    // that, before the choices.
    {"((C ref | D val) & Any #send)", "D val", true},
    {"((C ref | D val) & Any #read)", "D val", false},
    {"((C ref | D val | E val) & T1 #read)", "(C ref | D val)", true},
    // The type arguments differ.
    {"((P[U8] val | P[U16] val) & GT[U8] val)", "P[U8] val", true},
    {"((P[U8] val | P[U16] val) & GT[U8] val)", "P[U16] val", false},
    // A can be a U8.
    {"((P[A] val | P[U8] val) & GT[U8] val)", "P[U8] val", false},
    {"((P[A] val | Q val) & GT[A] val)", "P[A] val", false},
    // P doesn't provide T2, whatever its type argument is.
    {"((P[A] val | C val) & T2 val)", "C val", true},
    // An alias with a union as its type argument.
    {"(Id[(C val | D val)] & T2 val)", "C val", true},
    // No type argument makes a P a C.
    {"((P[A] val | D val) & (D val | C val))", "D val", true},
    // Some receivers make them the same type.
    {"((PA[this->C ref] val | PA[C ref] val) & GA[C ref] val)",
      "PA[C ref] val", false},
    // The constraint of B leaves out D, and the one of A leaves out nothing.
    {"((C val | D val) & B)", "C val", true},
    {"((C val | D val) & A)", "C val", false},
    // Nothing meets the constraint, so there is no value.
    {"((D val | F val) & E val)", "C val", true}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.constraint) + " " + c.type);
    std::string src = std::string(DEFS) +
      "class E is T2\n"
      "class F is T1\n"
      "trait GT[Z: Any val]\n"
      "  fun g(): Z\n"
      "trait GA[Z: Any #any]\n"
      "class PA[Z: Any #any] is GA[Z]\n"
      "class Q is GT[U8]\n"
      "  fun g(): U8 => 0\n"
      "class P[Z: Any val] is GT[Z]\n"
      "  let z: Z\n"
      "  new create(z': Z) => z = z'\n"
      "  fun g(): Z => z\n"
      "type Both is (C val | D val)\n"
      "type Id[Z] is Z\n"
      "class X\n"
      "  fun f[A: Any val, B: T2 val, T: Any #any](x: T) =>\n"
      "    iftype T <: " + c.constraint + " then\n"
      "      let y: " + c.type + " = consume x\n"
      "    end\n" MAIN;

    if(c.ok)
      VALID(src.c_str())
    else
      INVALID(src.c_str(), "right side must be a subtype of left side")
  }
}


// T can only be a C, so some checks can't fail, or never happen.
TEST_F(IsectTest, UnionInAConstraintMakesChecksUnnecessary)
{
#define T_IS_C "[T: ((C val | D val) & T2 val)](x: T): U64 =>\n"

  VALID(IN_CLASS("  fun f" T_IS_C
    "    match x\n    | let c: C val => c.b()\n    end\n"));
  INVALID(IN_CLASS("  fun f" T_IS_C
    "    match x\n    | let c: C val => c.b()\n    else 0 end\n"),
    "match is exhaustive, the else clause is unreachable");
  INVALID(IN_CLASS("  fun f" T_IS_C
    "    try (x as C val).b() else 0 end\n"), "Cannot cast to subtype");

#undef T_IS_C

  INVALID(DEFS
    "class X[A: Any val]\n"
    "  fun f(): U8 iftype A <: C val => 1\n"
    "  fun f(): U8 iftype A <: ((C val | D val) & T2 val) => 2\n"
    "  fun f(): U8 => 0\n" MAIN,
    "specialization is unreachable because a previous guard matches all the "
    "same types");
}


// With U8 for B, only P[U8] is left of the union. So the clause can hold, though
// no member of the `&` is a P[U8] for any B.
TEST_F(IsectTest, UnionInTheSubjectOfAGuard)
{
  const char* src =
    "trait GT[Z: Any val]\n"
    "class P[Z: Any val] is GT[Z]\n"
    "class D\n"
    "type Alias[Z: Any val] is (P[Z] val | D val)\n"
    "class C\n"
    "  fun f[B: Any val,\n"
    "    A1: ((P[B] val | D val) & GT[U8] val),\n"
    "    A2: (Alias[B] & GT[U8] val),\n"
    "    A3: ((GT[U8] val & (P[B] val | D val)) & Any val)]\n"
    "    (a1: A1, a2: A2, a3: A3, p: P[U8] val, d: D val) => None\n";

  DO(test_compile(src, "expr"));

  for(const char* subject : {"a1", "a2", "a3"})
  {
    SCOPED_TRACE(subject);
    ast_t* constraint = ast_childidx((ast_t*)ast_data(type_of(subject)), 1);
    ast_t* clause = ast_from(constraint, TK_IFTYPEGUARD);
    ast_append(clause, ast_dup(constraint));
    ast_append(clause, ast_dup(type_of("p")));
    iftype_eval_t result = guard_eval(clause, NULL, &opt);
    ast_free_unattached(clause);
    ASSERT_NE(IFTYPE_FALSE, result);
  }
}


// To show that no T is an H takes a search through the unions, which has to
// count as work, so that a limit applies to it.
TEST_F(IsectTest, SearchThroughUnionsInAConstraintCountsAsWork)
{
  std::string decls;
  std::string constraint;

  for(int i = 0; i < 40; i++)
  {
    std::string n = std::to_string(i);
    decls += "interface tag G" + n + "\n  fun tag g" + n + "(): U8\n"
      "interface tag H" + n + "\n  fun tag h" + n + "(): U8\n";
    constraint += ((i == 0) ? "(G" : " & (G") + n + " | H" + n + ")";
  }

  std::string src = decls +
    "interface tag H\n"
    "  fun tag h(): U8\n"
    "class C\n"
    "  fun f[T: (" + constraint + ")](x: T, h: H) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* clause = ast_from(type_of("x"), TK_IFTYPEGUARD);
  ast_append(clause, ast_dup(type_of("x")));
  ast_append(clause, ast_dup(type_of("h")));
  size_t before = subtype_work_count();
  subtype_work_limit_t outer = subtype_limit_work(10000000);
  guard_eval(clause, NULL, &opt);
  subtype_unlimit_work(outer);
  ast_free_unattached(clause);
  ASSERT_GT(subtype_work_count() - before, (size_t)100000);
}


// An alias can repeat an intersection or a union 2^40 times. Each check here
// fails for a part of the type first.
TEST_F(IsectTest, RepeatedAliasesInAConstraintInBoundedTime)
{
  static const struct { const char* first; const char* op;
    const char* constraint; const char* type; bool ok; } cases[] =
  {
    {"(T1 val & T2 val)", "&", "A40", "(U8 | T1 val)", true},
    {"(T1 val & T2 val)", "&", "A40", "T3 val", false},
    {"(C val | D val)", "&", "(A40 & T2 val)", "C val", true},
    {"(C val | D val)", "|", "(A40 & T2 val)", "C val", true},
    {"(C val | D val)", "|", "(A40 & T2 val)", "D val", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(DEFS) + "type A0 is " + c.first + "\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string prev = "A" + std::to_string(i - 1);
      src += "type A" + std::to_string(i) + " is (" + prev + " " + c.op + " " +
        prev + ")\n";
    }

    src += "class X\n"
      "  fun f[T: " + std::string(c.constraint) + "](x: T) =>\n"
      "    let y: " + c.type + " = x\n" MAIN;
    SCOPED_TRACE(src);

    if(c.ok)
      VALID(src.c_str())
    else
      INVALID(src.c_str(), "right side must be a subtype of left side")
  }
}


// Three unions of 12 classes are 1728 choices. Only N0, N1 and N2 are in all of
// them, and the compiler leaves out the others before it counts.
TEST_F(IsectTest, LargeUnionsWithFewCommonMembers)
{
  std::string src;
  std::string unions[3];

  for(int i = 0; i < 30; i++)
  {
    std::string n = "N" + std::to_string(i);
    src += "primitive " + n + "\n";

    for(int u = 0; u < 3; u++)
    {
      if((i < 3) || ((i - 3) / 9 == u))
        unions[u] += (unions[u].empty() ? "" : " | ") + n;
    }
  }

  src += "class X\n"
    "  fun f[A: ((" + unions[0] + ") & (" + unions[1] + ") & (" + unions[2] +
    "))](x: A) =>\n"
    "    let y: ";
  VALID((src + "(N0 | N1 | N2) = x\n" MAIN).c_str());
  INVALID((src + "(N0 | N1) = x\n" MAIN).c_str(),
    "right side must be a subtype of left side");
}


// A1 has more choices than the limit, and each of the others has 1024. Each is
// in the constraint of the next one. A check of each choice for each of them
// would take 1024^3 checks.
TEST_F(IsectTest, UnionsInConstraintsThatNeedEachOtherInBoundedTime)
{
  std::string src = DEFS;
  std::string ten;

  for(int i = 0; i < 11; i++)
  {
    std::string n = std::to_string(i);
    src += "trait val L" + n + "\ntrait val R" + n + "\n";

    if(i < 10)
      ten += ((i > 0) ? " & (L" : "(L") + n + " | R" + n + ")";
  }

  src += "class val N\n"
    "class X\n"
    "  fun f[A1: (" + ten + " & (L10 | R10)), A2: (A1 & " + ten + "),\n"
    "    A3: (A2 & " + ten + "), A4: (A3 & " + ten + ")](x: A4): (N | A4) =>\n"
    "    x\n" MAIN;
  VALID(src.c_str());
}


// Ten unions of two types give 1024 intersections. Eleven give more than the
// limit.
TEST_F(IsectTest, UnionInAConstraintLimit)
{
  for(int unions : {10, 11})
  {
    std::string src = DEFS;
    std::string constraint;

    for(int i = 0; i < unions; i++)
    {
      std::string n = std::to_string(i);
      src += "trait L" + n + "\ntrait R" + n + "\n";
      constraint += ((i > 0) ? " & (L" : "(L") + n + " val | R" + n + " val)";
    }

    src += "class X\n"
      "  fun f[T: (" + constraint + ")](x: T) =>\n"
      "    let y: ((L0 val & L1 val) | (L0 val & R1 val) | (R0 val & L1 val)"
      " | (R0 val & R1 val)) = x\n" MAIN;

    if(unions == 10)
      VALID(src.c_str())
    else
      INVALID(src.c_str(), "right side must be a subtype of left side")
  }
}


// The compiler makes an interface for a lambda type. In an alias, each `&` in
// it is checked where the alias is used, with the type arguments.
TEST_F(IsectTest, AliasOfALambdaType)
{
  static const struct { const char* body; const char* class_error; } cases[] =
  {
    {"{((A & B)): U64} val", KIND("C val", "a class")},
    {"{(): (A & B)} val", KIND("C val", "a class")},
    {"@{((A & B)): U64}", KIND("C val", "a class")},
    {"{({((A & B)): U64} val): U64} val", KIND("C val", "a class")},
    {"{(G[(A & B)] val): U64} val", KIND("C val", "a class")},
    {"{(Both[A, B]): U64} val", KIND("C val", "a class")},
    {"{((A & T2 val), (F[A, B] | None)): U64} val", KIND("C val", "a class")},
    {"{(G[O[A, B]] val): U64} val", KIND("C val", "a class")},
    {"{(G[box->Both[A, B]] val): U64} val", KIND("C val", "a class")},
    {"{(G[(box->Both[A, B] | None)] val): U64} val", KIND("C val", "a class")},
    {"{[Z: Any val = (A & B)](Z): U64} val", KIND("C val", "a class")},
    {"{[Z: G[(A & B)] val](Z): U64} val", KIND("C val", "a class")},
    // This `&` combines constraints.
    {"{[Z: (A & B)](Z): U64} val", NULL}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.body);
    std::string src = std::string(DEFS) +
      "type Both[A: T1 val, B: T2 val] is (A & B)\n"
      "type O[A: T1 val, B: T2 val] is (Both[A, B] | None)\n"
      "type F[A: T1 val, B: T2 val] is " + c.body + "\n"
      "type F2[A: T1 val] is F[A, T2 val]\n"
      "class X\n";

    VALID((src + MAIN).c_str());
    VALID((src + "  fun f(x: F[T1 val, T2 val]) => None\n" MAIN).c_str());
    VALID((src + "  fun f(x: F2[T1 val]) => None\n" MAIN).c_str());

    // The two members are the same class in the last one.
    for(const char* use : {"F[C val, T2 val]", "F2[C val]",
      "G[F[C val, T2 val]]", "F[C val, C val]"})
    {
      // A bare type can't be the type argument of G.
      if((c.body[0] == '@') && (use[0] == 'G'))
        continue;

      SCOPED_TRACE(use);
      std::string bad = src + "  fun f(x: " + use + ") => None\n" MAIN;

      if(c.class_error == NULL)
        VALID(bad.c_str())
      else
        INVALID(bad.c_str(), c.class_error)
    }
  }

  // The lambda fits the type that the alias gives.
  VALID(DEFS
    "type F[A: T1 val, B: T2 val] is {((A & B)): U64} val\n"
    "class X\n"
    "  fun f() =>\n"
    "    let g: F[T1 val, T2 val] = {(x) => x.a() + x.b()}\n" MAIN);

  INVALID(DEFS
    "type F[A: T1 #read, B: T2 #read] is {((A & B)): U64} val\n"
    "class X\n"
    "  fun f(x: F[T1 val, T2 ref]) => None\n" MAIN, NO_CAP("T1 val", "T2 ref"));
  INVALID(DEFS
    "type F[A: T1 val, B: T2 val] is {((A & B)): U64} val\n"
    "class X[A: T1 val]\n"
    "  fun f(x: F[A, T2 val]) => None\n" MAIN,
    KIND("A val", "a type parameter"));

  // The type parameter of the lambda type gets its capability from A.
  VALID(DEFS
    "type F[A: C #read] is {[Z: A](): (Z->T1 ref & T2 val)} val\n"
    "class X\n"
    "  fun f(x: F[C val]) => None\n" MAIN);
  INVALID(DEFS
    "type F[A: C #read] is {[Z: A](): (Z->T1 ref & T2 val)} val\n"
    "class X\n"
    "  fun f(x: F[C ref]) => None\n" MAIN,
    "can't be members of the same intersection type");

  // The flatten pass takes the alias on the left side out of the signature.
  VALID(DEFS
    "type V[Y: Any #any, Z: Any #any] is Y\n"
    "type F[A: T1 val, B: T2 val, O: C val] is\n"
    "  {(G[V[O, G[(A & B)] val]->T3 box] val): U64} val\n" MAIN);

  // It also leaves only C for the parameter here, which hides the `&`.
  INVALID(DEFS
    "type Both[A, B] is (A & B)\n"
    "type F is {(val->Both[C, C])} val\n"
    "class X\n"
    "  fun f(x: F) => None\n" MAIN, KIND("C ref", "a class"));

  // A lambda type as the default of a type parameter.
  VALID(DEFS
    "type F[A: Any val = {((C val & T1 val)): U64} val] is A\n" MAIN);
  INVALID(DEFS
    "type F[A: Any val = {((C val & T1 val)): U64} val] is A\n"
    "class X\n"
    "  fun f(x: F) => None\n" MAIN, KIND("C val", "a class"));

  // An `&` without a type parameter of the alias is checked for each use too.
  for(const char* alias : {
    "type F is {((C val & T1 val)): U64} val\n",
    "type F is {({((C val & T1 val)): U64} val): U64} val\n"})
  {
    SCOPED_TRACE(alias);
    VALID((std::string(DEFS) + alias + MAIN).c_str());
    INVALID((std::string(DEFS) + alias +
      "class X\n"
      "  fun f(x: F) => None\n" MAIN).c_str(), KIND("C val", "a class"));
  }
}


// An alias in a provides list isn't in the tree after the flatten pass.
TEST_F(IsectTest, AliasInAProvidesList)
{
  static const struct { const char* provider; } cases[] =
  {
    {"class Y is F[C val, T2 val]\n  fun apply(x: T2 val): U64 => 0\n"},
    {"class Y is (T3 & F[C val, T2 val])\n  fun apply(x: T2 val): U64 => 0\n"},
    {"trait Y is F[C val, T2 val]\n"},
    {"class Y\n  fun f() =>\n    object is F[C val, T2 val]\n"
      "      fun apply(x: T2 val): U64 => 0\n    end\n"},
    // This one isn't in a lambda type.
    {"trait Tr[A: Any #any]\ntype P is Tr[(C val & T1 val)]\nclass Y is P\n"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.provider);
    INVALID((std::string(DEFS) +
      "type F[A: T1 val, B: T2 val] is {((A & B)): U64} val\n" + c.provider +
      MAIN).c_str(), KIND("C val", "a class"));
  }

  // The `&` in this alias isn't an intersection type.
  VALID(DEFS
    "type P is (T1 val & T2 ref)\n"
    "type F[A: T1 val, B: T2 val] is {((A & B)): U64} val\n"
    "class Y is (P & F[T1 val, T2 val])\n"
    "  fun apply(x: (T1 val & T2 val)): U64 => 0\n" MAIN);
}


// `simplify` in type/subtype.c compares the members of a union with each other.
TEST_F(IsectTest, WideUnionInAConstraintInBoundedTime)
{
  std::string src = DEFS;
  std::string wide;

  for(int i = 0; i < 1000; i++)
  {
    std::string n = "N" + std::to_string(i);
    src += "primitive " + n + "\n";
    wide += ((i > 0) ? " | " : "") + n;
  }

  // The last one compares A with each member of the wide union.
  VALID((src + "class X\n"
    "  fun f[A: ((" + wide + " | C val) & T1 val)](x: A) =>\n"
    "    let y: C val = x\n" MAIN).c_str());
  VALID((src + "class X\n"
    "  fun f[A: ((" + wide + " | C val) & T1 val)](x: A): (" + wide +
    " | C val) =>\n"
    "    x\n" MAIN).c_str());
}


// The first constraint has more choices than the limit, so a check of it has no
// answer. Each of the others needs the check of the one before.
TEST_F(IsectTest, ConstraintsOnOneWithoutAnAnswerInBoundedTime)
{
  std::string src = DEFS "class val N\n";
  std::string params;

  for(int i = 0; i < 11; i++)
  {
    std::string n = std::to_string(i);
    src += "trait val L" + n + "\ntrait val R" + n + "\n";
    params += ((i > 0) ? " & (L" : "A0: ((L") + n + " | R" + n + ")";
  }

  params += ")";

  for(int i = 1; i <= 40; i++)
    params += ", A" + std::to_string(i) + ": (A" + std::to_string(i - 1) +
      " & (L0 | R0))";

  VALID((src + "class X\n  fun f[" + params + "](x: A40): (N | A40) => x\n"
    MAIN).c_str());
}


// Two traits of each level list both of the level before.
TEST_F(IsectTest, TraitsWithManyWaysToEachOtherInBoundedTime)
{
  std::string src = DEFS "trait A0\ntrait B0\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "trait A" + n + " is (A" + p + " & B" + p + ")\n"
      "trait B" + n + " is (A" + p + " & B" + p + ")\n";
  }

  VALID((src + "class Many[Z: Any val] is (A40 & B40)\n"
    "class X\n"
    "  fun f[Z: Any val, T: ((Many[Z] val | C val) & T1 val)](x: T): C val =>\n"
    "    x\n" MAIN).c_str());
}


// Uses of an alias in its own type arguments. The innermost one is invalid.
TEST_F(IsectTest, AliasOfALambdaTypeInItsOwnTypeArguments)
{
  std::string type = "C val";

  for(int level = 1; level <= 5; level++)
  {
    type = "F[" + type + "]";
    SCOPED_TRACE(type);
    INVALID((std::string(DEFS) +
      "type F[A: Any val] is {(A, (A & T2 val)): U64} val\n"
      "class X\n"
      "  fun f(x: " + type + ") => None\n" MAIN).c_str(),
      KIND("C val", "a class"));
  }
}


// Each alias uses the one before with two different type arguments.
TEST_F(IsectTest, AliasesOfLambdaTypesInBoundedTime)
{
  for(const char* isect : {"", ", (T1 val & T2 val)"})
  {
    std::string src = DEFS
      "class val K1[A: Any val]\n"
      "class val K2[A: Any val]\n"
      "type L0[A: Any val] is {(A" + std::string(isect) + ")} val\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string prev = "L" + std::to_string(i - 1);
      src += "type L" + std::to_string(i) + "[A: Any val] is {(" + prev +
        "[K1[A] val], " + prev + "[K2[A] val])} val\n";
    }

    src += "class X\n  fun f(x: L40[U8]) => None\n" MAIN;
    SCOPED_TRACE(isect);

    // Without an `&`, or when A does not affect the `&`, L40 compiles.
    VALID(src.c_str());

    if(*isect == '\0')
    {
      size_t use = src.find("L40[U8]");
      src.replace(use, 7, "L40[(T1 val & T2 val)]");
      VALID(src.c_str());
    }
  }

  // When A does enter the `&`, there are 2^40 distinct relevant states.
  std::string relevant = DEFS
    "interface val K1[A: Any val]\n"
    "interface val K2[A: Any val]\n"
    "type L0[A: Any val] is {((A & T1 val))} val\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string prev = "L" + std::to_string(i - 1);
    relevant += "type L" + std::to_string(i) + "[A: Any val] is {(" + prev +
      "[K1[A] val], " + prev + "[K2[A] val])} val\n";
  }

  relevant += "class X\n  fun f(x: L40[T2 val]) => None\n" MAIN;
  INVALID(relevant.c_str(),
    "type alias expansion is too complex to check its intersection types");
}


// The type argument of R grows each time that R is in itself.
TEST_F(IsectTest, GrowingAliasOfALambdaType)
{
  static const struct { const char* signature; const char* error; } cases[] =
  {
    {"(Z)", NULL},
    {"(Z, (T1 val & T2 val))", NULL},
    // Z is a class.
    {"((Z & T1 val))", KIND("C val", "a class")},
    {"(G[(Z & T1 val)] val)", KIND("C val", "a class")}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(DEFS) +
      "class val K[Z: Any val]\n"
      "type R[Z: Any val] is {" + c.signature + ": K[R[K[Z] val]]} val\n"
      "type R2[Z: Any val] is\n"
      "  {" + c.signature + ": (K[R2[K[Z] val]] | K[R2[G[Z] val]])} val\n"
      "class X\n";

    for(const char* use : {"R", "R2"})
    {
      std::string valid = src + "  fun f(x: " + use + "[C val]) => None\n" MAIN;
      SCOPED_TRACE(valid);

      if(c.error == NULL)
        VALID(valid.c_str())
      else
        INVALID(valid.c_str(), c.error)
    }
  }

  // T2 can be a member, and K[T2 val] can't. With two type parameters, that
  // gets to B one use later.
  INVALID(DEFS
    "class val K[Z: Any val]\n"
    "class val K2[Z: Any val]\n"
    "type R[A: Any val, B: Any val] is\n"
    "  {((B & T1 val)): K2[R[K[A] val, A]]} val\n"
    "class X\n"
    "  fun f(x: R[T2 val, T2 val]) => None\n" MAIN,
    KIND("K[T2 val] val", "a class"));
  INVALID(DEFS
    "class val K[Z: Any val]\n"
    "type R[Z: Any val] is {((Z & T1 val)): K[R[K[Z] val]]} val\n"
    "class X\n"
    "  fun f(x: R[T2 val]) => None\n" MAIN, KIND("K[T2 val] val", "a class"));
}


// `x` is a tag, so it can't leave the branch as an iso or a trn.
TEST_F(IsectTest, IftypeExitKeepsTheAliasOfATypeParameter)
{
  const char* params[] = {
    "S, B: T1 iso, A: (B & T1 iso), T: Any #any",
    "S, B: T1 trn, A: (B & T1 trn), T: Any #any",
    "S, B: T1 iso, A: (B | T1 iso), T: Any #any",
    NULL};

  for(const char** p = params; *p != NULL; p++)
  {
    std::string src = DEFS "class X\n  fun f[";
    src += *p;
    src += "](x: T, d: B): B^ =>\n"
      "    iftype T <: (A! & S) then consume x else consume d end\n" MAIN;
    INVALID(src.c_str(), "function body isn't the result type");
  }

  INVALID(IN_CLASS(
    "  fun f[S, B: T1 iso, A: (B & T1 iso), P: A!, T: Any #any]\n"
    "    (x: T, d: B): B^\n"
    "  =>\n"
    "    iftype T <: (P & S) then consume x else consume d end\n"),
    "function body isn't the result type");
}


// The error for a value that leaves an iftype with a type over the limit.
#define TOO_LARGE \
  "the type of this value outside the iftype is too large to work out: the " \
  "condition and the constraints of the type parameters have more than 128 " \
  "combinations of types"


// The `&` of two unions with `count` members each, in a condition. The value
// that leaves the branch has `l()` and `r()` called on it.
static std::string two_unions(int count, bool swap)
{
  std::string src;
  std::string l;
  std::string r;

  for(int i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    src += "trait val L" + n + "\n  fun l(): U64 => 1\n"
      "trait val R" + n + "\n  fun r(): U64 => 2\n";
    l += ((i > 0) ? " | L" : "(L") + n;
    r += ((i > 0) ? " | R" : "(R") + n;
  }

  return src +
    "class X\n"
    "  fun f[T: Any val](x: T): U64 ? =>\n"
    "    let v = iftype T <: (" +
    (swap ? (r + ") & " + l) : (l + ") & " + r)) + ")) then x else error end\n"
    "    v.l() + v.r()\n" MAIN;
}


// Whether the unions are too big doesn't depend on their order.
TEST_F(IsectTest, IftypeExitUnionOrder)
{
  for(bool swap : {false, true})
  {
    VALID(two_unions(5, swap).c_str());

    TearDown();
    SetUp();
    INVALID(two_unions(12, swap).c_str(), TOO_LARGE);
  }
}


// A condition `((C0 | C1 | ...) & (C0 | C1 | ...))`, with `l` and `r` members.
// The value that leaves the branch has `a()` called on it. With `r` 0, the
// second operand is `T1 val`.
static std::string class_unions(int l, int r)
{
  std::string src = DEFS;
  std::string both[2];

  for(int i = 0; i < l; i++)
  {
    std::string n = "C" + std::to_string(i);
    src += "class val " + n + " is T1\n  new val create() => None\n";
    both[0] += ((i > 0) ? " | " : "") + n;

    if(i < r)
      both[1] += ((i > 0) ? " | " : "") + n;
  }

  return src +
    "class X\n"
    "  fun f[T: Any val](x: T): U64 ? =>\n"
    "    (iftype T <: ((" + both[0] + ") & " +
    ((r > 0) ? ("(" + both[1] + ")") : "T1 val") +
    ") then x else error end).a()\n" MAIN;
}


// The limit also covers a constraint that takes the place of its type
// parameter.
TEST_F(IsectTest, IftypeExitLimitInConstraints)
{
  for(int count : {8, 20})
  {
    std::string src = DEFS;
    std::string ls;
    std::string rs;

    for(int i = 0; i < count; i++)
    {
      std::string n = std::to_string(i);
      src += "trait L" + n + "\n  fun box l(): U64 => 1\ntrait R" + n + "\n";
      ls += ((i > 0) ? " | L" : "(L") + n + " val";
      rs += ((i > 0) ? " | R" : "(R") + n + " val";
    }

    for(bool swap : {false, true})
    {
      std::string full = src +
        "class X\n"
        "  fun f[A: " + ls + "), T: Any val](x: T): U64 ? =>\n"
        "    (iftype T <: (" + (swap ? (rs + ") & A") : ("A & " + rs + ")")) +
        ") then x else error end).l()\n" MAIN;

      if(count == 8)
      {
        VALID(full.c_str());
      } else {
        INVALID(full.c_str(), TOO_LARGE);
      }
    }
  }
}


// R's constraint names Q. As Q is also a member of the condition, it gives
// nothing more, whichever comes first.
TEST_F(IsectTest, IftypeExitLimitWithSharedTypeParameter)
{
  std::string src = DEFS;
  std::string qs;

  for(int i = 0; i < 12; i++)
  {
    std::string n = "Q" + std::to_string(i);
    src += "trait " + n + "\n";
    qs += ((i > 0) ? " | " : "(") + n + " val";
  }

  for(const char* cond : {"Q & R & T2 val", "R & Q & T2 val"})
  {
    std::string full = src +
      "class X\n"
      "  fun f[Q: " + qs + "), R: (Q | T3 val), S: (R | T1 val), T: Any val]\n"
      "    (x: T): U64 ?\n"
      "  =>\n"
      "    (iftype T <: (" + cond + ") then x else error end).b()\n" MAIN;
    VALID(full.c_str());
  }
}


// Each constraint names the two before it, so writing them all out would double
// the number of members with each type parameter or two. That's more than the
// limit, although the condition itself has no union.
TEST_F(IsectTest, IftypeExitConstraintChain)
{
  std::string src = DEFS "trait Q0\ntrait Q1\n";
  std::string params = "A0: Q0 val, A1: Q1 val";

  for(int i = 2; i < 40; i++)
  {
    std::string n = std::to_string(i);
    src += "trait Q" + n + "\n";
    params += ", A" + n + ": (A" + std::to_string(i - 1) + " | A" +
      std::to_string(i - 2) + " | Q" + n + " val)";
  }

  src += "class X\n  fun f[" + params + ", T: Any val](x: T): T ? =>\n"
    "    let r = iftype T <: (A39 & T1 val) then x else error end\n"
    "    r\n" MAIN;
  INVALID(src.c_str(), TOO_LARGE);
}


TEST_F(IsectTest, IftypeExitLimit)
{
  // 128 combinations, and then 136.
  VALID(class_unions(16, 8).c_str());
  INVALID(class_unions(17, 8).c_str(), TOO_LARGE);

  // An `&` that doesn't multiply the members of a union has no limit.
  VALID(class_unions(140, 0).c_str());
}


// Each union doubles the members. A type with 2^10 members is over the limit.
TEST_F(IsectTest, IftypeExitWithManyUnions)
{
  std::string src = DEFS;
  std::string cond;

  for(int i = 0; i < 10; i++)
  {
    std::string n = std::to_string(i);
    src += "trait L" + n + "\ntrait R" + n + "\n";
    cond += ((i > 0) ? " & (L" : "(L") + n + " val | R" + n + " val)";
  }

  src += "class X\n  fun f[T: Any val](x: T): T ? =>\n"
    "    let r = iftype T <: (" + cond + ") then x else error end\n"
    "    r\n" MAIN;
  INVALID(src.c_str(), TOO_LARGE);
}


// ponylang/ponyc#7994: a chain on a receiver with a unique member and a val
// member stored a ref and still gave a val.
TEST_F(IsectTest, UniqueAndSharedMembers)
{
  INVALID(IN_CLASS("  fun f(x: (T1 iso & T2 val)) => None\n"),
    NO_CAP("T1 iso", "T2 val"));
  INVALID(IN_CLASS("  fun f(x: (T1 trn & T2 val)) => None\n"),
    NO_CAP("T1 trn", "T2 val"));
}


// ponylang/ponyc#7518: a call through a supertype's method, whose type
// parameter doesn't need a concrete type argument, reached a constructor.
TEST_F(IsectTest, ConstructableTypeArgumentThroughASupertype)
{
  INVALID(
    "interface val J\n"
    "  fun j() => None\n"
    "class val K\n"
    "  new val create() => None\n"
    "  fun j() => None\n"
    "trait T[X: Any val]\n"
    "  fun f[A: X](): Any val\n"
    "class S is T[K val]\n"
    "  fun f[A: K val](): Any val => A.create()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T[K val] = S\n"
    "    t.f[(K val & J val)]()\n",
    KIND("K val", "a class"));
}

// A recursive alias keeps a viewpoint in a type argument as it's written. V has
// an intersection that is valid after `val->` and invalid after `box->`.
#define KEPT_VIEWS \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "class val K\n" \
  "type S is I1\n" \
  "type V is (None | (I1 iso & I2 ref) | Array[val->V])\n" \
  "type N is (None | Array[val->N])\n"

// A class with the parameter type `type`, in a program with KEPT_VIEWS.
#define IN_KEPT_VIEWS(type) \
  KEPT_VIEWS "class X[A: K val, B: K #read]\n" \
  "  fun box f(x: " type ") => None\n" MAIN

TEST_F(IsectTest, RecursiveAliasIsValidAfterTheViewpoint)
{
  VALID(IN_KEPT_VIEWS("val->V"));
  VALID(IN_KEPT_VIEWS("Array[val->V]"));
  VALID(IN_KEPT_VIEWS("Array[iso->V]"));
  VALID(IN_KEPT_VIEWS("Array[val->(V | String)]"));
  VALID(IN_KEPT_VIEWS("Array[val->(V, String)]"));
  VALID(IN_KEPT_VIEWS("Array[A->V]"));
  VALID(IN_KEPT_VIEWS("{(val->V)}"));

  // The `&` is written next to a recursive alias.
  VALID(IN_KEPT_VIEWS("Array[box->((I1 iso & I2 ref) | N)]"));
  VALID(IN_KEPT_VIEWS("Array[val->((I1 iso & I2 ref) | N)]"));
  VALID(IN_KEPT_VIEWS("Array[val->((S iso & I2 ref) | N)]"));
}

TEST_F(IsectTest, RecursiveAliasIsInvalidAfterTheViewpoint)
{
  INVALID(IN_KEPT_VIEWS("box->V"), CAPS("I1 tag", "I2 box"));
  INVALID(IN_KEPT_VIEWS("Array[box->V]"), CAPS("I1 tag", "I2 box"));
  INVALID(IN_KEPT_VIEWS("Array[ref->V]"), NO_CAP("I1 iso", "I2 ref"));
  INVALID(IN_KEPT_VIEWS("Array[this->V]"),
    CAPS("this->I1 iso", "this->I2 ref"));
  INVALID(IN_KEPT_VIEWS("Array[B->V]"),
    CAPS("B #read->I1 iso", "B #read->I2 ref"));
  INVALID(IN_KEPT_VIEWS("{(box->V)}"), CAPS("I1 tag", "I2 box"));

  INVALID(IN_KEPT_VIEWS("Array[val->box->V]"), CAPS("I1 tag", "I2 val"));

  // The first alias in the viewpoint is a member of another intersection, or
  // V isn't the first one.
  INVALID(IN_KEPT_VIEWS("Array[box->((S & I2) | V)]"),
    CAPS("I1 tag", "I2 box"));
  INVALID(IN_KEPT_VIEWS("Array[box->(V | (S & I2))]"),
    CAPS("I1 tag", "I2 box"));
  INVALID(IN_KEPT_VIEWS("Array[box->((S & I2), V)]"), CAPS("I1 tag", "I2 box"));

  // N is a union, and so is what the viewpoint gives.
  INVALID(IN_KEPT_VIEWS("Array[(I1 val & val->N)]"),
    KIND("(None val | Array[val->N] val)", "a union type"));

  // The invalid `&` is written inside another type, where the viewpoint doesn't
  // change it. There's one error.
  INVALID(IN_KEPT_VIEWS("Array[val->(V | Array[(I1 iso & I2 ref)])]"),
    NO_CAP("I1 iso", "I2 ref"));
}

// The type parameter of the alias is the viewpoint.
TEST_F(IsectTest, RecursiveAliasWithItsTypeParameterAsTheViewpoint)
{
#define PARAM_VIEW(arg) \
  KEPT_VIEWS \
  "type P[A: K #read] is (None | (I1 iso & I2 ref) | Array[A->P[A]])\n" \
  "type Q[A: K #read] is (None | Array[A->((I1 iso & I2 ref) | Q[A])])\n" \
  "class X\n" \
  "  fun f(x: " arg ") => None\n" MAIN

  VALID(PARAM_VIEW("val->P[K val]"));
  VALID(PARAM_VIEW("Q[K val]"));
  INVALID(PARAM_VIEW("Q[K box]"), CAPS("I1 tag", "I2 box"));
  INVALID(PARAM_VIEW("Q[K ref]"), NO_CAP("I1 iso", "I2 ref"));
#undef PARAM_VIEW
}

// No use of the alias checks the constraint, so the definition does.
TEST_F(IsectTest, RecursiveAliasInTheConstraintOfAnAlias)
{
#define CONSTRAINT(constraint) \
  KEPT_VIEWS \
  "type P[A: K #read, B: " constraint "] is B\n" \
  "class X\n" \
  "  fun f(x: P[K val, None]) => None\n" MAIN

  VALID(CONSTRAINT("(None | Array[val->V])"));
  INVALID(CONSTRAINT("(None | Array[A->V])"),
    CAPS("A #read->I1 iso", "A #read->I2 ref"));
  INVALID(CONSTRAINT("(None | Array[A->((I1 iso & I2 ref) | N)])"),
    CAPS("A #read->I1 iso", "A #read->I2 ref"));
#undef CONSTRAINT
}

// The viewpoint is applied to the interface for the lambda type, so the type no
// longer names the alias L.
TEST_F(IsectTest, RecursiveAliasInALambdaTypeBehindAViewpoint)
{
#define LAMBDA_VIEW(alias, use) \
  KEPT_VIEWS \
  "type L[A: K #read] is {(Array[A->((I1 iso & I2 ref) | N)])} val\n" \
  alias \
  "class X\n" \
  "  fun f(x: " use ") => None\n" MAIN

  VALID(LAMBDA_VIEW("type P[A: K #read] is (None | Array[val->L[A]])\n",
    "P[K val]"));
  INVALID(LAMBDA_VIEW(
    "type P[A: K #read, B: (None | Array[val->L[A]])] is B\n",
    "P[K val, None]"), CAPS("A #read->I1 iso", "A #read->I2 ref"));
#undef LAMBDA_VIEW
}

// After the viewpoint, both members of the union are the same interface.
TEST_F(IsectTest, RecursiveAliasWithAUnionThatTheViewpointFolds)
{
#define FOLDED(type) \
  KEPT_VIEWS \
  "interface J[A: Any #any]\n" \
  "  fun j()\n" \
  "type U[A: Any #any] is (J[A] iso | J[A] ref)\n" \
  "interface AlsoI1\n" \
  "  fun i1()\n" \
  "type E is (I1 iso | AlsoI1 ref)\n" \
  "type Both[A: Any #any, B: Any #any] is (A & B)\n" \
  "class X\n" \
  "  fun f(x: " type ") => None\n" MAIN

  VALID(FOLDED("Array[val->(I1 ref & ref->U[N])]"));
  VALID(FOLDED("Array[val->((I1 ref & U[U8]) | N)]"));

  // Both members are the same union, and the viewpoint doesn't make it one
  // type.
  INVALID(FOLDED("val->Both[E, E]"),
    KIND("(I1 val | AlsoI1 val)", "a union type"));
  INVALID(FOLDED("this->Both[U[U8], U[U8]]"),
    KIND("(this->J[U8 val] iso | this->J[U8 val] ref)", "a union type"));

  INVALID(FOLDED("Array[val->(Both[E, E] | N)]"),
    KIND("(I1 val | AlsoI1 val)", "a union type"));
#undef FOLDED
}

// A class can't be a member of an intersection, whatever the viewpoint is.
TEST_F(IsectTest, RecursiveAliasWithAClassInTheIntersection)
{
  const char* src = KEPT_VIEWS
    "type R is (None | (K & I1) | Array[val->R])\n"
    "class X\n"
    "  fun f(x: Array[val->R]) => None\n" MAIN;

  INVALID(src, KIND("K val", "a class"));
}

#undef IN_KEPT_VIEWS
#undef KEPT_VIEWS

// The type arguments of the lambda type repeat every 3 and every 5 steps, so it
// takes 15 steps until the first ones of both groups are the same pair again.
#define ROTATED(name, lambda) \
  "type " name "[A: Any #any, B: Any #any, C: Any #any, D: Any #any,\n" \
  "  E: Any #any, F: Any #any, G: Any #any, H: Any #any] is\n" \
  "  (None | ((A | D) & I3 ref) | " lambda ")\n"

#define NEXT "[B, C, A, E, F, G, H, D]"

#define USE_ROTATED(aliases, use) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface I3\n" \
  "  fun i3()\n" \
  aliases \
  "class X\n" \
  "  fun f(x: " use ") => None\n" MAIN

#define MEET_IN_NO_STEP \
  "R[Any ref, Any ref, I1 ref, Any ref, Any ref, Any ref, Any ref, Any ref]"
#define MEET_IN_FIRST_STEP \
  "R[I1 ref, Any ref, Any ref, I2 ref, Any ref, Any ref, Any ref, Any ref]"
#define MEET_IN_LAST_STEP \
  "R[Any ref, Any ref, I1 ref, Any ref, Any ref, Any ref, Any ref, I2 ref]"

TEST_F(IsectTest, AliasLambdaThatRepeatsAfterManySteps)
{
#define R ROTATED("R", "{(U8): Array[R" NEXT "]}")
  VALID(USE_ROTATED(R, MEET_IN_NO_STEP));
  INVALID(USE_ROTATED(R, MEET_IN_FIRST_STEP),
    KIND("(I1 ref | I2 ref)", "a union type"));
  INVALID(USE_ROTATED(R, MEET_IN_LAST_STEP),
    KIND("(I1 ref | I2 ref)", "a union type"));
#undef R
}

TEST_F(IsectTest, AliasLambdaInALambdaThatRepeatsAfterManySteps)
{
#define R ROTATED("R", "{(U8): {(U16): Array[R" NEXT "]}}")
  VALID(USE_ROTATED(R, MEET_IN_NO_STEP));
  INVALID(USE_ROTATED(R, MEET_IN_LAST_STEP),
    KIND("(I1 ref | I2 ref)", "a union type"));
#undef R
}

TEST_F(IsectTest, AliasLambdasOfTwoAliasesThatRepeatAfterManySteps)
{
#define R \
  ROTATED("R", "{(U8): Array[Q" NEXT "]}") \
  "type Q[A: Any #any, B: Any #any, C: Any #any, D: Any #any,\n" \
  "  E: Any #any, F: Any #any, G: Any #any, H: Any #any] is\n" \
  "  (None | {(U16): Array[R[A, B, C, D, E, F, G, H]]})\n"
  VALID(USE_ROTATED(R, MEET_IN_NO_STEP));
  INVALID(USE_ROTATED(R, MEET_IN_LAST_STEP),
    KIND("(I1 ref | I2 ref)", "a union type"));
#undef R
}

TEST_F(IsectTest, AliasGenericLambdaThatRepeatsAfterManySteps)
{
#define R ROTATED("R", "{[Y: Any val](Y): Array[R" NEXT "]}")
  VALID(USE_ROTATED(R, MEET_IN_NO_STEP));
  INVALID(USE_ROTATED(R, MEET_IN_LAST_STEP),
    KIND("(I1 ref | I2 ref)", "a union type"));
#undef R
}

#undef MEET_IN_LAST_STEP
#undef MEET_IN_FIRST_STEP
#undef MEET_IN_NO_STEP
#undef USE_ROTATED
#undef NEXT
#undef ROTATED

// W is only large in the first step, and G gets larger with each step. The pair
// is 2 steps after the second use of R, and 14 steps after the first one.
TEST_F(IsectTest, AliasLambdaUsedAgainWithALaterStep)
{
#define TWO_USES(first, second) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface I3\n" \
  "  fun i3()\n" \
  "type R[W: Any val, G: Any val, A: Any #any, B: Any #any, C: Any #any,\n" \
  "  D: Any #any, E: Any #any, F: Any #any, H: Any #any, I: Any #any] is\n" \
  "  (None | ((A | D) & I3 ref) |\n" \
  "    {(G, W): Array[R[U8, Array[G] val, B, C, A, E, F, H, I, D]]})\n" \
  "type Array4[A: Any val] is Array[Array[Array[Array[A] val] val] val] val\n" \
  "type T is (None | Array[R[" first "]] | Array[R[" second "]])\n" \
  "class X\n" \
  "  fun f(x: T) => None\n" MAIN

#define STEP_0 \
  "(U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8), U8, " \
  "Any ref, Any ref, I1 ref, Any ref, Any ref, Any ref, Any ref, I2 ref"
#define STEP_12 \
  "U8, Array4[Array4[Array4[U8]]], " \
  "Any ref, Any ref, I1 ref, Any ref, Any ref, I2 ref, Any ref, Any ref"

  INVALID(TWO_USES(STEP_0, STEP_12),
    KIND("(I1 ref | I2 ref)", "a union type"));
  INVALID(TWO_USES(STEP_12, STEP_0),
    KIND("(I1 ref | I2 ref)", "a union type"));
#undef STEP_12
#undef STEP_0
#undef TWO_USES
}

// The type arguments of R permute through all 5,040 orders, but none enters
// `(I1 & I2)`.
TEST_F(IsectTest, AliasLambdaWithIrrelevantPermutationsIsValid)
{
  VALID(
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "type R[A: Any val, B: Any val, C: Any val, D: Any val, E: Any val,\n"
    "  F: Any val, G: Any val] is\n"
    "  (None | (I1 & I2) |\n"
    "    {(Array[R[B, A, C, D, E, F, G]]): Array[R[B, C, D, E, F, G, A]]})\n"
    "class X\n"
    "  fun f(x: R[U8, U16, U32, U64, I8, I16, I32]) => None\n" MAIN);
}

// Each step passes a new type parameter, but A does not enter `(I1 & I2)`.
TEST_F(IsectTest, AliasLambdaWithANewTypeParameterInEachStep)
{
  VALID(
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "type R[A: Any val] is\n"
    "  (None | (I1 & I2) | {[B: A](B): Array[R[B]]})\n"
    "class X\n"
    "  fun f(x: R[U8]) => None\n" MAIN);
}

TEST_F(IsectTest, AliasLambdaGrowingIrrelevantArgHidingBadIsect)
{
  const char* single =
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "interface I3\n"
    "  fun i3()\n"
    "type R[G: Any val, A1: Any #any, A2: Any #any, A3: Any #any,\n"
    "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any,\n"
    "  B5: Any #any] is\n"
    "  (None | ((A1 | B1) & I3 ref) |\n"
    "    {(G): Array[R[Array[G] val, A2, A3, A1, B2, B3, B4, B5, B1]]})\n"
    "class X\n"
    "  fun f(x: R[U8, Any ref, Any ref, I1 ref,\n"
    "    Any ref, Any ref, Any ref, Any ref, I2 ref]) => None\n" MAIN;
  INVALID(single, KIND("(I1 ref | I2 ref)", "a union type"));

  // Exponentially multiplying irrelevant G (4^15 if kept) beside a 15-state
  // relevant cycle compiles without OOM.
  VALID(
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "interface I3\n"
    "  fun i3()\n"
    "type R[G: Any val, A1: Any #any, A2: Any #any, A3: Any #any,\n"
    "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any,\n"
    "  B5: Any #any] is\n"
    "  (None | ((A1 | B1) & I3 ref) |\n"
    "    {(G): Array[R[(G, G, G, G), A2, A3, A1, B2, B3, B4, B5, B1]]})\n"
    "class X\n"
    "  fun f(x: R[U8, Any ref, Any ref, I1 ref,\n"
    "    Any ref, Any ref, Any ref, Any ref, I1 ref]) => None\n" MAIN);

  // Doubling irrelevant G (2^140 if kept) beside a 140-state relevant cycle.
  VALID(
    "interface I1\n"
    "  fun i1()\n"
    "interface I3\n"
    "  fun i3()\n"
    "type R[G: Any val,\n"
    "  A1: Any #any, A2: Any #any, A3: Any #any, A4: Any #any,\n"
    "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any, B5: Any #any,\n"
    "  C1: Any #any, C2: Any #any, C3: Any #any, C4: Any #any, C5: Any #any,\n"
    "  C6: Any #any, C7: Any #any] is\n"
    "  (None | ((A1 | B1 | C1) & I3 ref) |\n"
    "    {(G): Array[R[(G, G), A2, A3, A4, A1, B2, B3, B4, B5, B1,\n"
    "      C2, C3, C4, C5, C6, C7, C1]]})\n"
    "class X\n"
    "  fun f(x: R[U8,\n"
    "    Any ref, Any ref, Any ref, I1 ref,\n"
    "    Any ref, Any ref, Any ref, Any ref, I1 ref,\n"
    "    Any ref, Any ref, Any ref, Any ref, Any ref, Any ref, I1 ref])\n"
    "  => None\n" MAIN);

#define TWO_USES_SWAP(first, second) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface I3\n" \
  "  fun i3()\n" \
  "type R[W: Any val, G: Any val, A1: Any #any, A2: Any #any, A3: Any #any,\n" \
  "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any,\n" \
  "  B5: Any #any] is\n" \
  "  (None | ((A1 | B1) & I3 ref) |\n" \
  "    {(G, W): Array[R[U8, Array[G] val,\n" \
  "      A2, A3, A1, B2, B3, B4, B5, B1]]})\n" \
  "type Small is R[U8, U8, Any ref, Any ref, I1 ref,\n" \
  "  Any ref, Any ref, Any ref, Any ref, Any ref]\n" \
  "type Large is R[(U8, U8, U8, U8, U8, U8, U8, U8, U8, U8,\n" \
  "  U8, U8, U8, U8, U8, U8, U8, U8, U8, U8), U8, Any ref, Any ref, I1 ref,\n" \
  "  Any ref, Any ref, Any ref, Any ref, I2 ref]\n" \
  "type T is (None | Array[" first "] | Array[" second "])\n" \
  "class X\n" \
  "  fun f(x: T) => None\n" MAIN

  INVALID(TWO_USES_SWAP("Small", "Large"),
    KIND("(I1 ref | I2 ref)", "a union type"));
  INVALID(TWO_USES_SWAP("Large", "Small"),
    KIND("(I1 ref | I2 ref)", "a union type"));
#undef TWO_USES_SWAP
}

TEST_F(IsectTest, AliasLambdaGenericConstraintChain)
{
  VALID(
    "type R[X: Any val, Z] is (None | {[Y: X](Y): Array[R[Y, Z]]})\n"
    "class C\n"
    "  fun f(x: R[U8, String]) => None\n" MAIN);

#define DEPENDENT_IRREL(last) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface I3\n" \
  "  fun i3()\n" \
  "type R[X: Any val, A1: Any #any, A2: Any #any, A3: Any #any,\n" \
  "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any,\n" \
  "  B5: Any #any] is\n" \
  "  (None | ((A1 | B1) & I3 ref) |\n" \
  "    {[Y: X](Y): Array[R[Y, A2, A3, A1, B2, B3, B4, B5, B1]]})\n" \
  "class C\n" \
  "  fun f(x: R[U8, Any ref, Any ref, I1 ref,\n" \
  "    Any ref, Any ref, Any ref, Any ref, " last "]) => None\n" MAIN

  VALID(DEPENDENT_IRREL("Any ref"));
  INVALID(DEPENDENT_IRREL("I2 ref"),
    KIND("(I1 ref | I2 ref)", "a union type"));
#undef DEPENDENT_IRREL

  INVALID(
    "interface val J[A: Any val]\n"
    "interface val I1\n"
    "type R[X: Any val] is\n"
    "  (None | (J[X] val & I1 val) | {[Y: X](Y): Array[R[Y]]})\n"
    "class C\n"
    "  fun f(x: R[U8]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  INVALID(
    "class K\n"
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "type R[X: K #read] is\n"
    "  (None | (X->I1 iso & X->I2 ref) | {[Y: X](Y): Array[R[Y]]})\n"
    "class C\n"
    "  fun f(x: R[K val]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  // Unconstrained `Y: Any #any` repeats the same shape at each step.
  VALID(
    "interface val J[A: Any #any]\n"
    "interface val I1\n"
    "type R[X: Any #any] is\n"
    "  (None | {[Y: Any #any]((J[X] val & I1 val), Y): Array[R[Y]]})\n"
    "class C\n"
    "  fun f(x: R[U8]) => None\n" MAIN);

  INVALID(
    "interface val J[A: Any #any]\n"
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "interface I3\n"
    "  fun i3()\n"
    "type R[X: Any #any, A1: Any #any, A2: Any #any, A3: Any #any,\n"
    "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any,\n"
    "  B5: Any #any] is\n"
    "  (None | (J[X] val & I3 val) | ((A1 | B1) & I3 ref) |\n"
    "    {[Y: Any #any](X, Y): Array[R[Y, A2, A3, A1, B2, B3, B4, B5, B1]]})\n"
    "class C\n"
    "  fun f(x: R[U8, Any ref, Any ref, I1 ref,\n"
    "    Any ref, Any ref, Any ref, Any ref, I2 ref]) => None\n" MAIN,
    KIND("(I1 ref | I2 ref)", "a union type"));

  // Mutually recursive constraints on the lambda's own type parameters.
  VALID(
    "interface val J[A: Any #any]\n"
    "interface val I1\n"
    "type R[X: Any #any, Y: Any #any] is\n"
    "  (None |\n"
    "    {[A: Array[B] val, B: Array[A] val]((J[X] val & I1 val), A, B):\n"
    "      Array[R[B, A]]})\n"
    "class C\n"
    "  fun f(x: R[U8, U8]) => None\n" MAIN);

  // Multi-hop method constraint chain (M1: X, M2: M1) where M1 precedes M2.
#define MULTI_HOP(last) \
  "class val K\n" \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type R[X: K #read, P: K #read, Q: K #read] is\n" \
  "  (None | {[M1: X, M2: M1](M2): ((M2->I1 iso & I2 val),\n" \
  "    Array[R[P, Q, X]])})\n" \
  "class C\n" \
  "  fun f(x: R[K val, K val, " last "]) => None\n" MAIN

  VALID(MULTI_HOP("K val"));
  INVALID(MULTI_HOP("K box"), CAPS("I1 tag", "I2 val"));
#undef MULTI_HOP

  // Distinct capabilities on fresh method type parameters are not conflated.
#define FRESH_CAP_DIFF(first, second) \
  "class val K\n" \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type R[X: K #read] is\n" \
  "  (None | {((X->I1 iso & I2 val)): Array[R[X]]})\n" \
  "type Entry is\n" \
  "  {[Y: K #read](Y): (Array[" first "] | Array[" second "])}\n" \
  "class C\n" \
  "  fun f(x: Entry) => None\n" MAIN

  INVALID(FRESH_CAP_DIFF("R[Y val]", "R[Y box]"), CAPS("I1 tag", "I2 val"));
  INVALID(FRESH_CAP_DIFF("R[Y box]", "R[Y val]"), CAPS("I1 tag", "I2 val"));
#undef FRESH_CAP_DIFF

  // Distinct constraints on fresh method type parameters are not conflated.
#define FRESH_CON_DIFF(first, second) \
  "class val K\n" \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type R[X: K #read] is\n" \
  "  (None | {((X->I1 iso & I2 val)): Array[R[X]]})\n" \
  "type A is {[Y: K val](Y): Array[R[Y]]}\n" \
  "type B is {[Z: K box](Z): Array[R[Z]]}\n" \
  "type Entry is (None | {(): (Array[" first "] | Array[" second "])})\n" \
  "class C\n" \
  "  fun f(x: Entry) => None\n" MAIN

  INVALID(FRESH_CON_DIFF("A", "B"), CAPS("I1 tag", "I2 val"));
  INVALID(FRESH_CON_DIFF("B", "A"), CAPS("I1 tag", "I2 val"));
#undef FRESH_CON_DIFF

  // Fresh and enclosing type parameters in swapped slots are not conflated.
#define FRESH_SWAP_DIFF(first, second) \
  "class val K\n" \
  "interface val J[A: Any #any]\n" \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type R[X: K #read, Y: K #read] is\n" \
  "  (None | {((X->I1 iso & I2 val), (J[Y] val & I1 val)): Array[R[X, Y]]})\n" \
  "type Entry[T: K #read] is\n" \
  "  {[M: K val](M): (Array[" first "] | Array[" second "])}\n" \
  "class C[T: K #read]\n" \
  "  fun f(x: Entry[T]) => None\n" MAIN

  INVALID(FRESH_SWAP_DIFF("R[M, T]", "R[T, M]"),
    CAPS("T #read->I1 iso", "I2 val"));
  INVALID(FRESH_SWAP_DIFF("R[T, M]", "R[M, T]"),
    CAPS("T #read->I1 iso", "I2 val"));
#undef FRESH_SWAP_DIFF

  // Distinct fresh type parameter indices in the same state stay distinct.
#define FRESH_INDEX_DIFF(first, second) \
  "class val K\n" \
  "interface val J[A: Any #any]\n" \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type R[A: K #read, B: K #read, Z: K #read] is\n" \
  "  (None | {((J[A] val & I1 val), (J[B] val & I1 val),\n" \
  "    (Z->I1 iso & I2 val)): Array[R[A, B, Z]]})\n" \
  "type Entry is\n" \
  "  {[M1: K val, M2: K box](M1, M2):\n" \
  "    (Array[" first "] | Array[" second "])}\n" \
  "class C\n" \
  "  fun f(x: Entry) => None\n" MAIN

  INVALID(FRESH_INDEX_DIFF("R[M1, M2, M1]", "R[M1, M2, M2]"),
    CAPS("I1 tag", "I2 val"));
  INVALID(FRESH_INDEX_DIFF("R[M1, M2, M2]", "R[M1, M2, M1]"),
    CAPS("I1 tag", "I2 val"));
#undef FRESH_INDEX_DIFF

  // Constraint-position `&` through a type alias is not an intersection type,
  // while an `&` inside a nominal in a constraint still is.
  VALID(
    "interface val K[Z: Any val]\n"
    "interface val T1\n"
    "interface val T2\n"
    "type ConAlias[Z: Any val] is (Z & T1 val)\n"
    "type Id[A: Any val] is A\n"
    "type R1[Z: Any val] is\n"
    "  (None | {[Y: ConAlias[Z]](Y): Array[R1[K[Z] val]]} val)\n"
    "type R2[Z: Any val] is\n"
    "  (None | {[Y: Id[(Z & T1 val)]](Y): Array[R2[K[Z] val]]} val)\n"
    "class C\n"
    "  fun f1(x: R1[T2 val]) => None\n"
    "  fun f2(x: R2[T2 val]) => None\n" MAIN);

  INVALID(
    "interface val K[Z: Any val]\n"
    "interface val T1\n"
    "interface val T2\n"
    "type Wrap[A: Any val] is Array[A] val\n"
    "type R[Z: Any val] is\n"
    "  (None | {[Y: Wrap[(Z & T1 val)]](Y): Array[R[K[Z] val]]} val)\n"
    "class C\n"
    "  fun f(x: R[T2 val]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  // Constraint-position alias with an internal nominal `&` propagates
  // intersection relevance.
  INVALID(
    "interface val K[Z: Any val]\n"
    "interface val T1\n"
    "interface val T2\n"
    "type ConIsect[A: Any val] is Array[(A & T1 val)] val\n"
    "type R[Z: Any val] is\n"
    "  (None | {[Y: ConIsect[Z]](Y): Array[R[K[Z] val]]} val)\n"
    "class C\n"
    "  fun f(x: R[T2 val]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  INVALID(
    "interface val T1\n"
    "  fun t1()\n"
    "interface val T2\n"
    "  fun t2()\n"
    "class val Bad\n"
    "type ConIsect[A: Any val] is Array[(A & T1 val)] val\n"
    "type R[A1: Any val, A2: Any val, A3: Any val] is\n"
    "  (None | (T1 val & T2 val) |\n"
    "    {[Y: ConIsect[A1]](Y): Array[R[A2, A3, A1]]} val)\n"
    "class C\n"
    "  fun f(x: R[T2 val, T2 val, Bad val]) => None\n" MAIN,
    KIND("Bad val", "a class"));

  // A constraint-position alias with a viewpoint inside a nominal type
  // propagates viewpoint relevance directly and through helper aliases.
  // Wrapping `X` in `Array[X]` stops the viewpoint after step 1 (valid for a
  // valid `&`, still rejected for an invalid `&`); growing `(X, U8)` keeps the
  // `&` exposed to `O->` at every step and hits the cutoff.
#define CON_VIEW(con_alias, step, arg) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "class val K\n" \
  "type ApplyView[O: K #read, X: Any #any] is O->X\n" \
  "type ConView[O: K #read, X: Any #any] is Array[O->X]\n" \
  "type WrapApply[O: K #read, X: Any #any] is Array[ApplyView[O, X]]\n" \
  "type R[O: K #read, X: Any #any] is\n" \
  "  (None | {[M: " con_alias "[O, X]](M): Array[R[O, " step "]]})\n" \
  "class C\n" \
  "  fun f(x: R[K box, " arg "]) => None\n" MAIN

  VALID(CON_VIEW("ConView", "Array[X]", "(I1 val & I2 val)"));
  VALID(CON_VIEW("WrapApply", "Array[X]", "(I1 val & I2 val)"));
  INVALID(CON_VIEW("ConView", "Array[X]", "(I1 iso & I2 ref)"),
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(CON_VIEW("WrapApply", "Array[X]", "(I1 iso & I2 ref)"),
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(CON_VIEW("ConView", "(X, U8)", "(I1 val & I2 val)"),
    "type alias expansion is too complex to check its intersection types");
  INVALID(CON_VIEW("WrapApply", "(X, U8)", "(I1 val & I2 val)"),
    "type alias expansion is too complex to check its intersection types");
#undef CON_VIEW

  // Unused type parameters of an alias stay irrelevant inside `&`, inside a
  // constraint, and when the unused argument contains `&`. Used parameters
  // still fail when a rotating argument makes `&` invalid.
#define PHANTOM_DEFS \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "class val K\n" \
  "class val Bad\n" \
  "type First[A: Any val, B: Any val] is A\n" \
  "type Drop[A: K #read, B: Any val] is A\n"

  VALID(PHANTOM_DEFS
    "type R1[X: Any val, G: Any val] is\n"
    "  (None | (First[X, G] & I1 val) | {(G): Array[R1[X, Array[G] val]]})\n"
    "type R2[X: K #read, G: Any val] is\n"
    "  (None | {[M: Drop[X, G]](M):\n"
    "    ((M->I1 iso & I2 val), Array[R2[X, Array[G] val]])})\n"
    "type R3[Z: Any val] is\n"
    "  (None | First[U8, (Z & I1 val)] | {(U8): Array[R3[Array[Z] val]]})\n"
    "class C\n"
    "  fun f1(x: R1[I2 val, U8]) => None\n"
    "  fun f2(x: R2[K val, U8]) => None\n"
    "  fun f3(x: R3[U8]) => None\n" MAIN);

  INVALID(PHANTOM_DEFS
    "type R1[X: Any val, Y: Any val, G: Any val] is\n"
    "  (None | (First[X, G] & I1 val) |\n"
    "    {(G): Array[R1[Y, X, Array[G] val]]})\n"
    "class C\n"
    "  fun f(x: R1[I2 val, Bad val, U8]) => None\n" MAIN,
    KIND("Bad val", "a class"));

  INVALID(PHANTOM_DEFS
    "type R2[X: K #read, Y: K #read, G: Any val] is\n"
    "  (None | {[M: Drop[X, G]](M):\n"
    "    ((M->I1 iso & I2 val), Array[R2[Y, X, Array[G] val]])})\n"
    "class C\n"
    "  fun f(x: R2[K val, K box, U8]) => None\n" MAIN,
    CAPS("I1 tag", "I2 val"));
#undef PHANTOM_DEFS

  // The constraint of a type argument that the alias doesn't use counts too.
#define PRIM_PHANTOM_DEFS \
  "class C\n" \
  "interface I1[Z: Any #any]\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type First[A: Any #any, B: (C val | C box)] is (A | Array[First[A, B]])\n" \
  "type FirstLam[B: (C val | C box)] is {(U8): Array[FirstLam[B]]} val\n"

  INVALID(PRIM_PHANTOM_DEFS
    "type R[G: (C val | C box), H: (C val | C box)] is\n"
    "  (None | (I1[First[U8, G]] val & I2 val) | {(U8): Array[R[H, G]]})\n"
    "primitive P\n"
    "  fun f(x: R[C val, this->C ref]) => None\n" MAIN,
    "type argument is outside its constraint");

  INVALID(PRIM_PHANTOM_DEFS
    "class val K\n"
    "  new val create() => None\n"
    "type R[T: K #read, G: (C val | C box), H: (C val | C box)] is\n"
    "  (None | (T->FirstLam[G] & I2 val) | {(U8): Array[R[T, H, G]]})\n"
    "primitive P\n"
    "  fun f[T: K #read](x: R[T, C val, this->C ref]) => None\n" MAIN,
    "type argument is outside its constraint");
#undef PRIM_PHANTOM_DEFS

  // An `&`-bearing alias appearing only inside the type arguments of a
  // recursive alias-lambda is still discovered and checked.
#define ARG_ONLY_ALIAS(arg) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "class val Bad\n" \
  "type Wrap[A: Any val] is (A & I1 val)\n" \
  "type R[X: Any val, Y: Any val] is\n" \
  "  (None | {(X): Array[R[Wrap[Y], I2 val]]} val)\n" \
  "class C\n" \
  "  fun f(x: R[U8, " arg "]) => None\n" MAIN

  VALID(ARG_ONLY_ALIAS("I2 val"));
  INVALID(ARG_ONLY_ALIAS("Bad val"), KIND("Bad val", "a class"));
#undef ARG_ONLY_ALIAS

  // A viewpoint on a lambda's local method type parameter outside `&` does not
  // mark the viewpoint origin or the method parameter's constraint relevant.
  VALID(
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "trait Base\n"
    "  new val create()\n"
    "class val Leaf is Base\n"
    "  new val create() => None\n"
    "class val K[Z: Base #read] is Base\n"
    "  new val create() => None\n"
    "type R[O: Base #read, G: Any val] is\n"
    "  (None | (I1 val & I2 val) |\n"
    "    {[M: G](O->M): Array[R[K[O] val, Array[G] val]]} val)\n"
    "class C\n"
    "  fun f(x: R[Leaf val, U8]) => None\n" MAIN);
}

TEST_F(IsectTest, AliasLambdaGrowingRelevantArgCutoff)
{
  INVALID(DEFS
    "interface val K[Z: Any val]\n"
    "type R[Z: Any val] is {((Z & T1 val)): K[R[K[Z] val]]} val\n"
    "class X\n"
    "  fun f(x: R[T2 val]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  // Each step doubles the type argument size, reaching the cutoff in few steps.
  INVALID(
    "interface val J[A: Any val]\n"
    "interface val I1\n"
    "type R[Z: Any val] is\n"
    "  (None | (J[Z] val & I1 val) | {(U8): Array[R[(Z, Z)]]}) \n"
    "class X\n"
    "  fun f(x: R[U8]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  // Reports the intersection error rather than the cutoff error.
  INVALID(
    "interface val K[Z: Any val]\n"
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "interface I3\n"
    "  fun i3()\n"
    "type R[Z: Any val, A1: Any #any, A2: Any #any, A3: Any #any,\n"
    "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any,\n"
    "  B5: Any #any] is\n"
    "  (None | (Z & I3 val) | ((A1 | B1) & I3 ref) |\n"
    "    {(U8): Array[R[K[Z] val, A2, A3, A1, B2, B3, B4, B5, B1]]})\n"
    "class X\n"
    "  fun f(x: R[I1 val, Any ref, Any ref, I1 ref,\n"
    "    Any ref, Any ref, Any ref, Any ref, I2 ref]) => None\n" MAIN,
    KIND("(I1 ref | I2 ref)", "a union type"));
}

// Cycles of 4, 5, and 7 (140 states) and 6! (720) permutations complete;
// 7! (5,040) permutations exceed the cutoff.
TEST_F(IsectTest, AliasLambdaHighPeriodRotationAndRelevantPermutations)
{
#define ROT457(last) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface I3\n" \
  "  fun i3()\n" \
  "type R[\n" \
  "  A1: Any #any, A2: Any #any, A3: Any #any, A4: Any #any,\n" \
  "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any, B5: Any #any,\n" \
  "  C1: Any #any, C2: Any #any, C3: Any #any, C4: Any #any, C5: Any #any,\n" \
  "  C6: Any #any, C7: Any #any] is\n" \
  "  (None | ((A1 | B1 | C1) & I3 ref) |\n" \
  "    {(U8): Array[R[A2, A3, A4, A1, B2, B3, B4, B5, B1,\n" \
  "      C2, C3, C4, C5, C6, C7, C1]]})\n" \
  "class X\n" \
  "  fun f(x: R[\n" \
  "    Any ref, Any ref, Any ref, I1 ref,\n" \
  "    Any ref, Any ref, Any ref, Any ref, " last ",\n" \
  "    Any ref, Any ref, Any ref, Any ref, Any ref, Any ref, I1 ref])\n" \
  "  => None\n" MAIN

  VALID(ROT457("I1 ref"));
  INVALID(ROT457("I2 ref"), KIND("(I1 ref | I2 ref)", "a union type"));
#undef ROT457

  VALID(
    "interface val J[A: Any #any]\n"
    "interface val I1\n"
    "type R[A: Any #any, B: Any #any, D: Any #any, E: Any #any,\n"
    "  F: Any #any, G: Any #any] is\n"
    "  (None | (J[A] val & I1 val) |\n"
    "    {(Array[R[B, A, D, E, F, G]]): Array[R[B, D, E, F, G, A]]})\n"
    "class X\n"
    "  fun f(x: R[U8, U16, U32, U64, I8, I16]) => None\n" MAIN);

#define PERM6(last) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface I3\n" \
  "  fun i3()\n" \
  "type R[A: Any #any, B: Any #any, D: Any #any, E: Any #any,\n" \
  "  F: Any #any, G: Any #any] is\n" \
  "  (None | ((A | B) & I3 ref) |\n" \
  "    {(Array[R[B, A, D, E, F, G]]): Array[R[B, D, E, F, G, A]]})\n" \
  "class X\n" \
  "  fun f(x: R[Any ref, Any ref, Any ref, Any ref, I1 ref, " last "])\n" \
  "  => None\n" MAIN

  VALID(PERM6("Any ref"));
  INVALID(PERM6("I2 ref"), KIND("(I1 ref | I2 ref)", "a union type"));
#undef PERM6

  INVALID(
    "interface val J[A: Any #any]\n"
    "interface val I1\n"
    "type R[A: Any #any, B: Any #any, D: Any #any, E: Any #any,\n"
    "  F: Any #any, G: Any #any, H: Any #any] is\n"
    "  (None | (J[A] val & I1 val) |\n"
    "    {(Array[R[B, A, D, E, F, G, H]]): Array[R[B, D, E, F, G, H, A]]})\n"
    "class X\n"
    "  fun f(x: R[U8, U16, U32, U64, I8, I16, I32]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");
}

TEST_F(IsectTest, AliasLambdaOrderIndependenceAtCutoff)
{
#define ORDER_DEFS \
  "interface val J[A: Any val]\n" \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type TooComplex[Z: Any val] is\n" \
  "  (None | (J[Z] val & I1 val) | {(U8): Array[TooComplex[(Z, Z)]]}) \n" \
  "type Good is (None | (I1 val & I2 val))\n" \
  "type Bad is (None | (I1 iso & I2 ref))\n"

  INVALID(ORDER_DEFS
    "type Wrap is (Array[TooComplex[U8]] | Array[Good])\n"
    "class C\n  fun f(x: Wrap) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");
  INVALID(ORDER_DEFS
    "type Wrap is (Array[Good] | Array[TooComplex[U8]])\n"
    "class C\n  fun f(x: Wrap) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  INVALID(ORDER_DEFS
    "type Wrap is (Array[TooComplex[U8]] | Array[Bad])\n"
    "class C\n  fun f(x: Wrap) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(ORDER_DEFS
    "type Wrap is (Array[Bad] | Array[TooComplex[U8]])\n"
    "class C\n  fun f(x: Wrap) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(ORDER_DEFS
    "type Wrap is (Array[TooComplex[U8]] | Array[TooComplex[U8]])\n"
    "class C\n  fun f(x: Wrap) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");
#undef ORDER_DEFS

  // Two sibling 6! relevant uses inside one non-lambda alias share one check
  // (1,440 states combined > 1,024) and still compile because each outermost
  // occurrence gets its own budget. A second use in the same orbit reuses the
  // cached states.
#define SIBLING_6_DEFS \
  "interface val J[A: Any #any]\n" \
  "interface val I1\n" \
  "type R[A: Any #any, B: Any #any, D: Any #any, E: Any #any,\n" \
  "  F: Any #any, G: Any #any] is\n" \
  "  (None | (J[A] val & I1 val) |\n" \
  "    {(Array[R[B, A, D, E, F, G]]): Array[R[B, D, E, F, G, A]]})\n"

  VALID(SIBLING_6_DEFS
    "type Wrap is (Array[R[U8, U16, U32, U64, I8, I16]] |\n"
    "  Array[R[I32, I64, F32, F64, U8, U16]])\n"
    "class X\n  fun f(x: Wrap) => None\n" MAIN);

  VALID(SIBLING_6_DEFS
    "type Wrap is (Array[R[U8, U16, U32, U64, I8, I16]] |\n"
    "  Array[R[U16, U8, U32, U64, I8, I16]])\n"
    "class X\n  fun f(x: Wrap) => None\n" MAIN);
#undef SIBLING_6_DEFS

  // An overflowed BFS does not cache its intermediate visited states as valid.
#define OVERFLOW_CACHE_DEFS \
  "interface val J[A: Any val]\n" \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type Blow[Z: Any val] is (None | (J[Z] val & I1 val) |\n" \
  "  {(U8): Array[Blow[(Z, Z, Z, Z, Z, Z, Z, Z)]]})\n" \
  "type Mid1 is {(U8): Array[Mid2]}\n" \
  "type Mid2 is {(U8): Array[Mid3]}\n" \
  "type Mid3 is {(U8): Array[Mid4]}\n" \
  "type Mid4 is {(U8): Array[Mid5]}\n" \
  "type Mid5 is {(U8): Array[BadLeaf]}\n" \
  "type BadLeaf is {((I1 iso & I2 ref)): None}\n" \
  "type Entry is {(U8): (Array[Blow[U8]] | Array[Mid1])}\n"

  INVALID(OVERFLOW_CACHE_DEFS
    "class C\n  fun f(x: Entry) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  INVALID(OVERFLOW_CACHE_DEFS
    "type Wrap is (Array[Entry] | Array[Mid1])\n"
    "class C\n  fun f(x: Wrap) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
#undef OVERFLOW_CACHE_DEFS

  // Blow overflows at depth 4 while Step1 reaches BadLeaf at depth 4; both
  // branch orders report the intersection error.
#define LEVEL_BOUNDARY(first, second, leaf) \
  "interface val J[A: Any val]\n" \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type Blow[Z: Any val] is (None | (J[Z] val & I1 val) |\n" \
  "  {(U8): Array[Blow[(Z, Z, Z, Z, Z, Z, Z, Z)]]})\n" \
  "type Step1 is {(U8): Array[Step2]}\n" \
  "type Step2 is {(U8): Array[Step3]}\n" \
  "type Step3 is {(U8): Array[" leaf "]}\n" \
  "type GoodLeaf is {((I1 val & I2 val)): None}\n" \
  "type BadLeaf is {((I1 iso & I2 ref)): None}\n" \
  "type Entry is {(U8): (Array[" first "] | Array[" second "])}\n" \
  "class C\n" \
  "  fun f(x: Entry) => None\n" MAIN

  INVALID(LEVEL_BOUNDARY("Blow[U8]", "Step1", "GoodLeaf"),
    "type alias expansion is too complex to check its intersection types");
  INVALID(LEVEL_BOUNDARY("Step1", "Blow[U8]", "GoodLeaf"),
    "type alias expansion is too complex to check its intersection types");
  INVALID(LEVEL_BOUNDARY("Blow[U8]", "Step1", "BadLeaf"),
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(LEVEL_BOUNDARY("Step1", "Blow[U8]", "BadLeaf"),
    NO_CAP("I1 iso", "I2 ref"));
#undef LEVEL_BOUNDARY

  // A written root larger than ISECT_LAMBDA_MAX_STATE_KEY_NODES (4096) can
  // revisit itself, still overflows on growth, and does not cache non-root
  // states that would overflow when started on their own.
  std::string big_tuple = "(U8";
  for(int i = 1; i < 800; i++)
    big_tuple += ", U8";
  big_tuple += ")";

  std::string big_cyclic =
    "interface val J[A: Any val]\n"
    "interface val I1\n"
    "type R[Z: Any val] is (None | {((J[Z] val & I1 val)): Array[R[Z]]})\n"
    "class C\n"
    "  fun f(x: R[" + big_tuple + "]) => None\n" MAIN;
  VALID(big_cyclic.c_str());

  std::string big_grow =
    "interface val J[A: Any val]\n"
    "interface val I1\n"
    "type R[Z: Any val] is\n"
    "  (None | {((J[Z] val & I1 val)): Array[R[Array[Z] val]]})\n"
    "class C\n"
    "  fun f(x: R[" + big_tuple + "]) => None\n" MAIN;
  INVALID(big_grow.c_str(),
    "type alias expansion is too complex to check its intersection types");

  std::string big_nocache_defs =
    "interface val J[A: Any val]\n"
    "interface val I1\n"
    "type BigRoot[Z: Any val] is\n"
    "  (None | {((J[Z] val & I1 val)): Array[SmallMid]})\n"
    "type SmallMid is (None | {(U8): Array[BigRoot[" + big_tuple + "]]})\n";
  std::string big_nocache_1 = big_nocache_defs +
    "type Wrap is (Array[BigRoot[" + big_tuple + "]] | Array[SmallMid])\n"
    "class C\n  fun f(x: Wrap) => None\n" MAIN;
  std::string big_nocache_2 = big_nocache_defs +
    "type Wrap is (Array[SmallMid] | Array[BigRoot[" + big_tuple + "]])\n"
    "class C\n  fun f(x: Wrap) => None\n" MAIN;
  INVALID(big_nocache_1.c_str(),
    "type alias expansion is too complex to check its intersection types");
  INVALID(big_nocache_2.c_str(),
    "type alias expansion is too complex to check its intersection types");
}

TEST_F(IsectTest, AliasLambdaIrrelevantArgWithInvalidIsect)
{
#define IRREL_ARG(first, second) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type Bad is (None | (I1 iso & I2 ref))\n" \
  "type R[G: Any #any] is\n" \
  "  (None | (I1 val & I2 val) | {(Array[G]): Array[R[Array[G]]]})\n" \
  "type Entry is {(U8): (Array[" first "] | Array[" second "])}\n" \
  "class X\n" \
  "  fun f(x: Entry) => None\n" MAIN

  INVALID(IRREL_ARG("R[U8]", "R[(I1 iso & I2 ref)]"),
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(IRREL_ARG("R[(I1 iso & I2 ref)]", "R[U8]"),
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(IRREL_ARG("R[U8]", "R[Bad]"), NO_CAP("I1 iso", "I2 ref"));
  INVALID(IRREL_ARG("R[Bad]", "R[U8]"), NO_CAP("I1 iso", "I2 ref"));
#undef IRREL_ARG
}

// Type parameters on the left or right of `->` (directly or through helper
// aliases) stay relevant to intersection checking.
TEST_F(IsectTest, AliasLambdaParamUnderArrow)
{
#define ARROW_DEFS \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "class val K\n" \
  "type V is (None | (I1 iso & I2 ref) | Array[val->V])\n" \
  "type AliasV is V\n" \
  "type ApplyView[O: K #read, X: Any #any] is O->X\n" \
  "type Id[A: Any #any] is A\n" \
  "type BoxA[A: Any #any] is Array[A]\n"

#define DIRECT_ARROW(last) \
  ARROW_DEFS \
  "type R[O: K #read, P: K #read, Q: K #read] is\n" \
  "  (None | {(Array[O->V]): Array[R[P, Q, O]]})\n" \
  "class C\n" \
  "  fun f(x: R[K val, K val, " last "]) => None\n" MAIN

  VALID(DIRECT_ARROW("K val"));
  INVALID(DIRECT_ARROW("K box"), CAPS("I1 tag", "I2 box"));
#undef DIRECT_ARROW

#define HELPER_ARROW(body, use) \
  ARROW_DEFS \
  "type R[O: K #read, P: K #read, Q: K #read] is\n" \
  "  (None | {(Array[" body "]): Array[R[P, Q, O]]})\n" \
  "class C\n" \
  "  fun f(x: " use ") => None\n" MAIN

  VALID(HELPER_ARROW("ApplyView[O, V]", "R[K val, K val, K val]"));
  INVALID(HELPER_ARROW("ApplyView[O, V]", "R[K val, K val, K box]"),
    CAPS("I1 tag", "I2 box"));

  VALID(HELPER_ARROW("O->Id[V]", "R[K val, K val, K val]"));
  INVALID(HELPER_ARROW("O->Id[V]", "R[K val, K val, K box]"),
    CAPS("I1 tag", "I2 box"));

  VALID(HELPER_ARROW("O->AliasV", "R[K val, K val, K val]"));
  INVALID(HELPER_ARROW("O->AliasV", "R[K val, K val, K box]"),
    CAPS("I1 tag", "I2 box"));
#undef HELPER_ARROW

  // Recursive `&`-free alias with a parameter under `->`: skipped when type
  // arguments have no top-level `&`; checked when a type argument exposes `&`
  // to `->` (and terminates once wrapped in `Array[X]`, while growing `(X, U8)`
  // keeps `&` exposed and hits the cutoff).
#define GROW_ARROW(body, step, arg) \
  ARROW_DEFS \
  "type R[O: K #read, X: Any #any] is\n" \
  "  (None | {(Array[" body "]): Array[R[O, " step "]]})\n" \
  "class C\n" \
  "  fun f(x: R[K box, " arg "]) => None\n" MAIN

  VALID(GROW_ARROW("ApplyView[O, X]", "Array[X]", "U8"));
  VALID(GROW_ARROW("ApplyView[O, X]", "Array[X]", "(I1 val & I2 val)"));
  VALID(GROW_ARROW("O->Id[X]", "Array[X]", "(I1 val & I2 val)"));
  INVALID(GROW_ARROW("ApplyView[O, X]", "Array[X]", "(I1 iso & I2 ref)"),
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(GROW_ARROW("O->Id[X]", "Array[X]", "(I1 iso & I2 ref)"),
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(GROW_ARROW("ApplyView[O, X]", "(X, U8)", "(I1 val & I2 val)"),
    "type alias expansion is too complex to check its intersection types");
  INVALID(GROW_ARROW("O->Id[X]", "(X, U8)", "(I1 val & I2 val)"),
    "type alias expansion is too complex to check its intersection types");
  VALID(GROW_ARROW("O->BoxA[X]", "(X, U8)", "(I1 val & I2 val)"));
#undef GROW_ARROW

  // An irrelevant `&` type argument does not trigger BFS on an `&`-free
  // alias-lambda with `->`, while an invalid irrelevant `&` still fails.
#define GROW_ARROW_IRREL(irrel) \
  ARROW_DEFS \
  "type R[O: K #read, X: Any #any, Irrel: Any #any] is\n" \
  "  (None | {(Array[ApplyView[O, X]], Irrel):\n" \
  "    Array[R[O, Array[X], Irrel]]})\n" \
  "class C\n" \
  "  fun f(x: R[K box, U8, " irrel "]) => None\n" MAIN

  VALID(GROW_ARROW_IRREL("(I1 val & I2 val)"));
  INVALID(GROW_ARROW_IRREL("(I1 iso & I2 ref)"), NO_CAP("I1 iso", "I2 ref"));
#undef GROW_ARROW_IRREL

  // Recursive `&`-bearing alias passed as a type argument to an `&`-free
  // alias-lambda with `->`, and to an `&`-free recursive non-lambda alias.
  VALID(
    ARROW_DEFS
    "type W is (None | (I1 val & I2 val) | Array[W])\n"
    "type R[O: K #read, X: Any #any] is\n"
    "  (None | {(Array[ApplyView[O, X]]): Array[R[O, Array[X]]]})\n"
    "class C\n"
    "  fun f(x: R[K box, W]) => None\n" MAIN);

  INVALID(
    ARROW_DEFS
    "type W is (None | (I1 val & I2 val) | Array[W])\n"
    "type R[O: K #read, X: Any #any] is\n"
    "  (None | {(Array[ApplyView[O, X]]): Array[R[O, (X, U8)]]})\n"
    "class C\n"
    "  fun f(x: R[K box, W]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  INVALID(
    ARROW_DEFS
    "type Box[X: Any #any] is (None | X | Array[Box[X]])\n"
    "class C\n"
    "  fun f(x: Box[V]) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));

  // A viewpoint stops at a nominal type, both directly and through aliases.
  VALID(
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "trait Base\n"
    "  new val create()\n"
    "class val Leaf is Base\n"
    "  new val create() => None\n"
    "class val K[Z: Base #read] is Base\n"
    "  new val create() => None\n"
    "type BoxedIsect is Array[(I1 val & I2 val)]\n"
    "type Box[A: Any #any] is Array[A]\n"
    "type R1[Z: Base #read] is\n"
    "  (None | {(Z->Array[(I1 val & I2 val)]): Array[R1[K[Z] val]]} val)\n"
    "type R2[Z: Base #read] is\n"
    "  (None | {(Z->BoxedIsect): Array[R2[K[Z] val]]} val)\n"
    "type R3[Z: Base #read] is\n"
    "  (None | {(Z->Box[(I1 val & I2 val)]): Array[R3[K[Z] val]]} val)\n"
    "class C\n"
    "  fun f1(x: R1[Leaf val]) => None\n"
    "  fun f2(x: R2[Leaf val]) => None\n"
    "  fun f3(x: R3[Leaf val]) => None\n" MAIN);
#undef ARROW_DEFS
}

// Viewpoint parameters on recursive alias-lambdas stay inactive when neither
// side exposes a top-level `&`, and stay active whenever a top-level `&`
// reaches a viewpoint.
TEST_F(IsectTest, AliasLambdaViewpointRelevance)
{
#define VP_DEFS \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "trait Base\n" \
  "  new val create()\n" \
  "class val Leaf[T: Any #any] is Base\n" \
  "  new val create() => None\n" \
  "class val PlainLeaf is Base\n" \
  "  new val create() => None\n" \
  "class K\n" \
  "type Id[T: Any #any] is T\n" \
  "type Both is (I1 iso & I2 ref)\n" \
  "type Wrap[T: Any #any] is Array[T]\n" \
  "type Maybe[T: Any #any] is (None | T)\n" \
  "type ApplyK[O: K #read, X: Any #any] is O->X\n"

  // Intersection already inside a nominal type on an `&`-free alias-lambda
  // with a viewpoint (both origin and RHS, and through wrapper/transparent
  // aliases).
  VALID(
    VP_DEFS
    "type R1[O: Base #read, X: Any #any] is\n"
    "  (None | {(O->X): Array[R1[O, Array[X]]]} val)\n"
    "type R2[O: Base #read, X: Any #any] is\n"
    "  (None | {(O->X): Array[R2[O, Array[X]]]} val)\n"
    "class C\n"
    "  fun f1(x: R1[Leaf[(I1 val & I2 val)] val, U8]) => None\n"
    "  fun f2(x: R2[Leaf[U8] val, Array[(I1 val & I2 val)]]) => None\n"
    "  fun f3(x: R2[Leaf[U8] val, Wrap[(I1 val & I2 val)]]) => None\n" MAIN);

  // Top-level `&` on RHS (directly, through transparent alias, or under an
  // arrow type argument) stays active in BFS and hits cutoff when a tuple
  // keeps it exposed to `O->`.
  INVALID(
    VP_DEFS
    "type R[O: K #read, X: Any #any] is\n"
    "  (None | {(O->X): Array[R[O, (X, U8)]]} val)\n"
    "class C\n"
    "  fun f(x: R[K box, (I1 val & I2 val)]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  INVALID(
    VP_DEFS
    "type R[O: K #read, X: Any #any] is\n"
    "  (None | {(O->X): Array[R[O, (X, U8)]]} val)\n"
    "class C\n"
    "  fun f(x: R[K box, Maybe[(I1 val & I2 val)]]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  INVALID(
    VP_DEFS
    "type W is (None | (I1 val & I2 val) | Array[W])\n"
    "type R[O: K #read, X: Any #any] is\n"
    "  (None | {(O->X): Array[R[O, (X, U8)]]} val)\n"
    "class C\n"
    "  fun f[A: K #read](x: R[K box, A->W]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  // Growing parameter under a viewpoint beside an unrelated `&` (growing
  // RHS, growing LHS, and two RHS params where one has a top-level `&` and
  // the other grows harmlessly).
  VALID(
    VP_DEFS
    "type R3[O: Base #read, G: Any #any] is\n"
    "  (None | (I1 val & I2 val) | {(O->G): Array[R3[O, Array[G]]]} val)\n"
    "type R4[O: Base #read, G: Any #any] is\n"
    "  (None | (I1 val & I2 val) | {(O->G): Array[R4[Leaf[O] val, G]]} val)\n"
    "type R5[O: Base #read, G1: Any #any, G2: Any #any] is\n"
    "  (None | (I1 val & I2 val) |\n"
    "    {(O->G1, O->G2): Array[R5[O, G1, Array[G2]]]} val)\n"
    "class C\n"
    "  fun f3(x: R3[PlainLeaf val, U8]) => None\n"
    "  fun f4(x: R4[Leaf[U8] val, U8]) => None\n"
    "  fun f5(x: R5[PlainLeaf val, (I1 val & I2 val), U8]) => None\n" MAIN);

  // Top-level `&` under the viewpoint beside an unrelated `&` stays active in
  // BFS when a tuple keeps the `&` exposed.
  INVALID(
    VP_DEFS
    "type R3[O: Base #read, G: Any #any] is\n"
    "  (None | (I1 val & I2 val) | {(O->G): Array[R3[O, (G, U8)]]} val)\n"
    "class C\n"
    "  fun f(x: R3[PlainLeaf val, (I1 val & I2 val)]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  // Cross-parameter propagation through a callee alias when one side receives
  // a static `&`.
  VALID(
    VP_DEFS
    "type R1[A: K #read] is (None | {(Array[ApplyK[A, Both]])} val)\n"
    "class C\n"
    "  fun f(x: R1[K val]) => None\n" MAIN);

  INVALID(
    VP_DEFS
    "type R1[A: K #read] is (None | {(Array[ApplyK[A, Both]])} val)\n"
    "class C\n"
    "  fun f(x: R1[K box]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));

  // Nested arrows `A -> (B -> Both)` and `A -> ApplyK[B, Both]` keep both
  // origins active.
  VALID(
    VP_DEFS
    "type R1[A: K #read, B: K #read] is\n"
    "  (None | {(Array[A->(B->Both)])} val)\n"
    "type R2[A: K #read, B: K #read] is\n"
    "  (None | {(Array[A->ApplyK[B, Both]])} val)\n"
    "class C\n"
    "  fun f1(x: R1[K val, K ref]) => None\n"
    "  fun f2(x: R2[K val, K ref]) => None\n" MAIN);

  INVALID(
    VP_DEFS
    "type R1[A: K #read, B: K #read] is\n"
    "  (None | {(Array[A->(B->Both)])} val)\n"
    "class C\n"
    "  fun f(x: R1[K box, K ref]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));

  INVALID(
    VP_DEFS
    "type R2[A: K #read, B: K #read] is\n"
    "  (None | {(Array[A->ApplyK[B, Both]])} val)\n"
    "class C\n"
    "  fun f(x: R2[K box, K ref]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));

  // Method-local arrow-LHS constraint chains (direct and through constraint
  // aliases) propagate `param_arrow_lhs` to the enclosing alias parameter
  // without forcing growing origins active when `X` has no top-level `&`.
  VALID(
    VP_DEFS
    "type R[O: Base #read, X: Any #any] is\n"
    "  (None | (I1 val & I2 val) |\n"
    "    {[M1: O, M2: Id[M1]](M2->X): Array[R[Leaf[O] val, Array[X]]]} val)\n"
    "class C\n"
    "  fun f(x: R[Leaf[U8] val, U8]) => None\n" MAIN);

  VALID(
    VP_DEFS
    "type R[O: K #read] is (None | {[M: Id[O]](Array[M->Both])} val)\n"
    "class C\n"
    "  fun f(x: R[K val]) => None\n" MAIN);

  INVALID(
    VP_DEFS
    "type R[O: K #read] is (None | {[M: Id[O]](Array[M->Both])} val)\n"
    "class C\n"
    "  fun f(x: R[K box]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));

  INVALID(
    VP_DEFS
    "type R[O1: Base #read, O2: Base #read, X: Any #any] is\n"
    "  (None | {[M1: O1, M2: Id[M1]](Array[M2->X]):\n"
    "    Array[R[Leaf[O1] val, O2, X]]} val)\n"
    "class C\n"
    "  fun f(x: R[Leaf[U8] val, PlainLeaf val, (I1 val & I2 val)]) => None\n"
    MAIN,
    "type alias expansion is too complex to check its intersection types");

  // Positional `TK_NONE` placeholders distinguish states with different active
  // masks of equal popcount in `checked_roots` and `bfs.visited`.
  VALID(
    VP_DEFS
    "type R[O: K #read, G1: Any #any, G2: Any #any] is\n"
    "  (None | {(O->G1, O->G2): Array[R[O, U8, (G2, U8)]]} val)\n"
    "class C\n"
    "  fun f(x: (Array[R[K val, (I1 val & I2 val), U8]] |\n"
    "    Array[R[K val, (I1 val & I2 val), U8]])) => None\n" MAIN);

  INVALID(
    VP_DEFS
    "type R[O: K #read, G1: Any #any, G2: Any #any] is\n"
    "  (None | {(O->G1, O->G2): Array[R[O, U8, (G2, U8)]]} val)\n"
    "class C\n"
    "  fun f(x: (Array[R[K val, (I1 val & I2 val), U8]] |\n"
    "    Array[R[K val, U8, (I1 val & I2 val)]])) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  INVALID(
    VP_DEFS
    "type R[O: K #read, G1: Any #any, G2: Any #any] is\n"
    "  (None | {(O->G1, O->G2):\n"
    "    (Array[R[O, U8, G1]] | Array[R[O, U8, (G2, U8)]])} val)\n"
    "class C\n"
    "  fun f(x: R[K val, (I1 val & I2 val), U8]) => None\n" MAIN,
    "type alias expansion is too complex to check its intersection types");

  // More than 16 type parameters exercises pool allocation for `active` and
  // `arg_top` on both early-return and BFS-entered paths.
  VALID(
    VP_DEFS
    "type R17[O: Base #read, G: Any #any,\n"
    "  P1: Any #any, P2: Any #any, P3: Any #any, P4: Any #any, P5: Any #any,\n"
    "  P6: Any #any, P7: Any #any, P8: Any #any, P9: Any #any, P10: Any #any,\n"
    "  P11: Any #any, P12: Any #any, P13: Any #any, P14: Any #any,\n"
    "  P15: Any #any] is\n"
    "  (None | {(O->G): Array[R17[O, Array[G],\n"
    "    P1, P2, P3, P4, P5, P6, P7, P8, P9, P10, P11, P12, P13, P14, P15]]}\n"
    "    val)\n"
    "type R17I[O: Base #read, G: Any #any,\n"
    "  P1: Any #any, P2: Any #any, P3: Any #any, P4: Any #any, P5: Any #any,\n"
    "  P6: Any #any, P7: Any #any, P8: Any #any, P9: Any #any, P10: Any #any,\n"
    "  P11: Any #any, P12: Any #any, P13: Any #any, P14: Any #any,\n"
    "  P15: Any #any] is\n"
    "  (None | (I1 val & I2 val) | {(O->G): Array[R17I[O, Array[G],\n"
    "    P1, P2, P3, P4, P5, P6, P7, P8, P9, P10, P11, P12, P13, P14, P15]]}\n"
    "    val)\n"
    "class C\n"
    "  fun f1(x: R17[Leaf[(I1 val & I2 val)] val, U8,\n"
    "    U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8])\n"
    "    => None\n"
    "  fun f2(x: R17I[PlainLeaf val, U8,\n"
    "    U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8, U8])\n"
    "    => None\n" MAIN);
#undef VP_DEFS
}

TEST_F(IsectTest, AliasLambdaViewedAndUnviewedMemoIsolation)
{
#define VIEW_UNVIEW(first, second) \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "type H is (None | (I1 iso & I2 ref) | Array[val->H])\n" \
  "type L is {(Array[" first "]): Array[" second "]}\n" \
  "class C\n" \
  "  fun f(x: L) => None\n" MAIN

  INVALID(VIEW_UNVIEW("val->H", "H"), NO_CAP("I1 iso", "I2 ref"));
  INVALID(VIEW_UNVIEW("H", "val->H"), NO_CAP("I1 iso", "I2 ref"));
#undef VIEW_UNVIEW

  // Pre-viewpoint alias checks report the unviewed error before post-viewpoint
  // checks run.
  const char* pre_view_src =
    "interface I1\n"
    "  fun i1()\n"
    "class RefClass\n"
    "type Bad is (None | (RefClass ref & I1 ref))\n"
    "type R is (None | Bad | Array[val->R])\n"
    "class C\n"
    "  fun f(x: Array[val->R]) => None\n" MAIN;
  INVALID(pre_view_src, KIND("RefClass ref", "a class"));
}

TEST_F(IsectTest, IsectTypesValidAtCutoffReportsNoErrors)
{
  const char* src =
    "interface val J[A: Any val]\n"
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "type TooComplex[Z: Any val] is\n"
    "  (None | (J[Z] val & I1 val) | {(U8): Array[TooComplex[(Z, Z)]]}) \n"
    "type Bad is (None | (I1 iso & I2 ref))\n"
    "type OnlyCutoff is Array[TooComplex[U8]]\n"
    "type CutoffAndBad is (Array[TooComplex[U8]] | Array[Bad])\n"
    "class C\n"
    "  fun f(a: OnlyCutoff, b: CutoffAndBad) => None\n" MAIN;

  DO(test_compile(src, "flatten"));
  ast_t* a_type = type_of("a");
  ast_t* b_type = type_of("b");
  ASSERT_NE(a_type, (void*)NULL);
  ASSERT_NE(b_type, (void*)NULL);

  ASSERT_TRUE(isect_types_valid(a_type, &opt));
  ASSERT_EQ(errors_get_count(opt.check.errors), (size_t)0);

  ASSERT_FALSE(isect_types_valid(b_type, &opt));
  ASSERT_EQ(errors_get_count(opt.check.errors), (size_t)0);
}

// Each check makes its own copies of the type parameters of the lambda types. A
// later copy can get the address of an earlier one that had another constraint,
// and an unfold from the earlier check isn't right for it. In Good, X is a val
// or a box, and W[X]! is X->I1 iso. In Bad, X can be a ref too, and W[X]! keeps
// the !, so the intersection isn't valid.
TEST_F(IsectTest, ChecksInOneUnfoldScopeDontShareLambdaTypeParameters)
{
  const char* src =
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "interface Mk\n"
    "  new create()\n"
    "type W[A: Mk #any] is A->I1 iso\n"
    "type Good[Z] is (None |\n"
    "  {[X: (Mk #any & (Mk val | Mk box))]((W[X]! & X->I2 iso)):\n"
    "    Good[Z]} val)\n"
    "type Bad[Z] is (None |\n"
    "  {[X: Mk #read]((W[X]! & X->I2 iso)): Bad[Z]} val)\n"
    "class C\n"
    "  fun f(a: Good[U8], b: Bad[U8]) => None\n" MAIN;

  // The expr pass reports Bad.
  DO(test_compile(src, "traits"));
  ast_t* good = type_of("a");
  ast_t* bad = type_of("b");
  ASSERT_NE(good, (void*)NULL);
  ASSERT_NE(bad, (void*)NULL);

  // An address comes back after a few checks. Each type has a series of checks,
  // so that an address comes back for the other type too.
  size_t wrong = 0;
  unfold_scope_begin();

  for(size_t i = 0; i < 200; i++)
  {
    bool is_good = ((i / 40) % 2) == 0;

    if(isect_types_valid(is_good ? good : bad, &opt) != is_good)
      wrong++;
  }

  unfold_scope_end();
  EXPECT_EQ(wrong, (size_t)0);
}

// Adds the viewpoints that a walk visits to a map. The key is the constraint of
// the type parameter on the left side.
static bool collect_viewpoints(ast_t* node, alias_part_t part,
  pass_opt_t* opt, void* ctx)
{
  if((part == ALIAS_PART_TYPE) && (ast_id(node) == TK_ARROW) &&
    (ast_id(ast_child(node)) == TK_TYPEPARAMREF))
  {
    ast_t* def = (ast_t*)ast_data(ast_child(node));
    std::string constraint = ast_print_type(ast_childidx(def, 1), opt->strtab);
    (*(std::map<std::string, std::set<std::string>>*)ctx)[constraint].insert(
      ast_print_type(node, opt->strtab));
  }

  return true;
}

// As in ChecksInOneUnfoldScopeDontShareLambdaTypeParameters, for walks through
// aliases. W[X]! is the same for each X that has the same constraint.
TEST_F(IsectTest, WalksInOneUnfoldScopeDontShareLambdaTypeParameters)
{
  const char* src =
    "interface I1\n"
    "  fun i1()\n"
    "interface Mk\n"
    "  new create()\n"
    "type W[A: Mk #any] is A->I1 iso\n"
    "type Some[Z] is (None |\n"
    "  {[X: (Mk #any & (Mk val | Mk box))](W[X]!): Some[Z]} val)\n"
    "type Each[Z] is (None | {[X: Mk #read](W[X]!): Each[Z]} val)\n"
    "class C\n"
    "  fun f(a: Some[U8], b: Each[U8]) => None\n" MAIN;

  DO(test_compile(src, "traits"));
  ast_t* types[] = {type_of("a"), type_of("b")};
  std::map<std::string, std::set<std::string>> found;
  unfold_scope_begin();

  for(size_t i = 0; i < 200; i++)
  {
    ASSERT_TRUE(walk_alias_descendants(types[(i / 40) % 2], NULL, &opt,
      collect_viewpoints, &found));
  }

  unfold_scope_end();
  std::map<std::string, std::set<std::string>> expected = {
    {"(Mk #any & (Mk val | Mk box))", {"X #read->I1 iso"}},
    {"Mk #read", {"(X #read->I1 iso)!"}}};
  EXPECT_EQ(found, expected);
}

// Deep non-lambda recursive aliases with `&` compile without stack overflow
// and still report deep invalid intersections.
TEST_F(IsectTest, DeepNonLambdaRecursiveAliasWithIsect)
{
  VALID(
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "type P[A: Any #any, B: Any #any, C: Any #any, D: Any #any,\n"
    "  E: Any #any, F: Any #any] is\n"
    "  (None | (I1 val & I2 val) |\n"
    "    Array[P[B, A, C, D, E, F]] | Array[P[B, C, D, E, F, A]])\n"
    "class X\n"
    "  fun f(x: P[U8, U16, U32, U64, I8, I16]) => None\n" MAIN);

  INVALID(
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "interface I3\n"
    "  fun i3()\n"
    "type P[\n"
    "  A1: Any #any, A2: Any #any, A3: Any #any, A4: Any #any,\n"
    "  B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any, B5: Any #any,\n"
    "  C1: Any #any, C2: Any #any, C3: Any #any, C4: Any #any, C5: Any #any,\n"
    "  C6: Any #any, C7: Any #any] is\n"
    "  (None | ((A1 | B1 | C1) & I3 ref) |\n"
    "    Array[P[A2, A3, A4, A1, B2, B3, B4, B5, B1,\n"
    "      C2, C3, C4, C5, C6, C7, C1]])\n"
    "class X\n"
    "  fun f(x: P[\n"
    "    Any ref, Any ref, Any ref, I1 ref,\n"
    "    Any ref, Any ref, Any ref, Any ref, I2 ref,\n"
    "    Any ref, Any ref, Any ref, Any ref, Any ref, Any ref, I1 ref])\n"
    "  => None\n" MAIN,
    KIND("(I1 ref | I2 ref)", "a union type"));
}

// Viewpoints that fold a union into a single type inside an alias, plus
// soundness and memo-isolation checks for viewed aliases.
TEST_F(IsectTest, ViewedAliasWithFoldedUnion)
{
#define VIEW_DEFS \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface SubI1 is I1\n" \
  "  fun subi1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface J\n" \
  "  fun j()\n" \
  "class C is I1\n" \
  "  fun i1() => None\n" \
  "class val K\n" \
  "type Either is (J iso | J ref)\n" \
  "type Both[A: Any #any, B: Any #any] is (A & B)\n" \
  "type WithI[A: Any #any] is (I1 ref & A)\n" \
  "type Same[A: Any #any] is (A & A)\n" \
  "type Wrap[A: Any #any] is val->A\n" \
  "type BoxWrap[A: Any #any] is box->A\n" \
  "type AliasT[A: K #read] is A\n" \
  "type N is (None | Array[val->N])\n"

#define VIEW_USE(body) VIEW_DEFS "class X\n" body MAIN

  // ponylang/ponyc#9388: val-> folds (J iso | J ref) to J val, and box-> folds
  // (J iso | J ref) to (J tag | J box) = J tag. Unions whose members share a
  // supertype also fold when capabilities align (SubI1 <: I1, C <: I1),
  // including when that supertype is a deferred viewpoint over a foldable
  // union.
  VALID(VIEW_USE("  fun f(x: val->WithI[Either]) => None\n"));
  VALID(VIEW_USE(
    "  fun f(x: val->Both[(SubI1 iso | I1 ref), I2 iso]) => None\n"));
  VALID(VIEW_USE(
    "  fun f(x: val->Both[(C iso | I1 ref), I2 iso]) => None\n"));
  VALID(VIEW_USE(
    "  fun f(x: val->Both[(ref->(I1 iso | I1 ref) | SubI1 box), I2 iso])\n"
    "  => None\n"));
  VALID(VIEW_USE(
    "  fun f(x: val->Both[(SubI1 box | ref->(I1 iso | I1 ref)), I2 iso])\n"
    "  => None\n"));
  INVALID(VIEW_USE("  fun f(x: val->WithI[(I2 iso | J ref)]) => None\n"),
    KIND("(I2 val | J val)", "a union type"));
  INVALID(VIEW_USE(
    "  fun f(x: ref->Both[(SubI1 iso | I1 ref), I2 ref]) => None\n"),
    KIND("(SubI1 iso | I1 ref)", "a union type"));
  INVALID(VIEW_USE(
    "  fun f(x: val->Both[(C iso | C ref), I2 iso]) => None\n"),
    KIND("(C iso | C ref)", "a class"));
  INVALID(VIEW_USE(
    "  fun f(x: val->Both[(C iso | K ref), I2 iso]) => None\n"),
    KIND("(C iso | K ref)", "a union type"));
  INVALID(VIEW_USE(
    "  fun f[T: C #read](x: val->Both[(T | C iso), I2 iso]) => None\n"),
    KIND("(T #read | C iso)", "a class"));
  INVALID(VIEW_USE("  fun f(x: box->WithI[Either]) => None\n"),
    CAPS("I1 box", "J tag"));
  INVALID(VIEW_USE("  fun f(x: ref->WithI[Either]) => None\n"),
    KIND("(J iso | J ref)", "a union type"));
  INVALID(VIEW_USE("  fun f(x: this->WithI[Either]) => None\n"),
    KIND("(this->J iso | this->J ref)", "a union type"));

  VALID(VIEW_USE("  fun f(x: val->Same[Either]) => None\n"));
  VALID(VIEW_USE("  fun f(x: box->Same[Either]) => None\n"));
  INVALID(VIEW_USE("  fun f(x: ref->Same[Either]) => None\n"),
    KIND("(J iso | J ref)", "a union type"));
  INVALID(VIEW_USE("  fun f(x: this->Same[Either]) => None\n"),
    KIND("(this->J iso | this->J ref)", "a union type"));

  // Nested arrows, alias helpers, type-parameter and alias viewpoints,
  // kept arrow in typearg, and ephemeral isolated tuple downgrade.
  VALID(VIEW_USE("  fun f(x: val->(ref->WithI[Either])) => None\n"));
  VALID(VIEW_USE("  fun f(x: ref->(val->WithI[Either])) => None\n"));
  INVALID(VIEW_USE("  fun f(x: ref->(box->WithI[Either])) => None\n"),
    CAPS("I1 box", "J tag"));
  VALID(VIEW_USE("  fun f(x: ref->Wrap[WithI[Either]]) => None\n"));
  VALID(VIEW_USE("  fun f(x: val->BoxWrap[Same[Either]]) => None\n"));
  VALID(VIEW_USE("  fun f[T: K val](x: T->WithI[Either]) => None\n"));
  VALID(VIEW_USE("  fun f[T: K val](x: AliasT[T]->WithI[Either]) => None\n"));
  VALID(VIEW_USE("  fun f(x: Array[val->(WithI[Either] | N)]) => None\n"));
  VALID(VIEW_DEFS
    "type IsoView[T: K #any] is T^->(WithI[(J iso | J val)], String ref)\n"
    "class X\n  fun f(x: IsoView[K iso]) => None\n" MAIN);

  // Non-alias reducible arrow and recursive alias unchanged by a viewpoint as
  // intersection members.
  VALID(VIEW_DEFS
    "type B2 is (val->(I1 iso | I1 ref) & I2 val)\n"
    "class X\n  fun f(x: B2) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "type BadB is (val->(C ref & I2 box) & I1 val)\n"
    "class X\n  fun f(x: BadB) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(VIEW_DEFS
    "type R is (None | Array[R] val)\n"
    "type Bad1 is (val->(R val) & I1 val)\n"
    "class X\n  fun f(x: Bad1) => None\n" MAIN,
    KIND("(None val | Array[R] val)", "a union type"));
  INVALID(VIEW_DEFS
    "type R is (None | Array[R] val)\n"
    "type Bad2 is (val->R & val->R)\n"
    "class X\n  fun f(x: Bad2) => None\n" MAIN,
    KIND("(None val | Array[R] val)", "a union type"));
  INVALID(VIEW_DEFS
    "type R is (None | Array[R] val)\n"
    "class X\n  fun f(x: Array[(val->(R val) & I1 val)]) => None\n" MAIN,
    KIND("(None val | Array[R] val)", "a union type"));
  VALID(VIEW_DEFS
    "type R is {(): (R | None)} val\n"
    "type Good is (val->R & I1 val)\n"
    "class X\n  fun f(x: Good) => None\n" MAIN);

  // Nominal type argument holding a collapsed 1-member intersection.
  VALID(VIEW_DEFS
    "trait T1[A: Any #any]\n"
    "  fun t1()\n"
    "trait T2\n"
    "  fun t2()\n"
    "class X\n"
    "  fun f(x: ref->Both[T1[Same[J ref]] ref, T2 ref]) => None\n"
    "  fun g[T: K val](x: T->Both[T1[Same[J ref]] ref, T2 ref]) => None\n"
    MAIN);
  INVALID(VIEW_DEFS
    "trait T1[A: Any #any]\n"
    "  fun t1()\n"
    "trait T2\n"
    "  fun t2()\n"
    "class X\n"
    "  fun f(x: ref->Both[T1[Same[C ref]] ref, T2 ref]) => None\n" MAIN,
    KIND("C ref", "a class"));

  // Both capabilities and kinds are checked on an inner arrow's left side,
  // for both a direct nominal argument and an alias to that nominal type.
  INVALID(VIEW_DEFS
    "class Holder[A: Any #any]\n"
    "type UseLeft[A: Any #any, B: Any #any] is A->B\n"
    "type Outer[T: K #read] is UseLeft[Holder[Both[I1 iso, I2 ref]] ref, T]\n"
    "class X\n"
    "  fun f[T: K val](x: val->Outer[T]) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(VIEW_DEFS
    "class Holder[A: Any #any]\n"
    "type AliasH is Holder[Both[I1 iso, I2 ref]] ref\n"
    "type UseLeft[A: Any #any, B: Any #any] is A->B\n"
    "class X\n"
    "  fun f(x: val->UseLeft[AliasH, K val]) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));

  // Nested arrow left sides inside a viewed arrow are reduced before viewing,
  // including through alias type arguments, unions, tuples, and intersections.
  VALID(VIEW_DEFS
    "class MK\n"
    "type Outer[B: Any #any] is ref->(B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[val->MK ref]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "class MK\n"
    "type Outer[B: Any #any] is ref->(B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[ref->MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));
  VALID(VIEW_DEFS
    "class MK\n"
    "type MkVal is MK val\n"
    "type AliasOf[A: Any #any] is A\n"
    "type Outer[B: Any #any] is ref->(B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[AliasOf[MkVal^]]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "class MK\n"
    "type MkRef is MK ref\n"
    "type AliasOf[A: Any #any] is A\n"
    "type Outer[B: Any #any] is ref->(B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[AliasOf[MkRef^]]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));
  VALID(VIEW_DEFS
    "class MK\n"
    "type Maybe[A: Any #any] is (None | A)\n"
    "type Outer[B: Any #any] is ref->Maybe[B->(I1 ref & I2 box)]\n"
    "class X\n  fun f(x: Outer[val->MK ref]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "class MK\n"
    "type Maybe[A: Any #any] is (None | A)\n"
    "type Outer[B: Any #any] is ref->Maybe[B->(I1 ref & I2 box)]\n"
    "class X\n  fun f(x: Outer[ref->MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));
  VALID(VIEW_DEFS
    "class MK\n"
    "type Outer[B: Any #any] is ref->(None | B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[val->MK ref]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "class MK\n"
    "type Outer[B: Any #any] is ref->(None | B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[ref->MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));
  VALID(VIEW_DEFS
    "class MK\n"
    "type Outer[B: Any #any] is ref->(U8, B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[val->MK ref]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "class MK\n"
    "type Outer[B: Any #any] is ref->(U8, B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[ref->MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));
  VALID(VIEW_DEFS
    "class MK\n"
    "type Outer[B: Any #any] is ref->(I1 val & B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[val->MK ref]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "class MK\n"
    "type Outer[B: Any #any] is ref->(I1 val & B->(I1 ref & I2 box))\n"
    "class X\n  fun f(x: Outer[ref->MK ref]) => None\n" MAIN,
    NO_CAP("I1 val", "I1 ref"));

  // Written `&` next to a viewed alias (one error from the outer `&`), and a
  // nested `&` inside a union member of `&` (where C <: I1 folds
  // (C val | I1 val) to I1 val, so only the inner intersection fails), plus
  // unions containing deferred arrows that fold to a single valid member.
  VALID(VIEW_USE("  fun f(x: (I1 val & val->WithI[Either])) => None\n"));
  VALID(VIEW_DEFS
    "type Good is ((I1 val | val->(I1 iso | I1 ref)) & I2 val)\n"
    "class X\n  fun f(x: Good) => None\n" MAIN);
  VALID(VIEW_DEFS
    "type Good is ((SubI1 val | val->(SubI1 iso | I1 ref)) & I2 val)\n"
    "class X\n  fun f(x: Good) => None\n" MAIN);
  INVALID(VIEW_USE("  fun f(x: (I1 val & val->Both[C, C])) => None\n"),
    KIND("C val", "a class"));
  INVALID(VIEW_USE(
    "  fun f(x: (I1 val & box->Both[I1 iso, I2 ref])) => None\n"),
    CAPS("I1 val", "I1 tag"));
  INVALID(VIEW_USE("  fun f(x: val->(I1 ref & Both[C, C])) => None\n"),
    KIND("C ref", "a class"));
  INVALID(
    VIEW_USE("  fun f(x: (I1 val & (val->Both[C, C] | I1 val))) => None\n"),
    KIND("C ref", "a class"));
  INVALID(
    VIEW_USE("  fun f(x: val->(I1 ref & (Both[C, C] | I1 ref))) => None\n"),
    KIND("C ref", "a class"));
  INVALID(VIEW_DEFS
    "type Bad[A: Any #any] is (I1 val & (Both[A, A] | I1 val))\n"
    "class X\n  fun f(x: Bad[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(
    VIEW_USE("  fun f(x: (I1 val & ((C val & I2 val) | I1 val))) => None\n"),
    KIND("C val", "a class"));

  // Nested arrows inside nominal type arguments of an alias body are checked
  // at uses, and written vs unfolded arrows do not share memo entries.
  VALID(VIEW_DEFS
    "type Id[A: Any #any] is A\n"
    "type InnerArr is box->(Id[I1 val] | Array[Both[C, C]])\n"
    "type Bad is\n"
    "  Array[val->((box->(Id[I1 val] | Array[Both[C, C]])) | InnerArr)]\n"
    MAIN);
  INVALID(VIEW_DEFS
    "type Id[A: Any #any] is A\n"
    "type InnerArr is box->(Id[I1 val] | Array[Both[C, C]])\n"
    "type Bad is\n"
    "  Array[val->((box->(Id[I1 val] | Array[Both[C, C]])) | InnerArr)]\n"
    "class X\n  fun f(x: Bad) => None\n" MAIN,
    KIND("C ref", "a class"));
  {
    TearDown();
    SetUp();
    const char* errs[] = {KIND("C ref", "a class"), KIND("C ref", "a class"),
      NULL};
    DO(test_expected_errors(VIEW_DEFS
      "type Id[A: Any #any] is A\n"
      "type Rec is (None | Array[val->(Id[Rec] | Array[Both[C, C]])])\n"
      "class X\n"
      "  fun f(x: Array[val->(Id[Rec] | Array[Both[C, C]])]) => None\n" MAIN,
      "verify", errs));
  }

  // Alias on the left of an arrow in an alias body: a type argument with a
  // `this->` and viewpoint capability adaptation, plus direct opened-left
  // arrows.
  INVALID(VIEW_DEFS
    "type AliasK is K val\n"
    "type View[A: Any #any, B: Any #any] is A->B\n"
    "trait VB[A: (C val | C box)]\n"
    "primitive P\n"
    "  fun f(x: View[AliasK, (VB[this->C ref] val & I1 val)]) => None\n" MAIN,
    "type argument is outside its constraint");
  VALID(VIEW_DEFS
    "type AliasK is K val\n"
    "type View[A: Any #any, B: Any #any] is A->B\n"
    "class X\n"
    "  fun f(x: View[AliasK, (I1 ref & I2 box)]) => None\n" MAIN);
  VALID(VIEW_DEFS
    "class MK\n"
    "type AliasRef is MK ref\n"
    "type View[A: Any #any, B: Any #any] is A->B\n"
    "class X\n"
    "  fun f(x: View[AliasRef, (I1 ref & I2 box)]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "class X\n"
    "  fun f[T: K box](x: AliasT[T]->Both[I1 iso, I2 ref]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  INVALID(VIEW_DEFS
    "class MK\n"
    "type AliasRef is MK ref\n"
    "type ViewDef[A: Any #any, B: Any #any = A->WithI[Either]] is B\n"
    "class X\n"
    "  fun f(x: ViewDef[AliasRef]) => None\n" MAIN,
    KIND("(J iso | J ref)", "a union type"));

  // A viewed union of alias-wrapped traits. Each has a type argument that is
  // only outside its constraint if `this` is a ref.
  INVALID_TWICE(VIEW_DEFS
    "trait VB[A: (C val | C box)]\n"
    "type WrapIso[A: Any #any] is A iso\n"
    "type WrapRef[A: Any #any] is A ref\n"
    "primitive P\n"
    "  fun f(x: val->Both[(WrapIso[VB[this->C ref]] |\n"
    "    WrapRef[VB[this->C ref]]), I1 val]) => None\n" MAIN,
    "type argument is outside its constraint");
  VALID(VIEW_DEFS
    "trait VB[A: (C val | C box)]\n"
    "type WrapIso[A: Any #any] is A iso\n"
    "type WrapRef[A: Any #any] is A ref\n"
    "primitive P\n"
    "  fun f(x: val->Both[(WrapIso[VB[this->C val]] |\n"
    "    WrapRef[VB[this->C val]]), I1 val]) => None\n" MAIN);

  // Type-parameter viewpoints with an alias RHS inside an alias-body
  // intersection still check member kinds and `this` as ref.
  VALID(VIEW_DEFS
    "type AliasI2 is I2 ref\n"
    "type OkI2[T: K #read] is (T->AliasI2 & T->I1 ref)\n"
    "class X\n"
    "  fun f[T: K #read](x: OkI2[T]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "type AliasC is C ref\n"
    "type BadC[T: K #read] is (T->AliasC & T->I1 ref)\n"
    "class X\n"
    "  fun f[T: K #read](x: BadC[T]) => None\n" MAIN,
    KIND("T #read->C ref", "a class"));
  INVALID(VIEW_DEFS
    "primitive P1\n"
    "type AliasP is P1 val\n"
    "type BadP[T: K #read] is (T->AliasP & T->I1 val)\n"
    "class X\n"
    "  fun f[T: K #read](x: BadP[T]) => None\n" MAIN,
    KIND("P1 val", "a primitive"));
  INVALID(VIEW_DEFS
    "actor A1\n"
    "type AliasA is A1 tag\n"
    "type BadA[T: K #read] is (T->AliasA & T->I1 tag)\n"
    "class X\n"
    "  fun f[T: K #read](x: BadA[T]) => None\n" MAIN,
    KIND("A1 tag", "an actor"));
  INVALID(VIEW_DEFS
    "type IdU[A: Any #any] is A\n"
    "type BadU[T: K #read, U: Any #any] is (T->IdU[U] & T->I1 ref)\n"
    "class X\n"
    "  fun f[T: K #read, U: Any #any](x: BadU[T, U]) => None\n" MAIN,
    KIND("T #read->U #any", "a type parameter"));
  INVALID(VIEW_DEFS
    "trait VB[A: (C val | C box)]\n"
    "type WrapVB[A: Any #any] is A ref\n"
    "type BadVB[T: K #read, A: Any #any] is (T->WrapVB[A] & T->I1 ref)\n"
    "primitive P\n"
    "  fun f[T: K #read](x: BadVB[T, VB[this->C ref]]) => None\n" MAIN,
    "type argument is outside its constraint");

  // Union members folding to a deferred arrow or unexpanded alias are expanded
  // before kind and capability checks.
  INVALID(VIEW_DEFS
    "type AC is C ref\n"
    "type BadBoth is ((C ref | box->AC) & (C ref | box->AC))\n"
    "class X\n  fun f(x: BadBoth) => None\n" MAIN,
    KIND("C box", "a class"));
  INVALID(VIEW_DEFS
    "class D\n"
    "type AC is C box\n"
    "type AD is D box\n"
    "class X\n  fun f(x: ((C ref | AC) & (D ref | AD))) => None\n" MAIN,
    KIND("C box", "a class"));
  VALID(VIEW_DEFS
    "type AI1 is I1 box\n"
    "class X\n  fun f(x: ((I1 ref | AI1) & I2 box)) => None\n" MAIN);

  // Deferred arrow on the left side of a viewed intersection reduces before
  // viewing the intersection.
  VALID(VIEW_DEFS
    "class MK\n"
    "type WrapL[B: Any #any] is B->(I1 ref & I2 box)\n"
    "type MakeL[A: Any #any] is WrapL[val->A]\n"
    "class X\n"
    "  fun f(x: MakeL[MK ref]) => None\n"
    "  fun g[T: MK #read](x: MakeL[T]) => None\n" MAIN);
  INVALID(VIEW_DEFS
    "class MK\n"
    "type WrapL[B: Any #any] is B->(I1 ref & I2 box)\n"
    "type MakeL[A: Any #any] is WrapL[ref->A]\n"
    "class X\n  fun f(x: MakeL[MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));

  // Order-independent pre-view kind check for an alias behind an arrow inside
  // a foldable union.
  INVALID(VIEW_DEFS
    "type AliasC is C ref\n"
    "class X\n"
    "  fun f(x: val->Same[(ref->AliasC | C iso)]) => None\n" MAIN,
    KIND("(ref->AliasC | C iso)", "a class"));
  INVALID(VIEW_DEFS
    "type AliasC is C ref\n"
    "class X\n"
    "  fun f(x: val->Same[(C iso | ref->AliasC)]) => None\n" MAIN,
    KIND("(C iso | ref->AliasC)", "a class"));

#undef VIEW_USE
#undef VIEW_DEFS
}

// Deferred arrows in modifying alias type arguments, capability overrides that
// remove arrows, and unused alias type arguments.
TEST_F(IsectTest, ViewedAliasInsideModifyingAliasTypeargs)
{
#define MOD_DEFS \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface SubI1 is I1\n" \
  "  fun subi1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface AlsoI1\n" \
  "  fun i1()\n" \
  "interface J\n" \
  "  fun j()\n" \
  "class C is I1\n" \
  "  fun i1() => None\n" \
  "class val K\n" \
  "trait Box2[A: Any #any]\n" \
  "class BoxClass[A: Any #any]\n" \
  "class Holder[A: Any #any]\n" \
  "type Either is (J iso | J ref)\n" \
  "type EitherK is (K iso | K ref)\n" \
  "type E is (I1 iso | AlsoI1 ref)\n" \
  "type Both[A: Any #any, B: Any #any] is (A & B)\n" \
  "type WithI[A: Any #any] is (I1 ref & A)\n" \
  "type Same[A: Any #any] is (A & A)\n" \
  "type Id[A: Any #any] is A\n" \
  "type ViewVal[A: Any #any] is val->A\n" \
  "type UseLeft[A: Any #any] is A->K val\n" \
  "type ViewLeftVal[A: Any #any] is UseLeft[val->A]\n" \
  "type CapLeftVal[A: Any #any] is UseLeft[A val]\n" \
  "type MakeVal[A: Any #any] is A val\n" \
  "type MakeAlias[A: Any #any] is A!\n" \
  "type BoxView[A: Any #any] is box->A\n" \
  "type MakeClass[A: Any #any] is BoxClass[val->A]\n" \
  "type RefAlias is ref->Both[I1 ref, I2 box]\n" \
  "type LeftBad[X: Any #any] is UseLeft[Holder[Both[X, X]] ref]\n" \
  "type Drop[A: Any #any, B: Any #any] is B\n" \
  "type WrapDrop[X: Any #any] is Drop[MakeVal[X], U8]\n" \
  "type WrapDrop2[X: Any #any] is Drop[X val, U8]\n" \
  "type WrapDrop3[X: Any #any] is Drop[val->X, U8]\n" \
  "type OuterWrap[A: Any #any] is val->(A->I1 ref)\n" \
  "type WrapDropLeft[A: Any #any] is UseLeft[A] val\n" \
  "type WrapBoth is ref->Both[Box2[LeftBad[C]] ref, I2 ref]\n" \
  "type CapBoth is WrapBoth box\n" \
  "type WrapCap is UseLeft[Holder[Both[C, C]] ref] val\n" \
  "type WrapCapParam[X: Any #any] is UseLeft[Holder[Both[X, X]] ref] val\n" \
  "type WrapMake is MakeVal[ref->Both[Box2[LeftBad[C]] ref, I2 ref]]\n" \
  "type WrapIn[X: Any #any] is MakeVal[UseLeft[Holder[Both[X, X]] ref]]\n" \
  "type LeftVal[A: Any #any] is UseLeft[A val]\n" \
  "type BoxVal[A: Any #any] is Array[A val]\n" \
  "type Box[A: Any #any] is Array[A]\n" \
  "type WrapBox[X: Any #any] is Box[X val]\n"

#define MOD_USE(body) MOD_DEFS "class User\n" body MAIN

  // Valid modifying, unused, and constraint alias type argument cases.
  VALID(MOD_USE("  fun f(x: ViewVal[ref->Both[I1 ref, I2 box]]) => None\n"));
  VALID(MOD_USE("  fun f(x: ViewVal[ref->(I1 ref & I2 box)]) => None\n"));
  VALID(MOD_USE("  fun f(x: ViewLeftVal[ref->EitherK]) => None\n"));
  VALID(MOD_USE("  fun f(x: CapLeftVal[ref->EitherK]) => None\n"));
  VALID(MOD_USE("  fun f(x: Id[ref->Both[I1 ref, I2 box]] val) => None\n"));
  VALID(MOD_USE("  fun f(x: Id[ref->(I1 ref & I2 box)] val) => None\n"));
  VALID(MOD_USE("  fun f(x: MakeVal[ref->Both[I1 ref, I2 box]]) => None\n"));
  VALID(MOD_USE(
    "  fun f(x: MakeAlias[ref->Both[I1 iso, I2 tag]]) => None\n"));
  VALID(MOD_USE("  fun f(x: Id[ref->Both[I1 iso, I2 tag]]!) => None\n"));
  VALID(MOD_USE("  fun f(x: Id[Both[I1 iso, I2 tag]!]) => None\n"));
  VALID(MOD_USE("  fun f(x: ViewVal[ref->WithI[Either]]) => None\n"));
  VALID(MOD_USE("  fun f(x: ViewVal[ref->Same[Either]]) => None\n"));
  VALID(MOD_USE("  fun f(x: Id[ref->Same[Either]] val) => None\n"));
  VALID(MOD_USE("  fun f(x: BoxView[ref->Both[I1 ref, I2 box]]) => None\n"));
  VALID(MOD_USE(
    "  fun f(x: MakeVal[BoxView[ref->Both[I1 ref, I2 box]]]) => None\n"));
  VALID(MOD_USE(
    "  fun f(x: MakeVal[BoxView[ref->Same[Either]]]) => None\n"));
  VALID(MOD_USE(
    "  fun f() => MakeClass[ref->Both[I1 ref, I2 box]].create()\n"));
  VALID(MOD_USE(
    "  fun f() => let g = MakeClass[ref->Both[I1 ref, I2 box]]~create()\n"));
  VALID(MOD_USE(
    "  fun f[T: K #read](x: ViewVal[Id[T]->Both[I1 ref, I2 box]]) => None\n"));
  VALID(MOD_USE(
    "  fun f[T: K #read](x: ViewVal[T ref->Both[I1 ref, I2 box]]) => None\n"));
  VALID(MOD_USE("  fun f(x: Drop[Both[C, C], U8]!) => None\n"));
  VALID(MOD_USE("  fun f(x: WrapDrop[Both[C, C]]) => None\n"));
  VALID(MOD_USE("  fun f(x: WrapDrop2[Both[C, C]]) => None\n"));
  VALID(MOD_USE("  fun f(x: WrapDrop3[Both[C, C]]) => None\n"));
  VALID(MOD_USE("  fun f[T: MakeVal[(C ref & I1 ref)]](x: T) => None\n"));
  VALID(MOD_USE(
    "  fun f(x: MakeVal[((SubI1 iso | I1 ref) & I2 iso)]) => None\n"));
  VALID(MOD_USE(
    "  fun f(x: MakeVal[((C iso | I1 ref) & I2 iso)]) => None\n"));

  // Invalid modifying alias type arguments and capability overrides that
  // remove an arrow.
  INVALID(MOD_USE("  fun f(x: ViewVal[val->(C ref & C ref)]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: Id[val->(C ref & C ref)] val) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f() => let g = MakeClass[ref->Both[C, C]]~create()\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: MakeAlias[UseLeft[Holder[Both[C, C]] ref]]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: LeftBad[C]!) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type ChainBare is LeftBad[C]!\n"
    "class User\n  fun f(x: ChainBare) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: Id[LeftBad[C]!]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type Dup[A: Any #any] is (K val | A)\n"
    "class User\n"
    "  fun f(x: Dup[UseLeft[Holder[Both[C, C]] ref]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: ViewVal[Box2[RefAlias] ref]) => None\n"),
    CAPS("I1 ref", "I2 box"));
  INVALID(MOD_USE(
    "  fun f(x: ViewVal[Box[ref->Both[I1 ref, I2 box]]]) => None\n"),
    CAPS("I1 ref", "I2 box"));
  INVALID(MOD_USE(
    "  fun f(x: MakeVal[Box[ref->Both[I1 ref, I2 box]]]) => None\n"),
    CAPS("I1 ref", "I2 box"));
  INVALID(MOD_DEFS
    "type UseLeftI1[A: Any #any] is A->I1 val\n"
    "type WrapI1Cap is UseLeftI1[Holder[Both[C, C]] ref] val\n"
    "class User\n  fun f(x: (I1 val & WrapI1Cap)) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: ViewVal[ref->Same[E]]) => None\n"),
    KIND("(I1 val | AlsoI1 val)", "a union type"));
  INVALID(MOD_USE("  fun f(x: Id[ref->Same[E]] val) => None\n"),
    KIND("(I1 val | AlsoI1 val)", "a union type"));
  INVALID(MOD_USE("  fun f() => MakeClass[ref->Same[E]].create()\n"),
    KIND("(I1 val | AlsoI1 val)", "a union type"));
  INVALID(MOD_USE(
    "  fun f(x: OuterWrap[Holder[ref->Both[I1 ref, I2 box]] ref]) => None\n"),
    CAPS("I1 ref", "I2 box"));
  INVALID(MOD_USE(
    "  fun f(x: WrapDropLeft[Holder[ref->Both[I1 ref, I2 box]] ref])\n"
    "  => None\n"),
    CAPS("I1 ref", "I2 box"));
  INVALID(MOD_USE(
    "  fun f(x: ViewVal[ref->Both[Box2[LeftBad[C]] ref, I2 ref]]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: Id[ref->Both[Box2[LeftBad[C]] ref, I2 ref]] val) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: MakeVal[ref->Both[Box2[LeftBad[C]] ref, I2 ref]]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: Id[ref->Both[Box2[LeftBad[C]] ref, I2 ref]]!) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: MakeVal[WrapBoth]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: Id[WrapBoth] val) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: MakeVal[Both[Box2[LeftBad[C]] ref, I2 ref]]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f[T: Any #any](x: Box2[Both[T, T]]!) => None\n"),
    KIND("T #any", "a type parameter"));
  INVALID(MOD_USE("  fun f[T: Any #any](x: LeftBad[T]!) => None\n"),
    KIND("T #any", "a type parameter"));
  INVALID(MOD_USE("  fun f(x: Box2[LeftBad[C]] val) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f[T: Any #any](x: LeftBad[T] val) => None\n"),
    KIND("T #any", "a type parameter"));
  INVALID(MOD_USE("  fun f(x: MakeVal[Box2[LeftBad[C]] box]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: CapBoth val) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: MakeVal[BoxView[ref->Both[Box2[LeftBad[C]] ref, I2 ref]]])\n"
    "  => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: Id[BoxView[ref->Both[Box2[LeftBad[C]] ref, I2 ref]]] val)\n"
    "  => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: Id[UseLeft[Holder[Both[C, C]] ref] val]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: WrapCap) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: WrapCap!) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: WrapCapParam[C]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: Id[MakeVal[ref->Both[Box2[LeftBad[C]] ref, I2 ref]]])\n"
    "  => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: WrapMake) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f(x: WrapIn[C]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE(
    "  fun f(x: LeftVal[UseLeft[Holder[Both[C, C]] ref]]) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f[T: BoxVal[(C ref & I1 ref)]](x: T) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_USE("  fun f[T: WrapBox[(C ref & I1 ref)]](x: T) => None\n"),
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type Mixed[A: Any #any] is (A | Array[A])\n"
    "type WrapMixed[X: Any #any] is Mixed[X val]\n"
    "class User\n  fun f[T: WrapMixed[(C ref & I1 ref)]](x: T) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type LeftOnly[A: Any #any] is A->I1 val\n"
    "type WrapLeft[X: Any #any] is LeftOnly[X val]\n"
    "type UseLeftC[A: Any #any] is A->C val\n"
    "class User\n"
    "  fun f(x: WrapLeft[UseLeftC[Holder[Both[C, C]] ref]]) => None\n"
    MAIN,
    KIND("C ref", "a class"));

  // Lambda alias capability overrides, generic method constraints, and
  // defaults.
  INVALID(MOD_DEFS
    "type L[A: Any #any] is {(A val)} val\n"
    "class User\n"
    "  fun f(x: L[UseLeft[Holder[Both[C, C]] ref]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type L[X: Any #any] is\n"
    "  {[M: Array[X]]((X | UseLeft[Holder[Both[I1 ref, M]] ref] val)): None}"
    " val\n"
    "class User\n"
    "  fun f(x: L[U8]) => None\n" MAIN,
    KIND("M ref", "a type parameter"));
  VALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Both[A, I1 ref] val](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN);
  VALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: A val](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[MakeVal[Both[I1 ref, I2 box]]]) => None\n" MAIN);
  VALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: A!](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[MakeVal[Both[I1 ref, I2 box]]]) => None\n" MAIN);
  VALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: (A | U8)](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[MakeVal[Both[I1 ref, I2 box]]]) => None\n" MAIN);
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Array[Both[A, I1 ref] val]](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Any #any = Both[A, I1 ref] val](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Any #any = A val](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[UseLeft[Holder[Both[C, C]] ref]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Array[A val]](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[UseLeft[Holder[Both[C, C]] ref]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: (Id[(A & I1 ref)] | Both[A, I1 ref])](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN);
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Array[(Id[(A & I1 ref)] | Both[A, I1 ref])]](M):\n"
    "    (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Any #any = (Id[(A & I1 ref)] | Both[A, I1 ref])](M):\n"
    "    (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: (A | (A & A))](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN);
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Array[(A | (A & A))]](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Any #any = (A | (A & A))](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: MakeVal[(A | (A & A))]](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN);
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Array[MakeVal[(A | (A & A))]]](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type L[A: Any #any] is\n"
    "  {[M: Any #any = MakeVal[(A | (A & A))]](M): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[C ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(MOD_DEFS
    "type L[X: Any #any] is\n"
    "  {[M1: Array[X],\n"
    "    M2: Any #any = UseLeft[Holder[Both[I1 ref, M1]] ref] val]\n"
    "    (M1, M2): (I1 val & I2 val)} val\n"
    "class User\n"
    "  fun f(x: L[U8]) => None\n" MAIN,
    KIND("M1 ref", "a type parameter"));
  VALID(MOD_DEFS
    "class MK\n"
    "type L[X: MK #read, Y: Any #any] is\n"
    "  {[M1: X]((Y | UseLeft[Holder[Both[M1->I1 iso, I2 val]] ref])): val->Y}"
    " val\n"
    "class User\n"
    "  fun f(x: L[MK val, K val]) => None\n" MAIN);
  INVALID(MOD_DEFS
    "class MK\n"
    "type L[X: MK #read, Y: Any #any] is\n"
    "  {[M1: X]((Y | UseLeft[Holder[Both[M1->I1 iso, I2 val]] ref])): val->Y}"
    " val\n"
    "class User\n"
    "  fun f(x: L[MK box, K val]) => None\n" MAIN,
    CAPS("I1 tag", "I2 val"));
  VALID(MOD_DEFS
    "class MK\n"
    "type L[X: MK #read, Y: Any #any] is\n"
    "  {[M1: X,\n"
    "    M2: Any #any = (Y | UseLeft[Holder[Both[M1->I1 iso, I2 val]] ref])]\n"
    "    (M1, M2): (val->Y, (I1 val & I2 val))} val\n"
    "class User\n"
    "  fun f(x: L[MK val, K val]) => None\n" MAIN);
  INVALID(MOD_DEFS
    "class MK\n"
    "type L[X: MK #read, Y: Any #any] is\n"
    "  {[M1: X,\n"
    "    M2: Any #any = (Y | UseLeft[Holder[Both[M1->I1 iso, I2 val]] ref])]\n"
    "    (M1, M2): (val->Y, (I1 val & I2 val))} val\n"
    "class User\n"
    "  fun f(x: L[MK box, K val]) => None\n" MAIN,
    CAPS("I1 tag", "I2 val"));

  // Refused cap still rejected inside modifying alias typearg.
  INVALID(MOD_USE(
    "  fun f[T](x: ViewVal[ref->Id[Array[T ref]]]) => None\n"),
    "can't apply capability 'ref' to type parameter 'T'");

#undef MOD_USE
#undef MOD_DEFS
}

// Deferred arrows inside nominal typeargs of aliases and alias-lambdas, plus
// recursive alias-lambda BFS arrow normalization.
TEST_F(IsectTest, ViewedAliasInTypeParamAndLambda)
{
#define LAM_DEFS \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "interface J\n" \
  "  fun j()\n" \
  "class C is I1\n" \
  "  fun i1() => None\n" \
  "class val K\n" \
  "class MK\n" \
  "trait Box[A: Any #any]\n" \
  "class Holder[A: Any #any]\n" \
  "type Either is (J iso | J ref)\n" \
  "type Both[A: Any #any, B: Any #any] is (A & B)\n" \
  "type Same[A: Any #any] is (A & A)\n" \
  "type Id[A: Any #any] is A\n" \
  "type UseLeft[A: Any #any] is A->I1 val\n" \
  "type LeftBad[X: Any #any] is UseLeft[Holder[Both[X, X]] ref]\n"

  // Alias typeparam inside nominal typeargs.
  VALID(LAM_DEFS
    "type Alias[A: K #read] is Array[A->Same[Either]]\n"
    "class User\n  fun f(x: Alias[K val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type Alias[A: K #read] is Array[A->Same[Either]]\n"
    "class User\n  fun f(x: Alias[K ref]) => None\n" MAIN,
    KIND("(J iso | J ref)", "a union type"));
  VALID(LAM_DEFS
    "type Alias[A: K #read] is Array[Id[A]->Same[Either]]\n"
    "class User\n  fun f(x: Alias[K val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type Alias[A: K #read] is Array[Id[A]->Same[Either]]\n"
    "class User\n  fun f(x: Alias[K ref]) => None\n" MAIN,
    KIND("(J iso | J ref)", "a union type"));
  INVALID(LAM_DEFS
    "type Alias[A: K #read] is Array[A->Both[Box[LeftBad[C]] ref, I2 ref]]\n"
    "class User\n  fun f(x: Alias[K val]) => None\n" MAIN,
    KIND("C ref", "a class"));

  // Alias default type argument with a viewed alias inside nominal typeargs.
  VALID(LAM_DEFS
    "type Def[A: K #read, B: Any #any = Array[A->Same[Either]]] is B\n"
    "class User\n  fun f(x: Def[K val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type Def[A: K #read, B: Any #any = Array[A->Same[Either]]] is B\n"
    "class User\n  fun f(x: Def[K ref]) => None\n" MAIN,
    KIND("(J iso | J ref)", "a union type"));

  // Alias-lambda with typeparam inside nominal typeargs.
  VALID(LAM_DEFS
    "type L[A: K #read] is {(Array[A->Same[Either]])} val\n"
    "class User\n  fun f(x: L[K val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type L[A: K #read] is {(Array[A->Same[Either]])} val\n"
    "class User\n  fun f(x: L[K ref]) => None\n" MAIN,
    KIND("(J iso | J ref)", "a union type"));
  VALID(LAM_DEFS
    "type L[A: K #read] is {(Array[Id[A]->Both[I1 ref, I2 box]])} val\n"
    "class User\n  fun f(x: L[K val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type L[A: K #read] is {(Array[Id[A]->Both[I1 ref, I2 box]])} val\n"
    "class User\n  fun f(x: L[K ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));
  VALID(LAM_DEFS
    "type L[A: Any #any] is {(Array[val->Same[A]])} val\n"
    "class User\n  fun f(x: L[Either]) => None\n" MAIN);

  // Non-parameterized alias-lambda: generic method, multi-use deduplication,
  // and left-hand alias on an arrow.
  INVALID(LAM_DEFS
    "type F is {[A: Any #any](val->(Both[C, C] | A)): None}\n"
    "class User\n  fun f(x: F) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(LAM_DEFS
    "type F is {(box->Both[I1 iso, I2 ref]): None}\n"
    "class User\n  fun f(x: F, y: F) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  INVALID(LAM_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->U8] is B\n"
    "type BadLeft is Holder[Both[C, C]] ref\n"
    "type F is {(WithDef[BadLeft]): None}\n"
    "class User\n  fun f(x: F, y: F) => None\n" MAIN,
    KIND("C ref", "a class"));

  // Alias constraint with deferred arrow and direct intersection (checked at
  // the alias definition, since uses don't recheck the constraint).
  VALID(LAM_DEFS
    "type P[A: MK #read, B: Array[val->Both[I1 iso, I2 box]]] is B\n"
    "class User\n"
    "  fun f(x: P[MK val, Array[(I1 val & I2 val)]]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type P[A: MK #read, B: Array[A->Both[I1 iso, I2 box]]] is B\n"
    "class User\n"
    "  fun f(x: P[MK val, Array[(I1 val & I2 val)]]) => None\n" MAIN,
    CAPS("A #read->I1 iso", "A #read->I2 box"));
  INVALID(LAM_DEFS
    "type Q[B: (Array[box->Both[I1 iso, I2 ref]] val & I1 val)] is B\n" MAIN,
    CAPS("I1 tag", "I2 box"));

  // Recursive alias-lambda with viewed alias type arguments.
  VALID(LAM_DEFS
    "type R[X: MK #read] is\n"
    "  (None | {(): (X->Both[I1 iso, I2 box], Array[R[X->Id[MK ref]]])})\n"
    "class User\n  fun f(x: R[MK val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type R[X: MK #read] is\n"
    "  (None | {(): (X->Both[I1 iso, I2 box], Array[R[X->Id[MK ref]]])})\n"
    "class User\n  fun f(x: R[MK box]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  VALID(LAM_DEFS
    "type R[X: Holder[MK val] #read] is\n"
    "  (None | {(): (X->Both[I1 val, I2 val], Array[R[X]])})\n"
    "type WrapR[T: MK #read] is R[T->Holder[val->Id[MK ref]] ref]\n"
    "class User\n"
    "  fun f[T: MK #read](x: WrapR[T]) => None\n" MAIN);
  VALID(LAM_DEFS
    "type R[X: MK #read, Y: MK #read] is\n"
    "  (None | {(): (X->Both[I1 iso, I2 box], Array[R[Y, X->Id[MK ref]]])})\n"
    "class User\n  fun f(x: R[MK val, MK val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type R[X: MK #read, Y: MK #read] is\n"
    "  (None | {(): (X->Both[I1 iso, I2 box], Array[R[Y, X->Id[MK ref]]])})\n"
    "class User\n  fun f(x: R[MK val, MK box]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  VALID(LAM_DEFS
    "interface MyCon\n"
    "  new create()\n"
    "class ConHolder[A: Any #any] is MyCon\n"
    "  new create() => None\n"
    "class val ConK is MyCon\n"
    "  new create() => None\n"
    "type R[X: MyCon #read] is\n"
    "  (None | {(): (X->Both[I1 iso, I2 box],\n"
    "    Array[R[val->ConHolder[X->Id[ConK ref]] ref]])})\n"
    "class User\n  fun f(x: R[ConK val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "interface MyCon\n"
    "  new create()\n"
    "class ConHolder[A: Any #any] is MyCon\n"
    "  new create() => None\n"
    "class ConK is MyCon\n"
    "  new create() => None\n"
    "type R[X: MyCon #read] is\n"
    "  (None | {(): (X->Both[I1 iso, I2 box],\n"
    "    Array[R[val->ConHolder[X->Id[ConK ref]] ref]])})\n"
    "class User\n  fun f(x: R[ConK box]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  VALID(LAM_DEFS
    "interface MyCon\n"
    "  new create()\n"
    "class ConHolder[A: Any #any] is MyCon\n"
    "  new create() => None\n"
    "class val ConK is MyCon\n"
    "  new create() => None\n"
    "type WrapH[A: Any #any] is ConHolder[A]\n"
    "type ViewVal[A: Any #any] is val->A\n"
    "type R[X: MyCon #read] is\n"
    "  (None | {(): (X->Both[I1 iso, I2 box],\n"
    "    Array[R[ViewVal[WrapH[X->Id[ConK ref]]]]])})\n"
    "class User\n  fun f(x: R[ConK val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "interface MyCon\n"
    "  new create()\n"
    "class ConHolder[A: Any #any] is MyCon\n"
    "  new create() => None\n"
    "class ConK is MyCon\n"
    "  new create() => None\n"
    "type WrapH[A: Any #any] is ConHolder[A]\n"
    "type ViewVal[A: Any #any] is val->A\n"
    "type R[X: MyCon #read] is\n"
    "  (None | {(): (X->Both[I1 iso, I2 box],\n"
    "    Array[R[ViewVal[WrapH[X->Id[ConK ref]]]]])})\n"
    "class User\n  fun f(x: R[ConK box]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  VALID(LAM_DEFS
    "type R[G: Any val, X: MK #read] is\n"
    "  (None | {(G): (X->Both[I1 ref, I2 box],\n"
    "    Array[R[Array[G] val, X->Id[MK ref]]])})\n"
    "type Pair[A: MK #read, B: MK #read] is\n"
    "  (R[U8, A], R[U16, B->Id[MK ref]])\n"
    "class User\n  fun f(x: Pair[MK val, MK val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type R[G: Any val, X: MK #read] is\n"
    "  (None | {(G): (X->Both[I1 ref, I2 box],\n"
    "    Array[R[Array[G] val, X->Id[MK ref]]])})\n"
    "type Pair[A: MK #read, B: MK #read] is\n"
    "  (R[U8, A], R[U16, B->Id[MK ref]])\n"
    "class User\n  fun f(x: Pair[MK val, MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));

  // Recursive alias-lambda with dependent generic method constraints
  // containing viewed aliases.
  VALID(LAM_DEFS
    "type R[X: MK #read] is\n"
    "  (None | {[M1: Array[X->Both[I1 ref, I2 box]] val, M2: M1,\n"
    "    M3: Any #any = M2->Both[I1 ref, I2 box]]\n"
    "    (M2->Both[I1 ref, I2 box]): Array[R[X]]})\n"
    "class User\n  fun f(x: R[MK val]) => None\n" MAIN);
  VALID(LAM_DEFS
    "type R[X: MK #read] is\n"
    "  (None | {[M1: Array[X->Both[I1 ref, I2 box]] val, M2: M1]\n"
    "    (M2): Array[R[X]]})\n"
    "class User\n  fun f(x: R[MK box]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type R[X: MK #read] is\n"
    "  (None | {[M1: Array[X->Both[I1 ref, I2 box]] val, M2: M1]\n"
    "    (M2): Array[R[X]]})\n"
    "class User\n  fun f(x: R[MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));
  INVALID(LAM_DEFS
    "type R[X: MK #read] is\n"
    "  (None | {[M1: Array[X->Id[MK ref]] ref, M2: M1,\n"
    "    M3: Any #any = M2->Both[I1 ref, I2 box]]\n"
    "    ((I1 val & I2 val)): Array[R[X]]})\n"
    "class User\n  fun f(x: R[MK val]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));

  // Repeated recursive alias-lambda uses in one outer alias with equivalent
  // plain and viewed type arguments.
  VALID(LAM_DEFS
    "type R[X: MK #read] is\n"
    "  (None | {(): (X->Both[I1 ref, I2 box], Array[R[X->Id[MK ref]]])})\n"
    "type Pair[A: MK #read, B: MK #read] is (R[A], R[B->Id[MK ref]])\n"
    "class User\n"
    "  fun f(x: Pair[MK val, MK val]) => None\n" MAIN);
  INVALID(LAM_DEFS
    "type R[X: MK #read] is\n"
    "  (None | {(): (X->Both[I1 ref, I2 box], Array[R[X->Id[MK ref]]])})\n"
    "type Pair[A: MK #read, B: MK #read] is (R[A], R[B->Id[MK ref]])\n"
    "class User\n"
    "  fun f(x: Pair[MK val, MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));

#undef LAM_DEFS
}

// Reduced arrows in alias definitions, defaults, qualified expressions, and
// recorded-step viewpoints.
TEST_F(IsectTest, ViewedAliasInDefinitionsDefaultsQualifyAndRecordedSteps)
{
#define DEF_DEFS \
  "interface I1\n" \
  "  fun i1()\n" \
  "interface I2\n" \
  "  fun i2()\n" \
  "class C is I1\n" \
  "  fun i1() => None\n" \
  "class Holder[A: Any #any]\n" \
  "type Both[A: Any #any, B: Any #any] is (A & B)\n" \
  "type Id[A: Any #any] is A\n" \
  "type BoxWrap[A: Any #any] is Array[A]\n" \
  "type Unused[A: Any #any] is C\n" \
  "type Drop[A: Any #any, B: Any #any] is B\n" \
  "type Cap is (C iso & I1 iso)\n" \
  "type CapDiff is (I1 iso & I2 ref)\n" \
  "type AliasOf[X: Any #any*, Y: Any #any = X!] is Y\n"

  // Unused and used alias definitions and defaults with reduced arrows.
  VALID(DEF_DEFS
    "type Bad is Array[val->Both[C, C]]\n" MAIN);
  INVALID(DEF_DEFS
    "type Bad is Array[val->Both[C, C]]\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "type Def[A: Any #any = Array[val->Both[C, C]]] is A\n" MAIN);
  INVALID(DEF_DEFS
    "type Def[A: Any #any = Array[val->Both[C, C]]] is A\n"
    "class User\n  fun f(x: Def) => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "type Bad is Array[box->Both[I1 iso, I2 ref]]\n" MAIN);
  INVALID(DEF_DEFS
    "type Bad is Array[box->Both[I1 iso, I2 ref]]\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));

  // Compiler-built nominal and compound types on the left of a reduced arrow
  // via alias default.
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class User\n  fun f(x: WithDef[Holder[Both[C, C]] ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class User\n  fun f(x: WithDef[Holder[(C & C)] ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDefN[A: Any #any, B: Any #any = val->(A->Id[I1 val])] is B\n"
    "class User\n  fun f(x: WithDefN[Holder[Both[C, C]] ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class User\n"
    "  fun f(x: WithDef[val->Holder[Both[C, C]] ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "class val K\n"
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class User\n"
    "  fun f[T: K #read](x: WithDef[T->Holder[Both[C, C]] ref]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class User\n"
    "  fun f(x: Drop[WithDef[Holder[Both[C, C]] ref], U8]) => None\n" MAIN);
  VALID(DEF_DEFS
    "type WithDef2[A: Any #any, B: Any #any = (A val)->Id[I1 val]] is B\n"
    "class User\n"
    "  fun f(x: Drop[WithDef2[Holder[Both[C, C]] ref], U8]) => None\n" MAIN);
  {
    TearDown();
    SetUp();
    const char* errs[] = {
      "type argument is outside its constraint",
      "type argument is outside its constraint",
      NULL};
    DO(test_expected_errors(DEF_DEFS
      "class NeedsI1[X: I1 val]\n"
      "type WithDef3[A: Any #any, B: Any #any = (A val)->Id[I1 val]] is B\n"
      "class User\n"
      "  fun f(x: Drop[WithDef3[NeedsI1[C] ref], U8]) => None\n" MAIN,
      "verify", errs));
  }
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = Array[A->I1 val]] is (A | B)\n"
    "class User[T: WithDef[Both[C, C]]]\n  fun f(x: T) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = Array[A->I1 val]] is (A val | B)\n"
    "class User[T: WithDef[Both[C, C]]]\n  fun f(x: T) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = Array[A->I1 val]] is (A | B)\n"
    "class User[T: WithDef[Both[C, C]] val]\n  fun f(x: T) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = Array[A->I1 val]] is (A | B)\n"
    "class User[T: Id[WithDef[Both[C, C]]] val]\n  fun f(x: T) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = Array[A->I1 val]] is (A | B)\n"
    "class User\n"
    "  fun f(x: val->WithDef[Holder[Both[C, C]] ref]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = Array[A->I1 val]] is (A | B)\n"
    "class User\n"
    "  fun f(x: val->BoxWrap[WithDef[Holder[Both[C, C]] ref]]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = Array[A->I1 val]] is (A | B)\n"
    "class User\n"
    "  fun f(x: val->Array[WithDef[Holder[Both[C, C]] ref]]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDefNom[A: Any #any, B: Any #any = Array[A->I1 val]] is\n"
    "  (Array[A] | B)\n"
    "class User[T: WithDefNom[Holder[Both[C, C]] ref]]\n"
    "  fun f(x: T) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDefA[A: Any #any, B: Any #any = Array[A->I1 val]] is A\n"
    "type UseLeft[X: Any #any] is X->I2 val\n"
    "class User\n"
    "  fun f(x: UseLeft[WithDefA[Holder[(C ref & I1 ref)] ref]]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class User[T: Any #any]\n"
    "  fun f() =>\n"
    "    iftype T <: Array[WithDef[Holder[Both[C, C]] ref]] then\n"
    "      None\n    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "class NeedVal[T: Any val]\n"
    "type Wrap[X: Any #any] is Holder[val->X]\n"
    "type WithDef[A: Any #any, B: Any #any = A->U8] is B\n"
    "class User\n"
    "  fun f(x: val->Wrap[WithDef[NeedVal[C ref]]]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "type NeedValAlias[T: Any val] is U8\n"
    "type Wrap[X: Any #any] is Holder[val->X]\n"
    "class User\n  fun f(x: val->Wrap[NeedValAlias[C ref]]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "type NeedValAlias[T: Any val] is U8\n"
    "type Wrap[X: Any #any] is Holder[X val]\n"
    "class User\n  fun f(x: val->Wrap[NeedValAlias[C ref]]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "class NeedVal[T: Any val]\n"
    "type WithDef[A: Any #any, B: Any #any = A->I1 val] is B\n"
    "type BothUse[X: Any #any] is (Holder[X] | X)\n"
    "class User\n"
    "  fun f(x: val->BothUse[WithDef[NeedVal[C ref]]]) => None\n" MAIN,
    "type argument is outside its constraint");

  // Viewpoint-simplified defaults: alias and intersection checks across type
  // references, aliases, calls, and constraints.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[C val] #read = Box[B->Both[A, A]]] is B\n"
    "class User\n  fun f(x: Wrap[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[C val] #read = Box[B->Both[A, A]]] is B\n"
    "type Use is Wrap[C val]\n"
    "class User\n  fun f(x: Use) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[C val] #read = Box[B->Both[A, A]]] is B\n"
    "type UnusedAlias is Wrap[C val]\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[C val] #read = Box[B->Both[A, A]]] is B\n"
    "class User\n  fun f(x: Unused[Wrap[C val]]) => None\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[C val] #read = Box[B->Both[A, A]]] is B\n"
    "type Use is Unused[Wrap[C val]]\n"
    "class User\n  fun f(x: Use) => None\n" MAIN);
  INVALID(DEF_DEFS
    "type Rec is (None | Array[Rec] val)\n"
    "class GenC[T: Any #any]\n"
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[A] #read = Box[B->Both[A, A]]] is B\n"
    "type Use is Wrap[GenC[Rec] val]\n"
    "class User\n  fun f(x: Use) => None\n" MAIN,
    KIND("GenC[Rec] val", "a class"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Outer[X: Any #any] is Box[X]\n"
    "type Wrap[A: Any #any, B: A = B->Both[A, A]] is B\n"
    "type Use is Outer[Wrap[C val]]\n"
    "class Foo[T: Use]\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "class Maker[T: Any #any]\n"
    "  new create() => None\n"
    "type Wrap[A: Any #any, B: Box[A] #read = Box[B->Both[A, A]]] is Maker[B]\n"
    "actor Main\n  new create(env: Env) =>\n"
    "    Wrap[C val].create()\n",
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "class Maker[T: Any #any]\n"
    "  new create() => None\n"
    "type Wrap[A: Any #any, B: Box[A] #read = Box[B->Both[A, A]]] is Maker[B]\n"
    "actor Main\n  new create(env: Env) =>\n"
    "    let m: Maker[Box[I1 val]] = Wrap[I1 val].create()\n");
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Fn[A: Any #any] is\n"
    "  {[X: Any #any, B: Box[A] #read = Box[B->Both[A, A]]](X)}\n"
    "class User\n  fun f(fn: Fn[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Fn[A: Any #any] is\n"
    "  {[X: C #read, B: Any #any = Box[X->Both[A, A]]](X)}\n"
    "class User\n  fun f(fn: Fn[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Fn[A: Any #any] is\n"
    "  {[X: Any #any, B: Box[A] #read = Box[B->Both[A, A]]](X)}\n"
    "class User\n  fun f(fn: Fn[I1 val]) =>\n"
    "    fn.apply[U8](0)\n"
    "    fn(U8(0))\n" MAIN);
  VALID(DEF_DEFS
    "trait Base\n  fun i1() => None\n"
    "class Impl is Base\n"
    "trait NeedsI1[X: I1 #read]\n"
    "trait T2\n"
    "class Box[T: Any #any]\n"
    "class Wrap[A: Any #any, B: Box[A] #read = Box[B->A]]\n"
    "class User\n"
    "  fun box f(x: Wrap[(NeedsI1[this->Impl] val & T2 val)]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "class Pair[X: Any #any, Y: Any #any]\n"
    "type Wrap[A: C #read,\n"
    "  B: Pair[U8, C box] #read = Pair[B->U8, A->Both[C, C]]] is B\n"
    "class User\n  fun f(x: Wrap[C box]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type Wrap[A: CtorC #read, B: CtorC #read = Both[A, A]->(B->CtorC val)]\n"
    "  is B\n"
    "class User\n  fun f(x: Wrap[CtorC val]) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type Wrap[A: CtorC #read, B: CtorC #read = Both[A, A]->(B->CtorC val)]\n"
    "  is B\n"
    "type Use is Wrap[CtorC val]\n"
    "class User\n  fun f(x: Use) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  VALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type Wrap[A: CtorC #read, B: CtorC #read = Both[A, A]->(B->CtorC val)]\n"
    "  is B\n"
    "type UnusedAlias is Wrap[CtorC val]\n" MAIN);
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type Wrap[A: CtorC #read, B: CtorC #read = B->(Both[A, A]->CtorC val)]\n"
    "  is B\n"
    "class User\n  fun f(x: Wrap[CtorC val]) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type Wrap[A: CtorC #read, B: CtorC #read = B->(Both[A, A]->CtorC val)]\n"
    "  is B\n"
    "type Use is Wrap[CtorC val]\n"
    "class User\n  fun f(x: Use) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[A] #read = Box[B->Both[A, A]]] is B\n"
    "type Use is Wrap[I1 val]\n"
    "class User\n"
    "  fun f(x: Use): Box[I1 val] => x\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "class Wrap[A: Any #any,\n"
    "  B: Box[(I1 val & I2 val)] #read = Box[B->Both[I1 val, I2 val]]]\n"
    "class User\n"
    "  fun f(x: Wrap[U8]) =>\n"
    "    let exact: Wrap[U8, Box[(I1 val & I2 val)]] = x\n"
    "    None\n" MAIN);

  // Call-site defaults on method calls, union receivers, and dropped
  // viewpoint left sides.
  VALID(DEF_DEFS
    "primitive P\n"
    "  fun f[A: Any #any = Id[String val]]() => None\n"
    "primitive P2\n"
    "  fun f[A: Any #any = Id[String val]]() => None\n"
    "class User\n"
    "  fun g(u: (P | P2)) =>\n"
    "    P.f()\n"
    "    u.f()\n" MAIN);
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type Fn[A: CtorC #read] is\n"
    "  {[B: CtorC #read = Both[A, A]->(B->CtorC val)]()}\n"
    "class User\n"
    "  fun g(fn: Fn[CtorC val]) => fn()\n" MAIN,
    KIND("CtorC val", "a class"));

  // Overriding a viewpoint-simplified intersection default via a call argument
  // (direct and after a rejected loose inference trial) succeeds, and taking
  // the default succeeds with the expected type.
  VALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "class Ok is CtorIfc\n  new create() => None\n"
    "primitive P\n"
    "  fun f[A: Any #any,\n"
    "    B: CtorIfc #read = Box[B->Both[I1 val, I2 val]]](x: A, y: B)\n"
    "    => None\n"
    "class User\n"
    "  fun g() =>\n"
    "    P.f(recover val C end, Ok)\n" MAIN);
  VALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "primitive P\n"
    "  fun f[A: Any val = C val,\n"
    "    B: CtorIfc #read = Box[B->Both[I1 val, I2 val]] val](x: A, y: B)\n"
    "    => None\n"
    "class User\n"
    "  fun g(b: Box[C val] ref) =>\n"
    "    P.f(recover val C end, b)\n" MAIN);
  VALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "primitive P\n"
    "  fun f[A: Any #any,\n"
    "    B: CtorIfc #read = Box[B->Both[I1 val, I2 val]]](x: A): B ?\n"
    "    => error\n"
    "class User\n"
    "  fun g() ? =>\n"
    "    let b: Box[(I1 val & I2 val)] = P.f(recover val C end)?\n" MAIN);

  // Alias defaults, alias-owned lambda interfaces, and alias constraints.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "class User\n  fun f(x: Outer[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "class User\n  fun f(x: Outer[I1 val]): Box[I1 val] ref => x\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "class User\n  fun f(x: Outer[C val, U8]): U8 => x\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type OuterUnused[Z: Any val, W: Any #any = Wrap[C val]] is Z\n"
    "class User\n  fun f(x: OuterUnused[U8]): U8 => x\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type OuterUsed[W: Any #any = Wrap[C val]] is W\n"
    "class User\n  fun f(x: OuterUsed) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type OuterValid[W: Any #any = Wrap[I1 val]] is W\n"
    "class User\n  fun f(x: OuterValid): Box[I1 val] ref => x\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type Fn[Z: Any val] is {(): Wrap[Z]}\n"
    "class User\n  fun f(x: Fn[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type Fn[Z: Any val] is {(): Wrap[Z]}\n"
    "class User\n  fun f(x: Fn[I1 val]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type FnBad[Z: Any val] is {(): Wrap[C val]}\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "type OuterC[Z: C val, W: Wrap[Z]] is W\n"
    "class User\n  fun f(x: OuterC[C val, Box[C val] ref]) => None\n" MAIN,
    KIND("Z val", "a type parameter"));

  // Unused alias default slot skips intersection checking.
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type UnusedDef[A: Any val, B: Box[A] #read = Box[B->Both[A, A]]] is A\n"
    "class User\n  fun f(x: UnusedDef[C val]) => None\n" MAIN);

  // Guarded method narrowing with an invalid pre-reduction default
  // intersection reports one error.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "class User[X: Any #any, Y: Any #any]\n"
    "  fun f() => None\n"
    "  fun f() iftype X! <: C val and Y <: Wrap[X] => None\n" MAIN,
    KIND("X val", "a type parameter"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] ref = Box[B->Both[A, A]] ref] is B\n"
    "class User[X: Any #any, Y: Any #any]\n"
    "  fun f() => None\n"
    "  fun f() iftype X! <: U8 and Y <: Wrap[C val] => None\n" MAIN,
    KIND("C val", "a class"));

  // Constructive recursive alias through a viewpoint-simplified default.
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[A] ref = Box[B->A] ref] is B\n"
    "type Rec is (None | Wrap[Rec])\n"
    "class User\n  fun f(x: Rec) => None\n" MAIN);

  // Outer non-self viewpoint wrapping an inner viewpoint inside a nominal
  // type argument alongside a self-referencing viewpoint.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "class Pair[X: Any #any, Y: Any #any]\n"
    "class CtorC\n  new create() => None\n"
    "type Wrap[A: CtorC #read,\n"
    "  B: Pair[Box[CtorC val] val, U8] #read =\n"
    "    Pair[A->Box[A->Both[A, A]], B->U8]] is B\n"
    "class User\n  fun f(x: Wrap[CtorC val]) => None\n" MAIN,
    KIND("CtorC val", "a class"));

  // Self-referencing default whose constraint names a later sibling type
  // parameter.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: D = Box[B->Both[A, A]] val,\n"
    "  D: Box[A] #read = Box[A] val] is B\n"
    "class User\n  fun f(x: Wrap[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: D = Box[B->Both[A, A]] val,\n"
    "  D: Box[A] #read = Box[A] val] is B\n"
    "class User\n  fun f(x: Wrap[I1 val]) => None\n" MAIN);

  // Self-referencing viewpoint nested inside a viewpoint-left intersection or
  // alias, and outer viewpoints with self- or non-self-referencing left sides.
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type ViewU8[L: Any #any] is L->U8\n"
    "type Wrap[A: CtorC #read, B: U8 = ViewU8[Both[B->A, A]]] is B\n"
    "class User\n  fun f(x: Wrap[CtorC val]) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type ViewU8[L: Any #any] is L->U8\n"
    "type Wrap[A: CtorC #read, B: U8 = ViewU8[Both[B->A, A]]] is B\n"
    "type Use is Wrap[CtorC val]\n"
    "class User\n  fun f(x: Use) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "class Box[T: Any #any]\n"
    "type Fn[A: CtorC #read] is\n"
    "  {[X: Any #any, B: Box[A] #read = Box[((B->A) & A)]](X)}\n"
    "class User\n"
    "  fun g(fn: Fn[CtorC val]) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "class Box[T: Any #any]\n"
    "type Wrap[A: CtorC #read,\n"
    "  B: Box[CtorC val] #read = Box[((B->A) & A)]] is B\n"
    "class User\n  fun f(x: Wrap[CtorC val]) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type ViewU8[L: Any #any] is L->U8\n"
    "type Wrap[A: CtorC #read, B: U8 = ViewU8[((B->A) & A)]] is B\n"
    "class User\n  fun f(x: Wrap[CtorC val]) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type ViewU8[L: Any #any] is L->U8\n"
    "type Wrap[A: CtorC #read, B: U8 = ViewU8[((B->A) & A)]] is B\n"
    "type Use is Wrap[CtorC val]\n"
    "class User\n  fun f(x: Use) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type ViewC[L: Any #any] is L->CtorC val\n"
    "type Wrap[A: CtorC #read,\n"
    "  B: CtorC #read = ViewC[B->Both[A, A]]] is B\n"
    "class User\n  fun f(x: Wrap[CtorC val]) => None\n" MAIN,
    KIND("CtorC val", "a class"));
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "type ViewCB[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: C #read,\n"
    "  B: CtorC #read = ViewCB[A->Both[C, C], B->CtorC val]] is B\n"
    "class User\n  fun f(x: Wrap[C box]) => None\n" MAIN,
    KIND("C ref", "a class"));

  // Use-before-definition alias chain with nested viewpoint-simplified
  // defaults.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Use is Wrap[C val]\n"
    "type Wrap[A: Any val, B: Box[A] #read = Box[B->Both[A, A]]] is Inner[B]\n"
    "type Inner[X: Any #any, Y: Box[X] ref = Box[Y->X] ref] is Y\n"
    "class User\n  fun f(x: Use) => None\n" MAIN,
    KIND("C val", "a class"));

  // Alias in expression position rejects an invalid intersection on a dropped
  // viewpoint left side.
  INVALID(DEF_DEFS
    "class CtorC\n  new create() => None\n"
    "class Maker[T: Any #any]\n  new create() => None\n"
    "type Wrap[A: CtorC #read,\n"
    "  B: CtorC #read = Both[A, A]->(B->CtorC val)] is Maker[B]\n"
    "actor Main\n  new create(env: Env) =>\n"
    "    Wrap[CtorC val].create()\n",
    KIND("CtorC val", "a class"));

  // Constraint `&` in a viewpoint-simplified default is accepted in constraint
  // position while still rejecting invalid intersections inside nominal type
  // arguments or in value position.
  VALID(DEF_DEFS
    "interface Tag[T: Any #any]\n"
    "type Wrap[A: Any #any, D: Any #any = (A & Tag[E->A] val),\n"
    "  E: C #read = C val] is D\n"
    "class Foo[T: Wrap[C val]]\n" MAIN);
  INVALID(DEF_DEFS
    "interface Tag[T: Any #any]\n"
    "type Wrap[A: Any #any, D: Any #any = (A & Tag[E->Both[A, A]] val),\n"
    "  E: C #read = C val] is D\n"
    "class Foo[T: Wrap[C val]]\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "interface Tag[T: Any #any]\n"
    "type Wrap[A: Any #any, D: Any #any = (A & Tag[E->A] val),\n"
    "  E: C #read = C val] is D\n"
    "class User\n  fun f(x: Wrap[C val]) => None\n" MAIN,
    KIND("C val", "a class"));

  // Early alias resolution during name resolution for iftype tuple supertypes
  // and subjects preserves pre-reduction intersection checks until alias paths
  // are finalized.
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[A] #read = Box[B->Id[A]]] is B\n"
    "type Pair is (Wrap[U8 val], U8)\n"
    "class Foo[X: Any #any, Y: Any #any]\n"
    "  fun f() =>\n"
    "    iftype (X, Y) <: Pair then None end\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any #any, B: Box[A] #read = Box[B->Both[A, A]]] is B\n"
    "type BadPair is (Wrap[C val], U8)\n"
    "class Foo[X: Any #any, Y: Any #any]\n"
    "  fun f() =>\n"
    "    iftype (X, Y) <: BadPair then None end\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "type Sub[X: Any #any, B: C ref = B->Id[X]] is B\n"
    "class Foo[T: C ref]\n"
    "  fun f() =>\n"
    "    iftype Sub[T] <: I1 ref then None end\n" MAIN);

  // Multi-slot alias defaults where an earlier slot resolves while a later slot
  // waits still check the earlier slot's pre-reduction intersections.
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Later[X: Any val, Y: Box[X] ref = Box[Y->X] ref] is Y\n"
    "type Two[A: Any val, B: Box[A] #read = Box[B->Id[A]],\n"
    "  D: Box[A] ref = Later[A]] is (B, D)\n"
    "type Use is Two[U8 val]\n"
    "class User\n  fun f(x: Use): (Box[U8 val], Box[U8 val] ref) => x\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Later[X: Any val, Y: Box[X] ref = Box[Y->X] ref] is Y\n"
    "type Two[A: Any val, B: Box[A] #read = Box[B->Both[A, A]],\n"
    "  D: Box[A] ref = Later[A]] is (B, D)\n"
    "type Use is Two[C val]\n"
    "class User\n  fun f(x: Use) => None\n" MAIN,
    KIND("C val", "a class"));

  // Arrow-left intersections dropped by viewpoint simplification inside alias
  // defaults and alias-owned lambda interfaces are checked at instantiations.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "class User\n  fun f(x: Outer[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "class User\n  fun f(x: Outer[I1 val]): U8 => x\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "class User\n  fun f(x: Outer[C val, U8]): U8 => x\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type OuterUnused[Z: Any val, W: Any #any = Wrap[C val]] is Z\n"
    "class User\n  fun f(x: OuterUnused[U8]): U8 => x\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type MidBox[Y: Any val, M: Any #any = Box[Wrap[Y]]] is M\n"
    "type Outer3Unused[Z: Any val, W: Any #any = Unused[MidBox[Z]]] is W\n"
    "class User\n  fun f(x: Outer3Unused[C val]): C => x\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type OuterUnusedWrap[Z: Any val, W: Any #any = Unused[Wrap[Z]]] is W\n"
    "class User\n  fun f(x: OuterUnusedWrap[C val]): C => x\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "type Outer2[Y: Any val, V: Any #any = Outer[Y]] is V\n"
    "class User\n  fun f(x: Outer2[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "type Outer2[Y: Any val, V: Any #any = Outer[Y]] is V\n"
    "class User\n  fun f(x: Outer2[I1 val]): U8 => x\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Outer[Z: Any val, W: Any #any = Wrap[Z]] is W\n"
    "type UseOuter is Outer[C val]\n"
    "class User\n  fun f(x: UseOuter) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Fn[Z: Any val] is {(): Wrap[Z]}\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Fn[Z: Any val] is {(): Wrap[Z]}\n"
    "class User\n  fun f(x: Fn[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type Fn[Z: Any val] is {(): Wrap[Z]}\n"
    "class User\n  fun f(x: Fn[I1 val]) => None\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Wrap[A: Any val, B: U8 = View[Box[Both[A, A]], B->U8]] is B\n"
    "type FnUnused[Z: Any val] is {(): Unused[Wrap[Z]]}\n"
    "class User\n  fun f(x: FnUnused[C val]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type WrapB[A: Any val, B: U8 = B->View[Box[(B & Both[A, A])], U8]] is B\n"
    "type OuterB[Z: Any val, W: Any #any = WrapB[Z]] is W\n"
    "class User\n  fun f(x: OuterB[C val]) => None\n" MAIN,
    KIND("B val", "a type parameter"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type WrapB[A: Any val, B: U8 = B->View[Box[(B & Both[A, A])], U8]] is B\n"
    "type FnB[Z: Any val] is {(): WrapB[Z]}\n"
    "class User\n  fun f(x: FnB[C val]) => None\n" MAIN,
    KIND("B val", "a type parameter"));

  // Parameterized alias bodies, nested default chains, sibling intersections
  // alongside valid propagated defaults, capability mismatches in defaults,
  // modified alias/viewpoint contexts, detached narrowing constraints, and
  // alias-lambda constraint prechecks.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type WrapB[A: Any val, B: U8 = B->View[Box[(B & Both[A, A])], U8]] is B\n"
    "type ParamBody[Z: Any val] is WrapB[Z]\n"
    "class User\n  fun f(x: ParamBody[C val]) => None\n" MAIN,
    KIND("B val", "a type parameter"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type WrapA[A: Any val, B: U8 = B->View[Box[Both[A, A]], U8]] is B\n"
    "type OuterW[Z: Any val, W: U8 = WrapA[W->Z]] is W\n"
    "class User\n  fun f(x: OuterW[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type WrapA[A: Any val, B: U8 = B->View[Box[Both[A, A]], U8]] is B\n"
    "type OuterW[Z: Any val, W: U8 = WrapA[W->Z]] is W\n"
    "class User\n  fun f(x: OuterW[I1 val]): U8 => x\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type GoodWrap[A: Any val, B: Box[A] ref = Box[B->Id[A]] ref] is B\n"
    "type Outer[Z: Any val, W: Any #any = (GoodWrap[Z], (Z & I1 val))] is W\n"
    "class User\n  fun f(x: Outer[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type GoodWrap[A: Any val, B: Box[A] ref = Box[B->Id[A]] ref] is B\n"
    "type Outer[Z: Any val, W: Any #any = (GoodWrap[Z], Both[Z, Z])] is W\n"
    "type UseOuter is Outer[C val]\n"
    "class User\n  fun f(x: UseOuter) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "type BoxCap[A: Any #any,\n"
    "  B: CtorIfc box = Box[B->Both[I1 iso, I2 ref]] box] is B\n"
    "class User\n  fun f(x: BoxCap[U8]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  INVALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "type BoxCap[A: Any #any,\n"
    "  B: CtorIfc box = Box[B->Both[I1 iso, I2 ref]] box] is B\n"
    "type UseBoxCap is BoxCap[U8]\n"
    "class User\n  fun f(x: UseBoxCap) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  INVALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "type BoxCap[A: Any #any,\n"
    "  B: CtorIfc box = Box[B->Both[I1 iso, I2 ref]] box] is B\n"
    "type OuterCap[Z: Any #any, W: Any #any = BoxCap[Z]] is W\n"
    "class User\n  fun f(x: OuterCap[U8]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  INVALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "type BoxCap[A: Any #any,\n"
    "  B: CtorIfc box = Box[B->Both[I1 iso, I2 ref]] box] is B\n"
    "type FnCap[Z: Any #any] is {(): BoxCap[Z]}\n"
    "class User\n  fun f(x: FnCap[U8]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  VALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "type BoxCap[A: Any #any,\n"
    "  B: CtorIfc val = Box[B->Both[I1 iso, I2 ref]] val] is B\n"
    "type UseBoxCap is BoxCap[U8]\n"
    "class User\n  fun f(x: UseBoxCap) => None\n" MAIN);
  INVALID(DEF_DEFS
    "type H[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is B\n"
    "type UseH is H[I2 ref]\n"
    "class User\n  fun f(x: UseH) => None\n" MAIN,
    NO_CAP("I2 ref", "I1 val"));
  VALID(DEF_DEFS
    "type HVal[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is B val\n"
    "type H[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is B\n"
    "type UseH is H[I2 ref]\n"
    "type FnVal[Z: Any #any] is {(): H[Z] val}\n"
    "class User\n"
    "  fun f(a: HVal[I2 ref], b: H[I2 ref] val, c: val->H[I2 ref],\n"
    "    d: UseH val, e: val->UseH, g: FnVal[I2 ref]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "type H[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is B\n"
    "class User\n  fun f(x: box->H[I2 ref]) => None\n" MAIN,
    CAPS("I2 box", "I1 val"));
  INVALID(DEF_DEFS
    "type H[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is B\n"
    "type FnBox[Z: Any #any] is {(): box->H[Z]}\n"
    "class User\n  fun f(x: FnBox[I2 ref]) => None\n" MAIN,
    CAPS("I2 box", "I1 val"));
  INVALID(DEF_DEFS
    "type H[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is B\n"
    "type OuterH[Z: Any #any, W: Any #any = H[Z]] is W\n"
    "type UseOuterH is OuterH[I2 ref]\n"
    "class User\n  fun f(x: box->UseOuterH) => None\n" MAIN,
    CAPS("I2 box", "I1 val"));
  INVALID(DEF_DEFS
    "type H[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is B\n"
    "type OuterH[Z: Any #any, W: Any #any = H[Z]] is W\n"
    "class User\n  fun f(x: box->OuterH[I2 ref]) => None\n" MAIN,
    CAPS("I2 box", "I1 val"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type HKind[A: Any #any,\n"
    "  B: Any #any = (E->View[Box[Both[A, A]], I2 ref] & I1 val),\n"
    "  E: C ref = C ref] is B\n"
    "class User\n  fun f(x: HKind[C val] val) => None\n" MAIN,
    KIND("C val", "a class"));

  // Union flattening inside a nested default does not silence an invalid
  // sibling intersection.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "class Pair[A: Any #any, B: Any #any]\n"
    "type GoodWrap[A: Any val, B: Box[A] ref = Box[B->Id[A]] ref] is B\n"
    "type Outer[X: Any val, Y: Any val,\n"
    "  W: Any #any = (X | Y | GoodWrap[U8] | Pair[U8, Both[X, X]])] is W\n"
    "class User\n  fun f(x: Outer[C val, C val]) => None\n" MAIN,
    KIND("C val", "a class"));

  // An invalid default reached through a renaming alias is still reported.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type WrapId[A: Any val,\n"
    "  B: U8 = B->View[Box[Both[A, A]], U8]] is B->A\n"
    "type Ren[A: Any val] is WrapId[A]\n"
    "type UseRen[Z: Any val] is Ren[Z]\n"
    "class User\n  fun f(x: UseRen[C val]) => None\n" MAIN,
    KIND("C val", "a class"));

  // Expression-position alias instantiation reports invalid defaults, accepts
  // overridden or unused defaults, and applies capability modifiers to
  // defaults.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type ExprWrap[A: Any val,\n"
    "  B: U8 = View[Box[Both[A, A]], B->U8]] is Box[B]\n"
    "class User\n  fun f() => ExprWrap[C val].create()\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type ExprWrap[A: Any val,\n"
    "  B: U8 = View[Box[Both[A, A]], B->U8]] is Box[B]\n"
    "class User\n  fun f() => ExprWrap[C val, U8].create()\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type ExprUnused[A: Any val,\n"
    "  B: U8 = View[Box[Both[A, A]], B->U8]] is Box[U8]\n"
    "class User\n  fun f() => ExprUnused[C val].create()\n" MAIN);
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type ExprMod[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is Box[B val]\n"
    "class User\n  fun f() => ExprMod[I2 ref].create()\n" MAIN);
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type ExprModBad[A: Any #any, B: Any #any = (E->A & I1 val),\n"
    "  E: C ref = C ref] is Box[box->B]\n"
    "class User\n  fun f() => ExprModBad[I2 ref].create()\n" MAIN,
    CAPS("I2 box", "I1 val"));

  // Unfolding a tuple alias on an iftype right-hand side still reports invalid
  // defaults on attached definitions it reaches.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Wrap[A: Any val, B: Box[A] #read = Box[B->Both[A, A]] val] is B\n"
    "type MyTuple[T: Wrap[C val] = Box[C val] val] is (U8, U8)\n"
    "class User[A: Any #any, B: Any #any]\n"
    "  fun f() =>\n"
    "    iftype (A, B) <: MyTuple then None end\n" MAIN,
    KIND("C val", "a class"));

  // Two references to the same alias with different capabilities each check
  // their own invalid intersection.
  INVALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "type LeftView[X: CtorIfc #read,\n"
    "  B: CtorIfc #read = Box[X->Both[I1 iso, I2 ref]] val] is B\n"
    "type BothViews[X: CtorIfc #read] is (LeftView[X val] | LeftView[X box])\n"
    "class User\n  fun f(x: BothViews[Box[U8] box]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));

  // An alias parameter used only inside a default's sibling constraint is
  // still checked for invalid intersections.
  INVALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Inner[A: CtorIfc #read,\n"
    "  B: U8 = E->View[Box[E->Both[I1 iso, I2 ref]], U8],\n"
    "  E: A = A] is B\n"
    "type Outer[Z: CtorIfc #read] is Inner[Z]\n"
    "class User\n  fun f(x: Outer[Box[U8] box]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  VALID(DEF_DEFS
    "interface CtorIfc\n  new create()\n"
    "class Box[T: Any #any] is CtorIfc\n  new create() => None\n"
    "type View[L: Any #any, R: Any #any] is L->R\n"
    "type Inner[A: CtorIfc #read,\n"
    "  B: U8 = E->View[Box[E->Both[I1 iso, I2 ref]], U8],\n"
    "  E: A = A] is B\n"
    "type Outer[Z: CtorIfc #read] is Inner[Z]\n"
    "class User\n  fun f(x: Outer[Box[U8] val]): U8 => x\n" MAIN);

  // Non-arrow intersection collapse inside a default type argument is checked.
  INVALID(DEF_DEFS
    "type Dup[A: Any val, B: Any #any = (A & A)] is B\n"
    "class User\n  fun f(x: Dup[C val]) => None\n" MAIN,
    KIND("C val", "a class"));

  // Earlier sibling nominal argument already checked unmodified does not
  // duplicate diagnostics when copied into a later simplified default.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type UseSib[A: Any val, B: Any val = B->A] is (A, B)\n"
    "class User\n  fun f(x: UseSib[Box[Both[C, C]] val]) => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "interface Tag[T: Any #any]\n"
    "type H[X: Any #any, Y: Any #any = (X & Tag[E->X] val),\n"
    "  E: C ref = C ref] is Y\n"
    "class User[A: I1 val, B: I1 val]\n"
    "  fun f() =>\n"
    "    iftype (A, B) <: (H[B], H[A]) then None end\n" MAIN);
  INVALID(DEF_DEFS
    "interface Tag[T: Any #any]\n"
    "type HGood[X: Any #any, Y: Any #any = (X & Tag[E->X] val),\n"
    "  E: C ref = C ref] is Y\n"
    "type HBad[X: Any #any,\n"
    "  Y: Any #any = (X & Tag[E->Both[C val, C val]] val),\n"
    "  E: C ref = C ref] is Y\n"
    "class User[A: I1 val, B: I1 val]\n"
    "  fun f() =>\n"
    "    iftype (A, B) <: (HBad[B], HGood[A]) then None end\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "interface Tag[T: Any #any]\n"
    "type ConWrap[A: Any #any, D: Any #any = (A & Tag[E->A] val),\n"
    "  E: C ref = C ref] is D\n"
    "type FnCon[Z: Any #any] is {[M: ConWrap[Z]](M)}\n"
    "class User\n  fun f(x: FnCon[C val]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "interface Tag[T: Any #any]\n"
    "type ConWrap[A: Any #any, D: Any #any = (A & Tag[E->Both[A, A]] val),\n"
    "  E: C ref = C ref] is D\n"
    "type FnCon[Z: Any #any] is {[M: ConWrap[Z]](M)}\n"
    "class User\n  fun f(x: FnCon[C val]) => None\n" MAIN,
    KIND("C val", "a class"));

  // Non-dangling earlier default substituted onto a viewpoint left side in an
  // alias body and at a direct use site.
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Alias[A: Any val, X: Any #any = Box[Both[A, A]],\n"
    "  B: Any #any = X->String val] is B\n"
    "class User\n  fun f(x: Alias[C val]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Alias[A: Any val, X: Any #any = Box[Both[A, A]],\n"
    "  B: Any #any = X->String val] is B\n"
    "type UseAlias is Alias[C val]\n"
    "class User\n  fun f(x: UseAlias) => None\n" MAIN,
    KIND("C val", "a class"));
  VALID(DEF_DEFS
    "class Box[T: Any #any]\n"
    "type Alias[A: Any val, X: Any #any = Box[Both[A, A]],\n"
    "  B: Any #any = X->String val] is B\n"
    "class User\n  fun f(x: Alias[I1 val]): String val => x\n" MAIN);

  // TK_QUALIFY: used alias type argument, unused alias type argument,
  // concrete constraint on modifying alias, and non-polymorphic alias with
  // generic apply().
  INVALID(DEF_DEFS
    "type Alias[A: Any #any] is Array[A]\n"
    "class User\n  fun f() => Alias[val->Both[C, C]].create()\n" MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "class User\n  fun f() => Unused[val->Both[C, C]].create()\n" MAIN);
  VALID(DEF_DEFS
    "class BoxClass[A: Any #any]\n"
    "type EitherC is (C iso | C ref)\n"
    "type MakeClass[A: C val] is BoxClass[val->A]\n"
    "class User\n  fun f() => MakeClass[val->EitherC].create()\n" MAIN);
  VALID(DEF_DEFS
    "class BoxClass[A: Any #any]\n"
    "type MakeClass[A: C val] is BoxClass[val->A]\n"
    "class User\n  fun f() => MakeClass[val->C ref].create()\n" MAIN);
  INVALID(DEF_DEFS
    "class BoxClass[A: Any #any]\n"
    "type MakeClass[A: C val] is BoxClass[val->A]\n"
    "class User\n  fun f() => MakeClass[ref->C ref].create()\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "class BoxC[T: C val]\n"
    "type EitherC is (C iso | C ref)\n"
    "type Bad is BoxC[box->EitherC]\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "class BoxAny[T: Any #any]\n"
    "type EitherC is (C iso | C ref)\n"
    "type Inner[X: BoxAny[C val]] is X\n"
    "type BadOuter is Inner[BoxAny[box->EitherC]]\n"
    "class User\n  fun f(x: BadOuter) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "primitive P\n"
    "  fun apply[A: Any #any]() => None\n"
    "type MyP is P\n"
    "class User\n  fun f() => MyP[val->Both[C, C]]()\n" MAIN,
    KIND("C ref", "a class"));

  // Recorded-step arrows (AST_FLAG_RECORDED_STEPS) and `#any*` capset
  // constraints.
  VALID(DEF_DEFS
    "class User[T: AliasOf[Cap^]]\n  fun f(x: T) => None\n" MAIN);
  VALID(DEF_DEFS
    "class User[T: Id[AliasOf[Cap^]]]\n  fun f(x: T) => None\n" MAIN);
  INVALID(DEF_DEFS
    "class User[T: Array[AliasOf[Cap^]]]\n  fun f(x: T) => None\n" MAIN,
    KIND("C iso^", "a class"));
  INVALID(DEF_DEFS
    "class User[T: BoxWrap[AliasOf[Cap^]]]\n  fun f(x: T) => None\n" MAIN,
    KIND("C iso^", "a class"));
  INVALID(DEF_DEFS
    "type Mixed[A: Any #any] is (A | Array[A])\n"
    "class User[T: Mixed[AliasOf[Cap^]]]\n  fun f(x: T) => None\n" MAIN,
    KIND("C iso^", "a class"));
  INVALID(DEF_DEFS
    "type LeftOnly[A: Any #any] is A->I1 val\n"
    "class D is LeftOnly[val->Both[C, C]]\n  fun i1() => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "class User[T: Any #any]\n"
    "  fun f() =>\n"
    "    iftype T <: AliasOf[Cap^] then None else None end\n" MAIN);
  INVALID(DEF_DEFS
    "type Bad is Array[AliasOf[CapDiff^]]\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type WrapAlias[X: Any #any*] is AliasOf[X]\n"
    "class User\n"
    "  fun f(x: WrapAlias[UseLeft[Holder[Both[C, C]] ref]^]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type Rec[A: Any #any] is (None | Array[Rec[U8]] | A->I1 val)\n"
    "type BadRec is AliasOf[Rec[Holder[Both[C, C]] ref]^]\n"
    "class User\n  fun f(x: BadRec) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "class User[T: Id[Array[Both[C, C]]] #any*]\n  fun f(x: T!) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type ArrLeftBad is Array[UseLeft[Holder[Both[C, C]] ref]]\n"
    "class User[T: Id[AliasOf[ArrLeftBad^]] #any*]\n"
    "  fun f(x: T!) => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "class User[T: Id[Both[C, C]] #any*]\n  fun f(x: T!) => None\n" MAIN);

  // Deferred arrows inside nominal type arguments of alias bodies still reduce
  // during nominal and alias constraint checks.
  VALID(DEF_DEFS
    "class BoxC[T: C val]\n"
    "type EitherC is (C iso | C ref)\n"
    "type Alias is BoxC[val->EitherC]\n"
    "class User\n  fun f(x: Alias) => None\n" MAIN);
  VALID(DEF_DEFS
    "class BoxC[T: C val]\n"
    "type EitherC is (C iso | C ref)\n"
    "type Inner[X: BoxC[C val]] is X\n"
    "type Outer is Inner[BoxC[val->EitherC]]\n"
    "class User\n  fun f(x: Outer) => None\n" MAIN);
  VALID(DEF_DEFS
    "class BoxIf[T: Any #any]\n"
    "  fun box foo() iftype T <: I1 val => None\n"
    "  fun box foo() => None\n"
    "type Alias is BoxIf[val->(I1 ref & I2 box)]\n"
    "class User\n  fun f(x: Alias) => None\n" MAIN);

  // A nested viewpoint reduces the same way across modifying alias type
  // arguments, unreduced outer arrows, reify_default, and
  // reduce_deferred_arrows. T^->(iso->(C ref, C ref)) is a pair of C iso^.
  VALID(DEF_DEFS
    "type IsoView[T: C #any, X: Any #any] is T iso^->X\n"
    "class BoxAny[A: Any #any*]\n"
    "class User[T: C iso]\n"
    "  fun g(x: BoxAny[IsoView[T, iso->(Id[C ref], Id[C ref])]]):\n"
    "    BoxAny[(C iso^, C iso^)] box => x\n" MAIN);
  VALID(DEF_DEFS
    "type IsoView[T: C #any, X: Any #any] is T iso^->X\n"
    "class BoxAny[A: Any #any*]\n"
    "class User[T: C iso]\n"
    "  fun g(x: BoxAny[IsoView[T, iso->(C ref, C ref)]]):\n"
    "    BoxAny[(C iso^, C iso^)] box => x\n" MAIN);
  VALID(DEF_DEFS
    "type R[X: Any #any] is\n"
    "  (None | {(): ((X & I1 val),\n"
    "    Array[R[Id[ref->Both[I1 ref, I2 box]] val]])})\n"
    "class User\n  fun f(x: R[I2 val]) => None\n" MAIN);
  VALID(DEF_DEFS
    "type IsoView[T: C #any, X: Any #any] is T iso^->X\n"
    "type MaybeAlias[A: Any #any*] is (None | A!)\n"
    "class BoxAny[A: Any #any*]\n"
    "class User[T: C iso]\n"
    "  fun f(x: BoxAny[T^->MaybeAlias[IsoView[T, iso->(Id[C ref],\n"
    "    Id[C ref])]]]): BoxAny[(None | (C iso^, C iso^))] box => x\n" MAIN);
  VALID(DEF_DEFS
    "type IsoView[T: C #any, X: Any #any] is T iso^->X\n"
    "type Mod[X: Any #any*] is X!\n"
    "class User[T: C iso]\n"
    "  fun f(x: ref->Mod[IsoView[T, iso->(Id[C ref], Id[C ref])]]):\n"
    "    (C iso, C iso) => x\n" MAIN);
  VALID(DEF_DEFS
    "type IsoView[T: C #any, X: Any #any] is T iso^->X\n"
    "type Mod[X: Any #any*] is X!\n"
    "class User[T: C iso]\n"
    "  fun f(x: Mod[IsoView[T, Both[(ref->(Id[I1 ref], Id[I1 ref]) |\n"
    "    Any val), I2 val]]]) => None\n" MAIN);
  // Two I1 iso don't fold into an Any val, as they don't when they are written
  // out.
  INVALID(DEF_DEFS
    "type IsoView[T: C #any, X: Any #any] is T iso^->X\n"
    "type Mod[X: Any #any*] is X!\n"
    "class User[T: C iso]\n"
    "  fun f(x: Mod[IsoView[T, Both[(iso->(Id[I1 ref], Id[I1 ref]) |\n"
    "    Any val), I2 val]]]) => None\n" MAIN,
    KIND("((I1 iso, I1 iso) | Any val)", "a union type"));
  VALID(DEF_DEFS
    "type Rec is (None | Array[Rec] val)\n"
    "class BoxAny[A: Any #any*]\n"
    "class User[T: C iso]\n"
    "  fun f(x: BoxAny[T iso^->(iso->(C ref, C ref), Rec)]):\n"
    "    BoxAny[((C iso^, C iso^), Rec)] box => x\n" MAIN);
  VALID(DEF_DEFS
    "class BoxDef[A: Any #any*, B: Any #any* = A]\n"
    "class User[T: C iso]\n"
    "  fun f(x: BoxDef[T^->(iso->(C ref, C ref))]):\n"
    "    BoxDef[(C iso^, C iso^), (C iso^, C iso^)] box => x\n" MAIN);
  VALID(DEF_DEFS
    "type Rec is (None | Array[box->Rec])\n"
    "class BoxAny[T: Any #any]\n"
    "primitive Caller\n"
    "  fun f[A: Any #any, B: Any #any = A](x: BoxAny[B]) => None\n"
    "class User\n"
    "  fun g() =>\n"
    "    let b: BoxAny[box->Rec] = BoxAny[box->Rec]\n"
    "    Caller.f[box->Rec](b)\n" MAIN);
  VALID(DEF_DEFS
    "class MK\n"
    "type Mod[X: Any #any*] is X!\n"
    "type Outer[B: Any #any] is Mod[ref->(B->Both[I1 ref, I2 box])]\n"
    "class User\n  fun f(x: Outer[val->MK ref]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "class MK\n"
    "type Mod[X: Any #any*] is X!\n"
    "type Outer[B: Any #any] is Mod[ref->(B->Both[I1 ref, I2 box])]\n"
    "class User\n  fun f(x: Outer[ref->MK ref]) => None\n" MAIN,
    CAPS("I1 ref", "I2 box"));

  // Arrow left sides inside nominal type arguments of aliases, alias-lambdas,
  // and nominal defaults.
  VALID(DEF_DEFS
    "type UnusedParam[T: Any #read] is Array[T->I1 val]\n" MAIN);
  VALID(DEF_DEFS
    "type UnusedParam[T: Any #read] is Array[T->I1 val]\n"
    "class User\n  fun f(x: UnusedParam[Holder[I1] val]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "type UnusedParam[T: Any #read] is Array[T->I1 val]\n"
    "class User\n  fun f(x: UnusedParam[Holder[(C & C)] ref]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "interface MkCon\n  new create()\n"
    "class ConHolder[A: Any #any] is MkCon\n  new create() => None\n"
    "class Box[A: MkCon #read, B: Any #any = A->I1]\n"
    "type Alias[T: Any #any] is Box[ConHolder[(T & I2)]]\n"
    "class User\n  fun f(x: Alias[I1]) => None\n" MAIN);
  VALID(DEF_DEFS
    "interface MkCon\n  new create()\n"
    "class ConHolder[A: Any #any] is MkCon\n  new create() => None\n"
    "class Box[A: MkCon #read, B: Any #any = A->I1]\n"
    "type UnusedBox is Box[ConHolder[(C & C)]]\n" MAIN);
  INVALID(DEF_DEFS
    "interface MkCon\n  new create()\n"
    "class ConHolder[A: Any #any] is MkCon\n  new create() => None\n"
    "type Alias2[X: MkCon #read] is Array[val->(X->I1 val)]\n"
    "class User\n"
    "  fun f(x: Alias2[ConHolder[(C & C)] ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "interface MkCon\n  new create()\n"
    "class ConHolder[A: Any #any] is MkCon\n  new create() => None\n"
    "type L2[X: MkCon #read] is {(Array[val->(X->I1 val)]): None}\n"
    "class User\n"
    "  fun f(x: L2[ConHolder[(C & C)] ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->I1] is B\n"
    "type L[A: Any #any] is {(Array[WithDef[Holder[(A & A)]]]): None}\n"
    "class User\n  fun f(x: L[C]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->I1] is B\n"
    "type F1 is {[A: Any #any](WithDef[Holder[(A & A)] ref]): None}\n"
    "class User\n  fun f(x: F1) => None\n" MAIN,
    KIND("A #any", "a type parameter"));
  INVALID(DEF_DEFS
    "type ViewDirect[A: Any #read] is Array[A->I1 val]\n"
    "class User\n  fun f(x: ViewDirect[Holder[Both[C, C]] val]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "interface MkCon\n  new create()\n"
    "class ConHolder[A: Any #any] is MkCon\n  new create() => None\n"
    "class Box[A: MkCon #read, B: Any #any = A->I1]\n"
    "class User\n  fun f(x: Box[ConHolder[(C & C)]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "interface MkCon\n  new create()\n"
    "class NeedsI1[X: I1 val] is MkCon\n  new create() => None\n"
    "class Box[A: MkCon #read, B: Any #any = A->I1]\n"
    "class User\n  fun f(x: Box[NeedsI1[C]]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "class NeedsI1[X: I1 val]\n"
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class User\n  fun f(x: WithDef[NeedsI1[C]]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "class HolderAny[A]\n"
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "type AliasCap[A, B: Any #any = WithDef[HolderAny[A ref] ref]] is B\n"
    "class User\n  fun f[T](x: AliasCap[T]) => None\n" MAIN,
    "can't apply capability 'ref' to type parameter 'T'");
  {
    TearDown();
    SetUp();
    const char* errs[] = {
      "type argument is outside its constraint",
      "type argument is outside its constraint",
      NULL};
    DO(test_expected_errors(DEF_DEFS
      "class NeedsI1[X: I1 val]\n"
      "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
      "type AliasCon[A: Any #any, B: Any #any = WithDef[NeedsI1[A] ref]] is B\n"
      "class User\n  fun f(x: AliasCon[C]) => None\n" MAIN,
      "verify", errs));
  }
  INVALID_TWICE(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class Box[A: (C val | C box),\n"
    "  B: Any #any = WithDef[Holder[(VB[A] val & I1 val)]]]\n"
    "primitive P\n  fun f(x: Box[this->C ref]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID_TWICE(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is Array[B]\n"
    "class Box[A: (C val | C box),\n"
    "  B: Any #any = WithDef[Holder[(VB[A] val & I1 val)]]]\n"
    "primitive P\n  fun f(x: Box[this->C ref]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "type WithDefBoth[A: Any #any, B: Any #any = A->Id[I1 val]] is (A | B)\n"
    "class User\n  fun f(x: WithDefBoth[Holder[(C & C)]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "interface MkCon\n  new create()\n"
    "class ConHolder[A: Any #any] is MkCon\n  new create() => None\n"
    "type BadWrap[A: Any #any] is ConHolder[A]\n"
    "class Box[A: MkCon #read, B: Any #any = A->Id[I1 val]]\n"
    "class User\n  fun f(x: Box[BadWrap[(C & C)]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type BadWrap[A: Any #any] is Holder[A]\n"
    "type WithDefBoth[A: Any #any, B: Any #any = A->Id[I1 val]] is (A | B)\n"
    "class User\n  fun f(x: WithDefBoth[BadWrap[(C & C)]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "type AliasUnused[A: Any #any,\n"
    "  B: Any #any = WithDef[Holder[(A & A)] ref]] is B\n"
    "class User\n  fun f(x: Drop[AliasUnused[C], U8]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "class HolderAny[A]\n"
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "type AliasUnusedCap[A,\n"
    "  B: Any #any = WithDef[HolderAny[A ref] ref]] is B\n"
    "class User\n  fun f[T](x: Drop[AliasUnusedCap[T], U8]) => None\n" MAIN,
    "can't apply capability 'ref' to type parameter 'T'");

  // Single-error deduplication on unmodified alias typeargs, tuples, and
  // nominal results of viewed aliases (while still checking written nominals).
  INVALID(DEF_DEFS
    "class User\n  fun f(x: Id[box->Both[I1 iso, I2 ref]]) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  INVALID(DEF_DEFS
    "class User\n  fun f(x: BoxWrap[box->Both[I1 iso, I2 ref]]) => None\n"
    MAIN,
    CAPS("I1 tag", "I2 box"));
  INVALID(DEF_DEFS
    "class User\n  fun f(x: box->(Both[I1 iso, I2 ref], U8)) => None\n" MAIN,
    CAPS("I1 tag", "I2 box"));
  INVALID(DEF_DEFS
    "type InG[A: Any #any, B: Any #any] is Holder[(A & B)]\n"
    "class User\n  fun f(x: val->InG[I1 iso, I2 ref]) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(DEF_DEFS
    "type InG2[A: Any #any, B: Any #any] is Holder[Both[A, B]]\n"
    "class User\n  fun f(x: val->InG2[I1 iso, I2 ref]) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(DEF_DEFS
    "class User\n"
    "  fun f(x: val->(Id[U8] | Holder[(I1 iso & I2 ref)])) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(DEF_DEFS
    "class User\n"
    "  fun f(x: val->(Id[U8] | Holder[val->Both[C, C]])) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "trait T1[A: Any #any]\n  fun t1()\n"
    "interface I3\n  fun i3()\n"
    "type T1Wrap is T1[(I1 iso & I2 ref)] iso\n"
    "class User\n  fun f(x: (I3 val & val->T1Wrap)) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(DEF_DEFS
    "trait T1[A: Any #any]\n  fun t1()\n"
    "interface I3\n  fun i3()\n"
    "class User\n"
    "  fun f(x: (I3 val & val->Id[T1[(I1 iso & I2 ref)] iso])) => None\n"
    MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(DEF_DEFS
    "class User\n"
    "  fun f(x: this->(Id[U8] | Holder[(I1 iso & I2 ref)])) => None\n" MAIN,
    NO_CAP("I1 iso", "I2 ref"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Id[I1 val]] is B\n"
    "class User\n  fun f(x: val->WithDef[Holder[Both[C, C]] ref]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = (A val)->Id[I1 val]] is B\n"
    "class User\n  fun f(x: val->WithDef[Holder[Both[C, C]] ref]) => None\n"
    MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->Id[I1 val]\n"
    "class User\n"
    "  fun f(x: val->UseLeft[Holder[Both[C, C]] ref]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type TrWrap is Holder[(C & C)]\n"
    "class User[T: AliasOf[TrWrap^]]\n  fun f(x: T) => None\n" MAIN,
    KIND("C ref", "a class"));

  // `this` is checked as ref for a reduced viewed alias intersection inside a
  // primitive, including generic default type arguments and unreachable
  // iftype / method-guard branches.
  VALID(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "primitive P\n"
    "  fun f[T: (C val | C box)]() =>\n"
    "    iftype T <: String then\n"
    "      let x: (val->Both[VB[this->T] val, I1 val] | None) = None\n"
    "    end\n"
    "  fun g[T: (C val | C box)]() iftype T <: String =>\n"
    "    let x: (val->Both[VB[this->T] val, I1 val] | None) = None\n"
    "  fun g[T: (C val | C box)]() => None\n" MAIN);
  INVALID(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "primitive P\n"
    "  fun f[T: Any #any]() =>\n"
    "    iftype T <: C ref then\n"
    "      let x: (val->Both[VB[this->T] val, I1 val] | None) = None\n"
    "    end\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "primitive P\n"
    "  fun f(x: val->Both[VB[this->C ref] val, I1 val]) => None\n" MAIN,
    "type argument is outside its constraint");
  VALID(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "primitive P\n"
    "  fun f(x: val->Both[VB[this->C val] val, I1 val]) => None\n" MAIN);
  VALID(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "class Cls\n"
    "  fun f(x: val->Both[VB[this->C val] val, I1 val]) => None\n" MAIN);
  INVALID(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "primitive P\n"
    "  fun f(x: val->(VB[this->C ref] val & Id[I1 val])) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID_TWICE(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "class Box[T: (C val | C box),\n"
    "  U: Any #any = val->Both[VB[T] val, I1 val]]\n"
    "primitive P\n"
    "  fun g(x: Box[this->C ref]) => None\n" MAIN,
    "type argument is outside its constraint");
  VALID(DEF_DEFS
    "trait VB[A: (C val | C box)]\n"
    "class Box[T: (C val | C box),\n"
    "  U: Any #any = val->Both[VB[T] val, I1 val]]\n"
    "primitive P\n"
    "  fun g(x: Box[this->C val]) => None\n" MAIN);

  // Error-free validity queries still reject AST_FLAG_ISECT_CHECKED types;
  // reify clears the flag, while typealias_reify_keep_isects keeps it.
  {
    TearDown();
    SetUp();
    const char* src = DEF_DEFS
      "interface J\n  fun j()\n"
      "trait VB[A: (C val | C box)]\n"
      "type Either is (J iso | J ref)\n"
      "type WithI[A: Any #any] is (I1 ref & A)\n"
      "type InG2[A: Any #any, B: Any #any] is Holder[Both[A, B]]\n"
      "class User\n"
      "  fun f(x: box->Both[I1 iso, I2 ref], y: val->WithI[Either],\n"
      "    z: val->InG2[I1 iso, I2 ref]) => None\n"
      "primitive P\n"
      "  fun g(px: val->Both[VB[this->C ref] val, I1 val],\n"
      "    py: val->Both[VB[this->C val] val, I1 val]) => None\n"
      MAIN;
    DO(test_compile(src, "flatten"));
    ast_t* x_type = type_of("x");
    ast_t* y_type = type_of("y");
    ast_t* z_type = type_of("z");
    ast_t* px_type = type_of("px");
    ast_t* py_type = type_of("py");
    ASSERT_NE(x_type, (void*)NULL);
    ASSERT_NE(y_type, (void*)NULL);
    ASSERT_NE(z_type, (void*)NULL);
    ASSERT_NE(px_type, (void*)NULL);
    ASSERT_NE(py_type, (void*)NULL);
    ASSERT_TRUE(ast_checkflag(x_type, AST_FLAG_ISECT_CHECKED));
    ASSERT_TRUE(ast_checkflag(y_type, AST_FLAG_ISECT_CHECKED));
    ast_t* z_alias = ast_child(ast_childidx(z_type, 2));
    ASSERT_NE(z_alias, (void*)NULL);
    ASSERT_EQ(ast_id(z_alias), TK_TYPEALIASREF);
    ASSERT_TRUE(ast_checkflag(z_alias, AST_FLAG_ISECT_CHECKED));
    ast_t* none = ast_blank(TK_NONE);
    ast_t* reified = reify(x_type, none, none, &opt, true);
    ASSERT_NE(reified, (void*)NULL);
    ASSERT_FALSE(ast_checkflag(reified, AST_FLAG_ISECT_CHECKED));
    ast_free_unattached(reified);
    ast_t* z_reified = reify(z_alias, none, none, &opt, true);
    ASSERT_NE(z_reified, (void*)NULL);
    ASSERT_FALSE(ast_checkflag(z_reified, AST_FLAG_ISECT_CHECKED));
    ast_free_unattached(z_reified);
    ast_t* defer_reified = reify_defer_arrows(x_type, none, none, &opt, true);
    ASSERT_NE(defer_reified, (void*)NULL);
    ASSERT_FALSE(ast_checkflag(defer_reified, AST_FLAG_ISECT_CHECKED));
    ast_free_unattached(defer_reified);
    ast_t* z_defer = reify_defer_arrows(z_alias, none, none, &opt, true);
    ASSERT_NE(z_defer, (void*)NULL);
    ASSERT_FALSE(ast_checkflag(z_defer, AST_FLAG_ISECT_CHECKED));
    ast_free_unattached(z_defer);
    typealias_precheck_t* prechecks = NULL;
    ast_t* kept = typealias_reify_keep_isects(x_type, none, none, &opt,
      &prechecks);
    ASSERT_NE(kept, (void*)NULL);
    ASSERT_TRUE(ast_checkflag(kept, AST_FLAG_ISECT_CHECKED));
    ast_free_unattached(kept);
    typealias_precheck_free(prechecks);
    ast_t* z_kept = typealias_reify_keep_isects(z_alias, none, none, &opt,
      &prechecks);
    ASSERT_NE(z_kept, (void*)NULL);
    ASSERT_TRUE(ast_checkflag(z_kept, AST_FLAG_ISECT_CHECKED));
    ast_free_unattached(z_kept);
    typealias_precheck_free(prechecks);
    ast_free_unattached(none);
    ASSERT_FALSE(isect_types_valid(x_type, &opt));
    ASSERT_TRUE(isect_types_valid(y_type, &opt));
    ASSERT_FALSE(isect_types_valid(z_type, &opt));
    // The constraint of a type argument isn't a part of this check.
    ASSERT_TRUE(isect_types_valid(px_type, &opt));
    ASSERT_TRUE(isect_types_valid(py_type, &opt));
    ASSERT_EQ(errors_get_count(opt.check.errors), (size_t)0);
  }

  // Union folding does not drop members with deferred intersections.
  INVALID(DEF_DEFS
    "type Bad is (I1 val & (Both[C val, C val] | I1 val))\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Bad is (Both[C val, C val] | I1 val)\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Bad is (I1 val | Both[C val, C val])\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Bad[A: I1 val] is ((A & C val) | I1 val)\n"
    "class User\n  fun f(x: Bad[I1 val]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Bad[A: I1 val] is (A | I1 val)\n"
    "class User\n  fun f(x: Bad[Both[C val, C val]]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any = (Both[C val, C val] | I1 val)] is A\n"
    "class User\n  fun f(x: WithDef) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: I1 val, B: Any #any = (A | I1 val)] is B\n"
    "class User\n  fun f(x: WithDef[Both[C val, C val]]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any = ({(): Both[C val, C val]} val | Any val)]\n"
    "  is A\n"
    "class User\n  fun f(x: WithDef) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Bad is ({(): Both[C val, C val]} val | Any val)\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Bad is {(): (Both[C val, C val] | I1 val)}\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Bad[A: I1 val] is {(): (A | I1 val)}\n"
    "class User\n  fun f(x: Bad[Both[C val, C val]]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Bad[A: I1 val] is (BoxWrap[A] val | Any val)\n"
    "class User\n  fun f(x: Bad[Both[C val, C val]]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class User\n"
    "  fun box f(x: Id[((C val, this->U8) | (Both[C val, C val], U8))]) =>\n"
    "    None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class User\n  fun f(x: Id[(Both[C val, C val] | I1 val)]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class User\n  fun f(x: Id[(I1 val | Both[C val, C val])]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class User\n"
    "  fun f(x: Id[(Id[Both[C val, C val]] | I1 val)]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type HasBadDef[A: Any #any = Both[C val, C val]] is A\n"
    "class User\n  fun f(x: Id[(HasBadDef | I1 val)]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type FoldedBad is (Both[C val, C val] | I1 val)\n"
    "class User\n  fun f(x: Id[(FoldedBad | I1 val)]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class User\n  fun f(x: Id[((C val & C val) | I1 val)]) => None\n" MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "class User\n"
    "  fun box f(x: this->(((C val & C val) | I1 val) | Id[I1 val])) => None\n"
    MAIN,
    KIND("C val", "a class"));
  INVALID(DEF_DEFS
    "type Hidden is (((I1 trn^ | I1 val) & I2 val) | I2 val)\n"
    "type Inner[A: Any #any*] is {(): A}\n"
    "type Outer[B: C #read] is {(): Inner[B->Hidden]}\n"
    "class User\n  fun f(x: Outer[C box]) => None\n" MAIN,
    CAPS("I1 box", "I2 val"));
  INVALID(DEF_DEFS
    "type Bad is (((I1 iso^ | I1 val) & I2 val) | I2 val)\n"
    "class User\n  fun f(x: Bad!) => None\n" MAIN,
    "a union type");
  INVALID(DEF_DEFS
    "type Bad is (((I1 trn^ | I1 val) & I2 val) | I2 val)\n"
    "class User\n  fun f(x: box->Bad) => None\n" MAIN,
    CAPS("I1 box", "I2 val"));
  INVALID(DEF_DEFS
    "interface G1[Z: Any #any]\n  fun g1()\n"
    "type First[A: Any #any, B: (C val | C box)] is (A | Array[First[A, B]])\n"
    "type Bad[G: (C val | C box)] is\n"
    "  ((G1[First[U8, G]] val & I2 val) | G1[First[U8, G]] val)\n"
    "primitive P\n  fun f(x: Bad[this->C ref]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "interface G1[Z: Any #any]\n  fun g1()\n"
    "class Boxed[X: (C val | C box)]\n"
    "type First[A: Any #any, B: Any #any] is (A | Array[First[A, B]])\n"
    "type Bad[G: Any #any] is\n"
    "  ((G1[First[U8, G]] val & I2 val) | G1[First[U8, G]] val)\n"
    "primitive P\n  fun f(x: Bad[Boxed[this->C ref]]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "interface G1[Z: Any #any]\n  fun g1()\n"
    "class Boxed[X: (C val | C box)]\n"
    "type First[A: Any #any, B: Any #any] is (A | Array[First[A, B]])\n"
    "type Bad[G: (C val | C box)] is\n"
    "  ((G1[First[U8, Boxed[G]]] val & I2 val) | G1[First[U8, Boxed[G]]] val)\n"
    "primitive P\n  fun f(x: Bad[this->C ref]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "interface G1[Z: Any #any]\n  fun g1()\n"
    "class Boxed[X: (C val | C box)]\n"
    "type Drop1[B: Any #any] is U8\n"
    "type Wrap[B: Any #any] is G1[Drop1[B]] val\n"
    "type Bad[G: Any #any] is ((Wrap[G] & I2 val) | Wrap[G])\n"
    "primitive P\n  fun f(x: Bad[Boxed[this->C ref]]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "class Boxed[X: (C val | C box)]\n"
    "type Loop[B: Any #any] is {(U8): Array[Loop[B]]} val\n"
    "type Bad[G: Any #any] is ((Loop[G] & I2 val) | Loop[G])\n"
    "primitive P\n  fun f(x: Bad[Boxed[this->C ref]]) => None\n" MAIN,
    "type argument is outside its constraint");
  INVALID(DEF_DEFS
    "type BothStar[A: Any #any*, B: Any #any] is (A & B)\n"
    "type Bad is (BothStar[(I1 iso^ | I1 val), I2 val] | I2 val)\n"
    "class User\n  fun f(x: Bad!) => None\n" MAIN,
    "a union type");
  INVALID(DEF_DEFS
    "interface G1[Z: Any #any*]\n  fun g1()\n"
    "type U is (I1 iso^ | I1 val)\n"
    "type Bad is ((G1[U] val & U & I2 val) | I2 val)\n"
    "class User\n  fun f(x: Bad!) => None\n" MAIN,
    "a union type");
  {
    TearDown();
    SetUp();
    DO(test_compile(DEF_DEFS
      "type Good is (I1 val & (Both[I1 val, I2 val] | I1 val))\n"
      "class User\n  fun f(x: Good) => None\n" MAIN, "ir"));
  }
  {
    TearDown();
    SetUp();
    DO(test_compile(DEF_DEFS
      "type A0 is C val\n"
      "type B0 is C val\n"
      "type A1 is (A0 | B0)\n"
      "type View[Y: C #any] is Y->U8\n"
      "class User\n  fun f(x: View[A1]) => None\n" MAIN, "verify"));
    ASSERT_ID(TK_UNIONTYPE, typealias_body(lookup_type("A1")));
  }
  {
    TearDown();
    SetUp();
    DO(test_compile(DEF_DEFS
      "type ValidIsect is (I1 val & I2 val)\n"
      "type M is (Holder[ValidIsect] val | Holder[(I1 val & I2 val)] val)\n"
      "class User\n"
      "  fun f[Y: Holder[ValidIsect] #any](x: Y) => None\n"
      "  fun g(x: M) => f[M](x)\n" MAIN, "verify"));
    ASSERT_ID(TK_UNIONTYPE, typealias_body(lookup_type("M")));
  }
  VALID(DEF_DEFS
    "type Bad is (I1 val & (Both[C val, C val] | I1 val))\n" MAIN);

  // Recorded-step reductions in alias bodies keep pre-resolution types for
  // intersection checking.
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Bad is AliasOf[UseLeft[Holder[Both[C, C]] ref]^]\n"
    "class User\n  fun f(x: Bad) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Mid is AliasOf[UseLeft[Holder[Both[C, C]] ref]^]\n"
    "type Outer is Mid\n"
    "class User\n  fun f(x: Outer) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Mid[T: Any #any] is AliasOf[UseLeft[Holder[T] ref]^]\n"
    "type Outer[T: Any #any] is Mid[T]\n"
    "class User\n  fun f(x: Outer[Both[C, C]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Mid is AliasOf[UseLeft[Holder[Both[C, C]] ref]^]\n"
    "type Outer is Id[Mid]\n"
    "class User\n  fun f(x: val->Outer) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Bad is AliasOf[UseLeft[Holder[Both[C, C]] ref]^]\n"
    "class User\n  fun f(x: val->Bad) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Bad is AliasOf[UseLeft[Holder[Both[C, C]] ref]^]\n"
    "class User\n  fun f(x: Bad val) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Bad is AliasOf[UseLeft[Holder[Both[C, C]] ref]^]\n"
    "class User\n  fun f(x: Bad!) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Bad[T: Any #any] is AliasOf[UseLeft[Holder[T] ref]^]\n"
    "class User\n  fun f(x: Bad[Both[C, C]]) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Box[X: Any #any] is Holder[X]\n"
    "type Bad is Box[AliasOf[UseLeft[Holder[Both[C, C]] ref]^]]\n"
    "class User[T: Bad]\n  fun f(x: T) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type R is (None | Array[R] | AliasOf[UseLeft[Holder[Both[C, C]] ref]^])\n"
    "class User\n  fun f(x: R) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Two is (AliasOf[UseLeft[Holder[Both[C, C]] ref]^] |\n"
    "  AliasOf[UseLeft[Holder[I1 val] ref]^])\n"
    "class User\n  fun f(x: Two) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type CapRef is (C ref & I1 ref)\n"
    "type ConNomBad is Holder[AliasOf[CapRef^]] ref\n"
    "class User[T: ConNomBad]\n  fun f(x: T) => None\n" MAIN,
    KIND("C ref^", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Mid[T: Any #any] is AliasOf[UseLeft[Holder[T] ref]^]\n"
    "type Inner[T: Any #any] is Mid[T]\n"
    "class Trigger\n"
    "  fun f(x: AliasOf[Inner[I1 val]]) => None\n"
    "type Outer is Inner[AliasOf[UseLeft[Holder[Both[C, C]] ref]^]]\n"
    "class User\n  fun f(x: Outer) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type R[X: Any #any] is ((I1 val & I2 val) |\n"
    "  AliasOf[UseLeft[Array[R[Holder[X]]] ref]^])\n"
    "class User\n  fun f(x: AliasOf[R[I1 val]]) => None\n" MAIN,
    "its type arguments grow at each level of the recursion");
  INVALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Inner[T: Any #any] is AliasOf[UseLeft[Holder[T] ref]^]\n"
    "class Trigger\n"
    "  fun f(x: AliasOf[Inner[I1 val]]) => None\n"
    "type R[X: Any #any] is ((I1 val & I2 val) | Inner[Array[R[Holder[X]]]])\n"
    "class User\n  fun f(x: R[Both[C, C]]) => None\n" MAIN,
    "its type arguments grow at each level of the recursion");
  INVALID(DEF_DEFS
    "type UseLeft[X: Any #any] is X->I1 val\n"
    "type R[A: Any #any, B: Any #any] is (None | Array[R[B, A]] | Holder[A])\n"
    "type Outer is R[I1 val, AliasOf[UseLeft[Holder[Both[C, C]] ref]^]]\n"
    "class User\n  fun f(x: Outer) => None\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type R[A: Any #any, B: Any #any] is (None | Array[R[B, A]] | Holder[A])\n"
    "type S[X: Any #any] is (None | R[I1 val, Array[S[Holder[X]]]])\n"
    "class User\n  fun f(x: S[I1 val]) => None\n" MAIN,
    "its type arguments grow at each level of the recursion");
  VALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Inner[T: Any #any] is AliasOf[Drop[T, UseLeft[Holder[I1 val] ref]]^]\n"
    "type Outer is Inner[AliasOf[Both[C, C]^]]\n"
    "class User\n  fun f(x: Outer) => None\n" MAIN);
  VALID(DEF_DEFS
    "type ConOk is AliasOf[Cap^]\n"
    "class User[T: ConOk]\n  fun f(x: T) => None\n" MAIN);
  {
    TearDown();
    SetUp();
    const char* src = DEF_DEFS
      "type UseLeft[A: Any #any] is A->I1 val\n"
      "type OnlyNom is Holder[AliasOf[UseLeft[Holder[Both[C, C]] ref]^]]\n"
      "type TopBad is AliasOf[Both[C, C]^]\n"
      "class User\n"
      "  fun f(a: OnlyNom, b: TopBad) => None\n" MAIN;
    DO(test_compile(src, "typealias_recursion"));
    ast_t* user = lookup_type("User");
    ASSERT_NE(user, (void*)NULL);
    ast_t* f = lookup_member("User", "f");
    ASSERT_NE(f, (void*)NULL);
    ast_t* params = ast_childidx(f, 3);
    ast_t* only_nom = ast_childidx(ast_childidx(params, 0), 1);
    ast_t* top_bad = ast_childidx(ast_childidx(params, 1), 1);
    ASSERT_FALSE(isect_types_valid(only_nom, &opt));
    ASSERT_TRUE(isect_types_valid_outside_typeargs(only_nom, &opt));
    ASSERT_FALSE(isect_types_valid_outside_typeargs(top_bad, &opt));
    ASSERT_EQ(errors_get_count(opt.check.errors), (size_t)0);
  }
  VALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Bad is AliasOf[UseLeft[Holder[Both[C, C]] ref]^]\n" MAIN);
  VALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Bad[T: Any #any] is AliasOf[UseLeft[Holder[T] ref]^]\n"
    "class User\n  fun f(x: Bad[I1 val]) => None\n" MAIN);
  VALID(DEF_DEFS
    "type UseLeft[A: Any #any] is A->I1 val\n"
    "type Ok is Drop[AliasOf[UseLeft[Holder[Both[C, C]] ref]^], I1 val]\n"
    "class User\n  fun f(x: Ok) => None\n" MAIN);
  VALID(DEF_DEFS
    "type Ok is AliasOf[Both[I1 ref, I2 box]^]\n"
    "class User\n"
    "  fun f(x: Ok val) => None\n"
    "  fun g(x: val->Ok) => None\n" MAIN);
  VALID(DEF_DEFS
    "type R[X: Any #any*] is (None | (I1 val & I2 val) |\n"
    "  Array[R[AliasOf[X^]]])\n"
    "class User\n  fun f(x: R[C iso^]) => None\n" MAIN);

  // Default type arguments with viewpoints over alias intersections are not
  // reduced before intersection checking in object literals, lambdas, or
  // expression-position alias references.
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Both[C, C]] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Both[C, C]] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    {(x: WithDef[C ref]) => None}\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type Wrap[A: Any #any] is A\n"
    "type WithDef[A: Any #any, B: Any #any = Wrap[A->Both[C, C]]] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = Holder[A->Both[C, C]]] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Both[C, C], D: Any #any = B]\n"
    "  is D\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Both[C, C]] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    WithDef[C ref].create()\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Holder[A->Both[C, C]]] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = box->Holder[A->Both[C, C]]] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Both[C, C],\n"
    "  D: Any #any = B->I1] is D\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->(Both[C, C] | I1)] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->(Both[C, C], I1)] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->(C & C)] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = box->(A->Both[C, C])] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  INVALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Both[C, C],\n"
    "  D: Any #any = box->Holder[B]] is D\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref]) => None\n"
    "    end\n" MAIN,
    KIND("C ref", "a class"));
  VALID(DEF_DEFS
    "type WithDef[A: Any #any, B: Any #any = A->Both[I1, I2]] is B\n"
    "type WithCon[A: Any #any, B: C ref = A->C] is B\n"
    "class User\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: WithDef[C ref], y: WithCon[C ref]) => None\n"
    "    end\n"
    "    WithCon[C ref].create()\n" MAIN);
  VALID(DEF_DEFS
    "class Foo[A: C iso, B: Any #any = A->C ref, D: Any #any = box->B]\n"
    "  fun get(x: D): D => x\n"
    "class User\n"
    "  fun f(x: Foo[C iso], y: C tag): C tag => x.get(y)\n" MAIN);
  INVALID(DEF_DEFS
    "class Foo[A: C iso, B: Any #any = A->C ref, D: Any #any = box->B]\n"
    "  fun get(x: D): D => x\n"
    "class User\n"
    "  fun f(x: Foo[C iso], y: C tag): C val => x.get(y)\n" MAIN,
    "function body isn't the result type");

#undef DEF_DEFS
}
