#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include "util.h"

#include <string.h>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

static const char* const read_error = "can't read the field";
static const char* const embed_error = "can only be used to read one of its "
  "own fields";
static const char* const receiver_error =
  "receiver type is not a subtype of target type";
static const char* const this_note = "'this' is a tag except as the receiver";
static const char* const pointer_note = "field of 'this' reads as Pointer[A] tag";


class FinalThisTest : public PassTest
{
protected:
  // Whether a note on the reported error at `index` contains `text`.
  bool has_note(size_t index, const char* text)
  {
    errormsg_t* e = errors_get_first(opt.check.errors);

    for(size_t i = 0; (e != NULL) && (i < index); i++)
      e = e->next;

    if(e == NULL)
      return false;

    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    {
      if(strstr(f->msg, text) != NULL)
        return true;
    }

    return false;
  }
};


TEST_F(FinalThisTest, ReadsPrimitiveFields)
{
  const char* src =
    "primitive P\n"
    "class C\n"
    "  let _i: I32 = 0\n"
    "  var _b: Bool = false\n"
    "  let _n: None = None\n"
    "  let _p: P = P\n"
    "  let _t: P tag = P\n"
    "  fun _final() =>\n"
    "    let i: I32 = _i\n"
    "    let b: Bool = this._b\n"
    "    let n: None = _n\n"
    "    let p: P val = _p\n"
    "    let t: P tag = (this)._t";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, UsesAPointerFieldThroughTagMethods)
{
  const char* src =
    "class C\n"
    "  let _p: Pointer[U8] ref = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    let p: Pointer[U8] tag = _p\n"
    "    if p.is_null() then None end";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, APointerFieldReadIsNotABox)
{
  const char* src =
    "class C\n"
    "  let _p: Pointer[U8] ref = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    let p: Pointer[U8] box = _p";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(FinalThisTest, PassesAPointerFieldToFfi)
{
  const char* src =
    "use @tag_param[None](p: Pointer[U8] tag)\n"
    "use @void_param[None](p: Pointer[None] ref)\n"
    "class C\n"
    "  let _p: Pointer[U8] ref = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    @tag_param(_p)\n"
    "    @void_param(_p)";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, CantPassAPointerFieldToABoxFfiParameter)
{
  const char* src =
    "use @box_param[None](p: Pointer[U8] box)\n"
    "class C\n"
    "  let _p: Pointer[U8] ref = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    @box_param(_p)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(FinalThisTest, ReadsThroughEmbedFields)
{
  const char* src =
    "class Inner\n"
    "  let fd: I32 = 0\n"
    "  embed deeper: Deeper = Deeper\n"
    "class Deeper\n"
    "  let x: U8 = 0\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let a = _e.fd\n"
    "    let b = this._e.fd\n"
    "    let c = (_e).fd\n"
    "    let d = (this._e).fd\n"
    "    let e = ((this))._e.deeper.x";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReadsThroughAGenericEmbedField)
{
  const char* src =
    "class Box1[A]\n"
    "  var x: (A | None) = None\n"
    "  let p: Pointer[A] = Pointer[A]\n"
    "class C\n"
    "  embed _e: Box1[U8] = Box1[U8]\n"
    "  fun _final() =>\n"
    "    let p: Pointer[U8] tag = _e.p";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReadsAPrimitiveThroughATypeAlias)
{
  const char* src =
    "type Fd is I32\n"
    "type Raw is Pointer[U8]\n"
    "class C\n"
    "  let _fd: Fd = 0\n"
    "  let _raw: Raw = Raw\n"
    "  fun _final() =>\n"
    "    let fd: I32 = _fd\n"
    "    let raw: Pointer[U8] tag = _raw";

  TEST_COMPILE(src);
}

// A value of `(U64 | U64 box)` is a primitive too.
TEST_F(FinalThisTest, ReadsAUnionOfOnePrimitive)
{
  const char* src =
    "class Foo\n"
    "  let _x: (U64 | U64 box) = 1\n"
    "  new create() => None\n"
    "  fun _final() =>\n"
    "    let a: U64 box = _x\n"
    "    let b = {()(_x): U64 box => _x}\n";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReadsAUnionOfOnePrimitiveWithTwoCapabilities)
{
  // Neither capability covers the other, so the union keeps both of them.
  for(const char* type : {"(P ref | P val)", "(P val | P ref)", "Both",
    "(P ref | (P val | P ref))", "(G[P] ref | G[Same] val)",
    "(box->P | P val | P ref)"})
  {
    std::string src = std::string("primitive P\n"
      "type Same is P\n"
      "primitive G[A: Any val]\n"
      "type Both is (P ref | P val)\n"
      "class C\n"
      "  let _p: ") + type + "\n"
      "  new create(p: " + type + ") => _p = p\n"
      "  fun _final() =>\n"
      "    let p = _p";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(FinalThisTest, CantReadAUnionOfPrimitivesWithTwoCapabilities)
{
  for(const char* type : {"(P ref | Q val)", "(P ref | P val | Q val)",
    "(G[P] ref | G[Q] val)", "(P ref | A)"})
  {
    std::string src = std::string("primitive P\n"
      "primitive Q\n"
      "primitive G[A: Any val]\n"
      "class C[A: P]\n"
      "  let _p: ") + type + "\n"
      "  new create(p: " + type + ") => _p = p\n"
      "  fun _final() =>\n"
      "    let p = _p";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), read_error);
    ASSERT_TRUE(has_note(0,
      "only allowed here if its members are all the same primitive"));
  }
}

TEST_F(FinalThisTest, ReadsAPrimitiveThroughAViewpoint)
{
  const char* src =
    "primitive P\n"
    "class C[T: Con #read]\n"
    "  let _p: T->P box\n"
    "  new create(p: P) => _p = p\n"
    "  fun _final() =>\n"
    "    let p: this->T->P box = _p";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, AppliesDigestofToAnAllowedField)
{
  const char* src =
    "class C\n"
    "  let _i: I32 = 0\n"
    "  fun _final() =>\n"
    "    let d = digestof _i";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, AddressofAVarPointerFieldPointsToATag)
{
  const char* src =
    "use @take[None](pp: Pointer[Pointer[U8] tag])\n"
    "class C\n"
    "  var _p: Pointer[U8] = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    @take(addressof _p)";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReadsAnAllowedFieldInRecover)
{
  const char* src =
    "class Inner\n"
    "  let fd: I32 = 0\n"
    "class C\n"
    "  let _p: Pointer[U8] ref = Pointer[U8]\n"
    "  let _i: I32 = 0\n"
    "  embed _e: Inner val = Inner\n"
    "  fun _final() =>\n"
    "    let p = recover tag _p end\n"
    "    let i = recover val this._i end\n"
    "    let fd = recover val _e.fd end";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, RecoverRejectsANonSendableEmbedStep)
{
  const char* src =
    "class Inner\n"
    "  let fd: I32 = 0\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let fd = recover val _e.fd end";

  TEST_ERRORS_1(src, "can't access non-sendable field of non-sendable object");
}


TEST_F(FinalThisTest, CantReadAClassField)
{
  const char* src =
    "class C\n"
    "  let _s: String = \"\"\n"
    "  fun _final() =>\n"
    "    let s = _s";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAUnionOfPrimitives)
{
  const char* src =
    "class C\n"
    "  let _u: (I32 | None) = None\n"
    "  fun _final() =>\n"
    "    let u = _u";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAnIntersectionField)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "primitive P is (T1 & T2)\n"
    "class C\n"
    "  let _x: (T1 val & T2 val) = P\n"
    "  fun _final() =>\n"
    "    let x = _x";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadATupleField)
{
  const char* src =
    "class C\n"
    "  let _t: (I32, I32) = (0, 0)\n"
    "  fun _final() =>\n"
    "    let t = _t";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadATypeParameterField)
{
  const char* src =
    "class C[A: I32]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun _final() =>\n"
    "    let a = _a";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAnIftypeNarrowedTypeParameterField)
{
  const char* src =
    "class C[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun _final() =>\n"
    "    iftype A <: I32 then let a = _a end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadANullablePointerField)
{
  const char* src =
    "struct S\n"
    "class C\n"
    "  let _p: NullablePointer[S] = NullablePointer[S].none()\n"
    "  fun _final() =>\n"
    "    let p = _p";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAnActorField)
{
  const char* src =
    "actor A\n"
    "class C\n"
    "  let _a: A = A\n"
    "  fun _final() =>\n"
    "    let a = _a";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadATraitField)
{
  const char* src =
    "trait T\n"
    "class C\n"
    "  let _t: T\n"
    "  new create(t: T) => _t = t\n"
    "  fun _final() =>\n"
    "    let t = _t";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadABareLambdaField)
{
  const char* src =
    "class C\n"
    "  let _f: @{(): None} = @{() => None}\n"
    "  fun _final() =>\n"
    "    let f = _f";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAnAliasOfAUnion)
{
  const char* src =
    "type Maybe is (I32 | None)\n"
    "class C\n"
    "  let _m: Maybe = None\n"
    "  fun _final() =>\n"
    "    let m = _m";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAClassFieldThroughAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "  let s: String = \"\"\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let s = _e.s";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadThroughAnIsoEmbedField)
{
  const char* src =
    "class Inner\n"
    "  let fd: I32 = 0\n"
    "class C\n"
    "  embed _e: Inner iso = Inner\n"
    "  fun _final() =>\n"
    "    let fd = _e.fd";

  TEST_ERRORS_1(src, "can't read a field through");
}

TEST_F(FinalThisTest, CantReadThroughANonEmbedField)
{
  const char* src =
    "class Inner\n"
    "  let fd: I32 = 0\n"
    "class C\n"
    "  let _i: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let fd = _i.fd";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantCallAConstructorOnADisallowedField)
{
  const char* src =
    "class C\n"
    "  let _s: String = \"\"\n"
    "  fun _final() =>\n"
    "    _s.create()";

  TEST_ERRORS_1(src, read_error);
}


TEST_F(FinalThisTest, CantUseAnEmbedFieldAsAValue)
{
  const char* src =
    "class Inner\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let e = _e";

  TEST_ERRORS_1(src, embed_error);
}

TEST_F(FinalThisTest, CantCallAMethodOnAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "  fun tag t() => None\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    _e.t()";

  TEST_ERRORS_1(src, embed_error);
}

TEST_F(FinalThisTest, CantCompareAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let same = _e is _e";

  TEST_ERRORS_2(src, embed_error, embed_error);
}

TEST_F(FinalThisTest, CantPassANestedEmbedField)
{
  const char* src =
    "class Deeper\n"
    "class Inner\n"
    "  embed d: Deeper = Deeper\n"
    "primitive Use\n"
    "  fun apply(d: Deeper box) => None\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    Use(_e.d)";

  TEST_ERRORS_1(src, embed_error);
}


TEST_F(FinalThisTest, CantWriteAPrimitiveField)
{
  const char* src =
    "class C\n"
    "  var _i: I32 = 0\n"
    "  fun _final() =>\n"
    "    _i = 1";

  TEST_ERRORS_1(src, "cannot write to a field in a box function");
}

TEST_F(FinalThisTest, CantWriteAPointerField)
{
  const char* src =
    "class C\n"
    "  var _p: Pointer[U8] = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    _p = Pointer[U8]";

  TEST_ERRORS_1(src, "cannot write to a field in a box function");
}

TEST_F(FinalThisTest, CantWriteAFieldInATuple)
{
  const char* src =
    "class C\n"
    "  var _s: String = \"\"\n"
    "  var _i: I32 = 0\n"
    "  fun _final() =>\n"
    "    (_s, _i) = (\"x\", 1)";

  TEST_ERRORS_1(src, "left side is immutable");
}

TEST_F(FinalThisTest, CantWriteThroughAMethodResult)
{
  // The read of _g is not the target of the assignment, so it is checked.
  const char* src =
    "class G\n"
    "  var x: I32 = 0\n"
    "  fun make(): G ref^ => G\n"
    "class C\n"
    "  let _g: G = G\n"
    "  fun _final() =>\n"
    "    _g.make().x = 5";

  TEST_ERRORS_2(src, read_error,
    "left side must be something that can be assigned to");
}

TEST_F(FinalThisTest, CantConsumeAField)
{
  const char* src =
    "class C\n"
    "  var _i: I32 = 0\n"
    "  fun _final() =>\n"
    "    let i = consume _i";

  TEST_ERRORS_1(src, "consuming a field is only allowed if it is reassigned");
}


TEST_F(FinalThisTest, CallsTagMethodsAndUsesThisAsATag)
{
  const char* src =
    "use @take[None](...)\n"
    "primitive Use\n"
    "  fun apply(c: C tag) => None\n"
    "class C\n"
    "  new create() => None\n"
    "  fun tag t() => None\n"
    "  fun @bare() => None\n"
    "  fun _final() =>\n"
    "    t()\n"
    "    this.t()\n"
    "    (this).t()\n"
    "    C.bare()\n"
    "    let c = C.create()\n"
    "    let d = digestof this\n"
    "    let same = this is this\n"
    "    Use(this)\n"
    "    let me: C tag = this\n"
    "    @take(addressof this.t)";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, CantCallABoxMethod)
{
  const char* src =
    "class C\n"
    "  fun box b() => None\n"
    "  fun _final() =>\n"
    "    b()";

  TEST_ERRORS_1(src, receiver_error);
}

TEST_F(FinalThisTest, CantTakeTheAddressOfABoxMethod)
{
  const char* src =
    "use @take[None](...)\n"
    "class C\n"
    "  fun box b() => None\n"
    "  fun _final() =>\n"
    "    @take(addressof this.b)";

  TEST_ERRORS_1(src, receiver_error);
}

TEST_F(FinalThisTest, CantPassThisAsABox)
{
  const char* src =
    "primitive Use\n"
    "  fun apply(c: C box) => None\n"
    "class C\n"
    "  fun _final() =>\n"
    "    Use(this)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(FinalThisTest, CantBindThisAsABox)
{
  const char* src =
    "class C\n"
    "  fun _final() =>\n"
    "    let me: C box = this";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(FinalThisTest, CapturesAnAllowedFieldTheWayItReadsIt)
{
  const char* src =
    "class Inner\n"
    "  let fd: I32 = 0\n"
    "class C\n"
    "  let _p: Pointer[U8] = Pointer[U8]\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let a = {(): Bool => _p.is_null()}\n"
    "    let b = {()(fd = _e.fd): I32 => fd}\n"
    "    let c = {()(self = this): C tag => self}";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, CantCaptureADisallowedField)
{
  const char* src =
    "class C\n"
    "  let _s: String = \"\"\n"
    "  fun _final() =>\n"
    "    let f = {(): String => _s}";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantCaptureAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "  let fd: I32 = 0\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let f = {(): I32 => _e.fd}";

  TEST_ERRORS_1(src, "can't capture the embed field");
}

TEST_F(FinalThisTest, AppliesToAnObjectLiteralsFinal)
{
  const char* src =
    "class C\n"
    "  fun apply(s: String) =>\n"
    "    object\n"
    "      let _s: String = s\n"
    "      fun _final() => let t = _s\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, AppliesToALambdaNamedFinal)
{
  const char* src =
    "class C\n"
    "  fun apply(s: String) =>\n"
    "    {_final()(s) => let t = s}";

  TEST_ERRORS_1(src, read_error);
}


TEST_F(FinalThisTest, ThisIsATagInATraitsFinal)
{
  const char* src =
    "trait T\n"
    "  fun box b() => None\n"
    "  fun _final() =>\n"
    "    b()";

  TEST_ERRORS_1(src, receiver_error);
}

TEST_F(FinalThisTest, ThisIsABoxInAnActorsFinal)
{
  const char* src =
    "actor A\n"
    "  let _s: String = \"\"\n"
    "  embed _a: Array[U8] = Array[U8]\n"
    "  fun box b() => None\n"
    "  fun _final() =>\n"
    "    let s = _s\n"
    "    let a = _a\n"
    "    b()";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ThisIsAValInAPrimitivesFinal)
{
  const char* src =
    "primitive P\n"
    "  fun b() => None\n"
    "  fun _final() =>\n"
    "    let me: P val = this\n"
    "    b()";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, AppliesToAnIftypeSpecialisedFinal)
{
  const char* src =
    "class C[A: Any val]\n"
    "  let _s: String = \"\"\n"
    "  fun _final() iftype A <: U8 => let s = _s\n"
    "  fun _final() => None";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, OtherMethodsAreUnchanged)
{
  const char* src =
    "class C\n"
    "  let _s: String = \"\"\n"
    "  embed _a: Array[U8] = Array[U8]\n"
    "  fun box b(): String => _s\n"
    "  fun box c(): this->Array[U8] => _a";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReadsAPrimitiveFieldThroughAnEmbedVal)
{
  const char* src =
    "primitive P\n"
    "class Inner\n"
    "  let p: P box = P\n"
    "class C\n"
    "  embed _e: Inner val = Inner\n"
    "  fun _final() =>\n"
    "    let p: P val = _e.p";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReadsAGenericEmbedFieldThatIsAPrimitive)
{
  const char* src =
    "class Holder[A: Any val]\n"
    "  let x: A\n"
    "  new create(x': A) => x = x'\n"
    "class C\n"
    "  embed _e: Holder[U8] = Holder[U8](0)\n"
    "  fun _final() =>\n"
    "    let x: U8 = _e.x";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, CantReadAGenericEmbedFieldThatIsAClass)
{
  const char* src =
    "class Holder[A: Any val]\n"
    "  let x: A\n"
    "  new create(x': A) => x = x'\n"
    "class C\n"
    "  embed _e: Holder[String] = Holder[String](\"\")\n"
    "  fun _final() =>\n"
    "    let x = _e.x";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAnInterfaceField)
{
  const char* src =
    "interface I\n"
    "class C\n"
    "  let _i: I\n"
    "  new create(i: I) => _i = i\n"
    "  fun _final() =>\n"
    "    let i = _i";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantApplyDigestofToADisallowedField)
{
  const char* src =
    "class C\n"
    "  let _s: String = \"\"\n"
    "  fun _final() =>\n"
    "    let d = digestof _s";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantApplyDigestofToAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let d = digestof _e";

  TEST_ERRORS_1(src, embed_error);
}

TEST_F(FinalThisTest, CantApplyDigestofToAnExpressionThatReadsADisallowedField)
{
  const char* src =
    "class C\n"
    "  let _x: U32 = 0\n"
    "  let _s: String = \"\"\n"
    "  fun _final() =>\n"
    "    let d1 = digestof (_s)\n"
    "    let d2 = digestof (_x, _s)\n"
    "    let d3 = digestof (if _x == 0 then _s else \"a\" end)";

  const char* errs[] = {read_error, read_error, read_error, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(FinalThisTest, CantApplyDigestofToAnExpressionThatReadsAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "class C\n"
    "  let _x: U32 = 0\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let d1 = digestof (_e)\n"
    "    let d2 = digestof (_e, _x)\n"
    "    let d3 = digestof (_x; _e)";

  const char* errs[] = {embed_error, embed_error, embed_error, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(FinalThisTest, CanApplyDigestofToAnExpressionOnAnAllowedField)
{
  const char* src =
    "class C\n"
    "  let _x: U32 = 0\n"
    "  fun _final() =>\n"
    "    let d1 = digestof (if true then _x else _x end)\n"
    "    let d2 = digestof (_x, _x)\n"
    "    let d3 = digestof (this, _x)";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, CantTakeTheAddressOfADisallowedField)
{
  const char* src =
    "use @take[None](...)\n"
    "class C\n"
    "  var _s: String = \"\"\n"
    "  fun _final() =>\n"
    "    @take(addressof _s)";

  TEST_ERRORS_2(src, read_error, "can only take the address of");
}

TEST_F(FinalThisTest, CantWriteThroughAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "  var fd: I32 = 0\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    _e.fd = 1";

  TEST_ERRORS_1(src, "cannot write to a field in a box function");
}

TEST_F(FinalThisTest, CantConsumeThroughAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "  var fd: I32 = 0\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let fd = consume _e.fd";

  TEST_ERRORS_1(src, "consuming a field is only allowed if it is reassigned");
}

TEST_F(FinalThisTest, CallsBareAndConstructorMethodsOnThis)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun @bare() => None\n"
    "  fun _final() =>\n"
    "    this.bare()\n"
    "    let c: C = this.create()";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, CantPartiallyApplyABoxMethod)
{
  const char* src =
    "class C\n"
    "  fun box b() => None\n"
    "  fun _final() =>\n"
    "    let f = this~b()";

  TEST_ERRORS_1(src, receiver_error);
}

TEST_F(FinalThisTest, CantChainABoxMethod)
{
  const char* src =
    "class C\n"
    "  fun box b() => None\n"
    "  fun _final() =>\n"
    "    this.>b()";

  TEST_ERRORS_1(src, receiver_error);
}

TEST_F(FinalThisTest, CantMatchThisAsABox)
{
  const char* src =
    "class C\n"
    "  fun _final() =>\n"
    "    match this\n"
    "    | let c: C box => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(FinalThisTest, CantCaptureThisAsABox)
{
  const char* src =
    "class C\n"
    "  fun _final() =>\n"
    "    let f = {()(self: C box = this) => None}";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(FinalThisTest, CapturesAPointerFieldAsATag)
{
  const char* src =
    "class C\n"
    "  let _p: Pointer[U8] = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    let f = {(): Pointer[U8] box => _p}";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(FinalThisTest, CantExplicitlyCaptureADisallowedField)
{
  const char* src =
    "class C\n"
    "  let _s: String = \"\"\n"
    "  fun _final() =>\n"
    "    let f = {()(_s) => None}";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, ALambdaNamedFinalReadsItsCaptures)
{
  const char* src =
    "use @close[I32](fd: I32)\n"
    "use @free_ctx[None](p: Pointer[U8] tag)\n"
    "class C\n"
    "  fun apply(fd: I32, p: Pointer[U8]) =>\n"
    "    {_final()(fd, p) => @close(fd); @free_ctx(p)}";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ALambdaNamedFinalReadsAPointerCaptureAsATag)
{
  const char* src =
    "use @free_box[None](p: Pointer[U8] box)\n"
    "class C\n"
    "  fun apply(p: Pointer[U8]) =>\n"
    "    {_final()(p) => @free_box(p)}";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(FinalThisTest, AnObjectLiteralActorOrPrimitiveFinalIsUnchanged)
{
  const char* src =
    "class C\n"
    "  fun apply(s: String) =>\n"
    "    object\n"
    "      let _s: String = s\n"
    "      be go() => None\n"
    "      fun _final() => let t = _s\n"
    "    end\n"
    "    object\n"
    "      fun b() => None\n"
    "      fun _final() => b()\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReadsAnAllowedFieldInAnIftypeSpecialisedFinal)
{
  const char* src =
    "class C[A: Any val]\n"
    "  let _i: I32 = 0\n"
    "  fun _final() iftype A <: U8 => let i: I32 = _i\n"
    "  fun _final() => None";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, RecoverDoesntLiftAParenthesisedThis)
{
  const char* src =
    "class C\n"
    "  fun box f(): C val => recover val (this) end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(FinalThisTest, RecoverDoesntCallThroughAParenthesisedThis)
{
  // Inside recover, a non-sendable receiver can't return a non-sendable
  // alias; parentheses around `this` don't change that.
  const char* src =
    "class C\n"
    "  embed _a: Array[U8] = Array[U8]\n"
    "  fun ref get(): Array[U8] ref => _a\n"
    "  fun ref leak(): Array[U8] iso^ => recover (this).get() end\n"
    "  fun ref chain(): C iso^ => recover iso (this).>get() end";

  const char* error =
    "can't call method on non-sendable object inside of a recover expression";
  TEST_ERRORS_2(src, error, error);
}

TEST_F(FinalThisTest, NotesWhyThisIsATag)
{
  const char* src =
    "primitive Use\n"
    "  fun apply(c: C box) => None\n"
    "class C\n"
    "  fun box b() => None\n"
    "  fun _final() =>\n"
    "    b()\n"
    "    Use(this)\n"
    "    let me: C box = this";

  const char* errs[] = {receiver_error,
    "argument not assignable to parameter",
    "right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
  ASSERT_TRUE(has_note(0, this_note));
  ASSERT_TRUE(has_note(1, this_note));
  ASSERT_TRUE(has_note(2, this_note));
}

TEST_F(FinalThisTest, NotesNothingForATagThatIsntThis)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun box b() => None\n"
    "  fun _final() =>\n"
    "    let other: C tag = C\n"
    "    other.b()";

  TEST_ERRORS_1(src, receiver_error);
  ASSERT_FALSE(has_note(0, this_note));
}

TEST_F(FinalThisTest, NotesWhyAPointerFieldIsATag)
{
  const char* src =
    "use @box_param[None](p: Pointer[U8] box)\n"
    "class C\n"
    "  let _p: Pointer[U8] ref = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    @box_param(_p)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  ASSERT_TRUE(has_note(0, pointer_note));
}

TEST_F(FinalThisTest, NotesWhyThisIsATagAtAnFfiCall)
{
  const char* src =
    "use @box_param[None](p: C box)\n"
    "class C\n"
    "  fun _final() =>\n"
    "    @box_param(this)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  ASSERT_TRUE(has_note(0, this_note));
}

TEST_F(FinalThisTest, NotesWhyAPointerFieldIsATagInAnAssignment)
{
  const char* src =
    "class C\n"
    "  let _p: Pointer[U8] = Pointer[U8]\n"
    "  fun _final() =>\n"
    "    let p: Pointer[U8] box = _p";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
  ASSERT_TRUE(has_note(0, pointer_note));
}

TEST_F(FinalThisTest, NotesNothingOutsideAFinal)
{
  const char* src =
    "primitive Use\n"
    "  fun apply(c: C ref) => None\n"
    "class C\n"
    "  fun box f() =>\n"
    "    Use(this)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  ASSERT_FALSE(has_note(0, this_note));
}

TEST_F(FinalThisTest, ReadsAnAllowedFieldInAnObjectLiteralsFinal)
{
  const char* src =
    "use @box_param[None](p: Pointer[U8] box)\n"
    "class C\n"
    "  fun apply(fd: I32, p: Pointer[U8]) =>\n"
    "    object\n"
    "      let _fd: I32 = fd\n"
    "      let _p: Pointer[U8] = p\n"
    "      fun _final() =>\n"
    "        let x: I32 = _fd\n"
    "        @box_param(_p)\n"
    "    end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(FinalThisTest, UsesThisAsATagInATraitsFinal)
{
  const char* src =
    "trait T\n"
    "  fun _final() =>\n"
    "    let d = digestof this\n"
    "    let same = this is this\n"
    "    let me: T tag = this";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, LiteralBodiesInAFinalAreUnrestricted)
{
  const char* src =
    "class Data\n"
    "  let n: U8 = 0\n"
    "  fun box get(): U8 => n\n"
    "class C\n"
    "  fun _final() =>\n"
    "    let f = {()(d: Data = Data): U8 => d.get()}\n"
    "    let o = object\n"
    "      let _d: Data = Data\n"
    "      fun box get(): this->Data => _d\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, AddressofAVarFieldThroughAnEmbedField)
{
  const char* src =
    "use @take_pp[None](pp: Pointer[Pointer[U8] tag])\n"
    "use @take_ip[None](ip: Pointer[I32])\n"
    "class Inner\n"
    "  var p: Pointer[U8] = Pointer[U8]\n"
    "  var i: I32 = 0\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  var _i: I32 = 0\n"
    "  fun _final() =>\n"
    "    @take_pp(addressof _e.p)\n"
    "    @take_ip(addressof _e.i)\n"
    "    @take_ip(addressof _i)";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, PartiallyAppliesATagMethod)
{
  const char* src =
    "class C\n"
    "  fun tag t() => None\n"
    "  fun _final() =>\n"
    "    let f = this~t()";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReadsAGenericPointerFieldAsATag)
{
  const char* src =
    "class C[A]\n"
    "  let _p: Pointer[A] = Pointer[A]\n"
    "  fun _final() =>\n"
    "    let p: Pointer[A] box = _p";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(FinalThisTest, ReadsThroughAliasChainsAndAliasedEmbeds)
{
  const char* src =
    "type Fd is I32\n"
    "type Handle is Fd\n"
    "class Inner\n"
    "  let h: Handle = 0\n"
    "type InnerAlias is Inner\n"
    "class C\n"
    "  embed _e: InnerAlias = Inner\n"
    "  fun _final() =>\n"
    "    let h: I32 = _e.h";

  TEST_COMPILE(src);
}

TEST_F(FinalThisTest, ReportsAnUnknownMemberAfterAnEmbedField)
{
  const char* src =
    "class Inner\n"
    "  let fd: I32 = 0\n"
    "class C\n"
    "  embed _e: Inner = Inner\n"
    "  fun _final() =>\n"
    "    let x = _e.nope";

  TEST_ERRORS_1(src, "couldn't find 'nope' in 'Inner'");
}

TEST_F(FinalThisTest, CantReadACapturedBareLambdaField)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let g = f\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadACapturedBareLambdaFieldInValObjectLiteral)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object val\n"
    "      fun _final() =>\n"
    "        let g = f\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadACapturedBareLambdaFieldThroughThis)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun use_f() => let _ = f\n"
    "      fun _final() =>\n"
    "        let g = this.f\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadACapturedCustomNamedBareLambdaField)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{foo() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        f.foo()\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadACapturedGenericBareLambdaField)
{
  const char* src =
    "class G[A]\n"
    "  fun m() =>\n"
    "    let f = @{(a: A) => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let g = f\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantCallACapturedBareLambdaField)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        f()\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantConstructACapturedBareLambdaField)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let g = f.create()\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantApplyDigestofToACapturedBareLambdaField)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let d = digestof f\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantPartiallyApplyACapturedBareLambdaField)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let p = f~apply()\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantCompareACapturedBareLambdaFieldWithIs)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let b = f is f\n"
    "    end";

  TEST_ERRORS_2(src, read_error, read_error);
}

TEST_F(FinalThisTest, CantRecoverACapturedBareLambdaField)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let g = recover val f end\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantTakeMethodAddressOnACapturedBareLambdaField)
{
  const char* src =
    "use @take[None](p: @{(): None})\n"
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        @take(addressof f.apply)\n"
    "    end";

  TEST_ERRORS_2(src, read_error, "can only take the address of");
}

TEST_F(FinalThisTest, CantReadAnImplicitlyCapturedBareLambdaInLambdaFinal)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = {_final() => let g = f}";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAnExplicitlyCapturedBareLambdaInLambdaFinal)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = {_final()(f) => let g = f}";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadAnExplicitValueBareLambdaInLambdaFinal)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let o = {_final()(g = @{() => None}) => let h = g}";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadACapturedPrimitiveBareMethodPartialAppField)
{
  const char* src =
    "primitive P\n"
    "  fun @m() => None\n"
    "class C\n"
    "  fun m() =>\n"
    "    let f = P~m()\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let g = f\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadACapturedClassBareMethodPartialAppField)
{
  const char* src =
    "class K\n"
    "  fun @m() => None\n"
    "class C\n"
    "  fun m() =>\n"
    "    let k = K\n"
    "    let f = k~m()\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let g = f\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantImplicitlyCaptureABareLambdaFieldInNestedLambda)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun use_f() => let _ = f\n"
    "      fun _final() =>\n"
    "        let inner = {() => let g = f}\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantExplicitlyCaptureABareLambdaFieldInNestedLambda)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let inner = {()(f) => None}\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantImplicitlyCaptureABareLambdaFieldInNestedObject)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun use_f() => let _ = f\n"
    "      fun _final() =>\n"
    "        let inner = object\n"
    "          fun run() => let g = f\n"
    "        end\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantExplicitlyCaptureABareLambdaFieldFromLambdaFinal)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = {_final()(f) => let inner = {()(f) => None}}";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadABareLambdaFieldInNestedObjectFieldInit)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun use_f() => let _ = f\n"
    "      fun _final() =>\n"
    "        let inner = object\n"
    "          let _g: @{(): None} = f\n"
    "        end\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantReadABareLambdaFieldInNestedLambdaCaptureValue)
{
  const char* src =
    "class C\n"
    "  fun m() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      fun use_f() => let _ = f\n"
    "      fun _final() =>\n"
    "        let inner = {()(g = f) => None}\n"
    "    end";

  TEST_ERRORS_1(src, read_error);
}

TEST_F(FinalThisTest, CantTakeAddressOfACapturedVarBareLambdaField)
{
  const char* src =
    "use @take[None](...)\n"
    "class C\n"
    "  fun m() =>\n"
    "    var f = @{() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        @take(addressof f)\n"
    "    end";

  TEST_ERRORS_2(src, read_error, "can only take the address of");
}

TEST_F(FinalThisTest, AllowsNonBareAnonymousPrimitivesAndActorBareCaptures)
{
  const char* src =
    "use @take[None](p: @{(): None})\n"
    "class C\n"
    "  fun @m() => None\n"
    "  fun _final() =>\n"
    "    let g = @{() => None}\n"
    "    g()\n"
    "    @take(addressof this.m)\n"
    "  fun f1() =>\n"
    "    let p = object fun m() => None end\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let g = p\n"
    "        let inner = {() => let h = p}\n"
    "    end\n"
    "  fun f2() =>\n"
    "    let f = {() => None}\n"
    "    let o = object\n"
    "      fun _final() =>\n"
    "        let g = f\n"
    "        let inner = {()(f) => None}\n"
    "    end\n"
    "  fun f3() =>\n"
    "    let f = @{() => None}\n"
    "    let o = object\n"
    "      be go() => None\n"
    "      fun _final() =>\n"
    "        let g = f\n"
    "    end";

  TEST_COMPILE(src);
}
