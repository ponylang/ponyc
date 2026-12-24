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
      "ref val box tag"}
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

  // The eight single capabilities, the five sets, #send^ and #any^.
  EXPECT_EQ(15u, named);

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
    {"A: Foo #any", "A! <: Foo tag", false, 0, "tag", "iso", "", "#8008"},
    {"A: Foo #any", "A! <: Foo #share", false, 0, "val tag", "iso", "",
      "#8008"},
    {"A: Foo #any", "A! <: Foo box", false, 0, "box", "trn", "", "#8008"},
    {"A: Foo #any", "A! <: Foo iso", false, 0, "iso", "iso^", "iso",
      "#1931, #8008"},
    {"A: Foo #any", "A! <: Foo #send", false, 0, "iso val tag", "iso^", "",
      "#1931"},
    {"A: Foo #any", "A^ <: Foo iso^", false, 0, "iso^", "iso", "",
      "#1931, #8008"},
    {"A: Foo #any", "A^ <: Foo trn^", false, 0, "trn^", "trn", "",
      "#1931, #8008"},
    {"A: Foo #any", "A^ <: Foo iso", false, 0, "iso", "iso^", "", "#1931"},
    {"A: Foo #any", "A^ <: Foo #send", false, 0, "iso val tag", "iso^", "",
      "#1931"},
    {"A: Foo #any", "A^ <: Foo val", false, 0, "val", "", "", ""},
    {"A: Foo #any", "A <: Foo val", true, 0, "val", "", "", ""},
    {"A: Foo #any", "A! <: Foo tag", true, 0, "tag", "iso", "", "#8008"},
    {"A: Foo #any", "A <: Foo iso", true, 0, "iso", "iso^", "", "#1931"},
    // #7382 makes the set too wide, and that hides the iso that #8008 leaves
    // out. An exact `&` alone gives only tag.
    {"A: Foo #send", "A! <: Foo tag", false, 0, "iso val tag", "", "val",
      "#7382, #8008"},
    {"A: (Foo trn | Foo val)", "A! <: (Foo box & T1 #read)", false, 0, "val",
      "trn", "val", "#7382, #8008"},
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
