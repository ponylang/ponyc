#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#include <platform.h>

#include <type/alias.h>
#include <type/cap.h>
#include <type/guard.h>
#include <type/reify.h>
#include <type/safeto.h>
#include <type/sanitise.h>
#include <type/subtype.h>
#include <type/typealias.h>
#include <type/typeparam.h>
#include <type/viewpoint.h>
#include <codegen/genname.h>

#include "util.h"


// Tests of the recorded capability changes on a type: a type parameter's
// capability is where it starts (its constraint's capability, or the
// capability an `iftype` narrows it to), followed by each change made to the
// value. Reification applies the same changes to the type argument, so type
// checking and reification give the same capability.

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class CapSeriesTest : public PassTest
{
protected:
  // `src` has the error `error` and no other, or compiles if that's NULL.
  void error_or_compile(const std::string& src, const char* error)
  {
    if(error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), error);
    }
  }

  void ephemeral_narrowings_valid(const char* prelude,
    const char* const* fns);
  void ephemeral_error_frames(const char* src, const char* err,
    const char** eph_frames, const char** no_eph_frames);

  // The lower bound of `typeparamref` as ponyc prints it, or "none".
  std::string lower_bound(ast_t* typeparamref)
  {
    ast_t* lower = typeparam_lower(typeparamref, &opt);

    if(lower == NULL)
      return "none";

    std::string printed = ast_print_type(lower, opt.strtab);
    ast_free_unattached(lower);
    return printed;
  }
};


static const char* const class_a =
  "class A\n"
  "  var n: U64 = 0\n"
  "  new iso create() => None\n"
  "  fun ref set(v: U64) => n = v\n"
  "  fun box get(): U64 => n\n"
  "  fun val val_get(): U64 => n\n";

static ast_t* chain_one(ast_t* type, token_id fun_cap, bool keep_unique,
  ast_t* pos, pass_opt_t* opt)
{
  return chain_type(type, &fun_cap, 1, {keep_unique, true, true}, pos, opt);
}


// Generic code with a capability change type-checks, whatever capability the
// change gives relative to the constraint.

TEST_F(CapSeriesTest, ConsumeValOnIsoConstraint)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A iso](x: T): A val => consume val x";

  TEST_COMPILE(src.c_str());
}

TEST_F(CapSeriesTest, ConsumeTagOnAliasedIsoConstraint)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A iso](x: T!): A tag => consume tag x";

  TEST_COMPILE(src.c_str());
}

TEST_F(CapSeriesTest, ConsumeBoxOnAliasedTrnConstraint)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A trn](x: T!): A box => consume box x";

  TEST_COMPILE(src.c_str());
}

TEST_F(CapSeriesTest, ConsumeTagOutsideReadSet)
{
  const char* src =
    "primitive P\n"
    "  fun f[T: Any #read](x: T): Any tag => consume tag x";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, RecoverValOnIsoConstraint)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A iso](x: T): A val => recover val consume x end";

  TEST_COMPILE(src.c_str());
}

TEST_F(CapSeriesTest, RecoverIsoOnRefConstraint)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A ref](mk: {(): T^} val): A iso => recover iso mk() end";

  TEST_COMPILE(src.c_str());
}

TEST_F(CapSeriesTest, RecoverTagOnRefConstraint)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A ref](x: T): A tag =>\n"
    "    let y: A tag = recover tag x end\n"
    "    y";

  TEST_COMPILE(src.c_str());
}

TEST_F(CapSeriesTest, ChainOnIsoConstraint)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A iso](x: T): A val =>\n"
    "    let y: A val = (consume val x).>val_get()\n"
    "    y";

  TEST_COMPILE(src.c_str());
}


// A changed capability on a value of a type parameter's type is kept, so
// these programs, which mutate a val or hold two live isos
// (ponylang/ponyc#7016), are rejected.

TEST_F(CapSeriesTest, ConsumeValThenMatchAsRefRejected)
{
  std::string src = std::string(class_a) +
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun sneak[T: A iso](x: T) =>\n"
    "    let y = consume val x\n"
    "    let v1 = y\n"
    "    let v2 = y\n"
    "    match consume v1\n"
    "    | let r1: A val =>\n"
    "      match consume v2\n"
    "      | let r2: A ref => r2.set(42)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
}

TEST_F(CapSeriesTest, OuterRefInRecoverMatchedAsRefRejected)
{
  std::string src = std::string(class_a) +
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun sneak[T: A ref](x: T): (A val | None) =>\n"
    "    recover val\n"
    "      match x\n"
    "      | let r: A ref => r\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
}

TEST_F(CapSeriesTest, IftypeKeepsConsumeTag)
{
  std::string src = std::string(class_a) +
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun sneak[T: A #send](x: T) =>\n"
    "    let y = consume tag x\n"
    "    iftype T <: A iso then\n"
    "      let i: A iso = consume y\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
}

TEST_F(CapSeriesTest, IftypeKeepsRecoverWithoutCap)
{
  std::string src = std::string(class_a) +
    "primitive Mk\n"
    "  fun make[T: A #read](): T^ ? =>\n"
    "    iftype T <: A ref then A else error end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun sneak[T: A #read]() ? =>\n"
    "    let v = recover Mk.make[T]()? end\n"
    "    iftype T <: A ref then\n"
    "      let r: A ref = v\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
}


// Comparing two references to the same type parameter.

TEST_F(CapSeriesTest, ConvertedNotSubtypeOfUnconverted)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A #send](x: T): T =>\n"
    "    consume tag x";

  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(CapSeriesTest, SameSeriesIsSubtype)
{
  std::string src = std::string(class_a) +
    "primitive P\n"
    "  fun f[T: A iso](x: T): A val =>\n"
    "    let y = consume val x\n"
    "    let z = y\n"
    "    z";

  TEST_COMPILE(src.c_str());
}


// A view keeps the ephemerality it was made with: `T!` with `T: A iso` is a
// `tag`, so its fields can't be read.
TEST_F(CapSeriesTest, ViewOfAliasedIsoStaysUnreadable)
{
  const char* src =
    "class A\n"
    "  var x: U64 = 0\n"
    "class C[T: A iso]\n"
    "  var f: T!\n"
    "  new create(f': T) => f = consume f'\n"
    "  fun ref peek(): U64 => f.x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "can't read a field through T iso !");
}

// `this->T` in a `box` method, with `T: A ref`, is `A box`.
TEST_F(CapSeriesTest, BoxViewOfRefTypeParamIsBox)
{
  const char* src =
    "class A\n"
    "class C[T: A ref]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "  fun box get(): A box => f\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// In a `box` method `f` is `A box`, so a match against `A ref` can never
// succeed. It is rejected, as the same match on an `A box` field is.
TEST_F(CapSeriesTest, DeadMatchOnBoxViewRejected)
{
  const char* src =
    "class A\n"
    "class C[T: A ref]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "  fun box get(): Bool =>\n"
    "    match f\n"
    "    | let a: A ref => true\n"
    "    else false end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities");
}

// A field read through a field: two views in a row.
TEST_F(CapSeriesTest, NestedViewOfRefTypeParamIsBox)
{
  const char* src =
    "class A\n"
    "class Box2[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "class C[T: A ref]\n"
    "  var g: Box2[T] box\n"
    "  new create(g': Box2[T] box) => g = g'\n"
    "  fun box get(): A box =>\n"
    "    let y: A box = g.f\n"
    "    y\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// A lambda captures a local after `consume tag`, and keeps its `tag`.
TEST_F(CapSeriesTest, CaptureOfConvertedLocal)
{
  const char* src =
    "primitive P\n"
    "  fun f[T: Any #send](x: T) =>\n"
    "    let y = consume tag x\n"
    "    let h = {()(y) => y}\n"
    "    h()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// `T.create()` gives the constructor's capability, `ref`.
TEST_F(CapSeriesTest, ConstructorOnTypeParamKeepsItsCap)
{
  const char* src =
    "class A\n"
    "  new ref create() => None\n"
    "  new val vcreate() => None\n"
    "primitive P\n"
    "  fun f[T: A val]() =>\n"
    "    let a: A ref = T.create()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// A converted value passed to a generic method: the inferred type argument
// keeps the conversion.
TEST_F(CapSeriesTest, ForwardConvertedTypeArg)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun g[U](u: U): U^ => consume u\n"
    "  fun f[T: A iso](x: T): A val =>\n"
    "    g(consume val x)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// Matching `this->T` against `T` with `T: Any #share` compiles.
TEST_F(CapSeriesTest, SameTypeParamMatchThroughView)
{
  const char* src =
    "class C[T: Any #share]\n"
    "  var f: T\n"
    "  new create(x: T) => f = x\n"
    "  fun get(): (T | None) =>\n"
    "    match f\n"
    "    | let x: T => x\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// `val->T` with `T: (A iso | B val)` is `(A val | B val)`.
TEST_F(CapSeriesTest, ValViewOfUnionConstraint)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class H[T: (A iso | B val)]\n"
    "  var t: T\n"
    "  new create(t': T) => t = consume t'\n"
    "  fun val get(): (A val | B val) => t\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


// A `T` with `consume tag` can't be stored where a `T` with `consume val` is.
TEST_F(CapSeriesTest, SameParamDifferentSeriesRejected)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso](x: T, x2: T) =>\n"
    "    var v = consume val x\n"
    "    v = consume tag x2\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "right side must be a subtype of left side");
}

// A `T` with `consume val` can be stored where a `T` with `consume tag` is.
TEST_F(CapSeriesTest, SameParamWeakerSeriesAccepted)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso](x: T, x2: T) =>\n"
    "    var v = consume tag x\n"
    "    v = consume val x2\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


// A lambda inside an iftype body captures a converted local with its
// converted capability.
TEST_F(CapSeriesTest, CaptureInIftypeKeepsConversion)
{
  const char* src =
    "trait Tr\n"
    "class A is Tr\n"
    "  var n: U64 = 0\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f[T: Tr iso](x: T) =>\n"
    "    let y = consume val x\n"
    "    iftype T <: A iso then\n"
    "      let h = {()(y): A val => y}\n"
    "      None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[A iso](A)\n";

  TEST_COMPILE(src);
}

// The captured local stays `val` inside the iftype body.
TEST_F(CapSeriesTest, CaptureInIftypeIsNotRef)
{
  const char* src =
    "trait Tr\n"
    "class A is Tr\n"
    "  var n: U64 = 0\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f[T: Tr iso](x: T) =>\n"
    "    let y = consume val x\n"
    "    iftype T <: A iso then\n"
    "      let h = {()(y): A ref => y}\n"
    "      None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[A iso](A)\n";

  TEST_ERRORS_1(src,
    "function body isn't the result type");
}

// A local converted to tag stays tag in the iftype body, so a capture of it
// isn't val.
TEST_F(CapSeriesTest, CaptureInIftypeOfTagIsNotVal)
{
  const char* src =
    "trait Tr\n"
    "class A is Tr\n"
    "  var n: U64 = 0\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f[T: Tr iso](x: T) =>\n"
    "    let y = consume tag x\n"
    "    iftype T <: A iso then\n"
    "      let h = {()(y): A val => y}\n"
    "      None\n"
    "    end\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// An object literal's field initialiser reads a converted local.
TEST_F(CapSeriesTest, ObjectLiteralCaptureKeepsConversion)
{
  const char* src =
    "class A\n"
    "  var n: U64 = 0\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f[T: A iso](x: T) =>\n"
    "    let y = consume val x\n"
    "    let o = object val\n"
    "      let z: A val = y\n"
    "      fun get(): U64 => z.n\n"
    "    end\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// `this->U` with `U: (A ref | None)` is a `this->A` or a `None`, whatever the
// capability of `this` is, but the upper bound of `this->U` isn't one of them.
TEST_F(CapSeriesTest, ViewOfUnionConstraintIsTheUnionOfViews)
{
  const char* methods[] = {
    "  fun f[V: Con #read, U: (A ref | None)](y: V->U): V->(A | None) => y\n",
    "  fun f[V: Con #read, U: (A ref | None)](y: V->U): (None | V->A) => y\n",
    "  fun f[V: Con #read, U: (A ref | B ref)](y: V->U): (V->A | V->B) => y\n",
    "  fun f[V: Con #read, U: (A ref | None)](y: V->U): (V->A | B | None) =>\n"
    "    y\n",

    // Other capabilities and more members
    "  fun f[V: Con #read, U: (A iso | None)](y: V->U): (V->A iso | None) =>\n"
    "    y\n",
    "  fun f[V: Con #read, U: (A trn | None)](y: V->U): (V->A trn | None) =>\n"
    "    y\n",
    "  fun f[V: Con #read, U: (A box | None)](y: V->U): (V->A box | None) =>\n"
    "    y\n",
    "  fun f[V: Con #read, U: (A ref | B box | None)](y: V->U)\n"
    "    : (V->A | V->B box | None)\n"
    "  =>\n"
    "    y\n",

    // The viewpoint is `this`.
    "  fun f[U: (A ref | None)](y: this->U): (this->A | None) => y\n",

    // The constraint names the union.
    "  fun f[V: Con #read, U: Either](y: V->U): (V->A | None) => y\n",
    "  fun f[V: Con #read, T: (A ref | None), U: T](y: V->U)\n"
    "    : (V->A | None)\n"
    "  =>\n"
    "    y\n",

    // U itself is in the union.
    "  fun f[U: (A box | None)](y: this->U): (U | B box) => y\n",
    "  fun f[U: (A box | None)](y: box->U): (U | B box) => y\n",
    "  fun f[V: Con #read, U: (A ref | None)](y: V->U): (V->U | B) => y\n",

    // The capability that the constraint or the iftype allows rules out a
    // member.
    "  fun f[U: ((A iso | B ref) & Any ref)](y: val->U): (B val | None) => y\n",
    "  fun f[Z: (A iso | B ref), U: ((Z | None) & Any ref)](y: val->U)\n"
    "    : (B val | None)\n"
    "  =>\n"
    "    y\n",
    "  fun f[U: (A iso | B val)](y: box->U): (B val | None) =>\n"
    "    iftype U <: Any val then y else None end\n",

    // Two viewpoints
    "  fun f[W: Con #read, U: (A ref | None)](y: val->W->U)\n"
    "    : (val->W->A | None)\n"
    "  =>\n"
    "    y\n",
    "  fun f[U: (A ref | None)](y: ref->box->U): (ref->box->A | None) => y\n",
    "  fun f[V: Con #read, U: (A ref | None)](y: V->box->U)\n"
    "    : (V->box->A | None)\n"
    "  =>\n"
    "    y\n",
    "  fun f[V: Con #read, W: Con #read, U: (A ref | None)](y: V->W->U)\n"
    "    : (V->W->A | None)\n"
    "  =>\n"
    "    y\n",

    // The capture y gets the type V->(A | None) from the iftype condition.
    "  fun f[U: (A ref | None), V: Con #read](y: V->U): Bool =>\n"
    "    iftype U <: (A ref | None) then\n"
    "      let l = {()(y): Bool => y is None}\n"
    "      l()\n"
    "    else\n"
    "      false\n"
    "    end\n"
  };

  for(const char* method : methods)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class A\nclass B\ntype Either is (A ref | None)\nprimitive P\n") +
      method;
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }

  TearDown();
  SetUp();
  TEST_COMPILE(
    "class A\n"
    "class C[U: (A ref | None)]\n"
    "  let y: U\n"
    "  new create(y': U) => y = y'\n"
    "  fun get(): this->(A | None) => y\n");
}

// Each class returns a viewpoint of a type parameter, and each interface returns
// a union of viewpoints. The types at the end of the chain never stop growing,
// so comparing them is stopped, and that result isn't kept. One more level
// takes about 4 times the work.
TEST_F(CapSeriesTest, ViewsInAChainOfInterfacesTakeLittleWork)
{
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    int levels = 3 + i;
    std::string src =
      "class E[A: Any #any]\n"
      "  fun enum[B: Any #any](): E[(B, A)] => enum[B]()\n"
      "interface Iter[A: Any #any]\n"
      "  fun enum[B: Any #any](): Iter[(B, A)]\n";

    for(int n = 0; n < levels; n++)
    {
      std::string at = std::to_string(n);
      std::string next = std::to_string(n + 1);
      bool last = n == (levels - 1);
      src +=
        "class C" + at + "\n"
        "  fun f" + at + "[T: " + (last ? "E[U8]" : "C" + next) +
        " ref](): this->T => f" + at + "[T]()\n"
        "interface I" + at + "\n"
        "  fun f" + at + "[T: " + (last ? "E[U8]" : "C" + next) +
        " ref](): (this->" + (last ? "Iter[U8]" : "I" + next) + " | None)\n";
    }

    src +=
      "primitive P\n"
      "  fun apply(): (I0 | C0) => C0\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    subtype_count_work(true);
    size_t before = subtype_work_count();
    test_compile(src.c_str(), "expr");
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
    ASSERT_FALSE(HasFatalFailure());
  }

  ASSERT_LT(work[1], work[0] * 7);
}

// Here each constraint is a union, so each level needs the whole union. If each
// member were compared first, the work would grow exponentially: the pairs that
// are proved inside a failed check are discarded.
TEST_F(CapSeriesTest, ViewsOfUnionConstraintsInAChainTakeLittleWork)
{
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    int levels = 4 * (i + 1);
    std::string src;

    for(int n = 0; n < levels; n++)
    {
      std::string at = std::to_string(n);
      std::string next = std::to_string(n + 1);
      std::string method = "  fun f" + at + "[T: (C" + next + " ref | None)]()";
      src +=
        "class C" + at + "\n" +
        method + ": this->T => f" + at + "[T]()\n"
        "interface Face" + at + "\n" +
        method + ": (this->Face" + next + " | None)\n";
    }

    std::string end = std::to_string(levels);
    src +=
      "class C" + end + "\n"
      "  fun f(): U8 => 0\n"
      "interface Face" + end + "\n"
      "  fun f(): U8\n"
      "primitive P\n"
      "  fun apply(): Face0 => C0\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    subtype_count_work(true);
    size_t before = subtype_work_count();
    test_compile(src.c_str(), "expr");
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
    ASSERT_FALSE(HasFatalFailure());
  }

  ASSERT_LT(work[1], work[0] * 4);
}

// The union of the viewpoints covers every value of `this->U`.
TEST_F(CapSeriesTest, MatchOnViewOfUnionConstraintIsExhaustive)
{
  const std::string start =
    "class A\n"
    "class C[U: (A ref | None)]\n"
    "  let y: U\n"
    "  new create(y': U) => y = y'\n";

  TEST_COMPILE((start +
    "  fun get(): U32 =>\n"
    "    match \\exhaustive\\ y\n"
    "    | let a: this->A => 1\n"
    "    | None => 2\n"
    "    end\n").c_str());

  const char* bodies[][2] = {
    {"  fun get(): U32 =>\n"
      "    match y\n"
      "    | let a: this->A => 1\n"
      "    | None => 2\n"
      "    else 3\n"
      "    end\n",
      "match is exhaustive, the else clause is unreachable"},
    {"  fun get(): U32 =>\n"
      "    match y\n"
      "    | let a: this->A => 1\n"
      "    | None => 2\n"
      "    | let u: this->U => 3\n"
      "    end\n",
      "match contains unreachable cases"},
    {"  fun get(): (this->A | None) ? => y as (this->A | None)\n",
      "Cannot cast to subtype"},
    {"  fun get[V: Con #read](x: V->U): U32 =>\n"
      "    match x\n"
      "    | let a: V->A => 1\n"
      "    | None => 2\n"
      "    else 3\n"
      "    end\n",
      "match is exhaustive, the else clause is unreachable"}
  };

  for(size_t i = 0; i < (sizeof(bodies) / sizeof(bodies[0])); i++)
  {
    TearDown();
    SetUp();
    std::string src = start + bodies[i][0];
    SCOPED_TRACE(src);
    const char* errs[] = {bodies[i][1], NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(CapSeriesTest, ViewOfUnionConstraintThatDoesntFitTheUnion)
{
  const char* methods[] = {
    // U can be a B.
    "  fun f[V: Con #read, U: (A ref | B ref)](y: V->U): (V->A | None) => y\n",

    // If V is a ref, V->A is an A ref, and that isn't an A val.
    "  fun f[V: Con #read, U: (A ref | None)](y: V->U): (A val | None) => y\n",

    // If V is a box, V->A is an A box.
    "  fun f[V: Con #read, U: (A ref | None)](y: V->U): (A ref | None) => y\n",

    // V and W can have different capabilities.
    "  fun f[V: Con #read, W: Con #read, U: (A ref | None)](y: V->U)\n"
    "    : (W->A | None)\n"
    "  =>\n"
    "    y\n"
  };

  for(const char* method : methods)
  {
    TearDown();
    SetUp();
    std::string src = std::string("class A\nclass B\nprimitive P\n") + method;
    SCOPED_TRACE(src);
    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }

  // A type argument has to have the capability of the constraint exactly.
  TearDown();
  SetUp();
  const char* errs[] = {"type argument is outside its constraint", NULL};
  DO(test_expected_errors(
    "class A\n"
    "class G[X: (A box | None)]\n"
    "primitive P\n"
    "  fun f[V: Con #read, U: (A ref | None)](y: G[V->U]) => None\n", "verify",
    errs));
}

// `val->T` with `T: (A iso | B val)` is `(A val | B val)`, which is not
// `(A ref | B val)`.
TEST_F(CapSeriesTest, ValViewOfUnionConstraintIsNotRef)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class H[T: (A iso | B val)]\n"
    "  var t: T\n"
    "  new create(t': T) => t = consume t'\n"
    "  fun val get(): (A ref | B val) => t\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "function body isn't the result type");
}


// A union of `T` with `val` and `T` with `tag`, from reification, keeps both
// members, so the result can't be recovered as `val`.
TEST_F(CapSeriesTest, UnionOfDifferentSeriesKeepsBoth)
{
  const char* src =
    "class A\n"
    "  var n: U64 = 0\n"
    "  new create() => None\n"
    "  fun ref set(v: U64) => n = v\n"
    "  fun box get(): U64 => n\n"
    "actor Main\n"
    "  fun pick[X: Any #share, Y: Any #share](a: X, b: Y, first: Bool): (X | Y) =>\n"
    "    if first then a else b end\n"
    "  fun sneak[T: A ref](env: Env, x: T) =>\n"
    "    let v = recover val T.create() end\n"
    "    let r: A val = recover val\n"
    "      pick(v, x, false)\n"
    "    end\n"
    "    x.set(42)\n"
    "  new create(env: Env) =>\n"
    "    sneak[A ref](env, A)\n";

  TEST_ERRORS_1(src,
    "can't recover to this capability");
}

// The same, with `box` and `tag`: the result is not a `box`.
TEST_F(CapSeriesTest, UnionOfDifferentSeriesNotBox)
{
  const char* src =
    "class A\n"
    "  var n: U64 = 0\n"
    "  fun ref set(v: U64) => n = v\n"
    "  fun box get(): U64 => n\n"
    "primitive P\n"
    "  fun g[U, V](a: U, b: V): (U | V) => consume b\n"
    "actor Main\n"
    "  fun sneak[T: A ref](x: T): U64 =>\n"
    "    var y: T = x\n"
    "    var z: T = x\n"
    "    let r = P.g(consume box y, consume tag z)\n"
    "    r.get()\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS_1(src,
    "receiver type is not a subtype of target type");
}

// A trait type whose capability `recover val` changed is provided by a class
// with that capability.
TEST_F(CapSeriesTest, TraitWithRecordedChangeProvidedByClass)
{
  const char* src =
    "trait Tr\n"
    "  fun name(): String => \"tr\"\n"
    "class C is Tr\n"
    "actor Main\n"
    "  fun two[U: Any #share](a: U, b: U): U => b\n"
    "  new create(env: Env) =>\n"
    "    let t = recover val\n"
    "      let x: Tr ref = C\n"
    "      x\n"
    "    end\n"
    "    let c: C val = recover val C end\n"
    "    let r = two(t, c)\n";

  TEST_COMPILE(src);
}


// A case split checks each capability the type argument can have. The split
// replaces T with the type argument alone. Each occurrence of T then applies
// only its own recorded changes, not those of the value being split.

TEST_F(CapSeriesTest, CaseSplitConsumeTagNotViewOfArgument)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #read](x: T): box->T => consume tag x";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, CaseSplitConstructorResultNotViewOfArgument)
{
  // T.create keeps a ref alias, so a box->T result would let a val be
  // changed through it.
  const char* src =
    "class A\n"
    "  new ref create(keep: Array[A ref] ref) => keep.push(this)\n"
    "primitive P\n"
    "  fun f[T: A #read](keep: Array[A ref] ref): box->T =>\n"
    "    T.create(keep)";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, CaseSplitUnchangedValueIsViewOfArgument)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #read](x: T): box->T => x";

  TEST_COMPILE(src);
}

// A concrete type keeps its recorded changes too: its start is the capability
// written in source, and each change is an entry.

TEST_F(CapSeriesTest, ConcreteConsumeRecordsChange)
{
  const char* src =
    "class A\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f(x: A iso) =>\n"
    "    let y = consume val x\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* y = type_of("y");
  ASSERT_NE((void*)NULL, y);
  ASSERT_EQ(TK_NOMINAL, ast_id(y));
  ASSERT_EQ(TK_ISO, type_start_cap(y));
  ASSERT_FALSE(cap_series_empty(y));
  ASSERT_EQ(TK_VAL, type_cap(y));

  // The capability node holds the current capability. Its entries are the
  // start, then one change, made at the `consume` expression, not where x is
  // declared.
  ast_t* cap = ast_childidx(y, 3);
  ASSERT_EQ(TK_VAL, ast_id(cap));
  ast_t* start = ast_child(cap);
  ASSERT_NE((void*)NULL, start);
  ASSERT_EQ(CAPENTRY_START, cap_entry_kind(start));
  ast_t* entry = ast_sibling(start);
  ASSERT_NE((void*)NULL, entry);
  ASSERT_EQ((void*)NULL, ast_sibling(entry));
  ASSERT_EQ(CAPENTRY_CONSUME, cap_entry_kind(entry));
  ASSERT_EQ(5u, ast_line(entry));
  ASSERT_EQ(13u, ast_pos(entry));
}

TEST_F(CapSeriesTest, ConcreteRecoverRecordsChangeAtRecover)
{
  const char* src =
    "class A\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let y = recover val A end\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* y = type_of("y");
  ASSERT_NE((void*)NULL, y);
  ASSERT_EQ(TK_VAL, type_cap(y));

  ast_t* entry = ast_childlast(ast_childidx(y, 3));
  ASSERT_NE((void*)NULL, entry);
  ASSERT_EQ(CAPENTRY_RECOVER, cap_entry_kind(entry));
  ASSERT_EQ(5u, ast_line(entry));
  ASSERT_EQ(13u, ast_pos(entry));
}

TEST_F(CapSeriesTest, ConcreteConvertedEqualsDeclared)
{
  const char* src =
    "class A\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f(x: A iso, d: A val) =>\n"
    "    let y = consume val x\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* y = type_of("y");
  ast_t* d = type_of("d");
  ASSERT_NE((void*)NULL, y);
  ASSERT_NE((void*)NULL, d);

  // The two types compare equal and get the same name, which reachability and
  // code generation use as the type's key.
  ASSERT_TRUE(is_eqtype(y, d, NULL, &opt));
  ASSERT_STREQ(genname_type(d, opt.strtab), genname_type(y, opt.strtab));
}

TEST_F(CapSeriesTest, ConcreteConvertedTypeArgNamedAsDeclared)
{
  const char* src =
    "class A\n"
    "  new iso create() => None\n"
    "class Box2[X]\n"
    "  new create(x: X) => None\n"
    "primitive P\n"
    "  fun f(x: A iso, d: A val) =>\n"
    "    let b1 = Box2[A val](d)\n"
    "    let b2 = Box2(consume val x)\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* b1 = type_of("b1");
  ast_t* b2 = type_of("b2");
  ASSERT_NE((void*)NULL, b1);
  ASSERT_NE((void*)NULL, b2);

  // An inferred type argument with a recorded change gives the same type
  // name as the declared one.
  ASSERT_STREQ(genname_type(b1, opt.strtab), genname_type(b2, opt.strtab));
}


// Matching `this->T` against `T` in a method of each receiver capability, for
// a constraint of each capability.

#define MATCH_VIEW_SRC(cap, recv) \
  "class A\n" \
  "class C[T: A " cap "]\n" \
  "  var f: T\n" \
  "  new create(x: T) => f = consume x\n" \
  "  fun " recv " get(): (T | None) =>\n" \
  "    match f\n" \
  "    | let x: T => x\n" \
  "    end\n"

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Iso)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("iso", "box"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Trn)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("trn", "box"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Ref)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("ref", "box"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Val)
{
  TEST_COMPILE(MATCH_VIEW_SRC("val", "box"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Box)
{
  TEST_COMPILE(MATCH_VIEW_SRC("box", "box"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Tag)
{
  TEST_COMPILE(MATCH_VIEW_SRC("tag", "box"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Read)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#read", "box"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Send)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#send", "box"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Share)
{
  TEST_COMPILE(MATCH_VIEW_SRC("#share", "box"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Alias)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#alias", "box"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Box_Any)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#any", "box"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Iso)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("iso", "val"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Trn)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("trn", "val"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Ref)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("ref", "val"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Val)
{
  TEST_COMPILE(MATCH_VIEW_SRC("val", "val"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Box)
{
  TEST_COMPILE(MATCH_VIEW_SRC("box", "val"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Tag)
{
  TEST_COMPILE(MATCH_VIEW_SRC("tag", "val"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Read)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#read", "val"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Send)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#send", "val"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Share)
{
  TEST_COMPILE(MATCH_VIEW_SRC("#share", "val"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Alias)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#alias", "val"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Val_Any)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#any", "val"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Iso)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("iso", "ref"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Trn)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("trn", "ref"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Ref)
{
  TEST_COMPILE(MATCH_VIEW_SRC("ref", "ref"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Val)
{
  TEST_COMPILE(MATCH_VIEW_SRC("val", "ref"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Box)
{
  TEST_COMPILE(MATCH_VIEW_SRC("box", "ref"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Tag)
{
  TEST_COMPILE(MATCH_VIEW_SRC("tag", "ref"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Read)
{
  TEST_COMPILE(MATCH_VIEW_SRC("#read", "ref"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Send)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#send", "ref"),
    "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Share)
{
  TEST_COMPILE(MATCH_VIEW_SRC("#share", "ref"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Alias)
{
  TEST_COMPILE(MATCH_VIEW_SRC("#alias", "ref"));
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Any)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("#any", "ref"),
    "this capture violates capabilities");
}

// Two references to the same type parameter with different starts: `y` is a
// `tag` made outside the iftype, where T is A #send, and `z` inside it, where
// T is A iso. Both are `tag` for every capability both starts allow.
TEST_F(CapSeriesTest, SameParamDifferentStartsAccepted)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun g[T: A #send](x: T, x2: T) =>\n"
    "    var y = consume tag x\n"
    "    iftype T <: A iso then\n"
    "      let z = consume tag x2\n"
    "      y = z\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


// A union of a declared `A val` and a value converted to `A val` is one type.
TEST_F(CapSeriesTest, ConcreteConvertedAndDeclaredUnionIsOneType)
{
  const char* src =
    "class A\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f(b: Bool, x: A iso, d: A val) =>\n"
    "    let u = if b then consume val x else d end\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* u = type_of("u");
  ASSERT_NE((void*)NULL, u);
  ASSERT_EQ(TK_NOMINAL, ast_id(u));
  ASSERT_EQ(TK_VAL, type_cap(u));
}

// A field read through a box receiver, then consumed to tag.
TEST_F(CapSeriesTest, ConcreteFieldViewThenConsume)
{
  const char* src =
    "class A\n"
    "class C\n"
    "  var f: A ref = A\n"
    "  fun box g(): A tag =>\n"
    "    let v = f\n"
    "    consume tag v\n"
    "  fun box h(): A ref =>\n"
    "    let v = f\n"
    "    consume v\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


// The AST printer shows each recorded change.
TEST_F(CapSeriesTest, AstPrintShowsRecordedChange)
{
  const char* src =
    "class A\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun f(x: A iso) =>\n"
    "    let y = consume val x\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* y = type_of("y");
  ASSERT_NE((void*)NULL, y);
  char buf[128];
  cap_entry_snprint(buf, sizeof(buf), ast_childlast(ast_childidx(y, 3)));
  ASSERT_STREQ("(capentry consume val ->val)", buf);
}


// A value seen through `this->T` in a box method is what the viewpoint gives,
// which for T: A trn is at most a box. It can't be consumed to val.
TEST_F(CapSeriesTest, ConsumeViewedTypeParamChecksViewpoint)
{
  const char* src =
    "class A\n"
    "class C[T: A trn]\n"
    "  fun box take(y: this->T): A val =>\n"
    "    consume val y\n";

  TEST_ERRORS_1(src, "can't consume to this capability");
}

TEST_F(CapSeriesTest, ConsumeViewedTypeParamToTagAllowed)
{
  const char* src =
    "class A\n"
    "class C[T: A trn]\n"
    "  fun box take(y: this->T): A tag =>\n"
    "    consume tag y\n";

  TEST_COMPILE(src);
}

// K->X with X: A trn can be a trn, which a #read constraint doesn't allow.
TEST_F(CapSeriesTest, ArrowTypeArgOutsideSetConstraintRejected)
{
  const char* src =
    "class A\n"
    "primitive H[T: A #read]\n"
    "  fun f(t: T): (T, T) => (t, t)\n"
    "primitive G[K: Con #read, X: A trn]\n"
    "  fun g(x: K->X): None => H[K->X].f(consume x)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, ArrowTypeArgWithinSetConstraintAllowed)
{
  const char* src =
    "class A\n"
    "primitive H[T: A #read]\n"
    "  fun f(t: T): (T, T) => (t, t)\n"
    "primitive G[K: Con #read, X: A ref]\n"
    "  fun g(x: K->X): None => H[K->X].f(consume x)\n";

  TEST_COMPILE(src);
}

// An alias with a capability set in a constraint narrows in a case split as
// the same capability written directly does.
TEST_F(CapSeriesTest, AliasSetCapConstraintNarrows)
{
  const char* src =
    "class A\n"
    "type R is A\n"
    "primitive P\n"
    "  fun f[T: R #read](x: T): T->A box => x\n";

  TEST_COMPILE(src);
}

// Inside a box method, a field of type T with T: (A iso | B val) is an A tag
// or a B val. An `as` can't turn the A tag into an A val.
TEST_F(CapSeriesTest, AsOnViewedTypeParamFieldRejected)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class H[T: (A iso | B val)]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "  fun box get(): (A val | B val) ? => f as (A val | B val)\n";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(CapSeriesTest, MatchOnViewedTypeParamFieldOnlyPossibleCase)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class H[T: (A iso | B val)]\n"
    "  var f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "  fun box get(): B val ? =>\n"
    "    match f\n"
    "    | let b: B val => b\n"
    "    else error\n"
    "    end\n";

  TEST_COMPILE(src);
}

// y is tag for every type argument, and z inside the iftype is val, which a
// tag can't be assigned to.
TEST_F(CapSeriesTest, SameParamDifferentStartsRejected)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun g[T: A #send](x: T, x2: T) =>\n"
    "    let y = consume tag x\n"
    "    iftype T <: A iso then\n"
    "      var z = consume val x2\n"
    "      z = y\n"
    "    end\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


// K->L->X can be a trn when K and L are ref, which a #read constraint
// doesn't allow.
TEST_F(CapSeriesTest, NestedArrowTypeArgOutsideSetConstraintRejected)
{
  const char* src =
    "trait A\n"
    "primitive H[T: A #read]\n"
    "  fun f(t: T): (T, T) => (t, t)\n"
    "primitive G[K: Con #read, L: Con #read, X: A trn]\n"
    "  fun g(x: K->L->X): None => H[K->L->X].f(consume x)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, ThisArrowOverArrowTypeArgOutsideSetConstraintRejected)
{
  const char* src =
    "trait A\n"
    "primitive H[T: A #read]\n"
    "  fun name(): String => \"\"\n"
    "class G[K: Con #read, X: A trn]\n"
    "  fun box g(): String => H[this->K->X].name()\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, NestedArrowTypeArgWithinSetConstraintAllowed)
{
  const char* src =
    "trait A\n"
    "primitive H[T: A #read]\n"
    "  fun f(t: T): (T, T) => (t, t)\n"
    "primitive G[K: Con #read, L: Con #read, X: A ref]\n"
    "  fun g(x: K->L->X): None => H[K->L->X].f(consume x)\n";

  TEST_COMPILE(src);
}

// A partial application can take a value whose capability a conversion
// changed, as the plain call can.
TEST_F(CapSeriesTest, PartialApplicationOfConvertedValue)
{
  const char* src =
    "class A\n"
    "  var n: U64 = 0\n"
    "  new iso create() => None\n"
    "primitive P\n"
    "  fun g(a: A val, b: U64): U64 => a.n + b\n"
    "  fun f[T: A iso](x: T): U64 =>\n"
    "    let y = consume val x\n"
    "    let pa = this~g(y)\n"
    "    pa(1)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, PartialApplicationOfConvertedValueIsNotRef)
{
  const char* src =
    "class A\n"
    "  var n: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun ref set(v: U64) => n = v\n"
    "primitive P\n"
    "  fun h(a: A ref, b: U64): U64 => a.set(b); b\n"
    "  fun f[T: A iso](x: T): U64 =>\n"
    "    let y = consume val x\n"
    "    let pa = this~h(y)\n"
    "    pa(1)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

// `T.make()` with `new iso make()` is an iso, as `A.make()` is, so a lambda
// that captures it with `consume` can't use it as a ref.
TEST_F(CapSeriesTest, CapturedConstructorResultKeepsCap)
{
  const char* src =
    "class A\n"
    "  new iso make() => None\n"
    "primitive P\n"
    "  fun f[T: A ref]() =>\n"
    "    let y = T.make()\n"
    "    let l = {ref()(y = consume y) => let w: A ref = y}\n"
    "    l()\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// Inside a recover block, an outer local or parameter whose type is a
// recursive type alias is read as a tag.
TEST_F(CapSeriesTest, RecoverReadsOuterRecursiveAlias)
{
  const char* src =
    "type Tree is (Array[Tree] ref | None)\n"
    "primitive P\n"
    "  fun f(p: Tree) =>\n"
    "    let t: Tree = Array[Tree]\n"
    "    recover\n"
    "      let q = p\n"
    "      let u = t\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}

// ponylang/ponyc#7123: a consume checks the capability the viewpoint gives,
// whatever is on its right side. In a box method, this->B[Q] iso is a tag.
TEST_F(CapSeriesTest, ConsumeViewOfNominalWithTypeParamArgRejected)
{
  const char* src =
    "class B[Z]\n"
    "class G[Q]\n"
    "  fun box f(x: this->B[Q] iso) =>\n"
    "    let y = consume val x\n";

  TEST_ERRORS_1(src, "can't consume to this capability");
}

TEST_F(CapSeriesTest, ConsumeConcreteViewRejected)
{
  const char* src =
    "class A\n"
    "class C\n"
    "  fun box f(y: this->A iso): A val => consume val y\n"
    "  fun box g(y: this->A trn): A val => consume val y\n";

  TEST_ERRORS_2(src, "can't consume to this capability",
    "can't consume to this capability");
}

TEST_F(CapSeriesTest, ConsumeTypeParamViewOfConcreteRejected)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f[X: Con #read](y: X->A iso): A val => consume val y\n";

  TEST_ERRORS_1(src, "can't consume to this capability");
}

TEST_F(CapSeriesTest, RecoverConcreteViewRejected)
{
  const char* src =
    "class A\n"
    "class C\n"
    "  fun box f(y: this->A iso): A val => recover val consume y end\n";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(CapSeriesTest, ConsumeConcreteViewToItsBoundAllowed)
{
  const char* src =
    "class A\n"
    "class C\n"
    "  fun box f(y: this->A ref): A box => consume box y\n"
    "  fun box g(y: this->A iso): A tag => consume tag y\n"
    "  fun box h(y: this->A val): A val => recover val consume y end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, ArrowOverNominalWithTypeParamArgOutsideConstraint)
{
  // this->B[Q] iso is B[Q] iso when this is ref, and iso isn't in #share.
  // See ponylang/ponyc#7573.
  const char* src =
    "class B[Z]\n"
    "class HC[Y: B[Q] #share, Q]\n"
    "class G[Q]\n"
    "  fun box f() =>\n"
    "    let h = HC[this->B[Q] iso, Q]\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, ArrowOverNominalWithTypeParamArgMeetsConstraint)
{
  // this->B[Q] ref is B[Q] ref, val or box, each in #read.
  const char* src =
    "class B[Z]\n"
    "class HC[Y: B[Q] #read, Q]\n"
    "class G[Q]\n"
    "  fun box f() =>\n"
    "    let h = HC[this->B[Q] ref, Q]\n";

  TEST_COMPILE(src);
}

// A value seen through box->T with T: A iso is a tag. It can't be recovered
// to val.
TEST_F(CapSeriesTest, RecoverViewedTypeParamChecksViewpoint)
{
  const char* src =
    "class A\n"
    "class C[T: A iso]\n"
    "  fun go(z: box->T): A val =>\n"
    "    recover val consume z end\n";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

// iso->T with T: A #read is a tag for every type argument, so it can't be
// recovered to val either.
TEST_F(CapSeriesTest, RecoverIsoViewOfReadTypeParamChecksViewpoint)
{
  const char* src =
    "class A\n"
    "class C[T: A #read]\n"
    "  fun go(z: iso->T): A val =>\n"
    "    recover val consume z end\n";

  TEST_ERRORS_1(src, "can't recover to this capability");
}

TEST_F(CapSeriesTest, RecoverViewedTypeParamToTagAllowed)
{
  const char* src =
    "class A\n"
    "class C[T: A iso]\n"
    "  fun go(z: box->T): A tag =>\n"
    "    recover tag consume z end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, RecoverReadsOuterRecursiveAliasAsTag)
{
  const char* src =
    "type Tree is (Array[Tree] ref | None)\n"
    "primitive P\n"
    "  fun f(p: Tree) =>\n"
    "    recover\n"
    "      let q: (Array[Tree] box | None) = p\n"
    "      None\n"
    "    end\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// A lower view of a type parameter recorded on its #any start gives no
// result when replayed from a trn member of its constraint. The member keeps
// the result the view recorded.
TEST_F(CapSeriesTest, LowerViewOnSetStartReplayedOnMember)
{
  const char* src =
    "class X\n"
    "class Y\n"
    "class C[A: Con #read, T: (X trn | Y ref)]\n"
    "  fun f(x: A->T) =>\n"
    "    match x\n"
    "    | let y: Y box => None\n"
    "    end\n";

  TEST_COMPILE(src);
}

// The X trn member seen through A->T with A: Any #read is X trn, X val or
// X box, each a subtype of X box, so the match is valid for every type
// argument.
TEST_F(CapSeriesTest, LowerViewOnSetStartSplitsMember)
{
  const char* src =
    "class X\n"
    "  var v: U64 = 7\n"
    "class Y\n"
    "class C[A: Con #read, T: (X trn | Y ref)]\n"
    "  fun f(x: A->T): U64 =>\n"
    "    match x\n"
    "    | let z: X box => z.v\n"
    "    else 0 end\n";

  TEST_COMPILE(src);
}

// The same member can be an X trn or an X box, which an X val pattern can't
// tell apart from an X val at run time.
TEST_F(CapSeriesTest, LowerViewOnSetStartSplitMemberIsNotVal)
{
  const char* src =
    "class X\n"
    "  var v: U64 = 7\n"
    "class Y\n"
    "class C[A: Con #read, T: (X trn | Y ref)]\n"
    "  fun f(x: A->T): U64 =>\n"
    "    match x\n"
    "    | let z: X val => z.v\n"
    "    else 0 end\n";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}


// Capabilities on type aliases to type parameters.

// ponylang/ponyc#6989: `Id[A] tag` as a trait's type argument makes `cast`
// return a `tag`, so the result can't be used as a `ref`.
TEST_F(CapSeriesTest, Issue6989CastThroughTagAliasRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "class Foo\n"
    "  var n: U64 = 0\n"
    "  fun ref set(v: U64) => n = v\n"
    "  fun val get(): U64 => n\n"
    "trait T1[P: Any tag]\n"
    "  fun cast(x: P): P! => x\n"
    "class C[A: Any #any] is T1[Id[A] tag]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Foo val = recover Foo end\n"
    "    let c: C[Foo ref] box = C[Foo ref]\n"
    "    let r: Foo ref = c.cast(f)\n"
    "    r.set(42)\n";

  TEST_ERRORS_1(src,
    "right side must be a subtype of left side");
}

// ponylang/ponyc#6989: `ref->Id[A] ref` reifies to `Foo ref` for
// `Mutator[Foo val]`, so a `Foo val` can't be passed.
TEST_F(CapSeriesTest, Issue6989MutateThroughRefAliasRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "trait TMut\n"
    "  fun ref set(v: U64)\n"
    "  fun val get(): U64\n"
    "class Foo is TMut\n"
    "  var n: U64 = 0\n"
    "  fun ref set(v: U64) => n = v\n"
    "  fun val get(): U64 => n\n"
    "class Mutator[A: TMut #any]\n"
    "  fun mutate(x: ref->Id[A] ref) => x.set(42)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Foo val = recover Foo end\n"
    "    let m: Mutator[Foo val] box = Mutator[Foo val]\n"
    "    m.mutate(f)\n";

  TEST_ERRORS_1(src,
    "argument not assignable to parameter");
}

// ponylang/ponyc#6989: `ref->Id[A] val` reifies to `Foo val` for
// `Recv[Foo ref]`, so a `Foo ref` can't be sent.
TEST_F(CapSeriesTest, Issue6989SendRefThroughValAliasRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "class Foo\n"
    "actor Recv[A: Any #any]\n"
    "  be recv(x: ref->Id[A] val) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Foo ref = Foo\n"
    "    Recv[Foo ref].recv(f)\n";

  TEST_ERRORS_1(src,
    "argument not assignable to parameter");
}

// An explicit capability on an alias to a type parameter is valid in a
// constraint and on the right-hand side of an iftype condition.
TEST_F(CapSeriesTest, AliasCapInConstraintAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso, U: Id[T] val](u: U) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[A iso, A val](recover val A end)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, AliasCapInIftypeConditionAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #any, U: A #any](x: T) =>\n"
    "    iftype U <: (Id[T] tag | None) then None end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// An alias with a capability in its body (TagId[T] is Id[T] tag) is also valid
// in a constraint and an iftype RHS.
TEST_F(CapSeriesTest, AliasCapFromAliasBodyInConstraintAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type TagId[X] is Id[X] tag\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso, U: TagId[T]]() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, AliasCapFromAliasBodyInIftypeConditionAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type TagId[X] is Id[X] tag\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #any, U: A #any]() =>\n"
    "    iftype U <: (TagId[T] | None) then None end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// A case split of `T: A #read` keeps the `val` from the alias on each case.
TEST_F(CapSeriesTest, CaseSplitKeepsAliasCap)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "  var n: U64 = 7\n"
    "class C[T: A #read]\n"
    "  var f: Id[T] val\n"
    "  new create(f': Id[T] val) => f = f'\n"
    "  fun box get(): A val => f\n";

  TEST_COMPILE(src);
}

// The `val` from the alias stays `val` on every case of the split.
TEST_F(CapSeriesTest, CaseSplitAliasValIsNotRef)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "  var n: U64 = 7\n"
    "class C[T: A #read]\n"
    "  var f: Id[T] val\n"
    "  new create(f': Id[T] val) => f = f'\n"
    "  fun box get(): A ref => f\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "function body isn't the result type");
}

// ponylang/ponyc#6989 through a union alias.
TEST_F(CapSeriesTest, Issue6989MutatorUnionAliasRejected)
{
  const char* src =
    "type U[X] is (X | None)\n"
    "class Foo\n"
    "  var n: U64 = 0\n"
    "  fun ref set(v: U64) => n = v\n"
    "class Mutator[A: Any #any]\n"
    "  fun mutate(x: U[A] ref) => match x | let f: Foo ref => f.set(42) end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Foo val = recover Foo end\n"
    "    Mutator[Foo val].mutate(f)\n";

  TEST_ERRORS_1(src,
    "argument not assignable to parameter");
}

// ponylang/ponyc#6989 through an alias nested in another alias.
TEST_F(CapSeriesTest, Issue6989MutatorNestedAliasRejected)
{
  const char* src =
    "type Inner[X] is (X | U8)\n"
    "type Outer[X] is Inner[X]\n"
    "class Foo\n"
    "  var n: U64 = 0\n"
    "  fun ref set(v: U64) => n = v\n"
    "class Mutator[A: Any #any]\n"
    "  fun mutate(x: Outer[A] ref) => match x | let f: Foo ref => f.set(42) end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Foo val = recover Foo end\n"
    "    Mutator[Foo val].mutate(f)\n";

  TEST_ERRORS_1(src,
    "argument not assignable to parameter");
}

// ponylang/ponyc#6989 with `A: Any tag`. The tag constraint also rejects
// `Foo ref` (ponylang/ponyc#7421).
TEST_F(CapSeriesTest, Issue6989CastOnTagConstraintRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "class Foo\n"
    "  var n: U64 = 0\n"
    "  fun ref set(v: U64) => n = v\n"
    "trait T1[P: Any tag]\n"
    "  fun cast(x: P): P! => x\n"
    "class C[A: Any tag] is T1[Id[A] tag]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Foo val = recover Foo end\n"
    "    let c: C[Foo ref] box = C[Foo ref]\n"
    "    let r: Foo ref = c.cast(f)\n"
    "    r.set(42)\n";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A capability set on an alias to a type parameter, in an iftype condition,
// is reported once.
TEST_F(CapSeriesTest, AliasSetCapInIftypeConditionRejectedOnce)
{
  const char* src =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[A, B]() => iftype B <: (Id[A] #read | None) then None end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "can't apply a capability set to an alias to a type parameter");

  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, errormsg->frame);
  ASSERT_STREQ("the capability set would apply to type parameter 'A', and a "
    "capability set can't change a type parameter's capability",
    errormsg->frame->msg);
}

// A capability set on an alias to a type parameter, in a constraint.
TEST_F(CapSeriesTest, AliasSetCapInConstraintRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[T, U: Id[T] #read]() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "can't apply a capability set to an alias to a type parameter");

  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_EQ(3u, errormsg->line);
  ASSERT_EQ(21u, errormsg->pos);
  ASSERT_NE((void*)NULL, errormsg->frame);
  ASSERT_STREQ("the capability set would apply to type parameter 'T', and a "
    "capability set can't change a type parameter's capability",
    errormsg->frame->msg);
}

// An alias capability equal to the type parameter's constraint canonicalizes
// and is valid in a constraint.
TEST_F(CapSeriesTest, AliasSameCapInConstraintAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso, U: Id[T] iso]() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, CaseSplitAliasCapNotAppliedToOtherOccurrence)
{
  // y is val, but the result of y.get() is val->T, which for T = S tag is a
  // tag, not a val.
  const char* src =
    "interface Box[X]\n"
    "  fun box get(): this->X\n"
    "type Id[Y] is Y\n"
    "primitive P\n"
    "  fun f[T: Box[T] #send](y: Id[T] val): Id[T] val =>\n"
    "    y.get()";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// A type argument with a recorded change is the constraint of another type
// parameter: Y: X with X = Id[U] val accepts an A val.
TEST_F(CapSeriesTest, ReifiedConstraintWithRecordedChange)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "class Bx[X: Any #read]\n"
    "  fun m[Y: X](y: Y): U64 => 1\n"
    "class W[U: A #read]\n"
    "  fun go(b: Bx[Id[U] val], a: A val): U64 => b.m[A val](a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    W[A ref].go(Bx[A val], recover val A end)\n";

  TEST_COMPILE(src);
}

// T2 specialises T1 with Id[A] tag, a tag for every type argument, so T1's
// guard on U32 val can't match and T2's guard doesn't shadow it. With Id[A],
// which is A itself, it does.
TEST_F(CapSeriesTest, GuardOnAliasCapSubjectNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"
    "trait T2[A: Any #any] is T1[Id[A] tag]\n"
    "  fun foo(): U32 iftype A <: Any val\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src, "verify"));
}

// The `ref` replaces the viewpoint in generic code too. So `V[T] ref` is
// `T ref`, and a box method can't return a field as one.
TEST_F(CapSeriesTest, AliasCapReplacesViewOnTypeParam)
{
  const char* src =
    "class A\n"
    "type V[X] is box->X\n"
    "class C[T: A val]\n"
    "  let f: T\n"
    "  new create(f': T) => f = f'\n"
    "  fun box get(): V[T] ref => f\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// `W[Y, Foo ref] ref` is `Foo ref`, and `y.f` isn't one for every Y.
TEST_F(CapSeriesTest, AliasCapReplacesTypeParamView)
{
  const char* src =
    "type W[A, X] is A->X\n"
    "class Foo\n"
    "  fun ref m() => None\n"
    "class Bar\n"
    "  var f: Foo ref = Foo\n"
    "primitive P\n"
    "  fun g[Y: Bar #read](y: Y): W[Y, Foo ref] ref => y.f\n"
    "  fun h(b: Bar val) => g[Bar val](b).m()\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasCapReplacesTypeParamViewWithBox)
{
  const char* src =
    "type W[A, X] is A->X\n"
    "class Foo\n"
    "class Bar\n"
    "  var f: Foo ref = Foo\n"
    "primitive P\n"
    "  fun g[Y: Bar #read](y: Y) =>\n"
    "    let w: W[Y, Foo ref] box = y.f\n"
    "    let z: Foo box = w\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, AliasCapOnViewedTypeParamThroughNestedAliasRejected)
{
  const char* src =
    "class A\n"
    "type Id[X] is X\n"
    "type V[X] is box->X\n"
    "primitive P[T: A ref]\n"
    "  fun mk(t: T): Id[V[T]] iso^ => t\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// Unfolding a recursive alias that applies a capability to itself ends.
TEST_F(CapSeriesTest, RecursiveAliasWithCapCompiles)
{
  const char* src =
    "type K[X] is (X | Array[K[X] val])\n"
    "interface Named\n"
    "  fun name(): U32\n"
    "class C[A: Named #any]\n"
    "  fun f(x: K[A] val) => None\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, GuardOnAliasSubjectWithoutCapShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"
    "trait T2[A] is T1[Id[A]]\n"
    "  fun foo(): U32 iftype A <: Any val\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// The `ref` replaces the viewpoint and the `val`, so V[A val] ref is A ref.
TEST_F(CapSeriesTest, AliasCapReplacesConcreteView)
{
  const char* src =
    "class A\n"
    "type V[X] is box->X\n"
    "primitive P\n"
    "  fun f(a: V[A val] ref): A box => a\n"
    "  fun g(a: V[A val] ref): A ref => a\n"
    "  fun h(a: A ref): V[A val] ref => a\n";

  TEST_COMPILE(src);
}

// An arrow type argument reaches an alias capability at reification. G's
// parameter is Id[X] iso; with X = box->T it is T iso, which a val isn't.
TEST_F(CapSeriesTest, AliasCapOnArrowTypeArgRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "primitive G[X: A #any]\n"
    "  fun iso_of(x: Id[X] iso): A iso^ => consume x\n"
    "primitive Sneak\n"
    "  fun go[T: A val](v: T): A iso^ => G[box->T].iso_of(v)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

// An alias nested in another alias applies its capability to the type
// parameter and is valid in a constraint and an iftype RHS.
TEST_F(CapSeriesTest, NestedAliasCapInConstraintAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type Wrap[X] is (Id[X] val | None)\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso, U: Wrap[T]](u: U) => None\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, NestedAliasCapInIftypeConditionAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type Wrap[X] is (Id[X] val | None)\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #any, U: A #any]() =>\n"
    "    iftype U <: Wrap[T] then None end\n";

  TEST_COMPILE(src);
}

// In a nominal type's type arguments, the alias is a value's type, as in any
// other type position.
TEST_F(CapSeriesTest, AliasCapInConstraintTypeArgAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A ref, U: Array[Id[T] val] ref](u: U) => None\n";

  TEST_COMPILE(src);
}

// A viewpoint in a type argument is reduced first, and the alias's
// capability replaces what it gives, so Id[this->T] ref is T ref for every
// receiver. A box method can't return its field as one.
TEST_F(CapSeriesTest, AliasCapOnThisViewTypeArgReplacesViewpoint)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "class C[T: A ref]\n"
    "  let f: T\n"
    "  new create(f': T) => f = consume f'\n"
    "  fun box get(): Id[this->T] ref => f\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasCapOnConcreteThisViewTypeArgReplacesViewpoint)
{
  const char* src =
    "type Id[X] is X\n"
    "class Foo\n"
    "class Bar\n"
    "  var f: Foo ref = Foo\n"
    "  fun box h(): Id[this->Foo ref] ref => f\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// `y.f` is a `Foo val` if Y is a `Bar val`, so it isn't a W[Y, Foo ref] ref.
TEST_F(CapSeriesTest, AliasCapReplacesViewForAssignment)
{
  const char* src =
    "type W[A, X] is A->X\n"
    "class Foo\n"
    "  fun ref m() => None\n"
    "class Bar\n"
    "  var f: Foo ref = Foo\n"
    "primitive P\n"
    "  fun g[Y: Bar #read](y: Y) =>\n"
    "    let w: W[Y, Foo ref] ref = y.f\n"
    "    w.m()\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// Without a capability on the alias, the viewpoint stays.
TEST_F(CapSeriesTest, ReceiverCheckThroughAliasWithViewpoint)
{
  const char* src =
    "type W[A, X] is A->X\n"
    "class Foo\n"
    "  fun ref m() => None\n"
    "class Bar\n"
    "  var f: Foo ref = Foo\n"
    "primitive P\n"
    "  fun g[Y: Bar #read](y: Y) =>\n"
    "    let w: W[Y, Foo ref] = y.f\n"
    "    w.m()\n";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

// An alias capability on a method guard RHS is allowed.
TEST_F(CapSeriesTest, AliasCapInMethodGuardAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "trait T1[R, Q]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype R <: (Id[Q] val | None) => 1\n";

  TEST_COMPILE(src);
}

// Unfolding an alias nested in a use of the same alias reaches the alias
// again with other type arguments, which isn't a cycle.
TEST_F(CapSeriesTest, NestedUseOfSameAliasCompiles)
{
  const char* src =
    "type Id[X] is X\n"
    "type Id2[X] is Id[X]\n"
    "class G[A: Any #any]\n"
    "  fun f(x: Id[Id[A]]) => None\n"
    "  fun g(x: Id[Id2[A]]) => None\n"
    "  fun h(x: Id[Id[A]] tag) => None\n";

  TEST_COMPILE(src);
}

// An alias whose body applies `val` to a type parameter is valid in a
// constraint even for an unconstrained type parameter.
TEST_F(CapSeriesTest, AliasBodyCapInConstraintAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type W[X] is Id[X] val\n"
    "primitive P\n"
    "  fun f[T, U: W[T]]() => None\n";

  TEST_COMPILE(src);
}

// Deeply nested alias capabilities in constraints compile in bounded time.
static std::string deep_alias(int levels)
{
  std::string t = "W";

  for(int i = 0; i < levels; i++)
    t = "L[" + t + "]";

  return t;
}

TEST_F(CapSeriesTest, DeeplyNestedAliasCapInConstraintAllowed)
{
  std::string src =
    "type L[X] is (X | None)\n"
    "primitive C\n"
    "  fun go[W: Any #any, V: " + deep_alias(20) + " val]() => None\n";

  TEST_COMPILE(src.c_str());
}

// A type alias's capability on a tuple type argument applies to each
// element, as any recorded change does. It also applies to each element of a
// tuple in a union in the alias's body.
static const char* const tuple_generic =
  "type Id[X] is X\n"
  "class Foo\n"
  "class G[X: Any #any]\n"
  "  new create() => None\n"
  "  fun f(x: Id[X] val): Any val => x\n";

TEST_F(CapSeriesTest, AliasCapAppliesToEachTupleElement)
{
  std::string src = std::string(tuple_generic) +
    "primitive P\n"
    "  fun g(a: Foo val, b: Foo val): Any val =>\n"
    "    G[(Foo ref, Foo ref)].f((a, b))\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(CapSeriesTest, AliasCapOnTupleElementsRejectsRefArgument)
{
  std::string src = std::string(tuple_generic) +
    "primitive P\n"
    "  fun g(a: Foo ref, b: Foo ref): Any val =>\n"
    "    G[(Foo ref, Foo ref)].f((a, b))\n";

  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
}

TEST_F(CapSeriesTest, AliasCapOnTupleInAliasBodyChangesElements)
{
  const char* src =
    "class Foo\n"
    "type P is ((Foo ref, Foo ref) | None)\n"
    "primitive Q\n"
    "  fun g(f: Foo ref): P val => (f, f)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// The capability applies to an actor element too: with Z = (USize, Actr tag),
// Id[Z] val is (USize val, Actr val), which an Actr tag isn't.
TEST_F(CapSeriesTest, AliasCapOnTupleWithActorElement)
{
  const char* src =
    "type Id[X] is X\n"
    "actor Actr\n"
    "primitive P\n"
    "  fun f[Z: Any #share](x: Id[Z] val) => None\n"
    "  fun g(a: Actr tag) => f[(USize, Actr tag)]((1, a))\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

// Two aliases with the same name in different packages are different
// references, so unfolding one through the other isn't a cycle.
TEST_F(CapSeriesTest, SameNamedAliasesFromTwoPackagesAreNotACycle)
{
  add_module("c", "type Id[X] is X");
  add_module("a", "use \"c\"\ntype Z is Id[Q]\ntype Q is (U8, U8)");

  const char* src =
    "use \"c\"\n"
    "use a = \"a\"\n"
    "type Q is a.Z\n"
    "primitive P\n"
    "  fun f(): Id[Q] => (1, 2)\n";

  TEST_COMPILE(src);
}

// ponylang/ponyc#7147: a receiver whose type is a viewpoint can be a tag,
// such as box->Z with Z an iso, and a field can't be read through a tag.
TEST_F(CapSeriesTest, FieldReadThroughViewOfIsoTypeParamRejected)
{
  const char* src =
    "class Foo\n"
    "  var v: U8 = 7\n"
    "class C[Z: Foo iso]\n"
    "  fun box h(b: box->Z): U8 => b.v\n";

  TEST_ERRORS_1(src, "can't read a field through box->Z iso");
}

TEST_F(CapSeriesTest, FieldReadThroughThisViewOfIsoRejected)
{
  // In a box method, this->Foo iso is a tag, which a caller can pass.
  const char* src =
    "class Foo\n"
    "  var v: U8 = 7\n"
    "class C\n"
    "  fun box h(b: this->Foo iso): U8 => b.v\n";

  TEST_ERRORS_1(src, "can't read a field through this->Foo iso");
}

TEST_F(CapSeriesTest, FieldReadThroughReadableViewAllowed)
{
  const char* src =
    "class Foo\n"
    "  var v: U8 = 7\n"
    "class C[Z: Foo ref]\n"
    "  fun box h(b: box->Z, c: this->Foo ref): U8 => b.v + c.v\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, FieldReadThroughAliasToViewOfIsoRejected)
{
  const char* src =
    "type V[X] is box->X\n"
    "class Foo\n"
    "  var v: U8 = 7\n"
    "class C[Z: Foo iso]\n"
    "  fun box h(b: V[Z]): U8 => b.v\n";

  TEST_ERRORS_1(src, "can't read a field through V[Z iso]");
}

TEST_F(CapSeriesTest, FieldReadThroughViewOfSendTypeParamRejected)
{
  // box->Z with Z #send has no single upper bound, and Z can be an iso.
  const char* src =
    "class Foo\n"
    "  var v: U8 = 7\n"
    "class C[Z: Foo #send]\n"
    "  fun box h(b: box->Z): U8 => b.v\n";

  TEST_ERRORS_1(src, "can't read a field through box->Z #send");
}

// In a box method an iso field is a tag, so its fields can't be read, though
// the read is safe. ponylang/ponyc#7152 tracks accepting it.
TEST_F(CapSeriesTest, FieldReadThroughIsoFieldInBoxMethodRejected)
{
  const char* src =
    "class Foo\n"
    "  var v: U8 = 7\n"
    "class C\n"
    "  var f: Foo iso = Foo\n"
    "  fun box h(): U8 => f.v\n";

  TEST_ERRORS_1(src, "can't read a field through this->Foo iso");
}


// ponylang/ponyc#7865: aliasing and ephemerality changes between chained
// viewpoint adaptations must be preserved when replaying recorded changes.

// Aliased[iso->A ref] is A tag, so viewing it through iso^ stays A tag.
TEST_F(CapSeriesTest, ChainedViewAliasedIsoRejected)
{
  std::string src = std::string(class_a) +
    "type Aliased[X: Any #any] is X!\n"
    "class Outer\n"
    "  var f: Aliased[iso->A ref]\n"
    "  new create(t: A tag) => f = t\n"
    "primitive P\n"
    "  fun mutate_val[T: Outer iso](o: T) =>\n"
    "    ((consume o).f).set(1)\n";

  TEST_ERRORS_1(src.c_str(), "receiver type is not a subtype of target type");
}

// Aliased[trn->A ref] is A box, so T^-> yields val, iso-> yields tag, and
// trn-> yields box.
TEST_F(CapSeriesTest, ChainedViewAliasedTrnAdaptsAsBox)
{
  std::string ok_src = std::string(class_a) +
    "type Aliased[X: Any #any] is X!\n"
    "class Outer\n"
    "  var f: Aliased[trn->A ref]\n"
    "  new create(b: A box) => f = b\n"
    "primitive P\n"
    "  fun eph_iso[T: Outer iso](o: T): A val => (consume o).f\n"
    "  fun eph_trn[T: Outer trn](o: T): A val => (consume o).f\n"
    "  fun non_eph_iso[T: Outer iso](o: T): A tag => o.f\n"
    "  fun non_eph_trn[T: Outer trn](o: T): A box => o.f\n";

  TEST_COMPILE(ok_src.c_str());

  std::string bad_src = std::string(class_a) +
    "type Aliased[X: Any #any] is X!\n"
    "class Outer\n"
    "  var f: Aliased[trn->A ref]\n"
    "  new create(b: A box) => f = b\n"
    "primitive P\n"
    "  fun bad_iso[T: Outer iso](o: T): A iso^ => (consume o).f\n"
    "  fun bad_trn[T: Outer trn](o: T): A trn^ => (consume o).f\n"
    "  fun bad_non_eph_iso[T: Outer iso](o: T): A box => o.f\n";

  TEST_ERRORS_3(bad_src.c_str(),
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type");
}

// Non-generic alias IsoA! viewed through T^-> stays A tag.
TEST_F(CapSeriesTest, ChainedViewDirectAliasIsoARejected)
{
  std::string src = std::string(class_a) +
    "type IsoA is iso->A ref\n"
    "class Outer\n"
    "  var f: IsoA!\n"
    "  new create(t: A tag) => f = t\n"
    "primitive P\n"
    "  fun bad[T: Outer iso](o: T): A iso^ => (consume o).f\n";

  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

// A same-cap conversion on a concrete nominal with a trailing view terminates
// the trailing view run so later ephemerality updates apply to the conversion.
TEST_F(CapSeriesTest, ConcreteSameCapConversionTerminatesTrailingView)
{
  const char* base =
    "class Box1\n"
    "  var s: String ref = String\n"
    "primitive P\n"
    "  fun f(b: Box1 iso) =>\n"
    "    let x = b.s\n"
    "    None\n";

  TEST_COMPILE(base);

  ast_t* s_type = ast_dup(type_of("x"));
  ASSERT_NE((void*)NULL, s_type);
  ASSERT_EQ(TK_NOMINAL, ast_id(s_type));
  type_replace_cap(s_type, TK_REF);
  type_set_eph(s_type, TK_NONE);
  type_view(s_type, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, s_type);
  ASSERT_TRUE(cap_series_ends_in_view(s_type));
  ASSERT_EQ(TK_ISO, type_cap(s_type));

  type_convert(s_type, CAPENTRY_CONSUME, TK_ISO, TK_ISO, TK_NONE, TK_NONE,
    s_type);
  ASSERT_FALSE(cap_series_ends_in_view(s_type));
  ASSERT_EQ(TK_ISO, type_cap(s_type));
  type_set_eph(s_type, TK_ALIASED);

  type_view(s_type, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_EPHEMERAL,
    TK_ALIASED, s_type);
  ASSERT_EQ(TK_TAG, type_cap(s_type));
  ASSERT_EQ(TK_NONE, type_eph(s_type));
  ast_free_unattached(s_type);
}

// Aliasing an ephemeral viewed nominal drops ^ before a subsequent iso-> view.
TEST_F(CapSeriesTest, StripEphemeralBetweenViewsStaysNonEphemeral)
{
  const char* ok_src =
    "type Eph[X: Any #any] is X^\n"
    "type Aliased[X: Any #any*] is X!\n"
    "class Outer\n"
    "  var f: Aliased[Eph[iso->String ref]]\n"
    "  new create(s: String iso) => f = consume s\n"
    "primitive P\n"
    "  fun ok[T: Outer iso](o: T): String tag => o.f\n";

  TEST_COMPILE(ok_src);

  const char* base =
    "primitive P\n"
    "  fun f(s: String ref) => None\n";

  TEST_COMPILE(base);

  ast_t* t = ast_dup(type_of("s"));
  ASSERT_NE((void*)NULL, t);
  type_view(t, CAPENTRY_VIEW_UPPER, TK_ISO, TK_EPHEMERAL, TK_ISO, TK_EPHEMERAL,
    TK_NONE, t);
  ast_t* ta = alias(t, &opt);
  ASSERT_NE(t, ta);
  ASSERT_EQ(TK_NONE, type_eph(ta));
  type_view(ta, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, ta);
  token_id r_cap = TK_NONE, r_eph = TK_NONE;
  ASSERT_TRUE(cap_series_replay(ta, TK_REF, TK_NONE, &r_cap, &r_eph));
  ASSERT_EQ(TK_ISO, r_cap);
  ASSERT_EQ(TK_NONE, r_eph);
  ast_free_unattached(ta);
  ast_free_unattached(t);

  const char* bad_src =
    "type Eph[X: Any #any] is X^\n"
    "type Aliased[X: Any #any*] is X!\n"
    "class Outer\n"
    "  var f: Aliased[Eph[iso->String ref]]\n"
    "  new create(s: String iso) => f = consume s\n"
    "primitive P\n"
    "  fun bad[T: Outer iso](o: T): String iso^ => o.f\n";

  TEST_ERRORS_1(bad_src, "function body isn't the result type");
}

// Consuming between views preserves ^ across a subsequent non-ephemeral iso->.
TEST_F(CapSeriesTest, ConsumeBetweenViewsPreservesEphemeral)
{
  const char* base =
    "primitive P\n"
    "  fun f(s: String ref) => None\n";

  TEST_COMPILE(base);

  ast_t* t = ast_dup(type_of("s"));
  ASSERT_NE((void*)NULL, t);
  type_view(t, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, t);
  ast_t* c = consume_type(t, TK_NONE, true, t, &opt);
  ASSERT_NE((void*)NULL, c);
  ASSERT_EQ(TK_EPHEMERAL, type_eph(c));

  type_view(c, CAPENTRY_VIEW_UPPER, TK_ISO, TK_EPHEMERAL, TK_ISO, TK_NONE,
    TK_EPHEMERAL, c);
  token_id r_cap = TK_NONE;
  token_id r_eph = TK_NONE;
  ASSERT_TRUE(cap_series_replay(c, TK_REF, TK_NONE, &r_cap, &r_eph));
  ASSERT_EQ(TK_ISO, r_cap);
  ASSERT_EQ(TK_EPHEMERAL, r_eph);

  ast_free_unattached(c);
  ast_free_unattached(t);
}

// An aliased constraint union member under a viewpoint preserves its starting
// aliasing and cannot become String iso^.
TEST_F(CapSeriesTest, ConstraintUnionAliasedIsoMemberUnderViewRejected)
{
  const char* ok_src =
    "type Aliased[Y: Any #any] is Y!\n"
    "class Outer[X: (Aliased[String iso] | String iso)]\n"
    "  var f: X\n"
    "  new create(x: X) => f = consume x\n"
    "primitive P\n"
    "  fun ok[X: (Aliased[String iso] | String iso),\n"
    "    T: Outer[X] iso](o: T): String tag =>\n"
    "    (consume o).f\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "type Aliased[Y: Any #any] is Y!\n"
    "class Outer[X: (Aliased[String iso] | String iso)]\n"
    "  var f: X\n"
    "  new create(x: X) => f = consume x\n"
    "primitive P\n"
    "  fun forge[X: (Aliased[String iso] | String iso),\n"
    "    T: Outer[X] iso](o: T): String iso^ =>\n"
    "    (consume o).f\n";

  TEST_ERRORS_1(bad_src, "function body isn't the result type");
}

// An aliased type parameter with a union constraint viewed through T^->
// preserves ! on its iso member.
TEST_F(CapSeriesTest, ConstraintUnionWithAliasedTypeParamUnderViewRejected)
{
  const char* ok_src =
    "class Outer[X: (String iso | U64)]\n"
    "  var f: X!\n"
    "  new create(x: X!) => f = x\n"
    "primitive P\n"
    "  fun ok[X: (String iso | U64),\n"
    "    T: Outer[X] iso](o: T): (String tag | U64) =>\n"
    "    (consume o).f\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class Outer[X: (String iso | U64)]\n"
    "  var f: X!\n"
    "  new create(x: X!) => f = x\n"
    "primitive P\n"
    "  fun bad[X: (String iso | U64),\n"
    "    T: Outer[X] iso](o: T): (String iso^ | U64) =>\n"
    "    (consume o).f\n";

  TEST_ERRORS_1(bad_src, "function body isn't the result type");
}

// When the start capability becomes known, the recorded `!` and `^` stay only
// if a type argument can be ephemeral.
TEST_F(CapSeriesTest, ModifiersAfterTheStartCapabilityIsKnown)
{
  const char* base =
    "primitive P\n"
    "  fun f[T: Any #send, S: Any #send*, A: Any #any*](a: T, b: S, c: A) =>\n"
    "    None\n";

  TEST_COMPILE(base);

  const struct
  {
    const char* param;
    cap_eph_op_t first;
    cap_eph_op_t second;
    token_id cap;
    bool recorded;
    token_id eph;
  } rows[] =
  {
    // `!` and then `!`.
    {"a", CAP_EPH_ALIAS, CAP_EPH_ALIAS, TK_ISO, false, TK_ALIASED},
    {"a", CAP_EPH_ALIAS, CAP_EPH_ALIAS, TK_CAP_ANY, false, TK_ALIASED},
    {"a", CAP_EPH_ALIAS, CAP_EPH_ALIAS, TK_CAP_ANY_STAR, true, TK_NONE},
    {"a", CAP_EPH_ALIAS, CAP_EPH_ALIAS, TK_CAP_SEND_STAR, true, TK_NONE},
    // `!` and then `^`. A trn! is a box, and a `^` doesn't change that.
    {"a", CAP_EPH_ALIAS, CAP_EPH_CONSUME, TK_TRN, false, TK_ALIASED},
    {"a", CAP_EPH_ALIAS, CAP_EPH_CONSUME, TK_CAP_ANY_STAR, true, TK_NONE},
    // `^` and then `!`.
    {"a", CAP_EPH_CONSUME, CAP_EPH_ALIAS, TK_CAP_SEND, false, TK_NONE},
    {"a", CAP_EPH_CONSUME, CAP_EPH_ALIAS, TK_CAP_SEND_STAR, true, TK_NONE},
    // The declared type parameter can be an iso^, so `cap` can be the
    // capability of a condition that a type argument doesn't meet.
    {"b", CAP_EPH_ALIAS, CAP_EPH_ALIAS, TK_ISO, true, TK_NONE},
    {"b", CAP_EPH_CONSUME, CAP_EPH_ALIAS, TK_ISO, true, TK_NONE},
    {"c", CAP_EPH_ALIAS, CAP_EPH_ALIAS, TK_TRN, true, TK_NONE},
    {"c", CAP_EPH_ALIAS, CAP_EPH_CONSUME, TK_ISO, true, TK_NONE}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(&row - rows);
    ast_t* t = ast_dup(type_of(row.param));
    ast_setid(ast_childidx(t, 1), TK_NONE);
    type_set_eph(t, TK_NONE);
    type_record_eph(t, row.first, t);
    type_record_eph(t, row.second, t);
    ASSERT_TRUE(cap_series_eph_only(t));

    type_set_start_cap(t, row.cap);
    ASSERT_EQ(row.cap, type_start_cap(t));
    ASSERT_EQ(row.recorded, cap_series_eph_only(t));

    if(!row.recorded)
    {
      ASSERT_TRUE(cap_series_empty(t));
      ASSERT_EQ(row.eph, type_eph(t));
    }

    ast_free_unattached(t);
  }
}

// Every sequence of up to three steps. Two of the four kinds of step stand for
// both a `!` and a `^`, as a step in a type alias can.
TEST_F(CapSeriesTest, ModifiersOfATypeParameterThatHasNoCapabilityYet)
{
  const char* base =
    "primitive P\n"
    "  fun f[T: Any #send](a: T) => None\n";

  TEST_COMPILE(base);

  const struct
  {
    cap_eph_op_t op;
    const char* text;
  } steps[] =
  {
    {CAP_EPH_ALIAS, "!"},
    {CAP_EPH_CONSUME, "^"},
    {CAP_EPH_ALIAS_KEEP_EPH, "(!^)"},
    {CAP_EPH_STRIP, "(^!)"}
  };

  const token_id inputs[] = {TK_EPHEMERAL, TK_NONE, TK_ALIASED};
  int total = 4;

  for(int len = 1; len <= 3; len++, total *= 4)
  {
    for(int index = 0; index < total; index++)
    {
      // Start with nothing on the type parameter, and with the first step
      // written on it if it is a single `!` or `^`.
      for(bool written_first : {false, true})
      {
        ast_t* t = ast_dup(type_of("a"));
        ast_setid(ast_childidx(t, 1), TK_NONE);
        type_set_eph(t, TK_NONE);

        token_id expected[] = {TK_EPHEMERAL, TK_NONE, TK_ALIASED};
        std::string text;
        int rest = index;

        for(int i = 0; i < len; i++, rest /= 4)
        {
          cap_eph_op_t op = steps[rest % 4].op;
          text += steps[rest % 4].text;
          ASSERT_TRUE(type_must_record_eph(t));

          if(written_first && (i == 0) && (op == CAP_EPH_ALIAS))
            type_set_eph(t, TK_ALIASED);
          else if(written_first && (i == 0) && (op == CAP_EPH_CONSUME))
            type_set_eph(t, TK_EPHEMERAL);
          else
            type_record_eph(t, op, t);

          for(token_id& eph : expected)
            eph = cap_apply_eph(TK_ISO, eph, op);
        }

        SCOPED_TRACE(text);
        token_id written = TK_NONE;

        for(token_id eph : {TK_ALIASED, TK_EPHEMERAL})
        {
          bool same = true;

          for(size_t i = 0; i < 3; i++)
            same = same && (expected[i] ==
              cap_apply_eph(TK_ISO, inputs[i], cap_eph_op(eph)));

          if(same)
            written = eph;
        }

        if(written != TK_NONE)
        {
          ASSERT_TRUE(cap_series_empty(t));
          ASSERT_EQ(written, type_eph(t));
        } else {
          token_id result[] = {TK_NONE, TK_NONE, TK_NONE};
          ASSERT_TRUE(cap_series_eph_only(t));
          cap_series_eph_triple(t, NULL, &result[0], &result[1], &result[2]);

          for(size_t i = 0; i < 3; i++)
            ASSERT_EQ(expected[i], result[i]);
        }

        ast_free_unattached(t);
      }
    }
  }
}

// Split replay applies intermediate ephemerality between capability-set views.
TEST_F(CapSeriesTest, ReplaySplitHonorsIntermediateEphemerality)
{
  const char* base =
    "class X\n"
    "primitive P\n"
    "  fun f(x: X trn) => None\n";

  TEST_COMPILE(base);

  ast_t* t = ast_dup(type_of("x"));
  ASSERT_NE((void*)NULL, t);
  type_view(t, CAPENTRY_VIEW_LOWER, TK_BOX, TK_NONE, TK_CAP_READ, TK_NONE,
    TK_NONE, t);
  type_apply_eph(t, CAP_EPH_ALIAS, t);
  type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
    TK_ALIASED, t);

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  ASSERT_TRUE(cap_series_replay_split(t, {TK_TRN, TK_NONE}, caps, ephs,
    &count));
  ASSERT_EQ(1, count);
  ASSERT_EQ(TK_VAL, caps[0]);
  ASSERT_EQ(TK_NONE, ephs[0]);

  ast_free_unattached(t);
}

// Verify every cap_eph_op_t transition across all three input ephemeralities
// and a non-tracking cap, cap_entry_snprint output, and canonical fixed point.
TEST_F(CapSeriesTest, CapSeriesEphOpsCanonicalAndPrint)
{
  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_ISO, TK_EPHEMERAL, CAP_EPH_ALIAS));
  ASSERT_EQ(TK_ALIASED, cap_apply_eph(TK_ISO, TK_NONE, CAP_EPH_ALIAS));
  ASSERT_EQ(TK_ALIASED, cap_apply_eph(TK_ISO, TK_ALIASED, CAP_EPH_ALIAS));
  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_VAL, TK_NONE, CAP_EPH_ALIAS));

  ASSERT_EQ(TK_EPHEMERAL,
    cap_apply_eph(TK_ISO, TK_EPHEMERAL, CAP_EPH_ALIAS_KEEP_EPH));
  ASSERT_EQ(TK_ALIASED,
    cap_apply_eph(TK_ISO, TK_NONE, CAP_EPH_ALIAS_KEEP_EPH));
  ASSERT_EQ(TK_ALIASED,
    cap_apply_eph(TK_ISO, TK_ALIASED, CAP_EPH_ALIAS_KEEP_EPH));
  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_VAL, TK_NONE, CAP_EPH_ALIAS_KEEP_EPH));

  ASSERT_EQ(TK_EPHEMERAL, cap_apply_eph(TK_ISO, TK_EPHEMERAL, CAP_EPH_CONSUME));
  ASSERT_EQ(TK_EPHEMERAL, cap_apply_eph(TK_ISO, TK_NONE, CAP_EPH_CONSUME));
  ASSERT_EQ(TK_ALIASED, cap_apply_eph(TK_ISO, TK_ALIASED, CAP_EPH_CONSUME));
  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_VAL, TK_NONE, CAP_EPH_CONSUME));

  ASSERT_EQ(TK_EPHEMERAL, cap_apply_eph(TK_ISO, TK_EPHEMERAL, CAP_EPH_UNALIAS));
  ASSERT_EQ(TK_EPHEMERAL, cap_apply_eph(TK_ISO, TK_NONE, CAP_EPH_UNALIAS));
  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_ISO, TK_ALIASED, CAP_EPH_UNALIAS));
  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_VAL, TK_NONE, CAP_EPH_UNALIAS));

  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_ISO, TK_EPHEMERAL, CAP_EPH_STRIP));
  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_ISO, TK_NONE, CAP_EPH_STRIP));
  ASSERT_EQ(TK_ALIASED, cap_apply_eph(TK_ISO, TK_ALIASED, CAP_EPH_STRIP));
  ASSERT_EQ(TK_NONE, cap_apply_eph(TK_VAL, TK_NONE, CAP_EPH_STRIP));

  const char* base =
    "primitive P\n"
    "  fun f[T: Any #send](a: T) => None\n";

  TEST_COMPILE(base);

  ast_t* tp_a = type_of("a");
  ASSERT_NE((void*)NULL, tp_a);

  const struct
  {
    cap_eph_op_t op;
    const char* printed;
  } ops[] = {
    { CAP_EPH_ALIAS, "(capentry eph alias)" },
    { CAP_EPH_ALIAS_KEEP_EPH, "(capentry eph alias-keep-eph)" },
    { CAP_EPH_CONSUME, "(capentry eph consume)" },
    { CAP_EPH_UNALIAS, "(capentry eph unalias)" },
    { CAP_EPH_STRIP, "(capentry eph strip)" }
  };

  for(size_t i = 0; i < (sizeof(ops) / sizeof(ops[0])); i++)
  {
    ast_t* t = ast_dup(tp_a);
    type_view(t, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_EPHEMERAL, TK_ISO,
      TK_EPHEMERAL, TK_NONE, t);
    type_apply_eph(t, ops[i].op, t);
    ast_t* cap = ast_childidx(t, 1);
    ast_t* ent = ast_sibling(ast_sibling(ast_child(cap)));
    ASSERT_NE((void*)NULL, ent);
    char buf[128];
    cap_entry_snprint(buf, sizeof(buf), ent);
    ASSERT_STREQ(ops[i].printed, buf);
    ast_free_unattached(t);
  }

  // Check all 1- to 3-op sequences against step-by-step replay.
  {
    const cap_eph_op_t all_ops[] = {
      CAP_EPH_ALIAS, CAP_EPH_ALIAS_KEEP_EPH, CAP_EPH_CONSUME,
      CAP_EPH_UNALIAS, CAP_EPH_STRIP
    };
    const size_t n_ops = sizeof(all_ops) / sizeof(all_ops[0]);

    for(size_t len = 1; len <= 3; len++)
    {
      size_t total = 1;
      for(size_t k = 0; k < len; k++)
        total *= n_ops;

      for(size_t idx = 0; idx < total; idx++)
      {
        token_id expected[3] = { TK_EPHEMERAL, TK_NONE, TK_ALIASED };
        cap_eph_op_t seq_ops[3];
        size_t tmp = idx;

        for(size_t k = 0; k < len; k++)
        {
          seq_ops[k] = all_ops[tmp % n_ops];
          tmp /= n_ops;

          for(size_t s = 0; s < 3; s++)
            expected[s] = cap_apply_eph(TK_ISO, expected[s], seq_ops[k]);
        }

        const token_id view_ephs[2] = { TK_EPHEMERAL, TK_NONE };

        for(size_t v = 0; v < 2; v++)
        {
          ast_t* seq = ast_dup(tp_a);
          type_view(seq, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, view_ephs[v],
            TK_ISO, view_ephs[v], TK_NONE, seq);

          for(size_t k = 0; k < len; k++)
            type_apply_eph(seq, seq_ops[k], seq);

          ast_t* cap = ast_childidx(seq, 1);
          size_t eph_count = 0;
          for(ast_t* e = ast_sibling(ast_sibling(ast_child(cap))); e != NULL;
            e = ast_sibling(e))
            eph_count++;
          ASSERT_LE(eph_count, 2u);

          token_id rc = TK_NONE, re = TK_NONE;
          ASSERT_TRUE(cap_series_replay(seq, TK_ISO, TK_NONE, &rc, &re));
          ASSERT_EQ(TK_ISO, rc);
          ASSERT_EQ(expected[v], re);

          if(v == 0)
          {
            for(size_t next = 0; next < n_ops; next++)
            {
              bool changes = false;
              for(size_t s = 0; s < 3; s++)
              {
                if(cap_apply_eph(TK_ISO, expected[s], all_ops[next]) !=
                  expected[s])
                  changes = true;
              }
              ASSERT_EQ(!changes, cap_series_eph_is_noop(seq, all_ops[next]));
            }
          }

          ast_free_unattached(seq);
        }

        // Check `!` input by starting from iso->iso + CAP_EPH_ALIAS.
        ast_t* seq_a = ast_dup(tp_a);
        type_view(seq_a, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_NONE, TK_ISO,
          TK_NONE, TK_NONE, seq_a);
        type_apply_eph(seq_a, CAP_EPH_ALIAS, seq_a);
        for(size_t k = 0; k < len; k++)
          type_apply_eph(seq_a, seq_ops[k], seq_a);

        token_id rc = TK_NONE, re = TK_NONE;
        ASSERT_TRUE(cap_series_replay(seq_a, TK_ISO, TK_NONE, &rc, &re));
        ASSERT_EQ(TK_ISO, rc);
        ASSERT_EQ(expected[2], re);
        ast_free_unattached(seq_a);
      }
    }
  }

  // Repeated aliasing reaches a canonical fixed point without growing the AST.
  ast_t* t = ast_dup(tp_a);
  type_view(t, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_EPHEMERAL, TK_ISO,
    TK_EPHEMERAL, TK_NONE, t);
  ast_t* a1 = alias(t, &opt);
  ast_t* a2 = alias(a1, &opt);
  ast_t* a3 = alias(a2, &opt);
  ASSERT_EQ(a2, a3);
  ASSERT_TRUE(cap_series_equal(a2, a3));
  ast_free_unattached(a2);
  ast_free_unattached(a1);
  ast_free_unattached(t);

  // Recursive generic type alias Rec[X!] terminates on a trailing-view type.
  const char* rec_src =
    "class Holder\n"
    "type IsoHolder is iso->Holder ref\n"
    "type Rec[X: Any #any] is (X! | Array[Rec[X!]] box)\n"
    "primitive P\n"
    "  fun wrap[U: Any #any](u: U): Rec[U] => u\n"
    "  fun ok(x: IsoHolder): Bool =>\n"
    "    let r = wrap[IsoHolder](consume x)\n"
    "    match r | let _: Holder tag => true else false end\n";

  TEST_COMPILE(rec_src);
}

static std::vector<uint32_t>* g_fp_sink = NULL;
static void collect_fp_u32(uint32_t v)
{
  g_fp_sink->push_back(v);
}

// Appending a series preserves starting ephemerality across conversion-ending
// and non-conversion destinations, and distinct start ephemeralities compare
// unequal and fingerprint distinctly.
TEST_F(CapSeriesTest, CapSeriesAppendStartEphEqualAndFingerprint)
{
  const char* base =
    "primitive P\n"
    "  fun f[T: Any #send](a: T, b: T!, c: T^) => None\n";

  TEST_COMPILE(base);

  ast_t* tp_a = type_of("a");
  ast_t* tp_b = type_of("b");
  ast_t* tp_c = type_of("c");
  ASSERT_NE((void*)NULL, tp_a);
  ASSERT_NE((void*)NULL, tp_b);
  ASSERT_NE((void*)NULL, tp_c);

  // Conversion-ending dst with TK_NONE start_eph keeps ^ on dst.
  {
    ast_t* dst = ast_dup(tp_a);
    type_convert(dst, CAPENTRY_RECOVER, TK_ISO, TK_ISO, TK_NONE, TK_NONE, dst);
    type_set_eph(dst, TK_EPHEMERAL);

    ast_t* src_v = ast_dup(tp_a);
    type_view(src_v, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_NONE, TK_ISO,
      TK_NONE, TK_NONE, src_v);

    ASSERT_TRUE(cap_series_append(dst, src_v));
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(dst, TK_VAL, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_EPHEMERAL, e);

    ast_free_unattached(dst);
    ast_free_unattached(src_v);
  }

  // Conversion-ending dst with TK_ALIASED start_eph folds ! onto dst's ^.
  {
    ast_t* dst = ast_dup(tp_a);
    type_convert(dst, CAPENTRY_RECOVER, TK_ISO, TK_ISO, TK_NONE, TK_NONE, dst);
    type_set_eph(dst, TK_EPHEMERAL);

    ast_t* src_v = ast_dup(tp_b);
    type_view(src_v, CAPENTRY_VIEW_UPPER, TK_CAP_SHARE, TK_NONE, TK_ISO,
      TK_NONE, TK_ALIASED, src_v);

    ASSERT_TRUE(cap_series_append(dst, src_v));
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(dst, TK_VAL, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_NONE, e);

    ast_free_unattached(dst);
    ast_free_unattached(src_v);
  }

  // Conversion-ending dst with TK_EPHEMERAL start_eph lifts _ to ^.
  {
    ast_t* dst = ast_dup(tp_a);
    type_convert(dst, CAPENTRY_RECOVER, TK_ISO, TK_ISO, TK_NONE, TK_NONE, dst);
    type_set_eph(dst, TK_NONE);

    ast_t* src_v = ast_dup(tp_c);
    type_view(src_v, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_EPHEMERAL, TK_ISO,
      TK_NONE, TK_EPHEMERAL, src_v);

    ASSERT_TRUE(cap_series_append(dst, src_v));
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(dst, TK_VAL, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_EPHEMERAL, e);

    ast_free_unattached(dst);
    ast_free_unattached(src_v);
  }

  // Conversion-ending dst with a src that carries leading CAPENTRY_EPH entries.
  {
    ast_t* src_v = ast_dup(tp_b);
    type_view(src_v, CAPENTRY_VIEW_UPPER, TK_CAP_SHARE, TK_NONE, TK_ISO,
      TK_NONE, TK_ALIASED, src_v);
    ast_t* src_leading = ast_dup(tp_a);
    ASSERT_TRUE(cap_series_append(src_leading, src_v));

    ast_t* dst = ast_dup(tp_a);
    type_convert(dst, CAPENTRY_RECOVER, TK_ISO, TK_ISO, TK_NONE, TK_NONE, dst);
    type_set_eph(dst, TK_EPHEMERAL);

    ASSERT_TRUE(cap_series_append(dst, src_leading));
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(dst, TK_VAL, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_NONE, e);

    ast_free_unattached(dst);
    ast_free_unattached(src_leading);
    ast_free_unattached(src_v);
  }

  // Non-conversion dst with TK_EPHEMERAL start_eph records CAP_EPH_CONSUME.
  {
    ast_t* src_v = ast_dup(tp_c);
    type_view(src_v, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_EPHEMERAL, TK_ISO,
      TK_NONE, TK_EPHEMERAL, src_v);

    ast_t* dst = ast_dup(tp_a);
    ASSERT_TRUE(cap_series_append(dst, src_v));
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(dst, TK_ISO, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_EPHEMERAL, e);

    ast_free_unattached(dst);
    ast_free_unattached(src_v);
  }

  // Trailing-view dst receiving a src with leading CAPENTRY_EPH entries folds
  // them canonically onto dst's trailing CAPENTRY_EPH run.
  {
    ast_t* src_v = ast_dup(tp_b);
    type_view(src_v, CAPENTRY_VIEW_UPPER, TK_CAP_SHARE, TK_NONE, TK_REF,
      TK_NONE, TK_ALIASED, src_v);
    ast_t* src_leading = ast_dup(tp_a);
    ASSERT_TRUE(cap_series_append(src_leading, src_v));

    ast_t* dst = ast_dup(tp_a);
    type_view(dst, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_EPHEMERAL, TK_ISO,
      TK_EPHEMERAL, TK_NONE, dst);
    type_apply_eph(dst, CAP_EPH_ALIAS, dst);

    ASSERT_TRUE(cap_series_append(dst, src_leading));
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(dst, TK_ISO, TK_NONE, &c, &e));
    ASSERT_EQ(TK_TAG, c);
    ASSERT_EQ(TK_NONE, e);

    ast_free_unattached(dst);
    ast_free_unattached(src_leading);
    ast_free_unattached(src_v);
  }

  // Two series differing only in CAPENTRY_START's start_eph compare unequal,
  // fingerprint distinctly, and format start_eph in cap_entry_snprint.
  {
    ast_t* view_src = ast_dup(tp_a);
    type_view(view_src, CAPENTRY_VIEW_UPPER, TK_CAP_SHARE, TK_NONE, TK_VAL,
      TK_NONE, TK_NONE, view_src);

    ast_t* s_plain = ast_dup(tp_a);
    ast_t* s_aliased = ast_dup(tp_b);
    ASSERT_TRUE(cap_series_append(s_plain, view_src));
    ASSERT_TRUE(cap_series_append(s_aliased, view_src));

    ASSERT_EQ(TK_NONE, type_start_eph(s_plain));
    ASSERT_EQ(TK_ALIASED, type_start_eph(s_aliased));
    ASSERT_FALSE(cap_series_equal(s_plain, s_aliased));

    std::vector<uint32_t> fp_plain;
    std::vector<uint32_t> fp_aliased;
    g_fp_sink = &fp_plain;
    cap_series_fingerprint(s_plain, collect_fp_u32);
    g_fp_sink = &fp_aliased;
    cap_series_fingerprint(s_aliased, collect_fp_u32);
    g_fp_sink = NULL;
    ASSERT_NE(fp_plain, fp_aliased);

    char buf[128];
    cap_entry_snprint(buf, sizeof(buf), ast_child(ast_childidx(s_plain, 1)));
    ASSERT_STREQ("(capentry start ->#send)", buf);
    cap_entry_snprint(buf, sizeof(buf), ast_child(ast_childidx(s_aliased, 1)));
    ASSERT_STREQ("(capentry start ->#send!)", buf);

    ast_free_unattached(view_src);
    ast_free_unattached(s_plain);
    ast_free_unattached(s_aliased);
  }
}

// Consuming an iso->T! parameter cannot satisfy iso->T, while iso->T can.
TEST_F(CapSeriesTest, CapSeriesCompareStartEphAliased)
{
  const char* ok_src =
    "primitive P\n"
    "  fun ok[T: Any #any](x: iso->T): iso->T => consume x\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "primitive P\n"
    "  fun bad[T: Any #any](x: iso->T!): iso->T => consume x\n";

  TEST_ERRORS_1(bad_src, "function body isn't the result type");
}

// Narrowing a trailing-view aliased T via type_set_start_cap synchronizes
// type_eph so consume val cannot bypass the recorded aliasing.
TEST_F(CapSeriesTest, IftypeNarrowingSynchronizesAliasedTrailingViewEph)
{
  const char* base =
    "class Holder\n"
    "primitive P\n"
    "  fun f[T: Holder #any](a: T) => None\n";

  TEST_COMPILE(base);

  ast_t* t = ast_dup(type_of("a"));
  type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_EPHEMERAL,
    TK_NONE, t);
  type_apply_eph(t, CAP_EPH_ALIAS, t);
  type_apply_eph(t, CAP_EPH_ALIAS, t);

  type_set_start_cap(t, TK_REF);
  ASSERT_EQ(TK_ISO, type_cap(t));
  ASSERT_EQ(TK_ALIASED, type_eph(t));
  ASSERT_EQ((void*)NULL, consume_type(t, TK_VAL, false, t, &opt));

  ast_free_unattached(t);
}

// Narrowing a viewed type parameter with start_eph == ! preserves start_eph
// in CAPENTRY_START across type_set_start_cap.
TEST_F(CapSeriesTest, IftypePreservesStartEphOnAliasedViewedTypeParam)
{
  const char* base =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #send](a: T) => None\n";

  TEST_COMPILE(base);

  ast_t* t = ast_dup(type_of("a"));
  type_set_eph(t, TK_ALIASED);
  type_view(t, CAPENTRY_VIEW_UPPER, TK_CAP_SHARE, TK_NONE, TK_ISO, TK_NONE,
    TK_ALIASED, t);
  ASSERT_EQ(TK_ALIASED, type_start_eph(t));

  type_set_start_cap(t, TK_ISO);
  ASSERT_EQ(TK_ALIASED, type_start_eph(t));
  ASSERT_EQ(TK_TAG, type_cap(t));
  ASSERT_EQ(TK_NONE, type_eph(t));

  ast_free_unattached(t);
}

// A #any* or #send* has no ephemerality of its own. When the recorded start is
// ephemeral, the start becomes the set without iso^, and stays ephemeral.
TEST_F(CapSeriesTest, SetStartCapStarKeepsStartEph)
{
  const char* src =
    "class C1\n"
    "class C2[A: C1 #any]\n"
    "  fun z(t: A) => None\n";
  TEST_COMPILE(src);

  for(auto caps : {std::make_pair(TK_CAP_ANY_STAR, TK_CAP_ANY),
    std::make_pair(TK_CAP_SEND_STAR, TK_CAP_SEND)})
  {
    ast_t* t = ast_dup(type_of("t"));
    type_set_eph(t, TK_EPHEMERAL);
    type_convert(t, CAPENTRY_CONSUME, TK_TAG, TK_NONE, TK_NONE, TK_NONE, t);
    ASSERT_EQ(TK_EPHEMERAL, type_start_eph(t));

    type_set_start_cap(t, caps.first);
    ASSERT_EQ(caps.second, type_start_cap(t));
    ASSERT_EQ(TK_EPHEMERAL, type_start_eph(t));
    ASSERT_EQ(TK_TAG, type_cap(t));
    ast_free_unattached(t);
  }
}

// Case-splitting a viewed type parameter preserves post-view ephemerality on
// each split without pre-aliasing the split capability before the view.
TEST_F(CapSeriesTest, CaseSplitViewedTypeParamPreservesPostViewEph)
{
  const char* base =
    "class Holder\n"
    "primitive P\n"
    "  fun f[T: Holder #send, U: (Holder ref | Holder val)](\n"
    "    a: T, u: U, hv: Holder val, ht: Holder tag, hi: Holder iso^) =>\n"
    "    None\n";

  TEST_COMPILE(base);

  ast_t* t_plain = ast_dup(type_of("a"));
  ast_t* t_target = type_of("a");
  ASSERT_NE((void*)NULL, t_plain);
  ASSERT_NE((void*)NULL, t_target);

  type_view(t_plain, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_NONE, TK_REF,
    TK_NONE, TK_NONE, t_plain);
  ast_t* viewed_aliased = alias(t_plain, &opt);
  ASSERT_NE(t_plain, viewed_aliased);
  ASSERT_EQ(TK_ALIASED, type_eph(viewed_aliased));

  ast_t* split = viewpoint_reifytypeparam(viewed_aliased, t_target, &opt);
  ASSERT_NE((void*)NULL, split);
  ASSERT_EQ(TK_TUPLETYPE, ast_id(split));
  ast_t* iso_elem = ast_child(split);
  ASSERT_NE((void*)NULL, iso_elem);
  ASSERT_EQ(TK_ISO, type_cap(iso_elem));
  ASSERT_EQ(TK_ALIASED, type_eph(iso_elem));
  ast_t* val_elem = ast_sibling(iso_elem);
  ASSERT_NE((void*)NULL, val_elem);
  ASSERT_EQ(TK_VAL, type_cap(val_elem));
  ASSERT_EQ(TK_NONE, type_eph(val_elem));

  viewpoint_reify_free(split, NULL);
  ast_free_unattached(viewed_aliased);
  ast_free_unattached(t_plain);

  // Union-constrained U: (Holder ref | Holder val) with iso^-> + alias splits
  // into (Holder iso, Holder val), not (Holder iso^, Holder val).
  ast_t* u_target = type_of("u");
  ast_t* u_viewed = ast_dup(u_target);
  type_view(u_viewed, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO,
    TK_EPHEMERAL, TK_NONE, u_viewed);
  ast_t* u_aliased = alias(u_viewed, &opt);
  ASSERT_NE(u_viewed, u_aliased);

  ast_t* u_split = viewpoint_reifytypeparam(u_aliased, u_target, &opt);
  ASSERT_NE((void*)NULL, u_split);
  ASSERT_EQ(TK_TUPLETYPE, ast_id(u_split));
  ast_t* u_ref_elem = ast_child(u_split);
  ASSERT_EQ(TK_ISO, type_cap(u_ref_elem));
  ASSERT_EQ(TK_NONE, type_eph(u_ref_elem));
  ASSERT_FALSE(is_subtype(u_ref_elem, type_of("hi"), NULL, &opt));
  ASSERT_TRUE(is_subtype(u_ref_elem, type_of("ht"), NULL, &opt));
  ast_t* u_val_elem = ast_sibling(u_ref_elem);
  ASSERT_EQ(TK_VAL, type_cap(u_val_elem));
  ASSERT_EQ(TK_NONE, type_eph(u_val_elem));
  ASSERT_TRUE(is_subtype(u_val_elem, type_of("hv"), NULL, &opt));

  viewpoint_reify_free(u_split, NULL);
  ast_free_unattached(u_aliased);
  ast_free_unattached(u_viewed);
}

// Case-splitting a conversion-ending aliased or ephemeral type parameter
// applies ! / ^ after the conversion rather than before it.
TEST_F(CapSeriesTest, CaseSplitConversionEndingAliasedTypeParamRejected)
{
  const char* base =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #read](a: T) => None\n";

  TEST_COMPILE(base);

  ast_t* t_target = type_of("a");
  ASSERT_NE((void*)NULL, t_target);

  const token_id mods[] = { TK_ALIASED, TK_EPHEMERAL };
  const token_id expected_caps[] = { TK_TAG, TK_ISO };
  const token_id expected_ephs[] = { TK_NONE, TK_EPHEMERAL };
  for(size_t m = 0; m < 2; m++)
  {
    ast_t* t = ast_dup(t_target);
    type_convert(t, CAPENTRY_ALIAS, TK_ISO, TK_ISO, TK_NONE, TK_NONE, t);
    type_set_eph(t, mods[m]);

    ast_t* split = viewpoint_reifytypeparam(t, t_target, &opt);
    ASSERT_NE((void*)NULL, split);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(split));
    for(ast_t* elem = ast_child(split); elem != NULL; elem = ast_sibling(elem))
    {
      ASSERT_EQ(expected_caps[m], type_cap(elem));
      ASSERT_EQ(expected_ephs[m], type_eph(elem));
    }

    viewpoint_reify_free(split, NULL);
    ast_free_unattached(t);
  }

  std::string src = std::string(class_a) +
    "type Id[X: Any #any] is X\n"
    "type Aliased[X: Any #any] is X!\n"
    "class Outer[T: A #read]\n"
    "  var f: Aliased[Id[T] iso]\n"
    "  new create(x: Aliased[Id[T] iso]) => f = x\n"
    "primitive P\n"
    "  fun bad[T: A #read](o: Outer[T] iso): T =>\n"
    "    (consume o).f\n";

  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

// Applying ! or ^ from a constraint to a trailing-view type parameter member
// keeps type_eph synchronized with replay before and after narrowing.
TEST_F(CapSeriesTest, ApplyCapToSingleKeepsTrailingViewSynchronized)
{
  const char* base =
    "class Holder\n"
    "  var n: U64 = 0\n"
    "primitive P\n"
    "  fun f[T: Holder #any, U: Holder #any, V: Holder #send](\n"
    "    t: T, x: U!, y: V^) => None\n";

  TEST_COMPILE(base);

  ast_t* u_param = type_of("x");
  ast_t* v_param = type_of("y");
  ast_t* t_param = type_of("t");
  ASSERT_NE((void*)NULL, u_param);
  ASSERT_NE((void*)NULL, v_param);
  ASSERT_NE((void*)NULL, t_param);

  ast_t* u_def = (ast_t*)ast_data(u_param);
  ast_t* v_def = (ast_t*)ast_data(v_param);
  ASSERT_NE((void*)NULL, u_def);
  ASSERT_NE((void*)NULL, v_def);

  // Applying TK_ALIASED to a trailing-view member with non-tracking summary
  // cap TK_TAG keeps type_eph == TK_NONE and strips ^ on ref replay.
  ast_t* t_viewed = ast_dup(t_param);
  type_view(t_viewed, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO,
    TK_EPHEMERAL, TK_NONE, t_viewed);
  ast_t* u_constraint = ast_childidx(u_def, 1);
  ast_t* orig_u = ast_dup(u_constraint);
  ast_replace(&u_constraint, t_viewed);

  ast_t* resolved = typeparam_upper(u_param, &opt);
  ASSERT_NE((void*)NULL, resolved);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(resolved));
  ASSERT_EQ(TK_TAG, type_cap(resolved));
  ASSERT_EQ(TK_NONE, type_eph(resolved));

  type_set_start_cap(resolved, TK_REF);
  ASSERT_EQ(TK_ISO, type_cap(resolved));
  ASSERT_EQ(TK_NONE, type_eph(resolved));
  ast_free_unattached(resolved);

  u_constraint = ast_childidx(u_def, 1);
  ast_replace(&u_constraint, orig_u);

  // Applying TK_EPHEMERAL to an already-aliased trailing-view member preserves
  // TK_ALIASED in both the series and type_eph.
  ast_t* t_send = ast_dup(t_param);
  type_set_start_cap(t_send, TK_CAP_SEND);
  type_view(t_send, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_NONE, TK_REF,
    TK_NONE, TK_NONE, t_send);
  ast_t* t_send_aliased = alias(t_send, &opt);
  ASSERT_EQ(TK_ALIASED, type_eph(t_send_aliased));

  ast_t* v_constraint = ast_childidx(v_def, 1);
  ast_t* orig_v = ast_dup(v_constraint);
  ast_replace(&v_constraint, t_send_aliased);

  ast_t* resolved_v = typeparam_upper(v_param, &opt);
  ASSERT_NE((void*)NULL, resolved_v);
  ASSERT_EQ(TK_CAP_SEND, type_cap(resolved_v));
  ASSERT_EQ(TK_ALIASED, type_eph(resolved_v));

  type_set_start_cap(resolved_v, TK_ISO);
  ASSERT_EQ(TK_ISO, type_cap(resolved_v));
  ASSERT_EQ(TK_ALIASED, type_eph(resolved_v));
  ast_free_unattached(resolved_v);
  ast_free_unattached(t_send);

  v_constraint = ast_childidx(v_def, 1);
  ast_replace(&v_constraint, orig_v);
}

TEST_F(CapSeriesTest, AsCastPreservesAliasedAndEphemeralTrailingView)
{
  const char* ok_src =
    "class A\n"
    "class B\n"
    "type Eph[X: Any #any] is X^\n"
    "primitive P\n"
    "  fun strip_nom[T: A #any](x: (T! | B iso | None)): (T! | B iso^) ? =>\n"
    "    consume x as (T! | Eph[iso->B ref])\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class A\n"
    "class B\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun unalias_nom(x: (Aliased[iso->B ref] | None)): B iso^ ? =>\n"
    "    consume x as Aliased[iso->B ref]\n"
    "  fun unalias_send[T: A #send](x: (Aliased[iso->T] | None)): iso->T ? =>\n"
    "    consume x as Aliased[iso->T]\n";

  TEST_ERRORS_2(bad_src,
    "function body isn't the result type",
    "function body isn't the result type");

  // Concrete-start TK_NOMINAL with a cap-set view (#read->B iso / iso^)
  // still records CAP_EPH_ALIAS and CAP_EPH_STRIP via cap_series_needs_eph_op.
  const char* base =
    "class B\n"
    "primitive P\n"
    "  fun f(b: B iso) => None\n";

  TEST_COMPILE(base);

  ast_t* b_read = ast_dup(type_of("b"));
  type_view(b_read, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_CAP_READ, TK_NONE,
    TK_NONE, b_read);
  ASSERT_TRUE(cap_series_needs_eph_op(b_read, CAP_EPH_ALIAS));
  ast_t* b_read_a = alias(b_read, &opt);
  ASSERT_NE(b_read, b_read_a);
  ASSERT_TRUE(cap_series_can_be_aliased(b_read_a));
  ast_free_unattached(b_read_a);
  ast_free_unattached(b_read);

  ast_t* be_read = ast_dup(type_of("b"));
  type_set_eph(be_read, TK_EPHEMERAL);
  type_view(be_read, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_CAP_READ,
    TK_NONE, TK_EPHEMERAL, be_read);
  ASSERT_TRUE(cap_series_needs_eph_op(be_read, CAP_EPH_STRIP));
  type_apply_eph(be_read, CAP_EPH_STRIP, be_read);
  ASSERT_FALSE(cap_series_needs_eph_op(be_read, CAP_EPH_STRIP));
  ast_free_unattached(be_read);
}

TEST_F(CapSeriesTest, AsCastPreservesTrailingViewEphUnconsumedRejected)
{
  const char* ok_strip =
    "class A\n"
    "class B\n"
    "class Holder\n"
    "type Eph[X: Any #any] is X^\n"
    "primitive P\n"
    "  fun consumed_strip_nom[T: A #any](\n"
    "    x: (T! | B box | Holder iso | None))\n"
    "    : (T! | B box | Eph[iso->Holder ref]) ?\n"
    "  =>\n"
    "    (consume x) as (T! | B box | Eph[iso->Holder ref])\n";

  TEST_COMPILE(ok_strip);

  ast_t* fn = lookup_member("P", "consumed_strip_nom");
  ASSERT_NE((void*)NULL, fn);
  auto find_first = [](ast_t* node, token_id id, auto&& self) -> ast_t*
  {
    if(node == NULL)
      return NULL;
    if(ast_id(node) == id)
      return node;
    for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
    {
      ast_t* found = self(c, id, self);
      if(found != NULL)
        return found;
    }
    return NULL;
  };
  ast_t* pattern = find_first(fn, TK_MATCH_CAPTURE, find_first);
  ASSERT_NE((void*)NULL, pattern);
  ast_t* cap_type = ast_type(pattern);
  ASSERT_NE((void*)NULL, cap_type);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(cap_type));

  ast_t* eph_arm = NULL;
  for(ast_t* arm = ast_child(cap_type); arm != NULL; arm = ast_sibling(arm))
  {
    if(ast_id(arm) == TK_TYPEALIASREF)
      eph_arm = arm;
  }
  ASSERT_NE((void*)NULL, eph_arm);
  ast_t* unfolded = typealias_unfold(eph_arm);
  ASSERT_NE((void*)NULL, unfolded);
  ASSERT_EQ(TK_NOMINAL, ast_id(unfolded));
  ASSERT_TRUE(cap_series_ends_in_view(unfolded));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(unfolded));
  ast_free_unattached(unfolded);

  const char* bad_strip =
    "class A\n"
    "class B\n"
    "class Holder\n"
    "type Eph[X: Any #any] is X^\n"
    "primitive P\n"
    "  fun unconsumed_strip_nom[T: A #any](\n"
    "    x: (T! | B box | Holder iso | None))\n"
    "    : (T! | B box | Eph[iso->Holder ref]) ?\n"
    "  =>\n"
    "    x as (T! | B box | Eph[iso->Holder ref])\n";

  TEST_ERRORS_1(bad_strip, "this capture violates capabilities");
}

// Aliasing a trailing-view type parameter records the alias even when its
// summary ephemerality does not change, on both unflattened and flattened
// instances.
TEST_F(CapSeriesTest, AliasSingleOnAliasedTrailingViewTypeParam)
{
  const char* base =
    "primitive P\n"
    "  fun f[T: Any #any, U: Any #any](a: T, b: U^) => None\n";

  TEST_COMPILE(base);

  // Unflattened U^ receiving (ref->T)!, then aliased again and narrowed to iso.
  {
    ast_t* from = ast_dup(type_of("a"));
    type_view(from, CAPENTRY_VIEW_UPPER, TK_CAP_ANY, TK_NONE, TK_REF, TK_NONE,
      TK_NONE, from);
    ast_t* from_a = alias(from, &opt);
    ASSERT_NE(from, from_a);
    ASSERT_EQ(TK_ALIASED, type_eph(from_a));

    ast_t* u_unflat = ast_dup(type_of("b"));
    type_set_start_cap(u_unflat, TK_NONE);
    ASSERT_EQ(TK_NONE, type_start_cap(u_unflat));
    ASSERT_EQ(TK_EPHEMERAL, type_eph(u_unflat));

    ast_t* applied = typeparam_apply_series(u_unflat, from_a, &opt);
    ASSERT_EQ(TK_ALIASED, type_eph(applied));

    ast_t* aliased2 = alias(applied, &opt);
    ASSERT_NE(applied, aliased2);
    type_set_start_cap(aliased2, TK_ISO);
    ASSERT_EQ(TK_ISO, type_cap(aliased2));
    ASSERT_EQ(TK_ALIASED, type_eph(aliased2));

    ast_free_unattached(aliased2);
    ast_free_unattached(applied);
    ast_free_unattached(u_unflat);
    ast_free_unattached(from_a);
    ast_free_unattached(from);
  }

  // Flattened iso^->(T: Any #any) aliased twice replays ref to (iso, !).
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_EPHEMERAL,
      TK_NONE, t);
    ast_t* t1 = alias(t, &opt);
    ast_t* t2 = alias(t1, &opt);
    ASSERT_NE(t1, t2);
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(t2, TK_REF, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_ALIASED, e);

    ast_free_unattached(t2);
    ast_free_unattached(t1);
    ast_free_unattached(t);
  }
}

// alias_keep_ephemeral and consume_type (with TK_NONE and TK_ALIASED) record
// the corresponding ephemerality operations on trailing-view type parameters.
TEST_F(CapSeriesTest, AliasKeepEphemeralAndConsumeUnaliasTrailingView)
{
  const char* base =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #read, S: A #send](r: T, s: S) => None\n";

  TEST_COMPILE(base);

  // alias_keep_ephemeral preserves ^ on iso^->iso and aliases _ on iso->ref.
  {
    ast_t* t = ast_dup(type_of("s"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_EPHEMERAL, TK_ISO,
      TK_EPHEMERAL, TK_NONE, t);
    ast_t* tk = alias_keep_ephemeral(t, &opt);
    ASSERT_NE(t, tk);
    ASSERT_EQ(TK_CAP_SEND, type_cap(tk));
    ASSERT_EQ(TK_EPHEMERAL, type_eph(tk));
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(tk, TK_ISO, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_EPHEMERAL, e);
    ast_free_unattached(tk);
    ast_free_unattached(t);
  }

  {
    ast_t* t = ast_dup(type_of("r"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, t);
    ast_t* tk = alias_keep_ephemeral(t, &opt);
    ASSERT_NE(t, tk);
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_TRUE(cap_series_replay(tk, TK_REF, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_ALIASED, e);

    // consume_type with TK_ALIASED unaliases iso! back to iso (TK_NONE).
    ast_t* un = consume_type(tk, TK_ALIASED, true, tk, &opt);
    ASSERT_NE((void*)NULL, un);
    ASSERT_TRUE(cap_series_replay(un, TK_REF, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_NONE, e);

    // consume_type with TK_NONE on non-aliased iso->T (summary tag) yields ^.
    ast_t* co = consume_type(t, TK_NONE, true, t, &opt);
    ASSERT_NE((void*)NULL, co);
    ASSERT_TRUE(cap_series_replay(co, TK_REF, TK_NONE, &c, &e));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_EPHEMERAL, e);

    ast_free_unattached(co);
    ast_free_unattached(un);
    ast_free_unattached(tk);
    ast_free_unattached(t);
  }
}

// cap_series_can_be_aliased returns true for aliased states across single
// views, unflattened starts, and capability-set viewpoints (upper and lower).
TEST_F(CapSeriesTest, CapSeriesCanBeAliasedCases)
{
  const char* base =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #any, V: A val](a: T, v: V) => None\n";

  TEST_COMPILE(base);

  // Aliased trailing-view type parameter with summary (tag, _).
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, t);
    ast_t* ta = alias(t, &opt);
    ASSERT_EQ(TK_TAG, type_cap(ta));
    ASSERT_EQ(TK_NONE, type_eph(ta));
    ASSERT_TRUE(cap_series_can_be_aliased(ta));
    ast_free_unattached(ta);
    ast_free_unattached(t);
  }

  // Non-aliased trailing-view type parameter.
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, t);
    ASSERT_FALSE(cap_series_can_be_aliased(t));
    ast_free_unattached(t);
  }

  // Self-aliasing constraint iso->(V: A val) stays non-aliased.
  {
    ast_t* v = ast_dup(type_of("v"));
    type_view(v, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, v);
    ast_t* va = alias(v, &opt);
    ASSERT_EQ(v, va);
    ASSERT_FALSE(cap_series_can_be_aliased(va));
    ast_free_unattached(v);
  }

  // Unflattened start_cap == TK_NONE trailing-view type parameter.
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, t);
    type_set_start_cap(t, TK_NONE);
    ASSERT_TRUE(cap_series_can_be_aliased(t));
    ast_free_unattached(t);
  }

  // Lower view by #read on trn where single replay fails and split finds trn!.
  {
    ast_t* t = ast_dup(type_of("a"));
    type_set_start_cap(t, TK_TRN);
    type_view(t, CAPENTRY_VIEW_LOWER, TK_BOX, TK_NONE, TK_CAP_READ, TK_NONE,
      TK_NONE, t);
    type_apply_eph(t, CAP_EPH_ALIAS, t);
    ASSERT_EQ(TK_BOX, type_cap(t));
    ASSERT_EQ(TK_NONE, type_eph(t));
    ASSERT_TRUE(cap_series_can_be_aliased(t));

    // Recomputing on TK_TRN after trailing CAPENTRY_EPH keeps TK_BOX.
    type_set_start_cap(t, TK_TRN);
    ASSERT_EQ(TK_BOX, type_cap(t));
    ast_free_unattached(t);
  }

  // Upper view by #read on iso where single replay succeeds with tag but
  // splitting #read finds ref->iso = iso -> iso!.
  {
    ast_t* t = ast_dup(type_of("a"));
    type_set_start_cap(t, TK_ISO);
    type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_CAP_READ, TK_NONE,
      TK_NONE, t);
    type_apply_eph(t, CAP_EPH_ALIAS, t);
    ASSERT_EQ(TK_TAG, type_cap(t));
    ASSERT_TRUE(cap_series_can_be_aliased(t));
    ast_free_unattached(t);
  }
}

// Replaying CAPENTRY_EPH or chained views on a capability-set start falls back
// to the lattice lub (for upper views) or glb (for lower views), including on
// capability-set intermediate results and conversions.
TEST_F(CapSeriesTest, CapSetReplayAliasedReadUnderIsoAndTrnViews)
{
  const char* base =
    "class Holder\n"
    "primitive P\n"
    "  fun f[T: Holder #read, U: Holder #any](\n"
    "    a: T, u: U, hv: Holder val, hb: Holder box, hr: Holder ref) => None\n";

  TEST_COMPILE(base);

  // Neither iso^->#read + alias (tag) nor trn^->#read + alias (box) is a
  // subtype of Holder val, while trn^->#read + alias is a subtype of box.
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
      TK_NONE, t);
    ast_t* ta = alias(t, &opt);
    ASSERT_EQ(TK_TAG, type_cap(ta));
    ASSERT_EQ(TK_NONE, type_eph(ta));
    ASSERT_FALSE(is_subtype(ta, type_of("hv"), NULL, &opt));
    ast_free_unattached(ta);
    ast_free_unattached(t);
  }

  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_TRN, TK_EPHEMERAL,
      TK_NONE, t);
    ast_t* ta = alias(t, &opt);
    ASSERT_EQ(TK_BOX, type_cap(ta));
    ASSERT_EQ(TK_NONE, type_eph(ta));
    ASSERT_FALSE(is_subtype(ta, type_of("hv"), NULL, &opt));
    ASSERT_TRUE(is_subtype(ta, type_of("hb"), NULL, &opt));
    ast_free_unattached(ta);
    ast_free_unattached(t);
  }

  // Lower view trn->#read + alias gives glb(box, val) = val.
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_LOWER, TK_TRN, TK_EPHEMERAL, TK_TRN, TK_NONE,
      TK_NONE, t);
    type_apply_eph(t, CAP_EPH_ALIAS, t);
    ASSERT_EQ(TK_VAL, type_cap(t));
    ASSERT_EQ(TK_NONE, type_eph(t));
    ast_free_unattached(t);
  }

  // Lower view iso->(trn->#read) updates type_eph to TK_EPHEMERAL even when
  // type_view's summary result_eph is TK_NONE.
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_LOWER, TK_TRN, TK_EPHEMERAL, TK_TRN, TK_NONE,
      TK_NONE, t);
    type_view(t, CAPENTRY_VIEW_LOWER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
      TK_EPHEMERAL, t);
    ASSERT_EQ(TK_ISO, type_cap(t));
    ASSERT_EQ(TK_EPHEMERAL, type_eph(t));
    ast_free_unattached(t);
  }

  // cap_series_replay returns false when a chained view has an unreadable
  // tag-> viewpoint.
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, t);
    type_view(t, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_TAG, TK_NONE,
      TK_NONE, t);
    token_id c = TK_NONE, e = TK_NONE;
    ASSERT_FALSE(cap_series_replay(t, TK_CAP_READ, TK_NONE, &c, &e));
    ast_free_unattached(t);
  }

  // Chained views without CAPENTRY_EPH: box->(iso^->#read) = tag,
  // #read->(iso^->#read) = tag, box->(trn^->#read) = box, and
  // iso->(iso^->#read) stays val (iso->iso^ = iso^ <: val).
  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
      TK_NONE, t);
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_BOX, TK_NONE,
      TK_NONE, t);
    ASSERT_EQ(TK_TAG, type_cap(t));
    ASSERT_EQ(TK_NONE, type_eph(t));
    ast_free_unattached(t);
  }

  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
      TK_NONE, t);
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_CAP_READ, TK_NONE,
      TK_NONE, t);
    ASSERT_EQ(TK_TAG, type_cap(t));
    ASSERT_EQ(TK_NONE, type_eph(t));
    ast_free_unattached(t);
  }

  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
      TK_NONE, t);
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, t);
    ASSERT_EQ(TK_VAL, type_cap(t));
    ASSERT_EQ(TK_NONE, type_eph(t));
    ast_free_unattached(t);
  }

  {
    ast_t* t = ast_dup(type_of("a"));
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_TRN, TK_EPHEMERAL,
      TK_NONE, t);
    type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_BOX, TK_NONE,
      TK_NONE, t);
    ASSERT_EQ(TK_BOX, type_cap(t));
    ASSERT_EQ(TK_NONE, type_eph(t));
    ast_free_unattached(t);
  }

  // type_view on a trailing-view TK_NOMINAL records a second view even when
  // its summary matches, and cap_series_replay_split expands cap-set
  // conversion results before subsequent views.
  {
    ast_t* n = ast_dup(type_of("hr"));
    type_convert(n, CAPENTRY_ALIAS, TK_CAP_READ, TK_CAP_READ, TK_NONE, TK_NONE,
      n);
    type_view(n, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
      TK_NONE, n);
    ASSERT_EQ(TK_VAL, type_cap(n));

    // Applying box-> must record the view and recompute to TK_TAG.
    ast_t* n_box = ast_dup(n);
    type_view(n_box, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_BOX, TK_NONE,
      TK_NONE, n_box);
    ASSERT_EQ(TK_TAG, type_cap(n_box));
    ast_free_unattached(n_box);

    // Aliasing after conversion-to-#read + iso^-> must split #read into
    // {iso, val} and recompute summary to TK_TAG.
    type_apply_eph(n, CAP_EPH_ALIAS, n);
    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;
    ASSERT_TRUE(cap_series_replay_split(n, {TK_REF, TK_NONE}, caps, ephs,
      &count));
    ASSERT_EQ(2, count);
    ASSERT_EQ(TK_TAG, type_cap(n));
    ast_free_unattached(n);
  }

  // Direct checks on cap_glb / cap_lub including cap-set inputs.
  {
    token_id c = TK_CAP_SEND, e = TK_NONE;
    ASSERT_TRUE(cap_glb(&c, &e, TK_VAL, TK_NONE));
    ASSERT_EQ(TK_ISO, c);
    ASSERT_EQ(TK_EPHEMERAL, e);

    c = TK_TRN;
    e = TK_NONE;
    ASSERT_TRUE(cap_glb(&c, &e, TK_VAL, TK_NONE));
    ASSERT_EQ(TK_TRN, c);
    ASSERT_EQ(TK_EPHEMERAL, e);

    c = TK_CAP_SHARE;
    e = TK_NONE;
    cap_lub(&c, &e, TK_CAP_READ, TK_NONE);
    ASSERT_EQ(TK_TAG, c);
    ASSERT_EQ(TK_NONE, e);

    c = TK_REF;
    e = TK_NONE;
    cap_lub(&c, &e, TK_VAL, TK_NONE);
    ASSERT_EQ(TK_BOX, c);
    ASSERT_EQ(TK_NONE, e);
  }
}

// Consuming a trailing-view type parameter checks its replayed capability,
// rejects already-ephemeral isolated members when allow_ephemeral is false,
// and terminates the trailing view even on a matching capability-set convert.
TEST_F(CapSeriesTest, TrailingViewTypeParamMethodCallAndConsumeConvert)
{
  const char* base =
    "class Holder\n"
    "primitive P\n"
    "  fun f[T: Holder #read, S: Holder #send](a: T, s: S) => None\n";

  TEST_COMPILE(base);

  // iso^->#read (summary val, members {iso^, val}): consume with
  // allow_ephemeral == false is rejected, while allow_ephemeral == true works.
  ast_t* t_eph = ast_dup(type_of("a"));
  type_view(t_eph, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
    TK_NONE, t_eph);
  ASSERT_EQ(TK_VAL, type_cap(t_eph));
  ASSERT_EQ((void*)NULL, consume_type(t_eph, TK_NONE, false, t_eph, &opt));
  ast_t* t_eph_ok = consume_type(t_eph, TK_NONE, true, t_eph, &opt);
  ASSERT_NE((void*)NULL, t_eph_ok);
  ast_free_unattached(t_eph_ok);

  // Unknown-start trailing view fails closed under allow_ephemeral == false.
  ast_t* t_unk = ast_dup(t_eph);
  type_set_start_cap(t_unk, TK_NONE);
  ASSERT_EQ((void*)NULL, consume_type(t_unk, TK_NONE, false, t_unk, &opt));
  ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(t_unk, NULL, &opt));
  ast_free_unattached(t_unk);

  // type_convert with is_cap_set(result) == type_cap(type) still terminates a
  // trailing view so subsequent ephemerality updates stay in sync.
  ast_t* s_view = ast_dup(type_of("s"));
  type_view(s_view, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, s_view);
  ASSERT_TRUE(cap_series_ends_in_view(s_view));
  type_convert(s_view, CAPENTRY_CONSUME, TK_CAP_SEND, TK_CAP_SEND, TK_NONE,
    TK_NONE, s_view);
  ASSERT_FALSE(cap_series_ends_in_view(s_view));
  ast_free_unattached(s_view);

  // After aliasing (summary tag): cap_single is tag, consume to val fails,
  // and consume to tag terminates the trailing view without crashing.
  ast_t* t_aliased = alias(t_eph, &opt);
  ASSERT_EQ(TK_TAG, cap_single(t_aliased));
  ASSERT_EQ((void*)NULL,
    consume_type(t_aliased, TK_VAL, false, t_aliased, &opt));

  ast_t* t_tag = consume_type(t_aliased, TK_TAG, false, t_aliased, &opt);
  ASSERT_NE((void*)NULL, t_tag);
  ASSERT_EQ(TK_TAG, type_cap(t_tag));
  ASSERT_FALSE(cap_series_ends_in_view(t_tag));

  ast_free_unattached(t_tag);
  ast_free_unattached(t_aliased);
  ast_free_unattached(t_eph);
}

// Reifying and upper-bounding a trailing-view type parameter does not
// double-alias the argument or constraint.
TEST_F(CapSeriesTest, ReifyTrailingViewDoesNotDoubleAlias)
{
  const char* base =
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #send](a: T, b: A iso^) => None\n";

  TEST_COMPILE(base);

  ast_t* t_param = type_of("a");
  ast_t* arg_iso_eph = type_of("b");
  ASSERT_NE((void*)NULL, t_param);
  ASSERT_NE((void*)NULL, arg_iso_eph);

  // Reifying (ref->T)! with A iso^ yields (TK_ISO, TK_NONE), not TK_ALIASED.
  ast_t* viewed = ast_dup(t_param);
  type_view(viewed, CAPENTRY_VIEW_UPPER, TK_CAP_SEND, TK_NONE, TK_REF, TK_NONE,
    TK_NONE, viewed);
  ast_t* viewed_aliased = alias(viewed, &opt);
  ASSERT_EQ(TK_ALIASED, type_eph(viewed_aliased));

  // typeparam_upper on (ref->T)! keeps single post-view aliasing.
  ast_t* upper = typeparam_upper(viewed_aliased, &opt);
  ASSERT_NE((void*)NULL, upper);
  ASSERT_EQ(TK_CAP_SEND, type_cap(upper));
  ASSERT_EQ(TK_ALIASED, type_eph(upper));
  token_id uc = TK_NONE, ue = TK_NONE;
  ASSERT_TRUE(cap_series_replay(upper, TK_ISO, TK_EPHEMERAL, &uc, &ue));
  ASSERT_EQ(TK_ISO, uc);
  ASSERT_EQ(TK_NONE, ue);
  ast_free_unattached(upper);

  ast_t* f_def = lookup_member("P", "f");
  ASSERT_NE((void*)NULL, f_def);
  ast_t* typeparams = ast_childidx(f_def, 2);
  ast_t* typeargs = ast_from(arg_iso_eph, TK_TYPEARGS);
  ast_append(typeargs, ast_dup(arg_iso_eph));

  ast_t* reified = reify(viewed_aliased, typeparams, typeargs, &opt, true);
  ASSERT_NE((void*)NULL, reified);
  ASSERT_EQ(TK_NOMINAL, ast_id(reified));
  ASSERT_EQ(TK_ISO, type_cap(reified));
  ASSERT_EQ(TK_NONE, type_eph(reified));

  ast_free_unattached(reified);
  ast_free_unattached(typeargs);
  ast_free_unattached(viewed_aliased);
  ast_free_unattached(viewed);
}

// A copy that sanitise_type makes of a trailing-view type parameter keeps the
// type's ephemerality and aliasing.
TEST_F(CapSeriesTest, SanitiseTypeKeepsTrailingViewEphemerality)
{
  const char* base =
    "class Holder\n"
    "primitive P\n"
    "  fun f[T: Holder #read](a: T) => None\n";

  TEST_COMPILE(base);

  ast_t* t = ast_dup(type_of("a"));
  type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
    TK_NONE, t);

  ast_t* kept = sanitise_type(t, &opt);
  type_set_start_cap(kept, TK_CAP_READ);
  token_id c = TK_NONE, e = TK_NONE;
  ASSERT_TRUE(cap_series_replay(kept, TK_REF, TK_NONE, &c, &e));
  ASSERT_EQ(TK_ISO, c);
  ASSERT_EQ(TK_EPHEMERAL, e);

  // Doubly-aliased trailing-view T keeps ! across sanitise_type.
  ast_t* t1 = alias(t, &opt);
  ast_t* t2 = alias(t1, &opt);
  ast_t* clean_a = sanitise_type(t2, &opt);
  type_set_start_cap(clean_a, TK_CAP_READ);
  ASSERT_TRUE(cap_series_replay(clean_a, TK_REF, TK_NONE, &c, &e));
  ASSERT_EQ(TK_ISO, c);
  ASSERT_EQ(TK_ALIASED, e);

  ast_free_unattached(clean_a);
  ast_free_unattached(t2);
  ast_free_unattached(t1);
  ast_free_unattached(kept);
  ast_free_unattached(t);
}

static ast_t* make_test_arrow(ast_t* left, ast_t* right)
{
  ast_t* arr = ast_from(left, TK_ARROW);
  ast_append(arr, ast_dup(left));
  ast_append(arr, ast_dup(right));
  return arr;
}

// viewpoint_possible_caps, sendable, safe_to_autorecover, viewpoint_lower,
// viewpoint_extract, viewpoint_type, chain_type, type_can_be_mutable, and
// match soundness check per-member capabilities of trailing-view types.
TEST_F(CapSeriesTest, TrailingViewPredicatesChainAndMatchSoundness)
{
  // Trailing-view and arrow match captures require consuming when an iso or
  // trn capability is unaliased.
  const char* match_ok =
    "class Holder\n"
    "type IsoH is iso->Holder ref\n"
    "type BoxH is box->Holder ref\n"
    "type Aliased[X: Any #any] is X!\n"
    "class P\n"
    "  fun box ok_iso_consume(x: IsoH): (this->Holder iso^ | None) =>\n"
    "    match consume x\n"
    "    | let y: this->Holder iso => consume y\n"
    "    end\n"
    "  fun ok_box_unconsumed(x: BoxH): Holder box =>\n"
    "    match x\n"
    "    | let y: Holder box => y\n"
    "    end\n"
    "  fun ok_cap_aliased(x: IsoH): Aliased[IsoH] =>\n"
    "    match x\n"
    "    | let y: Aliased[IsoH] => y\n"
    "    end\n";

  TEST_COMPILE(match_ok);

  const char* match_bad =
    "class Holder\n"
    "type IsoH is iso->Holder ref\n"
    "type BoxH is box->Holder ref\n"
    "type Aliased[X: Any #any] is X!\n"
    "class P\n"
    "  fun box bad_unconsumed(x: IsoH): (this->Holder iso^ | None) =>\n"
    "    match x\n"
    "    | let y: this->Holder iso => consume y\n"
    "    end\n"
    "  fun box bad_aliased(x: Aliased[IsoH]): (this->Holder iso^ | None) =>\n"
    "    match consume x\n"
    "    | let y: this->Holder iso => consume y\n"
    "    end\n"
    "  fun box bad_box_consume(x: BoxH): (this->Holder iso^ | None) =>\n"
    "    let x2 = x\n"
    "    match consume x2\n"
    "    | let y: this->Holder iso => consume y\n"
    "    end\n"
    "  fun box bad_capture(x: Holder iso): (this->IsoH^ | None) =>\n"
    "    match x\n"
    "    | let y: this->IsoH => consume y\n"
    "    end\n"
    "  fun bad_arrow_tp[T: Holder #read](x: Holder iso) =>\n"
    "    match x\n"
    "    | let y: iso->T => None\n"
    "    end\n";

  const char* match_bad_errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(match_bad, "expr", match_bad_errs));

  const char* base =
    "class Holder\n"
    "primitive P\n"
    "  fun f[T: Holder #read, U: Holder #any](\n"
    "    a: T, u: U, h: Holder iso, hr: Holder ref, hi: Holder iso,\n"
    "    he: Holder iso^, hv: Holder val, hb: Holder box, ht: Holder trn) =>\n"
    "    None\n";

  TEST_COMPILE(base);

  // iso^->(T: Holder #read) has summary val and members {iso^, val}.
  ast_t* t_iso = ast_dup(type_of("a"));
  type_view(t_iso, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
    TK_NONE, t_iso);

  // trn^->(T: Holder #read) has summary val and members {trn^, val}.
  ast_t* t_trn = ast_dup(type_of("a"));
  type_view(t_trn, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_TRN, TK_EPHEMERAL,
    TK_NONE, t_trn);

  // box->(T: Holder #read) has summary box and members {box, val}.
  ast_t* t_box = ast_dup(type_of("a"));
  type_view(t_box, CAPENTRY_VIEW_UPPER, TK_BOX, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, t_box);

  // box->(U: Holder #any) has summary tag and members {box, val, tag}.
  ast_t* u_box = ast_dup(type_of("u"));
  type_view(u_box, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, u_box);

  // Concrete trailing-view iso^->(Holder ref) = (iso^).
  ast_t* n_iso_eph = ast_dup(type_of("hr"));
  type_view(n_iso_eph, CAPENTRY_VIEW_UPPER, TK_ISO, TK_EPHEMERAL, TK_ISO,
    TK_EPHEMERAL, TK_NONE, n_iso_eph);

  // viewpoint_possible_caps and viewpoint_left_is_ephemeral_isolated.
  {
    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;
    ASSERT_TRUE(viewpoint_possible_caps(t_iso, caps, ephs, &count, &opt));
    ASSERT_EQ(2, count);

    bool is_concrete = true;
    ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(t_iso, &is_concrete,
      &opt));
    ASSERT_FALSE(is_concrete);

    is_concrete = false;
    ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(n_iso_eph, &is_concrete,
      &opt));
    ASSERT_TRUE(is_concrete);

    ASSERT_FALSE(viewpoint_left_is_ephemeral_isolated(u_box, NULL, &opt));
    ast_t* t_iso_a = alias(t_iso, &opt);
    ASSERT_FALSE(viewpoint_left_is_ephemeral_isolated(t_iso_a, NULL, &opt));
    ast_free_unattached(t_iso_a);

    ast_t* arr = make_test_arrow(t_iso, u_box);
    ASSERT_TRUE(viewpoint_arrow_left_can_pass_mutable(arr, &opt));
    force_downgrade(arr);
    ASSERT_FALSE(viewpoint_arrow_left_can_pass_mutable(arr, &opt));
    ast_free_unattached(arr);
  }

  // sendable: true for iso^->#read ({iso^, val}), false for box->#any ({box,
  // val, tag}).
  ASSERT_TRUE(sendable(t_iso, &opt));
  ASSERT_FALSE(sendable(u_box, &opt));

  // safe_to_autorecover / safe_field_move: trailing-view value (WRITE &
  // EXTRACT, alias_type true vs false), trailing-view receiver_type, and
  // TK_ARROW with trailing-view left origin.
  ASSERT_FALSE(safe_to_autorecover(type_of("h"), u_box, WRITE, true, &opt));
  ASSERT_TRUE(safe_to_autorecover(type_of("h"), t_iso, WRITE, true, &opt));
  ASSERT_TRUE(safe_to_autorecover(type_of("h"), t_iso, EXTRACT, false, &opt));
  ASSERT_FALSE(safe_to_autorecover(type_of("h"), u_box, EXTRACT, false, &opt));
  ASSERT_FALSE(safe_to_autorecover(t_iso, type_of("hr"), WRITE, true, &opt));
  ASSERT_TRUE(safe_to_autorecover(t_iso, type_of("hv"), WRITE, true, &opt));
  ASSERT_FALSE(safe_to_autorecover(t_iso, type_of("hb"), EXTRACT, false, &opt));
  ASSERT_TRUE(safe_to_autorecover(t_trn, type_of("hb"), EXTRACT, false, &opt));
  ASSERT_FALSE(safe_to_autorecover(t_iso, type_of("ht"), WRITE, false, &opt));
  ASSERT_TRUE(safe_to_autorecover(t_trn, type_of("ht"), WRITE, false, &opt));

  {
    ast_t* n_trn = ast_dup(type_of("hr"));
    type_view(n_trn, CAPENTRY_VIEW_UPPER, TK_TRN, TK_NONE, TK_TRN, TK_NONE,
      TK_NONE, n_trn);
    ASSERT_FALSE(safe_to_autorecover(type_of("ht"), n_trn, WRITE, true, &opt));
    ASSERT_TRUE(safe_to_autorecover(type_of("ht"), n_trn, WRITE, false, &opt));
    ast_free_unattached(n_trn);

    ast_t* arr_iso_recv = make_test_arrow(t_iso, type_of("hr"));
    ASSERT_FALSE(
      safe_to_autorecover(arr_iso_recv, type_of("hb"), EXTRACT, false, &opt));
    ASSERT_TRUE(
      safe_to_autorecover(arr_iso_recv, type_of("hv"), EXTRACT, false, &opt));
    ast_free_unattached(arr_iso_recv);
  }

  // Tuple recover_type rejects lifting a val-summary trailing-view element
  // that can track ephemerality (trn^->#read) beside a ref element, while
  // allowing val->#read beside a ref element.
  {
    ast_t* tup_bad = ast_from(t_trn, TK_TUPLETYPE);
    ast_append(tup_bad, ast_dup(t_trn));
    ast_append(tup_bad, ast_dup(type_of("hr")));
    ASSERT_EQ((void*)NULL, recover_type(tup_bad, TK_NONE, tup_bad, &opt));
    ast_free_unattached(tup_bad);

    ast_t* t_val = ast_dup(type_of("a"));
    type_view(t_val, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_VAL, TK_NONE,
      TK_NONE, t_val);
    ast_t* tup_ok = ast_from(t_val, TK_TUPLETYPE);
    ast_append(tup_ok, ast_dup(t_val));
    ast_append(tup_ok, ast_dup(type_of("hr")));
    ast_t* rec_ok = recover_type(tup_ok, TK_NONE, tup_ok, &opt);
    ASSERT_NE((void*)NULL, rec_ok);
    ast_free_unattached(rec_ok);
    ast_free_unattached(tup_ok);
    ast_free_unattached(t_val);
  }

  // viewpoint_lower on an arrow with a trailing-view left.
  {
    ast_t* arr_iso = make_test_arrow(t_iso, type_of("hr"));
    ast_t* low_iso = viewpoint_lower(arr_iso, &opt);
    ASSERT_NE((void*)NULL, low_iso);
    ASSERT_EQ(TK_ISO, type_cap(low_iso));
    ASSERT_EQ(TK_EPHEMERAL, type_eph(low_iso));
    ast_free_unattached(low_iso);
    ast_free_unattached(arr_iso);

    ast_t* arr_box = make_test_arrow(u_box, type_of("hr"));
    ast_t* low_box = viewpoint_lower(arr_box, &opt);
    ASSERT_EQ((void*)NULL, low_box);
    ast_free_unattached(arr_box);

    ast_t* arr_tbox = make_test_arrow(t_box, type_of("hr"));
    ast_t* low_tbox = viewpoint_lower(arr_tbox, &opt);
    ASSERT_NE((void*)NULL, low_tbox);
    ASSERT_EQ(TK_VAL, type_cap(low_tbox));
    ast_free_unattached(low_tbox);
    ast_free_unattached(arr_tbox);

    ast_t* arr_tp = make_test_arrow(t_iso, type_of("a"));
    ast_t* low_tp = viewpoint_lower(arr_tp, &opt);
    ASSERT_NE((void*)NULL, low_tp);
    ASSERT_EQ(TK_ISO, type_cap(low_tp));
    ASSERT_EQ(TK_EPHEMERAL, type_eph(low_tp));
    ast_free_unattached(low_tp);
    ast_free_unattached(arr_tp);
  }

  // viewpoint_extract and viewpoint_extract_isolated on trailing-view types.
  {
    ast_t* ext_box = viewpoint_extract(type_of("hi"), u_box, &opt);
    ASSERT_NE((void*)NULL, ext_box);
    ASSERT_EQ(TK_ARROW, ast_id(ext_box));
    ast_free_unattached(ext_box);

    ast_t* ext_trn = viewpoint_extract(type_of("hi"), t_trn, &opt);
    ASSERT_NE((void*)NULL, ext_trn);
    ASSERT_EQ(TK_ARROW, ast_id(ext_trn));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(ext_trn)));
    ast_free_unattached(ext_trn);

    // iso->#read ({iso, val, tag}) extracted from iso receiver gets ^ on iso.
    ast_t* t_iso_none = ast_dup(type_of("a"));
    type_view(t_iso_none, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO,
      TK_NONE, TK_NONE, t_iso_none);
    ast_t* ext_iso = viewpoint_extract(type_of("hi"), t_iso_none, &opt);
    ASSERT_NE((void*)NULL, ext_iso);
    token_id ec = TK_NONE, ee = TK_NONE;
    ASSERT_TRUE(cap_series_replay(ext_iso, TK_REF, TK_NONE, &ec, &ee));
    ASSERT_EQ(TK_ISO, ec);
    ASSERT_EQ(TK_EPHEMERAL, ee);
    ast_free_unattached(ext_iso);
    ast_free_unattached(t_iso_none);

    // Aliased iso->Holder ref adapts through val->, while val->#read dups.
    ast_t* n_iso = ast_dup(type_of("hr"));
    type_view(n_iso, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, n_iso);
    ast_t* n_iso_a = alias(n_iso, &opt);
    ast_t* ext_iso_a = viewpoint_extract(type_of("hi"), n_iso_a, &opt);
    ASSERT_NE((void*)NULL, ext_iso_a);
    ASSERT_EQ(TK_TAG, type_cap(ext_iso_a));
    ASSERT_EQ(TK_NONE, type_eph(ext_iso_a));
    ast_free_unattached(ext_iso_a);
    ast_free_unattached(n_iso_a);
    ast_free_unattached(n_iso);

    ast_t* t_val = ast_dup(type_of("a"));
    type_view(t_val, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_VAL, TK_NONE,
      TK_NONE, t_val);
    ast_t* ext_val = viewpoint_extract(type_of("hi"), t_val, &opt);
    ASSERT_NE((void*)NULL, ext_val);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ext_val));
    ast_free_unattached(ext_val);
    ast_free_unattached(t_val);

    // Trailing-view l_type in viewpoint_extract: iso->Holder ref extracts via
    // viewpoint_extract_isolated, while ref->Holder ref consumes r_type.
    ast_t* l_iso = ast_dup(type_of("hr"));
    type_view(l_iso, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, l_iso);
    ast_t* ext_l_iso = viewpoint_extract(l_iso, type_of("hr"), &opt);
    ASSERT_NE((void*)NULL, ext_l_iso);
    ASSERT_EQ(TK_TAG, type_cap(ext_l_iso));
    ast_free_unattached(ext_l_iso);
    ast_free_unattached(l_iso);

    ast_t* l_ref = ast_dup(type_of("hi"));
    type_view(l_ref, CAPENTRY_VIEW_UPPER, TK_REF, TK_NONE, TK_REF, TK_NONE,
      TK_NONE, l_ref);
    type_convert(l_ref, CAPENTRY_CONSUME, TK_REF, TK_REF, TK_NONE, TK_NONE,
      l_ref);
    type_view(l_ref, CAPENTRY_VIEW_UPPER, TK_REF, TK_NONE, TK_REF, TK_NONE,
      TK_NONE, l_ref);
    ast_t* ext_l_ref = viewpoint_extract(l_ref, type_of("hi"), &opt);
    ASSERT_NE((void*)NULL, ext_l_ref);
    ASSERT_EQ(TK_ISO, type_cap(ext_l_ref));
    ASSERT_EQ(TK_EPHEMERAL, type_eph(ext_l_ref));
    ast_free_unattached(ext_l_ref);
    ast_free_unattached(l_ref);

    // Arrow with ephemeral trailing-view left (iso^->#read)->Holder iso must
    // not be consumed directly when extracted from an iso receiver.
    ast_t* eph_arr = make_test_arrow(t_iso, type_of("hi"));
    ast_t* ext_eph = viewpoint_extract(type_of("hi"), eph_arr, &opt);
    ASSERT_NE((void*)NULL, ext_eph);
    ASSERT_EQ(TK_ARROW, ast_id(ext_eph));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(ext_eph)));
    ast_free_unattached(ext_eph);
    ast_free_unattached(eph_arr);

    ast_t* t_iso_a = alias(t_iso, &opt);
    ast_t* non_eph_arr = make_test_arrow(t_iso_a, type_of("hi"));
    ast_t* ext_non = viewpoint_extract(type_of("hi"), non_eph_arr, &opt);
    ASSERT_NE((void*)NULL, ext_non);
    ASSERT_EQ(TK_ARROW, ast_id(ext_non));

    // The extracted value is the consumed viewpoint as a whole: the arrow
    // records the `^`, and it gives an iso^.
    ASSERT_FALSE(arrow_mods_empty(ext_non));
    ASSERT_EQ(TK_NONE, type_eph(ast_childidx(ext_non, 1)));
    token_id ext_caps[CAP_SPLIT_MAX];
    token_id ext_ephs[CAP_SPLIT_MAX];
    int ext_count = 0;
    ASSERT_TRUE(viewpoint_possible_caps(ext_non, ext_caps, ext_ephs,
      &ext_count, &opt));
    bool ext_iso_eph = false;

    for(int i = 0; i < ext_count; i++)
    {
      if((ext_caps[i] == TK_ISO) && (ext_ephs[i] == TK_EPHEMERAL))
        ext_iso_eph = true;
    }

    ASSERT_TRUE(ext_iso_eph);
    ast_free_unattached(ext_non);
    ast_free_unattached(non_eph_arr);
    ast_free_unattached(t_iso_a);
  }

  // viewpoint_type on trailing-view nominal, trailing-view left, and tuple
  // downgrade (including arrow_left_forces_sendable_impl).
  {
    ast_t* n_read = ast_dup(type_of("hr"));
    type_convert(n_read, CAPENTRY_ALIAS, TK_CAP_READ, TK_CAP_READ, TK_NONE,
      TK_NONE, n_read);
    type_view(n_read, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO,
      TK_EPHEMERAL, TK_NONE, n_read);
    ast_t* vt = viewpoint_type(type_of("u"), n_read, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ast_free_unattached(vt);
    ast_free_unattached(n_read);

    ast_t* t_trn_none = ast_dup(type_of("a"));
    type_view(t_trn_none, CAPENTRY_VIEW_UPPER, TK_BOX, TK_NONE, TK_TRN,
      TK_NONE, TK_NONE, t_trn_none);
    ast_t* vt_l = viewpoint_type(t_trn_none, type_of("hr"), &opt);
    ASSERT_NE((void*)NULL, vt_l);
    ASSERT_EQ(TK_ARROW, ast_id(vt_l));
    ast_free_unattached(vt_l);
    ast_free_unattached(t_trn_none);

    ast_t* tup = ast_from(u_box, TK_TUPLETYPE);
    ast_append(tup, ast_dup(u_box));
    ast_append(tup, ast_dup(u_box));
    ast_t* vt_tup = viewpoint_type(type_of("he"), tup, &opt);
    ASSERT_NE((void*)NULL, vt_tup);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(vt_tup));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt_tup)));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(ast_child(vt_tup))));
    ast_free_unattached(vt_tup);
    ast_free_unattached(tup);

    ast_t* trn_arr = make_test_arrow(t_trn, type_of("hr"));
    ast_t* tup_arr = ast_from(trn_arr, TK_TUPLETYPE);
    ast_append(tup_arr, ast_dup(trn_arr));
    ast_append(tup_arr, ast_dup(trn_arr));
    ast_t* vt_tarr = viewpoint_type(type_of("he"), tup_arr, &opt);
    ASSERT_NE((void*)NULL, vt_tarr);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(vt_tarr));
    // Each element can be trn^ or val, but both are the same one. Two trn^
    // downgrade, so either way each gives a val.
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt_tarr)));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(ast_child(vt_tarr))));
    ast_free_unattached(vt_tarr);
    ast_free_unattached(tup_arr);

    // Beside another type parameter, whether the trn^ downgrades varies.
    tup_arr = ast_from(trn_arr, TK_TUPLETYPE);
    ast_append(tup_arr, ast_dup(trn_arr));
    ast_append(tup_arr, ast_dup(type_of("u")));
    vt_tarr = viewpoint_type(type_of("he"), tup_arr, &opt);
    ASSERT_NE((void*)NULL, vt_tarr);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(vt_tarr));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt_tarr)));
    ASSERT_EQ(VIEWPOINT_DOWNGRADE_VARIES,
      viewpoint_arrow_downgrade(ast_child(vt_tarr), &opt));
    ast_free_unattached(vt_tarr);
    ast_free_unattached(tup_arr);
    ast_free_unattached(trn_arr);

    struct tv_case_t
    {
      const char* name;
      token_id res;
      token_id k;
      token_id k_eph;
      token_id in_eph;
      bool apply_alias;
      token_id expect_left;
      bool expect_multi;
    };

    const tv_case_t tv_cases[] = {
      {"tv_box", TK_BOX, TK_BOX, TK_NONE, TK_NONE, false, TK_BOX, false},
      {"tv_trn_a", TK_TRN, TK_TRN, TK_NONE, TK_NONE, true, TK_BOX, false},
      {"tv_ref", TK_REF, TK_REF, TK_NONE, TK_ALIASED, false, TK_NONE, false},
      {"tv_share", TK_VAL, TK_CAP_SHARE, TK_NONE, TK_NONE, false, TK_VAL,
        false},
      {"tv_iso_a", TK_ISO, TK_ISO, TK_NONE, TK_NONE, true, TK_NOMINAL, false},
      {"tv_iso_e", TK_ISO, TK_ISO, TK_EPHEMERAL, TK_NONE, false, TK_ISO,
        false},
      {"tv_multi", TK_BOX, TK_CAP_READ, TK_NONE, TK_NONE, false, TK_NOMINAL,
        true},
      {"tv_send_star", TK_TAG, TK_CAP_SEND_STAR, TK_NONE, TK_NONE, false,
        TK_NOMINAL, true},
    };

    token_id m_caps[CAP_SPLIT_MAX];
    token_id m_ephs[CAP_SPLIT_MAX];

    for(const auto& tc : tv_cases)
    {
      SCOPED_TRACE(tc.name);
      ast_t* tv = ast_dup(type_of("hr"));
      type_view(tv, CAPENTRY_VIEW_UPPER, tc.res, TK_NONE, tc.k, tc.k_eph,
        tc.in_eph, tv);

      if(tc.apply_alias)
        ASSERT_TRUE(type_apply_eph(tv, CAP_EPH_ALIAS, tv));

      ASSERT_TRUE(cap_series_ends_in_view(tv));

      if(tc.expect_multi)
      {
        int m_count = 0;
        ASSERT_TRUE(viewpoint_possible_caps(tv, m_caps, m_ephs, &m_count,
          &opt));
        ASSERT_GT(m_count, 1);
      }

      ast_t* vt = viewpoint_type(tv, type_of("u"), &opt);
      ASSERT_NE((void*)NULL, vt);

      if(tc.expect_left == TK_NONE)
      {
        ASSERT_EQ(TK_TYPEPARAMREF, ast_id(vt));
      } else {
        ASSERT_EQ(TK_ARROW, ast_id(vt));
        ASSERT_EQ(tc.expect_left, ast_id(ast_child(vt)));

        if(tc.expect_left != TK_NOMINAL)
          ASSERT_FALSE(ast_checkflag(vt, AST_FLAG_ARROW_BUILT));
        else
          ASSERT_TRUE(ast_checkflag(vt, AST_FLAG_ARROW_BUILT));
      }

      if(tc.expect_left == TK_BOX && !tc.apply_alias)
      {
        ast_t* vt_nom = viewpoint_type(tv, type_of("hr"), &opt);
        ASSERT_NE((void*)NULL, vt_nom);
        ASSERT_EQ(TK_NOMINAL, ast_id(vt_nom));
        ASSERT_EQ(TK_BOX, type_cap(vt_nom));
        ast_free_unattached(vt_nom);
      }

      ast_free_unattached(vt);
      ast_free_unattached(tv);
    }

    // Multi-cap arrow whose first possible cap is `ref` must not strip.
    ast_t* read_arr = make_test_arrow(type_of("a"), type_of("hr"));
    int r_count = 0;
    ASSERT_TRUE(viewpoint_possible_caps(read_arr, m_caps, m_ephs, &r_count,
      &opt));
    ASSERT_GT(r_count, 1);
    ASSERT_EQ(TK_REF, m_caps[0]);
    ast_t* vt_read_arr = viewpoint_type(read_arr, type_of("u"), &opt);
    ASSERT_NE((void*)NULL, vt_read_arr);
    ASSERT_EQ(TK_ARROW, ast_id(vt_read_arr));
    ast_free_unattached(vt_read_arr);
    ast_free_unattached(read_arr);
  }

  // (box->#read)->Holder ref can be box or val, so a bound of it doesn't say
  // that it is in a constraint of box.
  {
    ast_t* box_left = ast_from(t_box, TK_BOX);
    ast_t* one_cap = make_test_arrow(box_left, type_of("hr"));
    ast_t* two_caps = make_test_arrow(t_box, type_of("hr"));
    token_id cap = TK_NONE;
    token_id eph = TK_NONE;

    ASSERT_TRUE(viewpoint_one_cap_in(one_cap, NULL, &cap, &eph, &opt));
    ASSERT_EQ(TK_BOX, cap);
    ASSERT_EQ(TK_NONE, eph);
    ASSERT_FALSE(viewpoint_one_cap_in(two_caps, NULL, &cap, &eph, &opt));

    ast_free_unattached(two_caps);
    ast_free_unattached(one_cap);
    ast_free_unattached(box_left);
  }

  // type_can_be_mutable via consume_type(..., allow_ephemeral=false) on an
  // arrow with ephemeral isolated left and trailing-view right.
  {
    ast_t* arr_mut = make_test_arrow(type_of("he"), t_iso);
    ASSERT_EQ((void*)NULL,
      consume_type(arr_mut, TK_NONE, false, arr_mut, &opt));
    ast_free_unattached(arr_mut);

    ast_t* arr_imm = make_test_arrow(type_of("he"), t_box);
    ast_t* c_imm = consume_type(arr_imm, TK_NONE, false, arr_imm, &opt);
    ASSERT_NE((void*)NULL, c_imm);
    ast_free_unattached(c_imm);
    ast_free_unattached(arr_imm);
  }

  // chain_type on an arrow whose capabilities can't be listed. It assumes
  // that the arrow can be an iso^, and with a tag method also a tag.
  {
    ast_t* arrow = make_test_arrow(type_of("u"), type_of("hi"));
    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;
    ASSERT_FALSE(viewpoint_possible_caps(arrow, caps, ephs, &count, &opt));

    ast_t* c_ref = chain_one(arrow, TK_REF, false, arrow, &opt);
    ASSERT_EQ(TK_REF, type_cap(c_ref));
    ast_free_unattached(c_ref);

    token_id both[] = {TK_REF, TK_TAG};
    ast_t* c_both = chain_type(arrow, both, 2, {false, true, true}, arrow,
      &opt);
    ASSERT_EQ(TK_TAG, type_cap(c_both));
    ast_free_unattached(c_both);

    // It can be an iso that the method moves, too.
    token_id tag = TK_TAG;
    ast_t* c_kept = chain_type(arrow, &tag, 1, {false, true, true}, arrow,
      &opt);
    ASSERT_TRUE(is_eqtype(arrow, c_kept, NULL, &opt));
    ast_free_unattached(c_kept);

    ast_t* c_moved = chain_type(arrow, &tag, 1, {false, false, true}, arrow,
      &opt);
    ASSERT_FALSE(is_eqtype(arrow, c_moved, NULL, &opt));
    ast_free_unattached(c_moved);
    ast_free_unattached(arrow);
  }

  // chain_type on trailing-view types: iso^ + fun val/ref/trn/iso/tag and
  // trn^ + fun box/val/trn.
  {
    ast_t* c_val = chain_one(t_iso, TK_VAL, false, t_iso, &opt);
    ASSERT_EQ(TK_VAL, type_cap(c_val));
    ASSERT_FALSE(cap_series_ends_in_view(c_val));
    ast_free_unattached(c_val);

    ast_t* c_ref_rec = chain_one(t_iso, TK_REF, true, t_iso, &opt);
    ASSERT_TRUE(cap_series_ends_in_view(c_ref_rec));
    ast_free_unattached(c_ref_rec);

    ast_t* c_tag = chain_one(t_iso, TK_TAG, false, t_iso, &opt);
    ASSERT_TRUE(cap_series_ends_in_view(c_tag));
    ast_free_unattached(c_tag);

    ast_t* c_iso = chain_one(t_iso, TK_ISO, false, t_iso, &opt);
    ASSERT_EQ(TK_TAG, type_cap(c_iso));
    ASSERT_EQ(TK_NONE, type_eph(c_iso));
    ASSERT_FALSE(cap_series_ends_in_view(c_iso));
    ast_free_unattached(c_iso);

    // Concrete iso^->Holder ref chained with fun trn converts to box.
    ast_t* c_iso_trn = chain_one(n_iso_eph, TK_TRN, false, n_iso_eph, &opt);
    ASSERT_EQ(TK_BOX, type_cap(c_iso_trn));
    ASSERT_EQ(TK_NONE, type_eph(c_iso_trn));
    ASSERT_FALSE(cap_series_ends_in_view(c_iso_trn));
    ast_free_unattached(c_iso_trn);

    ast_t* c_trn_box = chain_one(t_trn, TK_BOX, false, t_trn, &opt);
    ASSERT_TRUE(cap_series_ends_in_view(c_trn_box));
    ast_free_unattached(c_trn_box);

    ast_t* c_trn_val = chain_one(t_trn, TK_VAL, false, t_trn, &opt);
    ASSERT_EQ(TK_VAL, type_cap(c_trn_val));
    ASSERT_FALSE(cap_series_ends_in_view(c_trn_val));
    ast_free_unattached(c_trn_val);

    ast_t* c_trn_trn = chain_one(t_trn, TK_TRN, false, t_trn, &opt);
    ASSERT_EQ(TK_BOX, type_cap(c_trn_trn));
    ASSERT_EQ(TK_NONE, type_eph(c_trn_trn));
    ASSERT_FALSE(cap_series_ends_in_view(c_trn_trn));
    ast_free_unattached(c_trn_trn);
  }

  ast_free_unattached(n_iso_eph);
  ast_free_unattached(u_box);
  ast_free_unattached(t_box);
  ast_free_unattached(t_trn);
  ast_free_unattached(t_iso);
}

// cap_series_compare preserves TK_ALIASED and TK_NONE, and match rejects
// capturing an aliased trailing-view type as iso.
TEST_F(CapSeriesTest, CapSeriesComparePreservesOperandEphemerality)
{
  const char* base =
    "primitive P\n"
    "  fun f[T: Any #read](a: T) => None\n";

  TEST_COMPILE(base);

  ast_t* super = ast_dup(type_of("a"));
  type_view(super, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, super);

  ast_t* sub = ast_dup(super);
  type_apply_eph(sub, CAP_EPH_ALIAS, sub);

  cap_series_failure_t fail;
  ASSERT_FALSE(cap_series_compare(sub, super, is_cap_sub_cap_bound, &fail));
  ASSERT_EQ(TK_REF, fail.k.cap);
  ASSERT_EQ(TK_ISO, fail.sub_cap);
  ASSERT_EQ(TK_ALIASED, fail.sub_eph);

  ast_t* super_eph = ast_dup(super);
  type_apply_eph(super_eph, CAP_EPH_CONSUME, super_eph);
  ASSERT_FALSE(cap_series_compare(super, super_eph, is_cap_sub_cap_bound,
    &fail));
  ASSERT_EQ(TK_REF, fail.k.cap);
  ASSERT_EQ(TK_ISO, fail.sub_cap);
  ASSERT_EQ(TK_NONE, fail.sub_eph);

  ast_free_unattached(super_eph);
  ast_free_unattached(sub);
  ast_free_unattached(super);

  const char* src =
    "class Holder\n"
    "type IsoH is iso->Holder ref\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun bad(x: Aliased[IsoH]): IsoH ? =>\n"
    "    match consume x\n"
    "    | let y: IsoH => consume y\n"
    "    else\n"
    "      error\n"
    "    end\n";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

// ponylang/ponyc#7894
TEST_F(CapSeriesTest, AliasedUnionConstraintConsumePreservesAliasing)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type Aliased[X: Any #any] is X!\n"
    "type Eph[X: Any #any] is X^\n"
    "primitive P\n"
    "  fun bad[T: (Aliased[A iso] | B val)](x: T): (A iso | B val) =>\n"
    "    let y: Eph[T] = consume x\n"
    "    consume y\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedUnionConstraintMemberNotDropped)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun bad[T: (Aliased[A iso] | B val)](x: T): B val => x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, ChainedAliasedUnionConstraintConsumeRejected)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun bad[X: (A iso | B val), Y: X!](y: Y): (A iso | B val) =>\n"
    "    consume y\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, MultiHopAliasedUnionConstraintConsumeRejected)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun bad[X: (A iso | B val), Y: X!, Z: Y!](z: Z): (A iso | B val) =>\n"
    "    consume z\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedLowerBoundValid)
{
  // T's type argument can't be an iso^ or a trn^, so T! can't be an iso or a
  // trn. The first four are the programs of ponylang/ponyc#7932.
  const char* prelude =
    "interface I\n"
    "class A is I\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n";

  const char* fns[] = {
    "  fun f[T: A iso](a: A iso): T! => consume a\n",
    "  fun f[T: A trn](a: A trn): T! => consume a\n",
    "  fun f[T: A #send](a: A iso): T! => consume a\n",
    "  fun f[T: A iso](a: A iso): ref->(T!) => consume a\n",
    "  fun f[T: A iso](a: A tag): T! => a\n",
    "  fun f[T: A iso](a: A ref): T! => a\n",
    "  fun f[T: A trn](a: A box): T! => a\n",
    "  fun f[T: A #send](a: A val): T! => a\n",
    "  fun f[T: A #any](a: A trn): T! => consume a\n",
    "  fun f[T: A iso, U: T!](a: A tag): U => a\n",
    "  fun f[T: A trn, U: T!](a: A box): U => a\n",
    "  fun f[T: (A iso & I #any), U: T!](a: A tag): U => a\n",
    "  fun f[T: A iso, U: Aliased[T]](a: A tag): U => a\n",
    "  fun f[T: A iso, U: (T! & I #any)](a: A tag): U => a\n"
  };

  for(const char* fn : fns)
  {
    SCOPED_TRACE(fn);
    TearDown();
    SetUp();
    std::string src = std::string(prelude) + fn;
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(CapSeriesTest, AliasedLowerBoundWithAViewOrAConversion)
{
  // Each is the A tag that an aliased A iso is, or the A box that an aliased
  // A trn is. A view of an A iso through ref or iso is an A iso, not an A iso^.
  const char* fns[] = {
    "fun f[T: A iso](a: A tag): Id[T] iso ! => a",
    "fun f[T: (A iso & I #any)](a: A tag): Id[T] iso ! => a",
    "fun f[T: A iso](a: A tag): ref->(T!) => a",
    "fun f[T: A iso](a: A tag): iso->(T!) => a",
    "fun f[T: A iso](a: A tag): Aliased[ref->T] => a",
    "fun f[T: A iso](a: A tag): Aliased[iso->T] => a",
    "fun f[T: A #any](a: A tag): ref->(Id[T] iso !) => a",
    "fun f[T: A #any](a: A tag): iso->(Id[T] iso !) => a",
    "fun f[T: A trn](a: A val): ref->(T!) => a",
    "fun f[T: A trn](a: A val): trn->(T!) => a",
    "fun f[T: A trn](a: A trn): ref->(T!) => consume a",
    "fun f[T: A trn](a: A trn): trn->(T!) => consume a",
    "fun f[T: A iso](g: {(): A iso}): ref->T => g()",
    "fun f[T: A iso](g: {(): A iso}): iso->T => g()",
    "fun f[T: A trn](g: {(): A trn}): ref->T => g()",
    "fun f[T: A trn](g: {(): A trn}): trn->T => g()",
    "fun f[T, U](a: A tag): (U! | None) =>\n"
      "    iftype (T, U) <: (A iso^, T!) then a else None end"
  };

  for(const char* fn : fns)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "interface I\n"
      "class A is I\n"
      "type Id[X: Any #any] is X\n"
      "type Aliased[X: Any #any] is X!\n"
      "primitive P\n"
      "  ") + fn + "\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }

  // An aliased A iso^ is an A iso, and the A tag can be another alias of it.
  // An A iso isn't the A iso^ that ref->T or iso->T is for one.
  const char* star_fns[] = {
    "fun f[T: A #send*](a: A tag): ref->(T!) => a",
    "fun f[T: A #send*](a: A tag): iso->(T!) => a",
    "fun f[T: A #any*](a: A box): ref->(T!) => a",
    "fun f[T: A #any*](a: A box): trn->(T!) => a",
    "fun f[T: A #send*](g: {(): A iso}): ref->T => g()",
    "fun f[T: A #send*](g: {(): A iso}): iso->T => g()",
    "fun f[T, U: #any*](a: A tag): (U! | None) =>\n"
      "    iftype (T, U) <: (A iso, (A iso^ | T!)) then a else None end"
  };

  for(const char* fn : star_fns)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class A\n"
      "primitive P\n"
      "  ") + fn + "\n";
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(CapSeriesTest, LowerBoundOfAWrittenCapability)
{
  // The written capability replaces the one that T has, and its modifier, so
  // Aliased[T] iso and Id[T] iso are an iso for each T.
  const struct
  {
    const char* param;
    const char* value;
    const char* type;
    bool ok;
  } tests[] = {
    {"T: A iso", "A ref", "Aliased[T] iso", false},
    {"T: A iso", "A iso", "Aliased[T] iso", true},
    {"T: A trn", "A ref", "Aliased[T] trn", false},
    {"T: A trn", "A trn", "Aliased[T] trn", true},
    {"T: A val", "A ref", "Aliased[T] iso", false},
    {"T: A #send", "A ref", "Aliased[T] iso", false},
    {"T: A #send", "A trn^", "Aliased[T] iso", false},
    {"T: A #send", "A iso^", "Aliased[T] iso", true},
    {"T: (A iso | A tag)", "A ref", "Aliased[T] iso", false},
    {"T: (A iso | A tag)", "A iso^", "Aliased[T] iso", true},
    {"T: (A ref | A val)", "A tag", "Aliased[T] iso", false},
    {"T: A #any", "A iso", "Id[T] iso", true},
    {"T: A #any", "A trn^", "Id[T] iso", false},
    {"T: A #send*", "A iso", "Id[T] iso", true},
    {"T: A #send*", "A trn", "Id[T] trn", true},
    {"T: A #send*", "A iso", "Aliased[T] iso", true},
    {"T: A #send*", "A tag", "Aliased[T] iso", false},
    {"T: A #send*", "A iso", "Id[T] iso^", false},
    {"T: A #send*", "A iso^", "Id[T] iso^", true},
    {"T: A #any", "A tag", "Id[T] iso!", true},
    {"T: A #any*", "A tag", "Id[T] iso!", true}
  };

  for(const auto& test : tests)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class A\n"
      "type Aliased[X: #any*] is X!\n"
      "type Id[X: #any*] is X\n"
      "primitive P\n"
      "  fun f[") + test.param + "](x: {(): " + test.value + "} val): " +
      test.type + " => x()\n";
    SCOPED_TRACE(src);

    if(test.ok)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(CapSeriesTest, EphemeralLowerBoundOfAStarSetNarrowedToAUnion)
{
  // T can be an A iso, or an A trn in the second one. T^ is an A iso^ or an
  // A trn^ then.
  const char* fns[][2] = {
    {"A iso", "(A iso | A tag)"},
    {"A trn", "(A trn | A box)"}
  };

  for(auto fn : fns)
  {
    for(int eph = 0; eph < 2; eph++)
    {
      TearDown();
      SetUp();
      std::string src = std::string(
        "class A\n"
        "primitive P\n"
        "  fun f[T: A #any*](x: {(): ") + fn[0] + (eph ? "^" : "") +
        "} val): T^ ? =>\n"
        "    iftype T <: " + fn[1] + " then x() else error end\n";
      SCOPED_TRACE(src);

      if(eph)
        TEST_COMPILE(src.c_str());
      else
        TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

TEST_F(CapSeriesTest, AliasedLowerBoundOfAStarSet)
{
  // T's type argument can be an A iso^ or an A trn^, which makes T! an A iso or
  // an A trn.
  const char* prelude =
    "interface I\n"
    "class A is I\n"
    "type Aliased[X: Any #any*] is X!\n"
    "primitive P\n";

  const char* rejected[] = {
    "  fun f[T: A #send*](a: A tag): T! => a\n",
    "  fun f[T: A #any*](a: A box): T! => a\n",
    "  fun f[T: A #send*](a: A val): T! => a\n",
    "  fun f[T: A #any*](a: A trn): T! => consume a\n",
    "  fun f[T: A #send*, U: T!](a: A tag): U => a\n",
    "  fun f[T: A #any*, U: T!](a: A box): U => a\n",
    "  fun f[T: (A #send* & I #any*), U: T!](a: A tag): U => a\n",
    "  fun f[T: A #send*, U: Aliased[T]](a: A tag): U => a\n",
    "  fun f[T: A #send*, U: (T! & I #any)](a: A tag): U => a\n"
  };

  for(const char* fn : rejected)
  {
    SCOPED_TRACE(fn);
    TearDown();
    SetUp();
    std::string src = std::string(prelude) + fn;
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }

  TearDown();
  SetUp();
  std::string src = std::string(prelude) +
    "  fun f[T: A #send*](a: A iso): T! => consume a\n"
    "  fun g[T: A #any*](a: A iso): T! => consume a\n";
  TEST_COMPILE(src.c_str());
}

TEST_F(CapSeriesTest, TrailingViewCapSetLowerBoundRejectsNonEphemeral)
{
  const char* src =
    "class A\n"
    "class HolderAny[T: A #any]\n"
    "  fun iso bad_iso(g: {(): A iso}): iso->T => g()\n"
    "class HolderRead[T: A #read]\n"
    "  fun bad_trn(g: {(): A trn}): this->T => g()\n";

  TEST_ERRORS_2(src,
    "function body isn't the result type",
    "function body isn't the result type");
}

// this->T! is an A box, or an A val when the receiver is a val.
TEST_F(CapSeriesTest, ThisViewAliasedTrnLowerBound)
{
  const char* src =
    "class A\n"
    "class Holder[T: A trn]\n"
    "  fun ok_val(a: A val): this->T! => a\n"
    "  fun ok_trn(a: A trn): this->T! => consume a\n"
    "  fun bad_box(a: A box): this->T! => a\n"
    "  fun bad_ref(a: A ref): this->T! => a\n";

  TEST_ERRORS_2(src,
    "function body isn't the result type",
    "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedLowerBoundPositiveControlsValid)
{
  const char* src =
    "interface I\n"
    "class A is I\n"
    "type Aliased[X: Any #any] is X!\n"
    "type Id[X: Any #any] is X\n"
    "class Holder[T: A iso]\n"
    "  fun box ok_box_view(a: A tag): box->T! => a\n"
    "  fun ref ok_ref_iso(a: A iso): ref->T => consume a\n"
    "class HolderTrn[T: A trn]\n"
    "  fun ref ok_ref_trn(a: A trn): ref->T => consume a\n"
    "class HolderAny[T: A #any]\n"
    "  fun box ok_box(a: A val): box->T => a\n"
    "  fun val ok_val(a: A val): val->T => a\n"
    "  fun iso ok_iso(a: A iso): iso->T => consume a\n"
    "  fun trn ok_trn(a: A iso): trn->T => consume a\n"
    "  fun ok_this(a: A iso): this->T => consume a\n"
    "class HolderVal[T: A val]\n"
    "  fun ref ok_conv_view_alias(a: A tag): ref->(Id[T] iso !) => a\n"
    "  fun ref ok_alias_conv_view(a: A tag): Aliased[ref->(Id[T] iso)] => a\n"
    "class HolderRead[T: A #read]\n"
    "  fun ok_this(a: A trn): this->T => consume a\n"
    "primitive P\n"
    "  fun ok_aliased_con[T: Aliased[A iso]](a: A tag): T => a\n"
    "  fun ok_aliased_viewed(a: A tag): Aliased[iso->A ref] => a\n"
    "  fun ok_narrow_val[T: A #send](a: A val): (T! | None) =>\n"
    "    iftype T <: A val then a else None end\n"
    "  fun ok_conv_val[T: A iso](a: A val): Id[T] val ! => a\n"
    "  fun ok_conv_isect_val[T: (A iso & I #any)](a: A val): Id[T] val ! =>\n"
    "    a\n"
    "  fun ok_pruned_union[T: ((A iso | A ref) & A ref)](a: A ref): T => a\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, EphemeralNarrowingGivesLowerBound)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun ok_eph_narrow[T](a: A iso): (T! | None) =>\n"
    "    iftype T <: A iso^ then consume a else None end\n";

  TEST_COMPILE(src);

  // Without the iftype in ok_eph_narrow, T has no lower bound, so
  // `consume a` isn't a T!. The expected error count is the total for the
  // fixture, so start a new one.
  TearDown();
  SetUp();
  const char* no_iftype_src =
    "class A\n"
    "primitive P\n"
    "  fun bad[T](a: A iso): T! => consume a\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  const char* frame0[] = {
    "function return type:",
    "function body type:",
    "the type parameter has no lower bounds",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(no_iftype_src, "expr", errs, frames));

  // With the iftype but without its `^`, T is an A iso. T! is then an A tag,
  // and `consume a` fits that.
  TearDown();
  SetUp();
  const char* no_eph_src =
    "class A\n"
    "primitive P\n"
    "  fun ok_no_eph[T](a: A iso): (T! | None) =>\n"
    "    iftype T <: A iso then consume a else None end\n";

  TEST_COMPILE(no_eph_src);

  // A constraint check compares exactly. With the `^`, T! is an A iso there.
  // Without it, T! is an A tag.
  TearDown();
  SetUp();
  const char* constraint_src =
    "class A\n"
    "class H[X: Any #any, W: X]\n"
    "primitive P\n"
    "  fun ok[T: A #any]() =>\n"
    "    iftype T <: A iso^ then let h: (H[T!, A iso] | None) = None end\n"
    "  fun bad[T: A #any]() =>\n"
    "    iftype T <: A iso then let h: (H[T!, A iso] | None) = None end\n";

  TEST_ERRORS_1(constraint_src, "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, AliasedUnionAndSingleConstraintsValid)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun ok_union[T: (Aliased[A iso] | B val)](x: T): (A tag | B val) =>\n"
    "    consume x\n"
    "  fun ok_chain[X: (A iso | B val), Y: X!, Z: Y!](z: Z):\n"
    "    (A tag | B val)\n"
    "  =>\n"
    "    consume z\n"
    "  fun ok_single[X: A iso, Y: X!, Z: Y](z: Z): A tag => z\n"
    "  fun ok_alias[T: Aliased[A iso]](x: T): A tag => x\n"
    "  fun ok_viewed(x: Aliased[iso->A ref]): A tag => x\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, AliasedViewedUnionMemberNotDropped)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun bad(x: (Aliased[iso->A ref] | B ref)): B ref => x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedFieldReadUnionConstraintPreservesAliasing)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class Outer[X: (A iso | B ref)]\n"
    "  var f: X!\n"
    "  new create(f': X!) => f = f'\n"
    "  fun step1(o: Outer[X] ref): (A iso | B ref) => o.f\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, TypeAliasMemberInUnionConstraintPreservesAliasing)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type IsoA is A iso\n"
    "class Outer[X: (IsoA | B ref)]\n"
    "  var f: X!\n"
    "  new create(f': X!) => f = f'\n"
    "  fun step1(o: Outer[X] ref): (A iso | B ref) => o.f\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, CompoundAliasMemberInUnionConstraintPreservesAliasing)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class C\n"
    "type IsoOrVal is (A iso | B val)\n"
    "class Outer[X: (IsoOrVal | C ref)]\n"
    "  var f: X!\n"
    "  new create(f': X!) => f = f'\n"
    "  fun step1(o: Outer[X] ref): (A iso | B val | C ref) => o.f\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedAndViewedUnionMembersValid)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class C\n"
    "type Aliased[X: Any #any] is X!\n"
    "type IsoA is A iso\n"
    "type IsoOrVal is (A iso | B val)\n"
    "class Outer[X: (IsoOrVal | C ref)]\n"
    "  var f: X!\n"
    "  new create(f': X!) => f = f'\n"
    "  fun ok_read(o: Outer[X] ref): (A tag | B val | C ref) => o.f\n"
    "  fun ok_filtered(x: X): (C ref | None) =>\n"
    "    iftype X <: C ref then x else None end\n"
    "primitive P\n"
    "  fun ok_aliased_union[T: (Aliased[A iso] | B ref)](x: T):\n"
    "    (A tag | B ref)\n"
    "  =>\n"
    "    x\n"
    "  fun ok_viewed_union(x: (Aliased[iso->A ref] | B ref)):\n"
    "    (A tag | B ref)\n"
    "  =>\n"
    "    x\n"
    "  fun ok_talias[X: (IsoA | B ref)](x: X!): (A tag | B ref) => x\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, CapSetUnionMemberNotDropped)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun bad[T: (A #send | B ref)](x: T): B ref => x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedCapSetUnionMemberNotDropped)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun bad[X: (A #send | B ref), Y: X!](y: Y): B ref => y\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedTrnUnionConstraintConsumeRejected)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun bad[X: (A trn | B val), Y: X!](y: Y): (A trn | B val) =>\n"
    "    consume y\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, CapSetAndTrnUnionConstraintsValid)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun accept_send[Z: (A #send | B ref)](z: Z) => None\n"
    "  fun accept_share[Z: (A #share | B ref)](z: Z) => None\n"
    "  fun accept_any_share[Z: Any #share](z: Z) => None\n"
    "  fun accept_any_read[Z: Any #read](z: Z) => None\n"
    "  fun accept_box[Z: (A box | B box)](z: Z) => None\n"
    "  fun accept_read[Z: (A #read | B #read)](z: Z) => None\n"
    "  fun accept_tag[Z: (A tag | B tag)](z: Z) => None\n"
    "  fun ok_send[T: (A #send | B ref)](x: T) =>\n"
    "    accept_send[T](consume x)\n"
    "  fun ok_share[X: (A #send | B ref), Y: X!](y: Y) =>\n"
    "    accept_share[Y](y)\n"
    "  fun ok_share_union[T: (Aliased[A iso] | B val)](t: T) =>\n"
    "    accept_any_share[T](t)\n"
    "  fun ok_share_chain[X: (A iso | B val), Y: X!](y: Y) =>\n"
    "    accept_any_share[Y](y)\n"
    "  fun ok_trn[X: (A trn | B val), Y: X!](y: Y): (A box | B val) =>\n"
    "    accept_any_read[Y](y)\n"
    "    consume y\n"
    "  fun ok_trn_box[X: (A trn | B box), Y: X!](y: Y) =>\n"
    "    accept_box[Y](y)\n"
    "    accept_read[Y](y)\n"
    "  fun ok_iso_tag[X: (A iso | B tag), Y: X!](y: Y) =>\n"
    "    accept_tag[Y](y)\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, AliasedTypeParamRefMemberConsumeRejected)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class C\n"
    "primitive P\n"
    "  fun bad[Y: (A iso | B val), T: (Y! | C ref)](x: T):\n"
    "    (A iso | B val | C ref)\n"
    "  =>\n"
    "    consume x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedTypeParamRefDirectMemberNotDropped)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun f[R: (A iso | B ref), T: (R! | B ref)](t: T): B ref => t\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedTypeParamRefChainedMemberNotDropped)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun h[R: (A iso | B ref), T: (R | B ref), S: T!](s: S): B ref => s\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(CapSeriesTest, AliasedTypeParamRefTrnReadNarrowPreservesTrn)
{
  const char* src =
    "class A\n"
    "class B\n"
    "  fun box b_only() => None\n"
    "primitive P\n"
    "  fun f[R: (A trn | B ref), T: (R! | B ref)](t: T) =>\n"
    "    iftype T <: (A box | B ref) then\n"
    "      t.b_only()\n"
    "    end\n";

  TEST_ERRORS_1(src, "couldn't find 'b_only'");
}

TEST_F(CapSeriesTest, AliasedTypeParamRefIsoTagNarrowPreservesIso)
{
  const char* src =
    "class A\n"
    "class B\n"
    "  fun tag b_only() => None\n"
    "primitive P\n"
    "  fun f[R: (A iso | B ref), T: (R! | B tag)](t: T) =>\n"
    "    iftype T <: Any tag then\n"
    "      t.b_only()\n"
    "    end\n";

  TEST_ERRORS_1(src, "couldn't find 'b_only'");
}

TEST_F(CapSeriesTest, AliasedTypeParamRefPreimagesValid)
{
  const char* src =
    "class A\n"
    "class B\n"
    "class C\n"
    "primitive P\n"
    "  fun ok[Y: (A iso | B val), T: (Y! | C ref)](x: T):\n"
    "    (A tag | B val | C ref)\n"
    "  =>\n"
    "    consume x\n"
    "  fun ok_val[R: (A iso | B val), T: (R! | B val)](t: T):\n"
    "    (B val | None)\n"
    "  =>\n"
    "    iftype T <: Any val then\n"
    "      t\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, ConversionEndingRecoverUnionAliasedRejected)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun make[T: (A ref | B ref)](): T ? => error\n"
    "  fun bad[T: (A ref | B ref)](): (A iso | B iso) ? =>\n"
    "    let y = recover iso make[T]()? end\n"
    "    let z: (A iso | B iso) = y\n"
    "    consume z\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(CapSeriesTest, ConversionEndingUnionConstraintValid)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun make[T: (A ref | B ref)](): T ? => error\n"
    "  fun ok_fresh[T: (A ref | B ref)](): (A iso^ | B iso^) ? =>\n"
    "    recover iso make[T]()? end\n"
    "  fun ok_aliased[T: (A ref | B ref)](): (A tag | B tag) ? =>\n"
    "    let y = recover iso make[T]()? end\n"
    "    let z = y\n"
    "    z\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, UnsatisfiableAliasedIntersectionRejected)
{
  const char* src =
    "trait I\n"
    "class A is I\n"
    "primitive P\n"
    "  fun bad[T: (A iso & I box), U: T!](u: U) => None\n";

  // The error for T isn't reported again for U.
  TEST_ERRORS_1(src, "type parameter constraint has no valid capability");
}

TEST_F(CapSeriesTest, AliasedIntersectionSendValid)
{
  const char* src =
    "interface I\n"
    "class A is I\n"
    "actor Receiver\n"
    "  be recv[X: Any #send](x: X) => None\n"
    "primitive P\n"
    "  fun ok_isect_send[T: (A iso & I #any), U: T!](r: Receiver, u: U) =>\n"
    "    r.recv[U](u)\n";

  TEST_COMPILE(src);
}

// Returns `src` with each `{^}` replaced by `^` if `eph` is true, or removed
// if not. A written constraint can't hold `^`, but an iftype's narrowing can,
// and in a tuple iftype a later element can name a type parameter that an
// earlier element narrows. In each `src`, a type parameter that an iftype
// narrows has no written constraint, so its narrowed constraint is its element
// of the iftype's right side, not an intersection with a written constraint.
static std::string eph_variant(const char* src, bool eph)
{
  std::string out(src);
  const std::string mark("{^}");
  size_t pos;

  while((pos = out.find(mark)) != std::string::npos)
    out.replace(pos, mark.size(), eph ? "^" : "");

  return out;
}

TEST_F(CapSeriesTest, MixedEphemeralIntersectionNotUnsoundShare)
{
  // With the `^`, U can be iso, which isn't #share.
  const char* src =
    "interface I\n"
    "class A is I\n"
    "class B is I\n"
    "primitive P\n"
    "  fun need_share[Z: I #share](z: Z) => None\n"
    "  fun bad[T, U](u: U) =>\n"
    "    iftype (T, U) <: (((A iso{^} | B iso) & I #any*), T!) then\n"
    "      need_share[U](consume u)\n"
    "    end\n";

  TEST_COMPILE(eph_variant(src, false).c_str());
  TEST_ERRORS_1(eph_variant(src, true).c_str(),
    "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, MixedEphemeralTrnIntersectionNotUnsoundAlias)
{
  // With the `^`, U can be trn, which isn't #alias.
  const char* src =
    "interface I\n"
    "class A is I\n"
    "class B is I\n"
    "primitive P\n"
    "  fun need_alias[Z: I #alias](z: Z) => None\n"
    "  fun bad[T, U](u: U) =>\n"
    "    iftype (T, U) <: (((A trn{^} | B ref) & I #any*), T!) then\n"
    "      need_alias[U](consume u)\n"
    "    end\n";

  TEST_COMPILE(eph_variant(src, false).c_str());
  TEST_ERRORS_1(eph_variant(src, true).c_str(),
    "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, EphemeralTypeParamRefUnionNoDuplication)
{
  // With the `^`, U can be iso, so `let a: U = u` would duplicate it.
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun dup[R, T, U](u: U) =>\n"
    "    iftype (R, T, U) <: (A iso{^}, (R | B ref), T!) then\n"
    "      let a: U = u\n"
    "      consume a\n"
    "    end\n";

  TEST_COMPILE(eph_variant(src, false).c_str());
  TEST_ERRORS_1(eph_variant(src, true).c_str(),
    "right side must be a subtype of left side");
}

TEST_F(CapSeriesTest, EphemeralTypeParamRefIsectNoDuplication)
{
  const char* src =
    "interface I\n"
    "class A is I\n"
    "primitive P\n"
    "  fun dup[R, T, U](u: U) =>\n"
    "    iftype (R, T, U) <: (A iso{^}, (R & I #any*), T!) then\n"
    "      let a: U = u\n"
    "      consume a\n"
    "    end\n";

  TEST_COMPILE(eph_variant(src, false).c_str());
  TEST_ERRORS_1(eph_variant(src, true).c_str(),
    "right side must be a subtype of left side");
}

TEST_F(CapSeriesTest, ChainedEphemeralTypeParamRefNoDuplication)
{
  // R narrows to `S^`, so the `^` passes through two type parameters.
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun dup[S: A iso, R, T, U](u: U) =>\n"
    "    iftype (R, T, U) <: (S{^}, (R | B ref), T!) then\n"
    "      let a: U = u\n"
    "      consume a\n"
    "    end\n";

  TEST_COMPILE(eph_variant(src, false).c_str());
  TEST_ERRORS_1(eph_variant(src, true).c_str(),
    "right side must be a subtype of left side");
}

TEST_F(CapSeriesTest, AliasedEphemeralTypeParamRefInUnionNoDuplication)
{
  // With the `^`, `R!` is iso, so T can be iso.
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun dup[R, T](t: T) =>\n"
    "    iftype (R, T) <: (A iso{^}, (R! | B ref)) then\n"
    "      let a: T = t\n"
    "      consume a\n"
    "    end\n";

  TEST_COMPILE(eph_variant(src, false).c_str());
  TEST_ERRORS_1(eph_variant(src, true).c_str(),
    "right side must be a subtype of left side");
}

TEST_F(CapSeriesTest, AliasedEphemeralTypeParamRefInUnsatIsectRejected)
{
  // With the `^`, `R!` is iso, and no capability is both iso and tag.
  const char* src =
    "interface I\n"
    "class A is I\n"
    "primitive P\n"
    "  fun bad[R, T](t: T) =>\n"
    "    iftype (R, T) <: (A iso{^}, (R! & I tag)) then None end\n";

  TEST_COMPILE(eph_variant(src, false).c_str());
  TEST_ERRORS_1(eph_variant(src, true).c_str(),
    "type parameter constraint has no valid capability");
}

TEST_F(CapSeriesTest, PartialNarrowEphemeralTypeParamRefRejectsDroppedMember)
{
  // With the `^`, `R!` includes `A iso`, so after T narrows to `Any iso` it
  // can be `A iso` or `C iso`, which isn't `(C iso | None)`.
  const char* src =
    "class A\n"
    "class B\n"
    "class C\n"
    "primitive P\n"
    "  fun bad[R, T](t: T): (C iso | None) =>\n"
    "    iftype (R, T) <: ((A iso{^} | B val), (R! | C iso)) then\n"
    "      iftype T <: Any iso then consume t else None end\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(eph_variant(src, false).c_str());
  TEST_ERRORS_1(eph_variant(src, true).c_str(),
    "function body isn't the result type");
}

// Compiles `src` with each `{^}` replaced by `^`, then with each `{^}`
// removed. Each run gives the one error `err`, with the info frames
// `eph_frames` or `no_eph_frames`. When `no_eph_frames` is NULL, `src`
// is valid without the `^`.
void CapSeriesTest::ephemeral_error_frames(const char* src, const char* err,
  const char** eph_frames, const char** no_eph_frames)
{
  const char* errs[] = {err, NULL};
  const char** eph[] = {eph_frames, NULL};
  DO(test_expected_error_frames(eph_variant(src, true).c_str(), "expr", errs,
    eph));

  // The expected error count is the total for the fixture, so start a new one.
  TearDown();
  SetUp();

  if(no_eph_frames == NULL)
  {
    TEST_COMPILE(eph_variant(src, false).c_str());
    return;
  }

  const char** no_eph[] = {no_eph_frames, NULL};
  DO(test_expected_error_frames(eph_variant(src, false).c_str(), "expr", errs,
    no_eph));
}

TEST_F(CapSeriesTest, AliasedEphemeralTypeParamRefMemberKeepsAlias)
{
  // With the `^`, U's `A` member is `A tag`. Without it, the member is
  // `A iso!`.
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun bad[R, T, U](u: U): (A iso | B ref | None) =>\n"
    "    iftype (R, T, U) <: (A iso{^}, (R! | B ref), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n";

  const char* eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type U #alias ^",
    "A tag is not a subtype of A iso",
    "A tag is not a subtype of B ref",
    "A tag is not a subtype of None val",
    "A tag is not a subtype of any element of",
    "not every element of (A tag | B ref)",
    NULL
  };
  const char* no_eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type U #alias ^",
    "A iso! is not a subtype of A iso",
    "A iso! is not a subtype of B ref",
    "A iso! is not a subtype of None val",
    "A iso! is not a subtype of any element of",
    "not every element of (R iso ! | B ref)",
    NULL
  };

  DO(ephemeral_error_frames(src, "function body isn't the result type",
    eph_frames, no_eph_frames));
}

TEST_F(CapSeriesTest, EphemeralUnionUnderAliasedChainNotDropped)
{
  // With the `^`, Y's `A` member is `A iso^`. Without it, the member is
  // `A tag`.
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun bad[X, Y](y: Y): (B ref | None) =>\n"
    "    iftype (X, Y) <: ((A iso{^} | B ref), X!) then y else None end\n";

  const char* eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type Y #any ^",
    "A iso^ is not a subtype of B ref",
    "A iso^ is not a subtype of None val",
    "A iso^ is not a subtype of any element of",
    "not every element of (A iso^ | B ref)",
    NULL
  };
  const char* no_eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type Y #alias ^",
    "A tag is not a subtype of B ref",
    "A tag is not a subtype of None val",
    "A tag is not a subtype of any element of",
    "not every element of (A tag | B ref)",
    NULL
  };

  DO(ephemeral_error_frames(src, "function body isn't the result type",
    eph_frames, no_eph_frames));
}

TEST_F(CapSeriesTest, EphemeralAndTagIntersectionRejected)
{
  // No capability is an iso^ or an iso, and also a tag.
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun bad[LE1, LE2](a: A iso): (LE2 | None) =>\n"
    "    iftype (LE1, LE2) <: ((A iso{^} & A tag), LE1!) then\n"
    "      consume a\n"
    "    else\n"
    "      None\n"
    "    end\n";

  for(bool eph : {true, false})
  {
    TearDown();
    SetUp();
    TEST_ERRORS_1(eph_variant(src, eph).c_str(),
      "type parameter constraint has no valid capability");
  }
}

TEST_F(CapSeriesTest, AliasedEphemeralStepInIntersectionLowerBoundRejected)
{
  // With the `^`, EL narrows to `(ER! & A #any)` where ER is `A iso^`, and EL
  // starts as iso and has no lower bound. Without it, EL is an A tag.
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun bad[ER, EL](a: A iso): (EL | None) =>\n"
    "    iftype (ER, EL) <: (A iso{^}, (ER! & A #any)) then\n"
    "      consume a\n"
    "    else\n"
    "      None\n"
    "    end\n";

  const char* eph_frames[] = {
    "function return type:",
    "function body type:",
    "which isn't a subtype of (EL iso | None val)",
    "A iso^ is not a subtype of EL iso: the type parameter has no lower "
      "bounds",
    "A iso^ is not a subtype of None val",
    "A iso^ is not a subtype of any element of (EL iso | None val)",
    NULL
  };

  DO(ephemeral_error_frames(src, "function body isn't the result type",
    eph_frames, NULL));
}

TEST_F(CapSeriesTest, ConsumeAfterAliasChainDoesNotUncancelAliasedMember)
{
  // With the `^`s, `consume z` is `(A iso^ | B tag)`: the `B` member stays
  // `tag`. Without them, it is `(A tag | B tag)`.
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun bad[X, Y, Z](z: Z): (A iso | B iso | None) =>\n"
    "    iftype (X, Y, Z) <: ((A iso{^} | B iso), X!, Y{^}) then\n"
    "      consume z\n"
    "    else\n"
    "      None\n"
    "    end\n";

  const char* eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type Z #send ^",
    "B tag is not a subtype of A iso",
    "B tag is not a subtype of B iso",
    "B tag is not a subtype of None val",
    "B tag is not a subtype of any element of",
    "not every element of (A iso^ | B tag)",
    NULL
  };
  const char* no_eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type Z tag ^",
    "A tag is not a subtype of A iso",
    "A tag is not a subtype of B iso",
    "A tag is not a subtype of None val",
    "A tag is not a subtype of any element of",
    "not every element of (A tag | B tag)",
    NULL
  };

  DO(ephemeral_error_frames(src, "function body isn't the result type",
    eph_frames, no_eph_frames));
}

TEST_F(CapSeriesTest, UnconstrainedEphemeralStepNoPromotion)
{
  // With the `^`, V's first member is `S #any !`, which isn't R. Without it,
  // the member is `R #any !`.
  const char* src =
    "class B\n"
    "primitive P\n"
    "  fun bad[S, R, T, U, V](v: V): (R | B ref | None) =>\n"
    "    iftype (R, T, U, V) <: (S{^}, (R | B ref), T!, U!) then\n"
    "      consume v\n"
    "    else\n"
    "      None\n"
    "    end\n";

  const char* eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type V #alias ^",
    "S #any ! is not a subtype of (R #any | B ref | None val): the subtype "
      "has no constraint",
    "not every element of (S #any ! | B ref)",
    NULL
  };
  const char* no_eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type V #alias ^",
    "R #any ! is not a subtype of (R #any | B ref | None val): the subtype "
      "has no constraint",
    "not every element of (R #any ! | B ref)",
    NULL
  };

  DO(ephemeral_error_frames(src, "function body isn't the result type",
    eph_frames, no_eph_frames));
}

TEST_F(CapSeriesTest, LegalIftypeConsumedTypeParamPreservesValBranch)
{
  const char* src =
    "class A\n"
    "  var x: U64 = 123\n"
    "class B\n"
    "  fun b_only() => None\n"
    "primitive P\n"
    "  fun f[R: A #send, T: (R | B val)](t: T) =>\n"
    "    iftype T <: (R^ | B val) then\n"
    "      iftype T <: (A val | B val) then\n"
    "        t.b_only()\n"
    "      end\n"
    "    end\n";

  TEST_ERRORS_1(src, "couldn't find 'b_only'");
}

TEST_F(CapSeriesTest, ForwardReferencedArrowConstraintReportsCleanError)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type Arr[K: Any #any] is K->A\n"
    "class C[K: Any #any, U: T!, T: (R | B ref), R: Arr[K]]\n"
    "  fun f(u: U) => None\n";

  // T and U reach the arrow only through R, so the compiler reports it once,
  // at R's constraint.
  TEST_ERRORS_1(src, "constraint contains an arrow type");
  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_EQ(4u, errormsg->line);
  ASSERT_EQ(48u, errormsg->pos);
}

TEST_F(CapSeriesTest, EphemeralTypeParamRefAliasConsumeCollisionRejected)
{
  // With the `^`s, U's `B` member is `B iso`. Without them, U's `A` member is
  // `A iso!`.
  const char* src =
    "class A\n"
    "class B\n"
    "class C\n"
    "primitive P\n"
    "  fun take[Z: (A iso | B tag | C tag | U8)](z: Z) => None\n"
    "  fun bad[R, T, U](u: U) =>\n"
    "    iftype (R, T, U) <: ((A iso{^} | B iso | C tag), (R{^} | U8), T!)\n"
    "    then\n"
    "      take[U](consume u)\n"
    "    end\n";

  const char* eph_frames[] = {
    "argument: U #send",
    "constraint:",
    "B iso is not a subtype of A iso",
    "B iso is not in constraint B tag",
    "B iso is not a subtype of C tag",
    "B iso is not a subtype of U8 val",
    "B iso is not a subtype of any element of",
    "not every element of (A iso | B iso | C tag)",
    "not every element of ((A iso | B iso | C tag) | U8 val)",
    NULL
  };
  const char* no_eph_frames[] = {
    "argument: U #share",
    "constraint:",
    "A iso! is not in constraint A iso",
    "A iso! is not a subtype of B tag",
    "A iso! is not a subtype of C tag",
    "A iso! is not a subtype of U8 val",
    "A iso! is not a subtype of any element of",
    "not every element of (A iso! | B iso! | C tag)",
    "not every element of (R #send ! | U8 val)",
    NULL
  };

  DO(ephemeral_error_frames(src, "type argument is outside its constraint",
    eph_frames, no_eph_frames));
}

TEST_F(CapSeriesTest, EphemeralTypeParamRefConsumeAliasCollisionRejected)
{
  // With the `^`, `consume u` has a `B tag` member. Without it, U's `A` member
  // is `A iso!`.
  const char* src =
    "class A\n"
    "class B\n"
    "class C\n"
    "primitive P\n"
    "  fun bad[R, T, U](u: U): (A iso^ | B iso^ | C tag | U8 | None) =>\n"
    "    iftype (R, T, U) <: ((A iso{^} | B iso | C tag), (R | U8), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n";

  const char* eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type U #send ^",
    "B tag is not a subtype of A iso^",
    "B tag is not a subtype of B iso^",
    "B tag is not a subtype of C tag",
    "B tag is not a subtype of U8 val",
    "B tag is not a subtype of None val",
    "B tag is not a subtype of any element of",
    "not every element of (A iso^ | B tag | C tag)",
    "not every element of ((A iso^ | B tag | C tag) | U8 val)",
    NULL
  };
  const char* no_eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type U #share ^",
    "A iso! is not a subtype of A iso^",
    "A iso! is not a subtype of B iso^",
    "A iso! is not a subtype of C tag",
    "A iso! is not a subtype of U8 val",
    "A iso! is not a subtype of None val",
    "A iso! is not a subtype of any element of",
    "not every element of (A iso! | B iso! | C tag)",
    "not every element of (R #send ! | U8 val)",
    NULL
  };

  DO(ephemeral_error_frames(src, "function body isn't the result type",
    eph_frames, no_eph_frames));
}

TEST_F(CapSeriesTest, EphemeralTypeParamRefTrnConsumeAliasCollisionRejected)
{
  // With the `^`, `consume u` has a `B box` member. Without it, U's `A` member
  // is `A trn!`.
  const char* src =
    "class A\n"
    "class B\n"
    "class C\n"
    "primitive P\n"
    "  fun bad[R, T, U](u: U): (A trn^ | B trn | C box | U8 | None) =>\n"
    "    iftype (R, T, U) <: ((A trn{^} | B trn | C box), (R | U8), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n";

  const char* eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type U #any ^",
    "B box is not a subtype of A trn^",
    "B box is not a subtype of B trn",
    "B box is not a subtype of C box",
    "B box is not a subtype of U8 val",
    "B box is not a subtype of None val",
    "B box is not a subtype of any element of",
    "not every element of (A trn^ | B box | C box)",
    "not every element of ((A trn^ | B box | C box) | U8 val)",
    NULL
  };
  const char* no_eph_frames[] = {
    "function return type:",
    "function body type:",
    "this branch's value has type U #read ^",
    "A trn! is not a subtype of A trn^",
    "A trn! is not a subtype of B trn",
    "A trn! is not a subtype of C box",
    "A trn! is not a subtype of U8 val",
    "A trn! is not a subtype of None val",
    "A trn! is not a subtype of any element of",
    "not every element of (A trn! | B trn! | C box)",
    "not every element of (R #any ! | U8 val)",
    NULL
  };

  DO(ephemeral_error_frames(src, "function body isn't the result type",
    eph_frames, no_eph_frames));
}

// Compiles each function in `fns`, after `prelude`, with each `{^}` replaced
// by `^`. Then compiles it with each `{^}` removed, which gives "function body
// isn't the result type".
void CapSeriesTest::ephemeral_narrowings_valid(const char* prelude,
  const char* const* fns)
{
  for(size_t i = 0; fns[i] != NULL; i++)
  {
    SCOPED_TRACE(fns[i]);
    // The expected error count is the total for the fixture, so each
    // iteration starts a new one.
    TearDown();
    SetUp();
    std::string src = std::string(prelude) + fns[i];
    TEST_COMPILE(eph_variant(src.c_str(), true).c_str());
    TEST_ERRORS_1(eph_variant(src.c_str(), false).c_str(),
      "function body isn't the result type");
  }
}

TEST_F(CapSeriesTest, EphemeralNarrowedChainsValid)
{
  const char* prelude =
    "interface I\n"
    "trait J\n"
    "class A is I\n"
    "class B is I\n"
    "primitive P\n";

  const char* fns[] = {
    "  fun ok_eph_union[X, Y](y: Y): (A iso | B ref | None) =>\n"
    "    iftype (X, Y) <: ((A iso{^} | B ref), X!) then\n"
    "      consume y\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_mixed[T, U](u: U): (A iso | B tag | None) =>\n"
    "    iftype (T, U) <: (((A iso{^} | B iso) & I #any*), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_eph_order_1[T, U](u: U): ((J iso & I iso) | None) =>\n"
    "    iftype (T, U) <: ((J iso{^} & I #any*), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_eph_order_2[T, U](u: U): ((J iso & I iso) | None) =>\n"
    "    iftype (T, U) <: ((J #any* & I iso{^}), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_send_consume_iso[R: A #send, T, U](u: U): (A iso | None) =>\n"
    "    iftype (T, U) <: ((R{^} & A iso{^}), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_any_consume_iso[R: A #any, T, U](u: U): (A iso | None) =>\n"
    "    iftype (T, U) <: ((R{^} & A iso{^}), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_any_consume_trn[R: A #any, T, U](u: U): (A trn | None) =>\n"
    "    iftype (T, U) <: ((R{^} & A trn{^}), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    NULL
  };

  DO(ephemeral_narrowings_valid(prelude, fns));

  // This one is valid with and without the `^`.
  std::string lower = std::string(prelude) +
    "  fun ok_eph_isect_lower[T, U](a: A iso): (U | None) =>\n"
    "    iftype (T, U) <: ((A iso{^} & I #any*), T!) then\n"
    "      consume a\n"
    "    else\n"
    "      None\n"
    "    end\n";

  for(bool eph : {true, false})
  {
    TearDown();
    SetUp();
    TEST_COMPILE(eph_variant(lower.c_str(), eph).c_str());
  }
}

TEST_F(CapSeriesTest, EphemeralTypeParamRefNarrowingsValid)
{
  const char* prelude =
    "interface I\n"
    "trait J\n"
    "class A is I\n"
    "class B\n"
    "class C\n"
    "primitive P\n"
    "  fun id_u[X](x: X): X => consume x\n";

  const char* fns[] = {
    "  fun ok_unconstrained_r[S, R, T, U](u: U): (R | B ref | None) =>\n"
    "    iftype (R, T, U) <: (S{^}, (R | B ref), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_isect[R, T](t: T): ((J iso & I iso) | None) =>\n"
    "    iftype (R, T) <: (J iso{^}, (R! & I #any)) then\n"
    "      consume t\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_consume[R, T, U](u: U): (A iso^ | B ref | None) =>\n"
    "    iftype (R, T, U) <: (A iso{^}, (R | B ref), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_consume_alias_collision[R, T, U](u: U):\n"
    "    (A iso^ | B tag | C tag | U8 | None)\n"
    "  =>\n"
    "    iftype (R, T, U) <: ((A iso{^} | B iso | C tag), (R | U8), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_alias_consume_collision[R, T, U](u: U):\n"
    "    (A iso | B iso | C tag | U8 | None)\n"
    "  =>\n"
    "    iftype (R, T, U) <: ((A iso{^} | B iso | C tag), (R{^} | U8), T!)\n"
    "    then\n"
    "      id_u[U](consume u)\n"
    "    else\n"
    "      None\n"
    "    end\n",

    "  fun ok_trn_collision[R, T, U](u: U):\n"
    "    (A trn^ | B box | C box | U8 | None)\n"
    "  =>\n"
    "    iftype (R, T, U) <: ((A trn{^} | B trn | C box), (R | U8), T!) then\n"
    "      consume u\n"
    "    else\n"
    "      None\n"
    "    end\n",

    NULL
  };

  DO(ephemeral_narrowings_valid(prelude, fns));

  // Without the `^`, R! is a tag. So T is never an iso, and there is no value.
  std::string no_value = std::string(prelude) +
    "  fun ok_partial_iso[R, T](t: T): (A iso | None) =>\n"
    "    iftype (R, T) <: ((A iso{^} | B val), (R! | C ref)) then\n"
    "      iftype T <: Any iso then consume t else None end\n"
    "    else\n"
    "      None\n"
    "    end\n";

  for(bool ephemeral : {true, false})
  {
    TearDown();
    SetUp();
    TEST_COMPILE(eph_variant(no_value.c_str(), ephemeral).c_str());
  }
}

TEST_F(CapSeriesTest, NonCommutingAliasAndConsumeChainsValid)
{
  const char* prelude =
    "class A\n"
    "class B\n"
    "primitive P\n";

  const char* fns[] = {
    "  fun ok_alias_after_consume[X: (A iso | B val), Y, Z](z: Z):\n"
    "    (A iso | B val | None)\n"
    "  =>\n"
    "    iftype (Y, Z) <: (X{^}, Y!) then consume z else None end\n",

    "  fun ok_consume_after_alias[X, Y, Z](z: Z): (A iso^ | B tag | None) =>\n"
    "    iftype (X, Y, Z) <: ((A iso{^} | B iso), X!, Y{^}) then\n"
    "      consume z\n"
    "    else\n"
    "      None\n"
    "    end\n",

    NULL
  };

  DO(ephemeral_narrowings_valid(prelude, fns));
}

TEST_F(CapSeriesTest, MutualCycleViaTypeAliasErrors)
{
  const char* src =
    "type Alias[X] is (X | None)\n"
    "class C[A: (Alias[B] | None), B: (A | None)]\n"
    "  fun f(a: A) => None\n";

  TEST_ERRORS_2(src,
    "type parameter 'A' can't appear directly in its own constraint",
    "type parameter 'B' can't appear directly in its own constraint");
}

TEST_F(CapSeriesTest, ForwardReferencedConstraintChainsValid)
{
  const char* src =
    "class B\n"
    "primitive P\n"
    "  fun ok_fwd_u[U: V!, V: T!, T: (R | B ref), R](u: U): (R! | B ref) =>\n"
    "    u\n"
    "  fun ok_fwd_i[U: V!, V: T!, T: (R & B #any), R](u: U): B tag => u\n";

  TEST_COMPILE(src);
}

// Exercises constraint-mask memoization at declaration time on deep DAGs.
TEST_F(CapSeriesTest, DiamondConstraintMaskMemoLinearTime)
{
  std::string dag = "class A\nclass B\nprimitive P\n  fun f[\n";
  dag += "    P0: A ref, Q0: A ref";
  for(int i = 1; i <= 22; i++)
  {
    dag += ",\n    P" + std::to_string(i) + ": (P" + std::to_string(i - 1) +
      " | Q" + std::to_string(i - 1) + "), Q" + std::to_string(i) + ": (Q" +
      std::to_string(i - 1) + " | P" + std::to_string(i - 1) + ")";
  }
  dag += ",\n    T1: (P22 | B ref), U1: T1!,\n"
    "    T2: (P22 & B ref)](u1: U1, t2: T2) => None\n";

  TEST_COMPILE(dag.c_str());
  ASSERT_EQ(TK_REF, type_start_cap(type_of("u1")));

  std::string alias_dag =
    "class B\n"
    "type Pair[X] is (X | X)\n"
    "primitive P\n"
    "  fun f[R, T: ";
  for(int i = 0; i < 25; i++)
    alias_dag += "Pair[";
  alias_dag += "R";
  for(int i = 0; i < 25; i++)
    alias_dag += "]";
  alias_dag += ", U: T!](u: U) => None\n";

  TEST_COMPILE(alias_dag.c_str());
  ASSERT_EQ(TK_CAP_ALIAS, type_start_cap(type_of("u")));
}

TEST_F(CapSeriesTest, TrailingViewTypeParamRefInAliasedUnion)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun f[R: A #read, X: (A #any | B ref), Y: X!](\n"
    "    r: R, b: B ref, x: X, y: Y) => None\n";

  TEST_COMPILE(src);

  ast_t* r_type = type_of("r");
  ast_t* b_ref = type_of("b");
  ast_t* x_type = type_of("x");
  ast_t* y_type = type_of("y");
  ASSERT_NE((void*)NULL, r_type);
  ASSERT_NE((void*)NULL, b_ref);
  ASSERT_NE((void*)NULL, x_type);
  ASSERT_NE((void*)NULL, y_type);

  ast_t* x_def = (ast_t*)ast_data(x_type);
  ast_t* tv_r = ast_dup(r_type);
  type_view(tv_r, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
    TK_NONE, tv_r);
  ast_t* u = ast_from(x_def, TK_UNIONTYPE);
  ast_append(u, tv_r);
  ast_append(u, ast_dup(b_ref));

  ast_t* x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, u);

  ast_t* y_dup = ast_dup(y_type);
  typeparam_set_cap(y_dup);
  ASSERT_EQ(TK_CAP_ANY, type_start_cap(y_dup));

  ast_t* upper = typeparam_upper(y_dup, &opt);
  ASSERT_NE((void*)NULL, upper);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(upper));
  ASSERT_EQ(2u, ast_childcount(upper));
  ASSERT_EQ(TK_TAG, type_cap(ast_child(upper)));
  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int r_count = 0;
  ASSERT_TRUE(cap_series_replay_split(ast_child(upper), {TK_REF, TK_NONE},
    r_caps, r_ephs, &r_count));
  ASSERT_EQ(1, r_count);
  ASSERT_EQ(TK_ISO, r_caps[0]);
  ASSERT_EQ(TK_NONE, r_ephs[0]);
  ast_free_unattached(upper);

  type_set_start_cap(y_dup, TK_VAL);
  ast_t* upper_val = typeparam_upper(y_dup, &opt);
  ASSERT_NE((void*)NULL, upper_val);
  ASSERT_EQ(1u, ast_childcount(upper_val));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(upper_val)));
  ASSERT_EQ(TK_TAG, type_cap(ast_child(upper_val)));
  ast_free_unattached(upper_val);

  type_set_start_cap(y_dup, TK_ISO);
  ast_t* upper_iso = typeparam_upper(y_dup, &opt);
  ASSERT_NE((void*)NULL, upper_iso);
  ASSERT_EQ(1u, ast_childcount(upper_iso));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(upper_iso)));
  ASSERT_EQ(TK_TAG, type_cap(ast_child(upper_iso)));
  ast_free_unattached(upper_iso);

  // (iso^->R)! produces {iso, val}, so narrowing to tag must drop it.
  type_set_start_cap(y_dup, TK_TAG);
  ASSERT_EQ((void*)NULL, typeparam_upper(y_dup, &opt));

  ast_free_unattached(y_dup);
}

TEST_F(CapSeriesTest, TrailingViewNominalEphemeralityMaps)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun f[X: (A #any | B ref), Y: X!,\n"
    "    V1: A #any, V2: V1, V3: V2!,\n"
    "    V4: V1!, V5: V4!, V6: V4](\n"
    "    a: A ref, b: B ref, x: X, y: Y,\n"
    "    v1: V1, v2: V2, v3: V3, v4: V4, v5: V5, v6: V6) => None\n";

  TEST_COMPILE(src);

  ast_t* a_ref = type_of("a");
  ast_t* b_ref = type_of("b");
  ast_t* x_type = type_of("x");
  ast_t* y_type = type_of("y");
  ast_t* v1_type = type_of("v1");
  ast_t* v2_type = type_of("v2");
  ast_t* v3_type = type_of("v3");
  ast_t* v4_type = type_of("v4");
  ast_t* v5_type = type_of("v5");
  ast_t* v6_type = type_of("v6");
  ASSERT_NE((void*)NULL, a_ref);
  ASSERT_NE((void*)NULL, b_ref);
  ASSERT_NE((void*)NULL, x_type);
  ASSERT_NE((void*)NULL, y_type);
  ASSERT_NE((void*)NULL, v1_type);
  ASSERT_NE((void*)NULL, v2_type);
  ASSERT_NE((void*)NULL, v3_type);
  ASSERT_NE((void*)NULL, v4_type);
  ASSERT_NE((void*)NULL, v5_type);
  ASSERT_NE((void*)NULL, v6_type);

  ast_t* x_def = (ast_t*)ast_data(x_type);
  ast_t* tv_nom = ast_dup(a_ref);
  type_set_start_cap(tv_nom, TK_CAP_READ);
  type_view(tv_nom, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO,
    TK_EPHEMERAL, TK_NONE, tv_nom);
  ast_t* u = ast_from(x_def, TK_UNIONTYPE);
  ast_append(u, tv_nom);
  ast_append(u, ast_dup(b_ref));
  ast_t* x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, u);

  ast_t* y_dup = ast_dup(y_type);
  typeparam_set_cap(y_dup);
  ASSERT_EQ(TK_CAP_ANY, type_start_cap(y_dup));

  ast_t* upper = typeparam_upper(y_dup, &opt);
  ASSERT_NE((void*)NULL, upper);
  ASSERT_EQ(2u, ast_childcount(upper));
  ASSERT_EQ(TK_TAG, type_cap(ast_child(upper)));
  ast_free_unattached(upper);

  ast_t* x_aliased = ast_dup(x_type);
  typeparam_set_cap(x_aliased);
  type_set_eph(x_aliased, TK_ALIASED);
  ast_t* upper_x = typeparam_upper(x_aliased, &opt);
  ASSERT_NE((void*)NULL, upper_x);
  ASSERT_EQ(2u, ast_childcount(upper_x));
  ASSERT_EQ(TK_TAG, type_cap(ast_child(upper_x)));
  ast_free_unattached(upper_x);
  ast_free_unattached(x_aliased);
  ast_free_unattached(y_dup);

  // Outer ^ on non-ephemeral iso->A ref produces (iso->A ref)^.
  ast_t* iso_v = ast_dup(a_ref);
  type_view(iso_v, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, iso_v);
  ast_t* u_iso = ast_from(x_def, TK_UNIONTYPE);
  ast_append(u_iso, ast_dup(iso_v));
  ast_append(u_iso, ast_dup(b_ref));
  x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, u_iso);

  ast_t* x_iso_aliased = ast_dup(x_type);
  typeparam_set_cap(x_iso_aliased);
  type_set_eph(x_iso_aliased, TK_ALIASED);
  ast_t* upper_iso_a = typeparam_upper(x_iso_aliased, &opt);
  ASSERT_NE((void*)NULL, upper_iso_a);
  ASSERT_EQ(2u, ast_childcount(upper_iso_a));
  ASSERT_EQ(TK_TAG, cap_single(ast_child(upper_iso_a)));
  ASSERT_EQ(TK_ALIASED, type_eph(ast_child(upper_iso_a)));
  ast_free_unattached(upper_iso_a);
  ast_free_unattached(x_iso_aliased);

  ast_t* x_eph = ast_dup(x_type);
  typeparam_set_cap(x_eph);
  type_set_eph(x_eph, TK_EPHEMERAL);
  ast_t* upper_eph = typeparam_upper(x_eph, &opt);
  ASSERT_NE((void*)NULL, upper_eph);
  ASSERT_EQ(2u, ast_childcount(upper_eph));
  ASSERT_EQ(TK_ISO, type_cap(ast_child(upper_eph)));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(ast_child(upper_eph)));
  ast_free_unattached(upper_eph);
  ast_free_unattached(x_eph);

  // A constraint can't be written with ^, so make V2's constraint V1^ and
  // V6's constraint V4^ here. The chains then compose ^, ! o ^, !!, and ^ o !.
  ast_t* v1_def = (ast_t*)ast_data(v1_type);
  ast_t* v2_def = (ast_t*)ast_data(v2_type);
  ast_t* v6_def = (ast_t*)ast_data(v6_type);

  ast_t* v2_con = ast_childidx(v2_def, 1);
  ast_t* v1_eph_ref = ast_dup(v1_type);
  type_set_eph(v1_eph_ref, TK_EPHEMERAL);
  ast_replace(&v2_con, v1_eph_ref);

  ast_t* v6_con = ast_childidx(v6_def, 1);
  ast_t* v4_eph_ref = ast_dup(v4_type);
  type_set_eph(v4_eph_ref, TK_EPHEMERAL);
  ast_replace(&v6_con, v4_eph_ref);

  // ^ (V2: V1^) turns iso->A ref into (iso->A ref)^.
  ast_t* v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, ast_dup(iso_v));
  ast_t* v2_dup = ast_dup(v2_type);
  typeparam_set_cap(v2_dup);
  ast_t* u_v2 = typeparam_upper(v2_dup, &opt);
  ASSERT_NE((void*)NULL, u_v2);
  ASSERT_EQ(TK_ISO, type_cap(u_v2));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(u_v2));
  ast_free_unattached(u_v2);
  ast_free_unattached(v2_dup);

  // ! o ^ (V3: V2!) maps iso->A ref to non-ephemeral iso.
  ast_t* v3_dup = ast_dup(v3_type);
  typeparam_set_cap(v3_dup);
  ast_t* u_v3 = typeparam_upper(v3_dup, &opt);
  ASSERT_NE((void*)NULL, u_v3);
  ASSERT_EQ(TK_ISO, type_cap(u_v3));
  ASSERT_EQ(TK_NONE, type_eph(u_v3));
  ast_free_unattached(u_v3);
  ast_free_unattached(v3_dup);

  // ^ o ! (V6: V4^) aliases non-ephemeral iso->A ref to iso! (tag).
  ast_t* v6_dup = ast_dup(v6_type);
  typeparam_set_cap(v6_dup);
  ast_t* u_v6_non = typeparam_upper(v6_dup, &opt);
  ASSERT_NE((void*)NULL, u_v6_non);
  ASSERT_EQ(TK_TAG, cap_single(u_v6_non));
  ASSERT_EQ(TK_ALIASED, type_eph(u_v6_non));
  ast_free_unattached(u_v6_non);
  ast_free_unattached(v6_dup);

  // On ephemeral iso^->A ref: ! o ^ strips ^, ^ o ! keeps ^, and !! aliases
  // to tag.
  ast_t* iso_eph_v = ast_dup(a_ref);
  type_view(iso_eph_v, CAPENTRY_VIEW_UPPER, TK_ISO, TK_EPHEMERAL, TK_ISO,
    TK_EPHEMERAL, TK_NONE, iso_eph_v);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, iso_eph_v);

  ast_t* v3_eph = ast_dup(v3_type);
  typeparam_set_cap(v3_eph);
  ast_t* u_v3_eph = typeparam_upper(v3_eph, &opt);
  ASSERT_NE((void*)NULL, u_v3_eph);
  ASSERT_EQ(TK_ISO, type_cap(u_v3_eph));
  ASSERT_EQ(TK_NONE, type_eph(u_v3_eph));
  ast_free_unattached(u_v3_eph);
  ast_free_unattached(v3_eph);

  ast_t* v6_eph = ast_dup(v6_type);
  typeparam_set_cap(v6_eph);
  ast_t* u_v6_eph = typeparam_upper(v6_eph, &opt);
  ASSERT_NE((void*)NULL, u_v6_eph);
  ASSERT_EQ(TK_ISO, type_cap(u_v6_eph));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(u_v6_eph));
  ast_free_unattached(u_v6_eph);
  ast_free_unattached(v6_eph);

  ast_t* v5_dup = ast_dup(v5_type);
  typeparam_set_cap(v5_dup);
  ast_t* u_v5 = typeparam_upper(v5_dup, &opt);
  ASSERT_NE((void*)NULL, u_v5);
  ASSERT_EQ(TK_TAG, cap_single(u_v5));
  ASSERT_EQ(TK_ALIASED, type_eph(u_v5));
  ast_free_unattached(u_v5);
  ast_free_unattached(v5_dup);

  ast_free_unattached(iso_v);
}

TEST_F(CapSeriesTest, TrailingViewBoxAnyNarrowing)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun f[Z: (A #any | B val)](a: A ref, bv: B val, z: Z) => None\n";

  TEST_COMPILE(src);

  ast_t* a_ref = type_of("a");
  ast_t* b_val = type_of("bv");
  ast_t* z_type = type_of("z");
  ASSERT_NE((void*)NULL, a_ref);
  ASSERT_NE((void*)NULL, b_val);
  ASSERT_NE((void*)NULL, z_type);

  ast_t* z_def = (ast_t*)ast_data(z_type);
  ast_t* box_any = ast_dup(a_ref);
  type_set_start_cap(box_any, TK_CAP_ANY);
  type_view(box_any, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, box_any);
  ast_t* u = ast_from(z_def, TK_UNIONTYPE);
  ast_append(u, box_any);
  ast_append(u, ast_dup(b_val));

  ast_t* z_con = ast_childidx(z_def, 1);
  ast_replace(&z_con, u);

  ast_t* z_dup = ast_dup(z_type);
  typeparam_set_cap(z_dup);
  ASSERT_EQ(TK_CAP_ALIAS, type_start_cap(z_dup));

  type_set_start_cap(z_dup, TK_BOX);
  ast_t* upper_box = typeparam_upper(z_dup, &opt);
  ASSERT_NE((void*)NULL, upper_box);
  ASSERT_EQ(1u, ast_childcount(upper_box));
  ASSERT_TRUE(cap_series_ends_in_view(ast_child(upper_box)));
  ast_free_unattached(upper_box);

  type_set_start_cap(z_dup, TK_VAL);
  ast_t* upper_val = typeparam_upper(z_dup, &opt);
  ASSERT_NE((void*)NULL, upper_val);
  ASSERT_EQ(2u, ast_childcount(upper_val));
  ast_free_unattached(upper_val);

  type_set_start_cap(z_dup, TK_REF);
  ASSERT_EQ((void*)NULL, typeparam_upper(z_dup, &opt));

  ast_free_unattached(z_dup);
}

TEST_F(CapSeriesTest, AliasedTrailingViewTypeParamMemberKeepsView)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun f[R: A iso, X: (R | B ref), Y: X!](\n"
    "    b: B ref, r: R, y: Y) => None\n";

  TEST_COMPILE(src);

  ast_t* b_ref = type_of("b");
  ast_t* r_type = type_of("r");
  ast_t* y_type = type_of("y");
  ASSERT_NE((void*)NULL, b_ref);
  ASSERT_NE((void*)NULL, r_type);
  ASSERT_NE((void*)NULL, y_type);

  ast_t* x_def = (ast_t*)ast_data(ast_childidx((ast_t*)ast_data(y_type), 1));
  ast_t* box_r = ast_dup(r_type);
  type_view(box_r, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, box_r);
  ast_t* u = ast_from(x_def, TK_UNIONTYPE);
  ast_append(u, box_r);
  ast_append(u, ast_dup(b_ref));

  ast_t* x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, u);

  ast_t* y_dup = ast_dup(y_type);
  typeparam_set_cap(y_dup);
  ASSERT_EQ(TK_CAP_ALIAS, type_start_cap(y_dup));

  ast_t* upper = typeparam_upper(y_dup, &opt);
  ASSERT_NE((void*)NULL, upper);
  ASSERT_EQ(2u, ast_childcount(upper));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(upper)));
  ASSERT_TRUE(cap_series_ends_in_view(ast_child(upper)));
  ASSERT_EQ(TK_TAG, type_cap(ast_child(upper)));
  ast_free_unattached(upper);
  ast_free_unattached(y_dup);
}

// Replaces `type` with an ephemeral copy. A written constraint can't hold `^`,
// so a test that needs one compiles a constraint without `^` and calls this on
// a node inside it.
static void make_ephemeral(ast_t* type)
{
  ast_t* eph = ast_dup(type);
  type_set_eph(eph, TK_EPHEMERAL);
  ast_replace(&type, eph);
}

TEST_F(CapSeriesTest, TypeParamLowerExactnessGuards)
{
  const char* src =
    "interface I\n"
    "class A is I\n"
    "class B is I\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun f[R: A #read,\n"
    "    L1: A #any, L2: (L1! & I box),\n"
    "    L3: (A iso & I #any),\n"
    "    L4: A #any, L5: (L4 & I val),\n"
    "    L6: (L4 & I tag), L7: (L4 & I #alias),\n"
    "    LA: A #any, LT: A trn, LR: A ref, LIso: A iso,\n"
    "    LI1: (A #any & I #any), LI2: (A ref & I ref),\n"
    "    LM1: ((A iso | B iso) & A #any*), LM2: LM1!,\n"
    "    LU1: (A iso & A iso), LU2: LU1!, LU3: LU2!,\n"
    "    LV1: ((A iso | A ref) & A #any), LV2: LV1!,\n"
    "    UA: Aliased[LIso], UI: (LIso! & I #any), UR: Aliased[LR],\n"
    "    EM: (A iso | B iso), LEM: (EM & A #any),\n"
    "    V1: A #any, V2: V1!](\n"
    "    r: R, a: A ref,\n"
    "    l1: L1, l2: L2, l3: L3, l4: L4, l5: L5, l6: L6, l7: L7,\n"
    "    la: LA, lt: LT, lr: LR, liso: LIso, li1: LI1, li2: LI2,\n"
    "    lm1: LM1, lm2: LM2, lu3: LU3, lv2: LV2,\n"
    "    ua: UA, ui: UI, ur: UR, em: EM, lem: LEM,\n"
    "    v1: V1, v2: V2) => None\n";

  TEST_COMPILE(src);

  ast_t* r_type = type_of("r");
  ast_t* a_ref = type_of("a");
  ast_t* l1_type = type_of("l1");
  ast_t* l2_type = type_of("l2");
  ast_t* l3_type = type_of("l3");
  ast_t* l4_type = type_of("l4");
  ast_t* l5_type = type_of("l5");
  ast_t* l6_type = type_of("l6");
  ast_t* l7_type = type_of("l7");
  ast_t* la_type = type_of("la");
  ast_t* lt_type = type_of("lt");
  ast_t* lr_type = type_of("lr");
  ast_t* liso_type = type_of("liso");
  ast_t* li1_type = type_of("li1");
  ast_t* li2_type = type_of("li2");
  ast_t* lm1_type = type_of("lm1");
  ast_t* lm2_type = type_of("lm2");
  ast_t* lu3_type = type_of("lu3");
  ast_t* lv2_type = type_of("lv2");
  ast_t* ua_type = type_of("ua");
  ast_t* ui_type = type_of("ui");
  ast_t* ur_type = type_of("ur");
  ast_t* em_type = type_of("em");
  ast_t* lem_type = type_of("lem");
  ast_t* v1_type = type_of("v1");
  ast_t* v2_type = type_of("v2");
  ASSERT_NE((void*)NULL, r_type);
  ASSERT_NE((void*)NULL, a_ref);
  ASSERT_NE((void*)NULL, l1_type);
  ASSERT_NE((void*)NULL, l2_type);
  ASSERT_NE((void*)NULL, l3_type);
  ASSERT_NE((void*)NULL, l4_type);
  ASSERT_NE((void*)NULL, l5_type);
  ASSERT_NE((void*)NULL, l6_type);
  ASSERT_NE((void*)NULL, l7_type);
  ASSERT_NE((void*)NULL, la_type);
  ASSERT_NE((void*)NULL, lt_type);
  ASSERT_NE((void*)NULL, lr_type);
  ASSERT_NE((void*)NULL, liso_type);
  ASSERT_NE((void*)NULL, li1_type);
  ASSERT_NE((void*)NULL, li2_type);
  ASSERT_NE((void*)NULL, lm1_type);
  ASSERT_NE((void*)NULL, lm2_type);
  ASSERT_NE((void*)NULL, lu3_type);
  ASSERT_NE((void*)NULL, lv2_type);
  ASSERT_NE((void*)NULL, ua_type);
  ASSERT_NE((void*)NULL, ui_type);
  ASSERT_NE((void*)NULL, ur_type);
  ASSERT_NE((void*)NULL, em_type);
  ASSERT_NE((void*)NULL, lem_type);
  ASSERT_NE((void*)NULL, v1_type);
  ASSERT_NE((void*)NULL, v2_type);

  // L3: (A iso & I tag), which no type can meet, so it can't be written
  ast_t* l3_con = ast_childidx((ast_t*)ast_data(l3_type), 1);
  ast_setid(ast_childidx(ast_childidx(l3_con, 1), 3), TK_TAG);

  // LM1: ((A iso^ | B iso) & A #any*)
  ast_t* lm1_con = ast_childidx((ast_t*)ast_data(lm1_type), 1);
  make_ephemeral(ast_child(ast_child(lm1_con)));

  // EM: (A iso^ | B iso)
  ast_t* em_con = ast_childidx((ast_t*)ast_data(em_type), 1);
  make_ephemeral(ast_child(em_con));

  // LM2 and LEM got their start capabilities from the constraints before the
  // `^` was added. These copies get them from the constraints with the `^`.
  ast_t* lm2_eph = ast_dup(lm2_type);
  typeparam_set_cap(lm2_eph);
  ASSERT_EQ(TK_CAP_SEND, type_start_cap(lm2_eph));
  ast_t* lem_eph = ast_dup(lem_type);
  typeparam_set_cap(lem_eph);
  ASSERT_EQ(TK_ISO, type_start_cap(lem_eph));

  EXPECT_EQ("(L1 #any ! & I box)", lower_bound(l2_type));
  EXPECT_EQ("none", lower_bound(l3_type));
  EXPECT_EQ("none", lower_bound(lm2_eph));
  ast_free_unattached(lm2_eph);
  EXPECT_EQ("(A tag & A tag)", lower_bound(lu3_type));
  EXPECT_EQ("((A tag | A ref) & A #alias)", lower_bound(lv2_type));
  EXPECT_EQ("LIso iso !", lower_bound(ua_type));
  EXPECT_EQ("(LIso iso ! & I tag)", lower_bound(ui_type));
  ast_t* lower_ur = typeparam_lower(ur_type, &opt);
  ASSERT_NE((void*)NULL, lower_ur);
  ASSERT_EQ(TK_REF, type_cap(lower_ur));
  ast_free_unattached(lower_ur);

  // Trailing-view constraint members (box->L4 & I val / tag / #alias).
  ast_t* l_defs[3] = {
    (ast_t*)ast_data(l5_type),
    (ast_t*)ast_data(l6_type),
    (ast_t*)ast_data(l7_type)
  };
  ast_t* l_types[3] = { l5_type, l6_type, l7_type };

  for(int i = 0; i < 3; i++)
  {
    ast_t* box_l4 = ast_dup(l4_type);
    type_view(box_l4, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
      TK_NONE, box_l4);
    ast_t* con = ast_childidx(l_defs[i], 1);
    ast_t* first = ast_child(con);
    ast_replace(&first, box_l4);
    EXPECT_EQ("none", lower_bound(l_types[i]));
  }

  ast_t* v1_def = (ast_t*)ast_data(v1_type);

  ast_t* box_any = ast_dup(a_ref);
  type_set_start_cap(box_any, TK_CAP_ANY);
  type_view(box_any, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, box_any);
  ast_t* v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, box_any);
  EXPECT_EQ("none", lower_bound(v1_type));

  ast_t* iso_read = ast_dup(a_ref);
  type_set_start_cap(iso_read, TK_CAP_READ);
  type_view(iso_read, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO,
    TK_EPHEMERAL, TK_NONE, iso_read);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, iso_read);
  EXPECT_EQ("none", lower_bound(v1_type));

  ast_t* ref_any = ast_dup(a_ref);
  type_set_start_cap(ref_any, TK_CAP_ANY);
  type_view(ref_any, CAPENTRY_VIEW_UPPER, TK_CAP_ANY, TK_NONE, TK_REF,
    TK_NONE, TK_NONE, ref_any);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, ref_any);
  ast_t* v1_aliased = ast_dup(v1_type);
  type_set_eph(v1_aliased, TK_ALIASED);
  EXPECT_EQ("A #any!", lower_bound(v1_aliased));
  ast_free_unattached(v1_aliased);

  ast_t* iso_v = ast_dup(a_ref);
  type_view(iso_v, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, iso_v);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, iso_v);
  EXPECT_EQ("A iso!", lower_bound(v2_type));
  ast_t* v1_outer_alias = ast_dup(v1_type);
  type_set_start_cap(v1_outer_alias, TK_ISO);
  type_set_eph(v1_outer_alias, TK_ALIASED);
  EXPECT_EQ("A iso!", lower_bound(v1_outer_alias));
  ast_free_unattached(v1_outer_alias);

  ast_t* v1_iso_ok = ast_dup(v1_type);
  type_set_start_cap(v1_iso_ok, TK_ISO);
  ast_t* lower_iso_v = typeparam_lower(v1_iso_ok, &opt);
  ASSERT_NE((void*)NULL, lower_iso_v);
  ASSERT_EQ(TK_ISO, type_cap(lower_iso_v));
  ASSERT_EQ(TK_NONE, type_eph(lower_iso_v));
  ast_free_unattached(lower_iso_v);
  ast_free_unattached(v1_iso_ok);

  ast_t* ref_v1_tv = ast_dup(v1_type);
  type_set_start_cap(ref_v1_tv, TK_ISO);
  type_set_eph(ref_v1_tv, TK_ALIASED);
  type_view(ref_v1_tv, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_REF,
    TK_NONE, TK_ALIASED, ref_v1_tv);
  EXPECT_EQ("A tag", lower_bound(ref_v1_tv));
  ast_free_unattached(ref_v1_tv);

  ast_t* box_v1_tv = ast_dup(v1_type);
  type_set_start_cap(box_v1_tv, TK_ISO);
  type_set_eph(box_v1_tv, TK_ALIASED);
  type_view(box_v1_tv, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX,
    TK_NONE, TK_ALIASED, box_v1_tv);
  ast_t* lower_box_tv = typeparam_lower(box_v1_tv, &opt);
  ASSERT_NE((void*)NULL, lower_box_tv);
  ASSERT_EQ(TK_TAG, cap_single(lower_box_tv));
  ast_free_unattached(lower_box_tv);
  ast_free_unattached(box_v1_tv);

  ast_t* ref_liso_alias = ast_dup(liso_type);
  type_set_eph(ref_liso_alias, TK_ALIASED);
  type_view(ref_liso_alias, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_REF,
    TK_NONE, TK_ALIASED, ref_liso_alias);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, ref_liso_alias);
  ast_t* v1_tag_r = ast_dup(v1_type);
  type_set_start_cap(v1_tag_r, TK_TAG);
  EXPECT_EQ("LIso tag", lower_bound(v1_tag_r));
  ast_free_unattached(v1_tag_r);

  ast_t* aliased_ref_liso = ast_dup(liso_type);
  type_view(aliased_ref_liso, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_REF,
    TK_NONE, TK_NONE, aliased_ref_liso);
  type_apply_eph(aliased_ref_liso, CAP_EPH_ALIAS, aliased_ref_liso);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, aliased_ref_liso);
  ast_t* v1_tag_a = ast_dup(v1_type);
  type_set_start_cap(v1_tag_a, TK_TAG);
  EXPECT_EQ("LIso iso !", lower_bound(v1_tag_a));
  ast_free_unattached(v1_tag_a);

  ast_t* iso_lm1 = ast_dup(lm1_type);
  type_view(iso_lm1, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, iso_lm1);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, iso_lm1);
  ast_t* v1_iso_lm1 = ast_dup(v1_type);
  type_set_start_cap(v1_iso_lm1, TK_ISO);
  EXPECT_EQ("none", lower_bound(v1_iso_lm1));
  ast_free_unattached(v1_iso_lm1);

  ast_t* conv_nom_read = ast_dup(a_ref);
  type_convert(conv_nom_read, CAPENTRY_ALIAS, TK_CAP_READ, TK_CAP_READ,
    TK_NONE, TK_NONE, conv_nom_read);
  ASSERT_FALSE(cap_series_empty(conv_nom_read));
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, conv_nom_read);
  ast_t* v1_nom_val = ast_dup(v1_type);
  type_set_start_cap(v1_nom_val, TK_VAL);
  ast_t* lower_nom_val = typeparam_lower(v1_nom_val, &opt);
  ASSERT_NE((void*)NULL, lower_nom_val);
  ASSERT_TRUE(cap_series_empty(lower_nom_val));
  ASSERT_EQ(TK_VAL, type_cap(lower_nom_val));
  ast_free_unattached(lower_nom_val);
  ast_free_unattached(v1_nom_val);

  ast_t* conv_nom_iso = ast_dup(a_ref);
  type_convert(conv_nom_iso, CAPENTRY_ALIAS, TK_ISO, TK_ISO, TK_NONE, TK_NONE,
    conv_nom_iso);
  ASSERT_FALSE(cap_series_empty(conv_nom_iso));
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, conv_nom_iso);
  EXPECT_EQ("A tag", lower_bound(v2_type));

  ast_t* conv_read = ast_dup(l1_type);
  type_convert(conv_read, CAPENTRY_ALIAS, TK_CAP_READ, TK_CAP_READ, TK_NONE,
    TK_NONE, conv_read);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, conv_read);
  ast_t* v1_val = ast_dup(v1_type);
  type_set_start_cap(v1_val, TK_VAL);
  EXPECT_EQ("none", lower_bound(v1_val));
  ast_free_unattached(v1_val);

  ast_t* conv_iso = ast_dup(r_type);
  type_convert(conv_iso, CAPENTRY_ALIAS, TK_ISO, TK_ISO, TK_NONE, TK_NONE,
    conv_iso);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, conv_iso);
  EXPECT_EQ("R iso !", lower_bound(v2_type));
  ast_t* v1_conv_alias = ast_dup(v1_type);
  type_set_start_cap(v1_conv_alias, TK_ISO);
  type_set_eph(v1_conv_alias, TK_ALIASED);
  EXPECT_EQ("R iso !", lower_bound(v1_conv_alias));
  ast_free_unattached(v1_conv_alias);

  ast_t* v1_conv_ok = ast_dup(v1_type);
  type_set_start_cap(v1_conv_ok, TK_ISO);
  ast_t* lower_conv = typeparam_lower(v1_conv_ok, &opt);
  ASSERT_NE((void*)NULL, lower_conv);
  ASSERT_EQ(TK_ISO, type_cap(lower_conv));
  ASSERT_EQ(TK_NONE, type_eph(lower_conv));
  ast_free_unattached(lower_conv);
  ast_free_unattached(v1_conv_ok);

  ast_t* ref_v1_alias = ast_dup(v1_type);
  type_set_start_cap(ref_v1_alias, TK_ISO);
  type_set_eph(ref_v1_alias, TK_ALIASED);
  type_view(ref_v1_alias, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_REF,
    TK_NONE, TK_ALIASED, ref_v1_alias);
  EXPECT_EQ("R tag", lower_bound(ref_v1_alias));
  ast_free_unattached(ref_v1_alias);

  ast_t* box_v1_alias = ast_dup(v1_type);
  type_set_start_cap(box_v1_alias, TK_ISO);
  type_set_eph(box_v1_alias, TK_ALIASED);
  type_view(box_v1_alias, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX,
    TK_NONE, TK_ALIASED, box_v1_alias);
  ast_t* lower_box_v1 = typeparam_lower(box_v1_alias, &opt);
  ASSERT_NE((void*)NULL, lower_box_v1);
  ASSERT_EQ(TK_TAG, cap_single(lower_box_v1));
  ast_free_unattached(lower_box_v1);
  ast_free_unattached(box_v1_alias);

  ast_t* iso_em = ast_dup(em_type);
  type_view(iso_em, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_ISO, TK_NONE,
    TK_NONE, iso_em);
  ast_t* lem_def = (ast_t*)ast_data(lem_type);
  ast_t* lem_con = ast_childidx(lem_def, 1);
  ast_t* lem_first = ast_child(lem_con);
  ast_replace(&lem_first, iso_em);
  EXPECT_EQ("none", lower_bound(lem_eph));
  ast_free_unattached(lem_eph);

  ast_t* conv_iso_alias = ast_dup(r_type);
  type_convert(conv_iso_alias, CAPENTRY_ALIAS, TK_ISO, TK_ISO, TK_NONE,
    TK_NONE, conv_iso_alias);
  type_set_eph(conv_iso_alias, TK_ALIASED);
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, conv_iso_alias);
  ast_t* v1_conv_tag = ast_dup(v1_type);
  type_set_start_cap(v1_conv_tag, TK_TAG);
  ast_t* lower_conv_tag = typeparam_lower(v1_conv_tag, &opt);
  ASSERT_NE((void*)NULL, lower_conv_tag);
  ASSERT_EQ(TK_TAG, cap_single(lower_conv_tag));
  ast_free_unattached(lower_conv_tag);
  ast_free_unattached(v1_conv_tag);

  ast_t* conv_view_alias = ast_dup(r_type);
  type_convert(conv_view_alias, CAPENTRY_ALIAS, TK_ISO, TK_ISO, TK_NONE,
    TK_NONE, conv_view_alias);
  type_view(conv_view_alias, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_REF,
    TK_NONE, TK_ALIASED, conv_view_alias);
  ASSERT_TRUE(cap_series_has_conversion(conv_view_alias));
  ASSERT_TRUE(cap_series_ends_in_view(conv_view_alias));
  v1_con = ast_childidx(v1_def, 1);
  ast_replace(&v1_con, conv_view_alias);
  ast_t* v1_cv_tag = ast_dup(v1_type);
  type_set_start_cap(v1_cv_tag, TK_TAG);
  ast_t* lower_cv_tag = typeparam_lower(v1_cv_tag, &opt);
  ASSERT_NE((void*)NULL, lower_cv_tag);
  ASSERT_EQ(TK_TAG, cap_single(lower_cv_tag));
  ast_free_unattached(lower_cv_tag);
  ast_free_unattached(v1_cv_tag);

  ast_t* box_la = ast_dup(la_type);
  type_view(box_la, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, box_la);
  EXPECT_EQ("A val", lower_bound(box_la));
  ast_free_unattached(box_la);

  ast_t* read_lt = ast_dup(lt_type);
  type_view(read_lt, CAPENTRY_VIEW_UPPER, TK_BOX, TK_NONE, TK_CAP_READ,
    TK_NONE, TK_NONE, read_lt);
  EXPECT_EQ("A trn^", lower_bound(read_lt));
  ast_free_unattached(read_lt);

  ast_t* box_li1 = ast_dup(li1_type);
  type_view(box_li1, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, box_li1);
  EXPECT_EQ("(A val & I val)", lower_bound(box_li1));
  ast_free_unattached(box_li1);

  ast_t* box_lr = ast_dup(lr_type);
  type_view(box_lr, CAPENTRY_VIEW_UPPER, TK_BOX, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, box_lr);
  ast_t* lower_lr = typeparam_lower(box_lr, &opt);
  ASSERT_NE((void*)NULL, lower_lr);
  ASSERT_EQ(TK_BOX, type_cap(lower_lr));
  ast_free_unattached(lower_lr);
  ast_free_unattached(box_lr);

  ast_t* box_li2 = ast_dup(li2_type);
  type_view(box_li2, CAPENTRY_VIEW_UPPER, TK_BOX, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, box_li2);
  ast_t* lower_li2 = typeparam_lower(box_li2, &opt);
  ASSERT_NE((void*)NULL, lower_li2);
  ASSERT_EQ(TK_ISECTTYPE, ast_id(lower_li2));
  ASSERT_EQ(TK_BOX, type_cap(ast_child(lower_li2)));
  ast_free_unattached(lower_li2);
  ast_free_unattached(box_li2);
}

TEST_F(CapSeriesTest, ConversionEndingConstraintAliasing)
{
  const char* src =
    "class A\n"
    "class B\n"
    "primitive P\n"
    "  fun f[R: A #read, X: (A #any | B ref), Y: X!](\n"
    "    a: A ref, r: R, b: B ref, x: X, y: Y) => None\n";

  TEST_COMPILE(src);

  ast_t* a_ref = type_of("a");
  ast_t* r_type = type_of("r");
  ast_t* b_ref = type_of("b");
  ast_t* x_type = type_of("x");
  ast_t* y_type = type_of("y");
  ASSERT_NE((void*)NULL, a_ref);
  ASSERT_NE((void*)NULL, r_type);
  ASSERT_NE((void*)NULL, b_ref);
  ASSERT_NE((void*)NULL, x_type);
  ASSERT_NE((void*)NULL, y_type);

  ast_t* x_def = (ast_t*)ast_data(x_type);
  ast_t* conv_r = ast_dup(r_type);
  type_convert(conv_r, CAPENTRY_ALIAS, TK_ISO, TK_ISO, TK_NONE, TK_NONE,
    conv_r);
  ast_t* u = ast_from(x_def, TK_UNIONTYPE);
  ast_append(u, conv_r);
  ast_append(u, ast_dup(b_ref));
  ast_t* x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, u);

  ast_t* y_dup = ast_dup(y_type);
  typeparam_set_cap(y_dup);
  ASSERT_EQ(TK_CAP_ALIAS, type_start_cap(y_dup));

  ast_t* upper_norm = typeparam_upper(y_dup, &opt);
  ASSERT_NE((void*)NULL, upper_norm);
  ASSERT_EQ(2u, ast_childcount(upper_norm));
  ASSERT_EQ(TK_ISO, type_cap(ast_child(upper_norm)));
  ASSERT_EQ(TK_ALIASED, type_eph(ast_child(upper_norm)));
  ast_free_unattached(upper_norm);

  type_set_eph(y_dup, TK_EPHEMERAL);
  ast_t* upper = typeparam_upper(y_dup, &opt);
  ASSERT_NE((void*)NULL, upper);
  ASSERT_EQ(2u, ast_childcount(upper));
  ASSERT_EQ(TK_ISO, type_cap(ast_child(upper)));
  ASSERT_EQ(TK_ALIASED, type_eph(ast_child(upper)));
  ast_free_unattached(upper);

  ast_t* x_eph = ast_dup(x_type);
  typeparam_set_cap(x_eph);
  type_set_eph(x_eph, TK_EPHEMERAL);
  ast_t* upper_x_eph = typeparam_upper(x_eph, &opt);
  ASSERT_NE((void*)NULL, upper_x_eph);
  ASSERT_EQ(2u, ast_childcount(upper_x_eph));
  ASSERT_EQ(TK_ISO, type_cap(ast_child(upper_x_eph)));
  ASSERT_EQ(TK_EPHEMERAL, type_eph(ast_child(upper_x_eph)));
  ast_free_unattached(upper_x_eph);
  ast_free_unattached(x_eph);

  // typeparam_upper keeps the TK_ALIASED before a conversion that isn't
  // written on an alias.
  ast_t* y_conv = ast_dup(y_type);
  typeparam_set_cap(y_conv);
  type_convert(y_conv, CAPENTRY_CONSUME, TK_ISO, TK_ISO, TK_NONE, TK_NONE,
    y_conv);
  type_set_eph(y_conv, TK_NONE);
  ast_t* upper_conv = typeparam_upper(y_conv, &opt);
  ASSERT_NE((void*)NULL, upper_conv);
  ASSERT_EQ(2u, ast_childcount(upper_conv));
  ASSERT_EQ(TK_ISO, type_cap(ast_child(upper_conv)));
  ASSERT_EQ(TK_ALIASED, type_eph(ast_child(upper_conv)));
  ast_free_unattached(upper_conv);

  ast_free_unattached(y_conv);
  ast_free_unattached(y_dup);

  ast_t* conv_nom = ast_dup(a_ref);
  type_convert(conv_nom, CAPENTRY_ALIAS, TK_CAP_READ, TK_CAP_READ, TK_NONE,
    TK_NONE, conv_nom);
  ASSERT_FALSE(cap_series_empty(conv_nom));
  ast_t* u_nom = ast_from(x_def, TK_UNIONTYPE);
  ast_append(u_nom, conv_nom);
  ast_append(u_nom, ast_dup(b_ref));
  x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, u_nom);

  ast_t* x_val = ast_dup(x_type);
  type_set_start_cap(x_val, TK_VAL);
  ast_t* upper_nom = typeparam_upper(x_val, &opt);
  ASSERT_NE((void*)NULL, upper_nom);
  ASSERT_EQ(1u, ast_childcount(upper_nom));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(upper_nom)));
  ASSERT_TRUE(cap_series_empty(ast_child(upper_nom)));
  ASSERT_EQ(TK_VAL, type_cap(ast_child(upper_nom)));
  ast_free_unattached(upper_nom);
  ast_free_unattached(x_val);
}

TEST_F(CapSeriesTest, EphemeralCapSetNominalIntersectionsAndNarrowing)
{
  const char* src =
    "class A\n"
    "class B\n"
    "interface I\n"
    "interface J\n"
    "primitive P\n"
    "  fun f[X: A #any, Y: X!](a: A ref, bv: B val, i_tag: I tag,\n"
    "    j_iso: J iso, j_trn: J trn, x: X, y: Y) => None\n";

  TEST_COMPILE(src);

  ast_t* a_ref = type_of("a");
  ast_t* b_val = type_of("bv");
  ast_t* i_tag = type_of("i_tag");
  ast_t* j_iso = type_of("j_iso");
  ast_t* j_trn = type_of("j_trn");
  ast_t* x_type = type_of("x");
  ast_t* y_type = type_of("y");
  ASSERT_NE((void*)NULL, a_ref);
  ASSERT_NE((void*)NULL, b_val);
  ASSERT_NE((void*)NULL, i_tag);
  ASSERT_NE((void*)NULL, j_iso);
  ASSERT_NE((void*)NULL, j_trn);
  ASSERT_NE((void*)NULL, x_type);
  ASSERT_NE((void*)NULL, y_type);

  ast_t* x_def = (ast_t*)ast_data(x_type);
  ast_t* send_eph = ast_dup(a_ref);
  type_set_start_cap(send_eph, TK_CAP_SEND);
  type_set_eph(send_eph, TK_EPHEMERAL);
  ast_t* a_val = ast_dup(a_ref);
  type_set_start_cap(a_val, TK_VAL);

  // #send^ denotes {iso^, val, tag}: intersecting with val yields val.
  ast_t* isect = ast_from(x_def, TK_ISECTTYPE);
  ast_append(isect, ast_dup(send_eph));
  ast_append(isect, a_val);
  ast_t* x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, isect);

  ast_t* x_dup = ast_dup(x_type);
  typeparam_set_cap(x_dup);
  ASSERT_EQ(TK_VAL, type_start_cap(x_dup));
  ast_free_unattached(x_dup);

  // Narrowing (A #send^ | B val) to val retains both A val and B val.
  ast_t* u_send = ast_from(x_def, TK_UNIONTYPE);
  ast_append(u_send, send_eph);
  ast_append(u_send, ast_dup(b_val));
  x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, u_send);

  ast_t* x_val = ast_dup(x_type);
  type_set_start_cap(x_val, TK_VAL);
  ast_t* upper_val = typeparam_upper(x_val, &opt);
  ASSERT_NE((void*)NULL, upper_val);
  ASSERT_EQ(2u, ast_childcount(upper_val));
  ASSERT_EQ(TK_VAL, type_cap(ast_child(upper_val)));
  ASSERT_EQ(TK_NONE, type_eph(ast_child(upper_val)));
  ast_free_unattached(upper_val);
  ast_free_unattached(x_val);

  // #any* intersections are order-independent for both iso and trn.
  // Y is X!, a tag for an iso and a box for a trn.
  ast_t* any_star = ast_dup(a_ref);
  type_set_start_cap(any_star, TK_CAP_ANY_STAR);
  ast_t* i_any = ast_dup(i_tag);
  ast_setid(ast_childidx(i_any, 3), TK_CAP_ANY);

  ast_t* isect_iso1 = ast_from(x_def, TK_ISECTTYPE);
  ast_append(isect_iso1, ast_dup(any_star));
  ast_append(isect_iso1, ast_dup(i_any));
  ast_append(isect_iso1, ast_dup(j_iso));
  x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, isect_iso1);

  ast_t* x_iso1 = ast_dup(x_type);
  typeparam_set_cap(x_iso1);
  ASSERT_EQ(TK_ISO, type_start_cap(x_iso1));
  ast_free_unattached(x_iso1);

  ast_t* y_iso1 = ast_dup(y_type);
  typeparam_set_cap(y_iso1);
  ASSERT_EQ(TK_TAG, type_start_cap(y_iso1));
  ast_free_unattached(y_iso1);

  ast_t* isect_iso2 = ast_from(x_def, TK_ISECTTYPE);
  ast_append(isect_iso2, ast_dup(any_star));
  ast_append(isect_iso2, ast_dup(j_iso));
  ast_append(isect_iso2, ast_dup(i_any));
  x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, isect_iso2);

  ast_t* x_iso2 = ast_dup(x_type);
  typeparam_set_cap(x_iso2);
  ASSERT_EQ(TK_ISO, type_start_cap(x_iso2));
  ast_free_unattached(x_iso2);

  ast_t* y_iso2 = ast_dup(y_type);
  typeparam_set_cap(y_iso2);
  ASSERT_EQ(TK_TAG, type_start_cap(y_iso2));
  ast_free_unattached(y_iso2);

  ast_t* isect_trn1 = ast_from(x_def, TK_ISECTTYPE);
  ast_append(isect_trn1, ast_dup(any_star));
  ast_append(isect_trn1, ast_dup(i_any));
  ast_append(isect_trn1, ast_dup(j_trn));
  x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, isect_trn1);

  ast_t* x_trn1 = ast_dup(x_type);
  typeparam_set_cap(x_trn1);
  ASSERT_EQ(TK_TRN, type_start_cap(x_trn1));
  ast_free_unattached(x_trn1);

  ast_t* y_trn1 = ast_dup(y_type);
  typeparam_set_cap(y_trn1);
  ASSERT_EQ(TK_BOX, type_start_cap(y_trn1));
  ast_free_unattached(y_trn1);

  ast_t* isect_trn2 = ast_from(x_def, TK_ISECTTYPE);
  ast_append(isect_trn2, any_star);
  ast_append(isect_trn2, ast_dup(j_trn));
  ast_append(isect_trn2, i_any);
  x_con = ast_childidx(x_def, 1);
  ast_replace(&x_con, isect_trn2);

  ast_t* x_trn2 = ast_dup(x_type);
  typeparam_set_cap(x_trn2);
  ASSERT_EQ(TK_TRN, type_start_cap(x_trn2));
  ast_free_unattached(x_trn2);

  ast_t* y_trn2 = ast_dup(y_type);
  typeparam_set_cap(y_trn2);
  ASSERT_EQ(TK_BOX, type_start_cap(y_trn2));
  ast_free_unattached(y_trn2);
}

TEST_F(CapSeriesTest, TrailingViewOfEphemeralTypeParam)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type Eph[X: Any #any] is X^\n"
    "primitive P\n"
    "  fun f[R: A iso, ER: A iso, ET: A trn,\n"
    "    T: (A #any | B ref), U: T!](\n"
    "    r: R, er: ER, et: ET, b_ref: B ref, b_iso: Eph[B iso],\n"
    "    t: T, u: U) => None\n";

  TEST_COMPILE(src);

  ast_t* r_type = type_of("r");
  ast_t* er_type = type_of("er");
  ast_t* et_type = type_of("et");
  ast_t* b_ref = type_of("b_ref");
  ast_t* b_iso = type_of("b_iso");
  ast_t* t_type = type_of("t");
  ast_t* u_type = type_of("u");
  ASSERT_NE((void*)NULL, r_type);
  ASSERT_NE((void*)NULL, er_type);
  ASSERT_NE((void*)NULL, et_type);
  ASSERT_NE((void*)NULL, b_ref);
  ASSERT_NE((void*)NULL, b_iso);
  ASSERT_NE((void*)NULL, t_type);
  ASSERT_NE((void*)NULL, u_type);

  // ER: A iso^, ET: A trn^
  make_ephemeral(ast_childidx((ast_t*)ast_data(er_type), 1));
  make_ephemeral(ast_childidx((ast_t*)ast_data(et_type), 1));

  ast_t* t_def = (ast_t*)ast_data(t_type);

  // iso->ER, ref->ER, and trn->ER preserve ER's ephemeral iso^ state.
  token_id views[3] = { TK_ISO, TK_REF, TK_TRN };

  for(int i = 0; i < 3; i++)
  {
    ast_t* v_er = ast_dup(er_type);
    type_view(v_er, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, views[i], TK_NONE,
      TK_NONE, v_er);
    ast_t* u_ref = ast_from(t_def, TK_UNIONTYPE);
    ast_append(u_ref, ast_dup(v_er));
    ast_append(u_ref, ast_dup(b_ref));
    ast_t* t_con = ast_childidx(t_def, 1);
    ast_replace(&t_con, u_ref);

    ast_t* u_dup = ast_dup(u_type);
    typeparam_set_cap(u_dup);
    ASSERT_EQ(TK_CAP_ANY, type_start_cap(u_dup));
    ast_free_unattached(u_dup);

    ast_t* u_iso = ast_from(t_def, TK_UNIONTYPE);
    ast_append(u_iso, v_er);
    ast_append(u_iso, ast_dup(b_iso));
    t_con = ast_childidx(t_def, 1);
    ast_replace(&t_con, u_iso);

    ast_t* u_narrow = ast_dup(u_type);
    typeparam_set_cap(u_narrow);
    ASSERT_EQ(TK_ISO, type_start_cap(u_narrow));
    type_set_eph(u_narrow, TK_EPHEMERAL);
    ast_t* upper = typeparam_upper(u_narrow, &opt);
    ASSERT_NE((void*)NULL, upper);
    ASSERT_EQ(2u, ast_childcount(upper));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(upper)));
    ast_t* member_upper = typeparam_upper(ast_child(upper), &opt);
    ASSERT_NE((void*)NULL, member_upper);
    ASSERT_EQ(TK_ISO, type_cap(member_upper));
    ASSERT_EQ(TK_EPHEMERAL, type_eph(member_upper));
    ast_free_unattached(member_upper);
    ast_free_unattached(upper);
    ast_free_unattached(u_narrow);
  }

  // Non-TK_NONE type_start_eph on trailing-view typeparamrefs:
  // ref->R! aliases iso -> tag, ref->ER! aliases iso^ -> iso, and
  // ref->R^ consumes iso -> iso^.
  ast_t* ref_r_alias = ast_dup(r_type);
  type_set_eph(ref_r_alias, TK_ALIASED);
  type_view(ref_r_alias, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_REF,
    TK_NONE, TK_ALIASED, ref_r_alias);
  ASSERT_EQ(TK_ALIASED, type_start_eph(ref_r_alias));
  ast_t* u_r_alias = ast_from(t_def, TK_UNIONTYPE);
  ast_append(u_r_alias, ref_r_alias);
  ast_append(u_r_alias, ast_dup(b_ref));
  ast_t* t_con = ast_childidx(t_def, 1);
  ast_replace(&t_con, u_r_alias);

  ast_t* t_r_alias = ast_dup(t_type);
  typeparam_set_cap(t_r_alias);
  ASSERT_EQ(TK_CAP_ALIAS, type_start_cap(t_r_alias));
  type_set_start_cap(t_r_alias, TK_ISO);
  ASSERT_EQ((void*)NULL, typeparam_upper(t_r_alias, &opt));
  ast_free_unattached(t_r_alias);

  ast_t* ref_er_alias = ast_dup(er_type);
  type_set_eph(ref_er_alias, TK_ALIASED);
  type_view(ref_er_alias, CAPENTRY_VIEW_UPPER, TK_ISO, TK_NONE, TK_REF,
    TK_NONE, TK_ALIASED, ref_er_alias);
  ASSERT_EQ(TK_ALIASED, type_start_eph(ref_er_alias));
  ast_t* u_er_alias = ast_from(t_def, TK_UNIONTYPE);
  ast_append(u_er_alias, ref_er_alias);
  ast_append(u_er_alias, ast_dup(b_ref));
  t_con = ast_childidx(t_def, 1);
  ast_replace(&t_con, u_er_alias);

  ast_t* t_er_alias = ast_dup(t_type);
  typeparam_set_cap(t_er_alias);
  ASSERT_EQ(TK_CAP_ANY, type_start_cap(t_er_alias));
  type_set_start_cap(t_er_alias, TK_ISO);
  ast_t* upper_t_er = typeparam_upper(t_er_alias, &opt);
  ASSERT_NE((void*)NULL, upper_t_er);
  ASSERT_EQ(1u, ast_childcount(upper_t_er));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(upper_t_er)));
  ast_free_unattached(upper_t_er);
  ast_free_unattached(t_er_alias);

  ast_t* u_er_alias_dup = ast_dup(u_type);
  typeparam_set_cap(u_er_alias_dup);
  ASSERT_EQ(TK_CAP_ALIAS, type_start_cap(u_er_alias_dup));
  type_set_start_cap(u_er_alias_dup, TK_ISO);
  ASSERT_EQ((void*)NULL, typeparam_upper(u_er_alias_dup, &opt));
  ast_free_unattached(u_er_alias_dup);

  ast_t* ref_r_eph = ast_dup(r_type);
  type_set_eph(ref_r_eph, TK_EPHEMERAL);
  type_view(ref_r_eph, CAPENTRY_VIEW_UPPER, TK_ISO, TK_EPHEMERAL, TK_REF,
    TK_NONE, TK_EPHEMERAL, ref_r_eph);
  ASSERT_EQ(TK_EPHEMERAL, type_start_eph(ref_r_eph));
  ast_t* u_r_eph = ast_from(t_def, TK_UNIONTYPE);
  ast_append(u_r_eph, ref_r_eph);
  ast_append(u_r_eph, ast_dup(b_ref));
  t_con = ast_childidx(t_def, 1);
  ast_replace(&t_con, u_r_eph);

  ast_t* u_r_eph_dup = ast_dup(u_type);
  typeparam_set_cap(u_r_eph_dup);
  ASSERT_EQ(TK_CAP_ANY, type_start_cap(u_r_eph_dup));
  type_set_start_cap(u_r_eph_dup, TK_ISO);
  ast_t* upper_r_eph = typeparam_upper(u_r_eph_dup, &opt);
  ASSERT_NE((void*)NULL, upper_r_eph);
  ASSERT_EQ(1u, ast_childcount(upper_r_eph));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(upper_r_eph)));
  ast_free_unattached(upper_r_eph);
  ast_free_unattached(u_r_eph_dup);

  // trn->ET is a trn, without the ^ of ET (U gets #read, not #any).
  ast_t* trn_et = ast_dup(et_type);
  type_view(trn_et, CAPENTRY_VIEW_UPPER, TK_TRN, TK_NONE, TK_TRN, TK_NONE,
    TK_NONE, trn_et);
  ast_t* u_trn = ast_from(t_def, TK_UNIONTYPE);
  ast_append(u_trn, trn_et);
  ast_append(u_trn, ast_dup(b_ref));
  t_con = ast_childidx(t_def, 1);
  ast_replace(&t_con, u_trn);

  ast_t* u_et = ast_dup(u_type);
  typeparam_set_cap(u_et);
  ASSERT_EQ(TK_CAP_READ, type_start_cap(u_et));
  ast_free_unattached(u_et);

  // ref->ET keeps the ^ of ET (U gets #any).
  ast_t* ref_et = ast_dup(et_type);
  type_view(ref_et, CAPENTRY_VIEW_UPPER, TK_TRN, TK_NONE, TK_REF, TK_NONE,
    TK_NONE, ref_et);
  ast_t* u_ref_et = ast_from(t_def, TK_UNIONTYPE);
  ast_append(u_ref_et, ref_et);
  ast_append(u_ref_et, ast_dup(b_ref));
  t_con = ast_childidx(t_def, 1);
  ast_replace(&t_con, u_ref_et);

  ast_t* u_ref = ast_dup(u_type);
  typeparam_set_cap(u_ref);
  ASSERT_EQ(TK_CAP_ANY, type_start_cap(u_ref));
  ast_free_unattached(u_ref);
}

static const char* const arrow_mods_src =
  "class Counter\n"
  "  var n: U64 = 0\n"
  "class Cell[A]\n"
  "  var item: A\n"
  "  new create(x: A) => item = consume x\n"
  "primitive P\n"
  "  fun f[A: Counter ref, B: Counter val, R: Counter #read](\n"
  "    c_iso: Cell[A] iso, c_trn: Cell[A] trn, c_ref: Cell[A] ref,\n"
  "    c_val: Cell[A] val, c_box: Cell[A] box, r_read: R, a: A, b: B, r: R)\n"
  "  =>\n"
  "    None";

// Steps recorded on an arrow fold to what applying them one at a time does,
// in at most two entries.
TEST_F(CapSeriesTest, ArrowModsFoldLikeSteps)
{
  TEST_COMPILE(arrow_mods_src);

  const cap_eph_op_t all_ops[] = {CAP_EPH_ALIAS, CAP_EPH_ALIAS_KEEP_EPH,
    CAP_EPH_CONSUME, CAP_EPH_UNALIAS, CAP_EPH_STRIP};
  const size_t op_count = sizeof(all_ops) / sizeof(all_ops[0]);
  // Only iso and trn track `^` and `!`. A capability that doesn't track them
  // has no ephemerality, and no step gives it one.
  const std::pair<token_id, token_id> states[] = {
    {TK_ISO, TK_EPHEMERAL}, {TK_ISO, TK_NONE}, {TK_ISO, TK_ALIASED},
    {TK_TRN, TK_EPHEMERAL}, {TK_TRN, TK_NONE}, {TK_TRN, TK_ALIASED},
    {TK_REF, TK_NONE}, {TK_VAL, TK_NONE}};

  for(size_t len = 1; len <= 3; len++)
  {
    size_t total = 1;

    for(size_t i = 0; i < len; i++)
      total *= op_count;

    for(size_t n = 0; n < total; n++)
    {
      cap_eph_op_t seq[3];
      size_t k = n;

      for(size_t i = 0; i < len; i++)
      {
        seq[i] = all_ops[k % op_count];
        k /= op_count;
      }

      ast_t* arrow = make_test_arrow(type_of("c_iso"), type_of("a"));

      for(size_t i = 0; i < len; i++)
        arrow_mods_append(arrow, seq[i], arrow);

      cap_eph_op_t stored[2];
      ASSERT_LE(arrow_mods_ops(arrow, stored), (size_t)2);

      for(auto& state : states)
      {
        token_id cap = state.first;
        token_id eph = state.second;
        token_id expect = eph;

        for(size_t i = 0; i < len; i++)
          expect = cap_apply_eph(cap, expect, seq[i]);

        ASSERT_EQ(expect, arrow_mods_apply(arrow, cap, eph));
      }

      ast_free_unattached(arrow);
    }
  }
}

// Whole-type steps print outside parentheses around the arrow, one pair for
// each text that type_modifier_text returns.
TEST_F(CapSeriesTest, ArrowModsPrint)
{
  TEST_COMPILE(arrow_mods_src);

  ast_t* bare = make_test_arrow(type_of("c_iso"), type_of("a"));
  std::string base = ast_print_type(bare, opt.strtab);

  struct
  {
    cap_eph_op_t ops[2];
    size_t count;
    std::string expect;
    std::vector<std::string> texts;
  } cases[] = {
    {{CAP_EPH_ALIAS}, 1, "(" + base + ")!", {"!"}},
    {{CAP_EPH_CONSUME}, 1, "(" + base + ")^", {"^"}},
    {{CAP_EPH_ALIAS, CAP_EPH_ALIAS}, 2, "((" + base + ")!)!", {"!", "!"}},
    {{CAP_EPH_ALIAS, CAP_EPH_CONSUME}, 2, "((" + base + ")!)^", {"!", "^"}},
    {{CAP_EPH_CONSUME, CAP_EPH_ALIAS}, 2, "((" + base + ")^)!", {"^", "!"}},
    {{CAP_EPH_UNALIAS}, 1, "(" + base + ") unaliased", {"unaliased"}},
    {{CAP_EPH_ALIAS, CAP_EPH_UNALIAS}, 2, "((" + base + ")!) unaliased",
      {"!", "unaliased"}},
    {{CAP_EPH_UNALIAS, CAP_EPH_CONSUME}, 2, "((" + base + ") unaliased)^",
      {"unaliased", "^"}},
    {{CAP_EPH_UNALIAS, CAP_EPH_STRIP}, 2, "(((" + base + ") unaliased)^)!",
      {"unaliased", "^", "!"}},
  };

  for(auto& c : cases)
  {
    ast_t* arrow = ast_dup(bare);

    for(size_t i = 0; i < c.count; i++)
      arrow_mods_append(arrow, c.ops[i], arrow);

    ASSERT_EQ(c.expect, std::string(ast_print_type(arrow, opt.strtab)));

    std::vector<std::string> texts;
    const char* text;

    for(size_t i = 0; (text = type_modifier_text(arrow, i)) != NULL; i++)
      texts.push_back(text);

    ASSERT_EQ(c.texts, texts) << c.expect;
    ast_free_unattached(arrow);
  }

  ASSERT_EQ(base, std::string(ast_print_type(bare, opt.strtab)));
  ASSERT_EQ((const char*)NULL, type_modifier_text(bare, 0));
  ast_free_unattached(bare);
}

static void expect_possible_caps(ast_t* type,
  std::vector<std::pair<token_id, token_id>> expect, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  ASSERT_TRUE(viewpoint_possible_caps(type, caps, ephs, &count, opt));
  std::string got;

  for(int i = 0; i < count; i++)
    got += std::string(cap_print(caps[i])) + cap_print(ephs[i]) + " ";

  ASSERT_EQ(expect.size(), (size_t)count) << got;

  for(auto& p : expect)
  {
    bool found = false;

    for(int i = 0; i < count; i++)
    {
      if((caps[i] == p.first) && (ephs[i] == p.second))
        found = true;
    }

    ASSERT_TRUE(found) << cap_print(p.first) << " "
      << cap_print(p.second);
  }
}

// If the left side can't be iso or trn, viewpoint_arrow_apply_eph records no
// alias where one on the right side gives the same result. It drops a record
// that changes no capability the arrow can have, and possible caps apply the
// record to each capability before any join.
TEST_F(CapSeriesTest, ArrowApplyEphRecordsOnlyWhereItMatters)
{
  TEST_COMPILE(arrow_mods_src);

  // No iso or trn on the left, and a ref on the right: the same step on the
  // right side is exact.
  const char* plain_lefts[] = {"c_ref", "c_val", "c_box", "r_read"};

  for(const char* left : plain_lefts)
  {
    ast_t* arrow = make_test_arrow(type_of(left), type_of("a"));
    ASSERT_EQ(VIEWPOINT_EPH_NOT_APPLICABLE,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt)) << left;
    ASSERT_TRUE(arrow_mods_empty(arrow));
    ast_free_unattached(arrow);
  }

  // R->iso is a val at R = val, and val aliases as itself. A `!` on the right
  // side gives a tag there. Consuming is exact on the right side.
  {
    ast_t* arrow = make_test_arrow(type_of("r_read"), type_of("c_iso"));
    ASSERT_EQ(VIEWPOINT_EPH_NOT_APPLICABLE,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_CONSUME, arrow, &opt));
    ASSERT_TRUE(arrow_mods_empty(arrow));
    ast_free_unattached(arrow);

    for(cap_eph_op_t op : {CAP_EPH_ALIAS, CAP_EPH_ALIAS_KEEP_EPH})
    {
      arrow = make_test_arrow(type_of("r_read"), type_of("c_iso"));
      ASSERT_EQ(VIEWPOINT_EPH_RECORDED,
        viewpoint_arrow_apply_eph(arrow, op, arrow, &opt));
      expect_possible_caps(arrow, {{TK_TAG, TK_NONE}, {TK_VAL, TK_NONE}}, &opt);
      ast_free_unattached(arrow);
    }
  }

  // A tag left side can't read the right side, so there is no viewpoint to
  // record a step on.
  {
    ast_t* tag_left = ast_from(type_of("a"), TK_TAG);
    ast_t* arrow = make_test_arrow(tag_left, type_of("a"));
    ASSERT_EQ(VIEWPOINT_EPH_NOT_APPLICABLE,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    ast_free_unattached(arrow);
    ast_free_unattached(tag_left);
  }

  // Beside a sibling that is always non-sendable, a consumed iso left side
  // adapts as val, so the arrow takes no record.
  {
    ast_t* left = ast_dup(type_of("c_iso"));
    type_set_eph(left, TK_EPHEMERAL);
    ast_t* arrow = make_test_arrow(left, type_of("a"));
    force_downgrade(arrow);
    ASSERT_EQ(VIEWPOINT_EPH_NOT_APPLICABLE,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    ASSERT_TRUE(arrow_mods_empty(arrow));
    ast_free_unattached(arrow);
    ast_free_unattached(left);
  }

  {
    ast_t* this_left = ast_from(type_of("a"), TK_THISTYPE);
    ast_t* arrow = make_test_arrow(this_left, type_of("a"));
    ASSERT_EQ(VIEWPOINT_EPH_NOT_APPLICABLE,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    ast_free_unattached(arrow);
    ast_free_unattached(this_left);
  }

  // (Cell[A] iso->A)! is the alias of an iso: tag.
  {
    ast_t* arrow = make_test_arrow(type_of("c_iso"), type_of("a"));
    ASSERT_EQ(VIEWPOINT_EPH_RECORDED,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    expect_possible_caps(arrow, {{TK_TAG, TK_NONE}}, &opt);

    // A second alias of a tag changes nothing, so the record stays as it was.
    ASSERT_EQ(VIEWPOINT_EPH_IDENTITY,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    cap_eph_op_t ops[2];
    ASSERT_EQ((size_t)1, arrow_mods_ops(arrow, ops));
    ast_free_unattached(arrow);
  }

  // (Cell[A] trn->A)! is box.
  {
    ast_t* arrow = make_test_arrow(type_of("c_trn"), type_of("a"));
    ASSERT_EQ(VIEWPOINT_EPH_RECORDED,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    expect_possible_caps(arrow, {{TK_BOX, TK_NONE}}, &opt);
    ast_free_unattached(arrow);
  }

  // iso->B is val for B: Counter val, and val aliases as itself.
  {
    ast_t* arrow = make_test_arrow(type_of("c_iso"), type_of("b"));
    ASSERT_EQ(VIEWPOINT_EPH_IDENTITY,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    ASSERT_TRUE(arrow_mods_empty(arrow));
    ast_free_unattached(arrow);
  }

  // Through a consumed iso: iso^->A is iso^, and its alias is iso. Consuming
  // that alias gives iso^ back, the arrow without a record.
  {
    ast_t* left = ast_dup(type_of("c_iso"));
    type_set_eph(left, TK_EPHEMERAL);
    ast_t* arrow = make_test_arrow(left, type_of("a"));
    ASSERT_EQ(VIEWPOINT_EPH_RECORDED,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    expect_possible_caps(arrow, {{TK_ISO, TK_NONE}}, &opt);
    ASSERT_EQ(VIEWPOINT_EPH_IDENTITY,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_CONSUME, arrow, &opt));
    ASSERT_TRUE(arrow_mods_empty(arrow));
    ast_free_unattached(arrow);

    // (iso^->R)! for R: Counter #read is iso at R = ref and val at R = val or
    // box. The step applies to each before any join.
    arrow = make_test_arrow(left, type_of("r"));
    ASSERT_EQ(VIEWPOINT_EPH_RECORDED,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    expect_possible_caps(arrow, {{TK_ISO, TK_NONE}, {TK_VAL, TK_NONE}}, &opt);

    // A second alias turns the iso into a tag, so the record takes it.
    ASSERT_EQ(VIEWPOINT_EPH_RECORDED,
      viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));
    cap_eph_op_t twice[2];
    ASSERT_EQ((size_t)2, arrow_mods_ops(arrow, twice));
    expect_possible_caps(arrow, {{TK_TAG, TK_NONE}, {TK_VAL, TK_NONE}}, &opt);
    ast_free_unattached(arrow);
    ast_free_unattached(left);
  }
}

// sanitise_type keeps an arrow's whole-type steps, and leaves the record
// marked as past every pass so the passes the copy goes through skip it.
TEST_F(CapSeriesTest, SanitiseTypeKeepsArrowMods)
{
  TEST_COMPILE(arrow_mods_src);

  ast_t* arrow = make_test_arrow(type_of("c_iso"), type_of("a"));
  ASSERT_EQ(VIEWPOINT_EPH_RECORDED,
    viewpoint_arrow_apply_eph(arrow, CAP_EPH_ALIAS, arrow, &opt));

  ast_t* clean = sanitise_type(arrow, &opt);
  ASSERT_EQ(TK_ARROW, ast_id(clean));
  ASSERT_TRUE(arrow_mods_equal(arrow, clean));
  ASSERT_FALSE(arrow_mods_empty(clean));
  ASSERT_EQ(pass_prev(PASS_ALL), (pass_id)ast_checkflag(arrow_mods(clean),
    AST_FLAG_PASS_MASK));

  ast_free_unattached(clean);
  ast_free_unattached(arrow);
}

static const char* const arrow_bound_src =
  "class Counter\n"
  "primitive P\n"
  "  fun g[UIso: Counter iso, UTrn: Counter trn, URead: Counter #read,\n"
  "    UAny: Counter #any](\n"
  "    ui: UIso, ut: UTrn, ur: URead, ua: UAny, kr: Counter ref,\n"
  "    kv: Counter val, kb: Counter box, ki: Counter iso, kt: Counter trn)\n"
  "  =>\n"
  "    None";

// For an arrow with whole-type steps, the capabilities it can have are the
// steps applied to each capability the arrow without them gives, and its upper
// and lower bounds lie above and below each of them.
TEST_F(CapSeriesTest, ArrowModsBoundsHoldAtEachInstantiation)
{
  TEST_COMPILE(arrow_bound_src);

  struct { const char* name; bool eph; } lefts[] = {
    {"ui", false}, {"ui", true}, {"ut", false}, {"ut", true}, {"ur", false},
    {"ua", false}};
  const char* rights[] = {"kr", "kv", "kb", "ki", "kt", "ur"};
  const cap_eph_op_t step_ops[] = {CAP_EPH_ALIAS, CAP_EPH_ALIAS_KEEP_EPH,
    CAP_EPH_CONSUME};
  size_t checked = 0;
  size_t bounded = 0;
  size_t upper_checked = 0;
  bool non_monotone_checked = false;

  for(auto& l : lefts)
  {
    ast_t* left = ast_dup(type_of(l.name));

    if(l.eph)
      type_set_eph(left, TK_EPHEMERAL);

    for(const char* r : rights)
    {
      for(size_t len = 1; len <= 2; len++)
      {
        for(size_t n = 0; n < ((len == 1) ? 3u : 9u); n++)
        {
          cap_eph_op_t seq[2] = {step_ops[n % 3], step_ops[n / 3]};
          ast_t* arrow = make_test_arrow(left, type_of(r));
          bool recordable = true;

          for(size_t i = 0; i < len; i++)
          {
            if(viewpoint_arrow_apply_eph(arrow, seq[i], arrow, &opt) ==
              VIEWPOINT_EPH_NOT_APPLICABLE)
              recordable = false;
          }

          // If the left side can't be iso or trn, a step that gives the same
          // result on the right side goes there.
          if(!recordable)
          {
            ASSERT_STREQ("ur", l.name);
            ast_free_unattached(arrow);
            continue;
          }

          // What each instantiation gives, worked out here.
          cap_member_t members[CAP_MEMBERS_MAX];
          int m = cap_members(type_cap(left), TK_NONE, members);
          cap_member_t r_members[CAP_MEMBERS_MAX];
          int rm = cap_members(type_cap(type_of(r)), TK_NONE, r_members);
          std::vector<std::pair<token_id, token_id>> expect;
          bool readable = true;

          for(int i = 0; (i < m) && readable; i++)
          {
            for(int j = 0; j < rm; j++)
            {
              token_id cap = r_members[j].cap;
              token_id eph = type_eph(type_of(r));

              if(!cap_view_upper(members[i].cap, type_eph(left), &cap, &eph))
              {
                readable = false;
                break;
              }

              for(size_t k = 0; k < len; k++)
                eph = cap_apply_eph(cap, eph, seq[k]);

              cap_aliasing(&cap, &eph);
              auto p = std::make_pair(cap, eph);

              if(std::find(expect.begin(), expect.end(), p) == expect.end())
                expect.push_back(p);
            }
          }

          // A left side that can be tag can't read the right side, so the
          // arrow's capabilities can't be listed and it has no bounds.
          if(!readable)
          {
            ASSERT_STREQ("ua", l.name);
            token_id no_caps[CAP_SPLIT_MAX];
            token_id no_ephs[CAP_SPLIT_MAX];
            int no_count = 0;
            ASSERT_FALSE(viewpoint_possible_caps(arrow, no_caps, no_ephs,
              &no_count, &opt));
            ASSERT_EQ((void*)NULL, viewpoint_upper(arrow, &opt));
            ASSERT_EQ((void*)NULL, viewpoint_lower(arrow, &opt));
            ast_free_unattached(arrow);
            continue;
          }

          std::string where = std::string(l.name) + (l.eph ? "^" : "") +
            "->" + r + " steps " + std::to_string(n) + "/" +
            std::to_string(len);
          SCOPED_TRACE(where);
          expect_possible_caps(arrow, expect, &opt);

          ast_t* upper = viewpoint_upper(arrow, &opt);
          ASSERT_NE((void*)NULL, upper) << where;

          // A bound with a capability set keeps each instantiation's own
          // capability, which this comparison can't judge.
          if(!is_cap_set(type_cap(upper)))
            upper_checked++;

          // (iso^->R)! for R: Counter #read is iso or val, and the only
          // capability above both is tag: the steps apply before the join.
          if(l.eph && (strcmp(l.name, "ui") == 0) && (strcmp(r, "ur") == 0) &&
            (len == 1) && (seq[0] == CAP_EPH_ALIAS))
          {
            ASSERT_EQ(TK_TAG, type_cap(upper)) << where;
            non_monotone_checked = true;
          }

          for(auto& p : expect)
          {
            if(is_cap_set(type_cap(upper)))
              break;

            ASSERT_TRUE(is_cap_sub_cap(p.first, p.second, type_cap(upper),
              type_eph(upper))) << where << " upper "
              << ast_print_type(upper, opt.strtab);
          }

          ast_t* lower = viewpoint_lower(arrow, &opt);

          if((lower != NULL) && !is_cap_set(type_cap(lower)))
          {
            bounded++;

            for(auto& p : expect)
            {
              ASSERT_TRUE(is_cap_sub_cap(type_cap(lower), type_eph(lower),
                p.first, p.second)) << where << " lower "
                << ast_print_type(lower, opt.strtab);
            }

          }

          ast_free_unattached(lower);
          ast_free_unattached(upper);
          ast_free_unattached(arrow);
          checked++;
        }
      }
    }

    ast_free_unattached(left);
  }

  ASSERT_GT(checked, (size_t)100);
  ASSERT_GT(bounded, (size_t)50);
  ASSERT_GT(upper_checked, (size_t)100);
  ASSERT_TRUE(non_monotone_checked);
}

typedef std::pair<token_id, token_id> test_pair_t;

// The capability of l->r, or false if nothing can be read through l.
static bool test_view(test_pair_t l, test_pair_t r, test_pair_t* out)
{
  *out = r;

  if(!cap_view_upper(l.first, l.second, &out->first, &out->second))
    return false;

  cap_aliasing(&out->first, &out->second);
  return true;
}

static std::vector<test_pair_t> test_members(ast_t* type)
{
  cap_member_t members[CAP_MEMBERS_MAX];
  int n = cap_members(type_cap(type), type_eph(type), members);
  std::vector<test_pair_t> out;

  for(int i = 0; i < n; i++)
    out.push_back(test_pair_t(members[i].cap, members[i].eph));

  return out;
}

// The capabilities that a->((b->c)->t) has at each instantiation of a, b and c,
// or a->(b->(c->t)) if nest_left is false. Returns false if nothing can be read
// through one of the left sides at some instantiation.
static bool test_nested_caps(ast_t* a, ast_t* b, ast_t* c, test_pair_t t,
  bool nest_left, std::vector<test_pair_t>* out)
{
  for(auto& ka : test_members(a))
  {
    for(auto& kb : test_members(b))
    {
      for(auto& kc : test_members(c))
      {
        // A type parameter that's there twice has one capability.
        if(((a == b) && (ka != kb)) || ((b == c) && (kb != kc)) ||
          ((a == c) && (ka != kc)))
          continue;

        test_pair_t inner;
        test_pair_t mid;
        test_pair_t all;

        if(!test_view(nest_left ? kb : kc, nest_left ? kc : t, &inner) ||
          !test_view(nest_left ? inner : kb, nest_left ? t : inner, &mid) ||
          !test_view(ka, mid, &all))
          return false;

        out->push_back(all);
      }
    }
  }

  return true;
}

// The bounds of a->((b->c)->t) and a->(b->(c->t)) lie above and below what each
// instantiation gives. A bound is compared from each capability of t on its
// own, because a bound of a type parameter target depends on which capability
// the parameter has.
TEST_F(CapSeriesTest, NestedArrowBoundsHoldAtEachInstantiation)
{
  const char* src =
    "class O\n"
    "class A\n"
    "interface Arg[T: #any*]\n"
    "primitive P\n"
    "  fun f[Ui: O iso, Ut: O trn, Uf: O ref, Uv: O val, Ub: O box,\n"
    "    Ur: O #read, Ti: A iso, Tt: A trn, Tf: A ref, Tv: A val, Tb: A box,\n"
    "    Tr: A #read, Ts: A #send, Ta: A #any, Tss: A #send*, Tas: A #any*](\n"
    "    ui: Ui, ut: Ut, uf: Uf, uv: Uv, ub: Ub, ur: Ur, ti: Ti, tt: Tt,\n"
    "    tf: Tf, tv: Tv, tb: Tb, tr: Tr, ts: Ts, ta: Ta, ki: A iso,\n"
    "    kt: A trn, kr: A ref, kb: A box, tss: Arg[Tss], tas: Arg[Tas])\n"
    "  => None";

  TEST_COMPILE(src);

  struct { const char* name; bool eph; } origins[] = {
    {"ui", false}, {"ui", true}, {"ut", false}, {"ut", true}, {"uf", false},
    {"uv", false}, {"ub", false}, {"ur", false}};
  struct { const char* name; bool eph; } targets[] = {
    {"ti", false}, {"tt", false}, {"tf", false}, {"tv", false}, {"tb", false},
    {"tr", false}, {"ts", false}, {"ta", false}, {"ki", false}, {"kt", false},
    {"kr", false}, {"kb", false}, {"ti", true}, {"tt", true}, {"ki", true},
    {"kt", true}, {"tss", false}, {"tas", false}};
  std::vector<ast_t*> lefts;
  size_t uppers = 0;
  size_t lowers = 0;
  size_t set_uppers = 0;
  size_t converted = 0;

  for(auto& o : origins)
  {
    ast_t* left = ast_dup(type_of(o.name));

    if(o.eph)
      type_set_eph(left, TK_EPHEMERAL);

    lefts.push_back(left);
  }

  ast_t* ur = lefts.back();

  for(ast_t* a : lefts)
  {
    for(ast_t* b : lefts)
    {
      for(ast_t* c : lefts)
      {
        for(auto& t : targets)
        {
          for(bool nest_left : {true, false})
          {
            ast_t* target = ast_dup(type_of(t.name));

            // A parameter can't have the type of a #send* or #any* reference.
            if((strcmp(t.name, "tss") == 0) || (strcmp(t.name, "tas") == 0))
            {
              ast_t* arg = ast_dup(ast_child(ast_childidx(target, 2)));
              ast_free_unattached(target);
              target = arg;
              ASSERT_EQ(TK_TYPEPARAMREF, ast_id(target));
              ASSERT_TRUE(is_cap_star(type_cap(target)));
            }

            if(t.eph)
              type_set_eph(target, TK_EPHEMERAL);

            ast_t* inner = nest_left ? make_test_arrow(b, c) :
              make_test_arrow(c, target);
            ast_t* mid = nest_left ? make_test_arrow(inner, target) :
              make_test_arrow(b, inner);
            ast_t* arrow = make_test_arrow(a, mid);
            ast_free_unattached(inner);
            ast_free_unattached(mid);

            std::string where = std::string(nest_left ? "left " : "right ") +
              ast_print_type(arrow, opt.strtab);
            SCOPED_TRACE(where);
            ast_t* upper = viewpoint_upper(arrow, &opt);
            ast_t* lower = viewpoint_lower(arrow, &opt);
            std::vector<test_pair_t> all;
            bool readable = true;

            // The compiler lists each use of a type parameter on its own, so it
            // can find no bound, or a loose one, for a parameter that's there
            // twice.
            bool ur_twice = (((a == ur) ? 1 : 0) + ((b == ur) ? 1 : 0) +
              ((c == ur) ? 1 : 0)) > 1;

            for(auto& start : test_members(target))
            {
              std::vector<test_pair_t> expect;
              readable = test_nested_caps(a, b, c, start, nest_left, &expect);

              if(!readable)
              {
                ASSERT_EQ((void*)NULL, upper);
                ASSERT_EQ((void*)NULL, lower);
                break;
              }

              if(!ur_twice)
              {
                ASSERT_NE((void*)NULL, upper);
                ASSERT_NE((void*)NULL, lower);
              }

              all.insert(all.end(), expect.begin(), expect.end());

              for(int i = 0; i < 2; i++)
              {
                ast_t* bound = (i == 0) ? upper : lower;

                if(bound == NULL)
                  continue;

                cap_member_t k = {start.first,
                  is_cap_star(type_start_cap(bound)) ? start.second :
                  type_start_eph(bound)};
                token_id caps[CAP_SPLIT_MAX];
                token_id ephs[CAP_SPLIT_MAX];
                int count = 0;
                ASSERT_TRUE(cap_series_replay_split(bound, k, caps, ephs,
                  &count));

                for(auto& e : expect)
                {
                  bool found = false;

                  for(int j = 0; j < count; j++)
                  {
                    if((i == 0) ?
                      is_cap_sub_cap(e.first, e.second, caps[j], ephs[j]) :
                      is_cap_sub_cap(caps[j], ephs[j], e.first, e.second))
                      found = true;
                  }

                  ASSERT_TRUE(found) << ((i == 0) ? "upper " : "lower ") <<
                    ast_print_type(bound, opt.strtab) << " from token " <<
                    start.first << " for token " << e.first;
                }

                if(i == 1)
                  lowers++;
                else if(is_cap_set(type_cap(bound)))
                  set_uppers++;
                else
                  uppers++;
              }
            }

            // If the bound isn't a view of the target, or the target and the
            // bound each have one capability, the bound is the closest one.
            if(readable && !ur_twice)
            {
              test_pair_t lub = all[0];
              test_pair_t glb = all[0];

              for(auto& e : all)
              {
                cap_lub(&lub.first, &lub.second, e.first, e.second);
                ASSERT_TRUE(cap_glb(&glb.first, &glb.second, e.first,
                  e.second));
              }

              bool one = test_members(target).size() == 1;

              if((one && !is_cap_set(type_cap(upper))) ||
                cap_series_has_conversion(upper))
              {
                ASSERT_EQ(lub, test_pair_t(type_cap(upper), type_eph(upper)));
                converted++;
              }

              if((one && !is_cap_set(type_cap(lower))) ||
                cap_series_has_conversion(lower))
              {
                ASSERT_EQ(glb, test_pair_t(type_cap(lower), type_eph(lower)));
                converted++;
              }
            }

            ast_free_unattached(upper);
            ast_free_unattached(lower);
            ast_free_unattached(arrow);
            ast_free_unattached(target);
          }
        }
      }
    }
  }

  for(ast_t* left : lefts)
    ast_free_unattached(left);

  ASSERT_GT(uppers, (size_t)5000);
  ASSERT_GT(set_uppers, (size_t)1000);
  ASSERT_GT(lowers, (size_t)5000);
  ASSERT_GT(converted, (size_t)100);
}

// What a written `!` or `^` makes of a capability.
static test_pair_t test_modify(test_pair_t t, token_id step)
{
  bool unique = (t.first == TK_ISO) || (t.first == TK_TRN);

  if(!unique)
    return t;

  if(step == TK_EPHEMERAL)
    return test_pair_t(t.first, TK_EPHEMERAL);

  if(t.second == TK_EPHEMERAL)
    return test_pair_t(t.first, TK_NONE);

  return test_pair_t((t.first == TK_ISO) ? TK_TAG : TK_BOX, TK_NONE);
}

// The bounds of o->T, where T is a type parameter with a #send* or #any*
// constraint and one or two of `!` and `^`, lie above and below what each
// capability of the parameter gives. test_view uses the compiler's own rules
// for a viewpoint, so this only tests the modifiers.
TEST_F(CapSeriesTest, ModifiedStarBoundsHoldForEachCapability)
{
  const char* src =
    "class O\n"
    "class A\n"
    "interface Arg[T: #any*]\n"
    "primitive P\n"
    "  fun f[Ui: O iso, Ut: O trn, Uf: O ref, Uv: O val, Ub: O box,\n"
    "    Ur: O #read, Tss: A #send*, Tas: A #any*](\n"
    "    ui: Ui, ut: Ut, uf: Uf, uv: Uv, ub: Ub, ur: Ur, tss: Arg[Tss],\n"
    "    tas: Arg[Tas])\n"
    "  => None";

  TEST_COMPILE(src);

  struct { const char* name; bool eph; } origins[] = {
    {"ui", false}, {"ui", true}, {"ut", false}, {"ut", true}, {"uf", false},
    {"uv", false}, {"ub", false}, {"ur", false}};
  const std::vector<std::vector<token_id>> chains = {{TK_ALIASED},
    {TK_EPHEMERAL}, {TK_ALIASED, TK_ALIASED}, {TK_ALIASED, TK_EPHEMERAL},
    {TK_EPHEMERAL, TK_ALIASED}, {TK_EPHEMERAL, TK_EPHEMERAL}};
  size_t checked = 0;

  for(auto& o : origins)
  {
    ast_t* left = ast_dup(type_of(o.name));

    if(o.eph)
      type_set_eph(left, TK_EPHEMERAL);

    for(const char* name : {"tss", "tas"})
    {
      ast_t* param = ast_child(ast_childidx(type_of(name), 2));
      std::vector<test_pair_t> starts = test_members(param);
      ASSERT_EQ((strcmp(name, "tss") == 0) ? (size_t)4 : (size_t)8,
        starts.size());

      for(auto& chain : chains)
      {
        ast_t* target = ast_dup(param);

        for(token_id step : chain)
          ASSERT_TRUE(type_apply_eph(target, cap_eph_op(step), target));

        ast_t* arrow = make_test_arrow(left, target);
        SCOPED_TRACE(ast_print_type(arrow, opt.strtab));
        ast_t* upper = viewpoint_upper(arrow, &opt);
        ast_t* lower = viewpoint_lower(arrow, &opt);
        ASSERT_NE((void*)NULL, upper);
        ASSERT_NE((void*)NULL, lower);

        for(auto& start : starts)
        {
          test_pair_t t = start;

          for(token_id step : chain)
            t = test_modify(t, step);

          for(auto& origin : test_members(left))
          {
            test_pair_t e;
            ASSERT_TRUE(test_view(origin, t, &e));

            for(ast_t* bound : {upper, lower})
            {
              token_id caps[CAP_SPLIT_MAX];
              token_id ephs[CAP_SPLIT_MAX];
              int count = 0;
              cap_member_t k = {start.first,
                is_cap_star(type_start_cap(bound)) ? start.second :
                type_start_eph(bound)};
              ASSERT_TRUE(cap_series_replay_split(bound, k, caps, ephs,
                &count));
              bool found = false;

              for(int i = 0; i < count; i++)
              {
                found |= (bound == upper) ?
                  is_cap_sub_cap(e.first, e.second, caps[i], ephs[i]) :
                  is_cap_sub_cap(caps[i], ephs[i], e.first, e.second);
              }

              // An origin with one capability gives one result, and the bound
              // has to be exactly that.
              if(test_members(left).size() == 1)
                found = (count == 1) && (test_pair_t(caps[0], ephs[0]) == e);

              EXPECT_TRUE(found) << ((bound == upper) ? "upper " : "lower ") <<
                ast_print_type(bound, opt.strtab) << " from " <<
                token_id_desc(start.first) << " " << token_id_desc(start.second)
                << " for " << token_id_desc(e.first) << " " <<
                token_id_desc(e.second);
              checked++;
            }
          }
        }

        ast_free_unattached(upper);
        ast_free_unattached(lower);
        ast_free_unattached(arrow);
        ast_free_unattached(target);
      }
    }

    ast_free_unattached(left);
  }

  // Ten origin capabilities, each with six chains on 4 + 8 capabilities, and
  // two bounds.
  ASSERT_EQ((size_t)1440, checked);
}

static bool test_pair_is_ephemeral_isolated(token_id cap, token_id eph)
{
  cap_aliasing(&cap, &eph);
  return (eph == TK_EPHEMERAL) && ((cap == TK_ISO) || (cap == TK_TRN));
}

static bool test_caps_contain(token_id cap, token_id eph,
  const token_id* caps, const token_id* ephs, int count)
{
  for(int i = 0; i < count; i++)
  {
    if((caps[i] == cap) && (ephs[i] == eph))
      return true;
  }

  return false;
}

TEST_F(CapSeriesTest, ArrowCombineCapsFollowsDowngrade)
{
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(x: A) => item = consume x\n"
    "class Origin\n"
    "primitive P\n"
    "  fun f[T: Origin trn, A: Cell[A] ref, X: Any #any, B: Any box](\n"
    "    c_iso: Cell[A] iso, a: A,\n"
    "    t_trn: Origin trn,\n"
    "    p_except: T^->(X, B),\n"
    "    p_self: T^->(X, X))\n"
    "  =>\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* left = ast_dup(type_of("c_iso"));
  type_set_eph(left, TK_EPHEMERAL);
  ast_t* never_arrow = make_test_arrow(left, type_of("a"));
  ast_free_unattached(left);
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_NEVER,
    viewpoint_arrow_downgrade(never_arrow, &opt));

  ast_t* always_arrow = ast_dup(never_arrow);
  force_downgrade(always_arrow);
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_ALWAYS,
    viewpoint_arrow_downgrade(always_arrow, &opt));

  ast_t* except_elem = ast_child(type_of("p_except"));
  ASSERT_EQ(TK_ARROW, ast_id(except_elem));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_EXCEPT_ISO,
    viewpoint_arrow_downgrade(except_elem, &opt));

  ast_t* var_arrow = make_test_arrow(type_of("t_trn"),
    ast_childidx(except_elem, 1));
  type_set_eph(ast_child(var_arrow), TK_EPHEMERAL);
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_VARIES,
    viewpoint_arrow_downgrade(var_arrow, &opt));

  // (X, X) yields EXCEPT_ISO because the two elements are non-sendable
  // together.
  ast_t* self_elem = ast_child(type_of("p_self"));
  ASSERT_EQ(TK_ARROW, ast_id(self_elem));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_EXCEPT_ISO,
    viewpoint_arrow_downgrade(self_elem, &opt));

  struct downgrade_case_t
  {
    ast_t* arrow;
    viewpoint_downgrade_t downgrade;
    const char* name;
  };

  const downgrade_case_t cases[] = {
    {never_arrow, VIEWPOINT_DOWNGRADE_NEVER, "NEVER"},
    {always_arrow, VIEWPOINT_DOWNGRADE_ALWAYS, "ALWAYS"},
    {except_elem, VIEWPOINT_DOWNGRADE_EXCEPT_ISO, "EXCEPT_ISO"},
    {var_arrow, VIEWPOINT_DOWNGRADE_VARIES, "VARIES"}
  };
  const std::pair<token_id, token_id> lefts[] = {
    {TK_ISO, TK_EPHEMERAL}, {TK_TRN, TK_EPHEMERAL},
    {TK_ISO, TK_NONE}, {TK_ISO, TK_ALIASED},
    {TK_TRN, TK_NONE}, {TK_TRN, TK_ALIASED},
    {TK_REF, TK_NONE}, {TK_VAL, TK_NONE},
    {TK_BOX, TK_NONE}, {TK_TAG, TK_NONE}
  };
  const std::pair<token_id, token_id> rights[] = {
    {TK_ISO, TK_NONE}, {TK_ISO, TK_EPHEMERAL}, {TK_ISO, TK_ALIASED},
    {TK_TRN, TK_NONE}, {TK_TRN, TK_EPHEMERAL}, {TK_TRN, TK_ALIASED},
    {TK_REF, TK_NONE}, {TK_VAL, TK_NONE},
    {TK_BOX, TK_NONE}, {TK_TAG, TK_NONE}
  };

  for(const downgrade_case_t& dc : cases)
  {
    for(auto l : lefts)
    {
      for(auto r : rights)
      {
        std::string trace = std::string(dc.name) + " left=" +
          token_id_desc(l.first) + "/" + token_id_desc(l.second) + " right=" +
          token_id_desc(r.first) + "/" + token_id_desc(r.second);
        SCOPED_TRACE(trace);

        token_id lc = l.first;
        token_id le = l.second;
        token_id rc = r.first;
        token_id re = r.second;
        token_id out_caps[CAP_SPLIT_MAX];
        token_id out_ephs[CAP_SPLIT_MAX];
        int out_count = 0;

        ASSERT_TRUE(viewpoint_arrow_combine_caps(dc.arrow,
          &lc, &le, 1, &rc, &re, 1, out_caps, out_ephs, &out_count, &opt));

        token_id want_caps[CAP_SPLIT_MAX];
        token_id want_ephs[CAP_SPLIT_MAX];
        int want_count = 0;

        auto add_want = [&](token_id eff_lc, token_id eff_le)
        {
          token_id c = rc;
          token_id e = re;

          if(!cap_view_upper(eff_lc, eff_le, &c, &e))
            return;

          if(!test_caps_contain(c, e, want_caps, want_ephs, want_count))
          {
            want_caps[want_count] = c;
            want_ephs[want_count] = e;
            want_count++;
          }
        };

        bool eph_iso = test_pair_is_ephemeral_isolated(lc, le);

        if(eph_iso && (dc.downgrade == VIEWPOINT_DOWNGRADE_ALWAYS))
        {
          add_want(TK_VAL, TK_NONE);
        } else if(eph_iso && (dc.downgrade == VIEWPOINT_DOWNGRADE_EXCEPT_ISO)) {
          token_id norm_rc = rc;
          token_id norm_re = re;
          cap_aliasing(&norm_rc, &norm_re);

          if(norm_rc == TK_ISO)
            add_want(lc, le);
          else
            add_want(TK_VAL, TK_NONE);
        } else {
          add_want(lc, le);

          if(eph_iso && (dc.downgrade == VIEWPOINT_DOWNGRADE_VARIES))
            add_want(TK_VAL, TK_NONE);
        }

        ASSERT_EQ(want_count, out_count);

        for(int i = 0; i < out_count; i++)
        {
          ASSERT_TRUE(test_caps_contain(out_caps[i], out_ephs[i],
            want_caps, want_ephs, want_count));
          ASSERT_FALSE(test_caps_contain(out_caps[i], out_ephs[i],
            out_caps, out_ephs, i));
        }
      }
    }
  }

  // Whole-arrow `!` applies to each adapted pair, and multi-left inputs
  // deduplicate across left and right pairs (including explicit val alongside
  // ephemeral iso^/trn^).
  ast_t* aliased_except = alias(except_elem, &opt);
  ASSERT_NE((void*)NULL, aliased_except);
  token_id ex_l_caps[2] = {TK_VAL, TK_TRN};
  token_id ex_l_ephs[2] = {TK_NONE, TK_EPHEMERAL};
  token_id ex_r_caps[3] = {TK_ISO, TK_REF, TK_VAL};
  token_id ex_r_ephs[3] = {TK_NONE, TK_NONE, TK_NONE};
  token_id ex_out_caps[CAP_SPLIT_MAX];
  token_id ex_out_ephs[CAP_SPLIT_MAX];
  int ex_out_count = 0;
  ASSERT_TRUE(viewpoint_arrow_combine_caps(aliased_except,
    ex_l_caps, ex_l_ephs, 2, ex_r_caps, ex_r_ephs, 3,
    ex_out_caps, ex_out_ephs, &ex_out_count, &opt));
  ASSERT_EQ(2, ex_out_count);
  ASSERT_TRUE(test_caps_contain(TK_ISO, TK_NONE, ex_out_caps, ex_out_ephs,
    ex_out_count));
  ASSERT_TRUE(test_caps_contain(TK_VAL, TK_NONE, ex_out_caps, ex_out_ephs,
    ex_out_count));
  ast_free_unattached(aliased_except);

  // Put TK_TRN^ before TK_VAL with r = {TK_ISO} so EXCEPT_ISO must not mark
  // val_done and suppress the explicit TK_VAL left entry.
  token_id ord_l_caps[2] = {TK_TRN, TK_VAL};
  token_id ord_l_ephs[2] = {TK_EPHEMERAL, TK_NONE};
  token_id ord_r_caps[1] = {TK_ISO};
  token_id ord_r_ephs[1] = {TK_NONE};
  int ord_out_count = 0;
  ASSERT_TRUE(viewpoint_arrow_combine_caps(except_elem,
    ord_l_caps, ord_l_ephs, 2, ord_r_caps, ord_r_ephs, 1,
    ex_out_caps, ex_out_ephs, &ord_out_count, &opt));
  ASSERT_EQ(2, ord_out_count);
  ASSERT_TRUE(test_caps_contain(TK_ISO, TK_EPHEMERAL, ex_out_caps, ex_out_ephs,
    ord_out_count));
  ASSERT_TRUE(test_caps_contain(TK_VAL, TK_NONE, ex_out_caps, ex_out_ephs,
    ord_out_count));

  token_id multi_l_caps[3] = {TK_ISO, TK_TRN, TK_VAL};
  token_id multi_l_ephs[3] = {TK_EPHEMERAL, TK_EPHEMERAL, TK_NONE};
  token_id multi_r_caps[2] = {TK_ISO, TK_REF};
  token_id multi_r_ephs[2] = {TK_NONE, TK_NONE};
  int multi_out_count = 0;
  ASSERT_TRUE(viewpoint_arrow_combine_caps(var_arrow,
    multi_l_caps, multi_l_ephs, 3, multi_r_caps, multi_r_ephs, 2,
    ex_out_caps, ex_out_ephs, &multi_out_count, &opt));
  ASSERT_EQ(3, multi_out_count);
  ASSERT_TRUE(test_caps_contain(TK_ISO, TK_EPHEMERAL, ex_out_caps, ex_out_ephs,
    multi_out_count));
  ASSERT_TRUE(test_caps_contain(TK_TRN, TK_EPHEMERAL, ex_out_caps, ex_out_ephs,
    multi_out_count));
  ASSERT_TRUE(test_caps_contain(TK_VAL, TK_NONE, ex_out_caps, ex_out_ephs,
    multi_out_count));

  const token_id no_val[] = {TK_ISO, TK_TRN, TK_REF, TK_BOX, TK_TAG,
    TK_CAP_READ};
  const token_id all_ephs[] = {TK_NONE, TK_EPHEMERAL, TK_ALIASED};
  token_id full_caps[CAP_SPLIT_MAX];
  token_id full_ephs[CAP_SPLIT_MAX];
  int full_count = 0;

  for(token_id cap : no_val)
  {
    for(token_id eph : all_ephs)
    {
      full_caps[full_count] = cap;
      full_ephs[full_count] = eph;
      full_count++;
    }
  }

  ASSERT_EQ(CAP_SPLIT_MAX, full_count);
  ASSERT_FALSE(viewpoint_arrow_combine_caps(always_arrow,
    ex_l_caps + 1, ex_l_ephs + 1, 1, ex_r_caps, ex_r_ephs, 1,
    full_caps, full_ephs, &full_count, &opt));
  ASSERT_EQ(CAP_SPLIT_MAX, full_count);
  ASSERT_FALSE(viewpoint_arrow_combine_caps(except_elem,
    ex_l_caps + 1, ex_l_ephs + 1, 1, ex_r_caps + 1, ex_r_ephs + 1, 1,
    full_caps, full_ephs, &full_count, &opt));
  ASSERT_EQ(CAP_SPLIT_MAX, full_count);
  ASSERT_FALSE(viewpoint_arrow_combine_caps(var_arrow,
    ex_l_caps + 1, ex_l_ephs + 1, 1, ex_r_caps + 1, ex_r_ephs + 1, 1,
    full_caps, full_ephs, &full_count, &opt));
  ASSERT_EQ(CAP_SPLIT_MAX, full_count);

  ast_free_unattached(var_arrow);
  ast_free_unattached(always_arrow);
  ast_free_unattached(never_arrow);
}

// Reifying a deferred arrow can turn its left side into an arrow without
// rebuilding the arrow. Substitution replaced the left side, so reify_ast_impl
// sets AST_FLAG_ARROW_BUILT on the arrow, with or without a view context, and
// the flatten pass accepts that left side.
TEST_F(CapSeriesTest, ReifyKeptArrowMarksProvenance)
{
  const char* src =
    "class Foo\n"
    "class H[T: Con #read]\n"
    "  fun f(x: T->Foo ref) => None\n"
    "class U[B: Con #read]\n"
    "  fun g(h: H[B->Foo ref]) => None";

  TEST_COMPILE(src);

  ast_t* h_type = type_of("h");
  ASSERT_EQ(TK_NOMINAL, ast_id(h_type));
  ast_t* h_def = (ast_t*)ast_data(h_type);
  ast_t* typeparams = ast_childidx(h_def, 1);
  ast_t* typeargs = ast_childidx(h_type, 2);

  for(int forced = 0; forced < 2; forced++)
  {
    ast_t* arrow = ast_dup(type_of("x"));
    ASSERT_EQ(TK_ARROW, ast_id(arrow));

    if(forced)
      force_downgrade(arrow);

    ast_clearflag(arrow, AST_FLAG_ARROW_BUILT);

    ast_t* r = reify_defer_arrows(arrow, typeparams, typeargs, &opt, false);
    ASSERT_EQ(TK_ARROW, ast_id(r));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(r)));
    ASSERT_TRUE(ast_checkflag(r, AST_FLAG_ARROW_BUILT));

    ast_free_unattached(r);
  }
}

// Reification marks an arrow whose left side it replaced, here a class type
// substituted for `T`. A class-type left side that it copies unchanged keeps
// the arrow unmarked.
TEST_F(CapSeriesTest, ReifyMarksOnlySubstitutedLeftProvenance)
{
  const char* src =
    "class Foo\n"
    "class H[T: Con #read]\n"
    "  fun f(x: T->Foo ref) => None\n"
    "primitive U\n"
    "  fun g(h: H[Foo box]) => None";

  TEST_COMPILE(src);

  ast_t* h_type = type_of("h");
  ASSERT_EQ(TK_NOMINAL, ast_id(h_type));
  ast_t* h_def = (ast_t*)ast_data(h_type);
  ast_t* typeparams = ast_childidx(h_def, 1);
  ast_t* typeargs = ast_childidx(h_type, 2);

  ast_t* arrow = reify_defer_arrows(type_of("x"), typeparams, typeargs, &opt,
    true);
  ASSERT_EQ(TK_ARROW, ast_id(arrow));
  ast_t* left = ast_child(arrow);
  ASSERT_EQ(TK_NOMINAL, ast_id(left));
  ASSERT_TRUE(ast_checkflag(arrow, AST_FLAG_ARROW_BUILT));

  // Reify the result in place again: its left side has no type parameter.
  ast_clearflag(arrow, AST_FLAG_ARROW_BUILT);
  ASSERT_EQ(arrow, reify_defer_arrows(arrow, typeparams, typeargs, &opt,
    false));
  ASSERT_EQ(left, ast_child(arrow));
  ASSERT_FALSE(ast_checkflag(arrow, AST_FLAG_ARROW_BUILT));

  ast_free_unattached(arrow);
}

// Reification changes the type arguments of an alias on an arrow's left side
// in place. It marks the arrow when that changes what the alias stands for,
// and leaves an alias whose type arguments it doesn't change unmarked.
TEST_F(CapSeriesTest, ReifyMarksChangedAliasLeftProvenance)
{
  const char* src =
    "class Cell[Z: Any #any]\n"
    "type E[Z: Any #any] is Cell[Z] box\n"
    "class Foo\n"
    "class H[S: Any #any]\n"
    "  fun f[T: Any #any](a: E[S], b: E[T], r: Foo ref) => None\n"
    "class H2[X]\n"
    "primitive U\n"
    "  fun g(h: H2[Foo box]) => None";

  TEST_COMPILE(src);

  ast_t* a = type_of("a");
  ast_t* b = type_of("b");
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(a));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(b));
  ast_t* typeparams = ast_childidx(ast_nearest(a, TK_FUN), 2);
  ast_t* typeargs = ast_childidx(type_of("h"), 2);

  ast_t* unchanged = make_test_arrow(a, type_of("r"));
  ast_t* left = ast_child(unchanged);
  ASSERT_EQ(unchanged, reify_defer_arrows(unchanged, typeparams, typeargs,
    &opt, false));
  ASSERT_EQ(left, ast_child(unchanged));
  ASSERT_FALSE(ast_checkflag(unchanged, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(unchanged);

  ast_t* changed = make_test_arrow(b, type_of("r"));
  left = ast_child(changed);
  ASSERT_EQ(changed, reify_defer_arrows(changed, typeparams, typeargs, &opt,
    false));
  ASSERT_EQ(left, ast_child(changed));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_childidx(ast_childidx(left, 1), 0)));
  ASSERT_TRUE(ast_checkflag(changed, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(changed);
}

// ast_from_arrow copies AST_FLAG_ARROW_BUILT from `orig`, whatever the left
// side. AST_FLAG_SYNTHESIZED on `orig` doesn't give the new arrow
// AST_FLAG_ARROW_BUILT.
TEST_F(CapSeriesTest, FromArrowKeepsProvenance)
{
  const char* src =
    "class Foo\n"
    "class H[T: Con #read]\n"
    "  fun f(x: T->Foo ref) => None";

  TEST_COMPILE(src);

  ast_t* x = type_of("x");
  ASSERT_EQ(TK_ARROW, ast_id(x));

  for(int arrow_left = 0; arrow_left < 2; arrow_left++)
  {
    for(int built = 0; built < 2; built++)
    {
      ast_t* orig = ast_dup(x);
      ast_clearflag(orig, AST_FLAG_ARROW_BUILT);

      if(built)
        ast_setflag(orig, AST_FLAG_ARROW_BUILT);

      ast_t* left = arrow_left ? ast_dup(x) : ast_dup(ast_child(x));
      ast_t* arrow = ast_from_arrow(orig, left, ast_dup(ast_childidx(x, 1)));
      ASSERT_EQ(built != 0, ast_checkflag(arrow, AST_FLAG_ARROW_BUILT) != 0);

      ast_free_unattached(arrow);
      ast_free_unattached(orig);
    }
  }

  ast_t* orig = ast_dup(x);
  ast_clearflag(orig, AST_FLAG_ARROW_BUILT);
  ast_setflag(orig, AST_FLAG_SYNTHESIZED);
  ast_t* arrow = ast_from_arrow(orig, ast_dup(x), ast_dup(ast_childidx(x, 1)));
  ASSERT_FALSE(ast_checkflag(arrow, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(arrow);
  ast_free_unattached(orig);
}

// viewpoint_type normalizes a readable non-ephemeral nominal origin (like
// Seq[T] box) to its bare capability token with no provenance mark, and keeps
// a tag nominal origin as TK_NOMINAL with AST_FLAG_ARROW_BUILT.
TEST_F(CapSeriesTest, ViewpointWithClassOriginMarksProvenance)
{
  const char* src =
    "primitive P\n"
    "  fun f[T](xs: Seq[T] box, xs_tag: Seq[T] tag) ? =>\n"
    "    let x = xs(0)?";

  TEST_COMPILE(src);

  ast_t* xs = type_of("xs");
  ASSERT_EQ(TK_NOMINAL, ast_id(xs));
  ast_t* xs_tag = type_of("xs_tag");
  ASSERT_EQ(TK_NOMINAL, ast_id(xs_tag));
  ast_t* x = type_of("x");
  ASSERT_EQ(TK_ARROW, ast_id(x));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(x)));
  ASSERT_FALSE(ast_checkflag(x, AST_FLAG_ARROW_BUILT));
  ast_t* t = ast_childidx(x, 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(t));

  ast_t* arrow = viewpoint_type(xs, t, &opt);
  ASSERT_EQ(TK_ARROW, ast_id(arrow));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(arrow)));
  ASSERT_FALSE(ast_checkflag(arrow, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(arrow);

  arrow = viewpoint_type(xs_tag, t, &opt);
  ASSERT_EQ(TK_ARROW, ast_id(arrow));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(arrow)));
  ASSERT_TRUE(ast_checkflag(arrow, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(arrow);

  ast_t* box = ast_from(xs, TK_BOX);
  arrow = viewpoint_type(box, t, &opt);
  ASSERT_EQ(TK_ARROW, ast_id(arrow));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(arrow)));
  ASSERT_FALSE(ast_checkflag(arrow, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(arrow);
  ast_free_unattached(box);
}

// The flatten pass rejects an arrow with a class-type or left-nested left side
// unless the compiler built that left side. AST_FLAG_SYNTHESIZED doesn't count
// as built.
TEST_F(CapSeriesTest, UnbuiltLeftPredicateProvenance)
{
  const char* src =
    "class Foo\n"
    "class H[T: Con #read]\n"
    "  fun f(x: T->Foo ref) => None\n"
    "primitive P\n"
    "  fun g[T](xs: Seq[T] box, xs_tag: Seq[T] tag) ? =>\n"
    "    let y = xs(0)?";

  TEST_COMPILE(src);

  ast_t* x = ast_dup(type_of("x"));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(x)));
  ast_clearflag(x, AST_FLAG_ARROW_BUILT);
  ASSERT_TRUE(ast_arrow_has_unbuilt_left(x));

  ast_t* y = type_of("y");
  ASSERT_EQ(TK_ARROW, ast_id(y));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(y)));
  ast_t* t = ast_childidx(y, 1);

  ast_t* nominal = viewpoint_type(type_of("xs_tag"), t, &opt);
  ASSERT_EQ(TK_ARROW, ast_id(nominal));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(nominal)));
  ast_clearflag(nominal, AST_FLAG_ARROW_BUILT);
  ASSERT_TRUE(ast_arrow_has_unbuilt_left(nominal));
  ast_setflag(nominal, AST_FLAG_SYNTHESIZED);
  ASSERT_TRUE(ast_arrow_has_unbuilt_left(nominal));
  ast_setflag(nominal, AST_FLAG_ARROW_BUILT);
  ASSERT_FALSE(ast_arrow_has_unbuilt_left(nominal));
  ast_free_unattached(nominal);

  ast_t* nested = ast_from_arrow(x, ast_dup(x), ast_dup(ast_childidx(x, 1)));
  ASSERT_EQ(TK_ARROW, ast_id(ast_child(nested)));
  ASSERT_TRUE(ast_arrow_has_unbuilt_left(nested));
  ast_setflag(nested, AST_FLAG_SYNTHESIZED);
  ASSERT_TRUE(ast_arrow_has_unbuilt_left(nested));
  ast_setflag(nested, AST_FLAG_ARROW_BUILT);
  ASSERT_FALSE(ast_arrow_has_unbuilt_left(nested));
  ast_free_unattached(nested);
  ast_free_unattached(x);
}

TEST_F(CapSeriesTest, ExplicitCapDirectAndModifierParity)
{
  // Direct `T <cap>` and `T <cap> m` across all valid positions, parity with
  // `Id[T] <cap>` and forward-declared `ToVal[T]`, forward-referencing
  // typeparams, and the `#807` `actor State[DataStructure: Any #any]` pattern.
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "  var n: U64 = 1\n"
    "  fun box read(): U64 => n\n"
    "  fun ref bump() => n = n + 1\n"

    "class Boxed[T: Any #any]\n"
    "  let v: T val\n"
    "  new create(x: T val) => v = x\n"
    "  fun box get(): ToVal[T] => v\n"
    "  fun box get_id(): Id[T] val => v\n"

    // Forward-referencing typeparams with explicit capabilities.
    "primitive FwdTp\n"
    "  fun f[X: Y val, Y: Z val, Z: String iso](x: X, y: Y, z: Z val)\n"
    "    : Z val =>\n"
    "    let a: X = x\n"
    "    let b: Y = y\n"
    "    let c: ToVal[Z] = z\n"
    "    c\n"

    // Local, param, return, typearg, `as`, `match`, `iftype` RHS, `T val->R`.
    "primitive Positions\n"
    "  fun pass_iso[T: A #any](x: T iso): T iso^ => consume x\n"
    "  fun go[T: A #any, U: T val](x: T iso, y: T val, z: T box): U =>\n"
    "    let a: T iso = pass_iso[T](consume x)\n"
    "    let b: T tag = a\n"
    "    let c: T iso! = b\n"
    "    let arr: Array[T val] = Array[T val]\n"
    "    arr.push(y)\n"
    "    let r: T val->A ref = recover val A end\n"
    "    let m: T val = match y\n"
    "    | let hit: T val => hit\n"
    "    end\n"
    "    let any_v: Any val = y\n"
    "    let t_as: T val = try (any_v as T val) else y end\n"
    "    iftype U <: T val then None end\n"
    "    y\n"

    // `#807` pattern: actor holding isolated state of an open type parameter.
    "actor State[DataStructure: Any #any]\n"
    "  let _state: DataStructure\n"
    "  new create(state: DataStructure iso) =>\n"
    "    _state = consume state\n"

    // Forward-declared alias used above.
    "type ToVal[X] is X val\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = State[Array[U64]](recover iso Array[U64] end)\n"
    "    let b = Boxed[A ref](recover val A end)\n"
    "    Positions.go[A ref, A val](recover iso A end, b.get(), b.get_id())\n";

  DO(test_compile(src, "verify"));
}

TEST_F(CapSeriesTest, ExplicitCapCanonicalizationPreAndPostSubstitution)
{
  // Pre-substitution canonicalization: `U val` on `[U: String val]` -> `U`,
  // `U iso^` on `[U: String iso]` -> `U^`, `U tag` -> `U!`, `U box` on
  // `[U: String trn]` -> `U!`.
  const char* pre_src =
    "type Id[X] is X\n"
    "class Pre[T: String val, U: String iso, V: String trn]\n"
    "  fun f(\n"
    "    t1: T val, t2: Id[T] val, t3: T,\n"
    "    u1: U iso, u3: U tag, u4: U!,\n"
    "    v1: V trn, v3: V box, v4: V!, v5: V tag) => None\n"
    "  fun ru2(): U iso^ ? => error\n"
    "  fun rv2(): V trn^ ? => error\n";

  DO(test_compile(pre_src, "verify"));

  EXPECT_FALSE(cap_series_has_conversion(type_of("t1")));
  EXPECT_FALSE(cap_series_has_conversion(type_of("t2")));
  EXPECT_EQ(TK_VAL, type_cap(type_of("t1")));
  EXPECT_EQ(TK_NONE, type_eph(type_of("t1")));

  ast_t* ru2_ret = ast_childidx(lookup_member("Pre", "ru2"), 4);
  ast_t* rv2_ret = ast_childidx(lookup_member("Pre", "rv2"), 4);
  EXPECT_FALSE(cap_series_has_conversion(type_of("u1")));
  EXPECT_EQ(TK_ISO, type_cap(type_of("u1")));
  EXPECT_EQ(TK_NONE, type_eph(type_of("u1")));
  EXPECT_FALSE(cap_series_has_conversion(ru2_ret));
  EXPECT_EQ(TK_ISO, type_cap(ru2_ret));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(ru2_ret));
  EXPECT_FALSE(cap_series_has_conversion(type_of("u3")));
  EXPECT_EQ(TK_ISO, type_cap(type_of("u3")));
  EXPECT_EQ(TK_ALIASED, type_eph(type_of("u3")));
  EXPECT_TRUE(cap_changes_equal(type_of("u3"), type_of("u4")));

  EXPECT_FALSE(cap_series_has_conversion(type_of("v1")));
  EXPECT_FALSE(cap_series_has_conversion(rv2_ret));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(rv2_ret));
  EXPECT_FALSE(cap_series_has_conversion(type_of("v3")));
  EXPECT_EQ(TK_TRN, type_cap(type_of("v3")));
  EXPECT_EQ(TK_ALIASED, type_eph(type_of("v3")));
  EXPECT_TRUE(cap_changes_equal(type_of("v3"), type_of("v4")));
  EXPECT_TRUE(cap_series_has_conversion(type_of("v5")));
  EXPECT_EQ(TK_TAG, type_cap(type_of("v5")));

  // Post-substitution canonicalization on `[U: X]` instantiated with
  // `String iso` (`U iso^` -> `U^`), `String iso^` (`U iso^` -> `U`,
  // `U iso` -> `U!`, `U tag` -> `(U!)!`), and `String trn^` (`U trn^` -> `U`,
  // `U trn` -> `U!`, `U box` -> `(U!)!`), forward-referencing
  // `[W: V, V: U, U: X]`, and compound `Id[(U | None)] iso^` /
  // `ToIsoHat[(U, U8)]`.
  const char* post_src =
    "type Id[X: Any #any*] is X\n"
    "type ToIsoHat[X: Any #any*] is X iso^\n"
    "trait Base[X: Any #any*]\n"
    "  fun fa[W: V, V: U, U: X](): U iso^ ? => error\n"
    "  fun fb[W: V, V: U, U: X](): U iso ? => error\n"
    "  fun fb_bang[W: V, V: U, U: X](): U! ? => error\n"
    "  fun fc[W: V, V: U, U: X](): U tag ? => error\n"
    "  fun fd[W: V, V: U, U: X](): W iso^ ? => error\n"
    "  fun fe[W: V, V: U, U: X](): Id[(U | None)] iso^ ? => error\n"
    "  fun fg[W: V, V: U, U: X](): ToIsoHat[((U, U8) | None)] ? => error\n"
    "  fun ft_hat[U: X](): U trn^ ? => error\n"
    "  fun ft_plain[U: X](): U trn ? => error\n"
    "  fun ft_box[U: X](): U box ? => error\n"
    "class SubIso is Base[String iso]\n"
    "class SubIsoHat is Base[String iso^]\n"
    "class SubTrnHat is Base[String trn^]\n";

  TearDown();
  SetUp();
  DO(test_compile(post_src, "verify"));

  ast_t* m_iso_fa = ast_childidx(lookup_member("SubIso", "fa"), 4);
  EXPECT_FALSE(cap_series_has_conversion(m_iso_fa));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(m_iso_fa));
  ast_t* m_iso_fd = ast_childidx(lookup_member("SubIso", "fd"), 4);
  EXPECT_FALSE(cap_series_has_conversion(m_iso_fd));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(m_iso_fd));

  ast_t* m_iso_fe = ast_childidx(lookup_member("SubIso", "fe"), 4);
  ast_t* m_iso_fe_u = typealias_unfold(m_iso_fe);
  ASSERT_NE((void*)NULL, m_iso_fe_u);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(m_iso_fe_u));
  ast_t* m_iso_fe_arm = ast_child(m_iso_fe_u);
  EXPECT_EQ(TK_TYPEPARAMREF, ast_id(m_iso_fe_arm));
  EXPECT_FALSE(cap_series_has_conversion(m_iso_fe_arm));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(m_iso_fe_arm));
  ast_free_unattached(m_iso_fe_u);

  ast_t* m_iso_fg = ast_childidx(lookup_member("SubIso", "fg"), 4);
  ast_t* m_iso_fg_u = typealias_unfold(m_iso_fg);
  ASSERT_NE((void*)NULL, m_iso_fg_u);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(m_iso_fg_u));
  ast_t* m_iso_fg_tup = ast_child(m_iso_fg_u);
  ASSERT_EQ(TK_TUPLETYPE, ast_id(m_iso_fg_tup));
  ast_t* m_iso_fg_elem = ast_child(m_iso_fg_tup);
  EXPECT_EQ(TK_TYPEPARAMREF, ast_id(m_iso_fg_elem));
  EXPECT_FALSE(cap_series_has_conversion(m_iso_fg_elem));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(m_iso_fg_elem));
  ast_free_unattached(m_iso_fg_u);

  ast_t* m_hat_fa = ast_childidx(lookup_member("SubIsoHat", "fa"), 4);
  EXPECT_FALSE(cap_series_has_conversion(m_hat_fa));
  EXPECT_TRUE(cap_series_empty(m_hat_fa));
  EXPECT_EQ(TK_NONE, type_eph(m_hat_fa));
  ast_t* m_hat_fb = ast_childidx(lookup_member("SubIsoHat", "fb"), 4);
  ast_t* m_hat_fb_bang = ast_childidx(lookup_member("SubIsoHat", "fb_bang"), 4);
  EXPECT_FALSE(cap_series_has_conversion(m_hat_fb));
  EXPECT_TRUE(cap_series_eph_only(m_hat_fb));
  EXPECT_TRUE(cap_changes_equal(m_hat_fb, m_hat_fb_bang));
  ast_t* m_hat_fc = ast_childidx(lookup_member("SubIsoHat", "fc"), 4);
  EXPECT_FALSE(cap_series_has_conversion(m_hat_fc));
  EXPECT_TRUE(cap_series_eph_only(m_hat_fc));
  EXPECT_FALSE(cap_changes_equal(m_hat_fb, m_hat_fc));
  cap_eph_op_t fc_ops[CAP_EPH_OPS_MAX];
  ASSERT_EQ(2, cap_series_eph_ops(m_hat_fc, fc_ops));
  EXPECT_EQ(CAP_EPH_ALIAS, fc_ops[0]);
  EXPECT_EQ(CAP_EPH_ALIAS, fc_ops[1]);
  token_id fc_caps[CAP_SPLIT_MAX];
  token_id fc_ephs[CAP_SPLIT_MAX];
  int fc_count = 0;
  cap_member_t iso_eph_start = {TK_ISO, TK_EPHEMERAL};
  ASSERT_TRUE(cap_series_replay_split(m_hat_fc, iso_eph_start, fc_caps,
    fc_ephs, &fc_count));
  ASSERT_EQ(1, fc_count);
  cap_aliasing(&fc_caps[0], &fc_ephs[0]);
  EXPECT_EQ(TK_TAG, fc_caps[0]);
  EXPECT_EQ(TK_NONE, fc_ephs[0]);

  ast_t* m_hat_fe = ast_childidx(lookup_member("SubIsoHat", "fe"), 4);
  ast_t* m_hat_fe_u = typealias_unfold(m_hat_fe);
  ASSERT_NE((void*)NULL, m_hat_fe_u);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(m_hat_fe_u));
  ast_t* m_hat_fe_arm = ast_child(m_hat_fe_u);
  EXPECT_EQ(TK_TYPEPARAMREF, ast_id(m_hat_fe_arm));
  EXPECT_FALSE(cap_series_has_conversion(m_hat_fe_arm));
  EXPECT_TRUE(cap_series_empty(m_hat_fe_arm));
  EXPECT_EQ(TK_NONE, type_eph(m_hat_fe_arm));
  ast_free_unattached(m_hat_fe_u);

  ast_t* m_hat_fg = ast_childidx(lookup_member("SubIsoHat", "fg"), 4);
  ast_t* m_hat_fg_u = typealias_unfold(m_hat_fg);
  ASSERT_NE((void*)NULL, m_hat_fg_u);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(m_hat_fg_u));
  ast_t* m_hat_fg_tup = ast_child(m_hat_fg_u);
  ASSERT_EQ(TK_TUPLETYPE, ast_id(m_hat_fg_tup));
  ast_t* m_hat_fg_elem = ast_child(m_hat_fg_tup);
  EXPECT_EQ(TK_TYPEPARAMREF, ast_id(m_hat_fg_elem));
  EXPECT_FALSE(cap_series_has_conversion(m_hat_fg_elem));
  EXPECT_TRUE(cap_series_empty(m_hat_fg_elem));
  EXPECT_EQ(TK_NONE, type_eph(m_hat_fg_elem));
  ast_free_unattached(m_hat_fg_u);

  ast_t* m_trn_hat = ast_childidx(lookup_member("SubTrnHat", "ft_hat"), 4);
  EXPECT_FALSE(cap_series_has_conversion(m_trn_hat));
  EXPECT_TRUE(cap_series_empty(m_trn_hat));
  EXPECT_EQ(TK_NONE, type_eph(m_trn_hat));
  ast_t* m_trn_plain = ast_childidx(lookup_member("SubTrnHat", "ft_plain"), 4);
  EXPECT_FALSE(cap_series_has_conversion(m_trn_plain));
  EXPECT_TRUE(cap_series_eph_only(m_trn_plain));
  ast_t* m_trn_box = ast_childidx(lookup_member("SubTrnHat", "ft_box"), 4);
  EXPECT_FALSE(cap_series_has_conversion(m_trn_box));
  EXPECT_TRUE(cap_series_eph_only(m_trn_box));
  cap_eph_op_t trn_box_ops[CAP_EPH_OPS_MAX];
  ASSERT_EQ(2, cap_series_eph_ops(m_trn_box, trn_box_ops));
  EXPECT_EQ(CAP_EPH_ALIAS, trn_box_ops[0]);
  EXPECT_EQ(CAP_EPH_ALIAS, trn_box_ops[1]);

  // Non-canonicalization of multi-cap constraints and iftype-narrowed
  // synthesized lambdas/objects.
  const char* nocanon_src =
    "class Multi[U: (String ref | String iso), V: Any #send]\n"
    "  fun f(u: U iso, v: V iso) => None\n"
    "primitive P\n"
    "  fun g[T: Any #any](x: T) =>\n"
    "    iftype T <: String iso then\n"
    "      let l = {(a: T iso): T iso => consume a}\n"
    "      let o = object\n"
    "        fun h[U: T](a: U iso): U iso => consume a\n"
    "      end\n"
    "    end\n";

  TearDown();
  SetUp();
  DO(test_compile(nocanon_src, "verify"));
  EXPECT_TRUE(cap_series_has_conversion(type_of("u")));
  EXPECT_TRUE(cap_series_has_conversion(type_of("v")));
  ast_t* l_type = type_of("l");
  ASSERT_NE((void*)NULL, l_type);
  ast_t* l_def = (ast_t*)ast_data(l_type);
  ASSERT_NE((void*)NULL, l_def);
  ast_t* l_apply = ast_get(l_def, stringtab(opt.strtab, "apply"));
  ASSERT_NE((void*)NULL, l_apply);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(l_apply, 3), 0), 1)));
  EXPECT_TRUE(cap_series_has_conversion(ast_childidx(l_apply, 4)));
  ast_t* o_type = type_of("o");
  ASSERT_NE((void*)NULL, o_type);
  ast_t* o_def = (ast_t*)ast_data(o_type);
  ASSERT_NE((void*)NULL, o_def);
  ast_t* o_h = ast_get(o_def, stringtab(opt.strtab, "h"));
  ASSERT_NE((void*)NULL, o_h);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(o_h, 3), 0), 1)));
  EXPECT_TRUE(cap_series_has_conversion(ast_childidx(o_h, 4)));

  // Transient written-site `^` is preserved across canonicalization and
  // rejected in non-ephemeral constraints, while `Id[T val^]!` and
  // `Id[T val^] val` clear it and are accepted.
  const struct { const char* src; const char* err; } ephem_bad[] = {
    {"class C[T: String val, A: T val^]\n",
      "can't specify ephemeral (^) in a type parameter constraint"},
    {"type Id[X] is X\nclass C[T: String iso, A: Id[T] val^]\n",
      "can't specify ephemeral (^) in a type parameter constraint"},
    {"type EphemId[X] is X^\nclass C[T: String val, A: EphemId[T]]\n",
      "can't use an ephemeral (^) type in a type parameter constraint"},
    {"type Fn is @{(U8): U8}\nclass C[A: Fn tag^]\n",
      "can't specify ephemeral (^) in a type parameter constraint"},
  };

  for(const auto& c : ephem_bad)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, c.err);
  }

  const char* ephem_ok =
    "type Id[X] is X\n"
    "class C1[T: String val, A: Id[T val^]!]\n"
    "class C2[T: String val, A: Id[T val^] val]\n";

  TearDown();
  SetUp();
  DO(test_compile(ephem_ok, "verify"));
}

TEST_F(CapSeriesTest, ExplicitCapUnsatisfiableConstraintCanonicalization)
{
  const char* decls =
    "type Id[X] is X\n"
    "trait T1\n"
    "class A\n"
    "class B\n"
    "class C\n"
    "class D\n"
    "type Const[X, Y] is X\n"
    "type BadUnion is (A iso | (A val & B val))\n";

  // Unsatisfiable declared constraints must NOT canonicalize explicit
  // capabilities.
  const char* unsat_cases[] = {
    "class G[U: (A val & B val)]\n  fun f(u: U val) => None\n",
    "class G[X: ((A val & B val) | (C val & D val)), U: X]\n"
    "  fun f(u: U val) => None\n",
    "class G[X: (A iso | (B ref & B val)), U: (X box & B box)]\n"
    "  fun f(u: U box) => None\n",
    "class G[X: ((A iso | B ref) & Any iso), U: (X box & B box)]\n"
    "  fun f(u: U box) => None\n",
    "class G[X: ((A iso | B tag) & Any iso), U: (X! & B tag)]\n"
    "  fun f(u: U tag) => None\n",
    "class G[Y: (A iso | B ref), X: (Y & Any iso), U: (X box & B box)]\n"
    "  fun f(u: U box) => None\n",
    "trait T[X: Any #any*]\n  fun f[U: (X! & X)](u: U tag) => None\n"
    "class G is T[A iso^]\n",
    "class G[U: ((A val | B val) & (B val | C val) & (A val | C val))]\n"
    "  fun f(u: U val) => None\n",
  };

  for(const char* c : unsat_cases)
  {
    std::string src = std::string(decls) + c;
    SCOPED_TRACE(c);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
    ast_t* m = lookup_member("G", "f");
    ASSERT_NE((void*)NULL, m);
    ast_t* p0 = ast_childidx(ast_childidx(ast_childidx(m, 3), 0), 1);
    EXPECT_TRUE(cap_series_has_conversion(p0));
  }

  // Unions/tuples with an unsatisfiable arm DO canonicalize when the
  // satisfiable arm has a single capability.
  const char* sat_single_cases[] = {
    "class G[U: (A iso | (A val & B val))]\n  fun f(u: U iso) => None\n",
    "class G[X: (A iso | (A val & B val)), U: X]\n"
    "  fun f(u: U iso) => None\n",
    "class G[U: BadUnion]\n  fun f(u: U iso) => None\n",
    "class G[C1: (A1 & String val), A1: B1, B1: A1]\n"
    "  fun f(u: C1 val) => None\n",
    "class G[Bad: (A val & B val), U: Const[String iso, Bad]]\n"
    "  fun f(u: U iso) => None\n",
    "trait T[X: Any #any*]\n  fun f[U: (X! & Any #any*)](u: U iso) => None\n"
    "class G is T[A iso^]\n",
    "class G[U: ((D iso | (A val & B val)) & (D iso | (B val & C val)))]\n"
    "  fun f(u: U iso) => None\n",
  };

  for(const char* c : sat_single_cases)
  {
    std::string src = std::string(decls) + c;
    SCOPED_TRACE(c);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
    ast_t* m = lookup_member("G", "f");
    ASSERT_NE((void*)NULL, m);
    ast_t* p0 = ast_childidx(ast_childidx(ast_childidx(m, 3), 0), 1);
    EXPECT_FALSE(cap_series_has_conversion(p0));
  }

  // An explicit non-ephemeral `T iso` is not ephemeral (`iso^`), even when `T`
  // permits ephemeral types (`T: A #any*`).
  const char* no_ephem_src =
    "class A\n"
    "primitive P\n"
    "  fun bad[T: A #any*](x: T iso) =>\n"
    "    let y: T iso = x\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(no_ephem_src, "right side must be a subtype of left side");

  // Inherit `f` from two traits so CWSat and CWUnsat test canonicalization
  // of merged inherited signatures for `(T iso & A iso)` vs `(T iso & A iso^)`.
  const char* keeps_eph_clean =
    "class A\n"
    "trait CW1[X: Any #any*, H: Any #any*]\n"
    "  fun f[U: (X & H)](u: U iso)\n"
    "trait CW2[X: Any #any*, H: Any #any*]\n"
    "  fun f[U: (X & H)](u: U iso)\n"
    "trait CWSat[T: A #any*] is (CW1[T iso, A iso] & CW2[T iso, A iso])\n"
    "trait CWUnsat[T: A #any*] is (CW1[T iso, A iso^] & CW2[T iso, A iso^])\n";

  TearDown();
  SetUp();
  DO(test_compile(keeps_eph_clean, "verify"));
  // Written `T iso` is non-ephemeral `iso`, so `(T iso & A iso)` is
  // satisfiable with single cap `iso` (canonicalizes `U iso` to `U`), while
  // `(T iso & A iso^)` is unsatisfiable (keeps `U iso` uncanonicalized).
  ast_t* sat_m = lookup_member("CWSat", "f");
  ASSERT_NE((void*)NULL, sat_m);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(sat_m, 3), 0), 1)));
  ast_t* unsat_m = lookup_member("CWUnsat", "f");
  ASSERT_NE((void*)NULL, unsat_m);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(unsat_m, 3), 0), 1)));
}

TEST_F(CapSeriesTest, ExplicitCapConcreteBareTypesAndBareConstraints)
{
  // Resolved concrete bare types: `Fn val`/`Fn box`/`Fn tag` unify to `Fn val`,
  // are callable, and agree across invariant lambda signatures.
  const char* bare_ok =
    "type Fn is @{(U8): U8}\n"
    "primitive BareOk\n"
    "  fun f(fn: Fn): U8 =>\n"
    "    let fv: Fn val = fn\n"
    "    let fb: Fn box = fn\n"
    "    let ft: Fn tag = fn\n"
    "    let ft2: FnTag = fn\n"
    "    let l1: {(Fn tag): Fn tag} = {(x: Fn val): Fn val => x}\n"
    "    let l2: {(Fn val): Fn val} = l1\n"
    "    let fn2: Fn = fn\n"
    "    let c1: Fn val = consume tag fn2\n"
    "    let r1: Fn val = recover tag fn end\n"
    "    let r2: Fn val = recover val fn end\n"
    "    ft(1) + fb(2) + fv(3) + ft2(4) + c1(5) + r1(6) + r2(7) + l2(fn)(8)\n"
    "type FnTag is Fn tag\n";

  DO(test_compile(bare_ok, "verify"));
  for(const char* name : {"ft", "fb", "ft2"})
  {
    ast_t* t = type_of(name);
    ASSERT_NE((void*)NULL, t) << name;
    ast_t* u = (ast_id(t) == TK_TYPEALIASREF) ?
      typealias_unfold(t) : ast_dup(t);
    ASSERT_NE((void*)NULL, u) << name;
    EXPECT_EQ(TK_VAL, type_cap(u)) << name;
    ast_free_unattached(u);
  }

  // Incompatible capabilities on concrete bare types are rejected.
  const char* bare_decls =
    "type Fn is @{(U8): U8}\n"
    "type FnPair is (Fn, U8)\n";

  const struct { const char* src; const char* err; } bare_bad[] = {
    {"class B\n  fun f(x: Fn ref) => None\n",
      "bare types always have 'val' capability"},
    {"class B\n  fun f(x: Fn iso) => None\n",
      "bare types always have 'val' capability"},
    {"class B\n  fun f(x: Fn trn) => None\n",
      "bare types always have 'val' capability"},
    {"class B\n  fun f(x: Fn iso!) => None\n",
      "bare types always have 'val' capability"},
    {"class B\n  fun f(x: Fn trn!) => None\n",
      "bare types always have 'val' capability"},
    {"class B\n  fun f(x: FnPair ref) => None\n",
      "can't apply a capability to a tuple type alias"},
    {"type BadRef is Fn ref\n",
      "bare types always have 'val' capability"},
    {"type BadIsoBang is Fn iso!\n",
      "bare types always have 'val' capability"},
    {"class B\n  fun f(x: @{(U8): U8} box) => None\n",
      "a bare lambda can only have a 'val' capability"},
  };

  for(const auto& c : bare_bad)
  {
    std::string src = std::string(bare_decls) + c.src;
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.err);
  }

  // Accepted cases alongside the bare-type restriction: `T val` compiles on
  // plain `[T]` and `[T: Fn]`, `[T: Any #any]` accepts `T tag`/`T iso`,
  // `[T: Pointer[None] val]` canonicalizes `T val` to `T`, a pointer constraint
  // accepts `T ref` whatever the pointer points to, and a single-capability
  // field `let _x: T tag` canonicalizes to `T`.
  const char* deferred_ok =
    "type Fn is @{(U8): U8}\n"
    "type RecStr is (String val | Array[RecStr])\n"
    "type MakeTagLam[X] is {(X tag): None}\n"
    "type MakeGen[X] is {[A: X](A tag): None}\n"
    "trait UserTrait\n"
    "class PlainVal[T]\n"
    "  fun f(x: T val): (T val, T val) => (x, x)\n"
    "class BareFnVal[T: Fn]\n"
    "  fun f(x: T val): T val => x\n"
    "class RecStrOk[T: RecStr]\n"
    "  fun f(x: T ref) => None\n"
    "class GoodField[T: String tag]\n"
    "  let _x: T tag\n"
    "  new create(x: T tag) => _x = x\n"
    "class NonBare[T: Any #any]\n"
    "  fun f(x: T tag, y: T iso) => None\n"
    "class SingleCapCanon[T: String tag]\n"
    "  fun f(x: MakeGen[T]) => None\n"
    "class PtrValCanon[T: Pointer[None] val]\n"
    "  fun f(x: T val): T => x\n"
    "class PtrArrayOk[U, T: Pointer[Array[U]] #any]\n"
    "  fun f(x: T ref) => None\n"
    "class PtrUserTrait[A: UserTrait #any, T: Pointer[A] #any]\n"
    "  fun f(x: T ref) => None\n"
    "class PtrNonNoneArg[A: String val, T: Pointer[A] ref]\n"
    "  fun f(x: T ref, y: T box): T => x\n"
    "trait GuardA[X]\n"
    "  fun f(x: X): U8 iftype X <: Any val =>\n"
    "    let t: X tag = x\n"
    "    1\n"
    "  fun f(x: X): U8 => 0\n"
    "class CY[Y] is GuardA[(Y | String)]\n"
    "primitive P\n"
    "  fun iftype_discard[T](x: T) =>\n"
    "    iftype T <: Any #read then\n"
    "      Array[T box]\n"
    "    end\n"
    "    None\n";

  TearDown();
  SetUp();
  DO(test_compile(deferred_ok, "verify"));
  ast_t* ptr_val_f = lookup_member("PtrValCanon", "f");
  ASSERT_NE((void*)NULL, ptr_val_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(ptr_val_f, 3), 0), 1)));
  ast_t* good_field = lookup_member("GoodField", "_x");
  ASSERT_NE((void*)NULL, good_field);
  EXPECT_FALSE(cap_series_has_conversion(ast_childidx(good_field, 1)));
  ast_t* ptr_non_none_f = lookup_member("PtrNonNoneArg", "f");
  ASSERT_NE((void*)NULL, ptr_non_none_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(ptr_non_none_f, 3), 0), 1)));

  // Non-'val' explicit capability on an open type parameter whose constraint
  // allows bare types is rejected.
  const char* deferred_decls =
    "type Fn is @{(U8): U8}\n"
    "type RecBare[X] is (X | Array[RecBare[X]])\n"
    "type Id[X] is X\n"
    "type ToTag[X] is X tag\n"
    "type ToTag2[X] is ToTag[X]\n"
    "type MakeTagLam[X] is {(X tag): None}\n"
    "type MakeTagAlias[X] is (X tag | None)\n"
    "type MakeGen[X] is {[A: X](A tag): None}\n"
    "type RecToTag[X] is (X tag | Array[RecToTag[X]])\n"
    "trait SomeTrait[X]\n"
    "interface EmptyIface\n";

  const struct { const char* src; const char* prefix; } deferred_bad[] = {
    {"class B[T]\n  fun f(x: T tag) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  let _x: (T tag | None) = None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T, U: T tag]\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T] is SomeTrait[T tag]\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: Id[T] tag) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: ToTag[T]) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: ToTag2[T]) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: MakeTagLam[T]) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: MakeTagAlias[T]) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: MakeGen[T]) => None\n",
      "can't apply capability 'tag' to type parameter 'A'"},
    {"class B[T]\n  fun f(x: RecToTag[T]) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: val->T iso^) => None\n",
      "can't apply capability 'iso^' to type parameter 'T'"},
    {"class B[T: Fn]\n  fun f(x: T tag) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T: (#send | String #any)]\n  fun f(x: T ref) => None\n",
      "can't apply capability 'ref' to type parameter 'T'"},
    {"class B[U, T: RecBare[U]]\n  fun f(x: T tag) => None\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"trait TTupBare[X]\n  fun f[T: X](x: T tag) => None\n"
      "class CTupBare[U] is TTupBare[(U, U8)]\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: T) => let y = consume tag x\n",
      "can't consume to capability 'tag' on type parameter 'T'"},
    {"class B[T: #send]\n  fun f(x: T) => let y = recover tag x end\n",
      "can't recover to capability 'tag' on type parameter 'T'"},
    {"class B[T]\n  fun f(x: T) => recover let y = x end\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: T) =>\n"
      "    let a: T = consume x\n"
      "    recover let y = a end\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(p: (T, U8)) =>\n"
      "    recover let y = p._1 end\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: T) =>\n"
      "    recover {() => x} end\n",
      "can't apply capability 'tag' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: T) =>\n"
      "    let z = iftype T <: Any #read then\n"
      "      Array[T box]\n"
      "    else\n"
      "      None\n"
      "    end\n",
      "can't apply capability 'box' to type parameter 'T'"},
    {"class B[T]\n  fun f(x: T) =>\n"
      "    iftype T <: #read then\n"
      "      let _: (T box | None) = None\n"
      "    end\n",
      "can't apply capability 'box' to type parameter 'T'"},
  };

  for(const auto& c : deferred_bad)
  {
    std::string src = std::string(deferred_decls) + c.src;
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "verify"));
    EXPECT_EQ(1u, errors_get_count(opt.check.errors));
    errormsg_t* err = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, err);
    ASSERT_NE((void*)NULL, strstr(err->msg, c.prefix)) << err->msg;
    ASSERT_NE((void*)NULL, strstr(err->msg,
      "allows bare types; only 'val' is allowed here")) << err->msg;
    ASSERT_NE((void*)NULL, err->frame);
    ASSERT_NE((void*)NULL, strstr(err->frame->msg, "Any #any"));
  }

  // `consume ref x` and `recover ref x end` (with sendable `x: T` on `#send`,
  // which still allows bare types) must report the ordinary capability error,
  // NOT the bare-type error.
  const struct { const char* src; const char* err; } ordinary_cap_bad[] = {
    {"class B[T]\n  fun f(x: T) => let y = consume ref x\n",
      "can't consume to this capability"},
    {"class B[T: #send]\n  fun f(x: T) => let y = recover ref x end\n",
      "can't recover to this capability"},
  };

  for(const auto& c : ordinary_cap_bad)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, c.err);
  }
}

TEST_F(CapSeriesTest, ExplicitCapWrittenModifiersAndExpressions)
{
  // Repeated alias in intersection constraint (`Id[U] & Id[U]` where `U` is
  // unconstrained) still allows bare types and rejects non-'val' explicit
  // capabilities.
  const char* repeated_alias_isect =
    "type Id[X] is X\n"
    "class C[U, T: (Id[U] & Id[U])]\n"
    "  fun f(x: T ref) => None\n";

  TEST_ERRORS_1(repeated_alias_isect,
    "allows bare types; only 'val' is allowed here");

  // Alias-wrapped non-'val' explicit capabilities on type parameters whose
  // constraints allow bare types must fail when leaving an iftype branch.
  const char* iftype_alias_decls =
    "type Id[X] is X\n"
    "type ToBox[X] is X box\n"
    "type ToRef[X] is X ref\n"
    "type BoxedArr[X] is Array[ToBox[X]]\n";

  const char* iftype_alias_bad[] = {
    "class B[U]\n"
    "  fun f(x: U) =>\n"
    "    let z = iftype U <: Any #read then\n"
    "      Array[ToBox[U]]\n"
    "    else\n"
    "      None\n"
    "    end\n",
    "class B[U]\n"
    "  fun f(x: U) =>\n"
    "    let z = iftype U <: Any #read then\n"
    "      Array[Id[U] box]\n"
    "    else\n"
    "      None\n"
    "    end\n",
    "class B[T]\n"
    "  fun f(x: T) =>\n"
    "    let z = iftype T <: Any #read then\n"
    "      Array[ToRef[T]]\n"
    "    else\n"
    "      None\n"
    "    end\n",
    "class B[U]\n"
    "  fun f(x: U) =>\n"
    "    let z = iftype U <: Any #read then\n"
    "      let r: BoxedArr[U] = Array[ToBox[U]]\n"
    "      r\n"
    "    else\n"
    "      None\n"
    "    end\n",
  };

  for(const char* bad : iftype_alias_bad)
  {
    std::string src = std::string(iftype_alias_decls) + bad;
    SCOPED_TRACE(bad);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "allows bare types; only 'val' is allowed here");
  }

  // Inside lambdas and object literals, `U tag` and `Id[U] tag` on
  // `[U: String tag]` are equivalent to `U`.
  const char* unlowered_lit_ok =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let l1 = {[U: String tag](x: U tag): U => x }\n"
    "    let l2 = {[U: String tag](x: Id[U] tag): U => x }\n"
    "    let o = object\n"
    "      fun apply[U: String tag](x: U tag): U => x\n"
    "    end\n";

  TearDown();
  SetUp();
  DO(test_compile(unlowered_lit_ok, "verify"));

  // Aliasing (`!`) agrees across inherited trait signatures before
  // canonicalization, and aliasing an ephemeral type in a type parameter
  // constraint produces a non-ephemeral constraint.
  const char* alias_single_ok =
    "type Alias[X: Any #any*] is X!\n"
    "trait Base[X: Any #any]\n"
    "  fun f(x: X!)\n"
    "trait Mid[Y: Any #any] is Base[Y iso]\n"
    "trait Both[Q: Any iso] is (Mid[Q] & Base[Q iso])\n"
    "class ConstraintAlias1[T: String iso, A: Alias[T iso^]]\n"
    "class ConstraintAlias2[T: String val, A: Alias[T val^]]\n";

  TearDown();
  SetUp();
  DO(test_compile(alias_single_ok, "verify"));

  // Explicit `val^` on an open type parameter and `tag^` on a bare type are
  // non-ephemeral (since `val` does not track ephemerality), so direct and
  // alias-wrapped forms agree across merged trait signatures.
  const char* non_tracking_eph_ok =
    "type Id[X: Any #any*] is X\n"
    "type ToValHat[X: Any #any*] is X val^\n"
    "type Fn is @{(U8): U8}\n"
    "type FnTagHat is Fn tag^\n"
    "trait SubA[X: Any #any*]\n"
    "  fun f(x: X val): X val\n"
    "trait SubB[X: Any #any*]\n"
    "  fun f(x: X val^): X val^\n"
    "trait MergeTP[T: Any #any] is (SubA[T] & SubB[T])\n"
    "class ImplTP[T: Any #any] is MergeTP[T]\n"
    "  fun f(x: Id[T] val^): ToValHat[T] => x\n"
    "class Parity[T: Any #any]\n"
    "  fun check(a: T val^, b: Id[T] val^, c: ToValHat[T],\n"
    "    d: Fn tag^, e: FnTagHat, f: Fn val) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(non_tracking_eph_ok, "verify"));
  ast_t* b_unfolded = typealias_unfold(type_of("b"));
  ast_t* c_unfolded = typealias_unfold(type_of("c"));
  ASSERT_NE((void*)NULL, b_unfolded);
  ASSERT_NE((void*)NULL, c_unfolded);
  EXPECT_EQ(TK_NONE, type_eph(b_unfolded));
  EXPECT_EQ(TK_NONE, type_eph(c_unfolded));
  EXPECT_TRUE(cap_changes_equal(type_of("a"), b_unfolded));
  EXPECT_TRUE(cap_changes_equal(type_of("a"), c_unfolded));
  ast_free_unattached(b_unfolded);
  ast_free_unattached(c_unfolded);
  ast_t* d_unfolded = typealias_unfold(type_of("d"));
  ast_t* e_unfolded = typealias_unfold(type_of("e"));
  ast_t* f_unfolded = typealias_unfold(type_of("f"));
  ASSERT_NE((void*)NULL, d_unfolded);
  ASSERT_NE((void*)NULL, e_unfolded);
  ASSERT_NE((void*)NULL, f_unfolded);
  EXPECT_EQ(TK_NONE, type_eph(d_unfolded));
  EXPECT_EQ(TK_NONE, type_eph(e_unfolded));
  EXPECT_EQ(TK_VAL, type_cap(d_unfolded));
  EXPECT_EQ(TK_VAL, type_cap(e_unfolded));
  EXPECT_EQ(TK_VAL, type_cap(f_unfolded));
  ast_free_unattached(d_unfolded);
  ast_free_unattached(e_unfolded);
  ast_free_unattached(f_unfolded);

  // Aliasing `iso` resolves to `tag` both directly (`T iso!`) and through a
  // type alias (`ToIsoBang[A iso^]`).
  const char* alias_body_iso_bang =
    "type ToIsoBang[X: Any #any*] is X iso!\n"
    "class A\n"
    "primitive P\n"
    "  fun f(x: ToIsoBang[A iso^]): A tag => x\n"
    "  fun g[T: A #any](y: T iso!): T tag => y\n";

  TearDown();
  SetUp();
  DO(test_compile(alias_body_iso_bang, "verify"));
  EXPECT_EQ(TK_TAG, type_cap(type_of("y")));
  EXPECT_EQ(TK_NONE, type_eph(type_of("y")));

  // Valid bare aliases, chains, constructors, recover, consume, and iftype
  // branch exits.
  const char* expr_and_bare_clean =
    "type BareFn is @{(U8): U8}\n"
    "type BareAlias is BareFn\n"
    "class Maker\n"
    "  new create() => None\n"
    "  new iso make_iso() => None\n"
    "  fun iso take_iso() => None\n"
    "  fun box tag_me(): Maker tag => this\n"
    "class FieldHolder[T: Maker #any]\n"
    "  var _x: T\n"
    "  new create(x: T) => _x = consume x\n"
    "  fun ref swap(old: T tag, next: T): T^ => consume next\n"
    "  fun ref take_tag(next: T) =>\n"
    "    _x = swap(consume tag _x, consume next)\n"
    "class CapsetCanon[X: ((U8 val | String ref) & U8 #read)]\n"
    "  fun f(x: X val): X => x\n"
    "primitive ExprPaths\n"
    "  fun write_outside_fallback[U: Any #read, V](x: U) =>\n"
    "    let z_fb = iftype U <: V then\n"
    "      let y: U box = x\n"
    "      y\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun bare_alias_forms(f: BareFn): U8 =>\n"
    "    let a: BareAlias tag = f\n"
    "    let b: BareAlias box = f\n"
    "    let p: (BareFn tag, U8) = (f, 1)\n"
    "    a(1) + b(2) + p._1(p._2)\n"
    "  fun chain_weaken[T: Maker iso](x: T): T! =>\n"
    "    let chain_res = (consume x) .> take_iso()\n"
    "    chain_res\n"
    "  fun ctor_open[T: Maker ref](): T ref =>\n"
    "    let ctor_r = T.create()\n"
    "    ctor_r\n"
    "  fun ctor_multi[T: Maker #any](): T ref =>\n"
    "    let ctor_multi_r = T.create()\n"
    "    ctor_multi_r\n"
    "  fun ctor_iso[T: Maker iso](): T^ =>\n"
    "    let ctor_iso_r = T.make_iso()\n"
    "    consume ctor_iso_r\n"
    "  fun recover_outer_tuple[T: Any #any](p: (T, U8)): T tag =>\n"
    "    recover tag p._1 end\n"
    "  fun id_tag[A: Any tag](a: A): A => a\n"
    "  fun widen_iso[T: Maker iso](x: T): T! =>\n"
    "    let widen_res = id_tag(consume x)\n"
    "    widen_res\n"
    "  fun trn_alias_box[T: Maker #any](x: T trn): T box =>\n"
    "    let y: T box = x\n"
    "    y\n"
    "  fun narrowed_leaf_ok[T: Any #any, U: Any iso](u: U): (T tag | None) =>\n"
    "    iftype U <: T then\n"
    "      let r: U tag = u\n"
    "      r\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun iso_exit[T: Any #any, U: Any iso](u: U!): (T! | None) =>\n"
    "    iftype U <: T then u else None end\n"
    "  fun narrowed_trn_ok[T: Any #any, U: Any trn](u: U): (T box | None) =>\n"
    "    iftype U <: T then\n"
    "      let r: U box = u\n"
    "      r\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun trn_exit[T: Any #any, U: Any trn](u: U!): (T! | None) =>\n"
    "    iftype U <: T then u else None end\n"
    "  fun trn_exit_untyped[T: Any #any, U: Any trn](u: U!): (T! | None) =>\n"
    "    let x_untyped = iftype U <: T then u else None end\n"
    "    x_untyped\n"
    "  fun narrowed_plain_ok[T, U: Any iso](u: U): (Any tag | None) =>\n"
    "    iftype U <: T then\n"
    "      let r: U tag = u\n"
    "      r\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun exercise_exits(si: String iso, si2: String iso, st: String trn,\n"
    "    sp: (String trn, String trn)) =>\n"
    "    let a0: (String tag | None) = iso_exit[String iso, String iso](si)\n"
    "    let a1: (String tag | None) = iso_exit[String tag, String iso](si)\n"
    "    let a2: (String ref | None) = iso_exit[String ref, String iso](si)\n"
    "    let b1: (String tag | None) = trn_exit[String tag, String trn](st)\n"
    "    let b2: (String box | None) = trn_exit[String trn, String trn](st)\n"
    "    let b3: (String ref | None) = trn_exit[String ref, String trn](st)\n"
    "    let b4: (String val | None) = trn_exit[String val, String trn](st)\n"
    "    let b5: ((String box, String tag) | None) =\n"
    "      trn_exit[(String box, String tag), (String trn, String trn)](sp)\n"
    "    let b6: (String box | None) =\n"
    "      narrowed_trn_ok[String tag, String trn](consume st)\n"
    "    let b7: (String tag | None) =\n"
    "      narrowed_leaf_ok[String tag, String iso](consume si)\n"
    "    let b8: (String box | None) =\n"
    "      trn_exit_untyped[String box, String trn](sp._1)\n"
    "    let b9: (Any tag | None) =\n"
    "      narrowed_plain_ok[String tag, String iso](consume si2)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ExprPaths.write_outside_fallback[String val, Any val](\"hi\")\n"
    "    ExprPaths.exercise_exits(recover iso String end,\n"
    "      recover iso String end, recover trn String end,\n"
    "      (recover trn String end, recover trn String end))\n"
    "primitive UnsatBare\n"
    "  fun use_capset_canon(): U8 =>\n"
    "    CapsetCanon[U8 val].f(1)\n"
    // `Pointer[None] iso` is only `iso`. So `T` is `iso` in PtrSend and `ref`
    // in PtrShare, and `T val` keeps its conversion.
    "class PtrSend[X: Pointer[None] iso, T: (#send & X)]\n"
    "  fun f(x: T val) => None\n"
    "class PtrShare[X: Pointer[None] iso, T: ((#share & X) | String ref)]\n"
    "  fun f(x: T val) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(expr_and_bare_clean, "verify"));
  ast_t* x_untyped_t = type_of("x_untyped");
  ASSERT_NE((void*)NULL, x_untyped_t);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(x_untyped_t));
  bool found_t_alias = false;
  for(ast_t* m = ast_child(x_untyped_t); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_TYPEPARAMREF)
    {
      EXPECT_STREQ("T", ast_name(ast_child(m)));
      EXPECT_EQ(TK_ALIASED, type_eph(m));
      EXPECT_FALSE(cap_series_has_conversion(m));
      found_t_alias = true;
    }
  }
  EXPECT_TRUE(found_t_alias);
  ast_t* ptr_send_f = lookup_member("PtrSend", "f");
  ASSERT_NE((void*)NULL, ptr_send_f);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(ptr_send_f, 3), 0), 1)));
  ast_t* pb_multi_f = lookup_member("PtrShare", "f");
  ASSERT_NE((void*)NULL, pb_multi_f);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(pb_multi_f, 3), 0), 1)));
  // When leaving an iftype branch where the outer type parameter `V` allows
  // bare types, a `V box` isn't valid. The type comes from the constraint of U.
  ast_t* z_fb_t = type_of("z_fb");
  ASSERT_NE((void*)NULL, z_fb_t);
  ASSERT_EQ(TK_NOMINAL, ast_id(z_fb_t));
  EXPECT_STREQ("Any", ast_name(ast_childidx(z_fb_t, 1)));
  EXPECT_EQ(TK_BOX, type_cap(z_fb_t));
  // Single-capability constructors and widened generic call results
  // canonicalize without keeping redundant explicit conversions, while
  // weakening `.>` chains keep CAPENTRY_CHAIN so weakened values do not
  // rewrite to `B!` when leaving `iftype A <: B`.
  ast_t* ctor_ref_t = type_of("ctor_r");
  ASSERT_NE((void*)NULL, ctor_ref_t);
  EXPECT_EQ(TK_NONE, type_eph(ctor_ref_t));
  EXPECT_FALSE(cap_series_has_conversion(ctor_ref_t));
  ast_t* ctor_multi_t = type_of("ctor_multi_r");
  ASSERT_NE((void*)NULL, ctor_multi_t);
  EXPECT_EQ(TK_NONE, type_eph(ctor_multi_t));
  EXPECT_TRUE(cap_series_has_conversion(ctor_multi_t));
  ast_t* ctor_iso_var = type_of("ctor_iso_r");
  ASSERT_NE((void*)NULL, ctor_iso_var);
  EXPECT_FALSE(cap_series_has_conversion(ctor_iso_var));
  ast_t* ctor_iso_m = lookup_member("ExprPaths", "ctor_iso");
  ASSERT_NE((void*)NULL, ctor_iso_m);
  ast_t* ctor_iso_assign = ast_child(ast_childidx(ctor_iso_m, 7));
  ASSERT_NE((void*)NULL, ctor_iso_assign);
  ast_t* ctor_iso_call = ast_childidx(ctor_iso_assign, 1);
  ASSERT_NE((void*)NULL, ctor_iso_call);
  ast_t* ctor_iso_call_t = ast_type(ctor_iso_call);
  ASSERT_NE((void*)NULL, ctor_iso_call_t);
  EXPECT_EQ(TK_EPHEMERAL, type_eph(ctor_iso_call_t));
  EXPECT_FALSE(cap_series_has_conversion(ctor_iso_call_t));
  ast_t* chain_res = type_of("chain_res");
  ASSERT_NE((void*)NULL, chain_res);
  EXPECT_TRUE(cap_series_ends_in_chain(chain_res));
  EXPECT_EQ(TK_TAG, type_cap(chain_res));
  EXPECT_EQ(TK_NONE, type_eph(chain_res));
  ast_t* widen_res = type_of("widen_res");
  ASSERT_NE((void*)NULL, widen_res);
  EXPECT_FALSE(cap_series_has_conversion(widen_res));
  EXPECT_EQ(TK_ALIASED, type_eph(widen_res));
  ast_t* cc_f = lookup_member("CapsetCanon", "f");
  ASSERT_NE((void*)NULL, cc_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(cc_f, 3), 0), 1)));

  TearDown();
  SetUp();
  DO(test_compile(expr_and_bare_clean, "ir"));
}

TEST_F(CapSeriesTest, ExplicitCapWithUnsatisfiableConnectedConstraint)
{
  // No type argument can satisfy a constraint that is connected to `A`, so no
  // instantiation gives `A` a bare type.
  const char* ok[] = {
    "class C[A, B: (A & String val & U8 val)]\n"
      "  fun f(x: A box) => None\n",
    "class C[B: (A & String val & U8 val), A]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: A, D: (B & String val & U8 val)]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B, D: (A & B & Any #any), E: (B & String val & U8 val)]\n"
      "  fun f(x: A box) => None\n",
    "class Box[X]\n"
      "class C[A, B: (Box[A] val & String val)]\n"
      "  fun f(x: A box) => None\n",
    "class C\n"
      "  fun f[A, B: (A & String val & U8 val)](x: A box) => None\n",
    "class C[E, F: (E & String val & U8 val)]\n"
      "  fun f[A, B: (A & E)](x: A box) => None\n",
    "class C[A: #read, B: (A & String val & U8 val)]\n"
      "  fun f(x: A box) => None\n"
  };

  for(const char* src : ok)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "expr"));
  }

  // The first constraint holds for a union of a tuple that has a bare type in
  // it and `String val`. The unsatisfiable one in the second isn't connected to
  // `A`.
  const char* bad[] = {
    "class C[A, B: (A & String val)]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (String val & U8 val)]\n"
      "  fun f(x: A box) => None\n",
    "class C[E, F: (E & String val & U8 val)]\n"
      "  fun f[A](x: A box) => None\n"
  };

  for(const char* src : bad)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {
      "can't apply capability 'box' to type parameter 'A' because its "
        "constraint allows bare types; only 'val' is allowed here",
      NULL
    };
    DO(test_expected_errors(src, "expr", errs));
  }
}

TEST_F(CapSeriesTest, ExplicitCapWithForcedTypeArgument)
{
  const char* decls =
    "class Box[X]\n"
    "trait Tr[X]\n"
    "type Id[X] is X\n"
    "type Pair[X] is (Box[X], U8)\n";

  // A type argument for `A` with a bare type in it can't satisfy the
  // constraints, because the two types with the same class need the same type
  // argument.
  const char* ok[] = {
    "class C[A, B: (Box[A] & Box[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (Box[String val] & Box[A])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: Box[A], D: (B & Box[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (Box[Box[A]] & Box[Box[String val]])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (Box[(A, U8)] & Box[(String val, U8)])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (Box[(A | None)] & Box[(String val | None)])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (Box[Id[A]] & Box[Id[String val]])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: ((Box[A] | None) & Box[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, D: Any #any, B: (Box[A] & Box[D])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, D, B: (Box[A] & Box[D]), E: (Box[D] & Box[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[D, A: D, B: (Box[D] & Box[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: Box[A]]\n"
      "  fun f() =>\n"
      "    iftype B <: Box[String val] then\n"
      "      let x: (A box | None) = None\n"
      "    end\n",
    "class C[A, D: E, E, B: (Box[A] & Box[(D | E)]), F: (Box[E] & Box[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, D: E, E, B: (Box[A] & Box[D]), F: (Box[E] & Box[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (Box[Pair[A]] & Box[(Box[String val], U8)])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (Box[Box[String val]] & Box[Id[Box[A]]])]\n"
      "  fun f(x: A box) => None\n"
  };

  for(const char* src : ok)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile((std::string(decls) + src).c_str(), "expr"));
  }

  // The constraints don't keep bare types out of `A`, or, for the two `Tr`s, the
  // compiler doesn't check it.
  const char* bad[] = {
    "class C[A, D, B: (Box[A] & Box[D])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: ((Box[A] & Box[String val]) | None)]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, D, B: (Box[D] & Box[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: (Tr[A] & Tr[String val])]\n"
      "  fun f(x: A box) => None\n",
    "class C[A, B: Box[A]]\n"
      "  fun f() =>\n"
      "    iftype B <: Box[String val] then None else\n"
      "      let x: (A box | None) = None\n"
      "    end\n"
  };

  for(const char* src : bad)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1((std::string(decls) + src).c_str(),
      "allows bare types; only 'val' is allowed here");
  }
}

TEST_F(CapSeriesTest, ExplicitCapWithUnsatisfiableConstraintInScope)
{
  // Each program uses `A box` or `consume tag` where nothing can satisfy a
  // constraint or a condition in scope.
  const char* ok[] = {
    "class C[A, B: A]\n"
      "  fun f() =>\n"
      "    iftype B <: (String val & U8 val) then\n"
      "      let x: (A box | None) = None\n"
      "    end\n",
    "class C[A, B: A]\n"
      "  fun f() =>\n"
      "    iftype B <: (String val & U8 val) then\n"
      "      iftype A <: A then\n"
      "        let x: (A box | None) = None\n"
      "      end\n"
      "    end\n",
    "class C[A, B: A]\n"
      "  fun f() => None\n"
      "  fun f() iftype B <: (String val & U8 val) =>\n"
      "    let x: (A box | None) = None\n",
    "class C[A, B: A, D]\n"
      "  fun f() => None\n"
      "  fun f() iftype D <: Any #any and B <: (String val & U8 val) =>\n"
      "    let x: (A box | None) = None\n",
    "class C[A]\n"
      "  fun f[B: (A & String val & U8 val)](x: A box) => None\n",
    "class C[A]\n"
      "  fun f[B: (A & String val & U8 val)]() =>\n"
      "    let x: (A box | None) = None\n",
    "class C[A]\n"
      "  fun f[B: (A & String val & U8 val)](x: A) =>\n"
      "    consume tag x\n",
    "class C[A, B: A]\n"
      "  fun f(x: A) =>\n"
      "    iftype B <: (String val & U8 val) then\n"
      "      consume tag x\n"
      "    end\n",
    "class C[A, B: A, D]\n"
      "  fun f() =>\n"
      "    iftype D <: Any #any then None\n"
      "    elseif B <: (String val & U8 val) then\n"
      "      let x: (A box | None) = None\n"
      "    end\n",
    "class C[A, B: A, D]\n"
      "  fun f() =>\n"
      "    iftype (D, B) <: (Any #any, (String val & U8 val)) then\n"
      "      let x: (A box | None) = None\n"
      "    end\n"
  };

  for(const char* src : ok)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "expr"));
  }

  // The constraint or the condition isn't in scope, or a type can satisfy it, or
  // a lambda can leave the branch. With `B <: String val`, `A` can be
  // `(String val | (@{(): None}, U8))`. The call of `g` needs the check of the
  // default argument first, and the constraints around the call don't count
  // there.
  const char* bad[] = {
    "class C[A, B: A]\n"
      "  fun f() =>\n"
      "    iftype B <: (String val & U8 val) then None else\n"
      "      let x: (A box | None) = None\n"
      "    end\n",
    "class C[A, B: A]\n"
      "  fun f() =>\n"
      "    iftype B <: String val then\n"
      "      let x: (A box | None) = None\n"
      "    end\n",
    "class C[A]\n"
      "  fun f[B: (A & String val & U8 val)]() => None\n"
      "  fun g(x: A box) => None\n",
    "class C[A, B: A]\n"
      "  fun f() => None\n"
      "  fun f() iftype B <: (String val & U8 val) => None\n"
      "  fun g() =>\n"
      "    let x: (A box | None) = None\n",
    "class C[A, B: A]\n"
      "  fun f() =>\n"
      "    object fun g(x: A box) => None end\n",
    "class C[A, B: A]\n"
      "  fun f() =>\n"
      "    let y = iftype B <: (String val & U8 val) then\n"
      "      {(x: A box, b: (B | None)) => None}\n"
      "    else\n"
      "      None\n"
      "    end\n",
    "primitive Mk[X]\n"
      "  fun apply(): X ? => error\n"
      "class C[A, B: A]\n"
      "  fun f() =>\n"
      "    iftype B <: (String val & U8 val) then g() end\n"
      "  fun g(x: Bool = (try recover tag Mk[A]()? end end; true)) => None\n"
  };

  for(const char* src : bad)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "allows bare types; only 'val' is allowed here");
  }
}

// A literal acts like a named type with only the type parameters that it uses.
// Here `B` keeps bare types out of `A`, or makes the code unreachable.
TEST_F(CapSeriesTest, LiteralDoesNotUseConstraintsOfOtherTypeParameters)
{
  const char* bad[] = {
    "class C[A, B: (A & String val & U8 val)]\n"
      "  fun f() =>\n"
      "    object fun g(x: A box) => None end\n",
    "class C[A, B: (A & String val & U8 val)]\n"
      "  fun f() =>\n"
      "    {(x: A box) => None}\n",
    "class C[A, B: (A & String val & U8 val)]\n"
      "  fun f() =>\n"
      "    object\n"
      "      fun g() =>\n"
      "        {(x: A box) => None}\n"
      "    end\n",
    "class C[A, B: A]\n"
      "  fun f() => None\n"
      "  fun f() iftype B <: (String val & U8 val) =>\n"
      "    {(x: A box) => None}\n",
    "class C[A]\n"
      "  fun f[B: (A & String val & U8 val)]() =>\n"
      "    {(x: A box) => None}\n",
    "class Box[X]\n"
      "class C[A, B: (Box[A] & Box[String val])]\n"
      "  fun f() =>\n"
      "    {(x: A box) => None}\n",
    // The type is from a captured variable.
    "class Box[X]\n"
      "class C[A, B: (Box[A] & Box[String val])]\n"
      "  fun f(x: A box) =>\n"
      "    {(): Any tag => x}\n",
    "class Box[X]\n"
      "class C[A, B: (Box[A] & Box[String val])]\n"
      "  fun f(x: A box) =>\n"
      "    object fun g(): Any tag => x end\n"
  };

  for(const char* src : bad)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "allows bare types; only 'val' is allowed here");
    EXPECT_TRUE(has_info("this has only the type parameters that it uses, so "
      "the constraints of others around it don't count"));
  }

  // The lambda that a partial application becomes has the type argument in its
  // parameter and in its body.
  const char* error = "allows bare types; only 'val' is allowed here";
  TearDown();
  SetUp();
  TEST_ERRORS_2(
    "class Box[X]\n"
    "primitive P\n"
    "  fun g[X](x: X) => None\n"
    "class C[A, B: (Box[A] & Box[String val])]\n"
    "  fun f() =>\n"
    "    let h = P~g[A box]()\n",
    error, error);

  // A named type has no type parameters around it.
  TearDown();
  SetUp();
  TEST_ERRORS_1("class C[A]\n  let x: (A box | None) = None\n",
    "allows bare types; only 'val' is allowed here");
  EXPECT_FALSE(has_info("this has only the type parameters that it uses, so "
    "the constraints of others around it don't count"));

  // The literal uses the type parameter whose constraint keeps bare types out. A
  // method guard on that type parameter counts as part of its constraint.
  const char* ok[] = {
    "class C[A: Any #any]\n"
      "  fun f() =>\n"
      "    {(x: A box) => None}\n",
    "class C[A]\n"
      "  fun f() => None\n"
      "  fun f() iftype A <: Any #any =>\n"
      "    {(x: A box) => None}\n",
    "class Box[X]\n"
      "class C[A, B: (Box[A] & Box[String val])]\n"
      "  fun f() =>\n"
      "    {(x: A box, b: (B | None)) => None}\n",
    "class Box[X]\n"
      "class C[A, B: (Box[A] & Box[String val])]\n"
      "  fun f() =>\n"
      "    object fun g(x: A box, b: (B | None)) => None end\n",
    // The guard is on `B`, and `B` keeps bare types out of `A`.
    "class Box[X]\n"
      "class C[A, B: Box[A]]\n"
      "  fun f() => None\n"
      "  fun f() iftype B <: Box[String val] =>\n"
      "    {(x: A box, b: (B | None)) => None}\n",
    "class Box[X]\n"
      "class C[A, B]\n"
      "  fun f() => None\n"
      "  fun f() iftype B <: (Box[A] & Box[String val]) =>\n"
      "    object fun g(x: A box, b: (B | None)) => None end\n",
    "class C[A, B: A]\n"
      "  fun f() => None\n"
      "  fun f() iftype B <: (String val & U8 val) =>\n"
      "    object\n"
      "      fun g() =>\n"
      "        {(x: A box, b: (B | None)) => None}\n"
      "    end\n"
  };

  for(const char* src : ok)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "expr"));
  }
}

TEST_F(CapSeriesTest, ExplicitCapBareLeavesAndRecoverChecks)
{
  // Bare-allowing constraints, aliases, viewpoints, and lambda types reject
  // non-`val` capabilities on open type parameters.
  const char* bare_leaves_more_decls =
    "type Fn is @{(U8): U8}\n"
    "type FnHat is Fn^\n"
    "type Id[X] is X\n"
    "type ToIso[X] is X iso\n"
    "type ToVal[X] is X val\n"
    "type ToTag[X] is X tag\n"
    "type WrapVal[X] is ToIso[X] val\n"
    "type OuterValIso[X] is ToVal[ToIso[X]]\n"
    "type Unused[X] is U8\n"
    "type MakeRefLam[X] is {(): X ref}\n"
    "type MakeTagLam[X] is {(): X tag}\n"
    "type SneakyBox[X] is box->X ref\n";

  const struct { const char* src; const char* err; } bare_leaves_more_bad[] = {
    {"class B[T: #read]\n  fun f(x: T box) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"class FieldBad[T]\n"
      "  var _x: T\n"
      "  new create(x: T) => _x = consume x\n"
      "  fun ref swap(old: Any tag, next: T): T^ => consume next\n"
      "  fun ref take(next: T) => _x = swap(consume tag _x, consume next)\n",
      "allows bare types; only 'val' is allowed here"},
    {"class BoxArrowConsumeBad[T]\n"
      "  let _x: T\n"
      "  new create(x: T) => _x = consume x\n"
      "  fun box f(): Any tag =>\n"
      "    let y: box->T = _x\n"
      "    consume tag y\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadView\n  fun f[T](x: box->T ref) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadSneakyBox\n  fun f(x: SneakyBox[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"primitive BadMakeRefLam\n  fun f(x: MakeRefLam[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"primitive BadToIsoValFn\n  fun f(x: ToIso[Fn] val) => None\n",
      "bare types always have 'val' capability"},
    {"primitive BadWrapValFn\n  fun f(x: WrapVal[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"primitive BadOuterValIsoFn\n  fun f(x: OuterValIso[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"primitive BadToIsoValT\n  fun f[T](x: ToIso[T] val) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadWrapValT\n  fun f[T](x: WrapVal[T]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadToValToIsoT\n  fun f[T](x: ToVal[ToIso[T]]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadToTagValT\n  fun f[T](x: ToTag[T] val) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadDeferredToTag\n  fun f[T](x: box->ToTag[T]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadDeferredIdTag\n  fun f[T](x: box->(Id[T] tag)) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadDeferredUnused\n"
      "  fun f[T](x: box->Unused[ToTag[T]]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadDeferredLam\n  fun f[T](x: box->MakeTagLam[T]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadLeaveIftypeLam\n"
      "  fun f[T](x: T) =>\n"
      "    let l = iftype T <: Any #read then\n"
      "      {(): T tag => x}\n"
      "    else\n"
      "      None\n"
      "    end\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadLeaveIftypeAliasLam\n"
      "  fun f[T](x: T) =>\n"
      "    let l = iftype T <: Any #read then\n"
      "      let m: MakeTagLam[T] = {(): T tag => x}\n"
      "      m\n"
      "    else\n"
      "      None\n"
      "    end\n",
      "allows bare types; only 'val' is allowed here"},
    {"class BadFnHatCon[T: Fn^]\n",
      "can't specify ephemeral (^) in a type parameter constraint"},
    {"class BadFnHatAliasCon[T: FnHat]\n",
      "can't use an ephemeral (^) type in a type parameter constraint"},
    {"class BadBoxedHatCon[A: Any #any, T: ToVal[A]^]\n",
      "can't specify ephemeral (^) in a type parameter constraint"},
    {"type DefaultFn[X, Y = X ref] is Y\n"
      "primitive BadDefFn\n  fun f(x: DefaultFn[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"type DefaultFnIsoBang[X, Y = X iso!] is Y\n"
      "primitive BadDefFnIsoBang\n  fun f(x: DefaultFnIsoBang[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"type DefaultBareUse[T, U = T ref] is (T, U)\n"
      "primitive BadAliasDefaultUse\n"
      "  fun f[T](x: DefaultBareUse[T]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"type ConRef[X, Y: X ref] is Y\n",
      "allows bare types; only 'val' is allowed here"},
    {"primitive BadDigestofConsumeTag\n"
      "  fun id[T](x: T): USize => digestof (consume tag x)\n",
      "allows bare types; only 'val' is allowed here"},
    {"class Box[T]\n"
      "type Inner[X, Y] is (Y ref | Box[Outer[X, X]])\n"
      "type Outer[X, Y] is Inner[X, Y] val\n"
      "primitive BadRecAliasT\n"
      "  fun f[T, S](x: Outer[T, S]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"class Box[T]\n"
      "type Inner[X, Y] is (Y ref | Box[Outer[X, X]])\n"
      "type Outer[X, Y] is Inner[X, Y] val\n"
      "primitive BadRecAliasFn\n"
      "  fun f[S](x: Outer[@{()}, S]) => None\n",
      "bare types always have 'val' capability"},
    {"class Box[T]\n"
      "type BoxArr[X] is Box[val->X ref]\n"
      "primitive BadBoxArrFn\n"
      "  fun f(x: BoxArr[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"class Box[T]\n"
      "type BoxValId[X] is Box[val->Id[X] ref]\n"
      "primitive BadBoxValIdFn\n"
      "  fun f(x: BoxValId[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"class Box[T]\n"
      "type BoxValId[X] is Box[val->Id[X] ref]\n"
      "primitive BadBoxValIdT\n"
      "  fun f[T](x: BoxValId[T]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"class Holder[T]\n"
      "  var _x: T\n"
      "  new create(x: T) => _x = consume x\n"
      "  fun iso get_iso(): iso->T => _x\n"
      "  fun box get_box(): box->T => _x\n"
      "primitive BadRecoverTagIsoBang\n"
      "  fun f[T](h: Holder[T] iso) =>\n"
      "    recover tag\n"
      "      let i: Holder[T] iso = consume h\n"
      "      let v = (consume i).get_iso()\n"
      "      v\n"
      "    end\n",
      "allows bare types; only 'val' is allowed here"},
    {"class Holder[T]\n"
      "  var _x: T\n"
      "  new create(x: T) => _x = consume x\n"
      "  fun box get_box(): box->T => _x\n"
      "primitive BadRecoverTagBox\n"
      "  fun f[T](h: Holder[T] iso) =>\n"
      "    recover tag\n"
      "      let b: Holder[T] box = consume h\n"
      "      b.get_box()\n"
      "    end\n",
      "allows bare types; only 'val' is allowed here"},
  };

  for(const auto& c : bare_leaves_more_bad)
  {
    std::string src = std::string(bare_leaves_more_decls) + c.src;
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.err);
  }

  // A bare type is no Pointer, so a type parameter with a Pointer constraint
  // takes each capability that the constraint allows.
  const char* pointer_constraint_ok =
    "type Id[X] is X\n"
    "type DropLeft[X] is X box->U8\n"
    "type SneakyLhs[X] is X ref->String ref\n"
    "class Box[T]\n"
    "type BoxArr[X] is Box[X ref->String ref]\n"
    "class IsNullIso\n  fun iso is_null(): Bool => false\n"
    "class P1[T: Pointer[None] iso]\n"
    "  fun f(x: T box, y: T iso, z: T tag) => None\n"
    "class P2[T: Pointer[Id[None]] iso]\n  fun f(x: T ref) => None\n"
    "class P3[A, T: Pointer[(A | None)] #any]\n"
    "  fun f(x: T ref) => None\n"
    "class P4[A, T: Pointer[A] ref]\n"
    "  fun f(x: T box) => None\n"
    "class P5[T: Pointer[None] #read]\n"
    "  fun f(x: T ref->String ref, y: SneakyLhs[T], z: box->DropLeft[T],\n"
    "    w: BoxArr[T]) => None\n"
    "primitive P6\n"
    "  fun f[X: Pointer[None] iso, T: (X | IsNullIso iso)](x: T) =>\n"
    "    (consume x) .> is_null()\n"
    "primitive P7\n"
    "  fun f[T: Pointer[None] #read](x: T) =>\n"
    "    recover let y = x .> is_null(); None end\n";

  TearDown();
  SetUp();
  DO(test_compile(pointer_constraint_ok, "verify"));

  // `ToVal` replaces the `iso` in `ToVal[ToIso[Fn]]`, but `ToIso[Fn]` is an
  // error on its own.
  const char* nested_bare_bad =
    "type Fn is @{(U8): U8}\n"
    "type ToIso[X] is X iso\n"
    "type ToVal[X] is X val\n"
    "primitive BadToValToIsoFn\n"
    "  fun f(x: ToVal[ToIso[Fn]]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(nested_bare_bad, "bare types always have 'val' capability");

  // Assigning to an outer `var x: T` inside `recover` reports the non-sendable
  // local error rather than a bare-type capability error.
  const char* recover_assign_var_bad =
    "primitive BadRecoverAssignVar\n"
    "  fun f[T](x': T, mk: {(): T} val) =>\n"
    "    var x: T = consume x'\n"
    "    recover x = mk(); None end\n";

  TearDown();
  SetUp();
  const char* recover_assign_var_errs[] = {
    "can't access a non-sendable local",
    "left side must be something that can be assigned to",
    NULL
  };
  DO(test_expected_errors(recover_assign_var_bad, "expr",
    recover_assign_var_errs));

  // Valid bare-type, alias-arrow, `iftype`, and `recover` cases.
  const char* recover_and_bare_ok =
    "type Fn is @{(U8): U8}\n"
    "type FnHat is Fn^\n"
    "type BareHat is @{(U8): U8} val^\n"
    "type Id[X] is X\n"
    "class Box[T]\n"
    "type BoxArr[X] is Box[X ref->String ref]\n"
    "type BoxValId[X] is Box[val->Id[X] ref]\n"
    "class GoodFnHatBang[T: FnHat!]\n"
    "class GoodBareHatVal[A: BareHat val]\n"
    "class Holder[T]\n"
    "  var _x: T\n"
    "  new create(x: T) => _x = consume x\n"
    "  fun iso get_iso(): iso->T => _x\n"
    "  fun trn get_trn(): trn->T => _x\n"
    "  fun box get_box(): box->T => _x\n"
    "primitive GoodBoxArr\n"
    "  fun f(a: BoxArr[String], b: BoxValId[String]) => None\n"
    "  fun id[T: Any #any](x: T): USize => digestof (consume tag x)\n"
    "primitive GoodRecoverOpen\n"
    "  fun lift_val[T: Any #any](mk: {(): T ref} val): T val =>\n"
    "    recover val mk() end\n"
    "  fun lift_non_tuple[T: Box[U8] #any](mk: {(): T ref} val): T iso^ =>\n"
    "    recover iso mk() end\n"
    "primitive ArrowRecoverOk\n"
    "  fun f_iso[T](h: Holder[T] iso): iso->T =>\n"
    "    recover (consume h).get_iso() end\n"
    "  fun f_trn[T](h: Holder[T] iso): trn->T =>\n"
    "    recover let t: Holder[T] trn = consume h; (consume t).get_trn() end\n"
    "  fun f_box[T](h: Holder[T] iso): box->T =>\n"
    "    recover let b: Holder[T] box = consume h; b.get_box() end\n"
    "  fun f_iso_bang[T](h: Holder[T] iso) =>\n"
    "    let r = recover\n"
    "      let i: Holder[T] iso = consume h\n"
    "      let v = (consume i).get_iso()\n"
    "      v\n"
    "    end\n"
    "primitive BareNarrowOk\n"
    "  fun f[T: Any #any](x: T ref): T ref =>\n"
    "    let z_ref = iftype T <: Fn then\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end\n"
    "    z_ref\n";

  TearDown();
  SetUp();
  DO(test_compile(recover_and_bare_ok, "verify"));
  ast_t* z_ref = type_of("z_ref");
  ASSERT_NE((void*)NULL, z_ref);
  EXPECT_EQ(TK_TYPEPARAMREF, ast_id(z_ref));
  EXPECT_EQ(TK_REF, type_cap(z_ref));

  // Applying `val` through a parameterized alias to an ephemeral type produces
  // a non-ephemeral type that is valid as a type parameter constraint, while
  // `val^` through a parameterized alias keeps its written ephemeral modifier
  // and is rejected as a constraint.
  const char* bare_hat_toval_verify =
    "type IsoHat is String iso^\n"
    "type ToVal[X: Any #any*] is X val\n"
    "class C[A: ToVal[IsoHat]]\n";

  TearDown();
  SetUp();
  DO(test_compile(bare_hat_toval_verify, "verify"));

  const char* bare_hat_param_bad =
    "type ToValHat[X] is X val^\n"
    "class BadToValHat[A: ToValHat[String]]\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(bare_hat_param_bad,
    "can't use an ephemeral (^) type in a type parameter constraint");

  // A generic call can widen `[T: Any #send]` to `T tag` (which excludes bare
  // types), but cannot widen `[T: #send]` to `T tag` because `#send` allows
  // bare types.
  const char* widen_send_ok =
    "primitive WidenOk\n"
    "  fun id_tag[A: Any tag](a: A): A => a\n"
    "  fun f[T: Any #send](x: T) => id_tag(consume x)\n"
    "actor GoodActor[T: Any ref]\n"
    "  be b(x: T iso, y: T val, z: T tag) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(widen_send_ok, "verify"));

  const char* widen_send_bad =
    "primitive WidenBad\n"
    "  fun id_tag[A: Any tag](a: A): A => a\n"
    "  fun f[T: #send](x: T) => id_tag(consume x)\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(widen_send_bad,
    "type argument is outside its constraint");

  // `[T: Pointer[None] #send]` allows no bare type, so `T` widens to `T tag`.
  const char* widen_ptr_send_ok =
    "primitive WidenPtrOk\n"
    "  fun id_tag[A: Pointer[None] tag](a: A): A => a\n"
    "  fun f[T: Pointer[None] #send](x: T) => id_tag(consume x)\n";

  TearDown();
  SetUp();
  DO(test_compile(widen_ptr_send_ok, "verify"));

  // Direct explicit-capability soundness and constraint-enforcement negatives:
  // 1) constraint `U: T val` violated by wrong cap or unrelated class,
  // 2) non-sendable `T ref`/`T box`/`T trn` on behaviour,
  // 3) `fun ref` called on `T box`/`T val`,
  // 4) aliasing `T trn` into `T trn`,
  // 5) recovering tuple-admitting `T ref`/`T trn^` to `iso`/`trn`/bare,
  // 6) `match` and `as` captures violating capabilities.
  const char* neg_decls =
    "class A\n"
    "  fun ref mutate() => None\n"
    "class B\n"
    "class NeedVal[T: Any #any, U: T val]\n";

  const struct { const char* src; const char* err; } neg_soundness[] = {
    {"primitive P\n  fun f(x: NeedVal[A iso, A ref]) => None\n",
      "type argument is outside its constraint"},
    {"primitive P\n  fun f(x: NeedVal[A iso, B val]) => None\n",
      "type argument is outside its constraint"},
    {"actor BadActor[T: Any iso]\n  be b(x: T ref) => None\n",
      "this parameter must be sendable"},
    {"actor BadActor[T: Any iso]\n  be b(x: T box) => None\n",
      "this parameter must be sendable"},
    {"actor BadActor[T: Any iso]\n  be b(x: T trn) => None\n",
      "this parameter must be sendable"},
    {"primitive P\n  fun f[T: A ref](x: T box) => x.mutate()\n",
      "receiver type is not a subtype of target type"},
    {"primitive P\n  fun f[T: A ref](x: T val) => x.mutate()\n",
      "receiver type is not a subtype of target type"},
    {"primitive P\n  fun f[T: A #any](x: T trn) => let y: T trn = x\n",
      "right side must be a subtype of left side"},
    {"primitive P\n"
      "  fun f[T: Any #any](mk: {(): T ref} val): T iso^ =>\n"
      "    recover iso mk() end\n",
      "can't recover to this capability"},
    {"primitive P\n"
      "  fun f[T: Any #any](mk: {(): T ref} val): T trn^ =>\n"
      "    recover trn mk() end\n",
      "can't recover to this capability"},
    {"primitive P\n"
      "  fun f[T: Any #any](mk: {(): T trn^} val): T iso^ =>\n"
      "    recover iso mk() end\n",
      "can't recover to this capability"},
    {"primitive P\n"
      "  fun f[T: Any #any](mk: {(): T ref} val) =>\n"
      "    recover mk() end\n",
      "can't recover to this capability"},
    {"primitive P\n"
      "  fun f[T: Any #any](mk: {(): T ref} val) =>\n"
      "    recover iso (mk(), U8(1)) end\n",
      "can't recover to this capability"},
    {"primitive P\n"
      "  fun f[T: Any #any](x: Any val) =>\n"
      "    match x | let _: T ref => None else None end\n",
      "this capture violates capabilities"},
    {"primitive P\n"
      "  fun f[T: Any #any](x: Any val) ? =>\n"
      "    x as T ref\n",
      "this capture violates capabilities"},
  };

  for(const auto& c : neg_soundness)
  {
    std::string src = std::string(neg_decls) + c.src;
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.err);
  }

  // Self-passing a type parameter with an explicit capability or modifier
  // (`Sneak[A ref]`, `SneakIso[A!]`) must still check the type parameter's
  // constraint rather than short-circuiting as a self-reference.
  const char* sneak_bad[] = {
    "class Cell\n"
    "class Sneak[A: Cell val]\n"
    "  fun bad(a: A): Sneak[A ref] => Sneak[A ref]\n",
    "class Cell\n"
    "class SneakIso[A: Cell iso]\n"
    "  fun bad(a: A): SneakIso[A!] => SneakIso[A!]\n",
  };

  for(const char* bad : sneak_bad)
  {
    SCOPED_TRACE(bad);
    TearDown();
    SetUp();
    DO(test_error(bad, "verify"));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    ASSERT_NE((void*)NULL, strstr(e->msg,
      "type argument is outside its constraint")) << e->msg;
  }

  // Written ephemeral (`^`) on a bare-type alias (`Fn val^`, `Fn tag^`) is
  // rejected when used as a type parameter constraint.
  const char* bare_eph_con_bad[] = {
    "type Fn is @{(U8): U8}\n"
    "type FnValHat is Fn val^\n"
    "class BadFnHat[A: FnValHat]\n",
    "type Fn is @{(U8): U8}\n"
    "type FnTagHat is Fn tag^\n"
    "class BadFnTagHat[A: FnTagHat]\n",
  };

  for(const char* bad : bare_eph_con_bad)
  {
    SCOPED_TRACE(bad);
    TearDown();
    SetUp();
    TEST_ERRORS_1(bad,
      "can't use an ephemeral (^) type in a type parameter constraint");
  }

  // Explicit capabilities on viewpoint arrows inside a type alias (including
  // nested viewpoint chains) are checked for bare-type capability violations
  // on both concrete bare types and bare-admitting type parameters, while
  // allowing non-bare concrete instantiations.
  const char* left_arrow_decls =
    "type Fn is @{(U8): U8}\n"
    "type LeftArr[X] is box->(box->(X ref->String val))\n"
    "type RightArr[X] is box->(box->(val->X ref))\n";

  {
    std::string ok = std::string(left_arrow_decls) +
      "primitive Ok\n"
      "  fun f(x: LeftArr[String], y: RightArr[String]) => None\n"
      "class OkPointer[T: Pointer[None] #read]\n"
      "  fun f(x: LeftArr[T]) => None\n";
    TearDown();
    SetUp();
    DO(test_compile(ok.c_str(), "verify"));

    std::string bad_tp = std::string(left_arrow_decls) +
      "class BadTP[T]\n"
      "  fun f(x: RightArr[T]) => None\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(bad_tp.c_str(),
      "allows bare types; only 'val' is allowed here");

    std::string bad_fn = std::string(left_arrow_decls) +
      "primitive BadFn\n  fun f(x: RightArr[Fn]) => None\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(bad_fn.c_str(),
      "bare types always have 'val' capability");
  }

  // Permuting recursive type aliases with many reachable argument permutations
  // compile in bounded time, and numeric literals resolve cleanly against a
  // union containing a non-'val' explicit capability (`(A ref | U8)` -> `U8`)
  // or a compatible explicit capability (`A box`), while rejecting `A ref`.
  const char* perm_and_lit_ok =
    "class Wrap[X]\n"
    "type Perm[A, B, C, D, E] is\n"
    "  (A val | Wrap[Perm[B, C, D, E, A]] | Wrap[Perm[B, A, C, D, E]])\n"
    "primitive PermAndLit\n"
    "  fun perm(x: Perm[String, U8, I8, U16, I16]) => None\n"
    "  fun lit_union[A: (Real[A] val & Number)]() =>\n"
    "    let lit_u: (A ref | U8) = 0\n"
    "    let lit_box: A box = 0\n";

  TearDown();
  SetUp();
  DO(test_compile(perm_and_lit_ok, "verify"));
  ast_t* lit_u_t = type_of("lit_u");
  ASSERT_NE((void*)NULL, lit_u_t);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(lit_u_t));
  ast_t* lit_fn = lookup_member("PermAndLit", "lit_union");
  ASSERT_NE((void*)NULL, lit_fn);
  ast_t* lit_assign = ast_child(ast_childidx(lit_fn, 7));
  ASSERT_NE((void*)NULL, lit_assign);
  ast_t* lit_rhs_t = ast_type(ast_childidx(lit_assign, 1));
  ASSERT_NE((void*)NULL, lit_rhs_t);
  EXPECT_EQ(TK_NOMINAL, ast_id(lit_rhs_t));
  EXPECT_STREQ("U8", ast_name(ast_childidx(lit_rhs_t, 1)));

  const char* lit_ref_bad =
    "primitive BadLit\n"
    "  fun f[A: (Real[A] val & Number)]() =>\n"
    "    let x: A ref = 0\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(lit_ref_bad,
    "could not infer literal type, no valid types found");

  // Pre-flatten printing of an explicit-capability type parameter reference
  // includes the written capability (`T val`).
  const char* pre_flatten_print =
    "class C[T]\n"
    "  fun f(x: T val) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(pre_flatten_print, "name"));
  ast_t* pf_f = lookup_member("C", "f");
  ASSERT_NE((void*)NULL, pf_f);
  ast_t* pf_p0 = ast_childidx(ast_childidx(ast_childidx(pf_f, 3), 0), 1);
  ASSERT_NE((void*)NULL, pf_p0);
  EXPECT_STREQ("T val", ast_print_type(pf_p0, opt.strtab));

  // A diamond of intersecting type parameter constraints ending in a mutual
  // cycle still allows bare types and rejects `T0 ref` in bounded time.
  std::string bare_diamond = "class BareDiamond[T0: (T1 & V1)";
  for(int i = 1; i <= 16; i++)
  {
    std::string next_t = (i == 16) ? "C0" : ("T" + std::to_string(i + 1));
    std::string next_v = (i == 16) ? "C1" : ("V" + std::to_string(i + 1));
    bare_diamond += ", T" + std::to_string(i) + ": (" + next_t + " & " +
      next_v + ")";
    bare_diamond += ", V" + std::to_string(i) + ": (" + next_t + " & " +
      next_v + ")";
  }
  bare_diamond += ", C0: C1, C1: C0]\n  fun f(x: T0 ref) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(bare_diamond.c_str(),
    "allows bare types; only 'val' is allowed here");

  // In a type parameter constraint, `U: T #read` reports the capability-set
  // error suggesting `(T & #read)`. In a value type, `x: T #read` is rejected
  // because capability sets can only appear in type parameter constraints.
  const char* con_pos_capset =
    "class B[T: Any #any, U: T #read]\n";

  TearDown();
  SetUp();
  DO(test_error(con_pos_capset, "flatten"));
  EXPECT_EQ((size_t)1, errors_get_count(opt.check.errors));
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, err);
  ASSERT_NE((void*)NULL, strstr(err->msg,
    "can't apply a capability set to type parameter 'T'"));
  ASSERT_NE((void*)NULL, err->frame);
  ASSERT_NE((void*)NULL, strstr(err->frame->msg, "to intersect it with"));

  const char* val_pos_capset =
    "class B[T: Any #any]\n"
    "  fun f(x: T #read) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(val_pos_capset,
    "a capability set can only appear in a type parameter's constraint");
}

TEST_F(CapSeriesTest, ExplicitCapAliasesAndLambdaChecks)
{
  // Ephemeral singleton constraint (`C iso^`, `C trn^`): `T tag` is not a
  // subtype of `T iso`, `T iso` is not a subtype of `T` (`iso^`), and `T box`
  // is not a subtype of `T trn`.
  const char* eph_singleton_bad[] = {
    "class C\n"
    "  var n: U32 = 0\n"
    "trait Base[P: Any #any*]\n"
    "  fun box take_iso[T: P](x: T iso): T iso^ => consume x\n"
    "interface TakesTag[P: Any #any*]\n"
    "  fun box take_iso[T: P](x: T tag): T iso^\n"
    "class Sub is Base[C iso^]\n"
    "primitive Exploit\n"
    "  fun bad(s: Sub): TakesTag[C iso^] => s\n",

    "class C\n"
    "class Box[X: Any #any*]\n"
    "trait Base[P: Any #any*]\n"
    "  fun box take[T: P](b: Box[T]): Box[T] => b\n"
    "interface TakesIso[P: Any #any*]\n"
    "  fun box take[T: P](b: Box[T iso]): Box[T]\n"
    "class Sub is Base[C iso^]\n"
    "primitive Exploit\n"
    "  fun bad(s: Sub): TakesIso[C iso^] => s\n",

    "class C\n"
    "trait Base[P: Any #any*]\n"
    "  fun box take_trn[T: P](x: T trn): T trn^ => consume x\n"
    "interface TakesBox[P: Any #any*]\n"
    "  fun box take_trn[T: P](x: T box): T trn^\n"
    "class Sub is Base[C trn^]\n"
    "primitive Exploit\n"
    "  fun bad(s: Sub): TakesBox[C trn^] => s\n",
  };

  for(const char* bad : eph_singleton_bad)
  {
    SCOPED_TRACE(bad);
    TearDown();
    SetUp();
    TEST_ERRORS_1(bad, "function body isn't the result type");
  }

  // `(P1 | P2)` allows only `iso`, whatever the pointers point to, so `T iso`
  // canonicalizes to `T`.
  const char* ptr_alias_multi_ok =
    "type Ptr[A] is Pointer[A] iso\n"
    "class C[P1: Ptr[U32], P2: Ptr[None], T: (P1 | P2)]\n"
    "  fun f(x: T iso) => None\n"
    "class D[P1: Ptr[None], P2: Ptr[U32], T: ((P1 & Any iso) | P2)]\n"
    "  fun f(x: T iso) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(ptr_alias_multi_ok, "verify"));
  ast_t* ptr_m_f = lookup_member("C", "f");
  ASSERT_NE((void*)NULL, ptr_m_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(ptr_m_f, 3), 0), 1)));
  ast_t* ptr_d_f = lookup_member("D", "f");
  ASSERT_NE((void*)NULL, ptr_d_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(ptr_d_f, 3), 0), 1)));

  // Unfolded alias-parameterized lambda interfaces (`FnRef[X]`) leaving a
  // narrowed `iftype` branch into an unconstrained outer type parameter are
  // rejected by the bare-type capability check.
  const char* unfolded_lam_escape_bad =
    "type FnRef[X] is {(X ref)}\n"
    "class Outer[X]\n"
    "  fun f() =>\n"
    "    let r = iftype X <: Any #any then\n"
    "      let g: (FnRef[X] | None) = None\n"
    "      consume g\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(unfolded_lam_escape_bad,
    "allows bare types; only 'val' is allowed here");

  // Arrows inside lambda types in type alias bodies (`{(): (val->X ref)}`) are
  // checked before reduction: accepted for `String`, rejected for bare `Fn`
  // and unconstrained `T`.
  const char* lam_arrow_decls =
    "type Fn is @{(U8): U8}\n"
    "type LamArr[X] is {(): (val->X ref)}\n";

  {
    std::string ok = std::string(lam_arrow_decls) +
      "primitive Ok\n  fun f(g: LamArr[String]): String val => g()\n";
    TearDown();
    SetUp();
    DO(test_compile(ok.c_str(), "verify"));

    std::string bad_fn = std::string(lam_arrow_decls) +
      "primitive BadFn\n  fun f(g: LamArr[Fn]) => None\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(bad_fn.c_str(), "bare types always have 'val' capability");

    std::string bad_tp = std::string(lam_arrow_decls) +
      "class BadTP[T]\n  fun f(g: LamArr[T]) => None\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(bad_tp.c_str(),
      "allows bare types; only 'val' is allowed here");
  }

  // Harmless alias padding (`D0..D11`) before a bare-type violation in a union
  // does not exhaust the walk budget and still rejects both `BadBare[Fn]` and
  // `BadDeferred[T]`.
  std::string pad_decls =
    "type Fn is @{(U8): U8}\n"
    "type D0[X] is (X, U8)\n";
  for(int i = 1; i <= 11; i++)
  {
    pad_decls += "type D" + std::to_string(i) + "[X] is (D" +
      std::to_string(i - 1) + "[(X, U8)] | D" + std::to_string(i - 1) +
      "[(X, U16)])\n";
  }

  {
    std::string pad_bare = pad_decls +
      "type BadBare[X] is (D11[U8] | X iso)\n"
      "primitive P\n  fun f(x: BadBare[Fn]) => None\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(pad_bare.c_str(), "bare types always have 'val' capability");

    std::string pad_def = pad_decls +
      "type BadDeferred[X] is (D11[U8] | X ref)\n"
      "class B[T]\n  fun f(x: BadDeferred[T]) => None\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(pad_def.c_str(),
      "allows bare types; only 'val' is allowed here");
  }

  // The type argument of a pointer doesn't change which capabilities the
  // constraint allows.
  const char* ptr_union_ok =
    "type A is Any\n"
    "class C1[T: Pointer[(None | U32)] ref]\n"
    "  fun f(x: T ref) => None\n"
    "class C2[U: A, T: Pointer[(A | U)] ref]\n"
    "  fun f(x: T ref) => None\n"
    "class C3[U: Any, T: Pointer[(U | None)] iso]\n"
    "  fun f(x: T ref) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(ptr_union_ok, "verify"));
  ast_t* c1_f = lookup_member("C1", "f");
  ASSERT_NE((void*)NULL, c1_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(c1_f, 3), 0), 1)));
  ast_t* c2_f = lookup_member("C2", "f");
  ASSERT_NE((void*)NULL, c2_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(c2_f, 3), 0), 1)));

  // Arrows inside type arguments of an arrow-free alias (`Id[(val->X ref)]`),
  // parameter-swapping recursive lambda-interface aliases (`BadBare`, `BadSet`,
  // `BadConcrete`), and forbidden ephemeral constraints inside object literals
  // and lambdas are all rejected.
  const struct { const char* src; const char* err; }
    arrow_lambda_and_ephem_bad[] = {
    {"type Id[Y] is Y\n"
      "type Drop[X] is Id[(val->X ref)]\n"
      "class C[T]\n  fun f(x: Drop[T]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"type Fn is @{(U8): U8}\n"
      "type Id[Y] is Y\n"
      "type Drop[X] is Id[(val->X ref)]\n"
      "primitive P\n  fun f(x: Drop[Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"type BadBare[T, U] is {(BadBare[U, T], T ref)}\n"
      "class C[A: Any #any, B]\n  fun f(x: BadBare[A, B]) => None\n",
      "allows bare types; only 'val' is allowed here"},
    {"type BadSet[T, U] is {[M: T #read](BadSet[U, T])}\n"
      "class C[B: Any #any]\n  fun f(x: BadSet[U64, B]) => None\n",
      "can't apply a capability set to type parameter 'B'"},
    {"type Fn is @{(U8): U8}\n"
      "type BadConc[T, U] is {(BadConc[U, T], T ref)}\n"
      "class C\n  fun f(x: BadConc[String, Fn]) => None\n",
      "bare types always have 'val' capability"},
    {"type EphemTP[T] is T val^\n"
      "class Outer[X]\n  fun make() =>\n"
      "    let o = object\n      fun bad[U: EphemTP[X]]() => None\n    end\n",
      "can't use an ephemeral (^) type in a type parameter constraint"},
    {"type EphemVal[T] is T^\n"
      "class Outer\n  fun make() =>\n"
      "    let l = {() =>\n      object\n"
      "        fun bad[U: EphemVal[String val]]() => None\n      end}\n",
      "can't use an ephemeral (^) type in a type parameter constraint"},
    {"type Fn is @{(U8): U8}\n"
      "type EphemBare is Fn val^\n"
      "class Outer\n  fun make() =>\n"
      "    let o = object\n      fun bad[U: EphemBare]() => None\n    end\n",
      "can't use an ephemeral (^) type in a type parameter constraint"},
    {"type AliasDef[A: Any #any, B = A val^] is B\n"
      "class Outer[Y: Any #any]\n  fun make() =>\n"
      "    let o = object\n      fun bad[U: AliasDef[Y]]() => None\n    end\n",
      "can't use an ephemeral (^) type in a type parameter constraint"},
  };

  for(const auto& c : arrow_lambda_and_ephem_bad)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, c.err);
  }

  // Generic lambda inference preserves concrete explicit capabilities (`T val`,
  // `T ref`, `T iso^`) on method type parameters, declines view-ending
  // parameters, and `iftype P <: Pointer[None] val` on `P: Pointer[None] iso`
  // is never true.
  const char* lambda_infer_and_ptr_iftype_ok =
    "interface GenFn\n"
    "  fun apply[T: Any #any](x: T val): T val\n"
    "interface GenRef\n"
    "  fun apply[T: Any #any](x: T ref): T ref\n"
    "interface GenIso\n"
    "  fun apply[T: Any #any](x: T iso): T iso^\n"
    "trait PtrIf[P: Pointer[None] #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype P <: Pointer[None] val => 1\n"
    "class PtrIfSub[P: Pointer[None] iso] is PtrIf[P]\n"
    "primitive UseGenFn\n"
    "  fun make_val(): GenFn => {[T: Any #any](x) => x }\n"
    "  fun make_ref(): GenRef => {[T: Any #any](x) => x }\n"
    "  fun make_iso(): GenIso => {[T: Any #any](x) => consume x }\n";

  TearDown();
  SetUp();
  DO(test_compile(lambda_infer_and_ptr_iftype_ok, "verify"));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("PtrIfSub"), stringtab(opt.strtab, "f"))));

  const char* lambda_infer_view_bad =
    "type DoubleAlias[Y: Any #any*] is Y!\n"
    "interface GenView\n"
    "  fun apply[T: Any #any*](x: box->DoubleAlias[T]!): None\n"
    "primitive UseGenView\n"
    "  fun make(): GenView => {[T: Any #any*](x) => None }\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(lambda_infer_view_bad,
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(CapSeriesTest, ExplicitCapComplexityAndDagBounds)
{
  // Too many different uses of one alias in one type are a complexity error.
  // Each of the 17 type parameters of `Last` can be a tuple or not, so there
  // are 2^17 kinds of uses of it. Two of the aliases and both uses of C0 have
  // too many, each at its own place. The last parameter has another error.
  std::string params;

  for(int i = 0; i < 17; i++)
    params += (i == 0 ? "X" : ", X") + std::to_string(i);

  std::string over_limit_src =
    "type ToVal[X] is X val\nclass Wrap[X]\ntype Last[" + params +
    "] is Wrap[X1]\n";

  for(int i = 16; i >= 0; i--)
  {
    std::string plain, tuple;

    for(int j = 0; j < 17; j++)
    {
      std::string x = "X" + std::to_string(j);
      plain += (j == 0 ? "" : ", ") + x;
      tuple += (j == 0 ? "" : ", ") + ((i == j) ? "(U8, U8)" : x);
    }

    std::string next = (i == 16) ? "Last" : "C" + std::to_string(i + 1);
    over_limit_src += "type C" + std::to_string(i) + "[" + params + "] is (" +
      next + "[" + plain + "] | Wrap[" + next + "[" + tuple + "]])\n";
  }

  over_limit_src += "primitive P\n  fun f(x: C0[U8";

  for(int i = 1; i < 17; i++)
    over_limit_src += ", U8";

  over_limit_src += "], y: C0[None";

  for(int i = 1; i < 17; i++)
    over_limit_src += ", U8";

  over_limit_src += "], z: ToVal[(U8, U8)]) => None\n";

  TearDown();
  SetUp();
  const char* too_complex = "type alias expansion is too complex to check";
  const char* over_limit_errs[] = {too_complex, too_complex, too_complex,
    too_complex, "can't apply a capability to a tuple", NULL};
  DO(test_expected_errors(over_limit_src.c_str(), "flatten", over_limit_errs));

  // The search for a type parameter that allows bare types has its own limit.
  std::string over_walk_src =
    "class Wrap[X]\n"
    "class Wrap1[X]\n"
    "class Wrap2[X]\n"
    "type C0[X] is (X val | Wrap[X])\n";

  for(int i = 1; i <= 15; i++)
  {
    std::string below = "C" + std::to_string(i - 1);
    over_walk_src += "type C" + std::to_string(i) + "[X] is (" + below +
      "[Wrap1[X]] | " + below + "[Wrap2[X]])\n";
  }

  over_walk_src += "primitive P\n  fun f(x: C15[U8]) => None\n";

  TearDown();
  SetUp();
  DO(test_error(over_walk_src.c_str(), "expr"));
  ASSERT_NE((void*)NULL, strstr(errors_get_first(opt.check.errors)->msg,
    "this type is too complex to check"));

  // A lambda type is checked with the aliases in it, and reports this once.
  over_walk_src += "  fun g[A](x: {(C15[A])} val) => None\n";
  TearDown();
  SetUp();
  DO(test_error(over_walk_src.c_str(), "expr"));
  EXPECT_EQ((size_t)2, errors_get_count(opt.check.errors));

  // Bounded-time complexity regressions:
  // 1) Depth-22 intersection alias DAG and arrow alias DAG.
  // 2) Depth-22 type-parameter diamond inside `Pointer[P22]` and above a
  //    mutual type-parameter cycle (`C22: C21, C21: C22`).
  // 3) Depth-22 diamond of unconstrained type-parameter intersections (plus a
  //    mutual cycle and an alternating alias DAG) under `recover iso`.
  // 4) Alternating alias DAG under a pending capability set
  //    (`UseCapDag[DU22[DagLeaf]]`), and modified tuple alias DAG (`MT22`).
  std::string dag_ok = "type DI0 is (Any ref & DagRef ref)\n";
  for(int i = 1; i <= 22; i++)
  {
    dag_ok += "type DI" + std::to_string(i) + " is (DI" +
      std::to_string(i - 1) + " & DI" + std::to_string(i - 1) + ")\n";
  }
  dag_ok += "trait DagRef\nclass IsectDag[T: DI22]\n";

  dag_ok += "class DagOrigin\n"
    "type DA0[V: DagOrigin #read] is (V->Any ref)\n";
  for(int i = 1; i <= 22; i++)
  {
    dag_ok += "type DA" + std::to_string(i) + "[V: DagOrigin #read] is (DA" +
      std::to_string(i - 1) + "[V] & DA" + std::to_string(i - 1) + "[V])\n";
  }
  dag_ok += "class ArrowDag[V: DagOrigin #read]\n"
    "  fun f(x: DA22[V]) => None\n";

  dag_ok += "class PtrDag[P0: U8";
  for(int i = 1; i <= 22; i++)
  {
    dag_ok += ", P" + std::to_string(i) + ": (P" + std::to_string(i - 1) +
      " | P" + std::to_string(i - 1) + ")";
  }
  dag_ok += ", P: Pointer[P22] #any]\n  fun f(x: P ref) => None\n";

  dag_ok += "class PtrCycDag[C22: C21, C21: C22";
  for(int i = 20; i >= 0; i--)
  {
    dag_ok += ", C" + std::to_string(i) + ": (C" + std::to_string(i + 1) +
      " & C" + std::to_string(i + 1) + ")";
  }
  dag_ok += ", Q: Pointer[C0] #any]\n  fun f(x: Q val) => None\n";

  dag_ok += "trait DagLeaf\n"
    "type LeafWrap[X] is (X | DagLeaf)\n"
    "type DU0[X] is (LeafWrap[X] | DagLeaf)\n";
  for(int i = 1; i <= 22; i++)
  {
    if((i % 2) == 1)
      dag_ok += "type DU" + std::to_string(i) + "[X] is (DU" +
        std::to_string(i - 1) + "[X] & DU" + std::to_string(i - 1) + "[X])\n";
    else
      dag_ok += "type DU" + std::to_string(i) + "[X] is (DU" +
        std::to_string(i - 1) + "[X] | DU" + std::to_string(i - 1) + "[X])\n";
  }
  dag_ok += "type UseCapDag[T] is {[M: T #read]()}\n"
    "class PendingCapDag\n  fun f(x: UseCapDag[DU22[DagLeaf]]) => None\n";

  dag_ok += "type MT0 is (String iso^, String iso^)\n";
  for(int i = 1; i <= 22; i++)
  {
    dag_ok += "type MT" + std::to_string(i) + " is (MT" +
      std::to_string(i - 1) + "!, MT" + std::to_string(i - 1) + "!)\n";
  }
  dag_ok += "trait ModTupTrait[X: Any #any*]\n"
    "  fun f[U: X!](u: U tag) => None\n"
    "class ModTupDag is ModTupTrait[MT22]\n";

  TearDown();
  SetUp();
  DO(test_compile(dag_ok.c_str(), "verify"));

  // An alternating alias DAG with an arrow under a capability set is rejected
  // in bounded time.
  std::string arrow_cap_dag =
    "class DagOrigin\n"
    "trait DagLeaf\n"
    "type LeafArr[X] is (X->DagLeaf)\n"
    "type DA0[X] is (LeafArr[X] | DagLeaf)\n";
  for(int i = 1; i <= 22; i++)
  {
    if((i % 2) == 1)
      arrow_cap_dag += "type DA" + std::to_string(i) + "[X] is (DA" +
        std::to_string(i - 1) + "[X] & DA" + std::to_string(i - 1) + "[X])\n";
    else
      arrow_cap_dag += "type DA" + std::to_string(i) + "[X] is (DA" +
        std::to_string(i - 1) + "[X] | DA" + std::to_string(i - 1) + "[X])\n";
  }
  arrow_cap_dag += "type UseCapDag[T] is {[M: T #read]()}\n"
    "class PendingArrowDag\n"
    "  fun f(x: UseCapDag[DA22[DagOrigin]]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(arrow_cap_dag.c_str(),
    "constraint contains an arrow type");

  std::string tup_dag_bad = "primitive TupDag\n  fun f[T0: Any ref";
  for(int i = 1; i <= 22; i++)
  {
    tup_dag_bad += ", T" + std::to_string(i) + ": (T" +
      std::to_string(i - 1) + " & T" + std::to_string(i - 1) + ")";
  }
  tup_dag_bad += "](mk: {(): T22 ref} val): T22 iso^ =>\n"
    "    recover iso mk() end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(tup_dag_bad.c_str(), "can't recover to this capability");

  std::string tup_cyc_dag_bad =
    "primitive TupCycDag\n  fun f[C22: C21, C21: C22";
  for(int i = 20; i >= 1; i--)
  {
    tup_cyc_dag_bad += ", C" + std::to_string(i) + ": (C" +
      std::to_string(i + 1) + " & C" + std::to_string(i + 1) + ")";
  }
  tup_cyc_dag_bad += ", C0: (C1 & C1 & Any #any)](mk: {(): C0 ref} val)\n"
    "    : C0 iso^ =>\n"
    "    recover iso mk() end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(tup_cyc_dag_bad.c_str(), "can't recover to this capability");

  std::string tup_alias_dag_ok = "trait TADagLeaf\n"
    "type TA0 is TADagLeaf\n";
  for(int i = 1; i <= 22; i++)
  {
    if((i % 2) == 1)
      tup_alias_dag_ok += "type TA" + std::to_string(i) + " is (TA" +
        std::to_string(i - 1) + " & TA" + std::to_string(i - 1) + ")\n";
    else
      tup_alias_dag_ok += "type TA" + std::to_string(i) + " is (TA" +
        std::to_string(i - 1) + " | TA" + std::to_string(i - 1) + ")\n";
  }
  tup_alias_dag_ok += "primitive TupAliasDag\n"
    "  fun f[T: TA22](mk: {(): T ref} val): T iso^ =>\n"
    "    recover iso mk() end\n";

  TearDown();
  SetUp();
  DO(test_compile(tup_alias_dag_ok.c_str(), "verify"));

  // Applying a capability set to a deep tuple-alias DAG with a leaf arrow is
  // rejected in bounded time without exponential blowup, both at top level and
  // inside a union.
  std::string tup_dag_decls =
    "type TLeaf[A] is (val->A)\n"
    "type TD0[A] is (TLeaf[A], TLeaf[A])\n";
  for(int i = 1; i <= 24; i++)
  {
    tup_dag_decls += "type TD" + std::to_string(i) + "[A] is (TD" +
      std::to_string(i - 1) + "[A], TD" + std::to_string(i - 1) + "[A])\n";
  }
  tup_dag_decls += "type WrapTupDag[X] is {[M: X #read]()}\n";

  std::string tup_capset_dag = tup_dag_decls +
    "class TupCapDag\n  fun f(x: WrapTupDag[TD24[String ref]]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(tup_capset_dag.c_str(),
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints");

  std::string tup_union_capset_dag = tup_dag_decls +
    "class TupCapDag\n"
    "  fun f(x: WrapTupDag[(TD24[String ref] | None)]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(tup_union_capset_dag.c_str(),
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints");

  // Acyclic type-parameter union DAG tested by bare-value guard refutation
  // completes in bounded time and refutes the unreachable specialization.
  std::string bare_dag_ok =
    "trait BareDagBase[U]\n"
    "  fun f(): U8 iftype U <: Pointer[None] ref => 1\n"
    "  fun f(): U8 => 2\n"
    "class BareDag[A0: String ref, B0: Array[U8] ref";
  for(int i = 1; i <= 18; i++)
  {
    bare_dag_ok += ", A" + std::to_string(i) + ": (A" +
      std::to_string(i - 1) + " | B" + std::to_string(i - 1) + ")";
    bare_dag_ok += ", B" + std::to_string(i) + ": (A" +
      std::to_string(i - 1) + " | B" + std::to_string(i - 1) + ")";
  }
  bare_dag_ok += "] is BareDagBase[A18]\n";

  TearDown();
  SetUp();
  DO(test_compile(bare_dag_ok.c_str(), "verify"));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("BareDag"), stringtab(opt.strtab, "f"))));
}

TEST_F(CapSeriesTest, ExplicitCapBareGuardsGraphAndCapsetChecks)
{
  // No bare type is a pointer, so `U: Pointer[None] ref` never has the type
  // `Fn`, `#share` or `T val`, and `U: T val` never has the type
  // `Pointer[None] ref`. Each guard is refuted to a single `TK_FUN`, also
  // through aliases (`PtrStep[None]`) and a type argument that can be `None`
  // (`Pointer[A]` with `A: RecNone[None]`).
  const char* bare_iftype_ok =
    "type Fn is @{(U8): U8}\n"
    "type WrapPtr[A] is Pointer[A]\n"
    "type PtrStep[A] is WrapPtr[A]\n"
    "type RecNone[A] is (A | Array[RecNone[None]])\n"
    "trait OpenBareBase[U]\n"
    "  fun f(): U8 iftype U <: Pointer[None] ref => 1\n"
    "  fun f(): U8 => 2\n"
    "class OpenBareGuard[T, U: T val] is OpenBareBase[U]\n"
    "trait PtrLhsBase[U: Pointer[None] #any]\n"
    "  fun f(): U8 iftype U <: Fn => 1\n"
    "  fun f(): U8 => 2\n"
    "  fun g[S: #share](): U8 iftype U <: S => 1\n"
    "  fun g[S: #share](): U8 => 2\n"
    "  fun h[T](): U8 iftype U <: T val => 1\n"
    "  fun h[T](): U8 => 2\n"
    "  fun share_expr(): U8 => iftype U <: #share then 1 else 2 end\n"
    "trait OpenPtrBase[U]\n"
    "  fun f(): U8 iftype U <: Fn => 1\n"
    "  fun f(): U8 => 2\n"
    "class WrapPtrGuard[U: PtrStep[None] ref] is PtrLhsBase[U]\n"
    "class RecNonePtrGuard[A: RecNone[None], U: Pointer[A] ref]\n"
    "  is OpenPtrBase[U]\n"
    "class PtrLhsGuard[U: Pointer[None] ref] is PtrLhsBase[U]\n"
    "class PtrU8Guard[U: Pointer[U8] ref] is OpenPtrBase[U]\n"
    "primitive PtrSubCheck\n"
    "  fun check(ptr_ref: Pointer[None] ref, fn_val: Fn) => None\n"
    "primitive RealPtrOk\n"
    "  fun f[T: Real[T] val, P: Pointer[T]](x: P ref) => None\n"
    "  fun g[T: Eqable[T] val, P: Pointer[T]](x: P ref) => None\n";

  DO(test_compile(bare_iftype_ok, "verify"));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("OpenBareGuard"), stringtab(opt.strtab, "f"))));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("WrapPtrGuard"), stringtab(opt.strtab, "f"))));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("RecNonePtrGuard"),
      stringtab(opt.strtab, "f"))));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("PtrLhsGuard"), stringtab(opt.strtab, "f"))));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("PtrLhsGuard"), stringtab(opt.strtab, "g"))));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("PtrLhsGuard"), stringtab(opt.strtab, "h"))));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("PtrU8Guard"), stringtab(opt.strtab, "f"))));
  EXPECT_FALSE(is_subtype(type_of("ptr_ref"), type_of("fn_val"), NULL, &opt));
  EXPECT_FALSE(is_subtype(type_of("fn_val"), type_of("ptr_ref"), NULL, &opt));

  // A viewpoint in a type argument of an alias (such as `Id[val->String ref]`)
  // is still a viewpoint when a lambda constraint applies `#read` to it, also
  // if it reduces to a type without one.
  const char* id_arrow_capset_bad =
    "type Id[X] is X\n"
    "type ValStr is Id[val->String ref]\n"
    "type Lam[X] is {[Y: X #read]()}\n"
    "primitive UseValStr\n"
    "  fun call_it(l: Lam[ValStr]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(id_arrow_capset_bad,
    "constraint contains an arrow type");

  // A three-way capset intersection (`{iso, tag} & {tag, val} & {iso, val}`)
  // has no common capability, so `E ref` canonicalizes to `E`.
  const char* three_way_capset_ok =
    "trait Base3[X, Y, Z]\n"
    "  fun f[D: ((X & Y & Z) | String ref | U8 tag), E: (D! & String #any)]"
    "(x: E ref) => None\n"
    "class Sub3 is Base3[(String iso | String tag),\n"
    "  (String tag | String val), (String iso | String val)]\n";

  TearDown();
  SetUp();
  DO(test_compile(three_way_capset_ok, "verify"));
  ast_t* sub3_f = lookup_member("Sub3", "f");
  ASSERT_NE((void*)NULL, sub3_f);
  ast_t* sub3_e = ast_childidx(ast_childidx(sub3_f, 2), 1);
  ASSERT_NE((void*)NULL, sub3_e);
  capset_status_t status;
  EXPECT_EQ(CAPSET_REF, guard_constraint_exact_capset(sub3_e, &opt, false,
    &status));

  // Arrows in generic lambda method type-parameter constraints and defaults
  // inside a `type` alias are validated at instantiation sites.
  const char* lam_tp_arrow_decls =
    "type Fn is @{(U8): U8}\n"
    "type LamConArr[X] is {[A: Array[val->X ref]](A)}\n"
    "type LamDefArr[X] is {[A = val->X ref](A)}\n";

  {
    std::string ok = std::string(lam_tp_arrow_decls) +
      "primitive Ok\n"
      "  fun f(a: LamConArr[String], b: LamDefArr[String]) => None\n";
    TearDown();
    SetUp();
    DO(test_compile(ok.c_str(), "verify"));

    const char* bad_cases[][2] = {
      {"primitive BadConFn\n  fun f(g: LamConArr[Fn]) => None\n",
        "bare types always have 'val' capability"},
      {"primitive BadDefFn\n  fun f(g: LamDefArr[Fn]) => None\n",
        "bare types always have 'val' capability"},
      {"class BadConTP[T]\n  fun f(g: LamConArr[T]) => None\n",
        "allows bare types; only 'val' is allowed here"},
      {"class BadDefTP[T]\n  fun f(g: LamDefArr[T]) => None\n",
        "allows bare types; only 'val' is allowed here"},
    };

    for(const auto& bc : bad_cases)
    {
      std::string src = std::string(lam_tp_arrow_decls) + bc[0];
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), bc[1]);
    }
  }

  // Capability sets applied to concrete bare type aliases (directly and via
  // pending alias-lambda capability sets) normalize to non-ephemeral `val`.
  const char* bare_capset_ok =
    "type Fn is @{(U8): U8}\n"
    "class BareReadCon[T: Fn #read]\n"
    "  fun f(x: T): U8 => x(1)\n"
    "class BareSendBangCon[T: Fn #send!]\n"
    "  fun f(x: T): U8 => x(2)\n"
    "class BareAnyStarCon[T: Fn #any*]\n"
    "  fun f(x: T): U8 => x(3)\n";

  TearDown();
  SetUp();
  DO(test_compile(bare_capset_ok, "verify"));
  const char* bare_con_classes[] = {
    "BareReadCon", "BareSendBangCon", "BareAnyStarCon"
  };

  for(const char* cls : bare_con_classes)
  {
    SCOPED_TRACE(cls);
    ast_t* tp = ast_child(ast_childidx(lookup_type(cls), 1));
    ast_t* unfolded = typealias_unfold(ast_childidx(tp, 1));
    ASSERT_NE((void*)NULL, unfolded);
    EXPECT_EQ(TK_VAL, type_cap(unfolded));
    EXPECT_EQ(TK_NONE, type_eph(unfolded));
    ast_free_unattached(unfolded);
  }

  // Capability sets inside generic lambda constraints normalize a bare type
  // alias argument to non-ephemeral `val` during flatten (before verify
  // rejects bare type arguments).
  const char* bare_pending_capset_flatten =
    "type Fn is @{(U8): U8}\n"
    "type MakeRead[X] is {[T: X #read](T)}\n"
    "type MakeSendBang[X] is {[T: X #send!](T)}\n"
    "type MakeAnyStar[X] is {[T: X #any*](T)}\n"
    "primitive UseBarePending\n"
    "  fun f(a: MakeRead[Fn], b: MakeSendBang[Fn], c: MakeAnyStar[Fn]) =>\n"
    "    None\n";

  TearDown();
  SetUp();
  DO(test_compile(bare_pending_capset_flatten, "flatten"));
  for(const char* pname : {"a", "b", "c"})
  {
    SCOPED_TRACE(pname);
    ast_t* ptype = type_of(pname);
    ASSERT_NE((void*)NULL, ptype);
    ast_t* lam = typealias_unfold(ptype);
    ASSERT_NE((void*)NULL, lam);
    ASSERT_EQ(TK_NOMINAL, ast_id(lam));
    ast_t* lam_def = (ast_t*)ast_data(lam);
    ASSERT_NE((void*)NULL, lam_def);
    ast_t* apply = ast_get(lam_def, stringtab(opt.strtab, "apply"));
    ASSERT_NE((void*)NULL, apply);
    ast_t* r_apply = reify(apply, ast_childidx(lam_def, 1),
      ast_childidx(lam, 2), &opt, true);
    ASSERT_NE((void*)NULL, r_apply);
    ast_t* tp = ast_child(ast_childidx(r_apply, 2));
    ASSERT_NE((void*)NULL, tp);
    ast_t* raw_con = ast_childidx(tp, 1);
    ast_t* con = (ast_id(raw_con) == TK_TYPEALIASREF) ?
      typealias_unfold(raw_con) : ast_dup(raw_con);
    ASSERT_NE((void*)NULL, con);
    EXPECT_EQ(TK_VAL, type_cap(con));
    EXPECT_EQ(TK_NONE, type_eph(con));
    ast_free_unattached(con);
    ast_free_unattached(r_apply);
    ast_free_unattached(lam);
  }

  // Bare `consume` without a target capability stays non-ephemeral on
  // `T val`/`ref`/`box`/`tag` and `Fn`, while giving `^` on `T iso`/`T trn`.
  // Also verify written 6x3 cap-mod resolution (including `T trn!` -> `T box`
  // and `ToTrnBang[A trn^]`) and `recover iso` on an unsatisfiable
  // tuple-admitting constraint.
  const char* consume_and_table_ok =
    "type Fn is @{(U8): U8}\n"
    "type ToTrnBang[X: Any #any*] is X trn!\n"
    "class A\n"
    "primitive ConsumeAndTable\n"
    "  fun id[U: Any #any](u: U): U => u\n"
    "  fun take_iso[T: Any #any](x: T iso): T iso^ => consume x\n"
    "  fun take_trn[T: Any #any](x: T trn): T trn^ => consume x\n"
    "  fun bare_consume[T: Any #any](v: T val, r: T ref, b: T box, g: T tag,\n"
    "    i: T iso, n: T trn, f: Fn) =>\n"
    "    let cv = id[T val](consume v)\n"
    "    let cr = id[T ref](consume r)\n"
    "    let cb = id[T box](consume b)\n"
    "    let cg = id[T tag](consume g)\n"
    "    let cf = consume f\n"
    "    let ci: T iso = take_iso[T](consume i)\n"
    "    let cn: T trn = take_trn[T](consume n)\n"
    "    (cv, cr, cb, cg, cf, consume ci, consume cn)\n"
    "  fun trn_bang[T: A #any](x: T trn!, y: ToTrnBang[A trn^]):\n"
    "    (T box, A box) => (x, y)\n"
    "  fun written_mods[T: A #any](i0: T iso, i1: T iso!,\n"
    "    n0: T trn, n1: T trn!, r0: T ref, r1: T ref!, r2: T ref^,\n"
    "    v0: T val, v1: T val!, v2: T val^,\n"
    "    b0: T box, b1: T box!, b2: T box^,\n"
    "    g0: T tag, g1: T tag!, g2: T tag^) => None\n"
    "  fun ret_i2[T: A #any](x: T iso): T iso^ => consume x\n"
    "  fun ret_n2[T: A #any](x: T trn): T trn^ => consume x\n"
    "class UnsatTupRecover[P: (Any val | String box), Q: (Any ref | U8 box),\n"
    "  T: (P & Q)]\n"
    "  fun lift(mk: {(): T ref} val): T iso^ =>\n"
    "    recover iso mk() end\n";

  TearDown();
  SetUp();
  DO(test_compile(consume_and_table_ok, "verify"));
  EXPECT_EQ(TK_NONE, type_eph(type_of("cv")));
  EXPECT_EQ(TK_NONE, type_eph(type_of("cr")));
  EXPECT_EQ(TK_NONE, type_eph(type_of("cb")));
  EXPECT_EQ(TK_NONE, type_eph(type_of("cg")));
  EXPECT_EQ(TK_NONE, type_eph(type_of("cf")));
  EXPECT_EQ(TK_ISO, type_cap(type_of("ci")));
  EXPECT_EQ(TK_TRN, type_cap(type_of("cn")));

  const struct { const char* name; token_id cap; token_id eph; } mod_table[] = {
    {"i0", TK_ISO, TK_NONE}, {"i1", TK_TAG, TK_NONE},
    {"n0", TK_TRN, TK_NONE}, {"n1", TK_BOX, TK_NONE},
    {"r0", TK_REF, TK_NONE}, {"r1", TK_REF, TK_NONE}, {"r2", TK_REF, TK_NONE},
    {"v0", TK_VAL, TK_NONE}, {"v1", TK_VAL, TK_NONE}, {"v2", TK_VAL, TK_NONE},
    {"b0", TK_BOX, TK_NONE}, {"b1", TK_BOX, TK_NONE}, {"b2", TK_BOX, TK_NONE},
    {"g0", TK_TAG, TK_NONE}, {"g1", TK_TAG, TK_NONE}, {"g2", TK_TAG, TK_NONE},
  };

  for(const auto& row : mod_table)
  {
    SCOPED_TRACE(row.name);
    ast_t* t = type_of(row.name);
    ASSERT_NE((void*)NULL, t);
    EXPECT_EQ(row.cap, type_cap(t));
    EXPECT_EQ(row.eph, type_eph(t));
  }

  ast_t* ret_i2 = ast_childidx(lookup_member("ConsumeAndTable", "ret_i2"), 4);
  EXPECT_EQ(TK_ISO, type_cap(ret_i2));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(ret_i2));
  ast_t* ret_n2 = ast_childidx(lookup_member("ConsumeAndTable", "ret_n2"), 4);
  EXPECT_EQ(TK_TRN, type_cap(ret_n2));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(ret_n2));

  // Aliasing an ephemeral constructor/recover/consume conversion or widening to
  // non-ephemeral `iso`/`trn` produces a non-ephemeral capability that stays
  // non-ephemeral even when reified at `Foo iso^`. Also verify an `iftype`
  // narrowing to `String iso^` on `[T: Any #any*]` retains its ephemeral start.
  const char* non_written_alias_ok =
    "interface Maker\n"
    "  new iso create()\n"
    "class ConcreteMaker\n"
    "  new iso create() => None\n"
    "primitive NonWrittenAlias\n"
    "  fun id_iso[B: Any iso](x: B): B^ => consume x\n"
    "  fun check[A: Maker #any*](): (A iso, A iso, A iso) =>\n"
    "    let y_ctor = A.create()\n"
    "    let y_rec = recover iso A.create() end\n"
    "    let y_widen = id_iso(A.create())\n"
    "    (consume y_ctor, consume y_rec, consume y_widen)\n"
    "  fun narrow_eph[T: Any #any*](f: {(): T} val) =>\n"
    "    iftype T <: String iso^ then\n"
    "      let a: T! = f()\n"
    "      let b: String iso = consume a\n"
    "      None\n"
    "    end\n"
    "  fun helper(cm_param: ConcreteMaker iso) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    NonWrittenAlias.check[ConcreteMaker iso^]()\n"
    "    NonWrittenAlias.narrow_eph[String iso^](\n"
    "      {() => recover iso String end })\n";

  TearDown();
  SetUp();
  DO(test_compile(non_written_alias_ok, "verify"));
  ast_t* y_ctor_t = type_of("y_ctor");
  ast_t* y_rec_t = type_of("y_rec");
  ast_t* y_widen_t = type_of("y_widen");
  ASSERT_NE((void*)NULL, y_ctor_t);
  ASSERT_NE((void*)NULL, y_rec_t);
  ASSERT_NE((void*)NULL, y_widen_t);
  EXPECT_EQ(TK_NONE, type_eph(y_ctor_t));
  EXPECT_EQ(TK_NONE, type_eph(y_rec_t));
  EXPECT_EQ(TK_NONE, type_eph(y_widen_t));
  EXPECT_FALSE(cap_series_conversion_keeps_eph(y_ctor_t));
  EXPECT_FALSE(cap_series_conversion_keeps_eph(y_rec_t));
  EXPECT_FALSE(cap_series_conversion_keeps_eph(y_widen_t));

  // Verify reification of `y_ctor`, `y_rec`, and `y_widen` at
  // `ConcreteMaker iso^` yields non-ephemeral `ConcreteMaker iso`.
  ast_t* chk_m = lookup_member("NonWrittenAlias", "check");
  ASSERT_NE((void*)NULL, chk_m);
  ast_t* chk_tps = ast_childidx(chk_m, 2);
  ast_t* cm_iso_eph = ast_dup(type_of("cm_param"));
  ASSERT_NE((void*)NULL, cm_iso_eph);
  type_set_eph(cm_iso_eph, TK_EPHEMERAL);
  ast_t* targs = ast_from(cm_iso_eph, TK_TYPEARGS);
  ast_append(targs, cm_iso_eph);

  for(ast_t* lt : {y_ctor_t, y_rec_t, y_widen_t})
  {
    ast_t* r = reify(lt, chk_tps, targs, &opt, true);
    ASSERT_NE((void*)NULL, r);
    EXPECT_EQ(TK_ISO, type_cap(r));
    EXPECT_EQ(TK_NONE, type_eph(r));
    ast_free_unattached(r);
  }
  ast_free_unattached(targs);

  TearDown();
  SetUp();
  DO(test_compile(non_written_alias_ok, "ir"));

  // Multi-conversion cap series whose intermediate entries are non-'val'
  // (`iso`, `ref`) but whose final conversion result is `val` (`RECOVER(val)`)
  // must reify cleanly when instantiated with a bare type or tuple containing
  // a bare type (both via direct `reify()` and full `"ir"` compilation of
  // `Array[@{()}]` and `Array[(@{()}, U8)]`).
  std::string array_builtin = default_builtin();
  const std::string array_decl = "class Array[A] is Seq[A]\n";
  size_t arr_pos = array_builtin.find(array_decl);
  ASSERT_NE(std::string::npos, arr_pos);
  array_builtin.replace(arr_pos, array_decl.size(),
    "class MultiConvFoo\n"
    "  new iso create() => None\n"
    "class MultiConvBox[V]\n"
    "  let v: V\n"
    "  new create(v': V) => v = consume v'\n"
    "class Array[A] is Seq[A]\n");
  const std::string arr_tail = "    ArrayValues[this->A]\n";
  size_t tail_pos = array_builtin.find(arr_tail);
  ASSERT_NE(std::string::npos, tail_pos);
  array_builtin.replace(tail_pos, arr_tail.size(),
    "    ArrayValues[this->A]\n"
    "  fun box make_box(x: A): (MultiConvBox[A val] | None) =>\n"
    "    iftype A <: MultiConvFoo iso then\n"
    "      let iso_v: A iso = consume x\n"
    "      let lifted = recover val\n"
    "        recover ref consume iso_v end\n"
    "      end\n"
    "      MultiConvBox(lifted)\n"
    "    else\n"
    "      None\n"
    "    end\n");

  const char* multi_conv_bare_ir_ok =
    "type BareFn is @{()}\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: BareFn = @{() => None }\n"
    "    Array[BareFn].create().make_box(f)\n"
    "    Array[(BareFn, U8)].create().make_box((f, 1))\n"
    "    Array[MultiConvFoo iso].create().make_box(MultiConvFoo)\n";

  TearDown();
  SetUp();
  set_builtin(array_builtin.c_str());
  DO(test_compile(multi_conv_bare_ir_ok, "verify"));
  {
    ast_t* lifted_t = type_of("lifted");
    ASSERT_NE((void*)NULL, lifted_t);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(lifted_t));
    EXPECT_NE(TK_NONE, cap_series_incompatible_bare_cap(lifted_t));
    EXPECT_EQ(TK_VAL, cap_series_last_conversion_result(lifted_t));
    ast_t* lifted_tp = (ast_t*)ast_data(lifted_t);
    ASSERT_NE((void*)NULL, lifted_tp);
    ast_t* iftype_tps = ast_parent(lifted_tp);
    ASSERT_NE((void*)NULL, iftype_tps);
    ast_t* f_t = ast_dup(type_of("f"));
    ASSERT_NE((void*)NULL, f_t);
    ast_t* bare_targs = ast_from(f_t, TK_TYPEARGS);
    ast_append(bare_targs, f_t);
    ast_t* reified = reify(lifted_t, iftype_tps, bare_targs, &opt, true);
    ASSERT_NE((void*)NULL, reified);
    EXPECT_TRUE(is_bare_nominal(reified));
    EXPECT_EQ(TK_VAL, type_cap(reified));
    EXPECT_EQ(TK_NONE, type_eph(reified));
    ast_free_unattached(reified);
    ast_free_unattached(bare_targs);
  }

  TearDown();
  SetUp();
  set_builtin(array_builtin.c_str());
  DO(test_compile(multi_conv_bare_ir_ok, "ir"));
  set_builtin(default_builtin());
}


// The compiler can't tell whether Impl is a GrowTwo, because the return types
// of the two methods never repeat.
static const char* const undecided_decls =
  "class W[A]\n"
  "interface GrowTwo[A]\n"
  "  fun f(): GrowTwo[W[A]]\n"
  "interface GrowThree[A]\n"
  "  fun f(): GrowThree[W[A]]\n"
  "class Impl\n"
  "  fun f(): GrowThree[W[U8]] => f()\n"
  "class K\n"
  "trait T\n"
  "class Foo[A]\n"
  "type Undecided is (Impl val & GrowTwo[U8] val)\n"
  "type RefOrUndecided is (K ref | Undecided)\n";


TEST_F(CapSeriesTest, ExplicitCapWithUndecidedConstraint)
{
  static const struct
  {
    const char* src;
    const char* cap;
    const char* name;
  } cases[] =
  {
    // Whether `A` is always a `ref`, or can also be a `val`, is undecided.
    {"class C[A: RefOrUndecided]\n"
     "  fun f(x: A ref) => None", "ref", "A"},
    // `A` is an `iso` or undecided, and the `!` of an `iso` is a `tag`.
    {"class C[A: (K iso | Undecided)]\n"
     "  fun f(x: A tag) => None", "tag", "A"},
    // Whether anything can be an `A` is undecided.
    {"class C[A: Undecided]\n"
     "  fun f(x: A val) => None", "val", "A"},
    // `B` depends on `A`.
    {"class C[A: RefOrUndecided, B: A]\n"
     "  fun f(x: B ref) => None", "ref", "B"},
    {"class C[B: A, A: RefOrUndecided]\n"
     "  fun f(x: B ref) => None", "ref", "B"},
    {"class C[A: RefOrUndecided, B: (A & Any #read)]\n"
     "  fun f(x: B ref) => None", "ref", "B"},
    {"class C[A: Undecided, B: Foo[A] val]\n"
     "  fun f(x: B val) => None", "val", "B"},
    {"class C[A: Undecided, B: (T val | Foo[A] val)]\n"
     "  fun f(x: B val) => None", "val", "B"},
    // The type parameters of a method, a lambda type and an inherited method.
    {"class C\n"
     "  fun f[A: (K trn | Undecided)](x: A box) => None", "box", "A"},
    {"type L is {[A: Undecided](A val)}\n"
     "class C\n"
     "  fun f(x: L) => None", "val", "A"},
    {"trait Tr[A: Any #any]\n"
     "  fun f(x: A val) => None\n"
     "class C[B: Undecided] is Tr[B]", "val", "B"},
    // An alias gives the capability.
    {"type V[X] is X val\n"
     "class C[A: Undecided]\n"
     "  fun f(x: V[A]) => None", "val", "A"},
    // The capability is in a method body.
    {"class C[A: Undecided]\n"
     "  fun f() => let x: (A val | None) = None", "val", "A"},
    // In a recover, a variable that isn't sendable is a `tag`.
    {"class C[A: (Impl #any & GrowTwo[U8] #any)]\n"
     "  fun f(x: A): Any tag => recover tag x end", "tag", "A"},
    // The lambda captures `x` as a `tag`.
    {"class C[A: (Impl #any & GrowTwo[U8] #any)]\n"
     "  fun f(x: A) =>\n"
     "    let l = recover {(): None => x; None } end", "tag", "A"},
    // The receiver of `f` stays on the type.
    {"class C[A: Undecided]\n"
     "  fun f(x: this->A val) => None", "val", "A"},
    // The type argument puts `A` in the place of `X`.
    {"class Gen[X: Any #any]\n"
     "  let y: X ref\n"
     "  new create(y': X ref) => y = y'\n"
     "class C[A: RefOrUndecided]\n"
     "  fun f(x: Gen[A] box): Any tag => x.y", "ref", "A"},
    {"class Gen[X: Any #any]\n"
     "  fun f(): (X ref | None) => None\n"
     "class C[A: RefOrUndecided]\n"
     "  fun f(x: Gen[A] box) =>\n"
     "    let y = x.f()\n"
     "    let z = (y, y)", "ref", "A"},
    {"primitive P\n"
     "  fun f[X: Any #any](x: (X val | None)) => None\n"
     "class C[A: Undecided]\n"
     "  fun f() => P.f[A](None)", "val", "A"},
    // The constraint names another type parameter.
    {"class C[A: Any #any, B: (Impl val & GrowTwo[Foo[A]] val)]\n"
     "  fun f(x: B val) => None", "val", "B"},
    {"class C[A: Any #any, B: (K ref | (Impl val & GrowTwo[Foo[A]] val))]\n"
     "  fun f(x: B ref) => None", "ref", "B"},
  };

  for(size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++)
  {
    SCOPED_TRACE(cases[i].src);
    std::string src = std::string(undecided_decls) + cases[i].src;
    std::string err = std::string("can't apply capability '") + cases[i].cap +
      "' to type parameter '" + cases[i].name + "' because ponyc can't tell "
      "which capabilities its constraint allows";
    TEST_ERRORS_1(src.c_str(), err.c_str());
    TearDown();
    SetUp();
  }

  std::string consume = std::string(undecided_decls) +
    "class C[A: (K iso | Undecided)]\n"
    "  fun f(x: A): Any tag => consume tag x";
  TEST_ERRORS_1(consume.c_str(),
    "can't consume to capability 'tag' on type parameter 'A' because ponyc "
    "can't tell which capabilities its constraint allows");
  TearDown();
  SetUp();

  std::string recover = std::string(undecided_decls) +
    "primitive P\n"
    "  fun make[X: Any #any](): X^ ? => error\n"
    "class C[A: (K box | Undecided)]\n"
    "  fun f() ? => recover box P.make[A]()? end";
  const char* errs[] = {"can't recover to capability 'box' on type parameter "
    "'A' because ponyc can't tell which capabilities its constraint allows",
    NULL};
  const char* frame1[] = {"expression type is A #read ^",
    "constraint is here", NULL};
  const char** frames[] = {frame1, NULL};
  DO(test_expected_error_frames(recover.c_str(), "expr", errs, frames));
}


TEST_F(CapSeriesTest, UndecidedConstraintThatDoesNotMatter)
{
  static const char* const cases[] =
  {
    // `A` is a `ref` or a `val`, and neither leads to these.
    "class C[A: RefOrUndecided]\n"
    "  fun f(x: A tag): A tag => x",
    "class C[A: RefOrUndecided]\n"
    "  fun f(x: A): Any tag => consume tag x",
    "class C[A: RefOrUndecided]\n"
    "  fun f(x: A): Any tag => recover tag x end",
    "class C[A: RefOrUndecided]\n"
    "  fun f(x: A) =>\n"
    "    let l = recover {(): None => x; None } end",
    "class C\n"
    "  fun f[A: RefOrUndecided](x: A box) => None",
    // `B` has the capabilities of `A`.
    "class C[A: RefOrUndecided, B: A]\n"
    "  fun f(x: B tag): B tag => x",
    "class C[B: A, A: RefOrUndecided]\n"
    "  fun f(x: B tag): B tag => x",
    // `A` can be a `ref`, so a `val` isn't the only capability.
    "class C[A: RefOrUndecided]\n"
    "  fun f(x: this->A val) => None",
    "type V[X] is X val\n"
    "class C[A: RefOrUndecided]\n"
    "  fun f(x: V[A]): A val => x",
    "primitive P\n"
    "  fun f[X: Any #any](x: (X val | None)) => None\n"
    "class C[A: RefOrUndecided]\n"
    "  fun f() => P.f[A](None)",
    // There is no explicit capability.
    "class C[A: RefOrUndecided]\n"
    "  fun f(x: A): A => consume x",
    // `A` can be a `ref` and a `val`, so no capability stands for `A`.
    "class C[A: (RefOrUndecided | K val)]\n"
    "  fun f(x: A val): A val => x",
    // Every `B` is a `val`, whatever `A` is.
    "class C[A: RefOrUndecided, B: Foo[A] val]\n"
    "  fun f(x: B val): B => x",
    // Whether anything can be an `A` is undecided, but `B` has more than one
    // capability if something can.
    "class C[A: Undecided, B: (T #any | Foo[A] tag)]\n"
    "  fun f(x: B tag): B tag => x",
    "class C[A: Undecided, B: Foo[A] #read]\n"
    "  fun f(x: B val): B val => x",
    // The type argument puts `A` in the place of `X`, which has no capability.
    "class Gen[X: Any #any]\n"
    "  let y: X\n"
    "  new create(y': X) => y = consume y'\n"
    "class C[A: RefOrUndecided]\n"
    "  fun f(x: Gen[A] ref): A! => x.y",
    // A narrowing isn't a declared constraint.
    "class C[A: Any #any]\n"
    "  fun f() =>\n"
    "    iftype A <: RefOrUndecided then\n"
    "      let x: (A val | None) = None\n"
    "    end",
  };

  for(size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++)
  {
    SCOPED_TRACE(cases[i]);
    std::string src = std::string(undecided_decls) + cases[i];
    TEST_COMPILE(src.c_str());
    TearDown();
    SetUp();
  }
}


// A written capability can only be the same type as the type parameter if the
// only capability that the constraint allows leads to it. An `iso` leads to a
// `tag`, and a `trn` to a `box`.
TEST_F(CapSeriesTest, CapabilityIsUndecidedOnlyIfTheOnlyOneCouldLeadToIt)
{
  static const char* const caps[] = {"ref", "val", "box", "tag", "iso", "trn"};

  static const struct
  {
    const char* constraint;
    std::set<std::string> undecided;
  } cases[] =
  {
    {"Undecided", {"val"}},
    {"(K ref | Undecided)", {"ref"}},
    {"(K iso | Undecided)", {"iso", "tag"}},
    {"(K trn | Undecided)", {"trn", "box"}},
    {"(K box | Undecided)", {"box"}},
    {"(K tag | Undecided)", {"tag"}},
    // More than one capability is undecided, and none is known to be possible.
    {"(Impl #read & GrowTwo[U8] #read)", {"ref", "val", "box"}},
    {"(Impl #send & GrowTwo[U8] #send)", {"iso", "val", "tag"}},
    {"(Impl #send* & GrowTwo[U8] #send*)", {"iso", "val", "tag"}},
    // Two capabilities are possible, so none is the only one.
    {"(K ref | K box | Undecided)", {}}
  };

  for(const auto& c : cases)
  {
    for(const char* cap : caps)
    {
      std::string src = std::string(undecided_decls) + "class C[A: " +
        c.constraint + "]\n  fun f(x: A " + cap + ") => None";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.undecided.count(cap) == 0)
      {
        TEST_COMPILE(src.c_str());
        continue;
      }

      std::string err = std::string("can't apply capability '") + cap +
        "' to type parameter 'A' because ponyc can't tell which capabilities "
        "its constraint allows";
      TEST_ERRORS_1(src.c_str(), err.c_str());
    }
  }
}


// A trait's type argument can put an `iso^` or a `trn^` in a constraint, or
// make it undecided.
TEST_F(CapSeriesTest, UndecidedCapabilityFromATypeArgument)
{
  static const struct
  {
    const char* constraint;
    const char* type;
    const char* arg;
    const char* undecided;
  } cases[] =
  {
    {"(X | Undecided)", "A tag", "K iso^", "tag"},
    {"(X | Undecided)", "A box", "K trn^", "box"},
    {"(X | Undecided)", "A box", "K iso^", NULL},
    {"(X | Undecided)", "A tag", "K trn^", NULL},
    {"(X | Undecided)", "A iso^", "K iso", "iso"},
    {"(X | Undecided)", "A trn^", "K iso", NULL},
    {"(X & GrowTwo[U8] #any*)", "A val", "Impl val", "val"},
    {"(X & GrowTwo[U8] #any*)", "A tag", "Impl val", NULL}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(undecided_decls) + "trait Tr2[X: Any #any*]\n"
      "  fun f[A: " + c.constraint + "](): (" + c.type + " | None) => None\n"
      "class C is Tr2[" + c.arg + "]";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.undecided == NULL)
    {
      TEST_COMPILE(src.c_str());
      continue;
    }

    std::string err = std::string("can't apply capability '") + c.undecided;
    TEST_ERRORS_1(src.c_str(), err.c_str());
    const char* msg = errors_get_first(opt.check.errors)->msg;
    EXPECT_NE((char*)NULL, (char*)strstr(msg, "can't tell which"));
  }
}


// Declarations for constraints that exclude bare types from a type argument, or
// for which ponyc can't tell that.
// A constraint that allows a K val, and maybe a ref.
#define UNDECIDED_REF "((K val | Grow[U8] ref) & (K val | LoopI ref))"

#define CANT_MEET(typeparam) \
  "ponyc can't tell if any type argument for '" typeparam "' can meet the " \
  "constraints here"

static const char* const bare_decls =
  "class Pair[X, Y]\n"
  "  fun get(): (X, Y) ? => error\n"
  "interface HasPair[X, Y]\n"
  "  fun get(): (X, Y) ?\n"
  "class Grow[X]\n"
  "  fun f(): Grow[Box[X]] => Grow[Box[X]]\n"
  "interface LoopI\n"
  "  fun f(): LoopI\n"
  "class Box[X]\n"
  "class K\n"
  "class K2\n"
  "trait I\n"
  "trait Tr\n"
  "class Impl[X: Tr #read] is I\n"
  "class Plain[X: Tr #read]\n"
  "class G[X: Any val] is I\n"
  "class M[X]\n"
  "  fun m(x: X, n: U8): U8 => n\n"
  "interface NoI\n"
  "  fun nope(): U8\n"
  "interface YesI\n"
  "  fun f(): Any\n"
  "primitive W\n"
  "  fun opt[X](x: (X | None), y: X) => None\n"
  "  fun one[X](x: X) => None\n"
  "  fun two[X](x: X, y: X) => None\n";

#define EXCLUDES_BARE "(Box[P] & Box[K val])"
#define UNDECIDED_BARE \
  "(Pair[P, Grow[U8] val] val & HasPair[P, LoopI val] val)"

// If ponyc can't tell whether a constraint allows bare types, a written
// capability is an error. So is a value that leaves an iftype, if its type
// depends on a type parameter with such a constraint.
TEST_F(CapSeriesTest, CapabilityWithUndecidedBareTypes)
{
  // `$` is the constraint of a type parameter that isn't used otherwise. It
  // decides whether P can have a bare type in it. `errors` is for when it can,
  // when it can't, and when ponyc can't tell. See `error_for` for the letters.
  static const struct
  {
    const char* name;
    const char* src;
    const char* errors;
  } cases[] =
  {
    // A written capability.
    {"written",
      "class C[P, Z: $]\n"
      "  fun f(x: P box) => None", "a-u"},
    {"written val",
      "class C[P, Z: $]\n"
      "  fun f(x: P val) => None", "---"},
    {"constraint from an iftype",
      "class C[P, Z]\n"
      "  fun f() =>\n"
      "    iftype Z <: $ then\n"
      "      let x: (P box | None) = None\n"
      "    end", "a-u"},
    // A value that leaves an iftype.
    {"value of another type parameter",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    let r = iftype A <: P then consume box x else None end", "--c"},
    {"with its own capability",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    let r = iftype A <: P then consume x else None end", "--c"},
    {"value of a class type",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P) =>\n"
      "    let r = iftype P <: K ref then consume box x else None end\n"
      "    let s: (K box | None) = r", "--p"},
    {"read through a viewpoint",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  let a: A box\n"
      "  new create(a': A box) => a = a'\n"
      "  fun f() =>\n"
      "    let r = iftype A <: P then a else None end", "--c"},
    {"decided only inside the branch",
      "class C[P: #read, A: Any #read, Z: $]\n"
      "  fun f(x: P) =>\n"
      "    let r = iftype A <: (Box[P] #read & Box[K val] #read)\n"
      "      then consume box x else None end", "a-u"},
    {"provided type",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P) =>\n"
      "    let r = iftype P <: Tr #read then Impl[P box] else None end", "a-u"},
    // A declared type only counts if it goes directly to the iftype.
    {"with a declared type",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    let r: (Any box | None) =\n"
      "      iftype A <: P then consume box x else None end", "---"},
    {"value of a class type with a declared type",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P): (K box | None) =>\n"
      "    iftype P <: K ref then consume box x else None end", "---"},
    {"in a tuple with a declared type",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    let r: ((Any box, U8) | None) =\n"
      "      iftype A <: P then (consume box x, U8(1)) else None end", "---"},
    {"provided type with a declared type",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P) =>\n"
      "    let r: (I | None) =\n"
      "      iftype P <: Tr #read then Impl[P box] else None end", "---"},
    {"in an if with a declared type",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A, b: Bool) =>\n"
      "    let r: (Any box | U8 | None) = if b then\n"
      "      iftype A <: P then consume box x else None end else U8(1) end",
      "--c"},
    {"in a tuple next to another value",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    let r: ((Any box | U8 | None), U8) =\n"
      "      (iftype A <: P then consume box x else None end, 1)", "--c"},
    {"break out of an iftype",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A box, b: Bool) =>\n"
      "    let r: (Any box | U8 | None) = while b do\n"
      "      iftype A <: P then break x end\n"
      "      U8(1) else None end", "--c"},
    // Whether the value is used.
    {"not used",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P) =>\n"
      "    iftype P <: K #read then Box[P box] else None end\n"
      "    None", "---"},
    {"assigned to nothing",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    _ = iftype A <: P then consume box x else None end", "--c"},
    // Arguments and captures. The class that a lambda or a partial application
    // makes has only the type parameters that it uses. Z isn't one of them, so
    // P can have a bare type in it there, even if Z excludes that. The value
    // has the type Any box there, so that makes no difference.
    {"argument for an inferred type",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    W.one(iftype A <: P then consume box x else None end)", "--c"},
    {"argument of a partial application",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A, m: M[(Any box | None)]) =>\n"
      "    let g = m~m(iftype A <: P then consume box x else None end)", "--c"},
    {"capture of a lambda",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    iftype A <: P then\n"
      "      let y = consume box x\n"
      "      let g = {()(y) => None }\n"
      "    end", "--c"},
    {"field of an object literal",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A) =>\n"
      "    iftype A <: P then\n"
      "      let y = consume box x\n"
      "      let g = object let z: Any box = y end\n"
      "    end", "---"},
    {"partial application",
      "class C[A: Any #read, P: #read, Z: $]\n"
      "  fun f(x: A, m: M[A box]) =>\n"
      "    iftype A <: P then\n"
      "      let y = consume box x\n"
      "      let g = m~m(y)\n"
      "    end", "--c"},
    // A Plain[P] provides nothing, and P isn't a Tr outside the iftype. So
    // there is no type, whatever ponyc can't decide about another part. The
    // value can still fit the type that the other argument gives.
    {"no type",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P, m: Any tag) =>\n"
      "    W.two(m, iftype P <: Tr #read then Plain[P box] else None end)",
      "---"},
    {"no type, in a tuple",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P, o: ((Any box, Any box) | None)) =>\n"
      "    W.two(iftype P <: Tr #read then (Box[P box], Plain[P])\n"
      "      else None end, o)", "---"},
    {"no type, undecided part first",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P, m: Any tag, b: Bool) =>\n"
      "    W.opt(iftype P <: Tr #read then\n"
      "      if b then Box[P box] else Plain[P] end else m end, m)", "---"},
    {"no type, undecided part last",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P, m: Any tag, b: Bool) =>\n"
      "    W.opt(iftype P <: Tr #read then\n"
      "      if b then Plain[P] else Box[P box] end else m end, m)", "---"},
    {"no type, in a partial application",
      "class C[P: #read, Z: $]\n"
      "  fun f(x: P, m: M[Any tag]) =>\n"
      "    m~m(iftype P <: Tr #read then Plain[P box] else None end)", "---"}
  };

  static const char* const constraints[] =
    {"Any #any", EXCLUDES_BARE, UNDECIDED_BARE};

  auto error_for = [](char letter) -> const char*
  {
    switch(letter)
    {
      case 'a':
        return "can't apply capability 'box' to type parameter 'P' because its "
          "constraint allows bare types";

      case 'u':
        return "can't apply capability 'box' to type parameter 'P' because "
          "ponyc can't tell if the constraints on it allow bare types";

      case 'c':
        return CANT_MEET("A");

      case 'p':
        return CANT_MEET("P");

      default:
        return NULL;
    }
  };

  for(const auto& c : cases)
  {
    for(size_t i = 0; i < 3; i++)
    {
      std::string src = std::string(bare_decls) + c.src;
      src.replace(src.find('$'), 1, constraints[i]);
      SCOPED_TRACE(std::string(c.name) + "\n" + src);
      TearDown();
      SetUp();
      const char* error = error_for(c.errors[i]);
      DO(error_or_compile(src, error));
    }
  }
}


// One constraint that excludes bare types is enough, whatever ponyc can't tell
// about the others.
TEST_F(CapSeriesTest, UndecidedBareTypesNextToConstraintThatExcludesThem)
{
  static const char* const params[] =
  {
    "P, Z: " UNDECIDED_BARE ", Y: " EXCLUDES_BARE,
    "P, Y: " EXCLUDES_BARE ", Z: " UNDECIDED_BARE
  };

  for(const char* p : params)
  {
    std::string src = std::string(bare_decls) + "class C[" + p + "]\n"
      "  fun f(x: P box) => None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // ponyc can't tell for P here.
  std::string either = "P, Z: (" EXCLUDES_BARE " | " UNDECIDED_BARE ")]\n"
    "  fun f(x: ";

  TearDown();
  SetUp();
  TEST_ERRORS_1((std::string(bare_decls) + "class C[" + either +
    "P box) => None").c_str(),
    "ponyc can't tell if the constraints on it allow bare types");

  // A can have a bare type in it without P.
  TearDown();
  SetUp();
  TEST_ERRORS_1((std::string(bare_decls) + "class C[A: (P | #any), " + either +
    "A box) => None").c_str(),
    "'A' because its constraint allows bare types");
}


// An error says what ponyc can't tell, why that matters, and which constraint
// it is about.
TEST_F(CapSeriesTest, UndecidedConstraintErrorNamesTheConstraint)
{
  const char* written = "class C[P, Z: " UNDECIDED_BARE "]\n"
    "  fun f(x: P box) => None";
  const char* errs[] = {"can't apply capability 'box' to type parameter 'P' "
    "because ponyc can't tell if the constraints on it allow bare types", NULL};
  const char* frame[] = {"if 'P' does not need to accept bare types",
    "ponyc can't tell if this constraint excludes bare types", NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames((std::string(bare_decls) + written).c_str(),
    "expr", errs, frames));

  TearDown();
  SetUp();
  const char* leaves =
    "class C[A: Any #read, P: #read, Z: " UNDECIDED_BARE "]\n"
    "  fun f(x: A) =>\n"
    "    let r = iftype A <: P then consume box x else None end";
  const char* errs2[] = {CANT_MEET("A"), NULL};
  const char* frame2[] = {"ponyc can't tell if this constraint can be met",
    "so ponyc can't tell which type the value has outside this iftype",
    "give the iftype itself a declared type", NULL};
  const char** frames2[] = {frame2, NULL};
  DO(test_expected_error_frames((std::string(bare_decls) + leaves).c_str(),
    "expr", errs2, frames2));
}


// The union can't have a struct in it, so the type parameters would stay, and
// the type would be the same for each answer. It's still an error: what ponyc
// can't decide is never a reason to use another type.
TEST_F(CapSeriesTest, UndecidedTypeIsAnErrorIfEachAnswerGivesTheSame)
{
  std::string src = std::string(bare_decls) +
    "struct S\n"
    "class C[A: Any #read, D, P: #read, Z: " UNDECIDED_BARE "]\n"
    "  fun f(a: A, d: D, c: Bool) =>\n"
    "    let r = iftype (A, D) <: (P, S ref) then\n"
    "      (if c then consume box a else consume d end) else None end";
  const char* error = CANT_MEET("A");
  TEST_ERRORS_1(src.c_str(), error);

  // A type that is over a limit makes no difference, in each order.
  std::string left;
  std::string right;
  std::string traits;

  for(int i = 0; i < 12; i++)
  {
    std::string n = std::to_string(i);
    traits += "trait L" + n + "\ntrait R" + n + "\n";
    left += ((i > 0) ? " | L" : "L") + n + " #read";
    right += ((i > 0) ? " | R" : "R") + n + " #read";
  }

  for(const char* order : {"if c then consume box a elseif b then consume d "
    "else consume e end", "if c then consume e elseif b then consume d else "
    "consume box a end"})
  {
    TearDown();
    SetUp();
    src = std::string(bare_decls) + traits +
      "struct S\n"
      "class C[A: Any #read, D, E: Any #read, P: #read,\n"
      "  Z: " UNDECIDED_BARE "]\n"
      "  fun f(a: A, d: D, e: E, b: Bool, c: Bool) =>\n"
      "    let r = iftype (A, D, E) <: (P, S ref, ((" + left + ") & (" + right +
      "))) then\n      (" + order + ") else None end";
    SCOPED_TRACE(order);
    TEST_ERRORS_1(src.c_str(), error);
  }
}


// What a type isn't valid for counts more than that another part is over a
// limit, in each order. The argument waits for the type that the other one
// gives.
TEST_F(CapSeriesTest, InvalidPartCountsMoreThanLimit)
{
  std::string condition;
  std::string traits;

  for(int i = 0; i < 8; i++)
  {
    std::string n = std::to_string(i);
    traits += "trait L" + n + "\ntrait R" + n + "\n";
    condition += ((i > 0) ? " & (L" : "(L") + n + " val | R" + n + " val)";
  }

  for(const char* type : {"(T | Plain[P])", "(Plain[P] | T)"})
  {
    std::string src = std::string(bare_decls) + traits +
      "primitive Make\n"
      "  fun apply[X](): X ? => error\n"
      "class C[T: Any val, P: #read]\n"
      "  fun f(m: Any tag) ? =>\n"
      "    W.two(iftype (T, P) <: ((" + condition + "), Tr #read) then\n"
      "      Make[" + type + "]()? else None end, m)";
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// A number literal gets its type from the other values at its own position. If
// ponyc can't decide the type of one there, it's an error, also if nothing uses
// the value.
TEST_F(CapSeriesTest, LiteralNextToValueWithUndecidedType)
{
  static const struct
  {
    const char* src;
    // For a P that can have a bare type in it, one that can't, and if ponyc
    // can't tell. An `m` is for more than one possible type, and a `v` is for a
    // `P box`.
    const char* errors;
  } cases[] =
  {
    {"let r: (Any box | U8 | U16) =\n"
      "      iftype A <: P then (if b then consume box x else U8(1) end)\n"
      "      elseif A <: K #read then U16(1) else 2 end", "mmu"},
    {"if b then iftype A <: P then consume box x else U8(0) end else 1 end\n"
      "    None", "--u"},
    // Another part of the tuple has no type outside.
    {"let r: ((Any box | U8 | U16), (Any tag | None)) =\n"
      "      iftype (A, Q) <: (P, Tr #read) then\n"
      "        (if b then consume box x else U8(1) end, Plain[Q])\n"
      "      elseif A <: K #read then (U16(1), None) else (2, None) end",
      "mmu"},
    // ponyc can't decide the type at another position.
    {"let r: ((U8 | U16), (Any box | None)) =\n"
      "      iftype A <: P then (U16(0), consume box x) else (1, None) end",
      "---"},
    // The value leaves two iftypes, or its type is an alias of a tuple.
    {"if b then iftype Q <: K #read then\n"
      "      iftype A <: P then consume box x else U8(1) end else U8(2) end\n"
      "    else 1 end\n"
      "    None", "--u"},
    {"if b then iftype A <: P then Mk[T2[A]]() else (U8(1), U8(2)) end\n"
      "    else (1, 2) end\n"
      "    None", "--u"},
    // The literal is in an array.
    {"if b then iftype P <: Tr #read then [consume box p] else [U8(0)] end\n"
      "    else [1] end\n"
      "    None", "--v"},
    // The other branch of the iftype has no value.
    {"match p\n"
      "    | let _: K box => iftype A <: P then consume box x else return end\n"
      "    | let _: K2 box => U8(0)\n"
      "    else 1 end\n"
      "    None", "--u"},
    // The value leaves with a `break`, and nothing uses the value of the loop.
    {"while b do iftype A <: P then break x end; U8(0) else 1 end\n"
      "    None", "--u"}
  };

  static const char* const constraints[] =
    {"Any #any", EXCLUDES_BARE, UNDECIDED_BARE};

  for(const auto& c : cases)
  {
    for(size_t i = 0; i < 3; i++)
    {
      std::string src = std::string(bare_decls) +
        "type T2[X] is (X, U8)\n"
        "primitive Mk\n"
        "  fun apply[X](): X => apply[X]()\n"
        "class C[A: Any #read, P: #read, Q: #read, Z: " + constraints[i] +
        "]\n  fun f(x: A, p: P, b: Bool) =>\n    " + c.src;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.errors[i] == '-')
      {
        TEST_COMPILE(src.c_str());
        continue;
      }

      DO(test_error(src.c_str(), "expr"));
      errormsg_t* err = errors_get_first(opt.check.errors);
      ASSERT_NE((errormsg_t*)NULL, err);
      const char* error = CANT_MEET("A");

      if(c.errors[i] == 'm')
        error = "Multiple possible types for literal";
      else if(c.errors[i] == 'v')
        error = "because ponyc can't tell if the constraints on it allow bare "
          "types";

      EXPECT_NE((char*)NULL, (char*)strstr(err->msg, error)) << err->msg;
      EXPECT_EQ((size_t)1, errors_get_count(opt.check.errors));
    }
  }
}


// The error says which value the literal depends on. Another one that ponyc
// can't decide at a different place in the tuple isn't it.
TEST_F(CapSeriesTest, LiteralErrorNamesTheValueItDependsOn)
{
  const char* needs = "the type of this number literal depends on that";
  const char* value = "so ponyc can't tell which type the value has outside "
    "this iftype";

  std::string tuple = std::string(bare_decls) +
    "class C[A: Any #read, D: Any #read, P: #read, Z: " UNDECIDED_BARE "]\n"
    "  fun f(x: A, d: D) =>\n"
    "    let r: ((Any box | None), (Any box | U8 | U16)) =\n"
    "      iftype A <: P then (consume box x, None)\n"
    "      elseif D <: P then (None, consume box d)\n"
    "      else (None, 1) end";
  const char* errs[] = {CANT_MEET("D"), NULL};
  const char* frame[] = {"ponyc can't tell if this constraint can be met",
    value, needs, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(tuple.c_str(), "expr", errs, frames));

  // Nothing uses the value, so the literal is what needs the type.
  TearDown();
  SetUp();
  std::string unused = std::string(bare_decls) +
    "class C[A: Any #read, P: #read, Z: " UNDECIDED_BARE "]\n"
    "  fun f(x: A) =>\n"
    "    iftype A <: P then (\"a\", consume box x) else (U8(1), 1) end\n"
    "    None";
  const char* errs2[] = {CANT_MEET("A"), NULL};
  DO(test_expected_error_frames(unused.c_str(), "expr", errs2, frames));

  // The value of the break has that error already.
  TearDown();
  SetUp();
  std::string leaves = std::string(bare_decls) +
    "class C[A: Any #read, P: #read, Z: " UNDECIDED_BARE "]\n"
    "  fun f(x: A box, c: Bool) =>\n"
    "    let r = while c do iftype A <: P then break x end; U8(0) else 1 end";
  TEST_ERRORS_1(leaves.c_str(), errs2[0]);

  // ponyc can't decide either element, for different reasons.
  TearDown();
  SetUp();
  std::string both = std::string(bare_decls) +
    "class C[A: Any #read, D: Any #read, P: " UNDECIDED_REF ",\n"
    "  Q: ((K2 val | Grow[U8] ref) & (K2 val | LoopI ref))]\n"
    "  fun f(x: A, d: D) =>\n"
    "    iftype (A, D) <: (P, Q) then (x, d) else (U8(1), 1) end\n"
    "    None";
  TEST_ERRORS_1(both.c_str(),
    "ponyc can't tell which capabilities type parameter 'Q' can have");

  // The type at the place of the literal is the same inside and outside. So
  // that is what the error is about, and not the other element.
  TearDown();
  SetUp();
  std::string same = std::string(bare_decls) +
    "interface val Exp[X: Any #any]\n"
    "  fun add(y: U8): Exp[Exp[X]]\n"
    "class C[A: Any #read, P: #read, Z: " UNDECIDED_BARE "]\n"
    "  fun f[N: (Real[N] val & Number & Exp[None])](x: A, e: N, b: Bool) =>\n"
    "    if b then iftype A <: P then (consume box x, e) else (None, e) end\n"
    "    else (None, 1) end\n"
    "    None";
  TEST_ERRORS_1(same.c_str(), "could not infer literal type, because ponyc "
    "can't tell which number types are subtypes of ((_, N val) | ");

  // Here it's about the value of the second case.
  TearDown();
  SetUp();
  std::string next = std::string(bare_decls) +
    "interface val Exp[X: Any #any]\n"
    "  fun add(y: U8): Exp[Exp[X]]\n"
    "class C[A: Any #read, D: Any #read, P: " UNDECIDED_REF ",\n"
    "  Q: ((K2 val | Grow[U8] ref) & (K2 val | LoopI ref))]\n"
    "  fun f(x: A, d: D, e: Exp[None], m: Any val) =>\n"
    "    match m\n"
    "    | let _: K val => iftype A <: P then (x, e) else (None, e) end\n"
    "    | let _: K2 val => iftype D <: Q then (None, d) else (None, e) end\n"
    "    else (None, 1) end\n"
    "    None";
  TEST_ERRORS_1(next.c_str(),
    "ponyc can't tell which capabilities type parameter 'Q' can have");
}


// ponyc can't tell if the constraints make the value fit the declared type.
TEST_F(CapSeriesTest, ValueWithUndecidedTypeAndUndecidedFit)
{
  std::string src = std::string(bare_decls) +
    "class C[A: Any #read, P: #read, Z: " UNDECIDED_BARE "]\n"
    "  fun f(x: A) =>\n"
    "    let r: (K2 box | None) =\n"
    "      iftype A <: P then consume box x else None end";
  TEST_ERRORS_1(src.c_str(),
    "ponyc can't tell if this value fits the declared type");
}


// A constraint leaves only one type for A, so the value fits the declared type,
// whatever ponyc can't decide about P.
TEST_F(CapSeriesTest, ValueWithUndecidedTypeFitsByConstraints)
{
  std::string src = std::string(bare_decls) +
    "class C[A: Any val, Y: (Box[A] & Box[U8]), P: Any #read,\n"
    "  Z: " UNDECIDED_BARE "]\n"
    "  fun f(x: A): (U8 | None) =>\n"
    "    iftype A <: P then x else None end\n"
    "  fun g(x: A, c: Bool): (U8 | None) =>\n"
    "    iftype A <: P then (if c then x else None end) else None end";
  TEST_COMPILE(src.c_str());

  // Nothing leaves only one type for A.
  TearDown();
  SetUp();
  src = std::string(bare_decls) +
    "class C[A: Any val, P: Any #read, Z: " UNDECIDED_BARE "]\n"
    "  fun f(x: A): (U8 | None) =>\n"
    "    iftype A <: P then x else None end";
  TEST_ERRORS_1(src.c_str(),
    "ponyc can't tell if this value fits the declared type");
}


// ponyc can't tell which capabilities a constraint allows. That only matters
// for a capability that the value can still have outside.
TEST_F(CapSeriesTest, ValueLeavesIftypeWithUndecidedCapability)
{
  static const char* const both =
    "ponyc can't tell if a value can be both Grow[U8 val] box^ and LoopI box^";
  static const char* const caps_p =
    "ponyc can't tell which capabilities type parameter 'P' can have";

  static const struct
  {
    const char* params;
    const char* condition;
    const char* type;
    const char* error;
  } cases[] =
  {
    {"A: Any #read, P: K #read", "A <: P", NULL, NULL},
    {"A: Any #read, P: " UNDECIDED_REF, "A <: P", NULL, caps_p},
    {"A: " UNDECIDED_REF, "A <: Any #read", NULL, both},
    {"A: ((K val | Grow[U8] ref) & (K val | NoI ref))", "A <: Any #read", NULL,
      NULL},
    // The condition rules the ref out.
    {"A: " UNDECIDED_REF, "A <: K val", "(K val | None)", NULL},
    {"A: " UNDECIDED_REF, "A <: K #read", "(K val | None)", NULL},
    // The capability of a type argument isn't that of the value.
    {"A: Any #read, P: " UNDECIDED_REF, "A <: Box[P] ref",
      "(Box[P] ref | None)", NULL},
    // Nothing can meet the constraint of Y, so there is no value.
    {"A: Any #read, P: " UNDECIDED_REF ", Y: (Pair[P, U8] val & "
      "HasPair[P, U16] val)", "A <: P", NULL, NULL},
    // An `A!` is a tag, also if the value is an iso.
    {"A: Any iso, P: (Any val | (Grow[U8] tag & LoopI tag))", "A! <: P", NULL,
      caps_p},
    {"A: Any #send, P: (Any tag | (Grow[U8] iso & LoopI iso))", "A! <: P", NULL,
      NULL}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_decls) + "class C[" + c.params + "]\n"
      "  fun f(x: A) =>\n"
      "    let r = iftype " + c.condition + " then consume x else None end" +
      ((c.type != NULL) ?
      std::string("\n    let s: ") + c.type + " = consume r" : "");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(error_or_compile(src, c.error));
  }
}

// An iftype around the one that the value leaves can have the constraint that
// ponyc can't decide, or one that makes it irrelevant.
TEST_F(CapSeriesTest, ValueLeavesIftypeInsideUndecidedCondition)
{
  static const char* const open =
    "(Any val | (Grow[U8] ref & LoopI ref))";

  const struct
  {
    std::string params;
    std::string outer;
    const char* inner;
    const char* error;
  } cases[] =
  {
    {"A: Any #read, P: Any #read", std::string("P <: ") + open, "A <: P",
      "ponyc can't tell which capabilities type parameter 'P' can have"},
    {"A: Any #read, P: Any #read", std::string("A <: ") + open,
      "A <: Any #read",
      "ponyc can't tell which capabilities type parameter 'A' can have"},
    {std::string("A: Any #read, P: ") + open, "P <: Any val", "A <: P", NULL}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_decls) + "class C[" + c.params + "]\n"
      "  fun f(x: A) =>\n"
      "    iftype " + c.outer + " then\n"
      "      let r = iftype " + c.inner + " then consume x else None end\n"
      "    end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(error_or_compile(src, c.error));
  }
}


// If no value can meet the condition, there is nothing to decide about the type
// that it leaves with. The same goes for a part of the condition.
TEST_F(CapSeriesTest, NoValueLeavesIftypeWithUndecidedConstraint)
{
  static const char* const cases[][2] =
  {
    {"A: K ref, Z: (Pair[A, Grow[U8] val] val & HasPair[A, LoopI val] val)",
      "A <: K val"},
    {"A: K2 #read, Z: (Pair[A, Grow[U8] val] val & HasPair[A, LoopI val] val)",
      "A <: K #read"},
    {"A: Any ref, P: Any val, Z: " UNDECIDED_BARE, "A <: P"},
    {"A: Grow[U8] #read, P: #read, Z: " UNDECIDED_BARE, "A <: (P & K2 #read)"},
    // A can't be a G.
    {"A: (K box | K2 box), P: " UNDECIDED_REF,
      "(A, P) <: ((G[P] box | K box), Any val)"},
    // Nothing can meet the constraint of Y.
    {"A: Any #read, P: " UNDECIDED_REF ", Y: (Pair[P, U8] val & "
      "HasPair[P, U16] val)", "(A, P) <: (G[P] box, Any val)"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_decls) + "class C[" + c[0] + "]\n"
      "  fun f(x: A) =>\n"
      "    let r = iftype " + c[1] + " then consume x else None end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// In an `&`, a type parameter that fits another member stays, and otherwise its
// constraint takes its place. So ponyc needs to know which it is.
TEST_F(CapSeriesTest, ValueLeavesIftypeWithUndecidedMember)
{
  static const char* const cases[][2] =
  {
    {"YesI", NULL},
    {"NoI", NULL},
    {"LoopI", "ponyc can't tell if P box is a subtype of LoopI box"}
  };

  for(const auto& c : cases)
  {
    for(bool first : {false, true})
    {
      std::string other = std::string(c[0]) + " box";
      std::string src = std::string(bare_decls) +
        "interface IG\n"
        "  fun f(): Grow[U8]\n"
        "class C[A: Any #read, P: IG box]\n"
        "  fun f(x: A) =>\n"
        "    let r = iftype A <: (" +
        (first ? (other + " & P") : ("P & " + other)) +
        ") then x else None end";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(error_or_compile(src, c[1]));
    }
  }
}


// The condition of an iftype doesn't hold outside it, also not for a value that
// leaves from inside the branch. Without the condition, P can have a bare type
// in it, so the value can't leave as a P box. It leaves as an Any box. But
// there is only a value if something can meet the condition.
TEST_F(CapSeriesTest, ConditionDoesNotCountOutside)
{
  static const char* const values[] =
  {
    "let r = iftype COND then x else None end\n"
      "    let s: (Any box | None) = r",
    "let r = while c do iftype COND then break x end; None else None end\n"
      "    let s: (Any box | None) = r",
    "iftype COND then let h = {()(x) => None } end",
    "iftype COND then let g = m~m(x) end"
  };

  const std::pair<const char*, const char*> conditions[] =
    {{EXCLUDES_BARE, NULL}, {UNDECIDED_BARE, CANT_MEET("A")}};

  for(const char* value : values)
  {
    for(const auto& condition : conditions)
    {
      std::string src = std::string(bare_decls) +
        "class C[A: Any #read, P: #read, Z]\n"
        "  fun f(x: A box, c: Bool, m: M[A box]) =>\n    " + value;
      src.replace(src.find("COND"), 4, std::string("(A, Z) <: (P, ") +
        condition.first + ")");
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(error_or_compile(src, condition.second));
    }
  }
}


// A constraint can be too large to check as a whole. ponyc still finds what it
// can't decide about the types that the constraint requires, in each order. And
// a large constraint that it can decide isn't an error.
TEST_F(CapSeriesTest, ValueLeavesIftypeWithLargeConstraint)
{
  std::string traits;
  std::string provides;
  std::string unions;

  for(int i = 0; i < 45; i++)
  {
    std::string a = "T" + std::to_string(2 * i);
    std::string b = "T" + std::to_string((2 * i) + 1);
    traits += "trait " + a + "\ntrait " + b + "\n";
    provides += ((i > 0) ? " & " : "") + a + " & " + b;
    unions += ((i > 0) ? " & (" : "(") + a + " val | " + b + " val)";
  }

  // Another constraint that ponyc can't decide.
  std::string other =
    "(Pair[P, Grow[Grow[U8]] val] val & HasPair[P, LoopI val] val)";

  std::string decls = bare_decls;
  decls.replace(decls.find("class Pair[X, Y]\n"), 17,
    "class Pair[X, Y] is (" + provides + ")\n");

  const std::pair<std::string, bool> cases[] =
  {
    {"(" UNDECIDED_BARE " & " + unions + ")", true},
    {"(" + unions + " & " UNDECIDED_BARE ")", true},
    {"(Pair[P, U8] val & HasPair[P, U8] val & " + unions + ")", false},
    {"(" + unions + " & HasPair[P, U8] val & Pair[P, U8] val)", false},
    // The undecided part is in an alias, or in each member of a union.
    {"(Al[P] & " + unions + ")", true},
    {"((" UNDECIDED_BARE " | " + other + ") & " + unions + ")", true},
    {"(" + unions + " & (" UNDECIDED_BARE " | " + other + "))", true},
    {"((" UNDECIDED_BARE " | K val) & " + unions + ")", false}
  };

  for(const auto& c : cases)
  {
    std::string src = decls + traits +
      "type Al[X] is (Pair[X, Grow[U8] val] val & HasPair[X, LoopI val] val)\n"
      "class C[A: Any #read, P: Any #read, Z: " + c.first + "]\n"
      "  fun f(x: A) =>\n"
      "    let r = iftype A <: P then consume x else None end";
    SCOPED_TRACE(c.first);
    TearDown();
    SetUp();
    DO(error_or_compile(src, c.second ? CANT_MEET("A") : NULL));
  }

  // The constraint of the value has more combinations than ponyc works out.
  std::string src = decls + traits +
    "class C[P: (" + unions + "), A: (P & Any val)]\n"
    "  fun f(x: A) =>\n"
    "    let r";
  TearDown();
  SetUp();
  TEST_COMPILE((src + ": (I val | None) =\n"
    "      iftype A <: I val then x else None end").c_str());
  TearDown();
  SetUp();
  TEST_ERRORS_1((src + " = iftype A <: I val then x else None end").c_str(),
    "the type of this value outside the iftype is too large to work out");
}


// Outside the iftype, a G[P] is a G[P] if P can only be a val, and an I if not.
TEST_F(CapSeriesTest, ValueLeavesIftypeWithUndecidedTypeArgument)
{
  static const char* const excludes =
    "((K val | K2 ref) & (K val | LoopI ref))";
  static const char* const allows =
    "((K val | Grow[U8] ref) & (K val | Grow[U8] ref))";
  static const char* const undecided =
    "((K val | Grow[U8] ref) & (K val | LoopI ref))";

  static const struct
  {
    const char* constraint;
    const char* type;
    const char* body;

    // The type in the error, or NULL if it compiles.
    const char* error;
  } cases[] =
  {
    {excludes, "G[P]", "let r = VALUE\n    let s: (G[P] | None) = consume r",
      NULL},
    {allows, "G[P]", "let r = VALUE\n    let s: (I | None) = consume r",
      NULL},
    {undecided, "G[P]", "let r = VALUE", "G["},
    {undecided, "G[P]", "let r: (I | None) = VALUE", NULL},
    {undecided, "G[P]", "W.one(VALUE)", "G["},
    {undecided, "Box[G[P]]", "let r = VALUE", "G["},
    {undecided, "RG[P]", "let r = VALUE", "RG["},
    {undecided, "QI[P]", "let r = VALUE", "TI["},
    {undecided, "QI2[P]", "let r = VALUE", "TI["},
    {excludes, "QI2[P]", "let r = VALUE", NULL},
    {undecided, "{(G[P])} val", "let r = VALUE", "G["},
    {undecided, "{(GA[P])} val", "let r = VALUE", "GA["}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_decls) +
      "type GA[X: Any val] is G[X]\n"
      "type RG[X: Any val] is (K | Box[RG[X]] | G[X])\n"
      "trait val TrV\n"
      "trait TI[X: Any val]\n"
      "class QI[X: TrV val] is TI[X]\n"
      "trait Mid[X: TrV val] is TI[X]\n"
      "class QI2[X: TrV val] is Mid[X]\n"
      "primitive Make\n"
      "  fun apply[X](): X ? => error\n"
      "class C[P: " + c.constraint + "]\n  fun f() ? =>\n    " + c.body;
    std::string type = c.type;
    const char* condition = (type.compare(0, 2, "QI") == 0) ? "TrV val" :
      "Any val";
    std::string value = std::string("iftype P <: ") + condition +
      " then Make[" + type + "]()? else None end";
    src.replace(src.find("VALUE"), 5, value);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
      continue;
    }

    std::string error = "ponyc can't tell if the type arguments of ";
    error += c.error;
    TEST_ERRORS_1(src.c_str(), error.c_str());
  }
}


// In an `&`, a value can be both types or not. If ponyc can't tell, it can't
// write the type. Another type that rules out both makes that irrelevant.
TEST_F(CapSeriesTest, ValueLeavesIftypeWithUndecidedOverlap)
{
  static const char* const overlap =
    "ponyc can't tell if a value can be both Grow[U8 val] box and LoopI box";

  static const struct
  {
    const char* constraint;
    const char* condition;
    const char* type;
    const char* error;
  } cases[] =
  {
    {"Any #read", "((K box | Grow[U8] box) & (K box | NoI box))",
      "(K box | None)", NULL},
    {"Any #read", "((K box | Grow[U8] box) & (K box | YesI box))",
      "(K box | Grow[U8] box | None)", NULL},
    {"Any #read", "((K box | Grow[U8] box) & (K box | LoopI box))", NULL,
      overlap},
    {"Any #read", "((K box | LoopI box) & (K box | Grow[U8] box))", NULL,
      "ponyc can't tell if a value can be both LoopI box and Grow[U8 val] box"},
    {"Any #read", "((K box | Grow[U8] box) & (K box | LoopI box) & K box)",
      "(K box | None)", NULL},
    {"K #read", "((K box | Grow[U8] box) & (K box | LoopI box))",
      "(K box | None)", NULL},
    // A union in the constraint limits the types.
    {"(Grow[U8] #read | NoI #read)", "Grow[U8] #read",
      "(Grow[U8] box | None)", NULL},
    {"(Grow[U8] #read | LoopI #read)", "Grow[U8] #read", NULL, overlap}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(bare_decls) + "class C[A: " + c.constraint +
      "]\n  fun f(a: A) =>\n"
      "    let r = iftype A <: " + c.condition + " then a else None end" +
      ((c.type != NULL) ? std::string("\n    let s: ") + c.type + " = r" : "");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(error_or_compile(src, c.error));
  }
}


// A union in the condition gives each of its types, so it doesn't matter if a
// value can have more than one of them.
TEST_F(CapSeriesTest, ValueLeavesIftypeWithUndecidedUnionMembers)
{
  std::string src = std::string(bare_decls) +
    "class C[A: Any #read]\n"
    "  fun f(a: A) =>\n"
    "    iftype A <: (Grow[U8] #read | LoopI #read) then\n"
    "      let g = {()(a): (Grow[U8] box | LoopI box) => a}\n"
    "    end";
  TEST_COMPILE(src.c_str());
}


// The error for a captured value says why that needs the type, and how to avoid
// it.
TEST_F(CapSeriesTest, CaptureWithUndecidedTypeErrorFrames)
{
  static const char* const captures[] =
  {
    "let g = {()(y) => None }",
    "let g = object let z: Any tag = consume y be go() => None end"
  };

  const char* errs[] = {CANT_MEET("A"), NULL};
  const char* frame[] = {"ponyc can't tell if this constraint can be met",
    "ponyc can't tell which type the value has there",
    "you can write the type of a lambda's capture",
    "assign the value to a variable that is declared outside the iftype", NULL};
  const char** frames[] = {frame, NULL};

  for(const char* capture : captures)
  {
    std::string src = std::string(bare_decls) +
      "class C[A: Any #read, P: #read, Z: " UNDECIDED_BARE "]\n"
      "  fun f(x: A) =>\n"
      "    iftype A <: P then\n"
      "      let y = consume box x\n"
      "      " + capture + "\n"
      "    end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
  }
}


// ponyc can't decide the type argument, and then not if a viewpoint of the
// value fits what it's written as. The type argument is the better reason.
TEST_F(CapSeriesTest, ViewpointWithUndecidedTypeArgument)
{
  std::string src = std::string(bare_decls) +
    "class C[A: Any #read, P: ((K val | Grow[U8] ref) & (K val | LoopI ref))]\n"
    "  fun f(x: box->A) =>\n"
    "    let r = iftype (A, P) <: (G[P] #any, Any val) then x else None end";
  TEST_ERRORS_1(src.c_str(), "ponyc can't tell if the type arguments of G[");
}


// A part that certainly isn't valid counts more than one that ponyc can't
// decide, in each order. Here the condition has no type outside, so A stays.
TEST_F(CapSeriesTest, InvalidPartCountsMoreThanUndecidedOne)
{
  static const char* const conditions[] =
    {"(G[P] #read | Impl[Q] #read)", "(Impl[Q] #read | G[P] #read)"};

  for(const char* condition : conditions)
  {
    std::string src = std::string(bare_decls) +
      "class C[A: Any #read,\n"
      "  P: ((K val | Grow[U8] ref) & (K val | LoopI ref)), Q: #read]\n"
      "  fun f(a: A) =>\n"
      "    let r = iftype (A, P, Q) <: (" + condition + ", Any val, Tr #read)\n"
      "      then a else None end\n"
      "    let s: (A | None) = r";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // Without the other type, the same G[P] is an error.
  TearDown();
  SetUp();
  std::string alone = std::string(bare_decls) +
    "class C[A: Any #read, P: ((K val | Grow[U8] ref) & (K val | LoopI ref))]\n"
    "  fun f(a: A) =>\n"
    "    let r = iftype (A, P) <: (G[P] #read, Any val) then a else None end";
  TEST_ERRORS_1(alone.c_str(), "ponyc can't tell if the type arguments of G[");

  // If nothing of the condition is left, A stays. If it allows each type, the
  // type comes from the constraint.
  const std::pair<const char*, const char*> left[] =
    {{"(G[P] #read & K #read)", "A"}, {"(G[P] val | #read)", "Any box"}};

  for(const auto& c : left)
  {
    TearDown();
    SetUp();
    std::string src = std::string(bare_decls) +
      "class C[A: Any #read,\n"
      "  P: ((K val | Grow[U8] ref) & (K val | LoopI ref))]\n"
      "  fun f(a: A) =>\n"
      "    let r = iftype (A, P) <: (" + c.first + ", Any val) then a\n"
      "      else None end\n"
      "    let s: (" + c.second + " | None) = r";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}


// The receiver is a B box outside the iftype, whatever P is. But there is only
// a value if something can meet the constraint of Z.
TEST_F(CapSeriesTest, BarePartialApplicationWithUndecidedReceiver)
{
  std::string src = std::string(bare_decls) +
    "primitive B\n"
    "  fun @g(n: U8): U8 => n\n"
    "class C[Q: B #read, P: #read, Z: $]\n"
    "  fun f(x: Q) =>\n"
    "    iftype Q <: P then\n"
    "      let y = consume box x\n"
    "      let g = y~g()\n"
    "    end";
  size_t pos = src.find('$');

  std::string allowed = src;
  allowed.replace(pos, 1, "Any #any");
  TEST_COMPILE(allowed.c_str());

  TearDown();
  SetUp();
  std::string excluded = src;
  excluded.replace(pos, 1, EXCLUDES_BARE);
  TEST_COMPILE(excluded.c_str());

  TearDown();
  SetUp();
  std::string undecided = src;
  undecided.replace(pos, 1, UNDECIDED_BARE);
  const char* errs[] = {CANT_MEET("Q"), NULL};
  const char* frame[] = {"ponyc can't tell if this constraint can be met",
    "can't partially apply 'g', because ponyc can't tell which type its "
    "receiver has outside the iftype",
    "assign the value to a variable that is declared outside the iftype", NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(undecided.c_str(), "expr", errs, frames));
}


// `A ref` is the same type as `A` only if every type argument is a `ref`. So
// nothing may fit the `&`, whatever the other type parameters are.
TEST_F(CapSeriesTest, ExplicitCapWithClassAndOpenTraitInConstraint)
{
  static const char* const decls =
    "interface Has[X]\n"
    "  fun item(): X\n"
    "trait Tr[X]\n"
    "  fun tr(): X\n"
    "class Other\n"
    "class Empty\n"
    "class Item\n"
    "  fun item(): U8 => 0\n"
    "class RefItem\n"
    "  fun ref item(): U8 => 0\n"
    "class GenItem[X]\n"
    "  fun item(): X => item()\n"
    "class ImplTr is Tr[U8]\n"
    "  fun tr(): U8 => 0\n"
    "type AnyHas[X] is Has[X] val\n";

  static const struct
  {
    const char* typeparams;
    bool always_ref;
  } cases[] =
  {
    // The class has no such method.
    {"D: Any val, A: ((Empty val & Has[D] val) | Other ref)", true},
    {"D: Any val, A: ((Empty val & AnyHas[D]) | Other ref)", true},
    {"D: Any val, E: Has[D] val, A: ((Empty val & E) | Other ref)", true},
    {"A: ((Empty val & Has[A] val) | Other ref)", true},
    // The method needs another receiver.
    {"D: Any val, A: ((RefItem val & Has[D] val) | Other ref)", true},
    // D can be a U8.
    {"D: Any val, A: ((Item val & Has[D] val) | Other ref)", false},
    {"D: Any val, A: ((ImplTr val & Tr[D] val) | Other ref)", false},
    {"D: Any val, A: ((GenItem[D] val & Has[U8] val) | Other ref)", false},
    {"D: Any val, A: ((GenItem[D] val & Has[D] val) | Other ref)", false},
    // D can't be a U8.
    {"D: String val, A: ((Item val & Has[D] val) | Other ref)", true},
    {"D: String val, A: ((ImplTr val & Tr[D] val) | Other ref)", true}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.typeparams);
    TearDown();
    SetUp();
    std::string src = std::string(decls) + "class C[" + c.typeparams + "]\n"
      "  fun f(x: A ref): A => x";

    if(c.always_ref)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

// Definitions in which C0 is a T0[Dog val] only if the guard of T0 never holds.
// Each of the `count` guards holds only if the next one never does, and the last
// one never holds.
static std::string nested_guards(size_t count)
{
  std::string src =
    "interface Named\n"
    "  fun name(): U8\n"
    "class val Dog\n"
    "  new val create() => None\n"
    "  fun name(): U8 => 1\n";

  for(size_t i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    bool last = (i + 1) == count;

    // A Sink[Dog val] takes a Dog, and the last Puts takes any Named.
    src += "interface val Puts" + n + "\n"
      "  fun box put(t: " + (last ? "Named" : "Dog") + " val)\n" +
      (last ? "" : "  fun box next(): T" + next + "[Dog val] val\n") +
      "class val Sink" + n + "[X: Named val]\n"
      "  fun box put(t: X) => None\n" +
      (last ? "" : "  fun box next(): C" + next + " val => C" + next + "\n") +
      "interface val T" + n + "[Z: Named val]\n"
      "  fun f[M: Z, N: Any val](): (U8 | String)\n"
      "  fun f[M: Z, N: Any val](): U8 iftype N <: Sink" + n + "[M] val and "
        "N <: Puts" + n + " val\n"
      "primitive C" + n + "\n"
      "  fun f[M: Dog val, N: Any val](): (U8 | String) => \"s\"\n";
  }

  return src;
}

// To decide whether a K can be a HasA[D], ponyc compares each Sink with its
// Puts, each inside the comparison before it.
TEST_F(CapSeriesTest, ExplicitCapWithNestedGuardsInConstraint)
{
  const char* user =
    "class Other\n"
    "interface HasA[X: Any val]\n"
    "  fun a(): X\n"
    "  fun b(): T0[Dog val] val\n"
    "class K\n"
    "  fun a(): U8 => 0\n"
    "  fun b(): C0 val => C0\n"
    "class P[D: Any val, A: ((K val & HasA[D] val) | Other ref)]\n"
    "  fun f(x: A ref): A => x\n";

  // With an even count, the guard of T0 holds for some types, so K is no HasA[D]
  // and each A is a ref.
  for(size_t count = 1; count <= 5; count++)
  {
    SCOPED_TRACE(count);
    TearDown();
    SetUp();
    std::string src = nested_guards(count) + user;

    if((count % 2) == 0)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }

  // All these comparisons together have one limit on their depth.
  TearDown();
  SetUp();
  std::string src = nested_guards(50) + user;
  TEST_ERRORS_1(src.c_str(), "can't apply capability 'ref' to type parameter "
    "'A' because ponyc can't tell which capabilities its constraint allows");
}

TEST_F(CapSeriesTest, NestedGuardsAtDepthLimitInEachOrder)
{
  const char* t0 = "  fun a(): T0[Dog val] val\n";
  const char* t0_or_c0 = "  fun a(): (T0[Dog val] val | C0 val)\n";
  const char* t2 = "  fun b(): T2[Dog val] val\n";
  auto accepts = [&](size_t count, std::string methods)
  {
    TearDown();
    SetUp();
    std::string src = nested_guards(count) +
      "interface I\n" + methods +
      "class K\n"
      "  fun a(): C0 val => C0\n"
      "  fun b(): C2 val => C2\n"
      "class P\n"
      "  fun f(x: K val): I val => x\n";
    test_compile_or_error(src.c_str(), "expr");
    return program != NULL;
  };

  // With an odd count, each C is a T. The check of T0 goes two guards deeper than
  // the one of T2, so there is a count for which only T0 reaches the limit. The
  // C0 in the union makes that result unimportant. T2 has an answer, also when
  // the check of T0 has looked at the same guards before.
  size_t count = 3;

  while(accepts(count, t0))
  {
    count += 2;
    ASSERT_LT(count, (size_t)100);
  }

  ASSERT_TRUE(accepts(count, t2));
  ASSERT_TRUE(accepts(count, std::string(t2) + t0_or_c0));
  ASSERT_TRUE(accepts(count, std::string(t0_or_c0) + t2));
}

TEST_F(CapSeriesTest, ExplicitCapWithConstraintOverWorkLimit)
{
  std::string traits;
  std::string constraint;

  for(int i = 0; i < 250; i++)
  {
    std::string name = "Tr" + std::to_string(i);
    traits += "trait " + name + "\n";
    constraint += ((i > 0) ? " & " : "") + name + " val";
  }

  std::string src = traits + "class C[A: (" + constraint + ")]\n"
    "  fun f(x: A val) => None";

  TEST_ERRORS_1(src.c_str(),
    "can't apply capability 'val' to type parameter 'A' because ponyc can't "
    "tell which capabilities its constraint allows");
}

// Aliases of nested Box types. The last one nests 2^count levels deep, because
// each alias uses the one before it twice.
static std::string nested_box_aliases(const char* name, int count)
{
  std::string src = std::string("type ") + name + "0[X] is Box[X]\n";

  for(int i = 1; i <= count; i++)
  {
    std::string before = name + std::to_string(i - 1);
    src += std::string("type ") + name + std::to_string(i) + "[X] is " +
      before + "[" + before + "[X]]\n";
  }

  return src;
}

TEST_F(CapSeriesTest, ExplicitCapWithNestedClassesUpToDepthLimit)
{
  // The two Box types differ only in the innermost type argument, so no type is
  // both of them, and `B` can only be a `U8 val`. ponyc has to get to the
  // innermost type argument to know that.
  auto src = [](int count)
  {
    std::string n = std::to_string(count);
    return "class Box[X]\n" + nested_box_aliases("A", count) +
      nested_box_aliases("V", count) +
      "primitive P\n"
      "  fun f[K: Any #any, B: ((Box[A" + n + "[(K, U8)]] ref & "
        "Box[V" + n + "[(K, U8, U8)]] ref) | U8 val)](x: B val) => None\n";
  };

  TEST_COMPILE(src(9).c_str());

  TearDown();
  SetUp();
  TEST_ERRORS_1(src(10).c_str(),
    "can't apply capability 'val' to type parameter 'B' because ponyc can't "
    "tell which capabilities its constraint allows");
}

TEST_F(CapSeriesTest, ExplicitCapWithNestedMembersUpToDepthLimit)
{
  auto src = [](int levels)
  {
    std::string type = "K";

    for(int i = 0; i < levels; i++)
      type = "(" + type + (((i % 2) == 0) ? " | None)" : " & Any)");

    return "primitive P\n"
      "  fun f[K: Any #share, B: " + type + "](x: B val) => None\n";
  };

  TEST_COMPILE(src(60).c_str());

  TearDown();
  SetUp();
  TEST_ERRORS_1(src(1000).c_str(),
    "can't apply capability 'val' to type parameter 'B' because ponyc can't "
    "tell which capabilities its constraint allows");
}

// An `A box` is only valid if A can't be a bare type. Here A can be one if a
// value can be both a `C` and an `I`, so ponyc compares `C.f` with `I.f`. If
// these have an `A box` in their signatures too, they only match if that type
// is valid. That is what ponyc is trying to find out, so it can't tell.
TEST_F(CapSeriesTest, BareTypeCheckThatNeedsItsOwnAnswer)
{
  static const char* const allows =
    "its constraint allows bare types; only 'val' is allowed here";
  static const char* const undecided =
    "ponyc can't tell if the constraints on it allow bare types";

  // `f` has the same type parameters in C and in I. `in_class` and
  // `in_interface` are the rest of its signature. `or_type` is another type
  // that B can be, and `more` is another type parameter.
  static const struct
  {
    const char* or_type;
    const char* more;
    const char* in_class;
    const char* in_interface;
    const char* error;
    size_t error_count;
  } cases[] =
  {
    {"", "", "(x: A box): None", "(x: A box): None", undecided, 2},
    {"", "", "(): (A box | None)", "(): (A box | None)", undecided, 2},
    {"", "", "(x: Box[A box]): None", "(x: Box[A box]): None", undecided, 2},
    {"", "", "(x: Boxed[A]): None", "(x: Boxed[A]): None", undecided, 2},
    {"", ", D: Box[A box] #read", "(x: D): None", "(x: D): None", undecided, 2},

    // Only one of the two methods has an `A box`.
    {"", "", "(x: (A box | A val)): None", "(x: A val): None", undecided, 1},
    {"", "", "(): None", "(): (A box | None)", undecided, 1},

    // B can be a String, whatever A is. So A can be a bare type.
    {" | String", "", "(x: A box): None", "(x: A box): None", allows, 2},

    // D is only possible if A is a `String val`, so A can't be a bare type.
    {"", ", D: (Box[A] & Box[String val])", "(x: A box): None",
      "(x: A box): None", NULL, 0},

    // An `A val` and an `A` are also valid if A is a bare type.
    {"", "", "(x: A val): None", "(x: A val): None", NULL, 0},
    {"", "", "(x: A): None", "(x: A): None", NULL, 0}
  };

  for(const auto& c : cases)
  {
    // With `C[A]`, could_overlap compares the two methods. With a C that has no
    // type parameter, the subtype check compares them.
    for(bool generic : {true, false})
    {
      for(bool class_first : {true, false})
      {
        std::string tps = std::string("[A, B: (((") +
          (generic ? "C[A]" : "C") + " val | Box[A]) & "
          "(I val | Box[String val]))" + c.or_type + ")" + c.more + "]";
        std::string cls = std::string("class val C") + (generic ? "[X]" : "") +
          "\n  fun f" + tps + c.in_class + " => None\n";
        std::string iface = "interface val I\n  fun f" + tps +
          c.in_interface + "\n";
        std::string src = "class Box[X]\ntype Boxed[X] is X box\n" +
          (class_first ? (cls + iface) : (iface + cls));
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(c.error == NULL)
        {
          DO(test_compile(src.c_str(), "expr"));
        } else {
          const char* errs[] =
            {c.error, (c.error_count == 2) ? c.error : NULL, NULL};
          DO(test_expected_errors(src.c_str(), "expr", errs));
        }
      }
    }
  }
}


// To find out if a value can be both a `P` and a `Q`, ponyc compares `P.m` with
// `Q.m`. These have no `A box`, but they only match if a `C` is an `I`, and the
// methods of those two have one.
TEST_F(CapSeriesTest, BareTypeCheckThatNeedsItsOwnAnswerForAnotherMethod)
{
  const char* src =
    "class Box[X]\n"
    "class val P\n"
    "  fun m(x: I val): None => None\n"
    "interface val Q\n"
    "  fun m(x: C val): None\n"
    "class val C\n"
    "  fun f[A, B: ((P val | Box[A]) & (Q val | Box[String val]))](x: A box)\n"
    "    : None\n"
    "  =>\n"
    "    None\n"
    "interface val I\n"
    "  fun f[A, B: ((P val | Box[A]) & (Q val | Box[String val]))](x: A box)\n"
    "    : None";
  const char* undecided =
    "ponyc can't tell if the constraints on it allow bare types";
  const char* errs[] = {undecided, undecided, NULL};
  DO(test_expected_errors(src, "expr", errs));
}


// An `A val` is valid even if A is a bare type. So ponyc can compare `C.f` with
// `I.f`, and the error for the `A box` in `g` is that A can be a bare type, not
// that ponyc can't tell.
TEST_F(CapSeriesTest, BareTypeCheckThatComparesAnotherCapability)
{
  const char* src =
    "class Box[X]\n"
    "class val C[A, B: ((C[A, B] val | Box[A]) & (I val | Box[String val]))]\n"
    "  fun f(x: (A val | None)): None => None\n"
    "  fun g(x: A box): None => None\n"
    "interface val I\n"
    "  fun f(x: None): None";
  const char* errs[] =
    {"its constraint allows bare types; only 'val' is allowed here", NULL};
  DO(test_expected_errors(src, "expr", errs));
}


// The methods that ponyc compares have a `D box`, and that doesn't depend on
// whether A can be a bare type. So the error for the `A box` in `g` is that A
// can be one.
TEST_F(CapSeriesTest, BareTypeCheckThatComparesAnotherTypeParameter)
{
  for(bool generic : {true, false})
  {
    std::string src = std::string("class Box[X]\nclass val C") +
      (generic ? "[X]" : "") + "\n"
      "  fun f[D: Box[U8] #read](x: D box): None => None\n"
      "  fun g[A, B: ((" + (generic ? "C[A]" : "C") + " val | Box[A]) & "
      "(I val | Box[String val]))](x: A box): None => None\n"
      "interface val I\n"
      "  fun f[D: Box[U8] #read](x: D box): None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] =
      {"its constraint allows bare types; only 'val' is allowed here", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}


// These compile. Either no type in the methods needs a check for bare types, or
// that check has an answer that doesn't depend on a match of the two methods.
TEST_F(CapSeriesTest, BareTypeCheckThatMeetsItsOwnTypeAndHasAnAnswer)
{
  for(const char* src : {
    // A `None` is never a `U8`, so a C2 is never an I2.
    "class Box[X]\n"
    "class val C2[A, B: ((C2[A, B] val | Box[A]) & (I2 val | "
    "Box[String val]))]\n"
    "  new val create() => None\n"
    "  fun f(): (A box | None) => None\n"
    "interface val I2\n"
    "  fun f(): U8\n"
    "class User\n"
    "  fun g(c: C2[String, Box[String]]): (String box | None) => c.f()",

    // A `B val` is always valid.
    "interface val Cmp[T]\n"
    "  fun cmp[B: (T & Cmp[T] val)](x: B val): Bool\n"
    "class val N is Cmp[N]\n"
    "  fun cmp[B: (N & Cmp[N] val)](x: B val): Bool => true",

    // No type in this constraint is a bare type, so A can't be one.
    "class Boxed\n"
    "class val C\n"
    "  fun f[A: ((C val | Boxed ref) & (I val | Boxed ref))](x: A ref): None\n"
    "  =>\n"
    "    None\n"
    "interface val I\n"
    "  fun f[A: ((C val | Boxed ref) & (I val | Boxed ref))](x: A ref): None"})
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "expr"));
  }
}


// ponyc limits the steps of a search for the capabilities of a type parameter.
// Such a search also needs the capabilities of the other type parameters in the
// constraint, and takes no steps for those that it already has. So each type
// parameter has its own count. With one count for all, their order would decide
// whether one of them goes over the limit.
TEST_F(CapSeriesTest, CapabilitiesDontDependOnTheOrderOfTypeParameters)
{
  static const struct
  {
    // The number of unions in the large constraint. The search for a type
    // parameter with 7 goes over the limit. With 6, it takes almost half of it.
    int unions;

    // The type parameters with the large constraint, and another one.
    std::vector<std::string> large;
    const char* other;
    const char* type;
    bool undecided;
  } cases[] =
  {
    // The steps for A, B and D together are over the limit.
    {6, {"A", "B", "D"}, "E: Foo[A, B, D] val", "E tag", false},

    // ponyc can't tell which capabilities A can have, but a `tag` is always
    // valid.
    {7, {"A"}, "B: A", "B tag", false},
    {7, {"A"}, "B: Foo[A, A, A] val", "B tag", false},
    {7, {"A"}, "B: (A & (X0 #read | Y0 #read))", "B tag", false},
    {7, {"A"}, "B: A", "B ref", true}
  };

  for(const auto& c : cases)
  {
    std::string types;
    std::string methods;
    std::string constraint = "(";

    for(int i = 0; i < c.unions; i++)
    {
      std::string n = std::to_string(i);
      types += "interface X" + n + "\n  fun x" + n + "() => None\n"
        "interface Y" + n + "\n  fun y" + n + "() => None\n";
      methods += "  fun x" + n + "() => None\n  fun y" + n + "() => None\n";
      constraint += "(X" + n + " #read | Y" + n + " #read) & ";
    }

    constraint += "(Big ref | (Big val & GrowTwo[U8] val)))";
    std::string large;

    for(const std::string& name : c.large)
      large += (large.empty() ? "" : ", ") + name + ": " + constraint;

    for(bool large_first : {false, true})
    {
      std::string src =
        "class W[X]\n"
        "interface GrowTwo[X]\n"
        "  fun f(): GrowTwo[W[X]]\n"
        "interface GrowThree[X]\n"
        "  fun f(): GrowThree[W[X]]\n"
        "class Foo[X, Y, Z]\n" +
        types +
        "class Big\n"
        "  fun f(): GrowThree[W[U8]] => f()\n" +
        methods +
        "class C[" + (large_first ? (large + ", " + c.other) :
          (std::string(c.other) + ", " + large)) + "]\n"
        "  fun f(x: " + c.type + ") => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.undecided)
      {
        const char* errs[] = {"ponyc can't tell which capabilities its "
          "constraint allows", NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      } else {
        DO(test_compile(src.c_str(), "expr"));
      }
    }
  }
}


// To solve one of these type parameters, ponyc needs the capabilities of all
// others. The answer can depend on the ones that it's solving already, so
// without a limit, the number of searches grows exponentially. All of these are
// valid, also those that need another one after the limit.
TEST_F(CapSeriesTest, CapabilitiesOfTypeParametersThatAllNameEachOther)
{
  const int count = 20;
  std::string typeparams;
  std::string methods;

  for(int i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    methods += "  fun f" + n + "(x: A" + n + " box) => None\n";
    typeparams += (i > 0) ? ", " : "";
    typeparams += "A" + std::to_string(i) + ": (";

    for(int j = 0; j < count; j++)
    {
      if(j == i)
        continue;

      typeparams += (j > ((i == 0) ? 1 : 0)) ? " & " : "";
      typeparams += "I[A" + std::to_string(j) + "] #read";
    }

    typeparams += ")";
  }

  std::string src =
    "interface I[X]\n"
    "  fun m() => None\n"
    "class C[" + typeparams + "]\n" + methods;
  SCOPED_TRACE(src);

  // This takes about a tenth of this work.
  subtype_work_limit_t outer = subtype_limit_work(100000000);
  test_compile(src.c_str(), "expr");
  ASSERT_FALSE(subtype_unlimit_work(outer));
  ASSERT_FALSE(HasFatalFailure());
}
