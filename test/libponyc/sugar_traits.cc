#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"


// Tests for sugar that is applied during the traits pass

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_EQUIV(src, expect) DO(test_equiv(src, "traits", expect, "traits"))


class SugarTraitTest : public PassTest
{};


TEST_F(SugarTraitTest, PrimitiveEqAdded)
{
  const char* short_form =
    "primitive Foo";

  const char* full_form =
    "primitive Foo\n"
    "  new create() => true\n"
    "  fun eq(that: Foo): Bool => this is that\n"
    "  fun ne(that: Foo): Bool => this isnt that";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTraitTest, PrimitiveEqAddedWithTypeArgs)
{
  const char* short_form =
    "trait T\n"

    "primitive Foo[A, B: T]";

  const char* full_form =
    "trait T\n"

    "primitive Foo[A, B: T]\n"
    "  new create() => true\n"
    "  fun eq(that: Foo[A, B]): Bool => this is that\n"
    "  fun ne(that: Foo[A, B]): Bool => this isnt that";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTraitTest, PrimitiveEqNotAddedIfAlreadyPresent)
{
  const char* short_form =
    "primitive Foo\n"
    "  fun eq() => None";

  const char* full_form =
    "primitive Foo\n"
    "  fun eq() => None\n"
    "  new create() => true\n"
    "  fun ne(that: Foo): Bool => this isnt that";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTraitTest, PrimitiveNeNotAddedIfAlreadyPresent)
{
  const char* short_form =
    "primitive Foo\n"
    "  fun ne() => None";

  const char* full_form =
    "primitive Foo\n"
    "  fun ne() => None\n"
    "  new create() => true\n"
    "  fun eq(that: Foo): Bool => this is that";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTraitTest, PrimitiveEqNotAddedIfInheritted)
{
  // Foo's eq is the one T provides, not one added for the primitive. Foo's ne
  // is still added.
  const char* src =
    "trait T\n"
    "  fun eq() => None\n"

    "primitive Foo is T";

  DO(test_compile(src, "traits"));

  ast_t* eq = lookup_member("Foo", "eq");
  ASSERT_ID(TK_FUN, eq);
  ASSERT_EQ(lookup_type("T"), ast_data(eq));
  ASSERT_EQ(0U, ast_childcount(ast_childidx(eq, 3)));

  ast_t* ne = lookup_member("Foo", "ne");
  ASSERT_ID(TK_FUN, ne);
  ASSERT_EQ(lookup_type("Foo"), ast_data(ne));
  ASSERT_EQ(1U, ast_childcount(ast_childidx(ne, 3)));
}
