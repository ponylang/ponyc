#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>

#include <lto_attributes.h>
#include <lto_metadata.h>

#include "llvm_config_begin.h"
#include <gc_calls.h>
#include <idle_polls.h>
#include <ponylto_plugin.h>
#include <llvm/Analysis/LazyCallGraph.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include "llvm_config_end.h"

namespace
{

#define COLLECTING "\"" PONY_ATTR_GC_COLLECTING "\""
#define NEEDS_POLL "\"" PONY_ATTR_GC_NEEDS_POLL "\""
#define TAIL_DISPATCH "\"" PONY_ATTR_GC_TAIL_DISPATCH "\""
#define ALLOC_FREE "\"" PONY_ATTR_GC_ALLOC_FREE "\""
#define NOALLOC "\"" PONY_ATTR_NOALLOC "\""
#define RECORD "\"" PONY_ATTR_GC_RECORD "\""
#define BORROW "!" PONY_MD_GC_BORROW " !{}"

static const char* const declarations = R"(
  declare ptr @ponyint_gc_poll(ptr, ptr, ptr)
  declare ptr @ponyint_gc_begin_mark(ptr, ptr)
  declare i1 @ponyint_gc_finish(ptr)
  declare ptr @pony_alloc_small(ptr, i32)
  declare void @unknown()
  declare void @use(ptr)
  declare void @noalloc() )" NOALLOC R"(
  declare void @trace(ptr, ptr)
  declare void @alloc_free() )" ALLOC_FREE R"(
  declare void @alloc_free_noipa() noipa )" ALLOC_FREE R"(
  declare extern_weak void @alloc_free_weak() )" ALLOC_FREE "\n";

// A poll of a collecting copy. `name` makes its values unique.
static std::string poll(const std::string& name)
{
  return "%" + name + " = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, "
    "ptr %ctx)\n"
    "%" + name + ".none = icmp eq ptr %" + name + ", null\n"
    "br i1 %" + name + ".none, label %" + name + ".end, label %" + name +
      ".trace\n" +
    name + ".trace:\n"
    "%" + name + ".done = call i1 @ponyint_gc_finish(ptr %" + name + ")\n"
    "br label %" + name + ".end\n" +
    name + ".end:\n";
}

// The same poll after the inliner replaced ponyint_gc_poll with its body.
static std::string inlined_poll(const std::string& name)
{
  return
    "%" + name + ".used = load i64, ptr %ctx\n"
    "%" + name + ".next.at = getelementptr i8, ptr %ctx, i64 8\n"
    "%" + name + ".next = load i64, ptr %" + name + ".next.at\n"
    "%" + name + ".due = icmp ugt i64 %" + name + ".used, %" + name + ".next\n"
    "br label %" + name + ".test\n" +
    name + ".test:\n"
    "br i1 %" + name + ".due, label %" + name + ".mark, label %" + name +
      ".resume\n" +
    name + ".mark:\n"
    "%" + name + ".begun = call ptr @ponyint_gc_begin_mark(ptr %ctx, "
      "ptr %parent)\n"
    "br label %" + name + ".resume\n" +
    name + ".resume:\n"
    "%" + name + " = phi ptr [ %" + name + ".begun, %" + name + ".mark ], "
      "[ null, %" + name + ".test ]\n"
    "%" + name + ".none = icmp eq ptr %" + name + ", null\n"
    "br i1 %" + name + ".none, label %" + name + ".end, label %" + name +
      ".trace\n" +
    name + ".trace:\n"
    "%" + name + ".done = call i1 @ponyint_gc_finish(ptr %" + name + ")\n"
    "br label %" + name + ".end\n" +
    name + ".end:\n";
}

// A function @name with a collecting copy's parameters. %p points to memory
// that isn't the function's own.
static std::string function(const std::string& name, const std::string& body,
  const std::string& attributes = COLLECTING,
  const std::string& linkage = "")
{
  return "define " + linkage + " void @" + name + "(ptr %ctx, ptr %p, "
    "ptr %parent) " + attributes + " {\nentry:\n" + body + "ret void\n}\n";
}

static std::string call(const std::string& name)
{
  return "call void @" + name + "(ptr %ctx, ptr %p, ptr %parent)\n";
}

class IdlePollsTest : public testing::Test
{
protected:
  llvm::LLVMContext ctx;
  std::unique_ptr<llvm::Module> module;

  // Runs the passes on `functions` in the order in which full LTO does. When
  // `level` is set, runs everything that libponylto's plugin adds at that point
  // of a full LTO link at `level`.
  void run(const std::string& functions,
    std::optional<llvm::OptimizationLevel> level = std::nullopt)
  {
    llvm::SMDiagnostic diagnostic;
    module = llvm::parseAssemblyString(declarations + functions, diagnostic,
      ctx);
    ASSERT_NE(nullptr, module) << diagnostic.getMessage().str() << "\n"
      << diagnostic.getLineContents().str();
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

    llvm::PassBuilder passes;
    if(level)
      getPonyLTOPluginInfo().RegisterPassBuilderCallbacks(passes);
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager function_analyses;
    llvm::CGSCCAnalysisManager sccs;
    llvm::ModuleAnalysisManager modules;
    passes.registerModuleAnalyses(modules);
    passes.registerCGSCCAnalyses(sccs);
    passes.registerFunctionAnalyses(function_analyses);
    passes.registerLoopAnalyses(loops);
    passes.crossRegisterProxies(loops, function_analyses, sccs, modules);
    llvm::CGSCCPassManager walk;
    llvm::ModulePassManager module_passes;
    if(level)
    {
      // This tells the plugin that the link is a full LTO link.
      passes.invokeFullLinkTimeOptimizationEarlyEPCallbacks(module_passes,
        *level);
      passes.invokeCGSCCOptimizerLateEPCallbacks(walk, *level);
    }
    else
    {
      walk.addPass(pony::InlineIdleCopies(llvm::OptimizationLevel::O3));
      walk.addPass(llvm::createCGSCCToFunctionPassAdaptor(
        pony::RemoveDeadGcFrames()));
      walk.addPass(llvm::createCGSCCToFunctionPassAdaptor(
        pony::RemoveIdlePolls()));
    }
    module_passes.addPass(
      llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(walk)));
    module_passes.run(*module, modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    check_graph(modules.getCachedResult<llvm::LazyCallGraphAnalysis>(*module));
  }

  // LLVM's later passes use the call graph, so it has to have every call that a
  // pass adds to a function.
  void check_graph(llvm::LazyCallGraph* graph)
  {
    ASSERT_NE(nullptr, graph);
    for(llvm::Function& caller : *module)
    {
      for(llvm::Instruction& inst : llvm::instructions(caller))
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        llvm::Function* callee = call == nullptr ? nullptr :
          call->getCalledFunction();
        if(callee == nullptr || callee->isDeclaration())
          continue;
        llvm::LazyCallGraph::Edge* edge =
          graph->get(caller).populate().lookup(graph->get(*callee));
        ASSERT_NE(nullptr, edge);
        EXPECT_TRUE(edge->isCall());
      }
    }
  }

  size_t count(const char* name,
    llvm::function_ref<bool(const llvm::Instruction&)> matches)
  {
    size_t found = 0;
    for(const llvm::Instruction& inst :
      llvm::instructions(*module->getFunction(name)))
      found += matches(inst);
    return found;
  }

  size_t calls(const std::string& callee, const char* name = "f")
  {
    return count(name, [&](const llvm::Instruction& inst)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        return call != nullptr && call->getCalledFunction() != nullptr &&
          call->getCalledFunction()->getName() == callee;
      });
  }

  size_t polls(const char* name = "f")
  {
    return calls("ponyint_gc_poll", name) +
      calls("ponyint_gc_begin_mark", name);
  }

  // Expects a collecting copy with `code` between two polls to keep its polls,
  // or to have none left. Checks both forms of a poll.
  void expect_polls(bool stay, const std::string& code,
    const std::string& others = "", const std::string& attributes = COLLECTING)
  {
    size_t expected = stay ? 2 : 0;
    ASSERT_NO_FATAL_FAILURE(run(others +
      function("f", poll("a") + code + poll("b"), attributes)));
    EXPECT_EQ(expected, polls()) << code;
    EXPECT_EQ(expected, calls("ponyint_gc_finish")) << code;
    ASSERT_NO_FATAL_FAILURE(run(others +
      function("f", inlined_poll("a") + code + inlined_poll("b"),
        attributes)));
    EXPECT_EQ(expected, polls()) << code;
    EXPECT_EQ(expected, calls("ponyint_gc_finish")) << code;
  }
};

} // namespace

TEST_F(IdlePollsTest, PollsGoWhenNothingAllocates)
{
  expect_polls(false, "");
  expect_polls(false, "%v = load i64, ptr %p\n");
}

// ponyc gives its own stores no TBAA tag.
TEST_F(IdlePollsTest, PonyStoreDoesNotKeepPolls)
{
  expect_polls(false, "store i64 1, ptr %p\n");
}

TEST_F(IdlePollsTest, PollsStayWithAnAllocation)
{
  expect_polls(true, "%o = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "call void @use(ptr %o)\n");
}

TEST_F(IdlePollsTest, PollsStayWithAnAtomicWrite)
{
  expect_polls(true, "%o = atomicrmw add ptr %p, i64 1 seq_cst\n");
}

TEST_F(IdlePollsTest, PollsStayWithAnUnknownCall)
{
  expect_polls(true, "call void @unknown()\n");
  expect_polls(true, "%fn = load ptr, ptr %p\ncall void %fn()\n");
}

// Many C math functions can write errno.
TEST_F(IdlePollsTest, LibraryCallThatWritesErrnoDoesNotKeepPolls)
{
  const std::string call = "%t = call double @tan(double 1.0)\n";
  expect_polls(false, call,
    "declare double @tan(double) memory(errnomem: write)\n");
  // Without the attribute, the function can also write other memory.
  expect_polls(true, call, "declare double @tan(double)\n");
}

// Runtime code that the inliner copied can write heap.used or heap.next_gc.
TEST_F(IdlePollsTest, PollsStayWithARuntimeStore)
{
  const std::string tag = "!0 = !{!1, !1, i64 0}\n"
    "!1 = !{!\"long\", !2, i64 0}\n!2 = !{!\"root\"}\n";
  expect_polls(true, "store i64 0, ptr %p, !tbaa !0\n", tag);
}

// A \noalloc\ function can request a collection with pony_triggergc.
TEST_F(IdlePollsTest, PollsStayWithANoallocCallThatCanRequestACollection)
{
  expect_polls(true, "call void @noalloc()\n");
}

// A caller that ends with a call to a recursive copy or to a tail dispatch
// leaves out its own poll.
TEST_F(IdlePollsTest, PollsStayWhenACallerReliesOnThem)
{
  expect_polls(true, "", "", COLLECTING " " NEEDS_POLL);
  expect_polls(true, "", "", COLLECTING " " TAIL_DISPATCH);
}

// A function that isn't a collecting copy has no caller that polls for it.
TEST_F(IdlePollsTest, PollsStayInOtherFunctions)
{
  expect_polls(true, "", "", "");
}

TEST_F(IdlePollsTest, CalleeThatNeverAllocatesDoesNotKeepPolls)
{
  expect_polls(false, call("g"),
    function("g", "store i64 1, ptr %p\n", "noinline"));
  expect_polls(false, call("g"),
    function("g", poll("c"), COLLECTING " noinline"));
}

// ponyc adds the attribute only after it has checked the function's body in the
// other package.
TEST_F(IdlePollsTest, DeclarationThatPonycProvedAllocationFreeDoesNotKeepPolls)
{
  expect_polls(false, "call void @alloc_free()\n");
  expect_polls(true, "call void @alloc_free_noipa()\n");
  expect_polls(true, "call void @alloc_free_weak()\n");
  // The attribute doesn't count on an exact definition. Its body does.
  expect_polls(true, call("g"), function("g",
    "call ptr @pony_alloc_small(ptr %ctx, i32 0)\n", "noinline " ALLOC_FREE));
}

TEST_F(IdlePollsTest, CalleeThatAllocatesKeepsPolls)
{
  const std::string allocates =
    "%o = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "call void @use(ptr %o)\n";
  expect_polls(true, call("g"), function("g", allocates, "noinline"));
  expect_polls(true, call("g"), function("g", call("h"), "noinline") +
    function("h", allocates, "noinline"));
}

// The definition that the program uses can be another one, which allocates.
TEST_F(IdlePollsTest, InexactCalleeKeepsPolls)
{
  expect_polls(true, call("g"),
    function("g", "", "noinline", "available_externally"));
  expect_polls(true, call("g"), function("g", "", "noinline", "weak"));
  // NoAllocCheck can replace a noipa function with a copy that allocates.
  expect_polls(true, call("g"), function("g", "", "noinline noipa"));
}

// ThinLTO inlines such a definition into its callers.
TEST_F(IdlePollsTest, InexactCopyLosesItsPollsButGetsNoMark)
{
  ASSERT_NO_FATAL_FAILURE(run(
    function("f", poll("a"), COLLECTING, "available_externally")));
  EXPECT_EQ(0u, polls());
  EXPECT_FALSE(module->getFunction("f")->hasFnAttribute(
    PONY_ATTR_GC_NEVER_DUE));
}

// HeapToStack leaves the fields of an object in a stack slot.
TEST_F(IdlePollsTest, ObjectOnTheStackGoes)
{
  auto is_slot = [](const llvm::Instruction& inst)
    { return llvm::isa<llvm::AllocaInst>(inst); };
  ASSERT_NO_FATAL_FAILURE(run(function("f",
    "%object = alloca [16 x i8]\nstore ptr %p, ptr %object\n" + poll("a") +
    "%field = load ptr, ptr %object\nstore i64 1, ptr %field\n")));
  EXPECT_EQ(0u, polls());
  EXPECT_EQ(0u, count("f", is_slot));
}

// What a poll leaves behind counts in the inline cost of the copy, and so does
// an object in a stack slot.
TEST_F(IdlePollsTest, CleanupLeavesNothingOfAPollOrAStackSlot)
{
  for(const std::string& p : {poll("a"), inlined_poll("a")})
  {
    ASSERT_NO_FATAL_FAILURE(run(function("f", p)));
    EXPECT_EQ(1u, module->getFunction("f")->size()) << p;
    EXPECT_EQ(1u, module->getFunction("f")->getEntryBlock().size()) << p;
  }

  ASSERT_NO_FATAL_FAILURE(run(function("f", poll("a") + R"(
    %slot = alloca i64
    store i64 0, ptr %slot
    br label %loop
  loop:
    %i = load i64, ptr %slot
    %next = add i64 %i, 1
    store i64 %next, ptr %slot
    %size = load i64, ptr %p
    %more = icmp ult i64 %next, %size
    br i1 %more, label %loop, label %end
  end:
  )")));
  EXPECT_EQ(0u, count("f", [](const llvm::Instruction& inst)
    { return llvm::isa<llvm::AllocaInst>(inst); }));
}

TEST_F(IdlePollsTest, RecursionKeepsPolls)
{
  expect_polls(true, call("f"));
  expect_polls(true, call("g"), function("g", call("f"), "noinline"));
}

TEST_F(IdlePollsTest, CallToAnIdleCopyIsInlined)
{
  ASSERT_NO_FATAL_FAILURE(run(
    function("g", poll("a") + "store i64 1, ptr %p\n") +
    function("f", call("g") + "call void @unknown()\n", "")));
  EXPECT_EQ(0u, calls("g"));
  EXPECT_EQ(1u, calls("unknown"));
}

// Inlining `g` gives `f` a call to a function that it didn't call before.
TEST_F(IdlePollsTest, IdleCopyThatCallsAnotherFunctionIsInlined)
{
  ASSERT_NO_FATAL_FAILURE(run(
    function("h", "store i64 1, ptr %p\n", "noinline") +
    function("g", poll("a") + call("h")) +
    function("f", call("g"), "")));
  EXPECT_EQ(0u, calls("g"));
  EXPECT_EQ(1u, calls("h"));
}

// `f` and `h` are in the same recursive cycle. Inlining `g` gives each of them
// a call to a function that it didn't call before.
TEST_F(IdlePollsTest, EveryFunctionOfACycleInlinesIdleCopies)
{
  ASSERT_NO_FATAL_FAILURE(run(
    function("k", "store i64 1, ptr %p\n", "noinline") +
    function("g", poll("a") + call("k")) +
    function("f", call("g") + call("h"), "noinline") +
    function("h", call("g") + call("f"), "noinline")));
  EXPECT_EQ(0u, calls("g", "f"));
  EXPECT_EQ(0u, calls("g", "h"));
  EXPECT_EQ(1u, calls("k", "f"));
  EXPECT_EQ(1u, calls("k", "h"));
}

// These copies keep their polls, even when nothing in them allocates.
TEST_F(IdlePollsTest, CallToACopyWhosePollsStayIsLeftAlone)
{
  for(const char* attribute : {NEEDS_POLL, TAIL_DISPATCH})
  {
    ASSERT_NO_FATAL_FAILURE(run(
      function("g", poll("a"), std::string(COLLECTING " ") + attribute) +
      function("f", call("g"), "")));
    EXPECT_TRUE(module->getFunction("g")->hasFnAttribute(
      PONY_ATTR_GC_NEVER_DUE)) << attribute;
    EXPECT_EQ(1u, calls("g")) << attribute;
  }
}

TEST_F(IdlePollsTest, NoinlineCallToAnIdleCopyStays)
{
  ASSERT_NO_FATAL_FAILURE(run(
    function("g", poll("a"), COLLECTING " noinline") +
    function("f", call("g"), "")));
  EXPECT_EQ(1u, calls("g"));
}

// LLVM's inliner has already processed every other call.
TEST_F(IdlePollsTest, CallToAnotherFunctionIsLeftAlone)
{
  const std::string f = function("f", call("g"), "");
  ASSERT_NO_FATAL_FAILURE(run(function("g", "store i64 1, ptr %p\n", "") + f));
  EXPECT_EQ(1u, calls("g"));
  ASSERT_NO_FATAL_FAILURE(run(
    function("g", poll("a") + "call void @unknown()\n") + f));
  EXPECT_EQ(1u, calls("g"));
}

// The frame record %frame that `f` passes to `g`, with one root.
static std::string frame(const std::string& root)
{
  return R"(
    %frame = alloca { ptr, ptr, ptr }
    store ptr null, ptr %frame
    %trace.at = getelementptr i8, ptr %frame, i64 8
    store ptr @trace, ptr %trace.at
    %root = call ptr asm sideeffect "", "=r,0"(ptr )" + root + "), " BORROW R"(
    %root.at = getelementptr i8, ptr %frame, i64 16
    store ptr %root, ptr %root.at
  )";
}

TEST_F(IdlePollsTest, UnusedBorrowGoes)
{
  ASSERT_NO_FATAL_FAILURE(run(function("f",
    "%root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p), " BORROW "\n",
    "")));
  EXPECT_EQ(1u, module->getFunction("f")->getEntryBlock().size());
}

TEST_F(IdlePollsTest, UnusedBorrowStaysInAnOptnoneFunction)
{
  ASSERT_NO_FATAL_FAILURE(run(function("f",
    "%root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p), " BORROW "\n",
    "optnone noinline")));
  EXPECT_EQ(2u, module->getFunction("f")->getEntryBlock().size());
}

TEST_F(IdlePollsTest, RecordOfAnInlinedCallGoes)
{
  auto is_asm = [](const llvm::Instruction& inst)
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    return call != nullptr && call->isInlineAsm();
  };
  auto is_slot = [](const llvm::Instruction& inst)
    { return llvm::isa<llvm::AllocaInst>(inst); };
  const std::string record =
    "%record = call ptr asm \"\", \"=r,0\"(ptr %frame) "
    RECORD "\ncall void @g(ptr %ctx, ptr %p, ptr %record)\n";
  // ponyc passes the frame through a GC frame record call only on some
  // platforms, and only for some signatures. A root that isn't a pointer, such
  // as a tuple, has no borrow.
  const struct
  {
    std::string body;
    size_t asm_calls;
  } forms[] = {
    {frame("%p") + record, 2},
    {frame("%p") + "call void @g(ptr %ctx, ptr %p, ptr %frame)\n", 1},
    {"%frame = alloca { ptr, i64 }\nstore i64 1, ptr %frame\n" + record, 1},
  };
  for(const auto& [form, asm_calls] : forms)
  {
    const std::string f = function("f", form, "");
    ASSERT_NO_FATAL_FAILURE(run(function("g", poll("a")) + f));
    EXPECT_EQ(0u, calls("g")) << form;
    EXPECT_EQ(0u, count("f", is_asm)) << form;
    EXPECT_EQ(0u, count("f", is_slot)) << form;

    ASSERT_NO_FATAL_FAILURE(run(
      function("g", poll("a") + "call void @unknown()\n") + f));
    EXPECT_EQ(1u, calls("g")) << form;
    EXPECT_EQ(asm_calls, count("f", is_asm)) << form;
    EXPECT_EQ(1u, count("f", is_slot)) << form;
  }
}

// At O3, the callee of a call that runs often can be bigger.
TEST_F(IdlePollsTest, CallInNestedLoopsIsInlinedAsAtO3)
{
  std::string big;
  for(int i = 0; i < 100; i++)
    big += "store volatile i64 " + std::to_string(i) + ", ptr %p\n";
  const std::string g = function("g", poll("a") + big);
  auto loop_of = [](const std::string& body)
  {
    return "br label %outer\nouter:\n"
      "%i = phi i64 [ 0, %entry ], [ %i.next, %outer.end ]\n"
      "br label %inner\ninner:\n"
      "%j = phi i64 [ 0, %outer ], [ %j.next, %inner ]\n" + body +
      "%j.next = add i64 %j, 1\n%j.more = icmp ult i64 %j.next, 1000\n"
      "br i1 %j.more, label %inner, label %outer.end\nouter.end:\n"
      "%i.next = add i64 %i, 1\n%i.more = icmp ult i64 %i.next, 1000\n"
      "br i1 %i.more, label %outer, label %done\ndone:\n";
  };
  ASSERT_NO_FATAL_FAILURE(run(g + function("f", loop_of(call("g")), "")));
  EXPECT_EQ(0u, calls("g"));
  ASSERT_NO_FATAL_FAILURE(run(g + function("f", call("g"), "")));
  EXPECT_EQ(1u, calls("g"));
  EXPECT_EQ(0u, polls("g"));
  // The plugin gives the pass the level of the link.
  const std::string f = function("f", loop_of(call("g")), "");
  ASSERT_NO_FATAL_FAILURE(run(g + f, llvm::OptimizationLevel::O3));
  EXPECT_EQ(0u, calls("g"));
  ASSERT_NO_FATAL_FAILURE(run(g + f, llvm::OptimizationLevel::O2));
  EXPECT_EQ(1u, calls("g"));
  EXPECT_EQ(0u, polls("g"));
  // The call to `g` runs once in `h`, but often in `f`.
  ASSERT_NO_FATAL_FAILURE(run(g + function("h", poll("a") + call("g")) +
    function("f", loop_of(call("h")), "")));
  EXPECT_EQ(1u, calls("g", "h"));
  EXPECT_EQ(0u, calls("h"));
  EXPECT_EQ(0u, calls("g"));
}
