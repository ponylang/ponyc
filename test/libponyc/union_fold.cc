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

class UnionFoldTest : public PassTest
{
protected:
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
  TEST_ERROR(src.c_str(), "receiver type is not a subtype of target type");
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
