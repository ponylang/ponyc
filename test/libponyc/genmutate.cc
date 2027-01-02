#include <gtest/gtest.h>
#include <cerrno>
#include <platform.h>

#include <codegen/codegen.h>
#include <codegen/genopt.h>
#include <codegen/genmutate.h>
#include <../libponyrt/mem/pool.h>

#include "util.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <fstream>
#include <sstream>
#include <set>
#include <vector>

#include "llvm_config_begin.h"

#include <llvm/IR/Constants.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>

#include "llvm_config_end.h"

#ifdef PLATFORM_IS_WINDOWS
#include <direct.h>
#include <windows.h>
#else
#include <unistd.h>
#endif


static std::string make_temp_dir()
{
#ifdef PLATFORM_IS_WINDOWS
  char tmp_path[MAX_PATH];
  GetTempPathA(MAX_PATH, tmp_path);
  char dir_path[MAX_PATH];
  GetTempFileNameA(tmp_path, "gmt", 0, dir_path);
  // GetTempFileName creates a file; remove it so we can make a directory
  DeleteFileA(dir_path);
  _mkdir(dir_path);
  return std::string(dir_path);
#else
  char tmpdir[] = "/tmp/genmutate_test_XXXXXX";
  EXPECT_NE(mkdtemp(tmpdir), (char*)NULL);
  return std::string(tmpdir);
#endif
}


static void remove_temp_dir(const std::string& dir)
{
#ifdef PLATFORM_IS_WINDOWS
  _rmdir(dir.c_str());
#else
  rmdir(dir.c_str());
#endif
}


static std::string make_path(const std::string& dir, const std::string& file)
{
#ifdef PLATFORM_IS_WINDOWS
  return dir + "\\" + file;
#else
  return dir + "/" + file;
#endif
}


class GenMutateTest : public testing::Test
{
protected:
  mutate_state_t state;

  void SetUp() override
  {
    memset(&state, 0, sizeof(state));
  }

  void TearDown() override
  {
    mutate_cleanup(&state);
  }
};


TEST_F(GenMutateTest, InitSetsFields)
{
  mutate_init(&state);

  EXPECT_NE(state.mutants, nullptr);
  EXPECT_EQ(state.mutant_count, 0u);
  EXPECT_EQ(state.mutant_alloc, 64u);
  EXPECT_EQ(state.next_id, 1);
}


TEST_F(GenMutateTest, CleanupOnZeroInitIsNoop)
{
  // state is memset to zero, cleanup should not crash
  mutate_cleanup(&state);
  EXPECT_EQ(state.mutants, nullptr);
  EXPECT_EQ(state.mutant_count, 0u);
}


TEST_F(GenMutateTest, NextIdIncrementsFromOne)
{
  mutate_init(&state);

  EXPECT_EQ(mutate_next_id(&state), 1);
  EXPECT_EQ(mutate_next_id(&state), 2);
  EXPECT_EQ(mutate_next_id(&state), 3);
}


TEST_F(GenMutateTest, RecordStoresFields)
{
  mutate_init(&state);

  mutate_record(&state, 1, "test.pony", 10, 5, 6,
    "arithmetic", "+", "-", 0);

  EXPECT_EQ(state.mutant_count, 1u);
  EXPECT_EQ(state.mutants[0].id, 1);
  EXPECT_EQ(state.mutants[0].coverage_counter, 0);
  EXPECT_STREQ(state.mutants[0].file, "test.pony");
  EXPECT_EQ(state.mutants[0].line, 10u);
  EXPECT_EQ(state.mutants[0].column, 5u);
  EXPECT_EQ(state.mutants[0].end_column, 6u);
  EXPECT_STREQ(state.mutants[0].category, "arithmetic");
  EXPECT_STREQ(state.mutants[0].original, "+");
  EXPECT_STREQ(state.mutants[0].replacement, "-");
  EXPECT_EQ(state.mutants[0].type_name, nullptr);
}


TEST_F(GenMutateTest, RecordGrowsPastInitialAlloc)
{
  mutate_init(&state);

  for(int32_t i = 1; i <= 65; i++)
    mutate_record(&state, i, "test.pony", (size_t)i, 1, 2,
      "cat", "a", "b", i - 1);

  EXPECT_EQ(state.mutant_count, 65u);
  EXPECT_GE(state.mutant_alloc, 65u);

  // Verify first and last entries survived the reallocation
  EXPECT_EQ(state.mutants[0].id, 1);
  EXPECT_EQ(state.mutants[0].line, 1u);
  EXPECT_EQ(state.mutants[64].id, 65);
  EXPECT_EQ(state.mutants[64].line, 65u);
}


TEST_F(GenMutateTest, WriteInfoEmptyMutants)
{
  mutate_init(&state);

  std::string tmpdir = make_temp_dir();
  ASSERT_FALSE(tmpdir.empty());

  EXPECT_EQ(0, mutate_write_info(&state, tmpdir.c_str(), "testbin"));

  std::string path = make_path(tmpdir, "testbin.mutants.json");
  std::ifstream f(path);
  ASSERT_TRUE(f.is_open());

  std::stringstream buf;
  buf << f.rdbuf();
  std::string json = buf.str();

  EXPECT_NE(json.find("\"version\": 1"), std::string::npos);
  EXPECT_NE(json.find("\"binary\": \"testbin\""), std::string::npos);
  EXPECT_NE(json.find("\"total_mutants\": 0"), std::string::npos);
  EXPECT_NE(json.find("\"total_coverage_counters\": 0"), std::string::npos);
  EXPECT_NE(json.find("\"mutants\": []"), std::string::npos);

  remove(path.c_str());
  remove_temp_dir(tmpdir);
}


// A failed open must come back as its errno value, so the caller can say why.
TEST_F(GenMutateTest, WriteInfoReportsWhyTheOpenFailed)
{
  mutate_init(&state);

  std::string tmpdir = make_temp_dir();
  ASSERT_FALSE(tmpdir.empty());

  std::string missing = make_path(tmpdir, "missing");
  std::string path = make_path(missing, "testbin.mutants.json");

  EXPECT_EQ(ENOENT, mutate_write_info_to(&state, path.c_str(), "testbin"));

  remove_temp_dir(tmpdir);
}


TEST_F(GenMutateTest, SubtreeHasDefinition)
{
  strtable_t* strtab = stringtab_new();

  EXPECT_FALSE(mutate_subtree_has_definition(NULL, strtab));

  ast_t* clean = ast_blank(TK_SEQ);
  ast_append(clean, ast_blank(TK_TRUE));
  EXPECT_FALSE(mutate_subtree_has_definition(clean, strtab));
  ast_free(clean);

  ast_t* assign = ast_blank(TK_ASSIGN);
  EXPECT_TRUE(mutate_subtree_has_definition(assign, strtab));
  ast_free(assign);

  ast_t* bare_let = ast_blank(TK_LET);
  EXPECT_TRUE(mutate_subtree_has_definition(bare_let, strtab));
  ast_free(bare_let);

  ast_t* bare_var = ast_blank(TK_VAR);
  EXPECT_TRUE(mutate_subtree_has_definition(bare_var, strtab));
  ast_free(bare_var);

  ast_t* nested = ast_blank(TK_SEQ);
  ast_t* inner = ast_blank(TK_SEQ);
  ast_append(inner, ast_blank(TK_VAR));
  ast_append(nested, inner);
  EXPECT_TRUE(mutate_subtree_has_definition(nested, strtab));
  ast_free(nested);

  ast_t* copied = ast_blank(TK_SEQ);
  ast_append(copied, ast_blank(TK_ASSIGN));
  ast_add_internal_annotation(copied, "ponyint_copied_default", strtab);
  EXPECT_FALSE(mutate_subtree_has_definition(copied, strtab));
  ast_free(copied);

  stringtab_free(strtab);
}


TEST_F(GenMutateTest, WriteInfoEscapesSpecialChars)
{
  mutate_init(&state);

  mutate_record(&state, 1,
    "path\\with\"special\nchars", 1, 1, 2,
    "cat\twith\ttabs", "a\rb", "c\\d", 0);

  std::string tmpdir = make_temp_dir();
  ASSERT_FALSE(tmpdir.empty());

  EXPECT_EQ(0, mutate_write_info(&state, tmpdir.c_str(), "test"));

  std::string path = make_path(tmpdir, "test.mutants.json");
  std::ifstream f(path);
  ASSERT_TRUE(f.is_open());

  std::stringstream buf;
  buf << f.rdbuf();
  std::string json = buf.str();

  // Backslash escaped
  EXPECT_NE(json.find("path\\\\with"), std::string::npos);
  // Quote escaped
  EXPECT_NE(json.find("\\\"special"), std::string::npos);
  // Newline escaped
  EXPECT_NE(json.find("\\n"), std::string::npos);
  // Tab escaped
  EXPECT_NE(json.find("\\t"), std::string::npos);
  // Carriage return escaped
  EXPECT_NE(json.find("\\r"), std::string::npos);

  remove(path.c_str());
  remove_temp_dir(tmpdir);
}


TEST_F(GenMutateTest, WriteInfoWithMutantRecords)
{
  mutate_init(&state);

  mutate_record(&state, 1, "foo.pony", 10, 3, 4,
    "arithmetic", "+", "-", 0);
  mutate_record(&state, 2, "bar.pony", 20, 7, 11,
    "conditional", "true", "false", 1);

  std::string tmpdir = make_temp_dir();
  ASSERT_FALSE(tmpdir.empty());

  EXPECT_EQ(0, mutate_write_info(&state, tmpdir.c_str(), "mybin"));

  std::string path = make_path(tmpdir, "mybin.mutants.json");
  std::ifstream f(path);
  ASSERT_TRUE(f.is_open());

  std::stringstream buf;
  buf << f.rdbuf();
  std::string json = buf.str();

  EXPECT_NE(json.find("\"total_mutants\": 2"), std::string::npos);
  EXPECT_NE(json.find("\"total_coverage_counters\": 0"), std::string::npos);
  EXPECT_NE(json.find("\"id\": 1"), std::string::npos);
  EXPECT_NE(json.find("\"id\": 2"), std::string::npos);
  EXPECT_NE(json.find("\"file\": \"foo.pony\""), std::string::npos);
  EXPECT_NE(json.find("\"category\": \"arithmetic\""), std::string::npos);
  EXPECT_NE(json.find("\"end_column\": 4"), std::string::npos);
  EXPECT_NE(json.find("\"end_column\": 11"), std::string::npos);
  EXPECT_NE(json.find("\"coverage_counter\": 0"), std::string::npos);
  EXPECT_NE(json.find("\"coverage_counter\": 1"), std::string::npos);
  EXPECT_NE(json.find("\"type\": null"), std::string::npos);

  remove(path.c_str());
  remove_temp_dir(tmpdir);
}


TEST_F(GenMutateTest, WriteInfoHandlesLongStrings)
{
  mutate_init(&state);

  std::string long_str(1500, 'x');
  mutate_record(&state, 1, long_str.c_str(), 1, 1, 2,
    "cat", "a", "b", 0);

  std::string tmpdir = make_temp_dir();
  ASSERT_FALSE(tmpdir.empty());

  EXPECT_EQ(0, mutate_write_info(&state, tmpdir.c_str(), "test"));

  std::string path = make_path(tmpdir, "test.mutants.json");
  std::ifstream f(path);
  ASSERT_TRUE(f.is_open());

  std::stringstream buf;
  buf << f.rdbuf();
  std::string json = buf.str();

  // The full 1500-char string must appear untruncated
  EXPECT_NE(json.find(long_str), std::string::npos);

  remove(path.c_str());
  remove_temp_dir(tmpdir);
}


TEST_F(GenMutateTest, FindOrRecordAllocatesNewId)
{
  mutate_init(&state);

  int32_t out_cov;
  int32_t id = mutate_find_or_record(&state, nullptr, false,
    "test.pony", 10, 5, 6, "aor", "+", "-", &out_cov);

  EXPECT_EQ(id, 1);
  EXPECT_EQ(out_cov, 0);
  EXPECT_EQ(state.mutant_count, 1u);
  EXPECT_EQ(state.mutants[0].coverage_counter, 0);
}


TEST_F(GenMutateTest, FindOrRecordReturnsExistingCoverage)
{
  mutate_init(&state);

  state.next_coverage_id = 42;
  int32_t out_cov1;
  mutate_find_or_record(&state, nullptr, false,
    "test.pony", 10, 5, 6, "aor", "+", "-", &out_cov1);
  EXPECT_EQ(out_cov1, 42);

  int32_t out_cov2;
  int32_t id2 = mutate_find_or_record(&state, nullptr, false,
    "test.pony", 10, 5, 6, "aor", "+", "-", &out_cov2);
  EXPECT_EQ(id2, 1);
  EXPECT_EQ(out_cov2, 42);
  EXPECT_EQ(state.mutant_count, 1u);
}


class GenMutateCodegenTest : public PassTest
{
protected:
  bool has_mutant(const char* category, const char* original,
    const char* replacement)
  {
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      if(strcmp(r->category, category) == 0 &&
        strcmp(r->original, original) == 0 &&
        strcmp(r->replacement, replacement) == 0)
        return true;
    }
    return false;
  }

  bool has_mutant_at(size_t line, size_t col, const char* category,
    const char* original, const char* replacement)
  {
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      if(r->line == line && r->column == col &&
        strcmp(r->category, category) == 0 &&
        strcmp(r->original, original) == 0 &&
        strcmp(r->replacement, replacement) == 0)
        return true;
    }
    return false;
  }

  bool has_mutant_at_line(const char* file, size_t line,
    const char* category, const char* original, const char* replacement)
  {
    size_t file_len = strlen(file);
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      size_t rlen = strlen(r->file);
      bool file_ok = (file_len == 0)
        ? (rlen == 0)
        : ((rlen >= file_len)
           && (strcmp(r->file + rlen - file_len, file) == 0));
      if(file_ok && r->line == line &&
        strcmp(r->category, category) == 0 &&
        strcmp(r->original, original) == 0 &&
        strcmp(r->replacement, replacement) == 0)
        return true;
    }
    return false;
  }

  size_t count_category_at(size_t line, const char* category)
  {
    size_t count = 0;
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      if(r->line == line && strcmp(r->category, category) == 0)
        count++;
    }
    return count;
  }

  size_t count_category_at_file(const char* file, size_t line,
    const char* category)
  {
    size_t count = 0;
    size_t flen = strlen(file);
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      if(r->line != line || strcmp(r->category, category) != 0)
        continue;
      if(flen == 0)
      {
        if(strlen(r->file) == 0)
          count++;
      }
      else
      {
        size_t rlen = strlen(r->file);
        if(rlen >= flen
          && strcmp(r->file + rlen - flen, file) == 0)
          count++;
      }
    }
    return count;
  }

  size_t count_category_at_col(size_t line, size_t col,
    const char* category)
  {
    size_t count = 0;
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      if(r->line == line && r->column == col
        && strcmp(r->category, category) == 0)
        count++;
    }
    return count;
  }

  int32_t coverage_counter_at(size_t line, size_t col,
    const char* category)
  {
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      if(r->line == line && r->column == col
        && strcmp(r->category, category) == 0)
        return r->coverage_counter;
    }
    return -1;
  }

  struct mutant_key
  {
    std::string file;
    size_t line;
    size_t column;
    std::string category;
    std::string original;
    std::string replacement;

    bool operator<(const mutant_key& o) const
    {
      if(file != o.file) return file < o.file;
      if(line != o.line) return line < o.line;
      if(column != o.column) return column < o.column;
      if(category != o.category) return category < o.category;
      if(original != o.original) return original < o.original;
      return replacement < o.replacement;
    }

    bool operator==(const mutant_key& o) const
    {
      return file == o.file && line == o.line && column == o.column &&
        category == o.category && original == o.original &&
        replacement == o.replacement;
    }
  };

  std::set<mutant_key> collect_category(const char* category)
  {
    std::set<mutant_key> result;
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      if(strcmp(r->category, category) == 0)
      {
        result.insert({r->file, r->line, r->column,
          r->category, r->original, r->replacement});
      }
    }
    return result;
  }

  std::set<mutant_key> collect_all()
  {
    std::set<mutant_key> result;
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      result.insert({r->file, r->line, r->column,
        r->category, r->original, r->replacement});
    }
    return result;
  }

  std::vector<mutant_record_t*> site_records(size_t line,
    const char* category)
  {
    std::vector<mutant_record_t*> records;
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      mutant_record_t* r = &compile->mutate.mutants[i];
      if((strlen(r->file) == 0) && (r->line == line) &&
        (strcmp(r->category, category) == 0))
        records.push_back(r);
    }
    return records;
  }

  bool is_mutant_switch(llvm::SwitchInst* sw)
  {
    auto* load = llvm::dyn_cast<llvm::LoadInst>(sw->getCondition());
    return load && load->getPointerOperand()->stripPointerCasts()->getName()
      == "pony_mutant_selector";
  }

  std::set<std::string> selecting_functions(int32_t id)
  {
    std::set<std::string> functions;
    for(auto& fn : *llvm::unwrap(compile->module))
      for(auto& bb : fn)
        for(auto& inst : bb)
          if(auto* sw = llvm::dyn_cast<llvm::SwitchInst>(&inst))
            if(is_mutant_switch(sw))
              for(auto item : sw->cases())
                if(item.getCaseValue()->getSExtValue() == id)
                  functions.insert(fn.getName().str());
    return functions;
  }

  std::set<std::string> selecting_methods(int32_t id)
  {
    auto functions = selecting_functions(id);
    auto methods = functions;
    for(auto& f : *llvm::unwrap(compile->module))
    {
      auto original = f.getFnAttribute(PONY_ATTR_GC_ORIGINAL);
      if(!original.isValid())
        continue;
      auto method = original.getValueAsString().str();
      auto collecting = f.getName().str();
      EXPECT_EQ(functions.count(method), functions.count(collecting)) << method;
      methods.erase(collecting);
    }
    return methods;
  }

  std::set<std::string> covering_functions(int32_t counter)
  {
    std::set<std::string> functions;
    for(auto& fn : *llvm::unwrap(compile->module))
      for(auto& bb : fn)
        for(auto& inst : bb)
          if(auto* rmw = llvm::dyn_cast<llvm::AtomicRMWInst>(&inst))
            if(auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(
              rmw->getPointerOperand()))
              if(auto* index = llvm::dyn_cast<llvm::ConstantInt>(
                gep->getOperand(1)))
                if(index->getSExtValue() == counter)
                  functions.insert(fn.getName().str());
    return functions;
  }

  void check_site_wiring(mutant_record_t* r)
  {
    auto functions = selecting_functions(r->id);
    EXPECT_FALSE(functions.empty());
    EXPECT_EQ(functions, covering_functions(r->coverage_counter));
    EXPECT_GE(r->coverage_counter, 0);
    EXPECT_LT(r->coverage_counter, compile->mutate.next_coverage_id);
  }

  void verify_module()
  {
    char* msg = NULL;
    LLVMBool failed = LLVMVerifyModule(compile->module,
      LLVMReturnStatusAction, &msg);
    if(failed)
    {
      std::string err(msg ? msg : "(no message)");
      LLVMDisposeMessage(msg);
      FAIL() << "LLVMVerifyModule failed:\n" << err;
    }
    if(msg)
      LLVMDisposeMessage(msg);
  }
};


TEST_F(GenMutateCodegenTest, AddEmitsSwitchPhi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t switch_count = 0;
  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(llvm::isa<llvm::SwitchInst>(&inst))
          switch_count++;

        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("mut.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_GT(switch_count, 0u);
  ASSERT_GT(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, AddEmitsCoverageInc)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  bool has_coverage_load = false;
  bool has_atomicrmw = false;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* load = llvm::dyn_cast<llvm::LoadInst>(&inst))
        {
          if(load->getName().starts_with("cov.base"))
            has_coverage_load = true;
        }
        if(auto* rmw = llvm::dyn_cast<llvm::AtomicRMWInst>(&inst))
        {
          if(rmw->getOperation() == llvm::AtomicRMWInst::Add)
            has_atomicrmw = true;
        }
      }
    }
  }

  ASSERT_TRUE(has_coverage_load);
  ASSERT_TRUE(has_atomicrmw);

  ASSERT_GT(compile->mutate.next_coverage_id, 0);
  EXPECT_EQ(compile->mutate.mutants[0].coverage_counter, 0);
}


TEST_F(GenMutateCodegenTest, AddRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_TRUE(has_mutant("aor", "add", "mul"));
}


TEST_F(GenMutateCodegenTest, AddOnAliasReceiverRecordsMutant)
{
  // An operator whose receiver type is an alias of a number is inlined like
  // the number's own operator, so it is a mutation site.
  const char* src =
    "type MyU is U64\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: MyU = 3\n"
    "    let x = y + U64(5)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant_at_line("", 5, "aor", "add", "sub"));
}

TEST_F(GenMutateCodegenTest, SubRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(10) - U64(3)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "sub", "add"));
  ASSERT_TRUE(has_mutant("aor", "sub", "mul"));
}


TEST_F(GenMutateCodegenTest, MulRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y * z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "mul", "add"));
  ASSERT_TRUE(has_mutant("aor", "mul", "sub"));
}


TEST_F(GenMutateCodegenTest, AndRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y and z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("bor", "and", "or"));
  ASSERT_TRUE(has_mutant("bor", "and", "xor"));
}


TEST_F(GenMutateCodegenTest, OrRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y or z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("bor", "or", "and"));
  ASSERT_TRUE(has_mutant("bor", "or", "xor"));
}


TEST_F(GenMutateCodegenTest, XorRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y xor z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("bor", "xor", "and"));
  ASSERT_TRUE(has_mutant("bor", "xor", "or"));
}


TEST_F(GenMutateCodegenTest, EqRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y == z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "eq", "ne"));
  ASSERT_TRUE(has_mutant("ror", "eq", "lt"));
  ASSERT_TRUE(has_mutant("ror", "eq", "le"));
  ASSERT_TRUE(has_mutant("ror", "eq", "ge"));
  ASSERT_TRUE(has_mutant("ror", "eq", "gt"));
}


TEST_F(GenMutateCodegenTest, NeRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y != z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "ne", "eq"));
  ASSERT_TRUE(has_mutant("ror", "ne", "lt"));
  ASSERT_TRUE(has_mutant("ror", "ne", "le"));
  ASSERT_TRUE(has_mutant("ror", "ne", "ge"));
  ASSERT_TRUE(has_mutant("ror", "ne", "gt"));
}


TEST_F(GenMutateCodegenTest, LtRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y < z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "lt", "le"));
  ASSERT_TRUE(has_mutant("ror", "lt", "gt"));
  ASSERT_TRUE(has_mutant("ror", "lt", "ge"));
  ASSERT_TRUE(has_mutant("ror", "lt", "eq"));
  ASSERT_TRUE(has_mutant("ror", "lt", "ne"));
}


TEST_F(GenMutateCodegenTest, LeRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y <= z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "le", "lt"));
  ASSERT_TRUE(has_mutant("ror", "le", "gt"));
  ASSERT_TRUE(has_mutant("ror", "le", "ge"));
  ASSERT_TRUE(has_mutant("ror", "le", "eq"));
  ASSERT_TRUE(has_mutant("ror", "le", "ne"));
}


TEST_F(GenMutateCodegenTest, GeRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y >= z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "ge", "gt"));
  ASSERT_TRUE(has_mutant("ror", "ge", "lt"));
  ASSERT_TRUE(has_mutant("ror", "ge", "le"));
  ASSERT_TRUE(has_mutant("ror", "ge", "eq"));
  ASSERT_TRUE(has_mutant("ror", "ge", "ne"));
}


TEST_F(GenMutateCodegenTest, GtRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y > z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "gt", "ge"));
  ASSERT_TRUE(has_mutant("ror", "gt", "lt"));
  ASSERT_TRUE(has_mutant("ror", "gt", "le"));
  ASSERT_TRUE(has_mutant("ror", "gt", "eq"));
  ASSERT_TRUE(has_mutant("ror", "gt", "ne"));
}


TEST_F(GenMutateCodegenTest, DivRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y / z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "div", "rem"));
}


TEST_F(GenMutateCodegenTest, RemRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y % z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "rem", "div"));
}


TEST_F(GenMutateCodegenTest, ShlRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 2\n"
    "    let x = y << z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("sor", "shl", "shr"));
}


TEST_F(GenMutateCodegenTest, ShrRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 12\n"
    "    let z: U64 = 2\n"
    "    let x = y >> z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("sor", "shr", "shl"));
}


TEST_F(GenMutateCodegenTest, NegRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 5\n"
    "    let x = -y\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("uoi", "neg", "identity"));
}


TEST_F(GenMutateCodegenTest, NotRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 5\n"
    "    let x = not y\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("uoi", "not", "identity"));
}


TEST_F(GenMutateCodegenTest, ConstantShlRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) << U64(2)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("sor", "shl", "shr"));
}


TEST_F(GenMutateCodegenTest, ConstantNegRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I64 = -I64(5)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("uoi", "neg", "identity"));
}


TEST_F(GenMutateCodegenTest, FpAddRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: F64 = 3.0\n"
    "    let z: F64 = 5.0\n"
    "    let x = y + z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_TRUE(has_mutant("aor", "add", "mul"));
}


TEST_F(GenMutateCodegenTest, FpEqRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: F64 = 3.0\n"
    "    let z: F64 = 5.0\n"
    "    let x = y == z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "eq", "ne"));
  ASSERT_TRUE(has_mutant("ror", "eq", "lt"));
}


TEST_F(GenMutateCodegenTest, SignedAddRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 3\n"
    "    let z: I64 = 5\n"
    "    let x = y + z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_TRUE(has_mutant("aor", "add", "mul"));
}


TEST_F(GenMutateCodegenTest, SignedEqRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 3\n"
    "    let z: I64 = 5\n"
    "    let x = y == z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "eq", "ne"));
}


TEST_F(GenMutateCodegenTest, MatchEqRecordsMutant)
{
  const char* src =
    "actor Main\n"                     // line 1
    "  new create(env: Env) =>\n"      // line 2
    "    let y: U64 = 5\n"             // line 3
    "    match y\n"                     // line 4
    "    | 3 => None\n"                // line 5, pattern at col 7
    "    | 5 => None\n"                // line 6, pattern at col 7
    "    end\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  // ROR at pattern | 3
  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "ne"));
  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "lt"));
  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "le"));
  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "ge"));
  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "gt"));

  // CR at pattern | 3
  ASSERT_TRUE(has_mutant_at(5, 7, "cr", "lhs", "n->n+1"));
  ASSERT_TRUE(has_mutant_at(5, 7, "cr", "lhs", "n->n-1"));

  // ROR at pattern | 5
  ASSERT_TRUE(has_mutant_at(6, 7, "ror", "eq", "ne"));
  ASSERT_TRUE(has_mutant_at(6, 7, "ror", "eq", "lt"));
  ASSERT_TRUE(has_mutant_at(6, 7, "ror", "eq", "le"));
  ASSERT_TRUE(has_mutant_at(6, 7, "ror", "eq", "ge"));
  ASSERT_TRUE(has_mutant_at(6, 7, "ror", "eq", "gt"));

  // CR at pattern | 5
  ASSERT_TRUE(has_mutant_at(6, 7, "cr", "lhs", "n->n+1"));
  ASSERT_TRUE(has_mutant_at(6, 7, "cr", "lhs", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, MatchPatternRorOnly)
{
  const char* src =
    "actor Main\n"                     // line 1
    "  new create(env: Env) =>\n"      // line 2
    "    let y: U64 = 5\n"             // line 3
    "    match y\n"                     // line 4
    "    | 3 => None\n"                // line 5, pattern at col 7
    "    end\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "ne"));
  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "gt"));
  ASSERT_EQ(count_category_at(5, "cr"), 0u);
}


TEST_F(GenMutateCodegenTest, MatchPatternAliasTypeRor)
{
  // A value pattern whose type is an alias of a number is compared inline,
  // like one of the number's own type, so it is a mutation site.
  const char* src =
    "type MyU is U64\n"                // line 1
    "actor Main\n"                     // line 2
    "  new create(env: Env) =>\n"      // line 3
    "    let y: MyU = 5\n"             // line 4
    "    let three: MyU = 3\n"         // line 5
    "    match y\n"                    // line 6
    "    | three => None\n"            // line 7, pattern at col 7
    "    end\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant_at(7, 7, "ror", "eq", "ne"));
}


TEST_F(GenMutateCodegenTest, MatchPatternCrBoundary)
{
  const char* src =
    "actor Main\n"                     // line 1
    "  new create(env: Env) =>\n"      // line 2
    "    let y: U64 = 5\n"             // line 3
    "    match y\n"                     // line 4
    "    | 0 => None\n"                // line 5, CR: 0->1
    "    | 1 => None\n"                // line 6, CR: 1->0
    "    end\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant_at(5, 7, "cr", "lhs", "0->1"));
  ASSERT_TRUE(has_mutant_at(6, 7, "cr", "lhs", "1->0"));
}


TEST_F(GenMutateCodegenTest, MatchPatternFloat)
{
  const char* src =
    "actor Main\n"                     // line 1
    "  new create(env: Env) =>\n"      // line 2
    "    let y: F64 = F64(1.0)\n"      // line 3
    "    match y\n"                     // line 4
    "    | 1.5 => None\n"              // line 5, pattern at col 7
    "    end\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  // ROR on the equality comparison
  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "ne"));

  // CR on the float literal: 1.5 -> -1.5
  ASSERT_TRUE(has_mutant_at(5, 7, "cr", "lhs", "x->-x"));
}


TEST_F(GenMutateCodegenTest, MatchPatternBool)
{
  const char* src =
    "actor Main\n"                     // line 1
    "  new create(env: Env) =>\n"      // line 2
    "    let y: Bool = true\n"         // line 3
    "    match y\n"                     // line 4
    "    | true => None\n"             // line 5, pattern at col 7
    "    end\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  // ROR on the equality comparison
  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "ne"));

  // No CR — Bool patterns are TK_TRUE/TK_FALSE, not TK_INT/TK_FLOAT
  ASSERT_EQ(count_category_at(5, "cr"), 0u);
}


TEST_F(GenMutateCodegenTest, MatchPatternUnion)
{
  const char* src =
    "actor Main\n"                     // line 1
    "  new create(env: Env) =>\n"      // line 2
    "    let y: (U64 | None) = U64(4)\n"  // line 3
    "    match y\n"                     // line 4
    "    | 4 => None\n"                // line 5, pattern at col 7
    "    end\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant_at(5, 7, "ror", "eq", "ne"));
  ASSERT_TRUE(has_mutant_at(5, 7, "cr", "lhs", "n->n+1"));
  ASSERT_TRUE(has_mutant_at(5, 7, "cr", "lhs", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, MatchPatternCrOnly)
{
  const char* src =
    "actor Main\n"                     // line 1
    "  new create(env: Env) =>\n"      // line 2
    "    let y: U64 = 5\n"             // line 3
    "    match y\n"                     // line 4
    "    | 3 => None\n"                // line 5, pattern at col 7
    "    end\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(5, "cr"), 0u);
  ASSERT_EQ(count_category_at(5, "ror"), 0u);
}


TEST_F(GenMutateCodegenTest, MatchPatternCategoryIndependence)
{
  const char* sources[] = {
    // int pattern
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 5\n"
    "    match y\n"
    "    | 3 => None\n"
    "    end\n",
    // float pattern
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: F64 = 5.0\n"
    "    match y\n"
    "    | 1.5 => None\n"
    "    end\n",
    // bool pattern
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: Bool = true\n"
    "    match y\n"
    "    | true => None\n"
    "    end\n",
    // union arm
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: (U64 | None) = U64(4)\n"
    "    match y\n"
    "    | 4 => None\n"
    "    end\n",
    // alternatives
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 5\n"
    "    match y\n"
    "    | 3 | 7 => None\n"
    "    end\n",
    // char (U8) pattern
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U8 = 'a'\n"
    "    match y\n"
    "    | 'b' => None\n"
    "    end\n",
    // tuple element
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: (U64, U64) = (3, 4)\n"
    "    match y\n"
    "    | (1, 2) => None\n"
    "    end\n"
  };
  size_t src_count = sizeof(sources) / sizeof(sources[0]);

  const char* categories[] = {"ror", "cr"};
  uint32_t cat_flags[] = {MUTATE_OP_ROR, MUTATE_OP_CR};

  for(size_t si = 0; si < src_count; si++)
  {
    for(size_t ci = 0; ci < 2; ci++)
    {
      opt.mutate = true;
      opt.mutate_operators = cat_flags[ci];
      DO(test_compile(sources[si], "ir"));
      auto alone = collect_category(categories[ci]);

      if(ci == 0)
        ASSERT_GT(count_category_at(5, "ror"), 0u)
          << "Shape " << si << " produced no ror mutants at pattern line";

      opt.mutate_operators = cat_flags[ci] | MUTATE_OP_CR;
      DO(test_compile(sources[si], "ir"));
      auto with_cr = collect_category(categories[ci]);

      opt.mutate_operators = MUTATE_OP_ALL;
      DO(test_compile(sources[si], "ir"));
      auto with_all = collect_category(categories[ci]);

      ASSERT_EQ(alone, with_cr)
        << "Shape " << si << ", category " << categories[ci]
        << " differs alone vs alone+cr";
      ASSERT_EQ(alone, with_all)
        << "Shape " << si << ", category " << categories[ci]
        << " differs alone vs all";
    }
  }
}


TEST_F(GenMutateCodegenTest, CmpEmitsSwitchPhi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 5\n"
    "    let z: U64 = 3\n"
    "    let x = y == z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("mut.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_GT(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, DivEmitsSwitchPhi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y / z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("mut.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_GT(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, ShiftEmitsSwitchPhi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 2\n"
    "    let x = y << z\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("mut.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_GT(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, UnaryEmitsSwitchPhi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 5\n"
    "    let x = -y\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("mut.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_GT(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, NoMutationWithoutFlag)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("mut.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_EQ(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, OperatorFilterAorOnly)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n"
    "    let b = a == U64(8)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_TRUE(has_mutant("aor", "add", "mul"));
  ASSERT_FALSE(has_mutant("ror", "eq", "ne"));
}


TEST_F(GenMutateCodegenTest, OperatorFilterRorOnly)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n"
    "    let b = a == U64(8)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("ror", "eq", "ne"));
  ASSERT_FALSE(has_mutant("aor", "add", "sub"));
}


TEST_F(GenMutateCodegenTest, OperatorFilterMultiple)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n"
    "    let b = a == U64(8)\n"
    "    let c = a and U64(7)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_TRUE(has_mutant("bor", "and", "or"));
  ASSERT_FALSE(has_mutant("ror", "eq", "ne"));
}


TEST_F(GenMutateCodegenTest, AllOperatorsDefault)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n"
    "    let b = a == U64(8)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_TRUE(has_mutant("ror", "eq", "ne"));
}


TEST_F(GenMutateCodegenTest, ScopeFilterMatchingFile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n";

  opt.mutate = true;

  size_t alloc_size = sizeof(mutate_scope_t);
  mutate_scope_t* scopes =
    (mutate_scope_t*)ponyint_pool_alloc_size(alloc_size);
  char* file = (char*)ponyint_pool_alloc_size(1);
  file[0] = '\0';
  scopes[0].file = file;
  scopes[0].start_line = 0;
  scopes[0].end_line = 0;
  opt.mutate_scopes = scopes;
  opt.mutate_scope_count = 1;

  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
}


TEST_F(GenMutateCodegenTest, ScopeFilterNonMatchingFile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n";

  opt.mutate = true;

  size_t alloc_size = sizeof(mutate_scope_t);
  mutate_scope_t* scopes =
    (mutate_scope_t*)ponyint_pool_alloc_size(alloc_size);
  const char* name = "nonexistent.pony";
  size_t name_len = strlen(name) + 1;
  char* file = (char*)ponyint_pool_alloc_size(name_len);
  memcpy(file, name, name_len);
  scopes[0].file = file;
  scopes[0].start_line = 0;
  scopes[0].end_line = 0;
  opt.mutate_scopes = scopes;
  opt.mutate_scope_count = 1;

  DO(test_compile(src, "ir"));

  ASSERT_EQ(compile->mutate.mutant_count, 0u);
}


TEST_F(GenMutateCodegenTest, ScopeFilterLineRange)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n"
    "    let b = U64(1) - U64(2)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;

  size_t alloc_size = sizeof(mutate_scope_t);
  mutate_scope_t* scopes =
    (mutate_scope_t*)ponyint_pool_alloc_size(alloc_size);
  char* file = (char*)ponyint_pool_alloc_size(1);
  file[0] = '\0';
  scopes[0].file = file;
  scopes[0].start_line = 3;
  scopes[0].end_line = 3;
  opt.mutate_scopes = scopes;
  opt.mutate_scope_count = 1;

  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_FALSE(has_mutant("aor", "sub", "add"));
}


TEST_F(GenMutateCodegenTest, ScopeFilterNoScopeMeansAll)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n"
    "    let b = U64(1) - U64(2)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;

  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_TRUE(has_mutant("aor", "sub", "add"));
}


TEST_F(GenMutateCodegenTest, NomutateOnFunctionSuppressesMutation)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo.mutated()\n"
    "    Foo.suppressed()\n"
    "\n"
    "primitive Foo\n"
    "  fun mutated(): U64 =>\n"
    "    U64(3) + U64(5)\n"
    "\n"
    "  fun \\nomutate\\ suppressed(): U64 =>\n"
    "    U64(1) + U64(2)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("aor", "add", "sub"));

  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    EXPECT_NE(r->line, 11u)
      << "mutant recorded on \\nomutate\\ function line " << r->line;
  }
}


TEST_F(GenMutateCodegenTest, NomutateOnInheritedDefaultSuppressesMutation)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Direct.calculate(1)\n"
    "    Mixed.calculate()\n"
    "    Reversed.calculate(1)\n"
    "    Chained.calculate(1)\n"
    "    Plain.calculate()\n"
    "\n"
    "trait Signature\n"
    "  fun \\nomutate\\ calculate(x: U64 = U64(5) + 1): U64\n"
    "\n"
    "trait Suppressed is Signature\n"
    "  fun \\nomutate\\ calculate(x: U64 = U64(5) + 1): U64 =>\n"
    "    x + 1\n"
    "\n"
    "trait Unsuppressed is PlainSignature\n"
    "  fun calculate(x: U64 = U64(5) + 1): U64 =>\n"
    "    x + 1\n"
    "\n"
    "primitive Direct is Suppressed\n"
    "primitive Mixed is (Combined & Suppressed)\n"
    "primitive Reversed is (Suppressed & Combined)\n"
    "trait Combined is Suppressed\n"
    "primitive Chained is Combined\n"
    "trait PlainSignature\n"
    "  fun calculate(x: U64 = U64(5) + 1): U64\n"
    "primitive Plain is Unsuppressed\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  // Plain's default argument is the one in the trait whose body it takes, so
  // PlainSignature's default (line 26) isn't used.
  EXPECT_EQ(count_category_at_file("", 26, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 17, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 14, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 14, "rvr"), 0u);
  EXPECT_GT(count_category_at_file("", 18, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 18, "rvr"), 0u);
}


// The lambdas in Donor's method keep their mutants when a type gets the method
// through two traits.
TEST_F(GenMutateCodegenTest, BodyThroughTwoTraitsKeepsTraitLambdas)
{
  const char* src =
    "interface val Inner\n"
    "  fun apply(x: U64): Bool\n"
    "interface val Outer\n"
    "  fun apply(): Inner\n"
    "trait Left is Donor\n"
    "trait Right is Donor\n"
    "trait Donor\n"
    "  fun get(): Outer =>\n"
    "    {(): Inner => {(x: U64): Bool =>\n"
    "      var y = x\n"
    "      while y < 10 do y = y + 1 end\n"
    "      try if y > 5 then true else error end else false end\n"
    "    }}\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    through_both()\n"
    "    let plain = {(x: U64): Bool => (x + 1) > 5}\n"
    "    plain(8)\n"
    "  fun through_both() =>\n"
    "    let obj = object is (Left & Right) end\n"
    "    let outer = obj.get()\n"
    "    let inner = outer()\n"
    "    inner(8)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 11, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 11, "ror"), 0u);
  EXPECT_GT(count_category_at_file("", 12, "ror"), 0u);
  EXPECT_GT(count_category_at_file("", 17, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 17, "ror"), 0u);
}


// An object literal in Maker's method provides Left and Maker. The lambda
// in the method keeps its mutants.
TEST_F(GenMutateCodegenTest, BodyThroughTwoTraitsKeepsRecursiveLambda)
{
  const char* src =
    "trait Maker\n"
    "  fun make(rounds: U64): (Maker val | U64) =>\n"
    "    if rounds == 0 then\n"
    "      {(x: U64): U64 => x + 1}(rounds)\n"
    "    else\n"
    "      object is (Left & Maker) end\n"
    "    end\n"
    "trait Left is Maker\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let initial = object is Maker end\n"
    "    try\n"
    "      let child = initial.make(1) as Maker val\n"
    "      initial.make(0)\n"
    "      child.make(0)\n"
    "    end\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 4, "aor"), 0u);
}

TEST_F(GenMutateCodegenTest, CopiedLiteralDefaultsCombineNestedExclusions)
{
  const char* src =
    "interface val Inner\n"
    "  fun apply(x: U64): Bool\n"
    "interface val Outer\n"
    "  fun apply(): Inner\n"
    "primitive Factory\n"
    "  fun apply(outer: Outer = "
    "{(): Inner => {(x: U64): Bool => (x + 1) > 5}}): Outer => outer\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    unmarked()\n"
    "    no_arithmetic()\n"
    "    no_relational()\n"
    "  fun unmarked() =>\n"
    "    let outer = Factory()\n"
    "    let inner = outer()\n"
    "    inner(8)\n"
    "  fun \\mutate_except(aor)\\ no_arithmetic() => Factory()\n"
    "  fun \\mutate_except(ror)\\ no_relational() => Factory()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  EXPECT_EQ(count_category_at_file("", 6, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 6, "ror"), 0u);
  EXPECT_GT(count_category_at_file("", 6, "cr"), 0u);
}


TEST_F(GenMutateCodegenTest, NomutateOnClassSuppressesAllMethods)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n"
    "    Foo.go()\n"
    "\n"
    "primitive \\nomutate\\ Foo\n"
    "  fun go(): U64 =>\n"
    "    U64(1) + U64(2)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);

  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    EXPECT_NE(r->line, 8u)
      << "mutant recorded inside \\nomutate\\ primitive line " << r->line;
  }
}


TEST_F(GenMutateCodegenTest, NomutateSuppressesNestedLambdas)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    suppressed(1)\n"
    "    let plain = {(x: U64): U64 => x + 1}\n"
    "    plain(1)\n"
    "\n"
    "  fun \\nomutate\\ suppressed(x: U64): U64 =>\n"
    "    let outer = {(y: U64): U64 =>\n"
    "      let inner = {(z: U64): U64 => z + 1}\n"
    "      inner(y + 1)\n"
    "    }\n"
    "    outer(x + 1)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 4, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 9, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 10, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 12, "aor"), 0u);
}


TEST_F(GenMutateCodegenTest, NomutateSuppressesObjectLiteralMethods)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Marked.run(1)\n"
    "\n"
    "trait Defaults\n"
    "  fun inherited(x: U64): U64 => x + 1\n"
    "\n"
    "primitive \\nomutate\\ Marked\n"
    "  fun run(x: U64) =>\n"
    "    let obj = object is Defaults\n"
    "      let value: U64 = x + 1\n"
    "      new other(y: U64) =>\n"
    "        value = y + 1\n"
    "      fun \\noinline\\ direct(y: U64): U64 => value + y\n"
    "    end\n"
    "    obj.other(x).direct(x)\n"
    "    obj.inherited(x)\n"
    "    let worker = object\n"
    "      be run(y: U64) =>\n"
    "        let result = y + 1\n"
    "    end\n"
    "    worker.run(x)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 6, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 11, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 13, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 14, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 20, "aor"), 0u);

  const char* direct_name = stringtab(opt.strtab, "direct");
  ast_t* direct = nullptr;
  for(ast_t* entity = ast_child(file); entity != nullptr;
    entity = ast_sibling(entity))
  {
    direct = ast_get(entity, direct_name);
    if(direct != nullptr)
      break;
  }
  ASSERT_NE(direct, nullptr);
  EXPECT_TRUE(ast_has_annotation(direct, "noinline", opt.strtab));
}


// An actor literal's field initialisers run in its constructors, so
// `\nomutate\` on the enclosing type suppresses mutations in them, as in its
// methods.
TEST_F(GenMutateCodegenTest, NomutateSuppressesActorObjectLiteralFieldInits)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Marked.run(1)\n"
    "    let x: U64 = 1\n"
    "    let unmarked = object\n"
    "      let v: U64 = x + 1\n"
    "      be run(y: U64) => None\n"
    "    end\n"
    "    unmarked.run(x)\n"
    "\n"
    "primitive \\nomutate\\ Marked\n"
    "  fun run(x: U64) =>\n"
    "    let worker = object\n"
    "      let v: U64 = x + 1\n"
    "      be run(y: U64) => None\n"
    "    end\n"
    "    worker.run(x)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 6, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 14, "aor"), 0u);
}


TEST_F(GenMutateCodegenTest, NomutateSuppressesCopiedDefaultArguments)
{
  const char* src =
    "primitive Calculator\n"
    "  fun \\nomutate\\ suppressed(x: U64 = U64(1) + U64(2)): U64 => x\n"
    "  fun allowed(x: U64 = U64(5) + U64(6)): U64 => x\n"
    "  fun \\nomutate\\ partially_applied(x: U64 = U64(9) + U64(1)): U64 => x\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Calculator.suppressed()\n"
    "    Calculator.suppressed(U64(2) + U64(3))\n"
    "    Marked[U64].suppressed[U8]()\n"
    "    Calculator.allowed()\n"
    "    let partial = Calculator~partially_applied()\n"
    "    partial()\n"
    "\n"
    "primitive \\nomutate\\ Marked[A: Any val]\n"
    "  fun suppressed[B: Any val](x: U64 = U64(7) + U64(8)): U64 => x\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_EQ(count_category_at_file("", 2, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 3, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 4, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 9, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 16, "aor"), 0u);
}


TEST_F(GenMutateCodegenTest, NomutateSuppressesLocationDefault)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Calculator.suppressed()\n"
    "    Calculator.allowed()\n"
    "\n"
    "interface val SourceLoc\n"
    "  fun tag line(): USize\n"
    "\n"
    "primitive Calculator\n"
    "  fun \\nomutate\\ suppressed(loc: SourceLoc = __loc): USize =>\n"
    "    loc.line()\n"
    "  fun allowed(loc: SourceLoc = __loc): USize => loc.line()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  EXPECT_EQ(count_category_at_file("", 3, "rvr"), 0u);
  EXPECT_GT(count_category_at_file("", 4, "rvr"), 0u);
}


TEST_F(GenMutateCodegenTest, CoverageCounterDistinctAcrossReplacements)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y + z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  ASSERT_GE(compile->mutate.mutant_count, 2u);

  std::set<int32_t> counters;
  size_t line5_count = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 5)
    {
      EXPECT_TRUE(counters.insert(r->coverage_counter).second);
      line5_count++;
    }
  }
  ASSERT_GE(line5_count, 2u);
}


TEST_F(GenMutateCodegenTest, CmpEmitsCoverageInc)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y == z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  bool has_coverage_load = false;
  bool has_atomicrmw = false;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* load = llvm::dyn_cast<llvm::LoadInst>(&inst))
        {
          if(load->getName().starts_with("cov.base"))
            has_coverage_load = true;
        }
        if(auto* rmw = llvm::dyn_cast<llvm::AtomicRMWInst>(&inst))
        {
          if(rmw->getOperation() == llvm::AtomicRMWInst::Add)
            has_atomicrmw = true;
        }
      }
    }
  }

  ASSERT_TRUE(has_coverage_load);
  ASSERT_TRUE(has_atomicrmw);
  ASSERT_GT(compile->mutate.next_coverage_id, 0);
}


TEST_F(GenMutateCodegenTest, DivEmitsCoverageInc)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y / z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  bool has_atomicrmw = false;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* rmw = llvm::dyn_cast<llvm::AtomicRMWInst>(&inst))
        {
          if(rmw->getOperation() == llvm::AtomicRMWInst::Add)
            has_atomicrmw = true;
        }
      }
    }
  }

  ASSERT_TRUE(has_atomicrmw);
  ASSERT_GT(compile->mutate.next_coverage_id, 0);
}


TEST_F(GenMutateCodegenTest, UnaryNegEmitsCoverageInc)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 5\n"
    "    let x = -y\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  bool has_atomicrmw = false;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(auto* rmw = llvm::dyn_cast<llvm::AtomicRMWInst>(&inst))
        {
          if(rmw->getOperation() == llvm::AtomicRMWInst::Add)
            has_atomicrmw = true;
        }
      }
    }
  }

  ASSERT_TRUE(has_atomicrmw);
  ASSERT_GT(compile->mutate.next_coverage_id, 0);
}


TEST_F(GenMutateCodegenTest, CrIntegerRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3\n"
    "    let y = x + 5\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, CrZeroOneSwapRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3\n"
    "    let y = x + 1\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("cr", "rhs", "1->0"));
}


TEST_F(GenMutateCodegenTest, CrFilterExcludesOthers)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3\n"
    "    let y = x + 5\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_FALSE(has_mutant("aor", "add", "sub"));
}


TEST_F(GenMutateCodegenTest, CrEmitsSwitchPhi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3\n"
    "    let y = x + 5\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t switch_count = 0;
  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(llvm::isa<llvm::SwitchInst>(&inst))
          switch_count++;

        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("cr.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_GT(switch_count, 0u);
  ASSERT_GT(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, CrFiresAlongsideAor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3\n"
    "    let y = x + 5\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));
}


TEST_F(GenMutateCodegenTest, CrConstantLhs)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3\n"
    "    let y = 5 + x\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("cr", "lhs", "n->n+1"));
}


TEST_F(GenMutateCodegenTest, RvrIntegerRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = compute()\n"
    "\n"
    "  fun compute(): U64 =>\n"
    "    U64(42)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("rvr", "return", "0"));
  ASSERT_TRUE(has_mutant("rvr", "return", "1"));
}


TEST_F(GenMutateCodegenTest, RvrBoolRecordsMutant)
{
  // Body must not be a single literal — constant bodies are suppressed.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = is_ok(U64(1))\n"
    "\n"
    "  fun is_ok(n: U64): Bool =>\n"
    "    n > U64(0)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("rvr", "return", "true"));
  ASSERT_TRUE(has_mutant("rvr", "return", "false"));
}


TEST_F(GenMutateCodegenTest, RvrFilterExcludesOthers)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_FALSE(has_mutant("aor", "add", "sub"));
}


TEST_F(GenMutateCodegenTest, RvrEmitsSwitchPhi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = compute()\n"
    "\n"
    "  fun compute(): U64 =>\n"
    "    U64(42)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t switch_count = 0;
  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(llvm::isa<llvm::SwitchInst>(&inst))
          switch_count++;

        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("rvr.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_GT(switch_count, 0u);
  ASSERT_GT(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, RvrStringCapabilities)
{
  const char* caps[] = {"val", "box", "ref", "iso", "trn", "tag"};
  std::string src;
  size_t next_line = 1;
  auto append = [&](const std::string& text)
  {
    src += text;
    for(char c : text)
      if(c == '\n')
        next_line++;
  };
  append("use @foreign_string[String iso^]()\n");
  append("actor Main\n  new create(env: Env) =>\n");
  for(const char* cap : caps)
  {
    std::string name(cap);
    append("    let " + name + "_a = @foreign_string()\n");
    append("    implicit_" + name + "(consume " + name + "_a)\n");
    append("    let " + name + "_b = @foreign_string()\n");
    append("    explicit_" + name + "(consume " + name + "_b, true)\n");
  }
  std::vector<size_t> lines;
  for(const char* cap : caps)
  {
    std::string name(cap);
    std::string value = ((name == "iso") || (name == "trn"))
      ? "consume s" : "s";
    append("  fun implicit_" + name + "(s: String " + name
      + "): String " + name + " =>\n");
    lines.push_back(next_line);
    append("    " + value + "\n");
    append("  fun explicit_" + name + "(s: String " + name
      + ", flag: Bool): String " + name + " =>\n");
    append("    if flag then\n");
    lines.push_back(next_line);
    append("      return " + value + "\n");
    append("    end\n");
    append("    " + value + "\n");
  }

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src.c_str(), "ir"));

  for(size_t line : lines)
  {
    SCOPED_TRACE(line);
    auto records = site_records(line, "rvr");
    ASSERT_EQ(records.size(), 1u);
    EXPECT_STREQ(records[0]->original, "return");
    EXPECT_STREQ(records[0]->replacement, "\"\"");
    check_site_wiring(records[0]);
  }
  verify_module();
}


TEST_F(GenMutateCodegenTest, RvrStringAllocationIsSelected)
{
  const char* src =
    "use @foreign_string[String]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    passthrough(@foreign_string())\n"
    "  fun passthrough(s: String): String =>\n"
    "    s\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  auto records = site_records(6, "rvr");
  ASSERT_EQ(records.size(), 1u);
  ASSERT_STREQ(records[0]->replacement, "\"\"");
  check_site_wiring(records[0]);

  std::vector<llvm::SwitchInst*> selectors;
  auto module = llvm::unwrap(compile->module);
  for(auto& fn : *module)
    for(auto& bb : fn)
      for(auto& inst : bb)
        if(auto* sw = llvm::dyn_cast<llvm::SwitchInst>(&inst))
          if(is_mutant_switch(sw))
            for(auto item : sw->cases())
              if(item.getCaseValue()->getSExtValue() == records[0]->id)
                selectors.push_back(sw);

  ASSERT_FALSE(selectors.empty());
  for(auto* selector : selectors)
  {
    SCOPED_TRACE(selector->getFunction()->getName().str());
    llvm::BasicBlock* variant = nullptr;
    for(auto item : selector->cases())
      if(item.getCaseValue()->getSExtValue() == records[0]->id)
        variant = item.getCaseSuccessor();
    ASSERT_NE(variant, nullptr);
    ASSERT_NE(variant, selector->getDefaultDest());
    llvm::CallInst* object = nullptr;
    llvm::CallInst* buffer = nullptr;
    for(auto& bb : *selector->getFunction())
      for(auto& inst : bb)
        if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
          if(auto* callee = call->getCalledFunction())
          {
            auto name = callee->getName();
            if(name == "pony_alloc_small")
            {
              EXPECT_EQ(&bb, variant);
              ASSERT_EQ(object, nullptr);
              object = call;
            }
            else if(name == "pony_alloc")
            {
              EXPECT_EQ(&bb, variant);
              ASSERT_EQ(buffer, nullptr);
              buffer = call;
            }
            EXPECT_FALSE(name.starts_with("String"));
          }

    ASSERT_NE(object, nullptr);
    ASSERT_NE(buffer, nullptr);
    auto* capacity = llvm::dyn_cast<llvm::ConstantInt>(
      buffer->getArgOperand(1));
    ASSERT_NE(capacity, nullptr);
    ASSERT_GT(capacity->getZExtValue(), 1u);
    bool nul = false;
    bool size = false;
    bool space = false;
    bool pointer = false;
    for(auto& inst : *variant)
      if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
      {
        auto* value = store->getValueOperand();
        if(store->getPointerOperand() == buffer)
        {
          auto* byte = llvm::dyn_cast<llvm::ConstantInt>(value);
          nul = byte && byte->getType()->isIntegerTy(8) && byte->isZero();
        }
        if(auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(
          store->getPointerOperand()))
        {
          if(gep->getPointerOperand() != object || gep->getNumIndices() != 2)
            continue;
          auto* index = llvm::dyn_cast<llvm::ConstantInt>(gep->getOperand(2));
          ASSERT_NE(index, nullptr);
          auto* integer = llvm::dyn_cast<llvm::ConstantInt>(value);
          if(index->getZExtValue() == 1)
            size = integer && integer->isZero();
          if(index->getZExtValue() == 2)
            space = value == capacity;
          if(index->getZExtValue() == 3)
            pointer = value == buffer;
        }
      }
    EXPECT_TRUE(nul);
    EXPECT_TRUE(size);
    EXPECT_TRUE(space);
    EXPECT_TRUE(pointer);

    auto* branch = llvm::dyn_cast<llvm::UncondBrInst>(variant->getTerminator());
    ASSERT_NE(branch, nullptr);
    bool replacement_in_phi = false;
    bool original_in_phi = false;
    for(auto& inst : *branch->getSuccessor(0))
      if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        if(phi->getName().starts_with("rvr.result"))
        {
          replacement_in_phi = phi->getIncomingValueForBlock(variant)
            == object;
          original_in_phi = phi->getIncomingValueForBlock(
            selector->getDefaultDest()) == selector->getFunction()->getArg(1);
        }
    EXPECT_TRUE(replacement_in_phi);
    EXPECT_TRUE(original_in_phi);
  }
  verify_module();
}


TEST_F(GenMutateCodegenTest, RvrStringAliasAndExclusions)
{
  add_module("other", "class Other\n  new create() => None\n");
  const char* src =
    "use other = \"other\"\n"
    "use @foreign_string[String]()\n"
    "type Text is String\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    alias_string(@foreign_string())\n"
    "    union_string(@foreign_string())\n"
    "    other_string(other.Other)\n"
    "    try partial_string(@foreign_string())? end\n"
    "  fun alias_string(s: Text): Text =>\n"
    "    s\n"
    "  fun union_string(s: String): (String | None) =>\n"
    "    s\n"
    "  fun other_string(s: other.Other): other.Other =>\n"
    "    s\n"
    "  fun partial_string(s: String): String ? =>\n"
    "    if s is s then s else error end\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  auto alias = site_records(11, "rvr");
  ASSERT_EQ(alias.size(), 1u);
  EXPECT_STREQ(alias[0]->replacement, "\"\"");
  check_site_wiring(alias[0]);
  auto union_records = site_records(13, "rvr");
  ASSERT_EQ(union_records.size(), 1u);
  EXPECT_STREQ(union_records[0]->replacement, "None");
  EXPECT_TRUE(site_records(15, "rvr").empty());
  EXPECT_TRUE(site_records(17, "rvr").empty());
  verify_module();
}


TEST_F(GenMutateCodegenTest, RvrStringGenericSharing)
{
  const char* src =
    "use @foreign_string[String iso^]()\n"
    "class Other\n"
    "class Pass[A]\n"
    "  fun apply(s: A): A =>\n"
    "    s\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = @foreign_string()\n"
    "    Pass[String].apply(consume a)\n"
    "    let b = @foreign_string()\n"
    "    Pass[String ref].apply(consume b)\n"
    "    Pass[Other].apply(Other)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  auto records = site_records(5, "rvr");
  ASSERT_EQ(records.size(), 1u);
  EXPECT_STREQ(records[0]->replacement, "\"\"");
  EXPECT_TRUE(records[0]->shared);
  auto functions = selecting_functions(records[0]->id);
  size_t val = 0;
  size_t ref = 0;
  for(const auto& name : functions)
  {
    val += name.find("String_val") != std::string::npos;
    ref += name.find("String_ref") != std::string::npos;
    EXPECT_EQ(name.find("Other"), std::string::npos);
  }
  EXPECT_GT(val, 0u);
  EXPECT_GT(ref, 0u);
  EXPECT_EQ(functions.size(), val + ref);
  check_site_wiring(records[0]);
  verify_module();
}


TEST_F(GenMutateCodegenTest, RvrStringOperatorFilter)
{
  const char* src =
    "use @foreign_string[String]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    passthrough(@foreign_string())\n"
    "  fun passthrough(s: String): String =>\n"
    "    s\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(site_records(6, "rvr").empty());
  for(auto& function : *llvm::unwrap(compile->module))
    for(auto& block : function)
      EXPECT_FALSE(block.getName().starts_with("rvr.var"));
  verify_module();
}


TEST_F(GenMutateCodegenTest, RvrStringScopeAndNomutate)
{
  const char* src =
    "use @foreign_string[String]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    included(@foreign_string())\n"
    "    excluded(@foreign_string())\n"
    "    suppressed(@foreign_string())\n"
    "  fun included(s: String): String =>\n"
    "    s\n"
    "  fun excluded(s: String): String =>\n"
    "    s\n"
    "  fun \\nomutate\\ suppressed(s: String): String =>\n"
    "    s\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  auto* scopes = (mutate_scope_t*)ponyint_pool_alloc_size(
    2 * sizeof(mutate_scope_t));
  for(size_t i = 0; i < 2; i++)
  {
    auto* file = (char*)ponyint_pool_alloc_size(1);
    file[0] = '\0';
    scopes[i].file = file;
  }
  scopes[0].start_line = 7;
  scopes[0].end_line = 8;
  scopes[1].start_line = 11;
  scopes[1].end_line = 12;
  opt.mutate_scopes = scopes;
  opt.mutate_scope_count = 2;
  DO(test_compile(src, "ir"));

  auto included = site_records(8, "rvr");
  ASSERT_EQ(included.size(), 1u);
  EXPECT_STREQ(included[0]->replacement, "\"\"");
  EXPECT_TRUE(site_records(10, "rvr").empty());
  EXPECT_TRUE(site_records(12, "rvr").empty());
  verify_module();
}


TEST_F(GenMutateCodegenTest, VcrRecordsMutant)
{
  const char* src =
    "class Acc\n"
    "  var _n: U64 = 0\n"
    "\n"
    "  fun ref bump() =>\n"
    "    _n = _n + 1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Acc\n"
    "    a.bump()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("vcr", "call", "remove"));
}


TEST_F(GenMutateCodegenTest, VcrFilterExcludesOthers)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  ASSERT_FALSE(has_mutant("aor", "add", "sub"));
}


TEST_F(GenMutateCodegenTest, VcrEmitsSwitchPhi)
{
  const char* src =
    "class Acc\n"
    "  var _n: U64 = 0\n"
    "\n"
    "  fun ref bump() =>\n"
    "    _n = _n + 1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Acc\n"
    "    a.bump()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  auto module = llvm::unwrap(compile->module);

  size_t switch_count = 0;
  size_t phi_count = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        if(llvm::isa<llvm::SwitchInst>(&inst))
          switch_count++;

        if(auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
        {
          if(phi->getName().starts_with("vcr.result"))
            phi_count++;
        }
      }
    }
  }

  ASSERT_GT(switch_count, 0u);
  ASSERT_GT(phi_count, 0u);
}


TEST_F(GenMutateCodegenTest, UoiInsertOnAdd)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("uoi", "result", "neg"));
  ASSERT_TRUE(has_mutant("uoi", "result", "complement"));
}


TEST_F(GenMutateCodegenTest, UoiInsertOnFpAdd)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = F64(3.0) + F64(5.0)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("uoi", "result", "neg"));
  ASSERT_FALSE(has_mutant("uoi", "result", "complement"));
}


TEST_F(GenMutateCodegenTest, UoiInsertOnMul)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) * U64(5)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("uoi", "result", "neg"));
  ASSERT_TRUE(has_mutant("uoi", "result", "complement"));
}


TEST_F(GenMutateCodegenTest, UoiInsertNotEmittedWithoutAor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_FALSE(has_mutant("uoi", "result", "neg"));
  ASSERT_FALSE(has_mutant("aor", "add", "sub"));
}


TEST_F(GenMutateCodegenTest, RvrNoneOnUnion)
{
  // Return type is (String | None); the body decides at runtime which
  // branch to take. The pointer-typed return gets a None replacement
  // because the declared type admits None.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = maybe(true)\n"
    "\n"
    "  fun maybe(flag: Bool): (String | None) =>\n"
    "    if flag then \"hello\" else None end\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("rvr", "return", "None"));
}


TEST_F(GenMutateCodegenTest, CrFloatRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: F64 = 3.0\n"
    "    let y = x + 5.0\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("cr", "rhs", "x->-x"));
}


TEST_F(GenMutateCodegenTest, CrZeroToOneRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3\n"
    "    let y = x + 0\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("cr", "rhs", "0->1"));
}


TEST_F(GenMutateCodegenTest, RvrFloatRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = compute()\n"
    "\n"
    "  fun compute(): F64 =>\n"
    "    F64(42.0)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("rvr", "return", "0.0"));
  ASSERT_TRUE(has_mutant("rvr", "return", "1.0"));
}


TEST_F(GenMutateCodegenTest, CrDivRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 100\n"
    "    let y = x / 5\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, CrDivByOneRecordsMutant)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 100\n"
    "    let y = x / 1\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("cr", "rhs", "1->0"));
}


TEST_F(GenMutateCodegenTest, AmrSkipsWrappingAdd)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("aor", "add", "sub"));
  EXPECT_TRUE(has_mutant("aor", "add", "mul"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrSkipsUnsafeAdd)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y.add_unsafe(z)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("aor", "add", "sub"));
  EXPECT_TRUE(has_mutant("aor", "add", "mul"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrSkipsWrappingSub)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(10) - U64(3)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("aor", "sub", "add"));
  EXPECT_TRUE(has_mutant("aor", "sub", "mul"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrSkipsWrappingMul)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y * z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("aor", "mul", "add"));
  EXPECT_TRUE(has_mutant("aor", "mul", "sub"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrDivWrappingToUnsafe)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y / z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("amr", "div", "div_unsafe"));
  ASSERT_FALSE(has_mutant("aor", "div", "rem"));
}


TEST_F(GenMutateCodegenTest, AmrRemWrappingToUnsafe)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y % z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("amr", "rem", "rem_unsafe"));
  ASSERT_FALSE(has_mutant("aor", "rem", "div"));
}


TEST_F(GenMutateCodegenTest, AmrSkipsWrappingNeg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 5\n"
    "    let x = -y\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("uoi", "neg", "identity"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrSkipsUnsafeNeg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 5\n"
    "    let x = y.neg_unsafe()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("uoi", "neg", "identity"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrShlWrappingToUnsafe)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 2\n"
    "    let x = y << z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("amr", "shl", "shl_unsafe"));
  ASSERT_FALSE(has_mutant("sor", "shl", "shr"));
}


TEST_F(GenMutateCodegenTest, AmrShrWrappingToUnsafe)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 12\n"
    "    let z: U64 = 2\n"
    "    let x = y >> z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("amr", "shr", "shr_unsafe"));
  ASSERT_FALSE(has_mutant("sor", "shr", "shl"));
}


TEST_F(GenMutateCodegenTest, AmrFilterExcludesOthers)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = U64(3) + U64(5)\n"
    "    let b = a == U64(8)\n"
    "    let c = a << 1\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  EXPECT_EQ(count_category_at(3, "amr"), 0u);
  EXPECT_TRUE(has_mutant("amr", "shl", "shl_unsafe"));
  ASSERT_FALSE(has_mutant("aor", "add", "sub"));
  ASSERT_FALSE(has_mutant("ror", "eq", "ne"));
}


TEST_F(GenMutateCodegenTest, AmrAndAorTogether)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n"
    "    let y = x / 2\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("aor", "add", "sub"));
  EXPECT_TRUE(has_mutant("aor", "add", "mul"));
  EXPECT_EQ(count_category_at(3, "amr"), 0u);
  EXPECT_TRUE(has_mutant("aor", "div", "rem"));
  EXPECT_TRUE(has_mutant("amr", "div", "div_unsafe"));
}


TEST_F(GenMutateCodegenTest, AmrSkipsFloatAddSubMulAndNeg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: F64 = 3.0\n"
    "    let z: F64 = 5.0\n"
    "    let add = y + z\n"
    "    let add_unsafe = y +~ z\n"
    "    let sub = y - z\n"
    "    let sub_unsafe = y -~ z\n"
    "    let mul = y * z\n"
    "    let mul_unsafe = y *~ z\n"
    "    let neg = -y\n"
    "    let neg_unsafe = -~y\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  for(size_t line = 5; line <= 12; line++)
    EXPECT_EQ(count_category_at_file("", line, "amr"), 0u) << "line " << line;

  for(size_t line = 5; line <= 6; line++)
  {
    EXPECT_TRUE(has_mutant_at_line("", line, "aor", "add", "sub")) << line;
    EXPECT_TRUE(has_mutant_at_line("", line, "aor", "add", "mul")) << line;
  }
  for(size_t line = 7; line <= 8; line++)
  {
    EXPECT_TRUE(has_mutant_at_line("", line, "aor", "sub", "add")) << line;
    EXPECT_TRUE(has_mutant_at_line("", line, "aor", "sub", "mul")) << line;
  }
  for(size_t line = 9; line <= 10; line++)
  {
    EXPECT_TRUE(has_mutant_at_line("", line, "aor", "mul", "add")) << line;
    EXPECT_TRUE(has_mutant_at_line("", line, "aor", "mul", "sub")) << line;
  }

  EXPECT_TRUE(has_mutant_at_line("", 11, "uoi", "neg", "identity"));
  EXPECT_TRUE(has_mutant_at_line("", 12, "uoi", "neg", "identity"));
}


TEST_F(GenMutateCodegenTest, AmrSkipsFloatDivAndRem)
{
  const char* src =
    "primitive Ops\n"
    "  fun f32(x: F32, y: F32) =>\n"
    "    let div = x / y\n"
    "    let div_unsafe = x /~ y\n"
    "    let rem = x % y\n"
    "    let rem_unsafe = x %~ y\n"
    "  fun f64(x: F64, y: F64) =>\n"
    "    let div = x / y\n"
    "    let div_unsafe = x /~ y\n"
    "    let rem = x % y\n"
    "    let rem_unsafe = x %~ y\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Ops.f32(3, 5)\n"
    "    Ops.f64(3, 5)\n";

  set_builtin(nullptr);
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  for(size_t line : {3u, 4u, 8u, 9u})
  {
    EXPECT_EQ(count_category_at_file("", line, "amr"), 0u) << line;
    EXPECT_TRUE(has_mutant_at_line("", line, "aor", "div", "rem")) << line;
  }
  for(size_t line : {5u, 6u, 10u, 11u})
  {
    EXPECT_EQ(count_category_at_file("", line, "amr"), 0u) << line;
    EXPECT_TRUE(has_mutant_at_line("", line, "aor", "rem", "div")) << line;
  }
}


TEST_F(GenMutateCodegenTest, AmrDivAndRemOnlyInIntegerInstantiation)
{
  const char* src =
    "primitive Ops\n"
    "  fun apply[A: (Number & Real[A] val)](x: A, y: A): (A, A) =>\n"
    "    let quotient = x / y\n"
    "    (quotient, x % y)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Ops[U64](3, 5)\n"
    "    Ops[F64](3, 5)\n";

  set_builtin(nullptr);
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  for(size_t line : {3u, 4u})
  {
    auto records = site_records(line, "amr");
    ASSERT_EQ(records.size(), 1u) << line;
    auto functions = selecting_functions(records[0]->id);
    EXPECT_FALSE(functions.empty()) << line;
    for(const auto& name : functions)
      EXPECT_NE(name.find("_apply__U64_"), std::string::npos) << line
        << ": " << name;
  }
}


TEST_F(GenMutateCodegenTest, AmrSkipsSignedWrappingAdd)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 3\n"
    "    let z: I64 = 5\n"
    "    let x = y + z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("aor", "add", "sub"));
  EXPECT_TRUE(has_mutant("aor", "add", "mul"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrSkipsUnsafeSub)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y.sub_unsafe(z)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("aor", "sub", "add"));
  EXPECT_TRUE(has_mutant("aor", "sub", "mul"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrSkipsUnsafeMul)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 5\n"
    "    let x = y.mul_unsafe(z)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("aor", "mul", "add"));
  EXPECT_TRUE(has_mutant("aor", "mul", "sub"));
  EXPECT_TRUE(collect_category("amr").empty());
}


TEST_F(GenMutateCodegenTest, AmrDivUnsafeToWrapping)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y.div_unsafe(z)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("amr", "div", "div_wrapping"));
}


TEST_F(GenMutateCodegenTest, AmrRemUnsafeToWrapping)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let z: U64 = 3\n"
    "    let x = y.rem_unsafe(z)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("amr", "rem", "rem_wrapping"));
}


TEST_F(GenMutateCodegenTest, AmrShlUnsafeToWrapping)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 2\n"
    "    let x = y.shl_unsafe(z)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("amr", "shl", "shl_wrapping"));
}


TEST_F(GenMutateCodegenTest, AmrShrUnsafeToWrapping)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 12\n"
    "    let z: U64 = 2\n"
    "    let x = y.shr_unsafe(z)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("amr", "shr", "shr_wrapping"));
}


TEST_F(GenMutateCodegenTest, AmrAndSorTogether)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let z: U64 = 2\n"
    "    let x = y << z\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_SOR | MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(compile->mutate.mutant_count, 0u);
  ASSERT_TRUE(has_mutant("sor", "shl", "shr"));
  ASSERT_TRUE(has_mutant("amr", "shl", "shl_unsafe"));
}


TEST_F(GenMutateCodegenTest, AmrAndUoiTogether)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 5\n"
    "    let x = -y\n"
    "    let z = x / 2\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI | MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  EXPECT_TRUE(has_mutant("uoi", "neg", "identity"));
  EXPECT_EQ(count_category_at(4, "amr"), 0u);
  EXPECT_TRUE(has_mutant("amr", "div", "div_unsafe"));
}


TEST_F(GenMutateCodegenTest, ConstantAddNoAor)
{
  const char* src =
    "actor Main\n"                   // line 1
    "  new create(env: Env) =>\n"    // line 2
    "    let x: U64 = 3 + 2\n";     // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at(3, "aor"), 0u);
}


TEST_F(GenMutateCodegenTest, ConstantAddHasCr)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3 + 2\n";     // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(3, "cr"), 0u);
}


TEST_F(GenMutateCodegenTest, ConstantAddNoUoi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3 + 2\n";     // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at(3, "uoi"), 0u);
}


TEST_F(GenMutateCodegenTest, VariableAddHasAor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y + 1\n";     // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(4, "aor"), 0u);
}


TEST_F(GenMutateCodegenTest, NestedConstantNoAor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = (1 + 2) * 3\n";  // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at(3, "aor"), 0u);
}


TEST_F(GenMutateCodegenTest, ConstantShiftNoSor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 1 << 4\n";    // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_SOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at(3, "sor"), 0u);
}


TEST_F(GenMutateCodegenTest, ConstantBitwiseNoBor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 0xFF and 0x0F\n";  // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at(3, "bor"), 0u);
}


TEST_F(GenMutateCodegenTest, LoopOverTwoIteratorsHasNoMutant)
{
  // The source has no `and` and no `if`.
  const char* src =
    "class It\n"
    "  new create() => None\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): U8 => 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = It\n"
    "    let y = It\n"
    "    for (a, b) in (x, y) do None end\n";  // line 9

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));

  for(const char* category : {"bor", "ror", "cr", "uoi"})
    ASSERT_EQ(count_category_at(9, category), 0u) << category;
}


TEST_F(GenMutateCodegenTest, VariableCmpHasRor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3\n"          // line 3
    "    let y: Bool = x == 3\n";   // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(4, "ror"), 0u);
}


// Bool == gets only eq->ne; Bool != gets only ne->eq; Bool match pattern
// gets only eq->ne. Numeric == still gets all five replacements.
TEST_F(GenMutateCodegenTest, BoolRorSwapOnly)
{
  const char* src =
    "actor Main\n"                                       // 1
    "  new create(env: Env) =>\n"                        // 2
    "    let a: Bool = true\n"                           // 3
    "    let b: Bool = false\n"                          // 4
    "    let eq_res = a == b\n"                          // 5
    "    let ne_res = a != b\n"                          // 6
    "    let m = match a\n"                              // 7
    "    | true => U64(1)\n"                             // 8
    "    | false => U64(0)\n"                            // 9
    "    end\n"                                          // 10
    "    let x: U64 = 10\n"                              // 11
    "    let num_eq = x == U64(5)\n";                    // 12

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  // Bool ==: exactly 1 ROR record (eq->ne), no ordering variants
  ASSERT_EQ(count_category_at_file("", 5, "ror"), 1u)
    << "Bool == should have exactly 1 ROR record";
  ASSERT_TRUE(has_mutant_at_line("", 5, "ror", "eq", "ne"))
    << "Bool == must have eq->ne";
  ASSERT_FALSE(has_mutant_at_line("", 5, "ror", "eq", "lt"))
    << "Bool == must not have eq->lt";

  // Bool !=: exactly 1 ROR record (ne->eq), no ordering variants
  ASSERT_EQ(count_category_at_file("", 6, "ror"), 1u)
    << "Bool != should have exactly 1 ROR record";
  ASSERT_TRUE(has_mutant_at_line("", 6, "ror", "ne", "eq"))
    << "Bool != must have ne->eq";
  ASSERT_FALSE(has_mutant_at_line("", 6, "ror", "ne", "lt"))
    << "Bool != must not have ne->lt";

  // Bool match pattern: first case gets 1 ROR (eq->ne); last case of
  // exhaustive match gets 0 (branch result is dead — both sides continue)
  ASSERT_EQ(count_category_at_file("", 8, "ror"), 1u)
    << "Bool match | true should have exactly 1 ROR record";
  ASSERT_EQ(count_category_at_file("", 9, "ror"), 0u)
    << "Bool match | false (last case, exhaustive) should have 0 ROR records";

  // Numeric ==: still gets all 5 replacements
  ASSERT_EQ(count_category_at_file("", 12, "ror"), 5u)
    << "Numeric == should have all 5 ROR records";
  ASSERT_TRUE(has_mutant_at_line("", 12, "ror", "eq", "ne"));
  ASSERT_TRUE(has_mutant_at_line("", 12, "ror", "eq", "lt"));
  ASSERT_TRUE(has_mutant_at_line("", 12, "ror", "eq", "le"));
  ASSERT_TRUE(has_mutant_at_line("", 12, "ror", "eq", "ge"));
  ASSERT_TRUE(has_mutant_at_line("", 12, "ror", "eq", "gt"));
}


TEST_F(GenMutateCodegenTest, ExhaustiveMatchLastCaseSuppressed)
{
  // Last case of an exhaustive match with no else has a dead branch —
  // both sides continue to the same block. Mutating the pattern comparison
  // is pointless. Earlier cases and matches with else should still mutate.
  const char* src =
    "actor Main\n"                                        // 1
    "  new create(env: Env) =>\n"                         // 2
    "    _bool(true)\n"                                   // 3
    "    _numelse(U8(1))\n"                               // 4
    "    _tup(true, false)\n"                             // 5
    "\n"                                                  // 6
    "  fun _bool(b: Bool): String =>\n"                   // 7
    "    match \\exhaustive\\ b\n"                        // 8
    "    | true => \"T\"\n"                               // 9
    "    | false => \"F\"\n"                              // 10
    "    end\n"                                           // 11
    "\n"                                                  // 12
    "  fun _numelse(n: U8): String =>\n"                  // 13
    "    match n\n"                                       // 14
    "    | 1 => \"one\"\n"                                // 15
    "    | 2 => \"two\"\n"                                // 16
    "    else \"other\"\n"                                // 17
    "    end\n"                                           // 18
    "\n"                                                  // 19
    "  fun _tup(p: Bool, q: Bool): String =>\n"           // 20
    "    match \\exhaustive\\ (p, q)\n"                   // 21
    "    | (true, true) => \"TT\"\n"                      // 22
    "    | (true, false) => \"TF\"\n"                     // 23
    "    | (false, true) => \"FT\"\n"                     // 24
    "    | (false, false) => \"FF\"\n"                    // 25
    "    end\n";                                          // 26

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  // Bool exhaustive: | true (first case) has 1 ROR; | false (last) has 0
  ASSERT_EQ(count_category_at_file("", 9, "ror"), 1u)
    << "first Bool case should have 1 ROR";
  ASSERT_EQ(count_category_at_file("", 10, "ror"), 0u)
    << "last Bool case (exhaustive, no else) should have 0 ROR";

  // Numeric with else: both cases mutate (else provides a real fallthrough)
  ASSERT_GT(count_category_at_file("", 15, "ror"), 0u)
    << "first numeric case with else should have ROR";
  ASSERT_GT(count_category_at_file("", 16, "ror"), 0u)
    << "second numeric case with else should have ROR";

  // Tuple exhaustive: (true,true) first case — both elements mutate;
  // (false,false) last case — neither element mutates
  ASSERT_GT(count_category_at_file("", 22, "ror"), 0u)
    << "first tuple case should have ROR";
  ASSERT_EQ(count_category_at_file("", 25, "ror"), 0u)
    << "last tuple case (exhaustive, no else) should have 0 ROR";

  // Middle tuple cases: not last, so they should still mutate
  ASSERT_GT(count_category_at_file("", 23, "ror"), 0u)
    << "middle tuple case should have ROR";
  ASSERT_GT(count_category_at_file("", 24, "ror"), 0u)
    << "second-to-last tuple case should have ROR";
}


TEST_F(GenMutateCodegenTest, NonExhaustiveMatchLastCaseMutates)
{
  // A non-exhaustive match with no written else gets a synthesized
  // else from the compiler, so the last case has a real fallthrough
  // target and must still be mutated.
  const char* src =
    "actor Main\n"                                           // 1
    "  new create(env: Env) =>\n"                            // 2
    "    _m(U8(1))\n"                                        // 3
    "\n"                                                     // 4
    "  fun _m(n: U8): (String | None) =>\n"                  // 5
    "    match n\n"                                           // 6
    "    | 1 => \"a\"\n"                                     // 7
    "    | 2 => \"b\"\n"                                     // 8
    "    end\n";                                             // 9

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at_file("", 7, "ror"), 0u)
    << "first case should have ROR";
  ASSERT_GT(count_category_at_file("", 8, "ror"), 0u)
    << "last case of non-exhaustive match must still have ROR";
}

TEST_F(GenMutateCodegenTest, VariableShiftHasSor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 3\n"
    "    let x: U64 = y << 4\n";    // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_SOR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(4, "sor"), 0u);
}


TEST_F(GenMutateCodegenTest, CrIndependenceAdd)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y + 5\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  auto cr_only = collect_category("cr");

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  auto cr_all = collect_category("cr");

  ASSERT_EQ(cr_only, cr_all);
}


TEST_F(GenMutateCodegenTest, CrIndependenceNested)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y + (1 + 2)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  auto cr_only = collect_category("cr");

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  auto cr_all = collect_category("cr");

  ASSERT_EQ(cr_only, cr_all);
}


TEST_F(GenMutateCodegenTest, CrIndependenceShift)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y << 4\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  auto cr_only = collect_category("cr");

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  auto cr_all = collect_category("cr");

  ASSERT_EQ(cr_only, cr_all);
}


TEST_F(GenMutateCodegenTest, CrAtShiftOperands)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 1 << 0\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "lhs", "1->0"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "0->1"));
}


TEST_F(GenMutateCodegenTest, CrAtComparison)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: Bool = y == 0\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "rhs", "0->1"));
}


TEST_F(GenMutateCodegenTest, ConstructorCallNotCrTarget)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(10) + U64(5)\n";  // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("aor", "add", "sub"));
  ASSERT_FALSE(has_mutant("cr", "lhs", "n->n+1"));
  ASSERT_FALSE(has_mutant("cr", "rhs", "n->n+1"));
}


TEST_F(GenMutateCodegenTest, AllCategoriesOnConstantExpr)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 3 + 2\n";     // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(3, "cr"), 0u);
  ASSERT_EQ(count_category_at(3, "aor"), 0u);
  ASSERT_EQ(count_category_at(3, "uoi"), 0u);
}


TEST_F(GenMutateCodegenTest, IndependenceMultiCategory)
{
  const char* src =
    "actor Main\n"                                   // line 1
    "  new create(env: Env) =>\n"                    // line 2
    "    let y: U64 = 10\n"                          // line 3
    "    let a: U64 = y + 5\n"                       // line 4  add
    "    let b: U64 = y * 3\n"                       // line 5  mul
    "    let c: U64 = y / 2\n"                        // line 6  div
    "    let d: U64 = y % 3\n"                       // line 7  rem
    "    let e: U64 = y << 2\n"                      // line 8  shl
    "    let f: U64 = y >> 1\n"                      // line 9  shr
    "    let g: U64 = y and 0xFF\n"                  // line 10 and
    "    let h: U64 = y or 1\n"                      // line 11 or
    "    let i: U64 = y xor 7\n"                     // line 12 xor
    "    let j: Bool = y == 0\n"                     // line 13 eq
    "    let k: Bool = y > 5\n"                      // line 14 gt
    "    let l: U64 = (1 + 2) * 3\n"                // line 15 nested
    "    let m: U64 = ((1 + 2) + 3) * 4\n"          // line 16 nested
    "    let n: U64 = ((1 + 2) + (3 + 4)) * 5\n"   // line 17 nested
    "    let o: U64 = (1 << 2) * 3\n"               // line 18 shift nested
    "    let p: U64 = (1 xor 2) * 3\n"              // line 19 xor nested
    "    let q: U64 = (5 and 3) * 2\n"              // line 20 and nested
    "    let r: U64 = (not 0x20) * 2\n";            // line 21 not nested

  const char* categories[] = {"aor", "bor", "ror", "sor", "uoi", "cr", "amr"};
  size_t cat_count = sizeof(categories) / sizeof(categories[0]);

  uint32_t cat_flags[] = {
    MUTATE_OP_AOR, MUTATE_OP_BOR, MUTATE_OP_ROR, MUTATE_OP_SOR,
    MUTATE_OP_UOI, MUTATE_OP_CR, MUTATE_OP_AMR
  };

  for(size_t ci = 0; ci < cat_count; ci++)
  {
    opt.mutate = true;
    opt.mutate_operators = cat_flags[ci];
    DO(test_compile(src, "ir"));
    auto alone = collect_category(categories[ci]);

    opt.mutate_operators = MUTATE_OP_ALL;
    DO(test_compile(src, "ir"));
    auto with_all = collect_category(categories[ci]);

    ASSERT_EQ(alone, with_all)
      << "Category " << categories[ci] << " differs alone vs all-operators";
  }
}


TEST_F(GenMutateCodegenTest, IndependenceCrPlusSingleCategory)
{
  const char* src =
    "actor Main\n"                                           // line 1
    "  new create(env: Env) =>\n"                            // line 2
    "    let y: U64 = 10\n"                                  // line 3
    "    let a: U64 = y + 5\n"                               // line 4: add
    "    let b: U64 = y * 3\n"                               // line 5: mul
    "    let c: U64 = y / 2\n"                               // line 6: div
    "    let d: U64 = y % 3\n"                               // line 7: rem
    "    let e: U64 = y << 2\n"                              // line 8: shl
    "    let f: U64 = y >> 1\n"                              // line 9: shr
    "    let g: U64 = y and 0xFF\n"                          // line 10: and
    "    let h: U64 = y or 1\n"                              // line 11: or
    "    let i: U64 = y xor 7\n"                             // line 12: xor
    "    let j: Bool = y == 0\n"                             // line 13: eq
    "    let k: Bool = y > 5\n"                              // line 14: gt
    "    let l: U64 = (1 + 2) * 3\n"                        // line 15: nested
    "    let m: U64 = ((1 + 2) + 3) * 4\n"                  // line 16: nested
    "    let n: U64 = ((1 + 2) + (3 + 4)) * 5\n"           // line 17: nested
    "    let o: U64 = (1 << 2) * 3\n"                       // line 18: shift nested
    "    let p: U64 = (1 xor 2) * 3\n"                      // line 19: xor nested
    "    let q: U64 = (5 and 3) * 2\n"                      // line 20: and nested
    "    let r: U64 = (not 0x20) * 2\n"                     // line 21: not nested
    "    let x: I64 = 10\n"                                  // line 22
    "    let s: I64 = (-(1 + 2)) * 3\n"                     // line 23: neg
    "    let t: I64 = 100 / 3\n"                             // line 24: safe div
    "    let u: I64 = if not true then x + 5 else x + 7 end\n" // line 25
    "    let v: I64 = -0x8000000000000000 / -1\n"            // line 26: min/-1
    "    let w: I64 = -0x8000000000000000 % -1\n";           // line 27: min/-1 rem

  const char* categories[] = {"aor", "bor", "ror", "sor", "uoi", "amr"};
  uint32_t cat_flags[] = {
    MUTATE_OP_AOR, MUTATE_OP_BOR, MUTATE_OP_ROR, MUTATE_OP_SOR,
    MUTATE_OP_UOI, MUTATE_OP_AMR
  };
  size_t cat_count = sizeof(categories) / sizeof(categories[0]);

  for(size_t ci = 0; ci < cat_count; ci++)
  {
    opt.mutate = true;
    opt.mutate_operators = cat_flags[ci];
    DO(test_compile(src, "ir"));
    auto alone = collect_category(categories[ci]);

    opt.mutate_operators = cat_flags[ci] | MUTATE_OP_CR;
    DO(test_compile(src, "ir"));
    auto with_cr = collect_category(categories[ci]);

    ASSERT_EQ(alone, with_cr)
      << "Category " << categories[ci] << " differs alone vs with cr";
  }
}


TEST_F(GenMutateCodegenTest, IndependenceNestedDivFloat)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let a: U64 = (10 / 2) * 3\n"                // line 4
    "    let x: F64 = F64(1.0)\n"                     // line 5
    "    let b: F64 = (10.0 / 4.0) * 2.0\n";         // line 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  // (10 / 2) * 3: safe integer div produces a phi (no shadow), so the *
  // has a non-constant operand and AOR fires there.
  ASSERT_GT(count_category_at(4, "aor"), 0u);

  // (10.0 / 4.0) * 2.0: float div produces constant shadow, no AOR at *
  ASSERT_EQ(count_category_at(6, "aor"), 0u);

  // With cr, same: integer div still non-constant, float div still constant
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  ASSERT_GT(count_category_at(4, "aor"), 0u);
  ASSERT_EQ(count_category_at(6, "aor"), 0u);
}


TEST_F(GenMutateCodegenTest, IndependenceNegBranchConditional)
{
  // Nesting: neg of a sum, safe div, branch with constant guard.
  // Each non-CR category's set must be identical with and without CR.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I64 = 10\n"
    "    let a: I64 = (-(1 + 2)) * 3\n"                      // line 4: neg, add, mul
    "    let b: I64 = 100 / 3\n"                              // line 5: safe div
    "    let c: I64 = if not true then x + 5 else x + 7 end\n" // line 6
    "    let d: I64 = x / b\n";                               // line 7

  const char* categories[] = {"aor", "ror", "uoi", "amr"};
  uint32_t cat_flags[] = {
    MUTATE_OP_AOR, MUTATE_OP_ROR, MUTATE_OP_UOI, MUTATE_OP_AMR
  };
  size_t cat_count = sizeof(categories) / sizeof(categories[0]);

  for(size_t ci = 0; ci < cat_count; ci++)
  {
    opt.mutate = true;
    opt.mutate_operators = cat_flags[ci];
    DO(test_compile(src, "ir"));
    auto alone = collect_category(categories[ci]);
    if(cat_flags[ci] == MUTATE_OP_AMR)
      EXPECT_TRUE(has_mutant_at_line("", 7, "amr", "div", "div_unsafe"));

    opt.mutate_operators = cat_flags[ci] | MUTATE_OP_CR;
    DO(test_compile(src, "ir"));
    auto with_cr = collect_category(categories[ci]);

    ASSERT_EQ(alone, with_cr)
      << "Category " << categories[ci] << " differs alone vs with cr";
  }
}


TEST_F(GenMutateCodegenTest, ShortCircuitConstFoldLeftSuppressesUoi)
{
  // not (false and (x > 0)): left is constant false, so the and
  // constant-folds. The outer not has a constant operand, so no UOI.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 10\n"
    "    let r: Bool = not (false and (x > 0))\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  // No UOI at the outer not: the operand is constant (false and ... = false)
  bool has_uoi_not = false;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "uoi") == 0 &&
       strcmp(r->original, "not") == 0)
      has_uoi_not = true;
  }
  ASSERT_FALSE(has_uoi_not);
}


TEST_F(GenMutateCodegenTest, ShortCircuitVariableAllowsUoi)
{
  // not ((x > 0) and (x < 100)): both sides are variable, so
  // the result is non-constant and UOI fires on the outer not.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 10\n"
    "    let r: Bool = not ((x > 0) and (x < 100))\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  bool has_uoi_not = false;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "uoi") == 0 &&
       strcmp(r->original, "not") == 0)
      has_uoi_not = true;
  }
  ASSERT_TRUE(has_uoi_not);
}


TEST_F(GenMutateCodegenTest, ShortCircuitConstFoldRightSuppressesUoi)
{
  // not ((x > 0) and false): right is constant false.
  // The right-constant optimization at the phi returns false directly,
  // so the outer not has a constant operand and UOI does not fire.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 10\n"
    "    let r: Bool = not ((x > 0) and false)\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  bool has_uoi_not = false;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "uoi") == 0 &&
       strcmp(r->original, "not") == 0)
      has_uoi_not = true;
  }
  ASSERT_FALSE(has_uoi_not);
}


TEST_F(GenMutateCodegenTest, NotTrueNoUoi)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Bool = not true\n";  // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at(3, "uoi"), 0u);
}


TEST_F(GenMutateCodegenTest, NegOneLiteral)
{
  // -1: no UOI identity, one CR (1->0)
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 10\n"
    "    let x: I64 = y + -1\n";  // line 4, neg on line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "operand", "1->0"));
}


TEST_F(GenMutateCodegenTest, NegOneLiteralNoUoiIdentity)
{
  // -1: the operand of neg is constant 1, so no UOI identity at neg
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 10\n"
    "    let x: I64 = y + -1\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  // UOI insertion on the add result (y is variable) should exist
  ASSERT_TRUE(has_mutant_at(4, 20, "uoi", "result", "neg"));
  // No UOI identity at the neg site (constant operand 1)
  ASSERT_FALSE(has_mutant_at(4, 24, "uoi", "neg", "identity"));
}


TEST_F(GenMutateCodegenTest, NegFloatCr)
{
  // -2.5: CR records x->-x
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: F64 = F64(1.0)\n"
    "    let x: F64 = y + -2.5\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "operand", "x->-x"));
}


TEST_F(GenMutateCodegenTest, ConstantShiftCrOnly)
{
  // 1 << 4: no SOR, but CR on both literals
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y and (1 << 4)\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_SOR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at(4, "sor"), 0u);
  ASSERT_GT(count_category_at(4, "cr"), 0u);
}


TEST_F(GenMutateCodegenTest, NestedConstantAcrossBuilds)
{
  // (1 + 2) * 3: no AOR at * in both aor and aor+cr builds
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y + ((1 + 2) * 3)\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  auto aor_alone = collect_category("aor");

  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  auto aor_with_cr = collect_category("aor");

  ASSERT_EQ(aor_alone, aor_with_cr);
}


TEST_F(GenMutateCodegenTest, ShiftCheckViaShadow)
{
  // x << (32 + 40) on U64 is a compile error — sum is 72, exceeds 64-bit width
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y << (32 + 40)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ALL;
  const char* errs[] = {"shift amount must be less than the type's width", NULL};
  DO(test_expected_errors(src, "ir", errs));
}


TEST_F(GenMutateCodegenTest, ShiftCheckViaShadowCrOnly)
{
  // Same compile error with cr only — shadow detects the constant
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y << (32 + 40)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  const char* errs[] = {"shift amount must be less than the type's width", NULL};
  DO(test_expected_errors(src, "ir", errs));
}


TEST_F(GenMutateCodegenTest, SafeSignedDivremShadowValidIr)
{
  // Safe signed divrem with constant operands produces valid IR
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 10\n"
    "    let a: I64 = y + (10 / 3)\n"     // line 4 safe signed div
    "    let b: I64 = y + (10 % 3)\n";    // line 5 safe signed rem

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(4, "cr"), 0u);
  ASSERT_GT(count_category_at(5, "cr"), 0u);
}


TEST_F(GenMutateCodegenTest, CrCharLiteral)
{
  // Character literal: c == 'a' records n->n+1 and n->n-1
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: U64 = 10\n"
    "    let x: Bool = c == 'a'\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, ComputedValueNotCrTargetAnd)
{
  // x and (1 << 4): no CR at the and (1<<4 is computed)
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y and (1 << 4)\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  // CR at the shift (line 4) for lhs=1 and rhs=4, but not at the and
  ASSERT_TRUE(has_mutant("cr", "lhs", "1->0"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));

  // No CR with original "rhs" at the and since (1<<4) is computed
  ASSERT_FALSE(has_mutant_at(4, 25, "cr", "rhs", "n->n+1"));
}


TEST_F(GenMutateCodegenTest, ComputedValueNotCrTargetAdd)
{
  // x + (2 * 4): no CR at the outer +
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y + (2 * 4)\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  // CR at the mul for 2 and 4, but not at the + for the computed result
  ASSERT_TRUE(has_mutant("cr", "lhs", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));
}


TEST_F(GenMutateCodegenTest, CrShiftWidth1Amount)
{
  // Shift by width-1 (63 on U64): records n->n-1 but not n->n+1
  // because n+1 (64) >= width and is silently dropped
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y << 63\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n-1"));
  ASSERT_FALSE(has_mutant("cr", "rhs", "n->n+1"));
}


TEST_F(GenMutateCodegenTest, CrComparisonOperands)
{
  // x == 0 records 0->1 (rhs); x > 5 records n->n+1 and n->n-1
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let a: Bool = y == 0\n"   // line 4
    "    let b: Bool = y > 5\n";   // line 5

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(4, "cr"), 0u);
  ASSERT_TRUE(has_mutant("cr", "rhs", "0->1"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, CrNegOperand)
{
  // -1: records 1->0 at the neg site, no CR at the outer +
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 10\n"
    "    let x: I64 = y + -1\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "operand", "1->0"));
}


TEST_F(GenMutateCodegenTest, CrNegTwoOperand)
{
  // -2: records n->n+1 and n->n-1 at the neg site
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 10\n"
    "    let x: I64 = y + -2\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "operand", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "operand", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, CrNotOperand)
{
  // x and not 0x20: CR at the not site, none at the and
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y and (not 0x20)\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "operand", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "operand", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, CrWideLiteralU128)
{
  // U128 literal above 2^64: records n->n+1 and n->n-1, not 0->1
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U128 = U128(1)\n"
    "    let x: U128 = y + 0x1_0000_0000_0000_0000\n";  // line 4, 2^64

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n-1"));
  ASSERT_FALSE(has_mutant("cr", "rhs", "0->1"));
}


TEST_F(GenMutateCodegenTest, CrWrapU8)
{
  // U8 255 + n->n+1 wraps to 0
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U8 = U8(1)\n"
    "    let x: U8 = y + 255\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n+1"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "n->n-1"));
}


TEST_F(GenMutateCodegenTest, CrIntLiteralInFloatContext)
{
  // Integer literal 2 in F64 context records float variants (x->-x)
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: F64 = F64(1.0)\n"
    "    let x: F64 = y + 2\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "rhs", "x->-x"));
}


TEST_F(GenMutateCodegenTest, CrIndependenceDiv)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y / 5\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  auto cr_only = collect_category("cr");

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  auto cr_all = collect_category("cr");

  ASSERT_EQ(cr_only, cr_all);
}


TEST_F(GenMutateCodegenTest, CrIndependenceCmp)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let a: Bool = y == 0\n"
    "    let b: Bool = y > 5\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  auto cr_only = collect_category("cr");

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  auto cr_all = collect_category("cr");

  ASSERT_EQ(cr_only, cr_all);
}


TEST_F(GenMutateCodegenTest, CrIndependenceNeg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I64 = 10\n"
    "    let x: I64 = y + -2\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  auto cr_only = collect_category("cr");

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  auto cr_all = collect_category("cr");

  ASSERT_EQ(cr_only, cr_all);
}


TEST_F(GenMutateCodegenTest, CrIndependenceNot)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y and (not 0x20)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  auto cr_only = collect_category("cr");

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  auto cr_all = collect_category("cr");

  ASSERT_EQ(cr_only, cr_all);
}


TEST_F(GenMutateCodegenTest, CrDivByOneLiteral)
{
  // x div 1: records CR on the 1 (1->0, 1->n+1 which is 2)
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y / 1\n";    // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at(4, "cr"), 0u);
}


TEST_F(GenMutateCodegenTest, SafeDivremNonPathologicalNoShadow)
{
  // Safe integer div/rem with non-pathological constant operands produces
  // no shadow (the result is a phi node). Downstream operators must still
  // get their mutations.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I64 = 100 / 3\n"                            // line 3: safe div
    "    let y: I64 = x * 2\n"                               // line 4
    "    let a: I64 = (10 % 3) + 3\n"                        // line 5: safe rem
    "    let b: I64 = (100 / 3) % 2\n"                       // line 6
    "    let c: I64 = (10 % 3) / 2\n";                       // line 7

  // AOR only: safe divrem has no shadow, so * on line 4 has AOR
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  ASSERT_GT(count_category_at(4, "aor"), 0u);

  // AOR+CR: same
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  ASSERT_GT(count_category_at(4, "aor"), 0u);

  // AMR only vs AMR+CR: should match
  opt.mutate_operators = MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));
  EXPECT_TRUE(has_mutant_at_line("", 6, "amr", "rem", "rem_unsafe"));
  EXPECT_TRUE(has_mutant_at_line("", 7, "amr", "div", "div_unsafe"));
  EXPECT_EQ(count_category_at(6, "amr"), 1u);
  EXPECT_EQ(count_category_at(7, "amr"), 1u);
  auto amr_only = collect_category("amr");

  opt.mutate_operators = MUTATE_OP_AMR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  EXPECT_EQ(amr_only, collect_category("amr"));

  // UOI only vs UOI+CR: should match
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));
  size_t uoi_only = collect_category("uoi").size();

  opt.mutate_operators = MUTATE_OP_UOI | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  size_t uoi_plus_cr = collect_category("uoi").size();
  ASSERT_EQ(uoi_only, uoi_plus_cr);
}


TEST_F(GenMutateCodegenTest, SafeDivremMinNeg1Shadow)
{
  // min_value / -1 and min_value % -1 are the pathological cases where
  // make_divrem_inner constant-folds (returns a constant, not a phi).
  // The constant result must keep its shadow in a nested expression.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: I64 = (-9223372036854775808 / -1) * 2\n"    // line 3: min/-1 div * 2
    "    let v: I64 = (-9223372036854775808 % -1) * 3\n"    // line 4: min/-1 rem * 3
    "    let d: I64 = (-9223372036854775808 / -1) / 2\n"    // line 5
    "    let r: I64 = (-9223372036854775808 % -1) / 3\n";   // line 6

  // With a correct shadow, (-min/-1) is a known constant so the * has
  // both operands constant and AOR is suppressed.
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at(3, "aor"), 0u);
  ASSERT_EQ(count_category_at(4, "aor"), 0u);

  // AOR+CR: same suppression
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at(3, "aor"), 0u);
  ASSERT_EQ(count_category_at(4, "aor"), 0u);

  // Each non-CR category alone vs +CR: identical sets
  const char* categories[] = {"aor", "amr", "uoi"};
  uint32_t cat_flags[] = {MUTATE_OP_AOR, MUTATE_OP_AMR, MUTATE_OP_UOI};
  for(size_t ci = 0; ci < 3; ci++)
  {
    opt.mutate_operators = cat_flags[ci];
    DO(test_compile(src, "ir"));
    auto alone = collect_category(categories[ci]);
    if(cat_flags[ci] == MUTATE_OP_AMR)
    {
      EXPECT_EQ(count_category_at(5, "amr"), 0u);
      EXPECT_EQ(count_category_at(6, "amr"), 0u);
    }

    opt.mutate_operators = cat_flags[ci] | MUTATE_OP_CR;
    DO(test_compile(src, "ir"));
    auto with_cr = collect_category(categories[ci]);

    ASSERT_EQ(alone, with_cr)
      << "Category " << categories[ci] << " differs alone vs with cr";
  }
}


TEST_F(GenMutateCodegenTest, SafeDivFeedingShiftCompiles)
{
  // Safe div result feeding a shift must compile under all mutation flags.
  // Regression: the shadow said the div result was constant, causing
  // the width check to reject it at compile time (100 > 64-bit width).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 10\n"
    "    let y: U64 = x << (100 / 1)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));

  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
}


TEST_F(GenMutateCodegenTest, ConstantDivNoAorOrAmr)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 10 / 2\n"     // line 3
    "    let y: U64 = 10\n"
    "    let z: U64 = y / 2\n";     // line 5

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_AMR;
  DO(test_compile(src, "ir"));

  EXPECT_EQ(count_category_at(3, "aor"), 0u);
  EXPECT_EQ(count_category_at(3, "amr"), 0u);
  EXPECT_TRUE(has_mutant_at_line("", 5, "aor", "div", "rem"));
  EXPECT_TRUE(has_mutant_at_line("", 5, "amr", "div", "div_unsafe"));
}


TEST_F(GenMutateCodegenTest, ConstantNotNoUoi)
{
  // not 0x20: constant operand, no UOI at the not
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U64 = 10\n"
    "    let x: U64 = y and (not 0x20)\n";  // line 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  // UOI at the and (variable y) but not at the not (constant 0x20)
  // UOI on not would record "not" as original
  bool has_uoi_not_at_4 = false;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "uoi") == 0 &&
       strcmp(r->original, "not") == 0)
      has_uoi_not_at_4 = true;
  }
  ASSERT_FALSE(has_uoi_not_at_4);
}


TEST_F(GenMutateCodegenTest, CrShiftLhsOperand)
{
  // 1 << 0: check lhs CR records
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 1 << 0\n";  // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("cr", "lhs", "1->0"));
  ASSERT_TRUE(has_mutant("cr", "rhs", "0->1"));
}


TEST_F(GenMutateCodegenTest, SafeSignedRemValidIr)
{
  // Safe signed rem with constant operands produces valid IR
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: I8 = I8(10)\n"
    "    let x: I8 = y.rem(I8(-128) % -1)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_CR;
  DO(test_compile(src, "ir"));
}


TEST_F(GenMutateCodegenTest, I128DivremShadowFalseNegOne)
{
  // I128 divisor 18446744073709551615 (2^64-1) has low 64 bits all-ones,
  // which LLVMConstIntGetSExtValue truncates to -1. The full I128 value
  // is positive, so mutate_safe_divrem_shadow must return NULL. With the
  // bug: the div result incorrectly gets a shadow, suppressing AOR on the
  // downstream add. Without: no shadow, AOR fires on the add.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let z: I128 = (9223372036854775808 / 18446744073709551615)"
                        " + 1\n";                                // line 3

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  ASSERT_GT(count_category_at(3, "aor"), 0u);
}

TEST_F(GenMutateCodegenTest, ShortCircuitVerifyBaseline)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = U64(3) + U64(5)\n";

  opt.mutate = true;
  DO(test_compile(src, "ir"));
  verify_module();
}

// Table-driven test: {and, or} x left {true, false, x>0} x right
// {true, false, x<100}. BOR count is 1 iff fire, 0 otherwise.
// All code lives inside create so it's reachable; x is a local variable.
TEST_F(GenMutateCodegenTest, ShortCircuitBorFiringTable)
{
  struct row {
    const char* op;
    const char* left_expr;
    const char* right_expr;
    bool expect_fire;
  };

  // x is a local U64, so (x > U64(0)) and (x < U64(100)) produce
  // non-constant LLVM values. true/false are constant.
  row rows[] = {
    // and: left non-deciding const (true) + non-const right -> fire
    {"and", "true", "(x < U64(100))", true},
    // and: left non-deciding const + const right -> no fire
    {"and", "true", "false", false},
    {"and", "true", "true", false},
    // and: left non-const + non-const right -> fire
    {"and", "(x > U64(0))", "(x < U64(100))", true},
    // and: left non-const + non-deciding const right (true) -> fire
    {"and", "(x > U64(0))", "true", true},
    // and: left non-const + deciding const right (false) -> no fire
    {"and", "(x > U64(0))", "false", false},
    // or: left non-deciding const (false) + non-const right -> fire
    {"or", "false", "(x < U64(100))", true},
    // or: left non-deciding const + const right -> no fire
    {"or", "false", "true", false},
    {"or", "false", "false", false},
    // or: left non-const + non-const right -> fire
    {"or", "(x > U64(0))", "(x < U64(100))", true},
    // or: left non-const + non-deciding const right (false) -> fire
    {"or", "(x > U64(0))", "false", true},
    // or: left non-const + deciding const right (true) -> no fire
    {"or", "(x > U64(0))", "true", false},
  };

  for(size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
  {
    row& r = rows[i];
    char src[512];
    snprintf(src, sizeof(src),
      "actor Main\n"                              // 1
      "  new create(env: Env) =>\n"               // 2
      "    let x: U64 = 10\n"                     // 3
      "    let z = %s %s %s\n",                    // 4
      r.left_expr, r.op, r.right_expr);

    opt.mutate = true;
    opt.mutate_operators = MUTATE_OP_BOR;
    DO(test_compile(src, "ir"))
      << "row " << i << ": " << r.left_expr << " " << r.op
      << " " << r.right_expr;

    size_t bor_at_4 = count_category_at_file("", 4, "bor");
    ASSERT_EQ(bor_at_4, r.expect_fire ? 1u : 0u)
      << "row " << i << ": " << r.left_expr << " " << r.op
      << " " << r.right_expr
      << " expected fire=" << r.expect_fire
      << " got bor count=" << bor_at_4;

    // Find the site's real column (if it fired) and verify no xor
    // replacement exists there.
    if(r.expect_fire)
    {
      size_t site_col = 0;
      for(size_t j = 0; j < compile->mutate.mutant_count; j++)
      {
        mutant_record_t* m = &compile->mutate.mutants[j];
        if(m->line == 4 && strcmp(m->category, "bor") == 0)
        {
          site_col = m->column;
          break;
        }
      }
      ASSERT_GT(site_col, 0u)
        << "row " << i << ": fired but no bor record found";
      ASSERT_FALSE(has_mutant_at(4, site_col, "bor", r.op, "xor"))
        << "row " << i << ": unexpected xor replacement for " << r.op;
    }

    verify_module();

    // Also verify under ALL categories.
    opt.mutate_operators = MUTATE_OP_ALL;
    DO(test_compile(src, "ir"))
      << "row " << i << " ALL: " << r.left_expr << " " << r.op
      << " " << r.right_expr;
    size_t bor_at_4_all = count_category_at_file("", 4, "bor");
    ASSERT_EQ(bor_at_4_all, r.expect_fire ? 1u : 0u)
      << "row " << i << " ALL: bor count=" << bor_at_4_all;
    verify_module();
  }
}

// false and <expr with an operator>: right side gets no mutants.
TEST_F(GenMutateCodegenTest, ShortCircuitDecidingLeftSuppresses)
{
  const char* src =
    "actor Main\n"                                     // 1
    "  new create(env: Env) =>\n"                      // 2
    "    let x: U64 = 10\n"                            // 3
    "    let z = false and ((x + U64(1)) > U64(0))\n"; // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at_file("", 4, "bor"), 0u);
  ASSERT_EQ(count_category_at_file("", 4, "aor"), 0u);

  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at_file("", 4, "aor"), 0u);

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at_file("", 4, "bor"), 0u);
  ASSERT_EQ(count_category_at_file("", 4, "aor"), 0u);
}

// Independence: each category's record set equals alone, +bor,
// and with all categories; bor equals alone and +cr.
TEST_F(GenMutateCodegenTest, ShortCircuitCategoryIndependence)
{
  const char* src =
    "actor Main\n"                                             // 1
    "  new create(env: Env) =>\n"                              // 2
    "    let x: U64 = 10\n"                                    // 3
    "    let a = (x > U64(0)) and (x < U64(100))\n"           // 4
    "    let b = (x > U64(0)) or (x < U64(100))\n"            // 5
    "    let c = (x > U64(0)) xor (x < U64(100))\n"           // 6
    "    let d = ((x > U64(0)) and (x < U64(100)))"
      " or (x == U64(5))\n"                                   // 7
    "    let e = if (x > U64(0)) and false then\n"             // 8
    "      x + U64(1)\n"                                       // 9
    "    else\n"                                                // 10
    "      x + U64(2)\n"                                       // 11
    "    end\n"                                                 // 12
    "    let f = if (x > U64(0)) and (x < U64(100)) then\n"   // 13
    "      x + U64(1)\n"                                       // 14
    "    else\n"                                                // 15
    "      x + U64(2)\n"                                       // 16
    "    end\n"                                                 // 17
    "    let g = e + f\n";                                      // 18

  const char* categories[] = {"ror", "cr", "aor", "bor", "uoi"};

  std::map<std::string, std::set<mutant_key>> alone;
  for(const char* cat : categories)
  {
    opt.mutate = true;
    if(strcmp(cat, "ror") == 0)
      opt.mutate_operators = MUTATE_OP_ROR;
    else if(strcmp(cat, "cr") == 0)
      opt.mutate_operators = MUTATE_OP_CR;
    else if(strcmp(cat, "aor") == 0)
      opt.mutate_operators = MUTATE_OP_AOR;
    else if(strcmp(cat, "bor") == 0)
      opt.mutate_operators = MUTATE_OP_BOR;
    else if(strcmp(cat, "uoi") == 0)
      opt.mutate_operators = MUTATE_OP_UOI;
    DO(test_compile(src, "ir"));
    alone[cat] = collect_category(cat);
  }

  for(const char* cat : categories)
  {
    if(strcmp(cat, "bor") == 0) continue;
    opt.mutate = true;
    if(strcmp(cat, "ror") == 0)
      opt.mutate_operators = MUTATE_OP_ROR | MUTATE_OP_BOR;
    else if(strcmp(cat, "cr") == 0)
      opt.mutate_operators = MUTATE_OP_CR | MUTATE_OP_BOR;
    else if(strcmp(cat, "aor") == 0)
      opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_BOR;
    else if(strcmp(cat, "uoi") == 0)
      opt.mutate_operators = MUTATE_OP_UOI | MUTATE_OP_BOR;
    DO(test_compile(src, "ir"));
    auto with_bor = collect_category(cat);
    ASSERT_EQ(alone[cat], with_bor)
      << cat << " differs alone vs +bor";
  }

  {
    opt.mutate = true;
    opt.mutate_operators = MUTATE_OP_BOR | MUTATE_OP_CR;
    DO(test_compile(src, "ir"));
    auto bor_with_cr = collect_category("bor");
    ASSERT_EQ(alone["bor"], bor_with_cr) << "bor differs alone vs +cr";
  }

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  for(const char* cat : categories)
  {
    auto with_all = collect_category(cat);
    ASSERT_EQ(alone[cat], with_all) << cat << " differs alone vs all";
  }

  // Positive control: then-arm of the firing and on line 14 has AOR.
  ASSERT_GT(count_category_at_file("", 14, "aor"), 0u)
    << "positive control: no aor on firing and's then arm";

  // Zero AOR on the then-arm of (x>0) and false (line 9).
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at_file("", 9, "aor"), 0u)
    << "and-false then-arm has AOR under AOR|BOR";

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at_file("", 9, "aor"), 0u)
    << "and-false then-arm has AOR under ALL";
}

TEST_F(GenMutateCodegenTest, ShortCircuitBoolXorCodegen)
{
  const char* src =
    "actor Main\n"                                          // 1
    "  new create(env: Env) =>\n"                           // 2
    "    let x: U64 = 10\n"                                 // 3
    "    let z = (x > U64(0)) xor (x < U64(100))\n";       // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  // Find the column of the xor site.
  size_t xor_col = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "bor") == 0)
    {
      xor_col = r->column;
      break;
    }
  }
  ASSERT_GT(xor_col, 0u) << "no bor record at line 4";

  ASSERT_TRUE(has_mutant_at(4, xor_col, "bor", "xor", "and"))
    << "no xor->and at line 4";
  ASSERT_TRUE(has_mutant_at(4, xor_col, "bor", "xor", "or"))
    << "no xor->or at line 4";
  ASSERT_EQ(count_category_at_file("", 4, "bor"), 2u);

  int32_t cov = coverage_counter_at(4, xor_col, "bor");
  ASSERT_GE(cov, 0) << "could not find bor record at line 4";
  verify_module();

  // Under ALL categories.
  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));
  ASSERT_TRUE(has_mutant_at(4, xor_col, "bor", "xor", "and"));
  ASSERT_TRUE(has_mutant_at(4, xor_col, "bor", "xor", "or"));
  ASSERT_EQ(count_category_at_file("", 4, "bor"), 2u);
  verify_module();

  // true xor false: both constant, no mutants.
  const char* const_src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let z = true xor false\n";  // line 3

  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(const_src, "ir"));
  ASSERT_EQ(count_category_at_file("", 3, "bor"), 0u);
}

// Coverage timing: BOR coverage counter differs from ROR counters.
TEST_F(GenMutateCodegenTest, ShortCircuitCoverageTiming)
{
  const char* src =
    "actor Main\n"                                          // 1
    "  new create(env: Env) =>\n"                           // 2
    "    let x: U64 = 10\n"                                 // 3
    "    let z = (x > U64(0)) and (x < U64(100))\n";       // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR | MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  int32_t bor_cov = -1;
  std::set<int32_t> ror_covs;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "bor") == 0)
      bor_cov = r->coverage_counter;
    if(r->line == 4 && strcmp(r->category, "ror") == 0)
      ror_covs.insert(r->coverage_counter);
  }
  ASSERT_GE(bor_cov, 0) << "no bor record at line 4";
  ASSERT_FALSE(ror_covs.empty()) << "no ror records at line 4";
  ASSERT_EQ(ror_covs.count(bor_cov), 0u)
    << "bor and ror share a coverage counter";

  // The coverage atomicrmw must be in the same block as the condbr
  // that uses the flip condition, not in the right-side block.
  auto module = llvm::unwrap(compile->module);
  bool found_cov_in_condbr_block = false;
  for(auto& fn : *module)
  {
    if(fn.getName().find("create") == llvm::StringRef::npos)
      continue;
    for(auto& bb : fn)
    {
      for(auto& inst : bb)
      {
        if(auto* rmw = llvm::dyn_cast<llvm::AtomicRMWInst>(&inst))
        {
          if(auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(
            rmw->getPointerOperand()))
          {
            if(auto* ci = llvm::dyn_cast<llvm::ConstantInt>(
              gep->getOperand(1)))
            {
              if(ci->getSExtValue() == bor_cov)
              {
                auto* term = bb.getTerminator();
                ASSERT_NE(term, nullptr)
                  << "bor coverage block has no terminator";
                ASSERT_TRUE(llvm::isa<llvm::CondBrInst>(term))
                  << "bor coverage block ends with unconditional br";
                found_cov_in_condbr_block = true;
              }
            }
          }
        }
      }
    }
  }
  ASSERT_TRUE(found_cov_in_condbr_block)
    << "bor coverage atomicrmw not found in a condbr block";
}

// Coverage timing for Bool xor.
TEST_F(GenMutateCodegenTest, ShortCircuitBoolXorCoverageTiming)
{
  const char* src =
    "actor Main\n"                                          // 1
    "  new create(env: Env) =>\n"                           // 2
    "    let x: U64 = 10\n"                                 // 3
    "    let z = (x > U64(0)) xor (x < U64(100))\n";       // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR | MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  std::set<int32_t> bor_covs;
  std::set<int32_t> ror_covs;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "bor") == 0)
      bor_covs.insert(r->coverage_counter);
    if(r->line == 4 && strcmp(r->category, "ror") == 0)
      ror_covs.insert(r->coverage_counter);
  }
  ASSERT_EQ(bor_covs.size(), 2u);
  ASSERT_FALSE(ror_covs.empty()) << "no ror records at line 4";
  for(int32_t counter : bor_covs)
    ASSERT_EQ(ror_covs.count(counter), 0u);

  // The coverage atomicrmw must be in the left-exit block (which ends
  // with a condbr on the enter condition), not in the right-side block.
  auto module = llvm::unwrap(compile->module);
  std::set<int32_t> covered;
  llvm::BasicBlock* coverage_block = nullptr;
  for(auto& fn : *module)
  {
    if(fn.getName().find("create") == llvm::StringRef::npos)
      continue;
    for(auto& bb : fn)
    {
      for(auto& inst : bb)
      {
        if(auto* rmw = llvm::dyn_cast<llvm::AtomicRMWInst>(&inst))
        {
          if(auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(
            rmw->getPointerOperand()))
          {
            if(auto* ci = llvm::dyn_cast<llvm::ConstantInt>(
              gep->getOperand(1)))
            {
              if(bor_covs.count((int32_t)ci->getSExtValue()) != 0)
              {
                auto* term = bb.getTerminator();
                ASSERT_NE(term, nullptr)
                  << "xor bor coverage block has no terminator";
                ASSERT_TRUE(llvm::isa<llvm::CondBrInst>(term))
                  << "xor bor coverage block ends with unconditional br";
                auto* branch = llvm::cast<llvm::CondBrInst>(term);
                EXPECT_TRUE(branch->getSuccessor(0)->getName()
                  .starts_with("xor_right"));
                if(coverage_block != nullptr)
                  EXPECT_EQ(coverage_block, &bb);
                coverage_block = &bb;
                EXPECT_TRUE(covered.insert(
                  (int32_t)ci->getSExtValue()).second);
              }
            }
          }
        }
      }
    }
  }
  EXPECT_EQ(covered, bor_covs);
}

TEST_F(GenMutateCodegenTest, ExplicitBoolOpXorUsesNonShortCircuitBor)
{
  const char* src =
    "actor Main\n"                                           // 1
    "  new create(env: Env) =>\n"                            // 2
    "    let x: U64 = 10\n"                                  // 3
    "    let z = (x > U64(0)).op_xor(x < U64(100))\n";       // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  size_t bor_count = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "bor") == 0 &&
      strcmp(r->original, "xor") == 0)
      bor_count++;
  }
  ASSERT_EQ(bor_count, 2u);

  auto module = llvm::unwrap(compile->module);
  bool found = false;
  for(auto& fn : *module)
  {
    if(fn.getName().find("create") == llvm::StringRef::npos)
      continue;
    found = true;
    for(auto& bb : fn)
      EXPECT_FALSE(bb.getName().starts_with("xor_right"));
  }
  ASSERT_TRUE(found);
}

TEST_F(GenMutateCodegenTest, GenericBoolXorUsesNonShortCircuitBor)
{
  const char* src =
    "interface val _HasXor[A]\n"
    "  fun box op_xor(y: A): Bool\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U64 = 10\n"
    "    let z = run[Bool](x > U64(0), x < U64(100))\n"
    "    let _ = z\n"
    "  fun run[T: _HasXor[Bool]](a: T, b: Bool): Bool =>\n"
    "    a xor b\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  size_t bor_count = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 9 && strcmp(r->category, "bor") == 0 &&
      strcmp(r->original, "xor") == 0)
      bor_count++;
  }
  ASSERT_EQ(bor_count, 2u);

  auto module = llvm::unwrap(compile->module);
  bool found = false;
  for(auto& fn : *module)
  {
    if(fn.getName().find("run") == llvm::StringRef::npos)
      continue;
    found = true;
    for(auto& bb : fn)
      EXPECT_FALSE(bb.getName().starts_with("xor_right"));
  }
  ASSERT_TRUE(found);
}

TEST_F(GenMutateCodegenTest, ShortCircuitAndOrXorWithJumpingRhsCompilesWithBor)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let _ = run_and_dyn[U64](true)\n"
    "    let _ = run_and_const[U64]()\n"
    "    let _ = run_or_dyn[U64](false)\n"
    "    let _ = run_or_const[U64]()\n"
    "    let _ = run_xor[U64](true)\n"
    "  fun run_and_dyn[A](flag: Bool): Bool =>\n"
    "    flag and (iftype A <: U64 then return true else false end)\n"
    "  fun run_and_const[A](): Bool =>\n"
    "    true and (iftype A <: U64 then return true else false end)\n"
    "  fun run_or_dyn[A](flag: Bool): Bool =>\n"
    "    flag or (iftype A <: U64 then return true else false end)\n"
    "  fun run_or_const[A](): Bool =>\n"
    "    false or (iftype A <: U64 then return true else false end)\n"
    "  fun run_xor[A](flag: Bool): Bool =>\n"
    "    flag xor (iftype A <: U64 then return true else false end)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));
}

TEST_F(GenMutateCodegenTest, ShortCircuitBoolXorSkipsBorWithAssignmentInRight)
{
  const char* src =
    "actor Main\n"                                            // 1
    "  new create(env: Env) =>\n"                             // 2
    "    let _ = run(U64(10))\n"                              // 3
    "  fun run(a: U64): U64 =>\n"                             // 4
    "    var x: U64\n"                                        // 5
    "    let b = a > U64(0)\n"                                // 6
    "    if b xor (x = a + U64(1); x > U64(0)) then\n"        // 7
    "      x\n"                                               // 8
    "    else\n"                                              // 9
    "      x\n"                                               // 10
    "    end\n";                                              // 11

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 7, "bor"), 0u)
    << "BOR must not be emitted when xor right side assigns a variable";
  verify_module();

  auto module = llvm::unwrap(compile->module);
  bool found = false;
  for(auto& fn : *module)
  {
    if(fn.getName().find("run") == llvm::StringRef::npos)
      continue;
    found = true;
    for(auto& bb : fn)
      EXPECT_FALSE(bb.getName().starts_with("xor_right"));
  }
  ASSERT_TRUE(found);

  opt.mutate_operators = MUTATE_OP_ALL;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 7, "bor"), 0u);
  ASSERT_GT(count_category_at_file("", 7, "aor"), 0u);
  ASSERT_GT(count_category_at_file("", 7, "ror"), 0u);
  verify_module();
}

TEST_F(GenMutateCodegenTest, ShortCircuitBoolXorSkipsBorWithFieldInitInRight)
{
  const char* src =
    "class Holder\n"                                          // 1
    "  let _f: U64\n"                                         // 2
    "  new create(b: Bool) =>\n"                              // 3
    "    if b xor (_f = U64(42); true) then None end\n"       // 4
    "actor Main\n"                                            // 5
    "  new create(env: Env) =>\n"                             // 6
    "    let _ = Holder(true)\n";                             // 7

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 4, "bor"), 0u)
    << "BOR must not be emitted when xor right side initializes a field";
  verify_module();
}

TEST_F(GenMutateCodegenTest,
  ShortCircuitBoolXorSkipsBorWithConsumedRestoreInRight)
{
  const char* src =
    "class Item\n"                                            // 1
    "actor Main\n"                                            // 2
    "  new create(env: Env) =>\n"                             // 3
    "    let _ = run(true)\n"                                 // 4
    "  fun run(b: Bool): Item iso^ =>\n"                      // 5
    "    var item: Item iso = recover Item end\n"             // 6
    "    let moved: Item iso = consume item\n"                // 7
    "    let _ = consume moved\n"                             // 8
    "    if b xor (item = recover Item end; true) then\n"     // 9
    "      consume item\n"                                    // 10
    "    else\n"                                              // 11
    "      consume item\n"                                    // 12
    "    end\n";                                              // 13

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 9, "bor"), 0u)
    << "BOR must not be emitted when xor right side restores a consumed local";
  verify_module();
}

TEST_F(GenMutateCodegenTest,
  ShortCircuitBoolXorSkipsBorWithNestedAssignmentInRight)
{
  const char* src =
    "actor Main\n"                                            // 1
    "  new create(env: Env) =>\n"                             // 2
    "    let _ = run(true, false)\n"                          // 3
    "  fun run(b: Bool, c: Bool): U64 =>\n"                   // 4
    "    var x: U64\n"                                        // 5
    "    let z = b xor (if c then x = U64(1) else x = U64(2) end; true)\n" // 6
    "    let _ = z\n"                                         // 7
    "    x\n";                                                // 8

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 6, "bor"), 0u)
    << "BOR must not be emitted when xor right side assigns inside if";
  verify_module();
}

TEST_F(GenMutateCodegenTest,
  ShortCircuitBoolXorKeepsBorWithPlainSideEffectInRight)
{
  const char* src =
    "class Flag\n"                                            // 1
    "  var _n: U64 = 0\n"                                     // 2
    "  fun ref check(): Bool =>\n"                            // 3
    "    _n = _n + U64(1)\n"                                  // 4
    "    _n > U64(0)\n"                                       // 5
    "actor Main\n"                                            // 6
    "  new create(env: Env) =>\n"                             // 7
    "    let _ = run(true)\n"                                 // 8
    "  fun run(b: Bool): Bool =>\n"                           // 9
    "    let f = Flag\n"                                      // 10
    "    b xor f.check()\n";                                  // 11

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 11, "bor"), 2u)
    << "BOR should still be emitted when xor right side has no definitions";
  verify_module();

  auto module = llvm::unwrap(compile->module);
  bool found_xor_right = false;
  for(auto& fn : *module)
  {
    if(fn.getName().find("run") == llvm::StringRef::npos)
      continue;
    for(auto& bb : fn)
    {
      if(bb.getName().starts_with("xor_right"))
        found_xor_right = true;
    }
  }
  ASSERT_TRUE(found_xor_right);
}

TEST_F(GenMutateCodegenTest, ShortCircuitBoolXorKeepsBorWithAssignmentInLeft)
{
  const char* src =
    "actor Main\n"                                            // 1
    "  new create(env: Env) =>\n"                             // 2
    "    let _ = run(true)\n"                                 // 3
    "  fun run(b: Bool): U64 =>\n"                            // 4
    "    var x: U64\n"                                        // 5
    "    let z = (x = U64(1); x > U64(0)) xor b\n"            // 6
    "    let _ = z\n"                                         // 7
    "    x\n";                                                // 8

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 6, "bor"), 2u)
    << "BOR should be emitted when only xor left side assigns a variable";
  verify_module();

  auto module = llvm::unwrap(compile->module);
  bool found_xor_right = false;
  for(auto& fn : *module)
  {
    if(fn.getName().find("run") == llvm::StringRef::npos)
      continue;
    for(auto& bb : fn)
    {
      if(bb.getName().starts_with("xor_right"))
        found_xor_right = true;
    }
  }
  ASSERT_TRUE(found_xor_right);
}

TEST_F(GenMutateCodegenTest,
  ShortCircuitBoolXorAndVcrKeepMutantsWithCopiedDefault)
{
  const char* src =
    "actor Main\n"                                            // 1
    "  new create(env: Env) =>\n"                             // 2
    "    let _ = run(true)\n"                                 // 3
    "  fun check(x: U64 = (let t = U64(1); t)): Bool =>\n"    // 4
    "    x > U64(0)\n"                                        // 5
    "  fun noop(x: U64 = (let t = U64(1); t)) =>\n"           // 6
    "    None\n"                                              // 7
    "  fun run(b: Bool): Bool =>\n"                           // 8
    "    noop()\n"                                            // 9
    "    b xor check()\n";                                    // 10

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR | MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 9, "vcr"), 1u)
    << "VCR should ignore definitions inside copied callee defaults";
  ASSERT_EQ(count_category_at_file("", 10, "bor"), 2u)
    << "BOR should ignore definitions inside copied callee defaults";
  verify_module();
}

TEST_F(GenMutateCodegenTest,
  ExplicitAndGenericBoolXorKeepBorWithAssignmentInRight)
{
  const char* src =
    "interface val _HasXor[A]\n"                              // 1
    "  fun box op_xor(y: A): Bool\n"                          // 2
    "actor Main\n"                                            // 3
    "  new create(env: Env) =>\n"                             // 4
    "    let _ = run_explicit(true)\n"                        // 5
    "    let _ = run_generic[Bool](true)\n"                   // 6
    "  fun run_explicit(b: Bool): U64 =>\n"                   // 7
    "    var x: U64\n"                                        // 8
    "    let _ = b.op_xor((x = U64(1); true))\n"              // 9
    "    x\n"                                                 // 10
    "  fun run_generic[T: _HasXor[Bool]](a: T): U64 =>\n"     // 11
    "    var x: U64\n"                                        // 12
    "    let _ = a xor (x = U64(2); true)\n"                  // 13
    "    x\n";                                                // 14

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 9, "bor"), 2u)
    << "explicit op_xor does not short-circuit and should keep BOR";
  ASSERT_EQ(count_category_at_file("", 13, "bor"), 2u)
    << "non-Bool-constrained generic xor does not short-circuit and keeps BOR";
  verify_module();

  auto module = llvm::unwrap(compile->module);
  bool found_explicit = false;
  bool found_generic = false;
  for(auto& fn : *module)
  {
    bool is_explicit =
      fn.getName().find("run_explicit") != llvm::StringRef::npos;
    bool is_generic =
      fn.getName().find("run_generic") != llvm::StringRef::npos;
    if(!is_explicit && !is_generic)
      continue;
    if(is_explicit)
      found_explicit = true;
    if(is_generic)
      found_generic = true;
    for(auto& bb : fn)
      EXPECT_FALSE(bb.getName().starts_with("xor_right"));
  }
  ASSERT_TRUE(found_explicit);
  ASSERT_TRUE(found_generic);
}

// Nested sites get distinct ids and columns.
TEST_F(GenMutateCodegenTest, ShortCircuitNestedDistinctIds)
{
  const char* src =
    "actor Main\n"                                             // 1
    "  new create(env: Env) =>\n"                              // 2
    "    let x: U64 = 10\n"                                    // 3
    "    let z = ((x > U64(0)) and (x < U64(100)))"
      " or (x == U64(5))\n";                                  // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));

  size_t bor_count = count_category_at_file("", 4, "bor");
  ASSERT_GE(bor_count, 2u)
    << "nested and/or should produce distinct BOR sites";

  std::set<int32_t> ids;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "bor") == 0)
      ids.insert(r->id);
  }
  ASSERT_GE(ids.size(), 2u) << "nested sites should have distinct ids";
}

// \nomutate\ suppresses BOR at the site.
TEST_F(GenMutateCodegenTest, ShortCircuitNomutate)
{
  const char* src =
    "actor Main\n"                                          // 1
    "  new \\nomutate\\ create(env: Env) =>\n"             // 2
    "    let x: U64 = 10\n"                                 // 3
    "    let z = (x > U64(0)) and (x < U64(100))\n";       // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at_file("", 4, "bor"), 0u);
}

// --mutate-scope line range that excludes the site suppresses it.
TEST_F(GenMutateCodegenTest, ShortCircuitScopeFilter)
{
  const char* src =
    "actor Main\n"                                          // 1
    "  new create(env: Env) =>\n"                           // 2
    "    let x: U64 = 10\n"                                 // 3
    "    let z = (x > U64(0)) and (x < U64(100))\n";       // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;

  size_t alloc_size = sizeof(mutate_scope_t);
  mutate_scope_t* scopes =
    (mutate_scope_t*)ponyint_pool_alloc_size(alloc_size);
  char* file = (char*)ponyint_pool_alloc_size(1);
  file[0] = '\0';
  scopes[0].file = file;
  scopes[0].start_line = 1;
  scopes[0].end_line = 3;
  opt.mutate_scope_count = 1;
  opt.mutate_scopes = scopes;
  DO(test_compile(src, "ir"));
  ASSERT_EQ(count_category_at_file("", 4, "bor"), 0u);

  scopes = (mutate_scope_t*)ponyint_pool_alloc_size(alloc_size);
  file = (char*)ponyint_pool_alloc_size(1);
  file[0] = '\0';
  scopes[0].file = file;
  scopes[0].start_line = 1;
  scopes[0].end_line = 4;
  opt.mutate_scopes = scopes;
  DO(test_compile(src, "ir"));
  ASSERT_GT(count_category_at_file("", 4, "bor"), 0u);
}

// IR inspection: branch condition is xor(l_value, icmp eq sel id).
TEST_F(GenMutateCodegenTest, ShortCircuitIrShape)
{
  const char* src =
    "actor Main\n"                                          // 1
    "  new create(env: Env) =>\n"                           // 2
    "    let x: U64 = 10\n"                                 // 3
    "    let z = (x > U64(0)) and (x < U64(100))\n";       // 4

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));
  ASSERT_GT(count_category_at_file("", 4, "bor"), 0u);

  int32_t bor_id = -1;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "bor") == 0)
    {
      bor_id = r->id;
      break;
    }
  }
  ASSERT_GE(bor_id, 0);

  auto module = llvm::unwrap(compile->module);
  bool found_xor = false;
  for(auto& fn : *module)
  {
    if(fn.getName().find("create") == llvm::StringRef::npos)
      continue;
    for(auto& bb : fn)
    {
      for(auto& inst : bb)
      {
        if(auto* xor_inst = llvm::dyn_cast<llvm::BinaryOperator>(&inst))
        {
          if(xor_inst->getOpcode() != llvm::Instruction::Xor)
            continue;
          for(unsigned op = 0; op < 2; op++)
          {
            if(auto* icmp = llvm::dyn_cast<llvm::ICmpInst>(
              xor_inst->getOperand(op)))
            {
              if(icmp->getPredicate() != llvm::ICmpInst::ICMP_EQ)
                continue;
              for(unsigned j = 0; j < 2; j++)
              {
                if(auto* ci = llvm::dyn_cast<llvm::ConstantInt>(
                  icmp->getOperand(j)))
                {
                  if(ci->getSExtValue() == bor_id)
                    found_xor = true;
                }
              }
            }
          }
        }
      }
    }
  }
  ASSERT_TRUE(found_xor)
    << "could not find xor(l_value, icmp eq sel " << bor_id << ")";
}


TEST_F(GenMutateCodegenTest, VcrSwitchPrecedesArgEvaluation)
{
  // The VCR switch must be placed before arg/receiver generation so the
  // skip path bypasses evaluating them entirely. Verify that the switch
  // instruction appears before any call to bump (the arg side-effect).
  const char* src =
    "class Obj\n"                                          // 1
    "  var _count: U64 = 0\n"                              // 2
    "  fun ref bump(): U64 =>\n"                           // 3
    "    _count = _count + U64(1)\n"                       // 4
    "    _count\n"                                         // 5
    "  fun ref do_something(x: U64) => None\n"             // 6
    "\n"                                                   // 7
    "actor Main\n"                                         // 8
    "  new create(env: Env) =>\n"                          // 9
    "    let obj = Obj\n"                                  // 10
    "    obj.do_something(obj.bump())\n";                  // 11

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  // There should be a VCR mutant for do_something at line 11.
  ASSERT_GT(count_category_at_file("", 11, "vcr"), 0u)
    << "expected VCR mutant for do_something call";

  // Walk the IR: in the create function, iterate instructions in block order.
  // The VCR switch instruction must appear before any call to bump.
  // If VCR were placed after arg gen, bump's call would precede the switch.
  auto module = llvm::unwrap(compile->module);
  bool found_switch = false;
  bool found_bump_before_switch = false;
  bool found_bump_after_switch = false;

  for(auto& fn : *module)
  {
    if(fn.getName().find("create") == llvm::StringRef::npos)
      continue;
    for(auto& bb : fn)
    {
      for(auto& inst : bb)
      {
        if(auto* si = llvm::dyn_cast<llvm::SwitchInst>(&inst))
        {
          // Check if default case goes to a block named vcr.call
          auto* def_bb = si->getDefaultDest();
          if(def_bb && def_bb->getName() == "vcr.call")
            found_switch = true;
        }
        if(auto* ci = llvm::dyn_cast<llvm::CallInst>(&inst))
        {
          auto* callee = ci->getCalledFunction();
          if(callee && callee->getName().find("bump") != llvm::StringRef::npos)
          {
            if(found_switch)
              found_bump_after_switch = true;
            else
              found_bump_before_switch = true;
          }
        }
      }
    }
  }

  ASSERT_TRUE(found_switch) << "VCR switch not found in create function";
  ASSERT_FALSE(found_bump_before_switch)
    << "bump call found before VCR switch — args are not inside vcr.call";
  ASSERT_TRUE(found_bump_after_switch)
    << "bump call not found after VCR switch — expected it inside vcr.call";
}

TEST_F(GenMutateCodegenTest, VcrAorIndependence)
{
  // AOR records inside a VCR-eligible call's argument expression must be
  // the same whether VCR is enabled or not. Compare full (column,
  // original, replacement) tuples, not just counts.
  const char* src =
    "class Obj\n"                                          // 1
    "  fun ref do_something(x: U64) => None\n"             // 2
    "\n"                                                   // 3
    "actor Main\n"                                         // 4
    "  new create(env: Env) =>\n"                          // 5
    "    let obj = Obj\n"                                  // 6
    "    let a: U64 = 3\n"                                 // 7
    "    obj.do_something(a + U64(1))\n";                  // 8

  // Compile with AOR only — no VCR.
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));

  std::set<std::string> aor_only;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 8 && strcmp(r->category, "aor") == 0)
    {
      std::string key = std::to_string(r->column) + ":" +
        r->original + ":" + r->replacement;
      aor_only.insert(key);
    }
  }
  ASSERT_FALSE(aor_only.empty())
    << "expected AOR records on line 8 (argument expression)";

  // Compile with AOR + VCR.
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  std::set<std::string> aor_with_vcr;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 8 && strcmp(r->category, "aor") == 0)
    {
      std::string key = std::to_string(r->column) + ":" +
        r->original + ":" + r->replacement;
      aor_with_vcr.insert(key);
    }
  }

  ASSERT_EQ(aor_only, aor_with_vcr)
    << "AOR records on line 8 differ with VCR enabled";

  unsigned vcr_count = count_category_at_file("", 8, "vcr");
  ASSERT_GT(vcr_count, 0u)
    << "expected VCR record on line 8 when VCR is enabled";
}

TEST_F(GenMutateCodegenTest, VcrSkipsCallWithAssignmentInArgs)
{
  // Skipping a call whose argument contains an assignment would leave
  // the assigned variable uninitialized. VCR must not be emitted here.
  const char* src =
    "class Obj\n"                                            // 1
    "  var _count: U64 = 0\n"                                // 2
    "  fun ref bump(): U64 =>\n"                             // 3
    "    _count = _count + U64(1)\n"                         // 4
    "    _count\n"                                           // 5
    "  fun ref store(x: U64) => None\n"                      // 6
    "\n"                                                     // 7
    "actor Main\n"                                           // 8
    "  new create(env: Env) =>\n"                            // 9
    "    var x: U64 = 0\n"                                   // 10
    "    let obj = Obj\n"                                    // 11
    "    obj.store(x = obj.bump())\n";                       // 12

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  ASSERT_EQ(count_category_at_file("", 12, "vcr"), 0u)
    << "VCR must not be emitted when an argument contains an assignment";
}

TEST_F(GenMutateCodegenTest, VcrKeepsPlainSideEffectArg)
{
  // A call with a plain side-effect argument (no assignment) should
  // still get a VCR record.
  const char* src =
    "class Obj\n"                                            // 1
    "  var _count: U64 = 0\n"                                // 2
    "  fun ref bump(): U64 =>\n"                             // 3
    "    _count = _count + U64(1)\n"                         // 4
    "    _count\n"                                           // 5
    "  fun ref store(x: U64) => None\n"                      // 6
    "\n"                                                     // 7
    "actor Main\n"                                           // 8
    "  new create(env: Env) =>\n"                            // 9
    "    let obj = Obj\n"                                    // 10
    "    obj.store(obj.bump())\n";                            // 11

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at_file("", 11, "vcr"), 0u)
    << "VCR should be emitted for a call with a plain side-effect arg";
}

TEST_F(GenMutateCodegenTest, RvrSuppressesSynthesizedPrimitiveEq)
{
  // Compiler-generated eq on primitives is not user code and its mutant
  // records land on the wrong source line. RVR is suppressed for it.
  const char* src =
    "primitive Colour\n"                                     // 1
    "\n"                                                     // 2
    "actor Main\n"                                           // 3
    "  new create(env: Env) =>\n"                            // 4
    "    if Colour == Colour then None end\n";               // 5

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  size_t rvr_total = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0)
    {
      std::string f(r->file);
      if(f.empty())
        rvr_total++;
    }
  }
  ASSERT_EQ(rvr_total, 0u)
    << "expected no RVR records for synthesized eq";
}

TEST_F(GenMutateCodegenTest, RvrSuppressesSynthesizedPrimitiveNe)
{
  // Compiler-generated ne on primitives is suppressed the same way.
  const char* src =
    "primitive Colour\n"                                     // 1
    "\n"                                                     // 2
    "actor Main\n"                                           // 3
    "  new create(env: Env) =>\n"                            // 4
    "    if Colour != Colour then None end\n";               // 5

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  size_t rvr_total = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0)
    {
      std::string f(r->file);
      if(f.empty())
        rvr_total++;
    }
  }
  ASSERT_EQ(rvr_total, 0u)
    << "expected no RVR records for synthesized ne";
}

TEST_F(GenMutateCodegenTest, RvrKeepsHandWrittenPrimitiveEq)
{
  // A hand-written eq on a primitive is user code; RVR must not suppress it.
  const char* src =
    "primitive Colour\n"                                     // 1
    "  fun eq(that: Colour): Bool => this is that\n"         // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    if Colour == Colour then None end\n";               // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  size_t rvr_total = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0)
    {
      std::string f(r->file);
      if(f.empty())
        rvr_total++;
    }
  }
  ASSERT_GT(rvr_total, 0u)
    << "hand-written primitive eq must keep RVR records";
}

TEST_F(GenMutateCodegenTest, RvrKeepsInheritedTraitDefaultEq)
{
  // A primitive that inherits eq from a trait default (Eqable's
  // `this is that`) is user code via the trait — RVR must keep it.
  const char* src =
    "type Colour is (Red | Blue)\n"                           // 1
    "primitive Red is Eqable[Colour]\n"                       // 2
    "primitive Blue is Eqable[Colour]\n"                      // 3
    "\n"                                                      // 4
    "actor Main\n"                                            // 5
    "  new create(env: Env) =>\n"                             // 6
    "    if Red == Red then None end\n";                      // 7

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  size_t rvr_total = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0)
    {
      std::string f(r->file);
      if(f.empty())
        rvr_total++;
    }
  }
  ASSERT_GT(rvr_total, 0u)
    << "inherited trait-default eq must keep RVR records";
}

TEST_F(GenMutateCodegenTest, RvrConstantBodyDropsEquivalent)
{
  // `fun g(): Bool => true` keeps return→false (differs from the
  // constant) and drops return→true (equivalent to the constant).
  const char* src =
    "primitive Val\n"                                        // 1
    "  fun g(): Bool => true\n"                              // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Val.g()\n";                                         // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("rvr", "return", "false"))
    << "return->false should survive (differs from constant true)";
  ASSERT_FALSE(has_mutant("rvr", "return", "true"))
    << "return->true should be suppressed (equivalent to constant true)";
}

TEST_F(GenMutateCodegenTest, RvrConstantIntegerDropsEquivalent)
{
  // `fun f(): U64 => 0` keeps return→1 (differs) and drops return→0
  // (equivalent to the constant body).
  const char* src =
    "primitive Val\n"                                        // 1
    "  fun f(): U64 => 0\n"                                  // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Val.f()\n";                                         // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("rvr", "return", "1"))
    << "return->1 should survive (differs from constant 0)";
  ASSERT_FALSE(has_mutant("rvr", "return", "0"))
    << "return->0 should be suppressed (equivalent to constant 0)";
}

TEST_F(GenMutateCodegenTest, RvrConstantF64DropsEquivalent)
{
  // `fun f(): F64 => 1.0` keeps return→0.0 and drops return→1.0.
  const char* src =
    "primitive Val\n"                                        // 1
    "  fun f(): F64 => 1.0\n"                                // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Val.f()\n";                                         // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("rvr", "return", "0.0"))
    << "return->0.0 should survive (differs from 1.0)";
  ASSERT_FALSE(has_mutant("rvr", "return", "1.0"))
    << "return->1.0 should be suppressed (equivalent to 1.0)";
}

TEST_F(GenMutateCodegenTest, RvrNegativeZeroF64KeepsBothReplacements)
{
  // -0.0 and +0.0 are distinct bit patterns. Both replacements (0.0
  // and 1.0) differ from -0.0 and must survive.
  const char* src =
    "primitive Val\n"                                        // 1
    "  fun f(): F64 => -0.0\n"                               // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Val.f()\n";                                         // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("rvr", "return", "0.0"))
    << "return->0.0 should survive (different bit pattern from -0.0)";
  ASSERT_TRUE(has_mutant("rvr", "return", "1.0"))
    << "return->1.0 should survive (differs from -0.0)";
}

TEST_F(GenMutateCodegenTest, RvrConstantF32DropsEquivalent)
{
  const char* src =
    "primitive Val\n"                                        // 1
    "  fun f(): F32 => 1.0\n"                                // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Val.f()\n";                                         // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("rvr", "return", "0.0"))
    << "return->0.0 should survive (differs from 1.0)";
  ASSERT_FALSE(has_mutant("rvr", "return", "1.0"))
    << "return->1.0 should be suppressed (equivalent to 1.0)";
}

TEST_F(GenMutateCodegenTest, RvrSuppressesNoneReturnValue)
{
  // A union-returning function whose body is None should drop the
  // None replacement (equivalent) and keep the non-None replacement.
  const char* src =
    "class Obj\n"                                            // 1
    "  fun apply(): (U64 | None) => None\n"                  // 2
    "  fun not_none(): (U64 | None) => U64(42)\n"            // 3
    "\n"                                                     // 4
    "actor Main\n"                                           // 5
    "  new create(env: Env) =>\n"                            // 6
    "    let o = Obj\n"                                      // 7
    "    o.apply()\n"                                        // 8
    "    o.not_none()\n";                                    // 9

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  // apply (body is None): the only replacement is None, which is
  // equivalent to the body and gets dropped, leaving zero records.
  unsigned apply_rvr = count_category_at_file("", 2, "rvr");
  ASSERT_EQ(apply_rvr, 0u)
    << "apply with None body should have no RVR (only replacement is None)";

  // not_none (body is U64): should have RVR records.
  unsigned not_none_rvr = count_category_at_file("", 3, "rvr");
  ASSERT_GT(not_none_rvr, 0u)
    << "not_none with U64 body should have RVR records";
}

TEST_F(GenMutateCodegenTest, RvrNotSuppressedForNonConstant)
{
  // A function with a non-constant body should still get RVR records.
  const char* src =
    "class Obj\n"                                            // 1
    "  var _x: U64 = 0\n"                                   // 2
    "  fun ref bump(): U64 =>\n"                             // 3
    "    _x = _x + 1\n"                                     // 4
    "    _x\n"                                               // 5
    "\n"                                                     // 6
    "actor Main\n"                                           // 7
    "  new create(env: Env) =>\n"                            // 8
    "    Obj.bump()\n";                                      // 9

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  size_t rvr_total = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0)
      rvr_total++;
  }
  ASSERT_GT(rvr_total, 0u)
    << "expected RVR records for non-constant function body";
}

TEST_F(GenMutateCodegenTest, RvrExplicitReturnDropsEquivalent)
{
  // An explicit `return true` on a dedicated line drops return→true
  // (equivalent) and keeps return→false. The body's own implicit
  // return of `false` lands on a different line, so line-filtering
  // isolates the explicit return site.
  const char* src =
    "class Obj\n"                                            // 1
    "  fun check(n: U64): Bool =>\n"                         // 2
    "    if n > U64(0) then\n"                               // 3
    "      return true\n"                                    // 4
    "    end\n"                                              // 5
    "    false\n"                                            // 6
    "\n"                                                     // 7
    "actor Main\n"                                           // 8
    "  new create(env: Env) =>\n"                            // 9
    "    Obj.check(U64(1))\n";                               // 10

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  // The explicit `return true` on line 4 should have return→false
  // but not return→true (equivalent to the constant).
  bool has_false_on_4 = false;
  bool has_true_on_4 = false;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0 && r->line == 4)
    {
      if(strcmp(r->replacement, "false") == 0)
        has_false_on_4 = true;
      if(strcmp(r->replacement, "true") == 0)
        has_true_on_4 = true;
    }
  }
  ASSERT_TRUE(has_false_on_4)
    << "return->false should survive for explicit return true";
  ASSERT_FALSE(has_true_on_4)
    << "return->true should be suppressed for explicit return true";
}

TEST_F(GenMutateCodegenTest, RvrExplicitReturnStringGetsNoneReplacement)
{
  // `return "x"` in a `(String | None)` function must get a None
  // replacement via the declared return type, not just String ones.
  const char* src =
    "class Obj\n"                                            // 1
    "  fun check(flag: Bool): (String | None) =>\n"          // 2
    "    if flag then\n"                                      // 3
    "      return \"x\"\n"                                   // 4
    "    end\n"                                              // 5
    "    None\n"                                             // 6
    "\n"                                                     // 7
    "actor Main\n"                                           // 8
    "  new create(env: Env) =>\n"                            // 9
    "    Obj.check(true)\n";                                 // 10

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  bool has_none_on_4 = false;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0 && r->line == 4 &&
      strcmp(r->replacement, "None") == 0)
      has_none_on_4 = true;
  }
  ASSERT_TRUE(has_none_on_4)
    << "explicit return String in (String|None) should get None replacement";
}

TEST_F(GenMutateCodegenTest, RvrStringOverLinesEndsOnItsFirstLine)
{
  // A mutant has one line, so its end column can't be on another one.
  const char* src =
    "class Obj\n"                                            // 1
    "  fun joined(): String =>\n"                           // 2
    "    \"a\" +\n"                                         // 3
    "      \"bcdef\"\n"                                     // 4
    "  fun one_line(): String =>\n"                         // 5
    "    \"a\" + \"b\"\n"                                   // 6
    "  fun triple(): String =>\n"                           // 7
    "    \"\"\"\n"                                           // 8
    "    a\n"                                                // 9
    "    \"\"\"\n"                                           // 10
    "\n"                                                     // 11
    "actor Main\n"                                           // 12
    "  new create(env: Env) =>\n"                            // 13
    "    Obj.joined()\n"                                     // 14
    "    Obj.one_line()\n"                                   // 15
    "    Obj.triple()\n";                                    // 16

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  struct { size_t line; size_t column; size_t end_column; } expected[] =
    {{3, 9, 10}, {6, 9, 14}, {8, 5, 8}};

  for(auto& e : expected)
  {
    SCOPED_TRACE(e.line);
    auto records = site_records(e.line, "rvr");
    ASSERT_FALSE(records.empty());
    EXPECT_EQ(records[0]->column, e.column);
    EXPECT_EQ(records[0]->end_column, e.end_column);
  }
}

TEST_F(GenMutateCodegenTest, RvrExplicitReturnNoneDropped)
{
  // `return None` in a `(U64 | None)` function: the None replacement
  // is equivalent to the body and must be dropped.
  const char* src =
    "class Obj\n"                                            // 1
    "  fun check(flag: Bool): (U64 | None) =>\n"             // 2
    "    if flag then\n"                                      // 3
    "      return None\n"                                    // 4
    "    end\n"                                              // 5
    "    U64(42)\n"                                          // 6
    "\n"                                                     // 7
    "actor Main\n"                                           // 8
    "  new create(env: Env) =>\n"                            // 9
    "    Obj.check(true)\n";                                 // 10

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  bool has_none_on_4 = false;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0 && r->line == 4 &&
      strcmp(r->replacement, "None") == 0)
      has_none_on_4 = true;
  }
  ASSERT_FALSE(has_none_on_4)
    << "return None in union function should drop None replacement";
}

TEST_F(GenMutateCodegenTest, RvrNoneFunctionNoMutants)
{
  // A function declared `: None` should get no RVR mutants at all,
  // regardless of the body expression's type.
  const char* src =
    "class Obj\n"                                            // 1
    "  var _x: U64 = 0\n"                                   // 2
    "  fun ref work(): None =>\n"                            // 3
    "    _x = _x + 1\n"                                     // 4
    "\n"                                                     // 5
    "actor Main\n"                                           // 6
    "  new create(env: Env) =>\n"                            // 7
    "    Obj.work()\n";                                      // 8

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  size_t rvr_on_work = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0 && r->line == 4)
      rvr_on_work++;
  }
  ASSERT_EQ(rvr_on_work, 0u)
    << "a :None function should produce no RVR records";
}

TEST_F(GenMutateCodegenTest, RvrNoneDeclaredWithNonNoneBody)
{
  // A function declared `: None` whose body is a call returning U64
  // should get no RVR mutants. The compiler coerces body_type to None
  // before codegen, so the pointer-None equivalence path filters the only
  // possible replacement (None->None) as equivalent.
  const char* src =
    "class Obj\n"                                            // 1
    "  fun compute(): U64 => 42\n"                           // 2
    "  fun ref work(): None =>\n"                            // 3
    "    compute()\n"                                        // 4
    "\n"                                                     // 5
    "actor Main\n"                                           // 6
    "  new create(env: Env) =>\n"                            // 7
    "    Obj.work()\n";                                      // 8

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  size_t rvr_on_work = 0;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(strcmp(r->category, "rvr") == 0 && r->line == 4)
      rvr_on_work++;
  }
  ASSERT_EQ(rvr_on_work, 0u)
    << "a :None function with non-None body should produce no RVR records";
}

TEST_F(GenMutateCodegenTest, RvrUnionMaybeGetsNoneReplacement)
{
  // `fun maybe(): (String | None) => "hello"` should get a None
  // replacement — the declared return type admits None even though
  // the body type is String.
  const char* src =
    "class Obj\n"                                            // 1
    "  fun maybe(): (String | None) => \"hello\"\n"          // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Obj.maybe()\n";                                     // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("rvr", "return", "None"))
    << "None replacement should be offered (declared type admits None)";
}

TEST_F(GenMutateCodegenTest, RvrU128ConstantNotTruncated)
{
  // U128 value 2^64 has low 64 bits = 0. The comparison must use
  // full-width LLVM constant comparison, not LLVMConstIntGetZExtValue
  // which truncates to 64 bits.
  const char* src =
    "primitive Val\n"                                        // 1
    "  fun f(): U128 => 0x1_0000_0000_0000_0000\n"          // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Val.f()\n";                                         // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("rvr", "return", "0"))
    << "return->0 must survive (2^64 != 0, must not truncate to 64 bits)";
  ASSERT_TRUE(has_mutant("rvr", "return", "1"))
    << "return->1 must survive (2^64 != 1)";
}

TEST_F(GenMutateCodegenTest, RvrU128ConstantDropsEquivalent)
{
  // A U128 body equal to a replacement must drop it, even at 128-bit
  // width.
  const char* src =
    "primitive Val\n"                                        // 1
    "  fun f(): U128 => 1\n"                                 // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Val.f()\n";                                         // 6

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  ASSERT_TRUE(has_mutant("rvr", "return", "0"))
    << "return->0 must survive (1 != 0)";
  ASSERT_FALSE(has_mutant("rvr", "return", "1"))
    << "return->1 must be dropped (equivalent to constant 1)";
}

TEST_F(GenMutateCodegenTest, RvrCrIndependenceU64)
{
  // CR wraps the operator in a phi, making the add result non-constant.
  // RVR must use the shadow to detect equivalence. The RVR record set
  // must match between RVR-only and RVR+CR builds.
  const char* src =
    "primitive Val\n"                                        // 1
    "  fun f(): U64 => 0 + 1\n"                             // 2
    "\n"                                                     // 3
    "actor Main\n"                                           // 4
    "  new create(env: Env) =>\n"                            // 5
    "    Val.f()\n";                                         // 6

  // RVR-only build.
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  std::set<std::string> rvr_only;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 2 && strcmp(r->category, "rvr") == 0)
      rvr_only.insert(r->replacement);
  }
  ASSERT_FALSE(rvr_only.empty()) << "expected RVR records on line 2";

  // RVR+CR build.
  opt.mutate_operators = MUTATE_OP_RVR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at_file("", 2, "cr"), 0u)
    << "CR must instrument the operator on line 2";

  std::set<std::string> rvr_with_cr;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 2 && strcmp(r->category, "rvr") == 0)
      rvr_with_cr.insert(r->replacement);
  }

  ASSERT_EQ(rvr_only, rvr_with_cr)
    << "RVR record set must be the same with and without CR";
}

TEST_F(GenMutateCodegenTest, RvrCrIndependenceExplicitReturn)
{
  // Explicit `return 0 + 1` goes through gencontrol.c's gen_return.
  // CR wraps the add in a phi there too. The RVR record set must
  // match between RVR-only and RVR+CR builds.
  const char* src =
    "class Obj\n"                                             // 1
    "  fun f(flag: Bool): U64 =>\n"                           // 2
    "    if flag then\n"                                      // 3
    "      return 0 + 1\n"                                    // 4
    "    end\n"                                               // 5
    "    U64(99)\n"                                           // 6
    "\n"                                                      // 7
    "actor Main\n"                                            // 8
    "  new create(env: Env) =>\n"                             // 9
    "    Obj.f(true)\n";                                      // 10

  // RVR-only build.
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_RVR;
  DO(test_compile(src, "ir"));

  std::set<std::string> rvr_only;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "rvr") == 0)
      rvr_only.insert(r->replacement);
  }
  ASSERT_FALSE(rvr_only.empty()) << "expected RVR records on line 4";

  // RVR+CR build.
  opt.mutate_operators = MUTATE_OP_RVR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  ASSERT_GT(count_category_at_file("", 4, "cr"), 0u)
    << "CR must instrument the operator on line 4";

  std::set<std::string> rvr_with_cr;
  for(size_t i = 0; i < compile->mutate.mutant_count; i++)
  {
    mutant_record_t* r = &compile->mutate.mutants[i];
    if(r->line == 4 && strcmp(r->category, "rvr") == 0)
      rvr_with_cr.insert(r->replacement);
  }

  ASSERT_EQ(rvr_only, rvr_with_cr)
    << "RVR record set must be the same with and without CR (explicit return)";
}


TEST_F(GenMutateTest, MonomorphIdentityDimensions)
{
  ast_t* first = ast_blank(TK_CLASS);
  ast_t* second = ast_blank(TK_CLASS);
  mutate_init(&state);
  int32_t first_cov;
  int32_t first_id = mutate_find_or_record(&state, first, true,
    "test.pony", 10, 5, 8, "aor", "add", "sub", &first_cov);
  int32_t cov;
  EXPECT_EQ(mutate_find_or_record(&state, first, true,
    "test.pony", 10, 5, 8, "aor", "add", "sub", &cov), first_id);
  EXPECT_EQ(cov, first_cov);
  EXPECT_EQ(state.mutant_count, 1u);
  EXPECT_EQ(state.next_coverage_id, 1);

  struct key_t
  {
    ast_t* owner;
    const char* file;
    size_t line;
    size_t column;
    size_t end_column;
    const char* category;
    const char* original;
    const char* replacement;
  };
  key_t keys[] = {
    {second, "test.pony", 10, 5, 8, "aor", "add", "sub"},
    {first, "other.pony", 10, 5, 8, "aor", "add", "sub"},
    {first, "test.pony", 11, 5, 8, "aor", "add", "sub"},
    {first, "test.pony", 10, 6, 9, "aor", "add", "sub"},
    {first, "test.pony", 10, 5, 8, "bor", "add", "sub"},
    {first, "test.pony", 10, 5, 8, "aor", "mul", "sub"},
    {first, "test.pony", 10, 5, 8, "aor", "add", "mul"}
  };
  std::set<int32_t> ids = {first_id};
  std::set<int32_t> counters = {first_cov};
  for(auto& key : keys)
  {
    int32_t id = mutate_find_or_record(&state, key.owner, true,
      key.file, key.line, key.column, key.end_column, key.category,
      key.original, key.replacement, &cov);
    EXPECT_TRUE(ids.insert(id).second);
    EXPECT_TRUE(counters.insert(cov).second);
    EXPECT_EQ(mutate_find_or_record(&state, key.owner, true,
      key.file, key.line, key.column, key.end_column, key.category,
      key.original, key.replacement, &cov), id);
  }
  EXPECT_EQ(state.mutant_count, ids.size());
  EXPECT_EQ(state.next_coverage_id, (int32_t)counters.size());

  // end_column is not an identity dimension — varying it alone reuses the id
  EXPECT_EQ(mutate_find_or_record(&state, first, true,
    "test.pony", 10, 5, 99, "aor", "add", "sub", &cov), first_id);
  EXPECT_EQ(cov, first_cov);
  EXPECT_EQ(state.mutant_count, ids.size());

  ast_free(first);
  ast_free(second);
}


TEST_F(GenMutateTest, MonomorphReplacementEncounterOrders)
{
  for(bool integer_first : {false, true})
  {
    mutate_init(&state);
    int32_t neg_cov, complement_cov;
    int32_t neg = mutate_find_or_record(&state, nullptr, true,
      "test.pony", 3, 7, 8, "uoi", "result", "neg", &neg_cov);
    if(integer_first)
      mutate_find_or_record(&state, nullptr, true,
        "test.pony", 3, 7, 8, "uoi", "result", "complement", &complement_cov);
    int32_t reused_cov;
    EXPECT_EQ(mutate_find_or_record(&state, nullptr, true,
      "test.pony", 3, 7, 8, "uoi", "result", "neg", &reused_cov), neg);
    EXPECT_EQ(reused_cov, neg_cov);
    int32_t complement = mutate_find_or_record(&state, nullptr, true,
      "test.pony", 3, 7, 8, "uoi", "result", "complement", &complement_cov);
    EXPECT_NE(neg, complement);
    EXPECT_NE(neg_cov, complement_cov);
    EXPECT_EQ(state.mutant_count, 2u);
    EXPECT_EQ(state.next_coverage_id, 2);
    mutate_cleanup(&state);
  }
}


TEST_F(GenMutateTest, MonomorphSharedJson)
{
  mutate_init(&state);
  mutate_find_or_record(&state, nullptr, true,
    "generic.pony", 3, 7, 8, "uoi", "result", "neg", nullptr);
  mutate_find_or_record(&state, nullptr, false,
    "concrete.pony", 8, 4, 5, "uoi", "result", "neg", nullptr);
  std::string tmpdir = make_temp_dir();
  ASSERT_EQ(0, mutate_write_info(&state, tmpdir.c_str(), "test"));
  std::string path = make_path(tmpdir, "test.mutants.json");
  std::ifstream f(path);
  std::string line;
  size_t records = 0;
  while(std::getline(f, line))
  {
    if(line.find("\"id\": ") == std::string::npos)
      continue;
    records++;
    if(line.find("\"id\": 1,") != std::string::npos)
    {
      EXPECT_NE(line.find("\"coverage_counter\": 0,"), std::string::npos);
      EXPECT_NE(line.find("\"shared\": true"), std::string::npos);
    }
    else
    {
      EXPECT_NE(line.find("\"id\": 2,"), std::string::npos);
      EXPECT_NE(line.find("\"coverage_counter\": 1,"), std::string::npos);
      EXPECT_NE(line.find("\"shared\": false"), std::string::npos);
    }
  }
  EXPECT_EQ(records, 2u);
  f.close();
  remove(path.c_str());
  remove_temp_dir(tmpdir);
}


TEST_F(GenMutateCodegenTest, MutantSelectsInCollectingCopy)
{
  const char* src =
    "primitive Sum\n"
    "  fun apply(n: U64): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Sum(U64(3))\n";
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  auto records = site_records(7, "aor");
  auto increment = site_records(8, "aor");
  ASSERT_FALSE(records.empty());
  ASSERT_FALSE(increment.empty());
  records.insert(records.end(), increment.begin(), increment.end());
  for(auto* r : records)
  {
    check_site_wiring(r);
    size_t copies = 0;
    for(auto& fn : selecting_functions(r->id))
      if(fn.size() > 3 && fn.compare(fn.size() - 3, 3, ".gc") == 0)
        copies++;
    EXPECT_GE(copies, 1u);
    // Checks that the original and its copy select the mutant together.
    EXPECT_FALSE(selecting_methods(r->id).empty());
  }
  verify_module();
}

TEST_F(GenMutateCodegenTest, SharedMutantSelectsInCollectingCopies)
{
  const char* src =
    "primitive Sum[A]\n"
    "  fun apply(n: U64): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Sum[U8](U64(3))\n"
    "    Sum[U64](U64(3))\n";
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  auto records = site_records(7, "aor");
  auto increment = site_records(8, "aor");
  ASSERT_FALSE(records.empty());
  ASSERT_FALSE(increment.empty());
  records.insert(records.end(), increment.begin(), increment.end());
  for(auto* r : records)
  {
    EXPECT_TRUE(r->shared);
    check_site_wiring(r);
    for(const char* type : {"U8", "U64"})
    {
      size_t copies = 0;
      for(auto& fn : selecting_functions(r->id))
        if((fn.find(std::string("Sum_") + type + "_") != std::string::npos) &&
          (fn.size() > 3) && (fn.compare(fn.size() - 3, 3, ".gc") == 0))
          copies++;
      EXPECT_GE(copies, 1u) << type;
    }
    // Checks that the originals and their copies select the mutant together.
    EXPECT_FALSE(selecting_methods(r->id).empty());
  }
  verify_module();
}

TEST_F(GenMutateCodegenTest, MonomorphGenericType)
{
  const char* src =
    "primitive Sum[A]\n"
    "  fun apply(a: U64, b: U64): U64 => a + b\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Sum[U8](U64(3), U64(2))\n"
    "    Sum[U64](U64(3), U64(2))\n";
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  auto records = site_records(2, "aor");
  ASSERT_EQ(records.size(), 2u);
  for(auto* r : records)
  {
    EXPECT_TRUE(r->shared);
    EXPECT_NE(r->owner, nullptr);
    check_site_wiring(r);
    auto functions = selecting_methods(r->id);
    EXPECT_EQ(functions.size(), 4u);
    for(const char* type : {"U8", "U64"})
    {
      size_t found = 0;
      for(auto& fn : functions)
        if(fn.find(std::string("Sum_") + type + "_") != std::string::npos)
          found++;
      EXPECT_EQ(found, 2u) << type;
    }
  }
  verify_module();
}


TEST_F(GenMutateCodegenTest, MonomorphGenericMethod)
{
  const char* src =
    "primitive Sum\n"
    "  fun apply[A](a: U64, b: U64): U64 => a + b\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Sum.apply[U8](U64(3), U64(2))\n"
    "    Sum.apply[U64](U64(3), U64(2))\n";
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  auto records = site_records(2, "aor");
  ASSERT_EQ(records.size(), 2u);
  for(auto* r : records)
  {
    EXPECT_TRUE(r->shared);
    check_site_wiring(r);
    EXPECT_EQ(selecting_methods(r->id).size(), 4u);
  }
  verify_module();
}


TEST_F(GenMutateCodegenTest, MonomorphSingleGenericInstantiation)
{
  const char* src =
    "primitive Sum[A]\n"
    "  fun apply[B](a: U64, b: U64): U64 => a + b\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Sum[U8].apply[U64](U64(3), U64(2))\n";
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  auto records = site_records(2, "aor");
  ASSERT_EQ(records.size(), 2u);
  for(auto* r : records)
  {
    EXPECT_TRUE(r->shared);
    check_site_wiring(r);
    EXPECT_EQ(selecting_methods(r->id).size(), 2u);
  }
}


TEST_F(GenMutateCodegenTest, MonomorphDefaultImplementers)
{
  for(const char* kind : {"trait", "interface"})
  {
    std::string src = std::string(kind) + " Sum\n"
      "  fun apply(a: U64, b: U64): U64 => a + b\n"
      "primitive First is Sum\n"
      "primitive Second is Sum\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    First(U64(3), U64(2))\n"
      "    Second(U64(3), U64(2))\n";
    opt.mutate = true;
    opt.mutate_operators = MUTATE_OP_AOR;
    DO(test_compile(src.c_str(), "ir"));
    // The sum is written once, in Sum: one record per replacement, owned by
    // Sum and selected in both First's and Second's box and val functions.
    auto records = site_records(2, "aor");
    ASSERT_EQ(records.size(), 2u) << kind;
    std::set<ast_t*> owners;
    std::set<int32_t> counters;
    for(auto* r : records)
    {
      owners.insert(r->owner);
      EXPECT_TRUE(counters.insert(r->coverage_counter).second);
      EXPECT_TRUE(r->shared);
      check_site_wiring(r);
      auto functions = selecting_methods(r->id);
      ASSERT_EQ(functions.size(), 4u);
      EXPECT_STREQ(r->type_name, "Sum");
      bool first = false;
      bool second = false;
      for(auto& fn : functions)
      {
        first = first || (fn.find("First") != std::string::npos);
        second = second || (fn.find("Second") != std::string::npos);
      }
      EXPECT_TRUE(first && second);
    }
    EXPECT_EQ(owners.size(), 1u);
    verify_module();
  }
}


TEST_F(GenMutateCodegenTest, MonomorphGenericDefaultImplementers)
{
  const char* src =
    "trait Sum\n"
    "  fun apply(a: U64, b: U64): U64 => a + b\n"
    "primitive First[A] is Sum\n"
    "primitive Second[A] is Sum\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    First[U8](U64(3), U64(2))\n"
    "    First[U64](U64(3), U64(2))\n"
    "    Second[U8](U64(3), U64(2))\n"
    "    Second[U64](U64(3), U64(2))\n";
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  // One record per replacement, owned by Sum, selected in the box and val
  // functions of all four instantiations.
  auto records = site_records(2, "aor");
  ASSERT_EQ(records.size(), 2u);
  std::set<ast_t*> owners;
  for(auto* r : records)
  {
    owners.insert(r->owner);
    EXPECT_TRUE(r->shared);
    EXPECT_STREQ(r->type_name, "Sum");
    check_site_wiring(r);
    EXPECT_EQ(selecting_methods(r->id).size(), 8u);
  }
  EXPECT_EQ(owners.size(), 1u);
  verify_module();
}


TEST_F(GenMutateCodegenTest, MonomorphCapabilityVariants)
{
  const char* src =
    "class Sum\n"
    "  let _a: U64\n"
    "  new create(a: U64) => _a = a\n"
    "  fun apply(b: U64): U64 => _a + b\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r = Sum(U64(3))\n"
    "    let v: Sum val = recover val Sum(U64(3)) end\n"
    "    r(U64(2))\n"
    "    v(U64(2))\n";
  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_compile(src, "ir"));
  auto records = site_records(4, "aor");
  ASSERT_EQ(records.size(), 2u);
  for(auto* r : records)
  {
    EXPECT_FALSE(r->shared);
    check_site_wiring(r);
    EXPECT_EQ(selecting_methods(r->id).size(), 3u);
  }
  verify_module();
}


TEST_F(GenMutateCodegenTest, MonomorphReplacementApplicability)
{
  for(bool integer_first : {false, true})
  {
    std::string src =
      "interface val Addable[A: Addable[A] val]\n"
      "  fun add(that: A): A\n"
      "primitive Sum\n"
      "  fun apply[A: (Number & Addable[A] val)](a: A, b: A): A =>\n"
      "    a + b\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    const char* integer = "    Sum[U64](U64(3), U64(2))\n";
    const char* floating = "    Sum[F64](F64(3), F64(2))\n";
    src += integer_first ? integer : floating;
    src += integer_first ? floating : integer;
    opt.mutate = true;
    opt.mutate_operators = MUTATE_OP_UOI;
    DO(test_compile(src.c_str(), "ir"));
    auto records = site_records(5, "uoi");
    ASSERT_EQ(records.size(), 2u);
    for(auto* r : records)
    {
      EXPECT_TRUE(r->shared);
      check_site_wiring(r);
      auto functions = selecting_methods(r->id);
      if(strcmp(r->replacement, "neg") == 0)
        EXPECT_EQ(functions.size(), 4u);
      else
      {
        EXPECT_STREQ(r->replacement, "complement");
        ASSERT_EQ(functions.size(), 2u);
        for(auto& fn : functions)
        {
          EXPECT_NE(fn.find("U64"), std::string::npos);
          EXPECT_EQ(fn.find("F64"), std::string::npos);
        }
      }
    }
    EXPECT_NE(records[0]->coverage_counter, records[1]->coverage_counter);
    verify_module();
  }
}


TEST_F(GenMutateCodegenTest, MutationSelectorPolicyTable)
{
  const char* src =
    "primitive Plain\n"
    "  fun check(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_only(aor)\\ only(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_except(aor)\\ except(x: U64): Bool => (x + 5) > 7\n"
    "primitive \\mutate_only(aor, ror)\\ Only\n"
    "  fun check(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_only(aor)\\ only(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_except(aor, ror)\\ except(x: U64): Bool => (x + 5) > 7\n"
    "primitive \\mutate_except(aor)\\ Except\n"
    "  fun check(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_except(aor)\\ repeated(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_except(ror)\\ combined(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_only(ror)\\ only(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\nomutate\\ suppressed(x: U64): Bool => (x + 5) > 7\n"
    "primitive \\nomutate\\ Silent\n"
    "  fun check(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_only(aor, ror)\\ only(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_except(aor)\\ except(x: U64): Bool => (x + 5) > 7\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Plain.check(1); Plain.only(1); Plain.except(1)\n"
    "    Only.check(1); Only.only(1); Only.except(1)\n"
    "    Except.check(1); Except.repeated(1); Except.combined(1)\n"
    "    Except.only(1); Except.suppressed(1)\n"
    "    Silent.check(1); Silent.only(1); Silent.except(1)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  const struct
  {
    size_t line;
    bool aor;
    bool ror;
    bool cr;
  } cases[] = {
    {2, true, true, true}, {3, true, false, false}, {4, false, true, true},
    {6, true, true, false}, {7, true, false, false}, {8, false, false, false},
    {10, false, true, true}, {11, false, true, true}, {12, false, false, true},
    {13, false, true, false}, {14, false, false, false},
    {16, false, false, false}, {17, true, true, false},
    {18, false, false, false},
  };

  for(const auto& entry : cases)
  {
    SCOPED_TRACE(entry.line);
    EXPECT_EQ(count_category_at_file("", entry.line, "aor") > 0, entry.aor);
    EXPECT_EQ(count_category_at_file("", entry.line, "ror") > 0, entry.ror);
    EXPECT_EQ(count_category_at_file("", entry.line, "cr") > 0, entry.cr);
  }
}


TEST_F(GenMutateCodegenTest, MutationSelectorsAllowSecondaryCategories)
{
  const char* src =
    "primitive P\n"
    "  fun control(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_only(uoi)\\ arithmetic(x: U64): U64 => x + 5\n"
    "  fun \\mutate_only(cr)\\ comparison(x: U64): Bool => x > 7\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.control(8); P.arithmetic(8); P.comparison(8)\n";

  opt.mutate = true;
  opt.mutate_operators =
    MUTATE_OP_AOR | MUTATE_OP_ROR | MUTATE_OP_UOI | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  for(const char* category : {"aor", "ror", "uoi", "cr"})
    EXPECT_GT(count_category_at_file("", 2, category), 0u) << category;

  EXPECT_GT(count_category_at_file("", 3, "uoi"), 0u);
  EXPECT_EQ(count_category_at_file("", 3, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 3, "cr"), 0u);
  EXPECT_GT(count_category_at_file("", 4, "cr"), 0u);
  EXPECT_EQ(count_category_at_file("", 4, "ror"), 0u);
}


TEST_F(GenMutateCodegenTest, MutationSelectorsIntersectCliFilters)
{
  const char* src =
    "primitive \\mutate_only(aor, ror)\\ P\n"
    "  fun first(x: U64): Bool => (x + 5) > 7\n"
    "  fun second(x: U64): Bool => (x + 5) > 7\n"
    "primitive Plain\n"
    "  fun control(x: U64): Bool => (x + 5) > 7\n"
    "actor Main\n"
    "  new create(env: Env) => P.first(8); P.second(8); Plain.control(8)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_ROR | MUTATE_OP_RVR;
  auto* scopes = (mutate_scope_t*)ponyint_pool_alloc_size(
    2 * sizeof(mutate_scope_t));
  const size_t lines[] = {2, 5};
  for(size_t i = 0; i < 2; i++)
  {
    char* file = (char*)ponyint_pool_alloc_size(1);
    file[0] = '\0';
    scopes[i] = {file, lines[i], lines[i]};
  }
  opt.mutate_scopes = scopes;
  opt.mutate_scope_count = 2;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 2, "ror"), 0u);
  EXPECT_EQ(count_category_at_file("", 2, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 3, "ror"), 0u);
  EXPECT_GT(count_category_at_file("", 5, "rvr"), 0u);
  EXPECT_EQ(count_category_at_file("", 2, "rvr"), 0u);
}


TEST_F(GenMutateCodegenTest, MutationSelectorFollowsInheritedBody)
{
  const char* src =
    "trait Signature\n"
    "  fun \\mutate_only(ror)\\ check("
    "x: U64 = if (U64(5) + 1) > 2 then 6 else 7 end): Bool\n"
    "trait Donor is Signature\n"
    "  fun \\mutate_only(ror)\\ check("
    "x: U64 = if (U64(5) + 1) > 2 then 6 else 7 end): Bool =>\n"
    "    (x + 1) > 5\n"
    "primitive \\nomutate\\ Direct is Donor\n"
    "primitive Mixed is (Combined & Donor)\n"
    "primitive \\nomutate\\ Reversed is (Donor & Combined)\n"
    "trait Combined is Donor\n"
    "primitive \\nomutate\\ Chained is Combined\n"
    "primitive \\mutate_only(aor)\\ Override is Donor\n"
    "  fun check(x: U64 = U64(5) + 1): Bool => (x + 1) > 5\n"
    "trait Narrowable\n"
    "  fun \\mutate_except(uoi)\\ check(x: U64): Bool => (x + 1) > 5\n"
    "primitive \\mutate_only(aor, uoi)\\ Arithmetic is Narrowable\n"
    "primitive \\mutate_only(ror, uoi)\\ Relational is Narrowable\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Direct.check(); Mixed.check(); Reversed.check(); Chained.check(7)\n"
    "    Override.check(7); Arithmetic.check(7); Relational.check(7)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  auto owners = [this](size_t line, const char* category)
  {
    std::set<std::string> names;
    for(size_t i = 0; i < compile->mutate.mutant_count; i++)
    {
      const mutant_record_t& record = compile->mutate.mutants[i];
      if(record.line == line && record.file[0] == '\0' &&
        strcmp(record.category, category) == 0 && record.type_name != nullptr)
        names.insert(record.type_name);
    }
    return names;
  };

  // A trait's code has one set of mutants, decided by the trait's own
  // annotations, whatever the providing types say about their own code.
  EXPECT_EQ(owners(5, "ror"), std::set<std::string>{"Donor"});
  EXPECT_TRUE(owners(5, "aor").empty());
  EXPECT_TRUE(owners(5, "uoi").empty());
  EXPECT_EQ(owners(12, "aor"), std::set<std::string>{"Override"});
  EXPECT_TRUE(owners(12, "ror").empty());
  EXPECT_TRUE(owners(12, "uoi").empty());
  EXPECT_EQ(owners(14, "aor"), std::set<std::string>{"Narrowable"});
  EXPECT_EQ(owners(14, "ror"), std::set<std::string>{"Narrowable"});
  EXPECT_TRUE(owners(14, "uoi").empty());
  // Mixed, Reversed and Chained take Donor's default argument (line 4), not
  // Signature's (line 2).
  EXPECT_EQ(count_category_at_file("", 2, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 2, "ror"), 0u);
  EXPECT_EQ(count_category_at_file("", 2, "uoi"), 0u);
  EXPECT_EQ(count_category_at_file("", 4, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 4, "ror"), 0u);
  EXPECT_EQ(count_category_at_file("", 4, "uoi"), 0u);
}


TEST_F(GenMutateCodegenTest, MutationSelectorFollowsNestedLambdas)
{
  const char* src =
    "primitive \\nomutate\\ OptIn\n"
    "  fun \\mutate_only(aor)\\ check(x: U64): Bool =>\n"
    "    let outer = {(y: U64): Bool =>\n"
    "      let inner = {(z: U64): Bool => (z + 1) > 5}\n"
    "      inner(y + 1) and (y > 5)\n"
    "    }\n"
    "    outer(x)\n"
    "primitive Plain\n"
    "  fun \\mutate_except(aor, ror)\\ check(x: U64): Bool =>\n"
    "    let inner = {(y: U64): Bool => (y + 1) > 5}\n"
    "    inner(x)\n"
    "actor Main\n"
    "  new create(env: Env) => OptIn.check(4); Plain.check(4)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  for(size_t line : {4u, 5u})
  {
    EXPECT_GT(count_category_at_file("", line, "aor"), 0u);
    EXPECT_EQ(count_category_at_file("", line, "ror"), 0u);
  }
  EXPECT_EQ(count_category_at_file("", 10, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 10, "ror"), 0u);
}


TEST_F(GenMutateCodegenTest, CopiedDefaultIntersectsCallerMutationSelector)
{
  const char* src =
    "primitive \\mutate_only(aor, cr)\\ Callee[A: Any val]\n"
    "  fun apply(x: U64 = U64(5) + 1): U64 => x\n"
    "  fun delegate(x: U64 = U64(5) + 1): U64 => x\n"
    "actor Main\n"
    "  new \\mutate_only(aor, uoi)\\ create(env: Env) =>\n"
    "    Callee[U8]()\n"
    "    let partial = Callee[U8]~delegate()\n"
    "    partial()\n"
    "    Callee[U8](U64(5) + 1)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_UOI | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  for(size_t line : {2u, 3u})
  {
    SCOPED_TRACE(line);
    EXPECT_GT(count_category_at_file("", line, "aor"), 0u);
    EXPECT_EQ(count_category_at_file("", line, "uoi"), 0u);
  }

  // The default argument is copied only into the direct call. The lambda of the
  // partial application leaves it to the method.
  EXPECT_EQ(count_category_at_file("", 2, "cr"), 0u);
  EXPECT_GT(count_category_at_file("", 3, "cr"), 0u);
  EXPECT_GT(count_category_at_file("", 9, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 9, "uoi"), 0u);
  EXPECT_EQ(count_category_at_file("", 9, "cr"), 0u);
}


TEST_F(GenMutateCodegenTest, MutationSelectorFollowsMethodGroupVariant)
{
  const char* src =
    "trait Group[A: Any val]\n"
    "  fun \\mutate_only(aor)\\ check(x: U64): Bool => (x + 1) > 5\n"
    "  fun \\mutate_only(ror)\\ check(x: U64): Bool iftype A <: U8 =>\n"
    "    (x + 1) > 5\n"
    "primitive Concrete[A: Any val] is Group[A]\n"
    "actor Main\n"
    "  new create(env: Env) => Concrete[U8].check(4); Concrete[U64].check(4)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 2, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 2, "ror"), 0u);
  EXPECT_EQ(count_category_at_file("", 4, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 4, "ror"), 0u);
}


TEST_F(GenMutateCodegenTest, MutationSelectorFollowsMovedObjectMethods)
{
  const char* src =
    "trait Default\n"
    "  fun inherited(x: U64): Bool => (x + 1) > 5\n"
    "primitive Outer\n"
    "  fun \\mutate_only(aor)\\ apply(x: U64): Bool =>\n"
    "    let obj = object is Default\n"
    "      let value: Bool = (x + 1) > 5\n"
    "      fun local(y: U64): Bool => (y + 1) > 5\n"
    "      fun \\mutate_only(ror)\\ disjoint(y: U64): Bool => (y + 1) > 5\n"
    "    end\n"
    "    obj.value and obj.local(x) and obj.disjoint(x)"
      " and obj.inherited(x)\n"
    "actor Main\n"
    "  new create(env: Env) => Outer(8)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 2, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 2, "ror"), 0u);
  for(size_t line : {6u, 7u})
  {
    EXPECT_GT(count_category_at_file("", line, "aor"), 0u);
    EXPECT_EQ(count_category_at_file("", line, "ror"), 0u);
  }
  EXPECT_EQ(count_category_at_file("", 8, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 8, "ror"), 0u);
}


TEST_F(GenMutateCodegenTest, MutationSelectorFollowsConstructorInitializers)
{
  const char* declarations =
    "class \\nomutate\\ Ledger\n"
    "  let nonempty: Bool = (U64(5) + 1) > 0\n"
    "  new \\mutate_only(aor)\\ create() => None\n"
    "  new silent() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR;
  for(bool opted_in : {true, false})
  {
    const char* call = opted_in ? "    Ledger\n" : "    Ledger.silent()\n";
    SCOPED_TRACE(call);
    std::string src = std::string(declarations) + call;
    DO(test_compile(src.c_str(), "ir"));

    EXPECT_EQ(count_category_at_file("", 2, "aor") > 0, opted_in);
    EXPECT_EQ(count_category_at_file("", 2, "ror"), 0u);
  }
}


TEST_F(GenMutateCodegenTest, MutationSelectorKeepsSignatureDefaultsSeparate)
{
  const char* src =
    "trait SelectedSignature\n"
    "  fun \\mutate_only(aor)\\ apply(x: U64 = U64(5) + 1): U64\n"
    "trait Selected is SelectedSignature\n"
    "  fun \\mutate_only(aor)\\ apply(x: U64 = U64(5) + 1): U64 => x + 1\n"
    "trait Bare is BareSignature\n"
    "  fun apply(x: U64 = U64(5) + 1): U64 => x + 1\n"
    "trait BareSignature\n"
    "  fun apply(x: U64 = U64(5) + 1): U64\n"
    "primitive SelectedBody is Selected\n"
    "primitive BareBody is Bare\n"
    "actor Main\n"
    "  new create(env: Env) => SelectedBody(); BareBody(); BareBody(7)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  // Each primitive's default argument is the one in the trait whose body it
  // takes, under that trait's selector: SelectedBody's is Selected's (aor
  // only), BareBody's is Bare's (unselected). The ones in the signatures (lines
  // 2 and 8) aren't used.
  EXPECT_EQ(count_category_at_file("", 2, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 2, "uoi"), 0u);
  EXPECT_EQ(count_category_at_file("", 8, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 8, "uoi"), 0u);
  EXPECT_GT(count_category_at_file("", 4, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 4, "uoi"), 0u);
  EXPECT_GT(count_category_at_file("", 6, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 6, "uoi"), 0u);
}


// A call through a trait or an interface runs the default argument of the
// object's own method. So the default arguments of methods without a body have
// no mutations, whatever their annotations select.
TEST_F(GenMutateCodegenTest, MutationSelectorOnBodilessSignatureDefaults)
{
  const char* src =
    "trait OnlyT\n"
    "  fun \\mutate_only(aor)\\ f(x: U64 = U64(5) + 1): U64\n"
    "trait ExceptT\n"
    "  fun \\mutate_except(aor)\\ f(x: U64 = U64(5) + 1): U64\n"
    "trait NoneT\n"
    "  fun \\nomutate\\ f(x: U64 = U64(5) + 1): U64\n"
    "trait PlainT\n"
    "  fun f(x: U64 = U64(5) + 1): U64\n"
    "interface OnlyI\n"
    "  fun \\mutate_only(uoi)\\ f(x: U64 = U64(5) + 1): U64\n"
    "primitive Impl is (OnlyT & ExceptT & NoneT & PlainT)\n"
    "  fun f(x: U64 = U64(7) + 2): U64 =>\n"
    "    x + 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: OnlyT val = Impl; a.f()\n"
    "    let b: ExceptT val = Impl; b.f()\n"
    "    let c: NoneT val = Impl; c.f()\n"
    "    let d: PlainT val = Impl; d.f()\n"
    "    let e: OnlyI val = Impl; e.f()\n"
    "    Impl.f()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  for(size_t line : {2, 4, 6, 8, 10})
  {
    SCOPED_TRACE(line);
    EXPECT_EQ(count_category_at_file("", line, "aor"), 0u);
    EXPECT_EQ(count_category_at_file("", line, "uoi"), 0u);
  }

  // Impl's own default and body.
  EXPECT_GT(count_category_at_file("", 12, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 12, "uoi"), 0u);
  EXPECT_GT(count_category_at_file("", 13, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 13, "uoi"), 0u);
}


// A call of a partial application's lambda runs the default argument of the
// method that runs, with the annotation of that method.
TEST_F(GenMutateCodegenTest, MutationSelectorOnDefaultOfPartialApplication)
{
  const char* src =
    "trait OnlyT\n"
    "  fun \\mutate_only(aor)\\ f(x: U64 = U64(5) + 1): U64\n"
    "primitive Impl is OnlyT\n"
    "  fun \\mutate_only(uoi)\\ f(x: U64 = U64(7) + 2): U64 => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: OnlyT val = Impl\n"
    "    a~f()()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  EXPECT_EQ(count_category_at_file("", 2, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 2, "uoi"), 0u);
  EXPECT_EQ(count_category_at_file("", 4, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 4, "uoi"), 0u);
}


TEST_F(GenMutateCodegenTest, MutationSelectorOnBodilessBehaviorDefault)
{
  const char* src =
    "interface tag Recv\n"
    "  be \\mutate_only(aor)\\ go(x: U64 = U64(5) + 1)\n"
    "interface tag Plain\n"
    "  be go(x: U64 = U64(5) + 1)\n"
    "actor Impl\n"
    "  be \\mutate_only(aor)\\ go(x: U64 = U64(5) + 1) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: Recv = Impl; r.go()\n"
    "    let p: Plain = Impl; p.go()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  // Each call runs the default argument of Impl's go.
  for(size_t line : {2, 4})
  {
    SCOPED_TRACE(line);
    EXPECT_EQ(count_category_at_file("", line, "aor"), 0u);
    EXPECT_EQ(count_category_at_file("", line, "uoi"), 0u);
  }

  EXPECT_GT(count_category_at_file("", 6, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 6, "uoi"), 0u);
}


// The default argument that a call through a trait runs keeps the annotation of
// the method that it was inherited with. The method that the compiler makes to
// evaluate it has no mutations of its own.
TEST_F(GenMutateCodegenTest, MutationSelectorOnInheritedDefaultByAnnotation)
{
  struct { const char* annotation; bool aor; bool uoi; } cases[] = {
    {"", true, true}, {"\\mutate_only(aor)\\ ", true, false},
    {"\\mutate_only(uoi)\\ ", false, true},
    {"\\mutate_except(aor)\\ ", false, true},
    {"\\nomutate\\ ", false, false}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.annotation);
    TearDown();
    SetUp();
    std::string src =
      "trait Sig\n"
      "  fun " + std::string(c.annotation) + "f(\n"
      "    x: U64 = U64(5) + 1): U64\n"
      "  =>\n"
      "    x\n"
      "primitive Impl is Sig\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let s: Sig val = Impl; s.f()\n";

    opt.mutate = true;
    opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_UOI | MUTATE_OP_RVR;
    DO(test_compile(src.c_str(), "ir"));

    EXPECT_EQ(count_category_at_file("", 3, "aor") > 0, c.aor);
    EXPECT_EQ(count_category_at_file("", 3, "uoi") > 0, c.uoi);
    EXPECT_EQ(count_category_at_file("", 3, "rvr"), 0u);
  }
}


// A type that inherits f through a trait which doesn't redeclare it keeps Sig's
// selector on Sig's default, for a call through that trait. The other methods
// of the type don't have it.
TEST_F(GenMutateCodegenTest, MutationSelectorOnInheritedDefaultThroughSubtrait)
{
  const char* src =
    "trait Sig\n"
    "  fun \\mutate_only(aor)\\ f(x: U64 = U64(5) + 1): U64 => x\n"
    "trait Sub is Sig\n"
    "  fun g(x: U64 = 0): U64\n"
    "primitive Impl is Sub\n"
    "  fun g(x: U64 = U64(5) + 1): U64 => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: Sub val = Impl; s.f(); s.g()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_UOI;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 2, "aor"), 0u);
  EXPECT_EQ(count_category_at_file("", 2, "uoi"), 0u);
  EXPECT_GT(count_category_at_file("", 6, "aor"), 0u);
  EXPECT_GT(count_category_at_file("", 6, "uoi"), 0u);
}


TEST_F(GenMutateCodegenTest, MutationSelectorCategoryListsAreSets)
{
  const char* src =
    "primitive Lists\n"
    "  fun \\mutate_only(aor, ror)\\ first(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_only(ror, aor)\\ reversed(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_only(aor, aor, ror)\\ repeated(x: U64): Bool => (x + 5)"
      " > 7\n"
    "  fun \\mutate_except(aor, ror)\\ exclude(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_except(ror, aor)\\ flipped(x: U64): Bool => (x + 5) > 7\n"
    "  fun \\mutate_except(aor, aor, ror)\\ duplicate(x: U64): Bool =>\n"
    "    (x + 5) > 7\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Lists.first(8); Lists.reversed(8); Lists.repeated(8)\n"
    "    Lists.exclude(8); Lists.flipped(8); Lists.duplicate(8)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR | MUTATE_OP_CR;
  DO(test_compile(src, "ir"));

  for(size_t line : {2u, 3u, 4u})
  {
    SCOPED_TRACE(line);
    EXPECT_GT(count_category_at_file("", line, "aor"), 0u);
    EXPECT_GT(count_category_at_file("", line, "ror"), 0u);
    EXPECT_EQ(count_category_at_file("", line, "cr"), 0u);
  }
  for(size_t line : {5u, 6u, 8u})
  {
    SCOPED_TRACE(line);
    EXPECT_EQ(count_category_at_file("", line, "aor"), 0u);
    EXPECT_EQ(count_category_at_file("", line, "ror"), 0u);
    EXPECT_GT(count_category_at_file("", line, "cr"), 0u);
  }
}

TEST_F(GenMutateCodegenTest, VcrWithJumpingIftypeArgument)
{
  const char* src =
    "actor Main\n"
    "  fun sink(x: U32) => None\n"
    "  fun f[A]() =>\n"
    "    sink(iftype A <: U32 then return else U32(1) end)\n"
    "  new create(env: Env) =>\n"
    "    f[U32]()\n"
    "    f[String]()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 4, "vcr"), 0u);
}

TEST_F(GenMutateCodegenTest, VcrSkipsCallThatCannotComplete)
{
  // For U32, the code after the call never runs. Without the call it would, and
  // ponyc doesn't check that it's safe.
  const char* src =
    "actor Main\n"
    "  fun sink(x: U32) => None\n"
    "  fun arg[A]() =>\n"
    "    sink(iftype A <: U32 then return else U32(1) end)\n"
    "  fun receiver[A]() =>\n"
    "    (iftype A <: U32 then return else this end).sink(1)\n"
    "  fun nested[A]() =>\n"
    "    sink((iftype A <: U32 then return else None end; U32(1)))\n"
    "  new create(env: Env) =>\n"
    "    arg[U32]()\n"
    "    receiver[U32]()\n"
    "    nested[U32]()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  for(size_t line : {4u, 6u, 8u})
  {
    SCOPED_TRACE(line);
    EXPECT_EQ(count_category_at_file("", line, "vcr"), 0u);
  }

  for(size_t line : {10u, 11u, 12u})
  {
    SCOPED_TRACE(line);
    EXPECT_GT(count_category_at_file("", line, "vcr"), 0u);
  }
}

TEST_F(GenMutateCodegenTest, VcrWithUndecidedIftypeInCodeThatIsNotGenerated)
{
  // Whether GrowBare[U8] is a LoopI has no answer. That's an error only in code
  // that's generated.
  const char* src =
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    m[GrowBare[U8]]()\n"
    "  fun sink(x: U32) => None\n"
    "  fun m[A]() =>\n"
    "    sink(if false then\n"
    "      iftype A <: LoopI then U32(1) else U32(2) end\n"
    "    else U32(3) end)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 11, "vcr"), 0u);
}

TEST_F(GenMutateCodegenTest, VcrWithArgumentThatJumpsForConstantCondition)
{
  // The checks count both branches of the `if` and the skipped side of the
  // `and`, so the code after these calls is checked and the mutants are safe.
  const char* src =
    "actor Main\n"
    "  fun sink(x: U32) => None\n"
    "  fun sink_bool(x: Bool) => None\n"
    "  fun constant_if() =>\n"
    "    sink(if true then return else U32(1) end)\n"
    "  fun constant_and[A]() =>\n"
    "    sink_bool(true and (iftype A <: U32 then return else false end))\n"
    "  new create(env: Env) =>\n"
    "    constant_if()\n"
    "    constant_and[U32]()\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_VCR;
  DO(test_compile(src, "ir"));

  EXPECT_GT(count_category_at_file("", 5, "vcr"), 0u);
  EXPECT_GT(count_category_at_file("", 7, "vcr"), 0u);
}

TEST_F(GenMutateCodegenTest, BorWithJumpingIftypeOperand)
{
  const char* src =
    "actor Main\n"
    "  fun and_var[A](b: Bool): Bool =>\n"
    "    b and (iftype A <: U32 then return true else false end)\n"
    "  fun and_const[A](): Bool =>\n"
    "    true and (iftype A <: U32 then return true else false end)\n"
    "  fun or_var[A](b: Bool): Bool =>\n"
    "    b or (iftype A <: U32 then return false else true end)\n"
    "  fun xor_var[A](b: Bool): Bool =>\n"
    "    b xor (iftype A <: U32 then return true else false end)\n"
    "  new create(env: Env) =>\n"
    "    and_var[U32](true); and_var[String](true)\n"
    "    and_const[U32](); and_const[String]()\n"
    "    or_var[U32](false); or_var[String](false)\n"
    "    xor_var[U32](true); xor_var[String](true)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_BOR;
  DO(test_compile(src, "ir"));
}

TEST_F(GenMutateCodegenTest, AorRorWithJumpingIftypeOperand)
{
  const char* src =
    "actor Main\n"
    "  fun add_rhs[A](x: U64): U64 =>\n"
    "    x + (iftype A <: U32 then return 0 else U64(1) end)\n"
    "  fun lt_lhs[A](x: U64): Bool =>\n"
    "    (iftype A <: U32 then return false else x end) < U64(5)\n"
    "  new create(env: Env) =>\n"
    "    add_rhs[U32](1); add_rhs[String](1)\n"
    "    lt_lhs[U32](1); lt_lhs[String](1)\n";

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR | MUTATE_OP_ROR;
  DO(test_compile(src, "ir"));
}
