#include <gtest/gtest.h>
#include <platform.h>

#include <reach/reach.h>

#include "util.h"

#include <ctype.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <vector>

// Compares the specialization or `iftype` branch that ponyc selects for each
// call with a truth table of capabilities. A wrong selection gives no compile
// error.

struct constraint_t
{
  const char* cap;
  std::vector<std::string> members;

  // Whether a `!` or a `^` changes one of the members.
  bool modifiers_matter;
};

static void PrintTo(const constraint_t& constraint, std::ostream* out)
{
  *out << constraint.cap;
}

struct form_t
{
  const char* text;
  std::string (*apply)(const std::string& cap);
};

static void PrintTo(const form_t& form, std::ostream* out)
{
  *out << form.text;
}

// The two guards of a guard_pair_t. F is its form `first` and S is its form
// `second`. A call selects the first guard if both hold.
enum shape_t
{
  // First F <: Z in a primitive, then S <: Z in a trait that it inherits.
  INHERITED,
  // First F <: Z, then S <: Z, in one primitive.
  SAME_TYPE,
  // First Z <: F, then S <: Z, in one primitive.
  Z_ON_THE_LEFT,
  // First `F <: Z and A <: C #send`, then S <: Z, in one primitive.
  FIRST_HAS_TWO_CLAUSES,
  // First F <: Z, then `S <: Z and A <: C #send`, in one primitive.
  SECOND_HAS_TWO_CLAUSES
};

const char* const shape_names[] = {"inherited", "same type", "Z on the left",
  "first has two clauses", "second has two clauses"};

struct guard_pair_t
{
  shape_t shape;
  const constraint_t* a;
  const constraint_t* z;
  const form_t* first;
  const form_t* second;
};

static void PrintTo(const guard_pair_t& p, std::ostream* out)
{
  *out << shape_names[p.shape] << ", A: " << p.a->cap << ", Z: " << p.z->cap <<
    ", " << p.first->text << " then " << p.second->text;
}

// The name of a test: what PrintTo gives, where `!` is an a, `^` is a c and `*`
// is an s. A name can only have letters, digits and underscores.
struct case_name
{
  template<typename P>
  std::string operator()(const testing::TestParamInfo<P>& info) const
  {
    std::string name;

    for(char c : testing::PrintToString(info.param))
    {
      if(isalnum((unsigned char)c))
        name += c;
      else if((c == '!') || (c == '^') || (c == '*'))
        name += (c == '!') ? 'a' : (c == '^') ? 'c' : 's';
      else if(!name.empty() && (name.back() != '_'))
        name += '_';
    }

    return name;
  }
};

const constraint_t constraints[] =
{
  {"#any*", {"iso^", "iso", "trn^", "trn", "ref", "val", "box", "tag"}, true},
  {"#send*", {"iso^", "iso", "val", "tag"}, true},
  {"#any", {"iso", "trn", "ref", "val", "box", "tag"}, true},
  {"#send", {"iso", "val", "tag"}, true},
  {"iso", {"iso"}, true},
  {"trn", {"trn"}, true},
  {"#read", {"ref", "val", "box"}, false},
  {"box", {"box"}, false},
  {"tag", {"tag"}, false}
};

// What a `!` does to a capability.
static std::string alias(const std::string& cap)
{
  if(cap == "iso^")
    return "iso";

  if(cap == "trn^")
    return "trn";

  if(cap == "iso")
    return "tag";

  if(cap == "trn")
    return "box";

  return cap;
}

// What a `^` does to a capability.
static std::string consume(const std::string& cap)
{
  return ((cap == "iso") || (cap == "trn")) ? cap + "^" : cap;
}

const form_t forms[] =
{
  {"A", [](const std::string& c) { return c; }},
  {"A!", [](const std::string& c) { return alias(c); }},
  {"A^", [](const std::string& c) { return consume(c); }},
  {"Id[A!]!", [](const std::string& c) { return alias(alias(c)); }},
  {"Id[A!]^", [](const std::string& c) { return consume(alias(c)); }},
  {"Id[A^]!", [](const std::string& c) { return alias(consume(c)); }}
};

// The cases to run. A test takes several times as long with a sanitizer, so a
// sanitizer build runs one case in 17. 17 doesn't divide the length of any list
// that the cases combine, so the ones it runs vary in all of them.
template<typename P>
static std::vector<P> to_run(const std::vector<P>& cases)
{
#ifdef PONY_SANITIZER
  std::vector<P> some;

  for(size_t i = 0; i < cases.size(); i += 17)
    some.push_back(cases[i]);

  return some;
#else
  return cases;
#endif
}

// Whether to test `form` of a type parameter with the constraint `a`. Where no
// modifier changes a capability, the forms without a `^` are enough.
static bool is_useful(const constraint_t& a, const form_t& form)
{
  return a.modifiers_matter || (strchr(form.text, '^') == NULL);
}

// Whether `c` is anything but iso or trn alone. #any and #any* have both.
static bool isnt_only_iso_or_trn(const constraint_t& c)
{
  return (c.members.size() > 1) || !c.modifiers_matter;
}

static std::vector<guard_pair_t> guard_pairs()
{
  std::vector<guard_pair_t> pairs;

  for(shape_t shape : {INHERITED, SAME_TYPE, Z_ON_THE_LEFT,
    FIRST_HAS_TWO_CLAUSES, SECOND_HAS_TWO_CLAUSES})
  {
    for(const constraint_t& a : constraints)
    {
      // A <: C #send always holds for an iso, and never for a trn.
      if(!isnt_only_iso_or_trn(a) && ((shape == FIRST_HAS_TWO_CLAUSES) ||
        (shape == SECOND_HAS_TWO_CLAUSES)))
        continue;

      for(const constraint_t& z : constraints)
      {
        for(const form_t& first : forms)
        {
          for(const form_t& second : forms)
          {
            if(isnt_only_iso_or_trn(z) && is_useful(a, first) &&
              is_useful(a, second))
              pairs.push_back({shape, &a, &z, &first, &second});
          }
        }
      }
    }
  }

  return pairs;
}

// The specialization for a call, by the U64 that it returns.
enum { DEFAULT = 0, FIRST = 1, SECOND = 2, THIRD = 3 };

static bool is_read(const std::string& cap)
{
  return (cap == "ref") || (cap == "val") || (cap == "box");
}

static bool is_send(const std::string& cap)
{
  return (cap == "iso") || (cap == "val") || (cap == "tag");
}

// A clause with Z holds if both sides have the same capability. The clause
// A <: C #send holds if A is an iso, val or tag.
static bool first_holds(const guard_pair_t& p, const std::string& z,
  const std::string& a)
{
  return (p.first->apply(a) == z) &&
    ((p.shape != FIRST_HAS_TWO_CLAUSES) || is_send(a));
}

static bool second_holds(const guard_pair_t& p, const std::string& z,
  const std::string& a)
{
  return (p.second->apply(a) == z) &&
    ((p.shape != SECOND_HAS_TWO_CLAUSES) || is_send(a));
}

static uint64_t expected(const guard_pair_t& p, const std::string& z,
  const std::string& a)
{
  return first_holds(p, z, a) ? FIRST : second_holds(p, z, a) ? SECOND :
    DEFAULT;
}

static std::string source(const guard_pair_t& p)
{
  std::string head = std::string("  fun f[Z: C ") + p.z->cap + ", A: C " +
    p.a->cap + "](): U64 ";
  std::string fallback = head + "=> 0\n";
  std::string first = head + "iftype " + ((p.shape == Z_ON_THE_LEFT) ?
    std::string("Z <: ") + p.first->text : p.first->text +
    std::string(" <: Z")) + ((p.shape == FIRST_HAS_TWO_CLAUSES) ?
    " and A <: C #send" : "") + " => 1\n";
  std::string second = head + "iftype " + p.second->text + " <: Z" +
    ((p.shape == SECOND_HAS_TWO_CLAUSES) ? " and A <: C #send" : "") +
    " => 2\n";
  std::string src = "class C\ntype Id[X: Any #any*] is X\n";

  if(p.shape == INHERITED)
    src += "trait val T\n" + fallback + second + "primitive P is T\n" + first;
  else
    src += "primitive P\n" + fallback + first + second;

  src += "actor Main\n  new create(env: Env) =>\n";

  for(const std::string& z : p.z->members)
  {
    for(const std::string& a : p.a->members)
      src += "    P.f[C " + z + ", C " + a + "]()\n";
  }

  return src;
}

class GuardOracleBase : public PassTest
{
protected:
  // A guard, on the first line of the source that has `text`.
  struct guard_line_t
  {
    const char* text;
    // Whether it holds in any call.
    bool holds;
    // Whether ponyc can report it as unreachable: in each call where it holds,
    // one of the guards before it does too. Those can be in the primitive that
    // inherits this one. But if the two hold in the same calls, the guard of
    // the primitive replaces the inherited one, and that's no error.
    bool unreachable;
  };

  // Check that each error is right. ponyc rejects some guards that never hold
  // (ponylang/ponyc#8002). That error can be for the declaration of a type
  // parameter, and then it doesn't show which guard it is about.
  void check_errors(const std::string& src,
    const std::vector<guard_line_t>& guards)
  {
    errormsg_t* error = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, error);
    size_t holds = std::count_if(guards.begin(), guards.end(),
      [](const guard_line_t& g) { return g.holds; });

    for(; error != NULL; error = error->next)
    {
      const guard_line_t* guard = NULL;

      for(const guard_line_t& g : guards)
      {
        size_t end = src.find(g.text);
        ASSERT_NE(std::string::npos, end);

        if(error->line ==
          (size_t)std::count(src.begin(), src.begin() + end, '\n') + 1)
          guard = &g;
      }

      if(strcmp(error->msg, "type parameter constraint has no valid capability")
        == 0)
      {
        if(guard != NULL)
          EXPECT_FALSE(guard->holds) << error->line;
        else
          EXPECT_EQ((size_t)0, holds) << error->line;
      } else {
        EXPECT_TRUE((strcmp(error->msg, "specialization is unreachable because "
          "a previous guard matches all the same types") == 0) ||
          (strcmp(error->msg, "specialization is unreachable because previous "
          "guards together match all the same types") == 0)) << error->msg;
        EXPECT_TRUE((guard != NULL) && guard->unreachable) << error->line;
      }
    }
  }

  static ast_t* first_int(ast_t* ast)
  {
    if((ast == NULL) || (ast_id(ast) == TK_INT))
      return ast;

    for(ast_t* child = ast_child(ast); child != NULL;
      child = ast_sibling(child))
    {
      ast_t* found = first_int(child);

      if(found != NULL)
        return found;
    }

    return NULL;
  }

  // The capability of the type argument at `index`, which is a C.
  std::string typearg_cap(ast_t* typeargs, size_t index)
  {
    std::string type = ast_print_type(ast_childidx(typeargs, index),
      opt.strtab);
    return type.substr(type.find(' ') + 1);
  }

  // Check the reached instantiations of f in the primitive `owner`. Each one
  // has to be the specialization that `expect` gives for the two type arguments
  // of f, or of `owner` if f has none. `calls` is the number of different pairs
  // of type arguments that they have to have.
  void check_calls(size_t calls, std::function<uint64_t(const std::string&,
    const std::string&)> expect, const char* owner = "P")
  {
    std::set<std::string> checked;
    size_t i = HASHMAP_BEGIN;
    reach_type_t* t;

    while((t = reach_types_next(&compile->reach->types, &i)) != NULL)
    {
      if((ast_id(t->ast) != TK_NOMINAL) ||
        (std::string(ast_name(ast_childidx(t->ast, 1))) != owner))
        continue;

      size_t j = HASHMAP_BEGIN;
      reach_method_name_t* n;

      while((n = reach_method_names_next(&t->methods, &j)) != NULL)
      {
        if(std::string(n->name) != "f")
          continue;

        size_t k = HASHMAP_BEGIN;
        reach_method_t* m;

        while((m = reach_methods_next(&n->r_methods, &k)) != NULL)
        {
          ast_t* typeargs = (m->typeargs != NULL) ? m->typeargs :
            ast_childidx(t->ast, 2);
          std::string x = typearg_cap(typeargs, 0);
          std::string y = typearg_cap(typeargs, 1);
          ast_t* result = first_int(ast_childidx(m->fun->ast, 7));
          ASSERT_NE((void*)NULL, result);
          EXPECT_EQ(expect(x, y), ast_int(result)->low)
            << "f[C " << x << ", C " << y << "]";
          checked.insert(x + " " + y);
        }
      }
    }

    EXPECT_EQ(calls, checked.size());
  }
};

class GuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<guard_pair_t>
{};

TEST_P(GuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const guard_pair_t& p = GetParam();
  std::string src = source(p);
  SCOPED_TRACE(src);
  bool first_holds_once = false;
  bool second_holds_once = false;
  bool second_needed = false;
  bool same = true;

  for(const std::string& z : p.z->members)
  {
    for(const std::string& a : p.a->members)
    {
      first_holds_once |= first_holds(p, z, a);
      second_holds_once |= second_holds(p, z, a);
      same &= first_holds(p, z, a) == second_holds(p, z, a);
      second_needed |= expected(p, z, a) == SECOND;
    }
  }

  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
  {
    // In one type, a guard that holds only where the first one does is an
    // error.
    if((p.shape != INHERITED) && second_holds_once)
    {
      EXPECT_TRUE(second_needed) << "no error for an unreachable guard";
    }

    DO(check_calls(p.z->members.size() * p.a->members.size(),
      [&p](const std::string& z, const std::string& a)
      {
        return expected(p, z, a);
      }));
    return;
  }

  DO(check_errors(src, {{" => 1\n", first_holds_once, false},
    {" => 2\n", second_holds_once,
      !second_needed && ((p.shape != INHERITED) || !same)}}));
}

INSTANTIATE_TEST_SUITE_P(Pairs, GuardOracleTest,
  testing::ValuesIn(to_run(guard_pairs())), case_name());

// The guards `form` <: C cap_a and B <: C cap_b in one primitive. `bound`, a
// form of A, is the constraint of B. If `one_guard`, they are the clauses of
// one guard with an `and`, in a trait that the primitive inherits.
struct related_guard_t
{
  bool one_guard;
  const form_t* bound;
  const constraint_t* a;
  const form_t* form;
  const char* cap_a;
  const char* cap_b;
};

static void PrintTo(const related_guard_t& p, std::ostream* out)
{
  *out << (p.one_guard ? "one guard" : "two guards") << ", A: " << p.a->cap <<
    ", B: " << p.bound->text << ", " << p.form->text << " " << p.cap_a <<
    " and B " << p.cap_b;
}

static std::vector<related_guard_t> related_guards()
{
  const char* caps[] = {"iso", "trn", "ref", "val", "box", "tag"};
  std::vector<related_guard_t> guards;

  // The constraints of B: A, A! and Id[A!]!.
  for(const form_t* bound : {&forms[0], &forms[1], &forms[3]})
  {
    for(const constraint_t& a : constraints)
    {
      for(const form_t& form : forms)
      {
        if(!is_useful(a, form))
          continue;

        for(const char* cap_a : caps)
        {
          for(const char* cap_b : caps)
          {
            bool a_holds = false;
            bool b_holds = false;

            for(const std::string& member : a.members)
            {
              a_holds |= form.apply(member) == cap_a;
              b_holds |= bound->apply(member) == cap_b;
            }

            if(!a_holds || !b_holds)
              continue;

            guards.push_back({false, bound, &a, &form, cap_a, cap_b});
            guards.push_back({true, bound, &a, &form, cap_a, cap_b});
          }
        }
      }
    }
  }

  return guards;
}

class RelatedGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<related_guard_t>
{};

TEST_P(RelatedGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const related_guard_t& p = GetParam();
  auto expect = [&p](const std::string& a, const std::string& b) -> uint64_t
  {
    bool a_holds = p.form->apply(a) == p.cap_a;
    bool b_holds = b == p.cap_b;

    if(p.one_guard)
      return (a_holds && b_holds) ? FIRST : DEFAULT;

    return a_holds ? FIRST : b_holds ? SECOND : DEFAULT;
  };

  std::string head = std::string("  fun f[A: C ") + p.a->cap +
    ", B: " + p.bound->text + "](): U64 ";
  std::string on_a = p.form->text + std::string(" <: C ") + p.cap_a;
  std::string on_b = std::string("B <: C ") + p.cap_b;
  std::string src = "class C\ntype Id[X: Any #any*] is X\n";

  if(p.one_guard)
    src += "trait val T\n" + head + "=> 0\n" + head + "iftype " + on_a +
      " and " + on_b + " => 1\nprimitive P is T\n";
  else
    src += "primitive P\n" + head + "=> 0\n" + head + "iftype " + on_a +
      " => 1\n" + head + "iftype " + on_b + " => 2\n";

  src += "actor Main\n  new create(env: Env) =>\n";
  bool first_selected = false;
  bool second_selected = false;

  // The type argument of B is the one that its constraint gives.
  for(const std::string& a : p.a->members)
  {
    std::string b = p.bound->apply(a);
    src += "    P.f[C " + a + ", C " + b + "]()\n";
    first_selected |= expect(a, b) == FIRST;
    second_selected |= expect(a, b) == SECOND;
  }

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
  {
    if(!p.one_guard)
    {
      EXPECT_TRUE(second_selected) << "no error for an unreachable guard";
    }

    DO(check_calls(p.a->members.size(), expect));
    return;
  }

  if(p.one_guard)
  {
    DO(check_errors(src, {{" => 1\n", first_selected, false}}));
    return;
  }

  DO(check_errors(src, {{" => 1\n", true, false},
    {" => 2\n", true, !second_selected}}));
}

INSTANTIATE_TEST_SUITE_P(Guards, RelatedGuardOracleTest,
  testing::ValuesIn(to_run(related_guards())), case_name());

// The guard `form` <: B, or B <: `form` if `on_b`, where `bound`, a form of A,
// is the constraint of B. If `inherited`, a trait has the methods.
struct bound_guard_t
{
  bool inherited;
  bool on_b;
  const form_t* bound;
  const constraint_t* a;
  const form_t* form;
};

static void PrintTo(const bound_guard_t& p, std::ostream* out)
{
  *out << (p.inherited ? "inherited" : "same type") << ", A: " << p.a->cap <<
    ", B: " << p.bound->text << ", ";

  if(p.on_b)
    *out << "B then " << p.form->text;
  else
    *out << p.form->text << " then B";
}

static std::vector<bound_guard_t> bound_guards()
{
  std::vector<bound_guard_t> guards;

  // The constraints of B: A and A!. With an alias there, `A <: B` is an error.
  // See ponylang/ponyc#9106.
  for(const form_t* bound : {&forms[0], &forms[1]})
  {
    for(const constraint_t& a : constraints)
    {
      for(const form_t& form : forms)
      {
        if(!is_useful(a, form))
          continue;

        for(bool inherited : {false, true})
        {
          for(bool on_b : {false, true})
            guards.push_back({inherited, on_b, bound, &a, &form});
        }
      }
    }
  }

  return guards;
}

class BoundGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<bound_guard_t>
{};

TEST_P(BoundGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const bound_guard_t& p = GetParam();
  auto expect = [&p](const std::string& a, const std::string& b) -> uint64_t
  {
    return (p.form->apply(a) == b) ? FIRST : DEFAULT;
  };

  std::string head = std::string("  fun f[A: C ") + p.a->cap +
    ", B: " + p.bound->text + "](): U64 ";
  std::string guard = p.on_b ? (std::string("B <: ") + p.form->text) :
    (p.form->text + std::string(" <: B"));
  std::string src = std::string("class C\ntype Id[X: Any #any*] is X\n") +
    (p.inherited ? "trait val T\n" : "primitive P\n") + head + "=> 0\n" +
    head + "iftype " + guard + " => 1\n" +
    (p.inherited ? "primitive P is T\n" : "") +
    "actor Main\n  new create(env: Env) =>\n";
  bool holds = false;

  // The type argument of B is the one that its constraint gives.
  for(const std::string& a : p.a->members)
  {
    std::string b = p.bound->apply(a);
    src += "    P.f[C " + a + ", C " + b + "]()\n";
    holds |= expect(a, b) == FIRST;
  }

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
    DO(check_calls(p.a->members.size(), expect));
  else
    DO(check_errors(src, {{" => 1\n", holds, false}}));
}

INSTANTIATE_TEST_SUITE_P(Bounds, BoundGuardOracleTest,
  testing::ValuesIn(to_run(bound_guards())), case_name());

// The guards F <: Z and S <: Z, and then `F <: Z or G <: Z`, in one primitive,
// where F, S and G are forms of A.
struct or_guard_t
{
  const constraint_t* a;
  const constraint_t* z;
  const form_t* first;
  const form_t* second;
  const form_t* other;
};

static void PrintTo(const or_guard_t& p, std::ostream* out)
{
  *out << "A: " << p.a->cap << ", Z: " << p.z->cap << ", " << p.first->text <<
    " then " << p.second->text << " then " << p.first->text << " or " <<
    p.other->text;
}

static uint64_t or_guard_selected(const or_guard_t& p, const std::string& z,
  const std::string& a)
{
  return (p.first->apply(a) == z) ? FIRST : (p.second->apply(a) == z) ? SECOND :
    (p.other->apply(a) == z) ? THIRD : DEFAULT;
}

static std::vector<or_guard_t> or_guards()
{
  std::vector<or_guard_t> guards;

  for(const constraint_t& a : constraints)
  {
    if((strcmp(a.cap, "#any*") != 0) && (strcmp(a.cap, "#send*") != 0))
      continue;

    for(const constraint_t& z : constraints)
    {
      if((strcmp(z.cap, "#any*") != 0) && (strcmp(z.cap, "tag") != 0))
        continue;

      for(const form_t& first : forms)
      {
        for(const form_t& second : forms)
        {
          for(const form_t& other : forms)
          {
            or_guard_t guard = {&a, &z, &first, &second, &other};
            bool first_selected = false;
            bool second_selected = false;
            bool other_holds = false;

            for(const std::string& zc : z.members)
            {
              for(const std::string& ac : a.members)
              {
                uint64_t selected = or_guard_selected(guard, zc, ac);
                first_selected |= selected == FIRST;
                second_selected |= selected == SECOND;
                other_holds |= other.apply(ac) == zc;
              }
            }

            // GuardOracleTest has the other mistakes in two guards.
            if(first_selected && second_selected && other_holds)
              guards.push_back(guard);
          }
        }
      }
    }
  }

  return guards;
}

class OrGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<or_guard_t>
{};

TEST_P(OrGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const or_guard_t& p = GetParam();
  std::string head = std::string("  fun f[Z: C ") + p.z->cap + ", A: C " +
    p.a->cap + "](): U64 ";
  std::string first = p.first->text;
  std::string src = "class C\ntype Id[X: Any #any*] is X\nprimitive P\n" +
    head + "=> 0\n" + head + "iftype " + first + " <: Z => 1\n" + head +
    "iftype " + p.second->text + " <: Z => 2\n" + head + "iftype " + first +
    " <: Z or " + p.other->text + " <: Z => 3\n"
    "actor Main\n  new create(env: Env) =>\n";
  bool first_covers = true;
  bool second_covers = true;

  for(const std::string& z : p.z->members)
  {
    for(const std::string& a : p.a->members)
    {
      src += "    P.f[C " + z + ", C " + a + "]()\n";

      if(p.other->apply(a) == z)
      {
        first_covers &= p.first->apply(a) == z;
        second_covers &= p.second->apply(a) == z;
      }
    }
  }

  // The first guard covers `F <: Z`. One guard alone has to cover the other
  // alternative (Guard coverage in
  // design/language/iftype-and-specializations.md).
  bool covered = first_covers || second_covers;

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
  {
    EXPECT_FALSE(covered) << "no error for an unreachable guard";
    DO(check_calls(p.z->members.size() * p.a->members.size(),
      [&p](const std::string& z, const std::string& a)
      {
        return or_guard_selected(p, z, a);
      }));
    return;
  }

  DO(check_errors(src, {{" => 1\n", true, false}, {" => 2\n", true, false},
    {" => 3\n", true, covered}}));
}

INSTANTIATE_TEST_SUITE_P(Guards, OrGuardOracleTest,
  testing::ValuesIn(to_run(or_guards())), case_name());

// Two guards on the one type parameter A, each with a capability or a
// capability set of its own on the right.
struct single_guards_t
{
  bool inherited;
  const constraint_t* a;
  const form_t* first;
  const constraint_t* first_right;
  const form_t* second;
  const constraint_t* second_right;
};

static void PrintTo(const single_guards_t& p, std::ostream* out)
{
  *out << (p.inherited ? "inherited" : "same type") << ", A: " << p.a->cap <<
    ", " << p.first->text << " " << p.first_right->cap << " then " <<
    p.second->text << " " << p.second_right->cap;
}

static bool in_set(const std::string& cap, const constraint_t* set)
{
  return std::find(set->members.begin(), set->members.end(), cap) !=
    set->members.end();
}

static std::vector<single_guards_t> single_guards()
{
  static const constraint_t rights[] = {{"iso^", {"iso^"}, true},
    {"iso", {"iso"}, true}, {"val", {"val"}, false}, {"tag", {"tag"}, false},
    {"#read", {"ref", "val", "box"}, false},
    {"#send", {"iso", "val", "tag"}, true},
    {"#send*", {"iso^", "iso", "val", "tag"}, true},
    {"#alias", {"ref", "val", "box", "tag"}, false}};
  std::vector<single_guards_t> guards;

  for(bool inherited : {true, false})
  {
    for(const constraint_t& a : constraints)
    {
      // The sets that a modifier can change the most capabilities of.
      if((strcmp(a.cap, "#any*") != 0) && (inherited ||
        ((strcmp(a.cap, "#any") != 0) && (strcmp(a.cap, "#send*") != 0))))
        continue;

      for(const form_t& first : forms)
      {
        // The last form gives the same capabilities as A!.
        if(&first == &forms[5])
          continue;

        for(const constraint_t& first_right : rights)
        {
          for(const form_t& second : forms)
          {
            if(&second == &forms[5])
              continue;

            for(const constraint_t& second_right : rights)
              guards.push_back({inherited, &a, &first, &first_right, &second,
                &second_right});
          }
        }
      }
    }
  }

  return guards;
}

class SingleGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<single_guards_t>
{};

TEST_P(SingleGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const single_guards_t& p = GetParam();
  auto expect = [&p](const std::string&, const std::string& a) -> uint64_t
  {
    return in_set(p.first->apply(a), p.first_right) ? FIRST :
      in_set(p.second->apply(a), p.second_right) ? SECOND : DEFAULT;
  };

  // The first type parameter is only there for check_calls.
  std::string head = std::string("  fun f[Z: C tag, A: C ") + p.a->cap +
    "](): U64 ";
  std::string first = head + "iftype " + p.first->text + " <: C " +
    p.first_right->cap + " => 1\n";
  std::string second = head + "iftype " + p.second->text + " <: C " +
    p.second_right->cap + " => 2\n";
  std::string src = "class C\ntype Id[X: Any #any*] is X\n";

  if(p.inherited)
    src += "trait val T\n" + head + "=> 0\n" + second + "primitive P is T\n" +
      first;
  else
    src += "primitive P\n" + head + "=> 0\n" + first + second;

  src += "actor Main\n  new create(env: Env) =>\n";
  bool first_holds_once = false;
  bool second_holds_once = false;
  bool second_needed = false;
  bool same = true;

  for(const std::string& a : p.a->members)
  {
    src += "    P.f[C tag, C " + a + "]()\n";
    first_holds_once |= in_set(p.first->apply(a), p.first_right);
    second_holds_once |= in_set(p.second->apply(a), p.second_right);
    same &= in_set(p.first->apply(a), p.first_right) ==
      in_set(p.second->apply(a), p.second_right);
    second_needed |= expect("tag", a) == SECOND;
  }

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
  {
    if(!p.inherited && second_holds_once)
    {
      EXPECT_TRUE(second_needed) << "no error for an unreachable guard";
    }

    DO(check_calls(p.a->members.size(), expect));
    return;
  }

  DO(check_errors(src, {{" => 1\n", first_holds_once, false},
    {" => 2\n", second_holds_once,
      !second_needed && (!p.inherited || !same)}}));
}

INSTANTIATE_TEST_SUITE_P(Guards, SingleGuardOracleTest,
  testing::ValuesIn(to_run(single_guards())), case_name());

struct two_forms_t
{
  // Whether the primitive also has the second guard, besides the inherited one.
  bool local;
  const constraint_t* a;
  const constraint_t* z;
  const form_t* first;
  const form_t* second;
};

static void PrintTo(const two_forms_t& p, std::ostream* out)
{
  *out << (p.local ? "local, " : "") << "A: " << p.a->cap << ", Z: " <<
    p.z->cap << ", " << p.first->text << " then " << p.second->text;
}

static std::vector<two_forms_t> two_forms(bool local)
{
  std::vector<two_forms_t> cases;

  for(const constraint_t& a : constraints)
  {
    for(const constraint_t& z : constraints)
    {
      for(const form_t& first : forms)
      {
        for(const form_t& second : forms)
        {
          if(isnt_only_iso_or_trn(z) && is_useful(a, first) &&
            is_useful(a, second))
            cases.push_back({local, &a, &z, &first, &second});
        }
      }
    }
  }

  return cases;
}

// Only the constraints of A that have more than one capability, where a `!` or
// a `^` changes at least one of them.
static std::vector<two_forms_t> shared_guards()
{
  std::vector<two_forms_t> cases;

  for(bool local : {false, true})
  {
    for(const two_forms_t& c : two_forms(local))
    {
      if(c.a->modifiers_matter && (c.a->members.size() > 1))
        cases.push_back(c);
    }
  }

  return cases;
}

class SharedGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<two_forms_t>
{};

// A trait has the guard `first` <: Z on its type parameter A, and then
// `second` <: Z on B. A second trait gives A and B the same type argument, and
// only there can the first guard cover the second. If `local`, the primitive
// also has the second guard, on A. If the first guard covers the second, a call
// where both hold selects the primitive's guard. Otherwise, the primitive's
// guard takes the place of the inherited second one, after the first.
TEST_P(SharedGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  bool local = GetParam().local;
  const form_t& first = *GetParam().first;
  const form_t& second = *GetParam().second;
  std::string second_text = second.text;
  const constraint_t& a = *GetParam().a;
  const constraint_t& z = *GetParam().z;
  second_text.replace(second_text.find('A'), 1, "B");
  std::string zp = std::string("[Z: C ") + z.cap + ", A: C " + a.cap;
  std::string src = "class C\ntype Id[X: Any #any*] is X\n"
    "trait val T" + zp + ", B: C " + a.cap + "]\n"
    "  fun f(): U64 => 0\n"
    "  fun f(): U64 iftype " + first.text + " <: Z => 1\n"
    "  fun f(): U64 iftype " + second_text + " <: Z => 2\n"
    "trait val U" + zp + "] is T[Z, A, A]\n"
    "primitive P" + zp + "] is U[Z, A]\n" + (local ?
      std::string("  fun f(): U64 iftype ") + second.text + " <: Z => 3\n" :
      "") +
    "actor Main\n  new create(env: Env) =>\n";
  bool first_holds_once = false;
  bool second_holds_once = false;
  bool covered = true;

  for(const std::string& zc : z.members)
  {
    for(const std::string& ac : a.members)
    {
      src += "    P[C " + zc + ", C " + ac + "].f()\n";
      bool is_first = first.apply(ac) == zc;
      bool is_second = second.apply(ac) == zc;
      first_holds_once |= is_first;
      second_holds_once |= is_second;
      covered &= is_first || !is_second;
    }
  }

  auto expect = [&](const std::string& zc, const std::string& ac) -> uint64_t
  {
    bool is_first = first.apply(ac) == zc;
    bool is_second = second.apply(ac) == zc;

    if(local && covered && is_second)
      return 3;

    return is_first ? FIRST : is_second ? (local ? 3 : SECOND) : DEFAULT;
  };

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program == NULL)
  {
    std::vector<guard_line_t> guards = {{" => 1\n", first_holds_once, false},
      {" => 2\n", second_holds_once, false}};

    if(local)
      guards.push_back({" => 3\n", second_holds_once, false});

    DO(check_errors(src, guards));
    return;
  }

  DO(check_calls(z.members.size() * a.members.size(), expect));
}

INSTANTIATE_TEST_SUITE_P(Guards, SharedGuardOracleTest,
  testing::ValuesIn(to_run(shared_guards())), case_name());

// A form of A, and another way to write it.
struct spelling_t
{
  const form_t* form;
  const char* other;
};

struct spelling_case_t
{
  bool has_earlier;
  const spelling_t* spelling;
  const constraint_t* a;
  const constraint_t* z;
};

static void PrintTo(const spelling_case_t& p, std::ostream* out)
{
  *out << (p.has_earlier ? "after another guard" : "two traits") << ", A: " <<
    p.a->cap << ", Z: " << p.z->cap << ", " << p.spelling->form->text <<
    " and " << p.spelling->other;
}

static std::vector<spelling_case_t> spelling_cases()
{
  static const spelling_t spellings[] = {{&forms[0], "Id[A]"},
    {&forms[1], "Id[A!]"}, {&forms[2], "Id[A^]"}, {&forms[3], "Id[Id[A!]!]"}};
  std::vector<spelling_case_t> cases;

  for(const spelling_t& spelling : spellings)
  {
    for(const constraint_t& a : constraints)
    {
      if(!is_useful(a, *spelling.form))
        continue;

      for(const constraint_t& z : constraints)
      {
        // With one capability each, a guard that can hold always holds. Then it
        // replaces the default.
        if(!isnt_only_iso_or_trn(z) ||
          ((a.members.size() == 1) && (z.members.size() == 1)))
          continue;

        cases.push_back({false, &spelling, &a, &z});

        // Whether the guard also holds where A <: C #read doesn't.
        bool needed = false;

        for(const std::string& ac : a.members)
        {
          needed |= !is_read(ac) && (std::find(z.members.begin(),
            z.members.end(), spelling.form->apply(ac)) != z.members.end());
        }

        if(needed && (std::find_if(a.members.begin(), a.members.end(),
          is_read) != a.members.end()))
          cases.push_back({true, &spelling, &a, &z});
      }
    }
  }

  return cases;
}

class SpellingGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<spelling_case_t>
{};

// Two traits have one guard in two spellings, and a primitive that is both has
// it too. ponyc accepts that only if it finds that the guards are the same. If
// `has_earlier`, the primitive is only the first trait, which has the guard
// A <: C #read before the other one. The primitive's guard replaces the other
// one, so it goes after A <: C #read.
TEST_P(SpellingGuardOracleTest, GuardReplacesTheSameGuard)
{
  const spelling_case_t& p = GetParam();
  std::string head = std::string("  fun f[Z: C ") + p.z->cap + ", A: C " +
    p.a->cap + "](): U64 ";
  std::string one = head + "iftype " + p.spelling->form->text + " <: Z => ";
  std::string other = head + "iftype " + p.spelling->other + " <: Z => ";
  std::string src = "class C\ntype Id[X: Any #any*] is X\n"
    "trait val T0\n" + head + "=> 0\n"
    "trait val T1 is T0\n" + (p.has_earlier ? head + "=> 0\n" + head +
      "iftype A <: C #read => 4\n" : "") + one + "1\n"
    "trait val T2 is T0\n" + other + "2\n"
    "primitive P is " + (p.has_earlier ? "T1" : "(T1 & T2)") + "\n" + other +
    "3\n"
    "actor Main\n  new create(env: Env) =>\n";
  bool used = false;

  for(const std::string& zc : p.z->members)
  {
    for(const std::string& ac : p.a->members)
    {
      src += "    P.f[C " + zc + ", C " + ac + "]()\n";
      used |= p.spelling->form->apply(ac) == zc;
    }
  }

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program == NULL)
  {
    DO(check_errors(src, {{" => 1\n", used, false}}));
    return;
  }

  DO(check_calls(p.z->members.size() * p.a->members.size(),
    [&p](const std::string& zc, const std::string& ac) -> uint64_t
    {
      if(p.has_earlier && is_read(ac))
        return 4;

      return (p.spelling->form->apply(ac) == zc) ? 3 : 0;
    }));
}

INSTANTIATE_TEST_SUITE_P(Guards, SpellingGuardOracleTest,
  testing::ValuesIn(to_run(spelling_cases())), case_name());

class IftypeGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<two_forms_t>
{};

// The conditions of an `iftype` expression. Each branch calls f in a primitive
// of its own, so the reached f shows the branch and the type arguments.
TEST_P(IftypeGuardOracleTest, CallsRunTheBranchThatTheTruthTableGives)
{
  const form_t& first = *GetParam().first;
  const form_t& second = *GetParam().second;
  const constraint_t& a = *GetParam().a;
  const constraint_t& z = *GetParam().z;
  std::string src = "class C\ntype Id[X: Any #any*] is X\n";
  std::string head = "  fun f[Z: Any #any*, A: Any #any*](): U64 => ";

  for(const char* result : {"0", "1", "2"})
    src += std::string("primitive B") + result + "\n" + head + result + "\n";

  src += std::string("primitive P\n  fun f[Z: C ") + z.cap + ", A: C " +
    a.cap + "](): U64 =>\n"
    "    iftype " + first.text + " <: Z then B1.f[Z, A]()\n"
    "    elseif " + second.text + " <: Z then B2.f[Z, A]()\n"
    "    else B0.f[Z, A]() end\n"
    "actor Main\n  new create(env: Env) =>\n";
  size_t calls[3] = {0, 0, 0};
  bool first_holds_once = false;
  bool second_holds_once = false;
  auto expect = [&](const std::string& zc, const std::string& ac) -> uint64_t
  {
    return (first.apply(ac) == zc) ? FIRST : (second.apply(ac) == zc) ? SECOND :
      DEFAULT;
  };

  for(const std::string& zc : z.members)
  {
    for(const std::string& ac : a.members)
    {
      src += "    P.f[C " + zc + ", C " + ac + "]()\n";
      calls[expect(zc, ac)]++;
      first_holds_once |= first.apply(ac) == zc;
      second_holds_once |= second.apply(ac) == zc;
    }
  }

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program == NULL)
  {
    DO(check_errors(src, {{" then B1", first_holds_once, false},
      {" then B2", second_holds_once, false}}));
    return;
  }

  DO(check_calls(calls[DEFAULT], expect, "B0"));
  DO(check_calls(calls[FIRST], expect, "B1"));
  DO(check_calls(calls[SECOND], expect, "B2"));
}

// Leaves out the ones where A has only one capability and a condition never
// holds. The error for that doesn't show which condition it is about.
static std::vector<two_forms_t> iftype_conditions()
{
  std::vector<two_forms_t> cases;

  for(const two_forms_t& c : two_forms(false))
  {
    const std::string& only = c.a->members[0];

    if((c.a->members.size() > 1) || (in_set(c.first->apply(only), c.z) &&
      in_set(c.second->apply(only), c.z)))
      cases.push_back(c);
  }

  return cases;
}

INSTANTIATE_TEST_SUITE_P(Conditions, IftypeGuardOracleTest,
  testing::ValuesIn(to_run(iftype_conditions())), case_name());

struct unmet_constraint_program_t
{
  const char* name;
  const char* src;
};

static void PrintTo(const unmet_constraint_program_t& program,
  std::ostream* out)
{
  *out << program.name;
}

class UnmetConstraintTest : public GuardOracleBase,
  public testing::WithParamInterface<unmet_constraint_program_t>
{};

// In a generic call on an intersection, reach also adds the method of a member
// whose constraints the type arguments don't meet. A guard that never holds for
// type arguments that meet the constraints can hold for ones that don't.
TEST_P(UnmetConstraintTest, ProgramCompiles)
{
  DO(test_compile(GetParam().src, "reach"));
}

INSTANTIATE_TEST_SUITE_P(Programs, UnmetConstraintTest,
  testing::Values(
    unmet_constraint_program_t{"guard on the method",
      "class C\n"
      "trait T[P: C #read]\n"
      "  fun f[X: P](): U64 => 0\n"
      "  fun f[X: P](): U64 iftype P <: C box and X <: C val => 1\n"
      "trait T2[P: C #read] is T[P]\n"
      "interface J\n"
      "  fun f[X: C #read](): U64\n"
      "class Both is T2[C box]\n"
      "  fun f[X: C #read](): U64 => 7\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (T2[C box] & J) = Both\n"
      "    x.f[C val]()\n"},
    unmet_constraint_program_t{"type in the body",
      "class C\n"
      "trait val W[P: C #read, X: P]\n"
      "  fun g(): U64 => 0\n"
      "  fun g(): U64 iftype P <: C box and X <: C val => 1\n"
      "primitive G[P: C #read, X: P] is W[P, X]\n"
      "trait T[P: C #read]\n"
      "  fun f[X: P](): U64\n"
      "interface J\n"
      "  fun f[X: C #read](): U64\n"
      "class Both is T[C box]\n"
      "  fun f[X: C #read](): U64 => 7\n"
      "class Other is T[C box]\n"
      "  fun f[X: C box](): U64 => G[C box, X].g()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (T[C box] & J) = Both\n"
      "    x.f[C val]()\n"
      "    let o: T[C box] = Other\n"
      "    o.f[C box]()\n"},
    unmet_constraint_program_t{"type in the signature",
      "class C\n"
      "trait HasG\n"
      "  fun g(): U64\n"
      "trait G0[P: C #read, X: P] is HasG\n"
      "  fun g(): U64 => 0\n"
      "  fun g(): U64 iftype P <: C box and X <: C val => 1\n"
      "class Q[P: C #read, X: P] is G0[P, X]\n"
      "trait T[P: C #read]\n"
      "  fun f[X: P](): (Q[P, X] | None) => None\n"
      "interface J\n"
      "  fun f[X: C #read](): (HasG | None)\n"
      "class Both is T[C box]\n"
      "  fun f[X: C #read](): (Q[C box, C box] | None) => Q[C box, C box]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (T[C box] & J) = Both\n"
      "    match x.f[C val]()\n"
      "    | let h: HasG box => h.g()\n"
      "    | None => None\n"
      "    end\n"}),
  case_name());

class OverriddenDefaultTest : public GuardOracleBase
{};

// The last guard always holds for Q = C box, but it can't replace the default,
// because the first one has another return type. The default can't run.
TEST_F(OverriddenDefaultTest, CallsSelectTheLastGuard)
{
  std::string src =
    "class C\n"
    "trait val T[Q: C #read]\n"
    "  fun f[Y: C tag, X: C #read](): (U8 | U16) => U8(0)\n"
    "  fun f[Y: C tag, X: C #read](): U16 iftype X <: C val => U16(1)\n"
    "  fun f[Y: C tag, X: C #read](): U8 iftype Q <: C box => U8(2)\n"
    "primitive P is T[C box]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  for(const char* x : {"ref", "val", "box"})
    src += std::string("    P.f[C tag, C ") + x + "]()\n";

  DO(test_compile(src.c_str(), "reach"));
  DO(check_calls(3, [](const std::string&, const std::string& x) -> uint64_t
  {
    return (x == "val") ? 1 : 2;
  }));
}
