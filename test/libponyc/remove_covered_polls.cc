#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>

#include <lto_attributes.h>
#include <lto_metadata.h>

#include "llvm_config_begin.h"
#include <ponylto_plugin.h>
#include <remove_covered_polls.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include "llvm_config_end.h"

namespace
{

#define FINISH_ROOTS "\"" PONY_ATTR_GC_FINISH_ROOTS "\""
#define NOALLOC "\"" PONY_ATTR_NOALLOC "\""

// The declarations that the functions below use, and two functions with a body:
// @polls ends with a poll on every path, and @may_poll has a path without one.
static const char* const declarations = R"(
  @context = thread_local global ptr null
  declare ptr @llvm.threadlocal.address.p0(ptr)
  declare ptr @pony_ctx() memory(none)
  declare ptr @ponyint_gc_actor(ptr) nounwind willreturn memory(argmem: read)
  declare ptr @ponyint_gc_poll(ptr, ptr, ptr)
  declare i1 @ponyint_gc_finish(ptr)
  declare ptr @ponyint_gc_begin_mark(ptr, ptr)
  declare void @gc_finish_roots(ptr, ptr captures(none)) cold noinline
    )" FINISH_ROOTS R"(
  declare ptr @pony_alloc_small(ptr, i32)
  declare void @unknown()
  define void @noalloc() noinline )" NOALLOC R"( {
    ret void
  }
  declare i64 @pure(i64) memory(none)
  declare i32 @personality(...)
  define void @polls(ptr %ctx, i1 %c) {
    br i1 %c, label %a, label %b
  a:
    %x = call ptr @pony_alloc_small(ptr %ctx, i32 0)
    br label %b
  b:
    %m = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
    ret void
  }
  define void @may_poll(ptr %ctx, i1 %c) {
    br i1 %c, label %a, label %b
  a:
    %m = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
    ret void
  b:
    ret void
  }
)";

// A call to ponyint_gc_poll. `name` makes its result unique.
static std::string poll(const std::string& name)
{
  return "%" + name +
    " = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)\n";
}

// Code that allocates.
static const char* const allocate =
  "call ptr @pony_alloc_small(ptr %ctx, i32 0)\n";

// A heap test in a new block `name`. It reads two of the current actor's fields
// and branches to `due` when a collection is due and to `not_due` otherwise.
// The field offsets stand in for the runtime's. `before_branch` is code between
// the loads and the compare.
static std::string heap_test(const std::string& name, const std::string& due,
  const std::string& not_due, const std::string& next_offset = "192",
  const std::string& before_branch = "")
{
  return "br label %" + name + "\n" + name + ":\n" +
    "%current." + name + " = getelementptr i8, ptr %ctx, i64 104\n" +
    "%actor." + name + " = load ptr, ptr %current." + name + "\n" +
    "%used." + name + " = getelementptr i8, ptr %actor." + name +
      ", i64 184\n" +
    "%next." + name + " = getelementptr i8, ptr %actor." + name + ", i64 " +
      next_offset + "\n" +
    "%u." + name + " = load i64, ptr %used." + name + "\n" +
    "%n." + name + " = load i64, ptr %next." + name + "\n" + before_branch +
    "%grown." + name + " = icmp ugt i64 %u." + name + ", %n." + name + "\n" +
    "br i1 %grown." + name + ", label %" + due + ", label %" + not_due + "\n";
}

// `text` with each `from` replaced by `to`. Fails the test when there is none.
static std::string replaced(std::string text, const std::string& from,
  const std::string& to)
{
  EXPECT_NE(std::string::npos, text.find(from)) << from;
  for(size_t at = 0; (at = text.find(from, at)) != std::string::npos;
    at += to.size())
    text.replace(at, from.size(), to);
  return text;
}

// A synthetic inlined poll that loads the current actor in its own block,
// rather than reusing a single entry-block load. The code after it is in
// block `resume`.
static std::string inlined_poll(const std::string& name,
  const std::string& resume)
{
  return heap_test(name, name + ".mark", resume) +
    name + ".mark:\n" +
    "%marking." + name + " = call ptr @ponyint_gc_begin_mark(ptr %ctx, "
      "ptr null)\n" +
    "%idle." + name + " = icmp eq ptr %marking." + name + ", null\n" +
    "br i1 %idle." + name + ", label %" + resume + ", label %" + name +
      ".finish\n" +
    name + ".finish:\n" +
    "%done." + name + " = call i1 @ponyint_gc_finish(ptr %marking." + name +
      ")\n" +
    "br label %" + resume + "\n" +
    resume + ":\n";
}

class RemoveCoveredPollsTest : public testing::Test
{
protected:
  llvm::LLVMContext ctx;
  std::unique_ptr<llvm::Module> module;

  using AddPasses =
    std::function<void(llvm::PassBuilder&, llvm::ModulePassManager&)>;

  // Runs the pass, or what `add` adds, on `functions` and the declarations
  // above.
  void run(const std::string& functions, const AddPasses& add = nullptr)
  {
    llvm::SMDiagnostic diagnostic;
    module = llvm::parseAssemblyString(declarations + functions, diagnostic,
      ctx);
    ASSERT_NE(nullptr, module) << diagnostic.getMessage().str() << "\n"
      << diagnostic.getLineContents().str();
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

    llvm::PassBuilder passes;
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager function_analyses;
    llvm::CGSCCAnalysisManager sccs;
    llvm::ModuleAnalysisManager modules;
    passes.registerModuleAnalyses(modules);
    passes.registerCGSCCAnalyses(sccs);
    passes.registerFunctionAnalyses(function_analyses);
    passes.registerLoopAnalyses(loops);
    passes.crossRegisterProxies(loops, function_analyses, sccs, modules);
    llvm::ModulePassManager module_passes;
    if(add)
      add(passes, module_passes);
    else
      module_passes.addPass(pony::RemoveCoveredPolls());
    module_passes.run(*module, modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  }

  // Runs the pass on a function @f with the body `body`. %ctx is a scheduler
  // context, %p points to memory that isn't @f's own, and %c is unknown.
  void run_body(const std::string& body)
  {
    run("define void @f(ptr %ctx, ptr %p, i1 %c) "
      "personality ptr @personality {\nentry:\n" + body + "}\n");
  }

  // The number of calls to `callee` in `function`.
  size_t calls(const char* callee, const char* function = "f")
  {
    size_t count = 0;
    for(llvm::BasicBlock& block : *module->getFunction(function))
      for(llvm::Instruction& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr)
            count += call->getCalledFunction()->getName() == callee;
    return count;
  }

  // The number of polls of both kinds in `function`.
  size_t polls(const char* function = "f")
  {
    return calls("ponyint_gc_poll", function) +
      calls("ponyint_gc_begin_mark", function);
  }

  // Expects the second of two polls to stay or to go when `between` is what is
  // between them. Checks both kinds of poll.
  void expect_second_poll(bool stays, const std::string& between)
  {
    size_t expected = stays ? 2 : 1;
    ASSERT_NO_FATAL_FAILURE(
      run_body(poll("a") + between + poll("b") + "ret void\n"));
    EXPECT_EQ(expected, polls()) << between;
    ASSERT_NO_FATAL_FAILURE(run_body(inlined_poll("a", "a.end") + between +
      inlined_poll("b", "b.end") + "ret void\n"));
    EXPECT_EQ(expected, polls()) << between;
  }

  // Runs the pass on a poll followed by `test`, a heap test that branches to
  // "due" and "not_due". Expects the test to stay, or to always go to
  // "not_due".
  void expect_heap_test(bool stays, const std::string& test)
  {
    ASSERT_NO_FATAL_FAILURE(run_body(inlined_poll("a", "a.end") + test +
      "due:\ncall void @unknown()\nret void\n"
      "not_due:\ncall void @noalloc()\nret void\n"));
    EXPECT_EQ(stays ? 1u : 0u, calls("unknown")) << test;
    EXPECT_EQ(1u, calls("noalloc")) << test;
  }
};

} // namespace

TEST_F(RemoveCoveredPollsTest, PollRightAfterAPollGoes)
{
  expect_second_poll(false, "");
}

// The runtime's poll reads the actor's flags before it begins a collection. A
// poll that finds collections turned off covers too. Another condition there
// can mean that the poll never ran, and so can code that does something else.
TEST_F(RemoveCoveredPollsTest, PollThatReadsAFlagCovers)
{
  auto polls_left = [&](const std::string& condition)
  {
    run_body(heap_test("a", "flags", "end") + "flags:\n" + condition + R"(
      br i1 %off, label %end, label %mark
    mark:
      %marking = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr null)
      %finished = call i1 @ponyint_gc_finish(ptr %marking)
      br label %end
    end:
      )" + poll("b") + "ret void\n");
    return HasFatalFailure() ? 0 : calls("ponyint_gc_poll");
  };
  const std::string flags = "%state = load i8, ptr %actor.a\n";
  EXPECT_EQ(0u, polls_left(flags + "%off = icmp eq i8 %state, 0\n"));
  const std::string masked = flags +
    "%bits = and i8 %state, 3\n%off = icmp ne i8 %bits, 0\n";
  EXPECT_EQ(0u, polls_left(masked));
  EXPECT_EQ(1u, polls_left("call void @unknown()\n" + masked));
  EXPECT_EQ(1u, polls_left("%off = or i1 %c, false\n"));
  EXPECT_EQ(1u, polls_left(
    "%other = load i8, ptr %p\n%off = icmp eq i8 %other, 0\n"));
}

TEST_F(RemoveCoveredPollsTest, PollAfterAnAllocationStays)
{
  expect_second_poll(true, allocate);
}

TEST_F(RemoveCoveredPollsTest, FirstPollStays)
{
  ASSERT_NO_FATAL_FAILURE(run_body(poll("a") + "ret void\n"));
  EXPECT_EQ(1u, polls());
}

// The pass doesn't look at what the callers did.
TEST_F(RemoveCoveredPollsTest, FirstPollStaysWhenEveryCallerPolled)
{
  ASSERT_NO_FATAL_FAILURE(run(
    "define internal void @g(ptr %ctx) {\n" + poll("a") + "ret void\n}\n"
    "define void @f(ptr %ctx) {\n" + poll("a") +
    "call void @g(ptr %ctx)\nret void\n}\n"));
  EXPECT_EQ(1u, polls("g"));
  EXPECT_EQ(1u, polls("f"));
}

// The result of the call is null, so the code that ends a collection goes too.
TEST_F(RemoveCoveredPollsTest, EndingCallOfARemovedPollGoes)
{
  ASSERT_NO_FATAL_FAILURE(run_body(poll("a") + poll("b") + R"(
    %idle = icmp eq ptr %b, null
    br i1 %idle, label %end, label %finish
  finish:
    call void @gc_finish_roots(ptr %b, ptr %p)
    br label %end
  end:
    ret void
  )"));
  EXPECT_EQ(1u, polls());
  EXPECT_EQ(0u, calls("gc_finish_roots"));
}

TEST_F(RemoveCoveredPollsTest, PollStaysWhenOnePathAllocates)
{
  expect_second_poll(true, std::string(R"(
    br i1 %c, label %left, label %right
  left:
    )") + allocate + R"(
    br label %right
  right:
  )");
}

TEST_F(RemoveCoveredPollsTest, PollStaysWhenOnePathHasNoPoll)
{
  ASSERT_NO_FATAL_FAILURE(run_body(
    "br i1 %c, label %left, label %right\nleft:\n" + poll("a") +
    "br label %right\nright:\n" + poll("b") + "ret void\n"));
  EXPECT_EQ(2u, polls());
}

TEST_F(RemoveCoveredPollsTest, PollGoesWhenEachPathPolls)
{
  ASSERT_NO_FATAL_FAILURE(run_body(
    "br i1 %c, label %left, label %right\nleft:\n" + poll("a") +
    "br label %joined\nright:\n" + poll("b") +
    "br label %joined\njoined:\n" + poll("d") + "ret void\n"));
  EXPECT_EQ(2u, polls());
}

// The way around the loop is covered, but the way into it isn't.
TEST_F(RemoveCoveredPollsTest, PollInALoopStays)
{
  ASSERT_NO_FATAL_FAILURE(run_body(
    "br label %loop\nloop:\n" + poll("a") +
    "br i1 %c, label %loop, label %end\nend:\nret void\n"));
  EXPECT_EQ(1u, polls());
}

TEST_F(RemoveCoveredPollsTest, PollInALoopThatAllocatesStays)
{
  ASSERT_NO_FATAL_FAILURE(run_body(
    poll("a") + "br label %loop\nloop:\n" + poll("b") + allocate +
    "br i1 %c, label %loop, label %end\nend:\nret void\n"));
  EXPECT_EQ(2u, polls());
}

TEST_F(RemoveCoveredPollsTest, PollInALoopAfterAPollGoes)
{
  ASSERT_NO_FATAL_FAILURE(run_body(
    poll("a") + "br label %loop\nloop:\n" + poll("b") +
    "br i1 %c, label %loop, label %end\nend:\nret void\n"));
  EXPECT_EQ(1u, polls());
}

// The heap test in front of a loop chooses between the loop and its copy
// without a poll. After a poll, it is always the copy.
TEST_F(RemoveCoveredPollsTest, HeapTestInFrontOfALoopTakesTheCopyWithoutAPoll)
{
  std::string loops = heap_test("choose", "polling", "copy") +
    "polling:\n" + inlined_poll("b", "b.end") +
    "br i1 %c, label %polling, label %end\n"
    "copy:\ncall void @noalloc()\n"
    "br i1 %c, label %copy, label %end\n"
    "end:\nret void\n";
  ASSERT_NO_FATAL_FAILURE(run_body(inlined_poll("a", "a.end") + loops));
  EXPECT_EQ(1u, polls());
  EXPECT_EQ(1u, calls("noalloc"));
  ASSERT_NO_FATAL_FAILURE(
    run_body(inlined_poll("a", "a.end") + allocate + loops));
  EXPECT_EQ(2u, polls());
  EXPECT_EQ(1u, calls("noalloc"));
}

// A heap test in front of a loop that polls isn't a poll: when a collection is
// due, the loop's poll is the one that begins it.
TEST_F(RemoveCoveredPollsTest, HeapTestInFrontOfAPollingLoopKeepsItsPoll)
{
  // The loop starts at the block "b", which has the poll's own heap test.
  ASSERT_NO_FATAL_FAILURE(run_body(heap_test("choose", "b", "copy") +
    inlined_poll("b", "b.end") +
    "br i1 %c, label %b, label %end\n"
    "copy:\ncall void @noalloc()\n"
    "br i1 %c, label %copy, label %end\n"
    "end:\nret void\n"));
  EXPECT_EQ(1u, polls());
  EXPECT_EQ(1u, calls("noalloc"));
}

// When a heap test in front of a loop finds that no collection is due, a poll
// has nothing to do. When it finds that one is due, nothing has collected yet.
TEST_F(RemoveCoveredPollsTest, HeapTestInFrontOfALoopCoversOneWay)
{
  // A poll behind a heap test isn't the rest of that test, even when its result
  // goes straight to an ending call.
  for(const char* end : {"", "call i1 @ponyint_gc_finish(ptr %b)\n"})
  {
    SCOPED_TRACE(end);
    ASSERT_NO_FATAL_FAILURE(run_body(inlined_poll("a", "a.end") + allocate +
      heap_test("choose", "due", "not_due") +
      "due:\n" + poll("b") + end + "call void @unknown()\nret void\n"
      "not_due:\n" + poll("d") + "call void @noalloc()\nret void\n"));
    EXPECT_EQ(1u, calls("ponyint_gc_poll"));
    for(llvm::BasicBlock& block : *module->getFunction("f"))
    {
      bool polls = false;
      for(llvm::Instruction& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr)
          continue;
        llvm::StringRef callee = call->getCalledFunction()->getName();
        polls |= callee == "ponyint_gc_poll";
        if(callee == "unknown")
          EXPECT_TRUE(polls);
        if(callee == "noalloc")
          EXPECT_FALSE(polls);
      }
    }
  }
}

// LLVM can turn the compare around, and it freezes the condition when it moves
// the test in front of a loop.
TEST_F(RemoveCoveredPollsTest, EachFormOfAHeapTestGoes)
{
  const std::string test = heap_test("choose", "due", "not_due");
  const std::string swapped = heap_test("choose", "not_due", "due");
  const std::string compare = "icmp ugt i64 %u.choose, %n.choose";
  expect_heap_test(false, test);
  expect_heap_test(false,
    replaced(test, compare, "icmp ult i64 %n.choose, %u.choose"));
  expect_heap_test(false,
    replaced(swapped, compare, "icmp ule i64 %u.choose, %n.choose"));
  expect_heap_test(false,
    replaced(swapped, compare, "icmp uge i64 %n.choose, %u.choose"));
  expect_heap_test(false, replaced(test, "br i1 %grown.choose",
    "%frozen = freeze i1 %grown.choose\nbr i1 %frozen"));
}

// Outside a loop, LLVM refers to a value from the loop through a phi with one
// value.
TEST_F(RemoveCoveredPollsTest, HeapTestThroughAPhiGoes)
{
  std::string test = heap_test("choose", "due", "not_due");
  expect_heap_test(false, "br label %outside\noutside:\n"
    "%same = phi ptr [ %actor.a, %a.end ]\n" +
    replaced(test, "ptr %actor.choose, i64", "ptr %same, i64"));
}

TEST_F(RemoveCoveredPollsTest, ComparisonThatIsNotAHeapTestStays)
{
  const std::string test = heap_test("choose", "due", "not_due");
  // Not an ordering
  expect_heap_test(true, replaced(test, "icmp ugt i64 %u.choose, %n.choose",
    "icmp eq i64 %u.choose, %n.choose"));
  // Fields of two actors
  expect_heap_test(true, "%other = load ptr, ptr %p\n" +
    replaced(test, "%next.choose = getelementptr i8, ptr %actor.choose",
      "%next.choose = getelementptr i8, ptr %other"));
  // An actor that isn't the current one
  expect_heap_test(true, replaced(test, "ptr %ctx, i64 104",
    "ptr %ctx, i64 8"));
  // Volatile loads, which count as writes
  for(const char* value : {"%u.choose", "%n.choose", "%actor.choose"})
    expect_heap_test(true, replaced(test, std::string(value) + " = load",
      std::string(value) + " = load volatile"));
}

// The values that a branch tests can be older than an allocation before the
// branch. Then the branch says nothing about the heap after the allocation.
TEST_F(RemoveCoveredPollsTest, HeapTestOnOldValuesDoesNotCover)
{
  const std::string end = poll("b") + "ret void\n";
  auto polls_left = [&](const std::string& test)
  {
    run_body(inlined_poll("a", "a.end") + allocate + test +
      "marking:\n%m = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr null)\n"
      "%idle = icmp eq ptr %m, null\n"
      "br i1 %idle, label %end, label %finish\n"
      "finish:\n%done = call i1 @ponyint_gc_finish(ptr %m)\n"
      "br label %end\nend:\n" + end);
    return HasFatalFailure() ? 0 : calls("ponyint_gc_poll");
  };
  EXPECT_EQ(0u, polls_left(heap_test("t", "marking", "end")));
  EXPECT_EQ(1u, polls_left(heap_test("t", "marking", "end", "192", allocate)));
  EXPECT_EQ(1u, polls_left(heap_test("t", "marking", "end", "192",
    std::string(allocate) + "br label %later\nlater:\n")));
  // The same for the way where a collection is due but turned off.
  for(bool old : {false, true})
  {
    ASSERT_NO_FATAL_FAILURE(run_body(heap_test("t", "flags", "not_due", "192",
      old ? allocate : "") + R"(
    flags:
      %state = load i8, ptr %actor.t
      %off = icmp ne i8 %state, 0
      br i1 %off, label %turned_off, label %marking
    turned_off:
      )" + poll("b") + R"(
      ret void
    marking:
      %m = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr null)
      %done = call i1 @ponyint_gc_finish(ptr %m)
      ret void
    not_due:
      ret void
    )"));
    EXPECT_EQ(old ? 1u : 0u, calls("ponyint_gc_poll"));
  }
}

// A comparison of two other fields of the actor isn't a heap test.
TEST_F(RemoveCoveredPollsTest, ComparisonOfOtherFieldsStays)
{
  ASSERT_NO_FATAL_FAILURE(run_body(inlined_poll("a", "a.end") +
    heap_test("other", "left", "right", "200") +
    "left:\ncall void @unknown()\nret void\n"
    "right:\ncall void @noalloc()\nret void\n"));
  EXPECT_EQ(1u, calls("unknown"));
  EXPECT_EQ(1u, calls("noalloc"));
}

TEST_F(RemoveCoveredPollsTest, CallThatPollsOnEveryPathCovers)
{
  ASSERT_NO_FATAL_FAILURE(run_body(
    "call void @polls(ptr %ctx, i1 %c)\n" + poll("a") + "ret void\n"));
  EXPECT_EQ(0u, polls());
  EXPECT_EQ(1u, polls("polls"));
}

TEST_F(RemoveCoveredPollsTest, CallWithAPathWithoutAPollDoesNotCover)
{
  ASSERT_NO_FATAL_FAILURE(run_body(
    "call void @may_poll(ptr %ctx, i1 %c)\n" + poll("a") + "ret void\n"));
  EXPECT_EQ(1u, polls());
}

// @may_poll doesn't allocate, so what is covered before the call is covered
// after it.
TEST_F(RemoveCoveredPollsTest, CallThatDoesNotAllocateKeepsTheCover)
{
  expect_second_poll(false, "call void @may_poll(ptr %ctx, i1 %c)\n");
}

TEST_F(RemoveCoveredPollsTest, CallThatAllocatesAfterItsPollUncovers)
{
  ASSERT_NO_FATAL_FAILURE(run(
    "define void @g(ptr %ctx) {\n" + poll("a") + allocate + "ret void\n}\n"
    "define void @f(ptr %ctx) {\n" + poll("a") +
    "call void @g(ptr %ctx)\n" + poll("b") + "ret void\n}\n"));
  EXPECT_EQ(2u, polls());
}

// The linker can replace the body of a weak function with another one.
TEST_F(RemoveCoveredPollsTest, CallToAReplaceableFunctionUncovers)
{
  ASSERT_NO_FATAL_FAILURE(run(
    "define weak void @g(ptr %ctx) {\n" + poll("a") + "ret void\n}\n"
    "define void @f(ptr %ctx) {\n" + poll("a") +
    "call void @g(ptr %ctx)\n" + poll("b") + "ret void\n}\n"));
  EXPECT_EQ(2u, polls());
}

// The collecting copy of a recursive method, with a poll on entry and one
// before each return.
static std::string recursion(const std::string& before_return)
{
  return "define void @f(ptr %ctx, ptr %p, i1 %c) {\n" + poll("a") +
    "br i1 %c, label %base, label %recurse\n"
    "base:\n" + poll("b") + "ret void\n"
    "recurse:\n" + allocate +
    "call void @f(ptr %ctx, ptr %p, i1 true)\n" + before_return + poll("d") +
    "ret void\n}\n";
}

TEST_F(RemoveCoveredPollsTest, ExitPollsOfARecursionGo)
{
  ASSERT_NO_FATAL_FAILURE(run(recursion("")));
  EXPECT_EQ(1u, polls());
}

TEST_F(RemoveCoveredPollsTest, ExitPollOfARecursionStaysAfterAnAllocation)
{
  ASSERT_NO_FATAL_FAILURE(run(recursion(allocate)));
  EXPECT_EQ(2u, polls());
}

// Each function covers its caller only through the other one.
TEST_F(RemoveCoveredPollsTest, MutualRecursionWithoutAPollDoesNotCover)
{
  ASSERT_NO_FATAL_FAILURE(run(
    "define void @g(ptr %ctx, i1 %c) {\n"
    "br i1 %c, label %a, label %b\n"
    "a:\ncall void @h(ptr %ctx, i1 %c)\nret void\nb:\nret void\n}\n"
    "define void @h(ptr %ctx, i1 %c) {\n"
    "call void @g(ptr %ctx, i1 %c)\nret void\n}\n"
    "define void @f(ptr %ctx, i1 %c) {\n"
    "call void @h(ptr %ctx, i1 %c)\n" + poll("a") + "ret void\n}\n"));
  EXPECT_EQ(1u, polls());
}

TEST_F(RemoveCoveredPollsTest, CallsThatFailTheCallRuleUncover)
{
  expect_second_poll(true, "call void @unknown()\n");
  expect_second_poll(true, "call void %p()\n");
}

TEST_F(RemoveCoveredPollsTest, CallsThatPassTheCallRuleKeepTheCover)
{
  expect_second_poll(false, "call void @noalloc()\n");
  expect_second_poll(false, "%pure = call i64 @pure(i64 1)\n");
  expect_second_poll(false, "call void @llvm.donothing()\n");
}

// Codegen passes a root's address through an empty inline asm call.
TEST_F(RemoveCoveredPollsTest, BorrowOfARootKeepsTheCover)
{
  const std::string borrow =
    "%root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p)";
  auto polls_left = [&](const std::string& mark)
  {
    run("define void @f(ptr %ctx, ptr %p) {\n" + poll("a") + borrow + mark +
      "\n" + poll("b") + "ret void\n}\n!0 = !{}\n");
    return HasFatalFailure() ? 0 : polls();
  };
  EXPECT_EQ(1u, polls_left(", !" PONY_MD_GC_BORROW " !0"));
  EXPECT_EQ(2u, polls_left(""));
}

// A pony.noalloc function can request a collection. pony_triggergc does that
// when it writes heap.next_gc.
TEST_F(RemoveCoveredPollsTest, NoAllocFunctionThatRequestsACollectionUncovers)
{
  auto polls_left = [&](const std::string& function)
  {
    run(function + "\ndefine void @f(ptr %ctx, ptr %p) {\n" + poll("a") +
      "call void @g(ptr %p)\n" + poll("b") + "ret void\n}\n"
      "!0 = !{!1, !1, i64 0}\n!1 = !{!\"long\", !2, i64 0}\n"
      "!2 = !{!\"Simple C/C++ TBAA\"}\n");
    return HasFatalFailure() ? 0 : polls();
  };
  EXPECT_EQ(2u, polls_left("define void @g(ptr %p) " NOALLOC
    " {\nstore i64 0, ptr %p, !tbaa !0\nret void\n}"));
  EXPECT_EQ(1u, polls_left("define void @g(ptr %p) " NOALLOC
    " {\nstore i64 0, ptr %p\nret void\n}"));
  // Without a body, nothing says what the function does.
  EXPECT_EQ(2u, polls_left("declare void @g(ptr) " NOALLOC));
  EXPECT_EQ(1u, polls_left("declare void @g(ptr) memory(read) " NOALLOC));
}

TEST_F(RemoveCoveredPollsTest, FunctionProvedNeverToAllocateKeepsTheCover)
{
  auto polls_left = [&](const std::string& declaration)
  {
    run(declaration + "\ndefine void @f(ptr %ctx, ptr %p) {\n" + poll("a") +
      "call void @g(ptr %p)\n" + poll("b") + "ret void\n}\n");
    return HasFatalFailure() ? 0 : polls();
  };
  const std::string never_due = " \"" PONY_ATTR_GC_NEVER_DUE "\"";
  const std::string alloc_free = " \"" PONY_ATTR_GC_ALLOC_FREE "\"";
  EXPECT_EQ(2u, polls_left("declare void @g(ptr)"));
  EXPECT_EQ(1u, polls_left("declare void @g(ptr)" + alloc_free));
  EXPECT_EQ(2u, polls_left("declare void @g(ptr) noipa" + alloc_free));
  EXPECT_EQ(1u, polls_left("define available_externally void @g(ptr %p)" +
    alloc_free + " {\ncall void @unknown()\nret void\n}"));
  EXPECT_EQ(1u, polls_left("define void @g(ptr %p)" + never_due +
    " {\nstore i64 0, ptr %p\nret void\n}"));
}

// clang gives a plain store to a size_t a TBAA tag, and ponyc gives its stores
// none.
TEST_F(RemoveCoveredPollsTest, StoresUncoverWhenTheyCanWriteTheHeapFields)
{
  const std::string tags = "!0 = !{!1, !1, i64 0}\n!1 = !{!\"long\", !2, i64 0}"
    "\n!2 = !{!\"Simple C/C++ TBAA\"}\n";
  auto polls_left = [&](const std::string& between)
  {
    run("define void @f(ptr %ctx, ptr %p, i1 %c) {\n%own = alloca i64\n" +
      poll("a") + between + poll("b") + "ret void\n}\n" + tags);
    return HasFatalFailure() ? 0 : polls();
  };
  EXPECT_EQ(2u, polls_left("store i64 1, ptr %p, !tbaa !0\n"));
  EXPECT_EQ(1u, polls_left("store i64 1, ptr %p\n"));
  EXPECT_EQ(1u, polls_left("store i64 1, ptr %own, !tbaa !0\n"));
  EXPECT_EQ(2u, polls_left("%old = atomicrmw add ptr %p, i64 1 seq_cst\n"));
}

// The pass takes no cover past a call that ends a block, and it doesn't remove
// such a call.
TEST_F(RemoveCoveredPollsTest, CallThatEndsABlockUncovers)
{
  ASSERT_NO_FATAL_FAILURE(run_body(poll("a") + R"(
    invoke void @noalloc() to label %returned unwind label %raised
  returned:
    )" + poll("b") + R"(
    call void @noalloc()
    ret void
  raised:
    %pad = landingpad { ptr, i32 } catch ptr null
    )" + poll("d") + "ret void\n"));
  EXPECT_EQ(3u, polls());
  ASSERT_NO_FATAL_FAILURE(run_body(poll("a") + R"(
    %b = invoke ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
      to label %returned unwind label %raised
  returned:
    ret void
  raised:
    %pad = landingpad { ptr, i32 } catch ptr null
    ret void
  )"));
  EXPECT_EQ(2u, polls());
}

// In a block that can't run, two phis can refer to each other.
TEST_F(RemoveCoveredPollsTest, PhisInACircleInADeadBlock)
{
  ASSERT_NO_FATAL_FAILURE(run_body(poll("a") + poll("b") + R"(
    ret void
  one:
    %x = phi ptr [ %y, %two ]
    br label %two
  two:
    %y = phi ptr [ %x, %one ]
    %u = load i64, ptr %x
    %next = getelementptr i8, ptr %y, i64 8
    %n = load i64, ptr %next
    %grown = icmp ugt i64 %u, %n
    br i1 %grown, label %one, label %three
  three:
    ret void
  )"));
  EXPECT_EQ(1u, polls());
}

// On most targets, the context is in a thread-local variable, and each poll
// loads it again.
TEST_F(RemoveCoveredPollsTest, ContextLoadedAgainIsTheSameContext)
{
  auto loaded = [](const std::string& name)
  {
    return "%addr." + name +
      " = call ptr @llvm.threadlocal.address.p0(ptr @context)\n" +
      "%ctx." + name + " = load ptr, ptr %addr." + name + "\n";
  };
  auto with_context = [](const std::string& code, const std::string& name)
  {
    return replaced(code, "%ctx,", "%ctx." + name + ",");
  };
  // On other targets, a function returns the context.
  auto returned = [](const std::string& name)
  {
    return "%ctx." + name + " = call ptr @pony_ctx()\n";
  };
  auto check = [&](const std::string& first, const std::string& second)
  {
    ASSERT_NO_FATAL_FAILURE(run_body(
      first + with_context(inlined_poll("a", "a.end"), "a") +
      second + with_context(heap_test("choose", "due", "not_due"), "b") +
      "due:\ncall void @unknown()\nret void\n"
      "not_due:\ncall void @noalloc()\nret void\n"));
    EXPECT_EQ(1u, polls());
    EXPECT_EQ(0u, calls("unknown"));
  };
  check(loaded("a"), loaded("b"));
  check(returned("a"), returned("b"));
}

TEST_F(RemoveCoveredPollsTest, FunctionWithoutOptimisationKeepsItsPolls)
{
  ASSERT_NO_FATAL_FAILURE(run(
    "define void @f(ptr %ctx) noinline optnone {\n" + poll("a") + poll("b") +
    "ret void\n}\n"));
  EXPECT_EQ(2u, polls());
}

// The late passes of a link. OptimizeGcCalls sends the call to @collect, a
// collecting copy, to @work, which doesn't poll. So the loop must keep its own
// poll.
TEST_F(RemoveCoveredPollsTest, LatePassesKeepThePollOfALoopThatAllocates)
{
  for(bool full : {true, false})
  {
    auto late_passes = [&](llvm::PassBuilder& passes,
      llvm::ModulePassManager& module_passes)
    {
      getPonyLTOPluginInfo().RegisterPassBuilderCallbacks(passes);
      auto level = llvm::OptimizationLevel::O3;
      if(full)
        passes.invokeFullLinkTimeOptimizationLastEPCallbacks(module_passes,
          level);
      else
        passes.invokeOptimizerLastEPCallbacks(module_passes, level,
          llvm::ThinOrFullLTOPhase::ThinLTOPostLink);
    };
    ASSERT_NO_FATAL_FAILURE(run(
      "define i64 @work(i64 %n) {\nret i64 %n\n}\n"
      "define i64 @collect(i64 %n, ptr %parent) {\n"
      "%m = call ptr @ponyint_gc_poll(ptr %parent, ptr null, ptr null)\n"
      "ret i64 %n\n}\n"
      "define void @f(ptr %ctx, i1 %c) {\nentry:\nbr label %loop\nloop:\n" +
      std::string(allocate) + "%r = call i64 @collect(i64 1, ptr null)\n" +
      poll("a") + "br i1 %c, label %loop, label %end\nend:\nret void\n}\n"
      "@entries = constant [2 x ptr] [ptr @work, ptr @collect], "
      "!" PONY_MD_GC_PAIRS " !0\n!0 = !{}\n", late_passes));
    EXPECT_EQ(1u, calls("work"));
    EXPECT_EQ(1u, polls());
  }
}

TEST_F(RemoveCoveredPollsTest, GcRecordKeepsTheCover)
{
  auto check = [&](const char* attr, unsigned expected_polls)
  {
    ASSERT_NO_FATAL_FAILURE(run(
      "define void @f(ptr %ctx, ptr %p) {\n" + poll("a") +
      "  %rec = call ptr asm \"\", \"=r,0\"(ptr %p)" + std::string(attr) +
      "\n" + poll("b") +
      "  call void @unknown()\n"
      "  ret void\n}\n"));
    EXPECT_EQ(expected_polls, polls());
  };
  check(" \"" PONY_ATTR_GC_RECORD "\"", 1u);
  check("", 2u);
}

TEST_F(RemoveCoveredPollsTest, RemovingCoveredPollCleansUpDeadFrameRecord)
{
  ASSERT_NO_FATAL_FAILURE(run(
    "%F = type { ptr, ptr, ptr }\n"
    "define private void @trace_live(ptr %ctx, ptr %f) { ret void }\n"
    "define private void @trace1(ptr %ctx, ptr %f) { ret void }\n"
    "define private void @trace2(ptr %ctx, ptr %f) { ret void }\n"
    "define private void @trace3(ptr %ctx, ptr %f) { ret void }\n"
    "define private void @trace_outer(ptr %ctx, ptr %f) { ret void }\n"
    "define private void @trace_inner(ptr %ctx, ptr %f) { ret void }\n"
    "define private void @trace_phi(ptr %ctx, ptr %f) { ret void }\n"
    "define void @f(ptr %ctx, ptr %root, i1 %c) {\n"
    "entry:\n"
    "  %live = alloca %F, align 8\n"
    "  %tl = getelementptr %F, ptr %live, i32 0, i32 1\n"
    "  %rl = getelementptr %F, ptr %live, i32 0, i32 2\n"
    "  store ptr null, ptr %live\n"
    "  store ptr @trace_live, ptr %tl\n"
    "  store ptr %root, ptr %rl\n"
    "  %f1 = alloca %F, align 8\n"
    "  %t1 = getelementptr %F, ptr %f1, i32 0, i32 1\n"
    "  %r1 = getelementptr %F, ptr %f1, i32 0, i32 2\n"
    "  store ptr null, ptr %f1\n"
    "  store ptr @trace1, ptr %t1\n"
    "  store ptr %root, ptr %r1\n"
    "  %f2 = alloca %F, align 8\n"
    "  %t2 = getelementptr %F, ptr %f2, i32 0, i32 1\n"
    "  %r2 = getelementptr %F, ptr %f2, i32 0, i32 2\n"
    "  store ptr null, ptr %f2\n"
    "  store ptr @trace2, ptr %t2\n"
    "  store ptr %root, ptr %r2\n"
    "  %f3 = alloca %F, align 8\n"
    "  %t3 = getelementptr %F, ptr %f3, i32 0, i32 1\n"
    "  store ptr @trace3, ptr %t3\n"
    "  %outer = alloca %F, align 8\n"
    "  %to = getelementptr %F, ptr %outer, i32 0, i32 1\n"
    "  store ptr null, ptr %outer\n"
    "  store ptr @trace_outer, ptr %to\n"
    "  %inner = alloca %F, align 8\n"
    "  %fphi = alloca %F, align 8\n"
    "  %tphi = getelementptr %F, ptr %fphi, i32 0, i32 1\n"
    "  store ptr null, ptr %fphi\n"
    "  store ptr @trace_phi, ptr %tphi\n"
    "  %first = call ptr @ponyint_gc_poll(ptr %ctx, ptr %live, ptr null)\n"
    "  %rec1 = call ptr asm \"\", \"=r,0\"(ptr %f1) \""
      PONY_ATTR_GC_RECORD "\"\n"
    "  %p1 = call ptr @ponyint_gc_poll(ptr %ctx, ptr %rec1, ptr null)\n"
    "  %sel3 = select i1 %c, ptr %f3, ptr %f3\n"
    "  store ptr null, ptr %sel3\n"
    "  %p3 = call ptr @ponyint_gc_poll(ptr %ctx, ptr %sel3, ptr null)\n" +
    heap_test("second", "second.mark", "second.end") +
    "second.mark:\n"
    "  %rec2 = call ptr asm \"\", \"=r,0\"(ptr %f2) \""
      PONY_ATTR_GC_RECORD "\"\n"
    "  %m2 = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr %rec2)\n"
    "  %ti = getelementptr %F, ptr %inner, i32 0, i32 1\n"
    "  store ptr %outer, ptr %inner\n"
    "  store ptr @trace_inner, ptr %ti\n"
    "  %m3 = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr %inner)\n"
    "  %idle2 = icmp eq ptr %m2, null\n"
    "  br i1 %idle2, label %second.end, label %second.finish\n"
    "second.finish:\n"
    "  %done2 = call i1 @ponyint_gc_finish(ptr %m2)\n"
    "  %done3 = call i1 @ponyint_gc_finish(ptr %m3)\n"
    "  br label %second.end\n"
    "second.end:\n"
    "  %phi_dead = phi ptr [ null, %second ], [ %fphi, %second.mark ], "
      "[ null, %second.finish ]\n"
    "  ret void\n"
    "}\n"));
  EXPECT_EQ(1u, polls());
  EXPECT_NE(nullptr, module->getFunction("trace_live"));
  EXPECT_EQ(nullptr, module->getFunction("trace1"));
  EXPECT_EQ(nullptr, module->getFunction("trace2"));
  EXPECT_EQ(nullptr, module->getFunction("trace3"));
  EXPECT_EQ(nullptr, module->getFunction("trace_outer"));
  EXPECT_EQ(nullptr, module->getFunction("trace_inner"));
  EXPECT_EQ(nullptr, module->getFunction("trace_phi"));
  auto* f = module->getFunction("f");
  ASSERT_NE(nullptr, f);
  unsigned allocas = 0;
  unsigned stores = 0;
  for(auto& bb : *f)
  {
    for(auto& inst : bb)
    {
      allocas += llvm::isa<llvm::AllocaInst>(&inst);
      stores += llvm::isa<llvm::StoreInst>(&inst);
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        EXPECT_FALSE(call->isInlineAsm());
    }
  }
  EXPECT_EQ(1u, allocas);
  EXPECT_EQ(3u, stores);
}

TEST_F(RemoveCoveredPollsTest, FoldingBranchIntoPollingLoopPhiCleansUpFrame)
{
  ASSERT_NO_FATAL_FAILURE(run(
    "%F = type { ptr, ptr }\n"
    "define private void @trace_live(ptr %ctx, ptr %f) { ret void }\n"
    "define private void @trace_loop(ptr %ctx, ptr %f) { ret void }\n"
    "define void @f(ptr %ctx, i1 %c) {\n"
    "entry:\n"
    "  %live = alloca %F, align 8\n"
    "  %tl = getelementptr %F, ptr %live, i32 0, i32 1\n"
    "  store ptr null, ptr %live\n"
    "  store ptr @trace_live, ptr %tl\n"
    "  %loop_outer = alloca %F, align 8\n"
    "  %to = getelementptr %F, ptr %loop_outer, i32 0, i32 1\n"
    "  store ptr null, ptr %loop_outer\n"
    "  store ptr @trace_loop, ptr %to\n"
    "  %first = call ptr @ponyint_gc_poll(ptr %ctx, ptr %live, ptr null)\n" +
    heap_test("choose", "polling", "done") +
    "polling:\n"
    "  %lf = phi ptr [ %loop_outer, %choose ], [ %lf, %polling ]\n"
    "  %m = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr %lf)\n"
    "  %fin = call i1 @ponyint_gc_finish(ptr %m)\n"
    "  br i1 %c, label %polling, label %done\n"
    "done:\n"
    "  ret void\n"
    "}\n"));
  EXPECT_EQ(1u, polls());
  EXPECT_NE(nullptr, module->getFunction("trace_live"));
  EXPECT_EQ(nullptr, module->getFunction("trace_loop"));
  unsigned allocas = 0;
  for(auto& bb : *module->getFunction("f"))
  {
    for(auto& inst : bb)
      allocas += llvm::isa<llvm::AllocaInst>(&inst);
  }
  EXPECT_EQ(1u, allocas);
}

TEST_F(RemoveCoveredPollsTest, RemovesCoveredPollSharingEntryActorLoad)
{
  ASSERT_NO_FATAL_FAILURE(run(R"(
    define void @f(ptr %ctx) {
    entry:
      %current = getelementptr i8, ptr %ctx, i64 104
      %actor = load ptr, ptr %current
      br label %first
    first:
      %u1.p = getelementptr i8, ptr %actor, i64 184
      %n1.p = getelementptr i8, ptr %actor, i64 192
      %u1 = load i64, ptr %u1.p
      %n1 = load i64, ptr %n1.p
      %g1 = icmp ugt i64 %u1, %n1
      br i1 %g1, label %first.mark, label %second
    first.mark:
      %m1 = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr null)
      %i1 = icmp eq ptr %m1, null
      br i1 %i1, label %second, label %first.finish
    first.finish:
      %d1 = call i1 @ponyint_gc_finish(ptr %m1)
      br label %second
    second:
      %u2.p = getelementptr i8, ptr %actor, i64 184
      %n2.p = getelementptr i8, ptr %actor, i64 192
      %u2 = load i64, ptr %u2.p
      %n2 = load i64, ptr %n2.p
      %g2 = icmp ugt i64 %u2, %n2
      br i1 %g2, label %second.mark, label %done
    second.mark:
      %m2 = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr null)
      %i2 = icmp eq ptr %m2, null
      br i1 %i2, label %done, label %second.finish
    second.finish:
      %d2 = call i1 @ponyint_gc_finish(ptr %m2)
      br label %done
    done:
      ret void
    }
  )"));
  EXPECT_EQ(1u, polls());
}

TEST_F(RemoveCoveredPollsTest, RemovesDeadGcActorWhenCoveredPollRemoved)
{
  ASSERT_NO_FATAL_FAILURE(run(R"(
    define void @f(ptr %ctx) {
      %a1 = call ptr @ponyint_gc_actor(ptr %ctx)
      %p1 = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr %a1)
      %a2 = call ptr @ponyint_gc_actor(ptr %ctx)
      %p2 = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr %a2)
      ret void
    }
  )"));
  EXPECT_EQ(1u, polls());
  EXPECT_EQ(1u, calls("ponyint_gc_actor"));
}
