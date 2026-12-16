#include <gtest/gtest.h>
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
    "Item ref is not a subtype of Item iso",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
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

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  const char* frame0[] = {
    "receiver type: tag->Foo ref",
    "target type: Foo ref",
    "tag->Foo ref is not a subtype of Foo ref",
    "you are trying to change state in a box function",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, ReceiverErrorThroughTypeParameterViewpoint)
{
  const char* src =
    "interface Show\n"
    "  fun box show(): None\n"
    "class Foo\n"
    "  fun foo[Y, Z: Show #read](y: Y->Z) => y.show()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = { "receiver type is not a subtype of target type", NULL };
  // Z is #read, so the check is made once for each capability Z can have.
  const char* frame0[] = {
    "receiver type: Y #any->Z #read",
    "target type: Z box",
    "Y #any->Z ref is not a subtype of Z box",
    "Y #any->Z val is not a subtype of Z box",
    "Y #any->Z box is not a subtype of Z box",
    "is not a pairwise subtype of",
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

TEST_F(CapSafetyTest, PrimitiveBoxMethodAliasesThisArrowTypeParam)
{
  // A primitive is never ref, so `this->A` here is val->A or box->A, and both
  // keep their capability when aliased.
  const char* src =
    "primitive P\n"
    "  fun box ret_ok[A: Any #any](x: this->A): this->A =>\n"
    "    let y: this->A = x\n"
    "    y";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, ClassBoxMethodAliasingThisArrowTypeParamRejected)
{
  // A class's `this` can be ref, and ref->A can be iso, whose alias is not iso.
  const char* src =
    "class C\n"
    "  fun box ret_ok[A: Any #any](x: this->A): this->A =>\n"
    "    let y: this->A = x\n"
    "    y";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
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
  // An object literal with no fields is a primitive, and it takes the type
  // parameters of the method it is written in. A's constraint holds C's
  // `this`, which can be ref, so a.v can be Foo ref.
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

TEST_F(CapSafetyTest, CapturelessLambdaKeepsRefForIftypeNarrowing)
{
  // The narrowing of A holds C's `this`, which can be ref, so a.get() can be
  // Foo ref inside the lambda.
  const char* src =
    "class Foo\n"
    "interface Getter[T]\n"
    "  fun ref get(): T\n"
    "interface val Conv[A]\n"
    "  fun box apply(a: A): this->Foo trn\n"
    "class C\n"
    "  fun box m[A: Any ref](g: A) =>\n"
    "    iftype A <: Getter[this->Foo ref] ref then\n"
    "      let k: Conv[A] = {box(a) => a.get()}\n"
    "    end";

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
    "function body type: C[T #read] box->T #read",
    "T box is not a subtype of T ref: when the type argument is ref, box is "
      "not a subcap of ref",
    "is not a pairwise subtype of (T ref, T val, T box)",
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
    "String ref^ is not a subtype of String val: ref^ is not a subcap of val",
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
    "this would be possible if the subcap were more ephemeral",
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
    "this would be possible if the subcap were more ephemeral",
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
    "this would be possible if the subcap were more ephemeral",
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
    "  fun bad[A: Any trn, B: String trn](i: Boxed trn, x: A->B) =>\n"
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
    "  fun bad[A: Any ref, B: String trn](i: Boxed trn, x: A->B) =>\n"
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
    "  fun ok[A: Any ref, B: String trn](i: Boxed trn, x: A->B) =>\n"
    "    i.f = consume x\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, WriteConsumedTrnArrowToTrnBoxField)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun ok[A: Any trn, B: String trn](i: Boxed trn, x: A->B) =>\n"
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
    "right side type: Item box^",
    "left side type: Boxed trn",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));

  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ("right side type: Item box^", err->frame->msg);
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
    "  fun bad[A: Any trn, B: String ref](i: Boxed trn, x: A->B) =>\n"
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
    "  fun bad[A: Any trn, B: Any trn, X: String trn](\n"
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
    "  fun ok[A: Any trn, B: Any trn, X: String trn](\n"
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
    "  fun bad[A: Any trn, B: Any trn, X: String trn](\n"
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
    "  fun bad[A: Any trn, B: String trn](s: A^->B) => None\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, NoEphemeralNestedTrnArrowParam)
{
  const char* src =
    "class Boxed\n"
    "  var f: String box = \"\"\n"
    "class C\n"
    "  fun bad[A: Any trn, B: Any trn, X: String trn](\n"
    "    i: Boxed trn, x: A->B^->X)\n"
    "  =>\n"
    "    i.f = x\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, NoEphemeralIsoArrowParam)
{
  const char* src =
    "class C\n"
    "  fun dup[A: Any iso, X: String iso](\n"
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
    "  fun dup[A: Any iso, B: Any iso, X: String iso](\n"
    "    x: A->B^->X): (String iso^, String iso^)\n"
    "  =>\n"
    "    (x, x)\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, NoEphemeralSendArrowParam)
{
  const char* src =
    "class C\n"
    "  fun bad[A: Any #send, X: String iso](x: A^->X) => None\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, NoEphemeralAnyArrowParam)
{
  const char* src =
    "class C\n"
    "  fun bad[A, X: String iso](x: A^->X) => None\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, NoEphemeralNestedSendArrowParam)
{
  const char* src =
    "class C\n"
    "  fun bad[A: Any iso, B: Any #send, X: String iso](\n"
    "    x: A->B^->X)\n"
    "  =>\n"
    "    None\n";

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
    "class Boxed[A: Any trn, B: String trn]\n"
    "  var f: (A^->B | None) = None\n";

  const char* errs[] = { "Invalid type for field of assignment", NULL };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, EphemeralIsoArrowToBoxParamAllowed)
{
  const char* src =
    "class C\n"
    "  fun ok[A: Any iso, B: String box](x: A^->B) => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, RefArrowToAnyEphemeralParamAllowed)
{
  const char* src =
    "class C\n"
    "  fun ok[T: Any #any](x: ref->T^) => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, PrimitiveThisArrowToAnyEphemeralParamAllowed)
{
  const char* src =
    "primitive P\n"
    "  fun box take[T: Any #any](x: this->T^) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.take[String iso](recover String end)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, NoEphemeralOuterArrowOverSendParam)
{
  const char* src =
    "class C\n"
    "  fun bad[A: Any iso, B: Any #send, X: String iso](x: A^->B->X) => None\n";

  const char* errs[] = { "illegal type for parameter", NULL };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverShareParamAllowed)
{
  const char* src =
    "class C\n"
    "  fun ok[A: Any iso, B: Any #share, X: String iso](x: A^->B->X) => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, EphemeralOuterArrowOverValSendParamAllowed)
{
  const char* src =
    "class C\n"
    "  fun ok[A: Any iso, D: Any #send, X: String iso](\n"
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
    "  fun ok[A: Any trn, B: String trn](i: Boxed trn, x: A->B) =>\n"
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
    "class Boxed[A: Any trn, B: String ref]\n"
    "  var f: A->B\n"
    "  new create(f': A->B) => f = consume f'\n"
    "  fun ref get(): A->B => f\n"
    "class C\n"
    "  fun bad[A: Any trn, B: String ref](i: Boxed[A, B] trn) =>\n"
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
    "  fun ok[A: Any trn, B: String trn](x: A->B): Boxed trn^ =>\n"
    "    let i: Boxed trn = Boxed(consume x)\n"
    "    consume i\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoAutoRecoverMethodRefTrnArrowOnIso)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"
    "class Boxed[A: Any trn, B: String trn]\n"
    "  var f: String ref = recover ref String end\n"
    "  fun ref store(s: A->B) => f = consume s\n"
    "class C\n"
    "  fun bad[A: Any trn, B: String trn](i: Boxed[A, B] iso) =>\n"
    "    @foo(addressof i.store)\n";

  const char* errs[] = {
    "receiver type is not a subtype of target type", NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(CapSafetyTest, AutoRecoverMethodRefTrnArrowOnTrn)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"
    "class Boxed[A: Any trn, B: String trn]\n"
    "  var f: String box = \"\"\n"
    "  fun ref store(s: A->B) => f = consume s\n"
    "class C\n"
    "  fun ok[A: Any trn, B: String trn](i: Boxed[A, B] trn) =>\n"
    "    @foo(addressof i.store)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, AutoRecoverMethodRefTrnRefArrowOnTrn)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"
    "class Boxed[A: Any trn, B: String ref]\n"
    "  var f: String box = \"\"\n"
    "  fun ref store(s: A->B) => f = s\n"
    "class C\n"
    "  fun ok[A: Any trn, B: String ref](i: Boxed[A, B] trn) =>\n"
    "    @foo(addressof i.store)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSafetyTest, AutoRecoverMethodRefTrnParamOnTrn)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"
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
    "use @foo[None](fn: Pointer[None] tag)\n"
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
    "use @foo[None](fn: Pointer[None] tag)\n"
    "class Boxed[A: Any trn, B: String ref]\n"
    "  var f: A->B\n"
    "  new create(f': A->B) => f = consume f'\n"
    "  fun ref get(): A->B => f\n"
    "class C\n"
    "  fun bad[A: Any trn, B: String ref](i: Boxed[A, B] trn) =>\n"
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
