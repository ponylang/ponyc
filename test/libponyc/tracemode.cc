#include <gtest/gtest.h>
#include <platform.h>
#include <codegen/tracemode.h>
#include <type/alias.h>
#include <type/cap.h>
#include <type/matchtype.h>
#include <type/subtype.h>
#include <type/typealias.h>
#include <../libponyrt/pony.h>
#include "util.h"
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

class TraceModeTest : public PassTest
{
protected:
  // The mode for an object that every member of `holder` can hold.
  int mode_all_live(ast_t* holder)
  {
    trace_caps_t caps = {false, false, false, false, false};

    if(ast_id(holder) == TK_UNIONTYPE)
    {
      for(ast_t* m = ast_child(holder); m != NULL; m = ast_sibling(m))
        trace_caps_add(&caps, trace_member_cap(m));
    } else {
      trace_caps_add(&caps, trace_member_cap(holder));
    }

    return trace_caps_mode(&caps);
  }
};

TEST_F(TraceModeTest, FourCases)
{
  trace_caps_t tag_val = {false, false, false, false, false};
  trace_caps_add(&tag_val, TK_TAG);
  trace_caps_add(&tag_val, TK_VAL);
  ASSERT_EQ(PONY_TRACE_OPAQUE, trace_caps_mode(&tag_val));

  trace_caps_t box_val = {false, false, false, false, false};
  trace_caps_add(&box_val, TK_BOX);
  trace_caps_add(&box_val, TK_VAL);
  ASSERT_EQ(PONY_TRACE_MUTABLE, trace_caps_mode(&box_val));

  trace_caps_t ref_iso = {false, false, false, false, false};
  trace_caps_add(&ref_iso, TK_ISO);
  trace_caps_add(&ref_iso, TK_REF);
  ASSERT_EQ(PONY_TRACE_MUTABLE, trace_caps_mode(&ref_iso));

  trace_caps_t val_only = {false, false, false, false, false};
  trace_caps_add(&val_only, TK_VAL);
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, trace_caps_mode(&val_only));

  trace_caps_t iso_val = {false, false, false, false, false};
  trace_caps_add(&iso_val, TK_ISO);
  trace_caps_add(&iso_val, TK_VAL);
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, trace_caps_mode(&iso_val));

  trace_caps_t iso_trn = {false, false, false, false, false};
  trace_caps_add(&iso_trn, TK_TRN);
  trace_caps_add(&iso_trn, TK_ISO);
  ASSERT_EQ(PONY_TRACE_MUTABLE, trace_caps_mode(&iso_trn));
}

TEST_F(TraceModeTest, IsectCap)
{
  auto isect_cap = [](std::initializer_list<token_id> parts) {
    trace_caps_t caps = {};

    for(token_id cap : parts)
      trace_caps_add(&caps, cap);

    return trace_isect_cap(&caps);
  };

  ASSERT_EQ(TK_TAG, isect_cap({}));
  ASSERT_EQ(TK_VAL, isect_cap({TK_VAL}));
  ASSERT_EQ(TK_BOX, isect_cap({TK_BOX}));
  ASSERT_EQ(TK_BOX, isect_cap({TK_BOX, TK_VAL}));
  ASSERT_EQ(TK_REF, isect_cap({TK_REF}));
  ASSERT_EQ(TK_REF, isect_cap({TK_REF, TK_BOX}));
  ASSERT_EQ(TK_REF, isect_cap({TK_REF, TK_VAL}));
  ASSERT_EQ(TK_ISO, isect_cap({TK_ISO}));
  ASSERT_EQ(TK_ISO, isect_cap({TK_ISO, TK_TRN}));
  ASSERT_EQ(TK_REF, isect_cap({TK_ISO, TK_REF}));
  ASSERT_EQ(TK_REF, isect_cap({TK_ISO, TK_BOX}));
  ASSERT_EQ(TK_REF, isect_cap({TK_ISO, TK_VAL}));
}

// An element with any capability other than val or tag can be mutable, at any
// depth.
TEST_F(TraceModeTest, TupleMayBeMutable)
{
  struct { const char* type; bool expected; } tests[] = {
    {"(C val, D val)", false},
    {"(C tag, D val)", false},
    {"(U8, None)", false},
    {"(C ref, D val)", true},
    {"(C val, D box)", true},
    {"(C iso, D val)", true},
    {"(C val, D trn)", true},
    // An alias of an iso is a tag, and an alias of a trn is a box.
    {"(C iso!, D val)", false},
    {"(C trn!, D val)", true},
    {"((C val | D tag), U8)", false},
    {"((C val | D iso), U8)", true},
    {"(Any val, Any tag)", false},
    {"(Any val, Any iso)", true},
    {"((T val & I val), U8)", false},
    {"((T iso & I iso), U8)", true},
    {"(C val, (D val, C tag))", false},
    {"(C val, (D val, C ref))", true},
    {"(C val, (U8 | (D val, (U8, C ref))))", true},
    {"(Vals, U8)", false},
    {"(U8, Refs)", true}};

  for(auto& t : tests)
  {
    SCOPED_TRACE(t.type);
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "class D\n"
      "trait T\n"
      "interface I\n"
      "  fun i(): None\n"
      "type Vals is (C val, D val)\n"
      "type Refs is (C val, D ref)\n"
      "interface Test\n"
      "  fun z(t: ") + t.type + ")";
    TEST_COMPILE(src.c_str());
    ASSERT_EQ(t.expected, trace_tuple_may_be_mutable(type_of("t"), &opt));
  }
}

static trace_leaf_t row_leaf(token_id cap, uint32_t unique_level = 0,
  uint32_t mutable_level = 0)
{
  trace_leaf_t leaf = {{false, false, false, false, false}, unique_level,
    mutable_level};
  trace_caps_add(&leaf.caps, cap);
  return leaf;
}

// Up to three checks, as the bits of a number.
struct test_row_t
{
  unsigned checks;
  trace_leaf_t leaf;
  bool only_with_other;
};

static std::vector<size_t> check_list(unsigned checks)
{
  std::vector<size_t> list;

  for(size_t i = 0; i < 3; i++)
  {
    if((checks & (1u << i)) != 0)
      list.push_back(i);
  }

  return list;
}

// The mode if exactly the checks in `held` hold, or -1 if no row without
// `only_with_other` matches.
static int mode_with(const std::vector<test_row_t>& rows, unsigned held)
{
  trace_caps_t caps = {false, false, false, false, false};
  std::set<uint32_t> unique_levels;
  uint32_t mutable_level = 0;
  bool any = false;

  for(const test_row_t& row : rows)
  {
    if((row.checks & ~held) != 0)
      continue;

    any |= !row.only_with_other;
    caps.tag |= row.leaf.caps.tag;
    caps.ref |= row.leaf.caps.ref;
    caps.box |= row.leaf.caps.box;
    caps.val |= row.leaf.caps.val;
    caps.unique |= row.leaf.caps.unique;
    unique_levels.insert(row.leaf.unique_level);
    mutable_level = std::max(mutable_level, row.leaf.mutable_level);
  }

  if(!any)
    return -1;

  int mode = trace_caps_mode(&caps);

  // An iso or trn empty interface holds a tuple that may be mutable.
  for(uint32_t level = 1; level <= mutable_level; level++)
  {
    if((mode == PONY_TRACE_IMMUTABLE) && (unique_levels.count(level) != 0))
      mode = PONY_TRACE_MUTABLE;
  }

  return mode;
}

struct conflicts_t
{
  const std::vector<test_row_t>& rows;
  size_t count;
};

// Checks that the answers of a conflict give two modes.
static void check_conflict(void* arg, size_t index, size_t second,
  size_t other)
{
  conflicts_t* conflicts = (conflicts_t*)arg;
  const std::vector<test_row_t>& rows = conflicts->rows;
  unsigned held = rows[index].checks | rows[second].checks;
  int mode = mode_with(rows, held);
  EXPECT_NE(-1, mode);
  EXPECT_NE(mode, mode_with(rows, held | rows[other].checks));
  conflicts->count++;
}

// Compares the result for the rows with the modes for each combination of
// answers.
static void compare_rows(const std::vector<test_row_t>& rows)
{
  std::set<int> modes;

  for(unsigned held = 0; held < 8; held++)
  {
    int mode = mode_with(rows, held);

    if(mode != -1)
      modes.insert(mode);
  }

  std::vector<std::vector<size_t>> checks;
  std::vector<trace_row_t> list;

  for(const test_row_t& row : rows)
    checks.push_back(check_list(row.checks));

  for(size_t i = 0; i < rows.size(); i++)
    list.push_back({checks[i].data(), checks[i].size(), rows[i].leaf,
      rows[i].only_with_other});

  conflicts_t conflicts = {rows, 0};
  trace_row_conflicts(list.data(), list.size(), check_conflict, &conflicts);
  ASSERT_EQ(modes.size() > 1, conflicts.count > 0);
}

// The rows with up to three checks.
static std::vector<test_row_t> row_kinds()
{
  std::vector<test_row_t> kinds;

  for(unsigned checks = 0; checks < 8; checks++)
  {
    kinds.push_back({checks, row_leaf(TK_REF)});
    kinds.push_back({checks, row_leaf(TK_VAL)});
    kinds.push_back({checks, row_leaf(TK_ISO)});
    kinds.push_back({checks, row_leaf(TK_TAG)});
    // An iso empty interface that holds the tuple.
    kinds.push_back({checks, row_leaf(TK_ISO, 1, 0)});
    // A tuple type that may be mutable because of another element.
    kinds.push_back({checks, row_leaf(TK_VAL, 0, 1)});
  }

  return kinds;
}

// Every set of up to four rows.
TEST_F(TraceModeTest, RowConflicts)
{
  std::vector<test_row_t> kinds = row_kinds();
  size_t n = kinds.size();

  for(size_t a = 0; a < n; a++)
  {
    DO(compare_rows({kinds[a]}));

    for(size_t b = a; b < n; b++)
    {
      DO(compare_rows({kinds[a], kinds[b]}));

      for(size_t c = b; c < n; c++)
      {
        DO(compare_rows({kinds[a], kinds[b], kinds[c]}));

        for(size_t d = c; d < n; d++)
          DO(compare_rows({kinds[a], kinds[b], kinds[c], kinds[d]}));
      }
    }
  }
}

// Every set of up to three rows, some of which give the object more than one
// capability.
TEST_F(TraceModeTest, RowConflictsWithTwoCapabilities)
{
  std::vector<test_row_t> kinds = row_kinds();

  for(unsigned checks = 0; checks < 8; checks++)
  {
    trace_leaf_t tag_val = row_leaf(TK_TAG);
    trace_caps_add(&tag_val.caps, TK_VAL);
    trace_leaf_t ref_val = row_leaf(TK_REF);
    trace_caps_add(&ref_val.caps, TK_VAL);
    trace_leaf_t iso_val = row_leaf(TK_ISO);
    trace_caps_add(&iso_val.caps, TK_VAL);
    trace_leaf_t box_val = row_leaf(TK_BOX);
    trace_caps_add(&box_val.caps, TK_VAL);

    kinds.push_back({checks, tag_val});
    kinds.push_back({checks, ref_val});
    kinds.push_back({checks, iso_val});
    kinds.push_back({checks, box_val});
    kinds.push_back({checks, row_leaf(TK_BOX)});
    kinds.push_back({checks, row_leaf(TK_VAL, 1, 0)});
    // The same for a tuple nested in the first one.
    kinds.push_back({checks, row_leaf(TK_ISO, 2, 0)});
    kinds.push_back({checks, row_leaf(TK_VAL, 0, 2)});
    kinds.push_back({checks, row_leaf(TK_ISO, 2, 1)});
  }

  size_t n = kinds.size();

  for(size_t a = 0; a < n; a++)
  {
    for(size_t b = a; b < n; b++)
    {
      for(size_t c = b; c < n; c++)
        DO(compare_rows({kinds[a], kinds[b], kinds[c]}));
    }
  }
}

// Sets of two or three rows with at least one row of each kind: one that can
// hold a value by itself, and one that needs another row.
TEST_F(TraceModeTest, RowConflictsWithRowsThatNeedAnother)
{
  std::vector<test_row_t> kinds = row_kinds();
  std::vector<test_row_t> all = kinds;

  for(test_row_t row : kinds)
  {
    row.only_with_other = true;
    all.push_back(row);
  }

  for(size_t a = 0; a < kinds.size(); a++)
  {
    for(size_t b = kinds.size(); b < all.size(); b++)
    {
      DO(compare_rows({all[a], all[b]}));

      for(size_t c = 0; c < all.size(); c++)
        DO(compare_rows({all[a], all[b], all[c]}));
    }
  }
}

// Cases from "The mode rule" in Discussion #8014, as holder types in Pony
// source with every member live.
TEST_F(TraceModeTest, HolderTypes)
{
  const char* src =
    "trait T\n"
    "trait U\n"
    "trait V\n"
    "interface Marker\n"
    "interface Show\n"
    "  fun show(): None\n"
    "interface Test\n"
    "  fun z(\n"
    "    iso_alias_val: (T iso! | U val),\n"
    "    iso_trn: (T iso | U trn),\n"
    "    trn_iso: (U trn | T iso),\n"
    "    iso_val: (T iso | U val),\n"
    "    trn_val: (T trn | U val),\n"
    "    val_trn: (U val | T trn),\n"
    "    trn_alias_val: (T trn! | U val),\n"
    "    ref_val: (T ref | U val),\n"
    "    isect_iso_alias: (T iso! & U iso!),\n"
    "    isect_trn_alias: (T trn! & U trn!),\n"
    "    isect_iso: (T iso & Marker iso),\n"
    "    isect_trn: (T trn & U trn),\n"
    "    isect_ref: (T ref & U ref),\n"
    "    isect_val: (Marker val & Show val),\n"
    "    isect_box: (T box & Marker box),\n"
    "    isect_tag: (T tag & U tag),\n"
    "    isect_iso_val: ((T iso & U iso) | V val),\n"
    "    isect_ref_val: ((T ref & U ref) | V val),\n"
    "    eph_iso_val: (T iso^ | U val),\n"
    "    eph_trn_ref: (T trn^ | U ref))";

  TEST_COMPILE(src);

  // An alias of an iso is a tag.
  ASSERT_EQ(PONY_TRACE_OPAQUE, mode_all_live(type_of("iso_alias_val")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("iso_trn")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("trn_iso")));
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("iso_val")));
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("trn_val")));
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("val_trn")));
  // An alias of a trn is a box.
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("trn_alias_val")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("ref_val")));

  // In an intersection too, an alias of an iso is a tag and an alias of a trn
  // is a box.
  ASSERT_EQ(TK_TAG, trace_member_cap(type_of("isect_iso_alias")));
  ASSERT_EQ(PONY_TRACE_OPAQUE, mode_all_live(type_of("isect_iso_alias")));
  ASSERT_EQ(TK_BOX, trace_member_cap(type_of("isect_trn_alias")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("isect_trn_alias")));

  // A trn intersection counts as iso.
  ASSERT_EQ(TK_ISO, trace_member_cap(type_of("isect_iso")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("isect_iso")));
  ASSERT_EQ(TK_ISO, trace_member_cap(type_of("isect_trn")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("isect_trn")));
  ASSERT_EQ(TK_REF, trace_member_cap(type_of("isect_ref")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("isect_ref")));
  ASSERT_EQ(TK_VAL, trace_member_cap(type_of("isect_val")));
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("isect_val")));
  ASSERT_EQ(TK_BOX, trace_member_cap(type_of("isect_box")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("isect_box")));
  ASSERT_EQ(TK_TAG, trace_member_cap(type_of("isect_tag")));
  ASSERT_EQ(PONY_TRACE_OPAQUE, mode_all_live(type_of("isect_tag")));

  // An intersection beside a val member.
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("isect_iso_val")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("isect_ref_val")));

  // ^ is dropped.
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("eph_iso_val")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("eph_trn_ref")));
}

TEST_F(TraceModeTest, TypeAliasMember)
{
  const char* src =
    "trait T\n"
    "trait U\n"
    "trait V\n"
    "type Unique is (T iso & U iso)\n"
    "interface Test\n"
    "  fun z(\n"
    "    aliased: (Unique | U val),\n"
    "    aliased_alias: (Unique! | U val),\n"
    "    aliased_val: (Unique val | U ref),\n"
    "    isect_alias: (Unique & V iso))";

  TEST_COMPILE(src);

  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("aliased")));
  // Unique! unfolds to (T iso! & U iso!), which is tag.
  ASSERT_EQ(PONY_TRACE_OPAQUE, mode_all_live(type_of("aliased_alias")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("aliased_val")));
  ASSERT_EQ(TK_ISO, trace_member_cap(type_of("isect_alias")));
}

// trace_holder_split: each member that can hold a tuple, printed.
TEST_F(TraceModeTest, HolderSplit)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "trait T\n"
    "interface Show\n"
    "  fun show(): None\n"
    "type Pair is (Foo ref, U8)\n"
    "type AnyVal is Any val\n"
    "interface Empty\n"
    "interface Blank\n"
    "interface Test\n"
    "  fun z(\n"
    "    plain: ((Foo ref, U8) | Foo val | Any val | Show box | None),\n"
    "    tuple_of_isects: ((Any val & Empty val), U8),\n"
    "    nonempty_isect: (Any val & Show val),\n"
    "    iface_isect: ((Any val & Empty val) | (T ref & Any ref)),\n"
    "    aliased: (Pair | Any iso),\n"
    "    nested: (((Foo ref, U8) | None) | ((Any trn & Empty trn) | T ref)),\n"
    "    nested_isect: (Any val & (Empty val & Blank val)),\n"
    "    alias_iface_part: (Empty val & AnyVal),\n"
    "    tag_beside: (Any tag | (NoSup ref, U8)),\n"
    "    trn_beside: (Any trn | (Foo ref, U8)))";

  TEST_COMPILE(src);

  auto split = [&](const char* name) -> std::string
  {
    ast_t* tuples;
    ast_t* ifaces;
    trace_holder_split(type_of(name), &tuples, &ifaces, &opt);
    std::string r = "T:";

    for(ast_t* m = ast_child(tuples); m != NULL; m = ast_sibling(m))
      r += std::string(" ") + ast_print_type(m, opt.strtab);

    r += " I:";

    for(ast_t* m = ast_child(ifaces); m != NULL; m = ast_sibling(m))
      r += std::string(" ") + ast_print_type(m, opt.strtab);

    ast_free_unattached(tuples);
    ast_free_unattached(ifaces);
    return r;
  };

  // A class, a non-empty interface and a primitive can't hold a tuple.
  EXPECT_EQ("T: (Foo ref, U8 val) I: Any val", split("plain"));

  // An intersection in a tuple element stays there.
  EXPECT_EQ("T: ((Any val & Empty val), U8 val) I:",
    split("tuple_of_isects"));

  // An intersection of empty interfaces holds a tuple whole; one with a
  // non-empty interface or a trait can't.
  EXPECT_EQ("T: I:", split("nonempty_isect"));
  EXPECT_EQ("T: I: (Any val & Empty val)", split("iface_isect"));

  EXPECT_EQ("T: (Foo ref, U8 val) I: Any iso", split("aliased"));

  // Members of a nested union count as members of the holder.
  EXPECT_EQ("T: (Foo ref, U8 val) I: (Any trn & Empty trn)", split("nested"));

  // Parts of a nested intersection count as parts of the outer one.
  EXPECT_EQ("T: I: (Any val & Empty val & Blank val)", split("nested_isect"));

  // An alias as an intersection part counts as the type it names.
  EXPECT_EQ("T: I: (Empty val & Any val)", split("alias_iface_part"));

  // An empty interface beside a tuple member is split out whatever its
  // capability. A union of Any tag and a tuple that is a subtype of Any tag
  // is Any tag, so this tuple has a \nosupertype\ element.
  EXPECT_EQ("T: (NoSup ref, U8 val) I: Any tag", split("tag_beside"));
  EXPECT_EQ("T: (Foo ref, U8 val) I: Any trn", split("trn_beside"));
}

// trace_nullable_target_cap for all 36 pairs of outer and target capability.
TEST_F(TraceModeTest, NullableTargetCap)
{
  const token_id caps[] = {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG};

  // expect[outer][target], in the order of caps.
  const token_id expect[6][6] = {
    // iso outer
    {TK_ISO, TK_ISO, TK_ISO, TK_VAL, TK_VAL, TK_TAG},
    // trn outer
    {TK_ISO, TK_TRN, TK_TRN, TK_VAL, TK_VAL, TK_TAG},
    // ref outer: iso and trn targets give ref
    {TK_REF, TK_REF, TK_REF, TK_VAL, TK_BOX, TK_TAG},
    // val outer
    {TK_VAL, TK_VAL, TK_VAL, TK_VAL, TK_VAL, TK_TAG},
    // box outer: an iso target gives box, where box->iso is tag
    {TK_BOX, TK_BOX, TK_BOX, TK_VAL, TK_BOX, TK_TAG},
    // tag outer
    {TK_TAG, TK_TAG, TK_TAG, TK_TAG, TK_TAG, TK_TAG},
  };

  for(size_t o = 0; o < 6; o++)
  {
    for(size_t t = 0; t < 6; t++)
    {
      EXPECT_EQ(trace_nullable_target_cap(caps[o], caps[t]), expect[o][t])
        << token_id_desc(caps[o]) << " over " << token_id_desc(caps[t]);
    }
  }
}

// A brute-force check of the mode rule against the type checker. Each holder
// type is a parameter type, and each run-time
// type is a class that provides some of the traits T, U and V. For a holder H
// and a class K:
// - the live members of H are those K is a subtype of, ignoring capabilities;
// - the mode is the rule over the live members;
// - readable is the set of capabilities c for which the checker accepts code
//   that takes a `K c` out of H by `match` or `as`, after consuming H, or, for
//   a holder that is one intersection and not part of a union, by assigning H
//   to one of its parts first.
// The checks are:
// - A: if code can read K at all, the mode isn't opaque;
// - B: if code can take K out writable, the mode is mutable;
// - S1: if a live member can alias an iso, so the object can be another
//   actor's, the mode is opaque;
// - S2: if the mode is immutable, no live member allows a local writable
//   alias;
// - a class with no live member is not readable.
// S1 and S2 use `is_cap_alias_compat_cap`, not `trace_member_cap`. They don't
// check that iso! means tag, which is a premise of the rule.
// A or B failing means the rule and the checker disagree. That is a bug in
// the rule unless a checker bug explains it, and only then does it go in
// `known`, with its issue. The test fails on a disagreement that is not in
// `known`, and on an entry in `known` that no longer disagrees. S1 and S2
// failures always fail the test. The rule combines a set of capabilities, so
// it can't depend on the order of the members, and the harness doesn't check
// that.
class TraceModeHarnessTest : public TraceModeTest
{
protected:
  struct shape_t
  {
    std::string name;
    std::string type;
    bool lone_isect;
  };

  std::vector<shape_t> shapes;
  std::vector<std::string> classes;

  static constexpr const char* caps[] =
    {"iso", "iso!", "trn", "trn!", "ref", "val", "box", "tag"};

  static constexpr const char* readable_caps[] =
    {"iso", "trn", "ref", "val", "box"};

  void add_shape(const std::string& type, bool lone_isect)
  {
    shapes.push_back({"h" + std::to_string(shapes.size()), type,
      lone_isect});
  }

  void build_shapes()
  {
    const char* traits[] = {"T", "U", "V"};
    std::vector<std::string> members;

    for(const char* t : traits)
    {
      for(const char* c : caps)
        members.push_back(std::string(t) + " " + c);
    }

    // Unions of one or two members.
    for(size_t i = 0; i < members.size(); i++)
    {
      add_shape(members[i], false);

      for(size_t j = i + 1; j < members.size(); j++)
        add_shape("(" + members[i] + " | " + members[j] + ")", false);
    }

    // Unions of three members, one per trait.
    for(const char* a : caps)
    {
      for(const char* b : caps)
      {
        for(const char* c : caps)
        {
          add_shape(std::string("(T ") + a + " | U " + b + " | V " + c + ")",
            false);
        }
      }
    }

    // Intersections of three parts, alone and beside a ref or val member.
    for(const char* c : caps)
    {
      std::string x = std::string("(T ") + c + " & U " + c + " & V " + c + ")";
      add_shape(x, true);
      add_shape("(" + x + " | V ref)", false);
      add_shape("(" + x + " | V val)", false);
    }

    // Type aliases of intersections, as written and with a capability or !.
    for(const char* alias : {"TU", "TUAlias"})
    {
      std::string a = alias;
      add_shape(a, true);
      add_shape("(" + a + " | V val)", false);
      add_shape("(" + a + "! | V val)", false);
      add_shape("(" + a + " val | V ref)", false);
    }

    // Intersections: alone, beside None, and beside one other member.
    for(const char* c : caps)
    {
      std::string x = std::string("(T ") + c + " & U " + c + ")";
      add_shape(x, true);
      add_shape("(" + x + " | None)", false);

      for(const char* other : caps)
        add_shape("(" + x + " | V " + other + ")", false);
    }
  }

  std::string build_source()
  {
    std::string src = "trait T\ntrait U\ntrait V\n"
      "type TU is (T iso & U iso)\n"
      "type TUAlias is (T iso! & U iso!)\n";

    // One class for each subset of {T, U, V}, including the empty one.
    const char* traits[] = {"T", "U", "V"};

    for(int bits = 0; bits < 8; bits++)
    {
      std::string name = "K" + std::to_string(bits);
      std::string provides;

      for(int t = 0; t < 3; t++)
      {
        if((bits & (1 << t)) == 0)
          continue;

        provides += provides.empty() ? " is (" : " & ";
        provides += traits[t];
      }

      if(!provides.empty())
        provides += ")";

      src += "class " + name + provides + "\n";
      classes.push_back(name);
    }

    src += "interface Test\n  fun z(\n";

    for(const shape_t& s : shapes)
      src += "    " + s.name + ": " + s.type + ",\n";

    for(const std::string& k : classes)
    {
      for(const char* c : readable_caps)
        src += "    p" + k + "_" + c + ": " + k + " " + c + ",\n";
    }

    src += "    last: None)";
    return src;
  }

  // Whether the checker accepts code that takes `pattern` out of `operand` by
  // `match` or by `as`.
  bool extracts(ast_t* operand, ast_t* pattern)
  {
    return
      (is_matchtype_with_consumed_pattern(operand, pattern, NULL, &opt) ==
        MATCHTYPE_ACCEPT) ||
      (is_matchtype(operand, pattern, NULL, &opt) == MATCHTYPE_ACCEPT);
  }

  // Whether the checker accepts code that takes `pattern` out of `holder` after
  // consuming it.
  bool extracts_consumed(ast_t* holder, ast_t* pattern)
  {
    ast_t* consumed = consume_type(holder, TK_NONE, true, NULL, &opt);
    EXPECT_NE((void*)NULL, consumed);

    if(consumed == NULL)
      return false;

    bool r = extracts(consumed, pattern);

    if(consumed != holder)
      ast_free_unattached(consumed);

    return r;
  }

  // Whether code can take `pattern` out of a lone intersection by assigning
  // the intersection to one of its parts first.
  bool extracts_through_part(ast_t* isect, ast_t* pattern)
  {
    if(ast_id(isect) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(isect);

      if(unfolded == NULL)
        return false;

      bool r = extracts_through_part(unfolded, pattern);
      ast_free_unattached(unfolded);
      return r;
    }

    for(ast_t* part = ast_child(isect); part != NULL;
      part = ast_sibling(part))
    {
      ast_t* assigned = consume_type(part, TK_NONE, true, NULL, &opt);
      EXPECT_NE((void*)NULL, assigned);

      if(assigned == NULL)
        continue;

      bool r = extracts(assigned, pattern);

      if(assigned != part)
        ast_free_unattached(assigned);

      if(r)
        return true;
    }

    return false;
  }

  static bool member_can_be_foreign(ast_t* member)
  {
    if(ast_id(member) != TK_ISECTTYPE)
      return is_cap_alias_compat_cap(cap_single(member), TK_ISO);

    for(ast_t* part = ast_child(member); part != NULL;
      part = ast_sibling(part))
    {
      if(!is_cap_alias_compat_cap(cap_single(part), TK_ISO))
        return false;
    }

    return true;
  }

  // Code can take a value of an intersection out through any part, so a
  // ref or box part allows a local writable alias.
  static bool member_allows_local_write(ast_t* member)
  {
    if(ast_id(member) != TK_ISECTTYPE)
      return is_cap_alias_compat_cap(cap_single(member), TK_REF);

    for(ast_t* part = ast_child(member); part != NULL;
      part = ast_sibling(part))
    {
      token_id cap = cap_single(part);

      if((cap == TK_REF) || (cap == TK_BOX))
        return true;
    }

    return false;
  }
};

TEST_F(TraceModeHarnessTest, RuleAgreesWithChecker)
{
  build_shapes();
  std::string src = build_source();
  TEST_COMPILE(src.c_str());

  // A and B disagreements that come from known checker bugs, as
  // "holder / class: check", each with a comment naming its issue.
  const std::set<std::string> known = {};

  std::set<std::string> found;
  std::vector<std::string> failures;
  size_t readable_pairs = 0;
  size_t writable_pairs = 0;

  // type_of walks the program until it finds the name, so look up the types of
  // the classes once and not for each shape.
  std::map<std::string, ast_t*> class_types;

  for(const std::string& k : classes)
  {
    for(const char* c : readable_caps)
    {
      std::string name = "p" + k + "_" + c;
      class_types[name] = type_of(name.c_str());
    }
  }

  for(const shape_t& s : shapes)
  {
    ast_t* holder = type_of(s.name.c_str());
    ASSERT_NE((void*)NULL, holder) << s.type;

    std::vector<ast_t*> members;

    if(ast_id(holder) == TK_UNIONTYPE)
    {
      for(ast_t* m = ast_child(holder); m != NULL; m = ast_sibling(m))
        members.push_back(m);
    } else {
      members.push_back(holder);
    }

    for(const std::string& k : classes)
    {
      ast_t* k_ref = class_types["p" + k + "_ref"];
      std::vector<ast_t*> live;

      for(ast_t* m : members)
      {
        if(is_subtype_ignore_cap(k_ref, m, NULL, &opt))
          live.push_back(m);
      }

      std::set<std::string> readable;

      for(const char* c : readable_caps)
      {
        ast_t* pattern = class_types["p" + k + "_" + c];

        // Assigning H to a part reads only a value that H holds, so this path
        // counts only when K has a live member.
        if(extracts_consumed(holder, pattern) ||
          (s.lone_isect && !live.empty() &&
            extracts_through_part(holder, pattern)))
          readable.insert(c);
      }

      std::string where = s.type + " / " + k + ": ";

      if(live.empty())
      {
        if(!readable.empty())
          failures.push_back(where + "readable with no live member");

        continue;
      }

      trace_caps_t caps = {false, false, false, false, false};

      for(ast_t* m : live)
        trace_caps_add(&caps, trace_member_cap(m));

      int mode = trace_caps_mode(&caps);

      if(!readable.empty() && (mode == PONY_TRACE_OPAQUE))
        found.insert(where + "A");

      bool writable = (readable.count("iso") > 0) ||
        (readable.count("trn") > 0) || (readable.count("ref") > 0);

      if(!readable.empty())
        readable_pairs++;

      if(writable)
        writable_pairs++;

      if(writable && (mode != PONY_TRACE_MUTABLE))
        found.insert(where + "B");

      for(ast_t* m : live)
      {
        if(member_can_be_foreign(m) && (mode != PONY_TRACE_OPAQUE))
          failures.push_back(where + "S1");

        if((mode == PONY_TRACE_IMMUTABLE) && member_allows_local_write(m))
          failures.push_back(where + "S2");
      }
    }
  }

  // A and B only run where code can read the class, so they need the oracle
  // to accept something.
  ASSERT_LT(0u, readable_pairs);
  ASSERT_LT(0u, writable_pairs);

  for(const std::string& f : failures)
    ADD_FAILURE() << f;

  for(const std::string& f : found)
  {
    if(known.count(f) == 0)
      ADD_FAILURE() << "the rule disagrees with the checker (a rule bug, "
        "unless a checker issue explains it): " << f;
  }

  for(const std::string& f : known)
  {
    if(found.count(f) == 0)
      ADD_FAILURE() << "listed disagreement no longer happens: " << f;
  }
}
