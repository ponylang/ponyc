#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>

#include "util.h"

#include <string>

class DefaultArgsTest : public PassTest
{
protected:
  // The number of nodes in `ast` and in the types of its nodes.
  static size_t size(ast_t* ast)
  {
    if(ast == NULL)
      return 0;

    size_t n = 1 + size(ast_type(ast));

    for(ast_t* child = ast_child(ast); child != NULL;
      child = ast_sibling(child))
    {
      n += size(child);
    }

    return n;
  }

  // The size of a program after the expr pass. It has `levels` declarations
  // `next` whose default argument calls the next one, then `last`, then
  // `main`. In them, # is the number of the declaration, and + the next one.
  size_t program_size(int levels, const std::string& start,
    const std::string& next, const std::string& last, const std::string& main)
  {
    std::string src = start;

    for(int i = 0; i <= levels; i++)
    {
      for(char c : (i < levels) ? next : last)
      {
        if(c == '#')
          src += std::to_string(i);
        else if(c == '+')
          src += std::to_string(i + 1);
        else
          src += c;
      }
    }

    src += "actor Main\n  new create(env: Env) => " + main + "\n";

    TearDown();
    SetUp();
    test_compile(src.c_str(), "expr");
    return size(program);
  }

  // The default argument of level n is where it's written and in the call of
  // each level before it. So the size grows at most with the square of the
  // number of levels, and 8 levels add at most 4 times as much as 4 levels. The
  // limit of 5 leaves some room. If the size doubled with each level, 8 levels
  // would add 17 times as much.
  void check_size(const char* start, const char* next, const char* last,
    const char* main)
  {
    SCOPED_TRACE(next);
    size_t none = program_size(0, start, next, last, main);
    size_t four = program_size(4, start, next, last, main);
    size_t eight = program_size(8, start, next, last, main);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_LT(none, four);
    EXPECT_LT(eight - none, 5 * (four - none));
  }
};


TEST_F(DefaultArgsTest, NestedDefaultArgumentsDoNotDoubleInSize)
{
  const char* d =
    "primitive D\n";
  const char* method =
    "  fun f#(x: U8 = 0): U8 => x\n";

  DO(check_size(d, "  fun f#(x: U8 = D.f+()): U8 => x\n", method, "D.f0()"));

  // The type arguments give the method reference a second type.
  DO(check_size(d,
    "  fun f#[A: Any val](x: U8 = D.f+[A]()): U8 => x\n",
    "  fun f#[A: Any val](x: U8 = 0): U8 => x\n", "D.f0[U8]()"));

  DO(check_size(d,
    "  fun f#(y: U8 = 0, x: U8 = D.f+(where y = 1)): U8 => x\n",
    "  fun f#(y: U8 = 0, x: U8 = 0): U8 => x\n", "D.f0()"));

  DO(check_size(d, "  fun f#(x: U8 = D~f+()()): U8 => x\n", method,
    "D.f0()"));

  DO(check_size(d, "  fun f#(x: U8 = {(y: U8 = D.f+()): U8 => y}()): U8 => x\n",
    method, "D.f0()"));

  DO(check_size(
    "use @foo[U8](p: Pointer[None] tag)\n"
    "primitive D\n",
    "  fun f#[A: Any val](x: U8 = @foo(addressof D.f+[A])): U8 => x\n",
    "  fun f#[A: Any val](x: U8 = 0): U8 => x\n", "D.f0[U8]()"));

  DO(check_size(
    "class E\n"
    "  new create() => None\n",
    "  fun ref f#(x: E = E.>f+()): U8 => 1\n", method, "E.>f0()"));

  DO(check_size("",
    "class C#\n"
    "  new create(x: C+ = C+) => None\n",
    "class C#\n"
    "  new create(x: U8 = 0) => None\n", "C0"));

  DO(check_size("actor A\n",
    "  be f#(x: (A | None) = A.>f+()) => None\n",
    "  be f#(x: U8 = 0) => None\n", "A.f0()"));
}
