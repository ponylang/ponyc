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
    trace_caps_t caps = {false, false, false, false};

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
  trace_caps_t tag_val = {false, false, false, false};
  trace_caps_add(&tag_val, TK_TAG);
  trace_caps_add(&tag_val, TK_VAL);
  ASSERT_EQ(PONY_TRACE_OPAQUE, trace_caps_mode(&tag_val));

  trace_caps_t box_val = {false, false, false, false};
  trace_caps_add(&box_val, TK_BOX);
  trace_caps_add(&box_val, TK_VAL);
  ASSERT_EQ(PONY_TRACE_MUTABLE, trace_caps_mode(&box_val));

  trace_caps_t ref_iso = {false, false, false, false};
  trace_caps_add(&ref_iso, TK_ISO);
  trace_caps_add(&ref_iso, TK_REF);
  ASSERT_EQ(PONY_TRACE_MUTABLE, trace_caps_mode(&ref_iso));

  trace_caps_t val_only = {false, false, false, false};
  trace_caps_add(&val_only, TK_VAL);
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, trace_caps_mode(&val_only));

  trace_caps_t iso_val = {false, false, false, false};
  trace_caps_add(&iso_val, TK_ISO);
  trace_caps_add(&iso_val, TK_VAL);
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, trace_caps_mode(&iso_val));

  trace_caps_t iso_trn = {false, false, false, false};
  trace_caps_add(&iso_trn, TK_TRN);
  trace_caps_add(&iso_trn, TK_ISO);
  ASSERT_EQ(PONY_TRACE_MUTABLE, trace_caps_mode(&iso_trn));
}

// Code can take a tuple out through a live iso or trn empty-interface member
// and write its leaves, and a tuple member with val elements can hold the
// same tuple. So every immutable leaf becomes mutable, whatever the other
// leaves' modes, and opaque leaves stay opaque.
TEST_F(TraceModeTest, UniqueTupleLeaves)
{
  int shared[] = {PONY_TRACE_IMMUTABLE, PONY_TRACE_MUTABLE};
  trace_unique_tuple_modes(shared, 2);
  ASSERT_EQ(PONY_TRACE_MUTABLE, shared[0]);
  ASSERT_EQ(PONY_TRACE_MUTABLE, shared[1]);

  int frozen[] = {PONY_TRACE_IMMUTABLE, PONY_TRACE_IMMUTABLE};
  trace_unique_tuple_modes(frozen, 2);
  ASSERT_EQ(PONY_TRACE_MUTABLE, frozen[0]);
  ASSERT_EQ(PONY_TRACE_MUTABLE, frozen[1]);

  int with_tag[] =
    {PONY_TRACE_OPAQUE, PONY_TRACE_IMMUTABLE, PONY_TRACE_MUTABLE};
  trace_unique_tuple_modes(with_tag, 3);
  ASSERT_EQ(PONY_TRACE_OPAQUE, with_tag[0]);
  ASSERT_EQ(PONY_TRACE_MUTABLE, with_tag[1]);
  ASSERT_EQ(PONY_TRACE_MUTABLE, with_tag[2]);

  int opaque_and_val[] = {PONY_TRACE_OPAQUE, PONY_TRACE_IMMUTABLE};
  trace_unique_tuple_modes(opaque_and_val, 2);
  ASSERT_EQ(PONY_TRACE_OPAQUE, opaque_and_val[0]);
  ASSERT_EQ(PONY_TRACE_MUTABLE, opaque_and_val[1]);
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
    "    isect_iso_alias_val: (T iso! & U val),\n"
    "    isect_iso_trn_val: ((T iso & U trn) | V val),\n"
    "    isect_iso_ref_val: ((T iso & U ref) | V val),\n"
    "    isect_string_iso_tag: (String iso & Any tag),\n"
    "    isect_marker_show: (Marker tag & Show val),\n"
    "    isect_string_box_box: (String box & Any box),\n"
    "    isect_tag_tag: (T tag & U tag),\n"
    "    isect_val_box: (T val & U box),\n"
    "    isect_iso_val: (T iso & U val),\n"
    "    isect_trn_val: (T trn & U val),\n"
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

  // The iso! part counts as tag, so the intersection is val.
  ASSERT_EQ(TK_VAL, trace_member_cap(type_of("isect_iso_alias_val")));
  ASSERT_EQ(PONY_TRACE_IMMUTABLE,
    mode_all_live(type_of("isect_iso_alias_val")));
  ASSERT_EQ(PONY_TRACE_IMMUTABLE,
    mode_all_live(type_of("isect_iso_trn_val")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("isect_iso_ref_val")));

  // Code can take a (String iso & Any tag) out as a String iso and write to
  // it, so the tag part doesn't make it opaque.
  ASSERT_EQ(PONY_TRACE_MUTABLE,
    mode_all_live(type_of("isect_string_iso_tag")));
  ASSERT_EQ(PONY_TRACE_IMMUTABLE,
    mode_all_live(type_of("isect_marker_show")));
  ASSERT_EQ(PONY_TRACE_MUTABLE,
    mode_all_live(type_of("isect_string_box_box")));
  ASSERT_EQ(PONY_TRACE_OPAQUE, mode_all_live(type_of("isect_tag_tag")));

  // An intersection that mixes val with another capability has a writable
  // part or a box part, so it counts as ref.
  ASSERT_EQ(TK_REF, trace_member_cap(type_of("isect_val_box")));
  ASSERT_EQ(TK_REF, trace_member_cap(type_of("isect_iso_val")));
  ASSERT_EQ(TK_REF, trace_member_cap(type_of("isect_trn_val")));

  // ^ is dropped.
  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("eph_iso_val")));
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("eph_trn_ref")));
}

TEST_F(TraceModeTest, TypeAliasMember)
{
  const char* src =
    "trait T\n"
    "trait U\n"
    "type Unique is (T iso & U trn)\n"
    "interface Test\n"
    "  fun z(\n"
    "    aliased: (Unique | U val),\n"
    "    aliased_alias: (Unique! | U val),\n"
    "    aliased_val: (Unique val | U ref),\n"
    "    isect_alias: (Unique & U tag))";

  TEST_COMPILE(src);

  ASSERT_EQ(PONY_TRACE_IMMUTABLE, mode_all_live(type_of("aliased")));
  // Unique! unfolds to (T iso! & U trn!): tag and box, so ref.
  ASSERT_EQ(PONY_TRACE_MUTABLE, mode_all_live(type_of("aliased_alias")));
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
    "interface Test\n"
    "  fun z(\n"
    "    plain: ((Foo ref, U8) | Foo val | Any val | Show box | None),\n"
    "    tag_isect: ((Foo ref, U8) & Any tag),\n"
    "    union_isect: (((Foo ref, U8) | (U8, U8, U8)) & Any val),\n"
    "    tuple_isect: ((Foo ref, U8) & (Any val, U8)),\n"
    "    arity_isect: ((Foo ref, U8) & (U8, U8, U8)),\n"
    "    nonempty_isect: ((Foo ref, U8) & Show val),\n"
    "    object_isect: ((Foo ref, U8) & Foo val),\n"
    "    iface_isect: ((Any val & Any tag) | (T val & Any val)),\n"
    "    aliased: (Pair | Any iso),\n"
    "    nested: (((Foo ref, U8) | None) & (Any box | T ref)),\n"
    "    nested_isect: ((Foo ref, U8) & ((Any val & Any tag) | T val)),\n"
    "    alias_tuple_part: (Pair & Any val),\n"
    "    alias_iface_part: ((Foo ref, U8) & AnyVal),\n"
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

  // An empty interface intersected with a tuple goes into each element.
  EXPECT_EQ("T: ((Foo ref & Any tag), (U8 val & Any tag)) I:",
    split("tag_isect"));

  // Distributed over the union first.
  EXPECT_EQ("T: ((Foo ref & Any val), (U8 val & Any val)) "
    "((U8 val & Any val), (U8 val & Any val), (U8 val & Any val)) I:",
    split("union_isect"));

  // Two tuples of one arity intersect element by element.
  EXPECT_EQ("T: ((Foo ref & Any val), (U8 val & U8 val)) I:",
    split("tuple_isect"));

  // Tuples of different arities, or a tuple and a non-empty interface or a
  // class, can't hold a tuple together.
  EXPECT_EQ("T: I:", split("arity_isect"));
  EXPECT_EQ("T: I:", split("nonempty_isect"));
  EXPECT_EQ("T: I:", split("object_isect"));

  // An intersection of empty interfaces holds a tuple whole; one with a trait
  // can't.
  EXPECT_EQ("T: I: (Any val & Any tag)", split("iface_isect"));

  EXPECT_EQ("T: (Foo ref, U8 val) I: Any iso", split("aliased"));

  // ((A | None) & (B | C)): only the (tuple & Any box) combination remains.
  EXPECT_EQ("T: ((Foo ref & Any box), (U8 val & Any box)) I:",
    split("nested"));

  // An intersection of empty interfaces chosen from a union part goes into
  // each element as its parts.
  EXPECT_EQ("T: ((Foo ref & Any val & Any tag), "
    "(U8 val & Any val & Any tag)) I:", split("nested_isect"));

  // An alias as an intersection part counts as the type it names.
  EXPECT_EQ("T: ((Foo ref & Any val), (U8 val & Any val)) I:",
    split("alias_tuple_part"));
  EXPECT_EQ("T: ((Foo ref & Any val), (U8 val & Any val)) I:",
    split("alias_iface_part"));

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

    // Intersections of three parts, alone and beside a val member.
    for(const char* a : caps)
    {
      for(const char* b : caps)
      {
        std::string x = std::string("(T ") + a + " & U " + b + " & V val)";
        add_shape(x, true);
        add_shape("(" + x + " | V ref)", false);
      }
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
    for(const char* a : caps)
    {
      for(const char* b : caps)
      {
        std::string x = std::string("(T ") + a + " & U " + b + ")";
        add_shape(x, true);
        add_shape("(" + x + " | None)", false);
        add_shape("(" + x + " | V val)", false);
        add_shape("(" + x + " | V ref)", false);
        add_shape("(" + x + " | V tag)", false);
      }
    }
  }

  std::string build_source()
  {
    std::string src = "trait T\ntrait U\ntrait V\n"
      "type TU is (T iso & U trn)\n"
      "type TUAlias is (T iso! & U val)\n";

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
    bool r;

    // An intersection with incompatible parts can't be consumed. Code can
    // only use the holder itself.
    if(consumed == NULL)
      return extracts(holder, pattern);

    r = extracts(consumed, pattern);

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

    ast_t* consumed = consume_type(isect, TK_NONE, true, NULL, &opt);
    bool can_consume = consumed != NULL;

    if((consumed != NULL) && (consumed != isect))
      ast_free_unattached(consumed);

    for(ast_t* part = ast_child(isect); part != NULL;
      part = ast_sibling(part))
    {
      // With incompatible parts, code can only assign the alias.
      ast_t* assigned = can_consume ?
        consume_type(part, TK_NONE, true, NULL, &opt) : alias(part, &opt);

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
      ast_t* k_ref = type_of(("p" + k + "_ref").c_str());
      std::vector<ast_t*> live;

      for(ast_t* m : members)
      {
        if(is_subtype_ignore_cap(k_ref, m, NULL, &opt))
          live.push_back(m);
      }

      std::set<std::string> readable;

      for(const char* c : readable_caps)
      {
        ast_t* pattern = type_of(("p" + k + "_" + c).c_str());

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

      trace_caps_t caps = {false, false, false, false};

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
