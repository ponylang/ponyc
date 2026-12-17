#include <gtest/gtest.h>
#include <platform.h>

#include <type/alias.h>
#include <type/cap.h>
#include <type/reify.h>
#include <type/safeto.h>
#include <type/sanitise.h>
#include <type/subtype.h>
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
{};


static const char* const class_a =
  "class A\n"
  "  var n: U64 = 0\n"
  "  new iso create() => None\n"
  "  fun ref set(v: U64) => n = v\n"
  "  fun box get(): U64 => n\n"
  "  fun val val_get(): U64 => n\n";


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
    "this capture is unsound");
}

TEST_F(CapSeriesTest, MatchViewAgainstSame_Ref_Trn)
{
  TEST_ERRORS_1(MATCH_VIEW_SRC("trn", "ref"),
    "this capture is unsound");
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
    "this capture is unsound");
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
    "this capture is unsound");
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
    "primitive G[K: Any #read, X: A trn]\n"
    "  fun g(x: K->X): None => H[K->X].f(consume x)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, ArrowTypeArgWithinSetConstraintAllowed)
{
  const char* src =
    "class A\n"
    "primitive H[T: A #read]\n"
    "  fun f(t: T): (T, T) => (t, t)\n"
    "primitive G[K: Any #read, X: A ref]\n"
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
    "primitive G[K: Any #read, L: Any #read, X: A trn]\n"
    "  fun g(x: K->L->X): None => H[K->L->X].f(consume x)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, ThisArrowOverArrowTypeArgOutsideSetConstraintRejected)
{
  const char* src =
    "trait A\n"
    "primitive H[T: A #read]\n"
    "  fun name(): String => \"\"\n"
    "class G[K: Any #read, X: A trn]\n"
    "  fun box g(): String => H[this->K->X].name()\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(CapSeriesTest, NestedArrowTypeArgWithinSetConstraintAllowed)
{
  const char* src =
    "trait A\n"
    "primitive H[T: A #read]\n"
    "  fun f(t: T): (T, T) => (t, t)\n"
    "primitive G[K: Any #read, L: Any #read, X: A ref]\n"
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

  TEST_ERRORS_2(src, "argument not assignable to parameter",
    "cannot infer type of pa");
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
    "  fun f[X: Any #read](y: X->A iso): A val => consume val y\n";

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
    "class C[A: Any #read, T: (X trn | Y ref)]\n"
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
    "class C[A: Any #read, T: (X trn | Y ref)]\n"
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
    "class C[A: Any #read, T: (X trn | Y ref)]\n"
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

// A constraint states what a type argument can be, so it can't hold a
// change to a value's capability.
TEST_F(CapSeriesTest, AliasCapInConstraintRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso, U: Id[T] val](u: U) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in a constraint");
}

// The iftype condition is checked where it is written, and the error is
// reported once.
TEST_F(CapSeriesTest, AliasCapInIftypeConditionRejectedOnce)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #any, U: A #any](x: T) =>\n"
    "    iftype U <: (Id[T] tag | None) then None end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in an "
    "iftype condition");

  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_EQ(5u, errormsg->line);
  ASSERT_EQ(24u, errormsg->pos);
  ASSERT_NE((void*)NULL, errormsg->frame);
  ASSERT_STREQ("the capability would apply to type parameter 'T'",
    errormsg->frame->msg);
}

// An alias with no capability where it is used can still apply one: here
// TagId[T] is Id[T] tag.
TEST_F(CapSeriesTest, AliasCapFromAliasBodyInConstraintRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "type TagId[X] is Id[X] tag\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso, U: TagId[T]]() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in a constraint");
}

TEST_F(CapSeriesTest, AliasCapFromAliasBodyInIftypeConditionRejected)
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

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in an "
    "iftype condition");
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
    "can't specify a capability for an alias to a type parameter");

  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, errormsg->frame);
  ASSERT_STREQ("the capability would apply to type parameter 'A', and a "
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
    "can't specify a capability for an alias to a type parameter");

  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_EQ(3u, errormsg->line);
  ASSERT_EQ(21u, errormsg->pos);
  ASSERT_NE((void*)NULL, errormsg->frame);
  ASSERT_STREQ("the capability would apply to type parameter 'T', and a "
    "capability set can't change a type parameter's capability",
    errormsg->frame->msg);
}

// An alias capability equal to the type parameter's constraint is still a
// recorded change, so it is rejected in a constraint too.
TEST_F(CapSeriesTest, AliasSameCapInConstraintRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso, U: Id[T] iso]() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in a constraint");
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
    "trait T2[A] is T1[Id[A] tag]\n"
    "  fun foo(): U32 iftype A <: Any val\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src, "verify"));
}

// In generic code too, V[T] ref is box->(T ref), so a box method can return
// its field as one.
TEST_F(CapSeriesTest, AliasCapUnderViewOnTypeParamKeepsViewpoint)
{
  const char* src =
    "class A\n"
    "type V[X] is box->X\n"
    "class C[T: A val]\n"
    "  let f: T\n"
    "  new create(f': T) => f = f'\n"
    "  fun box get(): V[T] ref => f\n";

  TEST_COMPILE(src);
}

// With a type parameter on the viewpoint's left, the viewpoint stays for
// every type argument, so a val receiver's field can't come back as a ref.
TEST_F(CapSeriesTest, AliasCapUnderTypeParamViewNotRefForVal)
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

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(CapSeriesTest, AliasCapUnderTypeParamViewReadOnlyAllowed)
{
  const char* src =
    "type W[A, X] is A->X\n"
    "class Foo\n"
    "class Bar\n"
    "  var f: Foo ref = Foo\n"
    "primitive P\n"
    "  fun g[Y: Bar #read](y: Y) =>\n"
    "    let w: W[Y, Foo ref] box = y.f\n"
    "    let z: Y->Foo box = w\n";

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

// A viewpoint written in the alias body applies on top of the alias's
// capability: V[A val] ref is box->(A ref), which is A box.
TEST_F(CapSeriesTest, AliasCapUnderConcreteViewKeepsViewpoint)
{
  const char* src =
    "class A\n"
    "type V[X] is box->X\n"
    "primitive P\n"
    "  fun f(a: V[A val] ref): A box => a\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, AliasCapUnderConcreteViewIsNotRef)
{
  const char* src =
    "class A\n"
    "type V[X] is box->X\n"
    "primitive P\n"
    "  fun f(a: V[A val] ref): A ref => a\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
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

// An alias nested in another alias still applies its capability to the type
// parameter, so it is rejected in a constraint and an iftype condition.
TEST_F(CapSeriesTest, NestedAliasCapInConstraintRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "type Wrap[X] is (Id[X] val | None)\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A iso, U: Wrap[T]](u: U) => None\n";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in a "
    "constraint");
}

TEST_F(CapSeriesTest, NestedAliasCapInIftypeConditionRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "type Wrap[X] is (Id[X] val | None)\n"
    "class A\n"
    "primitive P\n"
    "  fun f[T: A #any, U: A #any]() =>\n"
    "    iftype U <: Wrap[T] then None end\n";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in an "
    "iftype condition");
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

// A receiver check builds the capability it needs on the alias's unfolded
// type, so a viewpoint in the alias doesn't weaken it.
TEST_F(CapSeriesTest, ReceiverCheckThroughAliasNeedsRef)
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

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

// A method guard gets the iftype wording, naming the guard.
TEST_F(CapSeriesTest, AliasCapInMethodGuardRejected)
{
  const char* src =
    "type Id[X] is X\n"
    "trait T1[R, Q]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype R <: (Id[Q] val | None) => 1\n";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in an "
    "iftype guard");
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

// Without a written capability, the note says where the capability comes
// from.
TEST_F(CapSeriesTest, AliasBodyCapInConstraintNamesDefinition)
{
  const char* src =
    "type Id[X] is X\n"
    "type W[X] is Id[X] val\n"
    "primitive P\n"
    "  fun f[T, U: W[T]]() => None\n";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter in a "
    "constraint");

  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, errormsg->frame);
  ASSERT_STREQ("the alias's definition gives type parameter 'T' a capability",
    errormsg->frame->msg);
}

// The constraint check reaches a type parameter however deeply aliases nest.
static std::string deep_alias(int levels)
{
  std::string t = "W";

  for(int i = 0; i < levels; i++)
    t = "L[" + t + "]";

  return t;
}

TEST_F(CapSeriesTest, DeeplyNestedAliasCapInConstraintRejected)
{
  std::string src =
    "type L[X] is (X | None)\n"
    "primitive C\n"
    "  fun go[W: Any #any, V: " + deep_alias(20) + " val]() => None\n";

  TEST_ERRORS_1(src.c_str(),
    "can't specify a capability for an alias to a type parameter in a "
    "constraint");
}

// A type alias's capability on a tuple type argument applies to each
// element, as any recorded change does. A tuple written in the alias body
// keeps its elements' capabilities.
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

TEST_F(CapSeriesTest, AliasCapOnTupleInAliasBodyLeavesElements)
{
  const char* src =
    "class Foo\n"
    "type P is ((Foo ref, Foo ref) | None)\n"
    "primitive Q\n"
    "  fun g(f: Foo ref): P val => (f, f)\n";

  TEST_COMPILE(src);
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

  type_convert(s_type, CAPENTRY_ALIAS, TK_ISO, TK_ISO, TK_NONE, TK_NONE,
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
    "type Aliased[X: Any #any] is X!\n"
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
    "type Aliased[X: Any #any] is X!\n"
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
  ASSERT_TRUE(cap_series_replay_split(t, TK_TRN, TK_NONE, caps, ephs, &count));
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

  ast_free_unattached(split);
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

  ast_free_unattached(u_split);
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
      ASSERT_EQ(TK_ISO, type_cap(elem));
      ASSERT_EQ(mods[m], type_eph(elem));
    }

    ast_free_unattached(split);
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

  ast_t* resolved = typeparam_upper(u_param);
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

  ast_t* resolved_v = typeparam_upper(v_param);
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

// Casting with `as` preserves aliasing on trailing-view types and strips
// ephemeral in the cap series.
TEST_F(CapSeriesTest, AsCastPreservesAliasedTrailingViewAndStripsEph)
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

// Casting an unconsumed value to a union containing an aliased type parameter
// branch and Eph[iso->Holder ref] runs AS_LEAF_STRIP_EPHEMERAL and rejects the
// capture.
TEST_F(CapSeriesTest, AsCastStripEphTrailingViewUnconsumedRejected)
{
  const char* bad_strip =
    "class A\n"
    "class B\n"
    "class Holder\n"
    "type Eph[X: Any #any] is X^\n"
    "primitive P\n"
    "  fun unconsumed_strip_nom[T: A #any](x: (T! | B box | None)):\n"
    "    (T! | B box | Eph[iso->Holder ref]) ? =>\n"
    "    x as (T! | B box | Eph[iso->Holder ref])\n";

  TEST_ERRORS_1(bad_strip, "this capture is unsound");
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

    ast_t* applied = typeparam_apply_series(u_unflat, from_a);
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
    ASSERT_TRUE(cap_series_replay_split(n, TK_REF, TK_NONE, caps, ephs,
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
  ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(t_unk, NULL));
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
  ast_t* upper = typeparam_upper(viewed_aliased);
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

// sanitise_type strips trailing ephemeral on a trailing-view type parameter
// while preserving aliasing, and sanitise_keep_ephemerality restores it.
TEST_F(CapSeriesTest, SanitiseTypeStripsTrailingViewEphemeral)
{
  const char* base =
    "class Holder\n"
    "primitive P\n"
    "  fun f[T: Holder #read](a: T) => None\n";

  TEST_COMPILE(base);

  ast_t* t = ast_dup(type_of("a"));
  type_view(t, CAPENTRY_VIEW_UPPER, TK_VAL, TK_NONE, TK_ISO, TK_EPHEMERAL,
    TK_NONE, t);

  // Ephemeral trailing-view T (iso^->T): sanitise_type strips ^ on ref replay.
  ast_t* clean = sanitise_type(t, &opt);
  type_set_start_cap(clean, TK_CAP_READ);
  token_id c = TK_NONE, e = TK_NONE;
  ASSERT_TRUE(cap_series_replay(clean, TK_REF, TK_NONE, &c, &e));
  ASSERT_EQ(TK_ISO, c);
  ASSERT_EQ(TK_NONE, e);

  // sanitise_keep_ephemerality restores the original trailing entries.
  ast_t* kept = sanitise_type(t, &opt);
  sanitise_keep_ephemerality(kept, t);
  type_set_start_cap(kept, TK_CAP_READ);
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
  ast_free_unattached(clean);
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
  // Concrete trailing-view match captures require consuming when a tracking
  // capability is unaliased.
  const char* match_ok =
    "class A\n"
    "class Holder\n"
    "type IsoH is iso->Holder ref\n"
    "type BoxH is box->Holder ref\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun ok_iso_consume(x: IsoH): (Holder tag | A iso) =>\n"
    "    match consume x\n"
    "    | let y: (Holder tag | A iso) => consume y\n"
    "    end\n"
    "  fun ok_box_consume(x: BoxH): (Holder box | A iso) =>\n"
    "    let x2 = x\n"
    "    match consume x2\n"
    "    | let y: (Holder box | A iso) => consume y\n"
    "    end\n"
    "  fun ok_cap_aliased(x: IsoH): Aliased[IsoH] =>\n"
    "    match x\n"
    "    | let y: Aliased[IsoH] => y\n"
    "    end\n";

  TEST_COMPILE(match_ok);

  const char* match_bad =
    "class A\n"
    "class Holder\n"
    "type IsoH is iso->Holder ref\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun bad_unconsumed(x: IsoH): (Holder tag | A iso) =>\n"
    "    match x\n"
    "    | let y: (Holder tag | A iso) => consume y\n"
    "    end\n"
    "  fun bad_aliased(x: Aliased[IsoH]): (Holder tag | A iso) =>\n"
    "    match consume x\n"
    "    | let y: (Holder tag | A iso) => consume y\n"
    "    end\n"
    "  fun bad_capture(x: A box): (A box | IsoH) =>\n"
    "    match x\n"
    "    | let y: (A box | IsoH) => consume y\n"
    "    end\n";

  TEST_ERRORS_3(match_bad,
    "this capture is unsound",
    "this capture is unsound",
    "this capture is unsound");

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
    ASSERT_TRUE(viewpoint_possible_caps(t_iso, caps, ephs, &count));
    ASSERT_EQ(2, count);

    bool is_concrete = true;
    ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(t_iso, &is_concrete));
    ASSERT_FALSE(is_concrete);

    is_concrete = false;
    ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(n_iso_eph, &is_concrete));
    ASSERT_TRUE(is_concrete);

    ASSERT_FALSE(viewpoint_left_is_ephemeral_isolated(u_box, NULL));
    ast_t* t_iso_a = alias(t_iso, &opt);
    ASSERT_FALSE(viewpoint_left_is_ephemeral_isolated(t_iso_a, NULL));
    ast_free_unattached(t_iso_a);

    ASSERT_TRUE(viewpoint_arrow_left_can_pass_mutable(t_iso, false, &opt));
    ASSERT_FALSE(viewpoint_arrow_left_can_pass_mutable(t_iso, true, &opt));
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
    ASSERT_EQ((void*)NULL, low_tp);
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
    ASSERT_EQ(TK_EPHEMERAL, type_eph(ast_childidx(ext_non, 1)));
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
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt_tarr)));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(ast_child(vt_tarr))));
    ast_free_unattached(vt_tarr);
    ast_free_unattached(tup_arr);
    ast_free_unattached(trn_arr);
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

  // chain_type on trailing-view types: iso^ + fun val/trn/iso/tag and
  // trn^ + fun box/val/trn.
  {
    ast_t* c_val = chain_type(t_iso, TK_VAL, false, t_iso, &opt);
    ASSERT_EQ(TK_VAL, type_cap(c_val));
    ASSERT_FALSE(cap_series_ends_in_view(c_val));
    ast_free_unattached(c_val);

    ast_t* c_val_rec = chain_type(t_iso, TK_VAL, true, t_iso, &opt);
    ASSERT_TRUE(cap_series_ends_in_view(c_val_rec));
    ast_free_unattached(c_val_rec);

    ast_t* c_tag = chain_type(t_iso, TK_TAG, false, t_iso, &opt);
    ASSERT_TRUE(cap_series_ends_in_view(c_tag));
    ast_free_unattached(c_tag);

    ast_t* c_iso = chain_type(t_iso, TK_ISO, false, t_iso, &opt);
    ASSERT_EQ(TK_TAG, type_cap(c_iso));
    ASSERT_TRUE(cap_series_can_be_aliased(c_iso));
    ast_free_unattached(c_iso);

    // Concrete iso^->Holder ref chained with fun trn converts to trn, not tag.
    ast_t* c_iso_trn = chain_type(n_iso_eph, TK_TRN, false, n_iso_eph, &opt);
    ASSERT_EQ(TK_TRN, type_cap(c_iso_trn));
    ASSERT_EQ(TK_NONE, type_eph(c_iso_trn));
    ASSERT_FALSE(cap_series_ends_in_view(c_iso_trn));
    ast_free_unattached(c_iso_trn);

    ast_t* c_trn_box = chain_type(t_trn, TK_BOX, false, t_trn, &opt);
    ASSERT_TRUE(cap_series_ends_in_view(c_trn_box));
    ast_free_unattached(c_trn_box);

    ast_t* c_trn_val = chain_type(t_trn, TK_VAL, false, t_trn, &opt);
    ASSERT_EQ(TK_VAL, type_cap(c_trn_val));
    ASSERT_FALSE(cap_series_ends_in_view(c_trn_val));
    ast_free_unattached(c_trn_val);

    ast_t* c_trn_trn = chain_type(t_trn, TK_TRN, false, t_trn, &opt);
    ASSERT_EQ(TK_BOX, type_cap(c_trn_trn));
    ASSERT_TRUE(cap_series_can_be_aliased(c_trn_trn));
    ast_free_unattached(c_trn_trn);
  }

  ast_free_unattached(n_iso_eph);
  ast_free_unattached(u_box);
  ast_free_unattached(t_box);
  ast_free_unattached(t_trn);
  ast_free_unattached(t_iso);
}

// cap_series_compare keeps TK_ALIASED when sub_eph is TK_EPHEMERAL, and match
// rejects capturing an aliased trailing-view type as iso.
TEST_F(CapSeriesTest, CapSeriesComparePreservesAliasedUnderSubEph)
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
  ASSERT_FALSE(cap_series_compare(sub, super, is_cap_sub_cap_bound,
    TK_EPHEMERAL, &fail));
  ASSERT_EQ(TK_REF, fail.k);
  ASSERT_EQ(TK_ISO, fail.sub_cap);
  ASSERT_EQ(TK_ALIASED, fail.sub_eph);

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
