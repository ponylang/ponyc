#include <gtest/gtest.h>
#include <platform.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>

#include "util.h"

// Whether a type argument can be an iso^ or a trn^. Only a constraint with
// #send* or #any* accepts one.

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))
#define TEST_ERRORS(src, ...) \
  { \
    const char* errs[] = {__VA_ARGS__, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); \
  }

static const char* const outside =
  "type argument is outside its constraint";

static const char* const tag_origin =
  "can't be a viewpoint, because it can be a tag";

static size_t next_line(const std::string& src)
{
  return (size_t)std::count(src.begin(), src.end(), '\n') + 1;
}

static std::string replace_all(std::string s, const std::string& from,
  const std::string& to)
{
  size_t pos = 0;

  while((pos = s.find(from, pos)) != std::string::npos)
  {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }

  return s;
}

static void merge_offset_lines(const std::string& header,
  const std::map<size_t, std::string>& rel_lines,
  std::map<size_t, std::string>& out)
{
  size_t offset = next_line(header) - 1;

  for(const auto& entry : rel_lines)
    out[offset + entry.first] = entry.second;
}

class EphemeralTypeargsTest : public PassTest
{
protected:
  void reset()
  {
    TearDown();
    SetUp();
  }

  void check_errors_at_lines(const std::string& src, const char* pass,
    const std::map<size_t, std::string>& expected_lines,
    const char* expected_msg, bool exact_msg = true)
  {
    ASSERT_FALSE(expected_lines.empty());
    SCOPED_TRACE(src);
    DO(test_error(src.c_str(), pass));

    std::set<size_t> seen;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      auto it = expected_lines.find(e->line);
      std::string ctx = (it != expected_lines.end()) ?
        (" (" + it->second + ")") : "";

      if(exact_msg)
        EXPECT_STREQ(expected_msg, e->msg) << "at line " << e->line << ctx;
      else
        EXPECT_NE((const char*)NULL, strstr(e->msg, expected_msg))
          << "Actual error at line " << e->line << ctx << ": " << e->msg
          << "\nExpected substring: " << expected_msg;

      if(it == expected_lines.end())
      {
        ADD_FAILURE() << "Unexpected error at line " << e->line << ": "
          << e->msg;
      }
      else if(!seen.insert(e->line).second)
      {
        ADD_FAILURE() << "Duplicate error at line " << e->line << ctx << ": "
          << e->msg;
      }
    }

    for(const auto& entry : expected_lines)
    {
      if(seen.count(entry.first) == 0)
      {
        ADD_FAILURE() << "Missing expected error at line " << entry.first
          << " (" << entry.second << ")";
      }
    }
  }
};

typedef struct constraint_t
{
  const char* text;
  bool iso;
  bool iso_eph;
  bool trn;
  bool trn_eph;
} constraint_t;

// What each constraint accepts of C iso, C iso^, C trn and C trn^.
static const constraint_t constraints[] =
{
  {"",               true,  false, true,  false},
  {": #any",         true,  false, true,  false},
  {": Any #any",     true,  false, true,  false},
  {": C #any",       true,  false, true,  false},
  {": #send",        true,  false, false, false},
  {": Any #send",    true,  false, false, false},
  {": C iso",        true,  false, false, false},
  {": C trn",        false, false, true,  false},
  {": (C iso | C trn)", true, false, true, false},
  {": #send*",       true,  true,  false, false},
  {": Any #send*",   true,  true,  false, false},
  {": #any*",        true,  true,  true,  true},
  {": C #any*",      true,  true,  true,  true},
  {": (C iso | C #send*)", true, true, false, false},
};

enum constraint_shape_t
{
  SHAPE_FIELD,
  SHAPE_METHOD,
  SHAPE_DEFAULT,
  SHAPE_TRAIT,
  SHAPE_ALIAS
};

static const char* const constraint_shape_names[] =
{
  "field", "method", "default", "trait", "alias"
};

static void emit_constraint_shape(constraint_shape_t shape,
  const constraint_t& c, const char* arg, const std::string& tag,
  std::string& decls, std::string& body,
  std::map<size_t, std::string>* decl_lines = NULL,
  std::map<size_t, std::string>* body_lines = NULL)
{
  std::string param = std::string("[A") + c.text + "]";
  std::string label = std::string(constraint_shape_names[shape]) + " [A" +
    c.text + "] with " + arg;

  switch(shape)
  {
    case SHAPE_FIELD:
      decls += "class G" + tag + param + "\nclass H" + tag + "\n";
      if(decl_lines != NULL)
        (*decl_lines)[next_line(decls)] = label;
      decls += "  var g: (G" + tag + "[" + arg + "] | None) = None\n";
      body += "    H" + tag + "\n";
      break;

    case SHAPE_METHOD:
      decls += "primitive P" + tag + "\n  fun f" + param + "() => None\n";
      if(body_lines != NULL)
        (*body_lines)[next_line(body)] = label;
      body += "    P" + tag + ".f[" + arg + "]()\n";
      break;

    case SHAPE_DEFAULT:
      // The compiler checks a default type argument where a type uses it.
      decls += "class G" + tag + "[A" + c.text + " = " + arg + "]\n"
        "class H" + tag + "\n";
      if(decl_lines != NULL)
        (*decl_lines)[next_line(decls)] = label;
      decls += "  var g: (G" + tag + " | None) = None\n";
      body += "    H" + tag + "\n";
      break;

    case SHAPE_TRAIT:
      decls += "trait T" + tag + param + "\n";
      if(decl_lines != NULL)
        (*decl_lines)[next_line(decls)] = label;
      decls += "class H" + tag + " is T" + tag + "[" + arg + "]\n";
      body += "    H" + tag + "\n";
      break;

    case SHAPE_ALIAS:
      decls += "type Al" + tag + " is " + arg + "\n"
        "primitive P" + tag + "\n  fun f" + param + "() => None\n";
      if(body_lines != NULL)
        (*body_lines)[next_line(body)] = label;
      body += "    P" + tag + ".f[Al" + tag + "]()\n";
      break;
  }
}

TEST_F(EphemeralTypeargsTest, TypeArgumentMatchesTheConstraintExactly)
{
  const char* args[] = {"C iso", "C iso^", "C trn", "C trn^"};
  const constraint_shape_t shapes[] =
  {
    SHAPE_FIELD, SHAPE_METHOD, SHAPE_DEFAULT, SHAPE_TRAIT, SHAPE_ALIAS
  };
  const char* const shape_tags[] = {"F", "M", "D", "T", "A"};

  {
    std::string decls = "class C\n";
    std::string body;
    size_t id = 0;

    for(const constraint_t& c : constraints)
    {
      const bool ok[] = {c.iso, c.iso_eph, c.trn, c.trn_eph};

      for(int i = 0; i < 4; i++)
      {
        if(!ok[i])
          continue;

        std::string k = std::to_string(id++);

        for(constraint_shape_t shape : shapes)
        {
          emit_constraint_shape(shape, c, args[i],
            std::string(shape_tags[shape]) + k, decls, body);
        }
      }
    }

    std::string src = decls + "actor Main\n  new create(env: Env) =>\n" + body;
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }

  // Group invalid cases by shape so PASS_NAME_RESOLUTION and PASS_EXPR errors
  // do not mask each other.
  for(constraint_shape_t shape : shapes)
  {
    reset();
    std::string decls = "class C\n";
    std::string body;
    std::map<size_t, std::string> expected_lines;
    std::map<size_t, std::string> body_lines;
    size_t id = 0;

    for(const constraint_t& c : constraints)
    {
      const bool ok[] = {c.iso, c.iso_eph, c.trn, c.trn_eph};

      for(int i = 0; i < 4; i++)
      {
        if(ok[i])
          continue;

        emit_constraint_shape(shape, c, args[i], std::to_string(id++), decls,
          body, &expected_lines, &body_lines);
      }
    }

    std::string header = decls + "actor Main\n  new create(env: Env) =>\n";
    merge_offset_lines(header, body_lines, expected_lines);
    DO(check_errors_at_lines(header + body, "ir", expected_lines, outside));
  }
}

// A set that has no iso and no trn has nothing for a ^ to change.
TEST_F(EphemeralTypeargsTest, SetWithoutIsoAndTrnRejectsEphemeral)
{
  std::string decls = "class C\n";
  std::string body;
  std::map<size_t, std::string> body_lines;
  size_t id = 0;

  for(const char* set : {"#read", "#share", "#alias"})
  {
    for(const char* arg : {"C iso^", "C trn^"})
    {
      std::string k = std::to_string(id++);
      decls += std::string("primitive P") + k + "\n  fun f[A: " + set +
        "]() => None\n";
      body_lines[next_line(body)] = std::string(set) + " with " + arg;
      body += std::string("    P") + k + ".f[" + arg + "]()\n";
    }
  }

  std::string header = decls + "actor Main\n  new create(env: Env) =>\n";
  std::map<size_t, std::string> expected_lines;
  merge_offset_lines(header, body_lines, expected_lines);
  DO(check_errors_at_lines(header + body, "ir", expected_lines, outside));
}

// ref^ and the like are the same as ref.
TEST_F(EphemeralTypeargsTest, EphemeralOfOtherCapabilityIsAccepted)
{
  std::string src =
    "class C\n"
    "primitive P\n"
    "  fun f[A]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  for(const char* arg : {"C ref^", "C val^", "C box^", "C tag^"})
    src += std::string("    P.f[") + arg + "]()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(EphemeralTypeargsTest, TupleHoldsAnEphemeralElement)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun plain[A]() => None\n"
    "  fun star[A: #any*]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.star[(C iso^, U8)]()\n"
    "    P.star[(U8, (C trn^, U8))]()\n"
    "    P.plain[(C iso, U8)]()\n"
    "    P.plain[(C iso^, U8)]()\n"
    "    P.plain[(U8, (C trn^, U8))]()\n"
    "    P.plain[(C iso^ | None)]()\n";

  TEST_ERRORS(src, outside, outside, outside);
}

// The type argument is a type parameter, which can be an iso^ if its own
// constraint accepts one.
TEST_F(EphemeralTypeargsTest, TypeParameterAsTypeArgument)
{
  const char* src =
    "primitive P\n"
    "  fun plain[A]() => None\n"
    "  fun star[A: #any*]() => None\n"
    "  fun ok1[A]() => plain[A]()\n"
    "  fun ok2[A]() => star[A^]()\n"
    "  fun ok3[A: #any*]() => star[A]()\n"
    "  fun ok4[A: #any*]() => plain[A!]()\n"
    "  fun ok5[A: #read]() => plain[A^]()\n"
    "  fun bad1[A]() => plain[A^]()\n"
    "  fun bad2[A: #any*]() => plain[A]()\n"
    "  fun bad3[A: #send*]() => plain[A]()\n"
    "  fun bad4[A: Any iso]() => plain[A^]()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS(src, outside, outside, outside, outside);
}

// The constraint of D is the type argument for A.
TEST_F(EphemeralTypeargsTest, ConstraintIsAnotherTypeParameter)
{
  const char* src =
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun h[A: #any*, B: A]() => None\n"
    "  fun ok1[A: Any #any]() => h[A, A]()\n"
    "  fun ok2[A: Any #any]() => h[A^, A^]()\n"
    "  fun ok3[A: #any*]() => h[(A | None), A]()\n"
    "  fun bad1[A: Any #any]() => h[A, A^]()\n"
    "  fun bad2[A: Any #any]() => h[A^, A]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.ok1[C iso]()\n"
    "    P.ok2[C iso]()\n"
    "    P.ok3[C iso^]()\n"
    "    P.h[(C iso^ | D iso^), C iso^]()\n"
    "    P.h[(C iso | D iso^), C iso^]()\n";

  TEST_ERRORS(src, outside, outside, outside);
}

// The compiler infers the type of the argument without its ^.
TEST_F(EphemeralTypeargsTest, InferredTypeArgumentHasNoEphemeral)
{
  const char* src =
    "class C\n"
    "class Box[A]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[C iso] = Box(recover iso C end)\n";

  TEST_COMPILE(src);
}

TEST_F(EphemeralTypeargsTest, BuiltinPointerTypes)
{
  const char* src =
    "use @f1[None](x: Pointer[S iso^])\n"
    "use @f2[NullablePointer[S iso^]]()\n"
    "use @f3[None](x: NullablePointer[S iso])\n"
    "struct S\n"
    "  var x: U8 = 0\n"
    "type Eph is S iso^\n"
    "interface Ok\n"
    "  fun a(): Array[String iso]\n"
    "  fun b(): Pointer[String iso]\n"
    "  fun c(): NullablePointer[S iso]\n"
    "interface Bad\n"
    "  fun a(): Array[String iso^]\n"
    "  fun b(): Pointer[String trn^]\n"
    "  fun c(): NullablePointer[S iso^]\n"
    "  fun d(): NullablePointer[Eph]\n"
    "  fun e(): Array[(U8, String iso^)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n";

  TEST_ERRORS(src, outside, outside, outside, outside, outside, outside,
    outside);
}

// The type argument is what a view gives for each type argument of A.
TEST_F(EphemeralTypeargsTest, ViewAsTypeArgument)
{
  struct { const char* params; const char* arg; bool ok;
    const char* error; } rows[] =
  {
    {"A: C iso", "A->C iso", true, nullptr},
    {"A: C iso", "A^->C iso", false, outside},
    {"A: C #any", "A^->C iso", false, tag_origin},
    {"A: C #read", "A^->C iso", true, nullptr},
    {"A: C #any", "ref->C iso^", false, outside},
    {"A: C #any", "box->C iso^", true, nullptr},
    {"A: C #any", "A->C ref", false, tag_origin},
    {"A: C #read", "A->C ref", true, nullptr},
  };

  {
    std::string src = "class C\nclass G[X]\n";
    size_t id = 0;

    for(const auto& row : rows)
    {
      if(!row.ok)
        continue;

      std::string k = std::to_string(id++);
      src += "primitive P" + k + "\n"
        "  fun g[X]() => None\n"
        "  fun f1[" + std::string(row.params) + "]() => g[" + row.arg + "]()\n"
        "  fun f2[" + std::string(row.params) + "](x: G[" + row.arg +
        "]) => None\n";
    }

    src += "actor Main\n  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }

  // Split error cases by expected message so PASS_FLATTEN (tag_origin) errors
  // do not stop compilation before PASS_EXPR checks outside errors.
  const struct { const char* msg; bool exact; } error_groups[] =
  {
    {outside, true},
    {tag_origin, false},
  };

  size_t expected_error_rows = 0;

  for(const auto& row : rows)
  {
    if(!row.ok)
      expected_error_rows++;
  }

  size_t matched_error_rows = 0;

  for(const auto& group : error_groups)
  {
    reset();
    std::string src = "class C\nclass G[X]\n";
    std::map<size_t, std::string> expected_lines;
    size_t id = 0;

    for(const auto& row : rows)
    {
      if(row.ok)
        continue;

      ASSERT_NE((const char*)NULL, row.error);

      if(strcmp(row.error, group.msg) != 0)
        continue;

      matched_error_rows++;
      std::string k = std::to_string(id++);
      std::string label = std::string(row.params) + " -> " + row.arg;
      src += "primitive P" + k + "\n  fun g[X]() => None\n";
      expected_lines[next_line(src)] = label + " (call)";
      src += "  fun f1[" + std::string(row.params) + "]() => g[" + row.arg +
        "]()\n";
      expected_lines[next_line(src)] = label + " (param)";
      src += "  fun f2[" + std::string(row.params) + "](x: G[" + row.arg +
        "]) => None\n";
    }

    src += "actor Main\n  new create(env: Env) => None\n";
    DO(check_errors_at_lines(src, "ir", expected_lines, group.msg,
      group.exact));
  }

  ASSERT_EQ(expected_error_rows, matched_error_rows);
}

// A parameter is a variable, and a variable can't hold an iso^ or a trn^.
TEST_F(EphemeralTypeargsTest, ParameterCantBeEphemeral)
{
  const char* bad = "illegal type for parameter";
  const char* src =
    "primitive P\n"
    "  fun ok1[A: #read](x: A^) => None\n"
    "  fun ok2[A: #any*](x: A!) => None\n"
    "  fun ok3[A](x: A) => None\n"
    "  fun bad1[A](x: A^) => None\n"
    "  fun bad2[A: Any iso](x: A^) => None\n"
    "  fun bad3[A: #send](x: (A^, U8)) => None\n"
    "  fun bad4[A: #any*](x: A) => None\n"
    "  fun bad5[A: Any #any](x: (A^ | None)) => None\n"
    "  fun bad6[A](x: {(A^): None} val) => None\n"
    "  fun bad7[A](x: @{(A^): None}) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS(src, bad, bad, bad, bad, bad, bad, bad);
}

// The condition only holds for a C tag, so a T^ is never an iso^ after it.
TEST_F(EphemeralTypeargsTest, ConditionOnTagRulesOutIsoInTypeArgument)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun g[X]() => None\n"
    "  fun f[T: C #send]() =>\n"
    "    iftype T <: C tag then g[T^]() end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// TODO(#7330): this should compile, because T can only be a C tag in the
// branch. A lambda there still uses the declared constraint of T.
TEST_F(EphemeralTypeargsTest, ConditionOnTagKeepsIsoInParameter)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[T: C #send]() =>\n"
    "    iftype T <: C tag then let l = {(y: T^) => None} end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS(src, "illegal type for parameter");
}

TEST_F(EphemeralTypeargsTest, ErrorsSayWhatToDo)
{
  const char* src =
    "class C\n"
    "class G[A]\n"
    "class Arr[A: Any #any]\n"
    "  fun init[B: (A & #alias)](b: B) => None\n"
    "class Fill[A: Any #any]\n"
    "  fun apply(a: Arr[A], b: A!) => a.init[A](consume b)\n"
    "interface I\n"
    "  fun b(): G[C iso^]\n"
    "  fun c(): Array[C iso^]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint", NULL};
  const char* init[] = {"argument: A #any", "constraint: (A #any & #alias)",
    "is not a subtype of A #any", "is not a subtype of every element of",
    "A #any can be iso or trn, and #alias doesn't allow that", NULL};
  const char* generic[] = {"argument: C iso^", "constraint: #any",
    "C iso^ is ephemeral, and the type parameter doesn't allow iso^",
    "remove the ^, or give the type parameter a constraint with #any*", NULL};
  const char* builtin[] = {
    "C iso^ is ephemeral, and the type parameter doesn't allow iso^",
    "remove the ^", NULL};
  const char** frames[] = {generic, builtin, init, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));

  reset();
  const char* param_src =
    "primitive P\n"
    "  fun a[A](x: A^) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  const char* param_errs[] = {"illegal type for parameter", NULL};
  const char* param[] = {"If it has a ^, remove that", NULL};
  const char** param_frames[] = {param, NULL};
  DO(test_expected_error_frames(param_src, "verify", param_errs,
    param_frames));
}

// A capability on an alias replaces the capability and the modifier that the
// type has, so Al[X] iso and Id[X] iso are an iso for each X. If the body had
// one type and the caller another, each of these would give a tag as an iso, or
// two references to one iso.
TEST_F(EphemeralTypeargsTest, CapabilityOnAnAliasReplacesTheModifier)
{
  const char* prelude =
    "class C\n"
    "class Sink\n"
    "  fun ref apply(c: C iso) => None\n"
    "type Id[X: #any*] is X\n"
    "type Al[X: #any*] is X!\n"
    "type Iso[X: #any*] is Id[X] iso\n"
    "type View[X: #any*] is ref->Iso[X]\n";

  const struct
  {
    const char* body;
    const char* call;
    const char* error;
  } tests[] = {
    {"fun f[X: C #any*](x: Al[X] iso): C iso^ => consume x",
      "P.f[C iso](t)", "argument not assignable to parameter"},
    {"fun f[X: C #any*](x: Al[X] iso): C iso^ => consume x",
      "P.f[C iso](consume i)", NULL},
    {"fun f[X: C #any*](x: Al[X] iso): C iso^ => consume x",
      "P.f[C iso^](consume i)", NULL},
    {"fun f[X: C #any*](x: Al[X] trn): C trn^ => consume x",
      "P.f[C trn](t)", "argument not assignable to parameter"},
    {"fun f[X: C #send*](x: Al[X] iso): C iso^ => consume x",
      "P.f[C iso](t)", "argument not assignable to parameter"},
    {"fun f[X: C #any*](x: Iso[X], k: {ref(Iso[X]!)}) => (k(x), k(x))",
      "P.f[C iso^](consume i, Sink)", "argument not assignable to parameter"},
    {"fun f[X: C #any*](x: View[X], k: {ref(View[X]!)}) => (k(x), k(x))",
      "P.f[C iso^](consume i, Sink)", "argument not assignable to parameter"},
    {"fun f[X: C #any*](m: {(): Iso[X]^}, k: {ref(Iso[X]!)}) =>\n"
      "    let x: Iso[X] = m()\n"
      "    (k(x), k(x))",
      "P.f[C iso^]({(): C iso^ => recover C end}, Sink)",
      "argument not assignable to parameter"},
    {"fun g[A: C #any](m: {(): A^}, k: {ref(A!)}) => k(m())\n"
      "  fun f[X: C #any*](m: {(): Iso[X]^}, k: {ref(Iso[X]!)}) =>\n"
      "    g[Iso[X]](m, k)",
      "P.f[C iso^]({(): C iso^ => recover C end}, Sink)",
      "argument not assignable to parameter"}
  };

  {
    std::string decls = prelude;
    std::string main_calls;
    std::string main_runs;
    size_t id = 0;

    for(const auto& test : tests)
    {
      if(test.error != NULL)
        continue;

      std::string k = std::to_string(id++);
      decls += "primitive P" + k + "\n  " + test.body + "\n";
      main_calls += "    run" + k + "()\n";
      main_runs += "  fun run" + k + "() =>\n"
        "    let i: C iso = recover C end\n"
        "    let t: C tag = C\n"
        "    " + replace_all(test.call, "P.", "P" + k + ".") + "\n";
    }

    std::string src = decls + "actor Main\n  new create(env: Env) =>\n" +
      main_calls + main_runs;
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }

  {
    reset();
    const char* const expected_err = "argument not assignable to parameter";
    std::string decls = prelude;
    std::string main_calls;
    std::string main_runs;
    std::map<size_t, std::string> run_lines;
    size_t id = 0;

    for(const auto& test : tests)
    {
      if(test.error == NULL)
        continue;

      ASSERT_STREQ(expected_err, test.error);
      std::string k = std::to_string(id++);
      decls += "primitive P" + k + "\n  " + test.body + "\n";
      main_calls += "    run" + k + "()\n";
      main_runs += "  fun run" + k + "() =>\n"
        "    let i: C iso = recover C end\n"
        "    let t: C tag = C\n";
      run_lines[next_line(main_runs)] = "P" + k + ": " + test.call;
      main_runs += "    " + replace_all(test.call, "P.", "P" + k + ".") + "\n";
    }

    std::string header = decls + "actor Main\n  new create(env: Env) =>\n" +
      main_calls;
    std::map<size_t, std::string> expected_lines;
    merge_offset_lines(header, run_lines, expected_lines);
    DO(check_errors_at_lines(header + main_runs, "verify", expected_lines,
      expected_err));
  }
}

// If the constraints allowed an iso^, each of these would give two references
// to one iso.
TEST_F(EphemeralTypeargsTest, BodyCantDuplicateAnEphemeral)
{
  // The body is checked with A! as a tag. For an iso^, A! is an iso.
  const char* cell =
    "class C\n"
    "class Cell[A: Any #any]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "  fun get(): this->A! => a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cell = Cell[C iso^](recover iso C end)\n"
    "    let x: C iso = cell.get()\n"
    "    let y: C iso = cell.get()\n";

  TEST_ERRORS(cell, outside);

  reset();

  // The same class with #any* stores an A!, so get() returns an A!!.
  const char* star =
    "class C\n"
    "class Cell[A: Any #any*]\n"
    "  let a: A!\n"
    "  new create(a': A!) => a = consume a'\n"
    "  fun get(): this->A! => a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cell = Cell[C iso^](recover iso C end)\n"
    "    let x: C iso = cell.get()\n";

  TEST_ERRORS(star, "right side must be a subtype of left side");
}

TEST_F(EphemeralTypeargsTest, IftypeConditionIsExact)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A: C #any*](): U8 =>\n"
    "    iftype A <: C iso^ then 1\n"
    "    elseif A <: C iso then 2\n"
    "    elseif A <: C trn^ then 3\n"
    "    elseif A <: C trn then 4\n"
    "    else 5 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C iso^]()\n"
    "    P.f[C iso]()\n"
    "    P.f[C trn^]()\n"
    "    P.f[C trn]()\n"
    "    P.f[C val]()\n";

  TEST_COMPILE(src);
}

// After the condition, A fits what the condition names.
TEST_F(EphemeralTypeargsTest, IftypeNarrowsToWhatItNames)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun plain[A: C iso]() => None\n"
    "  fun star[A: C #send*]() => None\n"
    "  fun ok1[A: C #any*]() => iftype A <: C iso then plain[A]() end\n"
    "  fun ok2[A: C #any*]() => iftype A <: C iso^ then star[A]() end\n"
    "  fun bad[A: C #any*]() => iftype A <: C iso^ then plain[A]() end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.ok1[C iso]()\n"
    "    P.ok2[C iso^]()\n";

  TEST_ERRORS(src, outside);
}

// A capability set doesn't say what a value's type is, so these behave as a
// type parameter without a constraint does.
TEST_F(EphemeralTypeargsTest, MatchOnTypeParameterWithOnlyACapabilitySet)
{
  const std::string aliased =
    "  fun f[PARAMS](x: (A! | None)): U8 =>\n"
    "    match x | let c: PATTERN => 1 else 2 end\n";
  const std::string concrete =
    "  fun f[PARAMS](x: (C | None)): U8 =>\n"
    "    match x | let c: PATTERN => 1 else 2 end\n";
  const std::string ephemeral =
    "  fun f[PARAMS](g: {(): (A^ | None)}): U8 =>\n"
    "    match g() | let a: PATTERN => 1 else 2 end\n";

  // Each row has a match that is unsafe for some type argument, and one that is
  // safe for all of them.
  struct
  {
    const std::string& fun;
    const char* unsafe_params;
    const char* unsafe_pattern;
    const char* safe_params;
    const char* safe_pattern;
  } const rows[] = {
    {aliased, "A", "C", "A", "C tag"},
    {aliased, "A: #any", "C", "A: #any", "C tag"},
    {aliased, "A: Any #any", "C", "A: Any #any", "C tag"},
    {aliased, "A: #send", "C", "A: #send", "C tag"},
    {aliased, "A: #any*", "C", "A: #any*", "C tag"},
    {aliased, "A: #send*", "C", "A: #send*", "C tag"},
    {aliased, "B: #any*, A: (B & #alias)", "C", "B: #any*, A: (B & #alias)",
      "C tag"},

    // A member that is only a set makes a union one that allows any type.
    {aliased, "A: (#share | C ref)", "C", "A: (#share | C ref)", "C tag"},
    {ephemeral, "A: (#any | C val)", "A", "A: (#share | C val)", "A"},

    // The pattern is the type parameter.
    {concrete, "A: #read", "A", "A: #share", "A"},
    {ephemeral, "A: #send", "A", "A: #send", "A!"},

    // The set is in another type parameter's constraint, or behind an alias.
    {ephemeral, "B: #any, A: (B & #send)", "A", "B: #any, A: (B & #share)",
      "A"},
    {ephemeral, "B: #any, A: (Id[B] & #send)", "A",
      "B: #any, A: (Id[B] & #share)", "A"},
    {ephemeral, "B, A: Id[B]", "A", "B: #share, A: Id[B]", "A"}
  };

  const std::string types =
    "class val C\n"
    "type Id[X: #any] is X\n";
  std::string unsafe = types;
  std::string safe = types;
  std::map<size_t, std::string> expected_lines;
  size_t id = 0;

  for(const auto& row : rows)
  {
    std::string name = "primitive P" + std::to_string(id++) + "\n";
    unsafe += name + replace_all(replace_all(row.fun, "PARAMS",
      row.unsafe_params), "PATTERN", row.unsafe_pattern);
    safe += name + replace_all(replace_all(row.fun, "PARAMS",
      row.safe_params), "PATTERN", row.safe_pattern);
    expected_lines[next_line(unsafe) - 1] = row.unsafe_params;
  }

  const char* const actor = "actor Main\n  new create(env: Env) => None\n";
  unsafe += actor;
  safe += actor;

  DO(check_errors_at_lines(unsafe, "expr", expected_lines,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone"));

  reset();
  SCOPED_TRACE(safe);
  TEST_COMPILE(safe.c_str());
}

// `(A & #alias)` accepts what fits both.
TEST_F(EphemeralTypeargsTest, CapabilitySetInAnIntersection)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A: #any*, B: (A & #alias)]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C, C]()\n"
    "    P.f[C val, C val]()\n"
    "    P.f[(C | None), C]()\n"
    "    P.f[C iso, C iso]()\n"
    "    P.f[C iso^, C iso^]()\n"
    "    P.f[C val, C ref]()\n";

  TEST_ERRORS(src, outside, outside, outside);
}
