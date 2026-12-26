#include <gtest/gtest.h>
#include <platform.h>
#include <type/alias.h>
#include <type/assemble.h>
#include <type/cap.h>
#include <type/compattype.h>
#include <type/subtype.h>
#include <type/typealias.h>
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

// alias() of an arrow type K->A with a ref viewpoint aliases the right side,
// producing K->(A!), and an iso or trn viewpoint is aliased as a whole,
// (K->A)!. For viewpoints that are self-aliasing for every instantiation of
// A, either is over-conservative: alias(K->A) should be K->A, so the arrow is
// returned unchanged. A val viewpoint yields val, tag, or #share, a box
// viewpoint those plus box, and a tag viewpoint only tag; all alias to
// themselves.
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


// A ref viewpoint can produce a non-self-aliasing cap (ref->iso = iso), and
// ref->X is X for every X, so alias() aliases the right side. This is also the
// positive control for the test above: it confirms alias() does mark the
// right side when it should, so the unmarked results for val/box/tag are
// meaningful rather than vacuous.
TEST_F(AliasTest, ArrowRefViewpointAliasesRight)
{
  TEST_COMPILE(TEST_SRC);

  DO(check_arrow_alias("a_ref", false));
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

TEST_F(AliasTest, CapAndModifierOnUnionLeaveTupleElementCaps)
{
  // M ref! is ((String iso!, U8 val) | Foo ref!): the capability doesn't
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
    "type P[T] is T\n"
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

TEST_F(AliasTest, BareAliasedOnTupleAliasCombinesEachElement)
{
  // E! is (String iso, U8 val), as Q[String iso^]! is.
  const char* src =
    "type E is (String iso^, U8)\n"
    "type Q[T] is (T, U8)\n"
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

TEST_F(AliasTest, CapAndModifierCombineOnNestedTupleElements)
{
  // The capability doesn't reach the tuple, so the ! applies to each element
  // as alias() does, whether the element is written directly, through an
  // alias or through a type parameter.
  const char* src =
    "type Inner is String iso^\n"
    "type Direct is ((String iso^, U8) | String ref)\n"
    "type Indirect is ((Inner, U8) | String ref)\n"
    "type Param[X] is ((X, U8) | String ref)\n"
    "primitive P\n"
    "  fun f(x: Direct val!): ((String iso, U8) | String val) => consume x\n"
    "  fun g(x: Indirect val!): ((String iso, U8) | String val) =>\n"
    "    consume x\n"
    "  fun h(x: Param[String iso^] val!): ((String iso, U8) | String val) =>\n"
    "    consume x";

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

TEST_F(AliasTest, CapAndModifierCombineAfterSubstitutingTupleElements)
{
  // The ! applies to each tuple element with the type argument in place:
  // (String iso^)^ is String iso^, and aliasing that gives String iso.
  const char* src =
    "type P2[X] is ((X^, U8) | String ref)\n"
    "primitive P\n"
    "  fun f(x: P2[String iso^] val!): ((String iso, U8) | String val) =>\n"
    "    consume x\n"
    "  fun g(x: ((String iso, U8) | String val)): P2[String iso^] val! =>\n"
    "    consume x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndEphemeralCombineOnNestedTupleElements)
{
  const char* src =
    "type D is ((String iso!, U8) | String ref)\n"
    "primitive P\n"
    "  fun f(): D val^ => (recover String end, 1)\n"
    "  fun g(): ((String iso!, U8 val^) | String val^) => f()\n"
    "  fun h(x: ((String iso!, U8) | String val)): D val^ => consume x";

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

TEST_F(AliasTest, CapOnNestedBareModifiedAliasThenCombines)
{
  // The iso applies to S first, and S's kept ! then aliases the result, as
  // it does for the type parameter in P[S]!.
  const char* src =
    "type S is String iso^\n"
    "type P[T] is T\n"
    "type W is (S! | Array[U8] iso)\n"
    "type W2 is (P[S]! | Array[U8] iso)\n"
    "type F is S!\n"
    "type G is F^\n"
    "primitive Q\n"
    "  fun a(x: W iso): W2 iso => consume x\n"
    "  fun b(x: W2 iso): W iso => consume x\n"
    "  fun c(x: W iso): (String iso^ | Array[U8] iso^) => consume x\n"
    "  fun d(): G iso => recover String end\n"
    "  fun e(): String iso^ => d()";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedBareModifiedAliasSubstitutesFirst)
{
  // X is substituted before S[X] expands: S[String iso^] iso is String iso,
  // and the kept ^ gives String iso^. V[String val] iso is
  // (String val | Array[U8] iso), not String iso! viewed through X.
  const char* src =
    "type S[Y] is Y!\n"
    "type W[X] is (S[X]^ | Array[U8] iso)\n"
    "type T[Y] is Y->String iso\n"
    "type V[X] is (T[X]! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(): W[String iso^] iso => recover String end\n"
    "  fun a2(): (String iso^ | Array[U8] iso) => a()\n"
    "  fun b(x: V[String val] iso): (String val | Array[U8] iso!) => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedBareModifiedTupleAlias)
{
  // The val doesn't reach R's tuple elements, and R's kept ! aliases each.
  const char* src =
    "type R is (String iso^, U8)\n"
    "type W is (R! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(x: W val): ((String iso, U8) | Array[U8] val) => consume x\n"
    "  fun b(x: ((String iso, U8) | Array[U8] val)): W val => consume x";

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
  // W iso^ writes ^ with the capability, so it replaces S!'s kept !.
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
  // S val! writes ! with a capability, so the outer iso replaces val and
  // the ! stays: String iso!.
  const char* src =
    "type S is String iso^\n"
    "type W is (S val! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(x: String tag): W iso => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedBareModifiedAliasOnViewpointRight)
{
  // The capability applies under box->, to S, and S's kept ! then aliases
  // the result: box->String iso is String tag.
  const char* src =
    "type S is String iso^\n"
    "type W is (box->S! | Array[U8] iso)\n"
    "type W2[T] is (box->T! | Array[U8] iso)\n"
    "primitive Q\n"
    "  fun a(x: W iso): W2[S] iso => x\n"
    "  fun b(x: W2[S] iso): W iso => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNestedBareModifiedAliasUnderTypeParamViewpoint)
{
  // The capability applies to R under X->, and R's kept ! then aliases the
  // result: String ref->String iso! is String iso!.
  const char* src =
    "type R is String ref\n"
    "type D[X] is (X->R! | U8)\n"
    "type D2[X, T] is (X->T! | U8)\n"
    "primitive Q\n"
    "  fun a(x: D[String ref] iso): D2[String ref, R] iso => x\n"
    "  fun b(x: D2[String ref, R] iso): D[String ref] iso => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNominalOnViewpointRight)
{
  // The capability replaces ref under box->: box->String iso is String tag,
  // and box->String trn is String box.
  const char* src =
    "type B is (box->String ref | U8)\n"
    "type B2[T] is (box->T | U8)\n"
    "primitive Q\n"
    "  fun a(x: B iso): B2[String ref] iso => x\n"
    "  fun b(x: B2[String ref] iso): B iso => x\n"
    "  fun c(x: B trn): B2[String ref] trn => x\n"
    "  fun d(x: B2[String ref] trn): B trn => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapOnNominalOnViewpointRightAppliesUnderViewpoint)
{
  // B ref is String box, not String ref: the viewpoint applies after the
  // capability.
  const char* src =
    "type B is (box->String ref | U8)\n"
    "primitive Q\n"
    "  fun a(x: B ref): (String ref | U8 ref) => x";

  TEST_ERRORS_1(src, "function body isn't the result type");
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
  // The capability replaces Array's capability under box->, and leaves the
  // viewpoint in Array's type argument as written.
  const char* src =
    "type G is (box->Array[box->String ref] | None)\n"
    "type G2[T] is (box->T | None)\n"
    "primitive Q\n"
    "  fun a(x: G ref): G2[Array[String box]] ref => x\n"
    "  fun b(x: G2[Array[String box]] ref): G ref => x";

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
  // The capability reaches V, and through V's body the right side of box->.
  const char* src =
    "type V is box->String ref\n"
    "type W is (V | U8)\n"
    "type W2[T] is (box->T | U8)\n"
    "primitive Q\n"
    "  fun a(x: W iso): W2[String ref] iso => x\n"
    "  fun b(x: W2[String ref] iso): W iso => x";

  TEST_COMPILE(src);
}

TEST_F(AliasTest, CapAndModifierOnViewpointRight)
{
  // iso^ applies to String under box->: box->String iso^ is String tag.
  const char* src =
    "type B is (box->String ref | U8)\n"
    "type B2[T] is (box->T | U8)\n"
    "primitive Q\n"
    "  fun a(x: B iso^): B2[String ref] iso^ => x\n"
    "  fun b(x: B2[String ref] iso^): B iso^ => x";

  TEST_COMPILE(src);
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
    "  fun union[K: Any #read](y: K->U):\n"
    "    Array[(String box | Array[U8] box)]\n"
    "  =>\n"
    "    let arr = [consume box y]\n"
    "    arr\n"
    "  fun tuple[K: Any #read](y: K->T):\n"
    "    Array[(String box, Array[U8] box)]\n"
    "  =>\n"
    "    let arr = [consume box y]\n"
    "    arr\n"
    "  fun single[K: Any #read](y: K->S): Array[String box] =>\n"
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
    "  fun box f[K: Any #read](y: this->K->String ref): Array[String box] =>\n"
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

TEST_F(AliasTest, ConsumeToCapOfIsoOrTrnWhoseViewpointBoundIsEphemeral)
{
  // Each viewpoint here keeps the ^ of a consumed iso or trn T, so y converts
  // as a consumed iso or trn does.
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
  // c.item is a view into c, (Cell[T] iso->T)!, not the consumed viewpoint a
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
  // The tuple isn't a subtype of its own `tag` viewpoint, so the union keeps
  // both members.
  for(const char* type : {"(tag->(T1, U8) | (T1, U8))",
    "((T1, U8) | tag->(T1, U8))"})
  {
    std::string src = std::string("trait T1\ntype A is ") + type + "\n"
      "class K\n  fun g(x: A) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_VERIFY(src.c_str());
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
    "trait T1\n"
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

TEST_F(AliasTest, CapabilityOnAUnionAliasAppliesUnderTheViewpoint)
{
  // `A ref` is `(T1 val | T2 val | T1 ref)`, so the alias has to keep the
  // `T1 val` that `val->T1 ref` is the same as.
  for(const char* type : {"(val->(T1 ref | T2 ref) | T1 val)",
    "(T1 val | val->(T1 ref | T2 ref))",
    "((val->T1 ref | val->T2 ref) | T1 val)"})
  {
    std::string src = std::string("trait T1\ntrait T2\ntype A is ") + type +
      "\nclass K\n  fun f(x: T1 ref): A ref => x\n";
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
  // A1 and B1 each add their members once. Both name A0 and B0. Each of those
  // is an alias to one trait, not to a union or intersection, so it isn't
  // dropped.
  for(const char* op : {"|", "&"})
  {
    std::string src = fan_out(op, 40, "T1 val", "T2 val",
      "interface Test\n"
      "  fun z(fan_out: A40)");

    DO(test_compile(src.c_str(), "flatten"));
    ast_t* consumed = consume_type(type_of("fan_out"), TK_NONE, true, NULL,
      &opt);
    ASSERT_NE((void*)NULL, consumed);
    ASSERT_EQ((size_t)4, ast_childcount(consumed));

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
    ASSERT_EQ((size_t)4, ast_childcount(aliased));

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
  ASSERT_STREQ("(N | T3 iso! | N)", ast_print_type(aliased, opt.strtab));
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

  // Only `U iso` changes.
  ast_t* aliased = alias(type_of("x"), &opt);
  ASSERT_ID(TK_UNIONTYPE, aliased);
  ASSERT_STREQ("(T1 iso! | T2 iso! | U ref | U val | U ref)",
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
  ASSERT_STREQ("((T1 iso! & T2 iso!) | T3 iso! | (T1 iso! & T2 iso!))",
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
  ASSERT_EQ(TK_TUPLETYPE, type_destructure_check(type, 2));
  ast_t* elem = type_destructure_elem(&opt, type, 0);
  ASSERT_TRUE(is_eqtype(type_of("e"), elem, NULL, &opt));
  ast_free_unattached(elem);

  ASSERT_EQ(TK_UNIONTYPE, type_destructure_check(type_of("y"), 2));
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
  // same, so an alias to a single trait isn't dropped. Unions follow the same
  // rule.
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
  std::string src = std::string("trait T1\ntrait T2\n") +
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

  DO(test_expected_errors(src.c_str(), "flatten",
    (const char*[]){"this parameter must be sendable", NULL}));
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

  DO(test_expected_errors(src, "flatten",
    (const char*[]){"this parameter must be sendable", NULL}));
}


TEST_F(AliasTest, BehaviorParameterWithSendableAndNonSendableAliasTypeArgs)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "type G[Z] is (Z | T2 val)\n"
    "actor X\n"
    "  be f(x: (G[T1 val] | G[T1 ref])) => None\n";

  DO(test_expected_errors(src, "flatten",
    (const char*[]){"this parameter must be sendable", NULL}));
}


TEST_F(AliasTest, ModifiedRepeatedAliasesInParameterInBoundedTime)
{
  for(const char* op : {"|", "&"})
  {
    for(const char* even : {"^", "!", ""})
    {
      // Without a modifier on the even levels, only every second level doubles
      // the type.
      int depth = (even[0] == '\0') ? 48 : 24;
      std::string use = "class X\n"
        "  fun f(x: A" + std::to_string(depth) + ") => None\n";
      std::string src = modified_fan_out(op, "^", even, depth, "T1 val",
        "T2 val", use.c_str());
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}


TEST_F(AliasTest, ConsumeKeepsTwoOfEachMemberOfModifiedAliases)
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

    ASSERT_EQ((size_t)2, t1);
    ASSERT_EQ((size_t)2, t2);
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


TEST_F(AliasTest, RepeatedAliasesInDestructiveRead)
{
  // Assigning to a field of an iso extracts the old value.
  std::string src = isect_fan_out(12, "(T1 ref & T2 ref)", "(T2 ref & T1 ref)",
    "class V is (T1 & T2)\n"
    "class K\n"
    "  var a: A12 = V\n"
    "  new iso create() => None\n"
    "class X\n"
    "  fun f(k: K iso) =>\n"
    "    let k' = consume k\n"
    "    let old = k'.a = V\n");

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, RepeatedAliasesInTypeParamConstraintInBoundedTime)
{
  std::string src = isect_fan_out(13, "(T1 val & T2 val)", "(T2 val & T1 val)",
    "class X[A: A13]\n");

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(AliasTest, RepeatedAliasesInInheritedGuardInBoundedTime)
{
  std::string src = isect_fan_out(12, "(T1 val & T2 val)", "(T2 val & T1 val)",
    "trait Tr\n"
    "  fun f[A: T1 val](): None => None\n"
    "  fun f[A: T1 val](): None iftype A <: A12 => None\n"
    "class X is Tr\n");

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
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
      "class K is (S1 & S2)\n";
    TEST_COMPILE(src.c_str());
    TearDown();
    SetUp();
  }
}


TEST_F(AliasTest, RecursiveAliasInGuardStaysClosedEachTime)
{
  // P and DD lead to each other through a type argument of F. So each of them
  // can be opened inside of one alias, and not inside of another.
  const char* src =
    "class C[Q]\n"
    "class E[Q]\n"
    "type F[Q] is (C[Q] ref | E[C[Q]] ref)\n"
    "type P[X] is (F[DD[U8, X]] | E[X] ref)\n"
    "type DD[X, Y] is (F[P[X]] | C[Y] ref)\n"
    "type S[W] is (P[W] | DD[W, W])\n"
    "trait S1\n"
    "  fun g[X: Any #any, Z: Any #any](): U8 => 0\n"
    "  fun g[X: Any #any, Z: Any #any](): U8 iftype X <: S[Z] => 1\n"
    "trait S2\n"
    "  fun g[X: Any #any, Z: Any #any](): U8\n"
    "  fun g[X: Any #any, Z: Any #any](): U8\n"
    "    iftype X <: (P[Z] | DD[Z, Z])\n"
    "class K is (S1 & S2)\n";

  TEST_ERRORS_1(src, "provided types have different iftype specializations");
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
  // Folding U compares K with I, and that compares the types of their
  // parameters. Those are V, so V has to fold first.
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


TEST_F(AliasTest, BehaviourParameterWithNonSendableMember)
{
  // Whether one member of these unions includes the other one isn't known yet
  // when the compiler checks the parameters of a behaviour.
  for(const char* type : {"(C ref | I box)", "(C ref | C tag)", "R",
    "Id[(C ref | C tag)]"})
  {
    std::string src = std::string("class C\n"
      "  fun a(): U8 => 1\n"
      "interface I\n"
      "  fun a(): U8\n"
      "type R is (C ref | C tag)\n"
      "type Id[A] is A\n"

      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  be f(x: ") + type + ") => None";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "this parameter must be sendable (iso, val or tag)");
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
    "  fun f[A: Any iso](x: A^->(box->(J ref | I tag), C ref)): None => None\n"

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
