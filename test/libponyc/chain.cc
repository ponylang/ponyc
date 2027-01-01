#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include <algorithm>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }


enum { ISO, TRN, REF, BOX, VAL, TAG, ISO_EPH, TRN_EPH, NOT_CALLABLE };
static const char* const caps[] = {"iso", "trn", "ref", "box", "val", "tag"};

// The rules for one method in design/PONY_LANGUAGE_DESIGN.md, "Chaining
// receivers (`.>`)": chained[no argument][trn^ receiver][method]. The first
// half is for an argument that isn't safe to write into the receiver.
static const int chained[2][2][6] =
{
  {
    {TAG, BOX, REF, BOX, VAL, ISO_EPH},
    {NOT_CALLABLE, BOX, REF, TRN_EPH, VAL, TRN_EPH}
  },
  {
    {TAG, BOX, ISO_EPH, ISO_EPH, VAL, ISO_EPH},
    {NOT_CALLABLE, BOX, TRN_EPH, TRN_EPH, VAL, TRN_EPH}
  }
};

static bool is_unique(int cap)
{
  return (cap == ISO_EPH) || (cap == TRN_EPH);
}

// Whether a value with capability `cap` can be used as a `to`.
static bool converts(int cap, int to)
{
  if(is_unique(cap))
    return (cap == ISO_EPH) || (to != ISO);

  return (to == TAG) || (to == cap) || ((to == BOX) && (cap != TAG));
}

static const char* const wrong_result = "function body isn't the result type";
static const char* const wrong_let =
  "right side must be a subtype of left side";
static const char* const wrong_receiver =
  "receiver type is not a subtype of target type";

struct rejected_t
{
  std::string name;
  const char* message;
};

class ChainTest : public PassTest
{
protected:
  // `src` is `prelude` and then one case on each line. `cases` holds the cases,
  // in order. Each case has exactly one error.
  void every_case_is_an_error(const std::string& prelude,
    const std::string& src, const std::vector<rejected_t>& cases)
  {
    DO(test_error(src.c_str(), "expr"));

    errormsg_t* e = errors_get_first(opt.check.errors);
    size_t line = 1;

    for(char c : prelude)
      line += (c == '\n') ? 1 : 0;

    for(auto& c : cases)
    {
      ASSERT_NE((void*)NULL, e) << c.name;
      ASSERT_EQ(line++, e->line) << c.name;
      ASSERT_STREQ(c.message, e->msg) << c.name;
      e = e->next;
    }

    ASSERT_EQ((void*)NULL, e);
  }
};


TEST_F(ChainTest, Chain_AliasRefcap)
{
  const char* src =
    "class C\n"
    "  fun tag x() => None\n"

    "  fun apply() =>\n"
    "    let r: C ref = C\n"
    "    let r2: C ref = r.>x()\n"
    "    let v: C val = C\n"
    "    let v2: C val = v.>x()\n"
    "    let b: C box = C\n"
    "    let b2: C box = b.>x()\n"
    "    let t: C tag = C\n"
    "    let t2: C tag = t.>x()";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_UniqueRefcap)
{
  const char* src =
    "class C\n"
    "  fun ref x() => None\n"

    "  fun apply() =>\n"
    "    let i: C iso = C\n"
    "    let i2: C iso = i.>x()\n"
    "    let t: C trn = C\n"
    "    let t2: C trn = t.>x()";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_UniqueEphRecoverCall)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref x() => None\n"

    "  fun apply() =>\n"
    "    let i: C iso = C.>x()\n"
    "    let t: C trn = C.trn_create().>x()";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_UniqueEphSubtypeMethodCap)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun tag x(c: C ref) => None\n"
    "  fun box y(c: C ref) => None\n"

    "  fun apply() =>\n"
    "    let r: C ref = C\n"
    "    let i: C iso = C.>x(r)\n"
    "    let t: C trn = C.trn_create().>y(r)";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_UniqueEphSameMethodCap)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun iso x() => None\n"
    "  fun trn y() => None\n"

    "  fun apply() =>\n"
    "    let i: C iso = C.>x()\n"
    "    let t: C trn = C.trn_create().>y()";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_IsoTrnMethodIsNotMutable)
{
  // `keep` stores the receiver as a val, so nothing can change it afterwards.
  const char* src =
    "class C\n"
    "  var n: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun trn keep(d: D ref) => d.c = consume this\n"
    "  fun ref set(n': U64) => n = n'\n"
    "class D\n"
    "  var c: (C val | None) = None\n"

    "  fun ref apply() =>\n"
    "    C.>keep(this).>set(1)";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(ChainTest, Chain_UniqueReceiversFollowDesignRules)
{
  struct { const char* params; const char* type; const char* expr; bool trn; }
    receivers[] =
  {
    {"", "K iso", "consume x", false},
    {"", "K trn", "consume x", true},
    {"", "Alias", "consume x", false},
    {"", "(I iso & J iso)", "consume x", false},
    {"", "(K iso | L iso)", "consume x", false},
    {"[A: K iso]", "A", "consume x", false},
    {"[A: K trn]", "A", "consume x", true},
    {"[A: K trn]", "iso->A", "consume x", false},
    {"[A: K iso]", "trn->A", "consume x", false},
    {"[A: K trn]", "trn->A", "consume x", true},
    {"[A: Con trn]", "A->K iso", "consume x", false},
    {"[A: Con trn]", "A->K trn", "consume x", true},
    {"[A: K trn]", "Cell[A] iso", "(consume x).item", false},
    {"[A: K trn]", "Cell[A] trn", "(consume x).item", true}
  };

  std::string methods;
  for(auto cap : caps)
  {
    methods += std::string("  fun ") + cap + " " + cap + "_m() => None\n";
    methods += std::string("  fun ") + cap + " " + cap +
      "_arg(z: Z ref) => None\n";
  }

  std::string prelude = "class Z\nclass K\n" + methods + "class L\n" + methods +
    "interface I\n" + methods + "interface J\n" + methods +
    "type Alias is K iso\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n";

  std::string valid = prelude;
  std::string invalid = prelude;
  std::vector<rejected_t> rejected;
  int id = 0;

  auto add = [&](const char* params, const std::string& body, bool ok,
    const char* message)
  {
    std::string test = std::string(params) + " " + body;
    (ok ? valid : invalid) += "class T" + std::to_string(id++) + test + "\n";

    if(!ok)
      rejected.push_back({test, message});
  };

  for(auto& r : receivers)
  {
    for(int m = 0; m < 12; m++)
    {
      bool no_arg = m >= 6;
      int cap = chained[no_arg ? 1 : 0][r.trn ? 1 : 0][m % 6];
      std::string fun = std::string("fun f(x: ") + r.type + ", z: Z ref) => ";
      std::string chain = std::string("(") + r.expr + ").>" + caps[m % 6] +
        (no_arg ? "_m()" : "_arg(z)");

      if(cap == NOT_CALLABLE)
      {
        add(r.params, fun + chain, false, wrong_receiver);
        continue;
      }

      for(int to = ISO; to <= TAG; to++)
      {
        std::string t = std::string(" ") + caps[to];
        add(r.params, fun + "let y: (K" + t + " | L" + t + " | I" + t + ") = " +
          chain, converts(cap, to), wrong_let);
        add(r.params, fun + chain + "." + caps[to] + "_m()",
          converts(cap, to), wrong_receiver);
      }
    }
  }

  TEST_COMPILE(valid.c_str());
  DO(every_case_is_an_error(prelude, invalid, rejected));
}

// Two members of an intersection that have the same method, for each pair of
// method capabilities. Also two members of a union, for each pair that a call
// accepts.
TEST_F(ChainTest, Chain_EveryMemberMethodCounts)
{
  std::string prelude = "class Z\n";

  for(auto cap : caps)
  {
    std::string methods = std::string("  fun ") + cap + " m() => None\n  fun " +
      cap + " arg(z: Z ref) => None\n";
    std::string c = cap;
    prelude += "interface I" + c + "\n" + methods + "  fun i() => None\n";
    prelude += "interface J" + c + "\n" + methods + "  fun j() => None\n";
    prelude += "class C" + c + "\n" + methods;
    prelude += "class D" + c + "\n" + methods;
  }

  std::string valid = prelude;
  std::string invalid = prelude;
  std::vector<rejected_t> rejected;
  int id = 0;

  auto add = [&](const std::string& from, const std::string& to,
    const char* call, bool ok, const char* message)
  {
    std::string test = " fun f(x: " + from + ", z: Z ref): " + to +
      " => (consume x).>" + call;
    (ok ? valid : invalid) += "class T" + std::to_string(id++) + test + "\n";

    if(!ok)
      rejected.push_back({test, message});
  };

  for(int n = 0; n < 2 * 2 * 36; n++)
  {
    int no_arg = n / 72;
    int trn = (n / 36) % 2;
    int a = (n / 6) % 6;
    int b = n % 6;
    int cap_a = chained[no_arg][trn][a];
    int cap_b = chained[no_arg][trn][b];
    const char* call = no_arg ? "m()" : "arg(z)";
    std::string from = trn ? " trn" : " iso";

    bool no_a = cap_a == NOT_CALLABLE;
    bool no_b = cap_b == NOT_CALLABLE;

    for(int to = ISO; to <= TAG; to++)
    {
      std::string t = std::string(" ") + caps[to] +
        ((to <= TRN) ? "^" : "");
      std::string ca = caps[a];
      std::string cb = caps[b];

      // An intersection's chain gives the least capability that covers each
      // member's result, so it converts to `to` only when each result does. A
      // method that the receiver can't call doesn't count.
      add("(I" + ca + from + " & J" + cb + from + ")",
        "(I" + ca + t + " & J" + cb + t + ")", call,
        !(no_a && no_b) && (no_a || converts(cap_a, to)) &&
        (no_b || converts(cap_b, to)),
        (no_a && no_b) ? wrong_receiver : wrong_result);

      // ponyc accepts a union call only when one method can stand in for the
      // other. A tag method stands in for any, and a box method for a trn, ref
      // or val one.
      if(no_a || ((a != b) && (b != TAG) && ((b != BOX) || (a == ISO))))
        continue;

      add("(C" + ca + from + " | D" + cb + from + ")",
        "(C" + ca + t + " | D" + cb + " tag)", call, converts(cap_a, to),
        wrong_result);
      add("(D" + cb + from + " | C" + ca + from + ")",
        "(D" + cb + t + " | C" + ca + " tag)", call, converts(cap_b, to),
        wrong_result);
    }
  }

  TEST_COMPILE(valid.c_str());
  DO(every_case_is_an_error(prelude, invalid, rejected));
}

// The tag method accepts every capability that the receiver can have, so the
// chain's type has to cover all of them, not only the ones that the other
// method accepts.
TEST_F(ChainTest, Chain_WeakenedTypeCoversEveryCapabilityOfReceiver)
{
  std::string prelude =
    "class Z\n"
    "class O\n"
    "interface Tag\n"
    "  fun tag m(z: Z ref) => None\n";

  for(auto cap : {"iso", "trn", "ref", "box", "val"})
    prelude += std::string("interface W") + cap + "\n  fun " + cap +
      " m(z: Z ref) => None\n  fun w() => None\n";

  // `least` is the least capability that covers every capability the receiver
  // can have. `more` is a capability that `least` doesn't convert to.
  struct
  {
    const char* params;
    const char* type;
    const char* least;
    const char* more;
    // The receiver's own type, which the chain has to weaken. NULL for a
    // receiver that can't be an iso^ or a trn^, because its chain keeps its
    // type.
    const char* kept;
  } receivers[] =
  {
    {"[A: (Tag #any & W #any)]", "A", "tag", "box", "A^"},
    {"[A: (W #any & Tag #any)]", "A", "tag", "box", "A^"},
    {"[A: (Tag #send & W #send)]", "A", "tag", "box", "A^"},
    {"[A: ((Tag #any & W #any) | Tag #any)]", "A", "tag", "box", "A^"},
    {"[B: O #read]", "B->(Tag iso & W iso)", "tag", "box",
      "B->(Tag iso^ & W iso^)"},
    {"[A: O box, B: (Tag iso & W iso)]", "A->B", "tag", "box", NULL},
    {"[A: O box, B: (Tag trn & W trn)]", "A->B", "box", "val", NULL},
    {"[A: O box, B: (Tag trn & W trn)]", "A->B", "box", "ref", NULL}
  };

  // Replace each `W` in `text` with the name of the interface whose method has
  // the capability `cap`.
  auto with_cap = [](std::string text, const std::string& cap)
  {
    for(size_t at = text.find("W "); at != std::string::npos;
      at = text.find("W ", at + 1))
      text.insert(at + 1, cap);

    return text;
  };

  std::string valid = prelude;
  std::string invalid = prelude;
  std::vector<rejected_t> rejected;
  int id = 0;

  for(auto& r : receivers)
  {
    for(auto cap : {"iso", "trn", "ref", "box", "val"})
    {
      std::string fun = std::string(r.params) + " fun f(x: " + r.type +
        ", z: Z ref)";
      std::string head = with_cap(fun, cap) + " => let y: Any ";
      std::string test = head + r.more + " = (consume x).>m(z)";
      valid += "class T" + std::to_string(id++) + head + r.least +
        " = (consume x).>m(z)\n";
      invalid += "class T" + std::to_string(id++) + test + "\n";
      rejected.push_back({test, wrong_let});

      if(r.kept == NULL)
        continue;

      test = with_cap(fun + ": " + r.kept, cap) + " => (consume x).>m(z)";
      invalid += "class T" + std::to_string(id++) + test + "\n";
      rejected.push_back({test, wrong_result});
    }
  }

  TEST_COMPILE(valid.c_str());
  DO(every_case_is_an_error(prelude, invalid, rejected));
}

TEST_F(ChainTest, Chain_EveryMemberMethodCountsInNestedTypes)
{
  std::string prelude =
    "class Z\n"
    "interface I\n"
    "  fun tag m(z: Z ref) => None\n"
    "interface J\n"
    "  fun ref m(z: Z ref) => None\n"
    "  fun j() => None\n"
    "interface K\n"
    "  fun val m(z: Z ref) => None\n"
    "  fun k() => None\n"
    "class C\n"
    "  fun tag m(z: Z ref) => None\n"
    "class D\n"
    "  fun ref m(z: Z ref) => None\n"
    "interface X\n"
    "  fun x() => None\n"
    "type JIso is J iso\n"
    "type UIso is (C iso | D iso)\n";

  struct { const char* from; const char* least; const char* more; } cases[] =
  {
    {"(I iso & J iso & K iso)", "(I box & J box & K box)",
      "(I ref & J ref & K ref)"},
    {"(I iso & JIso)", "(I ref & J ref)", "(I iso^ & J iso^)"},
    {"UIso", "(C iso^ | D ref)", "(C iso^ | D iso^)"},
    {"((I iso & J iso) | C iso)", "((I ref & J ref) | C iso^)",
      "((I iso^ & J iso^) | C iso^)"},
    {"((I iso & J iso) | C iso)", "((I ref & J ref) | C iso^)",
      "((I val & J val) | C iso^)"}
  };

  std::string valid = prelude;
  std::string invalid = prelude;
  std::vector<rejected_t> rejected;
  int id = 0;

  for(auto& c : cases)
  {
    std::string head = std::string(" fun f(x: ") + c.from + ", z: Z ref): ";
    valid += "class T" + std::to_string(id++) + head + c.least +
      " => (consume x).>m(z)\n";

    std::string test = head + c.more + " => (consume x).>m(z)";
    invalid += "class T" + std::to_string(id++) + test + "\n";
    rejected.push_back({test, wrong_result});
  }

  // The members of a union in an intersection don't chain separately.
  std::string head = " fun f[S: ((I iso | J iso) & X iso)](x: S, z: Z ref): ";
  valid += "class T" + std::to_string(id++) + head +
    "Any ref => (consume x).>m(z)\n";
  std::string test = head + "S^ => (consume x).>m(z)";
  invalid += "class T" + std::to_string(id++) + test + "\n";
  rejected.push_back({test, wrong_result});

  // X has no `m`, so the union doesn't have one, and only I's counts.
  valid += "class T" + std::to_string(id++) +
    " fun f[S: (I iso & (K iso | X iso))](x: S, z: Z ref): S^ =>"
    " (consume x).>m(z)\n";

  TEST_COMPILE(valid.c_str());
  DO(every_case_is_an_error(prelude, invalid, rejected));
}

TEST_F(ChainTest, Chain_GenericMemberMethodCounts)
{
  std::string prelude =
    "class Z\n"
    "interface I\n"
    "  fun tag g[A: Any #any](a: A) => None\n"
    "interface J\n"
    "  fun ref g[A: Any #any](a: A) => None\n"
    "  fun j() => None\n"
    "class C\n"
    "  fun iso g[A: Any #any](a: A) => None\n"
    "class T\n";

  auto src = [&](const char* isect, const char* single)
  {
    return prelude +
      "  fun f(x: (I iso & J iso), z: Z ref): (I " + isect + " & J " + isect +
      ") =>\n    (consume x).>g[Z ref](z)\n"
      "  fun g(x: (J iso & I iso), z: Z ref): (I " + isect + " & J " + isect +
      ") =>\n    (consume x).>g[Z ref](z)\n"
      "  fun h(x: C iso, z: Z ref): C " + single + " =>\n"
      "    (consume x).>g[Z ref](z)\n";
  };

  std::string good = src("ref", "tag");
  TEST_COMPILE(good.c_str());

  std::string bad = src("iso^", "iso^");
  const char* errs[] =
  {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(bad.c_str(), "ir", errs));
}

TEST_F(ChainTest, Chain_ConstraintOfMemberMethodUsesReceiver)
{
  // `this->` in a constraint is the receiver's viewpoint, and `B` in J's
  // constraint is J's type argument.
  std::string prelude =
    "class Z\n"
    "interface Src[X]\n"
    "  fun box get(): X\n"
    "class C\n"
    "  fun box n[B: Array[this->Z ref] #read]() => None\n"
    "  fun box each[B: Src[this->Z ref]](b: B) => None\n"
    "interface I1\n"
    "  new tag create()\n"
    "  fun box n[B: Array[this->Z ref] #read](z: Z ref) => None\n"
    "interface I2\n"
    "  fun tag n[B: Any #any](z: Z ref) => None\n"
    "interface I\n"
    "  fun tag g[A: Any #any](a: A) => None\n"
    "interface J[B: Any #any]\n"
    "  fun val g[A: B](a: A) => None\n"
    "  fun j() => None\n"
    "class Cell[T]\n"
    "  var item: T\n"
    "  new create(t: T) => item = consume t\n";

  std::string good = prelude +
    "class H\n"
    "  let c: C ref = C\n"
    "  fun box field() => c.>n[Array[this->Z ref] ref]()\n"
    "  fun box inferred(s: Src[this->Z ref]) => c.>each(s)\n"
    "primitive P\n"
    "  fun param[A: C #read](x: A) => x.>n[Array[A->Z ref] ref]()\n"
    "  fun arrow[A: H #read](x: A->C ref) => x.>n[Array[A->Z ref] ref]()\n"
    "  fun trn_view[B: C ref, A: Cell[B] trn](x: A) =>\n"
    "    (consume x).item.>n[Array[Z box] ref]()\n"
    "  fun trn_view_inferred[B: C ref, A: Cell[B] trn](x: A,\n"
    "    s: Src[Z box] ref)\n"
    "  =>\n"
    "    (consume x).item.>each(s)\n"
    "  fun isect[A: (I1 #read & I2 #read)](x: A, z: Z ref): A =>\n"
    "    x.>n[Array[A->Z ref] ref](z)\n"
    "  fun view[B: (I2 iso & I1 iso), A: Cell[B] trn](x: A, z: Z ref):\n"
    "    Any box => (consume x).item.>n[Array[Z ref] ref](z)\n"
    // Array[Z box] doesn't meet I1's constraint, so only I2's method counts.
    "  fun view_box[B: (I2 iso & I1 iso), A: Cell[B] trn](x: A, z: Z ref):\n"
    "    B^ => (consume x).item.>n[Array[Z box] ref](z)\n"
    "  fun meets(x: (I iso & J[Any ref] iso), z: Z ref):\n"
    "    (I val & J[Any ref] val) => (consume x).>g[Z ref](z)\n"
    "  fun fails(x: (I iso & J[Any val] iso), z: Z ref):\n"
    "    (I iso^ & J[Any val] iso^) => (consume x).>g[Z ref](z)";
  TEST_COMPILE(good.c_str());

  std::string bad = prelude +
    "primitive P\n"
    "  fun meets(x: (I iso & J[Any ref] iso), z: Z ref):\n"
    "    (I iso^ & J[Any ref] iso^) => (consume x).>g[Z ref](z)\n"
    "  fun view[B: (I2 iso & I1 iso), A: Cell[B] trn](x: A, z: Z ref):\n"
    "    B^ => (consume x).item.>n[Array[Z ref] ref](z)\n"
    "  fun nested[E: I2 iso, B: (E & I1 iso), A: Cell[B] trn](x: A,\n"
    "    z: Z ref): B^ => (consume x).item.>n[Array[Z ref] ref](z)";
  const char* errs[] = {wrong_result, wrong_result, wrong_result, NULL};
  DO(test_expected_errors(bad.c_str(), "expr", errs));
}

// A tuple can't be a member of an intersection type. The methods that use such
// a type are still checked, and their chains give no other errors.
TEST_F(ChainTest, Chain_IntersectionWithTupleMemberIsOnlyAMemberError)
{
  const char* src =
    "class Z\n"
    "interface I\n"
    "  fun tag t() => None\n"
    "  be b()\n"
    "  fun box x() => None\n"
    "  fun val v() => None\n"
    "trait T\n"
    "  fun f(x: (I tag & (U8, U8))): I tag => x.>t()\n"
    "  fun g(x: (I tag & (U8, U8))): I tag => x.>b()\n"
    "  fun h(x: (I val & (U8, U8))): I val => x.>x()\n"
    "  fun i(): I val => make().>v()\n"
    "  fun make(): (I iso^ & (Z iso^, Z iso^))";

  const char* tuple = "is a tuple type, so it can't be a member of an "
    "intersection type: only traits and interfaces can";
  const char* errs[] = {tuple, tuple, tuple, tuple, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ChainTest, Chain_NonEphemeralIntersectionKeepsItsType)
{
  const char* src =
    "interface I\n"
    "  fun tag m() => None\n"
    "interface J\n"
    "  fun val m() => None\n"
    "  fun ref j() => None\n"
    "class T\n"
    "  fun f(x: (I ref & J ref)): (I ref & J ref) => x.>m()\n"
    // A box or a tag can't call `j`.
    "  fun g(x: (I iso & J iso)) => x.>m().j()\n"
    "  fun h(x: (I trn & J trn)) => x.>m().j()";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_LocalWithoutTypeGetsEachUnionMembersType)
{
  // The chain keeps B as an iso^. A local without a written type is then an
  // (A ref | B iso), and `keep` can't take a ref argument on an iso.
  const char* prelude =
    "class Z\n"
    "class A\n"
    "  fun ref m(z: Z ref) => None\n"
    "  fun ref keep(z: Z ref) => None\n"
    "class B\n"
    "  fun tag m(z: Z ref) => None\n"
    "  fun ref keep(z: Z ref) => None\n"
    "class T\n"
    "  fun f(x: (A iso | B iso), z: Z ref) =>\n";

  std::string good = std::string(prelude) +
    "    let y: (A ref | B ref) = (consume x).>m(z)\n"
    "    y.keep(z)";
  TEST_COMPILE(good.c_str());

  std::string bad = std::string(prelude) +
    "    let y = (consume x).>m(z)\n"
    "    y.keep(z)";
  TEST_ERRORS_1(bad.c_str(),
    "receiver type is not a subtype of target type");
}

TEST_F(ChainTest, Chain_UnionMembersChainSeparately)
{
  // A box method weakens the iso^ member and keeps the trn^ member.
  const char* prelude =
    "class C\n"
    "  fun box b(c: C ref) => None\n"
    "class D\n"
    "  fun box b(c: C ref) => None\n"
    "class T\n";

  std::string good = std::string(prelude) +
    "  fun f(x: (C iso | D trn), c: C ref): (C box | D trn) =>\n"
    "    (consume x).>b(c)";
  TEST_COMPILE(good.c_str());

  std::string bad = std::string(prelude) +
    "  fun f(x: (C iso | D trn), c: C ref): (C ref | D trn) =>\n"
    "    (consume x).>b(c)";
  TEST_ERRORS_1(bad.c_str(), "function body isn't the result type");
}

TEST_F(ChainTest, Chain_ArgumentSafetyIsCheckedForEachUnionMember)
{
  // A trn is safe to write into a trn, but not into an iso.
  const char* prelude =
    "class Z\n"
    "class C\n"
    "  fun ref m(z: Z trn) => None\n"
    "class D\n"
    "  fun ref m(z: Z trn) => None\n"
    "class T\n"
    "  fun f(x: (C iso | D trn), z: Z trn): ";

  std::string good = std::string(prelude) +
    "(C ref | D trn^) => (consume x).>m(consume z)";
  TEST_COMPILE(good.c_str());

  std::string bad = std::string(prelude) +
    "(C iso^ | D trn^) => (consume x).>m(consume z)";
  TEST_ERRORS_1(bad.c_str(), "function body isn't the result type");
}

TEST_F(ChainTest, Chain_OtherMembersCountWhenOneHasABehaviour)
{
  const char* prelude =
    "interface I\n"
    "  be m()\n"
    "interface J\n"
    "  fun val m() => None\n"
    "  fun j() => None\n"
    "class T\n";

  std::string good = std::string(prelude) +
    "  fun f(x: (I iso & J iso)): (I val & J val) => (consume x).>m()\n"
    "  fun g(x: (J iso & I iso)): (I val & J val) => (consume x).>m()";
  TEST_COMPILE(good.c_str());

  std::string bad = std::string(prelude) +
    "  fun f(x: (I iso & J iso)): (I iso^ & J iso^) => (consume x).>m()\n"
    "  fun g(x: (J iso & I iso)): (I iso^ & J iso^) => (consume x).>m()";
  TEST_ERRORS_2(bad.c_str(),
    "function body isn't the result type",
    "function body isn't the result type");
}

TEST_F(ChainTest, Chain_BareMethodIsAnError)
{
  for(const char* f : {
    "f(x: C) => x.>m()",
    "f(x: A) => x.>m()",
    "f(x: (A | A2)) => x.>m()",
    "f(x: (A & A2)) => x.>m()",
    // An X is always an A in the branch.
    "f[X: (A | B)](x: X) => iftype X <: A then x.>m() end"})
  {
    SCOPED_TRACE(f);
    TearDown();
    SetUp();

    std::string src = std::string(
      "interface A\n  fun @m(): U32\n"
      "interface A2\n  fun @m(): U32\n  fun a2()\n"
      "interface B\n  fun m(): U32\n"
      "class C\n  fun @m(): U32 => 1\n"
      "primitive P\n  fun ") + f;
    TEST_ERRORS_1(src.c_str(), "a bare method cannot be chained");
  }
}

TEST_F(ChainTest, Chain_MemberBareMethodIsAnError)
{
  const char* src =
    "interface I\n"
    "  fun ref m() => None\n"
    "interface J\n"
    "  fun @m() => None\n"
    "class T\n"
    "  fun f(x: (I iso & J iso)) => (consume x).>m()\n"
    "  fun g(x: (J iso & I iso)) => (consume x).>m()";

  TEST_ERRORS_2(src,
    "can't use 'm' of",
    "can't use 'm' of");
}

TEST_F(ChainTest, Chain_GenericMemberBareMethodIsAnError)
{
  // J's method doesn't accept the type argument in `g`.
  const char* src =
    "class Z\n"
    "interface I\n"
    "  fun ref m[A: Any #any](z: Z ref) => None\n"
    "interface J\n"
    "  fun @m[A: Any val](z: Z ref) => None\n"
    "class T\n"
    "  fun f(x: (I ref & J ref), z: Z ref) => x.>m[U8](z)\n"
    "  fun g(x: (I ref & J ref), z: Z ref) => x.>m[Z ref](z)";

  TEST_ERRORS_2(src,
    "can't use 'm' of",
    "can't use 'm' of");
}

TEST_F(ChainTest, Chain_MemberMethodTheCallCannotUseDoesNotCount)
{
  // `_m` in the other package is private to it.
  add_module("other",
    "trait J\n"
    "  fun val _m() => None\n"
    "  fun j() => None\n");

  // A Z ref isn't an Any val, so the call can't use K's `g`.
  const char* src =
    "use \"other\"\n"
    "class Z\n"
    "trait I\n"
    "  fun tag _m() => None\n"
    "  fun tag g[A: Any #any](a: A) => None\n"
    "interface K\n"
    "  fun val g[A: Any val](a: A) => None\n"
    "  fun k() => None\n"
    "class T\n"
    "  fun private(x: (I iso & J iso)): (I iso^ & J iso^) =>\n"
    "    (consume x).>_m()\n"
    "  fun constraint(x: (I iso & K iso), z: Z ref): (I iso^ & K iso^) =>\n"
    "    (consume x).>g[Z ref](z)";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_MemberMethodWithOtherTypeParamCount)
{
  const char* src =
    "interface I\n"
    "  fun tag g[A: Any #any]() => None\n"
    "interface J\n"
    "  fun val g[A: Any #any, B: Any #any]() => None\n"
    "  fun j() => None\n"
    "interface K\n"
    "  fun val g() => None\n"
    "  fun k() => None\n"
    "class T\n"
    "  fun two(x: (I iso & J iso)): (I iso^ & J iso^) => (consume x).>g[U8]()\n"
    "  fun none(x: (I iso & K iso)): (I iso^ & K iso^) =>\n"
    "    (consume x).>g[U8]()\n"
    "  fun generic(x: (L iso & J iso)): (L iso^ & J iso^) => (consume x).>g()\n"
    "interface L\n"
    "  fun tag g() => None\n"
    "  fun l() => None";

  const char* error = "don't have the same number of type parameters";
  const char* errs[] = {error, error, error, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ChainTest, Chain_MembersWithEveryReceiverCapability)
{
  std::string prelude = "interface Bare\n  fun @m() => None\n";
  std::string isect;

  for(auto cap : caps)
  {
    prelude += std::string("interface I") + cap + "\n  fun " + cap +
      " m() => None\n  fun " + cap + "_only() => None\n";
    isect += std::string("I") + cap + " iso & ";
  }

  std::string good = prelude + "class T\n  fun f(x: (" +
    isect.substr(0, isect.size() - 3) + ")): Any tag => (consume x).>m()";
  TEST_COMPILE(good.c_str());

  std::string bad = prelude + "class T\n  fun f(x: (" + isect +
    "Bare iso)) => (consume x).>m()";
  TEST_ERRORS_1(bad.c_str(), "can't use 'm' of");
}

TEST_F(ChainTest, Chain_MemberConstraintUsesReceiverTypeArgs)
{
  // The type argument `T` of the receiver isn't the `T` of the method `m`.
  std::string prelude =
    "interface I[X: Any #any]\n"
    "  fun i(x: X): None\n"
    "class W[X: Any #any]\n"
    "  fun i(x: X): None => None\n"
    "interface J\n"
    "  fun tag m[T: Any #any, U: Any #any](z: Array[U8] ref) => None\n"
    "  fun j() => None\n"
    "interface E[A: Any #any]\n"
    "  fun ref m[T: Any #any, U: I[A] ref](z: Array[U8] ref) =>\n"
    "    None\n"
    "class C[A: Any #any]\n"
    "  fun ref m[T: Any #any, U: I[A] ref](z: Array[U8] ref) =>\n"
    "    C[T].>m[U8, W[T] ref](z)\n"
    "trait F[A: Any #any]\n"
    "  fun mk[T: Any #any](): (E[T] iso^ & J iso^)\n";

  std::string good = prelude +
    "  fun ref m[T: Any #any, U: I[A] ref](z: Array[U8] ref):\n"
    "    (E[T] ref & J ref) => mk[T]().>m[U8, W[T] ref](z)";
  TEST_COMPILE(good.c_str());

  std::string bad = prelude +
    "  fun ref m[T: Any #any, U: I[A] ref](z: Array[U8] ref):\n"
    "    (E[T] iso^ & J iso^) => mk[T]().>m[U8, W[T] ref](z)";
  TEST_ERRORS_1(bad.c_str(), "function body isn't the result type");
}

TEST_F(ChainTest, Chain_EveryUnionMemberCountsWhateverItsConstraint)
{
  // The call checks its type argument against B's constraint. A's method can
  // still be the one that runs.
  std::string prelude =
    "class Z\n"
    "trait val Mk\n"
    "class val P1 is Mk\n"
    "class val P2 is Mk\n"
    "interface A\n"
    "  fun ref m[T: Mk val](z: Z ref) => None\n"
    "  fun a() => None\n"
    "class B\n"
    "  fun ref m[T: (P1 val | P2 val)](z: Z ref) => None\n"
    "interface D\n"
    "  fun d() => None\n"
    "primitive P\n";

  auto src = [&](const char* a)
  {
    std::string call = " =>\n    (consume x).>m[(P1 val | P2 val)](z)\n";
    std::string cap = a;
    return prelude +
      "  fun member(x: (A iso | B iso), z: Z ref): (A " + cap + " | B " +
      cap + ")" + call +
      "  fun isect(x: ((A iso & D iso) | B iso), z: Z ref):\n    ((A " + cap +
      " & D " + cap + ") | B " + cap + ")" + call;
  };

  std::string good = src("ref");
  TEST_COMPILE(good.c_str());

  std::string bad = src("iso^");
  TEST_ERRORS_2(bad.c_str(),
    "function body isn't the result type",
    "function body isn't the result type");
}

TEST_F(ChainTest, Chain_UnionMemberNeedsAConcreteTypeArgument)
{
  // B's method can take (P1 val | P2 val). A's needs a concrete type, so the
  // call is an error whatever the order of the members.
  const char* prelude =
    "class Z\n"
    "trait val Mk\n"
    "  new val create()\n"
    "class val P1 is Mk\n"
    "  new val create() => None\n"
    "class val P2 is Mk\n"
    "  new val create() => None\n"
    "interface A\n"
    "  fun ref m[T: Mk val](z: Z ref) => None\n"
    "  fun a() => None\n"
    "class B\n"
    "  fun ref m[T: (P1 val | P2 val)](z: Z ref) => None\n"
    "primitive P\n";

  std::string src = std::string(prelude) +
    "  fun ab(x: (A ref | B ref), z: Z ref) =>\n"
    "    x.>m[(P1 val | P2 val)](z)\n"
    "  fun ba(x: (B ref | A ref), z: Z ref) =>\n"
    "    x.>m[(P1 val | P2 val)](z)\n";

  const char* err = "a constructable constraint can only be fulfilled by a "
    "concrete type argument";
  TEST_ERRORS_2(src.c_str(), err, err);

  // Each member's method can take a concrete type.
  src = std::string(prelude) +
    "  fun ab(x: (A ref | B ref), z: Z ref) => x.>m[P1](z)\n"
    "  fun ba(x: (B ref | A ref), z: Z ref) => x.m[P2](z)\n"
    "  fun partial(x: (A ref | B ref), z: Z ref) => x~m[P1](z)()\n"
    "  fun param[X: (A ref | B ref)](x: X, z: Z ref) => x.m[P1](z)\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(ChainTest, Chain_EveryUnionMemberCountsInAnIntersection)
{
  // K's method accepts the call's type argument, and A's doesn't. The union's
  // methods still count.
  std::string prelude =
    "class Z\n"
    "trait val Mk\n"
    "  new val create()\n"
    "class val P1 is Mk\n"
    "  new val create() => None\n"
    "class val P2 is Mk\n"
    "  new val create() => None\n"
    "interface A\n"
    "  fun ref m[T: Mk val](z: Z ref) => None\n"
    "  fun a() => None\n"
    "interface B\n"
    "  fun ref m[T: (P1 val | P2 val)](z: Z ref) => None\n"
    "  fun b() => None\n"
    "interface D\n"
    "  fun d() => None\n"
    // Without A's method, E's gives the union two different signatures.
    "interface E\n"
    "  fun ref m[T: Any val](z: Z ref): U8 => 0\n"
    "  fun e() => None\n"
    "interface K\n"
    "  fun tag m[T: Any #any](z: Z ref) => None\n"
    "  fun k() => None\n";

  const char* constraints[] =
  {
    "(((A iso & D iso) | B iso) & K iso)",
    "(K iso & ((A iso & D iso) | B iso))",
    "(K iso & (B iso | (A iso & D iso)))",
    "(((A iso & E iso) | B iso) & K iso)",
    // The same constraint as the first, distributed.
    "((A iso & D iso & K iso) | (B iso & K iso))"
  };

  std::string valid = prelude;
  std::string invalid = prelude;
  std::vector<rejected_t> rejected;
  int id = 0;

  for(auto c : constraints)
  {
    std::string head = std::string(" fun f[S: ") + c + "](x: S, z: Z ref): ";
    std::string call = " => (consume x).>m[(P1 val | P2 val)](z)";
    valid += "class T" + std::to_string(id++) + head + "Any ref" + call + "\n";
    invalid += "class T" + std::to_string(id++) + head + "S^" + call + "\n";
    rejected.push_back({head + "S^" + call, wrong_result});
  }

  TEST_COMPILE(valid.c_str());
  DO(every_case_is_an_error(prelude, invalid, rejected));
}

TEST_F(ChainTest, Chain_UnionInConstraintCountsWithThisInSignature)
{
  // `this` in a signature is a different type for each member of the union.
  std::string prelude =
    "class Z\n"
    "class C\n"
    "class It[T]\n"
    "interface I1\n"
    "  fun box m(z: Z ref): (It[this->C] ref | None) => None\n"
    "  fun box k(): (It[this->C] ref | None) => None\n"
    "  fun p1() => None\n"
    "interface I2\n"
    "  fun box m(z: Z ref): (It[this->C] ref | None) => None\n"
    "  fun box k(): (It[this->C] ref | None) => None\n"
    "  fun p2() => None\n"
    "interface I3\n"
    "  fun p3() => None\n"
    "interface I4\n"
    "  fun tag m(z: Z ref): None => None\n"
    "  fun tag k(): None => None\n"
    "  fun p4() => None\n"
    "interface G\n"
    "  fun iso k[T: Any #any]() => None\n"
    "  fun g() => None\n";

  const char* constraints[] =
  {
    "(I4 #any & (I1 iso | I2 ref))",
    "(I4 #any & (I1 iso | (I2 ref & I3 ref)))",
    "(I4 #any & ((I2 ref & I3 ref) | I1 iso))",
    "((I1 iso | (I2 ref & I3 ref)) & I4 #any)"
  };

  std::string valid = prelude;
  std::string invalid = prelude;
  std::vector<rejected_t> rejected;
  int id = 0;

  for(auto c : constraints)
  {
    std::string head = std::string(" fun f[A: ") + c + "](x: A, z: Z ref): ";
    std::string call = " => (consume x).>m(z)";
    valid += "class T" + std::to_string(id++) + head + "Any tag" + call + "\n";
    invalid += "class T" + std::to_string(id++) + head + "A^" + call + "\n";
    rejected.push_back({head + "A^" + call, wrong_result});
  }

  // The call has no type arguments, so G's method doesn't count.
  valid += "class T" + std::to_string(id++) +
    " fun f[A: (I4 #any & (I1 iso | (I2 ref & G ref)))](x: A): A^ =>"
    " (consume x).>k()\n";

  TEST_COMPILE(valid.c_str());
  DO(every_case_is_an_error(prelude, invalid, rejected));
}

TEST_F(ChainTest, Chain_MethodWithMoreTypeParameters)
{
  // A default type argument doesn't make up for a missing type parameter.
  const char* src =
    "trait Q\n"
    "  fun box m[T: Any val]() => None\n"
    "trait P\n"
    "  fun val m[T: Any val, U: Any val = U8]() => None\n"
    "class C\n"
    "  fun f(x: (Q iso & P iso)): (Q iso^ & P iso^) =>\n"
    "    (consume x).>m[U8]()";

  const char* error = "don't have the same number of type parameters";
  const char* errs[] = {error, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(ChainTest, Chain_DefaultArgumentCanChainItsOwnMethod)
{
  // The call in the default passes `a`, so the default doesn't need itself.
  const char* src =
    "class C\n"
    "  fun ref m(a: U8 = C.>m(1).get()): U8 => a\n"
    "  fun ref g[A: Any #any](a: U8 = C.>g[U8](1).get()): U8 => a\n"
    "  fun get(): U8 => 3";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_WeakenedCapLeavesIftype)
{
  const char* src =
    "class C\n"
    "  fun iso i() => None\n"
    "  fun trn t() => None\n"
    "class T\n"
    "  fun iso_method[A: C iso, B: C #any](x: A): (C tag | None) =>\n"
    "    let y = iftype A <: B then (consume x).>i() else None end\n"
    "    y\n"
    "  fun trn_method[A: C trn, B: C #any](x: A): (C box | None) =>\n"
    "    let y = iftype A <: B then (consume x).>t() else None end\n"
    "    y\n";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_WeakenedCapLeavesIftypeIsNotTypeParamAlias)
{
  // Outside the iftype, B can be any capability, so B! can be a ref. The chain
  // made the value a tag or a box.
  const char* src =
    "class C\n"
    "  fun iso i() => None\n"
    "  fun trn t() => None\n"
    "class T\n"
    "  fun iso_method[A: C iso, B: C #any](x: A): (B! | None) =>\n"
    "    let y = iftype A <: B then (consume x).>i() else None end\n"
    "    y\n"
    "  fun trn_method[A: C trn, B: C #any](x: A): (B! | None) =>\n"
    "    let y = iftype A <: B then (consume x).>t() else None end\n"
    "    y\n";

  TEST_ERRORS_2(src,
    "function body isn't the result type",
    "function body isn't the result type");
}

TEST_F(ChainTest, Chain_WeakenedCapBoundBeforeIftypeLeavesIftype)
{
  const char* ok_src =
    "class C\n"
    "  fun iso i() => None\n"
    "  fun trn t() => None\n"
    "class T\n"
    "  fun iso_method[A: C iso, B: C #any](x: A): (C tag | None) =>\n"
    "    let a = (consume x).>i()\n"
    "    let y = iftype A <: B then a else None end\n"
    "    y\n"
    "  fun trn_method[A: C trn, B: C #any](x: A): (C box | None) =>\n"
    "    let a = (consume x).>t()\n"
    "    let y = iftype A <: B then a else None end\n"
    "    y\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class C\n"
    "  fun iso i() => None\n"
    "  fun trn t() => None\n"
    "class T\n"
    "  fun iso_method[A: C iso, B: C #any](x: A): (B! | None) =>\n"
    "    let a = (consume x).>i()\n"
    "    let y = iftype A <: B then a else None end\n"
    "    y\n"
    "  fun trn_method[A: C trn, B: C #any](x: A): (B! | None) =>\n"
    "    let a = (consume x).>t()\n"
    "    let y = iftype A <: B then a else None end\n"
    "    y\n";

  TearDown();
  SetUp();
  TEST_ERRORS_2(bad_src,
    "function body isn't the result type",
    "function body isn't the result type");
}

TEST_F(ChainTest, Chain_WeakenedTypeParamCaptured)
{
  const char* src =
    "class C\n"
    "  fun iso i() => None\n"
    "  fun trn t() => None\n"
    "  fun box b() => None\n"
    "  fun tag g() => None\n"
    "class T\n"
    "  fun f[A: C iso](x: A) => {()(y = (consume x).>i()) => y.g() }\n"
    "  fun g[A: C trn](x: A) => {()(y = (consume x).>t()) => y.b() }\n";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_UniqueEphNoRecoverCall)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref x(c: C ref) => None\n"

    "  fun apply() =>\n"
    "    let r: C ref = C\n"
    "    let i: C iso = C.>x(r)\n"
    "    let t: C trn = C.trn_create().>x(r)";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_OnLiteralUnused)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    1.>add(1)";

  TEST_ERRORS_2(src,
    "can't do method chaining on a literal number",
    "Cannot infer type of unused literal");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)3, e->line);
  EXPECT_EQ((size_t)6, e->pos);
}

TEST_F(ChainTest, Chain_OnLiteralWithExpectedType)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = 1.>add(1)";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnFloatLiteral)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: F64 = 1.5.>add(1)";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnLiteralUnaryOperator)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: I64 = 1.>neg()";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnLiteralComparisonOperator)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = 1.>eq(1)";

  TEST_ERRORS_2(src,
    "can't do method chaining on a literal number",
    "Cannot infer operand type");
}

TEST_F(ChainTest, Chain_OnLiteralTypedArgument)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    1.>add(U8(1))";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnLiteralInArgument)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    U8(1).>add(1.>add(1))";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");

  // The error must be on the inner chain, not the outer `U8(1).>` chain.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)3, e->line);
  EXPECT_EQ((size_t)17, e->pos);
}

TEST_F(ChainTest, Chain_OnLiteralControlBlock)
{
  const char* src =
    "primitive P\n"
    "  fun apply(b: Bool) =>\n"
    "    let x: U8 = (if b then 1 else 2 end).>add(1)";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnLiteralTuple)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    (1, 2).>add(1)";

  TEST_ERRORS_2(src,
    "can't do method chaining on a literal number",
    "Cannot infer type of unused literal");
}

TEST_F(ChainTest, Chain_OnLiteralChained)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = 1.>add(1).>add(2)";

  TEST_ERRORS_2(src,
    "can't do method chaining on a literal number",
    "can't do method chaining on a literal number");

  // One error for each chain, not two for the same chain.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->next);
  EXPECT_EQ((size_t)18, e->pos);
  EXPECT_EQ((size_t)26, e->next->pos);
}

TEST_F(ChainTest, Chain_OnTypedNumber)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = U8(1).>add(1)";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_DotOnLiteral)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let y: U8 = U8(1).>add(1.add(1))\n"
    "    let z: U8 = 1.add(1)";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_OnLiteralNonOperator)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    1.>string()";

  TEST_ERRORS_1(src, "Cannot look up member string on a literal");
}

TEST_F(ChainTest, Chain_OnLiteralExpression)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = (1 + 2).>add(1)";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_GenericBehaviourHasReceiverType)
{
  const char* src =
    "actor A\n"
    "  be b[T]() => None\n"

    "  fun tag apply() =>\n"
    "    let x: A = this.>b[U8]()\n"
    "    let y: A = this.>b[U8]().>b[U16]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    A()";

  DO(test_compile(src, "ir"));
}

// ponylang/ponyc#7013: an aliased receiver, such as `y` in `let y = x`,
// aliases as itself, so chaining keeps its type.
TEST_F(ChainTest, Chain_AliasedReceiver)
{
  const char* src =
    "class A\n"
    "  fun box f() => None\n"
    "  fun tag t() => None\n"
    "  fun iso h(): A iso^ => consume this\n"
    "type AT is A trn\n"
    "interface I\n"
    "  fun tag t()\n"
    "primitive P\n"
    "  fun a(x: A trn) =>\n"
    "    let y = x\n"
    "    let z: A box = y.>f()\n"
    "  fun b(x: A iso) =>\n"
    "    let y = x\n"
    "    let z: A tag = y.>t()\n"
    "  fun c[T: I #send](x: T) =>\n"
    "    let y = x\n"
    "    y.>t()\n"
    "  fun d(x: A iso) => (consume x).>h().>t()\n"
    "  fun e(x: AT) =>\n"
    "    let y = x\n"
    "    y.>f()\n";

  TEST_COMPILE(src);
}

// A box method on a trn receiver can be called without recovering it, and
// the chain gives the receiver, which is still a trn.
TEST_F(ChainTest, Chain_TrnBoxMethodNotRecovered)
{
  const char* src =
    "class A\n"
    "  fun box g(o: A ref) => None\n"
    "primitive P\n"
    "  fun a(x: A trn, r: A ref) =>\n"
    "    let z: A box = x.>g(r)\n";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_TrnBoxMethodNotRecoveredIsNotASecondTrn)
{
  const char* src =
    "class A\n"
    "  fun box g(o: A ref) => None\n"
    "primitive P\n"
    "  fun a(x: A trn, r: A ref) =>\n"
    "    let z: A trn = x.>g(r)\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_AliasedReceiverIsNotUnique)
{
  const char* src =
    "class A\n"
    "  fun tag t() => None\n"
    "  fun iso h(): A iso^ => consume this\n"
    "primitive P\n"
    "  fun d(x: A iso) =>\n"
    "    let z: A iso = (consume x).>h().>t()\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// `O` has an X as a field. A method of X that gets the O can move the X out of
// the field. `set` needs an X that is mutable.
static const char* const owner_prelude =
  "class X\n"
  "  fun ref set() => None\n"
  "  fun ref ref_method(v: U8 = 0) => None\n"
  "  fun box box_method(v: U8 = 0) => None\n"
  "  fun tag tag_method(v: U8 = 0) => None\n"
  "  fun tag take(o: O ref) => o.move()\n"
  "  fun box box_take(o: O ref) => o.move()\n"
  "  fun tag take_pair(p: (O ref, U8)) => p._1.move()\n"
  "  fun tag take_object(f: Mover ref) => f.move()\n"
  "  fun tag take_generic[A: Mover ref](a: A) => a.move()\n"
  "  fun tag take_trn(x: X trn) => None\n"
  "  fun box box_take_trn(x: X trn) => None\n"
  "  fun tag take_default(o: (O ref | None) = None) => None\n"
  "  fun tag set_w() => None\n"
  "interface Mover\n"
  "  fun ref move()\n"
  "trait I\n"
  "  fun ref set() => None\n"
  "  fun tag tag_method(v: U8 = 0) => None\n"
  "  fun tag take(o: O ref) => o.move()\n"
  "trait J\n"
  "class IJ is (I & J)\n"
  "class W\n"
  "  fun ref set_w() => None\n"
  "  fun tag take_trn(x: X trn) => None\n"
  "class O\n"
  "  var i: X iso = X\n"
  "  var t: X trn = X\n"
  "  var u: (X iso | X trn) = recover iso X end\n"
  "  var w: (X iso | W trn) = recover iso X end\n"
  "  var pair: (X iso, U8) = (recover iso X end, 1)\n"
  "  var j: (I iso & J iso) = recover iso IJ end\n"
  "  var v: (X val | None) = None\n"
  "  fun ref move() => v = (i = X); v = (t = X)\n"
  "  fun ref me(): O ref => this\n";

// The method can move the object out of the field while the chain runs, so the
// chain gives an alias.
TEST_F(ChainTest, Chain_FieldIsAliasedIfAnArgumentCanReachIt)
{
  std::vector<rejected_t> cases;
  std::string src = owner_prelude;

  for(const char* c : {
    "i.>take(this)",
    "i.>take(where o = this)",
    "i.>take_pair((this, 1))",
    "i.>take_object(this)",
    "i.>take_generic[O ref](this)",
    "i.>take_object(object ref let o: O ref = me() fun ref move() => o.move() "
      "end)",
    "i.>take_default(this)",
    "i.>take_trn(recover trn X end)",
    "(i).>take(this)",
    "i.>take(this).>tag_method()",
    "i.>tag_method().>take(this)",
    "me().i.>take(this)",
    "t.>take(this)",
    "t.>box_take(this)",
    "t.>box_method().>box_take(this)",
    "u.>take(this)",
    "u.>take_trn(recover trn X end)",
    "pair._1.>take(this)",
    "j.>take(this)"})
  {
    cases.push_back({c, wrong_receiver});
    src += "  fun ref c" + std::to_string(cases.size()) + "() => " + c +
      ".set()\n";
  }

  DO(every_case_is_an_error(owner_prelude, src, cases));
}

// The chain keeps the receiver's type if no argument can reach the field, or if
// the receiver isn't a field.
TEST_F(ChainTest, Chain_NonEphemeralReceiverIsKeptIfItCannotBeMoved)
{
  std::string src = owner_prelude;
  size_t count = 0;

  for(const char* c : {
    "i.>ref_method().set()",
    "i.>ref_method(1).>ref_method(2).set()",
    "i.>box_method(1).set()",
    "i.>tag_method(1).set()",
    "i.>take_default().set()",
    "i.>take_default(None).set()",
    "t.>ref_method(1).set()",
    "t.>box_method(1).set()",
    "t.>tag_method(1).set()",
    "t.>box_take_trn(recover trn X end).set()",
    "u.>tag_method(1).set()",
    "pair._1.>tag_method(1).set()",
    "j.>tag_method(1).set()",
    // The X can be a tag, but `set_w` needs a W that isn't a box.
    "w.>take_trn(recover trn X end).set_w()",
    "let l: X iso = X; l.>take(this).set()",
    "let l: X iso = X; (l.>take(this)).>take(this).set()",
    "var l: X trn = X; l.>box_take(this).>ref_method().set()"})
    src += "  fun ref c" + std::to_string(++count) + "() => " + c + "\n";

  src +=
    "  fun ref p1(p: X iso) => p.>take(this).set()\n"
    "  fun ref p2(p: X trn) => (p).>box_take(this).set()\n"
    "class Y\n"
    "  fun ref set() => None\n"
    "  fun tag take(o: O ref) => None\n"
    "  fun trn this_trn(o: O ref) => this.>take(o).set()\n"
    "  fun iso this_iso(o: O ref) => this.>take(o).set()\n";

  TEST_COMPILE(src.c_str());
}

// Only an iso or a trn that the receiver can be needs safe arguments. The other
// capabilities don't matter.
TEST_F(ChainTest, Chain_FieldThatCanHaveOtherCapabilities)
{
  std::string prelude = std::string(owner_prelude) +
    "class G[A: X #any, S: X #send, T: X trn]\n"
    "  var a: A\n"
    "  var s: S\n"
    "  var t: T\n"
    "  var i: X iso = X\n"
    "  var u: X trn = X\n"
    "  new create(a': A, s': S, t': T) =>\n"
    "    a = consume a'; s = consume s'; t = consume t'\n";

  TEST_COMPILE((prelude +
    "  fun ref a1(): A => a.>tag_method(1)\n"
    "  fun ref a2(o: O ref): A! => a.>take(o)\n"
    "  fun ref a3(): A! => a.>take_trn(recover trn X end)\n"
    "  fun ref s1(): S => s.>tag_method(1)\n"
    "  fun ref s2(o: O ref): S! => s.>take(o)\n"
    "  fun ref t1(): T => t.>take_trn(recover trn X end)\n"
    "  fun ref t2(o: O ref): T! => t.>box_take(o)\n"
    "  fun i1(): this->X iso => i.>tag_method(1)\n"
    "  fun i2(o: O ref): X tag => i.>take(o)\n"
    "  fun u1(): this->X trn => u.>take_trn(recover trn X end)\n"
    "  fun u2(o: O ref): X box => u.>box_take(o)\n").c_str());

  TearDown();
  SetUp();
  std::vector<rejected_t> cases;
  std::string src = prelude;

  for(const char* c : {
    "ref a2(o: O ref): A => a.>take(o)",
    "ref a3(): A => a.>take_trn(recover trn X end)",
    "ref s2(o: O ref): S => s.>take(o)",
    "ref t2(o: O ref): T => t.>box_take(o)",
    "i2(o: O ref): this->X iso => i.>take(o)",
    "i3(): this->X iso => i.>take_trn(recover trn X end)",
    "u2(o: O ref): this->X trn => u.>box_take(o)"})
  {
    cases.push_back({c, wrong_result});
    src += std::string("  fun ") + c + "\n";
  }

  DO(every_case_is_an_error(prelude, src, cases));
}

// Only the capabilities that the constraint, or an enclosing iftype, allows for
// the type argument count.
TEST_F(ChainTest, Chain_TypeParamThatCannotHaveEveryCapability)
{
  std::string prelude = std::string(owner_prelude) +
    "class G[A: (X trn | X ref), B: X #any, C: X #any*]\n"
    "  var a: A\n"
    "  var b: B\n"
    "  var c: C!\n"
    "  new create(a': A, b': B, g: G[A, B, C]) =>\n"
    "    a = consume a'; b = consume b'; c = g.give()\n"
    "  fun ref give(): C => give()\n";

  TEST_COMPILE((prelude +
    "  fun ref a1(): A => a.>take_trn(recover trn X end)\n"
    "  fun ref b1(): B =>\n"
    "    iftype B <: (X trn | X ref)\n"
    "    then b.>take_trn(recover trn X end)\n"
    "    else b\n"
    "    end\n"
    "  fun ref c1(): C! =>\n"
    "    iftype C <: X trn then c.>take_trn(recover trn X end) else c end\n"
    "  fun ref c2(): C =>\n"
    "    iftype C <: X trn^\n"
    "    then give().>take_trn(recover trn X end)\n"
    "    else give()\n"
    "    end\n"
    "  fun ref c3(o: O ref): C =>\n"
    "    iftype C <: X trn^ then give().>take(o) else give() end\n"
    "  fun ref c4(o: O ref): C =>\n"
    "    iftype C <: X iso^ then give().>take(o) else give() end\n").c_str());

  TearDown();
  SetUp();
  std::vector<rejected_t> cases;
  std::string src = prelude;

  // With C as a trn^ or an iso^, `C!` is a trn or an iso that is in a field.
  for(const char* c : {
    "a1(o: O ref): A => a.>take(o)",
    "b1(o: O ref): B => iftype B <: (X trn | X ref) then b.>take(o) else b end",
    "c0(o: O ref): C! => c.>take(o)",
    "c1(o: O ref): C! => iftype C <: X trn^ then c.>take(o) else c end",
    "c2(o: O ref): C! => iftype C <: X iso^ then c.>take(o) else c end",
    "c3(o: O ref): C =>"
      " iftype C <: X trn then give().>take(o) else give() end"})
  {
    cases.push_back({c, wrong_result});
    src += std::string("  fun ref ") + c + "\n";
  }

  DO(every_case_is_an_error(prelude, src, cases));
}

// A trn can call a box method and a ref can call a ref method without recovery,
// so `r` doesn't have to be safe to write into the receiver. The chain keeps
// every member of the intersection.
TEST_F(ChainTest, Chain_IntersectionReceiverNotRecovered)
{
  const char* src =
    "trait T1\n"
    "  fun box g(o: H ref) => None\n"
    "  fun ref f(o: H ref) => None\n"
    "trait T2\n"
    "class H\n"
    "primitive P\n"
    "  fun a(x: (T1 trn & T2 trn), r: H ref) =>\n"
    "    let z: (T1 box & T2 box) = x.>g(r)\n"
    "  fun b(x: (T1 ref & T2 ref), r: H ref) =>\n"
    "    let z: (T1 ref & T2 ref) = x.>f(r)\n"
    "  fun c(x: (T1 trn & T2 trn), r: H ref) =>\n"
    "    let z: (T1 trn & T2 trn) = (consume x).>g(r)\n";

  TEST_COMPILE(src);
}

// A .> chain discards the chained method's result, so the result doesn't
// have to be safe to extract from a unique receiver, even when the chain's own
// value is used. See #7944.
TEST_F(ChainTest, Chain_UniqueRefcapNonSendableResultUsed)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  fun ref f(): String ref => s\n"
    "  fun box g(): this->String ref => s\n"
    "  fun ref fa(a: String val): String ref => s\n"
    "  fun ref q[A](): String ref => s\n"
    "  fun ref qa[A](a: A): String ref => s\n"
    "  fun tag t() => None\n"
    "primitive P\n"
    "  fun take(c: C tag) => None\n"
    "  fun take_box(c: C box) => None\n"
    "  fun apply() =>\n"
    "    let i: C iso = C\n"
    "    i.>f().>f()\n"
    "    let i2: C tag = i.>f()\n"
    "    let i3: C tag = i.>g()\n"
    "    let i4: C tag = i.>f().>f()\n"
    "    let i5: C tag = i.>f().>t()\n"
    "    let i6: C tag = i.>fa(\"x\")\n"
    "    let i7: C tag = i.>q[U8]()\n"
    "    let i8: C tag = i.>qa(U8(1))\n"
    "    take(i.>f())\n"
    "    let t: C trn = C\n"
    "    let t2: C box = t.>f()\n"
    "    let t3: C box = t.>f().>f()\n"
    "    let t4: C box = t.>fa(\"x\")\n"
    "    take_box(t.>f())";

  TEST_COMPILE(src);
}

// The chain has the receiver's type, so its value can't be a ref alias of a
// unique receiver.
TEST_F(ChainTest, Chain_UniqueRefcapNonSendableResultUsedIsNotRef)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  fun ref f(): String ref => s\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: C iso = C\n"
    "    let i2: C ref = i.>f()\n"
    "    let t: C trn = C\n"
    "    let t2: C ref = t.>f()";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

// The arguments of a chained call still have to be safe to write into a
// unique receiver.
TEST_F(ChainTest, Chain_UniqueRefcapNonSendableResultUnsafeArg)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  fun ref fa(a: String ref): String ref => s\n"
    "primitive P\n"
    "  fun apply(r: String ref) =>\n"
    "    let i: C iso = C\n"
    "    let i2: C tag = i.>fa(r)\n"
    "    let t: C trn = C\n"
    "    let t2: C box = t.>fa(r)";

  TEST_ERRORS_2(src,
    "receiver type is not a subtype of target type",
    "receiver type is not a subtype of target type");
}

// An ephemeral receiver stays unique through a chain whose method returns a
// non-sendable type. See #7944.
TEST_F(ChainTest, Chain_UniqueEphNonSendableResultUsed)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref f(): String ref => s\n"
    "  fun box g(): this->String ref => s\n"
    "  fun ref fa(a: String val): String ref => s\n"
    "class D\n"
    "  var s: String ref = String\n"
    "  fun ref f(): String ref => s\n"
    "primitive P\n"
    "  fun take(c: C iso) => None\n"
    "  fun apply() =>\n"
    "    let i: C iso = C.>f()\n"
    "    let i2: C iso = C.>g()\n"
    "    let i3: C iso = C.>f().>f()\n"
    "    take(C.>f())\n"
    "    let t: C trn = C.trn_create().>f()\n"
    "    let t2: C trn = C.trn_create().>f().>f()\n"
    "    let i4: C iso = C.>fa(\"x\")\n"
    "    let t3: C trn = C.trn_create().>fa(\"x\")\n"
    "  fun tp[T: C iso](x: T) =>\n"
    "    let y: T = (consume x).>f()\n"
    "  fun tpa[T: C iso](x: T) =>\n"
    "    let y: T = (consume x).>fa(\"x\")\n"
    "  fun tpt[T: C trn](x: T) =>\n"
    "    let y: T = (consume x).>f()\n"
    "  fun u(x: (C iso | D iso)) =>\n"
    "    let y: (C iso | D iso) = (consume x).>f()\n"
    "  fun ut(x: (C trn | D trn)) =>\n"
    "    let y: (C trn | D trn) = (consume x).>f()";

  TEST_COMPILE(src);
}

// Pony infers the unique type for a binding of a chain on an ephemeral receiver
// whose method returns a non-sendable type, so code can't use the value as ref.
TEST_F(ChainTest, Chain_UniqueEphNonSendableResultInferredIsNotRef)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref f(): String ref => s\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let i = C.>f()\n"
    "    let r: C ref = i\n"
    "    let t = C.trn_create().>f()\n"
    "    let r2: C ref = t";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_UniqueEphNonSendableResultInferredIsUnique)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref f(): String ref => s\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let i = C.>f()\n"
    "    let i2: C iso = consume i\n"
    "    let t = C.trn_create().>f()\n"
    "    let t2: C trn = consume t";

  TEST_COMPILE(src);
}

// A call on an iso^ or trn^ intersection compiles without recovery, but the
// chain isn't unique when an argument isn't safe to write into the receiver.
// See #7981.
TEST_F(ChainTest, Chain_IntersectionEphUnsafeArgIsNotUnique)
{
  const char* src =
    "class H\n"
    "trait T1\n"
    "  fun ref keep(o: H trn) => None\n"
    "  fun ref keep2(v: String val, o: H trn) => None\n"
    "  fun ref keep_r(o: H trn): String ref => String\n"
    "  fun ref keep_ref(o: H ref) => None\n"
    "trait T2\n"
    "class A is (T1 & T2)\n"
    "class B\n"
    "  var h: (H trn | None) = None\n"
    "  fun ref keep(o: H trn) => h = consume o\n"
    "type AI is (T1 iso^ & T2 iso^)\n"
    "primitive P\n"
    "  fun mk(): (T1 iso^ & T2 iso^) => recover iso A end\n"
    "  fun mk_rev(): (T2 iso^ & T1 iso^) => recover iso A end\n"
    "  fun mk_alias(): AI => recover iso A end\n"
    "  fun mk_union(): ((T1 iso^ & T2 iso^) | B iso^) => recover iso A end\n"
    "  fun mk_trn(): (T1 trn^ & T2 trn^) => recover trn A end\n"
    "  fun apply(t: H trn, t2: H trn, t3: H trn, t4: H trn, t5: H trn,\n"
    "    t6: H trn, r: H ref)\n"
    "  =>\n"
    "    let a: T1 iso = mk().>keep(consume t)\n"
    // The method's String ref result is discarded, and the chain still can't
    // keep iso^.
    "    let b: T1 iso = mk().>keep_r(consume t2)\n"
    "    let c: T1 iso = mk().>keep_ref(r)\n"
    "    let d: T1 iso = mk_rev().>keep(consume t3)\n"
    "    let e: T1 iso = mk().>keep2(\"x\", consume t4)\n"
    "    let f: T1 iso = mk_alias().>keep(consume t5)\n"
    "    let g: (T1 iso | B iso) = mk_union().>keep(consume t6)\n"
    "    let h: T1 trn = mk_trn().>keep_ref(r)";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "expr", errs));

  // One error for each binding, a through h, on lines 22 to 29.
  errormsg_t* e = errors_get_first(opt.check.errors);

  for(size_t line = 22; line <= 29; line++)
  {
    ASSERT_NE((void*)NULL, e);
    EXPECT_EQ(line, e->line);
    e = e->next;
  }
}

TEST_F(ChainTest, Chain_IntersectionEphSafeArgIsUnique)
{
  const char* src =
    "class H\n"
    "trait T1\n"
    "  fun ref put(v: String val): String ref => String\n"
    "  fun ref put2(v: String val, w: String val): String ref => String\n"
    "  fun ref keep(o: H trn) => None\n"
    "trait T2\n"
    "class A is (T1 & T2)\n"
    "class B\n"
    "  var s: String ref = String\n"
    "  fun ref put(v: String val): String ref => s\n"
    "type AI is (T1 iso^ & T2 iso^)\n"
    "primitive P\n"
    "  fun mk(): (T1 iso^ & T2 iso^) => recover iso A end\n"
    "  fun mk_alias(): AI => recover iso A end\n"
    "  fun mk_union(): ((T1 iso^ & T2 iso^) | B trn^) => recover iso A end\n"
    "  fun mk_rev(): (T2 iso^ & T1 iso^) => recover iso A end\n"
    "  fun mk_trn(): (T1 trn^ & T2 trn^) => recover trn A end\n"
    "  fun apply(t: H trn) =>\n"
    "    let a: (T1 iso & T2 iso) = mk().>put(\"x\")\n"
    "    let b: (T1 iso & T2 iso) = mk_alias().>put(\"x\")\n"
    "    let c: (T1 iso | B trn) = mk_union().>put(\"x\")\n"
    "    let d: (T1 iso & T2 iso) = mk_rev().>put(\"x\")\n"
    "    let e: (T1 iso & T2 iso) = mk().>put2(\"x\", \"y\")\n"
    "    let f: (T1 trn & T2 trn) = mk_trn().>put(\"x\")\n"
    "    let g: (T1 trn & T2 trn) = mk_trn().>keep(consume t)";

  TEST_COMPILE(src);
}

// An intersection whose members share one capability, as the language design
// requires, keeps its uniqueness through a chain with safe arguments.
TEST_F(ChainTest, Chain_IntersectionSameCapEphStaysUnique)
{
  const char* src =
    "trait T1\n"
    "  fun ref put(v: String val): String ref\n"
    "trait T2\n"
    "  fun ref put(v: String val): String ref\n"
    "class A is (T1 & T2)\n"
    "  var s: String ref = String\n"
    "  fun ref put(v: String val): String ref => s\n"
    "primitive P\n"
    "  fun mk(): (T1 iso^ & T2 iso^) => recover iso A end\n"
    "  fun mk_trn(): (T1 trn^ & T2 trn^) => recover trn A end\n"
    "  fun apply() =>\n"
    "    let a: T1 iso = mk().>put(\"x\")\n"
    "    let b: T1 trn = mk_trn().>put(\"x\")\n"
    "    let c = mk().>put(\"x\")\n"
    "    let d: (T1 iso & T2 iso) = consume c";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_NamesTheArgumentThatDecidesTheType)
{
  // A V trn^ is safe to store in a trn. Whether it's safe to store in an iso
  // doesn't matter here, although ponyc can't tell.
  const struct { const char* cap; const char* body; } cases[] =
  {
    {"tag", "f.>m(make(), x)"},
    {"tag", "f.>m(x, make())"},
    {"ref", "(consume r).>m(make(), x)"},
    {"ref", "(consume r).>m(x, make())"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "interface tag NT[T: Any #any]\n"
      "  fun tag go(y: U8): NT[NT[T]]\n"
      "class V\n"
      "  fun tag go(y: U8): V tag => this\n"
      "class C\n"
      "  fun ") + c.cap + " m(x: Any tag, y: Any tag) => None\n"
      "class P\n"
      "  var f: C trn\n"
      "  new create(f': C trn) => f = consume f'\n"
      "  fun make(): (NT[None] tag | V trn^) => V\n"
      "  fun ref g(r: C trn, x: (NT[None] tag | V ref)) =>\n"
      "    " + c.body + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"ponyc can't tell which type this chain has", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    DO(check_frame_contains(0, "a value of type (NT[None val] tag | V ref)"));
  }
}

// The chain is a this->C iso or an alias of one.
TEST_F(ChainTest, Chain_ArgumentThatPonycCantTellAboutForAViewpoint)
{
  const char* src =
    "interface tag NT[T: Any #any]\n"
    "  fun tag go(y: U8): NT[NT[T]]\n"
    "class V\n"
    "  fun tag go(y: U8): V tag => this\n"
    "class C\n"
    "  fun tag m(x: Any tag) => None\n"
    "class P\n"
    "  var f: C iso\n"
    "  new create(f': C iso) => f = consume f'\n"
    "  fun box g(x: (NT[None] tag | V ref)) =>\n"
    "    f.>m(x)\n"
    "    None\n";
  const char* errs[] = {"ponyc can't tell which type this chain has", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_frame_contains(0, "Pony has no syntax for `!`"));
}

// Whether `x` is safe to write into the receiver decides the type of the chain.
// It is if V ref fits an Any tag, and isn't if it has to fit a String tag.
// Ponyc can't tell for an NT[None] tag.
TEST_F(ChainTest, Chain_ArgumentThatPonycCantTellAbout)
{
  struct
  {
    std::string receiver;
    bool is_field;
    const char* method;
    std::string safe;
    std::string unsafe;
  } cases[] =
  {
    {"C iso", false, "ref", "C iso", "C ref"},
    {"C trn", false, "ref", "C trn", "C ref"},
    {"C iso", false, "box", "C iso", "C box"},
    {"(C iso | D iso)", false, "ref", "(C iso | D iso)", "(C ref | D ref)"},
    {"(C iso | E iso)", false, "ref", "(C iso | E iso)", "(C ref | E iso)"},
    {"(F iso & G iso)", false, "ref", "(F iso & G iso)", "(F ref & G ref)"},

    // A consumed trn stays a trn after a box method, and a consumed receiver
    // keeps its type after a tag method.
    {"C trn", false, "box", "C trn", "C trn"},
    {"C iso", false, "tag", "C iso", "C iso"},

    // The value of a field keeps its type only if the method can't store it in
    // `x`.
    {"C iso", true, "tag", "C iso", "C iso!"},
    {"C trn", true, "tag", "C trn", "C trn!"},
    {"C trn", true, "box", "C trn", "C trn!"}
  };
  const char* types[] = {"Any tag", "String tag", "NT[None] tag"};

  for(const auto& c : cases)
  {
    for(size_t i = 0; i < 3; i++)
    {
      for(bool used : {true, false})
      {
        bool decided = (i < 2) || (c.safe == c.unsafe);
        std::string type = c.is_field ? "Any tag" :
          ((i == 0) ? c.safe : c.unsafe);
        std::string src = std::string(
          "interface tag NT[T: Any #any]\n"
          "  fun tag go(y: U8): NT[NT[T]]\n"
          "class V\n"
          "  fun tag go(y: U8): V tag => this\n"
          "class C\n"
          "  fun ") + c.method + " m(x: Any tag) => None\n"
          "class D\n"
          "  fun " + c.method + " m(x: Any tag) => None\n"
          "class E\n"
          "  fun tag m(x: Any tag) => None\n"
          "trait F\n"
          "  fun " + c.method + " m(x: Any tag)\n"
          "trait G\n"
          "  fun " + c.method + " m(x: Any tag)\n"
          "  fun o()\n"
          "class P\n"
          "  var f: " + c.receiver + "\n"
          "  new create(f': " + c.receiver + ") => f = consume f'\n"
          "  fun ref g(r: " + c.receiver + ", x: (" + types[i] +
          " | V ref)) =>\n"
          "    " + (used ? "let z: " + type + " = " : "") +
          (c.is_field ? "f" : "(consume r)") + ".>m(x)\n" +
          (used ? "" : "    None\n");
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(decided)
        {
          TEST_COMPILE(src.c_str());
        } else {
          const char* errs[] =
            {"ponyc can't tell which type this chain has", NULL};
          DO(test_expected_errors(src.c_str(), "expr", errs));
          DO(check_frame_contains(0, "is safe to store in a receiver of type"));

          // The error shows a ^ after the type if `r` is consumed, so this only
          // compares the start.
          std::string safe = "the type of the chain is " +
            c.safe.substr(0, std::min(c.safe.find(" |"), c.safe.find(" &")));
          std::string unsafe = "if each argument is safe to store in the "
            "receiver, and " + c.unsafe.substr(0,
              std::min(c.unsafe.find(" |"), c.unsafe.find(" &")));
          DO(check_frame_contains(0, safe.c_str()));
          DO(check_frame_contains(0, unsafe.c_str()));
        }

        // If the argument isn't safe, the chain doesn't have the better type.
        if((i == 1) && used && !c.is_field && (c.safe != c.unsafe))
        {
          std::string weak = "let z: " + c.unsafe;
          std::string strong = src;
          strong.replace(strong.find(weak), weak.size(), "let z: " + c.safe);
          TearDown();
          SetUp();
          TEST_ERRORS_1(strong.c_str(),
            "right side must be a subtype of left side");
        }
      }
    }
  }
}
