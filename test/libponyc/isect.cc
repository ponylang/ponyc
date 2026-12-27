#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"


// Every member of an intersection type must be a trait or an interface, and
// all members must have the same capability and ephemerality.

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

#define KIND(type, kind) \
  type " is " kind ", so it can't be a member of an intersection type: only " \
  "traits and interfaces can"

#define CAPS(first, second) \
  first " and " second " can't be members of the same intersection type: " \
  "every member must have the same capability and ephemerality"

class IsectTest : public PassTest
{};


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
  INVALID(TYPE("(T1 ref & T2 val)"), CAPS("T1 ref", "T2 val"));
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
  INVALID(TYPE("(T1 tag & Any val)"), CAPS("T1 tag", "Any val"));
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
  INVALID(IN_CLASS("  fun f(x: (T1 ref & T2 box)) => None\n"),
    CAPS("T1 ref", "T2 box"));
  INVALID(IN_CLASS("  fun f(x: (T1 val & T2 val & T3 box)) => None\n"),
    CAPS("T1 val", "T3 box"));
}


// `^` on a ref, val, box or tag gives the same type.
TEST_F(IsectTest, DifferentEphemerality)
{
  // iso! is a tag.
  VALID(IN_CLASS("  fun f(x: (T1 iso! & T2 tag)) => None\n"));
  INVALID(IN_CLASS("  fun f(x: (T1 iso! & T2 iso)) => None\n"),
    CAPS("T1 iso!", "T2 iso"));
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
    CAPS("T1 ref", "T2 val"));
  INVALID(IN_CLASS(
    "  fun g[T: Any #alias]() => None\n"
    "  fun f() => g[(T1 ref & T2 val)]()\n"),
    CAPS("T1 ref", "T2 val"));
  INVALID(DEFS "class X[T: Any #any = (T1 ref & T2 val)]\n" MAIN,
    CAPS("T1 ref", "T2 val"));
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
  INVALID(IN_CLASS("  fun f(x: {((T1 ref & T2 box))} val) => None\n"),
    CAPS("T1 ref", "T2 box"));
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
    CAPS("T1 ref", "T2 val"));
}


TEST_F(IsectTest, AliasInsideAnAlias)
{
  const char* bodies[] = {"P", "G[P]", "(P | None)", "(P, U8)", NULL};

  for(const char** body = bodies; *body != NULL; body++)
  {
    std::string src = DEFS "type P is (T1 ref & T2 val)\ntype Q is ";
    src += *body;
    src += "\nclass X\n  fun f(x: Q) => None\n" MAIN;
    INVALID(src.c_str(), CAPS("T1 ref", "T2 val"));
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
    KIND("C val", "a class"));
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
    "  fun f(x: P) => None\n" MAIN, "verify", CAPS("T1 ref", "T2 val"),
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
  VALID(IN_CLASS("  fun f[T: (Any val & T1 box)](x: T) => None\n"));
  VALID(IN_CLASS(
    "  fun f[T: Any val](x: T) =>\n"
    "    iftype T <: (Any val & T1 box) then None end\n"));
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
    "type W is ((C val & T1 val), (Any val & T1 box))\n"
    "type Pair[A, B] is (A, B)\n"
    "class X[A: Any val, B: Any val]\n";

  for(const char* right : {"W", "Pair[(C val & T1 val), (Any val & T1 box)]"})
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
    CAPS("T1 ref", "T2 val"));
}


TEST_F(IsectTest, TypeArgumentInAConstraint)
{
  VALID(DEFS "type P[T: (C val & T1 val)] is T\n" MAIN);
  INVALID(DEFS "type P[T: G[(T1 ref & T2 val)] ref] is T\n" MAIN,
    CAPS("T1 ref", "T2 val"));
  INVALID(DEFS "trait TG[A: Any #any]\nclass X is TG[(T1 ref & T2 val)]\n" MAIN,
    CAPS("T1 ref", "T2 val"));
  INVALID(DEFS
    "class X[T: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: G[(T1 ref & T2 val)] ref => 1\n" MAIN,
    CAPS("T1 ref", "T2 val"));
  INVALID(DEFS "class X[T: G[(T1 ref & T2 val)] ref]\n" MAIN,
    CAPS("T1 ref", "T2 val"));
  INVALID(IN_CLASS(
    "  fun f[T: Any ref](x: T) =>\n"
    "    iftype T <: G[(T1 ref & T2 val)] then None end\n"),
    CAPS("T1 ref", "T2 val"));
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

  // The condition says nothing about the value.
  VALID(IN_CLASS(
    "  fun f[A, B, T: Any val](x: T): T ? =>\n"
    "    let r = iftype T <: (A & B) then x else error end\n"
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
    const char* errs[] = {"couldn't find 'l' in 'Any'",
      "couldn't find 'r' in 'Any'", NULL};
    DO(test_expected_errors(two_unions(12, swap).c_str(), "expr", errs));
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
        INVALID(full.c_str(), "couldn't find 'l' in 'Any'");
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
// the number of members with each type parameter or two.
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
  DO(test_compile(src.c_str(), "expr"));
}


TEST_F(IsectTest, IftypeExitLimit)
{
  // 128 combinations, and then 136.
  VALID(class_unions(16, 8).c_str());
  INVALID(class_unions(17, 8).c_str(), "couldn't find 'a' in 'Any'");

  // An `&` that doesn't multiply the members of a union has no limit.
  VALID(class_unions(140, 0).c_str());
}


// Each union doubles the members. The type that leaves the branch is a wider
// one, not one with 2^10 members.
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
  DO(test_compile(src.c_str(), "expr"));
}


// ponylang/ponyc#7994: a chain on a receiver with a unique member and a val
// member stored a ref and still gave a val.
TEST_F(IsectTest, UniqueAndSharedMembers)
{
  INVALID(IN_CLASS("  fun f(x: (T1 iso & T2 val)) => None\n"),
    CAPS("T1 iso", "T2 val"));
  INVALID(IN_CLASS("  fun f(x: (T1 trn & T2 val)) => None\n"),
    CAPS("T1 trn", "T2 val"));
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
