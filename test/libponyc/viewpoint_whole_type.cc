#include <gtest/gtest.h>
#include <platform.h>
#include <ast/error.h>

#include "util.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// Programs that depend on `!` and `^` applying to a viewpoint as a whole:
// aliasing, consuming, recovering and chaining a value of type L->R act on
// what L->R gives, never on R alone. A `^` written on the right side of a
// viewpoint is the other case: it applies to R, before L adapts it.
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
  // the whole viewpoint, (iso->A)!: a tag. It can't be mutated after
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

static const char* const read_view_decls =
  "class C\n"
  "class Cell[X: Any #any]\n"
  "  let v: X!\n"
  "  new create(v': X!) => v = v'\n"
  "  fun ref get(): X! => v\n"
  "class Hold[X: Any #any]\n"
  "interface G[X: Any #any]\n"
  "  fun ref get(): X\n"
  "type I[X: Any #any] is X\n";

TEST_F(ViewpointWholeTypeTest, TagIsNotAliasOfViewThatCanBeVal)
{
  // W->C iso is a val if W is a val, and the alias of a val is a val. With the
  // `!` on the right side, W->(C iso!), it's a tag for each W (#9080).
  const char* methods[][2] =
  {
    {"fun f[W: C #read](x: C tag): Cell[W->C iso] => Cell[W->C iso](x)",
      "argument not assignable to parameter"},
    {"fun f[W: C #read, T: C iso](s: G[C tag] ref): I[W->T]! => s.get()",
      "function body isn't the result type"},
    {"fun f[W: C #read, T: C #send](s: G[W->(T!)] ref): I[W->T]! => s.get()",
      "function body isn't the result type"},
    {"fun f[W: C #read, X: C #read](s: G[C tag] ref): I[W->X->C iso]! =>"
      " s.get()", "function body isn't the result type"},
    {"fun f(s: G[C tag] ref): I[this->C iso]! => s.get()",
      "function body isn't the result type"},
    {"fun f[W: C #read](s: Hold[C tag]): Hold[I[W->C iso]!] box => s",
      "function body isn't the result type"}
  };

  for(const auto& m : methods)
  {
    SCOPED_TRACE(m[0]);
    TearDown();
    SetUp();
    std::string src = std::string(read_view_decls) + "class P\n  " + m[0];
    DO(expect_errors_at(src.c_str(), {{11, m[1]}}));
  }
}

TEST_F(ViewpointWholeTypeTest, TagWithAliasOfViewThatCanBeValRejected)
{
  // The members of an intersection must have the same capability for each W.
  const char* src =
    "class C\n"
    "class A is TA\n"
    "trait TA\n"
    "trait TB\n"
    "type I[X: Any #any] is X\n"
    "primitive P\n"
    "  fun d[W: C #read](x: (I[W->TA iso]! & TB tag)) => None";

  DO(expect_errors_at(src, {{7, "(W #read->TA iso)! and TB tag can't be "
    "members of the same intersection type: every member must have the same "
    "capability and ephemerality"}}));
}

TEST_F(ViewpointWholeTypeTest, ValueForAliasOfViewOfIso)
{
  // The alias of W->C iso is a val or a tag. A val fits it for each W. A tag
  // fits it if W can only be ref. The alias itself fits where the `!` is on
  // the right side, because a val is a subtype of a tag.
  const char* methods[] =
  {
    "fun f[W: C #read](s: G[C val] ref): I[W->C iso]! => s.get()",
    "fun f[W: C ref](s: G[C tag] ref): I[W->C iso]! => s.get()",
    "fun f[W: C #read](s: G[I[W->C iso]!] ref): C tag => s.get()",
    "fun f[W: C #read, T: C iso](s: G[I[W->T]!] ref): W->(T!) => s.get()"
  };

  for(const char* m : methods)
  {
    SCOPED_TRACE(m);
    TearDown();
    SetUp();
    std::string src = std::string(read_view_decls) + "class P\n  " + m +
      "\nactor Main\n"
      "  new create(env: Env) => None\n";
    TEST_COMPILE(src.c_str());
  }
}

static const char* const inferred_view_decls =
  "class Cell[X]\n"
  "  var v: X\n"
  "  new create(x: X) => v = consume x\n"
  "class Q[A]\n"
  "  let _a: A\n"
  "  new create(a: A) => _a = consume a\n";

TEST_F(ViewpointWholeTypeTest, InferredTypeIsAliasOfWholeView)
{
  // The alias of this->A is a val if A is an iso and `this` is a val, and
  // this->A! is a tag.
  const char* methods[][2] =
  {
    {"fun g(): Cell[this->A!] => Cell(_a)",
      "function body isn't the result type"},
    {"fun g(): Array[this->A!] => let r = [_a]; r",
      "function body isn't the result type"},
    {"fun g(y: this->A!) => var x = _a; x = y",
      "right side must be a subtype of left side"},
    {"fun g(c: Cell[this->A!]) => var x = Cell(_a); x = c",
      "right side must be a subtype of left side"}
  };

  for(const auto& m : methods)
  {
    SCOPED_TRACE(m[0]);
    TearDown();
    SetUp();
    std::string src = std::string(inferred_view_decls) + "  " + m[0];
    DO(expect_errors_at(src.c_str(), {{7, m[1]}}));
    EXPECT_TRUE(first_error_frame_has(
      "(this->A #any)! is an alias of a value of type this->A #any"));
    EXPECT_TRUE(first_error_frame_has("if the compiler inferred "
      "(this->A #any)! for a type argument or a local, write this->A ! there "
      "instead"));
  }
}

TEST_F(ViewpointWholeTypeTest, AliasTargetNoteSuggestsATypeWithoutCapSet)
{
  const char* src =
    "class C\n"
    "class Hold[X: Any #any]\n"
    "primitive Mk\n"
    "  fun apply[X: Any #any](x: X): Hold[X] => Hold[X]\n"
    "primitive P\n"
    "  fun f[W: C #read](w: W->C iso): Hold[W->C tag] => Mk(w)";

  DO(expect_errors_at(src, {{6, "function body isn't the result type"}}));
  EXPECT_TRUE(first_error_frame_has("if the compiler inferred "
    "(W #read->C iso)! for a type argument or a local, write W->C iso! there "
    "instead"));
}

TEST_F(ViewpointWholeTypeTest, AliasTargetNoteSuggestsOnlyWhatFits)
{
  const char* methods[] =
  {
    // A String fits neither type.
    "fun f[W: C #read, T: C iso](x: W->T, y: String) => var z = x; z = y",
    // The value doesn't fit W->iso->(T!).
    "fun f[W: C #read, T: C #any](x: W->iso->T, y: W->iso->(T!)) =>"
      " var z = x; z = y"
  };

  for(const char* m : methods)
  {
    SCOPED_TRACE(m);
    TearDown();
    SetUp();
    std::string src = std::string("class C\nprimitive P\n  ") + m;
    DO(expect_errors_at(src.c_str(),
      {{3, "right side must be a subtype of left side"}}));
    EXPECT_TRUE(first_error_frame_has("is an alias of a value of type"));
    EXPECT_FALSE(first_error_frame_has("if the compiler inferred"));
  }
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewOfTypeParamThatCantBeIso)
{
  // The constraint rules out iso for T, though the capability set that holds
  // the ones it names is #any. The alias of the whole viewpoint is then the
  // same as the viewpoint with the `!` on the right side.
  const char* src =
    "class C\n"
    "type I[X: Any #any] is X\n"
    "interface G[X: Any #any]\n"
    "  fun ref get(): X\n"
    "class Cell[X]\n"
    "  var v: X\n"
    "  new create(x: X) => v = consume x\n"
    "class Q[T: (C trn | C ref | C val)]\n"
    "  let _a: T\n"
    "  new create(a: T) => _a = consume a\n"
    "  fun cell(): Cell[this->T!] => Cell(_a)\n"
    "  fun local(y: this->T!) => var x = _a; x = y\n"
    "primitive P\n"
    "  fun b[W: C #read, T: (C trn | C val)](q: G[W->(T!)] ref): I[W->T]! =>\n"
    "    q.get()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewIsTheSameInAnIftype)
{
  // In the first iftype, T can't be iso. The alias of a view still has to be
  // the type that it is outside.
  const char* src =
    "class C\n"
    "type I[X: Any #any] is X\n"
    "interface G[X: Any #any]\n"
    "  fun ref get(): X\n"
    "class Cell[X]\n"
    "  var v: X\n"
    "  new create(x: X) => v = consume x\n"
    "class Q[T: C #any]\n"
    "  let _a: T\n"
    "  let _b: T\n"
    "  new create(a: T, b: T) => _a = consume a; _b = consume b\n"
    "  fun f() =>\n"
    "    var x = _a\n"
    "    iftype T <: (C trn | C ref | C val) then\n"
    "      let y = _b\n"
    "      x = y\n"
    "    end\n"
    "  fun g(): Cell[I[this->T]!] =>\n"
    "    let q = iftype T <: C trn then Cell(_a) else Cell(_a) end\n"
    "    q\n"
    "  fun h(s: G[I[this->T]!] ref) =>\n"
    "    var x = _a\n"
    "    iftype T <: (C trn | C ref | C val) then x = s.get() end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, AliasThatChangesNothingInAnIftypeIsKept)
{
  // For an iso T, the alias of W->T! changes nothing. The type in the first
  // branch still has to be the one in the second.
  for(const char* cap : {"#any*", "#send*"})
  {
    SCOPED_TRACE(cap);
    TearDown();
    SetUp();
    std::string src =
      "class C\n"
      "type I[X: Any #any] is X\n"
      "interface G[X: Any #any]\n"
      "  fun ref get(): X\n"
      "class Cell[X]\n"
      "  var v: X\n"
      "  new create(x: X) => v = consume x\n"
      "primitive P\n"
      "  fun f[W: C #read, T: C CAP](s: G[W->T!] ref): Cell[I[W->T!]!] =>\n"
      "    let z = s.get()\n"
      "    let q = iftype T <: C iso then let y = s.get(); Cell(y)\n"
      "      else Cell(z) end\n"
      "    q\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    src.replace(src.find("CAP"), 3, cap);
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(ViewpointWholeTypeTest, ConsumedStarTypeParamInAnIftype)
{
  // `consume tag x` starts from a T^ and converts it. Outside the iftype, that
  // T is a #any* or a #send*, which have no `^` of their own.
  for(const char* cap : {"#any*", "#send*"})
  {
    for(const char* body : {
      "iftype T <: C val then let y = P.r(w, consume tag x).get() end",
      "iftype T <: C iso then\n"
      "      let k = Cell(consume val x)\n"
      "      let l = {box()(k) => let y = k.v}\n"
      "    end"})
    {
      SCOPED_TRACE(std::string(cap) + ": " + body);
      TearDown();
      SetUp();
      std::string src = std::string(
        "class C\n"
        "interface G[X: Any #any]\n"
        "  fun ref get(): X\n"
        "class Cell[X]\n"
        "  var v: X\n"
        "  new create(x: X) => v = consume x\n"
        "primitive P\n"
        "  fun r[W: C #read, X: Any #any](w: W, x: X): G[W->X] =>\n"
        "    r[W, X](w, consume x)\n"
        "  fun m[W: C #read, T: C ") + cap + "](w: W, x: T) =>\n"
        "    " + body + "\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      DO(test_compile(src.c_str(), "expr"));
    }
  }
}

// A default type argument has to be the type that the same `!` or `^` gives
// when the type is written out, though names in it can be unresolved when the
// compiler applies the step.
TEST_F(ViewpointWholeTypeTest, StepInDefaultTypeArgument)
{
  struct { const char* params; const char* view; } cases[] = {
    {"[W: C #read]", "W->C iso"},
    {"[W: C #read]", "W->Id[C iso]"},
    {"[W: C #read, T: C #any]", "W->T"},
    {"[W: C #read, T: C #any]", "W->Id[T]"},
    {"[W: C iso]", "W->C iso"},
    {"[W: C iso, T: C #any]", "W->T"},
    {"[W: C val, T: C #any]", "W->T"},
    {"[T: C #any]", "iso->T"},
    {"[T: C #any]", "trn->T"},
    {"[T: C #any]", "val->T"},
    {"[T: C #any]", "ref->T"},
    {"[W: C #read, T: C #any]", "W->iso->T"},
    {"[W: C #read, T: C #any]", "W->(C val | T)"},
    {"[W: C #read, T: C iso]", "W->(C val | T)"},
    {"[W: C #read, T: C iso]", "W->(C box | T)"},
    {"[T: C #any]", "iso->(C val | T)"},
    {"[T: C ref]", "trn->(C val | T)"}};

  for(const char* step : {"!", "^"})
  {
    for(auto& c : cases)
    {
      std::string cell = std::string("Cell[X") + step + "]";
      std::string sig = std::string(c.params) + "(d: Default[" + c.view +
        "] ref, r: Reified[" + c.view + "] ref) ? =>\n";
      std::string src =
        "class C\n"
        "class Cell[X: Any #any*]\n"
        "class Default[X: Any #any, Z = " + cell + "]\n"
        "  fun ref get(): Z ? => error\n"
        "class Reified[X: Any #any]\n"
        "  fun ref get(): " + cell + " ? => error\n"
        "primitive P\n"
        "  fun a" + sig +
        "    var x = d.get()?\n"
        "    x = r.get()?\n"
        "  fun b" + sig +
        "    var x = r.get()?\n"
        "    x = d.get()?\n"
        "type Id[X: Any #any] is X\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(ViewpointWholeTypeTest, WrittenTypeInsteadOfAliasOfWholeView)
{
  const char* methods[] =
  {
    "fun g(): Cell[this->A!] => Cell[this->A!](_a)",
    "fun g(): Array[this->A!] => let r = [as this->A!: _a]; r",
    "fun g(): Array[this->A!] => [_a]",
    "fun g(y: this->A!) => var x: this->A! = _a; x = y",
    "fun g(): Cell[Id[this->A]!] => Cell(_a)"
  };

  for(const char* m : methods)
  {
    SCOPED_TRACE(m);
    TearDown();
    SetUp();
    std::string src = std::string(inferred_view_decls) + "  " + m +
      "\ntype Id[X] is X\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(ViewpointWholeTypeTest, ChainOnViewThatCanBeVal)
{
  // The chain gives the alias of the whole receiver, a val if W is a val.
  const char* src =
    "class C\n"
    "  fun tag ping() => None\n"
    "type I[X: Any #any] is X\n"
    "primitive P\n"
    "  fun f[W: C #read](x: W->C iso): I[W->C iso]! => x.>ping()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, TagIsNotChainOnViewThatCanBeVal)
{
  const char* src =
    "class C\n"
    "  fun tag ping() => None\n"
    "interface G[X: Any #any]\n"
    "  fun ref get(): X\n"
    "primitive P\n"
    "  fun f[W: C #read, T: C iso](x: W->T, s: G[W->(T!)] ref) =>\n"
    "    var y = x.>ping()\n"
    "    y = s.get()";

  DO(expect_errors_at(src, {{8, "right side must be a subtype of left side"}}));
}

TEST_F(ViewpointWholeTypeTest, CaptureOfViewOfAliasRejected)
{
  // If W is a val, x is a tag and y is a val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[W: C #read, T: C iso](x: (W->(T!) | None)) =>\n"
    "    match x\n"
    "    | let y: W->T => None\n"
    "    end";

  DO(expect_errors_at(src, {{5, "this capture violates capabilities"}}));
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
    "class Box2[T: Con trn, A: Counter ref]\n"
    "  var g: T->V[A]!\n"
    "  new create(x: T->V[A]!) => g = x\n"
    "primitive P\n"
    "  fun h[T: Con trn, A: Counter ref](b: Box2[T, A] iso) =>\n"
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
    "((iso^->A trn)!)! is an "
    "alias of a value of type (iso^->A trn)!. Pony has no syntax"));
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
  // iso->A: the match check applies the record to each capability.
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
    {13, "this capture violates capabilities, because the match would need to differentiate by capability at runtime instead of matching on type alone"}}));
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
    {12, "can't read a field through (iso->A ref)!"}}));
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
    "  fun store[A: Con trn, B: Any ref](i: Boxed trn, x: A->B) =>\n"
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
  EXPECT_TRUE(first_error_frame_has("receiver type: (iso^->A "
    "#read)! (which becomes 'A tag' in this context)"));
  ASSERT_TRUE(first_error_frame_has(
    "is an alias of a value of type iso^->A #read. Pony has no syntax"));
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
    {10, "can't recover to this capability"}}));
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

TEST_F(ViewpointWholeTypeTest, TrnViewDropsEphemeralOfTrn)
{
  // In each viewpoint, the right side is a trn^ and the left side is a
  // non-ephemeral trn, so the result is a trn. A trn can't be returned as a
  // val or as a trn^.
  const char* src =
    "class A\n"
    "class O\n"
    "trait Written\n"
    "  fun get(): trn->A trn^\n"
    "trait Origin[X: O trn]\n"
    "  fun get(): X->A trn^\n"
    "trait Target[X: A #any*]\n"
    "  fun get(): trn->X\n"
    "primitive P\n"
    "  fun written_val(w: Written val): A val => w.get()\n"
    "  fun written_trn(w: Written val): A trn^ => w.get()\n"
    "  fun origin_val[X: O trn](o: Origin[X] val): A val => o.get()\n"
    "  fun origin_trn[X: O trn](o: Origin[X] val): A trn^ => o.get()\n"
    "  fun target_val(t: Target[A trn^] val): A val => t.get()\n"
    "  fun target_trn(t: Target[A trn^] val): A trn^ => t.get()";

  DO(expect_errors_at(src, {
    {10, "function body isn't the result type"},
    {11, "function body isn't the result type"},
    {12, "function body isn't the result type"},
    {13, "function body isn't the result type"},
    {14, "function body isn't the result type"},
    {15, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, ViewsThatKeepOrDropEphemeralOfTarget)
{
  // Through a non-ephemeral trn, a trn^ becomes a trn and an iso^ stays an
  // iso^. Through a ref, both keep their ^. A trn without a ^ is accepted where
  // the result has to be X->A trn^ or trn->Y^.
  const char* src =
    "class A\n"
    "class O\n"
    "trait Shared\n"
    "  fun get(): A trn\n"
    "trait Param[Y: A trn]\n"
    "  fun get(): Y\n"
    "  fun view(): trn->Y\n"
    "trait Views[X: O trn, Y: A #any*]\n"
    "  fun trn_trn(): trn->A trn^\n"
    "  fun origin_trn(): X->A trn^\n"
    "  fun target(): trn->Y\n"
    "  fun trn_iso(): trn->A iso^\n"
    "  fun origin_iso(): X->A iso^\n"
    "  fun ref_trn(): ref->A trn^\n"
    "  fun ref_iso(): ref->A iso^\n"
    "primitive P\n"
    "  fun a[X: O trn](v: Views[X, A trn^] val): A trn => v.trn_trn()\n"
    "  fun b[X: O trn](v: Views[X, A trn^] val): A trn => v.origin_trn()\n"
    "  fun c[X: O trn](v: Views[X, A trn^] val): A trn => v.target()\n"
    "  fun d[X: O trn](v: Views[X, A trn^] val): A iso^ => v.trn_iso()\n"
    "  fun e[X: O trn](v: Views[X, A trn^] val): A iso^ => v.origin_iso()\n"
    "  fun f[X: O trn](v: Views[X, A trn^] val): A trn^ => v.ref_trn()\n"
    "  fun g[X: O trn](v: Views[X, A trn^] val): A iso^ => v.ref_iso()\n"
    "  fun h[X: O trn](v: Views[X, A iso^] val): A iso^ => v.target()\n"
    "  fun i[X: O trn](s: Shared val): X->A trn^ => s.get()\n"
    "  fun j[Y: A trn](p: Param[Y] val): trn->Y^ => p.get()\n"
    "  fun k[Y: A trn](p: Param[Y] val): trn->Y^ => p.view()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, TrnViewOfEphemeralTrnInBindings)
{
  // trn->A trn^ is a trn, which a parameter, a local and a field can hold.
  // Consuming it, or reading the field destructively, gives a trn^.
  const char* src =
    "class A\n"
    "class O\n"
    "class C\n"
    "  var f: trn->A trn^\n"
    "  new create(x: A trn) => f = consume x\n"
    "  fun ref swap(x: A trn): A trn^ => f = consume x\n"
    "primitive P\n"
    "  fun param(x: trn->A trn^): A trn^ => consume x\n"
    "  fun origin[X: O trn](x: X->A trn^): A trn^ => consume x\n"
    "  fun local(x: A trn): A trn^ =>\n"
    "    let y: trn->A trn^ = consume x\n"
    "    consume y";

  DO(test_compile(src, "verify"));
}

TEST_F(ViewpointWholeTypeTest, TrnViewOfEphemeralIsoParamRejected)
{
  // trn->A iso^ and trn->Z^ are an iso^, which a parameter can't hold.
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun written(x: trn->A iso^) => None\n"
    "  fun origin[Z: A iso](x: trn->Z^) => None";

  DO(expect_errors_at(src, {
    {3, "illegal type for parameter"},
    {4, "illegal type for parameter"}}, "verify"));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginAdaptsLeftToRight)
{
  // Substituting trn->Z^ for Y in Y->B gives (trn->Z^)->B. trn->Z^ is a trn, so
  // B is seen through a trn. Through Z^ first, a box would be a val, and an iso
  // would be an iso^ (#7706). iso->Z^ is an iso, so a box through it is a tag.
  const char* src =
    "class O\n"
    "class A\n"
    "  let name: O box = O\n"
    "trait Src[Y: O trn, B: A #any*]\n"
    "  fun box get(): Y->B\n"
    "trait IsoSrc[Y: O iso, B: A #any*]\n"
    "  fun box get(): Y->B\n"
    "trait Views[Y: A trn]\n"
    "  fun get(): trn->Y^\n"
    "trait BoxSrc[Y: O box, B: A #any*]\n"
    "  fun box get(): Y->B\n"
    "primitive P\n"
    "  fun a[Z: O trn](s: Src[trn->Z^, A box] box): A val => s.get()\n"
    "  fun b[X: O trn, Z: O trn](s: Src[X->Z^, A iso] box): A iso^ => s.get()\n"
    "  fun c[Z: O trn](s: IsoSrc[iso->Z^, A box] box): A val => s.get()\n"
    "  fun d[Y: A trn](v: Views[Y] val): O val => v.get().name\n"
    "  fun e[Z: O trn](s: BoxSrc[box->Z^, A box] box): A val => s.get()";

  DO(expect_errors_at(src, {
    {13, "function body isn't the result type"},
    {14, "function body isn't the result type"},
    {15, "function body isn't the result type"},
    {16, "function body isn't the result type"},
    {17, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginLeftToRightResultValid)
{
  // The viewpoints of NestedOriginAdaptsLeftToRight, returned with the
  // capability they have.
  const char* src =
    "class O\n"
    "class A\n"
    "  let name: O box = O\n"
    "trait Src[Y: O trn, B: A #any*]\n"
    "  fun box get(): Y->B\n"
    "trait IsoSrc[Y: O iso, B: A #any*]\n"
    "  fun box get(): Y->B\n"
    "trait Views[Y: A trn]\n"
    "  fun get(): trn->Y^\n"
    "trait BoxSrc[Y: O box, B: A #any*]\n"
    "  fun box get(): Y->B\n"
    "primitive P\n"
    "  fun a[Z: O trn](s: Src[trn->Z^, A box] box): A box => s.get()\n"
    "  fun b[X: O trn, Z: O trn](s: Src[X->Z^, A iso] box): A iso => s.get()\n"
    "  fun c[Z: O trn](s: IsoSrc[iso->Z^, A box] box): A tag => s.get()\n"
    "  fun d[Y: A trn](v: Views[Y] val): O box => v.get().name\n"
    "  fun e[Z: O trn](s: BoxSrc[box->Z^, A box] box): A box => s.get()";

  DO(test_compile(src, "verify"));
}

TEST_F(ViewpointWholeTypeTest, NestedTargetBoundCoversEachCapability)
{
  // (trn->X)^->A ref is a trn^, a val or a box. trn^ is below val, but through
  // a trn or an iso it isn't, and through a box it is a box. So a
  // viewpoint that can be each of the three isn't a supertype of what Keep
  // returns.
  const char* src =
    "class A\n"
    "class O\n"
    "class Keep\n"
    "  var t: A trn = A\n"
    "  var i: A iso = A\n"
    "  var b: A box = A\n"
    "  fun ref trn_view(): A trn => t\n"
    "  fun ref iso_view(): A iso => i\n"
    "  fun ref box_view(): A box => b\n"
    "interface TrnViewOf[R: #any*]\n"
    "  fun ref trn_view(): R\n"
    "type TrnView[U: O #any] is TrnViewOf[trn->U^->A ref]\n"
    "interface IsoViewOf[R: #any*]\n"
    "  fun ref iso_view(): R\n"
    "type IsoView[U: O #any] is IsoViewOf[iso->U^->A ref]\n"
    "interface BoxViewOf[R: #any*]\n"
    "  fun ref box_view(): R\n"
    "type BoxView[U: O #any] is BoxViewOf[box->U^->A ref]\n"
    "primitive P\n"
    "  fun t[X: O #read](k: Keep ref): TrnView[trn->X] ref => k\n"
    "  fun i[X: O #read](k: Keep ref): IsoView[trn->X] ref => k\n"
    "  fun b[X: O #read](k: Keep ref): BoxView[trn->X] ref => k";

  DO(expect_errors_at(src, {
    {20, "function body isn't the result type"},
    {21, "function body isn't the result type"},
    {22, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginOfTargetThatCanBeATuple)
{
  // Through an iso^ or trn^ origin, a type that can be a tuple adapts as it
  // does through val. trn->Z^ and iso->Z^ aren't ephemeral, so that doesn't
  // apply, although Z^ is.
  const char* src =
    "class O\n"
    "trait Src[Y: O trn, B: Any ref]\n"
    "  fun ref get(): Y->B\n"
    "trait IsoSrc[Y: O iso, B: Any ref]\n"
    "  fun ref get(): Y->B\n"
    "primitive P\n"
    "  fun a[Z: O trn, Q: Any ref](s: Src[trn->Z^, Q] ref): Any val =>\n"
    "    s.get()\n"
    "  fun b[Z: O trn, Q: Any ref](s: IsoSrc[iso->Z^, Q] ref): Any val =>\n"
    "    s.get()\n"
    "  fun c[Z: O trn, Q: Any ref](s: Src[trn->Z^, Q] ref): Any trn =>\n"
    "    s.get()\n"
    "  fun d[Z: O trn, Q: Any ref](s: IsoSrc[iso->Z^, Q] ref): Any iso =>\n"
    "    s.get()";

  DO(expect_errors_at(src, {
    {8, "function body isn't the result type"},
    {10, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginWithRefRightSide)
{
  // Y->B is Z^->A ref when the right side of Y is a ref class, as in a. In b
  // and c, the ! makes Y a box, and an iso through a box is a tag. In d, the ^
  // makes Y a trn^.
  const char* src =
    "class O\n"
    "class A\n"
    "type View[L: O #any*, R: Any #any*] is L->R\n"
    "trait SrcOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Src[Y: O #any*, B: A #any*] is SrcOf[Y->B]\n"
    "primitive P\n"
    "  fun a[Z: O trn, Q: O ref](s: Src[Z^->Q, A ref] ref): A trn^ => s.get()\n"
    "  fun b[Z: O trn, Q: O ref](s: Src[View[Z, Q]!, A iso] ref): A iso =>\n"
    "    s.get()\n"
    "  fun c[Z: O trn, Q: O ref](s: Src[View[Z, Q]!, A iso] ref): A tag =>\n"
    "    s.get()\n"
    "  fun d[Z: O trn, Q: O ref](s: Src[View[Z, Q]^, A box] ref): A val =>\n"
    "    s.get()";

  DO(expect_errors_at(src, {
    {10, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginOfEphemeralTarget)
{
  // Z^->W is a trn^ or a val. trn->trn^ is a trn, so with a ref W the result is
  // a trn.
  const char* src =
    "class O\n"
    "class A\n"
    "interface SrcOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Src[Y: O #any*] is SrcOf[trn->Y->A trn^]\n"
    "primitive P\n"
    "  fun a[Z: O trn, W: O #read](s: Src[Z^->W] ref): A val => s.get()\n"
    "  fun b[Z: O trn, W: O #read](s: Src[Z^->W] ref): A box => s.get()";

  DO(expect_errors_at(src, {{7, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginInsideWholeTypeStep)
{
  // The ! or ^ applies to the inner viewpoint before the trn does. In a, the
  // inner one is an iso^! or a val, and trn->iso is an iso. In b and c, it is a
  // trn^ or a val or box, and trn->trn^ is a trn.
  const char* src =
    "class O\n"
    "class A\n"
    "type View[L: O #any*, R: Any #any*] is L->R\n"
    "interface AliasedOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Aliased[U: O #any*] is AliasedOf[trn->View[U, A ref]!]\n"
    "interface ConsumedOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Consumed[U: O #any*] is ConsumedOf[trn->View[U, A ref]^]\n"
    "class KeepTrn\n"
    "  var a: A trn = A\n"
    "  fun ref get(): A trn => a\n"
    "class New\n"
    "  fun ref get(): A trn^ => A\n"
    "primitive P\n"
    "  fun a[Z: O iso, W: O #read](s: Aliased[Z^->W] ref): A val => s.get()\n"
    "  fun b[X: O #read](k: KeepTrn ref): Consumed[trn->X] ref => k\n"
    "  fun c[X: O #read](k: New ref): Consumed[trn->X] ref => k";

  DO(expect_errors_at(src, {
    {16, "function body isn't the result type"},
    {17, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginThatCanBeATagRejected)
{
  // box->Z^ is a tag when Z is an iso, and iso->X is a tag when X is a box.
  // Nothing can be read through a tag.
  const char* src =
    "class O\n"
    "class A\n"
    "trait SrcOf[R: #any*]\n"
    "  fun box get(): R\n"
    "type Src[Y: O #any, B: A #any] is SrcOf[Y->B]\n"
    "primitive P\n"
    "  fun a[Z: O iso](s: Src[box->Z^, A box] box): A val => s.get()\n"
    "  fun b[X: O #read](s: Src[iso->X, A val] box): A val => s.get()\n"
    "  fun c[X: O ref](s: Src[iso->X, A val] box): A val => s.get()";

  DO(expect_errors_at(src, {
    {7, "can't be a viewpoint, because it can be a tag"},
    {8, "can't be a viewpoint, because it can be a tag"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginOfEphemeralIsoIsVal)
{
  // T^->U is an iso^ when U is an iso, and a box through an iso^ is a val.
  // T^->U is a val when U is a box, and an iso through a val is a val. Through
  // U first, both would be a tag.
  const char* src =
    "class O\n"
    "class A\n"
    "trait SrcOf[R: #any*]\n"
    "  fun box get(): R\n"
    "type Src[Y: O #any*, B: A #any] is SrcOf[Y->B]\n"
    "primitive P\n"
    "  fun a[T: O iso, U: O iso](s: Src[T^->U, A box] box): A val => s.get()\n"
    "  fun b[T: O iso, U: O box](s: Src[T^->U, A iso] box): A val => s.get()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, NestedLeftUpperBoundCoversEachCapability)
{
  // In a, b, d and e, the outer view is of a trn^ or a val. In c, it is of an
  // iso^ or a val. A trn^ or iso^ is below val, but the outer view of it isn't
  // below the outer view of a val. With a ref W or X, a and d are a trn, b is
  // an iso, and c and e are a tag.
  const char* src =
    "class O\n"
    "class A\n"
    "class N\n"
    "  let f: A iso = A\n"
    "trait TrnOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Trn[U: O #any] is TrnOf[trn->U^->A ref]\n"
    "trait IsoOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Iso[U: O #any] is IsoOf[iso->U^->A ref]\n"
    "trait BoxOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Box[Y: O #any*] is BoxOf[box->Y->A iso]\n"
    "trait DeepOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Deep[U: O #any, V: O #any] is DeepOf[trn->U^->V^->A ref]\n"
    "trait Views[Y: N #any*]\n"
    "  fun ref get(): Y\n"
    "primitive P\n"
    "  fun a[Y: O trn, W: O #read](s: Trn[trn->Y^->W] ref): A val => s.get()\n"
    "  fun b[Y: O trn, W: O #read](s: Iso[trn->Y^->W] ref): A val => s.get()\n"
    "  fun c[Y: O trn, W: O #read](s: Box[Y^->W] ref): A val => s.get()\n"
    "  fun d[X: O #read](s: Deep[O trn, trn->X] ref): A val => s.get()\n"
    "  fun e[Y: O trn, W: N #read](s: Views[box->Y^->W] ref): A val =>\n"
    "    s.get().f";

  DO(expect_errors_at(src, {
    {20, "function body isn't the result type"},
    {21, "function body isn't the result type"},
    {22, "function body isn't the result type"},
    {23, "function body isn't the result type"},
    {25, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedLeftUpperBoundOfEachCapabilityValid)
{
  // a, b, d and e return what is above each capability the viewpoint can have.
  // In c, it is an iso^ or a val, and an iso^ can be a val.
  const char* src =
    "class O\n"
    "class A\n"
    "class N\n"
    "  let f: A iso = A\n"
    "trait TrnOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Trn[U: O #any] is TrnOf[trn->U^->A ref]\n"
    "trait IsoOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Iso[U: O #any] is IsoOf[iso->U^->A ref]\n"
    "trait BoxOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Box[Y: O #any*] is BoxOf[box->Y->A iso]\n"
    "trait DeepOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Deep[U: O #any, V: O #any] is DeepOf[trn->U^->V^->A ref]\n"
    "trait Views[Y: N #any*]\n"
    "  fun ref get(): Y\n"
    "primitive P\n"
    "  fun a[Y: O trn, W: O #read](s: Trn[trn->Y^->W] ref): A box => s.get()\n"
    "  fun b[Y: O trn, W: O #read](s: Box[Y^->W] ref): A tag => s.get()\n"
    "  fun c[Y: O trn, W: O #read](s: Iso[iso->Y^->W] ref): A val => s.get()\n"
    "  fun d[X: O #read](s: Deep[O trn, trn->X] ref): A box => s.get()\n"
    "  fun e[Y: O trn, W: N #read](s: Views[box->Y^->W] ref): A tag =>\n"
    "    s.get().f";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, NestedLeftUpperBoundOfTypeParamWithSet)
{
  // The result has to be right for each capability of B on its own. When W and
  // B are a ref, a is a trn, b is an iso and c is a box, but val->B is a val.
  // In d, B is an iso, a val or a tag. An iso B gives an iso^ or a val there.
  const char* src =
    "class O\n"
    "class A\n"
    "interface TrnOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Trn[U: O #any*, B: A #any] is TrnOf[trn->U->B]\n"
    "interface IsoOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Iso[U: O #any*, B: A #any] is IsoOf[iso->U->B]\n"
    "interface BoxOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Box[U: O #any*, B: A #any] is BoxOf[box->U->B]\n"
    "primitive P\n"
    "  fun a[Z: O trn, W: O #read, B: A #any](s: Trn[Z^->W, B] ref):\n"
    "    (val->B | None) => s.get()\n"
    "  fun b[Z: O trn, W: O #read, B: A #any](s: Iso[Z^->W, B] ref):\n"
    "    (val->B | None) => s.get()\n"
    "  fun c[Z: O trn, W: O #read, B: A #any](s: Box[Z^->W, B] ref):\n"
    "    (val->B | None) => s.get()\n"
    "  fun d[Z: O trn, W: O #read, B: A #send](s: Trn[Z^->W, B] ref):\n"
    "    (val->B | None) => s.get()\n"
    "  fun e[Z: O trn, W: O #read, B: A #any](s: Box[Z^->W, B] ref):\n"
    "    (box->B | None) => s.get()";

  DO(expect_errors_at(src, {
    {14, "function body isn't the result type"},
    {16, "function body isn't the result type"},
    {18, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedLeftWithoutReadableJoinHasUpperBound)
{
  // iso->Z^->X is an iso or a val. Their least upper bound is tag, which
  // nothing can be read through, but a val can be read through each of them.
  const char* src =
    "class O\n"
    "class A\n"
    "trait SrcOf[R: #any*]\n"
    "  fun box get(): R\n"
    "type Src[Y: O #any*] is SrcOf[Y->A val]\n"
    "primitive P\n"
    "  fun a[Z: O trn, X: O #read](s: Src[iso->Z^->X] box): A val => s.get()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, NestedTargetLowerBoundOfEachCapabilityValid)
{
  // The viewpoints of NestedTargetBoundCoversEachCapability. What Keep returns
  // here is below each capability they can have.
  const char* src =
    "class A\n"
    "class O\n"
    "class Keep\n"
    "  fun ref get_trn(): A trn^ => A\n"
    "  fun ref get_iso(): A iso^ => A\n"
    "interface TrnOf[R: #any*]\n"
    "  fun ref get_trn(): R\n"
    "type Trn[U: O #any] is TrnOf[trn->U^->A ref]\n"
    "interface IsoOf[R: #any*]\n"
    "  fun ref get_iso(): R\n"
    "type Iso[U: O #any] is IsoOf[iso->U^->A ref]\n"
    "interface BoxOf[R: #any*]\n"
    "  fun ref get_trn(): R\n"
    "type Box[U: O #any] is BoxOf[box->U^->A ref]\n"
    "primitive P\n"
    "  fun a[X: O #read](k: Keep ref): Trn[trn->X] ref => k\n"
    "  fun b[X: O #read](k: Keep ref): Iso[trn->X] ref => k\n"
    "  fun c[X: O #read](k: Keep ref): Box[trn->X] ref => k";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, NestedOriginOfTypeParamTargetHasLowerBound)
{
  // Z^->R is a trn^ or a val. An iso type parameter is an iso^ or a val through
  // it, and an iso^ can be either.
  const char* src =
    "class O\n"
    "class A\n"
    "interface SrcOf[R: #any*]\n"
    "  fun box get(): R\n"
    "type Src[Y: O #any*, B: A #any*] is SrcOf[Y->B]\n"
    "trait Iso[Z: O trn, R: O #read, W: A iso]\n"
    "  fun box get(): W^\n"
    "primitive P\n"
    "  fun a[Z: O trn, R: O #read, W: A iso](s: Iso[Z, R, W] box):\n"
    "    Src[Z^->R, W] box\n"
    "  => s\n"
    "  fun b[Z: O trn, R: O #read, W: A iso](x: W): Z^->R->W => consume x";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, NestedViewpointsHaveLowerBoundFromListedCaps)
{
  // One of the sides has no lower bound that the other can adapt, or it's a
  // capability set, but one capability is below each that the viewpoint has.
  const char* src =
    "class O\n"
    "class A\n"
    "type View[L: #any*, R: #any*] is L->R\n"
    "type Alias[X: #any*] is X!\n"
    "interface Get[R: #any*]\n"
    "  fun ref get(): R\n"
    "interface SrcOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Src[Y: O #any, B: A #any] is SrcOf[Y->B]\n"
    "class Keep\n"
    "  fun ref get(): A iso^ => recover A end\n"
    "primitive P\n"
    "  fun a[Z: O #read, W: O trn, T: A iso](g: Get[T^] ref):\n"
    "    View[View[Z, W], View[Z, T]] => g.get()\n"
    "  fun b[Z: O #read, Y: O #read, W: O trn, T: A iso](g: Get[T^] ref):\n"
    "    View[View[Z, W], View[Y, T]] => g.get()\n"
    "  fun c[U: O val, Z: O #read](g: Get[A val] ref):\n"
    "    Alias[View[U, View[Z, A trn]]] => g.get()\n"
    "  fun d[X: O #read, W: O trn, B: A #any](k: Keep ref):\n"
    "    Src[X->W, B] ref => k";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, NestedViewpointInsideValHasClosestBound)
{
  // Everything here is seen through a val. In a and b, the inner viewpoint is an
  // iso^ or a val, so its alias is an iso or a val, and both are a val through a
  // val. In c and d, it can also be a tag, and a val is below val and tag.
  const char* src =
    "class O\n"
    "type V[L: Any #any*, R: Any #any*] is L->R\n"
    "class H[X: O #any*]\n"
    "  var f: X!\n"
    "  new create(f': X!) => f = consume f'\n"
    "class K\n"
    "  fun ref get(): O val => O\n"
    "interface GetOf[R: #any*]\n"
    "  fun ref get(): R\n"
    "type Get[X: O #any*, Y: O iso] is GetOf[val->X->Y^]\n"
    "interface SetOf[R: #any*]\n"
    "  fun ref set(x: R)\n"
    "type Set[X: O #any*, Y: O iso] is SetOf[val->X->Y^]\n"
    "primitive P\n"
    "  fun a[A: O #read, B: O iso](h: H[V[V[B, B^], A]] val): O val => h.f\n"
    "  fun b[A: O #read, B: O iso](h: H[V[V[O iso, B^], A]] val): O val =>\n"
    "    h.f\n"
    "  fun c[A: O #read, B: O iso](k: K ref): Get[trn->A, B] ref => k\n"
    "  fun d[A: O #read, B: O iso](s: Set[trn->A, B] ref, x: O val) =>\n"
    "    s.set(x)";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, FieldChainThroughTypeParamWithOneCapability)
{
  // o.mid has one capability: a trn, or an iso in b, where o is an iso. So
  // o.mid.leaf has that capability too, and can be written through.
  const char* src =
    "class Leaf\n"
    "  var n: U64 = 0\n"
    "  let s: String trn = String\n"
    "  fun ref set(v: U64) => n = v\n"
    "  fun box str(): this->String trn => s\n"
    "class Mid\n"
    "  let leaf: Leaf ref = Leaf\n"
    "  let arr: Array[Leaf] ref = Array[Leaf]\n"
    "class Owner[M: Mid #read]\n"
    "  let mid: M\n"
    "  new create(m: M) => mid = m\n"
    "class UniqueOwner[M: Mid trn]\n"
    "  let mid: M\n"
    "  new create(m: M) => mid = consume m\n"
    "primitive P\n"
    "  fun a[M: Mid trn](o: UniqueOwner[M] trn) => o.mid.leaf.n = 7\n"
    "  fun b[M: Mid trn](o: UniqueOwner[M] iso) => o.mid.leaf.n = 7\n"
    "  fun c[M: Mid ref](o: Owner[M] trn) => o.mid.leaf.n = 7\n"
    "  fun d[M: Mid trn](o: UniqueOwner[M] trn): String box =>\n"
    "    o.mid.leaf.str()\n"
    "  fun d2[M: Mid trn](o: UniqueOwner[M] trn): String trn =>\n"
    "    (consume o).mid.leaf.str()\n"
    "  fun e[M: Mid trn](o: UniqueOwner[M] trn) =>\n"
    "    try (consume o).mid.arr(0)?.set(1) end\n"
    "  fun f[M: Mid trn](o: UniqueOwner[M] trn) =>\n"
    "    for x in (consume o).mid.arr.values() do x.set(1) end";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, FieldChainThroughTypeParamThatCanBeValRejected)
{
  // In a and b, M can be a val. In c, o is a box. So o.mid can be a val or a
  // box, and nothing can be written through it.
  const char* src =
    "class Leaf\n"
    "  var n: U64 = 0\n"
    "class Mid\n"
    "  let leaf: Leaf ref = Leaf\n"
    "class Owner[M: Mid #read]\n"
    "  let mid: M\n"
    "  new create(m: M) => mid = m\n"
    "class UniqueOwner[M: Mid trn]\n"
    "  let mid: M\n"
    "  new create(m: M) => mid = consume m\n"
    "primitive P\n"
    "  fun a[M: Mid #read](o: Owner[M] trn) => o.mid.leaf.n = 7\n"
    "  fun b[M: Mid val](o: Owner[M] trn) => o.mid.leaf.n = 7\n"
    "  fun c[M: Mid trn](o: UniqueOwner[M] box) => o.mid.leaf.n = 7";

  DO(expect_errors_at(src, {
    {12, "left side is immutable"},
    {13, "left side is immutable"},
    {14, "left side is immutable"}}));
}

TEST_F(ViewpointWholeTypeTest, LocalOfViewpointThatIsValStaysVal)
{
  // A viewpoint through a val is a val for an iso or trn target, and a val is
  // its own alias. The left side can be a class, a type parameter or another
  // viewpoint (#6990). In f, it can be a val or a box, and every viewpoint
  // through a val or box is its own alias too.
  const char* src =
    "class A\n"
    "class O\n"
    "  let f: A iso = recover A end\n"
    "class Holder[B]\n"
    "  let f: B\n"
    "  new create(b: B) => f = consume b\n"
    "trait Get[B]\n"
    "  fun get(): B\n"
    "trait View[X: Con #read, B] is Get[X->B]\n"
    "type Nested[L: #any*, R: #any*] is L->R\n"
    "class Wrap[W: O val]\n"
    "  let o: W\n"
    "  new create(o': W) => o = o'\n"
    "  fun box m(): A val => let x = o.f; x\n"
    "primitive P\n"
    "  fun a[B](h: Holder[B] val): val->B => let x = h.f; x\n"
    "  fun b[B](s: View[O val, B] box): val->B => let x = s.get(); x\n"
    "  fun c[X: O val, B](y: X->B): val->B => let x = y; x\n"
    "  fun d[W: O val](s: View[W, A iso] box): A val => let x = s.get(); x\n"
    "  fun e[W: O val](w: Wrap[W] trn): A val => let x = w.o.f; x\n"
    "  fun f[X: O #read, B: A #any](s: Get[Nested[box->X, B]] box):\n"
    "    Nested[box->X, B] => let x = s.get(); x\n"
    "  fun g[W: O val, X: O #read, B: A #any](s: Get[Nested[X->W, B]] box):\n"
    "    val->B => let x = s.get(); x";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, LocalOfEphemeralViewpointThatIsNeverMutable)
{
  // X can only be box or tag, so neither the pair's element nor T^->X can be an
  // iso^. The set that X's constraint gives, #alias, has ref in it.
  const char* types =
    "class C\n"
    "class Two[A: Any #any, B: Any #any]\n"
    "  let pair: (A, B)\n"
    "  new create(a: A, b: B) => pair = (consume a, consume b)\n"
    "primitive P\n";
  std::string src = types;
  src +=
    "  fun first[X: (C box | C tag)](h: Two[X, C iso] iso): X =>\n"
    "    let p = (consume h).pair\n"
    "    let y: C tag = p._1\n"
    "    p._1\n"
    "  fun written[X: (C box | C tag), T: C iso](x: C val) =>\n"
    "    let y: T^->X = x\n"
    "  fun nested[X: (C box | C tag), W: C #read, T: C iso](x: C val) =>\n"
    "    let y: T^->W->X = x\n";

  TEST_COMPILE(src.c_str());

  TearDown();
  SetUp();

  // With ref, two copies of the element would be two C iso.
  src = types;
  src +=
    "  fun first[X: (C ref | C tag)](h: Two[X, C iso] iso) =>\n"
    "    let p = (consume h).pair\n"
    "    let y: X = p._1\n"
    "    let z: X = p._1\n"
    "  fun written[X: (C ref | C tag), T: C iso](x: C iso) =>\n"
    "    let y: T^->X = consume x\n";

  DO(expect_errors_at(src.c_str(), {
    {8, "right side must be a subtype of left side"},
    {9, "right side must be a subtype of left side"},
    {11, "Invalid type for field of assignment"}}));
}

TEST_F(ViewpointWholeTypeTest, LocalOfViewpointInIftypeOnEphemeral)
{
  // In each branch, A can only be an iso^ or a trn^, but it is written without
  // the `^`. ref->A, iso->A, and trn->A are a C iso or C trn there, which a
  // local can have.
  std::string types =
    "class C\n"
    "type V[T: Any #any] is ref->T\n"
    "type VIso[T: Any #any] is iso->T\n"
    "primitive P\n";
  std::string src = types +
    "  fun param[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: ref->A = x end\n"
    "  fun iso_param[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: iso->A = x end\n"
    "  fun view[W: C #read, A: C iso](x: W->A) =>\n"
    "    iftype A <: (C iso^ | C ref) then let q: W->A = x end\n"
    "  fun inferred[A: (C trn | C ref)](x: ref->A) =>\n"
    "    iftype A <: (C trn^ | C val) then\n"
    "      let y = consume x\n"
    "      let q: C box = y\n"
    "    end\n"
    "  fun trn_inferred[A: (C trn | C ref)](x: trn->A) =>\n"
    "    iftype A <: (C trn^ | C val) then\n"
    "      let y = consume x\n"
    "      let q: C box = y\n"
    "    end\n"
    "  fun pattern[A: C #any](x: A) =>\n"
    "    iftype A <: C trn^ then\n"
    "      match consume x | let q: ref->A => None end\n"
    "    end\n"
    "  fun iso_pattern[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then\n"
    "      match consume x | let q: iso->A => None end\n"
    "    end\n"
    "  fun whole[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: V[A] = consume x end\n"
    "  fun iso_whole[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: VIso[A] = consume x end\n";

  TEST_COMPILE(src.c_str());

  TearDown();
  SetUp();

  // With a `^` in the type itself, a local can't have it.
  src = types +
    "  fun param[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: ref->A^ = consume x end\n"
    "  fun iso_param[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: iso->A^ = consume x end\n"
    "  fun written[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: A^ = consume x end\n"
    "  fun whole[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: V[A]^ = consume x end\n"
    "  fun iso_whole[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then let q: VIso[A]^ = consume x end\n";

  DO(expect_errors_at(src.c_str(), {
    {6, "Invalid type for field of assignment"},
    {8, "Invalid type for field of assignment"},
    {10, "Invalid type for field of assignment"},
    {12, "Invalid type for field of assignment"},
    {14, "Invalid type for field of assignment"}}));
}

TEST_F(ViewpointWholeTypeTest, AliasOfViewpointThatIsValRejectsTag)
{
  // The type argument in each result type is the alias of a viewpoint through a
  // val, so it is a val.
  const char* src =
    "class A\n"
    "class O\n"
    "type View[L: O #any*, R: Any #any*] is L->R\n"
    "interface Get[R: Any #any*]\n"
    "  fun get(): R\n"
    "primitive P\n"
    "  fun a[W: O val](s: Get[A tag] box): Get[View[trn->W, A iso]!] box => s\n"
    "  fun b[W: O val](s: Get[A tag] box): Get[View[W, A iso]!] box => s\n"
    "  fun c[W: O val, X: O #read](s: Get[A tag] box):\n"
    "    Get[View[X->W, A iso]!] box => s\n"
    "  fun d[W: O val](s: Get[A val] box): Get[View[trn->W, A iso]!] box => s";

  DO(expect_errors_at(src, {
    {7, "function body isn't the result type"},
    {8, "function body isn't the result type"},
    {10, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, NestedOriginOfIntersection)
{
  // Both members have the capability of the same viewpoint, or of two that are
  // both a trn.
  const char* src =
    "trait TA\n"
    "trait TB\n"
    "class O\n"
    "type View[L: O #any*, R: Any #any*] is L->R\n"
    "primitive P\n"
    "  fun a[W: O trn](x: View[trn->W, (TA ref & TB ref)]) => None\n"
    "  fun b[W: O val](x: View[box->W, (TA ref & TB ref)]) => None\n"
    "  fun c[W: O #read](x: View[trn->W, (TA ref & TB ref)]) => None\n"
    "  fun d[W: O trn, X: O trn](\n"
    "    x: (View[trn->W, TA ref] & View[trn->X, TB ref])) => None";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, NestedOriginsOfIntersectionThatDifferRejected)
{
  // The first member is a trn. The second is a val, or can be one.
  const char* src =
    "trait TA\n"
    "trait TB\n"
    "class O\n"
    "type View[L: O #any*, R: Any #any*] is L->R\n"
    "primitive P\n"
    "  fun a[W: O trn, X: O val](\n"
    "    x: (View[trn->W, TA ref] & View[trn->X, TB ref])) => None\n"
    "  fun b[W: O trn, X: O #read](\n"
    "    x: (View[trn->W, TA ref] & View[trn->X, TB ref])) => None";

  DO(expect_errors_at(src, {
    {7, "can't be members of the same intersection type"},
    {9, "can't be members of the same intersection type"}}));
}

TEST_F(ViewpointWholeTypeTest, IsoOrTrnViewOfEphemeralTrnParamInBindings)
{
  // Y^ is a trn^, but none of these viewpoints can be an iso^ or a trn^, so a
  // parameter, a field and a local can hold one.
  const char* src =
    "class A\n"
    "class O\n"
    "trait Src[T: A #any*]\n"
    "  fun get(): T^\n"
    "class Sink[T: A #any]\n"
    "  fun put(x: T) => None\n"
    "class C[X: O iso, Y: A trn]\n"
    "  var f: X->Y^\n"
    "  new create(x: X->Y^) => f = consume x\n"
    "primitive P\n"
    "  fun a[Y: A trn](s: Src[trn->Y^] val): A box => let x = s.get(); x\n"
    "  fun b[X: O trn, Y: A trn](s: Src[X->Y^] val): A box =>\n"
    "    let x: X->Y^ = s.get(); x\n"
    "  fun c[Y: A trn](x: trn->Y^): A trn^ => consume x\n"
    "  fun d[Y: A trn](x: iso->Y^): A iso^ => consume x\n"
    "  fun e[X: O iso, Y: A trn](x: X->Y^): A iso^ => consume x\n"
    "  fun f[X: O #read, Y: A trn](x: iso->X->Y^): A tag => x\n"
    "  fun g[Y: A trn](s: Sink[trn->Y^], x: trn->Y^) => s.put(consume x)";

  DO(test_compile(src, "verify"));
}

TEST_F(ViewpointWholeTypeTest, TrnViewOfEphemeralIsoParamInLocalRejected)
{
  // trn->Z^ is an iso^, which a local with a written type can't hold.
  const char* src =
    "class A\n"
    "trait Src[T: A #any*]\n"
    "  fun get(): T^\n"
    "primitive P\n"
    "  fun a[Z: A iso](s: Src[trn->Z^] val) =>\n"
    "    let x: trn->Z^ = s.get()";

  DO(expect_errors_at(src, {{6, "Invalid type for field of assignment"}}));
}

// Each viewpoint gives an iso^ or a trn^, so its alias is an iso or a trn.
class AliasOfNestedViewpointTest : public ViewpointWholeTypeTest,
  public testing::WithParamInterface<const char*>
{
protected:
  const std::vector<std::string> views = {
    "View[View[X^, X^], X^]!",
    "View[View[X^, X], X^]!",
    "View[View[Y^, X^], X^]!"
  };

  // A program with one function for each {from, to} pair, which gives a value
  // of type `from` as a `to`. The first function is on line 6.
  static std::string conversions(
    const std::vector<std::pair<std::string, std::string>>& pairs)
  {
    std::string cap = GetParam();
    std::string src =
      "class A\n"
      "type View[L: A #any*, R: A #any*] is L->R\n"
      "interface Source[R: A #any*]\n"
      "  fun get(): R\n"
      "primitive P\n";
    size_t n = 0;

    for(auto& p : pairs)
    {
      src += "  fun f" + std::to_string(n++) + "[X: A " + cap + ", Y: A " +
        cap + "](s: Source[" + p.first + "] box): " + p.second +
        " => s.get()\n";
    }

    return src;
  }
};

TEST_P(AliasOfNestedViewpointTest, IsThePlainCapability)
{
  std::string plain = std::string("A ") + GetParam();
  std::vector<std::pair<std::string, std::string>> pairs;

  for(auto& view : views)
  {
    pairs.push_back({view, plain});
    pairs.push_back({plain, view});
  }

  std::string src = conversions(pairs);
  TEST_COMPILE(src.c_str());
}

TEST_P(AliasOfNestedViewpointTest, IsNotEphemeral)
{
  std::vector<std::pair<std::string, std::string>> pairs;
  std::vector<std::pair<size_t, const char*>> errors;

  for(auto& view : views)
  {
    for(std::string to : {std::string(GetParam()) + "^", std::string("val"),
      std::string("ref")})
    {
      errors.push_back(
        {6 + pairs.size(), "function body isn't the result type"});
      pairs.push_back({view, "A " + to});
    }
  }

  std::string src = conversions(pairs);
  DO(expect_errors_at(src.c_str(), errors));
}

TEST_P(AliasOfNestedViewpointTest, CaptureAsTheSameTypeRejected)
{
  // `y` is an alias of an iso or a trn, so it is only a tag or a box.
  std::string src = std::string(
    "class A\n"
    "type View[L: A #any*, R: A #any*] is L->R\n"
    "interface Source[R: A #any*]\n"
    "  fun get(): R\n"
    "primitive P\n"
    "  fun f[X: A ") + GetParam() +
    "](s: Source[View[View[X^, X^], X^]!] box) =>\n"
    "    match s.get()\n"
    "    | let y: View[View[X^, X^], X^]! => None\n"
    "    end";

  DO(expect_errors_at(src.c_str(),
    {{8, "this capture violates capabilities"}}));
}

INSTANTIATE_TEST_SUITE_P(ViewpointWholeType, AliasOfNestedViewpointTest,
  testing::Values("iso", "trn"));

TEST_F(ViewpointWholeTypeTest, AliasOfNestedViewpointFitsAnyConstraint)
{
  // The alias is never an iso^ or a trn^, which #any doesn't allow.
  const char* src =
    "class A\n"
    "type View[L: A #any*, R: A #any*] is L->R\n"
    "interface Source[R: A #any]\n"
    "  fun get(): R\n"
    "primitive P\n"
    "  fun a[X: A iso](s: Source[View[View[X^, X^], X^]!] box) => None\n"
    "  fun b[X: A trn](s: Source[View[View[X^, X^], X^]!] box) => None";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, ViewpointWithATypeParameterTwiceIsVal)
{
  // W->X^->W is a trn^ or a val, and a box seen through each is a val. W is the
  // same capability in both places, so it can't be a box and then a ref.
  const char* src =
    "class A\n"
    "class O\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "interface Source[R: Any #any*]\n"
    "  fun get(): R\n"
    "primitive P\n"
    "  fun f[W: O #read, X: O trn](s: Source[View[W->X^->W, A box]] val):\n"
    "    A val\n"
    "  =>\n"
    "    s.get()";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, UnionFieldReadThroughAViewpointOfItsClass)
{
  // The result of `get` is a Holder[A] trn. A read through it is a trn, a val
  // or a box, and each fits in the union.
  const char* src =
    "class C\n"
    "class Holder[A: C #any]\n"
    "  let c: (A | C trn)\n"
    "  new create(c': (A | C trn)) => c = consume c'\n"
    "interface Source[R: Any #any*]\n"
    "  fun ref get(): R\n"
    "primitive P\n"
    "  fun f[A: C #read, B: C trn](s: Source[B->B^->Holder[A] trn] ref):\n"
    "    (A | C trn)\n"
    "  =>\n"
    "    s.get().c";

  TEST_COMPILE(src);
}

TEST_F(ViewpointWholeTypeTest, RecoverOfViewpointIsNotEphemeral)
{
  // iso->X^ is an iso for a trn X. Recovering an iso gives the same iso, so the
  // `^` of X isn't part of the result.
  const char* types =
    "class A\n"
    "interface Source[X: A trn]\n"
    "  fun get(): iso->X^\n"
    "  fun plain(): A iso\n"
    "primitive P\n";

  std::string valid = std::string(types) +
    "  fun a[X: A trn](s: Source[X] box): A iso => recover iso s.get() end\n"
    "  fun b[X: A trn](s: Source[X] box): A tag => recover iso s.get() end\n"
    "  fun c[X: A trn](s: Source[X] box) =>\n"
    "    var y = recover iso s.get() end\n"
    "    y = s.plain()";
  TEST_COMPILE(valid.c_str());

  std::string rejected = std::string(types) +
    "  fun a[X: A trn](s: Source[X] box): A iso^ => recover iso s.get() end\n"
    "  fun b[X: A trn](s: Source[X] box): A val => recover iso s.get() end\n"
    "  fun c[X: A trn](s: Source[X] box): A ref => recover iso s.get() end";
  DO(expect_errors_at(rejected.c_str(), {
    {6, "function body isn't the result type"},
    {7, "function body isn't the result type"},
    {8, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, RecoverOfMembersWithViewpointsIsNotEphemeral)
{
  // Each viewpoint is an iso, as in RecoverOfViewpointIsNotEphemeral.
  const char* types =
    "class A\n"
    "class B\n"
    "type W[X: A trn] is iso->X^\n"
    "interface Source[X: A trn, Y: B trn]\n"
    "  fun alias(): W[X]\n"
    "  fun tuple(): (iso->X^, iso->Y^)\n"
    "  fun union(): (iso->X^ | iso->Y^)\n"
    "primitive P\n";

  std::string valid = std::string(types) +
    "  fun a[X: A trn, Y: B trn](s: Source[X, Y] box): A iso =>\n"
    "    recover iso s.alias() end\n"
    "  fun b[X: A trn, Y: B trn](s: Source[X, Y] box): (A iso, B iso) =>\n"
    "    recover iso s.tuple() end\n"
    "  fun c[X: A trn, Y: B trn](s: Source[X, Y] box): (A iso | B iso) =>\n"
    "    recover iso s.union() end";
  TEST_COMPILE(valid.c_str());

  std::string rejected = std::string(types) +
    "  fun a[X: A trn, Y: B trn](s: Source[X, Y] box): A iso^ =>\n"
    "    recover iso s.alias() end\n"
    "  fun b[X: A trn, Y: B trn](s: Source[X, Y] box): (A iso^, B iso^) =>\n"
    "    recover iso s.tuple() end\n"
    "  fun c[X: A trn, Y: B trn](s: Source[X, Y] box): (A iso^ | B iso^) =>\n"
    "    recover iso s.union() end";
  DO(expect_errors_at(rejected.c_str(), {
    {10, "function body isn't the result type"},
    {12, "function body isn't the result type"},
    {14, "function body isn't the result type"}}));
}

TEST_F(ViewpointWholeTypeTest, RecoverOfViewpointCanGiveAnEphemeral)
{
  // ref->X^ is a trn^, and val->X^ is a val.
  const char* src =
    "class A\n"
    "interface Source[X: A trn]\n"
    "  fun by_ref(): ref->X^\n"
    "  fun by_val(): val->X^\n"
    "primitive P\n"
    "  fun a[X: A trn](s: Source[X] val): A iso^ =>\n"
    "    recover iso s.by_ref() end\n"
    "  fun b[X: A trn](s: Source[X] val): A trn^ =>\n"
    "    recover trn s.by_ref() end\n"
    "  fun c[X: A trn](s: Source[X] val): A val =>\n"
    "    recover val s.by_val() end";

  TEST_COMPILE(src);
}

class RecoverOfViewpointToWrittenCapTest :
  public ViewpointWholeTypeTest,
  public testing::WithParamInterface<const char*>
{};

TEST_P(RecoverOfViewpointToWrittenCapTest, KeepsTheWrittenCap)
{
  // X has a capability set, but `X val` is always a val. So a val fits `y`.
  std::string src = std::string(
    "class A\n"
    "interface S[R: A #any*]\n"
    "  fun get(): R\n"
    "primitive P\n"
    "  fun f[X: A ") + GetParam() + "](s: S[box->X val] box) =>\n"
    "    var y = recover val s.get() end\n"
    "    y = recover val A end";

  TEST_COMPILE(src.c_str());
}

INSTANTIATE_TEST_SUITE_P(ViewpointWholeType,
  RecoverOfViewpointToWrittenCapTest, testing::Values("#any", "#read"));
