#include <gtest/gtest.h>

#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include <lto_attributes.h>
#include <lto_metadata.h>

#include "polled_loops.h"

#include "llvm_config_begin.h"
#include <ponylto_plugin.h>
#include <unswitch_polled_loops.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/MemorySSA.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/IR/DebugInfo.h>
#include <llvm/IR/DebugInfoMetadata.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassInstrumentation.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Plugins/PassPlugin.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Transforms/Scalar/IndVarSimplify.h>
#include <llvm/Transforms/Scalar/LoopPassManager.h>
#include <llvm/Transforms/Vectorize/LoopVectorize.h>
#include "llvm_config_end.h"

namespace
{

#define FINISH_ROOTS "\"" PONY_ATTR_GC_FINISH_ROOTS "\""
#define NOALLOC "\"" PONY_ATTR_NOALLOC "\""
#define GC_BORROW "!" PONY_MD_GC_BORROW

// The declarations that the functions below call. @gc_finish_roots is declared
// as codegen defines it, with the finishing-call attribute. @left, @right and
// @other have the attribute that codegen gives a function that can't allocate.
// @pony_alloc_small writes only its arguments' memory and inaccessible memory,
// and it only reads the memory that its first argument points to. So alias
// analysis finds that it doesn't write the heap fields that the heap test
// reads.
static const char* const declarations = R"(
  declare ptr @ponyint_gc_poll(ptr, ptr)
  declare i1 @ponyint_gc_finish(ptr)
  declare ptr @begin_mark(ptr, ptr)
  declare void @gc_finish_roots(ptr, ptr captures(none)) cold noinline
    )" FINISH_ROOTS R"(
  declare void @left() memory(inaccessiblemem: readwrite) )" NOALLOC R"(
  declare void @right() memory(inaccessiblemem: readwrite) )" NOALLOC R"(
  declare void @other() memory(inaccessiblemem: readwrite) )" NOALLOC R"(
  declare noalias ptr @pony_alloc_small(ptr readonly captures(none), i32)
    memory(argmem: readwrite, inaccessiblemem: readwrite)
)";

// The ending call of a poll with a root.
static const char* const rooted =
  "call void @gc_finish_roots(ptr %marking, ptr %root)";

// The ending call of a poll without roots.
static const char* const rootless =
  "%finished = call i1 @ponyint_gc_finish(ptr %marking)";

// A poll as it looks after the full-LTO inliner has inlined ponyint_gc_poll:
// the heap test loads the current actor from the scheduler context %ctx,
// compares two of the actor's fields, and branches to the rest of the poll when
// the first is greater. The field offsets stand in for the runtime's, which the
// pass doesn't read. The rest of the poll calls @begin_mark and, when that
// returns a context, makes `ending`. The poll starts in block `name`, after
// `phis`, and ends with a branch to `resume`.
static std::string inlined_poll(const std::string& name,
  const std::string& phis, const std::string& resume, const std::string& ending)
{
  return name + ":\n" + phis + R"(
    %current.)" + name + R"( = getelementptr inbounds i8, ptr %ctx, i64 104
    %actor.)" + name + R"( = load ptr, ptr %current.)" + name + R"(
    %used.)" + name + R"( = getelementptr inbounds i8, ptr %actor.)" + name +
    R"(, i64 184
    %next.)" + name + R"( = getelementptr inbounds i8, ptr %actor.)" + name +
    R"(, i64 192
    %u.)" + name + R"( = load i64, ptr %used.)" + name + R"(
    %n.)" + name + R"( = load i64, ptr %next.)" + name + R"(
    %grown.)" + name + R"( = icmp ugt i64 %u.)" + name + R"(, %n.)" + name + R"(
    br i1 %grown.)" + name + R"(, label %)" + name + R"(.mark, label %)" +
    resume + R"(
  )" + name + R"(.mark:
    %marking = call ptr @begin_mark(ptr %ctx, ptr null)
    %idle = icmp eq ptr %marking, null
    br i1 %idle, label %)" + resume + R"(, label %)" + name + R"(.finish
  )" + name + R"(.finish:
    )" + ending + R"(
    br label %)" + resume + R"(
)";
}

// A function @f with one loop over the bytes of %a, from 0 to %n, that hashes
// them. The loop header is a poll whose ending call is `ending`. `body` runs
// after the poll on each iteration, and `loop_id` is the latch's loop metadata,
// such as ", !llvm.loop !1". `extra` goes after @f.
static std::string hash_loop(const std::string& ending,
  const std::string& body = "", const std::string& loop_id = "",
  const std::string& extra = "")
{
  return std::string(declarations) + R"(
  define i64 @f(ptr %ctx, ptr %a, i64 %n, ptr %root, i1 %c) {
  entry:
    %empty = icmp eq i64 %n, 0
    br i1 %empty, label %exit, label %header
  )" + inlined_poll("header", R"(
    %i = phi i64 [ 0, %entry ], [ %i.next, %latch ]
    %h = phi i64 [ 0, %entry ], [ %h.next, %latch ]
  )", "body", ending) + R"(
  body:
    )" + body + R"(
    %p = getelementptr inbounds i8, ptr %a, i64 %i
    %byte = load i8, ptr %p
    %wide = zext i8 %byte to i64
    %h31 = mul i64 %h, 31
    %h.next = add i64 %h31, %wide
    %i.next = add i64 %i, 1
    br label %latch
  latch:
    %done = icmp eq i64 %i.next, %n
    br i1 %done, label %exit, label %header)" + loop_id + R"(
  exit:
    %result = phi i64 [ 0, %entry ], [ %h.next, %latch ]
    ret i64 %result
  }
  )" + extra;
}

// A body that calls @left when %c is true and @right otherwise. %c is
// invariant in the loop, so the group can unswitch on it.
static const char* const branch_on_c = R"(
    br i1 %c, label %go.left, label %go.right
  go.left:
    call void @left()
    br label %joined
  go.right:
    call void @right()
    br label %joined
  joined:
)";

class UnswitchPolledLoopsTest : public testing::Test
{
protected:
  llvm::LLVMContext ctx;
  std::unique_ptr<llvm::Module> module;

  void parse(const std::string& ir)
  {
    llvm::SMDiagnostic diagnostic;
    module = llvm::parseAssemblyString(ir, diagnostic, ctx);
    ASSERT_NE(nullptr, module) << diagnostic.getMessage().str();
  }

  // The analysis managers, with the default alias analysis pipeline that
  // MemorySSA needs.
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

  static std::string function_text(llvm::Function& fn)
  {
    std::string text;
    llvm::raw_string_ostream out(text);
    fn.print(out);
    return text;
  }

  // Runs UnswitchPolledLoops on each function of the module and checks that
  // the result verifies. Also expects each function with a body to have a
  // loop without a poll and with runtime unrolling turned off, or to have no
  // more loops than before the pass: the pass keeps an unswitch only with such
  // a copy, and no cleanup pass copies a loop. So a fixture must not turn off
  // runtime unrolling on a loop in its input.
  void run_pass()
  {
    std::map<std::string, size_t> before;
    for(llvm::Function& fn : *module)
      if(!fn.isDeclaration())
        before[fn.getName().str()] = polled_loops_of(fn).size();
    Analyses analyses;
    llvm::FunctionPassManager function_passes;
    function_passes.addPass(pony::UnswitchPolledLoops());
    llvm::ModulePassManager module_passes;
    module_passes.addPass(
      llvm::createModuleToFunctionPassAdaptor(std::move(function_passes)));
    module_passes.run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    for(llvm::Function& fn : *module)
    {
      if(fn.isDeclaration())
        continue;
      bool copied = false;
      std::vector<PolledLoop> loops = polled_loops_of(fn);
      for(const PolledLoop& loop : loops)
        copied |= loop.runtime_unroll_disabled && !loop.polls();
      EXPECT_TRUE(copied || loops.size() <= before[fn.getName().str()])
        << fn.getName().str();
    }
  }

  // Parses `ir` and runs the pass on it.
  void unswitch(const std::string& ir)
  {
    ASSERT_NO_FATAL_FAILURE(parse(ir));
    ASSERT_NO_FATAL_FAILURE(run_pass());
  }

  std::string module_text()
  {
    std::string text;
    llvm::raw_string_ostream out(text);
    module->print(out, nullptr);
    return text;
  }

  // Parses `ir`, runs the pass and expects the module to print the same as
  // before.
  void expect_unchanged(const std::string& ir)
  {
    ASSERT_NO_FATAL_FAILURE(parse(ir));
    std::string before = module_text();
    ASSERT_NO_FATAL_FAILURE(run_pass());
    EXPECT_EQ(before, module_text());
  }

  // Parses `ir`, runs the pass and expects @f to have as many loops as before,
  // none of them with runtime unrolling turned off, and no tag. So the pass
  // kept no unswitch of a loop of @f.
  void expect_no_unswitch(const std::string& ir)
  {
    ASSERT_NO_FATAL_FAILURE(parse(ir));
    size_t before = loops_of().size();
    ASSERT_NO_FATAL_FAILURE(run_pass());
    std::vector<PolledLoop> loops = loops_of();
    EXPECT_EQ(before, loops.size());
    for(const PolledLoop& loop : loops)
      EXPECT_FALSE(loop.runtime_unroll_disabled);
    EXPECT_FALSE(tag_left());
  }

  // Runs IndVarSimplify and the loop vectorizer on @f, as the full-LTO
  // pipeline does after the pass, and returns whether @f then has an
  // instruction of a vector type. The fixture has no target, so a loop of @f
  // is vectorized only when its loop ID sets a vector width and the vectorizer
  // finds the loop legal to vectorize.
  bool vectorizes()
  {
    llvm::Function* fn = module->getFunction("f");
    Analyses analyses;
    llvm::FunctionPassManager tail;
    tail.addPass(llvm::createFunctionToLoopPassAdaptor(
      llvm::IndVarSimplifyPass()));
    tail.addPass(llvm::LoopVectorizePass());
    tail.run(*fn, analyses.functions);
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    for(llvm::BasicBlock& block : *fn)
      for(llvm::Instruction& inst : block)
        if(inst.getType()->isVectorTy())
          return true;
    return false;
  }

  // The facts about each loop of the function `name`.
  std::vector<PolledLoop> loops_of(const char* name = "f")
  {
    return polled_loops_of(*module->getFunction(name));
  }

  // The number of loops of @f that keep the loop attribute `attribute`.
  size_t loops_with(const char* attribute)
  {
    llvm::Function* fn = module->getFunction("f");
    llvm::DominatorTree dominators(*fn);
    llvm::LoopInfo info(dominators);
    size_t count = 0;
    for(llvm::Loop* loop : info.getLoopsInPreorder())
      if(loop->getLoopID() != nullptr &&
        llvm::findOptionMDForLoopID(loop->getLoopID(), attribute) != nullptr)
        count++;
    return count;
  }

  // The header, the depth and the number of blocks of each loop in `info`.
  static std::set<std::tuple<llvm::BasicBlock*, unsigned, size_t>> loop_shapes(
    llvm::LoopInfo& info)
  {
    std::set<std::tuple<llvm::BasicBlock*, unsigned, size_t>> shapes;
    for(llvm::Loop* loop : info.getLoopsInPreorder())
      shapes.emplace(loop->getHeader(), loop->getLoopDepth(),
        loop->getNumBlocks());
    return shapes;
  }

  bool tag_left()
  {
    return polled_loop_tag_left(*module);
  }

  // Whether `loop`, its subloops included, calls @pony_alloc_small, and
  // whether it makes an ending call.
  static void allocates_and_polls(llvm::Loop* loop, bool* allocates,
    bool* polls)
  {
    *allocates = false;
    *polls = false;
    for(llvm::BasicBlock* block : loop->blocks())
      for(llvm::Instruction& inst : *block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(llvm::Function* callee = call->getCalledFunction())
          {
            *allocates |= callee->getName() == "pony_alloc_small";
            *polls |= callee->getName() == "ponyint_gc_finish" ||
              callee->hasFnAttribute(PONY_ATTR_GC_FINISH_ROOTS);
          }
  }

  // Expects that each outermost loop of @f that calls @pony_alloc_small, in
  // itself or in a subloop, also makes an ending call, so that the loop can
  // collect.
  void expect_each_allocating_loop_polls()
  {
    llvm::Function* fn = module->getFunction("f");
    llvm::DominatorTree dominators(*fn);
    llvm::LoopInfo info(dominators);
    size_t allocating = 0;
    for(llvm::Loop* loop : info)
    {
      bool allocates;
      bool polls;
      allocates_and_polls(loop, &allocates, &polls);
      allocating += allocates;
      EXPECT_TRUE(!allocates || polls);
    }
    EXPECT_GE(allocating, 1u);
  }

  // Expects @f to have a loop that polls and has runtime unrolling, and a copy
  // that doesn't poll and has runtime unrolling turned off, and no others.
  void expect_copy_without_poll()
  {
    std::vector<PolledLoop> loops = loops_of();
    ASSERT_EQ(2u, loops.size());
    size_t polling = 0;
    for(const PolledLoop& loop : loops)
    {
      EXPECT_NE(loop.polls(), loop.runtime_unroll_disabled);
      polling += loop.polls();
    }
    EXPECT_EQ(1u, polling);
    EXPECT_FALSE(tag_left());
  }
};

TEST_F(UnswitchPolledLoopsTest, GivesTheCopyWithoutThePollNoRuntimeUnrolling)
{
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted)));
  expect_copy_without_poll();
}

TEST_F(UnswitchPolledLoopsTest, FindsAPollWithoutRoots)
{
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rootless)));
  expect_copy_without_poll();
}

TEST_F(UnswitchPolledLoopsTest, LeavesNoTag)
{
  {
    SCOPED_TRACE("no loop metadata");
    ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted)));
    EXPECT_FALSE(tag_left());
  }
  {
    SCOPED_TRACE("other loop metadata");
    ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted, "", ", !llvm.loop !0",
      R"(
        !0 = distinct !{!0, !1}
        !1 = !{!"llvm.loop.mustprogress"}
      )")));
    EXPECT_FALSE(tag_left());
    ASSERT_EQ(2u, loops_of().size());
    EXPECT_EQ(2u, loops_with("llvm.loop.mustprogress"));
  }
}

TEST_F(UnswitchPolledLoopsTest, PreservesOnlyTheCFGAnalysesAfterACopy)
{
  ASSERT_NO_FATAL_FAILURE(parse(hash_loop(rooted)));
  Analyses analyses;
  llvm::Function* fn = module->getFunction("f");
  llvm::PreservedAnalyses preserved = pony::UnswitchPolledLoops().run(*fn,
    analyses.functions);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(preserved.allAnalysesInSetPreserved<llvm::CFGAnalyses>());
  EXPECT_FALSE(preserved.getChecker<llvm::MemorySSAAnalysis>().preserved());
  // The dominator tree and the loops that stay cached after the pass manager
  // invalidates what the pass doesn't preserve must match the function.
  analyses.functions.invalidate(*fn, preserved);
  auto* dominators =
    analyses.functions.getCachedResult<llvm::DominatorTreeAnalysis>(*fn);
  auto* loops = analyses.functions.getCachedResult<llvm::LoopAnalysis>(*fn);
  ASSERT_NE(nullptr, dominators);
  ASSERT_NE(nullptr, loops);
  llvm::DominatorTree fresh_dominators(*fn);
  llvm::LoopInfo fresh_loops(fresh_dominators);
  EXPECT_FALSE(dominators->compare(fresh_dominators));
  EXPECT_EQ(loop_shapes(*loops), loop_shapes(fresh_loops));
  expect_copy_without_poll();
}

TEST_F(UnswitchPolledLoopsTest, ChangesNothingWithoutTheRuntimePoll)
{
  // In a build that doesn't merge the runtime's bitcode, the poll still calls
  // ponyint_gc_poll, and its heap test is inside that call.
  std::string ir = std::string(declarations) + R"(
    define void @f(ptr %ctx, ptr %root, i64 %n, i1 %c) {
    entry:
      br label %header
    header:
      %i = phi i64 [ 0, %entry ], [ %i.next, %latch ]
      %marking = call ptr @ponyint_gc_poll(ptr %ctx, ptr null)
      %idle = icmp eq ptr %marking, null
      br i1 %idle, label %body, label %finish
    finish:
      call void @gc_finish_roots(ptr %marking, ptr %root)
      br label %body
    body:
    )" + branch_on_c + R"(
      br label %latch
    latch:
      %i.next = add i64 %i, 1
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %header
    exit:
      ret void
    }
  )";
  expect_unchanged(ir);
}

TEST_F(UnswitchPolledLoopsTest, ChangesNothingWithoutAPoll)
{
  // @f makes no ending call. @left and @right have the pony.noalloc attribute,
  // and %c is invariant in the loop, so the group could unswitch on it.
  std::string ir = std::string(declarations) + R"(
    define void @f(i64 %n, i1 %c) {
    entry:
      br label %body
    body:
      %i = phi i64 [ 0, %entry ], [ %i.next, %latch ]
    )" + branch_on_c + R"(
      br label %latch
    latch:
      %i.next = add i64 %i, 1
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %body
    exit:
      ret void
    }
  )";
  expect_unchanged(ir);
}

TEST_F(UnswitchPolledLoopsTest, SkipsAGcFinishRootsBody)
{
  // A gc_finish_roots calls ponyint_gc_finish, but it doesn't poll. This one
  // calls it in a loop that otherwise calls only functions with the
  // pony.noalloc attribute, and %c is invariant in the loop.
  std::string ir = std::string(declarations) + R"(
    define void @f(ptr %marking, i64 %n, i1 %c) )" FINISH_ROOTS R"( {
    entry:
      br label %body
    body:
      %i = phi i64 [ 0, %entry ], [ %i.next, %latch ]
      %finished = call i1 @ponyint_gc_finish(ptr %marking)
    )" + std::string(branch_on_c) + R"(
      br label %latch
    latch:
      %i.next = add i64 %i, 1
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %body
    exit:
      ret void
    }
  )";
  expect_unchanged(ir);
}

TEST_F(UnswitchPolledLoopsTest, TagsOnlyTheLoopThatPolls)
{
  // The outer loop has no poll of its own. When %c is true, it runs the inner
  // loop, which polls. The call to @other keeps the outer loop alive when %c is
  // false, so if the pass tagged the outer loop, unswitching on %c would give
  // the outer loop a copy without the inner loop.
  std::string ir = std::string(declarations) + R"(
    define i64 @f(ptr %ctx, ptr %a, i64 %n, i64 %m, ptr %root, i1 %c) {
    entry:
      br label %outer
    outer:
      %o = phi i64 [ 0, %entry ], [ %o.next, %outer.latch ]
      %s = phi i64 [ 0, %entry ], [ %s.next, %outer.latch ]
      call void @other()
      br i1 %c, label %header, label %outer.latch
    )" + inlined_poll("header", R"(
      %i = phi i64 [ 0, %outer ], [ %i.next, %body ]
      %h = phi i64 [ %s, %outer ], [ %h.next, %body ]
    )", "body", rooted) + R"(
    body:
      %p = getelementptr inbounds i8, ptr %a, i64 %i
      %byte = load i8, ptr %p
      %wide = zext i8 %byte to i64
      %h31 = mul i64 %h, 31
      %h.next = add i64 %h31, %wide
      %i.next = add i64 %i, 1
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %outer.latch, label %header
    outer.latch:
      %s.next = phi i64 [ %s, %outer ], [ %h.next, %body ]
      %o.next = add i64 %o, 1
      %outer.done = icmp eq i64 %o.next, %m
      br i1 %outer.done, label %exit, label %outer
    exit:
      ret i64 %s.next
    }
  )";
  ASSERT_NO_FATAL_FAILURE(unswitch(ir));
  std::vector<PolledLoop> loops = loops_of();
  size_t outer_loops = 0;
  size_t inner_copies = 0;
  for(const PolledLoop& loop : loops)
  {
    if(loop.depth == 1)
    {
      outer_loops++;
      EXPECT_TRUE(loop.has_subloops);
      EXPECT_FALSE(loop.polls());
      EXPECT_FALSE(loop.runtime_unroll_disabled);
    } else {
      EXPECT_NE(loop.polls(), loop.runtime_unroll_disabled);
      inner_copies += !loop.polls();
    }
  }
  EXPECT_EQ(1u, outer_loops);
  EXPECT_EQ(1u, inner_copies);
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesNoAttributeToACopyThatStillPolls)
{
  // Each side of the branch on %c makes several calls, so that unswitching on
  // %c costs less than the partial unswitch on the heap test, and LLVM does it
  // first. Both copies of the loop then poll.
  const char* branch = R"(
      br i1 %c, label %go.left, label %go.right
    go.left:
      call void @left()
      call void @left()
      call void @left()
      call void @left()
      br label %joined
    go.right:
      call void @right()
      call void @right()
      call void @right()
      call void @right()
      br label %joined
    joined:
  )";
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted, branch)));
  std::vector<PolledLoop> loops = loops_of();
  size_t polling = 0;
  size_t copies = 0;
  for(const PolledLoop& loop : loops)
  {
    EXPECT_NE(loop.polls(), loop.runtime_unroll_disabled);
    polling += loop.polls();
    copies += !loop.polls();
  }
  ASSERT_GE(polling, 2u);
  EXPECT_GE(copies, 1u);
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesNoCopyToALoopThatWritesTheHeapFields)
{
  // The loop writes the field that the heap test reads, so the heap test can
  // change from one iteration to the next.
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted,
    "store i64 %i, ptr %used.header")));
  std::vector<PolledLoop> loops = loops_of();
  ASSERT_EQ(1u, loops.size());
  EXPECT_TRUE(loops[0].polls());
  llvm::Function* fn = module->getFunction("f");
  for(llvm::BasicBlock& block : *fn)
    EXPECT_EQ(nullptr,
      block.getTerminator()->getMetadata(llvm::LLVMContext::MD_loop));
  EXPECT_FALSE(tag_left());
}

// An allocation of an object that stores `value`. Alias analysis finds that
// @pony_alloc_small doesn't write the heap fields, so the unswitch alone would
// give a loop that allocates a copy without the poll.
static std::string allocation_of(const char* value)
{
  return std::string("%box = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "store i64 ") + value + ", ptr %box";
}

static const std::string allocation = allocation_of("%i");

TEST_F(UnswitchPolledLoopsTest, GivesNoCopyToALoopThatAllocates)
{
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted, allocation)));
  std::vector<PolledLoop> loops = loops_of();
  ASSERT_EQ(1u, loops.size());
  EXPECT_TRUE(loops[0].polls());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest,
  GivesNoCopyToALoopThatCallsAnAllocationFunctionThatOnlyReads)
{
  // @pony_alloc is declared read-only, and its result is noalias. So alias
  // analysis finds that the call and the store don't write the heap fields,
  // and the read-only clause alone would accept the call.
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted,
    "%box = call ptr @pony_alloc(ptr %ctx, i64 8)\n"
    "store i64 %i, ptr %box", "",
    "declare noalias ptr @pony_alloc(ptr, i64) memory(read)\n")));
  std::vector<PolledLoop> loops = loops_of();
  ASSERT_EQ(1u, loops.size());
  EXPECT_TRUE(loops[0].polls());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesNoCopyToALoopThatMakesAnIndirectCall)
{
  // Each call has the memory attributes of a call that can't write the heap
  // fields, so the unswitch alone would give the loop a copy.
  for(const char* memory :
    {"memory(inaccessiblemem: readwrite)", "memory(read)"})
  {
    SCOPED_TRACE(memory);
    ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted,
      "call void %root() #0", "",
      std::string("attributes #0 = { ") + memory + " }\n")));
    std::vector<PolledLoop> loops = loops_of();
    ASSERT_EQ(1u, loops.size());
    EXPECT_TRUE(loops[0].polls());
    EXPECT_FALSE(tag_left());
  }
}

TEST_F(UnswitchPolledLoopsTest, GivesACopyToALoopThatCallsANoallocFunction)
{
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted, "call void @other()")));
  expect_copy_without_poll();
}

TEST_F(UnswitchPolledLoopsTest, GivesACopyToALoopThatCallsAnIntrinsic)
{
  // llvm.memset writes memory, but only a local whose address goes nowhere
  // else.
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted, R"(
      %buf = alloca i64
      call void @llvm.memset.p0.i64(ptr %buf, i8 0, i64 8, i1 false)
    )", "", "declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)\n")));
  expect_copy_without_poll();
}

// @make stands in for a function that can allocate and that isn't one of the
// allocation functions that the call rule rejects by name. Its memory
// attributes say that it writes only its argument's memory and inaccessible
// memory, and it has no pony.noalloc attribute. So alias analysis finds that
// it doesn't write the heap fields, and only the call rule keeps a loop that
// calls it from getting a copy.
static const char* const unlisted_allocator =
  "declare noalias ptr @make(ptr readonly captures(none))\n"
  "  memory(argmem: readwrite, inaccessiblemem: readwrite)\n";

TEST_F(UnswitchPolledLoopsTest,
  GivesNoCopyToALoopThatCallsAFunctionThatAccessesArgumentAndInaccessibleMemory)
{
  // The call is direct, and @make isn't a C library function.
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted,
    "%box = call ptr @make(ptr %ctx)\nstore i64 %i, ptr %box", "",
    unlisted_allocator)));
  std::vector<PolledLoop> loops = loops_of();
  ASSERT_EQ(1u, loops.size());
  EXPECT_TRUE(loops[0].polls());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesNoCopyToALoopThatPassesAnAllocationAsARoot)
{
  // The ending call takes an allocation as its root, not through a borrow. The
  // allocation runs on each iteration, before the heap test.
  std::string ir = std::string(declarations) + unlisted_allocator + R"(
    define void @f(ptr %ctx, i64 %n) {
    entry:
      br label %header
    )" + inlined_poll("header", R"(
      %i = phi i64 [ 0, %entry ], [ %i.next, %body ]
      %box = call ptr @make(ptr %ctx)
      store i64 %i, ptr %box
    )", "body", "call void @gc_finish_roots(ptr %marking, ptr %box)") + R"(
    body:
      %i.next = add i64 %i, 1
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %header
    exit:
      ret void
    }
  )";
  ASSERT_NO_FATAL_FAILURE(unswitch(ir));
  std::vector<PolledLoop> loops = loops_of();
  ASSERT_EQ(1u, loops.size());
  EXPECT_TRUE(loops[0].polls());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest,
  GivesACopyToALoopThatCallsAFunctionThatOnlyReads)
{
  // @peek has no pony.noalloc attribute and isn't a C library function. It has
  // the memory attributes that LLVM infers from its body.
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(rooted,
    "%peeked = call i64 @peek(ptr %a, i64 %i)", "", R"(
      define internal i64 @peek(ptr %p, i64 %i) noinline memory(argmem: read) {
        %q = getelementptr inbounds i8, ptr %p, i64 %i
        %b = load i8, ptr %q
        %w = zext i8 %b to i64
        ret i64 %w
      }
    )")));
  expect_copy_without_poll();
}

// A module for the target `triple` with a function @f whose loop calls bzero
// on a buffer of its own, with the call-site attributes `attributes`. @bzero
// has the memory attributes that LLVM infers for it. The buffer is a local
// whose address goes nowhere else, so alias analysis finds that the call
// doesn't write the heap fields.
static std::string bzero_loop(const char* triple, const char* attributes = "")
{
  return std::string("target triple = \"") + triple + "\"\n" +
    hash_loop(rooted,
      std::string("%buf = alloca i64\ncall void @bzero(ptr %buf, i64 8)") +
        attributes, "",
      "declare void @bzero(ptr captures(none), i64) memory(argmem: write)\n"
      "attributes #0 = { nobuiltin }\n");
}

TEST_F(UnswitchPolledLoopsTest, GivesACopyToALoopThatCallsACLibraryFunction)
{
  ASSERT_NO_FATAL_FAILURE(unswitch(bzero_loop("x86_64-unknown-linux-gnu")));
  expect_copy_without_poll();
}

TEST_F(UnswitchPolledLoopsTest,
  GivesNoCopyToALoopThatCallsAnUnavailableCLibraryFunction)
{
  // TargetLibraryInfo knows bzero, but not on this target.
  ASSERT_NO_FATAL_FAILURE(unswitch(bzero_loop("x86_64-pc-windows-msvc")));
  std::vector<PolledLoop> loops = loops_of();
  ASSERT_EQ(1u, loops.size());
  EXPECT_TRUE(loops[0].polls());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest,
  GivesNoCopyToALoopThatCallsACLibraryFunctionAsNoBuiltin)
{
  ASSERT_NO_FATAL_FAILURE(unswitch(bzero_loop("x86_64-unknown-linux-gnu",
    " #0")));
  std::vector<PolledLoop> loops = loops_of();
  ASSERT_EQ(1u, loops.size());
  EXPECT_TRUE(loops[0].polls());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesNoCopyToALoopThatCallsQsort)
{
  // qsort calls @compare, which could be Pony code that allocates. The call
  // can read any memory and write only the array that it sorts, which is a
  // local whose address goes nowhere else. So alias analysis finds that the
  // call doesn't write the heap fields, and the unswitch alone would give the
  // loop a copy.
  ASSERT_NO_FATAL_FAILURE(unswitch(
    "target triple = \"x86_64-unknown-linux-gnu\"\n" +
    hash_loop(rooted, R"(
      %buf = alloca [4 x i64]
      call void @qsort(ptr %buf, i64 4, i64 8, ptr readonly @compare)
    )", "", R"(
        declare void @qsort(ptr captures(none), i64, i64, ptr)
          memory(read, argmem: readwrite)
        declare i32 @compare(ptr, ptr)
      )")));
  std::vector<PolledLoop> loops = loops_of();
  ASSERT_EQ(1u, loops.size());
  EXPECT_TRUE(loops[0].polls());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesACopyToALoopWhosePollBorrowsARoot)
{
  // The poll's ending call takes its root through a borrow, an inline asm call.
  ASSERT_NO_FATAL_FAILURE(unswitch(hash_loop(R"(
      %borrowed = call ptr asm sideeffect "", "=r,0"(ptr %root),
        )" GC_BORROW R"( !0
      call void @gc_finish_roots(ptr %marking, ptr %borrowed)
    )", "", "", "!0 = !{}\n")));
  expect_copy_without_poll();
}

// A function @f with two loops, one after the other. The first loop polls and
// makes no other call, so the pass tags it, and the group runs on @f. Then the
// block `between` branches to `second`. `second` holds the second loop, which
// starts at the block `second` and ends with a branch to `exit`. `extra` goes
// after @f.
static std::string after_a_tagged_loop(const std::string& second,
  const std::string& extra = "")
{
  return std::string(declarations) + R"(
  define i64 @f(ptr %ctx, ptr %a, i64 %n, ptr %root) {
  entry:
    br label %first
  )" + inlined_poll("first", R"(
    %i = phi i64 [ 0, %entry ], [ %i.next, %first.resume ]
    %h = phi i64 [ 0, %entry ], [ %h.next, %first.resume ]
  )", "first.resume", rooted) + R"(
  first.resume:
    %p = getelementptr inbounds i8, ptr %a, i64 %i
    %byte = load i8, ptr %p
    %wide = zext i8 %byte to i64
    %h31 = mul i64 %h, 31
    %h.next = add i64 %h31, %wide
    %i.next = add i64 %i, 1
    %done = icmp eq i64 %i.next, %n
    br i1 %done, label %between, label %first
  between:
    br label %second
  )" + second + R"(
  exit:
    ret i64 %h.next
  }
  )" + extra;
}

// The start of a second loop for after_a_tagged_loop. Its header `second` is
// a poll with an inlined heap test, which goes on to `second.resume`. Its
// latch is the block `second.latch`, and `%j.next` is the next value of its
// counter `%j`.
static const char* const second_poll = R"(
  second:
    %j = phi i64 [ 0, %between ], [ %j.next, %second.latch ]
    %current.2 = getelementptr inbounds i8, ptr %ctx, i64 104
    %actor.2 = load ptr, ptr %current.2
    %used.2 = getelementptr inbounds i8, ptr %actor.2, i64 184
    %next.2 = getelementptr inbounds i8, ptr %actor.2, i64 192
    %u.2 = load i64, ptr %used.2
    %t.2 = load i64, ptr %next.2
    %grown.2 = icmp ugt i64 %u.2, %t.2
    br i1 %grown.2, label %second.mark, label %second.resume
  second.mark:
    %marking.2 = call ptr @begin_mark(ptr %ctx, ptr null)
    %idle.2 = icmp eq ptr %marking.2, null
    br i1 %idle.2, label %second.resume, label %second.finish
  second.finish:
    call void @gc_finish_roots(ptr %marking.2, ptr %root)
    br label %second.resume
)";

// Expects one loop of `loops` without a poll and with runtime unrolling turned
// off, the copy of the first loop of after_a_tagged_loop, so the group ran.
// Also expects runtime unrolling to be on for each loop that polls.
static void expect_only_the_first_loop_copied(
  const std::vector<PolledLoop>& loops)
{
  size_t copies = 0;
  for(const PolledLoop& loop : loops)
  {
    if(loop.polls())
      EXPECT_FALSE(loop.runtime_unroll_disabled);
    else
      copies += loop.runtime_unroll_disabled;
  }
  EXPECT_EQ(1u, copies);
}

TEST_F(UnswitchPolledLoopsTest, RemovesTheTagFromABranchThatIsNoLongerALatch)
{
  // The second loop's latch branch always leaves the loop. The group folds it
  // into an unconditional branch that keeps the loop metadata, so the loop's
  // tag is left on a branch that is no longer a latch. The loop ID also holds
  // llvm.loop.mustprogress, which stays on that branch. The first loop gets a
  // copy, so the pass keeps the group's result.
  ASSERT_NO_FATAL_FAILURE(unswitch(after_a_tagged_loop(R"(
    second:
      call void @gc_finish_roots(ptr %ctx, ptr %root)
      %stop = icmp eq i64 %n, 7
      br i1 %stop, label %exit, label %second.latch
    second.latch:
      store i64 0, ptr %a
      br i1 true, label %exit, label %second, !llvm.loop !0
  )", R"(
    !0 = distinct !{!0, !1}
    !1 = !{!"llvm.loop.mustprogress"}
  )")));
  expect_only_the_first_loop_copied(loops_of());
  bool left = false;
  for(llvm::BasicBlock& block : *module->getFunction("f"))
  {
    llvm::MDNode* id =
      block.getTerminator()->getMetadata(llvm::LLVMContext::MD_loop);
    left |= id != nullptr &&
      llvm::findOptionMDForLoopID(id, "llvm.loop.mustprogress") != nullptr;
  }
  ASSERT_TRUE(left);
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest,
  GivesNoCopyToALoopThatAllocatesBesideALoopItTags)
{
  ASSERT_NO_FATAL_FAILURE(unswitch(after_a_tagged_loop(std::string(
    second_poll) + R"(
    second.resume:
      )" + allocation_of("%j") + R"(
      %j.next = add i64 %j, 1
      br label %second.latch
    second.latch:
      %done.2 = icmp eq i64 %j.next, %n
      br i1 %done.2, label %exit, label %second
  )")));
  expect_each_allocating_loop_polls();
  std::vector<PolledLoop> loops = loops_of();
  EXPECT_EQ(3u, loops.size());
  expect_only_the_first_loop_copied(loops);
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest,
  GivesNoCopyToALoopThatAllocatesWhoseLatchBecomesASwitch)
{
  // The second loop polls and allocates. It leaves when %j.next is 1000 or
  // 2000, and the group's first SimplifyCFG turns the two compares into a
  // switch, which carries no loop ID.
  ASSERT_NO_FATAL_FAILURE(unswitch(after_a_tagged_loop(std::string(
    second_poll) + R"(
    second.resume:
      )" + allocation_of("%j") + R"(
      %j.next = add i64 %j, 1
      %at.1000 = icmp eq i64 %j.next, 1000
      br i1 %at.1000, label %exit, label %second.latch
    second.latch:
      %at.2000 = icmp eq i64 %j.next, 2000
      br i1 %at.2000, label %exit, label %second
  )")));
  bool switched = false;
  for(llvm::BasicBlock& block : *module->getFunction("f"))
    switched |= llvm::isa<llvm::SwitchInst>(block.getTerminator());
  ASSERT_TRUE(switched);
  expect_each_allocating_loop_polls();
  expect_only_the_first_loop_copied(loops_of());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesNoCopyToALoopThatAllocatesAndHasTheTag)
{
  // The second loop polls and allocates, and its loop ID already holds the
  // tag, as if a pass had moved the tag onto it.
  ASSERT_NO_FATAL_FAILURE(unswitch(after_a_tagged_loop(std::string(
    second_poll) + R"(
    second.resume:
      )" + allocation_of("%j") + R"(
      %j.next = add i64 %j, 1
      br label %second.latch
    second.latch:
      %done.2 = icmp eq i64 %j.next, %n
      br i1 %done.2, label %exit, label %second, !llvm.loop !0
  )", std::string(R"(
    !0 = distinct !{!0, !1}
    !1 = !{!")") + pony::polled_loop_tag + "\"}\n")));
  expect_each_allocating_loop_polls();
  std::vector<PolledLoop> loops = loops_of();
  EXPECT_EQ(3u, loops.size());
  expect_only_the_first_loop_copied(loops);
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest,
  GivesNoCopyToAnOuterLoopThatAllocatesAroundALoopItTags)
{
  // The outer loop has no poll of its own, and it allocates. The inner loop
  // polls, and the pass tags it.
  std::string ir = std::string(declarations) + R"(
    define i64 @f(ptr %ctx, ptr %a, i64 %n, i64 %m, ptr %root) {
    entry:
      br label %outer
    outer:
      %o = phi i64 [ 0, %entry ], [ %o.next, %outer.latch ]
      %s = phi i64 [ 0, %entry ], [ %h.next, %outer.latch ]
      br label %header
    )" + inlined_poll("header", R"(
      %i = phi i64 [ 0, %outer ], [ %i.next, %body ]
      %h = phi i64 [ %s, %outer ], [ %h.next, %body ]
    )", "body", rooted) + R"(
    body:
      %p = getelementptr inbounds i8, ptr %a, i64 %i
      %byte = load i8, ptr %p
      %wide = zext i8 %byte to i64
      %h31 = mul i64 %h, 31
      %h.next = add i64 %h31, %wide
      %i.next = add i64 %i, 1
      %done = icmp uge i64 %i.next, %n
      br i1 %done, label %outer.latch, label %header
    outer.latch:
      )" + allocation_of("%o") + R"(
      %o.next = add i64 %o, 1
      %outer.done = icmp eq i64 %o.next, %m
      br i1 %outer.done, label %exit, label %outer
    exit:
      ret i64 %h.next
    }
  )";
  ASSERT_NO_FATAL_FAILURE(unswitch(ir));
  expect_each_allocating_loop_polls();
  size_t inner_copies = 0;
  for(const PolledLoop& loop : loops_of())
    inner_copies += loop.depth == 2 && !loop.polls();
  EXPECT_GE(inner_copies, 1u);
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesNoCopyToALoopWhoseSubloopAllocates)
{
  // The outer loop polls, and its inner loop allocates.
  std::string ir = std::string(declarations) + R"(
    define void @f(ptr %ctx, i64 %n, i64 %m, ptr %root) {
    entry:
      br label %header
    )" + inlined_poll("header", R"(
      %i = phi i64 [ 0, %entry ], [ %i.next, %outer.latch ]
    )", "outer.body", rooted) + R"(
    outer.body:
      br label %inner
    inner:
      %j = phi i64 [ 0, %outer.body ], [ %j.next, %inner ]
      )" + allocation_of("%j") + R"(
      %j.next = add i64 %j, 1
      %inner.done = icmp uge i64 %j.next, %m
      br i1 %inner.done, label %outer.latch, label %inner
    outer.latch:
      %i.next = add i64 %i, 1
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %header
    exit:
      ret void
    }
  )";
  ASSERT_NO_FATAL_FAILURE(unswitch(ir));
  expect_each_allocating_loop_polls();
  EXPECT_EQ(2u, loops_of().size());
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, GivesACopyToALoopThatPollsInALoopThatPolls)
{
  // Each loop polls, and neither makes another call.
  std::string ir = std::string(declarations) + R"(
    define i64 @f(ptr %ctx, ptr %a, i64 %n, i64 %m, ptr %root) {
    entry:
      br label %outer
    outer:
      %i = phi i64 [ 0, %entry ], [ %i.next, %outer.latch ]
      %s = phi i64 [ 0, %entry ], [ %h.next, %outer.latch ]
      %current.o = getelementptr inbounds i8, ptr %ctx, i64 104
      %actor.o = load ptr, ptr %current.o
      %used.o = getelementptr inbounds i8, ptr %actor.o, i64 184
      %next.o = getelementptr inbounds i8, ptr %actor.o, i64 192
      %u.o = load i64, ptr %used.o
      %t.o = load i64, ptr %next.o
      %grown.o = icmp ugt i64 %u.o, %t.o
      br i1 %grown.o, label %outer.mark, label %outer.body
    outer.mark:
      %marking.o = call ptr @begin_mark(ptr %ctx, ptr null)
      %idle.o = icmp eq ptr %marking.o, null
      br i1 %idle.o, label %outer.body, label %outer.finish
    outer.finish:
      call void @gc_finish_roots(ptr %marking.o, ptr %root)
      br label %outer.body
    outer.body:
      br label %inner
    inner:
      %j = phi i64 [ 0, %outer.body ], [ %j.next, %inner.body ]
      %h = phi i64 [ %s, %outer.body ], [ %h.next, %inner.body ]
      %current.i = getelementptr inbounds i8, ptr %ctx, i64 104
      %actor.i = load ptr, ptr %current.i
      %used.i = getelementptr inbounds i8, ptr %actor.i, i64 184
      %next.i = getelementptr inbounds i8, ptr %actor.i, i64 192
      %u.i = load i64, ptr %used.i
      %t.i = load i64, ptr %next.i
      %grown.i = icmp ugt i64 %u.i, %t.i
      br i1 %grown.i, label %inner.mark, label %inner.body
    inner.mark:
      %marking.i = call ptr @begin_mark(ptr %ctx, ptr null)
      %idle.i = icmp eq ptr %marking.i, null
      br i1 %idle.i, label %inner.body, label %inner.finish
    inner.finish:
      call void @gc_finish_roots(ptr %marking.i, ptr %root)
      br label %inner.body
    inner.body:
      %p = getelementptr inbounds i8, ptr %a, i64 %j
      %byte = load i8, ptr %p
      %wide = zext i8 %byte to i64
      %h31 = mul i64 %h, 31
      %h.next = add i64 %h31, %wide
      %j.next = add i64 %j, 1
      %inner.done = icmp uge i64 %j.next, %m
      br i1 %inner.done, label %outer.latch, label %inner
    outer.latch:
      %i.next = add i64 %i, 1
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %outer
    exit:
      ret i64 %h.next
    }
  )";
  ASSERT_NO_FATAL_FAILURE(unswitch(ir));
  size_t copies = 0;
  for(const PolledLoop& loop : loops_of())
  {
    if(!loop.polls() && !loop.has_subloops)
    {
      EXPECT_TRUE(loop.runtime_unroll_disabled);
      copies++;
    }
    if(loop.polls())
      EXPECT_FALSE(loop.runtime_unroll_disabled);
  }
  EXPECT_GE(copies, 1u);
  EXPECT_FALSE(tag_left());
}

TEST_F(UnswitchPolledLoopsTest, ChangesNothingWhenItTagsNoLoop)
{
  // The loop polls and allocates, so the pass doesn't tag it. %c is invariant
  // in the loop, so the group could unswitch on it.
  expect_unchanged(hash_loop(rooted,
    std::string(allocation) + "\n" + branch_on_c));
}

// A function @f whose outer loop polls and, when %c is false, runs an inner
// loop that stores to %a. %c is invariant in the outer loop, so the group can
// unswitch the outer loop on it. The store can write the heap fields, so no
// copy without the poll forms. With `debug`, @f has a DISubprogram, a lexical
// block for the inner loop, a variable for %i, a variable for the argument %n
// and locations on some instructions.
static std::string split_on_an_invariant(bool debug)
{
  auto at = [debug](const char* location)
  {
    return debug ? std::string(", !dbg ") + location : std::string();
  };
  std::string ir = std::string(declarations) + R"(
  define void @f(ptr %ctx, ptr %a, i64 %n, i64 %m, ptr %root, i1 %c))" +
    (debug ? " !dbg !2" : "") + R"( {
  entry:
    )" + (debug ? "#dbg_value(i64 %n, !11, !DIExpression(), !8)" : "") + R"(
    br label %header
  )" + inlined_poll("header", R"(
    %i = phi i64 [ 0, %entry ], [ %i.next, %outer.latch ]
  )", "outer.body", rooted) + R"(
  outer.body:
    )" + (debug ? "#dbg_value(i64 %i, !5, !DIExpression(), !8)" : "") + R"(
    br i1 %c, label %outer.latch, label %inner)" + at("!8") + R"(
  inner:
    %j = phi i64 [ 0, %outer.body ], [ %j.next, %inner ]
    %p = getelementptr inbounds i8, ptr %a, i64 %j
    %v = trunc i64 %i to i8
    store i8 %v, ptr %p)" + at("!9") + R"(
    %j.next = add i64 %j, 1
    %inner.done = icmp uge i64 %j.next, %m
    br i1 %inner.done, label %outer.latch, label %inner)" + at("!9") + R"(
  outer.latch:
    %i.next = add i64 %i, 1)" + at("!8") + R"(
    %done = icmp eq i64 %i.next, %n
    br i1 %done, label %exit, label %header
  exit:
    ret void
  }
  )";
  if(debug)
    ir += R"(
  !llvm.dbg.cu = !{!0}
  !llvm.module.flags = !{!10}
  !0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1,
    producer: "ponyc", isOptimized: true, runtimeVersion: 0,
    emissionKind: FullDebug)
  !1 = !DIFile(filename: "f.pony", directory: "/")
  !2 = distinct !DISubprogram(name: "f", scope: !1, file: !1, line: 1,
    type: !3, scopeLine: 1, spFlags: DISPFlagDefinition | DISPFlagOptimized,
    unit: !0, retainedNodes: !4)
  !3 = !DISubroutineType(types: !{null})
  !4 = !{!5, !11}
  !5 = !DILocalVariable(name: "i", scope: !2, file: !1, line: 2, type: !6)
  !6 = !DIBasicType(name: "U64", size: 64, encoding: DW_ATE_unsigned)
  !7 = distinct !DILexicalBlock(scope: !2, file: !1, line: 3, column: 1)
  !8 = !DILocation(line: 2, column: 1, scope: !2)
  !9 = !DILocation(line: 4, column: 1, scope: !7)
  !10 = !{i32 2, !"Debug Info Version", i32 3}
  !11 = !DILocalVariable(name: "n", arg: 3, scope: !2, file: !1, line: 1,
    type: !6)
  )";
  return ir;
}

TEST_F(UnswitchPolledLoopsTest, KeepsNoUnswitchOfAFunctionInWhichNoCopyForms)
{
  expect_no_unswitch(split_on_an_invariant(false));
}

// A function @f whose outer loop polls and runs an inner loop that doesn't
// poll. The inner loop counts the bytes of the array %a that equal %b, in the
// form that the full-LTO inliner leaves for `for x in a.values()`: a bounds
// check on each iteration, and the `{ i8, i1 }` result of the partial
// Array.apply in a phi. The vectorizer rejects a loop with such a phi. The
// inner loop's ID sets a vector width, because the fixture has no target.
// `filler` goes in the outer loop's latch.
static std::string counts_in_a_polled_loop(const std::string& filler)
{
  return std::string(declarations) + R"(
  define i64 @f(ptr %ctx, ptr %a, i64 %m, ptr %root, i8 %b) {
  entry:
    %size.addr = getelementptr inbounds nuw i8, ptr %a, i64 8
    %data.addr = getelementptr inbounds nuw i8, ptr %a, i64 24
    br label %header
  )" + inlined_poll("header", R"(
    %r = phi i64 [ 0, %entry ], [ %r.next, %outer.latch ]
    %t = phi i64 [ 0, %entry ], [ %t.next, %outer.latch ]
  )", "count.pre", rooted) + R"(
  count.pre:
    %size = load i64, ptr %size.addr
    %nonempty = icmp ult i64 0, %size
    br i1 %nonempty, label %count, label %outer.latch
  count:
    %i = phi i64 [ %i.next, %count.latch ], [ 0, %count.pre ]
    %c = phi i64 [ %c.next, %count.latch ], [ 0, %count.pre ]
    %i.next = add i64 %i, 1
    %inside = icmp ult i64 %i, %size
    br i1 %inside, label %count.load, label %count.got
  count.load:
    %data = load ptr, ptr %data.addr
    %p = getelementptr inbounds i8, ptr %data, i64 %i
    %byte = load i8, ptr %p
    %some = insertvalue { i8, i1 } undef, i8 %byte, 0
    %ok = insertvalue { i8, i1 } %some, i1 false, 1
    br label %count.got
  count.got:
    %got = phi { i8, i1 } [ %ok, %count.load ],
      [ { i8 undef, i1 true }, %count ]
    %failed = extractvalue { i8, i1 } %got, 1
    br i1 %failed, label %count.exit, label %count.use
  count.use:
    %x = extractvalue { i8, i1 } %got, 0
    %same = icmp eq i8 %x, %b
    %one = zext i1 %same to i64
    %c.next = add i64 %c, %one
    br label %count.latch
  count.latch:
    %more = icmp ult i64 %i.next, %size
    br i1 %more, label %count, label %count.exit, !llvm.loop !0
  count.exit:
    %counted = phi i64 [ %c, %count.got ], [ %c.next, %count.latch ]
    br label %outer.latch
  outer.latch:
    %add = phi i64 [ 0, %count.pre ], [ %counted, %count.exit ]
    )" + filler + R"(
    %t.next = add i64 %t, %add
    %r.next = add i64 %r, 1
    %done = icmp eq i64 %r.next, %m
    br i1 %done, label %exit, label %header
  exit:
    ret i64 %t.next
  }
  !0 = distinct !{!0, !1, !2}
  !1 = !{!"llvm.loop.vectorize.width", i32 4}
  !2 = !{!"llvm.loop.vectorize.enable", i1 true}
  )";
}

// Calls that make the outer loop of counts_in_a_polled_loop cost more to
// unswitch than LLVM's unswitch-threshold allows.
static std::string costly_filler()
{
  std::string filler;
  for(size_t i = 0; i < 64; i++)
    filler += "call void @other()\n";
  return filler;
}

TEST_F(UnswitchPolledLoopsTest, KeepsTheCleanupOfAnUnpolledLoopWhenNoCopyForms)
{
  {
    // Without the filler, the outer loop gets a copy without its poll, so the
    // filler's cost is what keeps the copy from forming below.
    SCOPED_TRACE("cheap outer loop");
    ASSERT_NO_FATAL_FAILURE(unswitch(counts_in_a_polled_loop("")));
    size_t copies = 0;
    for(const PolledLoop& loop : loops_of())
      copies += loop.depth == 1 && !loop.polls() &&
        loop.runtime_unroll_disabled;
    EXPECT_EQ(1u, copies);
  }
  {
    SCOPED_TRACE("costly outer loop");
    ASSERT_NO_FATAL_FAILURE(
      expect_no_unswitch(counts_in_a_polled_loop(costly_filler())));
    std::vector<PolledLoop> loops = loops_of();
    ASSERT_EQ(2u, loops.size());
    EXPECT_TRUE(loops[0].polls());
    EXPECT_FALSE(loops[1].polls());
    EXPECT_TRUE(vectorizes());
  }
}

TEST_F(UnswitchPolledLoopsTest, VectorizerRejectsTheUnpolledLoopBeforeThePass)
{
  // The control for the test above: without the pass's cleanup, the
  // vectorizer rejects the inner loop.
  ASSERT_NO_FATAL_FAILURE(parse(counts_in_a_polled_loop(costly_filler())));
  EXPECT_FALSE(vectorizes());
}

TEST_F(UnswitchPolledLoopsTest, PreservesNoAnalysisAfterARestore)
{
  ASSERT_NO_FATAL_FAILURE(parse(split_on_an_invariant(false)));
  Analyses analyses;
  llvm::Function* fn = module->getFunction("f");
  llvm::PreservedAnalyses preserved = pony::UnswitchPolledLoops().run(*fn,
    analyses.functions);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(preserved.allAnalysesInSetPreserved<llvm::CFGAnalyses>());
  EXPECT_FALSE(preserved.getChecker<llvm::LoopAnalysis>().preserved());
  analyses.functions.invalidate(*fn, preserved);
  EXPECT_EQ(nullptr,
    analyses.functions.getCachedResult<llvm::DominatorTreeAnalysis>(*fn));
  EXPECT_EQ(nullptr,
    analyses.functions.getCachedResult<llvm::LoopAnalysis>(*fn));
}

TEST_F(UnswitchPolledLoopsTest, RestoresTheDebugInfoOfAFunction)
{
  ASSERT_NO_FATAL_FAILURE(parse(split_on_an_invariant(true)));
  llvm::Function* fn = module->getFunction("f");
  llvm::DISubprogram* subprogram = fn->getSubprogram();
  ASSERT_NE(nullptr, subprogram);
  ASSERT_NO_FATAL_FAILURE(run_pass());
  bool broken_debug_info = true;
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs(), &broken_debug_info));
  EXPECT_FALSE(broken_debug_info);
  EXPECT_EQ(subprogram, fn->getSubprogram());
  llvm::DebugInfoFinder finder;
  finder.processModule(*module);
  EXPECT_EQ(1u, finder.subprogram_count());
  size_t argument_records = 0;
  for(llvm::BasicBlock& block : *fn)
  {
    for(llvm::Instruction& inst : block)
    {
      if(const llvm::DebugLoc& location = inst.getDebugLoc())
        EXPECT_EQ(subprogram, location->getScope()->getSubprogram());
      for(llvm::DbgVariableRecord& record :
        llvm::filterDbgVars(inst.getDbgRecordRange()))
      {
        EXPECT_EQ(subprogram,
          record.getVariable()->getScope()->getSubprogram());
        argument_records += record.getVariableLocationOp(0) == fn->getArg(2);
      }
    }
  }
  EXPECT_EQ(1u, argument_records);
}

TEST_F(UnswitchPolledLoopsTest, RestoresAFunctionWithAnInvokeAndALoopID)
{
  // The loop invokes @left, whose landing pad is outside the loop, and the
  // loop's latch has a loop ID. The loop writes the field that the heap test
  // reads, so no copy without the poll forms. %c is invariant in the loop, so
  // the group can unswitch on it.
  std::string ir = std::string(declarations) + R"(
  declare i32 @personality(...)
  define i64 @f(ptr %ctx, ptr %a, i64 %n, ptr %root, i1 %c)
    personality ptr @personality {
  entry:
    %empty = icmp eq i64 %n, 0
    br i1 %empty, label %exit, label %header
  )" + inlined_poll("header", R"(
    %i = phi i64 [ 0, %entry ], [ %i.next, %latch ]
  )", "body", rooted) + R"(
  body:
    store i64 %i, ptr %used.header
    br i1 %c, label %go.left, label %go.right
  go.left:
    invoke void @left() to label %joined unwind label %landing
  go.right:
    call void @right()
    br label %joined
  joined:
    %i.next = add i64 %i, 1
    br label %latch
  latch:
    %done = icmp eq i64 %i.next, %n
    br i1 %done, label %exit, label %header, !llvm.loop !0
  landing:
    %caught = landingpad { ptr, i32 } cleanup
    resume { ptr, i32 } %caught
  exit:
    %result = phi i64 [ 0, %entry ], [ %i.next, %latch ]
    ret i64 %result
  }
  !0 = distinct !{!0, !1}
  !1 = !{!"llvm.loop.mustprogress"}
  )";
  expect_no_unswitch(ir);
}

// A function @f with one loop like hash_loop's, with `body` in the loop. After
// the loop, @f calls itself with %n set to 0.
static std::string calls_itself(const std::string& body)
{
  return std::string(declarations) + R"(
  define i64 @f(ptr %ctx, ptr %a, i64 %n, ptr %root, i1 %c) {
  entry:
    %empty = icmp eq i64 %n, 0
    br i1 %empty, label %exit, label %header
  )" + inlined_poll("header", R"(
    %i = phi i64 [ 0, %entry ], [ %i.next, %latch ]
    %h = phi i64 [ 0, %entry ], [ %h.next, %latch ]
  )", "body", rooted) + R"(
  body:
    )" + body + R"(
    %p = getelementptr inbounds i8, ptr %a, i64 %i
    %byte = load i8, ptr %p
    %wide = zext i8 %byte to i64
    %h31 = mul i64 %h, 31
    %h.next = add i64 %h31, %wide
    %i.next = add i64 %i, 1
    br label %latch
  latch:
    %done = icmp eq i64 %i.next, %n
    br i1 %done, label %again, label %header
  again:
    %rest = call i64 @f(ptr %ctx, ptr %a, i64 0, ptr %root, i1 %c)
    %sum = add i64 %h.next, %rest
    br label %exit
  exit:
    %result = phi i64 [ 0, %entry ], [ %sum, %again ]
    ret i64 %result
  }
  )";
}

// The number of calls in `fn` to `fn`.
static size_t calls_to_itself(llvm::Function& fn)
{
  size_t count = 0;
  for(llvm::BasicBlock& block : fn)
    for(llvm::Instruction& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        count += call->getCalledFunction() == &fn;
  return count;
}

TEST_F(UnswitchPolledLoopsTest, RestoresAFunctionThatCallsItself)
{
  // The loop writes the field that the heap test reads, so no copy without the
  // poll forms. %c is invariant in the loop, so the group can unswitch on it.
  expect_no_unswitch(calls_itself(std::string(
    "store i64 %i, ptr %used.header\n") + branch_on_c));
  EXPECT_EQ(1u, calls_to_itself(*module->getFunction("f")));
}

TEST_F(UnswitchPolledLoopsTest, GivesACopyToALoopInAFunctionThatCallsItself)
{
  ASSERT_NO_FATAL_FAILURE(unswitch(calls_itself("")));
  expect_copy_without_poll();
  EXPECT_EQ(1u, calls_to_itself(*module->getFunction("f")));
}

// The number of times RecordedBlocks computed and invalidated a result, and
// whether the function held the recorded blocks at the last invalidation.
struct BlockRecord
{
  size_t computed = 0;
  size_t invalidated = 0;
  bool present = false;
};

// A function analysis whose result holds the function's blocks at the time
// the analysis runs. When the analysis manager invalidates the result, the
// result records whether the function still holds each of those blocks. It
// compares pointers only, so it reads no deleted block.
class RecordedBlocks : public llvm::AnalysisInfoMixin<RecordedBlocks>
{
public:
  struct Result
  {
    llvm::Function* fn;
    std::vector<const llvm::BasicBlock*> blocks;
    BlockRecord* record;

    bool invalidate(llvm::Function&, const llvm::PreservedAnalyses& preserved,
      llvm::FunctionAnalysisManager::Invalidator&)
    {
      if(preserved.getChecker<RecordedBlocks>().preserved())
        return false;
      std::set<const llvm::BasicBlock*> held;
      for(llvm::BasicBlock& block : *fn)
        held.insert(&block);
      record->present = true;
      for(const llvm::BasicBlock* block : blocks)
        record->present &= held.count(block) == 1;
      record->invalidated++;
      return true;
    }
  };

  explicit RecordedBlocks(BlockRecord* record) : record(record) {}

  Result run(llvm::Function& fn, llvm::FunctionAnalysisManager&)
  {
    record->computed++;
    Result result{&fn, {}, record};
    for(llvm::BasicBlock& block : fn)
      result.blocks.push_back(&block);
    return result;
  }

private:
  friend llvm::AnalysisInfoMixin<RecordedBlocks>;
  static llvm::AnalysisKey Key;
  BlockRecord* record;
};

llvm::AnalysisKey RecordedBlocks::Key;

TEST_F(UnswitchPolledLoopsTest, InvalidatesTheAnalysesBeforeItRestoresABody)
{
  // The test computes RecordedBlocks after each pass of the group. A pass
  // manager invalidates a pass's analyses before it runs the after-pass
  // callbacks, so the result from after the group's last pass is cached when
  // the pass restores @f.
  ASSERT_NO_FATAL_FAILURE(parse(split_on_an_invariant(false)));
  llvm::PassInstrumentationCallbacks callbacks;
  Analyses analyses(&callbacks);
  BlockRecord record;
  analyses.functions.registerPass([&record]
    {
      return RecordedBlocks(&record);
    });
  llvm::FunctionAnalysisManager& functions = analyses.functions;
  callbacks.registerAfterPassCallback(
    [&functions](llvm::StringRef, llvm::Any ir, const llvm::PreservedAnalyses&)
    {
      if(auto* fn = llvm::any_cast<const llvm::Function*>(&ir))
        functions.getResult<RecordedBlocks>(
          const_cast<llvm::Function&>(**fn));
    });
  llvm::Function* fn = module->getFunction("f");
  llvm::PreservedAnalyses preserved = pony::UnswitchPolledLoops().run(*fn,
    functions);
  ASSERT_FALSE(preserved.allAnalysesInSetPreserved<llvm::CFGAnalyses>());
  functions.invalidate(*fn, preserved);
  ASSERT_GE(record.computed, 1u);
  EXPECT_EQ(record.computed, record.invalidated);
  EXPECT_TRUE(record.present);
}

TEST_F(UnswitchPolledLoopsTest, ChangesNothingInAFunctionWithAnAssignmentID)
{
  // The store in the loop has a DIAssignID and a dbg_assign record. The pass
  // can't restore a function in which an instruction has a DIAssignID, so it
  // skips the function, although the loop could otherwise get a copy.
  expect_unchanged(std::string(declarations) + R"(
  define i64 @f(ptr %ctx, ptr %a, i64 %n, ptr %root) !dbg !2 {
  entry:
    %slot = alloca i64, align 8, !DIAssignID !7
    #dbg_assign(i1 poison, !5, !DIExpression(), !7, ptr %slot,
      !DIExpression(), !8)
    %empty = icmp eq i64 %n, 0
    br i1 %empty, label %exit, label %header
  )" + inlined_poll("header", R"(
    %i = phi i64 [ 0, %entry ], [ %i.next, %body ]
    %h = phi i64 [ 0, %entry ], [ %h.next, %body ]
  )", "body", rooted) + R"(
  body:
    %p = getelementptr inbounds i8, ptr %a, i64 %i
    %byte = load i8, ptr %p
    %wide = zext i8 %byte to i64
    %h31 = mul i64 %h, 31
    %h.next = add i64 %h31, %wide
    store i64 %h.next, ptr %slot, align 8, !DIAssignID !9
    #dbg_assign(i64 %h.next, !5, !DIExpression(), !9, ptr %slot,
      !DIExpression(), !8)
    %i.next = add i64 %i, 1
    %done = icmp eq i64 %i.next, %n
    br i1 %done, label %exit, label %header
  exit:
    %result = phi i64 [ 0, %entry ], [ %h.next, %body ]
    ret i64 %result
  }
  !llvm.dbg.cu = !{!0}
  !llvm.module.flags = !{!10, !11}
  !0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1,
    producer: "ponyc", isOptimized: true, runtimeVersion: 0,
    emissionKind: FullDebug)
  !1 = !DIFile(filename: "f.pony", directory: "/")
  !2 = distinct !DISubprogram(name: "f", scope: !1, file: !1, line: 1,
    type: !3, scopeLine: 1, spFlags: DISPFlagDefinition | DISPFlagOptimized,
    unit: !0, retainedNodes: !4)
  !3 = !DISubroutineType(types: !{null})
  !4 = !{!5}
  !5 = !DILocalVariable(name: "h", scope: !2, file: !1, line: 2, type: !6)
  !6 = !DIBasicType(name: "U64", size: 64, encoding: DW_ATE_unsigned)
  !7 = distinct !DIAssignID()
  !8 = !DILocation(line: 2, column: 1, scope: !2)
  !9 = distinct !DIAssignID()
  !10 = !{i32 2, !"Debug Info Version", i32 3}
  !11 = !{i32 7, !"debug-info-assignment-tracking", i1 true}
  )");
}

TEST_F(UnswitchPolledLoopsTest, ChangesNothingWithAnInlinedAndACalledPoll)
{
  // The poll before the loop still calls ponyint_gc_poll, and the poll in the
  // loop is inlined.
  std::string ir = std::string(declarations) + R"(
    define i64 @f(ptr %ctx, ptr %a, i64 %n, ptr %root) {
    entry:
      %early = call ptr @ponyint_gc_poll(ptr %ctx, ptr null)
      %early.idle = icmp eq ptr %early, null
      br i1 %early.idle, label %start, label %early.finish
    early.finish:
      call void @gc_finish_roots(ptr %early, ptr %root)
      br label %start
    start:
      %empty = icmp eq i64 %n, 0
      br i1 %empty, label %exit, label %header
    )" + inlined_poll("header", R"(
      %i = phi i64 [ 0, %start ], [ %i.next, %body ]
      %h = phi i64 [ 0, %start ], [ %h.next, %body ]
    )", "body", rooted) + R"(
    body:
      %p = getelementptr inbounds i8, ptr %a, i64 %i
      %byte = load i8, ptr %p
      %wide = zext i8 %byte to i64
      %h31 = mul i64 %h, 31
      %h.next = add i64 %h31, %wide
      %i.next = add i64 %i, 1
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %header
    exit:
      %result = phi i64 [ 0, %start ], [ %h.next, %body ]
      ret i64 %result
    }
  )";
  expect_unchanged(ir);
}

TEST_F(UnswitchPolledLoopsTest, ChangesNothingInAFunctionWithABlockAddress)
{
  // The pass can't restore a function in which a block's address is taken, so
  // it skips the function, although the loop could otherwise get a copy.
  expect_unchanged(hash_loop(rooted, "", "",
    "@target = constant ptr blockaddress(@f, %body)\n"));
}

TEST_F(UnswitchPolledLoopsTest, KeepsABlockAddressOfALoopWithoutACopy)
{
  // The loop has two latches, because LoopSimplify can't merge a back edge
  // from an indirectbr. The indirectbr's target is loaded from a table of block
  // addresses, so that SimplifyCFG keeps it. No copy forms. The check for an
  // address-taken block keeps the pass off @f. Without that check, the restore
  // would delete @f's blocks and replace the addresses in the table.
  expect_unchanged(std::string(declarations) + R"(
    @targets = constant [2 x ptr]
      [ptr blockaddress(@f, %header), ptr blockaddress(@f, %exit)]
    define void @f(ptr %ctx, ptr %root, i64 %k, i64 %n, i1 %c) {
    entry:
      br label %header
    )" + inlined_poll("header", R"(
      %i = phi i64 [ 0, %entry ], [ %i.next, %latch ], [ %i.next, %jump ]
    )", "body", rooted) + R"(
    body:
      %i.next = add i64 %i, 1
      br i1 %c, label %latch, label %jump
    latch:
      %done = icmp eq i64 %i.next, %n
      br i1 %done, label %exit, label %header, !llvm.loop !0
    jump:
      %slot = getelementptr inbounds [2 x ptr], ptr @targets, i64 0, i64 %k
      %target = load ptr, ptr %slot
      indirectbr ptr %target, [label %header, label %exit], !llvm.loop !0
    exit:
      ret void
    }
    !0 = distinct !{!0, !1}
    !1 = !{!"llvm.loop.mustprogress"}
  )");
}

// Records the names of the passes that run, as lld's pipelines run them.
struct PassNames
{
  llvm::PassInstrumentationCallbacks callbacks;
  std::vector<std::string> names;

  PassNames()
  {
    callbacks.registerBeforeNonSkippedPassCallback(
      [this](llvm::StringRef name, llvm::Any)
      {
        names.push_back(name.str());
      });
  }

  bool ran(const char* pass) const
  {
    for(const std::string& name : names)
      if(name.find(pass) != std::string::npos)
        return true;
    return false;
  }
};

TEST_F(UnswitchPolledLoopsTest, PluginAddsThePassOnlyToTheFullLTOPipeline)
{
  // lld builds each pipeline with its own PassBuilder. This test builds the
  // full-LTO pipeline at O3 before the others, so a flag that PassBuilders
  // share would also reach the pipelines that the test builds after it. lld
  // builds the full-LTO pipeline at O0, O1 and O2 with the same call as at O3.
  // @f has external linkage, so the full-LTO pipeline keeps it until the pass
  // runs.
  enum class Pipeline
  {
    full_lto, thin_lto, per_module, o0, full_lto_o0, full_lto_o1, full_lto_o2
  };
  const std::pair<Pipeline, const char*> pipelines[] = {
    {Pipeline::full_lto, "full LTO"}, {Pipeline::thin_lto, "ThinLTO"},
    {Pipeline::per_module, "per module"}, {Pipeline::o0, "O0"},
    {Pipeline::full_lto_o0, "full LTO at O0"},
    {Pipeline::full_lto_o1, "full LTO at O1"},
    {Pipeline::full_lto_o2, "full LTO at O2"}};
  for(const auto& [pipeline, label] : pipelines)
  {
    SCOPED_TRACE(label);
    ASSERT_NO_FATAL_FAILURE(parse(hash_loop(rooted)));
    PassNames names;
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
    const llvm::OptimizationLevel O3 = llvm::OptimizationLevel::O3;
    llvm::ModulePassManager module_passes;
    switch(pipeline)
    {
      case Pipeline::full_lto:
        module_passes = passes.buildLTODefaultPipeline(O3, nullptr);
        break;
      case Pipeline::thin_lto:
        module_passes = passes.buildThinLTODefaultPipeline(O3, nullptr);
        break;
      case Pipeline::per_module:
        module_passes = passes.buildPerModuleDefaultPipeline(O3);
        break;
      case Pipeline::o0:
        module_passes =
          passes.buildO0DefaultPipeline(llvm::OptimizationLevel::O0);
        break;
      case Pipeline::full_lto_o0:
        module_passes = passes.buildLTODefaultPipeline(
          llvm::OptimizationLevel::O0, nullptr);
        break;
      case Pipeline::full_lto_o1:
        module_passes = passes.buildLTODefaultPipeline(
          llvm::OptimizationLevel::O1, nullptr);
        break;
      case Pipeline::full_lto_o2:
        module_passes = passes.buildLTODefaultPipeline(
          llvm::OptimizationLevel::O2, nullptr);
        break;
    }
    module_passes.run(*module, modules);
    EXPECT_EQ(
      pipeline == Pipeline::full_lto || pipeline == Pipeline::full_lto_o2,
      names.ran("UnswitchPolledLoops"));
  }
}

}
