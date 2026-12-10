#include <gtest/gtest.h>
#include <platform.h>
#include <type/alias.h>
#include <type/cap.h>
#include <type/compattype.h>
#include <ast/ast.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_VERIFY(src) DO(test_compile(src, "verify"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class AliasTest : public PassTest
{
protected:
  // Alias the arrow type of the named parameter and assert how its right side
  // was treated. short_circuit == true means alias() must return the input
  // node unchanged with an un-aliased right side (K->A); short_circuit ==
  // false means it must return a fresh arrow whose right side is aliased
  // (K->(A!)). Uses ASSERT, so wrap calls in DO().
  void check_arrow_alias(const char* name, bool short_circuit)
  {
    ast_t* type = type_of(name);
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
};


// alias() of an arrow type K->A normally aliases the right side, producing
// K->(A!). For viewpoints that are self-aliasing for every instantiation of
// A, that is over-conservative: alias(K->A) should be K->A, so the arrow is
// returned unchanged. A val viewpoint yields val, tag, or #share, a box
// viewpoint those plus box, and a tag viewpoint only tag; all alias to
// themselves. iso, trn, and ref viewpoints can yield a non-self-aliasing cap
// (e.g. ref->iso = iso), so they must still alias the right side.
//
// The short-circuit is not observable through ordinary compilation: box->A
// and box->A! already compare as mutual subtypes (box is see-through, so both
// reify to equal concrete caps), and tag->A arrow types are independently
// blocked from binding/return by an unrelated ephemeral subtype check. These
// tests therefore guard the alias() behaviour directly at the source. See
// issue #4969 and the val precedent in #4963.

// Each arrow type is exposed via an interface method parameter (the canonical
// pattern from type_check_subtype.cc / subtype_cache.cc): every parameter has
// a unique name and a typed annotation, so type_of(name) returns one
// well-defined arrow AST per call.
static const char* TEST_SRC =
  "interface Test[A]\n"
  "  fun z(a_iso: iso->A, a_trn: trn->A, a_ref: ref->A,\n"
  "        a_val: val->A, a_box: box->A, a_tag: tag->A)";


// val, box, and tag viewpoints are self-aliasing, so alias() leaves the
// arrow's right side unmarked.
TEST_F(AliasTest, ArrowSelfAliasingViewpointShortCircuits)
{
  TEST_COMPILE(TEST_SRC);

  DO(check_arrow_alias("a_val", true));
  DO(check_arrow_alias("a_box", true));
  DO(check_arrow_alias("a_tag", true));
}


// iso, trn, and ref viewpoints can produce a non-self-aliasing cap, so alias()
// must still alias the right side. This is also the positive control for the
// test above: it confirms alias() does mark the right side when it should, so
// the unmarked results for val/box/tag are meaningful rather than vacuous.
TEST_F(AliasTest, ArrowNonSelfAliasingViewpointAliasesRight)
{
  TEST_COMPILE(TEST_SRC);

  DO(check_arrow_alias("a_iso", false));
  DO(check_arrow_alias("a_trn", false));
  DO(check_arrow_alias("a_ref", false));
}


TEST_F(AliasTest, CompatArrowTypeParamAllowEphemeral)
{
  const char* src =
    "interface Test[T: Any #any, S: Any #send]\n"
    "  fun z(t_arrow: ref->T, t_eph: T^, s_arrow: ref->S, s_eph: S^)";

  TEST_COMPILE(src);

  ast_t* t_arrow = type_of("t_arrow");
  ast_t* t_eph = type_of("t_eph");
  ast_t* s_arrow = type_of("s_arrow");
  ast_t* s_eph = type_of("s_eph");

  ASSERT_NE((void*)NULL, t_arrow);
  ASSERT_NE((void*)NULL, t_eph);
  ASSERT_NE((void*)NULL, s_arrow);
  ASSERT_NE((void*)NULL, s_eph);

  ASSERT_EQ(TK_ARROW, ast_id(t_arrow));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(t_eph));
  ASSERT_EQ(TK_ARROW, ast_id(s_arrow));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(s_eph));

  EXPECT_TRUE(is_compat_type(t_arrow, t_eph, true, &opt));
  EXPECT_TRUE(is_compat_type(t_eph, t_arrow, true, &opt));
  EXPECT_FALSE(is_compat_type(t_arrow, t_eph, false, &opt));
  EXPECT_FALSE(is_compat_type(t_eph, t_arrow, false, &opt));

  EXPECT_TRUE(is_compat_type(s_arrow, s_eph, true, &opt));
  EXPECT_TRUE(is_compat_type(s_eph, s_arrow, true, &opt));
  EXPECT_FALSE(is_compat_type(s_arrow, s_eph, false, &opt));
  EXPECT_FALSE(is_compat_type(s_eph, s_arrow, false, &opt));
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
        EXPECT_EQ(target_caps[j], type_cap(consumed))
          << c.name << " -> cap index " << j;
        EXPECT_EQ(expected_explicit_eph, type_eph(consumed))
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
  // Each compound sibling is val-consumable so consume val fails specifically
  // on the aliased iso! or trn! component. The trn! cases place the aliased
  // member second so cleanup after partial consumption is also exercised.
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
    "  fun f_iso_isect(x: (T1 iso! & T2 val)) => consume val x\n"
    "  fun box f_iso_arrow(x: this->A iso!) => consume val x\n"
    "  fun f_trn_union(x: (None | A trn!)) => consume val x\n"
    "  fun f_trn_tuple(x: (B val, A trn!)) => consume val x\n"
    "  fun f_trn_alias(x: AT) => consume val x\n"
    "  fun f_trn_isect(x: (T2 val & T1 trn!)) => consume val x\n"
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
    "  fun f_iso_isect(x: (T1 iso! & T2 val)) =>\n"
    "    let y: (T1 tag & T2 tag) = consume tag x\n"
    "  fun box f_iso_arrow(x: this->A iso!) =>\n"
    "    let y: A tag = consume tag x\n"
    "  fun f_trn_union(x: (None | A trn!)) =>\n"
    "    let y: (None box | A box) = consume box x\n"
    "  fun f_trn_tuple(x: (B val, A trn!)) =>\n"
    "    let y: (B box, A box) = consume box x\n"
    "  fun f_trn_alias(x: AT) =>\n"
    "    let y: A box = consume box x\n"
    "  fun f_trn_isect(x: (T2 val & T1 trn!)) =>\n"
    "    let y: (T2 box & T1 box) = consume box x\n"
    "  fun box f_trn_arrow(x: this->A trn!) =>\n"
    "    let y: A box = consume box x\n";

  TEST_VERIFY(src);
}

TEST_F(AliasTest, AliasedTupleTypeAliasAliasesEachElement)
{
  // IsoPair! is (String iso!, U8 val!), so an IsoPair can be aliased as one.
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
  // M! is ((String iso!, U8 val!) | None val!).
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
  // V is (String iso, U8 val), and V! is (String iso!, U8 val!).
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

TEST_F(AliasTest, CapAndModifierOnUnionLeaveTupleElementCaps)
{
  // M ref! is ((String iso!, U8 val!) | Foo ref!): the capability doesn't
  // reach the tuple's elements, but the ! does.
  const char* src =
    "class Foo\n"
    "type M is ((String iso, U8) | Foo)\n"
    "primitive P\n"
    "  fun f(x: ((String iso, U8) | Foo ref)) =>\n"
    "    let a: M ref! = x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, AliasedTupleTypeAliasIsNotItsUnaliasedType)
{
  // IsoPair! is (String iso!, U8 val!), which isn't an IsoPair^.
  const char* src =
    "type IsoPair is (String iso, U8)\n"
    "primitive P\n"
    "  fun f(x: IsoPair!): IsoPair^ =>\n"
    "    consume x";

  TEST_ERRORS_1(src, "function body isn't the result type");
}
