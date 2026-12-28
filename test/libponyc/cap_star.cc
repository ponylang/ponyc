#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include <codegen/genname.h>

#include "util.h"

// Tests of type parameters with #send* or #any* in their constraints. A type
// argument for one can be an iso^, or for #any* a trn^ too. So a local, a
// field, a parameter or a pattern can't have the type `A`. It can have the type
// `A!`, which isn't ephemeral.

static const char* const decls =
    "trait Foo\n"
    "class X is Foo\n"
    "  new iso create() => None\n"
    "class G[A]\n"
    "interface Producer[A: Any #any*]\n"
    "  fun ref next(): A ?\n";

struct star_program_t
{
  const char* name;
  const char* src;

  // NULL if the program compiles.
  const char* error;
};

static void PrintTo(const star_program_t& program, std::ostream* out)
{
  *out << program.name;
}

class CapStarTest : public PassTest, public testing::WithParamInterface<
  star_program_t>
{};

TEST_P(CapStarTest, Program)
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
  const testing::TestParamInfo<star_program_t>& info)
{
  return info.param.name;
}

INSTANTIATE_TEST_SUITE_P(Rejected, CapStarTest, testing::Values(
  star_program_t{"Local",
    "primitive P\n"
    "  fun f[A: Any #any*](iter: Producer[A]) ? =>\n"
    "    let v: A = iter.next()?\n",
    "Invalid type for field of assignment: A #any*"},
  star_program_t{"Parameter",
    "primitive P\n"
    "  fun f[A: Foo #send*](x: A) => None\n",
    "illegal type for parameter"},
  star_program_t{"ConsumedParameter",
    "primitive P\n"
    "  fun f[A: Foo #send*](x: A^) => None\n",
    "illegal type for parameter"},
  star_program_t{"TupleParameter",
    "primitive P\n"
    "  fun f[A: Foo #send*](x: (A, U8)) => None\n",
    "illegal type for parameter"},
  star_program_t{"UnionParameter",
    "primitive P\n"
    "  fun f[A: Foo #send*](x: (A | None)) => None\n",
    "illegal type for parameter"},
  star_program_t{"Field",
    "class K[A: Foo #send*]\n"
    "  var x: A\n"
    "  new create(y: A!) => x = consume y\n",
    "Invalid type for field of assignment: A #send*"},
  star_program_t{"LambdaParameter",
    "primitive P\n"
    "  fun f[A: Foo #send*]() => {(x: A) => None}\n",
    "illegal type for parameter"},
  star_program_t{"LambdaTypeParameter",
    "primitive P\n"
    "  fun f[A: Foo #send*](g: {(A)} box) => None\n",
    "illegal type for parameter"},
  star_program_t{"LambdaCapture",
    "primitive P\n"
    "  fun f[A: Foo #send*](g: Producer[A]) ? =>\n"
    "    {()(x: A = g.next()?) => None}\n",
    "can't consume to this capability"},
  star_program_t{"MatchCapture",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? =>\n"
    "    match p.next()? | let x: A => None end\n",
    "this pattern can never match"},
  star_program_t{"As",
    "primitive P\n"
    "  fun f[A: Foo #send*](y: A!): A ? => (consume y) as A\n",
    "this capture violates capabilities"},
  star_program_t{"LocalOfAConstrainedTypeParam",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: A](p: Producer[B]) ? =>\n"
    "    let x: B = p.next()?\n",
    "Invalid type for field of assignment: B #send*"},
  star_program_t{"AliasOfAnAlias",
    "class In[B]\n"
    "  fun get(): (G[B!] | String) => G[B!]\n"
    "primitive P\n"
    "  fun f[A: Any #any*](): (G[A!] | String) => In[A!].get()\n",
    "function body isn't the result type"},
  star_program_t{"AnyIsNotSendable",
    "actor Q[A: Any #any*]\n"
    "  be take(x: A!) => None\n",
    "this parameter must be sendable (iso, val or tag)"},
  star_program_t{"ArgumentForAPlainSet",
    "primitive P\n"
    "  fun g[B: Foo #send]() => None\n"
    "  fun f[A: Foo #send*]() => g[A]()\n",
    "type argument is outside its constraint"},
  star_program_t{"EphemeralArgumentForAPlainSet",
    "primitive P\n"
    "  fun g[B: Foo #send]() => None\n"
    "  fun f[A: Foo #send*]() => g[A^]()\n",
    "type argument is outside its constraint"},
  star_program_t{"AnyArgumentForSend",
    "primitive P\n"
    "  fun g[B: Foo #send*]() => None\n"
    "  fun f[A: Foo #any*]() => g[A]()\n",
    "type argument is outside its constraint"},
  star_program_t{"ArgumentWithoutAConstraint",
    "primitive P\n"
    "  fun g[B]() => None\n"
    "  fun f[A: Any #send*]() => g[A]()\n",
    "type argument is outside its constraint"},
  star_program_t{"UnionArgument",
    "primitive P\n"
    "  fun g[B]() => None\n"
    "  fun f[A: Any #send*]() => g[(A | None)]()\n",
    "type argument is outside its constraint"},
  star_program_t{"TupleArgument",
    "primitive P\n"
    "  fun g[B]() => None\n"
    "  fun f[A: Any #send*]() => g[(A, U8)]()\n",
    "type argument is outside its constraint"},
  star_program_t{"ArrayArgument",
    "primitive P\n"
    "  fun f[A: Any #send*]() => Array[A]\n",
    "type argument is outside its constraint"},
  star_program_t{"PointerArgument",
    "primitive P\n"
    "  fun f[A: Any #send*](x: Pointer[A]) => None\n",
    "type argument is outside its constraint"},
  star_program_t{"ArgumentOfAGenericCall",
    "primitive P\n"
    "  fun dup[B](x: B) => None\n"
    "  fun f[A: Any #send*](p: Producer[A]) ? => dup[A](p.next()?)\n",
    "type argument is outside its constraint"},
  star_program_t{"ArgumentOfAPartialApplication",
    "primitive P\n"
    "  fun g[B]() => None\n"
    "  fun f[A: Any #send*]() => P~g[A]()\n",
    "type argument is outside its constraint"},
  star_program_t{"ArgumentInPlaceOfADefault",
    "class K[B = X iso]\n"
    "primitive P\n"
    "  fun f[A: Foo #send*]() => K[A]\n",
    "type argument is outside its constraint"},
  star_program_t{"RefArgumentForSend",
    "primitive P\n"
    "  fun f[A: Any #send*]() => None\n"
    "  fun g() => f[X ref]()\n",
    "type argument is outside its constraint"},
  star_program_t{"ArrayLiteralWithAs",
    "primitive P\n"
    "  fun f[A: Any #send*](p: Producer[A]) ? => [as A: p.next()?]\n",
    "invalid specified array element type: A #send*"},
  star_program_t{"ArrayLiteralElement",
    "primitive P\n"
    "  fun f[A: Any #send*](p: Producer[A]) ? =>\n"
    "    let a = [p.next()?]; let x: A! = a(0)?\n",
    "right side must be a subtype of left side"},
  star_program_t{"IsoInAnIftypeBranch",
    "primitive P\n"
    "  fun f[A: Foo #send*](y: A!): X iso =>\n"
    "    iftype A <: X iso then consume y else X end\n",
    "function body isn't the result type"},
  star_program_t{"TrnInAnIftypeBranch",
    "primitive P\n"
    "  fun f[A: Foo #any*](y: A!): X trn =>\n"
    "    iftype A <: X trn then consume y else recover trn X end end\n",
    "function body isn't the result type"},
  star_program_t{"IftypeOnAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? =>\n"
    "    iftype A! <: Foo #send then let x: A = p.next()? end\n",
    "Invalid type for field of assignment: A #send*"},
  // A can be an iso in the branch. The call then gives an iso, and a variable
  // of type A needs an iso^.
  star_program_t{"IftypeOnAnAliasThatAnIsoMeets",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? =>\n"
    "    iftype A! <: Foo #share then let x: A = p.next()? end\n",
    "right side must be a subtype of left side"},
  star_program_t{"IftypeOnAnAliasOfAConstrainedTypeParamThatAnIsoMeets",
    "type Al[Z: Any #any*] is Z\n"
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Al[A]](p: Producer[B]) ? =>\n"
    "    iftype B! <: Foo #share then let x: B = p.next()? end\n",
    "right side must be a subtype of left side"},
  star_program_t{"IftypeOnATupleWithAnAliasThatAnIsoMeets",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Foo #any](p: Producer[A]) ? =>\n"
    "    iftype (A!, B) <: (Foo #share, Foo val) then\n"
    "      let x: A = p.next()?\n"
    "    end\n",
    "right side must be a subtype of left side"},
  star_program_t{"IftypeOnAnEphemeral",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? =>\n"
    "    iftype A^ <: Foo #send^ then let x: A = p.next()? end\n",
    "Invalid type for field of assignment: A #send*"},
  star_program_t{"IftypeOnAnAliasOfAConstrainedTypeParam",
    "type Al[Z: Any #any*] is Z\n"
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Al[A]](p: Producer[B]) ? =>\n"
    "    iftype B! <: Foo #send then let x: B = p.next()? end\n",
    "Invalid type for field of assignment: B #send*"},
  star_program_t{"IftypeOnATupleWithAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Foo #any](p: Producer[A]) ? =>\n"
    "    iftype (A!, B) <: (Foo #send, Foo val) then\n"
    "      let x: A = p.next()?\n"
    "    end\n",
    "Invalid type for field of assignment: A #send*"},
  star_program_t{"MatchOnAnAliasedOperand",
    "primitive P\n"
    "  fun f[A: Foo #any*](y: (A! | None)) =>\n"
    "    match y | let x: A! => None end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"MatchOnAnotherTypeParam",
    "interface Maybe[A: Foo #any*]\n"
    "  fun ref next(): (A | None)\n"
    "primitive P\n"
    "  fun f[A: Foo #any*, B: Foo #any*](p: Maybe[A]) =>\n"
    "    match p.next() | let x: B! => None end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"OutsideAConstraint",
    "primitive P\n"
    "  fun f(x: Foo #send*) => None\n",
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard"},
  star_program_t{"ReadStar",
    "primitive P\n"
    "  fun f[A: Foo #read*]() => None\n",
    "only #send* and #any* have a *"},
  star_program_t{"SpaceBeforeTheStar",
    "primitive P\n"
    "  fun f[A: Foo #send *]() => None\n",
    "syntax error: unterminated type parameters"},
  star_program_t{"GuardOnAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #send*](p: Producer[A]) iftype A! <: Foo iso ? =>\n"
    "    let x: A = p.next()?\n",
    "Invalid type for field of assignment: A #send*"},
  star_program_t{"GuardOnATupleWithAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Foo #any](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #send*, B: Foo #any](p: Producer[A])\n"
    "    iftype (A!, B) <: (Foo iso, Foo val) ? =>\n"
    "    let x: A = p.next()?\n",
    "Invalid type for field of assignment: A #send*"},
  star_program_t{"OrGuardWithAnAliasLast",
    "primitive P\n"
    "  fun f[A: Foo #any*](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #any*](p: Producer[A])\n"
    "    iftype A <: Foo val or A! <: Foo iso ? =>\n"
    "    let x: A = p.next()?\n",
    "Invalid type for field of assignment: A #send*"},
  star_program_t{"OrGuardWithAnAliasFirst",
    "primitive P\n"
    "  fun f[A: Foo #any*](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #any*](p: Producer[A])\n"
    "    iftype A! <: Foo iso or A <: Foo ref ? =>\n"
    "    let x: A = p.next()?\n",
    "Invalid type for field of assignment: A #any*"},
  star_program_t{"AliasOfAConstrainedAlias",
    "primitive P\n"
    "  fun f[A: X #send*, B: A!](y: B!): A! => consume y\n",
    "function body isn't the result type"},
  star_program_t{"FieldReadThroughBox",
    "class K[A: X #send*]\n"
    "  var x: A!\n"
    "  new create(y: A!) => x = consume y\n"
    "  fun box get(): A! => x\n",
    "function body isn't the result type"},
  star_program_t{"ViewpointFromTheTypeParam",
    "primitive P\n"
    "  fun f[A: X #any*](x: A->X iso) => None\n",
    "A #any* can't be a viewpoint, because it can be a tag"},
  star_program_t{"MatchOnAUnionTypeParam",
    "primitive P\n"
    "  fun f[A: X #any*, B: (A | None)](p: Producer[A]) ? =>\n"
    "    match p.next()? | let x: B! => None else None end\n",
    "this capture is unsound: the capture type can grant capabilities that "
    "require an ephemeral match operand"},
  star_program_t{"AsEphemeralOnAnAliasedOperand",
    "type Moved[Z: Any #any*] is Z^\n"
    "primitive P\n"
    "  fun f[A: X #any*](y: (A! | None)): Moved[A!] ? => y as Moved[A!]\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"ViewpointOfAConstrainedAlias",
    "primitive P\n"
    "  fun f[A: X #send*, B: A!](p: {(): val->B!} box): val->A! => p()\n",
    "function body isn't the result type"},
  star_program_t{"ValForAConstrainedTypeParam",
    "primitive P\n"
    "  fun f[A: X #send*, B: A](x: X val): B! => x\n",
    "function body isn't the result type"},
  star_program_t{"TypeAliasArgument",
    "type Id[Z: Any #any*] is Z\n"
    "primitive P\n"
    "  fun g[B]() => None\n"
    "  fun f[A: Foo #send*]() => g[Id[A]]()\n",
    "type argument is outside its constraint"},
  star_program_t{"ViewpointArgument",
    "class K[A: Foo #send*]\n"
    "  fun g[B]() => None\n"
    "  fun f() => g[this->A]()\n",
    "type argument is outside its constraint"},
  star_program_t{"ArrayOfAViewpointFromTheTypeParam",
    "primitive P\n"
    "  fun f[A: X #any*]() => Array[A->X iso]\n",
    "A #any* can't be a viewpoint, because it can be a tag"},
  star_program_t{"ConstrainedByAUnion",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: (A | None)](x: B) => None\n",
    "illegal type for parameter"},
  star_program_t{"PlainSetWithAnEphemeralParameter",
    "primitive P\n"
    "  fun f[B: Foo #send](x: B^) => None\n",
    "illegal type for parameter"},
  star_program_t{"ConstrainedByAnIntersection",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: (A & Foo #any*)](x: B) => None\n",
    "illegal type for parameter"},
  star_program_t{"MutableWithAnyInARecoveredTuple",
    "class R\n"
    "primitive P\n"
    "  fun f[A: Any #any*](p: {(): A} val): R iso^ =>\n"
    "    (let a: A!, let r: R iso) = recover let r: R ref = R; (p(), r) end\n"
    "    consume r\n",
    "can't recover to this capability"},
  star_program_t{"GuardAfterOneForTheSameTypes",
    "class K[A: Foo #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A! <: X iso => 1\n"
    "  fun f(): U8 iftype A <: X iso^ => 2\n",
    "specialization is unreachable because a previous guard matches all "
    "the same types"},
  star_program_t{"FieldCopiedWhereTheTypeArgumentIsEphemeral",
    "class K[A: X #send*]\n"
    "  var x: A!\n"
    "  new trn create(y: A!) => x = consume y\n"
    "type Moved[Z: Any #any*] is Z^\n"
    "primitive P\n"
    "  fun f[A: X #send*](k: K[A] trn): (K[A] trn^, (Moved[A!] | None)) =>\n"
    "    iftype A <: X iso^ then\n"
    "      let z: A! = k.x\n"
    "      (consume k, consume z)\n"
    "    else\n"
    "      (consume k, None)\n"
    "    end\n",
    "right side must be a subtype of left side"},
  star_program_t{"FieldAsValWhereTheTypeArgumentIsEphemeral",
    "class K[A: X #send*]\n"
    "  var x: A!\n"
    "  new create(y: A!) => x = consume y\n"
    "primitive P\n"
    "  fun f[A: X #send*](k: K[A] ref): (val->A! | None) =>\n"
    "    iftype A <: X iso^ then k.x else None end\n",
    "function body isn't the result type"},
  star_program_t{"FieldCopiedUnderAGuardForAnEphemeral",
    "class K[A: X #send*]\n"
    "  var x: A!\n"
    "  new create(y: A!) => x = consume y\n"
    "type Moved[Z: Any #any*] is Z^\n"
    "class L[A: X #send*]\n"
    "  fun f(k: K[A]): (Moved[A!] | None) => None\n"
    "  fun f(k: K[A]): (Moved[A!] | None) iftype A <: X iso^ =>\n"
    "    let z: A! = k.x\n"
    "    consume z\n",
    "right side must be a subtype of left side"},
  star_program_t{"SetOnAnAliasOfATypeParam",
    "type Al[Z: Any #any*] is Z!\n"
    "class K[A: Foo #send, B: Al[A] #send*]\n",
    "can't apply a capability set to an alias to a type parameter"},
  star_program_t{"ArrayOfARefSeenFromTheTypeParam",
    "primitive P\n"
    "  fun f[A: X #any*]() => Array[A->X ref]\n",
    "A #any* can't be a viewpoint, because it can be a tag"},
  star_program_t{"ArrayOfATrnSeenFromTheTypeParam",
    "primitive P\n"
    "  fun f[A: X #any*]() => Array[A->X trn]\n",
    "A #any* can't be a viewpoint, because it can be a tag"},
  star_program_t{"PointerToARefSeenFromTheTypeParam",
    "primitive P\n"
    "  fun f[A: X #any*](x: Pointer[A->X ref]) => None\n",
    "A #any* can't be a viewpoint, because it can be a tag"},
  star_program_t{"MatchOnATraitOfAnAlias",
    "trait T[Z]\n"
    "class C[Q: Any #any*] is T[Q!]\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f[A: C[String iso^] iso](x: A!) =>\n"
    "    match consume x\n"
    "    | let y: T[String iso] iso => None\n"
    "    end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"CaptureOfAnAliasedFieldThroughBoxAny",
    "class K[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() => match a | let y: A! => None end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"CaptureOfAnAliasedFieldThroughValAny",
    "class K[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun val f() => match a | let y: A! => None end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"ValuePatternOnAnAliasedFieldThroughBoxAny",
    "primitive V[A: Any #any*]\n"
    "  fun eq(that: A!): Bool => true\n"
    "class K[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() => match a | V[A] => None end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"AsOnAnAliasedFieldThroughBoxAny",
    "class K[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f(): A! ? => a as A!\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"ConsumeValOfAnInferredViewAny",
    "primitive Id\n"
    "  fun apply[T: Any tag](t: T): T^ => consume t\n"
    "class K[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() =>\n"
    "    let x = Id(a)\n"
    "    let y = consume val x\n",
    "can't consume to this capability"},
  star_program_t{"CaptureOfAnAliasedFieldThroughBoxSend",
    "class K[A: Any #send*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() => match a | let y: A! => None end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"CaptureOfAnAliasedFieldThroughValSend",
    "class K[A: Any #send*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun val f() => match a | let y: A! => None end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"ValuePatternOnAnAliasedFieldThroughBoxSend",
    "primitive V[A: Any #send*]\n"
    "  fun eq(that: A!): Bool => true\n"
    "class K[A: Any #send*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() => match a | V[A] => None end\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"AsOnAnAliasedFieldThroughBoxSend",
    "class K[A: Any #send*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f(): A! ? => a as A!\n",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"},
  star_program_t{"ConsumeValOfAnInferredViewSend",
    "primitive Id\n"
    "  fun apply[T: Any tag](t: T): T^ => consume t\n"
    "class K[A: Any #send*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() =>\n"
    "    let x = Id(a)\n"
    "    let y = consume val x\n",
    "can't consume to this capability"}),
  program_name);

INSTANTIATE_TEST_SUITE_P(Accepted, CapStarTest, testing::Values(
  star_program_t{"IftypeOnAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? =>\n"
    "    iftype A! <: Foo val then let x: A = p.next()? end\n",
    NULL},
  star_program_t{"IftypeOnAnAliasThatAnIsoMeets",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: {(): A^ ?} ref) ? =>\n"
    "    iftype A! <: Foo #share then let x: A = p()? end\n",
    NULL},
  star_program_t{"IftypeOnAnEphemeral",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? =>\n"
    "    iftype A^ <: Foo #share then let x: A = p.next()? end\n",
    NULL},
  star_program_t{"IftypeOnAnAliasOfAConstrainedTypeParam",
    "type Al[Z: Any #any*] is Z\n"
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Al[A]](p: Producer[B]) ? =>\n"
    "    iftype B! <: Foo val then let x: B = p.next()? end\n",
    NULL},
  star_program_t{"IftypeOnATupleWithAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Foo #any](p: Producer[A]) ? =>\n"
    "    iftype (A!, B) <: (Foo val, Foo val) then\n"
    "      let x: A = p.next()?\n"
    "    end\n",
    NULL},
  star_program_t{"GuardOnAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #send*](p: Producer[A]) iftype A! <: Foo val ? =>\n"
    "    let x: A = p.next()?\n",
    NULL},
  star_program_t{"GuardOnATupleWithAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Foo #any](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #send*, B: Foo #any](p: Producer[A])\n"
    "    iftype (A!, B) <: (Foo val, Foo val) ? =>\n"
    "    let x: A = p.next()?\n",
    NULL},
  star_program_t{"OrGuardWithAnAliasLast",
    "primitive P\n"
    "  fun f[A: Foo #any*](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #any*](p: Producer[A])\n"
    "    iftype A <: Foo val or A! <: Foo ref ? =>\n"
    "    let x: A = p.next()?\n",
    NULL},
  star_program_t{"OrGuardWithAnAliasFirst",
    "primitive P\n"
    "  fun f[A: Foo #any*](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #any*](p: Producer[A])\n"
    "    iftype A! <: Foo val or A <: Foo ref ? =>\n"
    "    let x: A = p.next()?\n",
    NULL},
  star_program_t{"ReturnType",
    "primitive P\n"
    "  fun f[A: Any #any*](p: Producer[A]): A ? => p.next()?\n",
    NULL},
  star_program_t{"AliasedParameter",
    "primitive P\n"
    "  fun f[A: Foo #send*](x: A!) => None\n",
    NULL},
  star_program_t{"AliasedField",
    "class K[A: Foo #send*]\n"
    "  var x: A!\n"
    "  new create(y: A!) => x = consume y\n",
    NULL},
  star_program_t{"SendIsSendable",
    "actor Q[A: Any #send*]\n"
    "  be take(x: A!) => None\n",
    NULL},
  star_program_t{"AliasedArgumentForAPlainSet",
    "primitive P\n"
    "  fun g[B: Foo #send]() => None\n"
    "  fun f[A: Foo #send*]() => g[A!]()\n",
    NULL},
  star_program_t{"AliasedArgumentWithoutAConstraint",
    "primitive P\n"
    "  fun g[B]() => None\n"
    "  fun f[A: Any #send*]() => g[A!](); g[(A! | None)](); Array[A!]\n",
    NULL},
  star_program_t{"SendArgumentForAny",
    "primitive P\n"
    "  fun g[B: Foo #any*]() => None\n"
    "  fun f[A: Foo #send*]() => g[A]()\n",
    NULL},
  star_program_t{"EveryCapabilityOfSend",
    "primitive P\n"
    "  fun f[A: Any #send*]() => None\n"
    "  fun g() => f[X iso^](); f[X iso](); f[X val](); f[X tag]()\n",
    NULL},
  star_program_t{"ConstrainedByAnAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: A!](x: B) => None\n",
    NULL},
  star_program_t{"ConstrainedByATypeAliasOfAnAlias",
    "type Al[Z: Any #any*] is Z!\n"
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Al[A]](x: B) => None\n",
    NULL},
  star_program_t{"LocalNarrowedToVal",
    "primitive P\n"
    "  fun f[A: Foo #any*](p: Producer[A]) ? =>\n"
    "    iftype A <: Foo val then let x: A = p.next()? end\n",
    NULL},
  star_program_t{"NarrowedToValArgument",
    "primitive P\n"
    "  fun g[B: Any #send]() => None\n"
    "  fun f[A: Any #any*]() => iftype A <: Any val then g[A]() end\n",
    NULL},
  star_program_t{"IftypeOnATupleWithAnAliasOfAnother",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: Foo #any](p: Producer[A]) ? =>\n"
    "    iftype (A, B!) <: (Foo #share, Foo val) then\n"
    "      let x: A = p.next()?\n"
    "    end\n",
    NULL},
  star_program_t{"MatchInALoop",
    "interface Maybe[A: Foo #any*]\n"
    "  fun ref next(): (A | None)\n"
    "primitive P\n"
    "  fun f[A: Foo #any*](p: Maybe[A]): Array[A!] =>\n"
    "    let r = Array[A!]\n"
    "    while true do\n"
    "      match p.next()\n"
    "      | None => break\n"
    "      | let x: A! => r.push(consume x)\n"
    "      end\n"
    "    end\n"
    "    r\n",
    NULL},
  star_program_t{"MatchOnAConsumedOperand",
    "primitive P\n"
    "  fun f[A: Foo #any*](y: (A! | None)) =>\n"
    "    match consume y | let x: A! => None end\n",
    NULL},
  star_program_t{"RecoveredAlias",
    "primitive P\n"
    "  fun f[A: Foo #send*](y: A!): A! => recover consume y end\n",
    NULL},
  star_program_t{"ArrayLiteral",
    "primitive P\n"
    "  fun f[A: Any #send*](p: Producer[A]): Array[A!] ? => [p.next()?]\n",
    NULL},
  star_program_t{"ConstrainedByAnIntersectionWithAPlainSet",
    "primitive P\n"
    "  fun f[A: Foo #send*, B: (A & Foo #any)](x: B) => None\n",
    NULL},
  star_program_t{"LocalNarrowedToAPlainSet",
    "primitive P\n"
    "  fun f[A: Foo #any*](p: {(): A^} ref) =>\n"
    "    iftype A <: Foo #send then let x: A = p() end\n",
    NULL},
  star_program_t{"NarrowedArgument",
    "primitive P\n"
    "  fun g[B: Any #send]() => None\n"
    "  fun f[A: Any #any*]() => iftype A <: Any #send then g[A]() end\n",
    NULL},
  star_program_t{"IftypeOnAnAliasAroundAnother",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: {(): A^} ref) =>\n"
    "    iftype A! <: Foo #share then\n"
    "      iftype A <: X #send then let x: A = p() end\n"
    "    end\n",
    NULL},
  star_program_t{"GuardOnTheTypeParam",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: Producer[A]) ? => p.next()?\n"
    "  fun f[A: Foo #send*](p: Producer[A]) iftype A <: Foo val ? =>\n"
    "    let x: A = p.next()?\n",
    NULL},
  star_program_t{"TwoIntersectedSets",
    "class K[A: Any #send*, B: (A & Foo #any*)]\n"
    "  var x: B!\n"
    "  new create(y: B!) => x = consume y\n"
    "  fun ref swap(y: B!): B! => x = consume y\n",
    NULL},
  star_program_t{"IftypeWithATypeParamOnTheRight",
    "class Box[C]\n"
    "primitive P\n"
    "  fun f[A: Any #send*, B: Any #send*]() =>\n"
    "    iftype A <: B then Box[A!] end\n",
    NULL},
  star_program_t{"AliasOfAConstrainedAliasIsATag",
    "primitive P\n"
    "  fun f[A: X #send*, B: A!](y: B!): X tag => y\n",
    NULL},
  star_program_t{"BoxViewpointArgument",
    "primitive P\n"
    "  fun g[B]() => None\n"
    "  fun f[A: X #send*]() => g[box->A]()\n",
    NULL},
  star_program_t{"IftypeOnAnAliasOfAnAlias",
    "primitive P\n"
    "  fun f[A: X #send*, B: A!](p: Producer[B]) ? =>\n"
    "    iftype B! <: X val then let x: B = p.next()? end\n",
    NULL},
  star_program_t{"RecoveredSend",
    "primitive P\n"
    "  fun f[A: Any #send*](p: {(): A} val): A => recover p() end\n",
    NULL},
  star_program_t{"RecoveredAny",
    "primitive P\n"
    "  fun f[A: Any #any*](p: {(): A} val): A => recover p() end\n",
    NULL},
  star_program_t{"AliasedSetOnATrait",
    "primitive P\n"
    "  fun g[A: Foo #send*!]() => None\n"
    "  fun f() => g[X val]()\n",
    NULL},
  star_program_t{"EphemeralSetInIftype",
    "primitive P\n"
    "  fun f[A: Foo #any]() => iftype A <: Foo #send*^ then None end\n"
    "  fun g() => f[X val]()\n",
    NULL},
  star_program_t{"AsTheTypeParam",
    "primitive P\n"
    "  fun f[A: Foo #send*](p: {(): (A | None)} val): A ? => p() as A\n",
    NULL},
  star_program_t{"ConsumeOfAnInferredViewAny",
    "primitive Id\n"
    "  fun apply[T: Any tag](t: T): T^ => consume t\n"
    "class K[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() =>\n"
    "    let x = Id(a)\n"
    "    let y = consume x\n",
    NULL},
  star_program_t{"ConsumeTagOfAnInferredViewAny",
    "primitive Id\n"
    "  fun apply[T: Any tag](t: T): T^ => consume t\n"
    "class K[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() =>\n"
    "    let x = Id(a)\n"
    "    let y = consume tag x\n",
    NULL},
  star_program_t{"ConsumeOfAnInferredViewSend",
    "primitive Id\n"
    "  fun apply[T: Any tag](t: T): T^ => consume t\n"
    "class K[A: Any #send*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() =>\n"
    "    let x = Id(a)\n"
    "    let y = consume x\n",
    NULL},
  star_program_t{"ConsumeTagOfAnInferredViewSend",
    "primitive Id\n"
    "  fun apply[T: Any tag](t: T): T^ => consume t\n"
    "class K[A: Any #send*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun f() =>\n"
    "    let x = Id(a)\n"
    "    let y = consume tag x\n",
    NULL},
  star_program_t{"AsOnAnAliasedOperand",
    "primitive P\n"
    "  fun f[A: X #any*](y: (A! | None)): A! ? => y as A!\n",
    NULL},
  star_program_t{"TwoGuards",
    "class K[A: Foo #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: X val => 1\n"
    "  fun f(): U8 iftype A <: X ref => 2\n",
    NULL},
  star_program_t{"GuardsOnIsoAndEphemeral",
    "class K[A: Foo #send*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: X iso^ => 1\n"
    "  fun f(): U8 iftype A <: X iso => 2\n",
    NULL},
  star_program_t{"MatchNarrowedToVal",
    "primitive P\n"
    "  fun f[A: Foo #any*](x: A!): (X val | None) =>\n"
    "    iftype A <: Foo val then match x | let y: X val => y end end\n",
    NULL},
  star_program_t{"AsNarrowedToRef",
    "primitive P\n"
    "  fun f[A: Foo #any*](x: A!): (X ref | None) ? =>\n"
    "    iftype A <: Foo ref then x as X ref end\n",
    NULL},
  star_program_t{"ReturnNarrowedToVal",
    "primitive P\n"
    "  fun f[A: Foo #any*](x: X val): (A | None) =>\n"
    "    iftype A <: X val then x end\n",
    NULL},
  star_program_t{"LocalNarrowedToTag",
    "primitive P\n"
    "  fun f[A: Foo #any*](x: A!) =>\n"
    "    iftype A <: Foo tag then let y: A = consume x end\n",
    NULL},
  star_program_t{"LocalNarrowedToBox",
    "primitive P\n"
    "  fun f[A: Foo #any*](x: A!) =>\n"
    "    iftype A <: Foo box then let y: A = consume x end\n",
    NULL},
  star_program_t{"AliasedSetOnATypeAlias",
    "type Al is Foo\n"
    "class K[A: Al #any*!]\n"
    "primitive P\n"
    "  fun f() => K[X val]\n",
    NULL},
  star_program_t{"SetOnAnAliasedTypeAlias",
    "type Al is Foo\n"
    "type Am is Al!\n"
    "class K[A: Am #any*]\n"
    "primitive P\n"
    "  fun f() => K[X val]\n",
    NULL},
  star_program_t{"AliasedSetForThePlainSet",
    "primitive P\n"
    "  fun g[B: Foo #send]() => None\n"
    "  fun f[A: Foo #send*!]() => g[A]()\n",
    NULL},
  star_program_t{"CapabilityOnAnAliasOfAnAlias",
    "type Al[Z: Any #any*] is Z!\n"
    "primitive P\n"
    "  fun f(x: Al[X iso^] iso) => None\n",
    NULL},
  star_program_t{"UnorderedSetsInAChain",
    "primitive P\n"
    "  fun f[A: Foo #any*, B: A](x: B!): (Foo tag | None) =>\n"
    "    iftype B <: X #any* then x end\n",
    NULL},
  star_program_t{"FieldConsumedToTag",
    "class K[A: Foo #any*]\n"
    "  let x: A!\n"
    "  new create(y: A!) => x = consume y\n"
    "  fun f(): Any tag =>\n"
    "    let z = x\n"
    "    consume tag z\n",
    NULL},
  star_program_t{"ViewpointConsumedToTag",
    "class K[A: Foo #any*]\n"
    "  fun f(x: this->A!): Any tag => consume tag x\n",
    NULL},
  star_program_t{"ViewpointOfAValFromTheTypeParam",
    "primitive P\n"
    "  fun f[A: X iso]() => Array[A->X val]\n",
    NULL},
  star_program_t{"ViewpointOfAnIsoFromTheAlias",
    "primitive P\n"
    "  fun f[A: X trn]() => Array[A!->X iso]\n",
    NULL},
  star_program_t{"RecursionWithAnAliasIsPartial",
    "primitive P\n"
    "  fun f[A: Foo #send*](n: U8): U8 ? => f[A!](n)?\n"
    "  fun f[A: Foo #send*](n: U8): U8 iftype A <: Foo tag ? => error\n",
    NULL},
  star_program_t{"CapabilityOnAnAliasOfAnAliasOfACapability",
    "type AX is X\n"
    "type Al[Z: Any #any*] is Z!\n"
    "type Moved[Z: Any #any*] is Z^\n"
    "primitive P\n"
    "  fun f(\n"
    "    x: Al[AX val] iso,\n"
    "    y: Al[AX iso^] iso,\n"
    "    z: Moved[AX val] val)\n"
    "  => None\n",
    NULL},
  star_program_t{"TypeParamsSeenFromTheTypeParam",
    "class K[A: X iso, B: X val, C: X #share, D: X box, E: X tag]\n"
    "  fun f() =>\n"
    "    Array[A->B]\n"
    "    Array[A->C]\n"
    "    Array[A->D]\n"
    "    Array[A->E]\n",
    NULL},
  star_program_t{"ArrayOfARefSeenFromTheAlias",
    "primitive P\n"
    "  fun f[A: X trn]() => Array[A!->X ref]\n",
    NULL},
  star_program_t{"TraitNarrowedToAnEphemeral",
    "primitive P\n"
    "  fun f[A: Foo #send*](): (A | None) => iftype A <: X iso^ then X end\n"
    "  fun g[A: Foo #any*](): (A! | None) => iftype A <: X iso^ then X end\n",
    NULL},
  star_program_t{"ChainOnATypeParamNarrowedToAnEphemeral",
    "class Y\n"
    "  new iso create() => None\n"
    "  fun ref add(n: U8) => None\n"
    "primitive P\n"
    "  fun f[A: Y #send*](p: {(): A} val): (A | None) =>\n"
    "    iftype A <: Y iso^ then p().>add(1) end\n",
    NULL},
  star_program_t{"MatchOnATraitOfAnotherAlias",
    "trait T[Z]\n"
    "class C[Q: Any #any*] is T[Q!]\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f(x: C[String iso^] iso): (T[String iso] iso^ | None) =>\n"
    "    match consume x\n"
    "    | let y: T[String iso] iso => consume y\n"
    "    end\n",
    NULL},
  star_program_t{"MatchOnTypesWithAnEphemeralTypeParam",
    "class Gs[Z: Any #any*]\n"
    "primitive P\n"
    "  fun f[A: Foo #any*](x: (Gs[A^] | None)): U8 =>\n"
    "    match x | let y: Gs[A^] => 1 | None => 2 end\n"
    "  fun g[A: Foo #any*](x: (Gs[A!] | None)): U8 =>\n"
    "    match x | let y: Gs[A!] => 1 | None => 2 end\n",
    NULL},
  star_program_t{"MatchOnATypeThatTheTypeParamCanGive",
    "class Gs[Z: Any #any*]\n"
    "primitive P\n"
    "  fun f[A: Foo #any*](x: (Gs[A^] | None)): U8 =>\n"
    "    match x | let y: Gs[X iso] => 1 else 2 end\n",
    NULL}),
  program_name);

class CapStarNoteTest : public PassTest
{};

// The error is about an ephemeral type, and none of these programs has a `^`.
// So a note names the type parameter and says what to write.
TEST_F(CapStarNoteTest, SaysToWriteAnAlias)
{
  struct
  {
    const char* src;
    const char* error;
  } const rows[] = {
    {"primitive P\n"
      "  fun f[A: Foo #send*](x: (A | None)) => None\n",
      "illegal type for parameter"},
    {"primitive P\n"
      "  fun f[A: Foo #send*](p: Producer[A]) ? => let x: A = p.next()?\n",
      "Invalid type for field of assignment: A #send*"},
    {"primitive P\n"
      "  fun f[A: Foo #send*](p: Producer[A]) ? =>\n"
      "    match p.next()? | let x: A => None end\n",
      "this pattern can never match"},
    {"primitive P\n"
      "  fun f[A: Foo #send*](x: A): A => consume x\n",
      "can't consume to this capability"},
    {"type Maybe[Z: Any #any*] is (Z | None)\n"
      "primitive P\n"
      "  fun f[A: Foo #send*](x: Maybe[A]) => None\n",
      "illegal type for parameter"},
    {"class K[A: Foo #send*]\n"
      "  fun f(x: this->A) => None\n",
      "illegal type for parameter"},
    {"primitive P\n"
      "  fun f[A: Foo #send*]() => Array[A]\n",
      "type argument is outside its constraint"}
  };

  for(const auto& row : rows)
  {
    TearDown();
    SetUp();
    std::string src = std::string(decls) + row.src;
    DO(test_expected_error_with_frame(src.c_str(), "verify", row.error,
      "A has the capability #send*, so it can be ephemeral. Use A! in place of "
      "A"));
  }
}

// What an error calls the constraint of a type parameter that has none.
TEST_F(CapStarNoteTest, NoConstraint)
{
  for(const char* src : {
    "primitive P\n"
      "  fun g[B]() => None\n"
      "  fun f[A: Foo #send*]() => g[A]()\n",
    "class K[B]\n"
      "primitive P\n"
      "  fun f[A: Foo #send*]() => K[A]\n"})
  {
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame((std::string(decls) + src).c_str(),
      "verify", "type argument is outside its constraint",
      "constraint: #any, which is the same as no constraint"));
  }
}

// The type is printed with the set, and then each `!` and `^` in order.
TEST_F(CapStarNoteTest, PrintsRecordedModifiers)
{
  std::string src = std::string(decls) +
    "primitive P\n"
    "  fun f[A: Foo #send*](x: A!): A => consume x\n";
  DO(test_expected_error_with_frame(src.c_str(), "verify",
    "function body isn't the result type",
    "function body type: A #send* ! ^"));
}

// For an A that is an iso^, the record of an `A!` starts with that.
TEST_F(CapStarNoteTest, PrintsWhatRecordedModifiersApplyTo)
{
  std::string src = std::string(decls) +
    "type Moved[Z: Any #any*] is Z^\n"
    "primitive P\n"
    "  fun f[A: X #send*](x: val->A!): Moved[A!] => x\n";
  DO(test_expected_error_with_frame(src.c_str(), "verify",
    "function body isn't the result type",
    "A val is not a subtype of A iso^ ! ^: when the type argument is iso^, val "
    "is not a subcap of iso^"));
}

// The method can have an iso^ as its receiver's type argument.
TEST_F(CapStarNoteTest, AddressofAMethodOfAnAlias)
{
  const char* src =
    "use @foo[None](...)\n"
    "class C\n"
    "  fun tag f() => None\n"
    "primitive P\n"
    "  fun send[A: C #send*](x: A!) => @foo(addressof x.f)\n"
    "  fun any[A: C #any*](x: A!) => @foo(addressof x.f)\n";
  DO(test_compile(src, "verify"));
}

TEST_F(CapStarNoteTest, MatchOnATraitOfAnAliasDiagnosticFrames)
{
  const char* src =
    "trait T[Z]\n"
    "class C[Q: Any #any*] is T[Q!]\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f[A: C[String iso^] iso](x: A!) =>\n"
    "    match consume x\n"
    "    | let y: T[String iso] iso => None\n"
    "    end\n";

  const char* errs[] = {
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone",
    NULL
  };
  const char* frame0[] = {
    "the match type allows for more than one possibility with the same type as "
    "pattern type, but different capabilities. match type: A iso !",
    "pattern type: T[String iso] iso",
    "matching C[String iso^] iso! with T[String iso] iso^ could violate "
    "capabilities: iso! isn't a subcap of iso^",
    "the match expression with the inadequate capability is here",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

static const char* const cap_star_any_alias_note =
  "A has the capability #any*, so it can be ephemeral. Use A! in place of A";

TEST_F(CapStarNoteTest, MatchEphemeralTypeArgInTupleElement)
{
  const char* src =
    "class C\n"
    "class D\n"
    "class Src[A: #any*]\n"
    "  let _make: {(): A^} val\n"
    "  new create(make: {(): A^} val) => _make = make\n"
    "  fun ref next(): ((A^, U8) | None) => (_make(), 1)\n"
    "primitive P[A: #any*]\n"
    "  fun f(x: Src[A] ref): String =>\n"
    "    match \\exhaustive\\ x.next()\n"
    "    | let n: None => \"none\"\n"
    "    | (let a: A, let u: U8) => \"some\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P[C iso^].f(Src[C iso^]({(): C iso^ => recover iso C end }))\n";

  DO(test_expected_error_with_frame(src, "expr",
    "this pattern can never match", cap_star_any_alias_note));
  DO(check_error_line(0, 11));
  ASSERT_TRUE(has_info("match type: ((A #any* ^, U8 val) | None val)"));
  ASSERT_TRUE(has_info("pattern type: (A #any*, U8 val)"));
}

TEST_F(CapStarNoteTest, MatchTypeArgEphemeralBesideTakenType)
{
  const char* src =
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun union[A: #any*, B](make: {(): (A^ | B^)} val): String =>\n"
    "    match make()\n"
    "    | let c: C tag => \"C\"\n"
    "    | let r: (A | D ref) => \"A or D\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.union[C iso^, D box]({(): (C iso^ | D box) => D })\n";

  DO(test_expected_error_with_frame(src, "expr",
    "this pattern can never match", cap_star_any_alias_note));
  DO(check_error_line(0, 7));
  ASSERT_TRUE(has_info("match type: (A #any* ^ | B #any ^)"));
  ASSERT_TRUE(has_info("pattern type: (A #any* | D ref)"));
}

TEST_F(CapStarNoteTest, MatchTypeArgEphemeralExhaustive)
{
  const char* src =
    "class C\n"
    "class Src[A: #any*]\n"
    "  let _make: {(): A^} val\n"
    "  var _n: U64 = 0\n"
    "  new create(make: {(): A^} val) => _make = make\n"
    "  fun ref next(): (A^ | None) =>\n"
    "    _n = _n + 1\n"
    "    if (_n % 2) == 1 then _make() else None end\n"
    "primitive P[A: #any*]\n"
    "  fun f(x: Src[A] ref): String =>\n"
    "    match \\exhaustive\\ x.next()\n"
    "    | let n: None => \"none\"\n"
    "    | let a: A => \"some\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = Src[C iso^]({(): C iso^ => recover iso C end })\n"
    "    P[C iso^].f(s)\n"
    "    let t = Src[C trn^]({(): C trn^ => recover trn C end })\n"
    "    P[C trn^].f(t)\n";

  DO(test_expected_error_with_frame(src, "expr",
    "this pattern can never match", cap_star_any_alias_note));
  DO(check_error_line(0, 13));
  ASSERT_TRUE(has_info("match type: (A #any* ^ | None val)"));
  ASSERT_TRUE(has_info("pattern type: A #any*"));
}

TEST_F(CapStarNoteTest, MatchTypeArgEphemeralWithElse)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A: #any*](make: {(): (A^ | None)} val): String =>\n"
    "    match make()\n"
    "    | let a: A => \"some\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C iso^]({(): (C iso^ | None) => recover iso C end })\n";

  DO(test_expected_error_with_frame(src, "expr",
    "this pattern can never match", cap_star_any_alias_note));
  DO(check_error_line(0, 5));
  ASSERT_TRUE(has_info("match type: (A #any* ^ | None val)"));
  ASSERT_TRUE(has_info("pattern type: A #any*"));
}

class CapStarNameTest : public PassTest
{};

// Two types with one name share their generated code. With #send* or #any*, a
// field of type A! is an iso for an iso^ and a tag for an iso.
TEST_F(CapStarNameTest, EphemeralTypeArgument)
{
  std::string src = std::string(decls) +
    "class Y\n"
    "  new trn create() => None\n"
    "class Star[A: Any #any*]\n"
    "class Plain[A: Any #any]\n"
    "class Two[A: Any #any, B: Any #any*]\n"
    "class Chain[A: Any #any*, B: A]\n"
    "type Al is Star[X iso^]\n"
    "primitive P\n"
    "  fun f(\n"
    "    star: Star[X iso], star_eph: Star[X iso^],\n"
    "    trn': Star[Y trn], trn_eph: Star[Y trn^],\n"
    "    val': Star[X val], val_eph: Star[X val^],\n"
    "    two: Two[X iso, X iso], two_second: Two[X iso, X iso^],\n"
    "    tuple: Star[(X iso, U8)], tuple_eph: Star[(X iso^, U8)],\n"
    "    union: Star[(X iso | None)], union_eph: Star[(X iso^ | None)],\n"
    "    outer: Plain[Star[X iso] ref], outer_eph: Plain[Star[X iso^] ref],\n"
    "    chain: Chain[X iso, X iso], chain_eph: Chain[X iso^, X iso^],\n"
    "    alias': Al, own: Star[X iso] iso, own_eph: Star[X iso] ref)\n"
    "  => None\n";
  DO(test_compile(src.c_str(), "expr"));

  struct
  {
    const char* a;
    const char* b;
    bool same;
  } const rows[] = {
    {"star", "star_eph", false},
    {"trn'", "trn_eph", false},
    {"val'", "val_eph", true},
    {"two", "two_second", false},
    {"tuple", "tuple_eph", false},
    {"union", "union_eph", false},
    {"outer", "outer_eph", false},
    {"chain", "chain_eph", false},
    {"alias'", "star_eph", true},
    {"own", "own_eph", true}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(std::string(row.a) + " and " + row.b);
    std::string a = genname_type(type_of(row.a), opt.strtab);
    std::string b = genname_type(type_of(row.b), opt.strtab);

    if(row.same)
      EXPECT_EQ(a, b);
    else
      EXPECT_NE(a, b);
  }
}
