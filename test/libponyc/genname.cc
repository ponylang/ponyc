#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/genname.h>

#include "util.h"

#include <map>
#include <string>

class GenNameTest : public PassTest
{
protected:
  // Compiles a method with a parameter for each of the types, and puts the name
  // of each type in `names`. The types can come from the program, from builtin
  // and from the packages here.
  void type_names(const std::map<std::string, const char*>& types,
    std::map<std::string, std::string>& names,
    const char* (*genname)(ast_t*, strtable_t*) = genname_type)
  {
    for(const char* package : {"foo", "foo_", "u2", "u2_foo", "a_val_foo",
      "1$", "1_", "LLVM"})
      add_module(package, "class val B\nclass val C\n"
        "class val G1[X: Any val]\ntype L is (B | G1[L])\n");

    std::string src =
      "use foo = \"foo\"\nuse foo_line = \"foo_\"\nuse u2 = \"u2\"\n"
      "use u2_foo = \"u2_foo\"\n"
      "use long = \"a_val_foo\"\nuse dollar = \"1$\"\nuse line = \"1_\"\n"
      "use llvm = \"LLVM\"\n"
      "class val A\nclass val B\nclass val C\nclass val _C\n"
      "class val G1[X: Any val]\nclass val G2[X: Any val, Y: Any val]\n"
      "trait val T\n"
      "type Id[X: Any val] is X\n"
      "type Opt[X: Any val] is (X | C)\n"
      "type Both[X: Any val] is (X & Any val)\n"
      "type Twice[X: Any val] is (X | G1[X])\n"
      "type Swap[X: Any val, Y: Any val] is (X | G1[Swap[Y, X]])\n"
      "type L is (A | G1[M])\ntype M is (B | G1[L])\n"
      "class G[X: #any*]\ntype Aliased[X: #any*] is G[X!]\n"
      "type OrNone is (G[A] iso | None)\n"
      "type Turn[X: #any*, Y: #any*] is (None | X! | G[Turn[Y, X]])\n"
      "primitive P\n  fun f(";

    for(const auto& type : types)
    {
      if(src.back() != '(')
        src += ", ";

      src += type.first + ": " + type.second;
    }

    src += ") => None\n";
    DO(test_compile(src.c_str(), "expr"));

    for(const auto& type : types)
    {
      ast_t* ast = type_of(type.first.c_str());
      ASSERT_NE(ast, (void*)NULL) << type.second;
      names[type.first] = genname(ast, opt.strtab);
    }
  }

  void expect_different_names(const std::map<std::string, const char*>& types,
    const char* (*genname)(ast_t*, strtable_t*) = genname_type)
  {
    std::map<std::string, std::string> names;
    DO(type_names(types, names, genname));

    std::map<std::string, std::string> owners;

    for(const auto& name : names)
    {
      auto added = owners.insert({name.second, name.first});
      EXPECT_TRUE(added.second) << types.at(name.first) << " and "
        << types.at(added.first->second) << " are both " << name.second;
    }
  }
};

TEST_F(GenNameTest, DifferentTypesGetDifferentNames)
{
  const std::map<std::string, const char*> types = {
    {"a1", "C"}, {"a2", "_C"}, {"a3", "foo.C"}, {"a4", "foo_line.C"},
    {"a5", "u2.C"}, {"a6", "long.C"}, {"a7", "dollar.C"}, {"a8", "line.C"},
    {"a9", "llvm.C"},
    {"b1", "G2[(A | u2.B), C]"}, {"b2", "G2[u2.C, (B | C)]"},
    {"b3", "G2[(C | u2.B), C]"},
    {"c1", "G2[(foo.C | u2_foo.B), C]"}, {"c2", "G2[u2_foo.C, (foo.B | C)]"},
    {"d1", "G1[foo.C]"}, {"d2", "G1[foo_line.C]"}, {"d3", "G1[(foo.C, C)]"},
    {"d4", "G1[(foo.C | C)]"}};
  DO(expect_different_names(types));
}

TEST_F(GenNameTest, DifferentAliasesGetDifferentNames)
{
  const std::map<std::string, const char*> types = {
    {"a1", "G1[Id[G1[Id[A]]]]"}, {"a2", "G1[Id[G1[Id[B]]]]"},
    {"b1", "G1[Swap[A, B]]"}, {"b2", "G1[Swap[A, C]]"},
    {"c1", "G1[L]"}, {"c2", "G1[(A | G1[foo.L])]"},
    {"d1", "G[Turn[A, G[A] iso^]]"}, {"d2", "G[Turn[A, G[A] iso]]"}};
  DO(expect_different_names(types));
}

TEST_F(GenNameTest, DifferentWrittenTypesGetDifferentNames)
{
  const std::map<std::string, const char*> types = {
    {"a1", "L"}, {"a2", "foo.L"}, {"a3", "M"},
    {"b1", "Aliased[G[A] iso^]"}, {"b2", "Aliased[G[A] iso]"},
    {"b3", "Aliased[G[A] iso!]"},
    {"b4", "(G[A] iso^ | C)"}, {"b5", "(G[A] iso | C)"},
    {"c1", "OrNone"}, {"c2", "OrNone!"},
    {"d1", "Aliased[A] iso"}, {"d2", "Aliased[A] val"},
    {"d3", "Aliased[A] iso!"}, {"d4", "Aliased[A]"},
    {"d5", "Aliased[A] iso^"}};
  DO(expect_different_names(types, genname_written_type));
}

TEST_F(GenNameTest, AliasInAName)
{
  std::map<std::string, std::string> names;
  DO(type_names({{"nested", "G1[Id[G1[Id[A]]]]"}, {"swap", "G1[Swap[A, B]]"},
    {"package", "G1[foo.L]"}}, names));

  EXPECT_EQ("G1_G1_A_val_val", names["nested"]);
  EXPECT_EQ("G1_u2_A_val_G1_u2_B_val_G1_Swap_A_val_B_val_val_val",
    names["swap"]);
  EXPECT_EQ("G1_u2_foo$B_val_foo$G1_foo$L_val", names["package"]);
}

// A generic class can use itself with Opt[X] as the type argument. If the name
// got longer each time, each use would be a new type, and ponyc would reject a
// valid class at the depth limit.
TEST_F(GenNameTest, AliasOfAUnionAddsItsMembers)
{
  std::map<std::string, std::string> names;
  DO(type_names({{"union", "G1[(A | C)]"}, {"alias", "G1[Opt[A]]"},
    {"nested", "G1[Opt[Opt[Opt[A]]]]"}, {"isect", "G1[(T & Any val)]"},
    {"isect_alias", "G1[Both[Both[T]]]"}}, names));

  EXPECT_EQ("G1_u2_A_val_C_val", names["union"]);
  EXPECT_EQ(names["union"], names["alias"]);
  EXPECT_EQ(names["union"], names["nested"]);
  EXPECT_EQ(names["isect"], names["isect_alias"]);
}

// Each level doubles the length of the name when all the aliases unfold.
TEST_F(GenNameTest, NestedAliasesKeepANameShort)
{
  std::string a = "A";
  std::string b = "B";

  for(int i = 0; i < 14; i++)
  {
    a = "Twice[" + a + "]";
    b = "Twice[" + b + "]";
  }

  a = "G1[" + a + "]";
  b = "G1[" + b + "]";
  std::map<std::string, std::string> names;
  DO(type_names({{"a", a.c_str()}, {"b", b.c_str()}, {"c", "G1[Opt[A]]"}},
    names));

  EXPECT_LT(names["a"].size(), (size_t)100000);
  EXPECT_NE(names["a"], names["b"]);

  // The limit is for one name. The names before this one don't count.
  EXPECT_EQ("G1_u2_A_val_C_val", names["c"]);
}

TEST_F(GenNameTest, PackageInAName)
{
  std::map<std::string, std::string> names;
  DO(type_names({{"program", "C"}, {"builtin", "U8"}, {"package", "foo.C"},
    {"underscore", "foo_line.C"}, {"argument", "G1[long.C]"}}, names));

  EXPECT_EQ("C", names["program"]);
  EXPECT_EQ("U8", names["builtin"]);
  EXPECT_EQ("foo$C", names["package"]);
  EXPECT_EQ("foo$$C", names["underscore"]);
  EXPECT_EQ("G1_a$val$foo$C_val", names["argument"]);
}
