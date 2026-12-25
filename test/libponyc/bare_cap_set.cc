#include <gtest/gtest.h>
#include <platform.h>

#include <string.h>

#include <string>

#include "util.h"

// Tests of a constraint that is a capability set without a type, such as
// [A: #send], or that has one as a member of a union or an intersection. Such a
// set only limits the capability of the type argument. There's no upper bound,
// not even Any.

static const char* const decls =
    "class X\n"
    "class \\nosupertype\\ NoSup\n"
    "struct St\n"
    "primitive N\n"
    "trait T\n"
    "interface I\n"
    "  fun foo(): C\n"
    "class C is T\n"
    "  fun foo(): C => this.foo()\n"
    "class Plain[A]\n"
    "class AnyCap[A: #any]\n"
    "class Share[A: #share]\n"
    "class Send[A: #send]\n"
    "interface Iter[A: #any*]\n"
    "  fun ref next(): A\n";

struct bare_set_program_t
{
  const char* name;
  const char* src;

  // NULL if the program compiles.
  const char* error;
};

static void PrintTo(const bare_set_program_t& program, std::ostream* out)
{
  *out << program.name;
}

class BareCapSetTest : public PassTest, public testing::WithParamInterface<
  bare_set_program_t>
{};

TEST_P(BareCapSetTest, Program)
{
  std::string src = std::string(decls) + GetParam().src;

  if(GetParam().error == NULL)
  {
    DO(test_compile(src.c_str(), "verify"));
  } else {
    const char* errors[] = {GetParam().error, NULL};
    DO(test_expected_errors(src.c_str(), "verify", errors));
  }
}

static std::string program_name(
  const testing::TestParamInfo<bare_set_program_t>& info)
{
  return info.param.name;
}

INSTANTIATE_TEST_SUITE_P(Rejected, BareCapSetTest, testing::Values(
  bare_set_program_t{"UsedAsAny",
    "primitive P\n"
    "  fun f[A: #share](x: A): Any tag => x\n",
    "function body isn't the result type"},
  bare_set_program_t{"NoSupertypeTypeUsedAsAny",
    "primitive P\n"
    "  fun f[A: (NoSup val & #share)](x: A): Any tag => x\n",
    "function body isn't the result type"},
  bare_set_program_t{"TwoSetsUsedAsAny",
    "primitive P\n"
    "  fun f[A: (#share & #alias)](x: A): Any tag => x\n",
    "function body isn't the result type"},
  bare_set_program_t{"UnionInIntersectionUsedAsAny",
    "primitive P\n"
    "  fun f[A: ((C val | #share) & #alias)](x: A): Any tag => x\n",
    "function body isn't the result type"},
  bare_set_program_t{"NoSupertypeUnionUsedAsAny",
    "primitive P\n"
    "  fun f[A: ((C val | NoSup val) & #share)](x: A): Any tag => x\n",
    "function body isn't the result type"},
  bare_set_program_t{"UnionUsedAsItsClass",
    "primitive P\n"
    "  fun f[A: (C ref | #share)](x: A): C ref => x\n",
    "function body isn't the result type"},
  bare_set_program_t{"OtherTypeParam",
    "primitive P\n"
    "  fun f[A: #share, B: #share](b: B): A => b\n",
    "function body isn't the result type"},
  bare_set_program_t{"MethodCall",
    "primitive P\n"
    "  fun f[A: #send](x: A!) => x.foo()\n",
    "couldn't find 'foo' in '#send'"},
  bare_set_program_t{"EphemeralLocal",
    "primitive P\n"
    "  fun f[A: #any*](x: A!) =>\n"
    "    let y: A = x\n",
    "Invalid type for field of assignment: A #any*"},
  bare_set_program_t{"WiderSetAsTypeArgument",
    "primitive P\n"
    "  fun f[A: #send](x: Share[A]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"NoConstraintAsTypeArgument",
    "primitive P\n"
    "  fun f[A](x: Share[A]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EmptyIntersection",
    "class G[A: (#alias & #send)]\n"
    "primitive P\n"
    "  fun f(x: G[X ref]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralInUnionWithAny",
    "class G[A: (C ref | #any)]\n"
    "primitive P\n"
    "  fun f(x: G[X iso^]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralInIntersectionWithAny",
    "class G[A: (X iso & #any)]\n"
    "primitive P\n"
    "  fun f(x: G[X iso^]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"TupleInWhichOneElementDoesntFit",
    "primitive P\n"
    "  fun f(x: Share[(C val, C ref)]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"UnsendableRead",
    "class Cell[A: #any]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: #any](h: Cell[A] iso): A => (consume h).item\n",
    "function body isn't the result type"},
  bare_set_program_t{"MatchedWithAny",
    "primitive P\n"
    "  fun f[A: #share](x: A): U8 =>\n"
    "    match \\exhaustive\\ x | let y: Any tag => 1 end\n",
    "match marked \\exhaustive\\ is not exhaustive"},
  bare_set_program_t{"EphemeralIntersection",
    "primitive P\n"
    "  fun f(x: Send[(T iso^ & I iso^)]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralIntersectionInTuple",
    "primitive P\n"
    "  fun f(x: Send[((T iso^ & I iso^), N)]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralIntersectionThroughAlias",
    "type Both is (T iso^ & I iso^)\n"
    "primitive P\n"
    "  fun f(x: Send[Both]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralIntersectionForUnion",
    "class G[A: (C ref | #send)]\n"
    "primitive P\n"
    "  fun f(x: G[(T iso^ & I iso^)]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralIntersectionWithAny",
    "class G[A: (I #any & #any)]\n"
    "primitive P\n"
    "  fun f(x: G[(T iso^ & I iso^)]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"ConsumedTypeParam",
    "primitive P\n"
    "  fun f[A: (T iso & #send)](x: Send[A^]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralForStarAndPlainSet",
    "class G[A: (T #any* & #send)]\n"
    "primitive P\n"
    "  fun f(x: G[C iso^]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralView",
    "primitive P\n"
    "  fun f[B: X #read](x: Send[B->X iso^]) => None\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"NarrowerInOverride",
    "trait H\n"
    "  fun f[A: #alias](x: A) => None\n"
    "class K is H\n"
    "  fun f[A: #share](x: A) => None\n",
    "type does not implement its provides list"},
  bare_set_program_t{"StarOverriddenByNoConstraint",
    "trait H\n"
    "  fun f[A: #any*](x: A!) => None\n"
    "class K is H\n"
    "  fun f[A](x: A!) => None\n",
    "type does not implement its provides list"},
  bare_set_program_t{"UnreachableSpecialization",
    "class \\nosupertype\\ NG[B]\n"
    "class K[B, Z: (NG[B] #any* & (X ref | #send))]\n"
    "  fun f(): U8 iftype Z <: NG[B] val => 1\n"
    "  fun f(): U8 iftype Z <: (NG[B] val | NG[B] iso^) => 2\n"
    "  fun f(): U8 => 3\n",
    "specialization is unreachable"},
  bare_set_program_t{"IftypeCondition",
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: #send then None end\n",
    "a capability set without a type isn't supported in an iftype "
    "condition yet"},
  bare_set_program_t{"IftypeConditionInUnion",
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: (C val | #send) then None end\n",
    "a capability set without a type isn't supported in an iftype "
    "condition yet"},
  bare_set_program_t{"IftypeConditionInTuple",
    "primitive P\n"
    "  fun f[A, B](x: A, y: B) =>\n"
    "    iftype (A, B) <: (#send, C val) then None end\n",
    "a capability set without a type isn't supported in an iftype "
    "condition yet"},
  bare_set_program_t{"IftypeConditionInIntersection",
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: (C #any & #send) then None end\n",
    "a capability set without a type isn't supported in an iftype "
    "condition yet"},
  bare_set_program_t{"MethodGuard",
    "class K[A]\n"
    "  fun f() iftype A <: #send => None\n"
    "  fun f() => None\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"AliasBody",
    "type S is #send\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"TypeArgument",
    "primitive P\n"
    "  fun f(x: Share[#share]) => None\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"TypeArgumentInConstraint",
    "primitive P\n"
    "  fun f[A: Share[#share] ref](x: A) => None\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"ParameterType",
    "primitive P\n"
    "  fun f(x: #send) => None\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"ResultType",
    "primitive P\n"
    "  fun f(): #send => None\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"FieldType",
    "class Z\n"
    "  let a: #send\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"DefaultTypeArgument",
    "class Z[A = #send]\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"LambdaTypeParameter",
    "primitive P\n"
    "  fun f(x: {(#send)}) => None\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"LambdaTypeInConstraint",
    "primitive P\n"
    "  fun f[A: {(#send)} val](x: A) => None\n",
    "a capability set can only appear in a type constraint"},
  bare_set_program_t{"ViewpointRight",
    "class Z[A: box->#send]\n",
    "arrow types can't be used as type constraints"},
  bare_set_program_t{"ViewpointLeft",
    "class Z[A: #send->X]\n",
    "arrow types can't be used as type constraints"},
  bare_set_program_t{"Tuple",
    "class Z[A: (#send, #any)]\n",
    "tuple types can't be used as type constraints"},
  bare_set_program_t{"CompilersName",
    "primitive P\n"
    "  fun f(x: _CapabilitySet) => None\n",
    "can't find definition of '_CapabilitySet'"},
  bare_set_program_t{"SingleCapability",
    "class Z[A: val]\n",
    "a type cannot be only a capability"}),
  program_name);

INSTANTIATE_TEST_SUITE_P(Accepted, BareCapSetTest, testing::Values(
  bare_set_program_t{"NoSupertypeType",
    "primitive P\n"
    "  fun f(x: Share[NoSup val]) => None\n",
    NULL},
  bare_set_program_t{"NoSupertypeTypeInTuple",
    "primitive P\n"
    "  fun f(x: Share[(NoSup val, C val)]) => None\n",
    NULL},
  bare_set_program_t{"StructInTuple",
    "primitive P\n"
    "  fun f(x: Share[(St val, C val)]) => None\n",
    NULL},
  bare_set_program_t{"NoConstraint",
    "primitive P\n"
    "  fun f[A](x: AnyCap[A]) => None\n",
    NULL},
  bare_set_program_t{"SameSet",
    "primitive P\n"
    "  fun f[A: #share](x: Share[A]) => None\n",
    NULL},
  bare_set_program_t{"NarrowerSet",
    "primitive P\n"
    "  fun f[A: #share](x: Send[A]) => None\n",
    NULL},
  bare_set_program_t{"Aliased",
    "primitive P\n"
    "  fun f[A: #any*](x: AnyCap[A!]) => None\n",
    NULL},
  bare_set_program_t{"ForwardedUnion",
    "class G[A: (C ref | #share)]\n"
    "primitive P\n"
    "  fun f[A: (C ref | #share)](x: G[A]) => None\n",
    NULL},
  bare_set_program_t{"ForwardedIntersection",
    "class G[A: (T #any & #share)]\n"
    "primitive P\n"
    "  fun f[A: (T #any & #share)](x: G[A]) => None\n",
    NULL},
  bare_set_program_t{"LowerBoundOfIntersection",
    "primitive P\n"
    "  fun f[A: (N & #share)](): A => N\n",
    NULL},
  bare_set_program_t{"NarrowedUnion",
    "primitive P\n"
    "  fun f[A: (C ref | #share)](x: A) =>\n"
    "    iftype A <: Any ref then let c: C ref = x end\n",
    NULL},
  bare_set_program_t{"NarrowedToClass",
    "primitive P\n"
    "  fun f[A: #share](x: A): (C val | None) =>\n"
    "    iftype A <: C val then x end\n",
    NULL},
  bare_set_program_t{"NarrowedToTypeWithSet",
    "primitive P\n"
    "  fun f[A: #any](x: A) =>\n"
    "    iftype A <: Any #share then let y: (A, A) = (x, x) end\n",
    NULL},
  bare_set_program_t{"SendableRead",
    "class Cell[A: (C ref | #share)]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: (C ref | #share)](h: Cell[A] iso): A => (consume h).item\n",
    NULL},
  bare_set_program_t{"Provided",
    "class Gen[B] is Iter[B]\n"
    "  fun ref next(): B => next()\n",
    NULL},
  bare_set_program_t{"ProvidedView",
    "class View[A, B: AnyCap[A] #read] is Iter[B->A]\n"
    "  fun ref next(): B->A => next()\n",
    NULL},
  bare_set_program_t{"ProvidedViewInTuple",
    "class View[A, B: AnyCap[A] #read] is Iter[(C val, B->A)]\n"
    "  fun ref next(): (C val, B->A) => next()\n",
    NULL},
  bare_set_program_t{"ProvidedUnion",
    "class Gen[A] is Iter[(A | None)]\n"
    "  fun ref next(): (A | None) => None\n",
    NULL},
  bare_set_program_t{"WiderInOverride",
    "trait H\n"
    "  fun f[A: #share](x: A) => None\n"
    "class K is H\n"
    "  fun f[A: #alias](x: A) => None\n",
    NULL},
  bare_set_program_t{"AnyOverridesSet",
    "trait H\n"
    "  fun f[A: #share](x: A) => None\n"
    "class K is H\n"
    "  fun f[A: #any](x: A) => None\n",
    NULL},
  bare_set_program_t{"NoConstraintOverridesSet",
    "trait H\n"
    "  fun f[A: #share](x: A) => None\n"
    "class K is H\n"
    "  fun f[A](x: A) => None\n",
    NULL},
  bare_set_program_t{"AnyInParentheses",
    "class G[A: (#any)]\n"
    "primitive P\n"
    "  fun f(x: G[X iso^]) => None\n",
    NULL},
  bare_set_program_t{"AnyOverridesNoConstraint",
    "trait H\n"
    "  fun f[A](x: A) => None\n"
    "class K is H\n"
    "  fun f[A: #any](x: A) => None\n",
    NULL},
  bare_set_program_t{"NoConstraintOverridesAny",
    "trait H\n"
    "  fun f[A: #any](x: A) => None\n"
    "class K is H\n"
    "  fun f[A](x: A) => None\n",
    NULL},
  bare_set_program_t{"AnyAcceptsWhatNoConstraintAccepts",
    "primitive P\n"
    "  fun f(x: AnyCap[X iso^], y: Plain[X iso^]) => None\n",
    NULL},
  bare_set_program_t{"AnyMatchedWithNone",
    "primitive P\n"
    "  fun f[A: #any](x: (A | None)): Bool =>\n"
    "    match x | None => true else false end\n",
    NULL},
  bare_set_program_t{"ViewOfTypeParam",
    "primitive P\n"
    "  fun f[A, B: X #read](x: AnyCap[B->A]) => None\n",
    NULL},
  bare_set_program_t{"MatchedWithNoSupertypeTypeArgument",
    "interface Gives[A]\n"
    "  fun g(): A\n"
    "class val K is Gives[NoSup val]\n"
    "  fun g(): NoSup val => g()\n"
    "primitive P\n"
    "  fun f[A: #share](x: (Gives[A] val | None)): Bool =>\n"
    "    match x | let y: K => true else false end\n",
    NULL},
  bare_set_program_t{"SpecializedTypeWithNoSupertypeBound",
    "class K[A: #share]\n"
    "  fun f(): Bool iftype A <: C val => true\n"
    "  fun f(): Bool => false\n"
    "primitive P\n"
    "  fun f[B: (NoSup val & #share)](k: K[B]): Bool => k.f()\n",
    NULL},
  bare_set_program_t{"Intersection",
    "primitive P\n"
    "  fun f(x: Send[(T iso & I iso)]) => None\n",
    NULL},
  bare_set_program_t{"EphemeralIntersectionForStar",
    "class G[A: #send*]\n"
    "primitive P\n"
    "  fun f(x: G[(T iso^ & I iso^)]) => None\n",
    NULL},
  bare_set_program_t{"StarAndPlainSetForwarded",
    "class G[A: (T #any* & #send)]\n"
    "primitive P\n"
    "  fun f[A: (T #any* & #send)](x: G[A]) => None\n",
    NULL},
  bare_set_program_t{"StarAndPlainSetLocal",
    "primitive P\n"
    "  fun f[A: (T #any* & #send)](x: A) =>\n"
    "    let y: A = consume x\n",
    NULL},
  bare_set_program_t{"StarNarrowedByPlainSet",
    "primitive P\n"
    "  fun f[A: #any*, B: (A & #share)](x: B): (B, B) => (x, x)\n",
    NULL},
  bare_set_program_t{"InParentheses",
    "class G[A: (#share)]\n"
    "primitive P\n"
    "  fun f(x: G[C val]) => None\n",
    NULL},
  bare_set_program_t{"WithDefault",
    "class G[A: #share = C val]\n"
    "primitive P\n"
    "  fun f(x: G) => None\n",
    NULL},
  bare_set_program_t{"LambdaTypeInConstraintWithSet",
    "primitive P\n"
    "  fun f[A: ({(C val)} #any & #read)](x: A) => x(recover C end)\n",
    NULL},
  bare_set_program_t{"TypeWithTheCompilersName",
    "class _CapabilitySet\n"
    "primitive P\n"
    "  fun f[A: #share](x: A, y: _CapabilitySet): Any tag => y\n",
    NULL}),
  program_name);

class BareCapSetNoteTest : public PassTest
{};

// The error says why a type parameter with a set isn't an Any.
TEST_F(BareCapSetNoteTest, UsedAsAny)
{
  std::string src = std::string(decls) +
    "primitive P\n"
    "  fun f[A: #share](x: A): Any tag => x\n";
  DO(test_expected_error_with_frame(src.c_str(), "verify",
    "function body isn't the result type",
    "#share is not a subtype of Any tag: a capability set doesn't limit the "
    "type"));
}

// A set that a condition narrows to one capability still reads as a type.
TEST_F(BareCapSetNoteTest, NarrowedToOneCapability)
{
  std::string src = std::string(decls) +
    "primitive P\n"
    "  fun f[A: #share](x: A): C val =>\n"
    "    iftype A <: Any val then x else C end\n";
  DO(test_expected_error_with_frame(src.c_str(), "verify",
    "function body isn't the result type",
    "no element of (any val & Any val) is a subtype of C val"));
}

// An iftype condition can't have a set without a type yet, and the error says
// what to write.
TEST_F(BareCapSetNoteTest, IftypeCondition)
{
  std::string src = std::string(decls) +
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: #send* then None end\n";
  DO(test_expected_error_with_frame(src.c_str(), "verify",
    "a capability set without a type isn't supported in an iftype condition "
    "yet",
    "write a type before it, such as Any #send*"));
}

struct set_members_t
{
  const char* name;
  const char* set;

  // The capabilities in the set, each with a space after it.
  const char* members;
};

static void PrintTo(const set_members_t& set, std::ostream* out)
{
  *out << set.set;
}

class BareCapSetMembersTest : public PassTest,
  public testing::WithParamInterface<set_members_t>
{};

// Each capability is in the constraint exactly when it's in the set, for a set
// alone, in an intersection and in a union.
TEST_P(BareCapSetMembersTest, TypeArguments)
{
  // An iso! can do what a tag can, and a trn! what a box can.
  struct
  {
    const char* cap;
    const char* counts_as;
  } const caps[] = {
    {"iso^", "iso^"}, {"iso", "iso"}, {"iso!", "tag"},
    {"trn^", "trn^"}, {"trn", "trn"}, {"trn!", "box"},
    {"ref", "ref"}, {"val", "val"}, {"box", "box"}, {"tag", "tag"}
  };

  struct
  {
    const char* before;
    const char* after;
  } const forms[] = {{"", ""}, {"(X #any* & ", ")"}, {"(N | ", ")"}};

  std::string set = GetParam().set;
  std::string members = std::string(" ") + GetParam().members;

  for(const auto& form : forms)
  {
    std::string constraint = form.before + set + form.after;

    for(const auto& cap : caps)
    {
      SCOPED_TRACE("X " + std::string(cap.cap) + " for " + constraint);
      std::string src = std::string(decls) + "class G[A: " + constraint +
        "]\nprimitive P\n  fun f(x: G[X " + cap.cap + "]) => None\n";
      bool in_set =
        members.find(std::string(" ") + cap.counts_as + " ") !=
        std::string::npos;

      // [A: #any] is [A], which accepts an iso^ or a trn^
      // (ponylang/ponyc#1931).
      if((constraint == "#any") && (cap.cap[strlen(cap.cap) - 1] == '^'))
        in_set = true;

      TearDown();
      SetUp();

      if(in_set)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errors[] = {"type argument is outside its constraint",
          NULL};
        DO(test_expected_errors(src.c_str(), "expr", errors));
      }
    }
  }
}

INSTANTIATE_TEST_SUITE_P(Sets, BareCapSetMembersTest, testing::Values(
  set_members_t{"Read", "#read", "ref val box "},
  set_members_t{"Send", "#send", "iso val tag "},
  set_members_t{"SendStar", "#send*", "iso^ iso val tag "},
  set_members_t{"Share", "#share", "val tag "},
  set_members_t{"Alias", "#alias", "ref val box tag "},
  set_members_t{"Any", "#any", "iso trn ref val box tag "},
  set_members_t{"AnyStar", "#any*", "iso^ iso trn^ trn ref val box tag "}),
  [](const testing::TestParamInfo<set_members_t>& info)
  {
    return std::string(info.param.name);
  });
