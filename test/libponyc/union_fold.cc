#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include <ast/printbuf.h>
#include <type/alias.h>
#include <type/typealias.h>
#include <type/union_fold.h>

#include "util.h"


// Which members of a union count where code uses a value of it, and where a
// place holds one. See "Value-only union collapsing" and "Held-position
// ephemeral-member dropping" in
// design/language/unions-intersections-and-merging.md.

#define TEST_COMPILE(src) DO(test_compile(src, "verify"))
#define TEST_ERROR(src, err) \
  { const char* errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

static const char* const DECLARATIONS =
  "trait T\n"
  "class C is T\n"
  "  new create() => None\n"
  "class D\n"
  "class W[X]\n"
  "class BoxA[X: Any #any]\n"
  "class BoxB[X: Any #any]\n"
  "class BoxEphA[X: Any #any*]\n"
  "class BoxEphB[X: Any #any*]\n"
  "class GrowBare[X]\n"
  "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
  "interface LoopI\n"
  "  fun f(): LoopI\n"
  "interface GrowI1[X]\n"
  "  fun grow(): GrowI1[W[X]]\n"
  "interface GrowI2[X]\n"
  "  fun grow(): GrowI2[W[X]]\n"
  "type Rec is (None | Array[Rec])\n"
  "type RecR is (C ref | BoxA[RecR] tag)\n"
  "type RecSend is (C ref | C tag | BoxA[RecSend] tag)\n"
  "type RecSendTup is (None | ((C ref | C tag), BoxA[RecSendTup] tag))\n"
  "type RecA is (C ref | BoxA[RecA] tag)\n"
  "type RecB is (C ref | BoxB[RecB] tag)\n"
  "type RecIsoEph is (C iso^ | BoxEphA[RecIsoEph] val)\n"
  "type RecEphTup is (None | ((C iso^ | C val), BoxEphA[RecEphTup] val))\n"
  "type Rec1 is (C iso^ | BoxEphA[Rec1] val)\n"
  "type Rec2 is (C iso^ | BoxEphB[Rec2] val)\n"
  "type Two[X: Any #any, Y: Any #any] is (X | Y)\n"
  "type Three[X: Any #any, Y: Any #any, Z: Any #any] is (X | Y | Z)\n"
  "type Plain is (C ref | D val)\n"
  "type Plain2 is (C ref | BoxA[U8] val)\n"

  "type Outer is (RecR | D val)\n"
  "type Twice is (Plain | RecA)\n"
  "type E is C iso^\n"
  "type BoxTuple is ((C ref | C box), U8)\n"
  "type TupleOrAny is ((C ref, D ref) | Any tag)\n"
  "type AnyOrTuple is (Any tag | (C ref, D ref))\n"
  "type AnyOrC is (Any tag | C ref)\n"
  "type IsoVal is (C iso | C val)\n"
  "type IsoBox is (C iso | C box)\n"
  "type RefIso is (C ref | T iso)\n"
  "interface T1\n"
  "  fun a(): U8\n"
  "interface T2\n"
  "  fun a(): U8\n"
  "type Tuples[X, Y] is ((X, U8) | (Y, U8))\n"
  "type Over[X, Y] is (Tuples[X, Y] | (T1, U8))\n"

  // These come before the aliases that they name.
  "type Late3 is (Late2 | D val)\n"
  "type Late1 is (C ref | C tag)\n"
  "type Late2 is (Late1 | BoxA[U8] val)\n"
  "type LateUndecided3 is (LateUndecided2 | D val)\n"
  "type LateUndecided1 is (GrowBare[U8] val | LoopI val)\n"
  "type LateUndecided2 is (LateUndecided1 | BoxA[U8] val)\n";

// A method of a class. `error` is NULL if it compiles.
struct method_case_t
{
  const char* method;
  const char* error;
};

// A method with the parameters `params` and the body `body`, which gives a
// local `y` the type `type`.
struct local_case_t
{
  const char* params;
  const char* body;
  const char* type;
};

class UnionFoldTest : public PassTest
{
protected:
  static std::string with_types(const std::string& method)
  {
    return
      "class C\n"
      "  fun tag id() => None\n"
      "  fun ref n[A: Any val](x: U8, z: U8 = 1) => None\n"
      "  fun val v(x: U8) => None\n"
      "class More\n"
      "  fun ref n[A: Any val](x: U8, z: U8 = 1) => None\n"
      "class Most is Super2\n"
      "  fun box m(x: U8 = 1, z: U8 = 2): U8 => x\n"
      "class D\n"
      "class Holds[A]\n"
      "  new create(x: A) => None\n"
      "primitive Two\n"
      "  fun apply[A](a: A, b: A) => None\n"
      "type DuplicateAndIso is ((U8 | U8), C iso)\n"
      "type Narrow is (U8, U16)\n"
      "type Wide is (U8, (U16 | U32))\n"
      "type Unused[X, Z] is (None | {(X): Array[Unused[X, Z]]})\n"
      "type Generic[X, Z] is (None | {[Y](Y): Array[Generic[Y, Z]]})\n"
      "trait Super\n"
      "  fun box m(x: U8 = 1): U8 => x\n"
      "  be b(x: U8 = 1) => None\n"
      "class Sub is Super2\n"
      "  fun box m(w: U8 = 1): U8 => w\n"
      "trait Super2\n"
      "  fun box m(x: U8 = 1): U8 => x\n"
      "actor ActorSub is Super\n"
      "  be b(w: U8 = 1) => None\n"
      "type SubOrSuper is (Sub ref | Super2 box)\n"
      "type SubOrSuperBox is (Sub box | Super2 box)\n"
      "primitive Make\n"
      "  fun apply[A: Any #any*](): A => apply[A]()\n"
      "interface Grow1[T]\n"
      "  fun f(): Grow1[Array[T] val]\n"
      "interface Grow2[T] is Grow1[T]\n"
      "  fun f(): Grow2[Array[T] val]\n"
      "type OneVal is C val\n"
      "type TwoVals is (C val | C val)\n"
      "type TagOrU8 is (C tag | U8)\n"
      "type NoneOrU8 is (None | U8)\n"
      "type TwoU8 is (U8 | U8)\n"
      "type RefOrU8 is (C ref | U8)\n"
      "type ValOrU8 is (C val | U8)\n"
      "type NestedTagOrU8 is (TagOrU8 | None)\n"
      "interface val WidthFirst\n"
      "  fun area(width: U8, height: U8): U8\n"
      "interface val HeightFirst\n"
      "  fun area(height: U8, width: U8): U8\n"
      "class val Cell[X: Any #any]\n"
      "  fun area(width: U8, height: U8): (U8 | None) => width\n"
      "type Shape is (WidthFirst | Cell[Shape])\n"
      "type HeightFirstOrShape is (HeightFirst | Shape)\n"
      "type RecGrow is (Grow1[U8] val | Cell[RecGrow])\n"
      "class Fields\n"
      "  let two: (C ref | C box) = C\n"
      "  let held: (C iso^ | C tag | C tag) = C\n"
      "class K[R: C #read, S: C #share]\n"
      "  fun make(): (C iso^ | C tag | C tag) => C\n" + method;
  }

  void check_local(const local_case_t& c)
  {
    SCOPED_TRACE(std::string(c.params) + "; " + c.body);
    TearDown();
    SetUp();
    std::string src = with_types(
      std::string("  fun f(") + c.params + ") =>\n    " + c.body + "\n");
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(c.type, text_of(type_of("y")));
  }

  void check_method(const method_case_t& c)
  {
    SCOPED_TRACE(c.method);
    TearDown();
    SetUp();
    std::string src = with_types(c.method);

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), c.error);
    }
  }

  // The type `text` as a result, in a method with the type parameters
  // `typeparams`. A result can have any type, also an ephemeral one.
  void find_type(const std::string& typeparams, const std::string& text,
    ast_t** type)
  {
    TearDown();
    SetUp();
    std::string src = std::string(DECLARATIONS) +
      "interface Q\n"
      "  fun f" + typeparams + "(): " + text + "\n";
    DO(test_compile(src.c_str(), "expr"));
    ast_t* fun = lookup_member("Q", "f");
    ASSERT_NE((void*)NULL, fun);
    *type = ast_childidx(fun, 4);
  }

  std::string text_of(ast_t* type)
  {
    return ast_print_type(type, opt.strtab);
  }
};

struct fold_case_t
{
  const char* typeparams;
  const char* type;

  // The folded type, or NULL if it's the same as `type`.
  const char* folded;
  bool undecided;
};

#define TEST_FOLD(fold, cases) \
  for(const fold_case_t& c : cases) \
  { \
    SCOPED_TRACE(c.type); \
    ast_t* type = NULL; \
    DO(find_type(c.typeparams, c.type, &type)); \
    std::string before = text_of(type); \
    bool undecided = !c.undecided; \
    ast_t* folded = fold(type, &undecided, &opt); \
    EXPECT_EQ(c.undecided, undecided); \
    if(c.folded == NULL) \
    { \
      EXPECT_EQ(type, folded) << text_of(folded); \
    } else { \
      EXPECT_EQ(c.folded, text_of(folded)); \
      EXPECT_NE(before, text_of(folded)) << "nothing was left to fold"; \
    } \
    if(folded != type) \
      ast_free_unattached(folded); \
  }


TEST_F(UnionFoldTest, Value)
{
  static const fold_case_t cases[] =
  {
    { "", "(C ref | C box)", "C box", false },
    { "", "(C box | C ref)", "C box", false },
    { "", "(C ref | C val)", NULL, false },
    { "", "(C ref | C val | C box)", "C box", false },
    { "", "((C ref | C box), D val)", "(C box, D val)", false },
    { "", "(C iso | C tag)", "C tag", false },

    // An alias that isn't recursive is the same as its members.
    { "", "(Plain | C box)", "(D val | C box)", false },
    { "", "Two[Plain, C ref]", "Plain", false },
    { "", "Two[C ref, Plain]", "Plain", false },

    // A recursive alias stays where nothing in it changes.
    { "", "Two[Rec, None]", "Rec", false },
    { "", "Two[None, Rec]", "Rec", false },
    { "", "(Rec | D val)", NULL, false },
    { "", "(RecSend, U8)", "((C tag | BoxA[RecSend] tag), U8 val)", false },
    { "", "RecSendTup", "(None val | (C tag, BoxA[RecSendTup] tag))", false },
    { "", "(RecSendTup | D val)",
      "(None val | (C tag, BoxA[RecSendTup] tag) | D val)", false },

    // `C ref` is in both aliases that Twice names.
    { "", "(Twice | U8)", "(D val | RecA | U8 val)", false },

    // The `!` makes two members related that aren't in the alias itself.
    { "", "RefIso!", "T iso!", false },
    { "", "IsoBox!", "C iso!", false },

    // Two parts of a union can fold to the same type if only one of them
    // changes.
    { "", "((C box, U8) | BoxTuple)", "(C box, U8 val)", false },
    { "", "(BoxTuple | (C box, U8))", "(C box, U8 val)", false },

    // A tuple can be a subtype of an interface.
    { "", "TupleOrAny", "Any tag", false },
    { "", "AnyOrTuple", "Any tag", false },
    { "", "AnyOrC", "Any tag", false },

    // A viewpoint of an alias has the members of the alias.
    { "", "(box->RecR | C tag)", "(BoxA[RecR] tag | C tag)", false },

    // Nothing fits U in the first one. That viewpoint stays, so that it can be
    // checked.
    { "[U: (C val & D val)]", "(U->C ref | Any val)", NULL, false },
    { "[U: D val]", "Two[U->C ref, Any val]", "Any val", false },

    // An alias that stays can have equivalent tuples.
    { "", "Over[T1, T2]", "((T1 ref | T2 ref), U8 val)", false },
    { "", "(Tuples[T1, T2] | None)",
      "(((T1 ref | T2 ref), U8 val) | None val)", false },

    // The order of the aliases in the program doesn't matter.
    { "", "(Late3, U8)", "((C tag | BoxA[U8 val] val | D val), U8 val)",
      false },
    { "", "LateUndecided3", NULL, true },

    // The members of one alias are compared with those of its siblings.
    { "", "(RecR | C tag)", "(BoxA[RecR] tag | C tag)", false },
    { "", "(C tag | RecR)", "(C tag | BoxA[RecR] tag)", false },
    { "", "(RecR | C ref | C tag)", "(BoxA[RecR] tag | C tag)", false },
    { "", "(Outer | C tag)", "(BoxA[RecR] tag | D val | C tag)", false },
    { "", "(RecA | RecB)", "(C ref | BoxA[RecA] tag | BoxB[RecB] tag)",
      false },
    { "", "(RecB | RecA)", "(C ref | BoxB[RecB] tag | BoxA[RecA] tag)",
      false },
    { "", "(Plain | Plain2)", "(C ref | D val | BoxA[U8 val] val)", false },

    // The subtype check of these two has no answer.
    { "", "(GrowBare[U8] val | LoopI val)", NULL, true },
    { "", "Three[GrowBare[U8] val, LoopI val, Any val]", "Any val", false },
    { "", "Three[Any val, LoopI val, GrowBare[U8] val]", "Any val", false },
    { "", "(GrowBare[U8] val | LoopI val | C ref | C tag)",
      "(GrowBare[U8 val] val | LoopI val | C tag)", true }
  };

  TEST_FOLD(fold_as_value, cases);
}


TEST_F(UnionFoldTest, Held)
{
  static const fold_case_t cases[] =
  {
    { "", "(C iso^ | C val)", "C val", false },
    { "", "(C iso^ | C ref | C box)", "(C ref | C box)", false },

    // Only an ephemeral member is dropped.
    { "", "(C ref | C box)", NULL, false },
    { "", "(C iso^ | None)", NULL, false },
    { "", "(RecIsoEph | C val)", "(BoxEphA[RecIsoEph] val | C val)", false },
    { "", "(RecIsoEph | Any val)", "(BoxEphA[RecIsoEph] val | Any val)",
      false },
    { "", "(RecEphTup, U8)",
      "((None val | (C val, BoxEphA[RecEphTup] val)), U8 val)", false },
    { "", "(Rec1 | Rec2)", NULL, false },

    // A tuple is ephemeral if an element is.
    { "", "((C iso^, U8) | (C val, U8))", "(C val, U8 val)", false },
    { "", "((E, U8) | (C val, U8))", "(C val, U8 val)", false },
    // Only one of the two tuples changes, and then they're the same type. A
    // held type keeps both.
    { "", "(((C val | D ref), U8) | ((C iso^ | C val | D ref), U8))",
      "(((C val | D ref), U8 val) | ((C val | D ref), U8 val))", false },
    { "", "(((C iso^ | C val | D ref), U8) | ((C val | D ref), U8))",
      "(((C val | D ref), U8 val) | ((C val | D ref), U8 val))", false },
    { "", "((T iso^ & Any iso^) | Any val)", "Any val", false },
    { "", "IsoVal", NULL, false },
    { "", "IsoVal^", "C val^", false },

    // Always ephemeral, and not always.
    { "[B: C iso]", "(B^ | C tag)", "C tag", false },
    { "[B: (C iso | C trn)]", "(B^ | C box)", "C box", false },
    { "[A: C #any*]", "(A | C tag)", NULL, false },
    { "[B: C #any]", "(B^ | C tag)", NULL, false },
    { "[B: (C iso | C ref)]", "(B^ | C box)", NULL, false },
    { "", "(this->C trn^ | C box)", NULL, false },

    // The type arguments of a nominal type don't make a difference to its
    // capability.
    { "[A: Any #any]", "(BoxA[A] trn^ | BoxA[A] val)", "BoxA[A #any] val",
      false },

    { "", "(GrowBare[U8] iso^ | LoopI val)", NULL, true },
    { "", "(GrowBare[U8] iso^ | LoopI val | Any box)",
      "(LoopI val | Any box)", false }
  };

  TEST_FOLD(fold_as_held, cases);
}


TEST_F(UnionFoldTest, Expected)
{
  static const fold_case_t cases[] =
  {
    { "", "(Array[U8] val | Array[U8] box)", "Array[U8 val] box", false },
    { "", "(U8 | U8 box)", "U8 box", false },
    { "", "((C ref, Array[U8] val) | (C box, Array[U8] box))",
      "(C box, Array[U8 val] box)", false },
    { "[A: (Real[A] val & Number)]", "(A | A box)", "A box", false },
    { "", "(this->C ref | C box)", "C box", false },

    // Each lambda type in the source has a definition of its own.
    { "", "({(U8): U8} ref | {(U8): U8} box)", "{(U8): U8} box", false },
    { "", "({(U8): U8} val | {(U8): None} box)", NULL, false },

    // Members with different base structures stay.
    { "", "(Array[U8] ref | Any box)", NULL, false },
    { "", "((U8, Array[U8] val) | (None, Array[U8] box))", NULL, false },
    { "", "(U8 | GrowBare[U8] val | LoopI val)", NULL, false }
  };

  TEST_FOLD(fold_as_expected, cases);
}


TEST_F(UnionFoldTest, UndecidedMembersThatAreAllSendable)
{
  struct sendable_case_t
  {
    const char* type;
    guard_rel_t sendable;
  };

  static const sendable_case_t cases[] =
  {
    { "(GrowBare[U8] val | LoopI val)", GUARD_REL_YES },
    { "((GrowBare[U8] val | LoopI val), (C ref | C tag))", GUARD_REL_YES },
    { "(GrowBare[U8] val | LoopI val | C ref | C tag)", GUARD_REL_YES },
    { "(GrowI1[U8] ref | GrowI2[U8] ref)", GUARD_REL_NO },
    { "(GrowBare[U8] ref | LoopI tag)", GUARD_REL_INDETERMINATE },
    { "(RecR | C tag)", GUARD_REL_YES },
    { "(RecR | C box)", GUARD_REL_NO },
    { "(RefIso! | D ref | D tag)", GUARD_REL_YES },
    { "(box->RecR | C tag)", GUARD_REL_YES },
    { "(LateUndecided3 | C ref | C tag)", GUARD_REL_YES }
  };

  for(const sendable_case_t& c : cases)
  {
    SCOPED_TRACE(c.type);
    ast_t* type = NULL;
    DO(find_type("", c.type, &type));
    EXPECT_EQ(c.sendable, sendable_3val(type, &opt));
    EXPECT_EQ(c.sendable == GUARD_REL_YES, sendable(type, &opt));
  }
}


// The test fails for each of the two aliases, and holds for the union of them.
TEST_F(UnionFoldTest, MemberOfOneAliasThatAnotherMakesRedundant)
{
  TEST_COMPILE(
    "class C\n"
    "class D\n"
    "type X is (C ref | D tag)\n"
    "type Y is (C tag | D ref)\n"
    "class H\n"
    "  fun ref take(x: Any tag) => None\n"
    "primitive P\n"
    "  fun f(h: H iso, x: (X | Y)) => h.take(x)\n");
}


TEST_F(UnionFoldTest, MemberOfARecursiveAliasThatAnotherMemberMakesRedundant)
{
  std::string src = std::string(DECLARATIONS) +
    "class H\n"
    "  fun ref take(x: Any tag) => None\n"
    "primitive P\n"
    "  fun f(h: H iso, x: (RecR | C tag)) => h.take(x)\n"
    "  fun g(h: H iso, x: (C tag | RecR)) => h.take(x)\n";
  TEST_COMPILE(src.c_str());
}


// What value_all_hold answers is what the test answers for the folded type.
TEST_F(UnionFoldTest, SendableIsTheSameAsForTheFoldedType)
{
  static const char* const parts[] =
  {
    "C iso", "C trn", "C ref", "C val", "C box", "C tag", "D ref", "D tag",
    "RecR", "Plain", "(C ref, D ref)", "(C tag, D tag)"
  };

  const size_t count = sizeof(parts) / sizeof(parts[0]);
  std::vector<std::string> types;
  std::string src = std::string(DECLARATIONS) + "interface Q\n";

  for(size_t i = 0; i < count; i++)
  {
    for(size_t j = 0; j < count; j++)
    {
      for(size_t k = j; k < count; k++)
      {
        std::string type = std::string("(") + parts[i] + " | " + parts[j] +
          " | " + parts[k] + ")";
        src += "  fun f" + std::to_string(types.size()) + "(): " + type + "\n";
        types.push_back(type);
      }
    }
  }

  DO(test_compile(src.c_str(), "expr"));
  size_t sendable_count = 0;

  for(size_t i = 0; i < types.size(); i++)
  {
    SCOPED_TRACE(types[i]);
    ast_t* fun = lookup_member("Q", ("f" + std::to_string(i)).c_str());
    ASSERT_NE((void*)NULL, fun);
    ast_t* type = ast_childidx(fun, 4);
    ast_t* folded = fold_as_value(type, NULL, &opt);
    bool ok = is_type_sendable(folded, &opt);
    ASSERT_EQ(ok, sendable(type, &opt)) << text_of(folded);
    sendable_count += ok ? 1 : 0;

    if(folded != type)
      ast_free_unattached(folded);
  }

  // Both answers are common.
  ASSERT_GT(sendable_count, types.size() / 10);
  ASSERT_LT(sendable_count, types.size() / 2);
}


TEST_F(UnionFoldTest, HeldTypeWithAMemberThatAnIftypeMakesEphemeral)
{
  TEST_COMPILE(
    "class C\n"
    "class B[A]\n"
    "  new create(x: A) => None\n"
    "class H[A: C #any*]\n"
    "  fun f(x: C val) =>\n"
    "    iftype A <: C iso^ then\n"
    "      let y: (A | C val) = x\n"
    "      let b: B[C val] = B(y)\n"
    "    end\n");
}


// With `C ref` for `X`, `x` can be a `C ref`.
TEST_F(UnionFoldTest, HeldTypeThatIsEphemeralForSomeTypeArguments)
{
  TEST_ERROR(
    "class C\n"
    "class H[X: (C iso | C ref)]\n"
    "  fun f(x: (X^ | C box)) => None\n",
    "illegal type for parameter");

  TearDown();
  SetUp();

  TEST_ERROR(
    "class C\n"
    "class H[A: C #any*]\n"
    "  fun f(x: (A | C tag)) => None\n",
    "illegal type for parameter");
}


TEST_F(UnionFoldTest, WriteOfAValueThatIsSendableAsAnAlias)
{
  static const char* const types[] =
    {"(C iso | C box)", "(C iso | C ref)", "(C iso | C trn)"};

  for(const char* type : types)
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string t = type;
    std::string src =
      "class C\n"
      "class D\n"
      "class H\n"
      "  var f: (C tag | D ref) = D\n"
      "  fun ref take(x: Any tag) => None\n"
      "class K\n"
      "  new create(x: Any tag) => None\n"
      "primitive P\n"
      "  fun call(h: H iso, x: " + t + ") => h.take(x)\n"
      "  fun write(h: H iso, x: " + t + ") => h.f = x\n"
      "  fun make(x: " + t + ") => let k: K iso = K(x)\n"
      "  fun branch(h: H iso, x: " + t + ", y: " + t + ", b: Bool) =>\n"
      "    h.take(if b then x else y end)\n";
    TEST_COMPILE(src.c_str());
  }
}


// `A^` can be a `C trn^`. An alias of that is a `C trn`, which can't be written
// into an iso.
TEST_F(UnionFoldTest, WriteOfAValueThatIsNotSendableAsAnAlias)
{
  TEST_ERROR(
    "class C\n"
    "class H\n"
    "  fun ref take(x: Any box) => None\n"
    "class G[A: (C trn | C val)]\n"
    "  fun f(h: H iso, x: A) =>\n"
    "    let y: (A | C val) = consume x\n"
    "    h.take(consume y)\n",
    "receiver type is not a subtype of target type");
}


TEST_F(UnionFoldTest, WriteToAFieldOfAValueThatIsNotSendableAsAnAlias)
{
  TEST_ERROR(
    "class C\n"
    "class D\n"
    "class H\n"
    "  var f: (C tag | D ref) = D\n"
    "primitive P\n"
    "  fun write(h: H iso, x: (C iso | D ref)) => h.f = x\n",
    "not safe to write right side to left side");
}


TEST_F(UnionFoldTest, WriteOfAValueThroughAnAliasWithAModifier)
{
  TEST_COMPILE(
    "class C\n"
    "class H\n"
    "  fun ref take(x: Any tag) => None\n"
    "type V is (C trn | C val)\n"
    "primitive P\n"
    "  fun get(c: C trn): V^ => consume c\n"
    "  fun f(h: H iso, c: C trn) => h.take(get(consume c))\n"
    "  fun g(x: V^) => None\n");
}


TEST_F(UnionFoldTest, WriteOfAValueWithoutAnAnswer)
{
  std::string src = std::string(DECLARATIONS) +
    "class H\n"
    "  fun ref take(x: Any tag) => None\n"
    "primitive P\n"
    "  fun f(h: H iso, x: (GrowBare[U8] ref | LoopI tag)) => h.take(x)\n";
  TEST_ERROR(src.c_str(), "ponyc can't tell whether this receiver can call");
}


TEST_F(UnionFoldTest, ReturnOfAValueThatKeepsItsCapabilityAsAnAlias)
{
  // A return doesn't consume `u`, because a value of its type is a tag.
  TEST_COMPILE(
    "class C\n"
    "primitive P\n"
    "  fun f(x: C iso): ((C iso | C tag), (C iso | C tag)) =>\n"
    "    let u: (C iso | C tag) = consume x\n"
    "    (u, u)\n");
}


TEST_F(UnionFoldTest, ReturnOfAValueThatLosesItsCapabilityAsAnAlias)
{
  TEST_ERROR(
    "class C\n"
    "primitive P\n"
    "  fun f(x: C iso): ((C iso | C ref), (C iso | C ref)) =>\n"
    "    let u: (C iso | C ref) = consume x\n"
    "    (u, u)\n",
    "can't use a consumed local or field in an expression");
}


TEST_F(UnionFoldTest, ReturnOfAValueWithoutAnAnswer)
{
  std::string src = std::string(DECLARATIONS) +
    "primitive P\n"
    "  fun f(x: GrowBare[U8] iso): (GrowBare[U8] iso^ | LoopI tag) =>\n"
    "    let u: (GrowBare[U8] iso | LoopI tag) = consume x\n"
    "    u\n";
  TEST_ERROR(src.c_str(),
    "can't return this value: ponyc can't tell whether an alias of a value of "
    "its type (GrowBare[U8 val] iso | LoopI tag) has the same capability");
}


// Whichever of the two members the type has, an alias of it loses its
// capability.
TEST_F(UnionFoldTest, ReturnWithAnAnswerForEachUndecidedMember)
{
  std::string src = std::string(DECLARATIONS) +
    "primitive P\n"
    "  fun f(x: GrowBare[U8] iso): (GrowBare[U8] iso^ | LoopI iso^) =>\n"
    "    let u: (GrowBare[U8] iso | LoopI iso) = consume x\n"
    "    u\n";
  TEST_COMPILE(src.c_str());
}


TEST_F(UnionFoldTest, WithInitialiserWithoutAnAnswer)
{
  std::string src = std::string(DECLARATIONS) +
    "primitive P\n"
    "  fun f(x: (GrowBare[U8] iso | LoopI tag)) =>\n"
    "    with u = x do None end\n";
  const char* errs[] =
    {"the initialiser of a with block can't be iso or trn", NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_frame_contains(0, "ponyc can't tell whether an alias"));
}


TEST_F(UnionFoldTest, WithInitialiserThatKeepsItsCapabilityAsAnAlias)
{
  TEST_COMPILE(
    "class C\n"
    "  fun tag dispose() => None\n"
    "primitive P\n"
    "  fun f(x: (C iso | C tag)) =>\n"
    "    with u = x do None end\n");
}


TEST_F(UnionFoldTest, WithInitialiserThatLosesItsCapabilityAsAnAlias)
{
  TEST_ERROR(
    "class C\n"
    "  fun tag dispose() => None\n"
    "primitive P\n"
    "  fun f(x: (C iso | C ref)) =>\n"
    "    with u = x do None end\n",
    "the initialiser of a with block can't be iso or trn");
}


// No alias here has a member that is redundant, so nothing makes ponyc look at
// the aliases a second time.
TEST_F(UnionFoldTest, UndecidedAliasAfterTheOnesThatNameIt)
{
  TEST_COMPILE(
    "class C\n"
    "class D\n"
    "class W[X]\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "type U3 is (U2 | D val)\n"
    "type U1 is (GrowBare[U8] val | LoopI val)\n"
    "type U2 is (U1 | D ref)\n"
    "interface Q\n"
    "  fun f(): U3\n");

  ast_t* type = ast_childidx(lookup_member("Q", "f"), 4);
  bool undecided = false;
  ASSERT_EQ(type, fold_as_value(type, &undecided, &opt));
  ASSERT_TRUE(undecided);
}


TEST_F(UnionFoldTest, LambdaForAnExpectedUnion)
{
  // The lambda gets its types from the member that is left.
  TEST_COMPILE(
    "primitive P\n"
    "  fun f() =>\n"
    "    let a: ({(U8): U8} ref | {(U8): U8} box) = {(x) => x}\n"
    "    let b: ({(U8): U8} val | {(U8): U8} box) = {(x) => x}\n");

  TearDown();
  SetUp();

  // The two members give the lambda different capabilities.
  TEST_ERROR(
    "primitive P\n"
    "  fun f() =>\n"
    "    let a: ({(U8): U8} val | {(U8): (U8 | None)} box) = {(x) => x}\n",
    "a lambda parameter must specify a type or be inferable from context");

  TearDown();
  SetUp();

  // So this one doesn't get a result type from them. Its result is None.
  TEST_COMPILE(
    "primitive P\n"
    "  fun f() =>\n"
    "    let a: ({(U8): U8} val | {(U8): (U8 | None)} box) = {(x: U8) => x}\n"
    "    let b: ({(U8): U8} val | {(U8): (U8 | None)} box) =\n"
    "      {(x: U8): U8 => x}\n"
    "    let c: {(U8): None} val = {(x: U8) => x}\n");
}


TEST_F(UnionFoldTest, ArrayLiteralForAnExpectedUnion)
{
  const char* seq =
    "interface Seq2[A]\n"
    "  fun apply(i: USize): this->A ?\n";

  TEST_COMPILE((std::string(seq) +
    "primitive P\n"
    "  fun f() =>\n"
    "    let a: (Array[U8] ref | Any box) = []\n"
    "    let b: (Array[U8] val | Any box) = []\n"
    "    let c: (Array[U8] ref | Seq2[(U8 | None)] box) = []\n").c_str());

  TearDown();
  SetUp();

  // The interface also has room for both arrays, but it isn't the only one that
  // gives an element type.
  TEST_ERROR((std::string(seq) +
    "primitive P\n"
    "  fun f() =>\n"
    "    let a: (Array[U8] ref | Array[U16] ref | Seq2[(U8 | U16)] box) =\n"
    "      []\n").c_str(),
    "an empty array literal must specify the element type or it must be "
    "inferable from context");
}


// Each level is a union in a tuple in the union of the level above. If each
// level looked at the one below twice, this would take too long.
TEST_F(UnionFoldTest, UnionsNestedInTuplesTakeLittleWork)
{
  std::string type = "(U8, U8)";

  for(int i = 0; i < 40; i++)
    type = "((" + type + " | C ref | C tag), U8)";

  std::string src =
    "class C\n"
    "class H\n"
    "  fun ref take(x: Any tag) => None\n"
    "primitive P\n"
    "  fun f(h: H iso, x: " + type + ") => h.take(x)\n";
  TEST_COMPILE(src.c_str());
}


// A union that isn't the same as one of its members is still a subtype of it,
// so a result type can't tell the two apart. These compare the types
// themselves.
TEST_F(UnionFoldTest, WrittenUnionKeepsItsMembers)
{
  static const local_case_t cases[] =
  {
    { "x: (C ref | C box)", "let y = x", "(C ref | C box)" },
    { "x: (U8 | Any val)", "let y = x", "(U8 val | Any val)" },
    { "x: (Any val | U8)", "let y = x", "(Any val | U8 val)" },
    { "x: (U8 | U8)", "let y = x", "(U8 val | U8 val)" },
    { "x: ((U8 | Any val), U8)", "let y = x", "((U8 val | Any val), U8 val)" },
    { "x: Holds[(U8 | Any val)]", "let y = x",
      "Holds[(U8 val | Any val)] ref" },

    // These change no capability.
    { "x: (U8 | U8)", "let y = consume x", "(U8 val | U8 val)" },
    { "x: (C ref | C ref)", "let y = consume x", "(C ref | C ref)" },
    { "x: (C val | C val)", "let y = consume val x", "(C val | C val)" },
    { "x: (C val | C val)", "let y = recover val x end", "(C val | C val)" },
    { "x: (C val | C val)", "let y = x .> id()", "(C val | C val)" },

    { "x: (R | R)", "let y = x", "(R #read | R #read)" },
    { "x: (R | R)", "let y = Holds(consume x)",
      "Holds[(R #read | R #read)] ref" },
    { "x: (S | S)", "let y = Holds(consume x)",
      "Holds[(S #share | S #share)] ref" },

    // An alias is only a name for its members.
    { "x: (TwoVals | U8)", "let y = consume val x",
      "(C val | C val | U8 val)" },
    { "x: (OneVal | C val)", "let y = consume val x", "(C val | C val)" },
    { "x: (OneVal | C val)", "let y = recover val x end", "(C val | C val)" },
    { "x: ((OneVal | C val), U8)", "let y = consume val x",
      "((C val | C val), U8 val)" },

    // A place that holds a value.
    { "o: Fields", "let y = o.two", "(C ref | C box)" },
    { "x: Any tag",
      "let y = match x | let z: (C tag | C tag) => z else return end",
      "(C tag | C tag)" },
    { "x: (C iso^ | C tag | C tag)", "let y = x", "(C tag | C tag)" },
    { "x: (C iso^ | C tag | C tag)", "let y = [x]",
      "Array[(C tag | C tag)] ref" },
    { "x: (C iso^ | C tag | C tag)", "let y = x .> id()", "(C tag | C tag)" },
    { "o: Fields", "let y = o.held", "(C tag | C tag)" }
  };

  for(const local_case_t& c : cases)
    DO(check_local(c));
}


// A step that changes the capability of a member, or that leaves one out, can
// make two members the same type. Then one of them is left.
TEST_F(UnionFoldTest, UnionWithMembersThatBecomeTheSameType)
{
  static const local_case_t cases[] =
  {
    { "x: (C iso | C tag)", "let y = x", "C iso!" },
    { "x: (C trn | C box)", "let y = x", "C trn!" },
    { "x: (C iso | C box)", "let y = x", "(C iso! | C box)" },
    { "x: ((C iso | C tag), U8)", "let y = x", "(C iso!, U8 val)" },
    { "x: (C iso | C trn)", "let y = consume val x", "C val" },
    { "x: (C iso | C tag)", "let y = x .> id()", "C iso!" },
    { "", "let y = recover val let t: (C ref | C box) = C; t end", "C val" },
    { "x: (C ref | C box)", "let y = recover val let z = x; [z] end",
      "Array[C tag] val" },
    { "x: ((C ref | C box), (U8 | U8))",
      "let y = recover val let z = x; [z] end",
      "Array[(C tag, U8 tag)] val" },

    // The same type in an alias.
    { "x: (C iso | TagOrU8)", "let y = x", "(C iso! | U8 val)" },
    { "x: (TagOrU8 | C iso)", "let y = x", "(C tag | U8 val)" },
    { "x: (C iso | NoneOrU8)", "let y = x", "(C iso! | NoneOrU8)" },
    { "x: (C iso | TwoU8)", "let y = x", "(C iso! | U8 val)" },
    { "x: (C iso | TagOrU8 | NoneOrU8)", "let y = x",
      "(C iso! | U8 val | None val)" },
    { "x: (C ref | U8 | C box)",
      "let y = recover val let z = x; [z] end", "Array[(C tag | U8 tag)] val" },
    { "x: (C iso | NestedTagOrU8)", "let y = x",
      "(C iso! | U8 val | None val)" },
    { "", "let y = recover val let t: (C ref | ValOrU8) = U8(1); t end",
      "(C val | U8 val)" },
    { "x: (RefOrU8 | C box)",
      "let y = recover val let z = x; [z] end", "Array[(C tag | U8 tag)] val" },

    // A union of tuples. If they're equivalent, they become one.
    { "x: ((WidthFirst, C iso) | (HeightFirst, C tag))",
      "let z = x; let y = Holds(z)",
      "Holds[((WidthFirst val | HeightFirst val), C iso!)] ref" },
    { "x: ((WidthFirst, C ref) | (HeightFirst, C box))",
      "let y = recover val let z = x; [z] end",
      "Array[((WidthFirst tag | HeightFirst tag), C tag)] val" },
    { "x: ((C iso, U8) | (C tag, U8))", "let y = x", "(C iso!, U8 val)" },

    // Only the first union changes. The second one is the same as what the
    // first one becomes without a merge.
    { "x: ((C iso | C tag), (C iso! | C tag))", "let y = x",
      "(C iso!, (C iso! | C tag))" },
    { "x: ((U8 | U8), C iso)", "let y = x", "((U8 val | U8 val), C iso!)" },
    { "x: DuplicateAndIso", "let y = x", "((U8 val | U8 val), C iso!)" },

    // A place that holds a value leaves out the C iso^.
    { "", "let y = make()", "C tag" },
    { "", "let y = make() .> id()", "C tag" },
    { "", "let y = [make()]", "Array[C tag] ref" },
    { "", "let y = Holds(make())", "Holds[C tag] ref" }
  };

  for(const local_case_t& c : cases)
    DO(check_local(c));
}


// Nothing in the source states the type of an `if`, of the elements of an array
// or of a local in a tuple pattern.
TEST_F(UnionFoldTest, UnionThatIsNotWritten)
{
  static const local_case_t cases[] =
  {
    { "b: Bool, r: C ref, x: C box", "let y = if b then r else x end",
      "C box" },
    { "b: Bool, r: C ref, x: C box", "let y = if b then x else r end",
      "C box" },
    { "b: Bool, r: U8, x: Any val", "let y = if b then r else x end",
      "Any val" },

    // Each branch states the same type, also if the order differs.
    { "b: Bool, r: (C ref | C box), x: (C ref | C box)",
      "let y = if b then r else x end", "(C ref | C box)" },
    { "b: Bool, r: (C ref | C box), x: (C box | C ref)",
      "let y = if b then r else x end", "(C ref | C box)" },
    { "b: Bool, r: (U8 | U8), x: (U8 | U8)", "let y = if b then r else x end",
      "(U8 val | U8 val)" },

    // One branch states a union, and the other one of its members.
    { "b: Bool, r: (C ref | C box), x: C box",
      "let y = if b then r else x end", "C box" },
    { "b: Bool, r: (C ref | C box), x: C box",
      "let y = if b then x else r end", "C box" },

    // The order of the branches makes no difference.
    { "n: U8, r: C ref, v: C val, x: C box",
      "let y = match n | 0 => r | 1 => v else x end", "C box" },
    { "n: U8, r: C ref, v: C val, x: C box",
      "let y = match n | 0 => x | 1 => v else r end", "C box" },

    { "r: C ref, x: C box", "let y = [r; x]", "Array[C box] ref" },
    { "t: C trn, r: C ref", "let y = [t; r]", "Array[(C trn! | C ref)] ref" },
    { "t: ((C ref, U8) | (C box, U8))", "(let y, let z) = t", "C box" },
    { "t: (((C ref | C box), U8) | ((C ref | C box), U16))",
      "(let y, let z) = t", "(C ref | C box)" },
    { "t: (((C ref, U8), U8) | ((C box, U8), U16))",
      "((let y, let w), let z) = t", "C box" }
  };

  for(const local_case_t& c : cases)
    DO(check_local(c));
}


// An expected type that has a wider type next to a function or an array type.
TEST_F(UnionFoldTest, LiteralForAnExpectedUnionWithAWiderType)
{
  static const method_case_t cases[] =
  {
    { "  fun f() => let a: ({(U8): U8} val | Any val) = {(x) => x }\n", NULL },
    { "  fun f() => let a: (Any val | {(U8): U8} val) = {(x) => x }\n", NULL },
    { "  fun f() => let a: (Array[U8] val | Any val) = []\n", NULL },

    // Two function types that differ in what the lambda leaves out give it
    // nothing.
    { "  fun f() =>\n"
      "    let a: ({(U8): U8} val | {(U8): (U8 | None)} val) = {(x) => x }\n",
      "a lambda parameter must specify a type or be inferable from context" },
    { "  fun f() =>\n"
      "    let a: ({(U8): U8} val | {(U8): (U8 | None)} val) =\n"
      "      {(x: U8) => x }\n", NULL }
  };

  for(const method_case_t& c : cases)
    DO(check_method(c));
}


TEST_F(UnionFoldTest, TypeArgumentFromTwoUnions)
{
  static const char* const conflict =
    "the arguments give conflicting types for type parameter 'A'";
  static const method_case_t cases[] =
  {
    { "  fun f(x: (U8 | Any val), y: Any val) => Two(x, y)\n", conflict },
    { "  fun f(x: (U8 | Any val), y: Any val) => Two[Any val](x, y)\n", NULL },
    { "  fun f(x: (U8 | Any val), y: (Any val | U8)) => Two(x, y)\n", NULL },

    // Unused doesn't use its Z, so the two members are equivalent. Only a union
    // that keeps both is the same type in each order.
    { "  fun f(x: (Array[Unused[U8, U16]] | Array[Unused[U8, U32]]),\n"
      "    y: (Array[Unused[U8, U32]] | Array[Unused[U8, U16]])) =>\n"
      "    Two(consume x, consume y)\n", NULL },
    { "  fun f(x: (Array[Generic[U8, U16]] | Array[Generic[U8, U32]]),\n"
      "    y: (Array[Generic[U8, U32]] | Array[Generic[U8, U16]])) =>\n"
      "    Two(consume x, consume y)\n", NULL }
  };

  for(const method_case_t& c : cases)
    DO(check_method(c));
}


// The member that is left when a value leaves out the others can be an alias.
TEST_F(UnionFoldTest, ElementOfATupleThatAnAliasInAUnionStandsFor)
{
  static const method_case_t cases[] =
  {
    { "  fun f(x: (Narrow | Wide)): (U16 | U32) => x._2\n", NULL },
    { "  fun f(x: (Wide | Narrow)): (U16 | U32) => x._2\n", NULL },
    { "  fun f(x: (Narrow | Narrow)): U16 => x._2\n", NULL },
    { "  fun f(x: (Narrow | (U8, U16))): U16 => x._2\n", NULL }
  };

  for(const method_case_t& c : cases)
    DO(check_method(c));
}


TEST_F(UnionFoldTest, UnionThatIsNotWrittenWithoutAnAnswer)
{
  static const char* const expression = "can't find the type of this "
    "expression: ponyc can't tell whether (Grow2[U8 val] val^ | Grow1[U8 val] "
    "val^) has a member that is a subtype of another one";
  static const char* const elements = "can't find the element type of this "
    "array literal: ponyc can't tell whether";
  static const char* const local = "can't find the type of this local: ponyc "
    "can't tell whether";
  static const method_case_t cases[] =
  {
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, b: Bool): Any val =>\n"
      "    if b then x else y end\n", expression },
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val) => let z = [x; y]\n",
      elements },
    { "  fun f(t: ((Grow2[U8] val, U8) | (Grow1[U8] val, U16))) =>\n"
      "    (let x, let y) = t\n", local },
    { "  fun f(t: (((Grow2[U8] val, U8), U8) | ((Grow1[U8] val, U8), U16))) =>"
      "\n    ((let x, let w), let y) = t\n", local },
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, b: Bool): Any val =>\n"
      "    while b do x else y end\n", expression },
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, b: Bool): Any val =>\n"
      "    while true do if b then break x end; y else y end\n",
      "can't find the type of this expression" },
    { "  fun f[A: Any val](x: Grow2[U8] val, y: Grow1[U8] val): Any val =>\n"
      "    iftype A <: U8 then x else y end\n", expression },

    // A literal in another branch gets its type later.
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, n: U8) =>\n"
      "    let z: (U8 | Grow2[U8] val | Grow1[U8] val) =\n"
      "      match n | 0 => x | 1 => 1 else y end\n",
      "can't find the type of this expression" },

    // Each elseif is a branch of the whole `if`, so the order makes no
    // difference.
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, z: Any val, n: U8):\n"
      "    Any val =>\n"
      "    if n == 0 then z elseif n == 1 then x else y end\n", NULL },
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, z: Any val, n: U8):\n"
      "    Any val =>\n"
      "    if n == 0 then x elseif n == 1 then y else z end\n", NULL },
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, z: Any val): Any val =>\n"
      "    ifdef linux then z elseif windows then x else y end\n", NULL },
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, z: Any val): Any val =>\n"
      "    ifdef linux then x elseif windows then y else z end\n", NULL },
    { "  fun f[A: Any val](x: Grow2[U8] val, y: Grow1[U8] val,\n"
      "    z: Any val): Any val =>\n"
      "    iftype A <: U8 then z elseif A <: U16 then x else y end\n", NULL },
    { "  fun f[A: Any val](x: Grow2[U8] val, y: Grow1[U8] val,\n"
      "    z: Any val): Any val =>\n"
      "    iftype A <: U8 then x elseif A <: U16 then y else z end\n", NULL },
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, n: U8): Any val =>\n"
      "    if n == 0 then return None elseif n == 1 then x else y end\n",
      expression },

    // One branch has the type that the other two make together.
    { "  fun f(u: (Grow2[U8] val | Grow1[U8] val), x: Grow2[U8] val,\n"
      "    y: Grow1[U8] val, n: U8): Any val =>\n"
      "    if n == 0 then u elseif n == 1 then x else y end\n", expression },
    { "  fun f(u: (Grow2[U8] val | Grow1[U8] val), x: Grow2[U8] val,\n"
      "    y: Grow1[U8] val, n: U8): Any val =>\n"
      "    if n == 0 then x elseif n == 1 then y else u end\n", expression },

    // Without a third branch, there is no answer.
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val): Any val =>\n"
      "    ifdef linux then x else y end\n", expression },
    { "  fun f[A: Any val](x: Grow2[U8] val, y: Grow1[U8] val): Any val =>\n"
      "    iftype A <: U8 then return None elseif A <: U16 then x else y end\n",
      expression },

    // An `if` in an `else` isn't an elseif.
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, z: Any val, b: Bool):\n"
      "    Any val =>\n"
      "    if b then z else if b then x else y end end\n", expression },

    // RecGrow makes Grow2 redundant, so it isn't needed to know whether Grow1
    // does.
    { "  fun f(x: ((Grow2[U8] val | RecGrow), U8), y: (None, U8), b: Bool):\n"
      "    Any val =>\n"
      "    if b then x else y end\n", NULL },

    // Nothing uses the value.
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, b: Bool) =>\n"
      "    if b then x else y end\n"
      "    None\n", NULL },

    // Any val makes both redundant.
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val, z: Any val, n: U8):\n"
      "    Holds[Any val] =>\n"
      "    let r = match n | 0 => x | 1 => y else z end\n"
      "    Holds(r)\n", NULL },

    // Each branch states the same type.
    { "  fun f(x: (Grow2[U8] val | Grow1[U8] val), b: Bool): Any val =>\n"
      "    if b then x else x end\n", NULL }
  };

  for(const method_case_t& c : cases)
    DO(check_method(c));
}


TEST_F(UnionFoldTest, ErrorForAUnionWithoutAnAnswerSaysWhatToDo)
{
  struct hint_case_t
  {
    const char* method;
    const char* error;
    const char* hint;
  };

  static const hint_case_t cases[] =
  {
    { "  fun f(u: ((Grow2[U8] val | Grow1[U8] val), U8),\n"
      "    z: ((Grow1[U8] val | Grow2[U8] val), Any val), b: Bool): Any val =>\n"
      "    if b then u else z end\n",
      "ponyc can't tell whether a union in (",
      "give the values of its branches the same type first" },
    { "  fun f(x: Grow2[U8] val, y: Grow1[U8] val) => let z = [x; y]\n",
      "can't find the element type of this array literal",
      "write the element type, as in [as T: x; y]" },
    { "  fun f(t: ((Grow2[U8] val, U8) | (Grow1[U8] val, U16))) =>\n"
      "    (let x, let y) = t\n",
      "can't find the type of this local", "write the type of the local" }
  };

  for(const hint_case_t& c : cases)
  {
    SCOPED_TRACE(c.method);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(with_types(c.method).c_str(), "verify",
      c.error, c.hint));
  }
}


// An alias for a union is the same as the union. HeightFirst isn't in the type
// of the value: it's a strict subtype of Shape, but not of a member of it.
TEST_F(UnionFoldTest, MemberThatARecursiveAliasMakesRedundant)
{
  static const method_case_t cases[] =
  {
    { "  fun f(x: (HeightFirst | Shape)): (U8 | None) =>\n"
      "    x.area(where width = 1, height = 2)\n", NULL },
    { "  fun f(x: HeightFirstOrShape): (U8 | None) =>\n"
      "    x.area(where width = 1, height = 2)\n", NULL },
    { "  fun f(x: (HeightFirstOrShape, U8)): (U8 | None) =>\n"
      "    x._1.area(where width = 1, height = 2)\n", NULL },
    { "  fun f(x: (HeightFirst | WidthFirst)): (U8 | None) =>\n"
      "    x.area(where width = 1, height = 2)\n", "can't pass 'width' by name" }
  };

  for(const method_case_t& c : cases)
    DO(check_method(c));
}


// Without a capability in the source, only what a value can be counts.
TEST_F(UnionFoldTest, RecoverOfAUnion)
{
  static const local_case_t cases[] =
  {
    // A union that can be sent stays. The local then drops the C trn^.
    { "", "let y = recover Make[(C ref | C tag)]() end", "(C ref | C tag)" },
    { "", "let y = recover Make[(C val | C val)]() end", "(C val | C val)" },
    { "", "let y = recover Make[(C trn^ | C val)]() end", "C val" },

    { "", "let y = recover Make[(C ref | C box | None)]() end",
      "(C val | None val)" },
    { "", "let y = recover Make[(Sub box | Super2 box)]() end", "Super2 val" },
    { "", "let y = recover Make[SubOrSuperBox]() end", "Super2 val" },
    { "", "let y = recover Make[((C ref, C ref) | (C box, C box))]() end",
      "(C val, C val)" },
    { "", "let y = recover Make[((C ref, C ref) | (C box, C box) | D ref)]() "
      "end", "((C val, C val) | D iso)" },

    // A capability in the source applies to each member.
    { "", "let y = recover val Make[(Sub box | Super2 box)]() end",
      "(Sub val | Super2 val)" },
    { "", "let y = recover val Make[(C ref | C box)]() end", "C val" },
    { "", "let y = recover val Make[(Grow2[U8] ref | Grow1[U8] ref)]() end",
      "(Grow2[U8 val] val | Grow1[U8 val] val)" },

    // A union is one element of a tuple.
    { "", "let y = recover (Make[(C ref | D ref)](), U8(1)) end",
      "((C iso | D iso), U8 val)" },
    { "", "let y = recover (Make[(C ref | C tag)](), Make[D ref]()) end",
      "((C ref | C tag), D iso)" },
    { "", "let y = recover (Make[(C ref | C box)](), Make[D box]()) end",
      "(C val, D val)" },
    { "", "let y = recover ((Make[(C ref | D ref)](), U8(1)), U8(2)) end",
      "(((C iso | D iso), U8 val), U8 val)" },
    { "", "let y = recover iso (Make[(C ref | D ref)](), Make[D iso^]()) end",
      "((C iso | D iso), D iso)" },
    { "", "let y = recover trn (Make[(C ref | D ref)](), Make[D iso^]()) end",
      "((C trn | D trn), D trn)" }
  };

  for(const local_case_t& c : cases)
    DO(check_local(c));

  static const char* const refused = "can't recover to this capability";
  static const method_case_t errors[] =
  {
    // Both elements can have the same object.
    { "  fun f() => recover (Make[(C ref | D ref)](), Make[C ref]()) end\n",
      refused },
    { "  fun f() => recover (Make[(C ref | D box)](), Make[C box]()) end\n",
      refused },
    { "  fun f() => recover (Make[(D box | C ref)](), Make[C box]()) end\n",
      refused },
    { "  fun f[A: C #alias]() =>\n"
      "    recover (Make[(C ref | D ref)](), Make[A]()) end\n", refused },
    { "  fun f() => recover (Make[(C ref | D ref)](), Make[(C ref | D ref)]())"
      " end\n", refused },

    // These compile, or can't be decided.
    { "  fun f[A: C #send]() =>\n"
      "    recover (Make[(C ref | D ref)](), Make[A]()) end\n", NULL },
    { "  fun f[A: Any ref](): Any val => recover Make[(A | Any box)]() end\n",
      NULL },
    { "  fun f() => recover Make[(Grow2[U8] ref | Grow1[U8] ref)]() end\n",
      "can't recover this: ponyc can't tell whether" },
    { "  fun f() =>\n"
      "    recover (Make[(Grow2[U8] ref | Grow1[U8] ref)](), U8(1)) end\n",
      "ponyc can't tell whether a union in ((Grow2[U8 val] ref | " }
  };

  for(const method_case_t& c : errors)
    DO(check_method(c));
}


// Rec has a C tag, so it includes a C ref or a C box next to it.
TEST_F(UnionFoldTest, ValueOfARecursiveAliasAndARedundantMember)
{
  static const char* const methods[] =
  {
    "class A\n  new val create(x: @) => None\n",
    "actor A\n  be f(x: @) => None\n",
    "primitive P\n  fun f(): Any tag => recover let u: @ = C; u end\n",
    "primitive P\n  fun f(x: @): Any tag => recover x end\n"
  };

  for(const char* element : {"val", "tag"})
  {
    for(const char* type : {"(Rec | C ref)", "(C box | Rec)"})
    {
      for(const char* method : methods)
      {
        std::string src = std::string("class C\n"
          "type Rec is (C tag | Array[Rec] ") + element + ")\n" + method;
        src.replace(src.find('@'), 1, type);
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }
}


// A method is looked up in the type of a value of the receiver. For a partial
// application, that is the alias of the receiver that it holds.
TEST_F(UnionFoldTest, MethodOfAUnionWithARedundantMember)
{
  static const char* const disagree = "can't pass 'x' by name";
  static const method_case_t cases[] =
  {
    { "  fun f(c: (Sub ref | Super2 box)) => c.m(where x = 2)\n", NULL },
    { "  fun f(c: (Sub ref | Super2 box)) => c.>m(where x = 2)\n", NULL },
    { "  fun f(c: SubOrSuper) => c.>m(where x = 2)\n", NULL },
    { "  fun f(c: (Sub ref | Super2 box)) => c.>m(where x = 2).>m()\n", NULL },
    { "  fun f(c: (Sub ref | Super2 trn)) => c~m(where x = 2)()\n", NULL },
    { "  fun f(c: (Super2 trn | Sub ref)) => c~m(where x = 2)()\n", NULL },
    { "  fun f(c: (ActorSub ref | Super trn)) => c~b(where x = 2)()\n", NULL },
    { "  fun f(c: (ActorSub ref | Super box)) => c.>b(where x = 2)\n", NULL },

    // Most takes one more argument than Super2.
    { "  fun f(c: (Most ref | Super2 trn)) => c~m()()\n", NULL },
    { "  fun f(c: (C iso | More iso)) => (consume c)~n[U8](1 where z = 2)()\n",
      NULL },
    { "  fun f() => Make[(C trn^ | C val)]()~v(1)()\n", NULL },

    // The members of a constraint all count.
    { "  fun f[A: (Sub ref | Super2 box)](c: A) => c.>m(where x = 2)\n",
      disagree },

    // Neither member is redundant.
    { "  fun f(c: (Sub ref | Super2 val)) => c.>m(where x = 2)\n", disagree },
    { "  fun f(c: (Sub ref | Super2 val)) => c~m(where x = 2)()\n", disagree }
  };

  for(const method_case_t& c : cases)
    DO(check_method(c));

  // The result of the chain keeps the type that is stated for the receiver.
  DO(check_local({ "c: (Sub ref | Super2 box)", "let y = c.>m(where x = 2)",
    "(Sub ref | Super2 box)" }));
}


// With B: A, each value of a B is an A.
TEST_F(UnionFoldTest, MatchOnASubtypeOfTheTypeParameterInThePattern)
{
  static const method_case_t cases[] =
  {
    { "  fun f[A: C #read, B: A](x: B) =>\n"
      "    match x | let y: A => None end\n", NULL },
    { "  fun f[A: C #read, B: A](x: (B | ref->A)) =>\n"
      "    match x | let y: A => None end\n", NULL },
    { "  fun f[A: C #read, B: C #read](x: B) =>\n"
      "    match x | let y: A => None end\n",
      "this capture violates capabilities" }
  };

  for(const method_case_t& c : cases)
    DO(check_method(c));
}


// The tuple in each level names the level below twice, and the types at the
// bottom fold. A copy of the folded type in place of each name would double the
// size of the type with each level.
TEST_F(UnionFoldTest, ReturnOfATupleOfRepeatedAliasesTakesLittleWork)
{
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    int levels = 6 * (i + 1);
    std::string src =
      "class C\n"
      "class D\n"
      "type P0[X: Any #any] is (X | C tag | D val)\n";

    for(int n = 1; n <= levels; n++)
    {
      std::string below = "P" + std::to_string(n - 1) + "[X]";
      src += "type P" + std::to_string(n) + "[X: Any #any] is (" + below +
        ", " + below + ")\n";
    }

    std::string top = "P" + std::to_string(levels) + "[C ref]";
    src += "primitive Q\n"
      "  fun f(x: (" + top + " | None)): Any tag => x\n";
    TearDown();
    SetUp();
    size_t before = typealias_unfold_count();
    TEST_COMPILE(src.c_str());
    work[i] = typealias_unfold_count() - before;
  }

  ASSERT_LT(work[1], work[0] * 16);
}


// Each level names both types of the level below, which come later in the
// program. The number of members would double with each level.
TEST_F(UnionFoldTest, RepeatedAliasesBeforeTheOnesTheyNameTakeLittleWork)
{
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    int levels = 6 * (i + 1);
    std::string classes = "class C0\nclass D0\n";
    std::string types;

    for(int level = levels; level > 0; level--)
    {
      std::string n = std::to_string(level);
      std::string below = std::to_string(level - 1);
      classes += "class X" + n + "\nclass Y" + n + "\n";
      types += "type L" + n + " is (L" + below + " | R" + below + " | X" + n +
        ")\n";
      types += "type R" + n + " is (L" + below + " | R" + below + " | Y" + n +
        ")\n";
    }

    std::string top = "L" + std::to_string(levels);
    std::string src = classes + types +
      "type L0 is C0\n"
      "type R0 is D0\n"
      "primitive P\n"
      "  fun f(x: " + top + "): " + top + " => x\n";
    TearDown();
    SetUp();
    size_t before = typealias_unfold_count();
    TEST_COMPILE(src.c_str());
    work[i] = typealias_unfold_count() - before;
  }

  ASSERT_LT(work[1], work[0] * 16);
}
