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
    "class G[X: #any*]\n"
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
    "class G[X: #any*]\n"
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
    "class G[X: #any*]\n"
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

// Opt refers to itself. Its X^ varies for a C iso and not for a C ref, so an
// Opt[C ref] has one form, and the forms of an Opt[C iso] can't all be listed.
// P1 and P2 refer to each other, and nothing varies in them. V1 and V2 do too,
// and a C iso varies in them. `out_iso` and `out` aren't in a type argument,
// but the type arguments inside them still hold a C iso that varies.
TEST_F(TypeFormsTest, RecursiveAliases)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "type Opt[X] is (None | X | G[Opt[X^]])\n"
    "type I0 is C iso\n"
    "type P1 is (C ref | G[P2] | G[I0!])\n"
    "type P2 is (C box | G[P1] | G[P2])\n"
    "type V1 is (C ref | G[V2])\n"
    "type V2 is (C iso | G[V1])\n"
    "interface Test\n"
    "  fun z(none: None, opt_ref: G[Opt[C ref]], opt_iso: G[Opt[C iso]],\n"
    "    beside: G[(Opt[C ref], C iso)], out_ref: Opt[C ref],\n"
    "    out_iso: Opt[C iso], plain: G[P1], varying: G[V1], out: V1,\n"
    "    out_v2: V2)\n";

  TEST_COMPILE(src);
  EXPECT_EQ(1u, distinct_forms("opt_ref", "none"));
  EXPECT_EQ(1u, distinct_forms("out_ref", "none"));
  EXPECT_EQ(2u, distinct_forms("beside", "opt_ref"));
  EXPECT_EQ(1u, distinct_forms("plain", "plain"));
  EXPECT_EQ(0u, distinct_forms("opt_iso", "none"));
  EXPECT_EQ(0u, distinct_forms("out_iso", "none"));
  EXPECT_EQ(0u, distinct_forms("varying", "none"));
  EXPECT_EQ(0u, distinct_forms("out", "none"));

  // The C iso of V2 itself isn't in a type argument here. The one that varies
  // is in the V2 inside the V1.
  EXPECT_EQ(0u, distinct_forms("out_v2", "none"));
}

TEST_F(TypeFormsTest, SubtypeInAnyForm)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "trait T[X: #any*]\n"
    "class K is T[C iso^]\n"
    "class Many[A: #any*, B: #any*, D: #any*, E: #any*, F: #any*]\n"
    "interface Two[X, Y: #any*]\n"
    "  fun two(): (G[X] | G[Y])\n"
    "type Nine[X: #any*] is (X, X, X, X, X, X, X, X, X)\n"
    "type Rec[X: #any*] is (X | G[Rec[X]])\n"
    "trait T2[X: #any*, Y: #any*]\n"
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
    "    nine: T[Nine[C iso]], nine_eph: T[Nine[C iso^]],\n"
    "    nine_union: T[Nine[(C iso | None)]],\n"
    "    nine_mixed: T[Nine[(None | C iso^ | C iso)]],\n"
    "    nine_alias: T[Nine[C iso!]],\n"
    "    rec: T[Rec[C iso]], rec_eph: T[Rec[C iso^]])\n";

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
    {"nine_c", "nine_eph_ref", false, false},
    {"c_nine", "ref_nine_eph", false, false},
    // Too many types vary in the first type argument, but it is equal as
    // written.
    {"nine_c", "nine_c_eph", true, false},
    // Types that differ only in a `^`, or in the order and the repeats of a
    // union, need no list of forms.
    {"nine", "nine_eph", true, false},
    {"nine_c", "nine_eph_c", true, false},
    {"nine_union", "nine_mixed", true, false},
    {"nine", "nine_alias", false, true},
    // The body of a recursive alias can depend on each `^` in its arguments.
    {"rec", "rec_eph", false, true}};

  for(const Case& c: cases)
  {
    SCOPED_TRACE(std::string(c.sub) + " and " + c.super);
    bool stopped = !c.stopped;
    EXPECT_EQ(c.result, is_subtype_ignore_cap_any_form(type_of(c.sub),
      type_of(c.super), &stopped, &opt));
    EXPECT_EQ(c.stopped, stopped);
  }
}

// The forms of each pair can't all be listed: more than TYPE_FORMS_MAX types
// vary, or a recursive alias holds one. So the check goes member by member.
TEST_F(TypeFormsTest, SubtypeInAnyFormOfItsMembers)
{
  const char* src =
    "class C\n"
    "class G[X]\n"
    "trait T[X: #any*]\n"
    "trait T2[X]\n"
    "class K is T[C iso^]\n"
    "class L is T[C iso]\n"
    "type Four is (C iso, C iso, C iso, C iso)\n"
    "type Rec is (C iso | G[Rec])\n"
    "trait P[X: #any*, Y]\n"
    "class V is P[C iso^, Rec]\n"
    "class VGen[X] is P[X, X]\n"
    "interface I[X, Y, Z]\n"
    "  fun m(x: G[X], y: G[Y], z: G[Z])\n"
    "type Tuples is ((T[C iso], U8) | (G[Four], None) | (G[Four], U8))\n"
    "type Union is (T[C iso] | G[Four] | T2[Four])\n"
    "interface Test\n"
    "  fun z(k: K, tuples: Tuples, union: Union,\n"
    "    k_u8: (K, U8), k_none: (K, None), k_u8_u8: (K, U8, U8),\n"
    "    either_u8: ((K | L), U8), either_none: ((K | L), None),\n"
    "    k_or_l: (K | L), k_or_c: (K | C),\n"
    "    isect: (T[C iso] & T2[Four] & T2[Four]),\n"
    "    g_g: (G[Four], G[Four], G[C iso]), t_ref: T[C ref], any: Any,\n"
    "    in_tuple: (None, (Tuples | None)), k_deep: (None, (K, U8)),\n"
    "    c_deep: (None, (C, U8)), t2_c: T2[C ref],\n"
    "    kt2: (T[C iso^] & T2[Four] & P[Four, U8]),\n"
    "    i_four: I[Four, Four, C iso], v: V, c: C, v_gen: VGen[Rec],\n"
    "    p_rec: P[C iso, Rec], p_ref_rec: P[C ref, Rec],\n"
    "    p_or_t: (P[C iso, Rec] | T[C ref]), gen_or_v: (VGen[Rec] | V),\n"
    "    gen_none: (VGen[Rec], None), p_none: (P[C iso, Rec], None),\n"
    "    p_num: (P[C iso, Rec], U8), g_rec: G[Rec])\n";

  TEST_COMPILE(src);

  struct Case
  {
    const char* sub;
    const char* super;
    bool result;
    bool stopped;
  };

  const Case cases[] = {
    {"k_u8", "tuples", true, false},
    {"k_none", "tuples", false, false},
    {"k_u8_u8", "tuples", false, false},
    {"k", "tuples", false, false},
    {"k", "union", true, false},
    {"k_u8", "union", false, false},
    {"k_deep", "in_tuple", true, false},
    {"c_deep", "in_tuple", false, false},
    // K and L need different forms of T[C iso]. Each of them is compared with
    // it by itself.
    {"k_or_l", "union", true, false},
    {"k_or_c", "union", false, false},
    // No member of the pair on the left is a subtype of a single tuple type on
    // the right, and a tuple isn't split into one for each member of its union.
    {"either_u8", "tuples", false, false},
    {"either_none", "tuples", false, false},
    {"k", "isect", false, false},
    {"kt2", "union", true, false},
    {"kt2", "t2_c", false, false},
    {"kt2", "i_four", false, true},
    // Each type argument decides by itself.
    {"v", "p_rec", true, false},
    {"v", "p_ref_rec", false, false},
    {"v_gen", "p_rec", false, true},
    {"c", "p_rec", false, false},
    {"v", "g_rec", false, false},
    // A member that can't be decided leaves the whole undecided, unless another
    // member decides.
    {"v_gen", "p_or_t", false, true},
    {"gen_or_v", "p_rec", false, true},
    {"gen_none", "p_none", false, true},
    {"gen_none", "p_num", false, false},
    {"g_g", "t_ref", false, false},
    {"g_g", "any", true, false}};

  for(const Case& c: cases)
  {
    SCOPED_TRACE(std::string(c.sub) + " and " + c.super);
    bool stopped = !c.stopped;
    EXPECT_EQ(c.result, is_subtype_ignore_cap_any_form(type_of(c.sub),
      type_of(c.super), &stopped, &opt));
    EXPECT_EQ(c.stopped, stopped);
  }
}
