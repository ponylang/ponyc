#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include <type/cap.h>
#include <type/reify.h>
#include <type/subtype.h>
#include <type/typeparam.h>

#include "util.h"

// Tests of capset_t, the set of capabilities that a type argument can have, and
// of the set that typeparam_capset gives for a type parameter.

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

TEST_F(CapSetTest, ContainmentIsTheExactConstraintRelation)
{
  for(token_id sub : all_caps)
  {
    for(token_id sub_eph : all_ephs)
    {
      for(token_id super : all_caps)
      {
        for(token_id super_eph : all_ephs)
        {
          capset_t a = capset_of(sub, sub_eph);
          capset_t b = capset_of(super, super_eph);
          EXPECT_EQ((a & ~b) == 0,
            is_cap_sub_cap_constraint_exact_eph(sub, sub_eph, super,
              super_eph)) << cap_print(sub) << cap_print(sub_eph) << " in " <<
            cap_print(super) << cap_print(super_eph);
        }
      }
    }
  }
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

  for(cap_compare_t* test : {is_cap_sub_cap_constraint,
    is_cap_sub_cap_constraint_exact_eph})
  {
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
        is_cap_sub_cap, false, &fail));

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
    EXPECT_TRUE(cap_series_compare(sub, super, is_cap_sub_cap, false, &fail));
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
// which is unsound, so a fix of the issues in `cause` has to make it empty.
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
    {"A: Foo iso", NULL, false, 0, "iso", "iso^", "", "#1931"},
    {"A: Foo trn", NULL, false, 0, "trn", "trn^", "", "#1931"},
    {"A: Foo ref", NULL, false, 0, "ref", "", "", ""},
    {"A: Foo val", NULL, false, 0, "val", "", "", ""},
    {"A: Foo box", NULL, false, 0, "box", "", "", ""},
    {"A: Foo tag", NULL, false, 0, "tag", "", "", ""},
    {"A: Foo #read", NULL, false, 0, "ref val box", "", "", ""},
    {"A: Foo #send", NULL, false, 0, "iso val tag", "iso^", "", "#1931"},
    {"A: Foo #share", NULL, false, 0, "val tag", "", "", ""},
    {"A: Foo #alias", NULL, false, 0, "ref val box tag", "", "", ""},
    {"A: Foo #any", NULL, false, 0, "iso trn ref val box tag", "iso^ trn^", "",
      "#1931"},
    {"A", NULL, false, 0, "iso trn ref val box tag", "iso^ trn^", "", "#1931"},
    {"A: Any #read", NULL, false, 0, "ref val box", "", "", ""},
    {"A: (Foo iso | Foo tag)", NULL, false, 0, "iso tag", "iso^", "", "#1931"},
    {"A: (Foo ref | Foo val)", NULL, false, 0, "ref val", "", "", ""},
    {"A: (Foo #read & T1 #share)", NULL, false, 0, "val", "", "", ""},
    {"A: (T1 tag & T2 #send)", NULL, false, 0, "iso val tag", "", "iso val",
      "#7382"},
    {"A: (T1 #send & T2 #read)", NULL, false, 0, "val", "", "", ""},
    {"A: (T1 #any & T2 val)", NULL, false, 0, "val", "", "", ""},
    {"A: Foo #any, B: A", NULL, false, 1, "iso trn ref val box tag",
      "iso^ trn^", "", "#1931"},
    {"A: Foo #any, B: A!", NULL, false, 1, "ref val box tag",
      "iso^ iso trn^ trn", "", "#1931"},
    {"A: Foo #send, B: A", NULL, false, 1, "iso val tag", "iso^", "", "#1931"},
    {"A: Foo #send, B: A!", NULL, false, 1, "val tag", "iso^ iso", "", "#1931"},
    {"A: Foo iso, B: A", NULL, false, 1, "iso", "iso^", "", "#1931"},
    {"A: Foo iso, B: A!", NULL, false, 1, "tag", "iso^ iso", "", "#1931"},
    {"A: Foo trn, B: A", NULL, false, 1, "trn", "trn^", "", "#1931"},
    {"A: Foo trn, B: A!", NULL, false, 1, "box", "trn^ trn", "", "#1931"},
    {"A: Foo #any, B: A!, C: B!", NULL, false, 2, "ref val box tag",
      "iso^ iso trn^ trn", "", "#1931"},
    {"A: Foo #any", "A <: Foo #share", false, 0, "val tag", "", "", ""},
    {"A: Foo #any", "A <: Foo #send", false, 0, "iso val tag", "iso^", "",
      "#1931"},
    {"A: Foo #any", "A <: Foo val", false, 0, "val", "", "", ""},
    {"A: Foo #any", "A <: Foo iso", false, 0, "iso", "iso^", "", "#1931"},
    {"A: Foo #any", "A <: Foo tag", false, 0, "tag", "", "", ""},
    {"A: Foo #any", "A <: Foo #read", false, 0, "ref val box", "", "", ""},
    {"A: Foo #any", "A <: (Foo iso | Foo val)", false, 0, "iso val", "iso^", "",
      "#1931"},
    {"A: Foo #any, B: Foo #any", "A <: B", false, 0, "iso trn ref val box tag",
      "iso^ trn^", "", "#1931"},
    {"A: Foo #any, B: Foo #any", "A <: B!", false, 0, "ref val box tag",
      "iso^ iso trn^ trn", "", "#1931"},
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
    {"A: Foo #any, B: Foo trn", "A! <: B!", false, 0, "trn box", "trn^",
      "", "#1931"},
    {"A: Foo #any, B: Foo val", "A! <: B", false, 0, "val", "", "", ""},
    {"A: Foo #read, B: Foo trn", "A! <: B!", false, 0, "box", "", "", ""},
    {"A: (Foo iso | Foo box), B: (Foo iso | Foo trn)", "A! <: B!", false, 0,
      "iso box", "iso^", "", "#1931"},
    {"A: Foo #any, B: #read", "A! <: B", false, 0, "trn ref val box", "", "",
      ""},
    {"A: Foo #any, B: #share", "A! <: B", false, 0, "iso val tag", "", "", ""},
    {"A: Foo #any, B: Foo #any", "(A!, B) <: (Foo tag, Foo box)", false, 0,
      "iso tag", "", "", ""},
    // With #1931, an iso^ takes the branch, and it's an iso for ponyc.
    {"A: Foo #any", "A! <: Foo iso", false, 0, "iso", "iso^", "iso", "#1931"},
    {"A: Foo #any", "A! <: Foo #send", false, 0, "iso val tag", "iso^", "",
      "#1931"},
    {"A: Foo #any", "A^ <: Foo iso^", false, 0, "iso", "iso^", "", "#1931"},
    {"A: Foo #any", "A^ <: Foo trn^", false, 0, "trn", "trn^", "", "#1931"},
    {"A: Foo #any", "A^ <: Foo tag", false, 0, "tag", "", "", ""},
    {"A: Foo #any", "A^ <: Foo iso", false, 0, "iso", "iso^", "", "#1931"},
    {"A: Foo #any", "A^ <: Foo #send", false, 0, "iso val tag", "iso^", "",
      "#1931"},
    {"A: Foo #any", "A^ <: Foo val", false, 0, "val", "", "", ""},
    {"A: Foo #any", "A <: Foo val", true, 0, "val", "", "", ""},
    {"A: Foo #any", "A! <: Foo tag", true, 0, "iso tag", "", "", ""},
    {"A: Foo #any, B: Foo #any", "(A!, B) <: (Foo tag, Foo box)", true, 0,
      "iso tag", "", "", ""},
    {"A: Foo #any", "A <: Foo iso", true, 0, "iso", "iso^", "", "#1931"},
    {"A: Foo #send", "A! <: Foo tag", false, 0, "iso val tag", "", "val",
      "#7382"},
    {"A: (Foo trn | Foo val)", "A! <: (Foo box & T1 #read)", false, 0,
      "trn val", "", "val", "#7382"},
    {"A: Foo #any, B: A!", "B! <: Foo tag", false, 1, "ref val box tag", "iso",
      "ref val box", "#1931, #7382"},
    {"A: Foo #any", "A <: Foo #send^", false, 0, "iso^ val tag", "", "", ""},
    {"A: Foo #any", "A <: Foo #any^", false, 0, "iso^ trn^ ref val box tag", "",
      "", ""},
    {"A: (T1 tag & T2 #read)", NULL, false, 0, "ref val box", "", "ref val box",
      "#7382"},
    {"A: Foo iso", "A <: Foo tag", false, 0, "iso", "", "iso", "#7382, #8002"},
    {"A: S", NULL, false, 0, "iso val", "iso^", "", "#1931"},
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
    {"A", "A^ <: Foo iso^ or A <: (P & Foo val)", "iso"}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(row.guard);
    TearDown();
    SetUp();
    std::string src = std::string("class Foo\n"
      "class Bar\n"
      "trait T[P: Any #any]\n"
      "  fun f[") + row.params + "]() => None\n"
      "  fun f[" + row.params + "]() iftype " + row.guard +
      " => None\n"
      "class K is T[Bar val]\n";
    TEST_COMPILE(src.c_str());

    ast_t* cond = find(lookup_type("K"), TK_IFTYPEGUARD);
    ASSERT_NE((ast_t*)NULL, cond);
    ast_t* tp = ast_child(typeparam_narrowing_store(cond));
    ASSERT_NE((ast_t*)NULL, tp);
    EXPECT_EQ(row.set, text(typeparam_capset(tp)));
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
