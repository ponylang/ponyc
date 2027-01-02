#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include <codegen/genname.h>
#include <type/lookup.h>
#include <type/typeparam.h>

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
    "primitive P[A: C #any*]\n"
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

class CapStarConstraintTest : public PassTest
{
protected:
  capset_t kept_permitted_caps(ast_t* ref, token_id cap, bool match_eph)
  {
    cap_member_t caps[CAP_MEMBERS_MAX];
    int n = cap_members(cap, TK_NONE, caps);
    n = typeparam_keep_permitted_caps(ref, caps, n, match_eph);
    capset_t kept = CAPSET_NONE;

    for(int i = 0; i < n; i++)
      kept |= capset_of(caps[i].cap, caps[i].eph);

    return kept;
  }
};

TEST_F(CapStarConstraintTest, SubstitutedEphemeralConstraintsCompileToIr)
{
  const char* src =
    "class C\n"
    "class Box[X: Any #any*]\n"
    "type Id[X: Any #any*] is X\n"
    "trait L[B: C #any*, M: Any #any*]\n"
    "  fun bare[N: B](): U8 => 0\n"
    "  fun bare[N: B](): U8 iftype M <: Box[C iso] val => 1\n"
    "  fun bare[N: B](): U8 iftype M <: Box[N] val => 2\n"
    "  fun bare_trn[N: B](): U8 => 0\n"
    "  fun bare_trn[N: B](): U8 iftype M <: Box[C trn] val => 1\n"
    "  fun bare_trn[N: B](): U8 iftype M <: Box[N] val => 2\n"
    "  fun isect_bb[N: (B & B)](): U8 => 0\n"
    "  fun isect_bb[N: (B & B)](): U8 iftype M <: Box[C iso] val => 1\n"
    "  fun isect_bb[N: (B & B)](): U8 iftype M <: Box[N] val => 2\n"
    "  fun alias_c[N: Id[B]](): U8 => 0\n"
    "  fun alias_c[N: Id[B]](): U8 iftype M <: Box[C iso] val => 1\n"
    "  fun alias_c[N: Id[B]](): U8 iftype M <: Box[N] val => 2\n"
    "  fun aliased[N: B!](x: N): U8 => 0\n"
    "class KIso[M: Any #any*] is L[C iso^, M]\n"
    "class KTrn[M: Any #any*] is L[C trn^, M]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ki = KIso[Box[C iso^] val]\n"
    "    ki.bare[C iso^]()\n"
    "    ki.isect_bb[C iso^]()\n"
    "    ki.alias_c[C iso^]()\n"
    "    ki.aliased[C iso](recover iso C end)\n"
    "    let kt: KTrn[Box[C trn^] val] ref = KTrn[Box[C trn^] val]\n"
    "    kt.bare_trn[C trn^]()\n"
    "    kt.aliased[C trn](recover trn C end)\n";

  DO(test_compile(src, "ir"));
}

TEST_F(CapStarConstraintTest, PendingAliasCapSetEphemerality)
{
  const char* send_bad =
    "type SendStarFn[X] is {[N: X #send*](N): None}\n";
  DO(test_expected_error_with_frame(send_bad, "verify",
    "illegal type for parameter",
    "N has the capability #send*, so it can be ephemeral. Use N! in place of "
    "N"));

  TearDown();
  SetUp();
  const char* any_bad =
    "type AnyStarFn[X] is {[N: X #any*](N): None}\n";
  DO(test_expected_error_with_frame(any_bad, "verify",
    "illegal type for parameter",
    "N has the capability #any*, so it can be ephemeral. Use N! in place of "
    "N"));

  TearDown();
  SetUp();
  const char* ok_src =
    "class C\n"
    "type SendStarFn[X] is {[N: X #send*](N!): None}\n"
    "type AnyStarFn[X] is {[N: X #any*](N!): None}\n"
    "type SendStarBangFn[X] is {[N: X #send*!](N): None}\n"
    "type AnyStarBangFn[X] is {[N: X #any*!](N): None}\n"
    "primitive P\n"
    "  fun f(a: SendStarFn[C], b: AnyStarFn[C],\n"
    "    c: SendStarBangFn[C], d: AnyStarBangFn[C]) => None\n";
  DO(test_compile(ok_src, "verify"));

  auto check_iface_tp = [&](const char* trace, ast_t* iface_def,
    capset_t expected) {
    SCOPED_TRACE(trace);
    ASSERT_NE((void*)NULL, iface_def);
    ast_t* m = ast_get(iface_def, stringtab(opt.strtab, "apply"));
    ASSERT_NE((void*)NULL, m);
    ast_t* ref = ast_childidx(ast_child(ast_childidx(m, 3)), 1);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ref));
    EXPECT_EQ(expected, kept_permitted_caps(ref, TK_CAP_ANY_STAR, true));
  };

  ast_t* send_def = lookup_type("SendStarFn");
  ASSERT_NE((void*)NULL, send_def);
  ast_t* send_body = ast_child(ast_childidx(send_def, 3));
  ASSERT_NE((void*)NULL, send_body);
  check_iface_tp("SendStarFn", (ast_t*)ast_data(send_body), CAPSET_SEND_STAR);

  ast_t* any_def = lookup_type("AnyStarFn");
  ASSERT_NE((void*)NULL, any_def);
  ast_t* any_body = ast_child(ast_childidx(any_def, 3));
  ASSERT_NE((void*)NULL, any_body);
  check_iface_tp("AnyStarFn", (ast_t*)ast_data(any_body), CAPSET_ANY_STAR);

  ast_t* send_bang_def = lookup_type("SendStarBangFn");
  ASSERT_NE((void*)NULL, send_bang_def);
  ast_t* send_bang_body = ast_child(ast_childidx(send_bang_def, 3));
  ASSERT_NE((void*)NULL, send_bang_body);
  check_iface_tp("SendStarBangFn", (ast_t*)ast_data(send_bang_body),
    CAPSET_SEND);

  ast_t* any_bang_def = lookup_type("AnyStarBangFn");
  ASSERT_NE((void*)NULL, any_bang_def);
  ast_t* any_bang_body = ast_child(ast_childidx(any_bang_def, 3));
  ASSERT_NE((void*)NULL, any_bang_body);
  check_iface_tp("AnyStarBangFn", (ast_t*)ast_data(any_bang_body), CAPSET_ANY);
}

TEST_F(CapStarConstraintTest, IntersectionEphemerality)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "trait L[A: Any #any*, B: Any #any*]\n"
    "  fun f[N: (A & B)]() => None\n"
    "class KDisjoint is L[(C iso^ | C ref), (C trn^ | C ref)]\n"
    "class KShared is L[(C iso^ | C ref), (C iso^ | C ref)]\n"
    "class KSame is L[C iso^, C iso^]\n"
    "class KUnsat is L[C iso^, C ref]\n"
    "primitive P\n"
    "  fun f[N: (T1 #any* & T2 iso)](x: N) => None\n"
    "  fun g[N: (T1 #send* & T2 #read)](x: N) => None\n"
    "  fun use_k(d: KDisjoint, s: KShared, m: KSame, u: KUnsat,\n"
    "    p: P) => None\n";

  DO(test_compile(src, "verify"));

  auto check_method_tp = [&](const char* param_name, const char* method_name,
    bool expected) {
    SCOPED_TRACE(std::string(param_name) + "." + method_name);
    ast_t* t = type_of(param_name);
    ASSERT_NE((void*)NULL, t);
    ast_t* def = (ast_t*)ast_data(t);
    ASSERT_NE((void*)NULL, def);
    ast_t* m = ast_get(def, stringtab(opt.strtab, method_name));
    ASSERT_NE((void*)NULL, m);
    ast_t* n_def = ast_child(ast_childidx(m, 2));
    ASSERT_NE((void*)NULL, n_def);
    EXPECT_EQ(expected, typeparam_declared_can_be_ephemeral(n_def));
  };

  check_method_tp("d", "f", false);
  check_method_tp("s", "f", true);
  check_method_tp("m", "f", true);
  check_method_tp("u", "f", false);
  check_method_tp("p", "f", false);
  check_method_tp("p", "g", false);
}

TEST_F(CapStarConstraintTest, SynthesizedGuardConstraintDoesNotLeakStar)
{
  const char* src =
    "class C\n"
    "class Outer[A]\n"
    "  fun f() => None\n"
    "  fun f() iftype A <: C #send* =>\n"
    "    let g = {(x: A) => None}\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Outer[C val].f()\n";

  DO(test_compile(src, "ir"));
}

TEST_F(CapStarConstraintTest, DeadNonEphemeralIftypeBranchesUnderEphemeral)
{
  const char* src =
    "class C\n"
    "class KIso[B: C #any*]\n"
    "  fun f[N: B](x: N!) =>\n"
    "    iftype B <: C iso^ then\n"
    "      iftype N <: C iso then\n"
    "        let a: (N | None) = None\n"
    "        let y: N! = consume x\n"
    "      end\n"
    "      iftype N <: C val then\n"
    "        let b: (N | None) = None\n"
    "      end\n"
    "      iftype N <: C tag then\n"
    "        let c: (N | None) = None\n"
    "      end\n"
    "    end\n"
    "class KTrn[B: C #any*]\n"
    "  fun f[N: B](x: N!) =>\n"
    "    iftype B <: C trn^ then\n"
    "      iftype N <: C trn then\n"
    "        let a: (N | None) = None\n"
    "        let y: N! = consume x\n"
    "      end\n"
    "      iftype N <: C val then\n"
    "        let b: (N | None) = None\n"
    "      end\n"
    "      iftype N <: C box then\n"
    "        let c: (N | None) = None\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    KIso[C iso^].f[C iso^](recover iso C end)\n"
    "    KTrn[C trn^].f[C trn^](recover trn C end)\n";

  DO(test_compile(src, "ir"));
}

TEST_F(CapStarConstraintTest, DeadEphemeralIftypeBranchKeepsEphemerality)
{
  const char* src =
    "class C\n"
    "class KIso[B: C #any*]\n"
    "  fun f[N: B]() =>\n"
    "    iftype B <: C iso^ then\n"
    "      iftype N <: C trn^ then\n"
    "        let a: (N | None) = None\n"
    "      end\n"
    "    end\n";

  DO(test_expected_error_with_frame(src, "verify",
    "Invalid type for field of assignment: (N #send* | None val)",
    "N has the capability #send*, so it can be ephemeral. Use N! in place of "
    "N"));
}

TEST_F(CapStarConstraintTest, ArrowConstraintWithNarrowedStarLeftSide)
{
  const char* src =
    "class C\n"
    "class Box[X: Any #any*]\n"
    "trait Inner[X: Any #any*, M: Any #any*]\n"
    "  fun f[N: (X & C #any*)](): U8 => 0\n"
    "  fun f[N: (X & C #any*)](): U8 iftype M <: Box[C iso] val => 1\n"
    "  fun f[N: (X & C #any*)](): U8 iftype M <: Box[N] val => 2\n"
    "class Outer[P: C #any*, M: Any #any*]\n"
    "  fun make(): U8 => 0\n"
    "  fun make(): U8 iftype P <: (C iso^ | C iso) =>\n"
    "    let i = object is Inner[P->C ref, M] end\n"
    "    iftype P <: C iso^ then\n"
    "      i.f[C iso^]()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Outer[C iso^, Box[C iso^] val].make()\n";

  DO(test_compile(src, "ir"));
}

TEST_F(CapStarConstraintTest, ArrowTupleDowngradeDropsEphemeralityAndKeepsVal)
{
  const char* src =
    "class C\n"
    "trait Inner[X: Any #any]\n"
    "  fun f[N: X](x: N): None => None\n"
    "trait VariesTrait[X: Any #any*]\n"
    "  fun f[N: X](x: N!) => None\n"
    "class OuterAlways[P: C #any*]\n"
    "  fun make() => None\n"
    "  fun make() iftype P <: (C iso^ | C iso) =>\n"
    "    let o = object is Inner[P->(C ref, C ref)] end\n"
    "class OuterVaries[P: C #any*]\n"
    "  fun make() => None\n"
    "  fun make() iftype P <: C iso^ =>\n"
    "    let v = object is VariesTrait[P->(C ref | (C ref, C ref))] end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    OuterAlways[C iso^].make()\n"
    "    OuterVaries[C iso^].make()\n";

  DO(test_compile(src, "ir"));

  auto check_caps = [&](const char* local, capset_t expected) {
    SCOPED_TRACE(local);
    ast_t* t = type_of(local);
    ASSERT_NE((void*)NULL, t);
    ast_t* def = (ast_t*)ast_data(t);
    ASSERT_NE((void*)NULL, def);
    ast_t* f = ast_get(def, stringtab(opt.strtab, "f"));
    ASSERT_NE((void*)NULL, f);
    ast_t* n_def = ast_child(ast_childidx(f, 2));
    ASSERT_NE((void*)NULL, n_def);
    EXPECT_EQ(expected, typeparam_capset(n_def));
    ast_t* ref = ast_childidx(ast_child(ast_childidx(f, 3)), 1);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ref));
    EXPECT_EQ(expected, kept_permitted_caps(ref, TK_CAP_ANY_STAR, true));
  };

  check_caps("o", CAPSET_VAL | CAPSET_ISO);
  check_caps("v", CAPSET_ISO_EPH | CAPSET_VAL);
}

TEST_F(CapStarConstraintTest, SameTypeparamAsCastUnderEphemeralGuard)
{
  const char* src =
    "class C\n"
    "trait TIso[B: C #any*]\n"
    "  fun cast_eph[N: B](x: (N! | None)): (N^ | None) => None\n"
    "  fun cast_eph[N: B](x: (N! | None)): (N^ | None) iftype B <: C iso^ =>\n"
    "    try (consume x) as N^ else None end\n"
    "  fun cast_plain[N: B](x: (N! | None)): (N | None) => None\n"
    "  fun cast_plain[N: B](x: (N! | None)): (N | None) iftype B <: C iso^ =>\n"
    "    try (consume x) as N else None end\n"
    "  fun match_a[N: B](x: (N! | None)): (N | None) => None\n"
    "  fun match_a[N: B](x: (N! | None)): (N | None) iftype B <: C iso^ =>\n"
    "    match consume x\n"
    "    | let y: N! => consume y\n"
    "    else None\n"
    "    end\n"
    "trait TTrn[B: C #any*]\n"
    "  fun cast_eph[N: B](x: (N! | None)): (N^ | None) => None\n"
    "  fun cast_eph[N: B](x: (N! | None)): (N^ | None) iftype B <: C trn^ =>\n"
    "    try (consume x) as N^ else None end\n"
    "  fun cast_plain[N: B](x: (N! | None)): (N | None) => None\n"
    "  fun cast_plain[N: B](x: (N! | None)): (N | None) iftype B <: C trn^ =>\n"
    "    try (consume x) as N else None end\n"
    "class NarrowedCapture[A: C #any*]\n"
    "  var _x: (A! | None) = None\n"
    "  fun ref cast_eph(): (A^ | None) =>\n"
    "    iftype A <: C iso^ then\n"
    "      try (_x = None) as A^ else None end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "class KIso is TIso[C iso^]\n"
    "class KTrn is TTrn[C trn^]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    KIso.cast_eph[C iso^](recover iso C end)\n"
    "    KIso.cast_plain[C iso^](recover iso C end)\n"
    "    KIso.match_a[C iso^](recover iso C end)\n"
    "    KTrn.cast_eph[C trn^](recover trn C end)\n"
    "    KTrn.cast_plain[C trn^](recover trn C end)\n"
    "    NarrowedCapture[C iso^].cast_eph()\n";

  DO(test_compile(src, "ir"));

  TearDown();
  SetUp();
  const char* unsat_as =
    "class C\n"
    "class K[A: Any #any*]\n"
    "  fun f(x: A!): (A^ | None) =>\n"
    "    iftype A <: C iso^ then\n"
    "      iftype A <: C trn^ then\n"
    "        try x as A^ else None end\n"
    "      else None end\n"
    "    else None end\n";
  const char* cap_err[] = {
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone",
    NULL
  };

  DO(test_expected_errors(unsat_as, "verify", cap_err));
}

TEST_F(CapStarConstraintTest, ModifiedSubjectGuardOnSubstitutedEphemeral)
{
  const char* src =
    "class C\n"
    "trait L[B: C #any*]\n"
    "  fun fi[N: B](x: N!): (N | None) => None\n"
    "  fun fi[N: B](x: N!): (N | None) iftype N! <: C iso => consume x\n"
    "  fun ft[N: B](x: N!): (N | None) => None\n"
    "  fun ft[N: B](x: N!): (N | None) iftype N! <: C trn => consume x\n"
    "class KIso is L[C iso^]\n"
    "class KTrn is L[C trn^]\n"
    "class KMixed[N: (C #any* & C iso)]\n"
    "  fun f(x: N): C iso => consume x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    KIso.fi[C iso^](recover iso C end)\n"
    "    KTrn.ft[C trn^](recover trn C end)\n"
    "    KMixed[C iso].f(recover iso C end)\n";

  DO(test_compile(src, "ir"));
}

TEST_F(CapStarConstraintTest, DeclaredCapAndEphemeralityAcrossNarrowings)
{
  const char* src =
    "class C\n"
    "trait ViewTrait[B: Any #any*]\n"
    "  fun f[N: B](x: N!) => None\n"
    "trait PairTrait[A: Any #any*, B: Any #any*]\n"
    "  fun f[N: (A & B)](x: N!) => None\n"
    "type IsoView[X: C #any*] is iso->X\n"
    "class KIsoView[X: C #any*] is ViewTrait[iso->X]\n"
    "class KBoxView[X: C #any*] is ViewTrait[box->X]\n"
    "class KIsoViewBang[X: C #any*] is ViewTrait[IsoView[X]!]\n"
    "class KReadStarView[P: C #read, X: C #any*] is ViewTrait[P->X]\n"
    "class KReadLeftView[P: C #read] is ViewTrait[P->C ref]\n"
    "class KIsoSub is ViewTrait[C iso^]\n"
    "class KTrnSub is ViewTrait[C trn^]\n"
    "class KUnsat is PairTrait[C iso^, C ref]\n"
    "class BoxStar[B: Any #any*]\n"
    "  fun f[N: B](): (N! | None) => None\n"
    "class KThisView[X: C #any*]\n"
    "  fun make(tx: BoxStar[this->X], tr: BoxStar[this->C ref]) =>\n"
    "    tx.f[this->X]()\n"
    "    tr.f[this->C ref]()\n"
    "class NarrowedOuter[B: C #any*]\n"
    "  fun f() => None\n"
    "  fun f() iftype B <: C val =>\n"
    "    let o = object\n"
    "      fun g[N: B](x: N!) => None\n"
    "    end\n"
    "    let nv = object is ViewTrait[iso->B] end\n"
    "    o.g[B](recover val C end)\n"
    "trait MiddleTrait[B: Any #any*, X: C #read]\n"
    "  fun f[N: B](x: N!) => None\n"
    "  fun f[N: B](x: N!) iftype X <: C ref => None\n"
    "class OuterLost[P: C #any*, X: C #read]\n"
    "  fun make() => None\n"
    "  fun make() iftype P <: (C iso^ | C ref) =>\n"
    "    let ol = object is MiddleTrait[P->(C ref, X), X] end\n"
    "type WrapRead[Z: C #read] is Z\n"
    "class OuterAliasView[P: C #any*, X: C #read]\n"
    "  fun make() => None\n"
    "  fun make() iftype P <: (C iso^ | C ref) =>\n"
    "    let oav = object is MiddleTrait[P->(C ref, WrapRead[X]), X] end\n"
    "class OuterArrowRight[P: C #any*, X: C #any]\n"
    "  fun make() => None\n"
    "  fun make() iftype P <: (C iso^ | C ref) and X <: C ref =>\n"
    "    let oar = object is ViewTrait[P->(C ref, C ref, X)] end\n"
    "class OuterUnconstrained[P: C #any*, X]\n"
    "  fun make() => None\n"
    "  fun make() iftype P <: (C iso^ | C ref) and X <: C ref =>\n"
    "    let ou = object is ViewTrait[P->(C ref, C ref, X)] end\n"
    "class SynthOuter[A]\n"
    "  fun f() => None\n"
    "  fun f() iftype A <: C #send* =>\n"
    "    let sg = {(x: A) => None}\n"
    "primitive Use\n"
    "  fun refs(i: KIsoView[C iso^], b: KBoxView[C iso^],\n"
    "    ib: KIsoViewBang[C iso^], s: KReadStarView[C ref, C iso^],\n"
    "    r: KReadLeftView[C ref], si: KIsoSub, st: KTrnSub,\n"
    "    u: KUnsat) => None\n";

  DO(test_compile(src, "verify"));

  auto method_param_tp = [&](const char* name, const char* method,
    ast_t** out_def, ast_t** out_ref) {
    *out_def = NULL;
    *out_ref = NULL;
    ast_t* t = type_of(name);
    ASSERT_NE((void*)NULL, t);
    ast_t* def = (ast_t*)ast_data(t);
    ASSERT_NE((void*)NULL, def);
    ast_t* m = ast_get(def, stringtab(opt.strtab, method));
    ASSERT_NE((void*)NULL, m);
    *out_def = ast_child(ast_childidx(m, 2));
    ast_t* param = ast_child(ast_childidx(m, 3));
    ASSERT_NE((void*)NULL, param);
    ast_t* ref = ast_childidx(param, 1);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ref));
    *out_ref = ref;
  };

  auto check_tp = [&](const char* name, const char* method, bool expected_eph,
    token_id expected_cap) {
    SCOPED_TRACE(std::string(name) + "." + method);
    ast_t* n_def = NULL;
    ast_t* ref = NULL;
    method_param_tp(name, method, &n_def, &ref);
    ASSERT_NE((void*)NULL, n_def);
    ASSERT_NE((void*)NULL, ref);
    EXPECT_EQ(expected_eph, typeparam_declared_can_be_ephemeral(n_def));
    EXPECT_EQ(expected_cap, typeparam_declared_cap(ref));
  };

  check_tp("i", "f", true, TK_CAP_SEND_STAR);
  check_tp("b", "f", false, TK_CAP_ALIAS);
  check_tp("ib", "f", false, TK_CAP_SEND);
  check_tp("s", "f", true, TK_CAP_ANY_STAR);
  check_tp("r", "f", false, TK_CAP_READ);
  check_tp("si", "f", true, TK_CAP_SEND_STAR);
  check_tp("st", "f", true, TK_CAP_ANY_STAR);
  check_tp("u", "f", false, TK_NONE);
  check_tp("o", "g", true, TK_CAP_ANY_STAR);
  check_tp("nv", "f", true, TK_CAP_SEND_STAR);
  check_tp("oar", "f", true, TK_CAP_ANY_STAR);
  check_tp("ou", "f", true, TK_CAP_ANY_STAR);

  auto check_middle_spec = [&](const char* local) {
    SCOPED_TRACE(local);
    ast_t* ol_t = type_of(local);
    ASSERT_NE((void*)NULL, ol_t);
    ast_t* ol_def = (ast_t*)ast_data(ol_t);
    ASSERT_NE((void*)NULL, ol_def);
    ast_t* ol_group = ast_get(ol_def, stringtab(opt.strtab, "f"));
    ASSERT_NE((void*)NULL, ol_group);
    ASSERT_EQ(TK_METHODGROUP, ast_id(ol_group));
    ast_t* ol_spec = ast_childidx(ol_group, 1);
    ASSERT_NE((void*)NULL, ol_spec);
    ast_t* ol_n_def = ast_child(ast_childidx(ol_spec, 2));
    ASSERT_NE((void*)NULL, ol_n_def);
    ast_t* ol_n_ref = ast_childidx(ast_child(ast_childidx(ol_spec, 3)), 1);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ol_n_ref));
    EXPECT_TRUE(typeparam_declared_can_be_ephemeral(ol_n_def));
    EXPECT_EQ(TK_CAP_ANY_STAR, typeparam_declared_cap(ol_n_ref));
  };

  check_middle_spec("ol");
  check_middle_spec("oav");

  ast_t* sg_def = NULL;
  ast_t* sg_ref = NULL;
  method_param_tp("sg", "apply", &sg_def, &sg_ref);
  ASSERT_NE((void*)NULL, sg_ref);
  EXPECT_EQ(TK_CAP_ANY, typeparam_declared_cap(sg_ref));

  auto check_keep_permitted = [&](const char* name, token_id cap) {
    SCOPED_TRACE(name);
    ast_t* n_def = NULL;
    ast_t* ref = NULL;
    method_param_tp(name, "f", &n_def, &ref);
    ASSERT_NE((void*)NULL, ref);

    cap_member_t exact_caps[CAP_MEMBERS_MAX];
    int exact_n = cap_members(TK_CAP_ANY_STAR, TK_NONE, exact_caps);
    exact_n = typeparam_keep_permitted_caps(ref, exact_caps, exact_n, true);
    ASSERT_EQ(1, exact_n);
    EXPECT_EQ(cap, exact_caps[0].cap);
    EXPECT_EQ(TK_EPHEMERAL, exact_caps[0].eph);

    cap_member_t plain_caps[CAP_MEMBERS_MAX];
    int plain_n = cap_members(TK_CAP_ANY, TK_NONE, plain_caps);
    plain_n = typeparam_keep_permitted_caps(ref, plain_caps, plain_n, false);
    ASSERT_EQ(1, plain_n);
    EXPECT_EQ(cap, plain_caps[0].cap);
    EXPECT_EQ(TK_NONE, plain_caps[0].eph);
  };

  check_keep_permitted("si", TK_ISO);
  check_keep_permitted("st", TK_TRN);

  auto check_keep_permitted_set = [&](const char* name, capset_t expected) {
    SCOPED_TRACE(name);
    ast_t* n_def = NULL;
    ast_t* ref = NULL;
    method_param_tp(name, "f", &n_def, &ref);
    ASSERT_NE((void*)NULL, ref);
    EXPECT_EQ(expected, kept_permitted_caps(ref, TK_CAP_ANY_STAR, true));
  };

  check_keep_permitted_set("i", CAPSET_SEND_STAR);
  check_keep_permitted_set("b", CAPSET_VAL | CAPSET_BOX | CAPSET_TAG);

  auto check_reified_tp = [&](const char* param_name, bool expected_eph,
    token_id expected_cap, capset_t expected_capset,
    capset_t expected_permitted) {
    SCOPED_TRACE(param_name);
    ast_t* t = type_of(param_name);
    ASSERT_NE((void*)NULL, t);
    deferred_reification_t* dr = lookup_try(&opt, t, t,
      stringtab(opt.strtab, "f"), true);
    ASSERT_NE((void*)NULL, dr);
    ast_t* m = deferred_reify_method_def(dr, dr->ast, &opt);
    EXPECT_NE((void*)NULL, m);

    if(m != NULL)
    {
      ast_t* n_def = ast_child(ast_childidx(m, 2));
      ast_t* ret = ast_childidx(m, 4);
      ast_t* ref = NULL;
      EXPECT_NE((void*)NULL, n_def);
      EXPECT_NE((void*)NULL, ret);

      if(ret != NULL)
      {
        EXPECT_EQ(TK_UNIONTYPE, ast_id(ret));

        if(ast_id(ret) == TK_UNIONTYPE)
        {
          for(ast_t* c = ast_child(ret); c != NULL; c = ast_sibling(c))
          {
            if(ast_id(c) == TK_TYPEPARAMREF)
            {
              ref = c;
              break;
            }
          }
        }
      }

      EXPECT_NE((void*)NULL, ref);

      if((n_def != NULL) && (ref != NULL))
      {
        EXPECT_EQ(expected_eph, typeparam_declared_can_be_ephemeral(n_def));
        EXPECT_EQ(expected_cap, typeparam_declared_cap(ref));
        EXPECT_EQ(expected_capset, typeparam_capset(n_def));
        EXPECT_EQ(expected_permitted, kept_permitted_caps(ref, TK_CAP_ANY_STAR,
          true));
      }

      ast_free_unattached(m);
    }

    deferred_reify_free(dr);
  };

  check_reified_tp("tx", true, TK_CAP_ANY_STAR, CAPSET_ANY_STAR,
    CAPSET_ANY_STAR);
  check_reified_tp("tr", false, TK_CAP_READ, CAPSET_READ, CAPSET_READ);
}

// The covered specialization is dropped only when non-ephemeral iso/trn is
// excluded from N's possible capabilities.
TEST_F(CapStarConstraintTest, ExactEphemeralGuardCoversSubstitutedParam)
{
  const char* src =
    "class C\n"
    "class Box[X: Any #any*, Y: Any #any]\n"
    "trait LIso[B: C #any*, P: C #read, M: Any #any*]\n"
    "  fun f[N: B](): U8 => 0\n"
    "  fun f[N: B](): U8\n"
    "    iftype M <: (Box[C iso^, C ref] val | Box[C iso^, C val] val |\n"
    "      Box[C iso^, C box] val)\n"
    "  =>\n"
    "    1\n"
    "  fun f[N: B](): U8 iftype M <: Box[N, P] val => 2\n"
    "trait LTrn[B: C #any*, P: C #read, M: Any #any*]\n"
    "  fun f[N: B](): U8 => 0\n"
    "  fun f[N: B](): U8\n"
    "    iftype M <: (Box[C trn^, C ref] val | Box[C trn^, C val] val |\n"
    "      Box[C trn^, C box] val)\n"
    "  =>\n"
    "    1\n"
    "  fun f[N: B](): U8 iftype M <: Box[N, P] val => 2\n"
    "class KIso[P: C #read, M: Any #any*] is LIso[C iso^, P, M]\n"
    "class KTrn[P: C #read, M: Any #any*] is LTrn[C trn^, P, M]\n"
    "class KNonEph[P: C #read, M: Any #any*] is LIso[C iso, P, M]\n"
    "class KTrnNonEph[P: C #read, M: Any #any*] is LTrn[C trn, P, M]\n"
    "primitive Use\n"
    "  fun refs(i: KIso[C ref, Box[C iso^, C ref] val],\n"
    "    t: KTrn[C ref, Box[C trn^, C ref] val],\n"
    "    n: KNonEph[C ref, Box[C iso, C ref] val],\n"
    "    nt: KTrnNonEph[C ref, Box[C trn, C ref] val]) => None\n";

  DO(test_compile(src, "verify"));

  auto check_count = [&](const char* param_name, size_t expected) {
    SCOPED_TRACE(param_name);
    ast_t* t = type_of(param_name);
    ASSERT_NE((void*)NULL, t);
    ast_t* def = (ast_t*)ast_data(t);
    ASSERT_NE((void*)NULL, def);
    ast_t* group = ast_get(def, stringtab(opt.strtab, "f"));
    ASSERT_NE((void*)NULL, group);
    ASSERT_EQ(TK_METHODGROUP, ast_id(group));
    ASSERT_EQ(expected, ast_childcount(group));
  };

  check_count("i", 2u);
  check_count("t", 2u);
  check_count("n", 3u);
  check_count("nt", 3u);
}

TEST_F(CapStarConstraintTest, GuardPreservesEphemeralWhenAllowed)
{
  const char* src =
    "class C\n"
    "class Box[X: Any #any*]\n"
    "class K1[N: C #any*, M]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8\n"
    "    iftype M <: (Box[C iso] val | Box[C val] val | Box[C tag] val)\n"
    "  =>\n"
    "    1\n"
    "  fun f(): U8 iftype N <: C #send* and M <: Box[N] val => 2\n"
    "class K2[N: C #any*, M]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype M <: Box[C iso] val => 1\n"
    "  fun f(): U8 iftype N <: C iso^ and M <: Box[N] val => 2\n"
    "class K3[N: C #send*, P: C #any*, M]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8\n"
    "    iftype M <: (Box[C iso] val | Box[C val] val | Box[C tag] val)\n"
    "  =>\n"
    "    1\n"
    "  fun f(): U8 iftype P <: N and M <: Box[N] val => 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    K1[C iso^, Box[C iso^] val].f()\n"
    "    K2[C iso^, Box[C iso^] val].f()\n"
    "    K3[C iso^, C iso^, Box[C iso^] val].f()\n";

  DO(test_compile(src, "ir"));
}

TEST_F(CapStarConstraintTest, NonEphemeralConstraintsShadowUnionGuard)
{
  struct
  {
    const char* name;
    const char* src;
  } const cases[] = {
    {"NonEphemeralGuard",
      "class C\n"
      "class Box[X: Any #any*]\n"
      "class K[N: C #any*, M]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8\n"
      "    iftype M <: (Box[C iso] val | Box[C val] val | Box[C tag] val)\n"
      "  =>\n"
      "    1\n"
      "  fun f(): U8 iftype N <: C #send and M <: Box[N] val => 2\n"},
    {"MixedStarIntersection",
      "class C\n"
      "class Box[X: Any #any*]\n"
      "class K[N: (C #send* & C #send), M]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8\n"
      "    iftype M <: (Box[C iso] val | Box[C val] val | Box[C tag] val)\n"
      "  =>\n"
      "    1\n"
      "  fun f(): U8 iftype M <: Box[N] val => 2\n"},
    {"JoinedUnconstrainedTypeParam",
      "class C\n"
      "class Box[X: Any #any*]\n"
      "class K[N: C #send*, P, M]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8\n"
      "    iftype M <: (Box[C iso] val | Box[C val] val | Box[C tag] val)\n"
      "  =>\n"
      "    1\n"
      "  fun f(): U8 iftype P <: N and M <: Box[N] val => 2\n"}
  };
  const char* shadow_err[] = {
    "specialization is unreachable because a previous guard matches all the "
    "same types",
    NULL
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_expected_errors(c.src, "verify", shadow_err));
  }
}

TEST_F(CapStarConstraintTest, CyclicArrowConstraintDoesNotCrash)
{
  const char* src =
    "class C\n"
    "type View[L, R] is L->R\n"
    "class K[P: C #any*, N: (Any #any* & M), M: View[P, N]]\n";
  const char* err[] = {
    "type parameter 'N' has a cyclic capability or modifier constraint",
    "type parameter 'M' has a cyclic capability or modifier constraint",
    "type parameter 'N' can't appear directly in its own constraint",
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints",
    NULL
  };

  DO(test_expected_errors(src, "verify", err));

  TearDown();
  SetUp();
  const char* ctx_src =
    "class C\n"
    "type View[L, R] is L->R\n"
    "class K[P: C #any*, N: (Any #any* & M), M: View[P, (C ref, N)]]\n";
  const char* ctx_err[] = {
    "type parameter 'N' has a cyclic capability or modifier constraint",
    "type parameter 'M' has a cyclic capability or modifier constraint",
    "type parameter 'N' can't appear directly in its own constraint",
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints",
    NULL
  };

  DO(test_expected_errors(ctx_src, "verify", ctx_err));

  TearDown();
  SetUp();
  const char* outer_ctx_src =
    "class C\n"
    "type View[L, R] is L->R\n"
    "class K[P: C #any*, Q: View[P, (C ref, M)], M: View[P, (C ref, M)]]\n";
  const char* outer_ctx_err[] = {
    "type parameter 'M' has a cyclic capability or modifier constraint",
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints",
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints",
    NULL
  };

  DO(test_expected_errors(outer_ctx_src, "verify", outer_ctx_err));

  TearDown();
  SetUp();
  const char* mutual_cycle_src =
    "class C\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "class K[A: Any #any*, B: Any #any*]\n"
    "  fun f() =>\n"
    "    iftype A <: C ref then\n"
    "      object\n"
    "        fun m[W: View[B, X], X: View[B, Y], Y: View[B, (X | A)]]() =>\n"
    "          None\n"
    "        fun m[W: View[B, X], X: View[B, Y], Y: View[B, (X | A)]]()\n"
    "          iftype W! <: C iso => None\n"
    "      end\n"
    "    end\n";
  const char* mutual_cycle_err[] = {
    "type parameter 'X' has a cyclic capability or modifier constraint",
    "type parameter 'Y' has a cyclic capability or modifier constraint",
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints",
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints",
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints",
    "type parameter 'X' has a cyclic capability or modifier constraint",
    "type parameter 'Y' has a cyclic capability or modifier constraint",
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints",
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints",
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints",
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints",
    NULL
  };

  DO(test_expected_errors(mutual_cycle_src, "verify", mutual_cycle_err));

  TearDown();
  SetUp();
  const char* conv_rhs_src =
    "class C\n"
    "trait Inner[P: C #any*, A: Any #any*, X: Any #any*]\n"
    "  fun f() =>\n"
    "    iftype A <: X then\n"
    "      let x: (A! | None) = None\n"
    "    end\n"
    "class Outer[P: C #any*, A: Any #any*]\n"
    "  fun make() => None\n"
    "  fun make() iftype P <: (C iso^ | C ref) =>\n"
    "    let o = object is Inner[P, A, P->(C ref, A ref)] end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Outer[C iso^, C iso^].make()\n";

  DO(test_compile(conv_rhs_src, "ir"));
}

TEST_F(CapStarConstraintTest, UnmetConstraintForbidsEphemeralityForms)
{
  const char* ok_src =
    "class C\n"
    "trait T1\n"
    "trait T2\n"
    "type UnmetAlias[U: Any #any*, V: Any #any*] is (U & V)\n"
    "trait TopAliasTrait[U: C #any*, V: C #any*]\n"
    "  fun f[N: UnmetAlias[U, V]](x: N!) => None\n"
    "trait TopUnionTrait[U: C #any*, V: C #any*, W: C #any*]\n"
    "  fun f[N: ((U & V) | (U & W))](x: N!) => None\n"
    "class KTopAlias is TopAliasTrait[C iso^, C val]\n"
    "class KTopUnion is TopUnionTrait[C iso^, C val, C ref]\n"
    "primitive UseTop\n"
    "  fun refs(ta: KTopAlias, tu: KTopUnion) => None\n"
    "trait SubNonEph[B: C #any*, U: T1 #any, V: T2 #any,\n"
    "  W: T1 #any, Z: T2 #any]\n"
    "  fun f[N: B]() =>\n"
    "    iftype B <: C iso^ then\n"
    "      iftype N <: (U & V) then\n"
    "        let a: (N | None) = None\n"
    "      end\n"
    "      iftype N <: ((U & V) | (W & Z)) then\n"
    "        let b: (N | None) = None\n"
    "      end\n"
    "      iftype N <: UnmetAlias[U, V] then\n"
    "        let c: (N | None) = None\n"
    "      end\n"
    "      iftype N <: (UnmetAlias[U, V] | UnmetAlias[U, V]) then\n"
    "        let d: (N | None) = None\n"
    "      end\n"
    "    end\n"
    "class K[B: C #any*] is\n"
    "  SubNonEph[B, T1 val, T2 ref, T1 box, T2 tag]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    K[C iso^].f[C iso^]()\n";

  DO(test_compile(ok_src, "ir"));

  auto check_no_eph = [&](const char* local) {
    SCOPED_TRACE(local);
    ast_t* t = type_of(local);
    ASSERT_NE((void*)NULL, t);
    ast_t* def = (ast_t*)ast_data(t);
    ASSERT_NE((void*)NULL, def);
    ast_t* f = ast_get(def, stringtab(opt.strtab, "f"));
    ASSERT_NE((void*)NULL, f);
    ast_t* n_def = ast_child(ast_childidx(f, 2));
    ASSERT_NE((void*)NULL, n_def);
    capset_t cs = typeparam_capset(n_def);
    EXPECT_EQ(CAPSET_ANY, cs);
  };

  check_no_eph("ta");
  check_no_eph("tu");

  const char* eph_cases[] = {
    "class C\n"
    "trait T1\n"
    "trait T2\n"
    "trait Sub[B: C #any*, U: Any #any*, V: Any #any*]\n"
    "  fun f[N: B]() =>\n"
    "    iftype B <: C iso^ then\n"
    "      iftype N <: (U & V) then\n"
    "        let a: (N | None) = None\n"
    "      end\n"
    "    end\n"
    "class K[B: C #any*] is Sub[B, T1 iso^, T2 trn^]\n",
    "class C\n"
    "trait T1\n"
    "trait T2\n"
    "trait Sub[B: C #any*, U: Any #any*, V: Any #any*,\n"
    "  W: Any #any*, Z: Any #any*]\n"
    "  fun f[N: B]() =>\n"
    "    iftype B <: C iso^ then\n"
    "      iftype N <: ((U & V) | (W & Z)) then\n"
    "        let a: (N | None) = None\n"
    "      end\n"
    "    end\n"
    "class K[B: C #any*] is Sub[B, T1 iso^, T2 trn^, T1 val, T2 ref]\n",
    "class C\n"
    "trait T1\n"
    "trait T2\n"
    "type UnmetAlias[U: Any #any*, V: Any #any*] is (U & V)\n"
    "trait Sub[B: C #any*, U: Any #any*, V: Any #any*]\n"
    "  fun f[N: B]() =>\n"
    "    iftype B <: C iso^ then\n"
    "      iftype N <: UnmetAlias[U, V] then\n"
    "        let a: (N | None) = None\n"
    "      end\n"
    "    end\n"
    "class K[B: C #any*] is Sub[B, T1 iso^, T2 trn^]\n"
  };

  for(size_t i = 0; i < (sizeof(eph_cases) / sizeof(eph_cases[0])); i++)
  {
    SCOPED_TRACE(i);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(eph_cases[i], "verify",
      "Invalid type for field of assignment: (N #send* | None val)",
      "N has the capability #send*, so it can be ephemeral. Use N! in place "
      "of N"));
  }

  TearDown();
  SetUp();
  const char* mod_eph_src =
    "class C\n"
    "class K[B: C #any*]\n"
    "  fun f[M: B, N: M]() => None\n"
    "  fun f[M: B, N: M]()\n"
    "    iftype B <: C iso^ and M! <: C iso and N <: C trn^\n"
    "  =>\n"
    "    let a: (N | None) = None\n";

  DO(test_expected_error_with_frame(mod_eph_src, "verify",
    "Invalid type for field of assignment: (N #any* | None val)",
    "N has the capability #any*, so it can be ephemeral. Use N! in place "
    "of N"));

  TearDown();
  SetUp();
  const char* unfinished_mod_src =
    "class C\n"
    "class K[B: C #any*]\n"
    "  fun f[M: B]() =>\n"
    "    iftype B <: C iso^ then\n"
    "      iftype M! <: C iso then\n"
    "        let sat: (M! | None) = None\n"
    "      end\n"
    "      iftype M <: C trn^ then\n"
    "        iftype M! <: C iso then\n"
    "          let a: (M! | None) = None\n"
    "        end\n"
    "      end\n"
    "    end\n";

  DO(test_compile(unfinished_mod_src, "name"));

  ast_t* sat_type = type_of("sat");
  ASSERT_NE((void*)NULL, sat_type);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(sat_type));
  ast_t* sat_ref = ast_child(sat_type);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(sat_ref));
  ast_t* sat_def = (ast_t*)ast_data(sat_ref);
  ASSERT_NE((void*)NULL, sat_def);
  ASSERT_TRUE(ast_checkflag(ast_childidx(sat_def, 1),
    AST_FLAG_MODIFIED_SUBJECT));
  EXPECT_EQ(CAPSET_ISO_EPH, kept_permitted_caps(sat_ref, TK_CAP_ANY_STAR,
    true));
  EXPECT_EQ(CAPSET_ISO_EPH, typeparam_canon_or_permitted_capset(sat_def,
    false));

  ast_t* a_type = type_of("a");
  ASSERT_NE((void*)NULL, a_type);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(a_type));
  ast_t* m_ref = ast_child(a_type);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(m_ref));
  ast_t* m_def = (ast_t*)ast_data(m_ref);
  ASSERT_NE((void*)NULL, m_def);
  ASSERT_TRUE(ast_checkflag(ast_childidx(m_def, 1), AST_FLAG_MODIFIED_SUBJECT));
  EXPECT_EQ(CAPSET_NONE, kept_permitted_caps(m_ref, TK_CAP_ANY_STAR, true));
  EXPECT_EQ(CAPSET_NONE, typeparam_canon_or_permitted_capset(m_def, false));
  EXPECT_EQ(CAPSET_ISO_EPH, typeparam_capset(m_def));
}

TEST_F(CapStarConstraintTest, PermittedCapsAcrossChainsIntersectionsAndArrows)
{
  const char* src =
    "class C\n"
    "  fun ref mut_me(other: C box) => None\n"
    "trait TIso[B: C #any*]\n"
    "  fun ret[N: B](x: N!): (N | None) => None\n"
    "  fun ret[N: B](x: N!): (N | None) iftype B <: C iso^ => consume x\n"
    "  fun cast_eph[N: B](x: (N! | None)): (N^ | None) => None\n"
    "  fun cast_eph[N: B](x: (N! | None)): (N^ | None) iftype B <: C iso^ =>\n"
    "    try (consume x) as N^ else None end\n"
    "  fun match_eph[N: B](x: (N! | None)): (N | None) => None\n"
    "  fun match_eph[N: B](x: (N! | None)): (N | None) iftype B <: C iso^ =>\n"
    "    match consume x\n"
    "    | let y: N! => consume y\n"
    "    else None\n"
    "    end\n"
    "trait TTrn[B: C #any*]\n"
    "  fun call_mut[N: B](x: N!, other: C box) => None\n"
    "  fun call_mut[N: B](x: N!, other: C box) iftype B <: C trn^ =>\n"
    "    (consume x).mut_me(other)\n"
    "  fun call_mut_bare[N: B](p: {(): N} val, other: C box) => None\n"
    "  fun call_mut_bare[N: B](p: {(): N} val, other: C box)\n"
    "    iftype B <: C trn^\n"
    "  =>\n"
    "    p().mut_me(other)\n"
    "  fun ret[N: B](x: N!): (N | None) => None\n"
    "  fun ret[N: B](x: N!): (N | None) iftype B <: C trn^ => consume x\n"
    "  fun cast_eph[N: B](x: (N! | None)): (N^ | None) => None\n"
    "  fun cast_eph[N: B](x: (N! | None)): (N^ | None) iftype B <: C trn^ =>\n"
    "    try (consume x) as N^ else None end\n"
    "trait TUnconstrained[B]\n"
    "  fun id[N: B](x: N): N => x\n"
    "class KIsoChain[A: C iso] is TIso[A^]\n"
    "class KTrnChain[A: C trn] is TTrn[A^]\n"
    "class KUnconstrained[A] is TUnconstrained[A!]\n"
    "class KUnconstrainedBang[A, N: C #any*]\n"
    "  fun ret(x: N!): (N | None) =>\n"
    "    iftype N <: (A! | C iso^) then consume x else None end\n"
    "  fun cast_eph(x: (N! | None)): (N^ | None) =>\n"
    "    iftype N <: (A! | C iso^) then\n"
    "      try (consume x) as N^ else None end\n"
    "    else None end\n"
    "class KBareMatch[B: C #any*]\n"
    "  fun bare_eph[N: B](p: {(): (N | None)} val): (N | None) => None\n"
    "  fun bare_eph[N: B](p: {(): (N | None)} val): (N | None)\n"
    "    iftype B <: C iso^\n"
    "  =>\n"
    "    match p()\n"
    "    | let y: N! => consume y\n"
    "    else None\n"
    "    end\n"
    "  fun bare_mixed[N: B](p: {(): (N | None)} val): (N! | None) => None\n"
    "  fun bare_mixed[N: B](p: {(): (N | None)} val): (N! | None)\n"
    "    iftype B <: (C iso^ | C trn)\n"
    "  =>\n"
    "    match p()\n"
    "    | let y: N! => consume y\n"
    "    else None\n"
    "    end\n"
    "class KDeadBranchMatch[A: Any #any*]\n"
    "  fun make[B: Any #any*](): (B^ | None) => None\n"
    "  fun conv_dead(): (C iso | None) =>\n"
    "    iftype A <: C iso^ then\n"
    "      iftype A <: C trn^ then\n"
    "        let z: (A iso | None) = None\n"
    "        match consume z\n"
    "        | let y: C iso => consume y\n"
    "        else None\n"
    "        end\n"
    "      else None end\n"
    "    else None end\n"
    "  fun consumed_dead(): (A^ | None) =>\n"
    "    iftype A <: C iso^ then\n"
    "      iftype A <: C trn^ then\n"
    "        try make[A]() as A^ else None end\n"
    "      else None end\n"
    "    else None end\n"
    "class KIsoSub is TIso[C iso^]\n"
    "class KIsect[B: C #any*]\n"
    "  fun cast_eph[N: (B & C #any*)](x: (N! | None)): (N^ | None) => None\n"
    "  fun cast_eph[N: (B & C #any*)](x: (N! | None)): (N^ | None)\n"
    "    iftype B <: C iso^\n"
    "  =>\n"
    "    try (consume x) as N^ else None end\n"
    "  fun ret[N: (B & C #any*)](x: N!): (N | None) => None\n"
    "  fun ret[N: (B & C #any*)](x: N!): (N | None) iftype B <: C iso^ =>\n"
    "    consume x\n"
    "class KArrow[P: C #any*]\n"
    "  fun make() => None\n"
    "  fun make() iftype P <: C iso^ =>\n"
    "    let a = object is TIso[P->C ref] end\n"
    "    a.ret[C iso^](recover iso C end)\n"
    "    a.cast_eph[C iso^](recover iso C end)\n"
    "    a.match_eph[C iso^](recover iso C end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ki: KIsoChain[C iso] ref = KIsoChain[C iso]\n"
    "    ki.ret[C iso^](recover iso C end)\n"
    "    ki.cast_eph[C iso^](recover iso C end)\n"
    "    ki.match_eph[C iso^](recover iso C end)\n"
    "    let kt: KTrnChain[C trn] ref = KTrnChain[C trn]\n"
    "    kt.call_mut[C trn^](recover trn C end, C)\n"
    "    kt.call_mut_bare[C trn^]({(): C trn^ => recover trn C end}, C)\n"
    "    kt.ret[C trn^](recover trn C end)\n"
    "    kt.cast_eph[C trn^](recover trn C end)\n"
    "    let ku: KUnconstrained[C iso] ref = KUnconstrained[C iso]\n"
    "    ku.id[C tag](recover iso C end)\n"
    "    KUnconstrainedBang[C iso, C iso^].ret(recover iso C end)\n"
    "    KUnconstrainedBang[C iso, C iso^].cast_eph(recover iso C end)\n"
    "    KBareMatch[C iso^].bare_eph[C iso^]({(): (C iso^ | None) => None})\n"
    "    KBareMatch[C trn].bare_mixed[C trn]({(): (C trn | None) => None})\n"
    "    KDeadBranchMatch[C iso^].conv_dead()\n"
    "    KDeadBranchMatch[C iso^].consumed_dead()\n"
    "    KIsoSub.match_eph[C iso^](recover iso C end)\n"
    "    KIsect[C iso^].cast_eph[C iso^](recover iso C end)\n"
    "    KIsect[C iso^].ret[C iso^](recover iso C end)\n"
    "    KArrow[C iso^].make()\n";

  DO(test_compile(src, "ir"));

  ast_t* ku_type = type_of("ku");
  ASSERT_NE((void*)NULL, ku_type);
  ast_t* ku_def = (ast_t*)ast_data(ku_type);
  ASSERT_NE((void*)NULL, ku_def);
  ast_t* ku_id = ast_get(ku_def, stringtab(opt.strtab, "id"));
  ASSERT_NE((void*)NULL, ku_id);
  ast_t* ku_ref = ast_childidx(ast_child(ast_childidx(ku_id, 3)), 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ku_ref));
  EXPECT_EQ(CAPSET_ALIAS, kept_permitted_caps(ku_ref, TK_CAP_ANY, false));

  TearDown();
  SetUp();
  const char* unconsumed_src =
    "class C\n"
    "trait TIso[B: C #any*]\n"
    "  fun bad[N: B](x: (N! | None)): (N | None) => None\n"
    "  fun bad[N: B](x: (N! | None)): (N | None) iftype B <: C iso^ =>\n"
    "    match x\n"
    "    | let y: N! => consume y\n"
    "    else None\n"
    "    end\n"
    "class KIsoSub is TIso[C iso^]\n";
  const char* eph_err[] = {
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone",
    NULL
  };

  DO(test_expected_errors(unconsumed_src, "verify", eph_err));

  TearDown();
  SetUp();
  const char* unsat_unconsumed_src =
    "class C\n"
    "class K[A: Any #any*]\n"
    "  fun f(x: (A! | None)) =>\n"
    "    iftype A <: C iso^ then\n"
    "      iftype A <: C trn^ then\n"
    "        match x\n"
    "        | let y: A! => None\n"
    "        else None\n"
    "        end\n"
    "      end\n"
    "    end\n";

  DO(test_expected_errors(unsat_unconsumed_src, "verify", eph_err));
}

TEST_F(CapStarConstraintTest, ViewedStarReceiverUsesViewpointForAutorecover)
{
  const char* ok_src =
    "class C\n"
    "  fun ref set_val(v: C val) => None\n"
    "primitive P\n"
    "  fun f[A: C #any*](x: iso->A!, v: C val) =>\n"
    "    iftype A <: (C ref | C trn^) then\n"
    "      x.set_val(v)\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C ref](recover iso C end, recover val C end)\n"
    "    P.f[C trn^](recover iso C end, recover val C end)\n";

  DO(test_compile(ok_src, "ir"));

  TearDown();
  SetUp();
  const char* bad_src =
    "class C\n"
    "  fun ref set_box(b: C box) => None\n"
    "primitive P\n"
    "  fun f[A: C #any*](x: iso->A!, b: C box) =>\n"
    "    iftype A <: (C ref | C trn^) then\n"
    "      x.set_box(b)\n"
    "    end\n";

  DO(test_expected_error_with_frame(bad_src, "verify",
    "receiver type is not a subtype of target type",
    "this would be possible if the arguments and return value were all "
    "sendable"));
}

TEST_F(CapStarConstraintTest, ExplicitNonStarCapOnSubstitutedEphemeral)
{
  const char* ok_src =
    "class C\n"
    "trait L[B: C #any*]\n"
    "  fun id_iso[N: B](x: N iso): N iso => consume x\n"
    "  fun id_trn[N: B](x: N trn): N trn => consume x\n"
    "class KIso is L[C iso^]\n"
    "class KTrn is L[C trn^]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    KIso.id_iso[C iso^](recover iso C end)\n"
    "    KTrn.id_trn[C trn^](recover trn C end)\n";

  DO(test_compile(ok_src, "ir"));

  TearDown();
  SetUp();
  const char* bad_src =
    "class C\n"
    "class K[B: C #any*]\n"
    "  fun bad_iso[N: B](p: {(): N iso} val): (N iso^ | None) =>\n"
    "    iftype B <: C iso^ then p() else None end\n"
    "  fun bad_trn[N: B](p: {(): N trn} val): (N trn^ | None) =>\n"
    "    iftype B <: C trn^ then p() else None end\n"
    "  fun bad_match[N: B](p: {(): (N | None)} val): (N iso^ | None) =>\n"
    "    iftype N <: C val then\n"
    "      match p()\n"
    "      | let y: N iso => consume y\n"
    "      else None\n"
    "      end\n"
    "    else None end\n";
  const char* err[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone",
    NULL
  };

  DO(test_expected_errors(bad_src, "verify", err));
}


TEST_F(CapStarConstraintTest, EphemeralFieldDeclarationWithoutAssignment)
{
  const char* entity_kinds[] = {"class", "struct"};
  const char* field_kinds[] = {"var", "let"};
  const char* bad_types[] = {
    "C iso^",
    "C trn^",
    "T",
    "(C iso^, U8)",
    "(C iso^ | None)",
  };

  for(const char* entity : entity_kinds)
  {
    for(const char* field : field_kinds)
    {
      for(const char* type : bad_types)
      {
        std::string src = std::string(
          "class C\n") +
          entity + " K[T: Any #any*]\n  " +
          field + " x: " + type + "\n"
          "  new create() ? => error\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        const char* errs[] = {"illegal type for field", NULL};
        DO(test_expected_errors(src.c_str(), "verify", errs));
      }
    }
  }

  const char* embed_types[] = {"C iso^", "C trn^", "CEph"};
  for(const char* entity : entity_kinds)
  {
    for(const char* type : embed_types)
    {
      std::string src = std::string(
        "class C\n"
        "type CEph is C iso^\n") +
        entity + " K\n"
        "  embed x: " + type + "\n"
        "  new create() ? => error\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      const char* errs[] = {"illegal type for field", NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }

  const char* actor_types[] = {"C iso^", "T"};
  for(const char* field : field_kinds)
  {
    for(const char* type : actor_types)
    {
      std::string src = std::string(
        "class C\n"
        "actor A[T: Any #any*]\n  ") +
        field + " x: " + type + "\n"
        "  new create() => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      const char* errs[] = {
        "field left undefined in constructor",
        "illegal type for field",
        NULL
      };
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }

  {
    const char* actor_embed =
      "class C\n"
      "actor A\n"
      "  embed x: C iso^\n"
      "  new create() => None\n";
    TearDown();
    SetUp();
    const char* errs[] = {
      "field left undefined in constructor",
      "illegal type for field",
      NULL
    };
    DO(test_expected_errors(actor_embed, "verify", errs));
  }

  {
    const char* no_ctor =
      "class C\n"
      "class K\n"
      "  var x: C iso^\n"
      "  fun create() => None\n";
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for field", NULL};
    DO(test_expected_errors(no_ctor, "verify", errs));
  }

  {
    const char* frame_src =
      "class K[T: Any #any*]\n"
      "  var x: T\n"
      "  new create() ? => error\n";
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for field", NULL};
    const char* note =
      "T has the capability #any*, so it can be ephemeral. Use T! in place of "
      "T";
    const char* frame[] = {note, NULL};
    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(frame_src, "verify", errs, frames));
    DO(check_error_at(0, 2, 10));
    DO(check_nth_info(0, 0, note, 2, 10));
  }

  {
    const char* eph_src =
      "class K[A: Any #any]\n"
      "  var x: A^\n"
      "  new create() ? => error\n";
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for field", NULL};
    const char* note =
      "the type, or an element of it, is iso^ or trn^ for some type arguments "
      "or receiver, and a field can't have such a type. If it has a ^, remove "
      "that";
    const char* frame[] = {note, NULL};
    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(eph_src, "verify", errs, frames));
    DO(check_error_at(0, 2, 10));
    DO(check_nth_info(0, 0, note, 2, 10));
  }

  {
    const char* vp_src =
      "class C\n"
      "class K[T: C iso, A: Any #read]\n"
      "  var x: T^->A\n"
      "  new create() ? => error\n";
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for field", NULL};
    const char* note =
      "T iso ^->A #read can be iso^ or trn^ for some type arguments and val "
      "for others. A binding can't have a type that can be iso^ or trn^. The "
      "type val->A fits the value for every type argument";
    const char* frame[] = {note, NULL};
    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(vp_src, "verify", errs, frames));
    DO(check_error_at(0, 3, 10));
    DO(check_nth_info(0, 0, note, 3, 10));
  }

  const char* ok_src =
    "class C\n"
    "class Valid[T: Any #any*]\n"
    "  var a: (C iso^ | C val)\n"
    "  let b: T!\n"
    "  embed c: C iso\n"
    "  new create() ? => error\n";
  TearDown();
  SetUp();
  DO(test_compile(ok_src, "verify"));
}


TEST_F(CapStarConstraintTest, EphemeralLocalDeclarationWithoutAssignment)
{
  const char* bad_until_cases[] = {
    "class C\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    repeat return until var x: C iso^; true end\n",

    "class C\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    repeat return until var x: (C iso^, U8); true end\n",

    "class C\n"
    "primitive P\n"
    "  fun f[A: Any #any*]() =>\n"
    "    repeat return until var x: A; true end\n",

    "class C\n"
    "primitive P\n"
    "  fun f[A: U8]() =>\n"
    "    repeat return until\n"
    "      iftype A <: String then\n"
    "        var x: C iso^\n"
    "      end\n"
    "      true\n"
    "    end\n",

    "class K[A: Any #any*]\n"
    "  fun box f() =>\n"
    "    repeat return until var x: this->A; true end\n",
  };

  for(const char* src : bad_until_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for local", NULL};
    DO(test_expected_errors(src, "verify", errs));
  }

  {
    const char* frame_src =
      "primitive P\n"
      "  fun f[A: Any #any*]() =>\n"
      "    repeat return until var x: A; true end\n";
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for local", NULL};
    const char* note =
      "A has the capability #any*, so it can be ephemeral. Use A! in place of "
      "A";
    const char* frame[] = {note, NULL};
    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(frame_src, "verify", errs, frames));
    DO(check_error_at(0, 3, 32));
    DO(check_nth_info(0, 0, note, 3, 32));
  }

  {
    const char* eph_src =
      "primitive P\n"
      "  fun f[A: Any #any]() =>\n"
      "    repeat return until var x: A^; true end\n";
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for local", NULL};
    const char* note =
      "the type, or an element of it, is iso^ or trn^ for some type arguments "
      "or receiver, and a local can't have such a type. If it has a ^, remove "
      "that";
    const char* frame[] = {note, NULL};
    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(eph_src, "verify", errs, frames));
    DO(check_error_at(0, 3, 32));
    DO(check_nth_info(0, 0, note, 3, 32));
  }

  {
    const char* vp_src =
      "class C\n"
      "primitive P\n"
      "  fun f[T: C iso, A: Any #read]() =>\n"
      "    repeat return until var x: T^->A; true end\n";
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for local", NULL};
    const char* note =
      "T iso ^->A #read can be iso^ or trn^ for some type arguments and val "
      "for others. A binding can't have a type that can be iso^ or trn^. The "
      "type val->A fits the value for every type argument";
    const char* frame[] = {note, NULL};
    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(vp_src, "verify", errs, frames));
    DO(check_error_at(0, 4, 32));
    DO(check_nth_info(0, 0, note, 4, 32));
  }

  const char* unassigned_local =
    "class C\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    var x: C iso^\n"
    "    None\n";
  TearDown();
  SetUp();
  const char* both_errs[] = {
    "Local variable x is not assigned a value in all code paths",
    "illegal type for local",
    NULL
  };
  DO(test_expected_errors(unassigned_local, "verify", both_errs));

  {
    const char* trait_src =
      "class C\n"
      "trait Tr\n"
      "  fun f() =>\n"
      "    repeat return until var x: C iso^; true end\n"
      "class Impl is Tr\n";
    TearDown();
    SetUp();
    const char* errs[] = {"illegal type for local", NULL};
    DO(test_expected_errors(trait_src, "verify", errs));
  }

  {
    const char* final_default_src =
      "actor Ping\n"
      "  be ping() => None\n"
      "primitive Helper\n"
      "  fun f[A: Any #any*](\n"
      "    x: U8 = iftype A <: Any #any then\n"
      "      repeat break (Ping.ping(); 1) until var y: A; true end\n"
      "    else\n"
      "      1\n"
      "    end)\n"
      "  => None\n"
      "class HasFinal[B: Any #any*]\n"
      "  fun _final() => Helper.f[B]()\n";
    TearDown();
    SetUp();
    const char* errs[] = {"_final cannot create actors or send messages", NULL};
    DO(test_expected_errors(final_default_src, "final", errs));
  }

  const char* ok_src =
    "class C\n"
    "primitive P\n"
    "  fun f[A: Any #any*]() =>\n"
    "    let fn = {()(_ = C) => None}\n"
    "    repeat return until\n"
    "      var a: (C iso^ | C val)\n"
    "      var b: A!\n"
    "      iftype A <: Any #any then\n"
    "        var c: A\n"
    "      end\n"
    "      true\n"
    "    end\n";
  TearDown();
  SetUp();
  DO(test_compile(ok_src, "verify"));
}
