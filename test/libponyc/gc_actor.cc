#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include <lto_attributes.h>
#include <runtime_names.h>

#include "polled_loops.h"

#include "llvm_config_begin.h"
#include <gc_actor.h>
#include <ponylto_plugin.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassInstrumentation.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Plugins/PassPlugin.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Transforms/IPO/ArgumentPromotion.h>
#include <llvm/Transforms/IPO/Inliner.h>
#include "llvm_config_end.h"

namespace
{

#define GENERATED "\"" PONY_ATTR_GENERATED "\""
#define TAIL_DISPATCH "\"" PONY_ATTR_GC_TAIL_DISPATCH "\""
#define ACTOR_COPY "\"" PONY_ATTR_GC_ACTOR_COPY "\""
#define CTX_COPY "\"" PONY_ATTR_PONY_CTX_COPY "\""

class GcActorTest : public testing::Test
{
protected:
  llvm::LLVMContext ctx;
  std::unique_ptr<llvm::Module> module;

  struct Analyses
  {
    llvm::PassBuilder passes;
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager sccs;
    llvm::ModuleAnalysisManager modules;

    explicit Analyses(llvm::PassInstrumentationCallbacks* callbacks = nullptr)
    : passes(nullptr, llvm::PipelineTuningOptions(), std::nullopt, callbacks)
    {
      passes.registerModuleAnalyses(modules);
      passes.registerCGSCCAnalyses(sccs);
      passes.registerFunctionAnalyses(functions);
      passes.registerLoopAnalyses(loops);
      passes.crossRegisterProxies(loops, functions, sccs, modules);
    }
  };

  void parse(const std::string& ir)
  {
    llvm::SMDiagnostic diagnostic;
    module = llvm::parseAssemblyString(ir, diagnostic, ctx);
    ASSERT_NE(nullptr, module) << diagnostic.getMessage().str();
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  }

  void run_keep()
  {
    Analyses analyses;
    llvm::ModulePassManager pm;
    pm.addPass(pony::KeepGcActor());
    pm.run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  }

  void run_inline(bool unswitch_hoisted_loops = false)
  {
    Analyses analyses;
    llvm::FunctionPassManager fpm;
    fpm.addPass(pony::InlineGcActor(unswitch_hoisted_loops));
    llvm::ModulePassManager pm;
    pm.addPass(llvm::createModuleToFunctionPassAdaptor(std::move(fpm)));
    pm.run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  }

  static size_t count_calls(const llvm::Function& fn, llvm::StringRef name)
  {
    size_t n = 0;
    for(const llvm::BasicBlock& bb : fn)
    {
      for(const llvm::Instruction& inst : bb)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call != nullptr && call->getCalledFunction() != nullptr &&
          call->getCalledFunction()->getName() == name)
          n++;
      }
    }
    return n;
  }

  static size_t count_loads_in_loops(llvm::Function& fn)
  {
    llvm::DominatorTree dt(fn);
    llvm::LoopInfo li(dt);
    size_t n = 0;
    for(llvm::BasicBlock& bb : fn)
    {
      if(li.getLoopFor(&bb) == nullptr)
        continue;
      for(llvm::Instruction& inst : bb)
      {
        if(llvm::isa<llvm::LoadInst>(&inst))
          n++;
      }
    }
    return n;
  }

  static size_t count_calls_in_loops(llvm::Function& fn, llvm::StringRef name)
  {
    llvm::DominatorTree dt(fn);
    llvm::LoopInfo li(dt);
    size_t n = 0;
    for(llvm::BasicBlock& bb : fn)
    {
      if(li.getLoopFor(&bb) == nullptr)
        continue;
      for(llvm::Instruction& inst : bb)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call != nullptr && call->getCalledFunction() != nullptr &&
          call->getCalledFunction()->getName() == name)
          n++;
      }
    }
    return n;
  }

  static std::string function_text(const llvm::Function& fn)
  {
    std::string text;
    llvm::raw_string_ostream out(text);
    fn.print(out);
    return text;
  }
};

static const char* const runtime_defs = R"(
  @sched_tls = external thread_local global ptr

  define available_externally ptr @pony_ctx() nounwind willreturn memory(none) {
  entry:
    %p = load ptr, ptr @sched_tls
    ret ptr %p
  }

  define available_externally ptr @ponyint_gc_actor(ptr %ctx)
    nounwind willreturn memory(argmem: read) {
  entry:
    %cur = getelementptr inbounds i8, ptr %ctx, i64 8
    %actor = load ptr, ptr %cur
    ret ptr %actor
  }

  define void @ponyint_become(ptr %ctx, ptr %actor) {
  entry:
    %cur = getelementptr inbounds i8, ptr %ctx, i64 8
    store ptr %actor, ptr %cur
    ret void
  }
)";

TEST_F(GcActorTest, KeepMarksCallsNoInlineInternalizesAndAddsNoIPA)
{
  ASSERT_NO_FATAL_FAILURE(parse(std::string(runtime_defs) + R"(
    declare void @sink(ptr)
    define void @f() )" GENERATED R"( {
    entry:
      %ctx = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      ret void
    }
    define void @optnone_f() optnone noinline )" GENERATED R"( {
    entry:
      %ctx = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      ret void
    }
  )"));

  ASSERT_NO_FATAL_FAILURE(run_keep());

  auto* actor_fn = module->getFunction(PONY_GC_ACTOR_NAME);
  auto* ctx_fn = module->getFunction("pony_ctx");
  auto* become_fn = module->getFunction("ponyint_become");
  ASSERT_NE(nullptr, actor_fn);
  ASSERT_NE(nullptr, ctx_fn);
  ASSERT_NE(nullptr, become_fn);
  EXPECT_TRUE(actor_fn->hasInternalLinkage());
  EXPECT_TRUE(actor_fn->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_TRUE(ctx_fn->hasInternalLinkage());
  EXPECT_TRUE(become_fn->hasFnAttribute(llvm::Attribute::NoInline));

  auto check_noinline = [](llvm::Function& fn, bool expected) {
    for(llvm::BasicBlock& bb : fn)
    {
      for(llvm::Instruction& inst : bb)
      {
        auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr)
          continue;
        llvm::StringRef name = call->getCalledFunction()->getName();
        if(name == PONY_GC_ACTOR_NAME || name == "pony_ctx")
          EXPECT_EQ(expected, call->isNoInline())
            << fn.getName().str() << " -> " << name.str();
      }
    }
  };
  check_noinline(*module->getFunction("f"), true);
  check_noinline(*module->getFunction("optnone_f"), false);
}

TEST_F(GcActorTest, KeepHoldsCtxWhenGcActorIsDeclaration)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    @sched_tls = external thread_local global ptr
    define available_externally ptr @pony_ctx()
      nounwind willreturn memory(none) {
    entry:
      %p = load ptr, ptr @sched_tls
      ret ptr %p
    }
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    define void @ponyint_become(ptr %ctx, ptr %actor) {
    entry:
      ret void
    }
    declare void @sink(ptr)
    define void @f(i64 %n) )" GENERATED R"( {
    entry:
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %ctx = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }
  )"));

  Analyses analyses;
  llvm::ModulePassManager pm;
  pm.addPass(pony::KeepGcActor());
  llvm::CGSCCPassManager cgpm;
  cgpm.addPass(llvm::InlinerPass());
  pm.addPass(llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(cgpm)));
  llvm::FunctionPassManager fpm;
  fpm.addPass(pony::InlineGcActor());
  pm.addPass(llvm::createModuleToFunctionPassAdaptor(std::move(fpm)));
  pm.run(*module, analyses.modules);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  auto* f = module->getFunction("f");
  EXPECT_EQ(0u, count_calls_in_loops(*f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_loads_in_loops(*f));
  EXPECT_EQ(1u, count_calls(*f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_calls(*f, "pony_ctx"));

  // Even when both ponyint_gc_actor and pony_ctx are declarations, KeepGcActor
  // still holds a defined ponyint_become noinline.
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    define void @ponyint_become(ptr %ctx, ptr %actor) {
    entry:
      ret void
    }
    declare void @sink(ptr)
    define void @g(ptr %act) )" GENERATED R"( {
    entry:
      %ctx = call ptr @pony_ctx()
      call void @ponyint_become(ptr %ctx, ptr %act)
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      ret void
    }
  )"));
  ASSERT_NO_FATAL_FAILURE(run_keep());
  auto* become_fn = module->getFunction(PONY_BECOME_NAME);
  ASSERT_NE(nullptr, become_fn);
  EXPECT_TRUE(become_fn->hasFnAttribute(llvm::Attribute::NoInline));
}

TEST_F(GcActorTest, KeepClonesAvailableExternallyWhenAddressTaken)
{
  ASSERT_NO_FATAL_FAILURE(parse(std::string(runtime_defs) + R"(
    @fn_ptrs = global [2 x ptr] [ptr @ponyint_gc_actor, ptr @pony_ctx]
    ; Pre-existing colliding names force LLVM to uniquify the clones (.1).
    define void @"ponyint_gc_actor.gc_actor_copy"() { ret void }
    define void @"pony_ctx.gc_ctx_copy"() { ret void }
    declare void @sink(ptr)
    define void @f(i64 %n) )" GENERATED R"( {
    entry:
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %ctx = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }
  )"));

  ASSERT_NO_FATAL_FAILURE(run_keep());

  auto* actor_fn = module->getFunction(PONY_GC_ACTOR_NAME);
  auto* ctx_fn = module->getFunction("pony_ctx");
  ASSERT_NE(nullptr, actor_fn);
  ASSERT_NE(nullptr, ctx_fn);
  // Public symbols retain available_externally linkage for pointer identity.
  EXPECT_TRUE(actor_fn->hasAvailableExternallyLinkage());
  EXPECT_TRUE(ctx_fn->hasAvailableExternallyLinkage());

  llvm::Function* actor_copy = nullptr;
  llvm::Function* ctx_copy = nullptr;
  for(llvm::Function& fn : *module)
  {
    if(fn.hasFnAttribute(PONY_ATTR_GC_ACTOR_COPY))
      actor_copy = &fn;
    if(fn.hasFnAttribute(PONY_ATTR_PONY_CTX_COPY))
      ctx_copy = &fn;
  }
  ASSERT_NE(nullptr, actor_copy);
  ASSERT_NE(nullptr, ctx_copy);
  EXPECT_TRUE(actor_copy->hasInternalLinkage());
  EXPECT_TRUE(actor_copy->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_TRUE(ctx_copy->hasInternalLinkage());

  ASSERT_NO_FATAL_FAILURE(run_inline());

  auto* f = module->getFunction("f");
  EXPECT_EQ(0u, count_calls(*f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_calls(*f, actor_copy->getName()));
  EXPECT_EQ(0u, count_calls(*f, "pony_ctx"));
  EXPECT_EQ(0u, count_calls(*f, ctx_copy->getName()));
  EXPECT_EQ(0u, count_loads_in_loops(*f));
}

TEST_F(GcActorTest, KeepPreventsArgumentPromotionBeforeInline)
{
  ASSERT_NO_FATAL_FAILURE(parse(std::string(runtime_defs) + R"(
    declare void @sink(ptr)
    define void @f(i64 %n) )" GENERATED R"( {
    entry:
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %ctx = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }
  )"));

  Analyses analyses;
  llvm::ModulePassManager pm;
  pm.addPass(pony::KeepGcActor());
  llvm::CGSCCPassManager cgpm;
  cgpm.addPass(llvm::ArgumentPromotionPass());
  pm.addPass(llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(cgpm)));
  llvm::FunctionPassManager fpm;
  fpm.addPass(pony::InlineGcActor());
  pm.addPass(llvm::createModuleToFunctionPassAdaptor(std::move(fpm)));
  pm.run(*module, analyses.modules);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  auto* f = module->getFunction("f");
  EXPECT_EQ(0u, count_calls(*f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_calls(*f, "pony_ctx"));
  EXPECT_EQ(0u, count_loads_in_loops(*f));
}

TEST_F(GcActorTest, InlineSkipsOptNoneFunctions)
{
  ASSERT_NO_FATAL_FAILURE(parse(std::string(runtime_defs) + R"(
    declare void @sink(ptr)
    define void @optnone_f(i64 %n) optnone noinline )" GENERATED R"( {
    entry:
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %ctx = call ptr @pony_ctx() noinline
      %a = call ptr @ponyint_gc_actor(ptr %ctx) noinline
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }
  )"));

  auto* f = module->getFunction("optnone_f");
  std::string before = function_text(*f);
  ASSERT_NO_FATAL_FAILURE(run_inline());
  EXPECT_EQ(before, function_text(*f));
}

TEST_F(GcActorTest, InlineSkipsNonGeneratedMainTailDispatchAndBecome)
{
  ASSERT_NO_FATAL_FAILURE(parse(std::string(runtime_defs) + R"(
    declare void @sink(ptr)

    define void @not_generated(i64 %n) {
    entry:
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %ctx = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define i32 @main(i64 %n) )" GENERATED R"( {
    entry:
      %ctx = call ptr @pony_ctx()
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret i32 0
    }

    define void @tail_disp(i64 %n) )" GENERATED " " TAIL_DISPATCH R"( {
    entry:
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %ctx = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @switches_actor(i64 %n, ptr %act) )" GENERATED R"( {
    entry:
      %ctx = call ptr @pony_ctx()
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      call void @ponyint_become(ptr %ctx, ptr %act)
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @mismatched_become(i64 %n, i64 %raw_act) )" GENERATED R"( {
    entry:
      %ctx = call ptr @pony_ctx()
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      call void (ptr, i64) @ponyint_become(ptr %ctx, i64 %raw_act)
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }
  )"));

  // Include InlinerPass to verify KeepGcActor keeps ponyint_become uninlined.
  Analyses analyses;
  llvm::ModulePassManager pm;
  pm.addPass(pony::KeepGcActor());
  llvm::CGSCCPassManager cgpm;
  cgpm.addPass(llvm::InlinerPass());
  pm.addPass(llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(cgpm)));
  llvm::FunctionPassManager fpm;
  fpm.addPass(pony::InlineGcActor());
  pm.addPass(llvm::createModuleToFunctionPassAdaptor(std::move(fpm)));
  pm.run(*module, analyses.modules);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  for(const char* name :
    {"not_generated", "main", "tail_disp", "switches_actor",
     "mismatched_become"})
  {
    auto* f = module->getFunction(name);
    ASSERT_NE(nullptr, f) << name;
    EXPECT_EQ(0u, count_calls(*f, PONY_GC_ACTOR_NAME)) << name;
    EXPECT_GE(count_loads_in_loops(*f), 1u)
      << "actor load should stay inside loop in " << name;
  }
}

TEST_F(GcActorTest, InlineHoistsPonyCtxAndStripsContextualAttrsAndMetadata)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    declare void @sink(ptr)
    declare void @use_slot(ptr)

    define void @f(i64 %n, i1 %cond) )" GENERATED R"( {
    entry:
      %slot = alloca i64
      call void @use_slot(ptr %slot)
      br label %header
    header:
      %i = phi i64 [ 0, %entry ], [ %next, %latch ]
      br i1 %cond, label %then, label %latch
    then:
      %ctx = call nonnull noundef dereferenceable(64) ptr @pony_ctx(),
        !pony.custom !0
      %a = call nonnull noundef dereferenceable(64) ptr @ponyint_gc_actor(
        ptr noundef dereferenceable(64) %ctx), !pony.custom !0
      call void @sink(ptr %a)
      br label %latch
    latch:
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %header
    exit:
      ret void
    }
    !0 = !{!"guard"}
  )"));

  ASSERT_NO_FATAL_FAILURE(run_inline());

  auto* f = module->getFunction("f");
  EXPECT_EQ(0u, count_calls_in_loops(*f, "pony_ctx"));
  EXPECT_EQ(0u, count_calls_in_loops(*f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(1u, count_calls(*f, "pony_ctx"));
  EXPECT_EQ(1u, count_calls(*f, PONY_GC_ACTOR_NAME));
  EXPECT_TRUE(llvm::isa<llvm::AllocaInst>(&f->getEntryBlock().front()));

  for(const llvm::Instruction& inst : f->getEntryBlock())
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if(call == nullptr || call->getCalledFunction() == nullptr)
      continue;
    llvm::StringRef name = call->getCalledFunction()->getName();
    if(name == "pony_ctx" || name == PONY_GC_ACTOR_NAME)
    {
      EXPECT_EQ(nullptr, call->getMetadata("pony.custom")) << name.str();
      EXPECT_FALSE(call->hasRetAttr(llvm::Attribute::NonNull)) << name.str();
      EXPECT_FALSE(call->hasRetAttr(llvm::Attribute::NoUndef)) << name.str();
      EXPECT_FALSE(call->hasRetAttr(llvm::Attribute::Dereferenceable))
        << name.str();
      if(call->arg_size() >= 1)
      {
        EXPECT_FALSE(call->paramHasAttr(0, llvm::Attribute::NoUndef));
        EXPECT_FALSE(call->paramHasAttr(0, llvm::Attribute::Dereferenceable));
      }
    }
  }
}

TEST_F(GcActorTest, InlineHoistsThroughPhiAndSelectAndReusesDominatingCtx)
{
  ASSERT_NO_FATAL_FAILURE(parse(std::string(runtime_defs) + R"(
    declare void @sink(ptr)
    declare void @write_mem(ptr)

    define void @phi_and_select(i1 %c1, i1 %c2, i64 %n) )" GENERATED R"( {
    entry:
      br i1 %c1, label %b1, label %b2
    b1:
      %p1 = call ptr @pony_ctx()
      br label %join
    b2:
      %p2 = call ptr @pony_ctx()
      br label %join
    join:
      %phi_ctx = phi ptr [ %p1, %b1 ], [ %p2, %b2 ]
      %p3 = call ptr @pony_ctx()
      %sel_ctx = select i1 %c2, ptr %phi_ctx, ptr %p3
      br label %loop
    loop:
      %i = phi i64 [ 0, %join ], [ %next, %loop ]
      %a = call ptr @ponyint_gc_actor(ptr %sel_ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @reuse_outer_ctx_with_mem_user(i64 %n) )" GENERATED R"( {
    entry:
      %c1 = call ptr @pony_ctx()
      %a1 = call ptr @ponyint_gc_actor(ptr %c1)
      call void @sink(ptr %a1)
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %c2 = call ptr @pony_ctx()
      %a2 = call ptr @ponyint_gc_actor(ptr %c2)
      call void @write_mem(ptr %c2)
      call void @sink(ptr %a2)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @reuse_dest_ctx(i64 %n) )" GENERATED R"( {
    entry:
      %c0 = call ptr @pony_ctx()
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %a = call ptr @ponyint_gc_actor(ptr %c0)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @phi_in_multi_phi_dest(i1 %c, i64 %n) )" GENERATED R"( {
    entry:
      br i1 %c, label %b1, label %b2
    b1:
      %p1 = call ptr @pony_ctx()
      br label %join
    b2:
      %p2 = call ptr @pony_ctx()
      br label %join
    join:
      %tag = phi i64 [ 1, %b1 ], [ 2, %b2 ]
      %phi_ctx = phi ptr [ %p1, %b1 ], [ %p2, %b2 ]
      br label %loop
    loop:
      %i = phi i64 [ 0, %join ], [ %next, %loop ]
      %a = call ptr @ponyint_gc_actor(ptr %phi_ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @loop_select_reuses_dest_ctx(i1 %c, i64 %n) )" GENERATED R"( {
    entry:
      %c0 = call ptr @pony_ctx()
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %sel = select i1 %c, ptr %c0, ptr %c0
      %a = call ptr @ponyint_gc_actor(ptr %sel)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @multi_entry_phi_hoists_leaf(i1 %c, i64 %n) )" GENERATED R"( {
    entry:
      br i1 %c, label %e1, label %e2
    e1:
      %p1 = call ptr @pony_ctx()
      br label %header
    e2:
      %p2 = call ptr @pony_ctx()
      br label %header
    header:
      %i = phi i64 [ 0, %e1 ], [ 1, %e2 ], [ %next, %header ]
      %hctx = phi ptr [ %p1, %e1 ], [ %p2, %e2 ], [ %hctx, %header ]
      %a = call ptr @ponyint_gc_actor(ptr %hctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %header
    exit:
      ret void
    }
  )"));

  ASSERT_NO_FATAL_FAILURE(run_keep());
  ASSERT_NO_FATAL_FAILURE(run_inline());

  for(const char* name :
    {"phi_and_select", "reuse_outer_ctx_with_mem_user", "reuse_dest_ctx",
     "phi_in_multi_phi_dest", "loop_select_reuses_dest_ctx",
     "multi_entry_phi_hoists_leaf"})
  {
    auto* f = module->getFunction(name);
    ASSERT_NE(nullptr, f) << name;
    EXPECT_EQ(0u, count_calls(*f, PONY_GC_ACTOR_NAME)) << name;
    EXPECT_EQ(0u, count_calls(*f, "pony_ctx")) << name;
    EXPECT_EQ(0u, count_loads_in_loops(*f)) << name;
  }
}

TEST_F(GcActorTest, InlineDispatchUsesArgZeroAndDoesNotSpeculateAcrossArms)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    declare void @sink(ptr)

    define void @siblings(i1 %cond) )" GENERATED R"( {
    entry:
      br i1 %cond, label %left, label %right
    left:
      %c1 = call ptr @pony_ctx()
      %a1 = call ptr @ponyint_gc_actor(ptr %c1)
      call void @sink(ptr %a1)
      ret void
    right:
      %c2 = call ptr @pony_ctx()
      %a2 = call ptr @ponyint_gc_actor(ptr %c2)
      call void @sink(ptr %a2)
      ret void
    }

    define void @"Actor$Dispatch"(ptr %ctx, i32 %id, i64 %n) )" GENERATED R"( {
    entry:
      switch i32 %id, label %fast [
        i32 1, label %arm1
        i32 2, label %arm2
      ]
    fast:
      ret void
    arm1:
      %c_nonloop = call ptr @pony_ctx() noinline
      %a1 = call ptr @ponyint_gc_actor(ptr %c_nonloop)
      call void @sink(ptr %a1)
      ret void
    arm2:
      br label %loop
    loop:
      %i = phi i64 [ 0, %arm2 ], [ %next, %loop ]
      %a2 = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a2)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @"SingleEntry$Dispatch"(ptr %ctx) )" GENERATED R"( {
    entry:
      %c = call ptr @pony_ctx() noinline
      %a = call ptr @ponyint_gc_actor(ptr %c)
      call void @sink(ptr %a)
      ret void
    }

    define void @"CtxOnly$Dispatch"(ptr %ctx) )" GENERATED R"( {
    entry:
      %c = call ptr @pony_ctx() noinline
      call void @sink(ptr %c)
      ret void
    }

    define void @"NonPtr$Dispatch"(i64 %not_ptr, i64 %n) )" GENERATED R"( {
    entry:
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %c = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %c)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }
  )"));

  ASSERT_NO_FATAL_FAILURE(run_inline());

  auto* siblings = module->getFunction("siblings");
  EXPECT_EQ(2u, count_calls(*siblings, PONY_GC_ACTOR_NAME));
  for(const llvm::Instruction& inst : siblings->getEntryBlock())
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call != nullptr && call->getCalledFunction() != nullptr)
      EXPECT_NE(PONY_GC_ACTOR_NAME, call->getCalledFunction()->getName());
  }

  auto* disp = module->getFunction("Actor$Dispatch");
  EXPECT_EQ(0u, count_calls(*disp, "pony_ctx"));
  EXPECT_EQ(0u, count_calls_in_loops(*disp, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(2u, count_calls(*disp, PONY_GC_ACTOR_NAME));
  for(const llvm::Instruction& inst : disp->getEntryBlock())
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call != nullptr && call->getCalledFunction() != nullptr)
      EXPECT_NE(PONY_GC_ACTOR_NAME, call->getCalledFunction()->getName());
  }

  auto* single_disp = module->getFunction("SingleEntry$Dispatch");
  EXPECT_EQ(0u, count_calls(*single_disp, "pony_ctx"));
  EXPECT_EQ(1u, count_calls(*single_disp, PONY_GC_ACTOR_NAME));

  auto* ctx_only_disp = module->getFunction("CtxOnly$Dispatch");
  EXPECT_EQ(0u, count_calls(*ctx_only_disp, "pony_ctx"));

  // Non-pointer arg 0 is not treated as the dispatch context.
  auto* non_ptr = module->getFunction("NonPtr$Dispatch");
  EXPECT_EQ(0u, count_calls_in_loops(*non_ptr, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(1u, count_calls(*non_ptr, "pony_ctx"));
}

TEST_F(GcActorTest, InlineMergesDominatedCallsRetargetsDeclAndErasesDeadCtx)
{
  // Keep ponyint_gc_actor as a declaration so InlineGcActor skips EarlyCSE
  // and cannot mask dominated pony_ctx merging or dead held pony_ctx erasure.
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    declare void @sink(ptr)
    define void @merges_dominated_ctx_without_inlining() )" GENERATED R"( {
    entry:
      %c1 = call ptr @pony_ctx() noinline
      %a1 = call ptr @ponyint_gc_actor(ptr %c1)
      call void @sink(ptr %a1)
      %c2 = call ptr @pony_ctx() noinline
      %a2 = call ptr @ponyint_gc_actor(ptr %c2) noinline
      call void @sink(ptr %a2)
      ret void
    }
    define void @erases_unused_held_ctx() )" GENERATED R"( {
    entry:
      %dead = call ptr @pony_ctx() noinline
      ret void
    }
  )"));

  ASSERT_NO_FATAL_FAILURE(run_inline());
  auto* f1 = module->getFunction("merges_dominated_ctx_without_inlining");
  EXPECT_EQ(1u, count_calls(*f1, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(1u, count_calls(*f1, "pony_ctx"));
  auto* f_dead = module->getFunction("erases_unused_held_ctx");
  EXPECT_EQ(0u, count_calls(*f_dead, "pony_ctx"));

  // Dominating declaration merged with dominated defined copy retargets to the
  // defined copy and inlines it instead of leaving a noinline declaration.
  // Merging a held pony_ctx/ctx_copy into a non-noinline dominating pony_ctx
  // also records the dominating call for release and inlining.
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    @sched_tls = external thread_local global ptr
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    define internal ptr @ctx_copy() )" CTX_COPY R"( {
    entry:
      %p = load ptr, ptr @sched_tls
      ret ptr %p
    }
    define internal ptr @actor_copy(ptr %ctx) noipa )" ACTOR_COPY R"( {
    entry:
      %cur = getelementptr inbounds i8, ptr %ctx, i64 8
      %actor = load ptr, ptr %cur
      ret ptr %actor
    }
    declare void @sink(ptr)
    define void @retarget_decl_to_copy() )" GENERATED R"( {
    entry:
      %c1 = call ptr @pony_ctx()
      %dom = call ptr @ponyint_gc_actor(ptr %c1)
      call void @sink(ptr %dom)
      %c2 = call ptr @ctx_copy() noinline
      %sub = call ptr @actor_copy(ptr %c2) noinline
      call void @sink(ptr %sub)
      ret void
    }
  )"));

  ASSERT_NO_FATAL_FAILURE(run_inline());
  auto* f2 = module->getFunction("retarget_decl_to_copy");
  EXPECT_EQ(0u, count_calls(*f2, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_calls(*f2, "actor_copy"));
  EXPECT_EQ(0u, count_calls(*f2, "pony_ctx"));
  EXPECT_EQ(0u, count_calls(*f2, "ctx_copy"));
}

TEST_F(GcActorTest, InlineRestoresCanonicalCalleeWhenCopyIsNotInlineCompatible)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    define internal ptr @ctx_copy() "target-cpu"="other" )" CTX_COPY R"( {
    entry:
      ret ptr null
    }
    define internal ptr @actor_copy(ptr %ctx) "target-cpu"="other" noipa )"
    ACTOR_COPY R"( {
    entry:
      %cur = getelementptr inbounds i8, ptr %ctx, i64 8
      %actor = load ptr, ptr %cur
      ret ptr %actor
    }
    declare void @sink(ptr)
    define void @f() )" GENERATED R"( {
    entry:
      %c = call ptr @ctx_copy() noinline
      %a = call ptr @actor_copy(ptr %c) noinline
      call void @sink(ptr %a)
      ret void
    }
  )"));

  ASSERT_NO_FATAL_FAILURE(run_inline());

  auto* f = module->getFunction("f");
  EXPECT_EQ(0u, count_calls(*f, "actor_copy"));
  EXPECT_EQ(0u, count_calls(*f, "ctx_copy"));
  EXPECT_EQ(1u, count_calls(*f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(1u, count_calls(*f, "pony_ctx"));
  for(const llvm::Instruction& inst : f->getEntryBlock())
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if(call != nullptr && call->getCalledFunction() != nullptr)
    {
      llvm::StringRef name = call->getCalledFunction()->getName();
      if(name == PONY_GC_ACTOR_NAME || name == "pony_ctx")
        EXPECT_FALSE(call->isNoInline()) << name.str();
    }
  }
}

TEST_F(GcActorTest, InlineRejectsPoisonNullUndefAndUncheckedFfiPointers)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    declare void @sink(ptr)

    define void @bad_ptrs_in_loop_and_dom(i64 %n) )" GENERATED R"( {
    entry:
      %bad_p = call ptr @ponyint_gc_actor(ptr poison)
      call void @sink(ptr %bad_p)
      %bad_n = call ptr @ponyint_gc_actor(ptr null)
      call void @sink(ptr %bad_n)
      %bad_u = call ptr @ponyint_gc_actor(ptr undef)
      call void @sink(ptr %bad_u)
      %ctx = call ptr @pony_ctx()
      %ok = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %ok)
      br label %loop
    loop:
      %i = phi i64 [ 0, %entry ], [ %next, %loop ]
      %lp = call ptr @ponyint_gc_actor(ptr poison)
      %ln = call ptr @ponyint_gc_actor(ptr null)
      %lu = call ptr @ponyint_gc_actor(ptr undef)
      call void @sink(ptr %lp)
      call void @sink(ptr %ln)
      call void @sink(ptr %lu)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %loop
    exit:
      ret void
    }

    define void @guarded_ffi_arg(ptr %p, i64 %n) )" GENERATED R"( {
    entry:
      br label %header
    header:
      %i = phi i64 [ 0, %entry ], [ %next, %latch ]
      %is_null = icmp eq ptr %p, null
      br i1 %is_null, label %latch, label %use
    use:
      %a = call ptr @ponyint_gc_actor(ptr %p)
      call void @sink(ptr %a)
      br label %latch
    latch:
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %header
    exit:
      ret void
    }

    define void @distinct_ptrs(ptr %p1, ptr %p2) )" GENERATED R"( {
    entry:
      %a1 = call ptr @ponyint_gc_actor(ptr %p1)
      call void @sink(ptr %a1)
      %a2 = call ptr @ponyint_gc_actor(ptr %p2)
      call void @sink(ptr %a2)
      ret void
    }
  )"));

  std::string bad_before =
    function_text(*module->getFunction("bad_ptrs_in_loop_and_dom"));
  std::string guarded_before =
    function_text(*module->getFunction("guarded_ffi_arg"));
  std::string distinct_before =
    function_text(*module->getFunction("distinct_ptrs"));

  ASSERT_NO_FATAL_FAILURE(run_inline());

  EXPECT_EQ(bad_before,
    function_text(*module->getFunction("bad_ptrs_in_loop_and_dom")));
  EXPECT_EQ(guarded_before,
    function_text(*module->getFunction("guarded_ffi_arg")));
  EXPECT_EQ(distinct_before,
    function_text(*module->getFunction("distinct_ptrs")));
}

TEST_F(GcActorTest, InlineHandlesUnreachableBlocksAndMultiEntryLoopIdom)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    declare void @sink(ptr)

    define void @multi_entry(i1 %c, i64 %n) )" GENERATED R"( {
    entry:
      br i1 %c, label %e1, label %e2
    e1:
      br label %header
    e2:
      br label %header
    header:
      %i = phi i64 [ 0, %e1 ], [ 1, %e2 ], [ %next, %header ]
      %ctx = call ptr @pony_ctx()
      %a = call ptr @ponyint_gc_actor(ptr %ctx)
      call void @sink(ptr %a)
      %next = add i64 %i, 1
      %done = icmp eq i64 %next, %n
      br i1 %done, label %exit, label %header
    unreachable_bb:
      %uc = call ptr @pony_ctx()
      %ua = call ptr @ponyint_gc_actor(ptr %uc)
      call void @sink(ptr %ua)
      ret void
    exit:
      ret void
    }
  )"));

  ASSERT_NO_FATAL_FAILURE(run_inline());

  auto* f = module->getFunction("multi_entry");
  EXPECT_EQ(0u, count_calls_in_loops(*f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_calls_in_loops(*f, "pony_ctx"));
  bool found_in_entry = false;
  for(const llvm::Instruction& inst : f->getEntryBlock())
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call != nullptr && call->getCalledFunction() != nullptr &&
      call->getCalledFunction()->getName() == PONY_GC_ACTOR_NAME)
      found_in_entry = true;
  }
  EXPECT_TRUE(found_in_entry);
}

TEST_F(GcActorTest, InlinePreservesDebugInfoAndEhPadInsertionPoint)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
    declare i32 @__gxx_personality_v0(...)
    declare void @may_throw()
    declare void @sink(ptr)

    define void @eh_and_dbg(i64 %n) )" GENERATED R"(
      personality ptr @__gxx_personality_v0 !dbg !5 {
    entry:
      invoke void @may_throw()
        to label %ok unwind label %lpad, !dbg !8
    ok:
      ret void, !dbg !8
    lpad:
      %lp = landingpad { ptr, i32 } catch ptr null
      br label %loop, !dbg !8
    loop:
      %i = phi i64 [ 0, %lpad ], [ %next, %loop ]
      %ctx = call ptr @pony_ctx(), !dbg !8
      %a = call ptr @ponyint_gc_actor(ptr %ctx), !dbg !8
      call void @sink(ptr %a), !dbg !8
      %next = add i64 %i, 1, !dbg !8
      %done = icmp eq i64 %next, %n, !dbg !8
      br i1 %done, label %exit, label %loop, !dbg !8
    exit:
      ret void, !dbg !8
    }

    !llvm.dbg.cu = !{!0}
    !llvm.module.flags = !{!3, !4}
    !0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, )"
    R"(isOptimized: true, runtimeVersion: 0, emissionKind: FullDebug)
    !1 = !DIFile(filename: "t.pony", directory: "/tmp")
    !3 = !{i32 2, !"Debug Info Version", i32 3}
    !4 = !{i32 2, !"Dwarf Version", i32 4}
    !5 = distinct !DISubprogram(name: "eh_and_dbg", scope: !1, file: !1, )"
    R"(line: 1, type: !6, scopeLine: 1, spFlags: DISPFlagDefinition, unit: !0)
    !6 = !DISubroutineType(types: !7)
    !7 = !{null}
    !8 = !DILocation(line: 10, column: 1, scope: !5)
  )"));

  ASSERT_NO_FATAL_FAILURE(run_inline());

  auto* f = module->getFunction("eh_and_dbg");
  EXPECT_EQ(0u, count_calls_in_loops(*f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_calls_in_loops(*f, "pony_ctx"));
  bool found_actor_in_lpad = false;
  bool found_ctx_in_lpad = false;
  for(const llvm::BasicBlock& bb : *f)
  {
    if(bb.getName() != "lpad")
      continue;
    EXPECT_TRUE(llvm::isa<llvm::LandingPadInst>(&bb.front()));
    for(const llvm::Instruction& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr)
        continue;
      llvm::StringRef name = call->getCalledFunction()->getName();
      if(name == PONY_GC_ACTOR_NAME || name == "pony_ctx")
      {
        if(name == PONY_GC_ACTOR_NAME)
          found_actor_in_lpad = true;
        else
          found_ctx_in_lpad = true;
        EXPECT_TRUE(bool(call->getDebugLoc())) << name.str();
        EXPECT_EQ(0u, call->getDebugLoc().getLine()) << name.str();
        EXPECT_EQ(f->getSubprogram(), call->getDebugLoc().getScope())
          << name.str();
      }
    }
  }
  EXPECT_TRUE(found_actor_in_lpad);
  EXPECT_TRUE(found_ctx_in_lpad);

  // Inlining a defined callee with debug info into a debug-info caller when
  // the call site lacks !dbg must synthesize a valid DILocation.
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    define ptr @ponyint_gc_actor(ptr %ctx) !dbg !9 {
    entry:
      %cur = getelementptr inbounds i8, ptr %ctx, i64 8, !dbg !10
      %actor = load ptr, ptr %cur, !dbg !10
      ret ptr %actor, !dbg !10
    }
    declare ptr @pony_ctx() nounwind willreturn memory(none)
    declare void @sink(ptr)
    define void @caller_with_dbg() )" GENERATED R"( !dbg !5 {
    entry:
      %ctx = call ptr @pony_ctx(), !dbg !8
      %a = call ptr @ponyint_gc_actor(ptr %ctx) noinline, !dbg !8
      call void @sink(ptr %a), !dbg !8
      ret void, !dbg !8
    }

    !llvm.dbg.cu = !{!0}
    !llvm.module.flags = !{!3, !4}
    !0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, )"
    R"(isOptimized: true, runtimeVersion: 0, emissionKind: FullDebug)
    !1 = !DIFile(filename: "t.pony", directory: "/tmp")
    !3 = !{i32 2, !"Debug Info Version", i32 3}
    !4 = !{i32 2, !"Dwarf Version", i32 4}
    !5 = distinct !DISubprogram(name: "caller_with_dbg", scope: !1, )"
    R"(file: !1, line: 1, type: !6, scopeLine: 1, )"
    R"(spFlags: DISPFlagDefinition, unit: !0)
    !6 = !DISubroutineType(types: !7)
    !7 = !{null}
    !8 = !DILocation(line: 10, column: 1, scope: !5)
    !9 = distinct !DISubprogram(name: "ponyint_gc_actor", scope: !1, )"
    R"(file: !1, line: 20, type: !6, scopeLine: 20, )"
    R"(spFlags: DISPFlagDefinition, unit: !0)
    !10 = !DILocation(line: 21, column: 1, scope: !9)
  )"));

  // LLVM's IR verifier requires !dbg on the parsed call, so strip it after
  // parse() to exercise synthesis during inlining.
  auto* dbg_caller = module->getFunction("caller_with_dbg");
  for(llvm::Instruction& inst : dbg_caller->getEntryBlock())
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if(call != nullptr && call->getCalledFunction() != nullptr &&
      call->getCalledFunction()->getName() == PONY_GC_ACTOR_NAME)
      call->setDebugLoc(llvm::DebugLoc());
  }
  ASSERT_NO_FATAL_FAILURE(run_inline());
  EXPECT_EQ(0u, count_calls(*dbg_caller, PONY_GC_ACTOR_NAME));
}

TEST_F(GcActorTest, InlineUnswitchesHoistedPolledLoopOnlyWhenEnabled)
{
  const std::string body = R"(
    declare ptr @ponyint_gc_begin_mark(ptr, ptr)
    declare i1 @ponyint_gc_finish(ptr)

    define i64 @f(ptr %a, i64 %n) )" GENERATED R"( {
    entry:
      %empty = icmp eq i64 %n, 0
      br i1 %empty, label %exit, label %header
    header:
      %i = phi i64 [ 0, %entry ], [ %i.next, %latch ]
      %h = phi i64 [ 0, %entry ], [ %h.next, %latch ]
      %ctx = call ptr @pony_ctx() noinline
      %actor = call ptr @ponyint_gc_actor(ptr %ctx) noinline
      %used.p = getelementptr inbounds i8, ptr %actor, i64 184
      %next.p = getelementptr inbounds i8, ptr %actor, i64 192
      %u = load i64, ptr %used.p
      %nx = load i64, ptr %next.p
      %grown = icmp ugt i64 %u, %nx
      br i1 %grown, label %mark, label %body
    mark:
      %marking = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr null)
      %idle = icmp eq ptr %marking, null
      br i1 %idle, label %body, label %finish
    finish:
      %fin = call i1 @ponyint_gc_finish(ptr %marking)
      br label %body
    body:
      %p = getelementptr inbounds i8, ptr %a, i64 %i
      %byte = load i8, ptr %p
      %wide = zext i8 %byte to i64
      %h31 = mul i64 %h, 31
      %h.next = add i64 %h31, %wide
      %i.next = add i64 %i, 1
      br label %latch
    latch:
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %header
    exit:
      %res = phi i64 [ 0, %entry ], [ %h.next, %latch ]
      ret i64 %res
    }
  )";

  for(bool unswitch : {false, true})
  {
    SCOPED_TRACE(unswitch ? "unswitch=true" : "unswitch=false");
    ASSERT_NO_FATAL_FAILURE(parse(std::string(runtime_defs) + body));
    ASSERT_NO_FATAL_FAILURE(run_inline(unswitch));

    auto* f = module->getFunction("f");
    EXPECT_EQ(0u, count_calls(*f, PONY_GC_ACTOR_NAME));
    EXPECT_EQ(0u, count_calls(*f, "pony_ctx"));
    std::vector<PolledLoop> loops = polled_loops_of(*f);
    if(unswitch)
    {
      ASSERT_EQ(2u, loops.size());
      size_t polling = 0;
      for(const PolledLoop& loop : loops)
      {
        EXPECT_NE(loop.polls(), loop.runtime_unroll_disabled);
        polling += loop.polls();
      }
      EXPECT_EQ(1u, polling);
    }
    else
    {
      ASSERT_EQ(1u, loops.size());
      EXPECT_TRUE(loops[0].polls());
      EXPECT_FALSE(loops[0].runtime_unroll_disabled);
    }
  }

  // Also unswitches when ponyint_gc_actor is a declaration and nothing is
  // inlined.
  ASSERT_NO_FATAL_FAILURE(parse(
    std::string(
      "declare ptr @pony_ctx() nounwind willreturn memory(none)\n"
      "declare ptr @ponyint_gc_actor(ptr) nounwind willreturn "
      "memory(argmem: read)\n") + body));
  ASSERT_NO_FATAL_FAILURE(run_inline(/*unswitch_hoisted_loops=*/true));
  auto* f = module->getFunction("f");
  EXPECT_EQ(0u, count_calls_in_loops(*f, PONY_GC_ACTOR_NAME));
  std::vector<PolledLoop> loops = polled_loops_of(*f);
  ASSERT_EQ(2u, loops.size());

  // Merging a loop-contained call into a dominating entry-block call also
  // triggers unswitching when enabled.
  ASSERT_NO_FATAL_FAILURE(parse(std::string(runtime_defs) + R"(
    declare ptr @ponyint_gc_begin_mark(ptr, ptr)
    declare i1 @ponyint_gc_finish(ptr)
    declare void @use_actor(ptr) nounwind memory(inaccessiblemem: readwrite)
      ")" PONY_ATTR_NOALLOC R"("

    define i64 @dom_merge(ptr %a, i64 %n) )" GENERATED R"( {
    entry:
      %c0 = call ptr @pony_ctx() noinline
      %a0 = call ptr @ponyint_gc_actor(ptr %c0) noinline
      call void @use_actor(ptr %a0)
      %empty = icmp eq i64 %n, 0
      br i1 %empty, label %exit, label %header
    header:
      %i = phi i64 [ 0, %entry ], [ %i.next, %latch ]
      %h = phi i64 [ 0, %entry ], [ %h.next, %latch ]
      %ctx = call ptr @pony_ctx() noinline
      %actor = call ptr @ponyint_gc_actor(ptr %ctx) noinline
      %used.p = getelementptr inbounds i8, ptr %actor, i64 184
      %next.p = getelementptr inbounds i8, ptr %actor, i64 192
      %u = load i64, ptr %used.p
      %nx = load i64, ptr %next.p
      %grown = icmp ugt i64 %u, %nx
      br i1 %grown, label %mark, label %body
    mark:
      %marking = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr null)
      %idle = icmp eq ptr %marking, null
      br i1 %idle, label %body, label %finish
    finish:
      %fin = call i1 @ponyint_gc_finish(ptr %marking)
      br label %body
    body:
      %p = getelementptr inbounds i8, ptr %a, i64 %i
      %byte = load i8, ptr %p
      %wide = zext i8 %byte to i64
      %h31 = mul i64 %h, 31
      %h.next = add i64 %h31, %wide
      %i.next = add i64 %i, 1
      br label %latch
    latch:
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %header
    exit:
      %res = phi i64 [ 0, %entry ], [ %h.next, %latch ]
      ret i64 %res
    }
  )"));
  ASSERT_NO_FATAL_FAILURE(run_inline(/*unswitch_hoisted_loops=*/true));
  auto* dom_f = module->getFunction("dom_merge");
  EXPECT_EQ(0u, count_calls(*dom_f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_calls(*dom_f, "pony_ctx"));
  ASSERT_EQ(2u, polled_loops_of(*dom_f).size());

  // Multi-block ponyint_gc_actor (like assert builds) alters the CFG during
  // inlining; full analysis invalidation keeps EarlyCSE and UnswitchPolledLoops
  // valid.
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    @sched_tls = external thread_local global ptr
    declare void @llvm.trap()
    define available_externally ptr @pony_ctx()
      nounwind willreturn memory(none) {
    entry:
      %p = load ptr, ptr @sched_tls
      ret ptr %p
    }
    define available_externally ptr @ponyint_gc_actor(ptr %ctx)
      nounwind willreturn memory(argmem: read) {
    entry:
      %is_null = icmp eq ptr %ctx, null
      br i1 %is_null, label %fail, label %ok
    fail:
      call void @llvm.trap()
      unreachable
    ok:
      %cur = getelementptr inbounds i8, ptr %ctx, i64 8
      %actor = load ptr, ptr %cur
      ret ptr %actor
    }
  )" + body));
  ASSERT_NO_FATAL_FAILURE(run_inline(/*unswitch_hoisted_loops=*/true));
  auto* multi_f = module->getFunction("f");
  EXPECT_EQ(0u, count_calls(*multi_f, PONY_GC_ACTOR_NAME));
  EXPECT_EQ(0u, count_calls(*multi_f, "pony_ctx"));
  ASSERT_EQ(2u, polled_loops_of(*multi_f).size());
}

struct GcActorPassNames
{
  llvm::PassInstrumentationCallbacks callbacks;
  std::vector<std::string> names;

  GcActorPassNames()
  {
    callbacks.registerBeforeNonSkippedPassCallback(
      [this](llvm::StringRef pass, llvm::Any)
      {
        names.push_back(pass.str());
      });
  }

  bool ran(llvm::StringRef needle) const
  {
    for(const std::string& name : names)
      if(name.find(needle) != std::string::npos)
        return true;
    return false;
  }
};

TEST_F(GcActorTest, PluginGatesGcActorByOptimizationLevel)
{
  enum class Pipeline
  {
    full_o0, full_o1, full_o2, full_o3,
    thin_o0, thin_o1, thin_o2, thin_o3
  };
  const std::pair<Pipeline, const char*> pipelines[] = {
    {Pipeline::full_o0, "full O0"}, {Pipeline::full_o1, "full O1"},
    {Pipeline::full_o2, "full O2"}, {Pipeline::full_o3, "full O3"},
    {Pipeline::thin_o0, "thin O0"}, {Pipeline::thin_o1, "thin O1"},
    {Pipeline::thin_o2, "thin O2"}, {Pipeline::thin_o3, "thin O3"}};

  for(const auto& [pipeline, label] : pipelines)
  {
    SCOPED_TRACE(label);
    ASSERT_NO_FATAL_FAILURE(parse(R"(
      define void @f() {
      entry:
        ret void
      }
    )"));
    GcActorPassNames names;
    llvm::PassBuilder passes(nullptr, llvm::PipelineTuningOptions(),
      std::nullopt, &names.callbacks);
    getPonyLTOPluginInfo().RegisterPassBuilderCallbacks(passes);
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager sccs;
    llvm::ModuleAnalysisManager modules;
    passes.registerModuleAnalyses(modules);
    passes.registerCGSCCAnalyses(sccs);
    passes.registerFunctionAnalyses(functions);
    passes.registerLoopAnalyses(loops);
    passes.crossRegisterProxies(loops, functions, sccs, modules);
    llvm::ModulePassManager pm;
    switch(pipeline)
    {
      case Pipeline::full_o0:
        pm = passes.buildLTODefaultPipeline(
          llvm::OptimizationLevel::O0, nullptr);
        break;
      case Pipeline::full_o1:
        pm = passes.buildLTODefaultPipeline(
          llvm::OptimizationLevel::O1, nullptr);
        break;
      case Pipeline::full_o2:
        pm = passes.buildLTODefaultPipeline(
          llvm::OptimizationLevel::O2, nullptr);
        break;
      case Pipeline::full_o3:
        pm = passes.buildLTODefaultPipeline(
          llvm::OptimizationLevel::O3, nullptr);
        break;
      case Pipeline::thin_o0:
        pm = passes.buildThinLTODefaultPipeline(
          llvm::OptimizationLevel::O0, nullptr);
        break;
      case Pipeline::thin_o1:
        pm = passes.buildThinLTODefaultPipeline(
          llvm::OptimizationLevel::O1, nullptr);
        break;
      case Pipeline::thin_o2:
        pm = passes.buildThinLTODefaultPipeline(
          llvm::OptimizationLevel::O2, nullptr);
        break;
      case Pipeline::thin_o3:
        pm = passes.buildThinLTODefaultPipeline(
          llvm::OptimizationLevel::O3, nullptr);
        break;
    }
    pm.run(*module, modules);
    bool expected =
      pipeline == Pipeline::full_o2 || pipeline == Pipeline::full_o3 ||
      pipeline == Pipeline::thin_o2 || pipeline == Pipeline::thin_o3;
    EXPECT_EQ(expected, names.ran("KeepGcActor"));
    EXPECT_EQ(expected, names.ran("InlineGcActor"));
  }
}

} // namespace
