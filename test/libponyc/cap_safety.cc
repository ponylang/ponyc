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

  TEST_COMPILE(src);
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
    "class IMixTrnBox\n"
    "  var f: (I1 trn & I2 box) = recover trn Impl end\n"
    "class IMixIsoTag\n"
    "  var f: (I1 iso & I2 tag) = recover iso Impl end\n"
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
    "  fun ok_mix_trn_box_iso(b: IMixTrnBox iso): (I1 val & I2 tag) =>\n"
    "    b.f = recover iso Impl end\n"
    "  fun ok_mix_trn_box_trn(b: IMixTrnBox trn): (I1 val & I2 box) =>\n"
    "    b.f = recover iso Impl end\n"
    "  fun ok_mix_iso_tag_iso(b: IMixIsoTag iso): (I1 iso^ & I2 tag) =>\n"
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
    "  fun ok_match_read[A: Any #read](b: BoxOpt[A] iso): (String val | None) =>\n"
    "    match (b.f = None)\n"
    "    | let s: String val => s\n"
    "    else None\n"
    "    end\n"
    "  fun ok_match_any_val[A: Any #any](b: BoxOpt[A] iso): (String val | None) =>\n"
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
    "    match_val[String ref](consume br)\n"
    "    let bv: BoxOpt[String val] iso =\n"
    "      recover iso BoxOpt[String val](\"ok\") end\n"
    "    match_val[String val](consume bv)\n"
    "    let bt: BoxOpt[String ref] trn =\n"
    "      recover trn BoxOpt[String ref](String) end\n"
    "    read_trn[String ref](consume bt)\n"
    "  fun match_val[A: Any #any](b: BoxOpt[A] iso): (String val | None) =>\n"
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
    "class HTrnRef[A: Any trn, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HIsoRef[A: Any iso, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadRef[A: Any #read, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HTrnRead[A: Any trn, B: Any #read]\n"
    "  var f: (A->B | None) = None\n"
    "class HEphReadIso[A: Any #read, B: Any iso]\n"
    "  var f: (A^->B | None) = None\n"
    "class C\n"
    "  fun bad_trn_ref_iso[A: Any trn, B: Any ref](h: HTrnRef[A, B] iso)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_trn_ref_trn[A: Any trn, B: Any ref](h: HTrnRef[A, B] trn)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_iso_ref_dup[A: Any iso, B: Any ref](h: HIsoRef[A, B] iso)\n"
    "    : ((A->B | None), (A->B | None))\n"
    "  =>\n"
    "    let x = (h.f = None)\n"
    "    (x, x)\n"
    "  fun bad_read_ref_iso[A: Any #read, B: Any ref](h: HReadRef[A, B] iso)\n"
    "    : (iso->(A->B^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_read_ref_trn[A: Any #read, B: Any ref](h: HReadRef[A, B] trn)\n"
    "    : (trn->(A->B^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_trn_read_iso[A: Any trn, B: Any #read](h: HTrnRead[A, B] iso)\n"
    "    : (iso->(A->B^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_trn_read_trn[A: Any trn, B: Any #read](h: HTrnRead[A, B] trn)\n"
    "    : (trn->(A->B^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_eph_read_iso_iso[A: Any #read, B: Any iso]\n"
    "    (h: HEphReadIso[A, B] iso): (A^->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun bad_eph_read_iso_trn[A: Any #read, B: Any iso]\n"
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
    "class HTrnRef[A: Any trn, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadIso[A: Any #read, B: Any iso]\n"
    "  var f: (A->B | None) = None\n"
    "class HIsoSend[A: Any iso, B: Any #send]\n"
    "  var f: (A->B | None) = None\n"
    "class HIsoRef[A: Any iso, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadRef[A: Any #read, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HTrnRead[A: Any trn, B: Any #read]\n"
    "  var f: (A->B | None) = None\n"
    "class HAnyRef[A: Any #any, B: Any ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HValAny[A: Any val, B: Any #any]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadShare[A: Any #read, B: Any #share]\n"
    "  var f: (A->B | None) = None\n"
    "class HMultiIso[A: Any #read, B: Any ref, D: Any iso]\n"
    "  var f: (A->(B->D) | None) = None\n"
    "class HMultiRef[A: Any iso, B: Any ref, D: Any ref]\n"
    "  var f: (A->(B->D) | None) = None\n"
    "type AliasArrow[B: Any ref, D: Any iso] is B->D\n"
    "class HAliasArrow[A: Any #read, B: Any ref, D: Any iso]\n"
    "  var f: (A->AliasArrow[B, D] | None) = None\n"
    "type LeftAlias[A: Any #read] is A\n"
    "class HLeftAliasIso[A: Any #read, B: Any iso]\n"
    "  var f: (LeftAlias[A]->B | None) = None\n"
    "class HCapLeftIso[B: Any iso]\n"
    "  var f: (iso->B | None) = None\n"
    "class HEphReadIso[A: Any #read, B: Any iso]\n"
    "  var f: (A^->B | None) = None\n"
    "class HReadNomIso[A: Any #read]\n"
    "  var f: (A->String iso | None) = None\n"
    "class HGenArrow[A, B]\n"
    "  var f: (A->B | None) = None\n"
    "class BoxOpt[A]\n"
    "  var f: (A | None) = None\n"
    "class C\n"
    "  fun ok_trn_ref_iso[A: Any trn, B: Any ref](h: HTrnRef[A, B] iso)\n"
    "    : (Any val | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_trn_ref_trn[A: Any trn, B: Any ref](h: HTrnRef[A, B] trn)\n"
    "    : (Any val | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_iso_leaf_iso[A: Any #read, B: Any iso](h: HReadIso[A, B] iso)\n"
    "    : (A->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_iso_leaf_trn[A: Any #read, B: Any iso](h: HReadIso[A, B] trn)\n"
    "    : (A->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_iso_send_leaf_iso[A: Any iso, B: Any #send](h: HIsoSend[A, B] iso)\n"
    "    : (B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_iso_send_leaf_trn[A: Any iso, B: Any #send](h: HIsoSend[A, B] trn)\n"
    "    : (B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_iso_ref_iso[A: Any iso, B: Any ref](h: HIsoRef[A, B] iso)\n"
    "    : (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_iso_ref_trn[A: Any iso, B: Any ref](h: HIsoRef[A, B] trn)\n"
    "    : (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_ref_iso[A: Any #read, B: Any ref](h: HReadRef[A, B] iso)\n"
    "    : (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_ref_trn[A: Any #read, B: Any ref](h: HReadRef[A, B] trn)\n"
    "    : (Any box | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_trn_read_iso[A: Any trn, B: Any #read](h: HTrnRead[A, B] iso)\n"
    "    : (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_trn_read_trn[A: Any trn, B: Any #read](h: HTrnRead[A, B] trn)\n"
    "    : (Any box | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_any_ref_iso[A: Any #any, B: Any ref](h: HAnyRef[A, B] iso) =>\n"
    "    h.f = None\n"
    "  fun ok_any_ref_trn[A: Any #any, B: Any ref](h: HAnyRef[A, B] trn) =>\n"
    "    h.f = None\n"
    "  fun ok_val_any_iso[A: Any val, B: Any #any](h: HValAny[A, B] iso)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_val_any_trn[A: Any val, B: Any #any](h: HValAny[A, B] trn)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_share_iso[A: Any #read, B: Any #share](h: HReadShare[A, B] iso)\n"
    "    : (A->B | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_multi_iso[A: Any #read, B: Any ref, D: Any iso]\n"
    "    (h: HMultiIso[A, B, D] iso): (A->(B->D^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_multi_ref[A: Any iso, B: Any ref, D: Any ref]\n"
    "    (h: HMultiRef[A, B, D] iso): (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_alias_arrow[A: Any #read, B: Any ref, D: Any iso]\n"
    "    (h: HAliasArrow[A, B, D] iso): (A->(B->D^) | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_left_alias_iso[A: Any #read, B: Any iso]\n"
    "    (h: HLeftAliasIso[A, B] iso): (A->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_cap_left_iso[B: Any iso](h: HCapLeftIso[B] iso): (B^ | None) =>\n"
    "    h.f = None\n"
    "  fun box ok_this_left_iso[B: Any iso](h: BoxOpt[this->B] iso)\n"
    "    : (this->B^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_eph_read_iso_iso[A: Any #read, B: Any iso]\n"
    "    (h: HEphReadIso[A, B] iso): (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_eph_read_iso_trn[A: Any #read, B: Any iso]\n"
    "    (h: HEphReadIso[A, B] trn): (Any tag | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_read_nom_iso[A: Any #read](h: HReadNomIso[A] iso)\n"
    "    : (A->String iso^ | None)\n"
    "  =>\n"
    "    h.f = None\n"
    "  fun ok_nom_left_iso[B: Any iso](h: HGenArrow[String iso, B] iso)\n"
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
    "  fun bad_ref[A: String ref](p: Pair[A] iso)\n"
    "    : (String iso^, Pair[A] iso^)\n"
    "  =>\n"
    "    recover iso\n"
    "      let p': Pair[A] iso = consume p\n"
    "      (p'.a, consume p')\n"
    "    end\n"
    "  fun bad_trn[A: String trn](p: Pair[A] iso)\n"
    "    : (String iso^, Pair[A] iso^)\n"
    "  =>\n"
    "    recover iso\n"
    "      let p': Pair[A] iso = consume p\n"
    "      (p'.a, consume p')\n"
    "    end\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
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
    "class HReadRef[A: Any #read, B: String ref]\n"
    "  var f: (A->B | None) = None\n"
    "class HReadNom[A: Any #read]\n"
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
    "  fun ok_bare_arrow[A: Any #read, B: String ref](): (String val | None) =>\n"
    "    recover\n"
    "      let h: HReadRef[A, B] trn = HReadRef[A, B]\n"
    "      h.f = None\n"
    "    end\n"
    "  fun ok_bare_nom_arrow[A: Any #read](): (String val | None) =>\n"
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
    "    b.f = take_opt_tag(consume tag b.f)\n";

  TEST_COMPILE(src);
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
    "right side type: Item box^",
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
