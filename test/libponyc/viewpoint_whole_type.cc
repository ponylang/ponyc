#include <gtest/gtest.h>
#include <platform.h>
#include <ast/error.h>

#include "util.h"

#include <cstring>
#include <utility>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// Programs that depend on `!` and `^` applying to a viewpoint as a whole:
// aliasing, consuming, recovering and chaining a value of type L->R act on
// what L->R gives, never on R alone.
class ViewpointWholeTypeTest : public PassTest
{
protected:
  // Check that `src` fails at `pass` (expr by default) with exactly these
  // errors, in this order, each on the given line.
  void expect_errors_at(const char* src,
    std::vector<std::pair<size_t, const char*>> expected,
    const char* pass = "expr")
  {
    std::vector<const char*> messages;

    for(auto& e : expected)
      messages.push_back(e.second);

    messages.push_back(NULL);
    DO(test_expected_errors(src, pass, messages.data()));

    errormsg_t* e = errors_get_first(opt.check.errors);

    for(auto& x : expected)
    {
      ASSERT_NE((void*)NULL, e);
      EXPECT_EQ(x.first, e->line) << x.second;
      e = e->next;
    }
  }

  // How many frames of the first error contain `text`.
  size_t first_error_frames_with(const char* text)
  {
    errormsg_t* e = errors_get_first(opt.check.errors);
    size_t count = 0;

    if(e == NULL)
      return 0;

    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    {
      if(strstr(f->msg, text) != NULL)
        count++;
    }

    return count;
  }

  // Whether some frame of the first error contains `text`.
  bool first_error_frame_has(const char* text)
  {
    return first_error_frames_with(text) > 0;
  }
};

TEST_F(ViewpointWholeTypeTest, AliasOfIsoViewIsTagRejected)
{
  // A read through a live iso, bound without a written type, is the alias of
  // the whole viewpoint, (Cell[A] iso->A)!: a tag. It can't be mutated after
  // the iso is sent away (#8083).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "actor Other[A: Counter ref]\n"
    "  be take_cell(c: Cell[A] iso) => c.item.inc()\n"
    "primitive P\n"
    "  fun recv[A: Counter ref](c: Cell[A] iso, o: Other[A]) =>\n"
    "    let x = c.item\n"
    "    o.take_cell(consume c)\n"
    "    x.inc()";

  DO(expect_errors_at(src, {
    {13, "receiver type is not a subtype of target type"}}));
}

TEST_F(ViewpointWholeTypeTest, AliasOfTrnViewIsBoxRejected)
{
  // Through a live trn, the alias is a box, which can't be mutated after the
  // trn is frozen (#8083).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun freeze[A: Counter ref](c: Cell[A] trn): Cell[A] val =>\n"
    "    let x = c.item\n"
    "    let v: Cell[A] val = consume c\n"
    "    x.inc()\n"
    "    v";

  DO(expect_errors_at(src, {
    {11, "receiver type is not a subtype of target type"}}));
}

TEST_F(ViewpointWholeTypeTest, ViewArgumentForOwnedIsoViewpointRejected)
{
  // A parameter of type iso->A owns its value and takes only the consumed
  // viewpoint, an iso^. A view through a live iso isn't one (#8083).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "actor Other[A: Counter ref]\n"
    "  be take_item(y: iso->A) => y.inc()\n"
    "primitive P\n"
    "  fun arg[A: Counter ref](c: Cell[A] iso, o: Other[A]) =>\n"
    "    o.take_item(c.item)\n"
    "    c.item.inc()";

  DO(expect_errors_at(src, {
    {11, "argument not assignable to parameter"}}));
}

TEST_F(ViewpointWholeTypeTest, TrnTargetViewArgumentForOwnedIsoViewpointRejected)
{
  // The same through a live iso for a trn target (#8083).
  const char* src =
    "class Q\n"
    "class Cell[T: Q trn]\n"
    "  var item: T\n"
    "  new create(a: T) => item = consume a\n"
    "actor Other[T: Q trn]\n"
    "  be take_item(y: iso->T) => None\n"
    "primitive P\n"
    "  fun arg[T: Q trn](c: Cell[T] iso, o: Other[T]) =>\n"
    "    o.take_item(c.item)";

  DO(expect_errors_at(src, {
    {9, "argument not assignable to parameter"}}));
}

TEST_F(ViewpointWholeTypeTest, ViewPushedTwiceRejected)
{
  // Pushing a view into a container of iso->T twice would give two isos to one
  // object (#1952).
  const char* src =
    "class C\n"
    "class Box[T: C ref]\n"
    "  var f: T\n"
    "  new create(f': T) => f = f'\n"
    "class Sink[T]\n"
    "  fun ref push(x: T) => None\n"
    "primitive P\n"
    "  fun dup[T: C ref](b: Box[T] iso, s: Sink[iso->T] ref) =>\n"
    "    s.push(b.f)\n"
    "    s.push(b.f)";

  DO(expect_errors_at(src, {
    {9, "argument not assignable to parameter"},
    {10, "argument not assignable to parameter"}}));
}

TEST_F(ViewpointWholeTypeTest, ViewRecoveredToValRejected)
{
  // A view through a live iso can't be recovered to val: the iso still reaches
  // it (#1952).
  const char* src =
    "class C\n"
    "class Box[T: C ref]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "primitive P\n"
    "  fun steal_val[T: C ref](b: Box[T] iso): (Box[T] iso^, val->T) =>\n"
    "    let x = b.f\n"
    "    let v: val->T = recover val x end\n"
    "    (consume b, v)";

  DO(expect_errors_at(src, {
    {8, "can't recover to this capability"}}));
}

TEST_F(ViewpointWholeTypeTest, OwnedViewCopiedToOwnedBindingRejected)
{
  // A binding of type iso->T owns its value, so copying it into another such
  // binding would give two owners (#7866).
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun split[T: A #read](x: iso->T): (iso->T, iso->T) =>\n"
    "    let copy: iso->T = x\n"
    "    (consume x, consume copy)";

  DO(expect_errors_at(src, {
    {4, "right side must be a subtype of left side"}}));
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewTypeAliasSentRejected)
{
  // V[A]! is the alias of the whole viewpoint iso->A, a tag, not iso->(A!).
  // Consuming it gives no iso to send.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "type V[A: Counter ref] is iso->A\n"
    "actor O[A: Counter ref]\n"
    "  be take(x: V[A]) => None\n"
    "primitive P\n"
    "  fun f[A: Counter ref](y: V[A]!, o: O[A]) =>\n"
    "    o.take(consume y)";

  DO(expect_errors_at(src, {
    {12, "argument not assignable to parameter"}}));
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewTypeAliasMutatedRejected)
{
  // The alias V[A]! is a tag, so it can't be mutated.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "type V[A: Counter ref] is iso->A\n"
    "primitive P\n"
    "  fun f[A: Counter ref](y: V[A]!) =>\n"
    "    y.inc()";

  DO(expect_errors_at(src, {
    {7, "receiver type is not a subtype of target type"}}));
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewFieldReadThroughConsumedIsoRejected)
{
  // A field of type V[A]! read through a consumed iso stays the tag that the
  // alias is: the record on the field's type survives the read.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "type V[A] is iso->A\n"
    "class Cell[A: Counter ref]\n"
    "  var f: V[A]!\n"
    "  new create(a: V[A]!) => f = a\n"
    "primitive P\n"
    "  fun g[A: Counter ref](h: Cell[A] iso) =>\n"
    "    (consume h).f.inc()";

  DO(expect_errors_at(src, {
    {10, "receiver type is not a subtype of target type"}}));
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewNestedFieldReadRejected)
{
  // The same for a field of type T->V[A]!, read through a consumed iso: the
  // record on the nested viewpoint survives.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "type V[A] is iso->A\n"
    "class Box2[T: Any trn, A: Counter ref]\n"
    "  var g: T->V[A]!\n"
    "  new create(x: T->V[A]!) => g = x\n"
    "primitive P\n"
    "  fun h[T: Any trn, A: Counter ref](b: Box2[T, A] iso) =>\n"
    "    (consume b).g.inc()";

  DO(expect_errors_at(src, {
    {10, "receiver type is not a subtype of target type"}}));
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewTupleElementReadRejected)
{
  // A tuple field element of type W[A]! read through a consumed iso keeps its
  // record through the tuple downgrade: at A = iso it is a tag. Without the
  // record it would be a val.
  const char* src =
    "class X\n"
    "type W[A] is trn->A\n"
    "class Cell[A: Any #any]\n"
    "  var t: (W[A]!, X ref)\n"
    "  new create(t': (W[A]!, X ref)) => t = t'\n"
    "primitive P\n"
    "  fun g[A: Any #any](h: Cell[A] iso): val->A =>\n"
    "    (consume h).t._1";

  DO(expect_errors_at(src, {
    {8, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ReadThroughConsumedIsoCopiedRejected)
{
  // An untyped local bound to a read through a consumed iso is iso^->A
  // aliased, an iso for a trn A, as in concrete code. A copy of it is a tag,
  // not a val. The note names the copy as an alias of the local's type.
  const char* src =
    "class Q\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: Q trn](h: Cell[A] iso): (val->A, val->A) =>\n"
    "    let x = (consume h).item\n"
    "    let y = x\n"
    "    (x, y)";

  DO(expect_errors_at(src, {
    {9, "function body isn't the result type"}}));
  ASSERT_TRUE(first_error_frame_has(
    "((Cell[A trn] iso^->A trn)!)! is an "
    "alias of a value of type (Cell[A trn] "
    "iso^->A trn)!. Pony has no syntax"));
}

TEST_F(ViewpointWholeTypeTest, ReadThroughConsumedIsoPassedAsValRejected)
{
  // The same local passed where a val is needed.
  const char* src =
    "class Q\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "class Sink[T]\n"
    "  fun ref push(x: T) => None\n"
    "primitive P\n"
    "  fun g[A: Q trn](h: Cell[A] iso, out: Sink[val->A] ref) =>\n"
    "    let x = (consume h).item\n"
    "    out.push(x)";

  DO(expect_errors_at(src, {
    {10, "argument not assignable to parameter"}}));
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewTypeArgumentRejected)
{
  // Reifying B! with B = iso->A gives the alias of the whole viewpoint, a tag,
  // so a field of type B! holds no usable iso after the Cell is sent away.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "actor O[A: Counter ref]\n"
    "  be take(c: Cell[A] iso) => c.item.inc()\n"
    "class Holder[B: Any #any]\n"
    "  var keep: B!\n"
    "  new create(x: B!) => keep = x\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso, o: O[A]) =>\n"
    "    let h = Holder[iso->A](c.item)\n"
    "    o.take(consume c)\n"
    "    let k: iso->A! = h.keep\n"
    "    k.inc()";

  DO(expect_errors_at(src, {
    {16, "right side must be a subtype of left side"}}));
}

TEST_F(ViewpointWholeTypeTest, MatchOfAliasOfConsumedReadRejected)
{
  // Matching the alias of a read through a consumed iso can't capture an
  // iso->A: the capture check applies the record to each capability.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "actor Other[A: Counter ref]\n"
    "  be take_item(y: iso->A) => y.inc()\n"
    "primitive P\n"
    "  fun f[A: Counter ref](h: Cell[A] iso, o: Other[A]) =>\n"
    "    let x = (consume h).item\n"
    "    match x\n"
    "    | let y: iso->A => o.take_item(consume y)\n"
    "    end";

  DO(expect_errors_at(src, {
    {13, "this capture is unsound: the capture type can grant capabilities that require an ephemeral match operand"}}));
}

TEST_F(ViewpointWholeTypeTest, MatchOfNestedAliasAsRefRejected)
{
  // The alias of a read two fields deep through a consumed iso can be an iso
  // or a val, so a match can't capture it as a ref.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "class Outer[A: Counter ref, C: Cell[A] #read]\n"
    "  var c: C\n"
    "  new create(c': C) => c = c'\n"
    "primitive P\n"
    "  fun f[A: Counter ref, C: Cell[A] #read](o: Outer[A, C] iso) =>\n"
    "    let x = (consume o).c.item\n"
    "    match x\n"
    "    | let y: Counter ref => y.inc()\n"
    "    end";

  DO(expect_errors_at(src, {
    {14, "this capture violates capabilities, because the match would need to differentiate by capability at runtime instead of matching on type alone"}}));
}

TEST_F(ViewpointWholeTypeTest, ReadThroughAliasOfIsoViewRejected)
{
  // A field can't be read through the alias of an iso view, a tag.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Inner\n"
    "  var n: U64 = 0\n"
    "class Cell[A: Inner ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun g[A: Inner ref](c: Cell[A] iso): U64 =>\n"
    "    let x = c.item\n"
    "    x.n";

  DO(expect_errors_at(src, {
    {12, "can't read a field through (Cell[A ref] iso->A ref)!"}}));
}

TEST_F(ViewpointWholeTypeTest, ConsumeOwnedViewToBoxField)
{
  // A binding of type A->B owns its value, so consuming it gives the consumed
  // viewpoint, a trn^ here, which can be written to a box field of a trn
  // (#1952).
  const char* src =
    "class Boxed\n"
    "  var f: Any box = None\n"
    "primitive P\n"
    "  fun store[A: Any trn, B: Any ref](i: Boxed trn, x: A->B) =>\n"
    "    i.f = consume x";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, UntypedLocalOfReadThroughGenericConsumedIso)
{
  // A read through a consumed generic iso origin can be bound without a
  // written type (#7866).
  const char* src =
    "class Inner\n"
    "class Outer[A: Inner ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "primitive P\n"
    "  fun test_let[A: Inner ref, T: Outer[A] iso](o: T): A =>\n"
    "    let a = (consume o).inner\n"
    "    consume a";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, AsOwnedViewpoint)
{
  // x as iso->A gives the type it names, not a view (#7866).
  const char* src =
    "class Inner\n"
    "  fun box foo() => None\n"
    "primitive P\n"
    "  fun f[A: Inner ref](x: (Inner iso | None)) ? =>\n"
    "    (x as iso->A).foo()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, ChainOnConsumedOwnedView)
{
  // Consuming a binding of type iso->A gives an iso^. A chain through a ref
  // method with no arguments is auto-recovered and keeps that type, which fits
  // A ref.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "primitive P\n"
    "  fun f[A: Counter ref](y: iso->A): A ref =>\n"
    "    (consume y).>inc()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, TagChainOnAliasOfView)
{
  // A tag method can be chained on the alias of a view, which keeps its type.
  const char* src =
    "class Counter\n"
    "  fun tag ping() => None\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso) =>\n"
    "    let x = c.item\n"
    "    x.>ping()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, WrittenValViewpointBindsReadThroughConsumedIso)
{
  // A written val->A takes a read through a consumed iso, and copies of it are
  // vals.
  const char* src =
    "class Q\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: Q trn](h: Cell[A] iso): (val->A, val->A) =>\n"
    "    let x: val->A = (consume h).item\n"
    "    let y = x\n"
    "    (x, y)";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, MatchConsumedOperandWithViewpointCapture)
{
  // A consumed iso matches a capture of type iso->A or trn->A.
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun ok1[A: Inner ref](x: Inner iso): (Inner iso^ | None) =>\n"
    "    match consume x\n"
    "    | let y: iso->A => consume y\n"
    "    end\n"
    "  fun ok2[A: Inner ref](x: Inner trn): (Inner trn^ | None) =>\n"
    "    match consume x\n"
    "    | let y: trn->A => consume y\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, ChainLeakOnConsumedOwnedViewRejected)
{
  // Consuming a binding of type iso->A gives an iso^. A chain through a
  // non-recovered ref method that stores the receiver gives the target with
  // the method's receiver capability, an A ref, so it can't be returned as
  // iso->A.
  const char* src =
    "class Counter\n"
    "  var other: (Counter ref | None) = None\n"
    "  fun ref link(c: Counter ref) => c.other = this\n"
    "primitive P\n"
    "  fun f[A: Counter ref](y: iso->A, keep: Counter ref): iso->A =>\n"
    "    (consume y).>link(keep)";

  DO(expect_errors_at(src, {
    {6, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ChainIsoMethodOnConsumedOwnedViewGivesTag)
{
  // A chain through an iso method on the consumed viewpoint gives a tag, because
  // the method can consume its receiver.
  const char* src =
    "class C\n"
    "  fun iso touch() => None\n"
    "primitive P\n"
    "  fun ok[T: C iso](y: iso->T): C tag =>\n"
    "    (consume y).>touch()\n"
    "  fun bad[T: C iso](y: iso->T): T iso =>\n"
    "    (consume y).>touch()";

  DO(expect_errors_at(src, {
    {7, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, MatchOfAliasOverReadTargetRejected)
{
  // The alias of a read through a consumed iso, for a #read target, is an iso
  // or a val. A match can't capture it as a ref.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "  fun ref set(v: U64) => n = v\n"
    "class Cell[A: Counter #read]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter #read](h: Cell[A] iso) =>\n"
    "    let x = (consume h).item\n"
    "    match x\n"
    "    | let y: Counter ref => y.inc()\n"
    "    end";

  DO(expect_errors_at(src, {
    {12, "this capture violates capabilities, because the match would need to differentiate by capability at runtime instead of matching on type alone"}}));
}

TEST_F(ViewpointWholeTypeTest, AutoRecoveredCallOnAliasOverReadTargetRejected)
{
  // Auto-recovery turns each iso the alias can be into a ref, but the alias
  // can also be a val, so a ref method can't be called on it. The error
  // explains the alias.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "  fun ref set(v: U64) => n = v\n"
    "class Cell[A: Counter #read]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter #read](h: Cell[A] iso) =>\n"
    "    let x = (consume h).item\n"
    "    x.set(5)";

  DO(expect_errors_at(src, {
    {11, "receiver type is not a subtype of target type"}}));
  EXPECT_TRUE(first_error_frame_has("receiver type: (Cell[A #read] iso^->A "
    "#read)! (which becomes 'A tag' in this context)"));
  ASSERT_TRUE(first_error_frame_has(
    "is an alias of a value of type Cell[A "
    "#read] iso^->A #read. Pony has no syntax"));
}

TEST_F(ViewpointWholeTypeTest, RecoverAliasOfReadToValRejected)
{
  // The alias of a read through a consumed iso is an iso for a trn target, and
  // the local still holds it, so it can't be recovered to val.
  const char* src =
    "class Q\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun g[A: Q trn](h: Cell[A] iso): (val->A, A) =>\n"
    "    let x = (consume h).item\n"
    "    let v: val->A = recover val x end\n"
    "    (v, consume x)";

  DO(expect_errors_at(src, {
    {8, "can't recover to this capability"}}));
}

TEST_F(ViewpointWholeTypeTest, RecoverTupleWithAliasOfTrnViewRejected)
{
  // Recovering a tuple of the alias of a trn view and a ref to the same object
  // would give a val and an iso of one object. The element with a record joins
  // the tuple rule like any other.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "actor Sink\n"
    "  be take(a: Counter iso) => a.n = 7\n"
    "primitive P\n"
    "  fun f[A: Counter ref](h: Cell[A] iso, sink: Sink) =>\n"
    "    let t = recover\n"
    "      let c: Cell[A] trn = consume h\n"
    "      let x = c.item\n"
    "      let r: Cell[A] ref = consume c\n"
    "      let y: A = r.item\n"
    "      (x, y)\n"
    "    end\n"
    "    match consume t\n"
    "    | (let v: Counter val, let i: Counter iso) => sink.take(consume i)\n"
    "    end";

  DO(expect_errors_at(src, {
    {10, "can't recover to this capability"},
    {17, "cannot infer type of t"}}));
}

TEST_F(ViewpointWholeTypeTest, RecoverValOfAliasOfTrnViewInsideRecover)
{
  // Inside a recover, the alias of a view through a trn local is a box, which
  // recovers to val.
  const char* src =
    "class Counter\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](h: Cell[A] iso): Any val =>\n"
    "    recover val\n"
    "      let c: Cell[A] trn = consume h\n"
    "      let x = c.item\n"
    "      x\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, UntypedLocalOfTwoLevelReadThroughTrn)
{
  // A read two fields deep through a trn, bound without a written type, is the
  // alias of a viewpoint whose left side is itself a view. It has bounds, and
  // a box method can be called on it.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun box get(): U64 => n\n"
    "class Inner[F: Counter ref]\n"
    "  var f: F\n"
    "  new create(f0: F) => f = f0\n"
    "class Holder[A: Counter ref]\n"
    "  var inner: Inner[A]\n"
    "  new create(i: Inner[A]) => inner = i\n"
    "primitive P\n"
    "  fun f[A: Counter ref](h: Holder[A] trn): U64 =>\n"
    "    let y = h.inner.f\n"
    "    y.get()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, UntypedLocalOfTwoLevelReadThroughTrnField)
{
  // The same through a trn field of the receiver.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun box get(): U64 => n\n"
    "class Inner[F: Counter ref]\n"
    "  var f: F\n"
    "  new create(f0: F) => f = f0\n"
    "class Holder[A: Counter ref]\n"
    "  var inner: Inner[A]\n"
    "  new create(i: Inner[A]) => inner = i\n"
    "class Q[A: Counter ref]\n"
    "  var h: Holder[A] trn\n"
    "  new create(h0: Holder[A] trn) => h = consume h0\n"
    "  fun ref g(): U64 =>\n"
    "    let y = h.inner.f\n"
    "    y.get()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, FieldReadThroughAliasOfConsumedRead)
{
  // A field can be read through the alias of a read through a consumed iso,
  // which is an iso.
  const char* src =
    "class Counter\n"
    "class Inner[F: Counter ref]\n"
    "  var f: F\n"
    "  new create(f0: F) => f = f0\n"
    "class Cell[A: Inner[F] ref, F: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Inner[F] ref, F: Counter ref](c: Cell[A, F] iso): Any tag =>\n"
    "    let x = (consume c).item\n"
    "    let y = x.f\n"
    "    y";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, IsoMethodReadSentWhileHeldRejected)
{
  // In an iso method, a read of a field is the alias of an iso view, a tag, so
  // it can't be consumed and sent while the field is still held (#8083).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "actor Other[A: Counter ref]\n"
    "  be take_item(y: iso->A) => y.inc()\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "  fun iso leak(o: Other[A]) =>\n"
    "    let x = item\n"
    "    o.take_item(consume x)\n"
    "    item.inc()";

  DO(expect_errors_at(src, {
    {11, "argument not assignable to parameter"}}));
}

TEST_F(ViewpointWholeTypeTest, ViewAssignedToOwnedVarRejected)
{
  // A var of type iso->A owns its value, so a view can't be assigned to it
  // (#8083).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso, y: iso->A) =>\n"
    "    var x: iso->A = consume y\n"
    "    x = c.item";

  DO(expect_errors_at(src, {
    {10, "right side must be a subtype of left side"}}));
}

TEST_F(ViewpointWholeTypeTest, ViewDestructuredIntoOwnedBindingRejected)
{
  // Destructuring a view into a binding of type iso->A is rejected like a let
  // (#8083).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso) =>\n"
    "    (let x: iso->A, let y: U8) = (c.item, 0)";

  DO(expect_errors_at(src, {
    {9, "right side must be a subtype of left side"}}));
}

TEST_F(ViewpointWholeTypeTest, ViewInObjectLiteralFieldRejected)
{
  // An object literal field of type iso->A owns its value, so it can't hold a
  // view (#8083).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso) =>\n"
    "    let l = object let x: iso->A = c.item end";

  DO(expect_errors_at(src, {
    {9, "right side must be a subtype of left side"}}));
}

TEST_F(ViewpointWholeTypeTest, ConsumeOwnedViewFieldWithReassignment)
{
  // A field of type iso->A owns its value, so it can be consumed to ref when
  // it is reassigned in the same expression.
  const char* src =
    "class Counter\n"
    "class Sink\n"
    "  var v: (Counter ref | None) = None\n"
    "  fun ref put(c: Counter ref) => v = c\n"
    "class Cell[A: Counter ref]\n"
    "  var a: iso->A\n"
    "  new create(x: iso->A) => a = consume x\n"
    "  fun ref f(s: Sink ref, z: iso->A) =>\n"
    "    a = (s.put(consume ref a); consume z)";

  DO(test_compile(src, "verify"));
}

TEST_F(ViewpointWholeTypeTest, ChainIsoMethodOnConsumedReadThroughGenericIso)
{
  // Consuming the alias of a read through a consumed generic iso gives an
  // iso^, which an iso method can be chained on.
  const char* src =
    "class C\n"
    "  fun iso touch() => None\n"
    "class Box[T: C iso]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "primitive X\n"
    "  fun go[T: C iso, U: Box[T] iso](b: U) =>\n"
    "    let x = (consume b).f\n"
    "    (consume x).>touch()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, InferredTypeArgumentOfAliasOfViewRejected)
{
  // A type argument inferred from the alias of a view is that alias, a tag, so
  // the result of X! can't be mutated.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun id[X: Any #any](x: X): X! => x\n"
    "  fun f[A: Counter ref](c: Cell[A] iso) =>\n"
    "    let x = c.item\n"
    "    let y = id(x)\n"
    "    y.inc()";

  DO(expect_errors_at(src, {
    {12, "receiver type is not a subtype of target type"}}));
}

TEST_F(ViewpointWholeTypeTest, IftypeNarrowingOfAliasOfConsumedRead)
{
  // The alias of a read through a consumed iso keeps its record through an
  // iftype narrowing and out of it.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: (Any val | NonTuple ref)](h: Cell[A] iso): (val->A | None) =>\n"
    "    let x = (consume h).item\n"
    "    iftype A <: Any val then\n"
    "      let y = x\n"
    "      y\n"
    "    else\n"
    "      consume x\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, RecoverIsoOfAliasOfIsoViewRejected)
{
  // The alias of a view through a live iso is a tag, which can't be recovered
  // to iso, as in concrete code.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso) =>\n"
    "    let x = c.item\n"
    "    let z = recover iso x end";

  DO(expect_errors_at(src, {
    {10, "can't recover to this capability"}}));
}

TEST_F(ViewpointWholeTypeTest, AsAliasOfViewTypeAliasTagCall)
{
  // x as V[A]! gives the alias of the whole viewpoint, a tag, and a tag method
  // can be called on it.
  const char* src =
    "type V[A] is iso->A\n"
    "class Inner\n"
    "  fun tag t() => None\n"
    "primitive P\n"
    "  fun f[A: Inner ref](x: (Inner iso | None)) ? =>\n"
    "    (x as V[A]!).t()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, AsAliasOfViewTypeAliasConsumedRejected)
{
  // Consuming a binding of x as V[A]! doesn't turn the alias back into an iso.
  const char* src =
    "type V[A] is iso->A\n"
    "class Inner\n"
    "primitive P\n"
    "  fun f[A: Inner ref](x: (Inner iso | None)): Inner iso^ ? =>\n"
    "    let y = x as V[A]!\n"
    "    consume y";

  DO(expect_errors_at(src, {
    {6, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ViewInTypedTupleRejected)
{
  // A tuple local with an element of type iso->A owns that element, so it
  // can't hold a view (#8083).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso) =>\n"
    "    let t: (iso->A, U8) = (c.item, 0)";

  DO(expect_errors_at(src, {
    {9, "right side must be a subtype of left side"}}));
}

TEST_F(ViewpointWholeTypeTest, AsAliasOfViewTypeAliasBoxCallRejected)
{
  // x as V[A]! is the alias of the whole viewpoint, a tag, so a box method
  // can't be called on it.
  const char* src =
    "type V[A] is iso->A\n"
    "class Inner\n"
    "  fun box foo() => None\n"
    "primitive P\n"
    "  fun f[A: Inner ref](x: (Inner iso | None)) ? =>\n"
    "    (x as V[A]!).foo()";

  DO(expect_errors_at(src, {
    {6, "receiver type is not a subtype of target type"}}));
}

TEST_F(ViewpointWholeTypeTest, ChainOnConsumedAliasOfReadFreezeRejected)
{
  // Consuming the alias of a read through a consumed trn gives the read back,
  // a trn^. A chain through a non-recovered ref method that stores the
  // receiver gives the target with the method's receiver capability, a ref, so
  // it can't become a val.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  var other: (Counter ref | None) = None\n"
    "  fun ref link(c: Counter ref) => c.other = this\n"
    "  fun box blink(s: Sink ref) => s.put(this)\n"
    "class Sink\n"
    "  fun ref put(c: Counter box) => None\n"
    "class Holder[A: Counter #any]\n"
    "  var f: A\n"
    "  new create(f': A) => f = consume f'\n"
    "primitive P\n"
    "  fun freeze[A: Counter ref](keep: Counter ref, h: Holder[A] trn): Counter val =>\n"
    "    let x = (consume h).f\n"
    "    (consume x).>link(keep)";

  DO(expect_errors_at(src, {
    {14, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ChainBoxMethodOnConsumedAliasOfReadRejected)
{
  // A chain through a non-recovered box method gives a box, which can't be
  // returned as an iso: the method can keep an alias.
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  var other: (Counter ref | None) = None\n"
    "  fun ref link(c: Counter ref) => c.other = this\n"
    "  fun box blink(s: Sink ref) => s.put(this)\n"
    "class Sink\n"
    "  fun ref put(c: Counter box) => None\n"
    "class Holder[A: Counter #any]\n"
    "  var f: A\n"
    "  new create(f': A) => f = consume f'\n"
    "primitive P\n"
    "  fun g[A: Counter ref](s: Sink ref, h: Holder[A] iso): Counter iso^ =>\n"
    "    let x = (consume h).f\n"
    "    (consume x).>blink(s)";

  DO(expect_errors_at(src, {
    {14, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ChainOnReadThroughConsumedIsoBoundAndConsumedRejected)
{
  // A chain through a non-recovered ref method on a read through a consumed
  // iso gives a ref, which stays a ref when it is bound and consumed (#7866).
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  var other: (Counter ref | None) = None\n"
    "  fun ref link(c: Counter ref) => c.other = this\n"
    "  fun box blink(s: Sink ref) => s.put(this)\n"
    "class Sink\n"
    "  fun ref put(c: Counter box) => None\n"
    "class Holder[A: Counter #any]\n"
    "  var f: A\n"
    "  new create(f': A) => f = consume f'\n"
    "primitive P\n"
    "  fun v2[A: Counter ref](keep: Counter ref, h: Holder[A] iso): Counter iso^ =>\n"
    "    let r = (consume h).f.>link(keep)\n"
    "    consume r";

  DO(expect_errors_at(src, {
    {14, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ChainOnReadThroughConsumedIsoRejected)
{
  // A chain through a non-recovered ref method that stores the receiver
  // doesn't keep the iso^ of a read through a consumed iso (#7866).
  const char* src =
    "class Inner\n"
    "  fun ref leak_to(sink: Sink ref) => sink.push(this)\n"
    "class Sink\n"
    "  fun ref push(i: Inner ref) => None\n"
    "class Outer[A: Inner ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "primitive P\n"
    "  fun exploit[A: Inner ref](o: Outer[A] iso, sink: Sink ref): Inner iso^ =>\n"
    "    (consume o).inner .> leak_to(sink)";

  DO(expect_errors_at(src, {
    {10, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ChainOnConsumedAliasOfGenericOriginReadRejected)
{
  // A chain through a non-recovered ref method that stores the receiver, on
  // the consumed alias of a read through a consumed generic iso origin, can't
  // give back the origin's view (#1952).
  const char* src =
    "class C\n"
    "  fun ref leak(out: Sink ref) => out.push(this)\n"
    "class Sink\n"
    "  fun ref push(c: C ref) => None\n"
    "class Box[T: C ref]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "primitive X\n"
    "  fun leak_iso[T: C ref, U: Box[T] iso](b: U, out: Sink ref): U^ -> T =>\n"
    "    let x = (consume b).f\n"
    "    (consume x).>leak(out)";

  DO(expect_errors_at(src, {
    {11, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ChainOnReadThroughConsumedIsoSentRejected)
{
  // A chain through a non-recovered ref method that stores the receiver can't
  // be sent as iso->A.
  const char* src =
    "class Counter\n"
    "  var other: (Counter ref | None) = None\n"
    "  fun ref link(c: Counter ref) => c.other = this\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "actor Other[A: Counter ref]\n"
    "  be take(a: iso->A) => None\n"
    "primitive P\n"
    "  fun f[A: Counter ref](h: Cell[A] iso, keep: Counter ref, o: Other[A]) =>\n"
    "    o.take((consume h).item.>link(keep))";

  DO(expect_errors_at(src, {
    {11, "argument not assignable to parameter"}}));
}

TEST_F(ViewpointWholeTypeTest, ChainIsoMethodOnReadThroughConsumedIsoGivesTag)
{
  // A chain through an iso method on a read through a consumed iso gives a tag,
  // because the method can consume its receiver.
  const char* src =
    "class C\n"
    "  fun iso touch() => None\n"
    "class Box[T: C iso]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "primitive X\n"
    "  fun ok[T: C iso](b: Box[T] iso): C tag =>\n"
    "    (consume b).f.>touch()\n"
    "  fun bad[T: C iso](b: Box[T] iso): T iso =>\n"
    "    (consume b).f.>touch()";

  DO(expect_errors_at(src, {
    {10, "function body isn't the result type"}}));
}

// The alias of a view through a live iso can't be written, and neither
// consuming it nor a written viewpoint gives a type that fits: the error says
// what the type is and suggests nothing. The hint about box functions is for
// `this->` receivers and doesn't apply.
TEST_F(ViewpointWholeTypeTest, AliasNoteForLiveViewSuggestsNothing)
{
  const char* src =
    "class Counter\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso) =>\n"
    "    let x = c.item\n"
    "    x.inc()";

  DO(expect_errors_at(src, {
    {10, "receiver type is not a subtype of target type"}}));
  ASSERT_TRUE(first_error_frame_has("is an alias of a value of type"));
  ASSERT_FALSE(first_error_frame_has("consuming the value"));
  ASSERT_FALSE(first_error_frame_has("written type"));
  ASSERT_FALSE(first_error_frame_has("you are trying to change state"));
}

// For the alias of a read through a consumed iso, consuming the value and
// binding it with a written val->A both give a type that fits.
TEST_F(ViewpointWholeTypeTest, AliasNoteSuggestsConsumeAndWrittenViewpoint)
{
  const char* src =
    "class Q\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "class Sink[T]\n"
    "  fun ref push(x: T) => None\n"
    "primitive P\n"
    "  fun g[A: Q trn](h: Cell[A] iso, out: Sink[val->A] ref) =>\n"
    "    let x = (consume h).item\n"
    "    out.push(x)";

  DO(expect_errors_at(src, {{10, "argument not assignable to parameter"}}));
  ASSERT_TRUE(first_error_frame_has("is an alias of a value of type"));
  ASSERT_TRUE(first_error_frame_has("consuming the value gives"));
  ASSERT_TRUE(first_error_frame_has("written type val->A"));
}

// A record that ends in `^` gives no note: a value of the consumed viewpoint
// fits a binding written as L->R.
TEST_F(ViewpointWholeTypeTest, NoAliasNoteForConsumedViewpoint)
{
  const char* src =
    "class Counter\n"
    "class Other\n"
    "primitive P\n"
    "  fun f[A: Counter ref](y: iso->A): Other ref =>\n"
    "    consume y";

  DO(expect_errors_at(src, {{5, "function body isn't the result type"}}));
  ASSERT_FALSE(first_error_frame_has("is an alias of a value of type"));
}

// A check against a union checks each member again. The note appears once.
TEST_F(ViewpointWholeTypeTest, AliasNoteOnceForUnionSupertype)
{
  const char* src =
    "class Counter\n"
    "class C1\n"
    "class C2\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun f[A: Counter ref](c: Cell[A] iso): (C1 ref | C2 ref) =>\n"
    "    let x = c.item\n"
    "    x";

  DO(expect_errors_at(src, {{10, "function body isn't the result type"}}));
  ASSERT_EQ((size_t)1, first_error_frames_with("is an alias of a value of "
    "type"));
}

// Code generation can't take an arrow type, so reification must reduce every
// arrow with a record. This instantiates the function from #8093 with a ref and
// a val.
TEST_F(ViewpointWholeTypeTest, AliasOfConsumedReadReachesCodegen)
{
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class N is NonTuple\n"
    "  fun tag marker() => None\n"
    "class V\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun bind[A: (Any val | NonTuple ref)](h: Cell[A] iso): val->A =>\n"
    "    let x = (consume h).item\n"
    "    x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: N val = P.bind[N ref](recover Cell[N ref](N) end)\n"
    "    let v: V val = P.bind[V val](recover Cell[V val](V) end)";

  DO(test_compile(src, "ir"));
}

// The check runs on the unexpanded type and again on each instantiation, and
// prints a different type each time. The note still appears once.
TEST_F(ViewpointWholeTypeTest, AliasNoteOnceAcrossInstantiations)
{
  const char* src =
    "class Counter\n"
    "  fun box get(): U64 => 0\n"
    "class Cell2[A: Counter #read]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun g[A: Counter #read](b: box->A): U64 => b.get()\n"
    "  fun f[A: Counter #read](c: Cell2[A] iso): U64 =>\n"
    "    let x = (consume c).item\n"
    "    g[A](x)";

  DO(expect_errors_at(src, {{10, "argument not assignable to parameter"}}));
  ASSERT_EQ((size_t)1, first_error_frames_with("is an alias of a value of "
    "type"));
}

// A parameter written with V[A]^ for a viewpoint alias V is the consumed
// viewpoint, an iso^, which a parameter can't be, as Q iso^ can't.
TEST_F(ViewpointWholeTypeTest, ConsumedViewTypeAliasParameterRejected)
{
  const char* src =
    "type V[A] is iso->A\n"
    "class Inner\n"
    "primitive P\n"
    "  fun f[A: Inner ref](x: V[A]^) => None";

  DO(expect_errors_at(src, {{4, "illegal type for parameter"}}, "verify"));
}

// A chain through a box method keeps a trn^ receiver.
TEST_F(ViewpointWholeTypeTest, ChainBoxMethodOnConsumedTrnViewKeepsTrn)
{
  const char* src =
    "class Inner\n"
    "  fun box get(o: Inner ref) => None\n"
    "primitive P\n"
    "  fun f[A: Inner ref](x: trn->A, o: Inner ref): trn->A =>\n"
    "    (consume x).>get(o)";

  TEST_COMPILE(src);
}
