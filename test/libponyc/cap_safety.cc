#include <gtest/gtest.h>
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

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

TEST_F(CapSafetyTest, NoSameIsoParamTwiceInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso): (String iso^, String iso^) =>\n"
    "    (x, x)\n";

  const char* errs[] = { "function body isn't the result type", NULL };
  const char* frame0[] = {
    "function return type: (String iso^, String iso^)",
    "function body type: (String iso, String iso)",
    "String iso is not a subtype of String iso^",
    "Perhaps you meant to consume this variable",
    "String iso is not a subtype of String iso^",
    "Perhaps you meant to consume this variable",
    "(String iso, String iso) is not a pairwise subtype of "
      "(String iso^, String iso^)",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(CapSafetyTest, NoSameTrnParamTwiceInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String trn): (String trn^, String trn^) =>\n"
    "    (x, x)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoSameIsoLetTwiceInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso): (String iso^, String iso^) =>\n"
    "    let y: String iso = consume x\n"
    "    (y, y)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoSameIsoVarTwiceInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso): (String iso^, String iso^) =>\n"
    "    var y: String iso = consume x\n"
    "    (y, y)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoSameTypeParamTwiceInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun dup[A](x: A): (A^, A^) =>\n"
    "    (x, x)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoIsoParamInResultTupleAndConsumed)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso): (String iso^, String iso^) =>\n"
    "    (x, consume x)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoIsoVarInResultTupleAndAssigned)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso): (String iso^, String iso^) =>\n"
    "    var y: String iso = consume x\n"
    "    (y, y = recover String end)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoIsoVarInResultTupleAndAssignedInTuple)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso, z: String iso):\n"
    "    (String iso^, (String iso^, String iso^))\n"
    "  =>\n"
    "    var y: String iso = consume x\n"
    "    var w: String iso = consume z\n"
    "    (y, (y, w) = (recover String end, recover String end))\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoSameIsoParamTwiceInNestedResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso):\n"
    "    ((String iso^, None), (String iso^, None))\n"
    "  =>\n"
    "    ((x, None), (x, None))\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoSameIsoParamTwiceInResultTupleThroughIf)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso, c: Bool): (String iso^, String iso^) =>\n"
    "    (if c then x else recover String end end, x)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoSameIsoParamTwiceInResultTupleInIf)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso, c: Bool): (String iso^, String iso^) =>\n"
    "    if c then\n"
    "      (x, x)\n"
    "    else\n"
    "      (recover String end, recover String end)\n"
    "    end\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, DistinctIsoParamsInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun two(x: String iso, y: String iso): (String iso^, String iso^) =>\n"
    "    (x, y)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, IsoParamInResultTupleWithOtherElement)
{
  const char* src =
    "primitive P\n"
    "  fun one(x: String iso): (String iso^, None) =>\n"
    "    (x, None)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, IsoParamInResultTupleAndReceiver)
{
  const char* src =
    "class C\n"
    "  fun size(): USize => 0\n"
    "primitive P\n"
    "  fun before(x: C iso): (C iso^, USize) =>\n"
    "    (x, x.size())\n"
    "  fun after(x: C iso): (USize, C iso^) =>\n"
    "    (x.size(), x)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, IsoParamInSeparateResultTuples)
{
  const char* src =
    "primitive P\n"
    "  fun swap(x: String iso, y: String iso, c: Bool):\n"
    "    (String iso^, String iso^)\n"
    "  =>\n"
    "    if c then (x, y) else (y, x) end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, SameRefAndValParamTwiceInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun refs(x: String ref): (String ref, String ref) =>\n"
    "    (x, x)\n"
    "  fun vals(x: String val): (String val, String val) =>\n"
    "    (x, x)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, SameUniqueParamTwiceAsAliasesInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun isos(x: String iso): (String tag, String tag) =>\n"
    "    (x, x)\n"
    "  fun trns(x: String trn): (String box, String box) =>\n"
    "    (x, x)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, IsoParamAliasedAndConsumedInResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: String iso): (String tag, String iso^) =>\n"
    "    (x, consume x)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoSameIsoParamThreeTimesInNestedResultTuple)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso): (String iso^, (String iso^, String iso^)) =>\n"
    "    (x, (x, x))\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, NoSameIsoParamTwiceInResultTupleThroughRecover)
{
  const char* src =
    "primitive P\n"
    "  fun dup(x: String iso): (String iso^, String iso^) =>\n"
    "    (x, recover x end)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSafetyTest, IsoParamInResultTupleAndAssignedFrom)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: String iso): (String iso^, String tag) =>\n"
    "    var z: String tag = recover String end\n"
    "    (x, z = x)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, IsoParamInResultTupleAndReturnedEarly)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: String iso, c: Bool):\n"
    "    ((String iso^, String iso^) | String iso^)\n"
    "  =>\n"
    "    (if c then return x else recover String end end, x)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, IsoParamInBranchesOfOneResultTupleElement)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: String iso, c: Bool): (String iso^, None) =>\n"
    "    (if c then x else x end, None)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, IsoParamInSeparateNestedResultTuples)
{
  const char* src =
    "primitive P\n"
    "  fun swap(x: String iso, y: String iso, c: Bool):\n"
    "    ((String iso^, String iso^), None)\n"
    "  =>\n"
    "    (if c then (x, y) else (y, x) end, None)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSafetyTest, NoIsoParamInResultTupleAndConsumedIntoCall)
{
  const char* src =
    "actor Sink\n"
    "  be sink(s: String iso) => None\n"
    "primitive P\n"
    "  fun dup(x: String iso, s: Sink): (String iso^, None) =>\n"
    "    (x, s.sink(consume x))\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}
