#include <gtest/gtest.h>
#include <platform.h>

#include <map>
#include <string>
#include <vector>

#include "util.h"

// A shift of a concrete integer type by an integer literal that isn't less than
// the type's width is an error. For a platform-sized type, the width is the
// smallest one on the platforms that can reach the shift.

namespace
{
  const char* const too_wide =
    "shift amount must be less than the type's width";

  // Code before and after a shift, and whether each platform-sized type has 64
  // bits between them.
  struct Place
  {
    const char* before;
    const char* after;
    bool size_is_64;
    bool long_is_64;
  };
}

class ShiftCountTest : public PassTest
{
protected:
  virtual void SetUp()
  {
    PassTest::SetUp();
    set_builtin(NULL);
  }

  // Reset the fixture, so that one test can check more than one program.
  void restart()
  {
    TearDown();
    SetUp();
  }

  void accepts(const std::string& src)
  {
    SCOPED_TRACE(src);
    restart();
    test_compile(src.c_str(), "verify");
  }

  // Check that the program has the given number of errors for a shift count on
  // each line in `errors`, and no other error.
  void rejects(const std::string& src, const std::map<size_t, size_t>& errors)
  {
    SCOPED_TRACE(src);
    restart();
    size_t count = 0;

    for(auto& e : errors)
      count += e.second;

    std::vector<const char*> expected(count, too_wide);
    expected.push_back(NULL);
    DO(test_expected_errors(src.c_str(), "verify", expected.data()));

    std::map<size_t, size_t> found;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
      found[e->line]++;

    ASSERT_EQ(errors, found);
  }

  // The program has one error, on the given line.
  void rejects(const std::string& src, size_t line)
  {
    DO(rejects(src, std::map<size_t, size_t>{{line, 1}}));
  }

  // A class with a method for each body. Body n is on line n + 2.
  static std::string methods(const std::vector<std::string>& bodies)
  {
    std::string src = "class C\n";

    for(size_t n = 0; n < bodies.size(); n++)
      src += "  fun f" + std::to_string(n) +
        "(u: USize, i: ISize, ul: ULong, il: ILong) => " + bodies[n] + "\n";

    return src;
  }

  // Check shifts of each platform-sized type in each place, at the limits of 32
  // and 64 bits. The shifts that have to pass are in one program, and the ones
  // that have to fail are in another.
  void platform_sized(const std::vector<Place>& places)
  {
    std::vector<std::string> pass;
    std::vector<std::string> fail;
    std::map<size_t, size_t> errors;

    for(auto& p : places)
    {
      std::string pass_body;
      std::string fail_body;
      size_t count = 0;

      for(const char* var : {"u", "i", "ul", "il"})
      {
        bool wide = (var[1] == 'l') ? p.long_is_64 : p.size_is_64;
        std::string shift = std::string(var) + " << ";

        pass_body += shift + "31; ";
        fail_body += shift + "64; ";
        count++;

        if(wide)
        {
          pass_body += shift + "32; " + shift + "63; ";
        } else {
          fail_body += shift + "32; ";
          count++;
        }
      }

      pass.push_back(p.before + pass_body + "None" + p.after);
      fail.push_back(p.before + fail_body + "None" + p.after);
      errors[fail.size() + 1] = count;
    }

    DO(accepts(methods(pass)));
    DO(rejects(methods(fail), errors));
  }
};

TEST_F(ShiftCountTest, FixedWidthTypes)
{
  struct { const char* name; int width; } types[] = {
    {"U8", 8}, {"I8", 8}, {"U16", 16}, {"I16", 16}, {"U32", 32}, {"I32", 32},
    {"U64", 64}, {"I64", 64}, {"U128", 128}, {"I128", 128}
  };

  std::string pass = "class C\n";
  std::string fail = "class C\n";
  std::map<size_t, size_t> errors;
  size_t line = 2;

  for(auto& t : types)
  {
    for(const char* op : {"<<", ">>", "<<~", ">>~"})
    {
      std::string start = "  fun f" + std::to_string(line) + "(x: " + t.name +
        "): " + t.name + " => x " + op + " ";

      pass += start + std::to_string(t.width - 1) + "\n";
      fail += start + std::to_string(t.width) + "\n";
      errors[line++] = 1;
    }
  }

  DO(accepts(pass));
  DO(rejects(fail, errors));
}

TEST_F(ShiftCountTest, CountOfMoreThan64Bits)
{
  DO(rejects(
    "class C\n"
    "  fun f(x: U128): U128 => x << 0x1_0000_0000_0000_0005\n", 2));
}

TEST_F(ShiftCountTest, FormsOfACall)
{
  std::vector<std::string> fail = {
    "u.shl(40)",
    "u.shr(40)",
    "u.shl_unsafe(40)",
    "u.shr_unsafe(40)",
    "u.shl(where y = 40)",
    "u.>shl(40)",
    "u << (40)",
    "(u) << ((40))",
    "USize(1) << 40",
    "let x: USize = 1 << 40",
    "let x: (USize | None) = USize(1) << 40",
    "u.shl(u >> 40)"
  };
  std::map<size_t, size_t> errors;

  for(size_t n = 0; n < fail.size(); n++)
    errors[n + 2] = 1;

  DO(rejects(methods(fail), errors));

  DO(accepts(methods({
    "u.shl(where y = 31)",
    "u.add(40)",
    "let x: U64 = 1 << 40",
    "u << u",
    "u.shl(u >> 31)"
  })));
}

TEST_F(ShiftCountTest, OutsideAnIfdef)
{
  DO(platform_sized({
    {"", "", false, false},

    // The ifdef ends before the shift.
    {"ifdef lp64 then None end; ", "", false, false}
  }));
}

TEST_F(ShiftCountTest, IfdefWithADataModel)
{
  DO(platform_sized({
    {"ifdef ilp32 then ", " end", false, false},
    {"ifdef llp64 then ", " end", true, false},
    {"ifdef lp64 then ", " end", true, true},
    {"ifdef llp64 or lp64 then ", " end", true, false},
    {"ifdef not ilp32 then ", " end", true, false},
    {"ifdef not (ilp32 or llp64) then ", " end", true, true},
    {"ifdef ilp32 or lp64 then ", " end", false, false}
  }));
}

TEST_F(ShiftCountTest, ElseBranches)
{
  DO(platform_sized({
    {"ifdef ilp32 then None else ", " end", true, false},
    {"ifdef lp64 then None else ", " end", false, false},
    {"ifdef ilp32 then None elseif llp64 then None else ", " end", true, true},
    {"ifdef ilp32 then None elseif lp64 then ", " else None end", true, true},
    {"ifdef ilp32 then None elseif debug then ", " else None end", true, false}
  }));
}

TEST_F(ShiftCountTest, NestedIfdefs)
{
  DO(platform_sized({
    {"ifdef not ilp32 then ifdef not llp64 then ", " end end", true, true},
    {"ifdef lp64 then ifdef linux then ", " else None end end", true, true},
    {"ifdef lp64 then ifdef linux then None else ", " end end", true, true}
  }));
}

TEST_F(ShiftCountTest, OtherFlagsDontNarrow)
{
  DO(platform_sized({
    {"ifdef linux then ", " end", false, false},
    {"ifdef windows then ", " end", false, false},
    {"ifdef x86 then ", " end", false, false},
    {"ifdef \"flag\" then ", " end", false, false},
    {"ifdef lp64 and linux then ", " end", true, true},
    {"ifdef lp64 or linux then ", " end", false, false},
    {"ifdef lp64 and posix then ", " end", true, true},

    // Where this isn't ilp32 with linux, it can still be ilp32.
    {"ifdef ilp32 and linux then None else ", " end", false, false},
    {"ifdef ilp32 or linux then None else ", " end", true, false}
  }));
}

TEST_F(ShiftCountTest, OtherFlagsAreIndependentWhereverTheyOccur)
{
  DO(platform_sized({
    // Only 64-bit platforms reach the second branch. The check doesn't see
    // that, because it takes each `arm` as a flag that can be true or false.
    {"ifdef arm and ilp32 then None elseif arm then ", " else None end", false,
      false},
    {"ifdef arm and ilp32 then None elseif arm and not ilp32 then ",
      " else None end", true, false}
  }));
}

TEST_F(ShiftCountTest, NoDataModelReachesTheShift)
{
  DO(platform_sized({
    {"ifdef not ilp32 and not llp64 and not lp64 then ", " end", false, false},
    {"ifdef lp64 then {()(u, i, ul, il) => ifdef ilp32 then ", " end } end",
      false, false}
  }));
}

TEST_F(ShiftCountTest, LiteralsInAnIfdef)
{
  DO(platform_sized({
    {"{()(u, i, ul, il) => ", " }", false, false},
    {"ifdef lp64 then {()(u, i, ul, il) => ", " } end", true, true},
    {"ifdef lp64 then {()(u, i, ul, il) => {()(u, i, ul, il) => ", " } } end",
      true, true},
    {"ifdef not ilp32 then {()(u, i, ul, il) => ifdef not llp64 then ",
      " end } end", true, true},
    {"ifdef lp64 then object fun g(u: USize, i: ISize, ul: ULong, il: ILong) "
      "=> ", " end end", true, true},
    {"ifdef lp64 then None else {()(u, i, ul, il) => ", " } end", false,
      false},
    {"ifdef ilp32 then None else {()(u, i, ul, il) => ", " } end", true,
      false},
    {"ifdef ilp32 then None elseif llp64 then None "
      "else {()(u, i, ul, il) => ", " } end", true, true}
  }));
}

TEST_F(ShiftCountTest, OtherLiteralsInAnIfdef)
{
  // A field of an actor, a lambda that a lambda captures, and a bare lambda.
  DO(accepts(methods({
    "ifdef lp64 then object let x: USize = USize(1) << 40 "
      "be b() => None end end",
    "ifdef lp64 then {()(g = {(): USize => USize(1) << 40 }) => g() } end",
    "ifdef lp64 then @{(x: USize): USize => x << 40 } end"
  })));
}

TEST_F(ShiftCountTest, PartialApplication)
{
  // The count that a partial application holds isn't a literal where the shift
  // is.
  DO(accepts(methods({
    "let f' = u~shl(40); f'()",
    "ifdef lp64 then let f' = u~shl(); f'(u << 40) end"
  })));
  DO(rejects(methods({"let f' = u~shl(); f'(u << 40)"}), 2));
}

TEST_F(ShiftCountTest, OutsideAMethodBody)
{
  DO(rejects(
    "class C\n"
    "  let x: USize = USize(1) << 40\n", 2));

  // In y, the literal gets its type from outside the ifdef.
  DO(accepts(
    "class C\n"
    "  let x: USize = ifdef lp64 then USize(1) << 40 else 0 end\n"
    "  let y: USize = ifdef lp64 then 1 << 40 else 0 end\n"
    "  fun f(z: USize = ifdef lp64 then USize(1) << 40 else 0 end) => None\n"
    "  fun g() => f()\n"));

  // Once, and not again in the call that uses the default.
  DO(rejects(
    "class C\n"
    "  fun f(x: USize = USize(1) << 40) => None\n"
    "  fun g() => f()\n", 2));
}

TEST_F(ShiftCountTest, FieldsAndAliases)
{
  DO(rejects(
    "type Size is USize\n"
    "type Size2 is Size\n"
    "class C\n"
    "  let x: USize = 1\n"
    "  let y: USize box = USize(1)\n"
    "  fun f(): USize => x << 40\n"
    "  fun g(): USize => y << 40\n"
    "  fun h(z: Size2) => z << 40\n", {{6, 1}, {7, 1}, {8, 1}}));
}

TEST_F(ShiftCountTest, OnlyConcreteIntegerTypes)
{
  DO(accepts(
    "class C[A: U32]\n"
    "  fun f(x: A) => x << 40\n"
    "class D\n"
    "  fun shl(y: USize): USize => y\n"
    "class E\n"
    "  fun f(x: D) => x << 40\n"));
}

TEST_F(ShiftCountTest, InheritedMethodHasOneError)
{
  DO(rejects(
    "trait T\n"
    "  fun f(x: USize) => x << 40\n"
    "class C is T\n"
    "class D is T\n", 2));
}

TEST_F(ShiftCountTest, ErrorSaysWhatHelps)
{
  struct { const char* body; const char* type; const char* ifdef; } cases[] = {
    {"u << 40", "USize has only 32 bits on some platforms; use U64,",
      "ifdef not ilp32"},
    {"USize(1) << 40", "USize has only 32 bits on some platforms; use U64,",
      "ifdef not ilp32"},
    {"i << 40", "ISize has only 32 bits on some platforms; use I64,",
      "ifdef not ilp32"},
    {"ul << 40", "ULong has only 32 bits on some platforms; use U64,",
      "ifdef lp64"},
    {"il << 40", "ILong has only 32 bits on some platforms; use I64,",
      "ifdef lp64"},
    {"u << 64", NULL, NULL},
    {"U32(1) << 40", NULL, NULL}
  };
  std::vector<std::string> wrong;
  std::vector<std::string> fixed;
  std::map<size_t, size_t> errors;

  for(auto& c : cases)
  {
    wrong.push_back(c.body);
    errors[wrong.size() + 1] = 1;

    if(c.ifdef != NULL)
      fixed.push_back(std::string(c.ifdef) + " then " + c.body + " end");
  }

  DO(rejects(methods(wrong), errors));

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
  {
    auto& c = cases[e->line - 2];
    SCOPED_TRACE(c.body);

    if(c.ifdef == NULL)
    {
      ASSERT_EQ((void*)NULL, e->frame);
      continue;
    }

    ASSERT_NE((void*)NULL, e->frame);
    std::string help = e->frame->msg;
    ASSERT_NE(std::string::npos, help.find(c.type)) << help;
    ASSERT_NE(std::string::npos, help.find(c.ifdef)) << help;
  }

  // The ifdefs work.
  DO(accepts(methods(fixed)));
}
