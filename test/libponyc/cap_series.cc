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

