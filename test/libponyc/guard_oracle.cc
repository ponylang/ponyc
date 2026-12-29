#include <gtest/gtest.h>
#include <platform.h>

#include <reach/reach.h>

#include "util.h"

#include <ctype.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <map>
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

struct form_t
{
  const char* text;
  std::string (*apply)(const std::string& cap);
};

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

// The cases to run before batching. A test takes several times as long with a
// sanitizer, so a sanitizer build runs one case in 17. 17 doesn't divide the
// length of any list that the cases combine, so the ones it runs vary in all
// of them.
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

enum batch_kind_t
{
  BATCH_VALID,
  BATCH_UNREACHABLE,
  BATCH_SINGLETON
};

template<typename P>
struct batch_t
{
  batch_kind_t kind;
  size_t index;
  std::vector<P> cases;
};

template<typename P>
static void PrintTo(const batch_t<P>& b, std::ostream* out)
{
  if(b.kind == BATCH_SINGLETON)
    PrintTo(b.cases[0], out);
  else if(b.kind == BATCH_VALID)
    *out << "ValidBatch_" << b.index;
  else
    *out << "UnreachableBatch_" << b.index;
}

static size_t next_line(const std::string& src)
{
  return (size_t)std::count(src.begin(), src.end(), '\n') + 1;
}

static const size_t ORACLE_BATCH_SIZE = 32;
static const char* const ORACLE_PRELUDE =
  "class C\ntype Id[X: Any #any*] is X\n";

static std::string wrap_main(const std::string& decls, const std::string& calls)
{
  return decls + "actor Main\n  new create(env: Env) =>\n" + calls;
}

// Sample with to_run() before partitioning so stride 17 steps across the
// full case order; BATCH_SINGLETON holds cases that may compile or error.
template<typename P, typename Classify>
static std::vector<batch_t<P>> make_batches(const std::vector<P>& all_cases,
  Classify classify, size_t max_batch = ORACLE_BATCH_SIZE)
{
  std::vector<P> selected = to_run(all_cases);
  std::vector<P> valid;
  std::vector<P> unreachable;
  std::vector<P> singletons;

  for(const P& c : selected)
  {
    batch_kind_t kind = classify(c);

    if(kind == BATCH_VALID)
      valid.push_back(c);
    else if(kind == BATCH_UNREACHABLE)
      unreachable.push_back(c);
    else
      singletons.push_back(c);
  }

  std::vector<batch_t<P>> batches;

  auto append_chunks = [&batches, max_batch](batch_kind_t kind,
    const std::vector<P>& list)
  {
    size_t idx = 0;

    for(size_t i = 0; i < list.size(); i += max_batch)
    {
      size_t end = std::min(i + max_batch, list.size());
      batches.push_back({kind, idx++,
        std::vector<P>(list.begin() + i, list.begin() + end)});
    }
  };

  append_chunks(BATCH_VALID, valid);
  append_chunks(BATCH_UNREACHABLE, unreachable);

  for(size_t i = 0; i < singletons.size(); i++)
    batches.push_back({BATCH_SINGLETON, i, {singletons[i]}});

  return batches;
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

// Each method has a result type of its own, and each call needs the one of the
// method that it selects. The methods of INHERITED share one instead: ponyc
// can't always tell which inherited method an override has to agree with. See
// ponylang/ponyc#8013.
static void emit_guard_pair(const guard_pair_t& p, const std::string& suffix,
  std::string& decls, std::string& calls, size_t* second_line = NULL)
{
  bool typed = p.shape != INHERITED;
  std::string head = std::string("  fun f[Z: C ") + p.z->cap + ", A: C " +
    p.a->cap + "](): ";
  std::string fallback = head + (typed ? "(U8 | U16 | U32) => U8(0)\n" :
    "U64 => 0\n");
  std::string first = head + (typed ? "U16" : "U64") + " iftype " +
    ((p.shape == Z_ON_THE_LEFT) ? std::string("Z <: ") + p.first->text :
    p.first->text + std::string(" <: Z")) +
    ((p.shape == FIRST_HAS_TWO_CLAUSES) ? " and A <: C #send" : "") +
    " => 1\n";
  std::string second = head + (typed ? "U32" : "U64") + " iftype " +
    p.second->text + " <: Z" +
    ((p.shape == SECOND_HAS_TWO_CLAUSES) ? " and A <: C #send" : "") +
    " => 2\n";

  if(p.shape == INHERITED)
  {
    decls += "trait val T" + suffix + "\n" + fallback;
    if(second_line != NULL)
      *second_line = next_line(decls);
    decls += second + "primitive P" + suffix + " is T" + suffix + "\n" + first;
  } else {
    decls += "primitive P" + suffix + "\n" + fallback + first;
    if(second_line != NULL)
      *second_line = next_line(decls);
    decls += second;
  }

  size_t n = 0;

  for(const std::string& z : p.z->members)
  {
    for(const std::string& a : p.a->members)
    {
      std::string call = "P" + suffix + ".f[C " + z + ", C " + a + "]()\n";
      std::string x = "x" + suffix + "_" + std::to_string(n++);
      uint64_t selected = expected(p, z, a);

      if(!typed)
        calls += "    " + call;
      else if(selected == FIRST)
        calls += "    let " + x + ": U16 = " + call;
      else if(selected == SECOND)
        calls += "    let " + x + ": U32 = " + call;
      else
        // With the type of a specialization, `x` couldn't be a U8.
        calls += "    var " + x + " = " + call + "    " + x + " = U8(0)\n";
    }
  }
}

struct guard_pair_summary_t
{
  bool first_holds_once;
  bool second_holds_once;
  bool second_needed;
  bool same;
};

static guard_pair_summary_t summarize_guard_pair(const guard_pair_t& p)
{
  guard_pair_summary_t s = {false, false, false, true};

  for(const std::string& z : p.z->members)
  {
    for(const std::string& a : p.a->members)
    {
      s.first_holds_once |= first_holds(p, z, a);
      s.second_holds_once |= second_holds(p, z, a);
      s.same &= first_holds(p, z, a) == second_holds(p, z, a);
      s.second_needed |= expected(p, z, a) == SECOND;
    }
  }

  return s;
}

static batch_kind_t classify_guard_pair(const guard_pair_t& p)
{
  guard_pair_summary_t s = summarize_guard_pair(p);

  if(!s.first_holds_once || !s.second_holds_once)
    return BATCH_SINGLETON;

  if(s.second_needed || ((p.shape == INHERITED) && s.same))
    return BATCH_VALID;

  if(p.shape != INHERITED)
    return BATCH_UNREACHABLE;

  return BATCH_SINGLETON;
}

class GuardOracleBase : public PassTest
{
protected:
  struct reached_call_t
  {
    std::string x;
    std::string y;
    uint64_t result;
  };

  typedef std::map<std::string, std::vector<reached_call_t>> reached_map_t;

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

  static bool is_unreachable_error(const char* msg)
  {
    return (strcmp(msg, "specialization is unreachable because "
      "a previous guard matches all the same types") == 0) ||
      (strcmp(msg, "specialization is unreachable because previous "
      "guards together match all the same types") == 0);
  }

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
        EXPECT_TRUE(is_unreachable_error(error->msg)) << error->msg;
        EXPECT_TRUE((guard != NULL) && guard->unreachable) << error->line;
      }
    }
  }

  void check_batch_unreachable_errors(const std::string& src,
    const std::map<size_t, std::string>& expected_lines)
  {
    ASSERT_FALSE(expected_lines.empty());
    SCOPED_TRACE(src);
    DO(test_error(src.c_str(), "reach"));

    std::set<size_t> seen;

    for(errormsg_t* error = errors_get_first(opt.check.errors); error != NULL;
      error = error->next)
    {
      auto it = expected_lines.find(error->line);
      std::string ctx = (it != expected_lines.end()) ?
        (" (" + it->second + ")") : "";

      EXPECT_TRUE(is_unreachable_error(error->msg))
        << "line " << error->line << ctx << ": " << error->msg;

      if(it == expected_lines.end())
      {
        ADD_FAILURE() << "Unexpected error at line " << error->line << ": "
          << error->msg;
      }
      else if(!seen.insert(error->line).second)
      {
        ADD_FAILURE() << "Duplicate error at line " << error->line << ctx
          << ": " << error->msg;
      }
    }

    for(const auto& entry : expected_lines)
    {
      if(seen.count(entry.first) == 0)
      {
        ADD_FAILURE() << "Missing unreachable error at line " << entry.first
          << " (" << entry.second << ")";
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

  // Filter by owner before calling first_int: in IftypeGuardOracleTest, the
  // P primitives call Br0/Br1/Br2 and contain no integer literal.
  void index_reached_calls(const char* owner_filter, bool exact_owner,
    reached_map_t& out)
  {
    size_t filter_len = strlen(owner_filter);
    size_t i = HASHMAP_BEGIN;
    reach_type_t* t;

    while((t = reach_types_next(&compile->reach->types, &i)) != NULL)
    {
      if(ast_id(t->ast) != TK_NOMINAL)
        continue;

      const char* name = ast_name(ast_childidx(t->ast, 1));
      bool matches = exact_owner ? (strcmp(name, owner_filter) == 0) :
        (strncmp(name, owner_filter, filter_len) == 0);

      if(!matches)
        continue;

      size_t j = HASHMAP_BEGIN;
      reach_method_name_t* n;

      while((n = reach_method_names_next(&t->methods, &j)) != NULL)
      {
        if(strcmp(n->name, "f") != 0)
          continue;

        auto& bucket = out[name];
        size_t k = HASHMAP_BEGIN;
        reach_method_t* m;

        while((m = reach_methods_next(&n->r_methods, &k)) != NULL)
        {
          ast_t* typeargs = (m->typeargs != NULL) ? m->typeargs :
            ast_childidx(t->ast, 2);
          std::string x = typearg_cap(typeargs, 0);
          std::string y = typearg_cap(typeargs, 1);
          ast_t* result = first_int(ast_childidx(m->fun->ast, 7));
          ASSERT_NE((void*)NULL, result) << "owner " << name;
          bucket.push_back({x, y, ast_int(result)->low});
        }
      }
    }
  }

  void check_owner_calls(const reached_map_t& reached, const char* owner,
    size_t calls,
    std::function<uint64_t(const std::string&, const std::string&)> expect)
  {
    std::set<std::string> checked;
    auto it = reached.find(owner);

    if(it != reached.end())
    {
      for(const reached_call_t& call : it->second)
      {
        EXPECT_EQ(expect(call.x, call.y), call.result)
          << owner << ".f[C " << call.x << ", C " << call.y << "]";
        checked.insert(call.x + " " + call.y);
      }
    }

    EXPECT_EQ(calls, checked.size()) << "owner " << owner;
  }

  // Check the reached instantiations of f in the primitive `owner`. Each one
  // has to be the specialization that `expect` gives for the two type arguments
  // of f, or of `owner` if f has none. `calls` is the number of different pairs
  // of type arguments that they have to have.
  void check_calls(size_t calls, std::function<uint64_t(const std::string&,
    const std::string&)> expect, const char* owner = "P")
  {
    reached_map_t reached;
    DO(index_reached_calls(owner, true, reached));
    check_owner_calls(reached, owner, calls, expect);
  }

  template<typename P, typename Emit, typename Verify>
  void run_valid_batch(const std::vector<P>& cases, const char* owner_prefix,
    Emit emit, Verify verify)
  {
    std::string decls = ORACLE_PRELUDE;
    std::string calls;
    struct range_t { size_t d_start, d_end, c_start, c_end; };
    std::vector<range_t> ranges;
    ranges.reserve(cases.size());

    for(size_t i = 0; i < cases.size(); i++)
    {
      size_t d_start = next_line(decls);
      size_t c_start = next_line(calls);
      emit(cases[i], "c" + std::to_string(i), decls, calls);
      ranges.push_back({d_start, next_line(decls), c_start, next_line(calls)});
    }

    std::string header = decls + "actor Main\n  new create(env: Env) =>\n";
    size_t call_offset = next_line(header) - 1;
    std::string src = header + calls;
    SCOPED_TRACE(src);
    DO(test_compile_or_error(src.c_str(), "reach"));

    if(program == NULL)
    {
      for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
        e = e->next)
      {
        std::string owner_case = "(unknown case)";

        for(size_t i = 0; i < cases.size(); i++)
        {
          if(((e->line >= ranges[i].d_start) && (e->line < ranges[i].d_end)) ||
            ((e->line >= call_offset + ranges[i].c_start) &&
              (e->line < call_offset + ranges[i].c_end)))
          {
            owner_case = testing::PrintToString(cases[i]);
            break;
          }
        }

        ADD_FAILURE() << "Compile failed at line " << e->line << " ("
          << owner_case << "): " << e->msg;
      }

      ASSERT_NE((void*)NULL, program);
    }

    reached_map_t reached;
    DO(index_reached_calls(owner_prefix, false, reached));

    for(size_t i = 0; i < cases.size(); i++)
    {
      SCOPED_TRACE(testing::PrintToString(cases[i]));
      verify(cases[i], "c" + std::to_string(i), reached);
    }
  }

  template<typename P, typename Emit>
  void run_unreachable_batch(const std::vector<P>& cases, Emit emit)
  {
    std::string decls = ORACLE_PRELUDE;
    std::string calls;
    std::map<size_t, std::string> expected_lines;

    for(size_t i = 0; i < cases.size(); i++)
    {
      size_t line = 0;
      emit(cases[i], "c" + std::to_string(i), decls, calls, &line);
      expected_lines[line] = testing::PrintToString(cases[i]);
    }

    DO(check_batch_unreachable_errors(wrap_main(decls, calls), expected_lines));
  }
};

class GuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<batch_t<guard_pair_t>>
{};

TEST_P(GuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const auto& batch = GetParam();

  if(batch.kind == BATCH_VALID)
  {
    DO(run_valid_batch(batch.cases, "Pc",
      [](const guard_pair_t& p, const std::string& suffix,
        std::string& decls, std::string& calls)
      {
        emit_guard_pair(p, suffix, decls, calls);
      },
      [this](const guard_pair_t& p, const std::string& suffix,
        const reached_map_t& reached)
      {
        check_owner_calls(reached, ("P" + suffix).c_str(),
          p.z->members.size() * p.a->members.size(),
          [&p](const std::string& z, const std::string& a)
          {
            return expected(p, z, a);
          });
      }));
    return;
  }

  if(batch.kind == BATCH_UNREACHABLE)
  {
    DO(run_unreachable_batch(batch.cases, emit_guard_pair));
    return;
  }

  ASSERT_EQ(BATCH_SINGLETON, batch.kind);
  ASSERT_EQ((size_t)1, batch.cases.size());
  const guard_pair_t& p = batch.cases[0];
  std::string decls = ORACLE_PRELUDE;
  std::string calls;
  emit_guard_pair(p, "", decls, calls);
  std::string src = wrap_main(decls, calls);
  SCOPED_TRACE(src);
  guard_pair_summary_t s = summarize_guard_pair(p);

  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
  {
    // In one type, a guard that holds only where the first one does is an
    // error.
    if((p.shape != INHERITED) && s.second_holds_once)
    {
      EXPECT_TRUE(s.second_needed) << "no error for an unreachable guard";
    }

    DO(check_calls(p.z->members.size() * p.a->members.size(),
      [&p](const std::string& z, const std::string& a)
      {
        return expected(p, z, a);
      }));
    return;
  }

  DO(check_errors(src, {{" => 1\n", s.first_holds_once, false},
    {" => 2\n", s.second_holds_once,
      !s.second_needed && ((p.shape != INHERITED) || !s.same)}}));
}

INSTANTIATE_TEST_SUITE_P(Pairs, GuardOracleTest,
  testing::ValuesIn(make_batches(guard_pairs(), classify_guard_pair)),
  case_name());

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

static uint64_t related_expected(const related_guard_t& p,
  const std::string& a, const std::string& b)
{
  bool a_holds = p.form->apply(a) == p.cap_a;
  bool b_holds = b == p.cap_b;

  if(p.one_guard)
    return (a_holds && b_holds) ? FIRST : DEFAULT;

  return a_holds ? FIRST : b_holds ? SECOND : DEFAULT;
}

static void emit_related_guard(const related_guard_t& p,
  const std::string& suffix, std::string& decls, std::string& calls,
  size_t* second_line = NULL)
{
  std::string head = std::string("  fun f[A: C ") + p.a->cap +
    ", B: " + p.bound->text + "](): U64 ";
  std::string on_a = p.form->text + std::string(" <: C ") + p.cap_a;
  std::string on_b = std::string("B <: C ") + p.cap_b;

  if(p.one_guard)
  {
    decls += "trait val T" + suffix + "\n" + head + "=> 0\n" + head +
      "iftype " + on_a + " and " + on_b + " => 1\nprimitive P" + suffix +
      " is T" + suffix + "\n";
  } else {
    decls += "primitive P" + suffix + "\n" + head + "=> 0\n" + head +
      "iftype " + on_a + " => 1\n";
    if(second_line != NULL)
      *second_line = next_line(decls);
    decls += head + "iftype " + on_b + " => 2\n";
  }

  // The type argument of B is the one that its constraint gives.
  for(const std::string& a : p.a->members)
  {
    std::string b = p.bound->apply(a);
    calls += "    P" + suffix + ".f[C " + a + ", C " + b + "]()\n";
  }
}

static batch_kind_t classify_related_guard(const related_guard_t& p)
{
  bool first_selected = false;
  bool second_selected = false;

  for(const std::string& a : p.a->members)
  {
    std::string b = p.bound->apply(a);
    uint64_t sel = related_expected(p, a, b);
    first_selected |= sel == FIRST;
    second_selected |= sel == SECOND;
  }

  if(p.one_guard)
    return first_selected ? BATCH_VALID : BATCH_SINGLETON;

  return second_selected ? BATCH_VALID : BATCH_UNREACHABLE;
}

class RelatedGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<batch_t<related_guard_t>>
{};

TEST_P(RelatedGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const auto& batch = GetParam();

  if(batch.kind == BATCH_VALID)
  {
    DO(run_valid_batch(batch.cases, "Pc",
      [](const related_guard_t& p, const std::string& suffix,
        std::string& decls, std::string& calls)
      {
        emit_related_guard(p, suffix, decls, calls);
      },
      [this](const related_guard_t& p, const std::string& suffix,
        const reached_map_t& reached)
      {
        check_owner_calls(reached, ("P" + suffix).c_str(),
          p.a->members.size(),
          [&p](const std::string& a, const std::string& b)
          {
            return related_expected(p, a, b);
          });
      }));
    return;
  }

  if(batch.kind == BATCH_UNREACHABLE)
  {
    DO(run_unreachable_batch(batch.cases, emit_related_guard));
    return;
  }

  ASSERT_EQ(BATCH_SINGLETON, batch.kind);
  ASSERT_EQ((size_t)1, batch.cases.size());
  const related_guard_t& p = batch.cases[0];
  ASSERT_TRUE(p.one_guard);
  auto expect = [&p](const std::string& a, const std::string& b) -> uint64_t
  {
    return related_expected(p, a, b);
  };

  std::string decls = ORACLE_PRELUDE;
  std::string calls;
  emit_related_guard(p, "", decls, calls);
  std::string src = wrap_main(decls, calls);
  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
  {
    DO(check_calls(p.a->members.size(), expect));
    return;
  }

  DO(check_errors(src, {{" => 1\n", false, false}}));
}

INSTANTIATE_TEST_SUITE_P(Guards, RelatedGuardOracleTest,
  testing::ValuesIn(make_batches(related_guards(), classify_related_guard)),
  case_name());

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

static void emit_bound_guard(const bound_guard_t& p, const std::string& suffix,
  std::string& decls, std::string& calls)
{
  std::string head = std::string("  fun f[A: C ") + p.a->cap +
    ", B: " + p.bound->text + "](): U64 ";
  std::string guard = p.on_b ? (std::string("B <: ") + p.form->text) :
    (p.form->text + std::string(" <: B"));
  decls += (p.inherited ? ("trait val T" + suffix + "\n") :
    ("primitive P" + suffix + "\n")) + head + "=> 0\n" + head + "iftype " +
    guard + " => 1\n" +
    (p.inherited ? ("primitive P" + suffix + " is T" + suffix + "\n") : "");

  // The type argument of B is the one that its constraint gives.
  for(const std::string& a : p.a->members)
  {
    std::string b = p.bound->apply(a);
    calls += "    P" + suffix + ".f[C " + a + ", C " + b + "]()\n";
  }
}

static batch_kind_t classify_bound_guard(const bound_guard_t& p)
{
  for(const std::string& a : p.a->members)
  {
    if(p.form->apply(a) == p.bound->apply(a))
      return BATCH_VALID;
  }

  return BATCH_SINGLETON;
}

class BoundGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<batch_t<bound_guard_t>>
{};

TEST_P(BoundGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const auto& batch = GetParam();

  if(batch.kind == BATCH_VALID)
  {
    DO(run_valid_batch(batch.cases, "Pc", emit_bound_guard,
      [this](const bound_guard_t& p, const std::string& suffix,
        const reached_map_t& reached)
      {
        check_owner_calls(reached, ("P" + suffix).c_str(),
          p.a->members.size(),
          [&p](const std::string& a, const std::string& b) -> uint64_t
          {
            return (p.form->apply(a) == b) ? FIRST : DEFAULT;
          });
      }));
    return;
  }

  ASSERT_EQ(BATCH_SINGLETON, batch.kind);
  ASSERT_EQ((size_t)1, batch.cases.size());
  const bound_guard_t& p = batch.cases[0];
  auto expect = [&p](const std::string& a, const std::string& b) -> uint64_t
  {
    return (p.form->apply(a) == b) ? FIRST : DEFAULT;
  };

  std::string decls = ORACLE_PRELUDE;
  std::string calls;
  emit_bound_guard(p, "", decls, calls);
  std::string src = wrap_main(decls, calls);
  bool holds = classify_bound_guard(p) == BATCH_VALID;

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
    DO(check_calls(p.a->members.size(), expect));
  else
    DO(check_errors(src, {{" => 1\n", holds, false}}));
}

INSTANTIATE_TEST_SUITE_P(Bounds, BoundGuardOracleTest,
  testing::ValuesIn(make_batches(bound_guards(), classify_bound_guard)),
  case_name());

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

static void emit_or_guard(const or_guard_t& p, const std::string& suffix,
  std::string& decls, std::string& calls, size_t* third_line = NULL)
{
  std::string head = std::string("  fun f[Z: C ") + p.z->cap + ", A: C " +
    p.a->cap + "](): U64 ";
  std::string first = p.first->text;
  decls += "primitive P" + suffix + "\n" + head + "=> 0\n" + head + "iftype " +
    first + " <: Z => 1\n" + head + "iftype " + p.second->text +
    " <: Z => 2\n";
  if(third_line != NULL)
    *third_line = next_line(decls);
  decls += head + "iftype " + first + " <: Z or " + p.other->text +
    " <: Z => 3\n";

  for(const std::string& z : p.z->members)
  {
    for(const std::string& a : p.a->members)
      calls += "    P" + suffix + ".f[C " + z + ", C " + a + "]()\n";
  }
}

static batch_kind_t classify_or_guard(const or_guard_t& p)
{
  bool first_covers = true;
  bool second_covers = true;

  for(const std::string& z : p.z->members)
  {
    for(const std::string& a : p.a->members)
    {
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
  return (first_covers || second_covers) ? BATCH_UNREACHABLE : BATCH_VALID;
}

class OrGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<batch_t<or_guard_t>>
{};

TEST_P(OrGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const auto& batch = GetParam();

  if(batch.kind == BATCH_VALID)
  {
    DO(run_valid_batch(batch.cases, "Pc",
      [](const or_guard_t& p, const std::string& suffix,
        std::string& decls, std::string& calls)
      {
        emit_or_guard(p, suffix, decls, calls);
      },
      [this](const or_guard_t& p, const std::string& suffix,
        const reached_map_t& reached)
      {
        check_owner_calls(reached, ("P" + suffix).c_str(),
          p.z->members.size() * p.a->members.size(),
          [&p](const std::string& z, const std::string& a)
          {
            return or_guard_selected(p, z, a);
          });
      }));
    return;
  }

  ASSERT_EQ(BATCH_UNREACHABLE, batch.kind);
  DO(run_unreachable_batch(batch.cases, emit_or_guard));
}

INSTANTIATE_TEST_SUITE_P(Guards, OrGuardOracleTest,
  testing::ValuesIn(make_batches(or_guards(), classify_or_guard)),
  case_name());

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

static uint64_t single_guard_expected(const single_guards_t& p,
  const std::string& a)
{
  return in_set(p.first->apply(a), p.first_right) ? FIRST :
    in_set(p.second->apply(a), p.second_right) ? SECOND : DEFAULT;
}

static void emit_single_guard(const single_guards_t& p,
  const std::string& suffix, std::string& decls, std::string& calls,
  size_t* second_line = NULL)
{
  // The first type parameter is only there for index_reached_calls.
  std::string head = std::string("  fun f[Z: C tag, A: C ") + p.a->cap +
    "](): U64 ";
  std::string first = head + "iftype " + p.first->text + " <: C " +
    p.first_right->cap + " => 1\n";
  std::string second = head + "iftype " + p.second->text + " <: C " +
    p.second_right->cap + " => 2\n";

  if(p.inherited)
  {
    decls += "trait val T" + suffix + "\n" + head + "=> 0\n";
    if(second_line != NULL)
      *second_line = next_line(decls);
    decls += second + "primitive P" + suffix + " is T" + suffix + "\n" + first;
  } else {
    decls += "primitive P" + suffix + "\n" + head + "=> 0\n" + first;
    if(second_line != NULL)
      *second_line = next_line(decls);
    decls += second;
  }

  for(const std::string& a : p.a->members)
    calls += "    P" + suffix + ".f[C tag, C " + a + "]()\n";
}

static guard_pair_summary_t summarize_single_guard(const single_guards_t& p)
{
  guard_pair_summary_t s = {false, false, false, true};

  for(const std::string& a : p.a->members)
  {
    bool h1 = in_set(p.first->apply(a), p.first_right);
    bool h2 = in_set(p.second->apply(a), p.second_right);
    s.first_holds_once |= h1;
    s.second_holds_once |= h2;
    s.same &= h1 == h2;
    s.second_needed |= single_guard_expected(p, a) == SECOND;
  }

  return s;
}

static batch_kind_t classify_single_guard(const single_guards_t& p)
{
  guard_pair_summary_t s = summarize_single_guard(p);

  if(!s.first_holds_once || !s.second_holds_once)
    return BATCH_SINGLETON;

  if(s.second_needed || (p.inherited && s.same))
    return BATCH_VALID;

  if(!p.inherited)
    return BATCH_UNREACHABLE;

  return BATCH_SINGLETON;
}

class SingleGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<batch_t<single_guards_t>>
{};

TEST_P(SingleGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const auto& batch = GetParam();

  if(batch.kind == BATCH_VALID)
  {
    DO(run_valid_batch(batch.cases, "Pc",
      [](const single_guards_t& p, const std::string& suffix,
        std::string& decls, std::string& calls)
      {
        emit_single_guard(p, suffix, decls, calls);
      },
      [this](const single_guards_t& p, const std::string& suffix,
        const reached_map_t& reached)
      {
        check_owner_calls(reached, ("P" + suffix).c_str(),
          p.a->members.size(),
          [&p](const std::string&, const std::string& a)
          {
            return single_guard_expected(p, a);
          });
      }));
    return;
  }

  if(batch.kind == BATCH_UNREACHABLE)
  {
    DO(run_unreachable_batch(batch.cases, emit_single_guard));
    return;
  }

  ASSERT_EQ(BATCH_SINGLETON, batch.kind);
  ASSERT_EQ((size_t)1, batch.cases.size());
  const single_guards_t& p = batch.cases[0];
  auto expect = [&p](const std::string&, const std::string& a) -> uint64_t
  {
    return single_guard_expected(p, a);
  };

  std::string decls = ORACLE_PRELUDE;
  std::string calls;
  emit_single_guard(p, "", decls, calls);
  std::string src = wrap_main(decls, calls);
  guard_pair_summary_t s = summarize_single_guard(p);

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program != NULL)
  {
    if(!p.inherited && s.second_holds_once)
    {
      EXPECT_TRUE(s.second_needed) << "no error for an unreachable guard";
    }

    DO(check_calls(p.a->members.size(), expect));
    return;
  }

  DO(check_errors(src, {{" => 1\n", s.first_holds_once, false},
    {" => 2\n", s.second_holds_once,
      !s.second_needed && (!p.inherited || !s.same)}}));
}

INSTANTIATE_TEST_SUITE_P(Guards, SingleGuardOracleTest,
  testing::ValuesIn(make_batches(single_guards(), classify_single_guard)),
  case_name());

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

static void emit_shared_guard(const two_forms_t& p, const std::string& suffix,
  std::string& decls, std::string& calls)
{
  std::string second_text = p.second->text;
  second_text.replace(second_text.find('A'), 1, "B");
  std::string zp = std::string("[Z: C ") + p.z->cap + ", A: C " + p.a->cap;
  decls += "trait val T" + suffix + zp + ", B: C " + p.a->cap + "]\n"
    "  fun f(): U64 => 0\n"
    "  fun f(): U64 iftype " + p.first->text + " <: Z => 1\n"
    "  fun f(): U64 iftype " + second_text + " <: Z => 2\n"
    "trait val U" + suffix + zp + "] is T" + suffix + "[Z, A, A]\n"
    "primitive P" + suffix + zp + "] is U" + suffix + "[Z, A]\n" +
    (p.local ? std::string("  fun f(): U64 iftype ") + p.second->text +
      " <: Z => 3\n" : "");

  for(const std::string& zc : p.z->members)
  {
    for(const std::string& ac : p.a->members)
      calls += "    P" + suffix + "[C " + zc + ", C " + ac + "].f()\n";
  }
}

struct two_forms_summary_t
{
  bool first_holds_once;
  bool second_holds_once;
};

static two_forms_summary_t summarize_two_forms(const two_forms_t& p)
{
  two_forms_summary_t s = {false, false};

  for(const std::string& zc : p.z->members)
  {
    for(const std::string& ac : p.a->members)
    {
      s.first_holds_once |= p.first->apply(ac) == zc;
      s.second_holds_once |= p.second->apply(ac) == zc;
    }
  }

  return s;
}

static batch_kind_t classify_shared_guard(const two_forms_t& p)
{
  two_forms_summary_t s = summarize_two_forms(p);
  return (s.first_holds_once && s.second_holds_once) ? BATCH_VALID :
    BATCH_SINGLETON;
}

static uint64_t shared_guard_expected(const two_forms_t& p, bool covered,
  const std::string& zc, const std::string& ac)
{
  bool is_first = p.first->apply(ac) == zc;
  bool is_second = p.second->apply(ac) == zc;

  if(p.local && covered && is_second)
    return THIRD;

  return is_first ? FIRST : is_second ? (p.local ? THIRD : SECOND) : DEFAULT;
}

static bool shared_guard_covered(const two_forms_t& p)
{
  for(const std::string& zc : p.z->members)
  {
    for(const std::string& ac : p.a->members)
    {
      if((p.first->apply(ac) != zc) && (p.second->apply(ac) == zc))
        return false;
    }
  }

  return true;
}

class SharedGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<batch_t<two_forms_t>>
{};

// A trait has the guard `first` <: Z on its type parameter A, and then
// `second` <: Z on B. A second trait gives A and B the same type argument, and
// only there can the first guard cover the second. If `local`, the primitive
// also has the second guard, on A. If the first guard covers the second, a call
// where both hold selects the primitive's guard. Otherwise, the primitive's
// guard takes the place of the inherited second one, after the first.
TEST_P(SharedGuardOracleTest, CallsSelectWhatTheTruthTableGives)
{
  const auto& batch = GetParam();

  if(batch.kind == BATCH_VALID)
  {
    DO(run_valid_batch(batch.cases, "Pc",
      [](const two_forms_t& p, const std::string& s, std::string& d,
        std::string& c)
      {
        emit_shared_guard(p, s, d, c);
      },
      [this](const two_forms_t& p, const std::string& s,
        const reached_map_t& reached)
      {
        bool covered = shared_guard_covered(p);
        std::string owner = "P" + s;
        check_owner_calls(reached, owner.c_str(),
          p.z->members.size() * p.a->members.size(),
          [&p, covered](const std::string& zc, const std::string& ac)
          {
            return shared_guard_expected(p, covered, zc, ac);
          });
      }));
    return;
  }

  ASSERT_EQ(BATCH_SINGLETON, batch.kind);
  ASSERT_EQ((size_t)1, batch.cases.size());
  const two_forms_t& p = batch.cases[0];
  std::string decls = ORACLE_PRELUDE;
  std::string calls;
  emit_shared_guard(p, "", decls, calls);
  std::string src = wrap_main(decls, calls);
  two_forms_summary_t s = summarize_two_forms(p);
  bool covered = shared_guard_covered(p);

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program == NULL)
  {
    std::vector<guard_line_t> guards = {{" => 1\n", s.first_holds_once, false},
      {" => 2\n", s.second_holds_once, false}};

    if(p.local)
      guards.push_back({" => 3\n", s.second_holds_once, false});

    DO(check_errors(src, guards));
    return;
  }

  DO(check_calls(p.z->members.size() * p.a->members.size(),
    [&p, covered](const std::string& zc, const std::string& ac)
    {
      return shared_guard_expected(p, covered, zc, ac);
    }));
}

INSTANTIATE_TEST_SUITE_P(Guards, SharedGuardOracleTest,
  testing::ValuesIn(make_batches(shared_guards(), classify_shared_guard)),
  case_name());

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

static void emit_spelling_case(const spelling_case_t& p,
  const std::string& suffix, std::string& decls, std::string& calls)
{
  std::string head = std::string("  fun f[Z: C ") + p.z->cap + ", A: C " +
    p.a->cap + "](): U64 ";
  std::string one = head + "iftype " + p.spelling->form->text + " <: Z => ";
  std::string other = head + "iftype " + p.spelling->other + " <: Z => ";
  decls += "trait val T0" + suffix + "\n" + head + "=> 0\n"
    "trait val T1" + suffix + " is T0" + suffix + "\n" +
    (p.has_earlier ? head + "=> 0\n" + head + "iftype A <: C #read => 4\n" :
      "") + one + "1\n"
    "trait val T2" + suffix + " is T0" + suffix + "\n" + other + "2\n"
    "primitive P" + suffix + " is " +
    (p.has_earlier ? ("T1" + suffix) :
      ("(T1" + suffix + " & T2" + suffix + ")")) + "\n" + other + "3\n";

  for(const std::string& zc : p.z->members)
  {
    for(const std::string& ac : p.a->members)
      calls += "    P" + suffix + ".f[C " + zc + ", C " + ac + "]()\n";
  }
}

static batch_kind_t classify_spelling_case(const spelling_case_t& p)
{
  for(const std::string& zc : p.z->members)
  {
    for(const std::string& ac : p.a->members)
    {
      if(p.spelling->form->apply(ac) == zc)
        return BATCH_VALID;
    }
  }

  return BATCH_SINGLETON;
}

static uint64_t spelling_expected(const spelling_case_t& p,
  const std::string& zc, const std::string& ac)
{
  if(p.has_earlier && is_read(ac))
    return 4;

  return (p.spelling->form->apply(ac) == zc) ? 3 : 0;
}

class SpellingGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<batch_t<spelling_case_t>>
{};

// Two traits have one guard in two spellings, and a primitive that is both has
// it too. ponyc accepts that only if it finds that the guards are the same. If
// `has_earlier`, the primitive is only the first trait, which has the guard
// A <: C #read before the other one. The primitive's guard replaces the other
// one, so it goes after A <: C #read.
TEST_P(SpellingGuardOracleTest, GuardReplacesTheSameGuard)
{
  const auto& batch = GetParam();

  if(batch.kind == BATCH_VALID)
  {
    DO(run_valid_batch(batch.cases, "Pc",
      [](const spelling_case_t& p, const std::string& s, std::string& d,
        std::string& c)
      {
        emit_spelling_case(p, s, d, c);
      },
      [this](const spelling_case_t& p, const std::string& s,
        const reached_map_t& reached)
      {
        std::string owner = "P" + s;
        check_owner_calls(reached, owner.c_str(),
          p.z->members.size() * p.a->members.size(),
          [&p](const std::string& zc, const std::string& ac)
          {
            return spelling_expected(p, zc, ac);
          });
      }));
    return;
  }

  ASSERT_EQ(BATCH_SINGLETON, batch.kind);
  ASSERT_EQ((size_t)1, batch.cases.size());
  const spelling_case_t& p = batch.cases[0];
  std::string decls = ORACLE_PRELUDE;
  std::string calls;
  emit_spelling_case(p, "", decls, calls);
  std::string src = wrap_main(decls, calls);
  bool used = classify_spelling_case(p) == BATCH_VALID;

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program == NULL)
  {
    DO(check_errors(src, {{" => 1\n", used, false}}));
    return;
  }

  DO(check_calls(p.z->members.size() * p.a->members.size(),
    [&p](const std::string& zc, const std::string& ac)
    {
      return spelling_expected(p, zc, ac);
    }));
}

INSTANTIATE_TEST_SUITE_P(Guards, SpellingGuardOracleTest,
  testing::ValuesIn(make_batches(spelling_cases(), classify_spelling_case)),
  case_name());

static void emit_iftype_condition(const two_forms_t& p,
  const std::string& suffix, std::string& decls, std::string& calls)
{
  std::string head = "  fun f[Z: Any #any*, A: Any #any*](): U64 => ";

  for(const char* result : {"0", "1", "2"})
    decls += std::string("primitive Br") + result + suffix + "\n" + head +
      result + "\n";

  decls += "primitive P" + suffix + "\n  fun f[Z: C " + p.z->cap + ", A: C " +
    p.a->cap + "](): U64 =>\n"
    "    iftype " + p.first->text + " <: Z then Br1" + suffix + ".f[Z, A]()\n"
    "    elseif " + p.second->text + " <: Z then Br2" + suffix +
    ".f[Z, A]()\n"
    "    else Br0" + suffix + ".f[Z, A]() end\n";

  for(const std::string& zc : p.z->members)
  {
    for(const std::string& ac : p.a->members)
      calls += "    P" + suffix + ".f[C " + zc + ", C " + ac + "]()\n";
  }
}

static batch_kind_t classify_iftype_condition(const two_forms_t& p)
{
  two_forms_summary_t s = summarize_two_forms(p);
  return (s.first_holds_once && s.second_holds_once) ? BATCH_VALID :
    BATCH_SINGLETON;
}

static uint64_t iftype_condition_expected(const two_forms_t& p,
  const std::string& zc, const std::string& ac)
{
  return (p.first->apply(ac) == zc) ? FIRST :
    (p.second->apply(ac) == zc) ? SECOND : DEFAULT;
}

class IftypeGuardOracleTest : public GuardOracleBase,
  public testing::WithParamInterface<batch_t<two_forms_t>>
{};

// The conditions of an `iftype` expression. Each branch calls f in a primitive
// of its own, so the reached f shows the branch and the type arguments.
TEST_P(IftypeGuardOracleTest, CallsRunTheBranchThatTheTruthTableGives)
{
  const auto& batch = GetParam();

  if(batch.kind == BATCH_VALID)
  {
    DO(run_valid_batch(batch.cases, "Br",
      [](const two_forms_t& p, const std::string& s, std::string& d,
        std::string& c)
      {
        emit_iftype_condition(p, s, d, c);
      },
      [this](const two_forms_t& p, const std::string& s,
        const reached_map_t& reached)
      {
        size_t branch_calls[3] = {0, 0, 0};

        for(const std::string& zc : p.z->members)
        {
          for(const std::string& ac : p.a->members)
            branch_calls[iftype_condition_expected(p, zc, ac)]++;
        }

        auto expect = [&p](const std::string& zc, const std::string& ac)
        {
          return iftype_condition_expected(p, zc, ac);
        };
        check_owner_calls(reached, ("Br0" + s).c_str(), branch_calls[DEFAULT],
          expect);
        check_owner_calls(reached, ("Br1" + s).c_str(), branch_calls[FIRST],
          expect);
        check_owner_calls(reached, ("Br2" + s).c_str(), branch_calls[SECOND],
          expect);
      }));
    return;
  }

  ASSERT_EQ(BATCH_SINGLETON, batch.kind);
  ASSERT_EQ((size_t)1, batch.cases.size());
  const two_forms_t& p = batch.cases[0];
  std::string decls = ORACLE_PRELUDE;
  std::string calls;
  emit_iftype_condition(p, "", decls, calls);
  std::string src = wrap_main(decls, calls);
  two_forms_summary_t s = summarize_two_forms(p);
  size_t branch_calls[3] = {0, 0, 0};

  for(const std::string& zc : p.z->members)
  {
    for(const std::string& ac : p.a->members)
      branch_calls[iftype_condition_expected(p, zc, ac)]++;
  }

  auto expect = [&p](const std::string& zc, const std::string& ac)
  {
    return iftype_condition_expected(p, zc, ac);
  };

  SCOPED_TRACE(src);
  DO(test_compile_or_error(src.c_str(), "reach"));

  if(program == NULL)
  {
    DO(check_errors(src, {{" then Br1", s.first_holds_once, false},
      {" then Br2", s.second_holds_once, false}}));
    return;
  }

  DO(check_calls(branch_calls[DEFAULT], expect, "Br0"));
  DO(check_calls(branch_calls[FIRST], expect, "Br1"));
  DO(check_calls(branch_calls[SECOND], expect, "Br2"));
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
  testing::ValuesIn(make_batches(iftype_conditions(),
    classify_iftype_condition)),
  case_name());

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

TEST(GuardOracleBatchingTest, CoversAllSelectedCases)
{
  auto check_suite = [](const auto& raw, auto classify)
  {
    std::multiset<std::string> selected;

    for(const auto& c : to_run(raw))
      selected.insert(testing::PrintToString(c));

    std::multiset<std::string> batched;

    for(const auto& b : make_batches(raw, classify))
    {
      if(b.kind == BATCH_SINGLETON)
      {
        EXPECT_EQ((size_t)1, b.cases.size());
      } else {
        EXPECT_FALSE(b.cases.empty());
        EXPECT_LE(b.cases.size(), ORACLE_BATCH_SIZE);
      }

      for(const auto& c : b.cases)
        batched.insert(testing::PrintToString(c));
    }

    EXPECT_EQ(selected, batched);
  };

  check_suite(guard_pairs(), classify_guard_pair);
  check_suite(related_guards(), classify_related_guard);
  check_suite(bound_guards(), classify_bound_guard);
  check_suite(or_guards(), classify_or_guard);
  check_suite(single_guards(), classify_single_guard);
  check_suite(shared_guards(), classify_shared_guard);
  check_suite(spelling_cases(), classify_spelling_case);
  check_suite(iftype_conditions(), classify_iftype_condition);
}
