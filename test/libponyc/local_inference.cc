#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <type/subtype.h>

#include "util.h"

#include <string>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_EQUIV(src, expect) DO(test_equiv(src, "expr", expect, "expr"))


class LocalInferTest: public PassTest
{};


TEST_F(LocalInferTest, Simple)
{
  const char* short_form =
    "class C\n"
    "  fun f() =>\n"
    "    var a = None";

  const char* full_form =
    "class C\n"
    "  fun f() =>\n"
    "    var a: None = None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, Tuple)
{
  const char* short_form =
    "class C\n"
    "  fun f() =>\n"
    "    (var a, var b) = (None, true)";

  const char* full_form =
    "class C\n"
    "  fun f() =>\n"
    "    (var a: None, var b: Bool) = (None, true)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, NestedTuple)
{
  const char* short_form =
    "class C\n"
    "  fun f() =>\n"
    "    (var a, (var b, var c)) = (None, (true, U32))";

  const char* full_form =
    "class C\n"
    "  fun f() =>\n"
    "    (var a: None, (var b: Bool, var c: U32)) = (None, (true, U32))";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, DontCare)
{
  const char* short_form =
    "class C\n"
    "  fun f() =>\n"
    "    (var a, (_, var c)) = (None, (true, U32))";

  const char* full_form =
    "class C\n"
    "  fun f() =>\n"
    "    (var a: None, (_, var c: U32)) = (None, (true, U32))";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, Union)
{
  const char* short_form =
    "class C\n"
    "  fun f(x:(None | U32)) =>\n"
    "    var a = x";

  const char* full_form =
    "class C\n"
    "  fun f(x:(None | U32)) =>\n"
    "    var a:(None | U32) = x";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, UnionOfTuples)
{
  const char* short_form =
    "class C\n"
    "  fun f(x:((None, U32) | (Bool, U32))) =>\n"
    "    (var a, var b) = x";

  const char* full_form =
    "class C\n"
    "  fun f(x:((None, U32) | (Bool, U32))) =>\n"
    "    (var a: (None | Bool), var b: U32) = x";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, VarAndLet)
{
  const char* short_form =
    "class C\n"
    "  fun f() =>\n"
    "    (var a, (let b, let c)) = (None, (true, U32))";

  const char* full_form =
    "class C\n"
    "  fun f() =>\n"
    "    (var a: None, (let b: Bool, let c: U32)) = (None, (true, U32))";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, DeclAndNot)
{
  const char* short_form =
    "class C\n"
    "  fun f() =>\n"
    "    var b: Bool\n"
    "    (var a, (b, let c)) = (None, (true, U32))";

  const char* full_form =
    "class C\n"
    "  fun f() =>\n"
    "    var b: Bool\n"
    "    (var a: None, (b, let c: U32)) = (None, (true, U32))";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, UnionOfTuplesMixedArity)
{
  const char* src =
    "class C\n"
    "  fun f(x:((None, U32) | (Bool, U32, String))) =>\n"
    "    (var a, var b) = x";

  TEST_ERROR(src);
}


TEST_F(LocalInferTest, UnionWithNonTupleMember)
{
  const char* src =
    "class C\n"
    "  fun f(x:((None, U32) | Bool)) =>\n"
    "    (var a, var b) = x";

  TEST_ERROR(src);
}


TEST_F(LocalInferTest, UnionOfTuplesDontCare)
{
  const char* short_form =
    "class C\n"
    "  fun f(x:((None, U32) | (Bool, U32))) =>\n"
    "    (_, var b) = x";

  const char* full_form =
    "class C\n"
    "  fun f(x:((None, U32) | (Bool, U32))) =>\n"
    "    (_, var b: U32) = x";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(LocalInferTest, UnionOfTuplesThreeMembers)
{
  const char* short_form =
    "class C\n"
    "  fun f(x:((None, U32) | (Bool, U32) | (String, U32))) =>\n"
    "    (var a, var b) = x";

  const char* full_form =
    "class C\n"
    "  fun f(x:((None, U32) | (Bool, U32) | (String, U32))) =>\n"
    "    (var a: (None | Bool | String), var b: U32) = x";

  TEST_EQUIV(short_form, full_form);
}


// Aliases P0 to P<levels>, with 2^levels routes from the last one to P0. Each
// level adds a different member to each side, so neither side is a subtype of
// the other one. A member is `prefix` + the name of a primitive + `suffix`. E
// is the union of all the primitives.
static std::string union_fan_out(int levels, const std::string& prefix,
  const std::string& suffix, const char* use)
{
  std::string src = "trait val T\nprimitive A is T\n";
  src += "type P0 is " + prefix + "A" + suffix + "\n";
  std::string all = "A";

  for(int i = 1; i <= levels; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "primitive B" + n + " is T\nprimitive C" + n + " is T\n";
    src += "type L" + n + " is (P" + p + " | " + prefix + "B" + n + suffix +
      ")\n";
    src += "type R" + n + " is (P" + p + " | " + prefix + "C" + n + suffix +
      ")\n";
    src += "type P" + n + " is (L" + n + " | R" + n + ")\n";
    all += " | B" + n + " | C" + n;
  }

  return src + "type E is (" + all + ")\nclass C\n" + use;
}


// Checks that `name` has the same type as the parameter `expect`, written with
// the same number of members.
#define TEST_LOCAL_TYPE(name, expect) \
  { \
    ast_t* type = type_of(name); \
    ast_t* expected = type_of(expect); \
    ASSERT_NE((void*)NULL, type); \
    ASSERT_ID(ast_id(expected), type); \
    ASSERT_EQ(ast_childcount(expected), ast_childcount(type)); \
    ASSERT_TRUE(is_eqtype(type, expected, NULL, &opt)); \
  }


TEST_F(LocalInferTest, NestedUnionAliases)
{
  std::string src = union_fan_out(4, "", "",
    "  fun f(x: P4, e: (A | B1 | C1 | B2 | C2 | B3 | C3 | B4 | C4)) =>\n"
    "    let z = x");

  TEST_COMPILE(src.c_str());
  // The local has the members that the source states for P4.
  ASSERT_STREQ("(L4 | R4)", ast_print_type(type_of("z"), opt.strtab));
  ASSERT_TRUE(is_eqtype(type_of("z"), type_of("e"), NULL, &opt));
}


TEST_F(LocalInferTest, NestedUnionAliasesFromBranches)
{
  std::string src = union_fan_out(4, "", "",
    "  fun f(c: Bool, x: L4, y: R4,\n"
    "    e: (A | B1 | C1 | B2 | C2 | B3 | C3 | B4 | C4))\n"
    "  =>\n"
    "    let z = if c then x else y end");

  TEST_COMPILE(src.c_str());
  TEST_LOCAL_TYPE("z", "e");
}


TEST_F(LocalInferTest, RepeatedUnionAliasesOfTuples)
{
  // With 20 levels, a list with the members from every route would have 3
  // million members.
  std::string src = union_fan_out(20, "(", ", None)",
    "  fun f(x: P20, e: E, n: None) =>\n"
    "    (let y, let z) = x");

  TEST_COMPILE(src.c_str());

  ast_t* type = type_of("y");
  ASSERT_ID(TK_UNIONTYPE, type);
  ASSERT_EQ((size_t)41, ast_childcount(type));
  ASSERT_TRUE(is_eqtype(type, type_of("e"), NULL, &opt));
  TEST_LOCAL_TYPE("z", "n");
}


TEST_F(LocalInferTest, RepeatedIsectAliases)
{
  std::string src =
    "trait val T1\n"
    "trait val T2\n"
    "trait val T3\n"
    "type A0 is (T1 & T2)\n"
    "type B0 is (T2 & T3)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "type A" + n + " is (A" + p + " & B" + p + ")\n";
    src += "type B" + n + " is (B" + p + " & A" + p + ")\n";
  }

  src +=
    "class C\n"
    "  fun f(x: A40, e: (T1 & T2 & T3)) =>\n"
    "    let z = x";

  TEST_COMPILE(src.c_str());
  TEST_LOCAL_TYPE("z", "e");
}


TEST_F(LocalInferTest, IsectAliasWithRedundantMember)
{
  const char* src =
    "trait val T1\n"
    "trait val T2 is T1\n"
    "type A is T2\n"
    "type B is (A & T1)\n"
    "class C\n"
    "  fun f(x: B, e: T2) =>\n"
    "    let z = x";

  TEST_COMPILE(src);
  TEST_LOCAL_TYPE("z", "e");
}


TEST_F(LocalInferTest, SameAliasAtTwoTupleDepths)
{
  // The element for `a` is String in P itself, and (String, U8) in the P that
  // is an element of the other tuple.
  const char* src =
    "type P is ((String, U8), Bool)\n"
    "class C\n"
    "  fun f(x: (P | (P, Bool)), e: (String | (String, U8))) =>\n"
    "    ((let a, _), _) = x";

  TEST_COMPILE(src);
  TEST_LOCAL_TYPE("a", "e");
}


TEST_F(LocalInferTest, UnionWithNonTupleMemberAfterAlias)
{
  const char* src =
    "type P is (String, U8)\n"
    "class C\n"
    "  fun f(x: (P | Bool)) =>\n"
    "    (let a, let b) = x";

  const char* errs[] = {"could not infer type of local", NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(LocalInferTest, NonTupleMemberInsideAlias)
{
  const char* src =
    "type P is (String, U8)\n"
    "type Q1 is (P | (U8, U8))\n"
    "type Q2 is (P | Bool)\n"
    "class C\n"
    "  fun f(x: (Q1 | Q2)) =>\n"
    "    (let a, let b) = x";

  const char* errs[] = {"could not infer type of local", NULL};
  DO(test_expected_errors(src, "expr", errs));
}
