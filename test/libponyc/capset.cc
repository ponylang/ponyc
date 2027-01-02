#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include <type/cap.h>
#include <type/reify.h>
#include <type/subtype.h>
#include <type/typeparam.h>
#include <type/viewpoint.h>

#include "util.h"

// Tests of capset_t, typeparam_capset, typeparam_permitted_capset,
// cap_param_replay_split, cap_changes_equal, and cap_param_equal.

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

static const cap_member_t states[] = {{TK_ISO, TK_EPHEMERAL}, {TK_ISO, TK_NONE},
  {TK_TRN, TK_EPHEMERAL}, {TK_TRN, TK_NONE}, {TK_REF, TK_NONE},
  {TK_VAL, TK_NONE}, {TK_BOX, TK_NONE}, {TK_TAG, TK_NONE}};

static const token_id all_caps[] = {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX,
  TK_TAG, TK_CAP_READ, TK_CAP_SEND, TK_CAP_SHARE, TK_CAP_ALIAS, TK_CAP_ANY};

static const token_id all_ephs[] = {TK_NONE, TK_EPHEMERAL, TK_ALIASED};

// The members of `set` as text, such as "iso^ val".
static std::string text(capset_t set)
{
  std::string out;

  for(const cap_member_t& s : states)
  {
    if((set & capset_of(s.cap, s.eph)) != 0)
      out += (out.empty() ? "" : " ") + std::string(cap_print(s.cap)) +
        cap_print(s.eph);
  }

  return out;
}

class CapSetTest : public PassTest
{
protected:
  // The first `id` in `ast`.
  static ast_t* find(ast_t* ast, token_id id)
  {
    if((ast == NULL) || (ast_id(ast) == id))
      return ast;

    for(ast_t* child = ast_child(ast); child != NULL;
      child = ast_sibling(child))
    {
      ast_t* found = find(child, id);

      if(found != NULL)
        return found;
    }

    return NULL;
  }

  static ast_t* enclosing_method(ast_t* ast)
  {
    while(ast_id(ast) != TK_FUN)
      ast = ast_parent(ast);

    return ast;
  }

  // The type parameter in `store`, which an iftype or a guard makes, that
  // narrows `tp`.
  static ast_t* narrowing_of(ast_t* store, ast_t* tp)
  {
    for(ast_t* n = ast_child(store); n != NULL; n = ast_sibling(n))
    {
      if(typeparam_root(n) == tp)
        return n;
    }

    return NULL;
  }

  // An Obj with the capability `s`.
  ast_t* argument(const cap_member_t& s)
  {
    ast_t* type = ast_dup(type_of("argument"));
    type_replace_cap(type, s.cap);
    type_set_eph(type, s.eph);
    return type;
  }

  // The capabilities of the type arguments for the type parameter `index` of
  // `method` that ponyc accepts: each constraint holds, with some type argument
  // for the other type parameters, and so does the condition `sub <: super`.
  // Without a condition, both are NULL.
  capset_t accepted(ast_t* method, size_t index, ast_t* sub, ast_t* super)
  {
    ast_t* typeparams = ast_childidx(method, 2);
    size_t count = ast_childcount(typeparams);
    size_t combinations = 1;
    capset_t result = CAPSET_NONE;

    for(size_t i = 0; i < count; i++)
      combinations *= 8;

    for(size_t c = 0; c < combinations; c++)
    {
      ast_t* typeargs = ast_from(typeparams, TK_TYPEARGS);
      cap_member_t mine = states[0];
      size_t rest = c;

      for(size_t i = 0; i < count; i++, rest /= 8)
      {
        ast_append(typeargs, argument(states[rest % 8]));

        if(i == index)
          mine = states[rest % 8];
      }

      bool ok = typeargs_meet_constraints(typeparams, typeargs, &opt);

      if(ok && (sub != NULL))
      {
        ast_t* r_sub = reify(sub, typeparams, typeargs, &opt, true);
        ast_t* r_super = reify(super, typeparams, typeargs, &opt, true);
        ok = is_subtype_constraint(r_sub, r_super, NULL, &opt);
        ast_free_unattached(r_sub);
        ast_free_unattached(r_super);
      }

      if(ok)
        result |= capset_of(mine.cap, mine.eph);

      ast_free_unattached(typeargs);
    }

    return result;
  }
};


TEST_F(CapSetTest, SetOfEachCapability)
{
  // From the language design: `!` makes an iso a tag and a trn a box, and `^`
  // makes an iso and a trn ephemeral.
  struct
  {
    token_id cap;
    const char* plain;
    const char* ephemeral;
    const char* aliased;
  } const rows[] = {
    {TK_ISO, "iso", "iso^", "tag"},
    {TK_TRN, "trn", "trn^", "box"},
    {TK_REF, "ref", "ref", "ref"},
    {TK_VAL, "val", "val", "val"},
    {TK_BOX, "box", "box", "box"},
    {TK_TAG, "tag", "tag", "tag"},
    {TK_CAP_READ, "ref val box", "ref val box", "ref val box"},
    {TK_CAP_SEND, "iso val tag", "iso^ val tag", "val tag"},
    {TK_CAP_SHARE, "val tag", "val tag", "val tag"},
    {TK_CAP_ALIAS, "ref val box tag", "ref val box tag", "ref val box tag"},
    {TK_CAP_ANY, "iso trn ref val box tag", "iso^ trn^ ref val box tag",
      "ref val box tag"},
    {TK_CAP_SEND_STAR, "iso^ iso val tag", "iso^ val tag", "iso val tag"},
    {TK_CAP_ANY_STAR, "iso^ iso trn^ trn ref val box tag",
      "iso^ trn^ ref val box tag", "iso trn ref val box tag"}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(cap_print(row.cap));
    EXPECT_EQ(row.plain, text(capset_of(row.cap, TK_NONE)));
    EXPECT_EQ(row.ephemeral, text(capset_of(row.cap, TK_EPHEMERAL)));
    EXPECT_EQ(row.aliased, text(capset_of(row.cap, TK_ALIASED)));
  }

  EXPECT_EQ(CAPSET_NONE, capset_of(TK_NONE, TK_NONE));
}

TEST_F(CapSetTest, MembersKeepTheEphemerality)
{
  for(token_id cap : all_caps)
  {
    for(token_id eph : all_ephs)
    {
      SCOPED_TRACE(std::string(cap_print(cap)) + cap_print(eph));
      cap_member_t members[CAP_MEMBERS_MAX];
      int count = cap_members(cap, eph, members);
      capset_t together = CAPSET_NONE;
      ASSERT_LT(0, count);

      for(int i = 0; i < count; i++)
      {
        EXPECT_FALSE(is_cap_set(members[i].cap));
        EXPECT_EQ(eph, members[i].eph);
        together |= capset_of(members[i].cap, members[i].eph);
      }

      EXPECT_EQ(text(capset_of(cap, eph)), text(together));
    }
  }

  cap_member_t members[CAP_MEMBERS_MAX];
  EXPECT_EQ(0, cap_members(TK_NONE, TK_NONE, members));
}

TEST_F(CapSetTest, MembersOfEachSet)
{
  for(int i = 0; i < 256; i++)
  {
    capset_t set = (capset_t)i;
    cap_member_t members[CAP_MEMBERS_MAX];
    int count = capset_members(set, members);
    capset_t together = CAPSET_NONE;

    for(int m = 0; m < count; m++)
    {
      capset_t one = capset_of(members[m].cap, members[m].eph);
      EXPECT_FALSE(is_cap_set(members[m].cap));
      EXPECT_EQ(0, together & one);
      together |= one;
    }

    EXPECT_EQ(text(set), text(together));
  }
}

TEST_F(CapSetTest, PermittedMembersOfEachSet)
{
  for(int i = 0; i < 256; i++)
  {
    capset_t set = (capset_t)i;
    bool has_tag = (set & CAPSET_TAG) != 0;
    bool has_box = (set & CAPSET_BOX) != 0;

    cap_member_t expected[CAP_PERMITTED_MEMBERS_MAX];
    int expected_count = capset_members(set, expected);

    if(has_tag)
    {
      expected[expected_count].cap = TK_ISO;
      expected[expected_count].eph = TK_ALIASED;
      expected_count++;
    }

    if(has_box)
    {
      expected[expected_count].cap = TK_TRN;
      expected[expected_count].eph = TK_ALIASED;
      expected_count++;
    }

    cap_member_t permitted[CAP_PERMITTED_MEMBERS_MAX];
    int perm_count = capset_permitted_members(set, permitted);
    ASSERT_EQ(expected_count, perm_count);

    for(int m = 0; m < perm_count; m++)
    {
      for(int n = m + 1; n < perm_count; n++)
        EXPECT_FALSE((permitted[m].cap == permitted[n].cap) &&
          (permitted[m].eph == permitted[n].eph));

      bool found = false;
      for(int k = 0; k < expected_count; k++)
      {
        if((permitted[m].cap == expected[k].cap) &&
          (permitted[m].eph == expected[k].eph))
          found = true;
      }

      EXPECT_TRUE(found);
    }
  }
}

TEST_F(CapSetTest, NameIsExact)
{
  size_t named = 0;

  for(int i = 0; i < 256; i++)
  {
    capset_t set = (capset_t)i;
    token_id cap = TK_NONE;
    token_id eph = TK_NONE;

    if(!capset_name(set, &cap, &eph))
      continue;

    named++;
    EXPECT_EQ(text(set), text(capset_of(cap, eph)));
  }

  // The eight single capabilities, the seven sets, #send^ and #any^.
  EXPECT_EQ(17u, named);

  for(token_id cap : all_caps)
  {
    token_id n_cap;
    token_id n_eph;
    ASSERT_TRUE(capset_name(capset_of(cap, TK_NONE), &n_cap, &n_eph));
    EXPECT_EQ(cap, n_cap);
    EXPECT_EQ(TK_NONE, n_eph);
  }

  token_id cap;
  token_id eph;
  EXPECT_FALSE(capset_name(CAPSET_NONE, &cap, &eph));
  EXPECT_FALSE(capset_name(CAPSET_ISO_EPH | CAPSET_TAG, &cap, &eph));
}

// The tests of #send* and #any* have their expected results written out from
// the language design.

typedef struct cap_eph_t
{
  token_id cap;
  token_id eph;
} cap_eph_t;

// Every capability that isn't #send* or #any*, after `!` and `^` are applied.
static const cap_eph_t plain[] = {{TK_ISO, TK_EPHEMERAL}, {TK_ISO, TK_NONE},
  {TK_TRN, TK_EPHEMERAL}, {TK_TRN, TK_NONE}, {TK_REF, TK_NONE},
  {TK_VAL, TK_NONE}, {TK_BOX, TK_NONE}, {TK_TAG, TK_NONE},
  {TK_CAP_READ, TK_NONE}, {TK_CAP_SEND, TK_EPHEMERAL}, {TK_CAP_SEND, TK_NONE},
  {TK_CAP_SHARE, TK_NONE}, {TK_CAP_ALIAS, TK_NONE}, {TK_CAP_ANY, TK_EPHEMERAL},
  {TK_CAP_ANY, TK_NONE}};

static const token_id stars[] = {TK_CAP_SEND_STAR, TK_CAP_ANY_STAR};

static std::string name(token_id cap, token_id eph)
{
  return std::string(cap_print(cap)) + cap_print(eph);
}

TEST_F(CapSetTest, StarMembersHaveTheirOwnEphemerality)
{
  cap_member_t members[CAP_MEMBERS_MAX];
  std::string send;
  std::string any;

  int count = cap_members(TK_CAP_SEND_STAR, TK_NONE, members);

  for(int i = 0; i < count; i++)
    send += name(members[i].cap, members[i].eph) + " ";

  count = cap_members(TK_CAP_ANY_STAR, TK_NONE, members);

  for(int i = 0; i < count; i++)
    any += name(members[i].cap, members[i].eph) + " ";

  EXPECT_EQ("iso val tag iso^ ", send);
  EXPECT_EQ("iso trn ref val box tag iso^ trn^ ", any);
}

TEST_F(CapSetTest, StarSubtyping)
{
  // Each member of the sub has to be a subtype of each member of the super. A
  // tag is above all of them, and an iso^ is below all of them.
  for(token_id star : stars)
  {
    for(const cap_eph_t& p : plain)
    {
      SCOPED_TRACE(name(star, TK_NONE) + " and " + name(p.cap, p.eph));
      bool tag = p.cap == TK_TAG;
      bool iso_eph = (p.cap == TK_ISO) && (p.eph == TK_EPHEMERAL);
      EXPECT_EQ(tag, is_cap_sub_cap(star, TK_NONE, p.cap, p.eph));
      EXPECT_EQ(iso_eph, is_cap_sub_cap(p.cap, p.eph, star, TK_NONE));
      EXPECT_EQ(tag, is_cap_sub_cap_bound(star, TK_NONE, p.cap, p.eph));
      EXPECT_EQ(iso_eph, is_cap_sub_cap_bound(p.cap, p.eph, star, TK_NONE));
    }

    for(token_id other : stars)
    {
      EXPECT_FALSE(is_cap_sub_cap(star, TK_NONE, other, TK_NONE));
      EXPECT_FALSE(is_cap_sub_cap_bound(star, TK_NONE, other, TK_NONE));
    }

    EXPECT_FALSE(is_cap_sub_cap(TK_NONE, TK_NONE, star, TK_NONE));
    EXPECT_FALSE(is_cap_sub_cap_bound(TK_NONE, TK_NONE, star, TK_NONE));
    EXPECT_FALSE(is_cap_sub_cap_bound(star, TK_NONE, TK_NONE, TK_NONE));
  }
}

TEST_F(CapSetTest, StarConstraints)
{
  // What #send* allows. #any* allows everything.
  const std::string send = " iso^ iso val tag #send^ #send #share ";

  auto test = is_cap_sub_cap_constraint;

  for(const cap_eph_t& p : plain)
  {
    SCOPED_TRACE(name(p.cap, p.eph));
    bool in_send = send.find(" " + name(p.cap, p.eph) + " ") !=
      std::string::npos;
    EXPECT_EQ(in_send, test(p.cap, p.eph, TK_CAP_SEND_STAR, TK_NONE));
    EXPECT_TRUE(test(p.cap, p.eph, TK_CAP_ANY_STAR, TK_NONE));

    // No other set has both iso^ and iso.
    EXPECT_FALSE(test(TK_CAP_SEND_STAR, TK_NONE, p.cap, p.eph));
    EXPECT_FALSE(test(TK_CAP_ANY_STAR, TK_NONE, p.cap, p.eph));
  }

  EXPECT_TRUE(test(TK_CAP_SEND_STAR, TK_NONE, TK_CAP_SEND_STAR, TK_NONE));
  EXPECT_TRUE(test(TK_CAP_SEND_STAR, TK_NONE, TK_CAP_ANY_STAR, TK_NONE));
  EXPECT_TRUE(test(TK_CAP_ANY_STAR, TK_NONE, TK_CAP_ANY_STAR, TK_NONE));
  EXPECT_FALSE(test(TK_CAP_ANY_STAR, TK_NONE, TK_CAP_SEND_STAR, TK_NONE));
  EXPECT_FALSE(test(TK_NONE, TK_NONE, TK_CAP_ANY_STAR, TK_NONE));
  EXPECT_FALSE(test(TK_CAP_ANY_STAR, TK_NONE, TK_NONE, TK_NONE));
}

TEST_F(CapSetTest, StarCompatibility)
{
  // An iso is only compatible with an iso and a tag, and each set has a val
  // too. Without `allow_ephemeral`, an iso^ is compatible with nothing.
  for(token_id star : stars)
  {
    for(const cap_eph_t& p : plain)
    {
      SCOPED_TRACE(name(star, TK_NONE) + " and " + name(p.cap, p.eph));
      bool tag = p.cap == TK_TAG;
      EXPECT_EQ(tag, is_cap_compat_cap(star, TK_NONE, p.cap, p.eph, true));
      EXPECT_EQ(tag, is_cap_compat_cap(p.cap, p.eph, star, TK_NONE, true));
      EXPECT_FALSE(is_cap_compat_cap(star, TK_NONE, p.cap, p.eph, false));
      EXPECT_FALSE(is_cap_compat_cap(p.cap, p.eph, star, TK_NONE, false));
    }

    for(token_id other : stars)
      EXPECT_FALSE(is_cap_compat_cap(star, TK_NONE, other, TK_NONE, true));

    EXPECT_FALSE(is_cap_compat_cap(star, TK_NONE, TK_NONE, TK_NONE, true));
  }
}

TEST_F(CapSetTest, StarThroughAViewpoint)
{
  struct
  {
    token_id cap;
    token_id eph;

    // How #send* and #any* look through it: the upper bounds, then the lower.
    const char* upper[2];
    const char* lower[2];
  } const rows[] = {
    {TK_ISO, TK_NONE, {"#send*", "#send*"}, {"#send*", "#send*"}},
    {TK_ISO, TK_EPHEMERAL, {"#send^", "#send^"}, {"#send^", "#send^"}},

    // #any* gives each capability but ref, and no set is that.
    {TK_TRN, TK_NONE, {"#send*", "tag"}, {"#send*", "iso^"}},

    // #any* gives iso^, trn^, val and tag.
    {TK_TRN, TK_EPHEMERAL, {"#send^", "tag"}, {"#send^", "iso^"}},
    {TK_REF, TK_NONE, {"#send*", "#any*"}, {"#send*", "#any*"}},
    {TK_VAL, TK_NONE, {"#share", "#share"}, {"#share", "#share"}},

    // #any* gives val, box and tag.
    {TK_BOX, TK_NONE, {"#share", "tag"}, {"#share", "val"}},
    {TK_TRN, TK_ALIASED, {"#share", "tag"}, {"#share", "val"}},

    // A ref keeps each capability, and what a val and a box give is among them.
    {TK_CAP_READ, TK_NONE, {"#send*", "#any*"}, {"#send*", "#any*"}}
  };

  for(const auto& row : rows)
  {
    for(int i = 0; i < 2; i++)
    {
      SCOPED_TRACE(name(row.cap, row.eph) + "->" + cap_print(stars[i]));
      token_id cap = stars[i];
      token_id eph = TK_NONE;
      ASSERT_TRUE(cap_view_upper(row.cap, row.eph, &cap, &eph));
      EXPECT_EQ(row.upper[i], name(cap, eph));

      cap = stars[i];
      eph = TK_NONE;
      ASSERT_TRUE(cap_view_lower(row.cap, row.eph, &cap, &eph));
      EXPECT_EQ(row.lower[i], name(cap, eph));
    }
  }

  // Nothing can be read through a tag, and each of these can be one.
  for(token_id left : {TK_TAG, TK_CAP_SEND, TK_CAP_SHARE, TK_CAP_ALIAS,
    TK_CAP_ANY, TK_CAP_SEND_STAR, TK_CAP_ANY_STAR})
  {
    for(token_id right : {TK_REF, TK_CAP_ANY, TK_CAP_ANY_STAR})
    {
      token_id cap = right;
      token_id eph = TK_NONE;
      EXPECT_FALSE(cap_view_upper(left, TK_NONE, &cap, &eph));
      EXPECT_FALSE(cap_view_lower(left, TK_NONE, &cap, &eph));
    }
  }
}

TEST_F(CapSetTest, StarProperties)
{
  // Every member has to be sendable. An iso^ is, and a ref isn't.
  EXPECT_TRUE(cap_sendable(TK_CAP_SEND_STAR));
  EXPECT_FALSE(cap_sendable(TK_CAP_ANY_STAR));

  for(token_id star : stars)
  {
    EXPECT_TRUE(is_cap_star(star));
    EXPECT_TRUE(is_cap_set(star));
    EXPECT_TRUE(cap_has_iso_or_trn(star));
    EXPECT_TRUE(cap_tracks_eph(star));
    EXPECT_FALSE(cap_mutable(star));
  }

  for(token_id cap : all_caps)
    EXPECT_FALSE(is_cap_star(cap));

  for(token_id into : {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG})
  {
    for(direction dir : {EXTRACT, WRITE})
    {
      EXPECT_EQ(cap_safetomove(into, TK_CAP_SEND, dir),
        cap_safetomove(into, TK_CAP_SEND_STAR, dir));
      EXPECT_EQ(cap_safetomove(into, TK_CAP_ANY, dir),
        cap_safetomove(into, TK_CAP_ANY_STAR, dir));
    }
  }
}

// `A` with the constraint `star`, with `ops` applied to it.
static ast_t* with_changes(ast_t* a, token_id star,
  const std::vector<cap_eph_op_t>& ops)
{
  ast_t* type = ast_dup(a);
  type_set_start_cap(type, star);

  // Record the changes in the type. A view through a ref changes nothing.
  type_view(type, CAPENTRY_VIEW_UPPER, star, TK_NONE, TK_REF, TK_NONE, TK_NONE,
    type);

  for(cap_eph_op_t op : ops)
    type_apply_eph(type, op, type);

  return type;
}

TEST_F(CapSetTest, StarWithChanges)
{
  TEST_COMPILE("trait Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #any](argument: A) => None\n");
  ast_t* a = type_of("argument");
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(a));

  // For #send*, an iso^ and an iso start apart. `!` makes the iso^ an iso, and
  // the iso a tag. `^` makes the iso an iso^, but not a tag.
  struct
  {
    const char* what;
    std::vector<cap_eph_op_t> ops;
    const char* send;
    const char* any;
  } const rows[] = {
    {"A", {}, "#send*", "#any*"},
    {"A!", {CAP_EPH_ALIAS}, "#send", "#any"},
    {"(A!)!", {CAP_EPH_ALIAS, CAP_EPH_ALIAS}, "#share", "#alias"},
    {"A^", {CAP_EPH_CONSUME}, "#send^", "#any^"},
    {"(A!)^", {CAP_EPH_ALIAS, CAP_EPH_CONSUME}, "#send^", "#any^"},
    {"(A^)!", {CAP_EPH_CONSUME, CAP_EPH_ALIAS}, "#send", "#any"}
  };

  for(const auto& row : rows)
  {
    for(token_id star : stars)
    {
      SCOPED_TRACE(std::string(row.what) + " for " + cap_print(star));
      ast_t* type = with_changes(a, star, row.ops);
      token_id cap = type_cap(type);
      token_id eph = type_eph(type);
      cap_aliasing(&cap, &eph);
      EXPECT_EQ((star == TK_CAP_SEND_STAR) ? row.send : row.any,
        name(cap, eph));

      // The list of what it can be is the same set.
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;
      capset_t set = CAPSET_NONE;
      ASSERT_TRUE(cap_series_possible_caps(type, caps, ephs, &count, false));

      for(int i = 0; i < count; i++)
        set |= capset_of(caps[i], ephs[i]);

      EXPECT_EQ(text(capset_of(cap, eph)), text(set));
      ast_free_unattached(type);
    }
  }
}

TEST_F(CapSetTest, StarInAViewHasTheRightBound)
{
  // Through a box, #any* is a val, a box or a tag, and no set is that. A tag is
  // above all of them, and a val is below.
  TEST_COMPILE("trait Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #any](argument: A) => None\n");

  struct
  {
    capentry_kind_t kind;
    token_id result;
  } const rows[] = {{CAPENTRY_VIEW_UPPER, TK_TAG},
    {CAPENTRY_VIEW_LOWER, TK_VAL}};

  for(const auto& row : rows)
  {
    ast_t* type = ast_dup(type_of("argument"));
    type_set_start_cap(type, TK_CAP_ANY_STAR);
    type_view(type, row.kind, row.result, TK_NONE, TK_BOX, TK_NONE, TK_NONE,
      type);
    EXPECT_EQ(cap_print(row.result), name(type_cap(type), type_eph(type)));
    ast_free_unattached(type);
  }
}

TEST_F(CapSetTest, StarComparesEachTypeArgument)
{
  TEST_COMPILE("trait Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #any](argument: A) => None\n");
  ast_t* a = type_of("argument");
  const std::vector<cap_eph_op_t> once = {CAP_EPH_ALIAS};
  const std::vector<cap_eph_op_t> twice = {CAP_EPH_ALIAS, CAP_EPH_ALIAS};
  const std::vector<cap_eph_op_t> consumed = {CAP_EPH_CONSUME};

  struct
  {
    const char* what;
    std::vector<cap_eph_op_t> sub;
    std::vector<cap_eph_op_t> super;

    // The type argument that the left doesn't fit the right for, or NULL.
    const char* fails;
  } const rows[] = {
    {"A in A", {}, {}, NULL},
    {"A^ in A", consumed, {}, NULL},

    // The left is an iso and the right an iso^.
    {"A in A^", {}, consumed, "iso"},

    // The left is a tag and the right an iso.
    {"A! in A", once, {}, "iso"},
    {"(A!)! in (A!)!", twice, twice, NULL},

    // The left is a tag and the right an iso. For iso, both are a tag.
    {"(A!)! in A!", twice, once, "iso^"}
  };

  for(const auto& row : rows)
  {
    for(token_id star : stars)
    {
      SCOPED_TRACE(std::string(row.what) + " for " + cap_print(star));
      ast_t* sub = with_changes(a, star, row.sub);
      ast_t* super = with_changes(a, star, row.super);
      cap_series_failure_t fail;
      EXPECT_EQ(row.fails == NULL, cap_series_compare(sub, super,
        is_cap_sub_cap, &fail));

      if(row.fails != NULL)
        EXPECT_EQ(row.fails, name(fail.k.cap, fail.k.eph));

      ast_free_unattached(sub);
      ast_free_unattached(super);
    }
  }
}

TEST_F(CapSetTest, StarAndPlainSetShareOnlyThePlainMembers)
{
  TEST_COMPILE("trait Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #any](argument: A) => None\n");
  ast_t* a = type_of("argument");
  const std::vector<cap_eph_op_t> once = {CAP_EPH_ALIAS};
  const std::vector<cap_eph_op_t> twice = {CAP_EPH_ALIAS, CAP_EPH_ALIAS};

  // (A!)! isn't in A! for iso^, but that's not in #send or #any. For iso, both
  // are a tag.
  for(token_id star : stars)
  {
    SCOPED_TRACE(cap_print(star));
    token_id set = (star == TK_CAP_SEND_STAR) ? TK_CAP_SEND : TK_CAP_ANY;
    ast_t* sub = with_changes(a, star, twice);
    ast_t* super = with_changes(a, set, once);
    cap_series_failure_t fail;
    EXPECT_TRUE(cap_series_compare(sub, super, is_cap_sub_cap, &fail));
    ast_free_unattached(sub);
    ast_free_unattached(super);
  }
}

TEST_F(CapSetTest, StarIsNotInThePlainSet)
{
  TEST_COMPILE("trait Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #any](argument: A) => None\n");

  // The same type parameter with another capability, as an iftype gives it.
  struct
  {
    token_id sub;
    token_id super;
    bool fits;
  } const rows[] = {
    {TK_CAP_SEND_STAR, TK_CAP_SEND, false},
    {TK_CAP_ANY_STAR, TK_CAP_ANY, false},
    {TK_CAP_ANY_STAR, TK_CAP_SEND_STAR, false},
    {TK_CAP_SEND, TK_CAP_SEND_STAR, true},
    {TK_CAP_SEND_STAR, TK_CAP_ANY_STAR, true},
    {TK_CAP_ANY_STAR, TK_CAP_ANY_STAR, true},
    {TK_VAL, TK_CAP_SEND_STAR, true},
    {TK_REF, TK_CAP_SEND_STAR, false}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(name(row.sub, TK_NONE) + " in " + name(row.super, TK_NONE));
    ast_t* sub = ast_dup(type_of("argument"));
    ast_t* super = ast_dup(sub);
    type_set_start_cap(sub, row.sub);
    type_set_start_cap(super, row.super);
    EXPECT_EQ(row.fits, is_subtype_constraint(sub, super, NULL, &opt));
    ast_free_unattached(sub);
    ast_free_unattached(super);
  }
}

TEST_F(CapSetTest, ConversionToAStar)
{
  // What each viewpoint makes of the two sets, and then `!` of that.
  struct
  {
    token_id cap;
    token_id eph;
    const char* seen[2];
    const char* aliased[2];
  } const rows[] = {
    {TK_REF, TK_NONE, {"#send*", "#any*"}, {"#send", "#any"}},
    {TK_ISO, TK_NONE, {"#send*", "#send*"}, {"#send", "#send"}},
    {TK_ISO, TK_EPHEMERAL, {"#send^", "#send^"}, {"#send", "#send"}},
    {TK_VAL, TK_NONE, {"#share", "#share"}, {"#share", "#share"}},
    {TK_CAP_READ, TK_NONE, {"#send*", "#any*"}, {"#send", "#any"}}
  };

  TEST_COMPILE("class Obj\n"
    "class Holder\n"
    "  fun hold(argument: Obj box) => None\n");

  for(const auto& row : rows)
  {
    for(int i = 0; i < 2; i++)
    {
      SCOPED_TRACE(name(row.cap, row.eph) + "->" + cap_print(stars[i]));
      ast_t* type = argument({TK_REF, TK_NONE});
      type_convert(type, CAPENTRY_ALIAS, stars[i], TK_NONE, TK_NONE, TK_NONE,
        type);
      EXPECT_EQ(cap_print(stars[i]), name(type_cap(type), type_eph(type)));

      token_id cap = stars[i];
      token_id eph = TK_NONE;
      ASSERT_TRUE(cap_view_upper(row.cap, row.eph, &cap, &eph));
      type_view(type, CAPENTRY_VIEW_UPPER, cap, eph, row.cap, row.eph, TK_NONE,
        type);
      EXPECT_EQ(row.seen[i], name(type_cap(type), type_eph(type)));
      EXPECT_EQ(row.seen[i], name(cap, eph));

      type_apply_eph(type, CAP_EPH_ALIAS, type);
      cap = type_cap(type);
      eph = type_eph(type);
      cap_aliasing(&cap, &eph);
      EXPECT_EQ(row.aliased[i], name(cap, eph));
      ast_free_unattached(type);
    }
  }
}

TEST_F(CapSetTest, StarConvertedToASingleCapability)
{
  // As for the result of a constructor on a type parameter, which is a ref^ or
  // an iso^ whatever the constraint is.
  TEST_COMPILE("trait Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #any](argument: A) => None\n");

  for(token_id star : stars)
  {
    SCOPED_TRACE(cap_print(star));
    ast_t* type = ast_dup(type_of("argument"));
    type_set_start_cap(type, star);
    type_convert(type, CAPENTRY_ALIAS, TK_ISO, TK_NONE, TK_NONE, TK_NONE, type);
    type_set_eph(type, TK_EPHEMERAL);
    EXPECT_EQ("iso^", name(type_cap(type), type_eph(type)));
    ast_free_unattached(type);
  }
}

TEST_F(CapSetTest, EachChangeMatters)
{
  TEST_COMPILE("trait Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #any](argument: A) => None\n");

  for(token_id star : stars)
  {
    ast_t* type = with_changes(type_of("argument"), star, {});

    for(cap_eph_op_t op : {CAP_EPH_ALIAS, CAP_EPH_ALIAS_KEEP_EPH,
      CAP_EPH_CONSUME, CAP_EPH_UNALIAS, CAP_EPH_STRIP})
      EXPECT_TRUE(cap_series_needs_eph_op(type, op));

    ast_free_unattached(type);
  }
}

TEST_F(CapSetTest, StarHasNoEphemeralityOfItsOwn)
{
  TEST_COMPILE("class Obj\n"
    "class Holder\n"
    "  fun hold(argument: Obj box) => None\n");

  // On a type other than a type parameter, a `!` or a `^` gives another set.
  struct
  {
    token_id star;
    token_id eph;
    token_id cap;
    token_id result;
  } const rows[] = {
    {TK_CAP_SEND_STAR, TK_ALIASED, TK_CAP_SEND, TK_NONE},
    {TK_CAP_SEND_STAR, TK_EPHEMERAL, TK_CAP_SEND, TK_EPHEMERAL},
    {TK_CAP_ANY_STAR, TK_ALIASED, TK_CAP_ANY, TK_NONE},
    {TK_CAP_ANY_STAR, TK_EPHEMERAL, TK_CAP_ANY, TK_EPHEMERAL}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(name(row.star, row.eph));
    ast_t* eph_last = argument({row.star, TK_NONE});
    type_set_eph(eph_last, row.eph);
    ast_t* cap_last = argument({TK_ISO, row.eph});
    type_set_start_cap(cap_last, row.star);

    for(ast_t* type : {eph_last, cap_last})
    {
      EXPECT_EQ(row.cap, type_cap(type));
      EXPECT_EQ(row.result, type_eph(type));
      EXPECT_TRUE(cap_series_empty(type));
      ast_free_unattached(type);
    }
  }

  // After a change to another capability, the record has the ephemerality.
  ast_t* changed = argument({TK_CAP_ANY_STAR, TK_NONE});
  type_view(changed, CAPENTRY_VIEW_UPPER, TK_CAP_SHARE, TK_NONE, TK_VAL,
    TK_NONE, TK_NONE, changed);
  ASSERT_EQ(TK_CAP_SHARE, type_cap(changed));
  EXPECT_DEATH(type_set_eph(changed, TK_ALIASED), "is_cap_star");
  ast_free_unattached(changed);

  cap_member_t members[CAP_MEMBERS_MAX];
  EXPECT_DEATH(cap_members(TK_CAP_ANY_STAR, TK_EPHEMERAL, members),
    "is_cap_star");
  EXPECT_DEATH(cap_apply_eph(TK_CAP_ANY_STAR, TK_NONE, CAP_EPH_ALIAS),
    "is_cap_star");
}

// typeparam_capset has to have each capability that a type argument for the
// type parameter can have. In an iftype, those are the ones for which the
// condition holds. `missing` is what ponyc accepts and the set doesn't have,
// which is unsound.
// `extra` is what the set has and ponyc doesn't accept. That's safe.
TEST_F(CapSetTest, TypeParameterSetHasWhatPonycAccepts)
{
  struct
  {
    const char* typeparams;

    // The condition of an iftype, or of a guard when `guard` is true.
    const char* condition;
    bool guard;

    // The type parameter to check.
    size_t index;
    const char* set;
    const char* missing;
    const char* extra;

    // The issues that make up the difference.
    const char* cause;
  } const rows[] = {
    {"A: Foo iso", NULL, false, 0, "iso", "", "", ""},
    {"A: Foo trn", NULL, false, 0, "trn", "", "", ""},
    {"A: Foo ref", NULL, false, 0, "ref", "", "", ""},
    {"A: Foo val", NULL, false, 0, "val", "", "", ""},
    {"A: Foo box", NULL, false, 0, "box", "", "", ""},
    {"A: Foo tag", NULL, false, 0, "tag", "", "", ""},
    {"A: Foo #read", NULL, false, 0, "ref val box", "", "", ""},
    {"A: Foo #send", NULL, false, 0, "iso val tag", "", "", ""},
    {"A: Foo #share", NULL, false, 0, "val tag", "", "", ""},
    {"A: Foo #alias", NULL, false, 0, "ref val box tag", "", "", ""},
    {"A: Foo #any", NULL, false, 0, "iso trn ref val box tag", "", "", ""},
    {"A", NULL, false, 0, "iso trn ref val box tag", "", "", ""},
    {"A: Any #read", NULL, false, 0, "ref val box", "", "", ""},
    {"A: (Foo iso | Foo tag)", NULL, false, 0, "iso tag", "", "", ""},
    {"A: (Foo ref | Foo val)", NULL, false, 0, "ref val", "", "", ""},
    {"A: (Foo #read & T1 #share)", NULL, false, 0, "val", "", "", ""},
    {"A: (T1 tag & T2 #send)", NULL, false, 0, "tag", "", "", ""},
    {"A: (T2 #send & T1 tag)", NULL, false, 0, "tag", "", "", ""},
    {"A: (T1 box & T2 #read)", NULL, false, 0, "box", "", "", ""},
    {"A: ((T1 tag | T1 val) & T2 #read)", NULL, false, 0, "val", "", "", ""},
    {"A: (T1 #read & (T1 #share & T2 #any))", NULL, false, 0, "val", "", "",
      ""},
    {"A: (TagOnly & T2 #send)", NULL, false, 0, "tag", "", "", ""},
    {"A: (TagVal & T2 #read)", NULL, false, 0, "val", "", "", ""},
    {"A: T1 #any", "A <: (TagOnly & T2 #send)", false, 0, "tag", "", "", ""},
    {"A: T1 #any", "A <: (T1 tag & T2 #send)", false, 0, "tag", "", "", ""},
    {"A: T1 #any", "A <: (TagOnly & T2 #send)", true, 0, "tag", "", "", ""},
    {"A: T1 #any", "A <: (T1 tag & T2 #send)", true, 0, "tag", "", "", ""},
    {"A: (T1 #send & T2 #read)", NULL, false, 0, "val", "", "", ""},
    {"A: (T1 #any & T2 val)", NULL, false, 0, "val", "", "", ""},
    {"A: Foo #any, B: A", NULL, false, 1, "iso trn ref val box tag",
      "", "", ""},
    {"A: Foo #any, B: A!", NULL, false, 1, "ref val box tag", "", "", ""},
    {"A: Foo #send, B: A", NULL, false, 1, "iso val tag", "", "", ""},
    {"A: Foo #send, B: A!", NULL, false, 1, "val tag", "", "", ""},
    {"A: Foo iso, B: A", NULL, false, 1, "iso", "", "", ""},
    {"A: Foo iso, B: A!", NULL, false, 1, "tag", "", "", ""},
    {"A: Foo trn, B: A", NULL, false, 1, "trn", "", "", ""},
    {"A: Foo trn, B: A!", NULL, false, 1, "box", "", "", ""},
    {"A: Foo #any, B: A!, C: B!", NULL, false, 2, "ref val box tag",
      "", "", ""},
    {"A: Foo #any", "A <: Foo #share", false, 0, "val tag", "", "", ""},
    {"A: Foo #any", "A <: Foo #send", false, 0, "iso val tag", "", "", ""},
    {"A: Foo #any", "A <: Foo val", false, 0, "val", "", "", ""},
    {"A: Foo #any", "A <: Foo iso", false, 0, "iso", "", "", ""},
    {"A: Foo #any", "A <: Foo tag", false, 0, "tag", "", "", ""},
    {"A: Foo #any", "A <: Foo #read", false, 0, "ref val box", "", "", ""},
    {"A: Foo #any", "A <: (Foo iso | Foo val)", false, 0, "iso val", "", "",
      ""},
    {"A: Foo #any, B: Foo #any", "A <: B", false, 0, "iso trn ref val box tag",
      "", "", ""},
    {"A: Foo #any, B: Foo #any", "A <: B!", false, 0, "ref val box tag",
      "", "", ""},
    {"A: Foo #any", "A! <: Foo tag", false, 0, "iso tag", "", "", ""},
    {"A: Foo #any", "A! <: Foo #share", false, 0, "iso val tag", "", "", ""},
    {"A: Foo #any", "A! <: Foo box", false, 0, "trn box", "", "", ""},
    {"A: Foo #any", "A! <: Foo ref", false, 0, "ref", "", "", ""},
    {"A: Foo #any", "A! <: Foo #read", false, 0, "trn ref val box", "", "", ""},
    {"A: Foo #any", "A! <: Foo #alias", false, 0, "iso trn ref val box tag", "",
      "", ""},
    {"A", "A! <: Foo box", false, 0, "trn box", "", "", ""},
    {"A: Foo box", "A! <: Foo box", false, 0, "box", "", "", ""},
    {"A: Foo #any", "A! <: (Foo tag | Foo box)", false, 0, "iso trn box tag",
      "", "", ""},
    {"A: Foo #any", "A! <: S2", false, 0, "trn val box", "", "", ""},
    {"A: Foo #any", "A^ <: S2", false, 0, "val box", "", "", ""},
    {"A: Foo #any, B: Foo tag", "A! <: B", false, 0, "iso tag", "", "", ""},
    {"A: Foo #any, B: Foo trn", "A! <: B!", false, 0, "trn box", "", "", ""},
    {"A: Foo #any, B: Foo val", "A! <: B", false, 0, "val", "", "", ""},
    {"A: Foo #read, B: Foo trn", "A! <: B!", false, 0, "box", "", "", ""},
    {"A: (Foo iso | Foo box), B: (Foo iso | Foo trn)", "A! <: B!", false, 0,
      "iso box", "", "", ""},
    {"A: Foo #any, B: #read", "A! <: B", false, 0, "trn ref val box", "", "",
      ""},
    {"A: Foo #any, B: #share", "A! <: B", false, 0, "iso val tag", "", "", ""},
    {"A: Foo #any, B: Foo #any", "(A!, B) <: (Foo tag, Foo box)", false, 0,
      "iso tag", "", "", ""},
    // No type argument takes the branch, but it has to compile
    // (ponylang/ponyc#8002).
    {"A: Foo #any", "A! <: Foo iso", false, 0, "iso", "", "iso", "#8002"},
    {"A: Foo #any", "A! <: Foo #send", false, 0, "iso val tag", "", "", ""},
    {"A: Foo #any", "A^ <: Foo iso^", false, 0, "iso", "", "", ""},
    {"A: Foo #any", "A^ <: Foo trn^", false, 0, "trn", "", "", ""},
    {"A: Foo #any", "A^ <: Foo tag", false, 0, "tag", "", "", ""},
    {"A: Foo #any", "A^ <: Foo iso", false, 0, "iso", "", "iso", "#8002"},
    {"A: Foo #any", "A^ <: Foo #send", false, 0, "val tag", "", "", ""},
    {"A: Foo #any", "A^ <: Foo val", false, 0, "val", "", "", ""},
    {"A: Foo #any*", "A! <: Foo iso", false, 0, "iso^", "", "", ""},
    {"A: Foo #any*", "A! <: Foo trn", false, 0, "trn^", "", "", ""},
    {"A: Foo #any*", "A! <: Foo ref", false, 0, "ref", "", "", ""},
    {"A: Foo #any*", "A! <: Foo val", false, 0, "val", "", "", ""},
    {"A: Foo #any*", "A! <: Foo box", false, 0, "trn box", "", "", ""},
    {"A: Foo #any*", "A! <: Foo tag", false, 0, "iso tag", "", "", ""},
    {"A: Foo #any*", "A^ <: Foo iso^", false, 0, "iso^ iso", "", "", ""},
    {"A: Foo #any*", "A^ <: Foo trn^", false, 0, "trn^ trn", "", "", ""},
    {"A: Foo #any*", "A^ <: Foo tag", false, 0, "tag", "", "", ""},
    {"A: Foo #any*, B: Foo val", "A! <: B", false, 0, "val", "", "", ""},
    {"A: Foo #any", "A! <: S", false, 0, "val", "", "", ""},
    {"A: Foo #any", "A! <: (Foo iso | Foo val)", false, 0, "val", "", "", ""},
    {"B: Foo trn, X: B!, A: Foo #any*", "A! <: X", false, 2, "trn box", "", "",
      ""},
    {"A: Foo #any*", "A! <: Foo val", true, 0, "val", "", "", ""},
    {"A: Foo #any*", "A! <: Foo tag", true, 0, "iso tag", "", "", ""},
    {"A: Foo #any*", "A! <: Foo #share", false, 0, "iso val tag", "", "", ""},
    {"A: Foo #any*", "A^ <: Foo #send^", false, 0, "iso^ iso val tag", "", "",
      ""},
    {"A: Foo #send*", "A! <: Foo iso", false, 0, "iso^", "", "", ""},
    {"A: Foo #send*", "A! <: Foo val", false, 0, "val", "", "", ""},
    {"A: Foo #send*", "A! <: Foo tag", false, 0, "iso tag", "", "", ""},
    {"A: Foo #send*", "A^ <: Foo iso^", false, 0, "iso^ iso", "", "", ""},
    {"A: Foo #any*", "Id[A!]^ <: Foo tag", false, 0, "iso tag", "", "", ""},
    {"A: Foo #any*", "Id[A!]^ <: Foo iso^", false, 0, "iso^", "", "", ""},
    {"A: Foo #any*", "Id[A!]! <: Foo tag", false, 0, "iso^ iso tag", "", "",
      ""},
    {"A: Foo #any*", "Id[A!]! <: Foo box", false, 0, "trn^ trn box", "", "",
      ""},
    {"A: Foo #any*", "Id[A^]! <: Foo iso", false, 0, "iso^ iso", "", "", ""},
    {"A: Foo #any*", "Id[A^]! <: Foo tag", false, 0, "tag", "", "", ""},
    {"A: Foo #any*", "AliasThenConsume[A] <: Foo iso^", false, 0, "iso^", "",
      "", ""},
    {"A: Foo #any*", "ConsumeThenAlias[A] <: Foo iso", false, 0, "iso^ iso", "",
      "", ""},
    {"A: Foo #any*", "AliasTwice[A] <: Foo tag", false, 0, "iso^ iso tag", "",
      "", ""},
    {"A: Foo #send*", "Id[A^]! <: Foo iso", false, 0, "iso^ iso", "", "", ""},
    {"A: Foo #any", "Id[A!]^ <: Foo #send", false, 0, "iso val tag", "", "",
      ""},
    {"A: Foo #any", "Id[A^]! <: Foo iso", false, 0, "iso", "", "", ""},
    {"A: Foo #any*", "Id[A!]! <: Foo tag", true, 0, "iso^ iso tag", "", "", ""},
    {"A: Foo #any", "Id[A!]! <: Foo tag", false, 0, "iso tag", "", "", ""},
    {"A: Foo #send*", "Id[A!]^ <: Foo tag", false, 0, "iso tag", "", "", ""},
    {"A: Foo #send*", "Id[A!]! <: Foo tag", false, 0, "iso^ iso tag", "", "",
      ""},
    {"A: Foo #any*, B: Foo #any", "(Id[A^]!, B) <: (Foo trn, Foo box)", false,
      0, "trn^ trn", "", "", ""},
    {"A: Foo #any*, B: Foo #any*", "Pair[A!, B^]! <: (Foo tag, Foo iso)", false,
      0, "iso^ iso tag", "", "", ""},
    {"A: Foo #any*, B: Foo #any*", "Pair[A!, B^]! <: (Foo tag, Foo iso)", false,
      1, "iso^ iso", "", "", ""},
    {"A: Foo #any*, B: Foo #any*", "(A!, Id[B!]^) <: (Foo tag, Foo tag)", false,
      0, "iso tag", "", "", ""},
    {"A: Foo #any*, B: Foo #any*", "(A!, Id[B!]^) <: (Foo tag, Foo tag)", false,
      1, "iso tag", "", "", ""},
    {"A: Foo #any*", "Aliased[Id[A]!] <: Foo tag", false, 0, "iso^ iso tag", "",
      "", ""},
    {"A: Foo #any*", "Twice[Id[A]] <: Foo tag", false, 0, "iso^ iso tag", "",
      "", ""},
    {"A: Foo #any*", "Consumed[Id[A]!] <: Foo iso^", false, 0, "iso^", "", "",
      ""},
    {"A: Foo #any*", "Aliased[Id[A]^] <: Foo iso", false, 0, "iso^ iso", "", "",
      ""},
    {"A: Foo #any*", "Mixed[Id[A]^] <: Foo iso^", false, 0, "iso^ iso", "", "",
      ""},
    {"A: Foo #any*, B: Foo #any*",
      "Aliased[Id[Pair[A, B]]!] <: (Foo tag, Foo tag)", false, 0,
      "iso^ iso tag", "", "", ""},
    {"A: Foo #any", "A <: Foo val", true, 0, "val", "", "", ""},
    {"A: Foo #any", "A! <: Foo tag", true, 0, "iso tag", "", "", ""},
    {"A: Foo #any, B: Foo #any", "(A!, B) <: (Foo tag, Foo box)", true, 0,
      "iso tag", "", "", ""},
    {"A: Foo #any", "A <: Foo iso", true, 0, "iso", "", "", ""},
    {"A: Foo #send", "A! <: Foo tag", false, 0, "iso tag", "", "", ""},
    {"A: (Foo trn | Foo val)", "A! <: (Foo box & T1 #read)", false, 0,
      "trn", "", "", ""},
    {"A: Foo #any, B: A!", "B! <: Foo tag", false, 1, "tag", "", "", ""},
    {"A: Foo #any", "A <: Foo #send^", false, 0, "val tag", "", "", ""},
    {"A: Foo #any", "A <: Foo #any^", false, 0, "ref val box tag", "", "",
      ""},

    // No type argument meets these conditions, but the branch has to compile.
    {"A: Foo iso", "A <: Foo tag", false, 0, "iso", "", "iso", "#8002"},
    {"A: Foo tag", "A <: Foo iso", true, 0, "iso", "", "iso", "#8002"},

    {"A: S", NULL, false, 0, "iso val", "", "", ""},
    {"A: Foo #any, B: Foo #any", "(A, B) <: (Foo val, Foo tag)", false, 0,
      "val", "", "", ""},
  };

  for(const auto& row : rows)
  {
    std::string what = std::string("[") + row.typeparams + "]" +
      ((row.condition != NULL) ? std::string(row.guard ? " guard " :
      " iftype ") + row.condition : "") + " #" + std::to_string(row.index);
    SCOPED_TRACE(what);
    std::string method = std::string("  fun f[") + row.typeparams + "]()";
    std::string src =
      "trait Foo\n"
      "trait T1\n"
      "trait T2\n"
      "class Obj is (Foo & T1 & T2)\n"
      "type S is (Foo iso | Foo val)\n"
      "type S2 is (Foo box | T1 val)\n"
      "type TagOnly is T1 tag\n"
      "type TagVal is (T1 tag | T1 val)\n"
      "type Id[X: Any #any*] is X\n"
      "type AliasThenConsume[X: Any #any*] is Id[X!]^\n"
      "type ConsumeThenAlias[X: Any #any*] is Id[X^]!\n"
      "type AliasTwice[X: Any #any*] is Id[X!]!\n"
      "type Pair[X: Any #any*, Y: Any #any*] is (X, Y)\n"
      "type Aliased[X: Any #any*, Y: Any #any* = X!] is Y\n"
      "type Consumed[X: Any #any*, Y: Any #any* = X^] is Y\n"
      "type Twice[X: Any #any*, Y: Any #any* = X!, Z: Any #any* = Y!] is Z\n"
      "type Mixed[X: Any #any*, Y: Any #any* = X!, Z: Any #any* = Y^] is Z\n"
      "class Holder\n"
      "  fun hold(argument: Obj box) => None\n"
      "primitive P\n";

    if(row.condition == NULL)
      src += method + " => None\n";
    else if(row.guard)
      src += method + " => None\n" + method + " iftype " + row.condition +
        " => None\n";
    else
      src += method + " => iftype " + row.condition + " then None end\n";

    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
    ast_t* cond = (row.condition != NULL) ?
      find(program, row.guard ? TK_IFTYPEGUARD : TK_IFTYPE) : NULL;
    ASSERT_EQ(row.condition != NULL, cond != NULL);
    ast_t* f = (cond != NULL) ? enclosing_method(cond) :
      lookup_member("P", "f");
    ast_t* tp = ast_childidx(ast_childidx(f, 2), row.index);
    ast_t* sub = NULL;
    ast_t* super = NULL;

    if(cond != NULL)
    {
      sub = ast_child(cond);
      super = ast_sibling(sub);
      tp = narrowing_of(typeparam_narrowing_store(cond), tp);
      ASSERT_NE((ast_t*)NULL, tp);
    }

    capset_t set = typeparam_capset(tp);
    capset_t ok = accepted(f, row.index, sub, super);
    EXPECT_EQ(row.set, text(set));
    EXPECT_EQ(row.missing, text((capset_t)(ok & ~set)));
    EXPECT_EQ(row.extra, text((capset_t)(set & ~ok)));
    EXPECT_EQ(set == ok, std::string(row.cause).empty());

    // typeparam_permitted_capset must cover every capability ponyc accepts.
    capset_t permitted = typeparam_permitted_capset(tp);
    EXPECT_EQ("", text((capset_t)(ok & ~permitted)));
  }
}

TEST_F(CapSetTest, TypeParameterSetWithoutAClauseOfAnInheritedGuard)
{
  // No type argument for A meets a clause on P in K, so K's guard doesn't have
  // that clause.
  struct
  {
    const char* params;
    const char* guard;
    const char* set;
  } const rows[] =
  {
    {"A: Foo #any", "A! <: Foo tag or A <: P", "iso tag"},
    {"A: Foo #any", "A <: P or A! <: Foo tag", "iso tag"},
    {"A: Foo #any", "A! <: Foo box or A <: P", "trn box"},
    {"A: Foo #any", "A! <: P or A <: Foo tag", "tag"},
    {"A: Foo #any", "A! <: P or A <: Foo val or A! <: Foo tag", "iso val tag"},
    {"A: Foo #any", "A^ <: Foo iso^ or A <: P", "iso"},
    {"A", "A! <: Foo tag or A <: (P & Foo val)", "iso tag"},
    {"A", "A <: (P & Foo val) or A! <: Foo box", "trn box"},
    {"A", "A^ <: Foo iso^ or A <: (P & Foo val)", "iso"},
    {"A: Foo #any*", "A! <: Foo tag or A <: P", "iso tag"},
    {"A: Foo #any*", "A <: P or A! <: Foo tag", "iso tag"},
    {"A: Foo #any*", "A! <: Foo iso or A <: P", "iso^"},
    {"A: Foo #any*", "A^ <: Foo iso^ or A <: P", "iso^ iso"},
    {"A: Foo #any*", "A! <: Foo iso or A <: P or A <: Foo val", "iso^ val"},
    {"A: Foo #send*", "A! <: Foo iso or A <: P", "iso^"}
  };

  for(const auto& row : rows)
  {
    for(const char* set : {"#any", "#any*"})
    {
      std::string src = std::string("class Foo\n"
        "class Bar\n"
        "trait T[P: Any ") + set + "]\n"
        "  fun f[" + row.params + "]() => None\n"
        "  fun f[" + row.params + "]() iftype " + row.guard + " => None\n"
        "class K is T[Bar val]\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());

      ast_t* cond = find(lookup_type("K"), TK_IFTYPEGUARD);
      ASSERT_NE((ast_t*)NULL, cond);
      ast_t* tp = ast_child(typeparam_narrowing_store(cond));
      ASSERT_NE((ast_t*)NULL, tp);
      EXPECT_EQ(row.set, text(typeparam_capset(tp)));
    }
  }
}

TEST_F(CapSetTest, TypeParameterSetInAnInheritedNarrowing)
{
  // The trait narrows P, and K narrows the A in the type argument for P.
  struct
  {
    const char* constraint;
    const char* arg;
    const char* guard;
    const char* expected;
  } const rows[] =
  {
    {"Foo #any*", "A", "P <: Foo tag", "tag"},
    {"Foo #any*", "A", "P! <: Foo tag", "iso tag"},
    {"Foo #any*", "A", "P! <: Foo iso", "iso^"},
    {"Foo #any*", "A!", "P <: Foo tag", "iso tag"},
    {"Foo #any*", "A!", "P <: Foo iso", "iso^"},
    {"Foo #any*", "A!", "P! <: Foo tag", "iso^ iso tag"},
    {"Foo #any*", "A!", "P! <: Foo box", "trn^ trn box"},
    {"Foo #any*", "A!", "P^ <: Foo iso^", "iso^"},
    {"Foo #any*", "A!", "P^ <: Foo tag", "iso tag"},
    {"Foo #any*", "A^", "P <: Foo iso^", "iso^ iso"},
    {"Foo #any*", "A^", "P <: Foo tag", "tag"},
    {"Foo #any*", "A^", "P! <: Foo iso", "iso^ iso"},
    {"Foo #any*", "A^", "P! <: Foo tag", "tag"},
    {"Foo #any*", "A^", "P^ <: Foo trn^", "trn^ trn"},
    {"Foo #any", "A!", "P <: Foo tag", "iso tag"},
    {"Foo #any", "A!", "P! <: Foo box", "trn box"},
    {"Foo #any", "A^", "P! <: Foo iso", "iso"},

    // The last clause doesn't hold for K, so K's guard doesn't have it.
    {"Foo #any*", "A!", "P! <: Foo tag or P! <: Foo box or P <: Bar val",
      "iso^ iso trn^ trn box tag"},
    {"Foo #any*", "A^", "P! <: Foo iso or P <: Foo val or P <: Bar val",
      "iso^ iso val"},
    {"Foo #any*", "A!", "P^ <: Foo iso^ or P^ <: Foo val or P <: Bar val",
      "iso^ val"},

    // The subject has more than one modifier.
    {"Foo #any*", "A", "Id[P!]^ <: Foo tag", "iso tag"},
    {"Foo #any*", "A!", "Id[P!]^ <: Foo tag", "iso^ iso tag"},
    {"Foo #any*", "A^", "Id[P!]! <: Foo tag or P <: Bar val", "iso^ iso tag"},
    {"Foo #any", "A^", "Id[P^]! <: Foo iso or P <: Bar val", "iso"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class Foo\n"
      "class Bar\n"
      "type Id[X: Any #any*] is X\n"
      "trait T[P: Any #any*]\n"
      "  fun f() => None\n"
      "  fun f() iftype ") + row.guard + " => None\n"
      "class K[A: " + row.constraint + "] is T[" + row.arg + "]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());

    ast_t* cond = find(lookup_type("K"), TK_IFTYPEGUARD);
    ASSERT_NE((ast_t*)NULL, cond);
    ast_t* tp = ast_child(typeparam_narrowing_store(cond));
    ASSERT_NE((ast_t*)NULL, tp);
    EXPECT_EQ(row.expected, text(typeparam_capset(tp)));
  }
}

TEST_F(CapSetTest, MethodTypeParameterSetInAnInheritedGuard)
{
  // The constraint of X is P, so for K it's what the type argument for P is.
  // The last clause doesn't hold for K, so K's guard doesn't have it.
  struct
  {
    const char* constraint;
    const char* arg;
    const char* guard;
    const char* expected;
  } const rows[] =
  {
    {"Foo #any*", "A", "X! <: Foo iso or X <: Bar val", "iso^"},
    {"Foo #any*", "A^", "X! <: Foo iso or X <: Bar val", "iso^"},
    {"Foo #any*", "A^", "X! <: Foo trn or X <: Bar val", "trn^"},
    {"Foo #any", "A^", "X! <: Foo iso or X <: Bar val", "iso^"},
    {"Foo #any", "A^", "X! <: Foo trn or X <: Bar val", "trn^"},
    {"Foo #any", "A^", "X^ <: Foo iso^ or X <: Bar val", "iso^"},
    {"Foo #any", "A^", "X! <: Foo iso or X <: Foo val or X <: Bar val",
      "iso^ val"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class Foo\n"
      "class Bar\n"
      "trait T[P: Any #any*]\n"
      "  fun f[X: P]() => None\n"
      "  fun f[X: P]() iftype ") + row.guard + " => None\n"
      "class K[A: " + row.constraint + "] is T[" + row.arg + "]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());

    ast_t* cond = find(lookup_type("K"), TK_IFTYPEGUARD);
    ASSERT_NE((ast_t*)NULL, cond);
    ast_t* tp = ast_child(typeparam_narrowing_store(cond));
    ASSERT_NE((ast_t*)NULL, tp);
    EXPECT_EQ(row.expected, text(typeparam_capset(tp)));
  }
}

TEST_F(CapSetTest, TypeParameterThatAnInheritedNarrowingIsNotAbout)
{
  // A guard on P doesn't narrow A if the type argument for P is `box->A`, has a
  // capability of its own, or has more than one `!` or `^`. A then also keeps
  // capabilities that don't meet the guard. That can only reject more code in
  // the method, never accept more.
  // With a constraint of Foo, a guard on `A tag` would always hold.
  struct { const char* arg; const char* constraint; } rows[] =
  {
    {"box->A", "Foo"},
    {"Id[A!]^", "Foo"},
    {"Id[A^]!", "Foo"},
    {"A tag", "Any"},
    {"A tag^", "Any"},
    {"A iso!", "Any"}
  };

  for(const auto& row : rows)
  {
    for(const char* guard : {"P <: Foo tag",
      "P! <: Foo tag or P <: Foo val or P <: Bar val"})
    {
      std::string src = std::string("class Foo\n"
        "class Bar\n"
        "type Id[X: Any #any*] is X\n"
        "trait T[P: Any #any*]\n"
        "  fun f() => None\n"
        "  fun f() iftype ") + guard + " => None\n"
        "class K[A: " + row.constraint + " #any*] is T[" + row.arg + "]\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());

      ast_t* k = lookup_type("K");
      ast_t* cond = find(k, TK_IFTYPEGUARD);
      ASSERT_NE((ast_t*)NULL, cond);
      EXPECT_EQ((ast_t*)NULL, narrowing_of(typeparam_narrowing_store(cond),
        ast_child(ast_childidx(k, 1))));
    }
  }
}

TEST_F(CapSetTest, TypeParameterSetWithAnInheritedRightSide)
{
  // The type argument for P has a capability that X can't have. `needed` has
  // each capability of A that meets a clause of the guard.
  struct
  {
    const char* cls;
    capset_t needed;
  } const rows[] =
  {
    {"K[X: Foo #read] is T[Id[X] tag, Bar val]",
      (capset_t)(CAPSET_ISO | CAPSET_VAL | CAPSET_TAG)},
    {"K[X: Foo ref] is T[box->X, Bar val]",
      (capset_t)(CAPSET_TRN | CAPSET_VAL | CAPSET_BOX)}
  };

  for(const auto& row : rows)
  {
    for(const char* guard : {"A! <: P or A <: Q or A! <: Foo val",
      "A! <: Foo val or A! <: P or A <: Q"})
    {
      std::string src = std::string("class Foo\n"
        "class Bar\n"
        "type Id[X: Any #any*] is X\n"
        "trait T[P: Any #any, Q: Any #any]\n"
        "  fun f[A: Foo #any]() => None\n"
        "  fun f[A: Foo #any]() iftype ") + guard + " => None\n"
        "class " + row.cls + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());

      ast_t* cond = find(lookup_type("K"), TK_IFTYPEGUARD);
      ASSERT_NE((ast_t*)NULL, cond);
      ast_t* tp = ast_child(typeparam_narrowing_store(cond));
      ASSERT_NE((ast_t*)NULL, tp);
      EXPECT_EQ(CAPSET_NONE, row.needed & ~typeparam_capset(tp));
    }
  }
}

// The lower bound of a view by #read of what a view by trn gives has no single
// result for a set. The type is then one member for each capability that the
// two views can give.
TEST_F(CapSetTest, ViewsWithoutASingleResultSplitASet)
{
  TEST_COMPILE("class Obj\n"
    "class Holder\n"
    "  fun hold(argument: Obj box) => None\n");
  ast_t* viewed = argument({TK_CAP_ANY, TK_NONE});

  for(token_id viewer : {TK_TRN, TK_CAP_READ})
  {
    token_id cap = type_cap(viewed);
    token_id eph = type_eph(viewed);
    token_id before = eph;
    ASSERT_TRUE(cap_view_lower(viewer, TK_NONE, &cap, &eph));
    type_view(viewed, CAPENTRY_VIEW_LOWER, cap, eph, viewer, TK_NONE, before,
      viewed);
  }

  struct
  {
    token_id cap;
    const char* set;
  } const rows[] = {{TK_CAP_READ, "trn val box"},
    {TK_CAP_ALIAS, "trn val box tag"}};

  for(const auto& row : rows)
  {
    SCOPED_TRACE(cap_print(row.cap));
    ast_t* type = argument({row.cap, TK_NONE});
    ast_t* applied = typeparam_apply_series(type, viewed, &opt);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(applied));
    capset_t set = CAPSET_NONE;

    for(ast_t* m = ast_child(applied); m != NULL; m = ast_sibling(m))
    {
      capset_t one = capset_of(type_cap(m), type_eph(m));
      EXPECT_FALSE(is_cap_set(type_cap(m)));
      EXPECT_EQ(0, set & one) << cap_print(type_cap(m)) << " is there twice";
      set |= one;
    }

    EXPECT_EQ(row.set, text(set));
    ast_free_unattached(applied);
    ast_free_unattached(type);
  }

  ast_free_unattached(viewed);
}

TEST_F(CapSetTest, PermittedCapsetCoversConstraintForms)
{
  struct Row
  {
    const char* decls;
    const char* owner;
    const char* method;
    size_t tp_index;
    const char* expected;
  };

  const Row rows[] = {
    {
      "primitive P\n"
      "  fun f[A: Any val]() => None\n",
      "P", "f", 0, "val"
    },
    {
      "primitive P\n"
      "  fun f[A: Any ref]() => None\n",
      "P", "f", 0, "ref"
    },
    {
      "trait Foo\n"
      "trait Bar\n"
      "primitive P\n"
      "  fun f[A: (Foo #read & Bar #send)]() => None\n",
      "P", "f", 0, "val"
    },
    // Unsatisfiable intersections (#8226). A written constraint can't be one, so
    // these come from the type argument of a trait.
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #any]\n"
      "  fun f[A: (X & Bar tag)]() => None\n"
      "class C is T[Foo iso]\n",
      "C", "f", 0, ""
    },
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #any]\n"
      "  fun f[A: (X & Bar box)]() => None\n"
      "class C is T[Foo trn]\n",
      "C", "f", 0, ""
    },
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #any]\n"
      "  fun f[A: (X & Bar #read)]() => None\n"
      "class C is T[Foo trn]\n",
      "C", "f", 0, ""
    },
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #any]\n"
      "  fun f[A: (X & Bar #share)]() => None\n"
      "class C is T[Foo iso]\n",
      "C", "f", 0, ""
    },
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #any]\n"
      "  fun f[A: (X & Bar tag)]() => None\n"
      "class C is T[Foo val]\n",
      "C", "f", 0, ""
    },
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #any]\n"
      "  fun f[A: (X & Bar box)]() => None\n"
      "class C is T[Foo ref]\n",
      "C", "f", 0, ""
    },
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[B: Any #any]\n"
      "  fun f[A: (B & Bar val)]() => None\n"
      "class C is T[Foo ref]\n",
      "C", "f", 0, ""
    },
    // No capability is both an iso^ and an iso.
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #send*]\n"
      "  fun f[A: (X & Bar iso)]() => None\n"
      "class C is T[Foo iso^]\n",
      "C", "f", 0, ""
    },
    // Conversion on an unsatisfiable type parameter keeps its output cap.
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #any]\n"
      "  fun f[B: (X & Bar box), A: Id[B] val]() => None\n"
      "class C is T[Foo ref]\n",
      "C", "f", 1, "val"
    },
    // Unsatisfiable arm inside a union falls back conservatively to #any*.
    {
      "trait Foo\n"
      "trait Bar\n"
      "trait T[X: Any #any]\n"
      "  fun f[B: (X & Bar box), A: (B | Bar val)]() => None\n"
      "class C is T[Foo ref]\n",
      "C", "f", 1, "iso^ iso trn^ trn ref val box tag"
    },
    // Aliasing a tag-constrained parameter stays tag (no false iso/iso^).
    {
      "primitive P\n"
      "  fun f[X: Any tag, A: X!]() => None\n",
      "P", "f", 1, "tag"
    },
    // A type parameter without a constraint has itself as its constraint.
    {
      "primitive P\n"
      "  fun f[A]() => None\n",
      "P", "f", 0, "iso trn ref val box tag"
    },
    // Diamond and cyclic type-parameter / alias memoization.
    {
      "primitive P\n"
      "  fun f[A: B, B: A]() => None\n",
      "P", "f", 0, "iso trn ref val box tag"
    },
    {
      "primitive P\n"
      "  fun f[B: Any val, A: (B | B)]() => None\n",
      "P", "f", 1, "val"
    },
    {
      "primitive P\n"
      "  fun f[A: B, B: A, C: (A | B)]() => None\n",
      "P", "f", 2, "iso trn ref val box tag"
    },
    {
      "trait Foo\n"
      "trait Bar\n"
      "type ValOnly is (Foo val | Bar val)\n"
      "primitive P\n"
      "  fun f[A: (ValOnly | ValOnly)]() => None\n",
      "P", "f", 0, "val"
    },
    // Reified conversion with leading alias: the iso replaces the `!`.
    {
      "type Id[A: Any #any*] is A\n"
      "trait T[X: Any #any*]\n"
      "  fun f[M: X]() => None\n"
      "class C[B: Any #any*] is T[Id[B!] iso]\n",
      "C", "f", 0, "iso"
    },
    // Reified nominal with trailing view.
    {
      "trait Foo\n"
      "trait T[B: Any #any]\n"
      "  fun f[A: B]() => None\n"
      "class C is T[box->Foo val]\n",
      "C", "f", 0, "val"
    },
    {
      "trait Foo\n"
      "trait T[B: Any #any]\n"
      "  fun f[A: B]() => None\n"
      "class C is T[box->Foo ref]\n",
      "C", "f", 0, "box"
    },
    // Reified alias-overridden type parameter constraint (Id[B] val).
    {
      "type Id[A: Any #any] is A\n"
      "trait T[X: Any #any]\n"
      "  fun f[A: X]() => None\n"
      "class C[B: Any #any] is T[Id[B] val]\n",
      "C", "f", 0, "val"
    },
    // Unsimplified TK_ARROW constraint falls back conservatively to #any*.
    {
      "trait T[B: Any #any]\n"
      "  fun f[A: B]() => None\n"
      "class C[B: Any val] is T[box->B]\n",
      "C", "f", 0, "iso^ iso trn^ trn ref val box tag"
    },
    // Recorded leading `!` in constraint chain (#send* reified to val).
    {
      "trait T[X: Any #send*]\n"
      "  fun f[A: X!]() => None\n"
      "class C[X: Any val] is T[X]\n",
      "C", "f", 0, "val"
    },
    // An `X^` is a tag or a box when X is.
    {
      "trait T[Y: Any #any*]\n"
      "  fun f[A: Y]() => None\n"
      "class C[X: Any tag] is T[X^]\n",
      "C", "f", 0, "tag"
    },
    {
      "trait T[Y: Any #any*]\n"
      "  fun f[A: Y]() => None\n"
      "class C[X: Any box] is T[X^]\n",
      "C", "f", 0, "box"
    },
  };

  for(const auto& row : rows)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(row.decls);
    TEST_COMPILE(row.decls);
    ast_t* f = lookup_member(row.owner, row.method);
    ASSERT_NE((ast_t*)NULL, f);
    ast_t* tp = ast_childidx(ast_childidx(f, 2), row.tp_index);
    ASSERT_NE((ast_t*)NULL, tp);
    EXPECT_EQ(row.expected, text(typeparam_permitted_capset(tp)));
  }
}

TEST_F(CapSetTest, PermittedCapsetNominalTrailingViewSplitsSet)
{
  TEST_COMPILE(
    "trait Foo\n"
    "primitive P\n"
    "  fun f[A: Foo ref]() => None\n");
  ast_t* f = lookup_member("P", "f");
  ASSERT_NE((ast_t*)NULL, f);
  ast_t* tp = ast_childidx(ast_childidx(f, 2), 0);
  ast_t* constraint = ast_childidx(tp, 1);
  ASSERT_EQ(TK_NOMINAL, ast_id(constraint));

  // #read->Foo ref splits to {ref, val, box}, whereas type_cap is box.
  type_view(constraint, CAPENTRY_VIEW_UPPER, TK_BOX, TK_NONE, TK_CAP_READ,
    TK_NONE, TK_NONE, constraint);
  EXPECT_EQ("ref val box", text(typeparam_permitted_capset(tp)));
}

TEST_F(CapSetTest, PermittedCapsetCycleMemoAndUnsatView)
{
  // Cycle-depth memoization must not cache B's cycle-dependent fallback before
  // A's conversion to val is applied; otherwise C reads B as #any.
  TEST_COMPILE(
    "primitive P\n"
    "  fun f[A: B, B: A, C: (A | B)]() => None\n");
  ast_t* f = lookup_member("P", "f");
  ASSERT_NE((ast_t*)NULL, f);
  ast_t* tps = ast_childidx(f, 2);
  ast_t* tp_a = ast_childidx(tps, 0);
  ast_t* tp_c = ast_childidx(tps, 2);
  ast_t* a_constraint = ast_childidx(tp_a, 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(a_constraint));
  type_convert(a_constraint, CAPENTRY_ALIAS, TK_VAL, TK_NONE, TK_NONE,
    TK_NONE, a_constraint);
  EXPECT_EQ("val", text(typeparam_permitted_capset(tp_c)));

  // Same cycle-depth guard when a type alias participates in the cycle.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "class Box[T: Any #any]\n"
    "type Wrap[X: Any #any] is (X | Box[Wrap[X]] val)\n"
    "primitive P\n"
    "  fun f[A: B, B: Any #any, D: Wrap[A], E: Any #any, C: (A | E)]() =>\n"
    "    None\n");
  f = lookup_member("P", "f");
  ASSERT_NE((ast_t*)NULL, f);
  tps = ast_childidx(f, 2);
  tp_a = ast_childidx(tps, 0);
  ast_t* tp_b = ast_childidx(tps, 1);
  ast_t* tp_d = ast_childidx(tps, 2);
  tp_c = ast_childidx(tps, 4);
  a_constraint = ast_childidx(tp_a, 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(a_constraint));
  type_convert(a_constraint, CAPENTRY_ALIAS, TK_VAL, TK_NONE, TK_NONE,
    TK_NONE, a_constraint);
  ast_t* wrap_src = ast_childidx(tp_d, 1);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(wrap_src));
  ast_t* old_b = ast_childidx(tp_b, 1);
  ast_swap(old_b, ast_dup(wrap_src));
  ast_free_unattached(old_b);
  ast_t* c_union = ast_childidx(tp_c, 1);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(c_union));
  ast_t* old_c1 = ast_childidx(c_union, 1);
  ast_swap(old_c1, ast_dup(wrap_src));
  ast_free_unattached(old_c1);
  EXPECT_EQ("val", text(typeparam_permitted_capset(tp_c)));

  // A view without conversion on an unsatisfiable type parameter stays empty.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "trait Foo\n"
    "trait Bar\n"
    "trait T[X: Any #any]\n"
    "  fun f[B: (X & Bar box), A: B]() => None\n"
    "class C is T[Foo ref]\n");
  f = lookup_member("C", "f");
  ASSERT_NE((ast_t*)NULL, f);
  ast_t* tp_a2 = ast_childidx(ast_childidx(f, 2), 1);
  ast_t* ref_b = ast_childidx(tp_a2, 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ref_b));
  type_view(ref_b, CAPENTRY_VIEW_UPPER, TK_BOX, TK_NONE, TK_BOX, TK_NONE,
    TK_NONE, ref_b);
  EXPECT_EQ(CAPSET_NONE, typeparam_permitted_capset(tp_a2));

  // A view of a tag through ref is a tag, and one of a box is a box.
  struct ViewedConstraintCase
  {
    const char* constraint;
    const char* expected;
  };

  const ViewedConstraintCase viewed_cases[] = {
    {"Any tag", "tag"},
    {"Any box", "box"},
  };

  for(const auto& vc : viewed_cases)
  {
    TearDown();
    SetUp();
    std::string src = std::string("primitive P\n  fun f[B: ") +
      vc.constraint + ", A: B]() => None\n";
    TEST_COMPILE(src.c_str());
    f = lookup_member("P", "f");
    ASSERT_NE((ast_t*)NULL, f);
    ast_t* tp_a3 = ast_childidx(ast_childidx(f, 2), 1);
    ast_t* ref_b3 = ast_childidx(tp_a3, 1);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ref_b3));
    type_view(ref_b3, CAPENTRY_VIEW_UPPER, TK_REF, TK_NONE, TK_REF, TK_NONE,
      TK_NONE, ref_b3);
    EXPECT_EQ(vc.expected, text(typeparam_permitted_capset(tp_a3)));
  }
}

struct ChangeKind
{
  capentry_kind_t kind;
  const char* label;
};

// The kinds that replace what is before them, and one that doesn't.
static const ChangeKind change_kinds[] = {
  {CAPENTRY_RECOVER_VIEW, "recover-view"},
  {CAPENTRY_ALIAS, "alias"},
  {CAPENTRY_NEED, "need"},
  {CAPENTRY_CONSUME, "consume"},
};

// A change of a kind that replaces drops the `^` of a type parameter. A consume
// with the same capability keeps it.
TEST_F(CapSetTest, ReplacingChangeDropsEarlierEphemeral)
{
  const char* src =
    "class Obj\n"
    "class Holder\n"
    "  fun hold(argument: Obj box) => None\n"
    "class P[A: Any #any*]\n"
    "  fun f(p_plain: A, p_eph: A^) => None\n";
  TEST_COMPILE(src);

  auto split_eph = [](ast_t* type, token_id cap) {
    token_id caps[CAP_SPLIT_MAX] = {TK_NONE};
    token_id ephs[CAP_SPLIT_MAX] = {TK_NONE};
    int count = 0;
    EXPECT_TRUE(cap_param_replay_split(type, {cap, TK_EPHEMERAL}, caps, ephs,
      &count));
    EXPECT_EQ(1, count);
    EXPECT_EQ(cap, caps[0]);
    return ephs[0];
  };

  for(const auto& k : change_kinds)
  {
    capentry_kind_t kind = k.kind;

    for(token_id cap : {TK_ISO, TK_TRN})
    {
      std::string to = name(cap, TK_NONE);
      SCOPED_TRACE(std::string(k.label) + " to " + to);
      bool keeps = (kind == CAPENTRY_CONSUME);
      token_id expected = keeps ? TK_EPHEMERAL : TK_NONE;

      ast_t* changed = ast_dup(type_of("p_eph"));
      type_convert(changed, kind, cap, cap, TK_NONE, TK_EPHEMERAL, changed);
      EXPECT_EQ(cap, type_cap(changed));
      EXPECT_EQ(expected, type_eph(changed));
      EXPECT_EQ(keeps, cap_series_conversion_keeps_eph(changed));
      EXPECT_EQ(expected, split_eph(changed, cap));

      // A change that replaces doesn't record the `^` that it drops.
      char buf[128];
      cap_entry_snprint(buf, sizeof(buf), ast_childlast(ast_childidx(changed,
        1)));
      EXPECT_EQ(std::string("(capentry ") + k.label + " " + to + " " +
        (keeps ? "^" : "") + "->" + to + ")", buf);

      // Substituting a type argument gives the same.
      ast_t* arg = argument({cap, TK_EPHEMERAL});
      ast_t* reified = reify_typeparamref_typearg(changed, arg, &opt);
      EXPECT_EQ(cap, type_cap(reified));
      EXPECT_EQ(expected, type_eph(reified));

      // Appending the change from another type gives the same.
      ast_t* from = ast_dup(type_of("p_plain"));
      type_convert(from, kind, cap, cap, TK_NONE, TK_NONE, from);
      ast_t* appended = ast_dup(type_of("p_eph"));
      ASSERT_TRUE(cap_series_append(appended, from));
      EXPECT_EQ(cap, type_cap(appended));
      EXPECT_EQ(expected, split_eph(appended, cap));

      if(reified != arg)
        ast_free_unattached(reified);

      ast_free_unattached(arg);
      ast_free_unattached(appended);
      ast_free_unattached(from);
      ast_free_unattached(changed);
    }
  }
}

// A type parameter that stands for an iso^ still does after a change, unless a
// capability is written on it.
TEST_F(CapSetTest, InstanceMarkStaysUnlessCapIsWritten)
{
  const char* src =
    "class P[A: Any #any*]\n"
    "  fun f(p_plain: A) => None\n";
  TEST_COMPILE(src);

  for(const auto& k : change_kinds)
  {
    capentry_kind_t kind = k.kind;
    SCOPED_TRACE(k.label);
    ast_t* type = ast_dup(type_of("p_plain"));
    type_set_instance(type, TK_ISO, TK_EPHEMERAL);
    ASSERT_TRUE(type_is_instance(type));
    type_convert(type, kind, TK_ISO, TK_ISO, TK_NONE, TK_EPHEMERAL, type);
    EXPECT_EQ(kind != CAPENTRY_ALIAS, type_is_instance(type));

    ast_t* from = ast_dup(type_of("p_plain"));
    type_convert(from, kind, TK_ISO, TK_ISO, TK_NONE, TK_NONE, from);
    ast_t* appended = ast_dup(type_of("p_plain"));
    type_set_instance(appended, TK_ISO, TK_EPHEMERAL);
    ASSERT_TRUE(cap_series_append(appended, from));
    EXPECT_EQ(kind != CAPENTRY_ALIAS, type_is_instance(appended));

    ast_free_unattached(appended);
    ast_free_unattached(from);
    ast_free_unattached(type);
  }
}

TEST_F(CapSetTest, CapParamReplaySplitAndParity)
{
  const char* src =
    "type Id[A: Any #any*] is A\n"
    "class Obj\n"
    "class Holder\n"
    "  fun hold(argument: Obj box) => None\n"
    "class P[A: Any #any*]\n"
    "  fun f(\n"
    "    p_plain: A,\n"
    "    p_eph: A^,\n"
    "    p_alias: A!,\n"
    "    p_iso: ref->(Id[A] iso),\n"
    "    p_iso_eph: ref->(Id[A] iso^),\n"
    "    p_iso_alias: ref->(Id[A] iso!),\n"
    "    p_a_alias_iso: ref->(Id[A!] iso),\n"
    "    p_a_eph_iso: ref->(Id[A^] iso),\n"
    "    p_a_alias_iso_eph: ref->(Id[A!] iso^)) => None\n"
    "class Q[A: Any #any]\n"
    "  fun g(\n"
    "    q_eph: A^,\n"
    "    q_alias: A!,\n"
    "    q_a_alias_iso: ref->(Id[A!] iso),\n"
    "    q_a_eph_iso: ref->(Id[A^] iso)) => None\n";
  TEST_COMPILE(src);

  cap_member_t all_starts[CAP_PERMITTED_MEMBERS_MAX];
  int start_count = capset_permitted_members(CAPSET_ANY_STAR, all_starts);
  ASSERT_EQ(10, start_count);

  struct ParamSpec
  {
    const char* owner;
    const char* method;
    size_t idx;
    const char* label;
    bool apply_box_view;
    bool expect_conv;
    bool expect_view;
  };

  const ParamSpec params[] = {
    {"P", "f", 0, "P:plain", false, false, false},
    {"P", "f", 1, "P:eph", false, false, false},
    {"P", "f", 2, "P:alias", false, false, false},
    {"P", "f", 3, "P:iso", false, true, false},
    {"P", "f", 4, "P:iso^", false, true, false},
    {"P", "f", 5, "P:iso!", false, true, false},
    {"P", "f", 6, "P:Id[A!] iso", false, true, false},
    {"P", "f", 7, "P:Id[A^] iso", false, true, false},
    {"P", "f", 8, "P:Id[A!] iso^", false, true, false},
    {"P", "f", 3, "P:box->(Id[A] iso)", true, true, true},
    {"P", "f", 4, "P:box->(Id[A] iso^)", true, true, true},
    {"P", "f", 5, "P:box->(Id[A] iso!)", true, true, true},
    {"P", "f", 6, "P:box->(Id[A!] iso)", true, true, true},
    {"P", "f", 2, "P:box->(A!)", true, false, true},
    {"Q", "g", 0, "Q:eph", false, false, false},
    {"Q", "g", 1, "Q:alias", false, false, false},
    {"Q", "g", 1, "Q:box->(A!)", true, false, true},
    {"Q", "g", 2, "Q:Id[A!] iso", false, true, false},
    {"Q", "g", 3, "Q:Id[A^] iso", false, true, false},
  };

  ast_t* m_p = lookup_member("P", "f");
  ASSERT_NE((ast_t*)NULL, m_p);
  ast_t* box_tok = ast_from(m_p, TK_BOX);

  auto box_view = [&](ast_t* base) -> ast_t* {
    ast_t* arrow = viewpoint_type(box_tok, base, &opt);
    ast_t* upper = viewpoint_upper(arrow, &opt);
    ast_free_unattached(arrow);
    return upper;
  };

  for(const auto& spec : params)
  {
    ast_t* m = lookup_member(spec.owner, spec.method);
    ASSERT_NE((ast_t*)NULL, m) << spec.label;
    ast_t* p = ast_childidx(ast_childidx(m, 3), spec.idx);
    ast_t* raw = ast_childidx(p, 1);
    ast_t* base = (ast_id(raw) == TK_ARROW) ? ast_childidx(raw, 1) : raw;
    ast_t* viewed = spec.apply_box_view ? box_view(base) : NULL;
    ast_t* ref = (viewed != NULL) ? viewed : base;
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ref)) << spec.label;
    EXPECT_EQ(spec.expect_conv, cap_series_has_conversion(ref)) << spec.label;
    EXPECT_EQ(spec.expect_view, cap_series_has_view(ref)) << spec.label;

    for(int i = 0; i < start_count; i++)
    {
      SCOPED_TRACE(std::string(spec.label) + " on " +
        name(all_starts[i].cap, all_starts[i].eph));
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;
      ASSERT_TRUE(cap_param_replay_split(ref, all_starts[i], caps, ephs,
        &count));
      ASSERT_EQ(1, count);

      ast_t* arg = argument(all_starts[i]);
      ast_t* reified = reify_typeparamref_typearg(ref, arg, &opt);
      ASSERT_EQ(TK_NOMINAL, ast_id(reified));
      token_id r_cap = type_cap(reified);
      token_id r_eph = cap_tracks_eph(r_cap) ? type_eph(reified) : TK_NONE;
      EXPECT_EQ(r_cap, caps[0]);
      EXPECT_EQ(r_eph, ephs[0]);

      if(reified != arg)
        ast_free_unattached(reified);

      ast_free_unattached(arg);
    }

    if(viewed != NULL)
      ast_free_unattached(viewed);
  }

  ast_free_unattached(box_tok);

  {
    token_id caps[CAP_SPLIT_MAX], ephs[CAP_SPLIT_MAX];
    int count = 0;
    EXPECT_FALSE(cap_param_replay_split(type_of("p_plain"),
      {TK_NONE, TK_NONE}, caps, ephs, &count));
  }

  {
    ast_t* ref = ast_dup(type_of("p_plain"));
    type_view(ref, CAPENTRY_VIEW_UPPER, TK_CAP_ANY_STAR, TK_NONE, TK_REF,
      TK_NONE, TK_NONE, ref);
    ASSERT_TRUE(type_apply_eph(ref, CAP_EPH_ALIAS, ref));

    token_id caps[CAP_SPLIT_MAX], ephs[CAP_SPLIT_MAX];
    int count = 0;
    ASSERT_TRUE(cap_param_replay_split(ref, {TK_ISO, TK_EPHEMERAL}, caps, ephs,
      &count));
    ASSERT_EQ(1, count);
    EXPECT_EQ(TK_ISO, caps[0]);
    EXPECT_EQ(TK_NONE, ephs[0]);

    ASSERT_TRUE(cap_param_replay_split(ref, {TK_ISO, TK_NONE}, caps, ephs,
      &count));
    ASSERT_EQ(1, count);
    EXPECT_EQ(TK_ISO, caps[0]);
    EXPECT_EQ(TK_ALIASED, ephs[0]);

    ASSERT_TRUE(cap_param_replay_split(ref, {TK_VAL, TK_NONE}, caps, ephs,
      &count));
    ASSERT_EQ(1, count);
    EXPECT_EQ(TK_VAL, caps[0]);
    EXPECT_EQ(TK_NONE, ephs[0]);
    ast_free_unattached(ref);
  }

  auto pair_set = [](const token_id* caps, const token_id* ephs, int count) {
    capset_t set = CAPSET_NONE;
    for(int i = 0; i < count; i++)
      set |= capset_of(caps[i], ephs[i]);
    return set;
  };

  // #read->#send* preserves iso^ from #send* alongside iso, val, tag.
  {
    ast_t* ref = ast_dup(type_of("p_plain"));
    type_convert(ref, CAPENTRY_ALIAS, TK_CAP_SEND_STAR, TK_NONE, TK_NONE,
      TK_NONE, ref);
    type_view(ref, CAPENTRY_VIEW_UPPER, TK_CAP_ANY_STAR, TK_NONE, TK_CAP_READ,
      TK_NONE, TK_NONE, ref);

    token_id caps[CAP_SPLIT_MAX], ephs[CAP_SPLIT_MAX];
    int count = 0;
    ASSERT_TRUE(cap_param_replay_split(ref, {TK_VAL, TK_NONE}, caps, ephs,
      &count));
    EXPECT_EQ(4, count);
    EXPECT_EQ("iso^ iso val tag", text(pair_set(caps, ephs, count)));
    ast_free_unattached(ref);
  }

  {
    ast_t* ref = ast_dup(type_of("p_plain"));
    type_view(ref, CAPENTRY_VIEW_LOWER, TK_BOX, TK_NONE, TK_CAP_READ, TK_NONE,
      TK_NONE, ref);

    token_id caps[CAP_SPLIT_MAX], ephs[CAP_SPLIT_MAX];
    int count = 0;
    ASSERT_TRUE(cap_param_replay_split(ref, {TK_REF, TK_NONE}, caps, ephs,
      &count));
    EXPECT_EQ(3, count);
    EXPECT_EQ("ref val box", text(pair_set(caps, ephs, count)));
    ast_free_unattached(ref);
  }

  {
    ast_t* ref = ast_dup(type_of("p_plain"));
    type_view(ref, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_TAG, TK_NONE,
      TK_NONE, ref);

    token_id caps[CAP_SPLIT_MAX], ephs[CAP_SPLIT_MAX];
    int count = 0;
    EXPECT_FALSE(cap_param_replay_split(ref, {TK_REF, TK_NONE}, caps, ephs,
      &count));
    ast_free_unattached(ref);
  }
}

TEST_F(CapSetTest, CapChangesAndParamEqual)
{
  const char* src =
    "type Id[A: Any #any*] is A\n"
    "trait Foo\n"
    "trait Bar\n"
    "class C1[A: Any #any]\n"
    "  fun f3(c_iso: ref->(Id[A] iso), c_iso_eph: ref->(Id[A] iso^),\n"
    "    c_plain: A) => None\n"
    "class C2[A: Any val]\n"
    "  fun f4(d_plain: A, d_val: ref->(Id[A] val), d_tag: ref->(Id[A] tag))\n"
    "    => None\n"
    "class C3[A: (Foo ref & Bar #read)]\n"
    "  fun f5(u_plain: A) => None\n"
    "primitive P\n"
    "  fun f1[A: Any #send*](a_alias: A!, a_eph: A^) => None\n"
    "  fun f2[A: Any #send](b_alias: A!, b_eph: A^) => None\n";
  TEST_COMPILE(src);

  auto param_tp = [&](const char* owner, const char* method,
    size_t idx, const char* label) -> ast_t* {
    ast_t* m = lookup_member(owner, method);
    EXPECT_NE((ast_t*)NULL, m) << label;
    ast_t* p = ast_childidx(ast_childidx(m, 3), idx);
    ast_t* t = ast_childidx(p, 1);
    ast_t* u = (ast_id(t) == TK_ARROW) ? ast_childidx(t, 1) : t;
    EXPECT_EQ(TK_TYPEPARAMREF, ast_id(u)) << label;
    return u;
  };

  ast_t* a_alias = param_tp("P", "f1", 0, "a_alias");
  ast_t* a_eph = param_tp("P", "f1", 1, "a_eph");
  ast_t* b_alias = param_tp("P", "f2", 0, "b_alias");
  ast_t* b_eph = param_tp("P", "f2", 1, "b_eph");
  ast_t* c_iso = param_tp("C1", "f3", 0, "c_iso");
  ast_t* c_iso_eph = param_tp("C1", "f3", 1, "c_iso_eph");
  ast_t* c_plain = param_tp("C1", "f3", 2, "c_plain");
  ast_t* d_plain = param_tp("C2", "f4", 0, "d_plain");
  ast_t* d_val = param_tp("C2", "f4", 1, "d_val");
  ast_t* d_tag = param_tp("C2", "f4", 2, "d_tag");
  ast_t* u_plain = param_tp("C3", "f5", 0, "u_plain");

  ast_t* box_tok = ast_from(c_plain, TK_BOX);
  auto box_view = [&](ast_t* base) -> ast_t* {
    ast_t* arrow = viewpoint_type(box_tok, base, &opt);
    ast_t* upper = viewpoint_upper(arrow, &opt);
    ast_free_unattached(arrow);
    return upper;
  };

  ast_t* c_boxed = box_view(c_plain);
  ast_t* d_boxed = box_view(d_plain);
  ast_t* c_b1 = box_view(c_iso);
  ast_t* c_b2 = box_view(c_iso_eph);
  ast_t* a_alias_boxed = box_view(a_alias);
  ast_t* b_alias_boxed = box_view(b_alias);
  ast_t* a_eph_boxed = box_view(a_eph);
  ast_t* b_eph_boxed = box_view(b_eph);

  EXPECT_TRUE(cap_series_has_view(c_boxed));
  EXPECT_TRUE(cap_series_has_view(d_boxed));
  EXPECT_NE(type_cap(c_boxed), type_cap(d_boxed));
  EXPECT_TRUE(cap_series_has_conversion(c_b1));
  EXPECT_TRUE(cap_series_has_view(c_b1));
  EXPECT_TRUE(cap_series_has_conversion(c_b2));
  EXPECT_TRUE(cap_series_has_view(c_b2));

  // Recorded (#send*) and unrecorded (#send) `!` / `^` match, bare and viewed.
  EXPECT_TRUE(cap_changes_equal(a_alias, b_alias));
  EXPECT_TRUE(cap_changes_equal(a_eph, b_eph));
  EXPECT_FALSE(cap_changes_equal(a_alias, b_eph));
  EXPECT_FALSE(cap_changes_equal(a_alias, a_alias_boxed));
  EXPECT_FALSE(cap_changes_equal(c_plain, c_iso));
  EXPECT_TRUE(cap_changes_equal(a_alias_boxed, b_alias_boxed));
  EXPECT_TRUE(cap_changes_equal(a_eph_boxed, b_eph_boxed));

  // Identical view with differing cached result caps (#any vs val) matches.
  EXPECT_TRUE(cap_changes_equal(c_boxed, d_boxed));

  EXPECT_FALSE(cap_changes_equal(c_iso, c_iso_eph));
  EXPECT_FALSE(cap_changes_equal(c_iso, d_val));
  EXPECT_FALSE(cap_changes_equal(c_iso, c_b1));
  EXPECT_FALSE(cap_changes_equal(c_b1, c_b2));

  // Id[A] val on C2[A: Any val] canonicalizes to A; d_tag keeps an explicit
  // conversion so differing constraints remain unequal in both argument orders.
  EXPECT_TRUE(cap_changes_equal(d_plain, d_val));
  EXPECT_TRUE(cap_param_equal(d_plain, d_val));
  EXPECT_FALSE(cap_param_equal(d_plain, d_tag));
  EXPECT_FALSE(cap_param_equal(c_plain, d_tag));
  EXPECT_FALSE(cap_param_equal(d_tag, c_plain));
  EXPECT_FALSE(cap_param_equal(u_plain, d_tag));
  EXPECT_FALSE(cap_param_equal(d_tag, u_plain));

  ast_free_unattached(c_boxed);
  ast_free_unattached(d_boxed);
  ast_free_unattached(c_b1);
  ast_free_unattached(c_b2);
  ast_free_unattached(a_alias_boxed);
  ast_free_unattached(b_alias_boxed);
  ast_free_unattached(a_eph_boxed);
  ast_free_unattached(b_eph_boxed);
  ast_free_unattached(box_tok);

  {
    ast_t* v_upper = ast_dup(c_plain);
    ast_t* v_lower = ast_dup(c_plain);
    ast_t* v_ref = ast_dup(c_plain);
    ast_t* v_iso = ast_dup(c_plain);
    ast_t* v_iso_eph = ast_dup(c_plain);
    ast_t* v_double = ast_dup(c_plain);
    ast_t* v_alias = ast_dup(c_plain);
    ast_t* v_alias_dup = ast_dup(c_plain);
    ast_t* v_consume = ast_dup(c_plain);

    type_view(v_upper, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
      TK_NONE, v_upper);
    type_view(v_lower, CAPENTRY_VIEW_LOWER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
      TK_NONE, v_lower);
    type_view(v_ref, CAPENTRY_VIEW_UPPER, TK_CAP_ANY, TK_NONE, TK_REF, TK_NONE,
      TK_NONE, v_ref);
    type_view(v_iso, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO, TK_NONE,
      TK_NONE, v_iso);
    type_view(v_iso_eph, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_ISO,
      TK_EPHEMERAL, TK_NONE, v_iso_eph);
    type_view(v_double, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_BOX, TK_NONE,
      TK_NONE, v_double);
    type_view(v_double, CAPENTRY_VIEW_UPPER, TK_TAG, TK_NONE, TK_REF, TK_NONE,
      TK_NONE, v_double);
    type_view(v_alias, CAPENTRY_VIEW_UPPER, TK_CAP_ANY, TK_NONE, TK_REF,
      TK_NONE, TK_NONE, v_alias);
    type_view(v_alias_dup, CAPENTRY_VIEW_UPPER, TK_CAP_ANY, TK_NONE, TK_REF,
      TK_NONE, TK_NONE, v_alias_dup);
    type_view(v_consume, CAPENTRY_VIEW_UPPER, TK_CAP_ANY, TK_NONE, TK_REF,
      TK_NONE, TK_NONE, v_consume);
    ASSERT_TRUE(type_apply_eph(v_alias, CAP_EPH_ALIAS, v_alias));
    ASSERT_TRUE(type_apply_eph(v_alias_dup, CAP_EPH_ALIAS, v_alias_dup));
    ASSERT_TRUE(type_apply_eph(v_consume, CAP_EPH_CONSUME, v_consume));

    EXPECT_FALSE(cap_changes_equal(v_upper, v_lower));
    EXPECT_FALSE(cap_changes_equal(v_upper, v_ref));
    EXPECT_FALSE(cap_changes_equal(v_iso, v_iso_eph));
    EXPECT_FALSE(cap_changes_equal(v_upper, v_double));
    EXPECT_TRUE(cap_changes_equal(v_alias, v_alias_dup));
    EXPECT_FALSE(cap_changes_equal(v_alias, v_consume));

    ast_free_unattached(v_upper);
    ast_free_unattached(v_lower);
    ast_free_unattached(v_ref);
    ast_free_unattached(v_iso);
    ast_free_unattached(v_iso_eph);
    ast_free_unattached(v_double);
    ast_free_unattached(v_alias);
    ast_free_unattached(v_alias_dup);
    ast_free_unattached(v_consume);
  }

  // #read->(Id[A] ref) yields {ref, val, box}, equal to Id[A] #read,
  // unequal to Id[A] #send (same count, different members) and Id[A] #alias.
  {
    ast_t* view_read = ast_dup(c_plain);
    type_convert(view_read, CAPENTRY_ALIAS, TK_REF, TK_NONE, TK_NONE, TK_NONE,
      view_read);
    type_view(view_read, CAPENTRY_VIEW_UPPER, TK_BOX, TK_NONE, TK_CAP_READ,
      TK_NONE, TK_NONE, view_read);

    ast_t* conv_read = ast_dup(c_plain);
    type_convert(conv_read, CAPENTRY_ALIAS, TK_CAP_READ, TK_NONE, TK_NONE,
      TK_NONE, conv_read);

    ast_t* conv_send = ast_dup(c_plain);
    type_convert(conv_send, CAPENTRY_ALIAS, TK_CAP_SEND, TK_NONE, TK_NONE,
      TK_NONE, conv_send);

    ast_t* conv_alias = ast_dup(c_plain);
    type_convert(conv_alias, CAPENTRY_ALIAS, TK_CAP_ALIAS, TK_NONE, TK_NONE,
      TK_NONE, conv_alias);

    EXPECT_TRUE(cap_param_equal(view_read, conv_read));
    EXPECT_TRUE(cap_param_equal(conv_read, view_read));
    EXPECT_FALSE(cap_param_equal(view_read, conv_send));
    EXPECT_FALSE(cap_param_equal(view_read, conv_alias));

    ast_free_unattached(view_read);
    ast_free_unattached(conv_read);
    ast_free_unattached(conv_send);
    ast_free_unattached(conv_alias);
  }
}
