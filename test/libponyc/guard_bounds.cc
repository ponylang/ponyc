#include <gtest/gtest.h>
#include <platform.h>
#include <type/guard.h>
#include <type/subtype.h>
#include "util.h"

class GuardBoundsTest : public PassTest
{
protected:
  // The type of parameter `index` of the method `name` of the type C.
  ast_t* param_type(const char* name, size_t index)
  {
    ast_t* method = lookup_member("C", name);
    return ast_childidx(ast_childidx(ast_childidx(method, 3), index), 1);
  }

  // Whether `sub` is a subtype of `super` when both name the narrowed type
  // parameters of `bounds`.
  bool narrowed_subtype(guard_bounds_t* bounds, ast_t* sub, ast_t* super)
  {
    ast_t* n_sub = ast_dup(sub);
    ast_t* n_super = ast_dup(super);
    guard_bounds_apply(bounds, n_sub);
    guard_bounds_apply(bounds, n_super);
    subtype_temp_typeparam_enter();
    bool ok = is_subtype(n_sub, n_super, NULL, &opt);
    subtype_temp_typeparam_leave();
    ast_free_unattached(n_sub);
    ast_free_unattached(n_super);
    return ok;
  }
};

static const char* bounds_src =
  "interface val I1\n"
  "  fun a(): None\n"
  "interface val I2\n"
  "  fun b(): None\n"
  "trait val T[X: Any val]\n"
  "class C\n"
  "  fun f[M: Any val, N: Any val](m: M, n: N, i1: I1, i2: I2, u: U8,\n"
  "    t: T[M], e: M!)\n"
  "  =>\n"
  "    None\n"
  "  fun g[M: I1](m: M, i1: I1, i2: I2) => None\n"
  "  fun h[M: Any val](m: M) =>\n"
  "    iftype M <: I1 then\n"
  "      k[M](m)\n"
  "    end\n"
  "  fun k[P: I1](p: P) => None\n";

TEST_F(GuardBoundsTest, ClauseBoundsItsTypeParameter)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* n = param_type("f", 1);
  ast_t* i1 = param_type("f", 2);

  ASSERT_FALSE(is_subtype(m, i1, NULL, &opt));

  ast_t* subs[] = {m};
  ast_t* sups[] = {i1};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 1, &opt);

  ASSERT_FALSE(guard_bounds_has_other_subjects(bounds));
  ASSERT_TRUE(narrowed_subtype(bounds, m, i1));

  // The clause says nothing about N, or about I2.
  ASSERT_FALSE(narrowed_subtype(bounds, n, i1));
  ASSERT_FALSE(narrowed_subtype(bounds, m, param_type("f", 3)));
  guard_bounds_free(bounds);
}

TEST_F(GuardBoundsTest, ClausesOnOneTypeParameterAddUp)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* i1 = param_type("f", 2);
  ast_t* i2 = param_type("f", 3);

  ast_t* subs[] = {m, m};
  ast_t* sups[] = {i1, i2};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 2, &opt);

  ASSERT_TRUE(narrowed_subtype(bounds, m, i1));
  ASSERT_TRUE(narrowed_subtype(bounds, m, i2));
  guard_bounds_free(bounds);
}

TEST_F(GuardBoundsTest, ClauseAddsToTheDeclaredConstraint)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("g", 0);
  ast_t* i1 = param_type("g", 1);
  ast_t* i2 = param_type("g", 2);

  ast_t* subs[] = {m};
  ast_t* sups[] = {i2};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 1, &opt);

  ASSERT_TRUE(narrowed_subtype(bounds, m, i1));
  ASSERT_TRUE(narrowed_subtype(bounds, m, i2));
  guard_bounds_free(bounds);
}

TEST_F(GuardBoundsTest, ClauseAgainstAnotherTypeParameter)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* n = param_type("f", 1);

  ASSERT_FALSE(is_subtype(m, n, NULL, &opt));

  ast_t* subs[] = {m};
  ast_t* sups[] = {n};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 1, &opt);

  ASSERT_TRUE(narrowed_subtype(bounds, m, n));
  ASSERT_FALSE(narrowed_subtype(bounds, n, m));
  guard_bounds_free(bounds);
}

TEST_F(GuardBoundsTest, RightSideNamesTheNarrowedTypeParameter)
{
  // M <: T[M]: the narrowed M is a subtype of T of the narrowed M.
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* t = param_type("f", 5);

  ast_t* subs[] = {m};
  ast_t* sups[] = {t};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 1, &opt);

  ASSERT_TRUE(narrowed_subtype(bounds, m, t));
  guard_bounds_free(bounds);
}

TEST_F(GuardBoundsTest, ClauseOrderDoesntMatter)
{
  // N <: T[M] and M <: I1: the narrowed N is a subtype of T of the narrowed M,
  // whichever clause comes first.
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* n = param_type("f", 1);
  ast_t* i1 = param_type("f", 2);
  ast_t* t = param_type("f", 5);

  ast_t* subs[] = {n, m};
  ast_t* sups[] = {t, i1};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 2, &opt);
  ASSERT_TRUE(narrowed_subtype(bounds, n, t));
  ASSERT_TRUE(narrowed_subtype(bounds, m, i1));
  guard_bounds_free(bounds);

  ast_t* other_subs[] = {m, n};
  ast_t* other_sups[] = {i1, t};
  bounds = guard_bounds_make(other_subs, other_sups, 2, &opt);
  ASSERT_TRUE(narrowed_subtype(bounds, n, t));
  ASSERT_TRUE(narrowed_subtype(bounds, m, i1));
  guard_bounds_free(bounds);
}

TEST_F(GuardBoundsTest, OtherSubjectsAreReported)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* i1 = param_type("f", 2);
  ast_t* u = param_type("f", 4);
  ast_t* aliased = param_type("f", 6);

  ast_t* subs[] = {u, m};
  ast_t* sups[] = {i1, i1};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 2, &opt);
  ASSERT_TRUE(guard_bounds_has_other_subjects(bounds));
  ASSERT_TRUE(narrowed_subtype(bounds, m, i1));
  guard_bounds_free(bounds);

  // M! isn't M: a bound on it doesn't bound M.
  ast_t* subs2[] = {aliased};
  ast_t* sups2[] = {i1};
  bounds = guard_bounds_make(subs2, sups2, 1, &opt);
  ASSERT_TRUE(guard_bounds_has_other_subjects(bounds));
  ASSERT_FALSE(narrowed_subtype(bounds, m, i1));
  guard_bounds_free(bounds);
}

TEST_F(GuardBoundsTest, ClausesOnOneSubjectAreCheckedTogether)
{
  const char* src =
    "interface val I1\n"
    "  fun a(): None\n"
    "class C\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N, u: U8, s: String, i: I1,\n"
    "    e: M!)\n"
    "  =>\n"
    "    None\n";

  DO(test_compile(src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* n = param_type("f", 1);
  ast_t* u = param_type("f", 2);
  ast_t* s = param_type("f", 3);
  ast_t* i = param_type("f", 4);
  ast_t* e = param_type("f", 5);

  // Each clause can hold.
  ast_t* one_sub[] = {m};
  ast_t* one_sup[] = {u};
  ASSERT_EQ(GUARD_REL_NO,
    guard_conjunction_unsatisfiable(one_sub, one_sup, 1, &opt));

  // M <: U8 and M <: String can't both hold.
  ast_t* same_sub[] = {m, m};
  ast_t* same_sup[] = {u, s};
  ASSERT_EQ(GUARD_REL_YES,
    guard_conjunction_unsatisfiable(same_sub, same_sup, 2, &opt));

  // M <: U8 and N <: String can.
  ast_t* two_sub[] = {m, n};
  ASSERT_EQ(GUARD_REL_NO,
    guard_conjunction_unsatisfiable(two_sub, same_sup, 2, &opt));

  // M <: U8 and M <: I1 can't: U8 has no method `a`. M <: I1 alone can.
  ast_t* iface_sup[] = {u, i};
  ASSERT_EQ(GUARD_REL_YES,
    guard_conjunction_unsatisfiable(same_sub, iface_sup, 2, &opt));

  // A third clause between the two doesn't hide them.
  ast_t* three_sub[] = {m, n, m};
  ast_t* three_sup[] = {u, u, s};
  ASSERT_EQ(GUARD_REL_YES,
    guard_conjunction_unsatisfiable(three_sub, three_sup, 3, &opt));

  // M and M! are checked apart, so the answer is no, although the two clauses
  // can't both hold.
  ast_t* alias_sub[] = {m, e};
  ASSERT_EQ(GUARD_REL_NO,
    guard_conjunction_unsatisfiable(alias_sub, same_sup, 2, &opt));
}
