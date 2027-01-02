#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <map>
#include <ostream>
#include <string>
#include <utility>
#include <vector>
#include <pkg/package.h>
#include <type/cap.h>
#include <type/typealias.h>
#include <type/viewpoint.h>
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))

//
// A list of test cases for fundamental cap safety requirements.
// Each test here should be as simple as possible.
//
class CapSafetyTest: public PassTest
{};

TEST_F(CapSafetyTest, NoWriteToVal)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  var y: Y = Y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X val = recover X end\n"
    "    x.y = Y\n";

  TEST_ERROR(src);
}

TEST_F(CapSafetyTest, NoWriteToBox)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  var y: Y = Y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X box = X\n"
    "    x.y = Y\n";

  TEST_ERROR(src);
}

TEST_F(CapSafetyTest, WriteToRef)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  var y: Y = Y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X ref = X\n"
    "    x.y = Y\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoCallRefOnVal)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  fun ref mutateme() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X val = recover X end\n"
    "    x.mutateme()\n";

  TEST_ERROR(src);
}

TEST_F(CapSafetyTest, NoCallRefOnBox)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  fun ref mutateme() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X box = X\n"
    "    x.mutateme()\n";

  TEST_ERROR(src);
}

TEST_F(CapSafetyTest, CallRefOnRef)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  fun ref mutateme() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X ref = X\n"
    "    x.mutateme()\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, CallValOnVal)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  fun val shareme() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X val = recover X end\n"
    "    x.shareme()\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoCallValOnBox)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  fun val shareme() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X box = X\n"
    "    x.shareme()\n";

  TEST_ERROR(src);
}

TEST_F(CapSafetyTest, NoCallValOnRef)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  fun val shareme() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X ref = X\n"
    "    x.shareme()\n";

  TEST_ERROR(src);
}

TEST_F(CapSafetyTest, NoWriteRefToIso)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  var y: Y = Y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X iso = recover X end\n"
    "    let y: Y ref = Y\n"
    "    x.y = y\n";

  TEST_ERROR(src);
}

TEST_F(CapSafetyTest, NoWriteBoxToIso)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  var y: Y box = Y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X iso = recover X end\n"
    "    let y: Y box = Y\n"
    "    x.y = y\n";

  TEST_ERROR(src);
}

TEST_F(CapSafetyTest, WriteValToIso)
{
  const char* src =
    "class Y\n"
    "class X\n"
    "  var y: Y val = Y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X iso = recover X end\n"
    "    let y: Y val = Y\n"
    "    x.y = y\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteArrow)
{
  const char* src =
    "actor Main"
    "  var f: U64 = 1"
    "  new create(env: Env) =>"
    "    _start()"
    "  fun _start() =>"
    "    f = 2";

  TEST_ERROR(src);
}

// Auto-recovery of a trn receiver with a generic-cap arrow argument must be
// rejected when the generic cap includes members unsafe for trn.  The subtype
// check catches these cases before safe_field_move runs; these tests verify
// the compiler rejects the programs regardless of which check fires first.
//
// #read includes box, and cap_safetomove(trn, box, WRITE) is false.
TEST_F(CapSafetyTest, NoAutorecoverTrnWithGenericReadArrowArg)
{
  const char* src =
    "class Holder[A: Any #read]\n"
    "  var data: A\n"
    "  new create(d: A) => data = d\n"
    "  fun ref replace(v: A) => data = v\n"
    "\n"
    "primitive Helper\n"
    "  fun apply[B: Any #read](h: Holder[B] trn, other: Holder[B] trn) =>\n"
    "    h.replace(other.data)\n";

  TEST_ERROR(src);
}

// #alias includes ref and box.
TEST_F(CapSafetyTest, NoAutorecoverTrnWithGenericAliasArrowArg)
{
  const char* src =
    "class Holder[A: Any #alias]\n"
    "  var data: A\n"
    "  new create(d: A) => data = d\n"
    "  fun ref replace(v: A) => data = v\n"
    "\n"
    "primitive Helper\n"
    "  fun apply[B: Any #alias](h: Holder[B] trn, other: Holder[B] trn) =>\n"
    "    h.replace(other.data)\n";

  TEST_ERROR(src);
}

// #any (default) includes ref and box.
TEST_F(CapSafetyTest, NoAutorecoverTrnWithGenericAnyArrowArg)
{
  const char* src =
    "class Holder[A]\n"
    "  var data: A\n"
    "  new create(d: A) => data = d\n"
    "  fun ref replace(v: A) => data = v\n"
    "\n"
    "primitive Helper\n"
    "  fun apply[B](h: Holder[B] trn, other: Holder[B] trn) =>\n"
    "    h.replace(other.data)\n";

  TEST_ERROR(src);
}

// #share: all members (val, tag) are safe to move into a trn, so this
// should compile.
TEST_F(CapSafetyTest, AutorecoverTrnWithGenericShareArrowArg)
{
  const char* src =
    "class Holder[A: Any #share]\n"
    "  var data: A\n"
    "  new create(d: A) => data = d\n"
    "  fun ref replace(v: A) => data = v\n"
    "\n"
    "primitive Helper\n"
    "  fun apply[B: Any #share](h: Holder[B] trn, other: Holder[B] trn) =>\n"
    "    h.replace(other.data)\n";

  TEST_COMPILE(src);
}

// When a 'this->' viewpoint parameter can't accept the argument because the
// receiver's capability reduces it to a generic cap (here #read), the error is
// accompanied by two explanatory frames: one describing the 'this->' viewpoint
// dependency, and one describing what the generic cap means.
TEST_F(CapSafetyTest, ThisArrowGenericCapHints)
{
  const char* src =
    "class Item\n"
    "class Wrap[A]\n"
    "  fun get(alt: this->A): this->A => alt\n"
    "actor Main\n"
    "  let w: Wrap[Item] = Wrap[Item]\n"
    "  new create(env: Env) => None\n"
    "  fun use_it(i: Item): None =>\n"
    "    w.get(i)\n"
    "    None\n";

  const char* errs[] = { "argument not assignable to parameter", NULL };
  const char* frame0[] = {
    "argument type is",
    "parameter type requires",
    "this parameter's type is adapted through the receiver's",
    "is not a subcap of #read",
    "#read is a generic capability standing for",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// The 'this->' viewpoint hint must NOT appear when the failure is a nominal
// (entity) mismatch rather than a capability one: here the argument is the
// wrong type entirely (Other vs Item) and both caps are ref. The exact frame
// count (3) catches the hint firing spuriously.
TEST_F(CapSafetyTest, ThisArrowHintAbsentForNominalMismatch)
{
  const char* src =
    "class Item\n"
    "class Other\n"
    "class Wrap[A]\n"
    "  fun get(alt: this->A): None => None\n"
    "actor Main\n"
    "  let w: Wrap[Item] = Wrap[Item]\n"
    "  new create(env: Env) => None\n"
    "  fun use_it(o: Other): None =>\n"
    "    w.get(o)\n";

  const char* errs[] = { "argument not assignable to parameter", NULL };
  const char* frame0[] = {
    "argument type is",
    "parameter type requires",
    "Other ref is not a subtype of Item",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintOnFieldReadThroughVal)
{
  const char* src =
    "class Wrapper\n"
    "  let inner: String ref\n"
    "  new create() => inner = String\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let w: Wrapper val = recover val Wrapper end\n"
    "    let s: String ref = w.inner\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "viewpoint-adapts field and method types",
    "String val is not a subtype of String ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

static const char* const viewpoint_hint_types =
  "class Holder\n"
  "  let arr: String ref = String\n"
  "  let unrelated: Holder2 ref = Holder2\n"
  "  fun get(): this->String ref => arr\n"
  "class Holder2\n"
  "  let arr: String ref = String\n"
  "  fun hi() => None\n"
  "  fun gen[A]() => None\n"
  "class Weakened\n"
  "  new iso create() => None\n"
  "  fun iso to_tag() => None\n"
  "  fun val to_val() => None\n"
  "  fun ref to_ref(s: String ref) => None\n"
  "class Owner\n"
  "  let i: Weakened iso = Weakened\n"
  "  let t: Weakened trn = Weakened\n"
  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    let h: Holder box = Holder\n"
  "    let g: Holder2 box = Holder2\n"
  "    let c: Holder val = recover val Holder end\n"
  "    let o: Owner iso = recover iso Owner end\n"
  "    let p: Owner trn = recover trn Owner end\n"
  "    let s: String ref = String\n";

TEST_F(CapSafetyTest, ViewpointHintIsAboutTheValueThatIsAssigned)
{
  // The value of a sequence is its last expression, and the value of a method
  // chain is its receiver.
  struct { const char* line; const char* hint; const char* why; } cases[] =
  {
    {"    let v: String ref = (None; h.arr)\n", "box reference to this Holder ",
      "String box is not a subtype of String ref"},
    {"    let v: String ref = (None; (None; h.arr))\n",
      "box reference to this Holder ",
      "String box is not a subtype of String ref"},
    {"    let v: String ref = (h.unrelated; g.arr)\n",
      "box reference to this Holder2 ",
      "String box is not a subtype of String ref"},
    {"    let v: Holder2 ref = (None; h.unrelated).>hi()\n",
      "box reference to this Holder ",
      "Holder2 box is not a subtype of Holder2 ref"},
    {"    let v: Holder2 ref = h.unrelated.>hi().>hi()\n",
      "box reference to this Holder ",
      "Holder2 box is not a subtype of Holder2 ref"},
    {"    let v: Holder2 ref = h.unrelated.>gen[U8]()\n",
      "box reference to this Holder ",
      "Holder2 box is not a subtype of Holder2 ref"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.line);
    TearDown();
    SetUp();
    const char* errs[] = {"right side must be a subtype of left side", NULL};
    const char* frame0[] = {c.hint, c.why, NULL};
    const char** frames[] = {frame0, NULL};
    DO(test_expected_error_frames(
      (std::string(viewpoint_hint_types) + c.line).c_str(), "expr", errs,
      frames));
  }
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForAnotherPartOfTheRightSide)
{
  // `h.unrelated` and the result of `get` aren't assigned. In the other cases,
  // the chain weakens the receiver and the field on its own would fit.
  struct { const char* line; const char* why; } cases[] =
  {
    {"    let v: String val = (h.unrelated; s)\n",
      "String ref is not a subtype of String val"},
    {"    let v: Holder ref = c.>get()\n",
      "Holder val is not a subtype of Holder ref"},
    {"    let v: Weakened iso = (consume o).i.>to_tag()\n",
      "Weakened tag is not a subtype of Weakened iso"},
    {"    let v: Weakened iso = (consume o).i.>to_ref(s)\n",
      "Weakened ref is not a subtype of Weakened iso"},
    {"    let v: Weakened trn = (consume p).t.>to_val()\n",
      "Weakened val is not a subtype of Weakened trn"},
    {"    let v: Weakened trn = (consume p).t.>to_val().>to_val()\n",
      "Weakened val is not a subtype of Weakened trn"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.line);
    TearDown();
    SetUp();
    const char* errs[] = {"right side must be a subtype of left side", NULL};
    const char* frame0[] = {c.why, NULL};
    const char** frames[] = {frame0, NULL};
    DO(test_expected_error_frames(
      (std::string(viewpoint_hint_types) + c.line).c_str(), "expr", errs,
      frames));
  }
}

TEST_F(CapSafetyTest, ViewpointHintOnMethodCallThroughVal)
{
  const char* src =
    "class Box[A]\n"
    "  var _v: A\n"
    "  new create(v: A) => _v = consume v\n"
    "  fun apply(): this->A => _v\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[String ref] val = recover val\n"
    "      Box[String ref](String)\n"
    "    end\n"
    "    let s: String ref = b()\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "viewpoint-adapts field and method types",
    "String val is not a subtype of String ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForRefReceiver)
{
  const char* src =
    "class Wrapper\n"
    "  let inner: String val\n"
    "  new create() => inner = String\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let w: Wrapper ref = Wrapper\n"
    "    let s: String ref = w.inner\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "String val is not a subtype of String ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForStructuralMismatch)
{
  const char* src =
    "class Wrapper\n"
    "  let inner: String ref\n"
    "  new create() => inner = String\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let w: Wrapper val = recover val Wrapper end\n"
    "    let n: U32 = w.inner\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "String val is not a subtype of U32 val",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForInvariantFieldCap)
{
  const char* src =
    "class Wrapper\n"
    "  let data: Array[U8] val\n"
    "  new create() => data = recover val Array[U8] end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let w: Wrapper val = recover val Wrapper end\n"
    "    let arr: Array[U8] ref = w.data\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "Array[U8 val] val is not a subtype of Array[U8 val] ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForNonThisReturnType)
{
  const char* src =
    "class Wrapper\n"
    "  fun get_data(): Array[U8] val => recover val Array[U8] end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let w: Wrapper val = recover val Wrapper end\n"
    "    let arr: Array[U8] ref = w.get_data()\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "Array[U8 val] val is not a subtype of Array[U8 val] ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForGenericNonThisReturnType)
{
  const char* src =
    "class Item\n"
    "primitive P\n"
    "  fun id[A](x: A): A => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: Item iso = P.id[Item ref](Item)\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "Item ref is not a subtype of Item iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForInferredGenericNonThisReturnType)
{
  const char* src =
    "class Item\n"
    "primitive P\n"
    "  fun id[A](x: A): A => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: Item ref = Item\n"
    "    let i: Item iso = P.id(r)\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "Item ref is not a subtype of Item iso^: ref is not a subcap of iso^",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, AssignmentErrorGenericMethodCall)
{
  const char* src =
    "class Item\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun id[A](x: A): A => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: Item iso = P.id[Item ref](Item)\n"
    "    let t: Item iso = P.id(Item)\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    NULL
  };
  const char* frame0[] = {
    "Item ref is not a subtype of Item iso^: ref is not a subcap of iso^",
    NULL
  };
  const char** frames[] = { frame0, frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
  DO(check_error_at(0, 7, 21));
  DO(check_error_at(1, 8, 21));
}

TEST_F(CapSafetyTest, ViewpointHintOnGenericMethodCallThroughVal)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  fun box get[A](): this->String ref => s\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C val = C\n"
    "    let s: String ref = c.get[U8]()\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "viewpoint-adapts field and method types",
    "String val is not a subtype of String ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForGenericMethodChain)
{
  const char* src =
    "class C\n"
    "  fun box get[A]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C val = C\n"
    "    let x: C iso = c.>get[U8]()\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "C val is not a subtype of C iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForGenericConstructor)
{
  const char* src =
    "actor A\n"
    "  new create[T]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: A iso = A.create[U8]()\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "A tag^ is not a subtype of A iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForGenericBehaviourChain)
{
  const char* src =
    "actor A\n"
    "  be b[T]() => None\n"
    "  fun tag apply() =>\n"
    "    let x: A iso = this.>b[U8]()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "A tag is not a subtype of A iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForGenericValClassConstructor)
{
  const char* src =
    "class val C\n"
    "  new val create[T]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: C iso = C.create[U8]()\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "C val^ is not a subtype of C iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ReceiverErrorThroughTagViewpoint)
{
  const char* src =
    "class Foo\n"
    "  fun ref bar() => None\n"
    "  fun f(x: tag->Foo ref) => x.bar()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "a tag can't be a viewpoint, because nothing can be read through it", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, ReceiverErrorThroughTypeParameterViewpoint)
{
  const char* src =
    "interface Show\n"
    "  fun ref show(): None\n"
    "class Foo\n"
    "  fun foo[Y: Con #read, Z: Show #read](y: Y->Z) => y.show()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  // Z is #read, so the check stops at the first failing capability Z can have.
  const char* frame0[] = {
    "receiver type: Y #read->Z #read",
    "target type: Z ref",
    "Z box is not a subtype of Z ref",
    "Y #read->Z #read is not a subtype of Z ref ^: "
      "Y #read->Z ref is not a subtype of Z ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ReceiverErrorThroughThisViewpointShowsUpperBound)
{
  const char* src =
    "class Foo\n"
    "  fun ref bar() => None\n"
    "  fun box f() => this.bar()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: this->Foo ref (which becomes 'Foo box' in this context)",
    "target type: Foo ref",
    "Foo box is not a subtype of Foo ref",
    "you are trying to change state in a box function",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// Reading a type-parameter field through a receiver that isn't ref gives an
// arrow type, such as box->T.

TEST_F(CapSafetyTest, ViewpointHintOnTypeParamFieldReadThroughBox)
{
  const char* src =
    "class C[T: Any ref]\n"
    "  var f: T\n"
    "  var g: T\n"
    "  new create(f': T, g': T) =>\n"
    "    f = consume f'\n"
    "    g = consume g'\n"
    "  fun ref q(o: C[T] box) =>\n"
    "    f = o.g\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "viewpoint-adapts field and method types",
    "T box is not a subtype of T ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, AnyCapTypeParamFieldReadThroughBoxIsAnError)
{
  const char* src =
    "class C[T: Any #any]\n"
    "  var f: T\n"
    "  var g: T\n"
    "  new create(f': T, g': T) =>\n"
    "    f = consume f'\n"
    "    g = consume g'\n"
    "  fun ref q(o: C[T] box) =>\n"
    "    f = o.g\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, ViewpointHintOnTypeParamFieldReadThroughVal)
{
  const char* src =
    "class C[T: Any ref]\n"
    "  var f: T\n"
    "  var g: T\n"
    "  new create(f': T, g': T) =>\n"
    "    f = consume f'\n"
    "    g = consume g'\n"
    "  fun ref q(o: C[T] val) =>\n"
    "    f = o.g\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "viewpoint-adapts field and method types",
    "T val is not a subtype of T ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ViewpointHintAbsentForUnchangedTypeParamField)
{
  // box->T is T when T's constraint is val, so the receiver changed nothing.
  const char* src =
    "class Foo\n"
    "class C[T: Foo val]\n"
    "  var g: T\n"
    "  new create(g': T) => g = g'\n"
    "  fun q(o: C[T] box) =>\n"
    "    let x: Foo ref = o.g\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "is not a subtype of Foo ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, TypeParamFieldReadThroughBoxInIftypeIsAnError)
{
  const char* src =
    "class Foo\n"
    "class C[T: Any #read]\n"
    "  var f: T\n"
    "  var g: T\n"
    "  new create(f': T, g': T) =>\n"
    "    f = f'\n"
    "    g = g'\n"
    "  fun ref q(o: C[T] box) =>\n"
    "    iftype T <: Foo ref then\n"
    "      f = o.g\n"
    "    end\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, ThisArrowHasTheSameRangeInAPrimitiveAndAClass)
{
  // `this->` in a fun box is checked for ref, val and box, also in a primitive.
  const char* out_of_constraint = "type argument is outside its constraint";
  const char* wrong_right_side = "right side must be a subtype of left side";
  const char* wrong_result = "function body isn't the result type";

  const struct
  {
    const char* method;
    const char* err;
  } cases[] = {
    {"  fun box f(x: this->String ref): this->String ref => x\n", NULL},
    {"  fun box f[A: String #read](x: A): A => consume x\n"
     "  fun box g(x: this->String ref): this->String ref =>\n"
     "    f[this->String ref](x)\n", NULL},
    {"  fun box f(x: this->String ref): String box => x\n", NULL},
    {"  fun box f(): this->String ref => \"ok\"\n", wrong_result},
    {"  fun box f[A: Any #any](x: this->A): this->A =>\n"
     "    let y: this->A = x\n"
     "    y\n", wrong_right_side},
    {"  fun box f(s: String val) =>\n"
     "    let x: this->String ref = s\n", wrong_right_side},
    {"  fun box f(x: Shared[this->String iso] box) => None\n",
      out_of_constraint},
    {"  fun box f(): None =>\n"
     "    let g: {(): this->String ref} = {(): String val => \"ok\"}\n",
      wrong_right_side},
    {"  fun box f(g: {(this->String ref): None}) =>\n"
     "    let h: {(String val): None} = g\n", wrong_right_side},
    {"  fun box f(h: HasGet[String val]) =>\n"
     "    let g: HasGet[this->String ref] = h\n", wrong_right_side}
  };

  for(auto& c : cases)
  {
    for(const char* entity : {"class", "primitive"})
    {
      std::string src = std::string(
        "class Shared[A: String #share]\n"
        "interface HasGet[A]\n"
        "  fun get(): A\n") + entity + " P\n" + c.method;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.err == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        const char* errs[] = {c.err, NULL};
        DO(test_expected_errors(src.c_str(), "verify", errs));
      }
    }
  }
}

TEST_F(CapSafetyTest, ThisIsValInAPrimitivesOwnBoxMethod)
{
  const char* returns_self =
    "trait ReturnsSelf\n"
    "  fun box myself(): this->ReturnsSelf => this\n";

  // In the trait, `this` is a this->ReturnsSelf.
  std::string inherited = std::string(returns_self) +
    "primitive P is ReturnsSelf\n"
    "  fun box me(): P val => this\n"
    "primitive Q\n"
    "  fun f(): ReturnsSelf val => P.myself()\n";
  TEST_COMPILE(inherited.c_str());

  const char* wrong_result[] = {"function body isn't the result type", NULL};

  TearDown();
  SetUp();
  std::string local = std::string(returns_self) +
    "primitive P is ReturnsSelf\n"
    "  fun box myself(): this->ReturnsSelf => this\n";
  DO(test_expected_errors(local.c_str(), "verify", wrong_result));

  // An object literal without fields is a primitive.
  TearDown();
  SetUp();
  std::string literal = std::string(returns_self) +
    "class C\n"
    "  fun f() =>\n"
    "    object is ReturnsSelf\n"
    "      fun box myself(): this->ReturnsSelf => this\n"
    "    end\n";
  DO(test_expected_errors(literal.c_str(), "verify", wrong_result));

  // The call's receiver is a val, so the parameter is a String val.
  TearDown();
  SetUp();
  const char* delegate =
    "primitive P\n"
    "  fun box pass(x: this->String ref): this->String ref => x\n"
    "  fun box f(x: this->String ref): this->String ref => this.pass(x)\n";
  const char* not_assignable[] = {"argument not assignable to parameter", NULL};
  DO(test_expected_errors(delegate, "verify", not_assignable));
}

// An object literal without fields is a primitive. A literal in one of its
// methods sees a captured `this->` value as a box, as it does in a class.
TEST_F(CapSafetyTest, LiteralInAFieldlessLiteralCapturesThisArrowValue)
{
  for(const char* field : {"", "      let pad: U8 = 1\n"})
  {
    for(const char* cap : {"box", "val", "ref"})
    {
      std::string src = std::string("class Cell\n"
        "primitive P\n"
        "  fun f() =>\n"
        "    object\n") + field +
        "      fun box go(x: this->Cell ref) =>\n"
        "        object\n"
        "          fun box look(): Cell " + cap + " => x\n"
        "        end\n"
        "    end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(strcmp(cap, "box") == 0)
      {
        TEST_COMPILE(src.c_str());
      } else {
        const char* errs[] = {"function body isn't the result type", NULL};
        DO(test_expected_errors(src.c_str(), "verify", errs));
      }
    }
  }
}

TEST_F(CapSafetyTest, AddressOfThroughThisHintIsTheSameInAPrimitive)
{
  for(const char* kind : {"primitive", "class"})
  {
    std::string src = std::string("use @foo[None](f: @{(Cell box)})\n"
      "class Cell\n"
      "  fun box m() => None\n") + kind + " T\n"
      "  fun box f(x: this->Cell ref) =>\n"
      "    @foo(addressof x.m)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"argument not assignable to parameter", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));

    bool found = false;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
        found = found || (strstr(f->msg, "assign it to a local of type Cell "
          "box and take the address through the local") != NULL);
    }

    EXPECT_TRUE(found);
  }
}

TEST_F(CapSafetyTest, ThisArrowInMethodsThatTheRuntimeOrCCalls)
{
  // They run with a val, but their bodies are checked for ref, val and box.
  for(const char* method : {"fun _init()", "fun _final()", "fun exported()"})
  {
    std::string src = std::string("primitive \\c_api\\ P\n  ") + method +
      " =>\n"
      "    let x: this->String ref = \"s\"\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"right side must be a subtype of left side", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(CapSafetyTest, PrimitiveProvidesAMethodWithItsOwnTupleUnionResult)
{
  // With `this` as a val or a box, the two tuples are the same type. With a
  // ref, they aren't. The method and the interface have to agree on that.
  for(const char* entity : {"class", "primitive"})
  {
    std::string src = std::string(
      "class C\n"
      "interface I\n"
      "  fun box f(): ((this->C ref, U8) | (this->C trn, U8))\n") +
      entity + " P is I\n"
      "  fun box f(): ((this->C ref, U8) | (this->C trn, U8)) => (C, 0)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(CapSafetyTest, ErrorSaysThatThisArrowIsOnlyInvalidForRef)
{
  const char* note = "'this->' in a 'fun box' method has to be valid for every "
    "'fun box' receiver capability: ref, val and box. This check fails only "
    "for ref";

  const struct
  {
    const char* method;
    bool has_note;
  } cases[] = {
    {"  fun box f(): this->String ref => \"ok\"\n", true},
    {"  fun box f(b: Bool, x: this->String ref): this->String ref =>\n"
     "    if b then return \"ok\" end\n"
     "    x\n", true},
    {"  fun box f(s: String val) =>\n"
     "    let x: this->String ref = s\n", true},
    {"  fun box f(s: String val) => g[this->String ref](s)\n"
     "  fun box g[A: Any #read](a: A) => None\n", true},
    {"  fun box f[A: Any #any](x: this->A): this->A =>\n"
     "    let y: this->A = x\n"
     "    y\n", true},
    {"  fun box f(x: Shared[this->String iso] box) => None\n", true},

    // The `this->` in the lambda's type is that of `f`.
    {"  fun box f(): {(): this->String ref} => {() => \"ok\"}\n", true},
    {"  fun box f(): @{(): this->String ref} val => @{() => \"ok\"}\n", true},
    {"  fun box f(): {(): this->String ref} => {() => String box}\n", false},

    // Two methods are around the inner literal. Only the `this` of `h` matters.
    {"  fun box f(x: Put[this->String ref] box) =>\n"
     "    object box\n"
     "      let x': Any box = x\n"
     "      fun box h(y: Put[this->String ref] box) =>\n"
     "        {()(x, y) =>\n"
     "          let r: (Any box, Put[String val] box) = (x, y)}\n"
     "    end\n", true},

    // The `this->` is in the constraint.
    {"  fun box f[A: Put[this->String ref] box](a: A): Put[String val] box =>\n"
     "    a\n", true},

    // It's valid for box, and for neither ref nor val.
    {"  fun box f(s: String tag): this->String iso => s\n", false},

    // It's valid for each capability on its own, and not for all of them.
    {"  fun box f(s: Array[this->String ref]):\n"
     "    (Array[String ref] | Array[String val] | Array[String box])\n"
     "  =>\n"
     "    s\n", false},

    // These are invalid for box too, or for each capability.
    {"  fun box f(s: this->String ref): String val => s\n", false},
    {"  fun box f(s: this->String ref): U8 => s\n", false},

    // There is no `this->` here.
    {"  fun box f(s: String val): String ref => s\n", false}
  };

  for(auto& c : cases)
  {
    for(const char* entity : {"class", "primitive"})
    {
      std::string src = std::string(
        "class Shared[A: String #share]\n"
        "interface Put[A]\n"
        "  fun put(a: A)\n") + entity + " P\n" + c.method;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_error(src.c_str(), "verify"));
      size_t found = 0;

      for(errormsg_t* f = errors_get_first(opt.check.errors); f != NULL;
        f = f->frame)
        found += (strcmp(f->msg, note) == 0) ? 1 : 0;

      EXPECT_EQ(c.has_note ? (size_t)1 : (size_t)0, found);
    }
  }
}

TEST_F(CapSafetyTest,
  ObjectLiteralInPrimitiveBoxMethodAliasingThisArrowRejected)
{
  // The object literal's `this` can be ref, even inside a primitive's method.
  const char* src =
    "primitive P\n"
    "  fun box f(): Any =>\n"
    "    object ref\n"
    "      fun box ret_ok[A: Any #any](x: this->A): this->A =>\n"
    "        let y: this->A = x\n"
    "        y\n"
    "    end";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest,
  TraitDefaultAliasingThisArrowRejectedWhenOnlyPrimitiveProvides)
{
  // A trait's default method is checked in the trait, where `this` can be ref.
  const char* src =
    "trait T\n"
    "  fun box ret_ok[A: Any #any](x: this->A): this->A =>\n"
    "    let y: this->A = x\n"
    "    y\n"
    "primitive P is T";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, FieldlessObjectLiteralKeepsRefForCapturedTypeParam)
{
  // A's constraint holds C's `this`, which can be ref, so a.v can be a Foo ref.
  const char* src =
    "class Foo\n"
    "class Cell[T]\n"
    "  var v: T\n"
    "  new create(v': T) => v = consume v'\n"
    "interface val Conv[A]\n"
    "  fun box conv(a: A): this->Foo trn\n"
    "class C\n"
    "  fun box m[A: Cell[this->Foo ref] ref](): Conv[A] =>\n"
    "    object val is Conv[A]\n"
    "      fun box conv(a: A): this->Foo trn => a.v\n"
    "    end";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, CapturelessLambdaKeepsRefForCapturedTypeParam)
{
  const char* src =
    "class Foo\n"
    "class Cell[T]\n"
    "  var v: T\n"
    "  new create(v': T) => v = consume v'\n"
    "class C\n"
    "  fun box m[A: Cell[this->Foo ref] ref](): {box(A): this->Foo trn} val =>\n"
    "    {box(a: A): this->Foo trn => a.v}";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, CapturelessLambdaKeepsRefForGuardNarrowing)
{
  // The narrowing of A holds C's `this`, which can be ref, so a.get() can be
  // Foo ref inside the lambda.
  const char* src =
    "class Foo\n"
    "interface Getter[T]\n"
    "  fun ref get(): T\n"
    "class C[A: Any ref]\n"
    "  fun box m(g: A): U8 iftype A <: Getter[this->Foo ref] ref =>\n"
    "    let k = {box(a: A): this->Foo trn => a.get()}\n"
    "    1\n"
    "  fun box m(g: A): U8 => 0";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, ViewpointHintOnBoundTypeParamFieldReadThroughBox)
{
  // Y is bounded by X, so Y and X are compared directly, and the frame names
  // them, not X's constraint.
  const char* src =
    "class C[X: Any ref, Y: X]\n"
    "  var h: X\n"
    "  var g: Y\n"
    "  new create(h': X, g': Y) =>\n"
    "    h = consume h'\n"
    "    g = consume g'\n"
    "  fun ref r(o: C[X, Y] box) =>\n"
    "    h = o.g\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "viewpoint-adapts field and method types",
    "Y box is not a subtype of X ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, TypeParamFieldReadThroughBoxAsResultNamesTypeParam)
{
  const char* src =
    "class C[T: Any #read]\n"
    "  var g: T\n"
    "  new create(g': T) => g = g'\n"
    "  fun q(o: C[T] box): T => o.g\n";

  const char* errs[] = { "function body isn't the result type", NULL };
  const char* frame0[] = {
    "function return type: T #read",
    "function body type: box->T #read",
    "T box is not a subtype of T ref: when the type argument is ref, box is "
      "not a subcap of ref",
    "box->T #read is not a subtype of T #read: "
      "box->T ref is not a subtype of T ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, UnrelatedTypeParamsWithConcreteConstraintsKeepReason)
{
  // A and U are different type parameters, but U's constraint is a concrete
  // type, so A could still be a subtype of U. The capability is what fails.
  const char* src =
    "class C\n"
    "  fun bad[A: String ref, U: String val](a: A): U => a\n";

  const char* errs[] = { "function body isn't the result type", NULL };
  const char* frame0[] = {
    "function return type: U val",
    "function body type: A ref",
    "String ref is not a subtype of String val: ref is not a subcap of val",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, IsoTypeParamAssignmentSuggestsConsume)
{
  const char* src =
    "class C[T: Any iso]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "  fun ref q(x: T) =>\n"
    "    f = x\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "T iso is not a subtype of T iso ^: iso is not a subcap of iso^",
    "Perhaps you meant to consume this variable",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, AliasedIsoCannotAutoRecoverToRef)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun ref mutate() => x = 1\n"
    "class Test\n"
    "  fun f() =>\n"
    "    let a: C iso = C\n"
    "    let b = a\n"
    "    b.mutate()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AliasedTrnCannotAutoRecoverToRef)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 0\n"
    "  new trn create() => None\n"
    "  fun ref mutate() => x = 1\n"
    "class Test\n"
    "  fun f() =>\n"
    "    let a: C trn = C\n"
    "    let b = a\n"
    "    b.mutate()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AliasedIsoInIntersectionCannotAutoRecover)
{
  // Each iso! member is a tag, so the call can't recover the receiver.
  const char* src =
    "trait T1\n"
    "  fun ref set(x': U64) => None\n"
    "trait T2\n"
    "class Test\n"
    "  fun f(b: (T1 iso & T2 iso)) =>\n"
    "    let x: (T1 iso! & T2 iso!) = b\n"
    "    x.set(1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AliasedTrnInIntersectionCannotAutoRecover)
{
  // Each trn! member is a box, so the call can't recover the receiver.
  const char* src =
    "trait T1\n"
    "  fun ref set(x': U64) => None\n"
    "trait T2\n"
    "class Test\n"
    "  fun f(b: (T1 trn & T2 trn)) =>\n"
    "    let x: (T1 trn! & T2 trn!) = b\n"
    "    x.set(1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AliasedIsoTypeParamCannotAutoRecover)
{
  const char* src =
    "class Box\n"
    "  var x: U64 = 0\n"
    "  fun ref zero() => x = 0\n"
    "class Test[T: Box iso]\n"
    "  fun f(t: T!) => t.zero()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AliasedTrnTypeParamCannotAutoRecover)
{
  const char* src =
    "class Box\n"
    "  var x: U64 = 0\n"
    "  fun ref zero() => x = 0\n"
    "class Test[T: Box trn]\n"
    "  fun f(t: T!) => t.zero()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, IsoFieldInBoxMethodCannotAutoRecover)
{
  // The field is this->Box iso, which is a tag when this is box.
  const char* src =
    "class Box\n"
    "  fun box peek() => None\n"
    "class Test\n"
    "  var b: Box iso = recover iso Box end\n"
    "  fun box f() => b.peek()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, IsoFieldInBoxMethodCannotAutoRecoverInChain)
{
  // A chain drops the method's result, so using the chain's value doesn't
  // prevent auto-recovery.
  const char* src =
    "class Box\n"
    "  fun box peek() => None\n"
    "class Test\n"
    "  var b: Box iso = recover iso Box end\n"
    "  fun box f() =>\n"
    "    let t: Box tag = b.>peek()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, IsoUnionFieldInBoxMethodCannotAutoRecover)
{
  const char* src =
    "class Box\n"
    "  fun box peek() => None\n"
    "class Other\n"
    "  fun box peek() => None\n"
    "class Test\n"
    "  var b: (Box iso | Other iso) = recover iso Box end\n"
    "  fun box f() => b.peek()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, IsoCaptureInLambdaCannotAutoRecover)
{
  // A lambda's apply is a box method by default.
  const char* src =
    "class Box\n"
    "  fun box peek() => None\n"
    "class Test\n"
    "  fun f() =>\n"
    "    let b: Box iso = recover iso Box end\n"
    "    let l = {()(b = consume b) => b.peek() }\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, IsoCaptureInRefLambdaAutoRecovers)
{
  const char* src =
    "class Box\n"
    "  fun box peek() => None\n"
    "class Test\n"
    "  fun f() =>\n"
    "    let b: Box iso = recover iso Box end\n"
    "    let l = {ref()(b = consume b) => b.peek() }\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NestedViewpointCannotAutoRecover)
{
  const char* src =
    "class Box\n"
    "  fun box peek() => None\n"
    "class Test[A: Con #read]\n"
    "  fun box f(b: this->(A->Box iso)) => b.peek()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AliasedOriginViewpointCannotAutoRecover)
{
  // trn! is box, and box->iso is tag.
  const char* src =
    "class Box\n"
    "  fun box peek() => None\n"
    "class Test[A: Con trn, B: Box iso]\n"
    "  fun f(b: A!->B) => b.peek()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AliasedIsoIsNotAViewpoint)
{
  // iso! is tag, which has no viewpoint.
  const char* src =
    "class Box\n"
    "  var x: U64 = 0\n"
    "  fun ref zero() => x = 0\n"
    "class Test[A: Con iso]\n"
    "  fun f(b: A!->Box ref) => b.zero()\n";

  const char* errs[] = { "A iso ! can't be a viewpoint, because it can be a tag", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, RefThroughAliasedTrnViewpointCannotAutoRecover)
{
  // trn! is box, and box->ref is box.
  const char* src =
    "class Box\n"
    "  var x: U64 = 0\n"
    "  fun ref zero() => x = 0\n"
    "class Test[A: Con trn]\n"
    "  fun f(b: A!->Box ref) => b.zero()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, ViewpointTypeAliasReceiverErrorShowsAlias)
{
  const char* src =
    "class Box\n"
    "  fun box peek() => None\n"
    "type V[A: Any #read] is A->Box iso\n"
    "class Test\n"
    "  fun f[A: Con #read](b: V[A]) => b.peek()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: V[A #read] (which becomes 'Box tag' in this context)",
    "target type: Box box",
    "Box tag is not a subtype of Box box",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, IsolatedViewpointsAutoRecoverToRef)
{
  // Each viewpoint adapts to iso or trn, so the receiver is recovered.
  const char* src =
    "class Box\n"
    "  var x: U64 = 0\n"
    "  fun box peek() => None\n"
    "  fun ref zero() => x = 0\n"
    "  fun ref set(x': U64) => x = x'\n"
    "class Test[A: Con trn, I: Box iso, T: Box trn, R: Box ref]\n"
    "  fun f(a: iso->R, b: A->I, c: trn->T, d: trn->R) =>\n"
    "    a.zero()\n"
    "    b.set(1)\n"
    "    c.>zero().>peek()\n"
    "    d.zero()\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, IsoFieldInTrnAndRefMethodsAutoRecovers)
{
  // trn->iso and ref->iso are iso.
  const char* src =
    "class Box\n"
    "  var x: U64 = 0\n"
    "  fun box peek() => None\n"
    "  fun ref zero() => x = 0\n"
    "class Test\n"
    "  var b: Box iso = recover iso Box end\n"
    "  fun trn f() =>\n"
    "    b.peek()\n"
    "    b.zero()\n"
    "  fun ref g() =>\n"
    "    b.peek()\n"
    "    b.zero()\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, RefMethodOnIsoFieldInBoxMethodExplainsViewpoint)
{
  const char* src =
    "class Box\n"
    "  var x: U64 = 0\n"
    "  fun ref zero() => x = 0\n"
    "class Test\n"
    "  var b: Box iso = recover iso Box end\n"
    "  fun box f() => b.zero()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: this->Box iso (which becomes 'Box tag' in this context)",
    "target type: Box ref",
    "Box tag is not a subtype of Box ref",
    "you are trying to change state in a box function",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, RefMethodOnTrnFieldInBoxMethodExplainsViewpoint)
{
  const char* src =
    "class Box\n"
    "  var x: U64 = 0\n"
    "  fun ref zero() => x = 0\n"
    "class Test\n"
    "  var b: Box trn = recover trn Box end\n"
    "  fun box f() => b.zero()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: this->Box trn (which becomes 'Box box' in this context)",
    "target type: Box ref",
    "Box box is not a subtype of Box ref",
    "you are trying to change state in a box function",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, EachMemberOfAUnionReceiverRecovers)
{
  // An A iso can recover, and a B box doesn't have to.
  auto src = [](const char* method, const char* result)
  {
    return std::string(
      "class A\n"
      "  fun box size(): U8 => 1\n"
      "  fun box me(): this->A => this\n"
      "class B\n"
      "  fun box size(): U8 => 2\n"
      "  fun box me(): this->B => this\n"
      "primitive P\n"
      "  fun f(x: (A iso | B box)): ") + result + " => x." + method + "()\n";
  };

  TEST_COMPILE(src("size", "U8").c_str());
  const char* errs[] = {"receiver type is not a subtype of target type", NULL};
  DO(test_expected_errors(src("me", "Any box").c_str(), "expr", errs));
}

namespace
{
  const char* const captured_change =
    "you are trying to change state that was captured in a box function; this "
    "would be possible if that function were ref";
  const char* const both_change =
    "you are trying to change state that was captured in a box function; this "
    "would be possible if that function and the one that changes the state were "
    "both ref";
  const char* const own_change =
    "you are trying to change state in a box function; this would be possible "
    "in a ref function";
  const char* const captured_value =
    "the value was captured in a box function; it would fit if that function "
    "were ref";
  const char* const both_value =
    "the value was captured in a box function; it would fit if that function "
    "and the one that reads the value were both ref";
  const char* const own_value =
    "the value is read in a box function; it would fit if the function were "
    "ref";
  const char* const captured_write =
    "the object was captured in a box function; this would be possible if that "
    "function were ref";
  const char* const both_write =
    "the object was captured in a box function; this would be possible if that "
    "function and the one that writes the field were both ref";
  const char* const also_ref =
    "this receiver capability would also have to be ref";

  struct RefChangeNote
  {
    const char* msg;
    // The note is at the first `at` in the program.
    const char* at;
  };

  struct RefChangeCase
  {
    const char* name;
    // Members to add to the class Foo in ref_change_program.
    const char* members;
    const char* error;
    std::vector<RefChangeNote> notes;
    // Replacements that make every box method that matters ref.
    std::vector<std::pair<const char*, const char*>> change;
  };

  void PrintTo(const RefChangeCase& c, std::ostream* out)
  {
    *out << c.name;
  }

  const char* const not_receiver = "receiver type is not a subtype";
  const char* const not_left = "right side must be a subtype";
  const char* const not_argument = "argument not assignable";

  // `fun foo()` is the method around the literal, and `fun apply() /*box*/` is
  // the one that a lambda for `take_box` gets its receiver capability from.
  std::string ref_change_program(const std::string& members)
  {
    return
      "interface RefFun\n"
      "  fun ref apply()\n"
      "interface BoxFun\n"
      "  fun apply()\n"
      "class Inner\n"
      "  var x: U8 = 0\n"
      "  fun ref change() => None\n"
      "class Holder[A]\n"
      "  fun ref clear() => None\n"
      "class Sub\n"
      "  var d: Inner = Inner\n"
      "class Outer\n"
      "  let sub: Sub trn = recover Sub end\n"
      "class TakesRef\n"
      "  fun take(i: Inner ref) => None\n"
      "class TakesVal\n"
      "  fun take(i: Inner val) => None\n"
      "class Foo\n"
      "  let bar: Inner = Inner\n"
      "  let outer: Outer = Outer\n"
      "  let gone: Inner iso = recover Inner end\n"
      "  fun take_ref(f: RefFun) => None\n"
      "  fun take_box(f: BoxFun) => None\n"
      "  fun take_inner(i: Inner ref) => None\n" + members +
      "primitive P\n"
      "  fun foo(b: this->Inner ref, f: Foo box) =>\n"
      "    f.take_ref({() => b.change()})\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
  }

  std::string without_primitive(std::string src)
  {
    size_t at = src.find("primitive P\n");
    size_t end = src.find("actor Main\n");
    return src.erase(at, end - at);
  }

  void line_and_pos(const std::string& src, const char* at, size_t* line,
    size_t* pos)
  {
    size_t found = src.find(at);
    ASSERT_NE(std::string::npos, found) << at;
    *line = 1 + std::count(src.begin(), src.begin() + found, '\n');
    size_t start = src.rfind('\n', found);
    *pos = found - start;
  }
}

class RefChangeTest : public PassTest,
  public testing::WithParamInterface<RefChangeCase>
{};

// The error has the notes of the case, where they belong, and no other note
// that names a change.
TEST_P(RefChangeTest, NamesTheChange)
{
  std::string src = without_primitive(ref_change_program(GetParam().members));
  DO(test_error(src.c_str(), "expr"));
  ASSERT_EQ(1u, errors_get_count(opt.check.errors));

  errormsg_t* e = errors_get_first(opt.check.errors);
  EXPECT_NE(nullptr, strstr(e->msg, GetParam().error)) << e->msg;

  size_t count = 0;

  for(errormsg_t* f = e->frame; f != nullptr; f = f->frame)
  {
    if((strstr(f->msg, "would be possible") == nullptr) &&
      (strstr(f->msg, "would fit") == nullptr) &&
      (strstr(f->msg, "have to be ref") == nullptr))
      continue;

    ASSERT_LT(count, GetParam().notes.size()) << f->msg;
    const RefChangeNote& note = GetParam().notes[count++];
    size_t line = 0;
    size_t pos = 0;
    DO(line_and_pos(src, note.at, &line, &pos));
    EXPECT_STREQ(note.msg, f->msg);
    EXPECT_EQ(line, f->line) << f->msg;
    EXPECT_EQ(pos, f->pos) << f->msg;
  }

  EXPECT_EQ(GetParam().notes.size(), count);
}

// The program compiles with the change exactly if the error names one.
TEST_P(RefChangeTest, TheChangeWorksIfItIsNamed)
{
  std::string members(GetParam().members);

  for(const auto& change : GetParam().change)
  {
    size_t at = members.find(change.first);
    ASSERT_NE(std::string::npos, at) << change.first;
    members.replace(at, strlen(change.first), change.second);
  }

  std::string src = without_primitive(ref_change_program(members));

  if(GetParam().notes.empty())
    DO(test_error(src.c_str(), "expr"));
  else
    DO(test_compile(src.c_str(), "expr"));
}

#define FOO_REF {"fun foo()", "fun ref foo()"}
#define LAMBDA_REF {"take_box(", "take_ref("}

INSTANTIATE_TEST_SUITE_P(Literals, RefChangeTest, testing::Values(
  RefChangeCase{"RefLambda",
    "  fun foo() => take_ref({() => bar.change()})\n", not_receiver,
    {{captured_change, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"BoxLambda",
    "  fun foo() => take_box({() => bar.change()})\n", not_receiver,
    {{both_change, "fun foo()"}, {also_ref, "fun apply()"}},
    {FOO_REF, LAMBDA_REF}},
  RefChangeCase{"ObjectLiteral",
    "  fun foo() =>\n"
    "    object ref\n"
    "      fun ref go() => bar.change()\n"
    "    end\n", not_receiver,
    {{captured_change, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"NestedLambda",
    "  fun foo() => take_ref({() => let f = {ref () => bar.change()}})\n",
    not_receiver, {{captured_change, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"CaptureList",
    "  fun foo() => take_ref({()(x = bar) => x.change()})\n", not_receiver,
    {{captured_change, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"PartialApplicationInALambda",
    "  fun foo() => take_ref({() => let f = bar~change()})\n", not_receiver,
    {{captured_change, "fun foo()"}}, {FOO_REF}},
  // The captured value is ref already, and only its type argument depends on
  // the method around the lambda.
  RefChangeCase{"OnlyTheLambdaHasToBeRef",
    "  fun foo(h: Holder[this->Inner ref] ref) =>\n"
    "    take_box({() => h.clear()})\n", not_receiver,
    {{own_change, "fun apply()"}}, {LAMBDA_REF}},
  RefChangeCase{"TypedCapture",
    "  fun foo() => take_ref({()(x: Inner ref = bar) => x.change()})\n",
    not_left, {{own_value, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"Assignment",
    "  fun foo() => let x: Inner ref = bar\n", not_left,
    {{own_value, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"AssignmentInARefLambda",
    "  fun foo() => take_ref({() => let x: Inner ref = bar})\n", not_left,
    {{captured_value, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"AssignmentInABoxLambda",
    "  fun foo() => take_box({() => let x: Inner ref = bar})\n", not_left,
    {{both_value, "fun foo()"}, {also_ref, "fun apply()"}},
    {FOO_REF, LAMBDA_REF}},
  RefChangeCase{"Argument",
    "  fun foo() => take_inner(bar)\n", not_argument,
    {{own_value, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"ArgumentInALambda",
    "  fun foo() => take_ref({()(f = this) => f.take_inner(bar)})\n",
    not_argument, {{captured_value, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"Result",
    "  fun foo(): Inner ref => bar\n", "function body isn't the result type",
    {{own_value, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"Return",
    "  fun foo(): Inner ref => if true then return bar end; Inner\n",
    "returned value isn't the return type",
    {{own_value, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"FieldWriteInARefLambda",
    "  fun foo() => take_ref({() => bar.x = 1})\n", "left side is immutable",
    {{captured_write, "fun foo()"}}, {FOO_REF}},
  RefChangeCase{"FieldWriteInABoxLambda",
    "  fun foo() => take_box({() => bar.x = 1})\n", "left side is immutable",
    {{both_write, "fun foo()"}, {also_ref, "fun apply()"}},
    {FOO_REF, LAMBDA_REF}}),
  [](const testing::TestParamInfo<RefChangeCase>& info)
  {
    return std::string(info.param.name);
  });

// A ref method wouldn't help, or the method can't be ref.
INSTANTIATE_TEST_SUITE_P(NoChange, RefChangeTest, testing::Values(
  RefChangeCase{"IsoReceiver",
    "  fun foo() => take_ref({() => gone.change()})\n", not_receiver, {},
    {FOO_REF}},
  RefChangeCase{"AssignmentToIso",
    "  fun foo() => let x: Inner iso = bar\n", not_left, {}, {FOO_REF}},
  RefChangeCase{"AssignmentOfIso",
    "  fun foo() => take_ref({() => let x: Inner ref = gone})\n", not_left, {},
    {FOO_REF}},
  // Only a box method can have `this->` in its signature.
  RefChangeCase{"ThisInTheSignature",
    "  fun foo(i: this->Inner ref) => let x: Inner ref = i\n", not_left, {},
    {{"fun foo(", "fun ref foo("}}},
  RefChangeCase{"ThisInTheBody",
    "  fun foo() => let i: this->Inner = bar; let x: Inner ref = i\n", not_left,
    {}, {FOO_REF}},
  RefChangeCase{"CapturedThisInTheBody",
    "  fun foo() => let i: this->Inner = bar; take_ref({() => i.change()})\n",
    not_receiver, {}, {FOO_REF}},
  RefChangeCase{"ReceiverWithThisInTheSignature",
    "  fun foo(i: this->Inner ref) => i.change()\n", not_receiver, {},
    {{"fun foo(", "fun ref foo("}}},
  // A trn object can't hold a ref value.
  RefChangeCase{"FieldWriteOfAValueThatDoesNotFit",
    "  fun foo(d: Inner) => take_ref({() => outer.sub.d = d})\n",
    "left side is immutable", {}, {{"fun foo(", "fun ref foo("}}},
  // The argument has to fit both members.
  RefChangeCase{"ArgumentOfAUnionThatTakesTwoTypes",
    "  fun foo(u: (TakesRef | TakesVal)) => u.take(bar)\n", not_argument, {},
    {{"fun foo(", "fun ref foo("}}},
  RefChangeCase{"CapturedThisInTheSignature",
    "  fun foo(i: this->Inner ref) => take_ref({() => i.change()})\n",
    not_receiver, {}, {{"fun foo(", "fun ref foo("}}},
  RefChangeCase{"LambdaInARecover",
    "  fun foo() => let f = recover {ref () => bar.change()} end\n",
    not_receiver, {}, {FOO_REF}}),
  [](const testing::TestParamInfo<RefChangeCase>& info)
  {
    return std::string(info.param.name);
  });

#undef FOO_REF
#undef LAMBDA_REF

TEST_F(CapSafetyTest, FFIArgumentErrorInABoxFunctionSuggestsRef)
{
  const char* src =
    "use @take[None](i: Inner ref)\n"
    "class Inner\n"
    "class Foo\n"
    "  let bar: Inner = Inner\n"
    "  fun foo() => @take(bar)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_error(src, "expr"));

  size_t count = 0;
  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != nullptr;
    f = f->frame)
  {
    if(strcmp(f->msg, own_value) == 0)
    {
      count++;
      EXPECT_EQ(5u, f->line);
    }
  }
  EXPECT_EQ(1u, count);
}

// A primitive's method is never ref.
TEST_F(CapSafetyTest, CapturedStateErrorInAPrimitiveDoesNotSuggestRef)
{
  std::string src = ref_change_program("");
  DO(test_error(src.c_str(), "expr"));
  errormsg_t* e = errors_get_first(opt.check.errors);
  EXPECT_NE(nullptr, strstr(e->msg, not_receiver));

  for(errormsg_t* f = e->frame; f != nullptr; f = f->frame)
    EXPECT_EQ(nullptr, strstr(f->msg, "would be possible")) << f->msg;
}

// A _final method must be box.
TEST_F(CapSafetyTest, CapturedStateErrorInFinalDoesNotSuggestRef)
{
  for(const char* body : {"let f = {ref () => bar.change()}",
    "let f = {ref () => let x: Inner ref = bar}", "let x: Inner ref = bar"})
  {
    SCOPED_TRACE(body);
    std::string src = std::string(
      "class Inner\n"
      "  fun ref change() => None\n"
      "actor Main\n"
      "  let bar: Inner = Inner\n"
      "  new create(env: Env) => None\n"
      "  fun _final() => ") + body + "\n";
    DO(test_error(src.c_str(), "expr"));

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != nullptr;
      f = f->frame)
    {
      EXPECT_EQ(nullptr, strstr(f->msg, "would be possible")) << f->msg;
      EXPECT_EQ(nullptr, strstr(f->msg, "would fit")) << f->msg;
    }
  }
}

TEST_F(CapSafetyTest, ReceiverErrorHintNamesAChangeThatWorks)
{
  const char* sendable =
    "this would be possible if the arguments and return value were all "
    "sendable";
  const char* ref_fun =
    "you are trying to change state in a box function; this would be possible "
    "in a ref function";
  const char* both =
    "you are trying to change state in a box function; this would be possible "
    "in a ref function if the arguments and return value were all sendable";

  struct
  {
    const char* body;
    const char* hint;
    const char* fixed;
  } cases[] = {
    // The receiver doesn't depend on `this`.
    {"fun box f(b: Box iso, r: R ref) => b.put(r)", sendable,
      "fun box f(b: Box iso, r: R val) => b.put_val(r)"},
    {"fun ref f(b: Box iso, r: R ref) => b.put(r)", sendable,
      "fun ref f(b: Box iso, r: R val) => b.put_val(r)"},
    {"fun box f(b: Box iso, r: R ref) => b.>put(r)", sendable,
      "fun box f(b: Box iso, r: R val) => b.>put_val(r)"},
    {"fun box f(b: Box iso): R ref => b.get()", sendable,
      "fun box f(b: Box iso): R val => b.get_val()"},
    {"fun box f(b: Box trn, r: R ref) => b.put(r)", sendable,
      "fun box f(b: Box trn, r: R val) => b.put_val(r)"},
    {"fun box f(b: Box iso, r: R ref) => b.see(r)", sendable,
      "fun box f(b: Box iso, r: R val) => b.see_val(r)"},
    {"fun ref f(r: R ref) => (recover iso Box end)~put(r)", sendable,
      "fun ref f(r: R val) => (recover iso Box end)~put_val(r)"},
    {"new f(b: Box iso, r: R ref) => b.put(r)", sendable,
      "new f(b: Box iso, r: R val) => b.put_val(r)"},
    {"fun box f(b: Box val, r: R ref) => b.put(r)", NULL, NULL},
    {"fun box f(b: Box box) => b.zero()", NULL, NULL},
    {"fun box f[A: Con #read](b: A->Box ref) => b.zero()", NULL, NULL},
    // A field, seen through `this`.
    {"fun box f() => b_ref.zero()", ref_fun, "fun ref f() => b_ref.zero()"},
    {"fun box f(r: R ref) => b_ref.put(r)", ref_fun,
      "fun ref f(r: R ref) => b_ref.put(r)"},
    {"fun box f() => b_iso.zero()", ref_fun, "fun ref f() => b_iso.zero()"},
    {"fun box f(r: R val) => b_iso.put_val(r)", ref_fun,
      "fun ref f(r: R val) => b_iso.put_val(r)"},
    {"fun box f(r: R ref) => b_iso.put(r)", both,
      "fun ref f(r: R val) => b_iso.put_val(r)"},
    {"fun box f(r: R ref) => b_trn.put(r)", both,
      "fun ref f(r: R val) => b_trn.put_val(r)"},
    {"fun box f(): R ref => b_iso.get()", both,
      "fun ref f(): R val => b_iso.get_val()"},
    {"fun ref f(r: R ref) => b_iso.put(r)", sendable,
      "fun ref f(r: R val) => b_iso.put_val(r)"},
    {"fun box f() => b_val.zero()", NULL, NULL},
    {"fun ref f() => b_val.zero()", NULL, NULL},
    // A local that has the type of a field.
    {"fun box f() =>\n    let b = b_ref\n    b.zero()", ref_fun,
      "fun ref f() =>\n    let b = b_ref\n    b.zero()"},
    // A partial application calls the method on an alias of the receiver.
    {"fun box f(b: Box iso, r: R ref) => b~put(r)", NULL, NULL},
    {"fun box f() => b_iso~zero()", NULL, NULL},
    {"fun box f() => b_ref~zero()", ref_fun, "fun ref f() => b_ref~zero()"},
    // The arguments that it isn't given count too.
    {"fun box g(): this->Box iso^ => recover iso Box end\n"
      "  fun box f() => this.g()~put()", both,
      "fun box g(): this->Box iso^ => recover iso Box end\n"
      "  fun ref f() => this.g()~put_val()"},
    // In a recover expression, a receiver from outside needs sendable arguments
    // and a sendable result.
    {"fun box f(): R val => recover val this.get() end", both,
      "fun ref f(): R val => recover val this.get_val() end"},
    {"fun box f() => recover val this.zero() end", ref_fun,
      "fun ref f() => recover val this.zero() end"},
    // The note about a box function is only for ref methods in box functions.
    {"fun box f() => b_iso.look()", NULL, NULL},
    {"fun val f() => b_ref.zero()", NULL, NULL},
    {"fun val f[A: Box ref](h: Hold[A] val) => h.b.zero()", NULL, NULL}
  };

  for(auto& test : cases)
  {
    std::string prefix =
      "class R\n"
      "  new create() => None\n"
      "  fun box size(): U8 => 0\n"
      "class Box\n"
      "  var r: R ref = R\n"
      "  new create() => None\n"
      "  fun ref zero() => None\n"
      "  fun ref put(r': R ref) => r = r'\n"
      "  fun ref put_val(r': R val) => None\n"
      "  fun ref get(): R ref => r\n"
      "  fun ref get_val(): R val => recover val R end\n"
      "  fun box look() => None\n"
      "  fun box see(r': R ref) => None\n"
      "  fun box see_val(r': R val) => None\n"
      "  fun box size(): U8 => 0\n"
      "class Hold[A: Box ref]\n"
      "  var b: A\n"
      "  new create(b': A) => b = b'\n"
      "class Test\n"
      "  var b_ref: Box ref = Box\n"
      "  var b_iso: Box iso = recover iso Box end\n"
      "  var b_trn: Box trn = recover trn Box end\n"
      "  var b_val: Box val = recover val Box end\n"
      "  fun ref zero() => None\n"
      "  fun ref get(): R ref => R\n"
      "  fun ref get_val(): R val => recover val R end\n"
      "  ";
    std::string src = prefix + test.body + "\n";
    SCOPED_TRACE(src);

    const char* errs[] =
      {"receiver type is not a subtype of target type", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));

    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((errormsg_t*)NULL, e);
    const char* found = NULL;

    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    {
      if((strstr(f->msg, "all sendable") != NULL) ||
        (strstr(f->msg, "trying to change state") != NULL))
      {
        EXPECT_EQ((const char*)NULL, found);
        found = f->msg;
      }
    }

    EXPECT_STREQ(test.hint, found);

    // Reset the compiler state between programs.
    TearDown();
    SetUp();

    if(test.fixed != NULL)
    {
      DO(test_compile((prefix + test.fixed + "\n").c_str(), "expr"));
      TearDown();
      SetUp();
    }
  }
}

// A field's type can be a type parameter. With a #read constraint, the field can
// be val or box in a ref function too.
TEST_F(CapSafetyTest, ReceiverErrorHintForTypeParameterField)
{
  const char* prefix =
    "class Box\n"
    "  fun ref zero() => None\n"
    "class C[A: Box ";
  const char* suffix =
    "]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun ";
  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* hint = "you are trying to change state in a box function; this "
    "would be possible in a ref function";

  std::string src = std::string(prefix) + "ref" + suffix +
    "box f() => item.zero()\n";
  DO(test_expected_errors(src.c_str(), "expr", errs));
  bool found = false;

  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
    f = f->frame)
    found = found || (strcmp(f->msg, hint) == 0);

  ASSERT_TRUE(found);

  TearDown();
  SetUp();
  src = std::string(prefix) + "ref" + suffix + "ref f() => item.zero()\n";
  DO(test_compile(src.c_str(), "expr"));

  TearDown();
  SetUp();
  src = std::string(prefix) + "#read" + suffix + "box f() => item.zero()\n";
  DO(test_expected_errors(src.c_str(), "expr", errs));

  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
    f = f->frame)
    ASSERT_EQ((const char*)NULL, strstr(f->msg, "ref function"));
}

// The value of a primitive is a val in a ref function too.
TEST_F(CapSafetyTest, ReceiverErrorHintInAPrimitiveDoesNotSuggestRef)
{
  const char* src =
    "class Box\n"
    "  fun ref zero() => None\n"
    "primitive P\n"
    "  fun box f(b: this->Box ref) => b.zero()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: this->Box ref (which becomes 'Box box' in this context)",
    "target type: Box ref",
    "Box box is not a subtype of Box ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// A trait's method can have another receiver than a primitive.
TEST_F(CapSafetyTest, ReceiverErrorHintInATraitOfAPrimitiveSuggestsRef)
{
  const char* src =
    "class Box\n"
    "  fun ref zero() => None\n"
    "trait T\n"
    "  fun box b(): this->Box ref\n"
    "  fun box f() => b().zero()\n"
    "primitive P is T\n"
    "  fun box b(): this->Box ref => Box\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
  bool hint = false;

  for(errormsg_t* f = errors_get_first(opt.check.errors); f != NULL;
    f = f->frame)
    hint = hint || (strstr(f->msg, "possible in a ref function") != NULL);

  ASSERT_TRUE(hint);
}

// A _final method must be box.
TEST_F(CapSafetyTest, ReceiverErrorHintInFinalDoesNotSuggestRef)
{
  const char* src =
    "class Box\n"
    "  fun ref zero() => None\n"
    "actor A\n"
    "  var b: Box ref = Box\n"
    "  fun _final() => b.zero()\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: this->Box ref (which becomes 'Box box' in this context)",
    "target type: Box ref",
    "Box box is not a subtype of Box ref",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// `addressof` checks the receiver without a call, so any value of a parameter's
// type counts as an argument.
TEST_F(CapSafetyTest, ReceiverErrorHintForAddressof)
{
  const char* src =
    "use @foo[None](...)\n"
    "class R\n"
    "class Box\n"
    "  fun ref put(r: R ref) => None\n"
    "class Test\n"
    "  fun box f(b: Box iso) => @foo(addressof b.put)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Box iso",
    "target type: Box ref",
    "Box iso is not a subtype of Box ref",
    "this would be possible if the arguments and return value were all "
      "sendable",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// Calls a box method and a ref method through each origin and member capability.
// `table` copies the table in design/PONY_LANGUAGE_DESIGN.md, "Viewpoint
// adaptation maps a member's capability through the origin's capability". Pony
// has no syntax for the iso^ and trn^ origins, so they aren't here.
TEST_F(CapSafetyTest, ViewpointReceiversFollowAdaptationTable)
{
  enum { ISO, TRN, REF, VAL, BOX, TAG, CAP_COUNT };

  // table[origin][member], in the order of the enum. A tag origin is invalid.
  const int table[][CAP_COUNT] = {
    {ISO, ISO, ISO, VAL, TAG, TAG},
    {ISO, TRN, TRN, VAL, BOX, TAG},
    {ISO, TRN, REF, VAL, BOX, TAG},
    {VAL, VAL, VAL, VAL, VAL, TAG},
    {TAG, BOX, BOX, VAL, BOX, TAG}
  };

  // `a` is the constraint of the type parameter A.
  struct { const char* name; const char* a; std::vector<int> caps; }
    origins[] =
  {
    {"iso", "Any", {ISO}}, {"trn", "Any", {TRN}}, {"ref", "Any", {REF}},
    {"val", "Any", {VAL}}, {"box", "Any", {BOX}},
    {"this", "Any", {REF, VAL, BOX}},
    {"A", "Con iso", {ISO}}, {"A", "Con trn", {TRN}}, {"A", "Con ref", {REF}},
    {"A", "Con val", {VAL}}, {"A", "Con box", {BOX}},
    {"A", "Con #read", {REF, VAL, BOX}}
  };

  struct { const char* name; std::vector<int> caps; } members[] = {
    {"iso", {ISO}}, {"trn", {TRN}}, {"ref", {REF}}, {"val", {VAL}},
    {"box", {BOX}}, {"tag", {TAG}}, {"#read", {REF, VAL, BOX}},
    {"#share", {VAL, TAG}}, {"#send", {ISO, VAL, TAG}},
    {"#alias", {REF, VAL, BOX, TAG}},
    {"#any", {ISO, TRN, REF, VAL, BOX, TAG}}
  };

  std::string prelude =
    "class Box\n"
    "  fun box peek() => None\n"
    "  fun ref zero() => None\n";
  std::string valid = prelude;
  std::string invalid = prelude;
  std::vector<std::string> rejected;
  int id = 0;

  for(auto& origin : origins)
  {
    for(auto& member : members)
    {
      bool box_ok = true;
      bool ref_ok = true;

      for(int o : origin.caps)
      {
        for(int m : member.caps)
        {
          int cap = table[o][m];
          box_ok = box_ok && (cap != TAG);
          ref_ok = ref_ok && ((cap == ISO) || (cap == TRN) || (cap == REF));
        }
      }

      for(bool is_box : {true, false})
      {
        bool ok = is_box ? box_ok : ref_ok;
        std::string test = std::string("[A: ") + origin.a + ", B: Box " +
          member.name + "] fun box f(b: " + origin.name + "->B) => b." +
          (is_box ? "peek" : "zero") + "()";
        (ok ? valid : invalid) += "class C" + std::to_string(id++) + test + "\n";

        if(!ok)
          rejected.push_back(test);
      }
    }
  }

  TEST_COMPILE(valid.c_str());
  TEST_ERROR(invalid.c_str());

  // Each call is on its own line, after the three lines of the prelude.
  errormsg_t* e = errors_get_first(opt.check.errors);
  size_t line = 4;

  for(auto& test : rejected)
  {
    ASSERT_NE((void*)NULL, e) << test;
    ASSERT_EQ(line++, e->line) << test;
    ASSERT_STREQ("receiver type is not a subtype of target type", e->msg);
    e = e->next;
  }

  ASSERT_EQ((void*)NULL, e);
}

TEST_F(CapSafetyTest, InfixIsoFieldReceiverIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  var f: Item iso = Item\n"
    "  fun ref bad(): Bool => f == 1\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Item iso!",
    "target type: Item box^",
    "Item iso! is not a subtype of Item box^",
    "an infix operator aliases its receiver before evaluating the right operand",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ExplicitCallOnIsoFieldStillAutoRecovers)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: Item box): Bool => true\n"
    "class Holder\n"
    "  var f: Item iso = Item\n"
    "  fun ref ok(): Bool => f.eq(Item)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, InfixEphemeralConsumeReceiverStaysEphemeral)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun iso eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun ok(a: Item iso): Bool => consume a == 1\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, InfixUnmodifiedIsoParamStaysUnaliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: Item box): Bool => true\n"
    "class Holder\n"
    "  fun ok(a: Item iso): Bool => a == Item\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, InfixConsumedIsoParamIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun bad(a: Item iso): Bool =>\n"
    "    a == (let y: Item iso = consume a; let _ = consume y; 1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Item iso!",
    "target type: Item box^",
    "Item iso! is not a subtype of Item box^",
    "this would be possible if the subcap were more ephemeral",
    "an infix operator aliases its receiver before evaluating the right operand",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, InfixUnmodifiedIsoLocalStaysUnaliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: Item box): Bool => true\n"
    "class Holder\n"
    "  fun ok(): Bool =>\n"
    "    let x: Item iso = Item\n"
    "    (x) == Item\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, InfixConsumedIsoLocalIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun bad(): Bool =>\n"
    "    let x: Item iso = Item\n"
    "    x == (let y: Item iso = consume x; let _ = consume y; 1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Item iso!",
    "target type: Item box^",
    "Item iso! is not a subtype of Item box^",
    "this would be possible if the subcap were more ephemeral",
    "an infix operator aliases its receiver before evaluating the right operand",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, InfixReassignedIsoLocalIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun bad(): Bool =>\n"
    "    var x: Item iso = Item\n"
    "    x == (let old: Item iso = (x = Item); let _ = consume old; 1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Item iso!",
    "target type: Item box^",
    "Item iso! is not a subtype of Item box^",
    "this would be possible if the subcap were more ephemeral",
    "an infix operator aliases its receiver before evaluating the right operand",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, InfixAddressofIsoLocalIsAliased)
{
  const char* src =
    "use @take[None](p: Pointer[Item iso] tag)\n"
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun bad(): Bool =>\n"
    "    var x: Item iso = Item\n"
    "    x == (@take(addressof x); 1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Item iso!",
    "target type: Item box^",
    "Item iso! is not a subtype of Item box^",
    "this would be possible if the subcap were more ephemeral",
    "an infix operator aliases its receiver before evaluating the right operand",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, InfixTrnFieldViewpointAdaptsAsBoxNotRef)
{
  const char* src =
    "class Inner\n"
    "  var n: U64 = 0\n"
    "class Boxed\n"
    "  var inner: Inner = Inner\n"
    "  new trn create() => None\n"
    "  fun box add(x: U64): this->Inner => inner\n"
    "class Holder\n"
    "  var b: Boxed trn = Boxed\n"
    "  fun ref bad() =>\n"
    "    let s: Inner ref = b + (let v: Boxed val = (b = Boxed); 1)\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, InfixModifiedTrnLocalViewpointAdaptsAsBoxNotRef)
{
  const char* src =
    "class Inner\n"
    "  var n: U64 = 0\n"
    "class Boxed\n"
    "  var inner: Inner = Inner\n"
    "  new trn create() => None\n"
    "  fun box add(x: U64): this->Inner => inner\n"
    "class Holder\n"
    "  fun bad() =>\n"
    "    var b: Boxed trn = Boxed\n"
    "    let s: Inner ref = b + (let v: Boxed val = (b = Boxed); 1)\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, InfixCallableTrnFieldViewpointAdaptsAsBoxNotRef)
{
  const char* src =
    "class Inner\n"
    "  var n: U64 = 0\n"
    "class Callable\n"
    "  var inner: Inner = Inner\n"
    "  new trn create() => None\n"
    "  fun box apply(x: U64): this->Inner => inner\n"
    "class HasAdd\n"
    "  var add: Callable trn = Callable\n"
    "  fun ref bad() =>\n"
    "    let s: Inner ref = this + (let v: Callable val = (add = Callable); 1)\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, InfixObjectLiteralFieldIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun bad(): Any =>\n"
    "    object\n"
    "      var f: Item iso = Item\n"
    "      let b: Bool = f == 1\n"
    "    end\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Item iso!",
    "target type: Item box^",
    "Item iso! is not a subtype of Item box^",
    "an infix operator aliases its receiver before evaluating the right operand",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, InfixThisNotFalselyAliasedByInnerObjectConsumeThis)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: Bool): Bool => that\n"
    "  fun iso ok(): Bool =>\n"
    "    this == (\n"
    "      let o = object\n"
    "        fun iso m() => consume this\n"
    "      end\n"
    "      true)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, InfixThisConsumedInRhsIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "  fun iso bad(): Bool =>\n"
    "    this == (let y: Item iso = consume this; let _ = consume y; 1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Item iso!",
    "target type: Item box^",
    "Item iso! is not a subtype of Item box^",
    "this would be possible if the subcap were more ephemeral",
    "an infix operator aliases its receiver before evaluating the right operand",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, InfixUnionKeepsEphemeralMemberAndAliasesNonEphemeral)
{
  const char* src =
    "class A\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(y: U64): Bool => true\n"
    "class B\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(y: U64): Bool => true\n"
    "class Holder\n"
    "  var b: B iso = B\n"
    "  fun ref bad(c: Bool): Bool =>\n"
    "    (if c then A else b end) == 1\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: (A iso^ | B iso!)",
    "target type: (A box^ | B box^)",
    "B iso! is not a subtype of A box^",
    "B iso! is not a subtype of B box^",
    "B iso! is not a subtype of any element of (A box^ | B box^)",
    "not every element of (A iso^ | B iso!) is a subtype of (A box^ | B box^)",
    "an infix operator aliases its receiver before evaluating the right operand",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, InfixMixedEphemeralAndTrnUnionCompilesBothOrders)
{
  const char* src =
    "class NonSendable\n"
    "  var v: U64 = 0\n"
    "class A\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(y: NonSendable ref): Bool => true\n"
    "class B\n"
    "  var x: U64 = 0\n"
    "  new trn create() => None\n"
    "  fun box eq(y: NonSendable ref): Bool => true\n"
    "class Holder\n"
    "  var b: B trn = B\n"
    "  fun ref ok1(c: Bool, n: NonSendable ref): Bool =>\n"
    "    (if c then A else b end) == n\n"
    "  fun ref ok2(c: Bool, n: NonSendable ref): Bool =>\n"
    "    (if c then b else A end) == n\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, InfixEphemeralUnionReceiverStaysEphemeral)
{
  const char* src =
    "class A\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun iso eq(y: U64): Bool => true\n"
    "class B\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun iso eq(y: U64): Bool => true\n"
    "class Holder\n"
    "  fun ok(c: Bool): Bool =>\n"
    "    (if c then A else B end) == 1\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, InfixTupleLhsReassignedIsoLocalIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun bad(): Bool =>\n"
    "    var x: Item iso = Item\n"
    "    x == ((x, _) = (Item, U64(1)); 1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, InfixRhsObjectFieldInitConsumesLocalIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun bad(): Bool =>\n"
    "    let x: Item iso = Item\n"
    "    x == (let o = object\n"
    "      let saved: Item iso = consume x\n"
    "    end\n"
    "    let _ = o\n"
    "    1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, InfixRhsLambdaCaptureConsumesLocalIsAliased)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun box eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  fun bad(): Bool =>\n"
    "    let x: Item iso = Item\n"
    "    x == (let f = {()(saved = consume x) => None}\n"
    "    let _ = f\n"
    "    1)\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, InfixAliasingNoteOmittedForUnrelatedCapError)
{
  const char* src =
    "class Item\n"
    "  var x: U64 = 0\n"
    "  new trn create() => None\n"
    "  fun iso eq(that: U64): Bool => true\n"
    "class Holder\n"
    "  var f: Item trn = Item\n"
    "  fun ref bad(): Bool => f == 1\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: Item trn!",
    "target type: Item iso^",
    "Item trn! is not a subtype of Item iso^",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, HeterogeneousSelfAliasingArrayLiteralCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(): Array[(U32 | String)] =>\n"
    "    [U32(1); \"hello\"]\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad(i: Boxed trn, t: String trn) =>\n"
    "    i.f = t\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  const char* frame0[] = {
    "right side type: String trn",
    "left side type: Boxed trn",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));

  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ("right side type: String trn", err->frame->msg);
  EXPECT_EQ(5u, err->frame->line);
}

TEST_F(CapSafetyTest, WriteConsumedTrnToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok(i: Boxed trn, t: String trn) =>\n"
    "    i.f = consume t\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, WriteUnconsumedTrnToTrnTagField)
{
  // The unadapted field type (tag) is safe to write into a trn receiver.
  const char* src =
    "class Boxed\n"
    "  var f: String tag = \"\"\n"
    "class C\n"
    "  fun ok(i: Boxed trn, t: String trn) =>\n"
    "    i.f = t\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnToNestedTrnBoxField)
{
  const char* src =
    "class Inner\n"
    "  var f: String box = \"\"\n"
    "class Outer\n"
    "  var a: Inner ref = Inner\n"
    "class C\n"
    "  fun bad(i: Outer trn, t: String trn) =>\n"
    "    i.a.f = t\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnToNestedTrnBoxField)
{
  const char* src =
    "class Inner\n"
    "  var f: String box = \"\"\n"
    "class Outer\n"
    "  var a: Inner ref = Inner\n"
    "class C\n"
    "  fun ok(i: Outer trn, t: String trn) =>\n"
    "    i.a.f = consume t\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnViaTupleLiteralToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad(i: Boxed trn, j: Boxed trn, t: String trn) =>\n"
    "    (i.f, j.f) = (t, \"\")\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnTupleToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad(i: Boxed trn, j: Boxed trn, tup: (String val, String trn)) =>\n"
    "    (i.f, j.f) = tup\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnUnionTupleToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad(i: Boxed trn, j: Boxed trn,\n"
    "    tup: ((String trn, String val) | (String val, String val)))\n"
    "  =>\n"
    "    (i.f, j.f) = tup\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnTuplesToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok1(i: Boxed trn, j: Boxed trn, t: String trn) =>\n"
    "    (i.f, j.f) = (consume t, \"\")\n"
    "  fun ok2(i: Boxed trn, j: Boxed trn, tup: (String trn, String val)) =>\n"
    "    (i.f, j.f) = consume tup\n"
    "  fun ok3(i: Boxed trn, j: Boxed trn,\n"
    "    tup: ((String trn, String val) | (String val, String val)))\n"
    "  =>\n"
    "    (i.f, j.f) = consume tup\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnUnionToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad(i: Boxed trn, u: (String trn | String val)) =>\n"
    "    i.f = u\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnUnionToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok(i: Boxed trn, u: (String trn | String val)) =>\n"
    "    i.f = consume u\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnIntersectionToTrnBoxField)
{
  const char* src =
    "trait I\n"
    "trait J\n"
    "class Boxed\n"
    "  var f: (I box | None) = None\n"
    "class C\n"
    "  fun bad(i: Boxed trn, t: (I trn & J trn)) =>\n"
    "    i.f = t\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnIntersectionToTrnBoxField)
{
  const char* src =
    "trait I\n"
    "trait J\n"
    "class Boxed\n"
    "  var f: (I box | None) = None\n"
    "class C\n"
    "  fun ok(i: Boxed trn, t: (I trn & J trn)) =>\n"
    "    i.f = consume t\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnTypeAliasToTrnBoxField)
{
  const char* src =
    "type MyTrn is String trn\n"
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad(i: Boxed trn, t: MyTrn) =>\n"
    "    i.f = t\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnTypeAliasToTrnBoxField)
{
  const char* src =
    "type MyTrn is String trn\n"
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok(i: Boxed trn, t: MyTrn) =>\n"
    "    i.f = consume t\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnTypeParamToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad[T: String trn](i: Boxed trn, t: T) =>\n"
    "    i.f = t\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnTypeParamToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[T: String trn](i: Boxed trn, t: T) =>\n"
    "    i.f = consume t\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad[A: Con trn, B: String trn](i: Boxed trn, x: A->B) =>\n"
    "    i.f = x\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoWriteUnconsumedRefTrnArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad[A: Con ref, B: String trn](i: Boxed trn, x: A->B) =>\n"
    "    i.f = x\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedRefTrnArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[A: Con ref, B: String trn](i: Boxed trn, x: A->B) =>\n"
    "    i.f = consume x\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, WriteConsumedTrnArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[A: Con trn, B: String trn](i: Boxed trn, x: A->B) =>\n"
    "    i.f = consume x\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, WriteAutoRecoveredCtorToIsoAndTrnFields)
{
  const char* src =
    "class Item\n"
    "  new ref create() => None\n"
    "class ValItem\n"
    "  new val create() => None\n"
    "class TrnItem\n"
    "  new trn create() => None\n"
    "class IsoItem\n"
    "  new iso create() => None\n"
    "class Boxed\n"
    "  var fv: Item val = Item\n"
    "  var fi: Item iso = Item\n"
    "  var ft: Item trn = Item\n"
    "  var fbv: (ValItem box | None) = None\n"
    "  var fbt: (TrnItem box | None) = None\n"
    "  var fbi: (IsoItem box | None) = None\n"
    "class C\n"
    "  fun ok(i: Boxed iso, t: Boxed trn) =>\n"
    "    i.fv = Item\n"
    "    i.fi = Item\n"
    "    i.fbv = ValItem\n"
    "    i.fbi = IsoItem\n"
    "    t.fv = Item\n"
    "    t.ft = Item\n"
    "    t.fbv = ValItem\n"
    "    t.fbt = TrnItem\n"
    "    t.fbi = IsoItem\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteAutoRecoveredNewRefToTrnBoxField)
{
  const char* src =
    "trait Base\n"
    "class Item is Base\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "  var f: Base box = Item\n"
    "class C\n"
    "  fun bad(t: Boxed trn) =>\n"
    "    t.f = Item\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  const char* frame0[] = {
    "right side type: Item ref^",
    "left side type: Boxed trn",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));

  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ("right side type: Item ref^", err->frame->msg);
  EXPECT_EQ(8u, err->frame->line);
}

TEST_F(CapSafetyTest, NoWriteAutoRecoveredNewRefToIsoTrnField)
{
  const char* src =
    "trait Base\n"
    "class Item is Base\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "  var f: Base trn = Item\n"
    "class C\n"
    "  fun bad(i: Boxed iso) =>\n"
    "    i.f = Item\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  const char* frame0[] = {
    "right side type: Item trn^",
    "left side type: Boxed iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));

  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ("right side type: Item trn^", err->frame->msg);
  EXPECT_EQ(8u, err->frame->line);
}

TEST_F(CapSafetyTest, NoWriteEphemeralTrnArrowToIsoRefField)
{
  const char* src =
    "class Holder[B: String trn]\n"
    "  var b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "class Boxed\n"
    "  var f: String ref = recover ref String end\n"
    "class C\n"
    "  fun bad[B: String trn, A: Holder[B] trn](i: Boxed iso, a: A) =>\n"
    "    i.f = (consume a).b\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  const char* frame0[] = {
    "right side type: A trn ^->B trn",
    "left side type: Boxed iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));

  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ("right side type: A trn ^->B trn", err->frame->msg);
  EXPECT_EQ(8u, err->frame->line);
}

TEST_F(CapSafetyTest, NoWriteEphemeralTrnArrowToIsoTrnField)
{
  const char* src =
    "class Holder[B: String trn]\n"
    "  var b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "class Boxed\n"
    "  var f: String trn = recover trn String end\n"
    "class C\n"
    "  fun bad[B: String trn, A: Holder[B] trn](i: Boxed iso, a: A) =>\n"
    "    i.f = (consume a).b\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  const char* frame0[] = {
    "right side type: A trn ^->B trn",
    "left side type: Boxed iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));

  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ("right side type: A trn ^->B trn", err->frame->msg);
  EXPECT_EQ(8u, err->frame->line);
}

TEST_F(CapSafetyTest, WriteEphemeralTrnArrowToTrnBoxField)
{
  const char* src =
    "class Holder[B: String trn]\n"
    "  var b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[B: String trn, A: Holder[B] trn](i: Boxed trn, a: A) =>\n"
    "    i.f = (consume a).b\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnRefArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad[A: Con trn, B: String ref](i: Boxed trn, x: A->B) =>\n"
    "    i.f = x\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnRefFieldReadToTrnBoxField)
{
  const char* src =
    "class Holder[B: String ref]\n"
    "  var b: B\n"
    "  new create(b': B) => b = b'\n"
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad[B: String ref, A: Holder[B] trn](i: Boxed trn, a: A) =>\n"
    "    i.f = a.b\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteEphemeralTrnRefFieldReadToTrnBoxField)
{
  const char* src =
    "class Holder[B: String ref]\n"
    "  var b: B\n"
    "  new create(b': B) => b = b'\n"
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[B: String ref, A: Holder[B] trn](i: Boxed trn, a: A) =>\n"
    "    i.f = (consume a).b\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteEphemeralTrnRefFieldReadToIsoRefField)
{
  const char* src =
    "class Holder[B: String ref]\n"
    "  var b: B\n"
    "  new create(b': B) => b = b'\n"
    "class Boxed\n"
    "  var f: String ref = recover ref String end\n"
    "class C\n"
    "  fun bad[B: String ref, A: Holder[B] trn](i: Boxed iso, a: A) =>\n"
    "    i.f = (consume a).b\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoWriteUnconsumedNestedTrnArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad[A: Con trn, B: Con trn, X: String trn](\n"
    "    i: Boxed trn, x: A->B->X)\n"
    "  =>\n"
    "    i.f = x\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedNestedTrnArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[A: Con trn, B: Con trn, X: String trn](\n"
    "    i: Boxed trn, x: A->B->X)\n"
    "  =>\n"
    "    i.f = consume x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, NoWriteConsumedNestedTrnArrowToIsoRefField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String ref = recover ref String end\n"
    "class C\n"
    "  fun bad[A: Con trn, B: Con trn, X: String trn](\n"
    "    i: Boxed iso, x: A->B->X)\n"
    "  =>\n"
    "    i.f = consume x\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoEphemeralTrnArrowParam)
{
  const char* src =
    "class C\n"
    "  fun bad[A: Con trn, B: String trn](s: A^->B) => None\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, WriteConsumedNestedEphemeralTrnArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[A: Con trn, B: Con trn, X: String trn](\n"
    "    i: Boxed trn, x: A->B^->X)\n"
    "  =>\n"
    "    i.f = consume x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, NoWriteUnconsumedNestedEphemeralTrnArrowToTrnBoxField)
{
  // A->B^->X is a trn here, not a trn^, so an unconsumed x is a box, which
  // isn't safe to write into a trn.
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad[A: Con trn, B: Con trn, X: String trn](\n"
    "    i: Boxed trn, x: A->B^->X)\n"
    "  =>\n"
    "    i.f = x\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoEphemeralIsoArrowParam)
{
  const char* src =
    "class C\n"
    "  fun dup[A: Con iso, X: String iso](\n"
    "    x: A^->X): (String iso^, String iso^)\n"
    "  =>\n"
    "    (x, x)\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, NoEphemeralNestedIsoArrowParam)
{
  const char* src =
    "class C\n"
    "  fun dup[A: Con iso, B: Con iso, X: String iso](\n"
    "    x: A->B^->X): (String iso^, String iso^)\n"
    "  =>\n"
    "    (x, x)\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, NoEphemeralTrnArrowLocal)
{
  const char* src =
    "class Holder[B: String trn]\n"
    "  var b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "class C\n"
    "  fun bad[B: String trn, A: Holder[B] trn](a: A) =>\n"
    "    let x: A^->B = (consume a).b\n";

  const char* errs[] = { "Invalid type for field of assignment", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoEphemeralTrnArrowField)
{
  const char* src =
    "class Boxed[A: Con trn, B: String trn]\n"
    "  var f: (A^->B | None) = None\n";

  const char* errs[] = { "Invalid type for field of assignment", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoArrowToBoxParamAllowed)
{
  const char* src =
    "class C\n"
    "  fun ok[A: Con iso, B: String box](x: A^->B) => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, RefArrowToAnyEphemeralParamRejected)
{
  const char* src =
    "class C\n"
    "  fun bad_ref[T: Any #any](x: ref->T^) => None\n"
    "  fun bad_iso[T: Any #any](x: iso->T^) => None\n";

  const char* errs[] = {
    "illegal type for parameter",
    "illegal type for parameter",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, PrimitiveThisArrowToAnyEphemeralParamRejected)
{
  // this->T^ can be an iso^ if `this` is a ref.
  const char* src =
    "primitive P\n"
    "  fun box take[T: Any #any](x: this->T^) => None\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, NoEphemeralOuterArrowOverSendParam)
{
  const char* src =
    "class C\n"
    "  fun bad[A: Con iso, B: Con iso, X: String iso](x: A^->B->X) => None\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverShareParamAllowed)
{
  const char* src =
    "class C\n"
    "  fun ok[A: Con iso, B: Con val, X: String iso](x: A^->B->X) => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverValSendParamAllowed)
{
  const char* src =
    "class C\n"
    "  fun ok[A: Con iso, D: Con iso, X: String iso](\n"
    "    x: A^->val->D->X)\n"
    "  =>\n"
    "    None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, NoAutoRecoverCallEphemeralTrnArrowOnIso)
{
  const char* src =
    "class Holder[B: String trn]\n"
    "  var b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "class Boxed\n"
    "  var f: String ref = recover ref String end\n"
    "  fun ref store(s: String ref) => f = s\n"
    "class C\n"
    "  fun bad[B: String trn, A: Holder[B] trn](i: Boxed iso, a: A) =>\n"
    "    i.store((consume a).b)\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoAutoRecoverCallTrnRefArrowOnTrn)
{
  const char* src =
    "class Holder[B: String ref]\n"
    "  var b: B\n"
    "  new create(b': B) => b = b'\n"
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "  fun ref store(s: String box) => f = s\n"
    "class C\n"
    "  fun bad[B: String ref, A: Holder[B] trn](i: Boxed trn, a: A) =>\n"
    "    i.store(a.b)\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AutoRecoverCallEphemeralTrnArrowOnTrn)
{
  const char* src =
    "class Holder[B: String trn]\n"
    "  var b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "  fun ref store(s: String box) => f = s\n"
    "class C\n"
    "  fun ok[B: String trn, A: Holder[B] trn](i: Boxed trn, a: A) =>\n"
    "    i.store((consume a).b)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, AutoRecoverCallConsumedTrnArrowOnTrn)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "  fun ref store(s: String box) => f = s\n"
    "class C\n"
    "  fun ok[A: Con trn, B: String trn](i: Boxed trn, x: A->B) =>\n"
    "    i.store(consume x)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoAutoRecoverCallExtractTrnFromTrn)
{
  const char* src =
    "class Boxed\n"
    "  var f: String trn\n"
    "  new create(f': String trn) => f = consume f'\n"
    "  fun ref get(): String trn => f\n"
    "class C\n"
    "  fun bad(i: Boxed trn) =>\n"
    "    let x = i.get()\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoAutoRecoverCallExtractTrnRefArrowFromTrn)
{
  const char* src =
    "class Boxed[A: Con trn, B: String ref]\n"
    "  var f: A->B\n"
    "  new create(f': A->B) => f = consume f'\n"
    "  fun ref get(): A->B => f\n"
    "class C\n"
    "  fun bad[A: Con trn, B: String ref](i: Boxed[A, B] trn) =>\n"
    "    let x = i.get()\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoAutoRecoverNewRefEphemeralTrnArrowToIso)
{
  const char* src =
    "class Holder[B: String trn]\n"
    "  var b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "class Boxed\n"
    "  var f: String ref\n"
    "  new ref create(s: String ref) => f = s\n"
    "class C\n"
    "  fun bad[B: String trn, A: Holder[B] trn](a: A): Boxed iso^ =>\n"
    "    let i: Boxed iso = Boxed((consume a).b)\n"
    "    consume i\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoAutoRecoverNewRefTrnRefArrowToTrn)
{
  const char* src =
    "class Holder[B: String ref]\n"
    "  var b: B\n"
    "  new create(b': B) => b = b'\n"
    "class Boxed\n"
    "  var f: String box\n"
    "  new ref create(s: String box) => f = s\n"
    "class C\n"
    "  fun bad[B: String ref, A: Holder[B] trn](a: A): Boxed trn^ =>\n"
    "    let i: Boxed trn = Boxed(a.b)\n"
    "    consume i\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AutoRecoverNewRefEphemeralTrnArrowToTrn)
{
  const char* src =
    "class Holder[B: String trn]\n"
    "  var b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "class Boxed\n"
    "  var f: String box\n"
    "  new ref create(s: String box) => f = s\n"
    "class C\n"
    "  fun ok[B: String trn, A: Holder[B] trn](a: A): Boxed trn^ =>\n"
    "    let i: Boxed trn = Boxed((consume a).b)\n"
    "    consume i\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, AutoRecoverNewRefConsumedTrnArrowToTrn)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box\n"
    "  new ref create(s: String box) => f = s\n"
    "class C\n"
    "  fun ok[A: Con trn, B: String trn](x: A->B): Boxed trn^ =>\n"
    "    let i: Boxed trn = Boxed(consume x)\n"
    "    consume i\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoAutoRecoverMethodRefTrnArrowOnIso)
{
  const char* src =
    "use @foo[None](...)\n"
    "class Boxed[A: Con trn, B: String trn]\n"
    "  var f: String ref = recover ref String end\n"
    "  fun ref store(s: A->B) => f = consume s\n"
    "class C\n"
    "  fun bad[A: Con trn, B: String trn](i: Boxed[A, B] iso) =>\n"
    "    @foo(addressof i.store)\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AutoRecoverMethodRefTrnArrowOnTrn)
{
  const char* src =
    "use @foo[None](...)\n"
    "class Boxed[A: Con trn, B: String trn]\n"
    "  var f: String box = \"\"\n"
    "  fun ref store(s: A->B) => f = consume s\n"
    "class C\n"
    "  fun ok[A: Con trn, B: String trn](i: Boxed[A, B] trn) =>\n"
    "    @foo(addressof i.store)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, AutoRecoverMethodRefTrnRefArrowOnTrn)
{
  const char* src =
    "use @foo[None](...)\n"
    "class Boxed[A: Con trn, B: String ref]\n"
    "  var f: String box = \"\"\n"
    "  fun ref store(s: A->B) => f = s\n"
    "class C\n"
    "  fun ok[A: Con trn, B: String ref](i: Boxed[A, B] trn) =>\n"
    "    @foo(addressof i.store)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, AutoRecoverMethodRefTrnParamOnTrn)
{
  const char* src =
    "use @foo[None](...)\n"
    "class Boxed\n"
    "  var f: (String trn | None) = None\n"
    "  fun ref store(s: String trn) => f = consume s\n"
    "class C\n"
    "  fun ok(i: Boxed trn) =>\n"
    "    @foo(addressof i.store)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, NoAutoRecoverMethodRefExtractTrnFromTrn)
{
  const char* src =
    "use @foo[None](...)\n"
    "class Boxed\n"
    "  var f: String trn\n"
    "  new create(f': String trn) => f = consume f'\n"
    "  fun ref get(): String trn => f\n"
    "class C\n"
    "  fun bad(i: Boxed trn) =>\n"
    "    @foo(addressof i.get)\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoAutoRecoverMethodRefExtractTrnRefArrowFromTrn)
{
  const char* src =
    "use @foo[None](...)\n"
    "class Boxed[A: Con trn, B: String ref]\n"
    "  var f: A->B\n"
    "  new create(f': A->B) => f = consume f'\n"
    "  fun ref get(): A->B => f\n"
    "class C\n"
    "  fun bad[A: Con trn, B: String ref](i: Boxed[A, B] trn) =>\n"
    "    @foo(addressof i.get)\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoWriteAliasedTrnToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad(i: Boxed trn, t: String trn!) =>\n"
    "    i.f = consume t\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnAndRefToTrnTupleField)
{
  // Because `r` is `ref`, the RHS alone is not safe to write into `Boxed trn`;
  // compilation relies on checking the declared field type without aliasing.
  const char* src =
    "class Boxed\n"
    "  var f: (String trn, String tag)\n"
    "  new create(s: String trn) => f = (consume s, \"\")\n"
    "class C\n"
    "  fun ok(i: Boxed trn, t: String trn, r: String ref) =>\n"
    "    i.f = (consume t, r)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnInTupleFieldToTrnReceiver)
{
  const char* src =
    "class Boxed\n"
    "  var f: (String box, String val) = (\"\", \"\")\n"
    "class C\n"
    "  fun bad(i: Boxed trn, t: String trn) =>\n"
    "    i.f = (t, \"\")\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnInTupleFieldToTrnReceiver)
{
  const char* src =
    "class Boxed\n"
    "  var f: (String box, String val) = (\"\", \"\")\n"
    "class C\n"
    "  fun ok(i: Boxed trn, t: String trn) =>\n"
    "    i.f = (consume t, \"\")\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, WriteUnconsumedTrnToRefBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok(r: Boxed ref, t: String trn) =>\n"
    "    r.f = t\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, WriteValArrowOfTrnToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[B: String trn](i: Boxed trn, x: val->B) =>\n"
    "    i.f = x\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoWriteUnconsumedTrnToImplicitThisTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "  fun trn bad(t: String trn) =>\n"
    "    f = t\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteConsumedTrnToImplicitThisTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "  fun trn ok(t: String trn) =>\n"
    "    f = consume t\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadIsoRefFieldStrongerThanTag)
{
  const char* src =
    "class Pair\n"
    "  var a: String ref = String\n"
    "class C\n"
    "  fun bad_iso(p: Pair iso): String iso =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_trn(p: Pair iso): String trn =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_ref(p: Pair iso): String ref =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_val(p: Pair iso): String val =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_box(p: Pair iso): String box =>\n"
    "    p.a = recover iso String end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadIsoRefFieldAsTag)
{
  const char* src =
    "class Pair\n"
    "  var a: String ref = String\n"
    "class C\n"
    "  fun ok(p: Pair iso): String tag =>\n"
    "    p.a = recover iso String end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadTrnRefFieldStrongerThanBox)
{
  const char* src =
    "class Pair\n"
    "  var a: String ref = String\n"
    "class C\n"
    "  fun bad_iso(p: Pair trn): String iso =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_trn(p: Pair trn): String trn =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_ref(p: Pair trn): String ref =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_val(p: Pair trn): String val =>\n"
    "    p.a = recover iso String end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadTrnRefFieldAsBoxOrTag)
{
  const char* src =
    "class Pair\n"
    "  var a: String ref = String\n"
    "class C\n"
    "  fun ok_box(p: Pair trn): String box =>\n"
    "    p.a = recover iso String end\n"
    "  fun ok_tag(p: Pair trn): String tag =>\n"
    "    p.a = recover iso String end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadIsoTrnFieldMutable)
{
  const char* src =
    "class Pair\n"
    "  var a: String trn = recover trn String end\n"
    "class C\n"
    "  fun bad_iso(p: Pair iso): String iso =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_trn(p: Pair iso): String trn =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_ref(p: Pair iso): String ref =>\n"
    "    p.a = recover iso String end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadIsoTrnFieldAsValBoxTag)
{
  const char* src =
    "class Pair\n"
    "  var a: String trn = recover trn String end\n"
    "class C\n"
    "  fun ok_val(p: Pair iso): String val =>\n"
    "    p.a = recover iso String end\n"
    "  fun ok_box(p: Pair iso): String box =>\n"
    "    p.a = recover iso String end\n"
    "  fun ok_tag(p: Pair iso): String tag =>\n"
    "    p.a = recover iso String end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadTrnTrnFieldMutable)
{
  const char* src =
    "class Pair\n"
    "  var a: String trn = recover trn String end\n"
    "class C\n"
    "  fun bad_iso(p: Pair trn): String iso =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_trn(p: Pair trn): String trn =>\n"
    "    p.a = recover iso String end\n"
    "  fun bad_ref(p: Pair trn): String ref =>\n"
    "    p.a = recover iso String end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadTrnTrnFieldAsValBoxTag)
{
  const char* src =
    "class Pair\n"
    "  var a: String trn = recover trn String end\n"
    "class C\n"
    "  fun ok_val(p: Pair trn): String val =>\n"
    "    p.a = recover iso String end\n"
    "  fun ok_box(p: Pair trn): String box =>\n"
    "    p.a = recover iso String end\n"
    "  fun ok_tag(p: Pair trn): String tag =>\n"
    "    p.a = recover iso String end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, DestructiveReadPreservedTableCells)
{
  const char* src =
    "class Holder\n"
    "  var fi: String iso = recover iso String end\n"
    "  var ft: String trn = recover trn String end\n"
    "  var fr: String ref = String\n"
    "  var fv: String val = \"\"\n"
    "  var fb: String box = \"\"\n"
    "  var fg: String tag = \"\"\n"
    "class C\n"
    "  fun iso_iso(h: Holder iso): String iso^ =>\n"
    "    h.fi = recover iso String end\n"
    "  fun iso_iso_to_val(h: Holder iso): String val =>\n"
    "    h.fi = recover iso String end\n"
    "  fun iso_val(h: Holder iso): String val =>\n"
    "    h.fv = \"\"\n"
    "  fun iso_box(h: Holder iso): String tag =>\n"
    "    h.fb = \"\"\n"
    "  fun iso_tag(h: Holder iso): String tag =>\n"
    "    h.fg = \"\"\n"
    "  fun trn_iso(h: Holder trn): String iso^ =>\n"
    "    h.fi = recover iso String end\n"
    "  fun trn_iso_to_val(h: Holder trn): String val =>\n"
    "    h.fi = recover iso String end\n"
    "  fun trn_val(h: Holder trn): String val =>\n"
    "    h.fv = \"\"\n"
    "  fun trn_box(h: Holder trn): String box =>\n"
    "    h.fb = \"\"\n"
    "  fun trn_tag(h: Holder trn): String tag =>\n"
    "    h.fg = \"\"\n"
    "  fun iso_eph_iso(h: Holder iso): String iso^ =>\n"
    "    (consume h).fi = recover iso String end\n"
    "  fun iso_eph_trn(h: Holder iso): String iso^ =>\n"
    "    (consume h).ft = recover iso String end\n"
    "  fun iso_eph_ref(h: Holder iso): String iso^ =>\n"
    "    (consume h).fr = recover iso String end\n"
    "  fun iso_eph_val(h: Holder iso): String val =>\n"
    "    (consume h).fv = \"\"\n"
    "  fun iso_eph_box(h: Holder iso): String val =>\n"
    "    (consume h).fb = \"\"\n"
    "  fun iso_eph_tag(h: Holder iso): String tag =>\n"
    "    (consume h).fg = \"\"\n"
    "  fun trn_eph_iso(h: Holder trn): String iso^ =>\n"
    "    (consume h).fi = recover iso String end\n"
    "  fun trn_eph_trn(h: Holder trn): String trn^ =>\n"
    "    (consume h).ft = recover iso String end\n"
    "  fun trn_eph_ref(h: Holder trn): String trn^ =>\n"
    "    (consume h).fr = recover iso String end\n"
    "  fun trn_eph_val(h: Holder trn): String val =>\n"
    "    (consume h).fv = \"\"\n"
    "  fun trn_eph_box(h: Holder trn): String val =>\n"
    "    (consume h).fb = \"\"\n"
    "  fun trn_eph_tag(h: Holder trn): String tag =>\n"
    "    (consume h).fg = \"\"\n"
    "  fun ref_iso(h: Holder ref): String iso^ =>\n"
    "    h.fi = recover iso String end\n"
    "  fun ref_trn(h: Holder ref): String trn^ =>\n"
    "    h.ft = recover trn String end\n"
    "  fun ref_ref(h: Holder ref): String ref =>\n"
    "    h.fr = String\n"
    "  fun ref_val(h: Holder ref): String val =>\n"
    "    h.fv = \"\"\n"
    "  fun ref_box(h: Holder ref): String box =>\n"
    "    h.fb = \"\"\n"
    "  fun ref_tag(h: Holder ref): String tag =>\n"
    "    h.fg = \"\"\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadBoxFieldTooStrong)
{
  const char* src =
    "class Holder\n"
    "  var fb: String box = \"\"\n"
    "class C\n"
    "  fun bad_iso_box(h: Holder iso): String box =>\n"
    "    h.fb = \"\"\n"
    "  fun bad_iso_val(h: Holder iso): String val =>\n"
    "    h.fb = \"\"\n"
    "  fun bad_trn_val(h: Holder trn): String val =>\n"
    "    h.fb = \"\"\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoDestructiveReadImplicitThisIsoAndTrnAsMutable)
{
  const char* src =
    "class Pair\n"
    "  var a: String ref = String\n"
    "  var t: String trn = recover trn String end\n"
    "  fun iso bad_iso_ref(): String iso =>\n"
    "    a = recover iso String end\n"
    "  fun iso bad_iso_trn(): String iso =>\n"
    "    t = recover iso String end\n"
    "  fun trn bad_trn_ref(): String trn =>\n"
    "    a = recover iso String end\n"
    "  fun trn bad_trn_trn(): String trn =>\n"
    "    t = recover iso String end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadImplicitThisIsoAndTrn)
{
  const char* src =
    "class Pair\n"
    "  var a: String ref = String\n"
    "  var t: String trn = recover trn String end\n"
    "  fun iso ok_ref(): String tag =>\n"
    "    a = recover iso String end\n"
    "  fun iso ok_trn(): String val =>\n"
    "    t = recover iso String end\n"
    "  fun trn ok_trn_ref(): String box =>\n"
    "    a = recover iso String end\n"
    "  fun trn ok_trn_trn(): String val =>\n"
    "    t = recover iso String end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadTupleAndParenLhsAsIso)
{
  const char* src =
    "class Pair\n"
    "  var a: String ref = String\n"
    "class C\n"
    "  fun bad_tuple(p: Pair iso): (String iso, USize) =>\n"
    "    var n: USize = 0\n"
    "    (p.a, n) = (recover iso String end, 1)\n"
    "  fun bad_nested_tuple(p: Pair iso): ((String iso, USize), U8) =>\n"
    "    var n: USize = 0\n"
    "    var k: U8 = 0\n"
    "    ((p.a, n), k) = ((recover iso String end, 1), 2)\n"
    "  fun bad_paren(p: Pair iso): String iso =>\n"
    "    (p.a) = recover iso String end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadTupleAndParenLhs)
{
  const char* src =
    "class Pair\n"
    "  var a: String ref = String\n"
    "class C\n"
    "  fun ok_tuple(p: Pair iso): (String tag, USize) =>\n"
    "    var n: USize = 0\n"
    "    (p.a, n) = (recover iso String end, 1)\n"
    "  fun ok_nested(p: Pair iso): ((String tag, USize), U8) =>\n"
    "    var n: USize = 0\n"
    "    var k: U8 = 0\n"
    "    ((p.a, n), k) = ((recover iso String end, 1), 2)\n"
    "  fun ok_dontcare(p: Pair iso) =>\n"
    "    (p.a, _) = (recover iso String end, USize(1))\n"
    "  fun ok_paren(p: Pair iso): String tag =>\n"
    "    (p.a) = recover iso String end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadNestedFieldAndTypeAliasOriginAsIso)
{
  const char* src =
    "class Inner\n"
    "  var a: String ref = String\n"
    "class Outer\n"
    "  var inner: Inner ref = Inner\n"
    "  var iso_inner: Inner iso = recover iso Inner end\n"
    "type OuterIso is Outer iso\n"
    "type OuterTrn is Outer trn\n"
    "class C\n"
    "  fun bad_iso_ref_chain(o: Outer iso): String iso =>\n"
    "    o.inner.a = recover iso String end\n"
    "  fun bad_ref_iso_chain(o: Outer ref): String iso =>\n"
    "    o.iso_inner.a = recover iso String end\n"
    "  fun bad_alias_iso_direct_iso(o: OuterIso): Inner iso =>\n"
    "    o.inner = recover iso Inner end\n"
    "  fun bad_alias_iso_direct_box(o: OuterIso): Inner box =>\n"
    "    o.inner = recover iso Inner end\n"
    "  fun bad_alias_trn_direct_trn(o: OuterTrn): Inner trn =>\n"
    "    o.inner = recover iso Inner end\n"
    "  fun bad_alias_trn_direct_val(o: OuterTrn): Inner val =>\n"
    "    o.inner = recover iso Inner end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadNestedFieldAndTypeAliasOrigin)
{
  const char* src =
    "class Inner\n"
    "  var a: String ref = String\n"
    "class Outer\n"
    "  var inner: Inner ref = Inner\n"
    "  var iso_inner: Inner iso = recover iso Inner end\n"
    "type OuterIso is Outer iso\n"
    "type OuterTrn is Outer trn\n"
    "class C\n"
    "  fun take_tag(i: Inner tag): Inner iso^ => recover iso Inner end\n"
    "  fun ok_chain(o: Outer iso): String tag =>\n"
    "    o.inner.a = recover iso String end\n"
    "  fun ok_ref_iso_chain(o: Outer ref): String tag =>\n"
    "    o.iso_inner.a = recover iso String end\n"
    "  fun ok_consumed_chain(o: Outer iso): String iso^ =>\n"
    "    (consume o).inner.a = recover iso String end\n"
    "  fun ok_alias_iso_direct(o: OuterIso): Inner tag =>\n"
    "    o.inner = recover iso Inner end\n"
    "  fun ok_alias_trn_direct(o: OuterTrn): Inner box =>\n"
    "    o.inner = recover iso Inner end\n"
    "  fun ok_alias_iso_consume(o: OuterIso) =>\n"
    "    o.inner = take_tag(consume o.inner)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, NoDestructiveReadCompoundAndAliasedFieldsAsIso)
{
  const char* src =
    "interface I1\n"
    "interface I2\n"
    "class Impl\n"
    "type StrRef is String ref\n"
    "type StrIsoAlias is String iso!\n"
    "type StrTrnAlias is String trn!\n"
    "class UBox\n"
    "  var f: (String ref | U32) = U32(0)\n"
    "class TBox\n"
    "  var f: (String ref, String trn, String iso) =\n"
    "    (String, recover trn String end, recover iso String end)\n"
    "class IBox\n"
    "  var f: (I1 ref & I2 ref) = Impl\n"
    "class ABox\n"
    "  var f: StrRef = String\n"
    "class MBox\n"
    "  var f: StrIsoAlias = \"\"\n"
    "class MTrnBox\n"
    "  var f: StrTrnAlias = \"\"\n"
    "class MSendBox[A: Any #send]\n"
    "  var f: (A! | None) = None\n"
    "class C\n"
    "  fun bad_union(u: UBox iso): (String iso | U32) =>\n"
    "    u.f = U32(1)\n"
    "  fun bad_tuple_field(b: TBox iso): (String iso, String val, String iso) =>\n"
    "    b.f = (recover iso String end, recover iso String end,\n"
    "      recover iso String end)\n"
    "  fun bad_isect_field(b: IBox iso): (I1 iso & I2 iso) =>\n"
    "    b.f = recover iso Impl end\n"
    "  fun bad_alias_field(b: ABox iso): String iso =>\n"
    "    b.f = recover iso String end\n"
    "  fun bad_aliased_mod_box(b: MBox iso): String box =>\n"
    "    b.f = \"\"\n"
    "  fun bad_aliased_mod_val(b: MBox iso): String val =>\n"
    "    b.f = \"\"\n"
    "  fun bad_trn_aliased_iso_box(b: MTrnBox iso): String box =>\n"
    "    b.f = \"\"\n"
    "  fun bad_trn_aliased_iso_val(b: MTrnBox iso): String val =>\n"
    "    b.f = \"\"\n"
    "  fun bad_trn_aliased_trn_val(b: MTrnBox trn): String val =>\n"
    "    b.f = \"\"\n"
    "  fun bad_send_aliased_iso[A: Any #send](b: MSendBox[A] iso): (A | None) =>\n"
    "    b.f = None\n"
    "  fun bad_send_aliased_trn[A: Any #send](b: MSendBox[A] trn): (A | None) =>\n"
    "    b.f = None\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadCompoundAndAliasedFields)
{
  const char* src =
    "interface I1\n"
    "interface I2\n"
    "class Impl\n"
    "type StrRef is String ref\n"
    "type StrIsoAlias is String iso!\n"
    "type StrTrnAlias is String trn!\n"
    "class UBox\n"
    "  var f: (String ref | U32) = U32(0)\n"
    "class TBox\n"
    "  var f: (String ref, String trn, String iso) =\n"
    "    (String, recover trn String end, recover iso String end)\n"
    "class IBox\n"
    "  var f: (I1 ref & I2 ref) = Impl\n"
    "class ITrnBox\n"
    "  var f: (I1 trn & I2 trn) = recover trn Impl end\n"
    "class IIsoBox\n"
    "  var f: (I1 iso & I2 iso) = recover iso Impl end\n"
    "class ABox\n"
    "  var f: StrRef = String\n"
    "class MBox\n"
    "  var f: StrIsoAlias = \"\"\n"
    "class MTrnBox\n"
    "  var f: StrTrnAlias = \"\"\n"
    "class MSendBox[A: Any #send]\n"
    "  var f: (A! | None) = None\n"
    "class C\n"
    "  fun ok_union(u: UBox iso): (String tag | U32) =>\n"
    "    u.f = U32(1)\n"
    "  fun ok_tuple_iso(b: TBox iso): (String tag, String val, String iso^) =>\n"
    "    b.f = (recover iso String end, recover iso String end,\n"
    "      recover iso String end)\n"
    "  fun ok_tuple_trn(b: TBox trn): (String box, String val, String iso^) =>\n"
    "    b.f = (recover iso String end, recover iso String end,\n"
    "      recover iso String end)\n"
    "  fun ok_isect_iso(b: IBox iso): (I1 tag & I2 tag) =>\n"
    "    b.f = recover iso Impl end\n"
    "  fun ok_isect_trn(b: IBox trn): (I1 box & I2 box) =>\n"
    "    b.f = recover iso Impl end\n"
    "  fun ok_isect_trn_field_iso(b: ITrnBox iso): (I1 val & I2 val) =>\n"
    "    b.f = recover iso Impl end\n"
    "  fun ok_isect_trn_field_trn(b: ITrnBox trn): (I1 val & I2 val) =>\n"
    "    b.f = recover iso Impl end\n"
    "  fun ok_isect_iso_field_iso(b: IIsoBox iso): (I1 iso^ & I2 iso^) =>\n"
    "    b.f = recover iso Impl end\n"
    "  fun ok_alias(b: ABox iso): String tag =>\n"
    "    b.f = recover iso String end\n"
    "  fun ok_aliased_mod(b: MBox iso): String tag =>\n"
    "    b.f = \"\"\n"
    "  fun ok_trn_aliased_iso(b: MTrnBox iso): String tag =>\n"
    "    b.f = \"\"\n"
    "  fun ok_trn_aliased_trn(b: MTrnBox trn): String box =>\n"
    "    b.f = \"\"\n"
    "  fun ok_send_aliased_iso[A: Any #send](b: MSendBox[A] iso)\n"
    "    : (A! | None)\n"
    "  =>\n"
    "    b.f = None\n"
    "  fun ok_send_aliased_trn[A: Any #send](b: MSendBox[A] trn)\n"
    "    : (A! | None)\n"
    "  =>\n"
    "    b.f = None\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadGenericTypeParamFieldsUnsound)
{
  const char* src =
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class C\n"
    "  fun bad_ref_iso[A: String ref](b: BoxOpt[A] iso): (String iso | None) =>\n"
    "    b.f = None\n"
    "  fun bad_ref_trn[A: String ref](b: BoxOpt[A] trn): (String trn | None) =>\n"
    "    b.f = None\n"
    "  fun bad_trn_iso[A: String trn](b: BoxOpt[A] iso): (String iso | None) =>\n"
    "    b.f = None\n"
    "  fun bad_trn_trn[A: String trn](b: BoxOpt[A] trn): (String trn | None) =>\n"
    "    b.f = None\n"
    "  fun bad_any_iso[A: Any #any](b: BoxOpt[A] iso): (iso->A^ | None) =>\n"
    "    b.f = None\n"
    "  fun bad_any_trn[A: Any #any](b: BoxOpt[A] trn): (trn->A^ | None) =>\n"
    "    b.f = None\n"
    "  fun bad_read_iso[A: Any #read](b: BoxOpt[A] iso): (iso->A^ | None) =>\n"
    "    b.f = None\n"
    "  fun bad_read_trn[A: Any #read](b: BoxOpt[A] trn): (trn->A^ | None) =>\n"
    "    b.f = None\n"
    "  fun bad_alias_iso[A: Any #alias](b: BoxOpt[A] iso): (iso->A^ | None) =>\n"
    "    b.f = None\n"
    "  fun bad_alias_trn[A: Any #alias](b: BoxOpt[A] trn): (trn->A^ | None) =>\n"
    "    b.f = None\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoDestructiveReadTrnAnyFieldIsSendable)
{
  const char* src =
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class IsoSink\n"
    "  fun ref store[T](x: T) => None\n"
    "class C\n"
    "  fun bad[A: Any #any](s: IsoSink iso, b: BoxOpt[A] trn) =>\n"
    "    let x = (b.f = None)\n"
    "    s.store(x)\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadGenericTypeParamFields)
{
  const char* src =
    "class Box[A]\n"
    "  var f: A\n"
    "  new create(x: A) => f = consume x\n"
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class IsoSink\n"
    "  fun ref store[T](x: T) => None\n"
    "class C\n"
    "  fun ok_ref_iso[A: String ref](b: BoxOpt[A] iso): (String tag | None) =>\n"
    "    b.f = None\n"
    "  fun ok_ref_trn[A: String ref](b: BoxOpt[A] trn): (String box | None) =>\n"
    "    b.f = None\n"
    "  fun ok_trn_iso[A: String trn](b: BoxOpt[A] iso): (String val | None) =>\n"
    "    b.f = None\n"
    "  fun ok_trn_trn[A: String trn](b: BoxOpt[A] trn): (String val | None) =>\n"
    "    b.f = None\n"
    "  fun ok_iso_iso[A: String iso](b: BoxOpt[A] iso): (String iso^ | None) =>\n"
    "    b.f = None\n"
    "  fun ok_iso_trn[A: String iso](b: BoxOpt[A] trn): (String iso^ | None) =>\n"
    "    b.f = None\n"
    "  fun ok_send_iso[A: Any #send](b: Box[A] iso, x: A): A^ =>\n"
    "    b.f = consume x\n"
    "  fun ok_send_trn[A: Any #send](b: Box[A] trn, x: A): A^ =>\n"
    "    b.f = consume x\n"
    "  fun ok_share_iso[A: Any #share](b: Box[A] iso, x: A): A =>\n"
    "    b.f = x\n"
    "  fun ok_share_trn[A: Any #share](b: Box[A] trn, x: A): A =>\n"
    "    b.f = x\n"
    "  fun ok_read_iso[A: Any #read](b: BoxOpt[A] iso): (Any tag | None) =>\n"
    "    b.f = None\n"
    "  fun ok_read_trn[A: Any #read](b: BoxOpt[A] trn): (Any box | None) =>\n"
    "    b.f = None\n"
    "  fun ok_alias_iso[A: Any #alias](b: BoxOpt[A] iso): (Any tag | None) =>\n"
    "    b.f = None\n"
    "  fun ok_alias_trn[A: Any #alias](b: BoxOpt[A] trn): (Any tag | None) =>\n"
    "    b.f = None\n"
    "  fun ok_any_iso_sendable[A: Any #any](s: IsoSink iso, b: BoxOpt[A] iso) =>\n"
    "    let x = (b.f = None)\n"
    "    s.store(x)\n"
    "  fun ok_match_read[A: Any #read](b: BoxOpt[A] iso): (String tag | None) =>\n"
    "    match (b.f = None)\n"
    "    | let s: String tag => s\n"
    "    else None\n"
    "    end\n"
    "  fun ok_match_any_tag[A: Any #any](b: BoxOpt[A] iso): (String tag | None) =>\n"
    "    match (b.f = None)\n"
    "    | let s: String tag => s\n"
    "    else None\n"
    "    end\n"
    "  fun ok_match_val[A: Any val](b: BoxOpt[A] iso): (String val | None) =>\n"
    "    match (b.f = None)\n"
    "    | let s: String val => s\n"
    "    else None\n"
    "    end\n"
    "  fun ok_iftype_any_trn[A: Any #any](b: BoxOpt[A] trn): (String box | None) =>\n"
    "    iftype A <: String ref then\n"
    "      b.f = None\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoDestructiveReadGenericMatchStrongerCap)
{
  // For BoxOpt[A] iso with A: Any #read or Any #any, (b.f = None) yields
  // (iso->box->A | None), which is String tag when A = String ref and cannot
  // match String val.
  const char* src =
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class C\n"
    "  fun bad_match_read[A: Any #read](b: BoxOpt[A] iso): (String val | None) =>\n"
    "    match (b.f = None)\n"
    "    | let s: String val => s\n"
    "    else None\n"
    "    end\n"
    "  fun bad_match_any[A: Any #any](b: BoxOpt[A] iso): (String val | None) =>\n"
    "    match (b.f = None)\n"
    "    | let s: String val => s\n"
    "    else None\n"
    "    end\n";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadGenericCodegen)
{
  const char* src =
    "class BoxOpt[A]\n"
    "  var f: (A | None)\n"
    "  new create(f': (A | None) = None) => f = consume f'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bi: BoxOpt[String iso] iso =\n"
    "      recover iso BoxOpt[String iso](recover iso String end) end\n"
    "    let got_iso: (String iso | None) = (bi.f = None)\n"
    "    let br: BoxOpt[String ref] iso =\n"
    "      recover iso BoxOpt[String ref](String) end\n"
    "    match_tag[String ref](consume br)\n"
    "    let bv: BoxOpt[String val] iso =\n"
    "      recover iso BoxOpt[String val](\"ok\") end\n"
    "    match_tag[String val](consume bv)\n"
    "    let bv2: BoxOpt[String val] iso =\n"
    "      recover iso BoxOpt[String val](\"ok\") end\n"
    "    match_val[String val](consume bv2)\n"
    "    let bt: BoxOpt[String ref] trn =\n"
    "      recover trn BoxOpt[String ref](String) end\n"
    "    read_trn[String ref](consume bt)\n"
    "  fun match_tag[A: Any #any](b: BoxOpt[A] iso): (String tag | None) =>\n"
    "    match (b.f = None)\n"
    "    | let s: String tag => s\n"
    "    else None\n"
    "    end\n"
    "  fun match_val[A: Any val](b: BoxOpt[A] iso): (String val | None) =>\n"
    "    match (b.f = None)\n"
    "    | let s: String val => s\n"
    "    else None\n"
    "    end\n"
    "  fun read_trn[A: Any #read](b: BoxOpt[A] trn): (Any box | None) =>\n"
    "    b.f = None\n";

  DO(test_compile(src, "ir"));
}

TEST_F(CapSafetyTest, NoDestructiveReadUncompactedArrowFieldsUnsound)
{
  const char* src =
    "class HTrnRef[A: Con trn, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HIsoRef[A: Con iso, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadRef[A: Con #read, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HTrnRead[A: Con trn, B: Any #read]\n"
    "  var f: (A->B | None) = None\n"
    "class HEphReadIso[A: Con #read, B: Any iso]\n"
    "  var f: (A^->B | None) = None\n"
    "class C\n"
    "  fun bad_trn_ref_iso[A: Con trn, B: Any ref](h: HTrnRef[A, B] iso)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_trn_ref_trn[A: Con trn, B: Any ref](h: HTrnRef[A, B] trn)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_iso_ref_dup[A: Con iso, B: Any ref](h: HIsoRef[A, B] iso)\n"
    "    : ((A->B | None), (A->B | None))\n"
    "  =>\n"
    "    let x = (h.f = None)\n"
    "    (x, x)\n"
    "  fun bad_read_ref_iso[A: Con #read, B: Any ref](h: HReadRef[A, B] iso)\n"
    "    : (iso->(A->B^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_read_ref_trn[A: Con #read, B: Any ref](h: HReadRef[A, B] trn)\n"
    "    : (trn->(A->B^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_trn_read_iso[A: Con trn, B: Any #read](h: HTrnRead[A, B] iso)\n"
    "    : (iso->(A->B^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_trn_read_trn[A: Con trn, B: Any #read](h: HTrnRead[A, B] trn)\n"
    "    : (trn->(A->B^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_eph_read_iso_iso[A: Con #read, B: Any iso]\n"
    "    (h: HEphReadIso[A, B] iso): (A^->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_eph_read_iso_trn[A: Con #read, B: Any iso]\n"
    "    (h: HEphReadIso[A, B] trn): (A^->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, DestructiveReadUncompactedArrowFields)
{
  const char* src =
    "class HTrnRef[A: Con trn, B: Con ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadIso[A: Con #read, B: Con iso]\n"
    "  var f: (A->B | None) = None\n"
    "class HIsoSend[A: Con iso, B: Any #send]\n"
    "  var f: (A->B | None) = None\n"
    "class HIsoRef[A: Con iso, B: Con ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadRef[A: Con #read, B: Con ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HTrnRead[A: Con trn, B: Con #read]\n"
    "  var f: (A->B | None) = None\n"
    "class HAnyRef[A: Con #read, B: Con ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HValAny[A: Con val, B: Any #any]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadShare[A: Con #read, B: Any #share]\n"
    "  var f: (A->B | None) = None\n"
    "class HMultiIso[A: Con #read, B: Con ref, D: Con iso]\n"
    "  var f: (A->(B->D) | None) = None\n"
    "class HMultiRef[A: Con iso, B: Con ref, D: Con ref]\n"
    "  var f: (A->(B->D) | None) = None\n"
    "type AliasArrow[B: Con ref, D: Con iso] is B->D\n"
    "class HAliasArrow[A: Con #read, B: Con ref, D: Con iso]\n"
    "  var f: (A->AliasArrow[B, D] | None) = None\n"
    "type LeftAlias[A: Con #read] is A\n"
    "class HLeftAliasIso[A: Con #read, B: Con iso]\n"
    "  var f: (LeftAlias[A]->B | None) = None\n"
    "class HCapLeftIso[B: Con iso]\n"
    "  var f: (iso->B | None) = None\n"
    "class HEphReadIso[A: Con #read, B: Con iso]\n"
    "  var f: (A^->B | None) = None\n"
    "class HReadNomIso[A: Con #read]\n"
    "  var f: (A->String iso | None) = None\n"
    "class HGenArrow[A: Con iso, B]\n"
    "  var f: (A->B | None) = None\n"
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class C\n"
    "  fun ok_trn_ref_iso[A: Con trn, B: Con ref](h: HTrnRef[A, B] iso)\n"
    "    : (Any val | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_trn_ref_trn[A: Con trn, B: Con ref](h: HTrnRef[A, B] trn)\n"
    "    : (Any val | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_iso_leaf_iso[A: Con #read, B: Con iso](h: HReadIso[A, B] iso)\n"
    "    : (A->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_iso_leaf_trn[A: Con #read, B: Con iso](h: HReadIso[A, B] trn)\n"
    "    : (A->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_iso_send_leaf_iso[A: Con iso, B: Any #send](h: HIsoSend[A, B] iso)\n"
    "    : (B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_iso_send_leaf_trn[A: Con iso, B: Any #send](h: HIsoSend[A, B] trn)\n"
    "    : (B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_iso_ref_iso[A: Con iso, B: Con ref](h: HIsoRef[A, B] iso)\n"
    "    : (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_iso_ref_trn[A: Con iso, B: Con ref](h: HIsoRef[A, B] trn)\n"
    "    : (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_ref_iso[A: Con #read, B: Con ref](h: HReadRef[A, B] iso)\n"
    "    : (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_ref_trn[A: Con #read, B: Con ref](h: HReadRef[A, B] trn)\n"
    "    : (Any box | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_trn_read_iso[A: Con trn, B: Con #read](h: HTrnRead[A, B] iso)\n"
    "    : (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_trn_read_trn[A: Con trn, B: Con #read](h: HTrnRead[A, B] trn)\n"
    "    : (Any box | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_any_ref_iso[A: Con #read, B: Con ref](h: HAnyRef[A, B] iso) =>\n"
    "    h.f = None\n"
    "  fun ok_any_ref_trn[A: Con #read, B: Con ref](h: HAnyRef[A, B] trn) =>\n"
    "    h.f = None\n"
    "  fun ok_val_any_iso[A: Con val, B: Any #any](h: HValAny[A, B] iso)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_val_any_trn[A: Con val, B: Any #any](h: HValAny[A, B] trn)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_share_iso[A: Con #read, B: Any #share](h: HReadShare[A, B] iso)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_multi_iso[A: Con #read, B: Con ref, D: Con iso]\n"
    "    (h: HMultiIso[A, B, D] iso): (A->(B->D^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_multi_ref[A: Con iso, B: Con ref, D: Con ref]\n"
    "    (h: HMultiRef[A, B, D] iso): (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_alias_arrow[A: Con #read, B: Con ref, D: Con iso]\n"
    "    (h: HAliasArrow[A, B, D] iso): (A->(B->D^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_left_alias_iso[A: Con #read, B: Con iso]\n"
    "    (h: HLeftAliasIso[A, B] iso): (A->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_cap_left_iso[B: Con iso](h: HCapLeftIso[B] iso): (B^ | None) =>\n"
    "    h.f = None\n"
    "  fun box ok_this_left_iso[B: Con iso](h: BoxOpt[this->B] iso)\n"
    "    : (this->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_eph_read_iso_iso[A: Con #read, B: Con iso]\n"
    "    (h: HEphReadIso[A, B] iso): (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_eph_read_iso_trn[A: Con #read, B: Con iso]\n"
    "    (h: HEphReadIso[A, B] trn): (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_nom_iso[A: Con #read](h: HReadNomIso[A] iso)\n"
    "    : (A->String iso^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_nom_left_iso[B: Con iso](h: HGenArrow[String iso, B] iso)\n"
    "    : (B^ | None)\n"
    "  =>\n"
    "    h.f = None\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoRecoverLiftExtractedIsoReadOrBoxFieldToVal)
{
  const char* src =
    "class BoxRead[A: String #read]\n"
    "  var f: (A | None) = None\n"
    "class BoxBox[A: String box]\n"
    "  var f: (A | None) = None\n"
    "class Stash[T]\n"
    "  var v: (T | None) = None\n"
    "  fun ref put(x: (T | None)): None =>\n"
    "    v = consume x\n"
    "    None\n"
    "class C\n"
    "  fun bad_read[A: String #read](b: BoxRead[A] iso)\n"
    "    : (BoxRead[A] iso^, (String val | None))\n"
    "  =>\n"
    "    recover\n"
    "      let b': BoxRead[A] iso = consume b\n"
    "      let x = (b'.f = None)\n"
    "      (consume b', x)\n"
    "    end\n"
    "  fun bad_box[A: String box](b: BoxBox[A] iso)\n"
    "    : (BoxBox[A] iso^, (String val | None))\n"
    "  =>\n"
    "    recover\n"
    "      let b': BoxBox[A] iso = consume b\n"
    "      let x = (b'.f = None)\n"
    "      (consume b', x)\n"
    "    end\n"
    "  fun bad_consume_read[A: String #read](b: BoxRead[A] iso)\n"
    "    : (BoxRead[A] iso^, (String val | None))\n"
    "  =>\n"
    "    recover\n"
    "      let b': BoxRead[A] iso = consume b\n"
    "      let s = Stash[iso->(box->A)]\n"
    "      b'.f = s.put(consume b'.f)\n"
    "      (consume b', s.v)\n"
    "    end\n"
    "  fun box bad_this_box(b: BoxRead[this->String box] iso)\n"
    "    : (BoxRead[this->String box] iso^, (String val | None))\n"
    "  =>\n"
    "    recover\n"
    "      let b': BoxRead[this->String box] iso = consume b\n"
    "      let x = (b'.f = None)\n"
    "      (consume b', x)\n"
    "    end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoRecoverIsoLiftNonEphemeralArrowToEphemeral)
{
  const char* src =
    "class Pair[A]\n"
    "  var a: A\n"
    "  new ref create(s: A) => a = consume s\n"
    "class C\n"
    "  fun bad_ref[A: String ref](p: Pair[A] iso): String iso^ =>\n"
    "    recover iso\n"
    "      let p': Pair[A] iso = consume p\n"
    "      p'.a\n"
    "    end\n"
    "  fun bad_trn[A: String trn](p: Pair[A] iso): String iso^ =>\n"
    "    recover iso\n"
    "      let p': Pair[A] iso = consume p\n"
    "      p'.a\n"
    "    end\n"
    "  fun bad_tuple_ref[A: String ref](p: Pair[A] iso)\n"
    "    : (String iso^, Pair[A] iso^)\n"
    "  =>\n"
    "    recover iso\n"
    "      let p': Pair[A] iso = consume p\n"
    "      (p'.a, consume p')\n"
    "    end\n"
    "  fun bad_tuple_trn[A: String trn](p: Pair[A] iso)\n"
    "    : (String iso^, Pair[A] iso^)\n"
    "  =>\n"
    "    recover iso\n"
    "      let p': Pair[A] iso = consume p\n"
    "      (p'.a, consume p')\n"
    "    end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "can't recover to this capability",
    "can't recover to this capability",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, RecoverExtractedTrnReadFieldLiftsToValWhenOriginDoesNotEscape)
{
  const char* src =
    "class BoxRead[A: String #read]\n"
    "  var f: (A | None) = None\n"
    "class BoxRef[A: String ref]\n"
    "  var f: (A | None) = None\n"
    "class BoxTrn[A: String trn]\n"
    "  var f: (A | None) = None\n"
    "class HReadRef[A: Con #read, B: String ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadNom[A: Con #read]\n"
    "  var f: (A->String ref | None) = None\n"
    "class C\n"
    "  fun ok_explicit_val[A: String #read](): (String val | None) =>\n"
    "    recover val\n"
    "      let b: BoxRead[A] trn = BoxRead[A]\n"
    "      b.f = None\n"
    "    end\n"
    "  fun ok_bare_read[A: String #read](): (String val | None) =>\n"
    "    recover\n"
    "      let b: BoxRead[A] trn = BoxRead[A]\n"
    "      b.f = None\n"
    "    end\n"
    "  fun ok_bare_ref_val[A: String ref](): (String val | None) =>\n"
    "    recover\n"
    "      let b: BoxRef[A] trn = BoxRef[A]\n"
    "      b.f = None\n"
    "    end\n"
    "  fun ok_bare_ref_box[A: String ref](): (String box | None) =>\n"
    "    recover\n"
    "      let b: BoxRef[A] trn = BoxRef[A]\n"
    "      b.f = None\n"
    "    end\n"
    "  fun ok_bare_trn[A: String trn](): (String val | None) =>\n"
    "    recover\n"
    "      let b: BoxTrn[A] trn = BoxTrn[A]\n"
    "      b.f = None\n"
    "    end\n"
    "  fun ok_bare_arrow[A: Con #read, B: String ref](): (String val | None) =>\n"
    "    recover\n"
    "      let h: HReadRef[A, B] trn = HReadRef[A, B]\n"
    "      h.f = None\n"
    "    end\n"
    "  fun ok_bare_nom_arrow[A: Con #read](): (String val | None) =>\n"
    "    recover\n"
    "      let h: HReadNom[A] trn = HReadNom[A]\n"
    "      h.f = None\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoRecoverTrnOriginEscapingWithExtractedBoxField)
{
  const char* src =
    "class BoxRef[A: String ref]\n"
    "  var f: (A | None) = None\n"
    "class C\n"
    "  fun bad_field_first[A: String ref]()\n"
    "    : ((String val | None), BoxRef[A] iso^)\n"
    "  =>\n"
    "    recover\n"
    "      let b: BoxRef[A] trn = BoxRef[A]\n"
    "      let x = (b.f = None)\n"
    "      (x, consume b)\n"
    "    end\n"
    "  fun bad_origin_first[A: String ref]()\n"
    "    : (BoxRef[A] iso^, (String val | None))\n"
    "  =>\n"
    "    recover\n"
    "      let b: BoxRef[A] trn = BoxRef[A]\n"
    "      let x = (b.f = None)\n"
    "      (consume b, x)\n"
    "    end\n";

  const char* errs[] = {
    "can't recover to this capability",
    "can't recover to this capability",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoAssignIncompatibleIsectFieldThroughIsoOrTrn)
{
  const char* src =
    "interface I1\n"
    "interface I2\n"
    "class BadTrnRef\n"
    "  var u: ((I1 trn & I2 ref) | None)\n"
    "  new create() ? => error\n"
    "class C\n"
    "  fun bad_direct(b: BadTrnRef iso) =>\n"
    "    b.u = None\n"
    "  fun bad_tuple(b: BadTrnRef iso) =>\n"
    "    var n: U32 = 0\n"
    "    (b.u, n) = (None, U32(1))\n"
    "  fun bad_direct_trn(b: BadTrnRef trn) =>\n"
    "    b.u = None\n"
    "  fun bad_tuple_trn(b: BadTrnRef trn) =>\n"
    "    var n: U32 = 0\n"
    "    (b.u, n) = (None, U32(1))\n";

  const char* errs[] = {
    "I1 trn and I2 ref can't be members of the same intersection type: every "
      "member must have the same capability and ephemerality",
    "Invalid type for field of assignment",
    "Invalid type for field of assignment",
    "Invalid type for field of assignment",
    "Invalid type for field of assignment",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoConsumeIncompatibleIsectFieldThroughIsoOrTrn)
{
  const char* src =
    "interface I1\n"
    "interface I2\n"
    "class BadIsect\n"
    "  var f: (I1 ref & I2 val)\n"
    "  var u: ((I1 ref & I2 val) | None)\n"
    "  new create() ? => error\n"
    "class C\n"
    "  fun drop_u(x: Any tag): None => None\n"
    "  fun bad_iso(b: BadIsect iso) =>\n"
    "    b.u = drop_u(consume b.u)\n"
    "  fun bad_trn(b: BadIsect trn) =>\n"
    "    b.u = drop_u(consume b.u)\n"
    "  fun bad_iso_direct(b: BadIsect iso) =>\n"
    "    b.f = consume b.f\n"
    "  fun bad_trn_direct(b: BadIsect trn) =>\n"
    "    b.f = consume b.f\n";

  const char* errs[] = {
    "I1 ref and I2 val can't be members of the same intersection type: every "
      "member must have the same capability and ephemerality",
    "I1 ref and I2 val can't be members of the same intersection type: every "
      "member must have the same capability and ephemerality",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoConsumeFieldIsoOrTrnReceiverAsMutable)
{
  const char* src =
    "class Pair\n"
    "  var r: String ref = String\n"
    "  var t: String trn = recover trn String end\n"
    "  var b: String box = \"\"\n"
    "  fun iso bad_this_iso_ref(c: C) =>\n"
    "    r = c.take_box(consume r)\n"
    "  fun trn bad_this_trn_ref(c: C) =>\n"
    "    r = c.stash_trn(consume r)\n"
    "class Inner\n"
    "  var a: String ref = String\n"
    "class Outer\n"
    "  var inner: Inner ref = Inner\n"
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class C\n"
    "  fun stash_iso(s: String iso): String iso^ => recover iso String end\n"
    "  fun stash_trn(s: String trn): String iso^ => recover iso String end\n"
    "  fun take_box(s: String box): String iso^ => recover iso String end\n"
    "  fun take_val(s: String val): String iso^ => recover iso String end\n"
    "  fun take_opt_iso(s: (String iso | None)): None => None\n"
    "  fun take_opt_iso_arrow[A](s: (iso->A^ | None)): None => None\n"
    "  fun take_opt_trn_arrow[A](s: (trn->A^ | None)): None => None\n"
    "  fun bad_iso_ref(p: Pair iso) =>\n"
    "    p.r = stash_iso(consume p.r)\n"
    "  fun bad_iso_ref_box(p: Pair iso) =>\n"
    "    p.r = take_box(consume p.r)\n"
    "  fun bad_iso_box_box(p: Pair iso) =>\n"
    "    p.b = take_box(consume p.b)\n"
    "  fun bad_trn_ref(p: Pair trn) =>\n"
    "    p.r = stash_trn(consume p.r)\n"
    "  fun bad_trn_box_val(p: Pair trn) =>\n"
    "    p.b = take_val(consume p.b)\n"
    "  fun bad_iso_trn(p: Pair iso) =>\n"
    "    p.t = stash_iso(consume p.t)\n"
    "  fun bad_trn_trn(p: Pair trn) =>\n"
    "    p.t = stash_trn(consume p.t)\n"
    "  fun bad_nested_iso(o: Outer iso) =>\n"
    "    o.inner.a = stash_iso(consume o.inner.a)\n"
    "  fun bad_generic_ref_iso[A: String ref](b: BoxOpt[A] iso) =>\n"
    "    b.f = take_opt_iso(consume b.f)\n"
    "  fun bad_generic_read_iso[A: Any #read](b: BoxOpt[A] iso) =>\n"
    "    b.f = take_opt_iso_arrow[A](consume b.f)\n"
    "  fun bad_generic_read_trn[A: Any #read](b: BoxOpt[A] trn) =>\n"
    "    b.f = take_opt_trn_arrow[A](consume b.f)\n";

  const char* errs[] = {
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    "argument not assignable to parameter",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoConsumeFieldWithStrongerExplicitCap)
{
  const char* src =
    "class Pair\n"
    "  var r: String ref = String\n"
    "  var t: String trn = recover trn String end\n"
    "  var b: String box = \"\"\n"
    "  fun iso bad_this_iso_ref_box(c: C) =>\n"
    "    r = c.take_box(consume box r)\n"
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class C\n"
    "  fun take_box(s: String box): String iso^ => recover iso String end\n"
    "  fun take_val(s: String val): String iso^ => recover iso String end\n"
    "  fun take_trn(s: String trn): String iso^ => recover iso String end\n"
    "  fun take_opt_box(s: (Any box | None)): None => None\n"
    "  fun bad_iso_ref_val(p: Pair iso) =>\n"
    "    p.r = take_val(consume val p.r)\n"
    "  fun bad_iso_ref_box(p: Pair iso) =>\n"
    "    p.r = take_box(consume box p.r)\n"
    "  fun bad_iso_box_box(p: Pair iso) =>\n"
    "    p.b = take_box(consume box p.b)\n"
    "  fun bad_trn_ref_val(p: Pair trn) =>\n"
    "    p.r = take_val(consume val p.r)\n"
    "  fun bad_iso_trn_trn(p: Pair iso) =>\n"
    "    p.t = take_trn(consume trn p.t)\n"
    "  fun bad_trn_trn_trn(p: Pair trn) =>\n"
    "    p.t = take_trn(consume trn p.t)\n"
    "  fun bad_generic_ref_iso_box[A: String ref](b: BoxOpt[A] iso) =>\n"
    "    b.f = take_opt_box(consume box b.f)\n"
    "  fun bad_generic_ref_trn_val[A: String ref](b: BoxOpt[A] trn) =>\n"
    "    b.f = take_opt_box(consume val b.f)\n"
    "  fun bad_typeparam_iso[P: Pair iso](p: P) =>\n"
    "    p.r = take_box(consume box p.r)\n"
    "  fun bad_typeparam_trn[P: Pair trn](p: P) =>\n"
    "    p.r = take_val(consume val p.r)\n";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoConsumeFieldExplicitCapReportsExtractedType)
{
  const char* src =
    "class Pair\n"
    "  var r: String ref = String\n"
    "class C\n"
    "  fun take_box(s: String box): String iso^ => recover iso String end\n"
    "  fun bad(p: Pair iso) =>\n"
    "    p.r = take_box(consume box p.r)\n";

  const char* errs[] = { "can't consume to this capability", NULL };
  const char* frame0[] = { "expression type is String tag", NULL };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ConsumeFieldUsesExtractingViewpoint)
{
  const char* src =
    "class Pair\n"
    "  var fi: String iso = recover iso String end\n"
    "  var ft: String trn = recover trn String end\n"
    "  var fr: String ref = String\n"
    "  var fb: String box = \"\"\n"
    "  fun iso ok_this_iso(c: C) =>\n"
    "    fr = c.take_tag(consume fr)\n"
    "  fun trn ok_this_trn(c: C) =>\n"
    "    fr = c.take_box(consume fr)\n"
    "class Inner\n"
    "  var a: String ref = String\n"
    "class Outer\n"
    "  var inner: Inner ref = Inner\n"
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class C\n"
    "  fun swap_iso(s: String iso): String iso^ => consume s\n"
    "  fun swap_trn(s: String trn): String trn^ => consume s\n"
    "  fun take_ref(s: String ref): String ref => s\n"
    "  fun take_val(s: String val): String iso^ => recover iso String end\n"
    "  fun take_box(s: String box): String iso^ => recover iso String end\n"
    "  fun take_tag(s: String tag): String iso^ => recover iso String end\n"
    "  fun take_opt_tag(s: (Any tag | None)): None => None\n"
    "  fun take_opt_box(s: (Any box | None)): None => None\n"
    "  fun ok_iso_iso(p: Pair iso) =>\n"
    "    p.fi = swap_iso(consume p.fi)\n"
    "  fun ok_iso_iso_to_val(p: Pair iso) =>\n"
    "    p.fi = take_val(consume val p.fi)\n"
    "  fun ok_trn_iso(p: Pair trn) =>\n"
    "    p.fi = swap_iso(consume p.fi)\n"
    "  fun ok_trn_iso_to_val(p: Pair trn) =>\n"
    "    p.fi = take_val(consume val p.fi)\n"
    "  fun ok_iso_ref_tag(p: Pair iso) =>\n"
    "    p.fr = take_tag(consume p.fr)\n"
    "  fun ok_iso_ref_consume_tag(p: Pair iso) =>\n"
    "    p.fr = take_tag(consume tag p.fr)\n"
    "  fun ok_iso_box_tag(p: Pair iso) =>\n"
    "    p.fb = take_tag(consume p.fb)\n"
    "  fun ok_trn_ref_box(p: Pair trn) =>\n"
    "    p.fr = take_box(consume p.fr)\n"
    "  fun ok_trn_ref_consume_box(p: Pair trn) =>\n"
    "    p.fr = take_box(consume box p.fr)\n"
    "  fun ok_trn_box_box(p: Pair trn) =>\n"
    "    p.fb = take_box(consume p.fb)\n"
    "  fun ok_iso_trn_val(p: Pair iso) =>\n"
    "    p.ft = take_val(consume p.ft)\n"
    "  fun ok_iso_trn_consume_val(p: Pair iso) =>\n"
    "    p.ft = take_val(consume val p.ft)\n"
    "  fun ok_trn_trn_val(p: Pair trn) =>\n"
    "    p.ft = take_val(consume p.ft)\n"
    "  fun ok_trn_trn_consume_val(p: Pair trn) =>\n"
    "    p.ft = take_val(consume val p.ft)\n"
    "  fun ok_ref_iso(p: Pair ref) =>\n"
    "    p.fi = swap_iso(consume p.fi)\n"
    "  fun ok_ref_trn(p: Pair ref) =>\n"
    "    p.ft = swap_trn(consume p.ft)\n"
    "  fun ok_ref_trn_to_val(p: Pair ref) =>\n"
    "    p.ft = take_val(consume val p.ft)\n"
    "  fun ok_ref_ref(p: Pair ref) =>\n"
    "    p.fr = take_ref(consume p.fr)\n"
    "  fun ok_nested_iso(o: Outer iso) =>\n"
    "    o.inner.a = take_tag(consume o.inner.a)\n"
    "  fun ok_generic_read_iso[A: Any #read](b: BoxOpt[A] iso) =>\n"
    "    b.f = take_opt_tag(consume b.f)\n"
    "  fun ok_generic_read_trn[A: Any #read](b: BoxOpt[A] trn) =>\n"
    "    b.f = take_opt_box(consume b.f)\n"
    "  fun ok_generic_read_trn_box[A: Any #read](b: BoxOpt[A] trn) =>\n"
    "    b.f = take_opt_box(consume box b.f)\n"
    "  fun ok_generic_read_trn_tag[A: Any #read](b: BoxOpt[A] trn) =>\n"
    "    b.f = take_opt_tag(consume tag b.f)\n"
    "  fun ok_generic_read_iso_tag[A: Any #read](b: BoxOpt[A] iso) =>\n"
    "    b.f = take_opt_tag(consume tag b.f)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, NoWriteTagToIsoBoxFieldInTupleOrParens)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "  var fu: (String box | None) = None\n"
    "  fun iso bad_this_tuple(tg: String tag) =>\n"
    "    (f, _) = (tg, \"\")\n"
    "  fun iso bad_this_paren(tg: String tag) =>\n"
    "    (f) = tg\n"
    "class Outer\n"
    "  var inner: Boxed ref = Boxed\n"
    "class GenBox[A]\n"
    "  var f: (A | None) = None\n"
    "type BoxedIso is Boxed iso\n"
    "class C\n"
    "  fun bad_tuple_first(i: Boxed iso, tg: String tag) =>\n"
    "    (i.f, _) = (tg, \"\")\n"
    "  fun bad_tuple_second(i: Boxed iso, tg: String tag) =>\n"
    "    (_, i.f) = (\"\", tg)\n"
    "  fun bad_paren(i: Boxed iso, tg: String tag) =>\n"
    "    (i.f) = tg\n"
    "  fun bad_nested_paren(i: Boxed iso, tg: String tag) =>\n"
    "    ((i.f)) = tg\n"
    "  fun bad_nested_tuple(i: Boxed iso, tg: String tag) =>\n"
    "    ((i.f, _), _) = ((tg, \"\"), \"\")\n"
    "  fun bad_paren_in_tuple(i: Boxed iso, tg: String tag) =>\n"
    "    ((i.f), _) = (tg, \"\")\n"
    "  fun bad_tuple_with_inferred_local(i: Boxed iso, tg: String tag) =>\n"
    "    (i.f, let x) = (tg, U64(1))\n"
    "  fun bad_union_field(i: Boxed iso, tg: String tag) =>\n"
    "    (i.fu, _) = (tg, \"\")\n"
    "  fun bad_nested_chain_tuple(o: Outer iso, tg: String tag) =>\n"
    "    (o.inner.f, _) = (tg, \"\")\n"
    "  fun bad_nested_chain_paren(o: Outer iso, tg: String tag) =>\n"
    "    (o.inner.f) = tg\n"
    "  fun bad_alias_tuple(i: BoxedIso, tg: String tag) =>\n"
    "    (i.f, _) = (tg, \"\")\n"
    "  fun bad_alias_paren(i: BoxedIso, tg: String tag) =>\n"
    "    (i.f) = tg\n"
    "  fun bad_generic_tuple[A: String box](\n"
    "    i: GenBox[A] iso, tg: String tag) =>\n"
    "    (i.f, _) = (tg, \"\")\n"
    "  fun bad_generic_paren[A: String box](\n"
    "    i: GenBox[A] iso, tg: String tag) =>\n"
    "    (i.f) = tg\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoWriteRefToIsoOrTrnRefFieldInTupleOrParens)
{
  const char* src =
    "class Boxed\n"
    "  var fr: String ref = String\n"
    "class C\n"
    "  fun bad_iso_tuple(i: Boxed iso, r: String ref) =>\n"
    "    (i.fr, _) = (r, \"\")\n"
    "  fun bad_iso_paren(i: Boxed iso, r: String ref) =>\n"
    "    (i.fr) = r\n"
    "  fun bad_trn_tuple(t: Boxed trn, r: String ref) =>\n"
    "    (t.fr, _) = (r, \"\")\n"
    "  fun bad_trn_paren(t: Boxed trn, r: String ref) =>\n"
    "    (t.fr) = r\n";

  const char* errs[] = {
    "not safe to write right side to left side",
    "not safe to write right side to left side",
    "not safe to write right side to left side",
    "not safe to write right side to left side",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, NoWriteValOrTagToTrnOrIsoRefAndTrnFieldsInTupleOrParens)
{
  const char* src =
    "class Boxed\n"
    "  var fr: String ref = String\n"
    "  var ft: String trn = recover trn String end\n"
    "class C\n"
    "  fun bad_trn_ref_tuple(t: Boxed trn) =>\n"
    "    (t.fr, _) = (\"val\", \"\")\n"
    "  fun bad_trn_ref_paren(t: Boxed trn) =>\n"
    "    (t.fr) = \"val\"\n"
    "  fun bad_iso_ref_tuple(i: Boxed iso, tg: String tag) =>\n"
    "    (i.fr, _) = (tg, \"\")\n"
    "  fun bad_iso_trn_tuple(i: Boxed iso) =>\n"
    "    (i.ft, _) = (\"val\", \"\")\n"
    "  fun bad_iso_trn_paren(i: Boxed iso, tg: String tag) =>\n"
    "    (i.ft) = tg\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    NULL
  };
  const char* frame0[] = {
    "String val is not a subtype of String ref^",
    "(String val, String val) is not a pairwise subtype of (String ref^, _)",
    NULL
  };
  const char* frame1[] = {
    "String val is not a subtype of String ref^",
    NULL
  };
  const char* frame2[] = {
    "String tag is not a subtype of String ref^",
    "(String tag, String val) is not a pairwise subtype of (String ref^, _)",
    NULL
  };
  const char* frame3[] = {
    "String val is not a subtype of String trn^",
    "(String val, String val) is not a pairwise subtype of (String trn^, _)",
    NULL
  };
  const char* frame4[] = {
    "String tag is not a subtype of String trn^",
    NULL
  };
  const char** frames[] = { frame0, frame1, frame2, frame3, frame4, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, NoWriteAutoRecoveredNewRefToIsoOrTrnFieldInParens)
{
  const char* src =
    "trait Base\n"
    "class Item is Base\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "  var f: Base box = Item\n"
    "  var fr: Item ref = Item\n"
    "  var ft: Item trn = Item\n"
    "class C\n"
    "  fun bad_box(i: Boxed iso) =>\n"
    "    (i.f) = Item\n"
    "  fun bad_ref_iso(i: Boxed iso) =>\n"
    "    (i.fr) = Item\n"
    "  fun bad_ref_trn(t: Boxed trn) =>\n"
    "    (t.fr) = Item\n"
    "  fun bad_trn_iso(i: Boxed iso) =>\n"
    "    (i.ft) = Item\n";

  const char* errs[] = {
    "not safe to write right side to left side",
    "not safe to write right side to left side",
    "not safe to write right side to left side",
    "not safe to write right side to left side",
    NULL
  };
  const char* frame0[] = {
    "right side type: Item ref^",
    "left side type: Boxed iso",
    NULL
  };
  const char* frame1[] = {
    "right side type: Item ref^",
    "left side type: Boxed iso",
    NULL
  };
  const char* frame2[] = {
    "right side type: Item ref^",
    "left side type: Boxed trn",
    NULL
  };
  const char* frame3[] = {
    "right side type: Item trn^",
    "left side type: Boxed iso",
    NULL
  };
  const char** frames[] = { frame0, frame1, frame2, frame3, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest,
  NoWriteToLetOrEmbedFieldInTupleOrParensChecksDeclaredTypeAndReceiver)
{
  const char* src =
    "class Item\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "  let fl: String box = \"\"\n"
    "  embed fe: Item box = Item\n"
    "  let flr: Item ref = Item\n"
    "  embed fer: Item ref = Item\n"
    "class C\n"
    "  fun bad_let_tag_tuple(i: Boxed iso, tg: String tag) =>\n"
    "    (i.fl, _) = (tg, \"\")\n"
    "  fun bad_embed_tag_tuple(i: Boxed iso, tg: Item tag) =>\n"
    "    (i.fe, _) = (tg, \"\")\n"
    "  fun bad_let_unsafe_paren(i: Boxed iso, r: Item ref) =>\n"
    "    (i.flr) = r\n"
    "  fun bad_embed_unsafe_paren(i: Boxed iso, r: Item ref) =>\n"
    "    (i.fer) = r\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "not safe to write right side to left side",
    "not safe to write right side to left side",
    NULL
  };
  const char* frame0[] = {
    "String tag is not a subtype of String box^",
    "(String tag, String val) is not a pairwise subtype of (String box^, _)",
    NULL
  };
  const char* frame1[] = {
    "Item tag is not a subtype of Item box^",
    "(Item tag, String val) is not a pairwise subtype of (Item box^, _)",
    NULL
  };
  const char* frame2[] = {
    "right side type: Item ref",
    "left side type: Boxed iso",
    NULL
  };
  const char* frame3[] = {
    "right side type: Item ref",
    "left side type: Boxed iso",
    NULL
  };
  const char** frames[] = { frame0, frame1, frame2, frame3, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, NoWriteUnsafeFieldInTupleHasNoMisleadingLeftTypeFrame)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad(i: Boxed iso, r: String ref) =>\n"
    "    (_, i.f) = (\"\", r)\n";

  const char* errs[] = { "not safe to write right side to left side", NULL };
  const char* frame0[] = {
    "right side type: (String val, String ref)",
    NULL
  };
  const char** frames[] = { frame0, NULL };
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, NoWriteToParenthesizedFieldInBoxFun)
{
  const char* src =
    "class Inner\n"
    "  var f: U32 = 0\n"
    "class Boxed\n"
    "  var f: U32 = 0\n"
    "  var inner: Inner ref = Inner\n"
    "  fun box bad_paren() =>\n"
    "    (f) = 1\n"
    "  fun box bad_paren_this() =>\n"
    "    (this).f = 1\n"
    "  fun box bad_paren_nested_this() =>\n"
    "    (this.inner).f = 1\n";

  const char* errs[] = {
    "cannot write to a field in a box function",
    "cannot write to a field in a box function",
    "cannot write to a field in a box function",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, WriteValidValuesToIsoAndTrnFieldsInTupleOrParens)
{
  const char* src =
    "class Item\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "  var fb: String box = \"\"\n"
    "  var fr: String ref = String\n"
    "  var fi: Item iso = Item\n"
    "  var fsi: String iso = recover iso String end\n"
    "class Outer\n"
    "  var inner: Boxed ref = Boxed\n"
    "class C\n"
    "  fun ok_iso_box_tuple(i: Boxed iso) =>\n"
    "    (i.fb, _) = (\"ok\", \"\")\n"
    "  fun ok_iso_box_tuple_infer(i: Boxed iso): U64 =>\n"
    "    (i.fb, let x) = (\"ok\", U64(1))\n"
    "    x\n"
    "  fun ok_iso_box_paren(i: Boxed iso) =>\n"
    "    (i.fb) = \"ok\"\n"
    "  fun ok_iso_box_nested_tuple(i: Boxed iso) =>\n"
    "    ((i.fb, _), _) = ((\"ok\", \"\"), \"\")\n"
    "  fun ok_iso_nested_chain(o: Outer iso) =>\n"
    "    (o.inner.fb, _) = (\"ok\", \"\")\n"
    "  fun ok_iso_newref_paren(i: Boxed iso) =>\n"
    "    (i.fi) = Item\n"
    "  fun ok_iso_ref_tuple(i: Boxed iso) =>\n"
    "    (i.fr, _) = (recover iso String end, \"\")\n"
    "  fun ok_ephemeral_iso_tuple(i: Boxed iso, s: String iso) =>\n"
    "    ((consume i).fsi, _) = (consume s, \"\")\n"
    "  fun ok_trn_box_tuple(t: Boxed trn, s: String trn) =>\n"
    "    (t.fb, _) = (consume s, \"\")\n"
    "  fun ok_trn_ref_paren(t: Boxed trn, s: String trn) =>\n"
    "    (t.fr) = consume s\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, WriteTupleIntoUnionFieldThroughIsoOrTrn)
{
  const char* src =
    "class Boxed\n"
    "  var fb: ((U64, (String box | U8)) | None) = None\n"
    "  var fr: ((U64, (String ref | U8)) | None) = None\n"
    "  var fnested: ((String box, ((U8, U8) | String box)) | None) = None\n"
    "  new iso create() => None\n"
    "  new trn create_trn() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i1: Boxed iso = Boxed\n"
    "    i1.fb = (U64(1), \"hi\")\n"
    "    (i1.fb) = (U64(2), \"hi\")\n"
    "    (i1.fb, _) = ((U64(3), \"hi\"), \"\")\n"
    "    i1.fr = (U64(1), recover iso String end)\n"
    "    (i1.fr) = (U64(2), recover iso String end)\n"
    "    let t1: Boxed trn = Boxed.create_trn()\n"
    "    let s1: String trn = recover trn String end\n"
    "    t1.fr = (U64(1), consume s1)\n"
    "    let s2: String trn = recover trn String end\n"
    "    (t1.fr) = (U64(2), consume s2)\n"
    "    let i2: Boxed iso = Boxed\n"
    "    i2.fnested = (\"hi\", (U8(1), U8(2)))\n"
    "    (i2.fnested) = (\"hi\", (U8(3), U8(4)))\n"
    "    let r2: Boxed ref = consume i2\n"
    "    match r2.fnested\n"
    "    | (let x: String box, (let a: U8, let b: U8)) =>\n"
    "      let _: (String box, U8, U8) = (x, a, b)\n"
    "    end\n"
    "    let t2: Boxed trn = Boxed.create_trn()\n"
    "    let st1: String trn = recover trn String end\n"
    "    (consume t2).fnested = (consume st1, (U8(1), U8(2)))\n"
    "    let t3: Boxed trn = Boxed.create_trn()\n"
    "    let st2: String trn = recover trn String end\n"
    "    ((consume t3).fnested) = (consume st2, (U8(3), U8(4)))\n";

  DO(test_compile(src, "verify"));

  ast_t* create = lookup_member("Main", "create");
  ASSERT_ID(TK_NEW, create);
  ast_t* body = ast_childidx(create, 7);
  ASSERT_ID(TK_SEQ, body);

  auto rhs_type = [&](size_t stmt_idx) -> const char* {
    ast_t* stmt = ast_childidx(body, stmt_idx);
    EXPECT_EQ(TK_ASSIGN, ast_id(stmt));
    return ast_print_type(ast_type(ast_childidx(stmt, 1)), opt.strtab);
  };

  const char* fb_direct = rhs_type(1);
  ASSERT_NE(nullptr, strstr(fb_direct, "(String box | U8 val)")) << fb_direct;
  const char* fb_paren = rhs_type(2);
  ASSERT_NE(nullptr, strstr(fb_paren, "(String box | U8 val)")) << fb_paren;

  ast_t* fb_tuple_stmt = ast_childidx(body, 3);
  ASSERT_ID(TK_ASSIGN, fb_tuple_stmt);
  ast_t* fb_tuple_elem0 = ast_child(ast_childidx(fb_tuple_stmt, 1));
  const char* fb_tuple = ast_print_type(ast_type(fb_tuple_elem0), opt.strtab);
  ASSERT_NE(nullptr, strstr(fb_tuple, "(String box | U8 val)")) << fb_tuple;

  const char* fr_iso_direct = rhs_type(4);
  ASSERT_NE(nullptr, strstr(fr_iso_direct, "(String ref | U8 val)"))
    << fr_iso_direct;
  const char* fr_iso_paren = rhs_type(5);
  ASSERT_NE(nullptr, strstr(fr_iso_paren, "(String ref | U8 val)"))
    << fr_iso_paren;
  const char* fr_trn_direct = rhs_type(8);
  ASSERT_NE(nullptr, strstr(fr_trn_direct, "(String ref | U8 val)"))
    << fr_trn_direct;
  const char* fr_trn_paren = rhs_type(10);
  ASSERT_NE(nullptr, strstr(fr_trn_paren, "(String ref | U8 val)"))
    << fr_trn_paren;

  const char* fnested_direct = rhs_type(12);
  ASSERT_NE(nullptr,
    strstr(fnested_direct, "((U8 val, U8 val) | String box)"))
    << fnested_direct;
  const char* fnested_paren = rhs_type(13);
  ASSERT_NE(nullptr,
    strstr(fnested_paren, "((U8 val, U8 val) | String box)"))
    << fnested_paren;
  const char* fnested_eph_direct = rhs_type(18);
  ASSERT_NE(nullptr,
    strstr(fnested_eph_direct, "((U8 val, U8 val) | String box)"))
    << fnested_eph_direct;
  const char* fnested_eph_paren = rhs_type(21);
  ASSERT_NE(nullptr,
    strstr(fnested_eph_paren, "((U8 val, U8 val) | String box)"))
    << fnested_eph_paren;

  DO(test_compile(src, "ir"));
}

TEST_F(CapSafetyTest, CallWithTupleIntoUnionArgPreservesEphemeralAndAutoRecover)
{
  const char* src =
    "class Boxed\n"
    "  new iso create() => None\n"
    "  new ref create_ref() => None\n"
    "  fun ref take_direct(x: ((U64, (String val | String ref)) | Bool)) =>\n"
    "    None\n"
    "  fun ref take_nested(\n"
    "    x: (((U64, (String val | String ref)) | Bool), U64)) =>\n"
    "    None\n"
    "  fun box make_direct(\n"
    "    x: ((U64, (String val | String ref)) | Bool)): U64 =>\n"
    "    1\n"
    "  fun box make_nested(\n"
    "    x: (((U64, (String val | String ref)) | Bool), U64)): U64 =>\n"
    "    2\n"
    "primitive Helper\n"
    "  fun take_iso_direct(x: ((U64, (String iso | None)) | Bool)) => None\n"
    "  fun take_iso_nested(\n"
    "    x: (((U64, (String iso | None)) | Bool), U64)) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s1: String iso = recover iso String end\n"
    "    Helper.take_iso_direct((U64(1), consume s1))\n"
    "    let s2: String iso = recover iso String end\n"
    "    Helper.take_iso_nested(((U64(1), consume s2), U64(0)))\n"
    "    let b: Boxed iso = Boxed\n"
    "    b.take_direct((U64(1), \"hi\"))\n"
    "    b.take_nested(((U64(1), \"hi\"), U64(0)))\n"
    "    b.>take_direct((U64(1), \"hi\"))\n"
    "    b.>take_nested(((U64(1), \"hi\"), U64(0)))\n"
    "    let br: Boxed ref = Boxed.create_ref()\n"
    "    let _: U64 = recover val br.make_direct((U64(1), \"hi\")) end\n"
    "    let _: U64 = recover val\n"
    "      br.make_nested(((U64(1), \"hi\"), U64(0)))\n"
    "    end\n"
    "    let _: U64 = recover val\n"
    "      br.>make_direct((U64(1), \"hi\"))\n"
    "      U64(0)\n"
    "    end\n";

  DO(test_compile(src, "verify"));

  ast_t* create = lookup_member("Main", "create");
  ASSERT_ID(TK_NEW, create);
  ast_t* body = ast_childidx(create, 7);
  ASSERT_ID(TK_SEQ, body);

  auto call_arg0_type = [&](ast_t* call) -> const char* {
    EXPECT_EQ(TK_CALL, ast_id(call));
    ast_t* pos = ast_childidx(call, 1);
    return ast_print_type(ast_type(ast_child(pos)), opt.strtab);
  };

  auto stmt_call_arg0_type = [&](size_t idx) -> const char* {
    return call_arg0_type(ast_childidx(body, idx));
  };

  auto recover_call_arg0_type = [&](size_t idx) -> const char* {
    ast_t* stmt = ast_childidx(body, idx);
    EXPECT_EQ(TK_ASSIGN, ast_id(stmt));
    ast_t* rec = ast_childidx(stmt, 1);
    EXPECT_EQ(TK_RECOVER, ast_id(rec));
    ast_t* rec_seq = ast_childidx(rec, 1);
    EXPECT_EQ(TK_SEQ, ast_id(rec_seq));
    return call_arg0_type(ast_child(rec_seq));
  };

  const char* iso_direct = stmt_call_arg0_type(1);
  ASSERT_NE(nullptr, strstr(iso_direct, "(String iso | None val)"))
    << iso_direct;
  const char* iso_nested = stmt_call_arg0_type(3);
  ASSERT_NE(nullptr, strstr(iso_nested, "(String iso | None val)"))
    << iso_nested;
  const char* recv_direct = stmt_call_arg0_type(5);
  ASSERT_NE(nullptr, strstr(recv_direct, "(String val | String ref)"))
    << recv_direct;
  const char* recv_nested = stmt_call_arg0_type(6);
  ASSERT_NE(nullptr, strstr(recv_nested, "(String val | String ref)"))
    << recv_nested;
  const char* chain_direct = stmt_call_arg0_type(7);
  ASSERT_NE(nullptr, strstr(chain_direct, "(String val | String ref)"))
    << chain_direct;
  const char* chain_nested = stmt_call_arg0_type(8);
  ASSERT_NE(nullptr, strstr(chain_nested, "(String val | String ref)"))
    << chain_nested;
  const char* rec_direct = recover_call_arg0_type(10);
  ASSERT_NE(nullptr, strstr(rec_direct, "(String val | String ref)"))
    << rec_direct;
  const char* rec_nested = recover_call_arg0_type(11);
  ASSERT_NE(nullptr, strstr(rec_nested, "(String val | String ref)"))
    << rec_nested;
  const char* rec_chain = recover_call_arg0_type(12);
  ASSERT_NE(nullptr, strstr(rec_chain, "(String val | String ref)"))
    << rec_chain;

  DO(test_compile(src, "ir"));
}

TEST_F(CapSafetyTest, ConstructorAutoRecoverWithTupleIntoUnionArg)
{
  const char* src =
    "class Boxed\n"
    "  new create(x: ((U64, (String val | String ref)) | Bool)) => None\n"
    "  new create_nested(\n"
    "    x: (((U64, (String val | String ref)) | Bool), U64)) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b1: Boxed iso = Boxed((U64(1), \"hi\"))\n"
    "    let b2: Boxed iso = Boxed.create_nested(((U64(1), \"hi\"), U64(0)))\n"
    "    let b3: Boxed val = Boxed((U64(1), \"hi\"))\n"
    "    let b4: Boxed trn = Boxed.create_nested(((U64(1), \"hi\"), U64(0)))\n"
    "    let b5: Boxed iso = Boxed((let k: U64 = 1; (k, \"hi\")))\n"
    "    let _: (Boxed iso, Boxed iso, Boxed val, Boxed trn, Boxed iso) =\n"
    "      (consume b1, consume b2, b3, consume b4, consume b5)\n";

  DO(test_compile(src, "verify"));

  ast_t* create = lookup_member("Main", "create");
  ASSERT_ID(TK_NEW, create);
  ast_t* body = ast_childidx(create, 7);
  ASSERT_ID(TK_SEQ, body);

  auto ctor_arg0_type = [&](size_t idx) -> const char* {
    ast_t* stmt = ast_childidx(body, idx);
    EXPECT_EQ(TK_ASSIGN, ast_id(stmt));
    ast_t* call = ast_childidx(stmt, 1);
    EXPECT_EQ(TK_CALL, ast_id(call));
    ast_t* pos = ast_childidx(call, 1);
    return ast_print_type(ast_type(ast_child(pos)), opt.strtab);
  };

  const char* b1_arg = ctor_arg0_type(0);
  ASSERT_NE(nullptr, strstr(b1_arg, "(String val | String ref)")) << b1_arg;
  const char* b2_arg = ctor_arg0_type(1);
  ASSERT_NE(nullptr, strstr(b2_arg, "(String val | String ref)")) << b2_arg;
  const char* b5_arg = ctor_arg0_type(4);
  ASSERT_NE(nullptr, strstr(b5_arg, "(String val | String ref)")) << b5_arg;

  DO(test_compile(src, "ir"));

  const char* bad_src =
    "class Boxed\n"
    "  new create(x: ((U64, (String val | String ref)) | Bool)) => None\n"
    "class C\n"
    "  fun bad_direct(r: String ref) =>\n"
    "    let b: Boxed iso = Boxed((U64(1), r))\n"
    "  fun bad_seq(r: String ref) =>\n"
    "    let b: Boxed iso = Boxed((let k: U64 = 1; (k, r)))\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(CapSafetyTest, PartialApplicationWithTupleIntoUnionArg)
{
  const char* src =
    "class A\n"
    "  new ref create() => None\n"
    "class B\n"
    "  new ref create() => None\n"
    "class Boxed\n"
    "  new iso create() => None\n"
    "  fun ref take_ref_recv(\n"
    "    x: ((U64, (String val | String ref)) | Bool), y: U64): U64 =>\n"
    "    y\n"
    "primitive Helper\n"
    "  fun take_val(\n"
    "    x: ((U64, ((U8, U8) | String val)) | None), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_second(\n"
    "    y: U64, x: ((U64, ((U8, U8) | String val)) | None)): U64 =>\n"
    "    y\n"
    "  fun take_iso(\n"
    "    x: ((U64, ((U8, U8) | String iso)) | Bool), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_iso_nested(\n"
    "    x: (((U64, ((U8, U8) | String iso)) | Bool), U64), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_trn(\n"
    "    x: ((U64, ((U8, U8) | String trn)) | Bool), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_trn_nested(\n"
    "    x: (((U64, ((U8, U8) | String trn)) | Bool), U64), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_ref(\n"
    "    x: ((U64, ((U8, U8) | String ref)) | Bool), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_ref_nested(\n"
    "    x: (((U64, ((U8, U8) | String ref)) | Bool), U64), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_box(\n"
    "    x: ((U64, ((U8, U8) | String box)) | Bool), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_box_nested(\n"
    "    x: (((U64, ((U8, U8) | String box)) | Bool), U64), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_box_apply(\n"
    "    x: ((U64, (String box | Boxed ref)) | Bool), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_multi_arm(\n"
    "    x: ((U64, (A ref | B ref)) | (U64, A box)), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_wrapped_ref(\n"
    "    x: (((U64, ((U8, U8) | String ref)), U64) | Bool), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_box_widen(\n"
    "    x: ((String box, ((U8, U8) | String box)) | None), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_ref_widen(\n"
    "    x: ((A ref, ((U8, U8) | String ref)) | None), y: U64): U64 =>\n"
    "    y\n"
    "  fun take_trn_recover(\n"
    "    x: ((U64, (A box | A ref)) | Bool), y: U64): U64 =>\n"
    "    y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f_val: {(U64): U64} val =\n"
    "      Helper~take_val((U64(1), (U8(2), U8(3))))\n"
    "    let f_second: {(U64): U64} val =\n"
    "      Helper~take_second(where x = (U64(1), (U8(2), U8(3))))\n"
    "    let f_iso = Helper~take_iso((U64(1), (U8(2), U8(3))))\n"
    "    let f_iso_n = Helper~take_iso_nested(((U64(1), (U8(2), U8(3))), 0))\n"
    "    let f_trn = Helper~take_trn((U64(1), (U8(2), U8(3))))\n"
    "    let f_trn_n = Helper~take_trn_nested(((U64(1), (U8(2), U8(3))), 0))\n"
    "    let f_ref: {(U64): U64} val =\n"
    "      Helper~take_ref((U64(1), (U8(2), U8(3))))\n"
    "    let f_ref_n: {(U64): U64} val =\n"
    "      Helper~take_ref_nested(((U64(1), (U8(2), U8(3))), 0))\n"
    "    let f_box: {(U64): U64} val =\n"
    "      Helper~take_box((U64(1), (U8(2), U8(3))))\n"
    "    let f_box_n: {(U64): U64} val =\n"
    "      Helper~take_box_nested(((U64(1), (U8(2), U8(3))), 0))\n"
    "    let sb: String box = \"hi\"\n"
    "    let f_box_apply: {(U64): U64} box =\n"
    "      Helper~take_box_apply((U64(1), sb))\n"
    "    let a: A ref = A\n"
    "    let f_multi_arm: {(U64): U64} box =\n"
    "      Helper~take_multi_arm((U64(1), a))\n"
    "    let inner: (U64, (U8, U8)) = (U64(1), (U8(2), U8(3)))\n"
    "    let f_wrap_ref: {(U64): U64} val =\n"
    "      Helper~take_wrapped_ref((inner, U64(0)))\n"
    "    let f_box_widen: {(U64): U64} box =\n"
    "      Helper~take_box_widen((sb, (U8(2), U8(3))))\n"
    "    let f_ref_widen = Helper~take_ref_widen((a, (U8(2), U8(3))))\n"
    "    let at: A trn = A\n"
    "    let f_trn_val: Any val =\n"
    "      Helper~take_trn_recover((U64(1), consume at))\n"
    "    let b: Boxed iso = Boxed\n"
    "    let f_recv = (consume b)~take_ref_recv((U64(1), \"hi\"))\n"
    "    let _: (U64, Any val) = (f_val(1) + f_second(1) + f_iso(1) +\n"
    "      f_iso_n(1) + f_trn(1) + f_trn_n(1) + f_ref(1) + f_ref_n(1) +\n"
    "      f_box(1) + f_box_n(1) + f_box_apply(1) + f_multi_arm(1) +\n"
    "      f_wrap_ref(1) + f_box_widen(1) + f_ref_widen(1) + f_recv(1),\n"
    "      f_trn_val)\n";

  DO(test_compile(src, "verify"));

  ast_t* create = lookup_member("Main", "create");
  ASSERT_ID(TK_NEW, create);
  ast_t* body = ast_childidx(create, 7);
  ASSERT_ID(TK_SEQ, body);

  // Check that the synthesized anonymous constructor call captures the widened
  // tuple type for val, trailing-named, box, and ref partial applications.
  auto partial_capture_type = [&](size_t idx) -> const char* {
    ast_t* stmt = ast_childidx(body, idx);
    EXPECT_EQ(TK_ASSIGN, ast_id(stmt));
    ast_t* rhs = ast_childidx(stmt, 1);
    while(ast_id(rhs) == TK_SEQ)
      rhs = ast_childlast(rhs);
    EXPECT_EQ(TK_CALL, ast_id(rhs));
    ast_t* pos = ast_childidx(rhs, 1);
    return ast_print_type(ast_type(ast_child(pos)), opt.strtab);
  };

  const char* cap_val = partial_capture_type(0);
  ASSERT_NE(nullptr, strstr(cap_val, "((U8 val, U8 val) | String val)"))
    << cap_val;
  const char* cap_second = partial_capture_type(1);
  ASSERT_NE(nullptr, strstr(cap_second, "((U8 val, U8 val) | String val)"))
    << cap_second;
  const char* cap_box_widen = partial_capture_type(16);
  ASSERT_NE(nullptr,
    strstr(cap_box_widen, "((U8 val, U8 val) | String box)"))
    << cap_box_widen;
  const char* cap_ref_widen = partial_capture_type(17);
  ASSERT_NE(nullptr,
    strstr(cap_ref_widen, "((U8 val, U8 val) | String ref)"))
    << cap_ref_widen;

  DO(test_compile(src, "ir"));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleTwoRefsValAndRefRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    (let a: String val, let b: String ref) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleTwoRefsIsoAndIsoRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    (let a: String iso, let b: String iso) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleTwoRefsSingleElemIsoRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    let a: String iso = ((consume p).f)._1\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTrnTupleTwoRefsRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair trn = Pair\n"
    "    (let a: String val, let b: String ref) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleRefAndBoxRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String box)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    (let a: String ref, let b: String val) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTrnTupleRefAndBoxRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String box)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair trn = Pair\n"
    "    (let a: String ref, let b: String val) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleTrnAndBoxRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String trn, String box)\n"
    "  new iso create() =>\n"
    "    let s: String trn = recover trn String end\n"
    "    let b: String box = s\n"
    "    f = (consume s, b)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    (let a: String ref, let b: String val) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTrnTupleTrnAndBoxRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String trn, String box)\n"
    "  new trn create() =>\n"
    "    let s: String trn = recover trn String end\n"
    "    let b: String box = s\n"
    "    f = (consume s, b)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair trn = Pair\n"
    "    (let a: String trn, let b: String val) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoNestedTupleTwoRefsRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: ((String ref, U8), (String ref, U8))\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = ((s, 1), (s, 2))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    ((let a: String val, _), (let b: String ref, _)) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleDirectAliasRejected)
{
  const char* src =
    "type PairRef is (String ref, String ref)\n"
    "class Pair\n"
    "  var f: PairRef\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    (let a: String val, let b: String ref) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleNestedAliasRejected)
{
  const char* src =
    "type Elem is (String ref, U8)\n"
    "class Pair\n"
    "  var f: (Elem, Elem)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = ((s, 1), (s, 2))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    ((let a: String val, _), (let b: String ref, _)) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleLeftAliasRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "type PairAlias is Pair\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: PairAlias iso = Pair\n"
    "    (let a: String val, let b: String ref) = (consume p).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleUnionTwoBranchesRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: ((String ref | U8), (String box | U8))\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    (let a, let b) = (consume p).f\n"
    "    match (consume a, consume b)\n"
    "    | (let r: String ref, let v: String val) => None\n"
    "    end\n";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleIntersectionTwoPositionsRejected)
{
  const char* src =
    "class Pair\n"
    "  let f: ((String ref, Any tag) & (Any tag, String ref))\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    let x: ((String ref, Any tag) & (Any tag, String val)) =\n"
    "      (consume p).f\n";

  const char* errs[] = {
    "(String ref, Any tag) is a tuple type, so it can't be a member of an "
      "intersection type: only traits and interfaces can",
    "(String ref, Any tag) is a tuple type, so it can't be a member of an "
      "intersection type: only traits and interfaces can",
    "right side must be a subtype of left side",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

// X can be a tuple of two refs, so a read through a consumed trn gives a val.
TEST_F(CapSafetyTest, EphemeralTrnIntersectionConstraintTwoParamsRejected)
{
  const char* src =
    "type Refs is (String ref, String ref)\n"
    "class Box[A]\n"
    "  let f: A\n"
    "  new create(f': A) => f = consume f'\n"
    "primitive Helper\n"
    "  fun take[A, B, X: (A & B)](b: Box[X] trn) =>\n"
    "    let x: X = (consume b).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[Refs] trn =\n"
    "      recover trn\n"
    "        let s: String ref = String\n"
    "        Box[Refs]((s, s))\n"
    "      end\n"
    "    Helper.take[Refs, Refs, Refs](consume b)\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// X can be a tuple of two refs, so the outer tuple has two leaves too.
TEST_F(CapSafetyTest, EphemeralNestedIntersectionConstraintTwoParamsRejected)
{
  const char* src =
    "type Refs is (String ref, String ref)\n"
    "type Both[A, B] is (A & B)\n"
    "class Pair[A]\n"
    "  let f: (A, U8)\n"
    "  new create(a: A) => f = (consume a, 1)\n"
    "primitive Helper\n"
    "  fun take[A, B, X: Both[A, B]](p: Pair[X] iso) =>\n"
    "    (let x: X, _) = (consume p).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair[Refs] iso =\n"
    "      recover iso\n"
    "        let s: String ref = String\n"
    "        Pair[Refs]((s, s))\n"
    "      end\n"
    "    Helper.take[Refs, Refs, Refs](consume p)\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// X can be a tuple of two refs, so a read through a consumed iso gives a val.
TEST_F(CapSafetyTest, EphemeralIsoIntersectionConstraintTwoParamsRejected)
{
  const char* src =
    "type Refs is (String ref, String ref)\n"
    "class Box[A]\n"
    "  let f: A\n"
    "  new create(f': A) => f = consume f'\n"
    "primitive Helper\n"
    "  fun take[A, B, X: (A & B)](b: Box[X] iso) =>\n"
    "    let x: X = (consume b).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[Refs] iso =\n"
    "      recover iso\n"
    "        let s: String ref = String\n"
    "        Box[Refs]((s, s))\n"
    "      end\n"
    "    Helper.take[Refs, Refs, Refs](consume b)\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoTupleDestructiveReadRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair iso = Pair\n"
    "    let s1: String iso = recover iso String end\n"
    "    let s2: String iso = recover iso String end\n"
    "    (let a: String val, let b: String ref) =\n"
    "      ((consume p).f = (consume s1, consume s2))\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTrnTupleDestructiveReadRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair trn = Pair\n"
    "    let s1: String trn = recover trn String end\n"
    "    let s2: String trn = recover trn String end\n"
    "    (let a: String val, let b: String ref) =\n"
    "      ((consume p).f = (consume s1, consume s2))\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralGenericBoxTupleDirectRejected)
{
  const char* src =
    "class Box[A]\n"
    "  var f: A\n"
    "  new create(a: A) => f = consume a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[(String ref, String ref)] iso = recover iso\n"
    "      let s: String ref = String\n"
    "      Box[(String ref, String ref)]((s, s))\n"
    "    end\n"
    "    (let a: String val, let c: String ref) = (consume b).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralGenericBoxTupleReifyArrowRejected)
{
  const char* src =
    "class Box[A]\n"
    "  var f: A\n"
    "  new create(a: A) => f = consume a\n"
    "primitive Helper\n"
    "  fun take[T: Box[A] iso, A](b: Box[A] iso): T^->A =>\n"
    "    (consume b).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[(String ref, String ref)] iso = recover iso\n"
    "      let s: String ref = String\n"
    "      Box[(String ref, String ref)]((s, s))\n"
    "    end\n"
    "    (let a: String val, let c: String ref) =\n"
    "      Helper.take[Box[(String ref, String ref)] iso,\n"
    "        (String ref, String ref)](consume b)\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTypeParamUnionBoundCountsEachMemberValid)
{
  // A tuple fits Any val only with val elements, and NonTuple ref admits no
  // tuple, so A holds at most one ref, and the read keeps its iso^ or trn^. The
  // functions return A, and a val isn't a subcap of ref, so each body
  // compiles only if the read keeps its iso^ or trn^. In isect_bound the
  // intersection takes the least count of its members.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "interface Named\n"
    "  fun name(): U8\n"
    "type Bound is (Any val | NonTuple ref)\n"
    "primitive P\n"
    "  fun through_iso[A: (Any val | NonTuple ref)](h: Cell[A] iso): A =>\n"
    "    (consume h).item\n"
    "  fun through_trn[A: (Any val | NonTuple ref)](h: Cell[A] trn): A =>\n"
    "    (consume h).item\n"
    "  fun alias_bound[A: Bound](h: Cell[A] iso): A =>\n"
    "    (consume h).item\n"
    "  fun param_bound[B: (Any val | NonTuple ref), A: B](h: Cell[A] iso): A\n"
    "  =>\n"
    "    (consume h).item\n"
    "  fun nested_param[B: (Any val | NonTuple ref), A: (B | NonTuple ref)](\n"
    "    h: Cell[A] iso): A\n"
    "  =>\n"
    "    (consume h).item\n"
    "  fun isect_bound[A: ((Any val | NonTuple ref) & Any #read)](\n"
    "    h: Cell[A] iso): A\n"
    "  =>\n"
    "    (consume h).item\n"
    "  fun interface_member[A: (Any val | Named ref)](h: Cell[A] iso): A\n"
    "  =>\n"
    "    (consume h).item\n"
    "  fun share_member[A: (Any #share | NonTuple ref)](h: Cell[A] iso): A =>\n"
    "    (consume h).item";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTypeParamUnionBoundOneInTupleValid)
{
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Pair[A]\n"
    "  var pair: (A, U8)\n"
    "  new create(a: A) => pair = (consume a, 0)\n"
    "primitive P\n"
    "  fun f[A: (Any val | NonTuple ref)](h: Pair[A] iso): (A, U8) =>\n"
    "    (consume h).pair\n"
    "  fun g[A: (Any val | NonTuple ref)](h: Pair[A] trn): (A, U8) =>\n"
    "    (consume h).pair";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTypeParamNarrowedToNonTupleValid)
{
  // The narrowing to NonTuple ref admits no tuple, and the count takes it into
  // account, as it did before the count looked at each member.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun narrowed[A: Any ref](h: Cell[A] iso): (A | None) =>\n"
    "    iftype A <: NonTuple ref then (consume h).item else None end\n"
    "  fun narrowed_unconstrained[A](h: Cell[A] iso): (A | None) =>\n"
    "    iftype A <: NonTuple ref then (consume h).item else None end\n"
    "  fun isect_non_top[A: (Any ref & NonTuple ref)](h: Cell[A] iso): A =>\n"
    "    (consume h).item";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTypeParamCountsPartsOfTheCondition)
{
  // `(consume h).item` keeps an iso^ if at most one part of an A isn't
  // sendable. With two, each of them is a val. As an A, it only fits with at
  // most one.
  const struct
  {
    const char* condition;
    const char* result;
    bool fits;
    const char* typeparams = "A";
    const char* holder = "Cell[A] iso";
  } cases[] =
  {
    {"A <: (Any val | NonTuple ref)", "A", true, "A: Any #read"},
    {"A <: (Any val | NonTuple ref)", "A", true, "A: Any #read",
      "Cell[A] trn"},
    {"A! <: (Any val | NonTuple ref)", "A", true, "A: Any #read"},
    {"A <: (Any ref | NonTuple ref)", "A", false, "A: Any #read"},
    {"A <: (Any ref | NonTuple ref)", "A", false, "A: Any #read",
      "Cell[A] trn"},

    {"A <: (C val, U8)", "(C val, U8)", true},
    {"A <: (C ref, U8)", "(C iso^, U8)", true},
    {"A <: (C ref, U8)", "A", true},
    {"A <: RefPair", "A", true},
    {"A <: (C ref, C val)", "(C iso^, C val)", true},
    {"A <: (C ref, C #share)", "(C iso^, C tag)", true},
    {"A <: (C ref, C #share)", "(C iso^, C val)", false},
    {"A <: (C ref, C iso)", "(C iso^, C iso^)", true},
    {"A <: (C ref, (U8, C val))", "(C iso^, (U8, C val))", true},
    {"A <: ((C ref, U8) | NonTuple ref)", "((C iso^, U8) | NonTuple iso^)",
      true},
    {"A <: ((C ref, Any val) & (Any #any, U8))", "(C iso^, U8)", true},

    {"A <: (C ref, C ref)", "(C val, C val)", true},
    {"A <: (C ref, C ref)", "(C iso^, C iso^)", false},
    {"A <: (C ref, C ref)", "A", false},
    {"A <: (C ref, (U8, C ref))", "A", false},
    {"A <: ((C ref, C ref) | NonTuple ref)", "A", false},

    // An element can have a part that isn't sendable.
    {"A <: (U8, C #any)", "A", true},
    {"A <: (C ref, C #any)", "A", false},
    {"A! <: (C box, U8)", "A", true},
    {"A! <: (C box, C box)", "A", false},

    // An element can be a tuple with two such parts.
    {"A <: (Any ref, U8)", "A", false},
    {"A <: (Any #read, U8)", "A", false},
    {"A <: (#read, U8)", "A", false},
    {"A <: (Any val, U8)", "A", true},

    // Another type parameter says what an element is.
    {"A <: (B, U8)", "A", false, "A, B"},
    {"A <: (B, U8)", "A", true, "A, B: NonTuple #any"},
    {"A <: (B, B)", "A", false, "A, B: NonTuple #any"},
    {"B <: NonTuple ref then iftype A <: (B, U8)", "A", true, "A, B"},
    {"B <: NonTuple ref then iftype A <: (B, C ref)", "A", false, "A, B"},
    {"B <: NonTuple val then iftype A <: (B, C ref)", "A", true, "A, B"},

    // Another type parameter says what an A is.
    {"B <: (C ref, U8)", "A", true, "B, A: B"},
    {"B <: (C ref, C ref)", "A", false, "B, A: B"},
    {"A <: (C ref, U8)", "B", true, "A, B: A", "Cell[B] iso"},
    {"A <: (C ref, C ref)", "B", false, "A, B: A", "Cell[B] iso"},

    // Next to another part of the same object.
    {"A <: (C ref, U8)", "(A, C iso^)", false, "A", "Cell[(A, C ref)] iso"},
    {"A <: (C val, U8)", "(A, C iso^)", true, "A", "Cell[(A, C ref)] iso"}
  };

  for(const auto& c : cases)
  {
    bool nested = strstr(c.condition, " then iftype ") != NULL;
    std::string src = std::string(
      "trait NonTuple\n"
      "  fun tag marker()\n"
      "class C\n"
      "type RefPair is (C ref, U8)\n"
      "class Cell[A]\n"
      "  var item: A\n"
      "  new create(a: A) => item = consume a\n"
      "primitive P\n"
      "  fun f[") + c.typeparams + "](h: " + c.holder + "): (" + c.result +
      " | None) =>\n"
      "    iftype " + c.condition + " then (consume h).item else None end" +
      (nested ? " else None end\n" : "\n");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.fits)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {"function body isn't the result type", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

TEST_F(CapSafetyTest, EphemeralTypeParamCountsPartsOfAGuard)
{
  const char* head =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: Any #read](h: Cell[A] iso): (A | None) => None\n"
    "  fun f[A: Any #read](h: Cell[A] iso): (A | None)\n"
    "    iftype A <: (Any ";
  const char* tail = " | NonTuple ref) => (consume h).item\n";

  DO(test_compile((std::string(head) + "val" + tail).c_str(), "expr"));

  TearDown();
  SetUp();
  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors((std::string(head) + "ref" + tail).c_str(), "expr",
    errs));
}

// A viewpoint on a narrowed type parameter can be the body of an alias. A part
// that isn't sendable is an iso only if no other part can be non-sendable.
TEST_F(CapSafetyTest, AliasedEphemeralTypeParamInACondition)
{
  const struct
  {
    const char* condition;
    const char* type;
    bool valid;
  } cases[] =
  {
    {"C ref", "C iso", true},
    {"(C ref, U8)", "(C iso, U8)", true},
    {"(C ref, C ref)", "(C val, C val)", true},
    {"(C ref, C ref)", "(C iso, C iso)", false},
    {"Any ref", "Any iso", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "type View[T: C iso, A: Any #any] is T^->A\n"
      "class C\n"
      "interface Source[T: C iso, A: Any #any]\n"
      "  fun get(): View[T, A]\n"
      "primitive P\n"
      "  fun f[T: C iso, A: Any #any](s: Source[T, A]) =>\n"
      "    iftype A <: ") + c.condition + " then let y: " + c.type +
      " = s.get() end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.valid)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {"right side must be a subtype of left side", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

// The flatten pass can adapt a viewpoint on a narrowed type parameter before
// the types in the condition have their methods.
TEST_F(CapSafetyTest, EphemeralTypeParamInAConditionBeforeTraits)
{
  const char* uses[] =
  {
    "  fun f[T: C iso, A: Any #any](): (T^->A | None) => None\n"
    "  fun f[T: C iso, A: Any #any](): (T^->A | None)\n"
    "    iftype A <: COND => None\n",
    "  fun f[T: C iso, A: Any #any](): (View[T, A]! | None) => None\n"
    "  fun f[T: C iso, A: Any #any](): (View[T, A]! | None)\n"
    "    iftype A <: COND => None\n",
    "  fun f[T: C iso, A: Any #any]() =>\n"
    "    iftype A <: COND then let y: (View[T, A]! | None) = None end\n",
    "  fun f[T: C iso, A: Any #any]() =>\n"
    "    iftype A <: COND then\n"
    "      let y: (Array[(View[T, A]! | None)] | None) = None\n"
    "    end\n"
  };

  for(const char* use : uses)
  {
    for(const char* condition : {"C ref", "(C ref, U8)"})
    {
      std::string src = std::string(
        "type View[T: C iso, A: Any #any] is T^->A\n"
        "class C\n"
        "primitive P\n") + use;
      src.replace(src.find("COND"), 4, condition);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
    }
  }

  // The type isn't the one from before the traits pass.
  const struct
  {
    const char* condition;
    const char* type;
    bool valid;
  } cases[] =
  {
    {"C ref", "C iso", true},
    {"(C ref, C ref)", "(C val, C val)", true},
    {"(C ref, C ref)", "(C iso, C iso)", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "type View[T: C iso, A: Any #any] is T^->A\n"
      "class C\n"
      "primitive P\n"
      "  fun f[T: C iso, A: Any #any](s: (View[T, A]! | None)) =>\n"
      "    iftype A <: ") + c.condition + " then\n"
      "      let y: (View[T, A]! | None) = consume s\n"
      "      let z: (" + c.type + " | None) = consume y\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.valid)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
    }
  }
}

// Each condition names every type parameter. Comparing the types in them again
// for each one takes time exponential in their number.
TEST_F(CapSafetyTest, EphemeralTypeParamsInEachOthersConditions)
{
  const char* names[] = {"A", "B", "D", "E", "F", "G"};
  std::string params;
  std::string condition;
  std::string iftypes;
  std::string ends;

  for(const char* name : names)
  {
    params += std::string(", ") + name + ": Any #any";
    condition += std::string(condition.empty() ? "" : " & ") +
      "Source[View[T, " + name + "]!] ref";
  }

  for(const char* name : names)
  {
    iftypes += std::string("    iftype ") + name + " <: (" + condition +
      ") then\n";
    ends += " end";
  }

  std::string src =
    "class C\n"
    "type View[T: C iso, A: Any #any] is T^->A\n"
    "interface Source[X: Any #any]\n"
    "  fun get(): X\n"
    "primitive P\n"
    "  fun f[T: C iso" + params + "]() =>\n" + iftypes + "    None" + ends +
    "\n";
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(CapSafetyTest, EphemeralTypeParamUnionBoundReadBoundWithTypeValid)
{
  // A local with a written type takes the iso^ read.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun as_val[A: (Any val | NonTuple ref)](h: Cell[A] iso): val->A =>\n"
    "    let x: val->A = (consume h).item\n"
    "    x\n"
    "  fun as_a[A: (Any val | NonTuple ref)](h: Cell[A] iso): A =>\n"
    "    let x: A = (consume h).item\n"
    "    consume x";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTypeParamUnionBoundReadBoundWithoutTypeValid)
{
  // The read can be an iso^. A local without a written type holds the alias
  // of the whole viewpoint, (iso^->A)!: an iso where A is a ref and a val
  // where A is a val. Returning it consumes it, which gives iso^ or val, and
  // both are a val->A.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: (Any val | NonTuple ref)](h: Cell[A] iso): val->A =>\n"
    "    let x = (consume h).item\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTypeParamUnionBoundReadBoundWithoutTypeCopyRejected)
{
  // A copy of that local is the alias of an iso where A is a ref, a tag,
  // which isn't a val->A.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: (Any val | NonTuple ref)](h: Cell[A] iso): val->A =>\n"
    "    let x = (consume h).item\n"
    "    let y = x\n"
    "    y";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTypeParamUnionBoundWithMutableTupleMemberRejected)
{
  // Any ref and Any #read admit a tuple of two refs, directly, through an
  // alias, a type parameter, an intersection or an iftype narrowing, and so
  // does a type parameter with no constraint.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "type Bad is (Any ref | NonTuple ref)\n"
    "primitive P\n"
    "  fun any_ref[A: (Any ref | NonTuple ref)](h: Cell[A] iso): A =>\n"
    "    (consume h).item\n"
    "  fun any_read[A: (Any #read | NonTuple ref)](h: Cell[A] iso): A =>\n"
    "    (consume h).item\n"
    "  fun through_trn[A: (Any ref | NonTuple ref)](h: Cell[A] trn): A =>\n"
    "    (consume h).item\n"
    "  fun alias_bound[A: Bad](h: Cell[A] iso): A =>\n"
    "    (consume h).item\n"
    "  fun param_bound[B: (Any ref | NonTuple ref), A: B](h: Cell[A] iso): A\n"
    "  =>\n"
    "    (consume h).item\n"
    "  fun nested_param[B: (Any ref | NonTuple ref), A: (B | NonTuple ref)](\n"
    "    h: Cell[A] iso): A\n"
    "  =>\n"
    "    (consume h).item\n"
    "  fun isect_bound[A: ((Any ref | NonTuple ref) & Any #read)](\n"
    "    h: Cell[A] iso): A\n"
    "  =>\n"
    "    (consume h).item\n"
    "  fun narrowed[A: Any #read](h: Cell[A] iso): (A | None) =>\n"
    "    iftype A <: (Any ref | NonTuple ref) then\n"
    "      (consume h).item\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun unconstrained[A](h: Cell[A] iso): A =>\n"
    "    (consume h).item\n"
    "  fun dep_unconstrained[B, A: (B | NonTuple ref)](h: Cell[A] iso): A =>\n"
    "    (consume h).item";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTypeParamUnionBoundTwoInTupleRejected)
{
  // Each A can be one ref, so the tuple can hold two.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Pair[A]\n"
    "  var pair: (A, A)\n"
    "  new create(a: A, b: A) => pair = (consume a, consume b)\n"
    "primitive P\n"
    "  fun f[A: (Any val | NonTuple ref)](h: Pair[A] iso): (A, A) =>\n"
    "    (consume h).pair\n"
    "  fun g[A: (Any val | NonTuple ref)](h: Pair[A] trn): (A, A) =>\n"
    "    (consume h).pair";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTypeParamBoundThroughAliasedParamRejected)
{
  // Y is Z!, so a Z that is a Q trn makes Y a Q box: one potentially
  // non-sendable leaf beside the Q ref.
  const char* src =
    "class Q\n"
    "class B\n"
    "class Pair[Y: Any #read]\n"
    "  var pair: (Y, Q ref)\n"
    "  new create(y: Y, a: Q ref) => pair = (y, a)\n"
    "primitive P\n"
    "  fun chain[Z: (Q trn | B val), Y: Z!](h: Pair[Y] iso): (Y, Q iso^) =>\n"
    "    (consume h).pair\n"
    "  fun top[Z: (Any trn | B val), Y: Z!](h: Pair[Y] iso): (Y, Q iso^) =>\n"
    "    (consume h).pair\n"
    "  fun nested[Z: Q trn, Y: (Z! | B val)](h: Pair[Y] iso): (Y, Q iso^) =>\n"
    "    (consume h).pair";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTypeParamNarrowedThroughAliasedSubjectRejected)
{
  // The narrowing is on A!, so Any box admits an A that is a tuple of two
  // trns, also under a later narrowing on A itself.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[A: Any trn](h: Cell[A] iso): (A | None) =>\n"
    "    iftype A! <: (Any box | NonTuple trn) then\n"
    "      (consume h).item\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun nested[A: Any trn](h: Cell[A] iso): (A | None) =>\n"
    "    iftype A! <: (Any box | NonTuple trn) then\n"
    "      iftype A <: Any trn then (consume h).item else None end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun guarded[A: Any trn](h: Cell[A] iso): (A | None) => None\n"
    "  fun guarded[A: Any trn](h: Cell[A] iso): (A | None)\n"
    "    iftype A! <: (Any box | NonTuple trn)\n"
    "  =>\n"
    "    iftype A <: Any trn then (consume h).item else None end";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTypeParamGuardedInterfaceBoundRejected)
{
  // IG has no methods, so a tuple of two refs fits IG[B] ref.
  const char* src =
    "interface val IG[X: Any val]\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[B: Any val, A: (Any val | IG[B] ref)](h: Cell[A] iso): A =>\n"
    "    (consume h).item";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTypeParamUnionBoundTypeArguments)
{
  // An ephemeral read counts at most one potentially non-sendable leaf for
  // A: (Any val | NonTuple ref) because a type argument that isn't an
  // intersection fits it only as a tuple of vals or as one NonTuple ref.
  const char* src =
    "trait NonTuple\n"
    "  fun tag marker()\n"
    "class N is NonTuple\n"
    "  fun tag marker() => None\n"
    "primitive P\n"
    "  fun id[A: (Any val | NonTuple ref)](a: A) => None\n"
    "  fun ok(n: N ref, s: String val) =>\n"
    "    id[(String val, String val)]((s, s))\n"
    "    id[N ref](n)\n"
    "  fun two_refs(n: N ref) => id[(N ref, N ref)]((n, n))\n"
    "  fun val_and_ref(n: N ref, s: String val) =>\n"
    "    id[(String val, N ref)]((s, n))\n"
    "  fun box_cap(n: N box) => id[N box](n)";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralGenericPairTypeParamsAnyRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class Pair[A: NonTuple #any, B: NonTuple #any]\n"
    "  var f: (A, B)\n"
    "  new create(a: A, b: B) => f = (consume a, consume b)\n"
    "primitive Helper\n"
    "  fun unpack[T: Pair[A, B] iso, A: NonTuple #any, B: NonTuple #any](\n"
    "    p: Pair[A, B] iso): (T^->A, T^->B) =>\n"
    "    (consume p).f\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralGenericPairTypeParamsReadRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class Pair[A: NonTuple #read, B: NonTuple #read]\n"
    "  var f: (A, B)\n"
    "  new create(a: A, b: B) => f = (a, b)\n"
    "primitive Helper\n"
    "  fun unpack[T: Pair[A, B] iso, A: NonTuple #read, B: NonTuple #read](\n"
    "    p: Pair[A, B] iso): (T^->A, T^->B) =>\n"
    "    (consume p).f\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralGenericPairTypeParamsAliasRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class Pair[A: NonTuple #alias, B: NonTuple #alias]\n"
    "  var f: (A, B)\n"
    "  new create(a: A, b: B) => f = (a, b)\n"
    "primitive Helper\n"
    "  fun unpack[T: Pair[A, B] iso, A: NonTuple #alias, B: NonTuple #alias](\n"
    "    p: Pair[A, B] iso): (T^->A, T^->B) =>\n"
    "    (consume p).f\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralGenericViewpointTupleIsoRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "primitive Helper\n"
    "  fun make[T: Pair iso](p: Pair iso): T^->(String ref, String ref) ? =>\n"
    "    iftype T <: Pair iso then\n"
    "      (consume p).f\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let p: Pair iso = Pair\n"
    "      (let a: String val, let b: String ref) =\n"
    "        Helper.make[Pair iso](consume p)?\n"
    "    end\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralGenericViewpointTupleTrnRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "primitive Helper\n"
    "  fun take[T: Pair trn](p: Pair trn): T^->(String ref, String ref) =>\n"
    "    (consume p).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair trn = Pair\n"
    "    (let a: String val, let b: String ref) =\n"
    "      Helper.take[Pair trn](consume p)\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowIftypeNarrowingRejected)
{
  const char* src =
    "type Seen[O: Holder #any, X: Any #any] is O^->X\n"
    "class Holder\n"
    "  var single: String ref\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    single = s\n"
    "    pair = (s, s)\n"
    "primitive Helper\n"
    "  fun test[T: Holder #read](\n"
    "    pair: Seen[T->Holder trn, (String ref, String ref)]):\n"
    "    Seen[T->Holder trn, String ref] ? =>\n"
    "    iftype T <: Holder ref then\n"
    "      pair._1\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest,
  EphemeralDowngradedArrowIftypeSequentialBoxThenRefRejected)
{
  const char* src =
    "type Seen[O: Holder #any, X: Any #any] is O^->X\n"
    "class Holder\n"
    "  var pair: (String ref, String ref)\n"
    "  new create() => let s: String ref = String; pair = (s, s)\n"
    "primitive Helper\n"
    "  fun test[T: Holder #read](\n"
    "    pair: Seen[T->Holder trn, (String ref, String ref)]):\n"
    "    String iso^ ? =>\n"
    "    iftype T <: Holder box then\n"
    "      let r: String box = pair._1\n"
    "    end\n"
    "    iftype T <: Holder ref then\n"
    "      pair._1\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowIftypeNarrowingControlValid)
{
  const char* src =
    "type Seen[O: Holder #any, X: Any #any] is O^->X\n"
    "class Holder\n"
    "  var single: String ref\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    single = s\n"
    "    pair = (s, s)\n"
    "primitive Helper\n"
    "  fun test[T: Holder #read](\n"
    "    h: Holder iso): Seen[T->Holder trn, String ref] ? =>\n"
    "    iftype T <: Holder ref then\n"
    "      (consume h).single\n"
    "    else\n"
    "      error\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowVerifyFunParams)
{
  const char* src_ok =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "primitive Helper\n"
    "  fun ok[T: Pair #read](\n"
    "    x: Seen[T->Pair trn, (String ref, String ref)]) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src_ok, "verify"));

  const char* src_bad =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "primitive Helper\n"
    "  fun bad_param[T: Pair #read](\n"
    "    x: Seen[T->Pair trn, (String iso, String ref, String ref)]) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src_bad, "verify", errs));
}

TEST_F(CapSafetyTest, EphemeralMixedDowngradedNotDowngradedIfUnionPreservesVal)
{
  const char* src =
    "type Seen[O: Holder #any, X: Any #any] is O^->X\n"
    "class Holder\n"
    "  var single: String ref\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    single = s\n"
    "    pair = (s, s)\n"
    "primitive Helper\n"
    "  fun choose[T: Holder #read](single: Seen[T->Holder trn, String ref],\n"
    "    pair: Seen[T->Holder trn, (String ref, String ref)],\n"
    "    cond: Bool): Seen[T->Holder trn, String ref] ? =>\n"
    "    iftype T <: Holder ref then\n"
    "      if cond then single else pair._1 end\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest,
  EphemeralMixedDowngradedNotDowngradedReifyUnionPreservesVal)
{
  const char* src =
    "type Seen[O: Holder #any, X: Any #any] is O^->X\n"
    "class Holder\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    pair = (s, s)\n"
    "class Combiner[T: Holder #read]\n"
    "  fun combine[X](x: X): (Seen[T->Holder trn, String ref] | X) =>\n"
    "    consume x\n"
    "primitive Helper\n"
    "  fun bad[T: Holder #read](\n"
    "    pair: Seen[T->Holder trn, (String ref, String ref)]):\n"
    "    Seen[T->Holder trn, String ref] ? =>\n"
    "    iftype T <: Holder ref then\n"
    "      Combiner[T].combine(pair._1)\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowChainedFieldReadRefRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Holder\n"
    "  var x: String ref\n"
    "  new create(s: String ref) => x = s\n"
    "class Pair\n"
    "  var f: (Holder ref, Holder ref)\n"
    "  new iso create() =>\n"
    "    let h = Holder(String)\n"
    "    f = (h, h)\n"
    "primitive Helper\n"
    "  fun get_x[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (Holder ref, Holder ref)]): String ref ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      pair._1.x\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowChainedFieldReadIsoRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Holder\n"
    "  var x: String iso\n"
    "  new create(s: String iso) => x = consume s\n"
    "class Pair\n"
    "  var f: (Holder ref, Holder ref)\n"
    "  new iso create() =>\n"
    "    let h = Holder(recover iso String end)\n"
    "    f = (h, h)\n"
    "primitive Helper\n"
    "  fun get_x[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (Holder ref, Holder ref)]): String iso^ ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      pair._1.x\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralConsumeThisIsoTupleRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "  fun iso extract(): (String iso^, String iso^) =>\n"
    "    (consume this).f\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralConsumeThisTrnTupleRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "  fun trn extract(): (String trn^, String trn^) =>\n"
    "    (consume this).f\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// U is written without a `^`, but the iftype narrows it to an iso^ or a trn^.
// Then both refs in the tuple are val.
TEST_F(CapSafetyTest, EphemeralTupleThroughNarrowedTypeParameter)
{
  for(const char* cap : {"iso^", "trn^"})
  {
    for(const char* element : {"val", "iso", "trn"})
    {
      std::string pair = std::string("(String ") + element + ", String " +
        element + ")";
      std::string src = std::string("class Outer\n"
        "primitive P\n"
        "  fun f[U: Outer #any*](s: {(): (String val, String val)} val) =>\n"
        "    iftype U <: Outer ") + cap + " then\n"
        "      let x: U->(String ref, String ref) = s()\n"
        "      let y: " + pair + " = consume x\n"
        "    end\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(!strcmp(element, "val"))
      {
        TEST_COMPILE(src.c_str());
      } else {
        const char* errs[] = {"right side must be a subtype of left side",
          NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      }
    }
  }
}

TEST_F(CapSafetyTest, EphemeralTupleTwoRefsAdaptToVal)
{
  const char* src =
    "class PairRefRef\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "  new trn create_trn() => let s: String ref = String; f = (s, s)\n"
    "class PairRefBox\n"
    "  var f: (String ref, String box)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "  new trn create_trn() => let s: String ref = String; f = (s, s)\n"
    "class PairTrnBox\n"
    "  var f: (String trn, String box)\n"
    "  new iso create() =>\n"
    "    let s: String trn = recover trn String end\n"
    "    let b: String box = s\n"
    "    f = (consume s, b)\n"
    "  new trn create_trn() =>\n"
    "    let s: String trn = recover trn String end\n"
    "    let b: String box = s\n"
    "    f = (consume s, b)\n"
    "class MixedSendable\n"
    "  var f: (String iso, String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (recover iso String end, s, s)\n"
    "  new trn create_trn() =>\n"
    "    let s: String ref = String\n"
    "    f = (recover iso String end, s, s)\n"
    "class NestedMixed\n"
    "  var f: ((String iso, String ref), String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = ((recover iso String end, s), s)\n"
    "class MixedSendableUnion\n"
    "  var f: ((String iso | String ref), String ref)\n"
    "  new iso create() =>\n"
    "    f = (recover iso String end, String)\n"
    "class NestedPair\n"
    "  var f: ((String ref, U8), (String ref, U8))\n"
    "  new iso create() => let s: String ref = String; f = ((s, 1), (s, 2))\n"
    "primitive Helper\n"
    "  fun get_mixed_union(m: MixedSendableUnion iso):\n"
    "    ((String iso^ | String val), String val) =>\n"
    "    (consume m).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p1: PairRefRef iso = PairRefRef\n"
    "    (let a1: String val, let b1: String val) = (consume p1).f\n"
    "    let p2: PairRefRef trn = PairRefRef.create_trn()\n"
    "    (let a2: String val, let b2: String val) = (consume p2).f\n"
    "    let p3: PairRefBox iso = PairRefBox\n"
    "    (let a3: String val, let b3: String val) = (consume p3).f\n"
    "    let p4: PairRefBox trn = PairRefBox.create_trn()\n"
    "    (let a4: String val, let b4: String val) = (consume p4).f\n"
    "    let p5: PairTrnBox iso = PairTrnBox\n"
    "    (let a5: String val, let b5: String val) = (consume p5).f\n"
    "    let p6: PairTrnBox trn = PairTrnBox.create_trn()\n"
    "    (let a6: String val, let b6: String val) = (consume p6).f\n"
    "    let m1: MixedSendable iso = MixedSendable\n"
    "    (let mi1: String iso, let mv1a: String val, let mv1b: String val) =\n"
    "      (consume m1).f\n"
    "    let m2: MixedSendable trn = MixedSendable.create_trn()\n"
    "    (let mi2: String iso, let mv2a: String val, let mv2b: String val) =\n"
    "      (consume m2).f\n"
    "    let nm: NestedMixed iso = NestedMixed\n"
    "    ((let nmi: String iso, let nmv1: String val), let nmv2: String val) =\n"
    "      (consume nm).f\n"
    "    let np: NestedPair iso = NestedPair\n"
    "    ((let np1: String val, let nu1: U8), (let np2: String val, let nu2: U8)) =\n"
    "      (consume np).f\n"
    "    Helper.get_mixed_union(MixedSendableUnion)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTupleSingleNonSendableStaysExtractable)
{
  const char* src =
    "interface I1\n"
    "  fun f()\n"
    "interface I2\n"
    "  fun g()\n"
    "class Impl\n"
    "  fun f() => None\n"
    "  fun g() => None\n"
    "type SingleMut is (String ref, U8)\n"
    "class Holders\n"
    "  var f_ref_u8: (String ref, U8)\n"
    "  var f_iso_ref: (String iso, String ref)\n"
    "  var f_iso_iso: (String iso, String iso)\n"
    "  var f_union_elem: ((String ref | String box), U8)\n"
    "  var f_isect_elem: ((I1 ref & I2 ref), U8)\n"
    "  var f_union_outer: ((String ref, String ref) | (String ref, U8))\n"
    "  var f_union_nested: (((String ref, String ref) | (String ref, U8)), U8)\n"
    "  var f_alias: SingleMut\n"
    "  new iso create() =>\n"
    "    f_ref_u8 = (String, 1)\n"
    "    f_iso_ref = (recover iso String end, String)\n"
    "    f_iso_iso = (recover iso String end, recover iso String end)\n"
    "    f_union_elem = (String, 1)\n"
    "    f_isect_elem = (Impl, 1)\n"
    "    f_union_outer = (String, 1)\n"
    "    f_union_nested = ((String, 1), 2)\n"
    "    f_alias = (String, 1)\n"
    "  new trn create_trn() =>\n"
    "    f_ref_u8 = (String, 1)\n"
    "    f_iso_ref = (recover iso String end, String)\n"
    "    f_iso_iso = (recover iso String end, recover iso String end)\n"
    "    f_union_elem = (String, 1)\n"
    "    f_isect_elem = (Impl, 1)\n"
    "    f_union_outer = (String, 1)\n"
    "    f_union_nested = ((String, 1), 2)\n"
    "    f_alias = (String, 1)\n"
    "primitive Helper\n"
    "  fun get_outer(h: Holders iso): ((String val, String val) | (String iso^, U8)) =>\n"
    "    (consume h).f_union_outer\n"
    "  fun get_nested(h: Holders iso): (((String val, String val) | (String iso^, U8)), U8) =>\n"
    "    (consume h).f_union_nested\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h1: Holders iso = Holders\n"
    "    (let s1: String iso, let u1: U8) = (consume h1).f_ref_u8\n"
    "    let h2: Holders trn = Holders.create_trn()\n"
    "    (let s2: String trn, let u2: U8) = (consume h2).f_ref_u8\n"
    "    let h3: Holders iso = Holders\n"
    "    (let s3a: String iso, let s3b: String iso) = (consume h3).f_iso_ref\n"
    "    let h4: Holders trn = Holders.create_trn()\n"
    "    (let s4a: String iso, let s4b: String trn) = (consume h4).f_iso_ref\n"
    "    let h5: Holders iso = Holders\n"
    "    (let s5a: String iso, let s5b: String iso) = (consume h5).f_iso_iso\n"
    "    let h6: Holders trn = Holders.create_trn()\n"
    "    (let s6a: String iso, let s6b: String iso) = (consume h6).f_iso_iso\n"
    "    let h7: Holders iso = Holders\n"
    "    (let u7: (String iso | String val), _) = (consume h7).f_union_elem\n"
    "    let h8: Holders iso = Holders\n"
    "    (let i8: (I1 iso & I2 iso), _) = (consume h8).f_isect_elem\n"
    "    let h9: Holders iso = Holders\n"
    "    Helper.get_outer(consume h9)\n"
    "    let h10: Holders iso = Holders\n"
    "    Helper.get_nested(consume h10)\n"
    "    let h11: Holders iso = Holders\n"
    "    (let s11: String iso, let u11: U8) = (consume h11).f_alias\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTupleIntersectionValidCases)
{
  const char* src =
    "interface I1\n"
    "  fun f()\n"
    "interface I2\n"
    "  fun g()\n"
    "interface Sub1 is I1\n"
    "interface Sub2 is I2\n"
    "type Refs is (String ref, String ref)\n"
    "class Impl\n"
    "  fun f() => None\n"
    "  fun g() => None\n"
    "class SinglePosIsect\n"
    "  let f1: ((I1 ref & I2 ref), U8)\n"
    "  let f2: (((I1 ref & I2 ref) & Any ref), U8)\n"
    "  let f3: ((I1 ref & (I2 ref & Any ref)), U8)\n"
    "  new iso create() =>\n"
    "    f1 = (Impl, U8(1))\n"
    "    f2 = (Impl, U8(1))\n"
    "    f3 = (Impl, U8(1))\n"
    "class ObjIsect[A: Any #read, X: (I1 #read & A)]\n"
    "  let f_ifaces: (I1 ref & I2 ref)\n"
    "  let f_subs: (Sub1 ref & Sub2 ref)\n"
    "  let f_mixed: X\n"
    "  new create(m: X) =>\n"
    "    f_ifaces = Impl\n"
    "    f_subs = Impl\n"
    "    f_mixed = m\n"
    "class GenIsect[A, B, X: (A & B)]\n"
    "  let f: X\n"
    "  new create(v: X) => f = consume v\n"
    "class SendAndIsectTuple\n"
    "  let f1: ((String iso, (I1 ref & I2 ref)), String ref)\n"
    "  new iso create() =>\n"
    "    f1 = ((recover iso String end, Impl), String)\n"
    "primitive Helper\n"
    "  fun subs_arrow[T: ObjIsect[Impl ref, Impl ref] iso](\n"
    "    o: ObjIsect[Impl ref, Impl ref] iso): T^->(Sub1 ref & Sub2 ref) =>\n"
    "    (consume o).f_subs\n"
    "  fun gen_isect[A, B, X: (A & B)](g: GenIsect[A, B, X] iso): val->X =>\n"
    "    (consume g).f\n"
    "  fun gen_isect_trn[A, B, X: (A & B)](g: GenIsect[A, B, X] trn): val->X =>\n"
    "    (consume g).f\n"
    "  fun send_and_isect(m: SendAndIsectTuple iso):\n"
    "    ((String val, (I1 val & I2 val)), String val) =>\n"
    "    (consume m).f1\n"
    "  fun gen_isect_tuple[T: Pair iso, A: Any #any, B: Any #any, X: (A & B)](\n"
    "    x: {(): T^->(X, String ref)} val): (val->X, String val) =>\n"
    "    x()\n"
    "  fun get_sf1(si: SinglePosIsect iso): ((I1 iso^ & I2 iso^), U8) =>\n"
    "    (consume si).f1\n"
    "  fun get_sf2(si: SinglePosIsect iso):\n"
    "    (((I1 iso^ & I2 iso^) & Any iso^), U8) =>\n"
    "    (consume si).f2\n"
    "  fun get_sf3(si: SinglePosIsect iso):\n"
    "    ((I1 iso^ & (I2 iso^ & Any iso^)), U8) =>\n"
    "    (consume si).f3\n"
    "  fun get_mixed[T: ObjIsect[A, X] iso, A: Any #read, X: (I1 #read & A)](\n"
    "    o: ObjIsect[A, X] iso): T^->X =>\n"
    "    (consume o).f_mixed\n"
    "class Pair\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Helper.get_sf1(SinglePosIsect)\n"
    "    Helper.get_sf2(SinglePosIsect)\n"
    "    Helper.get_sf3(SinglePosIsect)\n"
    "    let oi1: ObjIsect[Impl ref, Impl ref] iso =\n"
    "      recover iso ObjIsect[Impl ref, Impl ref](Impl) end\n"
    "    let ri1: (I1 iso & I2 iso) = (consume oi1).f_ifaces\n"
    "    let oi2: ObjIsect[Impl ref, Impl ref] iso =\n"
    "      recover iso ObjIsect[Impl ref, Impl ref](Impl) end\n"
    "    let ri2: (Sub1 iso & Sub2 iso) = (consume oi2).f_subs\n"
    "    let oi3: ObjIsect[Impl box, Impl box] iso =\n"
    "      recover iso ObjIsect[Impl box, Impl box](Impl) end\n"
    "    let ri3: Impl val = (consume oi3).f_mixed\n"
    "    let oi5: ObjIsect[Impl val, Impl val] iso =\n"
    "      recover iso ObjIsect[Impl val, Impl val](recover val Impl end) end\n"
    "    let ri5: Impl val =\n"
    "      Helper.get_mixed[ObjIsect[Impl val, Impl val] iso, Impl val, Impl val](\n"
    "        consume oi5)\n"
    "    let gi1: GenIsect[Refs, Refs, Refs] iso =\n"
    "      recover iso\n"
    "        let s: String ref = String\n"
    "        GenIsect[Refs, Refs, Refs]((s, s))\n"
    "      end\n"
    "    let r1: (String val, String val) =\n"
    "      Helper.gen_isect[Refs, Refs, Refs](consume gi1)\n"
    "    let gi2: GenIsect[Refs, Refs, Refs] trn =\n"
    "      recover trn\n"
    "        let s: String ref = String\n"
    "        GenIsect[Refs, Refs, Refs]((s, s))\n"
    "      end\n"
    "    let r2: (String val, String val) =\n"
    "      Helper.gen_isect_trn[Refs, Refs, Refs](consume gi2)\n"
    "    Helper.send_and_isect(SendAndIsectTuple)\n"
    "    Helper.gen_isect_tuple[Pair iso, Impl iso, Impl iso, Impl iso](\n"
    "      {(): (Impl iso^, String iso^) =>\n"
    "        (recover iso Impl end, recover iso String end) })\n"
    "    let oi4: ObjIsect[Impl ref, Impl ref] iso =\n"
    "      recover iso ObjIsect[Impl ref, Impl ref](Impl) end\n"
    "    let ri4: (Sub1 iso & Sub2 iso) =\n"
    "      Helper.subs_arrow[ObjIsect[Impl ref, Impl ref] iso](consume oi4)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralGenericViewpointTupleValidInstantiations)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  var mixed: (String iso, String ref, String ref)\n"
    "  new create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "    mixed = (recover iso String end, s, s)\n"
    "  new iso create_iso() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "    mixed = (recover iso String end, s, s)\n"
    "  new trn create_trn() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "    mixed = (recover iso String end, s, s)\n"
    "  new val create_val() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "    mixed = (recover iso String end, s, s)\n"
    "class GenPair[A, B]\n"
    "  var f: (A, B)\n"
    "  new create(a: A, b: B) => f = (consume a, consume b)\n"
    "class ReadPair[A: Any #read, B: Any #read]\n"
    "  var f: (A, B)\n"
    "  new create(a: A, b: B) => f = (a, b)\n"
    "class AliasPair[A: Any #alias, B: Any #alias]\n"
    "  var f: (A, B)\n"
    "  new create(a: A, b: B) => f = (a, b)\n"
    "primitive Helper\n"
    "  fun get_f_iso[T: Pair iso](p: Pair iso): T^->(String ref, String ref) ? =>\n"
    "    iftype T <: Pair iso then (consume p).f else error end\n"
    "  fun get_f_ref[T: Pair #read](p: Pair ref): T^->(String ref, String ref) ? =>\n"
    "    iftype T <: Pair ref then p.f else error end\n"
    "  fun get_f_trn[T: Pair trn](p: Pair trn): T^->(String ref, String ref) ? =>\n"
    "    iftype T <: Pair trn then (consume p).f else error end\n"
    "  fun get_f_val[T: Pair #read](p: Pair val): T^->(String ref, String ref) ? =>\n"
    "    iftype T <: Pair val then p.f else error end\n"
    "  fun get_f_box[T: Pair #read](p: Pair box): T^->(String ref, String ref) ? =>\n"
    "    iftype T <: Pair box then p.f else error end\n"
    "  fun get_mixed_iso[T: Pair iso](p: Pair iso):\n"
    "    T^->(String iso, String ref, String ref) ? =>\n"
    "    iftype T <: Pair iso then (consume p).mixed else error end\n"
    "  fun get_mixed_ref[T: Pair #read](p: Pair ref):\n"
    "    T^->(String iso, String ref, String ref) ? =>\n"
    "    iftype T <: Pair ref then p.mixed else error end\n"
    "  fun unpack_any[A, B](p: GenPair[A, B] iso): (val->A, val->B) =>\n"
    "    (consume p).f\n"
    "  fun unpack_read[A: Any #read, B: Any #read](p: ReadPair[A, B] iso):\n"
    "    (val->A, val->B) =>\n"
    "    (consume p).f\n"
    "  fun unpack_alias[A: Any #alias, B: Any #alias](p: AliasPair[A, B] iso):\n"
    "    (val->A, val->B) =>\n"
    "    (consume p).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let p_ref: Pair ref = Pair\n"
    "      (let r1: String ref, let r2: String ref) =\n"
    "        Helper.get_f_ref[Pair ref](p_ref)?\n"
    "      let p_box: Pair box = Pair\n"
    "      (let b1: String box, let b2: String box) =\n"
    "        Helper.get_f_box[Pair box](p_box)?\n"
    "      let p_iso: Pair iso = Pair.create_iso()\n"
    "      (let i1: String val, let i2: String val) =\n"
    "        Helper.get_f_iso[Pair iso](consume p_iso)?\n"
    "      let p_trn: Pair trn = Pair.create_trn()\n"
    "      (let t1: String val, let t2: String val) =\n"
    "        Helper.get_f_trn[Pair trn](consume p_trn)?\n"
    "      let p_val: Pair val = Pair.create_val()\n"
    "      (let v1: String val, let v2: String val) =\n"
    "        Helper.get_f_val[Pair val](p_val)?\n"
    "      let m_iso: Pair iso = Pair.create_iso()\n"
    "      (let mi: String iso, let mv1: String val, let mv2: String val) =\n"
    "        Helper.get_mixed_iso[Pair iso](consume m_iso)?\n"
    "      let m_ref: Pair ref = Pair\n"
    "      (let mr_i: String tag, let mr1: String ref, let mr2: String ref) =\n"
    "        Helper.get_mixed_ref[Pair ref](m_ref)?\n"
    "      let gp: GenPair[String ref, String ref] iso =\n"
    "        recover iso GenPair[String ref, String ref](String, String) end\n"
    "      (let gp1: String val, let gp2: String val) =\n"
    "        Helper.unpack_any[String ref, String ref](consume gp)\n"
    "      let rp: ReadPair[String ref, String box] iso =\n"
    "        recover iso ReadPair[String ref, String box](String, String) end\n"
    "      (let rp1: String val, let rp2: String val) =\n"
    "        Helper.unpack_read[String ref, String box](consume rp)\n"
    "      let ap: AliasPair[String ref, String tag] iso =\n"
    "        recover iso AliasPair[String ref, String tag](String, String) end\n"
    "      (let ap1: String val, let ap2: String tag) =\n"
    "        Helper.unpack_alias[String ref, String tag](consume ap)\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTupleDestructiveReadAndNonEphemeralValid)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  var mixed: (String iso, String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "    mixed = (recover iso String end, s, s)\n"
    "  new trn create_trn() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "    mixed = (recover iso String end, s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p1: Pair iso = Pair\n"
    "    (let a1: String val, let b1: String val) =\n"
    "      ((consume p1).f = (recover iso String end, recover iso String end))\n"
    "    let p1t: Pair trn = Pair.create_trn()\n"
    "    (let a1t: String val, let b1t: String val) =\n"
    "      ((consume p1t).f = (recover trn String end, recover trn String end))\n"
    "    let p2: Pair iso = Pair\n"
    "    (let m2i: String iso, let m2a: String val, let m2b: String val) =\n"
    "      ((consume p2).mixed =\n"
    "        (recover iso String end, recover iso String end, recover iso String end))\n"
    "    let p3: Pair iso = Pair\n"
    "    (let t3a: String tag, let t3b: String tag) = p3.f\n"
    "    (let d3a: String tag, let d3b: String tag) =\n"
    "      (p3.f = (recover iso String end, recover iso String end))\n"
    "    let p4: Pair trn = Pair.create_trn()\n"
    "    (let b4a: String box, let b4b: String box) = p4.f\n"
    "    let s4a: String trn = recover trn String end\n"
    "    let s4b: String trn = recover trn String end\n"
    "    (let d4a: String box, let d4b: String box) =\n"
    "      (p4.f = (consume s4a, consume s4b))\n";

  TEST_COMPILE(src);
}

// X is one non-sendable leaf and the String ref is another, so the whole tuple
// is a val.
TEST_F(CapSafetyTest, EphemeralIsectConstraintTupleUniformDowngradeRejected)
{
  const char* src =
    "trait NonTuple1\n"
    "trait NonTuple2\n"
    "class Pair\n"
    "primitive Helper\n"
    "  fun bad[T: Pair iso, A: NonTuple1 #any, B: NonTuple2 #any, X: (A & B)](\n"
    "    x: T^->(X, String ref)): (T^->X, String val) =>\n"
    "    x\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The intersection is one non-sendable leaf and the String ref is another, so
// the whole tuple is a val.
TEST_F(CapSafetyTest, EphemeralConcreteIsectTupleUniformDowngradeRejected)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class Holder\n"
    "  let f: ((String iso, (T1 ref & T2 ref)), String ref)\n"
    "  new iso create() => f = ((recover iso String end, C), String)\n"
    "primitive Helper\n"
    "  fun bad(h: Holder iso):\n"
    "    ((String val, (T1 iso^ & T2 iso^)), String val)\n"
    "  =>\n"
    "    (consume h).f\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowThisTrnValRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    pair = (s, s)\n"
    "class Outer\n"
    "  fun box leak(h: this->Inner trn): (String val, String val) =>\n"
    "    (consume h).pair\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowGenericReadTrnValRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun leak[T: Outer #read](h: T->Inner trn): (String val, String val) =>\n"
    "    (consume h).pair\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowReifyThisTrnRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    pair = (s, s)\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): R ? => error\n"
    "class Outer\n"
    "  fun box leak(): (String val, String val) ? =>\n"
    "    Gen.get[Seen[this->Inner trn]]()?\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowReifyGenericTrnRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    pair = (s, s)\n"
    "class Outer\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): R ? => error\n"
    "primitive Helper\n"
    "  fun leak[T: Outer #read](): (String val, String val) ? =>\n"
    "    Gen.get[Seen[T->Inner trn]]()?\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowReifyGenericIsoRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    pair = (s, s)\n"
    "class Outer\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): R ? => error\n"
    "primitive Helper\n"
    "  fun leak[T: Outer #read](): (String val, String val) ? =>\n"
    "    Gen.get[Seen[T->Inner iso]]()?\n";

  const char* errs[] = {"can't be a viewpoint, because it can be a tag", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowReifyDoubleGenericRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    pair = (s, s)\n"
    "class Outer\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): R ? => error\n"
    "primitive Helper\n"
    "  fun leak[T: Outer #read, B: Inner trn]():\n"
    "    (String val, String val) ? =>\n"
    "    Gen.get[Seen[T->B]]()?\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowBoxAccepted)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() =>\n"
    "    let s: String ref = String\n"
    "    pair = (s, s)\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): R ? => error\n"
    "class Outer\n"
    "  fun box read_direct(h: this->Inner trn): (String box, String box) =>\n"
    "    (consume h).pair\n"
    "  fun box read_reify(): (String box, String box) ? =>\n"
    "    Gen.get[Seen[this->Inner trn]]()?\n"
    "primitive Helper\n"
    "  fun read_gen[T: Outer #read](h: T->Inner trn): (String box, String box) =>\n"
    "    (consume h).pair\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: Outer box = Outer\n"
    "    let i1: Inner trn = Inner\n"
    "    let i3: Inner trn = Inner\n"
    "    o.read_direct(consume i1)\n"
    "    try o.read_reify()? end\n"
    "    Helper.read_gen[Outer box](consume i3)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralChainedNotDowngradedArrowToTupleFieldRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new create() => let s: String ref = String; f = (s, s)\n"
    "class Outer\n"
    "  var pair: Pair ref\n"
    "  new iso create() => pair = Pair\n"
    "primitive Helper\n"
    "  fun bad[T: Outer iso](outer_pair: T^->Pair ref):\n"
    "    (String val, String ref) ? =>\n"
    "    iftype T <: Outer iso then\n"
    "      outer_pair.f\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralChainedNotDowngradedArrowToTupleFieldValid)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new create() => let s: String ref = String; f = (s, s)\n"
    "class Outer\n"
    "  var pair: Pair ref\n"
    "  new create() => pair = Pair\n"
    "  new iso create_iso() => pair = Pair\n"
    "primitive Helper\n"
    "  fun get_iso[T: Outer iso](outer_pair: T^->Pair ref):\n"
    "    (String val, String val) ? =>\n"
    "    iftype T <: Outer iso then\n"
    "      outer_pair.f\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "  fun get_ref[T: Outer #read](outer_pair: T^->Pair ref):\n"
    "    (String ref, String ref) ? =>\n"
    "    iftype T <: Outer ref then\n"
    "      outer_pair.f\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let oref: Outer ref = Outer\n"
    "      (let r1: String ref, let r2: String ref) =\n"
    "        Helper.get_ref[Outer ref](oref.pair)?\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowReflattenBareLambdaRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun make[T: Pair #read]():\n"
    "    @{(Seen[T->Pair trn, (String ref, String ref)]): String iso^} =>\n"
    "    @{(y: Seen[T->Pair trn, (String ref, String ref)]): String iso^ =>\n"
    "      iftype T <: Pair ref then y._1 else recover iso String end end}\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowReflattenBareLambdaValid)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun run[T: Pair #read](p: Pair iso): String val ? =>\n"
    "    let fn = @{(\n"
    "      y: Seen[T->Pair trn, (String ref, String ref)]): String val =>\n"
    "      iftype T <: Pair ref then y._1 else \"\" end}\n"
    "    iftype T <: Pair ref then fn((consume p).f) else error end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let p: Pair iso = Pair\n"
    "      let v: String val = Helper.run[Pair ref](consume p)?\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowReflattenGenericLambdaRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun run[T: Pair #read](p: Pair iso): String iso^ ? =>\n"
    "    let fn = {(\n"
    "      y: Seen[T->Pair trn, (String ref, String ref)]): String iso^ ? =>\n"
    "      iftype T <: Pair ref then y._1 else error end\n"
    "    }\n"
    "    iftype T <: Pair ref then fn((consume p).f)? else error end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowReflattenGenericLambdaValid)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun run[T: Pair #read](p: Pair iso): String val ? =>\n"
    "    let fn = {(\n"
    "      y: Seen[T->Pair trn, (String ref, String ref)]): String val ? =>\n"
    "      iftype T <: Pair ref then y._1 else error end\n"
    "    }\n"
    "    iftype T <: Pair ref then fn((consume p).f)? else error end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let p: Pair iso = Pair\n"
    "      let v: String val = Helper.run[Pair ref](consume p)?\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowReflattenObjectLiteralRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun run[T: Pair #read](p: Pair iso): String iso^ ? =>\n"
    "    let obj = object\n"
    "      fun apply(\n"
    "        y: Seen[T->Pair trn, (String ref, String ref)]):\n"
    "        String iso^ ? =>\n"
    "        iftype T <: Pair ref then y._1 else error end\n"
    "    end\n"
    "    iftype T <: Pair ref then obj((consume p).f)? else error end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowReflattenObjectLiteralValid)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun run[T: Pair #read](p: Pair iso): String val ? =>\n"
    "    let obj = object\n"
    "      fun apply(\n"
    "        y: Seen[T->Pair trn, (String ref, String ref)]): String val ? =>\n"
    "        iftype T <: Pair ref then y._1 else error end\n"
    "    end\n"
    "    iftype T <: Pair ref then obj((consume p).f)? else error end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let p: Pair iso = Pair\n"
    "      let v: String val = Helper.run[Pair ref](consume p)?\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralArrowReceiverIsoBoxMethodTupleRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new create() => let s: String ref = String; f = (s, s)\n"
    "  fun box get(): this->(String ref, String ref) => f\n"
    "class Outer[P: Pair ref]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "primitive Helper\n"
    "  fun leak[P: Pair ref](o: Outer[P] iso): (String val, String ref) =>\n"
    "    ((consume o).pair).get()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralArrowReceiverTrnBoxMethodTupleRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new create() => let s: String ref = String; f = (s, s)\n"
    "  fun box get(): this->(String ref, String ref) => f\n"
    "class Outer[P: Pair ref]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "primitive Helper\n"
    "  fun leak[P: Pair ref](o: Outer[P] trn): (String val, String ref) =>\n"
    "    ((consume o).pair).get()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralArrowReceiverReadBoxMethodTupleRejected)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new create() => let s: String ref = String; f = (s, s)\n"
    "  fun box get(): this->(String ref, String ref) => f\n"
    "class Outer[P: Pair #read]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "primitive Helper\n"
    "  fun leak[P: Pair #read](o: Outer[P] iso): (String val, String ref) ? =>\n"
    "    let res = ((consume o).pair).get()\n"
    "    iftype P <: Pair ref then\n"
    "      res\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralArrowReceiverBoxMethodValid)
{
  const char* src =
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new create() => let s: String ref = String; f = (s, s)\n"
    "  fun box get(): this->(String ref, String ref) => f\n"
    "class Outer[P: Pair ref]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "primitive Helper\n"
    "  fun from_iso[P: Pair ref](o: Outer[P] iso): (String ref, String ref) =>\n"
    "    ((consume o).pair).get()\n"
    "  fun from_non_eph_trn[P: Pair ref](o: Outer[P] trn):\n"
    "    (String box, String box) =>\n"
    "    o.pair.get()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let oi: Outer[Pair ref] iso = recover iso Outer[Pair ref](Pair) end\n"
    "    (let r1: String ref, let r2: String ref) =\n"
    "      Helper.from_iso[Pair ref](consume oi)\n"
    "    let ot: Outer[Pair ref] trn = recover trn Outer[Pair ref](Pair) end\n"
    "    (let b1: String box, let b2: String box) =\n"
    "      Helper.from_non_eph_trn[Pair ref](consume ot)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowConsumeLocalRejected)
{
  const char* src =
    "type Seen[O: Holder #any, X: Any #any] is O^->X\n"
    "class Holder\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; pair = (s, s)\n"
    "primitive Helper\n"
    "  fun bad[T: Holder #read](\n"
    "    pair: Seen[T->Holder trn, (String ref, String ref)]):\n"
    "    String iso^ ? =>\n"
    "    iftype T <: Holder ref then\n"
    "      (consume pair)._1\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowChainRejected)
{
  const char* src =
    "type Seen[O: Holder #any, X: Any #any] is O^->X\n"
    "class Elem\n"
    "  fun box touch() => None\n"
    "class Holder\n"
    "  var pair: (Elem ref, Elem ref)\n"
    "  new iso create() => let e: Elem ref = Elem; pair = (e, e)\n"
    "primitive Helper\n"
    "  fun bad[T: Holder #read](\n"
    "    pair: Seen[T->Holder trn, (Elem ref, Elem ref)]):\n"
    "    Elem iso^ ? =>\n"
    "    iftype T <: Holder ref then\n"
    "      pair._1.>touch()\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowAliasTypeParamRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class Pair[A: NonTuple #any, B: NonTuple #any]\n"
    "  var f: (A, B)\n"
    "  new create(a: A, b: B) => f = (consume a, consume b)\n"
    "class Inner\n"
    "type Seen[O: Inner #any, X] is O^->X\n"
    "primitive Helper\n"
    "  fun bad[T: Pair[A, B] #read, A: NonTuple #any, B: NonTuple #any](\n"
    "    pair: Seen[T->Inner trn, (A, B)]): Seen[T->Inner trn, A!] =>\n"
    "    pair._1\n";

  // Only the body's type can adapt as val->, so the note names the subtype.
  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "the subtype can adapt ephemeral iso^/trn^ viewpoints as val->"));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowAliasTypeParamValid)
{
  const char* src =
    "class Inner\n"
    "type Seen[O: Inner #any, X] is O^->X\n"
    "class Pair[A, B]\n"
    "  var f: (A, B)\n"
    "  new create(a: A, b: B) => f = (consume a, consume b)\n"
    "primitive Helper\n"
    "  fun ok[T: Pair[A, B] #read, A: Any #read, B: Any #read](\n"
    "    pair: Seen[T->Inner trn, (A, B)]): val->A ? =>\n"
    "    iftype T <: Pair[A, B] ref then\n"
    "      pair._1\n"
    "    else\n"
    "      error\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowUnnarrowedSubtypingRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (String ref, String ref)]):\n"
    "    Seen[T->Pair trn, String ref] =>\n"
    "    pair._1\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowPossibleCapsMatchRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (String ref, String ref)]) =>\n"
    "    iftype T <: Pair ref then\n"
    "      match pair._1\n"
    "      | let s: String ref => None\n"
    "      end\n"
    "    end\n";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowPossibleCapsAliasConstraint)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "primitive Sink\n"
    "  fun accept[X: Any #alias](x: X) => None\n"
    "class Outer\n"
    "  fun box ok(h: this->Inner trn) =>\n"
    "    Sink.accept(((consume h).pair)._1)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowRecoverRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; f = (s, s)\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (String ref, String ref)]):\n"
    "    String iso^ ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      recover iso pair._1 end\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"can't recover to this capability", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowArrayLiteralRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "  var f: ((String ref | U8), String ref)\n"
    "  new iso create() => f = (String, String)\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, ((String ref | U8), String ref)]):\n"
    "    Array[(String iso | U8)] ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      [pair._1]\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"array element not a subtype of specified array type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowMethodCallValid)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Elem\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Pair\n"
    "  var f: (Elem ref, Elem ref)\n"
    "  new iso create() => let e: Elem ref = Elem; f = (e, e)\n"
    "primitive Helper\n"
    "  fun ok[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (Elem ref, Elem ref)]): String val ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      pair._1.get()\n"
    "    else\n"
    "      error\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowTypeAliasMemoRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "type Wrap[X: #any*] is X\n"
    "type Both[X: #any*, Y: #any*] is ref->(Wrap[X], Wrap[Y])\n"
    "class Box[A: #any*]\n"
    "  new create() => None\n"
    "class Pair\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; pair = (s, s)\n"
    "primitive Wrapper\n"
    "  fun both[X: #any*, Y: #any*](x: Box[X], y: Box[Y]): Box[Both[X, Y]] =>\n"
    "    Box[Both[X, Y]]\n"
    "  fun box_of[X: #any*](x: X!): Box[X] => Box[X]\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read](\n"
    "    p: Seen[T->Pair trn, (String ref, String ref)]):\n"
    "    Box[(String iso^, String iso^)] ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      let bx = Box[Seen[T->Pair trn, String ref]]\n"
    "      let by = Wrapper.box_of(p._1)\n"
    "      Wrapper.both(bx, by)\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowMethodGuardValid)
{
  const char* src =
    "class Holder\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; pair = (s, s)\n"
    "class Box[A]\n"
    "interface Guarded[X, A]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: Box[A] ref\n"
    "class Impl[X, A] is Guarded[X, A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Box[A] ref => 1\n"
    "primitive Helper\n"
    "  fun ok[T: Holder #any](): U8 ? =>\n"
    "    iftype T <: Holder iso then\n"
    "      let g: Guarded[Box[(String val, String val)] ref,\n"
    "        T^->(String ref, String ref)] =\n"
    "        Impl[Box[(String val, String val)] ref,\n"
    "          T^->(String ref, String ref)]\n"
    "      g.f()\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.ok[Holder iso]()? end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowMethodGuardMismatchRejected)
{
  // With an open guard subject `X`, `T^->(String ref, String ref)` and
  // `(T^->String ref, T^->String ref)` give different guards: the first is
  // `(String val, String val)` and the second `(String iso^, String iso^)`.
  // The guard of `g`'s specialization doesn't cover the guard of `x`'s, and
  // the unguarded method of `g` doesn't return what the specialization of `x`
  // returns, so `g` isn't an `x`.
  const char* src =
    "class Holder\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; pair = (s, s)\n"
    "class Box[A: #any*]\n"
    "interface Guarded[X, A: #any*]\n"
    "  fun f(): (U8 | None)\n"
    "  fun f(): U8 iftype X <: Box[A] ref\n"
    "class Impl[X, A: #any*]\n"
    "  fun f(): (U8 | None) => None\n"
    "  fun f(): U8 iftype X <: Box[A] ref => 1\n"
    "primitive Helper\n"
    "  fun bad[T: Holder #any, X]() =>\n"
    "    iftype T <: Holder iso then\n"
    "      let g: Guarded[X, T^->(String ref, String ref)] =\n"
    "        Impl[X, T^->(String ref, String ref)]\n"
    "      let x: Guarded[X, (T^->String ref, T^->String ref)] = g\n"
    "    end\n";

  DO(test_expected_error_with_frame(src, "expr",
    "right side must be a subtype of left side",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(CapSafetyTest, EphemeralIntersectionBranchCoverageValid)
{
  const char* src =
    "interface I1\n"
    "  fun f()\n"
    "interface I2\n"
    "  fun g()\n"
    "class Impl\n"
    "  fun f() => None\n"
    "  fun g() => None\n"
    "class SameParam[A: I1 #any, X: (A! & A)]\n"
    "  var f: X\n"
    "  new create(v: X) => f = consume v\n"
    "class NonTupleGen[A: I1 #any, B: I2 #any, X: (A & B)]\n"
    "  var f: X\n"
    "  new create(v: X) => f = consume v\n"
    "class SingleIsectTag\n"
    "  var f: ((I1 ref & I2 ref), Any tag)\n"
    "  new iso create() => f = (Impl, Impl)\n"
    "class ArrowLeaf[A: Any #any]\n"
    "  var f_val: (val->A, String ref)\n"
    "  var f_box: (box->A, String ref)\n"
    "  new create(a: val->A, b: box->A) =>\n"
    "    f_val = (a, String)\n"
    "    f_box = (b, String)\n"
    "class Pair\n"
    "primitive Helper\n"
    "  fun same_param[T: SameParam[A, X] iso, A: I1 #any, X: (A! & A)](\n"
    "    s: SameParam[A, X] iso): T^->X =>\n"
    "    (consume s).f\n"
    "  fun send_any[T: Pair iso, A: Any #send, B: I2 #any, X: (A & B)](\n"
    "    x: T^->X): T^->X =>\n"
    "    x\n"
    "  fun non_tuple_gen[T: NonTupleGen[A, B, X] iso, A: I1 #any, B: I2 #any,\n"
    "    X: (A & B)](s: NonTupleGen[A, B, X] iso): T^->X =>\n"
    "    (consume s).f\n"
    "  fun arrow_val[A: Any #any](a: ArrowLeaf[A] iso): (val->A, String iso^) =>\n"
    "    (consume a).f_val\n"
    "  fun arrow_box[A: Any #any](a: ArrowLeaf[A] iso):\n"
    "    (val->box->A, String val) =>\n"
    "    (consume a).f_box\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let sp_impl: SameParam[Impl ref, Impl ref] iso =\n"
    "      recover iso SameParam[Impl ref, Impl ref](Impl) end\n"
    "    let _: Impl iso =\n"
    "      Helper.same_param[SameParam[Impl ref, Impl ref] iso, Impl ref,\n"
    "        Impl ref](consume sp_impl)\n"
    "    let st: SingleIsectTag iso = SingleIsectTag\n"
    "    let _: ((I1 iso & I2 iso), Any tag) = (consume st).f\n"
    "    let _: Impl val =\n"
    "      Helper.send_any[Pair iso, Impl val, Impl val, Impl val](\n"
    "        recover val Impl end)\n"
    "    let nt: NonTupleGen[Impl ref, Impl ref, Impl ref] iso =\n"
    "      recover iso NonTupleGen[Impl ref, Impl ref, Impl ref](Impl) end\n"
    "    let _: Impl iso =\n"
    "      Helper.non_tuple_gen[NonTupleGen[Impl ref, Impl ref, Impl ref] iso,\n"
    "        Impl ref, Impl ref, Impl ref](consume nt)\n";

  TEST_COMPILE(src);
}

// A! and A in the constraint name one type, but that type can be a tuple of
// two refs.
TEST_F(CapSafetyTest, EphemeralSameParamIntersectionConstraintRejected)
{
  const char* src =
    "type Refs is (String ref, String ref)\n"
    "class Holder[A]\n"
    "  var f: A\n"
    "  new create(v: A) => f = consume v\n"
    "primitive Helper\n"
    "  fun take[A, X: (A! & A)](h: Holder[X] iso) =>\n"
    "    let x: X = (consume h).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder[Refs] iso = recover iso\n"
    "      let x: String ref = String\n"
    "      Holder[Refs]((x, x))\n"
    "    end\n"
    "    Helper.take[Refs, Refs](consume h)\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// Each union in the constraint has a member that can be a tuple of two refs.
TEST_F(CapSafetyTest, EphemeralUnionInIntersectionConstraintRejected)
{
  const char* src =
    "type Refs is (String ref, String ref)\n"
    "class Holder[A]\n"
    "  var f: A\n"
    "  new create(v: A) => f = consume v\n"
    "primitive Helper\n"
    "  fun take[A, B, X: ((A | String tag) & (B | String tag))](\n"
    "    h: Holder[X] iso)\n"
    "  =>\n"
    "    let x: X = (consume h).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder[Refs] iso = recover iso\n"
    "      let s: String ref = String\n"
    "      Holder[Refs]((s, s))\n"
    "    end\n"
    "    Helper.take[Refs, Refs, Refs](consume h)\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// Each alias in the constraint can be a tuple of two refs.
TEST_F(CapSafetyTest, EphemeralAliasMembersIntersectionConstraintRejected)
{
  const char* src =
    "type Refs is (String ref, String ref)\n"
    "type AliasA[A] is A\n"
    "type AliasB[B] is B\n"
    "class Holder[A]\n"
    "  var f: A\n"
    "  new create(v: A) => f = consume v\n"
    "primitive Helper\n"
    "  fun take[A, B, X: (AliasA[A] & AliasB[B])](h: Holder[X] iso) =>\n"
    "    let x: X = (consume h).f\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder[Refs] iso = recover iso\n"
    "      let s: String ref = String\n"
    "      Holder[Refs]((s, s))\n"
    "    end\n"
    "    Helper.take[Refs, Refs, Refs](consume h)\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralArrowBoxLeafDowngradesTupleRejected)
{
  const char* src =
    "class ArrowLeaf[A: Any #any]\n"
    "  var f_box: (box->A, String ref)\n"
    "  new create(b: box->A) => f_box = (b, String)\n"
    "primitive Helper\n"
    "  fun bad[A: Any #any](a: ArrowLeaf[A] iso): (val->box->A, String iso^) =>\n"
    "    (consume a).f_box\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralEntityHasMembersTraitAliasIsectValid)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"
    "trait T2\n"
    "  fun g()\n"
    "interface SubT1 is T1\n"
    "type AliasT1 is T1\n"
    "interface SubAlias is AliasT1\n"
    "interface SubIsect is (T1 & T2)\n"
    "class Impl is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"
    "class Holder\n"
    "  let f1: (SubT1 ref & SubAlias ref)\n"
    "  let f2: (SubIsect ref & SubT1 ref)\n"
    "  new iso create() =>\n"
    "    f1 = Impl\n"
    "    f2 = Impl\n"
    "primitive Helper\n"
    "  fun get1[T: Holder iso](h: Holder iso): T^->(SubT1 ref & SubAlias ref) =>\n"
    "    (consume h).f1\n"
    "  fun get2[T: Holder iso](h: Holder iso): T^->(SubIsect ref & SubT1 ref) =>\n"
    "    (consume h).f2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r1: (SubT1 iso & SubAlias iso) = Helper.get1[Holder iso](Holder)\n"
    "    let r2: (SubIsect iso & SubT1 iso) = Helper.get2[Holder iso](Holder)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralEntityHasMembersCyclicEmptyInterfacesTerminates)
{
  const char* src =
    "interface CycA is CycB\n"
    "interface CycB is CycA\n"
    "primitive Helper\n"
    "  fun f[T: Con iso](x: T^->(CycA ref & CycB ref)) => None\n";

  const char* errs[] = {"traits and interfaces can't be recursive", NULL};
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(CapSafetyTest, EphemeralLookupNonEphemeralTrnArrowReceiverRejected)
{
  const char* src =
    "class Pair\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Outer[P: Pair ref]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "  fun trn leak(): String ref => pair.get()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLookupNonEphemeralTrnArrowReceiverValid)
{
  const char* src =
    "class Pair\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Outer[P: Pair #read]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "  fun trn ok(): String box => pair.get()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o1: Outer[Pair val] trn = recover trn Outer[Pair val](recover val Pair end) end\n"
    "    let o2: Outer[Pair box] trn = recover trn Outer[Pair box](Pair) end\n"
    "    let o3: Outer[Pair ref] trn = recover trn Outer[Pair ref](Pair) end\n"
    "    let _: String box = (consume o1).ok()\n"
    "    let _: String box = (consume o2).ok()\n"
    "    let _: String box = (consume o3).ok()\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralLookupNonEphemeralIsoArrowReceiverReadRejected)
{
  const char* src =
    "class Pair\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Outer[P: Pair #read]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "  fun iso leak(): String box => pair.get()\n";

  const char* errs[] = {"receiver type is not a subtype of target type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLookupChainedTrnArrowReceiverRejected)
{
  const char* src =
    "class Pair\n"
    "  let s: String ref = String\n"
    "  fun box touch(cb: {(this->String ref)} val) => cb(s)\n"
    "class Outer[P: Pair ref]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "  fun trn bad() =>\n"
    "    (consume this).pair.>touch({(s: String ref) => None})\n";

  const char* errs[] = {"argument not assignable to parameter", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLookupNestedThisTrnArrowReceiverRejected)
{
  const char* src =
    "class Pair\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Inner[P: Pair ref]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "class Outer[P: Pair ref]\n"
    "  fun box leak(h: this->Inner[P] trn): String ref =>\n"
    "    ((consume h).pair).get()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// An inner viewpoint is evaluated before the outer one. An inner iso-> gives
// two String iso, which are sendable, so an outer iso^-> or trn^-> gives two
// String iso^. An inner ref-> leaves two String ref that can be one object, so
// each of them is a val.
TEST_F(CapSafetyTest, EphemeralOuterArrowOverInnerArrowPair)
{
  struct view_case_t
  {
    const char* name;
    const char* params;
    const char* args;
    const char* view;
    const char* pair;
  };

  // `@` is the capability of the inner viewpoint.
  const view_case_t cases[] = {
    {"pair", "B: Pair @", "B", "B->(String ref, String ref)",
      "(String iso^, String iso^)"},
    {"type argument", "B: Pair @, U: Any #any", "B, (String ref, String ref)",
      "B->U", "(String iso^, String iso^)"},
    {"tuple", "B: Pair @", "B", "(U8, (B->(String ref, String ref)))",
      "(U8, (String iso^, String iso^))"},
    {"union", "B: Pair @", "B", "((B->(String ref, String ref)) | None)",
      "((String iso^, String iso^) | None)"},
    {"union of counts", "B: Pair @", "B",
      "(B->(String ref | (String ref, String ref)))",
      "(String iso^ | (String iso^, String iso^))"},
    {"alias of a viewpoint", "B: Pair @", "B", "(ViewPair[B] | None)",
      "((String iso^, String iso^) | None)"},
    {"alias of a pair", "B: Pair @", "B", "(B->PairRef)",
      "(String iso^, String iso^)"},
    {"alias of a tuple", "B: Pair @", "B", "Wrapped",
      "((String iso^, String iso^), U32)"},
    {"viewpoint as an alias argument", "B: Pair @", "B",
      "Id[@->(String ref, String ref)]", "(String iso^, String iso^)"},
    {"three levels", "B: Pair @, V: Mid ref", "B, V",
      "(V->(B->(String ref, String ref)))", "(String iso^, String iso^)"},
    {"three levels, iso in the middle", "B: Pair ref, V: Mid @", "B, V",
      "(V->(B->(String ref, String ref)))", "(String iso^, String iso^)"},
  };

  for(const auto& c : cases)
  {
    for(const char* outer : {"iso", "trn"})
    {
      for(const char* inner : {"iso", "ref"})
      {
        SCOPED_TRACE(std::string(c.name) + ": " + outer + "^-> over " + inner +
          "->");
        bool type_arg = strchr(c.params, 'U') != NULL;
        bool valid = strcmp(inner, "iso") == 0;
        std::string pair = c.pair;

        // Without the downgrade the two String ref are two String trn^ here. A
        // String iso^ result rejects those too. A String trn^ result rejects
        // them only if they are a val.
        if(!valid && (strcmp(outer, "trn") == 0))
        {
          for(size_t at = pair.find("iso^"); at != std::string::npos;
            at = pair.find("iso^"))
            pair.replace(at, 4, "trn^");
        }

        std::string caller_params = type_arg ? "B: Pair @" : c.params;
        std::string src =
          "class Pair\n"
          "class Mid\n"
          "class Outer\n"
          "type Id[X: Any #any] is X\n"
          "type PairRef is (String ref, String ref)\n"
          "type ViewPair[B: Pair @] is B->(String ref, String ref)\n"
          "type Wrapped is (@->(String ref, String ref), U32)\n"
          "primitive Helper\n"
          "  fun get[T: Outer " + std::string(outer) + ", " + c.params +
          "]():\n"
          "    T^->" + c.view + " ? => error\n"
          "  fun read[T: Outer " + outer + ", " + caller_params + "]():\n"
          "    " + pair + " ? => get[T, " + c.args + "]()?\n";

        for(size_t at = src.find('@'); at != std::string::npos;
          at = src.find('@'))
          src.replace(at, 1, inner);

        errors_free(opt.check.errors);
        opt.check.errors = errors_alloc();

        if(valid)
        {
          DO(test_compile(src.c_str(), "expr"));
        } else {
          const char* errs[] = {"function body isn't the result type", NULL};
          DO(test_expected_errors(src.c_str(), "expr", errs));
        }
      }
    }
  }
}

TEST_F(CapSafetyTest, EphemeralRightNestedIsoArrowSingleElementValid)
{
  const char* src =
    "class Pair\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok[T: Outer iso, B: Pair iso](x: (String iso, U8)):\n"
    "    T^->(B->(String ref, U8)) => consume x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    (let s: String iso, let n: U8) =\n"
    "      Helper.ok[Outer iso, Pair iso]((recover iso String end, U8(1)))\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralTupleInstantiableTypeParamCellCastRejected)
{
  const char* src =
    "class Cell[X: Any #any]\n"
    "  var v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "primitive Exploit\n"
    "  fun cast[T: Con iso, A: Any ref](c: Cell[T^->A] ref): Any ref =>\n"
    "    c.v\n";

  // T^->A is an iso^ unless A is a tuple, and Cell doesn't allow an iso^.
  const char* errs[] = {"type argument is outside its constraint",
    "function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralTupleInstantiableTypeParamBoxConstraintRejected)
{
  const char* src =
    "class Box[B: Any iso]\n"
    "  new create() => None\n"
    "primitive Exploit\n"
    "  fun go[T: Con iso, A: Any ref](): Any ref =>\n"
    "    Box[T^->A]\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedOuterIsoInnerIsoTupleRejected)
{
  const char* src =
    "class Pair\n"
    "  var pair: (String ref, String ref)\n"
    "  new iso create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer[B: Pair iso]\n"
    "  var b: B\n"
    "  new iso create(b': B) => b = consume b'\n"
    "  fun iso leak(): (String val, String ref) =>\n"
    "    ((consume this).b).pair\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowMatchTypeArgsUnifyRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new create(s: String ref) => pair = (s, s)\n"
    "class Outer\n"
    "  fun box get_inner(h: this->Inner trn): this->Inner trn^ =>\n"
    "    consume h\n"
    "class Box[X: Any #any]\n"
    "  var n: U32 = 0\n"
    "  new val create() => None\n"
    "  new ref create_ref() => None\n"
    "primitive Exploit\n"
    "  fun mk[X: Any #any](dummy: X): Box[X] val =>\n"
    "    Box[X]\n"
    "  fun go[T: Outer #read](o: T, h: T->Inner trn): Box[String val] ref ? =>\n"
    "    let b1 = mk(o.get_inner(consume h).pair._1)\n"
    "    let u = if true then b1 else Box[String val].create_ref() end\n"
    "    match u\n"
    "    | let bad: Box[String val] ref =>\n"
    "      bad.n = 42\n"
    "      bad\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowMatchFallthroughRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new create(s: String ref) => pair = (s, s)\n"
    "class Outer\n"
    "  fun box get_inner(h: this->Inner trn): this->Inner trn^ =>\n"
    "    consume h\n"
    "class Box[X: Any #any]\n"
    "  new val create() => None\n"
    "  new iso create_iso() => None\n"
    "primitive Exploit\n"
    "  fun mk[X: Any #any](dummy: X): Box[X] val =>\n"
    "    Box[X]\n"
    "  fun go[T: Outer #read](o: T, h: T->Inner trn) =>\n"
    "    let b1 = mk(o.get_inner(consume h).pair._1)\n"
    "    let u = if true then b1 else Box[String val].create_iso() end\n"
    "    match consume u\n"
    "    | let _: Box[String val] box if false => None\n"
    "    | let _: Box[String val] iso => None\n"
    "    end\n";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowSupertypeValid)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "  fun box ok(h: this->Inner trn, v: String val) =>\n"
    "    var slot = ((consume h).pair)._1\n"
    "    slot = v\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowSupertypeBoxRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "  fun box bad(h: this->Inner trn, b: String box) =>\n"
    "    var slot = ((consume h).pair)._1\n"
    "    slot = b\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowThisMatchValid)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "  fun box ok(h: this->Inner trn): String box =>\n"
    "    match ((consume h).pair)._1\n"
    "    | let s: String box => s\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowThisMatchValRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "  fun box bad(h: this->Inner trn): String val =>\n"
    "    match ((consume h).pair)._1\n"
    "    | let s: String val => s\n"
    "    else\n"
    "      \"\"\n"
    "    end\n";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowLambdaCaptureFlattenValid)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "  fun box ok(h: this->Inner trn): String box =>\n"
    "    let elem = ((consume h).pair)._1\n"
    "    let f = {box()(elem): String box => elem}\n"
    "    f()\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowLambdaCaptureFlattenValRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "  fun box bad(h: this->Inner trn): String val =>\n"
    "    let elem = ((consume h).pair)._1\n"
    "    let f = {box()(elem): String val => elem}\n"
    "    f()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowMutateCallRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Elem\n"
    "  fun ref mutate() => None\n"
    "class Pair\n"
    "  var f: (Elem trn, Elem ref)\n"
    "  new iso create() => f = (recover trn Elem end, Elem)\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (Elem trn, Elem ref)]) =>\n"
    "    iftype T <: Pair ref then\n"
    "      pair._1.mutate()\n"
    "    end\n";

  const char* errs[] = {"receiver type is not a subtype of target type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowTrnElementBoxCallRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Elem\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Pair\n"
    "  var f: (Elem trn, Elem ref)\n"
    "  new iso create() => f = (recover trn Elem end, Elem)\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (Elem trn, Elem ref)]): String ref ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      pair._1.get()\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowTrnElementBoxCallValid)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Elem\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Pair\n"
    "  var f: (Elem trn, Elem ref)\n"
    "  new iso create() => f = (recover trn Elem end, Elem)\n"
    "primitive Helper\n"
    "  fun ok[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (Elem trn, Elem ref)]): String val ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      pair._1.get()\n"
    "    else\n"
    "      error\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest,
  EphemeralDowngradedArrowLambdaCapturePreservesDowngradeValid)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok[T: Outer #read](h: T->Inner trn, v: String val) =>\n"
    "    let elem = ((consume h).pair)._1\n"
    "    let fn = {ref()(elem, v) =>\n"
    "      var slot = elem\n"
    "      slot = v\n"
    "    }\n"
    "    fn()\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest,
  EphemeralDowngradedArrowLambdaCapturePreservesDowngradeRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun bad[T: Outer #read](h: T->Inner trn, b: String box) =>\n"
    "    let elem = ((consume h).pair)._1\n"
    "    let fn = {ref()(elem, b) =>\n"
    "      var slot = elem\n"
    "      slot = b\n"
    "    }\n"
    "    fn()\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowPartialAppPreservesDowngradeValid)
{
  const char* src =
    "class Cap\n"
    "  fun ref id[X](x: X): X => consume x\n"
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok[T: Outer #read](h: T->Inner trn, v: String val) =>\n"
    "    let elem = ((consume h).pair)._1\n"
    "    let c: Cap ref = Cap\n"
    "    let p = c~id(elem)\n"
    "    var slot = p()\n"
    "    slot = v\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest,
  EphemeralDowngradedArrowPartialAppPreservesDowngradeRejected)
{
  const char* src =
    "class Cap\n"
    "  fun ref id[X](x: X): X => consume x\n"
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun bad[T: Outer #read](h: T->Inner trn, b: String box) =>\n"
    "    let elem = ((consume h).pair)._1\n"
    "    let c: Cap ref = Cap\n"
    "    let p = c~id(elem)\n"
    "    var slot = p()\n"
    "    slot = b\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowSupertypeErrorFrame)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "  fun box bad(h: this->Inner trn, s: String box) =>\n"
    "    var y = ((consume h).pair)._1\n"
    "    y = s\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "String box is not a subtype of String val",
    "the supertype adapts ephemeral iso^/trn^ viewpoints as val->",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, PartialApplicationOfEphemeralViewpointResult)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "primitive Sink\n"
    "  fun id[X](x: X): X => x\n"
    "class Outer\n"
    "  fun box bad(h: this->Inner trn): String val =>\n"
    "    let p = Sink~id(((consume h).pair)._1)\n"
    "    p()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowTwoGuardedSpecializationsVerify)
{
  const char* src =
    "class Pair\n"
    "class Arr[X: #any*]\n"
    "type W1[T: Pair trn] is Arr[T^->(String ref, String ref)] ref\n"
    "type W2[T: Pair trn] is Arr[(T^->String ref, T^->String ref)] ref\n"
    "class Direct[X, T: Pair trn]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Arr[T^->(String ref, String ref)] ref => 1\n"
    "  fun f(): U8 iftype X <: Arr[(T^->String ref, T^->String ref)] ref => 2\n"
    "class Aliased[X, T: Pair trn]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: W1[T] => 1\n"
    "  fun f(): U8 iftype X <: W2[T] => 2\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowGuardInterfaceSubtypingRejected)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class Inner[E: NonTuple ref]\n"
    "class Outer\n"
    "class Arr[X: #any*]\n"
    "interface Super[X, A: #any*]\n"
    "  fun f(): Any\n"
    "  fun f(): String iftype X <: Arr[A] ref\n"
    "class Sub[X, B: #any*]\n"
    "  fun f(): Any => None\n"
    "  fun f(): String iftype X <: Arr[B] ref => \"\"\n"
    "type Whole[L: Inner[E] #any, E: NonTuple ref] is L^->(E, E)\n"
    "type Parts[L: Inner[E] #any, E: NonTuple ref] is (L^->E, L^->E)\n"
    "primitive Make\n"
    "  fun apply[R: #any*](): Arr[R] ? => error\n"
    "primitive Check[X]\n"
    "  fun mk_sub[B: #any*](b: Arr[B]): Sub[X, B] => Sub[X, B]\n"
    "  fun check[A: #any*](a: Arr[A], s: Super[X, A]) => None\n"
    "primitive Helper\n"
    "  fun ok_same[T: Outer #read, E: NonTuple ref, X]() ? =>\n"
    "    Check[X].check(Make[Whole[T->Inner[E] trn, E]]()?,\n"
    "      Check[X].mk_sub(Make[Whole[T->Inner[E] trn, E]]()?))\n"
    "  fun bad_diff[T: Outer #read, E: NonTuple ref, X]() ? =>\n"
    "    Check[X].check(Make[Whole[T->Inner[E] trn, E]]()?,\n"
    "      Check[X].mk_sub(Make[Parts[T->Inner[E] trn, E]]()?))\n";

  const char* errs[] = {
    "argument not assignable to parameter", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowErrorFramesAndParentheses)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "  fun box bad(h: this->Inner trn): String val =>\n"
    "    ((consume h).pair)._1\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  const char* frame0[] = {
    "function return type: String val",
    "(this->Inner trn^)->String ref",
    "String box is not a subtype of String val",
    "the subtype adapts ephemeral iso^/trn^ viewpoints as val->",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, EphemeralConcreteEmptyInterfaceIntersectionIdempotentValid)
{
  const char* src =
    "class Holder\n"
    "  var f: (Any ref & Any ref) = String\n"
    "  new iso create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = Holder\n"
    "    let x: (Any iso & Any iso) = (consume h).f\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralRecursiveTypeAliasTupleRejected)
{
  const char* src =
    "class Node[X]\n"
    "  var v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "type Rec is (None | (String ref, Node[Rec] ref))\n"
    "class Holder\n"
    "  var r: Rec\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    r = (s, Node[Rec]((s, Node[Rec](None))))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = Holder\n"
    "    match (consume h).r\n"
    "    | (let a: String val, let n: Node[Rec] ref) => None\n"
    "    end\n";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowRecoverValValid)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): R ? => error\n"
    "primitive Helper\n"
    "  fun ok_val[T: Outer #read](): String val ? =>\n"
    "    recover val Gen.get[Seen[T->Inner trn]]()?._1 end\n"
    "  fun ok_box[T: Outer #read](): String box ? =>\n"
    "    recover box Gen.get[Seen[T->Inner trn]]()?._1 end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralNestedGenericAliasPairRejected)
{
  const char* src =
    "type Pair[A, B] is (A, B)\n"
    "class Holder\n"
    "  var f: Pair[U32, Pair[String ref, String ref]]\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (1, (s, s))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = Holder\n"
    "    (_, (let a: String val, let b: String ref)) = (consume h).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralNestedGenericAliasOptPairRejected)
{
  const char* src =
    "type Opt[X] is (X | None)\n"
    "class Holder\n"
    "  var f: (Opt[Opt[String ref]], String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    f = (s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = Holder\n"
    "    (let a: (String ref | None), let b: String val) = (consume h).f\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralNestedGenericAliasOptTypeParamRejected)
{
  const char* src =
    "type OrStr[X] is (X | String ref)\n"
    "class Cell[X: Any #any]\n"
    "  var v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "primitive Helper\n"
    "  fun bad[T: Con iso, A: OrStr[OrStr[Any ref]]](c: Cell[T^->A] ref):\n"
    "    Any ref =>\n"
    "    c.v\n";

  // T^->A is an iso^ unless A is a tuple, and Cell doesn't allow an iso^.
  const char* errs[] = {"type argument is outside its constraint",
    "function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralNestedGenericAliasBothIsectValid)
{
  const char* src =
    "interface I1\n"
    "  fun f()\n"
    "interface I2\n"
    "  fun g()\n"
    "interface I3\n"
    "  fun h()\n"
    "class Impl\n"
    "  fun f() => None\n"
    "  fun g() => None\n"
    "  fun h() => None\n"
    "type Both[X, Y] is (X & Y)\n"
    "class Holder\n"
    "  var f: Both[I1 ref, Both[I2 ref, I3 ref]]\n"
    "  new iso create() => f = Impl\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = Holder\n"
    "    let x: (I1 iso & (I2 iso & I3 iso)) = (consume h).f\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralUnionAndIsectLeftViewpointReifyValid)
{
  const char* src =
    "interface I1\n"
    "  fun f()\n"
    "interface I2\n"
    "  fun g()\n"
    "class Pair\n"
    "  fun f() => None\n"
    "  fun g() => None\n"
    "primitive Helper\n"
    "  fun ok_class[T: Pair iso](x: T^->(String ref, String ref)) =>\n"
    "    None\n"
    "  fun ok_isect[T: (I1 iso & I2 iso & Pair iso)](x: T^->(String ref, String ref)) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: String val = \"a\"\n"
    "    let b: String val = \"b\"\n"
    "    Helper.ok_class[Pair iso]((a, b))\n"
    "    Helper.ok_isect[Pair iso]((a, b))\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralUnionLeftViewpointRejected)
{
  const char* src =
    "class Pair\n"
    "primitive Helper\n"
    "  fun get[T: (Pair iso | Pair ref)](): T^->(String ref, String ref) ? =>\n"
    "    error\n"
    "  fun bad(): (String box, String ref) ? =>\n"
    "    get[(Pair iso | Pair ref)]()?\n";

  const char* errs[] = {
    "can't be a viewpoint, because it isn't always one concrete type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverInnerIsoUnionPerBranchValid)
{
  const char* src =
    "class Pair\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok[T: Outer iso, B: Pair iso](\n"
    "    x: (String iso | (String iso, String iso))):\n"
    "    T^->(String ref | (B->(String ref, String ref))) => consume x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r1: (String iso | (String iso, String iso)) =\n"
    "      Helper.ok[Outer iso, Pair iso](recover iso String end)\n"
    "    let r2: (String iso | (String iso, String iso)) =\n"
    "      Helper.ok[Outer iso, Pair iso](\n"
    "        (recover iso String end, recover iso String end))\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverInnerArrowSendablePreservedValid)
{
  const char* src =
    "class Pair\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok_ref[T: Outer iso](\n"
    "    x: (String iso, String val, String val)):\n"
    "    T^->(ref->(String iso, String ref, String ref)) => consume x\n"
    "  fun ok_iso[T: Outer iso, B: Pair iso](\n"
    "    x: (String iso, String iso, String iso)):\n"
    "    T^->(B->(String iso, String ref, String ref)) => consume x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    (let a1: String iso, let b1: String val, let c1: String val) =\n"
    "      Helper.ok_ref[Outer iso]((recover iso String end, \"b\", \"c\"))\n"
    "    (let a2: String iso, let b2: String iso, let c2: String iso) =\n"
    "      Helper.ok_iso[Outer iso, Pair iso]((recover iso String end,\n"
    "        recover iso String end, recover iso String end))\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowGenericReadMatchValid)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok[T: Outer #read](h: T->Inner trn): String box =>\n"
    "    match ((consume h).pair)._1\n"
    "    | let s: String box => s\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowGenericReadMatchValRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun bad[T: Outer #read](h: T->Inner trn): String val =>\n"
    "    match ((consume h).pair)._1\n"
    "    | let s: String val => s\n"
    "    else\n"
    "      \"\"\n"
    "    end\n";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowThatCanBeATagRejected)
{
  const char* src =
    "class Inner\n"
    "class Outer\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): Array[R] val ? =>\n"
    "    error\n"
    "primitive Exploit\n"
    "  fun go[T: Outer #read](): Array[(String val, String val)] ref ? =>\n"
    "    match (if true then Gen.get[Seen[T->Inner iso]]()? else\n"
    "      Array[(String val, String val)] end)\n"
    "    | let bad: Array[(String val, String val)] ref =>\n"
    "      bad.push((\"a\", \"b\"))\n"
    "      bad\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"can't be a viewpoint, because it can be a tag", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowLowerReadNominalValid)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok[T: Outer #read](h: T->Inner trn, v: String val) =>\n"
    "    var slot = ((consume h).pair)._1\n"
    "    slot = v\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowLowerReadNominalBoxRejected)
{
  const char* src =
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun bad[T: Outer #read](h: T->Inner trn, b: String box) =>\n"
    "    var slot = ((consume h).pair)._1\n"
    "    slot = b\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowLowerBoundRejected)
{
  const char* src =
    "class Inner\n"
    "class Outer\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): Array[R] ref ? =>\n"
    "    error\n"
    "primitive Helper\n"
    "  fun bad[T: Outer #read](v: (String box, String box)) ? =>\n"
    "    Gen.get[Seen[T->Inner trn]]()?.push(v)\n";

  const char* errs[] = {"argument not assignable to parameter", NULL};
  const char* frame0[] = {
    "argument type is (String box, String box)",
    "parameter type requires ((T #read->Inner trn^)->String ref^,",
    "String box is not a subtype of String val: box is not a subcap of val",
    "the supertype adapts ephemeral iso^/trn^ viewpoints as val->",
    "String box is not a subtype of String val: box is not a subcap of val",
    "the supertype adapts ephemeral iso^/trn^ viewpoints as val->",
    "(String box, String box) is not a pairwise subtype of",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, EphemeralLookupLeftNestedArrowReceiverRejected)
{
  const char* src =
    "class Elem\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Inner\n"
    "  var pair: (Elem ref, Elem ref)\n"
    "  new trn create() => let e: Elem ref = Elem; pair = (e, e)\n"
    "class Outer\n"
    "  fun box bad(h: this->Inner trn): String ref =>\n"
    "    (((consume h).pair)._1).get()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLookupNonEphemeralIsoReadableBoxMethodValid)
{
  const char* src =
    "class Pair\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Outer[P: Pair val]\n"
    "  var pair: P\n"
    "  new create(p: P) => pair = p\n"
    "  fun iso ok(): String val => pair.get()\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralLookupDowngradedTrnNarrowedBoxMethodValid)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Elem\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Pair\n"
    "  var f: (Elem trn, Elem ref)\n"
    "  new trn create() => f = (recover trn Elem end, Elem)\n"
    "primitive Helper\n"
    "  fun ok[T: Pair #read](\n"
    "    pair: Seen[T->Pair trn, (Elem trn, Elem ref)]): String val ? =>\n"
    "    iftype T <: Pair ref then\n"
    "      pair._1.get()\n"
    "    else\n"
    "      error\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverInnerArrowShareParamValid)
{
  const char* src =
    "class Pair\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok[U: Outer iso, T: Pair val](x: U^->(T->String ref)) => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverInnerArrowReadParamRejected)
{
  const char* src =
    "class Pair\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun bad[U: Outer iso, T: Pair #read](x: U^->(T->String ref)) => None\n";

  const char* errs[] = {"illegal type for parameter", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, EphemeralAliasBareModifierArrowRejected)
{
  const char* src =
    "type IsoStr is iso->String ref\n"
    "type TrnStr is trn->String ref\n"
    "type AliasIso is IsoStr!\n"
    "primitive Helper\n"
    "  fun bad1(): String iso^ =>\n"
    "    let x: IsoStr! = recover iso String end\n"
    "    x\n"
    "  fun bad2(): String iso^ =>\n"
    "    let x: AliasIso = recover iso String end\n"
    "    x\n"
    "  fun bad3(): String trn^ =>\n"
    "    let x: TrnStr! = recover trn String end\n"
    "    x\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralAliasDeferredArrowInBodyAndNominalValid)
{
  const char* src =
    "class Box[A]\n"
    "type Id[X: Any #any] is X\n"
    "type Boxed[X: Any #any] is Box[X]\n"
    "type Wrapped is (iso->(String ref, String ref), U32)\n"
    "type Indirect is Id[iso->(String ref, String ref)]\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok1(w: Wrapped) => None\n"
    "  fun ok2(i: Indirect) => None\n"
    "  fun ok3[T: Outer iso](x: Box[(String iso, String iso)] iso):\n"
    "    T^->Boxed[iso->(String ref, String ref)] => consume x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverInnerEphemeralSingleLeafTraitValid)
{
  const char* src =
    "class Outer\n"
    "trait Base[T: Con #read]\n"
    "  fun take_read[U: Con #read](x: T^->(U^->String ref, String ref))\n"
    "  fun get_trn[U: Outer trn](): T^->(U^->String ref, String ref) ?\n"
    "class Sub is Base[Outer ref]\n"
    "  fun take_read[U: Con #read](x: (U^->String ref, String ref)) => None\n"
    "  fun get_trn[U: Outer trn](): (U^->String ref, String ref) ? => error\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverValTupleSiblingStaysIsoValid)
{
  const char* src =
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok1[T: Outer iso](x: ((U32, U32), String iso)):\n"
    "    T^->(val->(U32, U32), String ref) => consume x\n"
    "  fun ok2[T: Outer iso](x: ((String val, String val), String iso)):\n"
    "    T^->(val->(String ref, String ref), String ref) => consume x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    (_, let s1: String iso) =\n"
    "      Helper.ok1[Outer iso](((1, 2), recover iso String end))\n"
    "    (_, let s2: String iso) =\n"
    "      Helper.ok2[Outer iso](((\"a\", \"b\"), recover iso String end))\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest,
  EphemeralOuterArrowOverBoxTupleIsectUniformDowngradeRejected)
{
  const char* src =
    "class Pair\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun bad[T: Outer iso, B: Pair box, A: Any #send](\n"
    "    x: T^->((B->(String ref, String ref)) & A)):\n"
    "    ((String box, String box) & A^) => x\n";

  const char* errs[] = {
    "(String val, String val) is a tuple type, so it can't be a member of an "
      "intersection type: only traits and interfaces can",
    "(String box, String box) is a tuple type, so it can't be a member of an "
      "intersection type: only traits and interfaces can",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralThreeLevelInnerArrowSendablePreservedValid)
{
  const char* src =
    "class Pair\n"
    "class Mid\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok1[T: Outer iso, V: Mid ref, B: Pair iso](\n"
    "    x: (String iso, String iso, String iso)):\n"
    "    T^->(V->(B->(String iso, String ref, String ref))) => consume x\n"
    "  fun ok2[T: Outer iso, B: Mid ref, C: Pair ref](\n"
    "    x: ((String iso, String val), String val)):\n"
    "    T^->(B->((C->(String iso, String ref)), String ref)) => consume x\n"
    "  fun ok3[T: Outer iso, B: Mid iso, C: Pair iso](\n"
    "    x: ((String iso, String iso), String iso)):\n"
    "    T^->(B->((C->(String iso, String ref)), String ref)) => consume x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    (let a1: String iso, let b1: String iso, let c1: String iso) =\n"
    "      Helper.ok1[Outer iso, Mid ref, Pair iso](\n"
    "        (recover iso String end, recover iso String end,\n"
    "          recover iso String end))\n"
    "    ((let a2: String iso, let b2: String val), let c2: String val) =\n"
    "      Helper.ok2[Outer iso, Mid ref, Pair ref](\n"
    "        ((recover iso String end, \"b\"), \"c\"))\n"
    "    ((let a3: String iso, let b3: String iso), let c3: String iso) =\n"
    "      Helper.ok3[Outer iso, Mid iso, Pair iso](\n"
    "        ((recover iso String end, recover iso String end),\n"
    "          recover iso String end))\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralFlattenIsectConstraintAndSingleTypeParamContrastValid)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class Cell[A: NonTuple ref]\n"
    "  var f: A\n"
    "  new create(a: A) => f = a\n"
    "class Pair\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok_isect[T: Outer iso, B: Pair box, A, X: (A & Any ref)](\n"
    "    x: T^->(B->X)): val->X => x\n"
    "  fun ok_tuple_param[T: Outer iso, A: Any ref](x: {(): T^->A} val):\n"
    "    val->A => x()\n"
    "  fun ok_nontuple_field[A: NonTuple ref](h: Cell[A] iso): NonTuple iso^ =>\n"
    "    (consume h).f\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralLookupRecursiveLeftNestedArrowReceiverRejected)
{
  const char* src =
    "class Elem\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Inner\n"
    "  var pair: (Elem ref, Elem ref)\n"
    "  new trn create() => let e: Elem ref = Elem; pair = (e, e)\n"
    "class Mid\n"
    "  var inner: Inner trn\n"
    "  new trn create() => inner = Inner\n"
    "class Outer\n"
    "  fun box bad(m: this->Mid trn): String ref =>\n"
    "    ((((consume m).inner).pair)._1).get()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLookupIsoOverTrnReceiverValidAndTagRejected)
{
  const char* src =
    "class Pair\n"
    "  fun box take(s: this->String ref): U32 => 0\n"
    "class Outer[A: Con iso, B: Con trn, P: Pair ref]\n"
    "  fun ok(x: A->(B->P), s: String iso): U32 =>\n"
    "    x.take(consume s)\n"
    "  fun bad(x: A->(B->P), s: String tag): U32 =>\n"
    "    x.take(s)\n";

  const char* errs[] = {"argument not assignable to parameter", NULL};
  const char* frame0[] = {
    "argument type is String tag",
    "parameter type requires String ref^",
    "String tag is not a subtype of String ref^",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowTraitsDistinctGuardsRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "trait A[X, T: Pair #read]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8\n"
    "    iftype X <: Array[Seen[T->Pair trn, (String ref, String ref)]] ref\n"
    "  =>\n"
    "    1\n"
    "trait B[X, T: Pair #read]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8\n"
    "    iftype X <: Array[(Seen[T->Pair trn, String ref],\n"
    "      Seen[T->Pair trn, String ref])] ref => 2\n"
    "class C[X, T: Pair #read] is (A[X, T] & B[X, T])\n"
    "  fun f(): U8 => 0\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(CapSafetyTest, EphemeralDowngradedArrowTraitsDiamondConflictRejected)
{
  const char* src =
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "class Pair\n"
    "trait A\n"
    "  fun f[T: Pair #read](\n"
    "    x: Seen[T->Pair trn, (String ref, String ref)]) => None\n"
    "trait B\n"
    "  fun f[T: Pair #read](\n"
    "    x: (Seen[T->Pair trn, String ref], Seen[T->Pair trn, String ref]))\n"
    "  =>\n"
    "    None\n"
    "class C is (A & B)\n";

  const char* errs[] = {
    "clashing definitions for method 'f' provided, local disambiguation required",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(CapSafetyTest, EphemeralAliasBareModifierUnderOuterArrowRejected)
{
  const char* src =
    "type IsoStr is iso->String ref\n"
    "type TrnStr is trn->String ref\n"
    "type AliasIso is IsoStr!\n"
    "type Bang[X] is X!\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun get1[T: Outer #read](): T^->IsoStr! ? => error\n"
    "  fun get2[T: Outer #read](): T^->AliasIso ? => error\n"
    "  fun get3[T: Outer #read](): T^->TrnStr! ? => error\n"
    "  fun get4[T: Outer #read](): T^->Bang[iso->(String ref, String ref)] ? =>\n"
    "    error\n"
    "  fun ok1(): String tag ? => get1[Outer ref]()?\n"
    "  fun ok2(): String tag ? => get2[Outer ref]()?\n"
    "  fun ok3(): String box ? => get3[Outer ref]()?\n"
    "  fun bad1(): String iso ? => get1[Outer ref]()?\n"
    "  fun bad2(): String iso ? => get2[Outer ref]()?\n"
    "  fun bad3(): String trn ? => get3[Outer ref]()?\n"
    "  fun bad4(): (String iso, String iso) ? => get4[Outer ref]()?\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowAnyFallback)
{
  const char* src =
    "class Inner\n"
    "class Outer\n"
    "type Seen[A: Inner #any, X: Any #any] is A^->X\n"
    "primitive Helper\n"
    "  fun f[T: Outer #read](h_trn: T->Inner trn,\n"
    "    h_seen: Seen[T->Inner trn, Inner trn],\n"
    "    h_non_eph: T->Inner box) =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* h_trn = type_of("h_trn");
  ASSERT_EQ(TK_ARROW, ast_id(h_trn));
  ast_t* h_trn_eph = ast_dup(h_trn);
  type_set_eph(ast_childidx(h_trn_eph, 1), TK_EPHEMERAL);

  bool is_concrete = true;
  ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(h_trn_eph, &is_concrete,
    &opt));
  ASSERT_FALSE(is_concrete);

  // With a downgrade on h_trn_eph, T=ref still yields Inner trn^.
  force_downgrade(h_trn_eph);
  is_concrete = true;
  ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(h_trn_eph, &is_concrete,
    &opt));
  ASSERT_FALSE(is_concrete);
  ast_free_unattached(h_trn_eph);

  ast_t* h_seen = typealias_unfold(type_of("h_seen"));
  ASSERT_EQ(TK_ARROW, ast_id(h_seen));
  is_concrete = true;
  ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(h_seen, &is_concrete, &opt));
  ASSERT_FALSE(is_concrete);

  ast_t* h_seen_downgraded = ast_dup(h_seen);
  force_downgrade(h_seen_downgraded);
  ASSERT_FALSE(viewpoint_left_is_ephemeral_isolated(h_seen_downgraded, NULL,
    &opt));
  ast_free_unattached(h_seen_downgraded);
  ast_free_unattached(h_seen);

  ast_t* h_non_eph = type_of("h_non_eph");
  ASSERT_EQ(TK_ARROW, ast_id(h_non_eph));
  ASSERT_FALSE(viewpoint_left_is_ephemeral_isolated(h_non_eph, NULL, &opt));
}

TEST_F(CapSafetyTest, EphemeralTupleParamTrnAnyAndSendPreservedValid)
{
  const char* src =
    "class Outer\n"
    "primitive Helper\n"
    "  fun ok_trn[T: Outer trn, A: Any ref](x: {(): T^->A} val): val->A =>\n"
    "    x()\n"
    "  fun ok_any[T: Outer iso, A: Any ref](x: {(): T^->A} val): val->A ? =>\n"
    "    iftype T <: Outer iso then x() else error end\n"
    "  fun ok_send1[T: Outer iso, A: Any #send](x: A): T^->A => consume x\n"
    "  fun ok_send2[T: Outer iso, A: Any #send](x: (A, String val, String val)):\n"
    "    T^->(A, String ref, String ref) => consume x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralMatchLeftNestedArrowRejected)
{
  const char* src =
    "class Inner\n"
    "class Outer\n"
    "type Seen[A: Inner #any] is A^->(String ref, String ref)\n"
    "primitive Gen\n"
    "  fun get[R](): R ? => error\n"
    "primitive Helper\n"
    "  fun bad[T: Outer #read](): String val ? =>\n"
    "    match Gen.get[Seen[T->Inner trn]]()?._1\n"
    "    | let s: String val => s\n"
    "    else\n"
    "      error\n"
    "    end\n";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility with the same type",
    "pattern type: String val",
    "matching String box with String val^ could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, LeftNestedArrowViewpointLowerGlb)
{
  const char* src =
    "trait NonTuple\n"
    "  fun m()\n"
    "class Inner\n"
    "  var pair: (String ref, String ref)\n"
    "  new trn create() => let s: String ref = String; pair = (s, s)\n"
    "class GenInner[E: NonTuple ref]\n"
    "  var pair: (E, E)\n"
    "  new create(e: E) => pair = (e, e)\n"
    "class Outer\n"
    "class ReadInner[S: NonTuple #read]\n"
    "  var pair: (S, S)\n"
    "  new create(e: S) => pair = (e, e)\n"
    "primitive Helper\n"
    "  fun f[T: Outer #read, E: NonTuple ref, S: NonTuple #read](\n"
    "    h1: T->Inner trn, h2: T->GenInner[E] trn, h3: T->ReadInner[S] trn)\n"
    "  =>\n"
    "    let nom_arrow = ((consume h1).pair)._1\n"
    "    let tp_arrow = ((consume h2).pair)._1\n"
    "    let set_arrow = ((consume h3).pair)._1\n";

  TEST_COMPILE(src);

  ast_t* nom_downgraded = type_of("nom_arrow");
  ASSERT_EQ(TK_ARROW, ast_id(nom_downgraded));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_ALWAYS,
    viewpoint_arrow_downgrade(nom_downgraded, &opt));

  ast_t* downgraded_lower = viewpoint_lower(nom_downgraded, &opt);
  ASSERT_NE(nullptr, downgraded_lower);
  ASSERT_EQ(TK_NOMINAL, ast_id(downgraded_lower));
  ASSERT_EQ(TK_VAL, type_cap(downgraded_lower));
  ASSERT_EQ(TK_NONE, type_eph(downgraded_lower));
  ast_free_unattached(downgraded_lower);

  ast_t* nom_not_downgraded = ast_dup(nom_downgraded);
  ast_remove(ast_arrow_view_ctx(nom_not_downgraded));
  ast_t* glb_lower = viewpoint_lower(nom_not_downgraded, &opt);
  ASSERT_NE(nullptr, glb_lower);
  ASSERT_EQ(TK_NOMINAL, ast_id(glb_lower));
  ASSERT_EQ(TK_TRN, type_cap(glb_lower));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(glb_lower));
  ast_free_unattached(glb_lower);
  ast_free_unattached(nom_not_downgraded);

  ast_t* tp_downgraded = type_of("tp_arrow");
  ASSERT_EQ(TK_ARROW, ast_id(tp_downgraded));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_ALWAYS,
    viewpoint_arrow_downgrade(tp_downgraded, &opt));

  ast_t* tp_downgraded_lower = viewpoint_lower(tp_downgraded, &opt);
  ASSERT_NE(nullptr, tp_downgraded_lower);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(tp_downgraded_lower));
  ASSERT_EQ(TK_VAL, type_cap(tp_downgraded_lower));
  ASSERT_EQ(TK_NONE, type_eph(tp_downgraded_lower));
  ast_free_unattached(tp_downgraded_lower);

  ast_t* tp_not_downgraded = ast_dup(tp_downgraded);
  ast_remove(ast_arrow_view_ctx(tp_not_downgraded));
  ast_t* tp_lower = viewpoint_lower(tp_not_downgraded, &opt);
  ASSERT_NE(nullptr, tp_lower);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(tp_lower));
  ASSERT_EQ(TK_TRN, type_cap(tp_lower));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(tp_lower));
  ast_free_unattached(tp_lower);
  ast_free_unattached(tp_not_downgraded);

  // A target with a capability set has a lower bound too.
  ast_t* set_not_downgraded = ast_dup(type_of("set_arrow"));
  ASSERT_EQ(TK_ARROW, ast_id(set_not_downgraded));
  ast_remove(ast_arrow_view_ctx(set_not_downgraded));
  ast_t* set_lower = viewpoint_lower(set_not_downgraded, &opt);
  ASSERT_NE(nullptr, set_lower);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(set_lower));
  ASSERT_EQ(TK_TRN, type_cap(set_lower));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(set_lower));
  ast_free_unattached(set_lower);
  ast_free_unattached(set_not_downgraded);
}

TEST_F(CapSafetyTest, EphemeralSendableDeferredArrowCompoundAndAliasValid)
{
  const char* src =
    "type SendablePair is (iso->(String ref, U64))\n"
    "type MyStr is String ref\n"
    "type IsoStr is (iso->MyStr)\n"
    "class Holder\n"
    "  var pair1: (SendablePair, SendablePair)\n"
    "  var pair2: (IsoStr, String ref)\n"
    "  var triple: (SendablePair, String ref, String ref)\n"
    "  new iso create() =>\n"
    "    let s: String ref = String\n"
    "    pair1 = ((recover iso String end, 1), (recover iso String end, 2))\n"
    "    pair2 = (recover iso String end, String)\n"
    "    triple = ((recover iso String end, 1), s, s)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h1: Holder iso = Holder\n"
    "    let p1: ((String iso, U64), (String iso, U64)) = (consume h1).pair1\n"
    "    let h2: Holder iso = Holder\n"
    "    let p2: (String iso, String iso) = (consume h2).pair2\n"
    "    let h3: Holder iso = Holder\n"
    "    let t: ((String iso, U64), String val, String val) =\n"
    "      (consume h3).triple\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralNestedEphemeralInnerArrowDowngradeRejected)
{
  const char* src =
    "class Pair\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun get1[T: Outer #read, B: Pair iso]():\n"
    "    T^->(B^->(String ref, String ref)) ? => error\n"
    "  fun get2[T: Outer #read, B: Pair iso]():\n"
    "    T^->((B^->(String ref, String ref)), String ref) ? => error\n"
    "  fun get3[T: Outer #read, B: Pair iso, A1: Any ref, A2: Any ref,\n"
    "    X: (A1 & A2)](): T^->((B^->X), String ref) ? => error\n"
    "  fun get4[T: Outer #read, B: Pair iso, A: Any ref]():\n"
    "    T^->(B^->A) ? => error\n"
    "  fun bad1(): (String iso^, String iso^) ? => get1[Outer ref, Pair iso]()?\n"
    "  fun bad2(): ((String iso^, String iso^), String ref) ? =>\n"
    "    get2[Outer ref, Pair iso]()?\n"
    "  fun bad3[A1: Any ref, A2: Any ref, X: (A1 & A2)]():\n"
    "    (X, String ref) ? => get3[Outer ref, Pair iso, A1, A2, X]()?\n"
    "  fun bad4[A: Any ref](): Any iso^ ? => get4[Outer ref, Pair iso, A]()?\n"
    "  fun ok_send[U: Outer iso, T: Pair iso](\n"
    "    x: U^->(T^->(String ref, String ref))) => None\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralLeftNestedArrowRhsNeedsDowngradeRejected)
{
  const char* src =
    "class GenInner[A: Any ref]\n"
    "  var v: A\n"
    "  new create(a: A) => v = a\n"
    "class Outer\n"
    "  fun box leak[A: Any ref](h: this->GenInner[A] trn): val->A =>\n"
    "    (consume h).v\n"
    "  fun box ok[A: Any ref](h: this->GenInner[A] trn): box->A =>\n"
    "    (consume h).v\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralDeferredArrowAliasConstraintRejected)
{
  const char* src =
    "type NeedRef[X: String ref] is X\n"
    "class Outer\n"
    "primitive Helper\n"
    "  fun bad[T: Outer iso](x: T^->NeedRef[iso->String ref]) => None\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// check_unguarded_declarations (traits.c) rejects this program.
// viewpoint.c's type_can_be_tuple and bound_non_sendable_leaves and
// matchfallthrough.c's types_overlap_depth rely on that rule: it makes
// is_top_type exact for an interface. If the rule is relaxed, change all three
// first.
TEST_F(CapSafetyTest, EphemeralGuardOnlyInterfaceNeedsDefault)
{
  const char* src =
    "interface val IG[Y: Any val]\n"
    "  fun only_u8(): U8 iftype Y <: U8\n"
    "\n"
    "class Q\n"
    "  var n: U64 = 0\n"
    "\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "\n"
    "primitive Pr\n"
    "  fun f[B: Any val, A: IG[B] ref](h: Cell[A] iso): Any iso^ =>\n"
    "    (consume h).item\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = recover iso let q: Q ref = Q; Cell[(Q ref, Q ref)]((q, q)) end\n"
    "    let a: Any iso = Pr.f[String, (Q ref, Q ref)](consume c)";

  const char* errs[] = {"'only_u8' has an iftype specialization but no "
    "default method (without a guard)", NULL};
  DO(test_expected_errors(src, "traits", errs));
  ASSERT_EQ((size_t)2, errors_get_first(opt.check.errors)->line);
}

// With a default method, the interface has methods for every type argument,
// so a tuple doesn't fit it, and a read through a consumed iso of a type
// parameter bounded by it can't hide two references to one object.
TEST_F(CapSafetyTest, EphemeralGuardedInterfaceWithDefaultRejectsTupleArgument)
{
  const char* src =
    "interface val IG[Y: Any val]\n"
    "  fun only_u8(): U8 iftype Y <: U8\n"
    "  fun only_u8(): U8 => 0\n"
    "\n"
    "class Q\n"
    "  var n: U64 = 0\n"
    "\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "\n"
    "primitive Pr\n"
    "  fun f[B: Any val, A: IG[B] ref](h: Cell[A] iso): Any iso^ =>\n"
    "    (consume h).item\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = recover iso let q: Q ref = Q; Cell[(Q ref, Q ref)]((q, q)) end\n"
    "    let a: Any iso = Pr.f[String, (Q ref, Q ref)](consume c)";

  DO(test_expected_error_with_frame(src, "expr",
    "type argument is outside its constraint", "the subtype is a tuple"));
  ASSERT_EQ((size_t)19, errors_get_first(opt.check.errors)->line);
}

// When a type argument fails a constraint that is a tuple of viewpoints with
// an ephemeral origin, the error notes the val-> adaptation of the
// supertype.
TEST_F(CapSafetyTest, EphemeralDowngradedConstraintNoteNamesSupertype)
{
  const char* src =
    "class Pair\n"
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "primitive G\n"
    "  fun g[B: Y, Y]() => None\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read]() =>\n"
    "    G.g[(String ref, String ref),\n"
    "      Seen[T->Pair trn, (String ref, String ref)]]()";

  DO(test_expected_error_with_frame(src, "expr",
    "type argument is outside its constraint",
    "the supertype adapts ephemeral iso^/trn^ viewpoints as val->"));
  ASSERT_EQ((size_t)7, errors_get_first(opt.check.errors)->line);
}

// When a viewpoint with an ephemeral origin over a type parameter is assigned
// to that type parameter, the error notes the val-> adaptation of the
// subtype.
TEST_F(CapSafetyTest, EphemeralDowngradedArrowToTypeParamNoteNamesSubtype)
{
  const char* src =
    "class Pair\n"
    "type Seen[O: Pair #any, X: Any #any] is O^->X\n"
    "primitive Helper\n"
    "  fun bad[T: Pair #read, X: Any #any](f: Seen[T->Pair trn, X]) =>\n"
    "    let y: X = f";

  DO(test_expected_error_with_frame(src, "expr",
    "right side must be a subtype of left side",
    "the subtype can adapt ephemeral iso^/trn^ viewpoints as val->"));
  ASSERT_EQ((size_t)5, errors_get_first(opt.check.errors)->line);
}

// When both sides adapt an ephemeral origin as val->, the error has no note
// that one side does and the other doesn't. The subtype check between the
// two viewpoints is where that note would come from.
// `T` can be a tag, so code can't read a field with a tuple type through it. The
// error is about that, and not about an element of the tuple.
TEST_F(CapSafetyTest, TupleFieldThroughAnyCapabilityCantBeRead)
{
  const char* src =
    "class Pair[X: Any #any]\n"
    "  var f: (X, X)\n"
    "  new create(x: X, y: X) => f = (consume x, consume y)\n"
    "primitive Helper\n"
    "  fun ok[T: Pair[String ref] #any](p: T^) =>\n"
    "    let e = ((consume p).f)._1";

  const char* errs[] = {"can't read a field through T #any ^", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, TupleNonLastIsoBeforeConsumeCantMutate)
{
  const char* src =
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    ((x, (v = consume x))._1).n = 5";

  const char* errs[] = {
    "can't read a field through X iso!",
    "left side must be something that can be assigned to",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, TupleNonLastIsoBeforeConsumeCantCallRefMethodOrReadField)
{
  const char* mutate_src =
    "class X\n"
    "  var n: U64 = 0\n"
    "  fun ref bump() => n = n + 1\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    ((x, (v = consume x))._1).bump()";

  const char* mutate_errs[] = {
    "receiver type is not a subtype of target type",
    NULL
  };
  DO(test_expected_errors(mutate_src, "expr", mutate_errs));

  TearDown();
  SetUp();

  const char* read_src =
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f(): U64 =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    ((x, (v = consume x))._1).n";

  const char* read_errs[] = {
    "can't read a field through X iso!",
    NULL
  };
  DO(test_expected_errors(read_src, "expr", read_errs));
}

TEST_F(CapSafetyTest, TupleNonLastTrnBeforeConsumeCantMutate)
{
  const char* src =
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: X trn = recover trn X end\n"
    "    var v: (X val | None) = None\n"
    "    ((x, (v = consume x))._1).n = 5";

  const char* errs[] = {
    "left side is immutable",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, TupleNonLastFieldVarAndCompoundExpressionsAliased)
{
  const char* cases[] = {
    // Field swap in later element.
    "class X\n"
    "  var n: U64 = 0\n"
    "class C\n"
    "  var a: X iso = recover iso X end\n"
    "  var v: (X val | None) = None\n"
    "  fun ref f() =>\n"
    "    ((a, (v = (a = recover iso X end)))._1).n = 5",

    // `as` cast in non-last element.
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f(u: (X iso | None)) ? =>\n"
    "    var v: (X val | None) = None\n"
    "    ((u as X iso, (v = (consume u) as X val))._1).n = 5",

    // Tuple local holding non-ephemeral iso inside an outer tuple.
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let t: (X iso, U8) = (recover iso X end, 1)\n"
    "    var v: (X val | None) = None\n"
    "    ((t, (v = (consume t)._1))._1._1).n = 5",

    // Nested tuple literal where x is last in the inner tuple, but the inner
    // tuple is non-last in the outer tuple.
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    (((U8(1), x), (v = consume x))._1._2).n = 5",

    // Mixed ephemeral and non-ephemeral branches in a non-last element.
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    ((if cond then x else recover iso X end end, (v = consume x))._1).n = 5",

    // Middle element of a 3-tuple.
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    ((U8(1), x, (v = consume x))._2).n = 5",

    // Value tuple directly on TK_ASSIGN RHS.
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    let t = (x, (v = consume x))\n"
    "    t._1.n = 5",

    // Value tuple directly as an ordinary match case body.
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f() ? =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    ((match true\n"
    "    | true => (x, (v = consume x))\n"
    "    else error\n"
    "    end)._1).n = 5",

    // Value tuple inside a match guard.
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    var v: (X val | None) = None\n"
    "    match true\n"
    "    | true if (((x, (v = consume x))._1).n = 5) == 0 => None\n"
    "    end"
  };

  const char* errs[] = {
    "can't read a field through X iso!",
    "left side must be something that can be assigned to",
    NULL
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src, "expr", errs));
  }
}

TEST_F(CapSafetyTest, TupleCoercionKeepsNonLastElementsAliased)
{
  const char* lit_src =
    "primitive P\n"
    "  fun bad[A](f1: {ref(): A}, f2: {ref(): None}): ((U8, A), None) =>\n"
    "    ((1, f1()), (f2(); None))";

  const char* lit_errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(lit_src, "expr", lit_errs));

  TearDown();
  SetUp();

  const char* nested_arg_src =
    "primitive P\n"
    "  fun take[A](t: ((((U8 | U16), A), None) | String)) => None\n"
    "  fun bad[A](f1: {ref(): A}, f2: {ref(): None}) =>\n"
    "    take[A](((U8(1), f1()), (f2(); None)))";

  DO(test_expected_error_with_frame(nested_arg_src, "expr",
    "argument not assignable to parameter",
    "A #any ! is not a subtype of A #any"));

  TearDown();
  SetUp();

  const char* sibling_arg_src =
    "primitive P\n"
    "  fun take[A](t: ((A, (U8 | U16)) | String)) => None\n"
    "  fun bad[A](f1: {ref(): A}, f2: {ref(): None}) =>\n"
    "    take[A]((f1(), (f2(); U8(1))))";

  DO(test_expected_error_with_frame(sibling_arg_src, "expr",
    "argument not assignable to parameter",
    "A #any ! is not a subtype of A #any"));

  TearDown();
  SetUp();

  // Compile through "verify" to check that partial-application capture fields
  // keep the aliased element type when an earlier or later sibling widens.
  const char* partial_widen_src =
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive Helper\n"
    "  fun take_nested_first(t: ((((U8 | U16), X tag) | Bool), U8)) => None\n"
    "  fun take_sibling_later(t: ((X tag, (U8 | U16)) | Bool)) => None\n"
    "  fun take_nested_later(t: ((((X tag, (U8 | U16)) | Bool), U8))) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x1: X iso = recover iso X end\n"
    "    var v1: (X val | None) = None\n"
    "    let f1 = Helper~take_nested_first(((U8(1), x1), (v1 = consume x1; U8(0))))\n"
    "    f1()\n"
    "    let x2: X iso = recover iso X end\n"
    "    var v2: (X val | None) = None\n"
    "    let f2 = Helper~take_sibling_later((x2, (v2 = consume x2; U8(0))))\n"
    "    f2()\n"
    "    let x3: X iso = recover iso X end\n"
    "    var v3: (X val | None) = None\n"
    "    let f3 = Helper~take_nested_later(((x3, U8(1)), (v3 = consume x3; U8(0))))\n"
    "    f3()";

  DO(test_compile(partial_widen_src, "verify"));
}

TEST_F(CapSafetyTest, TupleGenericNonLastElementRequiresAliasedReturnType)
{
  const char* bad_pair_src =
    "primitive P\n"
    "  fun pair[A, B](f1: {ref(): A}, f2: {ref(): B}): (A, B) =>\n"
    "    (f1(), f2())";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(bad_pair_src, "expr", errs));

  TearDown();
  SetUp();

  const char* bad_triple_src =
    "primitive P\n"
    "  fun triple[A, B, C](f1: {ref(): A}, f2: {ref(): B}, f3: {ref(): C})\n"
    "    : (A!, B, C)\n"
    "  =>\n"
    "    (f1(), f2(), f3())";

  DO(test_expected_errors(bad_triple_src, "expr", errs));

  TearDown();
  SetUp();

  const char* ok_src =
    "primitive P\n"
    "  fun pair[A, B](f1: {ref(): A}, f2: {ref(): B}): (A!, B) =>\n"
    "    (f1(), f2())\n"
    "  fun triple[A, B, C](f1: {ref(): A}, f2: {ref(): B}, f3: {ref(): C})\n"
    "    : (A!, B!, C)\n"
    "  =>\n"
    "    (f1(), f2(), f3())";

  TEST_COMPILE(ok_src);
}

TEST_F(CapSafetyTest, TupleValidPatternsAndLastElementStillCompile)
{
  const char* src =
    "class X\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun ephemeral_elem() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    ((consume x, U8(1))._1).n = 5\n"
    "  fun ephemeral_trn_elem() =>\n"
    "    let x: X trn = recover trn X end\n"
    "    ((consume x, U8(1))._1).n = 5\n"
    "  fun non_last_trn_readable(): U64 =>\n"
    "    let x: X trn = recover trn X end\n"
    "    var v: (X val | None) = None\n"
    "    ((x, (v = consume x))._1).n\n"
    "  fun owning_tuple_binding() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    let t: (X iso, U8) = (consume x, 1)\n"
    "    t._1.n = 5\n"
    "  fun last_element_unaliased() =>\n"
    "    let x: X iso = recover iso X end\n"
    "    ((U8(1), x)._2).n = 5\n"
    "    let y: X trn = recover trn X end\n"
    "    ((U8(1), y)._2).n = 5\n"
    "  fun generic_last_element[A](f: {ref(): A}): (U8, A) =>\n"
    "    (U8(1), f())\n"
    "  fun return_auto_consumed(x: X iso): (X iso^, U8) =>\n"
    "    (x, 1)\n"
    "  fun destructuring_lhs() =>\n"
    "    var x: X iso = recover iso X end\n"
    "    var y: X iso = recover iso X end\n"
    "    (x, y) = (recover iso X end, recover iso X end)\n"
    "    x.n = 1\n"
    "    y.n = 2\n"
    "  fun match_pattern(t: (X iso, U8)) =>\n"
    "    match consume t\n"
    "    | (let a: X iso, let b: U8) => a.n = 5\n"
    "    end\n"
    "  fun as_tuple_cast_eph(u: ((X iso, U8) | None)): (X iso^, U8) ? =>\n"
    "    (consume u) as (X iso^, U8)\n"
    "  fun as_tuple_cast_non_eph(u: ((X iso, U8) | None)) ? =>\n"
    "    ((u as (X iso, U8))._1).n = 5\n"
    "  fun as_nested_tuple_cast_non_eph(u: (((X iso, U8), U8) | None)) ? =>\n"
    "    ((u as ((X iso, U8), U8))._1._1).n = 5\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.ephemeral_elem()\n"
    "    P.ephemeral_trn_elem()\n"
    "    P.non_last_trn_readable()\n"
    "    P.owning_tuple_binding()\n"
    "    P.last_element_unaliased()\n"
    "    P.generic_last_element[X iso]({(): X iso^ => recover iso X end})\n"
    "    P.return_auto_consumed(recover iso X end)\n"
    "    P.destructuring_lhs()\n"
    "    P.match_pattern((recover iso X end, 1))\n"
    "    try\n"
    "      P.as_tuple_cast_eph((recover iso X end, 1))?\n"
    "      P.as_tuple_cast_non_eph((recover iso X end, 1))?\n"
    "      P.as_nested_tuple_cast_non_eph(((recover iso X end, 1), 2))?\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(CapSafetyTest, SuggestsConsumeExactlyWhereItHelps)
{
  static const char* const values[] = {
    "C iso", "C trn", "C ref", "(C iso | C val)", "(C val | C iso)",
    "(C iso | None)", "(D iso | C iso)", "(C iso, U8)", "(C iso, C val)",
    "((C iso, U8) | None)", "Gives iso", "Gives ref", "W[C iso] iso", "C iso!",
    "A", "A!"};
  static const char* const targets[] = {
    "C iso", "C val", "T val", "(C iso | None)", "(C iso | D iso)",
    "(C iso, U8)", "(C iso, C iso)", "GivesEph ref", "W[C iso] ref",
    "W[C val] ref", "A"};
  static const char* const uses[] = {
    "let y: Target = $",
    "let y: (U8, Target) = (U8(1), $)",
    "let y: (Target, U8) = ($, U8(1))",
    "let y: Array[Target] = [$]",
    "let y: Target = recover $ end",
    "let y: Target = if P.yes() then $ else return end",
    "let y: Target = try P.part()?; $ else return then P.yes() end",
    "let y: Target = with d = Disposable do $ end",
    "let y: (U8, Target) = (U8(1), iftype A <: C iso then $ else return end)",
    "P.take[Target]($)",
    "match $ | let y: Target => None end",
    "match ($, U8(1)) | (let y: Target, let z: U8) => None end"};

  auto replace = [](std::string text, const char* from, const std::string& to)
  {
    for(size_t at = text.find(from); at != std::string::npos;
      at = text.find(from, at + to.size()))
      text.replace(at, strlen(from), to);

    return text;
  };

  // The errors of a program with a method for each case. The key is the
  // method's signature and the line that uses `operand`. The value is whether
  // the error suggests a consume.
  auto errors = [&](const char* operand)
  {
    std::string src =
      "trait T\n"
      "class C is T\n"
      "class D\n"
      "class Gives\n"
      "  fun box g(): C iso => C\n"
      "interface GivesEph\n"
      "  fun box g(): C iso^\n"
      "class W[Z]\n"
      "class Disposable\n"
      "  fun dispose() => None\n"
      "primitive P\n"
      "  fun yes(): Bool => true\n"
      "  fun part() ? => error\n"
      "  fun take[Z: Any #any](z: Z) => None\n";
    size_t i = 0;

    for(const char* target : targets)
      src += "type T" + std::to_string(i++) + "[A: T iso] is " + target + "\n";

    src += "class H[A: T iso]\n";
    i = 0;

    for(const char* use : uses)
    {
      for(size_t t = 0; t < (sizeof(targets) / sizeof(targets[0])); t++)
      {
        for(const char* value : values)
        {
          std::string body = replace(use, "Target",
            "T" + std::to_string(t) + "[A]");
          src += "  fun f" + std::to_string(i++) + "(x: " + value + ") =>\n"
            "    " + replace(body, "$", operand) + "\n"
            "    None\n";
        }
      }
    }

    TearDown();
    SetUp();
    add_module("builtin", default_builtin());
    add_module("prog", src.c_str());
    EXPECT_TRUE(limit_passes(&opt, "expr"));
    program = program_load(stringtab(opt.strtab, "prog"), &opt);
    std::map<std::string, bool> found;
    std::vector<size_t> starts(1, 0);

    for(size_t at = src.find('\n'); at != std::string::npos;
      at = src.find('\n', at + 1))
      starts.push_back(at + 1);

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      // The line before has the type of `x`.
      size_t before = starts[e->line - 2];
      std::string where = src.substr(before, starts[e->line] - 1 - before);
      bool& hint = found[replace(where, operand, "x")];

      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
        hint = hint || (strstr(f->msg, "Perhaps you meant to consume") != NULL);
    }

    return found;
  };

  std::map<std::string, bool> consumed = errors("(consume x)");
  std::map<std::string, bool> plain = errors("x");
  size_t suggested = 0;

  for(const auto& e : plain)
  {
    SCOPED_TRACE(e.first);
    EXPECT_EQ(consumed.count(e.first) == 0, e.second);
    suggested += e.second;
  }

  EXPECT_LT((size_t)50, suggested);
  EXPECT_LT((size_t)50, plain.size() - suggested);
}

TEST_F(CapSafetyTest, SuggestsConsumeOnlyForAValueThatCanBeConsumed)
{
  // `var` is what `$` stands for: a variable, a field or `this`. It's NULL if
  // the method has none of them that the value comes from.
  struct { const char* var; const char* method; } cases[] = {
    // The result of a call.
    {NULL, "fun f() => let y: C iso = P.give()"},

    // A field. Only an assignment to it can also consume it.
    {NULL, "fun ref f() => let y: C iso = held"},
    {NULL, "fun ref f() => let y: C iso = field"},
    {"other", "fun ref f() => field = P.keep($)"},
    {"field", "fun ref f() => field = P.keep($)"},
    {"field", "fun ref f() => (field, let n: U8) = (P.keep($), 1)"},
    {"field", "fun ref f() => (let n: U8, field) = (1, P.keep($))"},
    {"field", "fun ref f() => field = with d = Eats(P.keep($)) do C end"},
    {"field", "fun ref f() => P.holder($).other = C"},
    {"field", "fun ref f() => (field, P.holder($).other) = (C, C)"},
    {"a.field", "fun f(a: H, b: H) => a.field = P.keep($)"},
    {"b.field", "fun f(a: H, b: H) => a.field = P.keep($)"},
    {"a.sub.c", "fun f(a: H, b: H) => a.sub.c = P.keep($)"},
    {"b.sub.c", "fun f(a: H, b: H) => a.sub.c = P.keep($)"},
    {"x", "fun ref f(x: C iso) => field = $"},

    // A field of an object literal follows the same rule as other fields.
    {"a", "fun f() =>\n"
      "    object\n"
      "      let a: C iso = C\n"
      "      let b: C iso = $\n"
      "    end"},
    {"a", "fun f() =>\n"
      "    object\n"
      "      var a: C iso = C\n"
      "      let b: C iso = P.keep($)\n"
      "    end"},
    {"a", "fun f() =>\n"
      "    object\n"
      "      var a: C iso = C\n"
      "      let b: C iso = (a = P.keep($); C)\n"
      "    end"},

    // The value of a branch. A new `R` is a ref, but it can recover to an
    // iso or a val.
    {"x", "fun f(x: C iso) => let y: C iso = if P.yes() then $ else C end"},
    {"x", "fun f(x: C iso) =>\n"
      "    let y: C iso = if P.yes() then $ else P.give() end"},
    {"x", "fun f(x: C iso) =>\n"
      "    let y: C iso = if P.yes() then if P.yes() then $ else C end else C "
      "end"},
    {"x", "fun f(x: R iso) => let y: R iso = if P.yes() then $ else R end"},
    {"x", "fun f(x: C iso, n: U8) =>\n"
      "    let y: C iso = match n | 1 => $ else C end"},
    {"a", "fun f() =>\n"
      "    let y: C iso =\n"
      "      while true do let a: C iso = C; break $ else C end"},
    {"x", "fun f(x: C iso) => P.keep(try P.part()?; $ else C end)"},
    {"x", "fun f(x: R trn) => let y: R val = if P.yes() then $ else R end"},
    {"x", "fun f(x: R iso) => P.take_r(if P.yes() then $ else R end)"},
    {"x", "fun f(x: R iso) => [as R iso: if P.yes() then $ else R end]"},
    {"x", "fun f(x: R iso) =>\n"
      "    let y: (U8, R iso) = (U8(1), if P.yes() then $ else R end)"},
    {"x", "fun f[X: (C | D)](x: C iso) =>\n"
      "    let y: C iso = iftype X <: C then $ else C end"},
    {"x", "fun f[X: (C | D)](x: R iso) =>\n"
      "    let y: R iso =\n"
      "      if P.yes() then iftype X <: C then $ else R end else R end"},
    {"x", "fun f[X: (C | D)](x: C iso) =>\n"
      "    P.keep(iftype X <: C then $ else C end)"},
    {"x", "fun f[X: (C | D)](x: C iso) =>\n"
      "    @one(iftype X <: C then $ else C end)"},

    // The result of a method, a returned value and a default argument.
    {"this", "fun iso f(): H iso^ => $"},
    {"this", "fun ref f(): H iso^ => $"},
    {"this", "fun iso f(): H iso^ => try P.part()?; $ else H then None end"},
    {"this", "fun iso f(): H iso^ => if P.yes() then return $ end; H"},
    {"a", "fun f(x: C iso = (let a: C iso = C; $)) => None"},

    // A receiver.
    {"x", "fun f(x: C iso) => $.eat()"},
    {"x", "fun f(x: C iso) => $ + 1"},
    {"x", "fun f(x: (C iso | D iso)) => $.eat()"},
    {"x", "fun f(x: (C iso | D val)) => $.eat()"},
    {"x", "fun f[X: (C | D)](x: C iso) =>\n"
      "    (iftype X <: C then $ else C end).eat()"},

    // The operand of a literal, and a pattern with an eq.
    {"x", "fun f(x: (F64 iso | F64 val)) => 3 + $"},
    {"x", "fun f(x: E iso, z: E iso) => match z | $ => None end"},
    {"x", "fun f(x: E iso, z: E iso) =>\n"
      "    match (z, U8(1)) | ($, let n: U8) => None end"},
    {"x", "fun f[X: (C | D)](x: E iso, z: E iso) =>\n"
      "    match z | (iftype X <: C then $ else E end) => None end"},

    // A method chain gives its receiver.
    {"x", "fun f(x: C iso) => let y: C iso = $.>touch()"},
    {"x", "fun f(x: C iso) => $.>touch().>look().eat()"},
    {NULL, "fun ref f() => let y: C iso = field.>touch()"},

    // A partial application holds an alias of its receiver, unless that is
    // consumed, and uses an alias of its receiver and arguments.
    {"x", "fun f(x: C iso) => let g = $~eat()"},
    {"x", "fun f(x: C iso) => let g = $~look()"},
    {"x", "fun f(x: C iso) => let g = $~touch()"},
    {"x", "fun f(x: C trn) => let g = $~touch()"},
    {"x", "fun f(x: C iso!) => let g = $~look()"},
    {NULL, "fun ref f() => let g = field~look()"},
    {"x", "fun f(x: C iso) => let g = P~two($)"},
    {"x", "fun f(x: C iso) => let g = M2~take($)"},
    {"x", "fun f(x: (C iso | C val)) => let g = M2~take($)"},

    // Each member of the receiver has a different parameter type.
    {"x", "fun f(m: (M1 | M2), x: C iso) => m.take($)"},
    {"x", "fun f(m: (M1 | M2 | M3), x: C iso) => m.take($)"},
    {"x", "fun f(m: (N1 | N2), x: R iso) =>\n"
      "    m.take(if P.yes() then $ else R end)"},

    // `x` has a narrowed type.
    {"y", "fun f[X: Any val](x: X, y: C iso) =>\n"
      "    iftype X <: C val then let z: (C val, C iso) = (x, $) end"},
    {"x", "fun f[X: Any iso](x: X) =>\n"
      "    iftype X <: C iso then\n"
      "      let y: C iso = try P.part()?; $ else return then None end\n"
      "    end"},
    {"x", "fun f[X: Any iso](x: X) =>\n"
      "    P.keep(iftype X <: C iso then $ else return end)"},
    {"x", "fun f[X: Any iso](x: X) =>\n"
      "    P~keep(iftype X <: C iso then $ else return end)"},
    {"x", "fun f[X: Any trn](m: (M2 | M3), x: X) =>\n"
      "    m.take(iftype X <: C trn then $ else return end)"},

    // Code runs after `x`, which makes it an alias. The member that is
    // declared with a ! is an alias if `x` is consumed too.
    {"x", "fun f(x: (C iso | D iso!)) =>\n"
      "    let y: (C iso | D iso) =\n"
      "      try P.part()?; $ else return then None end"},
    {"x", "fun f(x: (C iso | D iso)) =>\n"
      "    let y: (C iso | D iso) =\n"
      "      try P.part()?; $ else return then None end"},
    {"x", "fun f[X: C iso, Y: D iso](x: (X | Y!)) =>\n"
      "    let y: (X | Y) = try P.part()?; $ else return then None end"},
    {"x", "fun f(x: (C iso | D iso!)) =>\n"
      "    match (try P.part()?; $ else return then None end)\n"
      "    | let c: C iso => None\n"
      "    | let d: D iso => None\n"
      "    end"},

    // The parameter's type depends on the iftype, so the partial application
    // stores the argument with that type.
    {"x", "fun f[X: Any val](x: C trn) =>\n"
      "    iftype X <: C val then G[(C val | X)]~take($) end"},
    {"x", "fun f[X: Any iso](x: X) =>\n"
      "    iftype X <: C iso then G[X]~take($) end"},

    // An FFI call and a bare method. The union that `@two` or
    // `@three` takes can't be consumed, so they get an alias of the argument.
    {"x", "fun f(x: C iso) => @one($)"},
    {"x", "fun f(x: C iso) => @two($)"},
    {"x", "fun f(x: D iso) => @three($)"},
    {"x", "fun f(x: C iso) => @one(if P.yes() then $ else C end)"},
    {"x", "fun f(x: Pointer[U8] iso) => P.bare($)"},

    // The receiver of `addressof` can't be ephemeral.
    {"x", "fun f(x: C iso) => @any(addressof $.nonsendable)"},

    {"x", "fun f(x: ((C iso | D iso), U8)) =>\n"
      "    match $ | let y: ((C iso, U8) | (D iso, U8)) => None end"},

    {"x", "fun f(x: (C iso | None)): C iso^ ? => $ as C iso^"},
    {"x", "fun f(x: (C iso | C val | None)): C iso^ ? => $ as C iso^"},
    {"x", "fun f(x: C iso, y: C iso = C) => let z: (C iso, C iso) = ($, C)"}};

  size_t suggested = 0;

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.method);

    auto compiles = [&](const char* operand, const char* pass)
    {
      std::string method(c.method);

      if(c.var != NULL)
        method.replace(method.find('$'), 1, operand);

      std::string src =
        "use @one[None](x: C iso)\n"
        "use @two[None](x: (C iso^ | D ref))\n"
        "use @three[None](x: (C iso^ | D iso))\n"
        "use @any[None](...)\n"
        "class iso C\n"
        "  new iso create() => None\n"
        "  fun iso eat(): None => None\n"
        "  fun box look(): None => None\n"
        "  fun ref touch(): None => None\n"
        "  fun ref nonsendable(r: R ref): None => None\n"
        "  fun iso add(n: U8): None => None\n"
        "class iso D\n"
        "  new iso create() => None\n"
        "  fun iso eat(): None => None\n"
        "class R\n"
        "  new ref create() => None\n"
        "class E\n"
        "  fun iso eq(that: E tag): Bool => true\n"
        "class Sub\n"
        "  var c: C iso = C\n"
        "class Eats\n"
        "  new create(c: C iso) => None\n"
        "  fun dispose() => None\n"
        "primitive P\n"
        "  fun yes(): Bool => true\n"
        "  fun part() ? => error\n"
        "  fun take_r(r: R iso): None => None\n"
        "  fun holder(c: C iso): H => H\n"
        "  fun @bare(p: Pointer[None] iso) => None\n"
        "  fun give(): C iso => C\n"
        "  fun keep(c: C iso): C iso^ => consume c\n"
        "  fun two(c: C iso, n: U8): None => None\n"
        "primitive G[X: Any #any]\n"
        "  fun take(x: X): None => None\n"
        "primitive M1\n"
        "  fun take(c: C ref): None => None\n"
        "primitive M2\n"
        "  fun take(c: C val): None => None\n"
        "primitive N1\n"
        "  fun take(r: R ref): None => None\n"
        "primitive N2\n"
        "  fun take(r: R val): None => None\n"
        "primitive M3\n"
        "  fun take(c: D iso): None => None\n"
        "class H\n"
        "  let held: C iso = C\n"
        "  var field: C iso = C\n"
        "  var other: C iso = C\n"
        "  embed sub: Sub = Sub\n"
        "  new iso create() => None\n"
        "  " + method + "\n";

      TearDown();
      SetUp();
      add_module("builtin", default_builtin());
      add_module("prog", src.c_str());
      EXPECT_TRUE(limit_passes(&opt, pass));
      program = program_load(stringtab(opt.strtab, "prog"), &opt);
      return program != NULL;
    };

    bool helps = (c.var != NULL) &&
      compiles((std::string("(consume ") + c.var + ")").c_str(), "verify");
    EXPECT_FALSE(compiles(c.var, "expr"));
    size_t hints = 0;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
        hints += strstr(f->msg, "Perhaps you meant to consume") != NULL;
    }

    EXPECT_EQ((size_t)(helps ? 1 : 0), hints);
    suggested += hints;
  }

  EXPECT_EQ((size_t)52, suggested);
}

TEST_F(CapSafetyTest, PartialApplicationSuggestsConsumeAtTheReceiver)
{
  const char* src =
    "class C\n"
    "  fun box look() => None\n"
    "primitive P\n"
    "  fun f(x: C iso) => let g = x~look()";

  const char* errs[] = {"receiver type is not a subtype of target type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  size_t hints = 0;

  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
    f = f->frame)
  {
    if(strstr(f->msg, "Perhaps you meant to consume") == NULL)
      continue;

    hints++;
    EXPECT_EQ((size_t)4, f->line);
    EXPECT_EQ((size_t)30, f->pos);
  }

  EXPECT_EQ((size_t)1, hints);
}

TEST_F(CapSafetyTest, MethodChainOnANarrowedVariable)
{
  // Each `x` has `look` only in the iftype.
  const char* src =
    "trait T\n"
    "  fun box look() => None\n"
    "primitive P\n"
    "  fun by_val[A: Any val](x: A) =>\n"
    "    iftype A <: T val then x.>look()~look() end\n"
    "  fun by_ref[A: Any ref](x: A) =>\n"
    "    iftype A <: T ref then x.>look()~look() end\n"
    "  fun by_box[A: Any box](x: A) =>\n"
    "    iftype A <: T box then x.>look()~look() end\n"
    "  fun by_read[A: Any #read](x: A) =>\n"
    "    iftype A <: T box then x.>look()~look() end\n"
    "  fun local[A: Any val](x: A) =>\n"
    "    let y = x\n"
    "    iftype A <: T val then y.>look()~look() end";

  TEST_COMPILE(src);
}
