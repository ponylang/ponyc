#include <gtest/gtest.h>
#include <platform.h>
#include <set>
#include <string>
#include <type/typeforms.h>
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

class TypeFormsTest : public PassTest
{
protected:
  struct Forms
  {
    size_t count;
    bool incomplete;

    // Each form, as "first, second".
    std::set<std::string> printed;
  };

  Forms forms_of(const char* a, const char* b)
  {
    type_forms_t forms;
    type_forms_init(&forms, type_of(a), type_of(b));

    Forms r;
    r.incomplete = forms.incomplete;
    r.count = r.incomplete ? 0 : type_forms_count(&forms);

    for(size_t i = 0; i < r.count; i++)
    {
      ast_t* first;
      ast_t* second;
      type_forms_get(&forms, i, &first, &second);
      std::string text = ast_print_type(first, opt.strtab);
      text += ", ";
      text += ast_print_type(second, opt.strtab);
      r.printed.insert(text);
    }

    type_forms_done(&forms);
    return r;
  }

  // The number of forms, or 0 when they can't all be listed. All forms must
  // differ.
  size_t distinct_forms(const char* a, const char* b)
  {
    Forms f = forms_of(a, b);
    EXPECT_EQ(f.count, f.printed.size()) << a << ", " << b;
    return f.count;
  }
};

TEST_F(TypeFormsTest, EachFormOfAPair)
{
  const char* src =
    "class C\n"
    "class G[X]\n"
    "interface Test\n"
    "  fun z(iso_arg: G[C iso], trn_arg: G[C trn^])\n";

  TEST_COMPILE(src);
  Forms f = forms_of("iso_arg", "trn_arg");
  std::set<std::string> expected = {
    "G[C iso] ref, G[C trn] ref", "G[C iso^] ref, G[C trn] ref",
    "G[C iso] ref, G[C trn^] ref", "G[C iso^] ref, G[C trn^] ref"};

  EXPECT_FALSE(f.incomplete);
  EXPECT_EQ(4u, f.count);
  EXPECT_EQ(expected, f.printed);
}

TEST_F(TypeFormsTest, OnlyIsoAndTrnTypeArgumentsVary)
{
  const char* src =
    "class C\n"
    "class G[X]\n"
    "interface Test\n"
    "  fun z[A, B: C iso, D: C #read](whole: C iso^, aliased: G[C iso!],\n"
    "    other_caps: G[(C ref, C val, C tag)],\n"
    "    param: G[A], iso_param: G[B], eph_param: G[A^],\n"
    "    nested: G[G[C iso]], iso_nested: G[G[C iso] iso],\n"
    "    in_union: G[(C iso | C trn | None)], in_tuple: G[(C iso, C ref)],\n"
    "    right: G[D->C iso], left: G[D->C ref])\n";

  TEST_COMPILE(src);
  EXPECT_EQ(1u, distinct_forms("whole", "whole"));
  EXPECT_EQ(1u, distinct_forms("other_caps", "whole"));
  EXPECT_EQ(1u, distinct_forms("aliased", "whole"));
  EXPECT_EQ(1u, distinct_forms("param", "whole"));
  EXPECT_EQ(1u, distinct_forms("iso_param", "whole"));
  EXPECT_EQ(2u, distinct_forms("eph_param", "whole"));
  EXPECT_EQ(2u, distinct_forms("nested", "whole"));
  EXPECT_EQ(4u, distinct_forms("iso_nested", "whole"));
  EXPECT_EQ(4u, distinct_forms("in_union", "whole"));
  EXPECT_EQ(2u, distinct_forms("in_tuple", "whole"));
  EXPECT_EQ(2u, distinct_forms("right", "whole"));
  EXPECT_EQ(1u, distinct_forms("left", "whole"));
}

TEST_F(TypeFormsTest, TypesInAnAliasVary)
{
  const char* src =
    "class C\n"
    "class G[X]\n"
    "type Iso is C iso^\n"
    "type Again is Iso\n"
    "type Of[X] is G[X]\n"
    "type Bang[X] is X!\n"
    "type Plain is (C ref | None)\n"
    "interface Test\n"
    "  fun z(one: G[Iso], two: G[Again], arg: Of[C iso],\n"
    "    in_arg: G[Of[C iso]], bang: G[Bang[C iso]], plain: G[Plain])\n";

  TEST_COMPILE(src);
  Forms f = forms_of("two", "plain");
  std::set<std::string> expected = {"G[C iso] ref, G[Plain] ref",
    "G[C iso^] ref, G[Plain] ref"};

  EXPECT_EQ(expected, f.printed);
  EXPECT_EQ(2u, distinct_forms("one", "plain"));
  EXPECT_EQ(2u, distinct_forms("arg", "plain"));
  EXPECT_EQ(2u, distinct_forms("in_arg", "plain"));
  EXPECT_EQ(1u, distinct_forms("bang", "plain"));
  EXPECT_EQ(1u, distinct_forms("plain", "plain"));
}

TEST_F(TypeFormsTest, FormsThatCantAllBeListed)
{
  const char* src =
    "class C\n"
    "class G[X]\n"
    "type Four is (C iso, C iso, C iso, C iso)\n"
    "type Rec is (C iso | G[Rec])\n"
    "type RecPlain is (C ref | G[RecPlain])\n"
    "interface Test\n"
    "  fun z(four: G[Four], five: G[(Four, C iso)], eight: G[(Four, Four)],\n"
    "    nine: G[(Four, Four, C iso)], none: C, rec: G[Rec],\n"
    "    rec_plain: G[RecPlain])\n";

  TEST_COMPILE(src);
  EXPECT_EQ(256u, distinct_forms("four", "four"));
  EXPECT_EQ(256u, distinct_forms("none", "eight"));
  EXPECT_EQ(0u, distinct_forms("four", "five"));
  EXPECT_EQ(0u, distinct_forms("nine", "none"));
  EXPECT_EQ(0u, distinct_forms("rec", "none"));
  EXPECT_EQ(1u, distinct_forms("rec_plain", "none"));
}

// Each alias holds the one before it in a type argument, so the long chain is
// deeper than the nesting that type_forms_init unfolds.
TEST_F(TypeFormsTest, DeeplyNestedAliases)
{
  std::string src =
    "class C\n"
    "class G[X]\n"
    "type A0 is C iso\n"
    "type P0 is C ref\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string prev = std::to_string(i - 1);
    src += "type A" + n + " is G[A" + prev + "]\n";
    src += "type P" + n + " is G[P" + prev + "]\n";
  }

  src +=
    "interface Test\n"
    "  fun z(short: G[A10], long: G[A40], plain: G[P40])\n";

  TEST_COMPILE(src.c_str());
  EXPECT_EQ(2u, distinct_forms("short", "plain"));
  EXPECT_EQ(0u, distinct_forms("long", "plain"));
  EXPECT_EQ(1u, distinct_forms("plain", "plain"));
}

// An alias in which nothing varies is unfolded once. That must not hide a type
// that varies beside it, or in the same alias inside a type argument.
TEST_F(TypeFormsTest, AliasesInWhichNothingVaries)
{
  const char* src =
    "class C\n"
    "class G[X]\n"
    "type A0 is C iso\n"
    "type A1 is (A0!, A0!)\n"
    "type A2 is (A1, A1)\n"
    "type A3 is (A2, A2)\n"
    "interface Test\n"
    "  fun z(fixed: G[A3], beside: G[(A3, C iso, A3)], none: None,\n"
    "    outside: (A0, A0), both: (A0, G[A0]), twice: (A0, G[A0], G[A0]))\n";

  TEST_COMPILE(src);
  EXPECT_EQ((size_t)1, distinct_forms("fixed", "fixed"));
  EXPECT_EQ((size_t)2, distinct_forms("beside", "fixed"));
  EXPECT_EQ((size_t)1, distinct_forms("outside", "none"));
  EXPECT_EQ((size_t)2, distinct_forms("both", "none"));
  EXPECT_EQ((size_t)4, distinct_forms("twice", "none"));
}

TEST_F(TypeFormsTest, SubtypeInAnyForm)
{
  const char* src =
    "class C\n"
    "class G[X]\n"
    "trait T[X]\n"
    "class K is T[C iso^]\n"
    "class Many[A, B, D, E, F]\n"
    "interface Two[X, Y]\n"
    "  fun two(): (G[X] | G[Y])\n"
    "type Nine[X] is (X, X, X, X, X, X, X, X, X)\n"
    "trait T2[X, Y]\n"
    "interface Test\n"
    "  fun z(k: K tag, t: T[C iso], tb: T[C iso!], tr: T[C ref],\n"
    "    nine_c: T2[Nine[C iso], C iso], nine_c_eph: T2[Nine[C iso], C iso^],\n"
    "    nine_eph_c: T2[Nine[C iso^], C iso],\n"
    "    nine_eph_ref: T2[Nine[C iso^], C ref],\n"
    "    c_nine: T2[C iso, Nine[C iso]],\n"
    "    ref_nine_eph: T2[C ref, Nine[C iso^]],\n"
    "    many: Many[C iso, C iso, C iso, C iso, C iso],\n"
    "    many_eph: Many[C iso^, C iso^, C iso^, C iso^, C iso^],\n"
    "    many_ref: Many[C iso^, C iso^, C iso^, C iso^, C ref],\n"
    "    two_a: Two[C iso, U8], two_b: Two[U8, C iso^],\n"
    "    two_c: Two[U8, C ref],\n"
    "    nine: T[(C iso, C iso, C iso, C iso, C iso, C iso, C iso, C iso,\n"
    "      C iso)], nine_eph: T[(C iso^, C iso^, C iso^, C iso^, C iso^,\n"
    "      C iso^, C iso^, C iso^, C iso^)])\n";

  TEST_COMPILE(src);

  struct Case
  {
    const char* sub;
    const char* super;
    bool result;
    bool stopped;
  };

  const Case cases[] = {
    {"k", "t", true, false},
    {"t", "k", false, false},
    {"k", "tb", false, false},
    {"k", "tr", false, false},
    // Ten types vary in the pair, but only two in each type argument.
    {"many", "many_eph", true, false},
    {"many", "many_ref", false, false},
    // The forms of both type arguments of an interface change together.
    {"two_a", "two_b", true, false},
    {"two_a", "two_c", false, false},
    // Too many types vary in one type argument, and the other decides.
    {"nine_c", "nine_eph_c", false, true},
    {"nine_c", "nine_eph_ref", false, false},
    {"c_nine", "ref_nine_eph", false, false},
    // Too many types vary in the first type argument, but it is equal as
    // written.
    {"nine_c", "nine_c_eph", true, false},
    {"nine", "nine_eph", false, true}};

  for(const Case& c: cases)
  {
    SCOPED_TRACE(std::string(c.sub) + " and " + c.super);
    bool stopped = !c.stopped;
    EXPECT_EQ(c.result, is_subtype_ignore_cap_any_form(type_of(c.sub),
      type_of(c.super), &stopped, &opt));
    EXPECT_EQ(c.stopped, stopped);
  }
}
