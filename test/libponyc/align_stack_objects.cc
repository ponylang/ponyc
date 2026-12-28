#include <gtest/gtest.h>

#include <string>

#include <lto_attributes.h>

#include "llvm_config_begin.h"
#include <align_stack_objects.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include "llvm_config_end.h"

namespace
{

class AlignStackObjectsTest : public testing::Test
{
protected:
  llvm::LLVMContext ctx;
  std::unique_ptr<llvm::Module> module;

  // Runs the pass on a function @f that has the stack slot `slot`, uses it and
  // ends with `call`.
  void run(const char* target, const std::string& slot, const char* call)
  {
    std::string ir = std::string(target) + R"(
      declare void @use(ptr captures(none))
      declare void @next(i64)
      declare void @llvm.lifetime.start.p0(ptr)
      declare void @llvm.lifetime.end.p0(ptr)
      define void @f(i64 %n) {
        %object = )" + slot + R"(
        call void @llvm.lifetime.start.p0(ptr %object)
        store i64 %n, ptr %object, align 32
        call void @use(ptr %object)
        call void @llvm.lifetime.end.p0(ptr %object)
    )" + call + R"(
        ret void
      }
    )";
    llvm::SMDiagnostic diagnostic;
    module = llvm::parseAssemblyString(ir, diagnostic, ctx);
    ASSERT_NE(nullptr, module) << diagnostic.getMessage().str();

    llvm::PassBuilder passes;
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager sccs;
    llvm::ModuleAnalysisManager modules;
    passes.registerModuleAnalyses(modules);
    passes.registerCGSCCAnalyses(sccs);
    passes.registerFunctionAnalyses(functions);
    passes.registerLoopAnalyses(loops);
    passes.crossRegisterProxies(loops, functions, sccs, modules);
    llvm::ModulePassManager module_passes;
    module_passes.addPass(llvm::createModuleToFunctionPassAdaptor(
      pony::AlignStackObjects()));
    module_passes.run(*module, modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  }

  llvm::AllocaInst* slot()
  {
    for(auto& inst : llvm::instructions(*module->getFunction("f")))
      if(auto* found = llvm::dyn_cast<llvm::AllocaInst>(&inst))
        return found;
    return nullptr;
  }

  uint64_t slot_size()
  {
    return slot()->getAllocationSize(module->getDataLayout())
      ->getFixedValue();
  }
};

const char* const x86_64 =
  "target datalayout = \"e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-"
  "i128:128-f80:128-n8:16:32:64-S128\"\n"
  "target triple = \"x86_64-unknown-linux-gnu\"\n";
const char* const aarch64 =
  "target datalayout = \"e-m:e-p270:32:32-p271:32:32-p272:64:64-i8:8:32-"
  "i16:16:32-i64:64-i128:128-n32:64-S128-Fn32\"\n"
  "target triple = \"aarch64-unknown-linux-gnu\"\n";
const char* const object = "alloca i8, i64 32, align 32";
const char* const jump =
  "tail call void @next(i64 %n) \"" PONY_ATTR_GC_JUMP "\"";

TEST_F(AlignStackObjectsTest, AlignsTheAddressInABiggerSlot)
{
  ASSERT_NO_FATAL_FAILURE(run(x86_64, object, jump));
  ASSERT_NE(nullptr, slot());
  EXPECT_EQ(16u, slot()->getAlign().value());
  EXPECT_EQ(48u, slot_size());

  // slot + 16, rounded down to a multiple of 32.
  llvm::IntrinsicInst* aligned = nullptr;
  for(auto& inst : llvm::instructions(*module->getFunction("f")))
  {
    if(auto* call = llvm::dyn_cast<llvm::IntrinsicInst>(&inst))
      if(call->getIntrinsicID() == llvm::Intrinsic::ptrmask)
        aligned = call;
  }
  ASSERT_NE(nullptr, aligned);
  EXPECT_EQ(-32, llvm::cast<llvm::ConstantInt>(aligned->getArgOperand(1))
    ->getSExtValue());
  llvm::APInt offset(64, 0);
  EXPECT_EQ(slot(), aligned->getArgOperand(0)->
    stripAndAccumulateConstantOffsets(module->getDataLayout(), offset, true));
  EXPECT_EQ(16u, offset.getZExtValue());

  size_t lifetimes = 0;
  size_t uses = 0;
  for(auto& inst : llvm::instructions(*module->getFunction("f")))
  {
    if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
    {
      EXPECT_EQ(aligned, store->getPointerOperand());
      uses++;
    }
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if((call == nullptr) || (call->getCalledFunction() == nullptr))
      continue;
    if(llvm::isa<llvm::LifetimeIntrinsic>(call))
    {
      EXPECT_EQ(slot(), call->getArgOperand(0));
      lifetimes++;
    }
    else if(call->getCalledFunction()->getName() == "use")
    {
      EXPECT_EQ(aligned, call->getArgOperand(0));
      uses++;
    }
  }
  EXPECT_EQ(2u, lifetimes);
  EXPECT_EQ(2u, uses);
}

TEST_F(AlignStackObjectsTest, LeavesOtherSlotsAlone)
{
  const struct
  {
    const char* what;
    const char* target;
    const char* slot;
    const char* call;
  } cases[] =
  {
    {"other target", aarch64, object, jump},
    {"call without the mark", x86_64, object, "tail call void @next(i64 %n)"},
    {"marked call that isn't a tail call", x86_64, object,
      "call void @next(i64 %n) \"" PONY_ATTR_GC_JUMP "\""},
    {"alignment of the stack", x86_64, "alloca i8, i64 32, align 16", jump},
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.what);
    ASSERT_NO_FATAL_FAILURE(run(c.target, c.slot, c.call));
    ASSERT_NE(nullptr, slot());
    EXPECT_EQ("object", slot()->getName());
    EXPECT_EQ(32u, slot_size());
  }
}

} // namespace
