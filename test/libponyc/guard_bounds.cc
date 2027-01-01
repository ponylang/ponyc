#include <gtest/gtest.h>
#include <platform.h>
#include <type/cap.h>
#include <type/guard.h>
#include <type/subtype.h>
#include <type/viewpoint.h>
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
  "  fun k[P: I1](p: P) => None\n"
  "  fun j[M: Any val, N: (M | I1)](m: M, n: N, u: (M | I1),\n"
  "    a: OrI1[M], v: box->M, p: (M, I1), d: Id[M]) => None\n"
  "  fun l[M: I1, N: I2](m: M, n: N, i1: I1, i2: I2) => None\n"
  "  fun o[M: Any val, N: M](m: M, n: N) => None\n"
  "  fun q[M: Con #read](m: M, v: M->I1) => None\n"
  "type OrI1[X: Any val] is (X | I1)\n"
  "type Id[X: Any val] is X\n";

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

  ASSERT_FALSE(guard_bounds_omits_clause(bounds));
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

TEST_F(GuardBoundsTest, ClausesWithOtherSubjectsAreLeftOut)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* i1 = param_type("f", 2);
  ast_t* u = param_type("f", 4);
  ast_t* aliased = param_type("f", 6);

  ast_t* subs[] = {u, m};
  ast_t* sups[] = {i1, i1};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 2, &opt);
  ASSERT_TRUE(guard_bounds_omits_clause(bounds));
  ASSERT_TRUE(narrowed_subtype(bounds, m, i1));
  guard_bounds_free(bounds);

  // M! isn't M: a bound on it doesn't bound M.
  ast_t* subs2[] = {aliased};
  ast_t* sups2[] = {i1};
  bounds = guard_bounds_make(subs2, sups2, 1, &opt);
  ASSERT_TRUE(guard_bounds_omits_clause(bounds));
  ASSERT_FALSE(narrowed_subtype(bounds, m, i1));
  guard_bounds_free(bounds);
}

// M <: M would make M bound itself.
TEST_F(GuardBoundsTest, ClauseWithItsTypeParameterOnTheRightIsLeftOut)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("f", 0);
  ast_t* i1 = param_type("f", 2);

  ast_t* subs[] = {m, m};
  ast_t* sups[] = {m, i1};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 2, &opt);
  ASSERT_TRUE(guard_bounds_omits_clause(bounds));
  ASSERT_TRUE(narrowed_subtype(bounds, m, i1));
  guard_bounds_free(bounds);

  // M in a union, an alias for one, a viewpoint and a tuple, and an alias for
  // M.
  for(size_t i : {2, 3, 4, 5, 6})
  {
    ast_t* subs2[] = {param_type("j", 0)};
    ast_t* sups2[] = {param_type("j", i)};
    bounds = guard_bounds_make(subs2, sups2, 1, &opt);
    ASSERT_TRUE(guard_bounds_omits_clause(bounds));
    guard_bounds_free(bounds);
  }
}

// N <: M bounds N by M, and M <: N then bounds M by that N, whose constraint
// names M as it was declared. f's M and N have the same constraint, and l's
// don't.
TEST_F(GuardBoundsTest, ClausesInOppositeDirectionsAreBothBounds)
{
  DO(test_compile(bounds_src, "expr"));

  const struct { const char* method; bool different; } cases[] = {
    {"f", false},
    {"l", true}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.method);
    ast_t* m = param_type(c.method, 0);
    ast_t* n = param_type(c.method, 1);

    ast_t* subs[] = {n, m};
    ast_t* sups[] = {m, n};
    guard_bounds_t* bounds = guard_bounds_make(subs, sups, 2, &opt);
    ASSERT_FALSE(guard_bounds_omits_clause(bounds));
    ASSERT_TRUE(narrowed_subtype(bounds, m, n));
    ASSERT_EQ(c.different, narrowed_subtype(bounds, n, param_type("g", 1)));
    ASSERT_EQ(c.different, narrowed_subtype(bounds, m, param_type("g", 2)));
    guard_bounds_free(bounds);
  }
}

// N's declared constraint names M, and that constraint doesn't bound M.
TEST_F(GuardBoundsTest, ClauseWithRightSideBoundedByTheLeftIsABound)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("j", 0);
  ast_t* n = param_type("j", 1);
  ASSERT_FALSE(is_subtype(m, n, NULL, &opt));

  ast_t* subs[] = {m};
  ast_t* sups[] = {n};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 1, &opt);
  ASSERT_FALSE(guard_bounds_omits_clause(bounds));
  ASSERT_TRUE(narrowed_subtype(bounds, m, n));
  guard_bounds_free(bounds);
}

// M's only constraint is Any val, which N <: M gives to N too. With N as its
// bound, M keeps it.
TEST_F(GuardBoundsTest, ClauseThatReversesAConstraintIsABound)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("o", 0);
  ast_t* n = param_type("o", 1);
  ASSERT_FALSE(is_subtype(m, n, NULL, &opt));

  ast_t* subs[] = {m};
  ast_t* sups[] = {n};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 1, &opt);
  ASSERT_FALSE(guard_bounds_omits_clause(bounds));
  ASSERT_TRUE(narrowed_subtype(bounds, m, n));
  guard_bounds_free(bounds);
}

// The left side of a viewpoint doesn't make M bound itself.
TEST_F(GuardBoundsTest, ClauseWithItsTypeParameterLeftOfAViewpointIsABound)
{
  DO(test_compile(bounds_src, "expr"));
  ast_t* m = param_type("q", 0);
  ast_t* v = param_type("q", 1);

  ast_t* subs[] = {m};
  ast_t* sups[] = {v};
  guard_bounds_t* bounds = guard_bounds_make(subs, sups, 1, &opt);
  ASSERT_FALSE(guard_bounds_omits_clause(bounds));
  guard_bounds_free(bounds);
}

// A check that an `or` guard narrows makes bounds for each alternative. Making
// them must not start the same check again.
TEST_F(GuardBoundsTest, AlternativesThatNameTheirTypeParameterInTypeArguments)
{
  static const struct { const char* typeparams; const char* guard; } cases[] =
  {
    {"X: Any #send", "X <: Array[X] #read or X <: Any val"},
    {"X: Any val", "X <: Array[X] ref or X <: Any #any"},
    {"X: Any trn", "X <: Array[X] #read or X <: Array[X] #any"}
  };

  for(const auto& c : cases)
  {
    std::string method = std::string("  fun f[") + c.typeparams + "](): U8";
    std::string src = "primitive P\n" + method + " iftype " + c.guard +
      " => 0\n" + method + " => 9\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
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

static guard_property_t check_presumed_safe_trait(
  const guard_possible_type_t* type, void* arg, pass_opt_t* opt)
{
  (void)opt;
  ast_t* safe_def = (ast_t*)arg;

  if((ast_id(type->type) == TK_NOMINAL) && (ast_data(type->type) == safe_def))
    return GUARD_PROPERTY_PRESUMED;

  return GUARD_PROPERTY_UNKNOWN;
}

static void noop_failed(const guard_possible_type_t* type, void* arg,
  pass_opt_t* opt)
{
  (void)type;
  (void)arg;
  (void)opt;
}

static bool always_irrelevant(ast_t* type, void* arg)
{
  (void)type;
  (void)arg;
  return false;
}

TEST_F(GuardBoundsTest, PossibleTypesBareLambdaIsNotPurelyAbstract)
{
  // PASS_FLATTEN forbids written bare-type union members, but flat `or` iftype
  // guards can synthesize them. A bare lambda is not purely abstract, so the
  // 12 unions below must not be skipped after SafeTrait.
  std::string src =
    "trait tag SafeTrait\n"
    "  fun \\noalloc\\ tag name()\n";
  std::string params = "s: SafeTrait, b: @{(): None}";

  for(int i = 0; i < 12; i++)
  {
    std::string is = std::to_string(i);
    src += "interface tag J" + is + "\n";
    params += ", j" + is + ": J" + is;
  }

  src += "class C\n  fun f(" + params + ") => None\n";

  DO(test_compile(src.c_str(), "expr"));
  ast_t* safe = param_type("f", 0);
  ast_t* bare = param_type("f", 1);

  ast_t* isect = ast_from(safe, TK_ISECTTYPE);
  ast_append(isect, ast_dup(safe));

  for(int i = 0; i < 12; i++)
  {
    ast_t* u = ast_from(safe, TK_UNIONTYPE);
    ast_append(u, ast_dup(bare));
    ast_append(u, ast_dup(param_type("f", (size_t)(2 + i))));
    ast_append(isect, u);
  }

  guard_possible_check_t check = {check_presumed_safe_trait, noop_failed,
    always_irrelevant, ast_data(safe)};
  ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
    guard_check_possible_types(&check, isect, &opt));

  ast_free_unattached(isect);
}

static guard_property_t check_holds_generic_class(
  const guard_possible_type_t* type, void* arg, pass_opt_t* opt)
{
  (void)opt;
  ast_t* cls_def = (ast_t*)arg;

  if((ast_id(type->type) == TK_NOMINAL) && (ast_data(type->type) == cls_def))
    return GUARD_PROPERTY_HOLDS;

  return GUARD_PROPERTY_UNKNOWN;
}

TEST_F(GuardBoundsTest, PossibleTypesNonExponentialSingleUnionExceedingBudget)
{
  // 33 * 33 = 1089 distinct arms exceed the 1024-branch multi-union budget;
  // a single union must still finish without hitting the cutoff, whereas
  // intersecting it with a 2-arm union applies the multi-union budget and hits
  // cutoff.
  std::string src =
    "class C1\n"
    "  fun tag m() => None\n"
    "class S[X: Any val]\n"
    "  fun tag m() => None\n"
    "interface val I[X: Any val]\n"
    "  fun tag m()\n";

  std::string params =
    "c1: C1 val, c1t: C1 tag, s: S[P0] val, it: I[P0] val";

  for(int i = 0; i < 33; i++)
  {
    src += "primitive P" + std::to_string(i) + "\n";
    params += ", p" + std::to_string(i) + ": P" + std::to_string(i);
  }

  src += "class C\n  fun f(" + params + ") => None\n";
  DO(test_compile(src.c_str(), "expr"));

  ast_t* c1 = param_type("f", 0);
  ast_t* c1t = param_type("f", 1);
  ast_t* s_tmpl = param_type("f", 2);
  ast_t* i_tmpl = param_type("f", 3);
  ast_t* prims[33];

  for(int i = 0; i < 33; i++)
    prims[i] = param_type("f", (size_t)(4 + i));

  ast_t* big_s = ast_from(c1, TK_UNIONTYPE);
  ast_t* big_i = ast_from(c1, TK_UNIONTYPE);

  for(int i = 0; i < 33; i++)
  {
    for(int j = 0; j < 33; j++)
    {
      ast_t* tup_s = ast_from(c1, TK_TUPLETYPE);
      ast_append(tup_s, ast_dup(prims[i]));
      ast_append(tup_s, ast_dup(prims[j]));
      ast_t* s_arm = ast_dup(s_tmpl);
      ast_t* s_ta = ast_childidx(s_arm, 2);
      ast_t* new_s_ta = ast_from(c1, TK_TYPEARGS);
      ast_append(new_s_ta, tup_s);
      ast_replace(&s_ta, new_s_ta);
      ast_append(big_s, s_arm);

      ast_t* tup_i = ast_from(c1, TK_TUPLETYPE);
      ast_append(tup_i, ast_dup(prims[i]));
      ast_append(tup_i, ast_dup(prims[j]));
      ast_t* i_arm = ast_dup(i_tmpl);
      ast_t* i_ta = ast_childidx(i_arm, 2);
      ast_t* new_i_ta = ast_from(c1, TK_TYPEARGS);
      ast_append(new_i_ta, tup_i);
      ast_replace(&i_ta, new_i_ta);
      ast_append(big_i, i_arm);
    }
  }

  guard_possible_check_t check = {check_holds_generic_class, noop_failed,
    always_irrelevant, ast_data(s_tmpl)};
  ASSERT_EQ(GUARD_PROPERTY_HOLDS,
    guard_check_possible_types(&check, big_s, &opt));

  ast_t* isect1 = ast_from(c1, TK_ISECTTYPE);
  ast_append(isect1, ast_dup(c1));
  ast_append(isect1, ast_dup(big_i));

  astlist_t* targets1 = NULL;
  ASSERT_EQ(GUARD_SINGLE_OK,
    guard_find_single_concrete_type(isect1, &targets1, &opt));
  ASSERT_NE((astlist_t*)NULL, targets1);
  ASSERT_EQ((size_t)1, astlist_length(targets1));
  ASSERT_EQ(ast_data(c1), ast_data(astlist_data(targets1)));
  guard_targets_free(targets1);

  ast_t* dup_union = ast_from(c1, TK_UNIONTYPE);
  ast_append(dup_union, ast_dup(c1));
  ast_append(dup_union, ast_dup(c1));

  ast_t* isect2 = ast_from(c1, TK_ISECTTYPE);
  ast_append(isect2, dup_union);
  ast_append(isect2, ast_dup(big_i));

  astlist_t* targets2 = NULL;
  ASSERT_EQ(GUARD_SINGLE_OK,
    guard_find_single_concrete_type(isect2, &targets2, &opt));
  ASSERT_NE((astlist_t*)NULL, targets2);
  ASSERT_EQ((size_t)1, astlist_length(targets2));
  ASSERT_EQ(ast_data(c1), ast_data(astlist_data(targets2)));
  guard_targets_free(targets2);

  // Top-level plain union containing a single >1024-arm union intersection
  // `((C1 val & big_i) | C1 tag)` must finish without hitting cutoff.
  ast_t* outer_union = ast_from(c1, TK_UNIONTYPE);
  ast_append(outer_union, ast_dup(isect1));
  ast_append(outer_union, ast_dup(c1t));
  astlist_t* targets_outer = NULL;
  ASSERT_EQ(GUARD_SINGLE_OK,
    guard_find_single_concrete_type(outer_union, &targets_outer, &opt));
  ASSERT_NE((astlist_t*)NULL, targets_outer);
  ASSERT_EQ((size_t)1, astlist_length(targets_outer));
  ASSERT_EQ(ast_data(c1), ast_data(astlist_data(targets_outer)));
  guard_targets_free(targets_outer);
  ast_free_unattached(outer_union);

  // Intersecting a 2-arm union with the 1089-arm union (2 * 1089 = 2178)
  // enters budgeted mode on the 2-arm union and hits cutoff at the 1089-arm
  // union (budget = 512 < 1089).
  ast_t* two_arm = ast_from(c1, TK_UNIONTYPE);
  ast_append(two_arm, ast_dup(c1));
  ast_append(two_arm, ast_dup(c1t));

  ast_t* isect3 = ast_from(c1, TK_ISECTTYPE);
  ast_append(isect3, two_arm);
  ast_append(isect3, big_i);

  astlist_t* targets3 = (astlist_t*)0x1;
  ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
    guard_find_single_concrete_type(isect3, &targets3, &opt));
  ASSERT_EQ((astlist_t*)NULL, targets3);

  ast_free_unattached(big_s);
  ast_free_unattached(isect1);
  ast_free_unattached(isect2);
  ast_free_unattached(isect3);
}

typedef struct precedence_check_ctx_t
{
  void* holds_def;
  void* presumed_def;
  void* never_def;
  void* fails_def;
  void* indet_def;
  size_t failed_calls;
} precedence_check_ctx_t;

static guard_property_t check_precedence(const guard_possible_type_t* type,
  void* arg, pass_opt_t* opt)
{
  (void)opt;
  precedence_check_ctx_t* ctx = (precedence_check_ctx_t*)arg;

  if(ast_id(type->type) != TK_NOMINAL)
    return GUARD_PROPERTY_UNKNOWN;

  void* def = ast_data(type->type);

  if(def == ctx->holds_def)
    return GUARD_PROPERTY_HOLDS;

  if(def == ctx->presumed_def)
    return GUARD_PROPERTY_PRESUMED;

  if(def == ctx->never_def)
    return GUARD_PROPERTY_NEVER;

  if(def == ctx->fails_def)
    return GUARD_PROPERTY_FAILS;

  if(def == ctx->indet_def)
    return GUARD_PROPERTY_INDETERMINATE;

  return GUARD_PROPERTY_UNKNOWN;
}

static void count_failed(const guard_possible_type_t* type, void* arg,
  pass_opt_t* opt)
{
  (void)type;
  (void)opt;
  ((precedence_check_ctx_t*)arg)->failed_calls++;
}

TEST_F(GuardBoundsTest, PossibleTypesExactBoundaryAndOutcomePrecedence)
{
  std::string src =
    "class C1 is TAbsIndet\n"
    "class C2\n"
    "trait val TPresumed\n"
    "trait val TAbsIndet\n"
    "trait val TFails\n"
    "class CIndet is (TPresumed & TFails)\n";

  std::string params =
    "c1: C1 val, c2: C2 val, tp: TPresumed, ta: TAbsIndet, tf: TFails, "
    "ci: CIndet val, tup: (U8, U8)";
  std::string cutoff_unions;

  for(int i = 0; i < 22; i++)
  {
    src += "interface val K" + std::to_string(i) + "\n";
    params += ", k" + std::to_string(i) + ": K" + std::to_string(i);
  }

  for(int i = 0; i < 11; i++)
  {
    if(i > 0)
      cutoff_unions += " & ";

    cutoff_unions += "(K" + std::to_string(2 * i) + " | K" +
      std::to_string(2 * i + 1) + ")";
  }

  // Bracketing type parameters force cutoff arms to sort strictly before
  // (`ACutoff*`) or strictly after (`ZCutoff*`) `M*` arms in canonical order.
  src += "class C\n  fun f["
    "ACutoff: (" + cutoff_unions + " & C1 val), "
    "ACutoffProp: (" + cutoff_unions + " & CIndet val), "
    "MC1: C1 val, MC2: C2 val, MTf: TFails, MTp: TPresumed, "
    "ZCutoff: (" + cutoff_unions + " & C1 val), "
    "ZCutoffProp: (" + cutoff_unions + " & CIndet val)"
    "](" + params + ", ac: ACutoff, acp: ACutoffProp, mc1: MC1, mc2: MC2, "
    "mtf: MTf, mtp: MTp, zc: ZCutoff, zcp: ZCutoffProp) => None\n";
  DO(test_compile(src.c_str(), "expr"));

  ast_t* c1 = param_type("f", 0);
  ast_t* c2 = param_type("f", 1);
  ast_t* tp = param_type("f", 2);
  ast_t* ta = param_type("f", 3);
  ast_t* tf = param_type("f", 4);
  ast_t* ci = param_type("f", 5);
  ast_t* tup = param_type("f", 6);
  ast_t* ks[22];

  for(int i = 0; i < 22; i++)
    ks[i] = param_type("f", (size_t)(7 + i));

  ast_t* ac = param_type("f", 29);
  ast_t* acp = param_type("f", 30);
  ast_t* mc1 = param_type("f", 31);
  ast_t* mc2 = param_type("f", 32);
  ast_t* mtf = param_type("f", 33);
  ast_t* mtp = param_type("f", 34);
  ast_t* zc = param_type("f", 35);
  ast_t* zcp = param_type("f", 36);

  // Exact 1024-branch boundary: 10 two-arm unions (2^10 = 1024) succeed,
  // while 11 two-arm unions (2^11 = 2048) return INDETERMINATE.
  auto make_n_unions = [&](int n, ast_t* extra)
  {
    ast_t* isect = ast_from(c1, TK_ISECTTYPE);
    ast_append(isect, ast_dup(extra));

    for(int i = 0; i < n; i++)
    {
      ast_t* u = ast_from(c1, TK_UNIONTYPE);
      ast_append(u, ast_dup(ks[2 * i]));
      ast_append(u, ast_dup(ks[2 * i + 1]));
      ast_append(isect, u);
    }

    return isect;
  };

  ast_t* single_10 = make_n_unions(10, c1);
  astlist_t* t10 = NULL;
  ASSERT_EQ(GUARD_SINGLE_OK,
    guard_find_single_concrete_type(single_10, &t10, &opt));
  ASSERT_EQ((size_t)1, astlist_length(t10));
  ASSERT_EQ(ast_data(c1), ast_data(astlist_data(t10)));
  guard_targets_free(t10);
  ast_free_unattached(single_10);

  ast_t* single_11 = make_n_unions(11, c1);
  ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
    guard_find_single_concrete_type(single_11, NULL, &opt));

  ASSERT_EQ(GUARD_SINGLE_NONE,
    guard_find_single_concrete_type(NULL, NULL, &opt));
  ASSERT_EQ(GUARD_SINGLE_OK,
    guard_find_single_concrete_type(c1, NULL, &opt));
  ASSERT_EQ(GUARD_SINGLE_NONE,
    guard_find_single_concrete_type(tp, NULL, &opt));

  ASSERT_EQ(GUARD_SINGLE_NONE,
    guard_find_single_concrete_type(tup, NULL, &opt));

  // Fast-path top-level unions: same concrete nominal with distinct caps
  // returns GUARD_SINGLE_OK with 1 target; direct abstract or tuple arm
  // returns GUARD_SINGLE_NONE.
  {
    ast_t* c1_tag = ast_dup(c1);
    ast_setid(ast_childidx(c1_tag, 3), TK_TAG);
    ast_t* u_same = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_same, ast_dup(c1));
    ast_append(u_same, c1_tag);
    astlist_t* tt = NULL;
    ASSERT_EQ(GUARD_SINGLE_OK,
      guard_find_single_concrete_type(u_same, &tt, &opt));
    ASSERT_EQ((size_t)1, astlist_length(tt));
    ASSERT_EQ(ast_data(c1), ast_data(astlist_data(tt)));
    guard_targets_free(tt);
    ast_free_unattached(u_same);

    ast_t* u_abs = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_abs, ast_dup(c1));
    ast_append(u_abs, ast_dup(tp));
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u_abs, NULL, &opt));
    ast_free_unattached(u_abs);

    ast_t* u_tup = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_tup, ast_dup(c1));
    ast_append(u_tup, ast_dup(tup));
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u_tup, NULL, &opt));
    ast_free_unattached(u_tup);
  }

  ast_t* c1_and_c2 = ast_from(c1, TK_ISECTTYPE);
  ast_append(c1_and_c2, ast_dup(c1));
  ast_append(c1_and_c2, ast_dup(c2));
  ASSERT_EQ(GUARD_SINGLE_NONE,
    guard_find_single_concrete_type(c1_and_c2, NULL, &opt));
  ast_free_unattached(c1_and_c2);

  ast_t* tup_and_c1 = ast_from(c1, TK_ISECTTYPE);
  ast_append(tup_and_c1, ast_dup(tup));
  ast_append(tup_and_c1, ast_dup(c1));
  ASSERT_EQ(GUARD_SINGLE_NONE,
    guard_find_single_concrete_type(tup_and_c1, NULL, &opt));
  ast_free_unattached(tup_and_c1);

  // Tuple-vs-nominal refutation in intersected unions drops ((U8, U8) & C2)
  // and leaves only C1 in both single-concrete and property modes.
  {
    ast_t* u1 = ast_from(c1, TK_UNIONTYPE);
    ast_append(u1, ast_dup(c1));
    ast_append(u1, ast_dup(tup));
    ast_t* u2 = ast_from(c1, TK_UNIONTYPE);
    ast_append(u2, ast_dup(c1));
    ast_append(u2, ast_dup(c2));
    ast_t* isect_tup = ast_from(c1, TK_ISECTTYPE);
    ast_append(isect_tup, u1);
    ast_append(isect_tup, u2);

    astlist_t* tt = NULL;
    ASSERT_EQ(GUARD_SINGLE_OK,
      guard_find_single_concrete_type(isect_tup, &tt, &opt));
    ASSERT_EQ((size_t)1, astlist_length(tt));
    ASSERT_EQ(ast_data(c1), ast_data(astlist_data(tt)));
    guard_targets_free(tt);

    precedence_check_ctx_t ctx = {ast_data(c1), NULL, ast_data(c2), NULL, NULL,
      0};
    guard_possible_check_t chk = {check_precedence, count_failed,
      always_irrelevant, &ctx};
    ASSERT_EQ(GUARD_PROPERTY_HOLDS,
      guard_check_possible_types(&chk, isect_tup, &opt));
    ASSERT_EQ((size_t)0, ctx.failed_calls);
    ast_free_unattached(isect_tup);
  }

  ast_t* c1_or_c2 = ast_from(c1, TK_UNIONTYPE);
  ast_append(c1_or_c2, ast_dup(c1));
  ast_append(c1_or_c2, ast_dup(c2));
  ASSERT_EQ(GUARD_SINGLE_NONE,
    guard_find_single_concrete_type(c1_or_c2, NULL, &opt));
  ast_free_unattached(c1_or_c2);

  // Symmetric NONE-beats-INDETERMINATE in guard_find_single_concrete_type,
  // using bracketing type parameters (`ACutoff` < `M*` < `ZCutoff`) so the
  // cutoff arm executes first when `order == 0` and last when `order == 1`.
  for(int order = 0; order < 2; order++)
  {
    ast_t* cut = (order == 0) ? ac : zc;
    ast_t* u = ast_from(c1, TK_UNIONTYPE);
    ast_append(u, ast_dup(cut));
    ast_append(u, ast_dup(mtp));
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u, NULL, &opt));
    ast_free_unattached(u);

    ast_t* u_conflict = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_conflict, ast_dup(cut));
    ast_append(u_conflict, ast_dup(mc1));
    ast_append(u_conflict, ast_dup(mc2));
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u_conflict, NULL, &opt));
    ast_free_unattached(u_conflict);
  }

  // Symmetric branch combination in guard_check_possible_types:
  // FAILS > UNKNOWN > INDETERMINATE > HOLDS, with cutoff executing both first
  // (`ACutoffProp`) and last (`ZCutoffProp`).
  for(int order = 0; order < 2; order++)
  {
    ast_t* cut = (order == 0) ? acp : zcp;
    precedence_check_ctx_t ctx = {NULL, NULL, NULL, ast_data(tf), NULL, 0};
    guard_possible_check_t chk = {check_precedence, count_failed,
      always_irrelevant, &ctx};

    ast_t* u_fail = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_fail, ast_dup(cut));
    ast_append(u_fail, ast_dup(mtf));
    ASSERT_EQ(GUARD_PROPERTY_FAILS,
      guard_check_possible_types(&chk, u_fail, &opt));
    ASSERT_EQ((size_t)1, ctx.failed_calls);
    ast_free_unattached(u_fail);

    ctx.failed_calls = 0;
    ast_t* u_unk = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_unk, ast_dup(cut));
    ast_append(u_unk, ast_dup(mtp));
    ASSERT_EQ(GUARD_PROPERTY_UNKNOWN,
      guard_check_possible_types(&chk, u_unk, &opt));
    ASSERT_EQ((size_t)0, ctx.failed_calls);
    ast_free_unattached(u_unk);
  }

  // Leaf GUARD_PROPERTY_INDETERMINATE precedence: concrete INDETERMINATE
  // overrides PRESUMED and NEVER and blocks skipping abstract unions;
  // NEVER overrides abstract INDETERMINATE; PRESUMED overrides abstract
  // INDETERMINATE; abstract INDETERMINATE overrides abstract FAILS.
  {
    precedence_check_ctx_t ctx = {NULL, ast_data(tp), ast_data(tf), NULL,
      ast_data(ci), 0};
    guard_possible_check_t chk = {check_precedence, count_failed,
      always_irrelevant, &ctx};

    ast_t* flat_pres = ast_from(c1, TK_ISECTTYPE);
    ast_append(flat_pres, ast_dup(tp));
    ast_append(flat_pres, ast_dup(ci));
    ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
      guard_check_possible_types(&chk, flat_pres, &opt));
    ast_free_unattached(flat_pres);

    ast_t* flat_never = ast_from(c1, TK_ISECTTYPE);
    ast_append(flat_never, ast_dup(tf));
    ast_append(flat_never, ast_dup(ci));
    ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
      guard_check_possible_types(&chk, flat_never, &opt));
    ASSERT_EQ((size_t)0, ctx.failed_calls);
    ast_free_unattached(flat_never);

    ast_t* isect = make_n_unions(11, tp);
    ast_append(isect, ast_dup(ci));
    ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
      guard_check_possible_types(&chk, isect, &opt));
    ast_free_unattached(isect);
  }

  {
    precedence_check_ctx_t ctx = {NULL, ast_data(tp), ast_data(c1),
      ast_data(tf), ast_data(ta), 0};
    guard_possible_check_t chk = {check_precedence, count_failed,
      always_irrelevant, &ctx};

    ast_t* pres_and_indet = ast_from(c1, TK_ISECTTYPE);
    ast_append(pres_and_indet, ast_dup(tp));
    ast_append(pres_and_indet, ast_dup(ta));
    ASSERT_EQ(GUARD_PROPERTY_HOLDS,
      guard_check_possible_types(&chk, pres_and_indet, &opt));
    ast_free_unattached(pres_and_indet);

    ast_t* never_and_indet = ast_from(c1, TK_ISECTTYPE);
    ast_append(never_and_indet, ast_dup(c1));
    ast_append(never_and_indet, ast_dup(ta));
    ASSERT_EQ(GUARD_PROPERTY_FAILS,
      guard_check_possible_types(&chk, never_and_indet, &opt));
    ASSERT_EQ((size_t)1, ctx.failed_calls);
    ast_free_unattached(never_and_indet);

    ctx.failed_calls = 0;
    ast_t* fails_and_indet = ast_from(c1, TK_ISECTTYPE);
    ast_append(fails_and_indet, ast_dup(tf));
    ast_append(fails_and_indet, ast_dup(ta));
    ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
      guard_check_possible_types(&chk, fails_and_indet, &opt));
    ASSERT_EQ((size_t)0, ctx.failed_calls);
    ast_free_unattached(fails_and_indet);
  }

  ast_free_unattached(single_11);
}

typedef struct lambda_tiebreak_ctx_t
{
  void* l1_def;
  void* l2_def;
  void* t1_def;
  void* t2_def;
  void* failed_def;
} lambda_tiebreak_ctx_t;

static guard_property_t check_lambda_tiebreak(
  const guard_possible_type_t* type, void* arg, pass_opt_t* opt)
{
  (void)opt;
  lambda_tiebreak_ctx_t* ctx = (lambda_tiebreak_ctx_t*)arg;

  if(ast_id(type->type) != TK_NOMINAL)
    return GUARD_PROPERTY_UNKNOWN;

  void* def = ast_data(type->type);

  if((def == ctx->l1_def) || (def == ctx->l2_def))
    return GUARD_PROPERTY_HOLDS;

  if((def == ctx->t1_def) || (def == ctx->t2_def))
    return GUARD_PROPERTY_FAILS;

  return GUARD_PROPERTY_UNKNOWN;
}

static void record_failed_def(const guard_possible_type_t* type, void* arg,
  pass_opt_t* opt)
{
  (void)opt;
  ((lambda_tiebreak_ctx_t*)arg)->failed_def = ast_data(type->type);
}

TEST_F(GuardBoundsTest, PossibleTypesLambdaTieBreakIgnoresHygienicIdOrder)
{
  // Swapping declaration order of `{(U16): None}` and `{(U8): None}` reverses
  // their sequential hygienic `$N` interface IDs. Tie-breaking between
  // `(L1 | T1)` and `(L2 | T2)` must pick the same union (same T1 vs T2) in
  // all declaration and `&` orders.
  const char* programs[] =
  {
    "trait val T1\n"
    "trait val T2\n"
    "class C\n"
    "  fun f(l1: {(U16): None} tag, l2: {(U8): None} tag, t1: T1, t2: T2) =>\n"
    "    None\n",

    "trait val T1\n"
    "trait val T2\n"
    "class C\n"
    "  fun f(l2: {(U8): None} tag, l1: {(U16): None} tag, t1: T1, t2: T2) =>\n"
    "    None\n"
  };

  int expected_winner = 0;

  for(int p = 0; p < 2; p++)
  {
    SCOPED_TRACE(p);
    DO(test_compile(programs[p], "expr"));
    ast_t* l1 = param_type("f", (p == 0) ? 0 : 1);
    ast_t* l2 = param_type("f", (p == 0) ? 1 : 0);
    ast_t* t1 = param_type("f", 2);
    ast_t* t2 = param_type("f", 3);

    for(int order = 0; order < 2; order++)
    {
      ast_t* u1 = ast_from(t1, TK_UNIONTYPE);
      ast_append(u1, ast_dup(l1));
      ast_append(u1, ast_dup(t1));
      ast_t* u2 = ast_from(t1, TK_UNIONTYPE);
      ast_append(u2, ast_dup(l2));
      ast_append(u2, ast_dup(t2));
      ast_t* isect = ast_from(t1, TK_ISECTTYPE);

      if(order == 0)
      {
        ast_append(isect, u1);
        ast_append(isect, u2);
      } else {
        ast_append(isect, u2);
        ast_append(isect, u1);
      }

      lambda_tiebreak_ctx_t ctx = {ast_data(l1), ast_data(l2), ast_data(t1),
        ast_data(t2), NULL};
      guard_possible_check_t chk = {check_lambda_tiebreak, record_failed_def,
        always_irrelevant, &ctx};
      ASSERT_EQ(GUARD_PROPERTY_FAILS,
        guard_check_possible_types(&chk, isect, &opt));
      int winner = (ctx.failed_def == ast_data(t1)) ? 1 :
        ((ctx.failed_def == ast_data(t2)) ? 2 : 0);
      ASSERT_NE(0, winner);

      if((p == 0) && (order == 0))
        expected_winner = winner;
      else
        ASSERT_EQ(expected_winner, winner);

      ast_free_unattached(isect);
    }

    TearDown();
    SetUp();
  }
}

typedef struct relevant_ctx_t
{
  void* rel1_def;
  void* rel2_def;
} relevant_ctx_t;

static guard_property_t check_relevant_presumed(
  const guard_possible_type_t* type, void* arg, pass_opt_t* opt)
{
  (void)opt;
  relevant_ctx_t* ctx = (relevant_ctx_t*)arg;

  if(ast_id(type->type) != TK_NOMINAL)
    return GUARD_PROPERTY_UNKNOWN;

  void* def = ast_data(type->type);

  if((def == ctx->rel1_def) || (def == ctx->rel2_def))
    return GUARD_PROPERTY_PRESUMED;

  return GUARD_PROPERTY_UNKNOWN;
}

static bool is_rel_nominal(ast_t* type, void* arg)
{
  relevant_ctx_t* ctx = (relevant_ctx_t*)arg;
  return ast_data(type) == ctx->rel1_def;
}

TEST_F(GuardBoundsTest, PossibleTypesRelevantBucketPriority)
{
  // A purely abstract relevant union whose name sorts after irrelevant unions
  // must expand first (setting PRESUMED and skipping the 12 irrelevant unions)
  // through direct, alias, type-parameter, and intersection arms.
  std::string src =
    "trait val ZRel1\n"
    "trait val ZRel2\n"
    "type ZRelAlias is ZRel1\n";
  std::string params = "z1: ZRel1, z2: ZRel2, za: ZRelAlias";

  for(int i = 0; i < 24; i++)
  {
    src += "interface val K" + std::to_string(i) + "\n";
    params += ", k" + std::to_string(i) + ": K" + std::to_string(i);
  }

  src += "class C\n  fun f[ZTp: ZRel1](" + params + ", ztp: ZTp) => None\n";
  DO(test_compile(src.c_str(), "expr"));

  ast_t* z1 = param_type("f", 0);
  ast_t* z2 = param_type("f", 1);
  ast_t* za = param_type("f", 2);
  ast_t* ks[24];

  for(int i = 0; i < 24; i++)
    ks[i] = param_type("f", (size_t)(3 + i));

  ast_t* ztp = param_type("f", 27);
  relevant_ctx_t ctx = {ast_data(z1), ast_data(z2)};
  guard_possible_check_t rel_chk = {check_relevant_presumed, noop_failed,
    is_rel_nominal, &ctx};
  guard_possible_check_t irrel_chk = {check_relevant_presumed, noop_failed,
    always_irrelevant, &ctx};

  for(int mode = 0; mode < 4; mode++)
  {
    ast_t* rel_u = ast_from(z1, TK_UNIONTYPE);

    if(mode == 0)
    {
      ast_append(rel_u, ast_dup(z1));
    } else if(mode == 1) {
      // Wrap `za` in an intersection so relevance checks look through aliases
      // inside compound arms.
      ast_t* arm_alias = ast_from(z1, TK_ISECTTYPE);
      ast_append(arm_alias, ast_dup(ks[0]));
      ast_append(arm_alias, ast_dup(za));
      ast_append(rel_u, arm_alias);
    } else if(mode == 2) {
      ast_append(rel_u, ast_dup(ztp));
    } else {
      ast_t* arm_isect = ast_from(z1, TK_ISECTTYPE);
      ast_append(arm_isect, ast_dup(ks[0]));
      ast_append(arm_isect, ast_dup(z1));
      ast_append(rel_u, arm_isect);
    }

    ast_append(rel_u, ast_dup(z2));

    ast_t* isect = ast_from(z1, TK_ISECTTYPE);

    for(int i = 0; i < 12; i++)
    {
      ast_t* u = ast_from(z1, TK_UNIONTYPE);
      ast_append(u, ast_dup(ks[2 * i]));
      ast_append(u, ast_dup(ks[2 * i + 1]));
      ast_append(isect, u);
    }

    ast_append(isect, rel_u);

    ASSERT_EQ(GUARD_PROPERTY_HOLDS,
      guard_check_possible_types(&rel_chk, isect, &opt));
    // Counterfactual: without `relevant`, `ZRel` sorts after `K0..K23` and
    // hits the 1024-branch cutoff.
    ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
      guard_check_possible_types(&irrel_chk, isect, &opt));
    ast_free_unattached(isect);
  }
}

static guard_property_t check_val_holds_ref_fails(
  const guard_possible_type_t* type, void* arg, pass_opt_t* opt)
{
  (void)arg;
  (void)opt;

  if(ast_id(type->type) != TK_NOMINAL)
    return GUARD_PROPERTY_UNKNOWN;

  token_id cap = type_cap(type->self);

  if(cap == TK_VAL)
    return GUARD_PROPERTY_HOLDS;

  if(cap == TK_REF)
    return GUARD_PROPERTY_FAILS;

  return GUARD_PROPERTY_UNKNOWN;
}

TEST_F(GuardBoundsTest, PossibleTypesModifiedTuplesAndCapSeries)
{
  // 1) Viewpoint-wrapped tuples (`this->(SA, U8)`, `this->(T, U8)`,
  // `this->(C1 iso, U8)`): struct-alias tuples widen recursively while
  // type-parameter elements stay conservatively unrefuted.
  // 2) Both `!` and viewpoint widening over an ephemeral capability drop
  // ephemerality instead of leaking `#any^`.
  // 3) `(A val | A ref)` preserves both arms in both orders, and duplicate
  // arrow arms `(this->C1 box | this->C1 box)` deduplicate cleanly.
  const char* src =
    "class C1\n"
    "class C2\n"
    "struct val S\n"
    "type SA is S val\n"
    "trait TRead\n"
    "class C\n"
    "  fun f[T: S val, A: TRead #read, E: C2 iso](c1: C1 val,\n"
    "    s_tup: (S val, U8), s_tup16: (S val, U16), a_val: A val,\n"
    "    a_ref: A ref, sa_tup: (SA, U8), t_tup: (T, U8),\n"
    "    c1_tup: (C1 iso, U8), c2_val: C2 val, e_view: this->C2 iso^,\n"
    "    e_alias: E!) =>\n"
    "    None\n";
  DO(test_compile(src, "expr"));

  ast_t* c1 = param_type("f", 0);
  ast_t* s_tup = param_type("f", 1);
  ast_t* s_tup16 = param_type("f", 2);
  ast_t* a_val = param_type("f", 3);
  ast_t* a_ref = param_type("f", 4);
  ast_t* sa_tup = param_type("f", 5);
  ast_t* t_tup = param_type("f", 6);
  ast_t* c1_tup = param_type("f", 7);
  ast_t* c2_val = param_type("f", 8);
  ast_t* e_view = param_type("f", 9);
  ast_t* e_alias = param_type("f", 10);

  // Wrap tuples in `this->` so modifier widening runs on tuple members.
  auto wrap_this_arrow = [&](ast_t* inner)
  {
    ast_t* arr = ast_from(c1, TK_ARROW);
    ast_append(arr, ast_from(c1, TK_THISTYPE));
    ast_append(arr, ast_dup(inner));
    return arr;
  };

  ast_t* ta = wrap_this_arrow(sa_tup);
  ast_t* tt = wrap_this_arrow(t_tup);
  ast_t* tc1 = wrap_this_arrow(c1_tup);

  // Modified tuple `this->(C1 iso, U8) & C1 val` is unsatisfiable and drops,
  // leaving only C1 val.
  {
    ast_t* unsat = ast_from(c1, TK_ISECTTYPE);
    ast_append(unsat, ast_dup(tc1));
    ast_append(unsat, ast_dup(c1));
    ast_t* u = ast_from(c1, TK_UNIONTYPE);
    ast_append(u, ast_dup(c1));
    ast_append(u, unsat);
    ASSERT_EQ(GUARD_SINGLE_OK,
      guard_find_single_concrete_type(u, NULL, &opt));
    ast_free_unattached(u);
  }

  // `this->(SA, U8)` unfolds `SA` recursively: `(this->(SA, U8) & (S val, U8))`
  // survives while `(this->(SA, U8) & (S val, U16))` is refuted ->
  // GUARD_SINGLE_OK.
  {
    ast_t* sat = ast_from(c1, TK_ISECTTYPE);
    ast_append(sat, ast_dup(ta));
    ast_append(sat, ast_dup(s_tup));
    ast_t* u = ast_from(c1, TK_UNIONTYPE);
    ast_append(u, ast_dup(c1));
    ast_append(u, sat);
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u, NULL, &opt));
    ast_free_unattached(u);

    ast_t* unsat = ast_from(c1, TK_ISECTTYPE);
    ast_append(unsat, ast_dup(ta));
    ast_append(unsat, ast_dup(s_tup16));
    ast_t* u_ok = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_ok, ast_dup(c1));
    ast_append(u_ok, unsat);
    ASSERT_EQ(GUARD_SINGLE_OK,
      guard_find_single_concrete_type(u_ok, NULL, &opt));
    ast_free_unattached(u_ok);
  }

  // `this->(T, U8)` contains a type parameter inside a tuple, so both
  // `(this->(T, U8) & (S val, U8))` and `(this->(T, U8) & (S val, U16))` stay
  // conservatively unrefuted.
  for(ast_t* other : {s_tup, s_tup16})
  {
    ast_t* isect = ast_from(c1, TK_ISECTTYPE);
    ast_append(isect, ast_dup(tt));
    ast_append(isect, ast_dup(other));
    ast_t* u = ast_from(c1, TK_UNIONTYPE);
    ast_append(u, ast_dup(c1));
    ast_append(u, isect);
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u, NULL, &opt));
    ast_free_unattached(u);
  }

  ast_free_unattached(ta);
  ast_free_unattached(tt);
  ast_free_unattached(tc1);

  // Viewpoint widening on `this->C2 iso^` strips ephemerality so
  // `(this->C2 iso^ & C2 val)` survives.
  {
    ast_t* ev_val = ast_from(c1, TK_ISECTTYPE);
    ast_append(ev_val, ast_dup(e_view));
    ast_append(ev_val, ast_dup(c2_val));
    ast_t* u_view = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_view, ast_dup(c1));
    ast_append(u_view, ev_val);
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u_view, NULL, &opt));
    ast_free_unattached(u_view);
  }

  // Alias widening (`!`) on an ephemeral constraint (`E_eph: C2 iso^` aliased
  // via `E_eph!`) widens to non-ephemeral `#any` rather than `#any^`, so
  // `(E_eph! & C2 val)` survives instead of being falsely refuted.
  {
    ast_t* e_def_copy = ast_dup((ast_t*)ast_data(e_alias));
    ast_setid(ast_childidx(ast_childidx(e_def_copy, 1), 4), TK_EPHEMERAL);
    ast_t* e_ref_copy = ast_dup(e_alias);
    ast_setdata(e_ref_copy, e_def_copy);
    ast_t* isect = ast_from(c1, TK_ISECTTYPE);
    ast_append(isect, e_ref_copy);
    ast_append(isect, ast_dup(c2_val));
    ast_t* u = ast_from(c1, TK_UNIONTYPE);
    ast_append(u, ast_dup(c1));
    ast_append(u, isect);
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u, NULL, &opt));
    ast_free_unattached(u);
    ast_free_unattached(e_def_copy);
  }

  // `(A val | A ref)` and `(A ref | A val)` must check both arms without
  // dropping `A ref`.
  for(int order = 0; order < 2; order++)
  {
    ast_t* u = ast_from(c1, TK_UNIONTYPE);

    if(order == 0)
    {
      ast_append(u, ast_dup(a_val));
      ast_append(u, ast_dup(a_ref));
    } else {
      ast_append(u, ast_dup(a_ref));
      ast_append(u, ast_dup(a_val));
    }

    precedence_check_ctx_t ctx = {NULL, NULL, NULL, NULL, NULL, 0};
    guard_possible_check_t chk = {check_val_holds_ref_fails, count_failed,
      always_irrelevant, &ctx};
    ASSERT_EQ(GUARD_PROPERTY_FAILS,
      guard_check_possible_types(&chk, u, &opt));
    ASSERT_EQ((size_t)1, ctx.failed_calls);
    ast_free_unattached(u);
  }

  // Identical `this->C1 box` arms at distinct source positions deduplicate to
  // 1 arm; intersecting with 10 distinct 2-arm unions (`2^10 = 1024`) stays
  // within the branch limit only when `(da | db)` collapses to 1.
  {
    std::string dsrc = "class C1\n";
    std::string dparams = "c1: C1 val, a: this->C1 box, b: this->C1 box";

    for(int i = 0; i < 20; i++)
    {
      std::string ti = "T" + std::to_string(i);
      dsrc += "interface val " + ti + "\n";
      dparams += ", t" + std::to_string(i) + ": " + ti;
    }

    dsrc += "class C\n  fun f(" + dparams + ") => None\n";
    TearDown();
    SetUp();
    DO(test_compile(dsrc.c_str(), "expr"));
    ast_t* dc1 = param_type("f", 0);
    ast_t* da = param_type("f", 1);
    ast_t* db = param_type("f", 2);
    ASSERT_NE(ast_pos(da), ast_pos(db));
    ast_t* isect = ast_from(dc1, TK_ISECTTYPE);
    ast_append(isect, ast_dup(dc1));
    ast_t* dup_u = ast_from(dc1, TK_UNIONTYPE);
    ast_append(dup_u, ast_dup(da));
    ast_append(dup_u, ast_dup(db));
    ast_append(isect, dup_u);

    for(int i = 0; i < 10; i++)
    {
      ast_t* u = ast_from(dc1, TK_UNIONTYPE);
      ast_append(u, ast_dup(param_type("f", (size_t)(3 + 2 * i))));
      ast_append(u, ast_dup(param_type("f", (size_t)(4 + 2 * i))));
      ast_append(isect, u);
    }

    ASSERT_EQ(GUARD_SINGLE_OK,
      guard_find_single_concrete_type(isect, NULL, &opt));
    ast_free_unattached(isect);
  }
}

TEST_F(GuardBoundsTest, PossibleTypesArrowUnionChains)
{
  // A 12-level linear union chain with `this->` wrappers at every level
  // intersected with `C0 box` must not hit cutoff, while a depth-11 binary
  // `this->`-wrapped union tree (2^11 = 2048 > 1024) must hit cutoff.
  {
    std::string chain_src = "class C0\n";
    std::string chain_params = "c0: C0 box";

    for(int i = 1; i <= 13; i++)
    {
      chain_src += "class C" + std::to_string(i) + "\n";
      chain_params += ", v" + std::to_string(i) + ": this->C" +
        std::to_string(i) + " box";
    }

    chain_src += "class C\n  fun f(" + chain_params + ") => None\n";
    DO(test_compile(chain_src.c_str(), "expr"));
    ast_t* c0 = param_type("f", 0);
    ast_t* chain = ast_dup(c0);

    for(int i = 1; i <= 12; i++)
    {
      ast_t* leaf = param_type("f", (size_t)i);
      ASSERT_EQ(TK_ARROW, ast_id(leaf));
      ast_t* u = ast_from(c0, TK_UNIONTYPE);
      ast_append(u, ast_dup(leaf));
      ast_append(u, chain);
      ast_t* wrapped = ast_from(c0, TK_ARROW);
      ast_append(wrapped, ast_from(c0, TK_THISTYPE));
      ast_append(wrapped, u);
      chain = wrapped;
    }

    ast_t* isect = ast_from(c0, TK_ISECTTYPE);
    ast_append(isect, ast_dup(c0));
    ast_append(isect, chain);
    ASSERT_EQ(GUARD_SINGLE_OK,
      guard_find_single_concrete_type(isect, NULL, &opt));
    ast_free_unattached(isect);

    // Depth-11 binary `this->`-wrapped union tree (2^11 = 2048 > 1024) hits
    // the branch cutoff -> GUARD_SINGLE_INDETERMINATE.
    ast_t* tree_a = ast_from(c0, TK_UNIONTYPE);
    ast_append(tree_a, ast_dup(c0));
    ast_append(tree_a, ast_dup(param_type("f", 1)));
    ast_t* tree_b = ast_from(c0, TK_UNIONTYPE);
    ast_append(tree_b, ast_dup(c0));
    ast_append(tree_b, ast_dup(param_type("f", 2)));

    for(int d = 0; d < 11; d++)
    {
      ast_t* wa = ast_from(c0, TK_ARROW);
      ast_append(wa, ast_from(c0, TK_THISTYPE));
      ast_append(wa, ast_dup(tree_a));
      ast_t* wb = ast_from(c0, TK_ARROW);
      ast_append(wb, ast_from(c0, TK_THISTYPE));
      ast_append(wb, ast_dup(tree_b));
      ast_t* next_a = ast_from(c0, TK_UNIONTYPE);
      ast_append(next_a, wa);
      ast_append(next_a, wb);

      ast_t* a_tag = ast_from(c0, TK_UNIONTYPE);
      ast_append(a_tag, tree_a);
      ast_append(a_tag, ast_dup(param_type("f", (size_t)(d + 3))));
      ast_t* wa2 = ast_from(c0, TK_ARROW);
      ast_append(wa2, ast_from(c0, TK_THISTYPE));
      ast_append(wa2, a_tag);
      ast_t* wb2 = ast_from(c0, TK_ARROW);
      ast_append(wb2, ast_from(c0, TK_THISTYPE));
      ast_append(wb2, tree_b);
      ast_t* next_b = ast_from(c0, TK_UNIONTYPE);
      ast_append(next_b, wa2);
      ast_append(next_b, wb2);
      tree_a = next_a;
      tree_b = next_b;
    }

    ast_free_unattached(tree_b);
    ast_t* bin_isect = ast_from(c0, TK_ISECTTYPE);
    ast_append(bin_isect, ast_dup(c0));
    ast_append(bin_isect, tree_a);
    ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
      guard_find_single_concrete_type(bin_isect, NULL, &opt));
    ast_free_unattached(bin_isect);
  }
}

TEST_F(GuardBoundsTest, PossibleTypesMutualCycleCanonicalization)
{
  // Mutually recursive narrowed type parameters in `iftype` must tie-break
  // `(B & C)` and `(C & B)` identically so `u_good` (`... | Z1`) always beats
  // `u_bad` (`... | Z2`) in all assignments and `&` orders.
  {
    std::string mut_src =
      "trait val I\n"
      "trait val J\n"
      "trait val Wrap[X]\n"
      "trait box Z1\n"
      "trait box Z2\n"
      "trait box Z3\n";
    std::string kparams = "z1: this->Z1, z2: this->Z2, z3: this->Z3, ti: I";

    for(int i = 0; i < 22; i++)
    {
      std::string ki = "K" + std::to_string(i);
      mut_src += "interface val " + ki + "\n";
      kparams += ", k" + std::to_string(i) + ": " + ki;
    }

    mut_src +=
      "class Test[B: Any #any, C: Any #any]\n"
      "  fun f(" + kparams + ") =>\n"
      "    iftype (B, C) <: ((Wrap[C] & I), (Wrap[B] & J)) then\n"
      "      let b: (B | None) = None\n"
      "      let c: (C | None) = None\n"
      "      None\n"
      "    end\n";
    DO(test_compile(mut_src.c_str(), "expr"));
    ast_t* fn = lookup_member("Test", "f");
    ast_t* params_ast = ast_childidx(fn, 3);
    ast_t* z1 = ast_childidx(ast_childidx(params_ast, 0), 1);
    ast_t* z2 = ast_childidx(ast_childidx(params_ast, 1), 1);
    ast_t* z3 = ast_childidx(ast_childidx(params_ast, 2), 1);
    ast_t* ti = ast_childidx(ast_childidx(params_ast, 3), 1);
    ASSERT_EQ(TK_ARROW, ast_id(z1));
    ASSERT_EQ(TK_ARROW, ast_id(z2));
    ASSERT_EQ(TK_ARROW, ast_id(z3));
    ast_t* body = ast_childidx(fn, 7);
    ast_t* iftype = ast_child(ast_child(body));
    ast_t* then_seq = ast_childidx(iftype, 2);
    ast_t* let_b = ast_child(then_seq);
    ast_t* let_c = ast_sibling(let_b);
    ast_t* tp_b = ast_child(ast_childidx(ast_child(let_b), 1));
    ast_t* tp_c = ast_child(ast_childidx(ast_child(let_c), 1));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(tp_b));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(tp_c));

    struct
    {
      void* z1_def;
      void* z2_def;
      void* i_def;
      bool saw_z1;
      bool saw_z2;
    } mut_ctx = {ast_data(ast_childidx(z1, 1)), ast_data(ast_childidx(z2, 1)),
      ast_data(ti), false, false};

    auto check_mut_holds = [](const guard_possible_type_t* type, void* arg,
      pass_opt_t* opt) -> guard_property_t
    {
      (void)opt;
      auto* ctx = (decltype(&mut_ctx))arg;
      void* def = (ast_id(type->type) == TK_NOMINAL) ?
        ast_data(type->type) : NULL;

      if(def == ctx->z1_def)
        ctx->saw_z1 = true;

      if(def == ctx->z2_def)
        ctx->saw_z2 = true;

      return ((def == ctx->z1_def) || (def == ctx->i_def)) ?
        GUARD_PROPERTY_HOLDS : GUARD_PROPERTY_UNKNOWN;
    };

    auto is_mut_rel = [](ast_t* type, void* arg) -> bool
    {
      auto* ctx = (decltype(&mut_ctx))arg;
      return ast_data(type) == ctx->i_def;
    };

    guard_possible_check_t mut_chk = {check_mut_holds, noop_failed,
      is_mut_rel, &mut_ctx};

    for(int swap_bc = 0; swap_bc < 2; swap_bc++)
    {
      for(int order = 0; order < 2; order++)
      {
        SCOPED_TRACE(swap_bc * 2 + order);
        mut_ctx.saw_z1 = false;
        mut_ctx.saw_z2 = false;
        ast_t* bc = ast_from(ti, TK_ISECTTYPE);
        ast_append(bc, ast_dup(tp_b));
        ast_append(bc, ast_dup(tp_c));
        ast_t* cb = ast_from(ti, TK_ISECTTYPE);
        ast_append(cb, ast_dup(tp_c));
        ast_append(cb, ast_dup(tp_b));

        // Wrap `z1`/`z2` in `(this->Z1 & this->Z3)` so `(B & C)` sorts first
        // and `Z1 < Z2` breaks the tie only if `(B & C)` and `(C & B)` match.
        ast_t* z1_arm = ast_from(ti, TK_ISECTTYPE);
        ast_append(z1_arm, ast_dup(z1));
        ast_append(z1_arm, ast_dup(z3));
        ast_t* z2_arm = ast_from(ti, TK_ISECTTYPE);
        ast_append(z2_arm, ast_dup(z2));
        ast_append(z2_arm, ast_dup(z3));

        ast_t* u_good = ast_from(ti, TK_UNIONTYPE);
        ast_append(u_good, (swap_bc == 0) ? bc : cb);
        ast_append(u_good, z1_arm);

        ast_t* u_bad = ast_from(ti, TK_UNIONTYPE);
        ast_append(u_bad, (swap_bc == 0) ? cb : bc);
        ast_append(u_bad, z2_arm);

        ast_t* isect = ast_from(ti, TK_ISECTTYPE);

        if(order == 0)
        {
          ast_append(isect, u_good);
          ast_append(isect, u_bad);
        } else {
          ast_append(isect, u_bad);
          ast_append(isect, u_good);
        }

        for(int i = 0; i < 11; i++)
        {
          ast_t* ku = ast_from(ti, TK_UNIONTYPE);
          ast_append(ku, ast_dup(ast_childidx(
            ast_childidx(params_ast, (size_t)(4 + 2 * i)), 1)));
          ast_append(ku, ast_dup(ast_childidx(
            ast_childidx(params_ast, (size_t)(5 + 2 * i)), 1)));
          ast_append(isect, ku);
        }

        ASSERT_EQ(GUARD_PROPERTY_HOLDS,
          guard_check_possible_types(&mut_chk, isect, &opt));
        ASSERT_TRUE(mut_ctx.saw_z1);
        ASSERT_FALSE(mut_ctx.saw_z2);
        ast_free_unattached(isect);
      }
    }

    // Cross-stack mutual cycle between a narrowed type parameter `T` and an
    // anonymous interface `L` whose `apply` returns `T`: `(T & L)` and
    // `(L & T)` must tie-break identically so `u_good` (`... | Z1`) wins.
    {
      std::string cross_src =
        "trait box Z1\n"
        "trait box Z2\n"
        "trait box Z3\n";
      std::string cparams = "z1: this->Z1, z2: this->Z2, z3: this->Z3";

      for(int i = 0; i < 22; i++)
      {
        std::string ki = "K" + std::to_string(i);
        cross_src += "interface val " + ki + "\n";
        cparams += ", k" + std::to_string(i) + ": " + ki;
      }

      cross_src +=
        "class Test[T: Any #any]\n"
        "  fun f(" + cparams + ") =>\n"
        "    iftype T <: Z1 then\n"
        "      let xt: (T | None) = None\n"
        "      let xl: ({(): None} box | None) = None\n"
        "      None\n"
        "    end\n";
      TearDown();
      SetUp();
      DO(test_compile(cross_src.c_str(), "expr"));
      ast_t* cfn = lookup_member("Test", "f");
      ast_t* cparams_ast = ast_childidx(cfn, 3);
      ast_t* cz1 = ast_childidx(ast_childidx(cparams_ast, 0), 1);
      ast_t* cz2 = ast_childidx(ast_childidx(cparams_ast, 1), 1);
      ast_t* cz3 = ast_childidx(ast_childidx(cparams_ast, 2), 1);
      ast_t* cbody = ast_childidx(cfn, 7);
      ast_t* ciftype = ast_child(ast_child(cbody));
      ast_t* cthen = ast_childidx(ciftype, 2);
      ast_t* clet_t = ast_child(cthen);
      ast_t* clet_l = ast_sibling(clet_t);
      ast_t* ct = ast_child(ast_childidx(ast_child(clet_t), 1));
      ast_t* clam = ast_child(ast_childidx(ast_child(clet_l), 1));
      ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ct));
      ASSERT_EQ(TK_NOMINAL, ast_id(clam));

      // Wire a true cross-stack mutual cycle: `T`'s narrowed constraint is
      // `clam` and `clam`'s `apply` return type is `T`.
      ast_t* ct_old = ast_childidx((ast_t*)ast_data(ct), 1);
      ast_replace(&ct_old, ast_dup(clam));
      ast_t* clam_apply = ast_child(ast_childidx((ast_t*)ast_data(clam), 4));
      ast_t* apply_ret = ast_childidx(clam_apply, 4);
      ast_replace(&apply_ret, ast_dup(ct));

      struct
      {
        void* z1_def;
        void* z2_def;
        void* lam_def;
        bool saw_z1;
        bool saw_z2;
      } cross_ctx = {
        ast_data(ast_childidx(cz1, 1)), ast_data(ast_childidx(cz2, 1)),
        ast_data(clam), false, false
      };

      auto check_cross_holds = [](const guard_possible_type_t* type, void* arg,
        pass_opt_t* opt) -> guard_property_t
      {
        (void)opt;
        auto* ctx = (decltype(&cross_ctx))arg;
        void* def = (ast_id(type->type) == TK_NOMINAL) ?
          ast_data(type->type) : NULL;

        if(def == ctx->z1_def)
          ctx->saw_z1 = true;

        if(def == ctx->z2_def)
          ctx->saw_z2 = true;

        return ((def == ctx->z1_def) || (def == ctx->lam_def)) ?
          GUARD_PROPERTY_HOLDS : GUARD_PROPERTY_UNKNOWN;
      };

      auto is_cross_rel = [](ast_t* type, void* arg) -> bool
      {
        auto* ctx = (decltype(&cross_ctx))arg;
        return ast_data(type) == ctx->lam_def;
      };

      guard_possible_check_t cross_chk = {check_cross_holds, noop_failed,
        is_cross_rel, &cross_ctx};

      for(int swap = 0; swap < 2; swap++)
      {
        for(int order = 0; order < 2; order++)
        {
          SCOPED_TRACE(swap * 2 + order);
          cross_ctx.saw_z1 = false;
          cross_ctx.saw_z2 = false;
          ast_t* tl = ast_from(clam, TK_ISECTTYPE);
          ast_append(tl, ast_dup(ct));
          ast_append(tl, ast_dup(clam));
          ast_t* lt = ast_from(clam, TK_ISECTTYPE);
          ast_append(lt, ast_dup(clam));
          ast_append(lt, ast_dup(ct));

          ast_t* z1_arm = ast_from(clam, TK_ISECTTYPE);
          ast_append(z1_arm, ast_dup(cz1));
          ast_append(z1_arm, ast_dup(cz3));
          ast_t* z2_arm = ast_from(clam, TK_ISECTTYPE);
          ast_append(z2_arm, ast_dup(cz2));
          ast_append(z2_arm, ast_dup(cz3));

          ast_t* u_good = ast_from(clam, TK_UNIONTYPE);
          ast_append(u_good, (swap == 0) ? tl : lt);
          ast_append(u_good, z1_arm);

          ast_t* u_bad = ast_from(clam, TK_UNIONTYPE);
          ast_append(u_bad, (swap == 0) ? lt : tl);
          ast_append(u_bad, z2_arm);

          ast_t* isect = ast_from(clam, TK_ISECTTYPE);

          if(order == 0)
          {
            ast_append(isect, u_good);
            ast_append(isect, u_bad);
          } else {
            ast_append(isect, u_bad);
            ast_append(isect, u_good);
          }

          for(int i = 0; i < 11; i++)
          {
            ast_t* ku = ast_from(clam, TK_UNIONTYPE);
            ast_append(ku, ast_dup(ast_childidx(
              ast_childidx(cparams_ast, (size_t)(3 + 2 * i)), 1)));
            ast_append(ku, ast_dup(ast_childidx(
              ast_childidx(cparams_ast, (size_t)(4 + 2 * i)), 1)));
            ast_append(isect, ku);
          }

          ASSERT_EQ(GUARD_PROPERTY_HOLDS,
            guard_check_possible_types(&cross_chk, isect, &opt));
          ASSERT_TRUE(cross_ctx.saw_z1);
          ASSERT_FALSE(cross_ctx.saw_z2);
          ast_free_unattached(isect);
        }
      }
    }
  }
}

TEST_F(GuardBoundsTest, PossibleTypesRefutationIndeterminate)
{
  // Refutation returning GUARD_REL_INDETERMINATE (via pairwise, provided-trait,
  // whole-branch, or invariant type-argument checks on expansive cycles)
  // propagates INDETERMINATE in both property and single-concrete modes, while
  // definite conflicts still return GUARD_SINGLE_NONE.
  const char* src =
    "class C1\n"
    "class C2\n"
    "primitive P1\n"
    "class W[X]\n"
    "class Box[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "interface GrowI1[X]\n"
    "  fun f(): GrowI1[W[X]]\n"
    "interface GrowI2[X]\n"
    "  fun f(): GrowI2[W[X]]\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "trait val GenTr[X: Any val]\n"
    "class ProvGrow is GenTr[GrowI1[P1] val]\n"
    "trait val Has1[X: Any val]\n"
    "trait val Has2[X: Any val]\n"
    "class Pair[X: Any val, Y: Any val] is (Has1[X] & Has2[Y])\n"
    "class C\n"
    "  fun f[APair: (GrowBare[P1] val & LoopI val), BC1: C1 val,\n"
    "    BG: GrowBare[P1] val, ZC1: C1 val, ZG: GrowBare[P1] val,\n"
    "    PX: Any val, PY: Any val, PZ: Any val](\n"
    "    g: GrowBare[P1] val, l: LoopI val, c1: C1 val, c2: C2 val,\n"
    "    tg: (GrowBare[P1] val, U8), tl: (LoopI val, U8),\n"
    "    bg: Box[GrowI1[P1] val] val, bl: Box[GrowI2[P1] val] val,\n"
    "    a_pair: APair, bc1: BC1, bg_tp: BG, zc1: ZC1, zg: ZG,\n"
    "    pg: ProvGrow val, gt2: GenTr[GrowI2[P1] val],\n"
    "    pxy: Pair[PX, PY] val, pzz: Pair[PZ, PZ] val,\n"
    "    h1g: Has1[GrowBare[P1] val], h2g: Has2[LoopI val]) => None\n";
  DO(test_compile(src, "expr"));

  ast_t* g = param_type("f", 0);
  ast_t* l = param_type("f", 1);
  ast_t* c1 = param_type("f", 2);
  ast_t* c2 = param_type("f", 3);
  ast_t* tg = param_type("f", 4);
  ast_t* tl = param_type("f", 5);
  ast_t* bg = param_type("f", 6);
  ast_t* bl = param_type("f", 7);
  ast_t* a_pair = param_type("f", 8);
  ast_t* bc1 = param_type("f", 9);
  ast_t* bg_tp = param_type("f", 10);
  ast_t* zc1 = param_type("f", 11);
  ast_t* zg = param_type("f", 12);
  ast_t* pg = param_type("f", 13);
  ast_t* gt2 = param_type("f", 14);
  ast_t* pxy = param_type("f", 15);
  ast_t* pzz = param_type("f", 16);
  ast_t* h1g = param_type("f", 17);
  ast_t* h2g = param_type("f", 18);

  ast_t* pair = ast_from(c1, TK_ISECTTYPE);
  ast_append(pair, ast_dup(g));
  ast_append(pair, ast_dup(l));

  // Pairwise refutation returns INDETERMINATE on `(GrowBare[P1] & LoopI)`.
  precedence_check_ctx_t ctx = {NULL, NULL, NULL, ast_data(g), NULL, 0};
  guard_possible_check_t chk = {check_precedence, count_failed,
    always_irrelevant, &ctx};
  ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
    guard_check_possible_types(&chk, pair, &opt));
  ASSERT_EQ((size_t)0, ctx.failed_calls);

  // Direct single-concrete query on an indeterminate branch returns
  // GUARD_SINGLE_INDETERMINATE.
  ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
    guard_find_single_concrete_type(pair, NULL, &opt));

  // `(C1 val | (GrowBare[P1] & LoopI))` has a definite C1 branch plus an
  // indeterminate conflicting GrowBare branch -> INDETERMINATE.
  ast_t* u_single = ast_from(c1, TK_UNIONTYPE);
  ast_append(u_single, ast_dup(c1));
  ast_append(u_single, ast_dup(pair));
  ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
    guard_find_single_concrete_type(u_single, NULL, &opt));
  ast_free_unattached(u_single);

  // Two definite branches with distinct concrete types (`BC1`/`ZC1` and
  // `BG`/`ZG`) return GUARD_SINGLE_NONE even when an earlier indeterminate
  // branch (`APair`) shares a concrete type with one of them.
  for(int mode = 0; mode < 2; mode++)
  {
    ast_t* u_upgrade = ast_from(c1, TK_UNIONTYPE);
    ast_append(u_upgrade, ast_dup(a_pair));
    ast_append(u_upgrade, ast_dup((mode == 0) ? bg_tp : bc1));
    ast_append(u_upgrade, ast_dup((mode == 0) ? zc1 : zg));
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u_upgrade, NULL, &opt));
    ast_free_unattached(u_upgrade);
  }

  // Non-concrete indeterminate leaf (`(GrowBare[P1] val, U8) &
  // (LoopI val, U8)`) alone returns INDETERMINATE; alongside two distinct
  // definite concrete branches, definite conflict still returns NONE.
  ast_t* abs_pair = ast_from(c1, TK_ISECTTYPE);
  ast_append(abs_pair, ast_dup(tg));
  ast_append(abs_pair, ast_dup(tl));
  ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
    guard_find_single_concrete_type(abs_pair, NULL, &opt));

  ast_t* this_abs = ast_from(c1, TK_ARROW);
  ast_append(this_abs, ast_from(c1, TK_THISTYPE));
  ast_append(this_abs, abs_pair);
  ast_t* val_c1 = ast_from(c1, TK_ARROW);
  ast_append(val_c1, ast_from(c1, TK_VAL));
  ast_append(val_c1, ast_dup(c1));
  ast_t* val_c2 = ast_from(c1, TK_ARROW);
  ast_append(val_c2, ast_from(c1, TK_VAL));
  ast_append(val_c2, ast_dup(c2));

  ast_t* u_abs_conflict = ast_from(c1, TK_UNIONTYPE);
  ast_append(u_abs_conflict, this_abs);
  ast_append(u_abs_conflict, val_c1);
  ast_append(u_abs_conflict, val_c2);
  ASSERT_EQ(GUARD_SINGLE_NONE,
    guard_find_single_concrete_type(u_abs_conflict, NULL, &opt));
  ast_free_unattached(u_abs_conflict);

  // Invariant type-argument equivalence returning INDETERMINATE on
  // `Box[GrowI1[P1] val] | Box[GrowI2[P1] val]`.
  ast_t* u_box = ast_from(c1, TK_UNIONTYPE);
  ast_append(u_box, ast_dup(bg));
  ast_append(u_box, ast_dup(bl));
  ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
    guard_find_single_concrete_type(u_box, NULL, &opt));
  ast_free_unattached(u_box);

  // Provided-trait type-argument check returning INDETERMINATE on
  // `(ProvGrow val & GenTr[GrowI2[P1] val])` (in both property and
  // single-concrete modes).
  ast_t* prov_pair = ast_from(c1, TK_ISECTTYPE);
  ast_append(prov_pair, ast_dup(pg));
  ast_append(prov_pair, ast_dup(gt2));
  precedence_check_ctx_t prov_ctx = {NULL, NULL, NULL, ast_data(pg), NULL, 0};
  guard_possible_check_t prov_chk = {check_precedence, count_failed,
    always_irrelevant, &prov_ctx};
  ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
    guard_check_possible_types(&prov_chk, prov_pair, &opt));
  ASSERT_EQ((size_t)0, prov_ctx.failed_calls);
  ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
    guard_find_single_concrete_type(prov_pair, NULL, &opt));
  ast_free_unattached(prov_pair);

  // Whole-branch refutation returning INDETERMINATE when every pair is
  // satisfiable on its own: `(Pair[PX, PY] & Pair[PZ, PZ] &
  // Has1[GrowBare[P1] val] & Has2[LoopI val])` constrains `PZ` to
  // `(GrowBare[P1] val & LoopI val)` only when all four members combine.
  ast_t* all_indet = ast_from(c1, TK_ISECTTYPE);
  ast_append(all_indet, ast_dup(pxy));
  ast_append(all_indet, ast_dup(pzz));
  ast_append(all_indet, ast_dup(h1g));
  ast_append(all_indet, ast_dup(h2g));
  precedence_check_ctx_t all_ctx = {NULL, NULL, NULL, ast_data(pxy), NULL, 0};
  guard_possible_check_t all_chk = {check_precedence, count_failed,
    always_irrelevant, &all_ctx};
  ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
    guard_check_possible_types(&all_chk, all_indet, &opt));
  ASSERT_EQ((size_t)0, all_ctx.failed_calls);
  ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
    guard_find_single_concrete_type(all_indet, NULL, &opt));
  ast_free_unattached(all_indet);

  ast_free_unattached(pair);
}

TEST_F(GuardBoundsTest, PossibleTypesCyclicRegressionGuards)
{
  auto set_tp_constraint = [](ast_t* tp_ref, ast_t* constraint)
  {
    ast_t* old = ast_childidx((ast_t*)ast_data(tp_ref), 1);
    ast_replace(&old, constraint);
  };

  // 1) Cyclic type-parameter constraints sharing a node across branching union
  // arms must still hit the branch cutoff instead of walking 2^12 paths.
  {
    const int depth = 12;
    std::string src =
      "trait val I\n"
      "trait val J\n"
      "trait val K\n"
      "class val Target\n"
      "class C\n  fun f[";
    std::string params = "i: I, j: J, k: K";

    for(int k = 0; k < depth; k++)
    {
      std::string ks = std::to_string(k);
      src += "A" + ks + ", B" + ks + ", C" + ks + ", D" + ks + ", ";
      params += ", a" + ks + ": A" + ks + ", b" + ks + ": B" + ks +
        ", c" + ks + ": C" + ks + ", d" + ks + ": D" + ks;
    }

    src += "A" + std::to_string(depth) + ": Target, D" +
      std::to_string(depth) + ": Target](" + params +
      ", alast: A" + std::to_string(depth) +
      ", dlast: D" + std::to_string(depth) + ") => None\n";
    DO(test_compile(src.c_str(), "expr"));

    ast_t* ti = param_type("f", 0);
    ast_t* tj = param_type("f", 1);
    ast_t* tk = param_type("f", 2);
    size_t last_base = 3 + (size_t)depth * 4;

    for(int k = 0; k < depth; k++)
    {
      size_t base = 3 + (size_t)k * 4;
      ast_t* ak = param_type("f", base);
      ast_t* bk = param_type("f", base + 1);
      ast_t* ck = param_type("f", base + 2);
      ast_t* dk = param_type("f", base + 3);
      ast_t* an = (k + 1 < depth) ? param_type("f", base + 4) :
        param_type("f", last_base);
      ast_t* dn = (k + 1 < depth) ? param_type("f", base + 7) :
        param_type("f", last_base + 1);

      ast_t* next_u = ast_from(ak, TK_UNIONTYPE);
      ast_append(next_u, ast_dup(an));
      ast_append(next_u, ast_dup(dn));
      ast_t* a_con = ast_from(ak, TK_ISECTTYPE);
      ast_append(a_con, ast_dup(bk));
      ast_append(a_con, ast_dup(dk));
      ast_append(a_con, next_u);
      set_tp_constraint(ak, a_con);

      ast_t* b_con = ast_from(ak, TK_ISECTTYPE);
      ast_append(b_con, ast_dup(ck));
      ast_append(b_con, ast_dup(ti));
      set_tp_constraint(bk, b_con);

      ast_t* c_con = ast_from(ak, TK_ISECTTYPE);
      ast_append(c_con, ast_dup(ak));
      ast_append(c_con, ast_dup(tj));
      set_tp_constraint(ck, c_con);

      ast_t* d_con = ast_from(ak, TK_ISECTTYPE);
      ast_append(d_con, ast_dup(ck));
      ast_append(d_con, ast_dup(tk));
      set_tp_constraint(dk, d_con);
    }

    ast_t* u0 = ast_from(ti, TK_UNIONTYPE);
    ast_append(u0, ast_dup(param_type("f", 3)));
    ast_append(u0, ast_dup(param_type("f", 6)));
    ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
      guard_find_single_concrete_type(u0, NULL, &opt));
    ast_free_unattached(u0);
    TearDown();
    SetUp();
  }

  // 2) Distinct type aliases with identical bodies must break ties identically
  // in both `&` orders, picking `Alias1` first -> GUARD_PROPERTY_HOLDS.
  {
    std::string src =
      "class val C1\n"
      "class val C2\n"
      "type Alias1[P, Q] is (P | Q)\n"
      "type Alias2[P, Q] is (P | Q)\n";
    std::string params =
      "c1: C1 val, d: D, t1: T1, a1: Alias1[T1, T2], a2: Alias2[T1, T2]";

    for(int i = 0; i < 16; i++)
    {
      std::string ki = (i < 10 ? "K0" : "K") + std::to_string(i);
      src += "interface val " + ki + "\n";
      params += ", k" + std::to_string(i) + ": " + ki;
    }

    src += "class C\n  fun f[D, T1, T2: C2 val](" + params + ") => None\n";
    DO(test_compile(src.c_str(), "expr"));

    ast_t* c1 = param_type("f", 0);
    ast_t* d = param_type("f", 1);
    ast_t* t1 = param_type("f", 2);
    ast_t* a1 = param_type("f", 3);
    ast_t* a2 = param_type("f", 4);

    ast_t* t1_con = ast_from(c1, TK_ISECTTYPE);
    ast_append(t1_con, ast_dup(a1));
    ast_append(t1_con, ast_dup(d));
    set_tp_constraint(t1, t1_con);

    struct { void* k14; void* k15; } last_ctx = {
      ast_data(param_type("f", 19)), ast_data(param_type("f", 20))
    };

    auto check_last_holds = [](const guard_possible_type_t* type, void* arg,
      pass_opt_t* opt) -> guard_property_t
    {
      (void)opt;
      auto* ctx = (decltype(&last_ctx))arg;
      void* def = (ast_id(type->type) == TK_NOMINAL) ?
        ast_data(type->type) : NULL;
      return ((def == ctx->k14) || (def == ctx->k15)) ?
        GUARD_PROPERTY_HOLDS : GUARD_PROPERTY_UNKNOWN;
    };

    guard_possible_check_t chk = {check_last_holds, noop_failed,
      always_irrelevant, &last_ctx};

    for(int order = 0; order < 2; order++)
    {
      SCOPED_TRACE(order);
      ast_t* isect = ast_from(c1, TK_ISECTTYPE);
      ast_append(isect, ast_dup(c1));
      ast_append(isect, ast_dup((order == 0) ? a1 : a2));
      ast_append(isect, ast_dup((order == 0) ? a2 : a1));

      for(int i = 0; i < 8; i++)
      {
        ast_t* u = ast_from(c1, TK_UNIONTYPE);
        ast_append(u, ast_dup(param_type("f", (size_t)(5 + 2 * i))));
        ast_append(u, ast_dup(param_type("f", (size_t)(5 + 2 * i + 1))));
        ast_append(isect, u);
      }

      ASSERT_EQ(GUARD_PROPERTY_HOLDS,
        guard_check_possible_types(&chk, isect, &opt));
      ast_free_unattached(isect);
    }

    TearDown();
    SetUp();
  }

  // 3) Independent closed cyclic union subtrees under a common root must not
  // steal branch budget from each other across siblings.
  {
    std::string src =
      "class val Target\n"
      "class C\n  fun f[Root";
    std::string params = "tgt: Target, root: Root";

    for(int k = 0; k < 3; k++)
    {
      std::string ks = std::to_string(k);
      src += ", L" + ks + "D0";
      params += ", l" + ks + "d0: L" + ks + "D0";

      for(int d = 1; d <= 8; d++)
      {
        std::string ds = std::to_string(d);
        src += ", L" + ks + "D" + ds + ", R" + ks + "D" + ds;
        params += ", l" + ks + "d" + ds + ": L" + ks + "D" + ds +
          ", r" + ks + "d" + ds + ": R" + ks + "D" + ds;
      }
    }

    src += "](" + params + ") => None\n";
    DO(test_compile(src.c_str(), "expr"));

    ast_t* tgt = param_type("f", 0);
    ast_t* outer_root = param_type("f", 1);
    ast_t* roots[3];

    for(int k = 0; k < 3; k++)
    {
      size_t base = 2 + (size_t)k * 17;
      roots[k] = param_type("f", base);

      ast_t* l0_con = ast_from(tgt, TK_UNIONTYPE);
      ast_append(l0_con, ast_dup(param_type("f", base + 1)));
      ast_append(l0_con, ast_dup(param_type("f", base + 2)));
      set_tp_constraint(roots[k], l0_con);

      for(int d = 1; d < 8; d++)
      {
        ast_t* ld = param_type("f", base + (size_t)(2 * d - 1));
        ast_t* rd = param_type("f", base + (size_t)(2 * d));
        ast_t* ln = param_type("f", base + (size_t)(2 * d + 1));
        ast_t* rn = param_type("f", base + (size_t)(2 * d + 2));

        ast_t* c_l = ast_from(tgt, TK_UNIONTYPE);
        ast_append(c_l, ast_dup(ln));
        ast_append(c_l, ast_dup(rn));
        set_tp_constraint(ld, c_l);

        ast_t* c_r = ast_from(tgt, TK_UNIONTYPE);
        ast_append(c_r, ast_dup(ln));
        ast_append(c_r, ast_dup(rn));
        set_tp_constraint(rd, c_r);
      }

      ast_t* l8 = param_type("f", base + 15);
      ast_t* r8 = param_type("f", base + 16);

      ast_t* cyc_l = ast_from(tgt, TK_ISECTTYPE);
      ast_append(cyc_l, ast_dup(roots[k]));
      ast_append(cyc_l, ast_dup(tgt));
      ast_t* c_l8 = ast_from(tgt, TK_UNIONTYPE);
      ast_append(c_l8, cyc_l);
      ast_append(c_l8, ast_dup(tgt));
      set_tp_constraint(l8, c_l8);

      ast_t* cyc_r = ast_from(tgt, TK_ISECTTYPE);
      ast_append(cyc_r, ast_dup(roots[k]));
      ast_append(cyc_r, ast_dup(tgt));
      ast_t* c_r8 = ast_from(tgt, TK_UNIONTYPE);
      ast_append(c_r8, cyc_r);
      ast_append(c_r8, ast_dup(tgt));
      set_tp_constraint(r8, c_r8);
    }

    ast_t* flat = ast_from(tgt, TK_UNIONTYPE);
    ast_append(flat, ast_dup(roots[0]));
    ast_append(flat, ast_dup(roots[1]));
    ast_append(flat, ast_dup(roots[2]));
    set_tp_constraint(outer_root, flat);

    auto check_tgt_holds = [](const guard_possible_type_t* type, void* arg,
      pass_opt_t* opt) -> guard_property_t
    {
      (void)opt;
      return ((ast_id(type->type) == TK_NOMINAL) &&
        (ast_data(type->type) == arg)) ?
        GUARD_PROPERTY_HOLDS : GUARD_PROPERTY_UNKNOWN;
    };

    guard_possible_check_t chk = {check_tgt_holds, noop_failed,
      always_irrelevant, ast_data(tgt)};
    ASSERT_EQ(GUARD_PROPERTY_HOLDS,
      guard_check_possible_types(&chk, outer_root, &opt));
    TearDown();
    SetUp();
  }

  // 4) A depth-11 cyclic binary union `Z0` (2^11 = 2048 > 1024 leaves) under
  // an acyclic depth-20 DAG `D0..D19` beside a cyclic sibling `AWarmup` must
  // hit cutoff cleanly without fanning out 2^20 times, including when `UNKNOWN`
  // combines with `INDETERMINATE`.
  {
    const int dag_depth = 20;
    std::string src =
      "class val Target\n"
      "interface val Unk\n"
      "class C\n  fun f[Top, AWarmup";
    std::string params = "tgt: Target, unk: Unk, top: Top, warm: AWarmup";

    for(int d = 0; d < dag_depth; d++)
    {
      std::string ds = std::to_string(d);
      src += ", D" + ds;
      params += ", d" + ds + ": D" + ds;

      if(d > 0)
      {
        src += ", E" + ds;
        params += ", e" + ds + ": E" + ds;
      }
    }

    src += ", Z0";
    params += ", z0: Z0";

    for(int d = 1; d <= 11; d++)
    {
      std::string ds = std::to_string(d);
      src += ", ZL" + ds + ", ZR" + ds;
      params += ", zl" + ds + ": ZL" + ds + ", zr" + ds + ": ZR" + ds;
    }

    src += "](" + params + ") => None\n";
    DO(test_compile(src.c_str(), "expr"));

    ast_t* tgt = param_type("f", 0);
    ast_t* unk = param_type("f", 1);
    ast_t* top = param_type("f", 2);
    ast_t* warm = param_type("f", 3);
    size_t dag_base = 4;
    size_t z_base = dag_base + 1 + (size_t)(dag_depth - 1) * 2;
    ast_t* z0 = param_type("f", z_base);

    // `AWarmup: ((Top & Target) | Target)` cycles back to `Top` and sorts
    // before `D0`.
    ast_t* w_cyc = ast_from(tgt, TK_ISECTTYPE);
    ast_append(w_cyc, ast_dup(top));
    ast_append(w_cyc, ast_dup(tgt));
    ast_t* w_con = ast_from(tgt, TK_UNIONTYPE);
    ast_append(w_con, w_cyc);
    ast_append(w_con, ast_dup(tgt));
    set_tp_constraint(warm, w_con);

    // `Top: (AWarmup | D0)`.
    ast_t* top_con = ast_from(tgt, TK_UNIONTYPE);
    ast_append(top_con, ast_dup(warm));
    ast_append(top_con, ast_dup(param_type("f", dag_base)));
    set_tp_constraint(top, top_con);

    // Acyclic binary DAG `D0 -> (D1 | E1) -> ... -> (Z0 | Target)` (depth 20).
    for(int d = 0; d < dag_depth; d++)
    {
      ast_t* lhs = (d + 1 < dag_depth) ?
        param_type("f", dag_base + 1 + (size_t)d * 2) : z0;
      ast_t* rhs = (d + 1 < dag_depth) ?
        param_type("f", dag_base + 2 + (size_t)d * 2) : tgt;

      ast_t* cur_d = (d == 0) ? param_type("f", dag_base) :
        param_type("f", dag_base + 1 + (size_t)(d - 1) * 2);
      ast_t* d_con = ast_from(tgt, TK_UNIONTYPE);
      ast_append(d_con, ast_dup(lhs));
      ast_append(d_con, ast_dup(rhs));
      set_tp_constraint(cur_d, d_con);

      if(d > 0)
      {
        ast_t* cur_e = param_type("f", dag_base + 2 + (size_t)(d - 1) * 2);
        ast_t* e_con = ast_from(tgt, TK_UNIONTYPE);
        ast_append(e_con, ast_dup(lhs));
        ast_append(e_con, ast_dup(rhs));
        set_tp_constraint(cur_e, e_con);
      }
    }

    // Closed cyclic depth-11 binary union `Z0` (2^11 = 2048 > 1024 -> cutoff).
    ast_t* z0_con = ast_from(tgt, TK_UNIONTYPE);
    ast_append(z0_con, ast_dup(param_type("f", z_base + 1)));
    ast_append(z0_con, ast_dup(param_type("f", z_base + 2)));
    set_tp_constraint(z0, z0_con);

    for(int d = 1; d < 11; d++)
    {
      ast_t* zl = param_type("f", z_base + (size_t)(2 * d - 1));
      ast_t* zr = param_type("f", z_base + (size_t)(2 * d));
      ast_t* ln = param_type("f", z_base + (size_t)(2 * d + 1));
      ast_t* rn = param_type("f", z_base + (size_t)(2 * d + 2));

      ast_t* c_l = ast_from(tgt, TK_UNIONTYPE);
      ast_append(c_l, ast_dup(ln));
      ast_append(c_l, ast_dup(rn));
      set_tp_constraint(zl, c_l);

      ast_t* c_r = ast_from(tgt, TK_UNIONTYPE);
      ast_append(c_r, ast_dup(ln));
      ast_append(c_r, ast_dup(rn));
      set_tp_constraint(zr, c_r);
    }

    ast_t* zl11 = param_type("f", z_base + 21);
    ast_t* zr11 = param_type("f", z_base + 22);
    ast_t* zc_l = ast_from(tgt, TK_ISECTTYPE);
    ast_append(zc_l, ast_dup(z0));
    ast_append(zc_l, ast_dup(tgt));
    ast_t* c_zl11 = ast_from(tgt, TK_UNIONTYPE);
    ast_append(c_zl11, zc_l);
    ast_append(c_zl11, ast_dup(tgt));
    set_tp_constraint(zl11, c_zl11);

    ast_t* zc_r = ast_from(tgt, TK_ISECTTYPE);
    ast_append(zc_r, ast_dup(z0));
    ast_append(zc_r, ast_dup(tgt));
    ast_t* c_zr11 = ast_from(tgt, TK_UNIONTYPE);
    ast_append(c_zr11, zc_r);
    ast_append(c_zr11, ast_dup(tgt));
    set_tp_constraint(zr11, c_zr11);

    auto check_tgt_holds = [](const guard_possible_type_t* type, void* arg,
      pass_opt_t* opt) -> guard_property_t
    {
      (void)opt;
      return ((ast_id(type->type) == TK_NOMINAL) &&
        (ast_data(type->type) == arg)) ?
        GUARD_PROPERTY_HOLDS : GUARD_PROPERTY_UNKNOWN;
    };

    guard_possible_check_t chk = {check_tgt_holds, noop_failed,
      always_irrelevant, ast_data(tgt)};
    ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
      guard_check_possible_types(&chk, top, &opt));

    // When `D19`/`E19` pair `Z0` with `Unk`, `GUARD_PROPERTY_UNKNOWN` combines
    // with `INDETERMINATE` as `UNKNOWN` without fanning out across the DAG.
    ast_t* d19 = param_type("f", dag_base + 1 + (size_t)(dag_depth - 2) * 2);
    ast_t* e19 = param_type("f", dag_base + 2 + (size_t)(dag_depth - 2) * 2);
    ast_t* d19_u = ast_from(tgt, TK_UNIONTYPE);
    ast_append(d19_u, ast_dup(z0));
    ast_append(d19_u, ast_dup(unk));
    set_tp_constraint(d19, d19_u);
    ast_t* e19_u = ast_from(tgt, TK_UNIONTYPE);
    ast_append(e19_u, ast_dup(z0));
    ast_append(e19_u, ast_dup(unk));
    set_tp_constraint(e19, e19_u);
    ASSERT_EQ(GUARD_PROPERTY_UNKNOWN,
      guard_check_possible_types(&chk, top, &opt));
    TearDown();
    SetUp();
  }

  // 5) Sibling budget isolation and `FAILS > UNKNOWN > INDETERMINATE > HOLDS`:
  // (a) An earlier open cyclic sibling (`AWarmup` under `ATop`) must not steal
  // budget from an independent closed depth-10 cyclic sibling (`ZClosed`,
  // 2^10 = 1024 leaves -> HOLDS in both arm orders).
  // (b) When cyclic arms (`BL1`/`BR1`, depth 11 -> INDETERMINATE) exceed the
  // budget beside a non-cyclic failing sibling (`ZZFail`), `ZZFail` must still
  // run and return `GUARD_PROPERTY_FAILS`.
  {
    std::string src =
      "class val Target\n"
      "interface val Unk\n"
      "interface val Bad\n"
      "class C\n  fun f[ATop, AWarmup, AWL, AWR, ZClosed, ZBig, ZZFail";
    std::string params =
      "tgt: Target, unk: Unk, bad: Bad, atop: ATop, warm: AWarmup, awl: AWL,"
      " awr: AWR, zclosed: ZClosed, zbig: ZBig, zzfail: ZZFail";

    for(int d = 1; d <= 10; d++)
    {
      std::string ds = std::to_string(d);
      src += ", CL" + ds + ", CR" + ds;
      params += ", cl" + ds + ": CL" + ds + ", cr" + ds + ": CR" + ds;
    }

    for(int d = 1; d <= 11; d++)
    {
      std::string ds = std::to_string(d);
      src += ", BL" + ds + ", BR" + ds;
      params += ", bl" + ds + ": BL" + ds + ", br" + ds + ": BR" + ds;
    }

    src += "](" + params + ") => None\n";
    DO(test_compile(src.c_str(), "expr"));

    ast_t* tgt = param_type("f", 0);
    ast_t* unk = param_type("f", 1);
    ast_t* bad = param_type("f", 2);
    ast_t* atop = param_type("f", 3);
    ast_t* warm = param_type("f", 4);
    ast_t* awl = param_type("f", 5);
    ast_t* awr = param_type("f", 6);
    ast_t* zclosed = param_type("f", 7);
    ast_t* zbig = param_type("f", 8);
    ast_t* zzfail = param_type("f", 9);
    size_t c_base = 10;
    size_t b_base = c_base + 20;

    // `AWarmup: (AWL | AWR)`, each `((ATop & Target) | Target)` cycles to ATop.
    for(ast_t* w_arm : {awl, awr})
    {
      ast_t* cyc = ast_from(tgt, TK_ISECTTYPE);
      ast_append(cyc, ast_dup(atop));
      ast_append(cyc, ast_dup(tgt));
      ast_t* con = ast_from(tgt, TK_UNIONTYPE);
      ast_append(con, cyc);
      ast_append(con, ast_dup(tgt));
      set_tp_constraint(w_arm, con);
    }

    ast_t* w_con = ast_from(tgt, TK_UNIONTYPE);
    ast_append(w_con, ast_dup(awl));
    ast_append(w_con, ast_dup(awr));
    set_tp_constraint(warm, w_con);

    // Closed depth-10 cyclic binary union `ZClosed` (2^10 = 1024 <= 1024).
    ast_t* zc_con = ast_from(tgt, TK_UNIONTYPE);
    ast_append(zc_con, ast_dup(param_type("f", c_base)));
    ast_append(zc_con, ast_dup(param_type("f", c_base + 1)));
    set_tp_constraint(zclosed, zc_con);

    for(int d = 1; d < 10; d++)
    {
      ast_t* cl = param_type("f", c_base + (size_t)(2 * (d - 1)));
      ast_t* cr = param_type("f", c_base + (size_t)(2 * (d - 1) + 1));
      ast_t* ln = param_type("f", c_base + (size_t)(2 * d));
      ast_t* rn = param_type("f", c_base + (size_t)(2 * d + 1));
      ast_t* c_l = ast_from(tgt, TK_UNIONTYPE);
      ast_append(c_l, ast_dup(ln));
      ast_append(c_l, ast_dup(rn));
      set_tp_constraint(cl, c_l);
      ast_t* c_r = ast_from(tgt, TK_UNIONTYPE);
      ast_append(c_r, ast_dup(ln));
      ast_append(c_r, ast_dup(rn));
      set_tp_constraint(cr, c_r);
    }

    for(int s = 0; s < 2; s++)
    {
      ast_t* leaf = param_type("f", c_base + (size_t)(18 + s));
      ast_t* cyc = ast_from(tgt, TK_ISECTTYPE);
      ast_append(cyc, ast_dup(zclosed));
      ast_append(cyc, ast_dup(tgt));
      ast_t* con = ast_from(tgt, TK_UNIONTYPE);
      ast_append(con, cyc);
      ast_append(con, ast_dup(tgt));
      set_tp_constraint(leaf, con);
    }

    struct { void* tgt; void* bad; } p_ctx = {ast_data(tgt), ast_data(bad)};

    auto check_cb = [](const guard_possible_type_t* type, void* arg,
      pass_opt_t* opt) -> guard_property_t
    {
      (void)opt;
      auto* ctx = (decltype(&p_ctx))arg;
      void* def = (ast_id(type->type) == TK_NOMINAL) ?
        ast_data(type->type) : NULL;

      if(def == ctx->tgt)
        return GUARD_PROPERTY_HOLDS;

      if(def == ctx->bad)
        return GUARD_PROPERTY_FAILS;

      return GUARD_PROPERTY_UNKNOWN;
    };

    guard_possible_check_t chk = {check_cb, noop_failed, always_irrelevant,
      &p_ctx};

    for(int order = 0; order < 2; order++)
    {
      ast_t* atop_con = ast_from(tgt, TK_UNIONTYPE);
      ast_append(atop_con, ast_dup((order == 0) ? warm : zclosed));
      ast_append(atop_con, ast_dup((order == 0) ? zclosed : warm));
      set_tp_constraint(atop, atop_con);
      ASSERT_EQ(GUARD_PROPERTY_HOLDS,
        guard_check_possible_types(&chk, atop, &opt));
    }

    // `ZZFail: (Bad | Target)` beside depth-11 cyclic `BL1`/`BR1` under `ZBig`:
    // cutoff on `BL1`/`BR1` must not hide `ZZFail` -> GUARD_PROPERTY_FAILS.
    ast_t* zf_con = ast_from(tgt, TK_UNIONTYPE);
    ast_append(zf_con, ast_dup(bad));
    ast_append(zf_con, ast_dup(tgt));
    set_tp_constraint(zzfail, zf_con);

    ast_t* zb_con = ast_from(tgt, TK_UNIONTYPE);
    ast_append(zb_con, ast_dup(param_type("f", b_base)));
    ast_append(zb_con, ast_dup(param_type("f", b_base + 1)));
    ast_append(zb_con, ast_dup(zzfail));
    set_tp_constraint(zbig, zb_con);

    for(int d = 1; d < 11; d++)
    {
      ast_t* bl = param_type("f", b_base + (size_t)(2 * (d - 1)));
      ast_t* br = param_type("f", b_base + (size_t)(2 * (d - 1) + 1));
      ast_t* ln = param_type("f", b_base + (size_t)(2 * d));
      ast_t* rn = param_type("f", b_base + (size_t)(2 * d + 1));
      ast_t* c_l = ast_from(tgt, TK_UNIONTYPE);
      ast_append(c_l, ast_dup(ln));
      ast_append(c_l, ast_dup(rn));
      set_tp_constraint(bl, c_l);
      ast_t* c_r = ast_from(tgt, TK_UNIONTYPE);
      ast_append(c_r, ast_dup(ln));
      ast_append(c_r, ast_dup(rn));
      set_tp_constraint(br, c_r);
    }

    for(int s = 0; s < 2; s++)
    {
      ast_t* leaf = param_type("f", b_base + (size_t)(20 + s));
      ast_t* cyc = ast_from(tgt, TK_ISECTTYPE);
      ast_append(cyc, ast_dup(zbig));
      ast_append(cyc, ast_dup(tgt));
      ast_t* con = ast_from(tgt, TK_UNIONTYPE);
      ast_append(con, cyc);
      ast_append(con, ast_dup(tgt));
      set_tp_constraint(leaf, con);
    }

    ASSERT_EQ(GUARD_PROPERTY_FAILS,
      guard_check_possible_types(&chk, zbig, &opt));

    // Also place a non-budgeted leaf directly inside the cutoff union at depth
    // 10 (`budget == 1 < div_arms == 2`, where `skip_budgeted` triggers):
    // `Bad` must yield FAILS and `Unk` must yield UNKNOWN despite the cutoff.
    ast_t* bl10 = param_type("f", b_base + 18);
    ast_t* bl11 = param_type("f", b_base + 20);
    ast_t* br11 = param_type("f", b_base + 21);
    ast_t* zb_only = ast_from(tgt, TK_UNIONTYPE);
    ast_append(zb_only, ast_dup(param_type("f", b_base)));
    ast_append(zb_only, ast_dup(param_type("f", b_base + 1)));
    set_tp_constraint(zbig, zb_only);

    for(int mode = 0; mode < 2; mode++)
    {
      ast_t* cut_con = ast_from(tgt, TK_UNIONTYPE);
      ast_append(cut_con, ast_dup(bl11));
      ast_append(cut_con, ast_dup(br11));
      ast_append(cut_con, ast_dup((mode == 0) ? bad : unk));
      set_tp_constraint(bl10, cut_con);
      ASSERT_EQ((mode == 0) ? GUARD_PROPERTY_FAILS : GUARD_PROPERTY_UNKNOWN,
        guard_check_possible_types(&chk, zbig, &opt));
    }

    TearDown();
    SetUp();
  }

  // 6) Acyclic growing parameterized type aliases (`D_k[V, X]` at depth 11,
  // giving `2^12 = 4096 > 1024` leaves, both plain and viewpoint-wrapped
  // `V->D11`) must terminate at the branch cutoff instead of blowing up.
  {
    int depth = 11;
    std::string src =
      "class val C1\n"
      "class val Box[X]\n"
      "class val Wrap[X]\n"
      "type D0[V, X] is (Box[X] | Wrap[X])\n";

    for(int k = 1; k <= depth; k++)
    {
      std::string ks = std::to_string(k);
      std::string prev = std::to_string(k - 1);
      src += "type D" + ks + "[V, X] is (D" + prev + "[V, Box[X]] | D" + prev +
        "[V, Wrap[X]])\n";
    }

    src += "class C\n  fun f[V: C1 #read](d: D" + std::to_string(depth) +
      "[V, U8], v: V, c: C1 val) => None\n";
    DO(test_compile(src.c_str(), "flatten"));
    ast_t* d = param_type("f", 0);
    ast_t* v = param_type("f", 1);
    ast_t* c1 = param_type("f", 2);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(d));
    ast_t* arrow_d = ast_from(d, TK_ARROW);
    ast_append(arrow_d, ast_dup(v));
    ast_append(arrow_d, ast_dup(d));

    auto check_c1_holds = [](const guard_possible_type_t* type, void* arg,
      pass_opt_t* opt) -> guard_property_t
    {
      (void)opt;
      return ((ast_id(type->type) == TK_NOMINAL) &&
        (ast_data(type->type) == arg)) ?
        GUARD_PROPERTY_HOLDS : GUARD_PROPERTY_UNKNOWN;
    };

    guard_possible_check_t chk = {check_c1_holds, noop_failed,
      always_irrelevant, ast_data(c1)};

    for(ast_t* target : {d, arrow_d})
    {
      ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
        guard_check_possible_types(&chk, target, &opt));
      ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
        guard_find_single_concrete_type(target, NULL, &opt));
    }

    ast_free_unattached(arrow_d);
    TearDown();
    SetUp();
  }
}

TEST_F(GuardBoundsTest, PossibleTypesMultiPackageAndEdgeBranches)
{
  // 1) Multi-package canonicalization: identically named classes `Dup` in two
  // distinct imported packages must not be deduplicated in a union (including
  // alongside an unsatisfiable arm `X`).
  {
    add_module("pkg1", "class val Dup\n");
    add_module("pkg2", "class val Dup\n");
    const char* src =
      "use p1 = \"pkg1\"\n"
      "use p2 = \"pkg2\"\n"
      "class C1\n"
      "class C2\n"
      "class C\n"
      "  fun f[X: (C1 val & C2 val)](x: X, a: p1.Dup, b: p2.Dup) => None\n";
    DO(test_compile(src, "expr"));
    ast_t* x = param_type("f", 0);
    ast_t* a = param_type("f", 1);
    ast_t* b = param_type("f", 2);
    ASSERT_NE(ast_data(a), ast_data(b));

    for(int order = 0; order < 2; order++)
    {
      ast_t* u = ast_from(a, TK_UNIONTYPE);
      ast_append(u, ast_dup(x));
      ast_append(u, ast_dup((order == 0) ? a : b));
      ast_append(u, ast_dup((order == 0) ? b : a));
      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(u, NULL, &opt));

      precedence_check_ctx_t ctx = {ast_data(a), NULL, NULL, ast_data(b),
        NULL, 0};
      guard_possible_check_t chk = {check_precedence, count_failed,
        always_irrelevant, &ctx};
      ASSERT_EQ(GUARD_PROPERTY_FAILS,
        guard_check_possible_types(&chk, u, &opt));
      ASSERT_EQ((size_t)1, ctx.failed_calls);
      ast_free_unattached(u);
    }

    TearDown();
    SetUp();
  }

  // 2) 3-node cross-stack cycle `L -> T -> M` where narrowed `M` references
  // both enclosing anonymous interface `L` and narrowed `T` (testing
  // dual-depth canonicalization tie-breaking in both orders).
  {
    std::string src =
      "trait val Wrap[X, Y]\n"
      "trait box Z1\n"
      "trait box Z2\n"
      "trait box Z3\n";
    std::string params = "z1: this->Z1, z2: this->Z2, z3: this->Z3";

    for(int i = 0; i < 22; i++)
    {
      std::string ki = "K" + std::to_string(i);
      src += "interface val " + ki + "\n";
      params += ", k" + std::to_string(i) + ": " + ki;
    }

    src +=
      "class Host[T: Any #any, M: Any #any]\n"
      "  fun f(" + params + ") =>\n"
      "    iftype (T, M) <: ({(): Wrap[M, T]} val, "
      "Wrap[T, {(): Wrap[M, T]} val])"
      " then\n"
      "      let t: (T | None) = None\n"
      "      let m: (M | None) = None\n"
      "      None\n"
      "    end\n";
    DO(test_compile(src.c_str(), "expr"));
    ast_t* fn = lookup_member("Host", "f");
    ast_t* params_ast = ast_childidx(fn, 3);
    ast_t* z1 = ast_childidx(ast_childidx(params_ast, 0), 1);
    ast_t* z2 = ast_childidx(ast_childidx(params_ast, 1), 1);
    ast_t* z3 = ast_childidx(ast_childidx(params_ast, 2), 1);
    ast_t* body = ast_childidx(fn, 7);
    ast_t* iftype = ast_child(ast_child(body));
    ast_t* then_seq = ast_childidx(iftype, 2);
    ast_t* let_t = ast_child(then_seq);
    ast_t* let_m = ast_sibling(let_t);
    ast_t* tp_t = ast_child(ast_childidx(ast_child(let_t), 1));
    ast_t* tp_m = ast_child(ast_childidx(ast_child(let_m), 1));
    ast_t* t_con = ast_childidx((ast_t*)ast_data(tp_t), 1);
    ast_t* lam = NULL;

    if(ast_id(t_con) == TK_ISECTTYPE)
    {
      for(ast_t* c = ast_child(t_con); c != NULL; c = ast_sibling(c))
      {
        if((ast_id(c) == TK_NOMINAL) && (ast_data(c) != NULL))
          lam = c;
      }
    } else {
      lam = t_con;
    }

    ASSERT_NE(nullptr, lam);
    ASSERT_EQ(TK_NOMINAL, ast_id(lam));
    ASSERT_NE(nullptr, ast_data(lam));

    struct
    {
      void* z1_def;
      void* z2_def;
      void* lam_def;
      bool saw_z1;
      bool saw_z2;
    } ctx = {ast_data(ast_childidx(z1, 1)), ast_data(ast_childidx(z2, 1)),
      ast_data(lam), false, false};

    auto check_cb = [](const guard_possible_type_t* type, void* arg,
      pass_opt_t* opt) -> guard_property_t
    {
      (void)opt;
      auto* c = (decltype(&ctx))arg;
      void* def = (ast_id(type->type) == TK_NOMINAL) ?
        ast_data(type->type) : NULL;

      if(def == c->z1_def)
        c->saw_z1 = true;

      if(def == c->z2_def)
        c->saw_z2 = true;

      return ((def == c->z1_def) || (def == c->lam_def)) ?
        GUARD_PROPERTY_HOLDS : GUARD_PROPERTY_UNKNOWN;
    };

    auto is_rel = [](ast_t* type, void* arg) -> bool
    {
      auto* c = (decltype(&ctx))arg;
      return ast_data(type) == c->lam_def;
    };

    guard_possible_check_t chk = {check_cb, noop_failed, is_rel, &ctx};

    for(int swap = 0; swap < 2; swap++)
    {
      for(int order = 0; order < 2; order++)
      {
        ctx.saw_z1 = false;
        ctx.saw_z2 = false;
        ast_t* tlm = ast_from(lam, TK_ISECTTYPE);
        ast_append(tlm, ast_dup(tp_t));
        ast_append(tlm, ast_dup(tp_m));
        ast_append(tlm, ast_dup(lam));
        ast_t* lmt = ast_from(lam, TK_ISECTTYPE);
        ast_append(lmt, ast_dup(lam));
        ast_append(lmt, ast_dup(tp_m));
        ast_append(lmt, ast_dup(tp_t));

        ast_t* z1_arm = ast_from(lam, TK_ISECTTYPE);
        ast_append(z1_arm, ast_dup(z1));
        ast_append(z1_arm, ast_dup(z3));
        ast_t* z2_arm = ast_from(lam, TK_ISECTTYPE);
        ast_append(z2_arm, ast_dup(z2));
        ast_append(z2_arm, ast_dup(z3));

        ast_t* u_good = ast_from(lam, TK_UNIONTYPE);
        ast_append(u_good, (swap == 0) ? tlm : lmt);
        ast_append(u_good, z1_arm);

        ast_t* u_bad = ast_from(lam, TK_UNIONTYPE);
        ast_append(u_bad, (swap == 0) ? lmt : tlm);
        ast_append(u_bad, z2_arm);

        ast_t* isect = ast_from(lam, TK_ISECTTYPE);
        ast_append(isect, (order == 0) ? u_good : u_bad);
        ast_append(isect, (order == 0) ? u_bad : u_good);

        for(int i = 0; i < 11; i++)
        {
          ast_t* ku = ast_from(lam, TK_UNIONTYPE);
          ast_append(ku, ast_dup(ast_childidx(
            ast_childidx(params_ast, (size_t)(3 + 2 * i)), 1)));
          ast_append(ku, ast_dup(ast_childidx(
            ast_childidx(params_ast, (size_t)(4 + 2 * i)), 1)));
          ast_append(isect, ku);
        }

        ASSERT_EQ(GUARD_PROPERTY_HOLDS,
          guard_check_possible_types(&chk, isect, &opt));
        ASSERT_TRUE(ctx.saw_z1);
        ASSERT_FALSE(ctx.saw_z2);
        ast_free_unattached(isect);
      }
    }

    TearDown();
    SetUp();
  }

  // 3) Compacted viewpoint nominal (`viewpoint_upper` of `P->C2 iso`, whose
  // nominal cap series ends in a view) widened under `!` must stay satisfiable
  // against `C2 val`, and a flat 257-member viewpoint intersection
  // `(C1 val & P->T0 & ... & P->T256)` must stay unbounded and resolve to `C1`.
  {
    std::string src =
      "class C2\n"
      "class C1\n";
    std::string tparams;

    for(int i = 0; i < 257; i++)
    {
      std::string t = "T" + std::to_string(i);
      src += "interface ref " + t + "\n";
      tparams += ", t" + std::to_string(i) + ": P->" + t;
    }

    src +=
      "class C[P: C1 #read, B: Any #any]\n"
      "  fun f(v_arrow: P->C2 iso, c1: C1 val, c2: C2 val, b: B!" + tparams +
      ") => None\n";
    DO(test_compile(src.c_str(), "expr"));
    ast_t* v_arrow = param_type("f", 0);
    ast_t* v = viewpoint_upper(v_arrow, &opt);
    ast_t* c1 = param_type("f", 1);
    ast_t* c2 = param_type("f", 2);
    ast_t* b = param_type("f", 3);
    ASSERT_NE(nullptr, v);
    ASSERT_EQ(TK_NOMINAL, ast_id(v));
    ASSERT_TRUE(cap_series_ends_in_view(v));
    ast_t* b_def = (ast_t*)ast_data(b);
    ast_t* b_old = ast_childidx(b_def, 1);
    ast_replace(&b_old, v);
    ast_t* isect = ast_from(c1, TK_ISECTTYPE);
    ast_append(isect, ast_dup(b));
    ast_append(isect, ast_dup(c2));
    ast_t* u = ast_from(c1, TK_UNIONTYPE);
    ast_append(u, ast_dup(c1));
    ast_append(u, isect);
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(u, NULL, &opt));
    ast_free_unattached(u);

    ast_t* flat = ast_from(c1, TK_ISECTTYPE);
    ast_append(flat, ast_dup(c1));
    ASSERT_EQ(TK_ARROW, ast_id(param_type("f", 4)));

    for(int i = 0; i < 257; i++)
      ast_append(flat, ast_dup(param_type("f", (size_t)(4 + i))));

    astlist_t* targets = NULL;
    ASSERT_EQ(GUARD_SINGLE_OK,
      guard_find_single_concrete_type(flat, &targets, &opt));
    ASSERT_NE(nullptr, targets);
    ASSERT_EQ(ast_data(c1), ast_data(astlist_data(targets)));
    guard_targets_free(targets);
    ast_free_unattached(flat);
    TearDown();
    SetUp();
  }

  // 4) Modifier expansion cutoff reached directly on a `TK_ARROW` and on an
  // alias below a depth-8 branching `&` diamond returns INDETERMINATE.
  {
    std::string src =
      "class C1\n"
      "interface ref T0\n"
      "interface ref T1\n"
      "interface ref T2\n"
      "type LA is (T0 & T1)\n"
      "type LB is (T0 & T2)\n"
      "class C[P: C1 #read, A8: Any #any, B8: Any #any, "
      "AA8: (LA & LB), BA8: (LA & LB)";

    for(int i = 7; i >= 0; i--)
    {
      std::string ns = std::to_string(i + 1);
      std::string is = std::to_string(i);
      src += ", A" + is + ": (A" + ns + "! & B" + ns + "!)";
      src += ", AA" + is + ": (AA" + ns + "! & BA" + ns + "!)";

      if(i > 0)
      {
        src += ", B" + is + ": (A" + ns + "! & B" + ns + "!)";
        src += ", BA" + is + ": (AA" + ns + "! & BA" + ns + "!)";
      }
    }

    src +=
      "]\n  fun f(a: A0, aa: AA0, a8: A8, b8: B8, p: P, la: LA, lb: LB)"
      " => None\n";
    DO(test_compile(src.c_str(), "expr"));
    ast_t* p = param_type("f", 4);
    ast_t* la = param_type("f", 5);
    ast_t* lb = param_type("f", 6);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(la));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(lb));
    ast_t* pa = ast_from(la, TK_ARROW);
    ast_append(pa, ast_dup(p));
    ast_append(pa, ast_dup(la));
    ast_t* pb = ast_from(lb, TK_ARROW);
    ast_append(pb, ast_dup(p));
    ast_append(pb, ast_dup(lb));

    for(size_t idx : {(size_t)2, (size_t)3})
    {
      ast_t* def = (ast_t*)ast_data(param_type("f", idx));
      ast_t* old_con = ast_childidx(def, 1);
      ast_t* arrow_isect = ast_from(pa, TK_ISECTTYPE);
      ast_append(arrow_isect, ast_dup(pa));
      ast_append(arrow_isect, ast_dup(pb));
      ast_replace(&old_con, arrow_isect);
    }

    ast_free_unattached(pa);
    ast_free_unattached(pb);
    ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
      guard_find_single_concrete_type(param_type("f", 0), NULL, &opt));
    ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
      guard_find_single_concrete_type(param_type("f", 1), NULL, &opt));
    TearDown();
    SetUp();
  }

  // 5) Standalone alias memoization in property mode must distinguish `self`
  // capabilities across `(val | ref)` arms for the same alias AST (with the
  // `HOLDS` arm sorted first so the cache is populated before the `FAILS` arm)
  // and must not reuse an outer-parameter-refuted parameterized alias when
  // that outer parameter is absent under a shared `self`.
  {
    const char* src =
      "trait box TRead\n"
      "trait tag Tr[X]\n"
      "class Safe\n"
      "class Bad is Tr[Safe tag]\n"
      "type AliasRead is TRead\n"
      "type W[Q] is (Bad tag & Tr[Q])\n"
      "class C[A1: AliasRead #read, B1: AliasRead #read, "
      "P: (W[P] | Safe tag), Z: W[P], OuterA: (P | Z), OuterB: (Z | P)]\n"
      "  fun f(av: A1 val, br: B1 ref, oa: OuterA, ob: OuterB, "
      "s: Safe tag, b: Bad tag) => None\n";
    DO(test_compile(src, "expr"));
    ast_t* av = param_type("f", 0);
    ast_t* br = param_type("f", 1);
    ast_t* oa = param_type("f", 2);
    ast_t* ob = param_type("f", 3);
    ast_t* s = param_type("f", 4);
    ast_t* b = param_type("f", 5);

    for(int order = 0; order < 2; order++)
    {
      ast_t* u = ast_from(av, TK_UNIONTYPE);
      ast_append(u, ast_dup((order == 0) ? av : br));
      ast_append(u, ast_dup((order == 0) ? br : av));
      precedence_check_ctx_t ctx = {NULL, NULL, NULL, NULL, NULL, 0};
      guard_possible_check_t chk = {check_val_holds_ref_fails, count_failed,
        always_irrelevant, &ctx};
      ASSERT_EQ(GUARD_PROPERTY_FAILS,
        guard_check_possible_types(&chk, u, &opt));
      ASSERT_EQ((size_t)1, ctx.failed_calls);
      ast_free_unattached(u);
    }

    for(ast_t* outer : {oa, ob})
    {
      precedence_check_ctx_t ctx = {ast_data(s), NULL, NULL, ast_data(b),
        NULL, 0};
      guard_possible_check_t chk = {check_precedence, count_failed,
        always_irrelevant, &ctx};
      ASSERT_EQ(GUARD_PROPERTY_FAILS,
        guard_check_possible_types(&chk, outer, &opt));
      ASSERT_EQ((size_t)1, ctx.failed_calls);
      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(outer, NULL, &opt));
    }
  }
}

TEST_F(GuardBoundsTest, PossibleTypesCallbackAliasAndDedupInvariants)
{
  // 1) Pairwise refutation runs before the property callback so a dead
  // concrete conflict `(C1 val & C2 val)` never invokes `check` on the second
  // member when the first member returns UNKNOWN or FAILS (in both `&` orders).
  {
    const char* src =
      "class C1\n"
      "class C2\n"
      "class C\n"
      "  fun f(c1: C1 val, c2: C2 val) => None\n";
    DO(test_compile(src, "expr"));
    ast_t* c1 = param_type("f", 0);
    ast_t* c2 = param_type("f", 1);

    for(int first_res : {(int)GUARD_PROPERTY_UNKNOWN,
      (int)GUARD_PROPERTY_FAILS})
    {
      for(int order = 0; order < 2; order++)
      {
        struct
        {
          guard_property_t res;
          size_t calls;
        } ctx = {(guard_property_t)first_res, 0};

        auto cb = [](const guard_possible_type_t* type, void* arg,
          pass_opt_t* opt) -> guard_property_t
        {
          (void)type;
          (void)opt;
          auto* c = (decltype(&ctx))arg;
          c->calls++;
          return c->res;
        };

        ast_t* isect = ast_from(c1, TK_ISECTTYPE);
        ast_append(isect, ast_dup((order == 0) ? c1 : c2));
        ast_append(isect, ast_dup((order == 0) ? c2 : c1));
        guard_possible_check_t chk = {cb, noop_failed, always_irrelevant, &ctx};
        ASSERT_EQ(GUARD_PROPERTY_HOLDS,
          guard_check_possible_types(&chk, isect, &opt));
        ASSERT_EQ((size_t)1, ctx.calls);
        ast_free_unattached(isect);
      }
    }

    TearDown();
    SetUp();
  }

  // 2) Unnarrowed, unreferenced outer type parameters must not poison
  // standalone diamond memoization or leak written `|` order through leaf
  // refutation, and growing parameterized trait aliases must not blow up
  // during union bucket classification.
  {
    std::string src =
      "trait val TBox[X]\n"
      "trait val TWrap[X]\n"
      "trait val TGood\n"
      "class val C1 is TGood\n"
      "type D0[X] is (TBox[X] | TWrap[X])\n";

    for(int k = 1; k <= 11; k++)
    {
      std::string ks = std::to_string(k);
      std::string prev = std::to_string(k - 1);
      src += "type D" + ks + "[X] is (D" + prev + "[TBox[X]] | D" + prev +
        "[TWrap[X]])\n";
    }

    src += "class C[A0: C1, B0: C1";

    for(int i = 1; i <= 20; i++)
    {
      std::string is = std::to_string(i);
      std::string ps = std::to_string(i - 1);
      src += ", A" + is + ": (A" + ps + " | B" + ps + ")";
      src += ", B" + is + ": (A" + ps + " | B" + ps + ")";
    }

    src +=
      ", RootA: (D11[U8] | A20 | B20), RootB: (A20 | B20 | D11[U8])"
      ", OrdA: ((TGood & D11[U8]) | C1), OrdB: (C1 | (TGood & D11[U8]))]\n"
      "  fun f(ra: RootA, rb: RootB, oa: OrdA, ob: OrdB, "
      "tg: TGood, d11: D11[U8], t1: TBox[U8], t2: TWrap[U8]) => None\n";
    DO(test_compile(src.c_str(), "flatten"));
    ast_t* ra = param_type("f", 0);
    ast_t* rb = param_type("f", 1);
    ast_t* oa = param_type("f", 2);
    ast_t* ob = param_type("f", 3);
    ast_t* tg = param_type("f", 4);
    ast_t* d11 = param_type("f", 5);
    ast_t* t1 = param_type("f", 6);
    ast_t* t2 = param_type("f", 7);

    ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
      guard_find_single_concrete_type(ra, NULL, &opt));
    ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
      guard_find_single_concrete_type(rb, NULL, &opt));

    // Order-independence for `((TGood & D11[U8]) | C1)` vs reverse.
    precedence_check_ctx_t octx = {ast_data(tg), NULL, NULL, NULL, NULL, 0};
    guard_possible_check_t ochk = {check_precedence, count_failed,
      always_irrelevant, &octx};
    ASSERT_EQ(GUARD_PROPERTY_UNKNOWN,
      guard_check_possible_types(&ochk, oa, &opt));
    ASSERT_EQ(GUARD_PROPERTY_UNKNOWN,
      guard_check_possible_types(&ochk, ob, &opt));

    // Growing parameterized trait alias inside presumed `(TGood & D11[U8])`
    // (short-circuits at `D1` once `D0` is provably purely abstract -> HOLDS)
    // and multi-union `((D11[U8] | TGood) & (TBox[U8] | TWrap[U8]))` must
    // terminate without exponential unfolding in bucket classification.
    precedence_check_ctx_t pctx = {NULL, ast_data(tg), NULL, NULL, NULL, 0};
    guard_possible_check_t pchk = {check_precedence, count_failed,
      always_irrelevant, &pctx};
    ast_t* pres = ast_from(tg, TK_ISECTTYPE);
    ast_append(pres, ast_dup(tg));
    ast_append(pres, ast_dup(d11));
    ASSERT_EQ(GUARD_PROPERTY_HOLDS,
      guard_check_possible_types(&pchk, pres, &opt));
    ast_free_unattached(pres);

    ast_t* u1 = ast_from(tg, TK_UNIONTYPE);
    ast_append(u1, ast_dup(d11));
    ast_append(u1, ast_dup(tg));
    ast_t* u2 = ast_from(tg, TK_UNIONTYPE);
    ast_append(u2, ast_dup(t1));
    ast_append(u2, ast_dup(t2));
    ast_t* mu = ast_from(tg, TK_ISECTTYPE);
    ast_append(mu, u1);
    ast_append(mu, u2);
    ASSERT_EQ(GUARD_SINGLE_NONE,
      guard_find_single_concrete_type(mu, NULL, &opt));
    ast_free_unattached(mu);

    // Order-independence for `((TGood & Big) | Box[Ord])` vs reverse (where
    // the outer parameter is referenced inside a concrete type arg and `Big`
    // has 2^15 = 32768 combinations > CONJ_WORK_LIMIT), and explicit cap
    // refutation for `P: Q ref` with `Q: (Prim val | C2 ref)`.
    {
      std::string rsrc =
        "trait val TGood\n"
        "primitive Prim\n"
        "class C2\n";
      std::string big;
      std::string box_is = "TGood";

      for(int i = 0; i < 30; i++)
      {
        std::string ki = "K" + std::to_string(i);
        rsrc += "trait val " + ki + "\n";

        if(i < 28)
          box_is += " & " + ki;
      }

      for(int i = 0; i < 15; i++)
      {
        if(i > 0)
          big += " & ";

        big += "(K" + std::to_string(2 * i) + " | K" +
          std::to_string(2 * i + 1) + ")";
      }

      rsrc +=
        "class val Box[X] is (" + box_is + ")\n"
        "class C[OrdA: ((TGood & " + big + ") | Box[OrdA]), "
        "OrdB: (Box[OrdB] | (TGood & " + big + ")), "
        "Q: (Prim val | C2 ref), P: Q ref]\n"
        "  fun f(oa: OrdA, ob: OrdB, tg: TGood, p: P, c2: C2 ref) => None\n";
      TearDown();
      SetUp();
      DO(test_compile(rsrc.c_str(), "expr"));
      ast_t* roa = param_type("f", 0);
      ast_t* rob = param_type("f", 1);
      ast_t* rtg = param_type("f", 2);
      ast_t* rp = param_type("f", 3);
      ast_t* rc2 = param_type("f", 4);
      precedence_check_ctx_t rctx = {ast_data(rtg), NULL, NULL, NULL, NULL, 0};
      guard_possible_check_t rchk = {check_precedence, count_failed,
        always_irrelevant, &rctx};
      ASSERT_EQ(GUARD_PROPERTY_UNKNOWN,
        guard_check_possible_types(&rchk, roa, &opt));
      ASSERT_EQ(GUARD_PROPERTY_UNKNOWN,
        guard_check_possible_types(&rchk, rob, &opt));

      astlist_t* targets = NULL;
      ASSERT_EQ(GUARD_SINGLE_OK,
        guard_find_single_concrete_type(rp, &targets, &opt));
      ASSERT_NE(nullptr, targets);
      ASSERT_EQ(ast_data(rc2), ast_data(astlist_data(targets)));
      guard_targets_free(targets);
    }

    // Soundness of explicit-cap refutation and standalone cache isolation:
    // - `T^`, `T #read`, `T #share` must NOT refute compatible primitives or
    //   actors, while `Ta val` MUST refute `Act` (leaving only `C2`),
    // - `(Act ref & T ref)` must NOT refute an actor (its `this` can be `ref`),
    // - `(W & Z ref)` with `W: (C1 val | C2 ref)` and `Z: (C1 #any | C2 #any)`
    //   must NOT refute `C1` (`C1 iso^ <: C1 val & C1 ref`),
    // - `(T iso | T val)` must NOT alias `T iso` and `T val` in standalone
    //   single-concrete-type caching.
    {
      const char* ssrc =
        "primitive Prim\n"
        "actor Act\n"
        "  fun ref check[T: (Act ref | C2 ref), A: (Act ref & T ref)](a: A)"
        " => None\n"
        "class C1\n"
        "class C2\n"
        "class C3\n"
        "class C[Ts: (Prim val | C2 iso), Tr: (Prim val | C2 ref), "
        "Ta: (Act tag | C2 val), Wr: (Tr & #read), Wa: (Ta & #share), "
        "U: (C2 #read | C1 val), V: (C2 #any | C3 #any), "
        "W: (C1 val | C2 ref), Z: (C1 #any | C2 #any)]\n"
        "  fun f(ts_eph: Ts^, ts_iso: Ts iso, ts_val: Ts val, "
        "tr_read: Wr, ta_share: Wa, ta_eph: Ta^, u: U, v_ref: V ref, "
        "tr: Tr, ta: Ta, w: W, z_ref: Z ref, ta_val: Ta val) => None\n";
      TearDown();
      SetUp();
      DO(test_compile(ssrc, "expr"));
      ast_t* ts_eph = param_type("f", 0);
      ast_t* ts_iso = param_type("f", 1);
      ast_t* ts_val = param_type("f", 2);
      ast_t* tr_read = param_type("f", 3);
      ast_t* ta_share = param_type("f", 4);
      ast_t* ta_eph = param_type("f", 5);
      ast_t* u = param_type("f", 6);
      ast_t* v_ref = param_type("f", 7);
      ast_t* tr = param_type("f", 8);
      ast_t* ta = param_type("f", 9);
      ast_t* w = param_type("f", 10);
      ast_t* z_ref = param_type("f", 11);
      ast_t* ta_val = param_type("f", 12);

      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(ts_eph, NULL, &opt));
      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(tr_read, NULL, &opt));
      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(ta_share, NULL, &opt));
      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(ta_eph, NULL, &opt));
      // `Ta val` excludes `ref`, refuting `Act` and leaving only `C2`.
      ASSERT_EQ(GUARD_SINGLE_OK,
        guard_find_single_concrete_type(ta_val, NULL, &opt));

      // Pending explicit capsets on `TK_TYPEPARAMREF` (`Tr #read`,
      // `Ta #share`) enter `param_cap_refutes_branch` and must keep
      // compatible `Prim` / `Act` branches alive.
      ast_t* tr_cap_read = ast_dup(tr);
      type_set_pending_capset(tr_cap_read, TK_CAP_READ, TK_NONE);
      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(tr_cap_read, NULL, &opt));
      ast_free_unattached(tr_cap_read);

      ast_t* ta_cap_share = ast_dup(ta);
      type_set_pending_capset(ta_cap_share, TK_CAP_SHARE, TK_NONE);
      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(ta_cap_share, NULL, &opt));
      ast_free_unattached(ta_cap_share);

      // `(Ts iso | Ts val)` and `(Ts val | Ts iso)` must both see `Prim val`.
      for(int order = 0; order < 2; order++)
      {
        ast_t* tu = ast_from(ts_iso, TK_UNIONTYPE);
        ast_append(tu, ast_dup((order == 0) ? ts_iso : ts_val));
        ast_append(tu, ast_dup((order == 0) ? ts_val : ts_iso));
        ASSERT_EQ(GUARD_SINGLE_NONE,
          guard_find_single_concrete_type(tu, NULL, &opt));
        ast_free_unattached(tu);
      }

      // `(U & V ref)` has surviving branch `C2 ref` -> `GUARD_SINGLE_OK`.
      ast_t* uv = ast_from(u, TK_ISECTTYPE);
      ast_append(uv, ast_dup(u));
      ast_append(uv, ast_dup(v_ref));
      ASSERT_EQ(GUARD_SINGLE_OK,
        guard_find_single_concrete_type(uv, NULL, &opt));
      ast_free_unattached(uv);

      // `(W & Z ref)` has BOTH `C1` (inhabited by `C1 iso^`) and `C2 ref`
      // surviving -> `GUARD_SINGLE_NONE`.
      ast_t* wz = ast_from(w, TK_ISECTTYPE);
      ast_append(wz, ast_dup(w));
      ast_append(wz, ast_dup(z_ref));
      ASSERT_EQ(GUARD_SINGLE_NONE,
        guard_find_single_concrete_type(wz, NULL, &opt));
      ast_free_unattached(wz);

      // `(Act ref & T ref)` inside `Act.check` must keep `Act` alive.
      ast_t* act_fn = lookup_member("Act", "check");
      ast_t* act_a = ast_childidx(ast_childidx(ast_childidx(act_fn, 3), 0), 1);
      ASSERT_EQ(GUARD_SINGLE_OK,
        guard_find_single_concrete_type(act_a, NULL, &opt));
    }

    // Depth-25 diamonds below and above an explicit-cap type parameter
    // (`Q ref`) must both avoid exponential blowup:
    // - below `P: Q ref`, budget divides -> `GUARD_SINGLE_INDETERMINATE`,
    // - above `A0: Q ref, B0: Q ref`, `A0..A25` cache cleanly ->
    //   `GUARD_SINGLE_OK` with single concrete target `C2`.
    {
      std::string dsrc =
        "primitive Prim\n"
        "class C2\n"
        "class C[D25: Prim val, E25: C2 ref";

      for(int i = 24; i >= 0; i--)
      {
        std::string is = std::to_string(i);
        std::string ns = std::to_string(i + 1);
        dsrc += ", D" + is + ": (D" + ns + " | E" + ns + ")";
        dsrc += ", E" + is + ": (D" + ns + " | E" + ns + ")";
      }

      dsrc += ", Qb: (D0 | E0), Pb: Qb ref, "
        "Qa: (Prim val | C2 ref), A0: Qa ref, B0: Qa ref";

      for(int i = 1; i <= 25; i++)
      {
        std::string is = std::to_string(i);
        std::string ps = std::to_string(i - 1);
        dsrc += ", A" + is + ": (A" + ps + " | B" + ps + ")";
        dsrc += ", B" + is + ": (A" + ps + " | B" + ps + ")";
      }

      dsrc += "]\n  fun f(pb: Pb, a25: A25, c2: C2 ref) => None\n";
      TearDown();
      SetUp();
      DO(test_compile(dsrc.c_str(), "expr"));
      ast_t* pb = param_type("f", 0);
      ast_t* a25 = param_type("f", 1);
      ast_t* dc2 = param_type("f", 2);

      ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
        guard_find_single_concrete_type(pb, NULL, &opt));

      astlist_t* targets = NULL;
      ASSERT_EQ(GUARD_SINGLE_OK,
        guard_find_single_concrete_type(a25, &targets, &opt));
      ASSERT_NE(nullptr, targets);
      ASSERT_EQ(ast_data(dc2), ast_data(astlist_data(targets)));
      guard_targets_free(targets);
    }

    // Depth-25 diamond whose leaves repeat an outer `so_far->arrows` entry
    // (`box->A`) must divide the branch budget via `arm_needs_budget` and hit
    // `GUARD_SINGLE_INDETERMINATE` instead of blowing up exponentially.
    {
      std::string asrc =
        "class C1\n"
        "class C[A, Z25a: Any, Z25b: Any";

      for(int i = 24; i >= 1; i--)
      {
        std::string is = std::to_string(i);
        std::string ns = std::to_string(i + 1);
        asrc += ", Z" + is + "a: (Z" + ns + "a | Z" + ns + "b)";
        asrc += ", Z" + is + "b: (Z" + ns + "a | Z" + ns + "b)";
      }

      asrc += "]\n  fun f(ba: box->A, c1: C1 ref, z1a: Z1a, z1b: Z1b, "
        "z25a: Z25a, z25b: Z25b) => None\n";
      TearDown();
      SetUp();
      DO(test_compile(asrc.c_str(), "expr"));
      ast_t* ba = param_type("f", 0);
      ast_t* ac1 = param_type("f", 1);
      ast_t* z1a = param_type("f", 2);
      ast_t* z1b = param_type("f", 3);
      ast_t* z25a = param_type("f", 4);
      ast_t* z25b = param_type("f", 5);

      ast_t* leaf_a = ast_from(ac1, TK_ISECTTYPE);
      ast_append(leaf_a, ast_dup(ba));
      ast_append(leaf_a, ast_dup(ac1));
      ast_t* cur_a = ast_childidx((ast_t*)ast_data(z25a), 1);
      ast_replace(&cur_a, leaf_a);

      ast_t* leaf_b = ast_from(ac1, TK_ISECTTYPE);
      ast_append(leaf_b, ast_dup(ba));
      ast_append(leaf_b, ast_dup(ac1));
      ast_t* cur_b = ast_childidx((ast_t*)ast_data(z25b), 1);
      ast_replace(&cur_b, leaf_b);

      ast_t* top_u = ast_from(ac1, TK_UNIONTYPE);
      ast_append(top_u, ast_dup(z1a));
      ast_append(top_u, ast_dup(z1b));
      ast_t* w = ast_from(ac1, TK_ISECTTYPE);
      ast_append(w, ast_dup(ba));
      ast_append(w, top_u);
      ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
        guard_find_single_concrete_type(w, NULL, &opt));
      ast_free_unattached(w);
    }

    TearDown();
    SetUp();
  }

  // 3) Growing parameterized `&`-alias `G_k[X] = G_{k-1}[TBox[X]] &
  // G_{k-1}[TWrap[X]]` must hit the modifier/intersection cutoff cleanly
  // without exponential unfolding.
  {
    std::string src =
      "trait TBox[X]\n"
      "trait TWrap[X]\n"
      "type G0[X] is (TBox[X] & TWrap[X])\n";

    for(int k = 1; k <= 11; k++)
    {
      std::string ks = std::to_string(k);
      std::string prev = std::to_string(k - 1);
      src += "type G" + ks + "[X] is (G" + prev + "[TBox[X]] & G" + prev +
        "[TWrap[X]])\n";
    }

    src += "class C\n  fun f(x: G11[U8]) => None\n";
    DO(test_compile(src.c_str(), "flatten"));
    ast_t* x = param_type("f", 0);
    ASSERT_EQ(GUARD_SINGLE_INDETERMINATE,
      guard_find_single_concrete_type(x, NULL, &opt));
    precedence_check_ctx_t ctx = {NULL, NULL, NULL, NULL, NULL, 0};
    guard_possible_check_t chk = {check_precedence, count_failed,
      always_irrelevant, &ctx};
    ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
      guard_check_possible_types(&chk, x, &opt));
    TearDown();
    SetUp();
  }

  // 4) A purely abstract `mod_cutoff` alongside concrete `GUARD_PROPERTY_NEVER`
  // must yield `GUARD_PROPERTY_INDETERMINATE` (not invoke `failed`), while
  // `GUARD_PROPERTY_PRESUMED` + purely abstract `mod_cutoff` stays `HOLDS`.
  {
    std::string src =
      "class C1\n"
      "trait TPres\n"
      "interface ref T0\n"
      "interface ref T1\n"
      "interface ref T2\n"
      "type LA is (T0 & T1)\n"
      "type LB is (T0 & T2)\n"
      "class C[A8: (LA & LB), B8: (LA & LB)";

    for(int i = 7; i >= 0; i--)
    {
      std::string ns = std::to_string(i + 1);
      std::string is = std::to_string(i);
      src += ", A" + is + ": (A" + ns + "! & B" + ns + "!)";

      if(i > 0)
        src += ", B" + is + ": (A" + ns + "! & B" + ns + "!)";
    }

    src += "]\n  fun f(c1: C1 ref, tp: TPres ref, a0: A0) => None\n";
    DO(test_compile(src.c_str(), "expr"));
    ast_t* c1 = param_type("f", 0);
    ast_t* tp = param_type("f", 1);
    ast_t* a0 = param_type("f", 2);

    // Concrete NEVER + purely abstract mod_cutoff -> INDETERMINATE, 0 failed.
    {
      ast_t* isect = ast_from(c1, TK_ISECTTYPE);
      ast_append(isect, ast_dup(c1));
      ast_append(isect, ast_dup(a0));
      precedence_check_ctx_t ctx = {NULL, NULL, ast_data(c1), NULL, NULL, 0};
      guard_possible_check_t chk = {check_precedence, count_failed,
        always_irrelevant, &ctx};
      ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
        guard_check_possible_types(&chk, isect, &opt));
      ASSERT_EQ((size_t)0, ctx.failed_calls);
      ast_free_unattached(isect);
    }

    // Presumed + purely abstract mod_cutoff -> HOLDS.
    {
      ast_t* isect = ast_from(tp, TK_ISECTTYPE);
      ast_append(isect, ast_dup(tp));
      ast_append(isect, ast_dup(a0));
      precedence_check_ctx_t ctx = {NULL, ast_data(tp), NULL, NULL, NULL, 0};
      guard_possible_check_t chk = {check_precedence, count_failed,
        always_irrelevant, &ctx};
      ASSERT_EQ(GUARD_PROPERTY_HOLDS,
        guard_check_possible_types(&chk, isect, &opt));
      ast_free_unattached(isect);
    }

    TearDown();
    SetUp();
  }

  // 5) Canonical deduplication must treat reordered `|` inside `&` and
  // reordered `&` inside `|` as equal, and memoization across parameterized
  // alias nesting must not depend on `&`/`|` order.
  {
    std::string src =
      "class C1\n"
      "trait val Tr1\n"
      "type Inner[T] is Tr1 val\n"
      "type Mono is (Tr1 val & Inner[U8])\n"
      "type Outer[T] is (Tr1 val & Mono)\n";
    std::string params = "c1: C1 val, mo: Mono, ou: Outer[U8]";

    for(int i = 0; i < 33; i++)
    {
      std::string ti = "T" + std::to_string(i);
      src += "interface val " + ti + "\n";
      params += ", t" + std::to_string(i) + ": " + ti;
    }

    src += "class C\n  fun f(" + params + ") => None\n";
    DO(test_compile(src.c_str(), "expr"));
    ast_t* c1 = param_type("f", 0);
    ast_t* mo = param_type("f", 1);
    ast_t* ou = param_type("f", 2);

    // Reordered 33-arm union inside `&`: `33 * 33 = 1089 > 1024`, succeeds
    // only when `(T0 | ... | T32)` and `(T32 | ... | T0)` deduplicate to 1.
    {
      ast_t* uf = ast_from(c1, TK_UNIONTYPE);
      ast_t* ur = ast_from(c1, TK_UNIONTYPE);

      for(int i = 0; i < 33; i++)
      {
        ast_append(uf, ast_dup(param_type("f", (size_t)(3 + i))));
        ast_append(ur, ast_dup(param_type("f", (size_t)(3 + 32 - i))));
      }

      ast_t* isect = ast_from(c1, TK_ISECTTYPE);
      ast_append(isect, ast_dup(c1));
      ast_append(isect, uf);
      ast_append(isect, ur);
      ASSERT_EQ(GUARD_SINGLE_OK,
        guard_find_single_concrete_type(isect, NULL, &opt));
      ast_free_unattached(isect);
    }

    // Reordered `&` inside 11 unions (`2^11 = 2048 > 1024`), succeeds only
    // when `((C1 & T_i) | (T_i & C1))` deduplicates each union to 1 arm.
    {
      ast_t* isect = ast_from(c1, TK_ISECTTYPE);

      for(int i = 0; i < 11; i++)
      {
        ast_t* ti = param_type("f", (size_t)(3 + i));
        ast_t* i1 = ast_from(c1, TK_ISECTTYPE);
        ast_append(i1, ast_dup(c1));
        ast_append(i1, ast_dup(ti));
        ast_t* i2 = ast_from(c1, TK_ISECTTYPE);
        ast_append(i2, ast_dup(ti));
        ast_append(i2, ast_dup(c1));
        ast_t* u = ast_from(c1, TK_UNIONTYPE);
        ast_append(u, i1);
        ast_append(u, i2);
        ast_append(isect, u);
      }

      ASSERT_EQ(GUARD_SINGLE_OK,
        guard_find_single_concrete_type(isect, NULL, &opt));
      ast_free_unattached(isect);
    }

    // Order-independence and `in_param_alias` memo separation:
    // Intersecting `PRESUMED` `T0` with 12 distinct 2-arm unions
    // `((T_{2i+1} & Mono) | (T_{2i+2} & Outer[U8]))` must treat `Outer[U8]` as
    // nested parameterized alias (not purely abstract) even after `Mono` was
    // cached as purely abstract at depth 0, hitting cutoff INDETERMINATE in
    // both arm orders.
    for(int order = 0; order < 2; order++)
    {
      ast_t* isect = ast_from(c1, TK_ISECTTYPE);
      ast_append(isect, ast_dup(param_type("f", 3)));

      for(int i = 0; i < 12; i++)
      {
        ast_t* ka = param_type("f", (size_t)(4 + 2 * i));
        ast_t* kb = param_type("f", (size_t)(5 + 2 * i));
        ast_t* a1 = ast_from(c1, TK_ISECTTYPE);
        ast_append(a1, ast_dup(ka));
        ast_append(a1, ast_dup(mo));
        ast_t* a2 = ast_from(c1, TK_ISECTTYPE);
        ast_append(a2, ast_dup(kb));
        ast_append(a2, ast_dup(ou));
        ast_t* u = ast_from(c1, TK_UNIONTYPE);
        ast_append(u, (order == 0) ? a1 : a2);
        ast_append(u, (order == 0) ? a2 : a1);
        ast_append(isect, u);
      }

      precedence_check_ctx_t pctx = {NULL, ast_data(param_type("f", 3)),
        NULL, NULL, NULL, 0};
      guard_possible_check_t pchk = {check_precedence, count_failed,
        always_irrelevant, &pctx};
      ASSERT_EQ(GUARD_PROPERTY_INDETERMINATE,
        guard_check_possible_types(&pchk, isect, &opt));
      ast_free_unattached(isect);
    }

    // Reordered 365-arm flat unions inside `&` (exceeding the 65,536
    // structural-equality budget if the bijective key fast path were skipped)
    // must deduplicate to 1 union cleanly -> GUARD_SINGLE_OK.
    {
      std::string fsrc = "class C1\n";
      std::string fparams = "c1: C1 val";

      for(int i = 0; i < 365; i++)
      {
        std::string ti = "T" + std::to_string(i);
        fsrc += "interface val " + ti + "\n";
        fparams += ", t" + std::to_string(i) + ": " + ti;
      }

      fsrc += "class C\n  fun f(" + fparams + ") => None\n";
      TearDown();
      SetUp();
      DO(test_compile(fsrc.c_str(), "expr"));
      ast_t* fc1 = param_type("f", 0);
      ast_t* uf = ast_from(fc1, TK_UNIONTYPE);
      ast_t* ur = ast_from(fc1, TK_UNIONTYPE);

      for(int i = 0; i < 365; i++)
      {
        ast_append(uf, ast_dup(param_type("f", (size_t)(1 + i))));
        ast_append(ur, ast_dup(param_type("f", (size_t)(1 + 364 - i))));
      }

      ast_t* isect = ast_from(fc1, TK_ISECTTYPE);
      ast_append(isect, ast_dup(fc1));
      ast_append(isect, uf);
      ast_append(isect, ur);
      ASSERT_EQ(GUARD_SINGLE_OK,
        guard_find_single_concrete_type(isect, NULL, &opt));
      ast_free_unattached(isect);
    }
  }
}
