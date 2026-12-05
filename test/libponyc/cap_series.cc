#include <gtest/gtest.h>
#include <platform.h>

#include <type/cap.h>
#include <type/subtype.h>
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

// A type parameter in a nominal type's type arguments doesn't give the
// type's capability, so these behave as they do with a concrete argument.
TEST_F(CapSeriesTest, ConsumeViewOfNominalWithTypeParamArg)
{
  const char* src =
    "class B[Z]\n"
    "class G[Q]\n"
    "  fun box f(x: this->B[Q] iso) =>\n"
    "    let y = consume val x\n";

  TEST_COMPILE(src);
}

TEST_F(CapSeriesTest, ArrowOverNominalWithTypeParamArgMeetsConstraint)
{
  const char* src =
    "class B[Z]\n"
    "class HC[Y: B[Q] #share, Q]\n"
    "class G[Q]\n"
    "  fun box f() =>\n"
    "    let h = HC[this->B[Q] iso, Q]\n";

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
