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
    std::map<std::string, std::string>& names)
  {
    for(const char* package : {"foo", "foo_", "u2", "u2_foo", "a_val_foo",
      "1$", "1_", "LLVM"})
      add_module(package, "class val B\nclass val C\n");

    std::string src =
      "use foo = \"foo\"\nuse foo_line = \"foo_\"\nuse u2 = \"u2\"\n"
      "use u2_foo = \"u2_foo\"\n"
      "use long = \"a_val_foo\"\nuse dollar = \"1$\"\nuse line = \"1_\"\n"
      "use llvm = \"LLVM\"\n"
      "class val A\nclass val B\nclass val C\nclass val _C\n"
      "class val G1[X: Any val]\nclass val G2[X: Any val, Y: Any val]\n"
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
      names[type.first] = genname_type(ast, opt.strtab);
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
  std::map<std::string, std::string> names;
  DO(type_names(types, names));

  std::map<std::string, std::string> owners;

  for(const auto& name : names)
  {
    auto added = owners.insert({name.second, name.first});
    EXPECT_TRUE(added.second) << types.at(name.first) << " and "
      << types.at(added.first->second) << " are both " << name.second;
  }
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
