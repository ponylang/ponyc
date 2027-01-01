#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <type/subtype.h>

#include "util.h"

#include <string>

#define TEST_COMPILE(src) DO(test_compile(src, "verify"))
#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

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
    "use @foo[U8](...)\n"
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


// A supertype and a subtype whose method has one parameter, with these default
// arguments.
static std::string override_program(const char* super, const char* sub,
  const char* provides)
{
  return std::string("trait T\n") +
    "  fun f(l: SourceLoc" + super + "): None\n"
    "class C" + provides + "\n"
    "  fun f(l: SourceLoc" + sub + "): None => None\n"
    "primitive P\n"
    "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
    "interface I\n"
    "  fun f(l: SourceLoc" + super + "): None\n"
    "primitive Use\n"
    "  fun apply(c: C): I => c";
}

TEST_F(DefaultArgsTest, SubtypeKeepsTheKindOfDefaultArgument)
{
  // No default, one that the called method evaluates, and the caller's
  // location.
  const char* kinds[] = {"", " = P.loc()", " = __loc"};

  for(int super = 0; super < 3; super++)
  {
    for(int sub = 0; sub < 3; sub++)
    {
      SCOPED_TRACE(std::string("super") + kinds[super] + ", sub" + kinds[sub]);
      TearDown();
      SetUp();
      add_source_loc_to_builtin();
      std::string src = override_program(kinds[super], kinds[sub], "");

      // A supertype without a default lets no call omit the argument.
      if((super == 0) || (super == sub))
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(),
          "function body isn't the result type");
      }

      TearDown();
      SetUp();
      add_source_loc_to_builtin();
      src = override_program(kinds[super], kinds[sub], " is T");

      if((super == 0) || (super == sub))
      {
        TEST_COMPILE(src.c_str());
      } else {
        const char* errs[] = {"type does not implement its provides list",
          "function body isn't the result type", NULL};
        DO(test_expected_errors(src.c_str(), "verify", errs));
      }
    }
  }
}

TEST_F(DefaultArgsTest, LambdaAndPartialApplicationKeepTheDefaultArgument)
{
  struct { const char* expr; bool ok; } cases[] = {
    {"{(a, b) => a}", false}, {"{(a, b = 2) => a}", true},
    {"M~without()", false}, {"M~with_default()", true}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.expr);
    TearDown();
    SetUp();
    std::string src =
      "interface val I\n"
      "  fun apply(a: U8, b: U8 = 1): U8\n"
      "primitive M\n"
      "  fun without(a: U8, b: U8): U8 => a\n"
      "  fun with_default(a: U8, b: U8 = 3): U8 => a\n"
      "primitive P\n"
      "  fun apply(): I => " + std::string(c.expr);

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

TEST_F(DefaultArgsTest, SubtypeErrorNamesTheParameterAndTheDefault)
{
  const char* src =
    "trait T\n"
    "  fun f(a: U8, b: U8 = 1): None\n"
    "class C is T\n"
    "  fun f(a: U8, b: U8): None => None";

  TEST_ERRORS_1(src, "type does not implement its provides list");
  DO(check_nth_info(0, 0, "parameter b needs a default argument", 4, 16));
  DO(check_nth_info(0, 1, "to match this parameter", 2, 16));
}

TEST_F(DefaultArgsTest, OmittedArgumentThroughUnionNeedsDefaultInEachMember)
{
  const char* members[] = {"(A | B)", "(B | A)", "((A | A) | B)", "Alias"};

  for(const char* type : members)
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "class A\n"
      "  fun f(x: U8 = 1): U8 => x\n"
      "class B\n"
      "  fun f(x: U8): U8 => x\n"
      "type Alias is (A | B)\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f()";
    TEST_ERRORS_1(src.c_str(), "not enough arguments");
    // In every order, this is the parameter of B's method.
    DO(check_nth_info(0, 0, "definition is here", 4, 9));
  }
}

TEST_F(DefaultArgsTest, OmittedArgumentThroughTypeParameterOfUnion)
{
  const char* src =
    "class A\n"
    "  fun f(x: U8 = 1): U8 => x\n"
    "class B\n"
    "  fun f(x: U8): U8 => x\n"
    "primitive P\n"
    "  fun apply[T: (A | B)](u: T) => u.f()";

  TEST_ERRORS_1(src, "not enough arguments");
}

TEST_F(DefaultArgsTest, WrittenArgumentsThroughUnionNeedNoDefault)
{
  // Neither method is a subtype of the other because of the default arguments,
  // but this call uses none.
  const char* src =
    "class A\n"
    "  fun f(x: U8 = 1, y: U8): U8 => x\n"
    "class B\n"
    "  fun f(x: U8, y: U8 = 2): U8 => y\n"
    "trait T\n"
    "  fun f(x: U8 = 1, y: U8): U8\n"
    "trait V\n"
    "  fun f(x: U8, y: U8 = 2): U8\n"
    "primitive P\n"
    "  fun union(u: (A | B)) => u.f(1, 2)\n"
    "  fun isect(u: (T & V)) => u.f(1, 2)";

  TEST_COMPILE(src);
}

TEST_F(DefaultArgsTest, OmittedArgumentThroughIntersectionNeedsOneDefault)
{
  // An object satisfies both members, so its method has the default argument.
  const char* src =
    "trait T\n"
    "  fun f(x: U8 = 1): U8\n"
    "trait V\n"
    "  fun f(x: U8): U8\n"
    "primitive P\n"
    "  fun a(u: (T & V)) => u.f()\n"
    "  fun b(u: (V & T)) => u.f()\n"
    "  fun c[A: (T & V)](u: A) => u.f()\n"
    "  fun d[A: (V & T)](u: A) => u.f()";

  TEST_COMPILE(src);
}

TEST_F(DefaultArgsTest, OmittedArgumentThroughIntersectionWithoutDefault)
{
  const char* src =
    "trait T\n"
    "  fun f(x: U8): U8\n"
    "trait V\n"
    "  fun f(x: U8): U8\n"
    "primitive P\n"
    "  fun apply(u: (T & V)) => u.f()";

  TEST_ERRORS_1(src, "not enough arguments");
}

TEST_F(DefaultArgsTest, OmittedArgumentWithTwoKindsOfDefault)
{
  const char* types[] = {"(A | B)", "(B | A)", "(T & V)", "(V & T)",
    "Union", "Isect", "(Union | A)", "((T & V) | C)", "(C | (T & V))",
    "(V & (N | (T & V)))", "(((T & V) | N) & V)"};

  for(const char* type : types)
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    std::string src =
      "primitive L\n"
      "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
      "class A\n"
      "  fun f(l: SourceLoc = __loc): None => None\n"
      "class B\n"
      "  fun f(l: SourceLoc = L.loc()): None => None\n"
      "class C\n"
      "  fun f(l: SourceLoc): None => None\n"
      "trait T\n"
      "  fun f(l: SourceLoc = __loc): None\n"
      "trait V\n"
      "  fun f(l: SourceLoc = L.loc()): None\n"
      "trait N\n"
      "  fun f(l: SourceLoc): None\n"
      "type Union is (A | B)\n"
      "type Isect is (T & V)\n"
      "primitive P\n"
      "  fun apply[X: " + std::string(type) + "](u: X) => u.f()";
    TEST_ERRORS_1(src.c_str(),
      "can't omit this argument: its default is __loc in some members of the "
      "receiver's type, and a different default in others");
    EXPECT_TRUE(has_info("the parameter of one of them is here"));
  }
}

TEST_F(DefaultArgsTest, OmittedArgumentThroughUnionWithEachKind)
{
  // The member without a default argument decides, whatever the order.
  for(const char* type : {"(A | B | C)", "(C | A | B)", "(A | C | B)",
    "(B | A | C)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    std::string src =
      "primitive L\n"
      "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
      "class A\n"
      "  fun f(l: SourceLoc = __loc): None => None\n"
      "class B\n"
      "  fun f(l: SourceLoc = L.loc()): None => None\n"
      "class C\n"
      "  fun f(l: SourceLoc): None => None\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f()";
    TEST_ERRORS_1(src.c_str(), "not enough arguments");
  }
}

TEST_F(DefaultArgsTest, OmittedArgumentIgnoresMemberThatTheReceiverRulesOut)
{
  // A call on a box can't use T's method, so only V's counts.
  for(const char* type : {"(T box & V box)", "(V box & T box)", "Alias"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "trait T\n"
      "  fun ref f(x: U8 = 1): U8\n"
      "trait V\n"
      "  fun f(x: U8): U8\n"
      "type Alias is (T box & V box)\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f()";
    TEST_ERRORS_1(src.c_str(), "not enough arguments");
    DO(check_nth_info(0, 0, "definition is here", 4, 9));
  }
}

TEST_F(DefaultArgsTest, OmittedArgumentOnReceiverThatCanUseEachMember)
{
  const char* src =
    "trait T\n"
    "  fun ref f(x: U8 = 1): U8\n"
    "trait V\n"
    "  fun f(x: U8): U8\n"
    "primitive P\n"
    "  fun a(u: (T ref & V ref)) => u.f()\n"
    "  fun b(u: (V ref & T ref)) => u.f()";

  TEST_COMPILE(src);
}

TEST_F(DefaultArgsTest, OmittedArgumentOnUnionWithAnIntersection)
{
  // Each member of the union is a receiver of its own. C val can't use T's
  // method, and doesn't have to.
  for(const char* type : {"(C val | (T ref & V ref))",
    "((V ref & T ref) | C val)", "(C val | Alias)", "(Alias | C val)",
    "(Alias | (C val | Alias))"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "trait T\n"
      "  fun ref f(x: U8 = 1): U8\n"
      "trait V\n"
      "  fun f(x: U8): U8\n"
      "class C\n"
      "  fun f(x: U8 = 3): U8 => x\n"
      "type Alias is (T ref & V ref)\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f()";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(DefaultArgsTest, IntersectionsWithOtherReceiversInUnion)
{
  // T's method counts only in the intersection of ref types. A box can't use
  // it, so the other member of the union has no default argument.
  for(const char* type : {"((T ref & V ref) | (T box & V box))",
    "((T box & V box) | (T ref & V ref))"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "trait T\n"
      "  fun ref f(x: U8 = 1): U8\n"
      "trait V\n"
      "  fun f(x: U8): U8\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f()";
    TEST_ERRORS_1(src.c_str(), "not enough arguments");
  }
}

TEST_F(DefaultArgsTest, ReceiverThatRulesOutEveryMemberIsTheError)
{
  const char* src =
    "trait T\n"
    "  fun ref f(x: U8 = 1): U8\n"
    "trait V\n"
    "  fun ref f(x: U8 = 1): U8\n"
    "primitive P\n"
    "  fun apply(u: (T box & V box)): U8 => u.f()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(DefaultArgsTest, ConstraintThatUsesThisDoesNotRuleOutAMember)
{
  // In the constraint of I1's B, `this` is the receiver A, or what a field of
  // type A is seen as through `this`. It isn't I1.
  for(const char* type : {"(I1 #read & I2 #read)", "(I2 #read & I1 #read)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "class Z\n"
      "interface I1\n"
      "  new tag create()\n"
      "  fun box n[B: Array[this->Z ref] #read](x: U8 = 1): U8\n"
      "interface I2\n"
      "  fun box n[B: Any #any](x: U8): (U8 | None)\n"
      "primitive P\n"
      "  fun f[A: " + std::string(type) + "](a: A) =>\n"
      "    a.n[Array[A->Z ref] ref]()\n"
      "class C[A: " + type + "]\n"
      "  let a: A\n"
      "  new create(a': A) => a = consume a'\n"
      "  fun f() => a.n[Array[this->A->Z ref] ref]()";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(DefaultArgsTest, ConstraintThatUsesThisOfAFieldDoesNotRuleOutAMember)
{
  // In a `fun box`, a field of type (I1 ref & I2 ref) is a
  // (this->I1 ref & this->I2 ref).
  for(const char* type : {"(I1 ref & I2 ref)", "(I2 ref & I1 ref)", "Alias"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "class Z\n"
      "interface I1\n"
      "  fun box n[B: Array[this->Z ref] #read](x: U8 = 1): U8\n"
      "interface I2\n"
      "  fun box n[B: Any #any](x: U8): (U8 | None)\n"
      "type Alias is (I1 ref & I2 ref)\n"
      "class C\n"
      "  let a: " + std::string(type) + "\n"
      "  new create(a': " + type + ") => a = a'\n"
      "  fun f() => a.n[Array[this->Z ref] ref]()";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(DefaultArgsTest, MissingDefaultBehindRepeatedTypeParameters)
{
  // Without a memo, the time doubles with each level.
  std::string params = "A0: C, B0: D";

  for(int i = 1; i <= 40; i++)
  {
    std::string last = std::to_string(i - 1);
    std::string both = ": (A" + last + " | B" + last + ")";
    params += ", A" + std::to_string(i) + both + ", B" + std::to_string(i) +
      both;
  }

  std::string src =
    "class C\n"
    "  fun a(x: U8, y: U8 = 1): U8 => x\n"
    "class D\n"
    "  fun a(x: U8, y: U8): U8 => x\n"
    "primitive P\n"
    "  fun f[" + params + "](x: A40): U8 => x.a(1)";
  TEST_ERRORS_1(src.c_str(), "not enough arguments");
}

TEST_F(DefaultArgsTest, OmittedArgumentIgnoresPrivateMethodOfOtherPackage)
{
  for(const char* type : {"(B & A)", "(A & B)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    add_module("lib",
      "trait A\n"
      "  fun _f(x: U8 = 1): U8");
    std::string src =
      "use \"lib\"\n"
      "trait B\n"
      "  fun _f(x: U8): U8\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + "): U8 => u._f()";
    TEST_ERRORS_1(src.c_str(), "not enough arguments");
  }
}

TEST_F(DefaultArgsTest, OmittedArgumentIgnoresMemberThatNeedsAConcreteType)
{
  // T's method needs a type argument with a constructor that it can call, and J
  // is an interface.
  for(const char* type : {"(T & V)", "(V & T)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "interface val K\n"
      "  new val create()\n"
      "interface val J\n"
      "  new val create()\n"
      "trait T\n"
      "  fun f[A: K](x: U8 = 1): U8\n"
      "trait V\n"
      "  fun f[A: Any val](x: U8): U8\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f[J]()";
    TEST_ERRORS_1(src.c_str(), "not enough arguments");
  }
}

TEST_F(DefaultArgsTest, OmittedArgumentThroughRepeatedAliases)
{
  // Without a memo, the time doubles with each alias.
  std::string src =
    "class A\n"
    "  fun f(x: U8 = 1): U8 => x\n"
    "class B\n"
    "  fun f(x: U8): U8 => x\n"
    "type A0 is (A | A)\n"
    "type B0 is (A | B)\n";

  for(int i = 1; i <= 40; i++)
  {
    for(const char* name : {"A", "B"})
    {
      std::string last = name + std::to_string(i - 1);
      src += "type " + (name + std::to_string(i)) + " is (" + last + " | " +
        last + ")\n";
    }
  }

  std::string good = src + "primitive P\n  fun apply(u: A40): U8 => u.f()";
  TEST_COMPILE(good.c_str());
  TearDown();
  SetUp();
  std::string bad = src + "primitive P\n  fun apply(u: B40): U8 => u.f()";
  TEST_ERRORS_1(bad.c_str(), "not enough arguments");
}

TEST_F(DefaultArgsTest, OmittedArgumentIgnoresMemberThatTypeArgumentsRuleOut)
{
  for(const char* type : {"(T & V)", "(V & T)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "trait val Bar\n"
      "trait T\n"
      "  fun f[A: Bar](x: U8 = 1): U8\n"
      "trait V\n"
      "  fun f[A: Any val](x: U8): U8\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f[U8]()";
    TEST_ERRORS_1(src.c_str(), "not enough arguments");
  }
}

TEST_F(DefaultArgsTest, OmittedArgumentOfGenericMemberWithoutTypeArguments)
{
  // Only A's method takes a type argument, so no call fits both.
  for(const char* type : {"(B & A)", "(A & B)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "trait A\n"
      "  fun f[X: Any val](x: U8 = 1): U8\n"
      "trait B\n"
      "  fun f(x: U8): U8\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f()";
    DO(test_error(src.c_str(), "expr"));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    ASSERT_NE((void*)NULL,
      strstr(e->msg, "don't have the same number of type parameters"));
  }
}

TEST_F(DefaultArgsTest, KindOfMemberThatTheReceiverRulesOutDoesNotCount)
{
  // The two kinds would be an error if a box could use T's method.
  for(const char* type : {"(T box & V box)", "(V box & T box)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    std::string src =
      "primitive L\n"
      "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
      "trait T\n"
      "  fun ref f(l: SourceLoc = __loc): None\n"
      "trait V\n"
      "  fun f(l: SourceLoc = L.loc()): None\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(type) + ") => u.f()";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(DefaultArgsTest, SpecializationKeepsTheKindOfDefaultArgument)
{
  const char* src =
    "trait val Bar\n"
    "class C[A: Any val]\n"
    "  fun f(x: U8): U8 iftype A <: Bar => x\n"
    "  fun f(x: U8 = 7): U8 => x";

  TEST_ERRORS_1(src, "this iftype specialization of 'f' needs the same kinds "
    "of default arguments as the 'f' without a guard");
  DO(check_nth_info(0, 0, "parameter x needs a default argument", 3, 9));
}

TEST_F(DefaultArgsTest, SpecializationWithAnotherKindOfDefaultArgument)
{
  for(bool loc : {false, true})
  {
    SCOPED_TRACE(loc);
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    std::string one = loc ? "__loc" : "L.loc()";
    std::string other = loc ? "L.loc()" : "__loc";
    std::string src =
      "trait val Bar\n"
      "primitive L\n"
      "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
      "class C[A: Any val]\n"
      "  fun f(l: SourceLoc = " + one + "): None iftype A <: Bar => None\n"
      "  fun f(l: SourceLoc = " + other + "): None => None";
    TEST_ERRORS_1(src.c_str(), "this iftype specialization of 'f' needs the "
      "same kinds of default arguments as the 'f' without a guard");
  }
}

TEST_F(DefaultArgsTest, SpecializationOfInheritedMethodKeepsTheKindOfDefault)
{
  // The unguarded method comes from the trait. T has no error of its own.
  const char* src =
    "trait val Bar\n"
    "trait T[A: Any val]\n"
    "  fun f(x: U8 = 7): U8 => x\n"
    "class C[A: Any val] is T[A]\n"
    "  fun f(x: U8): U8 iftype A <: Bar => x";

  TEST_ERRORS_1(src, "this iftype specialization of 'f' needs the same kinds "
    "of default arguments as the 'f' without a guard");
}

TEST_F(DefaultArgsTest, SpecializationOfSupertypeKeepsItsKindOfDefault)
{
  // I's guard is undecided for A. With a B, a call on an I can omit the
  // argument, so the methods of C that can run then need the default argument.
  struct { const char* methods; bool ok; } cases[] = {
    {"  fun f(l: SourceLoc): None => None\n", false},
    {"  fun f(l: SourceLoc): None iftype A <: Bar => None\n"
      "  fun f(l: SourceLoc): None => None\n", false},
    {"  fun f(l: SourceLoc = __loc): None => None\n", false},
    {"  fun f(l: SourceLoc = L.loc()): None => None\n", true},
    {"  fun f(l: SourceLoc = L.loc()): None iftype A <: Bar => None\n"
      "  fun f(l: SourceLoc): None => None\n", true}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.methods);
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    std::string src =
      "trait val Bar\n"
      "primitive L\n"
      "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
      "interface I[A: Any val]\n"
      "  fun f(l: SourceLoc = L.loc()): None iftype A <: Bar\n"
      "  fun f(l: SourceLoc): None\n"
      "class C[A: Any val]\n"
      "  new create() => None\n" + std::string(c.methods) +
      "primitive P\n"
      "  fun apply[A: Any val](): I[A] => C[A]";

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

TEST_F(DefaultArgsTest, InheritedSpecializationThatIsNotKeptNeedsNoDefault)
{
  // With U8, T's guard is false. With B, it always holds. Either way, C has
  // only its own f.
  for(const char* arg : {"U8", "B"})
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();
    std::string src =
      "trait val Bar\n"
      "primitive B is Bar\n"
      "trait T[A: Any val]\n"
      "  fun f(x: U8): U8 iftype A <: Bar => x\n"
      "  fun f(x: U8): U8 => x\n"
      "class C is T[" + std::string(arg) + "]\n"
      "  fun f(x: U8 = 7): U8 => x\n"
      "primitive P\n"
      "  fun apply(c: C): U8 => c.f()";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(DefaultArgsTest, SpecializationWhoseGuardHoldsDoesNotHideAMissingDefault)
{
  // In S[A] and D[A], the guard of the second f always holds. The first one can
  // still run, and it has no default argument.
  for(const char* call : {"(s: S[A]) => s.f()", "() => D[A].f()"})
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    std::string src =
      "trait val Bar\n"
      "trait val Baz\n"
      "primitive Z is Baz\n"
      "trait T[A: Any val, X: Any val]\n"
      "  fun f(x: U8): U8 iftype A <: Bar => x\n"
      "  fun f(x: U8 = 5): U8 iftype X <: Baz => x\n"
      "  fun f(x: U8): U8 => x\n"
      "trait S[A: Any val] is T[A, Z]\n"
      "class D[A: Any val] is T[A, Z]\n"
      "  new create() => None\n"
      "primitive P[A: Any val]\n"
      "  fun apply" + std::string(call);
    TEST_ERRORS_1(src.c_str(), "not enough arguments");
  }
}

TEST_F(DefaultArgsTest, SpecializationWhoseGuardHoldsWithAnotherKindOfDefault)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"
    "primitive Z is Baz\n"
    "trait T[A: Any val, X: Any val]\n"
    "  fun f(l: SourceLoc = __loc): None iftype A <: Bar => None\n"
    "  fun f(l: SourceLoc = L.loc()): None iftype X <: Baz => None\n"
    "  fun f(l: SourceLoc): None => None\n"
    "primitive L\n"
    "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
    "trait S[A: Any val] is T[A, Z]\n"
    "primitive P[A: Any val]\n"
    "  fun apply(s: S[A]) => s.f()";

  add_source_loc_to_builtin();
  TEST_ERRORS_1(src, "not enough arguments");
}

TEST_F(DefaultArgsTest, DefaultArgumentThatOnlyASpecializationHas)
{
  // The type arguments select the specialization, so the call can omit the
  // argument.
  const char* src =
    "trait val Bar\n"
    "primitive B is Bar\n"
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(x: U8 = 7): U8 iftype A <: Bar => x\n"
    "  fun f(x: U8): U8 => x\n"
    "primitive P\n"
    "  fun apply(): U8 => C[B].f()";

  TEST_COMPILE(src);
}


TEST_F(DefaultArgsTest, DefaultArgumentThatOnlyTheCallsSpecializationHas)
{
  // The call's own type arguments select the specialization.
  std::string src =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C\n"
    "  new create() => None\n"
    "  fun f[M: Any val](x: U8): String => \"d\"\n"
    "  fun f[M: Any val](x: U8 = 5): String iftype M <: U8 => \"s\"\n"
    "  fun box g[M: Any ref](x: U8): String => \"d\"\n"
    "  fun box g[M: Any ref](x: U8 = 5): String\n"
    "    iftype M <: Cell[this->Foo ref] ref => \"s\"\n"
    "class D\n"
    "  new create() => None\n"
    "  fun f[M: Any val](x: U8): String => \"d\"\n"
    "  fun f[M: Any val](x: U8 = 6): String iftype M <: U8 => \"s\"\n"
    "primitive P\n";

  std::string selected = src + "  fun a(): String => C.f[U8]()\n";
  TEST_COMPILE(selected.c_str());

  TearDown();
  SetUp();
  std::string in_union = src + "  fun a(x: (C | D)): String => x.f[U8]()\n";
  TEST_COMPILE(in_union.c_str());

  TearDown();
  SetUp();
  std::string other = src + "  fun a(): String => C.f[U16]()\n";
  TEST_ERRORS_1(other.c_str(), "not enough arguments");

  // The check of a left out argument doesn't know what `this` is.
  TearDown();
  SetUp();
  std::string on_this = src +
    "  fun a(x: C ref): String => x.g[Cell[Foo ref] ref]()\n";
  TEST_ERRORS_1(on_this.c_str(), "not enough arguments");
}

// With `Any val`, the second guard always holds, so the call can't run the
// unguarded method. Only the defaults of the specializations count. With `Baz`,
// it can.
TEST_F(DefaultArgsTest, DefaultArgumentOfEachMethodThatCanRun)
{
  const char* callee = "SourceLoc = L.loc()";
  const char* loc = "SourceLoc = __loc";
  const char* none = "SourceLoc";

  const struct { const char* first; const char* second; const char* guard;
    bool ok; } cases[] =
  {
    {callee, callee, "Any val", true},
    {loc, loc, "Any val", true},
    {callee, loc, "Any val", false},
    {loc, callee, "Any val", false},
    {none, callee, "Any val", false},
    {callee, none, "Any val", false},
    {callee, callee, "Baz", false}
  };

  const char* calls[] = {"(k: K[A]) => k.f()", "(k: (K[A] & N)) => k.f()",
    "(k: K[A]) => (k~f())()", "(k: M) => k.f[A]()"};

  for(const auto& c : cases)
  {
    for(const char* call : calls)
    {
      std::string src = "";

      for(const char* params : {"K[A: Any val]\n  fun f",
        "M\n  fun f[A: Any val]"})
      {
        std::string name = params;
        std::string method = name.substr(name.find('\n') + 1);
        src += "trait " + name + "(l: SourceLoc): None => None\n" +
          method + "(l: " + c.first + "): None iftype A <: Bar => None\n" +
          method + "(l: " + c.second + "): None iftype A <: " + c.guard +
          " => None\n";
      }

      src += std::string(
        "trait val Bar\n"
        "trait val Baz\n"
        "interface N\n"
        "primitive L\n"
        "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
        "primitive P[A: Any val]\n"
        "  fun apply") + call;

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      add_source_loc_to_builtin();

      if(c.ok)
        DO(test_compile(src.c_str(), "expr"));
      else
        TEST_ERRORS_1(src.c_str(), "not enough arguments");
    }
  }
}

TEST_F(DefaultArgsTest, ErrorNamesTheMethodThatCanRunWithoutADefault)
{
  const char* src =
    "class val K[A: Any val]\n"
    "  new val create() => None\n"
    "  fun f(x: U8): U8 => x\n"
    "  fun f(y: U8): U8 iftype A <: U8 => y\n"
    "  fun f(z: U8 = 2): U8 iftype A <: Any val => z\n"
    "primitive P[A: Any val]\n"
    "  fun apply(): U8 => K[A].f()";

  TEST_ERRORS_1(src, "not enough arguments");
  errormsg_t* info = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, info);
  ASSERT_STREQ("definition is here", info->msg);
  ASSERT_EQ((size_t)4, info->line);
}

TEST_F(DefaultArgsTest, SubtypeNeedsTheDefaultOfEachMethodThatCanRun)
{
  // A call on a K[A] can omit the argument, so each subtype needs a default.
  const char* classes =
    "trait K[A: Any val]\n"
    "  fun f(x: U8): U8 => x\n"
    "  fun f(x: U8 = 1): U8 iftype A <: U8 => x\n"
    "  fun f(x: U8 = 2): U8 iftype A <: Any val => x\n"
    "class X[A: Any val] is K[A]\n"
    "  new create() => None\n"
    "primitive P[A: Any val]\n"
    "  fun g(): U8 => let k: K[A] = X[A]; k.f()\n";

  std::string src = classes;
  TEST_COMPILE(src.c_str());

  TearDown();
  SetUp();
  size_t at = src.find("primitive P");
  src.insert(at, "  fun f(x: U8 = 3): U8 => x\n");
  TEST_COMPILE(src.c_str());

  TearDown();
  SetUp();
  src = classes;
  src.insert(at, "  fun f(x: U8): U8 => x\n");
  TEST_ERRORS_1(src.c_str(), "type does not implement its provides list");
}

TEST_F(DefaultArgsTest, GuardsThatTakeTooMuchWorkDontHideAMissingDefault)
{
  // Without a limit on the work, the check of the omitted argument takes about
  // a minute.
  const char* src =
    "interface box I[A: Any #any]\n"
    "  fun box f0[M: Any #any](x: U8): Any val\n"
    "  fun box f0[M: Any #any](x: U8 = 1): U8 iftype A <: I[M] #any\n"
    "  fun box f1[M: Any #any](x: U8): Any val\n"
    "  fun box f1[M: Any #any](x: U8 = 1): U8 iftype M <: I[A] #any\n"
    "class K[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box f0[M: Any #any](x: U8): Any val => None\n"
    "  fun box f0[M: Any #any](x: U8 = 1): U8 iftype A <: I[M] #any => 1\n"
    "  fun box f1[M: Any #any](x: U8): Any val => None\n"
    "  fun box f1[M: Any #any](x: U8 = 1): U8 iftype M <: I[A] #any => 1\n"
    "primitive G\n"
    "  fun a() =>\n"
    "    let x: Any val = K[K[String] ref].f0[K[K[U8] ref] ref]()";

  size_t before = subtype_work_count();
  const char* errs[] = {"not enough arguments", NULL};
  DO(test_expected_errors(src, "expr", errs));
  size_t work = subtype_work_count() - before;
  ASSERT_LT(work, (size_t)1000000);
}

TEST_F(DefaultArgsTest, UndecidedSpecializationCannotOmitItsOwnDefault)
{
  const char* src =
    "trait val Bar\n"
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(x: U8 = 7): U8 iftype A <: Bar => x\n"
    "  fun f(x: U8): U8 => x\n"
    "primitive P[A: Any val]\n"
    "  fun apply(): U8 => C[A].f()";

  TEST_ERRORS_1(src, "not enough arguments");
}

TEST_F(DefaultArgsTest, OmittedArgumentDoesNotStopRecovery)
{
  // The default argument is a ref, but it has no alias in the caller.
  const char* src =
    "interface I\n"
    "  fun ref f(x: Array[U8] = Array[U8])\n"
    "class C\n"
    "  new create() => None\n"
    "  fun ref f(x: Array[U8] = Array[U8]) => None\n"
    "primitive P\n"
    "  fun on_class(c: C iso) => c.f()\n"
    "  fun on_interface(c: I iso) => c.f()\n"
    "  fun on_union(c: (C iso | C iso)) => c.f()\n"
    "  fun in_recover(): C iso^ => recover C.>f() end";

  TEST_COMPILE(src);
}

TEST_F(DefaultArgsTest, OmittedArgumentDoesNotStopConstructorRecovery)
{
  const char* src =
    "class C\n"
    "  new create(x: Array[U8] = Array[U8]) => None\n"
    "  fun ref f(x: Array[U8] = Array[U8]) => None\n"
    "class D\n"
    "  let c: C iso\n"
    "  let d: C trn\n"
    "  let e: C val\n"
    "  new create() => c = C; d = C; e = C\n"
    "primitive P\n"
    "  fun on_trn(c: C trn) => c.f()\n"
    "  fun chain(c: C iso): C iso^ => (consume c).>f()\n"
    "  fun outer(c: C ref): C iso^ => recover c.f(); C end";

  TEST_COMPILE(src);
}

TEST_F(DefaultArgsTest, WrittenArgumentStopsRecovery)
{
  const char* src =
    "class C\n"
    "  fun ref f(x: Array[U8] = Array[U8]) => None\n"
    "primitive P\n"
    "  fun apply(c: C iso, x: Array[U8]) => c.f(x)";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(DefaultArgsTest, WrittenArgumentBesideAnOmittedOneStopsRecovery)
{
  const char* src =
    "interface I\n"
    "  fun ref f(x: Array[U8], y: Array[U8] = Array[U8])\n"
    "primitive P\n"
    "  fun apply(c: I iso, x: Array[U8]) => c.f(x)";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(DefaultArgsTest, ResultStopsRecoveryWithAnOmittedArgument)
{
  // The result is an alias of an object that the receiver can reach.
  const char* src =
    "interface I\n"
    "  fun ref f(x: Array[U8] = Array[U8]): Array[U8]\n"
    "primitive P\n"
    "  fun apply(c: I iso): Array[U8] => c.f()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(DefaultArgsTest, OmittedArgumentInTheTree)
{
  // A call that can run only one method has a copy of its default argument,
  // unless that method is a partial application's lambda. In any other call,
  // the argument is left to the method that runs.
  const char* src =
    "trait T\n"
    "  fun f(x: U8 = 1): U8\n"
    "class C is T\n"
    "  fun f(x: U8 = 2): U8 => x\n"
    "class D\n"
    "  fun known(c: C): U8 => c.f()\n"
    "  fun unknown(t: T): U8 => t.f()";

  TEST_COMPILE(src);

  for(const char* name : {"known", "unknown"})
  {
    ast_t* body = ast_childidx(lookup_member("D", name), 7);
    ast_t* arg = ast_child(ast_childidx(ast_child(body), 1));
    ASSERT_ID((name[0] == 'k') ? TK_SEQ : TK_OMITTEDARG, arg);
  }
}

// `P.apply` makes the call `call` on a partial application of f. `type` is the
// type of the receiver.
static std::string partial_program(const std::string& type,
  const std::string& call)
{
  return "primitive L\n"
    "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
    "class A is N\n"
    "  fun f(l: SourceLoc = __loc): None => None\n"
    "class B is N\n"
    "  fun f(l: SourceLoc = L.loc()): None => None\n"
    "class C\n"
    "  fun f(l: SourceLoc): None => None\n"
    "class D\n"
    "  fun f(l: SourceLoc = L.loc()): None => None\n"
    "trait T\n"
    "  fun f(l: SourceLoc = __loc): None\n"
    "trait V\n"
    "  fun f(l: SourceLoc = L.loc()): None\n"
    "trait N\n"
    "  fun f(l: SourceLoc): None\n"
    "interface CanOmit\n"
    "  fun apply(l: SourceLoc = L.loc()): None\n"
    "type Mixed is (T & V)\n"
    "type Kinds is (A | B)\n"
    "primitive P\n"
    "  fun apply[X: " + type + "](u: X) =>\n"
    "    let g = u~f()\n"
    "    " + call;
}

TEST_F(DefaultArgsTest, PartialApplicationOmitsArgumentThatEachMemberCan)
{
  for(const char* type : {"(B | D)", "(V & N)", "(N & V)", "(A | A)", "(T & N)",
    "(N & T)", "((B | D) & N)", "(N & (B | D))", "((V & N) | D)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    TEST_COMPILE(partial_program(type, "g()").c_str());
  }
}

TEST_F(DefaultArgsTest, PartialApplicationOfUnionThatNeedsTheArgument)
{
  // A member has no default argument, or one member has `__loc` and another
  // one doesn't. The partial application is accepted, but its result needs the
  // argument.
  for(const char* type : {"(B | C)", "(C | B)", "(A | B)", "(B | A)",
    "((A | B) & N)", "(N & (A | B))", "(A | B | C)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    TEST_ERRORS_1(partial_program(type, "g()").c_str(), "not enough arguments");

    // The error points to the parameter that has no default argument.
    if(std::string(type).find('C') != std::string::npos)
      DO(check_nth_info(0, 0, "definition is here", 8, 9));

    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    TEST_ERRORS_1(partial_program(type, "let o: CanOmit = g").c_str(),
      "right side must be a subtype of left side");

    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    TEST_COMPILE(partial_program(type, "g(L.loc())").c_str());
  }
}

TEST_F(DefaultArgsTest, PartialApplicationOfIntersectionWithTwoKindsOfDefault)
{
  // An object of this type would need both kinds of default argument. This is
  // an error even if each call of the lambda has the argument.
  for(const char* type : {"(T & V)", "(V & T)", "Mixed", "(N & T & V)",
    "((T & V) | B)", "(B | (V & T))", "(Mixed | (A | Mixed))",
    "((T & V) | C)", "(C | (T & V))", "(C | (T & V) | B)", "(C | (B | Mixed))",
    "((A | B) & V)", "(T & (A | B))", "((T | V) & (A | B))",
    "((Kinds | (A | Kinds)) & V)"})
  {
    for(const char* call : {"g()", "g(L.loc())"})
    {
      SCOPED_TRACE(std::string(type) + " " + call);
      TearDown();
      SetUp();
      add_source_loc_to_builtin();
      TEST_ERRORS_1(partial_program(type, call).c_str(),
        "can't partially apply 'f' without an argument for 'l': its default is "
        "__loc in some members of the receiver's type, and a different default "
        "in others");
      EXPECT_TRUE(has_info("the parameter of one of them is here"));
    }
  }

  // With the argument bound, the lambda has no parameter for it.
  TearDown();
  SetUp();
  add_source_loc_to_builtin();
  std::string src = partial_program("(T & V)", "u~f(L.loc())()");
  src.replace(src.find("    let g = u~f()\n"), 18, "");
  TEST_COMPILE(src.c_str());
}

TEST_F(DefaultArgsTest, PartialApplicationWithLocationOfAnotherType)
{
  // The lambda has the parameters of the longer method. The first one takes
  // what either method takes, so a location fits in it.
  struct { const char* type; const char* arg; } cases[] = {
    {"(T & V)", "\"s\""}, {"(T & V)", ""}, {"(V & T)", "\"s\""},
    {"(V & T)", ""}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.type) + " g(" + c.arg + ")");
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    std::string src =
      "trait T\n"
      "  fun f(x: String, y: U8 = 0): None\n"
      "trait V\n"
      "  fun f(x: SourceLoc = __loc): None\n"
      "primitive P\n"
      "  fun apply(u: " + std::string(c.type) + ") =>\n"
      "    let g = u~f()\n"
      "    g(" + c.arg + ")";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(DefaultArgsTest, PartialApplicationWithDefaultForTheEnclosingThis)
{
  // The parameter's type has the viewpoint of the enclosing method's `this`.
  const char* src =
    "class V\n"
    "class C\n"
    "  fun box m[X](x: (X! | None) = None) => None\n"
    "class E\n"
    "  let c: C = C\n"
    "  fun box f() =>\n"
    "    (c~m[this->V]())()";

  TEST_COMPILE(src);
}

TEST_F(DefaultArgsTest, PartialApplicationPassesTheOmittedArgumentOn)
{
  // Whether one method can run or more, the lambda has no copy of the default
  // argument, and neither does a call of it.
  const char* src =
    "trait T\n"
    "  fun f(x: U8 = 1): U8\n"
    "class C is T\n"
    "  fun f(x: U8 = 2): U8 => x\n"
    "class D\n"
    "  fun known(c: C): U8 => (c~f())()\n"
    "  fun unknown(t: T): U8 => (t~f())()";

  TEST_COMPILE(src);

  for(const char* name : {"known", "unknown"})
  {
    SCOPED_TRACE(name);
    ast_t* call = ast_child(ast_childidx(lookup_member("D", name), 7));
    ASSERT_ID(TK_CALL, call);
    ASSERT_ID(TK_OMITTEDARG, ast_child(ast_childidx(call, 1)));
  }

  size_t lambdas = 0;

  for(ast_t* def = ast_child(file); def != NULL; def = ast_sibling(def))
  {
    ast_t* apply = (ast_id(def) == TK_CLASS) ? lookup_in(def, "apply") : NULL;

    if(apply == NULL)
      continue;

    ast_t* param = ast_child(ast_childidx(apply, 3));
    ASSERT_ID(TK_OMITTEDARG, ast_child(ast_childidx(param, 2)));
    lambdas++;
  }

  ASSERT_EQ(2u, lambdas);
}

TEST_F(DefaultArgsTest, PartialApplicationOfBareSpecializationInIftype)
{
  // The lambda is outside the iftype, where the type argument doesn't select
  // the specialization with the default argument.
  for(bool omits : {false, true})
  {
    SCOPED_TRACE(omits);
    TearDown();
    SetUp();
    std::string src = std::string(
      "primitive P\n"
      "  fun @bare[A: Any val](a: U8, b: U8 = 2): U8 iftype A <: U8 => a\n"
      "  fun @bare[A: Any val](a: U8, b: U8): U8 => a\n"
      "primitive Q\n"
      "  fun go[A: Any val](): U8 =>\n"
      "    iftype A <: U8 then (P~bare[A]())(1") + (omits ? "" : ", 2") +
      ") else 0 end";

    if(omits)
    {
      TEST_ERRORS_1(src.c_str(), "not enough arguments");
    } else {
      TEST_COMPILE(src.c_str());
    }
  }
}

// The test builtin has no SourceLoc.
static const char* source_loc =
  "interface val SourceLoc\n"
  "  fun file(): String\n"
  "  fun type_name(): String\n"
  "  fun method_name(): String\n"
  "  fun line(): USize\n"
  "  fun pos(): USize\n";

TEST_F(DefaultArgsTest, MethodWithMoreParametersAsShorterMethod)
{
  // The default arguments of up to two parameters: none, a value or `__loc`.
  const char* defaults[] = {"", " = 0", " = __loc"};
  const char* types[] = {"U8", "U8", "SourceLoc"};

  for(bool bare : {false, true})
  {
    for(int super_count = 0; super_count < 3; super_count++)
    {
      for(int sub_count = 0; sub_count < 3; sub_count++)
      {
        for(int kinds = 0; kinds < 9; kinds++)
        {
          int kind[] = {kinds % 3, kinds / 3};
          std::string sub_params;
          std::string super_params;
          bool fits = (sub_count == super_count) ||
            ((sub_count > super_count) && !bare);

          for(int i = 0; i < 2; i++)
          {
            std::string param = std::string(i == 0 ? "" : ", ") +
              (i == 0 ? "a: " : "b: ") + types[kind[i]];

            if(i < super_count)
              super_params += param;

            if(i < sub_count)
              sub_params += param + defaults[kind[i]];

            if((i >= super_count) && (i < sub_count) && (kind[i] != 1))
              fits = false;
          }

          std::string at = bare ? "@" : "";
          std::string src = std::string(source_loc) +
            "interface val I\n"
            "  fun " + at + "f(" + super_params + ")\n"
            "class val C\n"
            "  fun " + at + "f(" + sub_params + ") => None\n"
            "primitive P\n"
            "  fun apply(c: C): I => c";

          SCOPED_TRACE(src);
          TearDown();
          SetUp();

          if(fits)
          {
            TEST_COMPILE(src.c_str());
          } else {
            TEST_ERRORS_1(src.c_str(),
              "function body isn't the result type");
          }
        }
      }
    }
  }
}

TEST_F(DefaultArgsTest, MethodWithMoreParametersNeedsDefaultArgument)
{
  std::string src = std::string(source_loc) +
    "interface val I\n"
    "  fun f(a: U8)\n"
    "class val C\n"
    "  fun f(a: U8, b: U8) => None\n"
    "class val D\n"
    "  fun f(a: U8, b: SourceLoc = __loc) => None\n"
    "primitive P\n"
    "  fun c(x: C) => let i: I = x\n"
    "  fun d(x: D) => let i: I = x";

  const char* errs[] = {"right side must be a subtype of left side",
    "right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  bool c = false;
  bool d = false;

  for(; e != NULL; e = e->next)
  {
    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    {
      c = c || (strcmp(f->msg, "parameter b needs a default argument") == 0);
      d = d || (strcmp(f->msg,
        "parameter b needs a default argument other than __loc") == 0);
    }
  }

  ASSERT_TRUE(c);
  ASSERT_TRUE(d);
}

TEST_F(DefaultArgsTest, CallOnUnionWithMethodsOfDifferentLengths)
{
  const char* later = "not enough arguments: a member of the receiver's type "
    "needs one that another member doesn't take";
  const char* location = "can't call this method: a member of the receiver's "
    "type has a parameter with the default __loc that another member doesn't "
    "have";
  const char* partial = "can't partially apply 'f': it takes more arguments in "
    "some members of the receiver's type than in others";

  struct { const char* params; const char* call; const char* error; } cases[] =
  {
    {"a: U8, b: U8 = 0", "u.f(1)", NULL},
    {"a: U8, b: U8", "u.f(1)", later},
    {"a: U8, b: U8 = 0, c: U8", "u.f(1)", later},
    {"a: U8, b: SourceLoc = __loc", "u.f(1)", location},
    {"a: U8, b: U8 = 0", "u.f(1, 2)", "too many arguments"},
    {"a: U8, b: U8 = 0", "u.f(1 where b = 2)", "not a parameter name"},
    {"a: U8, b: U8 = 0", "u~f()", partial},
    {"a: U8, b: U8 = 0", "u~f(1)", partial}
  };

  for(auto& c : cases)
  {
    for(const char* type : {"(A | B)", "(B | A)"})
    {
      std::string src = std::string(source_loc) +
        "class val A\n"
        "  fun f(a: U8) => None\n"
        "class val B\n"
        "  fun f(" + c.params + ") => None\n"
        "primitive P\n"
        "  fun apply(u: " + type + ") => " + c.call;

      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }
}

TEST_F(DefaultArgsTest, PartialApplicationOnUnionWithMethodsOfDifferentLengths)
{
  // The shortest method has no parameters. In the second union, J2's method has
  // none, and the types of the other two can't be combined.
  const char* src =
    "interface val J1\n"
    "  fun f(x: String): String\n"
    "interface val J2\n"
    "  fun f(): String ?\n"
    "class val A\n"
    "  fun f(): U8 => 1\n"
    "class val B\n"
    "  fun f(x: U8 = 2): U8 => x\n"
    "class val C\n"
    "  fun f(x: U32 = 1): String => \"\"\n"
    "primitive P\n"
    "  fun one(u: (A | B)) => u~f()\n"
    "  fun two(u: ((J1 & J2) | C)) => u~f()";

  const char* errs[] = {"can't partially apply 'f'",
    "can't partially apply 'f'", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(DefaultArgsTest, PatternWithDefaultsOfBareEqAndLocation)
{
  // A match has no location for eq. A bare eq can use its own default argument,
  // but it isn't a shorter bare function.
  std::string prelude = std::string(source_loc) +
    "class val C\n"
    "class val L\n"
    "  fun eq(that: C box, l: SourceLoc = __loc): Bool => true\n"
    "class val B\n"
    "  fun @eq(that: C box, more: U8 = 1): Bool => true\n"
    "interface val Short\n"
    "  fun @eq(that: C box): Bool\n"
    "primitive P\n";
  const char* match = ", c: C): Bool =>\n"
    "    match c\n"
    "    | p => true\n"
    "    else\n"
    "      false\n"
    "    end";

  TEST_COMPILE((prelude + "  fun apply(p: B" + match).c_str());

  TearDown();
  SetUp();
  TEST_ERRORS_1((prelude + "  fun apply(p: L" + match).c_str(),
    "eq must take a single argument when pattern matching");

  TearDown();
  SetUp();
  TEST_ERRORS_1((prelude + "  fun apply(b: B) => let s: Short = b").c_str(),
    "right side must be a subtype of left side");
}

TEST_F(DefaultArgsTest, BareMethodsOfDifferentLengthsInUnion)
{
  // A bare function has no version without its last parameters.
  for(const char* type : {"(A | B)", "(B | A)"})
  {
    for(const char* call : {"u.f(1)", "u~f(1)"})
    {
      std::string src = std::string(
        "class val A\n"
        "  fun @f(a: U8): None => None\n"
        "class val B\n"
        "  fun @f(a: U8, b: U8 = 0): None => None\n"
        "primitive P\n"
        "  fun apply(u: ") + type + ") => " + call;

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "a member of the union type has an "
        "incompatible method signature");
    }
  }
}

TEST_F(DefaultArgsTest, PatternWithEqThatNeedsAnotherArgument)
{
  for(const char* def : {" = true", ""})
  {
    for(const char* type : {"(C | D)", "(D | C)", "D"})
    {
      std::string src = std::string(
        "class val C\n"
        "  fun eq(that: C box): Bool => true\n"
        "class val D\n"
        "  fun eq(that: C box, strict: Bool") + def + "): Bool => strict\n"
        "primitive P\n"
        "  fun apply(p: " + type + ", c: C): Bool =>\n"
        "    match c\n"
        "    | p => true\n"
        "    else\n"
        "      false\n"
        "    end";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(def[0] != '\0')
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(),
          "eq must take a single argument when pattern matching");
      }
    }
  }
}

TEST_F(DefaultArgsTest, FinalWithExtraDefaultArgumentThatSends)
{
  for(bool sends : {false, true})
  {
    SCOPED_TRACE(sends);
    TearDown();
    SetUp();
    std::string src = std::string(
      "actor Other\n"
      "  new create() => None\n"
      "class C\n"
      "  fun f(x: Any tag = ") + (sends ? "Other" : "None") + ") => None\n"
      "interface Short\n"
      "  fun f()\n"
      "primitive Run\n"
      "  fun go[A: Short box](a: A) => a.f()\n"
      "class Holder\n"
      "  fun _final() => Run.go[C box](C)";

    if(sends)
    {
      const char* errs[] = {"_final cannot create actors or send messages",
        NULL};
      DO(test_expected_errors(src.c_str(), "final", errs));
    } else {
      DO(test_compile(src.c_str(), "final"));
    }
  }
}

TEST_F(DefaultArgsTest, ConsumedFieldInExtraDefaultArgument)
{
  // The default argument of a behaviour runs before the message is sent.
  for(bool sends : {false, true})
  {
    for(bool uses : {false, true})
    {
      SCOPED_TRACE(std::string(sends ? "be" : "fun") + (uses ? " uses" : ""));
      TearDown();
      SetUp();
      std::string method = sends ? "be" : "fun";
      std::string src = std::string(
        "class iso K\n"
        "primitive Sink\n"
        "  fun apply(k: K iso) => None\n"
        "primitive W\n"
        "  fun w(c: C): U8 => c.a = K; 1\n") +
        (sends ? "actor" : "class") + " D\n"
        "  new create() => None\n"
        "  " + method + " f(x: U8 = " + (uses ? "W.w(C)" : "1") + ") => None\n"
        "interface tag Short\n"
        "  " + method + " tag f()\n"
        "primitive P\n"
        "  fun go[A: Short tag](d: A) => d.f()\n"
        "class C\n"
        "  var a: K iso\n"
        "  new create() => a = K\n"
        "  fun ref run(d: D tag) =>\n"
        "    a = (Sink(consume a); P.go[D tag](d); K)";

      size_t at = src.find("be tag");

      if(at != std::string::npos)
        src.replace(at, 6, "be");

      at = src.find("  fun f(x");

      if(at != std::string::npos)
        src.replace(at, 6, "  fun tag ");

      if(uses)
      {
        TEST_ERRORS_1(src.c_str(), "can't call 'go' while 'a' is consumed");
      } else {
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(DefaultArgsTest, DefaultArgumentCyclesRejected)
{
  struct Case
  {
    const char* name;
    const char* src;
    const char* err;
    size_t err_line;
    const char* frame1;
    size_t line1;
    const char* frame2;
    size_t line2;
  } const cases[] = {
    {"calls_its_own_method",
      "primitive P\n"
      "  fun f(x: U8 = P.f()): U8 => x\n"
      "actor Main\n"
      "  new create(env: Env) => P.f(3)\n",
      "default argument of parameter 'x' of 'P.f' uses itself through "
      "default arguments",
      2, "default argument of parameter 'x' of 'P.f' is here", 2, NULL, 0},
    {"cycle_across_two_primitives",
      "primitive P\n"
      "  fun f(x: U8 = Q.g()): U8 => x\n"
      "primitive Q\n"
      "  fun g(y: U8 = P.f()): U8 => y\n"
      "actor Main\n"
      "  new create(env: Env) => P.f(3)\n",
      "default argument of parameter 'x' of 'P.f' uses itself through "
      "default arguments",
      4, "default argument of parameter 'x' of 'P.f' is here", 2,
      "default argument of parameter 'y' of 'Q.g' is here", 4},
    {"cycle_between_two_methods_callee_first",
      "primitive P\n"
      "  fun g(y: U8 = P.f()): U8 => y\n"
      "  fun f(x: U8 = P.g()): U8 => x\n"
      "actor Main\n"
      "  new create(env: Env) => P.f(3)\n",
      "default argument of parameter 'y' of 'P.g' uses itself through "
      "default arguments",
      3, "default argument of parameter 'y' of 'P.g' is here", 2,
      "default argument of parameter 'x' of 'P.f' is here", 3},
    {"cycle_between_two_methods_caller_first",
      "primitive P\n"
      "  fun f(x: U8 = P.g()): U8 => x\n"
      "  fun g(y: U8 = P.f()): U8 => y\n"
      "actor Main\n"
      "  new create(env: Env) => P.f(3)\n",
      "default argument of parameter 'x' of 'P.f' uses itself through "
      "default arguments",
      3, "default argument of parameter 'x' of 'P.f' is here", 2,
      "default argument of parameter 'y' of 'P.g' is here", 3}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(c.src, "expr", errs));
    DO(check_error_line(0, c.err_line));
    DO(check_info_count(0, c.frame2 != NULL ? 2 : 1));
    DO(check_frame_at_line(0, c.line1, c.frame1));
    if(c.frame2 != NULL)
      DO(check_frame_at_line(0, c.line2, c.frame2));
  }
}

TEST_F(DefaultArgsTest, PartiallyApplyingOwnMethodInDefaultRejected)
{
  const char* src =
    "primitive P\n"
    "  fun without(x: U8 = P~without()()): U8 => x\n"
    "  fun outside(x: U8 = P~outside()(1)): U8 => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.without()\n"
    "    P.outside()\n";

  const char* errs[] = {
    "default argument of parameter 'x' of 'P.without' uses itself through "
    "default arguments",
    "default argument of parameter 'x' of 'P.outside' uses itself through "
    "default arguments",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 2));
  DO(check_info_count(0, 1));
  DO(check_frame_at_line(0, 2,
    "default argument of parameter 'x' of 'P.without' is here"));
  DO(check_error_line(1, 3));
  DO(check_info_count(1, 1));
  DO(check_frame_at_line(1, 3,
    "default argument of parameter 'x' of 'P.outside' is here"));
}

TEST_F(DefaultArgsTest, CallingOwnMethodInClassDefaultRejected)
{
  const char* src =
    "class C\n"
    "  fun n(): U8 => 3\n"
    "  fun f(x: U8 = n()): U8 => x\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()\n";

  const char* errs[] = {"can't reference 'this' in a default argument", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 3));
}

TEST_F(DefaultArgsTest, UncalledDefaultStillVerified)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun g(x: U8 = try 3 else 4 end): U8 => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"try expression never results in an error", NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_line(0, 3));
}
