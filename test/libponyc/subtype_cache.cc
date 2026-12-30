#include <gtest/gtest.h>
#include <platform.h>
#include <type/subtype.h>
#include <type/subtype_cache.h>
#include <type/viewpoint.h>
#include <type/type_assume.h>
#include <type/typealias.h>
#include <type/cap.h>
#include <ast/ast.h>
#include <limits.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))


class SubtypeCacheTest : public PassTest
{};


// Single shared source. Types are exposed via an interface method's
// parameter list (canonical pattern, see type_check_subtype.cc): each
// parameter has a unique name and a typed annotation, so type_of(name)
// returns one well-defined AST per call.
//
// Coverage targets correspond to fingerprint_node branches in
// subtype_cache.c:
//   - bare TK_NOMINAL                          → t_u32, t_str
//   - cap variation (TK_NOMINAL ast_id(cap))   → t_ref, t_val
//   - eph variation (TK_NOMINAL ast_id(eph))   → t_iso, t_iso_eph
//   - TK_NOMINAL with typeargs                 → t_arr
//   - TK_UNIONTYPE                             → t_union, t_union3
//   - TK_TUPLETYPE                             → t_tuple
//   - TK_TYPEPARAMREF                          → t_param (via TestGeneric[A])
//   - TK_ARROW with/without a view context     → t_arrow, t_arrow_pair
//   - TK_DISPATCHTHIS and TK_DISPATCHTHIS_KEPT → built from t_ref, t_val
//   - NULL nodes and inline-FP storage path    → exercised directly via
//                                                subtype_cache_lookup(NULL, NULL, 0)
static const char* TEST_SRC =
  "interface Test\n"
  "  fun z(t_u32: U32, t_str: String,\n"
  "        t_ref: String ref, t_val: String val,\n"
  "        t_iso: String iso, t_iso_eph: String iso^,\n"
  "        t_arr: Array[U32],\n"
  "        t_union: (U32 | String),\n"
  "        t_union3: (U32 | String | F32),\n"
  "        t_tuple: (U32, String))\n"
  "class Inner\n"
  "type Seen[O: Inner #any, X: Any #any] is O^->X\n"
  "interface TestGeneric[A: Con #read]\n"
  "  fun z2(t_param: A, t_arrow: Seen[A->Inner trn, String ref],\n"
  "         t_arrow_pair: Seen[A->Inner trn, (String ref, String ref)])";


// Clear timing. subtype_cache_clear runs when a check starts, not when it
// ends. test_compile exercises subtype checks during typecheck and
// leaves cache state from compile behind. Each test calls
// subtype_cache_clear() after TEST_COMPILE (and any type_of calls) and
// immediately before its own first cache call so the test's writes are
// not contaminated by compile-time entries. The two accumulator tests
// (MinMatchIdxGetSetRoundtrip, SubtreePoisonedGetSetRoundtrip) skip
// TEST_COMPILE entirely — they touch only thread-local accumulators,
// not the hashmap, so no AST is needed.
//
// out reads on miss. subtype_cache_lookup leaves *out unmodified on
// miss (per the header docstring). Miss-asserting tests assert only on
// the return value and do not read out.result / out.kind after a miss.


TEST_F(SubtypeCacheTest, ClearEmptiesCache)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_u32, 0, true, false, CACHE_UNCONDITIONAL);

  // Positive control: entry is present before clear.
  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_u32, 0, &out));

  subtype_cache_clear();

  // Contract: clear drops every entry.
  ASSERT_FALSE(subtype_cache_lookup(t_u32, t_u32, 0, &out));
}


TEST_F(SubtypeCacheTest, InsertThenLookupHitsUnconditional)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* t_str = type_of("t_str");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_str, 0, true, false, CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_str, 0, &out));
  EXPECT_TRUE(out.result);
  EXPECT_EQ(CACHE_UNCONDITIONAL, out.kind);
}


TEST_F(SubtypeCacheTest, InsertThenLookupHitsDependsOnTopLevel)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* t_str = type_of("t_str");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_str, 0, false, false,
    CACHE_DEPENDS_ON_TOP_LEVEL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_str, 0, &out));
  EXPECT_FALSE(out.result);
  EXPECT_EQ(CACHE_DEPENDS_ON_TOP_LEVEL, out.kind);
}


TEST_F(SubtypeCacheTest, SubSuperOrderMatters)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* t_str = type_of("t_str");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_str, 0, true, false, CACHE_UNCONDITIONAL);

  // Positive control: same-order key hits.
  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_str, 0, &out));

  // Contract: swapped-order key does not collide.
  ASSERT_FALSE(subtype_cache_lookup(t_str, t_u32, 0, &out));
}


TEST_F(SubtypeCacheTest, ModeDistinguishes)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* t_str = type_of("t_str");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_str, 0, true, false, CACHE_UNCONDITIONAL);

  // Positive control: same mode hits.
  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_str, 0, &out));

  // Contract: different mode does not collide.
  ASSERT_FALSE(subtype_cache_lookup(t_u32, t_str, 1, &out));
  ASSERT_FALSE(subtype_cache_lookup(t_u32, t_str, 0x80, &out));
}


TEST_F(SubtypeCacheTest, StructurallyEquivalentDistinctPointersHit)
{
  // The central MED-6 anchor: ast_dup produces structurally-identical
  // ASTs at different pointers (this is what typealias_unfold does via
  // reify -> ast_dup). The cache must hit despite the pointer change
  // because fingerprinting is structural, not pointer-keyed.
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* t_str = type_of("t_str");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_str, 0, true, false, CACHE_UNCONDITIONAL);

  ast_t* t_u32_dup = ast_dup(t_u32);
  ast_t* t_str_dup = ast_dup(t_str);
  ASSERT_NE(t_u32, t_u32_dup);
  ASSERT_NE(t_str, t_str_dup);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32_dup, t_str_dup, 0, &out));
  EXPECT_TRUE(out.result);
  EXPECT_EQ(CACHE_UNCONDITIONAL, out.kind);

  ast_free_unattached(t_u32_dup);
  ast_free_unattached(t_str_dup);
}


TEST_F(SubtypeCacheTest, StructurallyDifferentDoesNotHit)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* t_str = type_of("t_str");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_u32, 0, true, false, CACHE_UNCONDITIONAL);

  // Positive control: inserted key hits.
  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_u32, 0, &out));

  // Contract: different shape does not collide.
  ASSERT_FALSE(subtype_cache_lookup(t_u32, t_str, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(t_str, t_u32, 0, &out));
}


TEST_F(SubtypeCacheTest, CapDifferenceDistinguishes)
{
  // Locks in that cap is part of the fingerprint (eph is locked in
  // separately by EphDistinguishes). Two queries that differ only in
  // cap can have different answers, so the cache must distinguish them.
  TEST_COMPILE(TEST_SRC);

  ast_t* t_ref = type_of("t_ref");
  ast_t* t_val = type_of("t_val");

  subtype_cache_clear();
  subtype_cache_insert(t_ref, t_ref, 0, true, false, CACHE_UNCONDITIONAL);

  // Positive control: same-cap key hits.
  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_ref, t_ref, 0, &out));

  // Contract: different cap on same def does not collide.
  ASSERT_FALSE(subtype_cache_lookup(t_val, t_val, 0, &out));
}


TEST_F(SubtypeCacheTest, InsertReplaces)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* t_str = type_of("t_str");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_str, 0, false, false, CACHE_UNCONDITIONAL);
  subtype_cache_insert(t_u32, t_str, 0, true, false,
    CACHE_DEPENDS_ON_TOP_LEVEL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_str, 0, &out));
  EXPECT_TRUE(out.result);
  EXPECT_EQ(CACHE_DEPENDS_ON_TOP_LEVEL, out.kind);
}


TEST_F(SubtypeCacheTest, MinMatchIdxGetSetRoundtrip)
{
  subtype_cache_clear();

  subtype_cache_min_match_idx_set(42);
  EXPECT_EQ(42, subtype_cache_min_match_idx_get());

  subtype_cache_min_match_idx_set(INT_MAX);
  EXPECT_EQ(INT_MAX, subtype_cache_min_match_idx_get());

  subtype_cache_min_match_idx_set(7);
  subtype_cache_clear();
  EXPECT_EQ(INT_MAX, subtype_cache_min_match_idx_get());
}


TEST_F(SubtypeCacheTest, EphDistinguishes)
{
  // Same def, same cap, different eph. Locks in that ast_id(eph) is
  // part of the TK_NOMINAL fingerprint encoding.
  TEST_COMPILE(TEST_SRC);

  ast_t* t_iso = type_of("t_iso");
  ast_t* t_iso_eph = type_of("t_iso_eph");

  subtype_cache_clear();
  subtype_cache_insert(t_iso, t_iso, 0, true, false, CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_iso, t_iso, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(t_iso_eph, t_iso_eph, 0, &out));
}


TEST_F(SubtypeCacheTest, TypeargNominalStructuralHit)
{
  // Array[U32] — TK_NOMINAL with a typearg child. Exercises the
  // typeargs recursion in fingerprint_node. ast_dup deep-clones the
  // typeargs subtree, so the dup'd Array[U32] has different pointers
  // but identical structure; the cache must still hit.
  TEST_COMPILE(TEST_SRC);

  ast_t* t_arr = type_of("t_arr");

  subtype_cache_clear();
  subtype_cache_insert(t_arr, t_arr, 0, true, false, CACHE_UNCONDITIONAL);

  ast_t* t_arr_dup = ast_dup(t_arr);
  ASSERT_NE(t_arr, t_arr_dup);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_arr_dup, t_arr_dup, 0, &out));

  ast_free_unattached(t_arr_dup);
}


TEST_F(SubtypeCacheTest, UnionStructuralHit)
{
  // TK_UNIONTYPE structural roundtrip. Exercises the child-count byte
  // + child recursion path.
  TEST_COMPILE(TEST_SRC);

  ast_t* t_union = type_of("t_union");

  subtype_cache_clear();
  subtype_cache_insert(t_union, t_union, 0, true, false, CACHE_UNCONDITIONAL);

  ast_t* t_union_dup = ast_dup(t_union);
  ASSERT_NE(t_union, t_union_dup);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_union_dup, t_union_dup, 0, &out));

  ast_free_unattached(t_union_dup);
}


TEST_F(SubtypeCacheTest, UnionChildCountDistinguishes)
{
  // (U32 | String) vs (U32 | String | F32) — same TK_UNIONTYPE id,
  // different child counts. Locks in the child-count byte added by
  // fingerprint_node for compound nodes (without it (A, B) and
  // (A, B, C) would hash differently only after the byte stream
  // diverged, but the count byte makes the divergence immediate and
  // explicit).
  TEST_COMPILE(TEST_SRC);

  ast_t* t_union = type_of("t_union");
  ast_t* t_union3 = type_of("t_union3");

  subtype_cache_clear();
  subtype_cache_insert(t_union, t_union, 0, true, false, CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_union, t_union, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(t_union3, t_union3, 0, &out));
}


TEST_F(SubtypeCacheTest, TupleStructuralHit)
{
  // TK_TUPLETYPE structural roundtrip. Same compound-node path as
  // UNIONTYPE but a different node id, so we exercise the branch
  // and verify the id is part of the encoding.
  TEST_COMPILE(TEST_SRC);

  ast_t* t_tuple = type_of("t_tuple");

  subtype_cache_clear();
  subtype_cache_insert(t_tuple, t_tuple, 0, true, false, CACHE_UNCONDITIONAL);

  ast_t* t_tuple_dup = ast_dup(t_tuple);
  ASSERT_NE(t_tuple, t_tuple_dup);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_tuple_dup, t_tuple_dup, 0, &out));

  ast_free_unattached(t_tuple_dup);
}


TEST_F(SubtypeCacheTest, TypeparamRefStructuralHit)
{
  // TK_TYPEPARAMREF — type parameter reference. ast_dup preserves the
  // def pointer, so the dup'd typeparamref fingerprints identically.
  TEST_COMPILE(TEST_SRC);

  ast_t* t_param = type_of("t_param");

  subtype_cache_clear();
  subtype_cache_insert(t_param, t_param, 0, true, false, CACHE_UNCONDITIONAL);

  ast_t* t_param_dup = ast_dup(t_param);
  ASSERT_NE(t_param, t_param_dup);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_param_dup, t_param_dup, 0, &out));

  ast_free_unattached(t_param_dup);
}


TEST_F(SubtypeCacheTest, NullPairLookup)
{
  // NULL nodes go through the FP_NULL sentinel branch — the only
  // direct way to exercise that branch. Also exercises the inline
  // (FP_INLINE_SIZE) fingerprint storage path: the total fingerprint
  // for (NULL, NULL, 0) is 9 bytes (4 + 4 + 1), well under the
  // 32-byte inline threshold.
  subtype_cache_clear();
  subtype_cache_insert(NULL, NULL, 0, true, false, CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(NULL, NULL, 0, &out));
  EXPECT_TRUE(out.result);
  EXPECT_EQ(CACHE_UNCONDITIONAL, out.kind);
}


TEST_F(SubtypeCacheTest, OutUnmodifiedOnMiss)
{
  // Header docstring contract: on miss, subtype_cache_lookup leaves
  // *out unmodified. Pre-populate out with sentinels and verify they
  // survive a miss.
  subtype_cache_clear();

  subtype_cache_value_t out;
  out.result = true;
  out.kind = CACHE_DEPENDS_ON_TOP_LEVEL;

  ASSERT_FALSE(subtype_cache_lookup(NULL, NULL, 0, &out));
  EXPECT_TRUE(out.result);
  EXPECT_EQ(CACHE_DEPENDS_ON_TOP_LEVEL, out.kind);
}


TEST_F(SubtypeCacheTest, SubtreePoisonedGetSetRoundtrip)
{
  subtype_cache_clear();

  subtype_cache_subtree_poisoned_set(true);
  EXPECT_TRUE(subtype_cache_subtree_poisoned_get());

  subtype_cache_subtree_poisoned_set(false);
  EXPECT_FALSE(subtype_cache_subtree_poisoned_get());

  subtype_cache_subtree_poisoned_set(true);
  subtype_cache_clear();
  EXPECT_FALSE(subtype_cache_subtree_poisoned_get());
}


TEST_F(SubtypeCacheTest, ArrowViewCtxDistinguishes)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_arrow = typealias_unfold(type_of("t_arrow"));
  ast_t* t_arrow_pair = typealias_unfold(type_of("t_arrow_pair"));
  ASSERT_EQ(TK_ARROW, ast_id(t_arrow));
  ASSERT_EQ(NULL, ast_arrow_view_ctx(t_arrow));
  ASSERT_EQ(TK_TUPLETYPE, ast_id(t_arrow_pair));

  ast_t* t_arrow_ctx = ast_child(t_arrow_pair);
  ASSERT_EQ(TK_ARROW, ast_id(t_arrow_ctx));
  ASSERT_NE((ast_t*)NULL, ast_arrow_view_ctx(t_arrow_ctx));

  subtype_cache_clear();
  subtype_cache_insert(t_arrow, t_arrow, 0, true, false, CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_arrow, t_arrow, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(t_arrow_ctx, t_arrow_ctx, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(t_arrow_ctx, t_arrow, 0, &out));

  subtype_cache_insert(t_arrow_ctx, t_arrow_ctx, 0, true, false,
    CACHE_UNCONDITIONAL);
  ast_t* t_arrow_ctx_dup = ast_dup(t_arrow_ctx);
  ASSERT_NE(t_arrow_ctx, t_arrow_ctx_dup);
  ASSERT_TRUE(subtype_cache_lookup(t_arrow_ctx_dup, t_arrow_ctx_dup, 0,
    &out));

  ASSERT_FALSE(type_assume_same(t_arrow, t_arrow_ctx, true));
  ASSERT_FALSE(type_assume_same(t_arrow_ctx, t_arrow, true));
  ASSERT_TRUE(type_assume_same(t_arrow, t_arrow_ctx, false));
  ASSERT_TRUE(type_assume_same(t_arrow_ctx, t_arrow_ctx_dup, true));

  ast_free_unattached(t_arrow_ctx_dup);
  ast_free_unattached(t_arrow_pair);
  ast_free_unattached(t_arrow);
}


// A whole-type `!` or `^` on an arrow is part of the cache key and of the
// assumption comparison. The arrow without it goes in first, so a key that
// ignores the record would find it.
TEST_F(SubtypeCacheTest, ArrowViewModsDistinguishes)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_arrow = typealias_unfold(type_of("t_arrow"));
  ASSERT_EQ(TK_ARROW, ast_id(t_arrow));
  ASSERT_TRUE(arrow_mods_empty(t_arrow));

  ast_t* aliased = ast_dup(t_arrow);
  arrow_mods_append(aliased, CAP_EPH_ALIAS, aliased);
  ASSERT_FALSE(arrow_mods_empty(aliased));

  ast_t* consumed = ast_dup(t_arrow);
  arrow_mods_append(consumed, CAP_EPH_CONSUME, consumed);

  subtype_cache_clear();
  subtype_cache_insert(t_arrow, t_arrow, 0, true, false, CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_arrow, t_arrow, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(aliased, aliased, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(aliased, t_arrow, 0, &out));

  subtype_cache_insert(aliased, aliased, 0, true, false, CACHE_UNCONDITIONAL);
  ast_t* aliased_dup = ast_dup(aliased);
  ASSERT_TRUE(subtype_cache_lookup(aliased_dup, aliased_dup, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(consumed, consumed, 0, &out));

  ASSERT_FALSE(type_assume_same(t_arrow, aliased, true));
  ASSERT_FALSE(type_assume_same(aliased, consumed, true));
  ASSERT_TRUE(type_assume_same(aliased, aliased_dup, true));

  ast_free_unattached(aliased_dup);
  ast_free_unattached(consumed);
  ast_free_unattached(aliased);
  ast_free_unattached(t_arrow);
}


TEST_F(SubtypeCacheTest, ThisTypeEnclosingFlagDistinguishes)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* own_this = ast_from(t_u32, TK_THISTYPE);
  ast_t* enc_this = ast_from(t_u32, TK_THISTYPE);
  ast_setflag(enc_this, AST_FLAG_ENCLOSING_THIS);

  subtype_cache_clear();
  subtype_cache_insert(own_this, own_this, 0, true, false, CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(own_this, own_this, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(enc_this, enc_this, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(own_this, enc_this, 0, &out));

  ASSERT_TRUE(type_assume_same(own_this, own_this, true));
  ASSERT_TRUE(type_assume_same(enc_this, enc_this, true));
  ASSERT_FALSE(type_assume_same(own_this, enc_this, true));

  ast_free_unattached(enc_this);
  ast_free_unattached(own_this);
}


TEST_F(SubtypeCacheTest, DispatchThisReceiverDistinguishes)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_ref = type_of("t_ref");
  ast_t* t_val = type_of("t_val");
  ast_t* this_ref = ast_from(t_ref, TK_DISPATCHTHIS);
  ast_append(this_ref, ast_dup(t_ref));
  ast_t* this_val = ast_from(t_val, TK_DISPATCHTHIS);
  ast_append(this_val, ast_dup(t_val));

  subtype_cache_clear();
  subtype_cache_insert(this_ref, this_ref, 0, true, false,
    CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(this_ref, this_ref, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(this_val, this_ref, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(this_val, this_val, 0, &out));

  ast_free_unattached(this_val);
  ast_free_unattached(this_ref);
}


TEST_F(SubtypeCacheTest, DispatchThisKeptDistinguishes)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_ref = type_of("t_ref");
  ast_t* plain = ast_from(t_ref, TK_DISPATCHTHIS);
  ast_append(plain, ast_dup(t_ref));
  ast_t* kept = ast_from(t_ref, TK_DISPATCHTHIS_KEPT);
  ast_append(kept, ast_dup(t_ref));

  subtype_cache_clear();
  subtype_cache_insert(plain, plain, 0, true, false, CACHE_UNCONDITIONAL);

  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(plain, plain, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(kept, kept, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(kept, plain, 0, &out));

  ast_free_unattached(kept);
  ast_free_unattached(plain);
}


TEST_F(SubtypeCacheTest, SwapAndRestoreIsolatesCacheAndAccumulators)
{
  TEST_COMPILE(TEST_SRC);

  ast_t* t_u32 = type_of("t_u32");
  ast_t* t_str = type_of("t_str");

  subtype_cache_clear();
  subtype_cache_min_match_idx_set(2);
  subtype_cache_subtree_poisoned_set(true);

  subtype_cache_saved_t saved_empty = subtype_cache_swap();
  ASSERT_EQ(INT_MAX, subtype_cache_min_match_idx_get());
  ASSERT_FALSE(subtype_cache_subtree_poisoned_get());
  subtype_cache_insert(t_u32, t_str, 0, true, false, CACHE_UNCONDITIONAL);
  subtype_cache_restore(saved_empty);

  ASSERT_EQ(2, subtype_cache_min_match_idx_get());
  ASSERT_TRUE(subtype_cache_subtree_poisoned_get());
  subtype_cache_value_t out;
  ASSERT_FALSE(subtype_cache_lookup(t_u32, t_str, 0, &out));

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_u32, 0, true, false, CACHE_UNCONDITIONAL);
  subtype_cache_min_match_idx_set(1);
  subtype_cache_subtree_poisoned_set(true);

  subtype_cache_saved_t saved1 = subtype_cache_swap();
  ASSERT_FALSE(subtype_cache_lookup(t_u32, t_u32, 0, &out));
  ASSERT_EQ(INT_MAX, subtype_cache_min_match_idx_get());
  ASSERT_FALSE(subtype_cache_subtree_poisoned_get());
  subtype_cache_insert(t_str, t_str, 0, false, false, CACHE_UNCONDITIONAL);
  subtype_cache_min_match_idx_set(0);

  subtype_cache_saved_t saved2 = subtype_cache_swap();
  ASSERT_FALSE(subtype_cache_lookup(t_str, t_str, 0, &out));
  subtype_cache_restore(saved2);

  ASSERT_TRUE(subtype_cache_lookup(t_str, t_str, 0, &out));
  ASSERT_FALSE(out.result);
  ASSERT_EQ(0, subtype_cache_min_match_idx_get());

  subtype_cache_restore(saved1);
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_u32, 0, &out));
  ASSERT_TRUE(out.result);
  ASSERT_FALSE(subtype_cache_lookup(t_str, t_str, 0, &out));
  ASSERT_EQ(1, subtype_cache_min_match_idx_get());
  ASSERT_TRUE(subtype_cache_subtree_poisoned_get());
}


TEST_F(SubtypeCacheTest, InIsectNormModeDistinguishes)
{
  const char* src =
    "class Boxed\n"
    "interface val TakeVal\n"
    "  fun take(x: String val)\n"
    "interface val TakeT[A: #any*]\n"
    "  fun take(x: A)\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn](\n"
    "    tv: TakeVal val,\n"
    "    g: TakeT[T^->this->String ref] val)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* sub = ast_dup(type_of("g"));
  mark_enclosing_this(sub);
  ast_t* super = type_of("tv");
  ASSERT_EQ(TK_NOMINAL, ast_id(sub));
  ASSERT_TRUE(type_contains_thistype(sub)) << ast_print_type(sub, opt.strtab);

  ast_t* prim = lookup_type("Prim");
  bool pop = frame_push(&opt.check, prim);
  bool saved_comparing = opt.check.comparing_methods;
  bool saved_isect = opt.check.in_isect_norm;
  opt.check.comparing_methods = true;
  subtype_kept_start(0);

  opt.check.in_isect_norm = false;
  EXPECT_TRUE(is_subtype(sub, super, NULL, &opt));

  opt.check.in_isect_norm = true;
  EXPECT_FALSE(is_subtype(sub, super, NULL, &opt))
    << "sub=" << ast_print_type(sub, opt.strtab);

  subtype_kept_stop();
  opt.check.comparing_methods = saved_comparing;
  opt.check.in_isect_norm = saved_isect;

  if(pop)
    frame_pop(&opt.check);

  ast_free_unattached(sub);
}


TEST_F(SubtypeCacheTest, ConstructableFlagsDistinguish)
{
  const char* src =
    "interface val Make\n"
    "  new val create()\n"
    "type Wrap[T: Any val = Make val] is T\n"
    "primitive Prim\n"
    "  fun f(m: Make val, w: Wrap[Make val]) => None\n";

  TEST_COMPILE(src);

  ast_t* m = type_of("m");
  ast_t* m_nc = ast_dup(m);
  ast_setflag(m_nc, AST_FLAG_NOT_CONSTRUCTABLE);
  ast_t* m_wu = ast_dup(m);
  ast_setflag(m_wu, AST_FLAG_WRITTEN_AS_UNION);

  subtype_cache_value_t out;

  // AST_FLAG_NOT_CONSTRUCTABLE distinguishes cache keys.
  subtype_cache_clear();
  subtype_cache_insert(m, m, 0, true, false, CACHE_UNCONDITIONAL);
  EXPECT_FALSE(subtype_cache_lookup(m, m_nc, 0, &out));
  subtype_cache_insert(m, m_nc, 0, false, false, CACHE_UNCONDITIONAL);
  ASSERT_TRUE(subtype_cache_lookup(m, m_nc, 0, &out));
  EXPECT_FALSE(out.result);
  ASSERT_TRUE(subtype_cache_lookup(m, m, 0, &out));
  EXPECT_TRUE(out.result);

  // AST_FLAG_WRITTEN_AS_UNION distinguishes cache keys.
  subtype_cache_clear();
  subtype_cache_insert(m, m, 0, true, false, CACHE_UNCONDITIONAL);
  EXPECT_FALSE(subtype_cache_lookup(m, m_wu, 0, &out));
  subtype_cache_insert(m, m_wu, 0, false, false, CACHE_UNCONDITIONAL);
  ASSERT_TRUE(subtype_cache_lookup(m, m_wu, 0, &out));
  EXPECT_FALSE(out.result);
  ASSERT_TRUE(subtype_cache_lookup(m, m, 0, &out));
  EXPECT_TRUE(out.result);

  // AST_FLAG_DEFAULT_TYPEARG on TK_TYPEALIASREF typeargs distinguishes keys.
  ast_t* w = type_of("w");
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(w));
  ast_t* w_def = ast_dup(w);
  ast_setflag(ast_child(ast_childidx(w_def, 1)), AST_FLAG_DEFAULT_TYPEARG);

  subtype_cache_clear();
  subtype_cache_insert(w, w, 0, true, false, CACHE_UNCONDITIONAL);
  EXPECT_FALSE(subtype_cache_lookup(w, w_def, 0, &out));
  subtype_cache_insert(w, w_def, 0, false, false, CACHE_UNCONDITIONAL);
  ASSERT_TRUE(subtype_cache_lookup(w, w_def, 0, &out));
  EXPECT_FALSE(out.result);
  ASSERT_TRUE(subtype_cache_lookup(w, w, 0, &out));
  EXPECT_TRUE(out.result);

  ast_free_unattached(m_nc);
  ast_free_unattached(m_wu);
  ast_free_unattached(w_def);
}


TEST_F(SubtypeCacheTest, SoundRefutationFlagPreservedOnDisplacement)
{
  const char* src =
    "class A\n"
    "  var x: U32 = 0\n"
    "  var y: String = \"\"\n";

  TEST_COMPILE(src);
  ast_t* t_u32 = type_of("x");
  ast_t* t_str = type_of("y");

  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_str, 0, false, true, CACHE_UNCONDITIONAL);
  subtype_cache_value_t out;
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_str, 0, &out));
  ASSERT_FALSE(out.result);
  ASSERT_TRUE(out.sound);

  // Inserting a non-sound false for the same key does not downgrade sound.
  subtype_cache_insert(t_u32, t_str, 0, false, false, CACHE_UNCONDITIONAL);
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_str, 0, &out));
  ASSERT_FALSE(out.result);
  ASSERT_TRUE(out.sound);

  // Cross-kind displacement in subtype_cache must not promote sound from a
  // CACHE_DEPENDS_ON_TOP_LEVEL entry onto a CACHE_UNCONDITIONAL entry.
  subtype_cache_clear();
  subtype_cache_insert(t_u32, t_str, 0, false, true,
    CACHE_DEPENDS_ON_TOP_LEVEL);
  subtype_cache_insert(t_u32, t_str, 0, false, false, CACHE_UNCONDITIONAL);
  ASSERT_TRUE(subtype_cache_lookup(t_u32, t_str, 0, &out));
  ASSERT_FALSE(out.result);
  ASSERT_EQ(CACHE_UNCONDITIONAL, out.kind);
  ASSERT_FALSE(out.sound);

  // subtype_kept round-trips sound and preserves sound entries on displacement.
  subtype_kept_start(0);
  subtype_kept_t in_def = {false, false, false, false, true};
  subtype_kept_add(t_u32, t_str, 0, in_def);
  subtype_kept_t got = {true, true, true, true, false};
  EXPECT_TRUE(subtype_kept_get(t_u32, t_str, 0, &got));
  EXPECT_FALSE(got.ok);
  EXPECT_FALSE(got.expansive);
  EXPECT_FALSE(got.other);
  EXPECT_FALSE(got.refutation);
  EXPECT_TRUE(got.sound);

  // A non-sound definite false does not downgrade a sound definite false.
  subtype_kept_t in_nonsound = {false, false, false, false, false};
  subtype_kept_add(t_u32, t_str, 0, in_nonsound);
  EXPECT_TRUE(subtype_kept_get(t_u32, t_str, 0, &got));
  EXPECT_FALSE(got.ok);
  EXPECT_FALSE(got.expansive);
  EXPECT_FALSE(got.other);
  EXPECT_FALSE(got.refutation);
  EXPECT_TRUE(got.sound);

  // A non-sound definite false does not clobber a sound stopped entry.
  subtype_kept_t in_stopped = {false, false, true, false, true};
  subtype_kept_add(t_str, t_u32, 0, in_stopped);
  subtype_kept_add(t_str, t_u32, 0, in_nonsound);
  EXPECT_TRUE(subtype_kept_get(t_str, t_u32, 0, &got));
  EXPECT_FALSE(got.ok);
  EXPECT_FALSE(got.expansive);
  EXPECT_TRUE(got.other);
  EXPECT_FALSE(got.refutation);
  EXPECT_TRUE(got.sound);

  // A non-sound expansive stop does not clobber a sound expansive+other entry.
  subtype_kept_t in_sound_both = {false, true, true, false, true};
  subtype_kept_t in_nonsound_exp = {false, true, false, false, false};
  subtype_kept_add(t_str, t_u32, 1, in_sound_both);
  subtype_kept_add(t_str, t_u32, 1, in_nonsound_exp);
  EXPECT_TRUE(subtype_kept_get(t_str, t_u32, 1, &got));
  EXPECT_FALSE(got.ok);
  EXPECT_TRUE(got.expansive);
  EXPECT_TRUE(got.other);
  EXPECT_FALSE(got.refutation);
  EXPECT_TRUE(got.sound);

  // A pure refutation stop round-trips separately from `other` and survives
  // displacement by a non-sound false entry.
  subtype_kept_t in_ref = {false, false, false, true, true};
  subtype_kept_add(t_str, t_u32, 2, in_ref);
  subtype_kept_add(t_str, t_u32, 2, in_nonsound);
  EXPECT_TRUE(subtype_kept_get(t_str, t_u32, 2, &got));
  EXPECT_FALSE(got.ok);
  EXPECT_FALSE(got.expansive);
  EXPECT_FALSE(got.other);
  EXPECT_TRUE(got.refutation);
  EXPECT_TRUE(got.sound);
  subtype_kept_stop();

  // subtype_cache and type_assume distinguish TK_ISECTTYPE subject flags and
  // child-0 subject order when AST_FLAG_MODIFIED_SUBJECT is set.
  ast_t* plain_isect = ast_from(t_u32, TK_ISECTTYPE);
  ast_append(plain_isect, ast_dup(t_u32));
  ast_append(plain_isect, ast_dup(t_str));

  ast_t* mod_isect = ast_dup(plain_isect);
  ast_setflag(mod_isect, AST_FLAG_MODIFIED_SUBJECT);

  ast_t* alias_isect = ast_dup(mod_isect);
  ast_setflag(alias_isect, AST_FLAG_ALIASED_SUBJECT);

  ast_t* mod_swapped = ast_from(t_u32, TK_ISECTTYPE);
  ast_append(mod_swapped, ast_dup(t_str));
  ast_append(mod_swapped, ast_dup(t_u32));
  ast_setflag(mod_swapped, AST_FLAG_MODIFIED_SUBJECT);

  subtype_cache_clear();
  subtype_cache_insert(plain_isect, t_str, 0, false, true, CACHE_UNCONDITIONAL);
  bool hit_plain = subtype_cache_lookup(plain_isect, t_str, 0, &out);
  bool hit_mod = subtype_cache_lookup(mod_isect, t_str, 0, &out);
  subtype_cache_clear();
  subtype_cache_insert(mod_isect, t_str, 0, false, true, CACHE_UNCONDITIONAL);
  bool hit_mod_self = subtype_cache_lookup(mod_isect, t_str, 0, &out);
  bool hit_alias = subtype_cache_lookup(alias_isect, t_str, 0, &out);
  bool same_plain_mod = type_assume_same(plain_isect, mod_isect, true);
  bool same_mod_alias = type_assume_same(mod_isect, alias_isect, true);
  bool same_mod_swap = type_assume_same(mod_isect, mod_swapped, true);

  ast_free_unattached(plain_isect);
  ast_free_unattached(mod_isect);
  ast_free_unattached(alias_isect);
  ast_free_unattached(mod_swapped);

  ASSERT_TRUE(hit_plain);
  ASSERT_FALSE(hit_mod);
  ASSERT_TRUE(hit_mod_self);
  ASSERT_FALSE(hit_alias);
  ASSERT_FALSE(same_plain_mod);
  ASSERT_FALSE(same_mod_alias);
  ASSERT_FALSE(same_mod_swap);
}
