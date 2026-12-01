#include <gtest/gtest.h>
#include <platform.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include <codegen/genopt.h>
#include <gc_calls.h>
#include <heap_to_stack.h>

#include "util.h"

#include "llvm_config_begin.h"

#include <llvm/IR/Module.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/CFG.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/Support/SourceMgr.h>

#include "llvm_config_end.h"

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))


class CodegenOptimisationTest : public PassTest
{
protected:
  void check_loop_polls()
  {
    const char* src =
      "actor Main\n"
      "  new create(env: Env) => run(42)\n"
      "  be run(n: U64) =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      sink(Array[U64])\n"
      "      i = i + 1\n"
      "    end\n"
      "  fun sink(a: Array[U64]) => None";
    TEST_COMPILE(src);
    for(auto& fn : *llvm::unwrap(compile->module))
      if(fn.getName().contains("Main_tag_run"))
        for(auto& block : fn)
          if(block.getName().starts_with("while_body"))
            for(auto& inst : block)
              if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
                if(call->getCalledFunction() != nullptr &&
                  call->getCalledFunction()->getName() == "ponyint_gc_poll")
                  return;
    FAIL() << "expected a collection point in Main.run's allocating loop";
  }

  void optimise()
  {
    auto module = llvm::unwrap(compile->module);

    for(auto& function : *module)
    {
      if(!function.isDeclaration())
        function.setLinkage(llvm::GlobalValue::ExternalLinkage);
    }

    ASSERT_TRUE(pony_specific_opt(compile));
  }

  void optimise_with_heap_to_stack()
  {
    optimise();
    run_heap_to_stack();
  }

  // Run HeapToStack via its own CGSCC pipeline. In a real build HeapToStack
  // runs during LTO; this exercises it on the single in-memory module the
  // test fixture produces.
  void run_heap_to_stack()
  {
    run_heap_to_stack_on(*llvm::unwrap(compile->module));
  }

  static void run_heap_to_stack_on(llvm::Module& module)
  {
    llvm::PassBuilder PB;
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

    llvm::CGSCCPassManager CGPM;
    CGPM.addPass(pony::HeapToStack());

    llvm::ModulePassManager MPM;
    MPM.addPass(
      llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(CGPM)));
    MPM.run(module, MAM);
  }

  // Defined functions whose names contain part and end in suffix. Collecting
  // copies end in ".gc"; collecting dispatchers end in ".gc.dispatch".
  std::vector<llvm::Function*> functions_named(const char* part,
    const char* suffix)
  {
    std::vector<llvm::Function*> found;
    for(auto& fn : *llvm::unwrap(compile->module))
    {
      if(!fn.isDeclaration() && fn.getName().contains(part) &&
        fn.getName().ends_with(suffix))
        found.push_back(&fn);
    }
    return found;
  }

  bool has_copy(const char* method)
  {
    return !functions_named(method, ".gc").empty();
  }

  static bool is_poll(llvm::Instruction& inst)
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    return (call != nullptr) && (call->getCalledFunction() != nullptr) &&
      (call->getCalledFunction()->getName() == "ponyint_gc_poll");
  }

  static bool polls_scheduler_ctx(llvm::Instruction& poll)
  {
    auto* scheduler = llvm::dyn_cast<llvm::CallBase>(
      llvm::cast<llvm::CallBase>(poll).getArgOperand(0));
    return (scheduler != nullptr) &&
      (scheduler->getCalledFunction() != nullptr) &&
      (scheduler->getCalledFunction()->getName() == "pony_ctx");
  }

  unsigned frame_metadata_kind()
  {
    return llvm::unwrap(compile->module)->getContext()
      .getMDKindID("pony.gc.frame");
  }

  static bool calls_poll(llvm::BasicBlock& block)
  {
    for(auto& inst : block)
      if(is_poll(inst))
        return true;
    return false;
  }

  size_t polls_in(const char* part, const char* suffix)
  {
    size_t count = 0;
    for(auto* fn : functions_named(part, suffix))
      for(auto& block : *fn)
        for(auto& inst : block)
          if(is_poll(inst))
            count++;
    return count;
  }

  // True if the method has a collecting copy and every copy polls in its
  // entry block.
  bool polls_at_entry(const char* method)
  {
    auto copies = functions_named(method, ".gc");
    if(copies.empty())
      return false;
    for(auto* fn : copies)
      if(!calls_poll(fn->getEntryBlock()))
        return false;
    return true;
  }

  // True if the method has a collecting copy and, in every copy, every block
  // that returns has a predecessor block that polls.
  bool polls_before_returns(const char* method)
  {
    auto copies = functions_named(method, ".gc");
    if(copies.empty())
      return false;
    for(auto* fn : copies)
      for(auto& block : *fn)
        if(llvm::isa<llvm::ReturnInst>(block.getTerminator()))
        {
          bool polled = false;
          for(auto* pred : llvm::predecessors(&block))
            polled |= calls_poll(*pred);
          if(!polled)
            return false;
        }
    return true;
  }

  // True if the method has exactly one collecting copy, it calls itself, and
  // neither the rest of that call's block nor the blocks it branches to poll.
  bool no_poll_after_self_call(const char* method)
  {
    auto copies = functions_named(method, ".gc");
    if(copies.size() != 1)
      return false;
    llvm::Function* fn = copies[0];
    bool found = false;
    for(auto& block : *fn)
    {
      bool after_call = false;
      for(auto& inst : block)
      {
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() == fn)
            after_call = found = true;
        if(after_call && is_poll(inst))
          return false;
      }
      if(after_call)
        for(auto* succ : llvm::successors(&block))
          for(auto& inst : *succ)
            if(is_poll(inst))
              return false;
    }
    return found;
  }

  // Calls to a root-tracing helper, in the method's only collecting copy, that
  // pass a value loaded from a returned-value slot.
  size_t rooted_result_polls(const char* method)
  {
    auto copies = functions_named(method, ".gc");
    if(copies.size() != 1)
      return 0;
    size_t rooted = 0;
    for(auto& block : *copies[0])
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().starts_with("gc_finish_roots"))
            for(auto& arg : call->args())
              if(auto* load = llvm::dyn_cast<llvm::LoadInst>(arg.get()))
                if(load->getPointerOperand()->getName().starts_with(
                  "gc_result"))
                  rooted++;
    return rooted;
  }

  // Count direct calls to the named function across the whole module.
  size_t count_calls_to(const char* name)
  {
    auto module = llvm::unwrap(compile->module);

    size_t count = 0;
    for(auto& function : *module)
    {
      for(auto& block : function)
      {
        for(auto& inst : block)
        {
          auto call = llvm::dyn_cast<llvm::CallBase>(&inst);
          if(call == nullptr)
            continue;

          auto callee = call->getCalledFunction();
          if((callee != nullptr) && (callee->getName() == name))
            count++;
        }
      }
    }

    return count;
  }

  // Calls to pony_alloc_small in function.
  static size_t count_alloc_calls(llvm::Function& function)
  {
    size_t count = 0;
    for(auto& block : function)
      for(auto& inst : block)
        if(auto call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if((call->getCalledFunction() != nullptr) &&
            (call->getCalledFunction()->getName() == "pony_alloc_small"))
            count++;

    return count;
  }

  // Calls to pony_alloc_small whose result gets the descriptor named desc.
  size_t count_heap_allocs_of(const char* desc)
  {
    auto module = llvm::unwrap(compile->module);

    size_t count = 0;
    for(auto& function : *module)
    {
      for(auto& block : function)
      {
        for(auto& inst : block)
        {
          auto call = llvm::dyn_cast<llvm::CallBase>(&inst);
          if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
            (call->getCalledFunction()->getName() != "pony_alloc_small"))
            continue;

          for(auto user : call->users())
          {
            auto store = llvm::dyn_cast<llvm::StoreInst>(user);
            if((store != nullptr) &&
              (store->getPointerOperand() == call) &&
              (store->getValueOperand()->getName() == desc))
            {
              count++;
              break;
            }
          }
        }
      }
    }

    return count;
  }
};


TEST_F(CodegenOptimisationTest, MergeSendCrossMessaging)
{
  // Cross-messaging sends to two different actors interleaved. Exercises the
  // MergeMessageSend path that must not produce invalid LLVM IR; the module
  // verifier run inside optimise() would reject it.
  const char* src =
    "actor A\n"
    "  be m(a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    test(A, A)\n"

    "  be test(a1: A, a2: A) =>\n"
    "    a1.m(a2)\n"
    "    a2.m(a1)";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());
}


TEST_F(CodegenOptimisationTest, MergeSendProducesChains)
{
  // Guard against MergeMessageSend silently going inert (#5589): consecutive
  // sends to the same actor must be chained, which the pass emits as calls to
  // pony_chain. pony_chain is produced nowhere else, so a non-zero count proves
  // the pass ran and merged.
  const char* src =
    "actor Sink\n"
    "  be take(x: U64) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = Sink\n"
    "    s.take(1)\n"
    "    s.take(2)\n"
    "    s.take(3)\n"
    "    s.take(4)";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  ASSERT_GT(count_calls_to("pony_chain"), (size_t)0);
}


TEST_F(CodegenOptimisationTest, MergeSendTracedProducesSendNext)
{
  // Consecutive sends carrying GC-traced arguments exercise the trace-merge
  // path: later sends' pony_gc_send trace rounds are folded into the first by
  // rewriting them to pony_send_next. pony_send_next is produced nowhere else,
  // so a non-zero count proves the traced merge ran.
  const char* src =
    "actor Sink\n"
    "  be take(s: String) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = Sink\n"
    "    s.take(\"aa\")\n"
    "    s.take(\"bbb\")\n"
    "    s.take(\"cccc\")";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  ASSERT_GT(count_calls_to("pony_send_next"), (size_t)0);
}


TEST_F(CodegenOptimisationTest, HeapToStackStoreToAlloca)
{
  // An object stored into a field of a stack-promoted parent should also
  // be promotable.
  const char* src =
    "class Inner\n"
    "  let x: U64\n"
    "  new create(x': U64) => x = x'\n"

    "class Outer\n"
    "  let inner: Inner\n"
    "  new create() =>\n"
    "    inner = Inner(42)\n"

    "  fun get_x(): U64 => inner.x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = Outer\n"
    "    let x = o.get_x()";

  opt.release = true;

  TEST_COMPILE(src);

  size_t before = count_calls_to("pony_alloc_small");
  DO(optimise_with_heap_to_stack());
  size_t after = count_calls_to("pony_alloc_small");

  ASSERT_LT(after, before);
}


TEST_F(CodegenOptimisationTest, HeapToStackStoreToEscapingNotPromoted)
{
  // An object stored into an actor field escapes — it must stay on the
  // heap, so the optimization should not reduce pony_alloc_small calls.
  const char* src =
    "class Inner\n"
    "  let x: U64\n"
    "  new create(x': U64) => x = x'\n"

    "class Outer\n"
    "  let inner: Inner\n"
    "  new create() =>\n"
    "    inner = Inner(42)\n"

    "  fun get_x(): U64 => inner.x\n"

    "actor Main\n"
    "  var _o: (Outer | None)\n"
    "  new create(env: Env) =>\n"
    "    _o = Outer\n"
    "    let x = match _o\n"
    "    | let o: Outer => o.get_x()\n"
    "    else 0\n"
    "    end";

  opt.release = true;

  TEST_COMPILE(src);

  size_t before = count_calls_to("pony_alloc_small");
  DO(optimise_with_heap_to_stack());
  size_t after = count_calls_to("pony_alloc_small");

  ASSERT_GE(after, before);
}


TEST_F(CodegenOptimisationTest, HeapToStackMatchedUnionBox)
{
  // A U64 returned in a union is boxed. On a 64-bit target, when the program
  // has a type that fits in a tagged pointer (Bool here), a match on the
  // union compares the box pointer with null before it reads the value. The
  // box doesn't escape, so it should be promoted.
  const char* src =
    "primitive Src\n"
    "  fun v(n: U64, none: Bool): (U64 | None) =>\n"
    "    if none then None else n end\n"

    "actor Main\n"
    "  new create(env: Env) => run(1, false)\n"
    "  be run(n: U64, none: Bool) =>\n"
    "    let x = match Src.v(n, none)\n"
    "    | let y: U64 => y\n"
    "    else 0\n"
    "    end";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  size_t before = count_heap_allocs_of("U64_Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("U64_Desc");

  ASSERT_LT(after, before);
}


TEST_F(CodegenOptimisationTest,
  HeapToStackComparedWithPreviousIterationNotPromoted)
{
  // Each iteration compares its new object with the previous iteration's,
  // which arrives through a phi. On the stack both would share one slot and
  // compare equal, so the object must stay on the heap. canBeReused rejects
  // the phi, so the object stays on the heap even if the comparison is
  // accepted.
  const char* src =
    "class Foo\n"

    "actor Main\n"
    "  new create(env: Env) => run(10)\n"
    "  be run(n: U64) =>\n"
    "    var prev: (Foo | None) = None\n"
    "    var same: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      let f: Foo ref = Foo\n"
    "      if f is prev then same = same + 1 end\n"
    "      prev = f\n"
    "      i = i + 1\n"
    "    end\n"
    "    done(same)\n"
    "  be done(same: U64) => None";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  size_t before = count_heap_allocs_of("Foo_Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo_Desc");

  ASSERT_GT(before, (size_t)0);
  ASSERT_EQ(after, before);
}


TEST_F(CodegenOptimisationTest,
  HeapToStackComparedWithStoredPreviousIterationNotPromoted)
{
  // Each iteration compares its new Foo with the one the previous iteration
  // stored in a Holder. The Holder can move to the stack. On the stack, every
  // Foo would share one slot and compare equal to the stored one, so Foo
  // must stay on the heap.
  const char* src =
    "class Foo\n"
    "class Holder\n"
    "  var prev: (Foo | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) => run(10)\n"
    "  be run(n: U64) =>\n"
    "    let h: Holder ref = Holder\n"
    "    var same: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      let f: Foo ref = Foo\n"
    "      if f is h.prev then same = same + 1 end\n"
    "      h.prev = f\n"
    "      i = i + 1\n"
    "    end\n"
    "    done(same)\n"
    "  be done(same: U64) => None";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  size_t before = count_heap_allocs_of("Foo_Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo_Desc");

  ASSERT_GT(before, (size_t)0);
  ASSERT_EQ(after, before);
}


TEST_F(CodegenOptimisationTest,
  HeapToStackMatchedAfterSlotLoadNotPromoted)
{
  // Each iteration matches on the Foo the previous iteration stored in a
  // Holder, then reads it. The Holder can move to the stack. On the stack,
  // every Foo would use the same stack memory and the read would see the new
  // one, so Foo must stay on the heap.
  const char* src =
    "class Foo\n"
    "  var x: U64 = 0\n"
    "class Holder\n"
    "  var prev: (Foo | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) => run(10)\n"
    "  be run(n: U64) =>\n"
    "    let h: Holder ref = Holder\n"
    "    var sum: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      let f: Foo ref = Foo\n"
    "      f.x = i\n"
    "      match h.prev\n"
    "      | let p: Foo => sum = sum + p.x\n"
    "      end\n"
    "      h.prev = f\n"
    "      i = i + 1\n"
    "    end\n"
    "    done(sum)\n"
    "  be done(sum: U64) => None";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  size_t before = count_heap_allocs_of("Foo_Desc");
  size_t holders_before = count_heap_allocs_of("Holder_Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo_Desc");

  ASSERT_LT(count_heap_allocs_of("Holder_Desc"), holders_before);
  ASSERT_GT(before, (size_t)0);
  ASSERT_EQ(after, before);
}


TEST_F(CodegenOptimisationTest, HeapToStackReadAfterSlotLoadNotPromoted)
{
  // Each iteration allocates its Foo, reads the Foo that the previous
  // iteration stored in a Holder, then stores its own. The Holder can move to
  // the stack. On the stack, every Foo would use the same stack memory and
  // the read would see the new one, so Foo must stay on the heap.
  const char* src =
    "class Foo\n"
    "  var x: U64 = 0\n"
    "class Holder\n"
    "  var prev: Foo\n"
    "  new create(f: Foo) => prev = f\n"

    "actor Main\n"
    "  new create(env: Env) => run(10, Foo)\n"
    "  be run(n: U64, first: Foo iso) =>\n"
    "    let h: Holder ref = Holder(consume first)\n"
    "    var sum: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      let f: Foo ref = Foo\n"
    "      f.x = i\n"
    "      sum = sum + h.prev.x\n"
    "      h.prev = f\n"
    "      i = i + 1\n"
    "    end\n"
    "    done(sum)\n"
    "  be done(sum: U64) => None";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  size_t before = count_heap_allocs_of("Foo_Desc");
  size_t holders_before = count_heap_allocs_of("Holder_Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo_Desc");

  ASSERT_LT(count_heap_allocs_of("Holder_Desc"), holders_before);
  ASSERT_GT(before, (size_t)0);
  ASSERT_EQ(after, before);
}


TEST_F(CodegenOptimisationTest,
  HeapToStackReadBeforeConditionalStoreNotPromoted)
{
  // Each iteration first reads the Foo in a Holder, then stores its own Foo
  // there on some iterations only. The Holder can move to the stack. On the
  // stack, every Foo would use the same stack memory, so after an iteration
  // that skips the store the next read would see that iteration's Foo instead
  // of the stored one. Foo must stay on the heap.
  const char* src =
    "class Foo\n"
    "  var x: U64 = 0\n"
    "class Holder\n"
    "  var prev: Foo\n"
    "  new create(f: Foo) => prev = f\n"

    "actor Main\n"
    "  new create(env: Env) => run(10, Foo)\n"
    "  be run(n: U64, first: Foo iso) =>\n"
    "    let h: Holder ref = Holder(consume first)\n"
    "    var sum: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      sum = sum + h.prev.x\n"
    "      let f: Foo ref = Foo\n"
    "      f.x = i\n"
    "      if (i % 2) == 0 then h.prev = f end\n"
    "      i = i + 1\n"
    "    end\n"
    "    done(sum)\n"
    "  be done(sum: U64) => None";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  size_t before = count_heap_allocs_of("Foo_Desc");
  size_t holders_before = count_heap_allocs_of("Holder_Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo_Desc");

  ASSERT_LT(count_heap_allocs_of("Holder_Desc"), holders_before);
  ASSERT_GT(before, (size_t)0);
  ASSERT_EQ(after, before);
}


TEST_F(CodegenOptimisationTest, HeapToStackReadBeforeStoreInLoop)
{
  // Each iteration reads the Foo in a Holder, then allocates its own Foo and
  // always stores it. The read sees the previous iteration's Foo before the
  // allocation reuses its stack memory, so Foo can move to the stack.
  const char* src =
    "class Foo\n"
    "  var x: U64 = 0\n"
    "class Holder\n"
    "  var prev: Foo\n"
    "  new create(f: Foo) => prev = f\n"

    "actor Main\n"
    "  new create(env: Env) => run(10, Foo)\n"
    "  be run(n: U64, first: Foo iso) =>\n"
    "    let h: Holder ref = Holder(consume first)\n"
    "    var sum: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      sum = sum + h.prev.x\n"
    "      let f: Foo ref = Foo\n"
    "      f.x = i\n"
    "      h.prev = f\n"
    "      i = i + 1\n"
    "    end\n"
    "    done(sum)\n"
    "  be done(sum: U64) => None";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  size_t before = count_heap_allocs_of("Foo_Desc");
  size_t holders_before = count_heap_allocs_of("Holder_Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo_Desc");

  ASSERT_LT(count_heap_allocs_of("Holder_Desc"), holders_before);
  ASSERT_LT(after, before);
}


TEST_F(CodegenOptimisationTest, HeapToStackSlotLoadWithoutLoop)
{
  // The function has no loop. The load of the slot comes between the
  // allocation and the store, so it can only return the address the slot
  // held before the allocation. The allocation moves to the stack.
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @use(i64)\n"
    "define void @f(ptr %init) {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  store ptr %init, ptr %slot\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  store ptr %p, ptr %slot\n"
    "  ret void\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  ASSERT_EQ((size_t)0, count_alloc_calls(*module->getFunction("f")));
}


TEST_F(CodegenOptimisationTest, HeapToStackSlotLoadsInLoops)
{
  // In @compared, each iteration reads the slot before it allocates, compares
  // the new allocation with null, and always stores it. The read sees the
  // previous iteration's address before the store overwrites the slot, and the
  // comparison has the same result on the stack, so the allocation moves to
  // the stack. In @self_loop, the loop is one block: after the back edge, the
  // load can return the address the previous iteration stored, so the
  // allocation stays on the heap.
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @use(i64)\n"
    "declare void @flag(i1)\n"
    "define void @compared(ptr %init) {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  store ptr %init, ptr %slot\n"
    "  %c = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %n = icmp eq ptr %p, null\n"
    "  call void @flag(i1 %n)\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %loop\n"
    "}\n"
    "define void @self_loop(ptr %init, i1 %go) {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  store ptr %init, ptr %slot\n"
    "  %c = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  store ptr %p, ptr %slot\n"
    "  br i1 %go, label %loop, label %exit\n"
    "exit:\n"
    "  ret void\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  ASSERT_EQ((size_t)0, count_alloc_calls(*module->getFunction("compared")));
  ASSERT_EQ((size_t)1, count_alloc_calls(*module->getFunction("self_loop")));
}


TEST_F(CodegenOptimisationTest, HeapToStackFieldResetEachIteration)
{
  // Each iteration resets the Holder's field to another Foo before it
  // allocates its own Foo, stores the new Foo on some iterations only, then
  // reads the field. The Holder can move to the stack. The read sees either the
  // reset value or this iteration's Foo, so the new Foo can move to the stack.
  const char* src =
    "class Foo\n"
    "  var x: U64 = 0\n"
    "class Holder\n"
    "  var cur: Foo\n"
    "  new create(f: Foo) => cur = f\n"

    "actor Main\n"
    "  new create(env: Env) => run(10, Foo)\n"
    "  be run(n: U64, d: Foo iso) =>\n"
    "    let dflt: Foo ref = consume d\n"
    "    let h: Holder ref = Holder(dflt)\n"
    "    var sum: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      h.cur = dflt\n"
    "      let c: Foo ref = Foo\n"
    "      c.x = i\n"
    "      if (i % 2) == 0 then h.cur = c end\n"
    "      sum = sum + h.cur.x\n"
    "      i = i + 1\n"
    "    end\n"
    "    done(sum)\n"
    "  be done(sum: U64) => None";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  size_t before = count_heap_allocs_of("Foo_Desc");
  size_t holders_before = count_heap_allocs_of("Holder_Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo_Desc");

  ASSERT_LT(count_heap_allocs_of("Holder_Desc"), holders_before);
  ASSERT_LT(after, before);
}


TEST_F(CodegenOptimisationTest, HeapToStackSlotOverwrittenEachIteration)
{
  // Each iteration stores another value in the slot, stores the new
  // allocation on some iterations only, then reads the slot. In @overwritten
  // the other value goes in before the allocation, and in @overwritten_after
  // just after it. Either way the read can't see an earlier iteration's
  // allocation, so the allocation moves to the stack. In @not_overwritten,
  // which has no such store, in @partly_overwritten, where the store writes
  // only 4 of the pointer's 8 bytes, and in @other_field_overwritten, where it
  // writes another field, the slot can still hold all or part of an earlier
  // iteration's address. In @overwritten_with_earlier, the other value is the
  // previous iteration's allocation, read from a second slot. In those four,
  // the allocation stays on the heap.
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @use(i64)\n"
    "define void @overwritten(ptr %init, i1 %c) {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  store ptr %init, ptr %slot\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  br i1 %c, label %put, label %read\n"
    "put:\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %read\n"
    "read:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  br label %loop\n"
    "}\n"
    "define void @overwritten_after(ptr %init, i1 %c) {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store ptr %init, ptr %slot\n"
    "  br i1 %c, label %put, label %read\n"
    "put:\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %read\n"
    "read:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  br label %loop\n"
    "}\n"
    "define void @partly_overwritten(ptr %init, i1 %c) {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  store ptr %init, ptr %slot\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  store i32 0, ptr %slot\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  br i1 %c, label %put, label %read\n"
    "put:\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %read\n"
    "read:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  br label %loop\n"
    "}\n"
    "define void @other_field_overwritten(ptr %init, i1 %c) {\n"
    "entry:\n"
    "  %slot = alloca { ptr, ptr }\n"
    "  store ptr %init, ptr %slot\n"
    "  %f1 = getelementptr { ptr, ptr }, ptr %slot, i32 0, i32 1\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  store ptr %init, ptr %f1\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  br i1 %c, label %put, label %read\n"
    "put:\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %read\n"
    "read:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  br label %loop\n"
    "}\n"
    "define void @overwritten_with_earlier(ptr %init, i1 %c) {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  %keep = alloca ptr\n"
    "  store ptr %init, ptr %keep\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  %prev = load ptr, ptr %keep\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store ptr %p, ptr %keep\n"
    "  store ptr %prev, ptr %slot\n"
    "  br i1 %c, label %put, label %read\n"
    "put:\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %read\n"
    "read:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  br label %loop\n"
    "}\n"
    "define void @not_overwritten(ptr %init, i1 %c) {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  store ptr %init, ptr %slot\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  br i1 %c, label %put, label %read\n"
    "put:\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %read\n"
    "read:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  br label %loop\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  ASSERT_EQ((size_t)0, count_alloc_calls(*module->getFunction("overwritten")));
  ASSERT_EQ((size_t)0,
    count_alloc_calls(*module->getFunction("overwritten_after")));
  ASSERT_EQ((size_t)1,
    count_alloc_calls(*module->getFunction("not_overwritten")));
  ASSERT_EQ((size_t)1,
    count_alloc_calls(*module->getFunction("partly_overwritten")));
  ASSERT_EQ((size_t)1,
    count_alloc_calls(*module->getFunction("other_field_overwritten")));
  ASSERT_EQ((size_t)1,
    count_alloc_calls(*module->getFunction("overwritten_with_earlier")));
}


TEST_F(CodegenOptimisationTest, HeapToStackInvokeAllocation)
{
  // An invoke allocates in a loop, and the loop stores the new address in a
  // slot. In @load_after, the load of the slot after the invoke can return
  // the address the previous iteration stored, so the allocation stays on the
  // heap. In @load_before, every load comes before the invoke and sees the
  // previous iteration's address before the store overwrites the slot, so
  // the allocation moves to the stack.
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare i32 @personality(...)\n"
    "declare void @use(i64)\n"
    "define void @load_after() personality ptr @personality {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  %c = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  %p = invoke ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "    to label %cont unwind label %lp\n"
    "cont:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %loop\n"
    "lp:\n"
    "  %e = landingpad { ptr, i32 } cleanup\n"
    "  resume { ptr, i32 } %e\n"
    "}\n"
    "define void @load_before() personality ptr @personality {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  %c = call ptr @pony_ctx()\n"
    "  br label %loop\n"
    "loop:\n"
    "  %old = load ptr, ptr %slot\n"
    "  %x = load i64, ptr %old\n"
    "  call void @use(i64 %x)\n"
    "  %p = invoke ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "    to label %cont unwind label %lp\n"
    "cont:\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %loop\n"
    "lp:\n"
    "  %e = landingpad { ptr, i32 } cleanup\n"
    "  resume { ptr, i32 } %e\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  ASSERT_EQ((size_t)1, count_alloc_calls(*module->getFunction("load_after")));
  ASSERT_EQ((size_t)0, count_alloc_calls(*module->getFunction("load_before")));
}


TEST_F(CodegenOptimisationTest, HeapToStackComparisons)
{
  // Each function compares a new allocation in one way. The result of an
  // equality comparison with null or a global doesn't depend on where the
  // object lives, so those allocations move to the stack. A signed
  // comparison with null tests the top bit, which is the same for stack and
  // heap addresses only with 64-bit pointers. An ordered comparison with a
  // global, or a comparison with another pointer, keeps the allocation on the
  // heap.
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "@g = global i8 0\n"
    "define i1 @eq_null() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %r = icmp eq ptr %p, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @eq_global() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %r = icmp eq ptr %p, @g\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @slt_null() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %r = icmp slt ptr %p, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @ult_global() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %r = icmp ult ptr %p, @g\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @global_eq() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %r = icmp eq ptr @g, %p\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @null_sgt() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %r = icmp sgt ptr null, %p\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @eq_other(ptr %q) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %r = icmp eq ptr %p, %q\n"
    "  ret i1 %r\n"
    "}\n";

  auto promoted = [&](const char* layout) {
    llvm::LLVMContext context;
    llvm::SMDiagnostic err;
    std::string src = std::string("target datalayout = \"") + layout +
      "\"\n" + ir;
    auto module = llvm::parseAssemblyString(src, err, context);
    EXPECT_NE(nullptr, module.get()) << err.getMessage().str();

    std::set<std::string> names;
    if(module == nullptr)
      return names;

    run_heap_to_stack_on(*module);

    for(auto& function : *module)
    {
      if(!function.isDeclaration() && (count_alloc_calls(function) == 0))
        names.insert(function.getName().str());
    }

    return names;
  };

  std::set<std::string> on_64 =
    {"eq_null", "eq_global", "slt_null", "global_eq", "null_sgt"};
  ASSERT_EQ(on_64, promoted("e-p:64:64"));

  std::set<std::string> on_32 = {"eq_null", "eq_global", "global_eq"};
  ASSERT_EQ(on_32, promoted("e-p:32:32"));
}


TEST_F(CodegenOptimisationTest, NativeCallbackAndStructReferenceStore)
{
  const char* src =
    "type Callback is @{(U32)}\n"
    "class Payload\n"
    "struct Slot\n"
    "  var payload: Payload = Payload\n"
    "  fun ref replace(p: Payload) => payload = p\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Slot.replace(Payload)\n"
    "    invoke(@{(i: U32) => None })\n"
    "  be invoke(cb: Callback) => cb(42)\n";

  TEST_COMPILE(src);
  bool guarded_store = false;
  bool guarded_callback = false;
  auto module = llvm::unwrap(compile->module);
  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        auto guard = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(guard == nullptr || guard->getCalledFunction() == nullptr ||
          guard->getCalledFunction()->getName() != "ponyint_gc_native_alias")
          continue;
        auto next = inst.getNextNode();
        if(function.getName().contains("Slot_ref_replace") &&
          llvm::isa_and_nonnull<llvm::StoreInst>(next))
          guarded_store = true;
        auto callback = llvm::dyn_cast_or_null<llvm::CallBase>(next);
        if(function.getName().contains("Main_tag_invoke") &&
          callback != nullptr && callback->isIndirectCall())
          guarded_callback = true;
      }
    }
  }
  EXPECT_TRUE(guarded_store);
  EXPECT_TRUE(guarded_callback);
}

TEST_F(CodegenOptimisationTest, NullAndUnknownPointerStores)
{
  const char* src =
    "type Bytes is Pointer[U8]\n"
    "type MaybeSlot is NullablePointer[Slot]\n"
    "struct Slot\n"
    "  var p: Bytes = Bytes\n"
    "  var n: MaybeSlot = MaybeSlot.none()\n"
    "  fun ref replace(value: Pointer[U8]) => p = value\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Slot.replace(opaque(Pointer[U8]))\n"
    "  fun opaque(p: Pointer[U8]): Pointer[U8] => p\n";
  TEST_COMPILE(src);
  bool saw_constructor = false;
  bool guarded_store = false;
  bool guarded_result = false;
  for(auto& fn : *llvm::unwrap(compile->module))
  {
    bool constructor = fn.getName().contains("Slot_iso_create");
    saw_constructor |= constructor;
    for(auto& block : fn)
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr ||
          call->getCalledFunction()->getName() != "ponyint_gc_native_alias")
          continue;
        EXPECT_FALSE(constructor);
        if(fn.getName().contains("Slot_ref_replace") &&
          llvm::isa_and_nonnull<llvm::StoreInst>(inst.getNextNode()))
          guarded_store = true;
        auto* prev = llvm::dyn_cast_or_null<llvm::CallBase>(inst.getPrevNode());
        if(prev != nullptr && prev->getCalledFunction() != nullptr &&
          prev->getCalledFunction()->getName().contains("Main_ref_opaque"))
          guarded_result = true;
      }
  }
  EXPECT_TRUE(saw_constructor);
  EXPECT_TRUE(guarded_store);
  EXPECT_TRUE(guarded_result);
}

TEST_F(CodegenOptimisationTest, BorrowedScalarStackAddress)
{
  const char* src =
    "use @memcmp[I32](a: Pointer[U32], b: Pointer[U32], n: USize)\n"
    "use @escape[None](a: Pointer[U32])\n"
    "actor Main\n"
    "  var field: U32 = 0\n"
    "  new create(env: Env) => run()\n"
    "  be run() =>\n"
    "    var local: U32 = 0\n"
    "    @memcmp(addressof local, addressof local, 4)\n"
    "    @memcmp(addressof field, addressof local, 4)\n"
    "    @escape(addressof local)\n";
  TEST_COMPILE(src);
  unsigned guards = 0;
  std::vector<unsigned> comparisons;
  std::vector<unsigned> escapes;
  for(auto& fn : *llvm::unwrap(compile->module))
  {
    if(!fn.getName().contains("Main_tag_run"))
      continue;
    for(auto& block : fn)
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr)
          continue;
        auto name = call->getCalledFunction()->getName();
        if(name == "ponyint_gc_native_alias")
          guards++;
        if(name == "memcmp")
        {
          comparisons.push_back(guards);
          guards = 0;
        }
        if(name == "escape")
          escapes.push_back(guards);
      }
  }
  EXPECT_EQ((std::vector<unsigned>{0, 1}), comparisons);
  ASSERT_EQ(1u, escapes.size());
  EXPECT_GT(escapes[0], 0u);
}

TEST_F(CodegenOptimisationTest, LocalCollectionReadsAndWritesBeyondItsArguments)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");
  auto* module = llvm::unwrap(compile->module);
  for(const char* name : {"ponyint_gc_poll", "ponyint_gc_finish"})
  {
    auto* function = module->getFunction(name);
    ASSERT_NE(nullptr, function) << name;
    auto effects = function->getMemoryEffects();
    for(auto location :
      {llvm::IRMemLocation::ArgMem, llvm::IRMemLocation::Other})
      EXPECT_EQ(llvm::ModRefInfo::ModRef, effects.getModRef(location)) << name;
  }
}

TEST_F(CodegenOptimisationTest, AllocatingLoopEmitsPolls)
{
  check_loop_polls();
}

TEST_F(CodegenOptimisationTest, MutationBuildEmitsLoopPolls)
{
  opt.mutate = true;
  check_loop_polls();
}


TEST_F(CodegenOptimisationTest, IdenticalInstantiationsShareOneBody)
{
  // Every reified Holder.get (each type argument, each receiver capability)
  // loads a pointer field, so they all compile to the same instructions.
  // After optimisation, one of them keeps the body and the others only call
  // it.
  const char* src =
    "class Foo\n"
    "class Bar\n"

    "class Holder[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun \\noinline\\ get(): A => _a\n"

    "actor Main\n"
    "  var foo: Foo val = Foo\n"
    "  var bar: Bar val = Bar\n"
    "  new create(env: Env) =>\n"
    "    foo = Holder[Foo val](Foo).get()\n"
    "    bar = Holder[Bar val](Bar).get()";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  std::vector<llvm::Function*> getters;
  for(auto& fn : *llvm::unwrap(compile->module))
    if(!fn.isDeclaration() && fn.getName().starts_with("Holder_") &&
      fn.getName().contains("_get_"))
      getters.push_back(&fn);
  ASSERT_LE(2u, getters.size());

  auto is_getter = [&](llvm::Function* f)
  {
    return std::find(getters.begin(), getters.end(), f) != getters.end();
  };

  size_t forwarding = 0;
  for(auto* fn : getters)
  {
    bool calls_getter = false;
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          calls_getter |= is_getter(call->getCalledFunction());
    if(calls_getter)
      forwarding++;
  }
  EXPECT_EQ(getters.size() - 1, forwarding);
}


TEST_F(CodegenOptimisationTest, IdenticalInstantiationsKeptSeparateInDebug)
{
  // Debug builds keep every reified Holder.get as its own function.
  const char* src =
    "class Foo\n"
    "class Bar\n"

    "class Holder[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun \\noinline\\ get(): A => _a\n"

    "actor Main\n"
    "  var foo: Foo val = Foo\n"
    "  var bar: Bar val = Bar\n"
    "  new create(env: Env) =>\n"
    "    foo = Holder[Foo val](Foo).get()\n"
    "    bar = Holder[Bar val](Bar).get()";

  opt.release = false;

  TEST_COMPILE(src);
  DO(optimise());

  std::vector<llvm::Function*> getters;
  for(auto& fn : *llvm::unwrap(compile->module))
    if(!fn.isDeclaration() && fn.getName().starts_with("Holder_") &&
      fn.getName().contains("_get_"))
      getters.push_back(&fn);
  ASSERT_LE(2u, getters.size());

  for(auto* fn : getters)
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          EXPECT_EQ(getters.end(), std::find(getters.begin(), getters.end(),
            call->getCalledFunction()));
}


TEST_F(CodegenOptimisationTest, LoopFreeCalleeHasNoCollectingCopy)
{
  // `n + 1` and `> 2` compile inline. U64.add's body `this + y` is a call to
  // add, so if reach recorded inline calls, add would look recursive and
  // loopfree would get a copy.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run()\n"
    "  be run() =>\n"
    "    loopfree(1)\n"
    "    loopfree(2)\n"
    "    loopfree(3)\n"
    "  fun loopfree(n: U64): Array[U64] =>\n"
    "    if (n + 1) > 2 then Array[U64] else Array[U64] end";
  TEST_COMPILE(src);
  EXPECT_FALSE(has_copy("Main_ref_loopfree_"));
}

TEST_F(CodegenOptimisationTest, StraightLineBehaviorDoesNotPoll)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run()\n"
    "  be run() =>\n"
    "    Array[U64]\n"
    "    Array[U64]\n"
    "    Array[U64]";
  TEST_COMPILE(src);
  EXPECT_EQ(0u, polls_in("Main_tag_run", ""));
}

TEST_F(CodegenOptimisationTest, LoopFreeCalleeInsideLoopHasNoCollectingCopy)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      loopfree()\n"
    "      i = i + 1\n"
    "    end\n"
    "  fun loopfree(): Array[U64] => Array[U64]";
  TEST_COMPILE(src);
  EXPECT_FALSE(has_copy("Main_ref_loopfree_"));
  EXPECT_EQ(1u, polls_in("Main_tag_run", ""));
}

TEST_F(CodegenOptimisationTest, LoopingCalleeHasCollectingCopy)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => filler(n)\n"
    "  fun filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_filler_"));
  EXPECT_EQ(1u, polls_in("Main_ref_filler_", ".gc"));
  EXPECT_FALSE(polls_at_entry("Main_ref_filler_"));
}

TEST_F(CodegenOptimisationTest, CalleeReachingLoopHasCollectingCopy)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => outer(n)\n"
    "  fun outer(n: U64) =>\n"
    "    Array[U64]\n"
    "    filler(n)\n"
    "  fun filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_outer_"));
  EXPECT_TRUE(has_copy("Main_ref_filler_"));
  EXPECT_EQ(0u, polls_in("Main_ref_outer_", ".gc"));
}

TEST_F(CodegenOptimisationTest, SelfRecursiveCalleePollsOnEntry)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => descend(n)\n"
    "  fun descend(n: U64) =>\n"
    "    if n > 0 then\n"
    "      Array[U64]\n"
    "      descend(n - 1)\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_at_entry("Main_ref_descend_"));
}

TEST_F(CodegenOptimisationTest, MutuallyRecursiveCalleesPollOnEntry)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => even(n)\n"
    "  fun even(n: U64) =>\n"
    "    if n > 0 then\n"
    "      Array[U64]\n"
    "      odd(n - 1)\n"
    "    end\n"
    "  fun odd(n: U64) =>\n"
    "    if n > 0 then\n"
    "      Array[U64]\n"
    "      even(n - 1)\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_at_entry("Main_ref_even_"));
  EXPECT_TRUE(polls_at_entry("Main_ref_odd_"));
}

TEST_F(CodegenOptimisationTest, CyclesSharingAMethodPollOnEntry)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => hub(n)\n"
    "  fun hub(n: U64) =>\n"
    "    if n > 0 then\n"
    "      Array[U64]\n"
    "      left(n - 1)\n"
    "      right(n - 1)\n"
    "    end\n"
    "  fun left(n: U64) =>\n"
    "    Array[U64]\n"
    "    hub(n)\n"
    "  fun right(n: U64) =>\n"
    "    Array[U64]\n"
    "    hub(n)";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_at_entry("Main_ref_hub_"));
  EXPECT_TRUE(polls_at_entry("Main_ref_left_"));
  EXPECT_TRUE(polls_at_entry("Main_ref_right_"));
}

TEST_F(CodegenOptimisationTest, CycleThatSkipsALoopPollsOnEntry)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => branch(n, true)\n"
    "  fun branch(n: U64, recurse: Bool) =>\n"
    "    if recurse then\n"
    "      back(n)\n"
    "    else\n"
    "      var i: U64 = 0\n"
    "      while i < n do\n"
    "        Array[U64]\n"
    "        i = i + 1\n"
    "      end\n"
    "    end\n"
    "  fun back(n: U64) =>\n"
    "    Array[U64]\n"
    "    if n > 0 then branch(n - 1, n > 1) end";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_at_entry("Main_ref_branch_"));
  EXPECT_TRUE(polls_at_entry("Main_ref_back_"));
}

TEST_F(CodegenOptimisationTest, ChainedCallDoesNotMakeCallerCollect)
{
  // A `.>` call never runs a collecting copy, so it doesn't give chainer one.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let c: Counter ref = Counter\n"
    "    chainer(c, n)\n"
    "  fun chainer(c: Counter ref, n: U64) =>\n"
    "    Array[U64]\n"
    "    c.>filler(n)\n"
    "class Counter\n"
    "  fun filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_FALSE(has_copy("Main_ref_chainer_"));
}

TEST_F(CodegenOptimisationTest, BoxMethodThroughRefReceiverHasCollectingCopy)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let s: Scanner ref = Scanner\n"
    "    through(s, n)\n"
    "  fun through(s: Scanner ref, n: U64) =>\n"
    "    Array[U64]\n"
    "    s.scan(n)\n"
    "class Scanner\n"
    "  fun box scan(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_through_"));
  EXPECT_TRUE(has_copy("Scanner_ref_scan"));
}

TEST_F(CodegenOptimisationTest, TypeParameterReceiverHasCollectingCopy)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Holder[Scanner](Scanner).visit(n)\n"
    "class Holder[A: Scanner ref]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun ref visit(n: U64) =>\n"
    "    Array[U64]\n"
    "    _a.scan(n)\n"
    "class Scanner\n"
    "  fun ref scan(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("_ref_visit_"));
  EXPECT_TRUE(has_copy("Scanner_ref_scan_"));
}

TEST_F(CodegenOptimisationTest, TraitDefaultWithLoopHasCollectingDispatch)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let s: Spinner ref = if n > 1 then First else Second end\n"
    "    through(s, n)\n"
    "  fun through(s: Spinner ref, n: U64) =>\n"
    "    Array[U64]\n"
    "    s.spin(n)\n"
    "trait Spinner\n"
    "  fun ref spin(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "class First is Spinner\n"
    "class Second is Spinner";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_through_"));
  EXPECT_FALSE(functions_named("_ref_spin_", ".gc.dispatch").empty());
  EXPECT_TRUE(has_copy("First_ref_spin"));
  EXPECT_TRUE(has_copy("Second_ref_spin"));
}

TEST_F(CodegenOptimisationTest, InterfaceCallReachingLoopHasCollectingDispatch)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let s: Stepper ref = if n > 1 then Looper else Plain end\n"
    "    s.step(n)\n"
    "interface Stepper\n"
    "  fun ref step(n: U64)\n"
    "class Looper\n"
    "  fun ref step(n: U64) =>\n"
    "    Array[U64]\n"
    "    filler(n)\n"
    "  fun ref filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "class Plain\n"
    "  fun ref step(n: U64) =>\n"
    "    Array[U64]";
  TEST_COMPILE(src);
  EXPECT_FALSE(functions_named("_ref_step_", ".gc.dispatch").empty());
  EXPECT_TRUE(has_copy("Looper_ref_step"));
  EXPECT_TRUE(has_copy("Looper_ref_filler"));
  EXPECT_FALSE(has_copy("Plain_ref_step"));
}

TEST_F(CodegenOptimisationTest, InterfaceWithoutLoopsHasNoCollectingDispatch)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let s: Stepper ref = if n > 1 then Plain else Other end\n"
    "    s.step(n)\n"
    "interface Stepper\n"
    "  fun ref step(n: U64)\n"
    "class Plain\n"
    "  fun ref step(n: U64) =>\n"
    "    Array[U64]\n"
    "class Other\n"
    "  fun ref step(n: U64) =>\n"
    "    Array[U64]";
  TEST_COMPILE(src);
  EXPECT_TRUE(functions_named("_ref_step_", ".gc.dispatch").empty());
  EXPECT_FALSE(has_copy("_ref_step_"));
}

TEST_F(CodegenOptimisationTest, RepeatLoopHasCollectingCopy)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => through(n)\n"
    "  fun through(n: U64) =>\n"
    "    Array[U64]\n"
    "    spinner(n)\n"
    "  fun spinner(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    repeat\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    until i >= n end";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_through_"));
  EXPECT_TRUE(has_copy("Main_ref_spinner_"));
}

TEST_F(CodegenOptimisationTest, RecursionThroughInterfacePollsOnEntry)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun ref walk(n: U64) =>\n"
    "    Array[U64]\n"
    "    if n > 0 then\n"
    "      let v: Visitor ref = if n > 2 then Left else Right end\n"
    "      v.visit(this, n - 1)\n"
    "    end\n"
    "interface Visitor\n"
    "  fun ref visit(main: Main ref, n: U64)\n"
    "class Left\n"
    "  fun ref visit(main: Main ref, n: U64) =>\n"
    "    Array[U64]\n"
    "    main.walk(n)\n"
    "class Right\n"
    "  fun ref visit(main: Main ref, n: U64) =>\n"
    "    Array[U64]\n"
    "    main.walk(n)";
  TEST_COMPILE(src);
  EXPECT_FALSE(functions_named("_ref_visit_", ".gc.dispatch").empty());
  EXPECT_TRUE(polls_at_entry("Main_ref_walk_"));
  EXPECT_TRUE(polls_at_entry("Left_ref_visit"));
  EXPECT_TRUE(polls_at_entry("Right_ref_visit"));
}

TEST_F(CodegenOptimisationTest, SiblingsCallingOneLoopHaveCollectingCopies)
{
  // filler is reached through two callers, left and right.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => top(n)\n"
    "  fun top(n: U64) =>\n"
    "    Array[U64]\n"
    "    left(n)\n"
    "    right(n)\n"
    "  fun left(n: U64) =>\n"
    "    Array[U64]\n"
    "    filler(n)\n"
    "  fun right(n: U64) =>\n"
    "    Array[U64]\n"
    "    filler(n)\n"
    "  fun filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_left_"));
  EXPECT_TRUE(has_copy("Main_ref_right_"));
}

TEST_F(CodegenOptimisationTest, CallToEarlierResolvedLoopHasCollectingCopy)
{
  // The behavior calls filler directly before it calls outer, which also
  // calls filler.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    filler(n)\n"
    "    outer(n)\n"
    "  fun outer(n: U64) =>\n"
    "    Array[U64]\n"
    "    filler(n)\n"
    "  fun filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_outer_"));
}

TEST_F(CodegenOptimisationTest, RecursionStartingWithLoopLocalPollsOnEntry)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => descend(n)\n"
    "  fun descend(n: U64) =>\n"
    "    while (let limit = n; limit > 100) do\n"
    "      Array[U64]\n"
    "    end\n"
    "    Array[U64]\n"
    "    if n > 0 then descend(n - 1) end";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_at_entry("Main_ref_descend_"));
}

TEST_F(CodegenOptimisationTest, EntryPollThatCannotTraceRootsRoutesNoCalls)
{
  // a is consumed in descend's first statement, so a poll in descend can't
  // trace a as a root.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => descend(recover iso Array[U64] end, n)\n"
    "  fun descend(a: Array[U64] iso, n: U64) =>\n"
    "    let b: Array[U64] iso = consume a\n"
    "    Array[U64]\n"
    "    if n > 0 then descend(consume b, n - 1) end";
  TEST_COMPILE(src);
  auto copies = functions_named("Main_ref_descend_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_FALSE(polls_at_entry("Main_ref_descend_"));
  bool calls_ordinary = false;
  for(auto& block : *copies[0])
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() != nullptr)
        {
          auto name = call->getCalledFunction()->getName();
          EXPECT_FALSE(name.ends_with(".gc"));
          if(name.starts_with("Main_ref_descend_"))
            calls_ordinary = true;
        }
  EXPECT_TRUE(calls_ordinary);
}

TEST_F(CodegenOptimisationTest, UnionReceiverReachingLoopHasCollectingCopy)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let s: (Looper ref | Plain ref) =\n"
    "      if n > 1 then Looper else Plain end\n"
    "    through(s, n)\n"
    "  fun through(s: (Looper ref | Plain ref), n: U64) =>\n"
    "    Array[U64]\n"
    "    s.step(n)\n"
    "class Looper\n"
    "  fun ref step(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "class Plain\n"
    "  fun ref step(n: U64) =>\n"
    "    Array[U64]";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_through_"));
  EXPECT_FALSE(functions_named("_ref_step_", ".gc.dispatch").empty());
  EXPECT_TRUE(has_copy("Looper_ref_step_"));
  EXPECT_FALSE(has_copy("Plain_ref_step_"));
}

TEST_F(CodegenOptimisationTest, UserOperatorReachingLoopHasCollectingCopy)
{
  // `a + b` on a class is a call to its add method, not inline instructions.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => through(Vec(n), Vec(n))\n"
    "  fun through(a: Vec ref, b: Vec ref) =>\n"
    "    Array[U64]\n"
    "    a + b\n"
    "class Vec\n"
    "  let n: U64\n"
    "  new create(n': U64) => n = n'\n"
    "  fun ref add(other: Vec ref): Vec ref =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    this";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_through_"));
  EXPECT_TRUE(has_copy("Vec_ref_add_"));
}

TEST_F(CodegenOptimisationTest, CallsWithoutLoopsHaveNoCollectingCopies)
{
  // The behavior calls leaf directly before it calls top; top calls mid, and
  // mid calls leaf.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    leaf(n)\n"
    "    top(n)\n"
    "  fun top(n: U64) =>\n"
    "    Array[U64]\n"
    "    mid(n)\n"
    "  fun mid(n: U64) =>\n"
    "    Array[U64]\n"
    "    leaf(n)\n"
    "  fun leaf(n: U64) =>\n"
    "    Array[U64]";
  TEST_COMPILE(src);
  EXPECT_FALSE(has_copy("Main_ref_top_"));
  EXPECT_FALSE(has_copy("Main_ref_mid_"));
  EXPECT_FALSE(has_copy("Main_ref_leaf_"));
}

TEST_F(CodegenOptimisationTest, RecursionPollsBeforeEachReturn)
{
  // The Array made after the recursive call returns is garbage at every
  // level; a poll before each return can collect it while the recursion
  // unwinds.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => climb(n)\n"
    "  fun climb(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    let below = climb(n - 1)\n"
    "    Array[U64]\n"
    "    below + 1";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_at_entry("Main_ref_climb_"));
  EXPECT_TRUE(polls_before_returns("Main_ref_climb_"));
  EXPECT_EQ(3u, polls_in("Main_ref_climb_", ".gc"));
}

TEST_F(CodegenOptimisationTest, NonRecursiveCopyDoesNotPollBeforeReturn)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => outer(n)\n"
    "  fun outer(n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    filler(n)\n"
    "    n\n"
    "  fun filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Main_ref_outer_"));
  EXPECT_EQ(0u, polls_in("Main_ref_outer_", ".gc"));
}

TEST_F(CodegenOptimisationTest, MutualRecursionPollsBeforeEachReturn)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => even(n)\n"
    "  fun even(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    let below = odd(n - 1)\n"
    "    Array[U64]\n"
    "    below + 1\n"
    "  fun odd(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    let below = even(n - 1)\n"
    "    Array[U64]\n"
    "    below + 1";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_before_returns("Main_ref_even_"));
  EXPECT_TRUE(polls_before_returns("Main_ref_odd_"));
}

TEST_F(CodegenOptimisationTest, RecursionThroughInterfacePollsBeforeEachReturn)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun ref walk(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    let v: Visitor ref = if n > 2 then Left else Right end\n"
    "    let below = v.visit(this, n - 1)\n"
    "    Array[U64]\n"
    "    below + 1\n"
    "interface Visitor\n"
    "  fun ref visit(main: Main ref, n: U64): U64\n"
    "class Left\n"
    "  fun ref visit(main: Main ref, n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    main.walk(n)\n"
    "class Right\n"
    "  fun ref visit(main: Main ref, n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    main.walk(n)";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_before_returns("Main_ref_walk_"));
  // visit returns the result of its call to walk's copy directly, so it only
  // polls on entry.
  EXPECT_EQ(1u, polls_in("Left_ref_visit_", ".gc"));
  EXPECT_EQ(1u, polls_in("Right_ref_visit_", ".gc"));
}

TEST_F(CodegenOptimisationTest, RecursionInsideMatchPollsBeforeReturn)
{
  // The recursive call and the garbage after it are both inside one match,
  // the method's last expression.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => down(n)\n"
    "  fun down(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    match down(n - 1)\n"
    "    | let x: U64 =>\n"
    "      Array[U64]\n"
    "      x + 1\n"
    "    end";
  TEST_COMPILE(src);
  // Entry, `return 0`, and the end of the match's only case.
  EXPECT_EQ(3u, polls_in("Main_ref_down_", ".gc"));
}

TEST_F(CodegenOptimisationTest, RecursionThroughWrapperPollsBeforeReturn)
{
  // wrap makes garbage after each recursive call returns, and has no
  // collecting copy of its own.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => down(n)\n"
    "  fun down(n: U64): U64 =>\n"
    "    if n == 0 then 0 else wrap(down(n - 1)) end\n"
    "  fun wrap(x: U64): U64 =>\n"
    "    Array[U64]\n"
    "    x + 1";
  TEST_COMPILE(src);
  EXPECT_FALSE(has_copy("Main_ref_wrap_"));
  // Entry, and the end of each branch of the returned `if`.
  EXPECT_EQ(3u, polls_in("Main_ref_down_", ".gc"));
}

TEST_F(CodegenOptimisationTest, ExitPollRootsReturnedObject)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => build(n)\n"
    "  fun build(n: U64): Array[U64] =>\n"
    "    if n == 0 then return Array[U64] end\n"
    "    let below = build(n - 1)\n"
    "    Array[U64]\n"
    "    below";
  TEST_COMPILE(src);
  auto copies = functions_named("Main_ref_build_", ".gc");
  ASSERT_EQ(1u, copies.size());
  // Every exit poll stores the returned Array to a slot and hands the value
  // loaded from that slot to the root-tracing helper.
  size_t rooted = rooted_result_polls("Main_ref_build_");
  EXPECT_EQ(2u, rooted);
}

TEST_F(CodegenOptimisationTest, ExitPollSkipsUntraceableResult)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => raw(n)\n"
    "  fun raw(n: U64): Pointer[U8] =>\n"
    "    if n == 0 then return Pointer[U8] end\n"
    "    let below = raw(n - 1)\n"
    "    Array[U8]\n"
    "    below";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("Main_ref_raw_"));
  EXPECT_TRUE(polls_at_entry("Main_ref_raw_"));
  EXPECT_EQ(1u, polls_in("Main_ref_raw_", ".gc"));
}

TEST_F(CodegenOptimisationTest, TailCallToOwnCopyHasNoExitPoll)
{
  // The callee polls before it returns, and nothing runs after the call, so a
  // poll after it would only stop LLVM from turning the call into a jump.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun walk(n: U64): U64 =>\n"
    "    if n == 0 then return 7 end\n"
    "    Array[U64]\n"
    "    walk(n - 1)";
  TEST_COMPILE(src);
  auto copies = functions_named("Main_ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  bool found = false;
  for(auto& block : *copies[0])
  {
    bool after_call = false;
    for(auto& inst : block)
    {
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() == copies[0])
          after_call = found = true;
      if(after_call)
        EXPECT_FALSE(is_poll(inst));
    }
    if(after_call)
      EXPECT_TRUE(llvm::isa<llvm::ReturnInst>(block.getTerminator()));
  }
  EXPECT_TRUE(found);
}

TEST_F(CodegenOptimisationTest, PartialRecursionPollsBeforeEachReturn)
{
  // The entry, the two value returns and the error return each poll.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => try climb(n)? end\n"
    "  fun climb(n: U64): U64 ? =>\n"
    "    if n == 0 then return 0 end\n"
    "    if n == 99 then error end\n"
    "    let below = climb(n - 1)?\n"
    "    Array[U64]\n"
    "    below + 1";
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_at_entry("Main_ref_climb_"));
  EXPECT_EQ(4u, polls_in("Main_ref_climb_", ".gc"));
}

TEST_F(CodegenOptimisationTest, ErrorExitFromRecursionPolls)
{
  // Each level makes garbage in the else clause and raises the error again,
  // so the error return is the only exit on the way back up.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => try climb(n)? end\n"
    "  fun climb(n: U64): U64 ? =>\n"
    "    if n == 0 then error end\n"
    "    try climb(n - 1)? else\n"
    "      Array[U64]\n"
    "      error\n"
    "    end";
  TEST_COMPILE(src);
  auto copies = functions_named("Main_ref_climb_", ".gc");
  ASSERT_EQ(1u, copies.size());
  for(auto& block : *copies[0])
  {
    auto* ret = llvm::dyn_cast<llvm::ReturnInst>(block.getTerminator());
    if(ret == nullptr)
      continue;
    bool polled = calls_poll(block);
    for(auto* pred : llvm::predecessors(&block))
      polled |= calls_poll(*pred);
    EXPECT_TRUE(polled);
  }
}

TEST_F(CodegenOptimisationTest, IfTailCallToOwnCopyHasNoPollAfterIt)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun walk(n: U64): U64 =>\n"
    "    if n == 0 then\n"
    "      7\n"
    "    else\n"
    "      Array[U64]\n"
    "      walk(n - 1)\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(no_poll_after_self_call("Main_ref_walk_"));
  // Entry, and the end of the branch that doesn't recurse.
  EXPECT_EQ(2u, polls_in("Main_ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, MatchTailCallToOwnCopyHasNoPollAfterIt)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun walk(n: U64): U64 =>\n"
    "    match n\n"
    "    | 0 => 7\n"
    "    else\n"
    "      Array[U64]\n"
    "      walk(n - 1)\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_TRUE(no_poll_after_self_call("Main_ref_walk_"));
  EXPECT_EQ(2u, polls_in("Main_ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, TailCallToNonRecursiveCopyKeepsExitPoll)
{
  // filler's copy only polls inside its loop, so climb still polls before it
  // returns filler's result.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => climb(n)\n"
    "  fun climb(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    let below = climb(n - 1)\n"
    "    Array[U64]\n"
    "    filler(below)\n"
    "  fun filler(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("Main_ref_filler_"));
  // Entry, `return 0`, and before returning filler's result.
  EXPECT_EQ(3u, polls_in("Main_ref_climb_", ".gc"));
}

TEST_F(CodegenOptimisationTest, ReturnedIfDoesNotPollBranches)
{
  // An `if` under `return` doesn't poll in its branches, because a then
  // clause like this one can run after it and use held. The `return` polls
  // once, after the then clause.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => climb(n)\n"
    "  fun climb(n: U64): U64 =>\n"
    "    let held = Holder\n"
    "    try\n"
    "      if n == 99 then error end\n"
    "      return if n == 0 then 0 else climb(n - 1) + 1 end\n"
    "    then\n"
    "      held.touch()\n"
    "    end\n"
    "    0\n"
    "class Holder\n"
    "  fun touch(): U64 => 1";
  TEST_COMPILE(src);
  // Entry, the `return`, and the end of the body.
  EXPECT_EQ(3u, polls_in("Main_ref_climb_", ".gc"));
  // No poll comes between the computed `if` and the then clause's call.
  auto copies = functions_named("Main_ref_climb_", ".gc");
  ASSERT_EQ(1u, copies.size());
  for(auto& block : *copies[0])
  {
    bool polled = false;
    for(auto& inst : block)
    {
      if(is_poll(inst) && !block.getName().starts_with("entry"))
        polled = true;
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() != nullptr &&
          call->getCalledFunction()->getName().contains("_touch_"))
          EXPECT_FALSE(polled);
    }
  }
}

TEST_F(CodegenOptimisationTest, BoundIfAndMatchDoNotPollBranches)
{
  // Only returned constructs poll per branch; these values are bound to
  // locals while other locals are still live.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun walk(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    let a = if n > 2 then Array[U64] else Array[U64] end\n"
    "    let b = match n | 1 => Array[U64] else Array[U64] end\n"
    "    let below = walk(n - 1)\n"
    "    below + 1";
  TEST_COMPILE(src);
  // Entry, `return 0`, and the end of the body.
  EXPECT_EQ(3u, polls_in("Main_ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, BranchPollsRootReturnedObject)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => build(n)\n"
    "  fun build(n: U64): Array[U64] =>\n"
    "    if n == 0 then\n"
    "      Array[U64]\n"
    "    else\n"
    "      let below = build(n - 1)\n"
    "      Array[U64]\n"
    "      below\n"
    "    end";
  TEST_COMPILE(src);
  auto copies = functions_named("Main_ref_build_", ".gc");
  ASSERT_EQ(1u, copies.size());
  size_t rooted = rooted_result_polls("Main_ref_build_");
  // One rooted poll at the end of each branch.
  EXPECT_EQ(2u, rooted);
}

TEST_F(CodegenOptimisationTest, DispatchTailCallToNonRecursiveKeepsExitPoll)
{
  // Plain's step loops but doesn't recurse, so a call that can reach it
  // doesn't skip walk's exit poll.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun ref walk(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    let v: Visitor ref = if n > 2 then Back else Plain end\n"
    "    v.step(this, n - 1)\n"
    "interface Visitor\n"
    "  fun ref step(main: Main ref, n: U64): U64\n"
    "class Back\n"
    "  fun ref step(main: Main ref, n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    main.walk(n)\n"
    "class Plain\n"
    "  fun ref step(main: Main ref, n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  // Entry, `return 0`, and after the dispatched call.
  EXPECT_EQ(3u, polls_in("Main_ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, NestedReturnedBranchesPollOnce)
{
  // The inner `if` is the value of the outer match's first case, so only its
  // branches poll; the outer case doesn't poll again.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun walk(n: U64): U64 =>\n"
    "    match n\n"
    "    | 0 => if n == 0 then 1 else 2 end\n"
    "    else\n"
    "      Array[U64]\n"
    "      walk(n - 1)\n"
    "    end";
  TEST_COMPILE(src);
  // Entry and the two branches of the inner `if`.
  EXPECT_EQ(3u, polls_in("Main_ref_walk_", ".gc"));
}

static const char* const copy_shapes_source =
  "actor Main\n"
  "  new create(env: Env) => run(3)\n"
  "  be run(n: U64) =>\n"
  "    let s: Spinner ref = if n > 1 then First else Second end\n"
  "    count(n)\n"
  "    look(n)\n"
  "    Walker.walk(n)\n"
  "    P.spin(n)\n"
  "    s.spin(n)\n"
  "    var i: U64 = 0\n"
  "    while i < n do\n"
  "      Array[U64]\n"
  "      i = i + 1\n"
  "    end\n"
  "  fun ref count(n: U64): U64 =>\n"
  "    Array[U64]\n"
  "    if n == 0 then 0 else count(n - 1) + 1 end\n"
  "  fun look(n: U64) =>\n"
  "    var i: U64 = 0\n"
  "    while i < n do\n"
  "      Array[U64]\n"
  "      i = i + 1\n"
  "    end\n"
  "class Walker\n"
  "  fun walk(n: U64) =>\n"
  "    var i: U64 = 0\n"
  "    while i < n do\n"
  "      Array[U64]\n"
  "      i = i + 1\n"
  "    end\n"
  "primitive P\n"
  "  fun spin(n: U64) =>\n"
  "    var i: U64 = 0\n"
  "    while i < n do\n"
  "      Array[U64]\n"
  "      i = i + 1\n"
  "    end\n"
  "trait Spinner\n"
  "  fun ref spin(n: U64) =>\n"
  "    var i: U64 = 0\n"
  "    while i < n do\n"
  "      Array[U64]\n"
  "      i = i + 1\n"
  "    end\n"
  "class First is Spinner\n"
  "class Second is Spinner";

TEST_F(CodegenOptimisationTest, CollectingCopyAddsOnlyTheParentFrame)
{
  const char* src = copy_shapes_source;
  TEST_COMPILE(src);
  auto module = llvm::unwrap(compile->module);
  for(const char* method : {"Main_ref_count_", "Main_ref_look_",
    "Walker_ref_walk_", "P_val_spin_", "First_ref_spin_", "Second_ref_spin_"})
  {
    SCOPED_TRACE(method);
    EXPECT_TRUE(has_copy(method));
  }
  auto copies = functions_named("", ".gc");
  size_t checked = 0;
  for(auto* copy : copies)
  {
    SCOPED_TRACE(copy->getName().str());
    ASSERT_TRUE(copy->hasFnAttribute("pony-gc-original"));
    auto* ordinary = module->getFunction(
      copy->getFnAttribute("pony-gc-original").getValueAsString());
    ASSERT_NE(nullptr, ordinary);
    EXPECT_EQ(ordinary->arg_size() + 1, copy->arg_size());
    llvm::Argument* parent = copy->getArg(copy->arg_size() - 1);
    for(auto& block : *copy)
      for(auto& inst : block)
        if(is_poll(inst))
        {
          checked++;
          EXPECT_EQ(parent, llvm::cast<llvm::CallBase>(inst).getArgOperand(1));
        }
  }
  EXPECT_LT(0u, checked);
  auto dispatchers = functions_named("_ref_spin_", ".gc.dispatch");
  ASSERT_FALSE(dispatchers.empty());
  for(auto* dispatch : dispatchers)
  {
    size_t targets = 0;
    size_t ordinary = 0;
    for(auto& block : *dispatch)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        {
          if(call->getCalledFunction() == nullptr)
          {
            // The fallback: a vtable call to the ordinary method.
            ordinary++;
            EXPECT_EQ(call->arg_size() + 1, dispatch->arg_size());
          } else if(call->getCalledFunction()->getName().ends_with(".gc")) {
            targets++;
            EXPECT_EQ(call->getCalledFunction()->arg_size(),
              dispatch->arg_size());
          }
        }
    EXPECT_EQ(2u, targets);
    EXPECT_EQ(1u, ordinary);
  }
}

TEST_F(CodegenOptimisationTest, PollsTakeTheSchedulerContext)
{
  TEST_COMPILE(copy_shapes_source);
  size_t polls = 0;
  for(auto& fn : *llvm::unwrap(compile->module))
    for(auto& block : fn)
      for(auto& inst : block)
        if(is_poll(inst))
        {
          polls++;
          EXPECT_TRUE(polls_scheduler_ctx(inst)) << fn.getName().str();
        }
  EXPECT_LT(0u, polls);
  EXPECT_LT(0u, polls_in("", ".gc"));
}

#if defined(PLATFORM_IS_LINUX) && defined(__x86_64__) && !defined(__ILP32__)
// native_signature in src/libponyc/codegen/gengc.c allows native frame maps
// only for functions of at most six parameters. walk's collecting copy takes
// its receiver, n, `extra` more parameters, and the parent frame. `keep` is
// live across each call, so each call needs a frame map or a frame record.
static std::string frame_map_source(unsigned extra)
{
  std::string params;
  std::string args;
  for(unsigned i = 0; i < extra; i++)
  {
    std::string name(1, (char)('a' + i));
    params += ", " + name + ": U64";
    args += ", " + name;
  }
  std::string constants;
  for(unsigned i = 0; i < extra; i++)
    constants += ", " + std::to_string(i + 1);
  return "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let keep = Array[U64]\n"
    "    keep.push(walk(n" + constants + "))\n"
    "  fun ref walk(n: U64" + params + "): U64 =>\n"
    "    let keep = Array[U64]\n"
    "    if n == 0 then return n end\n"
    "    let r = walk(n - 1" + args + ")\n"
    "    keep.push(r)\n"
    "    r";
}

TEST_F(CodegenOptimisationTest, SixParameterCopyRequestsANativeFrameMap)
{
  std::string src = frame_map_source(3);
  opt.release = true;
  TEST_COMPILE(src.c_str());
  auto copies = functions_named("Main_ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(6u, copies[0]->arg_size());
  unsigned frame_kind = frame_metadata_kind();
  bool from_behavior = false;
  bool from_copy = false;
  for(auto* user : copies[0]->users())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
    {
      if(call->getFunction() == copies[0])
        from_copy |= call->hasMetadata(frame_kind);
      else if(call->getFunction()->getName().starts_with("Main_tag_run"))
        from_behavior |= call->hasMetadata(frame_kind);
    }
  EXPECT_TRUE(from_behavior);
  EXPECT_TRUE(from_copy);
}

TEST_F(CodegenOptimisationTest, SevenParameterCopyRequestsNoNativeFrameMap)
{
  std::string src = frame_map_source(4);
  opt.release = true;
  TEST_COMPILE(src.c_str());
  auto copies = functions_named("Main_ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  llvm::Function* copy = copies[0];
  EXPECT_EQ(7u, copy->arg_size());
  unsigned frame_kind = frame_metadata_kind();
  size_t framed_behavior_calls = 0;
  size_t framed_self_calls = 0;
  for(auto* user : copy->users())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
    {
      EXPECT_FALSE(call->hasMetadata(frame_kind));
      // Count the calls whose last argument is a frame record rather than the
      // caller's parent (null in the behavior, the parent parameter in the
      // copy). Without such calls, the EXPECT_FALSE above would pass without
      // checking a call that needs a frame map.
      llvm::Value* parent = call->getArgOperand(call->arg_size() - 1);
      if(call->getFunction() == copy)
      {
        if(parent != copy->getArg(copy->arg_size() - 1))
          framed_self_calls++;
      } else if(call->getFunction()->getName().starts_with("Main_tag_run")) {
        if(!llvm::isa<llvm::Constant>(parent))
          framed_behavior_calls++;
      }
    }
  EXPECT_EQ(1u, framed_behavior_calls);
  EXPECT_EQ(1u, framed_self_calls);
}

TEST_F(CodegenOptimisationTest, SevenParameterCallerRequestsNoNativeFrameMap)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n, 1, 2, 3, 4)\n"
    "  fun ref walk(n: U64, a: U64, b: U64, c: U64, d: U64): U64 =>\n"
    "    let keep = Array[U64]\n"
    "    let r = small(n)\n"
    "    keep.push(r)\n"
    "    r + a + b + c + d\n"
    "  fun ref small(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  opt.release = true;
  TEST_COMPILE(src);
  auto callers = functions_named("Main_ref_walk_", ".gc");
  auto callees = functions_named("Main_ref_small_", ".gc");
  ASSERT_EQ(1u, callers.size());
  ASSERT_EQ(1u, callees.size());
  llvm::Function* caller = callers[0];
  EXPECT_EQ(7u, caller->arg_size());
  EXPECT_GE(6u, callees[0]->arg_size());
  unsigned frame_kind = frame_metadata_kind();
  size_t framed = 0;
  for(auto* user : callees[0]->users())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
      if(call->getFunction() == caller)
      {
        EXPECT_FALSE(call->hasMetadata(frame_kind));
        if(call->getArgOperand(call->arg_size() - 1) !=
          caller->getArg(caller->arg_size() - 1))
          framed++;
      }
  EXPECT_EQ(1u, framed);
}

TEST_F(CodegenOptimisationTest, WideRecursionCallRequestsANativeFrameMap)
{
  // _descend here and _WideRecurser._descend in
  // test/midbehavior-gc/_wide_recurser.pony must take the same parameters.
  // Whether the recursive call can use a native frame map depends on the
  // collecting copy's parameter count (native_signature in
  // src/libponyc/codegen/gengc.c). Change both together.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => _run()\n"
    "  be _run() => _descend(8, 1, 2, 3)\n"
    "  fun \\noinline\\ _descend(depth: U64, a: U64, b: U64, c: U64) =>\n"
    "    let held = Array[U64]\n"
    "    if depth > 0 then _descend(depth - 1, a, b, c) end\n"
    "    held.push(depth)";
  opt.release = true;
  TEST_COMPILE(src);
  auto copies = functions_named("Main_ref__descend_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(6u, copies[0]->arg_size());
  unsigned frame_kind = frame_metadata_kind();
  size_t requested = 0;
  for(auto* user : copies[0]->users())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
      if(call->getFunction() == copies[0] && call->hasMetadata(frame_kind))
        requested++;
  EXPECT_EQ(1u, requested);
}

TEST_F(CodegenOptimisationTest, SixParameterRecursiveCallGetsANativeFrameMap)
{
  std::string src = frame_map_source(3);
  opt.release = true;
  TEST_COMPILE(src.c_str());
  DO(optimise());
  auto module = llvm::unwrap(compile->module);
  llvm::PassBuilder passes;
  llvm::LoopAnalysisManager loops;
  llvm::FunctionAnalysisManager functions;
  llvm::CGSCCAnalysisManager sccs;
  llvm::ModuleAnalysisManager modules;
  passes.registerLoopAnalyses(loops);
  passes.registerFunctionAnalyses(functions);
  passes.registerCGSCCAnalyses(sccs);
  passes.registerModuleAnalyses(modules);
  passes.crossRegisterProxies(loops, functions, sccs, modules);
  pony::LowerGcMaps().run(*module, modules);
  auto copies = functions_named("Main_ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(6u, copies[0]->arg_size());
  EXPECT_TRUE(copies[0]->hasGC());
  size_t mapped = 0;
  for(auto* user : copies[0]->users())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
      if(call->getFunction() == copies[0] &&
        call->getOperandBundle("deopt").has_value())
        mapped++;
  EXPECT_EQ(1u, mapped);
}

#endif

TEST_F(CodegenOptimisationTest, OnlyFieldlessActorConstructorsPoll)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    Other\n"
    "actor Other\n"
    "  var _count: U64 = 0\n"
    "  new create() =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  size_t fieldless = 0;
  for(auto* fn : functions_named("Main_tag_create_", ""))
    for(auto& block : *fn)
      for(auto& inst : block)
        if(is_poll(inst))
        {
          fieldless++;
          EXPECT_TRUE(polls_scheduler_ctx(inst)) << fn->getName().str();
        }
  EXPECT_LT(0u, fieldless);
  ASSERT_FALSE(functions_named("Other_tag_create_", "").empty());
  EXPECT_EQ(0u, polls_in("Other_tag_create_", ""));
}

TEST_F(CodegenOptimisationTest, UnionResultFixtureCopyNeverPolls)
{
  // test/midbehavior-gc/_union_result.pony needs a collecting copy that never
  // polls and doesn't use its parent parameter. never_polls here has the same
  // loop shape as never_polls there, using U64 for USize and a constant for
  // s.size(). Change both together. If this loop starts polling, the fixture
  // needs another such copy.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => _UnionWalker.never_polls(n, 1)\n"
    "class _UnionWalker\n"
    "  fun \\noinline\\ never_polls(n: U64, k: U64): (U64 | None) =>\n"
    "    var i = n\n"
    "    var t = k\n"
    "    while (let j = i; j > 0) do\n"
    "      t = t + 3\n"
    "      i = i - 1\n"
    "    end\n"
    "    if t == 0 then None else t end";
  TEST_COMPILE(src);
  auto copies = functions_named("_UnionWalker_ref_never_polls_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(0u, polls_in("_UnionWalker_ref_never_polls_", ".gc"));
  EXPECT_TRUE(copies[0]->getArg(copies[0]->arg_size() - 1)->use_empty());
  size_t from_behavior = 0;
  for(auto* user : copies[0]->users())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
      if(call->getFunction()->getName().starts_with("Main_tag_run"))
        from_behavior++;
  EXPECT_EQ(1u, from_behavior);
}

TEST_F(CodegenOptimisationTest,
  CallRewriteRedirectsOnlyCallsWhoseOrdinaryCannotAllocate)
{
  // The else keeps sum's ordinary method from calling None's constructor, which
  // isn't defined in this test's module.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    Walker.sum(n)\n"
    "    Walker.boxed(n)\n"
    "class Walker\n"
    "  fun \\noinline\\ sum(n: U64): U64 =>\n"
    "    var i = n\n"
    "    var t: U64 = 0\n"
    "    while i > 0 do\n"
    "      t = t + 3\n"
    "      i = i - 1\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "    t\n"
    "  fun \\noinline\\ boxed(n: U64): (U64 | None) =>\n"
    "    var i = n\n"
    "    var t: U64 = 0\n"
    "    while i > 0 do\n"
    "      t = t + 3\n"
    "      i = i - 1\n"
    "    end\n"
    "    if t == 0 then None else t end";
  opt.release = true;
  TEST_COMPILE(src);
  DO(optimise());
  auto module = llvm::unwrap(compile->module);
  auto called_from_behavior = [&]()
  {
    std::vector<std::string> names;
    for(auto& fn : *module)
      if(fn.getName().starts_with("Main_tag_run"))
        for(auto& block : fn)
          for(auto& inst : block)
            if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
              if(auto* callee = call->getCalledFunction())
                if(callee->getName().starts_with("Walker_"))
                  names.push_back(callee->getName().str());
    return names;
  };
  bool sum_copy_before = false;
  for(auto& name : called_from_behavior())
    sum_copy_before |= name.find("_sum_") != std::string::npos &&
      llvm::StringRef(name).ends_with(".gc");
  ASSERT_TRUE(sum_copy_before);
  llvm::ModuleAnalysisManager analyses;
  pony::OptimizeGcCalls(true).run(*module, analyses);
  pony::OptimizeGcCalls().run(*module, analyses);
  bool sum_ordinary = false;
  bool boxed_copy = false;
  for(auto& name : called_from_behavior())
  {
    bool copy = llvm::StringRef(name).ends_with(".gc");
    if(name.find("_sum_") != std::string::npos)
    {
      EXPECT_FALSE(copy) << name;
      sum_ordinary |= !copy;
    }
    if(name.find("_boxed_") != std::string::npos)
    {
      EXPECT_TRUE(copy) << name;
      boxed_copy |= copy;
    }
  }
  EXPECT_TRUE(sum_ordinary);
  EXPECT_TRUE(boxed_copy);
}
