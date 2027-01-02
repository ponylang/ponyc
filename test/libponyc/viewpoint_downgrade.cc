#include <gtest/gtest.h>
#include <platform.h>
#include <ast/error.h>
#include <type/alias.h>
#include <type/cap.h>
#include <type/compattype.h>
#include <type/reify.h>
#include <type/viewpoint.h>

#include "util.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Programs that read a tuple, or a type parameter that can be one, through a
// consumed iso or trn. Two elements that aren't sendable can be the same
// object, so both become val. Whether they do can depend on type parameters.
class ViewpointDowngradeTest : public PassTest
{
protected:
  // Check that `src` fails at `pass` with exactly these errors, each on the
  // given line.
  void expect_errors_at(const char* src, const char* pass,
    std::vector<std::pair<size_t, const char*>> expected)
  {
    std::vector<const char*> messages;

    for(auto& e : expected)
      messages.push_back(e.second);

    messages.push_back(NULL);

    // A test can check several programs.
    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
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
  unsigned int first_error_frame_count(const char* text)
  {
    errormsg_t* e = errors_get_first(opt.check.errors);
    unsigned int count = 0;

    for(errormsg_t* f = (e != NULL) ? e->frame : NULL; f != NULL; f = f->frame)
    {
      if(strstr(f->msg, text) != NULL)
        count++;
    }

    return count;
  }

  // Whether some frame of the first error contains `text`.
  bool first_error_frame_has(const char* text)
  {
    return first_error_frame_count(text) > 0;
  }
};

static const char* const pair_src =
  "class Holder[A]\n"
  "  let pair: (A, A)\n"
  "  new create(a: A, b: A) => pair = (consume a, consume b)\n"
  "class Two[A, B]\n"
  "  let pair: (A, B)\n"
  "  new create(a: A, b: B) => pair = (consume a, consume b)\n"
  "class Cell[A]\n"
  "  var item: A\n"
  "  new create(a: A) => item = consume a\n"
  "class EphemBox[X: Any #any*]\n"
  "interface Keep[A: Any #any*]\n"
  "  fun box item(): this->A\n"
  "interface ItemOf[Give: #any*]\n"
  "  fun box item(): Give\n"
  "type Through[V: Any #any*, A: Any #any*] is ItemOf[V->A]\n"
  "class Origin\n";

// The line of `pair_src` that comes before a test's own first line.
static const size_t pair_lines = 16;

static std::string with_pair(const char* src)
{
  return std::string(pair_src) + src;
}

// `src` with `cap` in place of each `@`.
static std::string with_cap(std::string src, const char* cap)
{
  for(size_t at = src.find('@'); at != std::string::npos; at = src.find('@'))
    src.replace(at, 1, cap);

  return src;
}

#define COMPILE_AT(pass, src) DO(test_compile(with_pair(src).c_str(), pass))
#define REJECT_AT(pass, src, line, msg) \
  DO(expect_errors_at(with_pair(src).c_str(), pass, {{pair_lines + line, msg}}))

// Where a method can hold the text of a program: a trait's or an interface's
// default method goes to the types that provide it, and a literal's text to
// the literal's class.
static const char* const places[] = {
  "primitive P\n@",
  "class P\n@",
  "trait T\n@class P is T\n",
  "interface T\n@class P is T\n",
  "trait T\n@",
  "interface T\n@"
};

TEST_F(ViewpointDowngradeTest, NarrowingAfterReadKeepsIso)
{
  // Inside the iftype, neither element can be non-sendable, so the pair read
  // before it holds two iso.
  const char* fun =
    "  fun f[A: Any #any](h: Holder[A] iso): (String iso^ | None) =>\n"
    "    let p = (consume h).pair\n"
    "    iftype A <: String iso then (consume p)._1 else None end\n";

  for(const char* place : places)
  {
    std::string src = place;
    src.replace(src.find('@'), 1, fun);
    COMPILE_AT("verify", src.c_str());
  }
}

TEST_F(ViewpointDowngradeTest, NarrowingEachOfManySiblings)
{
  // The first element is an iso^ only where every other one is sendable. `open`
  // is the sibling that the iftype leaves out. The compiler's list of the parts
  // has room for 8 at first, so use more than that.
  const int count = 11;

  for(int open : {-1, 0, 8, count - 1})
  {
    std::string params, names, subs, supers;

    for(int i = 0; i < count; i++)
    {
      std::string name = "S" + std::to_string(i);
      params += ", " + name;
      names += ", " + name + ": Any #any";

      if(i == open)
        continue;

      subs += (subs.empty() ? "" : ", ") + name;
      supers += supers.empty() ? "Any val" : ", Any val";
    }

    params = params.substr(2);
    std::string src = "class Many[" + params + "]\n"
      "  let all: (Origin ref, " + params + ")\n"
      "  new create() ? => error\n"
      "primitive P\n"
      "  fun f[" + names.substr(2) + "](h: Many[" + params + "] iso):\n"
      "    (Origin iso^ | None)\n"
      "  =>\n"
      "    let q = (consume h).all\n"
      "    iftype (" + subs + ") <: (" + supers + ")\n"
      "    then (consume q)._1 else None end\n";
    SCOPED_TRACE(src);

    if(open < 0)
      COMPILE_AT("verify", src.c_str());
    else
      REJECT_AT("expr", src.c_str(), 9, "function body isn't the result type");
  }
}

TEST_F(ViewpointDowngradeTest, NarrowingThroughConstraintOfTheElement)
{
  // The condition narrows A. B is the element or its sibling, and its
  // constraint is A.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: Any #any, B: A](h: Holder[B] iso): (String iso^ | None) =>\n"
    "    let p = (consume h).pair\n"
    "    iftype A <: String iso then (consume p)._1 else None end\n"
    "  fun g[A: Any #any, B: A](h: Two[String ref, B] iso):\n"
    "    (String iso^ | None)\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    iftype A <: Any val then consume x else None end\n");

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any, B: A](h: Holder[B] iso): (String iso^ | None) =>\n"
    "    let p = (consume h).pair\n"
    "    iftype A <: String ref then (consume p)._1 else None end\n",
    4, "function body isn't the result type");

  REJECT_AT("expr",
    "primitive P\n"
    "  fun g[A: Any #any, B: A](h: Two[String ref, B] iso):\n"
    "    (String iso^ | None)\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    iftype A <: Any ref then consume x else None end\n",
    6, "function body isn't the result type");

  // The value leaves the branch, where T is narrowed and B isn't.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[W: Origin iso, T: Any #any, B: Cell[T] ref, C: Any #any](\n"
    "    h: Two[B, C] iso): (W^->(B, C) | None)\n"
    "  =>\n"
    "    let p = (consume h).pair\n"
    "    let s = iftype T <: Origin ref then consume p else None end\n"
    "    consume s\n");
}

TEST_F(ViewpointDowngradeTest, NarrowingInLiteralKeepsIso)
{
  // The read, the iftype and the use are in a literal.
  const char* fun =
    "  fun f[A: Any #any](h: Holder[A] iso) =>\n"
    "    let l = {(g: Holder[A] iso): (String iso^ | None) =>\n"
    "      let p = (consume g).pair\n"
    "      iftype A <: String iso then (consume p)._1 else None end\n"
    "    }\n"
    "    let o = object\n"
    "      fun m(g: Holder[A] iso): (String iso^ | None) =>\n"
    "        let p = (consume g).pair\n"
    "        iftype A <: String iso then (consume p)._2 else None end\n"
    "    end\n";

  for(const char* place : places)
  {
    std::string src = place;
    src.replace(src.find('@'), 1, fun);
    COMPILE_AT("verify", src.c_str());
  }
}

TEST_F(ViewpointDowngradeTest, CaptureOfOpenViewpoint)
{
  // The literal's class has a field with the alias of the viewpoint. The
  // narrowing is around the literal or in it.
  const char* fun =
    "  fun f[A: Any ref](c: Cell[A] iso) =>\n"
    "    let x = (consume c).item\n"
    "    let l = {()(x) => None}\n"
    "    let o = object let y: Any tag = x end\n"
    "  fun g[A: Any #any](h: Holder[A] iso) =>\n"
    "    let p = (consume h).pair\n"
    "    let l = {()(p) =>\n"
    "      iftype A <: String ref then let t: Any tag = p._1 end\n"
    "    }\n"
    "    iftype A <: String iso then\n"
    "      let m = {()(p) => let t: Any tag = p._1}\n"
    "    end\n";

  for(const char* place : places)
  {
    std::string src = place;
    src.replace(src.find('@'), 1, fun);
    COMPILE_AT("verify", src.c_str());
  }
}

TEST_F(ViewpointDowngradeTest, MatchOnViewpointThatCanBeVal)
{
  // At A = String ref the operand is a val, so it can't be captured or cast as
  // unique. It fits val->A at every type argument.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] iso): val->A =>\n"
    "    match (consume c).item\n"
    "    | let y: val->A => y\n"
    "    end\n");

  const char* text = "this capture violates capabilities";

  REJECT_AT("expr",
    "trait Named\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f[A: Named trn, B: Named #any](h: Two[A, B] iso): (A | None) =>\n"
    "    match (consume h).pair._1\n"
    "    | let y: A => consume y\n"
    "    end\n",
    6, text);

  REJECT_AT("expr",
    "trait Named\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f[A: Named trn, B: Named #any](h: Two[A, B] iso): A^ ? =>\n"
    "    (consume h).pair._1 as A^\n",
    5, text);
}


TEST_F(ViewpointDowngradeTest, EveryInstantiationReachesCodegen)
{
  // A viewpoint that still varies when every type is known stops the reach
  // pass.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any](h: Holder[A] iso): (String iso^ | None) =>\n"
    "    let p = (consume h).pair\n"
    "    iftype A <: String iso then (consume p)._1 else None end\n"
    "  fun g[T: Origin iso, A: Any ref](c: Cell[A] iso): T^->A =>\n"
    "    (consume c).item\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[String iso](recover Holder[String iso](recover String end,\n"
    "      recover String end) end)\n"
    "    P.f[String ref](recover Holder[String ref](String, String) end)\n"
    "    P.f[(String ref, String ref)](recover Holder[(String ref, String "
      "ref)](\n"
    "      (String, String), (String, String)) end)\n"
    "    let s: String iso =\n"
    "      P.g[Origin iso, String ref](recover Cell[String ref](String) end)\n"
    "    (let a: String val, let b: String val) =\n"
    "      P.g[Origin iso, (String ref, String ref)](\n"
    "        recover Cell[(String ref, String ref)]((String, String)) end)\n";

  COMPILE_AT("ir", src);
}

TEST_F(ViewpointDowngradeTest, StandaloneAndNestedNarrowingAfterRead)
{
  const char* src =
    "primitive P\n"
    "  fun alone[A: Any ref](c: Cell[A] iso) =>\n"
    "    let x = (consume c).item\n"
    "    iftype A <: String ref then let s: String iso = consume x end\n"
    "  fun nested[A: Any #any, B: Any #any](h: Two[A, B] iso) =>\n"
    "    let p = (consume h).pair\n"
    "    let r = iftype A <: String ref then\n"
    "      iftype B <: String iso then (consume p)._2 else None end\n"
    "    else None end\n"
    "    let s: (String iso | None) = consume r\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, ValueLeavingNarrowingKeepsItsAnswer)
{
  // The value exists only where A is String ref, so it is a val outside too,
  // where A can be sendable. The sibling is written as the outer A.
  const char* src =
    "primitive P\n"
    "  fun own[A: Any #any](h: Holder[A] iso) =>\n"
    "    let p = (consume h).pair\n"
    "    let r = iftype A <: String ref then (consume p)._1 else None end\n"
    "    let s: (String val | None) = r\n"
    "    let t: (String val | None) = r\n"
    "  fun sibling[A: Any #any, B: Any #read](h: Two[A, B] iso) =>\n"
    "    let p = (consume h).pair\n"
    "    let r = iftype A <: String ref then (consume p)._2 else None end\n"
    "    let s: (val->B | None) = r\n"
    "    let t: (val->B | None) = r\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, ValueLeavingNarrowingFitsItsSupertype)
{
  // B can count more values than A, and `box->T^->B` still covers the element.
  const char* supertype =
    "primitive P\n"
    "  fun f[T: Origin iso, A: Origin ref, B](): (box->T^->B | None) ? =>\n"
    "    iftype A <: B then mk[T, A]()? else None end\n"
    "  fun mk[T: Origin iso, A](): box->T^->A ? => error\n";

  COMPILE_AT("verify", supertype);

  // Where A is sendable the element is an iso, and it stays one outside, where
  // A can be a ref.
  const char* sibling =
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any](): (Origin iso^ | None) ? =>\n"
    "    iftype A <: Any val then mk[T, A]()?._2 else None end\n"
    "  fun mk[T: Origin iso, A](): T^->(A, Origin ref) ? => error\n";

  COMPILE_AT("verify", sibling);
}

TEST_F(ViewpointDowngradeTest, ValueLeavingNarrowingKeepsItsViewpoint)
{
  // The type outside is `T->Origin ref`, not its upper bound, an Origin box.
  const char* src =
    "primitive P\n"
    "  fun mk[T: Origin #read, A](): T->A ? => error\n"
    "  fun f[T: Origin #read, A: Any #any](): (T->Origin ref | None) ? =>\n"
    "    let x = mk[T, A]()?\n"
    "    let r = iftype A <: Origin ref then x else None end\n"
    "    r\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, CopyOfElementFitsBoxViewOfItsType)
{
  // An element is a val wherever its type by itself is one. So a copy of the
  // element is a val or a tag where `T^->B` through a box is a val, and a tag
  // where that is a tag.
  static const char* const programs[] =
  {
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any #any](h: Two[A, B] iso):\n"
    "    box->T^->B\n"
    "  =>\n"
    "    let x = (consume h).pair._2\n"
    "    let y = x\n"
    "    y\n",

    // With more siblings than the pair, and after an iftype.
    "class Triple[A, B, C]\n"
    "  let items: (A, B, C)\n"
    "  new create(a: A, b: B, c: C) =>\n"
    "    items = (consume a, consume b, consume c)\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any #any, C: Any #any](\n"
    "    t: Triple[A, B, C] iso): box->T^->B ?\n"
    "  =>\n"
    "    let x = (consume t).items._2\n"
    "    let y = iftype A <: Any #alias then x else error end\n"
    "    y\n"
  };

  for(const char* src : programs)
    COMPILE_AT("verify", src);

  // The copy is a tag where only one of A and B is non-sendable.
  static const char* const wrong[] =
  {
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any #any](h: Two[A, B] iso):\n"
    "    box->B\n"
    "  =>\n"
    "    let x = (consume h).pair._2\n"
    "    let y = x\n"
    "    y\n",

    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any #any](h: Two[A, B] iso):\n"
    "    val->B\n"
    "  =>\n"
    "    let x = (consume h).pair._2\n"
    "    let y = x\n"
    "    y\n"
  };

  for(const char* src : wrong)
    REJECT_AT("expr", src, 7, "function body isn't the result type");

  // The element isn't an iso^ wherever its type by itself is one.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any #any](h: Two[A, B] iso):\n"
    "    T^->B\n"
    "  =>\n"
    "    (consume h).pair._2\n",
    5, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, CopyThatIsAlwaysShareableLeavesWithoutAlias)
{
  // A is a val or a tag where the copy is made, so the copy still fits B.
  const char* src =
    "class K\n"
    "primitive P\n"
    "  fun f[A: K #any, B: K #any](c: Cell[A] iso): (B | None) =>\n"
    "    let x = (consume c).item\n"
    "    iftype A <: K #share then\n"
    "      let y = x\n"
    "      let s = iftype A <: B then y else None end\n"
    "      s\n"
    "    else\n"
    "      None\n"
    "    end\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, ElementReadThroughBoxLeavesAsTag)
{
  // The element is an iso^ where A is sendable, so its view through a box is a
  // tag. A val in its place would be wrong.
  const char* src =
    "class K\n"
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any #any](): box->(T^->(A, K ref)) ? => error\n"
    "  fun f[T: Origin iso, A: Any #any](): K val ? =>\n"
    "    let x = (mk[T, A]()?)._2\n"
    "    let s = iftype A <: K #any then x else error end\n"
    "    s\n";

  REJECT_AT("expr", src, 7, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, OriginThatVariesLeavesUndecided)
{
  // `d` is an iso^ or a val, and the first iftype doesn't say which. The second
  // one does.
  const char* src =
    "class K\n"
    "class D[E]\n"
    "  let e: E\n"
    "  new create(e': E) => e = consume e'\n"
    "primitive P\n"
    "  fun f[A: Any #any, E: Any #any](h: Two[A, D[E] ref] iso): K iso^ ? =>\n"
    "    let d = (consume h).pair._2\n"
    "    let s = iftype E <: K ref then (consume d).e else error end\n"
    "    iftype A <: U8 then consume s else error end\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, VaryingViewpointOutsideValConstraintRejected)
{
  // T^->A is a val for some type arguments and an iso^ for others. Y: X gives a
  // Y in place of an X, so with X = val->A, code could copy an iso as a val.
  static const char* const wrong[] =
  {
    "S.sub[val->A, T^->A]()\n",
    "S.sub[(val->A | None), T^->A]()\n",
    "S.sub[(val->A, None), (T^->A, None)]()\n",
    "S.sub[val->A, T^->B]()\n",
    "S.sub[val->A, iso->T^->A]()\n",
    "S.sub[T^->A, val->A]()\n"
  };

  std::string start =
    "primitive S\n"
    "  fun sub[X: Any #any*, Y: X]() => None\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref, B: A]() =>\n"
    "    ";

  for(const char* call : wrong)
  {
    std::string src = start + call;
    REJECT_AT("expr", src.c_str(), 5,
      "type argument is outside its constraint");
  }

  // The same type always fits, and so does a val where A is always sendable.
  std::string same = start + "S.sub[T^->A, T^->A]()\n";
  COMPILE_AT("verify", same.c_str());

  COMPILE_AT("verify",
    "primitive S\n"
    "  fun sub[X: Any #any*, Y: X]() => None\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any val]() => S.sub[val->A, T^->A]()\n");
}

TEST_F(ViewpointDowngradeTest, SingleTypeInVaryingConstraintRejected)
{
  // The constraint is a val for some type arguments and a trn^ for others, so
  // neither a class type nor a type parameter is always in it.
  static const char* const wrong[] =
  {
    "S.sub[T^->A, A^]()\n",
    "S.sub[(T^->A | None), A^]()\n",
    "S.sub[(T^->A, None), (A^, None)]()\n",
    "S.sub[T^->A, Origin trn^]()\n"
  };

  std::string start =
    "primitive S\n"
    "  fun sub[X: Any #any*, Y: X]() => None\n"
    "primitive P\n"
    "  fun f[T: Origin trn, A: Any trn]() =>\n"
    "    ";

  for(const char* call : wrong)
  {
    std::string src = start + call;
    REJECT_AT("expr", src.c_str(), 5,
      "type argument is outside its constraint");
  }

  // The class type is the element's own type, which is an iso^ or a val.
  REJECT_AT("expr",
    "interface G[X: Any #any*]\n"
    "  fun m[Y: X]()\n"
    "primitive P\n"
    "  fun f[T: Origin iso, B: Any #any](g: G[T^->(Origin ref, B)] box) =>\n"
    "    g.m[(Origin iso^, B^)]()\n",
    5, "type argument is outside its constraint");

  // Without the sibling it's always an iso^.
  COMPILE_AT("verify",
    "interface G[X: Any #any*]\n"
    "  fun m[Y: X]()\n"
    "primitive P\n"
    "  fun f[T: Origin iso](g: G[T^->Origin ref] box) =>\n"
    "    g.m[Origin iso^]()\n");
}

TEST_F(ViewpointDowngradeTest, InterfaceWithVaryingConstraintRejected)
{
  // I's m takes an Origin iso^, and G's takes one only where the element is an
  // iso^.
  REJECT_AT("expr",
    "class G[X: Any #any*]\n"
    "  fun m[Y: X]() => None\n"
    "interface I[Z: Any #any*]\n"
    "  fun m[Y: Z]()\n"
    "primitive P\n"
    "  fun f[T: Origin iso, B: Any #any](g: G[T^->(Origin ref, B)] box) =>\n"
    "    let i: I[(Origin iso^, T^->B)] box = g\n",
    7, "right side must be a subtype of left side");

  COMPILE_AT("verify",
    "class G[X: Any #any*]\n"
    "  fun m[Y: X]() => None\n"
    "interface I[Z: Any #any*]\n"
    "  fun m[Y: Z]()\n"
    "primitive P\n"
    "  fun f[T: Origin iso, B: Any #any](g: G[T^->(Origin ref, B)] box) =>\n"
    "    let i: I[T^->(Origin ref, B)] box = g\n");
}

TEST_F(ViewpointDowngradeTest, AliasOrConsumeOfTargetKeepsItsDowngrade)
{
  // A! and A^ have as many non-sendable values as A, so all of these downgrade
  // for the same type arguments.
  static const char* const programs[] =
  {
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](x: {(): T^->A} val): T^->A^ => x()\n",

    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](x: {(): T^->A^} val): T^->A => x()\n",

    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](x: {(): T^->A} val): T^->A! => x()\n",

    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](c: Cell[A^] iso): T^->A =>\n"
    "    (consume c).item\n",

    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any #any](h: Two[A, B] iso):\n"
    "    T^->(A^, B^)\n"
    "  =>\n"
    "    (consume h).pair\n"
  };

  for(const char* src : programs)
    COMPILE_AT("verify", src);

  // A is an iso for some type arguments, and A! is then a tag.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any](x: {(): T^->A!} val): T^->A => x()\n",
    2, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, ClassValueWithViewpointThatIsInvalidOutside)
{
  // T can be a tag outside the iftype, and T^->A can't be a type argument then.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any ref](): Keep[T^->A] ref ? => error\n"
    "  fun f[T: Origin #send, A: Any ref](): None ? =>\n"
    "    let s = iftype T <: Origin iso then mk[T, A]()? else error end\n",
    4,
    "this value is used outside the iftype, but its type is valid only where "
    "the iftype's condition holds");

  // Code in the branch can use it.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any ref](): Keep[T^->A] ref ? => error\n"
    "  fun f[T: Origin #send, A: Any ref](): None ? =>\n"
    "    iftype T <: Origin iso then\n"
    "      let c = mk[T, A]()?\n"
    "    else error end\n");

  // Any other type argument that holds outside is fine.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun element[T: Origin iso, A: Any ref](): T^->A ? => error\n"
    "  fun f[T: Origin #send, A: Any ref](): None ? =>\n"
    "    let s = iftype T <: Origin iso then\n"
    "      Cell[val->A](element[T, A]()?)\n"
    "    else error end\n");
}

TEST_F(ViewpointDowngradeTest, ConsumedElementLeavesEphemeralSubject)
{
  // The element leaves with the downgrade it has in the branch, as a val->B.
  static const char* const programs[] =
  {
    "class K\n"
    "primitive P\n"
    "  fun f[A: K #any, B: K #any, C: Any #any](h: Two[A, C] iso):\n"
    "    val->B ?\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    let s = iftype A^ <: B then consume x else error end\n"
    "    s\n",

    "class K\n"
    "primitive P\n"
    "  fun f[A: K #any, B: K #any](h: Two[A, K ref] iso): val->B ? =>\n"
    "    let x = (consume h).pair._1\n"
    "    let s = iftype A^ <: B then consume x else error end\n"
    "    s\n"
  };

  for(const char* src : programs)
    COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, NarrowedOriginLeavesAsItsViewpoint)
{
  // Inside, the viewpoint has one capability. Outside, it's still a viewpoint
  // of the type parameter.
  static const char* const programs[] =
  {
    "primitive P\n"
    "  fun f[T: Origin #read](x: T->Origin ref): (T->Origin ref | None) =>\n"
    "    let s = iftype T <: Origin ref then x else None end\n"
    "    s\n",

    "primitive P\n"
    "  fun f[T: Origin #read](x: T->Origin ref): (T->Origin ref | None) =>\n"
    "    let s = iftype T <: Origin val then x else None end\n"
    "    s\n",

    "primitive P\n"
    "  fun f[U: Origin #read, T: Origin #read](x: U->T->Origin ref):\n"
    "    (U->T->Origin ref | None)\n"
    "  =>\n"
    "    let s = iftype T <: Origin ref then x else None end\n"
    "    s\n",

    "primitive P\n"
    "  fun f[T: Origin #read, A: Origin #read](x: T->A): (T->A | None) =>\n"
    "    let s = iftype T <: Origin ref then x else None end\n"
    "    s\n"
  };

  for(const char* src : programs)
    COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, NarrowedOriginThatCanBeTagLeavesReadable)
{
  // Outside, T can be a tag, and nothing can be read through a tag. The value
  // leaves with the capability that the origin has inside.
  static const char* const programs[] =
  {
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any ref](): T^->A ? => error\n"
    "  fun f[T: Origin #send, A: Any ref](): val->A ? =>\n"
    "    let s = iftype T <: Origin iso then mk[T, A]()? else error end\n"
    "    consume s\n",

    "primitive P\n"
    "  fun mk[T: Origin trn, A: Any ref](): T^->A ? => error\n"
    "  fun f[T: Origin #any, A: Any ref](): val->A ? =>\n"
    "    let s = iftype T <: Origin trn then mk[T, A]()? else error end\n"
    "    consume s\n",

    "primitive P\n"
    "  fun mk[T: Origin iso, A: Origin ref](): T^->A ? => error\n"
    "  fun f[T: Origin #any, A: Origin ref](): Origin iso^ ? =>\n"
    "    let s = iftype T <: Origin iso then mk[T, A]()? else error end\n"
    "    consume s\n",

    "primitive P\n"
    "  fun mk[T: Origin #read, A: Any ref](): T->A ? => error\n"
    "  fun f[T: Origin #any, A: Any ref](): box->A ? =>\n"
    "    let s = iftype T <: Origin #read then mk[T, A]()? else error end\n"
    "    consume s\n",

    // A sibling with the same origin.
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any #any, B: Any #any](): T^->(A, T->B) ? =>\n"
    "    error\n"
    "  fun f[T: Origin #send, A: Any #any, B: Any #any](): val->A ? =>\n"
    "    let s = iftype T <: Origin iso then mk[T, A, B]()?._1 else error end\n"
    "    consume s\n",

    // An origin that is a viewpoint, where either side can be the narrowed one.
    "type View[W: Origin #any*, A: Any ref] is W->A\n"
    "primitive P\n"
    "  fun mk[Give: #any*](): Give ? => error\n"
    "  fun f[T: Origin #any, V: Origin #read, A: Any ref](): val->A ? =>\n"
    "    let s =\n"
    "      iftype T <: Origin iso then mk[View[T^->V, A]]()? else error end\n"
    "    consume s\n",

    "type View[W: Origin #any*, A: Any ref] is W->A\n"
    "primitive P\n"
    "  fun mk[Give: #any*](): Give ? => error\n"
    "  fun f[T: Origin #any, V: Origin #read, A: Any ref](): box->A ? =>\n"
    "    let s =\n"
    "      iftype T <: Origin #read then mk[View[V->T, A]]()? else error end\n"
    "    consume s\n",

    // A lambda's field has the type too, so the compiler reads it as source.
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any ref](): T^->A ? => error\n"
    "  fun f[T: Origin #send, A: Any ref]() ? =>\n"
    "    iftype T <: Origin iso then\n"
    "      let x = mk[T, A]()?\n"
    "      let l = {()(x = consume x): None => None}\n"
    "    end\n"
  };

  for(const char* src : programs)
    COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, ValueLeavesAsWhatItsOriginIsInside)
{
  // T is an iso inside, and the value leaves as what it is there. The supertype
  // is an intersection, which the view goes into.
  COMPILE_AT("verify",
    "trait N\n"
    "trait M\n"
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any #read](): T^->A ? => error\n"
    "  fun f[T: Origin #any, A: Any #read](): N tag ? =>\n"
    "    let s =\n"
    "      iftype (T, A) <: (Origin iso, (N #read & M #read)) then\n"
    "        let x = mk[T, A]()?\n"
    "        consume x\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    consume s\n");
}

TEST_F(ViewpointDowngradeTest, ViewedTypeOutsideItsConstraintCantLeave)
{
  // Needs[A] is only a valid type where the iftype's condition holds.
  std::string start =
    "interface Named\n"
    "  fun m()\n"
    "class Needs[X: Named val]\n"
    "primitive P\n"
    "  fun mk[T: Origin iso, X: Named val, B](): T^->(Needs[X] ref, B) ? =>\n"
    "    error\n";

  std::string value =
    "    let s =\n"
    "      iftype A <: Named val then mk[T, A, B]()?._1 else error end\n";

  REJECT_AT("expr", (start +
    "  fun f[T: Origin iso, A: Any #any, B]() ? =>\n" + value).c_str(),
    9, "this value is used outside the iftype");
  COMPILE_AT("verify", (start +
    "  fun f[T: Origin iso, A: Named val, B]() ? =>\n" + value).c_str());

  // T can be a tag outside, so the value leaves with the capability that the
  // view has inside.
  REJECT_AT("expr", (start +
    "  fun f[T: Origin #any, A: Any #any, B]() ? =>\n"
    "    let s =\n"
    "      iftype (T, A) <: (Origin iso, Named val) then mk[T, A, B]()?._1\n"
    "      else error end\n").c_str(),
    9, "this value is used outside the iftype");
}

TEST_F(ViewpointDowngradeTest, NarrowedOriginThatCanBeTagLeavesNoCopyAsVal)
{
  // Each program makes a second reference, so the value isn't a val for each
  // type argument of A.
  const char* copy =
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any ref](): T^->A ? => error\n"
    "  fun f[T: Origin #send, A: Any ref](): val->A ? =>\n"
    "    let s = iftype T <: Origin iso then\n"
    "      let x = mk[T, A]()?\n"
    "      x\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    consume s\n";

  const char* read =
    "primitive P\n"
    "  fun mk[T: Origin iso, A: Any ref](): box->T^->A ? => error\n"
    "  fun f[T: Origin #send, A: Any ref](): val->A ? =>\n"
    "    let s = iftype T <: Origin iso then mk[T, A]()? else error end\n"
    "    consume s\n";

  REJECT_AT("expr", copy, 10, "function body isn't the result type");
  REJECT_AT("expr", read, 5, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, NarrowedEndOfALeftSideLeaves)
{
  // The left side of the value's type is U^->T, which can't move into the rest
  // because T can be a tuple. T gets a capability at the end of it too: outside
  // the iftype, it can be a tag, and nothing can be read through that.
  COMPILE_AT("verify",
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type Source[V: Any #any*, A: Origin ref] is SourceOf[V->A]\n"
    "primitive P\n"
    "  fun f[U: Origin iso, T: Origin #any, A: Origin ref](\n"
    "    x: {[V: Origin #read](): Source[U^->V, A] val ?} val):\n"
    "    (Origin box | None) ?\n"
    "  =>\n"
    "    let s = iftype T <: Origin #read then x[T]()?.get() else error end\n"
    "    s\n");
}

TEST_F(ViewpointDowngradeTest, BoxViewOfAnElementThatVariesIsNoValCapture)
{
  // With a `String tag` for B, the value is a box view of a trn.
  std::string start =
    "class K\n"
    "primitive P\n"
    "  fun f[W: Origin trn, A: K ref, B: Any #any](\n"
    "    h: {(): box->W^->(A, B)} val)\n"
    "  =>\n"
    "    match h()\n"
    "    | (let y: ";

  COMPILE_AT("expr", (start + "K box, _) => None\n    end\n").c_str());
  REJECT_AT("expr", (start + "K val, _) => None\n    end\n").c_str(), 7,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone");
}

TEST_F(ViewpointDowngradeTest, UnionThatVariesMatchesAnIntersection)
{
  // With a `String tag` for B, the value is a box view of a trn.
  std::string start =
    "interface HasA\n"
    "  fun box a(): None\n"
    "interface HasB\n"
    "  fun box b(): None\n"
    "class Both\n"
    "  fun box a(): None => None\n"
    "  fun box b(): None => None\n"
    "class OnlyA\n"
    "  fun box a(): None => None\n"
    "primitive P\n"
    "  fun f[W: Origin trn, A: (Both ref | OnlyA ref), B: Any #any](\n"
    "    h: {(): box->W^->(A, B)} val)\n"
    "  =>\n"
    "    match h()\n"
    "    | (let y: ";

  COMPILE_AT("expr", (start + "(HasA box & HasB box), _) => None\n"
    "    end\n").c_str());
  REJECT_AT("expr", (start + "(HasA val & HasB val), _) => None\n"
    "    end\n").c_str(), 15,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone");
}

TEST_F(ViewpointDowngradeTest, NestedNarrowedOriginLeavesNoCopyAsVal)
{
  // T is a ref, a val or a box in the branch. For a ref, the copy is a tag. The
  // capability of the whole viewpoint counts, not only that of T->Origin ref: a
  // copy of an iso^->box is a val.
  static const char* const copies[] =
  {
    "primitive P\n"
    "  fun mk[U: Origin iso, V: Origin #read](): U^->V->Origin ref ? => error\n"
    "  fun f[U: Origin iso, T: Origin #any](): Origin val ? =>\n"
    "    let s = iftype T <: Origin #read then\n"
    "      let y = mk[U, T]()?\n"
    "      y\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    s\n",

    "primitive P\n"
    "  fun mk[U: Origin trn, V: Origin #read](): U^->V->Origin ref ? => error\n"
    "  fun f[U: Origin trn, T: Origin #any](): Origin val ? =>\n"
    "    let s = iftype T <: Origin #read then\n"
    "      let y = mk[U, T]()?\n"
    "      y\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    s\n"
  };

  for(const char* src : copies)
    REJECT_AT("expr", src, 10, "function body isn't the result type");

  // A box view of an iso is a tag, also without a copy.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun mk[U: Origin iso, V: Origin #read](): box->U^->V->Origin ref ? =>\n"
    "    error\n"
    "  fun f[U: Origin iso, T: Origin #any](): Origin val ? =>\n"
    "    let s = iftype T <: Origin #read then mk[U, T]()? else error end\n"
    "    s\n",
    6, "function body isn't the result type");

  // The value itself is a val or an iso^, and its copy is a tag at worst.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun mk[U: Origin iso, V: Origin #read](): U^->V->Origin ref ? => error\n"
    "  fun f[U: Origin iso, T: Origin #any](): Origin val ? =>\n"
    "    let s = iftype T <: Origin #read then mk[U, T]()? else error end\n"
    "    consume s\n");

  COMPILE_AT("verify",
    "primitive P\n"
    "  fun mk[U: Origin iso, V: Origin #read](): U^->V->Origin ref ? => error\n"
    "  fun f[U: Origin iso, T: Origin #any](): Origin tag ? =>\n"
    "    let s = iftype T <: Origin #read then\n"
    "      let y = mk[U, T]()?\n"
    "      y\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    s\n");
}

TEST_F(ViewpointDowngradeTest, ValueWithoutNarrowingLeavesUnchanged)
{
  // The type of x doesn't name A, so the second iftype still decides it.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](h: Cell[B] iso):\n"
    "    (Origin iso^ | None) ?\n"
    "  =>\n"
    "    let x = iftype A <: Any val then (consume h).item else error end\n"
    "    iftype B <: Origin ref then consume x else None end\n";

  COMPILE_AT("verify", src);

  // The same for a value that has no type parameter at its right end.
  const char* beside =
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](h: Two[Origin ref, B] iso):\n"
    "    (Origin iso^ | None) ?\n"
    "  =>\n"
    "    let x =\n"
    "      iftype A <: Any val then (consume h).pair._1 else error end\n"
    "    iftype B <: U8 then consume x else None end\n";

  COMPILE_AT("verify", beside);
}

TEST_F(ViewpointDowngradeTest, OriginKeepsNarrowedTypeArgument)
{
  // Outside the iftype, A doesn't meet the constraint of Need. The left side of
  // a viewpoint only gives a capability, so the type stays legal there.
  const char* src =
    "class Need[A: Any ref, B]\n"
    "  let pair: (U8, B)\n"
    "  new create(b: B) => pair = (1, consume b)\n"
    "primitive P\n"
    "  fun mk[A: Any ref, B](): Need[A, B] iso^ ? => error\n"
    "  fun leaves[A: Any #any, B: Origin ref]() ? =>\n"
    "    let x =\n"
    "      iftype A <: Any ref then mk[A, B]()?.pair._2 else error end\n"
    "    let l = {ref()(x' = consume x): Any tag => x'}\n"
    "  fun captured[A: Any #any, B: Origin ref]() ? =>\n"
    "    iftype A <: Any ref then\n"
    "      let x = mk[A, B]()?.pair._2\n"
    "      let l = {ref()(x' = consume x): Any tag => x'}\n"
    "    end\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, WrittenOriginKeepsConstraintCheck)
{
  // A program can write an alias in the left side of a viewpoint. Unlike the
  // type of a value that was read through, nothing else checks that one.
  REJECT_AT("verify",
    "type Id[X: Any val] is X\n"
    "type View[B: Any ref, A: Any #any] is Id[B]->A\n",
    2, "type argument is outside its constraint");

  REJECT_AT("verify",
    "class Need[A: Any val]\n"
    "type Second[X: Any #any, B: Any ref] is B\n"
    "type View[B: Any ref, A: Any #any] is Second[Need[String ref], B]->A\n",
    3, "type argument is outside its constraint");

  COMPILE_AT("verify",
    "type Id[X: Any ref] is X\n"
    "type View[B: Any ref, A: Any #any] is Id[B]->A\n"
    "primitive P\n"
    "  fun f[B: Origin ref, A: Any #any](x: View[B, A]) => None\n");
}

TEST_F(ViewpointDowngradeTest, ValueLeavingNarrowingKeepsItsCount)
{
  // Outside the iftype the value's type names `Any ref` in place of A. That is
  // one object, but A can be a tuple of two, and then the value is a val.
  const char* const isolated[] =
  {
    "  fun f[A: Any #any](c: Cell[A] iso): (Any iso^ | None) =>\n"
    "    iftype A <: Any ref then (consume c).item else None end\n",

    "  fun f[A: Any #any](c: Cell[A] iso): (Any iso^ | None) =>\n"
    "    iftype A <: (None | Any ref) then (consume c).item else None end\n",

    "  fun f[A: Any #any](c: Cell[A] trn): (Any trn^ | None) =>\n"
    "    iftype A <: Any ref then (consume c).item else None end\n",

    // Another type parameter's bound says no more than its own.
    "  fun f[T: Origin iso, A, B: Any ref](): (T^->B | None) ? =>\n"
    "    iftype A <: B then mk[T, A]()? else None end\n"
    "  fun mk[T: Origin iso, A](): T^->A ? => error\n",

    "  fun f[T: Origin iso, A](): (Any iso^ | None) ? =>\n"
    "    iftype A <: Any ref then mk[T, A]()? else None end\n"
    "  fun mk[T: Origin iso, A](): T^->T^->A ? => error\n"
  };

  for(const char* fun : isolated)
  {
    std::string src = std::string("primitive P\n") + fun;
    REJECT_AT("expr", src.c_str(), 3, "function body isn't the result type");
  }

  // Both answers fit a val, and nothing else than one object fits these bounds.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "primitive P\n"
    "  fun both[A: Any #any](c: Cell[A] iso): (Any val | None) =>\n"
    "    iftype A <: Any ref then (consume c).item else None end\n"
    "  fun class_bound[A: Any #any](c: Cell[A] iso): (String iso^ | None) =>\n"
    "    iftype A <: String ref then (consume c).item else None end\n"
    "  fun methods[A: Any #any](c: Cell[A] iso): (Named iso^ | None) =>\n"
    "    iftype A <: Named ref then (consume c).item else None end\n"
    "  fun either[A: Any #any](c: Cell[A] iso): (String iso^ | U8 | None) =>\n"
    "    iftype A <: (String ref | U8) then (consume c).item else None end\n"
    "  fun param[T: Origin iso, A, B: String ref](): (T^->B | None) ? =>\n"
    "    iftype A <: B then mk[T, A]()? else None end\n"
    "  fun mk[T: Origin iso, A](): T^->A ? => error\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, ValueLeavingNarrowingIsVal)
{
  // Inside the iftype the element is an iso or a val. The value that leaves is
  // their supertype, a val, so it copies without a written type.
  const char* src =
    "class K\n"
    "class Pair[A, B]\n"
    "  let p: (A, B)\n"
    "  new create(a: A, b: B) => p = (consume a, consume b)\n"
    "primitive P\n"
    "  fun two(x: (Any val | None), y: (Any val | None)) => None\n"
    "  fun own[A: Any #any](c: Cell[A] iso) =>\n"
    "    let r = iftype A <: Any ref then (consume c).item else None end\n"
    "    two(r, r)\n"
    "  fun of_trn[A: Any #any](c: Cell[A] trn) =>\n"
    "    let r = iftype A <: Any ref then (consume c).item else None end\n"
    "    two(r, r)\n"
    "  fun sibling[A: Any #any](c: Pair[A, String ref] iso):\n"
    "    ((String val | None), (String val | None))\n"
    "  =>\n"
    "    let r = iftype A <: K #read then (consume c).p._2 else None end\n"
    "    (r, r)\n"
    "  fun pair[A: Any #any](c: Cell[(A, U8)] iso) =>\n"
    "    let r = iftype A <: Any ref then (consume c).item._1 else None end\n"
    "    two(r, r)\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, ValueKeepsItsViewpointIfSiblingIsNarrowed)
{
  // A value whose own type argument stays the same leaves with a type that fits
  // each viewpoint it fit before.
  const char* src =
    "class K\n"
    "primitive P\n"
    "  fun at_origin[T: Origin iso, A, B: Any ref](c: Two[A, B] iso):\n"
    "    (T^->B | None)\n"
    "  =>\n"
    "    let s = iftype A <: U8 then (consume c).pair._2 else None end\n"
    "    consume s\n"
    "  fun nested[T: Origin iso, A, B: Any ref](c: Two[A, B] iso, go: Bool):\n"
    "    (T^->B | None)\n"
    "  =>\n"
    "    if go then\n"
    "      iftype A <: U8 then (consume c).pair._2 else None end\n"
    "    end\n"
    "  fun copy[A: Any #any, B: Any #any](h: Two[A, B] iso): (box->B | None) "
      "=>\n"
    "    let x = (consume h).pair._2\n"
    "    let s = iftype A <: K ref then x else None end\n"
    "    s\n"
    "  fun in_pair[A: Any #any, B: Any #any](h: Two[A, (B, B)] iso):\n"
    "    (box->B | None)\n"
    "  =>\n"
    "    let x = (consume h).pair._2._1\n"
    "    let s = iftype A <: K #any then x else None end\n"
    "    s\n"
    "  fun bare_set[A: Any #any](h: Holder[A] iso): (box->A | None) =>\n"
    "    let x = (consume h).pair._1\n"
    "    let s = iftype A <: #any then x else None end\n"
    "    s\n"
    "  fun param[A: K #any, B: K #any](h: Holder[A] iso): (box->B | None) =>\n"
    "    let x = (consume h).pair._1\n"
    "    let s = iftype A <: B then x else None end\n"
    "    s\n";

  COMPILE_AT("verify", src);

  // A copy of a val or a tag is one. An iso is sendable too, but a copy of it
  // is a tag.
  const char* shared =
    "primitive P\n"
    "  fun copy[A](c: Cell[A] iso): ((val->A | None), val->A) =>\n"
    "    let x = (consume c).item\n"
    "    let y = iftype A <: #share then x else None end\n"
    "    (y, consume x)\n";
  const char* sent =
    "primitive P\n"
    "  fun copy[A](c: Cell[A] iso): ((val->A | None), val->A) =>\n"
    "    let x = (consume c).item\n"
    "    let y = iftype A <: #send then x else None end\n"
    "    (y, consume x)\n";

  COMPILE_AT("verify", shared);
  REJECT_AT("expr", sent, 5, "function body isn't the result type");

  // In the first branch, no sibling is non-sendable. That still holds where the
  // second iftype narrows the value's own type.
  const char* later =
    "primitive P\n"
    "  fun f[A, B: Any #any](c: Two[A, B] iso): (String iso^ | None) ? =>\n"
    "    let x = iftype A <: U8 then (consume c).pair._2 else error end\n"
    "    iftype B <: String ref then consume x else None end\n";

  COMPILE_AT("verify", later);

  // Here a sibling is always non-sendable, so the value is a val.
  const char* forced =
    "primitive P\n"
    "  fun f[A, B: Any #any](c: Two[A, B] iso): (String iso^ | None) ? =>\n"
    "    let x = iftype A <: String ref then (consume c).pair._2 else error "
      "end\n"
    "    iftype B <: String ref then consume x else None end\n";

  REJECT_AT("expr", forced, 4, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, AliasedSubjectOfNarrowing)
{
  // With `A! <: B`, A can be a trn where B is a box. A copy of the element is
  // then a tag. Written with B in place of A, it would be a val.
  const char* const rejected[] = {
    "class K\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: K #any, B: K box](c: Cell[A] iso):\n"
    "    ((K val | None), T^->A)\n"
    "  =>\n"
    "    let x = (consume c).item\n"
    "    let s = iftype A! <: B then x else None end\n"
    "    (s, consume x)\n",

    "class K\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: K #any, B: K box, C: K #any](c: Cell[A] iso):\n"
    "    ((K val | None), T^->A)\n"
    "  =>\n"
    "    let x = (consume c).item\n"
    "    let s = iftype (C, A!) <: (K ref, B) then x else None end\n"
    "    (s, consume x)\n",

    "class K\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: K #any, B: K box](c: Cell[A] iso):\n"
    "    ((K val | String val | None), T^->A)\n"
    "  =>\n"
    "    let x = (consume c).item\n"
    "    let s = iftype A! <: (B | String box) then x else None end\n"
    "    (s, consume x)\n"
  };

  for(const char* src : rejected)
    REJECT_AT("expr", src, 8, "function body isn't the result type");

  const char* read =
    "class K\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: K #any, B: K box](c: Keep[T^->A] box):\n"
    "    (K val | None)\n"
    "  =>\n"
    "    let s = iftype A! <: B then c.item() else None end\n"
    "    s\n";

  REJECT_AT("expr", read, 7, "function body isn't the result type");

  // A tag is right for the copy. A value that isn't aliased fits B's viewpoint,
  // and with `A <: B` the two have the same capability.
  const char* src =
    "class K\n"
    "primitive P\n"
    "  fun copy[T: Origin iso, A: K #any, B: K box](c: Cell[A] iso):\n"
    "    ((K tag | None), T^->A)\n"
    "  =>\n"
    "    let x = (consume c).item\n"
    "    let s = iftype A! <: B then x else None end\n"
    "    (s, consume x)\n"
    "  fun whole[T: Origin iso, A: K #any, B: K #any](c: Cell[A] iso):\n"
    "    (T^->B | None)\n"
    "  =>\n"
    "    let x = (consume c).item\n"
    "    let s = iftype A! <: B then consume x else None end\n"
    "    consume s\n"
    "  fun read[T: K #read, A: K #any, B: K #any](x: T->A): (T->B | None) =>\n"
    "    let s = iftype A! <: B then consume x else None end\n"
    "    consume s\n"
    "  fun plain[T: Origin iso, A: K #any, B: K box](c: Cell[A] iso):\n"
    "    ((K val | None), T^->A)\n"
    "  =>\n"
    "    let x = (consume c).item\n"
    "    let s = iftype A <: B then x else None end\n"
    "    (s, consume x)\n";

  COMPILE_AT("verify", src);

  // `box->B` or `val->B` fits every copy here, though B's own viewpoint doesn't
  // fit a trn's.
  const char* kept =
    "class K\n"
    "primitive P\n"
    "  fun boxed[A: K #any, B: K #any](c: Cell[A] trn): (box->B | None) =>\n"
    "    let x = (consume c).item\n"
    "    let s = iftype A! <: B then x else None end\n"
    "    s\n"
    "  fun shared[A: K #any, B: K #any](h: Two[A, K box] iso):\n"
    "    (val->B | None)\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    let s = iftype A! <: B then x else None end\n"
    "    s\n";

  COMPILE_AT("verify", kept);

  // Through an iso, a ref is an iso. A copy of it is a tag, and `box->B` is a
  // box.
  const char* not_box =
    "class K\n"
    "primitive P\n"
    "  fun f[A: K #any, B: K #any](c: Cell[A] iso): (box->B | None) =>\n"
    "    let x = (consume c).item\n"
    "    let s = iftype A! <: B then x else None end\n"
    "    s\n";

  REJECT_AT("expr", not_box, 6, "function body isn't the result type");

  // A type parameter that can be a tuple is compared by its capability too.
  const char* any =
    "class Item[A]\n"
    "  let item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun get[B](): (this->B | None) =>\n"
    "    iftype A! <: B then item else None end\n"
    "primitive P\n"
    "  fun copy[T: Origin #read, A: Any #any, B: Any #any](x: T->T->A):\n"
    "    ((box->B | None), T->T->A)\n"
    "  =>\n"
    "    let s = iftype A! <: B then x else None end\n"
    "    (s, consume x)\n";

  COMPILE_AT("verify", any);
}

TEST_F(ViewpointDowngradeTest, SubjectWithMoreModifiersOrUnionOnTheRight)
{
  // Each condition holds for an A that is a trn or a trn^. take() then gives an
  // iso, so `y`, an alias of it, is a tag and not a val.
  struct { const char* a; const char* element; const char* condition; } rows[] =
  {
    {"K #any*", "A", "A! <: B"},
    {"K #any*", "A", "Id[A!]! <: B"},
    {"K #any*", "A", "Id[Id[A^]!]! <: B"},
    {"K #any*", "A", "AliasedDefault[Id[A]!] <: B"},
    {"K #any*", "A", "AliasedDefault[Id[A]!] <: B!"},
    {"K #any*", "A", "(Id[A!]!, C) <: (B, K val)"},
    {"K #any*", "A", "A! <: C box"},
    {"K #any*", "A", "A! <: C trn!"},
    {"K #any*", "A", "Id[A!]! <: C box"},
    {"K #any*", "A!", "Id[A!]! <: B"},
    {"Any #any*", "A!", "Id[A!]! <: (S trn | B)"},
    {"Any #any*", "A", "A! <: (B | S iso)"},
    {"Any #any*", "A", "Id[A!]! <: (B | S iso)"},
    {"Any #any*", "A", "A! <: (S iso | B)"},
    {"Any #any*", "A", "A! <: (B & Any #any)"},
    {"Any #any*", "A", "A! <: U[B]"},
    {"Any #any*", "A", "A! <: D"},
    {"(K #any* | S #any*)", "A", "A! <: (B | S iso)"},

    // Each E is also a B, but an A that is an E is a trn and not a box.
    {"K #any", "A", "A <: (B | E)"},
    {"K #any", "A", "A <: (E | B)"},
    {"K #any", "A", "A <: ((B | E) & Any #any)"},
    {"K #any", "A", "A^ <: (B | E^)"},
    {"K #any", "A", "A! <: (B | E)"},
    {"K #any", "A", "A <: (E! | E)"},
    {"K #any", "A", "Id[A^]! <: (E! | E)"},
    {"K #any", "A", "Id[A^]! <: (B | E)"},
    {"K #any*", "A", "A <: (B | F | E)"},
    {"(K #any | S #any)", "A", "A <: (B | E | S iso)"}
  };

  for(const auto& row : rows)
  {
    for(const char* copy : {"tag", "val"})
    {
      std::string src = std::string(
        "class K\n"
        "class S\n"
        "type Id[X: Any #any*] is X\n"
        "type AliasedDefault[X: Any #any*, Y: Any #any* = X!] is Y\n"
        "type U[X: Any #any*] is (X | S iso)\n"
        "interface Source[T: Origin iso, A: Any #any*]\n"
        "  fun box take(): T^->") + row.element + "\n"
        "primitive P\n"
        "  fun f[T: Origin iso, A: " + row.a + ", B: K box, C: K #any,\n"
        "    D: (K box | S iso), E: K trn, F: K val](\n"
        "    s: Source[T, A] box):\n"
        "    ((K " + copy + " | S tag | None), T^->" + row.element + ")\n"
        "  =>\n"
        "    let x = s.take()\n"
        "    let y = iftype " + row.condition + " then x else None end\n"
        "    (y, consume x)\n";
      SCOPED_TRACE(src);

      if(strcmp(copy, "tag") == 0)
        COMPILE_AT("verify", src.c_str());
      else
        REJECT_AT("expr", src.c_str(), 16,
          "function body isn't the result type");
    }
  }
}

TEST_F(ViewpointDowngradeTest, UnionOnTheRightKeepsAClassThatIsASubtype)
{
  // Outside of the branch, `K box` is written as a K trn^, which is a subtype
  // of B. Seen through a box, the value is a box and not a val.
  for(const char* condition : {"A! <: (B | K box)", "A! <: (K box | B)"})
  {
    for(const char* copy : {"box", "val"})
    {
      std::string src = std::string("class K\n"
        "interface Source[A: Any #any*]\n"
        "  fun box take(): box->A\n"
        "primitive P\n"
        "  fun f[A: K trn, B: K val](s: Source[A] box): (K ") + copy +
        " | None) =>\n"
        "    let x = s.take()\n"
        "    iftype " + condition + " then consume x else None end\n";
      SCOPED_TRACE(src);

      if(strcmp(copy, "box") == 0)
        COMPILE_AT("verify", src.c_str());
      else
        REJECT_AT("expr", src.c_str(), 7,
          "function body isn't the result type");
    }
  }
}

TEST_F(ViewpointDowngradeTest, UnionOnTheRightWithTheSameSetOfCapabilities)
{
  // The two types on the right side have the same set of capabilities, but one
  // can be a trn where the other is a box. A copy of the value is a tag then,
  // so a result type that makes it a val is an error.
  const char* const values[] =
  {
    "iftype A <: (B^ | Al[B]^) then x else None end",
    "iftype A <: (Al[B]^ | B^) then x else None end",
    "iftype D <: B^ then iftype A <: (D | Al[B]^) then x else None end "
      "else None end"
  };

  for(const char* value : values)
  {
    for(const char* copy : {"K tag", "Al2[T^->Al[B]^]"})
    {
      std::string src = std::string("class K\n"
        "type Al[X: Any #any*] is X!\n"
        "type Al2[X: Any #any*] is Al[Al[X]]\n"
        "interface Source[T: Origin iso, A: Any #any*]\n"
        "  fun box take(): T^->A\n"
        "primitive P\n"
        "  fun f[T: Origin iso, A: K #any*, B: K #any*, D: K #any*](\n"
        "    s: Source[T, A] box):\n"
        "    ((") + copy + " | None), T^->A)\n"
        "  =>\n"
        "    let x = s.take()\n"
        "    let y = " + value + "\n"
        "    (y, consume x)\n";
      SCOPED_TRACE(src);

      if(strcmp(copy, "K tag") == 0)
        COMPILE_AT("verify", src.c_str());
      else
        REJECT_AT("expr", src.c_str(), 13,
          "function body isn't the result type");
    }
  }
}

TEST_F(ViewpointDowngradeTest, UnionOnTheRightWithAnotherCapability)
{
  // Only an A that is an S can take the branch with a capability other than
  // val, so a copy is a K val or an S tag.
  struct { const char* a; const char* b; const char* condition; } rows[] =
  {
    {"(K #any | S #any*)", "K val", "A! <: (B | S trn)"},
    {"(K #any | S #any*)", "K val", "A! <: (S trn | B)"},
    {"Any #any", "K val", "A! <: (B | S box)"},
    {"Any #any*", "K val", "A! <: (B | S trn)"},
    {"Any #any*", "K val", "A! <: (B! | S trn)"},
    {"Any #any*", "K val", "Id[A!]! <: (B | S box)"},
    {"Any #any*", "K val", "A! <: U[B]"},
    {"Any #any*", "(K val | S trn)", "A! <: B"},
    {"Any #any*", "K val", "(A!, T) <: ((B | S trn), Origin iso)"},
    {"K #any", "K val", "A <: (B | C)"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "class K\n"
      "class S\n"
      "type Id[X: Any #any*] is X\n"
      "type U[X: Any #any*] is (X | S trn)\n"
      "interface Source[T: Origin iso, A: Any #any*]\n"
      "  fun box take(): T^->A\n"
      "primitive P\n"
      "  fun f[T: Origin iso, A: ") + row.a + ", B: " + row.b + ", C: K val](\n"
      "    s: Source[T, A] box): ((K val | S tag | None), T^->A)\n"
      "  =>\n"
      "    let x = s.take()\n"
      "    let y = iftype " + row.condition + " then x else None end\n"
      "    (y, consume x)\n";
    SCOPED_TRACE(src);
    COMPILE_AT("verify", src.c_str());
  }

  // The same for a field that is seen through an iso.
  COMPILE_AT("verify",
    "class K\n"
    "class S\n"
    "class Slot[X]\n"
    "  let item: X\n"
    "  new create(x: X) => item = consume x\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: K val](w: Slot[A] iso):\n"
    "    (K val | S tag | None)\n"
    "  =>\n"
    "    let x = (consume w).item\n"
    "    let y = iftype A! <: (B | S box) then x else None end\n"
    "    y\n");
}

TEST_F(ViewpointDowngradeTest, ViewpointAndValueNarrowedTogether)
{
  // Only the value's own type is written as its supertype. T's capability
  // stays.
  const char* src =
    "class K\n"
    "primitive P\n"
    "  fun to_ref[T: K #read, A: Any #any](x: T->A): (T->K ref | None) =>\n"
    "    let s = iftype (T, A) <: (K ref, K ref) then x else None end\n"
    "    s\n"
    "  fun to_read[T: K #read, A: K #any](x: T->A): (T->K box | None) =>\n"
    "    let s = iftype (T, A) <: (K ref, K #read) then x else None end\n"
    "    s\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, WithBlockOnVaryingElementsRejected)
{
  // The with block copies each element to call dispose() on it.
  const char* src =
    "class D\n"
    "  fun box dispose() => None\n"
    "primitive P\n"
    "  fun f[A: D #read, B: D #read](c: Two[A, B] iso) =>\n"
    "    with (d, e) = (consume c).pair do None end\n";

  REJECT_AT("expr", src, 5,
    "the initialiser of a with block can't be iso or trn");
  ASSERT_TRUE(first_error_frame_has("The type val->A fits the value"));

  // The note is about the elements, not about the aliases that q has.
  const char* untyped =
    "class D\n"
    "  fun box dispose() => None\n"
    "primitive P\n"
    "  fun f[A: D #read, B: D #read](c: Two[A, B] iso) =>\n"
    "    let q = (consume c).pair\n"
    "    with (d, e) = q do None end\n";

  REJECT_AT("expr", untyped, 6,
    "the initialiser of a with block can't be iso or trn");
  ASSERT_TRUE(first_error_frame_has(
    "iso^->A #read can be iso^ or trn^ for some type arguments"));
  ASSERT_TRUE(first_error_frame_has("The type val->A fits the value"));

  const char* written =
    "class D\n"
    "  fun box dispose() => None\n"
    "primitive P\n"
    "  fun f[A: D #read, B: D #read](c: Two[A, B] iso) =>\n"
    "    let q: (val->A, val->B) = (consume c).pair\n"
    "    with (d, e) = q do None end\n";

  COMPILE_AT("verify", written);
}

TEST_F(ViewpointDowngradeTest, CopyIsNotSubtypeOfTheConsumedValue)
{
  // `y` is consumed and `x` is copied. The copy can be a tag where the consumed
  // value is an iso, so its type argument doesn't fit.
  const char* src =
    "class K\n"
    "primitive P\n"
    "  fun both[Y: X, X](y: Y, x: X): None => None\n"
    "  fun f[B: Any #any](h: Two[K ref, B] iso, h': Two[K ref, B] iso) =>\n"
    "    let x = (consume h).pair._1\n"
    "    let y = (consume h').pair._1\n"
    "    both(consume y, x)\n";

  REJECT_AT("expr", src, 7, "type argument is outside its constraint");

  COMPILE_AT("verify",
    "class K\n"
    "primitive P\n"
    "  fun both[Y: X, X](y: Y, x: X): None => None\n"
    "  fun f[B: Any #any](h: Two[K ref, B] iso, h': Two[K ref, B] iso) =>\n"
    "    let x = (consume h).pair._1\n"
    "    let y = (consume h').pair._1\n"
    "    both(consume y, consume x)\n");
}

TEST_F(ViewpointDowngradeTest, OuterViewOfValueLeavingNarrowing)
{
  // `box->iso^` is a tag, and `box->val` is a val. So a value that is one or
  // the other can't leave as if it were always a val.
  const char* rejected =
    "primitive P\n"
    "  fun mk[T: Origin iso, A](): box->T^->A ? => error\n"
    "  fun f[T: Origin iso, A: Any #any](): (Any val | None) ? =>\n"
    "    iftype A <: Any ref then mk[T, A]()? else None end\n";

  REJECT_AT("expr", rejected, 4, "function body isn't the result type");

  const char* src =
    "primitive P\n"
    "  fun mk[T: Origin iso, A](): box->T^->A ? => error\n"
    "  fun f[T: Origin iso, A: Any #any](): (Any tag | None) ? =>\n"
    "    let r = iftype A <: Any ref then mk[T, A]()? else None end\n"
    "    let s = r\n"
    "    s\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, SetWrittenAsOneCapabilityKeepsAliasAndOuterView)
{
  // The supertype is written with one capability for the whole set: `box` for
  // `#read`. For a ref, an alias of `iso^->A` and `box->iso^->A` are a tag. The
  // same types with a box in place of A are a val.
  const char* narrowings[] = {"Origin #read", "(Origin ref | None)",
    "(Origin ref | EphemBox[U8] val)", "Origin ref"};

  struct
  {
    const char* view;
    const char* value;
    bool can_be_val;
  } reads[] =
  {
    {"T^->A", "x", false},
    {"box->T^->A", "x", false},
    {"box->T^->A", "mk[T, A]()?", false},
    {"T^->A", "mk[T, A]()?", true},
    {"iso->T^->A", "mk[T, A]()?", true},
    {"trn->T^->A", "mk[T, A]()?", true}
  };

  for(auto& read : reads)
  {
    for(const char* narrowing : narrowings)
    {
      for(const char* result : {"Any val", "Any tag"})
      {
        std::string src = std::string(pair_src) +
          "primitive P\n"
          "  fun mk[T: Origin iso, A](): " + read.view + " ? => error\n"
          "  fun f[T: Origin iso, A: Any #any](): (" + result +
            " | None) ? =>\n"
          "    let x = mk[T, A]()?\n"
          "    let r = iftype A <: " + narrowing + " then " + read.value +
          " else None end\n"
          "    r\n";

        SCOPED_TRACE(src);

        if(read.can_be_val || (strcmp(result, "Any tag") == 0))
        {
          DO(test_compile(src.c_str(), "verify"));
        } else {
          DO(expect_errors_at(src.c_str(), "expr",
            {{pair_lines + 6, "function body isn't the result type"}}));
        }
      }
    }
  }
}

TEST_F(ViewpointDowngradeTest, AliasAndConsumeOfNarrowedValueRejected)
{
  // The caller would get the same object as a val and as an iso.
  const char* src =
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any](c: Cell[A] iso):\n"
    "    ((Origin val | None), T^->A)\n"
    "  =>\n"
    "    let x = (consume c).item\n"
    "    let shared = iftype A <: (Origin ref | None) then x else None end\n"
    "    (shared, consume x)\n";

  REJECT_AT("expr", src, 7, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, PairLeavingNarrowingCompiles)
{
  // The value is written as an `Any val`, and in one instance it is a pair.
  std::string src = std::string(pair_src) +
    "primitive P\n"
    "  fun f[A: Any #any](c: Cell[A] iso) =>\n"
    "    let r = iftype A <: Any ref then (consume c).item else None end\n"
    "    let l = {()(r) => None}\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[(String ref, String ref)](\n"
    "      recover Cell[(String ref, String ref)]((String, String)) end)\n"
    "    P.f[String ref](recover Cell[String ref](String) end)\n";

  DO(test_compile(src.c_str(), "ir"));
}

TEST_F(ViewpointDowngradeTest, LiteralCapturesValueInNarrowing)
{
  // The field's type is written for the literal's class, where A has its own
  // constraint. The captured value fits it.
  const char* src =
    "primitive P\n"
    "  fun alias_of[A: Any #any](c: Cell[A] iso) =>\n"
    "    iftype A <: Any ref then\n"
    "      let x = (consume c).item\n"
    "      let l = {()(x): Any tag => x}\n"
    "    end\n"
    "  fun consumed[A: Any #any](c: Cell[A] iso) =>\n"
    "    iftype A <: Any ref then\n"
    "      let x = (consume c).item\n"
    "      let l = {()(x = consume x): Any tag => x}\n"
    "    end\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, SiblingNarrowedAfterReadIsIgnored)
{
  // Where A is a String val it isn't a sibling that counts, so only B decides.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any ref](c: Two[A, B] iso):\n"
    "    (T^->B | None)\n"
    "  =>\n"
    "    let p = (consume c).pair\n"
    "    iftype A <: String val then (consume p)._2 else None end\n");

  // A String ref counts, so the element is a val where B alone would be an iso.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any ref](c: Two[A, B] iso):\n"
    "    (T^->B | None)\n"
    "  =>\n"
    "    let p = (consume c).pair\n"
    "    iftype A <: String ref then (consume p)._2 else None end\n",
    6, "function body isn't the result type");

  // The same inside the branch, where p's type still names the narrowed A.
  COMPILE_AT("verify",
    "class Triple[A, B, C]\n"
    "  let items: (A, B, C)\n"
    "  new create(a: A, b: B, c: C) =>\n"
    "    items = (consume a, consume b, consume c)\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any ref, C: Any #any](t: Triple[A, B, C] iso,\n"
    "    h: Two[B, C] iso)\n"
    "  =>\n"
    "    var x = (consume h).pair._1\n"
    "    let p = (consume t).items\n"
    "    iftype A <: String val then\n"
    "      x = (consume p)._2\n"
    "    end\n");

  REJECT_AT("expr",
    "class Triple[A, B, C]\n"
    "  let items: (A, B, C)\n"
    "  new create(a: A, b: B, c: C) =>\n"
    "    items = (consume a, consume b, consume c)\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any ref, C: Any #any](t: Triple[A, B, C] iso,\n"
    "    h: Two[B, C] iso)\n"
    "  =>\n"
    "    var x = (consume h).pair._1\n"
    "    let p = (consume t).items\n"
    "    iftype A <: String ref then\n"
    "      x = (consume p)._2\n"
    "    end\n",
    12, "right side must be a subtype of left side");
}

TEST_F(ViewpointDowngradeTest, AlwaysDowngradedElementCopies)
{
  // Beside a ref, or beside another A, an A that can't be iso is a val or a
  // tag wherever it would downgrade, so it copies without a written type.
  const char* src =
    "primitive P\n"
    "  fun beside_ref[A: Any #read](h: Two[String ref, A] iso):\n"
    "    (val->A, val->A)\n"
    "  =>\n"
    "    let x = (consume h).pair._2\n"
    "    (x, x)\n"
    "  fun beside_same[A: Any #read](h: Holder[A] iso): (val->A, val->A) =>\n"
    "    let x = (consume h).pair._1\n"
    "    (x, x)\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, SiblingNarrowedToNonSendable)
{
  // Inside the iftype B is non-sendable, so x is a val there and its alias is
  // one too.
  const char* src =
    "class Named\n"
    "  var s: String ref = String\n"
    "  fun val v(): U8 => 1\n"
    "primitive P\n"
    "  fun take(a: Named val, b: Named val) => None\n"
    "  fun f[A: Named ref, B: Any #any](h: Two[A, B] iso): (String val | "
      "None) =>\n"
    "    let x = (consume h).pair._1\n"
    "    iftype B <: Any ref then\n"
    "      x.v()\n"
    "      take(x, x)\n"
    "      match x\n"
    "      | let y: Named val => y.s\n"
    "      end\n"
    "      x.s\n"
    "    end\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, WrittenValBindingCopies)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] iso): (val->A, val->A) =>\n"
    "    let x: val->A = (consume c).item\n"
    "    let y = x\n"
    "    (x, y)\n"
    "  fun g[A: Any #any](h: Holder[A] iso) =>\n"
    "    let p: (val->A, val->A) = (consume h).pair\n"
    "    let q: (val->A, val->A) = p\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, UntypedCopyRejected)
{
  // At A = String ref, x is an iso and y is its alias, a tag.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] iso): (val->A, val->A) =>\n"
    "    let x = (consume c).item\n"
    "    let y = x\n"
    "    (x, y)\n",
    5, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, LocalThatCanBeUniqueIsNotAVal)
{
  // x is an alias of an element that is an iso^ or a val, so it can be a tag.
  struct { const char* use; const char* error; } uses[] =
  {
    {"    let g = r~take(x)\n", "argument not assignable to parameter"},
    {"    let g = x~v()\n", "receiver type is not a subtype of target type"},
    {"    x.>v()\n", "receiver type is not a subtype of target type"},
    {"    x.v()\n", "receiver type is not a subtype of target type"}
  };

  const char* start =
    "class K\n"
    "  fun val v(): None => None\n"
    "class R\n"
    "  fun box take(k: K val): None => None\n"
    "primitive P\n"
    "  fun f[B: Any #any](h: Two[K ref, B] iso, r: R ref) =>\n";

  for(auto& u : uses)
  {
    std::string untyped = start;
    untyped += "    let x = (consume h).pair._1\n";
    untyped += u.use;
    REJECT_AT("expr", untyped.c_str(), 8, u.error);

    std::string written = start;
    written += "    let x: K val = (consume h).pair._1\n";
    written += u.use;
    COMPILE_AT("verify", written.c_str());
  }
}

TEST_F(ViewpointDowngradeTest, LocalThatCanBeUniqueAsAPattern)
{
  // The match calls eq on an alias of the element. If the element is an iso^,
  // that is a tag.
  std::string start =
    "class E\n"
    "  fun box eq(o: E val): Bool => true\n"
    "primitive P\n"
    "  fun f[B: Any #any](h: Two[E ref, B] iso, k: E val) =>\n";

  REJECT_AT("expr", (start +
    "    let q = (consume h).pair._1\n"
    "    match k | q => None end\n").c_str(),
    6, "eq cannot be called on this pattern");
  REJECT_AT("expr", (start +
    "    let q = (consume h).pair._1\n"
    "    match (k, U8(1)) | (q, 1) => None end\n").c_str(),
    6, "eq cannot be called on this pattern");
  COMPILE_AT("verify", (start +
    "    let q: val->E = (consume h).pair._1\n"
    "    match k | q => None end\n").c_str());
  COMPILE_AT("verify", (start +
    "    let q: E val = (consume h).pair._1\n"
    "    match (k, U8(1)) | (q, 1) => None end\n").c_str());
}

TEST_F(ViewpointDowngradeTest, CaptureAndLiteralOfAnElementThatCanBeUnique)
{
  // Without a written type, each holds a copy of the element. If the element is
  // an iso^, that is a tag.
  std::string start =
    "class E\n"
    "primitive P\n"
    "  fun f[B: Any #any](h: Two[E ref, B] iso) =>\n";

  REJECT_AT("expr", (start +
    "    {()(x = (consume h).pair._1) => let y: E val = x }\n").c_str(),
    4, "right side must be a subtype of left side");
  COMPILE_AT("verify", (start +
    "    {()(x: E val = (consume h).pair._1) => let y: E val = x }\n").c_str());

  REJECT_AT("expr", (start +
    "    let a = [(consume h).pair._1]\n"
    "    let b: Array[E val] = a\n").c_str(),
    5, "right side must be a subtype of left side");
  COMPILE_AT("verify", (start +
    "    let a = [as E val: (consume h).pair._1]\n"
    "    let b: Array[E val] = a\n").c_str());

  // A partial application captures its arguments without a written type too.
  std::string with_same =
    "class E\n"
    "primitive P\n"
    "  fun same(e: E val): E val => e\n"
    "  fun f[B: Any #any](h: Two[E ref, B] iso): {(): E val} =>\n";

  REJECT_AT("expr", (with_same +
    "    this~same((consume h).pair._1)\n").c_str(),
    5, "argument not assignable to parameter");
  COMPILE_AT("verify", (with_same +
    "    let e: E val = (consume h).pair._1\n"
    "    this~same(e)\n").c_str());
}

TEST_F(ViewpointDowngradeTest, AliasBoundCoversBothAnswersRejected)
{
  // (iso^)! is iso, which isn't below val, although iso^ is.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] iso) =>\n"
    "    let x = (consume c).item\n"
    "    let y = x\n"
    "    let v: val->A = y\n",
    5, "right side must be a subtype of left side");
}

TEST_F(ViewpointDowngradeTest, CopyThenNarrowRejected)
{
  // One String can't become two iso^.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any](h: Holder[A] iso):\n"
    "    ((String iso^, String iso^) | None)\n"
    "  =>\n"
    "    let p = (consume h).pair\n"
    "    let q = p\n"
    "    iftype A <: String iso then ((consume p)._1, (consume q)._1)\n"
    "    else None end\n",
    7, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, ValToIsoThroughAliasRejected)
{
  // At A = String ref the result is a String iso, so a shared String would
  // become a unique one.
  REJECT_AT("expr",
    "type View[U: Any #any*, X] is U->X\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: val->A): View[String iso^, A] => x\n",
    3, "function body isn't the result type");

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](x: val->A): T^->A => x\n",
    2, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, ElementAsViewpointOfItsBoundRejected)
{
  // A can be a pair of refs, which the read makes a pair of vals. B is one
  // object, so `T^->B` is an iso.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, B: Any ref, A: B](c: Cell[A] iso): T^->B =>\n"
    "    (consume c).item\n",
    3, "function body isn't the result type");

  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[B: Any ref, A: B](c: Cell[A] iso): val->B =>\n"
    "    (consume c).item\n");
}

TEST_F(ViewpointDowngradeTest, SameViewpointThroughAnotherOrigin)
{
  const char* src =
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](c: Cell[A] iso): T^->A =>\n"
    "    (consume c).item\n"
    "  fun g[T: Origin iso, A: Any #any, B: Any #any](h: Two[A, B] iso):\n"
    "    T^->(A, B)\n"
    "  =>\n"
    "    (consume h).pair\n";

  COMPILE_AT("verify", src);
}

TEST_F(ViewpointDowngradeTest, ElementAsStandaloneViewpointRejected)
{
  // At A = String ref the element is a val beside the other String ref, and
  // T^->A is an iso^.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](h: Holder[A] iso): T^->A =>\n"
    "    (consume h).pair._1\n",
    3, "function body isn't the result type");

  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](h: Two[A, U8] iso): T^->A =>\n"
    "    (consume h).pair._1\n");
}

TEST_F(ViewpointDowngradeTest, TypeArgumentInvariance)
{
  const char* src =
    "primitive P\n"
    "  fun one[T: Origin iso, A: Any ref](x: EphemBox[T^->A]):\n"
    "    EphemBox[T^->A] => x\n"
    "  fun two[T: Origin iso, A: Any #any, B: Any ref](\n"
    "    x: EphemBox[T^->(A, B)]): EphemBox[T^->(A, B)] => x\n";

  COMPILE_AT("verify", src);

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](x: EphemBox[T^->A]):\n"
    "    EphemBox[val->A] => x\n",
    3, "function body isn't the result type");

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any ref](x: EphemBox[T^->(A, "
      "B)]):\n"
    "    EphemBox[(T^->A, T^->B)] => x\n",
    3, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, WrittenBindingThatCanBeUniqueRejected)
{
  // Each of these binds an iso^ at A = String ref.
  const char* note = "The type val->A fits the value";

  REJECT_AT("verify",
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref](x: T^->A) => None\n",
    2, "illegal type for parameter");
  ASSERT_TRUE(first_error_frame_has(note));

  REJECT_AT("verify",
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref]() =>\n"
    "    let l = {(x: T^->A) => None}\n",
    3, "illegal type for parameter");
  ASSERT_TRUE(first_error_frame_has(note));

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref](c: Cell[A] iso) =>\n"
    "    let x: T^->A = (consume c).item\n",
    3, "Invalid type for field of assignment");
  ASSERT_TRUE(first_error_frame_has(note));

  REJECT_AT("expr",
    "class C[T: String iso, A: Any ref]\n"
    "  var f: T^->A\n"
    "  new create(c: Cell[A] iso) => f = (consume c).item\n",
    3, "Invalid type for field of assignment");
  ASSERT_TRUE(first_error_frame_has(note));

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref](x: (val->A | None)) =>\n"
    "    match x\n"
    "    | let y: T^->A => None\n"
    "    end\n",
    4, "this pattern can never match");
  ASSERT_TRUE(first_error_frame_has(note));

  // An alias hides the `^`, so the note matters most here.
  REJECT_AT("verify",
    "type View[T: String iso, A: Any ref] is T^->A\n"
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref](x: View[T, A]) => None\n",
    3, "illegal type for parameter");
  ASSERT_TRUE(first_error_frame_has(note));

  REJECT_AT("expr",
    "type View[T: String iso, A: Any ref] is T^->A\n"
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref](c: Cell[A] iso) =>\n"
    "    let x: (View[T, A] | None) = (consume c).item\n",
    4, "Invalid type for field of assignment");
  ASSERT_TRUE(first_error_frame_has(note));
}

TEST_F(ViewpointDowngradeTest, ErrorForConsumeOfABindingThatCanBeUnique)
{
  // The consume fails before the check of the parameter's type, so its error
  // has to say what is wrong with the type.
  const char* note = "The type val->A fits the value";
  const char* error = "can't consume to this capability";

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref](x: T^->A): val->A =>\n"
    "    consume x\n",
    3, error);
  ASSERT_TRUE(first_error_frame_has(note));

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref](x: (T^->A | None)) =>\n"
    "    consume x\n",
    3, error);
  ASSERT_TRUE(first_error_frame_has(note));

  REJECT_AT("expr",
    "type View[T: String iso, A: Any ref] is T^->A\n"
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref](x: View[T, A]) =>\n"
    "    consume x\n",
    4, error);
  ASSERT_TRUE(first_error_frame_has(note));

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: String iso, A: Any ref]() =>\n"
    "    let l = {(x: T^->A): val->A => consume x}\n",
    3, error);
  ASSERT_TRUE(first_error_frame_has(note));

  // The type that the note names.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: Any ref](x: val->A): val->A =>\n"
    "    consume x\n");

  // The capability is what is wrong here. An untyped local has an alias of the
  // element, which isn't an iso^.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] iso) =>\n"
    "    let x = (consume c).item\n"
    "    consume ref x\n",
    4, error);
  ASSERT_FALSE(first_error_frame_has("for some type arguments"));

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[V: String iso, W: String iso, A: Any ref](\n"
    "    h: {(): V^->W^->A} val)\n"
    "  =>\n"
    "    let x = h()\n"
    "    consume ref x\n",
    6, error);
  ASSERT_FALSE(first_error_frame_has("for some type arguments"));

  // No type argument decides what this one is.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f(x: String iso^): String iso^ =>\n"
    "    consume x\n",
    3, error);
  ASSERT_FALSE(first_error_frame_has("for some type arguments"));
}

TEST_F(ViewpointDowngradeTest, ErrorSaysWhyReturnConsumes)
{
  const char* note = "If you declare it with the type val->A, returning it "
    "doesn't consume it";

  REJECT_AT("verify",
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] iso): (val->A, val->A) =>\n"
    "    let x = (consume c).item\n"
    "    (x, x)\n",
    4, "can't use a consumed local or field in an expression");
  ASSERT_TRUE(first_error_frame_has(note));

  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] iso): (val->A, val->A) =>\n"
    "    let x: val->A = (consume c).item\n"
    "    (x, x)\n");

  // An iso is always consumed. No other type prevents that.
  REJECT_AT("verify",
    "primitive P\n"
    "  fun f(x: Origin iso): (Origin iso^, Origin iso^) => (x, x)\n",
    2, "can't use a consumed local or field in an expression");
  ASSERT_FALSE(first_error_frame_has("If you declare it"));
}

TEST_F(ViewpointDowngradeTest, ErrorForCopyOfCopyNamesTheWrittenType)
{
  // y is an alias of x. The binding to change is x, which has the value. The
  // check of an A #any looks at each capability of A, and the text names none.
  for(const char* con : {"ref", "#read", "#any"})
  {
    std::string src = std::string("primitive P\n"
      "  fun f[A: Any ") + con + "](c: Cell[A] iso): (val->A, val->A) =>\n"
      "    let x = (consume c).item\n"
      "    let y = x\n"
      "    (consume x, y)\n";

    REJECT_AT("expr", src.c_str(), 5, "function body isn't the result type");
    ASSERT_TRUE(first_error_frame_has(
      "binding the value with the written type val->A gives a type that fits "
      "here"));
  }
}

// Programs that say `val->A`, or write the type arguments, where the compiler
// can't tell from the types alone what a value is.
TEST_F(ViewpointDowngradeTest, WrittenTypesMakeUnclearProgramsCompile)
{
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun loop[T: Origin iso, A: Any ref](i: Iterator[T^->A] ref,\n"
    "    r: Array[val->A])\n"
    "  =>\n"
    "    for x in i do r.push(consume x) end\n");

  // The field has a viewpoint around its tuple.
  COMPILE_AT("verify",
    "class Isos[A]\n"
    "  let p: iso->(A, A)\n"
    "  new create(x: iso->(A, A)) => p = consume x\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any trn](h: Isos[A] iso): val->A =>\n"
    "    (consume h).p._1\n");

  // A sibling that can be sendable leaves the element as a trn for some type
  // arguments, so recover needs a written val->A on x.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](h: Two[A, B] trn): box->A =>\n"
    "    let x: val->A = (consume h).pair._1\n"
    "    recover consume x end\n"
    "  fun g[A: Any #any, B: Any #any](h: Two[A, B] trn): box->A =>\n"
    "    let x = (consume h).pair._1\n"
    "    consume x\n");

  // The constraint of a type parameter is another type parameter.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun both[X, Y: X](x: X, y: Y) => None\n"
    "  fun f[B: Any #any](h: Two[Origin ref, B] iso) =>\n"
    "    both[Origin val, Origin val]((consume h).pair._1,\n"
    "      recover iso Origin end)\n");
}

TEST_F(ViewpointDowngradeTest, ErrorForConstraintThatVaries)
{
  // Where B is a val, the constraint is Origin iso^ and the check would pass.
  // Where B is a ref, the constraint is Origin val.
  REJECT_AT("expr",
    "class G[X: Any #any*]\n"
    "  fun m[Y: X]() => None\n"
    "primitive P\n"
    "  fun f[T: Origin iso, B: Any #read](\n"
    "    g: G[T^->(Origin ref, B)] box)\n"
    "  =>\n"
    "    g.m[(Origin iso^, B)]()\n",
    7, "type argument is outside its constraint");
  ASSERT_TRUE(first_error_frame_has(
    "for some type arguments the constraint has another capability"));
}

TEST_F(ViewpointDowngradeTest, ErrorSaysWhichSideAlwaysAdaptsAsVal)
{
  // Both types print as (R #read->K trn ^)->A ref. The K ref makes the element
  // of the tuple a val at each R that is a ref. The view of A by itself isn't
  // one for an A that is one object.
  REJECT_AT("expr",
    "class K\n"
    "type View[O: K #any, X] is O^->X\n"
    "primitive P\n"
    "  fun f[R: Origin #read, A: Any ref](\n"
    "    x: {(): View[R->K trn, (A, K ref)]} val): View[R->K trn, A]\n"
    "  =>\n"
    "    x()._1\n",
    7, "function body isn't the result type");
  ASSERT_TRUE(first_error_frame_has(
    "the subtype adapts ephemeral iso^/trn^ viewpoints as val->"));
}

TEST_F(ViewpointDowngradeTest, ErrorNamesTheSiblings)
{
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](h: Two[A, B] iso): String val =>\n"
    "    iftype B <: String iso then (consume h).pair._2 else \"\" end\n"
    "  fun g[A: Any #any](h: Two[A, String ref] iso): String iso^ =>\n"
    "    (consume h).pair._2\n",
    5, "function body isn't the result type");
  ASSERT_TRUE(first_error_frame_has(
    "is an element of a tuple. Another element is non-sendable where "
    "A #any is. Where String ref is non-sendable too, an iso^-> or a trn^-> "
    "makes it a val"));

  // The check looks at A as a trn, as a ref and as a whole. Each of those has
  // the same siblings, and the error names each sibling once.
  REJECT_AT("expr",
    "interface Out[A]\n"
    "  fun ref push(a: A)\n"
    "class Three[A, B, C]\n"
    "  let p: (A, B, C)\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any, C: Any #any](h: Three[A, B, C] iso,\n"
    "    o: Out[val->A] ref)\n"
    "  =>\n"
    "    let x = (consume h).p._1\n"
    "    o.push(x)\n",
    11, "argument not assignable to parameter");
  ASSERT_EQ(1u, first_error_frame_count("non-sendable where B #any is"));
  ASSERT_EQ(1u, first_error_frame_count("non-sendable where C #any is"));

  // The tuple holds a box->B and no B #any. The note says only that the second
  // element is non-sendable where B is.
  REJECT_AT("expr",
    "class Viewed[A, B]\n"
    "  let p: (A, box->B)\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](h: Viewed[A, B] iso): A iso^ =>\n"
    "    (consume h).p._1\n",
    6, "function body isn't the result type");
  ASSERT_EQ(1u, first_error_frame_count("non-sendable where B #any is"));
}

TEST_F(ViewpointDowngradeTest, MethodOnReceiverThatCanBeValRejected)
{
  REJECT_AT("expr",
    "interface I\n"
    "  fun ref change()\n"
    "primitive P\n"
    "  fun f[A: I ref, B: Any #any](h: Two[A, B] iso) =>\n"
    "    (consume h).pair._1.change()\n",
    5, "receiver type is not a subtype of target type");

  COMPILE_AT("verify",
    "interface I\n"
    "  fun ref change()\n"
    "primitive P\n"
    "  fun f[A: I ref, B: Any #send](h: Two[A, B] iso) =>\n"
    "    (consume h).pair._1.change()\n");
}

// A type argument as the capabilities of its leaves.
typedef std::vector<token_id> leaves_t;

struct bound_spec_t
{
  const char* text;
  std::vector<leaves_t> args;
};

static bool leaf_is_sendable(token_id cap)
{
  return (cap == TK_ISO) || (cap == TK_VAL) || (cap == TK_TAG);
}

static size_t non_sendable_count(const leaves_t& leaves)
{
  size_t n = 0;

  for(token_id cap : leaves)
    n += leaf_is_sendable(cap) ? 0 : 1;

  return n;
}

// The downgrade of an element that holds `A` beside `sibling`, checked at each
// type argument against the rule in the language design, applied to the
// leaves: a leaf that isn't sendable becomes val when its own element, or its
// own and another one, holds two such leaves in different elements of one
// tuple. The rule is written out here and shares no code with the compiler.
TEST_F(ViewpointDowngradeTest, DowngradeHoldsAtEachTypeArgument)
{
  const leaves_t iso = {TK_ISO}, trn = {TK_TRN}, ref = {TK_REF},
    val = {TK_VAL}, box = {TK_BOX}, tag = {TK_TAG}, two = {TK_REF, TK_REF},
    trns = {TK_TRN, TK_TRN},
    mixed = {TK_ISO, TK_REF}, one = {TK_VAL, TK_REF};

  const std::vector<bound_spec_t> bounds = {
    {"Any iso", {iso}},
    {"Any trn", {trn, trns}},
    {"Any ref", {ref, two}},
    {"Any val", {val}},
    {"Any box", {box}},
    {"Any tag", {tag}},
    {"Any #read", {ref, val, box, two, one}},
    {"Any #send", {iso, val, tag}},
    {"Any #share", {val, tag}},
    {"Any #alias", {ref, val, box, tag, two, one}},
    {"Any #any", {iso, trn, ref, val, box, tag, two, mixed, one}},
    {"Named iso", {iso}},
    {"Named ref", {ref}},
    {"Named #read", {ref, val, box}},
    {"Named #any", {iso, trn, ref, val, box, tag}},
    {"(Named iso | Named ref)", {iso, ref}},
    {"(Named iso | Named box)", {iso, box}},
    {"(Any val | Named ref)", {val, ref}}
  };

  // The type beside A, and what it can be. `con` is the constraint of B if that
  // is the type. A sibling that is A has the type argument of A.
  struct sibling_t
  {
    const char* text;
    const char* con;
    std::vector<leaves_t> args;
  };

  const std::vector<sibling_t> siblings = {
    {NULL, NULL, {{}}}, {"Named iso", NULL, {iso}}, {"Named trn", NULL, {trn}},
    {"Named ref", NULL, {ref}}, {"Named val", NULL, {val}},
    {"Named box", NULL, {box}}, {"Named tag", NULL, {tag}}, {"A", NULL, {}},
    {"B", "Any iso", {iso}}, {"B", "Any ref", {ref, two}},
    {"B", "Any #read", {ref, val, box, two, one}},
    {"B", "Named #send", {iso, val, tag}},
    {"B", "Any #any", {iso, trn, ref, val, box, tag, two, mixed, one}}
  };

  size_t answers[4] = {0, 0, 0, 0};
  size_t kept_open = 0;

  std::vector<std::pair<const char*, const bound_spec_t*>> cases;

  for(const bound_spec_t& bound : bounds)
  {
    cases.push_back({"iso", &bound});
    cases.push_back({"trn", &bound});
  }

  for(auto& c : cases)
  {
    const bound_spec_t& bound = *c.second;

    // One method has a parameter xN for each sibling N, so that each bound
    // needs one program. BN is the sibling that is a type parameter.
    std::string type_params;
    std::string params;

    for(size_t i = 0; i < siblings.size(); i++)
    {
      const sibling_t& sibling = siblings[i];
      std::string n = std::to_string(i);
      std::string text = (sibling.text == NULL) ? "" : sibling.text;

      if(sibling.con != NULL)
      {
        text += n;
        type_params += ", " + text + ": " + sibling.con;
      }

      params += (i == 0) ? "" : ", ";
      params += "x" + n + ": T^->" + (text.empty() ? "A" : "(A, " + text + ")");
    }

    std::string src = "interface Named\n  fun m()\nclass Origin\n"
      "primitive P\n  fun f[T: Origin ";
    src += std::string(c.first) + ", A: " + bound.text + type_params + "](" +
      params + ") => None\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "expr"));

    for(size_t i = 0; i < siblings.size(); i++)
    {
      const sibling_t& sibling = siblings[i];
      std::string name = "x" + std::to_string(i);
      SCOPED_TRACE(name);

      ast_t* x = type_of(name.c_str());
      ast_t* elem = (sibling.text == NULL) ? x : ast_child(x);

      // An arrow whose origin can only be iso^ or trn^ and that always
      // downgrades has become val->A.
      viewpoint_downgrade_t d = VIEWPOINT_DOWNGRADE_ALWAYS;

      ASSERT_EQ(TK_ARROW, ast_id(elem));

      if(ast_id(ast_child(elem)) != TK_VAL)
        d = viewpoint_arrow_downgrade(elem, &opt);

      answers[d]++;

      bool some_kept = false;
      bool some_kept_non_iso = false;
      bool some_down = false;
      bool some_down_leaf = false;

      for(const leaves_t& arg : bound.args)
      {
        size_t own = non_sendable_count(arg);
        std::vector<leaves_t> others = sibling.args;

        if(others.empty())
          others.push_back(arg);

        for(const leaves_t& other : others)
        {
          bool beside = non_sendable_count(other) > 0;

          for(token_id leaf : arg)
          {
            // An iso^ or a trn^ adapts val, box and tag as a val does.
            bool kept_non_iso = ((leaf == TK_TRN) || (leaf == TK_REF)) &&
              (own < 2) && !beside;
            bool kept = (leaf == TK_ISO) || kept_non_iso;
            bool down = ((leaf == TK_TRN) || (leaf == TK_REF)) && !kept;
            bool down_leaf = !cap_sendable(leaf) && ((own >= 2) || beside);
            some_kept |= kept;
            some_kept_non_iso |= kept_non_iso;
            some_down |= down;
            some_down_leaf |= down_leaf;
          }
        }
      }

      if(d == VIEWPOINT_DOWNGRADE_NEVER)
        ASSERT_FALSE(some_down);

      if(d == VIEWPOINT_DOWNGRADE_ALWAYS)
        ASSERT_FALSE(some_kept);

      if(d == VIEWPOINT_DOWNGRADE_EXCEPT_ISO)
      {
        ASSERT_TRUE(some_kept);
        ASSERT_TRUE(some_down_leaf);
        ASSERT_FALSE(some_kept_non_iso);
      }

      if(d == VIEWPOINT_DOWNGRADE_VARIES)
      {
        ASSERT_TRUE(some_kept);
        ASSERT_TRUE(some_down_leaf);
        kept_open++;
      }
    }
  }

  // The table reaches every answer.
  ASSERT_LT(20u, answers[VIEWPOINT_DOWNGRADE_NEVER]);
  ASSERT_LT(20u, answers[VIEWPOINT_DOWNGRADE_ALWAYS]);
  ASSERT_LT(10u, answers[VIEWPOINT_DOWNGRADE_EXCEPT_ISO]);
  ASSERT_LT(10u, kept_open);
}

// A sibling counts only where the inner viewpoint beside it gives something
// non-sendable. Pair's own viewpoint is iso or iso^ here, so it never does.
TEST_F(ViewpointDowngradeTest, SendableInnerViewpointBlocksSiblings)
{
  const char* src =
    "class Holds[B: Origin iso]\n"
    "  var pair: (B->String ref, String ref)\n"
    "  new create(a: String iso, b: String ref) => pair = (consume a, b)\n"
    "primitive P\n"
    "  fun f[B: Origin iso](h: Holds[B] iso): String iso^ =>\n"
    "    (consume h).pair._1\n";

  COMPILE_AT("verify", src);

  // Through a trn^ it does, and the outer viewpoint is a val.
  REJECT_AT("expr",
    "class Holds[B: Origin trn]\n"
    "  var pair: (B^->String ref, String ref)\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun f[B: Origin trn](h: Holds[B] iso): String iso^ =>\n"
    "    (consume h).pair._1\n",
    6, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, SubstitutedInnerViewpointBlocksSiblings)
{
  // The type argument for A is an inner viewpoint that always gives an iso, so
  // the element isn't non-sendable, although the leaf C in it is.
  COMPILE_AT("verify",
    "interface Named\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any #any, B: Any #any](): T^->(A, B) ? => "
      "error\n"
    "  fun g[W: Origin iso, C: Named ref]() ? =>\n"
    "    let x: W->C = f[Origin iso, W->C, String ref]()?._1\n");
}

TEST_F(ViewpointDowngradeTest, InnerViewpointIsEvaluatedFirst)
{
  // U^->(A, B) is evaluated before T^-> adapts it. An inner iso-> makes both
  // elements sendable, so neither is a val. An inner ref-> leaves two String
  // ref, so both are a val.
  const char* src =
    "primitive P\n"
    "  fun f[T: Origin iso, U: Origin @, A: Any #any, B: Any #any]():\n"
    "    T^->(U->(A, B)) ? => error\n"
    "  fun g() ? =>\n"
    "    let x: String iso =\n"
    "      f[Origin iso, Origin @, String ref, String ref]()?._1\n";
  COMPILE_AT("verify", with_cap(src, "iso").c_str());
  REJECT_AT("expr", with_cap(src, "ref").c_str(), 5,
    "right side must be a subtype of left side");
}

TEST_F(ViewpointDowngradeTest, FieldBesideValueReadThroughOpenViewpoint)
{
  // The type parameter's `^` has no effect on a val, so the local's type and
  // the value's type are the same viewpoint.
  COMPILE_AT("verify",
    "interface Named\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f[A: (Any val | Named ref), B: Any #any](\n"
    "    h: Two[Cell[(A, String ref)] ref, B] iso)\n"
    "  =>\n"
    "    let z = (consume h).pair._1.item\n");
}

TEST_F(ViewpointDowngradeTest, InnerViewpointSubstitutedForElement)
{
  // A type argument puts an inner viewpoint between the leaf and the sibling
  // that the outer viewpoint already had beside it.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](h: Two[A, B] iso) =>\n"
    "    let p = (consume h).pair\n"
    "    let a: (val->A, val->B) = consume p\n"
    "class C[S: Any ref]\n"
    "  fun box g(h: Two[this->S, S] iso) =>\n"
    "    P.f[this->S, S](consume h)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[String ref].g(recover Two[String ref, String ref](String, String)\n"
    "      end)\n";

  COMPILE_AT("ir", src);
}

TEST_F(ViewpointDowngradeTest, SendableElementThatIsNeverIsoCopies)
{
  // U->String ref is sendable where U is val, and then it is a val, which iso^
  // and val adapt alike. So the first element always copies.
  COMPILE_AT("verify",
    "class Views[U: Origin #read]\n"
    "  var pair: (U->String ref, String ref)\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun f[U: Origin #read](h: Views[U] iso):\n"
    "    (val->U->String ref, val->U->String ref)\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    (x, x)\n");

  // The second one is an iso^ there.
  REJECT_AT("expr",
    "class Views[U: Origin #read]\n"
    "  var pair: (U->String ref, String ref)\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun f[U: Origin #read](h: Views[U] iso) =>\n"
    "    let x = (consume h).pair._2\n"
    "    let y = x\n"
    "    let z: String val = y\n",
    8, "right side must be a subtype of left side");
}

TEST_F(ViewpointDowngradeTest, BoxMethodOnReceiverThatCanBeValGivesVal)
{
  // At B = U8 the receiver is `A iso^` (`this` is `ref`) and at B = String ref
  // it is `A val` (`this` is `val`), so `get()` returns `String box`, not
  // `String val` or `String ref`. Upcasting the receiver to `A val` gives
  // `String val`.
  const char* src =
    "interface I\n"
    "  fun box get(): this->String ref\n"
    "primitive P\n"
    "  fun f[A: I ref, B: Any #any](h: Two[A, B] iso): String @ =>\n"
    "    (consume h).pair._1.get()\n";
  std::string with_box = src;
  with_box.replace(with_box.find('@'), 1, "box");
  COMPILE_AT("verify", with_box.c_str());

  std::string with_val = src;
  with_val.replace(with_val.find('@'), 1, "val");
  REJECT_AT("expr", with_val.c_str(), 5,
    "function body isn't the result type");

  std::string with_ref = src;
  with_ref.replace(with_ref.find('@'), 1, "ref");
  REJECT_AT("expr", with_ref.c_str(), 5,
    "function body isn't the result type");

  COMPILE_AT("verify",
    "interface I\n"
    "  fun box get(): this->String ref\n"
    "primitive P\n"
    "  fun f[A: I ref, B: Any #any](h: Two[A, B] iso): String val =>\n"
    "    let x: A val = (consume h).pair._1\n"
    "    x.get()\n");
}

TEST_F(ViewpointDowngradeTest, InnerViewpointDecidesWhetherItsLeafCounts)
{
  // The first element is a String iso through an inner iso->, so it stays an
  // iso^ whatever B is. Through an inner ref-> it is a String ref, which is a
  // val where B isn't sendable.
  const char* src =
    "primitive P\n"
    "  fun f[T: Origin iso, U: Origin @, B: Any #any]():\n"
    "    T^->(U->(String ref, B)) ? => error\n"
    "  fun g[B: Any #any]() ? =>\n"
    "    let x: String iso = f[Origin iso, Origin @, B]()?._1\n";
  COMPILE_AT("verify", with_cap(src, "iso").c_str());
  REJECT_AT("expr", with_cap(src, "ref").c_str(), 5,
    "right side must be a subtype of left side");
}

TEST_F(ViewpointDowngradeTest, UnionMembersAreNotSiblings)
{
  // Only one member of a union holds, so a lone union never downgrades for
  // the other member.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: String #any](c: Cell[(String ref | A)] iso):\n"
    "    (String iso^ | A)\n"
    "  =>\n"
    "    (consume c).item\n");

  // The union comes from a type argument, so the viewpoint meets it whole.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun field(c: Cell[(String ref | Array[U8] ref)] iso):\n"
    "    (String iso^ | Array[U8] iso^)\n"
    "  =>\n"
    "    (consume c).item\n"
    "  fun mk[T: Origin iso, A](): T^->A ? => error\n"
    "  fun f[T: Origin iso](): (T^->String ref | T^->Array[U8] ref) ? =>\n"
    "    mk[T, (String ref | Array[U8] ref)]()?\n");
}

TEST_F(ViewpointDowngradeTest, IntersectionMembersDowngradeTogether)
{
  // Every member of an intersection has the same capability, whichever it is.
  COMPILE_AT("verify",
    "interface I1\n"
    "  fun a()\n"
    "interface I2\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: Any #any](h: Two[(I1 ref & I2 ref), B] iso):\n"
    "    (I1 val & I2 val)\n"
    "  =>\n"
    "    (consume h).pair._1\n"
    "  fun g[B: Any #any](h: Two[(I1 ref & I2 ref), B] iso) =>\n"
    "    let x = (consume h).pair._1\n"
    "    iftype B <: String val then\n"
    "      let y: (I1 iso & I2 iso) = consume x\n"
    "    end\n");
}

// k is an iso for some type arguments and a val for others. A box method runs
// on both, because its result is a val.
TEST_F(ViewpointDowngradeTest, BoxMethodOnLocalThatCanBeIsoOrVal)
{
  const char* defs =
    "interface Named\n"
    "  fun m()\n"
    "class Get[A]\n"
    "  var a: A\n"
    "  new create(x: A) => a = consume x\n"
    "  fun box get(): this->A => a\n"
    "primitive P\n";

  std::string val_result = std::string(defs) +
    "  fun f[A: Named val, B: Any #any](h: Two[Get[A] ref, B] iso): A =>\n"
    "    let k = (consume h).pair._1\n"
    "    k.get()\n";
  COMPILE_AT("verify", val_result.c_str());

  // An iso receiver must not give out a ref to what it holds.
  std::string ref_result = std::string(defs) +
    "  fun f[B: Any #any](h: Two[Get[Named ref] ref, B] iso) =>\n"
    "    let k = (consume h).pair._1\n"
    "    let r = k.get()\n";
  REJECT_AT("expr", ref_result.c_str(), 10,
    "receiver type is not a subtype of target type");
}

TEST_F(ViewpointDowngradeTest, BoxMethodThatNeedsBoxReceiverRejected)
{
  // An iso can be a box receiver only if the arguments are sendable, and so is
  // a result that the caller uses.
  const char* defs =
    "class Q\n"
    "  let k: Origin ref = Origin\n"
    "  fun box take(k': Origin ref): None => None\n"
    "  fun box give(): Origin box => k\n"
    "  fun box number(n: U8): U8 => n\n"
    "primitive P\n"
    "  fun f[B: Any #any](t: Two[Q ref, B] iso, k: Origin ref) =>\n"
    "    let q = (consume t).pair._1\n";

  static const char* const rejected[] =
  {
    "    q.take(k)\n",
    "    let r = q.give()\n"
  };

  for(const char* use : rejected)
  {
    REJECT_AT("expr", (std::string(defs) + use).c_str(), 9,
      "receiver type is not a subtype of target type");
  }

  static const char* const accepted[] =
  {
    "    let r = q.number(1)\n",
    "    q.give()\n    None\n"
  };

  for(const char* use : accepted)
    COMPILE_AT("verify", (std::string(defs) + use).c_str());
}

TEST_F(ViewpointDowngradeTest, FieldOfReceiverThatCanBeIsoOrVal)
{
  // `x` is an iso for some type arguments and a val for others. Both can read
  // a field, although the only capability above both is tag.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any](h: Two[Cell[A] ref, A] iso) =>\n"
    "    let x = (consume h).pair._1\n"
    "    let y = x.item\n"
    "    let z: Any tag = y\n"
    "  fun g[A: Any #any](h: Two[Cell[A] ref, A] iso) =>\n"
    "    let y = (consume h).pair._1.item\n"
    "    let z: Any tag = consume y\n";

  COMPILE_AT("verify", src);

  // Aliased again, it can be a tag.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any](h: Two[Cell[A] ref, A] iso) =>\n"
    "    let x = (consume h).pair._1\n"
    "    let y = x\n"
    "    let z = y.item\n",
    5, "can't read a field through");
}

TEST_F(ViewpointDowngradeTest, ValueLeavesNarrowingWhateverItsOriginHolds)
{
  // Needs[A] is valid only in the branch. The value's type depends only on the
  // capability of the class it was read from.
  COMPILE_AT("verify",
    "interface Named\n"
    "  fun m()\n"
    "class Needs[X: Named val]\n"
    "primitive P\n"
    "  fun make[X: Named val, B: Any #any](): Two[Needs[X] ref, B] iso^ ? =>\n"
    "    error\n"
    "  fun f[A: Any #any, B: Any #any](): (val->B | None) ? =>\n"
    "    let r = iftype A <: Named val then make[A, B]()?.pair._2\n"
    "      else None end\n"
    "    let s: (val->B | None) = consume r\n"
    "    iftype A <: Named val then make[A, B]()?.pair._2 else None end\n");

  // The same holds for an origin that isn't unique.
  COMPILE_AT("verify",
    "interface Named\n"
    "  fun m()\n"
    "class Needs[X: Named val]\n"
    "primitive P\n"
    "  fun make[X: Named val, B: Any #any](): Two[Needs[X] ref, B] box ? =>\n"
    "    error\n"
    "  fun f[A: Any #any, B: Any #any](): (box->B | None) ? =>\n"
    "    iftype A <: Named val then make[A, B]()?.pair._2 else None end\n");
}

// A type that a value is returned as, and the capabilities that fit it, written
// out here so that the test shares no subtyping code with the compiler.
struct target_t
{
  const char* text;
  bool (*takes)(token_id cap, token_id eph);
};

static bool takes_val(token_id cap, token_id eph)
{
  return (cap == TK_VAL) || (((cap == TK_ISO) || (cap == TK_TRN)) &&
    (eph == TK_EPHEMERAL));
}

static bool takes_box(token_id cap, token_id eph)
{
  return takes_val(cap, eph) || (cap == TK_TRN) || (cap == TK_REF) ||
    (cap == TK_BOX);
}

static bool takes_iso(token_id cap, token_id eph)
{
  return (cap == TK_ISO) && (eph == TK_EPHEMERAL);
}

static bool takes_tag(token_id, token_id)
{
  return true;
}

// A viewpoint that is an iso^ for some type arguments and a val for others,
// inside another viewpoint. A bound of the inner one is no bound of the whole:
// iso^ is a subtype of val, but box->iso^ is a tag and box->val is a val.
TEST_F(ViewpointDowngradeTest, OuterOriginOfVaryingViewpoint)
{
  const char* const outers[] = {"iso", "trn", "ref", "val", "box", "V", "V^",
    "iso->box", "box->iso", "this"};
  const char* const inners[] = {"iso", "trn"};
  const char* const bounds[] = {"Any ref", "Any trn"};
  const char* const args[][2] = {{"Named ref", "(Named ref, Named ref)"},
    {"Named trn", "(Named trn, Named trn)"}};
  const target_t targets[] = {{"Any val", takes_val}, {"Any box", takes_box},
    {"Any iso^", takes_iso}, {"Any tag", takes_tag}};

  size_t accepted = 0;
  size_t rejected = 0;

  for(const char* outer : outers)
  {
    for(const char* inner : inners)
    {
      for(size_t b = 0; b < 2; b++)
      {
        // What the generic value can be: its type for one type argument and
        // for the other.
        std::string head = std::string("interface Named\n  fun m()\n"
          "class Origin\nclass Q[T: Origin ") + inner + ", V: Origin iso";
        std::string view = std::string(outer) + "->T^->";
        std::string src = head + ", A: " + bounds[b] + "]\n  fun mk(): " +
          view + "A ? => error\n";
        std::vector<std::vector<std::pair<token_id, token_id>>> given;
        std::string both = head + "]\n  fun f(x0: " + view + args[b][0] +
          ", x1: " + view + args[b][1] + ") => None\n";
        SCOPED_TRACE(both);
        DO(test_compile(both.c_str(), "expr"));

        for(const char* name : {"x0", "x1"})
        {
          ast_t* x = type_of(name);
          ast_t* leaf = (ast_id(x) == TK_TUPLETYPE) ? ast_child(x) : x;
          token_id caps[CAP_SPLIT_MAX];
          token_id ephs[CAP_SPLIT_MAX];
          int count = 0;
          ASSERT_TRUE(viewpoint_possible_caps(leaf, caps, ephs, &count, &opt));
          std::vector<std::pair<token_id, token_id>> each;

          for(int i = 0; i < count; i++)
          {
            cap_aliasing(&caps[i], &ephs[i]);
            each.push_back({caps[i], ephs[i]});
          }

          given.push_back(each);
        }

        // One method for each target, from line 6. The ones with a target that
        // doesn't take every capability in `given` each have an error.
        std::vector<size_t> bad_lines;
        std::vector<const char*> errs;
        size_t line = 6;

        for(const target_t& target : targets)
        {
          bool fits = true;

          for(auto& each : given)
          {
            for(auto& pair : each)
              fits = fits && target.takes(pair.first, pair.second);
          }

          src += "  fun f" + std::to_string(line) + "(): " + target.text +
            " ? => mk()?\n";

          if(fits)
          {
            accepted++;
          } else {
            rejected++;
            bad_lines.push_back(line);
            errs.push_back("function body isn't the result type");
          }

          line++;
        }

        SCOPED_TRACE(src);

        if(bad_lines.empty())
        {
          DO(test_compile(src.c_str(), "expr"));
          continue;
        }

        errs.push_back(NULL);
        errors_free(opt.check.errors);
        opt.check.errors = errors_alloc();
        DO(test_expected_errors(src.c_str(), "expr", errs.data()));
        errormsg_t* e = errors_get_first(opt.check.errors);

        for(size_t bad_line : bad_lines)
        {
          ASSERT_NE((void*)NULL, e);
          ASSERT_EQ(bad_line, e->line);
          e = e->next;
        }
      }
    }
  }

  ASSERT_LT(40u, accepted);
  ASSERT_LT(40u, rejected);
}

// The varying viewpoint is the type of a field, or what a box method adapts
// again.
TEST_F(ViewpointDowngradeTest, VaryingViewpointThroughAnotherView)
{
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](c: Keep[T^->A] box): val->A => "
      "c.item()\n",
    2, "function body isn't the result type");

  // Through iso^, each of the two answers fits itself.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](c: Through[T^, T^->A] box): T^->A =>\n"
    "    c.item()\n");
}

// A ref origin keeps both answers, so the outer viewpoint adds nothing.
TEST_F(ViewpointDowngradeTest, RefViewOfVaryingViewpointIsTheSame)
{
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun mk[T: Origin iso, A](): ref->T^->A ? => error\n"
    "  fun f[T: Origin iso, A: Any ref](): T^->A ? => mk[T, A]()?\n");
}

// The inner T^->B is an iso^ or a val, so it never makes the outer viewpoint
// downgrade, whatever is beside it.
TEST_F(ViewpointDowngradeTest, InnerViewpointThatIsAlwaysSendable)
{
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun mk[T: Origin iso, A, B](): T^->(T^->(A, B), B) ? => error\n"
    "  fun f[T: Origin iso, A: Any #share, B: Any #any](): T^->T^->B ? =>\n"
    "    mk[T, A, B]()?._1._2\n");
}

// B is never a tag. A bound over both answers would lose that.
TEST_F(ViewpointDowngradeTest, VaryingViewpointKeepsUnionConstraint)
{
  COMPILE_AT("verify",
    "interface Named\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f[A: Any #alias, B: (Named iso | Named ref)](h: Two[A, B] iso):\n"
    "    Any val\n"
    "  =>\n"
    "    (consume h).pair._2\n");
}

TEST_F(ViewpointDowngradeTest, SupertypeOriginOfVaryingViewpointRejected)
{
  // box->iso->A is a tag. box->T^->A is a val for a pair.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](x: box->iso->A): box->T^->A => x\n",
    2, "function body isn't the result type");

  // An Origin isn't a pair.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Origin ref](x: box->iso->A): box->T^->A => x\n");
}

// T^->A never downgrades here, but it can be a tag, so a lower bound of it says
// too little.
TEST_F(ViewpointDowngradeTest, MatchOnViewpointThatCanBeTag)
{
  const char* defs =
    "interface Named\n"
    "  fun box m()\n"
    "class K\n"
    "  fun box m() => None\n"
    "primitive P\n";

  std::string alias = std::string(defs) +
    "  fun f[T: Origin trn, A: Named #alias](c: Cell[A] trn): K val ? =>\n"
    "    (consume c).item as K val\n";
  REJECT_AT("expr", alias.c_str(), 7, "this capture violates capabilities");

  std::string read = std::string(defs) +
    "  fun f[T: Origin trn, A: Named #read](c: Cell[A] trn): K val ? =>\n"
    "    (consume c).item as K val\n";
  COMPILE_AT("verify", read.c_str());
}

TEST_F(ViewpointDowngradeTest, MatchOnOperandThatAlwaysFits)
{
  // A can be a tag, so the operand's upper bound is a tag. But the operand is a
  // subtype of the pattern for each type argument.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any](h: Holder[A] iso): (val->A | None) =>\n"
    "    match (consume h).pair._1\n"
    "    | let y: val->A => consume y\n"
    "    end\n";

  COMPILE_AT("verify", src);

  // The alias of an iso is a tag, and for that type argument `val->A` is a val.
  const char* alias =
    "primitive P\n"
    "  fun f[A: Any #any](h: Holder[A] iso): (val->A | None) =>\n"
    "    let x = (consume h).pair._1\n"
    "    match x\n"
    "    | let y: val->A => consume y\n"
    "    end\n";

  REJECT_AT("expr", alias, 5, "this capture violates capabilities");

  const char* isolated =
    "primitive P\n"
    "  fun f[A: Any #any](h: Holder[A] iso): (A^ | None) =>\n"
    "    match (consume h).pair._1\n"
    "    | let y: A => consume y\n"
    "    end\n";

  REJECT_AT("expr", isolated, 4, "this capture violates capabilities");
}

TEST_F(ViewpointDowngradeTest, MatchOnNestedVaryingViewpointRejected)
{
  // iso->T^->A is an iso^ for one element and a val for a pair.
  const char* src =
    "interface Named\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Named ref, B: Any #any](\n"
    "    c: Through[T, T^->(A, B)] box): A ?\n"
    "  =>\n"
    "    match c.item()._1\n"
    "    | let y: A => y\n"
    "    else error end\n";

  REJECT_AT("expr", src, 8,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone");

  COMPILE_AT("verify",
    "interface Named\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Named ref, B: Any #any](\n"
    "    c: Through[T, T^->(A, B)] box): val->A\n"
    "  =>\n"
    "    match c.item()._1\n"
    "    | let y: val->A => y\n"
    "    end\n");
}

TEST_F(ViewpointDowngradeTest, InferTypeArgumentsOfAVaryingElement)
{
  // An element that varies stays a viewpoint. Its type arguments don't vary.
  std::string start =
    "class Holds[X]\n"
    "class NamedHolds[X] is Named[X]\n"
    "interface Named[X]\n"
    "class Wrap[X]\n"
    "  new create(c: Holds[X] tag) => None\n"
    "primitive P\n"
    "  fun one[X](x: Holds[X] val): X => one[X](x)\n"
    "  fun pair[X, Y](x: (Holds[X] val, Y)): X => pair[X, Y](consume x)\n"
    "  fun named[X](x: Named[X] val): X => named[X](x)\n"
    "  fun nested[X](x: Holds[Holds[X]] val): X => nested[X](x)\n"
    "  fun same[X](x: Holds[X] val, y: Holds[X] val): X => same[X](x, y)\n"
    "  fun two[X: Any val](x: X, y: X): X => x\n"
    "  fun tup[X: Any val](x: (X, U8), y: (X, U8)): X => x._1\n";

  const char* bodies[] =
  {
    "f[B](h: Two[Holds[U8] ref, B] iso): U8 => one((consume h).pair._1)",
    "f[B](h: Two[Holds[U8] ref, B] trn): U8 => one((consume h).pair._1)",
    "f[B: Any #read](h: Two[Holds[U8] ref, B] iso): U8 =>\n"
      "    one((consume h).pair._1)",
    "f[A, B](h: Two[Holds[A] ref, B] iso): A => one((consume h).pair._1)",
    "f[B](h: Two[Holds[U8] ref, B] iso): U8 => pair((consume h).pair)",
    "f[B](h: Two[NamedHolds[U8] ref, B] iso): U8 => named((consume h).pair._1)",
    "f[B](h: Two[Holds[Holds[U8]] ref, B] iso): U8 =>\n"
      "    nested((consume h).pair._1)",
    "f[B](h: Two[Holds[U8] ref, B] iso): Wrap[U8] =>\n"
      "    Wrap((consume h).pair._1)",

    // The iftype decides what the element is, or the recover does.
    "f[B: Any #any](h: Two[Holds[U8] ref, B] iso): U8 =>\n"
      "    let q = (consume h).pair\n"
      "    iftype B <: Any val then one((consume q)._1) else 0 end",
    "f[B: Any #any](h: Two[Holds[U8] ref, B] iso): U8 =>\n"
      "    let q = (consume h).pair\n"
      "    iftype B <: Any ref then one((consume q)._1) else 0 end",
    "f[B: Any #any](h: Two[Holds[U8] ref, B] iso): U8 =>\n"
      "    let q = (consume h).pair._1\n"
      "    iftype B <: Any ref then one(q) else 0 end",
    "f[B](h: Two[Holds[U8] ref, B] iso): U8 =>\n"
      "    one(recover val (consume h).pair._1 end)",

    // It is the same type as that type from another argument then.
    "f[B: Any #any](h: Two[P ref, B] iso, y: P val): P val =>\n"
      "    let q = (consume h).pair\n"
      "    iftype B <: Any ref then two((consume q)._1, y) else y end",
    "f[B: Any #any](h: Two[P ref, B] iso, y: P val): P val =>\n"
      "    let q = (consume h).pair\n"
      "    iftype B <: Any ref then two(y, (consume q)._1) else y end",
    "f[B: Any #any](h: Two[P ref, B] iso, y: P val): P val =>\n"
      "    let q = (consume h).pair\n"
      "    iftype B <: Any ref then\n"
      "      tup(((consume q)._1, U8(1)), (y, U8(1)))\n"
      "    else\n"
      "      y\n"
      "    end",

    "f[B: Any #any](h: Two[P ref, B] iso, y: P val, c: Bool): P val =>\n"
      "    let q = (consume h).pair\n"
      "    iftype B <: Any ref then\n"
      "      two(if c then (consume q)._1 else y end, y)\n"
      "    else\n"
      "      y\n"
      "    end",

    // The same for a viewpoint that has no tuple in it.
    "f[R: Holds[U8] #read](x: R->Holds[U8] ref): U8 =>\n"
      "    iftype R <: Holds[U8] val then one(x) else 0 end",
    "f[R: Holds[U8] #read](x: R->Holds[U8] ref, y: Holds[U8] val)\n"
      "    : Holds[U8] val =>\n"
      "    iftype R <: Holds[U8] val then two(x, y) else y end"
  };

  for(const char* body : bodies)
    COMPILE_AT("verify", (start + "  fun " + body + "\n").c_str());

  REJECT_AT("expr",
    (start +
    "  fun f[B](h: Two[Holds[U8] ref, B] iso, y: Holds[U16] val) =>\n"
    "    same((consume h).pair._1, y)\n").c_str(),
    15, "the arguments give conflicting types for type parameter 'X'");

  // Neither the constraint of a type parameter behind a viewpoint nor a
  // viewpoint that depends only on its left side is evidence.
  for(const char* fun : {
    "f[A: Holds[U8] ref, B](h: Two[A, B] iso) =>\n"
      "    one((consume h).pair._1)",
    "f[A: Holds[U8] ref, B: Any val](h: Two[A, B] iso) =>\n"
      "    one((consume h).pair._1)",
    "f[A: Holds[U8] ref](h: Two[A, A] iso) =>\n"
      "    one((consume h).pair._1)",
    "f[R: Holds[U8] #read](x: R->Holds[U8] ref) =>\n"
      "    one(x)"})
  {
    REJECT_AT("expr", (start + "  fun " + fun + "\n").c_str(), 15,
      "could not infer the type arguments of 'one'");
  }

  // A tuple argument holds a copy of the element, which is a tag where the
  // element is an iso^.
  REJECT_AT("expr",
    (start +
    "  fun f[B](h: Two[P ref, B] iso, y: P val) =>\n"
    "    tup(((consume h).pair._1, U8(1)), (y, U8(1)))\n").c_str(),
    15, "the arguments give conflicting types for type parameter 'X'");
  COMPILE_AT("verify",
    (start +
    "  fun f[B](h: Two[P ref, B] iso, y: P val) =>\n"
    "    let x: P val = (consume h).pair._1\n"
    "    tup((x, U8(1)), (y, U8(1)))\n").c_str());

  // The inferred type argument doesn't make an element that can be a val a ref.
  REJECT_AT("expr",
    (start +
    "  fun change[X](x: Holds[X] ref) => None\n"
    "  fun f[B](h: Two[Holds[U8] ref, B] iso) =>\n"
    "    change((consume h).pair._1)\n").c_str(),
    16, "argument not assignable to parameter");
}

TEST_F(ViewpointDowngradeTest, InferATypeArgumentFromElementsWithOtherSiblings)
{
  // Each element can be an iso^, but not for the same type arguments, so
  // neither fits the other's type. Both fit as a val.
  std::string start =
    "class E\n"
    "class O\n"
    "type Maybe[T] is (T | None)\n"
    "primitive P\n"
    "  fun same[X](x: X, y: X): X^ => consume x\n"
    "  fun three[X](x: X, y: X, z: X): X^ => consume x\n"
    "  fun vals[X: Any val](x: X, y: X): X => x\n"
    "  fun tup[X](x: (X, X)): X^ => (consume x)._1\n";

  for(const char* body : {
    "f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso): E val =>\n"
      "    same((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[E ref, B] trn, i: Two[E ref, C] iso): E val =>\n"
      "    same((consume h).pair._1, (consume i).pair._1)",
    "f[A: Any ref, B, C](h: Two[A, B] iso, i: Two[A, C] iso): val->A =>\n"
      "    same((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso): E val =>\n"
      "    vals((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso, j: E iso): E val =>\n"
      "    three((consume h).pair._1, (consume i).pair._1, consume j)",

    // The element can be a part of the argument's type.
    "f[B, C](h: Two[(E ref | None), B] iso, i: Two[(E ref | None), C] iso):\n"
      "    (E val | None) => same((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[(E ref | O ref | None), B] iso,\n"
      "    i: Two[(E ref | O ref | None), C] iso): (E val | O val | None) =>\n"
      "    same((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[Maybe[E ref], B] iso, i: Two[Maybe[E ref], C] iso):\n"
      "    (E val | None) => same((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[(E ref, U8), B] iso, i: Two[(E ref, U8), C] iso):\n"
      "    (E val, U8) => same((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso): (E val, U8) =>\n"
      "    same(((consume h).pair._1, U8(1)), ((consume i).pair._1, U8(1)))",

    // One of the types as a val fits every argument.
    "f[B, C](h: Two[E ref, B] iso, i: Two[(E ref | None), C] iso):\n"
      "    (E val | None) => same((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[(E ref | None), B] iso, i: Two[E ref, C] iso):\n"
      "    (E val | None) => same((consume h).pair._1, (consume i).pair._1)",
    "f[A, B, C](h: Two[A, B] iso, i: Two[(A | None), C] iso):\n"
      "    (val->A | None) => same((consume h).pair._1, (consume i).pair._1)",
    "f[B](h: Two[E ref, B] iso, i: Two[(E ref | None), B] iso, j: E val):\n"
      "    (E val | None) =>\n"
      "    three((consume h).pair._1, (consume i).pair._1, j)",
    "f[B, C](h: Two[E ref, B] iso, i: Two[Any ref, C] iso): Any val =>\n"
      "    same((consume h).pair._1, (consume i).pair._1)",

    // The viewpoint of an O doesn't vary, so it stays.
    "f[B, C, R: O #read](h: Two[E ref, B] iso, i: Two[E ref, C] iso,\n"
      "    x: R->O ref, y: R->O ref, c: Bool): (E val | R->O ref) =>\n"
      "    same(if c then (consume h).pair._1 else x end,\n"
      "      if c then (consume i).pair._1 else y end)",

    // An alias of an iso is a tag.
    "f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso): E tag =>\n"
      "    let a = (consume h).pair\n"
      "    let b = (consume i).pair\n"
      "    same(a._1, b._1)",

    // The types in a tuple have to be exactly the same, so write it.
    "f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso): E val =>\n"
      "    tup[E val](((consume h).pair._1, (consume i).pair._1))"})
    COMPILE_AT("verify", (start + "  fun " + body + "\n").c_str());

  REJECT_AT("expr", (start +
    "  fun f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso): E iso^ =>\n"
    "    same((consume h).pair._1, (consume i).pair._1)\n").c_str(),
    10, "function body isn't the result type");
  REJECT_AT("expr", (start +
    "  fun f[B, C](h: Two[E ref, B] iso, i: Two[(E ref | None), C] iso):\n"
    "    (E iso^ | None) => same((consume h).pair._1, (consume i).pair._1)\n"
    ).c_str(), 10, "function body isn't the result type");

  const char* conflict =
    "the arguments give conflicting types for type parameter 'X'";

  for(const char* body : {
    "f[B, C](h: Two[E ref, B] iso, i: Two[O ref, C] iso) =>\n"
      "    same((consume h).pair._1, (consume i).pair._1)",
    "f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso, j: O val) =>\n"
      "    three((consume h).pair._1, (consume i).pair._1, j)",
    "f[B, C](h: Two[E ref, B] iso, i: Two[E ref, C] iso) =>\n"
      "    tup(((consume h).pair._1, (consume i).pair._1))",

    // These depend only on the left side.
    "f[R: O #read, S: O #read](x: R->E ref, y: S->E ref) =>\n"
      "    same(x, y)"})
    REJECT_AT("expr", (start + "  fun " + body + "\n").c_str(), 10,
      conflict);
}

TEST_F(ViewpointDowngradeTest, SharedParameterInfersValForVaryingElement)
{
  // The element is an iso^ or a val, so a val fits both. A tag would too, but
  // it can't be read.
  static const char* const programs[] =
  {
    "primitive S\n"
    "  fun dup[X: Any #share](x: X): (X, X) => (x, x)\n"
    "primitive P\n"
    "  fun f[B: Any #any](h: Two[Origin ref, B] iso):\n"
    "    (Origin val, Origin val)\n"
    "  =>\n"
    "    S.dup((consume h).pair._1)\n",

    "primitive S\n"
    "  fun dup[X: Any #alias](x: X): (X, X) => (x, x)\n"
    "primitive P\n"
    "  fun f[A: Any ref](h: Cell[A] iso): (val->A, val->A) =>\n"
    "    S.dup((consume h).item)\n",

    // The element can be a tag here, so only `val->A` says that it's a val when
    // A isn't a tag.
    "primitive S\n"
    "  fun one[X: Any #share](x: X): X => x\n"
    "primitive P\n"
    "  fun f[A: Origin #any, B: Any #any](h: Two[A, B] iso): val->A =>\n"
    "    S.one((consume h).pair._1)\n",

    "primitive S\n"
    "  fun one[X: (Any #share | None)](x: X): X => x\n"
    "primitive P\n"
    "  fun f[A: Origin #alias, B: Any #any](h: Two[(A | None), B] iso):\n"
    "    (box->A | None)\n"
    "  =>\n"
    "    S.one((consume h).pair._1)\n",

    // The capabilities of the other members of a union stay.
    "primitive S\n"
    "  fun dup[X: (Any #share | None)](x: X): (X, X) => (x, x)\n"
    "primitive P\n"
    "  fun f[B: Any #any](h: Two[(Origin ref | None), B] iso):\n"
    "    ((Origin val | None), (Origin val | None))\n"
    "  =>\n"
    "    S.dup((consume h).pair._1)\n",

    // `val->A` or `iso->A` isn't in the constraint, but `Named box` is.
    "interface Named\n"
    "  fun box m()\n"
    "primitive S\n"
    "  fun move[X: (Named box | Origin iso)](x: X): X^ => consume x\n"
    "primitive P\n"
    "  fun f[T: Origin trn, A: Named ref, C: Any #any, B: Origin ref](\n"
    "    h: {(): box->T^->(A, C)} val, i: Cell[B] iso):\n"
    "    (Named box | Origin iso^)\n"
    "  =>\n"
    "    S.move(if true then h()._1 else (consume i).item end)\n",

    // The second value is always an iso^, and it stays an iso.
    "primitive S\n"
    "  fun move[X: (Any #share | Origin iso)](x: X): X^ => consume x\n"
    "primitive P\n"
    "  fun f[A: Any ref, B: Origin ref](h: Cell[A] iso, i: Cell[B] iso):\n"
    "    (val->A | Origin iso^)\n"
    "  =>\n"
    "    S.move(\n"
    "      if true then (consume h).item else (consume i).item end)\n",

    // A val doesn't fit this constraint, and a tag does. The None stays a val.
    "primitive S\n"
    "  fun one[X: (Origin tag | None val)](x: X): (Origin tag | None val) =>\n"
    "    x\n"
    "primitive P\n"
    "  fun f[B: Any #any](h: Two[(Origin ref | None), B] iso):\n"
    "    (Origin tag | None val)\n"
    "  =>\n"
    "    S.one((consume h).pair._1)\n"
  };

  for(const char* src : programs)
    COMPILE_AT("verify", src);

  // A copy can be a tag, so here only a tag fits.
  REJECT_AT("expr",
    "primitive S\n"
    "  fun dup[X: Any #share](x: X): (X, X) => (x, x)\n"
    "primitive P\n"
    "  fun f[A: Any ref](h: Cell[A] iso): (val->A, val->A) =>\n"
    "    let x = (consume h).item\n"
    "    let r = S.dup(x)\n"
    "    r\n",
    7, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, ReceiverThatVariesInsideAnotherView)
{
  // The value is a trn^ or a val. For a trn^, the box view of it is a box, so
  // the method can't give a val.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "  fun box me(): this->Outer ref => this\n"
    "type Id[X: Origin #any*] is X\n"
    "interface SourceOf[Give: #any*, Same: #any*]\n"
    "  fun box get(): Give fun box alias(): Same\n"
    "type Source[V: Origin #any*, B: Any #any] is\n"
    "  SourceOf[V^->(Outer trn, B), Id[V]^->(Outer trn, B)]\n"
    "primitive P\n"
    "  fun f[W: Origin trn, R: Origin #read, B: Any #any](\n"
    "    ";
  const char* result = "function body isn't the result type";

  std::string nested = start +
    "h: {(): box->W^->(Outer trn, B)} val): Inner ";
  REJECT_AT("expr", (nested + "val =>\n    h()._1.get()\n").c_str(), 14,
    result);
  COMPILE_AT("verify", (nested + "box =>\n    h()._1.get()\n").c_str());

  // The same views, with the outer two as one left side.
  std::string left = start + "h: Source[R->W^, B] val): Inner ";
  REJECT_AT("expr", (left + "val =>\n    h.get()._1.get()\n").c_str(), 14,
    result);
  COMPILE_AT("verify", (left + "box =>\n    h.get()._1.get()\n").c_str());
  REJECT_AT("expr", (left + "val =>\n    h.alias()._1.get()\n").c_str(), 14,
    result);
  COMPILE_AT("verify", (left + "box =>\n    h.alias()._1.get()\n").c_str());

  // The outermost view varies between `trn^` (`this` is `ref`) and `val`
  // (`this` is `val`), so `get()` fits `Inner box` and rejects `Inner val`
  // unless the receiver is upcast to `Outer val`.
  std::string outermost = start + "h: {(): W^->(Outer trn, B)} val): Inner ";
  REJECT_AT("expr", (outermost + "val =>\n    h()._1.get()\n").c_str(), 14,
    result);
  COMPILE_AT("verify", (outermost + "box =>\n    h()._1.get()\n").c_str());
  COMPILE_AT("verify", (outermost +
    "val =>\n    let x: Outer val = h()._1\n    x.get()\n").c_str());

  // An iso view of a trn^ is an iso without the `^`. As a receiver it is a tag,
  // so the method can't be called.
  std::string iso = start + "h: {(): iso->W^->(Outer trn, B)} val): Outer ";
  REJECT_AT("expr", (iso + "box =>\n    h()._1.me()\n").c_str(), 14,
    "receiver type is not a subtype of target type");
}

TEST_F(ViewpointDowngradeTest, ReceiverThatDowngradesOnlyForSomeLeftSides)
{
  // Both elements are always non-sendable, so a trn^ adapts them as a val. But
  // the left side is a view, and it's a box if R or `this` is.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type Source[V: Origin #any*, B: Any ref] is SourceOf[V^->(Outer ref, B)]\n"
    "class P[R: Origin #read, W: Origin trn]\n";
  const char* result = "function body isn't the result type";

  static const char* const calls[][2] =
  {
    {"  fun f(h: R->Two[Outer ref, Origin ref] trn): Inner ",
      "    (consume h).pair._1.get()\n"},
    {"  fun f(h: R->Two[Outer ref, Origin ref] trn): Inner ",
      "    let x = (consume h).pair._1\n    x.get()\n"},
    {"  fun f(h: {(): this->Two[Outer ref, Origin ref] trn^} val): Inner ",
      "    h().pair._1.get()\n"},
    {"  fun f(h: Source[R->W^, Origin ref] val): Inner ",
      "    h.get()._1.get()\n"}
  };

  for(size_t i = 0; i < sizeof(calls) / sizeof(calls[0]); i++)
  {
    SCOPED_TRACE(i);
    std::string f = start + calls[i][0];
    int line = (i == 1) ? 10 : 9;
    REJECT_AT("expr", (f + "val =>\n" + calls[i][1]).c_str(), line, result);
    COMPILE_AT("verify", (f + "box =>\n" + calls[i][1]).c_str());
  }

  // Without a view around it, the trn^ always adapts as a val.
  COMPILE_AT("verify", (start +
    "  fun f(h: Two[Outer ref, Origin ref] trn): Inner val =>\n"
    "    (consume h).pair._1.get()\n").c_str());
}

TEST_F(ViewpointDowngradeTest, ResultOfReceiverKeepsTheOuterView)
{
  // The result depends on R, so an iftype after the call can narrow it. If R is
  // a val, then so is the result. If it can also be a box, the result can too.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type Source[V: Origin #any*, B: Any #any] is SourceOf[V^->(Outer ref,B)]\n"
    "primitive P\n"
    "  fun f[R: Origin #read, W: Origin trn, B: Any #any](\n";

  static const char* const calls[][2] =
  {
    // The trn^ always adapts as a val where the left side is a trn^.
    {"    h: R->Two[Outer ref, Origin ref] trn): (Inner val | None) =>\n",
      "    let x = (consume h).pair._1.get()\n"},
    // Whether it does depends on B.
    {"    h: Source[R->W^, B] val): (Inner val | None) =>\n",
      "    let x = h.get()._1.get()\n"},
    {"    h: {(): R->W^->(Outer ref, B)} val): (Inner val | None) =>\n",
      "    let x = h()._1.get()\n"}
  };

  for(size_t i = 0; i < sizeof(calls) / sizeof(calls[0]); i++)
  {
    SCOPED_TRACE(i);
    std::string f = start + calls[i][0] + calls[i][1];
    COMPILE_AT("verify",
      (f + "    iftype R <: Origin val then x else None end\n").c_str());
    REJECT_AT("expr",
      (f + "    iftype R <: Origin box then x else None end\n").c_str(), 11,
      "function body isn't the result type");
  }
}

TEST_F(ViewpointDowngradeTest, ReceiverThatIsNeverIsolatedStaysAsItIs)
{
  // An iso^ view of a box is a val, so a box method gives a val.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "primitive P\n";

  COMPILE_AT("verify", (start +
    "  fun f[A: Outer box](h: Cell[A] iso): Inner val =>\n"
    "    (consume h).item.get()\n").c_str());
  COMPILE_AT("verify", (start +
    "  fun f[A: Outer box, B: Any #send](h: Two[A, B] trn): Inner val =>\n"
    "    (consume h).pair._1.get()\n").c_str());
  REJECT_AT("expr", (start +
    "  fun f[R: Origin #read, A: Outer box](x: R->A): Inner val =>\n"
    "    x.get()\n").c_str(), 7, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, BoxMethodOnAnElementThatCanBeIsolated)
{
  // V^->A is an iso^ where A is a ref, and a box method on that gives a box.
  // With a box for A, it is a val.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "interface SourceOf[Give: #any*] fun box pair(): Give\n"
    "type Source[V: Origin #any*, A, B] is SourceOf[V^->(A, B)]\n"
    "primitive P\n"
    "  fun f[V: Origin iso, A: Outer ";
  std::string end =
    ", B: Any #send](\n"
    "    s: Source[V, A, B] val): Inner val\n"
    "  =>\n"
    "    s.pair()._1.get()\n";

  COMPILE_AT("verify", (start + "box" + end).c_str());
  REJECT_AT("expr", (start + "#read" + end).c_str(), 11,
    "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, ReceiverInsideAnotherViewThatNeverDowngrades)
{
  // B is sendable, so the trn^ never adapts as a val. If R is a box, the
  // element is a box, and so is what the method gives.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "primitive P\n"
    "  fun f[R: Origin #read, A: Outer box, B: Any #send](\n"
    "    h: R->Two[A, B] trn): Inner ";

  COMPILE_AT("verify",
    (start + "box =>\n    (consume h).pair._1.get()\n").c_str());
  REJECT_AT("expr",
    (start + "val =>\n    (consume h).pair._1.get()\n").c_str(), 8,
    "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, BoundsOfAViewWhoseLeftSideIsAView)
{
  // T^->W is a trn^ or a val, and both are below val. But a box view of a trn^
  // is a box, and an iso view of it is an iso^, whose box view is a tag. So the
  // bound of the whole view isn't what the bound of its left side gives.
  std::string start =
    "class Inner\n"
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type Source[V: Origin #any*, A] is SourceOf[box->V^->A]\n"
    "interface SinkOf[Take] fun ref put(x: Take)\n"
    "type Sink[V: Origin #any*, A] is SinkOf[box->V^->A]\n"
    "primitive P\n"
    "  fun f[T: Origin trn, W: Origin ";

  static const char* const reject[] = {"#read", "ref", NULL};

  for(size_t i = 0; reject[i] != NULL; i++)
  {
    SCOPED_TRACE(reject[i]);
    REJECT_AT("expr", (start + reject[i] +
      "](h: Source[iso->T^->W, Inner ref] box): Inner val =>\n"
      "    h.get()\n").c_str(), 8, "function body isn't the result type");
    REJECT_AT("expr", (start + reject[i] +
      "](h: Source[trn->T^->W, Inner ref] box): Inner val =>\n"
      "    h.get()\n").c_str(), 8, "function body isn't the result type");
  }

  // A tag isn't enough where the view is a val for one type argument.
  REJECT_AT("expr", (start +
    "#read](h: Sink[iso->T^->W, Inner ref] ref, x: Inner tag) =>\n"
    "    h.put(x)\n").c_str(), 8, "argument not assignable to parameter");
  COMPILE_AT("verify", (start +
    "#read](h: Sink[iso->T^->W, Inner ref] ref, x: Inner val) =>\n"
    "    h.put(x)\n").c_str());

  COMPILE_AT("verify", (start +
    "val](h: Source[iso->T^->W, Inner ref] box): Inner val =>\n"
    "    h.get()\n").c_str());
  COMPILE_AT("verify", (start +
    "#read](h: Source[iso->T^->W, Inner ref] box): Inner tag =>\n"
    "    h.get()\n").c_str());
}

TEST_F(ViewpointDowngradeTest, ReceiverWhoseLeftSideIsAnAliasedView)
{
  // The left side Aliased[T^->W]^ is a trn^ or a val, and a box view of the
  // trn^ is a box.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "type Aliased[X: Origin #any*] is X!\n"
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type Source[V: Origin #any*, A, B] is SourceOf[box->V^->(A, B)]\n"
    "primitive P\n"
    "  fun f[T: Origin trn, W: Origin #read](\n"
    "    h: Source[trn->Aliased[T^->W], Outer trn, Origin val] box): Inner ";

  REJECT_AT("expr", (start + "val =>\n    h.get()._1.get()\n").c_str(), 11,
    "function body isn't the result type");
  COMPILE_AT("verify", (start + "box =>\n    h.get()._1.get()\n").c_str());
}

TEST_F(ViewpointDowngradeTest, ReceiverInsideAViewThatIsUnique)
{
  // The outermost view is a consumed trn, or adapts through one, so an element
  // that isn't an iso^ or a trn^ is a val.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type Source[V: Origin #any*, A, B] is SourceOf[V^->(A, B)]\n"
    "primitive P\n"
    "  fun f[T: Origin trn, W: Origin #read, A: Outer box, B: Any #any](\n";

  static const char* const ends[] =
  {
    "    h: Cell[W->Two[A, B] trn] trn): Inner val =>\n"
    "    (consume h).item.pair._1.get()\n",
    "    h: Cell[W->Two[Outer trn, Origin ref] trn] trn): Inner val =>\n"
    "    (consume h).item.pair._1.get()\n",
    "    h: Source[T^->W, A, Origin val] box): Inner val =>\n"
    "    h.get()._1.get()\n",
    "    h: Source[T^->W, Outer ref, B] box): Inner box =>\n"
    "    h.get()._1.get()\n",
    "    h: Cell[W^->(Outer ref, B)] iso): Inner box =>\n"
    "    (consume h).item._1.get()\n"
  };

  for(size_t i = 0; i < sizeof(ends) / sizeof(ends[0]); i++)
  {
    SCOPED_TRACE(i);
    COMPILE_AT("verify", (start + ends[i]).c_str());
  }
}

TEST_F(ViewpointDowngradeTest, ChainKeepsAReceiverThatCanStillChange)
{
  // If B is sendable, what .> gives back is an iso^. So the method can't have
  // `this` as a val, or it could give away a val of an object that changes.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box share(to: {(this->Inner ref)} val) => to(inner)\n"
    "primitive P\n"
    "  fun f[R: Origin #read, B: Origin #any](\n"
    "    h: ";
  std::string use =
    " =>\n"
    "    let x = (consume h).pair._1.>share({(i: Inner ";
  std::string nested_use =
    " =>\n"
    "    let x = (consume h).item.pair._1.>share({(i: Inner ";
  std::string end = ") => None} val)\n    None\n";

  REJECT_AT("expr", (start + "Two[Outer ref, B] iso)" + use + "val" +
    end).c_str(), 8, "argument not assignable to parameter");
  REJECT_AT("expr", (start + "Two[Outer ref, B] trn)" + use + "val" +
    end).c_str(), 8, "argument not assignable to parameter");
  REJECT_AT("expr", (start + "Cell[R->Two[Outer ref, B] trn] trn)" +
    nested_use + "val" + end).c_str(), 8,
    "argument not assignable to parameter");

  COMPILE_AT("verify", (start + "Two[Outer ref, B] iso)" + use + "box" +
    end).c_str());
  COMPILE_AT("verify", (start + "Two[Outer ref, B] trn)" + use + "box" +
    end).c_str());

  // Neither element is sendable, so both are always val.
  COMPILE_AT("verify", (start + "Two[Outer ref, Origin ref] iso)" + use +
    "val" + end).c_str());

  // An ordinary call dispatches `ref` when `B` is sendable and `val` when not,
  // so `Inner box` fits and `Inner val` needs an explicit `Outer val` upcast.
  REJECT_AT("expr", (start + "Two[Outer ref, B] iso) =>\n"
    "    (consume h).pair._1.share({(i: Inner val) => None} val)\n").c_str(),
    8, "argument not assignable to parameter");
  COMPILE_AT("verify", (start + "Two[Outer ref, B] iso) =>\n"
    "    (consume h).pair._1.share({(i: Inner box) => None} val)\n").c_str());
  COMPILE_AT("verify", (start + "Two[Outer ref, B] iso) =>\n"
    "    let x: Outer val = (consume h).pair._1\n"
    "    x.share({(i: Inner val) => None} val)\n").c_str());
}

TEST_F(ViewpointDowngradeTest, UniqueReceiverInsideAnotherView)
{
  // The right end is a type parameter, so both views stay.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "  fun box share(to: {(this->Inner ref)} val) => to(inner)\n"
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type View[X: Origin #any*, Y] is X->Y\n"
    "primitive P\n"
    "  fun f[T: Origin trn, R: Origin iso, A: Outer ref, Q: Outer #read](\n"
    "    ";
  const char* arg = "argument not assignable to parameter";

  // An iso^ or a trn^ for each type argument, so `this` is a ref.
  COMPILE_AT("verify", (start +
    "h: SourceOf[T->R^->A]): Inner ref =>\n    h.get().get()\n").c_str());

  // T^->T^->A is a trn^. The .> gives it back, so `this` is a box.
  std::string chain = start +
    "h: SourceOf[T^->T^->A]) =>\n    h.get().>share({(i: Inner ";
  REJECT_AT("expr", (chain + "ref) => None} val)\n").c_str(), 11, arg);
  COMPILE_AT("verify", (chain + "box) => None} val)\n").c_str());

  // An iso^ or a val. A change to a ref or a val has to cover both.
  COMPILE_AT("verify", (start +
    "h: SourceOf[View[T^->R, Q]]): Inner box =>\n    h.get().get()\n").c_str());
}

TEST_F(ViewpointDowngradeTest, ChainGivesThisAsABoxOnATrn)
{
  // .> gives the trn^ back, and it can become a val. A method that has `this`
  // as a ref could keep a ref of what is in it.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box share(to: {(this->Inner ref)} val) => to(inner)\n"
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type Source[V: Origin #any*] is SourceOf[V->Outer ref]\n"
    "type View[X: Origin #any*, Y: Origin #any*] is X->Y\n"
    "class Other\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box share(to: {(this->Inner ref)} val) => to(inner)\n"
    "type Either is (Outer trn | Other trn)\n"
    "primitive P\n"
    "  fun f[T: Origin trn](h: ";
  std::string plain = "Outer trn) =>\n    (consume h)";
  std::string view = "Source[T^] box) =>\n    h.get()";
  std::string nested = "Source[View[T^, T^]] box) =>\n    h.get()";
  std::string in_union = "(Outer trn | Other trn)) =>\n    (consume h)";
  std::string in_alias = "Either) =>\n    (consume h)";
  std::string with_ref = "(Outer trn | Other ref)) =>\n    (consume h)";

  for(const std::string& receiver :
    {plain, view, nested, in_union, in_alias, with_ref})
  {
    REJECT_AT("expr", (start + receiver +
      ".>share({(i: Inner ref) => None} val)\n").c_str(), 14,
      "argument not assignable to parameter");
    COMPILE_AT("verify", (start + receiver +
      ".>share({(i: Inner box) => None} val)\n").c_str());

    // An ordinary call uses up the trn^.
    COMPILE_AT("verify", (start + receiver +
      ".share({(i: Inner ref) => None} val)\n").c_str());
  }

  // T->T^ is a non-ephemeral trn, so `this` is `box` even on `.`.
  std::string noneph_nested = "Source[View[T, T^]] box) =>\n    h.get()";
  REJECT_AT("expr", (start + noneph_nested +
    ".share({(i: Inner ref) => None} val)\n").c_str(), 14,
    "argument not assignable to parameter");
  COMPILE_AT("verify", (start + noneph_nested +
    ".share({(i: Inner box) => None} val)\n").c_str());
}

TEST_F(ViewpointDowngradeTest, BindingWhoseWholeViewIsNeverEphemeral)
{
  // T^->A can be a trn^, but iso->T^->A is then an iso without the ^.
  std::string start =
    "primitive P\n"
    "  fun f[T: Origin ";
  std::string end = ", A: Any ref](x: iso->T^->A) => None\n";

  COMPILE_AT("verify", (start + "trn" + end).c_str());
  COMPILE_AT("verify", (start + "trn, A: Origin ref](x: iso->T^->A):\n"
    "    (Origin val | (Origin val, Origin val))\n"
    "  => consume x\n").c_str());

  // iso->iso^ is an iso^.
  REJECT_AT("verify", (start + "iso" + end).c_str(), 2,
    "illegal type for parameter");
  ASSERT_TRUE(first_error_frame_has("The type val->A fits the value"));
}

TEST_F(ViewpointDowngradeTest, ReceiverWithManyTypeParametersKeepsItsView)
{
  // Where R is a val, so is everything behind it.
  std::string start =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "primitive P\n"
    "  fun f[R: Origin #read, S: Origin #read, T: Origin #read,\n"
    "    U: Origin #read, A: Outer #read](\n"
    "    h: R->S->T->";
  std::string end =
    "Cell[A] trn): (Inner val | None) =>\n"
    "    let x = (consume h).item.get()\n"
    "    iftype R <: Origin val then x else None end\n";

  COMPILE_AT("verify", (start + end).c_str());
  COMPILE_AT("verify", (start + "U->" + end).c_str());
}

TEST_F(ViewpointDowngradeTest, ReceiverThatIsAlwaysUniqueIsARef)
{
  // T^->T^ is a trn^, so `this` is a ref on `.`. T->T^ is a non-ephemeral trn,
  // so `this` is a box.
  std::string prefix =
    "class Inner\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun box get(): this->Inner ref => inner\n"
    "interface SourceOf[Give: #any*] fun box get(): Give\n"
    "type Source[V: Origin #any*] is SourceOf[V->Outer ref]\n"
    "type View[X: Origin #any*, Y: Origin #any*] is X->Y\n"
    "primitive P\n";

  COMPILE_AT("verify", (prefix +
    "  fun f[T: Origin trn](h: Source[View[T^, T^]] box): Inner ref =>\n"
    "    h.get().get()\n").c_str());
  COMPILE_AT("verify", (prefix +
    "  fun f[T: Origin trn](h: Source[View[T, T^]] box): Inner box =>\n"
    "    h.get().get()\n").c_str());
  REJECT_AT("expr", (prefix +
    "  fun f[T: Origin trn](h: Source[View[T, T^]] box): Inner ref =>\n"
    "    h.get().get()\n").c_str(), 10,
    "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, TypeArgumentThatCanBeEphemeral)
{
  // If B is sendable, the first element is an iso^. #any doesn't take that.
  std::string use =
    "primitive P\n"
    "  fun f[W: Origin iso, B: Origin #any](\n"
    "    h: Hold[W^->(Origin ref, B)] box) => None\n";

  REJECT_AT("expr", ("class Hold[A]\n" + use).c_str(), 4,
    "type argument is outside its constraint");
  COMPILE_AT("verify", ("class Hold[A: Any #any*]\n" + use).c_str());
}

TEST_F(ViewpointDowngradeTest, FieldThroughAViewOfAConsumedTrn)
{
  // (box->trn^)->box is a box. Only box->(trn^->box) would be a val.
  std::string start =
    "primitive P\n"
    "  fun f[R: Origin ";
  std::string end =
    "](h: R->Cell[Origin box] trn): Origin val =>\n"
    "    (consume h).item\n";

  REJECT_AT("expr", (start + "#read" + end).c_str(), 3,
    "function body isn't the result type");
  REJECT_AT("expr", (start + "box" + end).c_str(), 3,
    "function body isn't the result type");
  COMPILE_AT("verify", (start + "ref" + end).c_str());
  COMPILE_AT("verify", (start + "val" + end).c_str());
  COMPILE_AT("verify", (start +
    "#read](h: R->Cell[Origin box] trn): Origin box =>\n"
    "    (consume h).item\n").c_str());
}

TEST_F(ViewpointDowngradeTest, ReceiverErrorNamesTheCapabilityOfTheCheck)
{
  // The value is an iso or a val, and a box method can be called on both.
  std::string start =
    "class Outer\n"
    "  fun box look(): None => None\n"
    "  fun ref change(): None => None\n"
    "  fun ref take(o: Outer ref): None => None\n"
    "primitive P\n"
    "  fun f[B: Any #any](h: Two[Outer ref, B] iso, o: Outer ref) =>\n"
    "    let x = (consume h).pair._1\n"
    "    ";

  COMPILE_AT("verify", (start + "x.look()\n").c_str());

  // An iso can recover to a ref here, so the check is on a ref or a val.
  REJECT_AT("expr", (start + "x.change()\n").c_str(), 8,
    "receiver type is not a subtype of target type");
  ASSERT_TRUE(first_error_frame_has(
    "which becomes 'Outer box' in this context"));

  // A ref argument rules out recovery, so the check is on an iso or a val.
  REJECT_AT("expr", (start + "x.take(o)\n").c_str(), 8,
    "receiver type is not a subtype of target type");
  ASSERT_TRUE(first_error_frame_has(
    "which becomes 'Outer tag' in this context"));
}

TEST_F(ViewpointDowngradeTest, MethodsOfUnionJoinViewpointsOfParameterAndCap)
{
  // The joined signature compares the left sides `T` and `val`, and a
  // capability isn't a type.
  COMPILE_AT("verify",
    "interface I1[T: Origin val, A: Any ref]\n"
    "  fun ref put(c: T->A)\n"
    "interface I2[T: Origin val, A: Any ref]\n"
    "  fun ref put(c: val->A)\n"
    "primitive P\n"
    "  fun f[T: Origin val, A: Any ref](\n"
    "    u: (I1[T, A] ref | I2[T, A] ref), c: val->A)\n"
    "  =>\n"
    "    u.put(c)\n");

  // The result can be the val of either member.
  static const char* const get =
    "interface I1[T: Origin iso, A: Any ref]\n"
    "  fun ref get(): T^->A\n"
    "interface I2[T: Origin iso, A: Any ref]\n"
    "  fun ref get(): val->A\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](\n"
    "    u: (I1[T, A] ref | I2[T, A] ref)): ";

  COMPILE_AT("verify", (std::string(get) + "val->A => u.get()\n").c_str());
  REJECT_AT("expr", (std::string(get) + "T^->A => u.get()\n").c_str(), 7,
    "function body isn't the result type");

  // The parameter is the T^->A, which a val isn't always.
  REJECT_AT("expr",
    "interface I1[T: Origin iso, A: Any ref]\n"
    "  fun ref put(c: T^->A)\n"
    "interface I2[T: Origin iso, A: Any ref]\n"
    "  fun ref put(c: val->A)\n"
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](\n"
    "    u: (I1[T, A] ref | I2[T, A] ref), c: val->A)\n"
    "  =>\n"
    "    u.put(c)\n",
    9, "argument not assignable to parameter");
}

// EB[T^->A] can be an EB[val->A], so the match must check capabilities, and it
// can match.
TEST_F(ViewpointDowngradeTest, TypeArgumentsUnifyInEitherCase)
{
  const char* defs =
    "interface EB[X: Any #any*]\n"
    "  fun foo(): X ?\n"
    "class EC[X: Any #any*]\n"
    "  fun foo(): X ? => error\n"
    "primitive P\n";
  const char* capability =
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone";

  std::string interface_operand = std::string(defs) +
    "  fun f[T: Origin iso, A: Any ref](x: (EB[T^->A] ref | Any val)) =>\n"
    "    match x\n"
    "    | let y: EC[val->A] val => None\n"
    "    end\n";
  REJECT_AT("expr", interface_operand.c_str(), 8, capability);

  std::string class_operand = std::string(defs) +
    "  fun f[T: Origin iso, A: Any ref](x: (EC[T^->A] ref | Any val)) =>\n"
    "    match x\n"
    "    | let y: EB[val->A] val => None\n"
    "    end\n";
  REJECT_AT("expr", class_operand.c_str(), 8, capability);

  std::string same_class = std::string(defs) +
    "  fun f[T: Origin iso, A: Any ref](x: (EC[T^->A] ref | Any val)) =>\n"
    "    match x\n"
    "    | let y: EC[val->A] val => None\n"
    "    end\n";
  REJECT_AT("expr", same_class.c_str(), 8, capability);

  std::string can_match = std::string(defs) +
    "  fun f[T: Origin iso, A: Any ref](x: (EB[T^->A] | None)) =>\n"
    "    match x\n"
    "    | let y: EC[val->A] => None\n"
    "    end\n";
  COMPILE_AT("verify", can_match.c_str());
}

TEST_F(ViewpointDowngradeTest, BoundInPlaceOfTypeParameterKeepsItsCount)
{
  // `Any ref` is one object, but a type argument that fits it can be a tuple of
  // two. So a viewpoint of A with A's bound in its place still can be val.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: (Any ref | None)](x: Cell[A] iso): (Any iso^ | None) =>\n"
    "    (consume x).item\n",
    3, "function body isn't the result type");

  // The origin is a type parameter too. A val origin gives a val.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, A: (Any ref | None)](x: Keep[T^->A] val):\n"
    "    (Any val | None)\n"
    "  =>\n"
    "    x.item()\n"
    "  fun mk[T: Origin iso, A](): T^->A ? => error\n"
    "  fun g[T: Origin iso, A: (Any ref | None)](): (Any iso^ | None) ? =>\n"
    "    mk[T, A]()?\n",
    8, "function body isn't the result type");

  // Both answers fit a tag.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: (Any ref | None)](x: Cell[A] iso): (Any tag | None) =>\n"
    "    (consume x).item\n");
}

// Both members of an intersection are the same object, so both downgrade or
// neither does.
TEST_F(ViewpointDowngradeTest, IntersectionInVaryingViewpointIsWritten)
{
  const char* src =
    "interface I1\n"
    "  fun a()\n"
    "interface I2\n"
    "  fun b()\n"
    "interface EB[X]\n"
    "  fun foo(x: X)\n"
    "class EC[X]\n"
    "  fun foo(x: X) => None\n"
    "class H[X]\n"
    "  let p: ((I1 ref & I2 ref), X)\n"
    "  new create(a: (I1 ref & I2 ref), x: X) => p = (a, consume x)\n"
    "primitive P\n"
    "  fun up[X](x: X): EB[X] => EC[X]\n"
    "  fun f[X: Any #any](h: H[X] iso) =>\n"
    "    let x = (consume h).p._1\n"
    "    let l = {()(x) => None}\n"
    "  fun g[X: Any #any](h: H[X] iso) =>\n"
    "    let x = (consume h).p._1\n"
    "    let o = object let q: Any tag = x end\n"
    "  fun i[X: Any #any](h: H[X] iso) =>\n"
    "    let x = up((consume h).p._1)\n"
    "  fun w[T: Origin iso, X](): T^->((I1 ref & I2 ref), X) ? => error\n";

  COMPILE_AT("verify", src);
}

// The value's origin is a Two[Needs[A], B]. A isn't narrowed outside the
// iftype, or in a literal's own class. The value's type needs only the origin's
// capability.
TEST_F(ViewpointDowngradeTest, LiteralCapturesValueWithNarrowedOrigin)
{
  const char* fun =
    "  fun make[X: Named val, B](): Two[Needs[X] ref, B] iso^ ? => error\n"
    "  fun inside[A: Any #any, B: Any #any]() ? =>\n"
    "    iftype A <: Named val then\n"
    "      let v = make[A, B]()?.pair._2\n"
    "      let l = {()(v) => None}\n"
    "    end\n"
    "  fun outside[A: Any #any, B: Any #any]() ? =>\n"
    "    let v = iftype A <: Named val then make[A, B]()?.pair._2\n"
    "      else None end\n"
    "    let l = {()(v) => None}\n"
    "    let o = object let q: (Any tag | None) = v end\n"
    "    let m = object fun g(): Any tag => v end\n";

  for(const char* place : places)
  {
    std::string src = "interface Named\n  fun m()\nclass Needs[X: Named val]\n";
    src += place;
    src.replace(src.find('@'), 1, fun);
    COMPILE_AT("verify", src.c_str());
  }

  // Only the alias has the constraint.
  COMPILE_AT("verify",
    "interface Named\n"
    "  fun m()\n"
    "class Needs[X: Any #any]\n"
    "type NeedsOf[X: Named val] is Needs[X]\n"
    "primitive P\n"
    "  fun make[X: Named val, B: Any #any](): Two[NeedsOf[X] ref, B] box ? =>\n"
    "    error\n"
    "  fun f[A: Any #any, B: Any #any]() ? =>\n"
    "    iftype A <: Named val then\n"
    "      let v = make[A, B]()?.pair._2\n"
    "      let l = {()(v) => None}\n"
    "    end\n");
}

TEST_F(ViewpointDowngradeTest, LiteralKeepsVaryingViewpointInField)
{
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: Any trn](c: Cell[A] iso): {iso(): val->A} =>\n"
    "    let x = (consume c).item\n"
    "    {iso()(y = consume x): val->A => (consume this).y}\n");

  // Reading a captured val gives an alias of it, which is a val too.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[T: Origin iso, A: Any ref](c: Keep[T^->A] val): val->A =>\n"
    "    let x = c.item()\n"
    "    let l = {(): val->A => x}\n"
    "    l()\n");
}

// box->A! and box->A are non-sendable for the same type arguments. The type of
// the call can have either one beside B.
TEST_F(ViewpointDowngradeTest, AliasedSiblingBehindAViewIsTheSameSibling)
{
  for(const char* con : {"#any", "#read", "#alias"})
  {
    for(const char* sib : {"box->A!", "ref->A!", "L->A!", "box->A"})
    {
      std::string tps = std::string("[T: Origin iso, L: Origin #read, A: Any "
        ) + con + ", B: Any #any]";
      std::string type = std::string("T^->(B, ") + sib + ")";
      std::string src =
        "interface val S" + tps + "\n"
        "  fun m(): " + type + "\n"
        "primitive P\n"
        "  fun f" + tps + "(x: S[T, L, A, B]): " + type + " =>\n"
        "    x.m()\n";

      COMPILE_AT("verify", src.c_str());
    }
  }

  // An A! or an A^ beside B, where the constraint of each allows an iso^.
  for(const char* con : {"#any*", "#send*"})
  {
    for(const char* sib : {"A^", "A!", "box->A^", "L->A^", "Id[A]^",
      "Id[L->A]^"})
    {
      std::string src = std::string("type Id[X: Any #any*] is X\n"
        "primitive P\n"
        "  fun f[T: Origin iso, L: Origin #read, A: Any ") + con +
        ", B: Any " + con + "](x: {(): T^->(B, " + sib + ")} val):\n"
        "    T^->(B, " + sib + ")\n"
        "  =>\n"
        "    x()\n";
      SCOPED_TRACE(src);
      COMPILE_AT("verify", src.c_str());
    }
  }

  // An A that is a box is the same type as A! behind any view.
  COMPILE_AT("verify",
    "class K\n"
    "type Seen[U: Any #any*, V: Any #any*, A: Any #any*, B: Any #any*] is\n"
    "  U->(B, V->A)\n"
    "primitive P\n"
    "  fun f[T: Origin iso, W: Origin trn, R: Origin #read, A: K box,\n"
    "    B: K #any](x: {(): Seen[T^, R->W^, A!, B]} val):\n"
    "    Seen[T^, R->W^, A, B]\n"
    "  =>\n"
    "    x()\n"
    "  fun g[T: Origin iso, W: Origin trn, R: Origin #read, A: K box,\n"
    "    B: K #any](x: {(): Seen[T^, R->W^, A, B]} val):\n"
    "    Seen[T^, R->W^, A^, B]\n"
    "  =>\n"
    "    x()\n");

  // Through a trn^, an A! can be a val where an A is a trn^. Here f would make
  // a (K val, K val) a (K iso^, K val) with a ref for R.
  REJECT_AT("expr",
    "class K\n"
    "type Plain[U: Any #any*, V: Any #any*, A: Any #any*, B: Any #any*] is\n"
    "  U->(B, V->A)\n"
    "type Bang[U: Any #any*, V: Any #any*, A: Any trn, B: Any #any*] is\n"
    "  U->(B, V->A!)\n"
    "primitive P\n"
    "  fun f[T: Origin iso, W: Origin trn, R: Origin #read, A: K trn,\n"
    "    B: K #any](x: {(): Plain[T^, R->W^, A, B]} val):\n"
    "    Bang[T^, R->W^, A, B]\n"
    "  =>\n"
    "    x()\n",
    11, "function body isn't the result type");
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin iso, U: Origin trn, A: Any #any, B: Any #any](\n"
    "    x: {(): T^->(B, U^->A!)} val): T^->(B, U^->A)\n"
    "  =>\n"
    "    x()\n",
    5, "function body isn't the result type");
}

// The element beside B is non-sendable for the same type arguments in each of
// these.
TEST_F(ViewpointDowngradeTest, SameElementBehindARefView)
{
  for(const char* con : {"ref", "#read", "#any"})
  {
    for(const char* elem : {"ref->A", "ref->A!", "L->A", "L->A!", "A", "A!"})
    {
      std::string tps = std::string("[T: Origin iso, L: Origin ref, A: Any ") +
        con + ", B: Any #any]";
      std::string src =
        "primitive P\n"
        "  fun to" + tps + "(x: {(): T^->(B, " + elem + ")} val):\n"
        "    T^->(B, ref->A)\n"
        "  =>\n"
        "    x()\n"
        "  fun from" + tps + "(x: {(): T^->(B, ref->A)} val):\n"
        "    T^->(B, " + elem + ")\n"
        "  =>\n"
        "    x()\n";
      SCOPED_TRACE(src);

      // An A! can't stand in for an A that is an iso.
      if((strcmp(con, "#any") != 0) || (strchr(elem, '!') == NULL))
        COMPILE_AT("verify", src.c_str());
    }
  }
}

// A box->A is non-sendable wherever A is, so both are always a val.
TEST_F(ViewpointDowngradeTest, SiblingIsAViewOfTheSameTypeParameter)
{
  for(const char* view : {"box->A", "trn->A", "ref->A", "box->A!",
    "(U64, box->A)", "Seen[A]"})
  {
    for(const char* first : {"A", "box->A", "trn->A"})
    {
      std::string src = std::string(
        "type Seen[A: Any #any] is box->A\n"
        "primitive P\n"
        "  fun f[T: Origin iso, A: Origin #read](x: {(): T^->(") + first +
        ", " + view + ")} val): Origin val =>\n"
        "    let y = x()._1\n"
        "    let z = y\n"
        "    z\n";
      SCOPED_TRACE(src);
      COMPILE_AT("verify", src.c_str());
    }
  }

  // An iso->A is a tag wherever A isn't sendable, and so is an L->A for an iso
  // L.
  for(const char* view : {"iso->A", "L->A"})
  {
    std::string src = std::string(
      "primitive P\n"
      "  fun f[T: Origin iso, A: Origin #read, L: Origin iso](\n"
      "    x: {(): T^->(A, ") + view + ")} val): Origin val\n"
      "  =>\n"
      "    let y = x()._1\n"
      "    let z = y\n"
      "    z\n";
    SCOPED_TRACE(src);
    REJECT_AT("expr", src.c_str(), 7, "function body isn't the result type");
  }

  // With a (C1 ref | C2 val) for A and a C2 val for B, the first element is a
  // C1 iso^ or a C2 val.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #read, B: A](h: Two[A, B] iso): Any val =>\n"
    "    let y = (consume h).pair._1\n"
    "    let z = y\n"
    "    z\n",
    5, "function body isn't the result type");
}

// The downgrade depends on whether any sibling is non-sendable, so neither
// their order nor how the tuples nest matters.
TEST_F(ViewpointDowngradeTest, SiblingsInAnotherOrder)
{
  const char* src =
    "class Triple[A, B, C]\n"
    "  let p: (A, B, C)\n"
    "  let q: ((A, B), C)\n"
    "  let r: (A, (B, C))\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun order[A: Any ref, B: Any #any, C: Any #any](t: Triple[A, B, C] "
      "iso,\n"
    "    u: Triple[A, C, B] iso)\n"
    "  =>\n"
    "    var x = (consume t).p._1\n"
    "    x = (consume u).p._1\n"
    "  fun nested[A: Any trn, B: Any #any, C: Any #any](\n"
    "    t: Triple[A, B, C] iso, u: Triple[A, B, C] iso)\n"
    "  =>\n"
    "    var x = (consume t).q._1._1\n"
    "    x = (consume u).r._1\n";

  COMPILE_AT("verify", src);

  // An element is a val wherever its type by itself is one, and not the other
  // way around. So only the value without a sibling fits in place of the other.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[A: Any ref, B: Any #any](t: Two[A, B] iso, u: Cell[A] iso) =>\n"
    "    var x = (consume t).pair._1\n"
    "    x = (consume u).item\n");
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any ref, B: Any #any](t: Two[A, B] iso, u: Cell[A] iso) =>\n"
    "    var x = (consume u).item\n"
    "    x = (consume t).pair._1\n",
    4, "right side must be a subtype of left side");

  // The same with a sibling on each side: more siblings can make the element a
  // val at more type arguments.
  const char* triple =
    "class Triple[A, B, C]\n"
    "  let p: (A, B, C)\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun f[A: Any ref, B: Any #any, C: Any #any](t: Triple[A, B, C] iso,\n"
    "    u: Two[A, B] iso)\n"
    "  =>\n";
  COMPILE_AT("verify", (std::string(triple) +
    "    var x = (consume t).p._1\n"
    "    x = (consume u).pair._1\n").c_str());
  REJECT_AT("expr", (std::string(triple) +
    "    var x = (consume u).pair._1\n"
    "    x = (consume t).p._1\n").c_str(),
    9, "right side must be a subtype of left side");
}

TEST_F(ViewpointDowngradeTest, ChainOfReadsFitsItsOwnType)
{
  // Each read varies by itself, and there are more of them than one comparison
  // can keep apart.
  std::string chain =
    "class A1[B]\n"
    "  let p: (Origin ref, B)\n"
    "  new create() ? => error\n"
    "class A2[B]\n"
    "  let p: (A1[B] ref, B)\n"
    "  new create() ? => error\n"
    "class A3[B]\n"
    "  let p: (A2[B] ref, B)\n"
    "  new create() ? => error\n"
    "class A4[B]\n"
    "  let p: (A3[B] ref, B)\n"
    "  new create() ? => error\n"
    "class A5[B]\n"
    "  let p: (A4[B] ref, B)\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun id[X](x: X): X^ => consume x\n"
    "  fun f[B: Any #any](h: A5[B] iso) =>\n"
    "    let x = (consume h).p._1.p._1.p._1.p._1.p._1\n";

  static const char* const uses[] =
  {
    "    let y = consume x\n",
    "    let y = x\n",
    "    let y = x\n    let z = y\n",
    "    let y = (x, U8(1))\n",
    "    let y = id(x)\n",
    "    let y = {()(x) => None}\n"
  };

  for(const char* use : uses)
    COMPILE_AT("verify", (chain + use).c_str());

  // A copy of an iso is a tag.
  REJECT_AT("expr", (chain + "    let y: Origin val = x\n").c_str(), 20,
    "right side must be a subtype of left side");
}

static size_t count_view_ctxs(ast_t* ast)
{
  size_t count = (ast_id(ast) == TK_VIEWCTX) ? 1 : 0;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    count += count_view_ctxs(child);

  return count;
}

static std::string nested_views(size_t depth, bool distinct,
  const char* innermost = "A")
{
  std::string type = innermost;

  for(size_t i = 0; i < depth; i++)
    type = "Nest[T^, " + type + ", B" +
      (distinct ? std::to_string(i) : std::string("0")) + "]";

  return type;
}

// Each level of a nested viewpoint has the types of the levels inside it as
// siblings. If each of those listed its own siblings in full, the type would
// grow by a larger factor at each level. It grows by about two times, or three
// with an intersection at the end.
TEST_F(ViewpointDowngradeTest, DeeplyNestedViewpoints)
{
  const char* nest =
    "type Nest[U: Any #any*, X: Any #any*, B: Any #any*] is U->(X, B)\n"
    "primitive P\n";
  const char* params = "A: Any #any, B0: Any #any, B1: Any #any,\n"
    "    B2: Any #any, B3: Any #any, B4: Any #any";

  auto program = [&](const char* origin, size_t depth, bool distinct)
  {
    return std::string(nest) + "  fun mk[T: Origin " + origin + ", " + params +
      "](): " + nested_views(depth, distinct) + " ? => error\n"
      "  fun f[T: Origin " + origin + ", " + params + "]() ? =>\n"
      "    let x = mk[T, A, B0, B1, B2, B3, B4]()?\n"
      "    let y = consume x\n";
  };

  for(bool distinct : {false, true})
  {
    SCOPED_TRACE(distinct ? "distinct siblings" : "one sibling");
    size_t counts[2];

    for(size_t i = 0; i < 2; i++)
    {
      COMPILE_AT("expr", program("trn", 3 + i, distinct).c_str());
      counts[i] = count_view_ctxs(type_of("y"));
    }

    EXPECT_LT((size_t)0, counts[0]);
    EXPECT_LT(counts[1], counts[0] * 3);
  }

  // Each element is a view with the other element as its sibling. What a
  // sibling counts as has to match the element that it came from.
  size_t views[2];

  for(size_t i = 0; i < 2; i++)
  {
    std::string type = nested_views(3 + i, false, "U^->A");

    for(size_t at = type.find(", B0]"); at != std::string::npos;
      at = type.find(", B0]"))
      type.replace(at, 5, ", U^->B0]");

    std::string tps = "[T: Origin trn, U: Origin trn, A: Any #any, "
      "B0: Any #any]";
    std::string src = std::string(nest) + "  fun mk" + tps + "(): " + type +
      " ? => error\n"
      "  fun f" + tps + "() ? =>\n"
      "    let x = mk[T, U, A, B0]()?\n"
      "    let y = consume x\n";

    COMPILE_AT("expr", src.c_str());
    views[i] = count_view_ctxs(type_of("y"));
  }

  EXPECT_LT((size_t)0, views[0]);
  EXPECT_LT(views[1], views[0] * 3);

  COMPILE_AT("expr", program("iso", 12, false).c_str());

  // Both members of an intersection list the same siblings.
  size_t counts[2];

  for(size_t i = 0; i < 2; i++)
  {
    std::string type = nested_views(3 + i, false,
      "(V->Left ref & V->Right ref)");
    std::string src = std::string(nest) +
      "  fun mk[T: Origin trn, V: Origin #read, B0: Any #any](): " + type +
      " ? => error\n"
      "  fun f[T: Origin trn, V: Origin #read, B0: Any #any]() ? =>\n"
      "    let x = mk[T, V, B0]()?\n"
      "    let y = consume x\n"
      "interface Left\n"
      "  fun left() => None\n"
      "interface Right\n"
      "  fun right() => None\n";

    COMPILE_AT("expr", src.c_str());
    counts[i] = count_view_ctxs(type_of("y"));
  }

  EXPECT_LT((size_t)0, counts[0]);
  EXPECT_LT(counts[1], counts[0] * 4);
}

// Each viewpoint here gives a sendable type. If the compiler listed the
// capabilities of a right side twice, the time would double at each level.
TEST_F(ViewpointDowngradeTest, DeeplyNestedViewpointsOfASendableType)
{
  struct
  {
    const char* origin;
    const char* leaf;
  } cases[] = {{"iso", "A"}, {"trn", "iso->A"}};

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.origin);
    std::string type = c.leaf;

    for(size_t i = 0; i < 40; i++)
      type = "T^->(" + type + ")";

    std::string tps = std::string("[T: Origin ") + c.origin + ", A: Any #any]";
    COMPILE_AT("expr", ("primitive P\n"
      "  fun mk" + tps + "(): " + type + " ? => error\n"
      "  fun f" + tps + "(): " + type + " ? => mk[T, A]()?\n").c_str());
  }
}

// The type of the last read has a viewpoint in the left side of a viewpoint at
// each level. If the compiler looked at a left side twice, the time would
// double at each level.
TEST_F(ViewpointDowngradeTest, DeeplyNestedReads)
{
  std::string src =
    "class Node[B]\n"
    "  var kids: (Node[B] ref, B)\n"
    "  new create() ? => error\n"
    "primitive P\n"
    "  fun f[B: Any #any](n: Node[B] iso) =>\n"
    "    let x = (consume n)";

  for(int i = 0; i < 30; i++)
    src += ".kids._1";

  src += "\n    let y = consume x\n";

  COMPILE_AT("expr", src.c_str());
}

// An element beside a sibling that is never sendable downgrades to val for
// every non-sendable capability while keeping iso as iso^ (#9112).
TEST_F(ViewpointDowngradeTest, ExceptIsoBesideNonSendableSiblingCompiles)
{
  COMPILE_AT("ir",
    "class IsoCls\n"
    "class RefCls\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any box](h: Two[A, B] trn): box->A =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n"
    "  fun f_val[A: Any #any, B: Any box](h: Two[A, B] trn): val->A =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n"
    "  fun f_ref_sib[A: Any #any, B: Any ref](h: Two[A, B] trn): box->A =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n"
    "  fun f_trn_sib[A: Any #any, B: Any trn](h: Two[A, B] trn): val->A =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n"
    "  fun f_iso[A: (IsoCls iso | RefCls ref), B: Any box](\n"
    "    h: Two[A, B] iso): (IsoCls tag | RefCls val)\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    match x\n"
    "    | let o: IsoCls tag => o\n"
    "    | let v: RefCls val => v\n"
    "    end\n"
    "  fun f_union_trn[A: (Origin iso | Origin trn), B: Any box](\n"
    "    h: Two[A, B] trn): val->A\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n"
    "  fun f_union_ref[A: (Origin iso | Origin ref), B: Any box](\n"
    "    h: Two[A, B] trn): val->A\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n"
    "  fun f_holder[A: Any #any](h: Holder[A] trn): box->A =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Origin box = Origin\n"
    "    P.f[Origin iso, Origin box](recover Two[Origin iso, Origin box](\n"
    "      recover Origin end, Origin) end)\n"
    "    P.f[Origin trn, Origin box](recover Two[Origin trn, Origin box](\n"
    "      recover Origin end, Origin) end)\n"
    "    P.f[Origin ref, Origin box](recover Two[Origin ref, Origin box](\n"
    "      Origin, Origin) end)\n"
    "    P.f[Origin val, Origin box](recover Two[Origin val, Origin box](\n"
    "      recover Origin end, Origin) end)\n"
    "    P.f[Origin box, Origin box](recover Two[Origin box, Origin box](\n"
    "      Origin, Origin) end)\n"
    "    P.f[Origin tag, Origin box](recover Two[Origin tag, Origin box](\n"
    "      b, Origin) end)\n"
    "    P.f[(Origin ref, Origin ref), Origin box](\n"
    "      recover Two[(Origin ref, Origin ref), Origin box](\n"
    "        (Origin, Origin), Origin) end)\n"
    "    P.f[(Origin iso, Origin ref), Origin box](\n"
    "      recover Two[(Origin iso, Origin ref), Origin box](\n"
    "        (recover Origin end, Origin), Origin) end)\n"
    "    P.f_holder[Origin iso](recover Holder[Origin iso](\n"
    "      recover Origin end, recover Origin end) end)\n"
    "    P.f_holder[Origin ref](recover Holder[Origin ref](\n"
    "      Origin, Origin) end)\n");

  // #any* (including iso^ and trn^) and A! beside a non-sendable sibling.
  COMPILE_AT("verify",
    "class TwoAlias[A: Any #any*, B]\n"
    "  let pair: (A!, B)\n"
    "  new create(a: A!, b: B) => pair = (consume a, consume b)\n"
    "primitive P\n"
    "  fun f_alias[A: Any #any*, B: Any box](\n"
    "    h: TwoAlias[A, B] trn): box->A!\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n"
    "  fun f_star[T: Origin trn, A: Any #any*, B: Any box](\n"
    "    s: {(): T^->(A, B)} val): box->A\n"
    "  =>\n"
    "    let x = s()._1\n"
    "    recover consume x end\n");

  // Leaving an iftype that narrows B to Any box preserves EXCEPT_ISO and
  // TK_VIEWFORCED, including when the read occurs before the iftype
  // (requiring settle_ctx to freeze TK_VIEWSIBS) or A is
  // (Origin iso | Origin box).
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f_open[A: Any #any, B: Any #any](h: Two[A, B] trn):\n"
    "    (box->A | None)\n"
    "  =>\n"
    "    let x = iftype B <: Any box then (consume h).pair._1 else None end\n"
    "    recover consume x end\n"
    "  fun f_open_preread[A: Any #any, B: Any #any](h: Two[A, B] trn):\n"
    "    (box->A | None)\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    let y = iftype B <: Any box then consume x else None end\n"
    "    recover consume y end\n"
    "  fun f_iso_box_open[A: (Origin iso | Origin box), B: Any #any](\n"
    "    h: Two[A, B] trn): (Origin iso^ | Origin val | None)\n"
    "  =>\n"
    "    iftype B <: Any box then (consume h).pair._1 else None end\n");

  COMPILE_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin trn, A: Any #any, B: Any box](p: T^->(A, B)) => None\n"
    "  fun g[T: Origin trn, A: (Origin iso | Origin box), B: Any box](\n"
    "    q: T^->(A, B))\n"
    "  =>\n"
    "    None\n");
  ast_t* settle_elem = ast_child(type_of("p"));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_EXCEPT_ISO,
    viewpoint_arrow_downgrade(settle_elem, &opt));
  bool settle_changed = false;
  ast_t* settled = viewpoint_settle(settle_elem, false, &settle_changed, &opt);
  ASSERT_NE((void*)NULL, settled);
  ASSERT_TRUE(settle_changed);
  ASSERT_EQ(TK_ARROW, ast_id(settled));
  ASSERT_EQ(TK_VAL, ast_id(ast_child(settled)));
  ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(settled));
  ast_free_unattached(settled);

  ast_t* iso_box_elem = ast_child(type_of("q"));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_EXCEPT_ISO,
    viewpoint_arrow_downgrade(iso_box_elem, &opt));
  bool iso_box_changed = false;
  ast_t* iso_box_settled = viewpoint_settle(iso_box_elem, true,
    &iso_box_changed, &opt);
  ASSERT_NE((void*)NULL, iso_box_settled);
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(iso_box_settled));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_EXCEPT_ISO,
    viewpoint_arrow_downgrade(iso_box_settled, &opt));
  ast_free_unattached(iso_box_settled);

  // `fun box` calls on EXCEPT_ISO receivers and on `(Boxed iso | Boxed box)`
  // receivers (both ephemeral and aliased). When `A` is `Boxed iso`, the
  // ephemeral element is `Boxed iso^` (`this` is `ref`); otherwise it is
  // `Boxed val` (`this` is `val`).
  COMPILE_AT("verify",
    "class Boxed\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "  fun box get_val(): this->String val => \"ok\"\n"
    "  fun box put(arr: Array[this->String ref] ref) => arr.push(s)\n"
    "primitive P\n"
    "  fun f_dot[A: (Boxed iso | Boxed ref), B: Any box](\n"
    "    h: Two[A, B] trn): String box\n"
    "  =>\n"
    "    ((consume h).pair._1).get()\n"
    "  fun f_aliased_dot[A: (Boxed iso | Boxed ref), B: Any box](\n"
    "    h: Two[A, B] trn): String val\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    x.get_val()\n"
    "  fun f_chain_split[A: (Boxed iso | Boxed ref), B: Any box](\n"
    "    h: Two[A, B] trn, arr_ref: Array[String ref] ref,\n"
    "    arr_val: Array[String val] ref)\n"
    "  =>\n"
    "    iftype A <: Boxed iso then\n"
    "      (consume h).pair._1 .> put(arr_ref)\n"
    "    elseif A <: Boxed ref then\n"
    "      (consume h).pair._1 .> put(arr_val)\n"
    "    end\n"
    "  fun f_iso_box_dot[A: (Boxed iso | Boxed box), B: Any box](\n"
    "    h: Two[A, B] trn): String box\n"
    "  =>\n"
    "    ((consume h).pair._1).get()\n"
    "  fun f_iso_box_two[A: (Boxed iso | Boxed box), B: Any box](\n"
    "    h: Two[A, B] trn): String val\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    x.get_val()\n"
    "  fun f_iso_box_cell[A: (Boxed iso | Boxed box)](\n"
    "    h: Cell[A] trn): String val\n"
    "  =>\n"
    "    let x = (consume h).item\n"
    "    x.get_val()\n");

  // Under an outer non-ephemeral trn-> viewpoint, EXCEPT_ISO yields {iso^, val}
  // (ephemeral, allowing an iso capture) whereas VARIES would yield trn->trn^
  // = trn (non-ephemeral). Guard refutation over an aliased EXCEPT_ISO tuple
  // also proves it cannot instantiate to trn.
  COMPILE_AT("verify",
    "class IsoCls\n"
    "class RefCls\n"
    "class Arr[Z: Any #any*]\n"
    "type Al[Y: Any #any*] is Y!\n"
    "interface H\n"
    "  fun f_guard[T: Origin trn, A: (Origin iso | Origin ref),\n"
    "    B: Any box, X: Any #any](): Any tag\n"
    "  fun f_guard[T: Origin trn, A: (Origin iso | Origin ref),\n"
    "    B: Any box, X: Any #any](): U8\n"
    "    iftype X <: (Arr[Al[T^->(A, B)]] ref &\n"
    "      Arr[(Origin trn, val->B)] ref)\n"
    "class K\n"
    "  fun f_guard[T: Origin trn, A: (Origin iso | Origin ref),\n"
    "    B: Any box, X: Any #any](): Any tag\n"
    "  =>\n"
    "    \"no\"\n"
    "primitive P\n"
    "  fun f_match[U: Origin trn, T: Origin trn,\n"
    "    A: (IsoCls iso | RefCls ref), B: Any box](\n"
    "    s: {(): U->(T^->(A, B))} val): (IsoCls iso^ | RefCls val)\n"
    "  =>\n"
    "    match s()._1\n"
    "    | let o: IsoCls iso => consume o\n"
    "    | let v: RefCls val => v\n"
    "    end\n"
    "  fun check_guard() =>\n"
    "    let h: H val = K\n");
}

TEST_F(ViewpointDowngradeTest, ExceptIsoPreservesSoundness)
{
  // An inner viewpoint is evaluated first, so what the outer one adapts is
  // A beside B through the inner one. Through an inner iso-> both are
  // sendable, and A is an iso^ for each type argument. Through an inner ref->
  // A is a val where it is a String ref, so returning iso^ must be rejected.
  // T^ is an iso^, so nothing but the downgrade keeps A from being an iso^.
  const char* inner =
    "interface Maker[T: Origin iso, A: (String iso | String ref),\n"
    "  B: String ref]\n"
    "  fun make(): T^->(@->(A, B))\n"
    "primitive P\n"
    "  fun to_iso[T: Origin iso, A: (String iso | String ref),\n"
    "    B: String ref](m: Maker[T, A, B]): String iso^\n"
    "  =>\n"
    "    m.make()._1\n";
  COMPILE_AT("expr", with_cap(inner, "iso").c_str());
  REJECT_AT("expr", with_cap(inner, "ref").c_str(), 8,
    "function body isn't the result type");

  const char* inner_element =
    "interface Maker[T: Origin iso, A: Any ref, B: String ref]\n"
    "  fun make(): T^->((@->A), B)\n"
    "primitive P\n"
    "  fun to_iso[T: Origin iso, A: Any ref, B: String ref](\n"
    "    m: Maker[T, A, B]): Any iso^\n"
    "  =>\n"
    "    m.make()._1\n";
  COMPILE_AT("expr", with_cap(inner_element, "iso").c_str());
  REJECT_AT("expr", with_cap(inner_element, "ref").c_str(), 7,
    "function body isn't the result type");

  // (U->I1 ref & U->I2 ref) beside B: Any box downgrades to val when U is ref,
  // so returning I1 iso^ is rejected.
  REJECT_AT("expr",
    "interface I1\n"
    "interface I2\n"
    "primitive P\n"
    "  fun mk[T: Origin trn, U: Origin #any, B: Any box](): None ? => error\n"
    "  fun mk[T: Origin trn, U: Origin #any, B: Any box]():\n"
    "    T^->((U->I1 ref & U->I2 ref), B)\n"
    "    iftype U <: (Origin iso | Origin ref) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[T: Origin trn, U: Origin #any, B: Any box](): I1 iso^ ? =>\n"
    "    iftype U <: (Origin iso | Origin ref) then\n"
    "      mk[T, U, B]()?._1\n"
    "    else\n"
    "      error\n"
    "    end\n",
    11, "function body isn't the result type");

  // A `.>` chain on an EXCEPT_ISO value can hand back a live iso^ when A is
  // iso, so `this` in the chained fun box must be box, not val.
  REJECT_AT("expr",
    "class Boxed\n"
    "  let s: String ref = String\n"
    "  fun box put(arr: Array[this->String ref] ref) => arr.push(s)\n"
    "primitive P\n"
    "  fun f[A: (Boxed iso | Boxed ref), B: Any box](\n"
    "    h: Two[A, B] trn, arr: Array[String val] ref)\n"
    "  =>\n"
    "    (consume h).pair._1 .> put(arr)\n",
    8, "argument not assignable to parameter");

  // An aliased EXCEPT_ISO tuple still overlaps `(Origin iso, val->B)` in
  // guard refutation; treating EXCEPT_ISO as ALWAYS would refute the guard.
  REJECT_AT("expr",
    "class Arr[Z: Any #any*]\n"
    "type Al[Y: Any #any*] is Y!\n"
    "interface H\n"
    "  fun f_guard[T: Origin trn, A: (Origin iso | Origin ref),\n"
    "    B: Any box, X: Any #any](): Any tag\n"
    "  fun f_guard[T: Origin trn, A: (Origin iso | Origin ref),\n"
    "    B: Any box, X: Any #any](): U8\n"
    "    iftype X <: (Arr[Al[T^->(A, B)]] ref &\n"
    "      Arr[(Origin iso, val->B)] ref)\n"
    "class K\n"
    "  fun f_guard[T: Origin trn, A: (Origin iso | Origin ref),\n"
    "    B: Any box, X: Any #any](): Any tag\n"
    "  =>\n"
    "    \"no\"\n"
    "primitive P\n"
    "  fun check_guard() =>\n"
    "    let h: H val = K\n",
    17, "right side must be a subtype of left side");

  // Auto-recovered `fun ref` failure on `(Boxed iso | Boxed box)` beside
  // `B: Any box` reports `A box` (not `A tag`).
  REJECT_AT("expr",
    "class Boxed\n"
    "  fun ref touch() => None\n"
    "primitive P\n"
    "  fun f[A: (Boxed iso | Boxed box), B: Any box](h: Two[A, B] trn) =>\n"
    "    let x = (consume h).pair._1\n"
    "    x.touch()\n",
    6, "receiver type is not a subtype of target type");
  ASSERT_TRUE(first_error_frame_has("which becomes 'A box' in this context"));

  // Consuming an EXCEPT_ISO parameter fails because A = iso yields iso^,
  // which no binding can hold.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[T: Origin trn, A: Any #any, B: Any box](\n"
    "    x: T^->(A, B)): val->A\n"
    "  =>\n"
    "    (consume x)._1\n",
    5, "can't consume to this capability");
  ASSERT_TRUE(first_error_frame_has(
    "can be iso^ for some type arguments and val for others"));
  ASSERT_TRUE(first_error_frame_has("The type val->A fits the value"));

  // Returning an untyped EXCEPT_ISO local consumes it automatically.
  REJECT_AT("verify",
    "primitive P\n"
    "  fun f[A: Any #any, B: Any box](h: Two[A, B] trn): val->A =>\n"
    "    let x = (consume h).pair._1\n"
    "    try\n"
    "      x\n"
    "    then\n"
    "      let t: A tag = x\n"
    "    end\n",
    7, "can't use a consumed local or field in an expression");
  ASSERT_TRUE(first_error_frame_has(
    "'x' can be iso for some type arguments and val for others"));
  ASSERT_TRUE(first_error_frame_has(
    "If you declare it with the type val->A, returning it doesn't consume it"));

  // When the left origin isn't always iso^ or trn^, EXCEPT_ISO notes still
  // mention trn^ / trn.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any, B: Any box, H: Two[A, B] #any](h: H) =>\n"
    "    iftype H <: (Two[A, B] trn | Two[A, B] ref) then\n"
    "      let p: H^->(A, B) = (consume h).pair\n"
    "      None\n"
    "    end\n",
    4, "Invalid type for field of assignment");
  ASSERT_TRUE(first_error_frame_has(
    "can be iso^ or trn^ for some type arguments and val for others"));

  REJECT_AT("verify",
    "primitive P\n"
    "  fun f[A: Any #any, B: Any box, H: Two[A, B] #any](h: H): Any tag =>\n"
    "    iftype H <: (Two[A, B] trn | Two[A, B] ref) then\n"
    "      let x = (consume h).pair._1\n"
    "      try\n"
    "        x\n"
    "      then\n"
    "        let t: A tag = x\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end\n",
    8, "can't use a consumed local or field in an expression");
  ASSERT_TRUE(first_error_frame_has(
    "'x' can be iso or trn for some type arguments and val for others"));

  // Subtyping an EXCEPT_ISO arrow (Two[A, A]) against a VARIES arrow (Cell[A])
  // names the EXCEPT_ISO subtype in the downgrade note and lists its sibling.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any](\n"
    "    h: Two[A, A] trn, u: Cell[A] trn)\n"
    "  =>\n"
    "    var x = (consume u).item\n"
    "    x = (consume h).pair._1\n",
    6, "right side must be a subtype of left side");
  ASSERT_TRUE(first_error_frame_has(
    "the subtype can adapt ephemeral iso^/trn^ viewpoints as val->"));
  ASSERT_TRUE(first_error_frame_has(
    "is an element of a tuple. Another element is non-sendable where A"));

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any, B: Any box](h: Two[A, B] trn): A val =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n",
    4, "function body isn't the result type");

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: (Origin iso | Origin ref), B: Any box](\n"
    "    h: Two[A, B] iso): Origin iso^\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n",
    6, "function body isn't the result type");

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: (Origin iso | Origin ref), B: Any box](\n"
    "    h: Two[A, B] trn): Origin iso^\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover iso consume x end\n",
    6, "can't recover to this capability");

  // On an aliased Cell[(Boxed iso | Boxed box)] trn receiver, `fun box` calls
  // rely on auto-recovery; returning non-sendable `this->String ref` is
  // rejected.
  REJECT_AT("expr",
    "class Boxed\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "primitive P\n"
    "  fun f[A: (Boxed iso | Boxed box)](h: Cell[A] trn): String box =>\n"
    "    let x = (consume h).item\n"
    "    x.get()\n",
    7, "receiver type is not a subtype of target type");
  ASSERT_TRUE(first_error_frame_has(
    "this would be possible if the arguments and return value were all "
    "sendable"));

  // Constraint equality accepts matching EXCEPT_ISO origins and distinguishes
  // EXCEPT_ISO from ALWAYS (val->A), VARIES (T^->A with A: Any #any), and
  // NEVER (T^->A with non-tuple A: Origin #any).
  COMPILE_AT("verify",
    "class G[X: Any #any*]\n"
    "  fun m[Y: X]() => None\n"
    "primitive P\n"
    "  fun f[T: Origin trn, T2: Origin trn, A: Any #any, B: Any box](\n"
    "    g: G[T^->(A, B)] box)\n"
    "  =>\n"
    "    g.m[T2^->(A, B)]()\n");

  REJECT_AT("expr",
    "class G[X: Any #any*]\n"
    "  fun m[Y: X]() => None\n"
    "primitive P\n"
    "  fun f[T: Origin trn, A: Any #any, B: Any box](\n"
    "    g: G[T^->(A, B)] box)\n"
    "  =>\n"
    "    g.m[(val->A, val->B)]()\n",
    7, "type argument is outside its constraint");

  REJECT_AT("expr",
    "class G[X: Any #any*]\n"
    "  fun m[Y: X]() => None\n"
    "primitive P\n"
    "  fun f[T: Origin trn, A: Any #any, B: Any box](\n"
    "    g: G[T^->(A, B)] box)\n"
    "  =>\n"
    "    g.m[(T^->A, val->B)]()\n",
    7, "type argument is outside its constraint");

  REJECT_AT("expr",
    "class G[X: Any #any*]\n"
    "  fun m[Y: X]() => None\n"
    "primitive P\n"
    "  fun f[T: Origin trn, A: Origin #any, B: Any box](\n"
    "    g: G[T^->(A, B)] box)\n"
    "  =>\n"
    "    g.m[(T^->A, val->B)]()\n",
    7, "type argument is outside its constraint");

  // Negative control: when B can be sendable (B: Any #any), downgrade is
  // VARIES (not EXCEPT_ISO), so recover consume x end still fails.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](h: Two[A, B] trn): box->A =>\n"
    "    let x = (consume h).pair._1\n"
    "    recover consume x end\n",
    4, "function body isn't the result type");
}

TEST_F(ViewpointDowngradeTest, CompatTypeOnSpineAliasAndUnsplitArrows)
{
  COMPILE_AT("expr",
    "interface I1\n"
    "interface I2\n"
    "interface IBox[X]\n"
    "type RecU is (I2 ref | IBox[RecU] val)\n"
    "type Id[X: Any #any] is X\n"
    "type Id2[X: Any #any] is X\n"
    "primitive P\n"
    "  fun f[T: Origin trn, U: Origin trn, B: Any box, C: Any #any,\n"
    "    R: Origin #read, D: Origin tag,\n"
    "    B1: Any #any, B2: Any #any, B3: Any #any, B4: Any #any,\n"
    "    B5: Any #any](\n"
    "    p_any: T^->(C, B), id_c: Id[C], id2_c: Id2[C],\n"
    "    trn_r: U->R, id_r: Id[R], non_var: val->D,\n"
    "    p1: T^->(Origin ref, B1), p2: T^->(Origin ref, B2),\n"
    "    p3: T^->(Origin ref, B3), p4: T^->(Origin ref, B4),\n"
    "    p5: T^->(Origin ref, B5),\n"
    "    u_rec: (I1 iso | RecU), u_left: (I1 ref | I2 val),\n"
    "    o_iso: Origin iso, o_trn: Origin trn, o_box: Origin box,\n"
    "    o_tag: Origin tag)\n"
    "  =>\n"
    "    None\n");

  ast_t* o_iso = type_of("o_iso");
  ast_t* o_trn = type_of("o_trn");
  ast_t* o_box = type_of("o_box");
  ast_t* o_tag = type_of("o_tag");
  ast_t* non_var = type_of("non_var");
  ASSERT_EQ(TK_ARROW, ast_id(non_var));
  ASSERT_FALSE(viewpoint_varies(non_var, &opt));

  // Two distinct spine-alias arrows T^->Id[C] and T^->Id2[C] neither split in
  // viewpoint_reifypair nor satisfy type_same_tree, so compatibility requires
  // unfolding both spine aliases.
  ast_t* plain_arrow = ast_child(type_of("p_any"));
  ast_t* alias_arrow = ast_dup(plain_arrow);
  ast_t* right = ast_childidx(alias_arrow, 1);
  ast_replace(&right, ast_dup(type_of("id_c")));
  ast_t* alias2_arrow = ast_dup(plain_arrow);
  ast_t* right2 = ast_childidx(alias2_arrow, 1);
  ast_replace(&right2, ast_dup(type_of("id2_c")));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_EXCEPT_ISO,
    viewpoint_arrow_downgrade(alias_arrow, &opt));
  ASSERT_EQ((void*)NULL, viewpoint_reifyarrow(alias_arrow, &opt));
  ASSERT_EQ((void*)NULL, viewpoint_reifyarrow(alias2_arrow, &opt));
  ASSERT_TRUE(is_compat_type(alias_arrow, alias_arrow, true, &opt));
  ASSERT_FALSE(is_compat_type(alias_arrow, alias_arrow, false, &opt));
  ASSERT_TRUE(is_compat_type(alias_arrow, alias2_arrow, true, &opt));
  ASSERT_FALSE(is_compat_type(alias_arrow, alias2_arrow, false, &opt));
  ASSERT_FALSE(is_compat_type(alias_arrow, o_iso, true, &opt));
  ASSERT_FALSE(is_compat_type(alias_arrow, o_tag, false, &opt));
  ASSERT_TRUE(is_compat_type(non_var, alias_arrow, true, &opt));
  ASSERT_FALSE(is_compat_type(non_var, alias_arrow, false, &opt));

  ast_t* alias_aliased = alias(alias_arrow, &opt);
  ast_t* alias2_aliased = alias(alias2_arrow, &opt);
  ASSERT_NE((void*)NULL, alias_aliased);
  ASSERT_NE((void*)NULL, alias2_aliased);
  ASSERT_TRUE(is_compat_type(alias_aliased, alias_aliased, true, &opt));
  ASSERT_TRUE(is_compat_type(alias_aliased, alias_aliased, false, &opt));
  ASSERT_TRUE(is_compat_type(alias_aliased, alias2_aliased, true, &opt));
  ASSERT_TRUE(is_compat_type(alias_aliased, alias2_aliased, false, &opt));
  ASSERT_TRUE(is_compat_type(alias_aliased, o_tag, false, &opt));
  ASSERT_FALSE(is_compat_type(alias_aliased, o_iso, true, &opt));
  ASSERT_TRUE(is_compat_type(non_var, alias_aliased, false, &opt));
  ASSERT_TRUE(is_compat_type(non_var, alias_aliased, true, &opt));

  ast_free_unattached(alias2_aliased);
  ast_free_unattached(alias_aliased);
  ast_free_unattached(alias2_arrow);
  ast_free_unattached(alias_arrow);

  // A recorded-steps spine-alias arrow reduces to its modified target rather
  // than keeping an outer ref-> arrow.
  ast_t* rec_arrow = ast_from(type_of("id_c"), TK_ARROW);
  ast_add(rec_arrow, ast_dup(type_of("id_c")));
  ast_add(rec_arrow, ast_from(rec_arrow, TK_REF));
  ast_setflag(rec_arrow, AST_FLAG_RECORDED_STEPS);
  ASSERT_TRUE(arrow_mods_append(rec_arrow, CAP_EPH_ALIAS, rec_arrow));
  ast_t* unfolded_rec = viewpoint_unfold_spine_aliases(rec_arrow, &opt);
  ASSERT_NE((void*)NULL, unfolded_rec);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(unfolded_rec));
  ASSERT_EQ(TK_ALIASED, type_eph(unfolded_rec));
  ast_free_unattached(unfolded_rec);
  ast_free_unattached(rec_arrow);

  // Deferred TK_UNIONTYPE arrow (T^->(I1 iso | RecU))! opens in
  // is_compat_type (`I1 iso !~ I2 val`).
  ast_t* union_arrow = ast_dup(plain_arrow);
  ast_t* u_right = ast_childidx(union_arrow, 1);
  ast_replace(&u_right, ast_dup(type_of("u_rec")));
  ast_t* union_aliased = alias(union_arrow, &opt);
  ASSERT_NE((void*)NULL, union_aliased);
  ASSERT_FALSE(is_compat_type(union_aliased, union_aliased, false, &opt));
  ASSERT_FALSE(is_compat_type(union_arrow, union_arrow, true, &opt));
  ast_free_unattached(union_aliased);
  ast_free_unattached(union_arrow);

  // Spine-alias nominal check: U->Id[R] (U: Origin trn, R: Origin #read)
  // unfolds to U->R so R splits before comparing with Origin box / Origin trn
  // (without unfolding, viewpoint_lower_in yields ephemeral Origin trn^).
  ast_t* alias_read = ast_dup(type_of("trn_r"));
  ast_t* r_right = ast_childidx(alias_read, 1);
  ast_replace(&r_right, ast_dup(type_of("id_r")));
  ASSERT_EQ((void*)NULL, viewpoint_reifyarrow(alias_read, &opt));
  ASSERT_TRUE(is_compat_type(alias_read, o_box, false, &opt));
  ASSERT_FALSE(is_compat_type(alias_read, o_trn, true, &opt));
  ast_free_unattached(alias_read);

  // viewpoint_split_cases_hold returns false without calling `fn` when there
  // is no VIEWPOINT_DOWNGRADE_VARIES arrow to split.
  auto always_true = [](ast_t*, ast_t*, const viewpoint_case_t*,
    void*) -> bool
  {
    return true;
  };
  ASSERT_FALSE(viewpoint_split_cases_hold(plain_arrow, NULL, always_true, NULL,
    &opt));
  ASSERT_FALSE(viewpoint_split_cases_hold(non_var, NULL, always_true, NULL,
    &opt));

  // Chain concrete VARIES arrows with no capsets or aliases so one stays
  // unsplit in is_compat_type (pinned below via viewpoint_split_cases_hold).
  auto make_arrow = [](ast_t* l, ast_t* r) -> ast_t*
  {
    ast_t* a = ast_from(l, TK_ARROW);
    ast_add(a, ast_dup(r));
    ast_add(a, ast_dup(l));
    return a;
  };
  ast_t* c45 = make_arrow(ast_child(type_of("p4")), ast_child(type_of("p5")));
  ast_t* c35 = make_arrow(ast_child(type_of("p3")), c45);
  ast_t* c25 = make_arrow(ast_child(type_of("p2")), c35);
  ast_t* chain = make_arrow(ast_child(type_of("p1")), c25);
  ast_free_unattached(c25);
  ast_free_unattached(c35);
  ast_free_unattached(c45);

  ASSERT_EQ((void*)NULL, viewpoint_reifyarrow(chain, &opt));
  ASSERT_EQ((void*)NULL, viewpoint_unfold_spine_aliases(chain, &opt));
  ASSERT_TRUE(viewpoint_varies(chain, &opt));

  auto stays_varying = [](ast_t* a, ast_t*, const viewpoint_case_t* vcase,
    void* env) -> bool
  {
    return viewpoint_varies_in(a, vcase, (pass_opt_t*)env);
  };
  ASSERT_TRUE(viewpoint_split_cases_hold(chain, NULL, stays_varying, &opt,
    &opt));

  // Bare chain has caps {trn^, val}: val !~ iso and val !~ trn, trn^ is
  // ephemeral, and self-compatibility holds only when allow_ephemeral is true.
  ASSERT_FALSE(is_compat_type(chain, o_iso, true, &opt));
  ASSERT_FALSE(is_compat_type(chain, o_trn, true, &opt));
  ASSERT_FALSE(is_compat_type(chain, o_box, false, &opt));
  ASSERT_TRUE(is_compat_type(chain, o_box, true, &opt));
  ASSERT_FALSE(is_compat_type(chain, o_tag, false, &opt));
  ASSERT_TRUE(is_compat_type(chain, chain, true, &opt));
  ASSERT_FALSE(is_compat_type(chain, chain, false, &opt));
  ASSERT_FALSE(is_compat_type(non_var, chain, false, &opt));
  ASSERT_TRUE(is_compat_type(non_var, chain, true, &opt));

  // Aliased (chain)! has caps {trn, val}: val !~ trn, while compatible with
  // box, tag, non-varying val->D, and itself under !allow_ephemeral.
  ast_t* aliased_chain = alias(chain, &opt);
  ASSERT_NE((void*)NULL, aliased_chain);
  ASSERT_EQ((void*)NULL, viewpoint_reifyarrow(aliased_chain, &opt));
  ASSERT_FALSE(is_compat_type(aliased_chain, o_iso, true, &opt));
  ASSERT_FALSE(is_compat_type(aliased_chain, o_trn, true, &opt));
  ASSERT_TRUE(is_compat_type(aliased_chain, o_box, false, &opt));
  ASSERT_TRUE(is_compat_type(aliased_chain, o_tag, false, &opt));
  ASSERT_TRUE(is_compat_type(aliased_chain, aliased_chain, true, &opt));
  ASSERT_TRUE(is_compat_type(aliased_chain, aliased_chain, false, &opt));
  ASSERT_TRUE(is_compat_type(non_var, aliased_chain, false, &opt));
  ASSERT_TRUE(is_compat_type(non_var, aliased_chain, true, &opt));
  ASSERT_FALSE(is_compat_type(chain, aliased_chain, true, &opt));
  ASSERT_FALSE(is_compat_type(aliased_chain, chain, true, &opt));

  // An unsplit arrow with a left-spine TK_UNIONTYPE `(I1 ref | I2 val)`
  // cannot take the single-member self-compatibility shortcut (`trn !~ val`).
  ast_t* left_union = make_arrow(type_of("u_left"), chain);
  ast_t* left_union_aliased = alias(left_union, &opt);
  ASSERT_NE((void*)NULL, left_union_aliased);
  ASSERT_EQ((void*)NULL, viewpoint_reifyarrow(left_union_aliased, &opt));
  ASSERT_TRUE(viewpoint_can_open(left_union_aliased));
  ASSERT_TRUE(viewpoint_split_cases_hold(left_union_aliased, NULL,
    stays_varying, &opt, &opt));
  ASSERT_FALSE(is_compat_type(left_union_aliased, left_union_aliased, false,
    &opt));
  ast_free_unattached(left_union_aliased);
  ast_free_unattached(left_union);

  ast_free_unattached(aliased_chain);
  ast_free_unattached(chain);
}

TEST_F(ViewpointDowngradeTest, IsectLeafBesideNonSendableSiblingStaysVaries)
{
  COMPILE_AT("expr",
    "interface I1\n"
    "interface I2\n"
    "type AliasUnion is (I1 iso | I1 ref)\n"
    "type AliasParam[A: Any #any] is A\n"
    "primitive P\n"
    "  fun mk[T: Origin trn, U: Origin #any, B: Any box](): None ? => error\n"
    "  fun mk[T: Origin trn, U: Origin #any, B: Any box]():\n"
    "    T^->((U->I1 ref & U->I2 ref), B)\n"
    "    iftype U <: (Origin iso | Origin ref) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[T: Origin trn, U: Origin #any, A: Any #any, B: Any box](\n"
    "    i1: I1 iso, au: AliasUnion, ap: AliasParam[A]): None ?\n"
    "  =>\n"
    "    iftype U <: (Origin iso | Origin ref) then\n"
    "      let x = mk[T, U, B]()?._1\n"
    "    end\n");

  ast_t* isect = type_of("x");
  ASSERT_EQ(TK_ISECTTYPE, ast_id(isect));
  ast_t* member = ast_child(isect);
  ASSERT_EQ(TK_ARROW, ast_id(member));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_VARIES,
    viewpoint_arrow_downgrade(member, &opt));

  // Replace the right side with concrete I1 iso while keeping the TK_ISECTTYPE
  // view_ctx leaf.
  ast_t* iso_member = ast_dup(member);

  if(!arrow_mods_empty(iso_member))
    ast_remove(arrow_mods(iso_member));

  ast_t* right = ast_childidx(iso_member, 1);
  ast_replace(&right, ast_dup(type_of("i1")));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_VARIES,
    viewpoint_arrow_downgrade(iso_member, &opt));

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  ASSERT_TRUE(viewpoint_possible_caps(iso_member, caps, ephs, &count, &opt));

  bool saw_val = false;
  bool saw_iso_eph = false;

  for(int i = 0; i < count; i++)
  {
    if((caps[i] == TK_VAL) && (ephs[i] == TK_NONE))
      saw_val = true;

    if((caps[i] == TK_ISO) && (ephs[i] == TK_EPHEMERAL))
      saw_iso_eph = true;
  }

  ASSERT_TRUE(saw_val);
  ASSERT_TRUE(saw_iso_eph);
  ast_free_unattached(iso_member);

  // Also test an arrow whose right side is itself a TK_ISECTTYPE leaf (absent
  // view_ctx leaf), an alias to a compound type (VARIES), and an alias to a
  // single type parameter (EXCEPT_ISO).
  ast_t* direct_isect = ast_dup(member);

  if(!arrow_mods_empty(direct_isect))
    ast_remove(arrow_mods(direct_isect));

  ast_t* ctx = ast_arrow_view_ctx(direct_isect);
  ASSERT_NE((void*)NULL, ctx);
  ast_t* leaf_slot = ast_child(ctx);
  ASSERT_EQ(TK_ISECTTYPE, ast_id(leaf_slot));
  ast_t* direct_right = ast_childidx(direct_isect, 1);
  ast_replace(&direct_right, ast_dup(leaf_slot));
  ast_replace(&leaf_slot, ast_from(ctx, TK_NONE));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_VARIES,
    viewpoint_arrow_downgrade(direct_isect, &opt));

  ast_t* alias_union = ast_dup(direct_isect);
  ast_t* alias_right = ast_childidx(alias_union, 1);
  ast_replace(&alias_right, ast_dup(type_of("au")));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_VARIES,
    viewpoint_arrow_downgrade(alias_union, &opt));
  ast_free_unattached(alias_union);

  ast_t* alias_param = ast_dup(direct_isect);
  ast_t* param_right = ast_childidx(alias_param, 1);
  ast_replace(&param_right, ast_dup(type_of("ap")));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_EXCEPT_ISO,
    viewpoint_arrow_downgrade(alias_param, &opt));
  ast_free_unattached(alias_param);
  ast_free_unattached(direct_isect);
}

TEST_F(ViewpointDowngradeTest, SendableMemberOfConstraintKeepsIsoInTupleMatch)
{
  // Where A is an IsoCls iso, the element is an IsoCls iso^, whatever is
  // beside it. The tuple cases have to cover only that and the RefCls.
  const char* const programs[] = {
    // The sibling is never sendable.
    "  fun f[A: (IsoCls iso | RefCls ref), B: Any box](h: Two[A, B] trn,\n"
    "    b: Bool): (IsoCls iso^ | RefCls val)\n"
    "  =>\n"
    "    match \\exhaustive\\ ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, true) => consume o\n"
    "    | (let o: IsoCls iso, false) => consume o\n"
    "    | (let v: RefCls val, _) => v\n"
    "    end\n",
    "  fun f[A: (IsoCls iso | RefCls ref), B: Any box](h: Two[A, B] iso,\n"
    "    b: Bool): (IsoCls iso^ | RefCls val)\n"
    "  =>\n"
    "    match \\exhaustive\\ ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, true) => consume o\n"
    "    | (let o: IsoCls iso, false) => consume o\n"
    "    | (let v: RefCls val, _) => v\n"
    "    end\n",
    // The sibling can be sendable, so the RefCls can be a trn^ or a val.
    "  fun f[A: (IsoCls iso | RefCls ref), B: Any #any](h: Two[A, B] trn,\n"
    "    b: Bool): (IsoCls iso^ | RefCls box)\n"
    "  =>\n"
    "    match \\exhaustive\\ ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, true) => consume o\n"
    "    | (let o: IsoCls iso, false) => consume o\n"
    "    | (let v: RefCls box, _) => v\n"
    "    end\n",
    // The sibling is the same type parameter.
    "  fun f[A: (IsoCls iso | RefCls ref)](h: Two[A, A] trn):\n"
    "    (IsoCls iso^ | RefCls val)\n"
    "  =>\n"
    "    match \\exhaustive\\ (consume h).pair\n"
    "    | (let o: IsoCls iso, let p: IsoCls iso) => consume o\n"
    "    | (let o: IsoCls iso, let p: RefCls val) => consume o\n"
    "    | (let v: RefCls val, _) => v\n"
    "    end\n",
    // Another viewpoint is between the origin and A.
    "  fun f[T: Origin trn, A: (IsoCls iso | RefCls ref), B: Any box](\n"
    "    m: Maker[T, A, B], b: Bool): (IsoCls iso^ | RefCls val)\n"
    "  =>\n"
    "    match \\exhaustive\\ (m.make()._1, b)\n"
    "    | (let o: IsoCls iso, true) => consume o\n"
    "    | (let o: IsoCls iso, false) => consume o\n"
    "    | (let v: RefCls val, _) => v\n"
    "    end\n",
    // The member is a type parameter, and a case names it.
    "  fun f[X: IsoCls iso, A: (X | RefCls ref), B: Any box](\n"
    "    h: Two[A, B] trn, b: Bool): (X^ | RefCls val)\n"
    "  =>\n"
    "    match \\exhaustive\\ ((consume h).pair._1, b)\n"
    "    | (let o: X, true) => consume o\n"
    "    | (let o: X, false) => consume o\n"
    "    | (let v: RefCls val, _) => v\n"
    "    end\n",
    // The constraint is another type parameter.
    "  fun f[Y: (IsoCls iso | RefCls ref), A: Y, B: Any box](\n"
    "    h: Two[A, B] trn, b: Bool): (IsoCls iso^ | RefCls val)\n"
    "  =>\n"
    "    match \\exhaustive\\ ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, true) => consume o\n"
    "    | (let o: IsoCls iso, false) => consume o\n"
    "    | (let v: RefCls val, _) => v\n"
    "    end\n",
    // An alias has the member.
    "  fun f[A: (Members | Origin ref), B: Any box](h: Two[A, B] trn,\n"
    "    b: Bool): (IsoCls iso^ | RefCls val | Origin val)\n"
    "  =>\n"
    "    match \\exhaustive\\ ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, true) => consume o\n"
    "    | (let o: IsoCls iso, false) => consume o\n"
    "    | (let v: RefCls val, _) => v\n"
    "    | (let v: Origin val, _) => v\n"
    "    end\n",
    // The member is an intersection.
    "  fun f[A: ((T1 iso & T2 iso) | RefCls ref), B: Any box](\n"
    "    h: Two[A, B] trn, b: Bool): ((T1 iso^ & T2 iso^) | RefCls val)\n"
    "  =>\n"
    "    match \\exhaustive\\ ((consume h).pair._1, b)\n"
    "    | (let o: (T1 iso & T2 iso), true) => consume o\n"
    "    | (let o: (T1 iso & T2 iso), false) => consume o\n"
    "    | (let v: RefCls val, _) => v\n"
    "    end\n"
  };

  const std::string classes =
    "class IsoCls\n"
    "class RefCls\n"
    "trait T1\n"
    "trait T2\n"
    "type Members is (IsoCls iso | RefCls ref)\n"
    "interface Maker[T: Origin trn, A: (IsoCls iso | RefCls ref), B: Any box]\n"
    "  fun make(): T^->(trn->A, B)\n"
    "primitive P\n";

  for(const char* program : programs)
  {
    SCOPED_TRACE(program);
    COMPILE_AT("verify", (classes + program).c_str());
  }

  // Each kind of type argument reaches code generation.
  COMPILE_AT("ir", (classes + programs[0] +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[IsoCls iso, Origin box](recover Two[IsoCls iso, Origin box](\n"
    "      recover IsoCls end, Origin) end, true)\n"
    "    P.f[RefCls ref, Origin box](recover Two[RefCls ref, Origin box](\n"
    "      RefCls, Origin) end, true)\n"
    "    P.f[(IsoCls iso | RefCls ref), Origin box](\n"
    "      recover Two[(IsoCls iso | RefCls ref), Origin box](\n"
    "        RefCls, Origin) end, true)\n").c_str());
}

TEST_F(ViewpointDowngradeTest, NonSendableMemberOfConstraintStillDowngrades)
{
  const char* const differentiates =
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone";

  // The RefCls beside a box is a val.
  REJECT_AT("expr",
    "class IsoCls\n"
    "class RefCls\n"
    "primitive P\n"
    "  fun f[A: (IsoCls iso | RefCls ref), B: Any box](h: Two[A, B] trn,\n"
    "    b: Bool): (IsoCls iso^ | RefCls iso^ | None)\n"
    "  =>\n"
    "    match ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, _) => consume o\n"
    "    | (let v: RefCls iso, _) => consume v\n"
    "    end\n",
    9, differentiates);

  // An IsoCls ref fits the I1 ref, and then the element is an IsoCls val.
  REJECT_AT("expr",
    "trait I1\n"
    "class IsoCls is I1\n"
    "primitive P\n"
    "  fun f[A: (IsoCls iso | I1 ref), B: Any box](h: Two[A, B] trn,\n"
    "    b: Bool): (IsoCls iso^ | None)\n"
    "  =>\n"
    "    match ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, _) => consume o\n"
    "    end\n",
    8, differentiates);

  // A #send can be an iso, but also a val or a tag.
  REJECT_AT("expr",
    "class IsoCls\n"
    "class RefCls\n"
    "primitive P\n"
    "  fun f[A: (IsoCls #send | RefCls ref), B: Any box](h: Two[A, B] trn,\n"
    "    b: Bool): (IsoCls iso^ | None)\n"
    "  =>\n"
    "    match ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, _) => consume o\n"
    "    end\n",
    8, differentiates);

  // An Any ref can be a tuple of two, and then both are val.
  DO(expect_errors_at(with_pair(
    "primitive P\n"
    "  fun f[A: (Any ref | None)](x: Cell[A] iso, b: Bool): Any tag =>\n"
    "    match \\exhaustive\\ ((consume x).item, b)\n"
    "    | (None, _) => None\n"
    "    | (let v: Any iso, _) => consume v\n"
    "    end\n").c_str(), "expr",
    {{pair_lines + 5, differentiates},
    {pair_lines + 3, "match marked \\exhaustive\\ is not exhaustive"}}));
}

TEST_F(ViewpointDowngradeTest, TupleMatchWithoutCaseForNonSendableMember)
{
  REJECT_AT("expr",
    "class IsoCls\n"
    "class RefCls\n"
    "primitive P\n"
    "  fun f[A: (IsoCls iso | RefCls ref), B: Any box](h: Two[A, B] trn,\n"
    "    b: Bool): (IsoCls iso^ | None)\n"
    "  =>\n"
    "    match \\exhaustive\\ ((consume h).pair._1, b)\n"
    "    | (let o: IsoCls iso, _) => consume o\n"
    "    end\n",
    7, "match marked \\exhaustive\\ is not exhaustive");
}

// C1's touch needs a ref, and C2's needs a box. Beside an element that isn't
// sendable, a C1 iso read through a consumed iso or trn is an iso^, and a C2
// ref is a val.
static const char* const receivers_src =
  "interface Touch\n"
  "  fun ref touch()\n"
  "interface Named\n"
  "  fun box name()\n"
  "class C1\n"
  "  fun ref touch() => None\n"
  "  fun box name() => None\n"
  "  fun ref me(): C1 ref => this\n"
  "  fun ref take(s: C2 box) => None\n"
  "class C2\n"
  "  fun box touch() => None\n"
  "  fun box name() => None\n"
  "  fun box me(): C2 box => this\n"
  "  fun box take(s: C2 box) => None\n"
  "type IsoOrRef is (C1 iso | C2 ref)\n"
  "type ValOrTag is (C1 val | C1 tag)\n"
  "type NotRef is (ValOrTag | C1 iso | C2 box)\n"
  "primitive P\n";

// The line of `receivers_src` that comes before a test's own first line.
static const size_t receivers_lines = 18;

static const char* const receiver_error =
  "receiver type is not a subtype of target type";

static std::string with_receivers(const char* src)
{
  return std::string(receivers_src) + src;
}

// A method with `call` on its second line. `call` reads an element of type `A`
// from a consumed `origin`.
static std::string call_on_element(const char* constraint,
  const char* neighbor, const char* origin, const char* call)
{
  return with_receivers("  fun f[A: ") + constraint + ", B: " + neighbor +
    "](h: Two[A, B] " + origin + ", s: C2 box) =>\n    " + call + "\n";
}

// With `Any #any`, the neighbor can be sendable. A C2 ref is then an iso^ or a
// trn^ instead of a val.
static const char* const neighbors[] = {"Any box", "Any #any"};

static const char* const calls[] =
{
  "(consume h).pair._1.touch()",
  "let x = (consume h).pair._1; x.touch()",
  "let x = (consume h).pair._1; (consume x).touch()",
  "(consume h).pair._1.>touch()",
  "(consume h).pair._1~touch()"
};

// A source for each neighbor, each origin, and each of the first `call_count`
// calls.
static std::vector<std::string> calls_on_element(const char* constraint,
  size_t call_count)
{
  std::vector<std::string> sources;

  for(const char* neighbor : neighbors)
  {
    for(const char* origin : {"trn", "iso"})
    {
      for(size_t i = 0; i < call_count; i++)
        sources.push_back(
          call_on_element(constraint, neighbor, origin, calls[i]));
    }
  }

  return sources;
}

TEST_F(ViewpointDowngradeTest, ReceiverInEachFormOfCall)
{
  size_t call_count = sizeof(calls) / sizeof(calls[0]);

  for(const std::string& src : calls_on_element("(C1 iso | C2 ref)",
    call_count))
  {
    SCOPED_TRACE(src.substr(strlen(receivers_src)));
    COMPILE_AT("verify", src.c_str());
  }

  for(const std::string& src : calls_on_element("(C1 iso | C1 ref)",
    call_count))
  {
    SCOPED_TRACE(src.substr(strlen(receivers_src)));
    REJECT_AT("expr", src.c_str(), receivers_lines + 2, receiver_error);
  }
}

TEST_F(ViewpointDowngradeTest, ReceiverFitsEachMemberOfItsConstraint)
{
  const char* constraints[] =
  {
    "(C1 iso | C2 ref)",
    "(C2 ref | C1 iso)",
    "(C1 iso | (C2 ref | C2 val))",
    "IsoOrRef",
    "(IsoOrRef | C2 val)",
    "((Touch iso & Named iso) | C2 ref)",
    "((C1 iso | C2 ref) & Named #any)",
    "(Named #any & (C1 iso | C2 ref))",
    "((C1 iso | C2 ref) & (C2 ref | C1 iso | C1 val))",
    "(IsoOrRef & Named #any)",
    "((C1 #send | C2 ref) & (Named iso | Named ref))",
    "((C2 #share | C1 iso) & (Named val | Named iso))",
    // No type argument can be a C1 val or a C1 tag.
    "((C1 #share | C2 ref | C1 iso) & (Named iso | Named ref))"
  };

  for(const char* constraint : constraints)
  {
    for(const std::string& src : calls_on_element(constraint, 2))
    {
      SCOPED_TRACE(src.substr(strlen(receivers_src)));
      COMPILE_AT("expr", src.c_str());
    }
  }
}

TEST_F(ViewpointDowngradeTest, ReceiverThatOneMemberMakesAVal)
{
  // Each of these allows a C1 that is a val through the viewpoint, and its
  // touch needs a ref.
  const char* constraints[] =
  {
    "C1 ref",
    "C1 #any",
    "(C1 ref | C2 ref)",
    "(C2 ref | C1 ref)",
    "(C1 iso | C1 ref)",
    "(C1 iso | (C2 ref | C1 ref))",
    "(IsoOrRef | C1 ref)",
    "((Touch ref & Named ref) | C2 ref)",
    "((C1 iso | C1 ref) & Named #any)",
    "(Named #any & (C1 ref | C2 ref))",
    "((C1 #share | C2 ref | C1 ref) & (Named iso | Named ref))",
    // The C1 can be a val before the viewpoint.
    "(C1 #send | C2 ref)",
    "((C1 #send | C2 ref) & (Named val | Named ref))"
  };

  for(const char* constraint : constraints)
  {
    for(const std::string& src : calls_on_element(constraint, 2))
    {
      SCOPED_TRACE(src.substr(strlen(receivers_src)));
      REJECT_AT("expr", src.c_str(), receivers_lines + 2, receiver_error);
    }
  }
}

// An alias of the C1 iso can only call a method with a ref receiver if nothing
// that isn't sendable goes in or comes out.
TEST_F(ViewpointDowngradeTest, ReceiverOfAMemberThatHasToBeRecovered)
{
  const char* accepted[] =
  {
    "let x = (consume h).pair._1; let y = (consume x).me()",
    "let x = (consume h).pair._1; (consume x).take(s)",
    "let x = (consume h).pair._1; x.take(recover C2 end)"
  };

  for(const char* call : accepted)
  {
    SCOPED_TRACE(call);
    COMPILE_AT("verify",
      call_on_element("(C1 iso | C2 ref)", "Any box", "trn", call).c_str());
  }

  const char* rejected[] =
  {
    "let x = (consume h).pair._1; let y: (C1 box | C2 box) = x.me()",
    "let x = (consume h).pair._1; x.take(s)"
  };

  for(const char* call : rejected)
  {
    SCOPED_TRACE(call);
    REJECT_AT("expr",
      call_on_element("(C1 iso | C2 ref)", "Any box", "trn", call).c_str(),
      receivers_lines + 2, receiver_error);
  }
}

TEST_F(ViewpointDowngradeTest, ReceiverInOtherPlacesOfATuple)
{
  // `@` is the capability of the C1 in the constraint.
  const char* programs[] =
  {
    // Beside an element of the same type.
    "  fun f[A: (C1 @ | C2 ref)](h: Two[A, A] trn) =>\n"
    "    (consume h).pair._1.touch()\n",
    "  fun f[A: (C1 @ | C2 ref), B: Any box](h: Two[B, A] trn) =>\n"
    "    (consume h).pair._2.touch()\n"
  };

  for(const char* program : programs)
  {
    SCOPED_TRACE(program);
    std::string src = with_receivers(program);
    COMPILE_AT("verify", with_cap(src, "iso").c_str());
    REJECT_AT("expr", with_cap(src, "ref").c_str(), receivers_lines + 2,
      receiver_error);
  }
}

TEST_F(ViewpointDowngradeTest, ReceiverWhoseConstraintHasATypeParameter)
{
  // `@` is the capability of the C1 in the constraint.
  const char* programs[] =
  {
    "  fun f[X: (C1 @ | C2 ref), A: X, B: Any box](h: Two[A, B] trn) =>\n"
    "    (consume h).pair._1.touch()\n",
    "  fun f[X: C1 @, A: (X | C2 ref), B: Any box](h: Two[A, B] trn) =>\n"
    "    (consume h).pair._1.touch()\n"
  };

  for(const char* program : programs)
  {
    SCOPED_TRACE(program);
    std::string src = with_receivers(program);
    COMPILE_AT("verify", with_cap(src, "iso").c_str());
    REJECT_AT("expr", with_cap(src, "ref").c_str(), receivers_lines + 2,
      receiver_error);
  }
}

// In each constraint, the left side of the intersection has a member that no
// type argument can be. That member must not make ponyc reject the call.
TEST_F(ViewpointDowngradeTest, ReceiverWhoseConstraintHasAnImpossibleMember)
{
  const char* constraints[] =
  {
    "((ValOrTag | C1 box | C2 #read) & (C1 iso | C2 ref | C2 box))",
    "(((IsoOrRef | ValOrTag) | C1 box) & (C2 box | IsoOrRef))",
    "((NotRef | C1 box) & (C1 iso | C2 box))",
    "(((NotRef & Named #any) | C1 box) & (C1 iso | C2 box))",
    "((Named #share | C1 iso | C2 box | C1 box) & (C1 iso | C2 box))",
    "((((C3 #share | C4 #share) & Named #any) | C1 iso | C2 box) &"
      " (Named iso | Named box))"
  };

  for(const char* constraint : constraints)
  {
    SCOPED_TRACE(constraint);
    std::string src = with_receivers("  fun f[A: ") + constraint +
      "](x: A) => x.touch()\n"
      "  fun g[A: " + constraint + "](h: Two[A, C2 ref] ref) =>\n"
      "    h.pair._1.touch()\n"
      "  fun k[A: " + constraint + "](h: Two[A, C2 val] trn) =>\n"
      "    (consume h).pair._1.touch()\n"
      "class C3\n"
      "  fun tag touch() => None\n"
      "  fun box name() => None\n"
      "class C4\n"
      "  fun tag touch() => None\n"
      "  fun box name() => None\n";
    COMPILE_AT("expr", src.c_str());
  }
}

// The receiver is a T^->(trn->A) or a T^->(box->A).
TEST_F(ViewpointDowngradeTest, ReceiverThroughTwoViewpoints)
{
  auto src = [](const char* inner, const char* c1)
  {
    std::string bounds = std::string("[T: Origin trn, A: (C1 ") + c1 +
      " | C2 ref), B: Any box]";
    return with_receivers("") + "interface Maker" + bounds + "\n"
      "  fun make(): T^->(" + inner + "->A, B)\n"
      "primitive Q\n"
      "  fun f" + bounds + "(m: Maker[T, A, B]) =>\n"
      "    m.make()._1.touch()\n";
  };

  COMPILE_AT("verify", src("trn", "iso").c_str());
  REJECT_AT("expr", src("trn", "ref").c_str(), receivers_lines + 5,
    receiver_error);

  // A C1 iso is a tag through the box->.
  REJECT_AT("expr", src("box", "iso").c_str(), receivers_lines + 5,
    receiver_error);
}

TEST_F(ViewpointDowngradeTest, ReceiverOfEachMemberReachesCodegen)
{
  for(const char* call : calls)
  {
    SCOPED_TRACE(call);
    std::string src = call_on_element("(C1 iso | C2 ref)", "Any box", "trn",
      call) +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[C1 iso, C2 box](recover Two[C1 iso, C2 box](C1, C2) end, C2)\n"
      "    P.f[C2 ref, C2 box](recover Two[C2 ref, C2 box](C2, C2) end, C2)\n"
      "    P.f[(C1 iso | C2 ref), C2 box](\n"
      "      recover Two[(C1 iso | C2 ref), C2 box](C2, C2) end, C2)\n";

    COMPILE_AT("ir", src.c_str());
  }
}

TEST_F(ViewpointDowngradeTest, BoundMemberInPlaceOfTypeParameter)
{
  COMPILE_AT("expr",
    "class IsoCls\n"
    "class RefCls\n"
    "interface I1\n"
    "interface I2\n"
    "primitive P\n"
    "  fun f[A: (IsoCls iso | RefCls ref), B: Any box](h: Two[A, B] trn,\n"
    "    i: IsoCls iso, r: RefCls ref, u: (IsoCls iso | RefCls ref),\n"
    "    both: (I1 ref & I2 ref))\n"
    "  =>\n"
    "    let x = (consume h).pair._1\n");

  ast_t* arrow = ast_dup(type_of("x"));
  ASSERT_EQ(TK_ARROW, ast_id(arrow));

  if(!arrow_mods_empty(arrow))
    ast_remove(arrow_mods(arrow));

  // A sendable member doesn't downgrade.
  ast_t* iso_view = viewpoint_view_as(arrow, type_of("i"), &opt);
  ASSERT_EQ(TK_NOMINAL, ast_id(iso_view));
  ASSERT_EQ(TK_ISO, type_cap(iso_view));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(iso_view));
  ast_free_unattached(iso_view);

  // One that isn't sendable does, beside a box.
  ast_t* ref_view = viewpoint_view_as(arrow, type_of("r"), &opt);
  ASSERT_EQ(TK_NOMINAL, ast_id(ref_view));
  ASSERT_EQ(TK_VAL, type_cap(ref_view));
  ast_free_unattached(ref_view);

  // Each member of a union is seen on its own.
  ast_t* union_view = viewpoint_view_as(arrow, type_of("u"), &opt);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(union_view));
  ASSERT_EQ((size_t)2, ast_childcount(union_view));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(union_view)));
  ASSERT_EQ(TK_ISO, type_cap(ast_child(union_view)));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(ast_child(union_view)));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_childidx(union_view, 1)));
  ASSERT_EQ(TK_VAL, type_cap(ast_childidx(union_view, 1)));
  ast_free_unattached(union_view);

  // With an intersection as the leaf, another member can downgrade a sendable
  // one.
  ast_t* ctx = ast_arrow_view_ctx(arrow);
  ASSERT_NE((void*)NULL, ctx);
  ast_t* leaf = ast_child(ctx);
  ast_replace(&leaf, ast_dup(type_of("both")));
  ast_t* member_view = viewpoint_view_as(arrow, type_of("i"), &opt);
  ASSERT_EQ(TK_NOMINAL, ast_id(member_view));
  ASSERT_EQ(TK_VAL, type_cap(member_view));
  ast_free_unattached(member_view);
  ast_free_unattached(arrow);
}

TEST_F(ViewpointDowngradeTest, IntersectionCaptureOfMemberOfConstraint)
{
  const std::string traits =
    "trait T1\n"
    "trait T2\n"
    "class Both is (T1 & T2)\n"
    "class OnlyT2 is T2\n"
    "class RefCls\n"
    "type Isos is (T1 iso & T2 iso)\n"
    "primitive P\n";

  const std::string method =
    ", B: Any box](h: Two[A, B] trn): (T1 iso^ | None) =>\n"
    "    match (consume h).pair._1\n"
    "    | let o: (T1 iso & T2 iso) => consume o\n"
    "    end\n";

  // Only the iso member fits the pattern.
  for(const char* params : {
    "A: ((T1 iso & T2 iso) | RefCls ref)",
    "A: (Isos | RefCls ref)",
    "X: T1 iso, A: ((X & T2 iso) | RefCls ref)",
    "A: ((T1 iso | OnlyT2 ref) & T2 #any)"})
  {
    SCOPED_TRACE(params);
    COMPILE_AT("verify", (traits + "  fun f[" + params + method).c_str());
  }

  // Another type argument fits it too, except for its capability: a ref is a
  // val here.
  for(const char* params : {
    "A: ((T1 iso & T2 iso) | Both ref)",
    "A: ((T1 iso & T2 iso) | (T1 ref & T2 ref))",
    "A: ((T1 iso & T2 iso) | T1 ref)",
    "A: ((T1 iso | Both ref) & T2 #any)",
    "X: T1 #any, A: ((X & T2 #any) | RefCls ref)"})
  {
    SCOPED_TRACE(params);
    REJECT_AT("expr", (traits + "  fun f[" + params + method).c_str(),
      10, "this capture violates capabilities, because the match would need to "
      "differentiate by capability at runtime instead of matching on type "
      "alone");
    ASSERT_TRUE(first_error_frame_has("isn't a subcap of iso^"));
  }

  REJECT_AT("expr", (traits + "  fun f[A: (Origin iso | RefCls ref)" +
    method).c_str(), 10, "this pattern can never match");
}

// Two types that have the same first element beside B and beside a view of B. A
// view through a box, a trn or a ref is sendable exactly where B is. A view
// through a val always is.
TEST_F(ViewpointDowngradeTest, SiblingThroughAViewThatKeepsItNonSendable)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](a: Two[A, B] iso,\n"
    "    b: Two[A, @->B] iso)\n"
    "  =>\n"
    "    var r = (consume b).pair._1\n"
    "    r = (consume a).pair._1\n"
    "  fun g[A: Any #any, B: Any #any](a: Two[A, B] iso,\n"
    "    b: Two[A, @->B] iso)\n"
    "  =>\n"
    "    var r = (consume a).pair._1\n"
    "    r = (consume b).pair._1\n";

  for(const char* cap : {"box", "ref", "box->box"})
  {
    SCOPED_TRACE(cap);
    COMPILE_AT("verify", with_cap(src, cap).c_str());
  }

  REJECT_AT("expr",
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](a: Two[A, B] iso,\n"
    "    b: Two[A, val->B] iso)\n"
    "  =>\n"
    "    var r = (consume b).pair._1\n"
    "    r = (consume a).pair._1\n",
    6, "right side must be a subtype of left side");

  // A trn type parameter as the left side.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[V: Origin trn, A: Any #any, B: Any #any](a: Two[A, B] iso,\n"
    "    b: Two[A, V->B] iso)\n"
    "  =>\n"
    "    var r = (consume b).pair._1\n"
    "    r = (consume a).pair._1\n");

  // The leaf is the view here, and B is beside it.
  COMPILE_AT("verify",
    "primitive P\n"
    "  fun f[B: Any ref](a: Two[box->B, B] iso): val->B =>\n"
    "    (consume a).pair._1\n");
}

// A B whose constraint is A has A's capability where the constraint is a class,
// so both elements are sendable or neither is. A union with members of two
// capabilities meets a constraint that is an interface or a trait, so there A
// can be non-sendable where B is sendable.
TEST_F(ViewpointDowngradeTest, SiblingWhoseConstraintIsTheLeaf)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: @ #read, B: A](h: Two[A, B] iso): @ val =>\n"
    "    let x = (consume h).pair._1\n"
    "    let y = x\n"
    "    y\n";

  COMPILE_AT("verify", with_cap(std::string("class K\n") + src, "K").c_str());

  for(const char* kind : {"interface", "trait"})
  {
    SCOPED_TRACE(kind);
    REJECT_AT("expr",
      with_cap(std::string(kind) + " K\n" + src, "K").c_str(), 6,
      "function body isn't the result type");
  }
}

// U^->X is two String val, which are sendable, where U is a trn and X is two
// String ref. So U^->X isn't always non-sendable, and a generic use of it
// beside another element gives what the written type gives.
TEST_F(ViewpointDowngradeTest, ViewThroughATrnOfATypeArgumentThatIsAPair)
{
  const char* defs =
    "primitive P\n"
    "  fun written[T: Origin iso, U: Origin trn]():\n"
    "    T^->(Origin ref, U^->(Origin ref, Origin ref)) ? => error\n"
    "  fun generic[T: Origin iso, U: Origin trn, X: Any ref]():\n"
    "    T^->(Origin ref, U^->X) ? => error\n"
    "  fun in_union[T: Origin iso, U: Origin trn, X: Any ref]():\n"
    "    T^->(Origin ref, (U^->X | None)) ? => error\n"
    "  fun pair[T: Origin iso, X: Any ref]():\n"
    "    T^->(Origin ref, X) ? => error\n"
    "  fun f() ? =>\n"
    "    let x: Origin iso = ";

  for(const char* call : {
    "written[Origin iso, Origin trn]()?._1\n",
    "generic[Origin iso, Origin trn, (Origin ref, Origin ref)]()?._1\n",
    "in_union[Origin iso, Origin trn, (Origin ref, Origin ref)]()?._1\n"})
  {
    SCOPED_TRACE(call);
    COMPILE_AT("verify", (std::string(defs) + call).c_str());
  }

  // One trn^ beside the element, or a pair of ref, makes it a val.
  for(const char* call : {
    "generic[Origin iso, Origin trn, Origin ref]()?._1\n",
    "in_union[Origin iso, Origin trn, Origin ref]()?._1\n",
    "pair[Origin iso, (Origin ref, Origin ref)]()?._1\n"})
  {
    SCOPED_TRACE(call);
    REJECT_AT("expr", (std::string(defs) + call).c_str(), 11,
      "right side must be a subtype of left side");
  }

  // The body can't take the element for a val, which would let a caller turn a
  // shared Origin val into an iso.
  REJECT_AT("expr",
    "primitive P\n"
    "  fun forge[T: Origin iso, U: Origin trn, X: Any ref](o: Origin val):\n"
    "    T^->(Origin ref, (U^->X | None))\n"
    "  =>\n"
    "    (o, None)\n",
    5, "function body isn't the result type");
}

// What a member of each capability is through each origin.
static std::string view_cap(const std::string& origin,
  const std::string& member)
{
  static const std::map<std::string, std::vector<std::string>> table = {
    // iso, trn, ref, val, box, tag, iso^, trn^
    {"iso^", {"iso^", "iso^", "iso^", "val", "val", "tag", "iso^", "iso^"}},
    {"iso", {"iso", "iso", "iso", "val", "tag", "tag", "iso^", "iso"}},
    {"trn^", {"iso^", "trn^", "trn^", "val", "val", "tag", "iso^", "trn^"}},
    {"trn", {"iso", "trn", "trn", "val", "box", "tag", "iso^", "trn"}},
    {"ref", {"iso", "trn", "ref", "val", "box", "tag", "iso^", "trn^"}},
    {"val", {"val", "val", "val", "val", "val", "tag", "val", "val"}},
    {"box", {"tag", "box", "box", "val", "box", "tag", "tag", "box"}}};
  static const std::vector<std::string> members =
    {"iso", "trn", "ref", "val", "box", "tag", "iso^", "trn^"};

  size_t i = std::find(members.begin(), members.end(), member) -
    members.begin();
  return table.at(origin).at(i);
}

static bool cap_is_non_sendable(const std::string& cap)
{
  return (cap == "ref") || (cap == "trn") || (cap == "trn^") || (cap == "box");
}

// A pair through an origin: an iso^ or a trn^ adapts two elements that aren't
// sendable as val.
static std::pair<std::string, std::string> view_pair(const std::string& origin,
  const std::pair<std::string, std::string>& pair)
{
  bool down = (origin.back() == '^') && cap_is_non_sendable(pair.first) &&
    cap_is_non_sendable(pair.second);
  std::string through = down ? "val" : origin;
  return {view_cap(through, pair.first), view_cap(through, pair.second)};
}

// Each combination of two origins and two elements. The type arguments replace
// type parameters that leave the viewpoint open, and EphemBox matches only an
// equal type.
TEST_F(ViewpointDowngradeTest, NestedViewpointMatchesItsTwoSteps)
{
  static const std::vector<std::string> caps =
    {"iso", "trn", "ref", "val", "box", "tag"};

  for(std::string outer : {"iso", "trn"})
  {
    SCOPED_TRACE(outer + "^");
    std::string src = "primitive P\n";
    size_t n = 0;

    for(std::string inner :
      {"iso^", "iso", "trn^", "trn", "ref", "val", "box"})
    {
      bool eph = inner.back() == '^';
      std::string inner_cap = eph ? inner.substr(0, inner.size() - 1) : inner;
      std::string id = inner_cap + (eph ? "_e" : "");
      src += "  fun mk_" + id + "[T: Origin " + outer + ", U: Origin " +
        inner_cap + ", A: Any #any, B: Any #any]():\n    EphemBox[T^->(U" +
        (eph ? "^" : "") + "->(A, B))] ? => error\n";

      for(const std::string& a : caps)
      {
        for(const std::string& b : caps)
        {
          auto r = view_pair(outer + "^", view_pair(inner, {a, b}));
          src += "  fun f" + std::to_string(n++) + "(): EphemBox[(String " +
            r.first + ", String " + r.second + ")] ? =>\n    mk_" + id +
            "[Origin " + outer + ", Origin " + inner_cap + ", String " + a +
            ", String " + b + "]()?\n";
        }
      }
    }

    COMPILE_AT("expr", src.c_str());
  }
}

// Two elements of a pair can be one object. None of these can give two iso^
// for it, or one that matches a type with two.
TEST_F(ViewpointDowngradeTest, NestedViewpointDoesntForgeUniqueElements)
{
  const char* shared =
    "class Shared\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; pair = (s, s)\n"
    "  fun get(): this->(String ref, String ref) => pair\n"
    "class Out\n"
    "  var p: Shared iso\n"
    "  new iso create(p': Shared iso) => p = consume p'\n"
    "class In[U]\n"
    "  var pair: U\n"
    "  new create(u: U) => pair = consume u\n"
    "  fun get(): this->U => pair\n"
    "class OutOf[U]\n"
    "  var p: In[U] iso\n"
    "  new iso create(p': In[U] iso) => p = consume p'\n"
    "primitive P\n";
  struct forge_case_t
  {
    const char* src;
    const char* msg;
  };

  const char* body = "function body isn't the result type";
  const char* arg = "argument not assignable to parameter";

  const forge_case_t cases[] = {
    // Read through both objects, and through a consumed or a live one.
    {"  fun f(o: Out iso): (String iso^, String iso^) =>\n"
      "    (consume o).p.pair\n", body},
    {"  fun f[T: Origin iso, U: Any #any](o: OutOf[U] iso): T^->(T->U) =>\n"
      "    (consume o).p.pair\n", body},
    {"  fun f(p: Shared iso): (String iso^, String iso^) =>\n"
      "    (consume p).get()\n", body},
    {"  fun f[T: Origin iso, U: Any #any](p: In[U] iso): T^->(T->U) =>\n"
      "    (consume p).get()\n", body},

    // Store a pair where its type is the inner viewpoint, for an outer iso^->
    // to adapt later.
    {"  fun f(p: Shared iso): Cell[iso->(String ref, String ref)] =>\n"
      "    Cell[iso->(String ref, String ref)](p.pair)\n", arg},
    {"  fun f(p: Shared iso): Cell[iso->(String ref, String ref)] =>\n"
      "    Cell[iso->(String ref, String ref)]((consume p).pair)\n", arg},
    {"  fun f[T: In[(String ref, String ref)] iso](p: T):\n"
      "    Cell[T->(String ref, String ref)] =>\n"
      "    Cell[T->(String ref, String ref)](p.pair)\n", arg},

    // An inner viewpoint that leaves both elements non-sendable.
    {"  fun f(c: Cell[ref->(String ref, String ref)] iso):\n"
      "    (String iso^, String iso^) => (consume c).item\n", body},
    {"  fun f(c: Cell[trn->(String ref, String ref)] iso):\n"
      "    (String iso^, String iso^) => (consume c).item\n", body}};

  for(const forge_case_t& c : cases)
  {
    SCOPED_TRACE(c.src);
    std::string src = std::string(shared) + c.src;
    size_t last = std::count(src.begin(), src.end(), '\n');
    REJECT_AT("expr", src.c_str(), last, c.msg);
  }
}

// Replacing a type parameter gives the same type as writing its type argument.
// EphemBox matches only an equal type. A `!` or a `^` on a String ref changes
// nothing, and how a viewpoint came to give a capability doesn't matter.
TEST_F(ViewpointDowngradeTest, SubstitutedElementIsTheWrittenOne)
{
  struct shape_t
  {
    const char* params;
    const char* args;
    const char* type;
  };

  const shape_t shapes[] = {
    {"U: Origin #read, V: Origin iso", "U, V", "V^->((U->@^), @)"},
    {"U: Origin #read, V: Origin iso", "U, V", "V^->((U->(@^, @)), @)"},
    {"U: Origin #read, V: Origin iso", "U, V", "V^->((U->@!), @^)"},
    {"U: Origin trn, V: Origin trn, C: Any trn", "U, V, C",
      "V^->((U^->C), @!)"},
    {"U: Origin trn, C: Any #read", "U, C", "U^->((U->@!), C)"},
    {"U: Origin trn, C: Any #read", "U, C", "U^->((U^->@), C)"},
    {"U: Origin trn, C: Any #read", "U, C", "U^->(C, (U^->@!))"}};

  for(const shape_t& s : shapes)
  {
    SCOPED_TRACE(s.type);
    std::string params = s.params;
    std::string open = with_cap(s.type, "A");
    std::string written = with_cap(s.type, "String ref");
    std::string src =
      "primitive P\n"
      "  fun g[" + params + ", A: Any #any](): EphemBox[" + open + "] ? =>\n"
      "    error\n"
      "  fun f[" + params + "](): EphemBox[" + written + "] ? =>\n"
      "    g[" + s.args + ", String ref]()?\n";

    COMPILE_AT("expr", src.c_str());
  }
}

// A trn! is a box, and a trn^-> makes that a val. So a `!` on a trn does change
// what a sibling or a leaf through a trn^-> is.
TEST_F(ViewpointDowngradeTest, AliasedTrnElementIsntTheTrn)
{
  const char* src =
    "primitive P\n"
    "  fun g[U: Origin trn, C: Any #read]():\n"
    "    EphemBox[U^->(String trn, C)] ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[U: Origin trn, C: Any #read]():\n"
    "    EphemBox[U^->(String trn!, C)] ?\n"
    "  =>\n"
    "    g[U, C]()?\n";

  REJECT_AT("expr", src, 9, "function body isn't the result type");
}

// An origin that is an iso^ or a trn^ for one type argument and a ref for
// another. Of a pair, the ref keeps two elements non-sendable, so the outer
// origin adapts them as val. The iso^ or the trn^ leaves at most one. Beside
// another element, a trn^ can leave a view non-sendable, as a ref does.
TEST_F(ViewpointDowngradeTest, NestedViewpointThroughAnOriginOfTwoCaps)
{
  static const std::vector<std::string> caps =
    {"iso", "trn", "ref", "val", "box", "tag"};
  static const std::vector<std::pair<std::string, std::string>> shapes = {
    {"pair", "T^->(U^->(A, B))"},
    {"one", "T^->((U^->A), B)"},
    {"same", "T^->((U^->A), A)"}};

  for(std::string inner : {"iso", "trn"})
  {
    SCOPED_TRACE(inner + " or ref");
    std::string params = "[T: Origin trn, U: Origin #any, A: Any #any, "
      "B: Any #any]()";
    std::string src = "primitive P\n";

    for(const auto& shape : shapes)
    {
      src +=
        "  fun " + shape.first + params + ": None ? => error\n"
        "  fun " + shape.first + params + ":\n"
        "    EphemBox[" + shape.second + "]\n"
        "    iftype U <: (Origin " + inner + " | Origin ref) ?\n"
        "  =>\n"
        "    error\n";
    }

    size_t n = 0;

    for(const std::string& arg : {inner, std::string("ref")})
    {
      std::string origin = (arg == "ref") ? arg : (arg + "^");

      for(const std::string& a : caps)
      {
        for(const std::string& b : caps)
        {
          for(const auto& shape : shapes)
          {
            auto r = view_pair("trn^", (shape.first == "pair") ?
              view_pair(origin, {a, b}) : std::make_pair(view_cap(origin, a),
              (shape.first == "same") ? a : b));
            src += "  fun f" + std::to_string(n++) + "(): EphemBox[(String " +
              r.first + ", String " + r.second + ")] ? =>\n    " + shape.first +
              "[Origin trn, Origin " + arg + ", String " + a + ", String " +
              b + "]()?\n";
          }
        }
      }
    }

    COMPILE_AT("expr", src.c_str());
  }
}

// An element beside a trn^-> of its own type parameter. If that type parameter
// has one non-sendable leaf, both are non-sendable, and if it has more, each
// downgrades by itself. A box is the exception: a trn^-> makes it a val with or
// without a sibling.
TEST_F(ViewpointDowngradeTest, ElementBesideAnEphemeralTrnViewOfItself)
{
  for(const char* type :
    {"T^->((T^->A), A)", "T^->((U^->A), A)", "T^->((T^->(U^->A)), A)"})
  {
    SCOPED_TRACE(type);

    for(const char* cap : {"trn", "ref", "#read"})
    {
      std::string src =
        "primitive P\n"
        "  fun f[T: Origin trn, U: Origin trn, A: Any " + std::string(cap) +
        "](a: val->A):\n"
        "    " + type + "\n"
        "  =>\n"
        "    (a, a)\n";

      COMPILE_AT("expr", src.c_str());
    }
  }

  // With another sibling inside, U^->A is a val where B isn't sendable. Then
  // the outer A is a trn^.
  const char* src =
    "primitive P\n"
    "  fun f[T: Origin trn, U: Origin trn, A: Any trn, B: Any #read]\n"
    "    (a: val->A, b: val->B): T^->((U^->(A, B)), A)\n"
    "  =>\n"
    "    ((a, b), a)\n";

  REJECT_AT("expr", src, 5, "function body isn't the result type");
}

// The same for an alias of the type parameter, where it can't be a trn. An A!
// is a box where A is a trn, and U^-> makes that a val, so the A beside it is a
// trn^.
TEST_F(ViewpointDowngradeTest, ElementBesideAnEphemeralTrnViewOfItsAlias)
{
  const char* decls =
    "type View[L: Origin #any*, R: Any #any*] is L->R\n"
    "primitive P\n"
    "  fun f[T: Origin trn, V: Origin #read, U: Origin trn,\n"
    "    A: (Any @ | Any ref)](a: val->A):\n"
    "    (T^->((U^->A!), A), View[V->Origin trn^, (U^->A!, A)])\n"
    "  =>\n"
    "    ((a, a), (a, a))\n"
    "  fun whole[T: Origin trn, U: Origin trn, A: (Any @ | Any ref)]\n"
    "    (a: val->A): T^->((U^->A!), A)\n"
    "  =>\n"
    "    (a, a)\n"
    "  fun split[V: Origin #read, U: Origin trn, A: (Any @ | Any ref)]\n"
    "    (a: val->A): View[V->Origin trn^, (U^->A!, A)]\n"
    "  =>\n"
    "    (a, a)\n";

  COMPILE_AT("expr", with_cap(decls, "box").c_str());

  std::string src = with_pair(with_cap(decls, "trn").c_str());
  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src.c_str(), "expr", errs));
}

// Two elements of one type are non-sendable at the same instantiations.
TEST_F(ViewpointDowngradeTest, TwoElementsOfOneViewedType)
{
  const char* decls =
    "primitive P\n"
    "  fun f[T: Origin iso, U: Origin trn, A: Any trn](a: val->A):\n"
    "    T^->((U^->A), (U^->A@))\n"
    "  =>\n"
    "    (a, a)\n";

  COMPILE_AT("expr", with_cap(decls, "").c_str());

  // U^->A! is a val, so the other one is an iso^.
  REJECT_AT("expr", with_cap(decls, "!").c_str(), 5,
    "function body isn't the result type");
}

// Each part of an Any ref is non-sendable, and so is each part of an A trn. If
// the type argument is a pair, one of T^->A and T^->(A trn) doesn't make the
// other a val, but the pair does that by itself.
//
// With an Any #read, the type argument can be a (C ref, C val), which has one
// non-sendable part. Its A trn has two, so T^->(A trn) is sendable, and the
// C ref beside it is a C trn^. With a C val, T^->A is sendable, and the C trn
// beside it is a C trn^.
TEST_F(ViewpointDowngradeTest, ElementBesideAViewThatConvertsItsType)
{
  const char* decls =
    "primitive P\n"
    "  fun m[T: Origin trn, A: @](): T^->(A, T^->(A trn)) ? => error\n"
    "  fun f[T: Origin trn, A: @](x: val->A): T^->(A, T^->(A trn)) ? =>\n"
    "    (x, m[T, A]()?._2)\n";

  const char* converted =
    "primitive P\n"
    "  fun m[T: Origin trn, A: @](): T^->(A trn, T^->A) ? => error\n"
    "  fun f[T: Origin trn, A: @](x: val->(A trn)): T^->(A trn, T^->A) ? =>\n"
    "    (x, m[T, A]()?._2)\n";

  const char* both =
    "primitive P\n"
    "  fun m[T: Origin trn, A: @](): T^->((T^->A trn), (T^->A trn)) ? =>\n"
    "    error\n"
    "  fun f[T: Origin trn, A: @](): T^->(A trn, (T^->A trn)) ? =>\n"
    "    m[T, A]()?\n";

  for(const char* bound : {"Any ref", "(Any ref | Any trn)"})
  {
    SCOPED_TRACE(bound);
    COMPILE_AT("expr", with_cap(decls, bound).c_str());
    COMPILE_AT("expr", with_cap(converted, bound).c_str());
    COMPILE_AT("expr", with_cap(both, bound).c_str());
  }

  // A trn^->box is a val, so T^->A doesn't make the A trn a val.
  COMPILE_AT("expr", with_cap(decls, "(Any ref | Any box)").c_str());
  REJECT_AT("expr", with_cap(converted, "(Any ref | Any box)").c_str(), 4,
    "function body isn't the result type");

  for(const char* bound : {"Any #read", "Any #alias", "Any #any"})
  {
    SCOPED_TRACE(bound);
    REJECT_AT("expr", with_cap(decls, bound).c_str(), 4,
      "function body isn't the result type");
    REJECT_AT("expr", with_cap(converted, bound).c_str(), 4,
      "function body isn't the result type");
  }
}

// An `A trn` is an A where A is always a trn, and the compiler writes it that
// way after it evaluates the viewpoints. The type of make() still has to be the
// one that f() returns.
TEST_F(ViewpointDowngradeTest, ElementBesideAConversionThatChangesNothing)
{
  const std::pair<const char*, const char*> types[] = {
    {"trn",
      "H^->((H^->((T^->((H^->A trn), String ref))"
      ", (T^->A))), (H^->A trn))"},
    {"trn", "H^->((H^->((T^->((H^->A), String ref)), (T^->A))), (H^->A trn))"},
    {"ref",
      "T^->((T^->((T^->A ref), "
      "(T^->((H^->A^), String ref)))), (T^->A^))"}};

  for(const auto& type : types)
  {
    SCOPED_TRACE(type.second);
    std::string params =
      std::string("[T: Origin trn, H: Origin trn, A: Any ") + type.first + "]";
    std::string src =
      "primitive P\n"
      "  fun make" + params + "():\n"
      "    " + type.second + " ?\n"
      "  =>\n"
      "    error\n"
      "  fun f" + params + "():\n"
      "    " + type.second + " ?\n"
      "  =>\n"
      "    make[T, H, A]()?\n";
    COMPILE_AT("expr", src.c_str());
  }
}

// A T^-> inside a T^-> changes nothing. Without the inner one, the A trn in two
// of these tuples is one sibling. The type of make() has to be the one that f()
// returns, whether the compiler has evaluated it once or twice.
TEST_F(ViewpointDowngradeTest, ElementBesideAViewThatIsShorterInside)
{
  const char* src =
    "primitive P\n"
    "  fun make[T: Origin trn, V: Origin #read, A: Any #any]():\n"
    "    T^->(T^->((T^->(T^->((T^->A trn), (V->String ref), A))),\n"
    "      (T^->A trn))) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[T: Origin trn, V: Origin #read, A: Any #any]():\n"
    "    T^->(T^->((T^->(T^->((T^->A trn), (V->String ref), A))),\n"
    "      (T^->A trn))) ?\n"
    "  =>\n"
    "    make[T, V, A]()?\n";

  COMPILE_AT("expr", src);
}

// H^->(H^->(V->A!)) has the form of H^->(V->A), which is never non-sendable
// beside a V->A. So it isn't a sibling of the C trn. The type of make() has to
// be the one that f() returns, whether the compiler has evaluated it once or
// twice.
TEST_F(ViewpointDowngradeTest, ElementBesideAFormThatIsNeverNonSendable)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun make[T: Origin trn, H: Origin trn, V: Origin #read,\n"
    "    A: (Any ref | Any box)]():\n"
    "    H^->((V->A trn),\n"
    "      (T^->(C trn, (H^->((V->(A, C ref)), (H^->(V->A!))))))) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[T: Origin trn, H: Origin trn, V: Origin #read,\n"
    "    A: (Any ref | Any box)]():\n"
    "    H^->((V->A trn),\n"
    "      (T^->(C trn, (H^->((V->(A, C ref)), (H^->(V->A!))))))) ?\n"
    "  =>\n"
    "    make[T, H, V, A]()?\n";

  COMPILE_AT("expr", src);
}

// A B beside a B, read through a T^->, is always sendable, so the C ref has no
// non-sendable element beside it in the outer tuple. The type of make() after
// (B, B) takes the place of A has to be the type that f() returns.
TEST_F(ViewpointDowngradeTest, ElementBesideAViewOfTwoEqualElements)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun make[T: Origin trn, A: Any #any]():\n"
    "    T^->((T^->(T^->A)), C ref) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[T: Origin trn, B: Any #any]():\n"
    "    T^->((T^->(T^->(B, B))), C ref) ?\n"
    "  =>\n"
    "    make[T, (B, B)]()?\n";

  COMPILE_AT("expr", src);
}

// Each level has a T^->A beside the next level. The type of make() has to be
// the one that f() returns at every depth.
TEST_F(ViewpointDowngradeTest, DeeplyNestedViewMatchesItself)
{
  std::string type = "B";

  for(int depth = 1; depth <= 7; depth++)
  {
    SCOPED_TRACE(depth);
    type = "T^->((T^->A), " + type + ")";
    std::string params = "[T: Origin trn, A: Any #any, B: Any #any]";
    std::string src =
      "primitive P\n"
      "  fun make" + params + "(): " + type + " ? =>\n"
      "    error\n"
      "  fun f" + params + "(): " + type + " ? =>\n"
      "    make[T, A, B]()?\n";
    COMPILE_AT("expr", src.c_str());
  }
}

// G can be a ref in the iftype. Then the two C trn give two non-sendable
// elements, and the B beside them is a val. A G^-> that is ephemeral only for
// some type arguments must still count as non-sendable.
TEST_F(ViewpointDowngradeTest, ElementBesideAViewThatIsNotAlwaysEphemeral)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun make[T: Origin trn, G: Origin #any, B: Any #any](): None ? =>\n"
    "    error\n"
    "  fun make[T: Origin trn, G: Origin #any, B: Any #any]():\n"
    "    T^->(B, (G^->(C trn, C trn)))\n"
    "    iftype G <: (Origin trn | Origin ref) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[T: Origin trn, G: Origin #any, B: Any #any](): None ? =>\n"
    "    error\n"
    "  fun f[T: Origin trn, G: Origin #any, B: Any #any]():\n"
    "    T^->B\n"
    "    iftype G <: (Origin trn | Origin ref) ?\n"
    "  =>\n"
    "    make[T, G, B]()?._1\n";

  REJECT_AT("expr", src, 16, "function body isn't the result type");
}

// T^->A downgrades in the inner tuple where B is non-sendable. The outer A is
// beside that same B, so it downgrades there too.
TEST_F(ViewpointDowngradeTest, ElementBesideAViewWithTheSameSibling)
{
  const char* decls =
    "primitive P\n"
    "  fun whole[T: Origin trn, A: Any #read, B: Any #read, D: Any #read]():\n"
    "    T^->((T^->(A, B)), A, @) ? => error\n"
    "  fun f[T: Origin trn, A: Any #read, B: Any #read, D: Any #read]\n"
    "    (a: val->A): T^->((T^->(A, B)), A, @) ?\n"
    "  =>\n"
    "    (whole[T, A, B, D]()?._1, a, whole[T, A, B, D]()?._3)\n";

  COMPILE_AT("expr", with_cap(decls, "B").c_str());
  REJECT_AT("expr", with_cap(decls, "D").c_str(), 7,
    "function body isn't the result type");
}

// Where A isn't an iso, the String ref beside U^->A makes it a val if U is a
// trn. Then nothing beside the outer A is non-sendable, so the outer A is a
// trn^. The A of one() always has a String ref beside it, so it is a val there.
TEST_F(ViewpointDowngradeTest, ElementBesideAViewThatAlwaysDowngrades)
{
  const char* decls =
    "primitive P\n"
    "  fun one[T: Origin trn, A: (String iso | String &)]():\n"
    "    T^->(A, String ref) ? => error\n"
    "  fun all[T: Origin trn, U: Origin #any, A: (String iso | String &)]():\n"
    "    None ? => error\n"
    "  fun all[T: Origin trn, U: Origin #any, A: (String iso | String &)]():\n"
    "    T^->((U^->(A, String ref)), A)\n"
    "    iftype U <: (Origin trn | Origin ref) ?\n"
    "  => error\n"
    "  fun f[T: Origin trn, U: Origin #any, A: (String iso | String &)]():\n"
    "    None ? => error\n"
    "  fun f[T: Origin trn, U: Origin #any, A: (String iso | String &)]():\n"
    "    T^->((U^->(A, String ref)), A)\n"
    "    iftype U <: (Origin trn | Origin ref) ?\n"
    "  =>\n"
    "    (all[T, U, A]()?._1, @)\n";

  for(const char* cap : {"ref", "trn"})
  {
    SCOPED_TRACE(cap);
    std::string src = decls;

    for(size_t at = src.find('&'); at != std::string::npos; at = src.find('&'))
      src.replace(at, 1, cap);

    COMPILE_AT("expr", with_cap(src, "all[T, U, A]()?._2").c_str());
    REJECT_AT("expr", with_cap(src, "one[T, A]()?._1").c_str(), 16,
      "function body isn't the result type");
  }
}

// What an inner trn-> does to an element or its sibling doesn't change which
// of them downgrade: a C trn and a C ref are both non-sendable.
TEST_F(ViewpointDowngradeTest, InnerTrnViewDowngradesLikeTheWrittenPair)
{
  for(const char* outer : {"iso", "trn"})
  {
    for(const char* left : {"trn", "O"})
    {
      for(const char* pair : {"(String ref, A)", "(A, String ref)",
        "(String ref, String ref, A)"})
      {
        SCOPED_TRACE(std::string(outer) + "^->(" + left + "->" + pair + ")");
        std::string viewed = std::string("T^->(") + left + "->" + pair + ")";
        std::string written = std::string("T^->") + pair;
        std::string params = std::string("[T: Origin ") + outer +
          ", O: Origin trn, A: Any #any]";
        std::string src =
          "primitive P\n"
          "  fun viewed" + params + "(): " + viewed + " ? => error\n"
          "  fun written" + params + "(): " + written + " ? => error\n"
          "  fun f" + params + "(): " + written + " ? => viewed[T, O, A]()?\n"
          "  fun g" + params + "(): " + viewed + " ? => written[T, O, A]()?\n";

        COMPILE_AT("expr", src.c_str());
      }
    }
  }
}

// A view below a trn^-> counts the same with and without a trn-> or a trn^->
// inside it. For the trn^->, that needs a left side that adapts a pair as val:
// B can be a pair of ref, which a ref-> keeps and a trn^-> makes sendable.
TEST_F(ViewpointDowngradeTest, SiblingWithAnInnerTrnView)
{
  const char* decls =
    "interface box Gives[X: Any #any*]\n"
    "  fun box get(): X ?\n"
    "primitive Make\n"
    "  fun apply[X: Any #any*](): Gives[X] ? => error\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "primitive P\n"
    "  fun f[S: Origin iso, T: Origin &, U: Origin trn, A: String ref,\n"
    "    B: Any #read]() ?\n"
    "  =>\n"
    "    iftype T <: @ then\n"
    "      let a: Gives[S^->(A, T^->(%))] =\n"
    "        Make[S^->(A, T^->B)]()?\n"
    "      let b: Gives[S^->(A, T^->B)] =\n"
    "        Make[S^->(A, T^->(%))]()?\n"
    "    end\n";

  auto program = [&](const char* origin, const char* inner)
  {
    std::string src = with_cap(decls, origin);
    src.replace(src.find('&'), 1, (origin[0] == '(') ? "#any" : "trn");

    for(size_t at = src.find('%'); at != std::string::npos; at = src.find('%'))
      src.replace(at, 1, inner);

    return src;
  };

  const char* mixed = "(Origin trn | Origin ref)";
  COMPILE_AT("expr", program("Origin trn", "U->B").c_str());
  COMPILE_AT("expr", program("Origin trn", "U^->B").c_str());
  COMPILE_AT("expr", program(mixed, "U->B").c_str());

  std::string src = with_pair(program(mixed, "U^->B").c_str());
  DO(expect_errors_at(src.c_str(), "expr",
    {{pair_lines + 11, "right side must be a subtype of left side"},
      {pair_lines + 13, "right side must be a subtype of left side"}}));

  // A U! is a box, and a trn^-> makes what a box sees a val.
  const char* alias =
    "  fun g[S: Origin iso, T: Origin trn, U: Origin trn, A: String ref,\n"
    "    B: Any trn]() ?\n"
    "  =>\n"
    "    let a: Gives[S^->(A, T^->View[U!, B])] =\n"
    "      Make[S^->(A, T^->B)]()?\n";

  REJECT_AT("expr", (program("Origin trn", "U->B") + alias).c_str(), 19,
    "right side must be a subtype of left side");
}

// A box that a trn^-> makes sendable is a sibling only without the trn^->. A
// class is never a pair, so nothing else can differ here.
TEST_F(ViewpointDowngradeTest, SiblingWithAnInnerTrnViewOfABox)
{
  const char* decls =
    "class C\n"
    "interface box Gives[X: Any #any*]\n"
    "  fun box get(): X ?\n"
    "primitive Make\n"
    "  fun apply[X: Any #any*](): Gives[X] ? => error\n"
    "primitive P\n"
    "  fun f[S: Origin iso, T: Origin #any, U: Origin trn, A: C ref,\n"
    "    B: C #read]() ?\n"
    "  =>\n"
    "    iftype T <: (Origin trn | Origin ref) then\n"
    "      let a: Gives[S^->(A, T^->B)] =\n"
    "        Make[S^->(A, T^->(@->B))]()?\n"
    "    end\n";

  COMPILE_AT("expr", with_cap(decls, "U").c_str());
  REJECT_AT("expr", with_cap(decls, "U^").c_str(), 11,
    "right side must be a subtype of left side");

  // A view of a trn^ can be a box too.
  const char* view =
    "class C\n"
    "type View[L: Origin #any*, R: Any #any*] is L->R\n"
    "interface box Gives[X: Any #any*]\n"
    "  fun box get(): X ?\n"
    "primitive Make\n"
    "  fun apply[X: Any #any*](): Gives[X] ? => error\n"
    "primitive P\n"
    "  fun f[S: Origin iso, V: Origin #read, U: Origin trn, A: C ref,\n"
    "    B: C #read]() ?\n"
    "  =>\n"
    "    let a: Gives[S^->(A, View[V->Origin trn^, B])] =\n"
    "      Make[S^->(A, View[V->Origin trn^, @->B])]()?\n";

  COMPILE_AT("expr", with_cap(view, "U").c_str());
  REJECT_AT("expr", with_cap(view, "U^").c_str(), 11,
    "right side must be a subtype of left side");
}

// Each left side makes a ref and a trn both sendable or neither, so they are
// the same sibling. A trn! is a box, which an iso^-> or a trn^-> makes a val.
TEST_F(ViewpointDowngradeTest, SiblingThatIsARefOrATrn)
{
  const char* decls =
    "class C\n"
    "interface box Gives[X: Any #any*]\n"
    "  fun box get(): X ?\n"
    "primitive Make\n"
    "  fun apply[X: Any #any*](): Gives[X] ? => error\n"
    "primitive P\n"
    "  fun nested[S: Origin iso, T: Origin trn, A: C #any]() ? =>\n"
    "    let a: Gives[T^->(C ref, T^->(A, C @))] =\n"
    "      Make[T^->(C ref, T^->(A, C ref))]()?\n"
    "    let b: Gives[S^->(C ref, T^->(A, C ref))] =\n"
    "      Make[S^->(C ref, T^->(A, C @))]()?\n";
  const char* mixed =
    "  fun mixed[S: Origin iso, T: Origin #any, A: C #any]() ? =>\n"
    "    iftype T <: (Origin trn | Origin ref) then\n"
    "      let a: Gives[S^->(A, T^->C @)] =\n"
    "        Make[S^->(A, T^->C ref)]()?\n"
    "      let b: Gives[S^->(C ref, T^->(A, C @))] =\n"
    "        Make[S^->(C ref, T^->(A, C ref))]()?\n"
    "    end\n";

  for(const char* cap : {"trn", "trn^"})
  {
    SCOPED_TRACE(cap);
    COMPILE_AT("expr", (with_cap(decls, cap) + with_cap(mixed, cap)).c_str());
  }

  std::string src =
    with_pair((with_cap(decls, "ref") + with_cap(mixed, "trn!")).c_str());
  DO(expect_errors_at(src.c_str(), "expr",
    {{pair_lines + 14, "right side must be a subtype of left side"},
      {pair_lines + 16, "right side must be a subtype of left side"}}));
}

// A `^` on a sibling inside a trn^-> changes nothing: a trn^ counts like a
// trn, and an iso^ like an iso. An A! can be a trn!, which is a box, so it
// isn't an A.
TEST_F(ViewpointDowngradeTest, SiblingThatIsConsumed)
{
  const char* decls =
    "class C\n"
    "interface box Gives[X: Any #any*]\n"
    "  fun box get(): X ?\n"
    "primitive Make\n"
    "  fun apply[X: Any #any*](): Gives[X] ? => error\n"
    "primitive P\n"
    "  fun f[T: Origin trn, A: C @, B: C #any]() ? =>\n"
    "    let a: Gives[T^->(C ref, T^->(%, B))] =\n"
    "      Make[T^->(C ref, T^->(A, B))]()?\n";

  for(const char* con : {"trn", "#any"})
  {
    SCOPED_TRACE(con);

    for(const char* sibling : {"A^", "A!"})
    {
      SCOPED_TRACE(sibling);
      std::string src = with_cap(decls, con);
      src.replace(src.find('%'), 1, sibling);

      if(sibling[1] == '^')
        COMPILE_AT("expr", src.c_str());
      else
        REJECT_AT("expr", src.c_str(), 8,
          "right side must be a subtype of left side");
    }
  }
}

// An intersection is one value, so a viewpoint of one has at most one
// non-sendable leaf, also where the members are empty interfaces.
TEST_F(ViewpointDowngradeTest, NestedViewpointOfAnIntersection)
{
  for(const char* isect : {"(E1 @ & E2 @)", "(E1 @ & Any @)", "(I1 @ & I2 @)"})
  {
    for(const char* type : {"View[V->Origin trn^, View[V->Origin trn^, %]]",
      "View[V->Origin trn^, (View[V->Origin trn^, %], U8)]._1",
      "T^->(View[V->Origin trn^, %])"})
    {
      std::string shape = type;
      bool element = shape.find("._1") != std::string::npos;

      if(element)
        shape.erase(shape.find("._1"));

      shape.replace(shape.find("%"), 1, isect);
      SCOPED_TRACE(shape);

      std::string src =
        "interface E1\n"
        "interface E2\n"
        "interface I1\n"
        "  fun i1(): None\n"
        "interface I2\n"
        "  fun i2(): None\n"
        "type View[L: Origin #any*, R: Any #any*] is L->R\n"
        "primitive P\n"
        "  fun f[T: Origin iso, V: Origin #read](x: " +
        with_cap(isect, "val") + "):\n"
        "    " + with_cap(shape, "ref") + "\n"
        "  =>\n"
        "    " + (element ? "(x, 0)" : "x") + "\n";

      REJECT_AT("expr", src.c_str(), 12,
        "function body isn't the result type");
    }
  }
}

// A type argument for X can be a pair. An iso-> gives two iso for it, which the
// outer viewpoint adapts as iso^. A ref-> gives two ref, which the outer one
// adapts as val.
TEST_F(ViewpointDowngradeTest, NestedViewpointOfAnIntersectionConstraint)
{
  const char* decls =
    "primitive P\n"
    "  fun f[T: Origin iso, B: Origin @, A1: Any ref, A2: Any ref,\n"
    "    X: (A1 & A2)](x: T^->(B->X)): X\n"
    "  =>\n"
    "    x\n";

  COMPILE_AT("expr", with_cap(decls, "iso").c_str());
  REJECT_AT("expr", with_cap(decls, "ref").c_str(), 5,
    "function body isn't the result type");
}

// An iftype that makes an origin a ref doesn't change the type of a value that
// leaves it.
TEST_F(ViewpointDowngradeTest, SiblingThroughAnOriginThatAnIftypeNarrows)
{
  const char* src =
    "class Both[X, Y]\n"
    "  let p: (X, Y)\n"
    "  new create(p': (X, Y)) => p = consume p'\n"
    "primitive P\n"
    "  fun f[T: Origin iso, U: Origin #read, X: Any #any, A: Any #any]\n"
    "    (h: Both[X, U->A] iso): T^->(X, U->A)\n"
    "  =>\n"
    "    let r = iftype U <: Origin ref then\n"
    "      (consume h).p\n"
    "    else\n"
    "      (consume h).p\n"
    "    end\n"
    "    consume r\n";

  COMPILE_AT("expr", src);
}

// An A beside a view of itself that is sendable stays a trn^. A box->A is a box
// where A is a trn, and a trn^-> makes that a val. An iso^->A is an iso^.
TEST_F(ViewpointDowngradeTest, ElementBesideASendableViewOfItself)
{
  const char* src =
    "primitive P\n"
    "  fun g[T: Origin trn, U: Origin #any, A: Any trn](): None ? => error\n"
    "  fun g[T: Origin trn, U: Origin #any, A: Any trn]():\n"
    "    EphemBox[T^->((T^->(U->A)), A)]\n"
    "    iftype U <: (Origin ref | Origin box) ?\n"
    "  =>\n"
    "    error\n"
    "  fun through_ref(): EphemBox[(String val, String val)] ? =>\n"
    "    g[Origin trn, Origin ref, String trn]()?\n"
    "  fun through_box(): EphemBox[(String val, String trn^)] ? =>\n"
    "    g[Origin trn, Origin box, String trn]()?\n"
    "  fun h[T: Origin trn, U: Origin #any, A: Any trn](): None ? => error\n"
    "  fun h[T: Origin trn, U: Origin #any, A: Any trn]():\n"
    "    EphemBox[T^->((U^->A), A)]\n"
    "    iftype U <: (Origin iso | Origin trn) ?\n"
    "  =>\n"
    "    error\n"
    "  fun through_trn(): EphemBox[(String val, String val)] ? =>\n"
    "    h[Origin trn, Origin trn, String trn]()?\n"
    "  fun through_iso(): EphemBox[(String iso^, String trn^)] ? =>\n"
    "    h[Origin trn, Origin iso, String trn]()?\n";

  COMPILE_AT("expr", src);
}

// A trn^-> of a trn^ is a trn^ again, and of a pair it is a pair of val.
TEST_F(ViewpointDowngradeTest, RepeatedEphemeralTrnViewIsOneView)
{
  const char* src =
    "primitive P\n"
    "  fun g[T: Origin trn, A: Any trn](): T^->(T^->A) ? => error\n"
    "  fun f[T: Origin trn, A: Any trn](): T^->A ? => g[T, A]()?\n";

  COMPILE_AT("expr", src);
}

// Through an origin that is a trn^, a val or a box, a String trn sibling is
// non-sendable where a String trn! one is a val.
TEST_F(ViewpointDowngradeTest, AliasedTrnSiblingIsntTheTrn)
{
  const char* decls =
    "type View[L: Origin #any*, R: Any #any*] is L->R\n"
    "primitive P\n"
    "  fun g[T: Origin trn, V: Origin #read, A: Any ref]():\n"
    "    T^->(View[V->Origin trn^, String trn], A) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[T: Origin trn, V: Origin #read, A: Any ref]():\n"
    "    T^->(View[V->Origin trn^, String trn@], A) ?\n"
    "  =>\n"
    "    (recover String end, g[T, V, A]()?._2)\n";

  COMPILE_AT("expr", with_cap(decls, "").c_str());
  REJECT_AT("expr", with_cap(decls, "!").c_str(), 10,
    "function body isn't the result type");
}
