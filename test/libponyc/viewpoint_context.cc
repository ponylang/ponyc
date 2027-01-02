#include <gtest/gtest.h>
#include <platform.h>
#include <ast/ast.h>
#include <ast/frame.h>
#include <ast/treecheck.h>
#include <expr/infer.h>
#include <pass/pass.h>
#include <type/alias.h>
#include <type/cap.h>
#include <type/guard.h>
#include <type/reify.h>
#include <type/sanitise.h>
#include <type/subtype_cache.h>
#include <type/type_assume.h>
#include <type/typealias.h>
#include <type/typeparam.h>
#include <type/viewpoint.h>

#include "util.h"

#include <algorithm>
#include <utility>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// Each test attaches a view context built by hand to an arrow, and checks what
// one part of the compiler does with it.
class ViewpointContextTest : public PassTest
{};

// One segment of a view context: its gate (NULL for none), then either its
// sibling types or, when `forced` is true, TK_VIEWFORCED.
struct seg_spec_t
{
  ast_t* gate;
  std::vector<ast_t*> sibs;
  bool forced;
};

static ast_t* make_raw_arrow(ast_t* left, ast_t* right)
{
  ast_t* arrow = ast_from(left, TK_ARROW);
  ast_append(arrow, ast_dup(left));
  ast_append(arrow, ast_dup(right));
  return arrow;
}

// A copy of `type`, or TK_NONE at the position of `pos` when `type` is NULL.
static ast_t* dup_or_none(ast_t* type, ast_t* pos)
{
  return (type != NULL) ? ast_dup(type) : ast_from(pos, TK_NONE);
}

// An unattached TK_VIEWCTX with copies of `leaf` (NULL for none) and of each
// segment's types.
static ast_t* build_ctx(ast_t* pos, ast_t* leaf, std::vector<seg_spec_t> segs)
{
  ast_t* ctx = ast_from(pos, TK_VIEWCTX);
  ast_append(ctx, dup_or_none(leaf, pos));

  for(auto& s : segs)
  {
    ast_t* seg = ast_from(pos, TK_VIEWSEG);
    ast_append(seg, dup_or_none(s.gate, pos));

    if(s.forced)
    {
      ast_append(seg, ast_from(pos, TK_VIEWFORCED));
    } else {
      ast_t* sibs = ast_from(pos, TK_VIEWSIBS);

      for(ast_t* sib : s.sibs)
        ast_append(sibs, ast_dup(sib));

      ast_append(seg, sibs);
    }

    ast_append(ctx, seg);
  }

  return ctx;
}

// The leaf of the view context of `arrow`.
static ast_t* ctx_leaf(ast_t* arrow)
{
  return ast_child(ast_arrow_view_ctx(arrow));
}

// The gate of segment `seg` of the view context of `arrow`.
static ast_t* ctx_gate(ast_t* arrow, size_t seg)
{
  return ast_child(ast_childidx(ast_arrow_view_ctx(arrow), seg + 1));
}

// Sibling `sib` of segment `seg` of the view context of `arrow`.
static ast_t* ctx_sib(ast_t* arrow, size_t seg, size_t sib)
{
  ast_t* s = ast_childidx(ast_arrow_view_ctx(arrow), seg + 1);
  return ast_childidx(ast_childidx(s, 1), sib);
}

static size_t arrow_visits;
static size_t ctx_visits;

static ast_result_t count_pre(ast_t** astp, pass_opt_t* opt)
{
  (void)opt;

  if(ast_id(*astp) == TK_ARROW)
    arrow_visits++;

  for(ast_t* p = *astp; p != NULL; p = ast_parent(p))
  {
    if(ast_id(p) == TK_VIEWCTX)
    {
      ctx_visits++;
      break;
    }
  }

  return AST_OK;
}

// A well-formed view context after a record passes the tree check.
TEST_F(ViewpointContextTest, TreecheckAcceptsContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B, t: T, s: String ref, arr2: T->A) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);
  ast_t* arr2 = type_of("arr2");
  ASSERT_ID(TK_ARROW, arr2);

  arrow_mods_append(arr, CAP_EPH_ALIAS, arr);
  ast_arrow_set_view_ctx(arr, build_ctx(arr, type_of("a"),
    {{NULL, {type_of("b"), type_of("s")}, false},
     {type_of("t"), {}, true}}));

  // An absent leaf.
  ast_arrow_set_view_ctx(arr2, build_ctx(arr2, NULL,
    {{NULL, {type_of("b")}, false}}));

  check_tree(program, &opt);
}

// A record goes before a view context, whichever is added first, and a
// whole-type step that leaves the record as it was keeps that order.
TEST_F(ViewpointContextTest, RecordGoesBeforeContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);

  ast_t* ctx_after = ast_dup(arr);
  ast_arrow_set_view_ctx(ctx_after, build_ctx(arr, type_of("a"),
    {{NULL, {type_of("b")}, false}}));
  arrow_mods_append(ctx_after, CAP_EPH_ALIAS, ctx_after);

  ASSERT_EQ(4, ast_childcount(ctx_after));
  ASSERT_ID(TK_VIEWMODS, ast_childidx(ctx_after, 2));
  ASSERT_ID(TK_VIEWCTX, ast_childidx(ctx_after, 3));
  ASSERT_EQ(ast_childidx(ctx_after, 2), arrow_mods(ctx_after));
  ASSERT_EQ(ast_childidx(ctx_after, 3), ast_arrow_view_ctx(ctx_after));

  ast_t* mods_first = ast_dup(arr);
  arrow_mods_append(mods_first, CAP_EPH_ALIAS, mods_first);
  ast_arrow_set_view_ctx(mods_first, build_ctx(arr, type_of("a"),
    {{NULL, {type_of("b")}, false}}));

  ASSERT_EQ(4, ast_childcount(mods_first));
  ASSERT_ID(TK_VIEWMODS, ast_childidx(mods_first, 2));
  ASSERT_ID(TK_VIEWCTX, ast_childidx(mods_first, 3));

  // A second `!` changes no capability, so the arrow keeps its record.
  ast_t* ctx = ast_arrow_view_ctx(ctx_after);
  ASSERT_EQ(VIEWPOINT_EPH_IDENTITY, viewpoint_arrow_apply_eph(ctx_after,
    CAP_EPH_ALIAS, ctx_after, &opt));

  ASSERT_EQ(4, ast_childcount(ctx_after));
  ASSERT_ID(TK_VIEWMODS, ast_childidx(ctx_after, 2));
  ASSERT_EQ(ctx, ast_childidx(ctx_after, 3));

  ast_free_unattached(mods_first);
  ast_free_unattached(ctx_after);
}

// No pass visits a view context, even after the arrow's passes are reset.
TEST_F(ViewpointContextTest, NoPassVisitsContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);

  ast_t* copy = ast_dup(arr);
  ast_arrow_set_view_ctx(copy, build_ctx(arr, type_of("a"),
    {{NULL, {type_of("b")}, false}}));

  ast_t* ctx = ast_arrow_view_ctx(copy);
  ASSERT_EQ((uint64_t)pass_prev(PASS_ALL),
    (uint64_t)ast_checkflag(ctx, AST_FLAG_PASS_MASK));

  ast_resetpass(copy, PASS_SYNTAX);
  ASSERT_EQ((uint64_t)pass_prev(PASS_ALL),
    (uint64_t)ast_checkflag(ctx, AST_FLAG_PASS_MASK));

  arrow_visits = 0;
  ctx_visits = 0;
  ast_visit(&copy, count_pre, NULL, &opt, PASS_FLATTEN);
  ASSERT_EQ(1, arrow_visits);
  ASSERT_EQ(0, ctx_visits);

  ast_free_unattached(copy);
}

// An arrow built from another one gets its own copy of the view context.
TEST_F(ViewpointContextTest, FromArrowCopiesContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B, t: T) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);

  ast_t* orig = ast_dup(arr);
  ast_arrow_set_view_ctx(orig, build_ctx(arr, type_of("a"),
    {{type_of("t"), {type_of("b")}, false}}));

  ast_t* arrow = ast_from_arrow(orig, ast_dup(type_of("t")),
    ast_dup(type_of("a")));

  ast_t* ctx = ast_arrow_view_ctx(arrow);
  ASSERT_NE((void*)NULL, ctx);
  ASSERT_NE(ast_arrow_view_ctx(orig), ctx);
  ASSERT_TRUE(type_same_tree(ast_arrow_view_ctx(orig), ctx));
  ASSERT_EQ((uint64_t)pass_prev(PASS_ALL),
    (uint64_t)ast_checkflag(ctx, AST_FLAG_PASS_MASK));

  ast_free_unattached(arrow);
  ast_free_unattached(orig);
}

// Sanitising a type leaves its view context as it was: the passes that run
// on the sanitised copy don't visit the context, so a type parameter
// reference cleared there would never get its capability back.
TEST_F(ViewpointContextTest, SanitiseKeepsContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any](arr: T->A, a: A) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);
  ASSERT_ID(TK_TYPEPARAMREF, type_of("a"));
  ASSERT_EQ(TK_CAP_ANY, type_start_cap(type_of("a")));

  ast_t* copy = ast_dup(arr);
  ast_arrow_set_view_ctx(copy, build_ctx(arr, NULL,
    {{NULL, {type_of("a")}, false}}));

  ast_t* clean = sanitise_type(copy, &opt);

  ast_t* ctx = ast_arrow_view_ctx(clean);
  ASSERT_NE((void*)NULL, ctx);
  ASSERT_EQ((uint64_t)pass_prev(PASS_ALL),
    (uint64_t)ast_checkflag(ctx, AST_FLAG_PASS_MASK));

  ast_t* sib = ctx_sib(clean, 0, 0);
  ASSERT_ID(TK_TYPEPARAMREF, sib);
  ASSERT_EQ(TK_CAP_ANY, type_start_cap(sib));

  ast_t* right = ast_childidx(clean, 1);
  ASSERT_ID(TK_TYPEPARAMREF, right);
  ASSERT_EQ(TK_NONE, type_start_cap(right));

  ast_free_unattached(clean);
  ast_free_unattached(copy);
}

// A type prints the same with and without a view context.
TEST_F(ViewpointContextTest, PrintOmitsContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B, t: T) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);

  ast_t* copy = ast_dup(arr);
  ast_arrow_set_view_ctx(copy, build_ctx(arr, type_of("a"),
    {{type_of("t"), {type_of("b")}, false}}));

  ASSERT_STREQ(ast_print_type(arr, opt.strtab),
    ast_print_type(copy, opt.strtab));

  ast_free_unattached(copy);
}

struct visit_rec_t
{
  std::vector<ast_t*> types;

  // When not NULL, the visitor replaces this type with a copy of `with`.
  ast_t* from;
  ast_t* with;
};

static void record_visit(ast_t** typep, void* env)
{
  visit_rec_t* r = (visit_rec_t*)env;
  r->types.push_back(*typep);

  if((r->from != NULL) && (*typep == r->from))
    ast_replace(typep, ast_dup(r->with));
}

// The iterator visits the leaf, then each segment's gate and siblings. It skips
// absent slots, and visits only the gate of a forced segment.
TEST_F(ViewpointContextTest, EachTypeVisitsSlots)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B, t: T, s: String ref) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);

  ast_t* full = ast_dup(arr);
  ast_arrow_set_view_ctx(full, build_ctx(arr, type_of("a"),
    {{type_of("t"), {type_of("b"), type_of("s")}, false},
     {arr, {}, true}}));

  visit_rec_t rec = {{}, NULL, NULL};
  viewpoint_ctx_each_type(full, record_visit, &rec);

  std::vector<ast_t*> expect = {ctx_leaf(full), ctx_gate(full, 0),
    ctx_sib(full, 0, 0), ctx_sib(full, 0, 1), ctx_gate(full, 1)};
  ASSERT_EQ(expect, rec.types);

  // A visitor can replace a type, and the walk goes on after it.
  visit_rec_t replace = {{}, ctx_sib(full, 0, 0), type_of("s")};
  viewpoint_ctx_each_type(full, record_visit, &replace);
  ASSERT_EQ(5, replace.types.size());
  ASSERT_TRUE(type_same_tree(type_of("s"), ctx_sib(full, 0, 0)));
  ASSERT_TRUE(type_same_tree(type_of("s"), ctx_sib(full, 0, 1)));

  // Replacing the gate, then the leaf, doesn't stop the walk over the types
  // after it.
  visit_rec_t gate_rep = {{}, ctx_gate(full, 0), type_of("b")};
  viewpoint_ctx_each_type(full, record_visit, &gate_rep);
  ASSERT_EQ(5, gate_rep.types.size());
  ASSERT_TRUE(type_same_tree(type_of("b"), ctx_gate(full, 0)));
  ASSERT_EQ(ctx_sib(full, 0, 0), gate_rep.types[2]);
  ASSERT_EQ(ctx_sib(full, 0, 1), gate_rep.types[3]);

  visit_rec_t leaf_rep = {{}, ctx_leaf(full), type_of("b")};
  viewpoint_ctx_each_type(full, record_visit, &leaf_rep);
  ASSERT_EQ(5, leaf_rep.types.size());
  ASSERT_TRUE(type_same_tree(type_of("b"), ctx_leaf(full)));
  ASSERT_EQ(ctx_gate(full, 0), leaf_rep.types[1]);
  ASSERT_EQ(ctx_sib(full, 0, 0), leaf_rep.types[2]);
  ASSERT_EQ(ctx_sib(full, 0, 1), leaf_rep.types[3]);

  ast_t* sparse = ast_dup(arr);
  ast_arrow_set_view_ctx(sparse, build_ctx(arr, NULL,
    {{NULL, {type_of("b")}, false},
     {type_of("t"), {}, true}}));

  visit_rec_t rec2 = {{}, NULL, NULL};
  viewpoint_ctx_each_type(sparse, record_visit, &rec2);

  expect = {ctx_sib(sparse, 0, 0), ctx_gate(sparse, 1)};
  ASSERT_EQ(expect, rec2.types);

  // An arrow without a view context gives no call.
  visit_rec_t none = {{}, NULL, NULL};
  viewpoint_ctx_each_type(arr, record_visit, &none);
  ASSERT_EQ(0, none.types.size());

  ast_free_unattached(sparse);
  ast_free_unattached(full);
}

// A view context to attach to an arrow. `present` false means none.
struct ctx_spec_t
{
  bool present;
  ast_t* leaf;
  std::vector<seg_spec_t> segs;
};

struct ctx_case_t
{
  const char* name;
  ctx_spec_t first;
  ctx_spec_t second;
  bool equal;

  // They are equal but don't list the same siblings in the same order.
  bool reordered = false;
};

static ast_t* arrow_with(ast_t* arrow, const ctx_spec_t& spec)
{
  ast_t* copy = ast_dup(arrow);

  if(spec.present)
    ast_arrow_set_view_ctx(copy, build_ctx(arrow, spec.leaf, spec.segs));

  return copy;
}

// Pairs of view contexts, each marked equal or not. `a`, `b`, `s` and `t` must
// be four different types.
static std::vector<ctx_case_t> ctx_cases(ast_t* a, ast_t* b, ast_t* s, ast_t* t)
{
  ctx_spec_t none = {false, NULL, {}};
  ctx_spec_t base = {true, a, {{t, {b}, false}}};

  return {
    {"both absent", none, none, true},
    {"absent vs present", none, base, false},
    {"copy", {true, a, {{NULL, {b, s}, false}, {t, {}, true}}},
      {true, a, {{NULL, {b, s}, false}, {t, {}, true}}}, true},
    {"leaf absent vs present", {true, NULL, {{t, {b}, false}}}, base, false},
    {"different leaf", base, {true, b, {{t, {b}, false}}}, false},
    {"gate absent vs present", {true, a, {{NULL, {b}, false}}}, base, false},
    {"different gate", base, {true, a, {{s, {b}, false}}}, false},
    {"different sibling", base, {true, a, {{t, {s}, false}}}, false},
    {"sibling order", {true, a, {{t, {b, s}, false}}},
      {true, a, {{t, {s, b}, false}}}, true, true},
    {"repeated sibling", {true, a, {{t, {b, s}, false}}},
      {true, a, {{t, {s, b, b}, false}}}, true, true},
    {"one more sibling", {true, a, {{t, {b, s}, false}}},
      {true, a, {{t, {s, b, t}, false}}}, false},
    {"forced vs list", {true, a, {{t, {}, true}}}, base, false},
    {"sibling count", base, {true, a, {{t, {b, s}, false}}}, false},
    {"segment count", base, {true, a, {{t, {b}, false}, {t, {}, true}}}, false},
    {"same types, split differently", {true, a, {{t, {b, a, s}, false}}},
      {true, a, {{t, {b}, false}, {a, {s}, false}}}, false},
    {"forced in another segment",
      {true, a, {{NULL, {}, true}, {t, {b}, false}}},
      {true, a, {{NULL, {t}, false}, {b, {}, true}}}, false},
  };
}

struct same_rec_t
{
  std::vector<std::pair<ast_t*, ast_t*>> calls;

  // When not NULL, comparing this type gives false.
  ast_t* fail;
};

static bool type_same_env(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_same_tree(a, b);
}

static bool record_same(ast_t* a, ast_t* b, void* env)
{
  same_rec_t* r = (same_rec_t*)env;
  r->calls.push_back({a, b});

  if(a == r->fail)
    return false;

  return type_same_tree(a, b);
}

static void collect_visit(ast_t** typep, void* env)
{
  ((std::vector<ast_t*>*)env)->push_back(*typep);
}

// The types that the view context of `arrow` holds, in iterator order.
static std::vector<ast_t*> ctx_types(ast_t* arrow)
{
  std::vector<ast_t*> types;
  viewpoint_ctx_each_type(arrow, collect_visit, &types);
  return types;
}

// Two arrows have the same marks only when their view contexts have the same
// leaf, the same gates in the same order, and the same siblings in any order.
TEST_F(ViewpointContextTest, SameMarksComparesContexts)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B, t: T, s: String ref) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);

  for(auto& c : ctx_cases(type_of("a"), type_of("b"), type_of("s"),
    type_of("t")))
  {
    ast_t* x = arrow_with(arr, c.first);
    ast_t* y = arrow_with(arr, c.second);

    same_rec_t rec = {{}, NULL};
    EXPECT_EQ(c.equal, viewpoint_arrow_same_marks(x, y, record_same, &rec))
      << c.name;
    EXPECT_EQ(c.equal, viewpoint_arrow_same_marks(y, x, type_same_env, NULL))
      << c.name;

    // `same` is called once on each pair of types when the two contexts hold
    // them in one order.
    if(c.equal && !c.reordered)
    {
      std::vector<ast_t*> xs = ctx_types(x);
      std::vector<ast_t*> ys = ctx_types(y);
      std::vector<std::pair<ast_t*, ast_t*>> pairs;

      for(size_t i = 0; i < xs.size(); i++)
        pairs.push_back({xs[i], ys[i]});

      std::sort(pairs.begin(), pairs.end());
      std::sort(rec.calls.begin(), rec.calls.end());
      EXPECT_EQ(pairs, rec.calls) << c.name;
    }

    ast_free_unattached(y);
    ast_free_unattached(x);
  }

  // The result is what `same` gives for a sibling.
  ctx_spec_t spec = {true, type_of("a"), {{type_of("t"), {type_of("b")},
    false}}};
  ast_t* x = arrow_with(arr, spec);
  ast_t* y = arrow_with(arr, spec);

  same_rec_t fail = {{}, ctx_sib(x, 0, 0)};
  ASSERT_FALSE(viewpoint_arrow_same_marks(x, y, record_same, &fail));

  ast_free_unattached(y);
  ast_free_unattached(x);
}

// Structural comparisons of types compare view contexts. A comparison that
// ignores capabilities ignores the view context too.
TEST_F(ViewpointContextTest, StructuralEqualityComparesContexts)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B, s: String ref) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);

  ast_t* with_b = ast_dup(arr);
  ast_arrow_set_view_ctx(with_b, build_ctx(arr, type_of("a"),
    {{NULL, {type_of("b")}, false}}));

  ast_t* with_b2 = ast_dup(arr);
  ast_arrow_set_view_ctx(with_b2, build_ctx(arr, type_of("a"),
    {{NULL, {type_of("b")}, false}}));

  ast_t* with_s = ast_dup(arr);
  ast_arrow_set_view_ctx(with_s, build_ctx(arr, type_of("a"),
    {{NULL, {type_of("s")}, false}}));

  ASSERT_FALSE(type_same_tree(with_b, with_s));
  ASSERT_FALSE(type_written_same(with_b, with_s));
  ASSERT_FALSE(type_assume_same(with_b, with_s, true));
  ASSERT_TRUE(type_assume_same(with_b, with_s, false));

  ASSERT_TRUE(type_same_tree(with_b, with_b2));
  ASSERT_TRUE(type_written_same(with_b, with_b2));
  ASSERT_TRUE(type_assume_same(with_b, with_b2, true));
  ASSERT_TRUE(type_assume_same(with_b, with_b2, false));

  ast_free_unattached(with_s);
  ast_free_unattached(with_b2);
  ast_free_unattached(with_b);
}

// Two guards agree only when the arrows in their types have the same view
// contexts.
TEST_F(ViewpointContextTest, GuardAgreementComparesContexts)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "class Box[Y: Any #any]\n"

    "class C[T: Holder[A] #read, A: Any #any]\n"
    "  fun f(): U8 iftype A <: Box[T->A] => 1\n"
    "  fun f(): U8 => 0";

  TEST_COMPILE(src);

  ast_t* group = lookup_member("C", "f");
  ASSERT_ID(TK_METHODGROUP, group);
  ast_t* f = ast_childidx(group, 1);
  ast_t* guard = ast_childidx(f, 5);
  ASSERT_ID(TK_IFTYPEGUARD, guard);
  ast_t* tps = ast_childidx(f, 2);

  // The arrow in `Box`'s type arguments in guard `g`.
  auto guard_arrow = [](ast_t* g) {
    return ast_child(ast_childidx(ast_childidx(g, 1), 2));
  };

  ASSERT_ID(TK_ARROW, guard_arrow(guard));
  ast_t* u8 = ast_childidx(f, 4);
  ASSERT_ID(TK_NOMINAL, u8);
  ast_t* a_ref = ast_child(guard);
  ASSERT_ID(TK_TYPEPARAMREF, a_ref);

  ast_t* g1 = ast_dup(guard);
  ast_t* g2 = ast_dup(guard);
  ASSERT_EQ(GUARD_REL_YES, guard_matches_3val(g1, f, tps, g2, f, tps, &opt));

  ast_arrow_set_view_ctx(guard_arrow(g1),
    build_ctx(u8, NULL, {{NULL, {u8}, false}}));
  ast_arrow_set_view_ctx(guard_arrow(g2),
    build_ctx(u8, NULL, {{NULL, {a_ref}, false}}));
  ASSERT_EQ(GUARD_REL_NO, guard_matches_3val(g1, f, tps, g2, f, tps, &opt));

  ast_t* g3 = ast_dup(guard);
  ast_arrow_set_view_ctx(guard_arrow(g3),
    build_ctx(u8, NULL, {{NULL, {u8}, false}}));
  ASSERT_EQ(GUARD_REL_YES, guard_matches_3val(g1, f, tps, g3, f, tps, &opt));

  ast_free_unattached(g3);
  ast_free_unattached(g2);
  ast_free_unattached(g1);
}

// The subtype cache key of an arrow covers its view context.
TEST_F(ViewpointContextTest, CacheKeyCoversContext)
{
  const char* src =
    "interface Test\n"
    "  fun z(t_u32: U32, t_str: String, t_ref: String ref, t_val: String val)\n"
    "interface TestGeneric[A: Con #read]\n"
    "  fun z2(t_param: A, t_arrow: A^->String ref)";

  TEST_COMPILE(src);

  ast_t* t_arrow = type_of("t_arrow");
  ASSERT_ID(TK_ARROW, t_arrow);
  ast_t* t_param = type_of("t_param");
  ast_t* t_ref = type_of("t_ref");
  ast_t* t_val = type_of("t_val");
  ast_t* t_str = type_of("t_str");
  ast_t* t_u32 = type_of("t_u32");

  subtype_cache_value_t out;

  // `t_str` is `String val`, the same type as `t_val`, so it can't be one of
  // the four.
  for(auto& c : ctx_cases(t_param, t_ref, t_val, t_u32))
  {
    ast_t* x = arrow_with(t_arrow, c.first);
    ast_t* y = arrow_with(t_arrow, c.second);

    subtype_cache_clear();
    subtype_cache_insert(x, x, 0, true, false, CACHE_UNCONDITIONAL);

    // The key lists siblings in order. Another order only misses.
    EXPECT_EQ(c.equal && !c.reordered, subtype_cache_lookup(y, y, 0, &out))
      << c.name;

    ast_free_unattached(y);
    ast_free_unattached(x);
  }

  // Without the sibling count, these two keys would be the same sequence.
  ctx_spec_t sib_val_param = {true, NULL, {{NULL, {t_val, t_param}, false}}};
  ctx_spec_t sib_ref = {true, NULL, {{NULL, {t_ref}, false}}};
  ctx_spec_t sib_ref_param = {true, NULL, {{NULL, {t_ref, t_param}, false}}};
  ctx_spec_t sib_val = {true, NULL, {{NULL, {t_val}, false}}};

  ast_t* r1_raw = make_raw_arrow(t_param, t_str);
  ast_t* r1 = arrow_with(r1_raw, sib_val_param);
  ast_t* x_raw = make_raw_arrow(t_param, r1);
  ast_t* x = arrow_with(x_raw, sib_ref);

  ast_t* l1_raw = make_raw_arrow(t_param, t_param);
  ast_t* l1 = arrow_with(l1_raw, sib_val);
  ast_t* y_raw = make_raw_arrow(l1, t_str);
  ast_t* y = arrow_with(y_raw, sib_ref_param);

  subtype_cache_clear();
  subtype_cache_insert(x, x, 0, true, false, CACHE_UNCONDITIONAL);
  ASSERT_TRUE(subtype_cache_lookup(x, x, 0, &out));
  ASSERT_FALSE(subtype_cache_lookup(y, y, 0, &out));

  ast_free_unattached(y);
  ast_free_unattached(y_raw);
  ast_free_unattached(l1);
  ast_free_unattached(l1_raw);
  ast_free_unattached(x);
  ast_free_unattached(x_raw);
  ast_free_unattached(r1);
  ast_free_unattached(r1_raw);
}

// The tree hash covers the view context.
TEST_F(ViewpointContextTest, TreeHashCoversContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any, B: Any #any](arr: T->A, a: A,\n"
    "    b: B, t: T, s: String ref) => None";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);

  ctx_spec_t with_b = {true, type_of("a"), {{type_of("t"), {type_of("b")},
    false}}};
  ctx_spec_t with_s = {true, type_of("a"), {{type_of("t"), {type_of("s")},
    false}}};

  ast_t* x = arrow_with(arr, with_b);
  ast_t* x2 = arrow_with(arr, with_b);
  ast_t* y = arrow_with(arr, with_s);

  ASSERT_EQ(type_tree_hash(x), type_tree_hash(x2));
  ASSERT_NE(type_tree_hash(x), type_tree_hash(y));

  ast_free_unattached(y);
  ast_free_unattached(x2);
  ast_free_unattached(x);
}

// The tree hash covers the recorded changes to a type parameter's capability,
// also when the changes give the same capability.
TEST_F(ViewpointContextTest, TreeHashCoversRecordedChanges)
{
  const char* src =
    "interface Test\n"
    "  fun f[A: Any #any](a: A)";

  TEST_COMPILE(src);

  auto changed = [&](capentry_kind_t kind)
  {
    ast_t* t = ast_dup(type_of("a"));
    type_convert(t, kind, TK_BOX, TK_BOX, TK_NONE, TK_NONE, t);
    return t;
  };

  ast_t* x = changed(CAPENTRY_ALIAS);
  ast_t* x2 = changed(CAPENTRY_ALIAS);
  ast_t* y = changed(CAPENTRY_RECOVER);

  // Only the recorded change differs.
  ASSERT_EQ(type_cap(x), type_cap(y));
  ASSERT_EQ(type_eph(x), type_eph(y));
  ASSERT_TRUE(type_same_tree(x, x2));
  ASSERT_FALSE(type_same_tree(x, y));
  ASSERT_EQ(type_tree_hash(x), type_tree_hash(x2));
  ASSERT_NE(type_tree_hash(x), type_tree_hash(y));

  ast_free_unattached(y);
  ast_free_unattached(x2);
  ast_free_unattached(x);
}

// Reifying with arrows deferred substitutes the type arguments in every type
// in the view context, and leaves arrows in the context unreduced.
TEST_F(ViewpointContextTest, ReifyDeferredSubstitutesContext)
{
  const char* src =
    "class G[A: Any #any, B: Any #any]\n"
    "  fun g(ga: A, gb: B, gtb: this->B) => None\n"

    "primitive P\n"
    "  fun f(gu: G[U8, String ref]) => None";

  TEST_COMPILE(src);

  ast_t* gtb = type_of("gtb");
  ASSERT_ID(TK_ARROW, gtb);
  ast_t* gb = type_of("gb");
  ast_t* ref_node = ast_from(gb, TK_REF);
  ast_t* gate = make_raw_arrow(ref_node, gb);

  ast_t* copy = ast_dup(gtb);
  ast_arrow_set_view_ctx(copy, build_ctx(gtb, type_of("ga"),
    {{gate, {gb}, false}}));

  ast_t* typeparams = ast_childidx(lookup_type("G"), 1);
  ast_t* typeargs = ast_childidx(type_of("gu"), 2);
  ast_t* r = reify_defer_arrows(copy, typeparams, typeargs, &opt, true);

  ASSERT_ID(TK_ARROW, r);
  ASSERT_ID(TK_NOMINAL, ctx_leaf(r));
  ASSERT_STREQ("U8", ast_name(ast_childidx(ctx_leaf(r), 1)));

  ast_t* r_gate = ctx_gate(r, 0);
  ASSERT_ID(TK_ARROW, r_gate);
  ASSERT_ID(TK_REF, ast_child(r_gate));
  ASSERT_ID(TK_NOMINAL, ast_childidx(r_gate, 1));
  ASSERT_STREQ("String", ast_name(ast_childidx(ast_childidx(r_gate, 1), 1)));

  ast_t* sib = ctx_sib(r, 0, 0);
  ASSERT_ID(TK_NOMINAL, sib);
  ASSERT_STREQ("String", ast_name(ast_childidx(sib, 1)));
  ASSERT_EQ(TK_REF, type_cap(sib));

  ast_free_unattached(r);
  ast_free_unattached(copy);
  ast_free_unattached(gate);
  ast_free_unattached(ref_node);
}

// Reifying an arrow works out its downgrade again from its view context. A
// sibling that becomes non-sendable is recorded as TK_VIEWFORCED. One that
// becomes sendable is removed, and so is a segment that is then empty. An arrow
// whose left side can't be iso^ or trn^ never downgrades, so it keeps no
// context.
TEST_F(ViewpointContextTest, ReifyRebuildsContext)
{
  const char* src =
    "class G[A: Any #any, B: Any #any]\n"
    "  fun g[T: G[A, B] iso](ga: A, gb: B, gt: T^->B, gtb: this->B) => None\n"

    "primitive P\n"
    "  fun f[C: Any #any](gu: G[U8, C], gr: G[String ref, C], gc: G[C, C]) =>\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* gt = type_of("gt");
  ASSERT_ID(TK_ARROW, gt);
  ast_t* ctx = build_ctx(gt, NULL, {{NULL, {type_of("ga")}, false}});
  ast_t* copy = ast_dup(gt);
  ast_arrow_set_view_ctx(copy, ast_dup(ctx));
  ast_t* typeparams = ast_childidx(lookup_type("G"), 1);

  ast_t* u = reify(copy, typeparams, ast_childidx(type_of("gu"), 2), &opt,
    true);
  ASSERT_ID(TK_ARROW, u);
  ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(u));

  ast_t* r = reify(copy, typeparams, ast_childidx(type_of("gr"), 2), &opt,
    true);
  ASSERT_ID(TK_ARROW, r);
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(r));
  ASSERT_ID(TK_VIEWFORCED, ast_childidx(ast_childidx(ast_arrow_view_ctx(r), 1),
    1));

  ast_t* c = reify(copy, typeparams, ast_childidx(type_of("gc"), 2), &opt,
    true);
  ASSERT_ID(TK_ARROW, c);
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(c));
  ASSERT_ID(TK_TYPEPARAMREF, ctx_sib(c, 0, 0));
  ASSERT_STREQ("C", ast_name(ast_child(ctx_sib(c, 0, 0))));

  ast_t* this_copy = ast_dup(type_of("gtb"));
  ASSERT_ID(TK_ARROW, this_copy);
  ast_arrow_set_view_ctx(this_copy, ast_dup(ctx));
  ast_t* r_this = reify(this_copy, typeparams,
    ast_childidx(type_of("gr"), 2), &opt, true);
  ASSERT_ID(TK_ARROW, r_this);
  ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(r_this));

  ast_free_unattached(r_this);
  ast_free_unattached(this_copy);
  ast_free_unattached(c);
  ast_free_unattached(r);
  ast_free_unattached(u);
  ast_free_unattached(copy);
  ast_free_unattached(ctx);
}

// Splitting an arrow over a type parameter that appears only in its view
// context gives one arrow for each capability, and each arrow's downgrade
// follows from that capability.
TEST_F(ViewpointContextTest, TypeParamSplitSubstitutesContext)
{
  const char* src =
    "interface Named\n"
    "  fun m()\n"

    "class Origin\n"

    "type View[O: Origin #any, X] is O^->X\n"

    "primitive P\n"
    "  fun f[T: Origin #read, A: Named #read, B: Any #any](\n"
    "    arr: View[T->Origin trn, A], b: B)\n"
    "  =>\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* arr = typealias_unfold(type_of("arr"));
  ASSERT_ID(TK_ARROW, arr);
  ast_t* b = type_of("b");

  ast_t* copy = ast_dup(arr);
  ast_arrow_set_view_ctx(copy, build_ctx(arr, NULL, {{NULL, {b}, false}}));
  ASSERT_EQ(VIEWPOINT_DOWNGRADE_VARIES, viewpoint_arrow_downgrade(copy, &opt));

  ast_t* tuple = viewpoint_reifytypeparam(copy, b, &opt);
  ASSERT_ID(TK_TUPLETYPE, tuple);
  ASSERT_EQ(6, ast_childcount(tuple));

  // iso, trn, ref, val, box and tag, in this order.
  const bool non_sendable[] = {false, true, true, false, true, false};
  ast_t* elem = ast_child(tuple);

  for(bool downgrades : non_sendable)
  {
    ASSERT_ID(TK_ARROW, elem);
    ASSERT_EQ(downgrades ? VIEWPOINT_DOWNGRADE_ALWAYS :
      VIEWPOINT_DOWNGRADE_NEVER, viewpoint_arrow_downgrade(elem, &opt));
    ASSERT_EQ(downgrades, ast_arrow_view_ctx(elem) != NULL);
    elem = ast_sibling(elem);
  }

  viewpoint_reify_free(tuple, NULL);
  ast_free_unattached(copy);
  ast_free_unattached(arr);
}

// Replacing `this` reaches every type in the view context: a sibling viewed
// through `this` is non-sendable for ref and box, and sendable for val.
TEST_F(ViewpointContextTest, ReplaceThisReachesContext)
{
  const char* src =
    "interface Named\n"
    "  fun m()\n"

    "class G\n"
    "  fun g(gts: this->String ref) => None\n"

    "class Origin\n"

    "type View[O: Origin #any, X] is O^->X\n"

    "primitive P\n"
    "  fun f[T: Origin #read, A: Named #read](\n"
    "    arr: View[T->Origin trn, A]) => None";

  TEST_COMPILE(src);

  ast_t* arr = typealias_unfold(type_of("arr"));
  ASSERT_ID(TK_ARROW, arr);
  ast_t* gts = type_of("gts");
  ASSERT_ID(TK_ARROW, gts);

  ast_t* copy = ast_dup(arr);
  ast_arrow_set_view_ctx(copy, build_ctx(arr, NULL,
    {{gts, {gts}, false}}));

  const std::pair<token_id, viewpoint_downgrade_t> cases[] = {
    {TK_REF, VIEWPOINT_DOWNGRADE_ALWAYS},
    {TK_VAL, VIEWPOINT_DOWNGRADE_NEVER},
    {TK_BOX, VIEWPOINT_DOWNGRADE_ALWAYS}
  };

  for(auto& c : cases)
  {
    ast_t* with = ast_from(arr, c.first);
    ast_t* r = viewpoint_replacethis(copy, with, true, &opt);
    ASSERT_ID(TK_ARROW, r);
    ASSERT_EQ(c.second, viewpoint_arrow_downgrade(r, &opt));
    ast_free_unattached(r);
    ast_free_unattached(with);
  }

  ast_free_unattached(copy);
  ast_free_unattached(arr);
}

// Inside an iftype's then branch, the narrowed type parameter replaces the
// outer one in every type in the view context.
TEST_F(ViewpointContextTest, CurrentNarrowingReachesContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #read, A: Any #any](arr: T->A, a: A) =>\n"
    "    iftype A <: String ref then\n"
    "      let n: A = a\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_ID(TK_ARROW, arr);
  ast_t* a = type_of("a");
  ast_t* n_type = type_of("n");
  ASSERT_ID(TK_TYPEPARAMREF, n_type);
  ASSERT_NE(ast_data(a), ast_data(n_type));

  ast_t* n_let = ast_parent(n_type);
  ASSERT_ID(TK_LET, n_let);

  ast_t* iftype = n_let;
  while(ast_id(iftype) != TK_IFTYPE)
    iftype = ast_parent(iftype);

  ast_t* copy = ast_dup(arr);
  ast_arrow_set_view_ctx(copy, build_ctx(arr, a, {{arr, {a}, false}}));

  bool pushed = frame_push(&opt.check, ast_childidx(iftype, 2));
  ast_t* r = typeparam_current(&opt, copy, n_let);

  if(pushed)
    frame_pop(&opt.check);

  ASSERT_NE(copy, r);

  ast_t* held[] = {ctx_leaf(r), ast_childidx(ctx_gate(r, 0), 1),
    ctx_sib(r, 0, 0)};

  for(ast_t* type : held)
  {
    ASSERT_ID(TK_TYPEPARAMREF, type);
    ASSERT_EQ(ast_data(n_type), ast_data(type));
  }

  ast_free_unattached(r);
  ast_free_unattached(copy);
}

// Writing the type of a value for use outside an iftype decides the downgrade
// where the narrowing holds if a supertype replaces the type at the right end,
// so the written arrow has no view context then. Inside a type argument the
// context stays, with the outer type parameter in it.
TEST_F(ViewpointContextTest, WriteOutsideWritesContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "primitive P\n"
    "  fun f[T: Holder[A] #any, A: Any #any](a: A, t: T, ha: Holder[A]) =>\n"
    "    iftype A <: String ref then\n"
    "      let n: A = a\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);

  ast_t* a = type_of("a");
  ast_t* t = type_of("t");
  ast_t* n_type = type_of("n");
  ASSERT_ID(TK_TYPEPARAMREF, n_type);

  ast_t* iftype = ast_parent(n_type);
  while(ast_id(iftype) != TK_IFTYPE)
    iftype = ast_parent(iftype);

  ast_t* gate = make_raw_arrow(t, n_type);
  ast_t* arrow = make_raw_arrow(t, n_type);
  ast_arrow_set_view_ctx(arrow,
    build_ctx(n_type, n_type, {{gate, {n_type}, false}}));

  ast_t* r = typeparam_write_outside(arrow, iftype, NULL, &opt);
  ASSERT_NE((void*)NULL, r);
  ASSERT_ID(TK_ARROW, r);

  ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(r));

  ast_t* right = ast_childidx(r, 1);
  ASSERT_ID(TK_NOMINAL, right);
  ASSERT_STREQ("String", ast_name(ast_childidx(right, 1)));
  ASSERT_TRUE(ast_checkflag(right, AST_FLAG_SYNTHESIZED));

  ast_t* outer = typeparam_parent((ast_t*)ast_data(n_type));
  ASSERT_EQ(ast_data(a), outer);

  // A new arrow with the same context, put in as the type argument of
  // `Holder`. Its left side is `box`, because writing `Holder[T->A]` outside
  // the iftype fails even without a context.
  ast_t* box_node = ast_from(t, TK_BOX);
  ast_t* nested_arrow = make_raw_arrow(box_node, n_type);
  ast_arrow_set_view_ctx(nested_arrow,
    build_ctx(n_type, n_type, {{gate, {n_type}, false}}));

  ast_t* holder = ast_dup(type_of("ha"));
  ASSERT_ID(TK_NOMINAL, holder);
  ast_t* arg = ast_child(ast_childidx(holder, 2));
  ast_replace(&arg, nested_arrow);

  ast_t* r_holder = typeparam_write_outside(holder, iftype, NULL, &opt);
  ASSERT_NE((void*)NULL, r_holder);
  ASSERT_ID(TK_NOMINAL, r_holder);

  ast_t* r_arg = ast_child(ast_childidx(r_holder, 2));
  ASSERT_ID(TK_ARROW, r_arg);

  ast_t* nested[] = {ast_childidx(r_arg, 1), ctx_leaf(r_arg),
    ast_childidx(ctx_gate(r_arg, 0), 1), ctx_sib(r_arg, 0, 0)};

  for(ast_t* type : nested)
  {
    ASSERT_ID(TK_TYPEPARAMREF, type);
    ASSERT_EQ(outer, ast_data(type));
  }

  ast_free_unattached(r_holder);
  ast_free_unattached(holder);
  ast_free_unattached(box_node);
  ast_free_unattached(r);
  ast_free_unattached(arrow);
  ast_free_unattached(gate);
}

// An arrow whose sides name no type parameter and no `this` still depends on
// one that its view context names.
TEST_F(ViewpointContextTest, DependencyWalkersSeeContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "class G[A: Any #any, B: Any #any]\n"
    "  fun g(gtb: this->B) => None\n"

    "primitive P\n"
    "  fun f[B: Any #any](b: B, h: Holder[U8] iso, s: String ref) => None";

  TEST_COMPILE(src);

  ast_t* b = type_of("b");
  ast_t* gtb = type_of("gtb");
  ast_t* typeparams = ast_childidx(lookup_member("P", "f"), 2);
  ASSERT_ID(TK_TYPEPARAMS, typeparams);

  ast_t* h_eph = consume_type(type_of("h"), TK_NONE, true, NULL, &opt);
  ASSERT_NE((void*)NULL, h_eph);
  ast_t* closed = make_raw_arrow(h_eph, type_of("s"));

  ASSERT_FALSE(type_has_typeparamref(closed));
  ASSERT_FALSE(type_contains_thistype(closed));
  ASSERT_FALSE(type_mentions_typeparams(closed, typeparams));

  // `type` in the leaf, in a gate, and in a sibling.
  auto arrows_holding = [&](ast_t* type) {
    std::vector<ast_t*> arrows;
    arrows.push_back(arrow_with(closed, {true, type, {}}));
    arrows.push_back(arrow_with(closed, {true, NULL,
      {{NULL, {type_of("s")}, false}, {type, {}, true}}}));
    arrows.push_back(arrow_with(closed, {true, NULL,
      {{NULL, {type}, false}}}));
    return arrows;
  };

  for(ast_t* x : arrows_holding(b))
  {
    EXPECT_TRUE(type_has_typeparamref(x));
    EXPECT_TRUE(type_mentions_typeparams(x, typeparams));
    ast_free_unattached(x);
  }

  for(ast_t* x : arrows_holding(gtb))
  {
    EXPECT_TRUE(type_contains_thistype(x));
    ast_free_unattached(x);
  }

  ast_free_unattached(closed);
  ast_free_unattached(h_eph);
}

// A guard clause whose two sides are closed is decided by one subtype check.
// `HasBar` isn't a subtype of `HasFoo`, but the rules for open clauses don't
// refute an interface against another one, so a view context that names a type
// parameter leaves the clause undecided.
TEST_F(ViewpointContextTest, ClosedCheckNeedsClosedContext)
{
  const char* src =
    "interface HasBar\n"
    "  fun bar(): U8\n"

    "interface HasFoo\n"
    "  fun foo(): U8\n"

    "primitive P\n"
    "  fun f[B: Any #any](b: B, h: HasBar ref, hf: HasFoo ref) => None";

  TEST_COMPILE(src);

  ast_t* h = type_of("h");
  ast_t* closed = make_raw_arrow(h, type_of("hf"));
  ast_t* open = arrow_with(closed, {true, NULL,
    {{NULL, {type_of("b")}, false}}});

  // An iftype clause `h <: super`.
  auto eval = [&](ast_t* super) {
    ast_t* clause = ast_from(h, TK_IFTYPEGUARD);
    ast_append(clause, ast_dup(h));
    ast_append(clause, ast_dup(super));
    iftype_eval_t r = guard_eval(clause, NULL, &opt);
    ast_free_unattached(clause);
    return r;
  };

  ASSERT_EQ(IFTYPE_FALSE, eval(closed));
  ASSERT_EQ(IFTYPE_UNDECIDED, eval(open));

  // A view context whose types are all closed leaves the arrow closed.
  ast_t* closed_ctx = arrow_with(closed, {true, NULL, {{NULL, {h}, false}}});
  ASSERT_EQ(IFTYPE_FALSE, eval(closed_ctx));

  ast_free_unattached(closed_ctx);
  ast_free_unattached(open);
  ast_free_unattached(closed);
}

// Unfolding a type alias keeps the view context of an arrow in its type
// arguments, whether the unfold reduces arrows or defers them.
TEST_F(ViewpointContextTest, AliasUnfoldKeepsContext)
{
  const char* src =
    "class Holder[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"

    "type Opt[Y: Any #any*] is (Y | None)\n"

    "interface Source[Z: Any #any*]\n"
    "  fun box get(): Z\n"

    "primitive P\n"
    "  fun f[T: Holder[A] iso, A: Any #any](s: Source[Opt[T^->A]]) => None";

  TEST_COMPILE(src);

  ast_t* s = type_of("s");
  ASSERT_ID(TK_NOMINAL, s);
  ast_t* o = ast_child(ast_childidx(s, 2));
  ASSERT_ID(TK_TYPEALIASREF, o);

  ast_t* copy = ast_dup(o);
  ast_t* arg = ast_child(ast_childidx(copy, 1));
  ASSERT_ID(TK_ARROW, arg);
  ast_arrow_set_view_ctx(arg, build_ctx(arg, NULL,
    {{NULL, {ast_childidx(arg, 1)}, false}}));
  ast_t* ctx = ast_arrow_view_ctx(arg);

  // The member of `union_type` that is an arrow, or NULL.
  auto arrow_member = [](ast_t* union_type) -> ast_t* {
    for(ast_t* m = ast_child(union_type); m != NULL; m = ast_sibling(m))
    {
      if(ast_id(m) == TK_ARROW)
        return m;
    }

    return NULL;
  };

  ast_t* unfolded = typealias_unfold(copy);
  ASSERT_ID(TK_UNIONTYPE, unfolded);
  ast_t* member = arrow_member(unfolded);
  ASSERT_NE((void*)NULL, member);
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(member));
  ASSERT_TRUE(type_same_tree(ctx, ast_arrow_view_ctx(member)));

  ast_t* deferred = typealias_unfold_defer_arrows(copy);
  ASSERT_ID(TK_UNIONTYPE, deferred);
  member = arrow_member(deferred);
  ASSERT_NE((void*)NULL, member);
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(member));
  ASSERT_TRUE(type_same_tree(ctx, ast_arrow_view_ctx(member)));

  ast_free_unattached(deferred);
  ast_free_unattached(unfolded);
  ast_free_unattached(copy);
}

TEST_F(ViewpointContextTest, GuardThisPoolIsolateRemapsViewCtx)
{
  const char* src =
    "class R\n"
    "class Box\n"
    "  fun box f(x: this->R ref, y: this->R iso) => None";

  TEST_COMPILE(src);

  ast_t* x = type_of("x");
  ast_t* y = type_of("y");
  ASSERT_ID(TK_ARROW, x);
  ASSERT_ID(TK_ARROW, y);

  guard_this_pool_t pool;
  guard_this_pool_init(&pool, x);

  // Isolate two distinct frames so `a` uses `$this$0` and `b` uses `$this$1`.
  ast_t* a = ast_dup(x);
  ASSERT_TRUE(guard_this_pool_isolate(&pool, &a, NULL, &opt));
  ast_t* b = ast_dup(y);
  ASSERT_TRUE(guard_this_pool_isolate(&pool, &a, &b, &opt));

  ast_t* p0 = (ast_t*)ast_data(ast_child(a));
  ast_t* p1 = (ast_t*)ast_data(ast_child(b));
  ASSERT_ID(TK_TYPEPARAM, p0);
  ASSERT_ID(TK_TYPEPARAM, p1);
  ASSERT_NE(p0, p1);

  // Swap `$this$1` before `$this$0` inside TK_VIEWCTX: canonicalization maps
  // `$this$1 -> $this$0` and `$this$0 -> $this$1`. Visiting TK_VIEWCTX twice
  // would apply the transposition a second time and undo the swap.
  ast_t* swapped = ast_dup(b);
  ast_t* ctx = build_ctx(swapped, b, {{a, {a}, false}});
  ast_arrow_set_view_ctx(swapped, ctx);

  ASSERT_TRUE(guard_this_pool_isolate(&pool, &swapped, NULL, &opt));
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(swapped));

  ast_t* leaf = ctx_leaf(swapped);
  ast_t* seg = ast_sibling(leaf);
  ast_t* gate = ast_child(seg);
  ast_t* sib = ast_child(ast_sibling(gate));

  ASSERT_EQ(p0, (ast_t*)ast_data(ast_child(swapped)));
  ASSERT_EQ(p0, (ast_t*)ast_data(ast_child(leaf)));
  ASSERT_EQ(p1, (ast_t*)ast_data(ast_child(gate)));
  ASSERT_EQ(p1, (ast_t*)ast_data(ast_child(sib)));

  ast_free_unattached(swapped);
  ast_free_unattached(b);
  ast_free_unattached(a);
  guard_this_pool_destroy(&pool);
}

TEST_F(ViewpointContextTest, GuardThisPoolIsolateRejectsUnisolatableViewCtx)
{
  const char* src =
    "class R\n"
    "class Wrap[X: Any #any]\n"
    "class Box\n"
    "  fun box f[A: Wrap[this->R ref] ref](x: this->R ref, a: A) => None";

  TEST_COMPILE(src);

  ast_t* x = type_of("x");
  ast_t* a = type_of("a");
  ASSERT_ID(TK_ARROW, x);
  ASSERT_ID(TK_TYPEPARAMREF, a);

  guard_this_pool_t pool;
  guard_this_pool_init(&pool, x);

  ast_t* arr = ast_dup(x);
  ast_arrow_set_view_ctx(arr, build_ctx(arr, a, {{NULL, {a}, false}}));
  ASSERT_FALSE(guard_this_pool_isolate(&pool, &arr, NULL, &opt));
  ASSERT_EQ((void*)NULL, arr);

  guard_this_pool_destroy(&pool);
}
