#include <gtest/gtest.h>
#include <platform.h>

#include <string.h>

#include <sstream>
#include <string>

#include "util.h"

// Tests of a capability set without a type, such as the #send in [A: #send],
// `iftype A <: #send`, or a method specialization guard. It can be a
// constraint, the right side of an iftype condition or guard, or a member of a
// union or an intersection in one of these. In a condition or guard, it can be
// an element of a tuple too. A set only limits the capability of the type
// argument. There's no upper bound, not even Any.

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
    "  fun ref next(): A\n"
    "interface val Producer[A: #any*]\n"
    "  fun apply(): A\n"
    "primitive ShareName[A: #share]\n"
    "primitive SendName[A: #send]\n"
    "primitive SendStarName[A: #send*]\n";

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
  bare_set_program_t{"ConditionUsedAsAny",
    "primitive P\n"
    "  fun f[A](x: A): (Any tag | None) => iftype A <: #share then x end\n",
    "function body isn't the result type"},
  bare_set_program_t{"ConditionInUnionUsedAsItsClass",
    "primitive P\n"
    "  fun f[A](x: A): (C tag | None) =>\n"
    "    iftype A <: (C val | #share) then x end\n",
    "function body isn't the result type"},
  bare_set_program_t{"ConditionWithAWiderSet",
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: #send then Share[A] end\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"ConditionOnTheOtherElement",
    "primitive P\n"
    "  fun f[A, B](x: A, y: B) =>\n"
    "    iftype (A, B) <: (#share, #send) then Share[B] end\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralSetKeepsTheIso",
    "primitive P\n"
    "  fun f[A: #any*]() => iftype A <: #send^ then ShareName[A] end\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralSetIsntThePlainSet",
    "primitive P\n"
    "  fun f[A: #any*]() => iftype A <: #send^ then SendName[A] end\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"EphemeralSetInIntersectionKeepsTheIso",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: (T #any* & #send^) then SendName[A] end\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"UnionWithAnEphemeralSetForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: (#send^ | #share) then SendName[A] end\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"UnionWithAnIsoForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #any*](): (T tag | None) =>\n"
    "    iftype A <: (T #send* | #share) then SendName[A] end\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"NarrowedLocalIsntAnAny",
    "primitive P\n"
    "  fun f[A](x: A): (Any tag | None) =>\n"
    "    let r = iftype A <: #share then x end\n"
    "    r\n",
    "function body isn't the result type"},
  bare_set_program_t{"ConditionInElseifWithAWiderSet",
    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: C val then None\n"
    "    elseif A <: #read then ShareName[A]\n"
    "    end\n",
    "type argument is outside its constraint"},
  bare_set_program_t{"AliasedSet",
    "primitive P\n"
    "  fun f[A]() => iftype A <: #send! then None end\n",
    "syntax error: expected then after type"},
  bare_set_program_t{"EphemeralSetLocal",
    "primitive P\n"
    "  fun f[A: #any*](p: Producer[A]) =>\n"
    "    iftype A <: #send^ then let x: A = p() end\n",
    "Invalid type for field of assignment: A #send*"},
  bare_set_program_t{"ReadEphemeralInConstraint",
    "class Z[A: #read^]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"SendEphemeralInConstraint",
    "class Z[A: #send^]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"SendStarEphemeralInConstraint",
    "class Z[A: #send*^]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"ShareEphemeralInConstraint",
    "class Z[A: #share^]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"AliasEphemeralInConstraint",
    "class Z[A: #alias^]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"AnyEphemeralInConstraint",
    "class Z[A: #any^]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"AnyStarEphemeralInConstraint",
    "class Z[A: #any*^]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"EphemeralSetInConstraintUnion",
    "class Z[A: (C ref | #send^)]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"EphemeralSetInConstraintIntersection",
    "class Z[A: (C #any & #send^)]\n",
    "can't specify ephemeral (^) in a type parameter constraint"},
  bare_set_program_t{"EphemeralSetAsParameterType",
    "primitive P\n"
    "  fun f(x: #send^) => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"ConditionSubject",
    "primitive P\n"
    "  fun f[A](x: A) => iftype #send <: C val then None end\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"ConditionTypeArgument",
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: Share[#share] then None end\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"ConditionViewpoint",
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: (box->#send) then None end\n",
    "arrow types can't be used as type constraints"},
  bare_set_program_t{"GuardSubject",
    "class K[A]\n"
    "  fun f() iftype #send <: C val => None\n"
    "  fun f() => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"GuardTypeArgument",
    "class K[A]\n"
    "  fun f() iftype A <: Share[#share] => None\n"
    "  fun f() => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"GuardLambdaParameter",
    "class K[A]\n"
    "  fun f() iftype A <: {(#send)} val => None\n"
    "  fun f() => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"GuardLambdaDefaultTypeArg",
    "class K[A]\n"
    "  fun f() iftype A <: {[B = #send]()} val => None\n"
    "  fun f() => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"GuardViewpoint",
    "class K[A]\n"
    "  fun f() iftype A <: (box->#send) => None\n"
    "  fun f() => None\n",
    "arrow types can't be used as type constraints"},
  bare_set_program_t{"AliasBody",
    "type S is #send\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"TypeArgument",
    "primitive P\n"
    "  fun f(x: Share[#share]) => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"TypeArgumentInConstraint",
    "primitive P\n"
    "  fun f[A: Share[#share] ref](x: A) => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"ParameterType",
    "primitive P\n"
    "  fun f(x: #send) => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"ResultType",
    "primitive P\n"
    "  fun f(): #send => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"FieldType",
    "class Z\n"
    "  let a: #send\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"DefaultTypeArgument",
    "class Z[A = #send]\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"LambdaTypeParameter",
    "primitive P\n"
    "  fun f(x: {(#send)}) => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  bare_set_program_t{"LambdaTypeInConstraint",
    "primitive P\n"
    "  fun f[A: {(#send)} val](x: A) => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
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
    "a type cannot be only a capability"},
  // A can be `None tag`.
  bare_set_program_t{"AnyMatchedWithNoneVal",
    "primitive P\n"
    "  fun f[A: #any](x: (A | None)): Bool =>\n"
    "    match x | None => true else false end\n",
    "this capture violates capabilities"}),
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
    "  fun f(x: G[X iso]) => None\n",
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
    "  fun f(x: AnyCap[X iso], y: Plain[X iso]) => None\n",
    NULL},
  bare_set_program_t{"AnyMatchedWithNone",
    "primitive P\n"
    "  fun f[A: #any](x: (A | None)): Bool =>\n"
    "    match x | let _: None tag => true else false end\n",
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
  bare_set_program_t{"Condition",
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: #share then ShareName[A] end\n",
    NULL},
  bare_set_program_t{"MethodGuard",
    "class K[A]\n"
    "  fun f() iftype A <: #send => SendName[A]\n"
    "  fun f() => None\n",
    NULL},
  bare_set_program_t{"MethodGuardInUnion",
    "primitive P\n"
    "  fun f[A](x: A) iftype A <: (C val | #share) => ShareName[A]\n"
    "  fun f[A](x: A) => None\n",
    NULL},
  bare_set_program_t{"MethodGuardInIntersection",
    "primitive P\n"
    "  fun f[A](x: A): (C ref | None)\n"
    "    iftype A <: (C #read & #share) => x.foo()\n"
    "  fun f[A](x: A): (C ref | None) => None\n",
    NULL},
  bare_set_program_t{"MethodGuardInTuple",
    "primitive P\n"
    "  fun f[A, B](x: A, y: B) iftype (A, B) <: (#share, #send) =>\n"
    "    ShareName[A]; SendName[B]\n"
    "  fun f[A, B](x: A, y: B) => None\n",
    NULL},
  bare_set_program_t{"ConditionInUnion",
    "primitive P\n"
    "  fun f[A](x: A) => iftype A <: (C val | #share) then ShareName[A] end\n",
    NULL},
  bare_set_program_t{"ConditionInIntersection",
    "primitive P\n"
    "  fun f[A](x: A): (C ref | None) =>\n"
    "    iftype A <: (C #read & #share) then x.foo() end\n",
    NULL},
  bare_set_program_t{"ConditionInTuple",
    "primitive P\n"
    "  fun f[A, B](x: A, y: B) =>\n"
    "    iftype (A, B) <: (#share, #send) then ShareName[A]; SendName[B] end\n",
    NULL},
  bare_set_program_t{"ConditionInNestedIftype",
    "primitive P\n"
    "  fun f[A](x: A): (A | None) =>\n"
    "    iftype A <: #send then\n"
    "      iftype A <: #alias then ShareName[A]; x end\n"
    "    end\n",
    NULL},
  bare_set_program_t{"ConditionInLiteral",
    "primitive P\n"
    "  fun f[A](x: A) =>\n"
    "    object\n"
    "      fun g[B](y: B) =>\n"
    "        iftype (A, B) <: (#share, #send) then\n"
    "          ShareName[A]\n"
    "          SendName[B]\n"
    "        end\n"
    "    end\n"
    "    None\n",
    NULL},
  bare_set_program_t{"PlainSetForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #any*]() => iftype A <: #send then SendName[A] end\n",
    NULL},
  bare_set_program_t{"PlainSetInIntersectionForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: (T #any & #send) then SendName[A] end\n",
    NULL},
  bare_set_program_t{"PlainSetInUnionForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: (C val | #send) then SendName[A] end\n",
    NULL},
  bare_set_program_t{"UnionOfPlainSetsForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #send*]() =>\n"
    "    iftype A <: (#send | #share) then SendName[A] end\n",
    NULL},
  bare_set_program_t{"PlainSetInUnionInIntersectionForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: (T #any & (C tag | #send)) then SendName[A] end\n",
    NULL},
  bare_set_program_t{"PlainAndEphemeralSetsForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: (#any & #send^) then ShareName[A] end\n",
    NULL},
  bare_set_program_t{"EphemeralAndPlainSetsForAStarTypeParam",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: (#send^ & #any) then ShareName[A] end\n",
    NULL},
  bare_set_program_t{"UnionOfPlainSetsInConstraint",
    "primitive P\n"
    "  fun f[A: (#any* & (#send | #share))]() => SendName[A]\n",
    NULL},
  bare_set_program_t{"ConditionInElseif",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: #share then ShareName[A]\n"
    "    elseif A <: #send^ then SendStarName[A]\n"
    "    elseif A <: #send then SendName[A]\n"
    "    end\n",
    NULL},
  bare_set_program_t{"EphemeralSet",
    "primitive P\n"
    "  fun f[A: #any*](p: Producer[A]): (A | None) =>\n"
    "    iftype A <: #send^ then SendStarName[A]; p() end\n",
    NULL},
  bare_set_program_t{"PlainSetNarrowedByEphemeralSet",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: #send then\n"
    "      iftype A <: #send^ then ShareName[A] end\n"
    "    end\n",
    NULL},
  bare_set_program_t{"PlainSetNarrowedByStarSet",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: #any then\n"
    "      iftype A <: #send* then SendName[A] end\n"
    "    end\n",
    NULL},
  bare_set_program_t{"EphemeralSetNarrowedByPlainSet",
    "primitive P\n"
    "  fun f[A: #any*]() =>\n"
    "    iftype A <: #send^ then\n"
    "      iftype A <: #send then ShareName[A] end\n"
    "    end\n",
    NULL},
  bare_set_program_t{"EphemeralSetInIntersection",
    "primitive P\n"
    "  fun f[A: #any*](p: Producer[A]): (T tag | None) =>\n"
    "    iftype A <: (T #any* & #send^) then SendStarName[A]; p() end\n",
    NULL},
  bare_set_program_t{"EphemeralSetInUnion",
    "primitive P\n"
    "  fun f[A: #any*](p: Producer[A]): (A | None) =>\n"
    "    iftype A <: (C val | #send^) then SendStarName[A]; p() end\n",
    NULL},
  bare_set_program_t{"EphemeralSetInTuple",
    "primitive P\n"
    "  fun f[A: #any*, B](p: Producer[A]): (A | None) =>\n"
    "    iftype (A, B) <: (#any^, #share) then ShareName[B]; p() end\n",
    NULL},
  bare_set_program_t{"ConditionValueAfterIftype",
    "primitive P\n"
    "  fun f[A](x: A): (A | None) =>\n"
    "    let r = iftype A <: #share then consume x end\n"
    "    consume r\n",
    NULL},
  bare_set_program_t{"ConditionValueAfterIftypeInUnion",
    "primitive P\n"
    "  fun f[A](x: A): (A | None) =>\n"
    "    let r = iftype A <: (C val | #share) then consume x end\n"
    "    consume r\n",
    NULL},
  bare_set_program_t{"ConditionValueAfterIftypeInIntersection",
    "primitive P\n"
    "  fun f[A](x: A): (T tag | None) =>\n"
    "    let r = iftype A <: (T #any & #share) then x end\n"
    "    r\n",
    NULL},
  bare_set_program_t{"ConditionValueAfterIftypeThroughTypeParam",
    "primitive P\n"
    "  fun f[A, B: #share](x: A): (T val | None) =>\n"
    "    let r = iftype A <: (B & T val) then x end\n"
    "    r\n",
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

TEST_F(BareCapSetNoteTest, GuardUsedAsAny)
{
  std::string src = std::string(decls) +
    "primitive P\n"
    "  fun f[A: #any](x: A): Any tag iftype A <: #share => x\n"
    "  fun f[A: #any](x: A): Any tag => None\n";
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

// When the condition is only a set, a value has the type A outside the then
// branch. The error must not show the type that the compiler uses for the set,
// because a program can't name it.
TEST_F(BareCapSetNoteTest, ConditionValueAfterIftype)
{
  std::string src = std::string(decls) +
    "primitive P\n"
    "  fun f[A](x: A): U8 => iftype A <: #share then x else 0 end\n";
  DO(test_expected_error_with_frame(src.c_str(), "verify",
    "function body isn't the result type",
    "function body type: (A #any ^ | U8 val)"));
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

struct set_condition_t
{
  const char* name;
  const char* set;

  // The capabilities that A can have in the branch, each with a space after it.
  const char* narrowed;
};

static void PrintTo(const set_condition_t& set, std::ostream* out)
{
  *out << set.set;
}

class BareCapSetConditionTest : public PassTest,
  public testing::WithParamInterface<set_condition_t>
{
protected:
  void check_narrows(bool in_guard)
  {
    struct
    {
      const char* set;
      const char* members;
    } const params[] = {
      {"#read", " ref val box "},
      {"#send", " iso val tag "},
      {"#send*", " iso^ iso val tag "},
      {"#share", " val tag "},
      {"#alias", " ref val box tag "},
      {"#any", " iso trn ref val box tag "},
      {"#any*", " iso^ iso trn^ trn ref val box tag "}
    };

    for(const auto& param : params)
    {
      SCOPED_TRACE(std::string(in_guard ? "a guard type argument for " :
        "a type argument for ") + param.set);
      std::string src = std::string("primitive Takes[A: ") + param.set + "]\n"
        "primitive P\n";

      if(in_guard)
      {
        src += "  fun f[A: #any*]() iftype A <: " +
          std::string(GetParam().set) + " => Takes[A]\n"
          "  fun f[A: #any*]() => None\n";
      } else {
        src += "  fun f[A: #any*]() =>\n"
          "    iftype A <: " + std::string(GetParam().set) +
          " then Takes[A] end\n";
      }

      bool has_all = true;
      std::istringstream narrowed(GetParam().narrowed);
      std::string cap;

      while(narrowed >> cap)
      {
        if(strstr(param.members, (" " + cap + " ").c_str()) == NULL)
          has_all = false;
      }

      TearDown();
      SetUp();

      if(has_all)
      {
        DO(test_compile(src.c_str(), "verify"));
      } else {
        const char* errors[] = {
          "type argument is outside its constraint", NULL
        };
        DO(test_expected_errors(src.c_str(), "verify", errors));
      }
    }
  }
};

// In the branch or guard, A can be the type argument for a set when the set has
// each capability that A can have.
TEST_P(BareCapSetConditionTest, Narrows)
{
  check_narrows(false);
}

TEST_P(BareCapSetConditionTest, NarrowsInGuard)
{
  check_narrows(true);
}

INSTANTIATE_TEST_SUITE_P(Sets, BareCapSetConditionTest, testing::Values(
  set_condition_t{"Read", "#read", "ref val box "},
  set_condition_t{"Send", "#send", "iso val tag "},
  set_condition_t{"SendStar", "#send*", "iso^ iso val tag "},
  set_condition_t{"Share", "#share", "val tag "},
  set_condition_t{"Alias", "#alias", "ref val box tag "},
  set_condition_t{"Any", "#any", "iso trn ref val box tag "},
  set_condition_t{"AnyStar", "#any*", "iso^ iso trn^ trn ref val box tag "},
  set_condition_t{"ReadEphemeral", "#read^", "ref val box "},
  set_condition_t{"SendEphemeral", "#send^", "iso^ val tag "},
  set_condition_t{"SendStarEphemeral", "#send*^", "iso^ val tag "},
  set_condition_t{"ShareEphemeral", "#share^", "val tag "},
  set_condition_t{"AliasEphemeral", "#alias^", "ref val box tag "},
  set_condition_t{"AnyEphemeral", "#any^", "iso^ trn^ ref val box tag "},
  set_condition_t{"AnyStarEphemeral", "#any*^", "iso^ trn^ ref val box tag "}),
  [](const testing::TestParamInfo<set_condition_t>& info)
  {
    return std::string(info.param.name);
  });
