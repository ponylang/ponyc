#include <gtest/gtest.h>
#include <platform.h>

#include <algorithm>
#include <random>
#include <string>
#include <vector>

#include <type/alias.h>
#include <type/assemble.h>
#include <type/cap.h>
#include <type/compattype.h>
#include <type/reify.h>
#include <type/subtype.h>
#include <type/typealias.h>
#include <type/viewpoint.h>
#include <ast/ast.h>
#include <expr/match.h>
#include <pkg/program.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_VERIFY(src) DO(test_compile(src, "verify"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class AliasTest : public PassTest
{
protected:
  // Alias an arrow type and assert how its right side was treated.
  // short_circuit == true means alias() must return the input node unchanged
  // with an un-aliased right side (K->A); short_circuit == false means it must
  // return a fresh arrow whose right side is aliased (K->(A!)). Uses ASSERT,
  // so wrap calls in DO().
  void check_arrow_alias_type(ast_t* type, bool short_circuit)
  {
    // Guard the setup: a NULL or non-arrow type would otherwise make the
    // un-aliased assertion below pass vacuously.
    ASSERT_NE((void*)NULL, type);
    ASSERT_EQ(TK_ARROW, ast_id(type));

    ast_t* aliased = alias(type, &opt);
    token_id eph = type_eph(ast_childidx(aliased, 1));

    if(short_circuit)
    {
      // The arrow is returned unchanged: the same node, right side unmarked.
      ASSERT_EQ(type, aliased);
      ASSERT_EQ(TK_NONE, eph);
    }
    else
    {
      // A fresh arrow whose right side carries the alias marker. Free it so the
      // unattached node doesn't leak.
      ASSERT_NE(type, aliased);
      ASSERT_EQ(TK_ALIASED, eph);
      ast_free_unattached(aliased);
    }
  }

  void check_arrow_alias(const char* name, bool short_circuit)
  {
    DO(check_arrow_alias_type(type_of(name), short_circuit));
  }
};


TEST_F(AliasTest, TypesWithoutCapabilityAreNotSendable)
{
  token_id ids[] = {TK_DONTCARETYPE, TK_COMPILE_INTRINSIC, TK_FUNTYPE,
    TK_INFERTYPE, TK_ERRORTYPE};

  for(token_id id : ids)
  {
    ast_t* type = ast_blank(id);
    ASSERT_FALSE(sendable(type, &opt)) << ast_get_print(type);
    ast_free_unattached(type);
  }
}

// alias() of an unreduced arrow type K->A with a ref viewpoint aliases the
// right side, producing K->(A!), and an iso or trn viewpoint is aliased as a
// whole, (K->A)!. For viewpoints that are self-aliasing for every instantiation
// of A, either is over-conservative: alias(K->A) should be K->A, so the arrow
// is returned unchanged. A val viewpoint yields val, tag, or #share, and a box
// viewpoint those plus box. All of these alias to themselves.
//
// The short-circuit is not observable through ordinary compilation: box->A
// and box->A! already compare as mutual subtypes (box is see-through, so both
// reify to equal concrete caps). These tests therefore guard the alias()
// behaviour directly at the source. See issue #4969 and the val precedent in
// #4963.

// Each arrow type is exposed via an interface method parameter (the canonical
// pattern from type_check_subtype.cc / subtype_cache.cc): every parameter has
// a unique name and a typed annotation, so type_of(name) returns one
// well-defined AST per call.
static const char* TEST_SRC =
  "interface Test[A]\n"
  "  fun z(a_iso: iso->A, a_trn: trn->A, a_ref: ref->A,\n"
  "        a_val: val->A, a_box: box->A)";


// val and box viewpoints are self-aliasing, so alias() leaves the arrow's right
// side unmarked.
TEST_F(AliasTest, ArrowSelfAliasingViewpointShortCircuits)
{
  TEST_COMPILE(TEST_SRC);

  DO(check_arrow_alias("a_val", true));
  DO(check_arrow_alias("a_box", true));
}


// Flatten strips written ref->A to A (whose alias is A!). For an unreduced
// TK_ARROW(TK_REF, A), alias() marks the right side; this serves as the
// positive control for ArrowSelfAliasingViewpointShortCircuits.
TEST_F(AliasTest, ArrowRefViewpointAliasesRight)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* a_ref = type_of("a_ref");
  ASSERT_NE((void*)NULL, a_ref);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(a_ref));

  ast_t* a_aliased = alias(a_ref, &opt);
  ASSERT_NE(a_ref, a_aliased);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(a_aliased));
  ASSERT_EQ(TK_ALIASED, type_eph(a_aliased));
  ast_free_unattached(a_aliased);

  ast_t* ref_arrow = ast_from(a_ref, TK_ARROW);
  ast_append(ref_arrow, ast_from(a_ref, TK_REF));
  ast_append(ref_arrow, ast_dup(a_ref));
  DO(check_arrow_alias_type(ref_arrow, false));
  ast_free_unattached(ref_arrow);
}


TEST_F(AliasTest, ViewpointOnlyStepsRequiresRecordedFlag)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: C iso) => None";

  TEST_COMPILE(src);

  ast_t* c_iso = type_of("x");
  ASSERT_NE((void*)NULL, c_iso);

  ast_t* arrow = ast_from(c_iso, TK_ARROW);
  ast_append(arrow, ast_from(c_iso, TK_REF));
  ast_append(arrow, ast_dup(c_iso));
  arrow_mods_append(arrow, CAP_EPH_ALIAS, arrow);

  ASSERT_EQ((void*)NULL, viewpoint_only_steps(arrow, &opt));

  ast_setflag(arrow, AST_FLAG_RECORDED_STEPS);
  ast_t* resolved = viewpoint_only_steps(arrow, &opt);
  ASSERT_NE((void*)NULL, resolved);
  ASSERT_EQ(TK_NOMINAL, ast_id(resolved));
  ASSERT_EQ(TK_ISO, type_cap(resolved));
  ASSERT_EQ(TK_ALIASED, type_eph(resolved));
  ast_free_unattached(resolved);
  ast_free_unattached(arrow);
}


// An iso or trn viewpoint is aliased as a whole: (iso->A)! is the alias of
// what iso->A gives, a tag for a ref A, where iso->(A!) would still be an iso.
// alias() records the step on the arrow and leaves the right side unmarked.
TEST_F(AliasTest, ArrowIsoOrTrnViewpointAliasesWholeType)
{
  TEST_COMPILE(TEST_SRC);

  const char* names[] = {"a_iso", "a_trn"};

  for(const char* name : names)
  {
    ast_t* type = type_of(name);
    ASSERT_EQ(TK_ARROW, ast_id(type));
    ast_t* aliased = alias(type, &opt);
    ASSERT_NE(type, aliased) << name;
    ASSERT_EQ(TK_ARROW, ast_id(aliased)) << name;
    ASSERT_EQ(TK_NONE, type_eph(ast_childidx(aliased, 1))) << name;

    cap_eph_op_t ops[2];
    ASSERT_EQ((size_t)1, arrow_mods_ops(aliased, ops)) << name;
    ASSERT_EQ(CAP_EPH_ALIAS, ops[0]) << name;
    ast_free_unattached(aliased);
  }
}


// A left side that can be val takes the alias as a whole if the right side can
// be iso: (val->iso)! is a val, and val->(iso!) is a tag. For another right
// side, the two are the same and the right side takes the alias.
TEST_F(AliasTest, ArrowReadViewpointAliasesWholeTypeOnlyForIso)
{
  TEST_COMPILE(
    "class C\n"
    "interface Test[W: C #read]\n"
    "  fun z(w_iso: W->C iso, w_trn: W->C trn)");

  ast_t* whole = alias(type_of("w_iso"), &opt);
  ASSERT_EQ(TK_ARROW, ast_id(whole));
  ASSERT_EQ(TK_NONE, type_eph(ast_childidx(whole, 1)));
  cap_eph_op_t ops[2];
  ASSERT_EQ((size_t)1, arrow_mods_ops(whole, ops));
  ASSERT_EQ(CAP_EPH_ALIAS, ops[0]);
  ast_free_unattached(whole);

  ast_t* right = alias(type_of("w_trn"), &opt);
  ASSERT_EQ(TK_ARROW, ast_id(right));
  ASSERT_TRUE(arrow_mods_empty(right));
  ASSERT_EQ(TK_ALIASED, type_eph(ast_childidx(right, 1)));
  ast_free_unattached(right);
}


TEST_F(AliasTest, CompatArrowTypeParamAllowEphemeral)
{
  const char* src =
    "interface Test[T: Any #any, S: Any #send]\n"
    "  fun z(t_arrow: ref->T, t_eph: T^, s_arrow: ref->S, s_eph: S^)";

  TEST_COMPILE(src);

  ast_t* t_stripped = type_of("t_arrow");
  ast_t* t_eph = type_of("t_eph");
  ast_t* s_stripped = type_of("s_arrow");
  ast_t* s_eph = type_of("s_eph");

  ASSERT_NE((void*)NULL, t_stripped);
  ASSERT_NE((void*)NULL, t_eph);
  ASSERT_NE((void*)NULL, s_stripped);
  ASSERT_NE((void*)NULL, s_eph);

  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(t_stripped));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(t_eph));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(s_stripped));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(s_eph));

  ast_t* t_arrow = ast_from(t_stripped, TK_ARROW);
  ast_append(t_arrow, ast_from(t_stripped, TK_REF));
  ast_append(t_arrow, ast_dup(t_stripped));
  ast_t* s_arrow = ast_from(s_stripped, TK_ARROW);
  ast_append(s_arrow, ast_from(s_stripped, TK_REF));
  ast_append(s_arrow, ast_dup(s_stripped));

  ASSERT_EQ(TK_ARROW, ast_id(t_arrow));
  ASSERT_EQ(TK_ARROW, ast_id(s_arrow));

  EXPECT_TRUE(is_compat_type(t_arrow, t_eph, true, &opt));
  EXPECT_TRUE(is_compat_type(t_eph, t_arrow, true, &opt));
  EXPECT_FALSE(is_compat_type(t_arrow, t_eph, false, &opt));
  EXPECT_FALSE(is_compat_type(t_eph, t_arrow, false, &opt));

  EXPECT_TRUE(is_compat_type(s_arrow, s_eph, true, &opt));
  EXPECT_TRUE(is_compat_type(s_eph, s_arrow, true, &opt));
  EXPECT_FALSE(is_compat_type(s_arrow, s_eph, false, &opt));
  EXPECT_FALSE(is_compat_type(s_eph, s_arrow, false, &opt));

  ast_free_unattached(t_arrow);
  ast_free_unattached(s_arrow);
}


TEST_F(AliasTest, ConsumeAliasedAndNonAliasedMatrix)
{
  const char* src =
    "class A\n"
    "interface Test[\n"
    "  TIso: A iso, TTrn: A trn, TSend: Any #send, TAny: Any #any,\n"
    "  TRead: Any #read, TShare: Any #share, TAlias: Any #alias]\n"
    "  fun z(\n"
    "    a_iso: A iso, a_trn: A trn,\n"
    "    a_iso_a: A iso!, a_trn_a: A trn!, a_ref_a: A ref!,\n"
    "    a_val_a: A val!, a_box_a: A box!, a_tag_a: A tag!,\n"
    "    t_iso: TIso, t_trn: TTrn,\n"
    "    t_iso_a: TIso!, t_trn_a: TTrn!, t_send_a: TSend!,\n"
    "    t_any_a: TAny!, t_read_a: TRead!, t_share_a: TShare!,\n"
    "    t_alias_a: TAlias!)";

  TEST_COMPILE(src);

  struct Case
  {
    const char* name;
    token_id expected_kind;
    token_id expected_cap;
    token_id expected_eph;
    bool allow_iso;
    bool allow_trn;
    bool allow_ref;
    bool allow_val;
    bool allow_box;
    bool allow_tag;
  };

  const Case cases[] = {
    // Non-aliased controls.
    {"a_iso", TK_NOMINAL, TK_ISO, TK_NONE,
      true, true, true, true, true, true},
    {"a_trn", TK_NOMINAL, TK_TRN, TK_NONE,
      false, true, true, true, true, true},
    {"t_iso", TK_TYPEPARAMREF, TK_ISO, TK_NONE,
      true, true, true, true, true, true},
    {"t_trn", TK_TYPEPARAMREF, TK_TRN, TK_NONE,
      false, true, true, true, true, true},

    // Concrete aliased types.
    {"a_iso_a", TK_NOMINAL, TK_ISO, TK_ALIASED,
      false, false, false, false, false, true},
    {"a_trn_a", TK_NOMINAL, TK_TRN, TK_ALIASED,
      false, false, false, false, true, true},
    {"a_ref_a", TK_NOMINAL, TK_REF, TK_ALIASED,
      false, false, true, false, true, true},
    {"a_val_a", TK_NOMINAL, TK_VAL, TK_ALIASED,
      false, false, false, true, true, true},
    {"a_box_a", TK_NOMINAL, TK_BOX, TK_ALIASED,
      false, false, false, false, true, true},
    {"a_tag_a", TK_NOMINAL, TK_TAG, TK_ALIASED,
      false, false, false, false, false, true},

    // Generic aliased type parameters (concrete-constrained and cap-set).
    {"t_iso_a", TK_TYPEPARAMREF, TK_ISO, TK_ALIASED,
      false, false, false, false, false, true},
    {"t_trn_a", TK_TYPEPARAMREF, TK_TRN, TK_ALIASED,
      false, false, false, false, true, true},
    {"t_send_a", TK_TYPEPARAMREF, TK_CAP_SEND, TK_ALIASED,
      false, false, false, false, false, true},
    {"t_any_a", TK_TYPEPARAMREF, TK_CAP_ANY, TK_ALIASED,
      false, false, false, false, false, true},
    {"t_read_a", TK_TYPEPARAMREF, TK_CAP_READ, TK_ALIASED,
      false, false, false, false, true, true},
    {"t_share_a", TK_TYPEPARAMREF, TK_CAP_SHARE, TK_ALIASED,
      false, false, false, false, false, true},
    {"t_alias_a", TK_TYPEPARAMREF, TK_CAP_ALIAS, TK_ALIASED,
      false, false, false, false, false, true},
  };

  const token_id target_caps[] = {
    TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG
  };

  for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
  {
    const Case& c = cases[i];
    ast_t* type = type_of(c.name);
    ASSERT_NE((void*)NULL, type) << c.name;
    ASSERT_EQ(c.expected_kind, ast_id(type)) << c.name;
    ASSERT_EQ(c.expected_cap, type_cap(type)) << c.name;
    ASSERT_EQ(c.expected_eph, type_eph(type)) << c.name;

    const bool expected_allow[] = {
      c.allow_iso, c.allow_trn, c.allow_ref,
      c.allow_val, c.allow_box, c.allow_tag
    };

    token_id expected_explicit_eph =
      (c.expected_eph == TK_NONE) ? TK_EPHEMERAL : c.expected_eph;

    for(size_t j = 0; j < sizeof(target_caps) / sizeof(target_caps[0]); j++)
    {
      ast_t* consumed = consume_type(type, target_caps[j], false, type, &opt);

      if(expected_allow[j])
      {
        ASSERT_NE((void*)NULL, consumed) << c.name << " -> cap index " << j;
        token_id want_cap = target_caps[j];
        token_id want_eph = expected_explicit_eph;

        if(c.expected_kind == TK_TYPEPARAMREF)
        {
          // Consuming an open type parameter to a concrete capability
          // canonicalizes against its declared constraint (TIso tag -> TIso!,
          // TTrn box -> TTrn!) and drops ephemerality on capabilities that do
          // not track it (ref, val, box, tag).
          if((c.expected_cap == TK_ISO) && (want_cap == TK_TAG))
          {
            want_cap = TK_ISO;
            want_eph = TK_ALIASED;
          } else if((c.expected_cap == TK_TRN) && (want_cap == TK_BOX)) {
            want_cap = TK_TRN;
            want_eph = TK_ALIASED;
          } else if((want_cap != TK_ISO) && (want_cap != TK_TRN)) {
            want_eph = TK_NONE;
          }
        }

        EXPECT_EQ(want_cap, type_cap(consumed))
          << c.name << " -> cap index " << j;
        EXPECT_EQ(want_eph, type_eph(consumed))
          << c.name << " -> cap index " << j;
        ast_free_unattached(consumed);
      }
      else
      {
        EXPECT_EQ((void*)NULL, consumed) << c.name << " -> cap index " << j;
        if(consumed != NULL)
          ast_free_unattached(consumed);
      }
    }

    ast_t* bare = consume_type(type, TK_NONE, false, NULL, &opt);
    ASSERT_NE((void*)NULL, bare) << c.name << " bare";
    EXPECT_EQ(c.expected_cap, type_cap(bare)) << c.name << " bare";
    EXPECT_EQ(expected_explicit_eph, type_eph(bare))
      << c.name << " bare";
    ast_free_unattached(bare);

    ast_t* unaliased = consume_type(type, TK_ALIASED, false, NULL, &opt);
    ASSERT_NE((void*)NULL, unaliased) << c.name << " unaliased";
    EXPECT_EQ(c.expected_cap, type_cap(unaliased))
      << c.name << " unaliased";
    token_id expected_unaliased_eph =
      (c.expected_eph == TK_ALIASED) ? TK_NONE : TK_EPHEMERAL;
    EXPECT_EQ(expected_unaliased_eph,
      type_eph(unaliased))
      << c.name << " unaliased";
    ast_free_unattached(unaliased);
  }
}


TEST_F(AliasTest, ConsumeEphemeralInputMatrix)
{
  const char* src =
    "class A\n"
    "interface Test\n"
    "  fun z(a_iso: A iso^, a_trn: A trn^, a_ref: A ref^)";

  TEST_COMPILE(src);

  const token_id target_caps[] = {
    TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG
  };

  struct Case
  {
    const char* name;
    token_id expected_cap;
    bool allow_ephemeral;
    bool expect_non_null[6];
  };

  const Case cases[] = {
    {"a_iso", TK_ISO, false, {false, false, false, false, false, false}},
    {"a_trn", TK_TRN, false, {false, false, false, false, false, false}},
    {"a_iso", TK_ISO, true,  {true,  true,  true,  true,  true,  true}},
    {"a_trn", TK_TRN, true,  {false, true,  true,  true,  true,  true}},
    {"a_ref", TK_REF, false, {false, false, true,  false, true,  true}},
  };

  for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
  {
    const Case& c = cases[i];
    ast_t* type = type_of(c.name);
    ASSERT_NE((void*)NULL, type) << c.name;
    ASSERT_EQ(TK_NOMINAL, ast_id(type)) << c.name;
    ASSERT_EQ(c.expected_cap, type_cap(type)) << c.name;
    ASSERT_EQ(TK_EPHEMERAL, type_eph(type)) << c.name;

    for(size_t j = 0; j < sizeof(target_caps) / sizeof(target_caps[0]); j++)
    {
      ast_t* consumed =
        consume_type(type, target_caps[j], c.allow_ephemeral, type,
          &opt);

      if(c.expect_non_null[j])
      {
        ASSERT_NE((void*)NULL, consumed)
          << c.name << " allow=" << c.allow_ephemeral << " cap=" << j;
        EXPECT_EQ(target_caps[j], type_cap(consumed))
          << c.name << " allow=" << c.allow_ephemeral << " cap=" << j;
        EXPECT_EQ(TK_EPHEMERAL, type_eph(consumed))
          << c.name << " allow=" << c.allow_ephemeral << " cap=" << j;
        ast_free_unattached(consumed);
      }
      else
      {
        EXPECT_EQ((void*)NULL, consumed)
          << c.name << " allow=" << c.allow_ephemeral << " cap=" << j;
        if(consumed != NULL)
          ast_free_unattached(consumed);
      }
    }
  }
}


TEST_F(AliasTest, ConsumeAliasedIsoRejectsInvalidCaps)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f_iso(a: A iso) => let x = a; consume iso x\n"
    "  fun f_trn(a: A iso) => let x = a; consume trn x\n"
    "  fun f_ref(a: A iso) => let x = a; consume ref x\n"
    "  fun f_val(a: A iso) => let x = a; consume val x\n"
    "  fun f_box(a: A iso) => let x = a; consume box x\n";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(AliasTest, ConsumeAliasedTrnRejectsInvalidCaps)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f_iso(a: A trn) => let x = a; consume iso x\n"
    "  fun f_trn(a: A trn) => let x = a; consume trn x\n"
    "  fun f_ref(a: A trn) => let x = a; consume ref x\n"
    "  fun f_val(a: A trn) => let x = a; consume val x\n";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(AliasTest, ConsumeAliasedValidConversionsAndControls)
{
  const char* src =
    "class A\n"
    "  var v: U64 = 0\n"
    "primitive P\n"
    "  fun iso_aliased(a: A iso) =>\n"
    "    let x1 = a\n"
    "    let t1: A tag = consume tag x1\n"
    "    let x2 = a\n"
    "    let t2: A tag = consume x2\n"
    "  fun trn_aliased(a: A trn) =>\n"
    "    let x1 = a\n"
    "    let b1: A box = consume box x1\n"
    "    let x2 = a\n"
    "    let t1: A tag = consume tag x2\n"
    "    let x3 = a\n"
    "    let b2: A box = consume x3\n"
    "  fun other_aliased(r1: A ref!, r2: A ref!, v: A val!, b: A box!,\n"
    "    t: A tag!) =>\n"
    "    let r_out: A ref = consume ref r1\n"
    "    let b1: A box = consume box r2\n"
    "    let v1: A val = consume val v\n"
    "    let b2: A box = consume box b\n"
    "    let t1: A tag = consume tag t\n"
    "  fun non_aliased(a1: A iso, a2: A trn) =>\n"
    "    let v1: A val = consume val a1\n"
    "    let r1: A ref = consume ref a2\n"
    "  fun as_casts(u1: (A iso | None), u2: (A trn | None),\n"
    "    u3: (A iso | None), u4: (A trn | None)) ? =>\n"
    "    let c1: A iso = (consume u1) as A iso^\n"
    "    let c2: A trn = (consume u2) as A trn^\n"
    "    ((consume u3) as A iso).v = 1\n"
    "    ((consume u4) as A trn).v = 1\n";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, ConsumeAliasedRefValBoxTagRejectsInvalidCaps)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f_ref(x: A ref!) => consume val x\n"
    "  fun f_val(x: A val!) => consume ref x\n"
    "  fun f_box(x: A box!) => consume val x\n"
    "  fun f_tag(x: A tag!) => consume box x\n";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(AliasTest, ConsumeAliasedGenericTypeParamIsoRejectsInvalidCaps)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f_iso[T: A iso](x: T!) => consume iso x\n"
    "  fun f_trn[T: A iso](x: T!) => consume trn x\n"
    "  fun f_ref[T: A iso](x: T!) => consume ref x\n"
    "  fun f_val[T: A iso](x: T!) => consume val x\n"
    "  fun f_box[T: A iso](x: T!) => consume box x\n";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(AliasTest, ConsumeAliasedGenericTypeParamTrnRejectsInvalidCaps)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f_iso[T: A trn](x: T!) => consume iso x\n"
    "  fun f_trn[T: A trn](x: T!) => consume trn x\n"
    "  fun f_ref[T: A trn](x: T!) => consume ref x\n"
    "  fun f_val[T: A trn](x: T!) => consume val x\n";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(AliasTest, ConsumeAliasedGenericTypeParamValidAndControls)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun g_iso_non_aliased[T: A iso](x: T) =>\n"
    "    let y = consume val x\n"
    "  fun g_trn_non_aliased[T: A trn](x: T) =>\n"
    "    let y = consume ref x\n"
    "  fun g_iso_tag[T: A iso](x: T!) =>\n"
    "    let y = consume tag x\n"
    "  fun g_iso_bare[T: A iso](x: T!) =>\n"
    "    let y: A tag = consume x\n"
    "  fun g_trn_box[T: A trn](x: T!) =>\n"
    "    let y = consume box x\n"
    "  fun g_trn_tag[T: A trn](x: T!) =>\n"
    "    let y = consume tag x\n"
    "  fun g_trn_bare[T: A trn](x: T!) =>\n"
    "    let y: A box = consume x\n"
    "  fun g_send_tag[T: Any #send](x: T!) =>\n"
    "    let y: Any tag = consume tag x\n"
    "  fun g_send_bare[T: Any #send](x: T!) =>\n"
    "    let y: Any tag = consume x\n"
    "  fun g_any_tag[T: Any #any](x: T!) =>\n"
    "    let y: Any tag = consume tag x\n"
    "  fun g_any_bare[T: Any #any](x: T!) =>\n"
    "    let y: Any tag = consume x\n"
    "  fun g_read_box[T: Any #read](x: T!) =>\n"
    "    let y: Any box = consume box x\n"
    "  fun g_read_tag[T: Any #read](x: T!) =>\n"
    "    let y = consume tag x\n"
    "  fun g_read_bare[T: Any #read](x: T!) =>\n"
    "    let y: Any box = consume x\n"
    "  fun g_share_tag[T: Any #share](x: T!) =>\n"
    "    let y: Any tag = consume tag x\n"
    "  fun g_share_bare[T: Any #share](x: T!) =>\n"
    "    let y: Any tag = consume x\n"
    "  fun g_alias_tag[T: Any #alias](x: T!) =>\n"
    "    let y: Any tag = consume tag x\n"
    "  fun g_alias_bare[T: Any #alias](x: T!) =>\n"
    "    let y: Any tag = consume x\n";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, ConsumeAliasedGenericCapSetRejectsInvalidCaps)
{
  const char* src =
    "primitive P\n"
    "  fun f_send[T: Any #send](x: T!) => consume val x\n"
    "  fun f_any[T: Any #any](x: T!) => consume box x\n"
    "  fun f_read[T: Any #read](x: T!) => consume val x\n"
    "  fun f_share[T: Any #share](x: T!) => consume val x\n"
    "  fun f_alias[T: Any #alias](x: T!) => consume box x\n";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(AliasTest, ConsumeAliasedCompoundTypesRejectInvalidCaps)
{
  // Each union and tuple sibling is val-consumable so consume val fails
  // specifically on the aliased iso! or trn! component. The trn! cases place
  // the aliased member second so cleanup after partial consumption is also
  // exercised. An intersection's members have one capability, so consuming its
  // first member fails.
  const char* src =
    "class A\n"
    "class B\n"
    "type AI is A iso!\n"
    "type AT is A trn!\n"
    "trait T1\n"
    "trait T2\n"
    "class C\n"
    "  fun f_iso_union(x: (A iso! | None)) => consume val x\n"
    "  fun f_iso_tuple(x: (A iso!, B val)) => consume val x\n"
    "  fun f_iso_alias(x: AI) => consume val x\n"
    "  fun f_iso_isect(x: (T1 iso! & T2 iso!)) => consume val x\n"
    "  fun box f_iso_arrow(x: this->A iso!) => consume val x\n"
    "  fun f_trn_union(x: (None | A trn!)) => consume val x\n"
    "  fun f_trn_tuple(x: (B val, A trn!)) => consume val x\n"
    "  fun f_trn_alias(x: AT) => consume val x\n"
    "  fun f_trn_isect(x: (T2 trn! & T1 trn!)) => consume val x\n"
    "  fun box f_trn_arrow(x: this->A trn!) => consume val x\n";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(AliasTest, ConsumeAliasedCompoundTypesValidConversions)
{
  const char* src =
    "class A\n"
    "class B\n"
    "type AI is A iso!\n"
    "type AT is A trn!\n"
    "trait T1\n"
    "trait T2\n"
    "class C\n"
    "  fun f_iso_union(x: (A iso! | None)) =>\n"
    "    let y: (A tag | None tag) = consume tag x\n"
    "  fun f_iso_tuple(x: (A iso!, B val)) =>\n"
    "    let y: (A tag, B tag) = consume tag x\n"
    "  fun f_iso_alias(x: AI) =>\n"
    "    let y: A tag = consume tag x\n"
    "  fun f_iso_isect(x: (T1 iso! & T2 iso!)) =>\n"
    "    let y: (T1 tag & T2 tag) = consume tag x\n"
    "  fun box f_iso_arrow(x: this->A iso!) =>\n"
    "    let y: A tag = consume tag x\n"
    "  fun f_trn_union(x: (None | A trn!)) =>\n"
    "    let y: (None box | A box) = consume box x\n"
    "  fun f_trn_tuple(x: (B val, A trn!)) =>\n"
    "    let y: (B box, A box) = consume box x\n"
    "  fun f_trn_alias(x: AT) =>\n"
    "    let y: A box = consume box x\n"
    "  fun f_trn_isect(x: (T2 trn! & T1 trn!)) =>\n"
    "    let y: (T2 box & T1 box) = consume box x\n"
    "  fun box f_trn_arrow(x: this->A trn!) =>\n"
    "    let y: A box = consume box x\n";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, AliasedTupleTypeAliasAliasesEachElement)
{
  // IsoPair! is (String iso!, U8 val), so an IsoPair can be aliased as one.
  const char* src =
    "type IsoPair is (String iso, U8)\n"
    "primitive P\n"
    "  fun f(x: IsoPair) =>\n"
    "    let a: IsoPair! = x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, EphemeralTupleTypeAliasMakesEachElementEphemeral)
{
  // IsoPair^ is (String iso^, U8 val^), so its String can become a val.
  const char* src =
    "type IsoPair is (String iso, U8)\n"
    "primitive P\n"
    "  fun f(x: IsoPair): IsoPair^ =>\n"
    "    consume x\n"
    "  fun g(x: IsoPair) =>\n"
    "    let v: (String val, U8) = f(consume x)";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasedTupleInsideAliasUnionAliasesEachElement)
{
  // M! is ((String iso!, U8 val) | None val).
  const char* src =
    "type M is ((String iso, U8) | None)\n"
    "primitive P\n"
    "  fun f(x: M) =>\n"
    "    let a: M! = x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasedNestedTupleAliasesEachElement)
{
  const char* src =
    "type N is ((String iso, U8), U8)\n"
    "primitive P\n"
    "  fun f(x: N) =>\n"
    "    let a: N! = x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasedTupleOnViewpointRightAliasesEachElement)
{
  // V is (String iso, U8 val), and V! is (String iso!, U8 val).
  const char* src =
    "type V is ref->(String iso, U8)\n"
    "primitive P\n"
    "  fun f(x: V) =>\n"
    "    let a: V! = x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasedTupleWithTypeParameterElementAliasesEachElement)
{
  const char* src =
    "type Q[A] is (A, U8)\n"
    "primitive P\n"
    "  fun f[A: String iso](x: Q[A]) =>\n"
    "    let a: Q[A]! = x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndModifierOnUnionApplyToTupleElements)
{
  // The `ref!` applies to each element of the tuple, so M ref! is
  // ((String ref, U8 ref) | Foo ref).
  const char* src =
    "class Foo\n"
    "type M is ((String iso, U8) | Foo)\n"
    "primitive P\n"
    "  fun f(x: ((String ref, U8 ref) | Foo ref)) =>\n"
    "    let a: M ref! = x\n"
    "  fun g(x: M ref!): ((String ref, U8 ref) | Foo ref) => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasedTupleTypeAliasIsNotItsUnaliasedType)
{
  // IsoPair! is (String iso!, U8 val), which isn't an IsoPair^.
  const char* src =
    "type IsoPair is (String iso, U8)\n"
    "primitive P\n"
    "  fun f(x: IsoPair!): IsoPair^ =>\n"
    "    consume x";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(AliasTest, BareAliasedOnEphemeralAliasCombines)
{
  // S! is String iso, as P[S]! is.
  const char* src =
    "type S is String iso^\n"
    "type P[T: #any*] is T\n"
    "primitive Q\n"
    "  fun f(x: S!): String iso^ => consume x\n"
    "  fun g(x: S!): P[S]! => consume x\n"
    "  fun h(x: P[S]!): S! => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareEphemeralOnAliasedAliasCombines)
{
  // A^ is String iso!, as P[A]^ is.
  const char* src =
    "type A is String iso!\n"
    "type P[T] is T\n"
    "primitive Q\n"
    "  fun f(x: A^): P[A]^ => consume x\n"
    "  fun g(x: P[A]^): A^ => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareEphemeralThroughAliasChainCombines)
{
  const char* src =
    "type A is String iso!\n"
    "type A2 is A\n"
    "type P[T] is T\n"
    "primitive Q\n"
    "  fun f(x: A2^): P[A]^ => consume x\n"
    "  fun g(x: P[A]^): A2^ => consume x";

  TEST_COMPILE(src);
}

// A default type argument is filled in when A has no capability yet.
TEST_F(AliasTest, DefaultTypeArgumentAddsAModifierToTheOneOfItsArgument)
{
  const struct
  {
    const char* constraint;
    const char* with_default;
    const char* same;
    const char* other;
  } rows[] =
  {
    {"C #any*", "Aliased[A!]", "Id[A!]!", "A!"},
    {"C #any*", "Aliased[A^]", "Id[A^]!", "A!"},
    {"C #any*", "Consumed[A!]", "Id[A!]^", "A!"},
    {"C #any*", "Consumed[A^]", "A^", "A!"},
    // The first modifier is in an alias, whose own type parameter has none.
    {"C #any*", "AliasThenDefault[A]", "Id[A!]^", "A"},
    {"C #any*", "ConsumeThenDefault[A]", "Id[A^]!", "A"},
    // An alias whose whole body is one of those isn't just another name for its
    // type argument.
    {"C #any*", "Renamed[A]", "Id[A!]^", "A"},
    {"C #any*", "Renamed[A!]", "Id[Id[A!]!]^", "A!"},
    {"C #any*", "RenamedTwice[A]", "Id[A!]^", "A"},

    // Without an iso^ and a trn^, one modifier can stand for two.
    {"C #any", "Consumed[A!]", "A!", "A"},
    {"C #any", "Aliased[A^]", "A", "A!"},
    {"C #any", "Renamed[A]", "A!", "A"},
    {"C #send", "Consumed[A!]", "A!", "A^"},
    {"C #send", "Aliased[A^]", "A", "A^"},
    {"C trn", "Aliased[A!]", "A!", "A"},
    {"C trn", "Aliased[A^]", "A", "A!"}
  };

  for(const auto& row : rows)
  {
    for(bool same : {true, false})
    {
      std::string src = std::string("class C\n"
        "class Box[X: Any #any*]\n"
        "type Id[X: Any #any*] is X\n"
        "type Aliased[X: Any #any*, Y: Any #any* = X!] is Y\n"
        "type Consumed[X: Any #any*, Y: Any #any* = X^] is Y\n"
        "type AliasThenDefault[X: Any #any*] is Consumed[X!]\n"
        "type ConsumeThenDefault[X: Any #any*] is Aliased[X^]\n"
        "type Renamed[X: Any #any*] is AliasThenDefault[X]\n"
        "type RenamedTwice[X: Any #any*] is Renamed[X]\n"
        "primitive P\n"
        "  fun f[A: ") + row.constraint + "](a: Box[" + row.with_default +
        "]): Box[" + (same ? row.same : row.other) + "] => a\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(same)
        TEST_COMPILE(src.c_str());
      else
        TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

// A `!` or a `^` in a default applies to the whole viewpoint. If B is a C ref,
// (iso->B)! is a C tag, but iso->(B!) is a C iso.
TEST_F(AliasTest, DefaultTypeArgumentAddsAModifierToAViewpoint)
{
  const struct
  {
    const char* params;
    const char* with_default;
    const char* args;
    const char* same;
    const char* other;
  } rows[] =
  {
    {"B: C iso", "Aliased[(iso->B)]", "C iso", "C tag", "C iso"},
    {"B: C ref", "Aliased[(iso->B)]", "C ref", "C tag", "C iso"},
    {"B: C trn", "Aliased[(trn->B)]", "C trn", "C box", "C trn"},
    {"B: C iso", "Consumed[(iso->B)]", "C iso", "C iso^", "C iso"},
    {"A: C iso, B: C ref", "Aliased[(A->B)]", "C iso, C ref", "C tag",
      "C iso"},
    {"A: C iso, B: C ref", "Consumed[(A->B)]", "C iso, C ref", "C iso^",
      "C iso"},
    {"A: C #read, B: C iso", "Aliased[(A->B)]", "C val, C iso", "C val",
      "C tag"}
  };

  for(const auto& row : rows)
  {
    for(bool same : {true, false})
    {
      std::string box = std::string("Box[") + row.with_default + "]";
      std::string src = std::string("class C\n"
        "class Box[X: Any #any*]\n"
        "type Aliased[X: Any #any*, Y: Any #any* = X!] is Y\n"
        "type Consumed[X: Any #any*, Y: Any #any* = X^] is Y\n"
        "primitive P\n"
        "  fun f[") + row.params + "](): " + box + " => " + box + "\n"
        "  fun g(): Box[" + (same ? row.same : row.other) + "] => f[" +
        row.args + "]()\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(same)
        TEST_COMPILE(src.c_str());
      else
        TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

// The type parameter that the default is for can be on any definition.
TEST_F(AliasTest, DefaultOfATypeParameterAddsAModifierToTheOneOfItsArgument)
{
  const char* const definitions[] =
  {
    "class K[A: C #any*, B: C #any* = Consumed[A!]]\n"
    "primitive P\n"
    "  fun f[A: C #any*](a: K[A]): K[A, %s] => a\n",

    "type K[A: C #any*, B: C #any* = Consumed[A!]] is Box[B]\n"
    "primitive P\n"
    "  fun f[A: C #any*](a: K[A]): Box[%s] => a\n",

    "primitive P\n"
    "  fun g[A: C #any*, B: C #any* = Consumed[A!]](): Box[B] => Box[B]\n"
    "  fun f[A: C #any*](): Box[%s] => g[A]()\n"
  };

  for(const char* definition : definitions)
  {
    for(bool same : {true, false})
    {
      std::string text(definition);
      text.replace(text.find("%s"), 2, same ? "Id[A!]^" : "A!");

      std::string src = std::string("class C\n"
        "class Box[X: Any #any*]\n"
        "type Id[X: Any #any*] is X\n"
        "type Consumed[X: Any #any*, Y: Any #any* = X^] is Y\n") + text +
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(same)
        TEST_COMPILE(src.c_str());
      else
        TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

// A default can add a `!` or a `^` to an argument that already has one. No type
// argument for A can be ephemeral here, so the two do the same as one or none.
TEST_F(AliasTest, DefaultTypeArgumentInAConstraintOrACondition)
{
  const struct
  {
    const char* function;
    const char* error;
  } rows[] =
  {
    {"fun f[A: C val, B: Aliased[A!]](c: C val): B => c", NULL},
    {"fun f[A: C ref, B: Aliased[A!]](c: C ref): B => c", NULL},
    {"fun f[A: C #send, B: Aliased[A!]](c: C val): B => c", NULL},
    {"fun f[A: C #read, B: C #send]() => "
      "iftype B <: (Consumed[A!] | C tag) then OnlyShare[B] end", NULL},
    {"fun f[A: C trn, B: Aliased[A!]](c: C ref): B => c", NULL},
    {"fun f[A: C ref, B: Aliased[A!]](c: C box): B => c",
      "function body isn't the result type"},
    {"fun f[A: C ref, B: Consumed[A!]](c: C ref): B => c",
      "can't use an ephemeral (^) type in a type parameter constraint"},
    {"fun f[A: C trn, B: Aliased[A!]](c: C tag): B => c",
      "function body isn't the result type"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "type Aliased[X: Any #any*, Y: Any #any* = X!] is Y\n"
      "type Consumed[X: Any #any*, Y: Any #any* = X^] is Y\n"
      "primitive OnlyShare[X: C #share]\n"
      "primitive P\n  ") + row.function + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.error == NULL)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), row.error);
  }
}

// `(A^)!` changes an iso^ to an iso, and doesn't change the type arguments of a
// class.
TEST_F(AliasTest, DefaultTypeArgumentKeepsTheTypeArgumentsOfAClass)
{
  const char* boxed = "Box[AliasedDefault[A^]]";
  const char* two = "Two[A^]";

  const struct
  {
    const char* argument;
    const char* result;
    const char* expected;
    bool ok;
  } rows[] =
  {
    {"G[C iso^] ref", boxed, "Box[G[C iso^] ref]", true},
    {"G[C iso^] ref", boxed, "Box[G[C iso] ref]", false},
    {"G[C iso^] ref", "Box[(AliasedDefault[A^] | None)]",
      "Box[(G[C iso^] ref | None)]", true},
    {"G[C iso^] ref", two, "Two[G[C iso^] ref, G[C iso^] ref]", true},
    {"G[C iso^] ref", two, "Two[G[C iso^] ref, G[C iso] ref]", false},

    {"C iso^", boxed, "Box[C iso]", true},
    {"C iso^", boxed, "Box[C iso^]", false},
    {"C iso", boxed, "Box[C iso]", true},
    {"C trn^", boxed, "Box[C trn]", true},
    {"G[C iso^] iso^", boxed, "Box[G[C iso^] iso]", true},
    {"G[C iso^] iso^", boxed, "Box[G[C iso] iso]", false},

    {"(G[C iso^] iso, C iso^)", boxed, "Box[(G[C iso^] iso, C iso)]", true},
    {"(G[C iso^] iso, C iso^)", boxed, "Box[(G[C iso] iso, C iso)]", false},
    {"(G[C iso^] iso^ | None)", boxed, "Box[(G[C iso^] iso | None)]", true},
    {"(G[C iso^] iso^ | None)", boxed, "Box[(G[C iso] iso | None)]", false},
    {"Alias^", boxed, "Box[Alias]", true},
    {"Alias^", boxed, "Box[G[C iso] iso]", false}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "class G[X: Any #any*]\n"
      "class Box[X: Any #any*]\n"
      "class Two[X: Any #any*, Y: Any #any* = X!]\n"
      "type Alias is G[C iso^] iso\n"
      "type AliasedDefault[X: Any #any*, Y: Any #any* = X!] is Y\n"
      "primitive P\n"
      "  fun f[A: Any #any*](): ") + row.result + " => " + row.result + "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: " + row.expected + " = P.f[" + row.argument + "]()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.ok)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  }
}

// The same for a value whose type parameter has the class as its constraint.
TEST_F(AliasTest, AliasOfAnEphemeralKeepsTheTypeArgumentsOfAConstraint)
{
  for(const std::string set : {"#any*", "#send*"})
  {
    // `let x` adds a `!`. `y` already has one.
    for(const char* value : {"    let z: %s = y\n",
      "    let x = g[A]()\n    let z: %s = x\n"})
    {
      for(const char* expected : {"G[C iso^] tag", "G[C iso] tag"})
      {
        std::string body(value);
        body.replace(body.find("%s"), 2, expected);

        std::string src = "class C\n"
          "class G[X: C #any*]\n"
          "type Id[X: Any #any*] is X\n"
          "primitive P\n"
          "  fun g[A: G[C iso^] " + set + "](): A^ => g[A]()\n"
          "  fun f[A: G[C iso^] " + set + "](y: Id[A^]!) =>\n" +
          body +
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(std::string(expected) == "G[C iso^] tag")
          TEST_COMPILE(src.c_str());
        else
          TEST_ERRORS_1(src.c_str(),
            "right side must be a subtype of left side");
      }
    }
  }
}

TEST_F(AliasTest, BareAliasedOnTupleAliasCombinesEachElement)
{
  // E! is (String iso, U8 val), as Q[String iso^]! is.
  const char* src =
    "type E is (String iso^, U8)\n"
    "type Q[T: #any*] is (T, U8)\n"
    "primitive P\n"
    "  fun f(x: E!): Q[String iso^]! => consume x\n"
    "  fun g(x: Q[String iso^]!): E! => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareAliasedOnUnionAliasCombinesEachMember)
{
  const char* src =
    "type U is (String iso^ | Array[U8] iso)\n"
    "primitive P\n"
    "  fun f(x: U!): (String iso | Array[U8] iso!) => consume x\n"
    "  fun g(x: (String iso | Array[U8] iso!)): U! => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareAliasedOnValViewpointAliasIsWholeType)
{
  // R[String iso] is String val, and aliasing it leaves it a String val.
  const char* src =
    "type R[X] is val->X\n"
    "primitive P\n"
    "  fun f(x: R[String iso]!): String val => x\n"
    "  fun g(x: String val): R[String iso]! => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndModifierReplaceOnNestedTupleElements)
{
  // The `val!` applies to each element of the tuple, whether the element is
  // written directly, through an alias or through a type parameter.
  const char* src =
    "type Inner is String iso^\n"
    "type Direct is ((String iso^, U8) | String ref)\n"
    "type Indirect is ((Inner, U8) | String ref)\n"
    "type Param[X: #any*] is ((X, U8) | String ref)\n"
    "primitive P\n"
    "  fun f(x: Direct val!): ((String val, U8) | String val) => x\n"
    "  fun g(x: Indirect val!): ((String val, U8) | String val) => x\n"
    "  fun h(x: Param[String iso^] val!): ((String val, U8) | String val) =>\n"
    "    x\n"
    "  fun r(x: ((String val, U8) | String val)): Direct val! => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareModifierOnRecursiveAlias)
{
  const char* src =
    "type L is (None | Array[L])\n"
    "primitive P\n"
    "  fun f(x: L!): L! => x\n"
    "  fun g(x: L): L^ => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareEphemeralOnIntersectionWithThisViewpoint)
{
  // W[this->Foo ref, this->Bar ref]^ consumes an intersection with `this->`
  // members while the alias unfolds, outside any method's typechecker frame.
  const char* src =
    "trait Foo\n"
    "trait Bar\n"
    "type W[X, Y] is (X & Y)\n"
    "class C\n"
    "  fun h(): (W[this->Foo ref, this->Bar ref]^ | None) => None";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareEphemeralOnTupleAliasCombinesEachElement)
{
  // E2^ is (String iso!, U8 val^), as Q[String iso!]^ is.
  const char* src =
    "type E2 is (String iso!, U8)\n"
    "type Q[T] is (T, U8)\n"
    "primitive P\n"
    "  fun f(x: E2): Q[String iso!]^ => consume x\n"
    "  fun g(x: Q[String iso!]): E2^ => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndModifierReplaceOnSubstitutedTupleElements)
{
  // The `val!` applies to each element of the tuple, and replaces the `^` on X.
  const char* src =
    "type P2[X: #any*] is ((X^, U8) | String ref)\n"
    "primitive P\n"
    "  fun f(x: P2[String iso^] val!): ((String val, U8) | String val) => x\n"
    "  fun g(x: ((String val, U8) | String val)): P2[String iso^] val! => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndEphemeralReplaceOnNestedTupleElements)
{
  const char* src =
    "type D is ((String iso!, U8) | String ref)\n"
    "primitive P\n"
    "  fun f(): D val^ => (\"hi\", 1)\n"
    "  fun g(): ((String val, U8) | String val) => f()\n"
    "  fun h(x: ((String val, U8) | String val)): D val^ => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndModifierReplaceWrittenModifier)
{
  // With a capability, the modifier replaces the one written in the body.
  const char* src =
    "type S is String iso^\n"
    "type A is String iso!\n"
    "primitive P\n"
    "  fun f(x: String tag): S iso! => x\n"
    "  fun g(): A iso^ => recover String end\n"
    "  fun h(): String iso^ => g()";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareAliasedTwiceIsAliased)
{
  // T! is (S!)!: String iso^ aliased is String iso, and aliased again is
  // String iso!.
  const char* src =
    "type S is String iso^\n"
    "type T is S!\n"
    "primitive P\n"
    "  fun f(x: T!): String iso => consume x";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(AliasTest, CapOnNestedBareModifiedAliasReplaces)
{
  // The iso replaces the modifiers in the bodies. W iso is
  // (String iso | Array[U8] iso), as W2 iso is, and G iso is String iso.
  const char* src =
    "type S is String iso^\n"
    "type P[T: #any*] is T\n"
    "type W is (S! | Array[U8] iso)\n"
    "type W2 is (P[S]! | Array[U8] iso)\n"
    "type F is S!\n"
    "type G is F^\n"
    "primitive Q\n"
    "  fun a(x: W iso): W2 iso => consume x\n"
    "  fun b(x: W2 iso): W iso => consume x\n"
    "  fun c(x: W iso): (String iso^ | Array[U8] iso^) => consume x\n"
    "  fun d(x: G iso): String iso^ => consume x\n"
    "  fun e(x: String iso): G iso^ => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedBareModifiedGenericAliasReplaces)
{
  // W[String iso^] iso is (String iso | Array[U8] iso), because the iso
  // replaces each modifier. It replaces the viewpoint too, so V[String val] iso
  // is the same type.
  const char* src =
    "type S[Y: #any*] is Y!\n"
    "type W[X: #any*] is (S[X]^ | Array[U8] iso)\n"
    "type T[Y] is Y->String iso\n"
    "type V[X] is (T[X]! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(x: W[String iso^] iso): (String iso^ | Array[U8] iso^) =>\n"
    "    consume x\n"
    "  fun b(x: V[String val] iso): (String iso^ | Array[U8] iso^) =>\n"
    "    consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedBareModifiedTupleAlias)
{
  // The `val` applies to each element of R, and replaces the `!` on R.
  const char* src =
    "type R is (String iso, U8)\n"
    "type W is (R! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(x: W val): ((String val, U8) | Array[U8] val) => x\n"
    "  fun b(x: ((String val, U8) | Array[U8] val)): W val => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, BareModifiersApplyInnermostFirst)
{
  // F^ is (S!)^: String iso^ aliased is String iso, which consumed is
  // String iso^. Applied outermost first, it would be String iso.
  const char* src =
    "type S is String iso^\n"
    "type F is S!\n"
    "primitive Q\n"
    "  fun a(): F^ => recover String end\n"
    "  fun b(): String iso^ => a()";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndModifierReplaceOnNestedBareModifiedAlias)
{
  // W iso^ writes ^ with the capability, so it replaces the ! in S!.
  const char* src =
    "type S is String iso^\n"
    "type W is (S! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(): W iso^ => recover String end\n"
    "  fun b(): (String iso^ | Array[U8] iso^) => a()";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedAliasWithItsOwnCapReplaces)
{
  // The outer iso replaces both the val and the !.
  const char* src =
    "type S is String iso^\n"
    "type W is (S val! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(x: W iso): (String iso^ | Array[U8] iso^) => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedBareModifiedAliasOnViewpointRight)
{
  // The `iso` replaces the viewpoint and the `!`, so W iso and W2[S] iso are
  // both (String iso | Array[U8] iso).
  const char* src =
    "type S is String iso^\n"
    "type W is (box->S! | Array[U8] iso)\n"
    "type W2[T: #any*] is (box->T! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(x: W iso): W2[S] iso => consume x\n"
    "  fun b(x: W2[S] iso): W iso => consume x\n"
    "  fun c(x: W iso): (String iso^ | Array[U8] iso^) => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedBareModifiedAliasUnderTypeParamViewpoint)
{
  // The `iso` replaces the viewpoint and the `!`, so both types are
  // (String iso | U8 iso).
  const char* src =
    "type R is String ref\n"
    "type D[X] is (X->R! | U8)\n"
    "type D2[X, T] is (X->T! | U8)\n"
    "primitive Q\n"
    "  fun a(x: D[String ref] iso): D2[String ref, R] iso => consume x\n"
    "  fun b(x: D2[String ref, R] iso): D[String ref] iso => consume x\n"
    "  fun c(x: D[String box] iso): (String iso^ | U8 iso^) => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNominalOnViewpointRight)
{
  // The capability replaces the viewpoint. B iso and B2[String ref] iso are
  // (String iso | U8 iso), and with `trn` they are (String trn | U8 trn).
  const char* src =
    "type B is (box->String ref | U8)\n"
    "type B2[T] is (box->T | U8)\n"
    "primitive Q\n"
    "  fun a(x: B iso): B2[String ref] iso => consume x\n"
    "  fun b(x: B2[String ref] iso): B iso => consume x\n"
    "  fun c(x: B trn): B2[String ref] trn => consume x\n"
    "  fun d(x: B2[String ref] trn): B trn => consume x\n"
    "  fun e(x: B iso): (String iso^ | U8 iso^) => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNominalOnViewpointRightReplacesViewpoint)
{
  // The `ref` replaces the viewpoint, so B ref is (String ref | U8 ref).
  const char* src =
    "type B is (box->String ref | U8)\n"
    "primitive Q\n"
    "  fun a(x: B ref): (String ref | U8 ref) => x\n"
    "  fun b(x: (String ref | U8 ref)): B ref => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnUnmodifiedAliasOnViewpointRight)
{
  const char* src =
    "type R is String ref\n"
    "type C is (box->R | U8)\n"
    "type C2[T] is (box->T | U8)\n"
    "primitive Q\n"
    "  fun a(x: C iso): C2[R] iso => x\n"
    "  fun b(x: C2[R] iso): C iso => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnViewpointBody)
{
  const char* src =
    "type E is box->String ref\n"
    "type E2[T] is box->T\n"
    "primitive Q\n"
    "  fun a(x: E iso): E2[String ref] iso => x\n"
    "  fun b(x: E2[String ref] iso): E iso => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnViewpointRightLeavesTypeArgumentViewpoint)
{
  // The `ref` replaces `box->` and Array's capability, and leaves the
  // viewpoint in Array's type argument as written.
  const char* src =
    "type G is (box->Array[box->String ref] | None)\n"
    "type G2[T] is (box->T | None)\n"
    "primitive Q\n"
    "  fun a(x: G ref): G2[Array[String box]] ref => x\n"
    "  fun b(x: G2[Array[String box]] ref): G ref => x\n"
    "  fun c(x: G ref): (Array[String box] ref | None ref) => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapSetOnViewpointRightIsArrowInConstraint)
{
  // box->String #read has no single capability, so it stays a viewpoint, as
  // B2[String ref] #read does.
  const char* src =
    "type B is (box->String ref | U8)\n"
    "class K[T: B #read]";

  TEST_ERRORS_1(src,
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints");
}

TEST_F(AliasTest, CapOnViewpointOverTupleIsTupleAlias)
{
  // -> distributes over the tuple, so the body is a top-level tuple.
  const char* src =
    "type T is box->(String ref, U8)\n"
    "primitive Q\n"
    "  fun a(x: T iso) => None";

  TEST_ERRORS_1(src, "can't apply a capability to a tuple type alias");
}

TEST_F(AliasTest, CapOnViewpointRightInIntersection)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type I is (box->T1 ref & box->T2 ref)\n"
    "type I2[T] is (box->T & box->T2 ref)\n"
    "primitive Q\n"
    "  fun a(x: I iso): I2[T1 ref] iso => x\n"
    "  fun b(x: I2[T1 ref] iso): I iso => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnViewpointRightOfViewpoint)
{
  const char* src =
    "type A is (box->box->String ref | U8)\n"
    "type A2[T] is (box->box->T | U8)\n"
    "primitive Q\n"
    "  fun a(x: A trn): A2[String ref] trn => x\n"
    "  fun b(x: A2[String ref] trn): A trn => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedAliasWithViewpointBody)
{
  // The `iso` replaces the viewpoint in V's body, so W iso is
  // (String iso | U8 iso).
  const char* src =
    "type V is box->String ref\n"
    "type W is (V | U8)\n"
    "type W2[T] is (box->T | U8)\n"
    "primitive Q\n"
    "  fun a(x: W iso): W2[String ref] iso => consume x\n"
    "  fun b(x: W2[String ref] iso): W iso => consume x\n"
    "  fun c(x: W iso): (String iso^ | U8 iso^) => consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndModifierOnViewpointRight)
{
  // The `iso^` replaces the viewpoint, so B iso^ is
  // (String iso^ | U8 iso^).
  const char* src =
    "type B is (box->String ref | U8)\n"
    "type B2[T] is (box->T | U8)\n"
    "primitive Q\n"
    "  fun a(): B iso^ => recover String end\n"
    "  fun b(): B2[String ref] iso^ => a()\n"
    "  fun c(): (String iso^ | U8) => b()";

  DO(test_compile(src, "verify"));
}

TEST_F(AliasTest, CapSetOnViewpointRightIsArrowInIftype)
{
  const char* src =
    "type B is (box->String ref | U8)\n"
    "primitive Q\n"
    "  fun a[A]() =>\n"
    "    iftype A <: B #read then None end";

  TEST_ERRORS_1(src,
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints");
}

TEST_F(AliasTest, CapSetOnViewpointRightBeforeDeclaration)
{
  // The result doesn't depend on whether the use comes before the alias.
  const char* src =
    "class K[T: B #read]\n"
    "type B is (box->String ref | U8)";

  TEST_ERRORS_1(src,
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints");
}

TEST_F(AliasTest, CapOnViewpointOverTupleAliasIsTupleAlias)
{
  const char* src =
    "type Tup is (String ref, U8)\n"
    "type T is box->Tup\n"
    "primitive Q\n"
    "  fun a(x: T iso) => None";

  TEST_ERRORS_1(src, "can't apply a capability to a tuple type alias");
}

TEST_F(AliasTest, ViewpointMemberEqualToAnotherMemberUnfoldsOnce)
{
  // box->String ref is String box, the same as the other member.
  const char* src =
    "type U is (box->String ref | String box)\n"
    "primitive Q\n"
    "  fun a(x: U) => None";

  TEST_COMPILE(src);

  ast_t* type = type_of("x");
  ASSERT_NE(type, nullptr);
  ASSERT_ID(TK_TYPEALIASREF, type);
  ast_t* unfolded = typealias_unfold(type);
  ASSERT_NE(unfolded, nullptr);
  const char* printed = ast_print_type(unfolded, opt.strtab);
  ast_free_unattached(unfolded);
  ASSERT_STREQ("String box", printed);
}

TEST_F(AliasTest, ViewpointOverUnionAliasUnfoldsToOneUnion)
{
  // box->S adapts each member of S, and the members join the enclosing
  // union.
  const char* src =
    "type S is (String ref | Array[U8] ref)\n"
    "type U is (box->S | U8)\n"
    "primitive Q\n"
    "  fun a(x: U) => None";

  TEST_COMPILE(src);

  ast_t* type = type_of("x");
  ASSERT_NE(type, nullptr);
  ASSERT_ID(TK_TYPEALIASREF, type);
  ast_t* unfolded = typealias_unfold(type);
  ASSERT_NE(unfolded, nullptr);
  const char* printed = ast_print_type(unfolded, opt.strtab);
  ast_free_unattached(unfolded);
  ASSERT_STREQ("(String box | Array[U8 val] box | U8 val)", printed);
}

TEST_F(AliasTest, ConsumeToCapDropsTypeParamViewpoint)
{
  // Array type arguments are invariant, so each element type must be exactly
  // the consumed type: String box, String tag.
  const char* src =
    "class BoxedString\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "primitive P\n"
    "  fun to_box[T: BoxedString #read](b: T): Array[String box] =>\n"
    "    let x = b.get()\n"
    "    let arr = [consume box x]\n"
    "    arr\n"
    "  fun to_tag[T: BoxedString #read](b: T): Array[String tag] =>\n"
    "    let x = b.get()\n"
    "    let arr = [consume tag x]\n"
    "    arr";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapDropsThisViewpoint)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  fun box f(): Array[String box] =>\n"
    "    let x = s\n"
    "    let arr = [consume box x]\n"
    "    arr";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapDropsNestedViewpoints)
{
  const char* src =
    "class BoxedString\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Outer\n"
    "  let b: BoxedString = BoxedString\n"
    "  fun box inner(): this->BoxedString ref => b\n"
    "primitive P\n"
    "  fun f[T: Outer #read](o: T): Array[String box] =>\n"
    "    let x = o.inner().get()\n"
    "    let arr = [consume box x]\n"
    "    arr";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapDropsViewpointInTupleAndUnion)
{
  const char* src =
    "class BoxedString\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class Other\n"
    "primitive P\n"
    "  fun tuple[T: BoxedString #read](b: T):\n"
    "    Array[(String box, String box)]\n"
    "  =>\n"
    "    let x = (b.get(), b.get())\n"
    "    let arr = [consume box x]\n"
    "    arr\n"
    "  fun union[T: BoxedString #read](b: T, c: Bool):\n"
    "    Array[(String box | Other box)]\n"
    "  =>\n"
    "    let x = if c then b.get() else Other end\n"
    "    let arr = [consume box x]\n"
    "    arr";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapOnViewedTypeParamMatchesUnviewedTypeParam)
{
  // Array type arguments are invariant, so each assignment needs the two
  // element types to be the same: the type parameter consumed to the
  // capability, with or without a viewpoint.
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun box get(): this->A => item\n"
    "primitive P\n"
    "  fun f[T: Cell[A] #read, A: Any #read](c: T, a: A) =>\n"
    "    let x = c.get()\n"
    "    var a1 = [consume box a]\n"
    "    let a2 = [consume box x]\n"
    "    a1 = a2\n"
    "class Q\n"
    "class C[T: Q trn]\n"
    "  fun box g(y: this->T, z: T) =>\n"
    "    var a1 = [consume tag z]\n"
    "    let a2 = [consume tag y]\n"
    "    a1 = a2";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapOnViewedTypeParamIsNotAViewpoint)
{
  // A consumed to box is A box. box->A is String val when A is String val.
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun box get(): this->A => item\n"
    "primitive P\n"
    "  fun f[T: Cell[A] #read, A: Any #read](c: T): Array[box->A] =>\n"
    "    let x = c.get()\n"
    "    let arr = [consume box x]\n"
    "    arr";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, ConsumeToCapResultIsNotTheViewpoint)
{
  // String box isn't T->String box, which is String val when T is val.
  const char* src =
    "class BoxedString\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "primitive P\n"
    "  fun f[T: BoxedString #read](b: T): T->String box =>\n"
    "    let x = b.get()\n"
    "    consume box x";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, ConsumeWithoutCapKeepsViewpoint)
{
  const char* src =
    "class BoxedString\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "primitive P\n"
    "  fun f[T: BoxedString #read](b: T): Array[T->String ref] =>\n"
    "    let x = b.get()\n"
    "    let arr = [consume x]\n"
    "    arr";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapChecksViewpointUpperBound)
{
  // T->String ref can be String box, which doesn't consume to val or ref.
  const char* src =
    "class BoxedString\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "primitive P\n"
    "  fun to_val[T: BoxedString #read](b: T): String val =>\n"
    "    let x = b.get()\n"
    "    consume val x\n"
    "  fun to_ref[T: BoxedString #read](b: T): String ref =>\n"
    "    let x = b.get()\n"
    "    consume ref x";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, ConsumeToCapDropsViewpointOverAlias)
{
  const char* src =
    "type U is (String ref | Array[U8] ref)\n"
    "type T is (String ref, Array[U8] ref)\n"
    "type S is String ref\n"
    "class Other\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun box get(): this->A => item\n"
    "primitive P\n"
    "  fun union[K: Con #read](y: K->U):\n"
    "    Array[(String box | Array[U8] box)]\n"
    "  =>\n"
    "    let arr = [consume box y]\n"
    "    arr\n"
    "  fun tuple[K: Con #read](y: K->T):\n"
    "    Array[(String box, Array[U8] box)]\n"
    "  =>\n"
    "    let arr = [consume box y]\n"
    "    arr\n"
    "  fun single[K: Con #read](y: K->S): Array[String box] =>\n"
    "    let arr = [consume box y]\n"
    "    arr\n"
    "  fun reified[C: Cell[(String ref | Other ref)] #read](c: C):\n"
    "    Array[(String box | Other box)]\n"
    "  =>\n"
    "    let x = c.get()\n"
    "    let arr = [consume box x]\n"
    "    arr";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapDropsRightNestedViewpoints)
{
  const char* src =
    "class C\n"
    "  fun box f[K: Con #read](y: this->K->String ref): Array[String box] =>\n"
    "    let arr = [consume box y]\n"
    "    arr";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapUsesViewpointCapNotRightSideCap)
{
  // val->T is val, so it consumes to val, though T ref doesn't.
  const char* src =
    "class A\n"
    "class C[T: A ref]\n"
    "  fun f(y: val->T): Array[A val] =>\n"
    "    let arr = [consume val y]\n"
    "    arr";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, NoConsumeToCapThroughLiveIsoOrTrn)
{
  // c is still live, so x is an alias into it: a tag through an iso, a box
  // through a trn.
  const char* src =
    "class Counter\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun iso_ref[A: Counter ref](c: Cell[A] iso): Counter ref =>\n"
    "    let x = c.item\n"
    "    consume ref x\n"
    "  fun iso_box[A: Counter ref](c: Cell[A] iso): Counter box =>\n"
    "    let x = c.item\n"
    "    consume box x\n"
    "  fun iso_val[A: Counter ref](c: Cell[A] iso): Counter val =>\n"
    "    let x = c.item\n"
    "    consume val x\n"
    "  fun iso_iso[A: Counter ref](c: Cell[A] iso): Counter iso^ =>\n"
    "    let x = c.item\n"
    "    consume iso x\n"
    "  fun trn_ref[A: Counter ref](c: Cell[A] trn): Counter ref =>\n"
    "    let x = c.item\n"
    "    consume ref x\n"
    "  fun trn_val[A: Counter ref](c: Cell[A] trn): Counter val =>\n"
    "    let x = c.item\n"
    "    consume val x\n"
    "  fun trn_trn[A: Counter ref](c: Cell[A] trn): Counter trn^ =>\n"
    "    let x = c.item\n"
    "    consume trn x\n"
    "  fun iso_param[T: Cell[A] iso, A: Counter ref](c: T): Counter ref =>\n"
    "    let x = c.item\n"
    "    consume ref x\n"
    "  fun trn_param[T: Cell[A] trn, A: Counter ref](c: T): Counter ref =>\n"
    "    let x = c.item\n"
    "    consume ref x";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, ConsumeToCapThroughLiveIsoOrTrnGivesAliasCap)
{
  const char* src =
    "class Counter\n"
    "class Cell[A: Counter ref]\n"
    "  var item: A\n"
    "  new create(a: A) => item = a\n"
    "primitive P\n"
    "  fun iso_tag[A: Counter ref](c: Cell[A] iso): Counter tag =>\n"
    "    let x = c.item\n"
    "    consume tag x\n"
    "  fun trn_box[A: Counter ref](c: Cell[A] trn): Counter box =>\n"
    "    let x = c.item\n"
    "    consume box x\n"
    "  fun iso_param[T: Cell[A] iso, A: Counter ref](c: T): Counter tag =>\n"
    "    let x = c.item\n"
    "    consume tag x\n"
    "  fun trn_param[T: Cell[A] trn, A: Counter ref](c: T): Counter box =>\n"
    "    let x = c.item\n"
    "    consume box x";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapOfViewpointThatIsIsoOrTrn)
{
  // Each viewpoint here is an iso or a trn, and consuming y consumes the whole
  // viewpoint, so y converts as a consumed iso or trn does.
  const char* src =
    "class Q\n"
    "class C[T: Q iso]\n"
    "  fun ref_iso(y: ref->T): Q iso^ => consume iso y\n"
    "  fun ref_val(y: ref->T): Q val => consume val y\n"
    "  fun ref_ref(y: ref->T): Q ref => consume ref y\n"
    "  fun iso_iso(y: iso->T): Q iso^ => consume iso y\n"
    "  fun iso_val(y: iso->T): Q val => consume val y\n"
    "  fun trn_iso(y: trn->T): Q iso^ => consume iso y\n"
    "class D[T: Q trn]\n"
    "  fun ref_trn(y: ref->T): Q trn^ => consume trn y\n"
    "  fun ref_val(y: ref->T): Q val => consume val y\n"
    "  fun ref_ref(y: ref->T): Q ref => consume ref y\n"
    "  fun trn_trn(y: trn->T): Q trn^ => consume trn y\n"
    "  fun trn_ref(y: trn->T): Q ref => consume ref y";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, NoConsumeToCapPastViewpointBound)
{
  // T is an iso or a trn, but the viewpoint still bounds the value.
  const char* src =
    "class Q\n"
    "class C[T: Q iso]\n"
    "  fun val_ref(y: val->T): Q ref => consume ref y\n"
    "  fun box_box(y: box->T): Q box => consume box y\n"
    "class D[T: Q trn]\n"
    "  fun ref_iso(y: ref->T): Q iso^ => consume iso y\n"
    "  fun box_ref(y: box->T): Q ref => consume ref y\n"
    "  fun box_val(y: box->T): Q val => consume val y\n"
    "  fun val_ref(y: val->T): Q ref => consume ref y\n"
    "  fun box this_ref(y: this->T): Q ref => consume ref y";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, NoConsumeToCapOfViewedIsoOrTrn)
{
  // x is an alias of the field, whatever c is: a tag of an iso, a box of a
  // trn.
  const char* src =
    "class Q\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun ref_iso_iso[T: Q iso](c: Cell[T] ref): Q iso^ =>\n"
    "    let x = c.item\n"
    "    consume iso x\n"
    "  fun ref_iso_val[T: Q iso](c: Cell[T] ref): Q val =>\n"
    "    let x = c.item\n"
    "    consume val x\n"
    "  fun iso_iso_iso[T: Q iso](c: Cell[T] iso): Q iso^ =>\n"
    "    let x = c.item\n"
    "    consume iso x\n"
    "  fun trn_iso_ref[T: Q iso](c: Cell[T] trn): Q ref =>\n"
    "    let x = c.item\n"
    "    consume ref x\n"
    "  fun ref_trn_trn[T: Q trn](c: Cell[T] ref): Q trn^ =>\n"
    "    let x = c.item\n"
    "    consume trn x\n"
    "  fun ref_trn_ref[T: Q trn](c: Cell[T] ref): Q ref =>\n"
    "    let x = c.item\n"
    "    consume ref x\n"
    "  fun trn_trn_val[T: Q trn](c: Cell[T] trn): Q val =>\n"
    "    let x = c.item\n"
    "    consume val x";

  const char* errs[] = {
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    "can't consume to this capability",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, ConsumeToCapOfViewedIsoOrTrnGivesAliasCap)
{
  const char* src =
    "class Q\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun ref_iso_tag[T: Q iso](c: Cell[T] ref): Q tag =>\n"
    "    let x = c.item\n"
    "    consume tag x\n"
    "  fun iso_iso_tag[T: Q iso](c: Cell[T] iso): Q tag =>\n"
    "    let x = c.item\n"
    "    consume tag x\n"
    "  fun ref_trn_box[T: Q trn](c: Cell[T] ref): Q box =>\n"
    "    let x = c.item\n"
    "    consume box x\n"
    "  fun trn_trn_box[T: Q trn](c: Cell[T] trn): Q box =>\n"
    "    let x = c.item\n"
    "    consume box x";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ConsumeToCapThroughOwnedIsoOrTrnViewpointParamValid)
{
  // A parameter of type iso->A, for a ref or trn A, or trn->A, for a ref A,
  // owns its value: an argument must be the consumed viewpoint, (iso->A)^,
  // an iso^ or trn^. A view through a live iso or trn is the alias of the
  // whole viewpoint, (iso->A)!, and isn't one.
  const char* src =
    "class Q\n"
    "primitive P\n"
    "  fun iso_ref[A: Q ref](y: iso->A): Q ref => consume ref y\n"
    "  fun iso_box[A: Q ref](y: iso->A): Q box => consume box y\n"
    "  fun trn_ref[A: Q ref](y: trn->A): Q ref => consume ref y\n"
    "  fun iso_trn_ref[T: Q trn](y: iso->T): Q ref => consume ref y\n"
    "  fun iso_trn_val[T: Q trn](y: iso->T): Q val => consume val y\n"
    "  fun iso_trn_box[T: Q trn](y: iso->T): Q box => consume box y";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, NoViewPassedAsIsoViewpoint)
{
  // c.item is a view into c, (iso->T)!, not the consumed viewpoint a
  // binding of type iso->T takes: not as an argument and not as a local with
  // a written type. A copy of a parameter of type iso->T into another such
  // binding would give two owners.
  const char* src =
    "class Q\n"
    "class Cell[T: Q trn]\n"
    "  var item: T\n"
    "  new create(a: T) => item = consume a\n"
    "primitive P\n"
    "  fun take[T: Q trn](y: iso->T): Q ref => consume ref y\n"
    "  fun arg[T: Q trn](c: Cell[T] iso): Q ref =>\n"
    "    take[T](c.item)\n"
    "  fun local[T: Q trn](c: Cell[T] iso): (Cell[T] iso^, Q ref) =>\n"
    "    let y: iso->T = c.item\n"
    "    (consume c, consume ref y)\n"
    "  fun copy[T: Q trn](y: iso->T): (Q iso^, Q iso^) =>\n"
    "    let z: iso->T = y\n"
    "    (consume iso y, consume iso z)";

  const char* errs[] = {
    "argument not assignable to parameter",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, ConsumeToCapThroughIsoOrTrnViewpointParamDowngradesValid)
{
  const char* src =
    "class Q\n"
    "primitive P\n"
    "  fun iso_tag[A: Q ref](y: iso->A): Q tag => consume tag y\n"
    "  fun trn_box[A: Q ref](y: trn->A): Q box => consume box y\n"
    "  fun iso_trn_tag[T: Q trn](y: iso->T): Q tag => consume tag y";

  TEST_VERIFY(src);
}

// `C ref` fits ReadC, so a `C box` isn't an A for every A. If it were, f would
// return a `val` as a `ref`.
#define ALIASED_CONSTRAINT_RETURNS_BOX(first, middle, last) \
  first \
  "class C\n" \
  "  var n: U32 = 1\n" \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    let v: C val = recover val C end\n" \
  "    let w: C ref = P[C ref].f(v)\n" \
  "    w.n = 99\n" \
  middle \
  "primitive P[A: ReadC]\n" \
  "  fun f(b: C box): A => b\n" \
  last

TEST_F(AliasTest, UnionAliasInConstraintDeclaredFirst)
{
  const char* src = ALIASED_CONSTRAINT_RETURNS_BOX(
    "type ReadC is (C ref | C box)\n",
    "",
    "");

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(AliasTest, UnionAliasInConstraintDeclaredAfterUse)
{
  const char* src = ALIASED_CONSTRAINT_RETURNS_BOX(
    "",
    "type ReadC is (C ref | C box)\n",
    "");

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(AliasTest, UnionAliasInConstraintDeclaredLast)
{
  const char* src = ALIASED_CONSTRAINT_RETURNS_BOX(
    "",
    "",
    "type ReadC is (C ref | C box)\n");

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(AliasTest, UnionAliasInConstraintDeclaredInUsedPackage)
{
  add_module("lib",
    "type ReadC is (C ref | C box)\n"
    "primitive P[A: ReadC]\n"
    "  fun f(b: C box): A => b\n"
    "class C\n"
    "  var n: U32 = 1\n");

  const char* src =
    "use \"lib\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: C val = recover val C end\n"
    "    let w: C ref = P[C ref].f(v)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// The constraint of G names ReadC, and Uses names G. `C ref` fits ReadC, so f
// can't return a `C box`.
#define ALIAS_NAMES_CLASS_WITH_ALIASED_CONSTRAINT(first, second) \
  "class C\n" \
  "  var n: U32 = 1\n" \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    let v: C val = recover val C end\n" \
  "    let g: Uses = Uses\n" \
  "    let w: C ref = g.f(v)\n" \
  first \
  second \
  "class G[X: ReadC]\n" \
  "  new create() => None\n" \
  "  fun f(b: C box): X => b\n"

TEST_F(AliasTest, AliasNamesClassWithAliasedConstraintDeclaredBefore)
{
  const char* src = ALIAS_NAMES_CLASS_WITH_ALIASED_CONSTRAINT(
    "type ReadC is (C ref | C box)\n",
    "type Uses is G[C ref]\n");

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(AliasTest, AliasNamesClassWithAliasedConstraintDeclaredAfter)
{
  const char* src = ALIAS_NAMES_CLASS_WITH_ALIASED_CONSTRAINT(
    "type Uses is G[C ref]\n",
    "type ReadC is (C ref | C box)\n");

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// B and A name each other. B has `C ref`, so G's constraint has to have it too.
#define RECURSIVE_UNION_ALIASES(constraint, first, second) \
  "class C\n" \
  "class G[X: " constraint "]\n" \
  first \
  second

TEST_F(AliasTest, RecursiveUnionAliasDeclaredFirst)
{
  const char* src = RECURSIVE_UNION_ALIASES(
    "(C ref | C box | Array[A] ref)",
    "type B is (C ref | C box | Array[A] ref)\n",
    "type A is (None | G[B] ref)\n");

  TEST_COMPILE(src);
}

TEST_F(AliasTest, RecursiveUnionAliasDeclaredLast)
{
  const char* src = RECURSIVE_UNION_ALIASES(
    "(C ref | C box | Array[A] ref)",
    "type A is (None | G[B] ref)\n",
    "type B is (C ref | C box | Array[A] ref)\n");

  TEST_COMPILE(src);
}

TEST_F(AliasTest, RecursiveUnionAliasWithNarrowerConstraintDeclaredFirst)
{
  const char* src = RECURSIVE_UNION_ALIASES(
    "(C box | Array[A] ref)",
    "type B is (C ref | C box | Array[A] ref)\n",
    "type A is (None | G[B] ref)\n");

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(AliasTest, RecursiveUnionAliasWithNarrowerConstraintDeclaredLast)
{
  const char* src = RECURSIVE_UNION_ALIASES(
    "(C box | Array[A] ref)",
    "type A is (None | G[B] ref)\n",
    "type B is (C ref | C box | Array[A] ref)\n");

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

// K isn't a subtype of I: `C ref` fits the constraint of f in I, and doesn't
// fit ReadC in K. So Either has both, and a K is an Either.
#define UNION_ALIAS_COMPARES_METHODS(first, second) \
  "class C\n" \
  "interface val I\n" \
  "  fun f[X: C ref](x: X): None\n" \
  "primitive K\n" \
  "  fun f[X: ReadC](x: X): None => None\n" \
  "primitive P\n" \
  "  fun g(): Either => K\n" \
  first \
  second

TEST_F(AliasTest, UnionAliasComparesMethodsWithAliasDeclaredBefore)
{
  const char* src = UNION_ALIAS_COMPARES_METHODS(
    "type ReadC is (C box | C tag)\n",
    "type Either is (I | K)\n");

  TEST_COMPILE(src);
}

TEST_F(AliasTest, UnionAliasComparesMethodsWithAliasDeclaredAfter)
{
  const char* src = UNION_ALIAS_COMPARES_METHODS(
    "type Either is (I | K)\n",
    "type ReadC is (C box | C tag)\n");

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasedInterfaceInUnionAliasWithAliasDeclaredBefore)
{
  const char* src = UNION_ALIAS_COMPARES_METHODS(
    "type ReadC is (C box | C tag)\n",
    "type J is I\n"
    "type Either is (J | K)\n");

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasedInterfaceInUnionAliasWithAliasDeclaredAfter)
{
  const char* src = UNION_ALIAS_COMPARES_METHODS(
    "type J is I\n"
    "type Either is (J | K)\n",
    "type ReadC is (C box | C tag)\n");

  TEST_COMPILE(src);
}

// L isn't a subtype of J, because K isn't a subtype of I: `g` in L can return a
// K, which `g` in J can't.
#define UNION_ALIAS_COMPARES_METHODS_IN_CHAIN(first, second, third) \
  "class C\n" \
  "interface val I\n" \
  "  fun f[X: C ref](x: X): None\n" \
  "primitive K\n" \
  "  fun f[X: ReadC](x: X): None => None\n" \
  "interface val J\n" \
  "  fun g(): I\n" \
  "primitive L\n" \
  "  fun g(): Mid => K\n" \
  "primitive P\n" \
  "  fun h(): Top => L\n" \
  first \
  second \
  third

TEST_F(AliasTest, UnionAliasComparesMethodsInChainDeclaredInOrder)
{
  const char* src = UNION_ALIAS_COMPARES_METHODS_IN_CHAIN(
    "type ReadC is (C box | C tag)\n",
    "type Mid is (I | K)\n",
    "type Top is (J | L)\n");

  TEST_COMPILE(src);
}

TEST_F(AliasTest, UnionAliasComparesMethodsInChainDeclaredInReverse)
{
  const char* src = UNION_ALIAS_COMPARES_METHODS_IN_CHAIN(
    "type Top is (J | L)\n",
    "type Mid is (I | K)\n",
    "type ReadC is (C box | C tag)\n");

  TEST_COMPILE(src);
}

// K is a subtype of I only if B admits `L ref`, and L is a subtype of J only if
// A admits `K ref`. Both do, whichever is declared first. A keeps `K ref`,
// because `I box` doesn't admit it.
#define UNION_ALIASES_IN_CIRCLE(first, second) \
  "interface I\n" \
  "  fun f[X: L ref](x: X): None\n" \
  "class K\n" \
  "  fun f[X: B](x: X): None => None\n" \
  "interface J\n" \
  "  fun g[X: K ref](x: X): None\n" \
  "class L\n" \
  "  fun g[X: A](x: X): None => None\n" \
  first \
  second \
  "class Admits[X: A]\n" \
  "primitive P\n" \
  "  fun a(): A => K\n" \
  "  fun b(): B => L\n" \
  "  fun c(x: Admits[K ref]) => None\n"

TEST_F(AliasTest, UnionAliasesInCircleOneOrder)
{
  const char* src = UNION_ALIASES_IN_CIRCLE(
    "type A is (I box | K ref)\n",
    "type B is (J box | L ref)\n");

  TEST_COMPILE(src);
}

TEST_F(AliasTest, UnionAliasesInCircleOtherOrder)
{
  const char* src = UNION_ALIASES_IN_CIRCLE(
    "type B is (J box | L ref)\n",
    "type A is (I box | K ref)\n");

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CircleOfMembersInsideUnionAlias)
{
  // K is a subtype of I only if A admits `L ref`, and L is a subtype of J only
  // if A admits `K ref`.
  const char* src =
    "interface I\n"
    "  fun f[X: L ref](x: X): None\n"
    "class K\n"
    "  fun f[X: A](x: X): None => None\n"
    "interface J\n"
    "  fun g[X: K ref](x: X): None\n"
    "class L\n"
    "  fun g[X: A](x: X): None => None\n"
    "type A is (I box | K ref | J box | L ref)\n"
    "primitive P\n"
    "  fun k(): A => K\n"
    "  fun l(): A => L\n";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, LongChainOfMembersInsideUnionAlias)
{
  // `Cn ref` is a subtype of `Sn ref` only if A admits the C before it, as
  // itself or as a subtype of its S. So all of them but C0 are redundant.
  std::string src = "class C0\n";
  std::string alias = "type A is (C0 ref";

  for(size_t i = 1; i <= 20; i++)
  {
    std::string n = std::to_string(i);
    std::string before = std::to_string(i - 1);
    src += "interface S" + n + "\n  fun f" + n + "[X: C" + before +
      " ref](x: X): None\n";
    src += "class C" + n + "\n  fun f" + n + "[X: A](x: X): None => None\n";
    alias += " | S" + n + " ref | C" + n + " ref";
  }

  src += alias + ")\n";
  TEST_COMPILE(src.c_str());
}

TEST_F(AliasTest, UnionAliasWithMemberThatFitsBecauseOfTheAlias)
{
  // C is a subtype of I only if A admits `C ref`. A keeps `C ref`, because
  // `I box` doesn't admit it.
  const char* src =
    "interface I\n"
    "  fun f[X: C ref](x: X): None\n"
    "class C\n"
    "  fun f[X: A](x: X): None => None\n"
    "type A is (C ref | I box)\n"
    "class Admits[X: A]\n"
    "primitive P\n"
    "  fun g(x: Admits[C ref]): I box => C\n";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, UnionAliasesInCircleDontChangeOtherAlias)
{
  // M isn't a subtype of N, as in UNION_ALIAS_COMPARES_METHODS, so Either keeps
  // it. The aliases A and B, which depend on each other, don't change that.
  const char* src =
    "class C\n"
    "interface val N\n"
    "  fun h[X: C ref](x: X): None\n"
    "primitive M\n"
    "  fun h[X: ReadC](x: X): None => None\n"
    "primitive P\n"
    "  fun p(): Either => M\n"
    "type Either is (N | M)\n"
    "type ReadC is (C box | C tag)\n"
    "interface I\n"
    "  fun f[X: L ref](x: X): None\n"
    "class K\n"
    "  fun f[X: B](x: X): None => None\n"
    "interface J\n"
    "  fun g[X: K ref](x: X): None\n"
    "class L\n"
    "  fun g[X: A](x: X): None => None\n"
    "type A is (I box | K ref)\n"
    "type B is (J box | L ref)\n";

  TEST_COMPILE(src);
}

// Each alias An is `(Sn | Kn)`. K1 isn't a subtype of S1, because `C ref` fits
// the constraint of f in S1 and doesn't fit ReadC. After that, Kn would be a
// subtype of Sn only if the alias before An had no K. So each alias has both
// members.
static std::string union_alias_chain(size_t length)
{
  std::string src =
    "class C\n"
    "interface val S1\n"
    "  fun f[X: C ref](x: X): None\n"
    "primitive K1\n"
    "  fun f[X: ReadC](x: X): None => None\n"
    "type A1 is (S1 | K1)\n"
    "type ReadC is (C box | C tag)\n";

  for(size_t i = 2; i <= length; i++)
  {
    std::string n = std::to_string(i);
    std::string before = std::to_string(i - 1);
    src += "interface val S" + n + "\n  fun f" + n + "(): S" + before + "\n";
    src += "primitive K" + n + "\n  fun f" + n + "(): A" + before + " => K" +
      before + "\n";
    src += "type A" + n + " is (S" + n + " | K" + n + ")\n";
  }

  std::string last = std::to_string(length);
  src += "primitive P\n  fun p(): A" + last + " => K" + last + "\n";
  return src;
}

TEST_F(AliasTest, LongUnionAliasChainKeepsItsMembers)
{
  std::string src = union_alias_chain(40);

  TEST_COMPILE(src.c_str());
}

TEST_F(AliasTest, LongUnionAliasChainKeepsItsMembersBesideCircle)
{
  std::string src = union_alias_chain(40) +
    "interface I\n"
    "  fun f[X: L ref](x: X): None\n"
    "class K\n"
    "  fun f[X: B](x: X): None => None\n"
    "interface J\n"
    "  fun g[X: K ref](x: X): None\n"
    "class L\n"
    "  fun g[X: A](x: X): None => None\n"
    "type A is (I box | K ref)\n"
    "type B is (J box | L ref)\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(AliasTest, UnionAliasInTypeBehindViewpoint)
{
  // ReadC has to fit the constraint of Only on the right side of `->` too.
  const char* src =
    "class C\n"
    "class G[X]\n"
    "type ReadC is (C ref | C box)\n"
    "type Only[X: C box] is G[X]\n"
    "class H\n"
    "  fun f(x: this->Only[ReadC]) => None\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");

  const char* fits =
    "class C\n"
    "class G[X]\n"
    "type ReadC is (C ref | C box)\n"
    "type Only[X: (C box | C ref)] is G[X]\n"
    "class H\n"
    "  fun f(x: this->Only[ReadC]) => None\n";

  TearDown();
  SetUp();
  TEST_COMPILE(fits);
}

TEST_F(AliasTest, UnionInsideAliasDeclaredLater)
{
  const char* src =
    "class C\n"
    "class G[X: C box]\n"
    "class H[X: G[C box]]\n"
    "primitive P\n"
    "  fun f(h: H[Late]) => None\n"
    "type Late is G[(C box | C box)]\n";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasNamesUnionAliasDeclaredLater)
{
  // `C ref`, which is in ReadC, doesn't fit the constraint of Only.
  const char* src =
    "class C\n"
    "class G[X]\n"
    "type Uses is Chain\n"
    "type Chain is Only[ReadC]\n"
    "type Only[X: C box] is G[X]\n"
    "type ReadC is (C ref | C box)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(AliasTest, UnionAliasReportsErrorInMemberThatFoldRemoves)
{
  // `G[D ref] val` is a subtype of `Any val`, so A is `Any val`.
  const char* src =
    "class D\n"
    "class G[X: Any val]\n"
    "type A is (Any val | G[D ref] val)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(AliasTest, UnionAliasReportsErrorOnceInMemberThatFoldKeeps)
{
  // A keeps all of its members.
  const char* src =
    "class C\n"
    "class D\n"
    "class G[X: Any val]\n"
    "type A is (C ref | C box | G[D ref] val)\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(AliasTest, UnionAliasComparesAViewpointOfATupleOrAUnion)
{
  // The second type of each case has the viewpoint on each single type instead,
  // and is the same type.
  const char* const cases[][2] = {
    {"(val->(T1 ref | T2 ref) | T1 val)",
      "((val->T1 ref | val->T2 ref) | T1 val)"},
    {"(T1 box | box->(T1 ref & T2 ref))",
      "(T1 box | (box->T1 ref & box->T2 ref))"},
    {"(box->(T1 ref, U8) | val->(T1 ref, U8))",
      "((box->T1 ref, box->U8) | (val->T1 ref, val->U8))"},
    {"(box->(val->(T1 ref, U8)) | (T1 val, U8))",
      "((box->val->T1 ref, U8) | (T1 val, U8))"},
    {"(ref->(box->(T1 ref | U8)) | T1 box)",
      "((ref->box->T1 ref | U8) | T1 box)"}};

  for(auto& c : cases)
  {
    std::string src = std::string("trait T1\ntrait T2\n"
      "type A is ") + c[0] + "\ntype B is " + c[1] + "\n"
      "class K\n"
      "  fun f(x: A): B => x\n"
      "  fun g(x: B): A => x\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_VERIFY(src.c_str());
  }
}

TEST_F(AliasTest, UnionAliasComparesATagViewpointOfATuple)
{
  // A tag viewpoint of a tuple is one error, wherever it is in the union.
  for(const char* type : {"(tag->(T1, U8) | (T1, U8))",
    "((T1, U8) | tag->(T1, U8))"})
  {
    std::string src = std::string("trait T1\ntype A is ") + type + "\n"
      "class K\n  fun g(x: A) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "a tag can't be a viewpoint");
  }
}

TEST_F(AliasTest, ValueOfAUnionAliasWithAViewpointOfATupleIsATuple)
{
  // A value of each type is a `(T1 box, U8)`, so code can use its elements.
  for(const char* type : {"(val->(T1 ref, U8) | (T1 box, U8))",
    "((T1 box, U8) | val->(T1 ref, U8))",
    "(val->T | (T1 box, U8))",
    "(box->(box->(T1 ref, U8)) | (T1 val, U8))",
    "(box->box->(T1 ref, U8) | (T1 val, U8))",
    "box->((T1 ref, U8) | (T1 val, U8))",
    "(val->(T1 ref, U8) | box->((T1 ref, U8) | (T1 val, U8)))"})
  {
    std::string src = std::string("trait T1\ntype T is (T1 ref, U8)\n"
      "type A is ") + type + "\n"
      "class K\n  fun f(x: A): T1 box => x._1\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_VERIFY(src.c_str());
  }
}

TEST_F(AliasTest, ValueOfAGenericUnionAliasWithAViewpointOfATupleIsATuple)
{
  const char* src =
    "class T1\n"
    "type A[X: T1 #read] is (X->(T1 ref, U8) | (T1 box, U8))\n"
    "type D[X: Any #any = (val->(T1 ref, U8) | (T1 box, U8))] is X\n"
    "class K\n"
    "  fun f(x: A[T1 val]): T1 box => x._1\n"
    "  fun g(x: D): T1 box => x._1\n";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, ValueOfAUnionAliasDropsOneMemberOfAViewpoint)
{
  // `C tag` makes `C box` redundant, but not `D val`. An iso receiver only
  // recovers with a result that is sendable, so `C box` can't stay.
  const char* src =
    "class C\n"
    "class D\n"
    "type A is (box->(C ref | D val) | C tag)\n"
    "class K\n"
    "  fun ref get(): A => C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: K iso = recover K end\n"
    "    let a = k.get()\n";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, CapabilityOnAUnionAliasReplacesTheViewpoint)
{
  // `A ref` is `(T1 ref | T2 ref)`.
  for(const char* type : {"(val->(T1 ref | T2 ref) | T1 val)",
    "(T1 val | val->(T1 ref | T2 ref))",
    "((val->T1 ref | val->T2 ref) | T1 val)"})
  {
    std::string src = std::string("trait T1\ntrait T2\ntype A is ") + type +
      "\nclass K\n  fun f(x: (T1 ref | T2 ref)): A ref => x\n"
      "  fun g(x: A ref): (T1 ref | T2 ref) => x\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_VERIFY(src.c_str());
  }
}

TEST_F(AliasTest, UnionAliasKeepsAViewpointOfATupleThatIsWider)
{
  const char* src =
    "trait T1\n"
    "type A is (box->(T1 ref, U8) | (T1 val, U8))\n"
    "class K\n"
    "  fun f(x: A): (T1 val, U8) => x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(AliasTest, ValueComparesAliasesWithAViewpointOfAUnion)
{
  // The body of N20 has a viewpoint of N10, an alias for a union that folds.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type L0[X: Any #any] is box->X\n"
    "type N01[X: Any #any] is (T2 | T2 trn | L0[X])\n"
    "type N10[X: Any #any] is N01[X] tag\n"
    "type N20[X: Any #any] is (box->N10[X] | N10[X] ref)\n"
    "class K\n"
    "  fun g(x: N20[T1]) =>\n"
    "    let y: N20[T1] = x\n";

  TEST_VERIFY(src);
}


// Aliases <name>0 to <name>9, where <name>0 is `bottom` and each other one uses
// the one below it twice. That's often enough for an unfold of a type that
// names <name>9 to make the type flat. `typeparam` and `constraint` give each
// alias a type parameter.
static std::string repeat_often(const char* name, const char* op,
  const char* bottom, const char* typeparam = NULL,
  const char* constraint = NULL)
{
  std::string params;
  std::string args;

  if(typeparam != NULL)
  {
    params = std::string("[") + typeparam + ": " + constraint + "]";
    args = std::string("[") + typeparam + "]";
  }

  std::string src = std::string("type ") + name + "0" + params + " is " +
    bottom + "\n";

  for(int i = 1; i <= 9; i++)
  {
    std::string p = name + std::to_string(i - 1) + args;
    src += "type " + (name + std::to_string(i)) + params + " is (" + p + " " +
      op + " " + p + ")\n";
  }

  return src;
}

// Aliases where each one combines both aliases of the level below with `op`,
// with `bottom_a` as the body of A0 and `bottom_b` as the body of B0: 2^depth
// paths from A<depth> to them.
static std::string fan_out(const char* op, int depth, const char* bottom_a,
  const char* bottom_b, const char* use)
{
  std::string src = std::string("trait T1\ntrait T2\ntrait T3\n") +
    "type A0 is " + bottom_a + "\ntype B0 is " + bottom_b + "\n";

  for(int i = 1; i <= depth; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "type A" + n + " is (A" + p + " " + op + " B" + p + ")\n";
    src += "type B" + n + " is (B" + p + " " + op + " A" + p + ")\n";
  }

  return src + use;
}

static std::string isect_fan_out(int depth, const char* bottom_a,
  const char* bottom_b, const char* use)
{
  return fan_out("&", depth, bottom_a, bottom_b, use);
}


TEST_F(AliasTest, IsectCompatibleOnRepeatedAliasesInBoundedTime)
{
  std::string src = isect_fan_out(40, "(T1 val & T2 val)", "(T2 val & T3 val)",
    "interface Test\n"
    "  fun z(fan_out: A40)");

  DO(test_compile(src.c_str(), "flatten"));
  ast_t* type = type_of("fan_out");
  ASSERT_ID(TK_TYPEALIASREF, type);

  ast_t* isect = typealias_unfold(type);
  ASSERT_ID(TK_ISECTTYPE, isect);
  ASSERT_TRUE(is_isect_compatible(isect, false, &opt));
  ast_free_unattached(isect);
}


TEST_F(AliasTest, IsectCompatibleOnExpandedRepeats)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "interface Test\n"
    "  fun z(t1: T1 val, t2: T2 val)";

  DO(test_compile(src, "flatten"));
  ast_t* expanded = ast_from(type_of("t1"), TK_ISECTTYPE);

  for(int i = 0; i < (1 << 15); i++)
  {
    ast_add(expanded, type_of("t1"));
    ast_add(expanded, type_of("t2"));
  }

  ASSERT_TRUE(is_isect_compatible(expanded, true, &opt));
  ast_free_unattached(expanded);
}


TEST_F(AliasTest, ConsumeRepeatedAliasesOnce)
{
  // The aliases repeat so often that the unfold is flat. A1 and B1 each add
  // their members once. Both name A0 and B0. Each of those is an alias to one
  // trait, not to a union or intersection. An intersection keeps the second
  // copy of its trait, and a union doesn't.
  for(const char* op : {"|", "&"})
  {
    std::string src = fan_out(op, 40, "T1 val", "T2 val",
      "interface Test\n"
      "  fun z(fan_out: A40)");

    DO(test_compile(src.c_str(), "flatten"));
    ast_t* consumed = consume_type(type_of("fan_out"), TK_NONE, true, NULL,
      &opt);
    ASSERT_NE((void*)NULL, consumed);
    ASSERT_EQ((size_t)((op[0] == '&') ? 4 : 2), ast_childcount(consumed));

    const char* names[] = {"T1", "T2", "T2", "T1"};
    size_t i = 0;

    for(ast_t* m = ast_child(consumed); m != NULL; m = ast_sibling(m))
    {
      ASSERT_ID(TK_NOMINAL, m);
      ASSERT_STREQ(names[i++], ast_name(ast_childidx(m, 1)));
      ASSERT_EQ(TK_EPHEMERAL, type_eph(m));
    }

    ast_free_unattached(consumed);
  }
}


TEST_F(AliasTest, AliasRepeatedAliasesOnce)
{
  for(const char* op : {"|", "&"})
  {
    std::string src = fan_out(op, 40, "T1 iso", "T2 iso",
      "interface Test\n"
      "  fun z(fan_out: A40)");

    DO(test_compile(src.c_str(), "flatten"));
    ast_t* aliased = alias(type_of("fan_out"), &opt);
    ASSERT_NE((void*)NULL, aliased);
    ASSERT_EQ((size_t)((op[0] == '&') ? 4 : 2), ast_childcount(aliased));

    const char* names[] = {"T1", "T2", "T2", "T1"};
    size_t i = 0;

    for(ast_t* m = ast_child(aliased); m != NULL; m = ast_sibling(m))
    {
      ASSERT_ID(TK_NOMINAL, m);
      ASSERT_STREQ(names[i++], ast_name(ast_childidx(m, 1)));
      ASSERT_EQ(TK_ALIASED, type_eph(m));
    }

    ast_free_unattached(aliased);
  }
}


TEST_F(AliasTest, AliasOfUnchangedRepeatedAliases)
{
  for(const char* op : {"|", "&"})
  {
    std::string src = fan_out(op, 40, "T1 val", "T2 val",
      "interface Test\n"
      "  fun z(fan_out: A40, pair: (A40, B40))");

    DO(test_compile(src.c_str(), "flatten"));
    ASSERT_EQ(type_of("fan_out"), alias(type_of("fan_out"), &opt));
    ASSERT_EQ(type_of("pair"), alias(type_of("pair"), &opt));
  }
}


TEST_F(AliasTest, AliasOfChangedAndUnchangedAliases)
{
  // N doesn't change, so its name stays. U changes, so its members replace it.
  // A union that changes keeps one of the members that are the same type.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "type N is (T1 val | T2 val)\n"
    "type U is (N | T3 iso)\n"
    "interface Test\n"
    "  fun z(x: (U | N | U))";

  DO(test_compile(src, "flatten"));
  ast_t* aliased = alias(type_of("x"), &opt);
  ASSERT_ID(TK_UNIONTYPE, aliased);
  ASSERT_STREQ("(N | T3 iso!)", ast_print_type(aliased, opt.strtab));
  ast_free_unattached(aliased);
}


TEST_F(AliasTest, RepeatedAliasKeepsItsModifiers)
{
  // `U iso`, `U ref` and `U val` are different references, so each adds its
  // members.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type U is (T1 | T2)\n"
    "interface Test\n"
    "  fun z(x: (U iso | U ref | U val | U ref))";

  DO(test_compile(src, "flatten"));
  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_ID(TK_UNIONTYPE, consumed);
  ASSERT_STREQ("(T1 iso^ | T2 iso^ | T1 ref^ | T2 ref^ | T1 val^ | T2 val^)",
    ast_print_type(consumed, opt.strtab));
  ast_free_unattached(consumed);

  // Only `U iso` changes. That leaves one of the two `U ref`.
  ast_t* aliased = alias(type_of("x"), &opt);
  ASSERT_ID(TK_UNIONTYPE, aliased);
  ASSERT_STREQ("(T1 iso! | T2 iso! | U ref | U val)",
    ast_print_type(aliased, opt.strtab));
  ast_free_unattached(aliased);
}


TEST_F(AliasTest, NestedTypeOfTheOtherKindStaysNested)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "type I is (T1 iso & T2 iso)\n"
    "interface Test\n"
    "  fun z(x: (I | T3 iso | I))";

  DO(test_compile(src, "flatten"));
  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_NE((void*)NULL, consumed);
  ASSERT_STREQ("((T1 iso^ & T2 iso^) | T3 iso^ | (T1 iso^ & T2 iso^))",
    ast_print_type(consumed, opt.strtab));
  ast_free_unattached(consumed);

  ast_t* aliased = alias(type_of("x"), &opt);
  ASSERT_NE((void*)NULL, aliased);
  ASSERT_STREQ("((T1 iso! & T2 iso!) | T3 iso!)",
    ast_print_type(aliased, opt.strtab));
  ast_free_unattached(aliased);
}


TEST_F(AliasTest, ConsumeRejectsMemberOfNestedAlias)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type First is (T1 iso! | T2 val)\n"
    "type Last is (T2 val | T1 iso!)\n"
    "type Good is (T1 val | T2 val)\n"
    "interface Test\n"
    "  fun z(first: (First | T2 val), last: (T2 val | Last),\n"
    "    after: (Good | (Good | Last)), good: (Good | (Good | T2 val)))";

  DO(test_compile(src, "flatten"));

  for(const char* name : {"first", "last", "after"})
  {
    ast_t* type = type_of(name);
    ASSERT_EQ((void*)NULL, consume_type(type, TK_VAL, true, type, &opt));
  }

  ast_t* good = type_of("good");
  ast_t* consumed = consume_type(good, TK_VAL, true, good, &opt);
  ASSERT_ID(TK_UNIONTYPE, consumed);
  ASSERT_EQ((size_t)3, ast_childcount(consumed));
  ast_free_unattached(consumed);
}


TEST_F(AliasTest, EphemeralMemberOfNestedAlias)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type N is (T1 iso^ | T2 val)\n"
    "interface Test\n"
    "  fun z(x: (N | T2 iso))";

  DO(test_compile(src, "flatten"));
  ast_t* type = type_of("x");
  ASSERT_EQ((void*)NULL, consume_type(type, TK_NONE, false, NULL, &opt));
  ASSERT_EQ((void*)NULL, consume_binding_type(type, &opt));

  ast_t* consumed = consume_type(type, TK_NONE, true, NULL, &opt);
  ASSERT_ID(TK_UNIONTYPE, consumed);
  ast_free_unattached(consumed);

  // N doesn't change if `^` stays, so its name stays.
  ast_t* kept = alias_keep_ephemeral(type, &opt);
  ASSERT_ID(TK_UNIONTYPE, kept);
  ASSERT_STREQ("(N | T2 iso!)", ast_print_type(kept, opt.strtab));
  ast_free_unattached(kept);
}


TEST_F(AliasTest, DestructureRepeatedAliases)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "type P is (T1 val, T2 val)\n"
    "type Q is (P | (T3 val, T2 val))\n"
    "type R is (P | (T1 val, T2 val, T3 val))\n"
    "interface Test\n"
    "  fun z(x: (P | Q), y: (P | R), e: (T1 val | T3 val))";

  DO(test_compile(src, "flatten"));
  ast_t* type = type_of("x");
  ASSERT_EQ(TK_TUPLETYPE, type_destructure_check(&opt, type, 2));
  ast_t* elem = type_destructure_elem(&opt, type, 0);
  ASSERT_TRUE(is_eqtype(type_of("e"), elem, NULL, &opt));
  ast_free_unattached(elem);

  ASSERT_EQ(TK_UNIONTYPE, type_destructure_check(&opt, type_of("y"), 2));
}


TEST_F(AliasTest, ConsumedNestedAliasesPrintFlat)
{
  const char* src =
    "trait val A\n"
    "trait val B\n"
    "trait val C\n"
    "type P is (A | B)\n"
    "type L is (P | C)\n"
    "type R is (P | String)\n"
    "interface Test\n"
    "  fun z(x: (L | R))";

  DO(test_compile(src, "flatten"));
  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_STREQ("(A val^ | B val^ | C val^ | String val^)",
    ast_print_type(consumed, opt.strtab));
  ast_free_unattached(consumed);
}


TEST_F(AliasTest, ConsumeKeepsRepeatedMembers)
{
  // Two members of an intersection must be compatible even if they are the
  // same. A member written twice stays twice, also as an alias to one trait.
  const char* src =
    "trait T1\n"
    "type M is T1 val\n"
    "interface Test\n"
    "  fun z(either: (M | M), both: (M & M))";

  DO(test_compile(src, "flatten"));

  for(const char* name : {"either", "both"})
  {
    ast_t* consumed = consume_type(type_of(name), TK_NONE, true, NULL, &opt);
    ASSERT_NE((void*)NULL, consumed);
    ASSERT_EQ((size_t)2, ast_childcount(consumed));
    ast_free_unattached(consumed);
  }
}


TEST_F(AliasTest, IsectIncompatibleMemberUnderRepeatedAliases)
{
  // Only T1 val and T3 ref aren't compatible, and no bottom alias has both.
  std::string src = isect_fan_out(40, "(T1 val & T2 box)", "(T2 box & T3 ref)",
    "interface Test\n"
    "  fun z(fan_out: A40)");

  DO(test_compile(src.c_str(), "flatten"));
  ast_t* isect = typealias_unfold(type_of("fan_out"));
  ASSERT_ID(TK_ISECTTYPE, isect);
  ASSERT_FALSE(is_isect_compatible(isect, true, &opt));
  ast_free_unattached(isect);
}


TEST_F(AliasTest, IsectIncompatibleMembersInsideOneAlias)
{
  // T3 box is compatible with both members of the alias, which aren't
  // compatible with each other.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "type A is (T1 val & T2 ref)\n"
    "interface Test\n"
    "  fun z(alias_first: (A & T3 box), alias_last: (T3 box & A))";

  DO(test_compile(src, "flatten"));
  ASSERT_FALSE(is_isect_compatible(type_of("alias_first"), true, &opt));
  ASSERT_FALSE(is_isect_compatible(type_of("alias_last"), true, &opt));
}


TEST_F(AliasTest, IsectEphemeralMembersCompatibleOnlyWhenAllowed)
{
  // A member that repeats counts as a pair, like two different members.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type E is T1 iso^\n"
    "interface Test\n"
    "  fun z(two_members: (T1 iso^ & T2 iso^),\n"
    "    one_repeated: (T1 iso^ & T1 iso^), alias_repeated: (E & E),\n"
    "    no_ephemeral: (T1 iso & T1 iso))";

  DO(test_compile(src, "flatten"));

  for(const char* name : {"two_members", "one_repeated", "alias_repeated"})
  {
    ast_t* type = type_of(name);
    ASSERT_ID(TK_ISECTTYPE, type);
    ASSERT_TRUE(is_isect_compatible(type, true, &opt)) << name;
    ASSERT_FALSE(is_isect_compatible(type, false, &opt)) << name;
  }

  ASSERT_TRUE(is_isect_compatible(type_of("no_ephemeral"), false, &opt));
}


TEST_F(AliasTest, IsectAliasWrittenDifferentlyIsNotRepeated)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type Both is (T1 & T2)\n"
    "type With[A] is (A & T2 box)\n"
    "interface Test\n"
    "  fun z(two_caps: (Both val & Both ref),\n"
    "    two_args: (With[T1 val] & With[T1 ref]),\n"
    "    two_ephs: (Both iso & Both iso^),\n"
    "    same_cap: (Both val & Both val),\n"
    "    same_arg: (With[T1 val] & With[T1 val]))";

  DO(test_compile(src, "flatten"));
  ASSERT_FALSE(is_isect_compatible(type_of("two_caps"), true, &opt));
  ASSERT_FALSE(is_isect_compatible(type_of("two_args"), true, &opt));
  ASSERT_FALSE(is_isect_compatible(type_of("two_ephs"), false, &opt));
  ASSERT_TRUE(is_isect_compatible(type_of("two_ephs"), true, &opt));
  ASSERT_TRUE(is_isect_compatible(type_of("same_cap"), true, &opt));
  ASSERT_TRUE(is_isect_compatible(type_of("same_arg"), true, &opt));
}


TEST_F(AliasTest, IsectRepeatedAliasCountsOnce)
{
  // A union with an iso and a val member isn't compatible with itself, but a
  // tag is compatible with both.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "type U is (T1 iso | T2 val)\n"
    "type P is (U & T3 tag)\n"
    "interface Test\n"
    "  fun z(once: P, twice: (P & P), union_twice: (U & U))";

  DO(test_compile(src, "flatten"));
  ast_t* once = typealias_unfold(type_of("once"));
  ASSERT_ID(TK_ISECTTYPE, once);
  ASSERT_TRUE(is_isect_compatible(once, true, &opt));
  ast_free_unattached(once);

  ASSERT_TRUE(is_isect_compatible(type_of("twice"), true, &opt));
  ASSERT_FALSE(is_isect_compatible(type_of("union_twice"), true, &opt));
}


TEST_F(AliasTest, RepeatedAliasesInParameterInBoundedTime)
{
  // The verify pass consumes the type of each parameter.
  std::string src = isect_fan_out(40, "(T1 val & T2 val)", "(T2 val & T1 val)",
    "class X\n"
    "  fun f(x: A40) => None\n");

  DO(test_compile(src.c_str(), "verify"));
}


// Aliases like the ones in fan_out, with a modifier after each use of an alias
// of the level below: `odd` in odd levels and `even` in even levels. Either can
// be empty.
static std::string modified_fan_out(const char* op, const char* odd,
  const char* even, int depth, const char* bottom_a, const char* bottom_b,
  const char* use)
{
  std::string src = std::string("trait T1\n  fun m(): U8 => 1\n") +
    "trait T2\n  fun m(): U8 => 1\n" +
    "type A0 is " + bottom_a + "\ntype B0 is " + bottom_b + "\n";

  for(int i = 1; i <= depth; i++)
  {
    const char* modifier = ((i % 2) == 1) ? odd : even;
    std::string n = std::to_string(i);
    std::string a = "A" + std::to_string(i - 1) + modifier;
    std::string b = "B" + std::to_string(i - 1) + modifier;
    src += "type A" + n + " is (" + a + " " + op + " " + b + ")\n";
    src += "type B" + n + " is (" + b + " " + op + " " + a + ")\n";
  }

  return src + use;
}


TEST_F(AliasTest, RepeatedAliasesInBehaviorParameterInBoundedTime)
{
  const char* use =
    "actor X\n"
    "  be f(x: A40) => None\n";

  for(const char* op : {"|", "&"})
  {
    DO(test_compile(fan_out(op, 40, "T1 val", "T2 tag", use).c_str(),
      "flatten"));
  }
}


TEST_F(AliasTest, RepeatedAliasesInBehaviorParameterWithOneNotSendable)
{
  // The member that isn't sendable comes after all of the repeated aliases.
  std::string src = fan_out("|", 40, "T1 val", "T2 tag",
    "actor X\n"
    "  be f(x: (A40 | T3 ref)) => None\n");

  const char* errs[] = {"this parameter must be sendable", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
}


TEST_F(AliasTest, BehaviorParameterWithSendableAndNonSendableAliasCaps)
{
  // `U val` and `U ref` are different types, so testing the first one says
  // nothing about the second.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type U is (T1 | T2)\n"
    "actor X\n"
    "  be f(x: (U val | U ref)) => None\n";

  const char* errs[] = {"this parameter must be sendable", NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(AliasTest, BehaviorParameterWithSendableAndNonSendableAliasTypeArgs)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type G[Z] is (Z | T2 val)\n"
    "actor X\n"
    "  be f(x: (G[T1 val] | G[T1 ref])) => None\n";

  const char* errs[] = {"this parameter must be sendable", NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(AliasTest, ModifiedRepeatedAliasesInParameterInBoundedTime)
{
  for(const char* op : {"|", "&"})
  {
    for(const char* even : {"^", "!", ""})
    {
      // Without a limit on copies, each level with a modifier would double the
      // type.
      int depth = (even[0] == '\0') ? 48 : 24;
      std::string use = "class X\n"
        "  fun f(x: A" + std::to_string(depth) + ") => None\n";
      std::string src = modified_fan_out(op, "^", even, depth, "T1 val",
        "T2 val", use.c_str());
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}


TEST_F(AliasTest, ConsumeLimitsCopiesOfMembersOfModifiedAliases)
{
  for(const char* op : {"|", "&"})
  {
    std::string src = modified_fan_out(op, "^", "^", 6, "T1 iso", "T2 iso",
      "interface Test\n"
      "  fun z(fan_out: A6)");

    DO(test_compile(src.c_str(), "flatten"));
    ast_t* consumed = consume_type(type_of("fan_out"), TK_NONE, true, NULL,
      &opt);
    ASSERT_NE((void*)NULL, consumed);

    size_t t1 = 0;
    size_t t2 = 0;

    for(ast_t* m = ast_child(consumed); m != NULL; m = ast_sibling(m))
    {
      ASSERT_ID(TK_NOMINAL, m);
      ASSERT_EQ(TK_EPHEMERAL, type_eph(m));
      bool first = strcmp("T1", ast_name(ast_childidx(m, 1))) == 0;
      (first ? t1 : t2)++;
    }

    size_t copies = (op[0] == '&') ? 2 : 1;
    ASSERT_EQ(copies, t1);
    ASSERT_EQ(copies, t2);
    ast_free_unattached(consumed);
  }
}


TEST_F(AliasTest, ConsumeLimitsCopiesOfMembersOfTwoAliases)
{
  // P and Q both have T1. The unfold of U isn't flat, so it still has P and Q.
  for(const char* op : {"|", "&"})
  {
    std::string o = std::string(" ") + op + " ";
    std::string src =
      "trait T1\n"
      "trait T2\n"
      "trait T3\n"
      "type P is (T1 iso" + o + "T2 iso)\n"
      "type Q is (T1 iso" + o + "T3 iso)\n"
      "type U is (P" + o + "Q)\n"
      "interface Test\n"
      "  fun z(x: U)";

    DO(test_compile(src.c_str(), "flatten"));
    ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
    ASSERT_NE((void*)NULL, consumed);
    ASSERT_EQ((size_t)((op[0] == '&') ? 4 : 3), ast_childcount(consumed));
    ast_free_unattached(consumed);
  }
}


TEST_F(AliasTest, ConsumeKeepsWrittenMembersThatRepeat)
{
  const char* src =
    "trait T1\n"
    "interface Test\n"
    "  fun z(x: (T1 val | T1 val | T1 val))";

  DO(test_compile(src, "flatten"));
  ASSERT_ID(TK_UNIONTYPE, type_of("x"));
  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_NE((void*)NULL, consumed);
  ASSERT_EQ((size_t)3, ast_childcount(consumed));
  ast_free_unattached(consumed);
}


TEST_F(AliasTest, IsectOfModifiedRepeatedAliasesIsIncompatibleWithItself)
{
  // Two ephemeral members aren't compatible when ephemeral members aren't
  // allowed, even if they are the same. A single member has nothing to be
  // checked against.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type Twice is (T1 iso & T1 iso)\n"
    "type M is (Twice^ & Twice^)\n"
    "interface Test\n"
    "  fun z(x: M)";

  DO(test_compile(src, "flatten"));
  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_ID(TK_ISECTTYPE, consumed);
  ASSERT_STREQ("(T1 iso^ & T1 iso^)", ast_print_type(consumed, opt.strtab));
  ASSERT_TRUE(is_isect_compatible(consumed, true, &opt));
  ASSERT_FALSE(is_isect_compatible(consumed, false, &opt));
  ast_free_unattached(consumed);
}


TEST_F(AliasTest, CapabilityOnModifiedRepeatedAliasesInBoundedTime)
{
  const char* uses[] = {
    "actor X\n"
    "  be f(x: A30 val) => None\n",
    "class X\n"
    "  fun f(x: A30 val) => x.m()\n",
    "class X[Z: A30 val]\n"
    "  fun f(x: Z) => None\n"};

  for(const char* op : {"|", "&"})
  {
    for(const char* modifier : {"^", "!"})
    {
      for(const char* use : uses)
      {
        // A constraint can't have a `^`.
        if((modifier[0] == '^') && (strstr(use, "class X[") != NULL))
          continue;

        SCOPED_TRACE(use);
        DO(test_compile(modified_fan_out(op, modifier, modifier, 30, "T1", "T2",
          use).c_str(), "verify"));
      }
    }
  }
}


TEST_F(AliasTest, CapabilityLimitsCopiesOfMembersOfModifiedAliases)
{
  // The capability replaces each `^` in the aliases. An intersection has at most
  // two copies of each member.
  for(const char* op : {"|", "&"})
  {
    std::string src = modified_fan_out(op, "^", "^", 6, "T1", "T2",
      "interface Test\n"
      "  fun z(fan_out: A6 iso)");
    const char* expected = (op[0] == '&') ?
      "(A0 iso & B0 iso & B0 iso & A0 iso)" : "(A0 iso | B0 iso)";

    DO(test_compile(src.c_str(), "flatten"));
    ast_t* unfolded = typealias_unfold(type_of("fan_out"));
    ASSERT_NE((void*)NULL, unfolded);
    ASSERT_STREQ(expected, ast_print_type(unfolded, opt.strtab));
    ast_free_unattached(unfolded);
  }
}


TEST_F(AliasTest, CapabilityKeepsWrittenMembersThatRepeat)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type P is (T1 & T1 & T1)\n"
    "interface Test\n"
    "  fun z(x: P val)";

  DO(test_compile(src, "flatten"));
  ast_t* unfolded = typealias_unfold(type_of("x"));
  ASSERT_ID(TK_ISECTTYPE, unfolded);
  ASSERT_EQ((size_t)3, ast_childcount(unfolded));
  ast_free_unattached(unfolded);
}


TEST_F(AliasTest, CapabilityOnAliasesFoldsARedundantMember)
{
  // `T1 trn^` is a subtype of `T1 box`, so the union doesn't need it, and
  // without it the parameter can be consumed.
  std::string src = repeat_often("R", "|", "N^") +
    "trait T1\n"
    "trait T2\n"
    "type N is (T1 | T2)\n"
    "type P is (R9 | box->N ref^)\n"
    "class X[Y: Con #read]\n"
    "  fun f(x: Y->P trn) => g(consume x)\n"
    "  fun g(x: Y->(T1 box | T2 box)) => None\n";

  DO(test_compile(src.c_str(), "verify"));
}


TEST_F(AliasTest, RepeatedAliasesUnderViewpointInBoundedTime)
{
  for(const char* op : {"|", "&"})
  {
    for(const char* view : {"val->", "box->val->", "iso->box->"})
    {
      std::string use = "class X\n"
        "  fun f(x: " + std::string(view) + "A40) => None\n";
      DO(test_compile(fan_out(op, 40, "T1 val", "T2 val", use.c_str()).c_str(),
        "verify"));
    }

    DO(test_compile(fan_out(op, 40, "T1 val", "T2 val",
      "class X[Y: Con #read]\n"
      "  fun f(x: Y->A40) => g(x)\n"
      "  fun g(x: Y->A40) => None\n").c_str(), "verify"));
  }
}


TEST_F(AliasTest, RepeatedAliasesAsViewpointOriginInBoundedTime)
{
  DO(test_compile(fan_out("|", 40, "O val", "O val",
    "class O\n"
    "class C\n"
    "type View[Y: O #any] is Y->C ref\n"
    "class X\n"
    "  fun f(x: View[A40]): C val => x\n").c_str(), "verify"));
}


TEST_F(AliasTest, RepeatedAliasesInRecoverInBoundedTime)
{
  for(const char* op : {"|", "&"})
  {
    DO(test_compile(fan_out(op, 40, "T1 val", "T2 val",
      "class X\n"
      "  fun f(x: A40) =>\n"
      "    let y = recover x end\n"
      "    let z = recover (x, U8(1)) end\n").c_str(), "verify"));
  }
}


TEST_F(AliasTest, RecoverTupleWithMutableMemberFromRepeatedAlias)
{
  // All members of M describe one object, so M counts as a single mutable
  // tuple element despite four repeated `T1 ref` members.
  const char* ok_src =
    "trait T1\n"
    "class C is T1\n"
    "type P is (T1 ref & T1 ref)\n"
    "type M is (P & P)\n"
    "class X\n"
    "  fun f(): (M iso^, U8) =>\n"
    "    recover\n"
    "      let x: M = C\n"
    "      (consume x, U8(1))\n"
    "    end\n";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "trait T1\n"
    "class C is T1\n"
    "type P is (T1 ref & T1 ref)\n"
    "type M is (P & P)\n"
    "class X\n"
    "  fun f() =>\n"
    "    let y = recover\n"
    "      let x: M = C\n"
    "      let z: C ref = C\n"
    "      (consume x, z)\n"
    "    end\n";

  const char* errs[] = {"can't recover to this capability", NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors(bad_src, "expr", errs));
}


TEST_F(AliasTest, RepeatedAliasesInFieldInBoundedTime)
{
  for(const char* op : {"|", "&"})
  {
    DO(test_compile(fan_out(op, 40, "T1 val", "T2 val",
      "class K\n"
      "  var f: A40\n"
      "  new create(x: A40) => f = x\n"
      "class X\n"
      "  fun f(k: K trn, x: A40) =>\n"
      "    let y = k.f\n"
      "    k.f = x\n").c_str(), "verify"));
  }
}


TEST_F(AliasTest, RepeatedAliasesInFieldWriteWithOneNotSafe)
{
  // The member that isn't safe to write comes after the repeated aliases.
  std::string src = fan_out("|", 40, "T1 val", "T2 val",
    "trait T4\n"
    "class K\n"
    "  var f: (A40 | T4 ref)\n"
    "  new create(x: (A40 | T4 ref)) => f = x\n"
    "class X\n"
    "  fun f(k: K trn, x: (A40 | T4 ref)) =>\n"
    "    k.f = x\n");

  const char* errs[] = {"not safe to write right side to left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
}


TEST_F(AliasTest, RepeatedAliasesInDestructiveRead)
{
  // Assigning to a field of an iso extracts the old value.
  std::string src = isect_fan_out(40, "(T1 ref & T2 ref)", "(T2 ref & T1 ref)",
    "class V is (T1 & T2)\n"
    "class K\n"
    "  var a: A40 = V\n"
    "  new iso create() => None\n"
    "class X\n"
    "  fun f(k: K iso) =>\n"
    "    let k' = consume k\n"
    "    let old = k'.a = V\n");

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, RepeatedAliasesInTypeParamConstraintInBoundedTime)
{
  std::string src = isect_fan_out(40, "(T1 val & T2 val)", "(T2 val & T1 val)",
    "class X[A: A40]\n");

  DO(test_compile(src.c_str(), "verify"));
}

// A0 is `bottom`. Each later alias is an intersection of the one before
// and a union that has it too.
static std::string isects_with_unions(int levels, const char* bottom)
{
  std::string src = "trait E\ntype A0 is " + std::string(bottom) + "\n";

  for(int n = 1; n <= levels; n++)
  {
    std::string p = "A" + std::to_string(n - 1);
    src += "type A" + std::to_string(n) + " is (" + p + " & (" + p +
      " | E ref))\n";
  }

  return src;
}

TEST_F(AliasTest, IsectsWithUnionsInTypeParamConstraintInBoundedTime)
{
  std::string src = "trait T\n" + isects_with_unions(40, "T ref") +
    "class X[A: A40]\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, TypeParamWithIsectsAndUnionsAsTypeArgumentInBoundedTime)
{
  std::string src = "class C\nclass D\n" +
    isects_with_unions(30, "(C ref | D ref)") +
    "primitive P\n"
    "  fun g[Q: Any ref]() => None\n"
    "  fun f[A: A30]() => g[A]()\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, RepeatedAliasesInConstraintsThatNeedEachOtherInBoundedTime)
{
  std::string src = "trait T\ntype A0[Y] is (T & Y)\n";

  for(int n = 1; n <= 40; n++)
  {
    std::string p = "A" + std::to_string(n - 1) + "[Y]";
    src += "type A" + std::to_string(n) + "[Y] is (" + p + " & " + p + ")\n";
  }

  src += "primitive P\n"
    "  fun f[A: A40[B], B: A40[A]](x: A, y: B) => None\n";

  const char* errs[] = {
    "type parameter 'A' can't appear directly in its own constraint",
    "type parameter 'B' can't appear directly in its own constraint", NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
}

TEST_F(AliasTest, AliasInConstraintLoopHasDifferentCapsInEachConstraint)
{
  // The capabilities of G[P1] and G[P3] depend on which type parameter's
  // constraint they are looked up from. Using those for one constraint in
  // another one gives P2 a second error.
  const char* src =
    "trait T1\n"
    "type G[Y: Any #any] is (Y | T1 tag)\n"
    "type I[Y: Any #any] is (Y & T1 box)\n"
    "type H[Y: Any #any] is (G[Y] & I[Y])\n"
    "primitive P\n"
    "  fun f[P1: (G[P1] & G[P3]),\n"
    "    P2: ((T1 #send | T1 #any) & (H[P1] & G[P3])),\n"
    "    P3: (G[P2] & T1 tag)]() => None\n";

  const char* errs[] = {
    "type parameter 'P1' can't appear directly in its own constraint",
    "type parameter 'P2' can't appear directly in its own constraint",
    "type parameter 'P3' can't appear directly in its own constraint", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, RepeatedAliasInConstraintLoopKeepsWhereItLeads)
{
  // The second use of an alias in H depends on the same type parameters as the
  // first.
  const char* src =
    "trait T1\n"
    "type G[Y: Any #any] is (Y | T1 val)\n"
    "type I[Y: Any #any] is (Y | T1 ref)\n"
    "type H[Y: Any #any] is (G[Y] | G[Y])\n"
    "primitive P\n"
    "  fun f[P1: ((H[P2] & T1 tag) & T1 trn),\n"
    "    P2: (I[P1] & (I[P2] & H[P1]))]() => None\n";

  const char* errs[] = {
    "type parameter constraint has no valid capability",
    "type parameter 'P1' can't appear directly in its own constraint",
    "type parameter 'P2' can't appear directly in its own constraint", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(AliasTest, RepeatedTypeParamsInConstraintLoopInBoundedTime)
{
  std::string params;
  std::vector<std::string> messages;
  const int count = 30;

  for(int n = 0; n < count; n++)
  {
    std::string p = "P" + std::to_string(n);
    std::string next = "P" + std::to_string((n + 1) % count);
    params += std::string((n == 0) ? "" : ", ") + p + ": ((" + next +
      " & T) | (" + next + " & U))";
    messages.push_back("type parameter '" + p +
      "' can't appear directly in its own constraint");
  }

  std::string src = "trait T\ntrait U\nprimitive P\n  fun f[" + params +
    "]() => None\n";
  std::vector<const char*> errs;

  for(const std::string& message : messages)
    errs.push_back(message.c_str());

  errs.push_back(NULL);
  DO(test_expected_errors(src.c_str(), "verify", errs.data()));
}

TEST_F(AliasTest, TypeParamsThatRepeatTheOneBeforeInClassInBoundedTime)
{
  std::string src = "trait T\ntrait E\nclass K[A0: T ref";

  for(int n = 1; n <= 24; n++)
  {
    std::string p = "A" + std::to_string(n - 1);
    src += ", A" + std::to_string(n) + ": (" + p + " & (" + p + " | E ref))";
  }

  src += "]\n";
  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, TypeParamsThatRepeatTheOneBeforeInIftypeInBoundedTime)
{
  // Inside the iftype, `A` and each link are narrowed. The constraint of the
  // narrowed `A` names the last link as it is outside the iftype. So a search
  // can go from a narrowed type parameter to the one outside with the same
  // name. That isn't a cycle.
  const int links = 40;
  const std::string last = "B" + std::to_string(links);
  const std::string nominal = "Mk[" + last + "]";
  const std::string lambda = "{(): " + last + "} val";

  // type_can_be_tuple stops at the first member of an intersection that can't
  // be a tuple. With `Foo` that is the first use of a link, so only `Any` makes
  // it get to the second one.
  struct
  {
    const char* bound;
    const char* cap;
    std::string type;
  } cases[] = {
    {"Foo", "", nominal},
    {"Foo", "", lambda},
    {"Foo", " box", nominal},
    {"Any", "", nominal},
    {"Any", "", lambda}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.bound) + c.cap + " " + c.type);
    std::string params = std::string("A: ") + c.bound +
      " #any, B0: (A & Any #any)";

    for(int n = 1; n <= links; n++)
    {
      std::string p = "B" + std::to_string(n - 1);
      params += ", B" + std::to_string(n) + ": (" + p + c.cap + " & " + p + ")";
    }

    std::string src =
      "class Foo\n"
      "class Mk[X: Any #any]\n"
      "primitive P\n"
      "  fun f[" + params + "]() =>\n"
      "    iftype A <: " + last + " then\n"
      "      let g: (" + c.type + " | None) = None\n"
      "    end\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(AliasTest, GuardThatAnAliasInTheConstraintRulesOut)
{
  // Neither member of `(Q | N)` is ever a bare lambda, so the guard is false
  // and K needs no body for the specialization. The only error is the one for
  // Pointer. If the guard isn't false, the error is about a missing body.
  const char* src =
    "type L is @{()}\n"
    "type N is None\n"
    "trait T[Q: Any tag]\n"
    "  fun f[A: (Q | N)](): U8 => 1\n"
    "  fun f[A: (Q | N)](): U8 iftype A <: L\n"
    "class K is T[Pointer[U8] tag]\n";

  TEST_ERRORS_1(src, "a struct cannot be used as a type argument");
}

TEST_F(AliasTest, RepeatedAliasesInInheritedGuardInBoundedTime)
{
  std::string src = isect_fan_out(40, "(T1 val & T2 val)", "(T2 val & T1 val)",
    "trait Tr\n"
    "  fun f[A: T1 val](): None => None\n"
    "  fun f[A: T1 val](): None iftype A <: A40 => None\n"
    "class X is Tr\n");

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(AliasTest, MatchOnRepeatedAliasesInBoundedTime)
{
  std::string src =
    "trait T1\n"
    "trait T2\n"
    "type A0 is (T1 val & T2 val)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string p = std::to_string(i - 1);
    src += "type A" + std::to_string(i) + " is (A" + p + " & A" + p + ")\n";
  }

  src +=
    "class X\n"
    "  fun f(x: (A40 | None)) =>\n"
    "    match x\n"
    "    | let b: A40 => None\n"
    "    end\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, CallOnRepeatedInterfaceAliasesInBoundedTime)
{
  std::string src =
    "interface I1\n"
    "  fun box g(): None\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun box g(): None\n"
    "  fun i2()\n"
    "interface I3\n"
    "  fun box g(): None\n"
    "  fun i3()\n"
    "type X0 is (I1 ref & I2 ref)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string p = std::to_string(i - 1);
    src += "type X" + std::to_string(i) + " is (X" + p + " & (I3 ref & X" + p +
      "))\n";
  }

  src +=
    "primitive P\n"
    "  fun f(x: X40) => x.g()\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, CallsOnATypeParamWithRepeatedAliasesInBoundedTime)
{
  std::string src =
    "interface I1\n"
    "  new create()?\n"
    "  fun val m(): U8\n"
    "  fun i1()\n"
    "interface I2\n"
    "  new create()?\n"
    "  fun box m()\n"
    "  fun i2()\n"
    "type X0 is (I1 ref & I2 ref)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string p = std::to_string(i - 1);
    src += "type X" + std::to_string(i) + " is (X" + p + " & (I1 ref & X" + p +
      "))\n";
  }

  std::string method = src +
    "primitive P\n"
    "  fun f[A: X40](x: A) => x.m()\n";
  DO(test_compile(method.c_str(), "verify"));

  std::string constructor = src +
    "primitive P\n"
    "  fun f[A: X40]() => try A.create()? end\n";
  DO(test_compile(constructor.c_str(), "verify"));
}

TEST_F(AliasTest, CallThroughRepeatedAliasesReachedInBoundedTime)
{
  std::string src =
    "trait T1\n"
    "  fun f(x: U8): U8 => x\n"
    "class C is T1\n"
    "type D0 is (T1 & T1)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string p = std::to_string(i - 1);
    src += "type D" + std::to_string(i) + " is (D" + p + " & D" + p + ")\n";
  }

  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: D40 = C\n"
    "    x.f(1)\n";

  DO(test_compile(src.c_str(), "ir"));
}

// 30 levels of union aliases. Each level is a union of two aliases that both
// have the level below, and each of them adds a member of its own.
static std::string union_lattice()
{
  std::string src =
    "trait val A\n"
    "type P0 is A\n";

  for(int i = 1; i <= 30; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "trait val B" + n + "\n"
      "trait val C" + n + "\n"
      "type L" + n + " is (P" + p + " | B" + n + ")\n"
      "type R" + n + " is (P" + p + " | C" + n + ")\n"
      "type P" + n + " is (L" + n + " | R" + n + ")\n";
  }

  return src;
}

TEST_F(AliasTest, AsOnRepeatedAliasesInBoundedTime)
{
  std::string src = union_lattice() +
    "class X\n"
    "  fun f(x: P30) ? =>\n"
    "    x as A\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, MatchOnUnionOfRepeatedAliasesInBoundedTime)
{
  std::string src = union_lattice() +
    "class X\n"
    "  fun f(x: (P30 | None)) =>\n"
    "    match x\n"
    "    | let b: P30 => None\n"
    "    end\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, CapabilityOnRepeatedGenericAliasesInBoundedTime)
{
  std::string src =
    "class C[X]\n"
    "type A0[X] is (C[X] | None)\n"
    "type B0[X] is (None | C[X])\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "type A" + n + "[X] is (A" + p + "[X] | B" + p + "[X])\n"
      "type B" + n + "[X] is (B" + p + "[X] | A" + p + "[X])\n";
  }

  src +=
    "class D[T]\n"
    "  fun f(x: A40[T] val) => None\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, ReachRepeatedAliasesOfAParameterInBoundedTime)
{
  std::string src = union_lattice() +
    "primitive V is A\n"
    "primitive Example\n"
    "  fun f(x: P30) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Example.f(V)\n";

  DO(test_compile(src.c_str(), "reach"));
}

TEST_F(AliasTest, UnfoldGivesTheMembersOfNestedAliasesOfTheSameKind)
{
  std::string src = repeat_often("RU", "|", "(A | B)") +
    repeat_often("RI", "&", "(A & B)") +
    "trait val A\n"
    "trait val B\n"
    "trait val C\n"
    "type P is (A | B)\n"
    "type L is (P | C)\n"
    "type U is (L | P | (A | L) | RU9)\n"
    "type I is (A & B)\n"
    "type J is (I & C & RI9)\n"
    "type M is (J | P | I | RU9)\n"
    "type Twice[X] is (X | X)\n"
    "type N is (Twice[I] & C & RI9)\n"
    "type Id[X] is X\n"
    "type V is box->P\n"
    "type G is (Id[P] | C | RU9)\n"
    "type H is (V | C | RU9)\n"
    "type K is (Twice[I] | P | C | RU9)\n"
    "interface Test\n"
    "  fun z(u: U, j: J, m: M, n: N, g: G, h: H, k: K)";

  DO(test_compile(src.c_str(), "flatten"));

  ast_t* u = typealias_unfold(type_of("u"));
  ASSERT_STREQ("(A val | B val | C val | A val)",
    ast_print_type(u, opt.strtab));
  ast_free_unattached(u);

  // An intersection keeps a second copy of a member that repeats.
  ast_t* j = typealias_unfold(type_of("j"));
  ASSERT_STREQ("(A val & B val & C val & A val & B val)",
    ast_print_type(j, opt.strtab));
  ast_free_unattached(j);

  // An alias of the other kind stays as it is.
  ast_t* m = typealias_unfold(type_of("m"));
  ASSERT_STREQ("(J | A val | B val | I)", ast_print_type(m, opt.strtab));
  ast_free_unattached(m);

  // Twice[I] is written as a union, but it is the intersection I.
  ast_t* n = typealias_unfold(type_of("n"));
  ASSERT_STREQ("(A val & B val & C val & A val & B val)",
    ast_print_type(n, opt.strtab));
  ast_free_unattached(n);

  // The type argument of Id and the viewpoint of V are unions. Twice names a
  // union, but Twice[I] is an intersection.
  ast_t* g = typealias_unfold(type_of("g"));
  ASSERT_STREQ("(A val | B val | C val)", ast_print_type(g, opt.strtab));
  ast_free_unattached(g);

  ast_t* h = typealias_unfold(type_of("h"));
  ASSERT_STREQ("(A val | B val | C val)", ast_print_type(h, opt.strtab));
  ast_free_unattached(h);

  ast_t* k = typealias_unfold(type_of("k"));
  ASSERT_STREQ("(Twice[I] | A val | B val | C val)",
    ast_print_type(k, opt.strtab));
  ast_free_unattached(k);
}

TEST_F(AliasTest, UnfoldKeepsAliasesThatRepeatAFewTimes)
{
  // A check can depend on how the members are grouped, so only a type that a
  // walk would take long to get through loses its groups.
  const char* src =
    "trait val T\n"
    "trait val A\n"
    "trait val B\n"
    "type P is (T | A)\n"
    "type L is (T | B)\n"
    "type U is (P | L)\n"
    "type M is (P | B)\n"
    "type S is (P | M | P)\n"
    "type Q is (S | S)\n"
    "type I is (T & A)\n"
    "type J is (B & I & I)\n"
    "type Id[Z] is Z\n"
    "type Mixed is (P | Array[P])\n"
    "interface Test\n"
    "  fun z(u: U, s: S, q: Q, j: J, id: Id[S], cap: S val, mixed: Mixed)";

  DO(test_compile(src, "flatten"));

  for(ast_t* (*unfold)(ast_t*) : {typealias_unfold,
    typealias_unfold_keep_recursive, typealias_unfold_defer_arrows})
  {
    const char* expected[][2] = {{"u", "(P | L)"}, {"s", "(P | M | P)"},
      {"q", "(S | S)"}, {"j", "(B val & I & I)"}, {"id", "(P | M | P)"},
      {"cap", "(P val | M val | P val)"},
      {"mixed", "(P | Array[P] ref)"}};

    for(auto& e : expected)
    {
      ast_t* unfolded = unfold(type_of(e[0]));
      ASSERT_STREQ(e[1], ast_print_type(unfolded, opt.strtab)) << e[0];
      ast_free_unattached(unfolded);
    }
  }
}

TEST_F(AliasTest, UnfoldMakesATypeWithManyRepeatsInTypeArgumentsFlat)
{
  // Mix uses its type argument twice, once through another alias. So each
  // nested use doubles how often the innermost argument is reached.
  std::string type = "P";

  for(int i = 0; i < 9; i++)
    type = "Mix[" + type + "]";

  std::string src = std::string(
    "trait val T\n"
    "trait val A\n"
    "trait val B\n"
    "type P is (T | A)\n"
    "type With[Z: Any #any] is (Z | B)\n"
    "type Mix[Z: Any #any] is (Z | With[Z])\n"
    "type Named is ") + type + "\n"
    "interface Test\n"
    "  fun z(named: Named, written: " + type + ", few: Mix[Mix[P]])";

  DO(test_compile(src.c_str(), "flatten"));

  for(const char* name : {"named", "written"})
  {
    ast_t* unfolded = typealias_unfold(type_of(name));
    ASSERT_STREQ("(T val | A val | B val)",
      ast_print_type(unfolded, opt.strtab)) << name;
    ast_free_unattached(unfolded);
  }

  ast_t* few = typealias_unfold(type_of("few"));
  ASSERT_STREQ("(Mix[P] | With[Mix[P]])", ast_print_type(few, opt.strtab));
  ast_free_unattached(few);
}

TEST_F(AliasTest, RepeatedAliasesInAnEarlierDefaultTypeArgumentInBoundedTime)
{
  // The names pass unfolds A40 to fill in Y before the aliases below it are
  // resolved.
  std::string src = "class D[X: Any #any, Y: Any #any = (X | A40)]\n"
    "class E\n"
    "  fun f(x: D[T1]) => None\n"
    "class K\n"
    "  fun f(x: box->A40): (T1 | T2) => x\n"
    "trait val T1\n"
    "trait val T2\n"
    "type A0 is (T1 | T2)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string p = std::to_string(i - 1);
    src += "type A" + std::to_string(i) + " is (A" + p + " | A" + p + ")\n";
  }

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, DefaultTypeArgumentForEachLevelInBoundedTime)
{
  // The names pass unfolds each alias to fill in Y, before the ones that the
  // program declares after it are resolved. The passes after that must not use
  // answers that the names pass recorded about the aliases.
  std::string uses;
  std::string classes;
  std::string aliases;

  for(int i = 0; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    uses += "  fun d" + n + "(x: D" + n + "[Z]) => None\n";
    classes += "class D" + n + "[X: Any #any, Y: Any #any = (X | A" + n +
      ")]\n";
  }

  for(int i = 40; i >= 1; i--)
  {
    std::string p = std::to_string(i - 1);
    aliases += "type A" + std::to_string(i) + " is (A" + p + " | A" + p +
      ")\n";
  }

  std::string src = "class E\n" + uses +
    "class K\n"
    "  fun f(x: box->A40): (T1 | T2) => x\n" + classes +
    "trait val T1\n"
    "trait val T2\n"
    "trait val T3\n"
    "type Z is (T1 | T3)\n" + aliases +
    "type A0 is (T1 | T2)\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, AliasInConsumedDefaultTypeArgumentInBoundedTime)
{
  // For Y, the names pass applies the `^` to what each alias unfolds to, before
  // the aliases below it are resolved. The passes after that must not use the
  // answer that no alias repeats in it.
  std::string uses;
  std::string aliases;

  for(int i = 40; i >= 1; i--)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    uses += "  fun d" + n + "(x: D[A" + n + "]) => None\n";
    aliases += "type A" + n + " is (A" + p + " & A" + p + ")\n";
  }

  std::string src = "class E\n" + uses +
    "class K\n"
    "  fun f(x: box->A40): (T1 & T2) => x\n"
    "class D[X: Any #any, Y: Any #any = X^]\n"
    "trait val T1\n"
    "trait val T2\n" + aliases +
    "type A0 is (T1 & T2)\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, AliasesRepeatedOnlyInViewpointsKeepTheirGroups)
{
  // Each way through the viewpoints gives T1 and T2 with other recorded
  // capability changes, so those are not repeats. `~q` uses the method of the
  // first member, unless the one of a later member can replace it. M3's can
  // replace M1's, but not M2's. So Inner uses M2's, and M1 & Inner uses M1's.
  std::string src =
    "trait T1\n"
    "trait T2\n"
    "trait M1\n"
    "  fun q(a: U8 = 1): None\n"
    "trait M2\n"
    "  fun q(a: String): None\n"
    "trait M3\n"
    "  fun q(a: (U8 | None)): None\n"
    "type Inner is (M2 val & M3 val)\n"
    "type Outer is (M1 val & Inner & A9)\n"
    "class F\n"
    "  let o: Outer\n"
    "  new create(o': Outer) => o = o'\n"
    "  fun f() => o~q()()\n"
    "type A0 is (T1 val & T2 val)\n";

  for(int i = 1; i <= 9; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "type V" + n + " is box->A" + p + "\n"
      "type W" + n + " is ref->A" + p + "\n"
      "type A" + n + " is (V" + n + " & W" + n + ")\n";
  }

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, UnfoldKeepsNestedRecursiveAliases)
{
  // A walk that stops when it meets the same recursive alias again has to
  // reach the reference, also when an alias that isn't recursive names it.
  std::string src = repeat_often("P", "|", "(T1 | None)") +
    "trait val T1\n"
    "class C[X]\n"
    "type Tree is (None | C[Tree])\n"
    "type Same is Tree\n"
    "type Doc is (Tree | P9)\n"
    "type Docs is (Same | P9)\n"
    "type Id[Z] is Z\n"
    "type Named is (Id[Tree] | P9)\n"
    "interface Test\n"
    "  fun z(doc: Doc, docs: Docs, tree: Tree, named: Named)";

  DO(test_compile(src.c_str(), "flatten"));

  for(ast_t* (*unfold)(ast_t*) : {typealias_unfold,
    typealias_unfold_keep_recursive, typealias_unfold_defer_arrows})
  {
    ast_t* doc = unfold(type_of("doc"));
    ASSERT_STREQ("(Tree | T1 val | None val)",
      ast_print_type(doc, opt.strtab));
    ast_free_unattached(doc);

    ast_t* docs = unfold(type_of("docs"));
    ASSERT_STREQ("(Same | T1 val | None val)",
      ast_print_type(docs, opt.strtab));
    ast_free_unattached(docs);
  }

  for(ast_t* (*unfold)(ast_t*) : {typealias_unfold,
    typealias_unfold_keep_recursive})
  {
    ast_t* named = unfold(type_of("named"));
    ASSERT_STREQ("(Id[Tree] | T1 val | None val)",
      ast_print_type(named, opt.strtab));
    ast_free_unattached(named);
  }

  ast_t* tree = typealias_unfold(type_of("tree"));
  ASSERT_STREQ("(None val | C[Tree] ref)", ast_print_type(tree, opt.strtab));
  ast_free_unattached(tree);
}

TEST_F(AliasTest, UnfoldKeepsANestedAliasThatCannotUnfold)
{
  // Unfolding `V^` or `Id[Tree iso]^` without unfolding Tree stops at
  // `Tree iso`, which can't be written with the `^`. The definition of V names
  // Tree, and Id gets it as a type argument.
  std::string src = repeat_often("P", "|", "(T1 | None)") +
    "trait val T1\n"
    "class C[X]\n"
    "type Tree is (None | C[Tree])\n"
    "type V is Tree iso\n"
    "type W is (V^ | P9)\n"
    "type Id[X] is X\n"
    "type U is (Id[Tree iso]^ | P9)\n"
    "interface Test\n"
    "  fun z(w: W, u: U)";

  DO(test_compile(src.c_str(), "flatten"));
  ast_t* w = typealias_unfold_keep_recursive(type_of("w"));
  ASSERT_ID(TK_UNIONTYPE, w);
  ASSERT_STREQ("(V^ | T1 val | None val)", ast_print_type(w, opt.strtab));
  ast_free_unattached(w);

  ast_t* u = typealias_unfold_keep_recursive(type_of("u"));
  ASSERT_ID(TK_UNIONTYPE, u);
  ASSERT_STREQ("(Id[Tree iso]^ | T1 val | None val)",
    ast_print_type(u, opt.strtab));
  ast_free_unattached(u);
}

TEST_F(AliasTest, UnfoldIsFlatWithDeferredArrows)
{
  std::string src = repeat_often("A", "|", "(box->T1 | T2)") +
    "trait T1\n"
    "trait T2\n"
    "interface Test\n"
    "  fun z(x: A9)";

  DO(test_compile(src.c_str(), "flatten"));
  ast_t* x = typealias_unfold_defer_arrows(type_of("x"));
  ASSERT_ID(TK_UNIONTYPE, x);
  ASSERT_EQ(2u, ast_childcount(x));
  ASSERT_ID(TK_ARROW, ast_child(x));
  ASSERT_ID(TK_NOMINAL, ast_childidx(x, 1));
  ast_free_unattached(x);
}

TEST_F(AliasTest, UnionAliasesThatBecomeAnIntersectionInBoundedTime)
{
  std::string src =
    "trait T1\n"
    "trait T2\n"
    "type Twice[X] is (X | X)\n"
    "type A0 is (T1 val & T2 val)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string p = std::to_string(i - 1);
    src += "type A" + std::to_string(i) + " is (Twice[A" + p + "] & Twice[A" +
      p + "])\n";
  }

  src +=
    "class C\n"
    "  fun f(x: (A40 | None)) =>\n"
    "    match x\n"
    "    | let b: A40 => None\n"
    "    end\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, UnionOfAnAliasAndItsWrittenTypeIsThatType)
{
  // J repeats an alias very often, so its unfold can be flat. The union has to
  // become the intersection that both arguments stand for: a union can't be a
  // member of an intersection.
  const char* written[] = {"J", "(P9 & T3)", "(T1 & T2 & T3)"};

  for(const char* w : written)
  {
    std::string src = repeat_often("P", "&", "(T1 & T2)") + std::string(
      "trait T1\n"
      "trait T2\n"
      "trait T3\n"
      "trait T4\n"
      "type J is (P9 & T3)\n"
      "type D[X, Y] is (X | Y)\n"
      "class C\n"
      "  fun f(x: (D[J, ") + w + "] & T4)) => None";

    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(AliasTest, UnionOfAnAliasWithEphemeralMembersAndItsUnfoldIsThatType)
{
  // The capability of `J val` replaces the `^` of each `P9^`, so D has the same
  // members twice, once from the alias and once from its unfold.
  std::string src = repeat_often("P", "&", "(T1 & T2)") +
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "type J is (P9^ & P9^ & P9^ & T3)\n"
    "type D[X, Y] is (X | Y)\n"
    "interface Test\n"
    "  fun z(d: D[J val, box->J val])";

  DO(test_compile(src.c_str(), "flatten"));
  ast_t* d = typealias_unfold(type_of("d"));
  ASSERT_STREQ("(T1 val & T2 val & T3 val)", ast_print_type(d, opt.strtab));
  ast_free_unattached(d);
}

TEST_F(AliasTest, UnfoldKeepsAUnionOfOneTypeAUnion)
{
  std::string src = repeat_often("S", "|", "(String | String)") +
    "interface Test\n"
    "  fun z(repeated: S9, in_tuple: (S9, U8))";

  DO(test_compile(src.c_str(), "flatten"));

  ast_t* s = typealias_unfold(type_of("repeated"));
  ASSERT_ID(TK_UNIONTYPE, s);
  ASSERT_STREQ("(String val | String val)", ast_print_type(s, opt.strtab));
  ast_free_unattached(s);

  ast_t* element = typealias_unfold(ast_child(type_of("in_tuple")));
  ASSERT_ID(TK_UNIONTYPE, element);
  ASSERT_STREQ("(String val | String val)",
    ast_print_type(element, opt.strtab));
  ast_free_unattached(element);
}

TEST_F(AliasTest, AliasCycleInDefaultTypeArgumentIsAnError)
{
  // The names pass fills in Y and compares `U8` with `(A & T)`, before the
  // pass that rejects the cycle.
  const char* src =
    "trait T\n"
    "type A is B\n"
    "type B is A\n"
    "class C[X, Y = (X | (A & T))]\n"
    "primitive P\n"
    "  fun f(c: C[U8]) => None";

  const char* errs[] = {
    "type alias 'A' can't be infinitely recursive (cycle: A -> B -> A)",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AliasTest, AliasCycleThroughAUnionInDefaultTypeArgumentIsAnError)
{
  // The names pass unfolds the aliases of the cycle to fill in Y.
  const char* src =
    "trait S\n"
    "trait T\n"
    "type A is (B | T)\n"
    "type B is (A | S)\n"
    "class C[X, Y = (X | A)]\n"
    "primitive P\n"
    "  fun f(c: C[B]) => None";

  const char* errs[] = {
    "type alias 'A' can't be infinitely recursive (cycle: A -> B -> A)",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AliasTest, ErrorShowsTheMembersOfAliasesThatRepeatVeryOften)
{
  std::string src = repeat_often("A", "&", "(T1 val & T2 val)") +
    "trait T1\n"
    "trait T2\n"
    "class C\n"
    "  let _a: A8\n"
    "  new create(a: A8) => _a = a\n"
    "  fun g(x: U8) => None\n"
    "  fun f() => g(_a)";

  const char* errs[] = {"argument not assignable to parameter", NULL};
  const char* frame[] = {
    "argument type is (T1 val & T2 val)",
    "parameter type requires U8 val^",
    "no element of (T1 val & T2 val) is a subtype of U8 val^",
    NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(AliasTest, AliasCycleInTypeArgumentOfDefaultIsAnError)
{
  const char* src =
    "trait T\n"
    "type A is B\n"
    "type B is A\n"
    "type G[X] is (X^ & T)\n"
    "class C[X, Y = (X | (G[A] & T))]\n"
    "primitive P\n"
    "  fun f(c: C[U8]) => None";

  const char* errs[] = {
    "type alias 'A' can't be infinitely recursive (cycle: A -> B -> A)",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AliasTest, GrowingAliasInDefaultTypeArgumentIsAnError)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type G[Y] is (T1 & Y)\n"
    "type T[X] is (X | (G[T[Array[X]]] & T2))\n"
    "class C[X, Y = (X | T[X])]\n"
    "primitive P\n"
    "  fun f(c: C[U8]) => None";

  const char* errs[] = {
    "type alias 'T' can't be infinitely recursive (cycle: T[X] -> T[X])",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

// How the members of an intersection are grouped can change the capabilities
// of a type parameter that has it as its constraint. An alias groups them.
TEST_F(AliasTest, AliasGroupsTheCapabilitiesOfAConstraint)
{
  // The group can also repeat so often that an unfold makes the type flat.
  std::string often =
    repeat_often("Often", "&", "Inner[X]", "X", "T2 #read") +
    repeat_often("OftenIso", "&", "InnerIso[X]", "X", "T3 #send");

  for(bool repeats : {false, true})
  {
    SCOPED_TRACE(repeats);
    std::string src = often +
      "trait T1\n"
      "trait T2\n"
      "trait T3\n"
      "class E\n"
      "class F\n"
      "class G is (T1 & T2 & T3)\n"
      // T2 #read gives #read, and `#read & (trn | box)` is box.
      "type Inner[X: T2 #read] is (X & (E trn | F box))\n"
      "type Outer[X: T2 #read] is (T1 box & " +
      (repeats ? "Often9" : "Inner") + "[X])\n"
      "class C[B: T2 #read, A: Outer[B]]\n"
      "  fun f(a: A) =>\n"
      "    let x: A = a\n"
      // `(box | iso) & #send` is iso, so A is iso.
      "type InnerIso[X: T3 #send] is ((T2 box | T2 iso) & X)\n"
      "type OuterIso[X: T3 #send] is ((T1 val | T1 iso) & " +
      (repeats ? "OftenIso9" : "InnerIso") + "[X])\n"
      "class D[B: T3 #send, A: OuterIso[B]]\n"
      "  fun f(a: A) =>\n"
      "    let x: T1 iso = consume a\n"
      "class Use\n"
      "  fun f() =>\n"
      "    D[G iso, G iso].f(recover G end)";

    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(AliasTest, DefaultTypeArgumentKeepsMembersNotYetResolved)
{
  // The names pass fills in the defaults of C and D before it resolves the
  // bodies of the aliases.
  const char* src =
    "primitive Use\n"
    "  fun nested(c: C[P]): C[P, (P | (Q & R))] => c\n"
    "  fun alias(d: D[Q]): D[Q, (Q | R)] => d\n"
    "class C[X, Y = (X | (Q & R))]\n"
    "class D[X, Y = (X | R)]\n"
    "type P is (T1 & T2 & T3 & T4)\n"
    "type Q is (T5 & T6)\n"
    "type R is (T7 & T8)\n"
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "trait T4\n"
    "trait T5\n"
    "trait T6\n"
    "trait T7\n"
    "trait T8";

  DO(test_compile(src, "expr"));
}

TEST_F(AliasTest, DefaultTypeArgumentMergesMembersNotYetResolved)
{
  // In the names pass, P and S are the same type before their names are
  // resolved, so Y is P. The expr pass merges them too, so check before it.
  const char* src =
    "primitive Use\n"
    "  fun z(c: C[P]) => None\n"
    "class C[X, Y = (X | S)]\n"
    "type P is (T1 & T2)\n"
    "type S is (T1 & T2)\n"
    "trait T1\n"
    "trait T2";

  DO(test_compile(src, "flatten"));
  ast_t* args = ast_childidx(type_of("c"), 2);
  ASSERT_STREQ("P", ast_print_type(ast_childidx(args, 1), opt.strtab));
}

TEST_F(AliasTest, DefaultTypeArgumentKeepsUnresolvedMembersWithTheSameName)
{
  // The names T1 and T2 are other types in package a.
  add_module("a",
    "trait T1\n"
    "trait T2\n"
    "type S is (T1 & T2)\n");

  const char* src =
    "use a = \"a\"\n"
    "primitive Use\n"
    "  fun z(c: C[P], d: D[P]) => None\n"
    "class C[X, Y = (X | a.S)]\n"
    "class D[X, Y = (X | Q)]\n"
    "type P is (T1 & T2)\n"
    "type Q is (a.T1 & a.T2)\n"
    "trait T1\n"
    "trait T2";

  DO(test_compile(src, "expr"));
  ast_t* c_args = ast_childidx(type_of("c"), 2);
  ASSERT_STREQ("(P | S)",
    ast_print_type(ast_childidx(c_args, 1), opt.strtab));
  ast_t* d_args = ast_childidx(type_of("d"), 2);
  ASSERT_STREQ("(P | Q)",
    ast_print_type(ast_childidx(d_args, 1), opt.strtab));
}

TEST_F(AliasTest, DefaultTypeArgumentKeepsModifiedUnresolvedMembers)
{
  // The name T1 is another type in each package, and a `^` or a capability on
  // an alias goes through the members of the aliases in it.
  add_module("a",
    "trait T1\n"
    "  fun a()\n"
    "trait U1\n"
    "type Q is (T1 | U1)\n");
  add_module("b",
    "trait T1\n"
    "  fun b()\n"
    "trait U2\n"
    "trait U3\n"
    "type R is (T1 | U2 | U3)\n"
    "type S is (U2 | U3)\n");

  const char* src =
    "use a = \"a\"\n"
    "use b = \"b\"\n"
    "type V is (a.Q | b.S)\n"
    "type W is (a.Q | b.R)\n"
    "type VE is (a.Q^ | b.S^)\n"
    "type WE is (a.Q^ | b.R^)\n"
    "class D[X, Y = (X | W^)]\n"
    "  fun get(y: Y) => None\n"
    "class E[X, Y = (X | WE val)]\n"
    "  fun get(y: Y) => None\n"
    "class C\n"
    "  fun f(d: D[V^], x: b.T1) => d.get(x)\n"
    "  fun g(e: E[VE val], x: b.T1 val) => e.get(x)";

  DO(test_compile(src, "verify"));
}

TEST_F(AliasTest, PartialApplicationUsesTheGroupedMethod)
{
  // M3 can replace M1, but not M2. So M2 & M3 has the method of M2, and M1 with
  // that has the method of M1. In M1 & M2 & M3, it is the one of M3. That one
  // has no default for `a`, so calling the result without `a` is an error.
  std::string types = repeat_often("Often", "&", "Inner") +
    "trait M1\n"
    "  fun q(a: U8 = 1): None\n"
    "trait M2\n"
    "  fun q(a: String): None\n"
    "trait M3\n"
    "  fun q(a: (U8 | None)): None\n"
    "type Inner is (M2 & M3)\n"
    "type Id[Z] is Z\n"
    "class F\n"
    "  let o: Outer\n"
    "  new create(o': Outer) => o = o'\n";

  // How they reach the method: through the type itself, or through a type
  // that a viewpoint makes from it.
  const char* direct[] = {
    "  fun f(x: Outer) => x~q()()",
    "  fun f(x: Outer val) => x~q()()",
    "  fun f(x: Id[Outer]) => x~q()()",
    "  fun f(x: (Outer, U8)) => x._1~q()()",
    "  fun f[A: Outer](x: A) => x~q()()",
    "  fun f(x: (Outer | None)) =>\n"
    "    match x\n"
    "    | let y: Outer => y~q()()\n"
    "    end"};
  const char* viewed[] = {
    "  fun f(x: box->Outer) => x~q()()",
    "  fun f(x: this->Outer) => x~q()()",
    "  fun f() => o~q()()"};

  auto compiles = [&](const char* outer, const char* use)
  {
    SCOPED_TRACE(outer);
    SCOPED_TRACE(use);
    std::string src = types + use + "\ntype Outer is " + outer;
    DO(test_compile(src.c_str(), "verify"));
  };

  for(const char* outer : {"(M1 & Inner)", "(M1 & Inner & Inner)",
    "(M1 & (Inner & Inner))", "(M1 & Often1)", "(M1 & Often4)"})
  {
    for(const char* use : direct)
      DO(compiles(outer, use));

    for(const char* use : viewed)
      DO(compiles(outer, use));
  }

  // With this many repeats, a partial application through a viewpoint can use
  // the method of M3 (#4088).
  for(const char* use : direct)
    DO(compiles("(M1 & Often9)", use));

  // Many aliases that each use the same small ones don't double anything, so
  // the groups stay for all of them.
  std::string wide = "(M1 & Inner";
  std::string small;

  for(int i = 0; i < 8; i++)
  {
    std::string n = std::to_string(i);
    types = "trait S" + n + "\ntrait R" + n + "\n" +
      "type Small" + n + " is (S" + n + " & R" + n + ")\n" + types;
    small += "Small" + n + " & ";
  }

  for(int i = 0; i < 12; i++)
  {
    std::string n = std::to_string(i);
    types = "trait T" + n + "\ntype P" + n + " is (" + small + "T" + n + ")\n" +
      types;
    wide += " & P" + n;
  }

  wide += ")";

  for(const char* use : direct)
    DO(compiles(wide.c_str(), use));

  for(const char* use : viewed)
    DO(compiles(wide.c_str(), use));

  // The capability of the parameter goes through the aliases before the `^`.
  for(const char* outer : {"(M1 & Inner^)", "(M1 & Often4^)", "(M1 & Often9^)"})
    DO(compiles(outer, "  fun f(x: Outer val) => x~q()()"));
}

TEST_F(AliasTest, GroupsStayWithAMemberThatAValueFolds)
{
  // A value of W is a value of `T1 box`, so Outer changes when it is the type
  // of a value. The groups stay, so x~q uses the method of M1. `~q` uses the
  // method of the first member, unless the one of a later member can replace
  // it. M3's can replace M1's, but not M2's. So Inner uses M2's, and M1 & Inner
  // uses M1's.
  std::string types = repeat_often("Often", "&", "Inner") +
    "trait T1\n"
    "trait M1\n"
    "  fun q(a: U8 = 1): None\n"
    "trait M2\n"
    "  fun q(a: String): None\n"
    "trait M3\n"
    "  fun q(a: (U8 | None)): None\n"
    "type Inner is (M2 box & M3 box)\n"
    "type W is (T1 ref | T1 box)\n"
    "primitive P\n";

  for(const char* inner : {"Often1", "Often9"})
  {
    SCOPED_TRACE(inner);
    std::string outer = std::string("type Outer is (M1 box & ") + inner + " & ";

    std::string value = types +
      "  fun f(x: Outer) => x~q()()\n" + outer + "box->W)";
    DO(test_compile(value.c_str(), "verify"));

    std::string constraint = types +
      "  fun f[A: Outer](x: A) => x~q()()\n" + outer + "W)";
    DO(test_compile(constraint.c_str(), "verify"));
  }
}

TEST_F(AliasTest, AliasesThatAValueFoldsInBoundedTime)
{
  std::string src =
    "trait T1\n"
    "trait T2\n"
    "  fun m(): U8\n"
    "type A0 is (T2 box & box->(T1 ref | T1 box))\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string p = "A" + std::to_string(i - 1);
    src += "type A" + std::to_string(i) + " is (" + p + " & " + p + ")\n";
  }

  src +=
    "primitive P\n"
    "  fun f(x: A40): U8 => x.m()";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, AliasesWithManyDifferentTypeArgumentsKeepTheirGroups)
{
  // No reference repeats: each has another type argument, or a `^` or `!` in
  // another place. So the groups stay, and o~q uses the method of M1. `~q` uses
  // the method of the first member, unless the one of a later member can
  // replace it. M3's can replace M1's, but not M2's. So Inner uses M2's, and
  // M1 & Inner uses M1's.
  std::string traits;
  std::string wide;
  std::string modified;

  std::string ids;
  std::string id_body;

  for(int i = 0; i < 30; i++)
  {
    std::string n = "N" + std::to_string(i);
    traits += "trait " + n + "\n";
    wide += ((i > 0) ? " & W[" : "W[") + n + "]";
  }

  for(int i = 0; i < 8; i++)
  {
    std::string n = "I" + std::to_string(i);
    ids += "type " + n + "[Z: Any #any] is Z\n";
    id_body += ((i > 0) ? " & " : "") + n + "[Z]";
  }

  const char* mods[] = {"", "!", "^"};

  for(int i = 0; i < 81; i++)
  {
    modified += (i > 0) ? " & G[Z" : "G[Z";
    modified = modified + mods[i % 3] + ", Z" + mods[(i / 3) % 3] + ", Z" +
      mods[(i / 9) % 3] + ", Z" + mods[(i / 27) % 3] + "]";
  }

  std::string types =
    "trait M1\n"
    "  fun q(a: U8 = 1): None\n"
    "trait M2\n"
    "  fun q(a: String): None\n"
    "trait M3\n"
    "  fun q(a: (U8 | None)): None\n"
    "type Inner is (M2 & M3)\n"
    "class F\n"
    "  let o: Outer\n"
    "  new create(o': Outer) => o = o'\n"
    "  fun f() => o~q()()\n";

  std::string different = types + traits + ids +
    "type W[Z: Any #any] is (" + id_body + ")\n"
    "type Wide is (" + wide + ")\n"
    "type Outer is (M1 & Inner & Wide)";
  DO(test_compile(different.c_str(), "verify"));

  std::string params =
    "[A: Any #any*, B: Any #any*, C: Any #any*, D: Any #any*]";
  std::string by_modifier = types +
    "class K\n"
    "trait Tg" + params + "\n"
    "type G" + params + " is Tg[A, B, C, D]\n"
    "type Wide[Z: Any #any*] is (" + modified + ")\n"
    "type Outer is (M1 & Inner & Wide[K])";
  DO(test_compile(by_modifier.c_str(), "verify"));
}

TEST_F(AliasTest, AliasesThatCombineTheirTypeArgumentsInBoundedTime)
{
  // Each level uses each of its type parameters twice in the type arguments
  // that it gives to the level below.
  std::string src =
    "trait val T1\n"
    "trait val T2\n"
    "trait val T3\n"
    "type Alias is (T1 | T3)\n"
    "type A0[X, Y] is (X | Y)\n";

  for(int i = 1; i <= 40; i++)
  {
    src += "type A" + std::to_string(i) + "[X, Y] is A" +
      std::to_string(i - 1) + "[(X | Y), (Y | X)]\n";
  }

  for(const char* arg : {"T1", "Alias"})
  {
    SCOPED_TRACE(arg);
    std::string use = src +
      "class C\n"
      "  fun f(x: A40[" + arg + ", T2]) =>\n"
      "    let y: A40[" + arg + ", T2] = x\n";
    DO(test_compile(use.c_str(), "verify"));
  }
}

TEST_F(AliasTest, ConstraintOfMixedAliasChainTakesLittleWork)
{
  // As one flat list, the constraint would have another intersection for each
  // level, and the check of a type argument would compare each of those with
  // all the others.
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    int levels = 8 + (2 * i);
    std::string src =
      "trait val T1\n"
      "trait val T2\n"
      "trait val T3\n"
      "type A0 is (T1 | T2)\n";

    for(int n = 1; n <= levels; n++)
    {
      std::string p = std::to_string(n - 1);
      src += "type A" + std::to_string(n) + " is (A" + p + " | (A" + p +
        " & T3))\n";
    }

    std::string top = "A" + std::to_string(levels);
    src +=
      "class K[Y: " + top + "]\n"
      "primitive P\n"
      "  fun g[Y: " + top + "](x: Y) => None\n"
      "  fun f[Z: " + top + "](x: Z, k: K[Z]) => g[Z](x)\n";

    subtype_count_work(true);
    size_t before = subtype_work_count();
    test_compile(src.c_str(), "verify");
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
    ASSERT_FALSE(HasFatalFailure());
  }

  // With a flat list, two more levels take far more than four times the work.
  ASSERT_LT(work[1], work[0] * 4);
}

TEST_F(AliasTest, ProvidedTypesOfRepeatedAliasesTakeLittleWork)
{
  // The type arguments of J grow at each step, so the check stops, and then
  // continues with the types that each member of the intersection provides.
  const char* provides[] = {" is A", "\n  fun o(): U32"};

  for(const char* p : provides)
  {
    size_t work[2];

    for(int i = 0; i < 2; i++)
    {
      int levels = 8 + (2 * i);
      std::string src =
        "class W[X]\n"
        "interface I\n"
        "  fun f(): I\n"
        "  fun o(): U32\n"
        "trait A\n"
        "  fun f(): A\n"
        "  fun o(): U32\n"
        "trait K1\n"
        "trait K2 is K3\n"
        "trait K3\n"
        "type B0 is (K1 & K2)\n";

      for(int n = 1; n <= levels; n++)
      {
        std::string b = std::to_string(n - 1);
        src += "type B" + std::to_string(n) + " is (B" + b + " & B" + b +
          ")\n";
      }

      std::string top = "B" + std::to_string(levels);
      src += std::string("trait J[X]") + p + "\n"
        "  fun f(): (J[W[X]] & " + top + ")\n"
        "primitive P\n"
        "  fun apply(q: (J[U8] & " + top + ")): I => q\n";

      subtype_count_work(true);
      size_t before = subtype_work_count();

      if(p == provides[0])
        test_compile(src.c_str(), "expr");
      else
        test_error(src.c_str(), "expr");

      work[i] = subtype_work_count() - before;
      subtype_count_work(false);
      ASSERT_FALSE(HasFatalFailure());
    }

    // Each level would double the work if each use of an alias counted.
    ASSERT_LT(work[1], work[0] * 2);
  }
}

TEST_F(AliasTest, CallOnConstraintOfMixedAliasChainTakesLittleWork)
{
  // The compiler compares the members of the union at each level. An
  // intersection member that names the level below doesn't need the flat type
  // of that level.
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    int levels = 8 * (i + 1);
    std::string src =
      "trait val T1\n"
      "  fun m(): U32\n"
      "trait val T2\n"
      "  fun m(): U32\n"
      "trait val T3\n"
      "type A0 is (T1 | T2)\n";

    for(int n = 1; n <= levels; n++)
    {
      std::string p = std::to_string(n - 1);
      src += "type A" + std::to_string(n) + " is (A" + p + " | (A" + p +
        " & T3))\n";
    }

    src += "class C\n"
      "  fun f[Z: A" + std::to_string(levels) + "](x: Z): U32 => x.m()\n";

    size_t before = typealias_unfold_count();
    DO(test_compile(src.c_str(), "verify"));
    work[i] = typealias_unfold_count() - before;
  }

  // With a flat type for each of those members, the work grows by more than
  // this limit.
  ASSERT_LT(work[1], work[0] * 35);
}

TEST_F(AliasTest, ChecksOfTypeParametersThatRepeatATypeTakeLittleWork)
{
  // Each level names the level below twice.
  struct program_t
  {
    const char* what;
    bool typeparams;
    bool fits;
    const char* first;
    const char* level;
    const char* use;
    // The program without the check, or NULL. The work that it takes is left
    // out of the count.
    const char* declare;
  };

  static const program_t programs[] =
  {
    { "lower bound", false, true, "(C val | C iso)",
      "(BELOW & (BELOW | D val))",
      "primitive P\n"
      "  fun f[A: TOP](): A => recover iso C end\n", NULL },

    { "lower bound that doesn't fit", false, false, "(C val | C iso)",
      "(BELOW & (BELOW | D val))",
      "primitive P\n"
      "  fun f[A: TOP](): A => recover iso D end\n", NULL },

    { "lower bound with a class beside the alias", false, true,
      "(T1 val | T2 val)", "(BELOW & (BELOW | T3 val))",
      "primitive P\n"
      "  fun f[A: (C val & TOP)](): A => recover val E end\n", NULL },

    { "lower bound with a member that fits", false, false, "(C val | D val)",
      "((BELOW & E val) | BELOW)",
      "primitive P\n"
      "  fun f[A: TOP](): A => recover val E end\n",
      "primitive P\n"
      "  fun f[A: TOP]() => None\n" },

    { "upper bound", false, true, "(C ref | D ref)",
      "(BELOW & (BELOW | E ref))",
      "primitive P\n"
      "  fun f[A: TOP](x: A): Bool => x == x\n", NULL },

    { "alias beside a member that changes", false, true, "(C ref | D ref)",
      "(BELOW & (BELOW | E ref))",
      "interface ref Z\n"
      "primitive P\n"
      "  fun f[B: Z, A: (TOP & B)](x: A): Z => x\n", NULL },

    { "guard of an inherited method", false, true, "(T1 val | T2 val)",
      "(BELOW & (BELOW | T3 val))",
      "trait Tr\n"
      "  fun g[A: K val](): U8 => 0\n"
      "  fun g[A: K val](): U8 iftype A <: TOP => 1\n"
      "class X is Tr\n", NULL },

    { "type parameters", true, true, "(C ref | D ref)",
      "(BELOW & (BELOW | E ref))",
      "](x: TOP) => None\n", NULL }
  };

  for(const program_t& p : programs)
  {
    SCOPED_TRACE(p.what);
    size_t work[2];

    for(int i = 0; i < 2; i++)
    {
      int levels = 8 * (i + 1);
      std::string src =
        "trait T1\n"
        "trait T2\n"
        "trait T3\n"
        "class K is T1\n"
        "class C\n"
        "  fun box eq(o: Any box): Bool => true\n"
        "class D\n"
        "  fun box eq(o: Any box): Bool => true\n"
        "class E\n"
        "  fun box eq(o: Any box): Bool => true\n";

      if(p.typeparams)
        src += "primitive P\n  fun f[";

      for(int n = 0; n <= levels; n++)
      {
        std::string below = "X" + std::to_string(n - 1);
        std::string type = (n == 0) ? p.first : p.level;

        for(size_t at; (at = type.find("BELOW")) != std::string::npos;)
          type.replace(at, 5, below);

        std::string name = "X" + std::to_string(n);

        if(p.typeparams)
          src += ((n == 0) ? "" : ", ") + name + ": " + type;
        else
          src += "type " + name + " is " + type + "\n";
      }

      std::string top = "X" + std::to_string(levels);
      const char* uses[] = {p.use, p.declare};
      size_t took[] = {0, 0};

      for(int u = 0; (u < 2) && (uses[u] != NULL); u++)
      {
        std::string use = uses[u];
        use.replace(use.find("TOP"), 3, top);
        use = src + use;
        TearDown();
        SetUp();
        subtype_count_work(true);
        size_t before = subtype_work_count() + typealias_unfold_count();

        if(p.fits || (u == 1))
          test_compile(use.c_str(), "verify");
        else
          test_error(use.c_str(), "verify");

        took[u] = subtype_work_count() + typealias_unfold_count() - before;
        subtype_count_work(false);
      }

      ASSERT_GT(took[0], took[1]);
      work[i] = took[0] - took[1];
      ASSERT_FALSE(HasFatalFailure());
    }

    // If each use of a level counted, the work would be 256 times as much.
    EXPECT_LT(work[1], work[0] * 16);
  }
}

TEST_F(AliasTest, LowerBoundWithAliasesNamesTheElementThatDoesntFit)
{
  struct lower_t
  {
    const char* constraint;
    const char* value;
    const char* error;
  };

  static const lower_t bounds[] =
  {
    { "R2", "iso D", "D iso^ is not a subtype of A #send: it isn't a subtype "
      "of C val, an element of (C val | C iso)" },

    // D fits the intersection, but not the other member of the union, which is
    // the alias that the intersection names.
    { "S1", "val D", "D val^ is not a subtype of A val: it isn't a subtype of "
      "C val, an element of (C val | D val)" },

    { "(Y0 & (Y0 | D val))", "val D", "D val^ is not a subtype of A val: it "
      "isn't a subtype of C val, an element of (Y0 | D val)" },

    { "(S0 & T val)", "val C", "C val^ is not a subtype of A val: it isn't a "
      "subtype of D val, an element of (C val | D val)" },

    { "(T val & S2)", "val F", "F val^ is not a subtype of A val: it isn't a "
      "subtype of D val, an element of (D val | E val)" },

    { "(S3 | F val)", "val G", "G val^ is not a subtype of A val: it isn't a "
      "subtype of C val, a member of S3, an element of (S3 | F val)" },

    { "(S4 & T val)", "val F", "F val^ is not a subtype of A val: it isn't a "
      "subtype of D val, an element of (D val | E val)" },

    // D fits the intersection, though not every type in it.
    { "((S0 & D val) | E val)", "val D", "D val^ is not a subtype of A val: it "
      "isn't a subtype of E val, an element of ((S0 & D val) | E val)" }
  };

  for(const lower_t& b : bounds)
  {
    SCOPED_TRACE(b.constraint);
    TearDown();
    SetUp();
    std::string src =
      "trait T\n"
      "class C is T\n"
      "class D is T\n"
      "class E\n"
      "class F\n"
      "class G\n"
      "type R0 is (C val | C iso)\n"
      "type R1 is (R0 & (R0 | D val))\n"
      "type R2 is (R1 & (R1 | D val))\n"
      "type Y0 is C val\n"
      "type S0 is (C val | D val)\n"
      "type S1 is ((S0 & D val) | S0)\n"
      "type S2 is (D val | E val)\n"
      "type S3 is (C val & S2)\n"
      "type S4 is (T val & S2)\n"
      "primitive P\n"
      "  fun f[A: ";
    src += b.constraint;
    src += "](): A =>\n    recover ";
    src += b.value;
    src += " end\n";

    const char* errs[] = {"function body isn't the result type", NULL};
    const char* frame1[] = {"function return type", "function body type",
      b.error, NULL};
    const char** frames[] = {frame1, NULL};
    DO(test_expected_error_frames(src.c_str(), "verify", errs, frames));
  }
}

TEST_F(AliasTest, BoundKeepsOnlyAliasesThatTheCapabilityDoesntChange)
{
  struct program_t
  {
    const char* what;
    const char* src;
    const char* error;
  };

  static const program_t programs[] =
  {
    { "an alias of the value can't be an iso",
      "type X0 is (C iso | D iso)\n"
      "type X1 is (X0 | E val)\n"
      "primitive P\n"
      "  fun f[A: X1](x: A!): (C iso | D iso | E val) => consume x\n",
      "function body isn't the result type" },

    { "a consumed value can be an iso^",
      "type X0 is (C iso | D iso)\n"
      "type X1 is (X0 | E val)\n"
      "primitive P\n"
      "  fun g(x: (C iso | D iso | E val)) => None\n"
      "  fun f[A: X1](x: A) => g(consume x)\n",
      NULL },

    { "the elements of a tuple are aliased too",
      "type Y0 is ((C iso, D val) | D val)\n"
      "type Y1 is (Y0 | E val)\n"
      "interface I[T1]\n"
      "  fun g[B: T1](b: B): T1\n"
      "class K[T1]\n"
      "  fun g[B: T1](b: B): B! => b\n"
      "primitive P\n"
      "  fun h(i: I[Y1]) => None\n"
      "  fun f(k: K[Y1] ref) => h(k)\n",
      "argument not assignable to parameter" },

    { "an alias of a viewpoint can't be a trn",
      "type Y0[Q: C #read] is (Q->C trn | D val)\n"
      "type Y1[Q: C #read] is (Y0[Q] | E val)\n"
      "interface I[T1]\n"
      "  fun g[B: T1](b: B): T1\n"
      "class K[T1]\n"
      "  fun g[B: T1](b: B): B! => b\n"
      "primitive P\n"
      "  fun h[Q: C #read](i: I[Y1[Q]]) => None\n"
      "  fun f[Q: C #read](k: K[Y1[Q]] ref) => h[Q](k)\n",
      "argument not assignable to parameter" },

    { "a tuple has no lower bound",
      "type Y0 is ((C val, D val) | D val)\n"
      "type Y1 is (Y0 | E val)\n"
      "interface I[T1]\n"
      "  fun g[B: (T1 & Any val)](): B\n"
      "class K[T1]\n"
      "  fun g[B: (T1 & Any val)](): D val => recover val D end\n"
      "primitive P\n"
      "  fun h(i: I[Y1]) => None\n"
      "  fun f(k: K[Y1] ref) => h(k)\n",
      "argument not assignable to parameter" },

    { "an alias in a tuple keeps capabilities that it loses outside",
      "type X0 is (C val | C iso)\n"
      "type Y0 is ((X0, D val) | X0)\n"
      "type R0 is ((X0, D val) | C val)\n"
      "interface I[T1, R]\n"
      "  fun g[B: (T1 & T val)](b: B): R\n"
      "class K[T1]\n"
      "  fun g[B: (T1 & T val)](b: B): B => consume b\n"
      "primitive P\n"
      "  fun h(i: I[Y0, R0]) => None\n"
      "  fun f(k: K[Y0] ref) => h(k)\n",
      NULL },

    { "an upper bound without a capability that is ruled out",
      "type X0 is (C val | C iso)\n"
      "type X1 is (X0 | E val)\n"
      "primitive P\n"
      "  fun g(y: (C val | E val)) => None\n"
      "  fun f[A: (X1 & T val)](x: A) =>\n"
      "    g(x)\n"
      "    g(x)\n",
      NULL }
  };

  for(const program_t& p : programs)
  {
    SCOPED_TRACE(p.what);
    TearDown();
    SetUp();
    std::string src =
      "trait T\n"
      "class C is T\n"
      "class D is T\n"
      "class E is T\n";
    src += p.src;

    if(p.error == NULL)
      DO(test_compile(src.c_str(), "verify"));
    else
      TEST_ERRORS_1(src.c_str(), p.error);
  }
}

TEST_F(AliasTest, ConsumedValueOfAliasesThatRepeatFitsATag)
{
  // Each alias has an iso that the `consume` changes, so the bound has none of
  // the aliases. It has to leave out repeated members, or the check fails.
  std::string src =
    "class C\n"
    "class D\n"
    "interface tag Z\n"
    "type X0 is (C val | C iso)\n";

  for(int n = 1; n <= 13; n++)
  {
    std::string below = "X" + std::to_string(n - 1);
    src += "type X" + std::to_string(n) + " is (" + below + " & (" + below +
      " | D val))\n";
  }

  src +=
    "primitive P\n"
    "  fun f[A: X13](x: A): Z => consume x\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, UsesOfAliasesWithGrowingTypeArgumentsTakeLittleWork)
{
  // The number of different references grows with the square of the number of
  // levels. For each of these uses, the compiler goes through the members of A.
  // It must not make a flat type for each level.
  const char* uses[] = {
    "actor U\n"
    "  be f(x: A) => None\n",

    "class U\n"
    "  fun f[Y: A](x: Y) =>\n"
    "    iftype Y <: A then None end\n",

    "class U[Y: A]\n"
    "  fun f(x: Y): this->Y => x\n"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    size_t work[2];

    for(int i = 0; i < 2; i++)
    {
      int levels = 7 * (i + 1);
      std::string src =
        "trait val T1\n"
        "trait val T2\n"
        "trait val E is (T1 & T2)\n"
        "class val Cell[Q: Any #any]\n"
        "type X0[Q: Any #any] is (T1 & T2)\n";

      for(int n = 1; n <= levels; n++)
      {
        std::string p = "X" + std::to_string(n - 1);
        src += "type X" + std::to_string(n) + "[Q: Any #any] is ((E & " +
          p + "[Q]) | " + p + "[Q] | " + p + "[Cell[Q]])\n";
      }

      src += "type A is X" + std::to_string(levels) + "[T1]\n" + use;
      size_t before = typealias_unfold_count();
      test_compile(src.c_str(), "verify");
      work[i] = typealias_unfold_count() - before;
      ASSERT_FALSE(HasFatalFailure());
    }

    // As in AliasesWithGrowingTypeArgumentsTakeLittleWork.
    ASSERT_LT(work[1], work[0] * 16);
  }
}

TEST_F(AliasTest, MatchOnTypeParameterWithFewRepeatsTakesLittleWork)
{
  // These aliases don't repeat enough for a flat type. To split A4 into its
  // alternatives, the compiler would have to combine two sides that have 256
  // each. That is over the limit of 256, so it has to stop.
  const char* src =
    "trait val C1 is T3\n"
    "trait val C2 is T3\n"
    "trait val T3\n"
    "type A0 is ((C1 | C2) & T3)\n"
    "type A1 is (A0 & A0)\n"
    "type A2 is (A1 & A1)\n"
    "type A3 is (A2 & A2)\n"
    "type A4 is (A3 & A3)\n"
    "class X\n"
    "  fun f[A: A4](a: A): Bool =>\n"
    "    match a | let z: C1 => true else false end\n";

  size_t before = match_combined_count();
  DO(test_compile(src, "verify"));
  size_t work = match_combined_count() - before;
  ASSERT_LT((size_t)0, work);
  ASSERT_LT(work, (size_t)(256 * 256));
}

// The bounds of the type parameters B0, B1, ... Each one is `link`, with the
// next type parameter in place of `1` and the one after that in place of `2`.
// At the end, `last` is in place of both.
static std::string bound_chain(size_t length, const char* link,
  const char* last)
{
  std::string result;

  for(size_t i = 0; i < length; i++)
  {
    result += (i == 0) ? "B0: " : ", B" + std::to_string(i) + ": ";

    for(const char* c = link; *c != '\0'; c++)
    {
      size_t next = i + (size_t)(*c - '0');

      if((*c != '1') && (*c != '2'))
        result += *c;
      else if(next < length)
        result += "B" + std::to_string(next);
      else
        result += last;
    }
  }

  return result;
}

TEST_F(AliasTest, MatchOnTypeParameterWithRepeatedBoundsInBoundedTime)
{
  // With twice the work for each link, none of these would end.
  struct
  {
    const char* last;
    const char* method;
  } const cases[] = {
    {"T ref", "(b: B0): U8 => match b | let c: C => 1 else 2 end"},
    {"T ref", "(b: B0): U8 => match \\exhaustive\\ b | let t: T ref => 1 end"},
    {"T ref", "(b: B0): U8 => match (b, b) | (let c: C, _) => 1 else 2 end"},
    {"Any ref", "(b: B0): U8 => match b | let t: T ref => 1 else 2 end"},
    {"Any ref", "(b: B0): T ref ? => b as T ref"}
  };

  for(auto& c : cases)
  for(const char* link : {"(1 & 1)", "(1 & (1 & Any ref))"})
  {
    std::string src =
      "trait T\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[" + bound_chain(30, link, c.last) + "]" + c.method + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(AliasTest, WrongMatchOnTypeParameterWithRepeatedBoundsHasShortError)
{
  struct
  {
    const char* method;
    const char* error;
  } const cases[] = {
    {"(b: B0): U8 => match b | let d: D => 1 else 2 end",
      "this pattern can never match"},
    {"(b: B0): U8 => match b | let c: C val => 1 else 2 end",
      "this capture violates capabilities, because the match would need to "
      "differentiate by capability at runtime instead of matching on type "
      "alone"},
    {"(b: B0): C val ? => b as C val",
      "this capture violates capabilities, because the match would need to "
      "differentiate by capability at runtime instead of matching on type "
      "alone"}
  };

  for(auto& c : cases)
  {
    size_t notes[2];
    size_t const lengths[2] = {5, 30};

    for(size_t i = 0; i < 2; i++)
    {
      std::string src =
        "class C\n"
        "class D\n"
        "primitive P\n"
        "  fun f[" + bound_chain(lengths[i], "(1 & 1)", "C ref") + "]" +
        c.method + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
      notes[i] = 0;

      for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
        e = e->frame)
        notes[i]++;
    }

    // Each link can add its own notes, but not those of the next links again.
    EXPECT_LT((size_t)0, notes[0]);
    EXPECT_LE(notes[1], 8 * notes[0]);
  }
}

TEST_F(AliasTest, MatchOnTypeParameterExpandsEachBoundOnce)
{
  // Each bound names the next two type parameters, so the number of ways to get
  // to a type parameter grows with every link.
  size_t work[2];
  size_t const lengths[2] = {8, 16};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src =
      "trait T\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "primitive P\n"
      "  fun f[" + bound_chain(lengths[i], "(1 & 2)", "T ref") + "](b: B0)\n"
      "    : U8\n"
      "  =>\n"
      "    match b | let c: C => 1 else 2 end\n";
    TearDown();
    SetUp();
    size_t before = match_combined_count();
    DO(test_compile(src.c_str(), "verify"));
    work[i] = match_combined_count() - before;
  }

  ASSERT_LT((size_t)0, work[0]);
  ASSERT_LT(work[1], 3 * work[0]);
}

TEST_F(AliasTest, MatchOnTypeParameterWithTwoDifferentBounds)
{
  // Only a Bool fits both B and C. To find that the two cases cover it, the
  // compiler has to split both type parameters.
  for(const char* second : {"    | false => 2\n", ""})
  {
    std::string src = std::string(
      "class val C1\n"
      "class val C2\n"
      "primitive P\n"
      "  fun f[A: (B & C), B: (Bool | C1), C: (Bool | C2)](a: A): U8 =>\n"
      "    match \\exhaustive\\ a\n"
      "    | true => 1\n") + second +
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(strstr(second, "false") != NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {"match marked \\exhaustive\\ is not exhaustive",
        NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

TEST_F(AliasTest, MatchOnTypeParameterWithRepeatedBoundsNeedsEachCase)
{
  // The chain ends in (T1 | T2), so the match needs a case for each trait.
  for(const char* link : {"1", "(1 & 1)", "(1 & 2)"})
  for(bool complete : {true, false})
  {
    std::string src =
      "trait val T1\n"
      "  fun a(): U8\n"
      "trait val T2\n"
      "  fun b(): U8\n"
      "primitive P\n"
      "  fun f[" + bound_chain(6, link, "(T1 | T2)") + "](b: B0): U8 =>\n"
      "    match \\exhaustive\\ b\n"
      "    | let t: T1 => 1\n" +
      (complete ? "    | let t: T2 => 2\n" : "") +
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(complete)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {"match marked \\exhaustive\\ is not exhaustive",
        NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

TEST_F(AliasTest, IftypeGuardWithRepeatedAliasesInBoundedTime)
{
  // For the call, the compiler checks whether every member of A40 is `Any`.
  std::string src =
    "interface val E1\n"
    "interface val E2\n"
    "type A0 is (E1 & E2)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string p = std::to_string(i - 1);
    src += "type A" + std::to_string(i) + " is (A" + p + " & A" + p + ")\n";
  }

  src +=
    "class C[X: Any val]\n"
    "  fun g(): Bool => D[Array[X] val].f()\n"
    "class D[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): Bool => false\n"
    "  fun f(): Bool iftype A <: A40 => true\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, LiteralProvidesAUnionOfOneType)
{
  // The type argument makes both members of the union T. That leaves one type,
  // so `t` is the method of T, and not the local variable.
  const char* src =
    "trait T\n"
    "  fun t(): U32 => 1\n"
    "trait S is T\n"
    "  fun s(): U32 => 2\n"
    "type A[X: Any #any] is (X | T)\n"
    "type B[X: Any #any] is (A[X] & S)\n"
    "class K\n"
    "  fun f() =>\n"
    "    let t = \"\"\n"
    "    object is A[T]\n"
    "      fun a(): U32 => t()\n"
    "    end\n"
    "  fun g() =>\n"
    "    let t = \"\"\n"
    "    object is B[T]\n"
    "      fun a(): U32 => t()\n"
    "    end\n";

  DO(test_compile(src, "verify"));

  TearDown();
  SetUp();

  // A literal can't provide a union that is written, also through an alias.
  const char* errs[] = {"invalid provides type. Can only be interfaces, traits "
    "and intersects of those.", NULL};
  DO(test_expected_errors(
    "trait T\n"
    "trait S is T\n"
    "type C is (S | T)\n"
    "class K\n"
    "  fun f() => object is C end\n", "expr", errs));
}

TEST_F(AliasTest, ProvidesChecksTypeArgumentsOfAnAlias)
{
  const char* types[] = {
    "class K is LIST\n",
    "struct K is LIST\n",
    "actor K is LIST\n",
    "primitive K is LIST\n",
    "trait K is LIST\n",
    "interface K is LIST\n",
    "primitive P\n  fun f() => object is LIST end\n"};

  const char* constraint = "type argument is outside its constraint";

  struct
  {
    const char* list;
    const char* error;
  } lists[] = {
    {"Al[Foo]", constraint},
    {"Id[Al[Foo]]", constraint},
    {"View[Foo]", constraint},
    {"Two[A, String]", constraint},
    {"(Al[Foo] & H[U8])", constraint},
    {"(H[U8] & Al[Foo])", constraint},
    // The alias doesn't use the argument.
    {"Drop[G[Foo]]", constraint},
    {"Drop[ToBox[(U8, U8)]]", "can't apply a capability to a tuple"},
    // What the alias stands for has the same mistake. It's one error.
    {"AlG[Foo]", constraint},
    {"Id[G[Foo]]", constraint},
    {"Id[H[G[Foo]]]", constraint},
    {"(AlG[Foo] & H[U8])", constraint},

    {"Al[A]", NULL},
    {"Id[Al[A]]", NULL},
    {"View[A]", NULL},
    {"Two[A]", NULL},
    {"(Al[A] & H[U8])", NULL},
    {"Drop[G[A]]", NULL}};

  for(const char* type : types)
  {
    for(auto& l : lists)
    {
      std::string decl = type;
      decl.replace(decl.find("LIST"), 4, l.list);
      std::string src =
        "trait T\n"
        "trait G[Q: A #read]\n"
        "trait H[Q]\n"
        "class A\n"
        "class Foo\n"
        "type Al[L: A #read] is T\n"
        "type AlG[L: A #read] is G[L]\n"
        "type Id[Q: Any #any] is Q\n"
        "type View[L: A #read] is L->T\n"
        "type Two[L: A #read, M: (U8 | U16) = U8] is T\n"
        "type Drop[Q] is T\n"
        "type ToBox[Q: Any #any] is Q box\n" + decl;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(l.error == NULL)
      {
        TEST_VERIFY(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), l.error);
      }
    }
  }

  // The type parameters of the class are the type arguments.
  const char* generic =
    "trait T\n"
    "class A\n"
    "class Foo\n"
    "type Al[L: A #read] is T\n"
    "class Good[X: A #read] is Al[X]\n"
    "class Bad[X: Foo #read] is Al[X]\n";
  TearDown();
  SetUp();
  TEST_ERRORS_1(generic, constraint);

  // The class of an object literal is outside the iftype, so the condition
  // doesn't narrow X in its provides list. A method guard does.
  std::string prefix =
    "trait T\n"
    "trait A\n"
    "type Al[L: A #read] is T\n"
    "primitive P\n"
    "  fun f[X: Any #read]() =>\n";
  TearDown();
  SetUp();
  TEST_ERRORS_1((prefix +
    "    iftype X <: A #read then\n"
    "      object is Al[X] end\n"
    "      None\n"
    "    end\n").c_str(), constraint);

  TearDown();
  SetUp();
  TEST_VERIFY((prefix +
    "    None\n"
    "  fun f[X: Any #read]() iftype X <: A #read =>\n"
    "    object is Al[X] end\n"
    "    None\n").c_str());
}

TEST_F(AliasTest, RepeatedAliasesInProvidesInBoundedTime)
{
  std::string src =
    "trait T\n"
    "  fun t(): U32 => 1\n"
    "type A0 is (T & T)\n"
    "type B0[X: Any #any] is (T & X)\n"
    "type C0[X: Any #any, Y: Any #any] is (X & Y)\n"
    "type D0[X: Any #any] is (T & X)\n"
    "type E0[X: Any #any] is (T & X)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "type A" + n + " is (A" + p + " & A" + p + ")\n"
      "type B" + n + "[X: Any #any] is (B" + p + "[X] & B" + p + "[X])\n"
      "type C" + n + "[X: Any #any, Y: Any #any] is C" + p +
      "[(X & Y), (Y & X)]\n"
      "type D" + n + "[X: Any #any] is (D" + p + "[X] & E" + p + "[X])\n"
      "type E" + n + "[X: Any #any] is (D" + p + "[X] & E" + p + "[X])\n";
  }

  // Each default type argument uses the two before it.
  src += "type F[X0: Any #any, X1: Any #any = (T & X0)";

  for(int i = 2; i <= 60; i++)
    src += ", X" + std::to_string(i) + ": Any #any = (X" +
      std::to_string(i - 1) + " & X" + std::to_string(i - 2) + ")";

  src += "] is X60\n";

  // In each literal, `t` and `u` are methods that come from T and U through the
  // whole chain, so the literal doesn't capture the local variables.
  src +=
    "trait U\n"
    "  fun u(): U32 => 2\n"
    "class C is A40\n"
    "class D is B40[U]\n"
    "class K\n"
    "  fun f() =>\n"
    "    let t = \"\"\n"
    "    object is A40\n"
    "      fun a(): U32 => t()\n"
    "    end\n"
    "  fun g() =>\n"
    "    let t = \"\"\n"
    "    let u = \"\"\n"
    "    object is B40[U]\n"
    "      fun a(): (U32, U32) => (t(), u())\n"
    "    end\n"
    "  fun h() =>\n"
    "    let t = \"\"\n"
    "    let u = \"\"\n"
    "    object is C40[T, U]\n"
    "      fun a(): (U32, U32) => (t(), u())\n"
    "    end\n"
    "  fun i() =>\n"
    "    let t = \"\"\n"
    "    let u = \"\"\n"
    "    object is D40[U]\n"
    "      fun a(): (U32, U32) => (t(), u())\n"
    "    end\n"
    "  fun j() =>\n"
    "    let t = \"\"\n"
    "    let u = \"\"\n"
    "    object is F[U]\n"
    "      fun a(): (U32, U32) => (t(), u())\n"
    "    end\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, LiteralProvidesTheEndOfALongAliasChain)
{
  std::string src =
    "trait T\n"
    "  fun t(): U32 => 1\n"
    "type A0 is T\n";

  for(int i = 1; i <= 200; i++)
    src += "type A" + std::to_string(i) + " is A" + std::to_string(i - 1) +
      "\n";

  // `t` is the method, so the literal doesn't capture the local variable.
  src +=
    "class K\n"
    "  fun f() =>\n"
    "    let t = \"\"\n"
    "    object is A200\n"
    "      fun a(): U32 => t()\n"
    "    end\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, LiteralProvidesEachTypeArgumentOfAnAlias)
{
  // The literals get the methods from both type arguments, so they don't
  // capture the local variables with those names. First doesn't use its second
  // one, so the last literal captures `u`.
  const char* src =
    "trait U\n"
    "  fun u(): U32 => 1\n"
    "trait V\n"
    "  fun v(): U32 => 2\n"
    "type Id[X: Any #any] is X\n"
    "type Both[X: Any #any, Y: Any #any] is (Id[X] & Id[Y])\n"
    "type Wrap[Z: Any #any] is Id[Z]\n"
    "type Same[X: Any #any, Y: Any #any = Id[X]] is Y\n"
    "type First[X: Any #any, Y: Any #any] is Id[X]\n"
    "class K\n"
    "  fun f() =>\n"
    "    let u = \"\"\n"
    "    let v = \"\"\n"
    "    object is (Id[U] & Id[V])\n"
    "      fun a(): (U32, U32) => (u(), v())\n"
    "    end\n"
    "  fun g() =>\n"
    "    let u = \"\"\n"
    "    let v = \"\"\n"
    "    object is Both[U, V]\n"
    "      fun a(): (U32, U32) => (u(), v())\n"
    "    end\n"
    "  fun h() =>\n"
    "    let u = \"\"\n"
    "    let v = \"\"\n"
    "    object is (Wrap[U] & Wrap[V])\n"
    "      fun a(): (U32, U32) => (u(), v())\n"
    "    end\n"
    "  fun i() =>\n"
    "    let u = \"\"\n"
    "    let v = \"\"\n"
    "    object is (Same[U] & Same[V])\n"
    "      fun a(): (U32, U32) => (u(), v())\n"
    "    end\n"
    "  fun j() =>\n"
    "    let u = \"\"\n"
    "    object is First[V, U]\n"
    "      fun a(): (U32, String) => (v(), u)\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(AliasTest, UnfoldAfterThePassesRecordsNothing)
{
  // pony_compiler lets actors that share a program unfold aliases at the same
  // time, so an unfold must not change the program.
  const char* src =
    "class C\n"
    "type G is (C | None)\n"
    "class K\n"
    "  fun f(x: G) => None\n";

  DO(test_compile(src, "verify"));
  ast_t* type = type_of("x");
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(type));
  ast_t* def = (ast_t*)ast_data(type);
  program_alias_body_changed(def);

  ast_free_unattached(typealias_unfold(type));
  ASSERT_FALSE(typealias_is_recursive(def));

  bool answer;
  ASSERT_FALSE(program_alias_answer(def, ALIAS_REPEATS_OFTEN, &answer));
  ASSERT_FALSE(program_alias_answer(def, ALIAS_IS_RECURSIVE, &answer));
}

TEST_F(AliasTest, LongChainOfRepeatedAliasesTakesLittleWork)
{
  // Each level adds a member. A flat type for each level would make the work
  // grow with the square of their number.
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    std::string src =
      "trait val T0\n"
      "type A0 is T0\n";

    for(int n = 1; n <= 100 * (i + 1); n++)
    {
      std::string at = std::to_string(n);
      std::string p = std::to_string(n - 1);
      src += "trait val T" + at + "\ntype A" + at + " is (T" + at + " & A" + p +
        " & A" + p + ")\n";
    }

    subtype_count_work(true);
    size_t before = subtype_work_count();
    test_compile(src.c_str(), "flatten");
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
    ASSERT_FALSE(HasFatalFailure());
  }

  // With flat types, the work would grow with the square of the number of
  // levels.
  ASSERT_LT(work[1], work[0] * 3);
}

TEST_F(AliasTest, AliasesWithGrowingTypeArgumentsTakeLittleWork)
{
  // Each level uses the one below with two type arguments, so the number of
  // different references grows with the square of the number of levels. In the
  // first program, the compiler compares two members of the union at each
  // level. In the second, it looks for a tuple in the constraint. Neither can
  // make a flat type for each level.
  const char* levels_of[][3] = {
    {"type X", " is (Id[X", "[Q]] | Opt[X#[Cell[Q] val]])"},
    {"type X", " is ((E val & X", "[Q]) | X#[Q] | X#[Cell[Q] val])"}
  };
  const char* uses[] = {"  fun f(x: A): A => x\n",
    "  fun f[Y: A](x: Y): Any tag => x\n"};

  for(int program = 0; program < 2; program++)
  {
    size_t work[2];

    for(int i = 0; i < 2; i++)
    {
      int levels = 10 * (i + 1);
      std::string src =
        "trait T1\n"
        "trait T2\n"
        "class E is (T1 & T2)\n"
        "class Cell[Q: Any #any]\n"
        "type Id[Q: Any #any] is Q\n"
        "type Opt[Q: Any #any] is (Q | None)\n"
        "type X0[Q: Any #any] is (T1 val | T2 val)\n";

      for(int n = 1; n <= levels; n++)
      {
        std::string below = std::to_string(n - 1);
        std::string rest = levels_of[program][2];

        for(size_t at = rest.find('#'); at != std::string::npos;
          at = rest.find('#'))
          rest.replace(at, 1, below);

        src += levels_of[program][0] + std::to_string(n) +
          "[Q: Any #any]" + levels_of[program][1] + below + rest + "\n";
      }

      src += "type A is X" + std::to_string(levels) + "[T1 val]\n"
        "primitive P\n" + uses[program];

      size_t before = typealias_unfold_count();
      DO(test_compile(src.c_str(), "verify"));
      work[i] = typealias_unfold_count() - before;
    }

    // Each level also has more members than the one below, because a written
    // union keeps all of them. With a flat type for each level, the work grows
    // by more than this limit.
    ASSERT_LT(work[1], work[0] * 12);
  }
}

TEST_F(AliasTest, AliasesWithGrowingTypeArgumentsInBoundedTime)
{
  // Each level doubles the number of different references to the aliases below
  // it.
  std::string direct = "type A0[X: Any val] is B[X, X]\n";
  std::string through =
    "type V[X: Any val] is (X | P)\n"
    "type W[X: Any val] is (X | Q)\n"
    "type C0[X: Any val] is (X | R)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    direct += "type A" + n + "[X: Any val] is (A" + p + "[(X | P)] | A" + p +
      "[(X | Q)])\n";
  }

  for(int i = 1; i <= 16; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    through += "type C" + n + "[X: Any val] is (C" + p + "[V[X]] | C" + p +
      "[W[X]])\n";
  }

  std::string types =
    "class val P\n"
    "class val Q\n"
    "class val R\n"
    "class val T\n"
    "class val B[X: Any val, Y: Any val]\n";

  std::string src = types + direct + "class Use\n  fun f(x: A40[T]) => None";
  DO(test_compile(src.c_str(), "verify"));

  // C16 has too many different references to count, so it stays as it is
  // written.
  src = types + through + "interface Test\n  fun z(x: C16[T])";
  DO(test_compile(src.c_str(), "flatten"));
  ast_t* x = typealias_unfold(type_of("x"));
  ASSERT_STREQ("(C15[V[T val]] | C15[W[T val]])",
    ast_print_type(x, opt.strtab));
  ast_free_unattached(x);
}

TEST_F(AliasTest, MembersOfAGenericAliasWithOtherGroupsStayApart)
{
  // J and K have the same traits. `~q` uses the method of M1 on J, and the one
  // of M3 on K. So D[J, K] has to keep both types.
  const char* src =
    "trait M1\n"
    "  fun q(a: U8)\n"
    "trait M2\n"
    "  fun q(a: String)\n"
    "trait M3\n"
    "  fun q(a: (U8 | None) = None)\n"
    "type Inner is (M2 & M3)\n"
    "type J is (M1 & Inner)\n"
    "type K is (M1 & M2 & M3)\n"
    "type D[X, Y] is (X & Y)\n"
    "interface Test\n"
    "  fun z(jk: D[J, K], jj: D[J, J])";

  DO(test_compile(src, "flatten"));
  ast_t* jk = typealias_unfold(type_of("jk"));
  ASSERT_STREQ("(J & K)", ast_print_type(jk, opt.strtab));
  ast_free_unattached(jk);
  ast_t* jj = typealias_unfold(type_of("jj"));
  ASSERT_STREQ("(M1 ref & Inner)", ast_print_type(jj, opt.strtab));
  ast_free_unattached(jj);
}

TEST_F(AliasTest, GroupsStayWhenARedundantMemberHasTheRepeats)
{
  // Often9 repeats often, and T1 makes it redundant in Repeats. A value of type
  // Outer doesn't need it, so the members of Outer keep their groups, and ~q
  // uses the method of M1. `~q` uses the method of the first member, unless the
  // one of a later member can replace it. M3's can replace M1's, but not M2's.
  // So Inner uses M2's, and M1 & Inner uses M1's. First comes before Outer,
  // which it has a member in common with.
  std::string src = repeat_often("Often", "&", "(T1 & T2)") +
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "trait M1\n"
    "  fun q(a: U8 = 1): None\n"
    "trait M2\n"
    "  fun q(a: String): None\n"
    "trait M3\n"
    "  fun q(a: (U8 | None)): None\n"
    "type Inner is (M2 & M3)\n"
    "type First is (Outer | (M1 & Inner & Repeats))\n"
    "type Repeats is (Often9 | T1)\n"
    "type Outer is (M1 & Inner & Repeats)\n"
    "class F\n"
    "  let o: Outer\n"
    "  new create(o': Outer) => o = o'\n"
    "  fun f() => o~q()()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(AliasTest, DefaultTypeArgumentKeepsMembersOfConsumedUnresolvedAlias)
{
  // The `^` can't be applied to P while the capabilities of its traits aren't
  // known.
  const char* src =
    "primitive Use\n"
    "  fun z(c: C[P^]): C[P^, (P^ | (Q & R))] => c\n"
    "class C[X: Any #any*, Y: Any #any* = (X | (Q & R))]\n"
    "type P is (T1 & T2 & T3 & T4)\n"
    "type Q is (T1 & T2)\n"
    "type R is (T3 & T4)\n"
    "trait iso T1\n"
    "trait iso T2\n"
    "trait iso T3\n"
    "trait iso T4";

  DO(test_compile(src, "expr"));
}

TEST_F(AliasTest, UnresolvedTupleInDefaultTypeArgumentIsAnError)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: C[U8]) => None\n"
    "class C[X, Y = (X | (Q^ & T4))]\n"
    "type Q is (T1 & (T2, T3))\n"
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "trait T4";

  const char* err =
    "(T2 ref^, T3 ref^) is a tuple type, so it can't be a member of an "
    "intersection type: only traits and interfaces can";
  const char* errs[] = {err, err, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AliasTest, StructInNestedUnionAliases)
{
  std::string src = repeat_often("A", "|", "S") +
    "struct S\n"
    "primitive P\n"
    "  fun f(x: A9) => None";

  const char* errs[] = {
    "A0 is a struct, so it can't be a member of a union type",
    "A0 is a struct, so it can't be a member of a union type", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
}

TEST_F(AliasTest, BareLambdaInNestedUnionAliases)
{
  std::string src = repeat_often("A", "|", "@{(): None}") +
    "primitive P\n"
    "  fun f(x: A9) => None";

  const char* errs[] = {
    "A0 is a bare type, so it can't be a member of a union type",
    "A0 is a bare type, so it can't be a member of a union type", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
}

TEST_F(AliasTest, UnfoldKeepsNestedAliasesWithOtherModifiersOrArgumentsApart)
{
  std::string src = repeat_often("R", "|", "A0[U8]") +
    "class C[X]\n"
    "type A0[X] is (C[X] iso | None)\n"
    "type A1 is (A0[U8] | A0[U8]^ | A0[U8]! | A0[U16] | A0[U8] val | R9)\n"
    "interface Test\n"
    "  fun z(x: A1)";

  DO(test_compile(src.c_str(), "flatten"));
  ast_t* x = typealias_unfold(type_of("x"));
  std::string printed = ast_print_type(x, opt.strtab);
  ast_free_unattached(x);

  const char* members[] = {"C[U8 val] iso", "C[U8 val] iso^", "C[U8 val] iso!",
    "C[U16 val] iso", "C[U8 val] val"};
  printed = " " + printed.substr(1, printed.size() - 2) + " ";

  for(const char* member : members)
  {
    std::string want = std::string(" ") + member + " ";
    size_t at = printed.find(want);
    ASSERT_NE(std::string::npos, at) << member << " in" << printed;
    ASSERT_EQ(std::string::npos, printed.find(want, at + 1)) << member
      << " in" << printed;
  }
}

TEST_F(AliasTest, UnfoldMarksPrivateTypesFromNestedAliases)
{
  // The mark is the position of the reference that names the private type
  // through an alias: Inner in the definition of Outer for _P, and the type of
  // the parameter for _Q.
  std::string src = repeat_often("R", "|", "Inner") +
    "class val _P\n"
    "class val _Q\n"
    "class val _R\n"
    "type Inner is (_P | _R)\n"
    "type Outer is\n"
    "  (Inner | _Q | R9)\n"
    "interface Test\n"
    "  fun z(x:\n"
    "    Outer)";

  DO(test_compile(src.c_str(), "flatten"));
  ast_t* x = typealias_unfold(type_of("x"));
  ASSERT_ID(TK_UNIONTYPE, x);
  ASSERT_EQ(3u, ast_childcount(x));
  size_t reference = ast_line(type_of("x"));
  size_t lines[] = {reference - 3, reference - 3, reference};

  for(size_t i = 0; i < 3; i++)
  {
    ast_t* member = ast_childidx(x, i);
    ASSERT_ID(TK_NOMINAL, member);
    ASSERT_EQ(7u, ast_childcount(member));
    ASSERT_EQ(lines[i], ast_line(ast_childidx(member, 6))) << i;
  }

  ast_free_unattached(x);
}

// Aliases where each one uses the one below it twice, the second time in a
// union.
static std::string union_in_isect_chain(int depth, const char* use)
{
  std::string src =
    "class C\n"
    "class D\n"
    "class E\n"
    "trait T\n"
    "type A0 is (C val | D val)\n";

  for(int i = 1; i <= depth; i++)
  {
    std::string p = std::to_string(i - 1);
    src += "type A" + std::to_string(i) + " is (A" + p + " & (A" + p +
      " | E val))\n";
  }

  return src + use;
}

TEST_F(AliasTest, AliasesRepeatedInUnionsOfTypeParamConstraintInBoundedTime)
{
  std::string src = union_in_isect_chain(10, "class X[A: A10]\n");

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, AliasesRepeatedInUnionsOfTypeArgumentInBoundedTime)
{
  std::string src = union_in_isect_chain(40,
    "class X[A: Any val]\n"
    "class Y\n"
    "  fun f(x: X[A40]) => None\n");

  TEST_ERRORS_1(src.c_str(), "can't be a member of an intersection type");
}

TEST_F(AliasTest, AliasesRepeatedInUnionsOfInheritedGuardInBoundedTime)
{
  std::string src = union_in_isect_chain(10,
    "trait Tr[A: A10]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: T val => 1\n"
    "class X[A: A10] is Tr[A]\n");

  DO(test_compile(src.c_str(), "verify"));
}

// Aliases with a type parameter. `first` declares the first one, and `step` the
// ones of each level, with # for the level and @ for the level before it.
static std::string generic_alias_chain(int depth, const char* step,
  const char* first = "type X0[W] is (C[W] ref | E[W] ref)\n")
{
  std::string src = std::string(
    "class C[Q]\n"
    "class E[Q]\n") + first;

  for(int i = 1; i <= depth; i++)
  {
    for(const char* c = step; *c != '\0'; c++)
    {
      if(*c == '#')
        src += std::to_string(i);
      else if(*c == '@')
        src += std::to_string(i - 1);
      else
        src += *c;
    }
  }

  return src;
}


TEST_F(AliasTest, GenericAliasesRepeatedInDeclarationsInBoundedTime)
{
  std::string src = generic_alias_chain(40,
    "type X#[W] is (X@[W] & (X@[W] | E[W] ref))\n");
  TEST_COMPILE(src.c_str());
}


TEST_F(AliasTest, GenericAliasesRepeatedAboveARecursiveOneInBoundedTime)
{
  std::string src = generic_alias_chain(40,
    "type X#[W] is (X@[W] & (X@[W] | E[W] ref))\n",
    "type X0[W] is (C[W] ref | E[W] ref | E[X0[W]] ref)\n");
  TEST_COMPILE(src.c_str());
}


TEST_F(AliasTest, GenericAliasesThatMeetAgainInDeclarationsInBoundedTime)
{
  // Two aliases of each level name the same one of the level before.
  std::string src = generic_alias_chain(30,
    "type Y#[W] is (X@[W] | E[W] ref)\n"
    "type Z#[W] is (X@[W] | C[W] ref)\n"
    "type X#[W] is (Y#[W] & (Z#[W] | E[W] ref))\n");
  TEST_COMPILE(src.c_str());
}


TEST_F(AliasTest, AliasAsArgumentOfARenamingAliasIsNotALoop)
{
  // With `A[X]` as the type argument of A, the renaming alias Id stands for
  // another A inside the first one. The two guards are for the same type.
  const char* aliases =
    "class C[Q]\n"
    "class D[Q]\n"
    "class E[Q]\n"
    "type Id[T] is T\n"
    "type L[W] is (Id[W] | C[W] ref)\n"
    "type A[T] is (L[T] | D[T] ref)\n"
    "type B[T] is (A[T] | E[T] ref)\n"
    "trait S1\n"
    "  fun g[X: Any #any, Z: Any #any](): U8 => 0\n";

  const char* guards[][2] =
  {
    {"A[A[Z]]", "(A[Z] | C[A[Z]] ref | D[A[Z]] ref)"},
    {"A[B[Z]]", "(B[Z] | C[B[Z]] ref | D[B[Z]] ref)"}
  };

  for(auto& guard : guards)
  {
    SCOPED_TRACE(guard[0]);
    std::string src = std::string(aliases) +
      "  fun g[X: Any #any, Z: Any #any](): U8 iftype X <: " + guard[0] +
      " => 1\n"
      "trait S2\n"
      "  fun g[X: Any #any, Z: Any #any](): U8\n"
      "  fun g[X: Any #any, Z: Any #any](): U8 iftype X <: " + guard[1] + "\n"
      "trait K is (S1 & S2)\n";
    TEST_COMPILE(src.c_str());
    TearDown();
    SetUp();
  }
}


TEST_F(AliasTest, AliasInGuardIsWhatItNames)
{
  // P and DD lead to each other through a type argument of F.
  static const struct { const char* guards[2]; bool same; } cases[] =
  {
    {{"S[Z]", "(P[Z] | DD[Z, Z])"}, true},
    {{"Array[V[O, Z]]", "Array[O->Z]"}, true},
    {{"Array[VN[O, Z]]", "Array[(O->C[Z] ref | None)]"}, true},
    {{"S[Z]", "(P[Z] | DD[U8, Z])"}, false},
    {{"Array[V[O, Z]]", "Array[O->C[Z] ref]"}, false}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string method =
        "  fun g[X: Any #any, O: C[U8] #read, Z: Any #any](): U8";
      std::string src =
        "class C[Q: Any #any]\n"
        "class E[Q: Any #any]\n"
        "type F[Q: Any #any] is (C[Q] ref | E[C[Q]] ref)\n"
        "type P[X: Any #any] is (F[DD[U8, X]] | E[X] ref)\n"
        "type DD[X: Any #any, Y: Any #any] is (F[P[X]] | C[Y] ref)\n"
        "type S[W: Any #any] is (P[W] | DD[W, W])\n"
        "type V[O: Any #read, X: Any #any] is O->X\n"
        "type VN[O: Any #read, X: Any #any] is (V[O, C[X] ref] | None)\n"
        "trait S1\n" + method + "\n" +
        method + " iftype X <: " + c.guards[order] + "\n"
        "trait S2\n" + method + "\n" +
        method + " iftype X <: " + c.guards[1 - order] + "\n"
        "trait K is (S1 & S2)\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.same)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errs[] = {
          "provided types have different iftype specializations", NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      }
    }
  }
}


TEST_F(AliasTest, GuardsWithNestedAliasesInBoundedTime)
{
  // Each level names the one below it in a union and in a type argument. The
  // guards name interfaces. The first one doesn't cover the second one, because
  // only the second one has Z.
  static const struct { const char* base; const char* constraint; } cases[] =
  {
    {"X", "Any #any"},
    {"O->X", "Any #any"},
    {"X", "Anything #any"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class K\n"
      "class Z\n"
      "type Anything is Any\n"
      "interface B[X: Any #any]\n"
      "  fun f(): this->X! ? => error\n"
      "interface D[X: Any #any]\n"
      "  fun g(): this->X! ? => error\n";

    for(std::string name : {"P", "W"})
    {
      std::string params = "[O: Any #read, X: Any #any] is ";
      src += "type " + name + "0" + params + "B[" + c.base + "] ref\n";

      for(int i = 1; i <= 16; i++)
      {
        std::string below = name + std::to_string(i - 1) + "[O, X]";
        src += "type " + name + std::to_string(i) + params + "(" + below +
          " | D[" + below + "] ref)\n";
      }
    }

    std::string method = std::string("  fun g[X: ") + c.constraint +
      ", T: K #read](x: X): U8";
    src += "class Q\n" +
      method + " => 0\n" +
      method + " iftype X <: P16[T, K ref] => 1\n" +
      method + " iftype X <: (W16[T, K ref] | Z) => 2\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(AliasTest, AliasInItsOwnTypeArgumentIsNotALoop)
{
  // Nothing is a D and also a C or a T1. The C or T1 comes from an Or inside
  // the type argument of another Or.
  const char* src =
    "trait T1\n"
    "class C\n"
    "class D\n"
    "type Or[P] is (P | T1 val)\n"
    "trait Tr[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: T1 val => 1\n"
    "class X\n"
    "  fun f(x: Tr[Or[(Or[C val] & D val)]] tag) => None\n";

  const char* errs[] = {
    "can't be a member of an intersection type",
    "unsatisfiable or mixed-capability intersection", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AliasTest, AliasDirectlyInItsOwnTypeArgumentIsNotALoop)
{
  // Nothing is an X, and Or[Or[X]] has the X as a member, as Or[X] does.
  const char* src =
    "trait T1\n"
    "type Or[P] is (P | T1 val)\n"
    "trait Tr[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: T1 val => 1\n"
    "class Y[X: (U8 val & String val)]\n"
    "  fun f(x: Tr[Or[Or[X]]] tag) => None\n";

  TEST_ERRORS_1(src, "unsatisfiable or mixed-capability intersection");
}

TEST_F(AliasTest, AliasesRepeatedInTypeArgumentInBoundedTime)
{
  // Traits can be members of an intersection, so there's no error that
  // ends the compilation before the checks of a type argument.
  std::string src = isect_fan_out(40, "(T1 val & T2 val)", "(T2 val & T1 val)",
    "class X[A: Any val]\n"
    "class Y\n"
    "  fun f(x: X[A40]) => None\n");

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(AliasTest, AdmitsOnlyConcreteOnRepeatedAliasesInBoundedTime)
{
  std::string src = isect_fan_out(40, "(T1 val & T2 val)", "(T2 val & T1 val)",
    "class C\n"
    "interface Test\n"
    "  fun z(traits: A40, concrete: (A40 & C val))");

  DO(test_compile(src.c_str(), "flatten"));
  ASSERT_FALSE(admits_only_concrete(type_of("traits"), &opt));
  ASSERT_TRUE(admits_only_concrete(type_of("concrete"), &opt));
}

// The type parameters P0 to P<links>. `end` is the constraint of the last one,
// and can have more type parameters after it. The constraint of each Pi before
// the last is P(i + 1) and P(i + step), joined by `op`. The last one takes the
// place of any that are past it.
static std::string typeparam_chain(int links, int step, const char* op,
  const char* end)
{
  std::string last = "P" + std::to_string(links);
  std::string params;

  for(int i = 0; i < links; i++)
  {
    params += "P" + std::to_string(i) + ": (P" + std::to_string(i + 1) + op +
      "P" + std::to_string(std::min(i + step, links)) + "), ";
  }

  return params + last + ": " + end;
}

TEST_F(AliasTest, AdmitsOnlyConcreteOnRepeatedTypeParamsInBoundedTime)
{
  // `Q` and the end of the chain name each other, so the search can't get past
  // them.
  const char* cycle = "Q, Q: P60";

  struct
  {
    std::string params;
    bool concrete;
  } cases[] = {
    {typeparam_chain(60, 1, " & ", cycle), false},
    {typeparam_chain(60, 1, " | ", cycle), false},
    {typeparam_chain(60, 2, " & ", cycle), false},
    {typeparam_chain(60, 2, " | ", cycle), false},
    {typeparam_chain(60, 1, " & ", "T1 val"), false},
    {typeparam_chain(60, 1, " | ", "C val"), true},
    {typeparam_chain(60, 2, " | ", "C val"), true}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.params);
    std::string src = "trait T1\nclass C\ninterface Test\n  fun z[" + c.params +
      "](first: P0)\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "flatten"));
    ASSERT_EQ(c.concrete, admits_only_concrete(type_of("first"), &opt));
  }
}

TEST_F(AliasTest, AdmitsOnlyConcreteOnNestedCyclesInBoundedTime)
{
  // Each type parameter leads back to itself and to `P0`. A later pass rejects
  // these constraints, because a type parameter is directly in its own.
  for(int step = 1; step <= 2; step++)
  {
    SCOPED_TRACE(step);
    std::string params;

    for(int i = 0; i < 60; i++)
    {
      std::string p = "P" + std::to_string(i);
      params += p + ": (P" + std::to_string(i + 1) + " & P" +
        std::to_string(std::min(i + step, 60)) + " & " + p + "), ";
    }

    std::string src = "trait T1\ninterface Test\n  fun z[" + params +
      "P60: (P0 & T1 ref)](first: P0)\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "name"));
    ASSERT_FALSE(admits_only_concrete(type_of("first"), &opt));
  }
}

TEST_F(AliasTest, AdmitsOnlyConcreteOnRepeatedUnionAliasesInBoundedTime)
{
  std::string src = "class C\ntype A0[X] is (X | X)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string below = "A" + std::to_string(i - 1) + "[X]";
    src += "type A" + std::to_string(i) + "[X] is (" + below + " | " + below +
      ")\n";
  }

  src += "interface Test\n  fun z(first: A40[C val])\n";

  DO(test_compile(src.c_str(), "flatten"));
  ASSERT_TRUE(admits_only_concrete(type_of("first"), &opt));
}

TEST_F(AliasTest, ChainOfRepeatedTypeParamsInLambdaTypeInBoundedTime)
{
  std::string chains[] = {
    typeparam_chain(60, 1, " & ", "Q, Q: P60"),
    typeparam_chain(60, 1, " | ", "Q, Q: P60"),
    typeparam_chain(60, 1, " | ", "C ref")
  };

  for(auto& chain : chains)
  {
    SCOPED_TRACE(chain);
    std::string src = "class C\nprimitive P\n  fun f[" + chain +
      "](x: {(): P0} val) => None\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(AliasTest, ChainOfRepeatedTypeParamsInIftypeInBoundedTime)
{
  // Inside the iftype, the constraint of `A` has the `P0` outside in it, and
  // the chain from there ends at the `A` outside. Both are `A`, so a search
  // that takes them for the same type parameter finds a cycle there.
  struct
  {
    std::string chain;
    const char* arg;
  } cases[] = {
    {typeparam_chain(60, 1, " & ", "(A & Any #any)"), "A"},
    {typeparam_chain(60, 2, " & ", "(A & Any #any)"), "A"},
    {typeparam_chain(60, 1, " | ", "(A | None)"), "P0"}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.chain);
    std::string arg = c.arg;
    std::string src =
      "interface I[X: Any #any]\n"
      "  fun m[Y: X](y: Y) => None\n"
      "class CI[X: Any #any]\n"
      "  fun m[Y: X](y: Y) => None\n"
      "primitive P\n"
      "  fun f[A: Any #any, " + c.chain + "]() =>\n"
      "    iftype A <: P0 then\n"
      "      let g: I[" + arg + "] = CI[" + arg + "]\n"
      "    end\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(AliasTest, ChainOfNarrowedTypeParamsInBoundedTime)
{
  // Inside the iftype, the constraint of each `Ei` from `E2` on has the two
  // before it, and the `Ei` outside through `Oi`. `E0` leads to the last one
  // outside through the `G` outside.
  const int links = 60;
  std::string params, subs, supers;

  for(int i = 0; i <= links; i++)
  {
    std::string n = std::to_string(i);
    params += "E" + n + ": Any #any, ";
    subs = "E" + n + ((i == 0) ? "" : ", ") + subs;
    std::string super = "G";

    if(i == 1)
      super = "(E0 & O1)";
    else if(i > 1)
      super = "(E" + std::to_string(i - 1) + " & E" + std::to_string(i - 2) +
        " & O" + n + ")";

    supers = super + ((i == 0) ? "" : ", ") + supers;
  }

  for(int i = 1; i <= links; i++)
  {
    std::string n = std::to_string(i);
    params += "O" + n + ": (E" + n + " & Any #any), ";
  }

  std::string last = "E" + std::to_string(links);
  std::string src =
    "interface I[X: Any #any]\n"
    "  fun m[Y: X](y: Y) => None\n"
    "class CI[X: Any #any]\n"
    "  fun m[Y: X](y: Y) => None\n"
    "primitive P\n"
    "  fun f[" + params + "G: (" + last + " & Any #any)]() =>\n"
    "    iftype (" + subs + ") <: (" + supers + ") then\n"
    "      let g: I[" + last + "] = CI[" + last + "]\n"
    "    end\n";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(AliasTest, AdmitsOnlyConcreteAfterCycle)
{
  // `U` guarantees a concrete type, and `K` doesn't. Each type parameter in
  // `names` leads to `U`, but some also lead back to themselves before that. A
  // false answer found inside such a cycle can be wrong outside it.
  //
  // A later pass rejects these constraints, because a type parameter is
  // directly in its own constraint.
  struct
  {
    const char* params;
    const char* names;
  } cases[] = {
    {"R: (Z & U), Z: R", "RZ"},
    {"R: (Z & U), Z: (R & K)", "RZ"},
    {"R: (Z & U), Z: (R | R)", "RZ"},
    {"R: (Z & U), Z: Id[R]", "RZ"},
    {"R: (Id[Z] & U), Z: R", "RZ"},
    {"R: (Z & U), Z: (Y & K), Y: (R & Z)", "RZY"},
    {"R: (Z & U), Z: (Y & K), Y: (Z & R)", "RZY"},
    {"R: (S & U), Z: (S & K), S: (Z & R)", "RZS"},
    {"A: (R & B), B: (A & U), R: ((B | K) & A)", "ABR"},
    {"A: B, B: D, D: (F & E), E: (D & A & U), F: ((E | K) & A)", "ABDEF"},
    {"A: (B & H), B: ((E | K) & A), D: ((H | K) & B), E: (A & U), "
      "H: (G & U), G: B", "ABDEHG"}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.params);
    std::string args;

    // `(P | K)` is false for every P, so the search goes through P first.
    for(const char* v = c.names; *v != '\0'; v++)
    {
      for(const char* n = c.names; *n != '\0'; n++)
      {
        args += std::string(args.empty() ? "" : ", ") + "x" + *v + *n + ": ((" +
          *v + " | K) & " + *n + ")";
      }
    }

    std::string src = "trait T1\nclass C\ntype Id[X] is X\ninterface Test\n"
      "  fun z[W: C ref, U: (W | W), K: T1 ref, " + std::string(c.params) +
      "](" + args + ")\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "name"));

    for(const char* v = c.names; *v != '\0'; v++)
    {
      for(const char* n = c.names; *n != '\0'; n++)
      {
        std::string arg = std::string("x") + *v + *n;
        ASSERT_TRUE(admits_only_concrete(type_of(arg.c_str()), &opt)) << arg;
      }
    }
  }
}

TEST_F(AliasTest, AdmitsOnlyConcreteInManyRounds)
{
  // Each round of the search finds one more `Pi` that guarantees a concrete
  // type, because it always gets to `Pi` before the one that makes it true. A
  // later pass rejects these constraints, because a type parameter is directly
  // in its own constraint.
  const int links = 60;
  std::string last = "P" + std::to_string(links);
  std::string params, args;

  for(int i = 0; i <= links; i++)
  {
    std::string p = "P" + std::to_string(i);
    std::string before = (i == 0) ? "U" : "P" + std::to_string(i - 1);
    std::string after = (i == links) ? "" : "P" + std::to_string(i + 1) + " & ";
    params += ", " + p + ": (" + after + before + ")";
    args += "(" + p + " | K) & ";
  }

  std::string src = "trait T1\nclass C\ninterface Test\n"
    "  fun z[W: C ref, U: (W | W), K: T1 ref" + params + "](first: (" + args +
    last + "), second: (" + args + "K))\n";

  DO(test_compile(src.c_str(), "name"));
  ASSERT_TRUE(admits_only_concrete(type_of("first"), &opt));
  ASSERT_FALSE(admits_only_concrete(type_of("second"), &opt));
}

TEST_F(AliasTest, TypeParamConstructableAgreesAfterCycle)
{
  // In the first list, the search of `gives` gets to `Z` inside `R` first, and
  // only a second round finds that `Z` guarantees a concrete type. A later pass
  // rejects both lists, because a type parameter is directly in its own
  // constraint.
  struct
  {
    const char* params;
    bool agrees;
  } cases[] = {
    {"R: (Z & U), Z: R", true},
    {"R: (Z & K), Z: R", false}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.params);
    std::string src = "trait T1\nclass C\ninterface Test\n"
      "  fun z[W: C ref, U: (W | W), K: T1 ref, " + std::string(c.params) +
      ", N: (C ref | C ref), G: ((R | K) & Z)](needs: N, gives: G)\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "name"));

    ast_t* needs = (ast_t*)ast_data(type_of("needs"));
    ast_t* gives = (ast_t*)ast_data(type_of("gives"));
    ASSERT_EQ(c.agrees, typeparam_constructable_agrees(needs, gives,
      ast_childidx(gives, 1), ast_parent(gives), &opt));
  }
}

TEST_F(AliasTest, TypeArgumentConcreteThroughOuterConstraintOfNarrowed)
{
  // In the inner iftype, `Y` fits `X`, which fits `P`. The outer iftype makes
  // `P` fit the `Y` outside, which fits `R`, which fits `U`. That isn't a
  // cycle, even though it goes through `Y` twice. So `Y` is always one concrete
  // type there, and `T` can take it. `H` makes `R` lead back to `Y`.
  const char* src =
    "class C\n"
    "primitive Q\n"
    "  fun g[T: (C ref | C ref)]() => None\n"
    "  fun f[W: C ref, U: (W | W), Y: Any #any, R: Any #any, P: Any #any,\n"
    "    X: Any #any, H: (Y & Any #any)]() =>\n"
    "    iftype (Y, P, R) <: (R, Y, (H & U)) then\n"
    "      iftype (Y, X) <: (X, P) then\n"
    "        g[Y]()\n"
    "      end\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AdmitsOnlyConcreteMatchesRepeatedEvaluation)
{
  // Each constraint is an intersection of type parameters, and maybe of `U`,
  // which guarantees a concrete type. Any of the members is enough. A member
  // can be in a union with itself, which changes nothing, or with `K`, which
  // makes it false but still has to be searched.
  //
  // A later pass rejects most of these constraints, because a type parameter is
  // directly in its own constraint.
  std::mt19937 random(1);
  const int count = 8;
  const int lists = 200;
  int concrete_checks = 0;

  for(int list = 0; list < lists; list++)
  {
    std::vector<std::vector<int>> members(count);
    std::string params;

    for(int i = 0; i < count; i++)
    {
      std::string constraint;
      int size = 3 + (random() % 2);

      for(int j = 0; j < size; j++)
      {
        int member = random() % count;
        std::string name = "P" + std::to_string(member);

        // A plain `U` ends the search of the intersection, so it can only be
        // the last member.
        if((j == (size - 1)) && ((random() % 4) == 0))
        {
          member = count;
          name = "U";
        }

        int form = random() % 8;

        if(form == 0)
          name = "(" + name + " | " + name + ")";
        else if(form < 5)
          name = "(" + name + " | K)";

        if((form == 0) || (form >= 5))
          members[i].push_back(member);

        constraint += ((j == 0) ? "" : " & ") + name;
      }

      params += ", P" + std::to_string(i) + ": (" + constraint + ")";
    }

    std::vector<bool> concrete(count + 1, false);
    concrete[count] = true;

    // Each pass over the constraints makes at least one more type parameter
    // true or changes nothing, so `count` passes are enough.
    for(int pass = 0; pass < count; pass++)
    {
      for(int i = 0; i < count; i++)
      {
        for(int member : members[i])
          concrete[i] = concrete[i] || concrete[member];
      }
    }

    // The unions with `K` make the search go through other type parameters
    // first.
    std::string args;

    for(int i = 0; i < count; i++)
    {
      std::string n = std::to_string(i);
      std::string a = std::to_string(random() % count);
      std::string b = std::to_string(random() % count);
      args += ((i == 0) ? "x" : ", x") + n + ": ((P" + a + " | K) & (P" + b +
        " | K) & P" + n + ")";
    }

    std::string src = "trait T1\nclass C\ninterface Test\n"
      "  fun z[W: C ref, U: (W | W), K: T1 ref" + params + "](" + args + ")\n";
    SCOPED_TRACE(src);

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "name"));

    for(int i = 0; i < count; i++)
    {
      std::string arg = "x" + std::to_string(i);
      ASSERT_EQ(concrete[i], admits_only_concrete(type_of(arg.c_str()), &opt))
        << arg;
      concrete_checks += concrete[i] ? 1 : 0;
    }
  }

  // Make sure that the constraints give both answers often.
  ASSERT_GT(concrete_checks, (lists * count) / 5);
  ASSERT_LT(concrete_checks, (lists * count * 4) / 5);
}

TEST_F(AliasTest, AliasesOfUnconstrainedTypeParamInConstraintInBoundedTime)
{
  // A type parameter without a constraint has itself as its constraint. This
  // also checks whether B has a constructor to call.
  std::string src = "trait T1\ntrait T2\n"
    "type A0[Z] is (Z | T1 val)\n"
    "type B0[Z] is (Z | T2 val)\n";

  for(int i = 1; i <= 30; i++)
  {
    std::string n = std::to_string(i);
    std::string a = "A" + std::to_string(i - 1) + "[Z]";
    std::string b = "B" + std::to_string(i - 1) + "[Z]";
    src += "type A" + n + "[Z] is (" + a + " & " + b + ")\n";
    src += "type B" + n + "[Z] is (" + b + " & " + a + ")\n";
  }

  src += "primitive P\n"
    "  fun g[Q, B: A30[Q]]() => None\n"
    "  fun f[Q]() => g[Q, (Q | (T1 val & T2 val))]()\n";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(AliasTest, RecursiveAliasWithOtherTypeArgumentsIsChecked)
{
  // Or[T1 val] has an Or[C val] in it. Nothing is a C and an I1, because C has
  // no method a.
  const char* src =
    "interface I1\n"
    "  fun a(): U8\n"
    "class C\n"
    "class K[A]\n"
    "type Or[P: Any val] is (U8 val | (P & I1 val) | K[Or[C val]] val)\n"
    "trait T1\n"
    "trait Tr[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: T1 val => 1\n"
    "class X\n"
    "  fun f(x: Tr[Or[T1 val]] tag) => None\n";

  const char* errs[] = {
    "can't be a member of an intersection type",
    "unsatisfiable or mixed-capability intersection", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AliasTest, RepeatedAliasOfTraitsIsNotConcrete)
{
  std::string src = isect_fan_out(2, "(T1 val & Mk val)", "(Mk val & T1 val)",
    "trait Mk\n"
    "  new val create()\n"
    "class X[A: Mk val]\n"
    "class Y\n"
    "  fun f(x: X[A2]) => None\n");

  TEST_ERRORS_1(src.c_str(),
    "a constructable constraint can only be fulfilled by a concrete type "
    "argument");
}

TEST_F(AliasTest, UndecidedMemberOfRepeatedAliasMakesGuardUndecided)
{
  // Whether a Flip is a FlipI depends on itself, so that comparison is
  // undecided. Nothing is a D and also a Q or an E, so only the second (Q | E)
  // makes the guard undecided. Q is compared with FlipI for both.
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "interface Empty\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
    "class D\n"
    "class E\n"
    "type Q is Flip\n"
    "trait Tr\n"
    "  fun g[A: FlipI](): U8 => 0\n"
    "  fun g[A: FlipI](): U8\n"
    "    iftype A <: (((Q | E) & D) | ((Q | E) & Empty))\n"
    "  => 1\n"
    "class X is Tr\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'g'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AliasTest, RepeatedAliasInConstraintHasCapabilities)
{
  // Every type in the constraint is a val, so an intersection of two refs has
  // the wrong capability.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "trait T4\n"
    "type K0 is (T1 val | T2 val)\n"
    "trait Tr[A: ((K0 & T3 val) | (K0 & T4 val))]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: T1 val => 1\n"
    "class X\n"
    "  fun f(x: Tr[(T1 ref & T2 ref)] tag) => None\n";

  TEST_ERRORS_1(src, "unsatisfiable or mixed-capability intersection");
}

TEST_F(AliasTest, AliasInClassAndBesideItIsCheckedAgainstConstraint)
{
  // The constraint applies to the Al beside the B, not to the one inside it.
  // The members of Al are refs, and the constraint has only vals.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class B[Q]\n"
    "type Al is (T1 ref & T2 ref)\n"
    "trait Tr[A: (T1 val | T2 val | B[Al] val)]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: T1 val => 1\n"
    "class X\n"
    "  fun f(x: Tr[(B[Al] val | Al)] tag) => None\n";

  TEST_ERRORS_1(src, "unsatisfiable or mixed-capability intersection");
}

TEST_F(AliasTest, AliasInBoundAndInGuardAreCheckedSeparately)
{
  // A class isn't checked against the bound of a type parameter, so comparing
  // K with the Ib in the bound of B finds nothing. Comparing K with the Ib in
  // the guard finds that no type fits all three clauses, so the
  // specialization in X doesn't shadow the one in Tr.
  const char* src =
    "interface I1\n"
    "  fun tag a(): U8\n"
    "interface I2\n"
    "  fun tag b(): U8\n"
    "interface I3\n"
    "  fun tag c(): U8\n"
    "interface I4\n"
    "  fun tag d(): U8\n"
    "class K\n"
    "type Ib is (I1 tag & I2 tag)\n"
    "trait Tr\n"
    "  fun g[B: (Ib | I3 tag), A: Any iso](): U8 => 0\n"
    "  fun g[B: (Ib | I3 tag), A: Any iso](): U8\n"
    "    iftype A! <: B and A! <: K tag and A! <: (Ib | I4 tag)\n"
    "  => 1\n"
    "class X is Tr\n"
    "  fun g[B: (Ib | I3 tag), A: Any iso](): U8 iftype A <: Any iso => 2\n";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, RepeatedMemberIsUnsatisfiableWithItself)
{
  // No type fits P, so nothing is a Foo[P]. Comparing the Foo[P] of the
  // constraint with the one of the guard finds that.
  const char* src =
    "class C1\n"
    "class C2\n"
    "class Foo[E]\n"
    "interface I1\n"
    "  fun a(): U8\n"
    "trait Tr\n"
    "  fun f[P: (C1 val & C2 val), A: Foo[P] val](x: A): U8 => 0\n"
    "  fun f[P: (C1 val & C2 val), A: Foo[P] val](x: A): U8\n"
    "    iftype A <: (Foo[P] val & I1 val)\n"
    "  => 1\n"
    "class X is Tr\n";

  DO(test_compile(src, "expr"));
}

TEST_F(AliasTest, AliasOfUnionOfTuplesDeclaredBeforeTheUnion)
{
  // Both members are the same tuple as a value, so `_2` is an element of it.
  const char* before =
    "class C\n"
    "primitive P\n"
    "  fun second(z: Z): U8 => z._2\n"
    "type Z is A\n"
    "type A is ((C ref, U8) | (C box, U8))\n";
  const char* after =
    "class C\n"
    "type A is ((C ref, U8) | (C box, U8))\n"
    "type Z is A\n"
    "primitive P\n"
    "  fun second(z: Z): U8 => z._2\n";

  TEST_COMPILE(before);

  TearDown();
  SetUp();
  TEST_COMPILE(after);
}


// A `(C iso^ | C val)` can hold a value, because it's a `C val`. That's the
// same if an alias stands for it.
TEST_F(AliasTest, AliasWithEphemeralMemberHoldsAValue)
{
  const char* src =
    "class C\n"
    "  fun u(): U8 => 1\n"
    "type V is (C iso^ | C val)\n"
    "type M is (C trn^ | C box)\n"
    "type R is (C iso^ | C ref)\n"

    "interface I\n"
    "  fun f(x: V): U8\n"

    "class K is I\n"
    "  let a: V\n"
    "  var b: M\n"
    "  new create(a': V, b': M) => a = a'; b = b'\n"
    "  fun f(x: V): U8 => x.u() + a.u() + b.u()\n"
    "  fun ref set(x: M) => b = x\n"
    "  fun with_default(x: V = recover val C end): U8 => x.u()\n"

    "primitive P\n"
    "  fun structural(k: K): I => k\n"
    "  fun generic[A: Any val](x: (A | V)) => None\n"
    "  fun cast(x: (R | None)): C ref ? => x as R\n"
    "  fun locals(v: V): V =>\n"
    "    let x: V = v\n"
    "    let g = {(y: V): U8 => y.u()}\n"
    "    g(x)\n"
    "    x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k = K(recover val C end, C)\n"
    "    k.f(recover val C end)\n"
    "    k.set(C)\n"
    "    P.generic[U8](U8(1))";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, AliasWithEphemeralMemberInFFIDeclaration)
{
  const char* src =
    "use @alias_test_ffi[None](x: V)\n"

    "class C\n"
    "type V is (C iso^ | C val)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @alias_test_ffi(recover C end)";

  TEST_VERIFY(src);
}


// A value of `(C ref | C tag)` is a `C tag`, so it can leave an iso receiver.
TEST_F(AliasTest, AliasWithTagMemberLeavesIsoReceiver)
{
  const char* src =
    "class C\n"
    "type R is (C ref | C tag)\n"

    "class K\n"
    "  fun ref get(): R => C\n"
    "  fun ref opt(): (R | None) => C\n"
    "  fun ref pair(): (R, U8) => (C, 1)\n"
    "  fun ref take(x: R) => None\n"
    "  fun ref id[A: Any tag](a: A): (A | R) => a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: K iso = recover K end\n"
    "    let a: C tag = k.get()\n"
    "    let b: (C tag | None) = k.opt()\n"
    "    let c: (C tag, U8) = k.pair()\n"
    "    let d: C tag = C\n"
    "    k.take(d)\n"
    "    k.id[C tag](d)";

  TEST_VERIFY(src);
}


// Here the value can be a `C ref`.
TEST_F(AliasTest, AliasWithBoxMemberStaysInIsoReceiver)
{
  const char* src =
    "class C\n"
    "type R is (C ref | C box)\n"

    "class K\n"
    "  fun ref get(): R => C\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: K iso = recover K end\n"
    "    let a: C box = k.get()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}


TEST_F(AliasTest, AliasesWithEphemeralMembersInEitherOrder)
{
  // The methods of K and I take a V. The order of the two aliases makes no
  // difference.
  const char* v = "type V is (C iso^ | C val)\n";
  const char* u = "type U is (K iso^ | I val)\n";

  for(const std::string& aliases : {std::string(v) + u, std::string(u) + v})
  {
    std::string src = aliases +
      "class C\n"
      "interface I\n"
      "  fun f(x: V): U8\n"
      "class K\n"
      "  fun f(x: V): U8 => 1\n"

      "primitive P\n"
      "  fun g(u: U): U8 => u.f(recover val C end)\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.g(recover K end)";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(AliasTest, AliasWithEphemeralMemberInRecover)
{
  const char* src =
    "class C\n"
    "type T is (C trn^ | C val)\n"

    "primitive P\n"
    "  fun param(x: T): C val => recover val x end\n"
    "  fun local(x: T): C val => let y: T = x; recover val y end\n"
    "  fun capture(x: C val): C val =>\n"
    "    match x | let y: T => recover val y end end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, AliasWithEphemeralMemberInLambdaCapture)
{
  const char* src =
    "class C\n"
    "type T is (C trn^ | C val)\n"

    "primitive P\n"
    "  fun f(x: T): {(): Any tag} val => {()(x): Any tag => x} val\n"
    "  fun g(x: T): Any val => object val fun h(): Any tag => x end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, AliasWithTagMemberFromCallInRecover)
{
  // Only a tag comes out of the call on `q`, which is from outside the recover.
  const char* src =
    "class C\n"
    "type R is (C ref | C tag)\n"

    "class Q\n"
    "  fun ref get(): R => C\n"
    "class P\n"
    "  fun f(q: Q): U8 => recover val let w = q.get(); U8(1) end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, AliasWithEphemeralMemberInFieldCapture)
{
  const char* src =
    "class C\n"
    "type T is (C trn^ | C val)\n"

    "class K\n"
    "  let a: T\n"
    "  new create(x: T) => a = x\n"
    "  fun ref f(): {(): C val} val => {(): C val => a} val\n"
    "  fun g(): {(): Any tag} val => {(): Any tag => a} val\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, AliasOfUnionInFieldCaptureInFinal)
{
  const char* src =
    "type N is (None val | None box)\n"

    "class K\n"
    "  let a: N = None\n"
    "  fun _final() =>\n"
    "    let direct = a\n"
    "    let captured = {(): Any tag => a}\n"

    "actor Main\n"
    "  new create(env: Env) => K";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, AliasOfSendableUnionInObjectLiteral)
{
  const char* src =
    "class C\n"
    "type R is (C ref | C tag)\n"

    "primitive P\n"
    "  fun f(y: R): Any val => {()(x: R = y): Any tag => x} val\n"
    "  fun g(y: R): Any tag =>\n"
    "    object val let x: R = y fun h(): Any tag => x end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_VERIFY(src);
}


TEST_F(AliasTest, BehaviourParameterWithARedundantMember)
{
  // A value of one of the first three types is a C tag, so it can be sent. An
  // I box can't, and a C ref isn't a D tag.
  static const struct { const char* type; bool ok; } cases[] =
  {
    {"(C ref | C tag)", true},
    {"R", true},
    {"Id[(C ref | C tag)]", true},
    {"(C ref | I box)", false},
    {"(C ref | D tag)", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class C\n"
      "  fun a(): U8 => 1\n"
      "class D\n"
      "interface I\n"
      "  fun a(): U8\n"
      "type R is (C ref | C tag)\n"
      "type Id[A] is A\n"

      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  be f(x: ") + c.type + ") => None";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(),
        "this parameter must be sendable (iso, val or tag)");
    }
  }
}


// The compiler comes to T early, because an object literal provides it. That
// doesn't repeat the error for the parameter, or hide the one in h.
TEST_F(AliasTest, ParameterOfATraitThatObjectLiteralsProvide)
{
  std::string trait = "trait T\n  be b(x: C ref) => None\n";
  std::string user =
    "primitive P\n"
    "  fun f(): Any tag => object is T let d: U8 = 1 end\n"
    "  fun g(): Any tag => object is T let d: U8 = 1 end\n"
    "  fun h(): U8 => \"s\"\n";
  const char* errs[] = {"this parameter must be sendable",
    "function body isn't the result type", NULL};

  for(const std::string& src : {trait + user, user + trait})
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(("class C\n" + src).c_str(), "expr", errs));
  }
}


// Each parameter with a valid type is checked, whatever is wrong with the other
// ones. In an object literal, an invalid parameter type doesn't hide an error in
// another method.
TEST_F(AliasTest, ParametersNextToAnInvalidType)
{
  const char* errs[] = {"this parameter must be sendable",
    "type argument is outside its constraint", NULL};
  DO(test_expected_errors(
    "class C\n"
    "class G[A: U8 val]\n"
    "actor X\n"
    "  be b(x: C ref, y: G[U16] tag) => None\n", "expr", errs));

  TearDown();
  SetUp();

  const char* literal_errs[] = {"type argument is outside its constraint",
    "function body isn't the result type", NULL};
  DO(test_expected_errors(
    "class C\n"
    "class G[A: Any val]\n"
    "primitive P\n"
    "  fun f(): Any tag =>\n"
    "    object\n"
    "      fun a(x: G[C ref]) => None\n"
    "      fun b(): U8 => \"s\"\n"
    "    end\n", "expr", literal_errs));
}


// A parameter has to be sendable where another actor can call the method, and
// in a constructor of an iso, a trn or a val. Each one is reported once.
TEST_F(AliasTest, ParametersThatHaveToBeSendable)
{
  static const struct { const char* method; bool sendable; } cases[] =
  {
    {"actor A\n  new create(x: @) => None\n", true},
    {"actor A\n  be b(x: @) => None\n", true},
    {"class K\n  new iso create(x: @) => None\n", true},
    {"class K\n  new trn create(x: @) => None\n", true},
    {"class K\n  new val create(x: @) => None\n", true},
    {"struct K\n  new val create(x: @) => None\n", true},
    {"class K\n  new ref create(x: @) => None\n", false},
    {"class K\n  fun f(x: @) => None\n", false},
    {"interface I\n  be b(x: @)\n", true},

    // B gets the behaviour from T.
    {"trait T\n  be b(x: @) => None\nactor B is T\n", true},
    {"primitive P\n  fun f(): Any tag =>\n"
      "    object\n      be b(x: @) => None\n    end\n", true},
    {"primitive P\n  fun f(a: Any tag =\n"
      "    object\n      be b(x: @) => None\n    end) => None\n", true}
  };

  for(const auto& c : cases)
  {
    for(const char* type : {"(C ref | C tag)", "(C ref | C box)"})
    {
      std::string src = std::string("class C\n") + c.method;
      src.replace(src.find('@'), 1, type);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(!c.sendable || (strstr(type, "tag") != NULL))
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(),
          "this parameter must be sendable (iso, val or tag)");
      }
    }
  }
}


TEST_F(AliasTest, UnionInViewpointWithNonSendableMember)
{
  // The viewpoint is on a tuple with two elements that aren't sendable.
  const char* interfaces =
    "interface I\n"
    "  fun a(): U8\n"
    "interface J\n"
    "  fun a(): U8\n"
    "class C\n"

    "class K\n"
    "  fun f[A: Con iso](x: A^->(box->(J ref | I tag), C ref)): None => None\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_VERIFY(interfaces);

  const char* consumed =
    "class C\n"
    "class D\n"

    "class K\n"
    "  fun f[A: C iso](x: A^->(box->(D ref | D tag), C ref)): U8 =>\n"
    "    let y = consume x\n"
    "    0\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TearDown();
  SetUp();
  TEST_VERIFY(consumed);
}


typedef enum
{
  // ((P, T1) | (P, T1, T1))
  TWO_TUPLES,

  // ((P | None), (P | None))
  OPTIONAL_TWICE,

  // (((P | None), T1) | ((P | None), T1, T1))
  OPTIONAL_IN_TWO_TUPLES,

  // (P | (P, T1))
  MEMBER_AND_IN_TUPLE
} tuple_shape_t;

// Aliases P0 to P<levels>. Each uses the one below in the way of `shape`, so
// the expansion of the last one has 2^levels copies of the type of P0.
static std::string aliases_through_tuples(int levels, const char* base,
  const char* typeparams = "", const char* typeargs = "",
  tuple_shape_t shape = TWO_TUPLES)
{
  std::string src = "trait val T1\ntype P0" + std::string(typeparams) +
    " is " + base + "\n";

  for(int n = 1; n <= levels; n++)
  {
    std::string p = "P" + std::to_string(n - 1) + typeargs;

    src += "type P" + std::to_string(n) + typeparams + " is ";

    if((shape == OPTIONAL_TWICE) || (shape == OPTIONAL_IN_TWO_TUPLES))
      p = "(" + p + " | None)";

    if(shape == OPTIONAL_TWICE)
      src += "(" + p + ", " + p + ")\n";
    else if(shape == MEMBER_AND_IN_TUPLE)
      src += "(" + p + " | (" + p + ", T1))\n";
    else
      src += "((" + p + ", T1) | (" + p + ", T1, T1))\n";
  }

  return src;
}

// The first element of the first tuple in the type.
static ast_t* first_tuple_element(ast_t* type)
{
  while(ast_id(type) == TK_UNIONTYPE)
    type = ast_child(type);

  return (ast_id(type) == TK_TUPLETYPE) ? ast_child(type) : NULL;
}

static ast_t* with_modifier(ast_t* type, token_id modifier)
{
  ast_t* r_type = ast_dup(type);
  type_set_eph(r_type, modifier);
  return r_type;
}

TEST_F(AliasTest, TupleKeepsAliasesThatRepeatOften)
{
  std::string src = "class iso A\n" + aliases_through_tuples(16, "A") +
    "class C\n"
    "  fun f(x: P16, plain: P15) => None\n";
  TEST_VERIFY(src.c_str());

  ast_t* ephemeral = with_modifier(type_of("plain"), TK_EPHEMERAL);
  ast_t* alias_of_plain = with_modifier(type_of("plain"), TK_ALIASED);

  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_NE((void*)NULL, consumed);
  ast_t* element = first_tuple_element(consumed);
  ASSERT_NE((void*)NULL, element);
  ASSERT_TRUE(type_same_tree(element, ephemeral));

  // An alias of the consumed type is the type of `x` again: a consumed iso that
  // gets a name is an iso.
  ast_t* named = alias(consumed, &opt);
  element = first_tuple_element(named);
  ASSERT_NE((void*)NULL, element);
  ASSERT_TRUE(type_same_tree(element, type_of("plain")));
  ast_free_unattached(named);
  ast_free_unattached(consumed);

  ast_t* aliased = alias(type_of("x"), &opt);
  element = first_tuple_element(aliased);
  ASSERT_NE((void*)NULL, element);
  ASSERT_TRUE(type_same_tree(element, alias_of_plain));
  ast_free_unattached(aliased);
  ast_free_unattached(alias_of_plain);
  ast_free_unattached(ephemeral);
}

TEST_F(AliasTest, TupleExpandsAliasesThatRepeatAFewTimes)
{
  std::string src = "class iso A\n" + aliases_through_tuples(3, "A") +
    "class C\n"
    "  fun f(x: P3, one: ((A, T1) | (A, T1, T1))) => None\n";
  TEST_VERIFY(src.c_str());

  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_NE((void*)NULL, consumed);
  ast_t* one = consume_type(type_of("one"), TK_NONE, true, NULL, &opt);
  ast_t* element = first_tuple_element(consumed);
  ASSERT_NE((void*)NULL, element);
  element = first_tuple_element(element);
  ASSERT_NE((void*)NULL, element);
  ASSERT_TRUE(type_same_tree(element, one));
  ast_free_unattached(one);
  ast_free_unattached(consumed);
}

// A copy of `type` with the type that each alias in its unions and tuples
// stands for. A union in a union becomes its members.
static ast_t* expand_aliases(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      ast_t* r_type = expand_aliases(unfolded);
      ast_free_unattached(unfolded);
      return r_type;
    }

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* r_type = ast_from(type, ast_id(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* expanded = expand_aliases(child);

        if((ast_id(expanded) == TK_UNIONTYPE) && (ast_id(type) == TK_UNIONTYPE))
        {
          for(ast_t* m = ast_pop(expanded); m != NULL; m = ast_pop(expanded))
            ast_append(r_type, m);

          ast_free_unattached(expanded);
        } else {
          ast_append(r_type, expanded);
        }
      }

      return r_type;
    }

    default:
      return ast_dup(type);
  }
}

TEST_F(AliasTest, TupleWithAliasesThatRepeatOftenIsTheTypeOfItsExpansion)
{
  // The first element repeats aliases often, so the second one can be a
  // reference too. `full` has no aliases, so its result has no references.
  const char* bases[] = {"A iso", "A trn", "A ref", "A val", "A box", "A tag",
    "(A iso | B ref)", "X"};
  tuple_shape_t shapes[] = {TWO_TUPLES, OPTIONAL_TWICE,
    OPTIONAL_IN_TWO_TUPLES, MEMBER_AND_IN_TUPLE};
  token_id modifiers[] = {TK_NONE, TK_EPHEMERAL, TK_ALIASED};
  const int op_count = 6;

  auto change = [&](int op, ast_t* type) -> ast_t*
  {
    switch(op)
    {
      case 0: return alias(type, &opt);
      case 1: return alias_keep_ephemeral(type, &opt);
      case 2: return consume_type(type, TK_NONE, true, NULL, &opt);
      case 3: return consume_type(type, TK_NONE, false, NULL, &opt);
      case 4: return consume_type(type, TK_ALIASED, true, NULL, &opt);
      default: return consume_type(type, TK_VAL, true, type, &opt);
    }
  };

  for(const char* base : bases)
  {
    for(tuple_shape_t shape : shapes)
    {
      // How a capability changes doesn't depend on the shape.
      if((shape != TWO_TUPLES) && (strncmp(base, "(A iso", 6) != 0))
        continue;

      bool generic = strcmp(base, "X") == 0;
      std::string src = "class A\nclass B\n" + aliases_through_tuples(7, base,
        generic ? "[X: A #any]" : "", generic ? "[X]" : "", shape) +
        "class C\n" + (generic ?
        "  fun f[X: A #any](x: (P7[X], P7[X])) => None\n" :
        "  fun f(x: (P7, P7)) => None\n");
      TearDown();
      SetUp();
      TEST_VERIFY(src.c_str());

      for(token_id modifier : modifiers)
      {
        for(int op = 0; op < op_count; op++)
        {
          SCOPED_TRACE(testing::Message() << base << " shape " << shape
            << " modifier " << modifier << " op " << op);
          ast_t* type = ast_dup(type_of("x"));
          ast_t* full = expand_aliases(type);

          if(modifier != TK_NONE)
          {
            type_set_eph(ast_childidx(type, 1), modifier);
            ast_t* second = ast_childidx(full, 1);
            ast_t* modified = apply_modifier(second, modifier, NULL);

            if(modified != second)
              ast_replace(&second, modified);
          }

          ast_t* actual = change(op, type);
          ast_t* expected = change(op, full);
          ASSERT_EQ(expected == NULL, actual == NULL);

          if(actual != NULL)
          {
            // A consume to val can change a capability in the tuples. Then no
            // reference stands for the result, so the alias expands.
            if(op < 5)
            {
              ASSERT_ID(TK_TYPEALIASREF, ast_child(actual));
            }

            ast_t* expanded = expand_aliases(actual);
            ASSERT_TRUE(type_written_same(expanded, expected));
            ast_free_unattached(expanded);
          }

          if(actual != type)
            ast_free_unattached(actual);

          if(expected != full)
            ast_free_unattached(expected);

          ast_free_unattached(full);
          ast_free_unattached(type);
        }
      }
    }
  }
}

TEST_F(AliasTest, TupleExpandsManyDifferentAliases)
{
  // The limit for how often aliases repeat grows with the number of different
  // ones, so this doesn't reach it.
  const int count = 100;
  std::string src = "class iso A\n";
  std::string tuple = "(";

  for(int i = 0; i < count; i++)
  {
    src += "type Q" + std::to_string(i) + " is A\n";
    tuple += (i > 0 ? ", Q" : "Q") + std::to_string(i);
  }

  src += "class C\n  fun f(x: " + tuple + ")) => None\n";
  TEST_VERIFY(src.c_str());

  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ast_t* aliased = alias(type_of("x"), &opt);

  for(ast_t* type : {consumed, aliased})
  {
    ASSERT_ID(TK_TUPLETYPE, type);
    ASSERT_EQ((size_t)count, ast_childcount(type));

    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      ASSERT_ID(TK_NOMINAL, child);

    ast_free_unattached(type);
  }
}

TEST_F(AliasTest, ConsumeOfTupleThatKeepsAliasesCanFail)
{
  // The first element repeats aliases often, so the elements stay references.
  // An ephemeral iso isn't allowed as the second one.
  std::string src = "class iso A\n" + aliases_through_tuples(7, "A") +
    "class C\n"
    "  fun f(x: (P7, P7), plain: P7) => None\n";
  TEST_VERIFY(src.c_str());

  ast_t* type = ast_dup(type_of("x"));
  ast_t* ephemeral = with_modifier(type_of("plain"), TK_EPHEMERAL);
  ast_t* consumed = consume_type(type, TK_NONE, false, NULL, &opt);
  ASSERT_NE((void*)NULL, consumed);
  ASSERT_TRUE(type_same_tree(ast_childidx(consumed, 1), ephemeral));
  ast_free_unattached(consumed);

  type_set_eph(ast_childidx(type, 1), TK_EPHEMERAL);
  ASSERT_EQ((void*)NULL, consume_type(type, TK_NONE, false, NULL, &opt));
  ASSERT_FALSE(alias_keeping_elements());
  ast_free_unattached(ephemeral);
  ast_free_unattached(type);
}

TEST_F(AliasTest, TupleExpandsAliasesThatRepeatUpToTheLimit)
{
  // With 72 references to 2 different aliases, `x` is at the limit, and `y` has
  // one more.
  std::string src = "class iso A\n"
    "type Q is A\n"
    "type R is A\n"
    "class C\n"
    "  fun f(x: (R";

  for(int i = 0; i < 71; i++)
    src += ", Q";

  src += "), y: (R";

  for(int i = 0; i < 72; i++)
    src += ", Q";

  src += ")) => None\n";
  TEST_VERIFY(src.c_str());

  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_ID(TK_NOMINAL, ast_child(consumed));
  ast_free_unattached(consumed);

  consumed = consume_type(type_of("y"), TK_NONE, true, NULL, &opt);
  ASSERT_ID(TK_TYPEALIASREF, ast_child(consumed));
  ast_free_unattached(consumed);
}

TEST_F(AliasTest, TupleKeepsModifiersOfTheSameAliasApart)
{
  // In a consume, P7^ stays the same and P7! stays P7!, because its iso! can't
  // become an iso^. The result for one of them must not be used for the other.
  std::string src = "class iso A\n" + aliases_through_tuples(7, "A") +
    "class C\n"
    "  fun f(x: (P7, P7, P7, P7, P7), plain: P7) => None\n";
  TEST_VERIFY(src.c_str());

  ast_t* type = ast_dup(type_of("x"));
  token_id modifiers[] =
    {TK_EPHEMERAL, TK_ALIASED, TK_NONE, TK_EPHEMERAL, TK_ALIASED};

  for(size_t i = 0; i < 5; i++)
    type_set_eph(ast_childidx(type, i), modifiers[i]);

  ast_t* consumed = consume_type(type, TK_NONE, true, NULL, &opt);
  ASSERT_NE((void*)NULL, consumed);
  ast_t* e = with_modifier(type_of("plain"), TK_EPHEMERAL);
  ast_t* aliased = with_modifier(type_of("plain"), TK_ALIASED);
  ast_t* a = consume_type(aliased, TK_NONE, true, NULL, &opt);
  ast_t* expected[] = {e, a, e, e, a};

  for(size_t i = 0; i < 5; i++)
  {
    ast_t* element = ast_childidx(consumed, i);
    ASSERT_TRUE(is_eqtype(element, expected[i], NULL, &opt)) << i;
  }

  ASSERT_FALSE(is_eqtype(e, a, NULL, &opt));
  ast_free_unattached(e);
  ast_free_unattached(a);
  ast_free_unattached(aliased);
  ast_free_unattached(consumed);
  ast_free_unattached(type);
}

TEST_F(AliasTest, UsesOfAliasesThatRepeatThroughTuplesTakeLittleWork)
{
  const char* return_x =
    "primitive Q\n"
    "  fun f(x: @): @ => x\n";

  const char* uses[] = {
    return_x,

    "primitive Q\n"
    "  fun f(x: @) => None\n",

    "primitive Q\n"
    "  fun f(x: @) => None\n"
    "  fun g(x: @) => f(consume x)\n",

    "primitive Q\n"
    "  fun f(x: @) =>\n"
    "    let y: @ = consume x\n",

    "primitive Q\n"
    "  fun f(x: @) =>\n"
    "    let y = consume x\n",

    // An alias of a val type is the same type. An alias of an iso type has `!`.
    "primitive Q\n"
    "  fun f(x: @) =>\n"
    "    let y = x\n",

    "primitive Q\n"
    "  fun f(x: @): @^ => consume x\n",

    // For an iso, `y` has a `!`, and a consume of `y` keeps the iso!.
    "primitive Q\n"
    "  fun f(x: @) =>\n"
    "    let y = x\n"
    "    let z = consume y\n",

    // `x` has to be safe to move into the recovered R.
    "class R\n"
    "  new create(x: @) => None\n"
    "primitive Q\n"
    "  fun f(x: @) =>\n"
    "    let r: R iso = R(consume x)\n"
  };

  enum { VAL, ISO, GENERIC, OPTIONAL_TUPLE, OPTIONAL_UNION, MEMBER, SHAPES };

  for(int shape = 0; shape < SHAPES; shape++)
  {
    bool generic = shape == GENERIC;

    for(const char* use : uses)
    {
      // `x` still names the value, so an iso can't be the result.
      if((shape == ISO) && (use == return_x))
        continue;

      SCOPED_TRACE(testing::Message() << "shape " << shape << "\n" << use);
      size_t work[2];

      for(int i = 0; i < 2; i++)
      {
        int levels = 9 * (i + 1);
        std::string src = (shape == ISO) ? "class iso A\n" : "trait val A\n";
        src += aliases_through_tuples(levels, generic ? "(A | X)" : "A",
          generic ? "[X: Any val]" : "", generic ? "[X]" : "",
          (shape == OPTIONAL_TUPLE) ? OPTIONAL_TWICE :
          (shape == OPTIONAL_UNION) ? OPTIONAL_IN_TWO_TUPLES :
          (shape == MEMBER) ? MEMBER_AND_IN_TUPLE : TWO_TUPLES);
        std::string type = "P" + std::to_string(levels) +
          (generic ? "[T1]" : "");
        std::string body = use;

        for(size_t at = body.find('@'); at != std::string::npos;
          at = body.find('@'))
          body.replace(at, 1, type);

        src += body;
        size_t before = typealias_unfold_count();
        test_compile(src.c_str(), "verify");
        work[i] = typealias_unfold_count() - before;
        ASSERT_FALSE(HasFatalFailure());
      }

      // Each level would double the work if each use of an alias counted.
      // The second run has twice as many levels. If the work grows with the
      // cube of the levels, that is a factor of 8. If each level doubles the
      // work, it is a factor of 512.
      ASSERT_LT(work[1], work[0] * 20);
    }
  }
}

TEST_F(AliasTest, ConsumedTupleArgumentWithViewpointInAliasInfersUpperBound)
{
  TEST_VERIFY(
    "type Opt[X] is (X | None)\n"
    "class C\n"
    "primitive P\n"
    "  fun f[B, A: B](b: B, a: A) => None\n"
    "class D\n"
    "  fun f(b: ((C box | None), U32), x: (Opt[this->C ref], U32)) =>\n"
    "    P.f(b, consume x)\n");
}

TEST_F(AliasTest, ConsumedTupleArgumentWithAliasInfersTheSameTypeAsItsExpansion)
{
  TEST_VERIFY(
    "type Opt[X] is (X | None)\n"
    "class C\n"
    "primitive P\n"
    "  fun pair[X, Y](x: X, y: Y): Array[(X | Y)] => Array[(X | Y)]\n"
    "  fun split[A, B](a: Array[(A, B)]) => None\n"
    "  fun f(x: (Opt[C], U32), y: ((C | None), U32)) =>\n"
    "    split(pair(consume x, y))\n");
}

TEST_F(AliasTest, RecursiveAliasInATypeThatIsComparedAsAParameter)
{
  // These compare the consumed type of a copy, and free both.
  const char* programs[] =
  {
    "type S is (Array[S] val | None)\n"
    "primitive P\n"
    "  fun sh[N: Any #share](p: N) => None\n"
    "class G[A: Any #read]\n"
    "  var f: (A | S)\n"
    "  new create(g: (A | S)) => f = g\n"
    "  fun h() => P.sh(f)\n",

    "type R is (Array[R] | None)\n"
    "class C\n"
    "class A1\n"
    "  fun m(x: (C ref | R)) => None\n"
    "class A2\n"
    "  fun m(x: (C iso | R)) => None\n"
    "class A3\n"
    "  fun m(x: (C val | R)) => None\n"
    "interface I1\n"
    "  fun m(x: (C ref | R))\n"
    "interface I2\n"
    "  fun m(x: (C iso | R))\n"
    "interface I3\n"
    "  fun m(x: (C val | R))\n"
    "primitive P\n"
    "  fun f(u: (A1 | A2), r: R) => u.m(r)\n"
    "  fun g(u: (A2 | A1 | A3), r: R) => u.m(r)\n"
    "  fun h(u: (I1 & I2), r: R) => u.m(r)\n"
    "  fun k(u: (I3 & I1 & I2), r: R) => u.m(r)\n"
  };

  for(const char* program : programs)
  {
    SCOPED_TRACE(program);
    TearDown();
    SetUp();

    TEST_COMPILE((std::string("actor Main\n"
      "  new create(env: Env) => None\n") + program).c_str());
  }
}

TEST_F(AliasTest, RecursiveAliasStaysClosedForInference)
{
  // Tree and what it names are different types when types merge. None of these
  // opens Tree in `x`.
  const char* prelude =
    "type Tree is (None | Array[Tree])\n"
    "type Doc is Tree\n"
    "class C\n"
    "  var t: Tree = None\n"
    "  fun ref take(): Tree => t = None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n"
    "  fun same[N](a: N, b: N) => None\n"
    "  fun first[A](t: (A, U32), r: Array[A]) => None\n";

  const char* values[] =
  {
    "(x: Tree, y: $) =>\n    same(consume x, y)\n",
    "(x: Tree, y: $) =>\n    let z = x\n    same(z, y)\n",
    "(x: Tree, y: $) =>\n    let z = consume x\n    same(z, y)\n",
    "(x: (Tree, U32), y: $) =>\n    (let z, _) = x\n    same(z, y)\n",
    "(x: (Tree, U32), y: $) =>\n    let z = x._1\n    same(z, y)\n",
    "(x: C, y: $) =>\n    let z = x.take()\n    same(z, y)\n",
    "(x: Tree, y: $) =>\n    let z = if true then x else x end\n"
      "    same(z, y)\n",
    "(x: Array[Tree], y: $) ? =>\n    let z = x(0)?\n    same(z, y)\n",
    "(x: (Tree, U32), y: Array[$]) =>\n    first(consume x, y)\n",
    // Through a viewpoint that changes nothing.
    "(x: C, y: $) =>\n    same(x.t, y)\n",
    "(x: Tree, c: C, y: $) =>\n    let z = x\n    same(z, c.t)\n"
      "    same(z, y)\n",
    "(x: Array[Tree], y: $) =>\n    for z in x.values() do same(z, y) end\n",
    // In a union, and by another name.
    "(x: (Tree | U8), y: ($ | U8)) =>\n    same(consume x, y)\n",
    "(x: Doc, y: $) =>\n    same(consume x, y)\n",
    "(x: Doc, y: $) =>\n    let z = x\n    same(z, y)\n"
  };

  for(const char* value : values)
  {
    for(const char* type : {"Tree", "(None | Array[Tree])"})
    {
      std::string method = value;
      method.replace(method.find('$'), 1, type);
      std::string src = std::string(prelude) + "  fun f" + method;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(!strcmp(type, "Tree"))
        TEST_COMPILE(src.c_str());
      else
        DO(test_error(src.c_str(), "expr"));
    }
  }
}

TEST_F(AliasTest, TupleArgumentWithViewpointInAliasInfersUpperBound)
{
  TEST_VERIFY(
    "type Opt[X] is (X | None)\n"
    "class C\n"
    "primitive P\n"
    "  fun f[B, A: B](b: B, a: A) => None\n"
    "class D\n"
    "  fun f(b: ((C box | None), U32), x: (Opt[this->C ref], U32)) =>\n"
    "    P.f(b, x)\n");
}

TEST_F(AliasTest, ViewpointInAliasOutsideTupleInfersUpperBound)
{
  // `Q` is `(A box | None val)`, the same as for an `x: (X->A | None)`.
  TEST_VERIFY(
    "class A\n"
    "type V[X: Any #read] is (X->A | None)\n"
    "primitive P\n"
    "  fun wrap[Q: (A box | None #read)](x: Q): Array[Q] => Array[Q]\n"
    "  fun f[X: Con #read](x: V[X]): Array[(A box | None val)] =>\n"
    "    wrap(x)\n");
}

TEST_F(AliasTest, TupleArgumentWithAliasInfersTheSameTypeAsItsExpansion)
{
  TEST_VERIFY(
    "type Opt[X] is (X | None)\n"
    "class C\n"
    "primitive P\n"
    "  fun pair[X, Y](x: X, y: Y): Array[(X | Y)] => Array[(X | Y)]\n"
    "  fun split[A, B](a: Array[(A, B)]) => None\n"
    "  fun f(x: (Opt[C], U32), y: ((C | None), U32)) =>\n"
    "    split(pair(x, y))\n");
}

TEST_F(AliasTest, TupleArgumentWithAliasInUnionInfersTheSameTypeAsItsExpansion)
{
  // Each pair of elements is the same union, written with other aliases.
  const char* elements[][2] =
  {
    {"(Opt[C] | D)", "(C | None | D)"},
    {"Opt2[C]", "(Opt[C] | D)"},
    {"Opt2[C]", "(C | None | D)"},
    {"Opt2[C]", "Flat[C]"}
  };

  for(size_t i = 0; i < (sizeof(elements) / sizeof(elements[0])); i++)
  {
    SCOPED_TRACE(std::string(elements[i][0]) + " and " + elements[i][1]);
    std::string src =
      "type Opt[X] is (X | None)\n"
      "type Opt2[X] is (Opt[X] | D)\n"
      "type Flat[X] is (X | None | D)\n"
      "class C\n"
      "class D\n"
      "primitive P\n"
      "  fun pair[X, Y](x: X, y: Y): Array[(X | Y)] => Array[(X | Y)]\n"
      "  fun split[A, B](a: Array[(A, B)]) => None\n"
      "  fun f(x: (" + std::string(elements[i][0]) + ", U32), y: (" +
      elements[i][1] + ", U32)) =>\n"
      "    split(pair(x, y))\n";
    TEST_VERIFY(src.c_str());
  }
}

TEST_F(AliasTest,
  TupleArgumentWithAliasForIntersectionInfersTheSameTypeAsItsExpansion)
{
  TEST_VERIFY(
    "interface J\n"
    "  fun j(): U8\n"
    "interface K\n"
    "  fun k(): U8\n"
    "type Both[X] is (X & J)\n"
    "primitive P\n"
    "  fun pair[X, Y](x: X, y: Y): Array[(X | Y)] => Array[(X | Y)]\n"
    "  fun split[A, B](a: Array[(A, B)]) => None\n"
    "  fun f(x: (Both[K], U32), y: ((K & J), U32)) => split(pair(x, y))\n");
}

TEST_F(AliasTest, TupleArgumentWithOtherTypeInAliasStaysApart)
{
  // The two tuples differ, so the array's type argument is a union, and it has
  // no elements to infer `A` and `B` from.
  const char* src =
    "type Opt[X] is (X | None)\n"
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun pair[X, Y](x: X, y: Y): Array[(X | Y)] => Array[(X | Y)]\n"
    "  fun split[A, B](a: Array[(A, B)]) => None\n"
    "  fun f(x: (Opt[C], U32), y: ((D | None), U32)) =>\n"
    "    split(pair(x, y))\n";
  TEST_ERRORS_1(src, "could not infer the type arguments of 'split'");
}

TEST_F(AliasTest, InferenceLooksThroughAliasesThatStayInTuples)
{
  // P12 repeats aliases so often that `consume kept` keeps the aliases in the
  // tuple.
  std::string types = aliases_through_tuples(12, "I") +
    "trait val I\n"
    "type Opt[X] is (X | None)\n"
    "type Opt2[X] is (Opt[X] | D)\n"
    "type Tree is (None | Array[Tree])\n"
    "class C\n"
    "primitive Q\n"
    "  fun upper[B, A: B](b: B, a: A) => None\n"
    "  fun pair[X, Y](a: X, b: Y): Array[(X | Y)] => Array[(X | Y)]\n"
    "  fun split[A, B](a: Array[(A, B)]) => None\n"
    "  fun first[A, B](t: (A, B), a: Array[A]) => None\n"
    "class D\n";

  const char* calls[] =
  {
    "  fun f(b: ((C box | None), P12), kept: (Opt[this->C ref], P12)) =>\n"
    "    Q.upper(b, consume kept)\n",

    "  fun f(kept: (Opt[C], P12), y: ((C | None), P12)) =>\n"
    "    Q.split(Q.pair(consume kept, consume y))\n",

    "  fun f(kept: (Opt2[C], P12), y: ((C | None | D), P12)) =>\n"
    "    Q.split(Q.pair(consume kept, consume y))\n",

    "  fun f(kept: (Tree, P12), a: Array[Tree]) =>\n"
    "    Q.first(consume kept, a)\n"
  };

  for(size_t i = 0; i < (sizeof(calls) / sizeof(calls[0])); i++)
  {
    SCOPED_TRACE(calls[i]);
    TEST_VERIFY((types + calls[i]).c_str());

    ast_t* consumed = consume_type(type_of("kept"), TK_NONE, true, NULL, &opt);
    ASSERT_ID(TK_TYPEALIASREF, ast_childidx(consumed, 1));
    ast_free_unattached(consumed);
  }
}

TEST_F(AliasTest, UpperBoundOfViewpointBesideRepeatedAliasesTakesLittleWork)
{
  size_t work[2];

  for(size_t i = 0; i < 2; i++)
  {
    int levels = (i == 0) ? 9 : 18;
    std::string top = "P" + std::to_string(levels);
    std::string src = aliases_through_tuples(levels, "T1") +
      "type Opt[X] is (X | None)\n"
      "class C\n"
      "primitive Q\n"
      "  fun upper[B, A: B](b: B, a: A) => None\n"
      "class D\n"
      "  fun f(b: ((C box | None), " + top + "), x: (Opt[this->C ref], " +
      top + ")) =>\n"
      "    Q.upper(b, consume x)\n";

    size_t before = typealias_unfold_count();
    TEST_VERIFY(src.c_str());
    work[i] = typealias_unfold_count() - before;
  }

  // If each level doubles the work, that is a factor of 512.
  ASSERT_LT(work[1], work[0] * 20);
}

TEST_F(AliasTest, UnionThatKeepsAliasWithViewpointInfersUpperBound)
{
  std::string src = aliases_through_tuples(12, "T1") +
    "type Opt[X] is (X | None)\n"
    "class C\n"
    "primitive Q\n"
    "  fun upper[B, A: B](b: B, a: A) => None\n"
    "class D\n"
    "  fun f(b: (C box | None | P12), x: (Opt[this->C ref] | P12)) =>\n"
    "    Q.upper(b, consume x)\n";
  TEST_VERIFY(src.c_str());
}

TEST_F(AliasTest, ErrorForTupleThatKeepsAliasesNamesTheAlias)
{
  std::string src = "class iso A\n" + aliases_through_tuples(8, "A") +
    "class C\n"
    "  fun f(x: P8) =>\n"
    "    let y: U8 = consume x\n";
  DO(test_expected_error_with_frame(src.c_str(), "verify",
    "right side must be a subtype of left side",
    "(P7^, T1 val^) is not a subtype of U8 val^"));
}

TEST_F(AliasTest, TuplesOfDifferentAliasesForTheSameTypeMergeWithLittleWork)
{
  // `P` and `Q` have different names at each level, so the comparison has to go
  // through all levels.
  size_t work[2];

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = "trait val T\ntype P0 is T\ntype Q0 is T\n";
    size_t levels = (i + 1) * 10;

    for(size_t j = 1; j <= levels; j++)
    {
      std::string now = std::to_string(j);
      std::string below = std::to_string(j - 1);
      src += "type P" + now + " is (P" + below + ", P" + below + ")\n";
      src += "type Q" + now + " is (Q" + below + ", Q" + below + ")\n";
    }

    std::string top = std::to_string(levels);
    src += "primitive F\n"
      "  fun pair[X, Y](x: X, y: Y): Array[(X | Y)] => Array[(X | Y)]\n"
      "  fun split[A, B](a: Array[(A, B)]) => None\n"
      "  fun f(x: P" + top + ", y: Q" + top + ") => split(pair(x, y))\n";

    size_t before = typealias_unfold_count();
    TEST_VERIFY(src.c_str());
    work[i] = typealias_unfold_count() - before;
  }

  // If each level doubles the work, that is a factor of 1024.
  ASSERT_LT(work[1], work[0] * 8);
}

TEST_F(AliasTest, ReadOfAUnionOfTuplesOfAliasesTakesLittleWork)
{
  // A value of `P` fits `Q`, but a type argument needs both. So the read looks
  // for a `^` in all levels of `P`.
  size_t work[2];

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = "class C\ntype P0 is C ref\ntype Q0 is C box\n";
    size_t levels = (i + 1) * 10;

    for(size_t j = 1; j <= levels; j++)
    {
      std::string now = std::to_string(j);
      std::string below = std::to_string(j - 1);
      src += "type P" + now + " is (P" + below + ", P" + below + ")\n";
      src += "type Q" + now + " is (Q" + below + ", Q" + below + ")\n";
    }

    std::string top = std::to_string(levels);
    src += "primitive F\n"
      "  fun f(x: (P" + top + " | Q" + top + ")) => x\n";

    size_t before = typealias_unfold_count();
    DO(test_compile(src.c_str(), "expr"));
    work[i] = typealias_unfold_count() - before;
  }

  // If each level doubles the work, that is a factor of 1024.
  ASSERT_LT(work[1], work[0] * 8);
}

TEST_F(AliasTest, UnfoldScopeKeepsUnfoldsWithAndWithoutIntersectionsApart)
{
  const char* src =
    "trait T\n"
    "type I[X: T #any] is (X & X)\n"
    "class C\n"
    "  fun f(x: I[T ref]) => None\n";
  TEST_VERIFY(src);

  ast_t* ref = type_of("x");
  ASSERT_ID(TK_TYPEALIASREF, ref);
  ast_t* plain = typealias_unfold_nested(ref);
  ast_t* kept = typealias_unfold_keep_isects(ref);
  ASSERT_FALSE(type_same_tree(plain, kept));

  for(int first = 0; first < 2; first++)
  {
    unfold_scope_begin();

    for(int i = 0; i < 4; i++)
    {
      bool isects = (i % 2) == first;
      ast_t* unfolded = isects ? typealias_unfold_keep_isects(ref) :
        typealias_unfold_nested(ref);
      ASSERT_TRUE(type_same_tree(unfolded, isects ? kept : plain)) << i;
      ast_free_unattached(unfolded);
    }

    unfold_scope_end();
  }

  ast_free_unattached(plain);
  ast_free_unattached(kept);
}

TEST_F(AliasTest, UnfoldScopeReusesUnfoldsButNotThoseThatKeepElements)
{
  std::string src = "class iso A\n" + aliases_through_tuples(8, "A") +
    "class C\n"
    "  fun f(x: P8, few: P3) => None\n";
  TEST_VERIFY(src.c_str());

  ast_t* ref = with_modifier(type_of("few"), TK_EPHEMERAL);
  ast_t* expected = typealias_unfold(ref);

  unfold_scope_begin();
  // This keeps references as elements, so in it P3^ unfolds to a type with P2^.
  ast_t* consumed = consume_type(type_of("x"), TK_NONE, true, NULL, &opt);
  ASSERT_NE((void*)NULL, consumed);
  ASSERT_ID(TK_TYPEALIASREF, first_tuple_element(consumed));

  ast_t* unfolded = typealias_unfold(ref);
  ASSERT_TRUE(type_same_tree(unfolded, expected));
  ast_free_unattached(unfolded);

  // The scope has the result now, so nothing inside it is unfolded again.
  size_t before = typealias_unfold_count();
  unfolded = typealias_unfold(ref);
  ASSERT_EQ((size_t)1, typealias_unfold_count() - before);
  ASSERT_TRUE(type_same_tree(unfolded, expected));
  unfold_scope_end();

  ast_free_unattached(unfolded);
  ast_free_unattached(consumed);
  ast_free_unattached(expected);
  ast_free_unattached(ref);
}

TEST_F(AliasTest, UnfoldScopeIsolatesCapCanonSuppressionAndGen)
{
  const char* src =
    "type ToVal[X] is X val\n"
    "class C[T: String val]\n"
    "  fun f(x: ToVal[T]) => None\n";
  TEST_VERIFY(src);

  ast_t* ref = type_of("x");
  ASSERT_ID(TK_TYPEALIASREF, ref);
  ast_t* cls = lookup_type("C");
  ASSERT_NE((void*)NULL, cls);
  ast_t* tp = ast_child(ast_childidx(cls, 1));
  ASSERT_NE((void*)NULL, tp);

  // Within a single unfold scope, toggling canonicalization suppression must
  // return distinct canonicalized vs uncanonicalized unfolds in either order.
  for(int first_suppressed = 0; first_suppressed < 2; first_suppressed++)
  {
    unfold_scope_begin();

    for(int step = 0; step < 4; step++)
    {
      bool suppressed = (step % 2) == first_suppressed;

      if(suppressed)
        program_push_suppress_cap_canon(cls);

      ast_t* u = typealias_unfold(ref);
      ASSERT_NE((void*)NULL, u);
      EXPECT_EQ(suppressed, cap_series_has_conversion(u)) << step;
      ast_free_unattached(u);

      if(suppressed)
        program_pop_suppress_cap_canon(cls);
    }

    unfold_scope_end();
  }

  // Within a single unfold scope, updating or clearing a type parameter's
  // cached canonical capset must invalidate stale memoized unfolds.
  unfold_scope_begin();
  ast_t* before = typealias_unfold(ref);
  ASSERT_NE((void*)NULL, before);
  EXPECT_FALSE(cap_series_has_conversion(before));
  ast_free_unattached(before);

  program_clear_typeparam_canon(tp);
  ast_t* cleared = typealias_unfold(ref);
  ASSERT_NE((void*)NULL, cleared);
  EXPECT_TRUE(cap_series_has_conversion(cleared));
  ast_free_unattached(cleared);

  program_set_typeparam_canon(tp, CAPSET_VAL, capset_status_decided());
  ast_t* restored = typealias_unfold(ref);
  ASSERT_NE((void*)NULL, restored);
  EXPECT_FALSE(cap_series_has_conversion(restored));
  ast_free_unattached(restored);
  unfold_scope_end();
}

TEST_F(AliasTest, MatchOnAliasesThatRepeatThroughTuplesUnfoldsLittle)
{
  // A match has to reuse the unfold of an alias at each use of the alias.
  // Otherwise the `^` on it is applied to its expansion again each time, and
  // the work about doubles with each level.
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    int levels = 8 * (i + 1);
    std::string src = "trait val A\n" + aliases_through_tuples(levels, "A") +
      "primitive Q\n"
      "  fun f(x: (P" + std::to_string(levels) + " | None)) =>\n"
      "    match consume x\n"
      "    | None => None\n"
      "    end\n";
    TearDown();
    SetUp();
    size_t before = typealias_unfold_count();
    TEST_VERIFY(src.c_str());
    work[i] = typealias_unfold_count() - before;
  }

  ASSERT_LT(work[1], work[0] * 12);
}

TEST_F(AliasTest, ViewpointOfAliasesThatRepeatThroughTuplesUnfoldsLittle)
{
  // A viewpoint has to reuse the unfold of an alias at each use of the alias.
  // Otherwise the work about doubles with each level.
  std::string src = "class A\n" + aliases_through_tuples(14, "A") +
    "class C\n"
    "  fun f(x: P7, y: P14) => None\n";
  TEST_VERIFY(src.c_str());

  size_t work[2];
  const char* names[] = {"x", "y"};

  for(int i = 0; i < 2; i++)
  {
    ast_t* type = with_modifier(type_of(names[i]), TK_EPHEMERAL);
    ast_t* box = ast_from(type, TK_BOX);
    size_t before = typealias_unfold_count();
    ast_t* view = viewpoint_type(box, type, &opt);
    ASSERT_NE((void*)NULL, view);
    work[i] = typealias_unfold_count() - before;
    ast_free_unattached(view);
    ast_free_unattached(box);
    ast_free_unattached(type);
  }

  ASSERT_LT(work[1], work[0] * 20);
}


// A single capability on an alias replaces the viewpoint of each member of a
// union in it.
TEST_F(AliasTest, CapOnUnionWithViewpointMember)
{
  struct Body
  {
    const char* first;
    const char* second;
    // The two members without the capability that they get.
    const char* first_with_cap;
    const char* second_with_cap;
  };

  const Body bodies[] =
  {
    {"val->T1 val", "T1 val", "T1", "T1"},
    {"val->T1 iso", "T1 val", "T1", "T1"},
    {"val->T1 val", "val->box->T1 val", "T1", "T1"},
    {"ViewOfT1", "T1 val", "T1", "T1"},
    {"val->T1OrT2", "T1 val", "T2", "T1"},
    {"val->X", "X", "T1", "T1"},
    {"iso->T3 val", "T1 val", "T3", "T1"},
    {"trn->T1 val", "ref->T1 val", "T1", "T1"}
  };

  for(const Body& body : bodies)
  {
    for(bool swapped : {false, true})
    {
      std::string first = swapped ? body.second : body.first;
      std::string second = swapped ? body.first : body.second;
      SCOPED_TRACE(first + " | " + second);
      std::string src =
        "trait T1\n"
        "trait T2\n"
        "trait T3 is T1\n"
        "type ViewOfT1 is val->T1 ref\n"
        "type T1OrT2 is (T1 ref | T2 ref)\n"
        "type B[X: T1 val] is (" + first + " | " + second + ")\n"
        "primitive P\n"
        "  fun bare(x: T1 val): B[T1 val] => x\n";

      for(const char* cap : {"iso", "trn", "ref", "val", "box", "tag"})
      {
        std::string c = cap;
        std::string expected_back =
          (strcmp(body.first_with_cap, body.second_with_cap) == 0) ?
          (std::string(body.first_with_cap) + " " + c) :
          ("(" + std::string(body.first_with_cap) + " " + c + " | " +
            body.second_with_cap + " " + c + ")");
        src +=
          "  fun first_" + c + "(x: " + body.first_with_cap + " " + c +
          "): B[T1 val] " + c + " => consume x\n"
          "  fun second_" + c + "(x: " + body.second_with_cap + " " + c +
          "): B[T1 val] " + c + " => consume x\n"
          "  fun back_" + c + "(x: B[T1 val] " + c + "): " + expected_back +
          " => consume x\n";
      }

      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(AliasTest, UnionThatACapMakesOneTypeIsThatType)
{
  // The members of `B` are the same type, and so are those of `B val`.
  const char* src =
    "trait T1\n"
    "type B is (val->T1 val | T1 val)\n"
    "class G[A]\n"
    "primitive P\n"
    "  fun a(x: G[B]): G[T1 val] => x\n"
    "  fun b(x: G[T1 val]): G[B val] => x\n"
    "  fun c(x: B): T1 val => x\n"
    "  fun d(x: B val): T1 val => x\n";

  TEST_COMPILE(src);
}


TEST_F(AliasTest, AliasBodyKeepsRedundantMember)
{
  const char* src =
    "trait T1\n"
    "trait T2 is T1\n"
    "type Same is (T1 val | T1 val)\n"
    "type Sub is (T2 val | T1 val)\n"
    "type RefView is (ref->T1 val | T1 val)\n"
    "type ValView is (val->T1 val | T1 val)\n"
    "type RefViewRev is (T1 val | ref->T1 val)\n"
    "type ValViewRev is (T1 val | val->T1 val)\n";

  TEST_COMPILE(src);

  // In each of these, one member makes the other redundant for a value. As a
  // type argument, the union is another type than one member.
  for(const char* name : {"Same", "Sub", "RefView", "ValView", "RefViewRev",
    "ValViewRev"})
  {
    ast_t* body = typealias_body(lookup_type(name));
    EXPECT_EQ(TK_UNIONTYPE, ast_id(body)) << name;
  }
}


TEST_F(AliasTest, ValueOfUnionWithViewpointMemberAndCap)
{
  // The `box` replaces the viewpoint, so `B box` is `C box`.
  const char* src =
    "class C\n"
    "  var z: U8 = 0\n"
    "  fun box g(): U8 => z\n"
    "type B is (val->C val | C val)\n"
    "type R is (val->C ref | C ref)\n"
    "type Named is B box\n"
    "class D\n"
    "  let b: B box\n"
    "  new create(b': B box) => b = b'\n"
    "  fun field(): U8 => b.z\n"
    "primitive P\n"
    "  fun a(x: B box): U8 => x.z + x.g()\n"
    "  fun b(x: Named): U8 => x.z\n"
    "  fun c(x: R box): U8 => x.z\n"
    "  fun d(x: B): U8 => x.z\n"
    "  fun e(x: Array[B box]): U8 ? => x(0)?.z\n"
    "  fun f(x: B box): U8 =>\n"
    "    let y: B box = x\n"
    "    y.z\n";

  TEST_COMPILE(src);
}


TEST_F(AliasTest, CapOnUnionOfTuplesFromGenericAlias)
{
  // The `ref` applies to each element of both tuples and replaces the
  // viewpoint. So `B ref` is `(T1 ref, U8 ref)`, with `Id` and without it.
  const char* src =
    "trait T1\n"
    "type V is val->T1 ref\n"
    "type Id[A: Any #any] is A\n"
    "type B is (Id[(V, U8)] | (T1 val, U8))\n"
    "primitive P\n"
    "  fun a(x: (T1 val, U8)): B => x\n"
    "  fun b(x: (T1 ref, U8 ref)): B ref => x\n"
    "  fun c(x: B ref): (T1 ref, U8 ref) => x\n";

  TEST_COMPILE(src);
}

// A call on a union compares the signatures of its members' methods. For
// generic methods, that needs the capabilities that the constraints allow.
TEST_F(AliasTest, CallsOfGenericMethodsOnAUnionTakeLittleWork)
{
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    std::string src =
      "type Num is (N0 | N1 | N2 | N3)\n"
      "trait val R[A: R[A] val]\n"
      "  new val from[B: (Num & R[B] val)](a: B)\n";

    for(int n = 0; n < 4; n++)
    {
      std::string name = "N" + std::to_string(n);
      src += "primitive " + name + " is R[" + name + "]\n"
        "  new from[B: (Num & R[B] val)](a: B) => None\n";
    }

    src += "primitive P\n"
      "  fun f[A: (Num & R[A] val)](n: N0) =>\n";

    for(int n = 0; n < 10 * (i + 1); n++)
      src += "    A.from[N0](n)\n";

    size_t before = typealias_unfold_count();
    DO(test_compile(src.c_str(), "expr"));
    work[i] = typealias_unfold_count() - before;
  }

  // If each signature that is compared unfolds the alias again, the 10 more
  // calls need more than 1,200 unfolds.
  ASSERT_LT(work[1] - work[0], (size_t)600);
}

// The capability on the reference to an alias counts, not only the alias. With
// the answer for `A1 val` or `A1 tag` in place of the one for `A1 ref`, `Tref`
// isn't a subtype of `Iref`. A wrong answer can still fit in one order.
TEST_F(AliasTest, OneAliasWithSeveralCapabilitiesInConstraints)
{
  std::vector<std::string> caps = {"val", "box", "ref", "tag"};
  std::string decls =
    "class C1\n"
    "class C2\n"
    "type A1 is (C1 | C2)\n";

  for(const std::string& cap : caps)
    decls += "trait T" + cap + "\n"
      "  fun f[X: A1 " + cap + "](x: X): X\n"
      "interface I" + cap + "\n"
      "  fun f[X: A1 " + cap + "](x: X): Any " + cap + "\n";

  for(int order = 0; order < 2; order++)
  {
    std::string src = decls + "primitive P\n";

    for(const std::string& cap : caps)
      src += "  fun m" + cap + "(t: T" + cap + "): I" + cap + " => t\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
    std::reverse(caps.begin(), caps.end());
  }
}

TEST_F(AliasTest, CapReachesTuplesAndReplacesViewpoints)
{
  // A single capability on an alias applies to the elements of a tuple in a
  // union in it, and replaces a viewpoint, a `!` or a `^`. A capability set
  // replaces a `!` or a `^` too. The type argument of a class can have a
  // viewpoint in a constraint.
  const char* ok_src =
    "type Id[X: #any*] is X\n"
    "type NonTopTup is (None | (String ref, U8))\n"
    "type Ephem is String iso^\n"
    "type EphemVal is String val^\n"
    "type ViewBox is box->String ref\n"
    "type AliasView[U: #any*, X: #any*] is U->X\n"
    "type UnionView is (box->(String ref | U8) | None)\n"
    "type B is (box->String ref | U8)\n"
    "type MakeRead[X: #any*] is {[A: X #read](A): None}\n"
    "type MakeSendStar[X: #any*] is {[A: X #send*](): None}\n"
    "type Inner is String iso\n"
    "type OuterBang is (Inner! | None)\n"
    "type OuterSendStar[U: #any*] is MakeSendStar[U!]\n"
    "type WrapArrArrow[X: #any] is Array[X->String ref]\n"
    "type Tree is (None | Array[Tree])\n"
    "type TreeDefHat[T1 = Tree, T2 = T1^] is T2\n"
    "type OuterTreeHat is TreeDefHat\n"
    "class Boxed\n"
    "primitive P\n"
    "  fun tup1(x: NonTopTup val): (None | (String val, U8)) => x\n"
    "  fun tup2(x: Id[NonTopTup] val): NonTopTup val => x\n"
    "  fun eph1(x: Ephem trn): Id[Ephem] trn => consume x\n"
    "  fun eph2(x: Id[Ephem] trn): String trn^ => consume x\n"
    "  fun vw1(x: ViewBox ref): String ref => x\n"
    "  fun vw2(x: Id[ViewBox] ref): ViewBox ref => x\n"
    "  fun vw3[T: Boxed #read](x: AliasView[T, String ref] ref): String ref\n"
    "    => x\n"
    "  fun vw4[T: Boxed #read](x: Id[AliasView[T, String ref]] ref):\n"
    "    AliasView[T, String ref] ref => x\n"
    "  fun vw5(x: B ref): (String ref | U8 ref) => x\n"
    "  fun vw6(x: UnionView ref): (String ref | U8 ref | None ref) => x\n"
    "  fun mr1(f: MakeRead[EphemVal]) => f[String val](\"a\")\n"
    "  fun mr2(f: MakeRead[String val^]) => f[String val](\"a\")\n"
    "  fun mr3(f: MakeRead[OuterTreeHat]) => f[None](None)\n"
    "  fun ms1(f: MakeSendStar[Inner!]) => f[String iso^]()\n"
    "  fun ms2[A: OuterBang #send*]() => None\n"
    "  fun ms3() => ms2[String iso^]()\n"
    "  fun ms4(f: OuterSendStar[String iso]) => f[String iso^]()\n"
    "  fun wa(f: MakeRead[WrapArrArrow[Boxed ref]]) => None\n"
    "  fun rec_hat[A: OuterTreeHat #send*]() => None\n"
    "  fun rec_hat_call() => rec_hat[Array[Tree] iso^]()\n";

  DO(test_compile(ok_src, "verify"));

  // `UnionView ref` is one union with three members.
  ast_t* vw6 = lookup_member("P", "vw6");
  ASSERT_NE((void*)NULL, vw6);
  ast_t* vw6_param = ast_childidx(ast_child(ast_childidx(vw6, 3)), 1);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(vw6_param));
  ast_t* unfolded_vw6 = typealias_unfold(vw6_param);
  ASSERT_NE((void*)NULL, unfolded_vw6);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(unfolded_vw6));
  EXPECT_EQ((size_t)3, ast_childcount(unfolded_vw6));
  ast_free_unattached(unfolded_vw6);

  // The left side of a viewpoint that the capability replaces is still checked.
  struct BadOrigin
  {
    const char* src;
    const char* err;
  };

  const BadOrigin bad_origins[] = {
    {
      "type AliasView[U: #any*, X: #any*] is U->X\n"
      "primitive P\n"
      "  fun f(x: AliasView[String tag, String ref] val) => None\n",
      "can't be a viewpoint, because it can be a tag"
    },
    {
      "type AliasView[U: #any*, X: #any*] is U->X\n"
      "primitive P\n"
      "  fun f(x: AliasView[Any #read, String ref] val) => None\n",
      "a capability set can only appear"
    },
    {
      "type Id[X: #any*] is X\n"
      "type AliasView[U: #any*, X: #any*] is U->X\n"
      "primitive P\n"
      "  fun f(x: Id[AliasView[String tag, String ref]] val) => None\n",
      "can't be a viewpoint, because it can be a tag"
    },
    {
      "type AliasView[U: #any*, X: #any*] is U->X\n"
      "type Outer[U: #any*] is AliasView[U, String ref] val\n"
      "primitive P\n"
      "  fun f(x: Outer[String tag]) => None\n",
      "can't be a viewpoint, because it can be a tag"
    }
  };

  for(const BadOrigin& c : bad_origins)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, c.err);
  }
}


TEST_F(AliasTest, CapOnATupleInAnAlias)
{
  // Generic code can apply a capability to a type parameter that stands for a
  // tuple. A tuple in a union can also get one.
  const char* ok_src =
    "type Id[X: #any*] is X\n"
    "type Tup is (String ref, U8)\n"
    "type NonTopTup is (None | (String ref, U8))\n"
    "type Opt[X: #any*] is (X | None)\n"
    "type ToVal[X: #any*] is X val\n"
    "type DefTup[X: Any #any, Y = X val] is Y\n"
    "class G3[A: Any #any, B = ToVal[A]]\n"
    "class G3b[A: Any #any, B = Id[A] val]\n"
    "type UseG3[X: Any #any] is G3[X]\n"
    "primitive GenWrap[X: Any #any]\n"
    "  fun make(x: ToVal[X]): ToVal[X] => x\n"
    "primitive P\n"
    "  fun f(): (String val, U8) => GenWrap[Tup].make((\"hi\", 1))\n"
    "  fun g(x: NonTopTup val): (None | (String val, U8)) => x\n"
    "  fun h(x: Opt[(String ref, U8)] val): ((String val, U8) | None) => x\n"
    "  fun k(x: DefTup[(String ref, U8), U8]): U8 => x\n"
    "  fun nom_def1(x: G3[Tup]) => None\n"
    "  fun nom_def2(x: G3b[Tup]) => None\n"
    "  fun nom_def3(x: UseG3[Tup]) => None\n";

  DO(test_compile(ok_src, "verify"));

  const char* decls =
    "class A\n"
    "class Boxed\n"
    "type Id[X: #any*] is X\n"
    "type Tup is (String ref, U8)\n"
    "type RecTup is (String ref, (Array[RecTup] | None))\n"
    "type ToVal[X: #any*] is X val\n"
    "type Wrap[X: #any*] is (X | None)\n"
    "type Drop[X: #any*] is None\n"
    "type V[X: #any*] is box->X\n"
    "type WrapOpt[X: #any*] is (X val | None)\n"
    "type WrapArr[X: #any*] is Array[X val]\n"
    "type Bad[X: #any*] is Wrap[X val]\n"
    "type Bad2[X: #any*] is Id[X val]\n"
    "type Bad3[X: #any*] is Drop[X val]\n"
    "type Bad4[X: #any*] is Wrap[ToVal[X]]\n"
    "type BadLam[X: #any*] is {(ToVal[X]): None}\n"
    "type BadLam2[X: #any*] is {(X val): None}\n"
    "type BadLamDef[X: #any*] is {[M: Any #any = X val](): None}\n"
    "type DefTup[X: Any #any, Y = X val] is Y\n"
    "type Outer[Z: Any #any] is DefTup[Z]\n"
    "type DefTup2[X: Any #any, Y = ToVal[X]] is Y\n"
    "type DefIdVal[X: Any #any, Y = Id[X] val] is Y\n"
    "type ChainDef1[X: Any #any, Y = X val] is Y\n"
    "type ChainDef2[X: Any #any, Y = ChainDef1[X]] is Y\n"
    "type NestedView[U1: Boxed #read, U2: Boxed #read, X: #any*] is\n"
    "  U1->U2->X\n";

  const char* bad_uses[] = {
    "fun f(x: Tup val) => None\n",
    "fun f(x: Id[Tup] val) => None\n",
    "fun f(x: Id[(String ref, U8)] val) => None\n",
    "fun f(x: ToVal[(String ref, U8)]) => None\n",
    "fun f(x: ToVal[Tup]) => None\n",
    "fun f(x: ToVal[RecTup]) => None\n",
    "fun f(x: ToVal[Id[Id[(String ref, U8)]]]) => None\n",
    "fun f(x: ToVal[Id[V[Id[(String ref, U8)]]]]) => None\n",
    "fun f(x: ToVal[V[(String ref, U8)]]) => None\n",
    "fun f(x: WrapOpt[(String ref, U8)]) => None\n",
    "fun f(x: WrapArr[(String ref, U8)]) => None\n",
    "fun f(x: Bad[Tup]) => None\n",
    "fun f(x: Bad2[Tup]) => None\n",
    "fun f(x: Bad3[Tup]) => None\n",
    "fun f(x: Bad4[Tup]) => None\n",
    "fun f(x: BadLam[(String ref, U8)]) => None\n",
    "fun f(x: BadLam2[(String ref, U8)]) => None\n",
    "fun f(x: BadLamDef[(String ref, U8)]) => None\n",
    "fun f(x: DefTup[(String ref, U8)]) => None\n",
    "fun f(x: Outer[(String ref, U8)]) => None\n",
    "fun f(x: DefTup2[(String ref, U8)]) => None\n",
    "fun f(x: DefIdVal[(String ref, U8)]) => None\n",
    "fun f(x: ChainDef2[(String ref, U8)]) => None\n",
    "fun f(x: NestedView[Boxed val, Boxed box, (String ref, A)] val) => None\n",
    "fun f(x: RecTup val) => None\n",
    "fun f(x: Array[ToVal[(String ref, U8)]]) => None\n",
    "fun f(x: {[M: Array[ToVal[(String ref, U8)]]](M): None}) => None\n"
  };

  for(const char* use : bad_uses)
  {
    std::string src = std::string(decls) + "primitive P\n  " + use;
    SCOPED_TRACE(use);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "can't apply a capability to a tuple");
  }

  // A long chain of aliases doesn't overflow the stack or reach a limit.
  std::string chain_src =
    "type ToVal[X: #any*] is X val\n"
    "type Chain0 is (String ref, U8)\n";

  for(int i = 1; i <= 17000; i++)
  {
    chain_src += "type Chain" + std::to_string(i) + " is Chain" +
      std::to_string(i - 1) + "\n";
  }

  chain_src += "primitive P\n  fun f(x: ToVal[Chain17000]) => None\n";
  TearDown();
  SetUp();
  TEST_ERRORS_1(chain_src.c_str(), "can't apply a capability to a tuple");

  // The type argument of F0 has 2^25 elements.
  std::string double_src =
    "type Id[X: #any*] is X\n"
    "type F0[X: #any*] is Id[U8] val\n";

  for(int i = 1; i <= 25; i++)
  {
    double_src += "type F" + std::to_string(i) + "[X: #any*] is F" +
      std::to_string(i - 1) + "[(X, X)]\n";
  }

  double_src += "primitive P\n  fun f(x: F25[U8]) => None\n";
  TearDown();
  SetUp();
  DO(test_error(double_src.c_str(), "expr"));
  errormsg_t* first_err = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, first_err);
  EXPECT_NE((void*)NULL, strstr(first_err->msg,
    "this type is too complex to check"));
}


TEST_F(AliasTest, CapOnABareTypeInAnAlias)
{
  struct BadCase
  {
    const char* src;
    const char* err;
  };

  const BadCase bad_cases[] = {
    {
      "type Fn is @{()}\n"
      "type NonRecNotBare is (None | (Fn, U8))\n"
      "primitive P\n  fun f(x: NonRecNotBare iso) => None\n",
      "bare types always have 'val' capability"
    },
    {
      "type Fn is @{()}\n"
      "type NonRecNotBare is (None | (Fn, U8))\n"
      "primitive P\n  fun f(x: NonRecNotBare iso!) => None\n",
      "bare types always have 'val' capability"
    },
    {
      "type Fn is @{()}\n"
      "type NonRecNotBare is (None | (Fn, U8))\n"
      "primitive P\n  fun f(x: NonRecNotBare trn!) => None\n",
      "bare types always have 'val' capability"
    },
    {
      "type Fn is @{()}\n"
      "type BadNonRec is (None | (Fn ref, U8))\n"
      "primitive P\n  fun f(x: BadNonRec val) => None\n",
      "bare types always have 'val' capability"
    },
    {
      "type ToIso[X: #any*] is X iso\n"
      "type WrapVal[X: #any*] is ToIso[X] val\n"
      "primitive P\n  fun f[T](x: WrapVal[T]) => None\n",
      "bare types; only 'val' is allowed here"
    }
  };

  for(const BadCase& c : bad_cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(c.src, "verify", errs));
  }

  const char* ok_src =
    "type ToIso[X: #any*] is X iso\n"
    "type WrapVal[X: #any*] is ToIso[X] val\n"
    "primitive P\n"
    "  fun f[T: Any #any](x: WrapVal[T]): T val => x\n"
    "  fun g[T: String iso](x: WrapVal[T]): T val => x\n";

  TearDown();
  SetUp();
  DO(test_compile(ok_src, "verify"));
}


TEST_F(AliasTest, CapOnUnionOfDifferentTuples)
{
  // The compiler doesn't join the tuples of Apart, or those of Views.
  // WidthFirst and HeightFirst are subtypes of each other, so it joins the
  // tuples of Joined. The capability has to reach each element, joined or not.
  const char* src =
    "class A\n"
    "class B\n"
    "interface WidthFirst\n"
    "  fun area(width: U32, height: U32): U32\n"
    "interface HeightFirst\n"
    "  fun area(height: U32, width: U32): U32\n"
    "type Id[X: #any*] is X\n"
    "type Apart is ((A ref, U8) | (B iso, U8) | None)\n"
    "type Pair is ((WidthFirst ref, U8) | (HeightFirst ref, U8))\n"
    "type Joined is (Pair | None)\n"
    "type Views is ((box->A, U8) | (B, val->A) | None)\n"
    "primitive P\n"
    "  fun a(x: Apart val): ((A val, U8) | (B val, U8) | None) => x\n"
    "  fun b(x: ((A val, U8) | (B val, U8) | None)): Apart val => x\n"
    "  fun c(x: Joined val):\n"
    "    (((WidthFirst val | HeightFirst val), U8) | None) => x\n"
    "  fun d(x: Id[Joined] val): Joined val => x\n"
    "  fun e(x: Views ref): ((A ref, U8 ref) | (B ref, A ref) | None ref) =>\n"
    "    x\n"
    "  fun f(x: ((A ref, U8 ref) | (B ref, A ref) | None ref)): Views ref =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}


TEST_F(AliasTest, ModifierWithCapReachesTupleElements)
{
  const char* src =
    "class C\n"
    "type E is ((C, C) | None)\n"
    "type D is ((String ref, U8) | None)\n"
    "primitive P\n"
    "  fun f(): E iso^ => (recover C end, recover C end)\n"
    "  fun g(): ((C iso^, C iso^) | None) => f()\n"
    "  fun h(x: ((String tag, U8 tag) | None tag)): D iso! => x\n"
    "  fun i(x: ((String box, U8 box) | None box)): D trn! => x\n";

  DO(test_compile(src, "verify"));
}


TEST_F(AliasTest, CapSetOnTypeParamWithTheSameConstraint)
{
  // `A[K c] #set`, where `c` is a capability in the set, allows the same
  // capabilities for `K` as `K #set`, also if the constraint of the alias's
  // type parameter is `#set` itself.
  struct
  {
    const char* set;
    std::vector<const char*> caps;
  } sets[] =
  {
    {"#read", {"ref", "val", "box"}},
    {"#send", {"iso", "val", "tag"}},
    {"#share", {"val", "tag"}},
    {"#alias", {"ref", "val", "box", "tag"}},
    {"#any", {"iso", "trn", "ref", "val", "box", "tag"}},
    {"#send*", {"iso^", "iso", "val", "tag"}},
    {"#any*", {"iso^", "iso", "trn^", "trn", "ref", "val", "box", "tag"}}
  };

  for(const auto& set : sets)
  {
    for(const char* constraint : {"#any*", set.set})
    {
      for(const char* alias : {"X", "Id[X]", "X!", "X^", "(X | None)"})
      {
        std::string c = set.set;
        std::string arg = std::string("K ") + set.caps.back();
        std::string decls =
          "class K\n"
          "type Id[X: #any*] is X\n"
          "type A[X: " + std::string(constraint) + "] is " + alias + "\n"
          "primitive P\n"
          "  fun f[Y: A[" + arg + "] " + c + "]() => None\n"
          "  fun g() =>\n";
        std::string src = decls;

        for(const char* cap : set.caps)
          src += std::string("    f[K ") + cap + "]()\n";

        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        DO(test_compile(src.c_str(), "verify"));

        for(const char* cap : {"iso^", "iso", "trn^", "trn", "ref", "val",
          "box", "tag"})
        {
          bool allowed = false;

          for(const char* a : set.caps)
            allowed = allowed || (strcmp(a, cap) == 0);

          if(allowed)
            continue;

          src = decls + "    f[K " + cap + "]()\n";
          SCOPED_TRACE(cap);
          TearDown();
          SetUp();
          TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
        }
      }
    }
  }

  // A `!` after the set applies to it: `#send!` doesn't allow an iso.
  for(const char* type : {"Id[K] #send!", "Id[Id[K]] #send!", "Id[K] #any!"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src = std::string("class K\ntype Id[X: #any*] is X\n"
      "primitive P\n  fun f[A: ") + type + "]() => None\n"
      "  fun g() => f[K iso]()\n";
    TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
  }

  // The set can also be in a lambda type in an alias.
  TearDown();
  SetUp();
  DO(test_compile(
    "class K\n"
    "type Id[X: #any*] is X\n"
    "type L[X: #any*] is {[A: Id[X] #send*](): None}\n"
    "type M[X: #any*] is {[A: Hat[X] #send*](): None}\n"
    "type Hat[X: #any*] is X^\n"
    "type AnyStar[X: Any #any] is {[A: Id[X] #any*](): None}\n"
    "type Two[X: #send] is {[A: One[X] #send](): None}\n"
    "type One[X: #send] is X\n"
    "primitive P\n"
    "  fun f(l: L[K], m: M[K]) => l[K iso^](); l[K val](); m[K iso^]()\n"
    "  fun g(a: AnyStar[K], t: Two[K val]) => a[K iso^](); t[K iso]()\n",
    "verify"));

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "class K\n"
    "type Id[X: #any*] is X\n"
    "type L[X: #any*] is {[A: Id[X] #send*](): None}\n"
    "primitive P\n"
    "  fun f(l: L[K]) => l[K ref]()\n",
    "type argument is outside its constraint");
}


TEST_F(AliasTest, TypeParamWithACapSetFromAnAliasAsATypeArgument)
{
  // In the lambda type, A is at most the constraint of X with the set. So it
  // can be a type argument for a type parameter with a constraint.
  struct
  {
    const char* constraint;
    const char* set;
    const char* need;
    bool good;
  } cases[] =
  {
    {"Any #any", "#any", "Any #any", true},
    {"Any #any", "#read", "Any #any", true},
    {"Any #any", "#read", "Any #read", true},
    {"Any #any", "#send", "Any #send", true},
    {"Any #any", "#share", "Any #alias", true},
    {"Any #read", "#read", "Any #read", true},
    {"T1 #any", "#read", "T1 #read", true},
    {"Any val", "#read", "Any #read", true},

    {"Any #any", "#any", "Any #read", false},
    {"Any val", "#read", "Any val", false},
    {"Any #any", "#read", "T1 #read", false},
    {"T1 #any", "#read", "T2 #read", false}
  };

  for(const auto& c : cases)
  {
    for(const char* type : {"Id[X]", "Id[Id[X]]", "Id[X!]"})
    {
      std::string src = std::string(
        "trait T1\n"
        "trait T2\n"
        "type Id[X: #any*] is X\n"
        "class Need[A: ") + c.need + "]\n"
        "type L[X: " + c.constraint + "] is {[A: " + type + " " + c.set +
        "](Need[A]): None}\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.good)
        DO(test_compile(src.c_str(), "verify"));
      else
        TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
    }
  }
}


TEST_F(AliasTest, TypeParamWithACapSetFromAnAliasThatChangesAgain)
{
  // `rest` is what follows `type L`.
  struct
  {
    const char* rest;
    bool good;
  } cases[] =
  {
    {"[X: Any iso] is {[A: Id[X] #read](Need[A val]): None}", true},
    {"[X: Any iso] is {[A: Id[X] #read](Need[box->A]): None}", true},
    {"[X: T1] is {[A: Id[X] #send](Need[A val]): None}", true},

    // The type argument for X can be a T1 that isn't a T2.
    {"[X: (T1 ref | T2 val)] is {[A: Id[X] #send](Need2[A box]): None}",
      false},

    // A can be an iso^.
    {"[X: Any #any] is {[A: Id[X] #send*](Need[A]): None}", false},
    {"[X: Any #any] is {[A: X #send*](Need[A]): None}", false},

    // X can be a val while A is a ref.
    {"[X: Cmp[X] #any] is {[A: Id[X] #read](NeedCmp[A]): None}", false},
    {"[X: Any #any] is {[A: Id[X] #read](Same[X, A]): None}", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "trait T1\n"
      "trait T2\n"
      "interface Cmp[A]\n"
      "  fun box c(a: box->A): U8\n"
      "type Id[X: #any*] is X\n"
      "class Need[A: Any #any]\n"
      "class Need2[A: T2 #any]\n"
      "class NeedCmp[A: Cmp[A] #read]\n"
      "class Same[X: Any #any, A: X]\n"
      "type L") + c.rest + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.good)
      DO(test_compile(src.c_str(), "verify"));
    else
      TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
  }
}


TEST_F(AliasTest, TuplesThatOnlyTheCapabilityMakesEqual)
{
  const char* src =
    "type Id[X: #any*] is X\n"
    "type Two is ((String ref, U8) | (String val, U8))\n"
    "type Q[X, Y] is (X | Y)\n"
    "type QF is Q[(String ref, U8), (String val, U8)]\n"
    "primitive P\n"
    "  fun a(x: Two box): (String box, U8 box) => x\n"
    "  fun b(x: QF box): (String box, U8 box) => x\n"
    "  fun c(x: Id[QF] box): QF box => x\n"
    "  fun d(x: Q[(String ref, U8), (String val, U8)] box): Two box => x\n";

  DO(test_compile(src, "verify"));
}

// To know how many choices an intersection has, the compiler measures what each
// alias stands for, and its type arguments. Here, that leads back to the alias.
TEST_F(AliasTest, IntersectionWithARecursiveAliasAsItsOwnTypeArgument)
{
  const char* aliases[] =
  {
    "type E[X] is GI[X]\n"
    "type T is (IA | E[T])\n",

    // An alias around the type argument.
    "type E[X] is GI[X]\n"
    "type F[X] is X\n"
    "type T is (IA | E[F[T]])\n",

    // Two aliases that name each other.
    "type E[X] is GI[X]\n"
    "type G is (IA | E[T])\n"
    "type T is (IA | E[G])\n",

    // An alias for a union.
    "type E[X] is (GI[X] | IA)\n"
    "type T is (IA | E[T])\n",

    // An alias that isn't recursive without the type argument.
    "type E[X] is GI[X]\n"
    "type T is (IA | E[(T | U8)])\n"
  };

  for(const char* a : aliases)
  {
    std::string src = std::string(a) +
      "interface GI[X]\n"
      "  fun gi(x: X)\n"
      "interface IA\n"
      "  fun ia()\n"
      "interface Foo\n"
      "  fun foo()\n"
      "trait Base\n"
      "  fun g[A: (T & Foo ref)](a: A)\n"
      "class K is Base\n"
      "  fun g[A: ((IA ref & Foo ref) | (GI[" +
        (strstr(a, "F[T]") ? "F[T]" : strstr(a, "E[G]") ? "G" :
          strstr(a, "| U8") ? "(T | U8)" : "T") + "] ref & Foo ref))](a: A)\n"
      "  =>\n"
      "    None\n"
      "primitive P\n"
      "  fun f[A: (T & Foo ref)](a: A): (IA ref | GI[Any] ref | Foo ref) =>\n"
      "    a\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(AliasTest, IftypeLeavingThisViewpointSubtypesAndPrimitiveCaps)
{
  // A `this->` type leaving an iftype into the same method remains the
  // method's own `this`, so return subtyping terminates. Through a val, the
  // field is a val for each capability of `this`.
  const char* src =
    "class Cell\n"
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "interface I[R: Any #any*]\n"
    "  fun box get(): R\n"
    "class Holder\n"
    "  fun box f[X: Any #any](x: X): (I[this->Cell ref] ref | None) =>\n"
    "    iftype X <: I[this->Cell ref] ref then x else None end\n"
    "primitive Prim\n"
    "  fun box g[X: Any #any](x: X): (Cell val | None) =>\n"
    "    let y =\n"
    "      iftype X <: I[Boxed[this->Cell ref] val] val then x else None end\n"
    "    match y\n"
    "    | let i: I[Boxed[this->Cell ref] val] val =>\n"
    "      recover val let c = i.get().f; let d = c; d end\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, ViewpointPossibleCapsWithThisInViewContext)
{
  const char* src =
    "class Cell\n"
    "class Pair[X, Y]\n"
    "  var p: (X, Y)\n"
    "  new create(p': (X, Y)) => p = consume p'\n"
    "class Holder\n"
    "  fun box f(make: {(): Pair[Cell ref, this->Cell ref] iso^} val) =>\n"
    "    let elem = (make()).p._1\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* elem_type = type_of("elem");
  ASSERT_NE((void*)NULL, elem_type);
  ASSERT_EQ(TK_ARROW, ast_id(elem_type));
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(elem_type));

  // When this = ref, sibling is Cell ref (always non-sendable), so iso^
  // downgrades to val and val->Cell ref is only val (never iso^).
  token_id ref_caps[CAP_SPLIT_MAX];
  token_id ref_ephs[CAP_SPLIT_MAX];
  int ref_count = 0;
  ast_t* this_ref = ast_from(elem_type, TK_REF);
  ast_t* through_ref = viewpoint_replacethis(elem_type, this_ref, true, &opt);
  ast_free_unattached(this_ref);
  ASSERT_TRUE(viewpoint_possible_caps(through_ref, ref_caps, ref_ephs,
    &ref_count, &opt));
  ast_free_unattached(through_ref);
  ASSERT_EQ(1, ref_count);
  ASSERT_EQ(TK_VAL, ref_caps[0]);

  // When this = val, sibling is Cell val (sendable), so iso^ is not downgraded
  // and the aliased local's capability is only iso (not val).
  token_id val_caps[CAP_SPLIT_MAX];
  token_id val_ephs[CAP_SPLIT_MAX];
  int val_count = 0;
  ast_t* this_val = ast_from(elem_type, TK_VAL);
  ast_t* through_val = viewpoint_replacethis(elem_type, this_val, true, &opt);
  ast_free_unattached(this_val);
  ASSERT_TRUE(viewpoint_possible_caps(through_val, val_caps, val_ephs,
    &val_count, &opt));
  ast_free_unattached(through_val);
  ASSERT_EQ(1, val_count);
  ASSERT_EQ(TK_ISO, val_caps[0]);
  ASSERT_EQ(TK_NONE, val_ephs[0]);

  // With `this` on both sides and a non-sendable tuple sibling (Cell ref),
  // trn^ downgrades to val when `this` is ref, leaving only val and box.
  const char* split_src =
    "class Cell\n"
    "class Pair[X, Y]\n"
    "  var p: (X, Y)\n"
    "  new create(p': (X, Y)) => p = consume p'\n"
    "class Holder\n"
    "  fun box f(\n"
    "    make: {(): this->Pair[this->Cell ref, Cell ref] trn^} val)\n"
    "  =>\n"
    "    let elem2 = (make()).p._1\n"
    "    None\n";

  TearDown();
  SetUp();
  TEST_COMPILE(split_src);

  ast_t* elem2_type = type_of("elem2");
  ASSERT_NE((void*)NULL, elem2_type);
  ASSERT_EQ(TK_ARROW, ast_id(elem2_type));
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(elem2_type));

  token_id split_caps[CAP_SPLIT_MAX];
  token_id split_ephs[CAP_SPLIT_MAX];
  int split_count = 0;
  ASSERT_TRUE(viewpoint_possible_caps(elem2_type, split_caps, split_ephs,
    &split_count, &opt));
  ASSERT_GT(split_count, 0);

  for(int i = 0; i < split_count; i++)
  {
    ASSERT_TRUE((split_caps[i] == TK_VAL) || (split_caps[i] == TK_BOX))
      << "unexpected cap " << split_caps[i];
  }
}

TEST_F(AliasTest, ViewpointEmptyJointSplitAndRecoverWithNullPos)
{
  const char* src =
    "class Boxed\n"
    "primitive P\n"
    "  fun f[T: Boxed #read, A: T](s: {(): T->A} val) =>\n"
    "    iftype T <: (Boxed val | Boxed box) then\n"
    "      iftype A <: Boxed ref then\n"
    "        let dead_arrow: T->A = s()\n"
    "        None\n"
    "      end\n"
    "    end\n";

  TEST_COMPILE(src);

  ast_t* arrow = type_of("dead_arrow");
  ASSERT_NE((void*)NULL, arrow);
  ASSERT_EQ(TK_ARROW, ast_id(arrow));

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  ASSERT_TRUE(viewpoint_possible_caps(arrow, caps, ephs, &count, &opt));
  ASSERT_EQ(0, count);

  ast_t* recovered = recover_type(arrow, TK_ISO, NULL, &opt);
  ASSERT_NE((void*)NULL, recovered);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(recovered));
  ASSERT_EQ(TK_ISO, type_cap(recovered));
  ast_free_unattached(recovered);
}

TEST_F(AliasTest, RecoverUnionAndOpenableArrowsInsideIntersection)
{
  const char* src =
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "trait I4\n"
    "class Boxed\n"
    "type ReadBox is Boxed box\n"
    "type RecKeep is (None | Array[RecKeep] val)\n"
    "primitive P\n"
    "  fun f[T: Boxed #read, A: I1 ref, B: I2 box, C: I1 #any](\n"
    "    ta: trn->A, tb: trn->B, t: T, i12: (I1 ref & I2 ref),\n"
    "    v3: T->I3 box, v4: T->I4 box, rb: ReadBox, c: C,\n"
    "    arr_rec: Array[box->RecKeep] val, n: U8)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* ta = type_of("ta");
  ast_t* tb = type_of("tb");
  ast_t* t = type_of("t");
  ast_t* i12 = type_of("i12");
  ast_t* v3 = type_of("v3");
  ast_t* v4 = type_of("v4");
  ast_t* rb = type_of("rb");
  ast_t* c = type_of("c");
  ast_t* arr_rec = type_of("arr_rec");
  ast_t* n = type_of("n");

  // 1. Build (((trn->A | trn->B) & (trn->B | trn->A)), U8): trn->A lifts to
  // iso^ on its own while trn->B lifts to val, so recovering the intersection
  // as a whole yields val on every branch.
  ast_t* u1 = ast_from(ta, TK_UNIONTYPE);
  ast_append(u1, ast_dup(ta));
  ast_append(u1, ast_dup(tb));
  ast_t* u2 = ast_from(tb, TK_UNIONTYPE);
  ast_append(u2, ast_dup(tb));
  ast_append(u2, ast_dup(ta));
  ast_t* isect = ast_from(ta, TK_ISECTTYPE);
  ast_append(isect, u1);
  ast_append(isect, u2);
  ast_t* tup = ast_from(ta, TK_TUPLETYPE);
  ast_append(tup, isect);
  ast_append(tup, ast_dup(n));

  ast_t* recovered = recover_type(tup, TK_NONE, ta, &opt);
  ASSERT_NE((void*)NULL, recovered);
  ast_t* r_isect = ast_child(recovered);
  ASSERT_EQ(TK_ISECTTYPE, ast_id(r_isect));
  ast_t* r_u1 = ast_child(r_isect);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(r_u1));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(r_u1)));
  ASSERT_EQ(TK_VAL, type_cap(ast_child(r_u1)));
  ast_free_unattached(recovered);
  ast_free_unattached(tup);

  // 2. Build an un-opened TK_ARROW T->(I1 ref & I2 ref) inside a union and as
  // the second member of an intersection so opening runs after an unchanged
  // prefix member.
  ast_t* unopened = ast_from(t, TK_ARROW);
  ast_append(unopened, ast_dup(t));
  ast_append(unopened, ast_dup(i12));
  ASSERT_EQ(TK_ARROW, ast_id(unopened));

  ast_t* open_u = ast_from(unopened, TK_UNIONTYPE);
  ast_append(open_u, ast_dup(unopened));
  ast_append(open_u, ast_dup(v3));
  ast_t* open_isect = ast_from(unopened, TK_ISECTTYPE);
  ast_append(open_isect, open_u);
  ast_append(open_isect, ast_dup(v4));

  ast_t* r_open = recover_type(open_isect, TK_VAL, t, &opt);
  ASSERT_NE((void*)NULL, r_open);
  ASSERT_EQ(TK_ISECTTYPE, ast_id(r_open));
  ast_t* r_open_u = ast_child(r_open);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(r_open_u));
  ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_child(r_open_u)));
  ast_free_unattached(r_open);
  ast_free_unattached(open_isect);

  ast_t* prefix_isect = ast_from(v3, TK_ISECTTYPE);
  ast_append(prefix_isect, ast_dup(v3));
  ast_append(prefix_isect, ast_dup(unopened));
  ast_t* r_prefix = recover_type(prefix_isect, TK_VAL, t, &opt);
  ASSERT_NE((void*)NULL, r_prefix);
  ASSERT_EQ(TK_ISECTTYPE, ast_id(r_prefix));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(r_prefix)));
  ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(r_prefix, 1)));
  ast_free_unattached(r_prefix);
  ast_free_unattached(prefix_isect);
  ast_free_unattached(unopened);

  // 3. Default recover on an openable alias-left arrow ReadBox->C whose
  // opened form is unchanged preserves the original TK_TYPEALIASREF left side.
  ast_t* alias_arrow = ast_from(rb, TK_ARROW);
  ast_append(alias_arrow, ast_dup(rb));
  ast_append(alias_arrow, ast_dup(c));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(alias_arrow)));

  ast_t* r_kept = recover_type(alias_arrow, TK_NONE, rb, &opt);
  ASSERT_NE((void*)NULL, r_kept);
  ASSERT_EQ(TK_ARROW, ast_id(r_kept));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(r_kept)));
  ast_free_unattached(r_kept);
  ast_free_unattached(alias_arrow);

  // 4. Explicit recover val on an un-opened box->RecKeep preserves the
  // recursive alias RecKeep without unfolding it.
  ast_t* rec_arrow = ast_child(ast_childidx(arr_rec, 2));
  ASSERT_NE((void*)NULL, rec_arrow);
  ASSERT_EQ(TK_ARROW, ast_id(rec_arrow));
  ast_t* r_rec = recover_type(rec_arrow, TK_VAL, rec_arrow, &opt);
  ASSERT_NE((void*)NULL, r_rec);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(r_rec));
  ast_free_unattached(r_rec);
}

TEST_F(AliasTest, RecoverUncompactedBareNominalAndTupleIsectBranches)
{
  const char* src =
    "class Boxed\n"
    "class Other\n"
    "class Cell\n"
    "trait I1\n"
    "trait I2\n"
    "primitive P\n"
    "  fun f[U: (Boxed #read & Other #read), A: Any ref](\n"
    "    u: U, bare: @{()}, a: A, c: Cell ref, i1: I1 ref, i2: I2 box,\n"
    "    n: U8)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* u_type = type_of("u");
  ast_t* bare_type = type_of("bare");
  ast_t* a_type = type_of("a");
  ast_t* c_type = type_of("c");
  ast_t* i1_type = type_of("i1");
  ast_t* i2_type = type_of("i2");
  ast_t* n_type = type_of("n");

  // 1. Recovering U->@{()} to iso fails even when U is unsatisfiable.
  ast_t* bare_arrow = ast_from(u_type, TK_ARROW);
  ast_append(bare_arrow, ast_dup(u_type));
  ast_append(bare_arrow, ast_dup(bare_type));
  ast_t* bad_bare = recover_type(bare_arrow, TK_ISO, NULL, &opt);
  ASSERT_EQ((void*)NULL, bad_bare);
  ast_t* ok_bare = recover_type(bare_arrow, TK_VAL, NULL, &opt);
  ASSERT_NE((void*)NULL, ok_bare);
  ast_free_unattached(ok_bare);
  ast_free_unattached(bare_arrow);

  // 2. A alone can instantiate to a tuple so iso lift fails, whereas
  // (A & Cell ref) cannot instantiate to a tuple and lifts to iso.
  ast_t* bad_a = recover_type(a_type, TK_ISO, a_type, &opt);
  ASSERT_EQ((void*)NULL, bad_a);
  ast_t* narrow_isect = ast_from(a_type, TK_ISECTTYPE);
  ast_append(narrow_isect, ast_dup(a_type));
  ast_append(narrow_isect, ast_dup(c_type));
  ast_t* ok_narrow = recover_type(narrow_isect, TK_ISO, a_type, &opt);
  ASSERT_NE((void*)NULL, ok_narrow);
  ast_free_unattached(ok_narrow);
  ast_free_unattached(narrow_isect);

  // 3. (trn->A & trn->Cell ref) cannot instantiate to a tuple, so it lifts
  // to iso.
  ast_t* trn_a = ast_from(a_type, TK_ARROW);
  ast_append(trn_a, ast_from(a_type, TK_TRN));
  ast_append(trn_a, ast_dup(a_type));
  ast_t* trn_c = ast_from(c_type, TK_ARROW);
  ast_append(trn_c, ast_from(c_type, TK_TRN));
  ast_append(trn_c, ast_dup(c_type));
  ast_t* vp_isect = ast_from(a_type, TK_ISECTTYPE);
  ast_append(vp_isect, trn_a);
  ast_append(vp_isect, trn_c);
  ast_t* ok_vp = recover_type(vp_isect, TK_ISO, a_type, &opt);
  ASSERT_NE((void*)NULL, ok_vp);
  ast_free_unattached(ok_vp);
  ast_free_unattached(vp_isect);

  // 4. A tuple element intersection mixing mutable lift (I1 ref) and
  // immutable lift (I2 box) cannot be recovered under default recover.
  ast_t* mixed_isect = ast_from(i1_type, TK_ISECTTYPE);
  ast_append(mixed_isect, ast_dup(i1_type));
  ast_append(mixed_isect, ast_dup(i2_type));
  ast_t* mixed_tuple = ast_from(i1_type, TK_TUPLETYPE);
  ast_append(mixed_tuple, mixed_isect);
  ast_append(mixed_tuple, ast_dup(n_type));
  ast_t* bad_mixed = recover_type(mixed_tuple, TK_NONE, i1_type, &opt);
  ASSERT_EQ((void*)NULL, bad_mixed);
  ast_free_unattached(mixed_tuple);

  // 5. Un-opened tuple target under an arrow: lifting trn->(Cell ref, Cell ref)
  // to iso fails when tuple targets are checked, while an unsatisfiable
  // U->(Cell ref, Cell ref) skips the tuple-target lift check and recovers
  // each element to iso^.
  ast_t* pair_ref = ast_from(c_type, TK_TUPLETYPE);
  ast_append(pair_ref, ast_dup(c_type));
  ast_append(pair_ref, ast_dup(c_type));
  ast_t* trn_pair = ast_from(c_type, TK_ARROW);
  ast_append(trn_pair, ast_from(c_type, TK_TRN));
  ast_append(trn_pair, ast_dup(pair_ref));
  ast_t* bad_tup = recover_type(trn_pair, TK_ISO, c_type, &opt);
  ASSERT_EQ((void*)NULL, bad_tup);
  ast_free_unattached(trn_pair);

  ast_t* unsat_pair = ast_from(u_type, TK_ARROW);
  ast_append(unsat_pair, ast_dup(u_type));
  ast_append(unsat_pair, pair_ref);
  ast_t* ok_tup = recover_type(unsat_pair, TK_ISO, u_type, &opt);
  ASSERT_NE((void*)NULL, ok_tup);
  ASSERT_EQ(TK_TUPLETYPE, ast_id(ok_tup));
  ASSERT_EQ(TK_ISO, type_cap(ast_child(ok_tup)));
  ASSERT_EQ(TK_ISO, type_cap(ast_childidx(ok_tup, 1)));
  ast_free_unattached(ok_tup);
  ast_free_unattached(unsat_pair);
}

TEST_F(AliasTest, RecoverZeroInstantiationsFromUnsatViewCtxAndAlias)
{
  const char* src =
    "class Cell\n"
    "class Boxed\n"
    "class Other\n"
    "class Wrap[X]\n"
    "class Pair[X, Y]\n"
    "  var p: (X, Y)\n"
    "  new create(p': (X, Y)) => p = consume p'\n"
    "type UnsatAlias[U: (Boxed #read & Other #read)] is Wrap[U] ref\n"
    "primitive P\n"
    "  fun f[U: (Boxed #read & Other #read), X: Any #any,\n"
    "    T: Pair[Cell ref, X] #any](make: {(): T^} val, u: U,\n"
    "    ua: UnsatAlias[U])\n"
    "  =>\n"
    "    iftype T <: (Pair[Cell ref, X] iso | Pair[Cell ref, X] box) then\n"
    "      let elem = (make()).p._1\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);

  ast_t* elem = type_of("elem");
  ast_t* u_type = type_of("u");
  ast_t* ua_type = type_of("ua");
  ASSERT_NE((void*)NULL, elem);
  ASSERT_EQ(TK_ARROW, ast_id(elem));
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(elem));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ua_type));

  // Control: with satisfiable X in the view context, recover iso fails.
  ASSERT_EQ((void*)NULL, recover_type(elem, TK_ISO, NULL, &opt));

  // Replace the sibling inside view_ctx with U (unsatisfiable) while T and
  // Cell ref stay satisfiable: recover iso succeeds.
  ast_t* with_u = ast_dup(elem);
  ast_t* seg = ast_childidx(ast_arrow_view_ctx(with_u), 1);
  ast_t* sibs = ast_childidx(seg, 1);
  ast_t* sib = ast_child(sibs);
  ast_replace(&sib, ast_dup(u_type));
  ast_t* r_u = recover_type(with_u, TK_ISO, NULL, &opt);
  ASSERT_NE((void*)NULL, r_u);
  ASSERT_EQ(TK_NOMINAL, ast_id(r_u));
  ASSERT_EQ(TK_ISO, type_cap(r_u));
  ast_free_unattached(r_u);
  ast_free_unattached(with_u);

  // Replace the sibling inside view_ctx with UnsatAlias[U] (a TK_TYPEALIASREF
  // wrapping U): recover iso succeeds.
  ast_t* with_ua = ast_dup(elem);
  seg = ast_childidx(ast_arrow_view_ctx(with_ua), 1);
  sibs = ast_childidx(seg, 1);
  sib = ast_child(sibs);
  ast_replace(&sib, ast_dup(ua_type));
  ast_t* r_ua = recover_type(with_ua, TK_ISO, NULL, &opt);
  ASSERT_NE((void*)NULL, r_ua);
  ASSERT_EQ(TK_NOMINAL, ast_id(r_ua));
  ASSERT_EQ(TK_ISO, type_cap(r_ua));
  ast_free_unattached(r_ua);
  ast_free_unattached(with_ua);
}

TEST_F(AliasTest, ViewpointPossibleCapsOverDagAliasInBoundedTime)
{
  std::string src =
    "trait T1\n"
    "trait T2\n"
    "class Boxed\n"
    "type B0[T: Boxed #read] is (T->T1 ref & T->T2 ref)\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string prev = "B" + std::to_string(i - 1) + "[T]";
    src += "type B" + std::to_string(i) + "[T: Boxed #read] is (" +
      prev + " & " + prev + ")\n";
  }

  src +=
    "primitive P\n"
    "  fun f[T: Boxed #read](x: B40[T]) => None\n";

  TEST_COMPILE(src.c_str());

  ast_t* x_type = type_of("x");
  ASSERT_NE((void*)NULL, x_type);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(x_type));

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  ASSERT_TRUE(viewpoint_possible_caps(x_type, caps, ephs, &count, &opt));
  ASSERT_EQ(3, count);
}

TEST_F(AliasTest, ViewpointCorrelationSplitBudgetExhaustionFallback)
{
  // Use 3 capabilities (iso | trn | box) so VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX
  // is not divisible by the per-copy split count, exercising mid-split abort
  // as well as budget exhaustion on subsequent copies.
  const char* src =
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "primitive P\n"
    "  fun f[K: Boxed[K] #any](mk: {(): K^} val) =>\n"
    "    iftype K <: (Boxed[K] iso | Boxed[K] trn | Boxed[K] box) then\n"
    "      let corr_k = (mk()).f\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);

  ast_t* corr_k = type_of("corr_k");
  ASSERT_NE((void*)NULL, corr_k);
  ASSERT_EQ(TK_ARROW, ast_id(corr_k));

  // Small union stays within VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX: each K^->K
  // correlates (iso^, trn^, box), excluding TK_TAG.
  ast_t* u_small = ast_from(corr_k, TK_UNIONTYPE);

  for(int i = 0; i < 4; i++)
    ast_append(u_small, ast_dup(corr_k));

  token_id small_caps[CAP_SPLIT_MAX];
  token_id small_ephs[CAP_SPLIT_MAX];
  int small_count = 0;
  ASSERT_TRUE(viewpoint_possible_caps(u_small, small_caps, small_ephs,
    &small_count, &opt));
  bool small_has_tag = false;

  for(int i = 0; i < small_count; i++)
  {
    if(small_caps[i] == TK_TAG)
      small_has_tag = true;
  }

  ASSERT_FALSE(small_has_tag);
  ast_free_unattached(u_small);

  // Large union exceeds VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX: trailing copies
  // fall back to uncorrelated caps (box->iso = tag).
  ast_t* u_big = ast_from(corr_k, TK_UNIONTYPE);

  for(int i = 0; i < (VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX / 3) + 2; i++)
    ast_append(u_big, ast_dup(corr_k));

  token_id big_caps[CAP_SPLIT_MAX];
  token_id big_ephs[CAP_SPLIT_MAX];
  int big_count = 0;
  ASSERT_TRUE(viewpoint_possible_caps(u_big, big_caps, big_ephs,
    &big_count, &opt));
  bool big_has_tag = false;

  for(int i = 0; i < big_count; i++)
  {
    if(big_caps[i] == TK_TAG)
      big_has_tag = true;
  }

  ASSERT_TRUE(big_has_tag);
  ast_free_unattached(u_big);
}

TEST_F(AliasTest, PendingAliasCapsetUpperBoundsValid)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type Any8[X: #any*] is X\n"
    "type U is (T1 ref | T2 val)\n"
    "class NeedAny[A: Any #any]\n"
    "class NeedAnyStar[A: Any #any*]\n"
    "class NeedSend[A: Any #send]\n"
    "class NeedSendStar[A: Any #send*]\n"
    "class NeedT12Read[A: (T1 #read | T2 #read)]\n"
    "class NeedT12Box[A: (T1 box | T2 box)]\n"
    "class NeedShare[A: Any #share]\n"
    "class NeedIsect[A: (T1 #read & T2 #read)]\n"
    "class NeedIsoStar[A: Any #send*]\n"
    "class NeedTag[A: Any tag]\n"
    "class SameBox[X: Any box, A: X]\n"
    "class CheckSub[Super: Any #any, Sub: Super]\n"
    "type LRead[X: Any #any] is {[A: X #read](NeedAny[A]): None}\n"
    "type LAny8Star[X: Any #any] is {[A: Any8[X] #any*](NeedAnyStar[A]): None}\n"
    "type LSendStar[X: Any #any] is {[A: X #send*](NeedSendStar[A], NeedSendStar[A^]): None}\n"
    "type LSendStarBang[X: Any #any] is {[A: Any8[X] #send*!](NeedSend[A]): None}\n"
    "type LUnionRead[X: U] is {[A: X #read](NeedT12Read[A]): None}\n"
    "type LUnionBox[X: (T1 ref | T2 val)] is {[A: X #send](NeedT12Box[A box]): None}\n"
    "type LUnionView[X: (T1 ref | T2 val)] is {[A: X #send](NeedShare[box->A]): None}\n"
    "type LIsect[X: (T1 ref & T2 ref)] is {[A: X #read](NeedIsect[A]): None}\n"
    "type LChained[X: Any #any] is {[A: X #read, B: A](NeedAny[B]): None}\n"
    "type LConvEph[X: Any #any] is {[A: X #send](NeedIsoStar[A iso^], NeedTag[A iso!]): None}\n"
    "type LSameBox[X: Any box] is {[A: X #send](SameBox[X, A box]): None}\n"
    "type RetRead[X: Any #any] is {[A: X #read](A): A}\n"
    "type RetBox[X: Any #any] is {[A: X #read](A): X box}\n"
    "type RetSend[X: Any tag] is {[A: X #send](A): A}\n"
    "type RetTag[X: Any tag] is {[A: X #send](A): X}\n"
    "type SubPending[X: Any #any] is {[A: X #read](A): None}\n"
    "type SuperPending[X: Any #any] is {[A: X #any](A): None}\n"
    "type CheckReadToBox[X: Any #any] is CheckSub[RetBox[X], RetRead[X]]\n"
    "type CheckSendToTag[X: Any tag] is CheckSub[RetTag[X], RetSend[X]]\n"
    "type CheckPendingSub[X: Any #any] is CheckSub[SubPending[X], SuperPending[X]]\n"
    "primitive P\n"
    "  fun read_to_box(f: RetRead[T1 ref]): RetBox[T1 ref] => f\n"
    "  fun send_to_tag(f: RetSend[T1 tag]): RetTag[T1 tag] => f\n"
    "  fun pending_sub(f: SuperPending[T1 ref]): SubPending[T1 ref] => f\n"
    "  fun send_star_bang(f: LSendStarBang[T1 ref]) => None\n";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, PendingAliasCapsetUpperBoundsInvalid)
{
  const char* cases[] = {
    // X #any is independent of X's capability.
    "class Same[X: Any #any, A: X]\n"
    "type L[X: Any #any] is {[A: X #any](Same[X, A]): None}\n",

    // X #read is also independent of X's capability.
    "class Same[X: Any #any, A: X]\n"
    "type L[X: Any #any] is {[A: X #read](Same[X, A]): None}\n",

    // Chained B: A where A: X #read must still step through the pending capset.
    "class Same[X: Any #any, B: X]\n"
    "type L[X: Any #any] is {[A: X #read, B: A](Same[X, B]): None}\n",

    // Intersection narrowing (X #read & Any val) must keep pending origin.
    "class Same[X: Any #any, A: X]\n"
    "type L[X: Any #any] is {[A: (X #read & Any val)](Same[X, A]): None}\n",

    // Pending capset has no lower bound: Same[A, X] must be rejected.
    "class Same[A: Any #any, B: A]\n"
    "type L[X: Any #any] is {[A: X #any](Same[A, X]): None}\n",

    // Warm the subtype cache with Same[X, X] before checking Same[X, A].
    "class Same[X: Any #any, A: X]\n"
    "type L[X: Any #any] is {[A: X #any](Same[X, X], Same[X, A]): None}\n",

    // Under CHECK_CAP_EQ, #read is not in constraint box and #send is not in tag.
    "class Same[X: Any #any, A: X]\n"
    "type L[X: Any #any] is {[A: X #read](Same[X box, A]): None}\n",

    "class Same[X: Any tag, A: X]\n"
    "type L[X: Any tag] is {[A: X #send](Same[X, A]): None}\n",

    // Reversed pending capset subtyping and invalid CHECK_CAP_SUB while X is pending.
    "class CheckSub[Super: Any #any, Sub: Super]\n"
    "type SubPending[X: Any #any] is {[A: X #read](A): None}\n"
    "type SuperPending[X: Any #any] is {[A: X #any](A): None}\n"
    "type Bad[X: Any #any] is CheckSub[SuperPending[X], SubPending[X]]\n",

    "class CheckSub[Super: Any #any, Sub: Super]\n"
    "type RetRead[X: Any #any] is {[A: X #read](A): A}\n"
    "type RetRef[X: Any #any] is {[A: X #read](A): X ref}\n"
    "type Bad[X: Any #any] is CheckSub[RetRef[X], RetRead[X]]\n",

    // A box / box->A after X #send must keep T1 from X's union constraint.
    "trait T1\n"
    "trait T2\n"
    "class Need2[A: T2 box]\n"
    "type L[X: (T1 ref | T2 val)] is {[A: X #send](Need2[A box]): None}\n",

    "trait T1\n"
    "trait T2\n"
    "class Need2[A: T2 #share]\n"
    "type L[X: (T1 ref | T2 val)] is {[A: X #send](Need2[box->A]): None}\n",

    // Ephemeral #send* must not satisfy non-ephemeral #send.
    "class NeedSend[A: Any #send]\n"
    "type L[X: Any #any] is {[A: X #send*](NeedSend[A]): None}\n",

    // Post-conversion ^ on A iso^ is rejected by non-ephemeral Any iso.
    "class NeedIso[A: Any iso]\n"
    "type L[X: Any #any] is {[A: X #send](NeedIso[A iso^]): None}\n",

    // Post-conversion aliasing on A iso! produces tag, not iso.
    "class NeedIso[A: Any iso]\n"
    "type L[X: Any #any] is {[A: X #send](NeedIso[A iso!]): None}\n",

    // Recorded changes on A: X #send do not match X's independent capability.
    "class Same[X: Any #any, A: X]\n"
    "type L[X: Any #any] is {[A: X #send](Same[X, A box]): None}\n",

    "class Same[X: Any #any, A: X]\n"
    "type L[X: Any #any] is {[A: X #send](Same[X, box->A]): None}\n",

    // Double aliasing through chained B: A!, C: B! must not drop T2 ref.
    "trait T1\n"
    "trait T2\n"
    "class Need1[Z: T1 #send]\n"
    "type L[X: (T1 #send* | T2 ref)] is {[A: X #send*, B: A!, C: B!](Need1[C]): None}\n",

    // Viewpoint pair-splitting must not correlate A: X #read with X.
    "class Foo\n"
    "  var x: U32 = 0\n"
    "class CheckSub[Super: Any #any, Sub: Super]\n"
    "type Bad[X: Foo #read] is {[A: X #read](CheckSub[A, X->A]): None}\n",
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "type argument is outside its constraint");
  }
}

TEST_F(AliasTest, AliasLambdaConstructableFromAliasArgValid)
{
  const char* src =
    "interface val Make\n"
    "  new val create()\n"
    "class val Impl\n"
    "  new val create() => None\n"
    "class K\n"
    "class val Box[T: Any val]\n"
    "interface I\n"
    "type UI is (I ref | I val)\n"
    "type AliasWrap[T: Any #any] is T\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "type Wrap[V: Any val] is Creator[V]\n"
    "type CompAlias[Z: Any val] is {[Y: AliasWrap[Z]](): Y} val\n"
    "type CompUnion[Z: Any val] is {[Y: (Z | Z)](): Y} val\n"
    "type L[X] is {[A: X #read](A): U8} val\n"
    "type LVal[X: Any #any] is {[Y: X val](Y): U8} val\n"
    "type Outer[Z: Any val] is {[W: Any val](): {[Y: Z](): Y} val} val\n"
    "type OuterChain[Z: Any val] is {[W: Z](): {[Y: W](): Y} val} val\n"
    "type OuterW[Z: Any val] is {[W: Any val](): {[Y: W](): Y} val} val\n"
    "type Chain[Z: Any val] is {[Y: Z, W: Y](): W} val\n"
    "type Forward[Z: Any val] is {[W: Y, Y: Z](): W} val\n"
    "type RecSimp[X: Any val] is {[Z: (X | K val)](): RecSimp[Z]} val\n"
    "interface val IRecSimp\n"
    "  fun apply[Z: (K val | K val)](): IRecSimp\n"
    "type RecGrow[Z: Any val] is {[Y: (Z | None)](): RecGrow[Box[Y]]} val\n"
    "type RecGrowTarget is {[Y: (None | None)](): RecGrowTarget} val\n"
    "type SibGrow[X: Any val] is {[A: Box[X], B: X](A, B)} val\n"
    "primitive P\n"
    "  fun primary() =>\n"
    "    let f: Creator[Make val] = {[Y: Make val](): Y => Y.create() }\n"
    "    f[Impl]()\n"
    "    let g: {[Y: Make val](): Y} val = f\n"
    "    let h: Creator[Make val] = g\n"
    "    h[Impl]()\n"
    "  fun wrapped() =>\n"
    "    let f: Wrap[Make val] = {[Y: Make val](): Y => Y.create() }\n"
    "    f[Impl]()\n"
    "  fun compound_alias() =>\n"
    "    let f: CompAlias[Make val] = {[Y: Make val](): Y => Y.create() }\n"
    "    f[Impl]()\n"
    "  fun compound_union(f: CompUnion[Make val]) =>\n"
    "    f[Make val]()\n"
    "  fun capset(): L[K] =>\n"
    "    {[A: K #read](a: A): U8 => 1}\n"
    "  fun non_constructable_arg(c: Creator[Any val]) =>\n"
    "    c[Make val]()\n"
    "  fun union_arg(c: Creator[(Make val | Impl val)]) =>\n"
    "    c[Make val]()\n"
    "  fun collapsed_union_arg(c: Creator[(Make val | Make val)]) =>\n"
    "    c[Make val]()\n"
    "  fun reverse_cache_order(c: Creator[(Make val | Make val)]) =>\n"
    "    c[Make val]()\n"
    "    let f: Creator[Make val] = {[Y: Make val](): Y => Y.create() }\n"
    "    f[Impl]()\n"
    "  fun lval_union(f: LVal[(I ref | I val)], g: LVal[UI], i: I val) =>\n"
    "    f[I val](i)\n"
    "    g[I val](i)\n"
    "  fun nested_alias_param(): Outer[Make val] =>\n"
    "    {[W: Any val](): {[Y: Make val](): Y} val => {[Y: Make val](): Y => Y.create() } }\n"
    "  fun nested_alias_chain() =>\n"
    "    let oc: OuterChain[Make val] =\n"
    "      {[W: Make val](): {[Y: W](): Y} val => {[Y: W](): Y => Y.create() } }\n"
    "    oc[Impl]()[Impl]()\n"
    "  fun nested_non_alias_param(f: OuterW[Make val]) =>\n"
    "    let inner = f[Make val]()\n"
    "    inner[Make val]()\n"
    "  fun chained() =>\n"
    "    let c: Chain[Make val] = {[Y: Make val, W: Y](): W => W.create() }\n"
    "    c[Impl, Impl]()\n"
    "    let d: Forward[Make val] = {[W: Y, Y: Make val](): W => W.create() }\n"
    "    d[Impl, Impl]()\n"
    "  fun entity_collapsed_union(b: Box[(K val | K val)], k: (K val | K val)) =>\n"
    "    let b2: Box[K val] = b\n"
    "    let k2: K val = k\n"
    "    None\n"
    "  fun recursive_simplified_written(r: RecSimp[K val]): IRecSimp =>\n"
    "    r\n"
    "  fun recursive_growing_written(r: RecGrow[Any val]): RecGrowTarget =>\n"
    "    r\n"
    "  fun non_growing_sibling[Z: Make val](): SibGrow[Z] =>\n"
    "    {[A: Box[Z], B: Z](a: A, b: B) => B.create() }\n";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasLambdaConstructableFromAliasArgReach)
{
  const char* src =
    "interface val Make\n"
    "  new val create()\n"
    "class val Impl\n"
    "  new val create() => None\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: Creator[Make val] = {[Y: Make val](): Y => Y.create() }\n"
    "    let x: Impl = f[Impl]()\n"
    "    None\n";

  DO(test_compile(src, "ir"));
}

TEST_F(AliasTest, AliasLambdaConstructableFromAliasArgInvalid)
{
  const char* concrete_cases[] = {
    // Calling Creator[Make val] with non-concrete Make val must fail.
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "primitive P\n"
    "  fun bad(f: Creator[Make val]) => f[Make val]()\n",

    // Calling CompAlias[Make val] with non-concrete Make val must fail.
    "interface val Make\n"
    "  new val create()\n"
    "type AliasWrap[T: Any #any] is T\n"
    "type CompAlias[Z: Any val] is {[Y: AliasWrap[Z]](): Y} val\n"
    "primitive P\n"
    "  fun bad(f: CompAlias[Make val]) => f[Make val]()\n",

    // Reverse cache order: Creator[(Make val | Make val)] cached before
    // Creator[Make val] must not weaken Creator[Make val].
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "primitive P\n"
    "  fun ok(g: Creator[(Make val | Make val)]) => g[Make val]()\n"
    "  fun bad(f: Creator[Make val]) => f[Make val]()\n",

    // Calling L[Make] with non-concrete Make val must fail.
    "interface val Make\n"
    "  new val create()\n"
    "type L[X] is {[A: X #read](A): U8} val\n"
    "primitive P\n"
    "  fun bad(f: L[Make], m: Make val) => f[Make val](m)\n",

    // Nested Outer[Make val]: inner Y: Z requires concrete type argument.
    "interface val Make\n"
    "  new val create()\n"
    "type Outer[Z: Any val] is {[W: Any val](): {[Y: Z](): Y} val} val\n"
    "primitive P\n"
    "  fun bad(f: Outer[Make val]) => f[Any val]()[Make val]()\n",

    // Union join of Creator[(Make val | Make val)] and Creator[Make val] must
    // keep the constructable branch instead of collapsing via type_same_tree.
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "primitive P\n"
    "  fun bad(g: Creator[(Make val | Make val)], f: Creator[Make val]) =>\n"
    "    (if false then g else f end)[Make val]()\n",

    // Chained Chain[Make val] rejects non-concrete Make val.
    "interface val Make\n"
    "  new val create()\n"
    "type Chain[Z: Any val] is {[Y: Z, W: Y](): W} val\n"
    "primitive P\n"
    "  fun bad(c: Chain[Make val]) => c[Make val, Make val]()\n",

    // Forward-referenced Forward[Make val] rejects non-concrete Make val.
    "interface val Make\n"
    "  new val create()\n"
    "type Forward[Z: Any val] is {[W: Y, Y: Z](): W} val\n"
    "primitive P\n"
    "  fun bad(d: Forward[Make val]) => d[Make val, Make val]()\n",
  };

  for(const char* src : concrete_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src,
      "a constructable constraint can only be fulfilled by a concrete type argument");
  }

  const char* subtype_cases[] = {
    // Cannot drop concrete-arg requirement by upcasting Creator[Make val] to
    // an equivalent non-constructable union constraint.
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "primitive P\n"
    "  fun bad(f: Creator[Make val]): {[Y: (Make val | Make val)](): Y} val => f\n",

    // Cannot drop concrete-arg requirement by upcasting Creator[Make val] to
    // Creator[(Make val | Make val)] via interface reflexivity.
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "primitive P\n"
    "  fun bad(f: Creator[Make val]): Creator[(Make val | Make val)] => f\n",

    // Covariant nested alias lambda: Outer[Make val] must not upcast to
    // Outer[(Make val | Make val)] via interface reflexivity.
    "interface val Make\n"
    "  new val create()\n"
    "type Outer[Z: Any val] is {(): {[Y: Z](): Y} val} val\n"
    "primitive P\n"
    "  fun bad(f: Outer[Make val]): Outer[(Make val | Make val)] => f\n",

    // Contravariant nested alias lambda: Contra[(Make val | Make val)] must
    // not upcast to Contra[Make val] via interface reflexivity.
    "interface val Make\n"
    "  new val create()\n"
    "type Contra[Z: Any val] is {({[Y: Z](): Y} val)} val\n"
    "primitive P\n"
    "  fun bad(f: Contra[(Make val | Make val)]): Contra[Make val] => f\n",

    // Invariant generic class wrapping Creator: type_assume_same must not
    // equate Creator[Make val] and Creator[(Make val | Make val)].
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "class Box[T: Any val]\n"
    "  var _f: T\n"
    "  new create(f: T) => _f = f\n"
    "  fun ref get(): T => _f\n"
    "primitive P\n"
    "  fun bad(b: Box[Creator[Make val]]): Box[Creator[(Make val | Make val)]] => b\n",

    // Generic interface wrapping Creator: syntactic reflexivity must not
    // equate Creator[Make val] and Creator[(Make val | Make val)].
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "interface val Holder[T: Any val]\n"
    "  fun apply(): T\n"
    "primitive P\n"
    "  fun bad(h: Holder[Creator[Make val]]): Holder[Creator[(Make val | Make val)]] => h\n",

    // Structural result subtyping: type_same_tree must not equate
    // Creator[Make val] and Creator[(Make val | Make val)].
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "interface val ProducerA\n"
    "  fun apply(): Creator[Make val]\n"
    "interface val ProducerB\n"
    "  fun apply(): Creator[(Make val | Make val)]\n"
    "primitive P\n"
    "  fun bad(a: ProducerA): ProducerB => a\n",

    // Coinductive recursion: type_assume must not equate Rec[(Make val | Make val)]
    // with Rec[Make val].
    "interface val Make\n"
    "  new val create()\n"
    "type Rec[Z: Any val] is {[Y: Z](): Rec[Make val]} val\n"
    "type Target is {[Y: (Make val | Make val)](): Target} val\n"
    "primitive P\n"
    "  fun bad(f: Rec[(Make val | Make val)]): Target => f\n",

    // Nested OuterChain[Make val]: cannot drop W's constructability.
    "interface val Make\n"
    "  new val create()\n"
    "type OuterChain[Z: Any val] is {[W: Z](): {[Y: W](): Y} val} val\n"
    "primitive P\n"
    "  fun bad(oc: OuterChain[Make val]): {[W: (Make val | Make val)](): {[Y: W](): Y} val} val => oc\n",

    // Chain[Make val]: cannot drop constructability by upcasting to union Y.
    "interface val Make\n"
    "  new val create()\n"
    "type Chain[Z: Any val] is {[Y: Z, W: Y](): W} val\n"
    "primitive P\n"
    "  fun bad(c: Chain[Make val]): {[Y: (Make val | Make val), W: Y](): W} val => c\n",

    // Forward[Make val]: cannot drop constructability by upcasting to union Y.
    "interface val Make\n"
    "  new val create()\n"
    "type Forward[Z: Any val] is {[W: Y, Y: Z](): W} val\n"
    "primitive P\n"
    "  fun bad(d: Forward[Make val]): {[W: Y, Y: (Make val | Make val)](): W} val => d\n",

    // Regression guard for #8106: a user-written trait's type arg does not make Y constructable.
    "interface val Make\n"
    "  new val create()\n"
    "trait T[Z: Any val]\n"
    "  fun box apply[Y: Z](): Y\n"
    "primitive P\n"
    "  fun bad(): T[Make val] => {[Y: Make val](): Y => Y.create() }\n",
  };

  for(const char* src : subtype_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "function body isn't the result type");
  }

  const char* call_arg_cases[] = {
    // Regression guard for #8106 via generic function: Creator[Make val] must
    // not pass as Creator[T] where T is non-constructable.
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "primitive P\n"
    "  fun call_it[T: Any val](f: Creator[T]): T => f[T]()\n"
    "  fun bad(f: Creator[Make val]) => call_it[Make val](f)\n",

    // Regression guard for #8106 via nested alias lambda.
    "interface val Make\n"
    "  new val create()\n"
    "type Outer[Z: Any val] is {(): {[Y: Z](): Y} val} val\n"
    "primitive P\n"
    "  fun call_it[T: Any val](f: Outer[T]): T => f()[T]()\n"
    "  fun bad(f: Outer[Make val]) => call_it[Make val](f)\n",

    // Regression guard for #8106 via invariant container of Creator[T].
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "primitive P\n"
    "  fun call_it[T: Any val](a: Array[Creator[T]]) ? => a(0)?[T]()\n"
    "  fun bad(a: Array[Creator[Make val]]) ? => call_it[Make val](a)?\n",

    // Regression guard for #8106 via generic class: Box[T] expects
    // Creator[T] where T is non-constructable.
    "interface val Make\n"
    "  new val create()\n"
    "type Creator[Z: Any val] is {[Y: Z](): Y} val\n"
    "class Box[T: Any val]\n"
    "  let _f: Creator[T]\n"
    "  new create(f: Creator[T]) => _f = f\n"
    "  fun run(): T => _f[T]()\n"
    "primitive P\n"
    "  fun bad(f: Creator[Make val]) => Box[Make val](f).run()\n",
  };

  for(const char* src : call_arg_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "argument not assignable to parameter");
  }
}
