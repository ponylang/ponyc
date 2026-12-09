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
// #read: lower(trn, #read) = trn^, but #read includes box and
// cap_safetomove(trn, box, WRITE) = false.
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

// #alias: lower(trn, #alias) = trn^, but #alias includes ref and box.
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

// #any (default): lower(trn, #any) = iso^, but #any includes ref and box.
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
