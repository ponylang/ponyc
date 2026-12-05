#include <gtest/gtest.h>

#include <memory>
#include <set>
#include <string>

#include "llvm_config_begin.h"
#include <inline_remaining_alloc.h>
#include <ponylto_plugin.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Plugins/PassPlugin.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include "llvm_config_end.h"

namespace
{

// The allocators that InlineRemainingAllocPass inlines.
const std::set<std::string> allocators =
  {"pony_alloc", "pony_alloc_small", "pony_alloc_small_shared_start"};

// Each allocator is noinline, as in actor.c, and returns the result of a call
// to the external @heap_alloc. LLVM can't remove that call, so the pipelines
// can't fold an allocator call away before the late passes run. @f calls each
// allocator once and stores the results, so HeapToStack leaves the calls in
// place.
const char* ir = R"IR(
declare ptr @heap_alloc(ptr, i64)

define ptr @pony_alloc(ptr %ctx, i64 %size) noinline {
  %p = call ptr @heap_alloc(ptr %ctx, i64 %size)
  ret ptr %p
}

define ptr @pony_alloc_small(ptr %ctx, i32 %sizeclass) noinline {
  %size = zext i32 %sizeclass to i64
  %p = call ptr @heap_alloc(ptr %ctx, i64 %size)
  ret ptr %p
}

define ptr @pony_alloc_small_shared_start(ptr %ctx, i32 %sizeclass) noinline {
  %size = zext i32 %sizeclass to i64
  %p = call ptr @heap_alloc(ptr %ctx, i64 %size)
  ret ptr %p
}

define void @f(ptr %ctx, ptr %out) {
  %a = call ptr @pony_alloc(ptr %ctx, i64 64)
  store ptr %a, ptr %out
  %b = call ptr @pony_alloc_small(ptr %ctx, i32 1)
  %out1 = getelementptr ptr, ptr %out, i64 1
  store ptr %b, ptr %out1
  %c = call ptr @pony_alloc_small_shared_start(ptr %ctx, i32 2)
  %out2 = getelementptr ptr, ptr %out, i64 2
  store ptr %c, ptr %out2
  ret void
}
)IR";

class InlineRemainingAllocTest : public testing::Test
{
protected:
  llvm::LLVMContext context;
  std::unique_ptr<llvm::Module> module;

  void SetUp() override
  {
    llvm::SMDiagnostic diagnostic;
    module = llvm::parseAssemblyString(ir, diagnostic, context);
    if(module == nullptr)
    {
      std::string message;
      llvm::raw_string_ostream out(message);
      diagnostic.print("inline_remaining_alloc", out);
      FAIL() << message;
    }
  }

  // The allocators that some instruction in the module still calls directly.
  std::set<std::string> called_allocators()
  {
    std::set<std::string> called;
    for(llvm::Function& fun : *module)
      for(llvm::BasicBlock& block : fun)
        for(llvm::Instruction& inst : block)
          if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
            if(llvm::Function* callee = call->getCalledFunction())
              if(allocators.count(callee->getName().str()) > 0)
                called.insert(callee->getName().str());
    return called;
  }

  // The number of calls to @heap_alloc in @f.
  size_t heap_allocs_in_f()
  {
    size_t count = 0;
    for(llvm::BasicBlock& block : *module->getFunction("f"))
      for(llvm::Instruction& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(llvm::Function* callee = call->getCalledFunction())
            if(callee->getName() == "heap_alloc")
              count++;
    return count;
  }

  // Runs the post-link pipeline at O3, as lld runs it for a release build, with
  // libponylto's passes registered.
  void run_pipeline(bool thin)
  {
    llvm::PassBuilder PB;
    getPonyLTOPluginInfo().RegisterPassBuilderCallbacks(PB);
    llvm::LoopAnalysisManager LAM;
    llvm::FunctionAnalysisManager FAM;
    llvm::CGSCCAnalysisManager CGAM;
    llvm::ModuleAnalysisManager MAM;
    FAM.registerPass([&] { return PB.buildDefaultAAPipeline(); });
    PB.registerModuleAnalyses(MAM);
    PB.registerCGSCCAnalyses(CGAM);
    PB.registerFunctionAnalyses(FAM);
    PB.registerLoopAnalyses(LAM);
    PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);
    llvm::ModulePassManager MPM = thin ?
      PB.buildThinLTODefaultPipeline(llvm::OptimizationLevel::O3, nullptr) :
      PB.buildLTODefaultPipeline(llvm::OptimizationLevel::O3, nullptr);
    MPM.run(*module, MAM);
  }
};

}

TEST_F(InlineRemainingAllocTest, PassInlinesEveryListedAllocator)
{
  ASSERT_EQ(allocators, called_allocators());

  llvm::ModuleAnalysisManager MAM;
  llvm::PassBuilder PB;
  PB.registerModuleAnalyses(MAM);
  llvm::ModulePassManager MPM;
  MPM.addPass(pony::InlineRemainingAllocPass());
  MPM.run(*module, MAM);

  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(std::set<std::string>(), called_allocators());
  EXPECT_EQ(3u, heap_allocs_in_f());
  for(const std::string& name : allocators)
    EXPECT_FALSE(module->getFunction(name)->hasFnAttribute(
      llvm::Attribute::NoInline)) << name;
}

TEST_F(InlineRemainingAllocTest, FullLtoPipelineInlinesEveryListedAllocator)
{
  run_pipeline(false);

  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(std::set<std::string>(), called_allocators());
  EXPECT_EQ(3u, heap_allocs_in_f());
}

TEST_F(InlineRemainingAllocTest, ThinLtoPipelineInlinesEveryListedAllocator)
{
  run_pipeline(true);

  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(std::set<std::string>(), called_allocators());
  EXPECT_EQ(3u, heap_allocs_in_f());
}
