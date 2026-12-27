#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/codegen.h>

#include <llvm-c/Core.h>
#include <llvm-c/DebugInfo.h>

#include <string.h>

#include <string>
#include <utility>
#include <vector>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

// Debug info names the file and line where code is written, which can differ
// from the file of the type or function that contains the code.
class CodegenDebugInfoTest : public PassTest
{
protected:
  virtual void SetUp()
  {
    PassTest::SetUp();
    opt.release = false;
  }

  // The definition subprogram of the function named `name`.
  LLVMMetadataRef subprogram(const char* name)
  {
    LLVMValueRef fun = LLVMGetNamedFunction(compile->module, name);

    if(fun == NULL)
      return NULL;

    return LLVMGetSubprogram(fun);
  }

  // The file name a scope names.
  std::string file_of(LLVMMetadataRef scope)
  {
    unsigned len = 0;
    const char* name = LLVMDIFileGetFilename(LLVMDIScopeGetFile(scope), &len);
    return std::string(name, len);
  }

  // For each instruction in fun and each debug record attached to it, such as
  // a local variable's declaration, the file and line of its debug location.
  std::vector<std::pair<std::string, unsigned>> body_locations(
    LLVMValueRef fun)
  {
    std::vector<std::pair<std::string, unsigned>> locations;

    for(LLVMBasicBlockRef b = LLVMGetFirstBasicBlock(fun); b != NULL;
      b = LLVMGetNextBasicBlock(b))
    {
      for(LLVMValueRef i = LLVMGetFirstInstruction(b); i != NULL;
        i = LLVMGetNextInstruction(i))
      {
        LLVMMetadataRef loc = LLVMInstructionGetDebugLoc(i);
        if(loc != NULL)
          locations.push_back(std::make_pair(
            file_of(LLVMDILocationGetScope(loc)), LLVMDILocationGetLine(loc)));

        for(LLVMDbgRecordRef r = LLVMGetFirstDbgRecord(i); r != NULL;
          r = LLVMGetNextDbgRecord(r))
        {
          LLVMMetadataRef rloc = LLVMDbgRecordGetDebugLoc(r);
          if(rloc != NULL)
            locations.push_back(std::make_pair(
              file_of(LLVMDILocationGetScope(rloc)),
              LLVMDILocationGetLine(rloc)));
        }
      }
    }

    return locations;
  }

  // The file name of the local variable named name, declared at line, as the
  // printed module shows it. The C API can't reach a variable's file.
  std::string local_variable_file(LLVMModuleRef module, const char* name,
    unsigned line)
  {
    char* text = LLVMPrintModuleToString(module);
    std::string ir(text);
    LLVMDisposeMessage(text);

    std::string var = std::string("!DILocalVariable(name: \"") + name + "\"";
    std::string at_line = ", line: " + std::to_string(line) + ",";
    size_t pos = 0;

    while((pos = ir.find(var, pos)) != std::string::npos)
    {
      size_t end = ir.find('\n', pos);
      std::string entry = ir.substr(pos, end - pos);
      pos = end;

      size_t f = entry.find("file: !");
      if((entry.find(at_line) == std::string::npos) || (f == std::string::npos))
        continue;

      std::string id = entry.substr(f + 6, entry.find_first_of(",)", f) -
        (f + 6));
      size_t def = ir.find("\n" + id + " = !DIFile(filename: \"");
      if(def == std::string::npos)
        return "";

      size_t start = ir.find('"', def) + 1;
      return ir.substr(start, ir.find('"', start) - start);
    }

    return "";
  }

  // The lines of the debug locations of the instructions in a function.
  std::vector<unsigned> body_lines(const char* name)
  {
    std::vector<unsigned> lines;
    LLVMValueRef fun = LLVMGetNamedFunction(compile->module, name);

    for(LLVMBasicBlockRef b = LLVMGetFirstBasicBlock(fun); b != NULL;
      b = LLVMGetNextBasicBlock(b))
    {
      for(LLVMValueRef i = LLVMGetFirstInstruction(b); i != NULL;
        i = LLVMGetNextInstruction(i))
      {
        unsigned line = LLVMGetDebugLocLine(i);
        if(line != 0)
          lines.push_back(line);
      }
    }

    return lines;
  }
};

static bool ends_with(const std::string& s, const char* suffix)
{
  size_t len = strlen(suffix);
  return (s.size() >= len) && (s.compare(s.size() - len, len, suffix) == 0);
}

#define FIXTURE(name) PONY_TEST_FIXTURES_DIR "/debug-info/" name

TEST_F(CodegenDebugInfoTest, InheritedBodyNamesTheBodysFileAndLine)
{
  // Sig, in sig.pony, declares get without a body. Donor, in donor.pony,
  // provides Sig and gives get a body, declared at line 10 with its statements
  // at lines 11 and 12.
  add_module_path("sig", FIXTURE("sig"));
  add_module_path("donor", FIXTURE("donor"));

  const char* src =
    "use d = \"donor\"\n"
    "class C is d.Donor\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.get()";

  TEST_COMPILE(src);

  LLVMMetadataRef sp = subprogram("C$box_get_W");
  ASSERT_TRUE(sp != NULL);
  ASSERT_TRUE(ends_with(file_of(sp), "donor.pony")) << file_of(sp);
  ASSERT_EQ(10u, LLVMDISubprogramGetLine(sp));

  std::vector<unsigned> lines = body_lines("C$box_get_W");
  ASSERT_FALSE(lines.empty());

  for(unsigned line : lines)
  {
    ASSERT_GE(line, 11u);
    ASSERT_LE(line, 12u);
  }
}

TEST_F(CodegenDebugInfoTest, InheritedMethodNamesItsTraitsFileAndLine)
{
  // Both, in both.pony, gives get's signature at line 9 and its body at lines
  // 10 and 11.
  add_module_path("both", FIXTURE("both"));

  const char* src =
    "use o = \"both\"\n"
    "class C is o.Both\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.get()";

  TEST_COMPILE(src);

  LLVMMetadataRef sp = subprogram("C$box_get_W");
  ASSERT_TRUE(sp != NULL);
  ASSERT_TRUE(ends_with(file_of(sp), "both.pony")) << file_of(sp);
  ASSERT_EQ(9u, LLVMDISubprogramGetLine(sp));

  std::vector<unsigned> lines = body_lines("C$box_get_W");
  ASSERT_FALSE(lines.empty());

  for(unsigned line : lines)
  {
    ASSERT_GE(line, 10u);
    ASSERT_LE(line, 11u);
  }
}

TEST_F(CodegenDebugInfoTest, InheritedSpecializationNamesItsFileAndLine)
{
  // Grouped, in grouped.pony, gives g a general body and, at line 12, a body
  // for U8 at lines 13 and 14. C's g for U8 names that file and line.
  add_module_path("grouped", FIXTURE("grouped"));

  const char* src =
    "use o = \"grouped\"\n"
    "class C is o.Grouped\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.g[U8](1)";

  TEST_COMPILE(src);

  // Each g C has is for U8; their names are generated from the type argument
  // and the receiver capability, so find them as the C functions with "_g_"
  // in their names.
  size_t found = 0;

  for(LLVMValueRef f = LLVMGetFirstFunction(compile->module); f != NULL;
    f = LLVMGetNextFunction(f))
  {
    // The length comes back through `len`, so read the name first: the
    // order in which constructor arguments are evaluated is unspecified.
    size_t len = 0;
    const char* raw = LLVMGetValueName2(f, &len);
    std::string name(raw, len);

    if((name.compare(0, 2, "C$") != 0) ||
      (name.find("_g_") == std::string::npos) ||
      (LLVMGetSubprogram(f) == NULL))
      continue;

    found++;
    LLVMMetadataRef sp = LLVMGetSubprogram(f);
    ASSERT_TRUE(ends_with(file_of(sp), "grouped.pony")) << name;
    ASSERT_EQ(12u, LLVMDISubprogramGetLine(sp)) << name;

    std::vector<unsigned> lines = body_lines(name.c_str());
    ASSERT_FALSE(lines.empty()) << name;

    for(unsigned line : lines)
    {
      ASSERT_GE(line, 13u) << name;
      ASSERT_LE(line, 14u) << name;
    }
  }

  ASSERT_GT(found, 0u);
}

TEST_F(CodegenDebugInfoTest, LiteralMethodNamesTheLiteralsFile)
{
  // The object literal in getter.pony declares get at line 20; its class's
  // own method names that file and line.
  add_module_path("getter", FIXTURE("getter"));

  const char* src =
    "use l = \"getter\"\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    l.Make().get()";

  TEST_COMPILE(src);

  // The literal's class has no fields, so its get is a `val` method; its name
  // is generated, so find it as the one `$val_get_W` function that isn't
  // Getter's.
  LLVMMetadataRef sp = NULL;

  for(size_t i = 0; i < compile->per_module_count; i++)
  {
    LLVMModuleRef module = compile->per_module_states[i].module;

    for(LLVMValueRef f = LLVMGetFirstFunction(module); f != NULL;
      f = LLVMGetNextFunction(f))
    {
      // The length comes back through `len`, so read the name first: the
      // order in which constructor arguments are evaluated is unspecified.
      size_t len = 0;
      const char* raw = LLVMGetValueName2(f, &len);
      std::string name(raw, len);

      if(ends_with(name, "$val_get_W") &&
        (name.find("Getter") == std::string::npos) &&
        (LLVMGetSubprogram(f) != NULL))
      {
        ASSERT_TRUE(sp == NULL) << "more than one get: " << name;
        sp = LLVMGetSubprogram(f);
      }
    }
  }

  ASSERT_TRUE(sp != NULL);
  ASSERT_TRUE(ends_with(file_of(sp), "getter.pony")) << file_of(sp);
  ASSERT_EQ(20u, LLVMDISubprogramGetLine(sp));
}

TEST_F(CodegenDebugInfoTest, DefaultArgumentNamesItsFile)
{
  // P's defaults are at lines 22 and 23 of p.pony; the one at line 23
  // declares a local y. Main.create, in a file of seven lines, runs them when
  // it calls f and g with no arguments, and when it calls h, a partial
  // application of f, with no arguments.
  add_module_path("p", FIXTURE("p"));

  const char* src =
    "use d = \"p\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    d.P.f()\n"
    "    d.P.g()\n"
    "    let h = d.P~f()\n"
    "    h()";

  TEST_COMPILE(src);

  // The calling function is the one whose own debug info names a file other
  // than p.pony but which runs code from p.pony. With per-package modules it
  // can be in any of them.
  std::vector<LLVMModuleRef> modules;
  modules.push_back(compile->module);
  for(size_t i = 0; i < compile->per_module_count; i++)
    if(compile->per_module_states[i].module != compile->module)
      modules.push_back(compile->per_module_states[i].module);

  LLVMValueRef fun = NULL;
  size_t matches = 0;
  std::string seen;
  for(LLVMModuleRef module : modules)
  {
    for(LLVMValueRef f = LLVMGetFirstFunction(module); f != NULL;
      f = LLVMGetNextFunction(f))
    {
      size_t len = 0;
      const char* raw = LLVMGetValueName2(f, &len);
      std::string name(raw, len);
      if(name.find("Main") != std::string::npos)
        seen += name + " ";

      LLVMMetadataRef sp = LLVMGetSubprogram(f);
      if((LLVMGetFirstBasicBlock(f) == NULL) || (sp == NULL) ||
        ends_with(file_of(sp), "/p.pony"))
        continue;

      for(auto& loc : body_locations(f))
      {
        if(ends_with(loc.first, "/p.pony"))
        {
          fun = f;
          matches++;
          break;
        }
      }
    }
  }
  ASSERT_EQ(1u, matches) << "functions named Main: " << seen;

  std::vector<std::pair<std::string, unsigned>> locations =
    body_locations(fun);

  size_t at_22 = 0;
  size_t at_23 = 0;
  for(auto& loc : locations)
  {
    if(ends_with(loc.first, "/p.pony"))
    {
      if(loc.second == 22)
        at_22++;
      else if(loc.second == 23)
        at_23++;
      else
        FAIL() << loc.first << ":" << loc.second;
    } else {
      ASSERT_LE(loc.second, 7u) << loc.first << ":" << loc.second;
    }
  }

  ASSERT_GT(at_22, 0u);
  ASSERT_GT(at_23, 0u);

  // The local y, declared in the default at line 23, names p.pony.
  LLVMModuleRef module = LLVMGetGlobalParent(fun);
  ASSERT_TRUE(ends_with(local_variable_file(module, "y", 23), "/p.pony"))
    << local_variable_file(module, "y", 23);
}

TEST_F(CodegenDebugInfoTest, InheritedDefaultArgumentNamesItsFile)
{
  // C takes h from the trait of defaulted.pony, with the default at line 10.
  // The call runs a method that the compiler makes from that default.
  add_module_path("defaulted", FIXTURE("defaulted"));

  const char* src =
    "use d = \"defaulted\"\n"
    "class C is d.Defaulted\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: d.Defaulted = C\n"
    "    t.h()";

  TEST_COMPILE(src);

  std::vector<LLVMModuleRef> modules;
  modules.push_back(compile->module);
  for(size_t i = 0; i < compile->per_module_count; i++)
    if(compile->per_module_states[i].module != compile->module)
      modules.push_back(compile->per_module_states[i].module);

  size_t found = 0;
  for(LLVMModuleRef module : modules)
  {
    for(LLVMValueRef f = LLVMGetFirstFunction(module); f != NULL;
      f = LLVMGetNextFunction(f))
    {
      size_t len = 0;
      const char* raw = LLVMGetValueName2(f, &len);
      std::string name(raw, len);
      LLVMMetadataRef sp = LLVMGetSubprogram(f);
      if((LLVMGetFirstBasicBlock(f) == NULL) || (sp == NULL) ||
        (name.find("h$$d0") == std::string::npos))
        continue;

      found++;
      ASSERT_TRUE(ends_with(file_of(sp), "/defaulted.pony")) << file_of(sp);
      ASSERT_EQ(10u, LLVMDISubprogramGetLine(sp));

      for(auto& loc : body_locations(f))
      {
        ASSERT_TRUE(ends_with(loc.first, "/defaulted.pony")) << loc.first;
        ASSERT_EQ(10u, loc.second);
      }
    }
  }
  ASSERT_GT(found, 0u);
}

// LLVM discards a module's debug info when the module doesn't give its
// version.
TEST_F(CodegenDebugInfoTest, EachModuleGivesTheDebugInfoVersion)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);

  ASSERT_EQ(LLVMGetModuleDebugMetadataVersion(compile->module),
    LLVMDebugMetadataVersion());

  for(size_t i = 0; i < compile->per_module_count; i++)
  {
    ASSERT_EQ(
      LLVMGetModuleDebugMetadataVersion(compile->per_module_states[i].module),
      LLVMDebugMetadataVersion()) << "module " << i;
  }
}

TEST_F(CodegenDebugInfoTest, BoundArgumentHasTheNameOfItsParameter)
{
  // The field that holds the argument has a generated name in the compiler.
  const char* src =
    "primitive P\n"
    "  fun f(first: U64, second: U64): U64 => first\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P~f(1)(2)";

  TEST_COMPILE(src);

  char* ir = LLVMPrintModuleToString(compile->module);
  bool found = strstr(ir, "DW_TAG_member, name: \"first\"") != NULL;
  LLVMDisposeMessage(ir);
  ASSERT_TRUE(found);
}
