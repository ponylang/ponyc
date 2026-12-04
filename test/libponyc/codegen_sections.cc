#include <gtest/gtest.h>
#include <platform.h>
#include <codegen/genopt.h>
#include "util.h"
#include <llvm-c/Core.h>
#include "llvm_config_begin.h"
#include <llvm/IR/Constants.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/Module.h>
#include "llvm_config_end.h"

#include <string>

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

// The compiler puts its type descriptors in one section and the other objects
// it emits as constants in another, for each object format. The runtime reads
// where both start and end: it doesn't trace objects in the constant section,
// and it takes a pool block for an actor only if the block's first word points
// into the descriptor section.

namespace
{
const char* section_for(const char* triple)
{
  std::string copy = triple;
  return target_constant_section(&copy[0]);
}
}

TEST(TargetSections, OneConstantSectionPerObjectFormat)
{
  EXPECT_STREQ(".data.rel.ro.pony-const",
    section_for("x86_64-unknown-linux-gnu"));
  EXPECT_STREQ(".data.rel.ro.pony-const",
    section_for("aarch64-unknown-freebsd"));
  EXPECT_STREQ("__DATA_CONST,__pony_const", section_for("arm64-apple-macosx"));
  EXPECT_STREQ(".ponyc$m", section_for("x86_64-pc-windows-msvc"));
  EXPECT_EQ(nullptr, section_for("wasm32-unknown-unknown"));
}

namespace
{
const char* descriptor_section_for(const char* triple)
{
  std::string copy = triple;
  return target_descriptor_section(&copy[0]);
}
}

TEST(TargetSections, OneDescriptorSectionPerObjectFormat)
{
  EXPECT_STREQ(".data.rel.ro.pony-desc",
    descriptor_section_for("x86_64-unknown-linux-gnu"));
  EXPECT_STREQ(".data.rel.ro.pony-desc",
    descriptor_section_for("aarch64-unknown-freebsd"));
  EXPECT_STREQ("__DATA_CONST,__pony_desc",
    descriptor_section_for("arm64-apple-macosx"));
  EXPECT_STREQ(".ponyc$d", descriptor_section_for("x86_64-pc-windows-msvc"));
  EXPECT_EQ(nullptr, descriptor_section_for("wasm32-unknown-unknown"));
}

class CodegenConstantSectionTest : public PassTest
{};

// Descriptors carry the descriptor section, and primitive instances, string
// literals and constant array literals the constant section; the byte arrays
// behind literals and the descriptors' tables carry neither, since the GC never
// visits them as objects.
TEST_F(CodegenConstantSectionTest, ConstantObjectsAreInTheSection)
{
  const char* src =
    "primitive P\n"
    "actor Main\n"
    "  let _s: String = \"literal\"\n"
    "  let _a: Array[U8] val = recover val [as U8: 1; 2; 3] end\n"
    "  let _p: P = P\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  const char* expected = target_constant_section(compile->opt->triple);
  ASSERT_NE(nullptr, expected);
  const char* expected_desc = target_descriptor_section(compile->opt->triple);
  ASSERT_NE(nullptr, expected_desc);

  auto module = llvm::unwrap(compile->module);
  size_t descriptors = 0;
  size_t objects = 0;

  for(auto& global : module->globals())
  {
    if(global.isDeclaration())
      continue;

    std::string section = global.getSection().str();
    llvm::StringRef name = global.getName();

    if(name.ends_with("_Desc"))
    {
      SCOPED_TRACE(name.str());
      EXPECT_EQ(expected_desc, section);
      descriptors++;
      continue;
    }

    // An object starts with a pointer to its descriptor.
    auto init = llvm::dyn_cast<llvm::ConstantStruct>(global.getInitializer());

    if((init != nullptr) && (init->getNumOperands() > 0))
    {
      auto first = llvm::dyn_cast<llvm::GlobalVariable>(init->getOperand(0));

      if((first != nullptr) && first->getName().ends_with("_Desc"))
      {
        SCOPED_TRACE(name.str());
        EXPECT_EQ(expected, section);
        // ThinLTO won't import a function that refers to a local global with
        // a section.
        EXPECT_FALSE(global.hasLocalLinkage());
        objects++;
        continue;
      }
    }

    // Anything else, such as a literal's bytes, is outside both sections.
    SCOPED_TRACE(name.str());
    EXPECT_NE(expected, section);
    EXPECT_NE(expected_desc, section);
  }

  EXPECT_GT(descriptors, 0u);
  // The string literal, the array literal and P's instance at least.
  EXPECT_GE(objects, 3u);
}
